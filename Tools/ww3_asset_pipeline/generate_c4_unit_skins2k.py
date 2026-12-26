#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 4 2048x2048 Armor, Naval, Radar & Bunker PBR Skin Generator
=================================================================================
Generates 4 ultra-crisp 2048x2048 weathered military PBR texture sets (12 lossless 2K PNGs) into
C:\\WW3_Build\\_Staging\\Converted\\Cycle4_Skins2K\\:
  - <name>_D.png   (Albedo / Diffuse RGB8, calibrated sunlit military luminance 0.30..0.48)
  - <name>_N.png   (Tangent-Space Normal RGB8 centered at (128,128,255), seamless wrap)
  - <name>_ARM.png (Linear Packed RGB8: R=AO, G=Roughness, B=Metallic)

4 Sets:
  1. SAM_Stealth_Armor        — Modern olive-slate CARC air-defense chassis & missile canisters
                                with stencil warning chevrons, rivets, weld seams & hull dust
  2. Naval_Stealth_Corvette   — Modern low-observable matte haze-grey marine steel hull plating,
                                welded seams, waterline salt spray, anti-skid deck grip & gunmetal fittings
  3. Radar_Composite_Panels   — High-tech military AESA phased-array radar face micro-grid tile
                                matrix (hundreds of crisp T/R element modules) + riveted aluminum frame
  4. Concrete_Bunker_Weathered — Heavy poured reinforced bunker concrete with wooden formwork
                                 tie-holes, rainwater streaks, blast soot & exposed aggregate corners

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\generate_c4_unit_skins2k.py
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

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle4_Skins2K")
DEFAULT_SIZE = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 4 Cycle-4 2048x2048 military PBR skins.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for 2K skin PNGs.")
    parser.add_argument("--size", type=int, default=DEFAULT_SIZE, help="Square texture resolution (default 2048).")
    return parser.parse_args(argv)


def verify_png_header(path: Path, expected_size: int) -> Tuple[int, int, int, int]:
    """Validate PNG signature and IHDR (width, height, bit_depth, color_type)."""
    data = path.read_bytes()
    if not data.startswith(b"\x89PNG\r\n\x1a\n") or data[12:16] != b"IHDR":
        raise RuntimeError(f"Invalid PNG header in {path}")
    w, h, bit_depth, color_type = struct.unpack(">IIBB", data[16:26])
    if w != expected_size or h != expected_size or bit_depth != 8 or color_type != 2:
        raise RuntimeError(f"Unexpected PNG IHDR in {path}: {(w, h, bit_depth, color_type)}")
    return w, h, bit_depth, color_type


def _broadcast_rgb(rgb: Tuple[float, float, float], h: int, w: int) -> np.ndarray:
    return np.broadcast_to(np.array(rgb, dtype=np.float32), (h, w, 3)).copy()


# ==============================================================================
# 4 Cycle-4 Ultra-Crisp 2K Military PBR Skin Generators
# ==============================================================================

