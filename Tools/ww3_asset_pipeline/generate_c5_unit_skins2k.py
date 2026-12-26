#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 5 2048x2048 Air, Naval & IFV PBR Skin Generator
=====================================================================
Generates 4 ultra-crisp 2048x2048 weathered military PBR texture sets (12 lossless 2K PNGs) into
C:\\WW3_Build\\_Staging\\Converted\\Cycle5_Skins2K\\:
  - <name>_D.png   (Albedo / Diffuse RGB8, calibrated sunlit military luminance 0.30..0.48)
  - <name>_N.png   (Tangent-Space Normal RGB8 centered at (128,128,255), seamless wrap)
  - <name>_ARM.png (Linear Packed RGB8: R=AO, G=Roughness, B=Metallic)

4 Sets:
  1. StealthJet_RAM_Grey   — 5th-gen low-observable gunship-grey RAM coating (FS 36170)
                             with crisp light-grey sawtooth panel tape lines, flush fasteners,
                             access hatches & dark titanium exhaust thermal staining
  2. Gunship_CARC_Matte    — Authentic matte CARC olive-drab attack helicopter skin with
                             dense flush rivets, inspection stencils, turbine soot streaks
                             & subtle chipped zinc-chromate primer edges
  3. Destroyer_Aegis_Steel — Modern haze-grey Aegis naval steel hull plating with welded
                             vertical seam ribs, subtle waterline salt/rust streaking,
                             non-skid dark flight-deck texture & crisp panel depth
  4. IFV_ERA_Woodland      — Modern 3-tone NATO/Coalition woodland armored IFV skin with
                             modular ERA side-skirt brick seams, muddy lower-hull splatter,
                             bolt rivets & brushed steel edge wear

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\generate_c5_unit_skins2k.py
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
import time
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle5_Skins2K")
DEFAULT_SIZE = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 4 Cycle-5 2048x2048 Air/Naval/IFV PBR skins.")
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


def _rect_hatch(
    u1: np.ndarray,
    v1: np.ndarray,
    u0: float,
    u1_b: float,
    v0: float,
    v1_b: float,
    seam_w: float = 0.0045,
) -> Tuple[np.ndarray, np.ndarray]:
    """Return (inside_mask, recessed_border_groove) for an access hatch."""
    inside = (u1 >= u0) & (u1 <= u1_b) & (v1 >= v0) & (v1 <= v1_b)
    du = np.minimum(np.abs(u1 - u0), np.abs(u1 - u1_b))
    dv = np.minimum(np.abs(v1 - v0), np.abs(v1 - v1_b))
    in_u = (u1 >= u0 - seam_w) & (u1 <= u1_b + seam_w)
    in_v = (v1 >= v0 - seam_w) & (v1 <= v1_b + seam_w)
    edge_h = np.exp(-((dv / seam_w) ** 2)) * in_u
    edge_v = np.exp(-((du / seam_w) ** 2)) * in_v
    groove = np.clip(np.maximum(edge_h, edge_v), 0.0, 1.0)
    return inside.astype(np.float32), groove.astype(np.float32)


# ==============================================================================
# 4 Cycle-5 Ultra-Crisp 2K Air / Naval / IFV PBR Skin Generators
# ==============================================================================

