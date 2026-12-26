#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 3 Road, Automotive & Heavy Vehicle 2048x2048 PBR Skin Generator
=====================================================================================
Generates 6 ultra-crisp 2048x2048 PBR texture sets (18 lossless 2K PNGs) into
C:\\WW3_Build\\_Staging\\Converted\\Cycle3_Skins2K\\:
  - <name>_D.png   (Albedo / Diffuse RGB8, sRGB)
  - <name>_N.png   (Tangent-Space Normal RGB8 centered at (128,128,255), seamless wrap)
  - <name>_ARM.png (Linear Packed RGB8: R=AO, G=Roughness, B=Metallic)

6 Sets:
  1. OSM_Asphalt_Worn     — Weathered tarmac, aggregate, tire tracks, tar cracks, gravel shoulder, faded dashes
  2. Bridge_Concrete_Deck — Reinforced concrete deck, steel expansion joints, oil stains, chipped curb, yellow lines
  3. Car_Sedan_Slate      — Metallic dark slate-blue automotive clearcoat (0.22..0.34), door seams, dusty rockers (0.65)
  4. Car_Sedan_White      — Weathered sunlit off-white/silver civilian sedan & bus paint, seams, grime streaks
  5. Dozer_Armored_CARC   — Chipped CARC desert-olive armor, bright scraped blade edge, grease stains, mud skirts
  6. Tire_Rubber_Mud      — Deep knobby military off-road tread & steel rim with dried desert mud in grooves

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\generate_c3_road_and_car_skins.py
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle3_Skins2K")
DEFAULT_SIZE = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 6 Cycle-3 2048x2048 road, automotive & dozer PBR skins.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for 2K skin PNGs.")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE, help="Square texture resolution (default 2048).")
    return parser.parse_args(argv)


# ==============================================================================
# Lossless PNG Writer, Verification & Periodic Procedural Primitives
# ==============================================================================

