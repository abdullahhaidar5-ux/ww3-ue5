#!/usr/bin/env python3
"""
WW3 (UE 5.8) — 1024x1024 Seamless Weathered CoD MW + CoH3 PBR Unit Skin Generator
==================================================================================
Generates 17 complete PBR texture sets (51 seamless 1024x1024 PNGs) into
C:\\WW3_Build\\_Staging\\Converted\\UnitSkins\\:
  - <name>_D.png   (Albedo / Diffuse RGB8)
  - <name>_N.png   (Tangent-Space Normal RGB8, seamless wrap)
  - <name>_ARM.png (Packed Linear RGB8: R=AO, G=Roughness, B=Metallic)

Sets generated:
  Inf_Camo_West, Inf_Camo_East, Inf_Camo_Axis, Inf_Camo_Pac,
  Inf_HumanSkin, Inf_TacGear,
  Veh_Dozer_Mil, Veh_Armor_NATO, Veh_Armor_East, Veh_Armor_Desert,
  Veh_SAM_Tactical, Veh_Radar_Mil,
  Air_Stealth_Grey, Air_Heli_Olive,
  Naval_HazeGrey_Steel, Drone_Carbon_Slate, Missile_Tactical_White

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\generate_hyperreal_unit_skins.py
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


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\UnitSkins")
SIZE = 1024


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 1024x1024 seamless CoD MW / CoH3 PBR unit skins.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for UnitSkins PNGs.")
    parser.add_argument("--size", type=int, default=SIZE, help="Square texture resolution (default 1024).")
    return parser.parse_args(argv)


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
    idat = zlib.compress(raw.tobytes(), level=4)
    png_bytes = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)
    return len(png_bytes)


def _make_uv(size: int) -> Tuple[np.ndarray, np.ndarray]:
    coords = (np.arange(size, dtype=np.float32) + 0.5) / size
    return np.meshgrid(coords, coords)


def _periodic_noise(u: np.ndarray, v: np.ndarray, period: int, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    grid = rng.random((period, period), dtype=np.float32)
    gx = u * period
    gy = v * period
    x0 = np.floor(gx).astype(np.int32) % period
    y0 = np.floor(gy).astype(np.int32) % period
    x1 = (x0 + 1) % period
    y1 = (y0 + 1) % period

    fx = gx - np.floor(gx)
    fy = gy - np.floor(gy)
    sx = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
    sy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)

    nx0 = grid[y0, x0] + sx * (grid[y0, x1] - grid[y0, x0])
    nx1 = grid[y1, x0] + sx * (grid[y1, x1] - grid[y1, x0])
    return nx0 + sy * (nx1 - nx0)


def fbm(u: np.ndarray, v: np.ndarray, base_period: int, octaves: int, seed: int, persistence: float = 0.52) -> np.ndarray:
    acc = np.zeros_like(u, dtype=np.float32)
    amp = 1.0
    amp_sum = 0.0
    p = base_period
    for i in range(octaves):
        acc += amp * _periodic_noise(u, v, p, seed + i * 97)
        amp_sum += amp
        amp *= persistence
        p *= 2
    return np.clip(acc / max(amp_sum, 1e-6), 0.0, 1.0)


def pixel_noise(u: np.ndarray, v: np.ndarray, cells: int, seed: int) -> np.ndarray:
    """Crisp nearest-neighbor digital camo block field."""
    rng = np.random.default_rng(seed)
    grid = rng.random((cells, cells), dtype=np.float32)
    ix = np.floor(u * cells).astype(np.int32) % cells
    iy = np.floor(v * cells).astype(np.int32) % cells
    return grid[iy, ix]


def height_to_normal(height: np.ndarray, strength: float = 3.0) -> np.ndarray:
    """Compute seamless tangent-space normal map (OpenGL/UE-friendly) via wrapped Sobel gradients."""
    # Sobel-like 3x3 periodic derivative
    tl = np.roll(np.roll(height,  1, axis=0),  1, axis=1)
    tc = np.roll(height,  1, axis=0)
    tr = np.roll(np.roll(height,  1, axis=0), -1, axis=1)
    ml = np.roll(height,  1, axis=1)
    mr = np.roll(height, -1, axis=1)
    bl = np.roll(np.roll(height, -1, axis=0),  1, axis=1)
    bc = np.roll(height, -1, axis=0)
    br = np.roll(np.roll(height, -1, axis=0), -1, axis=1)

    dx = (tr + 2.0 * mr + br - tl - 2.0 * ml - bl) * (0.25 * strength)
    dy = (bl + 2.0 * bc + br - tl - 2.0 * tc - tr) * (0.25 * strength)

    nx = -dx
    ny = -dy
    nz = np.ones_like(height, dtype=np.float32)
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    n_rgb = np.stack((nx * inv_len * 0.5 + 0.5, ny * inv_len * 0.5 + 0.5, nz * inv_len * 0.5 + 0.5), axis=-1)
    return np.clip(n_rgb * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def pack_arm(ao: np.ndarray, rough: np.ndarray, metal: np.ndarray) -> np.ndarray:
    arm = np.stack((np.clip(ao, 0.0, 1.0), np.clip(rough, 0.0, 1.0), np.clip(metal, 0.0, 1.0)), axis=-1)
    return np.clip(arm * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def to_u8(rgb: np.ndarray) -> np.ndarray:
    return np.clip(rgb * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)


def ripstop_weave(u: np.ndarray, v: np.ndarray, threads: int = 128) -> np.ndarray:
    """Woven military ripstop fabric micro-grid + alternating twill."""
    su = np.sin(2.0 * np.pi * u * threads)
    sv = np.sin(2.0 * np.pi * v * threads)
    twill = 0.5 + 0.5 * (su * sv)
    # Stronger ripstop reinforcement threads every 8 threads
    ru = np.exp(-((np.abs((u * (threads // 8)) % 1.0 - 0.5)) * 18.0) ** 2)
    rv = np.exp(-((np.abs((v * (threads // 8)) % 1.0 - 0.5)) * 18.0) ** 2)
    return np.clip(0.55 * twill + 0.45 * np.maximum(ru, rv), 0.0, 1.0)


def panel_grid_and_rivets(
    u: np.ndarray, v: np.ndarray, nx: int, ny: int, stagger: bool = True,
    seam_w: float = 0.016, rivet_freq: int = 6,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """
    Returns (seam_mask, edge_wear_band, rivet_mask, per_panel_var) all in [0, 1].
    """
    cell_y = np.floor(v * ny).astype(np.int32)
    u_shift = (u + (0.5 / nx) * (cell_y % 2)) % 1.0 if stagger else u

    fx = (u_shift * nx) % 1.0
    fy = (v * ny) % 1.0
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    d_edge = np.minimum(dx, dy)

    seam = np.clip(1.0 - d_edge / seam_w, 0.0, 1.0)
    edge_band = np.clip(1.0 - np.abs(d_edge - seam_w * 1.4) / (seam_w * 2.4), 0.0, 1.0)

    # Circular domed rivets spaced cleanly along panel borders
    rx_c = (fx * rivet_freq) % 1.0 - 0.5
    ry_c = (fy * rivet_freq) % 1.0 - 0.5
    border_off = seam_w * 2.8
    d_riv_h = np.sqrt((rx_c / rivet_freq) ** 2 + (dy - border_off) ** 2)
    d_riv_v = np.sqrt((dx - border_off) ** 2 + (ry_c / rivet_freq) ** 2)
    riv_r = seam_w * 0.85
    rivets = np.clip(1.0 - np.minimum(d_riv_h, d_riv_v) / riv_r, 0.0, 1.0)

    # Deterministic per-panel tonal variation
    ix = np.floor(u_shift * nx).astype(np.int32) % nx
    iy = cell_y % ny
    pvar = ((ix * 73 + iy * 151) % 29) / 28.0
    return seam, edge_band, rivets, pvar


# ==============================================================================
# Material Generators
# ==============================================================================
def gen_inf_camo_west(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """NATO MultiCam woven ripstop fabric + dirt grime."""
    n1 = fbm(u, v, 4, 4, seed=101)
    n2 = fbm(u + 0.31, v + 0.17, 6, 4, seed=202)
    n3 = fbm(u + 0.67, v + 0.43, 12, 3, seed=303)
    weave = ripstop_weave(u, v, 144)
    grime = fbm(u, v, 4, 4, seed=404)

    # MultiCam palette (tan, sage, olive, earth brown, cream accent, dark brown)
    col = np.broadcast_to(np.array([0.46, 0.43, 0.32], dtype=np.float32), u.shape + (3,)).copy()
    col[n1 > 0.50] = [0.33, 0.37, 0.24]  # Olive green
    col[n2 > 0.57] = [0.27, 0.22, 0.16]  # Earth brown
    col[n2 < 0.33] = [0.56, 0.52, 0.39]  # Khaki tan
    col[n3 > 0.72] = [0.64, 0.60, 0.48]  # Pale cream fleck
    col[n3 < 0.26] = [0.16, 0.14, 0.11]  # Dark umber blotch

    # Blend fabric weave and dirt wear
    dirt = np.clip((grime - 0.52) * 1.4, 0.0, 0.35)[..., None]
    col = col * (0.90 + 0.18 * weave[..., None]) * (1.0 - dirt) + np.array([0.24, 0.20, 0.15], dtype=np.float32) * dirt

    h = 0.55 * weave + 0.25 * n3 + 0.20 * grime
    ao = 0.86 + 0.14 * weave - 0.20 * dirt[..., 0]
    rough = 0.80 + 0.12 * (1.0 - weave) + 0.06 * grime
    metal = np.zeros_like(u)
    return to_u8(col), height_to_normal(h, 2.2), pack_arm(ao, rough, metal)


def gen_inf_camo_east(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Russian EMR Digital Flora pixel fabric + field wear."""
    p_macro = pixel_noise(u, v, 32, seed=501) * 0.55 + pixel_noise(u, v, 64, seed=502) * 0.45
    p_micro = pixel_noise(u, v, 128, seed=503)
    weave = ripstop_weave(u, v, 136)
    wear = fbm(u, v, 5, 4, seed=504)

    col = np.broadcast_to(np.array([0.19, 0.25, 0.15], dtype=np.float32), u.shape + (3,)).copy()
    col[p_macro > 0.55] = [0.28, 0.33, 0.19]  # Moss green
    col[p_macro < 0.30] = [0.10, 0.12, 0.09]  # Near-black pixel
    col[p_micro > 0.82] = [0.38, 0.36, 0.23]  # Ochre speck

    fade = np.clip((wear - 0.45) * 0.6, 0.0, 0.25)[..., None]
    col = col * (0.88 + 0.20 * weave[..., None]) * (1.0 - fade) + np.array([0.28, 0.27, 0.22], dtype=np.float32) * fade

    h = 0.65 * weave + 0.20 * wear + 0.15 * p_micro
    ao = 0.85 + 0.15 * weave - 0.12 * wear
    rough = 0.82 + 0.12 * wear
    return to_u8(col), height_to_normal(h, 2.4), pack_arm(ao, rough, np.zeros_like(u))


