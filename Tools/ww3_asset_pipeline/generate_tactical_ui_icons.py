#!/usr/bin/env python3
"""
WW3 (UE 5.8) — 256x256 HD Tactical UI Command Icon Generator (68 Icons)
=======================================================================
Generates 68 razor-sharp, bold, high-contrast, color-coded CoH / Modern-Warfare
256x256 RGBA PNG command icons into:
  Tools/coh_ui/cmd_icons/T_Cmd_<key>.png

Also generates a HUD readability contact sheet:
  Tools/coh_ui/cmd_icons/_contact_sheet_hud_size.png
showing 24 key icons at 128x128 alongside actual 48x48 HUD button scale
(both raw and with simulated hotkey/cost-pill overlays).

Design pillars for instant readability at 40-52px in-game:
  - Full-bleed color-coded military backing plates (no wasted dark margins or corner ticks)
  - 6px vivid top category rim + radiant core glow behind silhouette
  - Auto-fitted ~1.38x-1.45x enlarged silhouettes nudged upward (+0.07) so bottom
    $500 cost pills never obscure tank treads or building foundations
  - Bold dark charcoal-black outer stroke (0.055 SDF) + strong drop shadow (10:1 contrast)
  - Sculpted bright metallic ivory-white fill with subtle category highlight & bevel sheen

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\generate_tactical_ui_icons.py
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np


DEFAULT_OUT_DIR = Path(__file__).resolve().parents[1] / "coh_ui" / "cmd_icons"
SIZE = 256


def _hex(h: str) -> Tuple[float, float, float]:
    h = h.lstrip("#")
    return (int(h[0:2], 16) / 255.0, int(h[2:4], 16) / 255.0, int(h[4:6], 16) / 255.0)


# Rich color-coded military backing plate palettes
CATEGORY_PALETTES: Dict[str, Dict[str, Tuple[float, float, float]]] = {
    "building": {
        "top":     _hex("#4A3316"),
        "bottom":  _hex("#22160A"),
        "glow":    _hex("#FFA826"),
        "rim":     _hex("#FFB946"),
        "fg_tint": (1.00, 0.97, 0.90),
    },
    "infantry": {
        "top":     _hex("#1B422D"),
        "bottom":  _hex("#0C1E15"),
        "glow":    _hex("#2CE68A"),
        "rim":     _hex("#4CF0A0"),
        "fg_tint": (0.94, 1.00, 0.96),
    },
    "vehicle": {
        "top":     _hex("#183A52"),
        "bottom":  _hex("#0B1B28"),
        "glow":    _hex("#4CC4FF"),
        "rim":     _hex("#70D4FF"),
        "fg_tint": (0.94, 0.98, 1.00),
    },
    "air": {
        "top":     _hex("#14424E"),
        "bottom":  _hex("#0A1D24"),
        "glow":    _hex("#38E8FF"),
        "rim":     _hex("#64F2FF"),
        "fg_tint": (0.93, 0.99, 1.00),
    },
    "naval": {
        "top":     _hex("#1B2F58"),
        "bottom":  _hex("#0B1428"),
        "glow":    _hex("#5C9EFF"),
        "rim":     _hex("#7EB6FF"),
        "fg_tint": (0.95, 0.98, 1.00),
    },
    "command": {
        "top":     _hex("#4A2814"),
        "bottom":  _hex("#240F0A"),
        "glow":    _hex("#FFD038"),
        "rim":     _hex("#FFDE62"),
        "fg_tint": (1.00, 0.98, 0.89),
    },
    # Fiery crimson-gold ordnance / strike override
    "strike_cmd": {
        "top":     _hex("#5C1B12"),
        "bottom":  _hex("#280807"),
        "glow":    _hex("#FF5E24"),
        "rim":     _hex("#FF8E36"),
        "fg_tint": (1.00, 0.97, 0.88),
    },
}

STRIKE_KEYS = {"strike", "barrage", "nuke", "force_fire", "artillery"}


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]
    parser = argparse.ArgumentParser(description="Generate 68 HD 256x256 RGBA tactical command icons.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for T_Cmd_*.png.")
    parser.add_argument("--size", type=int, default=SIZE, help="Icon size in pixels (default 256).")
    parser.add_argument("--no-contact-sheet", action="store_true", help="Skip contact sheet generation.")
    return parser.parse_args(argv)


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_rgba_png(path: Path, rgba_u8: np.ndarray) -> int:
    h, w, c = rgba_u8.shape
    assert c == 4 and rgba_u8.dtype == np.uint8
    stride = w * 4
    raw = np.empty((h, stride + 1), dtype=np.uint8)
    raw[:, 0] = 0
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
    return len(png_bytes)


def _smoothstep(edge0: float, edge1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - edge0) / max(1e-6, edge1 - edge0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


# ==============================================================================
# Anti-Aliased Vector SDF Rasterizer (Normalized [-1, 1] x [-1, 1], Y-up)
# ==============================================================================
class SDFCanvas:
    """Vectorized NumPy 2D SDF canvas for razor-sharp anti-aliased military silhouettes."""

    def __init__(
        self,
        size: int,
        x_grid: Optional[np.ndarray] = None,
        y_grid: Optional[np.ndarray] = None,
    ):
        self.size = size
        if x_grid is None or y_grid is None:
            coords = (np.arange(size, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
            x, y = np.meshgrid(coords, -coords)
            self.x = x
            self.y = y
        else:
            self.x = x_grid
            self.y = y_grid
        self.aa = 2.2 / size
        self.sdf = np.full((size, size), 10.0, dtype=np.float32)

    def _op(self, d: np.ndarray, mode: str = "add") -> None:
        if mode == "add":
            self.sdf = np.minimum(self.sdf, d)
        elif mode == "sub":
            self.sdf = np.maximum(self.sdf, -d)
        elif mode == "intersect":
            self.sdf = np.maximum(self.sdf, d)

    def circle(self, cx: float, cy: float, r: float, mode: str = "add") -> None:
        d = np.sqrt((self.x - cx) ** 2 + (self.y - cy) ** 2) - r
        self._op(d, mode)

    def ellipse(self, cx: float, cy: float, rx: float, ry: float, angle_deg: float = 0.0, mode: str = "add") -> None:
        dx = self.x - cx
        dy = self.y - cy
        if angle_deg != 0.0:
            a = math.radians(-angle_deg)
            ca, sa = math.cos(a), math.sin(a)
            dx, dy = dx * ca - dy * sa, dx * sa + dy * ca
        k = np.sqrt((dx / rx) ** 2 + (dy / ry) ** 2)
        d = (k - 1.0) * min(rx, ry)
        self._op(d, mode)

    def ring(self, cx: float, cy: float, r: float, thick: float, mode: str = "add") -> None:
        d = np.abs(np.sqrt((self.x - cx) ** 2 + (self.y - cy) ** 2) - r) - 0.5 * thick
        self._op(d, mode)

    def arc(self, cx: float, cy: float, r: float, thick: float, a0_deg: float, a1_deg: float, mode: str = "add") -> None:
        dx = self.x - cx
        dy = self.y - cy
        ang = (np.degrees(np.arctan2(dy, dx)) + 360.0) % 360.0
        a0 = a0_deg % 360.0
        a1 = a1_deg % 360.0
        if a0 <= a1:
            in_ang = (ang >= a0) & (ang <= a1)
        else:
            in_ang = (ang >= a0) | (ang <= a1)
        d_ring = np.abs(np.sqrt(dx * dx + dy * dy) - r) - 0.5 * thick
        p0x, p0y = cx + r * math.cos(math.radians(a0_deg)), cy + r * math.sin(math.radians(a0_deg))
        p1x, p1y = cx + r * math.cos(math.radians(a1_deg)), cy + r * math.sin(math.radians(a1_deg))
        d_cap = np.minimum(
            np.sqrt((self.x - p0x) ** 2 + (self.y - p0y) ** 2) - 0.5 * thick,
            np.sqrt((self.x - p1x) ** 2 + (self.y - p1y) ** 2) - 0.5 * thick,
        )
        d = np.where(in_ang, d_ring, d_cap)
        self._op(d, mode)

    def rect(
        self, cx: float, cy: float, w: float, h: float,
        angle_deg: float = 0.0, radius: float = 0.0, mode: str = "add",
    ) -> None:
        dx = self.x - cx
        dy = self.y - cy
        if angle_deg != 0.0:
            a = math.radians(-angle_deg)
            ca, sa = math.cos(a), math.sin(a)
            dx, dy = dx * ca - dy * sa, dx * sa + dy * ca
        qx = np.abs(dx) - (0.5 * w - radius)
        qy = np.abs(dy) - (0.5 * h - radius)
        out_d = np.sqrt(np.maximum(qx, 0.0) ** 2 + np.maximum(qy, 0.0) ** 2)
        in_d = np.minimum(np.maximum(qx, qy), 0.0)
        d = out_d + in_d - radius
        self._op(d, mode)

    def capsule(self, x0: float, y0: float, x1: float, y1: float, r: float, mode: str = "add") -> None:
        pax = self.x - x0
        pay = self.y - y0
        bax = x1 - x0
        bay = y1 - y0
        denom = bax * bax + bay * bay
        h = np.clip((pax * bax + pay * bay) / max(denom, 1e-8), 0.0, 1.0)
        d = np.sqrt((pax - bax * h) ** 2 + (pay - bay * h) ** 2) - r
        self._op(d, mode)

    def poly(self, pts: Sequence[Tuple[float, float]], mode: str = "add") -> None:
        """Exact signed distance to an arbitrary closed 2D polygon."""
        n = len(pts)
        d2 = np.full_like(self.x, 1e9)
        s = np.ones_like(self.x)
        for i in range(n):
            ax, ay = pts[i]
            bx, by = pts[(i + 1) % n]
            ex, ey = bx - ax, by - ay
            wx, wy = self.x - ax, self.y - ay
            denom = ex * ex + ey * ey
            t = np.clip((wx * ex + wy * ey) / max(denom, 1e-8), 0.0, 1.0)
            px, py = wx - ex * t, wy - ey * t
            d2 = np.minimum(d2, px * px + py * py)

            c1 = self.y >= ay
            c2 = self.y < by
            c3 = ex * wy > ey * wx
            flip = (c1 & c2 & c3) | ((~c1) & (~c2) & (~c3))
            s = np.where(flip, -s, s)
        d = s * np.sqrt(d2)
        self._op(d, mode)

    def star(
        self, cx: float, cy: float, r_outer: float, r_inner: float,
        n_pts: int = 5, angle_deg: float = 90.0, mode: str = "add",
    ) -> None:
        pts = []
        for i in range(n_pts * 2):
            ang = math.radians(angle_deg + i * (180.0 / n_pts))
            r = r_outer if i % 2 == 0 else r_inner
            pts.append((cx + r * math.cos(ang), cy + r * math.sin(ang)))
        self.poly(pts, mode=mode)

    def chevron(self, cx: float, cy: float, w: float, h: float, thick: float, up: bool = True, mode: str = "add") -> None:
        s = 1.0 if up else -1.0
        self.capsule(cx - 0.5 * w, cy - 0.5 * h * s, cx, cy + 0.5 * h * s, 0.5 * thick, mode=mode)
        self.capsule(cx, cy + 0.5 * h * s, cx + 0.5 * w, cy - 0.5 * h * s, 0.5 * thick, mode=mode)

    def alpha_mask(self, sdf: Optional[np.ndarray] = None) -> np.ndarray:
        d = self.sdf if sdf is None else sdf
        return np.clip(0.5 - d / self.aa, 0.0, 1.0)


# ==============================================================================
# Shared Silhouette Building Blocks (Bolded for 48px HUD Clarity)
# ==============================================================================
def _draw_person_bust(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    c.circle(cx, cy + 0.25 * s, 0.145 * s)
    c.poly([
        (cx - 0.30 * s, cy - 0.24 * s),
        (cx - 0.24 * s, cy + 0.06 * s),
        (cx - 0.09 * s, cy + 0.10 * s),
        (cx + 0.09 * s, cy + 0.10 * s),
        (cx + 0.24 * s, cy + 0.06 * s),
        (cx + 0.30 * s, cy - 0.24 * s),
    ])


def _draw_soldier_stand(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    # Bold tactical helmet + head
    c.circle(cx, cy + 0.42 * s, 0.12 * s)
    c.rect(cx + 0.03 * s, cy + 0.44 * s, 0.26 * s, 0.08 * s, radius=0.025 * s)
    # Sturdy torso + wide stance legs
    c.poly([
        (cx - 0.15 * s, cy + 0.29 * s),
        (cx + 0.14 * s, cy + 0.29 * s),
        (cx + 0.13 * s, cy - 0.02 * s),
        (cx + 0.21 * s, cy - 0.44 * s),
        (cx + 0.07 * s, cy - 0.44 * s),
        (cx + 0.00 * s, cy - 0.11 * s),
        (cx - 0.07 * s, cy - 0.44 * s),
        (cx - 0.21 * s, cy - 0.44 * s),
        (cx - 0.13 * s, cy - 0.02 * s),
    ])
    # Bold assault rifle held forward
    c.capsule(cx - 0.10 * s, cy + 0.14 * s, cx + 0.46 * s, cy + 0.21 * s, 0.044 * s)
    c.rect(cx + 0.16 * s, cy + 0.09 * s, 0.065 * s, 0.14 * s, angle_deg=-15.0)


def _draw_crosshair(c: SDFCanvas, cx: float, cy: float, r: float, thick: float = 0.052) -> None:
    c.ring(cx, cy, r, thick)
    c.rect(cx, cy + r, thick, r * 0.62)
    c.rect(cx, cy - r, thick, r * 0.62)
    c.rect(cx + r, cy, r * 0.62, thick)
    c.rect(cx - r, cy, r * 0.62, thick)


def _draw_tank_hull(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    # Chunky tracks + crisp roadwheel notches
    c.rect(cx, cy - 0.22 * s, 0.98 * s, 0.21 * s, radius=0.08 * s)
    for wx in (-0.33, -0.165, 0.0, 0.165, 0.33):
        c.circle(cx + wx * s, cy - 0.22 * s, 0.046 * s, mode="sub")
    # Armored sloped glacis hull
    c.poly([
        (cx - 0.51 * s, cy - 0.13 * s),
        (cx - 0.44 * s, cy + 0.04 * s),
        (cx + 0.42 * s, cy + 0.04 * s),
        (cx + 0.53 * s, cy - 0.11 * s),
    ])


# ==============================================================================
# 68 Tactical Command Icon Definitions
# ==============================================================================
def draw_icon(key: str, c: SDFCanvas) -> None:
    # ---- BUILDINGS (amber) ----
    if key == "hq":
        c.rect(0.0, -0.34, 1.08, 0.15, radius=0.025)
        c.poly([(-0.48, -0.27), (-0.42, 0.15), (0.42, 0.15), (0.48, -0.27)])
        c.rect(-0.20, 0.27, 0.38, 0.16, radius=0.025)
        c.capsule(0.24, 0.12, 0.24, 0.52, 0.036)
        c.circle(0.24, 0.52, 0.052)
        c.star(0.0, -0.06, 0.16, 0.068, mode="sub")
    elif key == "gen":
        for sx in (-0.26, 0.26):
            c.poly([(sx - 0.20, -0.38), (sx - 0.13, 0.24), (sx + 0.13, 0.24), (sx + 0.20, -0.38)])
            c.rect(sx, 0.27, 0.30, 0.075, radius=0.02)
        # Clear gap behind lightning bolt so it pops crisply at 48px
        c.poly([(0.08, 0.48), (-0.19, 0.00), (-0.01, 0.00), (-0.11, -0.40), (0.21, 0.10), (0.03, 0.10)], mode="sub")
        c.poly([(0.05, 0.45), (-0.14, 0.03), (0.02, 0.03), (-0.07, -0.36), (0.16, 0.08), (0.00, 0.08)])
    elif key == "barracks":
        c.poly([(-0.54, 0.04), (0.0, 0.44), (0.54, 0.04), (0.46, -0.36), (-0.46, -0.36)])
        c.rect(0.0, -0.25, 0.22, 0.22, mode="sub")
        c.chevron(0.0, 0.16, 0.34, 0.14, 0.068, mode="sub")
        c.chevron(0.0, 0.02, 0.34, 0.14, 0.068, mode="sub")
    elif key == "factory":
        c.poly([
            (-0.52, -0.36), (-0.52, 0.25), (-0.18, 0.06),
            (-0.18, 0.25), (0.16, 0.06), (0.16, 0.25),
            (0.50, 0.05), (0.50, -0.36),
        ])
        c.rect(-0.34, 0.38, 0.12, 0.26, radius=0.02)
        c.circle(0.0, -0.14, 0.16, mode="sub")
        c.circle(0.0, -0.14, 0.072)
    elif key == "airfield":
        c.poly([(-0.56, -0.38), (-0.30, 0.02), (0.56, 0.02), (0.56, -0.38)])
        c.rect(0.0, -0.18, 0.22, 0.065, mode="sub")
        c.rect(-0.36, -0.18, 0.16, 0.065, mode="sub")
        c.rect(0.36, -0.18, 0.16, 0.065, mode="sub")
        c.rect(-0.34, 0.22, 0.14, 0.34)
        c.rect(-0.34, 0.40, 0.30, 0.12, radius=0.025)
        # Bold jet silhouette taking off above runway
        c.poly([(0.10, 0.12), (0.34, 0.44), (0.46, 0.46), (0.36, 0.14)])
        c.capsule(0.14, 0.26, 0.46, 0.34, 0.045)
    elif key == "turret":
        c.poly([(-0.48, -0.36), (-0.36, -0.07), (0.36, -0.07), (0.48, -0.36)])
        c.ellipse(0.0, -0.01, 0.34, 0.23)
        c.capsule(0.16, 0.06, 0.56, 0.14, 0.052)
        c.capsule(0.16, -0.04, 0.54, 0.04, 0.046)
    elif key == "sam":
        c.rect(0.0, -0.32, 0.86, 0.17, radius=0.03)
        c.rect(0.0, -0.16, 0.36, 0.22)
        for dy in (-0.09, 0.09):
            c.rect(0.04, 0.10 + dy, 0.64, 0.12, angle_deg=32.0, radius=0.025)
        c.capsule(-0.14, 0.00, 0.50, 0.42, 0.042)
    elif key == "radar":
        # Armored radar pedestal + angled wide phased-array dish + bold scan waves
        c.poly([(-0.40, -0.38), (-0.28, -0.12), (0.28, -0.12), (0.40, -0.38)])
        c.rect(-0.08, -0.04, 0.22, 0.22, radius=0.02)
        c.rect(-0.10, 0.18, 0.52, 0.16, angle_deg=-38.0, radius=0.04)
        c.capsule(-0.10, 0.18, 0.12, 0.36, 0.038)
        c.circle(0.13, 0.37, 0.055)
        c.arc(0.08, 0.28, 0.24, 0.060, -10, 95)
        c.arc(0.08, 0.28, 0.40, 0.060, -10, 95)
    elif key == "depot":
        c.rect(-0.24, -0.22, 0.36, 0.30, radius=0.025)
        c.rect(0.20, -0.22, 0.36, 0.30, radius=0.025)
        c.rect(-0.02, 0.12, 0.36, 0.28, radius=0.025)
        c.capsule(-0.44, -0.36, -0.44, 0.44, 0.044)
        c.capsule(-0.44, 0.42, 0.36, 0.42, 0.044)
        c.capsule(0.26, 0.42, 0.26, 0.20, 0.030)
    elif key == "econ":
        c.poly([(-0.36, -0.38), (-0.09, 0.42), (0.09, 0.42), (0.36, -0.38)])
        c.rect(0.0, -0.10, 0.26, 0.075, mode="sub")
        c.rect(0.0, 0.12, 0.15, 0.065, mode="sub")
        c.capsule(-0.42, 0.22, 0.42, 0.36, 0.050)
        c.rect(0.42, 0.26, 0.16, 0.22, radius=0.025)
    elif key == "shipyard":
        c.poly([(-0.54, -0.14), (-0.36, -0.34), (0.36, -0.34), (0.54, -0.14)])
        c.rect(0.0, -0.02, 0.42, 0.18)
        c.capsule(-0.42, -0.36, -0.42, 0.42, 0.046)
        c.capsule(-0.42, 0.40, 0.38, 0.40, 0.046)
        c.capsule(0.18, 0.40, 0.18, 0.14, 0.032)
    elif key == "uplink":
        c.poly([(-0.28, -0.38), (-0.10, -0.06), (0.10, -0.06), (0.28, -0.38)])
        c.arc(-0.08, 0.14, 0.36, 0.115, 130, 310)
        c.capsule(-0.08, 0.14, 0.18, 0.36, 0.036)
        c.circle(0.19, 0.37, 0.055)
        c.arc(0.08, 0.26, 0.23, 0.058, -15, 105)
        c.arc(0.08, 0.26, 0.39, 0.058, -15, 105)
    elif key == "fort":
        c.poly([(-0.52, -0.34), (-0.42, 0.18), (0.42, 0.18), (0.52, -0.34)])
        c.rect(-0.34, 0.28, 0.19, 0.18)
        c.rect(0.0, 0.28, 0.19, 0.18)
        c.rect(0.34, 0.28, 0.19, 0.18)
        c.rect(0.0, -0.02, 0.52, 0.12, mode="sub")
    elif key == "tunnel":
        c.poly([(-0.54, -0.34), (-0.38, 0.30), (0.38, 0.30), (0.54, -0.34)])
        c.circle(0.0, -0.04, 0.27, mode="sub")
        c.rect(0.0, -0.19, 0.54, 0.30, mode="sub")
        c.chevron(0.0, -0.12, 0.26, 0.16, 0.068, up=True)
    elif key == "coast":
        c.poly([(-0.50, -0.20), (-0.34, 0.18), (0.28, 0.18), (0.40, -0.20)])
        c.capsule(0.16, 0.07, 0.58, 0.20, 0.058)
        c.arc(-0.28, -0.36, 0.18, 0.058, 20, 160)
        c.arc(0.08, -0.36, 0.18, 0.058, 20, 160)
        c.arc(0.42, -0.36, 0.18, 0.058, 20, 160)
    elif key == "radio":
        c.poly([(-0.30, -0.40), (-0.05, 0.44), (0.05, 0.44), (0.30, -0.40)])
        c.rect(0.0, -0.14, 0.24, 0.07, mode="sub")
        c.rect(0.0, 0.10, 0.13, 0.06, mode="sub")
        c.circle(0.0, 0.44, 0.065)
        c.arc(0.0, 0.44, 0.22, 0.055, -35, 35)
        c.arc(0.0, 0.44, 0.37, 0.055, -35, 35)
        c.arc(0.0, 0.44, 0.22, 0.055, 145, 215)
        c.arc(0.0, 0.44, 0.37, 0.055, 145, 215)
    elif key == "upgrade":
        c.chevron(0.0, 0.26, 0.58, 0.26, 0.135, up=True)
        c.chevron(0.0, 0.00, 0.58, 0.26, 0.135, up=True)
        c.chevron(0.0, -0.26, 0.58, 0.26, 0.135, up=True)

    # ---- VEHICLES (sky-blue) ----
    elif key == "dozer":
        c.rect(-0.14, -0.24, 0.68, 0.20, radius=0.07)
        c.rect(-0.16, 0.03, 0.54, 0.28, radius=0.035)
        c.rect(-0.24, 0.24, 0.30, 0.20, radius=0.025)
        c.capsule(0.08, -0.16, 0.38, -0.20, 0.048)
        c.poly([(0.34, -0.34), (0.50, -0.34), (0.56, 0.10), (0.40, 0.10)])
    elif key == "harv":
        c.rect(-0.10, -0.01, 0.56, 0.32, radius=0.035)
        c.poly([(0.22, -0.16), (0.22, 0.14), (0.48, 0.14), (0.55, -0.16)])
        c.poly([(-0.48, 0.17), (0.18, 0.17), (0.10, 0.34), (-0.40, 0.34)])
        for wx in (-0.30, 0.04, 0.38):
            c.circle(wx, -0.22, 0.12)
            c.circle(wx, -0.22, 0.05, mode="sub")
    elif key == "ammot":
        c.rect(-0.16, 0.04, 0.64, 0.36, radius=0.035)
        c.poly([(0.20, -0.14), (0.20, 0.18), (0.46, 0.18), (0.55, -0.14)])
        for wx in (-0.34, -0.06, 0.36):
            c.circle(wx, -0.22, 0.115)
            c.circle(wx, -0.22, 0.046, mode="sub")
        for bx in (-0.28, -0.16, -0.04):
            c.capsule(bx, -0.03, bx, 0.16, 0.034, mode="sub")
    elif key == "tank":
        _draw_tank_hull(c, -0.06, -0.06, 1.0)
        # Sleek angular modern MBT turret seated cleanly on hull
        c.poly([(-0.34, -0.02), (-0.22, 0.24), (0.20, 0.24), (0.32, -0.02)])
        # Long 120mm cannon barrel + bore evacuator bulge
        c.capsule(0.22, 0.14, 0.64, 0.16, 0.044)
        c.capsule(0.38, 0.15, 0.48, 0.155, 0.064)
    elif key == "ifv":
        # Bradley / BMP IFV: solid tracked chassis + tall troop hull + turret + ATGM pod
        _draw_tank_hull(c, -0.04, -0.08, 0.98)
        c.poly([(-0.46, -0.06), (-0.42, 0.14), (0.36, 0.14), (0.46, -0.06)])
        # Mid-mounted angular IFV turret + TOW/ATGM missile pod on rear-left
        c.poly([(-0.20, 0.12), (-0.12, 0.34), (0.20, 0.34), (0.26, 0.12)])
        c.rect(-0.26, 0.25, 0.18, 0.16, radius=0.025)
        # Punchy 25mm autocannon barrel
        c.capsule(0.22, 0.24, 0.58, 0.29, 0.038)
    elif key == "jeep":
        c.poly([(-0.50, -0.14), (-0.44, 0.12), (-0.22, 0.26), (0.18, 0.26), (0.32, 0.08), (0.52, 0.06), (0.52, -0.14)])
        # Crisp armored windshield & side cab windows
        c.poly([(-0.18, 0.08), (-0.14, 0.20), (0.12, 0.20), (0.20, 0.08)], mode="sub")
        for wx in (-0.30, 0.30):
            c.circle(wx, -0.20, 0.135)
            c.circle(wx, -0.20, 0.056, mode="sub")
        c.capsule(-0.02, 0.24, -0.02, 0.38, 0.038)
        c.capsule(-0.02, 0.38, 0.42, 0.43, 0.038)
    elif key == "raidlead":
        c.poly([(-0.50, -0.14), (-0.44, 0.12), (-0.10, 0.26), (0.26, 0.26), (0.52, 0.04), (0.52, -0.14)])
        for wx in (-0.32, 0.30):
            c.circle(wx, -0.20, 0.135)
            c.circle(wx, -0.20, 0.056, mode="sub")
        c.capsule(-0.34, 0.14, -0.34, 0.50, 0.028)
        c.poly([(-0.34, 0.50), (-0.02, 0.40), (-0.34, 0.30)])
        c.star(0.06, 0.04, 0.115, 0.050, mode="sub")
    elif key == "arty":
        _draw_tank_hull(c, -0.06, -0.12, 0.96)
        c.rect(-0.20, 0.07, 0.44, 0.26, radius=0.035)
        c.capsule(-0.04, 0.15, 0.54, 0.47, 0.048)
        # Muzzle brake
        c.rect(0.55, 0.48, 0.10, 0.12, angle_deg=30.0, radius=0.02)
    elif key == "aa":
        _draw_tank_hull(c, 0.0, -0.12, 0.96)
        c.rect(0.0, 0.04, 0.46, 0.22, radius=0.035)
        c.capsule(0.10, 0.12, 0.48, 0.48, 0.040)
        c.capsule(0.00, 0.16, 0.36, 0.52, 0.040)
        c.capsule(-0.14, 0.12, -0.24, 0.24, 0.036)
        c.arc(-0.24, 0.26, 0.15, 0.064, 45, 225)
    elif key == "ew":
        _draw_tank_hull(c, 0.0, -0.14, 0.94)
        c.rect(0.0, 0.04, 0.46, 0.20, radius=0.035)
        c.arc(-0.04, 0.28, 0.19, 0.070, 120, 300)
        c.arc(0.14, 0.34, 0.21, 0.052, -35, 55)
        c.arc(0.14, 0.34, 0.36, 0.052, -35, 55)
    elif key == "idome":
        c.arc(0.0, -0.32, 0.56, 0.075, 0, 180)
        c.rect(0.0, -0.34, 0.98, 0.12, radius=0.025)
        c.capsule(-0.18, -0.26, 0.18, 0.18, 0.048)
        c.capsule(0.18, -0.26, -0.14, 0.22, 0.048)

    # ---- INFANTRY (emerald) ----
    elif key == "inf":
        _draw_soldier_stand(c, -0.06, 0.0, 1.02)
    elif key == "at":
        _draw_soldier_stand(c, -0.10, -0.04, 0.92)
        c.capsule(-0.34, 0.22, 0.48, 0.36, 0.075)
        c.poly([(-0.42, 0.11), (-0.30, 0.22), (-0.42, 0.33)])
        # Warhead tip
        c.poly([(0.44, 0.28), (0.58, 0.38), (0.42, 0.44)])
    elif key == "atgm":
        c.capsule(-0.22, -0.36, 0.04, 0.08, 0.038)
        c.capsule(0.28, -0.36, 0.04, 0.08, 0.038)
        c.capsule(0.04, -0.36, 0.04, 0.08, 0.038)
        c.rect(0.04, 0.16, 0.80, 0.18, angle_deg=12.0, radius=0.035)
        c.rect(0.04, 0.32, 0.22, 0.13, angle_deg=12.0, radius=0.025)
    elif key == "sniper":
        _draw_crosshair(c, 0.10, 0.04, 0.39, 0.052)
        c.capsule(-0.48, -0.08, 0.56, 0.12, 0.048)
        c.rect(-0.02, 0.13, 0.26, 0.10, angle_deg=10.0, radius=0.025)
    elif key == "mortar":
        c.rect(-0.18, -0.36, 0.46, 0.11, radius=0.025)
        c.capsule(-0.22, -0.32, 0.26, 0.26, 0.085)
        c.capsule(0.18, -0.32, 0.06, 0.06, 0.040)
        c.arc(0.10, 0.10, 0.42, 0.055, 25, 85)
    elif key == "recon":
        c.circle(-0.16, -0.02, 0.18)
        c.circle(0.16, -0.02, 0.18)
        c.rect(0.0, -0.02, 0.26, 0.12)
        c.circle(-0.16, -0.02, 0.095, mode="sub")
        c.circle(0.16, -0.02, 0.095, mode="sub")
        c.arc(0.0, 0.20, 0.36, 0.058, 45, 135)
    elif key == "medic":
        # Ultra-clear bold medical cross (instant 48px recognition)
        c.rect(0.0, 0.0, 0.86, 0.30, radius=0.045)
        c.rect(0.0, 0.0, 0.30, 0.86, radius=0.045)
    elif key == "eng":
        # Combat engineer: bold open-end wrench + toothed mechanical gear
        c.capsule(-0.34, -0.34, 0.24, 0.24, 0.088)
        c.circle(0.28, 0.28, 0.22)
        c.rect(0.39, 0.39, 0.25, 0.15, angle_deg=45.0, mode="sub")
        c.circle(-0.36, -0.36, 0.12)
        c.circle(-0.36, -0.36, 0.052, mode="sub")
        # 6-tooth mechanical gear in top-left quadrant
        c.circle(-0.26, 0.24, 0.16)
        for ang in (0.0, 60.0, 120.0):
            c.rect(-0.26, 0.24, 0.42, 0.095, angle_deg=ang, radius=0.02)
        c.circle(-0.26, 0.24, 0.075, mode="sub")
    elif key == "sapper":
        c.capsule(-0.34, -0.34, 0.26, 0.26, 0.075)
        c.circle(0.30, 0.30, 0.18)
        c.rect(0.39, 0.39, 0.22, 0.13, angle_deg=45.0, mode="sub")
        c.rect(-0.22, 0.24, 0.28, 0.24, radius=0.035)
    elif key == "guer":
        _draw_person_bust(c, 0.0, -0.10, 1.0)
        c.rect(0.0, 0.17, 0.34, 0.11, radius=0.03)
        c.capsule(-0.38, -0.20, 0.42, 0.28, 0.045)
    elif key == "spy":
        c.poly([(-0.36, -0.34), (-0.24, 0.18), (0.0, 0.46), (0.24, 0.18), (0.36, -0.34)])
        c.ellipse(0.0, 0.10, 0.22, 0.11, mode="sub")
        c.circle(0.0, 0.10, 0.068)
    elif key == "officer":
        _draw_person_bust(c, 0.0, -0.12, 1.0)
        c.poly([(-0.22, 0.21), (-0.26, 0.38), (0.26, 0.38), (0.22, 0.21)])
        c.rect(0.04, 0.21, 0.36, 0.06)
        c.star(0.0, -0.14, 0.125, 0.052, mode="sub")
    elif key == "hero":
        c.star(0.0, 0.12, 0.42, 0.17)
        c.chevron(0.0, -0.32, 0.58, 0.22, 0.11, up=True)
    elif key == "leader":
        _draw_person_bust(c, 0.0, -0.16, 0.96)
        for sx in (-0.26, 0.0, 0.26):
            c.star(sx, 0.36, 0.115, 0.048)
    elif key == "squad":
        _draw_person_bust(c, -0.29, -0.10, 0.66)
        _draw_person_bust(c,  0.29, -0.10, 0.66)
        _draw_person_bust(c,  0.00,  0.06, 0.74)

    # ---- AIR & DRONES (cyan) ----
    elif key == "drone":
        c.capsule(0.0, -0.44, 0.0, 0.48, 0.068)
        c.poly([(-0.56, 0.03), (0.0, 0.18), (0.56, 0.03), (0.56, -0.08), (0.0, 0.03), (-0.56, -0.08)])
        c.poly([(-0.24, -0.38), (0.0, -0.25), (0.24, -0.38), (0.24, -0.47), (-0.24, -0.47)])
    elif key == "tb2":
        c.capsule(0.0, -0.20, 0.0, 0.46, 0.068)
        c.rect(0.0, 0.06, 1.10, 0.13, radius=0.025)
        c.capsule(-0.18, 0.06, -0.18, -0.42, 0.038)
        c.capsule(0.18, 0.06, 0.18, -0.42, 0.038)
        c.poly([(-0.24, -0.42), (0.0, -0.26), (0.24, -0.42), (0.19, -0.48), (0.0, -0.34), (-0.19, -0.48)])
    elif key == "fpvt":
        c.rect(0.0, 0.0, 0.22, 0.36, radius=0.045)
        for sx in (-0.32, 0.32):
            for sy in (-0.32, 0.32):
                c.capsule(0.0, 0.0, sx, sy, 0.042)
                c.ring(sx, sy, 0.20, 0.058)
                c.circle(sx, sy, 0.062)
    elif key == "heli":
        c.rect(0.0, 0.34, 1.06, 0.072, radius=0.025)
        c.capsule(0.0, 0.14, 0.0, 0.34, 0.046)
        c.ellipse(-0.08, 0.05, 0.34, 0.18)
        c.capsule(0.16, 0.09, 0.54, 0.16, 0.048)
        c.capsule(0.54, 0.02, 0.54, 0.30, 0.036)
        c.capsule(-0.28, -0.18, 0.18, -0.18, 0.036)
        c.capsule(-0.16, -0.06, -0.16, -0.18, 0.028)
        c.capsule(0.06, -0.06, 0.06, -0.18, 0.028)
    elif key == "jet":
        c.poly([
            (0.0, 0.58), (0.11, 0.24), (0.56, -0.16), (0.56, -0.29),
            (0.15, -0.21), (0.26, -0.48), (0.09, -0.48), (0.0, -0.35),
            (-0.09, -0.48), (-0.26, -0.48), (-0.15, -0.21), (-0.56, -0.29),
            (-0.56, -0.16), (-0.11, 0.24),
        ])
    elif key == "airlift":
        c.capsule(0.0, -0.42, 0.0, 0.46, 0.082)
        c.poly([(-0.58, 0.03), (0.0, 0.18), (0.58, 0.03), (0.54, -0.11), (-0.54, -0.11)])
        c.poly([(-0.26, -0.37), (0.0, -0.26), (0.26, -0.37), (0.22, -0.47), (-0.22, -0.47)])
        c.arc(0.0, -0.20, 0.21, 0.052, 0, 180)
        c.rect(0.0, -0.44, 0.18, 0.16, radius=0.025)

    # ---- NAVAL (steel-blue) ----
    elif key == "boat":
        c.poly([(-0.52, -0.24), (-0.42, 0.02), (0.48, 0.02), (0.58, -0.24)])
        c.poly([(-0.24, 0.02), (-0.16, 0.22), (0.14, 0.22), (0.22, 0.02)])
        c.capsule(0.28, 0.05, 0.52, 0.16, 0.040)
    elif key == "ship":
        c.poly([(-0.58, -0.24), (-0.50, -0.01), (0.52, -0.01), (0.62, -0.24)])
        c.poly([(-0.28, -0.01), (-0.22, 0.26), (0.20, 0.26), (0.28, -0.01)])
        c.rect(0.0, 0.37, 0.16, 0.24)
        c.capsule(0.32, 0.03, 0.54, 0.16, 0.040)
    elif key == "carrier":
        c.poly([(-0.58, -0.15), (-0.50, 0.17), (0.52, 0.23), (0.58, -0.09), (0.20, -0.19), (-0.58, -0.15)])
        c.rect(-0.10, 0.26, 0.22, 0.18)
        c.rect(0.0, 0.02, 0.72, 0.055, angle_deg=4.0, mode="sub")
    elif key == "sub":
        c.ellipse(0.0, -0.08, 0.56, 0.18)
        c.poly([(-0.16, 0.06), (-0.10, 0.30), (0.12, 0.30), (0.18, 0.06)])
        c.capsule(-0.02, 0.28, -0.02, 0.46, 0.034)
        c.capsule(-0.02, 0.46, 0.10, 0.46, 0.034)
        c.rect(-0.50, -0.08, 0.12, 0.28, radius=0.025)

    # ---- COMMANDER / ABILITIES (gold / strike crimson-gold) ----
    elif key == "barrage":
        # 3 clearly separated incoming rockets + jagged ground impact explosion
        for ox, oy in ((-0.36, 0.18), (0.00, 0.26), (0.36, 0.14)):
            c.capsule(ox - 0.11, oy + 0.22, ox + 0.05, oy - 0.04, 0.058)
        c.poly([
            (-0.44, -0.38), (-0.26, -0.10), (-0.10, -0.25),
            (0.02, -0.04), (0.14, -0.25), (0.28, -0.10), (0.44, -0.38),
        ])
    elif key == "strike":
        # Precision crosshair + plunging guided bomb pointing down-left into bullseye
        _draw_crosshair(c, -0.06, -0.12, 0.34, 0.054)
        # Bomb body plunging toward (-0.02, -0.06) with nose cone & swept tail fins
        c.capsule(0.32, 0.36, 0.04, 0.00, 0.072)
        c.poly([(-0.08, -0.12), (0.11, -0.04), (-0.01, 0.06)])
        # Tail stabilizer fins at top-right
        c.poly([(0.24, 0.42), (0.44, 0.46), (0.42, 0.26), (0.30, 0.34)])
    elif key == "nuke":
        # Iconic bold radiation trefoil emblem
        c.circle(0.0, 0.0, 0.13)
        for base_ang in (30.0, 150.0, 270.0):
            c.arc(0.0, 0.0, 0.36, 0.24, base_ang, base_ang + 52.0)
    elif key == "digin":
        c.poly([(-0.48, -0.34), (-0.34, -0.05), (0.34, -0.05), (0.48, -0.34)])
        c.capsule(-0.06, 0.46, 0.14, 0.04, 0.048)
        c.poly([(0.05, 0.10), (0.26, 0.14), (0.24, -0.09), (0.03, -0.05)])
    elif key == "retreat":
        c.capsule(-0.28, 0.0, 0.42, 0.0, 0.075)
        c.poly([(-0.48, 0.0), (-0.10, 0.34), (-0.01, 0.25), (-0.26, 0.0), (-0.01, -0.25), (-0.10, -0.34)])
        c.poly([(0.06, 0.0), (0.38, 0.28), (0.46, 0.19), (0.24, 0.0), (0.46, -0.19), (0.38, -0.28)])
    elif key == "hold":
        c.poly([(-0.38, 0.38), (0.38, 0.38), (0.38, -0.04), (0.0, -0.46), (-0.38, -0.04)])
        c.rect(0.0, 0.03, 0.34, 0.34, radius=0.045, mode="sub")
    elif key == "attack_move":
        _draw_crosshair(c, 0.14, 0.14, 0.27, 0.054)
        c.capsule(-0.42, -0.38, 0.14, 0.14, 0.072)
        c.poly([(0.22, 0.22), (-0.08, 0.20), (0.16, -0.08)])
    elif key == "force_fire":
        _draw_crosshair(c, 0.0, 0.0, 0.42, 0.062)
        c.star(0.0, 0.0, 0.24, 0.10, n_pts=8)
    elif key == "guard":
        c.poly([(-0.40, 0.42), (0.40, 0.42), (0.40, -0.02), (0.0, -0.46), (-0.40, -0.02)])
        c.poly([(-0.23, 0.26), (0.23, 0.26), (0.23, 0.0), (0.0, -0.28), (-0.23, 0.0)], mode="sub")
        c.star(0.0, 0.04, 0.15, 0.065)
    elif key == "smoke":
        c.rect(-0.24, -0.24, 0.20, 0.34, angle_deg=18.0, radius=0.035)
        for cx, cy, r in ((0.02, 0.02, 0.21), (0.24, 0.16, 0.23), (-0.04, 0.26, 0.19), (0.32, -0.08, 0.17)):
            c.circle(cx, cy, r)
    elif key == "repair":
        c.capsule(-0.34, -0.34, 0.24, 0.24, 0.090)
        c.circle(0.28, 0.28, 0.22)
        c.rect(0.39, 0.39, 0.26, 0.15, angle_deg=45.0, mode="sub")
        c.circle(-0.36, -0.36, 0.115)
    elif key == "sell":
        c.ring(0.0, 0.12, 0.32, 0.095)
        c.capsule(0.0, 0.48, 0.0, -0.24, 0.052)
        c.chevron(0.0, -0.30, 0.44, 0.24, 0.105, up=False)
    elif key == "rally":
        c.ellipse(0.0, -0.34, 0.38, 0.13)
        c.ellipse(0.0, -0.34, 0.21, 0.06, mode="sub")
        c.capsule(-0.18, -0.34, -0.18, 0.46, 0.052)
        c.poly([(-0.18, 0.46), (0.40, 0.28), (-0.18, 0.10)])
    elif key == "perk":
        c.ring(0.0, 0.0, 0.46, 0.085)
        c.star(0.0, 0.0, 0.31, 0.135)
    elif key == "power":
        c.ring(0.0, 0.0, 0.46, 0.085)
        c.poly([(0.09, 0.38), (-0.20, -0.02), (0.02, -0.02), (-0.09, -0.38), (0.20, 0.04), (0.0, 0.04)])


ICON_KEYS: List[Tuple[str, str]] = [
    # Buildings (17)
    ("hq", "building"), ("gen", "building"), ("barracks", "building"), ("factory", "building"),
    ("airfield", "building"), ("turret", "building"), ("sam", "building"), ("radar", "building"),
    ("depot", "building"), ("econ", "building"), ("shipyard", "building"), ("uplink", "building"),
    ("fort", "building"), ("tunnel", "building"), ("coast", "building"), ("radio", "building"),
    ("upgrade", "building"),
    # Vehicles (11)
    ("dozer", "vehicle"), ("harv", "vehicle"), ("ammot", "vehicle"), ("tank", "vehicle"),
    ("ifv", "vehicle"), ("jeep", "vehicle"), ("raidlead", "vehicle"), ("arty", "vehicle"),
    ("aa", "vehicle"), ("ew", "vehicle"), ("idome", "vehicle"),
    # Infantry (15)
    ("inf", "infantry"), ("at", "infantry"), ("atgm", "infantry"), ("sniper", "infantry"),
    ("mortar", "infantry"), ("recon", "infantry"), ("medic", "infantry"), ("eng", "infantry"),
    ("sapper", "infantry"), ("guer", "infantry"), ("spy", "infantry"), ("officer", "infantry"),
    ("hero", "infantry"), ("leader", "infantry"), ("squad", "infantry"),
    # Air / Drones (6)
    ("drone", "air"), ("tb2", "air"), ("fpvt", "air"), ("heli", "air"),
    ("jet", "air"), ("airlift", "air"),
    # Naval (4)
    ("boat", "naval"), ("ship", "naval"), ("carrier", "naval"), ("sub", "naval"),
    # Commander / Abilities (15)
    ("barrage", "command"), ("strike", "command"), ("nuke", "command"), ("digin", "command"),
    ("retreat", "command"), ("hold", "command"), ("attack_move", "command"), ("force_fire", "command"),
    ("guard", "command"), ("smoke", "command"), ("repair", "command"), ("sell", "command"),
    ("rally", "command"), ("perk", "command"), ("power", "command"),
]


def _build_badge_template(
    size: int,
) -> Dict[str, np.ndarray]:
    """Precompute shared full-bleed beveled military plate geometry (NO wasted outer border or ticks)."""
    coords = (np.arange(size, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
    gx, gy = np.meshgrid(coords, -coords)  # Y-up in [-1, 1]

    # Full-bleed rounded-square plate with subtle 3px corner radius (fills edge-to-edge!)
    c = SDFCanvas(size, gx, gy)
    c.rect(0.0, 0.0, 1.99, 1.99, radius=0.055)
    outer_sdf = c.sdf
    outer_alpha = np.clip(0.5 - outer_sdf / (2.0 / size), 0.0, 1.0)

    # Pixel distances from each edge (in normalized [-1, 1] units; 1px = 2/size)
    px = 2.0 / size
    d_left = gx + 1.0
    d_right = 1.0 - gx
    d_top = 1.0 - gy
    d_bot = gy + 1.0
    d_edge = np.minimum(np.minimum(d_left, d_right), np.minimum(d_top, d_bot))

    # Subtle crisp 2px dark outer outline + 2px inner metallic bevel
    outer_rim = (d_edge < 2.0 * px).astype(np.float32)
    top_bevel = ((d_top >= 2.0 * px) & (d_top < 4.5 * px) & (d_left >= 2.0 * px) & (d_right >= 2.0 * px)).astype(np.float32)
    left_bevel = ((d_left >= 2.0 * px) & (d_left < 4.0 * px) & (d_top >= 2.0 * px) & (d_bot >= 2.0 * px)).astype(np.float32)
    bot_bevel = ((d_bot >= 2.0 * px) & (d_bot < 5.0 * px) & (d_left >= 2.0 * px) & (d_right >= 2.0 * px)).astype(np.float32)
    right_bevel = ((d_right >= 2.0 * px) & (d_right < 4.5 * px) & (d_top >= 2.0 * px) & (d_bot >= 2.0 * px)).astype(np.float32)

    # Vivid 6px category rim bar along the top edge (safe from bottom $500 cost pill!)
    top_accent_bar = (
        (d_top >= 2.0 * px) & (d_top < 8.0 * px) & (d_left >= 2.0 * px) & (d_right >= 2.0 * px)
    ).astype(np.float32)

    # Subtle thin 3px bottom rim accent so the plate feels balanced
    bot_accent_bar = (
        (d_bot >= 2.0 * px) & (d_bot < 5.0 * px) & (d_left >= 2.0 * px) & (d_right >= 2.0 * px)
    ).astype(np.float32)

    # Subtle brushed military metal texture (horizontal fine grain + gentle diagonal sheen)
    rng = np.random.default_rng(2026)
    row_grain = rng.normal(0.0, 0.012, (size, 1)).astype(np.float32)
    fine_grain = np.sin(gy * 110.0) * 0.008 + np.sin((gx + gy) * 55.0) * 0.006
    metal_grain = row_grain + fine_grain

    # Vertical gradient [0=bottom .. 1=top] and radial glow centered behind silhouette (0, +0.07)
    v_grad = np.clip(0.5 + 0.5 * gy, 0.0, 1.0)
    r_core = np.sqrt((gx * 0.92) ** 2 + ((gy - 0.07) * 0.95) ** 2)
    core_glow = np.clip(1.0 - r_core / 1.05, 0.0, 1.0) ** 1.75
    vignette = np.clip(1.0 - 0.22 * (gx * gx + gy * gy), 0.72, 1.0)

    return {
        "gx": gx,
        "gy": gy,
        "outer_alpha": outer_alpha,
        "outer_rim": outer_rim,
        "top_bevel": top_bevel,
        "left_bevel": left_bevel,
        "bot_bevel": bot_bevel,
        "right_bevel": right_bevel,
        "top_accent_bar": top_accent_bar,
        "bot_accent_bar": bot_accent_bar,
        "metal_grain": metal_grain,
        "v_grad": v_grad,
        "core_glow": core_glow,
        "vignette": vignette,
    }


def _measure_icon_transform(key: str) -> Tuple[float, float, float]:
    """Probe icon tight bounds at 64x64 to scale ~1.38x-1.45x cleanly with zero edge clipping.

    Returns (scale, shift_x, shift_y) in normalized tile coordinates where the silhouette
    is nudged upward (+0.07) so bottom HUD cost pills ($500) never cover treads/foundations.
    """
    probe_n = 64
    pc = SDFCanvas(probe_n)
    draw_icon(key, pc)
    inside = pc.sdf <= 0.0
    if not np.any(inside):
        return 1.40, 0.0, 0.07

    xs = pc.x[inside]
    ys = pc.y[inside]
    xmin, xmax = float(xs.min()), float(xs.max())
    ymin, ymax = float(ys.min()), float(ys.max())
    cx = 0.5 * (xmin + xmax)
    cy = 0.5 * (ymin + ymax)
    half_w = max(0.5 * (xmax - xmin), 0.15)
    half_h = max(0.5 * (ymax - ymin), 0.15)

    # Safe interior bounds (leaving room for the 0.055 dark outline + drop shadow + top bar + bottom $500 pill)
    max_half_w = 0.78
    max_half_h_upper = 0.73   # ceiling at gy = +0.84 (below 6px top accent bar)
    max_half_h_lower = 0.70   # floor at gy = -0.60 (cleanly above bottom $500 pill!)
    target_cy = 0.12          # nudged upward so bottom $500 pill never overlaps treads/bases

    # Compute ideal scale targeting ~1.40x, clamped so it fills ~74% of the tile without clipping
    fit_x = max_half_w / half_w
    fit_y = min(max_half_h_upper, max_half_h_lower) / half_h
    scale = min(fit_x, fit_y)
    scale = float(np.clip(scale, 1.24, 1.48))

    # Re-center gently horizontally and nudge upward while respecting ceiling & floor
    shift_x = -cx * scale
    shift_y = target_cy - cy * scale

    # Guarantee floor >= -0.60 and ceiling <= +0.85
    bot_y = ymin * scale + shift_y
    top_y = ymax * scale + shift_y
    if bot_y < -0.60:
        shift_y += (-0.60 - bot_y)
        top_y = ymax * scale + shift_y
    if top_y > 0.85:
        shift_y -= (top_y - 0.85)

    return scale, shift_x, shift_y


def render_icon(
    key: str,
    category: str,
    size: int,
    tpl: Dict[str, np.ndarray],
) -> np.ndarray:
    pal_key = "strike_cmd" if (category == "command" and key in STRIKE_KEYS) else category
    pal = CATEGORY_PALETTES[pal_key]

    top_col = np.array(pal["top"], dtype=np.float32)
    bot_col = np.array(pal["bottom"], dtype=np.float32)
    glow_col = np.array(pal["glow"], dtype=np.float32)
    rim_col = np.array(pal["rim"], dtype=np.float32)
    fg_tint = np.array(pal["fg_tint"], dtype=np.float32)

    gx = tpl["gx"]
    gy = tpl["gy"]

    # 1. Rich color-coded military backing plate + brushed sheen + vivid radiant core glow
    v_grad = tpl["v_grad"][..., None]
    plate = bot_col * (1.0 - v_grad) + top_col * v_grad
    plate = plate * tpl["vignette"][..., None] + tpl["metal_grain"][..., None]

    # Radiant core glow behind silhouette so dark outline pops with 10:1 contrast
    glow_strength = 0.44 if pal_key != "strike_cmd" else 0.54
    plate = plate + glow_col * (tpl["core_glow"] * glow_strength)[..., None]

    # Extra hot golden center bloom for strike/ordnance commands
    if pal_key == "strike_cmd":
        hot_core = np.clip(1.0 - np.sqrt(gx * gx + (gy - 0.06) ** 2) / 0.58, 0.0, 1.0) ** 2.2
        plate = plate + np.array([1.0, 0.80, 0.24], dtype=np.float32) * (0.30 * hot_core)[..., None]

    # Vivid 6px top category accent bar + subtle 3px bottom bar + metallic bevels
    img = plate
    img = img * (1.0 - 0.92 * tpl["top_accent_bar"][..., None]) + rim_col * (0.92 * tpl["top_accent_bar"][..., None])
    img = img * (1.0 - 0.55 * tpl["bot_accent_bar"][..., None]) + glow_col * (0.55 * tpl["bot_accent_bar"][..., None])

    # Subtle 2px inner metallic specular/shadow bevel
    img = img + np.array([0.16, 0.16, 0.16], dtype=np.float32) * (tpl["left_bevel"] * (1.0 - tpl["top_accent_bar"]))[..., None]
    img = img * (1.0 - 0.45 * tpl["right_bevel"][..., None])
    img = img * (1.0 - 0.55 * tpl["bot_bevel"][..., None])

    # Clean 2px dark outer border
    border_col = np.array([0.025, 0.030, 0.038], dtype=np.float32)
    img = img * (1.0 - tpl["outer_rim"][..., None]) + border_col * tpl["outer_rim"][..., None]

    # 2. Evaluate enlarged, safely fitted silhouette SDF
    scale, shift_x, shift_y = _measure_icon_transform(key)
    sx = (gx - shift_x) / scale
    sy = (gy - shift_y) / scale
    sc = SDFCanvas(size, sx, sy)
    draw_icon(key, sc)

    # Exact tile-space signed distance (negative inside, positive outside)
    d_tile = sc.sdf * scale
    aa = 2.0 / size

    # 3. Strong soft drop shadow (shifted right +3.5px, down -5px)
    sh_dx = max(2, int(round(4.0 * size / 256)))
    sh_dy = max(2, int(round(6.0 * size / 256)))
    d_shift = np.roll(np.roll(d_tile, sh_dy, axis=0), sh_dx, axis=1)
    d_shift[:sh_dy, :] = 1.0
    d_shift[:, :sh_dx] = 1.0
    shadow_alpha = (1.0 - _smoothstep(-0.01, 0.115, d_shift)) * 0.78
    img = img * (1.0 - shadow_alpha[..., None])

    # 4. Bold thick dark charcoal/black outer stroke (d in [0, +0.055])
    outline_w = 0.055
    outline_alpha = np.clip(0.5 - (d_tile - outline_w) / (aa * 1.15), 0.0, 1.0)
    outline_col = np.array([0.028, 0.034, 0.044], dtype=np.float32)
    img = img * (1.0 - 0.96 * outline_alpha[..., None]) + outline_col * (0.96 * outline_alpha[..., None])

    # 5. Razor-sharp sculpted bright metallic ivory-white silhouette fill
    sil_alpha = np.clip(0.5 - d_tile / aa, 0.0, 1.0)

    # Approximate SDF gradient for crisp top-left metallic bevel shading
    gy_grad, gx_grad = np.gradient(d_tile)
    gnorm = np.sqrt(gx_grad * gx_grad + gy_grad * gy_grad) + 1e-6
    nx = gx_grad / gnorm
    ny = -gy_grad / gnorm  # Y-up normal pointing outward

    # Subtle 3D interior bevel right inside silhouette boundary (-0.045 < d < 0)
    bevel_band = np.clip(1.0 - np.abs(d_tile + 0.018) / 0.028, 0.0, 1.0)
    # Key light from upper-left (-0.55, +0.83)
    ndotl = nx * (-0.55) + ny * 0.83
    bevel_hi = np.clip(ndotl, 0.0, 1.0) * bevel_band * 0.14
    bevel_sh = np.clip(-ndotl, 0.0, 1.0) * bevel_band * 0.20

    # Crisp vertical metallic sheen: brilliant near top, solid bright body, subtle steel depth at base
    v_sheen = np.clip(0.87 + 0.16 * (gy + 0.35), 0.82, 1.02)
    fg_lum = np.clip(v_sheen + bevel_hi - bevel_sh, 0.72, 1.06)
    fg_rgb = np.clip(fg_tint * fg_lum[..., None], 0.0, 1.0)

    # Extra crisp specular crest along upper interior ridge
    top_spec = np.clip(ndotl, 0.0, 1.0) * np.clip(1.0 - np.abs(d_tile + 0.010) / 0.016, 0.0, 1.0)
    fg_rgb = np.clip(fg_rgb + 0.14 * top_spec[..., None], 0.0, 1.0)

    img = img * (1.0 - sil_alpha[..., None]) + fg_rgb * sil_alpha[..., None]

    rgba = np.empty((size, size, 4), dtype=np.uint8)
    rgba[..., :3] = np.clip(img * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)
    rgba[..., 3] = np.clip(tpl["outer_alpha"] * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)
    return rgba


# ==============================================================================
# HUD Readability Contact Sheet (128x128 + Actual 48x48 + Simulated HUD Overlay)
# ==============================================================================
CONTACT_SHEET_KEYS = [
    "hq", "barracks", "factory", "airfield", "power", "radar",
    "sam", "uplink", "inf", "at", "sniper", "medic",
    "eng", "jeep", "tank", "ifv", "arty", "aa",
    "heli", "jet", "drone", "strike", "barrage", "upgrade",
]

# Minimal 3x5 bitmap font for clean contact sheet captions (zero external deps)
_FONT_3X5: Dict[str, Tuple[str, ...]] = {
    "A": ("010", "101", "111", "101", "101"),
    "B": ("110", "101", "110", "101", "110"),
    "C": ("011", "100", "100", "100", "011"),
    "D": ("110", "101", "101", "101", "110"),
    "E": ("111", "100", "110", "100", "111"),
    "F": ("111", "100", "110", "100", "100"),
    "G": ("011", "100", "101", "101", "011"),
    "H": ("101", "101", "111", "101", "101"),
    "I": ("111", "010", "010", "010", "111"),
    "J": ("001", "001", "001", "101", "010"),
    "K": ("101", "101", "110", "101", "101"),
    "L": ("100", "100", "100", "100", "111"),
    "M": ("101", "111", "111", "101", "101"),
    "N": ("111", "101", "101", "101", "101"),
    "O": ("010", "101", "101", "101", "010"),
    "P": ("110", "101", "110", "100", "100"),
    "Q": ("010", "101", "101", "111", "001"),
    "R": ("110", "101", "110", "101", "101"),
    "S": ("011", "100", "010", "001", "110"),
    "T": ("111", "010", "010", "010", "010"),
    "U": ("101", "101", "101", "101", "111"),
    "V": ("101", "101", "101", "101", "010"),
    "W": ("101", "101", "111", "111", "101"),
    "X": ("101", "101", "010", "101", "101"),
    "Y": ("101", "101", "010", "010", "010"),
    "Z": ("111", "001", "010", "100", "111"),
    "0": ("111", "101", "101", "101", "111"),
    "1": ("010", "110", "010", "010", "111"),
    "2": ("110", "001", "010", "100", "111"),
    "3": ("110", "001", "010", "001", "110"),
    "4": ("101", "101", "111", "001", "001"),
    "5": ("111", "100", "110", "001", "110"),
    "6": ("011", "100", "111", "101", "111"),
    "7": ("111", "001", "010", "010", "010"),
    "8": ("111", "101", "111", "101", "111"),
    "9": ("111", "101", "111", "001", "110"),
    "$": ("010", "111", "110", "011", "010"),
    "_": ("000", "000", "000", "000", "111"),
    " ": ("000", "000", "000", "000", "000"),
}


def _draw_text(canvas: np.ndarray, x0: int, y0: int, text: str, col: Tuple[int, int, int], scale: int = 2) -> None:
    h, w, _ = canvas.shape
    cx = x0
    for ch in text.upper():
        rows = _FONT_3X5.get(ch, _FONT_3X5[" "])
        for ry, row in enumerate(rows):
            for rx, bit in enumerate(row):
                if bit == "1":
                    py0, py1 = y0 + ry * scale, y0 + (ry + 1) * scale
                    px0, px1 = cx + rx * scale, cx + (rx + 1) * scale
                    if 0 <= py0 and py1 <= h and 0 <= px0 and px1 <= w:
                        canvas[py0:py1, px0:px1, :3] = col
                        canvas[py0:py1, px0:px1, 3] = 255
        cx += 4 * scale


def _resize_area_rgba(img: np.ndarray, target_size: int) -> np.ndarray:
    """High-quality area-averaged resize for crisp 256 -> 128 or 256 -> 48 previews."""
    src_h, src_w, _ = img.shape
    arr = img.astype(np.float32)
    # Supersample grid for exact box/area filtering at non-integer ratios (e.g. 256 -> 48)
    edges_y = np.linspace(0, src_h, target_size + 1)
    edges_x = np.linspace(0, src_w, target_size + 1)
    out = np.zeros((target_size, target_size, 4), dtype=np.float32)
    for oy in range(target_size):
        y0, y1 = int(math.floor(edges_y[oy])), int(math.ceil(edges_y[oy + 1]))
        y1 = max(y1, y0 + 1)
        row_slice = arr[y0:y1]
        for ox in range(target_size):
            x0, x1 = int(math.floor(edges_x[ox])), int(math.ceil(edges_x[ox + 1]))
            x1 = max(x1, x0 + 1)
            out[oy, ox] = row_slice[:, x0:x1].mean(axis=(0, 1))
    return np.clip(out + 0.5, 0, 255).astype(np.uint8)


def _alpha_blit(dst: np.ndarray, src: np.ndarray, x0: int, y0: int) -> None:
    h, w, _ = src.shape
    a = src[..., 3:4].astype(np.float32) / 255.0
    bg = dst[y0 : y0 + h, x0 : x0 + w, :3].astype(np.float32)
    fg = src[..., :3].astype(np.float32)
    dst[y0 : y0 + h, x0 : x0 + w, :3] = np.clip(fg * a + bg * (1.0 - a) + 0.5, 0, 255).astype(np.uint8)
    dst[y0 : y0 + h, x0 : x0 + w, 3] = 255


def build_contact_sheet(rendered: Dict[str, np.ndarray], out_path: Path) -> int:
    """Build 6x4 HUD readability sheet: 128x128 preview + raw 48x48 + 48x48 with HUD pills."""
    cols = 6
    rows = 4
    pad = 14
    cell_w = 128 + 10 + 48 + 14  # 200
    cell_h = 128 + 24            # 152
    header_h = 34
    sheet_w = pad + cols * (cell_w + pad)
    sheet_h = header_h + pad + rows * (cell_h + pad)

    sheet = np.zeros((sheet_h, sheet_w, 4), dtype=np.uint8)
    sheet[..., 0] = 20
    sheet[..., 1] = 23
    sheet[..., 2] = 28
    sheet[..., 3] = 255

    _draw_text(sheet, pad, 12, "HD TACTICAL CMD ICONS  128PX PREVIEW + 48PX IN-GAME HUD SCALE", (235, 220, 180), scale=2)

    for idx, key in enumerate(CONTACT_SHEET_KEYS):
        if key not in rendered:
            continue
        r = idx // cols
        c = idx % cols
        cx0 = pad + c * (cell_w + pad)
        cy0 = header_h + pad + r * (cell_h + pad)

        # Subtle CoH gunmetal cell card
        sheet[cy0 - 4 : cy0 + cell_h - 4, cx0 - 4 : cx0 + cell_w - 4, :3] = (30, 34, 40)

        icon_256 = rendered[key]
        icon_128 = _resize_area_rgba(icon_256, 128)
        icon_48 = _resize_area_rgba(icon_256, 48)

        # 128x128 preview on left
        _alpha_blit(sheet, icon_128, cx0, cy0)

        # Top-right: raw 48x48 actual HUD size
        rx = cx0 + 128 + 10
        sheet[cy0 - 2 : cy0 + 50, rx - 2 : rx + 50, :3] = (10, 12, 15)
        _alpha_blit(sheet, icon_48, rx, cy0)

        # Bottom-right: 48x48 simulated HUD button with hotkey '1' + bottom '$500' pill
        ry2 = cy0 + 62
        sheet[ry2 - 2 : ry2 + 50, rx - 2 : rx + 50, :3] = (10, 12, 15)
        hud_sim = icon_48.copy()
        # Simulate top-left hotkey badge (11x11)
        hud_sim[1:11, 1:11, :3] = (12, 14, 18)
        _draw_text(hud_sim, 4, 3, str((idx % 9) + 1), (250, 232, 175), scale=1)
        # Simulate bottom $500 cost pill (11px tall)
        hud_sim[36:47, 2:46, :3] = (12, 14, 18)
        _draw_text(hud_sim, 10, 39, "$500", (245, 224, 140), scale=1)
        _alpha_blit(sheet, hud_sim, rx, ry2)

        # Label underneath
        _draw_text(sheet, cx0 + 2, cy0 + 132, key, (220, 228, 238), scale=2)

    return write_rgba_png(out_path, sheet)


def build_all(out_dir: Path, size: int = SIZE, make_sheet: bool = True) -> Dict[str, object]:
    t0 = time.perf_counter()
    out_dir.mkdir(parents=True, exist_ok=True)
    tpl = _build_badge_template(size)

    records: List[Dict[str, object]] = []
    rendered_cache: Dict[str, np.ndarray] = {}
    sheet_set = set(CONTACT_SHEET_KEYS)

    for key, category in ICON_KEYS:
        rgba = render_icon(key, category, size, tpl)
        out_path = out_dir / f"T_Cmd_{key}.png"
        nbytes = write_rgba_png(out_path, rgba)
        records.append({"key": key, "category": category, "path": str(out_path), "bytes": nbytes})
        if make_sheet and key in sheet_set:
            rendered_cache[key] = rgba

    sheet_path_str = ""
    if make_sheet:
        sheet_path = out_dir / "_contact_sheet_hud_size.png"
        build_contact_sheet(rendered_cache, sheet_path)
        sheet_path_str = str(sheet_path)

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) >= 64 else "ERROR",
        "out_dir": str(out_dir),
        "total_icons": len(records),
        "resolution": f"{size}x{size}",
        "contact_sheet": sheet_path_str,
        "elapsed_sec": elapsed,
        "icons": records,
    }
    report_path = out_dir / "ui_icons_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[UIIcons] Built {len(records)} HD RGBA {size}x{size} icons in {elapsed}s -> {out_dir}")
    if sheet_path_str:
        print(f"[UIIcons] Contact sheet -> {sheet_path_str}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size, make_sheet=not args.no_contact_sheet)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
