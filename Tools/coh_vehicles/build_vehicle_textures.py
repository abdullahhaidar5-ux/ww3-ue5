"""Build 2048x2048 UE5-ready PBR texture sets (BaseColor sRGB, Normal DX -Y, ORM linear)
plus alpha-masked military decal sheets for all 10 Desert Storm vehicles in Tools/coh_vehicles/.

Reuses the exact numpy + pure-PNG-writer approach and CC0 Poly Haven scans from Tools/coh_kit:
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P build_vehicle_textures.py
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import numpy as np
import bpy

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
CC0_ROOT = r"C:\WW3_Build\_Staging\CC0\textures"
OUT_DIR = os.path.join(THIS_DIR, "out", "textures")
PREVIEW_DIR = os.path.join(THIS_DIR, "previews")
RES = 2048

os.makedirs(OUT_DIR, exist_ok=True)
os.makedirs(PREVIEW_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Bit-exact PNG writers (RGB & RGBA) + sRGB/linear helpers
# ---------------------------------------------------------------------------
def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def save_png_rgb_u8(path: str, arr_hwc: np.ndarray) -> None:
    h, w, c = arr_hwc.shape
    assert c == 3
    if arr_hwc.dtype != np.uint8:
        arr_hwc = np.clip(arr_hwc, 0, 255).astype(np.uint8)
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr_hwc.reshape(h, w * 3)
    idat = zlib.compress(raw.tobytes(), level=5)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def save_png_rgba_u8(path: str, arr_hwc: np.ndarray) -> None:
    h, w, c = arr_hwc.shape
    assert c == 4
    if arr_hwc.dtype != np.uint8:
        arr_hwc = np.clip(arr_hwc, 0, 255).astype(np.uint8)
    raw = np.empty((h, w * 4 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr_hwc.reshape(h, w * 4)
    idat = zlib.compress(raw.tobytes(), level=5)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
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


def clamp01(a: np.ndarray) -> np.ndarray:
    return np.clip(a, 0.0, 1.0)


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0 + 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def load_raw_rgb(full_or_rel: str, size: int = RES) -> np.ndarray:
    full = full_or_rel if os.path.isabs(full_or_rel) else os.path.join(CC0_ROOT, full_or_rel)
    img = bpy.data.images.load(full, check_existing=False)
    img.colorspace_settings.name = "Non-Color"
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    bpy.data.images.remove(img)
    arr = buf.reshape(h, w, 4)[::-1, :, :3].copy()
    if w != size or h != size:
        ys = np.linspace(0, h - 1, size).astype(np.int32)
        xs = np.linspace(0, w - 1, size).astype(np.int32)
        arr = arr[ys[:, None], xs[None, :], :]
    return arr


def load_ph_set(folder: str, prefix: str) -> dict:
    diff = load_raw_rgb(os.path.join(folder, f"{prefix}_diff_2k.png"))
    nor = load_raw_rgb(os.path.join(folder, f"{prefix}_nor_gl_2k.png"))
    rough = load_raw_rgb(os.path.join(folder, f"{prefix}_rough_2k.png"))[:, :, 0]
    ao = load_raw_rgb(os.path.join(folder, f"{prefix}_ao_2k.png"))[:, :, 0]
    mp = os.path.join(CC0_ROOT, folder, f"{prefix}_metal_2k.png")
    metal = load_raw_rgb(mp)[:, :, 0] if os.path.exists(mp) else np.zeros_like(rough)
    # OpenGL (+Y) -> DirectX (-Y)
    nx = nor[:, :, 0] * 2.0 - 1.0
    ny = (1.0 - nor[:, :, 1]) * 2.0 - 1.0
    nz = nor[:, :, 2] * 2.0 - 1.0
    return {"alb": srgb_to_lin(diff), "n": np.stack([nx, ny, nz], axis=-1), "ao": ao, "rough": rough, "metal": metal}


# ---------------------------------------------------------------------------
# Procedural noise + normal blending
# ---------------------------------------------------------------------------
def _periodic_noise(res: int, freq: int, seed: int) -> np.ndarray:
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
    return (v00 * (1.0 - u[None, :]) + v10 * u[None, :]) * (1.0 - u[:, None]) + (
        v01 * (1.0 - u[None, :]) + v11 * u[None, :]
    ) * u[:, None]


def fbm(res: int = RES, octaves=(4, 8, 16, 32, 64), seed: int = 11) -> np.ndarray:
    out = np.zeros((res, res), dtype=np.float32)
    w_sum = 0.0
    amp = 1.0
    for i, fr in enumerate(octaves):
        out += _periodic_noise(res, fr, seed + i * 37) * amp
        w_sum += amp
        amp *= 0.5
    return out / w_sum


def streak_noise(res: int = RES, fx: int = 42, fy: int = 4, seed: int = 91) -> np.ndarray:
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
    return (v00 * (1 - ux[None, :]) + v10 * ux[None, :]) * (1 - uy[:, None]) + (
        v01 * (1 - ux[None, :]) + v11 * ux[None, :]
    ) * uy[:, None]


def normalize_n(n: np.ndarray) -> np.ndarray:
    return n / (np.sqrt(np.sum(n * n, axis=-1, keepdims=True)) + 1e-6)


def scale_n(n: np.ndarray, s: float) -> np.ndarray:
    out = n.copy()
    out[:, :, 0] *= s
    out[:, :, 1] *= s
    return normalize_n(out)


def blend_n(n1: np.ndarray, n2: np.ndarray, w2: float = 1.0) -> np.ndarray:
    out = np.empty_like(n1)
    out[:, :, 0] = n1[:, :, 0] + n2[:, :, 0] * w2
    out[:, :, 1] = n1[:, :, 1] + n2[:, :, 1] * w2
    out[:, :, 2] = np.maximum(0.05, n1[:, :, 2] + (n2[:, :, 2] - 1.0) * 0.5 * w2)
    return normalize_n(out)


def height_to_normal_dx(h: np.ndarray, strength: float = 2.0) -> np.ndarray:
    dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
    dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    return normalize_n(np.stack([-dx, -dy, np.ones_like(h)], axis=-1))


def recolor_lin(alb: np.ndarray, target_srgb, contrast: float = 0.85, keep_chroma: float = 0.2) -> np.ndarray:
    lum = 0.2126 * alb[:, :, 0] + 0.7152 * alb[:, :, 1] + 0.0722 * alb[:, :, 2]
    ml = float(np.mean(lum)) + 1e-5
    ratio = np.clip((lum / ml - 1.0) * contrast + 1.0, 0.22, 2.0)
    tgt = np.array(srgb_to_lin(np.array(target_srgb, dtype=np.float32)), dtype=np.float32)
    tinted = ratio[:, :, None] * tgt[None, None, :]
    scaled = alb * (float(np.mean(tgt)) / ml)
    return clamp01(tinted * (1.0 - keep_chroma) + scaled * keep_chroma)


def make_armor_panel_maps(res: int, nx_panels: int, ny_panels: int, rivet_rows: bool = True, seed: int = 1):
    """Returns (seam_mask, rivet_mask, edge_mask, panel_var, height_map) in top-down coords."""
    rng = np.random.default_rng(seed)
    ys = np.linspace(0, ny_panels, res, endpoint=False, dtype=np.float32)[:, None]
    xs = np.linspace(0, nx_panels, res, endpoint=False, dtype=np.float32)[None, :]
    fy = ys - np.floor(ys)
    fx = xs - np.floor(xs)
    iy = np.floor(ys).astype(np.int32) % ny_panels
    ix = np.floor(xs).astype(np.int32) % nx_panels

    dist_x = np.minimum(fx, 1.0 - fx)
    dist_y = np.minimum(fy, 1.0 - fy)
    seam_x = 1.0 - smoothstep(0.004, 0.015, dist_x)
    seam_y = 1.0 - smoothstep(0.004, 0.015, dist_y)
    seam = np.maximum(seam_x, seam_y)

    edge_x = 1.0 - smoothstep(0.015, 0.065, dist_x)
    edge_y = 1.0 - smoothstep(0.015, 0.065, dist_y)
    edge = np.maximum(edge_x, edge_y)

    p_vals = rng.uniform(0.92, 1.07, size=(ny_panels, nx_panels)).astype(np.float32)
    p_var = p_vals[iy, ix]

    rivets = np.zeros((res, res), dtype=np.float32)
    if rivet_rows:
        # Bolt heads placed evenly near each panel border
        rx = (fx * 6.0) % 1.0 - 0.5
        ry = (fy * 6.0) % 1.0 - 0.5
        near_h = np.abs(dist_y - 0.042) < 0.016
        near_v = np.abs(dist_x - 0.042) < 0.016
        d_h = np.sqrt((rx * 0.25) ** 2 + ((dist_y - 0.042) * 2.2) ** 2)
        d_v = np.sqrt(((dist_x - 0.042) * 2.2) ** 2 + (ry * 0.25) ** 2)
        rivets = np.maximum(
            np.where(near_h, 1.0 - smoothstep(0.016, 0.036, d_h), 0.0),
            np.where(near_v, 1.0 - smoothstep(0.016, 0.036, d_v), 0.0),
        )
    hmap = -seam * 0.85 + rivets * 0.55 + (p_var - 1.0) * 1.4
    return seam, rivets, edge, p_var, hmap


def apply_vehicle_dust(
    alb: np.ndarray,
    rough: np.ndarray,
    ao: np.ndarray,
    metal: np.ndarray,
    noise: np.ndarray,
    streaks: np.ndarray,
    dust_h: float = 0.44,
    dust_str: float = 0.78,
    grime_str: float = 0.42,
    dust_srgb=(0.74, 0.62, 0.46),
):
    """V=0 is ground/bottom (row H-1), V=1 is top (row 0)."""
    h = alb.shape[0]
    v = np.linspace(1.0, 0.0, h, dtype=np.float32)[:, None]
    dust_col = srgb_to_lin(np.array(dust_srgb, dtype=np.float32))[None, None, :]
    grime_col = srgb_to_lin(np.array((0.20, 0.16, 0.12), dtype=np.float32))[None, None, :]

    # Heavy dusty lower hull fading unevenly upward
    d_mask = smoothstep(dust_h + 0.18 * (noise - 0.5), 0.0, v) * dust_str
    d_mask = clamp01(d_mask * (0.72 + 0.55 * noise) + 0.14 * smoothstep(0.55, 0.85, noise))
    # Road splash mud/oil grime near Z=0..0.15
    g_mask = clamp01(smoothstep(0.16 + 0.07 * (noise - 0.5), 0.0, v) * grime_str * (0.65 + 0.7 * streaks))
    # Subtle rain/grime vertical streaking from top edges
    s_mask = smoothstep(0.58, 0.90, streaks) * smoothstep(0.25, 0.95, v) * 0.14

    alb = alb * (1.0 - d_mask[:, :, None]) + dust_col * d_mask[:, :, None]
    alb = alb * (1.0 - g_mask[:, :, None]) + grime_col * g_mask[:, :, None]
    alb = clamp01(alb * (1.0 - s_mask[:, :, None]))
    rough = clamp01(rough * (1.0 - d_mask) + 0.94 * d_mask)
    rough = clamp01(rough * (1.0 - 0.15 * g_mask))
    ao = clamp01(ao * (1.0 - 0.35 * g_mask - 0.18 * smoothstep(0.12, 0.0, v)))
    metal = clamp01(metal * (1.0 - d_mask * 0.92))
    return alb, rough, ao, metal


def save_pbr_set(name: str, alb_lin: np.ndarray, nvec: np.ndarray, ao: np.ndarray, rough: np.ndarray, metal: np.ndarray) -> None:
    bc_u8 = (lin_to_srgb(clamp01(alb_lin)) * 255.0 + 0.5).astype(np.uint8)
    n_u8 = (clamp01(nvec * 0.5 + 0.5) * 255.0 + 0.5).astype(np.uint8)
    orm_u8 = (np.stack([clamp01(ao), clamp01(rough), clamp01(metal)], axis=-1) * 255.0 + 0.5).astype(np.uint8)
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_BC.png"), bc_u8)
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_N.png"), n_u8)
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{name}_ORM.png"), orm_u8)
    print(f"  Saved {name}_{{BC,N,ORM}}.png")


# ---------------------------------------------------------------------------
# Crisp bitmap stencil / tactical chevron / triangle drawer for decals
# ---------------------------------------------------------------------------
FONT_5X7 = {
    "0": ["01110", "10001", "10011", "10101", "11001", "10001", "01110"],
    "1": ["00100", "01100", "00100", "00100", "00100", "00100", "01110"],
    "2": ["01110", "10001", "00001", "00110", "01000", "10000", "11111"],
    "3": ["11110", "00001", "00001", "01110", "00001", "00001", "11110"],
    "4": ["00010", "00110", "01010", "10010", "11111", "00010", "00010"],
    "5": ["11111", "10000", "11110", "00001", "00001", "10001", "01110"],
    "6": ["01110", "10000", "10000", "11110", "10001", "10001", "01110"],
    "7": ["11111", "00001", "00010", "00100", "01000", "01000", "01000"],
    "8": ["01110", "10001", "10001", "01110", "10001", "10001", "01110"],
    "9": ["01110", "10001", "10001", "01111", "00001", "00010", "01100"],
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
    "Q": ["01110", "10001", "10001", "10001", "10101", "10010", "01101"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "10001", "01010", "00100"],
    "W": ["10001", "10001", "10001", "10101", "10101", "11011", "10001"],
    "X": ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    "Y": ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    "Z": ["11111", "00001", "00010", "00100", "01000", "10000", "11111"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    " ": ["00000"] * 7,
}


def draw_text_centered(canvas_mask: np.ndarray, cx: int, cy: int, text: str, scale: int) -> None:
    char_w = 6 * scale
    total_w = len(text) * char_w - scale
    x0 = cx - total_w // 2
    y0 = cy - (7 * scale) // 2
    h, w = canvas_mask.shape
    for ch in text:
        rows = FONT_5X7.get(ch.upper(), FONT_5X7[" "])
        for ry, row in enumerate(rows):
            for rx, bit in enumerate(row):
                if bit == "1":
                    yy0 = max(0, y0 + ry * scale)
                    yy1 = min(h, yy0 + scale)
                    xx0 = max(0, x0 + rx * scale)
                    xx1 = min(w, xx0 + scale)
                    canvas_mask[yy0:yy1, xx0:xx1] = 1.0
        x0 += char_w


def _draw_five_point_star(un: np.ndarray, vn: np.ndarray, cx: float, cy: float, r_outer: float, r_inner: float, aspect_y: float = 0.5) -> np.ndarray:
    """Exact crisp geometric 5-point star via ray-casting winding test."""
    pts = []
    for k in range(10):
        ang = -math.pi * 0.5 + k * (math.pi / 5.0)
        r = r_outer if (k % 2 == 0) else r_inner
        pts.append((cx + math.cos(ang) * r, cy + math.sin(ang) * r / aspect_y))
    inside = np.zeros_like(un, dtype=bool)
    n = len(pts)
    for i in range(n):
        x1, y1 = pts[i]
        x2, y2 = pts[(i + 1) % n]
        cond = ((y1 > vn) != (y2 > vn)) & (un < (x2 - x1) * (vn - y1) / (y2 - y1 + 1e-9) + x1)
        inside ^= cond
    return inside.astype(np.float32)


def build_decals_sheet(out_stem: str, faction: str, wear_noise: np.ndarray) -> None:
    """4x2 grid of crisp alpha-masked military markings (RGBA BC + flat N + matte ORM)."""
    h, w = RES, RES
    cw, ch = w // 4, h // 2
    rgba = np.zeros((h, w, 4), dtype=np.float32)

    def _cell_coords(col: int, row: int):
        x0, x1 = col * cw, (col + 1) * cw
        y0, y1 = row * ch, (row + 1) * ch
        return x0, y0, x1, y1

    def _paint(col: int, row: int, mask: np.ndarray, color_srgb):
        x0, y0, x1, y1 = _cell_coords(col, row)
        wear = 1.0 - smoothstep(0.68, 0.88, wear_noise[y0:y1, x0:x1]) * 0.55
        m = clamp01(mask * wear)
        c = np.array(color_srgb, dtype=np.float32)
        rgba[y0:y1, x0:x1, :3] = np.where(m[:, :, None] > 0.01, c[None, None, :], rgba[y0:y1, x0:x1, :3])
        rgba[y0:y1, x0:x1, 3] = np.maximum(rgba[y0:y1, x0:x1, 3], m)

    yy, xx = np.mgrid[0:ch, 0:cw].astype(np.float32)
    un = xx / cw
    vn = yy / ch

    if faction == "US":
        dark_ink = (0.14, 0.13, 0.11)
        white_ink = (0.86, 0.83, 0.74)
        cip_col = (0.76, 0.44, 0.19)
        # Row 0: A-12, B-24, V-07, HQ-1
        for col, txt in enumerate(["A-12", "B-24", "V-07", "HQ-1"]):
            m = np.zeros((ch, cw), dtype=np.float32)
            draw_text_centered(m, cw // 2, ch // 2, txt, scale=18)
            _paint(col, 0, m, dark_ink)
        # Row 1 col 0: US Army Coalition Chevron (inverted V ^)
        d1 = np.abs((un - 0.5) * 1.45 + (vn - 0.25))
        d2 = np.abs(-(un - 0.5) * 1.45 + (vn - 0.25))
        chev = (((d1 < 0.11) & (un <= 0.54) & (vn > 0.20) & (vn < 0.78)) |
                ((d2 < 0.11) & (un >= 0.46) & (vn > 0.20) & (vn < 0.78))).astype(np.float32)
        _paint(0, 1, chev, dark_ink)
        # Row 1 col 1: Crisp 5-point Coalition US star
        m_star = _draw_five_point_star(un, vn, 0.5, 0.5, 0.30, 0.118, aspect_y=ch / cw)
        _paint(1, 1, m_star, white_ink)
        # Row 1 col 2: "US ARMY" text
        m_usa = np.zeros((ch, cw), dtype=np.float32)
        draw_text_centered(m_usa, cw // 2, ch // 2 - 60, "US", scale=18)
        draw_text_centered(m_usa, cw // 2, ch // 2 + 120, "ARMY", scale=14)
        _paint(2, 1, m_usa, dark_ink)
        # Row 1 col 3: Orange-tan CIP identification chevron box
        m_cip = ((un > 0.12) & (un < 0.88) & (vn > 0.20) & (vn < 0.80)).astype(np.float32)
        m_border = (((un > 0.12) & (un < 0.88) & (vn > 0.20) & (vn < 0.80)) &
                    ~((un > 0.17) & (un < 0.83) & (vn > 0.26) & (vn < 0.74))).astype(np.float32)
        _paint(3, 1, m_cip, cip_col)
        _paint(3, 1, m_border, dark_ink)
    else:
        white_ink = (0.87, 0.84, 0.76)
        red_ink = (0.64, 0.19, 0.16)
        blk_ink = (0.12, 0.12, 0.11)
        # Row 0: 412, 107, 234, 318
        for col, txt in enumerate(["412", "107", "234", "318"]):
            m = np.zeros((ch, cw), dtype=np.float32)
            draw_text_centered(m, cw // 2, ch // 2, txt, scale=22)
            _paint(col, 0, m, white_ink)
        # Row 1 col 0: Iraqi/OPFOR inverted white triangle
        tri_o = ((vn > 0.20) & (vn < 0.80) & (np.abs(un - 0.5) < (vn - 0.20) * 0.68)).astype(np.float32)
        tri_i = ((vn > 0.30) & (vn < 0.72) & (np.abs(un - 0.5) < (vn - 0.30) * 0.56)).astype(np.float32)
        _paint(0, 1, np.maximum(0.0, tri_o - tri_i), white_ink)
        # Row 1 col 1: Red/white tactical brigade bar
        bar_w = ((un > 0.12) & (un < 0.88) & (vn > 0.36) & (vn < 0.64)).astype(np.float32)
        bar_r = ((un > 0.20) & (un < 0.80) & (vn > 0.42) & (vn < 0.58)).astype(np.float32)
        _paint(1, 1, bar_w, white_ink)
        _paint(1, 1, bar_r, red_ink)
        # Row 1 col 2: Double red stripe chevron
        s1 = ((np.abs(un - 0.42 + (vn - 0.5) * 0.35) < 0.06) & (vn > 0.18) & (vn < 0.82)).astype(np.float32)
        s2 = ((np.abs(un - 0.60 + (vn - 0.5) * 0.35) < 0.06) & (vn > 0.18) & (vn < 0.82)).astype(np.float32)
        _paint(2, 1, np.maximum(s1, s2), white_ink)
        # Row 1 col 3: Crisp OPFOR red 5-point star
        m_star = _draw_five_point_star(un, vn, 0.5, 0.5, 0.28, 0.110, aspect_y=ch / cw)
        _paint(3, 1, m_star, red_ink)

    save_png_rgba_u8(os.path.join(OUT_DIR, f"{out_stem}_BC.png"), (clamp01(rgba) * 255.0 + 0.5).astype(np.uint8))
    n_flat = np.full((h, w, 3), 128, dtype=np.uint8)
    n_flat[:, :, 2] = 255
    orm_flat = np.zeros((h, w, 3), dtype=np.uint8)
    orm_flat[:, :, 0] = 240  # AO
    orm_flat[:, :, 1] = 215  # matte painted stencil ~0.84 rough
    orm_flat[:, :, 2] = 0
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{out_stem}_N.png"), n_flat)
    save_png_rgb_u8(os.path.join(OUT_DIR, f"{out_stem}_ORM.png"), orm_flat)
    print(f"  Saved {out_stem}_BC.png (RGBA masked) + N/ORM")


def main() -> None:
    print("=== BUILDING 2K VEHICLE PBR TEXTURE SETS ===")
    metal = load_ph_set("ph_metal_plate_02", "metal_plate_02")
    dmg_conc = load_ph_set("ph_concrete_floor_damaged_01", "concrete_floor_damaged_01")
    mud = load_ph_set("ph_brown_mud_dry", "brown_mud_dry")
    planks = load_ph_set("ph_brown_planks_03", "brown_planks_03")
    corr = load_ph_set("ph_corrugated_iron", "corrugated_iron")
    burned = load_ph_set("ph_burned_ground_01", "burned_ground_01")

    n_macro = fbm(RES, (4, 8, 16, 32, 64), seed=13)
    n_fine = fbm(RES, (16, 32, 64, 128), seed=41)
    n_camo = fbm(RES, (2, 4, 8, 16), seed=89)
    n_streak = streak_noise(RES, fx=48, fy=4, seed=103)

    steel_chip_col = srgb_to_lin(np.array((0.24, 0.24, 0.25), dtype=np.float32))[None, None, :]
    rust_col = srgb_to_lin(np.array((0.40, 0.19, 0.10), dtype=np.float32))[None, None, :]

    # ------------------------------------------------------------------
    # 1. T_Veh_US_CARC_Tan — Weathered Desert CARC 686A matte tan with rich weld seams,
    #    chipped edge wear, exhaust soot streaks & gritty lower mud/dust splatter!
    # ------------------------------------------------------------------
    seam, rivets, edge, p_var, h_pan = make_armor_panel_maps(RES, 3, 3, rivet_rows=True, seed=7)
    n_micro = fbm(RES, (64, 128, 256), seed=131)
    n_mottle = fbm(RES, (4, 8, 16), seed=149)
    n_splat = fbm(RES, (16, 32, 64), seed=211)
    v_top = np.linspace(1.0, 0.0, RES, dtype=np.float32)[:, None]
    base_tan = srgb_to_lin(np.array((0.68, 0.60, 0.46), dtype=np.float32))[None, None, :]
    p_var_strong = 0.84 + (p_var - 0.92) / 0.15 * 0.28
    alb = base_tan * (0.82 + 0.30 * n_mottle[:, :, None]) * (0.92 + 0.16 * n_micro[:, :, None])
    # Weathered dark weld seams & recessed crevice grime (balanced so armor panels read cleanly!)
    alb = alb * p_var_strong[:, :, None] * (1.0 - 0.48 * seam[:, :, None])
    # Chipped bare-steel edge wear along panel seams & corners
    chip = smoothstep(0.55, 0.76, n_fine) * edge * 0.84
    alb = alb * (1.0 - chip[:, :, None]) + steel_chip_col * chip[:, :, None]
    # Oil/grime mottling along seams + vertical exhaust/rain soot streaks
    grime_m = smoothstep(0.50, 0.80, n_macro) * (0.30 + 0.70 * edge) * 0.44
    alb = alb * (1.0 - grime_m[:, :, None]) + srgb_to_lin(np.array((0.20, 0.16, 0.12), dtype=np.float32))[None, None, :] * grime_m[:, :, None]
    soot_st = smoothstep(0.60, 0.88, n_streak) * smoothstep(0.32, 0.90, n_mottle) * 0.38
    alb = alb * (1.0 - soot_st[:, :, None]) + srgb_to_lin(np.array((0.09, 0.08, 0.07), dtype=np.float32))[None, None, :] * soot_st[:, :, None]
    # Gritty lower-body mud/dust splatter gradient
    mud_sp = smoothstep(0.36 + 0.14 * (n_macro - 0.5), 0.0, v_top) * smoothstep(0.45, 0.78, n_splat) * 0.56
    alb = alb * (1.0 - mud_sp[:, :, None]) + srgb_to_lin(np.array((0.34, 0.27, 0.19), dtype=np.float32))[None, None, :] * mud_sp[:, :, None]
    rough = clamp01(0.84 + 0.10 * n_mottle + 0.08 * mud_sp - 0.28 * chip)
    met = clamp01(0.04 + 0.62 * chip * (1.0 - mud_sp))
    ao = clamp01(1.0 - 0.64 * seam + 0.10 * rivets - 0.18 * (1.0 - n_mottle) - 0.22 * soot_st)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.42, dust_str=0.66, grime_str=0.58)
    h_us = h_pan * 1.55 + (n_micro - 0.5) * 0.22 + (n_mottle - 0.5) * 0.18 + mud_sp * 0.30
    nvec = height_to_normal_dx(h_us, 4.8)
    save_pbr_set("T_Veh_US_CARC_Tan", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 2. T_Veh_US_CARC_Trim — Slightly darker isotropic sprayed US tan-olive trim / skirts / stowage
    # ------------------------------------------------------------------
    seam2, rivets2, edge2, p_var2, h_pan2 = make_armor_panel_maps(RES, 3, 3, rivet_rows=True, seed=19)
    base_trim = srgb_to_lin(np.array((0.61, 0.52, 0.38), dtype=np.float32))[None, None, :]
    alb = base_trim * (0.90 + 0.16 * n_mottle[:, :, None]) * (0.96 + 0.08 * n_micro[:, :, None])
    alb = alb * (0.95 + 0.07 * p_var2[:, :, None]) * (1.0 - 0.34 * seam2[:, :, None])
    chip2 = smoothstep(0.64, 0.82, n_fine) * edge2 * 0.52
    alb = alb * (1.0 - chip2[:, :, None]) + steel_chip_col * chip2[:, :, None]
    rough = clamp01(0.84 + 0.10 * n_micro - 0.30 * chip2)
    met = clamp01(0.05 + 0.55 * chip2)
    ao = clamp01(1.0 - 0.38 * seam2 + 0.06 * rivets2)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.40, dust_str=0.76, grime_str=0.44)
    nvec = height_to_normal_dx(h_pan2 + (n_micro - 0.5) * 0.22, 3.6)
    save_pbr_set("T_Veh_US_CARC_Trim", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 3. T_Veh_OPFOR_OliveSand — Dark weathered Soviet olive + muted sand camo (smooth isotropic steel, no fibers!)
    # ------------------------------------------------------------------
    seam3, rivets3, edge3, p_var3, h_pan3 = make_armor_panel_maps(RES, 2, 2, rivet_rows=True, seed=31)
    olive = srgb_to_lin(np.array((0.24, 0.28, 0.19), dtype=np.float32))[None, None, :] * (0.90 + 0.18 * n_mottle[:, :, None])
    sand_c = srgb_to_lin(np.array((0.44, 0.39, 0.27), dtype=np.float32))[None, None, :] * (0.92 + 0.14 * n_mottle[:, :, None])
    camo_mask = smoothstep(0.46, 0.68, n_camo) * 0.65
    alb = olive * (1.0 - camo_mask[:, :, None]) + sand_c * camo_mask[:, :, None]
    p_var3_s = 0.89 + (p_var3 - 0.92) / 0.15 * 0.20
    alb = alb * (0.90 + 0.18 * n_micro[:, :, None]) * p_var3_s[:, :, None] * (1.0 - 0.54 * seam3[:, :, None])
    rust_m = clamp01(smoothstep(0.52, 0.78, n_macro) * (0.40 + 0.60 * smoothstep(0.32, 0.82, n_camo) * edge3) + smoothstep(0.68, 0.88, n_streak) * smoothstep(0.42, 0.84, n_macro) * 0.48)
    alb = alb * (1.0 - 0.70 * rust_m[:, :, None]) + rust_col * (0.70 * rust_m[:, :, None])
    chip3 = smoothstep(0.58, 0.78, n_fine) * edge3 * 0.68
    alb = alb * (1.0 - chip3[:, :, None]) + steel_chip_col * chip3[:, :, None]
    rough = clamp01(0.82 + 0.12 * n_mottle + 0.08 * rust_m - 0.22 * chip3)
    met = clamp01(0.06 + 0.56 * chip3 * (1.0 - rust_m))
    ao = clamp01(1.0 - 0.50 * seam3 + 0.07 * rivets3 - 0.18 * rust_m)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.40, dust_str=0.72, grime_str=0.52)
    nvec = height_to_normal_dx(h_pan3 * 1.3 + rust_m * 0.28 + (n_micro - 0.5) * 0.20, 4.2)
    save_pbr_set("T_Veh_OPFOR_OliveSand", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 4. T_Veh_OPFOR_T55_Worn — Darker worn Soviet olive-brown + heavy rust & lower grime (isotropic steel!)
    # ------------------------------------------------------------------
    alb_b = srgb_to_lin(np.array((0.25, 0.25, 0.17), dtype=np.float32))[None, None, :] * (0.88 + 0.22 * n_mottle[:, :, None])
    sand_p = srgb_to_lin(np.array((0.41, 0.34, 0.24), dtype=np.float32))[None, None, :] * (0.92 + 0.15 * n_mottle[:, :, None])
    fade = smoothstep(0.45, 0.78, n_camo) * 0.45
    alb = alb_b * (1.0 - fade[:, :, None]) + sand_p * fade[:, :, None]
    alb = alb * (0.94 + 0.10 * n_micro[:, :, None]) * (0.94 + 0.08 * p_var3[:, :, None]) * (1.0 - 0.30 * seam3[:, :, None])
    rust_h = clamp01(smoothstep(0.48, 0.76, n_macro) * (0.42 + 0.58 * smoothstep(0.30, 0.82, n_camo)) + smoothstep(0.66, 0.88, n_streak) * smoothstep(0.40, 0.85, n_macro) * 0.48)
    alb = alb * (1.0 - 0.74 * rust_h[:, :, None]) + rust_col * (0.74 * rust_h[:, :, None])
    chip4 = smoothstep(0.64, 0.82, n_fine) * edge3 * 0.44
    alb = alb * (1.0 - chip4[:, :, None]) + steel_chip_col * chip4[:, :, None]
    rough = clamp01(0.80 + 0.12 * n_mottle + 0.10 * rust_h - 0.22 * chip4)
    met = clamp01(0.06 + 0.52 * chip4 * (1.0 - rust_h))
    ao = clamp01(1.0 - 0.34 * seam3 + 0.05 * rivets3 - 0.16 * rust_h)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.38, dust_str=0.76, grime_str=0.54)
    nvec = height_to_normal_dx(h_pan3 + rust_h * 0.32 + (n_micro - 0.5) * 0.22, 3.4)
    save_pbr_set("T_Veh_OPFOR_T55_Worn", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 5. T_Veh_Hilux_White — Battle-worn dusty off-white technical pickup with body panel seams,
    #    chipped paint, rust sills, exhaust soot streaks & heavy lower mud/dust splatter!
    # ------------------------------------------------------------------
    s_cab, _, e_cab, pv_cab, h_cab = make_armor_panel_maps(RES, 2, 2, rivet_rows=False, seed=53)
    alb = srgb_to_lin(np.array((0.77, 0.73, 0.65), dtype=np.float32))[None, None, :] * (0.88 + 0.18 * n_mottle[:, :, None])
    stripe = ((v_top > 0.47) & (v_top < 0.51)).astype(np.float32) * (0.76 + 0.24 * (1.0 - n_fine))
    alb = alb * (1.0 - 0.78 * stripe[:, :, None]) + srgb_to_lin(np.array((0.52, 0.17, 0.13)))[None, None, :] * (0.78 * stripe[:, :, None])
    alb = alb * (0.94 + 0.08 * n_micro[:, :, None]) * (0.93 + 0.09 * pv_cab[:, :, None]) * (1.0 - 0.36 * s_cab[:, :, None])
    # Chipped edge primer/steel along door/bed seams + rusted rocker sills + exhaust soot streaks
    chip_hw = smoothstep(0.60, 0.80, n_fine) * e_cab * 0.66
    alb = alb * (1.0 - chip_hw[:, :, None]) + steel_chip_col * chip_hw[:, :, None]
    rust_hw = clamp01(smoothstep(0.52, 0.80, n_macro) * smoothstep(0.44, 0.0, v_top) * 0.85 + smoothstep(0.72, 0.88, n_fine) * e_cab * 0.40)
    alb = alb * (1.0 - 0.82 * rust_hw[:, :, None]) + rust_col * (0.82 * rust_hw[:, :, None])
    soot_hw = smoothstep(0.62, 0.88, n_streak) * smoothstep(0.35, 0.88, n_macro) * 0.34
    alb = alb * (1.0 - soot_hw[:, :, None]) + srgb_to_lin(np.array((0.11, 0.10, 0.09), dtype=np.float32))[None, None, :] * soot_hw[:, :, None]
    mud_hw = smoothstep(0.38 + 0.14 * (n_macro - 0.5), 0.0, v_top) * smoothstep(0.42, 0.76, n_splat) * 0.68
    alb = alb * (1.0 - mud_hw[:, :, None]) + srgb_to_lin(np.array((0.36, 0.28, 0.19), dtype=np.float32))[None, None, :] * mud_hw[:, :, None]
    rough = clamp01(0.50 + 0.22 * n_mottle + 0.34 * rust_hw + 0.24 * mud_hw - 0.18 * chip_hw)
    met = clamp01(0.06 * (1.0 - rust_hw) + 0.45 * chip_hw)
    ao = clamp01(1.0 - 0.36 * s_cab - 0.20 * rust_hw - 0.18 * soot_hw)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.44, dust_str=0.76, grime_str=0.58)
    nvec = height_to_normal_dx(h_cab * 1.25 + rust_hw * 0.28 + mud_hw * 0.26 + (n_micro - 0.5) * 0.08, 2.4)
    save_pbr_set("T_Veh_Hilux_White", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 6. T_Veh_Hilux_RustRed — Smooth faded oxide-red civilian pickup (zero fibers!)
    # ------------------------------------------------------------------
    alb = srgb_to_lin(np.array((0.58, 0.25, 0.20), dtype=np.float32))[None, None, :] * (0.93 + 0.10 * n_mottle[:, :, None])
    fade_r = smoothstep(0.55, 0.95, v_top) * smoothstep(0.38, 0.75, n_macro) * 0.30
    alb = alb * (1.0 - fade_r[:, :, None]) + srgb_to_lin(np.array((0.68, 0.44, 0.36)))[None, None, :] * fade_r[:, :, None]
    alb = alb * (0.97 + 0.04 * n_micro[:, :, None]) * (1.0 - 0.14 * s_cab[:, :, None])
    rust_hr = clamp01(smoothstep(0.58, 0.82, n_macro) * smoothstep(0.36, 0.0, v_top) * 0.75)
    alb = alb * (1.0 - 0.72 * rust_hr[:, :, None]) + rust_col * (0.72 * rust_hr[:, :, None])
    rough = clamp01(0.40 + 0.20 * n_mottle + 0.35 * rust_hr)
    met = clamp01(0.10 * (1.0 - rust_hr))
    ao = clamp01(1.0 - 0.16 * s_cab)
    alb, rough, ao, met = apply_vehicle_dust(alb, rough, ao, met, n_macro, n_streak, dust_h=0.38, dust_str=0.70, grime_str=0.42)
    nvec = height_to_normal_dx(h_cab + rust_hr * 0.22 + (n_micro - 0.5) * 0.05, 1.8)
    save_pbr_set("T_Veh_Hilux_RustRed", alb, nvec, ao, rough, met)

    # ------------------------------------------------------------------
    # 7. T_Veh_Gunmetal — Dusty weathered steel w/ louver grille relief & exhaust soot (NOT flat black squares!)
    # ------------------------------------------------------------------
    uu_g = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[None, :]
    slat = 0.5 + 0.5 * np.cos(2.0 * math.pi * uu_g * 44.0)
    slat_ridge = smoothstep(0.28, 0.72, slat)
    alb = recolor_lin(metal["alb"], (0.36, 0.33, 0.29), contrast=0.72, keep_chroma=0.14)
    alb = alb * (0.68 + 0.42 * slat_ridge[:, :, None])
    soot = smoothstep(0.45, 0.88, n_macro) * 0.22
    alb = alb * (1.0 - soot[:, :, None])
    # Collect warm desert dust inside recessed grille louvers & crevices
    dust_g = clamp01((1.0 - slat_ridge) * 0.28 + smoothstep(0.52, 0.88, n_fine) * 0.26)
    alb = alb * (1.0 - dust_g[:, :, None]) + srgb_to_lin(np.array((0.60, 0.54, 0.43), dtype=np.float32))[None, None, :] * dust_g[:, :, None]
    rough = clamp01(0.56 + 0.24 * n_fine + 0.26 * dust_g)
    met = clamp01(0.68 * (1.0 - dust_g * 0.82))
    ao = clamp01(metal["ao"] * (0.62 + 0.38 * slat_ridge) * (1.0 - 0.14 * soot))
    n_gun = blend_n(scale_n(metal["n"], 0.45), height_to_normal_dx(slat_ridge * 0.55, 4.0), 0.75)
    save_pbr_set("T_Veh_Gunmetal", alb, n_gun, ao, rough, met)

    # ------------------------------------------------------------------
    # 8. T_Veh_TrackRubber — Bottom half: Track links (U-scrollable!); Top half: Tire tread
    # ------------------------------------------------------------------
    half = RES // 2
    ty = np.linspace(0.0, 1.0, half, endpoint=False, dtype=np.float32)[:, None]
    tx = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[None, :]
    tr_alb = np.zeros((RES, RES, 3), dtype=np.float32)
    tr_h = np.zeros((RES, RES), dtype=np.float32)
    tr_rough = np.full((RES, RES), 0.88, dtype=np.float32)
    tr_met = np.zeros((RES, RES), dtype=np.float32)
    tr_ao = np.ones((RES, RES), dtype=np.float32)

    # Top half (row 0..half, Blender V=0.5..1.0): Deep black-charcoal knobby chevron tire tread + crisp recessed dust
    chev = np.abs(np.sin((tx * 18.0 + np.abs(ty - 0.5) * 3.4) * np.pi))
    side_bar = smoothstep(0.03, 0.08, np.abs(ty - 0.5)) * smoothstep(0.49, 0.43, np.abs(ty - 0.5))
    lug = smoothstep(0.28, 0.46, chev) * side_bar
    # Mid-dark rubber base (sRGB ~0.24 so UE MI_Veh_TrackRubber Tint=(0.14,0.14,0.15) yields crisp charcoal-black rubber, never crushed zero!)
    t_base = recolor_lin(dmg_conc["alb"][:half, :], (0.24, 0.24, 0.25), contrast=0.48, keep_chroma=0.05)
    t_dust = (1.0 - lug) * (0.08 + 0.12 * n_macro[:half, :])
    t_dust = clamp01(t_dust)
    tr_alb[:half, :] = t_base * (1.0 - t_dust[:, :, None]) + srgb_to_lin(np.array((0.46, 0.39, 0.30)))[None, None, :] * t_dust[:, :, None]
    tr_h[:half, :] = lug * 0.95
    tr_rough[:half, :] = clamp01(0.84 + 0.10 * t_dust)
    tr_ao[:half, :] = clamp01(0.40 + 0.60 * lug)

    # Bottom half (row half..RES, Blender V=0.0..0.5): Tank track steel links + dual rubber pads
    link_phase = (tx * 16.0) % 1.0
    pin = (1.0 - smoothstep(0.06, 0.12, np.minimum(link_phase, 1.0 - link_phase))).astype(np.float32)
    pad_l = smoothstep(0.10, 0.16, ty) * smoothstep(0.46, 0.40, ty)
    pad_r = smoothstep(0.54, 0.60, ty) * smoothstep(0.90, 0.84, ty)
    pad_u = smoothstep(0.18, 0.26, link_phase) * smoothstep(0.82, 0.74, link_phase)
    rubber_pad = np.maximum(pad_l, pad_r) * pad_u
    link_metal = recolor_lin(metal["alb"][half:, :], (0.19, 0.16, 0.14), contrast=0.65, keep_chroma=0.12)
    pad_col = srgb_to_lin(np.array((0.095, 0.09, 0.085)))[None, None, :]
    tk_alb = link_metal * (1.0 - rubber_pad[:, :, None]) + pad_col * rubber_pad[:, :, None]
    tk_dust = clamp01((1.0 - rubber_pad) * (0.18 + 0.22 * n_macro[half:, :]) * (1.0 - 0.5 * pin))
    tk_alb = tk_alb * (1.0 - tk_dust[:, :, None]) + srgb_to_lin(np.array((0.50, 0.41, 0.30)))[None, None, :] * tk_dust[:, :, None]
    tr_alb[half:, :] = tk_alb
    tr_h[half:, :] = rubber_pad * 0.85 + pin * 0.55
    tr_rough[half:, :] = clamp01(0.62 + 0.24 * rubber_pad + 0.20 * tk_dust)
    tr_met[half:, :] = clamp01((1.0 - rubber_pad) * 0.72 * (1.0 - tk_dust * 0.85))
    tr_ao[half:, :] = clamp01(0.46 + 0.44 * np.maximum(rubber_pad, pin))

    tr_n = blend_n(scale_n(dmg_conc["n"], 0.30), height_to_normal_dx(tr_h, 5.2))
    save_pbr_set("T_Veh_TrackRubber", tr_alb, tr_n, tr_ao, tr_rough, tr_met)

    # ------------------------------------------------------------------
    # 9. T_Veh_OpticsGlass — Crisp dark tinted armored ballistic glass w/ subtle sky glint & thin dusty bezel
    # ------------------------------------------------------------------
    ty_f = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[:, None]
    tx_f = np.linspace(0.0, 1.0, RES, endpoint=False, dtype=np.float32)[None, :]
    border = np.maximum(
        1.0 - smoothstep(0.02, 0.08, np.minimum(tx_f, 1.0 - tx_f)),
        1.0 - smoothstep(0.02, 0.08, np.minimum(ty_f, 1.0 - ty_f)),
    )
    # Subtle armored ballistic green-slate tint with wiper arc contrast
    wiper = smoothstep(0.45, 0.56, np.hypot((tx_f - 0.5) * 1.1, (ty_f - 0.92) * 1.35))
    glass_alb = recolor_lin(metal["alb"], (0.24, 0.32, 0.36), contrast=0.18, keep_chroma=0.04)
    dust_b = clamp01(border * (0.35 + 0.25 * n_fine) + wiper * 0.08)
    glass_alb = glass_alb * (1.0 - dust_b[:, :, None]) + srgb_to_lin(np.array((0.44, 0.38, 0.30)))[None, None, :] * dust_b[:, :, None]
    glass_rough = clamp01(0.14 + 0.55 * dust_b + 0.04 * n_macro)
    glass_met = np.full((RES, RES), 0.12, dtype=np.float32) * (1.0 - dust_b)
    glass_ao = clamp01(1.0 - 0.30 * border)
    glass_n = np.zeros((RES, RES, 3), dtype=np.float32)
    glass_n[:, :, 2] = 1.0
    save_pbr_set("T_Veh_OpticsGlass", glass_alb, glass_n, glass_ao, glass_rough, glass_met)

    # ------------------------------------------------------------------
    # 10. T_Veh_DetailsAtlas — 4-quadrant utility atlas
    #   TL: Olive jerry cans / ammo boxes / wood crates
    #   TR: Engine deck louvers / radiator grille slats
    #   BL: Rusted fuel drums / unditching wood log / canvas tarp
    #   BR: Headlights, amber CIP lights, taillights, reflectors
    # ------------------------------------------------------------------
    da_alb = np.zeros((RES, RES, 3), dtype=np.float32)
    da_h = np.zeros((RES, RES), dtype=np.float32)
    da_rough = np.full((RES, RES), 0.72, dtype=np.float32)
    da_met = np.zeros((RES, RES), dtype=np.float32)
    da_ao = np.ones((RES, RES), dtype=np.float32)

    q_u = np.linspace(0.0, 1.0, half, endpoint=False, dtype=np.float32)[None, :]
    q_v = np.linspace(0.0, 1.0, half, endpoint=False, dtype=np.float32)[:, None]

    # TL: Olive metal stowage / jerry cans
    tl = recolor_lin(metal["alb"][:half, :half], (0.34, 0.37, 0.25), contrast=0.72, keep_chroma=0.16)
    x_rib = np.maximum(1.0 - smoothstep(0.02, 0.05, np.abs(q_u - q_v)), 1.0 - smoothstep(0.02, 0.05, np.abs(q_u - (1.0 - q_v))))
    tl = tl * (0.92 + 0.14 * x_rib[:, :, None])
    da_alb[:half, :half] = tl
    da_h[:half, :half] = x_rib * 0.45
    da_rough[:half, :half] = clamp01(0.58 + 0.22 * n_fine[:half, :half])
    da_met[:half, :half] = 0.48

    # TR: Engine deck / radiator louver grille (dark slotted slats)
    slat = smoothstep(0.32, 0.48, np.abs(np.sin(q_v * 20.0 * np.pi)))
    rib_v = (np.abs((q_u * 4.0) % 1.0 - 0.5) > 0.46).astype(np.float32)
    bar = np.maximum(slat, rib_v)
    tr = recolor_lin(metal["alb"][:half, half:], (0.28, 0.26, 0.22), contrast=0.70, keep_chroma=0.15)
    tr = tr * (0.14 + 0.86 * bar[:, :, None])
    da_alb[:half, half:] = tr
    da_h[:half, half:] = bar * 0.90
    da_rough[:half, half:] = clamp01(0.60 + 0.28 * (1.0 - bar))
    da_met[:half, half:] = 0.52 * bar
    da_ao[:half, half:] = clamp01(0.22 + 0.78 * bar)

    # BL: Rusted fuel drum / weathered timber unditching log & tarp (split L/R inside BL)
    log_col = recolor_lin(planks["alb"][half:, :half], (0.39, 0.30, 0.20), contrast=0.90, keep_chroma=0.25)
    drum_col = recolor_lin(corr["alb"][half:, :half], (0.38, 0.31, 0.22), contrast=0.80, keep_chroma=0.25)
    left_half = (q_u < 0.5).astype(np.float32)
    da_alb[half:, :half] = drum_col * left_half[:, :, None] + log_col * (1.0 - left_half[:, :, None])
    da_h[half:, :half] = np.sin(q_v * 16.0 * np.pi) * 0.25 * left_half
    da_rough[half:, :half] = clamp01(0.76 + 0.16 * n_macro[half:, :half])
    da_met[half:, :half] = 0.36 * left_half

    # BR: Lights quadrant (top-left headlight, top-right amber blinkers/CIP, bottom red taillight)
    br = np.zeros((half, half, 3), dtype=np.float32)
    hl_m = ((q_u < 0.5) & (q_v < 0.5)).astype(np.float32)
    am_m = ((q_u >= 0.5) & (q_v < 0.5)).astype(np.float32)
    rd_m = (q_v >= 0.5).astype(np.float32)
    br += hl_m[:, :, None] * srgb_to_lin(np.array((0.88, 0.85, 0.74)))[None, None, :]
    br += am_m[:, :, None] * srgb_to_lin(np.array((0.84, 0.52, 0.16)))[None, None, :]
    br += rd_m[:, :, None] * srgb_to_lin(np.array((0.68, 0.12, 0.10)))[None, None, :]
    lens_pat = 0.82 + 0.18 * np.cos(q_u * 48.0 * np.pi) * np.cos(q_v * 48.0 * np.pi)
    da_alb[half:, half:] = clamp01(br * lens_pat[:, :, None])
    da_rough[half:, half:] = 0.18
    da_met[half:, half:] = 0.05

    da_n = blend_n(scale_n(metal["n"], 0.35), height_to_normal_dx(da_h, 4.8))
    save_pbr_set("T_Veh_DetailsAtlas", da_alb, da_n, da_ao, da_rough, da_met)

    # ------------------------------------------------------------------
    # 11-12. Masked RGBA decal sheets
    # ------------------------------------------------------------------
    build_decals_sheet("T_Veh_Decals_US", "US", n_fine)
    build_decals_sheet("T_Veh_Decals_OPFOR", "OPFOR", n_fine)

    # ------------------------------------------------------------------
    # 13. T_Veh_Gunner_US — Desert ACH helmet / tan plate carrier + OCP camo sleeves
    #     Top half (Blender V=0.5..1.0): desert tan helmet cover w/ subtle ripstop
    #     Bottom-left (U<0.5, V<0.5): coyote-tan MOLLE vest; Bottom-right: US desert OCP camo
    # ------------------------------------------------------------------
    g_res = 1024
    gh = g_res // 2
    gn_m = fbm(g_res, (4, 8, 16, 32), seed=301)
    gn_f = fbm(g_res, (16, 32, 64), seed=317)
    gy = np.linspace(0.0, 1.0, g_res, endpoint=False, dtype=np.float32)[:, None]
    gx = np.linspace(0.0, 1.0, g_res, endpoint=False, dtype=np.float32)[None, :]
    g_weave = 0.5 + 0.5 * np.sin((gx + gy) * 2.0 * math.pi * 140.0)

    us_alb = np.zeros((g_res, g_res, 3), dtype=np.float32)
    us_h = np.zeros((g_res, g_res), dtype=np.float32)
    # Top half: Desert tan ACH helmet cover (warm sunlit khaki-tan + camo fabric flecks)
    helm_base = srgb_to_lin(np.array((0.64, 0.56, 0.42), dtype=np.float32))[None, None, :]
    helm_pat = smoothstep(0.48, 0.66, gn_m[:gh, :])
    us_alb[:gh, :] = helm_base * (0.86 + 0.24 * helm_pat[:, :, None]) * (0.94 + 0.10 * g_weave[:gh, :, None])
    us_h[:gh, :] = 0.35 * gn_m[:gh, :] + 0.20 * g_weave[:gh, :]
    # Bottom-left: Coyote-tan MOLLE plate carrier bands
    fy_m = (gy[gh:, :] * 12.0) % 1.0
    molle_b = smoothstep(0.18, 0.28, fy_m) * (1.0 - smoothstep(0.68, 0.78, fy_m))
    c_vest = srgb_to_lin(np.array((0.50, 0.42, 0.30), dtype=np.float32))[None, None, :]
    c_web = srgb_to_lin(np.array((0.58, 0.49, 0.35), dtype=np.float32))[None, None, :]
    us_alb[gh:, :gh] = (c_vest * (1.0 - molle_b[:, :, None]) + c_web * molle_b[:, :, None]) * (0.90 + 0.16 * gn_f[gh:, :gh, None])
    us_h[gh:, :gh] = 0.50 * molle_b + 0.20 * g_weave[gh:, :gh]
    # Bottom-right: US desert OCP camo cloth (arms/collar)
    ocp_tan = srgb_to_lin(np.array((0.52, 0.46, 0.34), dtype=np.float32))[None, None, :]
    ocp_ol = srgb_to_lin(np.array((0.28, 0.32, 0.21), dtype=np.float32))[None, None, :]
    ocp_br = srgb_to_lin(np.array((0.24, 0.18, 0.12), dtype=np.float32))[None, None, :]
    m_ol = smoothstep(0.45, 0.58, gn_m[gh:, gh:])[:, :, None]
    m_br = smoothstep(0.62, 0.72, gn_f[gh:, gh:])[:, :, None]
    us_alb[gh:, gh:] = ((ocp_tan * (1.0 - m_ol) + ocp_ol * m_ol) * (1.0 - m_br) + ocp_br * m_br) * (0.92 + 0.12 * g_weave[gh:, gh:, None])
    us_h[gh:, gh:] = 0.45 * gn_m[gh:, gh:] + 0.25 * g_weave[gh:, gh:]
    us_rough = clamp01(0.86 + 0.08 * gn_f)
    us_ao = clamp01(0.76 + 0.24 * us_h)
    us_met = np.zeros((g_res, g_res), dtype=np.float32)
    save_pbr_set("T_Veh_Gunner_US", us_alb, height_to_normal_dx(us_h, 3.0), us_ao, us_rough, us_met)

    # ------------------------------------------------------------------
    # 14. T_Veh_Gunner_OPFOR — Crisp Red-White Checkered Keffiyeh + Rugged Olive/Charcoal Tunic
    #     Top half (Blender V=0.5..1.0): High-contrast traditional red/white checkered keffiyeh!
    #     Bottom-left: Rugged olive-brown tunic/vest; Bottom-right: Charcoal-olive combat trousers/sleeves
    # ------------------------------------------------------------------
    op_alb = np.zeros((g_res, g_res, 3), dtype=np.float32)
    op_h = np.zeros((g_res, g_res), dtype=np.float32)
    # Crisp bold houndstooth / checkered red-and-white keffiyeh pattern on top half (clearly readable at RTS zoom!)
    kx = np.linspace(0.0, 10.0, g_res, endpoint=False, dtype=np.float32)[None, :]
    ky = np.linspace(0.0, 5.0, gh, endpoint=False, dtype=np.float32)[:, None]
    fx_k = kx % 1.0
    fy_k = ky % 1.0
    chk = (((fx_k < 0.5) ^ (fy_k < 0.5)).astype(np.float32))
    diag1 = (np.abs(np.sin((kx + ky) * math.pi)) > 0.72).astype(np.float32)
    kef_pat = clamp01(chk * 0.88 + diag1 * 0.25)
    kef_fold = smoothstep(0.15, 0.85, gn_m[:gh, :])
    k_white = srgb_to_lin(np.array((0.90, 0.87, 0.80), dtype=np.float32))[None, None, :]
    k_red = srgb_to_lin(np.array((0.52, 0.045, 0.040), dtype=np.float32))[None, None, :]
    op_alb[:gh, :] = (k_white * (1.0 - kef_pat[:, :, None]) + k_red * kef_pat[:, :, None]) * (0.76 + 0.30 * kef_fold[:, :, None])
    op_h[:gh, :] = 0.65 * kef_fold + 0.20 * kef_pat + 0.15 * g_weave[:gh, :]
    # Bottom-left: Olive-drab irregular tunic
    op_tun = srgb_to_lin(np.array((0.30, 0.29, 0.21), dtype=np.float32))[None, None, :]
    op_alb[gh:, :gh] = op_tun * (0.80 + 0.32 * gn_m[gh:, :gh, None]) * (0.92 + 0.12 * g_weave[gh:, :gh, None])
    op_h[gh:, :gh] = 0.55 * gn_m[gh:, :gh] + 0.25 * g_weave[gh:, :gh]
    # Bottom-right: Charcoal-olive combat sleeves & pants
    op_ch = srgb_to_lin(np.array((0.18, 0.19, 0.18), dtype=np.float32))[None, None, :]
    op_alb[gh:, gh:] = op_ch * (0.82 + 0.30 * gn_m[gh:, gh:, None]) * (0.92 + 0.12 * g_weave[gh:, gh:, None])
    op_h[gh:, gh:] = 0.55 * gn_m[gh:, gh:] + 0.25 * g_weave[gh:, gh:]
    op_rough = clamp01(0.90 + 0.06 * gn_f)
    op_ao = clamp01(0.68 + 0.32 * op_h)
    op_met = np.zeros((g_res, g_res), dtype=np.float32)
    save_pbr_set("T_Veh_Gunner_OPFOR", op_alb, height_to_normal_dx(op_h, 3.4), op_ao, op_rough, op_met)

    # Contact sheet preview (4x3 grid = 12 textures)
    names = [
        "T_Veh_US_CARC_Tan", "T_Veh_US_CARC_Trim", "T_Veh_OPFOR_OliveSand", "T_Veh_OPFOR_T55_Worn",
        "T_Veh_Hilux_White", "T_Veh_Hilux_RustRed", "T_Veh_Gunmetal", "T_Veh_TrackRubber",
        "T_Veh_OpticsGlass", "T_Veh_DetailsAtlas", "T_Veh_Decals_US", "T_Veh_Decals_OPFOR",
    ]
    cell = 256
    sheet = np.zeros((3 * cell, 4 * cell, 3), dtype=np.uint8)
    for idx, nm in enumerate(names):
        arr = load_raw_rgb(os.path.join(OUT_DIR, f"{nm}_BC.png"), size=cell)
        r, c = divmod(idx, 4)
        sheet[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(arr * 255.0 + 0.5, 0, 255).astype(np.uint8)
    save_png_rgb_u8(os.path.join(PREVIEW_DIR, "_vehicle_textures_sheet.png"), sheet)
    print("Saved previews/_vehicle_textures_sheet.png")
    print("=== DONE BUILDING VEHICLE TEXTURES ===")


if __name__ == "__main__":
    main()
