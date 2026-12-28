#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 7 Track A4: Multi-Tier Real-World Map Layouts & River DEM Re-Sculpts
=========================================================================================
1. Rebuilds South Lebanon (`arab_salim_osm.json` + `SM_WW3_Terrain_ArabSalim.glb` +
   `T_WW3_Minimap_ArabSalim.png`) with true regional hierarchy:
     Nabatieh (city, 30 bldgs) > Habboush (suburb, 15 bldgs) > Arab Salim (town, 12 bldgs)
     > Jarjoua Ridge & Kfar Remen (hamlets, 6 bldgs each) > Mleeta & Zahrani (3-4 bldgs).
2. Replaces the cloned 8-anchor template across all 12 other WW3_Main *_osm.json maps with
   unique, non-cloned multi-tier settlement coordinates, regional Track A2 mesh/kind tags,
   settlement_tier, civilian_density, sidewalk_loops, and bridge-aligned highways (Y=-4800, 0, +4800).
3. Restores missing central rivers on `FuldaGap` (donbas), `KoreanDMZ` (dmziron), and
   `AlpineMountain` (arctic) + exports all 4 DEM GLBs, 4 1024x1024 minimap PNGs, and
   `wave7_maps_manifest.json` to `C:\\WW3_Build\\_Staging\\Wave7\\Maps\\`.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\build_wave7_maps.py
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
from collections import Counter
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np

# ------------------------------------------------------------------------------
# Paths & Constants
# ------------------------------------------------------------------------------
REPO_ROOT = Path(__file__).resolve().parents[2]
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"
CACHE_DIR = Path(r"C:\WW3_Build\_Staging\Maps_OSM_DEM\cache")
OUT_WAVE7_MAPS = Path(r"C:\WW3_Build\_Staging\Wave7\Maps")

SPAN_X_CM = 56000.0
SPAN_Y_CM = 44000.0
GRID_NX = 221
GRID_NY = 177
METRIC_UV_SCALE_CM = 240.0
MINIMAP_SIZE = 1024
MINIMAP_EXTENT_CM = 36000.0

BRIDGE_YS: Tuple[float, ...] = (-4800.0, 0.0, 4800.0)
BASE_CENTERS: Tuple[Tuple[float, float], ...] = ((-11000.0, 0.0), (11000.0, 0.0))

# TownSector & Capturable centers spawned by WW3GameMode.cpp so buildings never collide at runtime
TOWN_SECTOR_CENTERS: Tuple[Tuple[float, float], ...] = (
    (-7200.0, 0.0),
    (7200.0, 0.0),
    (0.0, 5200.0),
    (0.0, -5200.0),
    (-3400.0, 2200.0),
    (3400.0, -2200.0),
)
CAPTURABLE_CENTERS: Tuple[Tuple[float, float], ...] = (
    (-2450.0, -680.0),
    (2450.0, 5450.0),
    (-2450.0, -5450.0),
    (-4600.0, 3400.0),
    (4600.0, -3400.0),
    (-4600.0, -3400.0),
    (4600.0, 3400.0),
)

PROP_MESH_MAP: Dict[str, str] = {
    "streetlamp": "SM_WW3_Prop_Streetlamp",
    "parked_sedan": "SM_WW3_Prop_ParkedSedan",
    "concrete_jersey": "SM_WW3_Prop_ConcreteJersey",
    "suburb_fence_yard": "SM_WW3_Prop_SuburbFenceYard",
    "civilian_bus": "SM_WW3_Prop_CivilianBusTruck",
    "power_pylon": "SM_WW3_Prop_PowerPylon",
    "highway_overpass": "SM_WW3_Prop_HighwayOverpass",
    "harbor_pier": "SM_WW3_Prop_HarborPier",
    "town_fountain_plaza": "SM_WW3_Prop_TownFountainPlaza",
    "sidewalk_plaza_tile": "SM_WW3_Prop_SidewalkPlazaTile",
    "market_stall": "SM_WW3_Prop_MarketStall",
    "street_tree": "SM_WW3_Prop_StreetTree",
}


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


def _sample_polyline_with_tangents(pts: Sequence[Sequence[float]], step_cm: float) -> List[Tuple[float, float, float]]:
    if len(pts) < 2:
        return []
    cum = [0.0]
    for i in range(len(pts) - 1):
        cum.append(cum[-1] + math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]))
    total = cum[-1]
    if total < step_cm * 0.5:
        return []
    samples: List[Tuple[float, float, float]] = []
    s = step_cm * 0.55
    seg_idx = 0
    while s < total - step_cm * 0.35:
        while seg_idx < len(pts) - 2 and cum[seg_idx + 1] < s:
            seg_idx += 1
        seg_len = max(1e-3, cum[seg_idx + 1] - cum[seg_idx])
        u = (s - cum[seg_idx]) / seg_len
        ax, ay = pts[seg_idx]
        bx, by = pts[seg_idx + 1]
        x = ax + (bx - ax) * u
        y = ay + (by - ay) * u
        yaw = math.degrees(math.atan2(by - ay, bx - ax))
        samples.append((x, y, yaw))
        s += step_cm
    return samples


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


def _deterministic_relief(nx: int, ny: int, seed_str: str) -> np.ndarray:
    h = int(hashlib.md5(seed_str.encode("utf-8")).hexdigest()[:8], 16)
    xs = np.linspace(-3.2, 3.2, nx, dtype=np.float32)[None, :]
    ys = np.linspace(-2.5, 2.5, ny, dtype=np.float32)[:, None]
    p1 = (h & 255) * 0.025
    p2 = ((h >> 8) & 255) * 0.025
    z = (
        0.45 * np.sin(xs * 1.4 + p1) * np.cos(ys * 1.3 + p2)
        + 0.30 * np.sin(xs * 2.9 - ys * 2.1 + p2)
        + 0.15 * np.cos(xs * 5.4 + ys * 4.7 + p1)
    )
    return ((z - z.min()) / max(1e-5, float(z.max() - z.min()))).astype(np.float32)


def sample_dem_grid(
    lat: float,
    lon: float,
    z: int,
    bbox_km: float,
    seed_key: str,
    nx: int = GRID_NX,
    ny: int = GRID_NY,
) -> Tuple[np.ndarray, str]:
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
        return _deterministic_relief(nx, ny, seed_key), "fallback_relief"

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
    span_m = float(np.percentile(sampled, 98) - np.percentile(sampled, 2))
    lo = float(np.percentile(sampled, 2))
    hi = max(lo + 8.0, float(np.percentile(sampled, 98)))
    norm = np.clip((sampled - lo) / (hi - lo), 0.0, 1.0)
    if span_m < 18.0:
        rel = _deterministic_relief(nx, ny, seed_key)
        blend = 0.55 if span_m < 5.0 else 0.30
        norm = norm * (1.0 - blend) + rel * blend
    return norm.astype(np.float32), f"terrarium_z{z}_{ok_tiles}tiles"


# ------------------------------------------------------------------------------
# Blender GLB Terrain Exporter
# ------------------------------------------------------------------------------
def export_terrain_glb_blender(mesh_name: str, field: Dict[str, Any], out_path: Path) -> dict:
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
        "has_water": field.get("has_water", False),
        "min_z_cm": round(float(z_arr.min()), 2),
        "max_z_cm": round(float(z_arr.max()), 2),
        "bytes": out_path.stat().st_size if out_path.is_file() else 0,
    }


# ------------------------------------------------------------------------------
# District, Sidewalk, Street & Building Placement Engine
# ------------------------------------------------------------------------------
def make_sidewalk_loops(
    dx: float,
    dy: float,
    tier: str,
    rad: float,
    has_water: bool = False,
) -> List[List[List[float]]]:
    """Build clean closed pedestrian sidewalk loops framing district blocks & squares."""
    loops: List[List[List[float]]] = []

    def rect_loop(cx: float, cy: float, hx: float, hy: float) -> List[List[float]]:
        pts = [
            [round(cx - hx, 1), round(cy - hy, 1)],
            [round(cx + hx, 1), round(cy - hy, 1)],
            [round(cx + hx, 1), round(cy + hy, 1)],
            [round(cx - hx, 1), round(cy + hy, 1)],
            [round(cx - hx, 1), round(cy - hy, 1)],
        ]
        if has_water:
            # Clamp sidewalk vertices safely clear of central river bank |X| >= 2550
            if cx < 0:
                pts = [[min(p[0], -2550.0), p[1]] for p in pts]
            else:
                pts = [[max(p[0], 2550.0), p[1]] for p in pts]
        return pts

    if tier == "city":
        # Central plaza perimeter loop + 2 arterial commercial block loops
        loops.append(rect_loop(dx, dy, 1050.0, 950.0))
        loops.append(rect_loop(dx - 1350.0, dy, 950.0, min(2200.0, rad * 0.62)))
        loops.append(rect_loop(dx + 1350.0, dy, 950.0, min(2200.0, rad * 0.62)))
    elif tier == "suburb":
        loops.append(rect_loop(dx, dy, min(1650.0, rad * 0.72), min(1350.0, rad * 0.62)))
        loops.append(rect_loop(dx, dy, 750.0, 620.0))
    elif tier == "town":
        loops.append(rect_loop(dx, dy, min(1450.0, rad * 0.68), min(1200.0, rad * 0.58)))
    elif tier == "hamlet":
        loops.append(rect_loop(dx, dy, 820.0, 680.0))
    else:  # landmark
        loops.append(rect_loop(dx, dy, 680.0, 680.0))
    return loops


def generate_candidate_offsets(tier: str, rng: random.Random) -> List[Tuple[float, float, int, int]]:
    """
    Generate ordered (ox, oy, grid_r, grid_c) offsets around district center so inner
    commercial blocks pack tightly and outer residential blocks radiate outward.
    """
    cands: List[Tuple[float, float, int, int]] = []
    if tier == "city":
        # Dense 8x7 multi-block urban grid (with cross-avenue clearance around ox=0, oy=0)
        xs = [-3050.0, -2200.0, -1350.0, -520.0, 520.0, 1350.0, 2200.0, 3050.0]
        ys = [-2750.0, -1900.0, -1050.0, 1050.0, 1900.0, 2750.0]
        ring = []
        for ri, y in enumerate(ys):
            for ci, x in enumerate(xs):
                ring.append((math.hypot(x, y), x + rng.uniform(-45.0, 45.0), y + rng.uniform(-45.0, 45.0), ri, ci))
        ring.sort(key=lambda t: t[0])
        for _, x, y, ri, ci in ring:
            cands.append((x, y, ri, ci))
    elif tier == "suburb":
        xs = [-1850.0, -950.0, 0.0, 950.0, 1850.0]
        ys = [-1650.0, -780.0, 780.0, 1650.0]
        ring = []
        for ri, y in enumerate(ys):
            for ci, x in enumerate(xs):
                ring.append((math.hypot(x, y), x + rng.uniform(-60.0, 60.0), y + rng.uniform(-60.0, 60.0), ri, ci))
        ring.sort(key=lambda t: t[0])
        for _, x, y, ri, ci in ring:
            cands.append((x, y, ri, ci))
    elif tier == "town":
        xs = [-1600.0, -760.0, 760.0, 1600.0]
        ys = [-1450.0, -680.0, 680.0, 1450.0]
        ring = []
        for ri, y in enumerate(ys):
            for ci, x in enumerate(xs):
                ring.append((math.hypot(x, y), x + rng.uniform(-55.0, 55.0), y + rng.uniform(-55.0, 55.0), ri, ci))
        ring.sort(key=lambda t: t[0])
        for _, x, y, ri, ci in ring:
            cands.append((x, y, ri, ci))
    elif tier == "hamlet":
        slots = [
            (-480.0, -450.0, 0, 0),
            (500.0, -440.0, 0, 1),
            (-520.0, 460.0, 1, 0),
            (490.0, 480.0, 1, 1),
            (-1180.0, 60.0, 2, 0),
            (1180.0, -60.0, 2, 1),
            (0.0, 1080.0, 2, 2),
            (0.0, -1080.0, 2, 3),
        ]
        for x, y, ri, ci in slots:
            cands.append((x + rng.uniform(-60.0, 60.0), y + rng.uniform(-60.0, 60.0), ri, ci))
    else:  # landmark
        cands = [
            (0.0, 0.0, 0, 0),
            (-980.0, 420.0, 0, 1),
            (980.0, -420.0, 1, 0),
            (820.0, 720.0, 1, 1),
        ]
    return cands


