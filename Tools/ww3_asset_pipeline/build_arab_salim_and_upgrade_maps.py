#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 5 Arab Salim (South Lebanon) Terrain + OSM Builder & 12-Map Upgrade
========================================================================================
Generates & upgrades:
  1. C:\\WW3_Build\\_Staging\\Converted\\Terrains\\SM_WW3_Terrain_ArabSalim.glb
     - 221x177 grid, 56000x44000 cm UE scale, 240 cm metric UV0
     - Real AWS Terrarium DEM (33.4281 N, 35.5122 E) + Iqlim al-Tuffah limestone terraces
     - Flat symmetric HQ plateaus at (-11000, 0) & (+11000, 0) at Z=+48.0 cm
     - Northern Mleeta Ridge (up to +920 cm), Southern Jabal Safi Ridge (up to +840 cm)
     - Shallow Zahrani valley pass cleanly crossed by symmetric winding mountain roads
     - Baked RGBA vertex splat channels (R=limestone earth, G=asphalt, B=olive valley, A=scree)
  2. C:\\WW3_Build\\_Staging\\Converted\\Terrains\\T_WW3_Minimap_ArabSalim.png (1024x1024 RGB PNG)
  3. Content/Data/Maps/arab_salim_osm.json
  4. Upgrades all 12 curated *_osm.json maps with:
     - "archetype" matching "terrain_archetype"
     - Real-world town/landmark/road accuracy fixes (arctic, suwalki_gap, crimea, khyber, etc.)
     - Diversified geographic hero_landmark_pos across all 12 maps

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\build_arab_salim_and_upgrade_maps.py
"""

from __future__ import annotations

import hashlib
import json
import math
import random
import struct
import sys
import urllib.request
import zlib
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

# ------------------------------------------------------------------------------
# Paths & Constants
# ------------------------------------------------------------------------------
REPO_ROOT = Path(__file__).resolve().parents[2]
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

CACHE_DIR = Path(r"C:\WW3_Build\_Staging\Maps_OSM_DEM\cache")
OUT_TERRAINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Terrains")
OUT_GLB_PATH = OUT_TERRAINS_DIR / "SM_WW3_Terrain_ArabSalim.glb"
OUT_MINIMAP_PATH = OUT_TERRAINS_DIR / "T_WW3_Minimap_ArabSalim.png"

SPAN_X_CM = 56000.0
SPAN_Y_CM = 44000.0
GRID_NX = 221
GRID_NY = 177
METRIC_UV_SCALE_CM = 240.0
MINIMAP_SIZE = 1024
MINIMAP_EXTENT_CM = 36000.0

ARAB_SALIM_LAT = 33.4281
ARAB_SALIM_LON = 35.5122
ARAB_SALIM_BASE_Z = 48.0


# ------------------------------------------------------------------------------
# PNG Codec (Terrarium RGB Decode + 1024x1024 Minimap RGB Encode)
# ------------------------------------------------------------------------------
def decode_png_rgb(raw: bytes) -> Optional[np.ndarray]:
    if len(raw) < 24 or raw[:8] != b"\x89PNG\r\n\x1a\n":
        return None
    pos = 8
    w = h = bit_depth = color_type = 0
    idat_parts = []
    while pos + 8 <= len(raw):
        clen, ctype = struct.unpack(">I4s", raw[pos : pos + 8])
        pos += 8
        cdata = raw[pos : pos + clen]
        pos += clen + 4
        if ctype == b"IHDR":
            w, h, bit_depth, color_type, _, _, _ = struct.unpack(">IIBBBBB", cdata)
        elif ctype == b"IDAT":
            idat_parts.append(cdata)
        elif ctype == b"IEND":
            break
    if w <= 0 or h <= 0 or bit_depth != 8 or color_type not in (2, 6):
        return None
    bpp = 3 if color_type == 2 else 4
    stride = w * bpp
    decomp = zlib.decompress(b"".join(idat_parts))
    if len(decomp) < h * (1 + stride):
        return None
    arr = np.frombuffer(decomp[: h * (1 + stride)], dtype=np.uint8).reshape((h, 1 + stride))
    filters = arr[:, 0]
    scan = arr[:, 1:].copy()
    out = np.zeros_like(scan)
    for y in range(h):
        ft = int(filters[y])
        row = scan[y].astype(np.int32)
        prev = out[y - 1].astype(np.int32) if y > 0 else np.zeros(stride, dtype=np.int32)
        if ft == 0:
            out[y] = row.astype(np.uint8)
        elif ft == 1:
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
            out[y] = row.astype(np.uint8)
        elif ft == 2:
            out[y] = ((row + prev) & 0xFF).astype(np.uint8)
        elif ft == 3:
            for i in range(stride):
                left = int(row[i - bpp]) if i >= bpp else 0
                row[i] = (row[i] + ((left + int(prev[i])) >> 1)) & 0xFF
            out[y] = row.astype(np.uint8)
        elif ft == 4:
            for i in range(stride):
                a = int(row[i - bpp]) if i >= bpp else 0
                b = int(prev[i])
                c = int(prev[i - bpp]) if i >= bpp else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
            out[y] = row.astype(np.uint8)
    return out.reshape((h, w, bpp))[:, :, :3]


def encode_png_rgb(path: Path, rgb: np.ndarray) -> None:
    h, w, _ = rgb.shape
    raw_rows = np.zeros((h, 1 + w * 3), dtype=np.uint8)
    raw_rows[:, 1:] = rgb.reshape((h, w * 3))
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(raw_rows.tobytes(), level=6)

    def chunk(tag: bytes, data: bytes) -> bytes:
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(
        b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")
    )


# ------------------------------------------------------------------------------
# Geometry & DEM Helpers
# ------------------------------------------------------------------------------
def _smoothstep_np(t: np.ndarray) -> np.ndarray:
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def _dist_seg_np(px: np.ndarray, py: np.ndarray, ax: float, ay: float, bx: float, by: float) -> np.ndarray:
    vx, vy = bx - ax, by - ay
    l2 = vx * vx + vy * vy
    if l2 < 1e-6:
        return np.hypot(px - ax, py - ay)
    t = np.clip(((px - ax) * vx + (py - ay) * vy) / l2, 0.0, 1.0)
    return np.hypot(px - (ax + t * vx), py - (ay + t * vy))


def _dist_seg(px: float, py: float, ax: float, ay: float, bx: float, by: float) -> float:
    vx, vy = bx - ax, by - ay
    l2 = vx * vx + vy * vy
    if l2 < 1e-6:
        return math.hypot(px - ax, py - ay)
    t = max(0.0, min(1.0, ((px - ax) * vx + (py - ay) * vy) / l2))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def _dist_poly(px: float, py: float, pts: Sequence[Sequence[float]]) -> float:
    best = 1e12
    for i in range(len(pts) - 1):
        d = _dist_seg(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1])
        if d < best:
            best = d
    return best


def _catmull_rom_chain(ctrl: Sequence[Tuple[float, float]], subs_per_seg: int = 3) -> List[List[float]]:
    if len(ctrl) <= 2:
        return [[round(p[0], 1), round(p[1], 1)] for p in ctrl]
    pts = [ctrl[0]] + list(ctrl) + [ctrl[-1]]
    out: List[List[float]] = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[i + 1], pts[i + 2]
        for s in range(subs_per_seg):
            t = s / float(subs_per_seg)
            t2 = t * t
            t3 = t2 * t
            x = 0.5 * (
                (2.0 * p1[0])
                + (-p0[0] + p2[0]) * t
                + (2.0 * p0[0] - 5.0 * p1[0] + 4.0 * p2[0] - p3[0]) * t2
                + (-p0[0] + 3.0 * p1[0] - 3.0 * p2[0] + p3[0]) * t3
            )
            y = 0.5 * (
                (2.0 * p1[1])
                + (-p0[1] + p2[1]) * t
                + (2.0 * p0[1] - 5.0 * p1[1] + 4.0 * p2[1] - p3[1]) * t2
                + (-p0[1] + 3.0 * p1[1] - 3.0 * p2[1] + p3[1]) * t3
            )
            out.append([round(x, 1), round(y, 1)])
    out.append([round(ctrl[-1][0], 1), round(ctrl[-1][1], 1)])
    return out


def latlon_to_tile_xy(lat: float, lon: float, z: int) -> Tuple[float, float]:
    n = float(1 << z)
    tx = (lon + 180.0) / 360.0 * n
    lat_r = math.radians(max(-85.0, min(85.0, lat)))
    ty = (1.0 - math.asinh(math.tan(lat_r)) / math.pi) / 2.0 * n
    return tx, ty


def fetch_terrarium_tile(z: int, x: int, y: int) -> Optional[np.ndarray]:
    n = 1 << z
    x = x % n
    y = max(0, min(n - 1, y))
    cache_file = CACHE_DIR / f"terrarium_{z}_{x}_{y}.png"
    raw = None
    if cache_file.is_file() and cache_file.stat().st_size > 100:
        raw = cache_file.read_bytes()
    else:
        url = f"https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png"
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "WW3RealWorldDEM/1.0"})
            with urllib.request.urlopen(req, timeout=8) as resp:
                if resp.status == 200:
                    raw = resp.read()
                    CACHE_DIR.mkdir(parents=True, exist_ok=True)
                    cache_file.write_bytes(raw)
        except Exception:
            raw = None
    if raw is None:
        return None
    rgb = decode_png_rgb(raw)
    if rgb is None:
        return None
    r = rgb[:, :, 0].astype(np.float32)
    g = rgb[:, :, 1].astype(np.float32)
    b = rgb[:, :, 2].astype(np.float32)
    return (r * 256.0 + g + b / 256.0) - 32768.0


def sample_arab_salim_dem(nx: int = GRID_NX, ny: int = GRID_NY) -> Tuple[np.ndarray, str]:
    lat, lon, z, bbox_km = ARAB_SALIM_LAT, ARAB_SALIM_LON, 11, 14.0
    tx_c, ty_c = latlon_to_tile_xy(lat, lon, z)
    km_per_tile = 40075.0 * math.cos(math.radians(lat)) / float(1 << z)
    half_tiles_x = max(0.25, min(1.2, (bbox_km * 0.5) / max(4.0, km_per_tile)))
    half_tiles_y = half_tiles_x * (SPAN_Y_CM / SPAN_X_CM)

    x_min_t, x_max_t = tx_c - half_tiles_x, tx_c + half_tiles_x
    y_min_t, y_max_t = ty_c - half_tiles_y, ty_c + half_tiles_y
    ix0, ix1 = int(math.floor(x_min_t)), int(math.floor(x_max_t))
    iy0, iy1 = int(math.floor(y_min_t)), int(math.floor(y_max_t))

    tiles: Dict[Tuple[int, int], np.ndarray] = {}
    ok_tiles = 0
    for ty in range(iy0, iy1 + 1):
        for tx in range(ix0, ix1 + 1):
            arr = fetch_terrarium_tile(z, tx, ty)
            if arr is not None:
                tiles[(tx, ty)] = arr
                ok_tiles += 1

    if ok_tiles == 0:
        xs = np.linspace(-3.2, 3.2, nx, dtype=np.float32)[None, :]
        ys = np.linspace(-2.5, 2.5, ny, dtype=np.float32)[:, None]
        rel = (
            0.46 * np.sin(xs * 1.3 + 0.4) * np.cos(ys * 1.2 + 0.7)
            + 0.30 * np.sin(xs * 2.8 - ys * 2.0 + 1.1)
            + 0.16 * np.cos(xs * 5.2 + ys * 4.5 + 0.3)
        )
        norm = (rel - rel.min()) / max(1e-5, float(rel.max() - rel.min()))
        return norm.astype(np.float32), "fallback_relief"

    mw = (ix1 - ix0 + 1) * 256
    mh = (iy1 - iy0 + 1) * 256
    mosaic = np.zeros((mh, mw), dtype=np.float32)
    valid_vals = []
    for (tx, ty), arr in tiles.items():
        ox = (tx - ix0) * 256
        oy = (ty - iy0) * 256
        mosaic[oy : oy + 256, ox : ox + 256] = arr
        valid_vals.append(arr)
    mean_v = float(np.mean(np.concatenate([v.ravel() for v in valid_vals])))
    for ty in range(iy0, iy1 + 1):
        for tx in range(ix0, ix1 + 1):
            if (tx, ty) not in tiles:
                ox = (tx - ix0) * 256
                oy = (ty - iy0) * 256
                mosaic[oy : oy + 256, ox : ox + 256] = mean_v

    ux = np.clip(np.linspace((x_min_t - ix0) * 256.0, (x_max_t - ix0) * 256.0, nx, dtype=np.float32), 0.0, mw - 1.001)
    uy = np.clip(np.linspace((y_min_t - iy0) * 256.0, (y_max_t - iy0) * 256.0, ny, dtype=np.float32), 0.0, mh - 1.001)
    x0 = np.floor(ux).astype(np.int32)[None, :]
    x1 = np.minimum(mw - 1, x0 + 1)
    fx = (ux - x0[0])[None, :]
    y0 = np.floor(uy).astype(np.int32)[:, None]
    y1 = np.minimum(mh - 1, y0 + 1)
    fy = (uy - y0[:, 0])[:, None]

    sampled = (
        (mosaic[y0, x0] * (1.0 - fx) + mosaic[y0, x1] * fx) * (1.0 - fy)
        + (mosaic[y1, x0] * (1.0 - fx) + mosaic[y1, x1] * fx) * fy
    )
    lo = float(np.percentile(sampled, 2))
    hi = max(lo + 12.0, float(np.percentile(sampled, 98)))
    norm = np.clip((sampled - lo) / (hi - lo), 0.0, 1.0)
    return norm.astype(np.float32), f"terrarium_z{z}_{ok_tiles}tiles"


# ------------------------------------------------------------------------------
# Arab Salim Symmetric Winding Mountain Roads & Terraced Limestone Topography
# ------------------------------------------------------------------------------
ARAB_SALIM_ROADS: List[Dict[str, Any]] = [
    {
        "name": "Habboush - Arab Salim - Jarjoua Highway",
        "class": "highway",
        "width_cm": 640.0,
        "ctrl": [
            (-26000.0, 0.0),
            (-16500.0, 0.0),
            (-11000.0, 0.0),
            (-7200.0, 460.0),
            (-3600.0, -280.0),
            (0.0, 0.0),
            (3600.0, -280.0),
            (7200.0, 460.0),
            (11000.0, 0.0),
            (16500.0, 0.0),
            (26000.0, 0.0),
        ],
    },
    {
        "name": "Mleeta Ridge Switchback",
        "class": "arterial",
        "width_cm": 430.0,
        "ctrl": [
            (-11000.0, 0.0),
            (-8200.0, 3900.0),
            (-4200.0, 5600.0),
            (0.0, 6100.0),
            (4200.0, 5600.0),
            (8200.0, 3900.0),
            (11000.0, 0.0),
        ],
    },
    {
        "name": "Jabal Safi Terrace Road",
        "class": "arterial",
        "width_cm": 430.0,
        "ctrl": [
            (-11000.0, 0.0),
            (-8200.0, -3900.0),
            (-4200.0, -5600.0),
            (0.0, -6100.0),
            (4200.0, -5600.0),
            (8200.0, -3900.0),
            (11000.0, 0.0),
        ],
    },
    {
        "name": "Nabi Salim Crest Avenue",
        "class": "residential",
        "width_cm": 350.0,
        "ctrl": [
            (-6400.0, 2600.0),
            (-3600.0, 3400.0),
            (-600.0, 2900.0),
            (2600.0, 3500.0),
            (5800.0, 2900.0),
        ],
    },
    {
        "name": "Zahrani Valley Crossing",
        "class": "residential",
        "width_cm": 350.0,
        "ctrl": [
            (-6200.0, -2800.0),
            (-2600.0, -2600.0),
            (800.0, -2700.0),
            (3800.0, -2900.0),
            (6400.0, -2700.0),
        ],
    },
    {
        "name": "Iqlim al-Tuffah North-South Link",
        "class": "residential",
        "width_cm": 330.0,
        "ctrl": [
            (-8200.0, -6800.0),
            (-8200.0, -3900.0),
            (-8200.0, 3900.0),
            (-8200.0, 6800.0),
        ],
    },
    {
        "name": "Jarjoua East Connector",
        "class": "residential",
        "width_cm": 330.0,
        "ctrl": [
            (8200.0, -6800.0),
            (8200.0, -3900.0),
            (8200.0, 3900.0),
            (8200.0, 6800.0),
        ],
    },
]


def _build_road_polylines() -> List[Dict[str, Any]]:
    polylines: List[Dict[str, Any]] = []
    for spec in ARAB_SALIM_ROADS:
        pts = _catmull_rom_chain(spec["ctrl"], subs_per_seg=3)
        polylines.append(
            {
                "name": spec["name"],
                "class": spec["class"],
                "width_uu": spec["width_cm"],
                "points": pts,
            }
        )
    return polylines


def sculpt_arab_salim_terrain() -> Dict[str, Any]:
    """
    Produces playable 221x177 arrays for Arab Salim (South Lebanon):
      - Flat symmetric command plateaus at (-11000, 0) & (+11000, 0) at Z = +48.0 cm
      - Terraced limestone steps rising to Mleeta Ridge (N, +920 cm) & Jabal Safi (S, +840 cm)
      - Shallow Zahrani valley pass along |X| < 2000 cm cleanly crossed by winding roads
      - RGBA vertex splat channels:
          R = warm limestone earth
          G = mountain asphalt road network
          B = Zahrani olive-grove valley soil
          A = terrace stone scree
    """
    dem_norm, dem_src = sample_arab_salim_dem(GRID_NX, GRID_NY)
    # Blend subtle mirrored DEM detail so micro-relief preserves real-world Iqlim al-Tuffah texture while staying fair
    dem_sym = 0.65 * dem_norm + 0.35 * dem_norm[:, ::-1]

    xs_1d = np.linspace(-SPAN_X_CM * 0.5, SPAN_X_CM * 0.5, GRID_NX, dtype=np.float32)
    ys_1d = np.linspace(-SPAN_Y_CM * 0.5, SPAN_Y_CM * 0.5, GRID_NY, dtype=np.float32)
    px, py = np.meshgrid(xs_1d, ys_1d)

    # 1. Macro northern Mleeta Ridge (+920 cm) & southern Jabal Safi Ridge (+840 cm)
    north_flank = _smoothstep_np((py - 4600.0) / 13800.0)
    south_flank = _smoothstep_np((-py - 4600.0) / 13800.0)

    # Gently undulating East-West mountain crest modulation
    ridge_mod_n = 0.78 + 0.22 * np.cos(px / 7200.0)
    ridge_mod_s = 0.78 + 0.22 * np.cos(px / 6800.0 + 0.5)

    z = (
        42.0
        + dem_sym * 145.0
        + (north_flank ** 1.15) * 740.0 * ridge_mod_n
        + (south_flank ** 1.15) * 665.0 * ridge_mod_s
    )

    # 2. Terraced limestone agricultural steps on slopes (Iqlim al-Tuffah signature)
    step_h = 72.0
    z_step_phase = (z - 48.0) / step_h
    z_terraced = 48.0 + (np.floor(z_step_phase) + _smoothstep_np((z_step_phase % 1.0 - 0.18) / 0.64)) * step_h
    slope_terrace_mask = _smoothstep_np((np.abs(py) - 3200.0) / 4800.0)
    z = z * (1.0 - 0.42 * slope_terrace_mask) + z_terraced * (0.42 * slope_terrace_mask)

    # 3. Shallow Zahrani valley / gorge pass around X = 0 (kept strictly >= +24 cm, dry valley)
    zahrani_d = np.abs(px) / 2250.0
    valley_mask = _smoothstep_np(1.0 - zahrani_d) * _smoothstep_np(1.0 - (np.abs(py) - 11500.0) / 6500.0)
    z = z * (1.0 - 0.85 * valley_mask) + 26.0 * (0.85 * valley_mask)

    # 4. Gentle local terrace shelves for key landmarks so zero floating on slopes
    for sx, sy, sr, sz in [(-600.0, 3800.0, 1250.0, 138.0), (800.0, -1400.0, 1050.0, 68.0), (2600.0, 6200.0, 1350.0, 225.0)]:
        sd = np.hypot(px - sx, py - sy)
        sw = _smoothstep_np(1.0 - (sd - sr * 0.55) / (sr * 0.65))
        z = z * (1.0 - sw * 0.78) + sz * (sw * 0.78)

    # 5. Symmetric flat command plateaus at (-11000, 0) and (+11000, 0) strictly at Z = +48.0 cm
    d_b0 = np.hypot(px + 11000.0, py)
    d_b1 = np.hypot(px - 11000.0, py)
    base_flat = np.maximum(
        _smoothstep_np(1.0 - (d_b0 - 2600.0) / 1900.0),
        _smoothstep_np(1.0 - (d_b1 - 2600.0) / 1900.0),
    )
    z = z * (1.0 - base_flat) + ARAB_SALIM_BASE_Z * base_flat

    # 6. Grade symmetric winding mountain road corridors cleanly across Zahrani valley & ridges
    polylines = _build_road_polylines()
    road_d = np.full_like(px, 1e9)
    main_road_d = np.full_like(px, 1e9)
    for idx, rp in enumerate(polylines):
        pts = rp["points"]
        hw = float(rp["width_uu"]) * 0.5
        for i in range(len(pts) - 1):
            d = _dist_seg_np(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - hw
            road_d = np.minimum(road_d, d)
            if idx == 0:
                main_road_d = np.minimum(main_road_d, d)

    road_w = _smoothstep_np(1.0 - np.maximum(0.0, road_d) / 380.0)
    road_target = np.clip(ARAB_SALIM_BASE_Z + (z - ARAB_SALIM_BASE_Z) * 0.24, 40.0, 145.0)
    z = z * (1.0 - road_w * 0.88) + road_target * (road_w * 0.88)

    # Re-pin exact plateau center heights to +48.0 cm and cap outer ridges cleanly at +920 cm (N) / +840 cm (S)
    z = z * (1.0 - base_flat) + ARAB_SALIM_BASE_Z * base_flat
    ridge_cap = np.where(py >= 0.0, 920.0, 840.0)
    z = np.clip(z, 24.0, ridge_cap)

    # Ensure peak north/south crests reach iconic elevation cleanly (Mleeta Ridge ~920 cm, Jabal Safi ~840 cm)
    mleeta_peak = _smoothstep_np(1.0 - np.hypot((px - 0.0) / 8500.0, (py - 19500.0) / 3800.0))
    safi_peak = _smoothstep_np(1.0 - np.hypot((px - 0.0) / 8500.0, (py + 19500.0) / 3800.0))
    z = np.where(mleeta_peak > 0.01, np.maximum(z, 48.0 + mleeta_peak * (920.0 - 48.0)), z)
    z = np.where(safi_peak > 0.01, np.maximum(z, 48.0 + safi_peak * (840.0 - 48.0)), z)
    z = z * (1.0 - base_flat) + ARAB_SALIM_BASE_Z * base_flat

    # 7. RGBA Vertex Splat Channels
    #    R = warm limestone earth
    #    G = mountain asphalt road network
    #    B = Zahrani olive-grove valley soil
    #    A = terrace stone scree
    g_asphalt = np.clip(road_w * 0.94 + base_flat * 0.22, 0.0, 1.0)
    b_valley = np.clip(
        (valley_mask * 0.85 + _smoothstep_np(1.0 - np.abs(py) / 5800.0) * 0.35)
        * (1.0 - road_w * 0.82)
        * (1.0 - base_flat * 0.6),
        0.0,
        1.0,
    )
    a_scree = np.clip(
        _smoothstep_np((z - 155.0) / 480.0) * 0.90 * (1.0 - road_w * 0.85),
        0.0,
        1.0,
    )
    r_limestone = np.clip(
        (0.42 + 0.58 * (1.0 - a_scree * 0.55)) * (1.0 - road_w * 0.84) * (1.0 - b_valley * 0.45),
        0.0,
        1.0,
    )

    return {
        "z_cm": z.astype(np.float32),
        "r_dirt": r_limestone.astype(np.float32),
        "g_asphalt": g_asphalt.astype(np.float32),
        "b_wet": b_valley.astype(np.float32),
        "a_rubble": a_scree.astype(np.float32),
        "dem_source": dem_src,
        "polylines": polylines,
    }


def export_arab_salim_glb(field: Dict[str, Any], out_path: Path) -> dict:
    import bpy
    import bmesh

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0

    z_arr = field["z_cm"]
    r_arr = field["r_dirt"]
    g_arr = field["g_asphalt"]
    b_arr = field["b_wet"]
    a_arr = field["a_rubble"]

    nx, ny = GRID_NX, GRID_NY
    dx = SPAN_X_CM / (nx - 1)
    dy = SPAN_Y_CM / (ny - 1)

    bm = bmesh.new()
    verts = [[None] * nx for _ in range(ny)]
    for iy in range(ny):
        y_cm = -SPAN_Y_CM * 0.5 + iy * dy
        for ix in range(nx):
            x_cm = -SPAN_X_CM * 0.5 + ix * dx
            z_cm = float(z_arr[iy, ix])
            verts[iy][ix] = bm.verts.new((x_cm * 0.01, y_cm * 0.01, z_cm * 0.01))

    bm.verts.ensure_lookup_table()
    for iy in range(ny - 1):
        for ix in range(nx - 1):
            v00 = verts[iy][ix]
            v10 = verts[iy][ix + 1]
            v01 = verts[iy + 1][ix]
            v11 = verts[iy + 1][ix + 1]
            f1 = bm.faces.new((v00, v10, v11))
            f1.smooth = True
            f2 = bm.faces.new((v00, v11, v01))
            f2.smooth = True

    bm.normal_update()

    uv_layer = bm.loops.layers.uv.new("UVMap")
    inv_uv = 1.0 / (METRIC_UV_SCALE_CM * 0.01)
    for f in bm.faces:
        for loop in f.loops:
            co = loop.vert.co
            loop[uv_layer].uv = (co.x * inv_uv, co.y * inv_uv)

    mesh_name = "SM_WW3_Terrain_ArabSalim"
    mesh = bpy.data.meshes.new(mesh_name)
    bm.to_mesh(mesh)
    bm.free()

    col_attr = mesh.color_attributes.new(name="Col", type="BYTE_COLOR", domain="POINT")
    idx = 0
    for iy in range(ny):
        for ix in range(nx):
            col_attr.data[idx].color = (
                float(r_arr[iy, ix]),
                float(g_arr[iy, ix]),
                float(b_arr[iy, ix]),
                float(a_arr[iy, ix]),
            )
            idx += 1

    mat = bpy.data.materials.new(name="M_WW3_CoH3_Terrain")
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf:
        vcol = nt.nodes.new("ShaderNodeVertexColor")
        vcol.layer_name = "Col"
        nt.links.new(vcol.outputs["Color"], bsdf.inputs["Base Color"])
        nt.links.new(vcol.outputs["Alpha"], bsdf.inputs["Alpha"])
        bsdf.inputs["Roughness"].default_value = 0.90
    mesh.materials.append(mat)
    mesh.update()

    obj = bpy.data.objects.new(mesh_name, mesh)
    bpy.context.collection.objects.link(obj)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj

    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(
        filepath=str(out_path),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_normals=True,
        export_tangents=True,
        export_materials="EXPORT",
        export_attributes=True,
    )

    return {
        "file": str(out_path),
        "dem_source": field["dem_source"],
        "min_z_cm": round(float(z_arr.min()), 2),
        "max_z_cm": round(float(z_arr.max()), 2),
        "bytes": out_path.stat().st_size if out_path.is_file() else 0,
    }


# ------------------------------------------------------------------------------
# Arab Salim OSM JSON Builder
# ------------------------------------------------------------------------------
def build_arab_salim_osm_json(polylines: List[Dict[str, Any]]) -> Dict[str, Any]:
    rng = random.Random(int(hashlib.sha256(b"arab_salim_v1").hexdigest()[:16], 16))
    road_spines = [
        {"name": rp["name"], "width_cm": rp["width_uu"], "points": rp["points"]}
        for rp in polylines[:5]
    ]

    hero_pos = [-600.0, 3800.0, 15.0]
    placed: List[Tuple[float, float, float]] = [(hero_pos[0], hero_pos[1], 1650.0)]

    def is_clear(bx: float, by: float, sc: float) -> bool:
        if abs(bx) > 19200.0 or abs(by) > 15200.0:
            return False
        if math.hypot(bx + 11000.0, by) < 2750.0 or math.hypot(bx - 11000.0, by) < 2750.0:
            return False
        for rp in polylines:
            if _dist_poly(bx, by, rp["points"]) < (rp["width_uu"] * 0.5 + sc * 0.45 + 140.0):
                return False
        for ox, oy, os in placed:
            if math.hypot(bx - ox, by - oy) < 0.55 * (sc + os):
                return False
        return True

    # Secondary landmark districts + terraced Levantine village clusters
    district_specs = [
        ("Arab Salim Mosque", "landmark_mosque", 800.0, -1400.0, 1400.0, 0.0, "arab_salim_mosque", "landmark_mosque"),
        ("Mleeta Overlook", "landmark_fortress", 2600.0, 6200.0, 1550.0, 15.0, "mleeta_lookout", "landmark_fortress"),
        ("Arab Salim Center", "village", -4600.0, 1950.0, 1900.0, 5.0, "lebanese_villa", "village_villa"),
        ("Habboush Gate", "village", -6200.0, -2100.0, 1850.0, -8.0, "lebanese_villa", "village_villa"),
        ("Jarjoua Ridge", "village", 5600.0, 2100.0, 1900.0, 10.0, "lebanese_villa", "village_villa"),
        ("Zahrani Crossing", "village", 5200.0, -1750.0, 1850.0, 0.0, "lebanese_villa", "village_villa"),
        ("Iqlim al-Tuffah West", "suburb", -14600.0, 4400.0, 1950.0, 0.0, "lebanese_villa", "village_villa"),
        ("Jabal Safi Slope", "suburb", 14600.0, -4400.0, 1950.0, 0.0, "lebanese_villa", "village_villa"),
    ]

    districts: List[Dict[str, Any]] = []
    for name, dkind, dx, dy, rad, dyaw, mesh_key, bkind in district_specs:
        blds: List[Dict[str, Any]] = []
        if dkind.startswith("landmark"):
            placed.append((dx, dy, 1550.0))
            blds.append(
                {
                    "mesh": mesh_key,
                    "kind": bkind,
                    "x": round(dx, 1),
                    "y": round(dy, 1),
                    "yaw": round(dyaw, 1),
                    "scale_cm": 1520.0,
                }
            )
            for ox, oy in [(-1100.0, 450.0), (1100.0, -450.0)]:
                wx, wy = dx + ox, dy + oy
                if is_clear(wx, wy, 920.0):
                    placed.append((wx, wy, 920.0))
                    blds.append(
                        {
                            "mesh": "lebanese_villa",
                            "kind": "village_villa",
                            "x": round(wx, 1),
                            "y": round(wy, 1),
                            "yaw": round((dyaw + rng.choice([0.0, 90.0])) % 360.0, 1),
                            "scale_cm": 920.0,
                        }
                    )
        else:
            for r in range(2):
                for c in range(3):
                    gx = (c - 1.0) * 1340.0 + rng.uniform(-65.0, 65.0)
                    gy = (r - 0.5) * 1280.0 + rng.uniform(-65.0, 65.0)
                    wx, wy = dx + gx, dy + gy
                    sc = round(rng.uniform(860.0, 990.0), 1)
                    if is_clear(wx, wy, sc):
                        placed.append((wx, wy, sc))
                        blds.append(
                            {
                                "mesh": mesh_key,
                                "kind": bkind,
                                "x": round(wx, 1),
                                "y": round(wy, 1),
                                "yaw": round((dyaw + rng.choice([0.0, 90.0, 180.0, 270.0])) % 360.0, 1),
                                "scale_cm": sc,
                            }
                        )
            for ox, oy in [(-1950.0, -750.0), (1950.0, 750.0), (-1200.0, 1450.0), (1200.0, -1450.0), (0.0, 1650.0), (0.0, -1650.0)]:
                if len(blds) >= 7:
                    break
                wx, wy = dx + ox, dy + oy
                sc = round(rng.uniform(840.0, 950.0), 1)
                if is_clear(wx, wy, sc):
                    placed.append((wx, wy, sc))
                    blds.append(
                        {
                            "mesh": mesh_key,
                            "kind": bkind,
                            "x": round(wx, 1),
                            "y": round(wy, 1),
                            "yaw": round((dyaw + rng.choice([0.0, 90.0, 180.0, 270.0])) % 360.0, 1),
                            "scale_cm": sc,
                        }
                    )
        if blds:
            districts.append(
                {
                    "name": name,
                    "kind": dkind,
                    "x": round(dx, 1),
                    "y": round(dy, 1),
                    "radius": round(rad, 1),
                    "yaw": round(dyaw, 1),
                    "buildings": blds,
                    "building_count": len(blds),
                }
            )

    # Street furniture aligned cleanly along the winding mountain avenues
    prop_mesh = {
        "streetlamp": "SM_WW3_Prop_Streetlamp",
        "parked_sedan": "SM_WW3_Prop_ParkedSedan",
        "concrete_jersey": "SM_WW3_Prop_ConcreteJersey",
        "suburb_fence_yard": "SM_WW3_Prop_SuburbFenceYard",
        "civilian_bus": "SM_WW3_Prop_CivilianBusTruck",
        "power_pylon": "SM_WW3_Prop_PowerPylon",
    }
    street_props: List[Dict[str, Any]] = []
    prop_pos: List[Tuple[float, float]] = []

    def try_add_prop(ptype: str, px: float, py: float, yaw: float) -> None:
        if abs(px) > 18800.0 or abs(py) > 14800.0:
            return
        if math.hypot(px + 11000.0, py) < 2700.0 or math.hypot(px - 11000.0, py) < 2700.0:
            return
        if math.hypot(px - hero_pos[0], py - hero_pos[1]) < 1850.0:
            return
        for ox, oy, os in placed:
            if math.hypot(px - ox, py - oy) < os * 0.56 + 180.0:
                return
        for sx, sy in prop_pos:
            if math.hypot(px - sx, py - sy) < 420.0:
                return
        prop_pos.append((px, py))
        street_props.append(
            {
                "prop": ptype,
                "mesh": prop_mesh[ptype],
                "x": round(px, 1),
                "y": round(py, 1),
                "yaw": round(yaw % 360.0, 1),
                "scale": 1.0,
            }
        )

    for rp_idx, rp in enumerate(polylines[:5]):
        pts = rp["points"]
        hw = float(rp["width_uu"]) * 0.5 + 165.0
        for i in range(0, len(pts) - 1, 2):
            ax, ay = pts[i]
            bx, by = pts[i + 1]
            dx_s, dy_s = bx - ax, by - ay
            slen = math.hypot(dx_s, dy_s)
            if slen < 100.0:
                continue
            ux, uy = dx_s / slen, dy_s / slen
            nx_s, ny_s = -uy, ux
            yaw = math.degrees(math.atan2(uy, ux))
            side = 1.0 if ((i // 2 + rp_idx) % 2 == 0) else -1.0
            mx, my = (ax + bx) * 0.5 + nx_s * hw * side, (ay + by) * 0.5 + ny_s * hw * side
            try_add_prop("streetlamp", mx, my, yaw if side > 0 else yaw + 180.0)
            if (i // 2) % 3 == 1:
                try_add_prop("parked_sedan", mx + nx_s * 120.0 * side, my + ny_s * 120.0 * side, yaw)
            elif (i // 2) % 5 == 2 and rp_idx == 0:
                try_add_prop("civilian_bus", mx + nx_s * 135.0 * side, my + ny_s * 135.0 * side, yaw)

    for jx, jy, jyaw in [
        (-3400.0, 390.0, 0.0),
        (3400.0, 390.0, 180.0),
        (-3200.0, -5800.0, 0.0),
        (3200.0, 5800.0, 180.0),
    ]:
        try_add_prop("concrete_jersey", jx, jy, jyaw)

    for fx, fy, fyaw in [
        (-4600.0, 3200.0, 90.0),
        (5600.0, 3300.0, 270.0),
        (-6200.0, -3300.0, 90.0),
        (5200.0, -2950.0, 270.0),
    ]:
        try_add_prop("suburb_fence_yard", fx, fy, fyaw)

    for px, py, pyaw in [(-9600.0, 4800.0, 25.0), (9600.0, -4800.0, 205.0)]:
        try_add_prop("power_pylon", px, py, pyaw)

    return {
        "map_id": "arab_salim",
        "display_name": "Arab Salim (South Lebanon)",
        "lat": ARAB_SALIM_LAT,
        "lon": ARAB_SALIM_LON,
        "archetype": "ArabSalim",
        "terrain_archetype": "ArabSalim",
        "biome": "levant",
        "has_water": False,
        "minimap_asset": "/Game/Maps/Terrain/T_WW3_Minimap_ArabSalim",
        "town_names": [
            "Arab Salim Center",
            "Maqam Nabi Salim",
            "Habboush Gate",
            "Jarjoua Ridge",
            "Mleeta Overlook",
            "Zahrani Crossing",
        ],
        "hero_landmark": "nabi_salim_shrine",
        "hero_landmark_pos": hero_pos,
        "districts": districts,
        "road_spines": road_spines,
        "road_polylines": polylines,
        "street_props": street_props,
    }


def render_arab_salim_minimap(osm_spec: Dict[str, Any], field: Dict[str, Any], out_path: Path) -> dict:
    sz = MINIMAP_SIZE
    z_grid = field["z_cm"]
    # Warm Levantine limestone / olive-terrace / Mleeta ridge palette
    low_c = (138.0, 128.0, 90.0)   # Zahrani olive valley
    mid_c = (164.0, 146.0, 114.0)  # Terraced limestone slopes
    high_c = (182.0, 172.0, 154.0) # Mleeta & Jabal Safi crests

    half = MINIMAP_EXTENT_CM * 0.5
    coords = np.linspace(-half, half, sz, dtype=np.float32)
    mx, my = np.meshgrid(coords, coords)

    gx = np.clip((mx + SPAN_X_CM * 0.5) / SPAN_X_CM * (GRID_NX - 1), 0.0, GRID_NX - 1.001)
    gy = np.clip((my + SPAN_Y_CM * 0.5) / SPAN_Y_CM * (GRID_NY - 1), 0.0, GRID_NY - 1.001)
    x0 = np.floor(gx).astype(np.int32)
    y0 = np.floor(gy).astype(np.int32)
    x1 = np.minimum(GRID_NX - 1, x0 + 1)
    y1 = np.minimum(GRID_NY - 1, y0 + 1)
    fx = gx - x0
    fy = gy - y0

    z = (
        z_grid[y0, x0] * (1 - fx) * (1 - fy)
        + z_grid[y0, x1] * fx * (1 - fy)
        + z_grid[y1, x0] * (1 - fx) * fy
        + z_grid[y1, x1] * fx * fy
    )

    dzdx = np.gradient(z, axis=1) / (MINIMAP_EXTENT_CM / sz)
    dzdy = np.gradient(z, axis=0) / (MINIMAP_EXTENT_CM / sz)
    nl = np.sqrt(dzdx * dzdx + dzdy * dzdy + 1.0)
    shade = np.clip((-dzdx * 0.58 + dzdy * 0.52 + 0.62) / nl * 0.98 + 0.36, 0.38, 1.24)

    elev01 = np.clip((z - 25.0) / 620.0, 0.0, 1.0)
    t_lo = np.clip(elev01 * 2.0, 0.0, 1.0)
    t_hi = np.clip((elev01 - 0.5) * 2.0, 0.0, 1.0)
    cr = np.where(elev01 < 0.5, low_c[0] * (1 - t_lo) + mid_c[0] * t_lo, mid_c[0] * (1 - t_hi) + high_c[0] * t_hi)
    cg = np.where(elev01 < 0.5, low_c[1] * (1 - t_lo) + mid_c[1] * t_lo, mid_c[1] * (1 - t_hi) + high_c[1] * t_hi)
    cb = np.where(elev01 < 0.5, low_c[2] * (1 - t_lo) + mid_c[2] * t_lo, mid_c[2] * (1 - t_hi) + high_c[2] * t_hi)

    contour = (np.abs((z % 45.0) - 22.5) > 20.8) & (z > 15.0)
    shade = np.where(contour, shade * 0.87, shade)

    road_dist = np.full_like(mx, 1e9)
    main_dist = np.full_like(mx, 1e9)
    for idx, rp in enumerate(osm_spec["road_polylines"]):
        pts = rp["points"]
        hw = rp["width_uu"] * 0.48
        for i in range(len(pts) - 1):
            d = _dist_seg_np(mx, my, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - hw
            road_dist = np.minimum(road_dist, d)
            if idx == 0:
                main_dist = np.minimum(main_dist, np.abs(d + hw))

    road_edge = np.clip(1.0 - np.maximum(0.0, road_dist) / 110.0, 0.0, 1.0)
    road_fill = np.clip(1.0 - np.maximum(0.0, road_dist + 40.0) / 70.0, 0.0, 1.0)
    cr = cr * (1 - road_edge * 0.4) + 38.0 * (road_edge * 0.4)
    cg = cg * (1 - road_edge * 0.4) + 36.0 * (road_edge * 0.4)
    cb = cb * (1 - road_edge * 0.4) + 34.0 * (road_edge * 0.4)
    cr = cr * (1 - road_fill * 0.85) + 86.0 * (road_fill * 0.85)
    cg = cg * (1 - road_fill * 0.85) + 84.0 * (road_fill * 0.85)
    cb = cb * (1 - road_fill * 0.85) + 80.0 * (road_fill * 0.85)
    dash = (main_dist < 40.0) & (((mx / 420.0).astype(np.int32) % 2) == 0)
    cr = np.where(dash, 184.0, cr)
    cg = np.where(dash, 158.0, cg)
    cb = np.where(dash, 84.0, cb)

    b0 = (np.abs(mx + 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    b1 = (np.abs(mx - 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    cr = np.where(b0 | b1, 102.0, cr)
    cg = np.where(b0 | b1, 100.0, cg)
    cb = np.where(b0 | b1, 96.0, cb)

    px_per_cm = sz / MINIMAP_EXTENT_CM
    for dist in osm_spec["districts"]:
        for b in dist["buildings"]:
            bx, by, sc = float(b["x"]), float(b["y"]), float(b["scale_cm"])
            is_lm = b["mesh"].startswith("landmark_") or b["mesh"] in ("arab_salim_mosque", "mleeta_lookout")
            half_b = max(180.0, sc * 0.36)
            ix_min = max(0, int((bx - half_b + half) * px_per_cm) - 2)
            ix_max = min(sz, int((bx + half_b + half) * px_per_cm) + 3)
            iy_min = max(0, int((by - half_b + half) * px_per_cm) - 2)
            iy_max = min(sz, int((by + half_b + half) * px_per_cm) + 3)
            if ix_max <= ix_min or iy_max <= iy_min:
                continue
            sub_x = mx[iy_min:iy_max, ix_min:ix_max]
            sub_y = my[iy_min:iy_max, ix_min:ix_max]
            shadow = (np.abs(sub_x - (bx + 95.0)) < half_b) & (np.abs(sub_y - (by + 95.0)) < half_b)
            roof = (np.abs(sub_x - bx) < half_b) & (np.abs(sub_y - by) < half_b)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cr[iy_min:iy_max, ix_min:ix_max] * 0.45, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cg[iy_min:iy_max, ix_min:ix_max] * 0.45, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cb[iy_min:iy_max, ix_min:ix_max] * 0.45, cb[iy_min:iy_max, ix_min:ix_max])
            rc, gc, bc = (194.0, 152.0, 92.0) if is_lm else (164.0, 156.0, 142.0)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(roof, rc, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(roof, gc, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(roof, bc, cb[iy_min:iy_max, ix_min:ix_max])

    # Hero landmark pin at [-600, 3800]
    hx, hy = osm_spec["hero_landmark_pos"][0], osm_spec["hero_landmark_pos"][1]
    hero_mask = np.hypot(mx - hx, my - hy) < 420.0
    cr = np.where(hero_mask, 212.0, cr)
    cg = np.where(hero_mask, 168.0, cg)
    cb = np.where(hero_mask, 78.0, cb)

    rgb = np.stack(
        [
            np.clip(cr * shade, 18, 226).astype(np.uint8),
            np.clip(cg * shade, 18, 222).astype(np.uint8),
            np.clip(cb * shade, 16, 216).astype(np.uint8),
        ],
        axis=-1,
    )
    encode_png_rgb(out_path, rgb)
    return {"file": str(out_path), "size": f"{sz}x{sz}", "bytes": out_path.stat().st_size}


# ------------------------------------------------------------------------------
# Upgrade All 12 Existing Curated Maps (*_osm.json)
# ------------------------------------------------------------------------------
CURATED_12_UPGRADES: Dict[str, Dict[str, Any]] = {
    "arctic": {
        "terrain_archetype": "AlpineMountain",
        "archetype": "AlpineMountain",
        "hero_landmark": "kremlin_tower",
        "hero_landmark_pos": [3800.0, 5200.0, 215.0],
        "town_names": ["Murmansk Port", "Severomorsk", "Kola Bay", "Polyarny", "Pechenga", "Nikel"],
        "landmark_names": ["Northern Fleet Radar Bastion", "Severomorsk Naval Quay"],
    },
    "suwalki_gap": {
        "hero_landmark": "fulda_cathedral",
        "hero_landmark_pos": [-3800.0, -4600.0, 135.0],
        "town_names": ["Suwalki", "Augustow", "Sejny", "Lazdijai", "Marijampole", "Goldap"],
        "landmark_names": ["St. Alexander Cathedral", "Augustow Canal Lock"],
    },
    "crimea": {
        "hero_landmark": "gibraltar_bastion",
        "hero_landmark_pos": [4200.0, -4800.0, 165.0],
        "town_names": ["Perekop", "Armiansk", "Dzhankoi", "Sevastopol", "Kerch", "Simferopol"],
        "landmark_names": ["Sevastopol Coastal Bastion", "Kerch Commercial Port"],
    },
    "khyber": {
        "hero_landmark": "alpine_bunker_fort",
        "hero_landmark_pos": [-3400.0, -4400.0, 145.0],
        "town_names": ["Torkham", "Landi Kotal", "Jamrud", "Ali Masjid", "Michni Post", "Shagai Fort"],
        "landmark_names": ["Shagai Khyber Fortress", "Ali Masjid Ridge Citadel"],
        "road_names": [
            "Khyber Pass Highway AH1",
            "Landi Kotal Switchback",
            "Torkham Gorge Approach",
            "Jamrud Ridge Corridor",
            "Michni Border Spur",
            "Ali Masjid Pass Road",
        ],
    },
    "panama_canal": {
        "hero_landmark": "miraflores_locks",
        "hero_landmark_pos": [2400.0, 2600.0, 90.0],
        "landmark_names": ["Miraflores Lock Control Pavilion", "Balboa Container Terminal"],
    },
    "sinai_suez_south": {
        "hero_landmark": "suez_control_tower",
        "hero_landmark_pos": [-2600.0, -2400.0, 180.0],
    },
    "strait": {
        "hero_landmark": "oil_refinery_rig",
        "hero_landmark_pos": [200.0, 3200.0, 45.0],
        "town_names": ["Bandar Abbas", "Qeshm", "Hormoz", "Minab", "Khamir", "Larak"],
    },
    "taiwan": {
        "hero_landmark": "taipei_tower",
        "hero_landmark_pos": [5200.0, 2400.0, 270.0],
    },
    "gibraltar": {
        "hero_landmark": "gibraltar_bastion",
        "hero_landmark_pos": [4800.0, 5600.0, 210.0],
    },
    "dnipro": {
        "hero_landmark": "azovstal_works",
        "hero_landmark_pos": [-3200.0, -2800.0, 120.0],
        "landmark_names": ["Dnipro River Port Terminal", "Transfiguration Cathedral"],
    },
    "donbas": {
        "hero_landmark": "azovstal_works",
        "hero_landmark_pos": [2800.0, 3200.0, 150.0],
        "landmark_names": ["Donetsk Industrial Steel Complex", "Donbas Coking & Coal Works"],
    },
    "dmziron": {
        "hero_landmark": "seoul_namsan_tower",
        "hero_landmark_pos": [0.0, 5800.0, 180.0],
        "landmark_names": ["Cheorwon Namsan Observatory", "Iron Triangle Command Bunker"],
    },
}


def upgrade_curated_12_maps() -> Dict[str, Any]:
    results: Dict[str, Any] = {}
    for mid, spec in CURATED_12_UPGRADES.items():
        path = MAPS_DIR / f"{mid}_osm.json"
        if not path.is_file():
            raise FileNotFoundError(f"Missing curated OSM JSON: {path}")

        data = json.loads(path.read_text(encoding="utf-8"))

        if "terrain_archetype" in spec:
            data["terrain_archetype"] = spec["terrain_archetype"]
        # Always synchronize "archetype" == "terrain_archetype" so LoadOsmMapData never prints an empty archetype
        data["archetype"] = spec.get("archetype", data.get("terrain_archetype", ""))

        if "town_names" in spec:
            data["town_names"] = list(spec["town_names"])

        data["hero_landmark"] = spec["hero_landmark"]
        hero_pos = list(spec["hero_landmark_pos"])
        data["hero_landmark_pos"] = hero_pos

        # Update non-landmark district names when town_names changed, and landmark names when provided
        town_list = data.get("town_names", [])
        lm_list = spec.get("landmark_names", [])
        t_idx = 0
        l_idx = 0
        for dist in data.get("districts", []):
            if dist.get("kind") == "landmark":
                if l_idx < len(lm_list):
                    dist["name"] = lm_list[l_idx]
                l_idx += 1
            else:
                if "town_names" in spec and t_idx < len(town_list):
                    dist["name"] = town_list[t_idx]
                t_idx += 1

        # Update road names if specified (e.g. khyber)
        if "road_names" in spec:
            rnames = spec["road_names"]
            for i, rs in enumerate(data.get("road_spines", [])):
                if i < len(rnames):
                    rs["name"] = rnames[i]
            for i, rp in enumerate(data.get("road_polylines", [])):
                if i < len(rnames):
                    rp["name"] = rnames[i]

        # Remove any street_props colliding with the relocated hero_landmark_pos
        hx, hy = float(hero_pos[0]), float(hero_pos[1])
        cleaned_props = [
            sp
            for sp in data.get("street_props", [])
            if math.hypot(float(sp["x"]) - hx, float(sp["y"]) - hy) >= 1650.0
        ]
        data["street_props"] = cleaned_props

        # Re-order top-level keys cleanly so archetype sits right next to terrain_archetype
        ordered: Dict[str, Any] = {}
        key_order = [
            "map_id",
            "display_name",
            "lat",
            "lon",
            "archetype",
            "terrain_archetype",
            "biome",
            "has_water",
            "minimap_asset",
            "town_names",
            "hero_landmark",
            "hero_landmark_pos",
            "districts",
            "road_spines",
            "road_polylines",
            "street_props",
        ]
        for k in key_order:
            if k in data:
                ordered[k] = data[k]
        for k, v in data.items():
            if k not in ordered:
                ordered[k] = v

        path.write_text(json.dumps(ordered, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        results[mid] = {
            "archetype": ordered["archetype"],
            "hero_landmark": ordered["hero_landmark"],
            "hero_landmark_pos": ordered["hero_landmark_pos"],
            "town_names": ordered["town_names"],
            "buildings": sum(len(d.get("buildings", [])) for d in ordered.get("districts", [])),
            "props": len(ordered.get("street_props", [])),
        }
    return results


def main() -> int:
    field = sculpt_arab_salim_terrain()
    glb_rep = export_arab_salim_glb(field, OUT_GLB_PATH)
    print("[ArabSalim GLB]", json.dumps(glb_rep))

    arab_osm = build_arab_salim_osm_json(field["polylines"])
    arab_osm_path = MAPS_DIR / "arab_salim_osm.json"
    arab_osm_path.write_text(json.dumps(arab_osm, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(
        f"[ArabSalim OSM] {arab_osm_path.name}: districts={len(arab_osm['districts'])}, "
        f"buildings={sum(len(d['buildings']) for d in arab_osm['districts'])}, "
        f"roads={len(arab_osm['road_polylines'])}, props={len(arab_osm['street_props'])}"
    )

    mm_rep = render_arab_salim_minimap(arab_osm, field, OUT_MINIMAP_PATH)
    print("[ArabSalim Minimap]", json.dumps(mm_rep))

    up_rep = upgrade_curated_12_maps()
    print(f"[Upgrade 12 Maps] Upgraded {len(up_rep)} maps cleanly:")
    for mid, info in up_rep.items():
        print(f"  - {mid:18s} arch={info['archetype']:14s} hero={info['hero_landmark']} @ {info['hero_landmark_pos']}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
