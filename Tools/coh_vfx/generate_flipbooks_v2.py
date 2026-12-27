"""Generate ragged, turbulent, CoH-MW3-parity smoke and dust flipbooks (v2).

Runs inside Blender 5.3 headless (does NOT modify generate_flipbooks.py):
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P generate_flipbooks_v2.py -- --out Tools/coh_vfx/flipbooks_v2

Key v2 upgrades over v1:
  - Higher-res Mantaflow GAS sims WITH wavelet noise upres (`use_noise=True, noise_scale=2`),
    detecting actual upres grid dims from `len(dse.density_grid)`.
  - True physical aspect-ratio raymarching (tall columns render tall & slender, low dust trails
    render wide & flat instead of being squashed into a 1:1 cube).
  - NO ellipsoid domain fade: thin box margin fade modulated by 3D curl-warped noise so edges
    stay ragged, wispy, and torn without hard cube clipping.
  - Irregular vertex-displaced multi-lobe emitters (tight `surface_distance=0.35`, no UV spheres),
    high vorticity, multi-scale turbulence, and height-weighted wind shear.
  - Continuous inflow + extended warmup + overlapping crossfade window (including 3D noise phase)
    for looping plumes so height and volume never dip across the loop seam.
  - High-resolution 96^3 periodic billow + ridged-wisp 3D noise volumes with curl-warped erosion
    applied directly to the density volume BEFORE gradient & shadow-volume computation (crisp
    self-shadowed billows and accurate DirectX tangent normals; zero box-blur smudging).
  - Procedural 3D volumetric `Dust_Burst_Tan` radial ground skirt with 22 asymmetric debris-fed
    spikes/streaks, billowing ejecta lobes, patchy dusty interior (no torus donut), and wind shear.
  - Outputs identical 8x8 2048x2048 RGBA straight-alpha (with edge bleed) + `_N.png` DirectX
    normal/heat atlases and schema-compatible `manifest.json`.
"""

from __future__ import annotations

import json
import math
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import bpy
import numpy as np


# ---------------------------------------------------------------------------
# Fast pure-NumPy RGBA8 PNG writer (no Pillow required inside Blender Python)
# ---------------------------------------------------------------------------

def _png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    return (
        struct.pack(">I", len(data))
        + chunk_type
        + data
        + struct.pack(">I", zlib.crc32(chunk_type + data) & 0xFFFFFFFF)
    )


def save_rgba_png(path: Path, rgba_u8: np.ndarray) -> None:
    """Write HxWx4 uint8 RGBA image as PNG."""
    h, w, c = rgba_u8.shape
    assert c == 4 and rgba_u8.dtype == np.uint8
    raw = np.concatenate([np.zeros((h, 1), dtype=np.uint8), rgba_u8.reshape(h, w * 4)], axis=1).tobytes()
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    compressed = zlib.compress(raw, level=5)
    blob = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", compressed)
        + _png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(blob)


def load_png_via_blender(path: Path) -> np.ndarray:
    """Load PNG as top-down HxWx4 float32 RGBA in [0, 1] using Blender."""
    img = bpy.data.images.load(str(path), check_existing=False)
    w, h = img.size[0], img.size[1]
    arr = np.array(img.pixels[:], dtype=np.float32).reshape((h, w, 4))[::-1].copy()
    bpy.data.images.remove(img)
    return arr


# ---------------------------------------------------------------------------
# 3D Periodic FBM / Ridged / Curl-Warp Noise Volumes
# ---------------------------------------------------------------------------

def _smooth_periodic_noise(res: int, freq: int, rng: np.random.Generator) -> np.ndarray:
    grid = rng.random((freq, freq, freq), dtype=np.float32)
    coords = np.linspace(0.0, float(freq), res, endpoint=False, dtype=np.float32)
    i0 = np.floor(coords).astype(np.int32) % freq
    i1 = (i0 + 1) % freq
    f = coords - np.floor(coords)
    f = f * f * (3.0 - 2.0 * f)

    def interp_axis(arr, idx0, idx1, t, axis):
        a = np.take(arr, idx0, axis=axis)
        b = np.take(arr, idx1, axis=axis)
        shape = [1, 1, 1]
        shape[axis] = len(t)
        tt = t.reshape(shape)
        return a + (b - a) * tt

    out = interp_axis(grid, i0, i1, f, 0)
    out = interp_axis(out, i0, i1, f, 1)
    out = interp_axis(out, i0, i1, f, 2)
    return out


def _normalize01(arr: np.ndarray) -> np.ndarray:
    mn = float(arr.min())
    mx = float(arr.max())
    return ((arr - mn) / max(mx - mn, 1e-6)).astype(np.float32)


def sample_periodic_trilinear(vol: np.ndarray, ux: np.ndarray, uy: np.ndarray, uz: np.ndarray) -> np.ndarray:
    """Sample periodic (Z, Y, X) noise volume at continuous voxel coords."""
    nz, ny, nx = vol.shape
    x = np.mod(ux, nx)
    y = np.mod(uy, ny)
    z = np.mod(uz, nz)
    x0 = x.astype(np.int32) % nx
    y0 = y.astype(np.int32) % ny
    z0 = z.astype(np.int32) % nz
    x1 = (x0 + 1) % nx
    y1 = (y0 + 1) % ny
    z1 = (z0 + 1) % nz
    fx = x - x0
    fy = y - y0
    fz = z - z0

    c00 = vol[z0, y0, x0] * (1.0 - fx) + vol[z0, y0, x1] * fx
    c10 = vol[z0, y1, x0] * (1.0 - fx) + vol[z0, y1, x1] * fx
    c01 = vol[z1, y0, x0] * (1.0 - fx) + vol[z1, y0, x1] * fx
    c11 = vol[z1, y1, x0] * (1.0 - fx) + vol[z1, y1, x1] * fx
    c0 = c00 * (1.0 - fy) + c10 * fy
    c1 = c01 * (1.0 - fy) + c11 * fy
    return c0 * (1.0 - fz) + c1 * fz


