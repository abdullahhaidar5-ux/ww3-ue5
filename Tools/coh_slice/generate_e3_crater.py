"""Task E3: Replace T_Decal_Crater_{A,N,R}.png with strongly asymmetric, jagged scorch/ash
blast crater (ZERO uniform black-circle-inside-pale-ring bullseye donut!).
"""
from __future__ import annotations

import math
import os
import sys
import numpy as np

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import generate_decals as gd


def make_asymmetric_crater(name: str = "T_Decal_Crater", size: int = 1024, seed: int = 197, heavy: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)

    # Offset lobe center + anisotropic shear so shape is NEVER a concentric bullseye!
    xs = (X + 0.07) * 1.12 + Y * 0.14
    ys = (Y - 0.05) * 0.90 - X * 0.12
    # Heavy 2D multi-frequency warp across coordinates before radial distance!
    wx = gd.fbm(X * 2.8 + 1.7, Y * 2.8 - 2.3, 4, seed=seed) * 0.30 + gd.fbm(X * 7.2 - 1.1, Y * 7.2 + 3.4, 3, seed=seed + 11) * 0.14
    wy = gd.fbm(X * 2.8 - 3.1, Y * 2.8 + 1.2, 4, seed=seed + 23) * 0.30 + gd.fbm(X * 7.2 + 2.9, Y * 7.2 - 0.8, 3, seed=seed + 37) * 0.14
    r_w = np.hypot(xs + wx, ys + wy)
    r_raw = np.hypot(X, Y)

    # Secondary splatter noise spanning rim & exterior unevenly
    splat = 0.5 + 0.5 * gd.fbm(X * 5.2 + wx * 1.5, Y * 5.2 + wy * 1.5, 4, seed=seed + 53)
    grit = gd.fbm(X * 22.0, Y * 22.0, 5, seed=seed + 67)
    clods = np.clip(gd.fbm(X * 38.0, Y * 38.0, 4, seed=seed + 83) * 1.55 + 0.08, 0.0, 1.0)
    ash_streak = 0.5 + 0.5 * gd.fbm(X * 3.8 - 0.5, Y * 9.5 + 1.2, 4, seed=seed + 101)

    # Asymmetric scorched core + irregular dark blast splats across the rim lip
    core = (1.0 - gd.smoothstep(0.0, 0.44, r_w)) * (0.72 + 0.40 * splat)
    # Break concentricity with heavy directional soot splats across r = 0.2..0.85
    scorch_lobe = (1.0 - gd.smoothstep(0.10, 0.88, r_w)) * (0.45 + 0.65 * splat * ash_streak)
    earth_ejecta = (1.0 - gd.smoothstep(0.18, 0.92, r_w)) * (0.55 + 0.45 * grit)

    col_char = np.array([0.085, 0.070, 0.055]) if heavy else np.array([0.13, 0.11, 0.085])
    col_soot = np.array([0.19, 0.155, 0.12])
    col_earth = np.array([0.33, 0.275, 0.21])
    col_clod = np.array([0.24, 0.20, 0.15])

    rgb = col_earth[None, None, :] * (0.85 + 0.30 * grit[..., None])
    s_t = np.clip(scorch_lobe * 0.92, 0.0, 1.0)
    rgb = rgb * (1.0 - s_t[..., None]) + col_soot[None, None, :] * s_t[..., None]
    c_t = np.clip(core * 0.95 + (splat - 0.55) * 0.65 * (1.0 - gd.smoothstep(0.2, 0.72, r_w)), 0.0, 1.0)
    rgb = rgb * (1.0 - c_t[..., None]) + col_char[None, None, :] * c_t[..., None]
    cm = clods * gd.smoothstep(0.10, 0.45, r_w) * (1.0 - gd.smoothstep(0.55, 0.90, r_raw))
    rgb = rgb * (1.0 - (cm * 0.50)[..., None]) + col_clod[None, None, :] * (cm * 0.50)[..., None]

    # Wide ragged alpha reaching across the rim edge, vanishing softly before square texture border
    a_raw = np.maximum(core * 1.05, np.maximum(scorch_lobe * 0.92, earth_ejecta * 0.40))
    a_raw += cm * 0.32
    alpha = np.clip(a_raw, 0.0, 0.95) * (1.0 - gd.smoothstep(0.62, 0.95, r_raw + (wx + wy) * 0.18))

    height = -0.88 * core + 0.22 * cm + 0.10 * grit * scorch_lobe
    rough = np.clip(0.92 + 0.06 * grit, 0.80, 0.99)
    gd.save_set(name, rgb, alpha, height, rough, n_strength=28.0, wrap=False)
    print(f"Wrote asymmetric {name}: max_alpha={alpha.max():.3f}, cov>0.2={(alpha>0.2).mean()*100:.1f}%")


if __name__ == "__main__":
    make_asymmetric_crater("T_Decal_Crater", 1024, seed=197, heavy=True)
    make_asymmetric_crater("T_Decal_Scorch", 1024, seed=241, heavy=False)
