r"""
WW3 (UE 5.8) — Multi-Theater DEM/OSM Terrain & 2K/1K PBR Texture Generator (`W4-004`)
=====================================================================================
Pure Python stdlib (zero numpy/PIL dependency) generator producing:
  1. SM_WW3_Theater_FuldaGap.glb  (221x177 grid, 560m x 440m, ZERO sea trench,
     rolling Hessian hills +20..+360 cm, flat E/W base valleys, autobahn + 3 road corridors)
  2. SM_WW3_Theater_SalangPass.glb (221x177 grid, 560m x 440m, ZERO sea trench,
     steep terraced Hindu Kush ridges +300..+680 cm on N/S flanks, winding central highway, rocky scree)
  3. T_Minimap_FuldaGap.png & T_Minimap_SalangPass.png (1024x1024 shaded orthographic minimaps)
  4. T_ww3_road_hq_{D,N,R}.png & T_ww3_water_hq_N.png (1024x1024 crisp tileable PBR textures)

Default output directory: C:\WW3_Build\_Staging\Converted\Theaters
Override with --out-dir <path> for dry-run testing.
"""

import argparse
import json
import math
import struct
import zlib
from pathlib import Path
from typing import Callable, List, Tuple

DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Theaters")

SPAN_X_CM = 56000.0  # 560 m (-28000 .. +28000)
SPAN_Y_CM = 44000.0  # 440 m (-22000 .. +22000)
GRID_NX = 221
GRID_NY = 177
MINIMAP_EXTENT_CM = 36000.0  # Matches FWW3MinimapRenderer::WorldExtentUU


# ------------------------------------------------------------------------------
# Pure-Stdlib Deterministic Noise & Math Helpers
# ------------------------------------------------------------------------------
def hash2(ix: int, iy: int) -> float:
    n = (ix * 374761393 + iy * 668265263) ^ (ix * 1274126177)
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    n = n ^ (n >> 16)
    return (n & 0x7FFFFFFF) / 2147483647.0


def hash2_period(ix: int, iy: int, period: int) -> float:
    return hash2(ix % period, iy % period)


def smoothstep(t: float) -> float:
    if t <= 0.0:
        return 0.0
    if t >= 1.0:
        return 1.0
    return t * t * (3.0 - 2.0 * t)


def clamp01(v: float) -> float:
    return 0.0 if v < 0.0 else (1.0 if v > 1.0 else v)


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


def dist_to_segment(px: float, py: float, ax: float, ay: float, bx: float, by: float) -> float:
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    l2 = vx * vx + vy * vy
    if l2 < 1e-6:
        return math.hypot(wx, wy)
    t = clamp01((wx * vx + wy * vy) / l2)
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def dist_to_polyline(px: float, py: float, pts: List[Tuple[float, float]]) -> float:
    best = 1e12
    for i in range(len(pts) - 1):
        d = dist_to_segment(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1])
        if d < best:
            best = d
    return best


# ------------------------------------------------------------------------------
# Pure-Stdlib PNG Encoder (zlib + struct, RGB/RGBA)
# ------------------------------------------------------------------------------
def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_png(path: Path, width: int, height: int, rgb_or_rgba: bytes, channels: int = 3) -> None:
    color_type = 6 if channels == 4 else 2
    stride = width * channels
    raw = bytearray(height * (1 + stride))
    for y in range(height):
        dst_off = y * (1 + stride)
        raw[dst_off] = 0  # Filter type 0 (None)
        src_off = y * stride
        raw[dst_off + 1 : dst_off + 1 + stride] = rgb_or_rgba[src_off : src_off + stride]

    ihdr = struct.pack(">IIBBBBB", width, height, 8, color_type, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)


# ------------------------------------------------------------------------------
# Theater 1: Fulda Gap (Central European Hessian Rolling Hills, ZERO Sea Trench)
# ------------------------------------------------------------------------------
FULDA_ROADS: List[Tuple[List[Tuple[float, float]], float]] = [
    # Main East-West Autobahn (slightly sweeping central highway)
    ([(-26000.0, 200.0), (-11000.0, 0.0), (-3500.0, -450.0), (3500.0, 450.0), (11000.0, 0.0), (26000.0, -200.0)], 460.0),
    # Cross-country corridor 1: North Hessian flank road
    ([(-11000.0, 0.0), (-6200.0, 5200.0), (0.0, 6100.0), (6200.0, 5200.0), (11000.0, 0.0)], 310.0),
    # Cross-country corridor 2: South valley road
    ([(-11000.0, 0.0), (-5800.0, -5400.0), (0.0, -5900.0), (5800.0, -5400.0), (11000.0, 0.0)], 310.0),
    # Cross-country corridor 3: Central N-S tactical connector through Fulda river valley
    ([(-1800.0, -14000.0), (-900.0, -5900.0), (0.0, 0.0), (900.0, 6100.0), (1800.0, 14000.0)], 280.0),
]