def gen_sam_stealth_armor(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Modern olive-slate CARC air-defense chassis & missile canister tubes with warning chevrons, rivets & dust."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.010, bolt_freq=10, weld_strength=0.68)

    # Olive-slate CARC base + faceted two-tone radar-absorbent panel blocks
    c_base = np.array([0.36, 0.40, 0.34], dtype=np.float32)
    c_dark = np.array([0.29, 0.33, 0.29], dtype=np.float32)
    col = _broadcast_rgb(tuple(c_base), h_sz, w_sz)

    camo = c2_skins.fbm(u1, v1, 4, 3, seed=4101)
    facet = np.clip((camo - 0.50) * 8.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - facet * 0.65) + c_dark * (facet * 0.65)

    # Missile canister rib & clamp-ring zone (v in [0.54, 0.84])
    canister_zone = ((v1 >= 0.54) & (v1 <= 0.84)).astype(np.float32)
    rib_phase = np.abs(((v1 - 0.54) * 28.0) % 1.0 - 0.5) * 2.0
    canister_ribs = np.clip((0.36 - rib_phase) * 4.5, 0.0, 1.0) * canister_zone
    clamp_band = (
        np.exp(-(((u1 - 0.22) / 0.012) ** 2))
        + np.exp(-(((u1 - 0.78) / 0.012) ** 2))
    ) * canister_zone
    clamp_band = np.clip(clamp_band, 0.0, 1.0)
    col = col * (1.0 - 0.22 * clamp_band[..., None]) + np.array([0.22, 0.24, 0.22], dtype=np.float32) * (0.22 * clamp_band[..., None])

    # Subtle stencil warning chevron band (v in [0.14, 0.175], u in [0.15, 0.85])
    band = (v1 >= 0.14) & (v1 <= 0.175) & (u1 >= 0.15) & (u1 <= 0.85)
    chev = (((u1 * 26.0 + v1 * 26.0) % 1.0) > 0.50) & band
    col[band] = [0.22, 0.24, 0.21]
    col[chev] = [0.62, 0.50, 0.18]
    # Faded weathered stencil look
    stencil_wear = c2_skins.fbm(u1, v1, 24, 3, seed=4104)
    wear_m = np.where(band, np.clip((stencil_wear - 0.52) * 2.2, 0.0, 0.55), 0.0)[..., None]
    col = col * (1.0 - wear_m) + c_base * wear_m

    extra_h = 0.35 * canister_ribs + 0.55 * clamp_band
    extra_ao = 0.24 * canister_ribs + 0.22 * clamp_band

    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=4110, base_rough=0.67,
        steel_rgb=(0.50, 0.52, 0.54),
        mud_rgb=(0.38, 0.35, 0.27), mud_strength=0.46,
        chip_strength=0.58, streak_strength=0.45, soot_strength=0.22,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.6,
    )


