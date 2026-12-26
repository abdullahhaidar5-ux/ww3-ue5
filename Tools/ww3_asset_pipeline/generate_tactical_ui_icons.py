#!/usr/bin/env python3
"""
WW3 (UE 5.8) — 256x256 Tactical UI Command Icon Generator (64+ Icons)
=======================================================================
Generates 64 crisp 256x256 RGBA PNG icons into:
  C:\\WW3_Build\\_Staging\\Converted\\UI_Icons\\T_Cmd_<key>.png

Aesthetic: CoD Modern Warfare + CoH3 + Zero Hour
  - Dark beveled chamfered slate tactical badge with inner rim & corner ticks
  - Crisp anti-aliased SDF white/light-steel vector military silhouette + drop shadow
  - Category-coded bottom glow & accent bar:
      amber      = buildings
      emerald    = infantry
      sky-blue   = armor / vehicles
      cyan       = air / drones
      steel-blue = naval
      gold       = commander / abilities

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\generate_tactical_ui_icons.py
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
from typing import Callable, Dict, List, Optional, Sequence, Tuple

import numpy as np


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\UI_Icons")
SIZE = 256

CATEGORY_COLORS: Dict[str, Tuple[float, float, float]] = {
    "building":  (0.96, 0.62, 0.08),  # amber
    "infantry":  (0.10, 0.78, 0.52),  # emerald
    "vehicle":   (0.22, 0.74, 0.97),  # sky-blue
    "air":       (0.13, 0.85, 0.94),  # cyan
    "naval":     (0.38, 0.65, 0.98),  # steel-blue
    "command":   (0.98, 0.80, 0.12),  # gold
}


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Generate 64+ 256x256 RGBA tactical command icons.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for UI_Icons PNGs.")
    parser.add_argument("--size", type=int, default=SIZE, help="Icon size in pixels (default 256).")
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
    idat = zlib.compress(raw.tobytes(), level=5)
    png_bytes = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)
    return len(png_bytes)


# ==============================================================================
# Anti-Aliased Vector SDF Rasterizer (Normalized [-1, 1] x [-1, 1], Y-up)
# ==============================================================================
class SDFCanvas:
    """Vectorized NumPy 2D SDF canvas for razor-sharp anti-aliased military silhouettes."""

    def __init__(self, size: int):
        self.size = size
        coords = (np.arange(size, dtype=np.float32) + 0.5) / size * 2.0 - 1.0
        # Y-up in [-1, 1] (top=+1, bottom=-1)
        x, y = np.meshgrid(coords, -coords)
        self.x = x
        self.y = y
        self.aa = 2.4 / size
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
        # Endcap circles for crisp rounded arc ends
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

            # Winding parity check
            c1 = self.y >= ay
            c2 = self.y < by
            c3 = ex * wy > ey * wx
            flip = (c1 & c2 & c3) | ((~c1) & (~c2) & (~c3))
            s = np.where(flip, -s, s)
        d = s * np.sqrt(d2)
        self._op(d, mode)

    def star(self, cx: float, cy: float, r_outer: float, r_inner: float, n_pts: int = 5, angle_deg: float = 90.0, mode: str = "add") -> None:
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
# Shared Silhouette Building Blocks
# ==============================================================================
def _draw_person_bust(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    c.circle(cx, cy + 0.24 * s, 0.13 * s)
    c.poly([
        (cx - 0.28 * s, cy - 0.24 * s),
        (cx - 0.22 * s, cy + 0.05 * s),
        (cx - 0.08 * s, cy + 0.09 * s),
        (cx + 0.08 * s, cy + 0.09 * s),
        (cx + 0.22 * s, cy + 0.05 * s),
        (cx + 0.28 * s, cy - 0.24 * s),
    ])


def _draw_soldier_stand(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    # Helmeted head
    c.circle(cx, cy + 0.42 * s, 0.105 * s)
    c.rect(cx + 0.02 * s, cy + 0.44 * s, 0.23 * s, 0.07 * s, radius=0.02 * s)
    # Torso + legs
    c.poly([
        (cx - 0.13 * s, cy + 0.29 * s),
        (cx + 0.12 * s, cy + 0.29 * s),
        (cx + 0.11 * s, cy - 0.02 * s),
        (cx + 0.17 * s, cy - 0.44 * s),
        (cx + 0.06 * s, cy - 0.44 * s),
        (cx + 0.00 * s, cy - 0.10 * s),
        (cx - 0.06 * s, cy - 0.44 * s),
        (cx - 0.17 * s, cy - 0.44 * s),
        (cx - 0.11 * s, cy - 0.02 * s),
    ])
    # Rifle held forward
    c.capsule(cx - 0.08 * s, cy + 0.14 * s, cx + 0.42 * s, cy + 0.20 * s, 0.032 * s)
    c.rect(cx + 0.15 * s, cy + 0.10 * s, 0.05 * s, 0.12 * s, angle_deg=-15.0)  # Mag


def _draw_crosshair(c: SDFCanvas, cx: float, cy: float, r: float, thick: float = 0.035) -> None:
    c.ring(cx, cy, r, thick)
    c.rect(cx, cy + r, thick, r * 0.55)
    c.rect(cx, cy - r, thick, r * 0.55)
    c.rect(cx + r, cy, r * 0.55, thick)
    c.rect(cx - r, cy, r * 0.55, thick)


def _draw_tank_hull(c: SDFCanvas, cx: float, cy: float, s: float = 1.0) -> None:
    # Tracks + roadwheel cutout notches
    c.rect(cx, cy - 0.22 * s, 0.96 * s, 0.19 * s, radius=0.07 * s)
    for wx in (-0.33, -0.17, 0.0, 0.17, 0.33):
        c.circle(cx + wx * s, cy - 0.22 * s, 0.045 * s, mode="sub")
    # Sloped hull chassis
    c.poly([
        (cx - 0.50 * s, cy - 0.14 * s),
        (cx - 0.44 * s, cy + 0.02 * s),
        (cx + 0.42 * s, cy + 0.02 * s),
        (cx + 0.52 * s, cy - 0.12 * s),
    ])


# ==============================================================================
# 64 Tactical Command Icon Definitions
# ==============================================================================
def draw_icon(key: str, c: SDFCanvas) -> None:
    # ---- BUILDINGS (amber) ----
    if key == "hq":
        c.rect(0.0, -0.34, 1.10, 0.14, radius=0.02)
        c.poly([(-0.48, -0.27), (-0.42, 0.14), (0.42, 0.14), (0.48, -0.27)])
        c.rect(-0.22, 0.26, 0.36, 0.14, radius=0.02)
        c.capsule(0.24, 0.12, 0.24, 0.52, 0.025)
        c.star(0.0, -0.06, 0.14, 0.06, mode="sub")
    elif key == "gen":
        for sx in (-0.25, 0.25):
            c.poly([(sx - 0.19, -0.38), (sx - 0.13, 0.24), (sx + 0.13, 0.24), (sx + 0.19, -0.38)])
            c.rect(sx, 0.26, 0.28, 0.06, radius=0.02)
        # Lightning bolt cutout + overlay
        c.poly([(0.05, 0.44), (-0.12, 0.02), (0.02, 0.02), (-0.06, -0.36), (0.14, 0.08), (0.0, 0.08)])
    elif key == "barracks":
        c.poly([(-0.52, 0.04), (0.0, 0.42), (0.52, 0.04), (0.44, -0.36), (-0.44, -0.36)])
        c.rect(0.0, -0.22, 0.22, 0.28, mode="sub")
        c.chevron(0.0, 0.12, 0.28, 0.12, 0.055, mode="sub")
    elif key == "factory":
        c.poly([
            (-0.52, -0.36), (-0.52, 0.24), (-0.18, 0.06),
            (-0.18, 0.24), (0.16, 0.06), (0.16, 0.24),
            (0.48, 0.04), (0.48, -0.36),
        ])
        c.rect(-0.34, 0.36, 0.10, 0.24)
        c.circle(0.0, -0.14, 0.14, mode="sub")
        c.circle(0.0, -0.14, 0.06)
    elif key == "airfield":
        c.poly([(-0.56, -0.38), (-0.30, 0.02), (0.56, 0.02), (0.56, -0.38)])
        c.rect(0.0, -0.18, 0.22, 0.05, mode="sub")
        c.rect(-0.36, -0.18, 0.16, 0.05, mode="sub")
        c.rect(0.36, -0.18, 0.16, 0.05, mode="sub")
        c.rect(-0.34, 0.22, 0.12, 0.34)
        c.rect(-0.34, 0.40, 0.26, 0.10, radius=0.02)
        c.poly([(0.16, 0.14), (0.34, 0.42), (0.40, 0.42), (0.32, 0.14)])
    elif key == "turret":
        c.poly([(-0.46, -0.36), (-0.34, -0.08), (0.34, -0.08), (0.46, -0.36)])
        c.ellipse(0.0, -0.02, 0.32, 0.22)
        c.capsule(0.18, 0.04, 0.56, 0.12, 0.045)
        c.capsule(0.18, -0.04, 0.54, 0.03, 0.040)
    elif key == "sam":
        c.rect(0.0, -0.32, 0.84, 0.16, radius=0.03)
        c.rect(0.0, -0.16, 0.34, 0.20)
        for dy in (-0.08, 0.08):
            c.rect(0.06, 0.10 + dy, 0.64, 0.11, angle_deg=32.0, radius=0.02)
        c.capsule(-0.18, -0.02, 0.48, 0.40, 0.03)
    elif key == "depot":
        c.rect(-0.24, -0.22, 0.36, 0.30, radius=0.02)
        c.rect(0.20, -0.22, 0.36, 0.30, radius=0.02)
        c.rect(-0.02, 0.12, 0.36, 0.28, radius=0.02)
        c.capsule(-0.44, -0.36, -0.44, 0.44, 0.035)
        c.capsule(-0.44, 0.42, 0.34, 0.42, 0.035)
        c.capsule(0.26, 0.42, 0.26, 0.20, 0.02)
    elif key == "econ":
        c.poly([(-0.34, -0.38), (-0.08, 0.42), (0.08, 0.42), (0.34, -0.38)])
        c.rect(0.0, -0.10, 0.26, 0.06, mode="sub")
        c.rect(0.0, 0.12, 0.14, 0.05, mode="sub")
        c.capsule(-0.42, 0.22, 0.42, 0.36, 0.04)
        c.rect(0.42, 0.26, 0.14, 0.20, radius=0.02)
    elif key == "shipyard":
        c.poly([(-0.54, -0.14), (-0.36, -0.34), (0.36, -0.34), (0.54, -0.14)])
        c.rect(0.0, -0.02, 0.42, 0.16)
        c.capsule(-0.42, -0.36, -0.42, 0.42, 0.04)
        c.capsule(-0.42, 0.40, 0.38, 0.40, 0.04)
        c.capsule(0.18, 0.40, 0.18, 0.14, 0.022)
    elif key == "uplink":
        c.poly([(-0.24, -0.38), (-0.08, -0.08), (0.08, -0.08), (0.24, -0.38)])
        c.arc(-0.08, 0.14, 0.36, 0.09, 130, 310)
        c.capsule(-0.08, 0.14, 0.18, 0.36, 0.025)
        c.arc(0.08, 0.26, 0.22, 0.045, -15, 105)
        c.arc(0.08, 0.26, 0.36, 0.045, -15, 105)
    elif key == "fort":
        c.poly([(-0.52, -0.34), (-0.42, 0.18), (0.42, 0.18), (0.52, -0.34)])
        c.rect(-0.34, 0.26, 0.18, 0.16)
        c.rect(0.0, 0.26, 0.18, 0.16)
        c.rect(0.34, 0.26, 0.18, 0.16)
        c.rect(0.0, -0.02, 0.50, 0.10, mode="sub")
    elif key == "tunnel":
        c.poly([(-0.54, -0.34), (-0.38, 0.28), (0.38, 0.28), (0.54, -0.34)])
        c.circle(0.0, -0.04, 0.26, mode="sub")
        c.rect(0.0, -0.19, 0.52, 0.30, mode="sub")
        c.chevron(0.0, -0.12, 0.24, 0.14, 0.055, up=True)
    elif key == "coast":
        c.poly([(-0.50, -0.22), (-0.34, 0.16), (0.28, 0.16), (0.40, -0.22)])
        c.capsule(0.18, 0.06, 0.58, 0.18, 0.05)
        c.arc(-0.28, -0.36, 0.18, 0.045, 20, 160)
        c.arc(0.08, -0.36, 0.18, 0.045, 20, 160)
        c.arc(0.42, -0.36, 0.18, 0.045, 20, 160)
    elif key == "radio":
        c.poly([(-0.28, -0.40), (-0.04, 0.44), (0.04, 0.44), (0.28, -0.40)])
        c.rect(0.0, -0.14, 0.24, 0.06, mode="sub")
        c.rect(0.0, 0.10, 0.12, 0.05, mode="sub")
        c.circle(0.0, 0.44, 0.05)
        c.arc(0.0, 0.44, 0.20, 0.04, -35, 35)
        c.arc(0.0, 0.44, 0.34, 0.04, -35, 35)
        c.arc(0.0, 0.44, 0.20, 0.04, 145, 215)
        c.arc(0.0, 0.44, 0.34, 0.04, 145, 215)
    elif key == "upgrade":
        c.chevron(0.0, 0.22, 0.52, 0.24, 0.11, up=True)
        c.chevron(0.0, -0.02, 0.52, 0.24, 0.11, up=True)
        c.chevron(0.0, -0.26, 0.52, 0.24, 0.11, up=True)

    # ---- VEHICLES (sky-blue) ----
    elif key == "dozer":
        c.rect(-0.14, -0.24, 0.66, 0.18, radius=0.06)
        c.rect(-0.16, 0.02, 0.52, 0.26, radius=0.03)
        c.rect(-0.24, 0.22, 0.28, 0.18, radius=0.02)
        c.capsule(0.08, -0.16, 0.38, -0.20, 0.04)
        c.poly([(0.34, -0.34), (0.48, -0.34), (0.54, 0.08), (0.40, 0.08)])
    elif key == "harv":
        c.rect(-0.10, -0.02, 0.54, 0.30, radius=0.03)
        c.poly([(0.22, -0.16), (0.22, 0.12), (0.48, 0.12), (0.54, -0.16)])
        c.poly([(-0.46, 0.16), (0.16, 0.16), (0.08, 0.32), (-0.38, 0.32)])
        for wx in (-0.30, 0.04, 0.38):
            c.circle(wx, -0.22, 0.11)
            c.circle(wx, -0.22, 0.045, mode="sub")
    elif key == "ammot":
        c.rect(-0.16, 0.04, 0.62, 0.34, radius=0.03)
        c.poly([(0.20, -0.14), (0.20, 0.16), (0.46, 0.16), (0.54, -0.14)])
        for wx in (-0.34, -0.06, 0.36):
            c.circle(wx, -0.22, 0.105)
            c.circle(wx, -0.22, 0.04, mode="sub")
        for bx in (-0.28, -0.16, -0.04):
            c.capsule(bx, -0.02, bx, 0.14, 0.03, mode="sub")
    elif key == "tank":
        _draw_tank_hull(c, -0.04, -0.04, 1.0)
        c.poly([(-0.30, 0.02), (-0.20, 0.22), (0.20, 0.22), (0.30, 0.02)])
        c.capsule(0.24, 0.14, 0.64, 0.16, 0.04)
    elif key == "jeep":
        c.poly([(-0.48, -0.14), (-0.44, 0.08), (-0.20, 0.24), (0.18, 0.24), (0.30, 0.06), (0.50, 0.04), (0.50, -0.14)])
        for wx in (-0.30, 0.30):
            c.circle(wx, -0.20, 0.12)
            c.circle(wx, -0.20, 0.05, mode="sub")
        c.capsule(0.0, 0.22, 0.0, 0.36, 0.03)
        c.capsule(0.0, 0.36, 0.38, 0.40, 0.03)
    elif key == "raidlead":
        c.poly([(-0.50, -0.14), (-0.44, 0.10), (-0.10, 0.24), (0.26, 0.24), (0.52, 0.02), (0.52, -0.14)])
        for wx in (-0.32, 0.30):
            c.circle(wx, -0.20, 0.12)
            c.circle(wx, -0.20, 0.05, mode="sub")
        c.capsule(-0.34, 0.14, -0.34, 0.48, 0.02)
        c.poly([(-0.34, 0.48), (-0.06, 0.39), (-0.34, 0.30)])
        c.star(0.06, 0.04, 0.10, 0.045, mode="sub")
    elif key == "arty":
        _draw_tank_hull(c, -0.06, -0.10, 0.96)
        c.rect(-0.18, 0.06, 0.42, 0.24, radius=0.03)
        c.capsule(-0.04, 0.14, 0.56, 0.46, 0.042)
    elif key == "aa":
        _draw_tank_hull(c, 0.0, -0.10, 0.96)
        c.rect(0.0, 0.06, 0.44, 0.20, radius=0.03)
        c.capsule(0.10, 0.14, 0.48, 0.46, 0.035)
        c.capsule(0.02, 0.18, 0.38, 0.50, 0.035)
        c.arc(-0.22, 0.24, 0.14, 0.05, 45, 225)
    elif key == "ew":
        _draw_tank_hull(c, 0.0, -0.12, 0.94)
        c.rect(0.0, 0.04, 0.44, 0.18, radius=0.03)
        c.arc(-0.04, 0.28, 0.18, 0.06, 120, 300)
        c.arc(0.14, 0.34, 0.20, 0.04, -35, 55)
        c.arc(0.14, 0.34, 0.34, 0.04, -35, 55)
    elif key == "idome":
        c.arc(0.0, -0.34, 0.56, 0.06, 0, 180)
        c.rect(0.0, -0.34, 0.96, 0.10, radius=0.02)
        c.capsule(-0.18, -0.26, 0.16, 0.16, 0.04)
        c.capsule(0.16, -0.26, -0.12, 0.20, 0.04)

    # ---- INFANTRY (emerald) ----
    elif key == "inf":
        _draw_soldier_stand(c, -0.04, 0.0, 1.0)
    elif key == "at":
        _draw_soldier_stand(c, -0.08, -0.04, 0.92)
        c.capsule(-0.34, 0.22, 0.48, 0.36, 0.065)
        c.poly([(-0.38, 0.14), (-0.30, 0.22), (-0.38, 0.30)])
    elif key == "atgm":
        c.capsule(-0.22, -0.36, 0.04, 0.08, 0.03)
        c.capsule(0.28, -0.36, 0.04, 0.08, 0.03)
        c.capsule(0.04, -0.36, 0.04, 0.08, 0.03)
        c.rect(0.04, 0.16, 0.78, 0.16, angle_deg=12.0, radius=0.03)
        c.rect(0.04, 0.30, 0.20, 0.12, angle_deg=12.0, radius=0.02)
    elif key == "sniper":
        _draw_crosshair(c, 0.12, 0.04, 0.40, 0.04)
        c.capsule(-0.48, -0.08, 0.56, 0.12, 0.04)
        c.rect(-0.02, 0.12, 0.24, 0.09, angle_deg=10.0, radius=0.02)
    elif key == "mortar":
        c.rect(-0.18, -0.36, 0.44, 0.09, radius=0.02)
        c.capsule(-0.22, -0.32, 0.26, 0.26, 0.075)
        c.capsule(0.18, -0.32, 0.06, 0.06, 0.03)
        c.arc(0.10, 0.10, 0.42, 0.04, 25, 85)
    elif key == "recon":
        c.circle(-0.14, 0.0, 0.16)
        c.circle(0.14, 0.0, 0.16)
        c.rect(0.0, 0.0, 0.24, 0.10)
        c.circle(-0.14, 0.0, 0.09, mode="sub")
        c.circle(0.14, 0.0, 0.09, mode="sub")
        c.arc(0.0, 0.20, 0.34, 0.045, 45, 135)
    elif key == "medic":
        c.circle(0.0, 0.0, 0.48)
        c.rect(0.0, 0.0, 0.54, 0.18, radius=0.02, mode="sub")
        c.rect(0.0, 0.0, 0.18, 0.54, radius=0.02, mode="sub")
    elif key == "sapper":
        c.capsule(-0.34, -0.34, 0.26, 0.26, 0.065)
        c.circle(0.30, 0.30, 0.16)
        c.rect(0.38, 0.38, 0.20, 0.12, angle_deg=45.0, mode="sub")
        c.rect(-0.22, 0.24, 0.26, 0.22, radius=0.03)
    elif key == "guer":
        _draw_person_bust(c, 0.0, -0.10, 1.0)
        c.rect(0.0, 0.16, 0.32, 0.10, radius=0.03)
        c.capsule(-0.36, -0.20, 0.40, 0.28, 0.035)
    elif key == "spy":
        c.poly([(-0.34, -0.32), (-0.22, 0.18), (0.0, 0.44), (0.22, 0.18), (0.34, -0.32)])
        c.ellipse(0.0, 0.10, 0.20, 0.10, mode="sub")
        c.circle(0.0, 0.10, 0.06)
    elif key == "officer":
        _draw_person_bust(c, 0.0, -0.12, 1.0)
        c.poly([(-0.20, 0.20), (-0.24, 0.36), (0.24, 0.36), (0.20, 0.20)])
        c.rect(0.04, 0.20, 0.34, 0.05)
        c.star(0.0, -0.14, 0.11, 0.045, mode="sub")
    elif key == "hero":
        c.star(0.0, 0.10, 0.40, 0.16)
        c.chevron(0.0, -0.32, 0.56, 0.20, 0.09, up=True)
    elif key == "leader":
        _draw_person_bust(c, 0.0, -0.16, 0.96)
        for sx in (-0.24, 0.0, 0.24):
            c.star(sx, 0.36, 0.10, 0.042)
    elif key == "squad":
        _draw_person_bust(c, -0.28, -0.10, 0.65)
        _draw_person_bust(c,  0.28, -0.10, 0.65)
        _draw_person_bust(c,  0.00,  0.06, 0.72)

    # ---- AIR & DRONES (cyan) ----
    elif key == "drone":
        c.capsule(0.0, -0.44, 0.0, 0.48, 0.055)
        c.poly([(-0.56, 0.02), (0.0, 0.16), (0.56, 0.02), (0.56, -0.06), (0.0, 0.04), (-0.56, -0.06)])
        c.poly([(-0.22, -0.40), (0.0, -0.28), (0.22, -0.40), (0.22, -0.46), (-0.22, -0.46)])
    elif key == "tb2":
        c.capsule(0.0, -0.20, 0.0, 0.46, 0.055)
        c.rect(0.0, 0.06, 1.12, 0.11, radius=0.02)
        c.capsule(-0.18, 0.06, -0.18, -0.42, 0.028)
        c.capsule(0.18, 0.06, 0.18, -0.42, 0.028)
        c.poly([(-0.22, -0.42), (0.0, -0.28), (0.22, -0.42), (0.18, -0.46), (0.0, -0.35), (-0.18, -0.46)])
    elif key == "fpvt":
        c.rect(0.0, 0.0, 0.20, 0.34, radius=0.04)
        for sx in (-0.32, 0.32):
            for sy in (-0.32, 0.32):
                c.capsule(0.0, 0.0, sx, sy, 0.032)
                c.ring(sx, sy, 0.20, 0.045)
                c.circle(sx, sy, 0.05)
    elif key == "heli":
        c.rect(0.0, 0.34, 1.08, 0.05, radius=0.02)
        c.capsule(0.0, 0.14, 0.0, 0.34, 0.035)
        c.ellipse(-0.08, 0.06, 0.32, 0.16)
        c.capsule(0.16, 0.10, 0.54, 0.16, 0.038)
        c.capsule(0.54, 0.04, 0.54, 0.28, 0.025)
        c.capsule(-0.28, -0.16, 0.18, -0.16, 0.025)
    elif key == "jet":
        c.poly([
            (0.0, 0.58), (0.10, 0.24), (0.56, -0.18), (0.56, -0.28),
            (0.14, -0.22), (0.24, -0.48), (0.08, -0.48), (0.0, -0.36),
            (-0.08, -0.48), (-0.24, -0.48), (-0.14, -0.22), (-0.56, -0.28),
            (-0.56, -0.18), (-0.10, 0.24),
        ])
    elif key == "airlift":
        c.capsule(0.0, -0.42, 0.0, 0.46, 0.07)
        c.poly([(-0.58, 0.02), (0.0, 0.16), (0.58, 0.02), (0.54, -0.10), (-0.54, -0.10)])
        c.poly([(-0.24, -0.38), (0.0, -0.28), (0.24, -0.38), (0.20, -0.46), (-0.20, -0.46)])
        c.arc(0.0, -0.22, 0.20, 0.04, 0, 180)
        c.rect(0.0, -0.44, 0.16, 0.14, radius=0.02)

    # ---- NAVAL (steel-blue) ----
    elif key == "boat":
        c.poly([(-0.52, -0.24), (-0.42, 0.0), (0.48, 0.0), (0.58, -0.24)])
        c.poly([(-0.24, 0.0), (-0.16, 0.20), (0.14, 0.20), (0.22, 0.0)])
        c.capsule(0.28, 0.04, 0.50, 0.14, 0.03)
    elif key == "ship":
        c.poly([(-0.58, -0.24), (-0.50, -0.02), (0.52, -0.02), (0.62, -0.24)])
        c.poly([(-0.28, -0.02), (-0.22, 0.24), (0.20, 0.24), (0.28, -0.02)])
        c.rect(0.0, 0.36, 0.14, 0.24)
        c.capsule(0.32, 0.02, 0.52, 0.14, 0.03)
    elif key == "carrier":
        c.poly([(-0.58, -0.14), (-0.50, 0.16), (0.52, 0.22), (0.58, -0.08), (0.20, -0.18), (-0.58, -0.14)])
        c.rect(-0.10, 0.24, 0.20, 0.16)
        c.rect(0.0, 0.02, 0.72, 0.04, angle_deg=4.0, mode="sub")
    elif key == "sub":
        c.ellipse(0.0, -0.08, 0.56, 0.16)
        c.poly([(-0.16, 0.06), (-0.10, 0.28), (0.12, 0.28), (0.18, 0.06)])
        c.capsule(-0.02, 0.26, -0.02, 0.44, 0.022)
        c.capsule(-0.02, 0.44, 0.08, 0.44, 0.022)
        c.rect(-0.50, -0.08, 0.10, 0.26, radius=0.02)

    # ---- COMMANDER / ABILITIES (gold) ----
    elif key == "barrage":
        for ox, oy in ((-0.26, 0.14), (0.02, 0.24), (0.28, 0.08)):
            c.capsule(ox - 0.16, oy + 0.22, ox + 0.04, oy - 0.06, 0.055)
        c.poly([(-0.34, -0.36), (-0.16, -0.16), (0.0, -0.28), (0.18, -0.14), (0.36, -0.36)])
    elif key == "strike":
        _draw_crosshair(c, 0.0, -0.12, 0.34, 0.045)
        c.capsule(0.28, 0.42, 0.02, -0.08, 0.055)
    elif key == "digin":
        c.poly([(-0.48, -0.34), (-0.34, -0.06), (0.34, -0.06), (0.48, -0.34)])
        c.capsule(-0.06, 0.46, 0.14, 0.04, 0.038)
        c.poly([(0.06, 0.08), (0.24, 0.12), (0.22, -0.08), (0.04, -0.04)])
    elif key == "retreat":
        c.capsule(0.32, 0.0, -0.34, 0.0, 0.065)
        c.chevron(-0.22, 0.0, 0.36, 0.34, 0.11, up=False)  # pointing left/back via rotated poly:
        c.sdf = np.full((c.size, c.size), 10.0, dtype=np.float32)
        c.capsule(-0.28, 0.0, 0.42, 0.0, 0.065)
        c.poly([(-0.46, 0.0), (-0.10, 0.32), (-0.02, 0.24), (-0.28, 0.0), (-0.02, -0.24), (-0.10, -0.32)])
        c.poly([(0.06, 0.0), (0.36, 0.26), (0.44, 0.18), (0.22, 0.0), (0.44, -0.18), (0.36, -0.26)])
    elif key == "hold":
        c.poly([(-0.36, 0.36), (0.36, 0.36), (0.36, -0.04), (0.0, -0.44), (-0.36, -0.04)])
        c.rect(0.0, 0.02, 0.34, 0.34, radius=0.04, mode="sub")
    elif key == "attack_move":
        _draw_crosshair(c, 0.14, 0.14, 0.26, 0.045)
        c.capsule(-0.42, -0.38, 0.14, 0.14, 0.065)
        c.poly([(0.20, 0.20), (-0.08, 0.18), (0.14, -0.08)])
    elif key == "force_fire":
        _draw_crosshair(c, 0.0, 0.0, 0.42, 0.055)
        c.star(0.0, 0.0, 0.22, 0.09, n_pts=8)
    elif key == "guard":
        c.poly([(-0.38, 0.42), (0.38, 0.42), (0.38, -0.02), (0.0, -0.46), (-0.38, -0.02)])
        c.poly([(-0.22, 0.26), (0.22, 0.26), (0.22, 0.0), (0.0, -0.28), (-0.22, 0.0)], mode="sub")
        c.star(0.0, 0.04, 0.14, 0.06)
    elif key == "smoke":
        c.rect(-0.24, -0.24, 0.18, 0.32, angle_deg=18.0, radius=0.03)
        for cx, cy, r in ((0.02, 0.02, 0.20), (0.24, 0.16, 0.22), (-0.04, 0.26, 0.18), (0.32, -0.08, 0.16)):
            c.circle(cx, cy, r)
    elif key == "repair":
        c.capsule(-0.34, -0.34, 0.24, 0.24, 0.08)
        c.circle(0.28, 0.28, 0.20)
        c.rect(0.38, 0.38, 0.24, 0.14, angle_deg=45.0, mode="sub")
        c.circle(-0.36, -0.36, 0.10)
    elif key == "sell":
        c.ring(0.0, 0.12, 0.32, 0.08)
        c.capsule(0.0, 0.48, 0.0, -0.24, 0.04)
        c.chevron(0.0, -0.30, 0.42, 0.22, 0.09, up=False)
    elif key == "rally":
        c.ellipse(0.0, -0.34, 0.38, 0.12)
        c.ellipse(0.0, -0.34, 0.22, 0.06, mode="sub")
        c.capsule(-0.18, -0.34, -0.18, 0.46, 0.04)
        c.poly([(-0.18, 0.46), (0.38, 0.28), (-0.18, 0.10)])
    elif key == "perk":
        c.ring(0.0, 0.0, 0.46, 0.07)
        c.star(0.0, 0.0, 0.30, 0.13)
    elif key == "power":
        c.ring(0.0, 0.0, 0.46, 0.07)
        c.poly([(0.08, 0.36), (-0.18, -0.02), (0.02, -0.02), (-0.08, -0.36), (0.18, 0.04), (0.0, 0.04)])


ICON_KEYS: List[Tuple[str, str]] = [
    # Buildings (16)
    ("hq", "building"), ("gen", "building"), ("barracks", "building"), ("factory", "building"),
    ("airfield", "building"), ("turret", "building"), ("sam", "building"), ("depot", "building"),
    ("econ", "building"), ("shipyard", "building"), ("uplink", "building"), ("fort", "building"),
    ("tunnel", "building"), ("coast", "building"), ("radio", "building"), ("upgrade", "building"),
    # Vehicles (10)
    ("dozer", "vehicle"), ("harv", "vehicle"), ("ammot", "vehicle"), ("tank", "vehicle"),
    ("jeep", "vehicle"), ("raidlead", "vehicle"), ("arty", "vehicle"), ("aa", "vehicle"),
    ("ew", "vehicle"), ("idome", "vehicle"),
    # Infantry (14)
    ("inf", "infantry"), ("at", "infantry"), ("atgm", "infantry"), ("sniper", "infantry"),
    ("mortar", "infantry"), ("recon", "infantry"), ("medic", "infantry"), ("sapper", "infantry"),
    ("guer", "infantry"), ("spy", "infantry"), ("officer", "infantry"), ("hero", "infantry"),
    ("leader", "infantry"), ("squad", "infantry"),
    # Air / Drones (6)
    ("drone", "air"), ("tb2", "air"), ("fpvt", "air"), ("heli", "air"),
    ("jet", "air"), ("airlift", "air"),
    # Naval (4)
    ("boat", "naval"), ("ship", "naval"), ("carrier", "naval"), ("sub", "naval"),
    # Commander / Abilities (14)
    ("barrage", "command"), ("strike", "command"), ("digin", "command"), ("retreat", "command"),
    ("hold", "command"), ("attack_move", "command"), ("force_fire", "command"), ("guard", "command"),
    ("smoke", "command"), ("repair", "command"), ("sell", "command"), ("rally", "command"),
    ("perk", "command"), ("power", "command"),
]


def _build_badge_template(size: int) -> Tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Precompute shared chamfered dark slate tactical badge geometry once for speed."""
    c = SDFCanvas(size)
    # Chamfered octagon-rectangle tactical frame
    b = 0.94
    ch = 0.14
    pts = [
        (-b + ch, b), (b - ch, b), (b, b - ch), (b, -b + ch),
        (b - ch, -b), (-b + ch, -b), (-b, -b + ch), (-b, b - ch),
    ]
    c.poly(pts)
    outer_sdf = c.sdf.copy()
    outer_alpha = c.alpha_mask(outer_sdf)

    # Inner bevel plate
    inner_sdf = outer_sdf + 0.045
    inner_mask = np.clip(0.5 - inner_sdf / c.aa, 0.0, 1.0)
    rim_band = np.clip(1.0 - np.abs(outer_sdf + 0.032) / 0.022, 0.0, 1.0)

    # Subtle diagonal brushed slate + top-to-bottom tactical gradient
    diag = 0.5 + 0.5 * np.sin((c.x + c.y) * 90.0)
    bg_grad = np.clip(0.5 + 0.5 * c.y, 0.0, 1.0)
    r_vignette = np.sqrt(c.x * c.x + c.y * c.y)
    vig = np.clip(1.0 - 0.35 * r_vignette * r_vignette, 0.45, 1.0)

    base_rgb = np.zeros((size, size, 3), dtype=np.float32)
    base_rgb[..., 0] = (0.08 + 0.05 * bg_grad + 0.008 * diag) * vig
    base_rgb[..., 1] = (0.10 + 0.05 * bg_grad + 0.008 * diag) * vig
    base_rgb[..., 2] = (0.13 + 0.06 * bg_grad + 0.010 * diag) * vig

    # Outer border bevel + subtle crisp inner rim highlight
    border_col = np.array([0.04, 0.05, 0.07], dtype=np.float32)
    bg_rgb = border_col * (1.0 - inner_mask[..., None]) + base_rgb * inner_mask[..., None]
    rim_col = np.array([0.36, 0.42, 0.50], dtype=np.float32)
    bg_rgb = bg_rgb * (1.0 - 0.45 * rim_band[..., None]) + rim_col * (0.45 * rim_band[..., None])

    # 4 Subtle corner tactical ticks
    tc = SDFCanvas(size)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            tc.rect(sx * 0.78, sy * 0.78, 0.07, 0.018)
            tc.rect(sx * 0.78, sy * 0.78, 0.018, 0.07)
    tick_m = tc.alpha_mask() * inner_mask
    bg_rgb = bg_rgb * (1.0 - 0.25 * tick_m[..., None]) + np.array([0.45, 0.52, 0.60], dtype=np.float32) * (0.25 * tick_m[..., None])

    return bg_rgb, outer_alpha, inner_mask, c.x, c.y