FULDA_HILLS = [
    (-6800.0, 9600.0, 5400.0, 4200.0, 260.0),
    (6800.0, -9600.0, 5400.0, 4200.0, 260.0),
    (5200.0, 9800.0, 4600.0, 3800.0, 220.0),
    (-5200.0, -9800.0, 4600.0, 3800.0, 220.0),
    (-18500.0, 11000.0, 7200.0, 5600.0, 310.0),
    (18500.0, -11000.0, 7200.0, 5600.0, 310.0),
    (-18500.0, -11000.0, 7200.0, 5600.0, 290.0),
    (18500.0, 11000.0, 7200.0, 5600.0, 290.0),
    (0.0, 16500.0, 9500.0, 4800.0, 320.0),
    (0.0, -16500.0, 9500.0, 4800.0, 320.0),
]


def sample_fulda_gap(x_cm: float, y_cm: float) -> Tuple[float, float, float, float, float]:
    """Returns (z_cm, r_dirt, g_asphalt, b_wet, a_rubble) in [+20..+360 cm], ZERO sea trench."""
    n_macro = fbm2(x_cm / 7200.0 + 1.4, y_cm / 7200.0 - 2.3, 4)
    n_detail = fbm2(x_cm / 1800.0 - 4.1, y_cm / 1800.0 + 3.6, 3)

    # Smooth Central European rolling hills strictly >= +20 cm
    z = 35.0 + n_macro * 95.0 + (n_detail - 0.5) * 24.0

    hill_w = 0.0
    for hx, hy, rx, ry, hh in FULDA_HILLS:
        d = math.hypot((x_cm - hx) / rx, (y_cm - hy) / ry)
        if d < 1.0:
            w = smoothstep(1.0 - d)
            z += hh * w * (0.88 + 0.24 * n_detail)
            hill_w = max(hill_w, w)

    # Flatten West (-11000, 0) & East (+11000, 0) base valleys smoothly to +32 cm
    d_b0 = math.hypot(x_cm + 11000.0, y_cm)
    d_b1 = math.hypot(x_cm - 11000.0, y_cm)
    base_flat = max(
        smoothstep(1.0 - (d_b0 - 2800.0) / 2000.0),
        smoothstep(1.0 - (d_b1 - 2800.0) / 2000.0),
    )
    z = z * (1.0 - base_flat) + 32.0 * base_flat

    # Carve & grade autobahn + 3 cross-country road corridors
    road_w = 0.0
    for pts, rw in FULDA_ROADS:
        d = dist_to_polyline(x_cm, y_cm, pts)
        if d < rw + 360.0:
            w = smoothstep(1.0 - max(0.0, d - rw * 0.62) / (rw * 0.38 + 360.0))
            road_w = max(road_w, w)
    if road_w > 0.01:
        road_z = max(28.0, min(140.0, 32.0 + (z - 32.0) * 0.35))
        z = z * (1.0 - road_w * 0.85) + road_z * (road_w * 0.85)

    z = max(20.0, min(360.0, z))

    r_dirt = clamp01((0.35 + 0.65 * n_macro) * (1.0 - road_w * 0.82))
    g_asphalt = clamp01(road_w * (0.86 + 0.14 * n_detail) + base_flat * 0.18)
    b_wet = 0.0  # ZERO sea trench
    a_rubble = clamp01(hill_w * 0.45 + max(0.0, (z - 190.0) / 180.0) * 0.48)
    return z, r_dirt, g_asphalt, b_wet, a_rubble


# ------------------------------------------------------------------------------
# Theater 2: Salang Pass (Hindu Kush / Zagros Terraced Mountains, ZERO Sea Trench)
# ------------------------------------------------------------------------------
SALANG_ROADS: List[Tuple[List[Tuple[float, float]], float]] = [
    # Winding fortified mountain highway corridor through central Salang pass
    (
        [
            (-26000.0, 400.0),
            (-11000.0, 0.0),
            (-6400.0, 1450.0),
            (-1800.0, -1350.0),
            (2400.0, 1500.0),
            (6800.0, -1100.0),
            (11000.0, 0.0),
            (26000.0, -400.0),
        ],
        430.0,
    ),
    # Northern mountain patrol switchback spur
    ([(-11000.0, 0.0), (-5800.0, 4300.0), (0.0, 4600.0), (5800.0, 4300.0), (11000.0, 0.0)], 270.0),
    # Southern canyon logistics spur
    ([(-11000.0, 0.0), (-5800.0, -4300.0), (0.0, -4600.0), (5800.0, -4300.0), (11000.0, 0.0)], 270.0),
]


