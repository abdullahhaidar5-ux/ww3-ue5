"""Generate high-resolution decal textures (Albedo RGBA + Normal + Roughness) for L_DesertStorm:
  - T_Decal_Crater_{A,N,R}.png       (1024x1024): blast crater, dark charcoal scorch, radial ejecta & dusty rim
  - T_Decal_Scorch_{A,N,R}.png       (1024x1024): secondary soot/shrapnel scorch mark
  - T_Decal_TireRuts_{A,N,R}.png     (1024x1024): tileable twin vehicle tire/track ruts with dust shoulders
  - T_Decal_OilStain_{A,N,R}.png     (512x512):   dark iridescent refinery oil puddle / spill
  - T_Decal_DirtRoadStrip_{A,N,R}.png (1024x1024): tileable worn desert dirt road with twin tracks & gravel edges

Uses Blender 5.3 bundled Python (numpy + stdlib zlib/struct).
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import numpy as np

OUT_DIR = r"C:\WW3_Build\Tools\coh_slice\generated\decals"


def _chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def write_png_rgba8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 4 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 4)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_rgb8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 3)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_gray8(path: str, arr: np.ndarray) -> None:
    h, w = arr.shape
    raw = np.empty((h, w + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def vnoise(x: np.ndarray, y: np.ndarray, seed: int, period_x: int = 0, period_y: int = 0) -> np.ndarray:
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = x - ix
    fy = y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    ix1, iy1 = ix + 1, iy + 1
    if period_x > 0:
        ix = np.mod(ix, period_x)
        ix1 = np.mod(ix1, period_x)
    if period_y > 0:
        iy = np.mod(iy, period_y)
        iy1 = np.mod(iy1, period_y)

    def _h(gx, gy):
        n = gx * np.int64(374761393) + gy * np.int64(668265263) + np.int64(seed * 1442695041)
        n = (n ^ (n >> 13)) * np.int64(1274126177)
        n = n ^ (n >> 16)
        return (n & np.int64(0xFFFFFF)).astype(np.float64) / float(0xFFFFFF) * 2.0 - 1.0

    v00, v10 = _h(ix, iy), _h(ix1, iy)
    v01, v11 = _h(ix, iy1), _h(ix1, iy1)
    v0 = v00 + (v10 - v00) * ux
    v1 = v01 + (v11 - v01) * ux
    return v0 + (v1 - v0) * uy


def fbm(x: np.ndarray, y: np.ndarray, octaves: int = 5, seed: int = 1, tile_px: int = 0, tile_py: int = 0) -> np.ndarray:
    acc = np.zeros_like(x, dtype=np.float64)
    amp, freq, norm = 0.5, 1.0, 0.0
    for i in range(octaves):
        px = int(round(tile_px * freq)) if tile_px > 0 else 0
        py = int(round(tile_py * freq)) if tile_py > 0 else 0
        acc += amp * vnoise(x * freq, y * freq, seed + i * 29, px, py)
        norm += amp
        amp *= 0.5
        freq *= 2.0
    return acc / max(norm, 1e-6)


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def height_to_normal(h: np.ndarray, strength: float = 4.0, wrap: bool = False) -> np.ndarray:
    if wrap:
        dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
        dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    else:
        dy, dx = np.gradient(h)
        dx *= strength
        dy *= strength
    # DirectX / UE normal convention: +X right, -Y up (green inverted)
    nx = -dx
    ny = dy
    nz = np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    rgb = np.stack([nx * inv * 0.5 + 0.5, ny * inv * 0.5 + 0.5, nz * inv * 0.5 + 0.5], axis=-1)
    return np.clip(np.rint(rgb * 255.0), 0, 255).astype(np.uint8)


def save_set(name: str, rgb: np.ndarray, alpha: np.ndarray, height: np.ndarray, rough: np.ndarray, n_strength: float, wrap: bool = False) -> None:
    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), np.clip(alpha, 0.0, 1.0)[..., None]], axis=-1)
    write_png_rgba8(os.path.join(OUT_DIR, f"{name}_A.png"), np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(OUT_DIR, f"{name}_N.png"), height_to_normal(height, n_strength, wrap=wrap))
    write_png_gray8(os.path.join(OUT_DIR, f"{name}_R.png"), np.clip(np.rint(np.clip(rough, 0.0, 1.0) * 255.0), 0, 255).astype(np.uint8))


def make_crater(size: int = 1024, seed: int = 11, name: str = "T_Decal_Crater", soot_heavy: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r = np.hypot(X, Y)
    ang = np.arctan2(Y, X)

    # Irregular blast warp + radial rays
    warp = 0.14 * fbm(X * 3.5 + 4.0, Y * 3.5 - 2.0, 4, seed=seed)
    rays = 0.5 + 0.5 * fbm(np.cos(ang) * 5.0 + 3.0, np.sin(ang) * 5.0 + 3.0, 4, seed=seed + 7)
    rw = r + warp - 0.10 * (rays - 0.5) * smoothstep(0.18, 0.72, r)

    # Crater profile: rough rubble pit inside 0.34, raised ejecta rim ~0.46, feathered apron to 0.92
    pit = 1.0 - smoothstep(0.0, 0.39, rw)
    rim = np.exp(-((rw - 0.45) / 0.13) ** 2)
    scorch = (1.0 - smoothstep(0.10, 0.88, rw)) * (0.60 + 0.50 * rays)
    grit = fbm(X * 22.0, Y * 22.0, 5, seed=seed + 19)
    rubble = fbm(X * 42.0, Y * 42.0, 4, seed=seed + 61)
    pebbles = np.clip(fbm(X * 36.0, Y * 36.0, 3, seed=seed + 41) * 1.7, 0.0, 1.0) * smoothstep(0.18, 0.72, rw) * (1.0 - smoothstep(0.58, 0.94, rw))

    height = -0.82 * pit + 0.44 * rim + 0.10 * grit * (1.0 - smoothstep(0.35, 0.96, r)) + 0.08 * rubble * pit + 0.10 * pebbles

    # CoH MW3 crater palette: mottled soot/earth inside pit (never flat ink black), warm burnt umber mid, dusty ejecta rim
    col_soot = np.array([0.14, 0.115, 0.095]) if soot_heavy else np.array([0.19, 0.155, 0.125])
    col_ash = np.array([0.24, 0.195, 0.15])
    col_earth = np.array([0.28, 0.225, 0.17])
    col_rim = np.array([0.48, 0.40, 0.30])

    rgb = col_rim[None, None, :] * (0.84 + 0.32 * grit[..., None])
    rgb = rgb * (1.0 - smoothstep(0.18, 0.68, scorch)[..., None]) + col_earth[None, None, :] * smoothstep(0.18, 0.68, scorch)[..., None]
    inner_mottle = np.clip(0.5 + 0.7 * grit + 0.45 * rubble, 0.0, 1.0)
    pit_col = col_soot[None, None, :] * (1.0 - inner_mottle[..., None] * 0.55) + col_ash[None, None, :] * (inner_mottle[..., None] * 0.55)
    inner_char = np.clip(pit * 0.95 + scorch * (0.48 if soot_heavy else 0.28), 0.0, 1.0)
    rgb = rgb * (1.0 - inner_char[..., None]) + pit_col * inner_char[..., None]
    rgb += pebbles[..., None] * np.array([0.18, 0.14, 0.105])

    alpha = np.clip(np.maximum(pit * 1.15, scorch * 0.95) + rim * 0.55 + pebbles * 0.40, 0.0, 1.0)
    alpha *= (1.0 - smoothstep(0.80, 0.99, r))
    rough = np.clip(0.92 + 0.06 * grit - 0.04 * rim, 0.78, 0.99)
    save_set(name, rgb, alpha, height, rough, n_strength=28.0, wrap=False)


def make_tire_ruts(size: int = 1024, seed: int = 55, name: str = "T_Decal_TireRuts") -> None:
    """Tileable along Y (tracks run vertically in UV)."""
    u = np.linspace(0.0, 1.0, size, endpoint=False)
    v = np.linspace(0.0, 1.0, size, endpoint=False)
    U, V = np.meshgrid(u, v)

    # Slight organic wander along V (periodic)
    wiggle = 0.012 * np.sin(2.0 * math.pi * V) + 0.006 * np.sin(4.0 * math.pi * V + 1.2)
    # Two track centers (matches military truck/APC track width)
    t_left = np.abs((U - (0.31 + wiggle)) / 0.105)
    t_right = np.abs((U - (0.69 + wiggle)) / 0.105)
    track = np.maximum(np.exp(-(t_left ** 2.6)), np.exp(-(t_right ** 2.6)))
    # Raised sand ridge flanking each rut
    ridge_l = np.exp(-((np.abs(U - (0.31 + wiggle)) - 0.135) / 0.045) ** 2)
    ridge_r = np.exp(-((np.abs(U - (0.69 + wiggle)) - 0.135) / 0.045) ** 2)
    ridge = np.maximum(ridge_l, ridge_r)

    # Chevron/lug tread pattern repeating cleanly along V (sharper crisp blocks)
    tread_freq = 32.0
    tread_l = np.clip((np.cos(2.0 * math.pi * (V * tread_freq + np.abs(U - (0.31 + wiggle)) * 2.5)) + 0.2) * 1.6, 0.0, 1.0)
    tread_r = np.clip((np.cos(2.0 * math.pi * (V * tread_freq + np.abs(U - (0.69 + wiggle)) * 2.5)) + 0.2) * 1.6, 0.0, 1.0)
    tread = np.where(t_left < t_right, tread_l, tread_r)

    noise = fbm(U * 20.0, V * 20.0, 4, seed=seed, tile_px=20, tile_py=20)
    breakup = np.clip(0.82 + 0.36 * fbm(U * 4.0, V * 4.0, 3, seed=seed + 5, tile_px=4, tile_py=4), 0.32, 1.0)

    height = -0.35 * track * (0.65 + 0.35 * tread) + 0.16 * ridge + 0.04 * noise
    col_rut = np.array([0.29, 0.23, 0.165])
    col_tread = np.array([0.22, 0.175, 0.125])
    col_ridge = np.array([0.55, 0.46, 0.34])

    rgb = col_ridge[None, None, :] * (0.9 + 0.18 * noise[..., None])
    inner = np.clip(track * 1.1, 0.0, 1.0)
    rut_col = col_rut[None, None, :] * tread[..., None] + col_tread[None, None, :] * (1.0 - tread[..., None])
    rgb = rgb * (1.0 - inner[..., None]) + rut_col * inner[..., None]

    alpha = np.clip((track * 0.80 + ridge * 0.38) * breakup, 0.0, 0.92)
    edge_fade = (1.0 - smoothstep(0.42, 0.50, np.abs(U - 0.5)))
    alpha *= edge_fade
    rough = np.clip(0.88 + 0.08 * noise - 0.05 * track, 0.72, 0.98)
    save_set(name, rgb, alpha, height, rough, n_strength=22.0, wrap=True)


def make_road_strip(size: int = 1024, seed: int = 89, name: str = "T_Decal_DirtRoadStrip") -> None:
    """Tileable along V: compacted dark-ochre desert track with twin ruts & gravel shoulders."""
    u = np.linspace(0.0, 1.0, size, endpoint=False)
    v = np.linspace(0.0, 1.0, size, endpoint=False)
    U, V = np.meshgrid(u, v)

    wiggle = 0.015 * np.sin(2.0 * math.pi * V)
    dist = np.abs(U - (0.5 + wiggle))
    road_body = 1.0 - smoothstep(0.26, 0.44, dist)

    # Dual beaten tracks
    t1 = np.exp(-((np.abs(U - (0.34 + wiggle))) / 0.085) ** 2)
    t2 = np.exp(-((np.abs(U - (0.66 + wiggle))) / 0.085) ** 2)
    ruts = np.maximum(t1, t2)
    center_crown = np.exp(-((dist) / 0.095) ** 2)

    n_macro = fbm(U * 6.0, V * 6.0, 4, seed=seed, tile_px=6, tile_py=6)
    n_fine = fbm(U * 24.0, V * 24.0, 4, seed=seed + 13, tile_px=24, tile_py=24)

    # Palette matching CoH compound/road contrast: slightly darker cooler dirt
    col_packed = np.array([0.36, 0.295, 0.215])
    col_rut = np.array([0.27, 0.215, 0.155])
    col_shoulder = np.array([0.48, 0.40, 0.29])

    rgb = col_shoulder[None, None, :] * (1.0 - road_body[..., None]) + col_packed[None, None, :] * road_body[..., None]
    rgb = rgb * (1.0 - (ruts * 0.72)[..., None]) + col_rut[None, None, :] * (ruts * 0.72)[..., None]
    rgb *= (0.90 + 0.18 * n_macro[..., None] + 0.08 * n_fine[..., None])

    height = -0.22 * ruts + 0.08 * center_crown + 0.05 * n_fine
    alpha = np.clip((road_body * 0.88 + ruts * 0.25) * (0.88 + 0.20 * n_macro), 0.0, 0.95)
    alpha *= (1.0 - smoothstep(0.38, 0.495, dist + n_macro * 0.035))
    rough = np.clip(0.86 + 0.10 * n_fine - 0.08 * ruts, 0.68, 0.98)
    save_set(name, rgb, alpha, height, rough, n_strength=16.0, wrap=True)


def make_oil_stain(size: int = 512, seed: int = 131, name: str = "T_Decal_OilStain") -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r = np.hypot(X * 1.15, Y * 0.88)
    warp = 0.22 * fbm(X * 2.8, Y * 2.8, 4, seed=seed)
    pool = 1.0 - smoothstep(0.30, 0.68, r + warp)
    halo = (1.0 - smoothstep(0.45, 0.92, r + warp * 1.2)) * 0.65
    grit = fbm(X * 14.0, Y * 14.0, 3, seed=seed + 7)

    col_oil = np.array([0.04, 0.038, 0.036])
    col_damp = np.array([0.16, 0.135, 0.105])
    rgb = col_damp[None, None, :] * (1.0 - pool[..., None]) + col_oil[None, None, :] * pool[..., None]
    rgb *= (0.9 + 0.15 * grit[..., None])
    # Wet specular contrast in center
    rough = np.clip(0.86 * (1.0 - pool) + 0.16 * pool + 0.04 * grit, 0.10, 0.95)
    height = -0.02 * pool + 0.02 * grit
    alpha = np.clip(np.maximum(pool * 0.94, halo), 0.0, 0.95) * (1.0 - smoothstep(0.82, 0.98, r))
    save_set(name, rgb, alpha, height, rough, n_strength=5.0, wrap=False)


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    make_crater(1024, seed=11, name="T_Decal_Crater", soot_heavy=True)
    make_crater(1024, seed=37, name="T_Decal_Scorch", soot_heavy=False)
    make_tire_ruts(1024, seed=55, name="T_Decal_TireRuts")
    make_road_strip(1024, seed=89, name="T_Decal_DirtRoadStrip")
    make_oil_stain(512, seed=131, name="T_Decal_OilStain")
    print(f"Generated decals in {OUT_DIR}")


if __name__ == "__main__":
    main()
