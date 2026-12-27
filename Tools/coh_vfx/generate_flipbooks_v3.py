"""Generate high-contrast CoH-MW3-parity v3 combat VFX flipbooks.

Pure NumPy + zlib (runs directly via Blender's bundled Python or any Python 3 with NumPy):
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" Tools/coh_vfx/generate_flipbooks_v3.py

Fixes Rev 4 Rule 7 VFX blockers cleanly:
  a) Explosion_Fireball.png + _N.png (2048x2048, 8x8, 64f):
       Ground-anchored erupting fiery detonation filling 75-90% of each cell.
       Frames 0-4: blinding incandescent white-yellow flash core + jagged fiery spikes from y=0.72.
       Frames 5-22: roaring high-contrast curl-warped orange-red-yellow flame tongues ripping out
       of dense billowing dark charcoal-black soot-rimmed blast smoke (ZERO peach circles!).
       Frames 23-63: expanding cauliflower-edged dark charcoal/soot blast cloud billowing and
       shredding cleanly (ZERO smooth Gaussian ovals!).
       _N.png alpha = strict combustion heat ONLY on flame core pixels (0.0 on all smoke/soot).
  b) Fire_Loop.png + _N.png (2048x2048, 8x8, 64f):
       Seamless tall jagged flickering tongues of white-gold -> bright orange-red fire tapering
       upward into dark wisps (ZERO circular blobs, ZERO green speckles).
  c) Debris_Chunks.png + _N.png (1024x1024, 4x4, 16f):
       Frames 0-9: dark charcoal/brown jagged dirt clods & dark wood/metal splinters (NO grey hexagons).
       Frames 10-15: bright glowing tapered orange-gold hot sparks/embers (Heat=1.0 in _N alpha).
  d) Muzzle_Flash_Star.png + _N.png (1024x1024, 4x4, 16f):
       Crisp multi-point star-burst white-gold incandescent muzzle flash + dual side muzzle-brake
       flame jets on transparent black (Heat=1.0 in _N alpha). Added to manifest.json.
  e) Smoke_Column_Dark.png + _N.png:
       Sharpened dark charcoal-soot cauliflower contrast & crisp turbulent alpha fringe.
"""

from __future__ import annotations

import json
import math
import struct
import time
import zlib
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
OUT_DIR = SCRIPT_DIR / "flipbooks"
MANIFEST_PATH = OUT_DIR / "manifest.json"


# ---------------------------------------------------------------------------
# Pure-NumPy PNG Read / Write (RGBA8, zero external deps beyond NumPy)
# ---------------------------------------------------------------------------

def _png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    return (
        struct.pack(">I", len(data))
        + chunk_type
        + data
        + struct.pack(">I", zlib.crc32(chunk_type + data) & 0xFFFFFFFF)
    )


def save_rgba_png(path: Path, rgba_u8: np.ndarray) -> None:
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


def load_rgba_png(path: Path) -> np.ndarray:
    """Pure-Python/NumPy RGBA8 PNG decoder supporting all 5 PNG row filters."""
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", f"Invalid PNG: {path}"
    pos = 8
    w = h = bit_depth = color_type = 0
    idat_parts = []
    while pos < len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        ctype = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            w, h, bit_depth, color_type = struct.unpack(">IIBB", chunk[:10])
        elif ctype == b"IDAT":
            idat_parts.append(chunk)
        elif ctype == b"IEND":
            break
    assert bit_depth == 8 and color_type in (2, 6), f"Unsupported PNG format ({bit_depth}, {color_type}) in {path}"
    bpp = 4 if color_type == 6 else 3
    stride = w * bpp
    raw = zlib.decompress(b"".join(idat_parts))
    rows = np.frombuffer(raw, dtype=np.uint8).reshape(h, stride + 1)
    filters = rows[:, 0]
    pix = rows[:, 1:].copy()

    # Fast vectorized path if all rows use filter 0 (as produced by save_rgba_png)
    if np.all(filters == 0):
        out = pix.reshape(h, w, bpp)
    else:
        out_rows = np.zeros((h, stride), dtype=np.uint8)
        prev = np.zeros(stride, dtype=np.int32)
        for y in range(h):
            ft = int(filters[y])
            cur = pix[y].astype(np.int32)
            if ft == 0:
                recon = cur
            elif ft == 1:
                recon = cur.copy()
                for x in range(bpp, stride):
                    recon[x] = (recon[x] + recon[x - bpp]) & 0xFF
            elif ft == 2:
                recon = (cur + prev) & 0xFF
            elif ft == 3:
                recon = cur.copy()
                for x in range(stride):
                    a = recon[x - bpp] if x >= bpp else 0
                    recon[x] = (recon[x] + ((a + prev[x]) >> 1)) & 0xFF
            elif ft == 4:
                recon = cur.copy()
                for x in range(stride):
                    a = recon[x - bpp] if x >= bpp else 0
                    b = prev[x]
                    c = prev[x - bpp] if x >= bpp else 0
                    p = a + b - c
                    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                    pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                    recon[x] = (recon[x] + pr) & 0xFF
            else:
                raise ValueError(f"Unknown PNG filter {ft}")
            out_rows[y] = recon.astype(np.uint8)
            prev = recon
        out = out_rows.reshape(h, w, bpp)

    if bpp == 3:
        alpha = np.full((h, w, 1), 255, dtype=np.uint8)
        out = np.concatenate([out, alpha], axis=-1)
    return out.astype(np.float32) / 255.0


# ---------------------------------------------------------------------------
# Fast 2D & 3D Periodic Curl-Warped Turbulence Library (from v2)
# ---------------------------------------------------------------------------