def gen_inf_camo_axis(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Desert Olive/Khaki tactical BDU fabric + arid dust."""
    n1 = fbm(u * 1.0, v * 2.0, 4, 4, seed=601)
    n2 = fbm(u, v, 8, 3, seed=602)
    weave = ripstop_weave(u, v, 128)
    dust = fbm(u, v, 5, 4, seed=603)

    col = np.broadcast_to(np.array([0.43, 0.39, 0.27], dtype=np.float32), u.shape + (3,)).copy()
    # Subtle arid olive/sand brush mottling
    mottle = np.clip((n1 - 0.42) * 1.8, 0.0, 1.0)[..., None]
    col = col * (1.0 - 0.32 * mottle) + np.array([0.31, 0.32, 0.21], dtype=np.float32) * (0.32 * mottle)
    dust_m = np.clip((dust - 0.48) * 1.3, 0.0, 0.35)[..., None]
    col = col * (0.90 + 0.16 * weave[..., None]) * (1.0 - dust_m) + np.array([0.56, 0.50, 0.38], dtype=np.float32) * dust_m

    h = 0.62 * weave + 0.22 * n2 + 0.16 * dust
    ao = 0.86 + 0.14 * weave - 0.14 * dust
    rough = 0.84 + 0.10 * dust
    return to_u8(col), height_to_normal(h, 2.3), pack_arm(ao, rough, np.zeros_like(u))


def gen_inf_camo_pac(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Type-07 / MARPAT woodland digital fabric."""
    px1 = pixel_noise(u, v, 32, seed=701) * 0.6 + pixel_noise(u, v, 64, seed=702) * 0.4
    px2 = pixel_noise(u, v, 128, seed=703)
    weave = ripstop_weave(u, v, 144)
    grime = fbm(u, v, 5, 3, seed=704)

    col = np.broadcast_to(np.array([0.23, 0.29, 0.18], dtype=np.float32), u.shape + (3,)).copy()
    col[px1 > 0.60] = [0.33, 0.26, 0.18]  # Coyote brown
    col[px1 < 0.28] = [0.11, 0.13, 0.11]  # Charcoal
    col[px2 > 0.78] = [0.39, 0.42, 0.31]  # Sage digital fleck

    col = col * (0.90 + 0.18 * weave[..., None]) * (1.0 - 0.18 * grime[..., None])
    h = 0.64 * weave + 0.22 * grime + 0.14 * px2
    ao = 0.86 + 0.14 * weave - 0.12 * grime
    rough = 0.81 + 0.12 * grime
    return to_u8(col), height_to_normal(h, 2.3), pack_arm(ao, rough, np.zeros_like(u))


def gen_inf_human_skin(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Natural realistic warm human skin tone with pore micro-detail & matte roughness 0.58."""
    macro = fbm(u, v, 4, 4, seed=801)
    capillary = fbm(u, v, 16, 3, seed=802)
    pores = fbm(u, v, 96, 3, seed=803)

    base = np.array([0.66, 0.49, 0.39], dtype=np.float32)
    warm = np.array([0.70, 0.50, 0.41], dtype=np.float32)
    cool = np.array([0.58, 0.43, 0.35], dtype=np.float32)
    col = base * (1.0 - 0.14 * macro[..., None]) + warm * (0.09 * capillary[..., None]) + cool * (0.05 * macro[..., None])
    col *= (0.96 + 0.06 * pores[..., None])

    h = 0.65 * pores + 0.35 * capillary
    ao = 0.90 + 0.10 * pores
    rough = np.full_like(u, 0.58) + (pores - 0.5) * 0.08
    return to_u8(col), height_to_normal(h, 1.5), pack_arm(ao, rough, np.zeros_like(u))


def gen_inf_tac_gear(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Matte Cordura/MOLLE plate carrier & ballistic helmet dark olive/coyote webbing + scratches."""
    cordura = ripstop_weave(u, v, 192)
    wear = fbm(u, v, 6, 4, seed=901)
    scratches = fbm(u * 3.0, v * 0.5, 16, 3, seed=902)

    # Horizontal MOLLE PALS webbing bands every 8 rows
    molle_phase = (v * 10.0) % 1.0
    is_strap = (molle_phase > 0.22) & (molle_phase < 0.72)
    stitch_line = (np.abs(molle_phase - 0.26) < 0.025) | (np.abs(molle_phase - 0.68) < 0.025)
    bartack = ((np.abs((u * 16.0) % 1.0 - 0.5) < 0.06) & is_strap)

    col = np.broadcast_to(np.array([0.20, 0.21, 0.16], dtype=np.float32), u.shape + (3,)).copy()
    col[is_strap] = [0.25, 0.24, 0.18]
    col[stitch_line | bartack] = [0.33, 0.31, 0.23]

    scuff = np.clip((scratches - 0.68) * 2.5, 0.0, 0.35)[..., None]
    col = col * (0.86 + 0.22 * cordura[..., None]) * (1.0 - 0.22 * wear[..., None]) + scuff * np.array([0.36, 0.34, 0.29], dtype=np.float32)

    h = 0.50 * cordura + 0.35 * is_strap.astype(np.float32) + 0.15 * bartack.astype(np.float32) - 0.25 * scuff[..., 0]
    ao = 0.92 - 0.22 * stitch_line.astype(np.float32) - 0.12 * wear
    rough = 0.72 + 0.14 * cordura - 0.10 * scuff[..., 0]
    return to_u8(col), height_to_normal(h, 3.2), pack_arm(ao, rough, np.zeros_like(u))


def _armor_plate_skin(
    u: np.ndarray, v: np.ndarray,
    base_rgb: Tuple[float, float, float],
    patch_a: Optional[Tuple[float, float, float]],
    patch_b: Optional[Tuple[float, float, float]],
    mud_rgb: Tuple[float, float, float],
    nx: int, ny: int, seed: int,
    mud_strength: float = 0.55,
    chip_strength: float = 0.55,
    streak_strength: float = 0.35,
) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Shared weathered CARC military armor plate generator with bolts, welds, mud & chipped steel edges."""
    seam, edge_band, rivets, pvar = panel_grid_and_rivets(u, v, nx, ny, stagger=True, seam_w=0.014, rivet_freq=6)
    grain = fbm(u, v, 8, 4, seed=seed)
    mud_noise = fbm(u, v, 5, 4, seed=seed + 13)
    streak = fbm(u * 4.0, v * 0.5, 8, 3, seed=seed + 29)
    chip_noise = fbm(u, v, 24, 3, seed=seed + 41)

    col = np.broadcast_to(np.array(base_rgb, dtype=np.float32), u.shape + (3,)).copy()
    if patch_a is not None and patch_b is not None:
        camo_n = fbm(u, v, 3, 3, seed=seed + 7)
        m_a = np.clip((camo_n - 0.48) * 10.0, 0.0, 1.0)[..., None]
        m_b = np.clip((0.36 - camo_n) * 10.0, 0.0, 1.0)[..., None]
        col = col * (1.0 - m_a - m_b) + np.array(patch_a, dtype=np.float32) * m_a + np.array(patch_b, dtype=np.float32) * m_b

    # Per-panel paint fade & fine micro-grain
    col *= (0.91 + 0.10 * pvar[..., None] + 0.08 * grain[..., None])

    # Vertical oil/rain streaks
    streak_m = np.clip((streak - 0.52) * 1.8 * streak_strength, 0.0, 0.42)[..., None]
    col *= (1.0 - streak_m * 0.45)

    # Mud splatters concentrated on lower areas & random clusters
    mud_m = np.clip((mud_noise - 0.48) * 2.2 * mud_strength, 0.0, 0.72)[..., None]
    col = col * (1.0 - mud_m) + np.array(mud_rgb, dtype=np.float32) * mud_m

    # Chipped bare-steel scratches on panel edges
    chips = np.clip(edge_band * (chip_noise - 0.38) * 2.8 * chip_strength, 0.0, 1.0)
    steel = np.array([0.42, 0.44, 0.46], dtype=np.float32)
    col = col * (1.0 - chips[..., None]) + steel * chips[..., None]

    # Darken recessed seams and highlight rivets slightly
    col = col * (1.0 - 0.52 * seam[..., None]) + rivets[..., None] * np.array([0.08, 0.08, 0.08], dtype=np.float32)

    h = 0.45 * grain - 0.80 * seam + 0.55 * rivets - 0.18 * chips + 0.22 * mud_m[..., 0]
    ao = np.clip(0.94 - 0.48 * seam - 0.18 * mud_m[..., 0] - 0.10 * streak_m[..., 0], 0.25, 1.0)
    rough = np.clip(0.58 + 0.16 * grain + 0.26 * mud_m[..., 0] - 0.28 * chips + 0.12 * streak_m[..., 0], 0.22, 0.96)
    metal = np.clip(0.16 + 0.72 * chips + 0.45 * rivets - 0.14 * mud_m[..., 0], 0.0, 0.95)
    return to_u8(col), height_to_normal(h, 3.6), pack_arm(ao, rough, metal)


def gen_veh_dozer_mil(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Weathered CARC Desert Tan / Olive military armor paint + mud splatters + worn steel (replaces yellow!)."""
    return _armor_plate_skin(
        u, v, base_rgb=(0.45, 0.40, 0.28), patch_a=(0.30, 0.32, 0.22), patch_b=None,
        mud_rgb=(0.24, 0.19, 0.13), nx=4, ny=4, seed=1001, mud_strength=0.80, chip_strength=0.78,
    )


def gen_veh_armor_nato(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """CARC olive-drab / 3-tone NATO woodland armor steel."""
    return _armor_plate_skin(
        u, v, base_rgb=(0.25, 0.29, 0.19), patch_a=(0.24, 0.18, 0.13), patch_b=(0.11, 0.12, 0.11),
        mud_rgb=(0.22, 0.18, 0.13), nx=4, ny=4, seed=1101, mud_strength=0.55, chip_strength=0.60,
    )


def gen_veh_armor_east(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Russian weathered olive-green armor steel with grime streaks & chipped paint."""
    return _armor_plate_skin(
        u, v, base_rgb=(0.22, 0.28, 0.18), patch_a=None, patch_b=None,
        mud_rgb=(0.20, 0.17, 0.12), nx=4, ny=4, seed=1201, mud_strength=0.50, chip_strength=0.65, streak_strength=0.65,
    )


def gen_veh_armor_desert(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Sand-tan desert CARC armored plate with mud & desert grit."""
    return _armor_plate_skin(
        u, v, base_rgb=(0.56, 0.49, 0.36), patch_a=(0.46, 0.39, 0.28), patch_b=None,
        mud_rgb=(0.35, 0.29, 0.21), nx=4, ny=4, seed=1301, mud_strength=0.52, chip_strength=0.58,
    )


def gen_veh_sam_tactical(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Matte military olive launcher housing + subtle tactical hazard stencil bands (replaces toy red/yellow SAM!)."""
    d_u8, n_u8, arm_u8 = _armor_plate_skin(
        u, v, base_rgb=(0.24, 0.27, 0.19), patch_a=None, patch_b=None,
        mud_rgb=(0.21, 0.18, 0.13), nx=4, ny=4, seed=1401, mud_strength=0.35, chip_strength=0.45,
    )
    col = d_u8.astype(np.float32) / 255.0
    # Subtle muted olive-amber tactical stencil band near v in [0.10, 0.16]
    band = (v > 0.10) & (v < 0.16)
    diag = (((u * 18.0 + v * 18.0) % 1.0) > 0.5) & band
    col[band] = col[band] * 0.45 + np.array([0.16, 0.16, 0.14], dtype=np.float32) * 0.55
    col[diag] = col[diag] * 0.35 + np.array([0.48, 0.38, 0.14], dtype=np.float32) * 0.65
    return to_u8(col), n_u8, arm_u8


def gen_veh_radar_mil(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Weathered military olive steel & dark radar mesh dish."""
    seam, edge_band, rivets, pvar = panel_grid_and_rivets(u, v, 4, 4, stagger=False, seam_w=0.015, rivet_freq=6)
    grain = fbm(u, v, 8, 4, seed=1501)

    # Radar perforated hex/diamond mesh overlay
    gu = np.abs(np.sin(np.pi * u * 64.0))
    gv = np.abs(np.sin(np.pi * v * 64.0))
    mesh_hole = (gu * gv) > 0.32

    col = np.broadcast_to(np.array([0.23, 0.26, 0.20], dtype=np.float32), u.shape + (3,)).copy()
    col[mesh_hole] = [0.12, 0.14, 0.12]
    col *= (0.90 + 0.12 * pvar[..., None] + 0.08 * grain[..., None])
    col *= (1.0 - 0.45 * seam[..., None])

    h = 0.30 * grain + 0.40 * (~mesh_hole).astype(np.float32) - 0.70 * seam + 0.45 * rivets
    ao = np.clip(0.92 - 0.35 * mesh_hole.astype(np.float32) - 0.42 * seam, 0.25, 1.0)
    rough = np.where(mesh_hole, 0.42, 0.62) + (grain - 0.5) * 0.10
    metal = np.where(mesh_hole, 0.75, 0.28)
    return to_u8(col), height_to_normal(h, 3.4), pack_arm(ao, rough, metal)


def gen_air_stealth_grey(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Modern CoD MW matte gunship/stealth fighter low-observable composite dark gull-grey."""
    seam, edge_band, rivets, pvar = panel_grid_and_rivets(u, v, 6, 6, stagger=True, seam_w=0.011, rivet_freq=8)
    grain = fbm(u, v, 10, 4, seed=1601)
    soot = fbm(u * 3.0, v * 0.6, 6, 4, seed=1602)

    col = np.broadcast_to(np.array([0.28, 0.30, 0.33], dtype=np.float32), u.shape + (3,)).copy()
    # Sawtooth stealth access seam accent
    saw = np.abs(((u * 6.0) % 1.0) - np.abs(((v * 18.0) % 1.0) - 0.5) * 0.25 - 0.5) < 0.012
    col *= (0.93 + 0.10 * pvar[..., None] + 0.06 * grain[..., None])
    col *= (1.0 - 0.28 * np.clip((soot - 0.45) * 1.4, 0.0, 1.0)[..., None])
    col *= (1.0 - 0.42 * seam[..., None] - 0.35 * saw.astype(np.float32)[..., None])
    col += rivets[..., None] * 0.03

    h = 0.25 * grain - 0.65 * seam - 0.50 * saw.astype(np.float32) + 0.35 * rivets
    ao = np.clip(0.95 - 0.40 * seam - 0.32 * saw.astype(np.float32), 0.35, 1.0)
    rough = np.clip(0.46 + 0.14 * grain + 0.18 * soot, 0.28, 0.78)
    metal = np.clip(0.24 + 0.20 * rivets, 0.15, 0.65)
    return to_u8(col), height_to_normal(h, 2.6), pack_arm(ao, rough, metal)


def gen_air_heli_olive(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Matte tactical dark olive-drab attack helicopter skin with exhaust soot & panel rivets."""
    seam, edge_band, rivets, pvar = panel_grid_and_rivets(u, v, 6, 6, stagger=True, seam_w=0.012, rivet_freq=8)
    grain = fbm(u, v, 8, 4, seed=1701)
    soot = fbm(u * 2.5, v * 0.7, 5, 4, seed=1702)

    col = np.broadcast_to(np.array([0.20, 0.23, 0.16], dtype=np.float32), u.shape + (3,)).copy()
    col *= (0.91 + 0.10 * pvar[..., None] + 0.08 * grain[..., None])
    soot_m = np.clip((soot - 0.46) * 1.6, 0.0, 0.50)[..., None]
    col = col * (1.0 - soot_m) + np.array([0.07, 0.07, 0.07], dtype=np.float32) * soot_m
    col = col * (1.0 - 0.45 * seam[..., None]) + rivets[..., None] * 0.04

    h = 0.35 * grain - 0.70 * seam + 0.50 * rivets
    ao = np.clip(0.93 - 0.45 * seam - 0.15 * soot_m[..., 0], 0.30, 1.0)
    rough = np.clip(0.56 + 0.12 * grain + 0.22 * soot_m[..., 0], 0.35, 0.88)
    metal = np.clip(0.22 + 0.38 * rivets, 0.15, 0.75)
    return to_u8(col), height_to_normal(h, 3.0), pack_arm(ao, rough, metal)


def gen_naval_hazegrey_steel(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Authentic warship haze-grey steel hull with riveted plates, rust drips & salt grime."""
    seam, edge_band, rivets, pvar = panel_grid_and_rivets(u, v, 4, 8, stagger=True, seam_w=0.013, rivet_freq=8)
    grain = fbm(u, v, 8, 4, seed=1801)
    rust_drip = fbm(u * 6.0, v * 0.45, 6, 4, seed=1802)
    salt = fbm(u, v, 12, 3, seed=1803)

    # US Navy / NATO Haze Grey FS 26270
    col = np.broadcast_to(np.array([0.38, 0.41, 0.45], dtype=np.float32), u.shape + (3,)).copy()
    col *= (0.91 + 0.10 * pvar[..., None] + 0.08 * grain[..., None])

    # Vertical rust streaks hanging down from horizontal plate seams
    drip_zone = np.clip(1.0 - ((v * 8.0) % 1.0) * 2.2, 0.0, 1.0)
    rust_m = np.clip((rust_drip - 0.50) * 2.2 * (0.35 + 0.65 * drip_zone), 0.0, 0.65)[..., None]
    col = col * (1.0 - rust_m) + np.array([0.36, 0.19, 0.10], dtype=np.float32) * rust_m

    # White/grey dried salt spray crust
    salt_m = np.clip((salt - 0.66) * 2.0, 0.0, 0.28)[..., None]
    col = col * (1.0 - salt_m) + np.array([0.58, 0.60, 0.62], dtype=np.float32) * salt_m

    col = col * (1.0 - 0.48 * seam[..., None]) + rivets[..., None] * 0.04
    h = 0.35 * grain - 0.72 * seam + 0.48 * rivets + 0.18 * rust_m[..., 0]
    ao = np.clip(0.94 - 0.45 * seam - 0.18 * rust_m[..., 0], 0.25, 1.0)
    rough = np.clip(0.48 + 0.14 * grain + 0.32 * rust_m[..., 0] + 0.22 * salt_m[..., 0], 0.28, 0.94)
    metal = np.clip(0.46 + 0.35 * rivets - 0.38 * rust_m[..., 0] - 0.30 * salt_m[..., 0], 0.05, 0.90)
    return to_u8(col), height_to_normal(h, 3.2), pack_arm(ao, rough, metal)


def gen_drone_carbon_slate(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Matte low-observable UAV carbon-grey composite + panel seams."""
    seam, _edge, rivets, pvar = panel_grid_and_rivets(u, v, 6, 6, stagger=False, seam_w=0.010, rivet_freq=8)
    # 2x2 diagonal twill carbon fiber weave
    cu = (np.floor(u * 256.0).astype(np.int32))
    cv = (np.floor(v * 256.0).astype(np.int32))
    twill = (((cu + cv) % 4) < 2).astype(np.float32)
    grain = fbm(u, v, 10, 3, seed=1901)

    col = np.broadcast_to(np.array([0.15, 0.16, 0.18], dtype=np.float32), u.shape + (3,)).copy()
    col *= (0.86 + 0.18 * twill[..., None] + 0.08 * pvar[..., None])
    col = col * (1.0 - 0.45 * seam[..., None]) + rivets[..., None] * 0.04

    h = 0.45 * twill + 0.15 * grain - 0.60 * seam + 0.35 * rivets
    ao = np.clip(0.94 - 0.42 * seam - 0.08 * (1.0 - twill), 0.35, 1.0)
    rough = np.clip(0.38 + 0.14 * twill + 0.10 * grain, 0.24, 0.68)
    metal = np.clip(0.22 + 0.25 * rivets, 0.15, 0.60)
    return to_u8(col), height_to_normal(h, 2.4), pack_arm(ao, rough, metal)


def gen_missile_tactical_white(u: np.ndarray, v: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Matte white/light-grey missile casing with crisp panel rings, red/yellow bands & stenciling."""
    seam, _edge, rivets, pvar = panel_grid_and_rivets(u, v, 4, 8, stagger=False, seam_w=0.011, rivet_freq=8)
    grain = fbm(u, v, 10, 3, seed=2001)

    col = np.broadcast_to(np.array([0.78, 0.79, 0.80], dtype=np.float32), u.shape + (3,)).copy()
    col *= (0.94 + 0.06 * pvar[..., None] + 0.05 * grain[..., None])

    # High-visibility red/yellow warhead & telemetry bands
    red_band = (v > 0.16) & (v < 0.22)
    yel_band = (v > 0.76) & (v < 0.81)
    # Subtle dark stencil dashes
    stencil = (v > 0.46) & (v < 0.49) & (((u * 24.0) % 1.0) < 0.55) & (u > 0.15) & (u < 0.85)

    col[red_band] = [0.76, 0.16, 0.11]
    col[yel_band] = [0.85, 0.64, 0.10]
    col[stencil] = [0.16, 0.17, 0.18]
    col = col * (1.0 - 0.42 * seam[..., None]) - rivets[..., None] * 0.04

    h = 0.20 * grain - 0.65 * seam + 0.35 * rivets
    ao = np.clip(0.95 - 0.42 * seam, 0.40, 1.0)
    rough = np.clip(0.40 + 0.12 * grain, 0.26, 0.65)
    metal = np.clip(0.18 + 0.45 * rivets, 0.12, 0.75)
    return to_u8(col), height_to_normal(h, 2.5), pack_arm(ao, rough, metal)


SKIN_GENERATORS = {
    "Inf_Camo_West": gen_inf_camo_west,
    "Inf_Camo_East": gen_inf_camo_east,
    "Inf_Camo_Axis": gen_inf_camo_axis,
    "Inf_Camo_Pac": gen_inf_camo_pac,
    "Inf_HumanSkin": gen_inf_human_skin,
    "Inf_TacGear": gen_inf_tac_gear,
    "Veh_Dozer_Mil": gen_veh_dozer_mil,
    "Veh_Armor_NATO": gen_veh_armor_nato,
    "Veh_Armor_East": gen_veh_armor_east,
    "Veh_Armor_Desert": gen_veh_armor_desert,
    "Veh_SAM_Tactical": gen_veh_sam_tactical,
    "Veh_Radar_Mil": gen_veh_radar_mil,
    "Air_Stealth_Grey": gen_air_stealth_grey,
    "Air_Heli_Olive": gen_air_heli_olive,
    "Naval_HazeGrey_Steel": gen_naval_hazegrey_steel,
    "Drone_Carbon_Slate": gen_drone_carbon_slate,
    "Missile_Tactical_White": gen_missile_tactical_white,
}


def build_all(out_dir: Path, size: int = SIZE) -> Dict[str, object]:
    t0 = time.perf_counter()
    u, v = _make_uv(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, object]] = []
    for name, fn in SKIN_GENERATORS.items():
        d_u8, n_u8, arm_u8 = fn(u, v)
        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"
        b_d = write_rgb_png(d_path, d_u8)
        b_n = write_rgb_png(n_path, n_u8)
        b_arm = write_rgb_png(arm_path, arm_u8)
        records.append({
            "name": name,
            "size": size,
            "D_bytes": b_d,
            "N_bytes": b_n,
            "ARM_bytes": b_arm,
        })
        print(f"  [OK] {name} ({size}x{size}: D={b_d}B, N={b_n}B, ARM={b_arm}B)")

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
    report_path = out_dir / "unit_skins_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[UnitSkins] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