def is_building_clear(
    bx: float,
    by: float,
    scale_cm: float,
    has_water: bool,
    channel_hw: float,
    road_polylines: Sequence[Dict[str, Any]],
    hero_pos: Sequence[float],
    placed: Sequence[Tuple[float, float, float]],
    allow_near_hero: bool = False,
) -> bool:
    if abs(bx) > 19200.0 or abs(by) > 15200.0:
        return False
    # Strict HQ pad exclusion (>= 3450 cm matches WW3GameMode.cpp line 4692 and exceeds 2600 cm fairness rule)
    for hx, hy in BASE_CENTERS:
        if math.hypot(bx - hx, by - hy) < 3450.0:
            return False
    # Central main road corridor exclusion (matches WW3GameMode.cpp line 3588)
    if abs(bx) < 12600.0 and abs(by) < 760.0:
        return False
    # Water channel + bridge corridor exclusion on water maps
    if has_water:
        water_excl = max(2700.0, channel_hw + 550.0)
        if abs(bx) < water_excl:
            return False
        if abs(bx) < 2600.0 and any(abs(by - by0) < 900.0 for by0 in BRIDGE_YS):
            return False
    # Hero landmark exclusion (WW3GameMode.cpp ExclZones uses 2750)
    if not allow_near_hero and math.hypot(bx - float(hero_pos[0]), by - float(hero_pos[1])) < 2850.0:
        return False
    # TownSector & Capturable exclusions so UE5 never rejects buildings at runtime
    for tx, ty in TOWN_SECTOR_CENTERS:
        if math.hypot(bx - tx, by - ty) < 1100.0:
            return False
    for cx, cy in CAPTURABLE_CENTERS:
        if math.hypot(bx - cx, by - cy) < 800.0:
            return False
    # Road polyline clearance
    half_foot = scale_cm * 0.36
    for rp in road_polylines:
        w = float(rp.get("width_uu", rp.get("width_cm", 360.0)))
        if _dist_poly(bx, by, rp["points"]) < (w * 0.5 + half_foot + 70.0):
            return False
    # Building-to-building clearance
    for ox, oy, os in placed:
        if math.hypot(bx - ox, by - oy) < 0.44 * (scale_cm + os):
            return False
    return True


def _pick_building_spec(
    dist_spec: Dict[str, Any],
    ox: float,
    oy: float,
    idx: int,
    rng: random.Random,
) -> Tuple[str, str, float]:
    """Select (mesh, kind, scale_cm) cleanly from district palette based on radial block position."""
    tier = dist_spec["settlement_tier"]
    r_dist = math.hypot(ox, oy)
    palette = dist_spec["palette"]

    if tier == "landmark":
        if idx == 0:
            m = palette["primary"]
            return m, m, float(palette.get("primary_scale", 1520.0))
        m = palette["support"]
        return m, m, round(rng.uniform(820.0, 960.0), 1)

    if tier == "city":
        if idx == 0 and "landmark" in palette:
            m = palette["landmark"]
            return m, m, round(rng.uniform(1380.0, 1540.0), 1)
        if r_dist < 2250.0:
            core_list = palette["core"]
            m = core_list[idx % len(core_list)]
            sc = rng.uniform(980.0, 1220.0) if "midrise" in m or "block" in m else rng.uniform(880.0, 1060.0)
            return m, m, round(sc, 1)
        outer_list = palette["outer"]
        m = outer_list[idx % len(outer_list)]
        sc = rng.uniform(760.0, 940.0)
        return m, m, round(sc, 1)

    if tier == "suburb":
        if idx == 0 and "landmark" in palette:
            m = palette["landmark"]
            return m, m, 1380.0
        choices = palette["core"] if r_dist < 1200.0 else palette["outer"]
        m = choices[idx % len(choices)]
        sc = rng.uniform(920.0, 1140.0) if "depot" in m or "midrise" in m or "block" in m else rng.uniform(780.0, 940.0)
        return m, m, round(sc, 1)

    if tier == "town":
        if idx == 0 and "landmark" in palette:
            m = palette["landmark"]
            return m, m, 1420.0
        choices = palette["core"] if r_dist < 1050.0 else palette["outer"]
        m = choices[idx % len(choices)]
        sc = rng.uniform(880.0, 1120.0) if "depot" in m or "block" in m or "midrise" in m else rng.uniform(780.0, 930.0)
        return m, m, round(sc, 1)

    # hamlet
    choices = palette["core"]
    m = choices[idx % len(choices)]
    return m, m, round(rng.uniform(740.0, 880.0), 1)


def _populate_street_props(
    map_id: str,
    has_water: bool,
    channel_hw: float,
    districts: List[Dict[str, Any]],
    polylines: List[Dict[str, Any]],
    hero_pos: Sequence[float],
    placed_bldgs: Sequence[Tuple[float, float, float]],
    rng: random.Random,
    is_levant: bool = False,
) -> List[Dict[str, Any]]:
    props: List[Dict[str, Any]] = []
    prop_coords: List[Tuple[float, float]] = []

    def can_place_prop(
        px: float,
        py: float,
        min_bld: float = 520.0,
        min_prop: float = 280.0,
        allow_water_edge: bool = False,
    ) -> bool:
        if abs(px) > 18800.0 or abs(py) > 14800.0:
            return False
        for hx, hy in BASE_CENTERS:
            if math.hypot(px - hx, py - hy) < 2750.0:
                return False
        if has_water and not allow_water_edge and abs(px) < max(2250.0, channel_hw + 220.0):
            return False
        if math.hypot(px - float(hero_pos[0]), py - float(hero_pos[1])) < 1700.0:
            return False
        for ox, oy, os in placed_bldgs:
            if math.hypot(px - ox, py - oy) < max(min_bld, os * 0.38 + 60.0):
                return False
        for sx, sy in prop_coords:
            if math.hypot(px - sx, py - sy) < min_prop:
                return False
        return True

    def add_prop(ptype: str, px: float, py: float, yaw: float, min_bld: float = 520.0, min_prop: float = 280.0, allow_water_edge: bool = False) -> bool:
        if not can_place_prop(px, py, min_bld=min_bld, min_prop=min_prop, allow_water_edge=allow_water_edge):
            return False
        prop_coords.append((px, py))
        props.append(
            {
                "prop": ptype,
                "mesh": PROP_MESH_MAP[ptype],
                "x": round(px, 1),
                "y": round(py, 1),
                "yaw": round(yaw % 360.0, 1),
                "scale": 1.0,
            }
        )
        return True

    # 1. Town fountain plazas, market stalls, sidewalk tiles & street trees per district
    for d in districts:
        dx, dy = float(d["x"]), float(d["y"])
        tier = d["settlement_tier"]
        dyaw = float(d.get("yaw", 0.0))

        # Central roundabout / village square plaza on cities and towns
        if tier in ("city", "town"):
            add_prop("town_fountain_plaza", dx, dy, dyaw, min_bld=480.0, min_prop=260.0)

        # Market stalls in city commercial cores, souq towns & bazaars
        if tier in ("city", "town", "suburb"):
            stall_n = 6 if tier == "city" else (3 if tier == "town" else 2)
            stall_offs = [
                (-460.0, -340.0, 0.0), (460.0, -340.0, 180.0),
                (-460.0, 340.0, 0.0), (460.0, 340.0, 180.0),
                (0.0, -520.0, 90.0), (0.0, 520.0, 270.0),
            ]
            added_stalls = 0
            for ox, oy, syaw in stall_offs:
                if added_stalls >= stall_n:
                    break
                if add_prop("market_stall", dx + ox, dy + oy, syaw + dyaw, min_bld=420.0, min_prop=240.0):
                    added_stalls += 1

        # Sidewalk plaza tiles along district sidewalk loops
        for loop_idx, loop in enumerate(d.get("sidewalk_loops", [])):
            if tier == "hamlet" and loop_idx > 0:
                continue
            pts = _sample_polyline_with_tangents(loop, step_cm=680.0 if tier == "city" else 920.0)
            limit = 10 if tier == "city" else (5 if tier in ("suburb", "town") else 2)
            for idx_s, (sx, sy, syaw) in enumerate(pts[:limit]):
                add_prop("sidewalk_plaza_tile", sx, sy, syaw, min_bld=380.0, min_prop=260.0)

        # Street trees / olive groves framing cities, towns, suburbs
        tree_target = 10 if tier == "city" else (6 if tier in ("suburb", "town") else 3)
        for ti in range(tree_target * 2):
            if ti >= tree_target and len([p for p in props if p["prop"] == "street_tree"]) > 28:
                break
            ang = (2.0 * math.pi * ti) / max(1, tree_target) + rng.uniform(-0.25, 0.25)
            rad_t = float(d["radius"]) * rng.uniform(0.52, 0.98)
            tx, ty = dx + math.cos(ang) * rad_t, dy + math.sin(ang) * rad_t
            if any(_dist_poly(tx, ty, rp["points"]) < 380.0 for rp in polylines):
                continue
            add_prop("street_tree", tx, ty, rng.uniform(0.0, 360.0), min_bld=460.0, min_prop=320.0)

        # Suburb fence yards near residential districts
        if tier in ("suburb", "hamlet"):
            for ox, oy, fyaw in [(-1450.0, -1100.0, 90.0), (1450.0, 1100.0, 270.0), (0.0, 1400.0, 0.0)]:
                fx, fy = dx + ox, dy + oy
                if any(_dist_poly(fx, fy, rp["points"]) < 420.0 for rp in polylines):
                    continue
                add_prop("suburb_fence_yard", fx, fy, fyaw, min_bld=580.0, min_prop=420.0)

    # 2. Streetlamps, parked civilian sedans & buses along highways and city avenues
    sedan_target = 22 if is_levant else 14
    sedan_count = 0
    bus_count = 0
    for rp_idx, rp in enumerate(polylines):
        pts = rp["points"]
        hw = float(rp.get("width_uu", rp.get("width_cm", 380.0))) * 0.5 + 150.0
        step = 1100.0 if rp_idx < 3 else 950.0
        for s_idx, (sx, sy, yaw) in enumerate(_sample_polyline_with_tangents(pts, step_cm=step)):
            # Skip bridge spans over water
            if has_water and abs(sx) < max(2300.0, channel_hw + 250.0):
                continue
            side = 1.0 if (s_idx + rp_idx) % 2 == 0 else -1.0
            nx = -math.sin(math.radians(yaw)) * side
            ny = math.cos(math.radians(yaw)) * side
            lx, ly = sx + nx * hw, sy + ny * hw
            add_prop("streetlamp", lx, ly, yaw if side > 0 else yaw + 180.0, min_bld=380.0, min_prop=280.0)
            if sedan_count < sedan_target and (s_idx % 2 == 1):
                if add_prop("parked_sedan", lx + nx * 85.0, ly + ny * 85.0, yaw, min_bld=340.0, min_prop=240.0):
                    sedan_count += 1
            elif bus_count < 5 and (s_idx % 4 == 2) and rp_idx < 4:
                if add_prop("civilian_bus", lx + nx * 105.0, ly + ny * 105.0, yaw, min_bld=390.0, min_prop=320.0):
                    bus_count += 1

    # Guarantee plenty of parked sedans around city cores & avenues (16+ on Arab Salim!)
    for d in districts:
        if d["settlement_tier"] not in ("city", "suburb", "town"):
            continue
        dx, dy = float(d["x"]), float(d["y"])
        for k in range(28):
            if sedan_count >= sedan_target:
                break
            ang = (2.0 * math.pi * k) / 28.0 + 0.1
            rr = rng.uniform(380.0, float(d["radius"]) * 0.92)
            if add_prop("parked_sedan", dx + math.cos(ang) * rr, dy + math.sin(ang) * rr, math.degrees(ang) + 90.0, min_bld=320.0, min_prop=240.0):
                sedan_count += 1

    # 3. Harbor piers on water maps (strictly clear of bridges at Y=-4800, 0, +4800)
    if has_water:
        pier_x = max(2150.0, channel_hw + 120.0)
        for px, py, pyaw in [
            (-pier_x, 2400.0, 0.0),
            (pier_x, -2400.0, 180.0),
            (-pier_x, -7600.0, 0.0),
            (pier_x, 7600.0, 180.0),
        ]:
            add_prop("harbor_pier", px, py, pyaw, min_bld=620.0, min_prop=520.0, allow_water_edge=True)

    # 4. Concrete barriers & power pylons
    for jx, jy, jyaw in [(-3200.0, 380.0, 0.0), (3200.0, -380.0, 180.0), (-3200.0, 5180.0, 0.0), (3200.0, -5180.0, 180.0)]:
        add_prop("concrete_jersey", jx, jy, jyaw, min_bld=450.0, min_prop=320.0)
    for px, py, pyaw in [(-10400.0, 6200.0, 20.0), (10400.0, -6200.0, 200.0)]:
        add_prop("power_pylon", px, py, pyaw, min_bld=650.0, min_prop=450.0)

    return props