def sample_salang_pass(x_cm: float, y_cm: float) -> Tuple[float, float, float, float, float]:
    """Returns (z_cm, r_dirt, g_asphalt, b_wet, a_rubble) with +300..+680 cm N/S terraced flanks."""
    n_macro = fbm2(x_cm / 5800.0 + 5.2, y_cm / 5800.0 + 1.9, 4)
    n_detail = fbm2(x_cm / 1350.0 - 2.7, y_cm / 1350.0 - 4.4, 3)

    # Central pass floor (+45..+145 cm)
    pass_center_y = 1450.0 * math.sin(x_cm / 5200.0)
    dist_from_pass = abs(y_cm - pass_center_y)

    # Steep Hindu Kush / Zagros terraced mountain flanks on north & south
    flank_t = smoothstep((dist_from_pass - 3400.0) / 7600.0)
    # 5-step geological terracing blended smoothly with craggy ridge variation
    steps = 5.0
    st = flank_t * steps
    si = math.floor(st)
    sf = smoothstep(smoothstep(st - si))
    terraced = (si + sf) / steps

    ridge_noise = 0.78 + 0.36 * n_macro + 0.16 * n_detail
    flank_h = terraced * 560.0 * ridge_noise

    # Extra high summit peaks along outer N/S rims (reaching +680 cm)
    outer_rim = smoothstep((abs(y_cm) - 10500.0) / 8500.0)
    flank_h += outer_rim * (95.0 + 110.0 * n_macro)

    z = 48.0 + n_macro * 55.0 + (n_detail - 0.5) * 26.0 + flank_h

    # Flatten West (-11000, 0) & East (+11000, 0) fortified base plateaus
    d_b0 = math.hypot(x_cm + 11000.0, y_cm)
    d_b1 = math.hypot(x_cm - 11000.0, y_cm)
    base_flat = max(
        smoothstep(1.0 - (d_b0 - 2600.0) / 1800.0),
        smoothstep(1.0 - (d_b1 - 2600.0) / 1800.0),
    )
    z = z * (1.0 - base_flat) + 56.0 * base_flat

    # Carve winding fortified mountain highway corridor
    road_w = 0.0
    for pts, rw in SALANG_ROADS:
        d = dist_to_polyline(x_cm, y_cm, pts)
        if d < rw + 340.0:
            w = smoothstep(1.0 - max(0.0, d - rw * 0.62) / (rw * 0.38 + 340.0))
            road_w = max(road_w, w)
    if road_w > 0.01:
        road_z = max(52.0, min(190.0, 56.0 + (z - 56.0) * 0.28))
        z = z * (1.0 - road_w * 0.88) + road_z * (road_w * 0.88)

    z = max(35.0, min(680.0, z))

    r_dirt = clamp01((0.65 + 0.35 * n_macro) * (1.0 - flank_t * 0.72) * (1.0 - road_w * 0.8))
    g_asphalt = clamp01(road_w * (0.88 + 0.12 * n_detail) + base_flat * 0.22)
    b_wet = 0.0  # ZERO sea trench
    a_rubble = clamp01(flank_t * 0.94 + max(0.0, (z - 160.0) / 300.0) * 0.65)
    return z, r_dirt, g_asphalt, b_wet, a_rubble


