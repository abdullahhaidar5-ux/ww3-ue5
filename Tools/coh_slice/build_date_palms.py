"""Generate realistic feathered Desert Date Palm textures (1024x1024) and 3 varied FBX meshes
(SM_DatePalm_01..03) in Blender 5.3 for /Game/Maps/Slice/L_DesertStorm.

Outputs:
  C:/WW3_Build/Tools/coh_slice/generated/palms/
    T_DatePalm_Frond_{BC,N,R}.png   (1024x1024 RGBA cutout, serrated feather leaflets + DX normal)
    T_DatePalm_Bark_{BC,N,R}.png    (1024x1024 seamless fibrous ringed date-palm bark + DX normal)
    SM_DatePalm_01.fbx              (11.2 m graceful curved date palm)
    SM_DatePalm_02.fbx              (13.4 m tall leaning oasis date palm)
    SM_DatePalm_03.fbx              (9.4 m fuller young date palm)
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import bpy
import numpy as np

OUT_DIR = r"C:\WW3_Build\Tools\coh_slice\generated\palms"


def _chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def write_png_rgba8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 4 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 4)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_rgb8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 3)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_gray8(path: str, arr: np.ndarray) -> None:
    h, w = arr.shape
    raw = np.empty((h, w + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def vnoise(x: np.ndarray, y: np.ndarray, seed: int, px: int = 0, py: int = 0) -> np.ndarray:
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx, fy = x - ix, y - iy
    ux, uy = fx * fx * (3.0 - 2.0 * fx), fy * fy * (3.0 - 2.0 * fy)
    ix1, iy1 = ix + 1, iy + 1
    if px > 0:
        ix = np.mod(ix, px); ix1 = np.mod(ix1, px)
    if py > 0:
        iy = np.mod(iy, py); iy1 = np.mod(iy1, py)
    def _h(gx, gy):
        n = gx * np.int64(374761393) + gy * np.int64(668265263) + np.int64(seed * 1442695041)
        n = (n ^ (n >> 13)) * np.int64(1274126177)
        n = n ^ (n >> 16)
        return (n & np.int64(0xFFFFFF)).astype(np.float64) / float(0xFFFFFF) * 2.0 - 1.0
    return (_h(ix, iy) * (1 - ux) + _h(ix1, iy) * ux) * (1 - uy) + (_h(ix, iy1) * (1 - ux) + _h(ix1, iy1) * ux) * uy


def height_to_normal_dx(h: np.ndarray, strength: float = 6.0, wrap: bool = False) -> np.ndarray:
    if wrap:
        dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
        dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    else:
        dy, dx = np.gradient(h)
        dx *= strength; dy *= strength
    nx, ny, nz = -dx, dy, np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    rgb = np.stack([nx * inv * 0.5 + 0.5, ny * inv * 0.5 + 0.5, nz * inv * 0.5 + 0.5], axis=-1)
    return np.clip(np.rint(rgb * 255.0), 0, 255).astype(np.uint8)


def generate_frond_textures(size: int = 1024) -> None:
    """Create crisp 1024x1024 RGBA serrated feather palm frond (base at bottom V=1 in image -> V=0 in Blender UV)."""
    # Row 0 = image top = frond TIP (t=1), row size-1 = image bottom = frond BASE (t=0)
    u = np.linspace(-1.0, 1.0, size)
    v = np.linspace(1.0, 0.0, size)  # v=0 at bottom (base), v=1 at top (tip)
    X, T = np.meshgrid(u, v)

    alpha = np.zeros((size, size), dtype=np.float64)
    height = np.zeros((size, size), dtype=np.float64)
    col = np.zeros((size, size, 3), dtype=np.float64)

    # Central tapered woody rachis spine
    rachis_w = 0.026 * (1.0 - 0.80 * T) + 0.004
    rachis_mask = np.abs(X) <= rachis_w
    rachis_profile = np.clip(1.0 - (X / np.maximum(rachis_w, 1e-4)) ** 2, 0.0, 1.0)
    alpha[rachis_mask] = 1.0
    height[rachis_mask] = 0.65 + 0.35 * np.sqrt(rachis_profile[rachis_mask])
    col_rachis_base = np.array([0.36, 0.32, 0.20])
    col_rachis_mid = np.array([0.32, 0.35, 0.20])
    rc = col_rachis_base[None, None, :] * (1.0 - T[..., None]) + col_rachis_mid[None, None, :] * T[..., None]
    col[rachis_mask] = rc[rachis_mask]

    # Sharp separated lance-shaped feather leaflets (34 pairs, airy sky slits between leaflets!)
    rng = np.random.default_rng(701)
    n_pairs = 34
    for side in (-1.0, 1.0):
        for i in range(n_pairs):
            ft = 0.05 + (i / float(n_pairs - 1)) * 0.90
            ft += float(rng.uniform(-0.005, 0.005))
            if ft > 0.97:
                continue
            env = math.sin(min(1.0, max(0.0, (ft - 0.02) / 0.96)) * math.pi) ** 0.72
            length = (0.20 + 0.76 * env) * float(rng.uniform(0.88, 1.05))
            if ft > 0.80:
                length *= max(0.24, 1.0 - (ft - 0.80) * 3.6)
            # Wider outward feathery splay so real daylight splits separate every leaflet!
            ang_deg = 36.0 + 42.0 * (1.0 - ft) + float(rng.uniform(-3.0, 3.0))
            ang = math.radians(ang_deg)
            dx = side * math.sin(ang)
            dt = math.cos(ang)

            half_w_max = 0.0155 * (0.68 + 0.42 * env)
            s_curv = float(rng.uniform(0.020, 0.055)) * side

            lx0 = side * (0.012 * (1.0 - 0.65 * ft))
            rx = X - lx0
            rt = T - ft
            along = (rx * dx + rt * dt) / max(length, 1e-4)
            perp = (rx * dt - rt * dx) - s_curv * (along ** 2)

            valid_a = (along >= -0.02) & (along <= 1.0)
            a_cl = np.clip(along, 0.0, 1.0)
            blade_w = half_w_max * np.sin(np.power(a_cl, 0.60) * math.pi) * (1.0 - 0.40 * a_cl) + 0.0018 * (1.0 - a_cl)
            inside = valid_a & (np.abs(perp) <= blade_w)
            if not np.any(inside):
                continue

            rel_p = np.abs(perp[inside]) / np.maximum(blade_w[inside], 1e-4)
            h_val = 0.25 + 0.55 * (1.0 - rel_p) + 0.12 * (1.0 - a_cl[inside])

            hue_jit = float(rng.uniform(-0.035, 0.035))
            val_jit = float(rng.uniform(0.86, 1.14))
            c_base = np.array([0.21 + hue_jit, 0.28 + hue_jit * 0.5, 0.14]) * val_jit
            c_mid = np.array([0.28 + hue_jit, 0.34 + hue_jit * 0.4, 0.18]) * val_jit
            c_tip = np.array([0.48, 0.43, 0.28]) * float(rng.uniform(0.92, 1.08))
            if rng.random() < 0.08:
                c_base = np.array([0.39, 0.32, 0.20]) * val_jit
                c_mid = np.array([0.46, 0.39, 0.25]) * val_jit

            aa = a_cl[inside]
            tip_t = np.clip((aa - 0.65) / 0.35, 0.0, 1.0) ** 1.4
            mid_t = np.clip(aa * 1.4, 0.0, 1.0)
            leaf_c = (
                c_base[None, :] * (1.0 - mid_t[:, None])
                + c_mid[None, :] * mid_t[:, None]
            )
            leaf_c = leaf_c * (1.0 - tip_t[:, None]) + c_tip[None, :] * tip_t[:, None]
            # Subtle midrib highlight & edge darkening
            leaf_c *= (0.86 + 0.22 * (1.0 - rel_p))[:, None]

            # Overwrite only where leaflet sits higher or alpha empty
            upd = (alpha[inside] < 0.5) | (h_val > height[inside] - 0.05)
            ys, xs = np.nonzero(inside)
            ys, xs = ys[upd], xs[upd]
            alpha[ys, xs] = 1.0
            height[ys, xs] = h_val[upd]
            col[ys, xs] = leaf_c[upd]

    # Add fine dusty surface grain across opaque pixels
    grain = vnoise(X * 48.0, T * 48.0, seed=719) * 0.05
    opaque = alpha > 0.5
    col[opaque] = np.clip(col[opaque] + grain[opaque, None], 0.02, 0.92)

    # Dilate RGB color into transparent margin so mipmapping never bleeds black halos!
    col_dil = col.copy()
    mask_dil = opaque.copy()
    for _ in range(10):
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sh_m = np.roll(np.roll(mask_dil, dy, axis=0), dx, axis=1)
            sh_c = np.roll(np.roll(col_dil, dy, axis=0), dx, axis=1)
            fill = (~mask_dil) & sh_m
            if np.any(fill):
                col_dil[fill] = sh_c[fill]
                mask_dil[fill] = True

    rgba = np.concatenate([np.clip(col_dil, 0.0, 1.0), np.clip(alpha, 0.0, 1.0)[..., None]], axis=-1)
    write_png_rgba8(os.path.join(OUT_DIR, "T_DatePalm_Frond_BC.png"), np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(OUT_DIR, "T_DatePalm_Frond_N.png"), height_to_normal_dx(height, strength=18.0, wrap=False))
    rough = np.clip(0.76 + 0.14 * (1.0 - height) + grain * 0.6, 0.62, 0.94)
    write_png_gray8(os.path.join(OUT_DIR, "T_DatePalm_Frond_R.png"), np.clip(np.rint(rough * 255.0), 0, 255).astype(np.uint8))
    print(f"Wrote DatePalm Frond textures (opaque coverage: {opaque.mean()*100:.1f}%)")


def generate_bark_textures(size: int = 1024) -> None:
    """Seamless crisp fibrous ringed desert date-palm bark (Phoenix dactylifera)."""
    u = np.linspace(0.0, 1.0, size, endpoint=False)
    v = np.linspace(0.0, 1.0, size, endpoint=False)
    U, V = np.meshgrid(u, v)

    warp_u = vnoise(U * 6.0, V * 12.0, seed=803, px=6, py=12) * 0.035
    warp_v = vnoise(U * 12.0, V * 6.0, seed=809, px=12, py=6) * 0.018
    uw, vw = U + warp_u, V + warp_v

    rows, cols = 10.0, 5.0
    p1 = (uw * cols + vw * rows) * math.pi
    p2 = (-uw * cols + vw * rows) * math.pi
    diamond = np.power(np.abs(np.sin(p1)) * np.abs(np.sin(p2)), 0.55)
    ring_lip = np.power(0.5 + 0.5 * np.cos(2.0 * math.pi * vw * rows), 1.6)
    scar_stub = np.clip(diamond * 0.62 + ring_lip * 0.48, 0.0, 1.0)

    # Crisp multi-scale fibrous bark texture (no blurry smooth gradients!)
    f1 = vnoise(U * 32.0, V * 8.0, seed=811, px=32, py=8)
    f2 = vnoise(U * 96.0, V * 24.0, seed=817, px=96, py=24)
    f3 = vnoise(U * 180.0, V * 60.0, seed=821, px=180, py=60)
    grit = vnoise(U * 48.0, V * 48.0, seed=829, px=48, py=48)
    macro = vnoise(U * 5.0, V * 5.0, seed=839, px=5, py=5)

    fiber = f1 * 0.45 + f2 * 0.35 + f3 * 0.20
    height = scar_stub * 0.58 + fiber * 0.28 + grit * 0.14 + macro * 0.08
    col_crevice = np.array([0.14, 0.11, 0.075])
    col_mid = np.array([0.29, 0.23, 0.165])
    col_dust = np.array([0.46, 0.39, 0.29])

    t_mid = np.clip((height - 0.10) / 0.62, 0.0, 1.0)
    col = col_crevice[None, None, :] * (1.0 - t_mid[..., None]) + col_mid[None, None, :] * t_mid[..., None]
    dust_t = np.clip((scar_stub - 0.48) * 1.15 + fiber * 0.35 + macro * 0.22, 0.0, 0.72)
    col = col * (1.0 - dust_t[..., None]) + col_dust[None, None, :] * dust_t[..., None]
    col = np.clip(col * (0.86 + 0.28 * fiber[..., None] + 0.14 * grit[..., None]), 0.03, 0.85)

    write_png_rgb8(os.path.join(OUT_DIR, "T_DatePalm_Bark_BC.png"), np.clip(np.rint(col * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(OUT_DIR, "T_DatePalm_Bark_N.png"), height_to_normal_dx(height, strength=22.0, wrap=True))
    rough = np.clip(0.88 + 0.08 * grit - 0.05 * dust_t, 0.76, 0.98)
    write_png_gray8(os.path.join(OUT_DIR, "T_DatePalm_Bark_R.png"), np.clip(np.rint(rough * 255.0), 0, 255).astype(np.uint8))
    print("Wrote DatePalm Bark textures")


def _add_frond_ribbon(verts, uvs, faces, mat_indices, mat_idx: int, crown_xyz, yaw, pitch0, droop, length, width, roll=0.0):
    segs = 8
    dx, dy = math.cos(yaw), math.sin(yaw)
    px, py = -dy, dx
    base_vi = len(verts)
    cr, sr = math.cos(roll), math.sin(roll)
    for s in range(segs + 1):
        u = s / float(segs)
        r_out = u * length
        rf = math.cos(pitch0) * r_out
        zf = math.sin(pitch0) * r_out - droop * (u ** 1.85) * length * 0.78
        # Slight upward arch before tip drops
        zf += math.sin(u * math.pi) * length * 0.08
        w = width * (0.85 + 0.20 * math.sin(u * math.pi))
        mx = crown_xyz[0] + dx * rf
        my = crown_xyz[1] + dy * rf
        mz = crown_xyz[2] + zf
        # V-fold cross section (tilted by subtle roll)
        v_drop = -0.22 * w
        # Left edge, center spine, right edge
        for side_u, s_off, z_off in ((0.0, -w, v_drop), (0.5, 0.0, 0.03 * w), (1.0, w, v_drop)):
            ox = s_off * cr - z_off * sr
            oz = s_off * sr + z_off * cr
            verts.append((mx + px * ox, my + py * ox, mz + oz))
            uvs.append((side_u, u))
    for s in range(segs):
        i0 = base_vi + s * 3
        i1 = i0 + 3
        faces.append((i0, i0 + 1, i1 + 1, i1))
        mat_indices.append(mat_idx)
        faces.append((i0 + 1, i0 + 2, i1 + 2, i1 + 1))
        mat_indices.append(mat_idx)


def build_palm_variant(name: str, seed: int, height: float, lean_x: float, lean_y: float, n_tiers: list[tuple[int, float, float, float, float]], n_dry: int) -> None:
    rng = __import__("random").Random(seed)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    verts = []
    uvs = []
    faces = []
    mat_indices = []

    # Trunk with flared root collar & stepped scaly leaf-scar rings
    rings = 22
    sides = 12
    crown_xyz = (0.0, 0.0, height)
    for r in range(rings + 1):
        t = r / float(rings)
        z = t * height
        # Graceful organic curve
        cx = lean_x * (t ** 1.45) + math.sin(t * 3.1 + seed) * 0.22 * t
        cy = lean_y * (t ** 1.45) + math.cos(t * 2.3 + seed) * 0.14 * t
        flare = 0.20 * ((1.0 - min(1.0, t / 0.14)) ** 2.2)
        base_r = 0.34 - 0.10 * t + flare
        # Stepped collar ring bump every ring
        collar = 0.032 * (1.0 if r % 2 == 0 else -0.45) * (0.4 + 0.6 * t)
        rad = base_r + collar
        if r == rings:
            rad = 0.28  # slight crownshaft bulb
            crown_xyz = (cx, cy, z - 0.10)
        for s in range(sides + 1):
            a = 2.0 * math.pi * (s % sides) / sides
            rj = rad * (1.0 + 0.05 * math.sin(s * 3.0 + r * 2.1))
            verts.append((cx + math.cos(a) * rj, cy + math.sin(a) * rj, z))
            uvs.append((s / float(sides), t * (height / 2.2)))

    stride = sides + 1
    for r in range(rings):
        for s in range(sides):
            a = r * stride + s
            b = a + 1
            c = a + stride + 1
            d = a + stride
            faces.append((a, b, c, d))
            mat_indices.append(0)  # Bark

    # Hanging dry brown dead-frond beard/skirt directly beneath the crown
    skirt_xyz = (crown_xyz[0], crown_xyz[1], crown_xyz[2] - 0.28)
    for f in range(n_dry):
        yaw = 2.0 * math.pi * (f / float(n_dry)) + rng.uniform(-0.18, 0.18)
        _add_frond_ribbon(
            verts, uvs, faces, mat_indices, mat_idx=2,
            crown_xyz=skirt_xyz,
            yaw=yaw,
            pitch0=rng.uniform(-0.62, -0.25),
            droop=rng.uniform(0.75, 1.05),
            length=rng.uniform(2.1, 3.0),
            width=rng.uniform(0.45, 0.62),
            roll=rng.uniform(-0.22, 0.22),
        )

    # Multi-tier arching serrated green fronds
    for ti, (cnt, p0, droop, ln, wd) in enumerate(n_tiers):
        for f in range(cnt):
            yaw = 2.0 * math.pi * (f / float(cnt)) + ti * 0.42 + rng.uniform(-0.16, 0.16)
            _add_frond_ribbon(
                verts, uvs, faces, mat_indices, mat_idx=1,
                crown_xyz=(crown_xyz[0], crown_xyz[1], crown_xyz[2] + ti * 0.16),
                yaw=yaw,
                pitch0=p0 + rng.uniform(-0.12, 0.12),
                droop=droop + rng.uniform(-0.10, 0.12),
                length=ln * rng.uniform(0.88, 1.12),
                width=wd * rng.uniform(0.90, 1.12),
                roll=rng.uniform(-0.28, 0.28),
            )

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            uv_layer.data[li].uv = uvs[vi]

    for mname in ("M_DatePalm_Bark", "M_DatePalm_Frond", "M_DatePalm_DryFrond"):
        mesh.materials.append(bpy.data.materials.new(mname))
    for i, poly in enumerate(mesh.polygons):
        poly.material_index = mat_indices[i]
    mesh.update()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    out_path = os.path.join(OUT_DIR, f"{name}.fbx")
    bpy.ops.export_scene.fbx(
        filepath=out_path,
        use_selection=True,
        apply_unit_scale=True,
        global_scale=1.0,
        axis_forward="-Y",
        axis_up="Z",
        mesh_smooth_type="FACE",
        bake_anim=False,
    )
    tri_est = sum(max(1, len(p.vertices) - 2) for p in mesh.polygons)
    print(f"Exported {name}.fbx: height={height:.1f}m tris={tri_est} size={os.path.getsize(out_path)/1024:.1f} KB")


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    generate_frond_textures(1024)
    generate_bark_textures(1024)
    build_palm_variant(
        "SM_DatePalm_01", seed=101, height=11.2, lean_x=0.85, lean_y=-0.35,
        n_tiers=[(9, 0.22, 0.88, 3.85, 0.92), (9, 0.62, 0.72, 3.55, 0.86), (6, 1.05, 0.56, 2.75, 0.74)],
        n_dry=10,
    )
    build_palm_variant(
        "SM_DatePalm_02", seed=207, height=13.4, lean_x=-1.45, lean_y=0.65,
        n_tiers=[(8, 0.16, 0.96, 4.10, 0.96), (8, 0.56, 0.78, 3.70, 0.88), (6, 0.98, 0.60, 2.90, 0.76)],
        n_dry=12,
    )
    build_palm_variant(
        "SM_DatePalm_03", seed=313, height=9.4, lean_x=0.45, lean_y=0.55,
        n_tiers=[(8, 0.28, 0.82, 3.45, 0.88), (7, 0.68, 0.66, 3.15, 0.80), (5, 1.08, 0.52, 2.45, 0.68)],
        n_dry=8,
    )


if __name__ == "__main__":
    main()
