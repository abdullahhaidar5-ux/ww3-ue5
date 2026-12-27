"""Generate Wave F4 desert environment decals, HESCO wire-mesh textures, oasis wet shoreline ring,
and low-profile sculpted sand-dune berm mesh (SM_DesertDuneBerm.fbx).

Run with Blender 5.3 (generates all PNGs + SM_DesertDuneBerm.fbx):
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python generate_f4_assets.py
Or with Blender's bundled Python (PNGs only):
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" generate_f4_assets.py
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DECAL_DIR = os.path.join(SCRIPT_DIR, "generated", "decals")
MESH_DIR = os.path.join(SCRIPT_DIR, "generated", "meshes")
os.makedirs(DECAL_DIR, exist_ok=True)
os.makedirs(MESH_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Pure-stdlib PNG writers (RGBA8, RGB8, Gray8)
# ---------------------------------------------------------------------------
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


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0 + 1e-9), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def vnoise(x: np.ndarray, y: np.ndarray, seed: int, period_x: int = 0, period_y: int = 0) -> np.ndarray:
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = x - ix
    fy = y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    ix1, iy1 = ix + 1, iy + 1
    if period_x > 0:
        ix = np.mod(ix, period_x)
        ix1 = np.mod(ix1, period_x)
    if period_y > 0:
        iy = np.mod(iy, period_y)
        iy1 = np.mod(iy1, period_y)

    def _h(gx, gy):
        n = gx * np.int64(374761393) + gy * np.int64(668265263) + np.int64(seed * 1442695041)
        n = (n ^ (n >> 13)) * np.int64(1274126177)
        n = n ^ (n >> 16)
        return (n & np.int64(0xFFFFFF)).astype(np.float64) / float(0xFFFFFF) * 2.0 - 1.0

    v00, v10 = _h(ix, iy), _h(ix1, iy)
    v01, v11 = _h(ix, iy1), _h(ix1, iy1)
    v0 = v00 + (v10 - v00) * ux
    v1 = v01 + (v11 - v01) * ux
    return v0 + (v1 - v0) * uy


def fbm(x: np.ndarray, y: np.ndarray, octaves: int = 5, seed: int = 1, tile_px: int = 0, tile_py: int = 0) -> np.ndarray:
    acc = np.zeros_like(x, dtype=np.float64)
    amp, freq, norm = 0.5, 1.0, 0.0
    for i in range(octaves):
        px = int(round(tile_px * freq)) if tile_px > 0 else 0
        py = int(round(tile_py * freq)) if tile_py > 0 else 0
        acc += amp * vnoise(x * freq, y * freq, seed + i * 31, px, py)
        norm += amp
        amp *= 0.5
        freq *= 2.0
    return acc / max(norm, 1e-6)


def height_to_normal_dx(h: np.ndarray, strength: float = 4.0, wrap: bool = False) -> np.ndarray:
    """DirectX tangent-space normal (-Y green channel) for UE 5.8 (flip_green=False)."""
    if wrap:
        dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
        dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    else:
        dy, dx = np.gradient(h)
        dx *= strength
        dy *= strength
    nx = -dx
    ny = dy
    nz = np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    rgb = np.stack([nx * inv * 0.5 + 0.5, ny * inv * 0.5 + 0.5, nz * inv * 0.5 + 0.5], axis=-1)
    return np.clip(np.rint(rgb * 255.0), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------
# 1. Dark High-Contrast Blast Craters & Soot Scorch (T_Decal_Crater / T_Decal_Scorch)
# ---------------------------------------------------------------------------
def gen_high_contrast_crater(name: str, size: int = 1024, seed: int = 401, heavy: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r_raw = np.hypot(X, Y)

    # Off-center blast origin + moderate warp so pit stays a cohesive blast crater (not fragmented!)
    xs = (X + 0.04) * 1.06 + Y * 0.08
    ys = (Y - 0.03) * 0.95 - X * 0.07
    wx = fbm(X * 2.8 + 1.4, Y * 2.8 - 2.1, 4, seed=seed) * 0.14 + fbm(X * 7.5 - 1.2, Y * 7.5 + 2.7, 3, seed=seed + 13) * 0.06
    wy = fbm(X * 2.8 - 2.8, Y * 2.8 + 1.5, 4, seed=seed + 29) * 0.14 + fbm(X * 7.5 + 2.3, Y * 7.5 - 1.1, 3, seed=seed + 41) * 0.06
    xw = xs + wx
    yw = ys + wy
    r_w = np.hypot(xw, yw)
    ang = np.arctan2(yw, xw)

    # Dramatic jagged asymmetrical radial soot starburst rays shooting continuously from core!
    ca, sa = np.cos(ang), np.sin(ang)
    ray_main = 0.5 + 0.5 * fbm(ca * 4.6 + 1.7, sa * 4.6 - 2.3, 4, seed=seed + 59)
    ray_fine = 0.5 + 0.5 * fbm(ca * 13.0 - 3.1, sa * 13.0 + 1.9, 3, seed=seed + 73)
    # Sharp spiky directional soot fingers radiating unevenly to r=0.50..0.92
    starburst = np.clip(0.55 * (ray_main ** 0.85) + 0.55 * (ray_fine ** 1.15), 0.0, 1.0)
    ray_reach = 0.44 + 0.48 * starburst

    grit = fbm(X * 24.0, Y * 24.0, 5, seed=seed + 89)
    rubble = np.clip(fbm(X * 36.0 + wx * 3.0, Y * 36.0 + wy * 3.0, 4, seed=seed + 107) * 1.35 + 0.20, 0.0, 1.0)
    chunk_mask = smoothstep(0.56, 0.84, rubble) * smoothstep(0.18, 0.38, r_w) * (1.0 - smoothstep(0.55, 0.86, r_raw))

    # Full cohesive deep charred charcoal center pit + continuous jagged radial soot starburst + broken dark soil rim
    pit_core = 1.0 - smoothstep(0.10, 0.42 if heavy else 0.34, r_w)
    soot_streaks = (1.0 - smoothstep(0.14, ray_reach, r_w)) * (0.64 + 0.48 * starburst) * (0.82 + 0.28 * grit)
    dark_rubble_rim = np.exp(-((r_w - 0.42) / 0.18) ** 2) * (0.68 + 0.42 * rubble) * (0.72 + 0.38 * starburst)
    outer_ash = (1.0 - smoothstep(0.24, 0.90, r_w)) * (0.48 + 0.52 * starburst) * (0.70 + 0.30 * grit)

    # Deep high-contrast charred charcoal / dark burnt earth palette (ZERO pale clay saucer!)
    col_pit = np.array([0.028, 0.024, 0.020]) if heavy else np.array([0.044, 0.038, 0.032])
    col_soot = np.array([0.075, 0.064, 0.052])
    col_rubble = np.array([0.165, 0.135, 0.102])
    col_soil = np.array([0.24, 0.195, 0.145])
    col_clod = np.array([0.10, 0.085, 0.068])

    rgb = col_soil[None, None, :] * (0.84 + 0.30 * grit[..., None])
    r_m = np.clip(dark_rubble_rim * 0.96, 0.0, 1.0)
    rgb = rgb * (1.0 - r_m[..., None]) + col_rubble[None, None, :] * r_m[..., None]
    s_m = np.clip(soot_streaks * (0.96 if heavy else 0.86), 0.0, 1.0)
    rgb = rgb * (1.0 - s_m[..., None]) + col_soot[None, None, :] * s_m[..., None]
    c_m = np.clip(pit_core * 1.15 + (starburst - 0.45) * 0.55 * (1.0 - smoothstep(0.18, 0.62, r_w)), 0.0, 1.0)
    pit_var = col_pit[None, None, :] * (0.85 + 0.40 * np.clip(grit + 0.5, 0.0, 1.0)[..., None])
    rgb = rgb * (1.0 - c_m[..., None]) + pit_var * c_m[..., None]
    rgb = rgb * (1.0 - (chunk_mask * 0.58)[..., None]) + col_clod[None, None, :] * (chunk_mask * 0.58)[..., None]

    # Rich cohesive feathered outer alpha (continuous blast starburst fading smoothly before border!)
    border_fade = 1.0 - smoothstep(0.62, 0.96, r_raw + (wx + wy) * 0.12)
    a_raw = np.maximum(
        pit_core * 1.20,
        np.maximum(soot_streaks * (1.05 if heavy else 0.92), np.maximum(dark_rubble_rim * 0.85, outer_ash * 0.52)),
    )
    a_raw += chunk_mask * 0.30
    alpha = np.clip(a_raw, 0.0, 0.98) * border_fade

    height = -0.95 * pit_core + 0.42 * dark_rubble_rim + 0.20 * chunk_mask - 0.18 * soot_streaks * (1.0 - pit_core) + 0.09 * grit
    rough = np.clip(0.91 + 0.07 * grit - 0.03 * dark_rubble_rim, 0.82, 0.99)

    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), np.clip(alpha, 0.0, 1.0)[..., None]], axis=-1)
    write_png_rgba8(os.path.join(DECAL_DIR, f"{name}_A.png"), np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(DECAL_DIR, f"{name}_N.png"), height_to_normal_dx(height, 30.0, wrap=False))
    write_png_gray8(os.path.join(DECAL_DIR, f"{name}_R.png"), np.clip(np.rint(rough * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote {name}_{{A,N,R}}.png (max_a={alpha.max():.3f}, cov>0.2={(alpha>0.2).mean()*100:.1f}%)")


# ---------------------------------------------------------------------------
# 2. Terrain-Only CoH Dashed Frontline Decal (T_Decal_FrontlineDash.png, 512x128)
# ---------------------------------------------------------------------------
def gen_frontline_dash(w: int = 512, h: int = 128) -> None:
    u = np.linspace(0.0, 1.0, w, endpoint=False)
    v = np.linspace(0.0, 1.0, h, endpoint=False)
    U, V = np.meshgrid(u, v)

    # 4 crisp horizontal military dashes along U (tiles seamlessly across U!)
    n_dashes = 4.0
    du = (U * n_dashes) % 1.0  # [0..1) per dash period
    # Rounded capsule-like dash spanning du in [0.13..0.81], centered at v=0.50 spanning [0.26..0.74]
    cx = np.clip(du, 0.22, 0.72)
    dx = (du - cx) * (w / n_dashes)
    dy = (V - 0.50) * h
    # Pill distance in pixel units (half-width ~24px)
    dist_px = np.hypot(dx, dy)
    pill = 1.0 - smoothstep(18.0, 27.0, dist_px)

    # Soft feathered transverse edge across V so stripe never looks like a harsh UI sticker
    v_feather = smoothstep(0.08, 0.28, V) * (1.0 - smoothstep(0.72, 0.92, V))

    # Subtle desert sand-grit grunge break-up in alpha (tileable in U!)
    grit_lg = 0.5 + 0.5 * fbm(U * 16.0, V * 4.0, 4, seed=511, tile_px=16, tile_py=0)
    grit_sm = 0.5 + 0.5 * fbm(U * 48.0, V * 12.0, 3, seed=523, tile_px=48, tile_py=0)
    # Eroded sandy edges + subtle painted-on-sand speckle breakup
    edge_erode = smoothstep(0.18, 0.72, pill - (grit_lg - 0.45) * 0.22 - (grit_sm - 0.5) * 0.14)
    grunge = 0.80 + 0.20 * smoothstep(0.22, 0.78, grit_sm)
    alpha = np.clip(edge_erode * v_feather * grunge, 0.0, 1.0)

    # Clean white RGB (slight organic tone variation 0.92..1.0 so Blue/Red material tint stays crisp!)
    tone = 0.92 + 0.08 * grit_lg
    rgb = np.stack([tone, tone, tone], axis=-1)
    rgba = np.concatenate([rgb, alpha[..., None]], axis=-1)
    out = os.path.join(DECAL_DIR, "T_Decal_FrontlineDash.png")
    write_png_rgba8(out, np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote T_Decal_FrontlineDash.png ({w}x{h}, cov>0.2={(alpha>0.2).mean()*100:.1f}%)")


# ---------------------------------------------------------------------------
# 3. Gritty Galvanized Wire-Mesh HESCO Barrier Texture (1024x1024 BC, N, ORM)
# ---------------------------------------------------------------------------
def gen_hesco_wire_mesh(res: int = 1024) -> None:
    u = np.linspace(0.0, 1.0, res, endpoint=False)
    v = np.linspace(0.0, 1.0, res, endpoint=False)
    U, V = np.meshgrid(u, v)

    # 8x8 galvanized welded-wire mesh cage cells (tileable!)
    cells = 8.0
    fu = (U * cells) % 1.0
    fv = (V * cells) % 1.0

    # Bulging burlap/geotextile sandbag fill inside each steel mesh square!
    bulge = np.sin(fu * math.pi) * np.sin(fv * math.pi)
    bulge = np.clip(bulge, 0.0, 1.0) ** 0.75

    # Coarse woven burlap/geotextile cloth grain + dusty desert fill variation
    weave_u = 0.5 + 0.5 * np.sin(U * 2.0 * math.pi * 160.0)
    weave_v = 0.5 + 0.5 * np.sin(V * 2.0 * math.pi * 160.0)
    burlap_weave = 0.55 * weave_u + 0.45 * weave_v
    n_mac = 0.5 + 0.5 * fbm(U * 6.0, V * 6.0, 5, seed=601, tile_px=6, tile_py=6)
    n_grit = 0.5 + 0.5 * fbm(U * 24.0, V * 24.0, 4, seed=617, tile_px=24, tile_py=24)
    n_rust = 0.5 + 0.5 * fbm(U * 12.0, V * 12.0, 4, seed=631, tile_px=12, tile_py=12)

    # Burlap base color (sun-baked dusty desert khaki-burlap with pillow shading & seam darkening)
    col_burlap_hi = np.array([0.62, 0.54, 0.41])
    col_burlap_lo = np.array([0.43, 0.36, 0.26])
    col_dirt = np.array([0.32, 0.26, 0.18])
    burlap = col_burlap_lo[None, None, :] * (1.0 - n_mac[..., None]) + col_burlap_hi[None, None, :] * n_mac[..., None]
    burlap *= (0.86 + 0.22 * bulge[..., None]) * (0.91 + 0.14 * burlap_weave[..., None])
    # Gritty sand/dust stain streaks & lower-half damp dust accumulation
    stain = smoothstep(0.55, 0.85, n_grit) * 0.28 + smoothstep(0.55, 0.98, V) * 0.24
    burlap = burlap * (1.0 - stain[..., None]) + col_dirt[None, None, :] * stain[..., None]

    # Galvanized welded-wire cage grid (crisp thick 3D wires + weld nodes + cast drop shadow on burlap!)
    du_w = np.minimum(fu, 1.0 - fu)
    dv_w = np.minimum(fv, 1.0 - fv)
    # Slight organic bend in wires
    wire_jit = (n_grit - 0.5) * 0.008
    wire_v = 1.0 - smoothstep(0.030, 0.056, du_w + wire_jit)
    wire_h = 1.0 - smoothstep(0.030, 0.056, dv_w - wire_jit)
    # Also add vertical helical coil seam at cell boundaries (classic HESCO join spiral!)
    wire_mask = np.maximum(wire_v, wire_h)
    weld_node = (1.0 - smoothstep(0.05, 0.10, np.hypot(du_w, dv_w))) * 0.95
    wire_total = np.clip(np.maximum(wire_mask, weld_node), 0.0, 1.0)

    # Cast drop-shadow offset down-right on burlap behind wires so grid reads unmistakably at RTS zoom!
    sh_u = np.minimum(((U - 0.008) * cells) % 1.0, 1.0 - (((U - 0.008) * cells) % 1.0))
    sh_v = np.minimum(((V - 0.011) * cells) % 1.0, 1.0 - (((V - 0.011) * cells) % 1.0))
    wire_shadow = np.maximum(1.0 - smoothstep(0.032, 0.082, sh_u), 1.0 - smoothstep(0.032, 0.082, sh_v))
    wire_shadow *= (1.0 - wire_total)
    burlap *= (1.0 - 0.52 * wire_shadow[..., None])

    # Wire color: galvanized weathered zinc-steel with subtle desert dust & light rust spots
    wire_profile = np.maximum(
        np.clip(1.0 - du_w / 0.056, 0.0, 1.0),
        np.clip(1.0 - dv_w / 0.056, 0.0, 1.0),
    )
    col_galv = np.array([0.48, 0.49, 0.48])
    col_rust = np.array([0.36, 0.19, 0.11])
    rust_m = smoothstep(0.62, 0.84, n_rust) * 0.65
    wire_col = (col_galv[None, None, :] * (1.0 - rust_m[..., None]) + col_rust[None, None, :] * rust_m[..., None])
    wire_col *= (0.65 + 0.50 * wire_profile[..., None])

    rgb = burlap * (1.0 - wire_total[..., None]) + wire_col * wire_total[..., None]
    height = (0.42 * bulge + 0.12 * burlap_weave + 0.08 * n_grit) * (1.0 - wire_total) + (0.65 + 0.35 * wire_profile + 0.15 * weld_node) * wire_total
    ao = np.clip(0.56 + 0.42 * bulge - 0.38 * wire_shadow + 0.20 * wire_total, 0.25, 1.0)
    rough = np.clip((0.91 + 0.06 * n_grit) * (1.0 - wire_total) + (0.40 + 0.30 * rust_m) * wire_total, 0.28, 0.99)
    metal = np.clip(0.84 * wire_total * (1.0 - 0.65 * rust_m), 0.0, 1.0)

    orm = np.stack([ao, rough, metal], axis=-1)
    write_png_rgb8(os.path.join(DECAL_DIR, "T_Kit_Hesco_F4_BC.png"), np.clip(np.rint(rgb * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(DECAL_DIR, "T_Kit_Hesco_F4_N.png"), height_to_normal_dx(height, 14.0, wrap=True))
    write_png_rgb8(os.path.join(DECAL_DIR, "T_Kit_Hesco_F4_ORM.png"), np.clip(np.rint(orm * 255.0), 0, 255).astype(np.uint8))
    print("  Wrote T_Kit_Hesco_F4_{BC,N,ORM}.png (1024x1024 galvanized wire mesh over bulging burlap)")


# ---------------------------------------------------------------------------
# 4. Dark Wet-Sand Oasis Shoreline Ring Decal (T_Decal_OasisWetRim.png, 1024x1024)
# ---------------------------------------------------------------------------
def gen_oasis_wet_rim(size: int = 1024) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r_raw = np.hypot(X, Y)
    ang = np.arctan2(Y, X)

    # Irregular organic shoreline wobble (matches natural desert pond bank, NOT a geometric ellipse!)
    wob = 0.065 * fbm(np.cos(ang) * 3.0 + 2.1, np.sin(ang) * 3.0 - 1.4, 4, seed=701)
    wob += 0.032 * fbm(X * 6.5, Y * 6.5, 4, seed=719)
    r_w = r_raw + wob

    grit = 0.5 + 0.5 * fbm(X * 22.0, Y * 22.0, 5, seed=733)
    mud_mottle = 0.5 + 0.5 * fbm(X * 9.0 + 3.0, Y * 9.0 - 2.0, 4, seed=751)

    # Ring band spanning r_w = 0.58..0.94: darkest saturated mud right at waterline (~0.70..0.80),
    # feathering softly inward into water & softly outward into dry golden sand!
    inner_f = smoothstep(0.54, 0.72, r_w)
    outer_f = 1.0 - smoothstep(0.78, 0.94, r_w)
    ring = inner_f * outer_f
    # Extra wet band right along inner waterline edge
    wet_core = smoothstep(0.60, 0.72, r_w) * (1.0 - smoothstep(0.75, 0.86, r_w))

    col_wet_mud = np.array([0.085, 0.072, 0.052])   # Deep dark saturated shoreline mud
    col_damp_sand = np.array([0.19, 0.16, 0.115])   # Damp transitional wet sand
    col_silt = np.array([0.13, 0.115, 0.082])       # Olive-brown organic waterline silt

    rgb = col_damp_sand[None, None, :] * (0.84 + 0.30 * grit[..., None])
    rgb = rgb * (1.0 - mud_mottle[..., None] * 0.45) + col_silt[None, None, :] * (mud_mottle[..., None] * 0.45)
    rgb = rgb * (1.0 - wet_core[..., None] * 0.78) + col_wet_mud[None, None, :] * (wet_core[..., None] * 0.78)

    alpha = np.clip(ring * (0.72 + 0.38 * mud_mottle) + wet_core * 0.32, 0.0, 0.96)
    alpha *= (1.0 - smoothstep(0.90, 0.985, r_raw))

    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), alpha[..., None]], axis=-1)
    out = os.path.join(DECAL_DIR, "T_Decal_OasisWetRim.png")
    write_png_rgba8(out, np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote T_Decal_OasisWetRim.png ({size}x{size}, cov>0.2={(alpha>0.2).mean()*100:.1f}%)")


# ---------------------------------------------------------------------------
# 5. Low-Profile Sculpted Sand-Dune Berm FBX (SM_DesertDuneBerm.fbx, Blender only)
# ---------------------------------------------------------------------------
def gen_dune_berm_fbx() -> None:
    try:
        import bpy
    except ImportError:
        print("  (Skipping SM_DesertDuneBerm.fbx — run under Blender to export FBX)")
        return

    bpy.ops.wm.read_factory_settings(use_empty=True)
    # 28m long x 12m wide wind-sculpted desert sand dune berm, peak +1.35m, edges tucked down to -0.24m!
    nx, ny = 36, 20
    half_x, half_y = 14.0, 6.0
    verts = []
    uvs = []
    for iy in range(ny + 1):
        vy_n = (iy / ny) * 2.0 - 1.0  # -1..1
        y = vy_n * half_y
        for ix in range(nx + 1):
            vx_n = (ix / nx) * 2.0 - 1.0  # -1..1
            x = vx_n * half_x
            # Subtle S-curve crescent ridge along X
            y_curve = y - 1.15 * math.sin(vx_n * math.pi * 0.85)
            yn = y_curve / half_y
            # Asymmetric dune profile: gentle windward slope (-Y), steeper leeward slip-face (+Y)
            if yn < 0.15:
                cross = max(0.0, math.cos(((yn - 0.15) / 1.15) * math.pi * 0.5)) ** 1.45
            else:
                cross = max(0.0, math.cos(((yn - 0.15) / 0.85) * math.pi * 0.5)) ** 1.85
            along = max(0.0, math.cos(vx_n * math.pi * 0.5)) ** 1.35
            # Natural wind-ripple undulation
            rip = 0.08 * math.sin(x * 0.65 + y * 0.40) + 0.05 * math.cos(x * 1.15 - y * 0.85)
            edge_d = max(abs(vx_n), abs(vy_n))
            skirt = -0.26 * max(0.0, (edge_d - 0.62) / 0.38) ** 1.6
            z = 1.35 * along * cross + rip * along * cross + skirt
            if ix in (0, nx) or iy in (0, ny):
                z = -0.26
            verts.append((x, y, z))
            uvs.append((ix / nx, iy / ny))

    faces = []
    stride = nx + 1
    for iy in range(ny):
        for ix in range(nx):
            v0 = iy * stride + ix
            v1 = v0 + 1
            v2 = v1 + stride
            v3 = v0 + stride
            faces.append((v0, v1, v2, v3))

    mesh = bpy.data.meshes.new("SM_DesertDuneBerm")
    mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            uv_layer.data[li].uv = uvs[mesh.loops[li].vertex_index]
    mesh.update()

    obj = bpy.data.objects.new("SM_DesertDuneBerm", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(bpy.data.materials.new("M_DesertGround"))

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    out_path = os.path.join(MESH_DIR, "SM_DesertDuneBerm.fbx")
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
    print(f"  Exported {out_path} ({len(verts)} verts, {len(faces)} faces)")


def main() -> None:
    print("=== GENERATE F4 DESERT ASSETS START ===")
    gen_high_contrast_crater("T_Decal_Crater", 1024, seed=401, heavy=True)
    gen_high_contrast_crater("T_Decal_Scorch", 1024, seed=457, heavy=False)
    gen_frontline_dash(512, 128)
    gen_hesco_wire_mesh(1024)
    gen_oasis_wet_rim(1024)
    gen_dune_berm_fbx()
    print("=== GENERATE F4 DESERT ASSETS COMPLETE ===")


if __name__ == "__main__":
    main()
