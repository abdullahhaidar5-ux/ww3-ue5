"""Generate realistic CoH-MW3-parity combat VFX flipbooks via Blender 5.3 Mantaflow.

Runs inside Blender headless:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P generate_flipbooks.py
Optional filter after `--`:
  ... -P generate_flipbooks.py -- --only Explosion_Fireball,Smoke_Column_Dark --out Tools/coh_vfx/flipbooks

For each fluid effect, this script:
  1. Builds a fresh Mantaflow GAS domain (FIRE/SMOKE) with physically tuned buoyancy,
     vorticity, dissolve speed, wind/force fields, and emitter keyframes.
  2. Steps the simulation cleanly to extract real 3D voxel density/flame grids.
  3. Raymarches each frame with vectorized NumPy:
       - Beer-Lambert extinction + dual-lobe multi-scattering
       - Secondary sun shadow ray + sky occlusion ray
       - Advected 3D billow FBM micro-detail erosion (sharp cauliflower edges)
       - Planckian blackbody emission attenuated by surrounding soot (for fire/explosions)
       - Optical-depth-weighted camera-tangent 3D normal pass + emissive heat mask
  4. Saves 8x8 flipbook atlases (2048x2048 RGBA straight-alpha PNGs with edge RGB bleed)
     plus matching `<Name>_N.png` tangent-normal/emissive-mask atlases.
  5. Writes `Debris_Chunks.png` (1024x1024 4x4 sprite sheet of faceted rock/metal shards
     with `_N.png`) and `manifest.json` describing rows/cols/fps/duration/loop.
"""

from __future__ import annotations

import json
import math
import os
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
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", zlib.crc32(chunk_type + data) & 0xFFFFFFFF)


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


# ---------------------------------------------------------------------------
# 3D Tileable FBM detail volume (for crisp cauliflower micro-detail on voxels)
# ---------------------------------------------------------------------------

def _smooth_periodic_noise(res: int, freq: int, rng: np.random.Generator) -> np.ndarray:
    grid = rng.random((freq, freq, freq), dtype=np.float32)
    coords = np.linspace(0.0, float(freq), res, endpoint=False, dtype=np.float32)
    i0 = np.floor(coords).astype(np.int32) % freq
    i1 = (i0 + 1) % freq
    f = coords - np.floor(coords)
    f = f * f * (3.0 - 2.0 * f)
    # Separable trilinear upsampling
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


def build_detail_noise_volume(res: int = 64, seed: int = 42) -> np.ndarray:
    rng = np.random.default_rng(seed)
    n = np.zeros((res, res, res), dtype=np.float32)
    amp = 0.55
    for freq in (4, 8, 16, 32):
        n += amp * _smooth_periodic_noise(res, min(freq, res // 2), rng)
        amp *= 0.5
    n -= n.min()
    n /= max(float(n.max()), 1e-6)
    # Billowy cloud shape: emphasize rounded puffs with pinched valleys
    billow = 1.0 - np.abs(n * 2.0 - 1.0)
    return (0.45 * n + 0.55 * billow).astype(np.float32)


DETAIL_NOISE = build_detail_noise_volume(64, seed=1337)


# ---------------------------------------------------------------------------
# Color helpers
# ---------------------------------------------------------------------------

def linear_to_srgb(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-7), 1.0 / 2.4) - 0.055)


def blackbody_fire_rgb(temp01: np.ndarray) -> np.ndarray:
    """Grounded, desaturated combustion ramp (linear RGB) matching ref3/ref7 (burnt orange + soot, no pastel cream)."""
    t = np.clip(temp01, 0.0, 1.0)
    xp = np.array([0.00, 0.18, 0.42, 0.68, 0.88, 1.00], dtype=np.float32)
    cr = np.array([0.00, 0.22, 0.72, 1.05, 1.32, 1.55], dtype=np.float32)
    cg = np.array([0.00, 0.03, 0.13, 0.30, 0.56, 0.86], dtype=np.float32)
    cb = np.array([0.00, 0.005, 0.015, 0.04, 0.10, 0.22], dtype=np.float32)
    r = np.interp(t, xp, cr)
    g = np.interp(t, xp, cg)
    b = np.interp(t, xp, cb)
    return np.stack([r, g, b], axis=-1).astype(np.float32)


def dilate_edge_rgb(rgba_f: np.ndarray, passes: int = 4) -> np.ndarray:
    """Bleed valid RGB into fully transparent pixels to eliminate dark mipmap fringes."""
    out = rgba_f.copy()
    rgb = out[..., :3]
    alpha = out[..., 3]
    valid = alpha > 0.015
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


# ---------------------------------------------------------------------------
# Fast 3D trilinear sampler (domain coordinates in [-1, 1]^3)
# ---------------------------------------------------------------------------

def sample_grid_trilinear(vol: np.ndarray, gx: np.ndarray, gy: np.ndarray, gz: np.ndarray) -> np.ndarray:
    """Sample (Z, Y, X) volume at float voxel coords (gx, gy, gz)."""
    nz, ny, nx = vol.shape
    mask = (gx >= 0.0) & (gx <= nx - 1.001) & (gy >= 0.0) & (gy <= ny - 1.001) & (gz >= 0.0) & (gz <= nz - 1.001)
    x = np.clip(gx, 0.0, nx - 1.001)
    y = np.clip(gy, 0.0, ny - 1.001)
    z = np.clip(gz, 0.0, nz - 1.001)

    x0 = x.astype(np.int32)
    y0 = y.astype(np.int32)
    z0 = z.astype(np.int32)
    fx = x - x0
    fy = y - y0
    fz = z - z0

    c000 = vol[z0, y0, x0]
    c100 = vol[z0, y0, x0 + 1]
    c010 = vol[z0, y0 + 1, x0]
    c110 = vol[z0, y0 + 1, x0 + 1]
    c001 = vol[z0 + 1, y0, x0]
    c101 = vol[z0 + 1, y0, x0 + 1]
    c011 = vol[z0 + 1, y0 + 1, x0]
    c111 = vol[z0 + 1, y0 + 1, x0 + 1]

    c00 = c000 + (c100 - c000) * fx
    c10 = c010 + (c110 - c010) * fx
    c01 = c001 + (c101 - c001) * fx
    c11 = c011 + (c111 - c011) * fx
    c0 = c00 + (c10 - c00) * fy
    c1 = c01 + (c11 - c01) * fy
    out = c0 + (c1 - c0) * fz
    return np.where(mask, out, 0.0)


def sample_periodic_trilinear(vol: np.ndarray, ux: np.ndarray, uy: np.ndarray, uz: np.ndarray) -> np.ndarray:
    """Sample periodic (Z, Y, X) noise volume at continuous coords."""
    nz, ny, nx = vol.shape
    x = np.mod(ux, nx)
    y = np.mod(uy, ny)
    z = np.mod(uz, nz)
    x0 = x.astype(np.int32)
    y0 = y.astype(np.int32)
    z0 = z.astype(np.int32)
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


