#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 2 2048x2048 Hyper-Realistic PBR Vehicle, Aircraft & Naval Skin Generator
============================================================================================
Generates 12 complete 2048x2048 weathered military PBR texture sets (36 crisp 2K PNGs) into
C:\\WW3_Build\\_Staging\\Converted\\Cycle2_Skins2K\\:
  - <name>_D.png   (Albedo / Diffuse RGB8, sunlit military luminance 0.26..0.52)
  - <name>_N.png   (Tangent-Space Normal RGB8 centered at (128,128,255), seamless wrap)
  - <name>_ARM.png (Linear Packed RGB8: R=AO, G=Roughness, B=Metallic)

12 Sets:
  1. Tank_NATO_Woodland
  2. Tank_NATO_Desert
  3. Tank_East_EMR
  4. Tank_Ukraine_MM14
  5. Tank_Axis_OliveSand
  6. Tank_Pac_Digital
  7. Technical_Weathered_Pickup
  8. Arty_SPG_Camo
  9. Heli_Gunship_Drab
  10. Jet_AirSup_Grey
  11. Jet_East_Splinter
  12. Submarine_AnEco_Hull

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\generate_c2_2k_vehicle_skins.py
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


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle2_Skins2K")
DEFAULT_SIZE = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 12 Cycle-2 2048x2048 PBR military vehicle/aircraft/naval skins.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for 2K skin PNGs.")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE, help="Square texture resolution (default 2048).")
    return parser.parse_args(argv)


# ==============================================================================
# Fast Lossless PNG Writer & Periodic Procedural Primitives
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


def make_uv_1d(size: int) -> Tuple[np.ndarray, np.ndarray]:
    """Return 1D coordinate vectors u_1d (1, W) and v_1d (H, 1) in [0, 1) for memory-lean broadcasting."""
    coords = (np.arange(size, dtype=np.float32) + 0.5) / size
    return coords[None, :], coords[:, None]


def _periodic_noise_1d(u1: np.ndarray, v1: np.ndarray, period_x: int, period_y: int, seed: int) -> np.ndarray:
    """Separable quintic periodic value noise using 1D broadcasting (very fast at 2048x2048)."""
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


