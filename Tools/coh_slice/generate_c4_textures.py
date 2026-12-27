"""Task C4 texture updates (Blender Python, numpy + stdlib only):
  1. Replace T_Decal_Crater_{A,N,R}.png & T_Decal_Scorch_{A,N,R}.png with ragged, gritty,
     zero-bullseye ash/ejecta blast decals that feather cleanly to alpha=0.
  2. Create T_Decal_WallGrime_{A,N,R}.png for blending compound wall footings into dirt.
  3. Update T_DesertStorm_Mask.png:
       - Widen & organically finger the Oasis wet mud shoreline (channel A).
       - Add feathered packed-dirt/gravel aprons under Start_Team0 (-114,-18) and
         Start_Team1 (104,-12) (channels R & G).
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import sys
import numpy as np

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import generate_decals as gd

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
DECAL_DIR = os.path.join(GEN_DIR, "decals")
MASK_PATH = os.path.join(GEN_DIR, "T_DesertStorm_Mask.png")
HM_PATH = os.path.join(GEN_DIR, "T_DesertStorm_Heightmap.png")


def read_png_rgba8(path: str) -> np.ndarray:
    with open(path, "rb") as f:
        assert f.read(8) == b"\x89PNG\r\n\x1a\n"
        idat = bytearray()
        w = h = 0
        while True:
            hdr = f.read(8)
            if not hdr:
                break
            ln, tag = struct.unpack(">I4s", hdr)
            d = f.read(ln)
            f.read(4)
            if tag == b"IHDR":
                w, h, bd, ct = struct.unpack(">IIBB", d[:10])
                assert bd == 8 and ct == 6
            elif tag == b"IDAT":
                idat.extend(d)
    raw = zlib.decompress(bytes(idat))
    arr = np.frombuffer(raw, dtype=np.uint8).reshape(h, w * 4 + 1)
    return arr[:, 1:].reshape(h, w, 4).copy()


def read_png_gray16(path: str) -> np.ndarray:
    with open(path, "rb") as f:
        assert f.read(8) == b"\x89PNG\r\n\x1a\n"
        idat = bytearray()
        w = h = 0
        while True:
            hdr = f.read(8)
            if not hdr:
                break
            ln, tag = struct.unpack(">I4s", hdr)
            d = f.read(ln)
            f.read(4)
            if tag == b"IHDR":
                w, h, bd, ct = struct.unpack(">IIBB", d[:10])
                assert bd == 16 and ct == 0
            elif tag == b"IDAT":
                idat.extend(d)
    raw = zlib.decompress(bytes(idat))
    arr = np.frombuffer(raw, dtype=np.uint8).reshape(h, w * 2 + 1)
    return arr[:, 1:].copy().view(">u2").reshape(h, w).astype(np.uint16)


def make_ragged_crater(name: str, size: int = 1024, seed: int = 21, heavy_ash: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r = np.hypot(X, Y)
    ang = np.arctan2(Y, X)

    # Strong multi-scale organic distortion + jagged blast fingers (NO round bullseye ring!)
    w_macro = gd.fbm(X * 3.0 + 1.3, Y * 3.0 - 2.1, 4, seed=seed) * 0.24
    w_med = gd.fbm(X * 7.5 - 3.0, Y * 7.5 + 1.9, 4, seed=seed + 13) * 0.14
    rays = 0.5 + 0.5 * gd.fbm(np.cos(ang) * 6.5 + 2.0, np.sin(ang) * 6.5 - 1.5, 4, seed=seed + 29)
    rays_fine = 0.5 + 0.5 * gd.fbm(np.cos(ang) * 16.0 - 1.0, np.sin(ang) * 16.0 + 3.0, 3, seed=seed + 43)

    # Only apply radial rays in outer ejecta ring (NO bicycle-spoke pinch at r=0!)
    ray_env = gd.smoothstep(0.22, 0.62, r)
    rw = r + w_macro + w_med * 0.65 - 0.14 * (rays - 0.45) * ray_env
    grit = gd.fbm(X * 26.0, Y * 26.0, 5, seed=seed + 59)
    clods = np.clip(gd.fbm(X * 44.0, Y * 44.0, 4, seed=seed + 71) * 1.55 + 0.12, 0.0, 1.0)
    speck = np.clip(gd.fbm(X * 78.0, Y * 78.0, 2, seed=seed + 97) * 2.2 - 0.35, 0.0, 1.0)

    # Gradual mottled ash falloff (NOT concentric bullseye ring!)
    ash_core = (1.0 - gd.smoothstep(0.0, 0.50, rw)) * (0.72 + 0.44 * grit)
    soot_splash = (1.0 - gd.smoothstep(0.12, 0.86, rw)) * (0.58 + 0.34 * rays * ray_env + 0.16 * rays_fine * ray_env)
    dust_apron = (1.0 - gd.smoothstep(0.24, 0.96, r + w_macro * 0.75)) * (0.65 + 0.35 * rays * ray_env)

    col_ash = np.array([0.14, 0.125, 0.105]) if heavy_ash else np.array([0.21, 0.185, 0.15])
    col_soot = np.array([0.24, 0.205, 0.165]) if heavy_ash else np.array([0.30, 0.26, 0.21])
    col_sand = np.array([0.48, 0.42, 0.33])  # matches bleached khaki-ochre sand!
    col_clod = np.array([0.31, 0.265, 0.21])

    rgb = col_sand[None, None, :] * (0.86 + 0.26 * grit[..., None])
    s_t = np.clip(soot_splash * (0.80 if heavy_ash else 0.58), 0.0, 1.0)
    rgb = rgb * (1.0 - s_t[..., None]) + col_soot[None, None, :] * s_t[..., None]
    a_t = np.clip(ash_core * (0.88 if heavy_ash else 0.55), 0.0, 0.94)
    rgb = rgb * (1.0 - a_t[..., None]) + col_ash[None, None, :] * a_t[..., None]
    # Add sandy grit & rubble clods breaking up center & splash
    clod_m = np.clip(clods * (0.45 + 0.55 * (1.0 - gd.smoothstep(0.18, 0.78, rw))), 0.0, 1.0)
    rgb = rgb * (1.0 - (clod_m * 0.35)[..., None]) + col_clod[None, None, :] * (clod_m * 0.35)[..., None]
    rgb += (speck * (1.0 - gd.smoothstep(0.25, 0.85, r)))[..., None] * np.array([0.14, 0.12, 0.09])

    # Ragged irregular feathered alpha (zero hard edge or round ring!)
    alpha_raw = np.maximum(ash_core * 1.15, np.maximum(soot_splash * (0.90 if heavy_ash else 0.72), dust_apron * 0.30))
    alpha_raw *= (0.78 + 0.20 * rays_fine * ray_env + 0.26 * grit)
    alpha = np.clip(alpha_raw, 0.0, 1.0) * (1.0 - gd.smoothstep(0.58, 0.96, r + w_macro * 0.45))

    height = -0.45 * ash_core + 0.14 * clod_m + 0.06 * grit * dust_apron
    rough = np.clip(0.92 + 0.06 * grit, 0.80, 0.99)
    gd.save_set(name, rgb, alpha, height, rough, n_strength=18.0, wrap=False)


def make_wall_grime(name: str = "T_Decal_WallGrime", size: int = 512) -> None:
    """Soft elongated dusty grime/rubble strip for blending compound wall footings into dirt."""
    u = np.linspace(-1.0, 1.0, size)
    v = np.linspace(-1.0, 1.0, size)
    U, V = np.meshgrid(u, v)
    n1 = gd.fbm(U * 4.5, V * 6.0, 4, seed=907)
    n2 = gd.fbm(U * 14.0, V * 18.0, 3, seed=919)
    edge_u = 1.0 - gd.smoothstep(0.28, 0.95, np.abs(U) + n1 * 0.25)
    edge_v = 1.0 - gd.smoothstep(0.32, 0.96, np.abs(V) + n1 * 0.18)
    alpha = np.clip(edge_u * edge_v * (0.68 + 0.38 * n1 + 0.18 * n2), 0.0, 0.82)
    col_dust = np.array([0.36, 0.32, 0.26])
    col_dark = np.array([0.22, 0.195, 0.16])
    t = np.clip(0.5 + 0.55 * n1, 0.0, 1.0)
    rgb = col_dust[None, None, :] * (1.0 - t[..., None]) + col_dark[None, None, :] * t[..., None]
    rgb *= (0.90 + 0.18 * n2[..., None])
    h = 0.08 * n2 + 0.05 * n1
    rough = np.clip(0.92 + 0.05 * n2, 0.82, 0.99)
    gd.save_set(name, rgb, alpha, h, rough, n_strength=10.0, wrap=False)


def update_mask() -> None:
    mask = read_png_rgba8(MASK_PATH).astype(np.float64) / 255.0
    hm = read_png_gray16(HM_PATH)
    h_m = (hm.astype(np.float64) - 32768.0) * (12.0 / 12800.0)
    res = mask.shape[0]
    lin = np.linspace(-504.0, 504.0, res)
    X, Y = np.meshgrid(lin, lin)

    # 1. Widen & organically finger the Oasis damp mud/silt bank (channel A)
    odx = (X - 15.0) / 42.0
    ody = (Y + 175.0) / 30.0
    finger = gd.fbm(X / 13.0, Y / 13.0, 4, seed=611) * 0.28 + gd.fbm(X / 5.5, Y / 5.5, 3, seed=619) * 0.12
    orad = np.sqrt(odx * odx + ody * ody) + finger
    wet_shore = (1.0 - gd.smoothstep(0.62, 1.48, orad)) * np.clip(0.75 + 0.45 * gd.fbm(X / 9.0, Y / 9.0, 3, seed=631), 0.35, 1.0)
    # Also boost gravel slightly along wet bank edge for natural shore breakup
    shore_grav = (1.0 - gd.smoothstep(0.78, 1.38, orad)) * (0.45 + 0.45 * (0.5 + 0.5 * gd.fbm(X / 6.0, Y / 6.0, 3, seed=641)))
    mask[..., 3] = np.maximum(mask[..., 3], wet_shore)
    mask[..., 1] = np.maximum(mask[..., 1], shore_grav * 0.72)

    # 2. Paint organic packed-dirt + gravel aprons under Start_Team0 (-114,-18) and Start_Team1 (104,-12)
    for cx, cy, rad in [(-114.0, -18.0, 31.0), (104.0, -12.0, 31.0)]:
        d = np.hypot(X - cx, Y - cy)
        n = gd.fbm(X / 10.5, Y / 10.5, 4, seed=int(abs(cx * 5 + cy * 3))) * 8.5
        n2 = gd.fbm(X / 4.2, Y / 4.2, 3, seed=int(abs(cx * 7 + cy))) * 0.22
        apron = (1.0 - gd.smoothstep(rad * 0.55, rad * 1.18, d + n)) * np.clip(0.88 + n2, 0.55, 1.0)
        mask[..., 0] = np.maximum(mask[..., 0], apron * 0.92)
        mask[..., 1] = np.maximum(mask[..., 1], apron * 0.42 * np.clip(0.6 + n2 * 1.8, 0.0, 1.0))

    # Double-check water stays strictly free of packed dirt
    water_m = h_m < 0.22
    mask[water_m, 3] = 1.0

    out_u8 = np.clip(np.rint(mask * 255.0), 0, 255).astype(np.uint8)
    gd.write_png_rgba8(MASK_PATH, out_u8)
    print(f"Updated {MASK_PATH}: oasis damp cells={(mask[...,3]>0.2).sum()}, dirt cells={(mask[...,0]>0.3).sum()}")


def main() -> None:
    os.makedirs(DECAL_DIR, exist_ok=True)
    make_ragged_crater("T_Decal_Crater", 1024, seed=21, heavy_ash=True)
    make_ragged_crater("T_Decal_Scorch", 1024, seed=53, heavy_ash=False)
    make_wall_grime("T_Decal_WallGrime", 512)
    update_mask()
    print("Task C4 textures & mask generated.")


if __name__ == "__main__":
    main()