def gen_naval_stealth_corvette(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Low-observable matte haze-grey marine steel hull plating, welds, salt spray, anti-skid deck & gunmetal."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 10, stagger=True, seam_w=0.008, bolt_freq=8, flush_fasteners=True, weld_strength=0.75)

    rha = c2_skins.fbm(u1, v1, 22, 4, seed=4201)
    fine = c2_skins.fbm(u1, v1, 64, 3, seed=4202)
    salt_n = c2_skins.fbm(u1, v1, 14, 4, seed=4203, base_py=4)
    grit_n = c2_skins.pixel_noise(u1, v1, 512, 512, seed=4204)

    # Modern low-observable Haze Grey marine coating (FS 26270 / 36270 calibrated)
    col = _broadcast_rgb((0.43, 0.46, 0.49), h_sz, w_sz)
    # Subtle welded plate oil-canning & per-plate tonal shift
    oil_can = np.sin((u1 * 8.0) * np.pi) * np.sin((v1 * 10.0) * np.pi)
    col *= (0.94 + 0.08 * p["pvar"][..., None] + 0.06 * rha[..., None] + 0.03 * oil_can[..., None])

    # Two rectangular anti-skid helicopter/deck grip patches (rough, coarse non-slip grit)
    antiskid_1 = (u1 >= 0.08) & (u1 <= 0.44) & (v1 >= 0.10) & (v1 <= 0.34)
    antiskid_2 = (u1 >= 0.56) & (u1 <= 0.92) & (v1 >= 0.10) & (v1 <= 0.34)
    antiskid = (antiskid_1 | antiskid_2).astype(np.float32)
    # Crisp border frame around anti-skid mats
    skid_col = np.array([0.23, 0.25, 0.27], dtype=np.float32) * (0.86 + 0.24 * grit_n[..., None])
    col = col * (1.0 - antiskid[..., None]) + skid_col * antiskid[..., None]

    # Gunmetal naval hatch & fitting plates (u in [0.14..0.28], [0.72..0.86], v in [0.46..0.58])
    fit_1 = (u1 >= 0.14) & (u1 <= 0.28) & (v1 >= 0.45) & (v1 <= 0.57)
    fit_2 = (u1 >= 0.72) & (u1 <= 0.86) & (v1 >= 0.45) & (v1 <= 0.57)
    fittings = (fit_1 | fit_2).astype(np.float32)
    fit_edge = np.clip(
        np.exp(-(((u1 - 0.14) / 0.004) ** 2)) + np.exp(-(((u1 - 0.28) / 0.004) ** 2))
        + np.exp(-(((u1 - 0.72) / 0.004) ** 2)) + np.exp(-(((u1 - 0.86) / 0.004) ** 2)),
        0.0, 1.0
    ) * ((v1 >= 0.445) & (v1 <= 0.575))
    col = col * (1.0 - fittings[..., None]) + np.array([0.29, 0.31, 0.34], dtype=np.float32) * fittings[..., None]

    # Waterline salt-spray streaks & marine mineral haze (v > 0.68)
    wl_bias = np.clip((v1 - 0.62) * 2.8, 0.08, 1.0)
    salt_m = np.clip((salt_n - 0.46) * 2.0 * wl_bias, 0.0, 0.55)
    salt_col = np.array([0.64, 0.67, 0.69], dtype=np.float32)
    col = col * (1.0 - salt_m[..., None]) + salt_col * salt_m[..., None]

    # Welded plate seams, flush bolts & light rust drips near scuppers
    rust_n = c2_skins.fbm(u1, v1, 18, 3, seed=4205, base_py=4)
    rust_m = np.clip((rust_n - 0.62) * 2.8 * (1.0 - antiskid), 0.0, 0.35)
    col = col * (1.0 - rust_m[..., None]) + np.array([0.42, 0.24, 0.14], dtype=np.float32) * rust_m[..., None]

    col *= (1.0 - 0.45 * p["seam"][..., None])
    col = col * (1.0 - 0.10 * p["welds"][..., None]) + p["welds"][..., None] * np.array([0.34, 0.37, 0.40], dtype=np.float32)

    h_map = (
        0.24 * rha
        + 0.12 * fine
        + 0.14 * oil_can
        - 0.80 * p["seam"]
        + 0.45 * p["welds"]
        + 0.32 * p["bolts"]
        + 0.45 * grit_n * antiskid
        + 0.52 * fittings
        - 0.50 * fit_edge
    )
    ao = np.clip(0.95 - 0.45 * p["seam"] - 0.14 * antiskid - 0.12 * salt_m - 0.30 * fit_edge, 0.26, 1.0)
    hull_rough = np.clip(0.60 + 0.12 * (rha - 0.5) + 0.14 * salt_m + 0.10 * rust_m, 0.52, 0.86)
    skid_rough = np.clip(0.86 + 0.08 * grit_n, 0.80, 0.96)
    fit_rough = np.clip(0.32 + 0.08 * fine, 0.26, 0.44)
    rough = hull_rough * (1.0 - antiskid) + skid_rough * antiskid
    rough = rough * (1.0 - fittings) + fit_rough * fittings

    metal = np.clip(0.14 + 0.45 * p["welds"] + 0.68 * fittings - 0.12 * antiskid - 0.10 * salt_m, 0.04, 0.88)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.4), c2_skins.pack_arm(ao, rough, metal)