# ------------------------------------------------------------------------------
# South Lebanon (Arab Salim + Nabatieh + Habboush + Jarjoua + Kfar Remen)
# ------------------------------------------------------------------------------
ARAB_SALIM_CTRL_ROADS: List[Dict[str, Any]] = [
    {
        "name": "South Lebanon Main Corridor",
        "class": "highway",
        "width_cm": 600.0,
        "ctrl": [
            (-26000.0, 0.0), (-16500.0, 0.0), (-11000.0, 0.0),
            (-7200.0, 200.0), (-3600.0, -180.0), (0.0, 0.0),
            (3600.0, -180.0), (7200.0, 200.0), (11000.0, 0.0),
            (16500.0, 0.0), (26000.0, 0.0),
        ],
    },
    {
        "name": "Nabatieh - Habboush - Mleeta Highway",
        "class": "highway",
        "width_cm": 500.0,
        "ctrl": [
            (-11000.0, 0.0), (-9800.0, -2100.0), (-6800.0, -1900.0),
            (-3800.0, -1500.0), (-3900.0, 2200.0), (-1400.0, 3800.0),
            (2800.0, 7400.0), (7900.0, 6200.0), (9600.0, 2800.0), (11000.0, 0.0),
        ],
    },
    {
        "name": "Nabatieh - Zahrani - Arab Salim - Jarjoua Road",
        "class": "arterial",
        "width_cm": 420.0,
        "ctrl": [
            (-3200.0, -2100.0), (-1800.0, -1700.0), (-800.0, -1400.0),
            (2600.0, -400.0), (5400.0, 1800.0), (7900.0, 4800.0),
        ],
    },
    {
        "name": "Nabatieh - Kfar Remen - East Ridge Road",
        "class": "arterial",
        "width_cm": 420.0,
        "ctrl": [
            (-10500.0, -5600.0), (-9800.0, -9400.0), (-3100.0, -9400.0),
            (1200.0, -7600.0), (5800.0, -5200.0), (9200.0, -2800.0), (11000.0, 0.0),
        ],
    },
    {
        "name": "Arab Salim - Kfar Remen Link",
        "class": "residential",
        "width_cm": 340.0,
        "ctrl": [
            (2600.0, -400.0), (4200.0, -2600.0), (5800.0, -5200.0),
        ],
    },
    {
        "name": "Nabatieh Commercial Ring",
        "class": "residential",
        "width_cm": 300.0,
        "ctrl": [
            (-10600.0, -9400.0), (-3000.0, -9400.0), (-3000.0, -2000.0),
            (-10600.0, -2000.0), (-10600.0, -9400.0),
        ],
    },
    {
        "name": "Nabatieh Souq Cross Avenue",
        "class": "residential",
        "width_cm": 280.0,
        "ctrl": [
            (-10600.0, -5600.0), (-6800.0, -5600.0), (-3000.0, -5600.0),
        ],
    },
    {
        "name": "Nabatieh North-South Boulevard",
        "class": "residential",
        "width_cm": 280.0,
        "ctrl": [
            (-6800.0, -9400.0), (-6800.0, -5600.0), (-6800.0, -2000.0),
        ],
    },
]


def _build_arab_salim_polylines() -> List[Dict[str, Any]]:
    polylines: List[Dict[str, Any]] = []
    for spec in ARAB_SALIM_CTRL_ROADS:
        pts = _catmull_rom_chain(spec["ctrl"], subs_per_seg=2) if len(spec["ctrl"]) > 3 else [list(p) for p in spec["ctrl"]]
        polylines.append(
            {
                "name": spec["name"],
                "class": spec["class"],
                "width_uu": spec["width_cm"],
                "points": pts,
            }
        )
    return polylines


def build_arab_salim_osm(polylines: List[Dict[str, Any]]) -> Dict[str, Any]:
    rng = random.Random(int(hashlib.sha256(b"arab_salim_wave7_v2").hexdigest()[:16], 16))
    hero_pos = [-1400.0, 3800.0, 15.0]
    placed: List[Tuple[float, float, float]] = []

    district_defs = [
        {
            "name": "Nabatieh",
            "kind": "city",
            "settlement_tier": "city",
            "civilian_density": 0.92,
            "x": -6800.0,
            "y": -5600.0,
            "radius": 3800.0,
            "yaw": 0.0,
            "target": 30,
            "palette": {
                "landmark": "arab_salim_mosque",
                "core": ["nabatieh_midrise", "nabatieh_souq", "nabatieh_midrise"],
                "outer": ["levant_suburb_home", "nabatieh_souq", "lebanese_villa"],
            },
        },
        {
            "name": "Habboush",
            "kind": "suburb",
            "settlement_tier": "suburb",
            "civilian_density": 0.65,
            "x": -6400.0,
            "y": 2600.0,
            "radius": 2300.0,
            "yaw": 0.0,
            "target": 15,
            "palette": {
                "core": ["nabatieh_souq", "levant_suburb_home", "lebanese_villa"],
                "outer": ["levant_suburb_home", "lebanese_villa"],
            },
        },
        {
            "name": "Arab Salim",
            "kind": "town",
            "settlement_tier": "town",
            "civilian_density": 0.55,
            "x": 2800.0,
            "y": 2400.0,
            "radius": 2100.0,
            "yaw": 0.0,
            "target": 12,
            "palette": {
                "landmark": "arab_salim_mosque",
                "core": ["lebanese_villa", "levant_suburb_home", "nabatieh_souq"],
                "outer": ["lebanese_villa", "levant_suburb_home"],
            },
        },
        {
            "name": "Jarjoua Ridge",
            "kind": "hamlet",
            "settlement_tier": "hamlet",
            "civilian_density": 0.30,
            "x": 6600.0,
            "y": 5600.0,
            "radius": 1500.0,
            "yaw": 10.0,
            "target": 6,
            "palette": {"core": ["levant_hamlet_cottage", "levant_hamlet_cottage", "lebanese_villa"]},
        },
        {
            "name": "Kfar Remen",
            "kind": "hamlet",
            "settlement_tier": "hamlet",
            "civilian_density": 0.30,
            "x": 5800.0,
            "y": -5200.0,
            "radius": 1500.0,
            "yaw": -8.0,
            "target": 6,
            "palette": {"core": ["levant_hamlet_cottage", "lebanese_villa", "levant_hamlet_cottage"]},
        },
        {
            "name": "Zahrani Valley Crossing",
            "kind": "hamlet",
            "settlement_tier": "hamlet",
            "civilian_density": 0.25,
            "x": -800.0,
            "y": -1400.0,
            "radius": 1200.0,
            "yaw": 0.0,
            "target": 4,
            "palette": {"core": ["levant_hamlet_cottage", "nabatieh_souq"]},
        },
        {
            "name": "Mleeta Overlook",
            "kind": "landmark_fortress",
            "settlement_tier": "landmark",
            "civilian_density": 0.15,
            "x": 2800.0,
            "y": 7400.0,
            "radius": 1350.0,
            "yaw": 15.0,
            "target": 3,
            "palette": {"primary": "mleeta_lookout", "support": "levant_hamlet_cottage", "primary_scale": 1520.0},
        },
    ]

    districts: List[Dict[str, Any]] = []
    for dspec in district_defs:
        dx, dy = float(dspec["x"]), float(dspec["y"])
        dyaw = float(dspec["yaw"])
        tier = dspec["settlement_tier"]
        target = int(dspec["target"])
        cands = generate_candidate_offsets(tier, rng)
        rad_y = math.radians(dyaw)
        cos_y, sin_y = math.cos(rad_y), math.sin(rad_y)

        blds: List[Dict[str, Any]] = []
        for idx_c, (ox, oy, _, _) in enumerate(cands):
            if len(blds) >= target:
                break
            wx = dx + ox * cos_y - oy * sin_y
            wy = dy + ox * sin_y + oy * cos_y
            mkey, bkind, sc = _pick_building_spec(dspec, ox, oy, len(blds), rng)
            if is_building_clear(wx, wy, sc, False, 0.0, polylines, hero_pos, placed):
                placed.append((wx, wy, sc))
                byaw = (dyaw + (0.0 if (len(blds) == 0 and tier == "landmark") else rng.choice([0.0, 90.0, 180.0, 270.0]))) % 360.0
                blds.append(
                    {
                        "mesh": mkey,
                        "kind": bkind,
                        "x": round(wx, 1),
                        "y": round(wy, 1),
                        "yaw": round(byaw, 1),
                        "scale_cm": round(sc, 1),
                    }
                )

        if len(blds) < target:
            for rr_step in [600.0, 1100.0, 1650.0, 2250.0, 2850.0, 3350.0]:
                if rr_step > dspec["radius"] * 0.96:
                    break
                for ring_try in range(36):
                    if len(blds) >= target:
                        break
                    ang = (2.0 * math.pi * ring_try) / 36.0
                    ox, oy = math.cos(ang) * rr_step, math.sin(ang) * rr_step
                    wx, wy = dx + ox, dy + oy
                    mkey, bkind, sc = _pick_building_spec(dspec, ox, oy, len(blds), rng)
                    if is_building_clear(wx, wy, sc, False, 0.0, polylines, hero_pos, placed):
                        placed.append((wx, wy, sc))
                        blds.append(
                            {
                                "mesh": mkey,
                                "kind": bkind,
                                "x": round(wx, 1),
                                "y": round(wy, 1),
                                "yaw": round((dyaw + rng.choice([0.0, 90.0, 180.0, 270.0])) % 360.0, 1),
                                "scale_cm": round(sc, 1),
                            }
                        )

        districts.append(
            {
                "name": dspec["name"],
                "kind": dspec["kind"],
                "settlement_tier": tier,
                "civilian_density": dspec["civilian_density"],
                "x": round(dx, 1),
                "y": round(dy, 1),
                "radius": round(float(dspec["radius"]), 1),
                "yaw": round(dyaw, 1),
                "sidewalk_loops": make_sidewalk_loops(dx, dy, tier, float(dspec["radius"]), has_water=False),
                "buildings": blds,
                "building_count": len(blds),
            }
        )

    street_props = _populate_street_props(
        map_id="arab_salim",
        has_water=False,
        channel_hw=0.0,
        districts=districts,
        polylines=polylines,
        hero_pos=hero_pos,
        placed_bldgs=placed,
        rng=rng,
        is_levant=True,
    )

    road_spines = [
        {"name": rp["name"], "width_cm": rp["width_uu"], "points": rp["points"]}
        for rp in polylines[:5]
    ]

    return {
        "map_id": "arab_salim",
        "display_name": "Arab Salim (South Lebanon)",
        "lat": 33.4281,
        "lon": 35.5122,
        "archetype": "ArabSalim",
        "terrain_archetype": "ArabSalim",
        "biome": "levant",
        "has_water": False,
        "minimap_asset": "/Game/Maps/Terrain/T_WW3_Minimap_ArabSalim",
        "town_names": [
            "Nabatieh",
            "Habboush",
            "Arab Salim",
            "Jarjoua Ridge",
            "Kfar Remen",
            "Mleeta Overlook",
        ],
        "hero_landmark": "nabi_salim_shrine",
        "hero_landmark_pos": hero_pos,
        "districts": districts,
        "road_spines": road_spines,
        "road_polylines": polylines,
        "street_props": street_props,
    }