def gen_stealth_jet_ram_grey(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. 5th-gen low-observable FS 36170 gunship-grey RAM coating with sawtooth tape, hatches & Ti exhaust."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(
        u1, v1, 8, 8, stagger=True, seam_w=0.0065, bolt_freq=10, flush_fasteners=True, weld_strength=0.0
    )

    micro = c2_skins.fbm(u1, v1, 28, 4, seed=5101)
    fine = c2_skins.fbm(u1, v1, 72, 3, seed=5102)
    ram_sheen = c2_skins.fbm(u1, v1, 6, 3, seed=5103)
    streak_n = c2_skins.fbm(u1, v1, 18, 3, seed=5104, base_py=3)

    # FS 36170 gunship-grey RAM base + subtle two-tone stealth radar-absorbent tile tint
    col = _broadcast_rgb((0.355, 0.365, 0.385), h_sz, w_sz)
    col *= (0.93 + 0.09 * p["pvar"][..., None] + 0.06 * ram_sheen[..., None] + 0.04 * micro[..., None])

    # Crisp light-grey (FS 36375) sawtooth RAM edge-tape bands (two horizontal stealth bays)
    saw_wave_1 = np.abs(((u1 * 10.0) % 1.0) - 0.5) * 0.055
    saw_band_1 = np.clip(1.0 - np.abs(v1 - (0.28 + saw_wave_1)) / 0.016, 0.0, 1.0)
    saw_wave_2 = np.abs(((u1 * 10.0 + 0.5) % 1.0) - 0.5) * 0.055
    saw_band_2 = np.clip(1.0 - np.abs(v1 - (0.62 + saw_wave_2)) / 0.016, 0.0, 1.0)
    # Vertical sawtooth seam along u=0.50
    saw_v = np.abs(((v1 * 12.0) % 1.0) - 0.5) * 0.045
    saw_band_3 = np.clip(1.0 - np.abs(u1 - (0.50 + saw_v)) / 0.013, 0.0, 1.0)
    saw_tape = np.clip(np.maximum(saw_band_1, np.maximum(saw_band_2, saw_band_3)), 0.0, 1.0)

    tape_col = np.array([0.55, 0.57, 0.60], dtype=np.float32) * (0.95 + 0.06 * fine[..., None])
    col = col * (1.0 - 0.88 * saw_tape[..., None]) + tape_col * (0.88 * saw_tape[..., None])

    # Flush avionics / weapons bay access hatches with crisp perimeter groove + latch dots
    h1_in, h1_gr = _rect_hatch(u1, v1, 0.14, 0.36, 0.36, 0.52)
    h2_in, h2_gr = _rect_hatch(u1, v1, 0.64, 0.86, 0.36, 0.52)
    h3_in, h3_gr = _rect_hatch(u1, v1, 0.39, 0.61, 0.08, 0.21)
    hatch_in = np.clip(h1_in + h2_in + h3_in, 0.0, 1.0)
    hatch_gr = np.clip(h1_gr + h2_gr + h3_gr, 0.0, 1.0)
    col = col * (1.0 - 0.10 * hatch_in[..., None]) + hatch_in[..., None] * np.array([0.41, 0.43, 0.46], dtype=np.float32) * 0.10
    col *= (1.0 - 0.52 * hatch_gr[..., None])

    # Dark titanium exhaust thermal staining & heat-anodized band (v > 0.78)
    exh_m = np.clip((v1 - 0.77) * 4.8, 0.0, 1.0)
    heat_var = c2_skins.fbm(u1, v1, 16, 3, seed=5106, base_py=4)
    ti_base = np.array([0.23, 0.22, 0.25], dtype=np.float32)
    ti_tint = np.array([0.29, 0.25, 0.31], dtype=np.float32)
    ti_col = ti_base * (1.0 - heat_var[..., None] * 0.6) + ti_tint * (heat_var[..., None] * 0.6)
    col = col * (1.0 - exh_m[..., None] * 0.84) + ti_col * (exh_m[..., None] * 0.84)

    # Subtle airflow oil/soot streaks & recessed RAM panel seams
    streak_m = np.clip((streak_n - 0.54) * 1.6, 0.0, 0.28)
    col *= (1.0 - streak_m[..., None] * 0.32)
    col *= (1.0 - 0.46 * p["seam"][..., None])
    bolt_neg = np.clip(-p["bolts"], 0.0, 1.0)
    bolt_pos = np.clip(p["bolts"], 0.0, 1.0)
    col = col * (1.0 - 0.36 * bolt_neg[..., None]) + bolt_pos[..., None] * np.array([0.46, 0.48, 0.50], dtype=np.float32) * 0.25

    h_map = (
        0.16 * micro
        + 0.09 * fine
        - 0.78 * p["seam"]
        + 0.48 * p["bolts"]
        + 0.22 * saw_tape
        + 0.24 * hatch_in
        - 0.85 * hatch_gr
    )
    ao = np.clip(0.95 - 0.42 * p["seam"] - 0.46 * hatch_gr - 0.14 * bolt_neg - 0.12 * streak_m, 0.25, 1.0)
    rough = np.clip(
        0.54 + 0.12 * (micro - 0.5) + 0.10 * ram_sheen - 0.10 * saw_tape - 0.18 * exh_m,
        0.30, 0.76,
    )
    metal = np.clip(0.12 + 0.72 * exh_m + 0.20 * bolt_pos - 0.06 * saw_tape, 0.05, 0.88)

    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.1), c2_skins.pack_arm(ao, rough, metal)