def gen_radar_composite_panels(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Military AESA phased-array radar face micro-grid T/R tile matrix + riveted aluminum housing frame."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    micro = c2_skins.fbm(u1, v1, 48, 3, seed=4301)
    fine = c2_skins.pixel_noise(u1, v1, 512, 512, seed=4302)
    dust_n = c2_skins.fbm(u1, v1, 10, 4, seed=4303)

    # Outer riveted aluminum housing frame (border width 0.095 around AESA face)
    bw = 0.095
    du_edge = np.minimum(u1, 1.0 - u1)
    dv_edge = np.minimum(v1, 1.0 - v1)
    d_border = np.minimum(du_edge, dv_edge)
    in_frame = (d_border < bw).astype(np.float32)
    bevel_lip = np.exp(-(((d_border - bw) / 0.006) ** 2))

    # Crisp perimeter rivets along aluminum frame (32 per side)
    riv_u = ((u1 * 32.0) % 1.0) - 0.5
    riv_v = ((v1 * 32.0) % 1.0) - 0.5
    d_riv_h = np.sqrt((riv_u / 32.0) ** 2 + (dv_edge - bw * 0.50) ** 2)
    d_riv_v = np.sqrt((du_edge - bw * 0.50) ** 2 + (riv_v / 32.0) ** 2)
    frame_rivets = np.clip(1.0 - np.minimum(d_riv_h, d_riv_v) / 0.0085, 0.0, 1.0) * in_frame

    # AESA Phased-Array 24x24 T/R Element Micro-Grid (576 crisp modules inside [bw, 1-bw])
    span = 1.0 - 2.0 * bw
    au = np.clip((u1 - bw) / span, 0.0, 0.999999)
    av = np.clip((v1 - bw) / span, 0.0, 0.999999)
    grid_n = 24
    fu = (au * grid_n) % 1.0
    fv = (av * grid_n) % 1.0
    d_tile_edge = np.minimum(np.minimum(fu, 1.0 - fu), np.minimum(fv, 1.0 - fv))
    tile_groove = np.clip(1.0 - d_tile_edge / 0.085, 0.0, 1.0) * (1.0 - in_frame)
    tile_bevel = np.clip((d_tile_edge - 0.06) / 0.08, 0.0, 1.0) * (1.0 - in_frame)

    # Sub-module phased dipole / ceramic patch resonator inside each T/R cell
    cu = np.abs(fu - 0.5)
    cv = np.abs(fv - 0.5)
    dipole = np.clip(1.0 - np.maximum(cu, cv) / 0.24, 0.0, 1.0) * (1.0 - in_frame)
    dipole_ring = np.exp(-(((np.maximum(cu, cv) - 0.25) / 0.03) ** 2)) * (1.0 - in_frame)

    # Per-module deterministic manufacturing tolerance tint
    ix = np.floor(au * grid_n).astype(np.int32)
    iy = np.floor(av * grid_n).astype(np.int32)
    rng = np.random.default_rng(4305)
    mod_var = rng.uniform(0.92, 1.08, size=(grid_n, grid_n)).astype(np.float32)
    tvar = mod_var[iy, ix]

    # Slate-tan composite housing for T/R matrix + brushed slate-olive aluminum frame
    comp_col = _broadcast_rgb((0.46, 0.43, 0.36), h_sz, w_sz) * tvar[..., None]
    comp_col *= (0.94 + 0.08 * micro[..., None] + 0.04 * fine[..., None])
    # Subtle darker dielectric patch center on each T/R cell
    comp_col = comp_col * (1.0 - 0.14 * dipole[..., None]) + np.array([0.34, 0.35, 0.33], dtype=np.float32) * (0.14 * dipole[..., None])
    comp_col *= (1.0 - 0.62 * tile_groove[..., None])

    frame_col = _broadcast_rgb((0.35, 0.37, 0.39), h_sz, w_sz) * (0.92 + 0.12 * micro[..., None])
    frame_col = frame_col * (1.0 - 0.15 * frame_rivets[..., None]) + frame_rivets[..., None] * np.array([0.55, 0.57, 0.59], dtype=np.float32)

    col = comp_col * (1.0 - in_frame[..., None]) + frame_col * in_frame[..., None]
    col *= (1.0 - 0.42 * bevel_lip[..., None])

    # Light environmental dust settled in grooves & bottom edge
    dust_m = np.clip((dust_n - 0.54) * 1.8 * (0.35 + 0.65 * tile_groove), 0.0, 0.42)
    col = col * (1.0 - dust_m[..., None]) + np.array([0.50, 0.46, 0.38], dtype=np.float32) * dust_m[..., None]

    h_map = (
        0.10 * micro
        + (0.38 * tile_bevel + 0.20 * dipole - 0.78 * tile_groove - 0.22 * dipole_ring) * (1.0 - in_frame)
        + (0.55 + 0.58 * frame_rivets) * in_frame
        - 0.62 * bevel_lip
    )
    ao = np.clip(0.95 - 0.52 * tile_groove - 0.45 * bevel_lip - 0.18 * dipole_ring - 0.12 * dust_m, 0.24, 1.0)
    comp_rough = np.clip(0.56 + 0.14 * micro + 0.20 * tile_groove + 0.16 * dust_m, 0.46, 0.88)
    frame_rough = np.clip(0.36 + 0.12 * micro + 0.14 * dust_m, 0.28, 0.68)
    rough = comp_rough * (1.0 - in_frame) + frame_rough * in_frame
    metal = np.clip(0.06 * (1.0 - in_frame) + 0.18 * dipole + (0.76 + 0.14 * frame_rivets) * in_frame, 0.04, 0.90)

    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.8), c2_skins.pack_arm(ao, rough, metal)


