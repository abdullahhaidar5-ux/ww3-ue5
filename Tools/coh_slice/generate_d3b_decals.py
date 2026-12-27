"""Task D3b decal regeneration:
  - T_Decal_TireRuts_{A,N,R}.png: TWO crisp narrow tracks at U=0.22 and U=0.78 (width 0.15),
    100% transparent clean sand median U=0.34..0.66, #3A2D1E dark pressed ochre-brown,
    sharp tank-grouser lug ribs, subtle brighter displaced sand berms, strong normal depth.
  - T_Decal_Crater_{A,N,R}.png & T_Decal_Scorch_{A,N,R}.png: deep charred charcoal-black
    pit core (#16120E, alpha=0.94), ragged radial soot streaks to r=0.78, earth clods,
    strong concave bowl normal slope (no bicycle-spoke center pinch).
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

OUT_DIR = os.path.join(SCRIPT_DIR, "generated", "decals")


def make_crisp_twin_tracks(size: int = 1024, seed: int = 81) -> None:
    u = np.linspace(0.0, 1.0, size, endpoint=False)
    v = np.linspace(0.0, 1.0, size, endpoint=False)
    U, V = np.meshgrid(u, v)

    # Very slight organic wander (periodic along V)
    wig = 0.006 * np.sin(2.0 * math.pi * V)
    dl = np.abs(U - (0.22 + wig))
    dr = np.abs(U - (0.78 + wig))
    d_near = np.minimum(dl, dr)

    # Crisp narrow track width = 0.15 (half-width = 0.075)
    # 100% transparent clean sand median strictly across U = 0.34..0.66!
    track = 1.0 - gd.smoothstep(0.056, 0.080, d_near)

    # Subtle displaced sand berms right outside each track edge (inside [0.09..0.145] & [0.295..0.335], etc.)
    berm = (
        np.exp(-((d_near - 0.094) / 0.016) ** 2)
    ) * (1.0 - gd.smoothstep(0.325, 0.340, U) * (U < 0.5)) * (1.0 - (1.0 - gd.smoothstep(0.660, 0.675, U)) * (U >= 0.5))
    # Hard clean zero median guard (U=0.34..0.66 MUST be alpha=0!)
    median_mask = np.clip((0.34 - U) / 0.005, 0.0, 1.0) + np.clip((U - 0.66) / 0.005, 0.0, 1.0)
    median_mask = np.clip(median_mask, 0.0, 1.0)
    outer_guard = (1.0 - gd.smoothstep(0.89, 0.94, U)) * gd.smoothstep(0.06, 0.11, U)

    # Sharp repeating tank-grouser lug ribs along V (periodic integer frequency = 36!)
    lug_phase = (V * 36.0) % 1.0
    grouser = (1.0 - gd.smoothstep(0.18, 0.28, np.abs(lug_phase - 0.5)))  # sharp crisp bar
    # Center guide-tooth slot inside each track for authentic tracked tank look
    center_slot = 1.0 - gd.smoothstep(0.008, 0.016, d_near)

    noise_f = gd.fbm(U * 28.0, V * 28.0, 3, seed=seed, tile_px=28, tile_py=28)
    breakup = np.clip(0.88 + 0.24 * gd.fbm(U * 6.0, V * 6.0, 3, seed=seed + 7, tile_px=6, tile_py=6), 0.55, 1.0)

    # Palette: #3A2D1E dark pressed ochre-brown, deeper shadowed rib troughs, bleached sand berms
    col_rut = np.array([0.227, 0.176, 0.118])      # #3A2D1E
    col_rib_hi = np.array([0.30, 0.235, 0.16])
    col_trough = np.array([0.13, 0.098, 0.066])
    col_berm = np.array([0.62, 0.55, 0.44])

    rib_c = col_trough[None, None, :] * (1.0 - grouser[..., None]) + col_rib_hi[None, None, :] * grouser[..., None]
    track_col = rib_c * 0.65 + col_rut[None, None, :] * 0.35
    track_col *= (1.0 - 0.22 * center_slot[..., None]) * (0.92 + 0.16 * noise_f[..., None])

    w_berm = np.clip(berm * 0.9, 0.0, 1.0)
    rgb = col_berm[None, None, :] * (1.0 - track[..., None]) + track_col * track[..., None]
    # Keep track edge clean
    alpha = np.clip((track * 0.96 + w_berm * 0.52) * breakup, 0.0, 1.0) * median_mask * outer_guard

    height = -0.78 * track + 0.26 * track * grouser - 0.18 * track * center_slot + 0.34 * berm + 0.04 * noise_f * track
    rough = np.clip(0.90 + 0.06 * noise_f - 0.06 * track * grouser, 0.72, 0.98)
    gd.save_set("T_Decal_TireRuts", rgb, alpha, height, rough, n_strength=32.0, wrap=True)
    print(f"TireRuts median max alpha (U=0.36..0.64): {alpha[:, int(size*0.36):int(size*0.64)].max():.4f}")


def make_deep_charred_crater(name: str, size: int = 1024, seed: int = 41, heavy: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r = np.hypot(X, Y)
    ang = np.arctan2(Y, X)

    w_m = gd.fbm(X * 3.2 + 1.1, Y * 3.2 - 1.9, 4, seed=seed) * 0.18
    w_f = gd.fbm(X * 9.0 - 2.3, Y * 9.0 + 0.7, 4, seed=seed + 13) * 0.10
    rays = 0.5 + 0.5 * gd.fbm(np.cos(ang) * 7.0 + 2.0, np.sin(ang) * 7.0 - 1.3, 4, seed=seed + 29)
    rays_f = 0.5 + 0.5 * gd.fbm(np.cos(ang) * 16.0 - 0.8, np.sin(ang) * 16.0 + 2.5, 3, seed=seed + 43)
    ray_env = gd.smoothstep(0.18, 0.56, r)  # zero spoke pinch at r=0!

    rw = r + w_m + w_f * 0.60 - 0.16 * (rays - 0.45) * ray_env
    grit = gd.fbm(X * 26.0, Y * 26.0, 5, seed=seed + 59)
    clods = np.clip(gd.fbm(X * 42.0, Y * 42.0, 4, seed=seed + 71) * 1.6 + 0.10, 0.0, 1.0)

    pit = 1.0 - gd.smoothstep(0.0, 0.40, rw)
    soot = (1.0 - gd.smoothstep(0.14, 0.82, rw)) * (0.62 + 0.36 * rays * ray_env + 0.18 * rays_f * ray_env)
    rim_bump = np.exp(-((rw - 0.43) / 0.11) ** 2)

    # #16120E deep charred charcoal-black blast pit core!
    col_core = np.array([0.086, 0.071, 0.055]) if heavy else np.array([0.115, 0.095, 0.075])
    col_soot = np.array([0.18, 0.145, 0.115]) if heavy else np.array([0.23, 0.19, 0.15])
    col_earth = np.array([0.34, 0.28, 0.21])
    col_clod = np.array([0.26, 0.215, 0.165])

    rgb = col_earth[None, None, :] * (0.86 + 0.28 * grit[..., None])
    s_t = np.clip(soot * (0.90 if heavy else 0.72), 0.0, 1.0)
    rgb = rgb * (1.0 - s_t[..., None]) + col_soot[None, None, :] * s_t[..., None]
    p_t = np.clip(pit * (1.05 if heavy else 0.80) + 0.18 * grit * pit, 0.0, 1.0)
    rgb = rgb * (1.0 - p_t[..., None]) + col_core[None, None, :] * p_t[..., None]
    # Earth clods/gravel scatter around pit rim
    clod_m = clods * gd.smoothstep(0.18, 0.50, rw) * (1.0 - gd.smoothstep(0.58, 0.86, rw))
    rgb = rgb * (1.0 - (clod_m * 0.45)[..., None]) + col_clod[None, None, :] * (clod_m * 0.45)[..., None]

    # High opaque alpha=0.94 in pit center, ragged soot streaks out to r=0.78!
    alpha_raw = np.maximum(pit * (0.96 if heavy else 0.84), soot * (0.88 if heavy else 0.70))
    alpha_raw += rim_bump * 0.26 * (0.6 + 0.4 * grit) + clod_m * 0.35
    alpha = np.clip(alpha_raw, 0.0, 0.96) * (1.0 - gd.smoothstep(0.58, 0.92, r + w_m * 0.5 - 0.10 * (rays - 0.5) * ray_env))

    # Strong concave bowl normal slope!
    height = -1.15 * pit + 0.42 * rim_bump + 0.14 * clod_m + 0.05 * grit * (1.0 - gd.smoothstep(0.4, 0.9, r))
    rough = np.clip(0.93 + 0.05 * grit, 0.82, 0.99)
    gd.save_set(name, rgb, alpha, height, rough, n_strength=34.0, wrap=False)
    print(f"{name} center alpha={alpha[size//2, size//2]:.3f}, core RGB={rgb[size//2, size//2].round(3)}")


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    make_crisp_twin_tracks(1024)
    make_deep_charred_crater("T_Decal_Crater", 1024, seed=41, heavy=True)
    make_deep_charred_crater("T_Decal_Scorch", 1024, seed=73, heavy=False)


if __name__ == "__main__":
    main()
