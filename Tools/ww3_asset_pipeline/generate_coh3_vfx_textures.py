#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Procedural Wispy VFX Texture Generator.

Generates 3 realistic 512x512 RGBA PNG textures into
C:\\WW3_Build\\_Staging\\Converted\\VFX\\ using numpy and a pure-Python zlib PNG
encoder (run via Blender 5.3.1 so numpy is available out of the box):
  - T_WW3_VFX_SmokeCloud.png   : Soft multi-octave FBM billowing smoke puff
                                 with top-lit shading gradient & wispy edges.
  - T_WW3_VFX_FireCloud.png    : Turbulent licking flame/fireball cloud with
                                 hot inner filaments & wispy outer tendrils.
  - T_WW3_VFX_TracerStreak.png : Sleek elongated aerodynamic ballistic tracer
                                 streak with glowing tip and tapered tail.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
    --python Tools\\ww3_asset_pipeline\\generate_coh3_vfx_textures.py
"""

from __future__ import annotations

import struct
import zlib
from pathlib import Path
from typing import Tuple

import numpy as np


OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\VFX")
SIZE = 512


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgba_png(path: Path, rgba_u8: np.ndarray) -> None:
    """Write an (H, W, 4) uint8 RGBA array as a valid 8-bit PNG via stdlib zlib."""
    h, w, c = rgba_u8.shape
    assert c == 4 and rgba_u8.dtype == np.uint8
    stride = w * 4
    raw = np.empty((h, stride + 1), dtype=np.uint8)
    raw[:, 0] = 0  # Filter type 0 (None)
    raw[:, 1:] = rgba_u8.reshape(h, stride)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(raw.tobytes(), level=6)
    png_bytes = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", idat)
        + _png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)


def _periodic_value_noise(
    u: np.ndarray, v: np.ndarray, period: int, rng: np.random.Generator
) -> np.ndarray:
    """2D seamless tileable bicubic/quintic-interpolated value noise in [0, 1]."""
    grid = rng.random((period, period), dtype=np.float32)
    gx = u * period
    gy = v * period
    x0 = np.floor(gx).astype(np.int32) % period
    y0 = np.floor(gy).astype(np.int32) % period
    x1 = (x0 + 1) % period
    y1 = (y0 + 1) % period

    fx = gx - np.floor(gx)
    fy = gy - np.floor(gy)
    # Quintic smoothstep for C2-continuous organic gradients
    sx = fx * fx * fx * (fx * (fx * 6.0 - 15.0) + 10.0)
    sy = fy * fy * fy * (fy * (fy * 6.0 - 15.0) + 10.0)

    n00 = grid[y0, x0]
    n10 = grid[y0, x1]
    n01 = grid[y1, x0]
    n11 = grid[y1, x1]

    nx0 = n00 + sx * (n10 - n00)
    nx1 = n01 + sx * (n11 - n01)
    return nx0 + sy * (nx1 - nx0)


def _fbm(
    u: np.ndarray,
    v: np.ndarray,
    base_period: int,
    octaves: int,
    seed: int,
    ridged: bool = False,
) -> np.ndarray:
    """Multi-octave seamless FBM (or ridged turbulence) normalized to [0, 1]."""
    rng = np.random.default_rng(seed)
    acc = np.zeros_like(u, dtype=np.float32)
    amp = 1.0
    amp_sum = 0.0
    period = base_period
    for _ in range(octaves):
        n = _periodic_value_noise(u, v, period, rng)
        if ridged:
            n = 1.0 - np.abs(n * 2.0 - 1.0)
            n = n * n
        acc += amp * n
        amp_sum += amp
        amp *= 0.52
        period *= 2
    return np.clip(acc / max(amp_sum, 1e-6), 0.0, 1.0)


def _smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / (edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _make_uv_grid(size: int) -> Tuple[np.ndarray, np.ndarray]:
    coords = (np.arange(size, dtype=np.float32) + 0.5) / size
    u, v = np.meshgrid(coords, coords)
    return u, v


def generate_smoke_cloud(size: int = SIZE) -> np.ndarray:
    """Soft domain-warped FBM billowing smoke puff with top-lit volumetric RGB."""
    u, v = _make_uv_grid(size)

    # Domain warp for swirling billowing smoke tendrils
    wx = _fbm(u, v, base_period=4, octaves=4, seed=101) - 0.5
    wy = _fbm(u, v, base_period=4, octaves=4, seed=202) - 0.5
    uw = (u + wx * 0.18) % 1.0
    vw = (v + wy * 0.18) % 1.0

    # Primary puff FBM + fine wispy detail octave
    fbm_main = _fbm(uw, vw, base_period=4, octaves=6, seed=303)
    fbm_wisp = _fbm((uw * 1.5) % 1.0, (vw * 1.5) % 1.0, base_period=6, octaves=4, seed=404)

    dx = u - 0.5
    dy = v - 0.5
    r = np.sqrt(dx * dx + dy * dy) * 2.0  # 0 at center, 1 at inscribed circle

    # Tattered organic radial falloff reaching strictly 0 before sprite border
    warped_r = r + (fbm_main - 0.5) * 0.42 + (fbm_wisp - 0.5) * 0.18
    radial_mask = 1.0 - _smoothstep(0.18, 0.88, warped_r)
    border_guard = 1.0 - _smoothstep(0.84, 0.98, r)

    density = radial_mask * border_guard * (0.45 + 0.65 * fbm_main) * (0.72 + 0.38 * fbm_wisp)
    alpha = np.clip(np.power(np.clip(density, 0.0, 1.0), 0.92), 0.0, 1.0)
    alpha = np.where(r >= 0.98, 0.0, alpha)

    # Subtle top-lit volumetric shading gradient in RGB + billow self-shadowing
    grad_y = np.gradient(fbm_main, axis=0)
    grad_x = np.gradient(fbm_main, axis=1)
    top_light = np.clip(0.68 - (v - 0.5) * 0.46 - (u - 0.5) * 0.14 - grad_y * 3.8 - grad_x * 1.4, 0.25, 1.0)
    core_lift = 0.78 + 0.22 * fbm_main
    lum = np.clip(top_light * core_lift, 0.32, 0.98)

    # Slight warm sunlight highlight on top lobes, cool slate shadow underneath
    r_ch = np.clip(lum * 1.03, 0.0, 1.0)
    g_ch = np.clip(lum * 1.00, 0.0, 1.0)
    b_ch = np.clip(lum * (0.96 + 0.06 * (1.0 - top_light)), 0.0, 1.0)

    rgba = np.stack([r_ch, g_ch, b_ch, alpha], axis=-1)
    return np.clip(np.round(rgba * 255.0), 0, 255).astype(np.uint8)


def generate_fire_cloud(size: int = SIZE) -> np.ndarray:
    """Turbulent licking fireball cloud with bright inner filaments and wispy tendrils."""
    u, v = _make_uv_grid(size)

    # Upward-stretched domain warp to create licking flame tongues
    wx = _fbm(u, v, base_period=4, octaves=4, seed=505) - 0.5
    wy = _fbm(u, v, base_period=4, octaves=4, seed=606) - 0.5
    uw = (u + wx * 0.22) % 1.0
    vw = (v + wy * 0.26 + 0.05 * np.sin(u * 2.0 * np.pi)) % 1.0

    turbulence = _fbm(uw, vw, base_period=5, octaves=6, seed=707, ridged=True)
    wisps = _fbm((uw * 1.5) % 1.0, (vw * 2.0) % 1.0, base_period=6, octaves=5, seed=808)

    dx = u - 0.5
    # Offset flame center slightly lower so upward licking tongues have room at top
    dy = (v - 0.56) * np.where(v < 0.56, 0.85, 1.15)
    r = np.sqrt(dx * dx + dy * dy) * 2.0
    r_box = np.sqrt((u - 0.5) ** 2 + (v - 0.5) ** 2) * 2.0

    flame_r = r + (wisps - 0.52) * 0.45 - turbulence * 0.28
    envelope = 1.0 - _smoothstep(0.10, 0.82, flame_r)
    border_guard = 1.0 - _smoothstep(0.84, 0.98, r_box)

    heat = np.clip(envelope * (0.38 + 0.72 * turbulence) * (0.62 + 0.48 * wisps), 0.0, 1.0)
    alpha = np.clip(np.power(heat, 0.80) * border_guard * 1.18, 0.0, 1.0)
    alpha = np.where(r_box >= 0.98, 0.0, alpha)

    # Physical blackbody temperature ramp: warm ember-red tendrils -> orange -> incandescent yellow-white core
    temp = np.clip(heat * 1.15 + turbulence * 0.25 * envelope, 0.0, 1.0)
    r_ch = np.clip(0.70 + 0.30 * _smoothstep(0.05, 0.40, temp), 0.0, 1.0)
    g_ch = np.clip(0.10 + 0.86 * np.power(_smoothstep(0.14, 0.82, temp), 1.30), 0.0, 1.0)
    b_ch = np.clip(0.02 + 0.82 * np.power(_smoothstep(0.54, 0.98, temp), 1.75), 0.0, 1.0)

    rgba = np.stack([r_ch, g_ch, b_ch, alpha], axis=-1)
    return np.clip(np.round(rgba * 255.0), 0, 255).astype(np.uint8)


def generate_tracer_streak(size: int = SIZE) -> np.ndarray:
    """Sleek elongated aerodynamic ballistic tracer streak (bright tip, tapered tail)."""
    u, v = _make_uv_grid(size)

    # Leading tip near v=0.14 (Niagara Velocity-Aligned +Y), tapering down to v=0.92
    tip_v = 0.14
    tail_v = 0.92
    dx = np.abs(u - 0.5)

    # Subtle high-frequency ionized wake shimmer along length
    shimmer = _fbm(u, (v * 0.5) % 1.0, base_period=8, octaves=4, seed=909)

    # Aerodynamic width profile: sharp rounded nose at tip_v, widest at v=0.19, sleek taper to tail
    t_tail = np.clip((v - tip_v) / (tail_v - tip_v), 0.0, 1.0)
    nose = _smoothstep(tip_v - 0.055, tip_v + 0.035, v)
    tail_fade = np.power(1.0 - t_tail, 1.65)
    half_width = (0.012 + 0.046 * nose * np.power(1.0 - t_tail, 0.85)) * (0.90 + 0.20 * shimmer)

    # Core + soft outer corona
    core_profile = np.exp(-((dx / np.maximum(half_width * 0.45, 1e-4)) ** 2.2))
    halo_profile = np.exp(-((dx / np.maximum(half_width * 1.45, 1e-4)) ** 1.6))

    # Tip glow cap
    tip_dist = np.sqrt(((u - 0.5) * 1.4) ** 2 + ((v - (tip_v + 0.02)) * 2.2) ** 2)
    tip_bloom = np.exp(-((tip_dist / 0.085) ** 2.0))

    axial_mask = nose * tail_fade
    border_guard = (1.0 - _smoothstep(0.42, 0.49, dx)) * (1.0 - _smoothstep(0.92, 0.98, v)) * _smoothstep(0.02, 0.08, v)

    intensity = np.clip((0.72 * core_profile + 0.35 * halo_profile) * axial_mask + 0.85 * tip_bloom, 0.0, 1.0)
    intensity *= border_guard * (0.88 + 0.16 * shimmer)
    alpha = np.clip(intensity, 0.0, 1.0)

    # Incandescent white-gold core tapering to fiery amber-orange wake
    heat = np.clip(core_profile * (1.0 - 0.55 * t_tail) + 0.75 * tip_bloom, 0.0, 1.0)
    r_ch = np.clip(0.92 + 0.08 * heat, 0.0, 1.0)
    g_ch = np.clip(0.32 + 0.66 * np.power(heat, 0.85), 0.0, 1.0)
    b_ch = np.clip(0.06 + 0.84 * np.power(heat, 1.85), 0.0, 1.0)

    rgba = np.stack([r_ch, g_ch, b_ch, alpha], axis=-1)
    return np.clip(np.round(rgba * 255.0), 0, 255).astype(np.uint8)


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    outputs = [
        ("T_WW3_VFX_SmokeCloud.png", generate_smoke_cloud(SIZE)),
        ("T_WW3_VFX_FireCloud.png", generate_fire_cloud(SIZE)),
        ("T_WW3_VFX_TracerStreak.png", generate_tracer_streak(SIZE)),
    ]
    for filename, rgba in outputs:
        out_path = OUT_DIR / filename
        write_rgba_png(out_path, rgba)
        print(
            f"[VFX] Wrote {out_path} ({rgba.shape[1]}x{rgba.shape[0]} RGBA, "
            f"{out_path.stat().st_size} bytes, alpha_min={int(rgba[...,3].min())}, alpha_max={int(rgba[...,3].max())})"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