def gen_gunship_carc_matte(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Matte CARC olive-drab attack helicopter skin with dense flush rivets, stencils, soot & zinc-chromate primer."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(
        u1, v1, 8, 8, stagger=True, seam_w=0.008, bolt_freq=12, flush_fasteners=True, weld_strength=0.0
    )

    micro = c2_skins.fbm(u1, v1, 24, 4, seed=5201)
    fine = c2_skins.fbm(u1, v1, 64, 3, seed=5202)
    soot_n = c2_skins.fbm(u1, v1, 10, 4, seed=5203, base_py=4)
    chip_n = c2_skins.fbm(u1, v1, 26, 3, seed=5204)
    scratches = c2_skins.scratch_field(u1, v1, seed=5205)

    # Additional fuselage stringer rivet rows (every 1/16 in v)
    str_rx = ((u1 * 48.0) % 1.0) - 0.5
    str_ry = ((v1 * 16.0) % 1.0) - 0.5
    d_str_riv = np.sqrt((str_rx / 48.0) ** 2 + (str_ry / 16.0) ** 2)
    stringer_rivets = np.clip(1.0 - d_str_riv / 0.0042, 0.0, 1.0)

    # Authentic matte CARC olive-drab base (calibrated sunlit luminance)
    col = _broadcast_rgb((0.36, 0.39, 0.28), h_sz, w_sz)
    col *= (0.92 + 0.10 * p["pvar"][..., None] + 0.08 * micro[..., None] + 0.04 * fine[..., None])

    # Inspection hatches & stencil warning boxes ("NO STEP" / caution chevrons)
    band = (v1 >= 0.11) & (v1 <= 0.145) & (u1 >= 0.12) & (u1 <= 0.88)
    chev = (((u1 * 28.0 + v1 * 28.0) % 1.0) > 0.50) & band
    col[band] = [0.22, 0.23, 0.19]
    col[chev] = [0.64, 0.51, 0.17]

    # Subtle faded tactical stencil frame around mid-fuselage inspection bay
    st_box = ((u1 >= 0.20) & (u1 <= 0.34) & (v1 >= 0.44) & (v1 <= 0.475)) | (
        (u1 >= 0.66) & (u1 <= 0.80) & (v1 >= 0.44) & (v1 <= 0.475)
    )
    st_bars = (((u1 * 60.0) % 1.0) > 0.32) & st_box
    col[st_bars] = [0.49, 0.49, 0.43]

    # Turbine exhaust soot plume streaks (upper-mid engine nacelles v in [0.20, 0.48])
    turb_zone = np.exp(-(((v1 - 0.30) / 0.13) ** 2)) * (
        np.exp(-(((u1 - 0.28) / 0.14) ** 2)) + np.exp(-(((u1 - 0.72) / 0.14) ** 2))
    )
    soot_m = np.clip((soot_n - 0.38) * 1.9 * np.clip(turb_zone, 0.12, 1.0), 0.0, 0.62)
    col = col * (1.0 - soot_m[..., None]) + np.array([0.14, 0.14, 0.13], dtype=np.float32) * soot_m[..., None]

    # Chipped zinc-chromate yellow-green primer halo + exposed aircraft aluminum core
    raw_chips = np.clip(
        np.maximum(p["edge_band"] * (chip_n - 0.36) * 2.8, scratches * 0.80) * 0.72,
        0.0, 1.0,
    )
    primer_ring = np.clip((raw_chips - 0.16) * 2.5, 0.0, 1.0) * (1.0 - np.clip((raw_chips - 0.46) * 3.0, 0.0, 1.0))
    bare_alu = np.clip((raw_chips - 0.44) * 2.8, 0.0, 1.0)
    col = col * (1.0 - primer_ring[..., None]) + np.array([0.52, 0.54, 0.23], dtype=np.float32) * primer_ring[..., None]
    col = col * (1.0 - bare_alu[..., None]) + np.array([0.58, 0.60, 0.62], dtype=np.float32) * bare_alu[..., None]

    # Recessed seams & dense flush rivets
    col *= (1.0 - 0.46 * p["seam"][..., None])
    bolt_neg = np.clip(-p["bolts"], 0.0, 1.0)
    bolt_pos = np.clip(p["bolts"], 0.0, 1.0)
    col = col * (1.0 - 0.35 * bolt_neg[..., None]) + bolt_pos[..., None] * np.array([0.46, 0.49, 0.38], dtype=np.float32) * 0.24
    col = col * (1.0 - 0.14 * stringer_rivets[..., None]) + stringer_rivets[..., None] * np.array([0.48, 0.50, 0.42], dtype=np.float32) * 0.14

    h_map = (
        0.22 * micro
        + 0.14 * fine
        - 0.78 * p["seam"]
        + 0.52 * p["bolts"]
        + 0.38 * stringer_rivets
        - 0.18 * bare_alu
    )
    ao = np.clip(0.95 - 0.44 * p["seam"] - 0.14 * bolt_neg - 0.12 * soot_m, 0.24, 1.0)
    paint_rough = np.clip(0.72 + 0.12 * (micro - 0.5) + 0.14 * soot_m, 0.62, 0.88)
    alu_rough = np.clip(0.28 + 0.08 * fine, 0.24, 0.38)
    metal_mask = np.clip(np.maximum(bare_alu, np.maximum(bolt_pos * 0.65, stringer_rivets * 0.45)), 0.0, 1.0)
    rough = paint_rough * (1.0 - metal_mask) + alu_rough * metal_mask
    metal = 0.07 * (1.0 - metal_mask) + 0.84 * metal_mask

    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.3), c2_skins.pack_arm(ao, rough, metal)