def pixel_noise(u1: np.ndarray, v1: np.ndarray, cells_x: int, cells_y: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((cells_y, cells_x), dtype=np.float32)
    ix = np.floor(u1 * cells_x).astype(np.int32) % cells_x
    iy = np.floor(v1 * cells_y).astype(np.int32) % cells_y
    return grid[iy, ix]


def height_to_normal(height: np.ndarray, strength: float = 3.2) -> np.ndarray:
    """Compute seamless tangent-space normal map centered at (128, 128, 255) via wrapped Sobel gradients."""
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


# ==============================================================================
# Hard-Surface Armor / Panel / ERA / Bolt / Weld / Louver / Camo Features
# ==============================================================================

def panel_grid_details(
    u1: np.ndarray,
    v1: np.ndarray,
    nx: int,
    ny: int,
    stagger: bool = True,
    seam_w: float = 0.011,
    bolt_freq: int = 8,
    flush_fasteners: bool = False,
    weld_strength: float = 0.55,
) -> Dict[str, np.ndarray]:
    """
    Generate multi-scale armor panel features:
      - seam: recessed panel gap [0..1]
      - edge_band: chamfer/wear zone flanking panel seams [0..1]
      - bolts: crisp domed bolts or countersunk flush fasteners [0..1]
      - welds: rippled weld bead along panel joints [0..1]
      - pvar: deterministic per-panel tonal variation [0..1]
    """
    cell_y = np.floor(v1 * ny).astype(np.int32)
    if stagger:
        u_shift = (u1 + (0.5 / nx) * (cell_y % 2)) % 1.0
    else:
        u_shift = np.broadcast_to(u1, (v1.shape[0], u1.shape[1]))

    fx = (u_shift * nx) % 1.0
    fy = (v1 * ny) % 1.0
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    d_edge = np.minimum(dx, dy)

    seam = np.clip(1.0 - d_edge / seam_w, 0.0, 1.0)
    edge_band = np.clip(1.0 - np.abs(d_edge - seam_w * 1.55) / (seam_w * 2.6), 0.0, 1.0)

    # Bolts / flush rivets spaced evenly along panel perimeters
    rx_c = (fx * bolt_freq) % 1.0 - 0.5
    ry_c = (fy * bolt_freq) % 1.0 - 0.5
    border_off = seam_w * 3.1
    d_riv_h = np.sqrt((rx_c / bolt_freq) ** 2 + (dy - border_off) ** 2)
    d_riv_v = np.sqrt((dx - border_off) ** 2 + (ry_c / bolt_freq) ** 2)
    d_riv = np.minimum(d_riv_h, d_riv_v)
    riv_r = seam_w * (0.72 if flush_fasteners else 0.90)

    if flush_fasteners:
        # Flush aircraft ring groove + slight dome center
        ring = np.exp(-((d_riv - riv_r * 0.85) / (riv_r * 0.24)) ** 2)
        bolts = np.clip(1.0 - d_riv / riv_r, 0.0, 1.0) * 0.45 - ring * 0.65
    else:
        bolts = np.clip(1.0 - d_riv / riv_r, 0.0, 1.0)
        # Subtle hex-head crispness
        bolts = bolts * bolts * (3.0 - 2.0 * bolts)

    # Rippled weld beads along horizontal/vertical joints (modulated so not every seam is welded)
    ix = np.floor(u_shift * nx).astype(np.int32) % nx
    iy = cell_y % ny
    weld_sel = ((ix * 19 + iy * 37) % 3 == 0).astype(np.float32)
    ripple = 0.55 + 0.45 * np.sin((fx + fy) * np.float32(2.0 * np.pi * 22.0))
    welds = np.clip(1.0 - np.abs(d_edge - seam_w * 0.95) / (seam_w * 0.95), 0.0, 1.0) * ripple * weld_sel * weld_strength

    pvar = ((ix * 73 + iy * 151) % 31) / 30.0
    return {
        "seam": seam.astype(np.float32),
        "edge_band": edge_band.astype(np.float32),
        "bolts": bolts.astype(np.float32),
        "welds": welds.astype(np.float32),
        "pvar": pvar.astype(np.float32),
    }


def era_brick_layer(
    u1: np.ndarray,
    v1: np.ndarray,
    nx: int,
    ny: int,
    band_v_min: float = 0.18,
    band_v_max: float = 0.58,
    seed: int = 33,
) -> Dict[str, np.ndarray]:
    """Explosive Reactive Armor (ERA) brick matrix inside a belt/turret zone."""
    in_band = (v1 >= band_v_min) & (v1 <= band_v_max)
    fx = (u1 * nx) % 1.0
    fy = (v1 * ny) % 1.0
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    d_edge = np.minimum(dx, dy)

    gap = np.clip(1.0 - d_edge / 0.055, 0.0, 1.0) * in_band
    bevel = np.clip(d_edge / 0.095, 0.0, 1.0) * in_band
    # Two center-top/bottom mounting bolts per ERA brick
    bx1 = np.sqrt((fx - 0.24) ** 2 + (fy - 0.50) ** 2)
    bx2 = np.sqrt((fx - 0.76) ** 2 + (fy - 0.50) ** 2)
    brick_bolts = np.clip(1.0 - np.minimum(bx1, bx2) / 0.065, 0.0, 1.0) * in_band

    ix = np.floor(u1 * nx).astype(np.int32) % nx
    iy = np.floor(v1 * ny).astype(np.int32) % ny
    rng = np.random.default_rng(seed)
    var_tbl = rng.uniform(0.88, 1.12, size=(ny, nx)).astype(np.float32)
    bvar = np.where(in_band, var_tbl[iy, ix], 1.0)

    return {
        "mask": in_band.astype(np.float32),
        "gap": gap.astype(np.float32),
        "bevel": bevel.astype(np.float32),
        "bolts": brick_bolts.astype(np.float32),
        "var": bvar.astype(np.float32),
    }


def louver_vents(
    u1: np.ndarray,
    v1: np.ndarray,
    u_min: float,
    u_max: float,
    v_min: float,
    v_max: float,
    slats: int = 12,
) -> Tuple[np.ndarray, np.ndarray]:
    """Recessed engine deck cooling louver slats returning (mask, height_offset)."""
    box = (u1 >= u_min) & (u1 <= u_max) & (v1 >= v_min) & (v1 <= v_max)
    phase = ((v1 - v_min) / max(v_max - v_min, 1e-4) * slats) % 1.0
    slat_h = np.where(box, (0.5 - phase) * 0.9, 0.0).astype(np.float32)
    slot = np.where(box & (phase > 0.72), 1.0, 0.0).astype(np.float32)
    return box.astype(np.float32), (slat_h - slot * 0.65).astype(np.float32)


def splinter_camo_mask(u1: np.ndarray, v1: np.ndarray, seed: int, scale: float = 3.0) -> np.ndarray:
    """Crisp angular geometric splinter mask using Voronoi-like random plane cuts."""
    rng = np.random.default_rng(seed)
    h, w = v1.shape[0], u1.shape[1]
    acc = np.zeros((h, w), dtype=np.float32)
    for k in range(6):
        ang = rng.uniform(0.0, np.pi)
        freq = scale * rng.uniform(0.8, 1.8)
        ca, sa = np.float32(np.cos(ang) * freq), np.float32(np.sin(ang) * freq)
        # Periodic saw/triangle projection so splinter wraps seamlessly!
        proj = np.abs(((u1 * ca + v1 * sa + rng.random()) % 1.0) - 0.5) * 2.0
        acc += (proj > rng.uniform(0.38, 0.62)).astype(np.float32)
    return acc / 6.0


def scratch_field(u1: np.ndarray, v1: np.ndarray, seed: int) -> np.ndarray:
    """Fine straight directional battle scratches & abrasive micro-chipping clusters."""
    # High-frequency anisotropic brush/scrape streaks along two diagonal axes
    d1 = _periodic_noise_1d(u1, v1, 96, 12, seed=seed)
    d2 = _periodic_noise_1d(u1, v1, 14, 112, seed=seed + 19)
    # Tightly thresholded crisp micro-scrapes (no looping contour lines)
    s1 = np.clip((d1 - 0.74) * 5.0, 0.0, 1.0)
    s2 = np.clip((d2 - 0.75) * 5.0, 0.0, 1.0)
    # Localized wear clusters + fine peppered paint chips
    cluster = np.clip((fbm(u1, v1, 12, 3, seed=seed + 41) - 0.54) * 3.5, 0.0, 1.0)
    flecks = np.clip((_periodic_noise_1d(u1, v1, 192, 192, seed=seed + 71) - 0.78) * 5.0, 0.0, 1.0)
    return np.clip((np.maximum(s1, s2) * 0.75 + flecks * 0.55) * cluster, 0.0, 1.0)


def _assemble_pbr_armor(
    u1: np.ndarray,
    v1: np.ndarray,
    albedo: np.ndarray,
    p: Dict[str, np.ndarray],
    seed: int,
    base_rough: float = 0.68,
    steel_rgb: Tuple[float, float, float] = (0.48, 0.50, 0.52),
    mud_rgb: Optional[Tuple[float, float, float]] = None,
    mud_strength: float = 0.45,
    chip_strength: float = 0.65,
    streak_strength: float = 0.40,
    soot_strength: float = 0.0,
    rust_strength: float = 0.0,
    extra_height: Optional[np.ndarray] = None,
    extra_ao: Optional[np.ndarray] = None,
    normal_strength: float = 3.8,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """
    Shared hyper-detailed CoH3 / CoD MW PBR assembly pipeline.
    Strictly preserves sunlit albedo luminance, crisp bare-steel chips (rough 0.25..0.38, metal 0.82),
    and matte CARC paint (rough 0.58..0.88, metal 0.08).
    """
    rha_pit = fbm(u1, v1, 24, 4, seed=seed + 1)
    fine_grain = fbm(u1, v1, 64, 3, seed=seed + 2)
    mud_n = fbm(u1, v1, 6, 4, seed=seed + 3)
    streak_n = fbm(u1, v1, 18, 3, seed=seed + 4, base_py=3)
    chip_n = fbm(u1, v1, 28, 3, seed=seed + 5)
    scratches = scratch_field(u1, v1, seed + 6)

    col = albedo.copy()
    # Per-panel tonal variation + RHA steel micro-grain
    col *= (0.91 + 0.11 * p["pvar"][..., None] + 0.09 * rha_pit[..., None] + 0.04 * fine_grain[..., None])

    # Gravity-driven rain/oil streaks
    streak_m = np.clip((streak_n - 0.50) * 1.9 * streak_strength, 0.0, 0.44)
    col *= (1.0 - streak_m[..., None] * 0.42)

    # Optional soot / exhaust grime
    soot_m = np.zeros_like(rha_pit)
    if soot_strength > 0.0:
        soot_n = fbm(u1, v1, 10, 4, seed=seed + 11, base_py=4)
        soot_m = np.clip((soot_n - 0.44) * 1.9 * soot_strength, 0.0, 0.55)
        col = col * (1.0 - soot_m[..., None]) + np.array([0.13, 0.13, 0.13], dtype=np.float32) * soot_m[..., None]

    # Optional rust drips around seams/hatches
    rust_m = np.zeros_like(rha_pit)
    if rust_strength > 0.0:
        rust_n = fbm(u1, v1, 16, 3, seed=seed + 14, base_py=4)
        drip_zone = np.clip(1.0 - ((v1 * 6.0) % 1.0) * 2.4, 0.0, 1.0)
        rust_m = np.clip((rust_n - 0.48) * 2.2 * (0.35 + 0.65 * drip_zone) * rust_strength, 0.0, 0.58)
        col = col * (1.0 - rust_m[..., None]) + np.array([0.40, 0.21, 0.11], dtype=np.float32) * rust_m[..., None]

    # Mud splatters (concentrated near bottom skirt v > 0.65 plus splatter clusters)
    mud_m = np.zeros_like(rha_pit)
    if mud_rgb is not None and mud_strength > 0.0:
        skirt_bias = np.clip((v1 - 0.48) * 1.8, 0.18, 1.0)
        mud_m = np.clip((mud_n - 0.44) * 2.2 * skirt_bias * mud_strength, 0.0, 0.72)
        col = col * (1.0 - mud_m[..., None]) + np.array(mud_rgb, dtype=np.float32) * mud_m[..., None]

    # Chipped bare-steel along panel edges + battle scratches
    edge_chips = np.clip(p["edge_band"] * (chip_n - 0.36) * 2.9 * chip_strength, 0.0, 1.0)
    chips = np.clip(np.maximum(edge_chips, scratches * chip_strength * 0.85), 0.0, 1.0)
    steel = np.array(steel_rgb, dtype=np.float32)
    col = col * (1.0 - chips[..., None]) + steel * chips[..., None]

    # Recessed panel seams, raised weld beads & crisp metallic bolts
    col = col * (1.0 - 0.50 * p["seam"][..., None])
    col = col * (1.0 - 0.12 * p["welds"][..., None]) + p["welds"][..., None] * (steel * 0.28)
    bolt_pos = np.clip(p["bolts"], 0.0, 1.0)
    bolt_neg = np.clip(-p["bolts"], 0.0, 1.0)
    col = col * (1.0 - 0.40 * bolt_neg[..., None]) + bolt_pos[..., None] * (steel * 0.32)

    # Heightfield -> Tangent-space Normal
    h = (
        0.34 * rha_pit
        + 0.22 * fine_grain
        - 0.85 * p["seam"]
        + 0.62 * p["bolts"]
        + 0.48 * p["welds"]
        - 0.22 * chips
        + 0.20 * mud_m
    )
    if extra_height is not None:
        h = h + extra_height

    # ARM packing: R=AO, G=Roughness (0.58-0.88 paint, 0.25-0.38 bare steel), B=Metallic (0.08 paint, 0.82 steel)
    ao = 0.94 - 0.46 * p["seam"] - 0.16 * mud_m - 0.10 * streak_m - 0.12 * bolt_neg
    if extra_ao is not None:
        ao = ao - extra_ao
    ao = np.clip(ao, 0.24, 1.0)

    paint_rough = np.clip(base_rough + 0.14 * (rha_pit - 0.5) + 0.18 * mud_m + 0.12 * soot_m + 0.10 * rust_m + 0.08 * streak_m, 0.58, 0.88)
    steel_rough = np.clip(0.28 + 0.08 * fine_grain, 0.25, 0.38)
    metal_mask = np.clip(np.maximum(chips, np.maximum(bolt_pos * 0.85, p["welds"] * 0.55)) * (1.0 - 0.75 * mud_m), 0.0, 1.0)

    rough = paint_rough * (1.0 - metal_mask) + steel_rough * metal_mask
    metal = 0.08 * (1.0 - metal_mask) + 0.82 * metal_mask

    return to_u8(col), height_to_normal(h, normal_strength), pack_arm(ao, rough, metal)


# ==============================================================================
# 12 Cycle-2 2K Vehicle / Aircraft / Naval Skin Generators
# ==============================================================================

def gen_tank_nato_woodland(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. 3-tone NATO CARC woodland camo over RHA steel with ERA blocks, weld beads, mud & chipped steel."""
    p = panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=8, weld_strength=0.65)
    era = era_brick_layer(u1, v1, 12, 6, 0.22, 0.56, seed=2101)

    c_olive = np.array([0.33, 0.39, 0.26], dtype=np.float32)
    c_earth = np.array([0.38, 0.29, 0.20], dtype=np.float32)
    c_char  = np.array([0.19, 0.21, 0.19], dtype=np.float32)

    camo1 = fbm(u1, v1, 3, 3, seed=2102)
    camo2 = fbm(u1, v1, 4, 3, seed=2103)
    col = np.broadcast_to(c_olive, (v1.shape[0], u1.shape[1], 3)).copy()
    m_e = np.clip((camo1 - 0.46) * 9.0, 0.0, 1.0)[..., None]
    m_c = np.clip((0.36 - camo2) * 9.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_e) + c_earth * m_e
    col = col * (1.0 - m_c) + c_char * m_c

    # ERA brick bevels & slight tonal shift
    col *= era["var"][..., None]
    col *= (1.0 - 0.48 * era["gap"][..., None])
    extra_h = 0.28 * era["bevel"] - 0.78 * era["gap"] + 0.52 * era["bolts"]
    extra_ao = 0.42 * era["gap"]
    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2110, base_rough=0.68,
        mud_rgb=(0.30, 0.25, 0.18), mud_strength=0.65, chip_strength=0.72,
        streak_strength=0.45, extra_height=extra_h, extra_ao=extra_ao,
    )


def gen_tank_nato_desert(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Weathered US/Coalition CARC desert tan with dust crevices, oil streaks on engine louvers & sandblasted wear."""
    p = panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=8, weld_strength=0.50)
    l_mask, l_h = louver_vents(u1, v1, 0.18, 0.48, 0.14, 0.42, slats=14)
    l2_mask, l2_h = louver_vents(u1, v1, 0.56, 0.86, 0.14, 0.42, slats=14)
    vents = np.maximum(l_mask, l2_mask)
    vent_h = l_h + l2_h

    sand_wear = fbm(u1, v1, 7, 4, seed=2201)
    dust = fbm(u1, v1, 10, 3, seed=2202)
    oil = fbm(u1, v1, 16, 3, seed=2203, base_py=3)

    col = np.broadcast_to(np.array([0.56, 0.49, 0.36], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    # Sun-bleached & sandblasted primer patches
    wear_m = np.clip((sand_wear - 0.52) * 1.8, 0.0, 0.45)[..., None]
    col = col * (1.0 - wear_m) + np.array([0.64, 0.58, 0.45], dtype=np.float32) * wear_m
    # Dust accumulation in crevices
    dust_m = np.clip(p["seam"] * 0.75 + (dust - 0.58) * 0.8, 0.0, 0.55)[..., None]
    col = col * (1.0 - dust_m) + np.array([0.66, 0.60, 0.47], dtype=np.float32) * dust_m
    # Dark oil streaks around engine louvers
    oil_zone = np.where((v1 >= 0.14) & (v1 <= 0.68), 1.0, 0.25).astype(np.float32)
    oil_m = np.clip((oil - 0.44) * 1.9 * oil_zone * (0.45 + 0.55 * vents), 0.0, 0.68)[..., None]
    col = col * (1.0 - oil_m) + np.array([0.14, 0.13, 0.11], dtype=np.float32) * oil_m
    # Louver dark cavities
    col = col * (1.0 - 0.35 * np.clip(-vent_h, 0.0, 1.0)[..., None])

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2210, base_rough=0.72,
        mud_rgb=(0.45, 0.39, 0.29), mud_strength=0.35, chip_strength=0.62,
        streak_strength=0.40, extra_height=vent_h * 0.90, extra_ao=np.clip(-vent_h, 0.0, 1.0) * 0.50,
    )


def gen_tank_east_emr(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Russian/CIS olive-emerald armor with Kontakt-5 ERA bricks, dark soot weathering & rust streaks."""
    p = panel_grid_details(u1, v1, 5, 6, stagger=True, seam_w=0.012, bolt_freq=6, weld_strength=0.75)
    era = era_brick_layer(u1, v1, 10, 5, 0.16, 0.64, seed=2301)

    camo = fbm(u1, v1, 4, 3, seed=2302)
    col = np.broadcast_to(np.array([0.27, 0.36, 0.24], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    moss = np.clip((camo - 0.50) * 4.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - 0.45 * moss) + np.array([0.34, 0.40, 0.24], dtype=np.float32) * (0.45 * moss)

    col *= era["var"][..., None]
    col *= (1.0 - 0.52 * era["gap"][..., None])
    extra_h = 0.38 * era["bevel"] - 0.85 * era["gap"] + 0.55 * era["bolts"]
    extra_ao = 0.46 * era["gap"]

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2310, base_rough=0.69,
        mud_rgb=(0.28, 0.24, 0.18), mud_strength=0.50, chip_strength=0.76,
        streak_strength=0.52, soot_strength=0.55, rust_strength=0.58,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=4.0,
    )


def gen_tank_ukraine_mm14(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Authentic Ukrainian MM14 digital pixel camo (sage/ochre/slate/olive) over ERA-clad MBT hull."""
    p = panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=8, weld_strength=0.60)
    era = era_brick_layer(u1, v1, 12, 6, 0.20, 0.58, seed=2401)

    px_macro = pixel_noise(u1, v1, 40, 40, seed=2402) * 0.6 + pixel_noise(u1, v1, 80, 80, seed=2403) * 0.4
    px_micro = pixel_noise(u1, v1, 160, 160, seed=2404)

    # Authentic MM14 palette boosted for sunlit readability
    col = np.broadcast_to(np.array([0.46, 0.47, 0.35], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()  # Sage
    col[px_macro > 0.58] = [0.54, 0.48, 0.33]  # Ochre/sand pixel
    col[px_macro < 0.28] = [0.30, 0.33, 0.29]  # Slate grey-olive
    col[px_micro > 0.78] = [0.34, 0.39, 0.25]  # Deep olive fleck

    col *= era["var"][..., None]
    col *= (1.0 - 0.48 * era["gap"][..., None])
    extra_h = 0.32 * era["bevel"] - 0.80 * era["gap"] + 0.50 * era["bolts"]
    extra_ao = 0.44 * era["gap"]

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2410, base_rough=0.70,
        mud_rgb=(0.30, 0.26, 0.19), mud_strength=0.62, chip_strength=0.72,
        streak_strength=0.40, extra_height=extra_h, extra_ao=extra_ao,
    )


def gen_tank_axis_olivesand(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """5. Weathered desert-olive IRGC/Axis armor with hand-sprayed sand camo bands, field welds & heavy dust patina."""
    p = panel_grid_details(u1, v1, 5, 5, stagger=True, seam_w=0.013, bolt_freq=6, weld_strength=0.88)

    # Hand-sprayed diagonal sand bands with soft overspray edges
    warp = fbm(u1, v1, 4, 3, seed=2501)
    band_wave = np.sin((u1 * 2.0 + v1 * 3.0 + warp * 0.65) * np.float32(2.0 * np.pi))
    spray_mask = np.clip((band_wave + 0.15) * 2.4, 0.0, 1.0)[..., None]

    col_olive = np.array([0.34, 0.35, 0.23], dtype=np.float32)
    col_sand  = np.array([0.58, 0.51, 0.36], dtype=np.float32)
    col = col_olive * (1.0 - spray_mask) + col_sand * spray_mask

    # Heavy desert dust patina overall
    patina = fbm(u1, v1, 8, 4, seed=2502)
    pat_m = np.clip((patina - 0.36) * 1.4, 0.0, 0.45)[..., None]
    col = col * (1.0 - pat_m) + np.array([0.58, 0.52, 0.40], dtype=np.float32) * pat_m

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2510, base_rough=0.76,
        mud_rgb=(0.43, 0.37, 0.27), mud_strength=0.58, chip_strength=0.68,
        streak_strength=0.45, rust_strength=0.35, normal_strength=4.0,
    )


def gen_tank_pac_digital(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """6. Modern Indo-Pacific splinter-olive & slate composite armor with clean recessed bolts & ceramic sheen."""
    p = panel_grid_details(u1, v1, 8, 8, stagger=False, seam_w=0.009, bolt_freq=10, flush_fasteners=True, weld_strength=0.25)

    sp = splinter_camo_mask(u1, v1, seed=2601, scale=3.2)
    px = pixel_noise(u1, v1, 96, 96, seed=2602)

    col = np.broadcast_to(np.array([0.33, 0.39, 0.30], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    col[sp > 0.56] = [0.27, 0.31, 0.34]  # Composite slate-grey
    col[sp < 0.30] = [0.43, 0.45, 0.32]  # Light sage-olive
    col[px > 0.86] = [0.23, 0.26, 0.23]  # Micro-digital accent

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2610, base_rough=0.60,
        mud_rgb=(0.30, 0.28, 0.22), mud_strength=0.28, chip_strength=0.42,
        streak_strength=0.28, normal_strength=3.2,
    )


def gen_technical_weathered_pickup(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """7. Dusty sun-bleached desert beige/olive pickup body panels, scratched paint, rusty bed ribs, rubber & grille."""
    p = panel_grid_details(u1, v1, 4, 4, stagger=False, seam_w=0.012, bolt_freq=6, weld_strength=0.20)
    g_mask, g_h = louver_vents(u1, v1, 0.08, 0.44, 0.06, 0.26, slats=10)

    # Corrugated truck bed ribs in lower-right quadrant / band
    bed_mask = (u1 > 0.52) & (v1 < 0.45)
    rib_wave = np.sin(u1 * np.float32(2.0 * np.pi * 48.0))
    bed_ribs = np.where(bed_mask, rib_wave * 0.45, 0.0).astype(np.float32)

    # Black rubber trim band
    trim_mask = (v1 > 0.46) & (v1 < 0.51)

    bleach = fbm(u1, v1, 5, 4, seed=2701)
    col = np.broadcast_to(np.array([0.59, 0.53, 0.40], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    # Sun-bleached olive/tan two-tone field paint
    olive_m = np.clip((bleach - 0.54) * 5.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - olive_m) + np.array([0.41, 0.42, 0.30], dtype=np.float32) * olive_m

    # Dark steel grille vents
    col[g_mask > 0.5] = [0.22, 0.23, 0.24]
    col[g_h < -0.25] = [0.10, 0.11, 0.12]
    # Rubber trim (kept dark charcoal-slate, not pitch black)
    col[trim_mask[:, 0], :] = [0.18, 0.19, 0.20]

    extra_h = g_h + bed_ribs
    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2710, base_rough=0.66,
        mud_rgb=(0.38, 0.31, 0.21), mud_strength=0.68, chip_strength=0.75,
        streak_strength=0.45, rust_strength=0.62,
        extra_height=extra_h, extra_ao=np.clip(-g_h, 0.0, 1.0) * 0.45 + (bed_ribs < -0.2).astype(np.float32) * 0.25,
    )


def gen_arty_spg_camo(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """8. Heavy self-propelled howitzer woodland/ochre splinter camo with hydraulic grime, blast soot & ammo hatches."""
    p = panel_grid_details(u1, v1, 5, 5, stagger=True, seam_w=0.012, bolt_freq=8, weld_strength=0.65)
    # Recessed ammunition & engine hatches
    hatch = ((u1 > 0.15) & (u1 < 0.42) & (v1 > 0.15) & (v1 < 0.42)) | ((u1 > 0.58) & (u1 < 0.85) & (v1 > 0.58) & (v1 < 0.85))
    h_edge = (
        (np.abs(u1 - 0.15) < 0.008) | (np.abs(u1 - 0.42) < 0.008) |
        (np.abs(v1 - 0.15) < 0.008) | (np.abs(v1 - 0.42) < 0.008) |
        (np.abs(u1 - 0.58) < 0.008) | (np.abs(u1 - 0.85) < 0.008) |
        (np.abs(v1 - 0.58) < 0.008) | (np.abs(v1 - 0.85) < 0.008)
    ) & ((u1 > 0.14) & (u1 < 0.86) & (v1 > 0.14) & (v1 < 0.86))

    sp = splinter_camo_mask(u1, v1, seed=2801, scale=2.6)
    col = np.broadcast_to(np.array([0.33, 0.37, 0.25], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    col[sp > 0.55] = [0.49, 0.41, 0.25]  # Ochre splinter
    col[sp < 0.28] = [0.23, 0.22, 0.18]  # Dark umber splinter
    col[hatch] *= 1.04

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2810, base_rough=0.69,
        mud_rgb=(0.31, 0.26, 0.19), mud_strength=0.55, chip_strength=0.70,
        streak_strength=0.60, soot_strength=0.58,
        extra_height=-0.75 * h_edge.astype(np.float32), extra_ao=0.40 * h_edge.astype(np.float32),
    )


def gen_heli_gunship_drab(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """9. Matte US/NATO CARC dark olive-drab aircraft aluminum skin with dense flush rivets, soot & caution stripes."""
    p = panel_grid_details(u1, v1, 8, 8, stagger=True, seam_w=0.009, bolt_freq=10, flush_fasteners=True, weld_strength=0.0)

    col = np.broadcast_to(np.array([0.30, 0.34, 0.25], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    # Subtle amber hazard / caution chevron stripe along v in [0.10, 0.14]
    band = (v1 > 0.10) & (v1 < 0.14)
    chev = (((u1 * 24.0 + v1 * 24.0) % 1.0) > 0.48) & band
    col[band[:, 0], :] = [0.22, 0.23, 0.20]
    col[chev] = [0.64, 0.49, 0.15]

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=2910, base_rough=0.63,
        steel_rgb=(0.56, 0.58, 0.60), mud_rgb=None, mud_strength=0.0,
        chip_strength=0.46, streak_strength=0.45, soot_strength=0.62,
        normal_strength=3.0,
    )


def gen_jet_airsup_grey(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """10. Low-observable two-tone air superiority ghost grey (FS 36375 / 36320) with sawtooth RAM seams & titanium exhaust."""
    p = panel_grid_details(u1, v1, 8, 8, stagger=True, seam_w=0.008, bolt_freq=10, flush_fasteners=True, weld_strength=0.0)

    # Sawtooth stealth access seam
    saw_dist = np.abs(((u1 * 5.0) % 1.0) - np.abs(((v1 * 20.0) % 1.0) - 0.5) * 0.24 - 0.5)
    saw = np.clip(1.0 - saw_dist / 0.012, 0.0, 1.0)

    # Two-tone FS 36375 / FS 36320 air superiority camo
    camo = fbm(u1, v1, 3, 3, seed=3001)
    col = np.broadcast_to(np.array([0.49, 0.52, 0.56], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()  # FS 36375
    dark_zone = np.clip((camo - 0.46) * 6.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - dark_zone) + np.array([0.39, 0.42, 0.47], dtype=np.float32) * dark_zone  # FS 36320

    # Titanium exhaust heat-tint band near bottom edge (v > 0.84)
    exh_m = np.clip((v1 - 0.82) * 5.5, 0.0, 1.0)[..., None]
    ti_col = np.array([0.32, 0.31, 0.34], dtype=np.float32)
    col = col * (1.0 - exh_m * 0.75) + ti_col * (exh_m * 0.75)
    col = col * (1.0 - 0.35 * saw[..., None])

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=3010, base_rough=0.58,
        steel_rgb=(0.60, 0.62, 0.65), mud_rgb=None, mud_strength=0.0,
        chip_strength=0.30, streak_strength=0.35, soot_strength=0.32,
        extra_height=-0.55 * saw, extra_ao=0.35 * saw, normal_strength=2.8,
    )


def gen_jet_east_splinter(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """11. Eastern Su-35/MiG-29 blue-grey splinter airframe camo with riveted panels, oil streaks & scorched afterburner."""
    p = panel_grid_details(u1, v1, 7, 7, stagger=True, seam_w=0.009, bolt_freq=10, flush_fasteners=False, weld_strength=0.0)

    sp = splinter_camo_mask(u1, v1, seed=3101, scale=3.0)
    col = np.broadcast_to(np.array([0.45, 0.51, 0.56], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    col[sp > 0.58] = [0.33, 0.39, 0.45]  # Deep blue-grey
    col[sp < 0.28] = [0.56, 0.60, 0.63]  # Pale ice-grey

    # Scorched afterburner cowling near v > 0.80
    burn = np.clip((v1 - 0.78) * 4.5, 0.0, 1.0)[..., None]
    col = col * (1.0 - burn * 0.65) + np.array([0.26, 0.24, 0.25], dtype=np.float32) * (burn * 0.65)

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=3110, base_rough=0.60,
        steel_rgb=(0.58, 0.60, 0.63), mud_rgb=None, mud_strength=0.0,
        chip_strength=0.45, streak_strength=0.50, soot_strength=0.40,
        normal_strength=3.2,
    )


def gen_submarine_aneco_hull(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """12. Matte rubberized anechoic acoustic hull tiles with saltwater mineral streaks, flood-port louvers & welds."""
    p = panel_grid_details(u1, v1, 12, 16, stagger=True, seam_w=0.022, bolt_freq=4, flush_fasteners=True, weld_strength=0.70)
    l_mask, l_h = louver_vents(u1, v1, 0.12, 0.38, 0.22, 0.44, slats=10)
    l2_mask, l2_h = louver_vents(u1, v1, 0.62, 0.88, 0.22, 0.44, slats=10)
    vent_h = l_h + l2_h

    # Occasional missing acoustic tile exposing steel hull beneath
    ix = np.floor(u1 * 12).astype(np.int32) % 12
    iy = np.floor(v1 * 16).astype(np.int32) % 16
    missing_tile = (((ix * 31 + iy * 17) % 29) == 0).astype(np.float32)

    col = np.broadcast_to(np.array([0.28, 0.30, 0.32], dtype=np.float32), (v1.shape[0], u1.shape[1], 3)).copy()
    col = col * (1.0 - missing_tile[..., None]) + np.array([0.38, 0.39, 0.41], dtype=np.float32) * missing_tile[..., None]

    # Subtle saltwater mineral streaks
    salt = fbm(u1, v1, 14, 4, seed=3201, base_py=4)
    salt_m = np.clip((salt - 0.56) * 1.9, 0.0, 0.34)[..., None]
    col = col * (1.0 - salt_m) + np.array([0.58, 0.60, 0.62], dtype=np.float32) * salt_m

    return _assemble_pbr_armor(
        u1, v1, col, p, seed=3210, base_rough=0.80,
        steel_rgb=(0.44, 0.46, 0.48), mud_rgb=None, mud_strength=0.0,
        chip_strength=0.35, streak_strength=0.35, rust_strength=0.22,
        extra_height=vent_h * 0.85 - 0.45 * missing_tile,
        extra_ao=np.clip(-vent_h, 0.0, 1.0) * 0.45,
        normal_strength=3.4,
    )


SKIN_GENERATORS = {
    "Tank_NATO_Woodland": gen_tank_nato_woodland,
    "Tank_NATO_Desert": gen_tank_nato_desert,
    "Tank_East_EMR": gen_tank_east_emr,
    "Tank_Ukraine_MM14": gen_tank_ukraine_mm14,
    "Tank_Axis_OliveSand": gen_tank_axis_olivesand,
    "Tank_Pac_Digital": gen_tank_pac_digital,
    "Technical_Weathered_Pickup": gen_technical_weathered_pickup,
    "Arty_SPG_Camo": gen_arty_spg_camo,
    "Heli_Gunship_Drab": gen_heli_gunship_drab,
    "Jet_AirSup_Grey": gen_jet_airsup_grey,
    "Jet_East_Splinter": gen_jet_east_splinter,
    "Submarine_AnEco_Hull": gen_submarine_aneco_hull,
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
        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"
        b_d = write_rgb_png(d_path, d_u8)
        b_n = write_rgb_png(n_path, n_u8)
        b_arm = write_rgb_png(arm_path, arm_u8)
        dt = round(time.perf_counter() - ts, 2)
        records.append({
            "name": name,
            "size": size,
            "mean_luminance": round(lum, 4),
            "D_bytes": b_d,
            "N_bytes": b_n,
            "ARM_bytes": b_arm,
            "sec": dt,
        })
        print(f"  [OK] {name} ({size}x{size}, lum={lum:.3f}: D={b_d}B, N={b_n}B, ARM={b_arm}B) in {dt}s", flush=True)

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
    report_path = out_dir / "cycle2_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle2_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