def gen_concrete_bunker_weathered(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Heavy poured reinforced bunker concrete with formwork tie-holes, rainwater streaks, blast soot & aggregate."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    macro = c2_skins.fbm(u1, v1, 6, 4, seed=4401)
    med = c2_skins.fbm(u1, v1, 20, 4, seed=4402)
    fine_sand = c2_skins.pixel_noise(u1, v1, 512, 512, seed=4403)
    plank_grain = c2_skins._periodic_noise_1d(u1, v1, 16, 128, seed=4404)
    rain_n = c2_skins.fbm(u1, v1, 18, 4, seed=4405, base_py=3)
    soot_n = c2_skins.fbm(u1, v1, 8, 4, seed=4406)

    # Horizontal wooden formwork board seams (12 planks vertically)
    n_planks = 12
    pfy = (v1 * n_planks) % 1.0
    plank_seam = np.clip(1.0 - np.minimum(pfy, 1.0 - pfy) / 0.045, 0.0, 1.0)
    iy_p = np.floor(v1 * n_planks).astype(np.int32) % n_planks
    pvar = ((iy_p * 37 + 11) % 17) / 16.0

    # Grid of recessed circular formwork tie-rod holes (4x4 grid)
    tx = (u1 * 4.0) % 1.0 - 0.5
    ty = (v1 * 4.0) % 1.0 - 0.5
    d_tie = np.sqrt((tx / 4.0) ** 2 + (ty / 4.0) ** 2)
    tie_hole = np.clip(1.0 - d_tie / 0.014, 0.0, 1.0)
    tie_ring = np.exp(-(((d_tie - 0.015) / 0.004) ** 2))
    # Rust-water drip streak below each tie-hole
    tie_drip = np.exp(-((tx / 0.032) ** 2)) * np.clip((ty - 0.02) * 3.2, 0.0, 1.0) * np.clip(1.2 - ty * 1.4, 0.0, 1.0)

    # Chipped / spalled exposed aggregate corners & blast spall pockets
    agg_zone = np.clip((med - 0.68) * 6.5, 0.0, 1.0)
    pebbles = c2_skins._periodic_noise_1d(u1, v1, 160, 160, seed=4407)
    pebble_bumps = np.clip((pebbles - 0.45) * 3.2, 0.0, 1.0) * agg_zone

    # Base poured reinforced concrete (calibrated sunlit grey-warm concrete)
    col = _broadcast_rgb((0.46, 0.45, 0.42), h_sz, w_sz)
    col *= (0.88 + 0.08 * pvar[..., None] + 0.10 * macro[..., None] + 0.06 * plank_grain[..., None] + 0.05 * fine_sand[..., None])

    # Exposed crushed aggregate (lighter quartz/gravel flecks inside spalled pockets)
    agg_col = np.array([0.52, 0.49, 0.44], dtype=np.float32) * (0.78 + 0.36 * pebbles[..., None])
    col = col * (1.0 - agg_zone[..., None] * 0.72) + agg_col * (agg_zone[..., None] * 0.72)

    # Vertical rainwater streaks & dark damp mineral runoff near bottom
    rain_m = np.clip((rain_n - 0.48) * 2.0, 0.0, 0.48)
    col *= (1.0 - rain_m[..., None] * 0.32)
    damp_base = np.clip((v1 - 0.74) * 3.2, 0.0, 0.65) * (0.55 + 0.45 * rain_n)
    col = col * (1.0 - damp_base[..., None] * 0.45) + np.array([0.24, 0.26, 0.21], dtype=np.float32) * (damp_base[..., None] * 0.45)

    # Blast / shell-impact soot patches (upper/mid bunker face)
    soot_zone = np.clip(1.0 - v1 * 1.15, 0.15, 1.0)
    soot_m = np.clip((soot_n - 0.54) * 2.4 * soot_zone, 0.0, 0.58)
    col = col * (1.0 - soot_m[..., None]) + np.array([0.16, 0.16, 0.15], dtype=np.float32) * soot_m[..., None]

    # Formwork seams, tie-holes & rust-water drips
    col *= (1.0 - 0.38 * plank_seam[..., None])
    col *= (1.0 - 0.68 * tie_hole[..., None])
    drip_m = np.clip(tie_drip * (0.45 + 0.55 * rain_n), 0.0, 0.55)
    col = col * (1.0 - drip_m[..., None]) + np.array([0.33, 0.23, 0.16], dtype=np.float32) * drip_m[..., None]

    h_map = (
        0.24 * macro
        + 0.18 * med
        + 0.12 * plank_grain
        + 0.08 * fine_sand
        - 0.45 * plank_seam
        - 0.92 * tie_hole
        + 0.24 * tie_ring
        - 0.38 * agg_zone
        + 0.52 * pebble_bumps
    )
    ao = np.clip(0.94 - 0.35 * plank_seam - 0.65 * tie_hole - 0.28 * agg_zone - 0.14 * rain_m, 0.20, 1.0)
    rough = np.clip(0.84 + 0.08 * (med - 0.5) + 0.08 * agg_zone - 0.16 * damp_base, 0.64, 0.96)
    metal = np.full((h_sz, w_sz), 0.03, dtype=np.float32)

    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=4.0), c2_skins.pack_arm(ao, rough, metal)