def sculpt_arab_salim_terrain(polylines: Sequence[Dict[str, Any]]) -> Dict[str, Any]:
    dem_norm, dem_src = sample_dem_grid(33.4281, 35.5122, 11, 14.0, "ArabSalim")
    dem_sym = 0.65 * dem_norm + 0.35 * dem_norm[:, ::-1]

    xs_1d = np.linspace(-SPAN_X_CM * 0.5, SPAN_X_CM * 0.5, GRID_NX, dtype=np.float32)
    ys_1d = np.linspace(-SPAN_Y_CM * 0.5, SPAN_Y_CM * 0.5, GRID_NY, dtype=np.float32)
    px, py = np.meshgrid(xs_1d, ys_1d)

    north_flank = _smoothstep_np((py - 4600.0) / 13800.0)
    south_flank = _smoothstep_np((-py - 4600.0) / 13800.0)
    ridge_mod_n = 0.78 + 0.22 * np.cos(px / 7200.0)
    ridge_mod_s = 0.78 + 0.22 * np.cos(px / 6800.0 + 0.5)

    z = (
        42.0
        + dem_sym * 145.0
        + (north_flank ** 1.15) * 740.0 * ridge_mod_n
        + (south_flank ** 1.15) * 665.0 * ridge_mod_s
    )

    # Terraced limestone agricultural steps on slopes
    step_h = 72.0
    z_step_phase = (z - 48.0) / step_h
    z_terraced = 48.0 + (np.floor(z_step_phase) + _smoothstep_np((z_step_phase % 1.0 - 0.18) / 0.64)) * step_h
    slope_terrace_mask = _smoothstep_np((np.abs(py) - 3200.0) / 4800.0)
    z = z * (1.0 - 0.42 * slope_terrace_mask) + z_terraced * (0.42 * slope_terrace_mask)

    # Shallow Zahrani valley pass around X = 0 (kept strictly >= +24 cm, dry valley)
    zahrani_d = np.abs(px) / 2250.0
    valley_mask = _smoothstep_np(1.0 - zahrani_d) * _smoothstep_np(1.0 - (np.abs(py) - 11500.0) / 6500.0)
    z = z * (1.0 - 0.85 * valley_mask) + 28.0 * (0.85 * valley_mask)

    # Flat urban terrace pad for Nabatieh at (-6800, -5600) + terraced shelves for every settlement
    settlement_pads = [
        (-6800.0, -5600.0, 4100.0, 92.0, 0.92),  # Nabatieh major urban plateau
        (-6400.0, 2600.0, 2400.0, 76.0, 0.84),   # Habboush transit town
        (2800.0, 2400.0, 2200.0, 112.0, 0.82),   # Arab Salim historic terrace
        (6600.0, 5600.0, 1650.0, 168.0, 0.78),   # Jarjoua Ridge
        (5800.0, -5200.0, 1650.0, 124.0, 0.78),  # Kfar Remen
        (2800.0, 7400.0, 1400.0, 238.0, 0.76),   # Mleeta Overlook
        (-800.0, -1400.0, 1200.0, 44.0, 0.82),   # Zahrani Valley Crossing
        (-1400.0, 3800.0, 1250.0, 138.0, 0.78),  # Maqam Nabi Salim Shrine
    ]
    for sx, sy, sr, sz, blend in settlement_pads:
        sd = np.hypot(px - sx, py - sy)
        sw = _smoothstep_np(1.0 - (sd - sr * 0.58) / (sr * 0.52))
        z = z * (1.0 - sw * blend) + sz * (sw * blend)

    # Symmetric flat command plateaus at (-11000, 0) and (+11000, 0) strictly at Z = +48.0 cm
    d_b0 = np.hypot(px + 11000.0, py)
    d_b1 = np.hypot(px - 11000.0, py)
    base_flat = np.maximum(
        _smoothstep_np(1.0 - (d_b0 - 2600.0) / 1900.0),
        _smoothstep_np(1.0 - (d_b1 - 2600.0) / 1900.0),
    )
    z = z * (1.0 - base_flat) + 48.0 * base_flat

    # Bake Nabatieh urban street grid + South Lebanon highways onto heightfield & asphalt splat
    road_d = np.full_like(px, 1e9)
    for rp in polylines:
        pts = rp["points"]
        hw = float(rp.get("width_uu", 360.0)) * 0.5
        for i in range(len(pts) - 1):
            d = _dist_seg_np(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - hw
            road_d = np.minimum(road_d, d)

    road_w = _smoothstep_np(1.0 - np.maximum(0.0, road_d) / 360.0)
    road_target = np.clip(48.0 + (z - 48.0) * 0.35, 38.0, 220.0)
    z = z * (1.0 - road_w * 0.85) + road_target * (road_w * 0.85)

    z = z * (1.0 - base_flat) + 48.0 * base_flat
    ridge_cap = np.where(py >= 0.0, 920.0, 840.0)
    z = np.clip(z, 24.0, ridge_cap)

    mleeta_peak = _smoothstep_np(1.0 - np.hypot((px - 0.0) / 8500.0, (py - 19500.0) / 3800.0))
    safi_peak = _smoothstep_np(1.0 - np.hypot((px - 0.0) / 8500.0, (py + 19500.0) / 3800.0))
    z = np.where(mleeta_peak > 0.01, np.maximum(z, 48.0 + mleeta_peak * (920.0 - 48.0)), z)
    z = np.where(safi_peak > 0.01, np.maximum(z, 48.0 + safi_peak * (840.0 - 48.0)), z)
    z = z * (1.0 - base_flat) + 48.0 * base_flat

    nabatieh_pad = _smoothstep_np(1.0 - np.hypot(px + 6800.0, py + 5600.0) / 4100.0)
    g_asphalt = np.clip(road_w * 0.94 + base_flat * 0.22 + nabatieh_pad * 0.35, 0.0, 1.0)
    b_valley = np.clip(
        (valley_mask * 0.85 + _smoothstep_np(1.0 - np.abs(py) / 5800.0) * 0.35)
        * (1.0 - road_w * 0.82)
        * (1.0 - base_flat * 0.6),
        0.0,
        1.0,
    )
    a_scree = np.clip(_smoothstep_np((z - 160.0) / 480.0) * 0.90 * (1.0 - road_w * 0.85), 0.0, 1.0)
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
        "has_water": False,
    }


# ------------------------------------------------------------------------------
# Sculpt River Terrains for FuldaGap (donbas), KoreanDMZ (dmziron), AlpineMountain (arctic)
# ------------------------------------------------------------------------------
RIVER_TERRAIN_SPECS: Dict[str, Dict[str, Any]] = {
    "FuldaGap": {
        "lat": 50.62,
        "lon": 9.72,
        "z": 10,
        "bbox_km": 24.0,
        "min_cm": 28.0,
        "max_cm": 360.0,
        "base_z": 36.0,
        "channel_hw": 1550.0,
        "channel_depth": -190.0,
        "meander_amp": 420.0,
        "meander_period": 4600.0,
        "ridge_flank": False,
    },
    "KoreanDMZ": {
        "lat": 38.22,
        "lon": 127.22,
        "z": 10,
        "bbox_km": 22.0,
        "min_cm": 32.0,
        "max_cm": 540.0,
        "base_z": 44.0,
        "channel_hw": 1500.0,
        "channel_depth": -190.0,
        "meander_amp": 360.0,
        "meander_period": 5200.0,
        "ridge_flank": True,
    },
    "AlpineMountain": {
        "lat": 42.55,
        "lon": 44.45,
        "z": 10,
        "bbox_km": 22.0,
        "min_cm": 40.0,
        "max_cm": 650.0,
        "base_z": 52.0,
        "channel_hw": 1550.0,
        "channel_depth": -190.0,
        "meander_amp": 380.0,
        "meander_period": 5000.0,
        "ridge_flank": True,
    },
}


def sculpt_river_archetype_terrain(arch_name: str) -> Dict[str, Any]:
    spec = RIVER_TERRAIN_SPECS[arch_name]
    dem_norm, dem_src = sample_dem_grid(spec["lat"], spec["lon"], spec["z"], spec["bbox_km"], arch_name)

    xs_1d = np.linspace(-SPAN_X_CM * 0.5, SPAN_X_CM * 0.5, GRID_NX, dtype=np.float32)
    ys_1d = np.linspace(-SPAN_Y_CM * 0.5, SPAN_Y_CM * 0.5, GRID_NY, dtype=np.float32)
    px, py = np.meshgrid(xs_1d, ys_1d)

    min_cm = float(spec["min_cm"])
    max_cm = float(spec["max_cm"])
    base_z = float(spec["base_z"])
    ch_hw = float(spec["channel_hw"])
    ch_depth = float(spec["channel_depth"])

    z = min_cm + (dem_norm ** 1.15) * (max_cm - min_cm)

    if spec["ridge_flank"]:
        # Raise outer N/S ridges while keeping a playable central valley & bridge approaches at Y=-4800, 0, +4800
        flank = _smoothstep_np((np.abs(py) - 6400.0) / 8800.0)
        z = np.clip(z * (0.48 + 0.52 * flank) + flank * (max_cm * 0.36), min_cm, max_cm)

    # Flat dry HQ plateaus at (-11000, 0) and (+11000, 0)
    d_b0 = np.hypot(px + 11000.0, py)
    d_b1 = np.hypot(px - 11000.0, py)
    base_flat = np.maximum(
        _smoothstep_np(1.0 - (d_b0 - 2600.0) / 1800.0),
        _smoothstep_np(1.0 - (d_b1 - 2600.0) / 1800.0),
    )
    z = z * (1.0 - base_flat) + base_z * base_flat

    # Carve & grade 3 primary E-W highways aligned directly through bridges at Y = -4800, 0, +4800
    road_pts = [
        [(-26000.0, 0.0), (-11000.0, 0.0), (-2800.0, 0.0), (0.0, 0.0), (2800.0, 0.0), (11000.0, 0.0), (26000.0, 0.0)],
        [(-11000.0, 0.0), (-6400.0, 4400.0), (-2800.0, 4800.0), (0.0, 4800.0), (2800.0, 4800.0), (6400.0, 4400.0), (11000.0, 0.0)],
        [(-11000.0, 0.0), (-6400.0, -4400.0), (-2800.0, -4800.0), (0.0, -4800.0), (2800.0, -4800.0), (6400.0, -4400.0), (11000.0, 0.0)],
    ]
    road_d = np.full_like(px, 1e9)
    for idx, pts in enumerate(road_pts):
        rw = 560.0 if idx == 0 else 440.0
        for i in range(len(pts) - 1):
            d = _dist_seg_np(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1]) - rw * 0.5
            road_d = np.minimum(road_d, d)

    road_w = _smoothstep_np(1.0 - np.maximum(0.0, road_d) / 420.0)
    road_target = np.clip(base_z + (z - base_z) * 0.25, base_z - 6.0, base_z + 90.0)
    z = z * (1.0 - road_w * 0.86) + road_target * (road_w * 0.86)

    # Meandering central river channel (dry HQ pads untouched since |X| < 2100 vs HQ at +-11000)
    meander_x = float(spec["meander_amp"]) * np.sin(py / float(spec["meander_period"]))
    dist_x = np.abs(px - meander_x)
    channel_mask = _smoothstep_np(1.0 - (dist_x - ch_hw * 0.58) / (ch_hw * 0.52))
    shore_mask = _smoothstep_np(1.0 - (dist_x - ch_hw * 0.50) / (ch_hw * 0.90))
    z = z * (1.0 - channel_mask) + ch_depth * channel_mask
    shore_target = np.clip(z, -20.0, base_z + 45.0)
    z = z * (1.0 - (shore_mask - channel_mask) * 0.5) + shore_target * ((shore_mask - channel_mask) * 0.5)
    z = z * (1.0 - base_flat) + base_z * base_flat

    b_wet = np.clip(shore_mask * 0.92 + np.where(z < 12.0, 0.85, 0.0), 0.0, 1.0)
    g_asphalt = np.clip((road_w * 0.92 + base_flat * 0.20) * (1.0 - channel_mask * 0.95), 0.0, 1.0)
    r_dirt = np.clip((0.35 + 0.65 * (1.0 - dem_norm)) * (1.0 - road_w * 0.82) * (1.0 - b_wet * 0.7), 0.0, 1.0)
    a_rubble = np.clip(np.maximum(0.0, (z - (base_z + 110.0)) / max(120.0, max_cm - base_z)) * 0.85, 0.0, 1.0)

    return {
        "z_cm": z.astype(np.float32),
        "r_dirt": r_dirt.astype(np.float32),
        "g_asphalt": g_asphalt.astype(np.float32),
        "b_wet": b_wet.astype(np.float32),
        "a_rubble": a_rubble.astype(np.float32),
        "dem_source": dem_src,
        "has_water": True,
    }


# ------------------------------------------------------------------------------
# 12 Non-Cloned Real-World Map Specs
# ------------------------------------------------------------------------------
def _water_bridge_roads(
    names: Tuple[str, str, str, str, str],
    north_ctrl_w: Tuple[float, float] = (-6400.0, 3400.0),
    north_ctrl_e: Tuple[float, float] = (6400.0, 3400.0),
    south_ctrl_w: Tuple[float, float] = (-6400.0, -3400.0),
    south_ctrl_e: Tuple[float, float] = (6400.0, -3400.0),
) -> List[Dict[str, Any]]:
    """Build 3 primary bridge-aligned E-W highways (Y=-4800, 0, +4800) + smooth N-S perimeter arterials."""
    defs = [
        (names[0], "highway", 640.0, [(-26000.0, 0.0), (-16500.0, 0.0), (-11000.0, 0.0), (-2800.0, 0.0), (0.0, 0.0), (2800.0, 0.0), (11000.0, 0.0), (16500.0, 0.0), (26000.0, 0.0)]),
        (names[1], "arterial", 500.0, [(-11000.0, 0.0), north_ctrl_w, (-2800.0, 4800.0), (0.0, 4800.0), (2800.0, 4800.0), north_ctrl_e, (11000.0, 0.0)]),
        (names[2], "arterial", 500.0, [(-11000.0, 0.0), south_ctrl_w, (-2800.0, -4800.0), (0.0, -4800.0), (2800.0, -4800.0), south_ctrl_e, (11000.0, 0.0)]),
        (names[3], "residential", 340.0, [(-15400.0, -4600.0), (-11600.0, -2400.0), (-10200.0, 0.0), (-11600.0, 2400.0), (-15400.0, 4600.0)]),
        (names[4], "residential", 340.0, [(15400.0, -4600.0), (11600.0, -2400.0), (10200.0, 0.0), (11600.0, 2400.0), (15400.0, 4600.0)]),
        (f"{names[3]} North-South Link", "residential", 320.0, [(-9800.0, -8800.0), (-9800.0, -4800.0), (-9800.0, 0.0), (-9800.0, 4800.0), (-9800.0, 8800.0)]),
        (f"{names[4]} North-South Link", "residential", 320.0, [(9800.0, -8800.0), (9800.0, -4800.0), (9800.0, 0.0), (9800.0, 4800.0), (9800.0, 8800.0)]),
    ]
    out: List[Dict[str, Any]] = []
    for nm, cls, w, ctrl in defs:
        out.append({"name": nm, "class": cls, "width_uu": w, "points": _catmull_rom_chain(ctrl, subs_per_seg=2)})
    return out


