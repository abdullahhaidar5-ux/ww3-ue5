"""Procedural Company of Heroes MW3 HUD texture generator.

Uses Blender's bundled Python (numpy + stdlib zlib/struct, zero PIL dependency)
to emit crisp RGBA PNG textures into Tools/coh_ui/textures/ for import into
/Game/UI/CohHud/ by Tools/coh_ui/import_coh_ui.py.
"""

from __future__ import annotations

import math
import os
import struct
import zlib
import numpy as np


OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "textures")


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def save_rgba_png(path: str, rgba: np.ndarray) -> None:
    """Save a (H, W, 4) uint8 numpy array as an RGBA PNG."""
    h, w, c = rgba.shape
    assert c == 4 and rgba.dtype == np.uint8
    raw = np.concatenate(
        [np.zeros((h, 1), dtype=np.uint8), rgba.reshape(h, w * 4)], axis=1
    ).tobytes()
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    data = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(raw, level=9))
        + _png_chunk(b"IEND", b"")
    )
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def f32_to_u8_rgba(arr: np.ndarray) -> np.ndarray:
    return np.clip(np.round(arr * 255.0), 0, 255).astype(np.uint8)


def _smoothstep(edge0, edge1, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / np.maximum(1e-6, edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def make_brushed_gunmetal(size: int = 256) -> np.ndarray:
    """Seamless horizontal brushed gunmetal steel texture."""
    rng = np.random.default_rng(1991)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)

    # Tileable multi-frequency horizontal streaks via periodic noise
    row_noise = rng.normal(0.0, 1.0, (size,)).astype(np.float32)
    fine_noise = rng.normal(0.0, 1.0, (size, size)).astype(np.float32)

    # Blur horizontally with periodic wrap using FFT (seamless!)
    freqs_x = np.fft.rfftfreq(size)
    streak_filter = np.exp(-((freqs_x * 16.0) ** 2))
    streak = np.fft.irfft(np.fft.rfft(fine_noise, axis=1) * streak_filter[None, :], n=size, axis=1)
    streak = streak / (np.std(streak) + 1e-6)

    fine_filter = np.exp(-((freqs_x * 4.5) ** 2))
    micro = np.fft.irfft(np.fft.rfft(fine_noise, axis=1) * fine_filter[None, :], n=size, axis=1)
    micro = micro / (np.std(micro) + 1e-6)

    # Low-frequency vertical banding (seamless)
    vband = (
        0.5 * np.sin(2.0 * math.pi * y / size * 2.0 + 0.4)
        + 0.3 * np.sin(2.0 * math.pi * y / size * 5.0 + 1.7)
        + 0.2 * np.sin(2.0 * math.pi * x / size * 1.0 + 2.0 * math.pi * y / size * 1.0)
    )

    lum = (
        0.135
        + 0.014 * streak
        + 0.008 * micro
        + 0.009 * row_noise[:, None]
        + 0.010 * vband
    )
    lum = np.clip(lum, 0.07, 0.26)

    out = np.zeros((size, size, 4), dtype=np.float32)
    out[..., 0] = lum * 0.96
    out[..., 1] = lum * 1.00
    out[..., 2] = lum * 1.06  # cool gunmetal steel, no bright cyan
    out[..., 3] = 1.0
    return f32_to_u8_rgba(out)


def make_bevel_frame_9slice(size: int = 256) -> np.ndarray:
    """9-slice heavy dark gunmetal bevel frame with corner brackets & inset rivets."""
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    left = x
    right = (size - 1) - x
    top = y
    bottom = (size - 1) - y
    edge = np.minimum(np.minimum(left, right), np.minimum(top, bottom))

    rng = np.random.default_rng(404)
    grain = rng.normal(0.0, 0.006, (size, 1)).astype(np.float32)
    base = 0.095 + grain + 0.004 * np.sin(y * 0.65)

    out = np.zeros((size, size, 4), dtype=np.float32)
    # Recessed interior
    r = base * 0.86
    g = base * 0.90
    b = base * 0.96

    # Outer bezel band (0..18 px)
    bevel_mask = edge < 18.0
    r = np.where(bevel_mask, 0.165 + grain, r)
    g = np.where(bevel_mask, 0.174 + grain, g)
    b = np.where(bevel_mask, 0.188 + grain, b)

    # Outer 2px dark rim
    outer_rim = edge < 2.0
    r = np.where(outer_rim, 0.03, r)
    g = np.where(outer_rim, 0.035, g)
    b = np.where(outer_rim, 0.04, b)

    # Top & left specular highlight edge (2..4 px)
    hi = ((top >= 2.0) & (top < 4.5) & (left >= 2.0) & (right >= 2.0)) | (
        (left >= 2.0) & (left < 4.5) & (top >= 2.0) & (bottom >= 2.0)
    )
    r = np.where(hi, 0.42, r)
    g = np.where(hi, 0.44, g)
    b = np.where(hi, 0.47, b)

    # Bottom & right shadow bevel (2..5 px)
    sh = ((bottom >= 2.0) & (bottom < 5.0) & (left >= 2.0) & (right >= 2.0)) | (
        (right >= 2.0) & (right < 5.0) & (top >= 2.0) & (bottom >= 2.0)
    )
    r = np.where(sh, 0.055, r)
    g = np.where(sh, 0.060, g)
    b = np.where(sh, 0.068, b)

    # Inner recessed groove line (17..19.5 px)
    groove = (edge >= 17.0) & (edge < 19.5)
    r = np.where(groove, 0.04, r)
    g = np.where(groove, 0.045, g)
    b = np.where(groove, 0.052, b)

    # Thin inner highlight lip (19.5..21 px)
    lip = (edge >= 19.5) & (edge < 21.0)
    r = np.where(lip, 0.25, r)
    g = np.where(lip, 0.265, g)
    b = np.where(lip, 0.29, b)

    # Subtle machined corner rivets in the 4 bezel corners
    for cx, cy in [(10.5, 10.5), (size - 11.5, 10.5), (10.5, size - 11.5), (size - 11.5, size - 11.5)]:
        dx = x - cx
        dy = y - cy
        d = np.sqrt(dx * dx + dy * dy)
        riv = d <= 3.2
        ring = (d > 2.6) & (d <= 4.0)
        spec = np.clip(1.0 - np.sqrt((dx + 1.1) ** 2 + (dy + 1.1) ** 2) / 3.4, 0.0, 1.0)
        rv = 0.28 + 0.34 * spec
        r = np.where(ring, 0.04, np.where(riv, rv, r))
        g = np.where(ring, 0.045, np.where(riv, rv * 1.01, g))
        b = np.where(ring, 0.05, np.where(riv, rv * 1.04, b))

    out[..., 0] = r
    out[..., 1] = g
    out[..., 2] = b
    out[..., 3] = 0.96
    return f32_to_u8_rgba(out)


def make_rivet(size: int = 32) -> np.ndarray:
    """Machined steel dome rivet RGBA sprite."""
    c = (size - 1) * 0.5
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    dx = (x - c) / (size * 0.38)
    dy = (y - c) / (size * 0.38)
    r = np.sqrt(dx * dx + dy * dy)

    alpha = 1.0 - _smoothstep(0.95, 1.18, r)
    # Recessed AO halo around rivet
    ao = _smoothstep(0.75, 1.02, r)
    nz = np.sqrt(np.clip(1.0 - r * r * 0.85, 0.0, 1.0))
    lx, ly, lz = -0.52, -0.56, 0.65
    ndotl = np.clip(dx * lx + dy * ly + nz * lz, 0.0, 1.0)
    spec = np.power(np.clip(nz * 0.88 - dx * 0.32 - dy * 0.34, 0.0, 1.0), 10.0)

    lum = 0.14 + 0.38 * ndotl + 0.42 * spec
    lum = lum * (1.0 - 0.72 * ao)
    out = np.zeros((size, size, 4), dtype=np.float32)
    out[..., 0] = lum * 0.96
    out[..., 1] = lum * 0.98
    out[..., 2] = lum * 1.04
    out[..., 3] = alpha
    return f32_to_u8_rgba(out)


def make_minimap_bezel(size: int = 512) -> np.ndarray:
    """Circular CoH MW3 gunmetal steel compass bezel ring with radial ticks and bolts."""
    c = (size - 1) * 0.5
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    dx = x - c
    dy = y - c
    rad = np.sqrt(dx * dx + dy * dy) / (size * 0.5)
    ang = np.arctan2(dy, dx)  # -pi..pi

    # Inner hole radius = 0.74, ring body = 0.74..0.95, outer shadow = 0.95..1.00
    r_in = 0.74
    r_mid1 = 0.785
    r_mid2 = 0.895
    r_out = 0.945

    in_ring = (rad >= r_in) & (rad <= r_out)
    # Brushed radial metallic sheen
    radial_grain = (
        0.012 * np.sin(rad * 260.0)
        + 0.008 * np.sin(rad * 520.0 + 1.1)
        + 0.010 * np.cos(ang * 2.0 + 0.8)  # subtle top-left key light sheen
    )
    top_light = np.clip(-0.55 * (dx / (size * 0.5)) - 0.72 * (dy / (size * 0.5)) + 0.25, -0.35, 0.55)
    lum = 0.165 + radial_grain + 0.055 * top_light

    # Dark inner recessed collar (0.74..0.785)
    collar = (rad >= r_in) & (rad < r_mid1)
    lum = np.where(collar, 0.068 + 0.025 * top_light, lum)

    # Outer sloped bevel (0.895..0.945)
    outer_slope = (rad >= r_mid2) & (rad <= r_out)
    lum = np.where(outer_slope, 0.115 + 0.065 * top_light, lum)

    # Crisp specular rims & concentric grooves
    inner_lip = (rad >= r_in) & (rad < r_in + 0.012)
    groove1 = (rad >= r_mid1 - 0.006) & (rad < r_mid1 + 0.006)
    groove2 = (rad >= r_mid2 - 0.006) & (rad < r_mid2 + 0.006)
    outer_hi = (rad >= r_out - 0.014) & (rad <= r_out)
    lum = np.where(inner_lip, 0.44 + 0.16 * top_light, lum)
    lum = np.where(groove1 | groove2, 0.035, lum)
    lum = np.where(outer_hi, 0.05, lum)

    # Subtle steel-highlight ring lip inside collar
    inner_hi2 = (rad >= r_mid1 + 0.006) & (rad < r_mid1 + 0.016)
    lum = np.where(inner_hi2, lum + 0.14, lum)

    # Compass degree tick marks (72 ticks: every 5 deg, major every 30 deg, medium every 15 deg)
    ang_deg = (np.degrees(ang) + 360.0) % 360.0
    tick_band = (rad >= 0.798) & (rad <= 0.875)
    d5 = np.minimum(ang_deg % 5.0, 5.0 - (ang_deg % 5.0))
    d15 = np.minimum(ang_deg % 15.0, 15.0 - (ang_deg % 15.0))
    d30 = np.minimum(ang_deg % 30.0, 30.0 - (ang_deg % 30.0))

    minor_tick = tick_band & (rad <= 0.826) & (d5 < 0.45)
    med_tick = tick_band & (rad <= 0.848) & (d15 < 0.62)
    major_tick = tick_band & (rad <= 0.872) & (d30 < 0.85)
    lum = np.where(minor_tick, lum + 0.16, lum)
    lum = np.where(med_tick, lum + 0.25, lum)

    r_col = lum * 0.96
    g_col = lum * 0.99
    b_col = lum * 1.05

    # Major compass ticks get muted tactical brass tint
    r_col = np.where(major_tick, 0.72 + 0.12 * top_light, r_col)
    g_col = np.where(major_tick, 0.62 + 0.10 * top_light, g_col)
    b_col = np.where(major_tick, 0.34 + 0.05 * top_light, b_col)

    # Cardinal North triangle pointer at top (ang ~ -90 deg)
    ndist = np.abs(dx) / (size * 0.5)
    ny = -dy / (size * 0.5)
    north_tri = (ny >= 0.735) & (ny <= 0.795) & (ndist <= (ny - 0.735) * 0.55)
    r_col = np.where(north_tri, 0.88, r_col)
    g_col = np.where(north_tri, 0.72, g_col)
    b_col = np.where(north_tri, 0.26, b_col)

    # 8 machined bolts around the outer ring at 22.5 + 45*k deg
    for k in range(8):
        ba = math.radians(22.5 + k * 45.0)
        bx = math.cos(ba) * 0.918 * (size * 0.5)
        by = math.sin(ba) * 0.918 * (size * 0.5)
        bdx = (dx - bx) / (size * 0.015)
        bdy = (dy - by) / (size * 0.015)
        bd = np.sqrt(bdx * bdx + bdy * bdy)
        bm = bd <= 1.0
        br = (bd > 0.82) & (bd <= 1.25)
        bl = 0.26 + 0.32 * np.clip(-bdx * 0.45 - bdy * 0.45 + 0.55, 0.0, 1.0)
        r_col = np.where(br, 0.04, np.where(bm, bl, r_col))
        g_col = np.where(br, 0.045, np.where(bm, bl * 1.01, g_col))
        b_col = np.where(br, 0.05, np.where(bm, bl * 1.05, b_col))

    # Smooth alpha for bezel annulus + soft exterior drop shadow
    aa_in = _smoothstep(r_in - 0.008, r_in + 0.004, rad)
    aa_out = 1.0 - _smoothstep(r_out - 0.005, r_out + 0.008, rad)
    ring_alpha = aa_in * aa_out
    shadow_alpha = (1.0 - _smoothstep(r_out, 0.995, rad)) * _smoothstep(r_out - 0.01, r_out + 0.004, rad) * 0.58

    # Inner shadow lip right inside the bezel edge over the minimap circle
    inner_sh = (1.0 - _smoothstep(r_in - 0.045, r_in, rad))
    inner_sh_alpha = (rad < r_in) * (1.0 - inner_sh) * 0.42

    out = np.zeros((size, size, 4), dtype=np.float32)
    out[..., 0] = np.where(in_ring | (rad >= r_in - 0.008) & (rad <= r_out + 0.008), r_col, 0.02)
    out[..., 1] = np.where(in_ring | (rad >= r_in - 0.008) & (rad <= r_out + 0.008), g_col, 0.024)
    out[..., 2] = np.where(in_ring | (rad >= r_in - 0.008) & (rad <= r_out + 0.008), b_col, 0.03)
    out[..., 3] = np.clip(ring_alpha + shadow_alpha + inner_sh_alpha, 0.0, 1.0)
    return f32_to_u8_rgba(out)


def make_button(size: int, state: str) -> np.ndarray:
    """Square CoH gunmetal command button (normal / hover / pressed)."""
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    left = x
    right = (size - 1) - x
    top = y
    bottom = (size - 1) - y
    edge = np.minimum(np.minimum(left, right), np.minimum(top, bottom))

    rng = np.random.default_rng(77 if state == "normal" else (88 if state == "hover" else 99))
    grain = rng.normal(0.0, 0.008, (size, 1)).astype(np.float32)
    grad = 1.0 - (y / max(1.0, size - 1))

    if state == "normal":
        base = 0.145 + 0.045 * grad + grain
        top_hi = 0.40
        bot_sh = 0.05
        accent = (0.34, 0.37, 0.40)
    elif state == "hover":
        base = 0.215 + 0.055 * grad + grain
        top_hi = 0.72
        bot_sh = 0.08
        accent = (0.86, 0.68, 0.26)  # warm amber-brass CoH highlight
    else:  # pressed
        base = 0.095 + 0.015 * (1.0 - grad) + grain
        top_hi = 0.04
        bot_sh = 0.28
        accent = (0.68, 0.54, 0.22)

    r = base * 0.96
    g = base * 0.99
    b = base * 1.05

    # Outer 2px dark slot border
    slot = edge < 2.0
    r = np.where(slot, 0.03, r)
    g = np.where(slot, 0.035, g)
    b = np.where(slot, 0.04, b)

    # Top/left bevel
    tl = ((top >= 2.0) & (top < 5.0) & (left >= 2.0) & (right >= 2.0)) | (
        (left >= 2.0) & (left < 5.0) & (top >= 2.0) & (bottom >= 2.0)
    )
    br = ((bottom >= 2.0) & (bottom < 5.0) & (left >= 2.0) & (right >= 2.0)) | (
        (right >= 2.0) & (right < 5.0) & (top >= 2.0) & (bottom >= 2.0)
    )
    r = np.where(tl, top_hi if state != "hover" else accent[0], r)
    g = np.where(tl, top_hi * 1.01 if state != "hover" else accent[1], g)
    b = np.where(tl, top_hi * 1.04 if state != "hover" else accent[2], b)
    r = np.where(br, bot_sh, r)
    g = np.where(br, bot_sh * 1.02, g)
    b = np.where(br, bot_sh * 1.06, b)

    # Crisp inner accent lip on hover/pressed
    if state in ("hover", "pressed"):
        lip = (edge >= 5.0) & (edge < 7.0)
        r = np.where(lip, accent[0] * 0.85, r)
        g = np.where(lip, accent[1] * 0.85, g)
        b = np.where(lip, accent[2] * 0.85, b)

    out = np.zeros((size, size, 4), dtype=np.float32)
    out[..., 0] = r
    out[..., 1] = g
    out[..., 2] = b
    out[..., 3] = 0.96
    return f32_to_u8_rgba(out)


def make_tooltip_bg(size: int = 256) -> np.ndarray:
    """Rich dark smoked-gunmetal tooltip background with thin steel-brass rim."""
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    edge = np.minimum(np.minimum(x, (size - 1) - x), np.minimum(y, (size - 1) - y))
    grad = 1.0 - y / max(1.0, size - 1)
    base = 0.042 + 0.022 * grad

    r = base * 0.96
    g = base * 1.00
    b = base * 1.08

    rim = (edge >= 1.0) & (edge < 2.8)
    r = np.where(rim, 0.44, r)
    g = np.where(rim, 0.46, g)
    b = np.where(rim, 0.48, b)

    top_accent = (y >= 1.0) & (y < 4.0) & (x >= 1.0) & (x < size - 2.0)
    r = np.where(top_accent, 0.82, r)
    g = np.where(top_accent, 0.66, g)
    b = np.where(top_accent, 0.28, b)

    outer = edge < 1.0
    r = np.where(outer, 0.015, r)
    g = np.where(outer, 0.018, g)
    b = np.where(outer, 0.022, b)

    out = np.zeros((size, size, 4), dtype=np.float32)
    out[..., 0] = r
    out[..., 1] = g
    out[..., 2] = b
    out[..., 3] = 0.95
    return f32_to_u8_rgba(out)


def _blank_icon(size: int = 64):
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    u = (x + 0.5) / size
    v = (y + 0.5) / size
    return u, v, np.zeros((size, size), dtype=np.float32)


def _rgba_from_mask(mask: np.ndarray, rgb=(0.94, 0.94, 0.90), bg_circle=None) -> np.ndarray:
    size = mask.shape[0]
    out = np.zeros((size, size, 4), dtype=np.float32)
    m = np.clip(mask, 0.0, 1.0)
    if bg_circle is not None:
        br, bg, bb, ba = bg_circle
        y, x = np.mgrid[0:size, 0:size].astype(np.float32)
        d = np.sqrt(((x + 0.5) / size - 0.5) ** 2 + ((y + 0.5) / size - 0.5) ** 2)
        cm = 1.0 - _smoothstep(0.42, 0.46, d)
        rim = _smoothstep(0.39, 0.42, d) * cm
        out[..., 0] = br * (1.0 - 0.4 * rim)
        out[..., 1] = bg * (1.0 - 0.4 * rim)
        out[..., 2] = bb * (1.0 - 0.4 * rim)
        out[..., 3] = cm * ba
    # Composite glyph over bg
    ga = m
    out_a = ga + out[..., 3] * (1.0 - ga)
    safe = np.maximum(out_a, 1e-6)
    for ch, val in enumerate(rgb):
        out[..., ch] = (val * ga + out[..., ch] * out[..., 3] * (1.0 - ga)) / safe
    out[..., 3] = out_a
    return f32_to_u8_rgba(out)


def _downsample_rgba(img: np.ndarray, factor: int = 4) -> np.ndarray:
    h, w, c = img.shape
    return img.reshape(h // factor, factor, w // factor, factor, c).mean(axis=(1, 3))


def make_icon_manpower(size: int = 64) -> np.ndarray:
    """Clenched fist / CoH Manpower emblem (4x supersampled)."""
    ss = size * 4
    u, v, _ = _blank_icon(ss)
    # Compact clenched fist palm + curled thumb bar + 4 tight rounded knuckles + cuff
    palm = ((u - 0.51) ** 2 / 0.21**2 + (v - 0.49) ** 2 / 0.16**2) <= 1.0
    palm |= (np.abs(u - 0.51) < 0.20) & (v >= 0.40) & (v <= 0.62)
    wrist = (np.abs(u - 0.50) < 0.13) & (v >= 0.62) & (v < 0.78)
    cuff = (np.abs(u - 0.50) < 0.155) & (v >= 0.72) & (v < 0.80)
    m = np.maximum.reduce([palm.astype(np.float32), wrist.astype(np.float32), cuff.astype(np.float32)])
    # Short rounded clenched knuckles across top
    for kx, ky in [(0.365, 0.37), (0.46, 0.345), (0.555, 0.35), (0.645, 0.38)]:
        kn = ((u - kx) ** 2 / 0.052**2 + (v - ky) ** 2 / 0.055**2) <= 1.0
        m = np.maximum(m, kn.astype(np.float32))
    # Dark finger groove slits & curled thumb crease across lower palm
    for kx in (0.412, 0.507, 0.600):
        slit = (np.abs(u - kx) < 0.014) & (v > 0.30) & (v < 0.47)
        m = np.where(slit, 0.0, m)
    thumb_crease = (np.abs(v - 0.515) < 0.017) & (u > 0.30) & (u < 0.56)
    m = np.where(thumb_crease, 0.0, m)
    img_hi = _rgba_from_mask(m, rgb=(0.95, 0.91, 0.80), bg_circle=(0.14, 0.15, 0.17, 0.94)).astype(np.float32)
    return np.clip(np.round(_downsample_rgba(img_hi, 4)), 0, 255).astype(np.uint8)


def make_icon_munitions(size: int = 64) -> np.ndarray:
    """Three vertical artillery/rifle cartridges (4x supersampled CoH Munitions)."""
    ss = size * 4
    u, v, m = _blank_icon(ss)
    for cx in (0.31, 0.50, 0.69):
        body = (np.abs(u - cx) < 0.058) & (v > 0.40) & (v < 0.74)
        neck = (np.abs(u - cx) < 0.042) & (v > 0.33) & (v <= 0.41)
        # Smooth ogive bullet tip
        t = np.clip((v - 0.18) / 0.16, 0.0, 1.0)
        tip = (v >= 0.18) & (v <= 0.34) & (np.abs(u - cx) <= 0.042 * np.sqrt(t))
        rim = (np.abs(u - cx) < 0.068) & (v >= 0.73) & (v < 0.79)
        groove = (np.abs(u - cx) < 0.060) & (v >= 0.71) & (v < 0.732)
        part = np.maximum.reduce([body.astype(np.float32), neck.astype(np.float32), tip.astype(np.float32), rim.astype(np.float32)])
        part = np.where(groove, 0.0, part)
        m = np.maximum(m, part)
    img_hi = _rgba_from_mask(m, rgb=(0.95, 0.56, 0.24), bg_circle=(0.15, 0.13, 0.12, 0.94)).astype(np.float32)
    return np.clip(np.round(_downsample_rgba(img_hi, 4)), 0, 255).astype(np.uint8)


def make_icon_fuel(size: int = 64) -> np.ndarray:
    """Fuel / diesel power droplet (4x supersampled CoH Fuel)."""
    ss = size * 4
    u, v, m = _blank_icon(ss)
    drop_circle = ((u - 0.50) ** 2 + (v - 0.58) ** 2) <= 0.21**2
    cone = (v >= 0.19) & (v <= 0.55) & (np.abs(u - 0.50) <= 0.21 * ((v - 0.19) / 0.36))
    m = np.maximum(drop_circle.astype(np.float32), cone.astype(np.float32))
    spec = ((u - 0.43) ** 2 + (v - 0.56) ** 2) <= 0.052**2
    m = np.where(spec, 0.32, m)
    img_hi = _rgba_from_mask(m, rgb=(0.40, 0.78, 0.94), bg_circle=(0.12, 0.15, 0.18, 0.94)).astype(np.float32)
    return np.clip(np.round(_downsample_rgba(img_hi, 4)), 0, 255).astype(np.uint8)


def make_icon_pop(size: int = 64) -> np.ndarray:
    """Tactical helmet / squad population emblem (4x supersampled)."""
    ss = size * 4
    u, v, m = _blank_icon(ss)
    dome = (((u - 0.50) ** 2 / 0.27**2 + (v - 0.48) ** 2 / 0.22**2) <= 1.0) & (v <= 0.55)
    brim = (np.abs(u - 0.50) < 0.31) & (v > 0.51) & (v < 0.58)
    strap = (np.abs(np.abs(u - 0.50) - 0.14) < 0.028) & (v >= 0.57) & (v < 0.73)
    chin = (np.abs(u - 0.50) < 0.15) & (v >= 0.69) & (v < 0.75)
    m = np.maximum.reduce([dome.astype(np.float32), brim.astype(np.float32), strap.astype(np.float32), chin.astype(np.float32)])
    img_hi = _rgba_from_mask(m, rgb=(0.88, 0.91, 0.93), bg_circle=(0.13, 0.15, 0.17, 0.94)).astype(np.float32)
    return np.clip(np.round(_downsample_rgba(img_hi, 4)), 0, 255).astype(np.uint8)


def make_icon_tab_build(size: int = 48) -> np.ndarray:
    """Hammer/wrench build icon."""
    u, v, m = _blank_icon(size)
    # Angled hammer handle + head
    du = u - 0.50
    dv = v - 0.50
    rot_u = du * 0.707 - dv * 0.707
    rot_v = du * 0.707 + dv * 0.707
    handle = (np.abs(rot_u) < 0.065) & (rot_v > -0.18) & (rot_v < 0.34)
    head = (np.abs(rot_u) < 0.22) & (rot_v > -0.32) & (rot_v < -0.14)
    m = np.maximum(handle.astype(np.float32), head.astype(np.float32))
    return _rgba_from_mask(m, rgb=(0.94, 0.88, 0.72))


def make_icon_tab_abilities(size: int = 48) -> np.ndarray:
    """Target crosshair / ordnance abilities icon."""
    u, v, m = _blank_icon(size)
    d = np.sqrt((u - 0.50) ** 2 + (v - 0.50) ** 2)
    ring = (d > 0.22) & (d < 0.31)
    dot = d < 0.08
    ch = ((np.abs(u - 0.50) < 0.038) & (np.abs(v - 0.50) > 0.14) & (np.abs(v - 0.50) < 0.42)) | (
        (np.abs(v - 0.50) < 0.038) & (np.abs(u - 0.50) > 0.14) & (np.abs(u - 0.50) < 0.42)
    )
    m = np.maximum.reduce([ring.astype(np.float32), dot.astype(np.float32), ch.astype(np.float32)])
    return _rgba_from_mask(m, rgb=(0.96, 0.62, 0.30))


def make_icon_tab_stances(size: int = 48) -> np.ndarray:
    """Defensive shield stance icon."""
    u, v, m = _blank_icon(size)
    upper = (np.abs(u - 0.50) < 0.27) & (v >= 0.18) & (v < 0.52)
    lower = (v >= 0.52) & (v <= 0.82) & (np.abs(u - 0.50) <= 0.27 * (1.0 - (v - 0.52) / 0.32))
    m = np.maximum(upper.astype(np.float32), lower.astype(np.float32))
    # Inner chevron cut for crispness
    cut = (np.abs(u - 0.50) < 0.05) & (v > 0.32) & (v < 0.66)
    m = np.where(cut, 0.25, m)
    return _rgba_from_mask(m, rgb=(0.82, 0.90, 0.96))


def make_alert_icon(size: int = 64) -> np.ndarray:
    """CoH yellow round event alert medallion with dark exclamation mark (4x supersampled)."""
    ss = size * 4
    u, v, _ = _blank_icon(ss)
    d = np.sqrt((u - 0.50) ** 2 + (v - 0.50) ** 2)
    outer = 1.0 - _smoothstep(0.43, 0.46, d)
    inner = 1.0 - _smoothstep(0.37, 0.39, d)
    grad = np.clip(1.0 - (v - 0.15) * 1.15, 0.0, 1.0)

    out = np.zeros((ss, ss, 4), dtype=np.float32)
    r = np.where(inner > 0.5, 0.94 + 0.06 * grad, 0.10)
    g = np.where(inner > 0.5, 0.70 + 0.20 * grad, 0.08)
    b = np.where(inner > 0.5, 0.10 + 0.06 * grad, 0.04)

    stem = (np.abs(u - 0.50) < 0.062) & (v > 0.22) & (v < 0.58)
    dot = ((u - 0.50) ** 2 + (v - 0.70) ** 2) <= 0.068**2
    exc = stem | dot
    r = np.where(exc, 0.09, r)
    g = np.where(exc, 0.07, g)
    b = np.where(exc, 0.03, b)

    out[..., 0] = r
    out[..., 1] = g
    out[..., 2] = b
    out[..., 3] = outer
    return np.clip(np.round(_downsample_rgba(out * 255.0, 4)), 0, 255).astype(np.uint8)


def make_star_vp(size: int = 64) -> np.ndarray:
    """Clean 5-pointed tactical star badge for VP / Town icons (4x supersampled, upright)."""
    ss = size * 4
    u, v, _ = _blank_icon(ss)
    dx = u - 0.50
    dy = 0.52 - v
    r = np.sqrt(dx * dx + dy * dy)
    ang = np.arctan2(dx, dy)  # 0 straight up
    sector = ((ang % (2.0 * math.pi / 5.0)) + (2.0 * math.pi / 5.0)) % (2.0 * math.pi / 5.0)
    half_sec = math.pi / 5.0
    a = np.abs(sector - half_sec)
    a = half_sec - a  # 0 at tip, half_sec at valley
    r_out, r_in = 0.43, 0.18
    x0, y0 = 0.0, r_out
    x1, y1 = math.sin(half_sec) * r_in, math.cos(half_sec) * r_in
    vx, vy = x1 - x0, y1 - y0
    rx, ry = np.sin(a), np.cos(a)
    denom = rx * vy - ry * vx
    s = np.where(np.abs(denom) > 1e-6, (x0 * vy - y0 * vx) / np.where(np.abs(denom) > 1e-6, denom, 1.0), r_out)
    mask = 1.0 - _smoothstep(s - 0.015, s + 0.015, r)
    img_hi = _rgba_from_mask(mask, rgb=(0.98, 0.96, 0.86)).astype(np.float32)
    return np.clip(np.round(_downsample_rgba(img_hi, 4)), 0, 255).astype(np.uint8)


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    assets = {
        "T_Coh_BrushedGunmetal.png": make_brushed_gunmetal(256),
        "T_Coh_BevelFrame.png": make_bevel_frame_9slice(256),
        "T_Coh_Rivet.png": make_rivet(32),
        "T_Coh_MinimapBezel.png": make_minimap_bezel(512),
        "T_Coh_BtnNormal.png": make_button(128, "normal"),
        "T_Coh_BtnHover.png": make_button(128, "hover"),
        "T_Coh_BtnPressed.png": make_button(128, "pressed"),
        "T_Coh_TooltipBg.png": make_tooltip_bg(256),
        "T_Coh_Icon_Manpower.png": make_icon_manpower(64),
        "T_Coh_Icon_Munitions.png": make_icon_munitions(64),
        "T_Coh_Icon_Fuel.png": make_icon_fuel(64),
        "T_Coh_Icon_Pop.png": make_icon_pop(64),
        "T_Coh_Icon_TabBuild.png": make_icon_tab_build(48),
        "T_Coh_Icon_TabAbilities.png": make_icon_tab_abilities(48),
        "T_Coh_Icon_TabStances.png": make_icon_tab_stances(48),
        "T_Coh_AlertIcon.png": make_alert_icon(64),
        "T_Coh_StarVP.png": make_star_vp(64),
    }
    for name, img in assets.items():
        path = os.path.join(OUT_DIR, name)
        save_rgba_png(path, img)
        print(f"WROTE {path} ({img.shape[1]}x{img.shape[0]})")


if __name__ == "__main__":
    main()
