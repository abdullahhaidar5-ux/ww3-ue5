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


def _downsample_rgba(img: np.ndarray, factor: int = 2) -> np.ndarray:
    h, w, c = img.shape
    return img.reshape(h // factor, factor, w // factor, factor, c).mean(axis=(1, 3))


class _IconSDF:
    """Lightweight analytic 2D SDF canvas in [-1, 1] x [-1, 1] (Y-up) for crisp HUD icons."""

    def __init__(self, size: int):
        self.size = size
        coords = (np.arange(size, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
        self.x, self.y = np.meshgrid(coords, -coords)
        self.sdf = np.full((size, size), 10.0, dtype=np.float32)

    def _op(self, d: np.ndarray, mode: str = "add") -> None:
        if mode == "add":
            self.sdf = np.minimum(self.sdf, d)
        elif mode == "sub":
            self.sdf = np.maximum(self.sdf, -d)
        elif mode == "intersect":
            self.sdf = np.maximum(self.sdf, d)

    def circle(self, cx: float, cy: float, r: float, mode: str = "add") -> None:
        self._op(np.sqrt((self.x - cx) ** 2 + (self.y - cy) ** 2) - r, mode)

    def ellipse(self, cx: float, cy: float, rx: float, ry: float, angle_deg: float = 0.0, mode: str = "add") -> None:
        dx, dy = self.x - cx, self.y - cy
        if angle_deg != 0.0:
            a = math.radians(-angle_deg)
            ca, sa = math.cos(a), math.sin(a)
            dx, dy = dx * ca - dy * sa, dx * sa + dy * ca
        d = (np.sqrt((dx / rx) ** 2 + (dy / ry) ** 2) - 1.0) * min(rx, ry)
        self._op(d, mode)

    def ring(self, cx: float, cy: float, r: float, thick: float, mode: str = "add") -> None:
        self._op(np.abs(np.sqrt((self.x - cx) ** 2 + (self.y - cy) ** 2) - r) - 0.5 * thick, mode)

    def rect(
        self, cx: float, cy: float, w: float, h: float,
        angle_deg: float = 0.0, radius: float = 0.0, mode: str = "add",
    ) -> None:
        dx, dy = self.x - cx, self.y - cy
        if angle_deg != 0.0:
            a = math.radians(-angle_deg)
            ca, sa = math.cos(a), math.sin(a)
            dx, dy = dx * ca - dy * sa, dx * sa + dy * ca
        qx = np.abs(dx) - (0.5 * w - radius)
        qy = np.abs(dy) - (0.5 * h - radius)
        d = np.sqrt(np.maximum(qx, 0.0) ** 2 + np.maximum(qy, 0.0) ** 2) + np.minimum(np.maximum(qx, qy), 0.0) - radius
        self._op(d, mode)

    def capsule(self, x0: float, y0: float, x1: float, y1: float, r: float, mode: str = "add") -> None:
        pax, pay = self.x - x0, self.y - y0
        bax, bay = x1 - x0, y1 - y0
        h = np.clip((pax * bax + pay * bay) / max(bax * bax + bay * bay, 1e-8), 0.0, 1.0)
        self._op(np.sqrt((pax - bax * h) ** 2 + (pay - bay * h) ** 2) - r, mode)

    def poly(self, pts, mode: str = "add") -> None:
        n = len(pts)
        d2 = np.full_like(self.x, 1e9)
        s = np.ones_like(self.x)
        for i in range(n):
            ax, ay = pts[i]
            bx, by = pts[(i + 1) % n]
            ex, ey = bx - ax, by - ay
            wx, wy = self.x - ax, self.y - ay
            t = np.clip((wx * ex + wy * ey) / max(ex * ex + ey * ey, 1e-8), 0.0, 1.0)
            px, py = wx - ex * t, wy - ey * t
            d2 = np.minimum(d2, px * px + py * py)
            c1 = self.y >= ay
            c2 = self.y < by
            c3 = ex * wy > ey * wx
            flip = (c1 & c2 & c3) | ((~c1) & (~c2) & (~c3))
            s = np.where(flip, -s, s)
        self._op(s * np.sqrt(d2), mode)

    def star(self, cx: float, cy: float, r_outer: float, r_inner: float, n_pts: int = 5, angle_deg: float = 90.0, mode: str = "add") -> None:
        pts = []
        for i in range(n_pts * 2):
            ang = math.radians(angle_deg + i * (180.0 / n_pts))
            r = r_outer if i % 2 == 0 else r_inner
            pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
        self.poly(pts, mode=mode)


def _shade_glyph_rgb(
    c: _IconSDF,
    top_rgb: tuple[float, float, float],
    bot_rgb: tuple[float, float, float],
    extra_spec: np.ndarray | None = None,
) -> np.ndarray:
    """Compute crisp vertical metallic gradient + top-left 3D edge bevel for an SDF glyph."""
    vg = np.clip(0.5 + 0.55 * c.y, 0.0, 1.0)[..., None]
    top_a = np.array(top_rgb, dtype=np.float32)
    bot_a = np.array(bot_rgb, dtype=np.float32)
    rgb = bot_a * (1.0 - vg) + top_a * vg

    gy_g, gx_g = np.gradient(c.sdf)
    gn = np.sqrt(gx_g * gx_g + gy_g * gy_g) + 1e-6
    nx, ny = gx_g / gn, -gy_g / gn
    ndotl = nx * (-0.55) + ny * 0.83
    bevel_band = np.clip(1.0 - np.abs(c.sdf + 0.030) / 0.045, 0.0, 1.0)
    rgb = rgb + np.clip(ndotl, 0.0, 1.0)[..., None] * bevel_band[..., None] * 0.16
    rgb = rgb * (1.0 - np.clip(-ndotl, 0.0, 1.0)[..., None] * bevel_band[..., None] * 0.22)
    if extra_spec is not None:
        rgb = rgb + extra_spec[..., None]
    return np.clip(rgb, 0.0, 1.0)


def _render_outlined_glyph(
    c: _IconSDF,
    top_rgb: tuple[float, float, float],
    bot_rgb: tuple[float, float, float],
    outline_w: float = 0.085,
    extra_spec: np.ndarray | None = None,
    ss_factor: int = 2,
) -> np.ndarray:
    """Render a transparent-background icon with bold dark charcoal outline & metallic bevel."""
    ss = c.size
    aa = 2.2 / ss
    d = c.sdf

    # Soft dark drop shadow
    sh = max(2, int(round(4.0 * ss / 256)))
    d_sh = np.roll(np.roll(d, sh, axis=0), sh // 2, axis=1)
    d_sh[:sh, :] = 1.0
    d_sh[:, : sh // 2] = 1.0
    sh_a = (1.0 - _smoothstep(outline_w * 0.5, outline_w + 0.12, d_sh)) * 0.55

    out_a = np.clip(0.5 - (d - outline_w) / aa, 0.0, 1.0)
    fg_a = np.clip(0.5 - d / aa, 0.0, 1.0)

    fg_rgb = _shade_glyph_rgb(c, top_rgb, bot_rgb, extra_spec=extra_spec)
    dark_col = np.array([0.04, 0.045, 0.055], dtype=np.float32)

    # Premultiplied-safe composite: shadow -> dark outline -> metallic foreground
    out = np.zeros((ss, ss, 4), dtype=np.float32)
    # Shadow layer
    out[..., :3] = dark_col * sh_a[..., None]
    out[..., 3] = sh_a
    # Dark outline layer
    inv_o = 1.0 - out_a
    out[..., :3] = dark_col * out_a[..., None] + out[..., :3] * inv_o[..., None]
    out[..., 3] = out_a + out[..., 3] * inv_o
    # Foreground metallic glyph
    inv_f = 1.0 - fg_a
    out[..., :3] = fg_rgb * fg_a[..., None] + out[..., :3] * inv_f[..., None]
    out[..., 3] = fg_a + out[..., 3] * inv_f

    # Unpremultiply before downsample? Better: downsample premultiplied, then unpremultiply!
    ds = _downsample_rgba(out, ss_factor)
    a_ds = np.clip(ds[..., 3:4], 0.0, 1.0)
    rgb_ds = np.where(a_ds > 1e-4, ds[..., :3] / np.maximum(a_ds, 1e-4), 0.0)
    final = np.concatenate([np.clip(rgb_ds, 0.0, 1.0), a_ds], axis=-1)
    return f32_to_u8_rgba(final)


def _render_medallion_icon(
    c: _IconSDF,
    glyph_top: tuple[float, float, float],
    glyph_bot: tuple[float, float, float],
    disc_top: tuple[float, float, float],
    disc_bot: tuple[float, float, float],
    rim_rgb: tuple[float, float, float],
    outline_w: float = 0.068,
    extra_spec: np.ndarray | None = None,
    ss_factor: int = 2,
) -> np.ndarray:
    """Render a crisp dark-outlined circular resource medallion with sculpted metallic glyph."""
    ss = c.size
    aa = 2.2 / ss
    rad = np.sqrt(c.x * c.x + c.y * c.y)

    # Outer disc silhouette (r = 0.96)
    disc_a = np.clip(0.5 - (rad - 0.96) / aa, 0.0, 1.0)
    dark_outer = np.clip(0.5 - (rad - 0.96) / aa, 0.0, 1.0) * np.clip(0.5 + (rad - 0.87) / aa, 0.0, 1.0)
    rim_ring = np.clip(0.5 - (rad - 0.87) / aa, 0.0, 1.0) * np.clip(0.5 + (rad - 0.80) / aa, 0.0, 1.0)

    vg = np.clip(0.5 + 0.5 * c.y, 0.0, 1.0)[..., None]
    dt = np.array(disc_top, dtype=np.float32)
    db = np.array(disc_bot, dtype=np.float32)
    rm = np.array(rim_rgb, dtype=np.float32)

    # Concave gunmetal interior with subtle radial core boost behind glyph
    core = np.clip(1.0 - rad / 0.82, 0.0, 1.0) ** 1.8
    bg = db * (1.0 - vg) + dt * vg + rm * (0.16 * core)[..., None]

    # Top-left metallic highlight on rim ring
    top_lt = np.clip(-0.45 * c.x + 0.78 * c.y + 0.35, 0.35, 1.15)[..., None]
    bg = bg * (1.0 - rim_ring[..., None]) + np.clip(rm * top_lt, 0.0, 1.0) * rim_ring[..., None]
    dark_col = np.array([0.035, 0.04, 0.048], dtype=np.float32)
    bg = bg * (1.0 - dark_outer[..., None]) + dark_col * dark_outer[..., None]

    # Glyph drop shadow + bold dark outline + sculpted foreground
    d = c.sdf
    sh = max(2, int(round(5.0 * ss / 256)))
    d_sh = np.roll(np.roll(d, sh, axis=0), sh // 2, axis=1)
    d_sh[:sh, :] = 1.0
    d_sh[:, : sh // 2] = 1.0
    sh_m = (1.0 - _smoothstep(0.0, 0.14, d_sh)) * 0.72
    bg = bg * (1.0 - sh_m[..., None])

    out_m = np.clip(0.5 - (d - outline_w) / aa, 0.0, 1.0)
    bg = bg * (1.0 - 0.96 * out_m[..., None]) + dark_col * (0.96 * out_m[..., None])

    fg_m = np.clip(0.5 - d / aa, 0.0, 1.0)
    fg_rgb = _shade_glyph_rgb(c, glyph_top, glyph_bot, extra_spec=extra_spec)
    rgb = bg * (1.0 - fg_m[..., None]) + fg_rgb * fg_m[..., None]

    # Premultiply by disc alpha, downsample, unpremultiply
    out = np.zeros((ss, ss, 4), dtype=np.float32)
    out[..., :3] = rgb * disc_a[..., None]
    out[..., 3] = disc_a
    ds = _downsample_rgba(out, ss_factor)
    a_ds = np.clip(ds[..., 3:4], 0.0, 1.0)
    rgb_ds = np.where(a_ds > 1e-4, ds[..., :3] / np.maximum(a_ds, 1e-4), 0.0)
    final = np.concatenate([np.clip(rgb_ds, 0.0, 1.0), a_ds], axis=-1)
    return f32_to_u8_rgba(final)


def make_icon_manpower(size: int = 128) -> np.ndarray:
    """Crisp bright ivory-gold clenched fist on dark-outlined disc (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Compact clenched fist palm + wrist + cuff
    c.rect(0.02, -0.04, 0.76, 0.44, radius=0.12)
    c.rect(0.00, -0.40, 0.44, 0.34, radius=0.05)
    c.rect(0.00, -0.56, 0.56, 0.16, radius=0.04)
    # 4 sculpted rounded knuckles across top
    for kx, ky in ((-0.26, 0.25), (-0.08, 0.30), (0.10, 0.29), (0.27, 0.22)):
        c.ellipse(kx, ky, 0.105, 0.125)
    # Crisp dark finger divider grooves
    for kx in (-0.17, 0.01, 0.19):
        c.capsule(kx, 0.10, kx, 0.44, 0.024, mode="sub")
    # Tucked thumb crease across lower-left palm
    c.capsule(-0.38, -0.02, 0.14, -0.02, 0.032, mode="sub")
    c.capsule(0.14, -0.02, 0.14, -0.18, 0.028, mode="sub")
    return _render_medallion_icon(
        c,
        glyph_top=(1.00, 0.96, 0.80),
        glyph_bot=(0.88, 0.74, 0.42),
        disc_top=(0.20, 0.18, 0.13),
        disc_bot=(0.08, 0.07, 0.05),
        rim_rgb=(0.86, 0.72, 0.36),
    )


def make_icon_munitions(size: int = 128) -> np.ndarray:
    """Three crisp bright amber-brass artillery shells on dark-outlined disc (2x supersampled)."""
    c = _IconSDF(size * 2)
    for cx in (-0.37, 0.0, 0.37):
        # Shell casing body
        c.rect(cx, -0.14, 0.21, 0.62, radius=0.02)
        # Neck + tapered artillery projectile nose
        c.poly([
            (cx - 0.105, 0.14),
            (cx - 0.075, 0.34),
            (cx, 0.58),
            (cx + 0.075, 0.34),
            (cx + 0.105, 0.14),
        ])
        # Base rim + crisp extractor groove cutout
        c.rect(cx, -0.51, 0.24, 0.11, radius=0.02)
        c.rect(cx, -0.43, 0.26, 0.042, mode="sub")
    # Subtle brass vertical specular streak on each shell
    spec = np.zeros_like(c.x)
    for cx in (-0.37, 0.0, 0.37):
        spec = np.maximum(spec, np.exp(-((c.x - (cx - 0.035)) / 0.028) ** 2) * (c.y > -0.42) * (c.y < 0.36) * 0.22)
    return _render_medallion_icon(
        c,
        glyph_top=(1.00, 0.82, 0.34),
        glyph_bot=(0.90, 0.44, 0.10),
        disc_top=(0.23, 0.14, 0.08),
        disc_bot=(0.09, 0.05, 0.03),
        rim_rgb=(0.96, 0.60, 0.18),
        outline_w=0.055,
        extra_spec=spec,
    )


def make_icon_fuel(size: int = 128) -> np.ndarray:
    """Crisp bright sky-blue fuel droplet on dark-outlined disc (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Exact C1-tangent teardrop: circular lobe (cy=-0.18, r=0.41) + exact tangent cone to tip y=0.64
    cy, r, y_tip = -0.18, 0.41, 0.64
    dy_t = (r * r) / (y_tip - cy)
    x_t = math.sqrt(max(r * r - dy_t * dy_t, 1e-6))
    y_t = cy + dy_t
    c.circle(0.0, cy, r)
    c.poly([(-x_t, y_t), (0.0, y_tip), (x_t, y_t), (0.0, cy)])
    # Bright curved cyan-white specular crescent on upper-left of droplet
    d_hl = np.abs(np.sqrt((c.x + 0.04) ** 2 + (c.y + 0.16) ** 2) - 0.24)
    hl_ang = (c.x < -0.10) & (c.y > -0.35) & (c.y < 0.03)
    spec = np.clip(1.0 - d_hl / 0.052, 0.0, 1.0) * hl_ang.astype(np.float32) * 0.55
    return _render_medallion_icon(
        c,
        glyph_top=(0.56, 0.92, 1.00),
        glyph_bot=(0.14, 0.58, 0.94),
        disc_top=(0.09, 0.18, 0.27),
        disc_bot=(0.04, 0.08, 0.13),
        rim_rgb=(0.34, 0.80, 1.00),
        extra_spec=spec,
    )


def make_icon_pop(size: int = 128) -> np.ndarray:
    """Crisp bright white modern tactical combat helmet on dark-outlined disc (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Swept modern Kevlar combat helmet dome (facing right)
    c.ellipse(-0.02, 0.04, 0.54, 0.46)
    # Trim lower half cleanly + rear neck guard flare + front brow visor
    c.rect(0.0, -0.36, 1.40, 0.62, mode="sub")
    c.poly([
        (-0.56, -0.06), (-0.54, 0.14), (0.46, 0.10),
        (0.58, -0.05), (0.24, -0.07), (0.14, -0.22),
        (-0.34, -0.22), (-0.52, -0.14),
    ])
    # Ear-cut recess for modern FAST/ACH tactical helmet silhouette
    c.ellipse(0.08, -0.16, 0.15, 0.11, mode="sub")
    # Crisp chinstrap loop
    c.capsule(0.08, -0.12, 0.24, -0.46, 0.048)
    c.capsule(-0.18, -0.14, 0.14, -0.46, 0.048)
    c.capsule(0.14, -0.46, 0.24, -0.46, 0.048)
    # Subtle helmet band line
    c.rect(-0.04, 0.08, 0.94, 0.048, angle_deg=-4.0, mode="sub")
    return _render_medallion_icon(
        c,
        glyph_top=(0.98, 0.99, 1.00),
        glyph_bot=(0.76, 0.82, 0.88),
        disc_top=(0.14, 0.18, 0.23),
        disc_bot=(0.06, 0.08, 0.11),
        rim_rgb=(0.74, 0.82, 0.90),
    )


def make_icon_tab_build(size: int = 128) -> np.ndarray:
    """Crisp crossed tactical hammer & open-end wrench with bold dark outline (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Diagonal open-end wrench (bottom-left to top-right)
    c.capsule(-0.54, -0.54, 0.36, 0.36, 0.11)
    c.circle(0.42, 0.42, 0.29)
    c.rect(0.57, 0.57, 0.34, 0.20, angle_deg=45.0, mode="sub")
    c.circle(-0.56, -0.56, 0.14)
    c.circle(-0.56, -0.56, 0.062, mode="sub")
    # Crossed heavy construction hammer (bottom-right to top-left)
    c.capsule(0.54, -0.54, -0.34, 0.34, 0.10)
    # Heavy beveled hammer head perpendicular to handle
    c.rect(-0.36, 0.36, 0.58, 0.26, angle_deg=45.0, radius=0.05)
    return _render_outlined_glyph(
        c,
        top_rgb=(1.00, 0.95, 0.74),
        bot_rgb=(0.88, 0.66, 0.28),
        outline_w=0.090,
    )


def make_icon_tab_abilities(size: int = 128) -> np.ndarray:
    """Crisp tactical crosshair reticle & command star with bold dark outline (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Bold outer targeting ring
    c.ring(0.0, 0.0, 0.56, 0.14)
    # 4 crisp cardinal crosshair bars
    c.rect(0.0, 0.62, 0.13, 0.42, radius=0.03)
    c.rect(0.0, -0.62, 0.13, 0.42, radius=0.03)
    c.rect(0.62, 0.0, 0.42, 0.13, radius=0.03)
    c.rect(-0.62, 0.0, 0.42, 0.13, radius=0.03)
    # Sharp central 4-point strike star
    c.star(0.0, 0.0, 0.30, 0.12, n_pts=4, angle_deg=45.0)
    return _render_outlined_glyph(
        c,
        top_rgb=(1.00, 0.86, 0.36),
        bot_rgb=(0.94, 0.44, 0.12),
        outline_w=0.085,
    )


def make_icon_tab_stances(size: int = 128) -> np.ndarray:
    """Crisp sculpted armored tactical shield with bold dark outline (2x supersampled)."""
    c = _IconSDF(size * 2)
    # Classic bold armored heater shield silhouette
    c.poly([
        (-0.62, 0.70), (0.0, 0.80), (0.62, 0.70),
        (0.62, 0.06), (0.44, -0.38), (0.0, -0.80),
        (-0.44, -0.38), (-0.62, 0.06),
    ])
    # Recessed inner heraldic chevron cutout for instant silhouette detail
    c.capsule(-0.30, -0.02, 0.0, 0.26, 0.075, mode="sub")
    c.capsule(0.0, 0.26, 0.30, -0.02, 0.075, mode="sub")
    # Subtle vertical half-shield metallic split shading (bright left, cool steel right)
    half_spec = np.where(c.x < 0.0, 0.10, -0.08).astype(np.float32)
    return _render_outlined_glyph(
        c,
        top_rgb=(0.95, 0.99, 1.00),
        bot_rgb=(0.60, 0.78, 0.94),
        outline_w=0.090,
        extra_spec=half_spec,
    )


def make_alert_icon(size: int = 128) -> np.ndarray:
    """Crisp CoH golden warning medallion with bold dark exclamation mark (2x supersampled)."""
    ss = size * 2
    c = _IconSDF(ss)
    aa = 2.2 / ss
    rad = np.sqrt(c.x * c.x + c.y * c.y)

    outer_a = np.clip(0.5 - (rad - 0.94) / aa, 0.0, 1.0)
    dark_rim = np.clip(0.5 + (rad - 0.80) / aa, 0.0, 1.0)
    inner_hi = np.clip(1.0 - np.abs(rad - 0.74) / 0.04, 0.0, 1.0) * np.clip(c.y + 0.3, 0.0, 1.0)

    vg = np.clip(0.5 + 0.55 * c.y, 0.0, 1.0)[..., None]
    gold_top = np.array([1.00, 0.92, 0.30], dtype=np.float32)
    gold_bot = np.array([0.92, 0.58, 0.05], dtype=np.float32)
    col = gold_bot * (1.0 - vg) + gold_top * vg + 0.18 * inner_hi[..., None]

    dark = np.array([0.05, 0.04, 0.02], dtype=np.float32)
    col = col * (1.0 - dark_rim[..., None]) + dark * dark_rim[..., None]

    # Tapered bold exclamation mark SDF
    exc = _IconSDF(ss)
    exc.poly([(-0.13, 0.56), (0.13, 0.56), (0.09, -0.14), (-0.09, -0.14)])
    exc.circle(0.0, -0.42, 0.135)
    exc_m = np.clip(0.5 - exc.sdf / aa, 0.0, 1.0)
    col = col * (1.0 - exc_m[..., None]) + dark * exc_m[..., None]

    out = np.zeros((ss, ss, 4), dtype=np.float32)
    out[..., :3] = np.clip(col, 0.0, 1.0) * outer_a[..., None]
    out[..., 3] = outer_a
    ds = _downsample_rgba(out, 2)
    a_ds = np.clip(ds[..., 3:4], 0.0, 1.0)
    rgb_ds = np.where(a_ds > 1e-4, ds[..., :3] / np.maximum(a_ds, 1e-4), 0.0)
    return f32_to_u8_rgba(np.concatenate([np.clip(rgb_ds, 0.0, 1.0), a_ds], axis=-1))


def make_star_vp(size: int = 128) -> np.ndarray:
    """Crisp faceted 5-pointed military Victory Star with bold dark outline (2x supersampled)."""
    c = _IconSDF(size * 2)
    c.star(0.0, -0.04, 0.84, 0.35, n_pts=5, angle_deg=90.0)
    # 3D military medal facets: alternating bright & shaded halves along each of the 5 points
    ang = (np.degrees(np.arctan2(c.x, c.y + 0.04)) + 360.0) % 72.0
    facet_spec = np.where(ang < 36.0, 0.14, -0.14).astype(np.float32)
    return _render_outlined_glyph(
        c,
        top_rgb=(1.00, 0.96, 0.74),
        bot_rgb=(0.90, 0.68, 0.22),
        outline_w=0.088,
        extra_spec=facet_spec,
    )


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
        "T_Coh_Icon_Manpower.png": make_icon_manpower(128),
        "T_Coh_Icon_Munitions.png": make_icon_munitions(128),
        "T_Coh_Icon_Fuel.png": make_icon_fuel(128),
        "T_Coh_Icon_Pop.png": make_icon_pop(128),
        "T_Coh_Icon_TabBuild.png": make_icon_tab_build(128),
        "T_Coh_Icon_TabAbilities.png": make_icon_tab_abilities(128),
        "T_Coh_Icon_TabStances.png": make_icon_tab_stances(128),
        "T_Coh_AlertIcon.png": make_alert_icon(128),
        "T_Coh_StarVP.png": make_star_vp(128),
    }
    for name, img in assets.items():
        path = os.path.join(OUT_DIR, name)
        save_rgba_png(path, img)
        print(f"WROTE {path} ({img.shape[1]}x{img.shape[0]})")


if __name__ == "__main__":
    main()