def _dry_corridor_roads(
    names: Tuple[str, str, str, str, str],
    mid_n_y: float = 4200.0,
    mid_s_y: float = -4200.0,
) -> List[Dict[str, Any]]:
    defs = [
        (names[0], "highway", 640.0, [(-26000.0, 0.0), (-16500.0, 0.0), (-11000.0, 0.0), (-3200.0, 0.0), (0.0, 0.0), (3200.0, 0.0), (11000.0, 0.0), (16500.0, 0.0), (26000.0, 0.0)]),
        (names[1], "arterial", 480.0, [(-11000.0, 0.0), (-6800.0, mid_n_y), (0.0, mid_n_y + 400.0), (6800.0, mid_n_y), (11000.0, 0.0)]),
        (names[2], "arterial", 480.0, [(-11000.0, 0.0), (-6800.0, mid_s_y), (0.0, mid_s_y - 400.0), (6800.0, mid_s_y), (11000.0, 0.0)]),
        (names[3], "residential", 340.0, [(-15400.0, -4800.0), (-11600.0, -2400.0), (-10200.0, 0.0), (-11600.0, 2400.0), (-15400.0, 4800.0)]),
        (names[4], "residential", 340.0, [(15400.0, -4800.0), (11600.0, -2400.0), (10200.0, 0.0), (11600.0, 2400.0), (15400.0, 4800.0)]),
        (f"{names[3]} Cross Link", "residential", 320.0, [(-9800.0, -8800.0), (-9800.0, 0.0), (-9800.0, 8800.0)]),
        (f"{names[4]} Cross Link", "residential", 320.0, [(9800.0, -8800.0), (9800.0, 0.0), (9800.0, 8800.0)]),
    ]
    out: List[Dict[str, Any]] = []
    for nm, cls, w, ctrl in defs:
        out.append({"name": nm, "class": cls, "width_uu": w, "points": _catmull_rom_chain(ctrl, subs_per_seg=2)})
    return out