SKIN_GENERATORS = {
    "SAM_Stealth_Armor":         gen_sam_stealth_armor,
    "Naval_Stealth_Corvette":    gen_naval_stealth_corvette,
    "Radar_Composite_Panels":    gen_radar_composite_panels,
    "Concrete_Bunker_Weathered": gen_concrete_bunker_weathered,
}


def build_all(out_dir: Path, size: int = DEFAULT_SIZE) -> Dict[str, object]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, object]] = []
    for name, fn in SKIN_GENERATORS.items():
        ts = time.perf_counter()
        d_u8, n_u8, arm_u8 = fn(u1, v1)
        lum = c2_skins.mean_luminance(d_u8)
        if not (0.30 <= lum <= 0.48):
            raise RuntimeError(f"{name}: mean_luminance={lum:.4f} outside [0.30, 0.48]")

        mean_rough = float(np.mean(arm_u8[..., 1].astype(np.float32) / 255.0))
        mean_metal = float(np.mean(arm_u8[..., 2].astype(np.float32) / 255.0))

        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"

        b_d = c2_skins.write_rgb_png(d_path, d_u8)
        b_n = c2_skins.write_rgb_png(n_path, n_u8)
        b_arm = c2_skins.write_rgb_png(arm_path, arm_u8)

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
            f"  [OK] {name:25s} ({size}x{size} | lum={lum:.3f} rough={mean_rough:.2f} metal={mean_metal:.2f} | "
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
    report_path = out_dir / "cycle4_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle4_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