# ------------------------------------------------------------------------------
# Pure-Stdlib GLB Mesh Builder (221x177 over 560m x 440m)
# ------------------------------------------------------------------------------
def build_theater_glb(
    out_path: Path,
    mesh_name: str,
    sampler: Callable[[float, float], Tuple[float, float, float, float, float]],
) -> dict:
    nx, ny = GRID_NX, GRID_NY
    dx_cm = SPAN_X_CM / (nx - 1)
    dy_cm = SPAN_Y_CM / (ny - 1)

    grid_z = [[0.0] * nx for _ in range(ny)]
    grid_col = [[(0, 0, 0, 0)] * nx for _ in range(ny)]
    min_z, max_z = 1e9, -1e9

    for iy in range(ny):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy_cm
        for ix in range(nx):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx_cm
            z, r, g, b, a = sampler(x_cm, y_cm)
            grid_z[iy][ix] = z
            min_z = min(min_z, z)
            max_z = max(max_z, z)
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

    for iy in range(ny):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy_cm
        v = iy / (ny - 1)
        for ix in range(nx):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx_cm
            u = ix / (nx - 1)
            z_cm = grid_z[iy][ix]

            zl = grid_z[iy][max(0, ix - 1)]
            zr = grid_z[iy][min(nx - 1, ix + 1)]
            zd = grid_z[max(0, iy - 1)][ix]
            zu = grid_z[min(ny - 1, iy + 1)][ix]
            dzdx = (zr - zl) / (2.0 * dx_cm)
            dzdy = (zu - zd) / (2.0 * dy_cm)
            nx_ue, ny_ue, nz_ue = -dzdx, -dzdy, 1.0
            nlen = math.sqrt(nx_ue * nx_ue + ny_ue * ny_ue + nz_ue * nz_ue)
            nx_ue /= nlen
            ny_ue /= nlen
            nz_ue /= nlen

            gx, gy, gz = x_cm * 0.01, z_cm * 0.01, y_cm * 0.01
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
    for iy in range(ny - 1):
        for ix in range(nx - 1):
            i0 = iy * nx + ix
            i1 = i0 + 1
            i2 = i0 + nx
            i3 = i2 + 1
            idx_buf += struct.pack("<III", i0, i2, i1)
            idx_buf += struct.pack("<III", i1, i2, i3)

    num_verts = nx * ny
    num_indices = (nx - 1) * (ny - 1) * 6

    def pad4(buf: bytearray) -> None:
        while len(buf) % 4 != 0:
            buf.append(0)

    bin_blob = bytearray()
    off_pos = len(bin_blob); bin_blob += pos_buf; pad4(bin_blob)
    off_norm = len(bin_blob); bin_blob += norm_buf; pad4(bin_blob)
    off_uv = len(bin_blob); bin_blob += uv_buf; pad4(bin_blob)
    off_col = len(bin_blob); bin_blob += col_buf; pad4(bin_blob)
    off_idx = len(bin_blob); bin_blob += idx_buf; pad4(bin_blob)

    gltf = {
        "asset": {"version": "2.0", "generator": "WW3_W4_TheaterGen"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": mesh_name}],
        "materials": [{
            "name": "M_WW3_CoH3_Terrain",
            "pbrMetallicRoughness": {"baseColorFactor": [0.42, 0.40, 0.34, 1.0], "metallicFactor": 0.0, "roughnessFactor": 0.9},
        }],
        "meshes": [{
            "name": mesh_name,
            "primitives": [{
                "attributes": {"POSITION": 0, "NORMAL": 1, "TEXCOORD_0": 2, "COLOR_0": 3},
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
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, total_len))
        f.write(struct.pack("<II", len(json_bytes), 0x4E4F534A))
        f.write(json_bytes)
        f.write(struct.pack("<II", len(bin_blob), 0x004E4942))
        f.write(bin_blob)

    return {
        "file": str(out_path),
        "verts": num_verts,
        "tris": num_indices // 3,
        "min_z_cm": round(min_z, 2),
        "max_z_cm": round(max_z, 2),
        "bytes": out_path.stat().st_size,
    }


# ------------------------------------------------------------------------------
# Crisp 1024x1024 Shaded Orthographic Minimaps (Pure Stdlib)
# ------------------------------------------------------------------------------
def generate_orthographic_minimap(
    out_path: Path,
    sampler: Callable[[float, float], Tuple[float, float, float, float, float]],
    roads: List[Tuple[List[Tuple[float, float]], float]],
    palette: str,
) -> dict:
    """
    Evaluates terrain hillshading on a 256x256 grid + bilinear upsampling to 1024x1024
    with AABB-pruned exact 1024x1024 vector road corridors & topographic contour accents.
    """
    coarse = 256
    sz = 1024
    sx_sun, sy_sun, sz_sun = 0.58, -0.52, 0.62
    step_c = MINIMAP_EXTENT_CM / coarse

    c_z = [0.0] * (coarse * coarse)
    c_shade = [1.0] * (coarse * coarse)
    c_r = [0.0] * (coarse * coarse)
    c_g = [0.0] * (coarse * coarse)
    c_b = [0.0] * (coarse * coarse)

    for py in range(coarse):
        y_cm = -MINIMAP_EXTENT_CM * 0.5 + (py + 0.5) * step_c
        row_off = py * coarse
        for px in range(coarse):
            x_cm = -MINIMAP_EXTENT_CM * 0.5 + (px + 0.5) * step_c
            z, r_dirt, _, _, a_rub = sampler(x_cm, y_cm)
            zx = sampler(x_cm + 140.0, y_cm)[0]
            zy = sampler(x_cm, y_cm + 140.0)[0]
            nx = -(zx - z) / 140.0
            ny = -(zy - z) / 140.0
            nl = math.sqrt(nx * nx + ny * ny + 1.0)
            ndotl = max(0.36, min(1.24, (nx * sx_sun + ny * sy_sun + sz_sun) / nl * 0.96 + 0.36))

            if palette == "fulda":
                elev01 = clamp01((z - 20.0) / 300.0)
                cr = 78.0 * (1.0 - r_dirt * 0.45) + 98.0 * (r_dirt * 0.45)
                cg = 104.0 * (1.0 - r_dirt * 0.45) + 92.0 * (r_dirt * 0.45)
                cb = 62.0 * (1.0 - r_dirt * 0.45) + 64.0 * (r_dirt * 0.45)
                cr = cr * (1.0 - a_rub * 0.5) + 118.0 * (a_rub * 0.5) + elev01 * 14.0
                cg = cg * (1.0 - a_rub * 0.5) + 114.0 * (a_rub * 0.5) + elev01 * 10.0
                cb = cb * (1.0 - a_rub * 0.5) + 98.0 * (a_rub * 0.5) + elev01 * 8.0
            else:
                elev01 = clamp01((z - 45.0) / 580.0)
                cr = 136.0 * (1.0 - a_rub * 0.72) + 114.0 * (a_rub * 0.72)
                cg = 118.0 * (1.0 - a_rub * 0.72) + 108.0 * (a_rub * 0.72)
                cb = 92.0 * (1.0 - a_rub * 0.72) + 100.0 * (a_rub * 0.72)
                if elev01 > 0.68:
                    frost = smoothstep((elev01 - 0.68) / 0.32) * 0.55
                    cr = cr * (1.0 - frost) + 186.0 * frost
                    cg = cg * (1.0 - frost) + 188.0 * frost
                    cb = cb * (1.0 - frost) + 194.0 * frost

            idx = row_off + px
            c_z[idx] = z
            c_shade[idx] = ndotl
            c_r[idx] = cr
            c_g[idx] = cg
            c_b[idx] = cb

    # Pre-flatten road segments with AABB bounds for fast O(1) rejection per pixel
    seg_records = []
    for r_idx, (pts, rw) in enumerate(roads):
        margin = rw + 120.0
        for i in range(len(pts) - 1):
            ax, ay = pts[i]
            bx, by = pts[i + 1]
            vx, vy = bx - ax, by - ay
            l2 = vx * vx + vy * vy
            if l2 < 1e-6:
                continue
            seg_records.append((
                r_idx == 0,
                rw,
                margin,
                ax, ay, vx, vy, 1.0 / l2,
                min(ax, bx) - margin, max(ax, bx) + margin,
                min(ay, by) - margin, max(ay, by) + margin,
            ))

    # Precompute X coarse lookup tables
    x_lut = []
    step_f = MINIMAP_EXTENT_CM / sz
    half_ext = MINIMAP_EXTENT_CM * 0.5
    c_ratio = coarse / sz
    c_max = coarse - 1.001
    for px in range(sz):
        fx_c = max(0.0, min(c_max, (px + 0.5) * c_ratio - 0.5))
        x0 = int(fx_c)
        x1 = x0 + 1 if x0 + 1 < coarse else coarse - 1
        x_lut.append(( -half_ext + (px + 0.5) * step_f, x0, x1, fx_c - x0))

    out_buf = bytearray(sz * sz * 3)
    hypot = math.hypot
    for py in range(sz):
        y_cm = -half_ext + (py + 0.5) * step_f
        fy_c = max(0.0, min(c_max, (py + 0.5) * c_ratio - 0.5))
        y0 = int(fy_c)
        y1 = y0 + 1 if y0 + 1 < coarse else coarse - 1
        ty = fy_c - y0
        ity = 1.0 - ty
        row0 = y0 * coarse
        row1 = y1 * coarse
        row_out = py * sz * 3

        # Row-prune segments by Y AABB!
        row_segs = [s for s in seg_records if s[10] <= y_cm <= s[11]]

        for px in range(sz):
            x_cm, x0, x1, tx = x_lut[px]
            itx = 1.0 - tx
            w00 = itx * ity
            w10 = tx * ity
            w01 = itx * ty
            w11 = tx * ty
            i00 = row0 + x0
            i10 = row0 + x1
            i01 = row1 + x0
            i11 = row1 + x1

            cr = c_r[i00] * w00 + c_r[i10] * w10 + c_r[i01] * w01 + c_r[i11] * w11
            cg = c_g[i00] * w00 + c_g[i10] * w10 + c_g[i01] * w01 + c_g[i11] * w11
            cb = c_b[i00] * w00 + c_b[i10] * w10 + c_b[i01] * w01 + c_b[i11] * w11
            shade = c_shade[i00] * w00 + c_shade[i10] * w10 + c_shade[i01] * w01 + c_shade[i11] * w11
            zv = c_z[i00] * w00 + c_z[i10] * w10 + c_z[i01] * w01 + c_z[i11] * w11

            if abs((zv % 55.0) - 27.5) > 25.4:
                shade *= 0.88

            best_road_edge = 0.0
            best_road_fill = 0.0
            is_center_dash = False
            for is_main, rw, margin, ax, ay, vx, vy, inv_l2, minx, maxx, _, _ in row_segs:
                if x_cm < minx or x_cm > maxx:
                    continue
                t = ((x_cm - ax) * vx + (y_cm - ay) * vy) * inv_l2
                if t < 0.0:
                    t = 0.0
                elif t > 1.0:
                    t = 1.0
                d = hypot(x_cm - (ax + t * vx), y_cm - (ay + t * vy))
                if d < margin:
                    u_f = 1.0 - max(0.0, d - rw * 0.72) / (rw * 0.28 + 30.0)
                    if u_f > 0.0:
                        fill_w = 1.0 if u_f >= 1.0 else u_f * u_f * (3.0 - 2.0 * u_f)
                        if fill_w > best_road_fill:
                            best_road_fill = fill_w
                    u_e = 1.0 - max(0.0, d - rw * 0.90) / 95.0
                    if u_e > 0.0:
                        edge_w = 1.0 if u_e >= 1.0 else u_e * u_e * (3.0 - 2.0 * u_e)
                        if edge_w > best_road_edge:
                            best_road_edge = edge_w
                    if is_main and d < 32.0:
                        is_center_dash = True

            if best_road_edge > 0.01:
                k_e = best_road_edge * 0.35
                cr = cr * (1.0 - k_e) + 38.0 * k_e
                cg = cg * (1.0 - k_e) + 36.0 * k_e
                cb = cb * (1.0 - k_e) + 34.0 * k_e
            if best_road_fill > 0.01:
                k_f = best_road_fill * 0.85
                if is_center_dash:
                    cr = cr * (1.0 - k_f) + 178.0 * k_f
                    cg = cg * (1.0 - k_f) + 154.0 * k_f
                    cb = cb * (1.0 - k_f) + 82.0 * k_f
                else:
                    cr = cr * (1.0 - k_f) + 84.0 * k_f
                    cg = cg * (1.0 - k_f) + 82.0 * k_f
                    cb = cb * (1.0 - k_f) + 78.0 * k_f

            if (-12150.0 < x_cm < -9850.0 or 9850.0 < x_cm < 12150.0) and -850.0 < y_cm < 850.0:
                cr = cr * 0.4 + 55.2
                cg = cg * 0.4 + 54.0
                cb = cb * 0.4 + 50.4

            off = row_out + px * 3
            r_u = int(cr * shade)
            g_u = int(cg * shade)
            b_u = int(cb * shade)
            out_buf[off] = 20 if r_u < 20 else (215 if r_u > 215 else r_u)
            out_buf[off + 1] = 20 if g_u < 20 else (210 if g_u > 210 else g_u)
            out_buf[off + 2] = 18 if b_u < 18 else (200 if b_u > 200 else b_u)

    write_png(out_path, sz, sz, bytes(out_buf), channels=3)
    return {"file": str(out_path), "size": [sz, sz], "bytes": out_path.stat().st_size}


# ------------------------------------------------------------------------------
# High-Detail 1024x1024 Tileable PBR Road & Water Textures (Pure Stdlib)
# ------------------------------------------------------------------------------
def _periodic_fbm_grid(sz: int, base_periods: Tuple[int, ...]) -> List[float]:
    """Builds a periodic multi-octave tileable field [0..1] on a 256x256 grid then upsamples to sz x sz."""
    csz = 256
    cgrid = [0.0] * (csz * csz)
    amp = 0.5
    norm = 0.0
    for period in base_periods:
        step = period / csz
        xs = []
        for x in range(csz):
            fx = x * step
            ix0 = int(fx) % period
            ix1 = (ix0 + 1) % period
            tx = fx - math.floor(fx)
            tx = tx * tx * (3.0 - 2.0 * tx)
            xs.append((ix0, ix1, tx))
        for y in range(csz):
            fy = y * step
            iy0 = int(fy) % period
            iy1 = (iy0 + 1) % period
            ty = fy - math.floor(fy)
            ty = ty * ty * (3.0 - 2.0 * ty)
            row_off = y * csz
            for x in range(csz):
                ix0, ix1, tx = xs[x]
                a = hash2(ix0, iy0)
                b = hash2(ix1, iy0)
                c = hash2(ix0, iy1)
                d = hash2(ix1, iy1)
                cgrid[row_off + x] += amp * ((a * (1.0 - tx) + b * tx) * (1.0 - ty) + (c * (1.0 - tx) + d * tx) * ty)
        norm += amp
        amp *= 0.5
    inv = 1.0 / norm
    for i in range(len(cgrid)):
        cgrid[i] *= inv

    if sz == csz:
        return cgrid

    out = [0.0] * (sz * sz)
    scale = csz / sz
    for y in range(sz):
        fy = y * scale
        y0 = int(fy) % csz
        y1 = (y0 + 1) % csz
        ty = fy - math.floor(fy)
        ity = 1.0 - ty
        r0 = y0 * csz
        r1 = y1 * csz
        ro = y * sz
        for x in range(sz):
            fx = x * scale
            x0 = int(fx) % csz
            x1 = (x0 + 1) % csz
            tx = fx - math.floor(fx)
            itx = 1.0 - tx
            out[ro + x] = (
                cgrid[r0 + x0] * (itx * ity)
                + cgrid[r0 + x1] * (tx * ity)
                + cgrid[r1 + x0] * (itx * ty)
                + cgrid[r1 + x1] * (tx * ty)
            )
    return out


def generate_road_pbr_textures(out_dir: Path, sz: int = 1024) -> dict:
    """
    Generates 1024x1024 tileable road PBR set (T_ww3_road_hq_D/N/R.png) with:
      - Crisp multi-scale asphalt aggregate stone grain
      - Weathered white edge stripes & faded yellow dashed center markings
      - Transverse concrete/asphalt expansion joints & tar seal cracks
      - Subtle wheel-track wear darkening & roughness polishing
    """
    macro = _periodic_fbm_grid(sz, (6, 12, 24, 48))
    h_field = [0.0] * (sz * sz)
    diff_buf = bytearray(sz * sz * 3)
    rough_buf = bytearray(sz * sz * 3)

    inv_sz = 1.0 / sz
    half_sz = sz >> 1
    inv_214 = 1.0 / 2147483647.0

    # Precompute column U terms
    u_lut = []
    for x in range(sz):
        u = x * inv_sz
        rut_l = math.exp(-((u - 0.30) / 0.095) ** 2)
        rut_r = math.exp(-((u - 0.70) / 0.095) ** 2)
        rut = rut_l if rut_l > rut_r else rut_r
        el = max(0.0, 1.0 - abs(u - 0.065) / 0.016)
        er = max(0.0, 1.0 - abs(u - 0.935) / 0.016)
        eu = el if el > er else er
        edge_base = eu * eu * (3.0 - 2.0 * eu)
        cu = max(0.0, 1.0 - abs(u - 0.50) / 0.014)
        center_base = cu * cu * (3.0 - 2.0 * cu)
        u_lut.append((rut, edge_base, center_base, x >> 1))

    for y in range(sz):
        v = y * inv_sz
        row_off = y * sz
        d_joint = min(v, 1.0 - v, abs(v - 0.5))
        uj = max(0.0, 1.0 - d_joint / 0.0065)
        joint_w = uj * uj * (3.0 - 2.0 * uj)
        dash_phase = (v * 2.0) % 1.0
        dash_mask = 1.0 if 0.14 < dash_phase < 0.68 else 0.0
        hy = y >> 1
        y_term = y * 668265263
        hy_term = hy * 668265263

        for x in range(sz):
            rut, edge_base, center_base, hx = u_lut[x]
            idx = row_off + x
            m = macro[idx]

            # Fast inlined periodic pixel & 2px stone hashes
            n1 = ((x * 374761393 + y_term) ^ (x * 1274126177))
            n1 = ((n1 ^ (n1 >> 13)) * 1274126177) & 0xFFFFFFFF
            g_fine = ((n1 ^ (n1 >> 16)) & 0x7FFFFFFF) * inv_214

            n2 = ((hx * 374761393 + hy_term) ^ (hx * 1274126177))
            n2 = ((n2 ^ (n2 >> 13)) * 1274126177) & 0xFFFFFFFF
            g_stone = ((n2 ^ (n2 >> 16)) & 0x7FFFFFFF) * inv_214

            agg = 0.55 * g_fine + 0.45 * g_stone
            base = 44.0 + m * 24.0 + (agg - 0.5) * 28.0 - rut * 7.0
            cr = base * 1.02
            cg = base
            cb = base * 0.97

            paint_wear = m * 1.15 + agg * 0.35 - 0.38
            if paint_wear < 0.0:
                paint_wear = 0.0
            elif paint_wear > 1.0:
                paint_wear = 1.0

            edge_paint = edge_base * paint_wear * 1.4
            if edge_paint > 1.0:
                edge_paint = 1.0
            center_paint = center_base * dash_mask * paint_wear * 1.45
            if center_paint > 1.0:
                center_paint = 1.0

            if edge_paint > 0.01:
                ke = edge_paint * 0.85
                cr = cr * (1.0 - ke) + 174.0 * ke
                cg = cg * (1.0 - ke) + 170.0 * ke
                cb = cb * (1.0 - ke) + 158.0 * ke
            if center_paint > 0.01:
                kc = center_paint * 0.88
                cr = cr * (1.0 - kc) + 186.0 * kc
                cg = cg * (1.0 - kc) + 146.0 * kc
                cb = cb * (1.0 - kc) + 48.0 * kc

            if joint_w > 0.01:
                kj = 1.0 - joint_w * 0.62
                cr *= kj
                cg *= kj
                cb *= kj

            mpaint = edge_paint if edge_paint > center_paint else center_paint
            h_val = 0.50 * m + 0.50 * agg - 0.55 * joint_w + 0.06 * mpaint
            h_field[idx] = h_val

            p_off = idx * 3
            rc = int(cr); gc = int(cg); bc = int(cb)
            diff_buf[p_off] = 12 if rc < 12 else (220 if rc > 220 else rc)
            diff_buf[p_off + 1] = 12 if gc < 12 else (220 if gc > 220 else gc)
            diff_buf[p_off + 2] = 12 if bc < 12 else (220 if bc > 220 else bc)

            ao = int(165 + h_val * 85 - joint_w * 70)
            rg = int((0.84 - rut * 0.22 - joint_w * 0.34 + (agg - 0.5) * 0.16 - mpaint * 0.12) * 255.0)
            rough_buf[p_off] = 110 if ao < 110 else (255 if ao > 255 else ao)
            rough_buf[p_off + 1] = 85 if rg < 85 else (245 if rg > 245 else rg)
            rough_buf[p_off + 2] = 0

    norm_buf = bytearray(sz * sz * 3)
    strength = 3.4
    sqrt = math.sqrt
    for y in range(sz):
        ym = ((y - 1) % sz) * sz
        y0 = y * sz
        yp = ((y + 1) % sz) * sz
        for x in range(sz):
            xm = (x - 1) % sz
            xp = (x + 1) % sz
            dx = (h_field[y0 + xp] - h_field[y0 + xm]) * strength
            dy = (h_field[yp + x] - h_field[ym + x]) * strength
            nx, ny = -dx, -dy
            inv_l = 1.0 / sqrt(nx * nx + ny * ny + 1.0)
            p_off = (y0 + x) * 3
            norm_buf[p_off] = int((nx * inv_l * 0.5 + 0.5) * 255.0)
            norm_buf[p_off + 1] = int((ny * inv_l * 0.5 + 0.5) * 255.0)
            norm_buf[p_off + 2] = int((inv_l * 0.5 + 0.5) * 255.0)

    p_d = out_dir / "T_ww3_road_hq_D.png"
    p_n = out_dir / "T_ww3_road_hq_N.png"
    p_r = out_dir / "T_ww3_road_hq_R.png"
    write_png(p_d, sz, sz, bytes(diff_buf), channels=3)
    write_png(p_n, sz, sz, bytes(norm_buf), channels=3)
    write_png(p_r, sz, sz, bytes(rough_buf), channels=3)
    return {
        "T_ww3_road_hq_D": str(p_d),
        "T_ww3_road_hq_N": str(p_n),
        "T_ww3_road_hq_R": str(p_r),
    }


def generate_water_normal_texture(out_dir: Path, sz: int = 1024) -> dict:
    """
    Generates a crisp 1024x1024 seamlessly tileable multi-octave ocean wave normal map
    using exact periodic trigonometric harmonics (computed on 512x512 swell + 1024x1024 capillary ripples).
    """
    waves = [
        (2, 3, 0.34, 0.4),
        (-3, 4, 0.28, 1.9),
        (5, -3, 0.21, 0.8),
        (-6, -5, 0.16, 2.7),
        (9, 7, 0.12, 4.1),
        (-11, 8, 0.09, 1.2),
        (17, -14, 0.06, 3.5),
        (-25, -21, 0.04, 0.3),
        (39, 31, 0.025, 4.8),
        (-57, 47, 0.016, 2.2),
    ]
    two_pi = 2.0 * math.pi
    wave_tables = []
    for kx, ky, amp, ph in waves:
        sx = [math.sin(two_pi * kx * (x / sz) + ph) for x in range(sz)]
        cx = [math.cos(two_pi * kx * (x / sz) + ph) for x in range(sz)]
        sy = [math.sin(two_pi * ky * (y / sz)) for y in range(sz)]
        cy = [math.cos(two_pi * ky * (y / sz)) for y in range(sz)]
        wave_tables.append((amp * kx * 0.14, amp * ky * 0.14, sx, cx, sy, cy))

    # Unpack wave tables into flat 10-element tuple variables for fast pure-Python evaluation
    (wx0, wy0, sx0, cx0, sy0, cy0) = wave_tables[0]
    (wx1, wy1, sx1, cx1, sy1, cy1) = wave_tables[1]
    (wx2, wy2, sx2, cx2, sy2, cy2) = wave_tables[2]
    (wx3, wy3, sx3, cx3, sy3, cy3) = wave_tables[3]
    (wx4, wy4, sx4, cx4, sy4, cy4) = wave_tables[4]
    (wx5, wy5, sx5, cx5, sy5, cy5) = wave_tables[5]
    (wx6, wy6, sx6, cx6, sy6, cy6) = wave_tables[6]
    (wx7, wy7, sx7, cx7, sy7, cy7) = wave_tables[7]
    (wx8, wy8, sx8, cx8, sy8, cy8) = wave_tables[8]
    (wx9, wy9, sx9, cx9, sy9, cy9) = wave_tables[9]

    norm_buf = bytearray(sz * sz * 3)
    sqrt = math.sqrt
    for y in range(sz):
        row_off = y * sz * 3
        s0y, c0y = sy0[y], cy0[y]
        s1y, c1y = sy1[y], cy1[y]
        s2y, c2y = sy2[y], cy2[y]
        s3y, c3y = sy3[y], cy3[y]
        s4y, c4y = sy4[y], cy4[y]
        s5y, c5y = sy5[y], cy5[y]
        s6y, c6y = sy6[y], cy6[y]
        s7y, c7y = sy7[y], cy7[y]
        s8y, c8y = sy8[y], cy8[y]
        s9y, c9y = sy9[y], cy9[y]
        for x in range(sz):
            k0 = cx0[x] * c0y - sx0[x] * s0y
            k1 = cx1[x] * c1y - sx1[x] * s1y
            k2 = cx2[x] * c2y - sx2[x] * s2y
            k3 = cx3[x] * c3y - sx3[x] * s3y
            k4 = cx4[x] * c4y - sx4[x] * s4y
            k5 = cx5[x] * c5y - sx5[x] * s5y
            k6 = cx6[x] * c6y - sx6[x] * s6y
            k7 = cx7[x] * c7y - sx7[x] * s7y
            k8 = cx8[x] * c8y - sx8[x] * s8y
            k9 = cx9[x] * c9y - sx9[x] * s9y
            dx = wx0 * k0 + wx1 * k1 + wx2 * k2 + wx3 * k3 + wx4 * k4 + wx5 * k5 + wx6 * k6 + wx7 * k7 + wx8 * k8 + wx9 * k9
            dy = wy0 * k0 + wy1 * k1 + wy2 * k2 + wy3 * k3 + wy4 * k4 + wy5 * k5 + wy6 * k6 + wy7 * k7 + wy8 * k8 + wy9 * k9
            nx, ny = -dx, -dy
            inv_l = 1.0 / sqrt(nx * nx + ny * ny + 1.0)
            p_off = row_off + x * 3
            norm_buf[p_off] = int((nx * inv_l * 0.5 + 0.5) * 255.0)
            norm_buf[p_off + 1] = int((ny * inv_l * 0.5 + 0.5) * 255.0)
            norm_buf[p_off + 2] = int((inv_l * 0.5 + 0.5) * 255.0)

    p_wn = out_dir / "T_ww3_water_hq_N.png"
    write_png(p_wn, sz, sz, bytes(norm_buf), channels=3)
    return {"T_ww3_water_hq_N": str(p_wn), "size": [sz, sz], "bytes": p_wn.stat().st_size}


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate WW3 W4 multi-theater GLBs, minimaps, and PBR textures.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory")
    args = parser.parse_args()

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    summary = {
        "out_dir": str(out_dir),
        "theaters": {
            "FuldaGap": build_theater_glb(out_dir / "SM_WW3_Theater_FuldaGap.glb", "SM_WW3_Theater_FuldaGap", sample_fulda_gap),
            "SalangPass": build_theater_glb(out_dir / "SM_WW3_Theater_SalangPass.glb", "SM_WW3_Theater_SalangPass", sample_salang_pass),
        },
        "minimaps": {
            "FuldaGap": generate_orthographic_minimap(out_dir / "T_Minimap_FuldaGap.png", sample_fulda_gap, FULDA_ROADS, "fulda"),
            "SalangPass": generate_orthographic_minimap(out_dir / "T_Minimap_SalangPass.png", sample_salang_pass, SALANG_ROADS, "salang"),
        },
        "road_pbr": generate_road_pbr_textures(out_dir, sz=1024),
        "water_pbr": generate_water_normal_texture(out_dir, sz=1024),
    }

    manifest_path = out_dir / "theaters_manifest.json"
    manifest_path.write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