MAP_12_CONFIGS: Dict[str, Dict[str, Any]] = {
    "dnipro": {
        "archetype": "DniproUrban",
        "channel_hw": 1750.0,
        "hero_landmark": "azovstal_works",
        "hero_landmark_pos": [-3200.0, -2800.0, 120.0],
        "town_names": ["Dnipro Downtown", "Slobozhanske", "Amur Riverfront", "Stari Kodaky", "Dorohe", "Liubymivka"],
        "roads": _water_bridge_roads(("Central Bridge Ave", "Kaidatskyi Bridge Hwy", "South Dnipro Causeway", "Right Bank Ring", "Left Bank Prospekt")),
        "districts": [
            {"name": "Dnipro Downtown", "kind": "city", "tier": "city", "density": 0.92, "x": -6200.0, "y": 8400.0, "r": 3500.0, "yaw": 0.0, "target": 26,
             "palette": {"landmark": "landmark_tower", "core": ["east_euro_panel_block", "euro_city_block"], "outer": ["euro_suburb_home", "east_euro_panel_block"]}},
            {"name": "Slobozhanske", "kind": "suburb", "tier": "suburb", "density": 0.68, "x": 6400.0, "y": 7800.0, "r": 2400.0, "yaw": 5.0, "target": 14,
             "palette": {"core": ["east_euro_panel_block", "euro_suburb_home"], "outer": ["euro_suburb_home"]}},
            {"name": "Amur Riverfront", "kind": "town", "tier": "town", "density": 0.58, "x": -6600.0, "y": -8000.0, "r": 2100.0, "yaw": -4.0, "target": 11,
             "palette": {"core": ["euro_city_block", "east_euro_panel_block"], "outer": ["industrial_depot", "euro_suburb_home"]}},
            {"name": "Stari Kodaky", "kind": "town", "tier": "town", "density": 0.50, "x": 6600.0, "y": -7600.0, "r": 2000.0, "yaw": 8.0, "target": 10,
             "palette": {"core": ["industrial_depot", "east_euro_panel_block"], "outer": ["euro_suburb_home", "industrial_depot"]}},
            {"name": "Dorohe", "kind": "suburb", "tier": "suburb", "density": 0.62, "x": -15400.0, "y": -4800.0, "r": 2200.0, "yaw": 0.0, "target": 13,
             "palette": {"core": ["euro_suburb_home", "euro_city_block"], "outer": ["euro_suburb_home"]}},
            {"name": "Liubymivka", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": 15400.0, "y": 4600.0, "r": 1500.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Dnipro River Port Terminal", "kind": "landmark", "tier": "landmark", "density": 0.20, "x": -3400.0, "y": 12400.0, "r": 1500.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_port_crane", "support": "industrial_depot", "primary_scale": 1460.0}},
            {"name": "Transfiguration Cathedral", "kind": "landmark", "tier": "landmark", "density": 0.40, "x": 4200.0, "y": -11800.0, "r": 1500.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_cathedral", "support": "euro_city_block", "primary_scale": 1520.0}},
        ],
    },
    "sinai_suez_south": {
        "archetype": "SuezCanal",
        "channel_hw": 1450.0,
        "hero_landmark": "suez_control_tower",
        "hero_landmark_pos": [-2600.0, -2400.0, 180.0],
        "town_names": ["Suez City", "Port Tawfiq", "Adabiya", "Ain Sokhna", "Oyoun Mousa", "Ataka"],
        "roads": _water_bridge_roads(("Ahmed Hamdi Tunnel Hwy", "Suez Corniche North Bridge", "Port Tawfiq South Bridge", "West Canal Corniche", "Sinai Coastal Track")),
        "districts": [
            {"name": "Suez City", "kind": "city", "tier": "city", "density": 0.90, "x": -6200.0, "y": 8400.0, "r": 3500.0, "yaw": 0.0, "target": 25,
             "palette": {"landmark": "landmark_mosque", "core": ["nabatieh_midrise", "nabatieh_souq"], "outer": ["levant_suburb_home", "nabatieh_souq"]}},
            {"name": "Port Tawfiq", "kind": "suburb", "tier": "suburb", "density": 0.65, "x": -6400.0, "y": -8000.0, "r": 2300.0, "yaw": 0.0, "target": 14,
             "palette": {"core": ["nabatieh_midrise", "industrial_depot", "nabatieh_souq"], "outer": ["nabatieh_souq", "levant_suburb_home"]}},
            {"name": "Adabiya Refinery", "kind": "town", "tier": "town", "density": 0.45, "x": -15600.0, "y": -4800.0, "r": 2100.0, "yaw": 0.0, "target": 11,
             "palette": {"core": ["industrial_depot", "nabatieh_midrise"], "outer": ["levant_suburb_home", "industrial_depot"]}},
            {"name": "Ain Sokhna Quay", "kind": "town", "tier": "town", "density": 0.40, "x": -5200.0, "y": -11800.0, "r": 2100.0, "yaw": 0.0, "target": 9,
             "palette": {"landmark": "landmark_port_crane", "core": ["industrial_depot", "nabatieh_souq"], "outer": ["industrial_depot"]}},
            {"name": "Oyoun Mousa", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 6800.0, "y": 7600.0, "r": 1500.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "levant_hamlet_cottage", "lebanese_villa"]}},
            {"name": "Ataka Oasis", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 15400.0, "y": -4600.0, "r": 1500.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage"]}},
            {"name": "Ras Sedr Post", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": 6400.0, "y": -7800.0, "r": 1400.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "industrial_depot"]}},
            {"name": "Suez Port Quay", "kind": "landmark", "tier": "landmark", "density": 0.18, "x": 3800.0, "y": 11600.0, "r": 1400.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_port_crane", "support": "industrial_depot", "primary_scale": 1450.0}},
        ],
    },
    "strait": {
        "archetype": "HormuzStrait",
        "channel_hw": 2050.0,
        "hero_landmark": "oil_refinery_rig",
        "hero_landmark_pos": [200.0, 3200.0, 45.0],
        "town_names": ["Bandar Abbas", "Shahid Rajaee", "Qeshm", "Khamir", "Hormoz", "Larak"],
        "roads": _water_bridge_roads(("Hormuz Strait Causeway", "Bandar Abbas North Bridge", "Qeshm South Causeway", "Gulf Corniche Blvd", "Qeshm Island Track")),
        "districts": [
            {"name": "Bandar Abbas", "kind": "city", "tier": "city", "density": 0.88, "x": -6200.0, "y": 8400.0, "r": 3400.0, "yaw": 0.0, "target": 24,
             "palette": {"landmark": "landmark_mosque", "core": ["nabatieh_midrise", "nabatieh_souq"], "outer": ["levant_suburb_home", "nabatieh_souq"]}},
            {"name": "Shahid Rajaee Port", "kind": "suburb", "tier": "suburb", "density": 0.50, "x": -6000.0, "y": -8000.0, "r": 2300.0, "yaw": 0.0, "target": 13,
             "palette": {"landmark": "landmark_port_crane", "core": ["industrial_depot", "nabatieh_souq"], "outer": ["industrial_depot", "nabatieh_midrise"]}},
            {"name": "Qeshm Town", "kind": "town", "tier": "town", "density": 0.55, "x": 6600.0, "y": -7600.0, "r": 2100.0, "yaw": 0.0, "target": 11,
             "palette": {"landmark": "landmark_mosque", "core": ["nabatieh_souq", "levant_suburb_home"], "outer": ["levant_suburb_home"]}},
            {"name": "Khamir Coast", "kind": "suburb", "tier": "suburb", "density": 0.58, "x": -15600.0, "y": 4600.0, "r": 2000.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["levant_suburb_home", "nabatieh_souq"], "outer": ["levant_suburb_home"]}},
            {"name": "Hormoz Fishing Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": 6400.0, "y": 7600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage"]}},
            {"name": "Larak Island Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 15400.0, "y": -4400.0, "r": 1450.0, "yaw": 0.0, "target": 4,
             "palette": {"core": ["levant_hamlet_cottage"]}},
            {"name": "Portuguese Castle", "kind": "landmark", "tier": "landmark", "density": 0.25, "x": 4000.0, "y": -11600.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "nabatieh_souq", "primary_scale": 1520.0}},
        ],
    },
    "taiwan": {
        "archetype": "TaiwanStrait",
        "channel_hw": 2150.0,
        "hero_landmark": "taipei_tower",
        "hero_landmark_pos": [5200.0, 2400.0, 270.0],
        "town_names": ["Sanchong-Tamsui", "Linkou", "Pingtan", "Bali Port", "Guandu", "Jinshan"],
        "roads": _water_bridge_roads(("Cross-Strait Express Causeway", "Tamsui North Bridge Hwy", "Guandu South Bridge Hwy", "Fujian Coastal Hwy", "West Coast Expressway")),
        "districts": [
            {"name": "Sanchong - Tamsui Metro", "kind": "city", "tier": "city", "density": 0.92, "x": 6400.0, "y": 8600.0, "r": 3500.0, "yaw": 0.0, "target": 25,
             "palette": {"landmark": "landmark_tower", "core": ["east_asia_shophouse", "urban_midrise"], "outer": ["east_asia_shophouse", "urban_midrise"]}},
            {"name": "Linkou Highlands", "kind": "suburb", "tier": "suburb", "density": 0.68, "x": 15400.0, "y": 5400.0, "r": 2300.0, "yaw": 0.0, "target": 14,
             "palette": {"core": ["east_asia_shophouse", "urban_midrise"], "outer": ["east_asia_shophouse"]}},
            {"name": "Pingtan Coast", "kind": "suburb", "tier": "suburb", "density": 0.65, "x": -6400.0, "y": 7800.0, "r": 2300.0, "yaw": 0.0, "target": 13,
             "palette": {"core": ["east_asia_shophouse", "urban_midrise"], "outer": ["east_asia_shophouse"]}},
            {"name": "Bali Port Terminal", "kind": "town", "tier": "town", "density": 0.52, "x": -6000.0, "y": -7800.0, "r": 2100.0, "yaw": 0.0, "target": 11,
             "palette": {"landmark": "landmark_port_crane", "core": ["industrial_depot", "east_asia_shophouse"], "outer": ["industrial_depot"]}},
            {"name": "Guandu Fishing Village", "kind": "hamlet", "tier": "hamlet", "density": 0.30, "x": 6400.0, "y": -7600.0, "r": 1500.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["east_asia_shophouse", "rural_barn_hamlet"]}},
            {"name": "Jinshan Cove", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": -15600.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
            {"name": "Fort San Domingo", "kind": "landmark", "tier": "landmark", "density": 0.30, "x": 4000.0, "y": -11600.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "east_asia_shophouse", "primary_scale": 1500.0}},
        ],
    },
    "suwalki_gap": {
        "archetype": "SuwalkiGap",
        "channel_hw": 0.0,
        "hero_landmark": "fulda_cathedral",
        "hero_landmark_pos": [-3800.0, -4600.0, 135.0],
        "town_names": ["Suwalki", "Marijampole", "Augustow", "Lazdijai", "Sejny", "Punsk"],
        "roads": _dry_corridor_roads(("Via Baltica E67", "DK8 Northern Corridor", "Sejny Forest Highway", "Polish Border Spur", "Lithuanian Ring Road")),
        "districts": [
            {"name": "Suwalki", "kind": "city", "tier": "city", "density": 0.88, "x": -6200.0, "y": 8200.0, "r": 3400.0, "yaw": 0.0, "target": 24,
             "palette": {"landmark": "landmark_cathedral", "core": ["euro_city_block", "east_euro_panel_block"], "outer": ["euro_suburb_home", "euro_city_block"]}},
            {"name": "Marijampole", "kind": "town", "tier": "town", "density": 0.60, "x": 6600.0, "y": -7600.0, "r": 2100.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["euro_city_block", "euro_suburb_home"], "outer": ["euro_suburb_home"]}},
            {"name": "Augustow", "kind": "suburb", "tier": "suburb", "density": 0.62, "x": -15400.0, "y": -4800.0, "r": 2200.0, "yaw": 0.0, "target": 13,
             "palette": {"core": ["euro_suburb_home", "euro_city_block"], "outer": ["euro_suburb_home"]}},
            {"name": "Lazdijai", "kind": "town", "tier": "town", "density": 0.52, "x": 6400.0, "y": 7600.0, "r": 2000.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["euro_city_block", "euro_suburb_home"], "outer": ["euro_suburb_home"]}},
            {"name": "Sejny Farmsteads", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": -400.0, "y": 8000.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Punsk Village", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 15400.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Szypliszki Crossing", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 1200.0, "y": -8000.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet"]}},
            {"name": "Augustow Canal Lock", "kind": "landmark", "tier": "landmark", "density": 0.20, "x": 800.0, "y": -1800.0, "r": 1350.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "industrial_depot", "primary_scale": 1480.0}},
        ],
    },
    "donbas": {
        "archetype": "FuldaGap",
        "channel_hw": 1550.0,
        "hero_landmark": "azovstal_works",
        "hero_landmark_pos": [2800.0, 3200.0, 150.0],
        "town_names": ["Yasynuvata", "Avdiivka", "Makiivka North", "Opytne", "Vesele", "Zemlianky"],
        "roads": _water_bridge_roads(("M04 Steppe Bridge Hwy", "Yasynuvata North Bridge", "Vesele South Bridge", "Avdiivka Mine Link", "Makiivka Rail Spur")),
        "districts": [
            {"name": "Yasynuvata Rail City", "kind": "city", "tier": "city", "density": 0.82, "x": -6200.0, "y": -8200.0, "r": 3300.0, "yaw": 0.0, "target": 22,
             "palette": {"landmark": "landmark_tower", "core": ["east_euro_panel_block", "industrial_depot", "euro_city_block"], "outer": ["euro_suburb_home", "east_euro_panel_block"]}},
            {"name": "Avdiivka Coke & Suburb", "kind": "suburb", "tier": "suburb", "density": 0.50, "x": -6400.0, "y": 7800.0, "r": 2300.0, "yaw": 0.0, "target": 13,
             "palette": {"core": ["east_euro_panel_block", "industrial_depot"], "outer": ["euro_suburb_home", "east_euro_panel_block"]}},
            {"name": "Makiivka North", "kind": "town", "tier": "town", "density": 0.52, "x": 6800.0, "y": 7800.0, "r": 2100.0, "yaw": 0.0, "target": 11,
             "palette": {"core": ["east_euro_panel_block", "euro_suburb_home"], "outer": ["euro_suburb_home"]}},
            {"name": "Opytne", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": -15600.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Vesele", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 6400.0, "y": -7800.0, "r": 1450.0, "yaw": 0.0, "target": 6,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Zemlianky", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": 15400.0, "y": -4400.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet"]}},
            {"name": "Donbas Coking & Coal Works", "kind": "landmark", "tier": "landmark", "density": 0.15, "x": -3800.0, "y": 11800.0, "r": 1500.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_tower", "support": "industrial_depot", "primary_scale": 1480.0}},
        ],
    },
    "dmziron": {
        "archetype": "KoreanDMZ",
        "channel_hw": 1500.0,
        "hero_landmark": "seoul_namsan_tower",
        "hero_landmark_pos": [3400.0, 6800.0, 180.0],
        "town_names": ["Cheorwon", "Yeoncheon", "Daeseong-dong", "Chorwon Ri", "Pyonggang", "Kaesong"],
        "roads": _water_bridge_roads(("Freedom Bridge Highway", "Imjin North Crossing", "Hantan South Crossing", "South Patrol Road", "North Ridge Patrol Rd")),
        "districts": [
            {"name": "Cheorwon Evacuated Town", "kind": "town", "tier": "town", "density": 0.22, "x": -6400.0, "y": 7800.0, "r": 2100.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["east_asia_shophouse", "urban_midrise"], "outer": ["east_asia_shophouse"]}},
            {"name": "Yeoncheon Garrison", "kind": "suburb", "tier": "suburb", "density": 0.35, "x": -15400.0, "y": -4600.0, "r": 2100.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["east_asia_shophouse", "industrial_depot"], "outer": ["east_asia_shophouse"]}},
            {"name": "Daeseong-dong Ri", "kind": "hamlet", "tier": "hamlet", "density": 0.20, "x": -5800.0, "y": -7800.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
            {"name": "Chorwon North Ri", "kind": "hamlet", "tier": "hamlet", "density": 0.18, "x": 7400.0, "y": 7600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
            {"name": "Pyonggang Valley Ri", "kind": "hamlet", "tier": "hamlet", "density": 0.18, "x": 6800.0, "y": -7600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
            {"name": "Kaesong Outpost", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 15400.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 6,
             "palette": {"core": ["east_asia_shophouse", "rural_barn_hamlet"]}},
            {"name": "Iron Triangle Command Bunker", "kind": "landmark", "tier": "landmark", "density": 0.10, "x": 4200.0, "y": -11400.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "industrial_depot", "primary_scale": 1500.0}},
        ],
    },
    "arctic": {
        "archetype": "AlpineMountain",
        "channel_hw": 1550.0,
        "hero_landmark": "kremlin_tower",
        "hero_landmark_pos": [3800.0, 6400.0, 215.0],
        "town_names": ["Murmansk Port", "Severomorsk", "Polyarny", "Pechenga", "Nikel", "Kola Bay"],
        "roads": _water_bridge_roads(("R21 Kola Bridge Hwy", "Murmansk North Fjord Bridge", "Polyarny South Ice Bridge", "West Tundra Track", "Severomorsk Naval Rd")),
        "districts": [
            {"name": "Murmansk Port", "kind": "city", "tier": "city", "density": 0.72, "x": -6200.0, "y": 8200.0, "r": 3200.0, "yaw": 0.0, "target": 20,
             "palette": {"landmark": "landmark_port_crane", "core": ["east_euro_panel_block", "industrial_depot"], "outer": ["east_euro_panel_block"]}},
            {"name": "Severomorsk Naval Town", "kind": "suburb", "tier": "suburb", "density": 0.55, "x": 6600.0, "y": -7800.0, "r": 2300.0, "yaw": 0.0, "target": 13,
             "palette": {"core": ["east_euro_panel_block", "industrial_depot"], "outer": ["east_euro_panel_block"]}},
            {"name": "Polyarny Base", "kind": "town", "tier": "town", "density": 0.40, "x": -6400.0, "y": -7800.0, "r": 2000.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["east_euro_panel_block", "industrial_depot"], "outer": ["industrial_depot"]}},
            {"name": "Pechenga Tundra Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.20, "x": -15600.0, "y": -4400.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Nikel Mining Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": 15400.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_euro_panel_block"]}},
            {"name": "Northern Fleet Radar Bastion", "kind": "landmark", "tier": "landmark", "density": 0.12, "x": -4000.0, "y": -11800.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "industrial_depot", "primary_scale": 1520.0}},
            {"name": "Severomorsk Naval Quay", "kind": "landmark", "tier": "landmark", "density": 0.15, "x": 4200.0, "y": -11600.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_port_crane", "support": "industrial_depot", "primary_scale": 1460.0}},
        ],
    },
    "crimea": {
        "archetype": "CrimeaIsthmus",
        "channel_hw": 1650.0,
        "hero_landmark": "gibraltar_bastion",
        "hero_landmark_pos": [4800.0, -6800.0, 165.0],
        "town_names": ["Sevastopol", "Simferopol", "Kerch Port", "Dzhankoi", "Perekop", "Armiansk"],
        "roads": _water_bridge_roads(("Tavrida Strait Causeway", "Chongar North Bridge Hwy", "Sivash South Causeway", "West Coast Highway", "Crimea Steppe Corridor")),
        "districts": [
            {"name": "Sevastopol", "kind": "city", "tier": "city", "density": 0.86, "x": -6200.0, "y": -8200.0, "r": 3300.0, "yaw": 0.0, "target": 23,
             "palette": {"landmark": "landmark_cathedral", "core": ["east_euro_panel_block", "euro_city_block"], "outer": ["euro_city_block", "euro_suburb_home"]}},
            {"name": "Simferopol", "kind": "city", "tier": "city", "density": 0.85, "x": 6400.0, "y": 8200.0, "r": 3200.0, "yaw": 0.0, "target": 22,
             "palette": {"landmark": "landmark_tower", "core": ["east_euro_panel_block", "euro_city_block"], "outer": ["euro_suburb_home", "euro_city_block"]}},
            {"name": "Kerch Port", "kind": "suburb", "tier": "suburb", "density": 0.58, "x": -6400.0, "y": 7800.0, "r": 2200.0, "yaw": 0.0, "target": 12,
             "palette": {"landmark": "landmark_port_crane", "core": ["east_euro_panel_block", "industrial_depot"], "outer": ["euro_suburb_home"]}},
            {"name": "Dzhankoi Rail Town", "kind": "town", "tier": "town", "density": 0.48, "x": 15400.0, "y": -4600.0, "r": 2000.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["east_euro_panel_block", "euro_suburb_home"], "outer": ["euro_suburb_home"]}},
            {"name": "Perekop Steppe Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": -15600.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
            {"name": "Armiansk Outpost", "kind": "hamlet", "tier": "hamlet", "density": 0.25, "x": 6600.0, "y": -11200.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "euro_suburb_home"]}},
        ],
    },
    "panama_canal": {
        "archetype": "PanamaLocks",
        "channel_hw": 1550.0,
        "hero_landmark": "miraflores_locks",
        "hero_landmark_pos": [3200.0, 2600.0, 90.0],
        "town_names": ["Panama City", "Balboa Port", "Diablo Heights", "Pedro Miguel", "Santa Elena", "Cocoli"],
        "roads": _water_bridge_roads(("Bridge of the Americas Hwy", "Centennial North Bridge", "Miraflores South Causeway", "Gaillard Cut Rd", "Avenida Balboa")),
        "districts": [
            {"name": "Punta Pacifica - Panama City", "kind": "city", "tier": "city", "density": 0.90, "x": 6400.0, "y": 8400.0, "r": 3400.0, "yaw": 0.0, "target": 24,
             "palette": {"landmark": "landmark_tower", "core": ["urban_midrise", "east_asia_shophouse"], "outer": ["east_asia_shophouse", "urban_midrise"]}},
            {"name": "Balboa Port", "kind": "suburb", "tier": "suburb", "density": 0.55, "x": -6200.0, "y": -7800.0, "r": 2300.0, "yaw": 0.0, "target": 13,
             "palette": {"landmark": "landmark_port_crane", "core": ["industrial_depot", "urban_midrise"], "outer": ["industrial_depot"]}},
            {"name": "Diablo Heights", "kind": "suburb", "tier": "suburb", "density": 0.62, "x": -6400.0, "y": 7800.0, "r": 2200.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["east_asia_shophouse", "urban_midrise"], "outer": ["east_asia_shophouse"]}},
            {"name": "Pedro Miguel", "kind": "town", "tier": "town", "density": 0.50, "x": 6600.0, "y": -7800.0, "r": 2000.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["east_asia_shophouse", "industrial_depot"], "outer": ["east_asia_shophouse"]}},
            {"name": "Santa Elena Hamlet", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": -15600.0, "y": 4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
            {"name": "Cocoli Village", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": 15400.0, "y": -4600.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["rural_barn_hamlet", "east_asia_shophouse"]}},
        ],
    },
    "gibraltar": {
        "archetype": "GibraltarRock",
        "channel_hw": 1950.0,
        "hero_landmark": "gibraltar_bastion",
        "hero_landmark_pos": [5200.0, 6200.0, 210.0],
        "town_names": ["La Linea", "Campamento Port", "Catalan Bay", "Punta Carnero", "Europa Point", "Casemates"],
        "roads": _water_bridge_roads(("Winston Churchill Strait Causeway", "Bay of Gibraltar North Bridge", "Europa Strait South Bridge", "Algeciras Promenade", "Queensway Harbor Rd")),
        "districts": [
            {"name": "La Linea - El Rinconcillo", "kind": "city", "tier": "city", "density": 0.88, "x": -6200.0, "y": 8200.0, "r": 3200.0, "yaw": 0.0, "target": 22,
             "palette": {"landmark": "landmark_cathedral", "core": ["euro_city_block", "levant_suburb_home"], "outer": ["levant_suburb_home", "euro_suburb_home"]}},
            {"name": "Campamento Port", "kind": "suburb", "tier": "suburb", "density": 0.55, "x": -6000.0, "y": -7800.0, "r": 2200.0, "yaw": 0.0, "target": 13,
             "palette": {"landmark": "landmark_port_crane", "core": ["industrial_depot", "euro_city_block"], "outer": ["euro_city_block"]}},
            {"name": "Catalan Bay", "kind": "town", "tier": "town", "density": 0.55, "x": 6600.0, "y": -7600.0, "r": 2000.0, "yaw": 0.0, "target": 10,
             "palette": {"core": ["levant_suburb_home", "euro_city_block"], "outer": ["levant_suburb_home"]}},
            {"name": "Punta Carnero", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": -15600.0, "y": -4400.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "euro_suburb_home"]}},
            {"name": "Europa Point", "kind": "hamlet", "tier": "hamlet", "density": 0.28, "x": 15400.0, "y": -4200.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "euro_city_block"]}},
            {"name": "Casemates Square", "kind": "landmark", "tier": "landmark", "density": 0.45, "x": 4000.0, "y": -11600.0, "r": 1450.0, "yaw": 0.0, "target": 3,
             "palette": {"primary": "landmark_fortress", "support": "euro_city_block", "primary_scale": 1500.0}},
        ],
    },
    "khyber": {
        "archetype": "SalangPass",
        "channel_hw": 0.0,
        "hero_landmark": "alpine_bunker_fort",
        "hero_landmark_pos": [-3400.0, -4400.0, 145.0],
        "town_names": ["Landi Kotal", "Torkham", "Jamrud", "Ali Masjid", "Michni Post", "Shagai Fort"],
        "roads": _dry_corridor_roads(("Khyber Pass Highway AH1", "Landi Kotal Switchback", "Ali Masjid Gorge Track", "Torkham Border Spur", "Jamrud Ridge Approach")),
        "districts": [
            {"name": "Landi Kotal Bazaar", "kind": "city", "tier": "city", "density": 0.78, "x": 5400.0, "y": 7800.0, "r": 3000.0, "yaw": 0.0, "target": 18,
             "palette": {"landmark": "landmark_mosque", "core": ["nabatieh_souq", "levant_hamlet_cottage"], "outer": ["levant_suburb_home", "levant_hamlet_cottage"]}},
            {"name": "Torkham Border Town", "kind": "town", "tier": "town", "density": 0.65, "x": -6400.0, "y": 7800.0, "r": 2200.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["nabatieh_souq", "industrial_depot"], "outer": ["levant_hamlet_cottage"]}},
            {"name": "Jamrud", "kind": "suburb", "tier": "suburb", "density": 0.58, "x": 15400.0, "y": -4400.0, "r": 2100.0, "yaw": 0.0, "target": 12,
             "palette": {"core": ["levant_suburb_home", "nabatieh_souq"], "outer": ["levant_hamlet_cottage"]}},
            {"name": "Ali Masjid", "kind": "hamlet", "tier": "hamlet", "density": 0.24, "x": 600.0, "y": -7800.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "levant_hamlet_cottage", "landmark_fortress"]}},
            {"name": "Michni Post", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": -15400.0, "y": -4200.0, "r": 1450.0, "yaw": 0.0, "target": 4,
             "palette": {"core": ["levant_hamlet_cottage"]}},
            {"name": "Shagai Ridge", "kind": "hamlet", "tier": "hamlet", "density": 0.22, "x": 6400.0, "y": -7800.0, "r": 1450.0, "yaw": 0.0, "target": 5,
             "palette": {"core": ["levant_hamlet_cottage", "landmark_fortress"]}},
        ],
    },
}