def gen_destroyer_aegis_steel(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Modern haze-grey Aegis naval steel hull plating with welded vertical seam ribs, salt/rust & non-skid deck."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(
        u1, v1, 10, 8, stagger=True, seam_w=0.0075, bolt_freq=8, flush_fasteners=True, weld_strength=0.82
    )

    rha = c2_skins.fbm(u1, v1, 20, 4, seed=5301)
    fine = c2_skins.fbm(u1, v1, 64, 3, seed=5302)
    salt_n = c2_skins.fbm(u1, v1, 14, 4, seed=5303, base_py=4)
    rust_n = c2_skins.fbm(u1, v1, 18, 3, seed=5304, base_py=4)
    grit_n = c2_skins.pixel_noise(u1, v1, 512, 512, seed=5305)

    # Welded vertical hull frame ribs (16 vertical structural ribs across U)
    v_rib_phase = np.abs(((u1 * 16.0) % 1.0) - 0.5)
    v_ribs = np.clip(1.0 - v_rib_phase / 0.045, 0.0, 1.0)

    # Modern US/Allied Aegis Haze Grey steel (FS 26270)
    col = _broadcast_rgb((0.44, 0.47, 0.50), h_sz, w_sz)
    oil_can = np.sin((u1 * 10.0) * np.pi) * np.sin((v1 * 8.0) * np.pi)
    col *= (0.94 + 0.08 * p["pvar"][..., None] + 0.06 * rha[..., None] + 0.03 * oil_can[..., None])

    # Non-skid dark flight-deck zone (top band v in [0.04, 0.28]) with crisp deck-edge safety stripe
    deck_mask = ((v1 >= 0.04) & (v1 <= 0.28)).astype(np.float32)
    deck_col = np.array([0.23, 0.25, 0.27], dtype=np.float32) * (0.86 + 0.24 * grit_n[..., None])
    col = col * (1.0 - deck_mask[..., None]) + deck_col * deck_mask[..., None]

    # Flight-deck border line (muted tactical yellow-white non-skid edge)
    deck_line = (np.abs(v1 - 0.27) < 0.006) & (u1 >= 0.05) & (u1 <= 0.95)
    col[deck_line] = [0.66, 0.58, 0.28]

    # Waterline salt crust & scupper rust streaks (hull below deck, concentrated near v > 0.65)
    wl_bias = np.clip((v1 - 0.60) * 2.6, 0.06, 1.0) * (1.0 - deck_mask)
    salt_m = np.clip((salt_n - 0.46) * 2.1 * wl_bias, 0.0, 0.52)
    col = col * (1.0 - salt_m[..., None]) + np.array([0.64, 0.67, 0.70], dtype=np.float32) * salt_m[..., None]

    rust_m = np.clip((rust_n - 0.58) * 2.6 * (1.0 - deck_mask) * (0.35 + 0.65 * wl_bias), 0.0, 0.44)
    col = col * (1.0 - rust_m[..., None]) + np.array([0.42, 0.24, 0.14], dtype=np.float32) * rust_m[..., None]

    # Welded ribs & recessed hull plating seams
    col *= (1.0 - 0.42 * p["seam"][..., None])
    col = col * (1.0 - 0.12 * v_ribs[..., None] * (1.0 - deck_mask[..., None])) + (
        v_ribs[..., None] * (1.0 - deck_mask[..., None]) * np.array([0.36, 0.39, 0.42], dtype=np.float32) * 0.12
    )
    col = col * (1.0 - 0.10 * p["welds"][..., None]) + p["welds"][..., None] * np.array([0.35, 0.38, 0.41], dtype=np.float32)

    h_map = (
        0.22 * rha
        + 0.12 * fine
        + 0.14 * oil_can
        - 0.80 * p["seam"]
        + 0.50 * p["welds"]
        + 0.42 * v_ribs * (1.0 - deck_mask)
        + 0.30 * p["bolts"]
        + 0.48 * grit_n * deck_mask
    )
    ao = np.clip(0.95 - 0.44 * p["seam"] - 0.16 * deck_mask - 0.12 * salt_m - 0.14 * v_ribs * (1.0 - deck_mask), 0.25, 1.0)
    hull_rough = np.clip(0.58 + 0.12 * (rha - 0.5) + 0.15 * salt_m + 0.12 * rust_m, 0.50, 0.86)
    deck_rough = np.clip(0.86 + 0.08 * grit_n, 0.80, 0.96)
    rough = hull_rough * (1.0 - deck_mask) + deck_rough * deck_mask
    metal = np.clip(0.18 + 0.42 * p["welds"] + 0.24 * v_ribs - 0.14 * deck_mask - 0.10 * salt_m, 0.04, 0.84)

    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.6), c2_skins.pack_arm(ao, rough, metal)