def render_icon(
    key: str,
    category: str,
    size: int,
    bg_rgb: np.ndarray,
    outer_alpha: np.ndarray,
    inner_mask: np.ndarray,
    gx: np.ndarray,
    gy: np.ndarray,
) -> np.ndarray:
    accent = np.array(CATEGORY_COLORS[category], dtype=np.float32)

    # Bottom category glow + crisp 4px bottom accent bar inside frame
    glow_dist = np.sqrt((gx * 0.85) ** 2 + (gy + 0.82) ** 2)
    glow = np.clip(1.0 - glow_dist / 0.95, 0.0, 1.0) ** 2.2 * 0.34 * inner_mask
    bar_m = ((gy < -0.77) & (gy > -0.84) & (np.abs(gx) < 0.72)).astype(np.float32) * inner_mask

    img = bg_rgb + accent * glow[..., None]
    img = img * (1.0 - 0.88 * bar_m[..., None]) + accent * (0.88 * bar_m[..., None])

    # Render silhouette SDF centered slightly above bottom bar (shift y +0.04)
    sc = SDFCanvas(size)
    sc.y = sc.y - 0.04
    draw_icon(key, sc)
    sil_alpha = sc.alpha_mask()

    # Soft drop shadow shifted (+3px right, -4px down)
    shift_x = max(1, int(round(3 * size / 256)))
    shift_y = max(1, int(round(4 * size / 256)))
    sh_alpha = np.roll(np.roll(sil_alpha, shift_y, axis=0), shift_x, axis=1)
    sh_alpha[:shift_y, :] = 0.0
    sh_alpha[:, :shift_x] = 0.0
    img *= (1.0 - 0.65 * sh_alpha[..., None])

    # High-contrast white/light-steel silhouette with subtle vertical metallic sheen
    steel_grad = np.clip(0.84 + 0.16 * (gy + 0.5), 0.78, 1.0)[..., None]
    fg_col = np.array([0.96, 0.98, 1.00], dtype=np.float32) * steel_grad
    img = img * (1.0 - sil_alpha[..., None]) + fg_col * sil_alpha[..., None]

    rgba = np.empty((size, size, 4), dtype=np.uint8)
    rgba[..., :3] = np.clip(img * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)
    rgba[..., 3] = np.clip(outer_alpha * 255.0 + 0.5, 0.0, 255.0).astype(np.uint8)
    return rgba


def build_all(out_dir: Path, size: int = SIZE) -> Dict[str, object]:
    t0 = time.perf_counter()
    out_dir.mkdir(parents=True, exist_ok=True)
    bg_rgb, outer_alpha, inner_mask, gx, gy = _build_badge_template(size)

    records: List[Dict[str, object]] = []
    for key, category in ICON_KEYS:
        rgba = render_icon(key, category, size, bg_rgb, outer_alpha, inner_mask, gx, gy)
        out_path = out_dir / f"T_Cmd_{key}.png"
        nbytes = write_rgba_png(out_path, rgba)
        records.append({"key": key, "category": category, "path": str(out_path), "bytes": nbytes})

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) >= 64 else "ERROR",
        "out_dir": str(out_dir),
        "total_icons": len(records),
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "icons": records,
    }
    report_path = out_dir / "ui_icons_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[UIIcons] Built {len(records)} RGBA {size}x{size} icons in {elapsed}s -> {out_dir}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), size=args.size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