def upgrade_map_12_osm(map_id: str, cfg: Dict[str, Any]) -> Dict[str, Any]:
    path = MAPS_DIR / f"{map_id}_osm.json"
    existing = json.loads(path.read_text(encoding="utf-8")) if path.is_file() else {}
    has_water = bool(existing.get("has_water", cfg["channel_hw"] > 0.0))
    channel_hw = float(cfg["channel_hw"])
    hero_pos = list(cfg["hero_landmark_pos"])
    polylines = cfg["roads"]
    rng = random.Random(int(hashlib.sha256(f"wave7::{map_id}".encode("utf-8")).hexdigest()[:16], 16))

    placed: List[Tuple[float, float, float]] = []
    districts: List[Dict[str, Any]] = []

    for dspec in cfg["districts"]:
        dx, dy = float(dspec["x"]), float(dspec["y"])
        dyaw = float(dspec["yaw"])
        tier = dspec["tier"]
        target = int(dspec["target"])
        d_shim = {
            "settlement_tier": tier,
            "palette": dspec["palette"],
        }
        cands = generate_candidate_offsets(tier, rng)
        rad_y = math.radians(dyaw)
        cos_y, sin_y = math.cos(rad_y), math.sin(rad_y)

        blds: List[Dict[str, Any]] = []
        for ox, oy, _, _ in cands:
            if len(blds) >= target:
                break
            wx = dx + ox * cos_y - oy * sin_y
            wy = dy + ox * sin_y + oy * cos_y
            mkey, bkind, sc = _pick_building_spec(d_shim, ox, oy, len(blds), rng)
            if is_building_clear(wx, wy, sc, has_water, channel_hw, polylines, hero_pos, placed):
                placed.append((wx, wy, sc))
                byaw = (dyaw + (0.0 if (len(blds) == 0 and tier == "landmark") else rng.choice([0.0, 90.0, 180.0, 270.0]))) % 360.0
                blds.append(
                    {
                        "mesh": mkey,
                        "kind": bkind,
                        "x": round(wx, 1),
                        "y": round(wy, 1),
                        "yaw": round(byaw, 1),
                        "scale_cm": round(sc, 1),
                    }
                )

        if len(blds) < target:
            for rr_step in [600.0, 1100.0, 1650.0, 2250.0, 2850.0, 3350.0]:
                if rr_step > dspec["r"] * 0.98:
                    break
                for ring_try in range(36):
                    if len(blds) >= target:
                        break
                    ang = (2.0 * math.pi * ring_try) / 36.0
                    ox, oy = math.cos(ang) * rr_step, math.sin(ang) * rr_step
                    wx, wy = dx + ox, dy + oy
                    mkey, bkind, sc = _pick_building_spec(d_shim, ox, oy, len(blds), rng)
                    if is_building_clear(wx, wy, sc, has_water, channel_hw, polylines, hero_pos, placed):
                        placed.append((wx, wy, sc))
                        blds.append(
                            {
                                "mesh": mkey,
                                "kind": bkind,
                                "x": round(wx, 1),
                                "y": round(wy, 1),
                                "yaw": round((dyaw + rng.choice([0.0, 90.0, 180.0, 270.0])) % 360.0, 1),
                                "scale_cm": round(sc, 1),
                            }
                        )

        districts.append(
            {
                "name": dspec["name"],
                "kind": dspec["kind"],
                "settlement_tier": tier,
                "civilian_density": dspec["density"],
                "x": round(dx, 1),
                "y": round(dy, 1),
                "radius": round(float(dspec["r"]), 1),
                "yaw": round(dyaw, 1),
                "sidewalk_loops": make_sidewalk_loops(dx, dy, tier, float(dspec["r"]), has_water=has_water),
                "buildings": blds,
                "building_count": len(blds),
            }
        )

    street_props = _populate_street_props(
        map_id=map_id,
        has_water=has_water,
        channel_hw=channel_hw,
        districts=districts,
        polylines=polylines,
        hero_pos=hero_pos,
        placed_bldgs=placed,
        rng=rng,
        is_levant=(map_id in ("sinai_suez_south", "strait", "khyber")),
    )

    road_spines = [
        {"name": rp["name"], "width_cm": rp["width_uu"], "points": rp["points"]}
        for rp in polylines
    ]

    out = {
        "map_id": map_id,
        "display_name": existing.get("display_name", map_id),
        "lat": existing.get("lat", 0.0),
        "lon": existing.get("lon", 0.0),
        "archetype": cfg["archetype"],
        "terrain_archetype": cfg["archetype"],
        "biome": existing.get("biome", "temperate"),
        "has_water": has_water,
        "minimap_asset": existing.get("minimap_asset", f"/Game/UI/Minimap/T_Minimap_{map_id}"),
        "town_names": list(cfg["town_names"]),
        "hero_landmark": cfg["hero_landmark"],
        "hero_landmark_pos": hero_pos,
        "districts": districts,
        "road_spines": road_spines,
        "road_polylines": polylines,
        "street_props": street_props,
    }
    path.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return out


# ------------------------------------------------------------------------------
# High-Detail 1024x1024 Minimap Renderer
# ------------------------------------------------------------------------------
MINIMAP_PALETTES: Dict[str, Tuple[Tuple[float, float, float], Tuple[float, float, float], Tuple[float, float, float]]] = {
    "levant": ((138.0, 128.0, 90.0), (164.0, 146.0, 114.0), (182.0, 172.0, 154.0)),
    "steppe_river": ((104.0, 116.0, 72.0), (126.0, 122.0, 84.0), (138.0, 130.0, 110.0)),
    "fortified_valley": ((88.0, 114.0, 70.0), (112.0, 116.0, 86.0), (144.0, 142.0, 132.0)),
    "arctic_tundra": ((152.0, 162.0, 170.0), (186.0, 194.0, 202.0), (214.0, 220.0, 226.0)),
}