def gen_ifv_era_woodland(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Modern 3-tone NATO/Coalition woodland IFV with modular ERA side-skirt bricks, mud splatter & steel wear."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=10, weld_strength=0.65)
    # Modular ERA side-skirt brick matrix across side armor belt v in [0.30, 0.68]
    era = c2_skins.era_brick_layer(u1, v1, 14, 6, band_v_min=0.30, band_v_max=0.68, seed=5401)

    c_olive = np.array([0.36, 0.42, 0.29], dtype=np.float32)
    c_earth = np.array([0.42, 0.33, 0.22], dtype=np.float32)
    c_char = np.array([0.23, 0.25, 0.22], dtype=np.float32)

    camo1 = c2_skins.fbm(u1, v1, 3, 3, seed=5402)
    camo2 = c2_skins.fbm(u1, v1, 4, 3, seed=5403)
    col = _broadcast_rgb(tuple(c_olive), h_sz, w_sz)
    m_e = np.clip((camo1 - 0.46) * 9.0, 0.0, 1.0)[..., None]
    m_c = np.clip((0.35 - camo2) * 9.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_e) + c_earth * m_e
    col = col * (1.0 - m_c) + c_char * m_c

    # Crisp modular ERA side-skirt brick seams, bevels & mounting bolts
    col *= era["var"][..., None]
    col *= (1.0 - 0.50 * era["gap"][..., None])
    col = col * (1.0 - 0.14 * era["bolts"][..., None]) + era["bolts"][..., None] * np.array([0.48, 0.50, 0.52], dtype=np.float32) * 0.14

    extra_h = 0.32 * era["bevel"] - 0.82 * era["gap"] + 0.58 * era["bolts"]
    extra_ao = 0.44 * era["gap"]

    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=5410, base_rough=0.68,
        steel_rgb=(0.54, 0.56, 0.58),
        mud_rgb=(0.33, 0.28, 0.20), mud_strength=0.68,
        chip_strength=0.72, streak_strength=0.45,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.8,
    )


SKIN_GENERATORS = {
    "StealthJet_RAM_Grey":   gen_stealth_jet_ram_grey,
    "Gunship_CARC_Matte":    gen_gunship_carc_matte,
    "Destroyer_Aegis_Steel": gen_destroyer_aegis_steel,
    "IFV_ERA_Woodland":      gen_ifv_era_woodland,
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
    report_path = out_dir / "cycle5_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle5_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