def smoothstep(e0, e1, x: np.ndarray) -> np.ndarray:
    diff = e1 - e0
    safe_diff = np.where(np.abs(diff) < 1e-5, 1e-5, diff)
    t = np.clip((x - e0) / safe_diff, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def linear_to_srgb(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.0031308, x * 12.92, 1.055 * np.power(np.maximum(x, 1e-7), 1.0 / 2.4) - 0.055)


def srgb_to_linear(x: np.ndarray) -> np.ndarray:
    x = np.clip(x, 0.0, 1.0)
    return np.where(x <= 0.04045, x / 12.92, np.power((x + 0.055) / 1.055, 2.4))


def _normalize01(arr: np.ndarray) -> np.ndarray:
    mn = float(arr.min())
    mx = float(arr.max())
    return ((arr - mn) / max(mx - mn, 1e-6)).astype(np.float32)


def _smooth_periodic_2d(res: int, freq: int, rng: np.random.Generator) -> np.ndarray:
    grid = rng.random((freq, freq), dtype=np.float32)
    coords = np.linspace(0.0, float(freq), res, endpoint=False, dtype=np.float32)
    i0 = np.floor(coords).astype(np.int32) % freq
    i1 = (i0 + 1) % freq
    f = coords - np.floor(coords)
    f = f * f * (3.0 - 2.0 * f)
    out = grid[i0, :] * (1.0 - f[:, None]) + grid[i1, :] * f[:, None]
    out = out[:, i0] * (1.0 - f[None, :]) + out[:, i1] * f[None, :]
    return out.astype(np.float32)


def sample_periodic_2d(tex: np.ndarray, ux: np.ndarray, uy: np.ndarray) -> np.ndarray:
    ny, nx = tex.shape
    x = np.mod(ux, nx)
    y = np.mod(uy, ny)
    x0 = x.astype(np.int32) % nx
    y0 = y.astype(np.int32) % ny
    x1 = (x0 + 1) % nx
    y1 = (y0 + 1) % ny
    fx = x - x0
    fy = y - y0
    c0 = tex[y0, x0] * (1.0 - fx) + tex[y0, x1] * fx
    c1 = tex[y1, x0] * (1.0 - fx) + tex[y1, x1] * fx
    return (c0 * (1.0 - fy) + c1 * fy).astype(np.float32)


def build_2d_noise_bank(res: int = 256, seed: int = 3037):
    """Build crisp periodic 2D FBM, billow cauliflower, ridged flame wisps, and divergence-free curl warp."""
    rng = np.random.default_rng(seed)

    # Classic multi-octave FBM
    fbm = np.zeros((res, res), dtype=np.float32)
    amp = 0.50
    for freq in (4, 8, 16, 32, 64):
        fbm += amp * _smooth_periodic_2d(res, freq, rng)
        amp *= 0.52
    fbm = _normalize01(fbm)

    # Cauliflower billow (sharp pinched creases between puffy billows)
    billow = np.zeros((res, res), dtype=np.float32)
    amp = 0.52
    for freq in (4, 8, 16, 32, 64):
        n = _smooth_periodic_2d(res, freq, rng)
        b = 1.0 - np.abs(n * 2.0 - 1.0)
        billow += amp * (b ** 1.35)
        amp *= 0.50
    billow = _normalize01(billow)

    # Fine cellular-like turbulent flame ridge noise
    ridge = np.zeros((res, res), dtype=np.float32)
    amp = 0.54
    for freq in (5, 10, 20, 40, 80):
        n = _smooth_periodic_2d(res, min(freq, res // 2), rng)
        r = 1.0 - np.abs(n * 2.0 - 1.0)
        ridge += amp * (r * r)
        amp *= 0.52
    ridge = _normalize01(ridge)

    # Divergence-free 2D curl from scalar stream function psi
    psi = np.zeros((res, res), dtype=np.float32)
    amp = 0.55
    for freq in (3, 6, 12, 24):
        psi += amp * (_smooth_periodic_2d(res, freq, rng) - 0.5)
        amp *= 0.52
    dpsi_dy = (np.roll(psi, -1, axis=0) - np.roll(psi, 1, axis=0)) * 0.5
    dpsi_dx = (np.roll(psi, -1, axis=1) - np.roll(psi, 1, axis=1)) * 0.5
    curl_x = dpsi_dy
    curl_y = -dpsi_dx
    mag = np.sqrt(curl_x * curl_x + curl_y * curl_y).max() + 1e-6
    curl_x = (curl_x / mag).astype(np.float32)
    curl_y = (curl_y / mag).astype(np.float32)

    # Secondary curl at different seed for independent flame vs soot motion
    psi2 = np.zeros((res, res), dtype=np.float32)
    amp = 0.55
    for freq in (4, 8, 16, 32):
        psi2 += amp * (_smooth_periodic_2d(res, freq, rng) - 0.5)
        amp *= 0.52
    c2x = (np.roll(psi2, -1, axis=0) - np.roll(psi2, 1, axis=0)) * 0.5
    c2y = -(np.roll(psi2, -1, axis=1) - np.roll(psi2, 1, axis=1)) * 0.5
    mag2 = np.sqrt(c2x * c2x + c2y * c2y).max() + 1e-6
    curl2_x = (c2x / mag2).astype(np.float32)
    curl2_y = (c2y / mag2).astype(np.float32)

    return fbm, billow, ridge, curl_x, curl_y, curl2_x, curl2_y


print("[v3 INIT] Building 256x256 periodic FBM / cauliflower / flame-ridge / curl-warp bank...", flush=True)
t0_init = time.time()
N_FBM, N_BILLOW, N_RIDGE, N_CX, N_CY, N_C2X, N_C2Y = build_2d_noise_bank(256, seed=3037)
NRES = float(N_FBM.shape[0])
print(f"[v3 INIT] Noise bank ready in {time.time() - t0_init:.2f}s", flush=True)


def dilate_edge_rgb(rgba_f: np.ndarray, passes: int = 5) -> np.ndarray:
    """Bleed valid RGB into transparent pixels to prevent dark mip borders on translucent sprites."""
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


def height_to_dx_normal(height: np.ndarray, mask: np.ndarray, strength: float = 2.6) -> np.ndarray:
    """Convert scalar height/thickness map to DirectX tangent-space normal RGB in [0, 1]."""
    gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5 * strength
    gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5 * strength
    # In top-down image coords: +X is right, +Y is down; DirectX normal G=-Y_up = +Y_down!
    nx = -gx * mask
    ny = gy * mask
    nz = np.ones_like(nx)
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-6)
    nx *= inv_len
    ny *= inv_len
    nz *= inv_len
    nrm = np.empty(height.shape + (3,), dtype=np.float32)
    nrm[..., 0] = nx * 0.5 + 0.5
    nrm[..., 1] = ny * 0.5 + 0.5
    nrm[..., 2] = np.clip(nz, 0.0, 1.0) * 0.5 + 0.5
    return nrm


def blackbody_fire_rgb(temp: np.ndarray) -> np.ndarray:
    """Physically-inspired pure combustion blackbody ramp (linear RGB):
    Strictly R >= G >= B everywhere -> ZERO green speckles, vivid incandescent yellow/orange/crimson!"""
    t = np.clip(temp, 0.0, 1.0)
    # Piecewise smoothstops:
    # 0.00 -> dark charcoal (0.04, 0.02, 0.01)
    # 0.28 -> deep fiery red (0.72, 0.06, 0.004)
    # 0.55 -> vivid orange (1.00, 0.34, 0.02)
    # 0.78 -> hot gold-yellow (1.00, 0.78, 0.16)
    # 1.00 -> incandescent white-yellow (1.00, 0.98, 0.84)
    t_g1 = np.maximum((t - 0.22) / 0.33, 0.0)
    t_b1 = np.maximum((t - 0.58) / 0.24, 0.0)
    t_b2 = np.maximum((t - 0.82) / 0.18, 0.0)
    r = np.where(t < 0.28, 0.04 + (t / 0.28) * 0.68,
        np.where(t < 0.55, 0.72 + ((t - 0.28) / 0.27) * 0.28, 1.0))
    g = np.where(t < 0.22, 0.015 * (t / 0.22),
        np.where(t < 0.55, 0.015 + np.power(t_g1, 1.45) * 0.325,
        np.where(t < 0.80, 0.34 + ((t - 0.55) / 0.25) * 0.46,
                 0.80 + ((t - 0.80) / 0.20) * 0.19)))
    b = np.where(t < 0.58, 0.006 * (t / 0.58),
        np.where(t < 0.82, 0.006 + np.power(t_b1, 1.6) * 0.184,
                 0.19 + np.power(t_b2, 1.2) * 0.68))
    rgb = np.stack([r, g, b], axis=-1).astype(np.float32)
    # Hard guarantee R >= G >= B (impossible to ever produce green tint!)
    rgb[..., 1] = np.minimum(rgb[..., 1], rgb[..., 0])
    rgb[..., 2] = np.minimum(rgb[..., 2], rgb[..., 1])
    return np.clip(rgb, 0.0, 1.0)


# ---------------------------------------------------------------------------
# (a) Explosion_Fireball (2048x2048, 8x8, 64 frames)
# ---------------------------------------------------------------------------

def generate_explosion_fireball(out_dir: Path, cell: int = 256) -> Dict:
    t0 = time.time()
    rows, cols = 8, 8
    n_frames = rows * cols
    atlas_c = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)
    atlas_n = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)

    # Pixel coordinates: u in [-1, 1] left->right, v_px in [0, 1] top->bottom
    u_lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    v_lin = np.linspace(0.0, 1.0, cell, dtype=np.float32)
    uu, vv = np.meshgrid(u_lin, v_lin)

    # Ground-anchored detonation origin at bottom-center (u=0.0, v=0.68)
    ay = 0.68
    dx0 = uu
    dy0 = (vv - ay) * 2.0
    ang = np.arctan2(-dy0, dx0)
    rad0 = np.sqrt(dx0 * dx0 + dy0 * dy0)

    # Asymmetric multi-lobe cauliflower explosion skeleton (large, overlapping billowing clouds + roaring core!)
    # (u_dir, v_up_speed, radius_scale, phase, heat_bias, start_delay)
    lobes = [
        (0.00,  0.34, 0.68, 0.0,  1.00, 0.00),  # Primary rising central core
        (-0.32, 0.30, 0.54, 1.3,  0.88, 0.01),  # Upper-left billowing cauliflower lobe
        (0.34,  0.32, 0.56, 2.5,  0.90, 0.01),  # Upper-right erupting lobe
        (-0.48, 0.08, 0.44, 3.7,  0.65, 0.02),  # Low left soot-rimmed blast roll
        (0.50,  0.07, 0.45, 4.9,  0.68, 0.02),  # Low right soot-rimmed blast roll
        (-0.18, 0.56, 0.48, 0.8,  0.92, 0.03),  # High left billowing crown
        (0.20,  0.60, 0.50, 2.1,  0.94, 0.02),  # High right billowing crown
        (0.02,  0.72, 0.44, 5.4,  0.82, 0.04),  # Tall turbulent crown plume
        (-0.16, 0.02, 0.44, 1.8,  0.78, 0.00),  # Anchored base billow left
        (0.18,  0.00, 0.44, 3.2,  0.78, 0.00),  # Anchored base billow right
    ]

    # Sharp jagged flash spikes for frames 0..8
    rng_sp = np.random.default_rng(7711)
    n_spikes = 14
    spike_angles = np.linspace(-0.22, math.pi + 0.22, n_spikes) + rng_sp.uniform(-0.08, 0.08, n_spikes)
    spike_lens = rng_sp.uniform(0.62, 1.08, n_spikes)
    spike_widths = rng_sp.uniform(0.075, 0.145, n_spikes)

    # Soft safe border inside each cell so sprite NEVER clips cleanly against quad edge
    safe_edge = (
        smoothstep(0.0, 0.085, 1.0 - np.abs(uu))
        * smoothstep(0.0, 0.075, vv)
        * smoothstep(0.0, 0.10, 1.0 - vv)
    )

    for f in range(n_frames):
        t = f / float(n_frames - 1)  # 0.0 .. 1.0
        # Fast initial expansion (fills 75-90% of cell by frame 4!), billowing slowly outward later
        expand = 0.72 + 0.46 * (1.0 - math.exp(-t * 7.5)) + 0.08 * t
        rise_scale = 0.30 + 0.82 * (t ** 0.72)

        # Multi-scale curl-warped turbulence advecting outward & upward from ground anchor
        scroll_up = t * NRES * 1.25
        nu = (uu + 1.0) * (NRES * 0.52)
        nv = vv * (NRES * 0.52)

        cx1 = sample_periodic_2d(N_CX, nu * 0.90, nv * 0.90 + scroll_up * 0.42)
        cy1 = sample_periodic_2d(N_CY, nu * 0.90, nv * 0.90 + scroll_up * 0.42)
        cx2 = sample_periodic_2d(N_C2X, nu * 1.95 + cx1 * 16.0, nv * 1.95 + scroll_up * 0.75 + cy1 * 16.0)
        cy2 = sample_periodic_2d(N_C2Y, nu * 1.95 + cx1 * 16.0, nv * 1.95 + scroll_up * 0.75 + cy1 * 16.0)

        warp_amp = 0.09 + 0.14 * float(smoothstep(0.0, 0.45, np.array(t)))
        wu = uu + (cx1 * 0.74 + cx2 * 0.30) * warp_amp
        wv = vv + (cy1 * 0.74 + cy2 * 0.30) * warp_amp

        # Puffy cauliflower billows (nb_lo dominates shape, nb_hi adds crisp crags, nr_fl drives roaring flames!)
        nb_lo = sample_periodic_2d(N_BILLOW, (wu + 1.0) * NRES * 0.68, wv * NRES * 0.68 + scroll_up * 0.55)
        nb_hi = sample_periodic_2d(N_BILLOW, (wu + 1.0) * NRES * 1.55 + cx2 * 12.0, wv * NRES * 1.55 + scroll_up * 0.95 + cy2 * 12.0)
        nr_fl = sample_periodic_2d(N_RIDGE, (wu + 1.0) * NRES * 1.65 + cx1 * 20.0, wv * NRES * 1.65 + scroll_up * 1.45 + cy1 * 16.0)
        nr_wisp = sample_periodic_2d(N_RIDGE, (wu + 1.0) * NRES * 2.55 + cx2 * 14.0, wv * NRES * 2.55 + scroll_up * 1.15)

        cauli = 0.68 * nb_lo + 0.32 * nb_hi

        # Accumulate erupting multi-lobe volumetric density & smooth volumetric height (for puffy 3D shading!)
        smoke_field = np.zeros((cell, cell), dtype=np.float32)
        fire_field = np.zeros((cell, cell), dtype=np.float32)
        lobe_dome = np.zeros((cell, cell), dtype=np.float32)

        for lu, lv_up, lr, lph, lheat, ldel in lobes:
            lt = max(0.0, t - ldel)
            cx_l = lu * expand * (0.70 + 0.28 * math.sin(lph + t * 2.6)) + 0.03 * math.sin(lph + t * 4.2)
            cy_l = ay - lv_up * rise_scale * 0.50 - 0.05 * lt
            rad_l = lr * (0.58 + 0.54 * (1.0 - math.exp(-(lt + 0.06) * 5.8))) * (1.0 + 0.16 * t)

            dlx = (wu - cx_l)
            dly = (wv - cy_l) * 1.75
            d = np.sqrt(dlx * dlx + dly * dly) / max(rad_l, 0.08)

            # Cauliflower billow contour (crisp lumpy clouds, NEVER a smooth circle or cloth sheet!)
            edge_jit = 0.64 + 0.66 * cauli + 0.22 * (nr_fl - 0.5)
            l_dens = 1.0 - smoothstep(0.24 * edge_jit, 1.04 * edge_jit, d)
            l_core = 1.0 - smoothstep(0.06, 0.76 * edge_jit, d)
            # Smooth 3D spherical puff dome per lobe so self-shadowing looks like real 3D billowing smoke!
            dome_d = np.clip(1.0 - (d / np.maximum(edge_jit, 0.35)) ** 2, 0.0, 1.0)
            l_dome = np.sqrt(dome_d) * (0.72 + 0.42 * nb_lo)

            smoke_field = np.maximum(smoke_field, l_dens)
            fire_field = np.maximum(fire_field, l_core * lheat)
            lobe_dome = np.maximum(lobe_dome, l_dome)

        # --- Stage 1 (Frames 0-7): Blinding incandescent blast flash + jagged fiery spikes ---
        spike_mask = np.zeros((cell, cell), dtype=np.float32)
        flash_env = float(1.0 - smoothstep(0.03, 0.16, np.array(t)))
        if flash_env > 0.005:
            spike_reach = float(0.68 + 0.45 * smoothstep(0.0, 0.08, np.array(t)))
            for sa, sl, sw in zip(spike_angles, spike_lens, spike_widths):
                da = np.abs(np.arctan2(np.sin(ang - sa), np.cos(ang - sa)))
                ray_w = sw * (0.72 + 0.55 * nr_fl) * np.clip(1.0 - rad0 * 0.52, 0.28, 1.0)
                ang_m = 1.0 - smoothstep(0.0, ray_w, da)
                len_m = 1.0 - smoothstep(0.08, sl * spike_reach * (0.80 + 0.38 * nr_fl), rad0)
                spike_mask = np.maximum(spike_mask, ang_m * len_m)
            core_r = float(0.56 + 0.28 * smoothstep(0.0, 0.08, np.array(t)))
            core_flash = (1.0 - smoothstep(0.08, core_r * (0.78 + 0.42 * nr_fl), rad0)) * (1.0 - smoothstep(0.68, 0.90, vv))
            spike_mask = np.clip(np.maximum(spike_mask, core_flash * 1.15) * flash_env, 0.0, 1.0)

        # --- Stage 2 (Frames 5-22): Roaring curl-warped orange-red-yellow flame tongues ripping out of dark charcoal soot ---
        fire_env = float(1.0 - smoothstep(0.24, 0.52, np.array(t)))
        # Thick billowing charcoal soot pockets wrap the outer rim & weave through the fireball!
        outer_soot_rim = smoothstep(0.32, 0.78, rad0 / max(expand, 0.5)) * (0.45 + 0.55 * nb_lo)
        soot_pockets = np.clip(smoothstep(0.22, 0.68, 1.0 - nr_fl * 0.62 - nb_hi * 0.38) + outer_soot_rim * 0.55, 0.0, 1.0)
        soot_grow = float(smoothstep(0.02, 0.28, np.array(t)))

        raw_temp = fire_field * (0.65 + 0.85 * nr_fl) * (0.78 + 0.44 * nb_hi)
        raw_temp = np.maximum(0.0, raw_temp * (1.0 - 0.68 * soot_grow * soot_pockets))
        raw_temp = np.maximum(raw_temp * fire_env * 1.42, spike_mask * 1.48)
        ember_cracks = np.maximum(0.0, (nr_fl - 0.56) * 2.6) * fire_field * float(1.0 - smoothstep(0.30, 0.52, np.array(t)))
        fire_temp = np.clip(np.maximum(raw_temp, ember_cracks * 0.90), 0.0, 1.0)

        # --- Dense Dark Charcoal / Soot Blast Cloud (cauliflower billowing + late shredding, ZERO detached base stripe!) ---
        # Expand smoke slightly wider than fire so dark soot visibly frames the roaring orange fireball (ref3/ref5/ref7!)
        smoke_raw = smoke_field

        erode_amt = 0.22 + 0.50 * float(smoothstep(0.42, 1.0, np.array(t)))
        core_protect = smoothstep(0.50, 0.92, smoke_raw) * (1.0 - 0.68 * float(smoothstep(0.54, 1.0, np.array(t))))
        smoke_dens = np.maximum(0.0, smoke_raw * (0.80 + 0.64 * cauli) - (1.0 - nr_wisp) * erode_amt * (1.0 - 0.55 * core_protect))

        diss_fade = float(1.0 - smoothstep(0.68, 0.99, np.array(t)))
        smoke_dens *= (0.45 + 0.55 * diss_fade)
        if t > 0.68:
            ft_d = (t - 0.68) / 0.32
            smoke_dens = np.maximum(0.0, smoke_dens * (1.0 - ft_d * 0.92) - ft_d * 0.24 * (1.0 - nr_wisp))

        # Smooth rounded ground cutoff (ZERO flat horizontal bar!)
        ground_fade = 1.0 - smoothstep(0.74 - 0.08 * nb_lo, 0.92, vv)
        smoke_dens *= safe_edge * ground_fade
        fire_temp *= safe_edge * ground_fade

        # Smooth volumetric 3D billow lighting (uses smooth dome gradient + soft cauliflower AO -> puffy clouds, NOT cloth wrinkles!)
        dome_smooth = (
            lobe_dome
            + np.roll(lobe_dome, 4, axis=0) + np.roll(lobe_dome, -4, axis=0)
            + np.roll(lobe_dome, 4, axis=1) + np.roll(lobe_dome, -4, axis=1)
        ) * 0.2
        gx_s = (np.roll(dome_smooth, -4, axis=1) - np.roll(dome_smooth, 4, axis=1)) * 0.5
        gy_s = (np.roll(dome_smooth, -4, axis=0) - np.roll(dome_smooth, 4, axis=0)) * 0.5
        # Sun from upper-right (+0.6, -0.8 in top-down image coords) + strong upper-crown brightness & deep shadowed underbelly
        sun_lit = np.clip(
            0.34
            + (-gx_s * 0.85 + gy_s * 0.95) * 1.45
            + (nb_lo - 0.48) * 0.68
            + (nb_hi - 0.50) * 0.22
            + (0.60 - vv) * 0.36,
            0.0, 1.0,
        )

        # High-contrast dark charcoal-black soot shadows vs warm desert-ash sunlit crowns
        soot_shadow = np.array([0.015, 0.014, 0.015], dtype=np.float32)
        soot_lit = np.array([0.19, 0.16, 0.135], dtype=np.float32)
        smoke_rgb = soot_shadow[None, None, :] + (soot_lit - soot_shadow)[None, None, :] * (sun_lit ** 1.45)[..., None]

        # Subtle warm internal fire bounce on dark soot immediately bordering active flames
        f_blur = 0.25 * (
            np.roll(fire_temp, 7, axis=0) + np.roll(fire_temp, -7, axis=0)
            + np.roll(fire_temp, 7, axis=1) + np.roll(fire_temp, -7, axis=1)
        )
        smoke_rgb += np.array([0.32, 0.085, 0.01], dtype=np.float32)[None, None, :] * (f_blur * (1.0 - fire_temp) * 0.62)[..., None]

        # Composite roaring incandescent flame over/through dark charcoal soot
        fire_rgb = blackbody_fire_rgb(fire_temp)
        fire_blend = smoothstep(0.18, 0.54, fire_temp)
        final_lin = smoke_rgb * (1.0 - fire_blend[..., None]) + fire_rgb * fire_blend[..., None]

        smoke_alpha = np.clip(smoke_dens * 2.40, 0.0, 1.0)
        fire_alpha = smoothstep(0.08, 0.34, fire_temp)
        alpha = np.clip(np.maximum(smoke_alpha, fire_alpha), 0.0, 1.0)
        alpha = np.where(alpha < 0.015, 0.0, alpha)

        # Strict high-contrast combustion heat mask in _N.png Alpha (0.0 on ALL smoke/soot pixels!)
        heat_mask = smoothstep(0.36, 0.78, fire_temp) * smoothstep(0.20, 0.45, alpha)

        srgb = linear_to_srgb(np.clip(final_lin, 0.0, 1.0))
        rgba_f = np.concatenate([srgb, alpha[..., None]], axis=-1)
        rgba_f = dilate_edge_rgb(rgba_f, passes=5)

        nrm_rgb = height_to_dx_normal(dome_smooth * 0.85 + cauli * 0.25 + fire_temp * 0.25, smoothstep(0.02, 0.25, alpha), strength=2.6)
        nrm_f = np.concatenate([nrm_rgb, np.clip(heat_mask, 0.0, 1.0)[..., None]], axis=-1)

        r, c = f // cols, f % cols
        atlas_c[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(rgba_f * 255.0 + 0.5, 0, 255).astype(np.uint8)
        atlas_n[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(nrm_f * 255.0 + 0.5, 0, 255).astype(np.uint8)

    save_rgba_png(out_dir / "Explosion_Fireball.png", atlas_c)
    save_rgba_png(out_dir / "Explosion_Fireball_N.png", atlas_n)
    print(f"[v3 DONE] Explosion_Fireball (2048x2048, 64f) in {time.time() - t0:.1f}s", flush=True)
    return {
        "name": "Explosion_Fireball",
        "file": "Explosion_Fireball.png",
        "normal_file": "Explosion_Fireball_N.png",
        "rows": 8,
        "cols": 8,
        "frames": 64,
        "resolution": rows * cell,
        "cell_size": cell,
        "emissive_mask_in_normal_alpha": True,
        "fps": 60.0,
        "duration_sec": 1.07,
        "loop": False,
        "is_ground_aligned": False,
        "sim_source": "CoH v3 curl-warped multi-lobe erupting fireball + charcoal soot",
    }


# ---------------------------------------------------------------------------
# (b) Fire_Loop (2048x2048, 8x8, 64 frames, seamless loop)
# ---------------------------------------------------------------------------

def generate_fire_loop(out_dir: Path, cell: int = 256) -> Dict:
    t0 = time.time()
    rows, cols = 8, 8
    n_frames = rows * cols
    atlas_c = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)
    atlas_n = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)

    u_lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    v_lin = np.linspace(0.0, 1.0, cell, dtype=np.float32)
    uu, vv = np.meshgrid(u_lin, v_lin)
    # h = 0 at base (vv=0.90), h = 1 at top (vv=0.06)
    h = np.clip((0.90 - vv) / 0.84, 0.0, 1.0)

    # 5 asymmetric tall flickering flame spires (u_base, width, height, sway_amp, phase)
    spires = [
        (0.00,  0.34, 0.94, 0.08, 0.0),
        (-0.28, 0.24, 0.74, 0.09, 1.7),
        (0.26,  0.25, 0.78, 0.08, 3.2),
        (-0.46, 0.16, 0.48, 0.07, 4.6),
        (0.45,  0.17, 0.52, 0.07, 5.5),
    ]

    safe_edge = (
        smoothstep(0.0, 0.08, 1.0 - np.abs(uu))
        * smoothstep(0.0, 0.06, vv)
        * smoothstep(0.0, 0.07, 1.0 - vv)
    )

    for f in range(n_frames):
        ft = f / float(n_frames)  # Exact periodic [0, 1)
        ph = 2.0 * math.pi * ft
        # Exact 2-tile upward scroll per loop cycle -> 100% seamless!
        sc_y = 2.0 * NRES * ft

        nu = (uu + 1.0) * (NRES * 0.65)
        nv = vv * (NRES * 0.52)

        # Curl warp increasing with height so base stays anchored while upper tongues whip & lick!
        cx = sample_periodic_2d(N_CX, nu * 1.15, nv * 0.85 + sc_y * 0.5)
        cy = sample_periodic_2d(N_CY, nu * 1.15, nv * 0.85 + sc_y * 0.5)
        w_amp = 0.06 + 0.19 * (h ** 1.15)
        wu = uu + cx * w_amp + 0.055 * np.sin(h * 5.2 - ph * 2.0) * (h ** 0.8)
        wv = vv + cy * w_amp * 0.45

        # Vertically stretched ridged flame turbulence (sharp flickering vertical tongues!)
        nr1 = sample_periodic_2d(N_RIDGE, (wu + 1.0) * NRES * 1.45, wv * NRES * 0.68 + sc_y)
        nr2 = sample_periodic_2d(N_RIDGE, (wu + 1.0) * NRES * 2.85 + cx * 14.0, wv * NRES * 1.25 + sc_y * 2.0)
        nb1 = sample_periodic_2d(N_BILLOW, (wu + 1.0) * NRES * 1.20, wv * NRES * 0.75 + sc_y)
        fl_tex = 0.58 * nr1 + 0.42 * nr2

        flame_field = np.zeros((cell, cell), dtype=np.float32)
        for su, sw, sh, sway, sph in spires:
            # Flickering height & sway per spire
            h_cur = sh * (0.86 + 0.16 * math.sin(ph * 2.0 + sph) + 0.08 * math.cos(ph * 3.0 - sph))
            u_cur = su + sway * np.sin(h * 4.5 - ph * 2.0 + sph) * h
            # Taper sharply upward from wide burning base to razor-sharp licking tip
            taper_w = sw * np.power(np.clip(1.0 - (h / max(h_cur, 0.2)), 0.0, 1.0), 0.78) + 0.025
            du = np.abs(wu - u_cur) / np.maximum(taper_w, 0.02)
            # Jagged horizontal tongues + vertical lick erosion
            tongue_edge = 0.55 + 0.88 * fl_tex
            s_mask = (1.0 - smoothstep(0.18 * tongue_edge, 1.02 * tongue_edge, du))
            top_cut = 1.0 - smoothstep(h_cur * (0.42 + 0.45 * fl_tex), h_cur * (0.94 + 0.14 * fl_tex), h)
            # Rounded organic burning base (curves up softly at flanks -> ZERO flat horizontal bottom edge!)
            base_curve = 0.04 + 0.14 * (wu * wu) + 0.08 * (1.0 - nb1)
            bot_cut = smoothstep(base_curve, base_curve + 0.14, h)
            flame_field = np.maximum(flame_field, s_mask * top_cut * bot_cut)

        # Carve dark holes & detached flickering licks in upper half
        carve = (0.28 + 0.48 * h) * (1.0 - fl_tex)
        flame_temp = np.clip(flame_field * (0.82 + 0.72 * fl_tex) - carve, 0.0, 1.0)
        # Boost incandescent white-gold base heart
        base_core = (1.0 - smoothstep(0.0, 0.42, np.abs(wu))) * smoothstep(0.06 + 0.10 * (wu * wu), 0.20, h) * (1.0 - smoothstep(0.28, 0.62, h)) * (0.65 + 0.50 * fl_tex)
        flame_temp = np.clip(np.maximum(flame_temp, base_core * 1.15), 0.0, 1.0) * safe_edge

        # Subtle dark charcoal smoke wisps curling off the upper flame tips (ZERO green!)
        smoke_wisp = (
            (1.0 - smoothstep(0.12, 0.62, np.abs(wu - 0.06 * h)))
            * smoothstep(0.32, 0.75, h)
            * (1.0 - smoothstep(0.75, 0.99, h))
            * np.clip((nb1 * 0.7 + nr1 * 0.3 - 0.36) * 2.2, 0.0, 1.0)
            * safe_edge
        )

        fire_rgb = blackbody_fire_rgb(flame_temp)
        wisp_rgb = np.array([0.055, 0.050, 0.048], dtype=np.float32)[None, None, :]

        fire_a = smoothstep(0.08, 0.36, flame_temp)
        wisp_a = np.clip(smoke_wisp * 0.55, 0.0, 0.55)
        alpha = np.clip(np.maximum(fire_a, wisp_a), 0.0, 1.0)
        alpha = np.where(alpha < 0.015, 0.0, alpha)

        # Blend pure blackbody flame over dark wisps
        fire_dom = smoothstep(0.12, 0.42, flame_temp)
        final_lin = wisp_rgb * (1.0 - fire_dom[..., None]) + fire_rgb * fire_dom[..., None]

        # Strict combustion heat ONLY on flame pixels (0.0 on smoke wisps!)
        heat = smoothstep(0.22, 0.68, flame_temp) * smoothstep(0.15, 0.40, fire_a)

        srgb = linear_to_srgb(np.clip(final_lin, 0.0, 1.0))
        rgba_f = np.concatenate([srgb, alpha[..., None]], axis=-1)
        rgba_f = dilate_edge_rgb(rgba_f, passes=4)

        nrm_rgb = height_to_dx_normal(flame_temp * 0.8 + smoke_wisp * 0.3, smoothstep(0.02, 0.25, alpha), strength=2.4)
        nrm_f = np.concatenate([nrm_rgb, np.clip(heat, 0.0, 1.0)[..., None]], axis=-1)

        r, c = f // cols, f % cols
        atlas_c[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(rgba_f * 255.0 + 0.5, 0, 255).astype(np.uint8)
        atlas_n[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(nrm_f * 255.0 + 0.5, 0, 255).astype(np.uint8)

    save_rgba_png(out_dir / "Fire_Loop.png", atlas_c)
    save_rgba_png(out_dir / "Fire_Loop_N.png", atlas_n)
    print(f"[v3 DONE] Fire_Loop (2048x2048, 64f) in {time.time() - t0:.1f}s", flush=True)
    return {
        "name": "Fire_Loop",
        "file": "Fire_Loop.png",
        "normal_file": "Fire_Loop_N.png",
        "rows": 8,
        "cols": 8,
        "frames": 64,
        "resolution": rows * cell,
        "cell_size": cell,
        "emissive_mask_in_normal_alpha": True,
        "fps": 24.0,
        "duration_sec": 2.67,
        "loop": True,
        "is_ground_aligned": False,
        "sim_source": "CoH v3 seamless tall flickering blackbody flame tongues",
    }


# ---------------------------------------------------------------------------
# (c) Debris_Chunks (1024x1024, 4x4, 16 frames: 0-9 dark clods/splinters, 10-15 glowing hot sparks)
# ---------------------------------------------------------------------------

def generate_debris_chunks(out_dir: Path, cell: int = 256) -> Dict:
    t0 = time.time()
    rows, cols = 4, 4
    atlas_c = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)
    atlas_n = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)

    u_lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    uu, vv = np.meshgrid(u_lin, u_lin)
    rng = np.random.default_rng(9041)

    for idx in range(16):
        r, c = idx // cols, idx % cols
        if idx < 10:
            # --- Frames 0-9: Dark charcoal/brown jagged dirt clods & dark wood/metal splinters ---
            is_splinter = (idx >= 5)
            rot = rng.uniform(0.0, math.pi * 2.0)
            ca, sa = math.cos(rot), math.sin(rot)
            rx = uu * ca - vv * sa
            ry = uu * sa + vv * ca

            # Aspect ratio: rocky clods irregular 1:1.3, splinters long jagged 1:2.8..3.8
            ax_s = rng.uniform(0.62, 0.78) if is_splinter else rng.uniform(0.52, 0.72)
            ay_s = rng.uniform(0.17, 0.28) if is_splinter else rng.uniform(0.38, 0.58)
            nx_p = rx / ax_s
            ny_p = ry / ay_s
            ang_p = np.arctan2(ny_p, nx_p)
            rad_p = np.sqrt(nx_p * nx_p + ny_p * ny_p)

            # High-frequency concave jagged silhouette (NO smooth hexagon!)
            n_harm = 7
            r_bound = np.ones_like(ang_p)
            for k in range(2, 2 + n_harm):
                amp_k = rng.uniform(0.06, 0.22) / (1.0 + 0.35 * (k - 2))
                ph_k = rng.uniform(0.0, 2.0 * math.pi)
                r_bound += amp_k * np.cos(k * ang_p + ph_k)
            # Sample turbulent noise for craggy fractured edges
            off_x = rng.uniform(0.0, NRES)
            off_y = rng.uniform(0.0, NRES)
            crag = sample_periodic_2d(N_RIDGE, (uu + 1.0) * NRES * 1.8 + off_x, (vv + 1.0) * NRES * 1.8 + off_y)
            micro = sample_periodic_2d(N_FBM, (uu + 1.0) * NRES * 3.8 + off_y, (vv + 1.0) * NRES * 3.8 + off_x)
            r_bound = np.clip(r_bound + (crag - 0.5) * 0.34, 0.35, 1.35)

            signed = r_bound - rad_p
            alpha = smoothstep(-0.025, 0.035, signed)
            # Craggy 3D bevel + surface grit height
            bevel = np.clip(signed / 0.45, 0.0, 1.0) ** 0.55
            height = bevel * (0.65 + 0.45 * crag + 0.25 * micro) * alpha

            # Sunlit crag shading from upper-right
            gx = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 4.5
            gy = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 4.5
            lit = np.clip(0.55 + (-gx * 0.65 + gy * 0.75) * 0.55 + (micro - 0.5) * 0.28, 0.12, 1.25)

            # Dark charcoal / burnt earth / dark wood / charred metal palette (ZERO light grey!)
            palettes = [
                (0.075, 0.058, 0.042),  # Dark desert dirt clod
                (0.055, 0.048, 0.044),  # Charred charcoal clod
                (0.095, 0.072, 0.050),  # Scorched ochre earth lump
                (0.042, 0.040, 0.042),  # Soot-black blast rock
                (0.082, 0.064, 0.045),  # Dark mud/earth clod
                (0.070, 0.050, 0.034),  # Charred timber splinter
                (0.048, 0.046, 0.048),  # Dark twisted shrapnel shard
                (0.085, 0.052, 0.032),  # Burnt dark wood shard
                (0.052, 0.044, 0.038),  # Rusted dark metal splinter
                (0.062, 0.052, 0.042),  # Scorched rubble shard
            ]
            base_col = np.array(palettes[idx], dtype=np.float32)
            # Add dark soot speckling
            soot_var = 0.68 + 0.62 * micro
            lin_rgb = np.clip(base_col[None, None, :] * lit[..., None] * soot_var[..., None], 0.0, 1.0)

            srgb = linear_to_srgb(lin_rgb)
            rgba_f = np.concatenate([srgb, alpha[..., None]], axis=-1)
            rgba_f = dilate_edge_rgb(rgba_f, passes=4)
            nrm_rgb = height_to_dx_normal(height, alpha, strength=4.2)
            heat = np.zeros((cell, cell), dtype=np.float32)
            nrm_f = np.concatenate([nrm_rgb, heat[..., None]], axis=-1)
        else:
            # --- Frames 10-15: Bright glowing tapered orange-gold hot sparks & embers (Heat=1.0!) ---
            spark_i = idx - 10
            # Diagonal/varied streak angles + crisp tapered hot comet/spark shape
            ang_s = rng.uniform(-0.75, 0.75) + (spark_i - 2.5) * 0.35
            ca, sa = math.cos(ang_s), math.sin(ang_s)
            rx = uu * ca - vv * sa
            ry = uu * sa + vv * ca
            # Slight graceful ballistic curve on spark streak
            curve = rng.uniform(-0.14, 0.14)
            ry_c = ry - curve * (rx * rx)

            # Tapered spark: bright hot teardrop head at +rx, razor-sharp trailing ember tail to -rx
            len_f = rng.uniform(0.62, 0.84)
            wid_f = rng.uniform(0.075, 0.125)
            # Map rx in [-len_f, +len_f*0.45] -> t_along in [0 tail .. 1 head]
            t_along = np.clip((rx + len_f) / (len_f * 1.45), 0.0, 1.0)
            in_len = smoothstep(0.0, 0.18, t_along) * (1.0 - smoothstep(0.86, 1.0, t_along))
            # Width swells near hot nose, tapers cleanly to tail
            local_w = wid_f * (0.22 + 0.95 * np.power(t_along, 0.65)) * (1.0 - 0.55 * smoothstep(0.84, 1.0, t_along))
            core_y = np.exp(-((ry_c / np.maximum(local_w, 0.015)) ** 2) * 2.2)
            # Subtle hot micro-spatter flecks around primary spark on alternating frames
            spark_val = in_len * core_y
            if spark_i % 2 == 1:
                for _ in range(3):
                    fx = rng.uniform(-0.45, 0.35)
                    fy = rng.uniform(-0.28, 0.28)
                    fr = rng.uniform(0.04, 0.08)
                    d_f = np.sqrt((rx - fx) ** 2 / (fr * 2.4) ** 2 + (ry - fy) ** 2 / (fr * 0.85) ** 2)
                    spark_val = np.maximum(spark_val, (1.0 - smoothstep(0.15, 1.0, d_f)) * 0.85)

            temp = np.clip(spark_val * (0.65 + 0.55 * t_along), 0.0, 1.0)
            lin_rgb = blackbody_fire_rgb(np.clip(temp * 1.18, 0.0, 1.0))
            alpha = smoothstep(0.04, 0.32, spark_val)
            alpha = np.where(alpha < 0.015, 0.0, alpha)
            # Heat = 1.0 strictly on spark pixels!
            heat = smoothstep(0.08, 0.35, spark_val)

            srgb = linear_to_srgb(lin_rgb)
            rgba_f = np.concatenate([srgb, alpha[..., None]], axis=-1)
            rgba_f = dilate_edge_rgb(rgba_f, passes=3)
            nrm_rgb = np.zeros((cell, cell, 3), dtype=np.float32)
            nrm_rgb[..., 0] = 0.5
            nrm_rgb[..., 1] = 0.5
            nrm_rgb[..., 2] = 1.0
            nrm_f = np.concatenate([nrm_rgb, heat[..., None]], axis=-1)

        atlas_c[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(rgba_f * 255.0 + 0.5, 0, 255).astype(np.uint8)
        atlas_n[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(nrm_f * 255.0 + 0.5, 0, 255).astype(np.uint8)

    save_rgba_png(out_dir / "Debris_Chunks.png", atlas_c)
    save_rgba_png(out_dir / "Debris_Chunks_N.png", atlas_n)
    print(f"[v3 DONE] Debris_Chunks (1024x1024, 16f) in {time.time() - t0:.1f}s", flush=True)
    return {
        "name": "Debris_Chunks",
        "file": "Debris_Chunks.png",
        "normal_file": "Debris_Chunks_N.png",
        "rows": 4,
        "cols": 4,
        "frames": 16,
        "resolution": rows * cell,
        "cell_size": cell,
        "fps": 0.0,
        "duration_sec": 0.0,
        "loop": False,
        "is_ground_aligned": False,
        "emissive_mask_in_normal_alpha": True,
        "sim_source": "CoH v3 dark charcoal/dirt clods & splinters (0-9) + hot orange-gold sparks (10-15)",
    }


# ---------------------------------------------------------------------------
# (d) Muzzle_Flash_Star (1024x1024, 4x4, 16 frames: crisp star-burst + dual side muzzle-brake jets)
# ---------------------------------------------------------------------------

def generate_muzzle_flash_star(out_dir: Path, cell: int = 256) -> Dict:
    t0 = time.time()
    rows, cols = 4, 4
    atlas_c = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)
    atlas_n = np.zeros((rows * cell, cols * cell, 4), dtype=np.uint8)

    u_lin = np.linspace(-1.0, 1.0, cell, dtype=np.float32)
    uu, vv = np.meshgrid(u_lin, u_lin)
    rad = np.sqrt(uu * uu + vv * vv)
    ang = np.arctan2(-vv, uu)  # 0 = +X right, pi/2 = +Y up, pi = -X left
    rng = np.random.default_rng(5151)

    safe_edge = smoothstep(0.0, 0.08, 1.0 - np.abs(uu)) * smoothstep(0.0, 0.08, 1.0 - np.abs(vv))

    for idx in range(16):
        r, c = idx // cols, idx % cols
        off_x = rng.uniform(0.0, NRES)
        off_y = rng.uniform(0.0, NRES)
        turb = sample_periodic_2d(N_RIDGE, (uu + 1.0) * NRES * 1.9 + off_x, (vv + 1.0) * NRES * 1.9 + off_y)
        fine = sample_periodic_2d(N_FBM, (uu + 1.0) * NRES * 3.4 + off_y, (vv + 1.0) * NRES * 3.4 + off_x)

        rot_jit = rng.uniform(-0.18, 0.18)

        # 1) Blinding incandescent central blast knot
        core = np.exp(-((rad / rng.uniform(0.17, 0.23)) ** 2) * 2.1) * (0.85 + 0.30 * turb)

        # 2) Prominent dual side muzzle-brake flame jets (fiery turbulent petals shooting +/-X like tank cannon ref7!)
        jets = np.zeros((cell, cell), dtype=np.float32)
        for side_ang in (0.0 + rot_jit, math.pi + rot_jit):
            da = np.abs(np.arctan2(np.sin(ang - side_ang), np.cos(ang - side_ang)))
            j_len = rng.uniform(0.78, 0.94) * (0.82 + 0.34 * turb)
            j_wid = rng.uniform(0.24, 0.34) * (1.0 - 0.58 * np.clip(rad / j_len, 0.0, 1.0)) * (0.72 + 0.56 * turb)
            j_ang = 1.0 - smoothstep(0.0, j_wid, da)
            j_rad = (1.0 - smoothstep(0.05, j_len, rad)) * smoothstep(0.01, 0.10, rad)
            jets = np.maximum(jets, (j_ang ** 1.15) * j_rad * 1.12)

        # 3) Multi-point crisp star-burst flame petals (6-8 asymmetric turbulent spears)
        spikes = np.zeros((cell, cell), dtype=np.float32)
        n_rays = 6 + (idx % 3)
        base_angles = [
            math.pi * 0.5 + rot_jit,          # Tall upward flame petal
            -math.pi * 0.5 + rot_jit,         # Downward flame petal
            math.pi * 0.24 + rot_jit,         # Upper-right diagonal
            math.pi * 0.76 + rot_jit,         # Upper-left diagonal
            -math.pi * 0.24 + rot_jit,        # Lower-right diagonal
            -math.pi * 0.76 + rot_jit,        # Lower-left diagonal
        ]
        for extra in range(n_rays - 6):
            base_angles.append(rng.uniform(-math.pi, math.pi))

        for k, sa in enumerate(base_angles):
            sa_j = sa + rng.uniform(-0.10, 0.10)
            da = np.abs(np.arctan2(np.sin(ang - sa_j), np.cos(ang - sa_j)))
            s_len = (rng.uniform(0.68, 0.88) if k < 2 else rng.uniform(0.46, 0.74)) * (0.78 + 0.42 * turb)
            s_wid = rng.uniform(0.10, 0.19) * (1.0 - 0.52 * np.clip(rad / s_len, 0.0, 1.0)) * (0.72 + 0.56 * turb)
            s_ang = 1.0 - smoothstep(0.0, s_wid, da)
            s_rad = 1.0 - smoothstep(0.04, s_len, rad)
            spikes = np.maximum(spikes, (s_ang ** 1.25) * s_rad)

        # 4) Subtle hot fiery sparks flying off outer tips
        sparks = np.zeros((cell, cell), dtype=np.float32)
        for _ in range(5):
            pa = rng.uniform(-math.pi, math.pi)
            pr = rng.uniform(0.45, 0.82)
            px = math.cos(pa) * pr
            py = -math.sin(pa) * pr
            d_sp = np.sqrt((uu - px) ** 2 + (vv - py) ** 2)
            sparks = np.maximum(sparks, (1.0 - smoothstep(0.008, rng.uniform(0.025, 0.045), d_sp)) * 0.90)

        intensity = np.clip(np.maximum.reduce([core * 1.25, jets * 1.05, spikes * 0.98, sparks * 0.85]), 0.0, 1.2)
        # Turbulent inner plasma striation
        intensity *= (0.82 + 0.28 * fine) * safe_edge

        # Pure white-gold -> bright orange-gold plasma (zero dark fringes: fades cleanly to pure black for additive!)
        temp = np.clip(intensity, 0.0, 1.0)
        fire_lin = blackbody_fire_rgb(np.clip(temp * 1.15, 0.0, 1.0))
        # Premultiply cleanly against black so additive shader NEVER has grey/dark halos!
        alpha = np.clip(smoothstep(0.03, 0.42, intensity), 0.0, 1.0)
        alpha = np.where(alpha < 0.012, 0.0, alpha)
        premul_lin = fire_lin * np.clip(intensity * 1.25, 0.0, 1.0)[..., None]

        srgb = linear_to_srgb(np.clip(premul_lin, 0.0, 1.0))
        rgba_f = np.concatenate([srgb, alpha[..., None]], axis=-1)

        # Normal map: flat outward + Heat = 1.0 strictly on flash pixels
        nrm_rgb = np.zeros((cell, cell, 3), dtype=np.float32)
        nrm_rgb[..., 0] = 0.5
        nrm_rgb[..., 1] = 0.5
        nrm_rgb[..., 2] = 1.0
        heat = smoothstep(0.05, 0.30, intensity)
        nrm_f = np.concatenate([nrm_rgb, heat[..., None]], axis=-1)

        atlas_c[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(rgba_f * 255.0 + 0.5, 0, 255).astype(np.uint8)
        atlas_n[r * cell:(r + 1) * cell, c * cell:(c + 1) * cell] = np.clip(nrm_f * 255.0 + 0.5, 0, 255).astype(np.uint8)

    save_rgba_png(out_dir / "Muzzle_Flash_Star.png", atlas_c)
    save_rgba_png(out_dir / "Muzzle_Flash_Star_N.png", atlas_n)
    print(f"[v3 DONE] Muzzle_Flash_Star (1024x1024, 16f) in {time.time() - t0:.1f}s", flush=True)
    return {
        "name": "Muzzle_Flash_Star",
        "file": "Muzzle_Flash_Star.png",
        "normal_file": "Muzzle_Flash_Star_N.png",
        "rows": 4,
        "cols": 4,
        "frames": 16,
        "resolution": rows * cell,
        "cell_size": cell,
        "fps": 60.0,
        "duration_sec": 0.27,
        "loop": False,
        "is_ground_aligned": False,
        "is_additive": True,
        "emissive_mask_in_normal_alpha": True,
        "sim_source": "CoH v3 multi-point star-burst white-gold muzzle flash + dual side muzzle-brake jets",
    }


# ---------------------------------------------------------------------------
# (e) Sharpen Smoke_Column_Dark.png (crisp dark charcoal-soot cauliflower billows)
# ---------------------------------------------------------------------------

def sharpen_smoke_column_dark(out_dir: Path) -> None:
    """Enhance local cauliflower contrast & crisp turbulent alpha edges on Smoke_Column_Dark.png."""
    src_v2 = SCRIPT_DIR / "flipbooks_v2" / "Smoke_Column_Dark.png"
    src_path = src_v2 if src_v2.exists() else (out_dir / "Smoke_Column_Dark.png")
    if not src_path.exists():
        print("[v3 WARN] Smoke_Column_Dark.png not found; skipping sharpen", flush=True)
        return

    t0 = time.time()
    arr = load_rgba_png(src_path)
    h, w, _ = arr.shape
    rows, cols = 8, 8
    ch, cw = h // rows, w // cols

    out_c = np.zeros((h, w, 4), dtype=np.uint8)
    for r in range(rows):
        for c in range(cols):
            sub = arr[r * ch:(r + 1) * ch, c * cw:(c + 1) * cw]
            lin = srgb_to_linear(sub[..., :3])
            a = sub[..., 3]

            # 3-tap box blur for crisp unsharp mask on cauliflower billows
            blur_rgb = (
                lin
                + np.roll(lin, 2, axis=0) + np.roll(lin, -2, axis=0)
                + np.roll(lin, 2, axis=1) + np.roll(lin, -2, axis=1)
                + np.roll(np.roll(lin, 2, axis=0), 2, axis=1)
                + np.roll(np.roll(lin, -2, axis=0), -2, axis=1)
            ) / 7.0
            detail = lin - blur_rgb
            # Punch cauliflower ridge contrast + deepen dark charcoal-soot core slightly
            lin_sharp = np.clip(lin + detail * 0.85, 0.0, 1.0)
            lin_sharp = np.power(lin_sharp, 1.16) * 0.94

            # Crisp turbulent alpha-edge tightening (removes soft airbrushed haze halo while preserving wisps)
            sc = (r * cols + c) * 4.0
            uu = np.linspace(0.0, NRES * 1.6, cw, dtype=np.float32)
            vv = np.linspace(0.0, NRES * 1.6, ch, dtype=np.float32)
            gx, gy = np.meshgrid(uu, vv)
            wisp = sample_periodic_2d(N_RIDGE, gx + sc, gy + sc * 1.5)
            # Modulate mid-alpha fringe crisply without touching dense core
            fringe = (a > 0.02) & (a < 0.72)
            a_new = a.copy()
            a_new[fringe] = np.clip((a[fringe] - 0.05) * (0.82 + 0.56 * wisp[fringe]), 0.0, 1.0)
            # S-curve slightly to make cauliflower cloud silhouette pop against bright sand
            a_new = np.clip(np.where(a_new < 0.015, 0.0, np.power(a_new, 0.90)), 0.0, 1.0)

            srgb = linear_to_srgb(lin_sharp)
            cell_f = dilate_edge_rgb(np.concatenate([srgb, a_new[..., None]], axis=-1), passes=4)
            out_c[r * ch:(r + 1) * ch, c * cw:(c + 1) * cw] = np.clip(cell_f * 255.0 + 0.5, 0, 255).astype(np.uint8)

    save_rgba_png(out_dir / "Smoke_Column_Dark.png", out_c)
    print(f"[v3 DONE] Sharpened Smoke_Column_Dark.png in {time.time() - t0:.1f}s", flush=True)


# ---------------------------------------------------------------------------
# Visual QA Preview Sheet (_preview_sheet_v3.png + _v3_detail_check.png)
# ---------------------------------------------------------------------------

def build_preview_sheet_v3(out_dir: Path, entries: List[Dict]) -> None:
    """Composite 6 representative frames per v3 flipbook over desert sand #9a886b (plus dark bg for additive flash)."""
    cell = 192
    n_cols = 6
    n_rows = len(entries)
    sheet = np.zeros((n_rows * cell, n_cols * cell, 4), dtype=np.float32)
    sand_bg = np.array([0.60, 0.53, 0.42], dtype=np.float32)
    dark_bg = np.array([0.10, 0.09, 0.08], dtype=np.float32)
    sheet[..., 3] = 1.0

    for r_idx, entry in enumerate(entries):
        p = out_dir / entry["file"]
        if not p.exists():
            continue
        arr = load_rgba_png(p)
        h, w = arr.shape[:2]
        rows, cols = entry["rows"], entry["cols"]
        total = rows * cols
        cw, ch = w // cols, h // rows
        if entry["name"] == "Explosion_Fireball":
            picks = [1, 4, 10, 18, 30, 48]
        elif entry["name"] == "Debris_Chunks":
            picks = [0, 3, 6, 9, 11, 14]
        elif entry["name"] == "Muzzle_Flash_Star":
            picks = [0, 3, 6, 9, 12, 15]
        else:
            picks = [int(round(k * (total - 1) / float(n_cols - 1))) for k in range(n_cols)]

        is_add = bool(entry.get("is_additive", False))
        for k, f_idx in enumerate(picks):
            rr, cc = f_idx // cols, f_idx % cols
            sub = arr[rr * ch:(rr + 1) * ch, cc * cw:(cc + 1) * cw]
            yi = np.linspace(0, ch - 1, cell).astype(np.int32)
            xi = np.linspace(0, cw - 1, cell).astype(np.int32)
            sub_r = sub[np.ix_(yi, xi)]
            a = sub_r[..., 3:4]
            if is_add:
                bg = dark_bg if k < 3 else sand_bg
                comp = np.clip(bg[None, None, :] + sub_r[..., :3], 0.0, 1.0)
            else:
                comp = sub_r[..., :3] * a + sand_bg[None, None, :] * (1.0 - a)
            sheet[r_idx * cell:(r_idx + 1) * cell, k * cell:(k + 1) * cell, :3] = np.clip(comp, 0.0, 1.0)

    save_rgba_png(out_dir / "_preview_sheet_v3.png", np.clip(sheet * 255.0 + 0.5, 0, 255).astype(np.uint8))
    print(f"[v3 DONE] _preview_sheet_v3.png ({n_rows}x{n_cols})", flush=True)


def main() -> None:
    t_all = time.time()
    OUT_DIR.mkdir(parents=True, exist_ok=True)

    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    by_name: Dict[str, Dict] = {e["name"]: e for e in manifest.get("flipbooks", [])}

    # Regenerate v3 hero combat flipbooks
    by_name["Explosion_Fireball"] = generate_explosion_fireball(OUT_DIR, cell=256)
    by_name["Fire_Loop"] = generate_fire_loop(OUT_DIR, cell=256)
    by_name["Debris_Chunks"] = generate_debris_chunks(OUT_DIR, cell=256)
    by_name["Muzzle_Flash_Star"] = generate_muzzle_flash_star(OUT_DIR, cell=256)
    sharpen_smoke_column_dark(OUT_DIR)
    if "Smoke_Column_Dark" in by_name:
        by_name["Smoke_Column_Dark"]["sim_source"] = "CoH v3 sharpened dark charcoal-soot 3D curl-advected column (seamless)"

    # Preserve canonical bucket order + append Muzzle_Flash_Star
    canonical_order = [
        "Explosion_Fireball",
        "Smoke_Column_Dark",
        "Smoke_Puff_Grey",
        "Dust_Burst_Tan",
        "Dust_Trail_Tan",
        "Muzzle_Smoke_White",
        "Fire_Loop",
        "Smoke_Screen_White",
        "Debris_Chunks",
        "Muzzle_Flash_Star",
    ]
    ordered = [by_name[k] for k in canonical_order if k in by_name]
    manifest["generator"] = "Tools/coh_vfx/generate_flipbooks_v3.py (v3 high-contrast fire/explosion/sparks/muzzle-star + v2 volumetric smoke/dust)"
    manifest["flipbooks"] = ordered
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")

    # Build focused preview sheet covering all updated + key flipbooks
    preview_order = [
        by_name["Explosion_Fireball"],
        by_name["Fire_Loop"],
        by_name["Debris_Chunks"],
        by_name["Muzzle_Flash_Star"],
        by_name["Smoke_Column_Dark"],
    ]
    build_preview_sheet_v3(OUT_DIR, preview_order)
    print(f"[v3 ALL DONE] Generated 4 new/rebuilt flipbooks + sharpened Smoke_Column_Dark in {time.time() - t_all:.1f}s", flush=True)


if __name__ == "__main__":
    main()
