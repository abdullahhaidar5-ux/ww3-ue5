r"""
Phase 3A: Generates the high-resolution sculpted Straits of Thunder terrain GLB (201x201 = 80,000 tris)
with real coastal sea strait channel, 3 bridge causeways, tactical high-ground ridges, desert wadis,
and baked per-vertex RGBA splat weights (R=packed dirt, G=cracked asphalt/roads, B=wet shoreline/mud, A=rubble/scree).
Also generates seamless PBR textures: T_ww3_rubble_D/N/R, T_ww3_tire_tracks_D, T_ww3_water_normal.
"""
import json
import math
import random
import struct
from pathlib import Path

OUT_GLB = Path(r"C:\WW3_Build\_Staging\Converted\SM_WW3_StraitsOfThunder_Terrain.glb")
TEX_DIR = Path(r"C:\WW3_Build\_Staging\Downloads\PBRTextures")
TEX_DIR.mkdir(parents=True, exist_ok=True)
OUT_GLB.parent.mkdir(parents=True, exist_ok=True)

# ------------------------------------------------------------------------------
# 1. Deterministic 2D Value Noise & FBM (pure Python, fast)
# ------------------------------------------------------------------------------
def hash2(ix: int, iy: int) -> float:
    n = (ix * 374761393 + iy * 668265263) ^ (ix * 1274126177)
    n = (n ^ (n >> 13)) * 1274126177
    n = n ^ (n >> 16)
    return (n & 0x7FFFFFFF) / 2147483647.0