def build_noise_library(res: int = 96, seed: int = 2027) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Build (billow_fbm, wispy_ridged, warp_vec_xyz) periodic 3D noise volumes."""
    rng = np.random.default_rng(seed)

    # Multi-octave classic FBM
    fbm = np.zeros((res, res, res), dtype=np.float32)
    amp = 0.50
    for freq in (4, 8, 16, 32):
        fbm += amp * _smooth_periodic_noise(res, min(freq, res // 2), rng)
        amp *= 0.52
    fbm = _normalize01(fbm)

    # High-contrast wispy/shredded FBM (domain-warped ridged filaments)
    w_x = (_smooth_periodic_noise(res, 6, rng) - 0.5) * 14.0
    w_y = (_smooth_periodic_noise(res, 6, rng) - 0.5) * 14.0
    w_z = (_smooth_periodic_noise(res, 6, rng) - 0.5) * 14.0
    zz, yy, xx = np.mgrid[0:res, 0:res, 0:res].astype(np.float32)

    base_r = np.zeros((res, res, res), dtype=np.float32)
    amp = 0.55
    for freq in (5, 10, 20, 40):
        n = _smooth_periodic_noise(res, min(freq, res // 2), rng)
        ridge = 1.0 - np.abs(n * 2.0 - 1.0)
        base_r += amp * (ridge * ridge)
        amp *= 0.54
    base_r = _normalize01(base_r)

    wispy = sample_periodic_trilinear(base_r, xx + w_x, yy + w_y, zz + w_z)
    wispy = _normalize01(wispy)

    # Billow with sharp pinched creases
    billow = 1.0 - np.abs(fbm * 2.0 - 1.0)
    billow = _normalize01(0.40 * fbm + 0.60 * (billow ** 1.15))

    # Coarse curl-like warp field (3 channels)
    curl_x = (_smooth_periodic_noise(res, 4, rng) - 0.5) * 2.0
    curl_y = (_smooth_periodic_noise(res, 4, rng) - 0.5) * 2.0
    curl_z = (_smooth_periodic_noise(res, 4, rng) - 0.5) * 2.0
    # Subtract simple gradient component proxy via orthogonal swirl mixing
    warp = np.stack([
        curl_y - curl_z * 0.65,
        curl_z - curl_x * 0.65,
        curl_x - curl_y * 0.65,
    ], axis=-1).astype(np.float32)
    return billow, wispy, warp


print("[INIT] Building 96^3 periodic billow/wisp/curl noise volumes...", flush=True)
t_noise = time.time()
BILLOW_NOISE, WISP_NOISE, WARP_NOISE = build_noise_library(96, seed=2027)
print(f"[INIT] Noise library ready in {time.time() - t_noise:.2f}s", flush=True)


# ---------------------------------------------------------------------------
# Color & edge helpers
# ---------------------------------------------------------------------------

def linear_to_srgb(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-7), 1.0 / 2.4) - 0.055)


def dilate_edge_rgb(rgba_f: np.ndarray, passes: int = 5) -> np.ndarray:
    """Bleed valid RGB into transparent pixels to prevent dark mipmap borders."""
    out = rgba_f.copy()
    rgb = out[..., :3]
    alpha = out[..., 3]
    valid = alpha > 0.012
    for _ in range(passes):
        inv = ~valid
        if not np.any(inv):
            break
        acc_rgb = np.zeros_like(rgb)
        acc_w = np.zeros_like(alpha)
        for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
            sr = np.roll(np.roll(rgb, dy, axis=0), dx, axis=1)
            sw = np.roll(np.roll(valid.astype(np.float32), dy, axis=0), dx, axis=1)
            acc_rgb += sr * sw[..., None]
            acc_w += sw
        fill = inv & (acc_w > 0.5)
        rgb[fill] = acc_rgb[fill] / np.maximum(acc_w[fill, None], 1e-5)
        valid = valid | fill
    out[..., :3] = rgb
    return out


def smoothstep(edge0, edge1, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / np.maximum(edge1 - edge0, 1e-5), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


# ---------------------------------------------------------------------------
# Fast 3D trilinear sampler & gradients
# ---------------------------------------------------------------------------

def sample_grid_trilinear(vol: np.ndarray, gx: np.ndarray, gy: np.ndarray, gz: np.ndarray) -> np.ndarray:
    """Sample (Z, Y, X) volume at float voxel coords (gx, gy, gz)."""
    nz, ny, nx = vol.shape
    mask = (gx >= 0.0) & (gx <= nx - 1.001) & (gy >= 0.0) & (gy <= ny - 1.001) & (gz >= 0.0) & (gz <= nz - 1.001)
    x = np.clip(gx, 0.0, nx - 1.001)
    y = np.clip(gy, 0.0, ny - 1.001)
    z = np.clip(gz, 0.0, nz - 1.001)

    x0 = x.astype(np.int32) % nx
    y0 = y.astype(np.int32) % ny
    z0 = z.astype(np.int32) % nz
    fx = x - x0
    fy = y - y0
    fz = z - z0

    c00 = vol[z0, y0, x0] * (1.0 - fx) + vol[z0, y0, x0 + 1] * fx
    c10 = vol[z0, y0 + 1, x0] * (1.0 - fx) + vol[z0, y0 + 1, x0 + 1] * fx
    c01 = vol[z0 + 1, y0, x0] * (1.0 - fx) + vol[z0 + 1, y0, x0 + 1] * fx
    c11 = vol[z0 + 1, y0 + 1, x0] * (1.0 - fx) + vol[z0 + 1, y0 + 1, x0 + 1] * fx
    c0 = c00 * (1.0 - fy) + c10 * fy
    c1 = c01 * (1.0 - fy) + c11 * fy
    return np.where(mask, c0 * (1.0 - fz) + c1 * fz, 0.0)


def compute_volume_gradients(vol: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    gz = np.empty_like(vol)
    gy = np.empty_like(vol)
    gx = np.empty_like(vol)
    gz[1:-1] = 0.5 * (vol[2:] - vol[:-2])
    gz[0] = vol[1] - vol[0]
    gz[-1] = vol[-1] - vol[-2]
    gy[:, 1:-1] = 0.5 * (vol[:, 2:] - vol[:, :-2])
    gy[:, 0] = vol[:, 1] - vol[:, 0]
    gy[:, -1] = vol[:, -1] - vol[:, -2]
    gx[:, :, 1:-1] = 0.5 * (vol[:, :, 2:] - vol[:, :, :-2])
    gx[:, :, 0] = vol[:, :, 1] - vol[:, :, 0]
    gx[:, :, -1] = vol[:, :, -1] - vol[:, :, -2]
    return gx, gy, gz


def precompute_light_volumes(
    dens: np.ndarray,
    sun_dir: np.ndarray,
    aspect_xyz: Tuple[float, float, float],
    sigma_ext: float,
    shadow_steps: int = 7,
    shadow_ds: float = 0.095,
) -> Tuple[np.ndarray, np.ndarray]:
    """Precompute 3D sun and sky transmittance at half resolution (8x faster, smooth volumetric shadows)."""
    # Subsample 2x when grid is large (soft self-shadowing is low-frequency)
    d_low = dens[::2, ::2, ::2] if min(dens.shape) >= 24 else dens
    nz, ny, nx = d_low.shape
    hx, hy, hz = aspect_xyz
    vx_per_w = (nx - 1) * 0.5 / max(hx, 1e-4)
    vy_per_w = (ny - 1) * 0.5 / max(hy, 1e-4)
    vz_per_w = (nz - 1) * 0.5 / max(hz, 1e-4)

    zz, yy, xx = np.mgrid[0:nz, 0:ny, 0:nx].astype(np.float32)
    tau_sun = np.zeros_like(d_low)
    tau_sky = np.zeros_like(d_low)
    for s in range(1, shadow_steps + 1):
        sd = s * shadow_ds
        tau_sun += sample_grid_trilinear(
            d_low,
            xx + sun_dir[0] * sd * vx_per_w,
            yy + sun_dir[1] * sd * vy_per_w,
            zz + sun_dir[2] * sd * vz_per_w,
        ) * (sigma_ext * shadow_ds)
        if s <= 5:
            tau_sky += sample_grid_trilinear(
                d_low,
                xx,
                yy,
                zz + sd * vz_per_w,
            ) * (sigma_ext * shadow_ds)

    t_sun_vol = (0.62 * np.exp(-tau_sun * 1.15) + 0.38 * np.exp(-tau_sun * 0.30)).astype(np.float32)
    t_sky_vol = (0.52 * np.exp(-tau_sky * 0.90) + 0.48 * np.exp(-tau_sky * 0.24)).astype(np.float32)
    return t_sun_vol, t_sky_vol


# ---------------------------------------------------------------------------
# Ragged Curl-Warped Volume Shaping (NO ellipsoid fade, NO box blur!)
# ---------------------------------------------------------------------------

def shape_volume_ragged(
    raw_dens: np.ndarray,
    aspect_xyz: Tuple[float, float, float],
    params: Dict,
    scroll_phase: float,
    frame_t: float,
) -> np.ndarray:
    """Apply optional wind-shear lean, noise-modulated domain fade, and curl-warped wisp erosion (active-bbox accelerated)."""
    nz, ny, nx = raw_dens.shape
    hx, hy, hz = aspect_xyz
    dens_full = np.maximum(raw_dens, 0.0).astype(np.float32)
    if float(dens_full.max()) < 1e-4:
        return np.zeros_like(dens_full)

    # Optional wind-shear lean along +X as height rises (keeps column grounded & leaning gracefully)
    shear_x = float(params.get("shear_x_by_z", 0.0))
    if abs(shear_x) > 1e-4:
        z_all = np.linspace(-hz, hz, nz, dtype=np.float32)
        h_frac = np.clip((z_all + hz) / max(2.0 * hz, 1e-4), 0.0, 1.0)
        shift_vox = (shear_x * (h_frac ** 1.45)) * ((nx - 1) * 0.5 / max(hx, 1e-4))
        xx_base = np.arange(nx, dtype=np.float32)[None, None, :]
        yy_base = np.arange(ny, dtype=np.float32)[None, :, None]
        zz_base = np.arange(nz, dtype=np.float32)[:, None, None]
        # Shift smoke rightward (+X) by sampling from x - shift_vox
        sx_arr = np.broadcast_to(xx_base - shift_vox[:, None, None], (nz, ny, nx))
        sy_arr = np.broadcast_to(yy_base, (nz, ny, nx))
        sz_arr = np.broadcast_to(zz_base, (nz, ny, nx))
        dens_full = sample_grid_trilinear(dens_full, sx_arr, sy_arr, sz_arr)

    active = dens_full > 0.005
    if not np.any(active):
        return np.zeros_like(dens_full)
    az, ay, ax = np.where(active)
    pad = 5
    z0, z1 = max(0, int(az.min()) - pad), min(nz, int(az.max()) + pad + 1)
    y0, y1 = max(0, int(ay.min()) - pad), min(ny, int(ay.max()) + pad + 1)
    x0, x1 = max(0, int(ax.min()) - pad), min(nx, int(ax.max()) + pad + 1)

    dens = dens_full[z0:z1, y0:y1, x0:x1]
    snz, sny, snx = dens.shape

    x_all = np.linspace(-hx, hx, nx, dtype=np.float32)
    y_all = np.linspace(-hy, hy, ny, dtype=np.float32)
    z_all = np.linspace(-hz, hz, nz, dtype=np.float32)
    x = x_all[x0:x1]
    y = y_all[y0:y1]
    z = z_all[z0:z1]

    nres = BILLOW_NOISE.shape[0]
    freq_wisp = float(params.get("wisp_freq", 1.85))
    freq_billow = float(params.get("billow_freq", 1.25))
    sx_n, sy_n, sz_n = params.get("noise_scroll_xyz", (0.0, 0.0, 1.0))

    ux = (x[None, None, :] + hx) * (nres * 0.5)
    uy = (y[None, :, None] + hy) * (nres * 0.5)
    uz = (z[:, None, None] + hz) * (nres * 0.5)

    sc_x = sx_n * scroll_phase
    sc_y = sy_n * scroll_phase
    sc_z = sz_n * scroll_phase

    # Coarse curl-like domain warp inside tight active bbox
    warp_amp = float(params.get("warp_amp", 0.0))
    if warp_amp > 0.0:
        w_freq = float(params.get("warp_freq", 0.9))
        wx = sample_periodic_trilinear(WARP_NOISE[..., 0], ux * w_freq - sc_x * 0.55, uy * w_freq - sc_y * 0.55, uz * w_freq - sc_z * 0.55)
        wy = sample_periodic_trilinear(WARP_NOISE[..., 1], ux * w_freq - sc_x * 0.55, uy * w_freq - sc_y * 0.55, uz * w_freq - sc_z * 0.55)
        wz = sample_periodic_trilinear(WARP_NOISE[..., 2], ux * w_freq - sc_x * 0.55, uy * w_freq - sc_y * 0.55, uz * w_freq - sc_z * 0.55)
        if params.get("anchor_bottom_warp", False):
            w_mask = smoothstep(-hz, -hz + 0.55 * hz, z)[:, None, None]
            wx = wx * w_mask
            wy = wy * w_mask
            wz = wz * w_mask
        zz_g, yy_g, xx_g = np.mgrid[0:snz, 0:sny, 0:snx].astype(np.float32)
        vox_w = warp_amp * ((nx - 1) * 0.5 / max(hx, 1e-4))
        dens = sample_grid_trilinear(dens, xx_g + wx * vox_w, yy_g + wy * vox_w, zz_g + wz * vox_w)

    nb = sample_periodic_trilinear(
        BILLOW_NOISE,
        ux * freq_billow - sc_x,
        uy * freq_billow - sc_y,
        uz * freq_billow - sc_z,
    )
    nw = sample_periodic_trilinear(
        WISP_NOISE,
        ux * freq_wisp - sc_x * 1.35 + (nb - 0.5) * 8.0,
        uy * freq_wisp - sc_y * 1.35,
        uz * freq_wisp - sc_z * 1.35 + (nb - 0.5) * 6.0,
    )
    stretch = params.get("filament_stretch", None)
    if stretch is not None:
        stx, sty, stz = stretch
        nf = sample_periodic_trilinear(
            WISP_NOISE,
            ux * freq_wisp * stx - sc_x * 1.15,
            uy * freq_wisp * sty - sc_y * 1.15,
            uz * freq_wisp * stz - sc_z * 1.45,
        )
        nw = 0.52 * nw + 0.48 * nf

    d = np.clip(dens * float(params.get("density_scale", 1.8)), 0.0, 5.0)
    d = np.power(d, float(params.get("density_gamma", 0.90)))

    # Ragged wisp erosion: carves torn holes/tendrils while keeping dense core solid
    erode_base = float(params.get("erode_strength", 0.48))
    erode_late = float(params.get("erode_late_add", 0.0)) * frame_t
    erode_amt = erode_base + erode_late
    if erode_amt > 0.0:
        core_protect = smoothstep(0.55, 2.0, d)
        carve = (1.0 - nw) * erode_amt * (1.0 - 0.65 * core_protect)
        d = np.maximum(0.0, d - carve)
        billow_mod = 0.74 + 0.52 * nb
        d *= np.where(d > 0.0, billow_mod, 0.0)

    # Irregular noise-modulated boundary fade (NO ellipsoid mask!)
    m_x = float(params.get("margin_x", 0.08)) * hx
    m_y = float(params.get("margin_y", 0.08)) * hy
    m_top = float(params.get("margin_top", 0.14)) * hz
    m_bot = float(params.get("margin_bot", 0.07)) * hz
    jitter_b = (nb - 0.5) * float(params.get("edge_noise_amp", 0.28))

    fx_l = smoothstep(0.0, m_x * 2.0, (x[None, None, :] + hx) + jitter_b * hx)
    fx_r = smoothstep(0.0, m_x * 2.0, (hx - x[None, None, :]) + jitter_b * hx)
    fy_f = smoothstep(0.0, m_y * 2.0, (y[None, :, None] + hy) + jitter_b * hy)
    fy_b = smoothstep(0.0, m_y * 2.0, (hy - y[None, :, None]) + jitter_b * hy)
    fz_b = smoothstep(0.0, m_bot * 2.0, (z[:, None, None] + hz) + jitter_b * hz * 0.6)
    fz_t = smoothstep(0.0, m_top * 2.0, (hz - z[:, None, None]) + jitter_b * hz * 1.15)
    safe_x = smoothstep(0.0, 0.045 * hx, hx - np.abs(x))[None, None, :]
    safe_y = smoothstep(0.0, 0.045 * hy, hy - np.abs(y))[None, :, None]
    safe_z = (smoothstep(0.0, 0.035 * hz, z + hz) * smoothstep(0.0, 0.055 * hz, hz - z))[:, None, None]

    if params.get("top_shred", 0.0) > 0.0:
        h_frac_s = (z[:, None, None] + hz) / max(2.0 * hz, 1e-4)
        shred = smoothstep(0.58, 1.0, h_frac_s) * float(params["top_shred"])
        d = np.maximum(0.0, d - shred * (1.0 - nw * 1.15))

    mask = (fx_l * fx_r * fy_f * fy_b * fz_b * fz_t) * (safe_x * safe_y * safe_z)
    d *= mask.astype(np.float32)

    fade_end = params.get("fade_end_start", None)
    if fade_end is not None and frame_t > fade_end:
        ft_n = (frame_t - fade_end) / max(1.0 - fade_end, 1e-4)
        fade = 1.0 - ft_n * ft_n * (3.0 - 2.0 * ft_n)
        d = np.maximum(0.0, d * fade - (1.0 - fade) * 0.22 * (1.0 - nw))

    alpha_floor = float(params.get("density_floor", 0.012))
    d = np.where(d > alpha_floor, d - alpha_floor, 0.0)

    out = np.zeros_like(dens_full)
    out[z0:z1, y0:y1, x0:x1] = d
    return out


# ---------------------------------------------------------------------------
# Physically based aspect-correct volumetric raymarcher
# ---------------------------------------------------------------------------

def raymarch_volume_frame(
    dens: np.ndarray,
    aspect_xyz: Tuple[float, float, float],
    cell_size: int,
    params: Dict,
    scroll_phase: float,
) -> Tuple[np.ndarray, np.ndarray]:
    """Raymarch shaped (Z, Y, X) density volume into (color_rgba_f, normal_heat_rgba_f)."""
    nz, ny, nx = dens.shape
    hx, hy, hz = aspect_xyz

    color_out = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
    normal_out = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
    normal_out[..., 0] = 0.5
    normal_out[..., 1] = 0.5
    normal_out[..., 2] = 1.0

    if float(dens.max()) < 1e-4:
        return color_out, normal_out

    sun_raw = np.array(params.get("sun_dir", (0.55, -0.45, 0.70)), dtype=np.float32)
    sun_dir = sun_raw / np.linalg.norm(sun_raw)
    sigma_ext = float(params.get("sigma_ext", 9.0))

    gx_v, gy_v, gz_v = compute_volume_gradients(dens)
    t_sun_vol, t_sky_vol = precompute_light_volumes(
        dens,
        sun_dir,
        aspect_xyz,
        sigma_ext,
        shadow_steps=int(params.get("shadow_steps", 7)),
        shadow_ds=float(params.get("shadow_ds", 0.09)),
    )

    active_vox = dens > 0.008
    if not np.any(active_vox):
        return color_out, normal_out
    az, ay, ax = np.where(active_vox)

    sx_v = (nx - 1) * 0.5 / max(hx, 1e-4)
    sy_v = (ny - 1) * 0.5 / max(hy, 1e-4)
    sz_v = (nz - 1) * 0.5 / max(hz, 1e-4)

    x0_w = max(-hx, (float(ax.min()) - 1.5) / sx_v - hx)
    x1_w = min(hx, (float(ax.max()) + 1.5) / sx_v - hx)
    y0_w = max(-hy, (float(ay.min()) - 1.5) / sy_v - hy)
    y1_w = min(hy, (float(ay.max()) + 1.5) / sy_v - hy)
    z0_w = max(-hz, (float(az.min()) - 1.5) / sz_v - hz)
    z1_w = min(hz, (float(az.max()) + 1.5) / sz_v - hz)

    view_mode = params.get("view", "side")
    zoom = float(params.get("zoom", 1.0))
    u_offset = float(params.get("x_offset", 0.0))
    z_offset = float(params.get("z_offset", 0.0))

    coords = np.linspace(-1.0 / zoom, 1.0 / zoom, cell_size, dtype=np.float32)
    u_img, v_img = np.meshgrid(coords, -coords)

    if view_mode == "top":
        cam_right = np.array([1.0, 0.0, 0.0], dtype=np.float32)
        cam_up = np.array([0.0, 1.0, 0.0], dtype=np.float32)
        to_cam = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        ray_dir = -to_cam
        ray_o_x = u_img + u_offset
        ray_o_y = v_img
        ray_o_z = np.full_like(u_img, z1_w)
        march_len = max(z1_w - z0_w, 0.04)
        hit_mask = (ray_o_x >= x0_w) & (ray_o_x <= x1_w) & (ray_o_y >= y0_w) & (ray_o_y <= y1_w)
    else:
        cam_right = np.array([1.0, 0.0, 0.0], dtype=np.float32)
        cam_up = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        to_cam = np.array([0.0, -1.0, 0.0], dtype=np.float32)
        ray_dir = -to_cam
        ray_o_x = u_img + u_offset
        ray_o_y = np.full_like(u_img, y0_w)
        ray_o_z = v_img + z_offset
        march_len = max(y1_w - y0_w, 0.04)
        hit_mask = (ray_o_x >= x0_w) & (ray_o_x <= x1_w) & (ray_o_z >= z0_w) & (ray_o_z <= z1_w)

    hy_i, hx_i = np.where(hit_mask)
    if hy_i.size == 0:
        return color_out, normal_out

    rox = ray_o_x[hy_i, hx_i]
    roy = ray_o_y[hy_i, hx_i]
    roz = ray_o_z[hy_i, hx_i]
    m_pix = rox.size

    smoke_col_lit = np.array(params.get("smoke_lit", (0.34, 0.32, 0.30)), dtype=np.float32)
    smoke_col_shd = np.array(params.get("smoke_shadow", (0.06, 0.055, 0.055)), dtype=np.float32)
    ambient_col = np.array(params.get("ambient", (0.24, 0.26, 0.30)), dtype=np.float32)
    sun_col = np.array(params.get("sun_col", (1.30, 1.18, 1.00)), dtype=np.float32)

    micro_amp = float(params.get("micro_detail_amp", 0.28))
    micro_freq = float(params.get("micro_detail_freq", 2.6))
    sx_n, sy_n, sz_n = params.get("noise_scroll_xyz", (0.0, 0.0, 1.0))

    g_hg = float(params.get("hg_g", 0.28))
    cos_theta = float(np.dot(ray_dir, sun_dir))
    hg = (1.0 - g_hg * g_hg) / (4.0 * math.pi * ((1.0 + g_hg * g_hg - 2.0 * g_hg * cos_theta) ** 1.5))
    hg_boost = float(np.clip(hg * 4.0, 0.65, 1.75))

    max_step_w = float(params.get("max_step_w", 0.032))
    n_steps = max(20, min(int(params.get("steps", 52)), int(math.ceil(march_len / max_step_w))))
    ds = march_len / n_steps

    # Light volumes may be half resolution
    lnz, lny, lnx = t_sun_vol.shape
    lsx_v = (lnx - 1) * 0.5 / max(hx, 1e-4)
    lsy_v = (lny - 1) * 0.5 / max(hy, 1e-4)
    lsz_v = (lnz - 1) * 0.5 / max(hz, 1e-4)

    rng_j = np.random.default_rng(int(scroll_phase * 1000) + 73)
    jitter = (rng_j.random(m_pix, dtype=np.float32) - 0.5) * ds * 0.65

    trans = np.ones(m_pix, dtype=np.float32)
    accum_rgb = np.zeros((m_pix, 3), dtype=np.float32)
    accum_norm = np.zeros((m_pix, 3), dtype=np.float32)
    accum_norm_w = np.zeros(m_pix, dtype=np.float32)

    nres = WISP_NOISE.shape[0]
    n_scale = nres * 0.5 * micro_freq

    for i in range(n_steps):
        alive = trans > 0.012
        if not np.any(alive):
            break
        t_dist = (i + 0.5) * ds + jitter
        px = rox[alive] + ray_dir[0] * t_dist[alive]
        py = roy[alive] + ray_dir[1] * t_dist[alive]
        pz = roz[alive] + ray_dir[2] * t_dist[alive]

        vx = (px + hx) * sx_v
        vy = (py + hy) * sy_v
        vz = (pz + hz) * sz_v

        d = sample_grid_trilinear(dens, vx, vy, vz)
        active_local = d > 0.008
        if not np.any(active_local):
            continue

        idx_a = np.where(alive)[0][active_local]
        px = px[active_local]; py = py[active_local]; pz = pz[active_local]
        vx = vx[active_local]; vy = vy[active_local]; vz = vz[active_local]
        d = d[active_local]

        # Fine sub-voxel wispy edge refinement (only modulates outer fringe strongly)
        if micro_amp > 0.0:
            nu = (px + hx) * n_scale - sx_n * scroll_phase * 1.4
            nv = (py + hy) * n_scale - sy_n * scroll_phase * 1.4
            nw = (pz + hz) * n_scale - sz_n * scroll_phase * 1.4
            n_val = sample_periodic_trilinear(WISP_NOISE, nu, nv, nw)
            fringe = np.clip(1.25 - d * 0.72, 0.16, 1.0)
            d = np.maximum(0.0, d + micro_amp * fringe * (n_val - 0.52) * np.clip(d * 2.5, 0.0, 1.0))

        step_alpha = 1.0 - np.exp(-d * sigma_ext * ds)
        t_cur = trans[idx_a]
        contrib = t_cur * step_alpha

        t_sun = sample_grid_trilinear(t_sun_vol, (px + hx) * lsx_v, (py + hy) * lsy_v, (pz + hz) * lsz_v)
        t_sky = sample_grid_trilinear(t_sky_vol, (px + hx) * lsx_v, (py + hy) * lsy_v, (pz + hz) * lsz_v)

        # Slightly boost warm sunlit ridges vs deep desaturated shadow cores
        lit_mix = np.clip(t_sun * 0.80 + t_sky * 0.25, 0.0, 1.0)
        albedo = smoke_col_shd[None, :] + (smoke_col_lit - smoke_col_shd)[None, :] * lit_mix[:, None]
        direct_l = sun_col[None, :] * (t_sun * hg_boost)[:, None]
        sky_l = ambient_col[None, :] * (0.38 + 0.62 * t_sky)[:, None]
        accum_rgb[idx_a] += contrib[:, None] * albedo * (direct_l + sky_l)

        # Aspect-correct volume normal (scale gradient by voxel-per-world ratio!)
        nx_g = -sample_grid_trilinear(gx_v, vx, vy, vz) * sx_v
        ny_g = -sample_grid_trilinear(gy_v, vx, vy, vz) * sy_v
        nz_g = -sample_grid_trilinear(gz_v, vx, vy, vz) * sz_v
        gn_len = np.sqrt(nx_g * nx_g + ny_g * ny_g + nz_g * nz_g) + 1e-5
        nx_g /= gn_len; ny_g /= gn_len; nz_g /= gn_len
        tn_x = nx_g * cam_right[0] + ny_g * cam_right[1] + nz_g * cam_right[2]
        tn_y = nx_g * cam_up[0] + ny_g * cam_up[1] + nz_g * cam_up[2]
        tn_z = np.maximum(nx_g * to_cam[0] + ny_g * to_cam[1] + nz_g * to_cam[2], 0.12)
        n_w = contrib * np.clip(gn_len * 0.09, 0.18, 1.0)
        accum_norm[idx_a, 0] += n_w * tn_x
        accum_norm[idx_a, 1] += n_w * tn_y
        accum_norm[idx_a, 2] += n_w * tn_z
        accum_norm_w[idx_a] += n_w

        trans[idx_a] = t_cur * (1.0 - step_alpha)

    alpha = np.clip(1.0 - trans, 0.0, 1.0)
    # Soft outer wispy fade for extremely low-alpha haze without clipping tendrils
    alpha = np.where(alpha < 0.008, 0.0, alpha)
    straight_rgb = accum_rgb / np.maximum(alpha[:, None], 1e-4)
    shoulder = float(params.get("shoulder", 0.30))
    tonemapped = straight_rgb / (1.0 + straight_rgb * shoulder)
    srgb = linear_to_srgb(np.clip(tonemapped, 0.0, 1.0))

    color_out[hy_i, hx_i, :3] = srgb
    color_out[hy_i, hx_i, 3] = alpha
    color_out = dilate_edge_rgb(color_out, passes=5)

    norm_vec = accum_norm / np.maximum(accum_norm_w[:, None], 1e-4)
    blend_w = np.clip(accum_norm_w * 3.8, 0.0, 1.0)
    norm_vec[:, 0] *= blend_w
    norm_vec[:, 1] *= blend_w
    norm_vec[:, 2] = norm_vec[:, 2] * blend_w + (1.0 - blend_w)
    norm_vec /= (np.sqrt(np.sum(norm_vec * norm_vec, axis=-1, keepdims=True)) + 1e-6)
    normal_out[hy_i, hx_i, 0] = norm_vec[:, 0] * 0.5 + 0.5
    normal_out[hy_i, hx_i, 1] = -norm_vec[:, 1] * 0.5 + 0.5
    normal_out[hy_i, hx_i, 2] = np.clip(norm_vec[:, 2], 0.0, 1.0) * 0.5 + 0.5
    normal_out[hy_i, hx_i, 3] = 0.0
    return color_out, normal_out


# ---------------------------------------------------------------------------
# Blender 5.3 Mantaflow Helpers (upres noise + irregular emitters + wind shear)
# ---------------------------------------------------------------------------

def _reset_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _aspect_from_scale(scale_xyz: Tuple[float, float, float]) -> Tuple[float, float, float]:
    m = max(scale_xyz)
    return (scale_xyz[0] / m, scale_xyz[1] / m, scale_xyz[2] / m)


def _create_gas_domain(res: int, scale_xyz=(2.0, 2.0, 3.6), frame_end: int = 100, **kw):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 0.0))
    dom = bpy.context.active_object
    dom.scale = scale_xyz
    mod = dom.modifiers.new("Fluid", "FLUID")
    mod.fluid_type = "DOMAIN"
    ds = mod.domain_settings
    ds.domain_type = "GAS"
    ds.resolution_max = res
    ds.cache_frame_start = 1
    ds.cache_frame_end = frame_end
    ds.cache_type = "REPLAY"
    ds.use_adaptive_domain = False
    ds.use_noise = kw.get("use_noise", True)
    ds.noise_scale = kw.get("noise_scale", 2)
    ds.noise_strength = kw.get("noise_strength", 1.65)
    ds.noise_pos_scale = kw.get("noise_pos_scale", 2.0)
    ds.noise_time_anim = kw.get("noise_time_anim", 0.30)
    ds.alpha = kw.get("alpha", 0.06)
    ds.beta = kw.get("beta", 1.1)
    ds.vorticity = kw.get("vorticity", 2.8)
    ds.time_scale = kw.get("time_scale", 1.15)
    ds.use_dissolve_smoke = kw.get("use_dissolve", False)
    ds.dissolve_speed = kw.get("dissolve_speed", 45)
    ds.use_dissolve_smoke_log = True
    ds.use_collision_border_bottom = kw.get("border_bottom", False)
    ds.use_collision_border_top = kw.get("border_top", False)
    ds.use_collision_border_left = kw.get("border_sides", False)
    ds.use_collision_border_right = kw.get("border_sides", False)
    ds.use_collision_border_front = kw.get("border_sides", False)
    ds.use_collision_border_back = kw.get("border_sides", False)
    return dom, ds


def _create_irregular_emitter(
    loc: Tuple[float, float, float],
    radius: float,
    scale_xyz: Tuple[float, float, float],
    seed: int,
    jaggedness: float = 0.55,
    subdivisions: int = 2,
):
    """Build an asymmetric, spiky icosphere so smoke never starts as a clean round ball."""
    bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=subdivisions, radius=radius, location=loc)
    obj = bpy.context.active_object
    rng = np.random.default_rng(seed)
    for v in obj.data.vertices:
        # Bias spikes asymmetrically with occasional deep notches
        n = rng.uniform(1.0 - jaggedness, 1.0 + jaggedness * 1.15)
        if rng.random() < 0.25:
            n *= rng.uniform(0.45, 0.72)
        v.co.x *= scale_xyz[0] * n
        v.co.y *= scale_xyz[1] * n
        v.co.z *= scale_xyz[2] * n
    obj.data.update()
    obj.rotation_euler = (
        float(rng.uniform(-0.6, 0.6)),
        float(rng.uniform(-0.6, 0.6)),
        float(rng.uniform(0.0, 2.0 * math.pi)),
    )
    return obj


def _add_flow(
    obj,
    flow_type="SMOKE",
    behavior="INFLOW",
    density=1.4,
    temp=1.4,
    vel_norm=0.4,
    vel_coord=(0.0, 0.0, 1.0),
    vel_rand=0.65,
    surface_dist=0.35,
    volume_dens=0.85,
):
    mod = obj.modifiers.new("Fluid", "FLUID")
    mod.fluid_type = "FLOW"
    fs = mod.flow_settings
    fs.flow_type = flow_type
    fs.flow_behavior = behavior
    fs.density = density
    fs.temperature = temp
    fs.surface_distance = surface_dist
    fs.volume_density = volume_dens
    fs.use_initial_velocity = True
    fs.velocity_normal = vel_norm
    fs.velocity_coord = vel_coord
    fs.velocity_random = vel_rand
    fs.subframes = 1
    return fs


def _add_force(
    kind: str,
    strength: float,
    loc=(0.0, 0.0, 0.0),
    rot=(0.0, 0.0, 0.0),
    size=0.8,
    flow=0.0,
    falloff_power=0.0,
    use_max_dist=False,
    dist_max=2.5,
):
    bpy.ops.object.effector_add(type=kind, location=loc, rotation=rot)
    eff = bpy.context.active_object
    eff.field.strength = strength
    eff.field.size = size
    eff.field.flow = flow
    if falloff_power > 0.0:
        eff.field.falloff_type = "SPHERE"
        eff.field.falloff_power = falloff_power
    if use_max_dist:
        eff.field.use_max_distance = True
        eff.field.distance_max = dist_max
    return eff


def _key_prop(obj_or_struct, prop: str, keys: List[Tuple[int, float]]) -> None:
    for frame, val in keys:
        setattr(obj_or_struct, prop, val)
        obj_or_struct.keyframe_insert(data_path=prop, frame=frame)


def _grab_upres_density(dom) -> np.ndarray:
    """Read Mantaflow density grid handling wavelet noise upres (`noise_scale > 1`)."""
    deps = bpy.context.evaluated_depsgraph_get()
    dse = dom.evaluated_get(deps).modifiers["Fluid"].domain_settings
    nx, ny, nz = tuple(dse.domain_resolution)
    arr = np.array(dse.density_grid, dtype=np.float32)
    base_n = nx * ny * nz
    s = max(1, int(round((arr.size / float(max(base_n, 1))) ** (1.0 / 3.0))))
    if s * s * s * base_n != arr.size:
        raise RuntimeError(f"Unexpected Mantaflow density_grid size {arr.size} vs base {nx}x{ny}x{nz}")
    return arr.reshape((nz * s, ny * s, nx * s))


def _bake_and_render_mantaflow(
    name: str,
    dom,
    scale_xyz: Tuple[float, float, float],
    render_params: Dict,
    meta: Dict,
    out_dir: Path,
    warmup: int,
    target: int,
    overlap: int = 0,
    cell: int = 256,
    grid: int = 8,
    scroll_step: float = 0.9,
) -> Dict:
    """Step Mantaflow, shape ragged densities, optionally crossfade loop (with continuous noise), and render atlas."""
    t0 = time.time()
    aspect = _aspect_from_scale(scale_xyz)
    n_expected = grid * grid
    assert target == n_expected
    total = warmup + target + overlap

    atlas_c = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)

    head_vols: List[Tuple[np.ndarray, float]] = []
    tail_vols: List[Tuple[np.ndarray, float]] = []
    upres_shape = None
    alpha_stats = []
    t_bake_acc = 0.0
    t_ren_acc = 0.0

    for f in range(1, total + 1):
        tb = time.time()
        bpy.context.scene.frame_set(f)
        if f <= warmup:
            t_bake_acc += time.time() - tb
            continue
        k = f - warmup - 1  # 0 .. target + overlap - 1
        raw = _grab_upres_density(dom)
        if upres_shape is None:
            upres_shape = (raw.shape[2], raw.shape[1], raw.shape[0])
            print(f"  [{name}] upres grid {upres_shape[0]}x{upres_shape[1]}x{upres_shape[2]} (aspect {aspect[0]:.2f}:{aspect[1]:.2f}:{aspect[2]:.2f})", flush=True)
        t_bake_acc += time.time() - tb

        tr = time.time()
        phase = k * scroll_step
        ft = k / float(max(target - 1, 1))
        shaped = shape_volume_ragged(raw, aspect, render_params, phase, min(ft, 1.0))

        if overlap > 0 and k < overlap:
            # Buffer head frames so tail blends into head seamlessly at loop wrap
            head_vols.append((shaped, phase))
            t_ren_acc += time.time() - tr
            continue
        if overlap > 0 and k >= target:
            tail_vols.append((shaped, phase))
            t_ren_acc += time.time() - tr
            continue

        # Render non-overlapped frame immediately (minimal RAM!)
        c_cell, n_cell = raymarch_volume_frame(shaped, aspect, cell, render_params, phase)
        row, col = k // grid, k % grid
        y0, x0 = row * cell, col * cell
        atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
        atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell
        alpha_stats.append((k, float(c_cell[..., 3].mean()), float((c_cell[..., 3] > 0.08).mean())))
        t_ren_acc += time.time() - tr
        if (k + 1) % 16 == 0:
            print(f"  [{name}] frame {k + 1}/{target} (bake {t_bake_acc:.1f}s, render {t_ren_acc:.1f}s)", flush=True)

    # Blend tail into head over `overlap` frames and render frames 0..overlap-1
    if overlap > 0:
        tr = time.time()
        assert len(head_vols) == overlap and len(tail_vols) == overlap
        for i in range(overlap):
            t = (i + 1) / float(overlap + 1)
            w = t * t * (3.0 - 2.0 * t)
            d_head, ph_head = head_vols[i]
            d_tail, ph_tail = tail_vols[i]
            d_blend = d_tail * (1.0 - w) + d_head * w
            # Blend subtle micro-detail phase continuously across the wrap
            ph_use = ph_head if w >= 0.5 else ph_tail
            c_cell, n_cell = raymarch_volume_frame(d_blend, aspect, cell, render_params, ph_use)
            row, col = i // grid, i % grid
            y0, x0 = row * cell, col * cell
            atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
            atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell
            alpha_stats.append((i, float(c_cell[..., 3].mean()), float((c_cell[..., 3] > 0.08).mean())))
        t_ren_acc += time.time() - tr

    c_path = out_dir / f"{name}.png"
    n_path = out_dir / f"{name}_N.png"
    save_rgba_png(c_path, np.clip(atlas_c * 255.0 + 0.5, 0, 255).astype(np.uint8))
    save_rgba_png(n_path, np.clip(atlas_n * 255.0 + 0.5, 0, 255).astype(np.uint8))

    alpha_stats.sort(key=lambda t: t[0])
    cov_picks = {idx: f"meanA={ma:.3f}/cov={cv:.2f}" for idx, ma, cv in alpha_stats if idx in (0, 12, 32, 51, 63)}
    dt = time.time() - t0
    print(f"[DONE] {name}: total {dt:.1f}s (bake {t_bake_acc:.1f}s + render {t_ren_acc:.1f}s) {cov_picks}", flush=True)

    meta_out = dict(meta)
    if upres_shape is not None:
        meta_out["sim_source"] = meta_out["sim_source"].replace("{RES}", f"{upres_shape[0]}x{upres_shape[1]}x{upres_shape[2]}")
    return dict(
        name=name,
        file=c_path.name,
        normal_file=n_path.name,
        rows=grid,
        cols=grid,
        frames=n_expected,
        resolution=grid * cell,
        cell_size=cell,
        emissive_mask_in_normal_alpha=True,
        **meta_out,
    )


# ---------------------------------------------------------------------------
# Procedural 3D Volumetric Radial Dust Skirt (`Dust_Burst_Tan`)
# ---------------------------------------------------------------------------

def generate_dust_burst_tan(out_dir: Path, cell: int = 256, grid: int = 8) -> Dict:
    """Top-down asymmetric radial dust burst with jagged debris-fed spikes, billowing dust veil, and wispy lobes (NOT a donut)."""
    t0 = time.time()
    nx, ny, nz = 128, 128, 28
    aspect = (1.0, 1.0, 0.24)
    hx, hy, hz = aspect
    rng = np.random.default_rng(4049)

    x = np.linspace(-hx, hx, nx, dtype=np.float32)
    y = np.linspace(-hy, hy, ny, dtype=np.float32)
    z = np.linspace(-hz, hz, nz, dtype=np.float32)
    yy, xx = np.meshgrid(y, x, indexing="ij")

    # 22 asymmetric ballistic spikes / debris-fed dust jets shooting out at varied speeds & angles
    n_jets = 22
    base_ang = np.linspace(0.0, 2.0 * math.pi, n_jets, endpoint=False)
    jet_ang = base_ang + rng.uniform(-0.20, 0.20, n_jets)
    jet_speed = rng.uniform(0.48, 1.12, n_jets)
    dom_idx = rng.choice(n_jets, size=5, replace=False)
    jet_speed[dom_idx] = rng.uniform(1.02, 1.24, 5)
    jet_width = rng.uniform(0.042, 0.125, n_jets)
    jet_curl = rng.uniform(-0.18, 0.18, n_jets)
    jet_weight = rng.uniform(0.55, 1.20, n_jets)
    jet_weight[dom_idx] = rng.uniform(1.05, 1.40, 5)
    jet_delay = rng.uniform(0.0, 0.06, n_jets)

    # 10 wider billowing ground-hugging dust lobes forming a cohesive ragged skirt between spikes
    n_lobes = 10
    lobe_ang = np.linspace(0.0, 2.0 * math.pi, n_lobes, endpoint=False) + rng.uniform(-0.26, 0.26, n_lobes)
    lobe_speed = rng.uniform(0.46, 0.84, n_lobes)
    lobe_width = rng.uniform(0.26, 0.48, n_lobes)
    lobe_weight = rng.uniform(0.75, 1.18, n_lobes)

    nres = BILLOW_NOISE.shape[0]
    ux_b = (xx + hx) * (nres * 0.5)
    uy_b = (yy + hy) * (nres * 0.5)

    render_params = dict(
        view="top", zoom=1.02, x_offset=0.0, z_offset=0.0,
        steps=22, max_step_w=0.025, shadow_steps=6, shadow_ds=0.075,
        sun_dir=(0.55, -0.45, 0.70),
        sigma_ext=10.0,
        smoke_lit=(0.73, 0.62, 0.46),
        smoke_shadow=(0.17, 0.135, 0.095),
        ambient=(0.35, 0.34, 0.31),
        sun_col=(1.32, 1.18, 0.98),
        hg_g=0.22,
        micro_detail_amp=0.16,
        micro_detail_freq=2.6,
        noise_scroll_xyz=(0.35, 0.20, 0.55),
        shoulder=0.25,
    )

    n_expected = grid * grid
    atlas_c = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    alpha_stats = []

    z_norm = (z + hz) / (2.0 * hz)

    for k in range(n_expected):
        ft = k / float(n_expected - 1)
        exp_t = 1.0 - math.pow(1.0 - min(ft * 1.10, 0.999), 2.40)
        drift_x = 0.05 * ft
        drift_y = -0.02 * ft

        # Restrained domain warp so spikes read crisp & ballistic (not wormy)
        sc = 1.0 + 10.0 * ft
        wx = sample_periodic_trilinear(BILLOW_NOISE, ux_b * 1.40 - sc * 0.4, uy_b * 1.40, np.full_like(ux_b, sc * 0.6)) - 0.5
        wy = sample_periodic_trilinear(WISP_NOISE, ux_b * 1.75, uy_b * 1.75 - sc * 0.35, np.full_like(ux_b, sc * 0.8 + 21.0)) - 0.5
        warp_mag = 0.035 + 0.085 * ft
        px = xx - drift_x + wx * warp_mag
        py = yy - drift_y + wy * warp_mag

        r = np.sqrt(px * px + py * py) + 1e-5
        ang = np.arctan2(py, px)

        rad_n = sample_periodic_trilinear(
            WISP_NOISE,
            np.cos(ang) * 16.0 + 32.0,
            np.sin(ang) * 16.0 + 32.0,
            r * 44.0 - ft * 16.0,
        )
        turb_n = sample_periodic_trilinear(
            BILLOW_NOISE,
            (px + hx) * nres * 1.20,
            (py + hy) * nres * 1.20,
            np.full_like(px, ft * 14.0 + 7.0),
        )
        wisp_n = sample_periodic_trilinear(
            WISP_NOISE,
            (px + hx) * nres * 1.95,
            (py + hy) * nres * 1.95,
            np.full_like(px, ft * 18.0 + 39.0),
        )

        # 1. Sharp radial debris-fed spikes & finger streaks (larger starting radius so frame 0 reads!)
        field_2d = np.zeros((ny, nx), dtype=np.float32)
        height_2d = np.full((ny, nx), 0.25, dtype=np.float32)
        for j in range(n_jets):
            jt = max(0.0, ft - jet_delay[j]) / max(1.0 - jet_delay[j], 1e-4)
            j_exp = 1.0 - math.pow(1.0 - min(jt * 1.15, 0.999), 2.55)
            head_r = 0.24 + 0.72 * jet_speed[j] * j_exp
            cur_ang = jet_ang[j] + jet_curl[j] * (r / max(head_r, 0.18)) * (0.35 + 0.65 * ft)
            da = np.arctan2(np.sin(ang - cur_ang), np.cos(ang - cur_ang))
            w_eff = jet_width[j] * (0.68 + 1.25 * (1.0 - np.clip(r / max(head_r, 0.14), 0.0, 1.0)))
            ang_mask = np.exp(-0.5 * (da / np.maximum(w_eff, 0.02)) ** 2)
            # Extend streak fully to core early; only soften core slightly late
            tail_start = max(0.0, head_r * (0.18 * smoothstep(0.25, 0.95, np.float32(ft))))
            rad_front = 1.0 - smoothstep(head_r * 0.62, head_r, r)
            rad_back = smoothstep(tail_start * 0.3, tail_start + 0.06, r) if tail_start > 0.01 else 1.0
            head_bump = 0.60 + 0.85 * np.exp(-0.5 * ((r - head_r * 0.78) / max(0.11 + 0.10 * ft, 0.08)) ** 2)
            contrib = jet_weight[j] * ang_mask * rad_front * rad_back * head_bump
            field_2d = np.maximum(field_2d, contrib * 0.85) + contrib * 0.24
            height_2d = np.maximum(height_2d, np.clip(contrib * 0.75, 0.0, 1.0))

        # 2. Billowing wider dust lobes bridging spikes into a cohesive ragged skirt
        for l in range(n_lobes):
            l_head = 0.20 + 0.64 * lobe_speed[l] * exp_t
            da = np.arctan2(np.sin(ang - lobe_ang[l]), np.cos(ang - lobe_ang[l]))
            ang_mask = np.exp(-0.5 * (da / lobe_width[l]) ** 2)
            rad_mask = (1.0 - smoothstep(l_head * 0.45, l_head, r)) * (smoothstep(0.0, 0.14 * ft, r) if ft > 0.28 else 1.0)
            c_l = lobe_weight[l] * ang_mask * rad_mask * (0.48 + 0.64 * turb_n)
            field_2d += c_l * 0.82
            height_2d = np.maximum(height_2d, np.clip(c_l * 0.85, 0.0, 1.0))

        # 3. Translucent radial ground-haze veil connecting the spikes (avoids isolated starfish look!)
        veil_r = 0.28 + 0.60 * exp_t
        veil = (1.0 - smoothstep(veil_r * 0.28, veil_r, r)) * (0.28 + 0.58 * turb_n * (0.45 + 0.55 * rad_n))
        veil *= float(0.48 * (1.0 - 0.55 * smoothstep(0.30, 0.98, np.float32(ft))))
        field_2d += veil

        # 4. Solid turbulent blast core at t=0..0.35, thinning unevenly as blast expands (NO pinprick hole!)
        core_r = 0.22 + 0.34 * exp_t
        core_fade = (1.0 - smoothstep(core_r * 0.28, core_r, r)) * float(1.0 - 0.72 * smoothstep(0.18, 0.82, np.float32(ft)))
        core_patch = core_fade * (0.72 + 0.70 * turb_n * (0.65 + 0.35 * wisp_n))
        field_2d += core_patch
        height_2d = np.maximum(height_2d, np.clip(core_patch * 0.82, 0.0, 1.0))

        striate = 0.48 + 0.90 * rad_n
        erode = (0.10 + 0.48 * ft) * (1.0 - wisp_n * 0.92)
        field_2d = np.maximum(0.0, field_2d * striate - erode)

        edge_jit = (turb_n - 0.5) * 0.14
        outer_mask = 1.0 - smoothstep(0.76 + edge_jit, 0.97, np.maximum(np.abs(xx), np.abs(yy)))
        field_2d *= outer_mask

        fade_env = 1.0 - smoothstep(0.36, 0.99, np.full_like(field_2d, ft))
        early_punch = 1.40 - 0.40 * smoothstep(0.0, 0.20, np.full_like(field_2d, ft))
        field_2d = np.maximum(0.0, field_2d * fade_env * early_punch - (1.0 - fade_env) * 0.12 * (1.0 - turb_n))

        h_profile = np.clip(height_2d * (0.48 + 0.68 * turb_n) * (1.0 - 0.26 * r), 0.16, 1.0)
        z_shape = (1.0 - smoothstep(h_profile * 0.22, h_profile, z_norm[:, None, None])) * smoothstep(0.0, 0.08, z_norm[:, None, None])
        vol = (field_2d[None, :, :] * z_shape * (0.80 + 0.40 * turb_n[None, :, :])).astype(np.float32)

        c_cell, n_cell = raymarch_volume_frame(vol, aspect, cell, render_params, ft * 12.0)
        row, col = k // grid, k % grid
        y0, x0 = row * cell, col * cell
        atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
        atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell
        alpha_stats.append((k, float(c_cell[..., 3].mean()), float((c_cell[..., 3] > 0.08).mean())))
        if (k + 1) % 16 == 0:
            print(f"  [Dust_Burst_Tan] rendered {k + 1}/{n_expected} ({time.time() - t0:.1f}s)", flush=True)

    c_path = out_dir / "Dust_Burst_Tan.png"
    n_path = out_dir / "Dust_Burst_Tan_N.png"
    save_rgba_png(c_path, np.clip(atlas_c * 255.0 + 0.5, 0, 255).astype(np.uint8))
    save_rgba_png(n_path, np.clip(atlas_n * 255.0 + 0.5, 0, 255).astype(np.uint8))
    cov_picks = {idx: f"meanA={ma:.3f}/cov={cv:.2f}" for idx, ma, cv in alpha_stats if idx in (0, 12, 32, 51, 63)}
    print(f"[DONE] Dust_Burst_Tan: total {time.time() - t0:.1f}s {cov_picks}", flush=True)

    return dict(
        name="Dust_Burst_Tan",
        file=c_path.name,
        normal_file=n_path.name,
        rows=grid,
        cols=grid,
        frames=n_expected,
        resolution=grid * cell,
        cell_size=cell,
        emissive_mask_in_normal_alpha=True,
        fps=36.0,
        duration_sec=1.78,
        loop=False,
        is_ground_aligned=True,
        sim_source="Procedural 3D 128x128x28 radial debris-jet skirt (curl-warped)",
    )


# ---------------------------------------------------------------------------
# Seamless Periodic 3D Curl-Advected Looping Plumes (zero box edges, zero dips!)
# ---------------------------------------------------------------------------

def _render_procedural_atlas(
    name: str,
    build_frame_fn,
    aspect: Tuple[float, float, float],
    render_params: Dict,
    meta: Dict,
    out_dir: Path,
    cell: int = 256,
    grid: int = 8,
) -> Dict:
    t0 = time.time()
    n_expected = grid * grid
    atlas_c = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    alpha_stats = []
    first_a = None
    last_a = None

    for k in range(n_expected):
        ft = k / float(n_expected)  # [0, 1) periodic loop phase!
        dens = build_frame_fn(ft)
        c_cell, n_cell = raymarch_volume_frame(dens, aspect, cell, render_params, ft * 16.0)
        if k == 0:
            first_a = c_cell[..., 3].copy()
        elif k == n_expected - 1:
            last_a = c_cell[..., 3].copy()
        row, col = k // grid, k % grid
        y0, x0 = row * cell, col * cell
        atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
        atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell
        alpha_stats.append((k, float(c_cell[..., 3].mean()), float((c_cell[..., 3] > 0.08).mean())))
        if (k + 1) % 16 == 0:
            print(f"  [{name}] rendered {k + 1}/{n_expected} ({time.time() - t0:.1f}s)", flush=True)

    c_path = out_dir / f"{name}.png"
    n_path = out_dir / f"{name}_N.png"
    save_rgba_png(c_path, np.clip(atlas_c * 255.0 + 0.5, 0, 255).astype(np.uint8))
    save_rgba_png(n_path, np.clip(atlas_n * 255.0 + 0.5, 0, 255).astype(np.uint8))
    seam_mad = float(np.abs(last_a - first_a).mean()) if (first_a is not None and last_a is not None) else -1.0
    cov_picks = {idx: f"meanA={ma:.3f}/cov={cv:.2f}" for idx, ma, cv in alpha_stats if idx in (0, 12, 32, 51, 63)}
    print(f"[DONE] {name}: total {time.time() - t0:.1f}s seamMAD={seam_mad:.4f} {cov_picks}", flush=True)

    return dict(
        name=name,
        file=c_path.name,
        normal_file=n_path.name,
        rows=grid,
        cols=grid,
        frames=n_expected,
        resolution=grid * cell,
        cell_size=cell,
        emissive_mask_in_normal_alpha=True,
        **meta,
    )


def run_smoke_column_dark(out_dir: Path, cell: int) -> Dict:
    """Tall, ragged, wind-sheared dark battlefield smoke column matching ref5 (seamless periodic 3D curl advection)."""
    nx, ny, nz = 80, 64, 128
    aspect = (0.76, 0.58, 1.00)
    hx, hy, hz = aspect
    x = np.linspace(-hx, hx, nx, dtype=np.float32)[None, None, :]
    y = np.linspace(-hy, hy, ny, dtype=np.float32)[None, :, None]
    z = np.linspace(-hz, hz, nz, dtype=np.float32)[:, None, None]
    h_frac = np.clip((z + hz) / (2.0 * hz), 0.0, 1.0)
    nres = float(BILLOW_NOISE.shape[0])

    ux0 = (x + hx) * (nres * 0.64)
    uy0 = (y + hy) * (nres * 0.64)
    uz0 = (z + hz) * (nres * 0.58)
    # Wind-sheared rising spine leaning ~18 deg rightward (+X) with height
    cx_base = -0.18 + 0.32 * (h_frac ** 1.25)
    # Broader rugged base (no smooth thin broccoli stem!) tapering/billowing unevenly upward
    r_base = 0.215 + 0.135 * smoothstep(0.06, 0.68, h_frac) + 0.04 * (h_frac ** 2.0)

    def build_frame(ft: float) -> np.ndarray:
        ph = 2.0 * math.pi * ft
        meander_x = 0.065 * np.sin(h_frac * 5.8 - ph * 2.0) + 0.042 * np.cos(h_frac * 9.6 - ph * 3.0)
        meander_y = 0.045 * np.cos(h_frac * 4.8 - ph * 2.0)
        # Strong curl displacement even near the base so column breaks into ragged stacked billows immediately
        w_amp = 0.135 + 0.165 * (h_frac ** 1.05)
        sc_z = nres * ft  # exact 1-tile upward scroll per loop cycle!
        wx = sample_periodic_trilinear(WARP_NOISE[..., 0], ux0 * 1.02, uy0 * 1.02, uz0 * 0.92 - sc_z)
        wy = sample_periodic_trilinear(WARP_NOISE[..., 1], ux0 * 1.02, uy0 * 1.02, uz0 * 0.92 - sc_z)
        wz = sample_periodic_trilinear(WARP_NOISE[..., 2], ux0 * 1.02, uy0 * 1.02, uz0 * 0.92 - sc_z)
        dx = (x - (cx_base + meander_x)) + wx * w_amp
        dy = (y - meander_y) + wy * w_amp
        dist = np.sqrt((dx / (r_base * (1.0 + 0.16 * h_frac))) ** 2 + (dy / (r_base * 0.94)) ** 2)

        nb = sample_periodic_trilinear(
            BILLOW_NOISE,
            ux0 * 1.55 + wx * 12.0,
            uy0 * 1.55 + wy * 12.0,
            uz0 * 1.15 - sc_z + wz * 10.0,
        )
        nw = sample_periodic_trilinear(
            WISP_NOISE,
            ux0 * 2.65 + (nb - 0.5) * 16.0,
            uy0 * 2.65,
            uz0 * 1.70 - sc_z * 2.0 + (nb - 0.5) * 12.0,
        )
        nf = sample_periodic_trilinear(
            WISP_NOISE,
            ux0 * 2.95 + wx * 14.0,
            uy0 * 2.95,
            uz0 * 1.05 - sc_z,
        )
        wisps = 0.54 * nw + 0.46 * nf

        # Jagged side billows bursting asymmetrically out of the rising spine
        r_jit = 0.40 + 1.08 * nb + 0.44 * (wisps - 0.5)
        shape = 1.0 - smoothstep(0.28 * r_jit, 1.06 * r_jit, dist)

        # Keep lower/mid spine darker & denser, chew deeper translucent gaps along outer flanks & upper wisps
        core = (1.0 - smoothstep(0.0, 0.52, dist)) * (1.0 - 0.35 * h_frac)
        erode = (0.46 + 0.38 * h_frac) * (1.0 - wisps) * (1.0 - 0.52 * core)
        dens = np.maximum(0.0, shape * (0.76 + 0.98 * nb) - erode)

        # Asymmetric rising tall wispy crown (zero flat brush top!)
        top_asym = 0.14 * np.sin((x + 0.3) * 5.2 + ph * 2.0) + 0.24 * (wisps - 0.45) + 0.16 * (nb - 0.5)
        top_cut = 1.0 - smoothstep(0.54 + top_asym, 0.94 + 0.08 * (wisps - 0.5), h_frac)
        # Ragged billowing base (zero flat horizontal floor line!)
        bot_cut = smoothstep(0.02 + 0.12 * (1.0 - nb), 0.22, h_frac)
        puff = 0.74 + 0.46 * np.sin(h_frac * 6.283 * 2.0 - ph * 2.0 + nb * 3.4)
        dens *= puff * (1.32 - 0.38 * h_frac) * top_cut * bot_cut

        # Strict soft zero margin on left/right/top/bottom walls
        safe_x = smoothstep(0.0, 0.14 * hx, hx - np.abs(x))
        safe_z = smoothstep(0.0, 0.04, h_frac) * smoothstep(0.0, 0.06, 1.0 - h_frac)
        dens *= safe_x * safe_z
        return np.where(dens > 0.015, dens * 2.05, 0.0).astype(np.float32)

    render_params = dict(
        view="side", zoom=0.98, x_offset=0.0, z_offset=-0.01,
        steps=44, max_step_w=0.032, shadow_steps=6, shadow_ds=0.09,
        sun_dir=(0.55, -0.45, 0.70),
        sigma_ext=13.5,
        smoke_lit=(0.27, 0.23, 0.20), smoke_shadow=(0.024, 0.022, 0.024),
        ambient=(0.16, 0.18, 0.21), sun_col=(1.26, 1.14, 0.97),
        hg_g=0.28, micro_detail_amp=0.0, micro_detail_freq=2.5,
        noise_scroll_xyz=(0.0, 0.0, 1.0),
        shoulder=0.28,
    )
    meta = dict(fps=20.0, duration_sec=3.2, loop=True, is_ground_aligned=False, sim_source="Procedural 3D 80x64x128 curl-advected column (seamless)")
    return _render_procedural_atlas("Smoke_Column_Dark", build_frame, aspect, render_params, meta, out_dir, cell=cell)


def run_dust_trail_tan(out_dir: Path, cell: int) -> Dict:
    """Low-hanging, elongated, windswept desert dust billows matching ref5/ref3 (seamless periodic 3D curl advection)."""
    nx, ny, nz = 112, 54, 60
    aspect = (1.00, 0.48, 0.54)
    hx, hy, hz = aspect
    x = np.linspace(-hx, hx, nx, dtype=np.float32)[None, None, :]
    y = np.linspace(-hy, hy, ny, dtype=np.float32)[None, :, None]
    z = np.linspace(-hz, hz, nz, dtype=np.float32)[:, None, None]
    u_frac = np.clip((x + hx) / (2.0 * hx), 0.0, 1.0)
    v_frac = np.clip((z + hz) / (2.0 * hz), 0.0, 1.0)
    nres = float(BILLOW_NOISE.shape[0])

    ux0 = (x + hx) * (nres * 0.58)
    uy0 = (y + hy) * (nres * 0.65)
    uz0 = (z + hz) * (nres * 0.68)

    # 3 staggered billowing low-dust banks rolling left->right (avoids single smeared sausage!)
    banks = [
        (-0.34, 0.02, -0.14, 0.24, 0.16, 0.22, 0.0),
        (0.02, -0.04, -0.06, 0.28, 0.19, 0.24, 2.1),
        (0.38, 0.04, 0.02, 0.26, 0.18, 0.22, 4.2),
    ]

    def build_frame(ft: float) -> np.ndarray:
        ph = 2.0 * math.pi * ft
        sc_x = nres * ft  # Exact 1-tile horizontal drift per loop!
        wx = sample_periodic_trilinear(WARP_NOISE[..., 0], ux0 * 0.95 - sc_x, uy0 * 0.95, uz0 * 0.95)
        wy = sample_periodic_trilinear(WARP_NOISE[..., 1], ux0 * 0.95 - sc_x, uy0 * 0.95, uz0 * 0.95)
        wz = sample_periodic_trilinear(WARP_NOISE[..., 2], ux0 * 0.95 - sc_x, uy0 * 0.95, uz0 * 0.95)

        # Crisp billowing turbulence + moderate horizontal wind shear (no blurry smear streaks!)
        nb = sample_periodic_trilinear(BILLOW_NOISE, ux0 * 1.55 - sc_x + wx * 12.0, uy0 * 1.55 + wy * 10.0, uz0 * 1.65 + wz * 10.0)
        nw = sample_periodic_trilinear(WISP_NOISE, ux0 * 1.85 - sc_x * 2.0 + (nb - 0.5) * 14.0, uy0 * 2.05, uz0 * 2.10 + (nb - 0.5) * 10.0)

        w_amp = 0.09 + 0.13 * u_frac
        field = np.zeros((nz, ny, nx), dtype=np.float32)
        for bx, by, bz, rx_b, rz_b, ry_b, phase_off in banks:
            # Subtle travelling lift/swell along each bank
            cx_b = bx + 0.05 * np.sin(ph * 2.0 + phase_off)
            cz_b = bz + 0.045 * np.sin(u_frac * 6.283 * 1.5 - ph * 2.0 + phase_off)
            dx = (x - cx_b) + wx * w_amp
            dy = (y - by) + wy * w_amp
            dz = (z - cz_b) + wz * w_amp * 0.9
            dist = np.sqrt((dx / rx_b) ** 2 + (dy / ry_b) ** 2 + (dz / rz_b) ** 2)
            r_jit = 0.44 + 1.05 * nb + 0.40 * (nw - 0.5)
            p = 1.0 - smoothstep(0.28 * r_jit, 1.08 * r_jit, dist)
            field = np.maximum(field, p)

        # Add low connecting haze bridge so banks read as a drifting desert wake with gaps
        bridge_d = np.sqrt(((z - (-0.12 + 0.16 * u_frac) + wz * 0.10) / 0.19) ** 2 + ((y + wy * 0.10) / 0.24) ** 2)
        bridge = (1.0 - smoothstep(0.25, 1.05, bridge_d)) * (0.35 + 0.65 * nb) * 0.62
        field = np.maximum(field, bridge)

        erode = (0.38 + 0.28 * u_frac) * (1.0 - nw)
        dens = np.maximum(0.0, field * (0.68 + 0.95 * nb) - erode)

        # Heavily noise-modulated margins (zero flat edges or horizontal motion-blur bars)
        left_cut = smoothstep(0.05 + 0.12 * (1.0 - nb), 0.24, u_frac)
        right_cut = 1.0 - smoothstep(0.58 - 0.18 * (1.0 - nw), 0.94, u_frac)
        bot_cut = smoothstep(0.06 + 0.15 * (1.0 - nb), 0.30, v_frac)
        top_cut = 1.0 - smoothstep(0.54 - 0.20 * (1.0 - nw), 0.92, v_frac)
        dens *= left_cut * right_cut * bot_cut * top_cut
        safe_x = smoothstep(0.0, 0.08 * hx, hx - np.abs(x))
        dens *= safe_x
        return np.where(dens > 0.014, dens * 1.48, 0.0).astype(np.float32)

    render_params = dict(
        view="side", zoom=0.98, x_offset=0.0, z_offset=-0.02,
        steps=36, max_step_w=0.032, shadow_steps=5, shadow_ds=0.09,
        sun_dir=(0.55, -0.45, 0.70),
        sigma_ext=5.4,
        smoke_lit=(0.74, 0.63, 0.47), smoke_shadow=(0.24, 0.19, 0.135),
        ambient=(0.38, 0.36, 0.33), sun_col=(1.28, 1.18, 0.98),
        hg_g=0.30, micro_detail_amp=0.0, micro_detail_freq=2.4,
        noise_scroll_xyz=(1.0, 0.0, 0.0),
        shoulder=0.22,
    )
    meta = dict(fps=20.0, duration_sec=3.2, loop=True, is_ground_aligned=False, sim_source="Procedural 3D 112x54x60 curl-advected dust drift (seamless)")
    return _render_procedural_atlas("Dust_Trail_Tan", build_frame, aspect, render_params, meta, out_dir, cell=cell)


def run_smoke_screen_white(out_dir: Path, cell: int) -> Dict:
    """Ragged multi-canister billowing smoke-screen bank with torn asymmetric peaks and open valleys (seamless periodic 3D curl advection)."""
    nx, ny, nz = 96, 68, 92
    aspect = (1.00, 0.70, 0.96)
    hx, hy, hz = aspect
    x = np.linspace(-hx, hx, nx, dtype=np.float32)[None, None, :]
    y = np.linspace(-hy, hy, ny, dtype=np.float32)[None, :, None]
    z = np.linspace(-hz, hz, nz, dtype=np.float32)[:, None, None]
    h_frac = np.clip((z + hz) / (2.0 * hz), 0.0, 1.0)
    nres = float(BILLOW_NOISE.shape[0])

    ux0 = (x + hx) * (nres * 0.60)
    uy0 = (y + hy) * (nres * 0.60)
    uz0 = (z + hz) * (nres * 0.58)

    # Strongly asymmetric heights & tighter widths so the bank NEVER forms a square block!
    plumes = [
        (-0.38, 0.04, 0.17, 0.17, 0.70, 0.0),
        (-0.04, -0.05, 0.21, 0.22, 0.96, 2.1),
        (0.28, 0.06, 0.16, 0.15, 0.54, 4.2),
    ]

    def build_frame(ft: float) -> np.ndarray:
        ph = 2.0 * math.pi * ft
        sc_z = nres * ft
        wx = sample_periodic_trilinear(WARP_NOISE[..., 0], ux0 * 0.98, uy0 * 0.98, uz0 * 0.90 - sc_z)
        wy = sample_periodic_trilinear(WARP_NOISE[..., 1], ux0 * 0.98, uy0 * 0.98, uz0 * 0.90 - sc_z)
        wz = sample_periodic_trilinear(WARP_NOISE[..., 2], ux0 * 0.98, uy0 * 0.98, uz0 * 0.90 - sc_z)

        nb = sample_periodic_trilinear(BILLOW_NOISE, ux0 * 1.48 + wx * 12.0, uy0 * 1.48 + wy * 12.0, uz0 * 1.32 - sc_z + wz * 10.0)
        nw = sample_periodic_trilinear(WISP_NOISE, ux0 * 2.40 + (nb - 0.5) * 14.0, uy0 * 2.40, uz0 * 1.90 - sc_z * 2.0 + (nb - 0.5) * 10.0)

        field = np.zeros((nz, ny, nx), dtype=np.float32)
        w_amp = 0.11 + 0.19 * (h_frac ** 1.05)
        for bx, by, rb, rt, h_max, phase_off in plumes:
            cx_p = bx + 0.22 * (h_frac ** 1.25) + 0.055 * np.sin(h_frac * 5.6 - ph * 2.0 + phase_off)
            cy_p = by + 0.04 * np.cos(h_frac * 4.6 - ph * 2.0 + phase_off)
            r_p = rb + rt * smoothstep(0.05, 0.72, h_frac)
            dx = (x - cx_p) + wx * w_amp
            dy = (y - cy_p) + wy * w_amp
            dist = np.sqrt((dx / r_p) ** 2 + (dy / (r_p * 0.92)) ** 2)
            r_jit = 0.42 + 1.02 * nb + 0.36 * (nw - 0.5)
            p_shape = 1.0 - smoothstep(0.28 * r_jit, 1.05 * r_jit, dist)
            p_top = 1.0 - smoothstep(h_max * 0.48 - 0.18 * (1.0 - nw), h_max * 0.98, h_frac)
            p_bot = smoothstep(0.05 + 0.14 * (1.0 - nb), 0.26, h_frac)
            field = np.maximum(field, p_shape * p_top * p_bot)

        erode = (0.42 + 0.38 * h_frac) * (1.0 - nw)
        dens = np.maximum(0.0, field * (0.72 + 1.02 * nb) - erode)
        puff = 0.78 + 0.40 * np.sin(h_frac * 6.283 * 1.5 - ph * 2.0 + nb * 2.8)
        dens *= puff
        safe_x = smoothstep(0.0, 0.16 * hx, hx - np.abs(x))
        safe_z = smoothstep(0.0, 0.05, h_frac) * smoothstep(0.0, 0.06, 1.0 - h_frac)
        dens *= safe_x * safe_z
        return np.where(dens > 0.015, dens * 1.85, 0.0).astype(np.float32)

    render_params = dict(
        view="side", zoom=0.98, x_offset=0.0, z_offset=-0.02,
        steps=40, max_step_w=0.034, shadow_steps=6, shadow_ds=0.09,
        sun_dir=(0.55, -0.45, 0.70),
        sigma_ext=8.8,
        smoke_lit=(0.81, 0.79, 0.75), smoke_shadow=(0.22, 0.23, 0.26),
        ambient=(0.39, 0.42, 0.47), sun_col=(1.24, 1.19, 1.10),
        hg_g=0.34, micro_detail_amp=0.0, micro_detail_freq=2.5,
        noise_scroll_xyz=(0.0, 0.0, 1.0),
        shoulder=0.24,
    )
    meta = dict(fps=16.0, duration_sec=4.0, loop=True, is_ground_aligned=False, sim_source="Procedural 3D 96x68x92 curl-advected smoke bank (seamless)")
    return _render_procedural_atlas("Smoke_Screen_White", build_frame, aspect, render_params, meta, out_dir, cell=cell)


# ---------------------------------------------------------------------------
# Mantaflow v2 Burst Recipes (Smoke_Puff_Grey + Muzzle_Smoke_White)
# ---------------------------------------------------------------------------

def run_smoke_puff_grey(out_dir: Path, cell: int) -> Dict:
    _reset_scene()
    warmup, target = 7, 64
    total = warmup + target
    scale_xyz = (3.2, 2.6, 3.2)
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=scale_xyz, frame_end=total,
        use_noise=True, noise_scale=2, noise_strength=0.45, noise_pos_scale=1.6, noise_time_anim=0.20,
        alpha=0.02, beta=0.42, vorticity=2.2, time_scale=0.56,
        use_dissolve=True, dissolve_speed=175,
    )
    jets = [
        ((-0.02, 0.00, -0.28), 0.19, (0.9, 0.8, 1.3), (0.12, 0.0, 1.35), 1.70, 201),
        ((0.20, -0.06, -0.22), 0.16, (1.2, 0.7, 0.9), (1.05, -0.22, 0.62), 1.50, 202),
        ((-0.22, 0.06, -0.20), 0.15, (1.1, 0.75, 0.9), (-0.98, 0.20, 0.72), 1.40, 203),
        ((0.06, 0.14, -0.32), 0.14, (0.85, 1.15, 0.8), (0.35, 0.70, 0.50), 1.35, 204),
        ((-0.08, -0.14, -0.18), 0.13, (0.8, 0.9, 1.25), (-0.42, -0.58, 0.82), 1.25, 205),
    ]
    for loc, rad, sc, vcoord, dens, seed in jets:
        obj = _create_irregular_emitter(loc, rad, sc, seed=seed, jaggedness=0.60)
        fs = _add_flow(obj, density=dens, temp=1.3, vel_norm=0.55, vel_coord=vcoord, vel_rand=0.65, surface_dist=0.48)
        _key_prop(fs, "density", [(1, dens), (9, dens * 0.92), (17, 0.30), (24, 0.0)])

    _add_force("WIND", strength=0.06, loc=(0.0, 0.0, 0.3), rot=(0.0, math.pi * 0.5, 0.0), flow=0.0, falloff_power=0.8)
    _add_force("TURBULENCE", strength=0.16, loc=(0.0, 0.0, 0.0), size=0.68, flow=0.05)

    render_params = dict(
        view="side", zoom=0.98, x_offset=0.0, z_offset=-0.02,
        steps=42, max_step_w=0.036, shadow_steps=6, shadow_ds=0.095,
        sun_dir=(0.55, -0.45, 0.70),
        density_scale=2.45, density_gamma=0.86, sigma_ext=11.0,
        warp_amp=0.062, warp_freq=1.00, anchor_bottom_warp=False,
        billow_freq=1.35, wisp_freq=2.05, filament_stretch=(1.25, 1.25, 0.85),
        erode_strength=0.46, erode_late_add=0.22, fade_end_start=0.68,
        margin_x=0.07, margin_y=0.08, margin_top=0.09, margin_bot=0.07, edge_noise_amp=0.30,
        noise_scroll_xyz=(0.24, 0.0, 0.78),
        smoke_lit=(0.43, 0.40, 0.36), smoke_shadow=(0.072, 0.068, 0.066),
        ambient=(0.25, 0.27, 0.30), sun_col=(1.28, 1.18, 1.02),
        hg_g=0.25, micro_detail_amp=0.13, micro_detail_freq=2.4,
        shoulder=0.26,
    )
    meta = dict(fps=24.0, duration_sec=2.67, loop=False, is_ground_aligned=False, sim_source="Mantaflow {RES} upres multi-jet SMOKE")
    return _bake_and_render_mantaflow(
        "Smoke_Puff_Grey", dom, scale_xyz, render_params, meta, out_dir,
        warmup=warmup, target=target, overlap=0, cell=cell, scroll_step=0.55,
    )


def run_muzzle_smoke_white(out_dir: Path, cell: int) -> Dict:
    _reset_scene()
    warmup, target = 6, 64
    total = warmup + target
    scale_xyz = (2.6, 2.2, 3.2)
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=scale_xyz, frame_end=total,
        use_noise=True, noise_scale=2, noise_strength=0.45, noise_pos_scale=1.6, noise_time_anim=0.20,
        alpha=0.0, beta=0.95, vorticity=1.8, time_scale=0.68,
        use_dissolve=True, dissolve_speed=160, border_bottom=True,
    )
    jets = [
        ((0.00, 0.00, -1.12), 0.19, (0.72, 0.68, 1.95), (0.06, 0.0, 3.15), 1.85, 501),
        ((0.18, -0.02, -0.98), 0.13, (1.45, 0.65, 0.72), (1.58, -0.10, 1.15), 1.35, 502),
        ((-0.18, 0.02, -0.98), 0.13, (1.40, 0.65, 0.72), (-1.48, 0.10, 1.18), 1.30, 503),
    ]
    for loc, rad, sc, vcoord, dens, seed in jets:
        obj = _create_irregular_emitter(loc, rad, sc, seed=seed, jaggedness=0.58)
        fs = _add_flow(obj, density=dens, temp=1.4, vel_norm=0.52, vel_coord=vcoord, vel_rand=0.48, surface_dist=0.46)
        _key_prop(fs, "density", [(1, dens), (7, dens * 0.92), (12, 0.28), (17, 0.0)])

    _add_force("TURBULENCE", strength=0.14, loc=(0.0, 0.0, -0.1), size=0.55, flow=0.05)

    render_params = dict(
        view="side", zoom=0.96, x_offset=0.0, z_offset=-0.02,
        steps=42, max_step_w=0.036, shadow_steps=6, shadow_ds=0.095,
        sun_dir=(0.55, -0.45, 0.70),
        density_scale=2.45, density_gamma=0.86, sigma_ext=8.8,
        warp_amp=0.062, warp_freq=1.02, anchor_bottom_warp=True,
        billow_freq=1.40, wisp_freq=2.10, filament_stretch=(1.60, 1.60, 0.65),
        erode_strength=0.46, erode_late_add=0.24, top_shred=0.42, fade_end_start=0.64,
        margin_x=0.07, margin_y=0.08, margin_top=0.10, margin_bot=0.06, edge_noise_amp=0.30,
        noise_scroll_xyz=(0.25, 0.0, 1.35),
        smoke_lit=(0.79, 0.77, 0.73), smoke_shadow=(0.25, 0.25, 0.27),
        ambient=(0.40, 0.42, 0.46), sun_col=(1.22, 1.18, 1.09),
        hg_g=0.30, micro_detail_amp=0.13, micro_detail_freq=2.4,
        shoulder=0.22,
    )
    meta = dict(fps=48.0, duration_sec=1.33, loop=False, is_ground_aligned=False, sim_source="Mantaflow {RES} upres muzzle-brake jet")
    return _bake_and_render_mantaflow(
        "Muzzle_Smoke_White", dom, scale_xyz, render_params, meta, out_dir,
        warmup=warmup, target=target, overlap=0, cell=cell, scroll_step=0.70,
    )


# ---------------------------------------------------------------------------
# Preview sheet & v1-vs-v2 comparison sheet
# ---------------------------------------------------------------------------

def build_preview_sheet(out_dir: Path, manifest_entries: List[Dict], out_name: str = "_preview_sheet_v2.png") -> None:
    """Composite the exact same 4 sample frames [0, 12, 32, 51] as v1 over desert ochre #9a886b."""
    cell = 192
    n_rows = len(manifest_entries)
    sheet = np.zeros((n_rows * cell, 4 * cell, 4), dtype=np.float32)
    bg = np.array([0.60, 0.53, 0.42], dtype=np.float32)
    sheet[..., :3] = bg[None, None, :]
    sheet[..., 3] = 1.0

    for r_idx, entry in enumerate(manifest_entries):
        p = out_dir / entry["file"]
        if not p.exists():
            continue
        arr = load_png_via_blender(p)
        h, w = arr.shape[:2]
        rows, cols = entry["rows"], entry["cols"]
        cw, ch = w // cols, h // rows
        picks = [0, max(1, (rows * cols) // 5), (rows * cols) // 2, min(rows * cols - 1, (rows * cols * 4) // 5)]
        for k, f_idx in enumerate(picks):
            rr, cc = f_idx // cols, f_idx % cols
            sub = arr[rr * ch:(rr + 1) * ch, cc * cw:(cc + 1) * cw]
            yi = np.linspace(0, ch - 1, cell).astype(np.int32)
            xi = np.linspace(0, cw - 1, cell).astype(np.int32)
            sub_r = sub[np.ix_(yi, xi)]
            a = sub_r[..., 3:4]
            comp = sub_r[..., :3] * a + bg[None, None, :] * (1.0 - a)
            sheet[r_idx * cell:(r_idx + 1) * cell, k * cell:(k + 1) * cell, :3] = np.clip(comp, 0.0, 1.0)

    save_rgba_png(out_dir / out_name, np.clip(sheet * 255.0 + 0.5, 0, 255).astype(np.uint8))
    print(f"[DONE] {out_name} ({n_rows}x4)", flush=True)


def build_compare_sheet(v1_dir: Path, v2_dir: Path, names: List[str], out_name: str = "_compare_v1_vs_v2.png") -> None:
    """Side-by-side comparison: left 4 cols = v1, right 4 cols = v2, same frame picks [0, 12, 32, 51]."""
    cell = 160
    gap = 12
    n_rows = len(names)
    W = 8 * cell + gap
    H = n_rows * cell
    sheet = np.zeros((H, W, 4), dtype=np.float32)
    bg = np.array([0.60, 0.53, 0.42], dtype=np.float32)
    sheet[..., :3] = bg[None, None, :]
    sheet[:, 4 * cell:4 * cell + gap, :3] = 0.16
    sheet[..., 3] = 1.0

    picks = [0, 12, 32, 51]
    for r_idx, name in enumerate(names):
        for side_idx, folder in enumerate((v1_dir, v2_dir)):
            p = folder / f"{name}.png"
            if not p.exists():
                continue
            arr = load_png_via_blender(p)
            h, w = arr.shape[:2]
            cw, ch = w // 8, h // 8
            x_base = side_idx * (4 * cell + gap)
            for k, f_idx in enumerate(picks):
                rr, cc = f_idx // 8, f_idx % 8
                sub = arr[rr * ch:(rr + 1) * ch, cc * cw:(cc + 1) * cw]
                yi = np.linspace(0, ch - 1, cell).astype(np.int32)
                xi = np.linspace(0, cw - 1, cell).astype(np.int32)
                sub_r = sub[np.ix_(yi, xi)]
                a = sub_r[..., 3:4]
                comp = sub_r[..., :3] * a + bg[None, None, :] * (1.0 - a)
                sheet[r_idx * cell:(r_idx + 1) * cell, x_base + k * cell:x_base + (k + 1) * cell, :3] = np.clip(comp, 0.0, 1.0)

    save_rgba_png(v2_dir / out_name, np.clip(sheet * 255.0 + 0.5, 0, 255).astype(np.uint8))
    print(f"[DONE] {out_name} (v1 left vs v2 right)", flush=True)


RECIPES = {
    "Smoke_Column_Dark": run_smoke_column_dark,
    "Smoke_Puff_Grey": run_smoke_puff_grey,
    "Dust_Burst_Tan": generate_dust_burst_tan,
    "Dust_Trail_Tan": run_dust_trail_tan,
    "Smoke_Screen_White": run_smoke_screen_white,
    "Muzzle_Smoke_White": run_muzzle_smoke_white,
}


def main() -> None:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only: Optional[List[str]] = None
    out_dir = Path(__file__).resolve().parent / "flipbooks_v2"
    v1_dir = Path(__file__).resolve().parent / "flipbooks"
    cell_size = 256
    i = 0
    while i < len(argv):
        if argv[i] == "--only" and i + 1 < len(argv):
            only = [s.strip() for s in argv[i + 1].split(",") if s.strip()]
            i += 2
        elif argv[i] == "--out" and i + 1 < len(argv):
            out_dir = Path(argv[i + 1])
            i += 2
        elif argv[i] == "--cell" and i + 1 < len(argv):
            cell_size = int(argv[i + 1])
            i += 2
        else:
            i += 1

    out_dir.mkdir(parents=True, exist_ok=True)
    manifest_path = out_dir / "manifest.json"
    existing_map: Dict[str, Dict] = {}
    if manifest_path.exists():
        try:
            old = json.loads(manifest_path.read_text(encoding="utf-8"))
            for e in old.get("flipbooks", []):
                existing_map[e["name"]] = e
        except Exception:
            pass

    t_all = time.time()
    for name, fn in RECIPES.items():
        if only is not None and name not in only:
            continue
        print(f"=== [v2] Generating {name} ===", flush=True)
        entry = fn(out_dir, cell_size)
        existing_map[name] = entry

    ordered = [existing_map[k] for k in RECIPES.keys() if k in existing_map]
    manifest = {
        "schema_version": 1,
        "generator": "Tools/coh_vfx/generate_flipbooks_v2.py (Blender 5.3 Mantaflow noise upres + procedural 3D radial skirt + ragged curl-warped raymarcher)",
        "normal_convention": "DirectX tangent space (R=+X right, G=-Y down, B=+Z toward camera, A=emissive heat mask)",
        "flipbooks": ordered,
    }
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    build_preview_sheet(out_dir, ordered, "_preview_sheet_v2.png")
    build_compare_sheet(v1_dir, out_dir, [e["name"] for e in ordered], "_compare_v1_vs_v2.png")
    print(f"[ALL DONE v2] {len(ordered)} flipbooks in {time.time() - t_all:.1f}s -> {out_dir}", flush=True)


if __name__ == "__main__":
    main()