def compute_volume_gradients(vol: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Central difference gradient (gx, gy, gz) in voxel space."""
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


def smooth_edge_fade_mask(res: Tuple[int, int, int], margin_xy: float = 0.14, margin_top: float = 0.14, margin_bot: float = 0.06, ellipsoid: bool = True) -> np.ndarray:
    nx, ny, nz = res
    u = np.linspace(-1.0, 1.0, nx, dtype=np.float32)
    v = np.linspace(-1.0, 1.0, ny, dtype=np.float32)
    w = np.linspace(-1.0, 1.0, nz, dtype=np.float32)

    def ss(x, edge):
        t = np.clip(x / max(edge, 1e-4), 0.0, 1.0)
        return t * t * (3.0 - 2.0 * t)

    box_x = ss(u + 1.0, margin_xy * 2.0) * ss(1.0 - u, margin_xy * 2.0)
    box_y = ss(v + 1.0, margin_xy * 2.0) * ss(1.0 - v, margin_xy * 2.0)
    box_z = ss(w + 1.0, margin_bot * 2.0) * ss(1.0 - w, margin_top * 2.0)
    mask = (box_z[:, None, None] * box_y[None, :, None] * box_x[None, None, :]).astype(np.float32)
    if ellipsoid:
        # Soft radial falloff eliminates ALL square domain-box corners!
        rr = np.sqrt((w[:, None, None] * 0.96) ** 2 + (v[None, :, None] * 1.04) ** 2 + (u[None, None, :] * 1.04) ** 2)
        rad_fade = 1.0 - ss(rr - 0.68, 0.30)
        mask *= rad_fade.astype(np.float32)
    return mask


def box_blur_3d(vol: np.ndarray) -> np.ndarray:
    """Gentle 1-pass separable smoothing to eliminate coarse voxel stair-stepping."""
    v = vol
    v = 0.25 * np.roll(v, -1, axis=0) + 0.5 * v + 0.25 * np.roll(v, 1, axis=0)
    v = 0.25 * np.roll(v, -1, axis=1) + 0.5 * v + 0.25 * np.roll(v, 1, axis=1)
    v = 0.25 * np.roll(v, -1, axis=2) + 0.5 * v + 0.25 * np.roll(v, 1, axis=2)
    return v


# ---------------------------------------------------------------------------
# Physically based volumetric raymarcher (color RGBA + tangent normal/heat)
# ---------------------------------------------------------------------------

def precompute_light_volumes(
    dens: np.ndarray,
    sun_dir: np.ndarray,
    sigma_ext: float,
    shadow_steps: int = 6,
    shadow_ds: float = 0.11,
) -> Tuple[np.ndarray, np.ndarray]:
    """Precompute 3D dual-octave sun and sky transmittance on the voxel grid (10x faster than per-ray marching!)."""
    nz, ny, nx = dens.shape
    sx = (nx - 1) * 0.5
    sy = (ny - 1) * 0.5
    sz = (nz - 1) * 0.5
    zz, yy, xx = np.mgrid[0:nz, 0:ny, 0:nx].astype(np.float32)

    tau_sun = np.zeros_like(dens)
    tau_sky = np.zeros_like(dens)
    for s in range(1, shadow_steps + 1):
        sd = s * shadow_ds
        tau_sun += sample_grid_trilinear(
            dens,
            xx + sun_dir[0] * sd * sx,
            yy + sun_dir[1] * sd * sy,
            zz + sun_dir[2] * sd * sz,
        ) * (sigma_ext * shadow_ds)
        if s <= 4:
            tau_sky += sample_grid_trilinear(
                dens,
                xx,
                yy,
                zz + sd * sz,
            ) * (sigma_ext * shadow_ds)

    t_sun_vol = (0.65 * np.exp(-tau_sun * 0.95) + 0.35 * np.exp(-tau_sun * 0.28)).astype(np.float32)
    t_sky_vol = (0.55 * np.exp(-tau_sky * 0.80) + 0.45 * np.exp(-tau_sky * 0.22)).astype(np.float32)
    return t_sun_vol, t_sky_vol


def raymarch_volume_frame(
    density: np.ndarray,
    flame: Optional[np.ndarray],
    cell_size: int,
    params: Dict,
    frame_t: float,
    fade_top_z: Optional[float] = None,
    global_fade: float = 1.0,
) -> Tuple[np.ndarray, np.ndarray]:
    """Raymarch a (Z, Y, X) Mantaflow volume into (color_rgba_f, normal_heat_rgba_f)."""
    nz, ny, nx = density.shape
    dens = np.maximum(density, 0.0)
    if params.get("smooth", True):
        dens = box_blur_3d(dens)

    # Apply domain boundary fade mask to kill hard cube edges (ellipsoidal by default!)
    edge_mask = smooth_edge_fade_mask(
        (nx, ny, nz),
        margin_xy=params.get("margin_xy", 0.16),
        margin_top=params.get("margin_top", 0.16),
        margin_bot=params.get("margin_bot", 0.08),
        ellipsoid=bool(params.get("ellipsoid_fade", True)),
    )
    dens = dens * edge_mask

    flm = None
    if flame is not None:
        flm = np.maximum(flame, 0.0)
        if params.get("smooth", True):
            flm = box_blur_3d(flm)
        flm = flm * edge_mask

    # Early exit if empty
    d_max = float(dens.max())
    f_max = float(flm.max()) if flm is not None else 0.0
    if d_max < 1e-4 and f_max < 1e-4:
        empty_c = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
        empty_n = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
        empty_n[..., 0] = 0.5
        empty_n[..., 1] = 0.5
        empty_n[..., 2] = 1.0
        return empty_c, empty_n

    # Optional density boost + shaping
    dens = np.power(np.clip(dens * params.get("density_scale", 1.0), 0.0, 4.0), params.get("density_gamma", 1.0))

    # Optional radial mask (helpful for dust shockwave ring / compact bursts)
    if params.get("ring_hollow", 0.0) > 0.0:
        cx = (nx - 1) * 0.5
        cy = (ny - 1) * 0.5
        yy, xx = np.mgrid[0:ny, 0:nx].astype(np.float32)
        rn = np.sqrt(((xx - cx) / max(cx, 1.0)) ** 2 + ((yy - cy) / max(cy, 1.0)) ** 2)
        inner = params.get("ring_hollow", 0.0) * (0.18 + 0.55 * frame_t)
        hollow = np.clip((rn - inner) / 0.22, 0.0, 1.0)
        hollow = hollow * hollow * (3.0 - 2.0 * hollow)
        dens *= hollow[None, :, :]

    # Sun direction (world space, slightly front-top-right relative to camera)
    sun_raw = np.array(params.get("sun_dir", (0.58, -0.50, 0.64)), dtype=np.float32)
    sun_dir = sun_raw / np.linalg.norm(sun_raw)
    sigma_ext = float(params.get("sigma_ext", 7.5))

    # Precompute 3D voxel-space gradients AND self-shadowing lighting volumes once per frame
    gx_v, gy_v, gz_v = compute_volume_gradients(dens)
    t_sun_vol, t_sky_vol = precompute_light_volumes(
        dens, sun_dir, sigma_ext, shadow_steps=int(params.get("shadow_steps", 6))
    )

    # Compute tight active voxel bounding box in [-1, 1]^3 to skip empty space
    active_vox = dens > 0.008
    if flm is not None:
        active_vox = active_vox | (flm > 0.03)
    az, ay, ax = np.where(active_vox)
    z0_w = max(-1.0, (float(az.min()) - 1.5) / ((nz - 1) * 0.5) - 1.0)
    z1_w = min(1.0, (float(az.max()) + 1.5) / ((nz - 1) * 0.5) - 1.0)
    y0_w = max(-1.0, (float(ay.min()) - 1.5) / ((ny - 1) * 0.5) - 1.0)
    y1_w = min(1.0, (float(ay.max()) + 1.5) / ((ny - 1) * 0.5) - 1.0)
    x0_w = max(-1.0, (float(ax.min()) - 1.5) / ((nx - 1) * 0.5) - 1.0)
    x1_w = min(1.0, (float(ax.max()) + 1.5) / ((nx - 1) * 0.5) - 1.0)

    # Camera basis
    view_mode = params.get("view", "side")
    zoom = float(params.get("zoom", 1.0))
    z_offset = float(params.get("z_offset", 0.0))

    coords = np.linspace(-1.0 / zoom, 1.0 / zoom, cell_size, dtype=np.float32)
    u_img, v_img = np.meshgrid(coords, -coords)  # v=+1 top, v=-1 bottom

    if view_mode == "top":
        cam_right = np.array([1.0, 0.0, 0.0], dtype=np.float32)
        cam_up = np.array([0.0, 1.0, 0.0], dtype=np.float32)
        to_cam = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        ray_dir = -to_cam
        ray_o_x = u_img
        ray_o_y = v_img
        ray_o_z = np.full_like(u_img, z1_w)
        march_len = max(z1_w - z0_w, 0.05)
        hit_mask = (u_img >= x0_w) & (u_img <= x1_w) & (v_img >= y0_w) & (v_img <= y1_w)
    else:
        cam_right = np.array([1.0, 0.0, 0.0], dtype=np.float32)
        cam_up = np.array([0.0, 0.0, 1.0], dtype=np.float32)
        to_cam = np.array([0.0, -1.0, 0.0], dtype=np.float32)
        ray_dir = -to_cam
        ray_o_x = u_img
        ray_o_y = np.full_like(u_img, y0_w)
        ray_o_z = v_img + z_offset
        march_len = max(y1_w - y0_w, 0.05)
        hit_mask = (u_img >= x0_w) & (u_img <= x1_w) & ((v_img + z_offset) >= z0_w) & ((v_img + z_offset) <= z1_w)

    color_out = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
    normal_out = np.zeros((cell_size, cell_size, 4), dtype=np.float32)
    normal_out[..., 0] = 0.5
    normal_out[..., 1] = 0.5
    normal_out[..., 2] = 1.0

    hy, hx = np.where(hit_mask)
    if hy.size == 0:
        return color_out, normal_out

    # Compact only active rays inside tight 2D bbox!
    rox = ray_o_x[hy, hx]
    roy = ray_o_y[hy, hx]
    roz = ray_o_z[hy, hx]
    m_pix = rox.size

    smoke_col_lit = np.array(params.get("smoke_lit", (0.34, 0.32, 0.30)), dtype=np.float32)
    smoke_col_shd = np.array(params.get("smoke_shadow", (0.09, 0.085, 0.085)), dtype=np.float32)
    ambient_col = np.array(params.get("ambient", (0.28, 0.30, 0.33)), dtype=np.float32)
    sun_col = np.array(params.get("sun_col", (1.28, 1.18, 1.02)), dtype=np.float32)
    fire_intensity = float(params.get("fire_intensity", 3.2))
    fire_temp_mult = float(params.get("fire_temp_mult", 1.0))
    detail_amp = float(params.get("detail_amp", 0.35))
    detail_freq = float(params.get("detail_freq", 1.65))
    detail_scroll_z = float(params.get("detail_scroll_z", 18.0)) * frame_t
    detail_scroll_x = float(params.get("detail_scroll_x", 5.0)) * frame_t

    g_hg = float(params.get("hg_g", 0.25))
    cos_theta = float(np.dot(ray_dir, sun_dir))
    hg = (1.0 - g_hg * g_hg) / (4.0 * math.pi * ((1.0 + g_hg * g_hg - 2.0 * g_hg * cos_theta) ** 1.5))
    hg_boost = float(np.clip(hg * 4.0, 0.65, 1.65))

    # Scale step count proportionally to tight slab thickness while keeping ds <= 0.055
    n_steps = max(18, min(int(params.get("steps", 36)), int(math.ceil(march_len / 0.055))))
    ds = march_len / n_steps

    rng_j = np.random.default_rng(int(frame_t * 1000) + 17)
    jitter = (rng_j.random(m_pix, dtype=np.float32) - 0.5) * ds

    trans = np.ones(m_pix, dtype=np.float32)
    accum_rgb = np.zeros((m_pix, 3), dtype=np.float32)
    accum_norm = np.zeros((m_pix, 3), dtype=np.float32)
    accum_norm_w = np.zeros(m_pix, dtype=np.float32)
    accum_heat = np.zeros(m_pix, dtype=np.float32)

    sx = (nx - 1) * 0.5
    sy = (ny - 1) * 0.5
    sz = (nz - 1) * 0.5
    noise_res = DETAIL_NOISE.shape[0]
    noise_scale_idx = noise_res * 0.5 * detail_freq

    for i in range(n_steps):
        alive = trans > 0.015
        if not np.any(alive):
            break
        t_dist = (i + 0.5) * ds + jitter
        px = rox[alive] + ray_dir[0] * t_dist[alive]
        py = roy[alive] + ray_dir[1] * t_dist[alive]
        pz = roz[alive] + ray_dir[2] * t_dist[alive]

        vx = (px + 1.0) * sx
        vy = (py + 1.0) * sy
        vz = (pz + 1.0) * sz

        d = sample_grid_trilinear(dens, vx, vy, vz)
        f = sample_grid_trilinear(flm, vx, vy, vz) if flm is not None else None

        active_local = d > 0.008
        if f is not None:
            active_local = active_local | (f > 0.03)
        if not np.any(active_local):
            continue

        # Sub-index only active ray samples
        idx_a = np.where(alive)[0][active_local]
        px = px[active_local]; py = py[active_local]; pz = pz[active_local]
        vx = vx[active_local]; vy = vy[active_local]; vz = vz[active_local]
        d = d[active_local]
        if f is not None:
            f = f[active_local]

        if detail_amp > 0.0:
            nu = (px + 1.0) * noise_scale_idx + detail_scroll_x
            nv = (py + 1.0) * noise_scale_idx
            nw = (pz + 1.0) * noise_scale_idx - detail_scroll_z
            n_val = sample_periodic_trilinear(DETAIL_NOISE, nu, nv, nw)
            erode_w = np.clip(1.3 - d * 0.9, 0.2, 1.0)
            d = np.maximum(0.0, d + detail_amp * erode_w * (n_val - 0.50) * np.clip(d * 3.0, 0.0, 1.0))

        if fade_top_z is not None:
            d *= np.clip((fade_top_z - pz) / 0.24, 0.0, 1.0)
        d *= global_fade

        step_alpha = 1.0 - np.exp(-d * sigma_ext * ds)
        t_cur = trans[idx_a]
        contrib = t_cur * step_alpha

        # O(1) lookup of precomputed 3D multi-scatter self-shadowing!
        t_sun = sample_grid_trilinear(t_sun_vol, vx, vy, vz)
        t_sky = sample_grid_trilinear(t_sky_vol, vx, vy, vz)

        lit_mix = np.clip(t_sun * 0.78 + t_sky * 0.28, 0.0, 1.0)
        albedo = smoke_col_shd[None, :] + (smoke_col_lit - smoke_col_shd)[None, :] * lit_mix[:, None]
        direct_l = sun_col[None, :] * (t_sun * hg_boost)[:, None]
        sky_l = ambient_col[None, :] * (0.45 + 0.55 * t_sky)[:, None]
        accum_rgb[idx_a] += contrib[:, None] * albedo * (direct_l + sky_l)

        nx_g = -sample_grid_trilinear(gx_v, vx, vy, vz)
        ny_g = -sample_grid_trilinear(gy_v, vx, vy, vz)
        nz_g = -sample_grid_trilinear(gz_v, vx, vy, vz)
        gn_len = np.sqrt(nx_g * nx_g + ny_g * ny_g + nz_g * nz_g) + 1e-5
        nx_g /= gn_len; ny_g /= gn_len; nz_g /= gn_len
        tn_x = nx_g * cam_right[0] + ny_g * cam_right[1] + nz_g * cam_right[2]
        tn_y = nx_g * cam_up[0] + ny_g * cam_up[1] + nz_g * cam_up[2]
        tn_z = np.maximum(nx_g * to_cam[0] + ny_g * to_cam[1] + nz_g * to_cam[2], 0.15)
        n_w = contrib * np.clip(gn_len * 3.0, 0.15, 1.0)
        accum_norm[idx_a, 0] += n_w * tn_x
        accum_norm[idx_a, 1] += n_w * tn_y
        accum_norm[idx_a, 2] += n_w * tn_z
        accum_norm_w[idx_a] += n_w

        if f is not None and fire_intensity > 0.0:
            temp = np.clip(f * fire_temp_mult * global_fade, 0.0, 1.35)
            hot = temp > 0.08
            if np.any(hot):
                hi = idx_a[hot]
                th = temp[hot]
                fire_rgb = blackbody_fire_rgb(th)
                fire_alpha = np.clip(th * 1.45, 0.0, 1.0)
                emit_w = t_cur[hot] * fire_alpha * ds * 4.2
                accum_rgb[hi] += emit_w[:, None] * fire_rgb * fire_intensity
                accum_heat[hi] += emit_w * np.clip(th, 0.0, 1.0)
                fire_occ = np.clip(th * 1.8 * ds, 0.0, 0.85)
                t_cur_new = t_cur.copy()
                t_cur_new[hot] *= (1.0 - fire_occ)
                t_cur = t_cur_new

        trans[idx_a] = t_cur * (1.0 - step_alpha)

    alpha = np.clip(1.0 - trans, 0.0, 1.0)
    straight_rgb = accum_rgb / np.maximum(alpha[:, None], 1e-4)
    tonemapped = straight_rgb / (1.0 + straight_rgb * float(params.get("shoulder", 0.35)))
    srgb = linear_to_srgb(np.clip(tonemapped, 0.0, 1.0))

    color_out[hy, hx, :3] = srgb
    color_out[hy, hx, 3] = alpha
    color_out = dilate_edge_rgb(color_out, passes=5)

    norm_vec = accum_norm / np.maximum(accum_norm_w[:, None], 1e-4)
    blend_w = np.clip(accum_norm_w * 3.5, 0.0, 1.0)
    norm_vec[:, 0] *= blend_w
    norm_vec[:, 1] *= blend_w
    norm_vec[:, 2] = norm_vec[:, 2] * blend_w + (1.0 - blend_w)
    norm_vec /= (np.sqrt(np.sum(norm_vec * norm_vec, axis=-1, keepdims=True)) + 1e-6)
    heat_out = np.clip(accum_heat * 1.2, 0.0, 1.0)
    normal_out[hy, hx, 0] = norm_vec[:, 0] * 0.5 + 0.5
    normal_out[hy, hx, 1] = -norm_vec[:, 1] * 0.5 + 0.5
    normal_out[hy, hx, 2] = np.clip(norm_vec[:, 2], 0.0, 1.0) * 0.5 + 0.5
    normal_out[hy, hx, 3] = heat_out

    return color_out, normal_out


# ---------------------------------------------------------------------------
# Mantaflow simulation builders
# ---------------------------------------------------------------------------

def _reset_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _create_gas_domain(res: int, scale_xyz=(2.0, 2.0, 2.0), frame_end: int = 80, **kw):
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
    ds.use_noise = False
    ds.use_adaptive_domain = False
    ds.alpha = kw.get("alpha", 0.12)
    ds.beta = kw.get("beta", 1.2)
    ds.vorticity = kw.get("vorticity", 1.2)
    ds.time_scale = kw.get("time_scale", 1.0)
    ds.use_dissolve_smoke = kw.get("use_dissolve", False)
    ds.dissolve_speed = kw.get("dissolve_speed", 25)
    ds.use_dissolve_smoke_log = True
    ds.flame_max_temp = kw.get("flame_max_temp", 2.2)
    ds.flame_ignition = kw.get("flame_ignition", 0.9)
    ds.flame_smoke = kw.get("flame_smoke", 1.6)
    ds.flame_vorticity = kw.get("flame_vorticity", 0.8)
    ds.use_collision_border_bottom = kw.get("border_bottom", True)
    ds.use_collision_border_top = kw.get("border_top", False)
    ds.use_collision_border_left = kw.get("border_sides", False)
    ds.use_collision_border_right = kw.get("border_sides", False)
    ds.use_collision_border_front = kw.get("border_sides", False)
    ds.use_collision_border_back = kw.get("border_sides", False)
    return dom, ds


def _add_flow(obj, flow_type="SMOKE", behavior="INFLOW", density=1.0, fuel=1.0, temp=1.5, vel_norm=0.0, vel_coord=(0, 0, 0), vel_rand=0.25, tex_sub=False):
    mod = obj.modifiers.new("Fluid", "FLUID")
    mod.fluid_type = "FLOW"
    fs = mod.flow_settings
    fs.flow_type = flow_type
    fs.flow_behavior = behavior
    fs.density = density
    fs.fuel_amount = fuel
    fs.temperature = temp
    fs.surface_distance = 1.35
    fs.volume_density = 0.75
    fs.use_initial_velocity = (vel_norm != 0.0 or any(abs(c) > 1e-4 for c in vel_coord))
    fs.velocity_normal = vel_norm
    fs.velocity_coord = vel_coord
    fs.velocity_random = vel_rand
    fs.subframes = 1
    return fs


def _add_force(kind: str, strength: float, loc=(0, 0, 0), size=1.0, flow=0.0):
    bpy.ops.object.effector_add(type=kind, location=loc)
    eff = bpy.context.active_object
    eff.field.strength = strength
    eff.field.size = size
    eff.field.flow = flow
    return eff


def _key_prop(obj_or_struct, prop: str, keys: List[Tuple[int, float]]) -> None:
    for frame, val in keys:
        setattr(obj_or_struct, prop, val)
        obj_or_struct.keyframe_insert(data_path=prop, frame=frame)


def _grab_domain_grids(dom) -> Tuple[np.ndarray, Optional[np.ndarray]]:
    deps = bpy.context.evaluated_depsgraph_get()
    dse = dom.evaluated_get(deps).modifiers["Fluid"].domain_settings
    nx, ny, nz = tuple(dse.domain_resolution)
    d = np.array(dse.density_grid, dtype=np.float32).reshape((nz, ny, nx))
    fl = None
    if len(dse.flame_grid) == nx * ny * nz:
        fl = np.array(dse.flame_grid, dtype=np.float32).reshape((nz, ny, nx))
    return d, fl


def _crossfade_loop(frames: List[Tuple[np.ndarray, Optional[np.ndarray]]], target_count: int, overlap: int) -> List[Tuple[np.ndarray, Optional[np.ndarray]]]:
    """Blend tail into head across `overlap` frames so playback loops seamlessly."""
    assert len(frames) >= target_count + overlap
    head = frames[:overlap]
    body = frames[overlap:target_count]
    tail = frames[target_count:target_count + overlap]
    blended = []
    for i in range(overlap):
        t = (i + 1) / float(overlap + 1)
        w = t * t * (3.0 - 2.0 * t)
        d0, f0 = head[i]
        d1, f1 = tail[i]
        d = d1 * (1.0 - w) + d0 * w
        f = (f1 * (1.0 - w) + f0 * w) if (f0 is not None and f1 is not None) else None
        blended.append((d, f))
    return blended + body


# ---------------------------------------------------------------------------
# Flipbook Recipes (grounded, desaturated CoH MW3 palette)
# ---------------------------------------------------------------------------

def sim_explosion_fireball() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    n_frames = 64
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=(3.2, 3.2, 3.2), frame_end=n_frames,
        alpha=0.08, beta=0.62, vorticity=2.0, time_scale=0.88,
        use_dissolve=True, dissolve_speed=22,
        flame_max_temp=2.4, flame_ignition=0.85, flame_smoke=2.8, flame_vorticity=1.2,
        border_bottom=False, border_top=False, border_sides=False,
    )
    emitters = [
        ((0.00, 0.00, -0.20), 0.25, 3.6, 1.3),
        ((0.15, -0.05, -0.26), 0.18, 2.8, 1.1),
        ((-0.14, 0.05, -0.24), 0.17, 2.5, 1.2),
    ]
    for loc, rad, fuel, vnorm in emitters:
        bpy.ops.mesh.primitive_uv_sphere_add(radius=rad, location=loc)
        fs = _add_flow(bpy.context.active_object, flow_type="BOTH", behavior="INFLOW",
                       density=0.95, fuel=fuel, temp=2.4, vel_norm=vnorm, vel_coord=(0.0, 0.0, 0.22), vel_rand=0.65)
        _key_prop(fs, "fuel_amount", [(1, fuel), (6, fuel * 0.85), (12, 0.12), (16, 0.0)])
        _key_prop(fs, "density", [(1, 0.95), (10, 0.72), (17, 0.0)])

    _add_force("TURBULENCE", strength=1.35, loc=(0, 0, -0.1), size=1.4, flow=0.05)

    frames = []
    for f in range(1, n_frames + 1):
        bpy.context.scene.frame_set(f)
        frames.append(_grab_domain_grids(dom))

    render_params = dict(
        view="side", zoom=0.95, z_offset=-0.02, steps=40, shadow_steps=5, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.55, density_gamma=0.92, sigma_ext=9.2,
        smoke_lit=(0.26, 0.22, 0.19), smoke_shadow=(0.036, 0.032, 0.032),
        ambient=(0.20, 0.20, 0.22), sun_col=(1.30, 1.14, 0.94),
        fire_intensity=2.45, fire_temp_mult=1.08,
        detail_amp=0.30, detail_freq=1.65, detail_scroll_z=14.0,
        shoulder=0.44, margin_xy=0.16, margin_top=0.16, margin_bot=0.12,
    )
    meta = dict(fps=106.7, duration_sec=0.6, loop=False, is_ground_aligned=False, sim_source="Mantaflow 56^3 BOTH")
    return frames, dict(render=render_params, meta=meta)


def sim_smoke_column_dark() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    warmup, target, overlap = 24, 64, 14
    total = warmup + target + overlap
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=(2.6, 2.6, 3.2), frame_end=total,
        alpha=0.08, beta=0.85, vorticity=2.0, time_scale=1.15,
        use_dissolve=True, dissolve_speed=55,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.32, location=(0.0, 0.0, -0.58))
    _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
              density=1.35, temp=1.6, vel_norm=0.6, vel_coord=(0.05, 0.0, 0.95), vel_rand=0.45)
    _add_force("TURBULENCE", strength=1.25, loc=(0, 0, 0.0), size=1.3, flow=0.05)

    raw = []
    for f in range(1, total + 1):
        bpy.context.scene.frame_set(f)
        if f > warmup:
            raw.append(_grab_domain_grids(dom))
    frames = _crossfade_loop(raw, target, overlap)

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.02, steps=38, shadow_steps=5, smooth=True,
        ellipsoid_fade=True,
        density_scale=2.05, density_gamma=0.88, sigma_ext=11.0,
        smoke_lit=(0.26, 0.24, 0.23), smoke_shadow=(0.032, 0.030, 0.032),
        ambient=(0.18, 0.20, 0.23), sun_col=(1.22, 1.14, 1.00),
        fire_intensity=0.0, detail_amp=0.28, detail_freq=1.65, detail_scroll_z=64.0,
        shoulder=0.30, margin_xy=0.14, margin_top=0.16, margin_bot=0.10,
    )
    meta = dict(fps=20.0, duration_sec=3.2, loop=True, is_ground_aligned=False, sim_source="Mantaflow 56^3 SMOKE (crossfaded)")
    return frames, dict(render=render_params, meta=meta)


def sim_smoke_puff_grey() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    n_frames = 64
    dom, ds = _create_gas_domain(
        res=48, scale_xyz=(2.6, 2.6, 2.6), frame_end=n_frames,
        alpha=0.06, beta=0.38, vorticity=1.8, time_scale=1.05,
        use_dissolve=True, dissolve_speed=42,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.32, location=(0.0, 0.0, -0.14))
    fs = _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
                   density=1.35, temp=0.9, vel_norm=1.1, vel_coord=(0.0, 0.0, 0.24), vel_rand=0.65)
    _key_prop(fs, "density", [(1, 1.35), (10, 0.95), (18, 0.0)])
    _add_force("TURBULENCE", strength=1.25, loc=(0, 0, 0.0), size=1.3, flow=0.05)

    frames = []
    for f in range(1, n_frames + 1):
        bpy.context.scene.frame_set(f)
        frames.append(_grab_domain_grids(dom))

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.02, steps=34, shadow_steps=5, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.85, density_gamma=0.90, sigma_ext=8.8,
        smoke_lit=(0.44, 0.42, 0.38), smoke_shadow=(0.10, 0.095, 0.092),
        ambient=(0.28, 0.29, 0.32), sun_col=(1.25, 1.17, 1.04),
        fire_intensity=0.0, detail_amp=0.28, detail_freq=1.6, detail_scroll_z=14.0,
        shoulder=0.28, margin_xy=0.14, margin_top=0.14, margin_bot=0.14,
    )
    meta = dict(fps=24.0, duration_sec=2.67, loop=False, is_ground_aligned=False, sim_source="Mantaflow 48^3 SMOKE")
    return frames, dict(render=render_params, meta=meta)


def sim_dust_burst_tan() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    """Expanding ground shockwave ring viewed top-down."""
    _reset_scene()
    n_frames = 64
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=(3.0, 3.0, 1.3), frame_end=n_frames,
        alpha=0.04, beta=0.10, vorticity=1.8, time_scale=1.10,
        use_dissolve=True, dissolve_speed=38,
        border_bottom=True, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_torus_add(major_radius=0.34, minor_radius=0.15, location=(0.0, 0.0, -0.32))
    fs = _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
                   density=1.45, temp=0.12, vel_norm=1.9, vel_coord=(0.0, 0.0, 0.06), vel_rand=0.60)
    _key_prop(fs, "density", [(1, 1.45), (10, 1.0), (16, 0.0)])
    _add_force("TURBULENCE", strength=1.25, loc=(0, 0, -0.2), size=1.4, flow=0.05)

    frames = []
    for f in range(1, n_frames + 1):
        bpy.context.scene.frame_set(f)
        frames.append(_grab_domain_grids(dom))

    render_params = dict(
        view="top", zoom=0.96, z_offset=0.0, steps=32, shadow_steps=4, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.95, density_gamma=0.88, sigma_ext=8.2,
        ring_hollow=0.76,
        smoke_lit=(0.64, 0.54, 0.39), smoke_shadow=(0.20, 0.16, 0.11),
        ambient=(0.36, 0.34, 0.31), sun_col=(1.32, 1.20, 0.98),
        fire_intensity=0.0, detail_amp=0.28, detail_freq=1.65, detail_scroll_x=6.0, detail_scroll_z=8.0,
        shoulder=0.25, margin_xy=0.14, margin_top=0.12, margin_bot=0.04,
    )
    meta = dict(fps=36.0, duration_sec=1.78, loop=False, is_ground_aligned=True, sim_source="Mantaflow 56^3 SMOKE torus shockwave")
    return frames, dict(render=render_params, meta=meta)


def sim_dust_trail_tan() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    warmup, target, overlap = 20, 64, 14
    total = warmup + target + overlap
    dom, ds = _create_gas_domain(
        res=48, scale_xyz=(2.6, 2.6, 2.4), frame_end=total,
        alpha=0.06, beta=0.32, vorticity=1.5, time_scale=1.05,
        use_dissolve=True, dissolve_speed=46,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.32, location=(0.0, 0.0, -0.22))
    _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
              density=1.25, temp=0.45, vel_norm=0.5, vel_coord=(0.04, 0.0, 0.32), vel_rand=0.55)
    _add_force("TURBULENCE", strength=1.1, loc=(0, 0, -0.1), size=1.3, flow=0.05)

    raw = []
    for f in range(1, total + 1):
        bpy.context.scene.frame_set(f)
        if f > warmup:
            raw.append(_grab_domain_grids(dom))
    frames = _crossfade_loop(raw, target, overlap)

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.02, steps=34, shadow_steps=4, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.65, density_gamma=0.95, sigma_ext=6.2,
        smoke_lit=(0.74, 0.64, 0.47), smoke_shadow=(0.30, 0.24, 0.17),
        ambient=(0.40, 0.38, 0.35), sun_col=(1.28, 1.18, 0.98),
        fire_intensity=0.0, detail_amp=0.26, detail_freq=1.55, detail_scroll_z=64.0,
        shoulder=0.22, margin_xy=0.14, margin_top=0.14, margin_bot=0.10,
    )
    meta = dict(fps=20.0, duration_sec=3.2, loop=True, is_ground_aligned=False, sim_source="Mantaflow 48^3 SMOKE (crossfaded)")
    return frames, dict(render=render_params, meta=meta)


def sim_muzzle_smoke_white() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    n_frames = 64
    dom, ds = _create_gas_domain(
        res=48, scale_xyz=(2.6, 2.6, 2.8), frame_end=n_frames,
        alpha=0.08, beta=0.35, vorticity=1.6, time_scale=0.95,
        use_dissolve=True, dissolve_speed=40,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.28, location=(0.0, 0.0, -0.46))
    fs = _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
                   density=1.35, temp=0.6, vel_norm=0.9, vel_coord=(0.0, 0.0, 1.75), vel_rand=0.65)
    _key_prop(fs, "density", [(1, 1.35), (6, 1.05), (12, 0.0)])
    _add_force("TURBULENCE", strength=1.2, loc=(0, 0, -0.1), size=1.2, flow=0.05)

    frames = []
    for f in range(1, n_frames + 1):
        bpy.context.scene.frame_set(f)
        frames.append(_grab_domain_grids(dom))

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.02, steps=34, shadow_steps=4, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.75, density_gamma=0.90, sigma_ext=7.2,
        smoke_lit=(0.84, 0.82, 0.79), smoke_shadow=(0.35, 0.34, 0.33),
        ambient=(0.44, 0.45, 0.48), sun_col=(1.22, 1.18, 1.10),
        fire_intensity=0.0, detail_amp=0.28, detail_freq=1.65, detail_scroll_z=18.0,
        shoulder=0.22, margin_xy=0.14, margin_top=0.14, margin_bot=0.10,
    )
    meta = dict(fps=48.0, duration_sec=1.33, loop=False, is_ground_aligned=False, sim_source="Mantaflow 48^3 SMOKE jet")
    return frames, dict(render=render_params, meta=meta)


def sim_fire_loop() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    warmup, target, overlap = 22, 64, 14
    total = warmup + target + overlap
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=(2.6, 2.6, 2.8), frame_end=total,
        alpha=0.10, beta=1.05, vorticity=2.0, time_scale=1.15,
        use_dissolve=True, dissolve_speed=44,
        flame_max_temp=2.4, flame_ignition=0.80, flame_smoke=1.9, flame_vorticity=1.2,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.34, location=(0.0, 0.0, -0.56))
    bpy.context.active_object.scale = (1.1, 0.85, 0.50)
    _add_flow(bpy.context.active_object, flow_type="BOTH", behavior="INFLOW",
              density=0.70, fuel=2.8, temp=2.4, vel_norm=0.5, vel_coord=(0.0, 0.0, 1.05), vel_rand=0.65)
    _add_force("TURBULENCE", strength=1.4, loc=(0, 0, -0.2), size=1.1, flow=0.05)

    raw = []
    for f in range(1, total + 1):
        bpy.context.scene.frame_set(f)
        if f > warmup:
            raw.append(_grab_domain_grids(dom))
    frames = _crossfade_loop(raw, target, overlap)

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.04, steps=36, shadow_steps=4, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.45, density_gamma=0.95, sigma_ext=6.8,
        smoke_lit=(0.22, 0.19, 0.18), smoke_shadow=(0.032, 0.030, 0.030),
        ambient=(0.16, 0.16, 0.18), sun_col=(0.95, 0.88, 0.78),
        fire_intensity=2.65, fire_temp_mult=1.08,
        detail_amp=0.28, detail_freq=1.7, detail_scroll_z=64.0,
        shoulder=0.44, margin_xy=0.14, margin_top=0.16, margin_bot=0.08,
    )
    meta = dict(fps=24.0, duration_sec=2.67, loop=True, is_ground_aligned=False, sim_source="Mantaflow 56^3 BOTH (crossfaded)")
    return frames, dict(render=render_params, meta=meta)


def sim_smoke_screen_white() -> Tuple[List[Tuple[np.ndarray, Optional[np.ndarray]]], Dict]:
    _reset_scene()
    warmup, target, overlap = 22, 64, 14
    total = warmup + target + overlap
    dom, ds = _create_gas_domain(
        res=56, scale_xyz=(2.6, 2.6, 2.6), frame_end=total,
        alpha=0.08, beta=0.48, vorticity=1.7, time_scale=1.1,
        use_dissolve=True, dissolve_speed=52,
        border_bottom=False, border_top=False, border_sides=False,
    )
    bpy.ops.mesh.primitive_uv_sphere_add(radius=0.34, location=(0.0, 0.0, -0.35))
    _add_flow(bpy.context.active_object, flow_type="SMOKE", behavior="INFLOW",
              density=1.35, temp=0.9, vel_norm=0.7, vel_coord=(0.0, 0.0, 0.55), vel_rand=0.50)
    _add_force("TURBULENCE", strength=1.15, loc=(0, 0, -0.1), size=1.3, flow=0.05)

    raw = []
    for f in range(1, total + 1):
        bpy.context.scene.frame_set(f)
        if f > warmup:
            raw.append(_grab_domain_grids(dom))
    frames = _crossfade_loop(raw, target, overlap)

    render_params = dict(
        view="side", zoom=0.96, z_offset=-0.02, steps=36, shadow_steps=5, smooth=True,
        ellipsoid_fade=True,
        density_scale=1.90, density_gamma=0.88, sigma_ext=9.2,
        smoke_lit=(0.84, 0.83, 0.80), smoke_shadow=(0.34, 0.35, 0.37),
        ambient=(0.46, 0.48, 0.52), sun_col=(1.22, 1.18, 1.12),
        hg_g=0.32, fire_intensity=0.0, detail_amp=0.28, detail_freq=1.6, detail_scroll_z=64.0,
        shoulder=0.22, margin_xy=0.14, margin_top=0.14, margin_bot=0.08,
    )
    meta = dict(fps=16.0, duration_sec=4.0, loop=True, is_ground_aligned=False, sim_source="Mantaflow 56^3 SMOKE (crossfaded)")
    return frames, dict(render=render_params, meta=meta)


# ---------------------------------------------------------------------------
# Debris sprite sheet (4x4 = 16 distinct jagged rock, concrete & metal chunks)
# ---------------------------------------------------------------------------

def _poly_signed_dist(px: np.ndarray, py: np.ndarray, verts: np.ndarray) -> np.ndarray:
    """Exact signed distance inside a simple 2D polygon (positive inside)."""
    n = verts.shape[0]
    inside = np.zeros(px.shape, dtype=bool)
    min_d2 = np.full(px.shape, 1e9, dtype=np.float32)
    for i in range(n):
        x0, y0 = verts[i]
        x1, y1 = verts[(i + 1) % n]
        # Ray crossing parity
        cond = ((y0 > py) != (y1 > py)) & (px < (x1 - x0) * (py - y0) / ((y1 - y0) + 1e-12) + x0)
        inside ^= cond
        # Segment distance squared
        ex, ey = x1 - x0, y1 - y0
        elen2 = ex * ex + ey * ey + 1e-12
        t = np.clip(((px - x0) * ex + (py - y0) * ey) / elen2, 0.0, 1.0)
        dx_s = px - (x0 + t * ex)
        dy_s = py - (y0 + t * ey)
        min_d2 = np.minimum(min_d2, dx_s * dx_s + dy_s * dy_s)
    dist = np.sqrt(min_d2)
    return np.where(inside, dist, -dist)


def _smooth_periodic_noise_2d(res: int, freq: int, rng: np.random.Generator) -> np.ndarray:
    grid = rng.random((freq, freq), dtype=np.float32)
    coords = np.linspace(0.0, float(freq), res, endpoint=False, dtype=np.float32)
    i0 = np.floor(coords).astype(np.int32) % freq
    i1 = (i0 + 1) % freq
    f = coords - np.floor(coords)
    f = f * f * (3.0 - 2.0 * f)
    row_interp = grid[:, i0] + (grid[:, i1] - grid[:, i0]) * f[None, :]
    return row_interp[i0, :] + (row_interp[i1, :] - row_interp[i0, :]) * f[:, None]


def generate_debris_sheet(out_dir: Path) -> Dict:
    grid = 4
    cell = 256
    atlas_c = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n[..., 0] = 0.5
    atlas_n[..., 1] = 0.5
    atlas_n[..., 2] = 1.0

    rng = np.random.default_rng(2026)
    yy, xx = np.mgrid[0:cell, 0:cell].astype(np.float32)
    cx = (cell - 1) * 0.5
    cy = (cell - 1) * 0.5
    dx = (xx - cx) / (cell * 0.38)
    dy = (yy - cy) / (cell * 0.38)

    sun = np.array([0.55, -0.48, 0.68], dtype=np.float32)
    sun /= np.linalg.norm(sun)

    for idx in range(grid * grid):
        row = idx // grid
        col = idx % grid
        # 0-5 jagged desert rocks/clods, 6-10 chipped concrete chunks, 11-13 sharp twisted metal shards, 14-15 charred ember splinters
        if idx < 6:
            n_verts = int(rng.integers(6, 9))
            elong = float(rng.uniform(0.62, 0.92))
            r_min, r_max = 0.56, 0.96
        elif idx < 11:
            n_verts = int(rng.integers(4, 7))
            elong = float(rng.uniform(0.42, 0.78))
            r_min, r_max = 0.66, 0.95
        elif idx < 14:
            n_verts = int(rng.integers(5, 8))
            elong = float(rng.uniform(0.22, 0.44))
            r_min, r_max = 0.50, 1.00
        else:
            n_verts = int(rng.integers(5, 7))
            elong = float(rng.uniform(0.28, 0.52))
            r_min, r_max = 0.52, 0.96

        rot = float(rng.uniform(0, 2.0 * math.pi))
        base_ang = np.linspace(0.0, 2.0 * math.pi, n_verts, endpoint=False)
        jitter_ang = base_ang + rng.uniform(-0.22, 0.22, n_verts)
        v_rad = rng.uniform(r_min, r_max, n_verts)
        vx = np.cos(jitter_ang) * v_rad
        vy = np.sin(jitter_ang) * v_rad * elong
        # Rotate polygon vertices
        ca, sa = math.cos(rot), math.sin(rot)
        verts = np.stack([vx * ca - vy * sa, vx * sa + vy * ca], axis=-1).astype(np.float32)

        sdf = _poly_signed_dist(dx, dy, verts)
        alpha = np.clip(sdf * 68.0 + 0.5, 0.0, 1.0)
        if np.any(alpha > 0.01):
            # Sharp chiseled rock/metal bevel + planar ridge normal + fine grit noise
            h = np.clip(sdf * 3.0, 0.0, 1.0) ** 0.72
            grit = _smooth_periodic_noise_2d(cell, 32, np.random.default_rng(100 + idx))
            grit_fine = _smooth_periodic_noise_2d(cell, 64, np.random.default_rng(500 + idx))
            h = np.clip(h * (0.72 + 0.36 * grit) + 0.08 * grit_fine * (sdf > 0), 0.0, 1.0)
            gy_h, gx_h = np.gradient(h)
            nx_m = -gx_h * 14.0
            ny_m = -gy_h * 14.0
            nz_m = np.ones_like(h)
            nlen = np.sqrt(nx_m * nx_m + ny_m * ny_m + nz_m * nz_m) + 1e-6
            nx_m /= nlen; ny_m /= nlen; nz_m /= nlen
            ndotl = np.clip(nx_m * sun[0] + ny_m * sun[1] + nz_m * sun[2], 0.0, 1.0)

            albedo_var = 0.76 + 0.44 * grit
            if idx < 6:
                base = np.array([0.33, 0.25, 0.17], dtype=np.float32) * rng.uniform(0.75, 1.15)
                heat = np.zeros_like(alpha)
            elif idx < 11:
                base = np.array([0.36, 0.34, 0.31], dtype=np.float32) * rng.uniform(0.65, 1.05)
                heat = np.zeros_like(alpha)
            elif idx < 14:
                base = np.array([0.14, 0.135, 0.13], dtype=np.float32) * rng.uniform(0.85, 1.3)
                heat = np.zeros_like(alpha)
            else:
                base = np.array([0.14, 0.09, 0.06], dtype=np.float32)
                # Glowing cracked ember edge only on part of the charred shard
                heat = np.clip((grit * 1.15 - 0.35) * np.clip(sdf * 4.0 + 0.3, 0.0, 1.0), 0.0, 1.0)

            lit = base[None, None, :] * albedo_var[..., None] * (0.20 + 0.98 * ndotl[..., None])
            if idx >= 14:
                lit += np.array([1.15, 0.34, 0.04], dtype=np.float32)[None, None, :] * heat[..., None]
            srgb = linear_to_srgb(np.clip(lit / (1.0 + lit * 0.25), 0.0, 1.0))

            c_cell = np.concatenate([srgb, alpha[..., None]], axis=-1)
            c_cell = dilate_edge_rgb(c_cell, passes=4)
            n_cell = np.stack([nx_m * 0.5 + 0.5, -ny_m * 0.5 + 0.5, nz_m * 0.5 + 0.5, heat], axis=-1)

            y0, x0 = row * cell, col * cell
            atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
            atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell

    save_rgba_png(out_dir / "Debris_Chunks.png", np.clip(atlas_c * 255.0 + 0.5, 0, 255).astype(np.uint8))
    save_rgba_png(out_dir / "Debris_Chunks_N.png", np.clip(atlas_n * 255.0 + 0.5, 0, 255).astype(np.uint8))
    return dict(
        name="Debris_Chunks",
        file="Debris_Chunks.png",
        normal_file="Debris_Chunks_N.png",
        rows=grid,
        cols=grid,
        frames=grid * grid,
        resolution=grid * cell,
        cell_size=cell,
        fps=0.0,
        duration_sec=0.0,
        loop=False,
        is_ground_aligned=False,
        emissive_mask_in_normal_alpha=True,
        sim_source="Procedural beveled rock/concrete/metal shards",
    )


# ---------------------------------------------------------------------------
# Atlas assembly + desert preview sheet
# ---------------------------------------------------------------------------

def render_atlas(
    name: str,
    frames: List[Tuple[np.ndarray, Optional[np.ndarray]]],
    render_params: Dict,
    meta: Dict,
    out_dir: Path,
    grid: int = 8,
    cell: int = 256,
) -> Dict:
    t0 = time.time()
    n_expected = grid * grid
    assert len(frames) == n_expected, f"{name}: expected {n_expected} frames, got {len(frames)}"
    atlas_c = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)
    atlas_n = np.zeros((grid * cell, grid * cell, 4), dtype=np.float32)

    for idx, (d, fl) in enumerate(frames):
        row = idx // grid
        col = idx % grid
        ft = idx / float(max(n_expected - 1, 1))
        c_cell, n_cell = raymarch_volume_frame(d, fl, cell, render_params, ft)
        y0, x0 = row * cell, col * cell
        atlas_c[y0:y0 + cell, x0:x0 + cell] = c_cell
        atlas_n[y0:y0 + cell, x0:x0 + cell] = n_cell
        if (idx + 1) % 16 == 0:
            print(f"  [{name}] rendered {idx + 1}/{n_expected} ({time.time() - t0:.1f}s)", flush=True)

    c_path = out_dir / f"{name}.png"
    n_path = out_dir / f"{name}_N.png"
    save_rgba_png(c_path, np.clip(atlas_c * 255.0 + 0.5, 0, 255).astype(np.uint8))
    save_rgba_png(n_path, np.clip(atlas_n * 255.0 + 0.5, 0, 255).astype(np.uint8))
    dt = time.time() - t0
    print(f"[DONE] {name}: {grid * cell}x{grid * cell} saved in {dt:.1f}s ({c_path.stat().st_size / 1e6:.2f} MB)", flush=True)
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


def build_preview_sheet(out_dir: Path, manifest_entries: List[Dict]) -> None:
    """Composite 4 key frames per flipbook over neutral desert ochre for visual inspection."""
    cell = 192
    n_rows = len(manifest_entries)
    sheet = np.zeros((n_rows * cell, 4 * cell, 4), dtype=np.float32)
    # Desert background #9a886b (sRGB)
    bg = np.array([0.60, 0.53, 0.42], dtype=np.float32)
    sheet[..., :3] = bg[None, None, :]
    sheet[..., 3] = 1.0

    for r_idx, entry in enumerate(manifest_entries):
        p = out_dir / entry["file"]
        if not p.exists():
            continue
        img = bpy.data.images.load(str(p), check_existing=False)
        w, h = img.size[0], img.size[1]
        arr = np.array(img.pixels[:], dtype=np.float32).reshape((h, w, 4))[::-1]  # flip Y to top-down
        bpy.data.images.remove(img)
        rows = entry["rows"]
        cols = entry["cols"]
        cw, ch = w // cols, h // rows
        picks = [0, max(1, (rows * cols) // 5), (rows * cols) // 2, min(rows * cols - 1, (rows * cols * 4) // 5)]
        for k, f_idx in enumerate(picks):
            rr, cc = f_idx // cols, f_idx % cols
            sub = arr[rr * ch:(rr + 1) * ch, cc * cw:(cc + 1) * cw]
            # Simple nearest/stride resize to `cell`
            yi = np.linspace(0, ch - 1, cell).astype(np.int32)
            xi = np.linspace(0, cw - 1, cell).astype(np.int32)
            sub_r = sub[np.ix_(yi, xi)]
            a = sub_r[..., 3:4]
            comp = sub_r[..., :3] * a + bg[None, None, :] * (1.0 - a)
            sheet[r_idx * cell:(r_idx + 1) * cell, k * cell:(k + 1) * cell, :3] = np.clip(comp, 0.0, 1.0)

    save_rgba_png(out_dir / "_preview_sheet.png", np.clip(sheet * 255.0 + 0.5, 0, 255).astype(np.uint8))
    print(f"[DONE] _preview_sheet.png ({n_rows}x4)", flush=True)


RECIPES = {
    "Explosion_Fireball": sim_explosion_fireball,
    "Smoke_Column_Dark": sim_smoke_column_dark,
    "Smoke_Puff_Grey": sim_smoke_puff_grey,
    "Dust_Burst_Tan": sim_dust_burst_tan,
    "Dust_Trail_Tan": sim_dust_trail_tan,
    "Muzzle_Smoke_White": sim_muzzle_smoke_white,
    "Fire_Loop": sim_fire_loop,
    "Smoke_Screen_White": sim_smoke_screen_white,
}


def main() -> None:
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    only: Optional[List[str]] = None
    out_dir = Path(__file__).resolve().parent / "flipbooks"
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
        print(f"=== Baking & rendering {name} ===", flush=True)
        t_sim = time.time()
        frames, cfg = fn()
        print(f"  [{name}] Mantaflow bake done in {time.time() - t_sim:.1f}s", flush=True)
        entry = render_atlas(name, frames, cfg["render"], cfg["meta"], out_dir, grid=8, cell=cell_size)
        existing_map[name] = entry

    if only is None or "Debris_Chunks" in only:
        print("=== Generating Debris_Chunks ===", flush=True)
        existing_map["Debris_Chunks"] = generate_debris_sheet(out_dir)

    ordered = [existing_map[k] for k in list(RECIPES.keys()) + ["Debris_Chunks"] if k in existing_map]
    manifest = {
        "schema_version": 1,
        "generator": "Tools/coh_vfx/generate_flipbooks.py (Blender 5.3 Mantaflow + NumPy multi-scatter raymarcher)",
        "normal_convention": "DirectX tangent space (R=+X right, G=-Y down, B=+Z toward camera, A=emissive heat mask)",
        "flipbooks": ordered,
    }
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    build_preview_sheet(out_dir, ordered)
    print(f"[ALL DONE] {len(ordered)} flipbooks in {time.time() - t_all:.1f}s -> {out_dir}", flush=True)


if __name__ == "__main__":
    main()