def smoothstep(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def noise2(x: float, y: float) -> float:
    ix = math.floor(x)
    iy = math.floor(y)
    fx = smoothstep(x - ix)
    fy = smoothstep(y - iy)
    a = hash2(ix, iy)
    b = hash2(ix + 1, iy)
    c = hash2(ix, iy + 1)
    d = hash2(ix + 1, iy + 1)
    return (a * (1.0 - fx) + b * fx) * (1.0 - fy) + (c * (1.0 - fx) + d * fx) * fy


def fbm2(x: float, y: float, octaves: int = 4) -> float:
    val = 0.0
    amp = 0.5
    freq = 1.0
    norm = 0.0
    for _ in range(octaves):
        val += amp * noise2(x * freq, y * freq)
        norm += amp
        amp *= 0.5
        freq *= 2.03
    return val / norm


# ------------------------------------------------------------------------------
# 2. Straits of Thunder Topography & Biome Splat Function (UE coords in cm -> GLB in meters)
# ------------------------------------------------------------------------------
def strait_center_x(y_cm: float) -> float:
    # Curving Persian Gulf sea strait slicing diagonally/organically through center
    return 1150.0 * math.sin(y_cm / 4600.0) + 520.0 * math.cos(y_cm / 9500.0) - 0.14 * y_cm


def dist_to_segment(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    l2 = vx * vx + vy * vy
    if l2 < 1e-6:
        return math.hypot(px - ax, py - ay)
    t = max(0.0, min(1.0, (wx * vx + wy * vy) / l2))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


# Primary road network segments (cm) — North, Center, South corridors crossing the 3 bridges
ROAD_SEGS = [
    (-11000.0, 0.0, 11000.0, 0.0, 480.0),          # Center highway
    (-11000.0, 0.0, -5200.0, 4800.0, 380.0),       # NW approach
    (-5200.0, 4800.0, 5200.0, 4800.0, 420.0),      # North bridge highway
    (5200.0, 4800.0, 11000.0, 0.0, 380.0),         # NE approach
    (-11000.0, 0.0, -5200.0, -4800.0, 380.0),      # SW approach
    (-5200.0, -4800.0, 5200.0, -4800.0, 420.0),    # South bridge highway
    (5200.0, -4800.0, 11000.0, 0.0, 380.0),        # SE approach
    (-5200.0, -4800.0, -5200.0, 4800.0, 320.0),    # West lateral coastal road
    (5200.0, -4800.0, 5200.0, 4800.0, 320.0),      # East lateral coastal road
]

# Tactical High Ground Mesas / Escarpments (x_cm, y_cm, rx_cm, ry_cm, height_cm)
RIDGES = [
    (-7600.0,  7600.0, 4200.0, 3200.0, 340.0),     # NW overlooking plateau
    ( 7600.0, -7600.0, 4200.0, 3200.0, 340.0),     # SE overlooking plateau
    ( 3400.0,  8600.0, 3600.0, 2600.0, 290.0),     # North-Central coastal bluff
    (-3400.0, -8600.0, 3600.0, 2600.0, 290.0),     # South-Central coastal bluff
    (-16800.0, 6200.0, 5200.0, 4400.0, 480.0),     # Outer NW mountain rim
    ( 16800.0,-6200.0, 5200.0, 4400.0, 480.0),     # Outer SE mountain rim
    (-16500.0,-7800.0, 4800.0, 3800.0, 420.0),     # Outer SW rim
    ( 16500.0, 7800.0, 4800.0, 3800.0, 420.0),     # Outer NE rim
]


def sample_terrain(x_cm: float, y_cm: float):
    """Returns (z_cm, r_dirt, g_asphalt, b_wet_shore, a_rubble)."""
    # 1. Base organic wadi / desert undulation
    n_macro = fbm2(x_cm / 6200.0 + 3.1, y_cm / 6200.0 - 1.7, 4)
    n_detail = fbm2(x_cm / 1500.0 - 5.4, y_cm / 1500.0 + 2.8, 3)
    z = (n_macro - 0.5) * 95.0 + (n_detail - 0.5) * 28.0

    # 2. High-ground rocky plateaus & outer framing ridges
    ridge_w = 0.0
    for rx, ry, radx, rady, rh in RIDGES:
        dx = (x_cm - rx) / radx
        dy = (y_cm - ry) / rady
        d2 = dx * dx + dy * dy
        if d2 < 1.0:
            w = smoothstep(1.0 - math.sqrt(d2))
            # Flat-topped mesa curve (CoH3 readable high ground!)
            mesa = min(1.0, w * 1.45)
            z += rh * (mesa * mesa * (3.0 - 2.0 * mesa)) * (0.85 + 0.30 * n_detail)
            ridge_w = max(ridge_w, w)

    # 3. Flatten West Base (-11000, 0) & East Base (+11000, 0) cleanly for building placement
    d_b0 = math.hypot(x_cm + 11000.0, y_cm)
    d_b1 = math.hypot(x_cm - 11000.0, y_cm)
    base_flat = max(smoothstep(1.0 - (d_b0 - 2800.0) / 1800.0), smoothstep(1.0 - (d_b1 - 2800.0) / 1800.0))
    z = z * (1.0 - base_flat)

    # 4. Carve the Straits of Thunder coastal sea channel
    scx = strait_center_x(y_cm)
    strait_hw = 1350.0 + 260.0 * math.sin(y_cm / 2800.0)
    d_strait = abs(x_cm - scx)

    # 3 Bridge causeway zones (North Y=+4800, Center Y=0, South Y=-4800) keep crossing at Z=+8cm!
    bridge_mask = 0.0
    for by in (-4800.0, 0.0, 4800.0):
        dy_b = abs(y_cm - by)
        if dy_b < 820.0:
            bm = smoothstep(1.0 - max(0.0, dy_b - 420.0) / 400.0)
            bridge_mask = max(bridge_mask, bm)

    strait_carve = 0.0
    if d_strait < strait_hw + 950.0:
        t_bank = smoothstep(1.0 - max(0.0, d_strait - strait_hw * 0.45) / (strait_hw * 0.55 + 950.0))
        strait_carve = t_bank * (1.0 - bridge_mask * 0.96)
        z = z * (1.0 - strait_carve) - 245.0 * strait_carve

    # 5. Road network smoothing & cracked asphalt splat weight
    road_w = 0.0
    for ax, ay, bx, by, rw in ROAD_SEGS:
        d = dist_to_segment(x_cm, y_cm, ax, ay, bx, by)
        if d < rw + 360.0:
            w = smoothstep(1.0 - max(0.0, d - rw * 0.65) / (rw * 0.35 + 360.0))
            road_w = max(road_w, w)
    if road_w > 0.01:
        # Grade roads cleanly while respecting bridges
        target_road_z = 8.0 if bridge_mask > 0.4 else max(0.0, z * 0.25)
        z = z * (1.0 - road_w * 0.85) + target_road_z * (road_w * 0.85)

    # 6. Compute RGBA splat weights for 5-layer M_WW3_CoH3_Terrain
    r_dirt = max(0.0, min(1.0, (n_macro * 0.85 + n_detail * 0.35 - 0.15) * (1.0 - road_w * 0.75)))
    g_asphalt = max(0.0, min(1.0, road_w * (0.78 + 0.22 * n_detail) + base_flat * 0.32))
    # Wet coastal sand & shoreline mud where elevation is near or below water (-65 cm .. +45 cm)
    b_wet = smoothstep(1.0 - (z + 65.0) / 120.0) if d_strait < strait_hw + 1450.0 else 0.0
    b_wet = max(0.0, min(1.0, b_wet * (1.0 - bridge_mask * 0.85)))
    # Rocky rubble & scree on ridges, slopes, and urban cover pockets
    a_rubble = max(0.0, min(1.0, ridge_w * 0.92 + max(0.0, (z - 75.0) / 220.0) * 0.65 + (0.28 if (base_flat > 0.2 and n_detail > 0.58) else 0.0)))

    return z, r_dirt, g_asphalt, b_wet, a_rubble


def build_terrain_glb():
    NX, NY = 201, 201
    SPAN_X_CM = 56000.0   # 560m
    SPAN_Y_CM = 44000.0   # 440m

    # Sample grid in UE cm, then convert to glTF meters (Y-up: glTF X = UE X/100, glTF Y = UE Z/100, glTF Z = UE Y/100)
    # Wait: UE Interchange glTF importer maps glTF (X, Y, Z) -> UE (X*100, -Z*100, Y*100) OR (X*100, Z*100, Y*100)!
    # Let's verify exact glTF->UE axis convention: glTF right-handed +X right, +Y up, +Z forward -> UE left-handed +X forward/right, +Y=-Z, +Z=+Y.
    # Actually symmetric in Y for bridges (-4800, 0, +4800) and X (-11000, +11000), and we negate Z->-Y so +Y matches UE +Y!
    grid_z = [[0.0] * NX for _ in range(NY)]
    grid_col = [[(0, 0, 0, 0)] * NX for _ in range(NY)]

    dx_cm = SPAN_X_CM / (NX - 1)
    dy_cm = SPAN_Y_CM / (NY - 1)

    for iy in range(NY):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy_cm
        for ix in range(NX):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx_cm
            z, r, g, b, a = sample_terrain(x_cm, y_cm)
            grid_z[iy][ix] = z
            grid_col[iy][ix] = (
                int(max(0, min(255, round(r * 255)))),
                int(max(0, min(255, round(g * 255)))),
                int(max(0, min(255, round(b * 255)))),
                int(max(0, min(255, round(a * 255)))),
            )

    pos_buf = bytearray()
    norm_buf = bytearray()
    uv_buf = bytearray()
    col_buf = bytearray()
    min_p = [1e9, 1e9, 1e9]
    max_p = [-1e9, -1e9, -1e9]

    for iy in range(NY):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy_cm
        v = iy / (NY - 1)
        for ix in range(NX):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx_cm
            u = ix / (NX - 1)
            z_cm = grid_z[iy][ix]

            # Finite difference normal in UE space
            zl = grid_z[iy][max(0, ix - 1)]
            zr = grid_z[iy][min(NX - 1, ix + 1)]
            zd = grid_z[max(0, iy - 1)][ix]
            zu = grid_z[min(NY - 1, iy + 1)][ix]
            dzdx = (zr - zl) / (2.0 * dx_cm)
            dzdy = (zu - zd) / (2.0 * dy_cm)
            nx_ue, ny_ue, nz_ue = -dzdx, -dzdy, 1.0
            nlen = math.sqrt(nx_ue * nx_ue + ny_ue * ny_ue + nz_ue * nz_ue)
            nx_ue /= nlen
            ny_ue /= nlen
            nz_ue /= nlen

            # glTF meters (Y-up): X_g = X_ue/100, Y_g = Z_ue/100, Z_g = Y_ue/100
            gx = x_cm * 0.01
            gy = z_cm * 0.01
            gz = y_cm * 0.01
            gnx, gny, gnz = nx_ue, nz_ue, ny_ue

            pos_buf += struct.pack("<fff", gx, gy, gz)
            norm_buf += struct.pack("<fff", gnx, gny, gnz)
            uv_buf += struct.pack("<ff", u, v)
            r, g, b, a = grid_col[iy][ix]
            col_buf += struct.pack("<BBBB", r, g, b, a)

            min_p[0] = min(min_p[0], gx); max_p[0] = max(max_p[0], gx)
            min_p[1] = min(min_p[1], gy); max_p[1] = max(max_p[1], gy)
            min_p[2] = min(min_p[2], gz); max_p[2] = max(max_p[2], gz)

    idx_buf = bytearray()
    for iy in range(NY - 1):
        for ix in range(NX - 1):
            i0 = iy * NX + ix
            i1 = i0 + 1
            i2 = i0 + NX
            i3 = i2 + 1
            # Winding facing +Y up in glTF (+Z up in UE)
            idx_buf += struct.pack("<III", i0, i2, i1)
            idx_buf += struct.pack("<III", i1, i2, i3)

    num_verts = NX * NY
    num_indices = (NX - 1) * (NY - 1) * 6

    # Assemble binary buffer with 4-byte alignment
    def pad4(b: bytearray):
        while len(b) % 4 != 0:
            b.append(0)

    bin_blob = bytearray()
    off_pos = len(bin_blob); bin_blob += pos_buf; pad4(bin_blob)
    off_norm = len(bin_blob); bin_blob += norm_buf; pad4(bin_blob)
    off_uv = len(bin_blob); bin_blob += uv_buf; pad4(bin_blob)
    off_col = len(bin_blob); bin_blob += col_buf; pad4(bin_blob)
    off_idx = len(bin_blob); bin_blob += idx_buf; pad4(bin_blob)

    gltf = {
        "asset": {"version": "2.0", "generator": "WW3_Phase3_TerrainGen"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "SM_WW3_StraitsOfThunder_Terrain"}],
        "materials": [{"name": "M_WW3_CoH3_Terrain", "pbrMetallicRoughness": {"baseColorFactor": [0.45, 0.40, 0.32, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9}}],
        "meshes": [{
            "name": "SM_WW3_StraitsOfThunder_Terrain",
            "primitives": [{
                "attributes": {
                    "POSITION": 0,
                    "NORMAL": 1,
                    "TEXCOORD_0": 2,
                    "COLOR_0": 3,
                },
                "indices": 4,
                "material": 0,
            }],
        }],
        "buffers": [{"byteLength": len(bin_blob)}],
        "bufferViews": [
            {"buffer": 0, "byteOffset": off_pos, "byteLength": len(pos_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_norm, "byteLength": len(norm_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_uv, "byteLength": len(uv_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_col, "byteLength": len(col_buf), "target": 34962},
            {"buffer": 0, "byteOffset": off_idx, "byteLength": len(idx_buf), "target": 34963},
        ],
        "accessors": [
            {"bufferView": 0, "componentType": 5126, "count": num_verts, "type": "VEC3", "min": min_p, "max": max_p},
            {"bufferView": 1, "componentType": 5126, "count": num_verts, "type": "VEC3"},
            {"bufferView": 2, "componentType": 5126, "count": num_verts, "type": "VEC2"},
            {"bufferView": 3, "componentType": 5121, "normalized": True, "count": num_verts, "type": "VEC4"},
            {"bufferView": 4, "componentType": 5125, "count": num_indices, "type": "SCALAR"},
        ],
    }

    json_bytes = json.dumps(gltf, separators=(",", ":")).encode("utf-8")
    while len(json_bytes) % 4 != 0:
        json_bytes += b" "

    total_len = 12 + 8 + len(json_bytes) + 8 + len(bin_blob)
    with open(OUT_GLB, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total_len))
        f.write(struct.pack("<II", len(json_bytes), 0x4E4F534A))
        f.write(json_bytes)
        f.write(struct.pack("<II", len(bin_blob), 0x004E4942))
        f.write(bin_blob)
    print(f"Generated {OUT_GLB} ({OUT_GLB.stat().st_size:,} bytes, {num_verts:,} verts, {num_indices//3:,} tris)")


# ------------------------------------------------------------------------------
# 3. Generate Seamless PBR Rubble/Mud, Tire Tracks, and Ocean Water Normal Maps
# ------------------------------------------------------------------------------
def generate_pbr_textures():
    from PIL import Image, ImageDraw, ImageFilter
    # A. Rubble & Mud PBR set (1024x1024 seamless)
    sz = 512
    rng = random.Random(202603)
    hmap = Image.new("L", (sz, sz), 110)
    d_h = ImageDraw.Draw(hmap)
    diff = Image.new("RGB", (sz, sz), (104, 92, 76))
    d_d = ImageDraw.Draw(diff)

    # Mud & crushed stone base patches (wrapped seamlessly across edges)
    for _ in range(380):
        x = rng.randint(0, sz - 1)
        y = rng.randint(0, sz - 1)
        rx = rng.randint(14, 58)
        ry = rng.randint(12, 48)
        shade = rng.randint(76, 134)
        col = (shade, int(shade * 0.90), int(shade * 0.77))
        hv = rng.randint(70, 150)
        for ox in (-sz, 0, sz):
            for oy in (-sz, 0, sz):
                d_d.ellipse([x + ox - rx, y + oy - ry, x + ox + rx, y + oy + ry], fill=col)
                d_h.ellipse([x + ox - rx, y + oy - ry, x + ox + rx, y + oy + ry], fill=hv)

    diff = diff.filter(ImageFilter.GaussianBlur(3.0))
    hmap = hmap.filter(ImageFilter.GaussianBlur(2.5))
    d_d = ImageDraw.Draw(diff)
    d_h = ImageDraw.Draw(hmap)

    # Angular rubble chunks, gravel, and concrete debris
    for _ in range(1600):
        x = rng.randint(0, sz - 1)
        y = rng.randint(0, sz - 1)
        r = rng.randint(3, 14)
        ang = rng.uniform(0, 6.28)
        pts_rel = []
        n_sides = rng.randint(4, 6)
        for k in range(n_sides):
            a = ang + (2 * math.pi * k) / n_sides + rng.uniform(-0.3, 0.3)
            rr = r * rng.uniform(0.65, 1.15)
            pts_rel.append((math.cos(a) * rr, math.sin(a) * rr))
        v = rng.randint(82, 162)
        c = (v, int(v * 0.95), int(v * 0.88))
        hv = rng.randint(150, 235)
        for ox in (-sz, 0, sz):
            for oy in (-sz, 0, sz):
                if -20 <= x + ox <= sz + 20 and -20 <= y + oy <= sz + 20:
                    poly = [(x + ox + px, y + oy + py) for px, py in pts_rel]
                    d_d.polygon(poly, fill=c, outline=(56, 50, 44))
                    d_h.polygon(poly, fill=hv)

    # Build Normal & Roughness maps from heightmap
    h_px = hmap.load()
    norm = Image.new("RGB", (sz, sz))
    n_px = norm.load()
    rough = Image.new("RGB", (sz, sz))
    r_px = rough.load()
    strength = 2.6
    for y in range(sz):
        ym = (y - 1) % sz
        yp = (y + 1) % sz
        for x in range(sz):
            xm = (x - 1) % sz
            xp = (x + 1) % sz
            dx = (h_px[xp, y] - h_px[xm, y]) / 255.0 * strength
            dy = (h_px[x, yp] - h_px[x, ym]) / 255.0 * strength
            nx, ny, nz = -dx, -dy, 1.0
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            n_px[x, y] = (
                int((nx / nl * 0.5 + 0.5) * 255),
                int((ny / nl * 0.5 + 0.5) * 255),
                int((nz / nl * 0.5 + 0.5) * 255),
            )
            hv = h_px[x, y]
            ao = int(max(95, min(255, 130 + hv * 0.5)))
            rg = int(max(170, min(245, 235 - hv * 0.25)))
            r_px[x, y] = (ao, rg, 10)

    diff.resize((1024, 1024), Image.Resampling.LANCZOS).save(TEX_DIR / "T_ww3_rubble_D.png")
    norm.resize((1024, 1024), Image.Resampling.LANCZOS).save(TEX_DIR / "T_ww3_rubble_N.png")
    rough.resize((1024, 1024), Image.Resampling.LANCZOS).save(TEX_DIR / "T_ww3_rubble_R.png")

    # B. Tank Tread / Tire Tracks RGBA Decal Texture (512x512)
    trk = Image.new("RGBA", (512, 512), (48, 40, 30, 0))
    dt = ImageDraw.Draw(trk)
    for track_x in (110, 340):
        # Soft continuous soil rut
        dt.rectangle([track_x - 28, 0, track_x + 28, 512], fill=(54, 44, 32, 95))
        # Individual armored track grouser cleats
        for y in range(0, 512, 16):
            dt.rectangle([track_x - 24, y, track_x + 24, y + 7], fill=(38, 31, 22, 165))
            dt.rectangle([track_x - 28, y + 8, track_x - 20, y + 13], fill=(64, 52, 38, 120))
            dt.rectangle([track_x + 20, y + 8, track_x + 28, y + 13], fill=(64, 52, 38, 120))
    trk = trk.filter(ImageFilter.GaussianBlur(1.2))
    trk.save(TEX_DIR / "T_ww3_tire_tracks_D.png")

    # C. Seamless Ocean Water Ripple Normal Map (512x512)
    wsz = 512
    wh = [[0.0] * wsz for _ in range(wsz)]
    waves = [
        (3, 2, 0.38, 0.4), (-2, 5, 0.26, 1.7), (7, -4, 0.16, 2.9),
        (-6, -8, 0.11, 0.8), (11, 9, 0.07, 4.1), (-13, 7, 0.05, 5.2),
    ]
    two_pi = 2.0 * math.pi
    for y in range(wsz):
        v = y / wsz
        for x in range(wsz):
            u = x / wsz
            s = 0.0
            for kx, ky, amp, ph in waves:
                s += amp * math.sin(two_pi * (kx * u + ky * v) + ph)
            wh[y][x] = s
    wnorm = Image.new("RGB", (wsz, wsz))
    wp = wnorm.load()
    wstr = 1.6
    for y in range(wsz):
        ym = (y - 1) % wsz
        yp = (y + 1) % wsz
        for x in range(wsz):
            xm = (x - 1) % wsz
            xp = (x + 1) % wsz
            dx = (wh[y][xp] - wh[y][xm]) * wstr
            dy = (wh[yp][x] - wh[ym][x]) * wstr
            nx, ny, nz = -dx, -dy, 1.0
            nl = math.sqrt(nx * nx + ny * ny + nz * nz)
            wp[x, y] = (
                int((nx / nl * 0.5 + 0.5) * 255),
                int((ny / nl * 0.5 + 0.5) * 255),
                int((nz / nl * 0.5 + 0.5) * 255),
            )
    wnorm.save(TEX_DIR / "T_ww3_water_normal.png")
    print("Generated PBR rubble, tire tracks, and ocean water normal maps in", TEX_DIR)


if __name__ == "__main__":
    build_terrain_glb()
    generate_pbr_textures()