def render_minimap_1024(osm_spec: Dict[str, Any], field: Dict[str, Any], out_path: Path) -> dict:
    sz = MINIMAP_SIZE
    z_grid = field["z_cm"]
    has_water = bool(osm_spec.get("has_water", False))
    biome = osm_spec.get("biome", "levant")
    low_c, mid_c, high_c = MINIMAP_PALETTES.get(biome, MINIMAP_PALETTES["levant"])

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

    elev01 = np.clip((z - 25.0) / 520.0, 0.0, 1.0)
    t_lo = np.clip(elev01 * 2.0, 0.0, 1.0)
    t_hi = np.clip((elev01 - 0.5) * 2.0, 0.0, 1.0)
    cr = np.where(elev01 < 0.5, low_c[0] * (1 - t_lo) + mid_c[0] * t_lo, mid_c[0] * (1 - t_hi) + high_c[0] * t_hi)
    cg = np.where(elev01 < 0.5, low_c[1] * (1 - t_lo) + mid_c[1] * t_lo, mid_c[1] * (1 - t_hi) + high_c[1] * t_hi)
    cb = np.where(elev01 < 0.5, low_c[2] * (1 - t_lo) + mid_c[2] * t_lo, mid_c[2] * (1 - t_hi) + high_c[2] * t_hi)

    contour = (np.abs((z % 45.0) - 22.5) > 20.8) & (z > 15.0)
    shade = np.where(contour, shade * 0.87, shade)

    # Urban plaza/pad subtle concrete tint under city districts
    for dist in osm_spec["districts"]:
        if dist.get("settlement_tier") == "city":
            d_city = np.hypot(mx - float(dist["x"]), my - float(dist["y"]))
            pad_w = np.clip(1.0 - np.maximum(0.0, d_city - float(dist["radius"]) * 0.72) / 700.0, 0.0, 1.0)
            cr = cr * (1.0 - pad_w * 0.35) + 148.0 * (pad_w * 0.35)
            cg = cg * (1.0 - pad_w * 0.35) + 142.0 * (pad_w * 0.35)
            cb = cb * (1.0 - pad_w * 0.35) + 132.0 * (pad_w * 0.35)

    # Bathymetric river water on water maps
    if has_water:
        water_mask = z < 4.0
        shallow = np.clip((4.0 - z) / 140.0, 0.0, 1.0)
        if biome == "arctic_tundra":
            wr = 74.0 * (1 - shallow) + 38.0 * shallow
            wg = 114.0 * (1 - shallow) + 74.0 * shallow
            wb = 142.0 * (1 - shallow) + 112.0 * shallow
        else:
            wr = 52.0 * (1 - shallow) + 22.0 * shallow
            wg = 108.0 * (1 - shallow) + 64.0 * shallow
            wb = 136.0 * (1 - shallow) + 104.0 * shallow
        cr = np.where(water_mask, wr, cr)
        cg = np.where(water_mask, wg, cg)
        cb = np.where(water_mask, wb, cb)
        shade = np.where(water_mask, 0.92, shade)

    # Road polylines (including bridges over water at Y=-4800, 0, +4800)
    road_dist = np.full_like(mx, 1e9)
    main_dist = np.full_like(mx, 1e9)
    for idx, rp in enumerate(osm_spec["road_polylines"]):
        pts = rp["points"]
        hw = float(rp.get("width_uu", rp.get("width_cm", 360.0))) * 0.48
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

    # HQ Base Pads
    b0 = (np.abs(mx + 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    b1 = (np.abs(mx - 11000.0) < 1100.0) & (np.abs(my) < 850.0)
    cr = np.where(b0 | b1, 102.0, cr)
    cg = np.where(b0 | b1, 100.0, cg)
    cb = np.where(b0 | b1, 96.0, cb)

    # Street trees & plazas
    px_per_cm = sz / MINIMAP_EXTENT_CM
    for sp in osm_spec.get("street_props", []):
        if sp["prop"] == "street_tree":
            tx, ty = float(sp["x"]), float(sp["y"])
            ix_min = max(0, int((tx - 240.0 + half) * px_per_cm))
            ix_max = min(sz, int((tx + 240.0 + half) * px_per_cm) + 1)
            iy_min = max(0, int((ty - 240.0 + half) * px_per_cm))
            iy_max = min(sz, int((ty + 240.0 + half) * px_per_cm) + 1)
            if ix_max > ix_min and iy_max > iy_min:
                sub_x = mx[iy_min:iy_max, ix_min:ix_max]
                sub_y = my[iy_min:iy_max, ix_min:ix_max]
                tmask = np.hypot(sub_x - tx, sub_y - ty) < 190.0
                cr[iy_min:iy_max, ix_min:ix_max] = np.where(tmask, 82.0, cr[iy_min:iy_max, ix_min:ix_max])
                cg[iy_min:iy_max, ix_min:ix_max] = np.where(tmask, 108.0, cg[iy_min:iy_max, ix_min:ix_max])
                cb[iy_min:iy_max, ix_min:ix_max] = np.where(tmask, 64.0, cb[iy_min:iy_max, ix_min:ix_max])
        elif sp["prop"] == "town_fountain_plaza":
            fx_p, fy_p = float(sp["x"]), float(sp["y"])
            pmask = np.hypot(mx - fx_p, my - fy_p) < 340.0
            fmask = np.hypot(mx - fx_p, my - fy_p) < 150.0
            cr = np.where(pmask, 186.0, cr)
            cg = np.where(pmask, 178.0, cg)
            cb = np.where(pmask, 162.0, cb)
            cr = np.where(fmask, 78.0, cr)
            cg = np.where(fmask, 148.0, cg)
            cb = np.where(fmask, 172.0, cb)

    # Buildings with drop shadows and roof colors by architectural role
    for dist in osm_spec["districts"]:
        for b in dist["buildings"]:
            bx, by, sc = float(b["x"]), float(b["y"]), float(b["scale_cm"])
            mname = b["mesh"]
            is_lm = mname.startswith("landmark_") or mname in ("arab_salim_mosque", "mleeta_lookout", "nabi_salim_shrine")
            half_b = max(175.0, sc * 0.34)
            ix_min = max(0, int((bx - half_b + half) * px_per_cm) - 2)
            ix_max = min(sz, int((bx + half_b + half) * px_per_cm) + 3)
            iy_min = max(0, int((by - half_b + half) * px_per_cm) - 2)
            iy_max = min(sz, int((by + half_b + half) * px_per_cm) + 3)
            if ix_max <= ix_min or iy_max <= iy_min:
                continue
            sub_x = mx[iy_min:iy_max, ix_min:ix_max]
            sub_y = my[iy_min:iy_max, ix_min:ix_max]
            shadow = (np.abs(sub_x - (bx + 90.0)) < half_b) & (np.abs(sub_y - (by + 90.0)) < half_b)
            roof = (np.abs(sub_x - bx) < half_b) & (np.abs(sub_y - by) < half_b)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cr[iy_min:iy_max, ix_min:ix_max] * 0.45, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cg[iy_min:iy_max, ix_min:ix_max] * 0.45, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(shadow, cb[iy_min:iy_max, ix_min:ix_max] * 0.45, cb[iy_min:iy_max, ix_min:ix_max])
            if is_lm:
                rc, gc, bc = (196.0, 152.0, 88.0)
            elif "midrise" in mname or "panel_block" in mname or "city_block" in mname:
                rc, gc, bc = (146.0, 142.0, 136.0)
            elif "souq" in mname or "shophouse" in mname:
                rc, gc, bc = (176.0, 148.0, 118.0)
            else:
                rc, gc, bc = (168.0, 158.0, 142.0)
            cr[iy_min:iy_max, ix_min:ix_max] = np.where(roof, rc, cr[iy_min:iy_max, ix_min:ix_max])
            cg[iy_min:iy_max, ix_min:ix_max] = np.where(roof, gc, cg[iy_min:iy_max, ix_min:ix_max])
            cb[iy_min:iy_max, ix_min:ix_max] = np.where(roof, bc, cb[iy_min:iy_max, ix_min:ix_max])

    # Hero landmark gold pin
    hx, hy = float(osm_spec["hero_landmark_pos"][0]), float(osm_spec["hero_landmark_pos"][1])
    hero_mask = np.hypot(mx - hx, my - hy) < 380.0
    cr = np.where(hero_mask, 214.0, cr)
    cg = np.where(hero_mask, 170.0, cg)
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
# Validation & Manifest Builder
# ------------------------------------------------------------------------------
def validate_osm_map(data: Dict[str, Any], channel_hw: float) -> List[str]:
    errs: List[str] = []
    mid = data["map_id"]
    has_water = bool(data["has_water"])
    for d in data["districts"]:
        if d.get("settlement_tier") not in ("city", "suburb", "town", "hamlet", "landmark"):
            errs.append(f"{mid}:{d['name']} invalid settlement_tier={d.get('settlement_tier')}")
        dens = d.get("civilian_density")
        if not isinstance(dens, (int, float)) or not (0.0 <= dens <= 1.0):
            errs.append(f"{mid}:{d['name']} invalid civilian_density={dens}")
        if not d.get("sidewalk_loops"):
            errs.append(f"{mid}:{d['name']} missing sidewalk_loops")
        for b in d["buildings"]:
            bx, by = float(b["x"]), float(b["y"])
            if math.hypot(bx + 11000.0, by) < 2600.0 or math.hypot(bx - 11000.0, by) < 2600.0:
                errs.append(f"{mid}: building inside HQ pad ({bx},{by})")
            if has_water:
                if abs(bx) < channel_hw + 350.0:
                    errs.append(f"{mid}: building in water ({bx},{by})")
                if abs(bx) < 2600.0 and any(abs(by - by0) < 900.0 for by0 in BRIDGE_YS):
                    errs.append(f"{mid}: building in bridge corridor ({bx},{by})")
    if has_water:
        # Verify at least 3 road polylines pass cleanly across (0, -4800), (0, 0), (0, +4800)
        for by0 in BRIDGE_YS:
            ok_bridge = any(
                _dist_poly(0.0, by0, rp["points"]) < 80.0
                for rp in data.get("road_polylines", [])
            )
            if not ok_bridge:
                errs.append(f"{mid}: no road polyline routed through bridge (0, {by0})")
    return errs


def main() -> int:
    OUT_WAVE7_MAPS.mkdir(parents=True, exist_ok=True)
    has_bpy = False
    try:
        import bpy  # noqa: F401
        has_bpy = True
    except Exception:
        has_bpy = False

    if not has_bpy:
        raise RuntimeError("Run build_wave7_maps.py via Blender 5.3 (--background --python) so GLBs export cleanly.")

    # 1. Build South Lebanon (arab_salim_osm.json + SM_WW3_Terrain_ArabSalim.glb + T_WW3_Minimap_ArabSalim.png)
    arab_polylines = _build_arab_salim_polylines()
    arab_osm = build_arab_salim_osm(arab_polylines)
    arab_osm_path = MAPS_DIR / "arab_salim_osm.json"
    arab_osm_path.write_text(json.dumps(arab_osm, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    arab_field = sculpt_arab_salim_terrain(arab_polylines)
    arab_glb_rep = export_terrain_glb_blender("SM_WW3_Terrain_ArabSalim", arab_field, OUT_WAVE7_MAPS / "SM_WW3_Terrain_ArabSalim.glb")
    arab_mm_rep = render_minimap_1024(arab_osm, arab_field, OUT_WAVE7_MAPS / "T_WW3_Minimap_ArabSalim.png")
    print("[ArabSalim]", json.dumps(arab_glb_rep), json.dumps(arab_mm_rep))

    # 2. Upgrade all 12 other WW3_Main *_osm.json maps
    all_maps_data: Dict[str, Dict[str, Any]] = {"arab_salim": arab_osm}
    for mid, cfg in MAP_12_CONFIGS.items():
        all_maps_data[mid] = upgrade_map_12_osm(mid, cfg)

    # 3. Sculpt & export the 3 missing river DEM terrains + minimaps (FuldaGap/donbas, KoreanDMZ/dmziron, AlpineMountain/arctic)
    river_exports: List[Tuple[str, str]] = [
        ("FuldaGap", "donbas"),
        ("KoreanDMZ", "dmziron"),
        ("AlpineMountain", "arctic"),
    ]
    rebuilt_dems: Dict[str, Any] = {"ArabSalim": {"glb": arab_glb_rep, "minimap": arab_mm_rep}}
    for arch_name, rep_mid in river_exports:
        field = sculpt_river_archetype_terrain(arch_name)
        glb_rep = export_terrain_glb_blender(f"SM_WW3_Terrain_{arch_name}", field, OUT_WAVE7_MAPS / f"SM_WW3_Terrain_{arch_name}.glb")
        mm_rep = render_minimap_1024(all_maps_data[rep_mid], field, OUT_WAVE7_MAPS / f"T_WW3_Minimap_{arch_name}.png")
        rebuilt_dems[arch_name] = {"glb": glb_rep, "minimap": mm_rep, "representative_map": rep_mid}
        print(f"[{arch_name}]", json.dumps(glb_rep), json.dumps(mm_rep))

    # 4. Validate all 13 maps & write wave7_maps_manifest.json
    violations: List[str] = []
    map_summaries: Dict[str, Any] = {}
    for mid, data in all_maps_data.items():
        ch_hw = 0.0 if mid == "arab_salim" else float(MAP_12_CONFIGS[mid]["channel_hw"])
        violations.extend(validate_osm_map(data, ch_hw))
        tier_counts: Counter[str] = Counter()
        tier_buildings: Counter[str] = Counter()
        district_breakdown: List[Dict[str, Any]] = []
        for d in data["districts"]:
            tier = d["settlement_tier"]
            cnt = len(d["buildings"])
            tier_counts[tier] += 1
            tier_buildings[tier] += cnt
            district_breakdown.append(
                {
                    "name": d["name"],
                    "tier": tier,
                    "x": d["x"],
                    "y": d["y"],
                    "buildings": cnt,
                    "civilian_density": d["civilian_density"],
                }
            )
        map_summaries[mid] = {
            "archetype": data["archetype"],
            "has_water": data["has_water"],
            "total_districts": len(data["districts"]),
            "total_buildings": sum(tier_buildings.values()),
            "total_road_polylines": len(data["road_polylines"]),
            "total_street_props": len(data["street_props"]),
            "parked_sedans": sum(1 for p in data["street_props"] if p["prop"] == "parked_sedan"),
            "tier_district_counts": dict(tier_counts),
            "tier_building_counts": dict(tier_buildings),
            "districts": district_breakdown,
        }

    if violations:
        raise RuntimeError(f"Validation failed with {len(violations)} errors: {violations[:10]}")

    manifest = {
        "wave": "Wave7_TrackA4",
        "rebuilt_dems": rebuilt_dems,
        "maps_count": len(map_summaries),
        "maps": map_summaries,
    }
    manifest_path = OUT_WAVE7_MAPS / "wave7_maps_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"[Wave7 Maps] Success! Exported 4 DEMs + 4 minimaps + 13 *_osm.json + {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
