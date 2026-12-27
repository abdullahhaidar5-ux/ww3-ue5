"""Build compact 2048x2048 UE5-ready PBR texture sets (BaseColor sRGB, Normal DX -Y, ORM linear)
for the Desert Storm modular kit using real CC0 source maps in _Staging/CC0/textures.

Runs inside Blender 5.3 headless (uses numpy + bpy.data.images for loading, pure stdlib PNG writer
so sRGB/linear encoding is 100% bit-exact with zero Blender save-gamma ambiguity):
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P build_textures.py
"""
from __future__ import annotations

import os
import struct
import zlib
import numpy as np
import bpy

CC0_ROOT = r"C:\WW3_Build\_Staging\CC0\textures"
OUT_DIR = r"C:\WW3_Build\Tools\coh_kit\out\textures"
PREVIEW_DIR = r"C:\WW3_Build\Tools\coh_kit\previews"
RES = 2048

os.makedirs(OUT_DIR, exist_ok=True)
os.makedirs(PREVIEW_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Fast exact PNG writer (8-bit RGB, filter 0) + sRGB/linear conversions
# ---------------------------------------------------------------------------
def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def save_png_rgb_u8(path: str, arr_hwc: np.ndarray) -> None:
    """Write HxWx3 uint8 array (row 0 = TOP of image) as exact RGB PNG."""
    h, w, c = arr_hwc.shape
    assert c == 3
    if arr_hwc.dtype != np.uint8:
        arr_hwc = np.clip(arr_hwc, 0, 255).astype(np.uint8)
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr_hwc.reshape(h, w * 3)
    idat = zlib.compress(raw.tobytes(), level=6)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def srgb_to_lin(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.04045, x / 12.92, ((x + 0.055) / 1.055) ** 2.4)


def lin_to_srgb(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * (x ** (1.0 / 2.4)) - 0.055)


def load_raw_rgb(rel_path: str, size: int = RES) -> np.ndarray:
    """Load PNG via Blender in Non-Color mode -> returns exact raw [0..1] float32 array, row 0 = TOP."""
    full = os.path.join(CC0_ROOT, rel_path)
    img = bpy.data.images.load(full, check_existing=False)
    img.colorspace_settings.name = "Non-Color"
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    bpy.data.images.remove(img)
    arr = buf.reshape(h, w, 4)[::-1, :, :3].copy()  # flip Blender bottom-up -> top-down
    if w != size or h != size:
        # simple nearest/bilinear resize via indexing
        ys = (np.linspace(0, h - 1, size)).astype(np.int32)
        xs = (np.linspace(0, w - 1, size)).astype(np.int32)
        arr = arr[ys[:, None], xs[None, :], :]
    return arr


def tile_img(arr: np.ndarray, rx: int, ry: int) -> np.ndarray:
    """Tile HxWx3 image rx times horizontally and ry vertically, preserving RESxRES."""
    h, w, c = arr.shape
    ys = (np.arange(h) * ry) % h
    xs = (np.arange(w) * rx) % w
    return arr[ys[:, None], xs[None, :], :]


def load_set(folder: str, prefix: str, kind: str = "ph", tile: tuple[int, int] = (1, 1)) -> dict:
    """Load CC0 texture set in linear albedo, DX normal [-1..1], AO, Roughness, Metallic."""
    if kind == "ph":
        diff_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_diff_2k.png"))
        nor_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_nor_gl_2k.png"))
        rough_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_rough_2k.png"))[:, :, 0]
        ao_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_ao_2k.png"))[:, :, 0]
        mp = os.path.join(CC0_ROOT, folder, f"{prefix}_metal_2k.png")
        metal_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_metal_2k.png"))[:, :, 0] if os.path.exists(mp) else np.zeros_like(rough_raw)
        # Convert OpenGL (+Y) -> DirectX (-Y)
        nx = nor_raw[:, :, 0] * 2.0 - 1.0
        ny = (1.0 - nor_raw[:, :, 1]) * 2.0 - 1.0
        nz = nor_raw[:, :, 2] * 2.0 - 1.0
        nvec = np.stack([nx, ny, nz], axis=-1)
    else:  # ambientCG
        diff_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_2K-PNG_Color.png"))
        nor_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_2K-PNG_NormalDX.png"))
        rough_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_2K-PNG_Roughness.png"))[:, :, 0]
        ao_raw = load_raw_rgb(os.path.join(folder, f"{prefix}_2K-PNG_AmbientOcclusion.png"))[:, :, 0]
        metal_raw = np.zeros_like(rough_raw)
        nvec = nor_raw * 2.0 - 1.0

    alb_lin = srgb_to_lin(diff_raw)
    if tile != (1, 1):
        alb_lin = tile_img(alb_lin, tile[0], tile[1])
        nvec = tile_img(nvec, tile[0], tile[1])
        rough_raw = tile_img(rough_raw[:, :, None], tile[0], tile[1])[:, :, 0]
        ao_raw = tile_img(ao_raw[:, :, None], tile[0], tile[1])[:, :, 0]
        metal_raw = tile_img(metal_raw[:, :, None], tile[0], tile[1])[:, :, 0]
    return {"alb": alb_lin, "n": nvec, "ao": ao_raw, "rough": rough_raw, "metal": metal_raw}


# ---------------------------------------------------------------------------
# Fast tileable procedural noise (periodic value noise + fBM)
# ---------------------------------------------------------------------------
def _periodic_value_noise(res: int, freq: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((freq, freq), dtype=np.float32)
    t = np.linspace(0, freq, res, endpoint=False, dtype=np.float32)
    i0 = np.floor(t).astype(np.int32)
    i1 = (i0 + 1) % freq
    f = t - i0
    u = f * f * (3.0 - 2.0 * f)
    v00 = grid[i0[:, None], i0[None, :]]
    v10 = grid[i0[:, None], i1[None, :]]
    v01 = grid[i1[:, None], i0[None, :]]
    v11 = grid[i1[:, None], i1[None, :]]
    r0 = v00 * (1.0 - u[None, :]) + v10 * u[None, :]
    r1 = v01 * (1.0 - u[None, :]) + v11 * u[None, :]
    return r0 * (1.0 - u[:, None]) + r1 * u[:, None]


def fbm(res: int = RES, octaves: tuple[int, ...] = (4, 8, 16, 32, 64), seed: int = 10) -> np.ndarray:
    out = np.zeros((res, res), dtype=np.float32)
    w_sum = 0.0
    amp = 1.0
    for idx, fr in enumerate(octaves):
        out += _periodic_value_noise(res, fr, seed + idx * 31) * amp
        w_sum += amp
        amp *= 0.5
    return out / w_sum


def streak_noise(res: int = RES, fx: int = 24, fy: int = 4, seed: int = 77) -> np.ndarray:
    """Vertical streaking noise for rain/rust/soot drips."""
    rng = np.random.default_rng(seed)
    grid = rng.random((fy, fx), dtype=np.float32)
    ty = np.linspace(0, fy, res, endpoint=False, dtype=np.float32)
    tx = np.linspace(0, fx, res, endpoint=False, dtype=np.float32)
    iy0 = np.floor(ty).astype(np.int32); iy1 = (iy0 + 1) % fy; fy_ = ty - iy0
    ix0 = np.floor(tx).astype(np.int32); ix1 = (ix0 + 1) % fx; fx_ = tx - ix0
    uy = fy_ * fy_ * (3.0 - 2.0 * fy_)
    ux = fx_ * fx_ * (3.0 - 2.0 * fx_)
    v00 = grid[iy0[:, None], ix0[None, :]]
    v10 = grid[iy0[:, None], ix1[None, :]]
    v01 = grid[iy1[:, None], ix0[None, :]]
    v11 = grid[iy1[:, None], ix1[None, :]]
    return (v00 * (1 - ux[None, :]) + v10 * ux[None, :]) * (1 - uy[:, None]) + (v01 * (1 - ux[None, :]) + v11 * ux[None, :]) * uy[:, None]


def height_to_normal_dx(h: np.ndarray, strength: float = 2.0) -> np.ndarray:
    """Convert top-down heightmap [0..1] to DirectX (-Y down) normal vector [-1..1]."""
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    # Right-handed X right, DX Y down (+row increases Y)
    nx = -dx
    ny = -dy
    nz = np.ones_like(h)
    ln = np.sqrt(nx * nx + ny * ny + nz * nz) + 1e-6
    return np.stack([nx / ln, ny / ln, nz / ln], axis=-1)


def blend_normal(n1: np.ndarray, n2: np.ndarray, w2: float = 1.0) -> np.ndarray:
    n = np.empty_like(n1)
    n[:, :, 0] = n1[:, :, 0] + n2[:, :, 0] * w2
    n[:, :, 1] = n1[:, :, 1] + n2[:, :, 1] * w2
    n[:, :, 2] = np.maximum(0.05, n1[:, :, 2] * np.maximum(0.05, 1.0 - 0.15 * w2) + (n2[:, :, 2] - 1.0) * 0.5 * w2)
    ln = np.sqrt(np.sum(n * n, axis=-1, keepdims=True)) + 1e-6
    return n / ln


def normalize_n(n: np.ndarray) -> np.ndarray:
    ln = np.sqrt(np.sum(n * n, axis=-1, keepdims=True)) + 1e-6
    return n / ln


def scale_normal(n: np.ndarray, s: float) -> np.ndarray:
    out = n.copy()
    out[:, :, 0] *= s
    out[:, :, 1] *= s
    return normalize_n(out)


def clamp01(a: np.ndarray) -> np.ndarray:
    return np.clip(a, 0.0, 1.0)


def smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0 + 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def recolor_lin(alb: np.ndarray, target_srgb: tuple[float, float, float], contrast: float = 1.0, keep_chroma: float = 0.25) -> np.ndarray:
    """Shift linear albedo toward target sRGB color while preserving luminance texture & micro-variation."""
    lum = 0.2126 * alb[:, :, 0] + 0.7152 * alb[:, :, 1] + 0.0722 * alb[:, :, 2]
    ml = float(np.mean(lum)) + 1e-5
    ratio = np.clip(((lum / ml - 1.0) * contrast + 1.0), 0.18, 2.2)
    tgt = np.array(srgb_to_lin(np.array(target_srgb, dtype=np.float32)), dtype=np.float32)
    tinted = ratio[:, :, None] * tgt[None, None, :]
    scaled_src = alb * (np.mean(tgt) / ml)
    return clamp01(tinted * (1.0 - keep_chroma) + scaled_src * keep_chroma)


def apply_ground_dust(
    alb: np.ndarray,
    rough: np.ndarray,
    ao: np.ndarray,
    metal: np.ndarray,
    nvec: np.ndarray,
    noise: np.ndarray,
    dust_height: float = 0.36,
    dust_strength: float = 0.65,
    splash_grime: float = 0.28,
    top_wear: float = 0.12,
    dust_srgb: tuple[float, float, float] = (0.76, 0.66, 0.50),
) -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """V=0 is BOTTOM of UV (row H-1 in top-down array), V=1 is TOP (row 0)."""
    h, w, _ = alb.shape
    v = np.linspace(1.0, 0.0, h, dtype=np.float32)[:, None]  # 1 at top, 0 at bottom
    dust_col = np.array(srgb_to_lin(np.array(dust_srgb, dtype=np.float32)), dtype=np.float32)
    grime_col = np.array(srgb_to_lin(np.array((0.26, 0.22, 0.17), dtype=np.float32)), dtype=np.float32)

    d_mask = smoothstep(dust_height + 0.12 * (noise - 0.5), 0.0, v) * dust_strength
    d_mask = clamp01(d_mask * (0.75 + 0.5 * noise))
    g_mask = smoothstep(0.08 + 0.04 * (noise - 0.5), 0.0, v) * splash_grime
    t_mask = smoothstep(1.0 - 0.12 - 0.05 * (noise - 0.5), 1.0, v) * top_wear

    alb = alb * (1.0 - d_mask[:, :, None]) + dust_col[None, None, :] * d_mask[:, :, None]
    alb = alb * (1.0 - g_mask[:, :, None]) + grime_col[None, None, :] * g_mask[:, :, None]
    alb = clamp01(alb * (1.0 + 0.14 * t_mask[:, :, None]))
    rough = clamp01(rough * (1.0 - d_mask) + 0.94 * d_mask)
    rough = clamp01(rough * (1.0 - 0.12 * g_mask))
    ao = clamp01(ao * (1.0 - 0.28 * g_mask - 0.12 * smoothstep(0.06, 0.0, v)))
    metal = clamp01(metal * (1.0 - d_mask * 0.9))
    return alb, rough, ao, metal


def draw_rect_mask(h: int, w: int, x0: float, y0: float, x1: float, y1: float) -> np.ndarray:
    """Normalized [0..1] top-down coords."""
    ys = np.linspace(0, 1, h, endpoint=False, dtype=np.float32)[:, None]
    xs = np.linspace(0, 1, w, endpoint=False, dtype=np.float32)[None, :]
    return ((xs >= x0) & (xs < x1) & (ys >= y0) & (ys < y1)).astype(np.float32)


def draw_stencil_bars(mask: np.ndarray, x0: int, y0: int, chars: str, scale: int = 8) -> None:
    """Minimal blocky military stencil glyphs (5x7 bitmap font for authentic markings)."""
    FONT = {
        "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
        "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
        "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
        "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
        "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
        "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
        "6": ["01110", "10000", "10000", "11110", "10001", "10001", "01110"],
        "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
        "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
        "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
        "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
        "C": ["01111", "10000", "10000", "10000", "10000", "10000", "01111"],
        "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
        "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
        "F": ["11111", "10000", "10000", "11110", "10000", "10000", "10000"],
        "G": ["01111", "10000", "10000", "10111", "10001", "10001", "01110"],
        "H": ["10001", "10001", "10001", "11111", "10001", "10001", "10001"],
        "I": ["01110", "00100", "00100", "00100", "00100", "00100", "01110"],
        "J": ["00111", "00010", "00010", "00010", "10010", "10010", "01100"],
        "K": ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
        "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
        "M": ["10001", "11011", "10101", "10101", "10001", "10001", "10001"],
        "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
        "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
        "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
        "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
        "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
        "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
        "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
        "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001"],
        "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
        ".": ["00000", "00000", "00000", "00000", "00000", "01100", "01100"],
        " ": ["00000"] * 7,
    }
    cx = x0
    h, w = mask.shape
    for ch in chars:
        bmp = FONT.get(ch.upper(), FONT[" "])
        for ry, row in enumerate(bmp):
            for rx, bit in enumerate(row):
                if bit == "1":
                    ya = max(0, y0 + ry * scale)
                    yb = min(h, y0 + (ry + 1) * scale)
                    xa = max(0, cx + rx * scale)
                    xb = min(w, cx + (rx + 1) * scale)
                    mask[ya:yb, xa:xb] = 1.0
        cx += 6 * scale


def save_pbr_set(name: str, alb_lin: np.ndarray, nvec_dx: np.ndarray, ao: np.ndarray, rough: np.ndarray, metal: np.ndarray, skip_nom: bool = False) -> None:
    bc_u8 = (np.clip(lin_to_srgb(alb_lin), 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_BC.png"), bc_u8)
    if not skip_nom:
        n_u8 = (np.clip(nvec_dx * 0.5 + 0.5, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
        orm = np.stack([clamp01(ao), clamp01(rough), clamp01(metal)], axis=-1)
        orm_u8 = (orm * 255.0 + 0.5).astype(np.uint8)
        save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_N.png"), n_u8)
        save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_ORM.png"), orm_u8)
    print(f"Saved {name} ({'BC only' if skip_nom else 'BC+N+ORM'})")


# ---------------------------------------------------------------------------
# Build all 16 texture sets
# ---------------------------------------------------------------------------
def main() -> None:
    print("=== BUILDING 2K COH DESERT KIT TEXTURES ===")
    n_macro = fbm(RES, (4, 8, 16, 32), seed=11)
    n_fine = fbm(RES, (16, 32, 64, 128), seed=29)
    n_streak = streak_noise(RES, fx=28, fy=4, seed=41)
    n_streak_fine = streak_noise(RES, fx=64, fy=6, seed=53)
    ys = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[:, None]
    xs = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[None, :]

    print("Loading CC0 source packs...")
    conc = load_set("ph_brushed_concrete", "brushed_concrete", "ph", tile=(2, 2))
    dmg_conc = load_set("ph_concrete_floor_damaged_01", "concrete_floor_damaged_01", "ph", tile=(2, 2))
    corr = load_set("ph_corrugated_iron", "corrugated_iron", "ph", tile=(2, 2))
    hess = load_set("ph_hessian_230", "hessian_230", "ph", tile=(3, 3))
    metal = load_set("ph_metal_plate_02", "metal_plate_02", "ph", tile=(2, 2))
    planks = load_set("ph_brown_planks_03", "brown_planks_03", "ph", tile=(1, 1))
    mud = load_set("ph_brown_mud_dry", "brown_mud_dry", "ph", tile=(2, 2))
    dry_g = load_set("ph_dry_ground_01", "dry_ground_01", "ph", tile=(2, 2))
    burned = load_set("ph_burned_ground_01", "burned_ground_01", "ph", tile=(2, 2))
    sand = load_set("acg_Ground098", "Ground098", "acg", tile=(2, 2))
    gravel = load_set("acg_Gravel040", "Gravel040", "acg", tile=(2, 2))

    # 1. T_Kit_PlasterWhite (whitewashed Middle-Eastern plaster over cinderblock)
    block_y = np.abs(np.sin(ys * np.pi * 10.0))
    block_row = np.floor(ys * 10.0)
    block_x = np.abs(np.sin((xs + 0.5 * (block_row % 2.0) / 6.0) * np.pi * 6.0))
    mortar = clamp01((1.0 - smoothstep(0.0, 0.045, block_y)) + (1.0 - smoothstep(0.0, 0.032, block_x)))
    peel = smoothstep(0.64, 0.72, n_macro * 0.7 + n_fine * 0.3) * smoothstep(0.15, 0.65, ys)  # patch reveal
    alb = recolor_lin(conc["alb"], (0.85, 0.81, 0.74), contrast=0.72, keep_chroma=0.18)
    raw_blk = recolor_lin(dmg_conc["alb"], (0.59, 0.54, 0.47), contrast=1.1, keep_chroma=0.22)
    alb = alb * (1.0 - peel[:, :, None]) + raw_blk * peel[:, :, None]
    alb = alb * (1.0 - 0.20 * mortar[:, :, None] * (0.25 + 0.75 * peel[:, :, None]))
    # faint rain streaks from top parapet
    top_streak = smoothstep(0.32, 0.0, ys) * smoothstep(0.45, 0.82, n_streak) * 0.26
    alb = alb * (1.0 - top_streak[:, :, None] * np.array([0.45, 0.50, 0.58])[None, None, :])
    nvec = blend_normal(scale_normal(conc["n"], 0.85), height_to_normal_dx(-peel * 0.7 - mortar * 0.35 * (0.3 + 0.7 * peel), 3.0))
    rough = clamp01(0.84 + 0.10 * (n_fine - 0.5) + 0.08 * peel)
    ao = clamp01(conc["ao"] * (1.0 - 0.25 * peel * mortar))
    met = np.zeros_like(ao)
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.34, dust_strength=0.62, splash_grime=0.22)
    save_pbr_set("T_Kit_PlasterWhite", alb, nvec, ao, rough, met)

    # 2. T_Kit_PlasterRuined (weathered dusty light plaster with LOCALIZED scorch streaks!)
    soot = smoothstep(0.56, 0.84, n_streak * 0.55 + (1.0 - ys) * 0.25 + n_macro * 0.35) * 0.42
    expose = smoothstep(0.46, 0.62, n_macro * 0.65 + n_fine * 0.35) * 0.75
    alb = recolor_lin(conc["alb"], (0.76, 0.72, 0.64), contrast=0.88, keep_chroma=0.18)
    burn_col = recolor_lin(burned["alb"], (0.34, 0.30, 0.26), contrast=1.1, keep_chroma=0.28)
    alb = alb * (1.0 - expose[:, :, None]) + raw_blk * expose[:, :, None]
    alb = alb * (1.0 - soot[:, :, None]) + burn_col * soot[:, :, None]
    alb = alb * (1.0 - 0.24 * mortar[:, :, None] * expose[:, :, None])
    nvec = blend_normal(dmg_conc["n"], height_to_normal_dx(-expose * 0.85 - mortar * 0.45 * expose, 3.6))
    rough = clamp01(0.88 + 0.08 * n_fine)
    ao = clamp01(dmg_conc["ao"] * (1.0 - 0.24 * soot - 0.20 * expose * mortar))
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.40, dust_strength=0.68, splash_grime=0.26, top_wear=0.06)
    save_pbr_set("T_Kit_PlasterRuined", alb, nvec, ao, rough, met)

    # 3. T_Kit_MudPlaster (warm sandy sun-baked adobe/mud plaster — smooth with subtle fissures!)
    alb = recolor_lin(conc["alb"], (0.71, 0.59, 0.44), contrast=0.72, keep_chroma=0.18)
    cracks = smoothstep(0.55, 0.85, n_macro * 0.6 + n_fine * 0.4) * 0.25
    alb2 = recolor_lin(dry_g["alb"], (0.61, 0.50, 0.36), contrast=0.75, keep_chroma=0.20)
    alb = alb * (1.0 - cracks[:, :, None]) + alb2 * cracks[:, :, None]
    # gentle horizontal adobe lift/trowel bands + faint rain streaks
    course = (1.0 - smoothstep(0.0, 0.08, np.abs(np.sin(ys * np.pi * 6.0)))) * 0.10 * n_fine
    mud_streak = smoothstep(0.45, 0.82, n_streak) * 0.16 * (1.0 - ys * 0.5)
    alb = alb * (1.0 - course[:, :, None] - mud_streak[:, :, None])
    nvec = blend_normal(scale_normal(conc["n"], 0.72), scale_normal(dry_g["n"], 0.32))
    rough = clamp01(0.90 + 0.06 * (n_fine - 0.5))
    ao = clamp01(conc["ao"] * 0.75 + dry_g["ao"] * 0.25)
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.38, dust_strength=0.58, splash_grime=0.26)
    save_pbr_set("T_Kit_MudPlaster", alb, nvec, ao, rough, met)

    # 4. T_Kit_ConcreteWall (precast ribbed Bremer/T-wall & compound concrete)
    alb = recolor_lin(conc["alb"], (0.63, 0.60, 0.55), contrast=0.95, keep_chroma=0.20)
    seam_h = (1.0 - smoothstep(0.0, 0.008, np.abs(ys - 0.33))) + (1.0 - smoothstep(0.0, 0.008, np.abs(ys - 0.67)))
    seam_v = (1.0 - smoothstep(0.0, 0.006, np.abs(((xs * 2.0) % 1.0) - 0.5)))
    seam = clamp01(seam_h + seam_v * 0.6)
    # formwork tie holes
    tx = ((xs * 4.0) % 1.0) - 0.5
    ty1 = ys - 0.22; ty2 = ys - 0.55; ty3 = ys - 0.84
    holes = clamp01(
        smoothstep(0.022, 0.009, np.hypot(tx * 0.5, ty1))
        + smoothstep(0.022, 0.009, np.hypot(tx * 0.5, ty2))
        + smoothstep(0.022, 0.009, np.hypot(tx * 0.5, ty3))
    )
    streak_c = smoothstep(0.45, 0.82, n_streak) * 0.22 * (1.0 - ys * 0.4)
    # subtle edge wear lighter concrete at top edge
    edge_light = smoothstep(0.95, 0.995, ys) * 0.25 + smoothstep(0.04, 0.0, ys) * 0.08
    alb = alb * (1.0 - 0.32 * seam[:, :, None] - 0.55 * holes[:, :, None] - streak_c[:, :, None])
    alb = clamp01(alb + edge_light[:, :, None] * np.array([0.15, 0.14, 0.12])[None, None, :])
    # subtle faded tactical stripe near top
    stripe = draw_rect_mask(RES, RES, 0.0, 0.12, 1.0, 0.145) * (0.45 + 0.35 * n_macro)
    alb = alb * (1.0 - 0.35 * stripe[:, :, None]) + srgb_to_lin(np.array([0.48, 0.46, 0.40]))[None, None, :] * (0.35 * stripe[:, :, None])
    nvec = blend_normal(scale_normal(conc["n"], 1.1), height_to_normal_dx(-seam * 0.55 - holes * 0.85, 3.6))
    rough = clamp01(0.84 + 0.10 * conc["rough"] - 0.08 * streak_c)
    ao = clamp01(conc["ao"] * (1.0 - 0.45 * seam - 0.60 * holes))
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.38, dust_strength=0.66, splash_grime=0.30, top_wear=0.18)
    save_pbr_set("T_Kit_ConcreteWall", alb, nvec, ao, rough, met)

    # Fine authentic burlap / canvas plain-weave (replaces ph_hessian_230's dark striped holes!)
    wx = np.sin(xs * np.pi * 220.0)
    wy = np.sin(ys * np.pi * 220.0)
    weave_h = 0.5 + 0.28 * (wx * wy) + 0.22 * (0.5 * np.abs(wx) + 0.5 * np.abs(wy))
    weave_n = height_to_normal_dx(weave_h, 2.4)
    weave_alb_mod = 0.90 + 0.18 * weave_h

    # 5. T_Kit_Hesco (galvanized steel wire grid cage over clean khaki burlap liner!)
    burlap = recolor_lin(conc["alb"], (0.64, 0.56, 0.42), contrast=0.72, keep_chroma=0.14)
    burlap = clamp01(burlap * weave_alb_mod[:, :, None] * (0.90 + 0.20 * n_macro[:, :, None]))
    # 10x12 wire mesh cells across 1 Hesco face (reads crisply from 30-60 m like ref4!)
    gx = np.abs(np.sin(xs * np.pi * 10.0))
    gy = np.abs(np.sin(ys * np.pi * 12.0))
    wire_x = 1.0 - smoothstep(0.025, 0.062, gx)
    wire_y = 1.0 - smoothstep(0.025, 0.062, gy)
    wire = clamp01(np.maximum(wire_x, wire_y))
    # subtle galvanized rim frame (not thick white!)
    frame = clamp01((1.0 - smoothstep(0.008, 0.022, xs)) + (1.0 - smoothstep(0.008, 0.022, 1.0 - xs)) + (1.0 - smoothstep(0.008, 0.022, ys)) + (1.0 - smoothstep(0.008, 0.022, 1.0 - ys)))
    wire_all = clamp01(np.maximum(wire, frame))
    wire_shadow = clamp01(np.roll(wire_all, 6, axis=0) * 0.42 + np.roll(wire_all, 4, axis=1) * 0.22) * (1.0 - wire_all)
    pillow = np.sqrt(np.clip(np.sin(xs * np.pi * 10.0) ** 2 * np.sin(ys * np.pi * 12.0) ** 2, 0.0, 1.0))
    alb = burlap * (0.86 + 0.22 * pillow[:, :, None]) * (1.0 - 0.50 * wire_shadow[:, :, None])
    galv_col = recolor_lin(corr["alb"], (0.78, 0.79, 0.75), contrast=0.5, keep_chroma=0.08)
    alb = alb * (1.0 - wire_all[:, :, None]) + galv_col * wire_all[:, :, None]
    nvec = blend_normal(blend_normal(scale_normal(conc["n"], 0.45), weave_n, 0.75), height_to_normal_dx(wire_all * 0.95 + pillow * 0.32, 4.6))
    rough = clamp01(0.92 * (1.0 - wire_all) + 0.36 * wire_all)
    ao = clamp01(conc["ao"] * (1.0 - 0.40 * wire_shadow) * (0.84 + 0.16 * pillow))
    met = wire_all * 0.88
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.34, dust_strength=0.58, splash_grime=0.26, top_wear=0.06)
    save_pbr_set("T_Kit_Hesco", alb, nvec, ao, rough, met)

    # 6. T_Kit_SandFill (wind-rippled bright ochre desert sand + fine gravel for Hesco tops / rubble)
    sand_alb = recolor_lin(sand["alb"], (0.77, 0.67, 0.51), contrast=0.95, keep_chroma=0.45)
    grav_alb = recolor_lin(gravel["alb"], (0.64, 0.56, 0.44), contrast=1.05, keep_chroma=0.35)
    gb = smoothstep(0.45, 0.78, n_macro * 0.7 + n_fine * 0.3) * 0.35
    alb = sand_alb * (1.0 - gb[:, :, None]) + grav_alb * gb[:, :, None]
    nvec = blend_normal(scale_normal(sand["n"], 1.1), scale_normal(gravel["n"], 0.45))
    rough = clamp01(0.92 + 0.06 * (n_fine - 0.5))
    ao = clamp01(sand["ao"] * (1.0 - gb) + gravel["ao"] * gb)
    save_pbr_set("T_Kit_SandFill", alb, nvec, ao, rough, np.zeros_like(ao))

    # 7. T_Kit_Sandbag (warm sunlit khaki burlap with fine plain-weave + stitched seam ends!)
    alb = recolor_lin(conc["alb"], (0.71, 0.63, 0.48), contrast=0.68, keep_chroma=0.14)
    alb = clamp01(alb * weave_alb_mod[:, :, None])
    stitch_x = (1.0 - smoothstep(0.015, 0.04, xs)) + (1.0 - smoothstep(0.015, 0.04, 1.0 - xs))
    stitch = clamp01(stitch_x)
    alb = alb * (1.0 - 0.28 * stitch[:, :, None])
    alb = clamp01(alb * (0.90 + 0.20 * n_macro[:, :, None]))
    nvec = blend_normal(blend_normal(scale_normal(conc["n"], 0.45), weave_n, 0.9), height_to_normal_dx(-stitch * 0.48, 3.0))
    rough = clamp01(0.92 + 0.06 * (n_fine - 0.5))
    ao = clamp01(conc["ao"] * (1.0 - 0.34 * stitch))
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.28, dust_strength=0.45, splash_grime=0.14, top_wear=0.10)
    save_pbr_set("T_Kit_Sandbag", alb, nvec, ao, rough, np.zeros_like(ao))

    # 8. T_Kit_SteelDark (heavy weathered rusty dark steel: hedgehogs, wire, ladders, rebar, trusses)
    rust_m = smoothstep(0.40, 0.72, n_macro * 0.55 + n_streak * 0.45)
    base_st = recolor_lin(metal["alb"], (0.29, 0.28, 0.26), contrast=1.15, keep_chroma=0.20)
    rust_col = recolor_lin(metal["alb"], (0.42, 0.26, 0.17), contrast=1.25, keep_chroma=0.40)
    alb = base_st * (1.0 - 0.60 * rust_m[:, :, None]) + rust_col * (0.60 * rust_m[:, :, None])
    # faint edge sheen wear near top/bottom UV edges
    edge = clamp01(smoothstep(0.05, 0.0, ys) + smoothstep(0.95, 1.0, ys)) * smoothstep(0.35, 0.7, n_fine)
    alb = clamp01(alb + edge[:, :, None] * np.array([0.16, 0.16, 0.15])[None, None, :])
    nvec = scale_normal(metal["n"], 1.15)
    rough = clamp01(0.42 + 0.44 * rust_m - 0.18 * edge + 0.08 * (n_fine - 0.5))
    ao = metal["ao"]
    met = clamp01(0.86 * (1.0 - 0.68 * rust_m) + 0.15 * edge)
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.28, dust_strength=0.42, splash_grime=0.18, top_wear=0.12)
    save_pbr_set("T_Kit_SteelDark", alb, nvec, ao, rough, met)

    # 9. T_Kit_Wood (weathered sun-bleached desert timber planks & poles)
    alb = recolor_lin(planks["alb"], (0.55, 0.46, 0.34), contrast=0.95, keep_chroma=0.35)
    nvec = scale_normal(planks["n"], 1.15)
    rough = clamp01(0.82 + 0.12 * (planks["rough"] - 0.5))
    ao = planks["ao"]
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.32, dust_strength=0.52, splash_grime=0.22, top_wear=0.10)
    save_pbr_set("T_Kit_Wood", alb, nvec, ao, rough, np.zeros_like(ao))

    # 10. T_Kit_TentCanvas (GP Medium olive-khaki weathered canvas — smooth tight duck cloth!)
    alb = recolor_lin(conc["alb"], (0.48, 0.46, 0.35), contrast=0.50, keep_chroma=0.10)
    alb = clamp01(alb * (0.95 + 0.08 * weave_h[:, :, None]))
    # vertical panel seams & reinforced horizontal eave/ridge strap
    p_seam = 1.0 - smoothstep(0.0, 0.008, np.abs(((xs * 5.0) % 1.0) - 0.5))
    strap = clamp01(draw_rect_mask(RES, RES, 0.0, 0.0, 1.0, 0.04) + draw_rect_mask(RES, RES, 0.0, 0.46, 1.0, 0.50) + draw_rect_mask(RES, RES, 0.0, 0.94, 1.0, 1.0))
    dark_ol = srgb_to_lin(np.array([0.27, 0.27, 0.20]))[None, None, :]
    alb = alb * (1.0 - 0.18 * p_seam[:, :, None])
    alb = alb * (1.0 - 0.65 * strap[:, :, None]) + dark_ol * (0.65 * strap[:, :, None])
    alb = clamp01(alb * (0.92 + 0.16 * n_macro[:, :, None]))
    nvec = blend_normal(scale_normal(weave_n, 0.35), height_to_normal_dx(strap * 0.35 - p_seam * 0.28, 2.5))
    rough = clamp01(0.89 + 0.06 * (n_fine - 0.5))
    ao = clamp01(1.0 - 0.25 * p_seam - 0.15 * strap)
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.36, dust_strength=0.65, splash_grime=0.30, top_wear=0.16)
    save_pbr_set("T_Kit_TentCanvas", alb, nvec, ao, rough, np.zeros_like(ao))

    # 11. T_Kit_Corrugated (galvanized ribbed sheet steel for Quonset / roofs / awnings)
    rib_h = 0.5 + 0.5 * np.sin(xs * np.pi * 48.0)
    lap = 1.0 - smoothstep(0.0, 0.008, np.abs(((ys * 3.0) % 1.0) - 0.5))
    rust_c = smoothstep(0.55, 0.80, n_streak_fine * 0.6 + n_macro * 0.4) * 0.42
    alb = recolor_lin(corr["alb"], (0.62, 0.63, 0.60), contrast=0.9, keep_chroma=0.22)
    alb = alb * (1.0 - rust_c[:, :, None]) + rust_col * rust_c[:, :, None]
    alb = alb * (1.0 - 0.22 * lap[:, :, None]) * (0.92 + 0.16 * rib_h[:, :, None])
    nvec = blend_normal(scale_normal(corr["n"], 0.85), height_to_normal_dx(rib_h * 0.85 - lap * 0.45, 5.0))
    rough = clamp01(0.38 + 0.42 * rust_c + 0.10 * (corr["rough"] - 0.5))
    ao = clamp01(0.84 + 0.16 * rib_h - 0.25 * lap)
    met = clamp01(0.82 * (1.0 - 0.72 * rust_c))
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.30, dust_strength=0.48, splash_grime=0.22, top_wear=0.14)
    save_pbr_set("T_Kit_Corrugated", alb, nvec, ao, rough, met)

    # 12. T_Kit_RefineryMetal (sun-faded off-white industrial tank steel + red-ochre band + weld seams)
    weld_h = 1.0 - smoothstep(0.0, 0.004, np.abs(((ys * 6.0) % 1.0) - 0.5))
    weld_v = 1.0 - smoothstep(0.0, 0.003, np.abs(((xs * 8.0) % 1.0) - 0.5))
    weld = clamp01(weld_h + weld_v * 0.8)
    # Drip refinement on RefineryMetal: toned-down clean weld seams so stencil reads sharp!
    drip = smoothstep(0.62, 0.88, n_streak_fine) * smoothstep(0.05, 0.75, ((ys * 6.0) % 1.0)) * 0.34
    alb = recolor_lin(conc["alb"], (0.74, 0.72, 0.67), contrast=0.65, keep_chroma=0.15)
    # industrial hazard red-oxide band near upper third (row 0.24..0.32 top-down -> V 0.68..0.76)
    band = draw_rect_mask(RES, RES, 0.0, 0.24, 1.0, 0.31)
    band_col = srgb_to_lin(np.array([0.56, 0.24, 0.18]))[None, None, :]
    alb = alb * (1.0 - 0.88 * band[:, :, None]) + band_col * (0.88 * band[:, :, None])
    # stencil "FUEL-04"
    st = np.zeros((RES, RES), dtype=np.float32)
    draw_stencil_bars(st, 320, 740, "FUEL-04", scale=14)
    draw_stencil_bars(st, 1340, 740, "JP-8", scale=14)
    st *= (0.75 + 0.25 * n_fine)
    alb = alb * (1.0 - 0.75 * st[:, :, None]) + srgb_to_lin(np.array([0.16, 0.15, 0.14]))[None, None, :] * (0.75 * st[:, :, None])
    alb = alb * (1.0 - drip[:, :, None]) + rust_col * drip[:, :, None]
    alb = alb * (1.0 - 0.22 * weld[:, :, None])
    nvec = blend_normal(scale_normal(metal["n"], 0.45), height_to_normal_dx(weld * 0.45, 3.0))
    rough = clamp01(0.46 + 0.38 * drip + 0.10 * (n_fine - 0.5))
    ao = clamp01(1.0 - 0.26 * weld)
    met = clamp01(0.28 + 0.35 * (1.0 - drip) * 0.3)
    alb, rough, ao, met = apply_ground_dust(alb, rough, ao, met, nvec, n_macro, dust_height=0.30, dust_strength=0.55, splash_grime=0.30, top_wear=0.14)
    save_pbr_set("T_Kit_RefineryMetal", alb, nvec, ao, rough, met)

    # 13-15. Shipping Containers (shared crisp corrugated N + ORM, 3 weathered color variants!)
    c_rib = smoothstep(0.25, 0.45, np.abs(((xs * 36.0) % 1.0) - 0.5) * 2.0)
    # top/bottom rail bands + vertical corner post trim
    rail = clamp01(draw_rect_mask(RES, RES, 0.0, 0.0, 1.0, 0.07) + draw_rect_mask(RES, RES, 0.0, 0.92, 1.0, 1.0)
                   + draw_rect_mask(RES, RES, 0.0, 0.0, 0.04, 1.0) + draw_rect_mask(RES, RES, 0.96, 0.0, 1.0, 1.0))
    c_rib_masked = c_rib * (1.0 - rail)
    c_rust = smoothstep(0.56, 0.80, n_streak_fine * 0.5 + n_macro * 0.5) * 0.45
    c_chips = smoothstep(0.62, 0.72, n_fine) * clamp01(rail * 0.8 + (1.0 - c_rib) * 0.3) * 0.75
    c_n = blend_normal(scale_normal(corr["n"], 0.65), height_to_normal_dx(c_rib_masked * 0.92 + rail * 0.7, 6.2))
    c_ao = clamp01(0.76 + 0.24 * c_rib_masked - 0.16 * rail)
    c_rough = clamp01(0.46 + 0.36 * c_rust + 0.10 * (n_fine - 0.5))
    c_met = clamp01(0.45 * (1.0 - 0.55 * c_rust) + 0.35 * c_chips)

    # stencil markings shared mask
    c_st = np.zeros((RES, RES), dtype=np.float32)
    draw_stencil_bars(c_st, 220, 320, "USAU 408217", scale=9)
    draw_stencil_bars(c_st, 220, 420, "22G1", scale=8)
    c_st *= (0.78 + 0.22 * n_fine)

    variants = [
        ("T_Kit_Container_Tan", (0.64, 0.56, 0.43), (0.19, 0.17, 0.14)),
        ("T_Kit_Container_Green", (0.37, 0.40, 0.30), (0.82, 0.80, 0.72)),
        ("T_Kit_Container_RustRed", (0.48, 0.25, 0.20), (0.86, 0.83, 0.76)),
    ]
    for i, (cname, col_srgb, st_srgb) in enumerate(variants):
        alb = recolor_lin(corr["alb"], col_srgb, contrast=0.72, keep_chroma=0.18)
        alb = alb * (0.90 + 0.16 * c_rib_masked[:, :, None])
        alb = alb * (1.0 - 0.65 * c_rust[:, :, None]) + rust_col * (0.65 * c_rust[:, :, None])
        alb = alb * (1.0 - 0.70 * c_chips[:, :, None]) + base_st * (0.70 * c_chips[:, :, None])
        st_lin = srgb_to_lin(np.array(st_srgb))[None, None, :]
        alb = alb * (1.0 - 0.82 * c_st[:, :, None]) + st_lin * (0.82 * c_st[:, :, None])
        alb, r_out, a_out, m_out = apply_ground_dust(alb, c_rough.copy(), c_ao.copy(), c_met.copy(), c_n, n_macro, dust_height=0.34, dust_strength=0.60, splash_grime=0.28, top_wear=0.15)
        if i == 0:
            # Save shared N & ORM once (skip redundant T_Kit_Container_BC.png)
            n_u8 = (np.clip(c_n * 0.5 + 0.5, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8)
            orm_u8 = (np.stack([clamp01(a_out), clamp01(r_out), clamp01(m_out)], axis=-1) * 255.0 + 0.5).astype(np.uint8)
            save_png_rgb_u8(os.path.join(OUT_DIR, "T_Kit_Container_N.png"), n_u8)
            save_png_rgb_u8(os.path.join(OUT_DIR, "T_Kit_Container_ORM.png"), orm_u8)
        save_pbr_set(cname, alb, c_n, a_out, r_out, m_out, skip_nom=True)

    # 16. T_Kit_Props (4-quadrant 2048x2048 atlas: TL=Olive, TR=Rust/Red-Ochre, BL=TireRubber, BR=OffWhite)
    p_alb = np.zeros((RES, RES, 3), dtype=np.float32)
    p_h = np.zeros((RES, RES), dtype=np.float32)
    p_rough = np.full((RES, RES), 0.6, dtype=np.float32)
    p_met = np.zeros((RES, RES), dtype=np.float32)
    p_ao = np.ones((RES, RES), dtype=np.float32)
    half = RES // 2

    # TL: Olive military metal + yellow hazard stripe (keep top 0..0.28 solid clean for caps/roofs!)
    tl_alb = recolor_lin(metal["alb"][:half, :half], (0.35, 0.38, 0.26), contrast=0.72, keep_chroma=0.18)
    hz = np.zeros((half, half), dtype=np.float32)
    hz[int(half * 0.72):int(half * 0.80), :] = 1.0
    tl_alb = tl_alb * (1.0 - 0.85 * hz[:, :, None]) + srgb_to_lin(np.array([0.74, 0.59, 0.20]))[None, None, :] * (0.85 * hz[:, :, None])
    st_p = np.zeros((half, half), dtype=np.float32)
    draw_stencil_bars(st_p, 240, 480, "FUEL", scale=9)
    tl_alb = tl_alb * (1.0 - 0.70 * st_p[:, :, None]) + srgb_to_lin(np.array([0.82, 0.78, 0.65]))[None, None, :] * (0.70 * st_p[:, :, None])
    p_alb[:half, :half] = tl_alb
    p_rough[:half, :half] = clamp01(0.45 + 0.35 * n_fine[:half, :half])
    p_met[:half, :half] = 0.55

    # TR: Rust red-oxide / ochre industrial steel (keep top 0..0.28 solid clean for drum lids!)
    tr_alb = recolor_lin(metal["alb"][:half, half:], (0.50, 0.26, 0.19), contrast=0.95, keep_chroma=0.35)
    stripe_tr = np.zeros((half, half), dtype=np.float32)
    stripe_tr[int(half * 0.48):int(half * 0.62), :] = 1.0
    tr_alb = tr_alb * (1.0 - 0.78 * stripe_tr[:, :, None]) + srgb_to_lin(np.array([0.72, 0.57, 0.31]))[None, None, :] * (0.78 * stripe_tr[:, :, None])
    p_alb[:half, half:] = tr_alb
    p_rough[:half, half:] = clamp01(0.52 + 0.35 * n_macro[:half, half:])
    p_met[:half, half:] = 0.42

    # BL: Dusty charcoal rubber tire tread (subtle matte dust in grooves, not painted stripes!)
    ty_ = np.linspace(0, 1, half, endpoint=False, dtype=np.float32)[:, None]
    tx_ = np.linspace(0, 1, half, endpoint=False, dtype=np.float32)[None, :]
    chev = np.abs(np.sin((tx_ * 14.0 + np.abs(ty_ - 0.5) * 3.0) * np.pi))
    groove = smoothstep(0.30, 0.50, chev) * smoothstep(0.02, 0.06, np.abs(ty_ - 0.5))
    bl_alb = recolor_lin(dmg_conc["alb"][half:, :half], (0.14, 0.135, 0.13), contrast=0.65, keep_chroma=0.10)
    dust_tr = (1.0 - groove) * 0.16 * (0.6 + 0.8 * n_macro[half:, :half])
    bl_alb = bl_alb * (1.0 - dust_tr[:, :, None]) + srgb_to_lin(np.array([0.52, 0.44, 0.34]))[None, None, :] * dust_tr[:, :, None]
    p_alb[half:, :half] = bl_alb
    p_h[half:, :half] = groove * 0.85
    p_rough[half:, :half] = clamp01(0.84 + 0.10 * (1.0 - groove))
    p_ao[half:, :half] = clamp01(0.55 + 0.45 * groove)
    p_met[half:, :half] = 0.0

    # BR: Sun-bleached off-white dusty painted composite / panel (sat dish, water tank, AC unit, gauge box)
    br_alb = recolor_lin(conc["alb"][half:, half:], (0.76, 0.74, 0.69), contrast=0.58, keep_chroma=0.12)
    br_seam = (1.0 - smoothstep(0.0, 0.008, np.abs(tx_ - 0.5))) + (1.0 - smoothstep(0.0, 0.008, np.abs(ty_ - 0.5)))
    br_alb = br_alb * (1.0 - 0.22 * clamp01(br_seam)[:, :, None])
    br_dust = smoothstep(0.35, 0.85, n_macro[half:, half:]) * 0.28
    br_alb = br_alb * (1.0 - br_dust[:, :, None]) + srgb_to_lin(np.array([0.74, 0.64, 0.48]))[None, None, :] * br_dust[:, :, None]
    p_alb[half:, half:] = br_alb
    p_h[half:, half:] = -clamp01(br_seam) * 0.4
    p_rough[half:, half:] = clamp01(0.55 + 0.30 * br_dust)
    p_met[half:, half:] = 0.22

    p_n = blend_normal(scale_normal(metal["n"], 0.45), height_to_normal_dx(p_h, 4.5))
    save_pbr_set("T_Kit_Props", p_alb, p_n, p_ao, p_rough, p_met)

    # Also write a clean contact sheet of all 16 _BC maps for quick visual sanity check!
    names = [
        "T_Kit_PlasterWhite", "T_Kit_PlasterRuined", "T_Kit_MudPlaster", "T_Kit_ConcreteWall",
        "T_Kit_Hesco", "T_Kit_SandFill", "T_Kit_Sandbag", "T_Kit_SteelDark",
        "T_Kit_Wood", "T_Kit_TentCanvas", "T_Kit_Corrugated", "T_Kit_RefineryMetal",
        "T_Kit_Container_Tan", "T_Kit_Container_Green", "T_Kit_Container_RustRed", "T_Kit_Props",
    ]
    cell = 256
    sheet = np.zeros((4 * cell, 4 * cell, 3), dtype=np.uint8)
    for i, nm in enumerate(names):
        arr = load_raw_rgb(os.path.join(OUT_DIR, f"{nm}_BC.png"), size=cell)
        r, c = divmod(i, 4)
        sheet[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)
    save_png_rgb_u8(os.path.join(PREVIEW_DIR, "_kit_textures_sheet.png"), sheet)
    print("Saved texture contact sheet: previews/_kit_textures_sheet.png")
    print("=== DONE BUILDING TEXTURES ===")


if __name__ == "__main__":
    main()