def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgb_png(path: Path, rgb_u8: np.ndarray) -> int:
    """Write an (H, W, 3) uint8 RGB array as a valid lossless PNG."""
    h, w, c = rgb_u8.shape
    assert c == 3 and rgb_u8.dtype == np.uint8
    stride = w * 3
    raw = np.empty((h, stride + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = rgb_u8.reshape(h, stride)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(raw.tobytes(), level=3)
    png_bytes = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)
    return len(png_bytes)


def verify_png_header(path: Path, expected_size: int) -> Tuple[int, int, int, int]:
    """Validate PNG signature and IHDR (width, height, bit_depth, color_type)."""
    data = path.read_bytes()
    if not data.startswith(b"\x89PNG\r\n\x1a\n") or data[12:16] != b"IHDR":
        raise RuntimeError(f"Invalid PNG header in {path}")
    w, h, bit_depth, color_type = struct.unpack(">IIBB", data[16:26])
    if w != expected_size or h != expected_size or bit_depth != 8 or color_type != 2:
        raise RuntimeError(f"Unexpected PNG IHDR in {path}: {(w, h, bit_depth, color_type)}")
    return w, h, bit_depth, color_type


def make_uv_1d(size: int) -> Tuple[np.ndarray, np.ndarray]:
    coords = (np.arange(size, dtype=np.float32) + 0.5) / size
    return coords[None, :], coords[:, None]


def _periodic_noise_1d(u1: np.ndarray, v1: np.ndarray, period_x: int, period_y: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((period_y, period_x), dtype=np.float32)

    gx = u1 * period_x
    gy = v1 * period_y
    x0 = np.floor(gx).astype(np.int32) % period_x
    y0 = np.floor(gy).astype(np.int32) % period_y
    x1 = (x0 + 1) % period_x
    y1 = (y0 + 1) % period_y

    fx = gx - np.floor(gx)
    fy = gy - np.floor(gy)
    sx = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
    sy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)

    g00 = grid[y0, x0]
    g01 = grid[y0, x1]
    g10 = grid[y1, x0]
    g11 = grid[y1, x1]
    nx0 = g00 + sx * (g01 - g00)
    nx1 = g10 + sx * (g11 - g10)
    return nx0 + sy * (nx1 - nx0)


def fbm(
    u1: np.ndarray,
    v1: np.ndarray,
    base_px: int,
    octaves: int,
    seed: int,
    persistence: float = 0.52,
    base_py: Optional[int] = None,
) -> np.ndarray:
    if base_py is None:
        base_py = base_px
    acc = np.zeros((v1.shape[0], u1.shape[1]), dtype=np.float32)
    amp = np.float32(1.0)
    amp_sum = 0.0
    px, py = base_px, base_py
    for i in range(octaves):
        acc += amp * _periodic_noise_1d(u1, v1, px, py, seed + i * 97)
        amp_sum += float(amp)
        amp = np.float32(float(amp) * persistence)
        px *= 2
        py *= 2
    return np.clip(acc / np.float32(max(amp_sum, 1e-6)), 0.0, 1.0)


def cell_noise(u1: np.ndarray, v1: np.ndarray, cells_x: int, cells_y: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((cells_y, cells_x), dtype=np.float32)
    ix = np.floor(u1 * cells_x).astype(np.int32) % cells_x
    iy = np.floor(v1 * cells_y).astype(np.int32) % cells_y
    return grid[iy, ix]


def height_to_normal(height: np.ndarray, strength: float = 3.2) -> np.ndarray:
    """Compute seamless tangent-space normal map centered at (128, 128, 255)."""
    tl = np.roll(np.roll(height,  1, axis=0),  1, axis=1)
    tc = np.roll(height,  1, axis=0)
    tr = np.roll(np.roll(height,  1, axis=0), -1, axis=1)
    ml = np.roll(height,  1, axis=1)
    mr = np.roll(height, -1, axis=1)
    bl = np.roll(np.roll(height, -1, axis=0),  1, axis=1)
    bc = np.roll(height, -1, axis=0)
    br = np.roll(np.roll(height, -1, axis=0), -1, axis=1)

    s = np.float32(0.25 * strength)
    dx = (tr + np.float32(2.0) * mr + br - tl - np.float32(2.0) * ml - bl) * s
    dy = (bl + np.float32(2.0) * bc + br - tl - np.float32(2.0) * tc - tr) * s

    nx = -dx
    ny = -dy
    nz = np.ones_like(height, dtype=np.float32)
    inv_len = np.float32(1.0) / np.sqrt(nx * nx + ny * ny + nz * nz + np.float32(1e-8))
    n_rgb = np.stack((nx * inv_len * 0.5 + 0.5, ny * inv_len * 0.5 + 0.5, nz * inv_len * 0.5 + 0.5), axis=-1)
    return np.clip(n_rgb * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def pack_arm(ao: np.ndarray, rough: np.ndarray, metal: np.ndarray) -> np.ndarray:
    arm = np.stack((np.clip(ao, 0.0, 1.0), np.clip(rough, 0.0, 1.0), np.clip(metal, 0.0, 1.0)), axis=-1)
    return np.clip(arm * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def to_u8(rgb: np.ndarray) -> np.ndarray:
    return np.clip(rgb * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def mean_luminance(rgb_u8: np.ndarray) -> float:
    f = rgb_u8.astype(np.float32) / 255.0
    lum = 0.2126 * f[..., 0] + 0.7152 * f[..., 1] + 0.0722 * f[..., 2]
    return float(np.mean(lum))


def _broadcast_rgb(rgb: Tuple[float, float, float], h: int, w: int) -> np.ndarray:
    return np.broadcast_to(np.array(rgb, dtype=np.float32), (h, w, 3)).copy()


# ==============================================================================
# Shared Feature Builders
# ==============================================================================

def _automotive_panel_seams(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Crisp sedan door/hood/trunk panel seams, trim strip & handle slots."""
    h, w = v1.shape[0], u1.shape[1]
    u_lines = [0.005, 0.26, 0.52, 0.76, 0.995]
    v_lines = [0.005, 0.34, 0.72]

    d_min = np.full((h, w), 1.0, dtype=np.float32)
    for ul in u_lines:
        du = np.minimum(np.abs(u1 - ul), 1.0 - np.abs(u1 - ul))
        d_min = np.minimum(d_min, np.broadcast_to(du, (h, w)))
    for vl in v_lines:
        dv = np.abs(v1 - vl)
        d_min = np.minimum(d_min, np.broadcast_to(dv, (h, w)))

    seam = np.clip(1.0 - d_min / 0.0032, 0.0, 1.0)
    # Beltline black rubber/chrome molding strip around v in [0.54, 0.57]
    trim = ((v1 >= 0.54) & (v1 <= 0.57)).astype(np.float32)
    # Door handles near u=0.46 and u=0.71 at v in [0.44, 0.47]
    handle = (
        ((np.abs(u1 - 0.46) < 0.025) | (np.abs(u1 - 0.71) < 0.025))
        & (v1 >= 0.44) & (v1 <= 0.475)
    ).astype(np.float32)
    return seam, np.broadcast_to(trim, (h, w)).copy(), np.broadcast_to(handle, (h, w)).copy()


def _armor_panel_grid(
    u1: np.ndarray, v1: np.ndarray, nx: int, ny: int, seed: int = 3501,
) -> Dict[str, np.ndarray]:
    """Heavy military armor plate seams, hex bolts, rippled weld beads, and per-plate variation."""
    cell_y = np.floor(v1 * ny).astype(np.int32)
    u_shift = (u1 + (0.5 / nx) * (cell_y % 2)) % 1.0
    fx = (u_shift * nx) % 1.0
    fy = (v1 * ny) % 1.0
    d_edge = np.minimum(np.minimum(fx, 1.0 - fx), np.minimum(fy, 1.0 - fy))

    seam_w = 0.012
    seam = np.clip(1.0 - d_edge / seam_w, 0.0, 1.0)
    edge_band = np.clip(1.0 - np.abs(d_edge - seam_w * 1.6) / (seam_w * 2.8), 0.0, 1.0)

    # Bolts along panel perimeters
    bolt_freq = 8
    rx_c = (fx * bolt_freq) % 1.0 - 0.5
    ry_c = (fy * bolt_freq) % 1.0 - 0.5
    border_off = seam_w * 3.1
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    d_riv = np.minimum(
        np.sqrt((rx_c / bolt_freq) ** 2 + (dy - border_off) ** 2),
        np.sqrt((dx - border_off) ** 2 + (ry_c / bolt_freq) ** 2),
    )
    bolts = np.clip(1.0 - d_riv / (seam_w * 0.92), 0.0, 1.0)
    bolts = bolts * bolts * (3.0 - 2.0 * bolts)

    ix = np.floor(u_shift * nx).astype(np.int32) % nx
    iy = cell_y % ny
    weld_sel = ((ix * 17 + iy * 31) % 2 == 0).astype(np.float32)
    ripple = 0.55 + 0.45 * np.sin((fx + fy) * np.float32(2.0 * np.pi * 24.0))
    welds = np.clip(1.0 - np.abs(d_edge - seam_w * 0.95) / (seam_w * 0.95), 0.0, 1.0) * ripple * weld_sel * 0.72
    pvar = ((ix * 73 + iy * 151 + seed) % 31) / 30.0
    return {"seam": seam, "edge_band": edge_band, "bolts": bolts, "welds": welds, "pvar": pvar}


# ==============================================================================
# 6 Cycle-3 2K Road, Automotive & Heavy Vehicle PBR Generators
# ==============================================================================

def gen_osm_asphalt_worn(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Weathered dark grey tarmac with mineral aggregate, tire tracks, tar cracks, gravel shoulder & faded dashes."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    # Multi-scale crushed stone aggregate
    macro = fbm(u1, v1, 6, 4, seed=4101)
    med_agg = fbm(u1, v1, 48, 3, seed=4102)
    fine_grit = cell_noise(u1, v1, 512, 512, seed=4103)
    micro_grit = cell_noise(u1, v1, 1024, 1024, seed=4104)

    # Dark grey tarmac base
    col = _broadcast_rgb((0.18, 0.19, 0.20), h_sz, w_sz)
    col *= (0.86 + 0.20 * macro[..., None] + 0.12 * med_agg[..., None])
    # Mineral aggregate speckles (basalt + tiny pale quartz grit)
    quartz = np.clip((fine_grit - 0.87) * 7.5, 0.0, 1.0)
    dark_stone = np.clip((0.15 - micro_grit) * 6.0, 0.0, 1.0)
    col = col * (1.0 - 0.35 * quartz[..., None]) + np.array([0.44, 0.43, 0.41], dtype=np.float32) * (0.35 * quartz[..., None])
    col *= (1.0 - 0.24 * dark_stone[..., None])

    # Longitudinal tire-wear tracks (twin wheel paths per lane)
    track_centers = (0.24, 0.37, 0.63, 0.76)
    tire_wear = np.zeros((h_sz, w_sz), dtype=np.float32)
    for tc in track_centers:
        wobble = 0.008 * (fbm(u1, v1, 2, 2, seed=4110 + int(tc * 100)) - 0.5)
        dist = np.abs(u1 - tc + wobble)
        tire_wear = np.maximum(tire_wear, np.exp(-((dist / 0.042) ** 2)))
    col *= (1.0 - 0.20 * tire_wear[..., None])

    # Fine tar-sealed spider cracks (seamless warped ridge lines)
    c_field1 = fbm(u1, v1, 8, 4, seed=4120)
    c_field2 = fbm(u1, v1, 14, 4, seed=4121)
    ridge1 = np.clip(1.0 - np.abs(c_field1 - 0.50) / 0.009, 0.0, 1.0)
    ridge2 = np.clip(1.0 - np.abs(c_field2 - 0.48) / 0.007, 0.0, 1.0) * 0.75
    crack_zone = np.clip((fbm(u1, v1, 4, 3, seed=4122) - 0.42) * 3.8, 0.0, 1.0)
    cracks = np.maximum(ridge1, ridge2) * crack_zone
    # Shiny black bitumen tar sealant bordering crack
    tar_seal = np.clip(cracks * 1.4, 0.0, 1.0)
    col = col * (1.0 - 0.55 * tar_seal[..., None]) + np.array([0.09, 0.09, 0.10], dtype=np.float32) * (0.55 * tar_seal[..., None])

    # Dusty gravel shoulder edges (u < 0.085 or u > 0.915)
    edge_dist = np.minimum(u1, 1.0 - u1)
    sh_noise = fbm(u1, v1, 18, 4, seed=4130)
    shoulder_m = np.clip((0.085 + 0.025 * (sh_noise - 0.5) - edge_dist) * 28.0, 0.0, 1.0)
    gravel_col = np.array([0.39, 0.36, 0.31], dtype=np.float32) * (0.85 + 0.32 * fine_grit[..., None])
    col = col * (1.0 - shoulder_m[..., None]) + gravel_col * shoulder_m[..., None]

    # Faded broken white/cream center road-paint dashes (3 dashes along v)
    paint_chip = fbm(u1, v1, 32, 4, seed=4140)
    in_center = (np.abs(u1 - 0.50) < 0.015)
    dash_phase = (v1 * 3.0) % 1.0
    in_dash = in_center & (dash_phase > 0.14) & (dash_phase < 0.66)
    paint_alpha = np.where(in_dash, np.clip((paint_chip - 0.28) * 2.4, 0.0, 0.86), 0.0).astype(np.float32)
    paint_col = np.array([0.74, 0.72, 0.66], dtype=np.float32)
    col = col * (1.0 - paint_alpha[..., None]) + paint_col * paint_alpha[..., None]

    # Height, Normal & ARM
    h_map = (
        0.30 * med_agg
        + 0.26 * fine_grit
        + 0.14 * micro_grit
        + 0.36 * shoulder_m * fine_grit
        - 0.35 * cracks
        + 0.10 * paint_alpha
        - 0.08 * tire_wear
    )
    ao = np.clip(0.95 - 0.32 * cracks - 0.12 * dark_stone - 0.08 * tire_wear, 0.35, 1.0)
    rough = np.clip(
        0.84
        - 0.22 * tire_wear
        - 0.44 * tar_seal
        + 0.08 * shoulder_m
        - 0.10 * paint_alpha
        + 0.08 * (med_agg - 0.5),
        0.30, 0.94,
    )
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return to_u8(col), height_to_normal(h_map, strength=3.4), pack_arm(ao, rough, metal)


def gen_bridge_concrete_deck(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Weathered reinforced concrete highway bridge deck with steel expansion joints, oil stains & yellow divider."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    # Cast concrete slab texture + transverse broom-finish striations
    macro = fbm(u1, v1, 6, 4, seed=4201)
    pitting = fbm(u1, v1, 44, 3, seed=4202)
    broom = _periodic_noise_1d(u1, v1, 16, 384, seed=4203)
    grit = cell_noise(u1, v1, 512, 512, seed=4204)

    col = _broadcast_rgb((0.46, 0.45, 0.42), h_sz, w_sz)
    col *= (0.86 + 0.16 * macro[..., None] + 0.10 * pitting[..., None] + 0.06 * broom[..., None])

    # Subtle travel-lane tire darkening & motor oil drips
    lane_dist = np.minimum(np.abs(u1 - 0.32), np.abs(u1 - 0.68))
    tire_lane = np.exp(-((lane_dist / 0.08) ** 2))
    oil_n = fbm(u1, v1, 10, 4, seed=4210, base_py=4)
    oil_m = np.clip((oil_n - 0.54) * 2.2 * tire_lane, 0.0, 0.55)
    col = col * (1.0 - 0.22 * tire_lane[..., None])
    col = col * (1.0 - 0.58 * oil_m[..., None]) + np.array([0.14, 0.13, 0.11], dtype=np.float32) * (0.58 * oil_m[..., None])

    # Steel expansion-joint plates across bridge deck at v = 0.25 and v = 0.75
    dv_j = np.minimum(np.abs(v1 - 0.25), np.abs(v1 - 0.75))
    in_plate = (dv_j < 0.030).astype(np.float32)
    joint_gap = np.clip(1.0 - dv_j / 0.0045, 0.0, 1.0)
    # Interlocking steel plate teeth & bolts
    teeth_wave = (np.sin(u1 * np.float32(2.0 * np.pi * 32.0)) > 0.0).astype(np.float32)
    in_teeth = ((dv_j < 0.011) & (teeth_wave > 0.5)).astype(np.float32)
    bolt_u = ((u1 * 24.0) % 1.0) - 0.5
    bolt_v = ((dv_j - 0.019) / 0.012)
    plate_bolts = np.clip(1.0 - np.sqrt((bolt_u / 24.0) ** 2 + bolt_v ** 2) / 0.0055, 0.0, 1.0) * in_plate
    steel_mask = np.clip(in_plate - joint_gap * 0.8 + in_teeth * 0.5, 0.0, 1.0)
    steel_col = np.array([0.36, 0.37, 0.39], dtype=np.float32) * (0.85 + 0.25 * pitting[..., None])
    col = col * (1.0 - steel_mask[..., None]) + steel_col * steel_mask[..., None]
    col *= (1.0 - 0.65 * joint_gap[..., None])

    # Chipped outer curb concrete bands (u < 0.095 or u > 0.905)
    edge_d = np.minimum(u1, 1.0 - u1)
    curb_mask = np.clip((0.095 - edge_d) * 60.0, 0.0, 1.0)
    curb_seam = np.exp(-(((edge_d - 0.095) / 0.0035) ** 2))
    spall = np.clip((fbm(u1, v1, 24, 3, seed=4220) - 0.62) * 3.8 * np.exp(-(((edge_d - 0.092) / 0.015) ** 2)), 0.0, 1.0)
    col = col * (1.0 - 0.14 * curb_mask[..., None]) * (1.0 - 0.45 * curb_seam[..., None])
    col = col * (1.0 - 0.35 * spall[..., None]) + np.array([0.33, 0.32, 0.29], dtype=np.float32) * (0.35 * spall[..., None])

    # Worn double-yellow center divider lines (avoid painting over expansion-joint steel gap)
    d_yel = np.minimum(np.abs(u1 - 0.483), np.abs(u1 - 0.517))
    in_yel = (d_yel < 0.0075) & (in_plate < 0.5)
    y_wear = fbm(u1, v1, 28, 4, seed=4230)
    yel_alpha = np.where(in_yel, np.clip((y_wear - 0.25) * 2.5, 0.0, 0.90), 0.0).astype(np.float32)
    col = col * (1.0 - yel_alpha[..., None]) + np.array([0.74, 0.56, 0.14], dtype=np.float32) * yel_alpha[..., None]

    # Height, Normal & ARM
    h_map = (
        0.22 * pitting
        + 0.18 * broom
        + 0.12 * grit
        + 0.42 * curb_mask
        - 0.38 * curb_seam
        - 0.45 * spall
        + 0.32 * in_plate
        - 0.85 * joint_gap
        + 0.48 * plate_bolts
        + 0.08 * yel_alpha
    )
    ao = np.clip(0.94 - 0.52 * joint_gap - 0.38 * curb_seam - 0.25 * spall - 0.12 * oil_m, 0.25, 1.0)
    rough = np.clip(
        0.82
        - 0.12 * tire_lane
        - 0.42 * oil_m
        - 0.14 * yel_alpha
        + 0.08 * spall,
        0.28, 0.92,
    )
    rough = rough * (1.0 - steel_mask) + np.clip(0.38 + 0.10 * pitting, 0.32, 0.50) * steel_mask
    metal = 0.02 * (1.0 - steel_mask) + 0.84 * steel_mask
    return to_u8(col), height_to_normal(h_map, strength=3.4), pack_arm(ao, rough, metal)


def _gen_car_sedan_skin(
    u1: np.ndarray,
    v1: np.ndarray,
    base_rgb: Tuple[float, float, float],
    dust_rgb: Tuple[float, float, float],
    clean_rough_range: Tuple[float, float],
    metallic_base: float,
    seed: int,
    grime_strength: float = 0.20,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Shared automotive clearcoat metallic paint generator with door seams, trim & dusty lower rockers."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    seam, trim, handle = _automotive_panel_seams(u1, v1)

    flake = cell_noise(u1, v1, 1024, 1024, seed=seed + 1)
    orange_peel = fbm(u1, v1, 64, 3, seed=seed + 2)
    streak_n = fbm(u1, v1, 20, 3, seed=seed + 3, base_py=3)
    dust_n = fbm(u1, v1, 12, 4, seed=seed + 4)

    # Clearcoat body paint with subtle metallic flake shimmer
    col = _broadcast_rgb(base_rgb, h_sz, w_sz)
    col *= (0.95 + 0.08 * flake[..., None] + 0.04 * orange_peel[..., None])

    # Subtle rain-grime streaks under seams/trim
    grime_m = np.clip((streak_n - 0.52) * 2.0 * grime_strength, 0.0, 0.28)
    col *= (1.0 - grime_m[..., None] * 0.35)

    # Black rubber molding trim & dark chrome/satin door handles
    trim_col = np.array([0.16, 0.17, 0.18], dtype=np.float32)
    handle_col = np.array([0.24, 0.26, 0.28], dtype=np.float32)
    col = col * (1.0 - trim[..., None]) + trim_col * trim[..., None]
    col = col * (1.0 - handle[..., None]) + handle_col * handle[..., None]

    # Road dust mist on lower rocker panels (v > 0.72)
    rocker_grad = np.clip((v1 - 0.68) / 0.28, 0.0, 1.0)
    dust_m = np.clip((dust_n - 0.34) * 2.1 * rocker_grad, 0.0, 0.78)
    col = col * (1.0 - dust_m[..., None]) + np.array(dust_rgb, dtype=np.float32) * dust_m[..., None]

    # Dark recessed panel seam gaps
    col *= (1.0 - 0.65 * seam[..., None])

    h_map = (
        0.04 * orange_peel
        - 0.85 * seam
        + 0.35 * trim
        + 0.45 * handle
        + 0.12 * dust_m
    )
    ao = np.clip(0.96 - 0.60 * seam - 0.14 * dust_m - 0.10 * trim, 0.26, 1.0)

    r_lo, r_hi = clean_rough_range
    clearcoat_rough = np.clip(r_lo + (r_hi - r_lo) * (0.5 * orange_peel + 0.5 * flake), r_lo, r_hi)
    # Trim rubber & dusty lower edges reach ~0.65+ roughness
    rough = clearcoat_rough * (1.0 - trim) + np.float32(0.72) * trim
    rough = rough * (1.0 - dust_m) + np.float32(0.65) * dust_m
    rough = rough * (1.0 - seam) + np.float32(0.85) * seam

    metal = (metallic_base * (1.0 - trim) + 0.04 * trim) * (1.0 - dust_m) * (1.0 - seam)
    metal = np.clip(metal + 0.65 * handle * (1.0 - dust_m), 0.02, 0.90)
    return to_u8(col), height_to_normal(h_map, strength=2.6), pack_arm(ao, rough, metal)


def gen_car_sedan_slate(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Modern metallic dark slate-blue automotive clearcoat (0.22..0.34 rough) with dusty lower rockers (0.65)."""
    return _gen_car_sedan_skin(
        u1, v1,
        base_rgb=(0.16, 0.22, 0.31),
        dust_rgb=(0.45, 0.41, 0.35),
        clean_rough_range=(0.22, 0.34),
        metallic_base=0.64,
        seed=4300,
        grime_strength=0.14,
    )


def gen_car_sedan_white(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Weathered sunlit dusty off-white / silver civilian sedan & transit bus automotive paint."""
    return _gen_car_sedan_skin(
        u1, v1,
        base_rgb=(0.68, 0.69, 0.67),
        dust_rgb=(0.47, 0.42, 0.35),
        clean_rough_range=(0.25, 0.38),
        metallic_base=0.32,
        seed=4400,
        grime_strength=0.28,
    )


def gen_dozer_armored_carc(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """5. Heavy chipped CARC desert-olive armor steel with bright scraped blade edge, grease stains & mud skirts."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = _armor_panel_grid(u1, v1, 5, 5, seed=4501)

    rha = fbm(u1, v1, 20, 4, seed=4502)
    fine = fbm(u1, v1, 64, 3, seed=4503)
    chip_n = fbm(u1, v1, 24, 3, seed=4504)
    mud_n = fbm(u1, v1, 10, 4, seed=4505)
    grease_n = fbm(u1, v1, 12, 4, seed=4506, base_py=4)

    # Anisotropic horizontal blade-scrape abrasion along top band (v < 0.16)
    blade_zone = np.clip((0.17 - v1) * 18.0, 0.0, 1.0)
    scrape_h = _periodic_noise_1d(u1, v1, 12, 160, seed=4507)
    scrape_mask = np.clip(blade_zone * (0.45 + 0.65 * np.clip((scrape_h - 0.35) * 2.5, 0.0, 1.0)), 0.0, 1.0)

    # CARC desert-olive base
    col = _broadcast_rgb((0.43, 0.42, 0.30), h_sz, w_sz)
    col *= (0.90 + 0.11 * p["pvar"][..., None] + 0.09 * rha[..., None] + 0.04 * fine[..., None])

    # Hydraulic grease stains around seams/upper mechanical joints
    grease_m = np.clip((grease_n - 0.56) * 2.4 * (1.0 - blade_zone), 0.0, 0.62)
    col = col * (1.0 - grease_m[..., None]) + np.array([0.11, 0.10, 0.08], dtype=np.float32) * grease_m[..., None]

    # Mud-caked lower track skirts (v > 0.68)
    skirt_bias = np.clip((v1 - 0.62) * 3.0, 0.08, 1.0)
    mud_m = np.clip((mud_n - 0.40) * 2.4 * skirt_bias, 0.0, 0.85)
    col = col * (1.0 - mud_m[..., None]) + np.array([0.38, 0.31, 0.21], dtype=np.float32) * mud_m[..., None]

    # Chipped bare-steel along armor edges + bright scraped dozer blade wear edge
    edge_chips = np.clip(p["edge_band"] * (chip_n - 0.34) * 3.2, 0.0, 1.0)
    steel_mask = np.clip(np.maximum(edge_chips, scrape_mask), 0.0, 1.0) * (1.0 - 0.70 * mud_m)
    steel_col = np.array([0.58, 0.60, 0.63], dtype=np.float32) * (0.90 + 0.16 * scrape_h[..., None])
    col = col * (1.0 - steel_mask[..., None]) + steel_col * steel_mask[..., None]

    # Recessed armor seams, weld beads & heavy bolts
    col *= (1.0 - 0.52 * p["seam"][..., None])
    col = col * (1.0 - 0.14 * p["welds"][..., None]) + p["welds"][..., None] * np.array([0.24, 0.24, 0.22], dtype=np.float32)
    col = col * (1.0 - 0.15 * p["bolts"][..., None]) + p["bolts"][..., None] * np.array([0.26, 0.27, 0.28], dtype=np.float32)

    h_map = (
        0.32 * rha
        + 0.20 * fine
        - 0.85 * p["seam"]
        + 0.64 * p["bolts"]
        + 0.52 * p["welds"]
        + 0.32 * mud_m
        - 0.34 * scrape_mask * (1.0 - scrape_h)
    )
    ao = np.clip(0.94 - 0.48 * p["seam"] - 0.18 * mud_m - 0.10 * grease_m, 0.24, 1.0)
    paint_rough = np.clip(0.66 + 0.12 * (rha - 0.5) + 0.22 * mud_m - 0.32 * grease_m, 0.26, 0.92)
    steel_rough = np.clip(0.26 + 0.10 * fine, 0.24, 0.38)
    metal_m = np.clip(np.maximum(steel_mask, np.maximum(p["bolts"] * 0.85, p["welds"] * 0.55)), 0.0, 1.0)
    rough = paint_rough * (1.0 - metal_m) + steel_rough * metal_m
    metal = 0.08 * (1.0 - metal_m) + 0.86 * metal_m
    return to_u8(col), height_to_normal(h_map, strength=3.8), pack_arm(ao, rough, metal)


def gen_tire_rubber_mud(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """6. Deep knobby military off-road rubber tread & dark steel wheel rim with dried desert mud in grooves."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    rubber_grain = fbm(u1, v1, 72, 3, seed=4601)
    mud_n = fbm(u1, v1, 18, 4, seed=4602)
    fine_dust = cell_noise(u1, v1, 512, 512, seed=4603)

    # Tread region (v < 0.78) vs steel wheel rim band (v >= 0.78)
    in_rim = (v1 >= 0.78).astype(np.float32)

    # Deep military chevron/knobby lug pattern across (u, v)
    # Two mirrored chevron halves around u = 0.5 with central void & staggered outer blocks
    u_sym = np.abs(((u1 * 2.0) % 1.0) - 0.5) * 2.0  # 0 at center, 1 at shoulder
    lug_phase = (v1 * 18.0 + u_sym * 0.85) % 1.0
    in_lug_v = np.clip(1.0 - np.abs(lug_phase - 0.45) / 0.28, 0.0, 1.0)
    in_lug_u = np.clip((u_sym - 0.10) * 14.0, 0.0, 1.0) * np.clip((0.94 - u_sym) * 14.0, 0.0, 1.0)
    # Cross-siping notch splitting outer shoulder lugs
    sipe = np.clip(np.abs(u_sym - 0.56) * 26.0, 0.0, 1.0)
    lug_h = np.clip(in_lug_v * in_lug_u * sipe, 0.0, 1.0)
    # Sharpen bevel into flat-topped rubber lug
    lug_top = np.clip(lug_h * 2.2, 0.0, 1.0)

    # Base dark vulcanized tire rubber
    rubber_col = _broadcast_rgb((0.15, 0.15, 0.16), h_sz, w_sz)
    rubber_col *= (0.90 + 0.16 * rubber_grain[..., None] + 0.08 * fine_dust[..., None])

    # Dried desert mud/dust packed into tread grooves (inversely proportional to lug_top!)
    groove_mask = (1.0 - lug_top) * (1.0 - in_rim)
    mud_pack = np.clip(groove_mask * (0.55 + 0.55 * mud_n), 0.0, 0.92)
    # Light dust film even on lug bevel shoulders
    shoulder_dust = np.clip((1.0 - lug_h) * (mud_n - 0.25) * 1.4, 0.0, 0.45) * (1.0 - in_rim)
    dust_tot = np.maximum(mud_pack, shoulder_dust)
    mud_col = np.array([0.48, 0.40, 0.29], dtype=np.float32) * (0.86 + 0.24 * fine_dust[..., None])
    col = rubber_col * (1.0 - dust_tot[..., None]) + mud_col * dust_tot[..., None]

    # Steel wheel rim band (v >= 0.78) with rim lip seam & 16 bead-lock bolts
    rim_lip = np.exp(-(((v1 - 0.78) / 0.004) ** 2))
    rim_bolt_u = ((u1 * 16.0) % 1.0) - 0.5
    rim_bolt_v = (v1 - 0.85) / 0.08
    rim_bolts = np.clip(1.0 - np.sqrt((rim_bolt_u / 16.0) ** 2 + (rim_bolt_v * 0.08) ** 2) / 0.011, 0.0, 1.0) * in_rim
    rim_col = np.array([0.23, 0.24, 0.26], dtype=np.float32) * (0.88 + 0.18 * rubber_grain[..., None])
    rim_dust = np.clip((mud_n - 0.46) * 1.8 * in_rim, 0.0, 0.42)
    rim_col = rim_col * (1.0 - rim_dust[..., None]) + mud_col * rim_dust[..., None]
    col = col * (1.0 - in_rim[..., None]) + rim_col * in_rim[..., None]
    col *= (1.0 - 0.55 * rim_lip[..., None])
    col = col * (1.0 - 0.15 * rim_bolts[..., None]) + rim_bolts[..., None] * np.array([0.36, 0.37, 0.39], dtype=np.float32)

    h_map = (
        0.95 * lug_top * (1.0 - in_rim)
        + 0.14 * rubber_grain
        + 0.28 * mud_pack * mud_n
        + 0.35 * in_rim
        - 0.65 * rim_lip
        + 0.55 * rim_bolts
    )
    ao = np.clip(0.95 - 0.55 * groove_mask * 0.75 - 0.48 * rim_lip, 0.26, 1.0)
    rough_tire = np.clip(0.84 + 0.08 * dust_tot + 0.06 * (rubber_grain - 0.5), 0.78, 0.94)
    rough_rim = np.clip(0.38 + 0.30 * rim_dust + 0.08 * rubber_grain, 0.32, 0.75)
    rough = rough_tire * (1.0 - in_rim) + rough_rim * in_rim
    metal = 0.02 * (1.0 - in_rim) + np.clip(0.82 * (1.0 - rim_dust) + 0.20 * rim_bolts, 0.15, 0.88) * in_rim
    return to_u8(col), height_to_normal(h_map, strength=4.2), pack_arm(ao, rough, metal)


SKIN_GENERATORS = {
    "OSM_Asphalt_Worn":     gen_osm_asphalt_worn,
    "Bridge_Concrete_Deck": gen_bridge_concrete_deck,
    "Car_Sedan_Slate":      gen_car_sedan_slate,
    "Car_Sedan_White":      gen_car_sedan_white,
    "Dozer_Armored_CARC":   gen_dozer_armored_carc,
    "Tire_Rubber_Mud":      gen_tire_rubber_mud,
}


def build_all(out_dir: Path, size: int = DEFAULT_SIZE) -> Dict[str, object]:
    t0 = time.perf_counter()
    u1, v1 = make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, object]] = []
    for name, fn in SKIN_GENERATORS.items():
        ts = time.perf_counter()
        d_u8, n_u8, arm_u8 = fn(u1, v1)
        lum = mean_luminance(d_u8)
        mean_rough = float(np.mean(arm_u8[..., 1].astype(np.float32) / 255.0))
        mean_metal = float(np.mean(arm_u8[..., 2].astype(np.float32) / 255.0))

        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"

        b_d = write_rgb_png(d_path, d_u8)
        b_n = write_rgb_png(n_path, n_u8)
        b_arm = write_rgb_png(arm_path, arm_u8)

        for p in (d_path, n_path, arm_path):
            verify_png_header(p, size)

        dt = round(time.perf_counter() - ts, 2)
        records.append({
            "name": name,
            "size": size,
            "mean_luminance": round(lum, 4),
            "mean_roughness": round(mean_rough, 4),
            "mean_metallic": round(mean_metal, 4),
            "D_bytes": b_d,
            "N_bytes": b_n,
            "ARM_bytes": b_arm,
            "sec": dt,
        })
        print(
            f"  [OK] {name:20s} ({size}x{size} | lum={lum:.3f} rough={mean_rough:.2f} metal={mean_metal:.2f} | "
            f"D={b_d:,d}B, N={b_n:,d}B, ARM={b_arm:,d}B) in {dt}s",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == len(SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle3_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle3_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
