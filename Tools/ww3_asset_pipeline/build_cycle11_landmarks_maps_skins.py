#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 11 Global Hero Landmarks, 6 New World Maps (144 Total!) & 2K Environment/Monument Skins
=================================================================================================================
Unified, idempotent builder for Cycle 11 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, metric box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle11_Landmarks\\:
       - SM_WW3_Hero_TajMahal.glb     (~46m x 46m x 40m | Mat_Hero_Marble, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_GoldenTemple.glb (~30m x 26m x 30m | Mat_Hero_Imperial, Mat_Hero_Limestone, Mat_Hero_Concrete)
       - SM_WW3_Hero_ArcTriomphe.glb  (~34m x 18m x 36m | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_StBasilsDome.glb (~32m x 32m x 42m | Mat_Hero_Imperial, Mat_Hero_Marble, Mat_Hero_Concrete)
  2. Add 6 New Real-World Global Maps (100 -> 106 canonical / 138 -> 144 total OSM maps & minimaps):
       - Content/Data/ww3_spec_manifest.json (preserving all existing 100 maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (138 -> 144 OSM maps, full Cycle-3/10-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs, 144 total)
  3. 4 Crisp 2048x2048 PBR Environment & Monument Skin Sets (12 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle11_Skins2K\\:
       - Env_Urban_Stucco_Brick
       - Env_Foliage_Pine_Needles
       - Env_Hesco_Sandbag_Canvas
       - Hero_White_Marble_Dome

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle11_landmarks_maps_skins.py -- --only all
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from collections import Counter
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Sequence, Tuple

import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import build_cycle6_landmarks_maps_skins as c6  # noqa: E402
import build_cycle9_landmarks_maps_skins as c9  # noqa: E402
import build_cycle10_landmarks_maps_skins as c10  # noqa: E402
import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle11_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle11_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

SKIN_SIZE = 2048

# Register Agra ivory-white marble and ensure imperial vermilion/gold palette entries exist
c6.HERO_MAT_PALETTE["Mat_Hero_Marble"] = ((0.88, 0.85, 0.79, 1.0), 0.02, 0.36, 0.56)
c6.HERO_MAT_PALETTE["Mat_Hero_Imperial"] = ((0.64, 0.14, 0.10, 1.0), 0.18, 0.42, 0.56)


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 11 Hero Landmarks, 6 Global Maps & 4 2K Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

class Cycle11HeroBuilder(c10.Cycle10HeroBuilder):
    """Extends Cycle 10 HeroBuilder with bulbous onion domes, pagoda roofs, tented spires, and coffered vaults."""

    def onion_dome(
        self,
        cx: float,
        cy: float,
        z_base: float,
        r_eq: float,
        h: float,
        segs: int = 18,
        rings: int = 10,
        neck_pinch: float = 0.84,
        rib_mat: Optional[int] = None,
        rib_count: int = 0,
        rib_twist_deg: float = 0.0,
        mat: int = 0,
        smooth: bool = True,
    ) -> None:
        """Build a closed bulbous Mughal / Russian onion dome resting at z_base and peaking at z_base + h."""
        ring_verts: List[List[Any]] = []
        ring_radii: List[float] = []
        ring_zs: List[float] = []

        for r_i in range(rings):
            t = r_i / float(rings)  # 0 at base collar -> <1 near tip
            if t < 0.28:
                # Swell outward from pinched collar to full onion belly
                s = t / 0.28
                rad = r_eq * (neck_pinch + (1.0 - neck_pinch) * math.sin(s * math.pi * 0.5))
            else:
                # Sweeping ogee taper toward pointed tip
                s = (t - 0.28) / 0.72
                rad = r_eq * (math.cos(s * math.pi * 0.5) ** 0.82) * (1.0 - 0.12 * (s ** 2))
            z = z_base + h * (t ** 0.94)
            ring_radii.append(max(4.0, rad))
            ring_zs.append(z)
            row = []
            for s_i in range(segs):
                ang = 2.0 * math.pi * (s_i / float(segs))
                row.append(self.bm.verts.new((cx + rad * math.cos(ang), cy + rad * math.sin(ang), z)))
            ring_verts.append(row)

        apex = self.bm.verts.new((cx, cy, z_base + h))
        bot_center = self.bm.verts.new((cx, cy, z_base))
        faces = []

        for s_i in range(segs):
            s_n = (s_i + 1) % segs
            faces.append(self.bm.faces.new([bot_center, ring_verts[0][s_n], ring_verts[0][s_i]]))

        for r_i in range(rings - 1):
            for s_i in range(segs):
                s_n = (s_i + 1) % segs
                faces.append(self.bm.faces.new([
                    ring_verts[r_i][s_i],
                    ring_verts[r_i][s_n],
                    ring_verts[r_i + 1][s_n],
                    ring_verts[r_i + 1][s_i],
                ]))

        top_row = ring_verts[-1]
        for s_i in range(segs):
            s_n = (s_i + 1) % segs
            faces.append(self.bm.faces.new([top_row[s_i], top_row[s_n], apex]))

        for f in faces:
            f.material_index = mat
            f.smooth = smooth

        if rib_count > 0:
            r_m = mat if rib_mat is None else rib_mat
            rib_r = max(6.0, r_eq * 0.065)
            for k in range(rib_count):
                base_ang = 2.0 * math.pi * (k / float(rib_count))
                pts: List[Tuple[float, float, float]] = []
                for r_i in range(rings):
                    t = r_i / float(rings)
                    ang = base_ang + math.radians(rib_twist_deg) * t
                    rr = ring_radii[r_i] + rib_r * 0.45
                    pts.append((cx + rr * math.cos(ang), cy + rr * math.sin(ang), ring_zs[r_i]))
                pts.append((cx, cy, z_base + h))
                for s in range(len(pts) - 1):
                    self.strut(pts[s], pts[s + 1], rib_r * (1.0 - 0.55 * (s / float(len(pts)))), mat=r_m, segs=4)

    def pagoda_curved_roof(
        self,
        cx: float,
        cy: float,
        z_eave: float,
        span_x: float,
        span_y: float,
        height: float,
        upturn: float = 95.0,
        thickness: float = 28.0,
        mat: int = 0,
        rib_mat: Optional[int] = None,
    ) -> None:
        """Build a sweeping concave Japanese/Asian 4-hip pagoda roof with upturned overhanging eaves."""
        nx, ny = 14, 14
        hx = span_x * 0.5
        hy = span_y * 0.5
        ridge_hx = max(40.0, hx - hy * 0.88)

        outer_grid: List[List[Tuple[float, float, float]]] = []
        inner_grid: List[List[Tuple[float, float, float]]] = []

        for ix in range(nx + 1):
            ux = -1.0 + 2.0 * (ix / float(nx))
            ax = abs(ux)
            row_o: List[Tuple[float, float, float]] = []
            row_i: List[Tuple[float, float, float]] = []
            for iy in range(ny + 1):
                vy = -1.0 + 2.0 * (iy / float(ny))
                ay = abs(vy)
                dx_ridge = max(0.0, abs(ux * hx) - ridge_hx) / max(1.0, hx - ridge_hx)
                t_slope = max(ay, dx_ridge)
                sag = (1.0 - t_slope) ** 1.75
                corner_lift = upturn * (ax ** 2.2) * (ay ** 2.2)
                flare = 1.0 + 0.08 * (ax ** 2.0) * (ay ** 2.0)
                wx = cx + ux * hx * flare
                wy = cy + vy * hy * flare
                wz = z_eave + height * sag + corner_lift
                row_o.append((wx, wy, wz))
                row_i.append((wx, wy, wz - thickness))
            outer_grid.append(row_o)
            inner_grid.append(row_i)

        self.add_solid_grid(outer_grid, inner_grid, mat=mat, smooth=False)

        r_mat = mat if rib_mat is None else rib_mat
        # Roof ridge cap & 4 sweeping upturned corner hip rafters
        z_ridge = z_eave + height + 14.0
        self.box(cx, cy, z_ridge, ridge_hx * 2.1, 40.0, 36.0, mat=r_mat)
        for sx in (-1.0, 1.0):
            for sy in (-1.0, 1.0):
                c_pts = []
                for step in range(6):
                    t = step / 5.0
                    px = cx + sx * (ridge_hx + t * (hx * 1.08 - ridge_hx))
                    py = cy + sy * t * hy * 1.08
                    pz = z_eave + height * ((1.0 - t) ** 1.75) + upturn * (t ** 4.4) + 16.0
                    c_pts.append((px, py, pz))
                for s in range(len(c_pts) - 1):
                    self.strut(c_pts[s], c_pts[s + 1], 14.0, mat=r_mat, segs=6)

        # Exposed underside eave rafters along front/back & sides
        for rx in range(-int(hx * 0.85), int(hx * 0.88), max(120, int(span_x / 9))):
            for sy in (-1.0, 1.0):
                self.strut((cx + float(rx), cy + sy * hy * 0.68, z_eave + height * 0.25), (cx + float(rx), cy + sy * hy * 0.98, z_eave - 12.0), 9.0, mat=r_mat, segs=4)

    def tented_spire(
        self,
        cx: float,
        cy: float,
        z_base: float,
        r_base: float,
        r_top: float,
        height: float,
        sides: int = 8,
        mat: int = 0,
        rib_mat: Optional[int] = None,
    ) -> None:
        """Build an octagonal steeply pitched Russian shatyor tented spire with corner ridge ribs."""
        self.prism(cx, cy, z_base, sides, r_base, r_top, height, mat=mat, smooth=False)
        r_m = mat if rib_mat is None else rib_mat
        for k in range(sides):
            ang = k * (2.0 * math.pi / float(sides))
            p0 = (cx + math.cos(ang) * r_base, cy + math.sin(ang) * r_base, z_base)
            p1 = (cx + math.cos(ang) * r_top, cy + math.sin(ang) * r_top, z_base + height)
            self.strut(p0, p1, 13.0, mat=r_m, segs=6)

    def coffered_arch_vault(
        self,
        cx: float,
        cy: float,
        axis: str,
        span_w: float,
        depth_l: float,
        z_spring: float,
        arch_r: float,
        z_top: float,
        mat: int = 0,
        coffer_mat: int = 1,
        segs: int = 12,
    ) -> None:
        """Build a semicircular neoclassical coffered barrel vault + spandrel fill along 'Y' or 'X'."""
        if z_top > z_spring + arch_r + 10.0:
            bh = z_top - (z_spring + arch_r)
            sx, sy = (span_w, depth_l) if axis == "Y" else (depth_l, span_w)
            self.box(cx, cy, z_spring + arch_r + bh * 0.5, sx, sy, bh, mat=mat)

        n_ribs = max(4, int(depth_l / 220.0))
        for k in range(segs):
            a0 = math.pi * (k / float(segs))
            a1 = math.pi * ((k + 1) / float(segs))
            am = 0.5 * (a0 + a1)
            u0 = -0.5 * span_w * math.cos(a0)
            u1 = -0.5 * span_w * math.cos(a1)
            um = 0.5 * (u0 + u1)
            z0 = z_spring + arch_r * math.sin(a0)
            z1 = z_spring + arch_r * math.sin(a1)
            zm = 0.5 * (z0 + z1)
            seg_w = max(14.0, abs(u1 - u0) * 1.04)
            fill_h = max(0.0, z_top - zm)

            if axis == "Y":
                if fill_h > 8.0:
                    self.box(cx + um, cy, zm + fill_h * 0.5, seg_w, depth_l, fill_h, mat=mat)
                # Recessed coffered vault rib rings along vault depth
                for r_idx in range(n_ribs + 1):
                    ry = cy - depth_l * 0.46 + r_idx * (depth_l * 0.92 / float(n_ribs))
                    self.strut((cx + u0, ry, z0), (cx + u1, ry, z1), 16.0, mat=coffer_mat, segs=6)
            else:
                if fill_h > 8.0:
                    self.box(cx, cy + um, zm + fill_h * 0.5, depth_l, seg_w, fill_h, mat=mat)
                for r_idx in range(n_ribs + 1):
                    rx = cx - depth_l * 0.46 + r_idx * (depth_l * 0.92 / float(n_ribs))
                    self.strut((rx, cy + u0, z0), (rx, cy + u1, z1), 16.0, mat=coffer_mat, segs=6)


def build_hero_taj_mahal(b: Cycle11HeroBuilder) -> None:
    """~46m x 46m x 40m tall Agra Taj Mahal: raised marble terrace plinth, octagonal central tomb with 4 pishtaq iwan arches, bulbous onion dome + gilded finial, 4 chhatri kiosks & 4 tall corner minarets with triple balconies."""
    M_MARBLE, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Charbagh Red-Sandstone Courtyard Apron & Raised Marble Terrace Plinth (~46m x 46m, z = 0 -> 430 cm)
    b.box(0.0, 0.0, 45.0, 4600.0, 4600.0, 90.0, mat=M_CONCRETE)
    # Recessed marble reflecting-pool basin borders along -Y & +Y forecourt
    for sgn in (-1.0, 1.0):
        b.box(0.0, sgn * 2090.0, 96.0, 620.0, 340.0, 20.0, mat=M_MARBLE)
        b.box(0.0, sgn * 2090.0, 108.0, 520.0, 260.0, 12.0, mat=M_STEEL)
    # Grand raised white Agra marble terrace plinth
    b.box(0.0, 0.0, 255.0, 4180.0, 4180.0, 330.0, mat=M_MARBLE)
    b.box(0.0, 0.0, 430.0, 4240.0, 4240.0, 34.0, mat=M_MARBLE)
    # Blind dado arch niches wrapping plinth perimeter
    for off in range(-1750, 1800, 350):
        for sgn in (-1.0, 1.0):
            b.box(float(off), sgn * 2095.0, 255.0, 190.0, 22.0, 210.0, mat=M_CONCRETE)
            b.box(sgn * 2095.0, float(off), 255.0, 22.0, 190.0, 210.0, mat=M_CONCRETE)
    # Ceremonial terrace stairs on -Y and +Y
    for sgn in (-1.0, 1.0):
        for st in range(6):
            sz = 90.0 + (st + 1) * 56.0
            sy = sgn * (2260.0 - st * 38.0)
            b.box(0.0, sy, sz * 0.5, 580.0, 48.0, sz, mat=M_MARBLE)

    # 2. Symmetrical Chamfered Octagonal Central Mausoleum (z = 445 -> 2080 cm)
    # Core chamfered octagon (two rotated intersecting boxes + central octagon prism)
    b.prism(0.0, 0.0, 445.0, 8, 1290.0, 1275.0, 1595.0, mat=M_MARBLE, rz=22.5)
    b.box(0.0, 0.0, 1242.0, 2180.0, 2180.0, 1595.0, mat=M_MARBLE)

    # 4 Grand Recessed Pishtaq Iwan Portals on Cardinal Facades (+X, -X, +Y, -Y)
    for ang_d in (0.0, 90.0, 180.0, 270.0):
        rad = math.radians(ang_d)
        ux, uy = math.cos(rad), math.sin(rad)
        tx, ty = -uy, ux
        dist = 1135.0
        # Tall projecting Pishtaq portal frame rising above main parapet (z = 445 -> 2360 cm)
        b.box(ux * dist, uy * dist, 1402.0, 175.0, 1080.0, 1915.0, mat=M_MARBLE, rz=ang_d)
        # Flanking Pishtaq side jamb piers + ornamental guldasta corner spires
        for side in (-1.0, 1.0):
            px = ux * (dist + 60.0) + tx * (side * 465.0)
            py = uy * (dist + 60.0) + ty * (side * 465.0)
            b.box(px, py, 1420.0, 140.0, 150.0, 1950.0, mat=M_MARBLE, rz=ang_d)
            b.cyl(px, py, 2500.0, 28.0, 14.0, 240.0, 8, mat=M_MARBLE)
            b.cyl(px, py, 2645.0, 18.0, 4.0, 70.0, 8, mat=M_STEEL)
        # Grand pointed Mughal iwan arch over deep recessed dark portal niche
        p0 = (ux * (dist + 45.0) - tx * 340.0, uy * (dist + 45.0) - ty * 340.0, 445.0)
        p1 = (ux * (dist + 45.0) + tx * 340.0, uy * (dist + 45.0) + ty * 340.0, 445.0)
        b.pointed_arch_span(p0, p1, z_spring=1280.0, arch_rise=520.0, z_lintel=2240.0, depth=130.0, mat=M_MARBLE, segs=10)
        # Recessed shaded iwan alcove back wall & central marble jali entrance screen
        b.box(ux * (dist - 10.0), uy * (dist - 10.0), 1060.0, 44.0, 620.0, 1220.0, mat=M_CONCRETE, rz=ang_d)
        b.box(ux * (dist + 18.0), uy * (dist + 18.0), 820.0, 24.0, 320.0, 640.0, mat=M_MARBLE, rz=ang_d)
        # Pishtaq upper inscription cornice trim
        b.box(ux * (dist + 68.0), uy * (dist + 68.0), 2330.0, 195.0, 1120.0, 56.0, mat=M_MARBLE, rz=ang_d)

    # Stacked Two-Tier Recessed Arched Niches on the 4 Chamfered Corner Facets (45, 135, 225, 315 deg)
    for ang_d in (45.0, 135.0, 225.0, 315.0):
        rad = math.radians(ang_d)
        ux, uy = math.cos(rad), math.sin(rad)
        tx, ty = -uy, ux
        dist = 1230.0
        for nz in (860.0, 1520.0):
            b.box(ux * dist, uy * dist, nz, 45.0, 420.0, 440.0, mat=M_CONCRETE, rz=ang_d)
            b.pointed_arch_span(
                (ux * (dist + 18.0) - tx * 195.0, uy * (dist + 18.0) - ty * 195.0, nz - 200.0),
                (ux * (dist + 18.0) + tx * 195.0, uy * (dist + 18.0) + ty * 195.0, nz - 200.0),
                z_spring=nz + 30.0, arch_rise=160.0, z_lintel=nz + 250.0, depth=65.0, mat=M_MARBLE, segs=6,
            )

    # Main Roofline Cornice & Crenellated Parapet Merlons (z = 2040 -> 2120 cm)
    b.box(0.0, 0.0, 2060.0, 2260.0, 2260.0, 60.0, mat=M_MARBLE)

    # 3. Soaring Cylindrical Drum, Bulbous Onion Dome & Gilded Lotus Finial (z = 2080 -> 4000 cm = 40.0m)
    b.cyl(0.0, 0.0, 2380.0, 610.0, 595.0, 620.0, 24, mat=M_MARBLE, smooth=True)
    # Decorative marble collar moldings on drum
    for dz in (2120.0, 2390.0, 2665.0):
        b.cyl(0.0, 0.0, dz, 632.0, 632.0, 38.0, 24, mat=M_MARBLE, smooth=True)
    # Grand Bulbous Onion Dome (z = 2680 -> 3630 cm)
    b.onion_dome(0.0, 0.0, 2680.0, r_eq=695.0, h=950.0, segs=24, rings=12, neck_pinch=0.86, mat=M_MARBLE, smooth=True)
    # Inverted lotus petal crown & tall gilded/steel finial peaking at z = 4000 cm (40.0m)
    b.cyl(0.0, 0.0, 3665.0, 96.0, 42.0, 80.0, 12, mat=M_MARBLE)
    b.cyl(0.0, 0.0, 3845.0, 16.0, 6.0, 310.0, 10, mat=M_STEEL)
    for kz, kr in ((3755.0, 44.0), (3835.0, 34.0), (3905.0, 24.0)):
        b.cyl(0.0, 0.0, kz, kr, kr, 30.0, 12, mat=M_STEEL)

    # 4 Symmetrical Octagonal Chhatri Rooftop Kiosks at (±710, ±710)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            kx, ky = sx * 710.0, sy * 710.0
            b.prism(kx, ky, 2080.0, 8, 250.0, 240.0, 70.0, mat=M_MARBLE)
            for k in range(8):
                ang = k * (math.pi / 4.0)
                b.cyl(kx + math.cos(ang) * 195.0, ky + math.sin(ang) * 195.0, 2320.0, 18.0, 15.0, 340.0, 8, mat=M_MARBLE)
            b.prism(kx, ky, 2490.0, 8, 265.0, 265.0, 36.0, mat=M_MARBLE)
            b.onion_dome(kx, ky, 2526.0, r_eq=225.0, h=290.0, segs=16, rings=8, neck_pinch=0.86, mat=M_MARBLE, smooth=True)
            b.cyl(kx, ky, 2860.0, 10.0, 3.0, 105.0, 8, mat=M_STEEL)

    # 4. 4 Tall Slender Tapered Corner Minarets with Triple Balconies at (±1860, ±1860)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            mx, my = sx * 1860.0, sy * 1860.0
            # Octagonal marble plinth base
            b.prism(mx, my, 430.0, 8, 225.0, 205.0, 190.0, mat=M_MARBLE)
            # Slender tapered shaft in 3 balcony stages (z = 620 -> 2960 cm)
            b.cyl(mx, my, 1005.0, 170.0, 148.0, 770.0, 14, mat=M_MARBLE)
            b.cyl(mx, my, 1775.0, 146.0, 126.0, 770.0, 14, mat=M_MARBLE)
            b.cyl(mx, my, 2545.0, 124.0, 104.0, 770.0, 14, mat=M_MARBLE)
            # Triple projecting octagonal/circular balconies with bracket rings & balustrades
            for bz, br in ((1390.0, 212.0), (2160.0, 192.0), (2930.0, 174.0)):
                b.cyl(mx, my, bz - 22.0, br * 0.72, br, 34.0, 12, mat=M_MARBLE)
                b.cyl(mx, my, bz + 12.0, br, br, 36.0, 12, mat=M_MARBLE)
                b.cyl(mx, my, bz + 46.0, br * 0.96, br * 0.96, 36.0, 12, mat=M_CONCRETE)
            # Open 8-column chhatri lantern, onion dome & finial
            for k in range(8):
                ang = k * (math.pi / 4.0)
                b.cyl(mx + math.cos(ang) * 92.0, my + math.sin(ang) * 92.0, 3090.0, 12.0, 10.0, 260.0, 6, mat=M_MARBLE)
            b.prism(mx, my, 3220.0, 8, 145.0, 145.0, 28.0, mat=M_MARBLE)
            b.onion_dome(mx, my, 3248.0, r_eq=124.0, h=195.0, segs=12, rings=6, neck_pinch=0.86, mat=M_MARBLE, smooth=True)
            b.cyl(mx, my, 3495.0, 8.0, 2.5, 110.0, 8, mat=M_STEEL)


def build_hero_golden_temple(b: Cycle11HeroBuilder) -> None:
    """~30m x 26m x 30m tall Kyoto Kinkaku-ji Golden Pavilion: carved stone harbor plinth, 3 stacked overhanging upturned pagoda roof tiers with gilded balcony railings, timber columns & crowned bronze phoenix finial."""
    M_IMPERIAL, M_LIME, M_CONCRETE = 0, 1, 2

    # 1. Carved Stone Harbor / Mirror Pond (Kyōko-chi) Plinth & Landing Jetty (~30m x 26m, z = 0 -> 390 cm)
    b.box(0.0, 0.0, 55.0, 3000.0, 2600.0, 110.0, mat=M_CONCRETE)
    # Carved stone pond retaining seawall & island plinth foundation
    b.box(0.0, 0.0, 155.0, 2560.0, 2120.0, 90.0, mat=M_LIME)
    b.box(0.0, 0.0, 285.0, 2240.0, 1820.0, 170.0, mat=M_LIME)
    b.box(0.0, 0.0, 385.0, 2320.0, 1900.0, 36.0, mat=M_CONCRETE)
    # Carved stone corner boulders & harbor dock jetty along -Y approach
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.prism(sx * 1240.0, sy * 980.0, 100.0, 7, 175.0, 130.0, 130.0, mat=M_CONCRETE, rz=sx * 22.0)
    b.box(0.0, -1100.0, 195.0, 540.0, 420.0, 180.0, mat=M_LIME)
    for st in range(4):
        sz = 110.0 + (st + 1) * 65.0
        b.box(0.0, -1240.0 + st * 54.0, sz * 0.5, 480.0, 58.0, sz, mat=M_LIME)

    # 2. Tier 1: Shinden-zukuri Ground Hall & Overhanging Fishing Verandah (z = 400 -> 1220 cm)
    b.box(0.0, 0.0, 650.0, 1620.0, 1280.0, 500.0, mat=M_LIME)
    # Recessed dark timber lattice / shoji wall panels
    for wx in range(-560, 600, 280):
        for sy in (-646.0, 646.0):
            b.box(float(wx), sy, 645.0, 180.0, 22.0, 350.0, mat=M_CONCRETE)
    for wy in range(-400, 440, 260):
        for sx in (-816.0, 816.0):
            b.box(sx, float(wy), 645.0, 22.0, 175.0, 350.0, mat=M_CONCRETE)
    # Open verandah deck & gilded/lacquer railings + timber columns
    b.box(0.0, 0.0, 420.0, 1980.0, 1620.0, 44.0, mat=M_CONCRETE)
    for sy in (-790.0, 790.0):
        b.box(0.0, sy, 485.0, 1960.0, 24.0, 24.0, mat=M_IMPERIAL)
        for rx in range(-920, 960, 230):
            b.cyl(float(rx), sy, 660.0, 22.0, 20.0, 460.0, 8, mat=M_CONCRETE)
            b.box(float(rx), sy, 462.0, 26.0, 28.0, 52.0, mat=M_IMPERIAL)
    for sx in (-970.0, 970.0):
        b.box(sx, 0.0, 485.0, 24.0, 1580.0, 24.0, mat=M_IMPERIAL)
        for ry in range(-720, 760, 240):
            b.cyl(sx, float(ry), 660.0, 22.0, 20.0, 460.0, 8, mat=M_CONCRETE)
    # Tier 1 Sweeping Upturned Pagoda Hip Roof
    b.pagoda_curved_roof(
        0.0, 0.0, z_eave=885.0, span_x=2440.0, span_y=2040.0,
        height=345.0, upturn=92.0, thickness=30.0, mat=M_CONCRETE, rib_mat=M_IMPERIAL,
    )

    # 3. Tier 2: Gilded Buke-zukuri Middle Pavilion (z = 1170 -> 1980 cm)
    b.box(0.0, 0.0, 1210.0, 1620.0, 1340.0, 52.0, mat=M_IMPERIAL)
    b.box(0.0, 0.0, 1455.0, 1340.0, 1080.0, 440.0, mat=M_IMPERIAL)
    # Gilded balcony railings & timber columns around Tier 2
    for sy in (-655.0, 655.0):
        b.box(0.0, sy, 1280.0, 1600.0, 24.0, 24.0, mat=M_IMPERIAL)
        for rx in range(-720, 760, 240):
            b.cyl(float(rx), sy, 1465.0, 20.0, 18.0, 430.0, 8, mat=M_CONCRETE)
    for sx in (-795.0, 795.0):
        b.box(sx, 0.0, 1280.0, 24.0, 1310.0, 24.0, mat=M_IMPERIAL)
        for ry in range(-560, 600, 240):
            b.cyl(sx, float(ry), 1465.0, 20.0, 18.0, 430.0, 8, mat=M_CONCRETE)
    # Recessed window panels
    for wx in range(-450, 480, 225):
        for sy in (-546.0, 546.0):
            b.box(float(wx), sy, 1455.0, 145.0, 20.0, 290.0, mat=M_LIME)
    # Tier 2 Sweeping Upturned Pagoda Roof
    b.pagoda_curved_roof(
        0.0, 0.0, z_eave=1675.0, span_x=2040.0, span_y=1720.0,
        height=330.0, upturn=106.0, thickness=28.0, mat=M_CONCRETE, rib_mat=M_IMPERIAL,
    )

    # 4. Tier 3: Upper Zen-shū-butsuden Golden Sanctuary (z = 1940 -> 2790 cm)
    b.box(0.0, 0.0, 1975.0, 1180.0, 1120.0, 50.0, mat=M_IMPERIAL)
    b.box(0.0, 0.0, 2205.0, 920.0, 880.0, 410.0, mat=M_IMPERIAL)
    # Gilded balcony railings & arched katōmado window trim
    for sy in (-545.0, 545.0):
        b.box(0.0, sy, 2045.0, 1160.0, 22.0, 22.0, mat=M_IMPERIAL)
        for rx in range(-480, 500, 240):
            b.cyl(float(rx), sy, 2210.0, 18.0, 16.0, 390.0, 8, mat=M_CONCRETE)
    for sx in (-575.0, 575.0):
        b.box(sx, 0.0, 2045.0, 22.0, 1090.0, 22.0, mat=M_IMPERIAL)
        for ry in range(-440, 460, 220):
            b.cyl(sx, float(ry), 2210.0, 18.0, 16.0, 390.0, 8, mat=M_CONCRETE)
    for off in (-220.0, 0.0, 220.0):
        for sy in (-446.0, 446.0):
            b.box(off, sy, 2215.0, 120.0, 20.0, 240.0, mat=M_LIME)
        for sx in (-466.0, 466.0):
            b.box(sx, off, 2215.0, 20.0, 120.0, 240.0, mat=M_LIME)
    # Tier 3 Dramatic Pyramidal Upturned Pagoda Roof (z = 2400 -> 2810 cm)
    b.pagoda_curved_roof(
        0.0, 0.0, z_eave=2395.0, span_x=1560.0, span_y=1500.0,
        height=405.0, upturn=132.0, thickness=28.0, mat=M_CONCRETE, rib_mat=M_IMPERIAL,
    )

    # 5. Crowned Bronze/Imperial Phoenix Finial (Hō-ō) peaking at z = 3000 cm (30.0m)
    b.cyl(0.0, 0.0, 2815.0, 62.0, 46.0, 45.0, 10, mat=M_IMPERIAL)
    b.cyl(0.0, 0.0, 2858.0, 34.0, 34.0, 42.0, 10, mat=M_IMPERIAL)
    # Phoenix body, arched neck, crested head, outstretched wings & sweeping tail
    b.cyl(0.0, 0.0, 2905.0, 24.0, 18.0, 56.0, 8, mat=M_IMPERIAL)
    b.strut((0.0, -8.0, 2925.0), (0.0, -28.0, 2978.0), 11.0, mat=M_IMPERIAL, segs=6)
    b.strut((0.0, -28.0, 2978.0), (0.0, -48.0, 2968.0), 7.0, mat=M_IMPERIAL, segs=6)
    # Sweeping spread wings & tail plume reaching z = 3000 cm
    for sx in (-1.0, 1.0):
        b.box(sx * 48.0, 4.0, 2945.0, 82.0, 14.0, 42.0, mat=M_IMPERIAL, ry=-sx * 28.0, rz=sx * 14.0)
    b.strut((0.0, 12.0, 2910.0), (0.0, 42.0, 2992.0), 9.0, mat=M_IMPERIAL, segs=6)
    b.box(0.0, 42.0, 2988.0, 26.0, 14.0, 24.0, mat=M_IMPERIAL, rx=22.0)


def build_hero_arc_triomphe(b: Cycle11HeroBuilder) -> None:
    """~34m wide x 18m deep x 36m tall Paris Arc de Triomphe: monumental neoclassical limestone triumphal arch with deep coffered central & side barrel vaults, bold relief sculpture plinth bands, bracketed cornice & stepped attic crown."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Place Charles de Gaulle Stepped Plaza Plinth (~34m x 18m, z = 0 -> 120 cm)
    b.box(0.0, 0.0, 32.0, 3400.0, 1800.0, 64.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 92.0, 3220.0, 1620.0, 56.0, mat=M_LIME)
    # Perimeter ceremonial bronze bollards & central Tomb of the Unknown Soldier bronze plaque
    for bx in range(-1520, 1560, 304):
        for sy in (-830.0, 830.0):
            b.cyl(float(bx), sy, 155.0, 18.0, 15.0, 74.0, 8, mat=M_STEEL)
    b.box(0.0, 0.0, 126.0, 280.0, 380.0, 16.0, mat=M_STEEL)

    # 2. 4 Monumental Corner Piers & Deep Coffered Central + Side Barrel Vaults (z = 120 -> 2460 cm)
    # Piers at x = +-960 cm, y = +-495 cm (total masonry core ~2780 x 1510 cm)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            px, py = sx * 965.0, sy * 495.0
            b.box(px, py, 1290.0, 850.0, 520.0, 2340.0, mat=M_LIME)
            # Stepped granite pier pedestal base
            b.box(px, py, 200.0, 910.0, 580.0, 160.0, mat=M_CONCRETE)
            b.box(px, py, 305.0, 880.0, 550.0, 50.0, mat=M_LIME)

    # Grand Central Barrel Vault along Y (spanning X = -540..+540, spring z=1460, crown z=2000)
    b.coffered_arch_vault(
        0.0, 0.0, axis="Y", span_w=1080.0, depth_l=1510.0,
        z_spring=1460.0, arch_r=540.0, z_top=2460.0, mat=M_LIME, coffer_mat=M_CONCRETE, segs=14,
    )
    # Transverse Side Barrel Vaults along X through left/right piers (spanning Y = -235..+235, spring z=1080, crown z=1315)
    for sx in (-1.0, 1.0):
        b.coffered_arch_vault(
            sx * 965.0, 0.0, axis="X", span_w=470.0, depth_l=850.0,
            z_spring=1080.0, arch_r=235.0, z_top=2460.0, mat=M_LIME, coffer_mat=M_CONCRETE, segs=10,
        )
    # Recessed stone impost bands & sculptural medallions above side arches
    for sy in (-762.0, 762.0):
        for sx in (-1.0, 1.0):
            b.box(sx * 965.0, sy, 1460.0, 890.0, 44.0, 58.0, mat=M_LIME)
            # Sculpted circular relief medallions above side portals
            for mx_off in (-160.0, 160.0):
                b.cyl(sx * 965.0 + mx_off, sy, 1740.0, 92.0, 92.0, 26.0, 14, mat=M_CONCRETE, rx=90.0)
        # Winged Victory spandrel relief tablets flanking grand central arch
        for sx in (-1.0, 1.0):
            b.box(sx * 455.0, sy, 1980.0, 220.0, 32.0, 140.0, mat=M_CONCRETE)

    # 3. Bold Relief Sculpture Plinth Bands on the 4 Front/Rear Pier Faces (La Marseillaise etc.)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            fx = sx * 965.0
            fy = sy * 775.0
            # Projecting relief pedestal plinth
            b.box(fx, fy, 450.0, 580.0, 84.0, 240.0, mat=M_LIME)
            b.box(fx, fy + sy * 16.0, 585.0, 610.0, 96.0, 36.0, mat=M_CONCRETE)
            # Clustered high-relief sculptural figure massing (central winged Genius + flanking figures)
            b.box(fx, fy + sy * 14.0, 860.0, 440.0, 64.0, 480.0, mat=M_LIME)
            b.cyl(fx, fy + sy * 34.0, 920.0, 54.0, 42.0, 380.0, 8, mat=M_CONCRETE)
            for dx in (-130.0, 130.0):
                b.cyl(fx + dx, fy + sy * 28.0, 820.0, 44.0, 36.0, 310.0, 8, mat=M_LIME)
            # Sculpted bronze/steel relief spear & wing accents
            b.box(fx, fy + sy * 42.0, 1080.0, 260.0, 18.0, 95.0, mat=M_STEEL)

    # 4. Continuous Sculpted Battle Frieze & Bracketed Projecting Cornice (z = 2440 -> 2900 cm)
    b.box(0.0, 0.0, 2540.0, 2840.0, 1570.0, 190.0, mat=M_CONCRETE)
    # Rhythmic frieze relief panels around all 4 facades
    for fx in range(-1280, 1320, 160):
        for sy in (-794.0, 794.0):
            b.box(float(fx), sy, 2540.0, 95.0, 24.0, 150.0, mat=M_LIME)
    for fy in range(-640, 680, 160):
        for sx in (-1428.0, 1428.0):
            b.box(sx, float(fy), 2540.0, 24.0, 95.0, 150.0, mat=M_LIME)

    # Bracketed modillion corbels under the grand cornice
    for bx in range(-1360, 1400, 136):
        for sy in (-805.0, 805.0):
            b.box(float(bx), sy, 2675.0, 48.0, 96.0, 78.0, mat=M_LIME)
    for by in range(-680, 720, 136):
        for sx in (-1450.0, 1450.0):
            b.box(sx, float(by), 2675.0, 96.0, 48.0, 78.0, mat=M_LIME)
    # Monumental projecting cornice crown slab
    b.box(0.0, 0.0, 2765.0, 3040.0, 1740.0, 110.0, mat=M_LIME)
    b.box(0.0, 0.0, 2855.0, 2940.0, 1650.0, 72.0, mat=M_CONCRETE)

    # 5. Stepped Attic Crown with 30 Victory Shield Medallions (z = 2890 -> 3600 cm = 36.0m)
    b.box(0.0, 0.0, 3145.0, 2760.0, 1490.0, 510.0, mat=M_LIME)
    # 11 victory shield medallions on front (-Y) and rear (+Y) + 4 on each side = 30 shields!
    for sx_i in range(-5, 6):
        mx = sx_i * 230.0
        for sy in (-752.0, 752.0):
            b.cyl(mx, sy, 3145.0, 74.0, 74.0, 24.0, 14, mat=M_STEEL, rx=90.0)
        if abs(sx_i) < 5:
            px = mx + 115.0
            for sy in (-752.0, 752.0):
                b.box(px, sy, 3145.0, 38.0, 24.0, 440.0, mat=M_CONCRETE)
    for sy_i in (-3, -1, 1, 3):
        my = sy_i * 170.0
        for sx in (-1388.0, 1388.0):
            b.cyl(sx, my, 3145.0, 74.0, 74.0, 24.0, 14, mat=M_STEEL, ry=90.0)

    # Upper attic cornice, balustrade parapet & central rooftop trophy/observation crown peaking at 3600 cm (36.0m)
    b.box(0.0, 0.0, 3435.0, 2880.0, 1610.0, 72.0, mat=M_LIME)
    b.box(0.0, 0.0, 3535.0, 2680.0, 1420.0, 130.0, mat=M_CONCRETE)


def build_hero_st_basils_dome(b: Cycle11HeroBuilder) -> None:
    """~32m x 32m x 42m tall Moscow St. Basil's Cathedral: stepped red-brick pedestal supporting central tall octagonal tented spire surrounded by 8 clustered colorful/ribbed onion-dome chapels & covered arched gallery stairs."""
    M_IMPERIAL, M_MARBLE, M_CONCRETE = 0, 1, 2

    # 1. Stepped Red-Brick & White-Stone Kremlin Pedestal (~32m x 32m, z = 0 -> 700 cm)
    b.box(0.0, 0.0, 55.0, 3200.0, 3200.0, 110.0, mat=M_CONCRETE)
    b.frustum(0.0, 0.0, 110.0, 2660.0, 2660.0, 2500.0, 2500.0, 470.0, mat=M_IMPERIAL)
    b.box(0.0, 0.0, 610.0, 2580.0, 2580.0, 65.0, mat=M_MARBLE)
    # White-stone arcade buttresses along pedestal walls
    for off in range(-960, 1020, 320):
        for sgn in (-1.0, 1.0):
            b.box(float(off), sgn * 1290.0, 350.0, 140.0, 46.0, 420.0, mat=M_MARBLE)
            b.box(sgn * 1290.0, float(off), 350.0, 46.0, 140.0, 420.0, mat=M_MARBLE)

    # Covered Arched Gallery Stairs (Porches on -Y and +Y terrace approaches)
    for sgn in (-1.0, 1.0):
        for st in range(6):
            sz = 110.0 + (st + 1) * 82.0
            sy = sgn * (1520.0 - st * 48.0)
            b.box(0.0, sy, sz * 0.5, 420.0, 54.0, sz, mat=M_CONCRETE)
        # Covered arched gallery canopy & pitched roof over stairs
        b.box(0.0, sgn * 1385.0, 740.0, 440.0, 380.0, 280.0, mat=M_IMPERIAL)
        b.gable_prism(0.0, sgn * 1385.0, 880.0, 460.0, 400.0, 195.0, mat=M_MARBLE, rz=90.0)

    # Connecting Gulbishche Gallery Ring Linking the 8 Clustered Chapel Towers (z = 640 -> 1140 cm)
    b.prism(0.0, 0.0, 640.0, 8, 1140.0, 1100.0, 460.0, mat=M_IMPERIAL, rz=22.5)
    b.prism(0.0, 0.0, 1100.0, 8, 1150.0, 1150.0, 45.0, mat=M_MARBLE, rz=22.5)

    # 2. Central Tall Octagonal Tented Spire (Pokrovsky Tower, z = 640 -> 4200 cm = 42.0m)
    b.prism(0.0, 0.0, 640.0, 8, 430.0, 395.0, 1480.0, mat=M_IMPERIAL)
    for k in range(8):
        ang = k * (math.pi / 4.0)
        b.box(math.cos(ang) * 395.0, math.sin(ang) * 395.0, 1380.0, 36.0, 36.0, 1460.0, mat=M_MARBLE, rz=math.degrees(ang))
    # Tiered white-stone Kokoshnik corbel gable rings
    for kz, kr in ((2090.0, 435.0), (2230.0, 400.0), (2365.0, 368.0)):
        b.prism(0.0, 0.0, kz, 8, kr, kr * 0.90, 130.0, mat=M_MARBLE)
    # Steep octagonal tented spire (shatyor) with raised white-stone corner ribs
    b.tented_spire(0.0, 0.0, 2480.0, r_base=345.0, r_top=92.0, height=1180.0, sides=8, mat=M_IMPERIAL, rib_mat=M_MARBLE)
    # Upper octagonal lantern drum, bulbous finial dome & Orthodox spire peaking at z = 4200 cm (42.0m)
    b.prism(0.0, 0.0, 3660.0, 8, 118.0, 110.0, 210.0, mat=M_MARBLE)
    b.onion_dome(0.0, 0.0, 3870.0, r_eq=135.0, h=190.0, segs=14, rings=8, rib_mat=M_IMPERIAL, rib_count=8, mat=M_MARBLE, smooth=True)
    b.cyl(0.0, 0.0, 4130.0, 8.0, 3.0, 140.0, 8, mat=M_IMPERIAL)
    b.box(0.0, 0.0, 4155.0, 44.0, 10.0, 12.0, mat=M_IMPERIAL)

    # 3. 8 Clustered Colorful/Ribbed Onion-Dome Chapels Around the Central Spire
    # 4 Major Cardinal Axial Chapels (N, S, E, W)
    axial_specs = [
        ( 860.0,    0.0, 1980.0, 295.0, 500.0, M_IMPERIAL, M_MARBLE,   0.0),
        (-860.0,    0.0, 1960.0, 290.0, 490.0, M_MARBLE,   M_IMPERIAL, 90.0),
        (   0.0,  860.0, 2020.0, 305.0, 520.0, M_IMPERIAL, M_CONCRETE, 120.0),
        (   0.0, -860.0, 2060.0, 310.0, 530.0, M_CONCRETE, M_MARBLE,   140.0),
    ]
    for cx, cy, z_neck, r_dome, h_dome, d_mat, r_mat, twist in axial_specs:
        b.prism(cx, cy, 640.0, 8, 255.0, 240.0, z_neck - 920.0, mat=M_IMPERIAL)
        b.prism(cx, cy, z_neck - 300.0, 8, 275.0, 250.0, 105.0, mat=M_MARBLE)
        b.cyl(cx, cy, z_neck - 100.0, 175.0, 165.0, 220.0, 12, mat=M_MARBLE)
        b.onion_dome(
            cx, cy, z_neck, r_eq=r_dome, h=h_dome, segs=16, rings=9,
            rib_mat=r_mat, rib_count=8, rib_twist_deg=twist, mat=d_mat, smooth=True,
        )
        z_tip = z_neck + h_dome
        b.cyl(cx, cy, z_tip + 115.0, 9.0, 3.0, 230.0, 8, mat=M_MARBLE)
        b.box(cx, cy, z_tip + 165.0, 56.0, 10.0, 14.0, mat=M_MARBLE)

    # 4 Diagonal Corner Chapels (NE, NW, SE, SW)
    diag_specs = [
        ( 655.0,  655.0, 1720.0, 230.0, 400.0, M_MARBLE,   M_CONCRETE, 110.0),
        (-655.0,  655.0, 1750.0, 235.0, 410.0, M_IMPERIAL, M_MARBLE,   130.0),
        (-655.0, -655.0, 1700.0, 225.0, 390.0, M_CONCRETE, M_IMPERIAL, 0.0),
        ( 655.0, -655.0, 1780.0, 240.0, 420.0, M_IMPERIAL, M_CONCRETE, 125.0),
    ]
    for cx, cy, z_neck, r_dome, h_dome, d_mat, r_mat, twist in diag_specs:
        b.prism(cx, cy, 640.0, 8, 205.0, 192.0, z_neck - 860.0, mat=M_IMPERIAL)
        b.prism(cx, cy, z_neck - 240.0, 8, 225.0, 205.0, 85.0, mat=M_MARBLE)
        b.cyl(cx, cy, z_neck - 85.0, 142.0, 134.0, 180.0, 12, mat=M_MARBLE)
        b.onion_dome(
            cx, cy, z_neck, r_eq=r_dome, h=h_dome, segs=14, rings=8,
            rib_mat=r_mat, rib_count=8, rib_twist_deg=twist, mat=d_mat, smooth=True,
        )
        z_tip = z_neck + h_dome
        b.cyl(cx, cy, z_tip + 95.0, 8.0, 2.5, 190.0, 8, mat=M_MARBLE)
        b.box(cx, cy, z_tip + 135.0, 46.0, 9.0, 12.0, mat=M_MARBLE)


HERO_SPECS: List[Tuple[str, Callable[[Cycle11HeroBuilder], None], Tuple[str, ...], Optional[str]]] = [
    ("SM_WW3_Hero_TajMahal",     build_hero_taj_mahal,     ("Mat_Hero_Marble", "Mat_Hero_Concrete", "Mat_Hero_Steel"), None),
    ("SM_WW3_Hero_GoldenTemple", build_hero_golden_temple, ("Mat_Hero_Imperial", "Mat_Hero_Limestone", "Mat_Hero_Concrete"), None),
    ("SM_WW3_Hero_ArcTriomphe",  build_hero_arc_triomphe,  ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"), None),
    ("SM_WW3_Hero_StBasilsDome", build_hero_st_basils_dome, ("Mat_Hero_Imperial", "Mat_Hero_Marble", "Mat_Hero_Concrete"), None),
]


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = c6._require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        c6._clear_scene(bpy)
        mats = c6._create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = Cycle11HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = c6._fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C11 Landmark] {stem:32s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
            f"z_min={info['z_min_m']:.4f} | tris={info['tris']:5d} | mats={info['materials']}",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == 4 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(records),
        "elapsed_sec": elapsed,
        "assets": records,
    }
    report_path = out_dir / "cycle11_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle11_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: 6 New Real-World Global Maps (100 -> 106 Canonical / 138 -> 144 Total!)
# ==============================================================================

C11_MAPS: List[Dict[str, Any]] = [
    {
        "id": "moscow_river",
        "name": "Moscow: Moskva Riverfront",
        "theme": "urban",
        "tag": "moscow · moskva · st basils",
        "desc": "Moskva River embankments anchored by St. Basil's Cathedral, Kremlin brick bastions, Bolshoi Kamenny crossings, and concentric Garden Ring arteries.",
        "status": "pending",
        "has_water": True,
        "lat": 55.7525,
        "lon": 37.6231,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "st_basils_dome",
        "town_names": ["Red Square", "Zamoskvorechye", "Kitay-Gorod", "Khamovniki", "Taganka", "Yakimanka"],
        "roads": [
            "Kremlyovskaya Embankment",
            "Bolshoi Kamenny Bridgeway",
            "Tverskaya Central Artery",
            "Garden Ring Boulevard",
            "Sofiyskaya River Quay",
        ],
        "landmarks": ["St. Basil's Cathedral Dome", "Kremlin South Bastion", "Moskva River Lock"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "delhi_yamuna",
        "name": "Delhi: Yamuna Crossings",
        "theme": "urban",
        "tag": "delhi · yamuna · taj mahal",
        "desc": "Broad Yamuna riverfront causeways anchored by an ivory-marble Taj Mahal mausoleum citadel, Ring Road armored avenues, and dense Old Delhi blocks.",
        "status": "pending",
        "has_water": True,
        "lat": 28.6139,
        "lon": 77.2295,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "taj_mahal",
        "town_names": ["Rajghat", "Connaught Sector", "Shahdara", "Mayur Vihar", "Chandni Chowk", "Indraprastha"],
        "roads": [
            "Mahatma Gandhi Ring Rd",
            "ITO Yamuna Barrage Span",
            "Vikas Marg Causeway",
            "Netaji Subhash Avenue",
            "Geeta Colony Flyover",
        ],
        "landmarks": ["Taj Mahal Marble Citadel", "Yamuna Barrage Bastion", "Indraprastha Power Hub"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "kyoto_osaka_bay",
        "name": "Osaka Bay: Kansai Approaches",
        "theme": "coastal",
        "tag": "osaka bay · kansai · golden temple",
        "desc": "Kansai reclaimed port islands, Hanshin Expressway harbor viaducts, deep-water container berths, and the terraced Golden Temple pagoda pavilion.",
        "status": "pending",
        "has_water": True,
        "lat": 34.6937,
        "lon": 135.5023,
        "terrain_archetype": "TaiwanStrait",
        "biome": "temperate_harbor",
        "hero_landmark": "golden_temple",
        "town_names": ["Sakishima", "Maishima", "Nakanoshima", "Sakai Port", "Amagasaki", "Tempozan"],
        "roads": [
            "Hanshin Bayshore Line",
            "Yumeshima Tunnel Approach",
            "Tempozan Harbour Bridge",
            "Midosuji Central Blvd",
            "Sakai Industrial Causeway",
        ],
        "landmarks": ["Golden Temple Pavilion", "Sakishima Container Quay", "Tempozan Harbor Tower"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "marseille_med",
        "name": "Marseille: Mediterranean Port",
        "theme": "coastal",
        "tag": "marseille · vieux-port · arc triomphe",
        "desc": "Fortified Vieux-Port limestone basin, Joliette container piers, Corniche coastal cliffs, and a monumental neoclassical Arc de Triomphe roundabout.",
        "status": "pending",
        "has_water": True,
        "lat": 43.2965,
        "lon": 5.3698,
        "terrain_archetype": "GibraltarRock",
        "biome": "mediterranean_coast",
        "hero_landmark": "arc_triomphe",
        "town_names": ["Vieux-Port", "La Joliette", "Le Panier", "Prado", "L'Estaque", "Endoume"],
        "roads": [
            "La Canebiere Boulevard",
            "Corniche Kennedy Hwy",
            "A55 Littoral Viaduct",
            "Quai de la Joliette",
            "Avenue du Prado",
        ],
        "landmarks": ["Arc de Triomphe Monument", "Joliette Container Mole", "Fort Saint-Jean Bastion"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    {
        "id": "finland_karelia",
        "name": "Karelia: Boreal Forest Line",
        "theme": "snow",
        "tag": "karelia · boreal · forest line",
        "desc": "Snow-dusted Finnish Karelian spruce-pine taiga ridges, frozen logging road choke points, and reinforced granite border bunker lines.",
        "status": "pending",
        "has_water": False,
        "lat": 61.0587,
        "lon": 28.1887,
        "terrain_archetype": "SuwalkiGap",
        "biome": "boreal_taiga",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Imatra", "Lappeenranta", "Joutseno", "Nuijamaa", "Parikkala", "Simpele"],
        "roads": [
            "Valtatie 6 Boreal Highway",
            "Saimaa Canal Patrol Rd",
            "Nuijamaa Border Track",
            "Karelian Timber Corridor",
            "Simpele Ridge Bypass",
        ],
        "landmarks": ["Karelian Granite Bunker", "Saimaa Relay Mast", "Imatra Forward Depot"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["village_villa", "industrial_depot", "suburb_house"],
    },
    {
        "id": "yemen_aden_port",
        "name": "Aden: Gulf of Aden Terminal",
        "theme": "desert",
        "tag": "aden · gulf of aden · oil terminal",
        "desc": "Volcanic Aden peninsula oil terminal, Ma'alla container quays, desert coastal causeways, and fortified refinery rigs guarding the Gulf of Aden.",
        "status": "pending",
        "has_water": True,
        "lat": 12.7855,
        "lon": 45.0187,
        "terrain_archetype": "HormuzStrait",
        "biome": "coastal_desert",
        "hero_landmark": "oil_refinery_rig",
        "town_names": ["Crater", "Ma'alla", "Tawahi", "Little Aden", "Khormaksar", "Al-Mansura"],
        "roads": [
            "Aden Harbour Causeway",
            "Little Aden Refinery Hwy",
            "Ma'alla Container Rd",
            "Khormaksar Airfield Strip",
            "Gold Mohur Coastal Track",
        ],
        "landmarks": ["Aden Offshore Refinery Rig", "Ma'alla Container Berth", "Shamsan Radar Ridge"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["industrial_depot", "village_villa", "urban_midrise"],
    },
]


def update_manifest_c11(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 11 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C11_MAPS:
        entry = {
            "id": spec["id"],
            "name": spec["name"],
            "theme": spec["theme"],
            "tag": spec["tag"],
            "desc": spec["desc"],
            "status": spec["status"],
            "has_water": bool(spec["has_water"]),
        }
        if spec["id"] in by_id:
            existing_maps[by_id[spec["id"]]] = entry
        else:
            existing_maps.append(entry)
            by_id[spec["id"]] = len(existing_maps) - 1
            added += 1

    data["maps"] = existing_maps
    manifest_path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return len(existing_maps), added


def _build_base_osm_spec_c11(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c11_{mid}"
    dem_pipe.MAP_GEO_SPECS[mid] = (
        float(spec["lat"]),
        float(spec["lon"]),
        spec["terrain_archetype"],
        spec["biome"],
        reg_key,
    )
    dem_pipe.REGIONS[reg_key] = {
        "lat": float(spec["lat"]),
        "lon": float(spec["lon"]),
        "query_osm": False,
        "places": list(spec["town_names"]),
        "roads": list(spec["roads"]),
        "landmarks": list(spec["landmarks"]),
        "landmark_meshes": list(spec["landmark_meshes"]),
        "civil_meshes": list(spec["civil_meshes"]),
    }
    osm_cache = {
        reg_key: {
            "places": list(spec["town_names"]),
            "roads": list(spec["roads"]),
            "landmarks": list(spec["landmarks"]),
        }
    }
    map_info = {
        "map_id": mid,
        "display_name": spec["name"],
        "theme": spec["theme"],
        "has_water": bool(spec["has_water"]),
    }
    return dem_pipe.build_map_osm_json(map_info, osm_cache)


def build_c11_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec_c11(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, c6._seed_rng(f"c11::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, c6._seed_rng(f"c11::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, c6._seed_rng(f"c11::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, c6._seed_rng(f"c11::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, c6._seed_rng(f"c11_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    c6._guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)
    c10._guarantee_c10_c3_required(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + c6._seed_rng(f"c11::cnt::{mid}").randint(0, 4)
    target_base = max(24, min(len(base_props), target_total - len(c3_props)))
    if len(base_props) > target_base:
        keep: List[Dict[str, Any]] = []
        counts: Counter[str] = Counter()
        remainder: List[Dict[str, Any]] = []
        for p in base_props:
            kind = p["prop"]
            if counts[kind] < 3:
                keep.append(p)
                counts[kind] += 1
            else:
                remainder.append(p)
        base_props = keep + remainder[: max(0, target_base - len(keep))]

    combined_props = base_props + c3_props
    while len(combined_props) > 44:
        c = Counter(p["prop"] for p in combined_props)
        removable = [i for i, p in enumerate(combined_props) if c[p["prop"]] > 3]
        if not removable:
            break
        combined_props.pop(removable[-1])

    if len(combined_props) < 40:
        lamp_mesh = c2_enrich.PROP_MESH_MAP["streetlamp"]
        used_xy = [(float(p["x"]), float(p["y"])) for p in combined_props]
        has_water = bool(osm_spec["has_water"])
        for pl in polylines:
            for sx, sy, yaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=1550.0):
                if len(combined_props) >= 40:
                    break
                nx = -math.sin(math.radians(yaw)) * 280.0
                ny = math.cos(math.radians(yaw)) * 280.0
                px, py = sx + nx, sy + ny
                if c3_enrich._is_clear_c3(
                    px, py, has_water, buildings, hero_pos, used_xy,
                    min_bld_dist=520.0, min_hero_dist=1000.0, min_prop_dist=420.0, min_water_x=2600.0,
                ):
                    combined_props.append({
                        "prop": "streetlamp",
                        "mesh": lamp_mesh,
                        "x": round(px, 1),
                        "y": round(py, 1),
                        "yaw": round((yaw + 90.0) % 360.0, 1),
                        "scale": 1.0,
                    })
                    used_xy.append((px, py))
            if len(combined_props) >= 40:
                break

    osm_spec["street_props"] = combined_props
    return osm_spec


def build_maps_and_minimaps(minimaps_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    total_manifest_maps, added = update_manifest_c11(MANIFEST_PATH)
    print(f"[C11 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C11_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C11_MAPS:
        mid = spec["id"]
        osm_spec = build_c11_enriched_osm(spec)
        c6.validate_c6_osm(osm_spec)

        json_path = MAPS_DIR / f"{mid}_osm.json"
        json_path.write_text(json.dumps(osm_spec, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        mm_path = minimaps_dir / f"T_Minimap_{mid}.png"
        mm_info = dem_pipe.render_minimap_512(osm_spec, fields[osm_spec["terrain_archetype"]], mm_path)
        c6.verify_png_ihdr(mm_path, 512, 512)

        b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
        sp_cnt = len(osm_spec["street_props"])
        records.append({
            "map_id": mid,
            "hero_landmark": osm_spec["hero_landmark"],
            "hero_landmark_pos": osm_spec["hero_landmark_pos"],
            "terrain_archetype": osm_spec["terrain_archetype"],
            "buildings": b_cnt,
            "polylines": len(osm_spec["road_polylines"]),
            "street_props": sp_cnt,
            "minimap_bytes": mm_info["bytes"],
        })
        print(
            f"  [OK] {mid:22s} | hero={osm_spec['hero_landmark']:20s} pos={osm_spec['hero_landmark_pos']} "
            f"| blds={b_cnt} | props={sp_cnt} | minimap={mm_info['bytes']:,d}B",
            flush=True,
        )

    total_osm = len(list(MAPS_DIR.glob("*_osm.json")))
    total_mm = len(list(minimaps_dir.glob("T_Minimap_*.png")))
    elapsed = round(time.perf_counter() - t0, 2)
    print(f"[C11 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {
        "manifest_maps": total_manifest_maps,
        "total_osm": total_osm,
        "total_minimaps": total_mm,
        "maps": records,
    }


# ==============================================================================
# PART 3: 4 Crisp 2048x2048 PBR Environment & Monument Skin Sets (12 PNGs)
# ==============================================================================

def gen_env_urban_stucco_brick(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Weathered warm European/Mediterranean cracked plaster over exposed brick patches, rainwater streaks & mortar relief."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    n_spall = c2_skins.fbm(u1, v1, 5, 4, seed=11101)
    n_plaster = c2_skins.fbm(u1, v1, 22, 4, seed=11102)
    n_crack = c2_skins.fbm(u1, v1, 14, 3, seed=11103)
    n_streak = c2_skins.fbm(u1, v1, 16, 3, seed=11104, base_py=3)
    n_grain = c2_skins.fbm(u1, v1, 96, 2, seed=11105)

    # Running-bond weathered clay brick course underneath plaster
    cols, rows = 10, 22
    row_i = np.floor(v1 * rows).astype(np.int32)
    u_stagger = (u1 + (0.5 / cols) * (row_i % 2)) % 1.0
    col_i = np.floor(u_stagger * cols).astype(np.int32) % cols
    fx = (u_stagger * cols) % 1.0
    fy = (v1 * rows) % 1.0
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    mortar_mask = np.clip(1.0 - np.minimum(dx * 0.55, dy) / 0.085, 0.0, 1.0)
    brick_var = (((col_i * 41 + row_i * 79) % 23) / 22.0).astype(np.float32)

    c_brick_a = np.array([0.46, 0.24, 0.17], dtype=np.float32)
    c_brick_b = np.array([0.36, 0.19, 0.14], dtype=np.float32)
    c_mortar  = np.array([0.47, 0.43, 0.37], dtype=np.float32)
    brick_col = c_brick_a * (1.0 - 0.55 * brick_var[..., None]) + c_brick_b * (0.55 * brick_var[..., None])
    brick_col *= (0.86 + 0.26 * n_grain[..., None])
    brick_col = brick_col * (1.0 - mortar_mask[..., None]) + c_mortar * mortar_mask[..., None]

    # Spalled plaster mask: irregular exposed brick patches concentrated toward lower wall & random patches
    spall_field = n_spall * 0.72 + n_plaster * 0.28 + 0.18 * np.clip((v1 - 0.65) * 2.5, 0.0, 1.0)
    plaster_mask = np.clip((0.56 - spall_field) * 18.0, 0.0, 1.0)
    plaster_lip = np.clip(1.0 - np.abs(spall_field - 0.56) / 0.025, 0.0, 1.0)

    # Warm European ochre-sandstone plaster + hairline crazing cracks
    c_stucco_a = np.array([0.64, 0.55, 0.42], dtype=np.float32)
    c_stucco_b = np.array([0.54, 0.45, 0.34], dtype=np.float32)
    stucco_col = c_stucco_a * (1.0 - 0.45 * n_plaster[..., None]) + c_stucco_b * (0.45 * n_plaster[..., None])
    stucco_col *= (0.91 + 0.16 * n_grain[..., None])

    craze = np.exp(-((np.abs(n_crack - 0.50) / 0.0085) ** 2)) * plaster_mask
    stucco_col *= (1.0 - 0.42 * craze[..., None])

    # Subtle rainwater streaks descending down plaster & brick
    streaks = np.clip((n_streak - 0.54) * 2.2, 0.0, 0.34)
    col = brick_col * (1.0 - plaster_mask[..., None]) + stucco_col * plaster_mask[..., None]
    col = col * (1.0 - 0.36 * plaster_lip[..., None])
    col = col * (1.0 - streaks[..., None]) + np.array([0.24, 0.21, 0.18], dtype=np.float32) * streaks[..., None]

    brick_h = (1.0 - mortar_mask) * (0.55 + 0.25 * n_grain) - 0.42 * mortar_mask
    stucco_h = 0.88 + 0.14 * n_plaster + 0.08 * n_grain - 0.52 * craze
    h_map = brick_h * (1.0 - plaster_mask) + stucco_h * plaster_mask + 0.22 * plaster_lip

    ao = np.clip(
        0.95 - 0.44 * mortar_mask * (1.0 - plaster_mask) - 0.38 * plaster_lip - 0.28 * craze - 0.16 * streaks,
        0.26, 1.0,
    )
    rough = np.clip(
        (0.86 * (1.0 - plaster_mask) + 0.80 * plaster_mask) - 0.16 * streaks + 0.06 * (n_grain - 0.5),
        0.54, 0.94,
    )
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.6), c2_skins.pack_arm(ao, rough, metal)


def gen_env_foliage_pine_needles(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Deep natural spruce/pine conifer needle clusters with subtle sunlight tips & organic dark shadow micro-depth."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    n_canopy = c2_skins.fbm(u1, v1, 6, 4, seed=11201)
    n_cluster = c2_skins.fbm(u1, v1, 18, 4, seed=11202)
    n_fine = c2_skins.fbm(u1, v1, 64, 3, seed=11203)
    n_tips = c2_skins.fbm(u1, v1, 12, 3, seed=11204)

    # Synthesize 4 periodic directional conifer needle spray layers at distinct angles
    # (periodic integer wavevectors so texture tiles seamlessly at 2048x2048)
    spray_acc = np.zeros((h_sz, w_sz), dtype=np.float32)
    tip_acc = np.zeros((h_sz, w_sz), dtype=np.float32)
    shadow_acc = np.ones((h_sz, w_sz), dtype=np.float32)

    layers = (
        (140.0,  36.0, 14.0, 0.42, 11211),
        (-112.0, 96.0, 18.0, 0.52, 11212),
        (52.0,  160.0, 22.0, 0.48, 11213),
        (-48.0, -144.0, 16.0, 0.45, 11214),
    )
    for kx, ky, b_freq, thresh, lseed in layers:
        l_noise = c2_skins.fbm(u1, v1, int(b_freq), 3, seed=lseed)
        phase = (u1 * kx + v1 * ky) * np.float32(2.0 * np.pi) + l_noise * np.float32(4.2)
        needles = np.clip(0.5 + 0.5 * np.sin(phase), 0.0, 1.0) ** 1.6
        bough_mask = np.clip((l_noise - thresh) * 6.5, 0.0, 1.0)
        layer_val = needles * bough_mask
        spray_acc = np.maximum(spray_acc, layer_val)
        tip_acc = np.maximum(tip_acc, layer_val * np.clip((l_noise - 0.58) * 4.5, 0.0, 1.0))
        shadow_acc *= (1.0 - 0.25 * (1.0 - bough_mask))

    # Rich boreal spruce/pine palette (balanced luminance inside [0.16, 0.52])
    c_deep_shadow = np.array([0.08, 0.13, 0.07], dtype=np.float32)
    c_spruce_mid  = np.array([0.16, 0.27, 0.14], dtype=np.float32)
    c_pine_needle = np.array([0.24, 0.37, 0.18], dtype=np.float32)
    c_sun_tip     = np.array([0.42, 0.53, 0.26], dtype=np.float32)
    c_twig_bark   = np.array([0.28, 0.20, 0.13], dtype=np.float32)

    col = c6._broadcast_rgb(tuple(c_spruce_mid), h_sz, w_sz)
    m_dark = np.clip((0.46 - n_canopy) * 3.8 + (1.0 - spray_acc) * 0.65, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_dark) + c_deep_shadow * m_dark
    m_needle = np.clip(spray_acc * (0.6 + 0.4 * n_fine), 0.0, 1.0)[..., None]
    col = col * (1.0 - m_needle) + c_pine_needle * m_needle

    # Sunlit new-growth tips on raised upper boughs
    sun_m = np.clip(tip_acc * np.clip((n_tips - 0.36) * 2.8, 0.0, 1.0), 0.0, 0.85)[..., None]
    col = col * (1.0 - sun_m) + c_sun_tip * sun_m

    # Subtle woody twig ribs peeking between bough clusters
    twig_m = np.exp(-(((np.abs(n_cluster - 0.50)) / 0.015) ** 2)) * (1.0 - 0.6 * spray_acc)
    col = col * (1.0 - twig_m[..., None]) + c_twig_bark * twig_m[..., None]
    col *= (0.86 + 0.24 * n_fine[..., None])

    h_map = 0.68 * spray_acc + 0.24 * n_fine + 0.22 * sun_m[..., 0] + 0.18 * twig_m - 0.36 * (1.0 - shadow_acc)
    ao = np.clip(0.94 * shadow_acc - 0.32 * (1.0 - spray_acc) * (1.0 - n_cluster), 0.22, 1.0)
    rough = np.clip(0.84 - 0.14 * sun_m[..., 0] + 0.08 * (n_fine - 0.5), 0.64, 0.94)
    metal = np.full((h_sz, w_sz), 0.01, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.9), c2_skins.pack_arm(ao, rough, metal)


def gen_env_hesco_sandbag_canvas(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Woven tan polypropylene Hesco gabion wire-mesh grid over compacted earth fill & stacked canvas sandbags."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    n_earth = c2_skins.fbm(u1, v1, 20, 4, seed=11301)
    n_pebble = c2_skins.fbm(u1, v1, 64, 3, seed=11302)
    n_dust = c2_skins.fbm(u1, v1, 10, 3, seed=11303)

    # Coarse woven polypropylene / burlap canvas weave
    wx = np.sin(u1 * np.float32(2.0 * np.pi * 240.0))
    wy = np.sin(v1 * np.float32(2.0 * np.pi * 240.0))
    canvas_weave = (0.5 + 0.25 * wx + 0.25 * wy + 0.18 * (wx * wy)).astype(np.float32)

    # Stacked sandbag pillowed courses in lower/mid zones (v >= 0.48) vs Hesco geotextile + earth fill (v < 0.48)
    sb_zone = (v1 >= 0.48).astype(np.float32)
    cols, rows = 4, 12
    row_i = np.floor(v1 * rows).astype(np.int32)
    u_stagger = (u1 + (0.5 / cols) * (row_i % 2)) % 1.0
    fx = (u_stagger * cols) % 1.0
    fy = (v1 * rows) % 1.0
    pillow = np.sin(fx * np.float32(math.pi)) ** 0.55 * np.sin(fy * np.float32(math.pi)) ** 0.55
    bag_crease = np.clip(1.0 - np.minimum(np.minimum(fx, 1.0 - fx) * 1.4, np.minimum(fy, 1.0 - fy)) / 0.11, 0.0, 1.0)
    bag_fold = 0.5 + 0.5 * np.sin((fx * 3.0 + fy * 1.5) * np.float32(2.0 * np.pi) + n_dust * 3.0)

    c_tan_geo = np.array([0.55, 0.49, 0.37], dtype=np.float32)
    c_khaki   = np.array([0.48, 0.42, 0.31], dtype=np.float32)
    c_earth   = np.array([0.38, 0.31, 0.22], dtype=np.float32)

    geo_col = c_tan_geo * (0.88 + 0.18 * canvas_weave[..., None]) * (0.92 + 0.16 * n_dust[..., None])
    # Exposed compacted earth fill strip along top Hesco rim (v < 0.16)
    earth_band = np.clip((0.18 - v1) * 16.0 + (n_earth - 0.52) * 2.5, 0.0, 1.0) * (1.0 - sb_zone)
    earth_col = c_earth * (0.82 + 0.36 * n_pebble[..., None])
    geo_col = geo_col * (1.0 - earth_band[..., None]) + earth_col * earth_band[..., None]

    bag_col = (c_khaki * 0.6 + c_tan_geo * 0.4) * (0.86 + 0.20 * canvas_weave[..., None] + 0.08 * bag_fold[..., None])
    bag_col *= (1.0 - 0.40 * bag_crease[..., None])

    col = geo_col * (1.0 - sb_zone[..., None]) + bag_col * sb_zone[..., None]

    # Galvanized steel Hesco welded wire-mesh grid across the entire gabion face (periodic 12x12 grid)
    grid_n = 12.0
    gx_d = np.abs(((u1 * grid_n) % 1.0) - 0.5) / grid_n
    gy_d = np.abs(((v1 * grid_n) % 1.0) - 0.5) / grid_n
    wire_r = 0.0062
    wire_u = np.clip(1.0 - (gx_d / wire_r) ** 2, 0.0, 1.0)
    wire_v = np.clip(1.0 - (gy_d / wire_r) ** 2, 0.0, 1.0)
    wire_mask = np.maximum(wire_u, wire_v) * (1.0 - 0.65 * sb_zone)
    wire_col = np.array([0.52, 0.54, 0.56], dtype=np.float32) * (0.85 + 0.25 * n_dust[..., None])

    # Wire shadow cast slightly onto backing geotextile
    wire_shadow = np.maximum(
        np.roll(wire_mask, 8, axis=0),
        np.roll(wire_mask, 8, axis=1),
    ) * (1.0 - wire_mask) * 0.35

    col = col * (1.0 - wire_shadow[..., None])
    col = col * (1.0 - wire_mask[..., None]) + wire_col * wire_mask[..., None]

    # Dust grime near base
    base_dust = np.clip((n_dust - 0.38) * 1.4 * np.clip((v1 - 0.72) * 3.5, 0.0, 1.0), 0.0, 0.28)
    col = col * (1.0 - base_dust[..., None]) + c_earth * base_dust[..., None]

    h_backing = (
        (0.32 * canvas_weave + 0.35 * n_pebble * earth_band) * (1.0 - sb_zone)
        + (0.58 * pillow + 0.24 * canvas_weave + 0.10 * bag_fold - 0.52 * bag_crease) * sb_zone
    )
    h_map = h_backing + 0.85 * wire_mask
    ao = np.clip(0.95 - 0.36 * bag_crease * sb_zone - 0.32 * wire_shadow - 0.14 * base_dust, 0.28, 1.0)
    rough = np.clip(
        (0.84 + 0.07 * (n_pebble - 0.5)) * (1.0 - wire_mask) + 0.34 * wire_mask,
        0.28, 0.94,
    )
    metal = np.clip(0.02 * (1.0 - wire_mask) + 0.82 * wire_mask, 0.02, 0.84)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.7), c2_skins.pack_arm(ao, rough, metal)


def gen_hero_white_marble_dome(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Luminous ivory-white Agra marble ashlar blocks with subtle gold-grey mineral veining & delicate carved panel molding."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    n_warp = c2_skins.fbm(u1, v1, 6, 4, seed=11401)
    n_vein = c2_skins.fbm(u1, v1, 14, 4, seed=11402)
    n_micro = c2_skins.fbm(u1, v1, 48, 3, seed=11403)
    n_patina = c2_skins.fbm(u1, v1, 10, 3, seed=11404)

    # Staggered Agra marble ashlar masonry block grid
    cols, rows = 8, 16
    row_i = np.floor(v1 * rows).astype(np.int32)
    u_stagger = (u1 + (0.5 / cols) * (row_i % 2)) % 1.0
    col_i = np.floor(u_stagger * cols).astype(np.int32) % cols
    fx = (u_stagger * cols) % 1.0
    fy = (v1 * rows) % 1.0
    dx = np.minimum(fx, 1.0 - fx)
    dy = np.minimum(fy, 1.0 - fy)
    seam_mask = np.clip(1.0 - np.minimum(dx * 0.55, dy) / 0.028, 0.0, 1.0)
    block_var = (((col_i * 37 + row_i * 61) % 19) / 18.0).astype(np.float32)

    # Subtle gold-grey mineral veining warped across ashlar blocks
    vein_wave = np.sin((u1 * 3.0 + v1 * 2.0) * np.float32(2.0 * np.pi) + n_warp * np.float32(7.5) + block_var * 0.8)
    vein_line = np.exp(-((np.abs(vein_wave) / 0.16) ** 2)) * (0.45 + 0.55 * n_vein)
    fine_vein = np.exp(-((np.abs(n_vein - 0.50) / 0.022) ** 2))

    # Balanced ivory-white Agra marble albedo (luminance ~0.48-0.51 inside [0.16, 0.52] so UE5 ACES doesn't clip)
    c_ivory = np.array([0.55, 0.53, 0.49], dtype=np.float32)
    c_cream = np.array([0.52, 0.49, 0.44], dtype=np.float32)
    c_vein  = np.array([0.41, 0.39, 0.35], dtype=np.float32)
    c_gold_v = np.array([0.50, 0.44, 0.34], dtype=np.float32)

    col = c_ivory * (1.0 - 0.25 * block_var[..., None]) + c_cream * (0.25 * block_var[..., None])
    col *= (0.95 + 0.09 * n_micro[..., None])
    col = col * (1.0 - 0.34 * vein_line[..., None]) + c_vein * (0.34 * vein_line[..., None])
    col = col * (1.0 - 0.28 * fine_vein[..., None]) + c_gold_v * (0.28 * fine_vein[..., None])

    # Delicate carved Mughal panel molding frame band (v in [0.70..0.92])
    m1_in, m1_gr = c6._rect_hatch(u1, v1, 0.06, 0.46, 0.72, 0.90, seam_w=0.0050)
    m2_in, m2_gr = c6._rect_hatch(u1, v1, 0.54, 0.94, 0.72, 0.90, seam_w=0.0050)
    m3_in, m3_gr = c6._rect_hatch(u1, v1, 0.11, 0.41, 0.75, 0.87, seam_w=0.0040)
    m4_in, m4_gr = c6._rect_hatch(u1, v1, 0.59, 0.89, 0.75, 0.87, seam_w=0.0040)
    carve_gr = np.clip(m1_gr + m2_gr + m3_gr + m4_gr, 0.0, 1.0)
    carve_in = np.clip(m1_in + m2_in - 0.5 * (m3_in + m4_in), 0.0, 1.0)

    # Subtle stone weathering & mortar joints
    all_gr = np.clip(seam_mask * 0.82 + carve_gr, 0.0, 1.0)
    col *= (1.0 - 0.28 * all_gr[..., None])
    patina = np.clip((n_patina - 0.55) * 1.4, 0.0, 0.16)
    col = col * (1.0 - patina[..., None]) + np.array([0.42, 0.40, 0.36], dtype=np.float32) * patina[..., None]

    h_map = 0.22 * n_micro + 0.14 * carve_in - 0.58 * all_gr - 0.08 * vein_line
    ao = np.clip(0.97 - 0.34 * all_gr - 0.10 * patina, 0.42, 1.0)
    rough = np.clip(0.34 + 0.10 * (1.0 - n_micro) + 0.22 * all_gr + 0.12 * patina, 0.24, 0.72)
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=2.9), c2_skins.pack_arm(ao, rough, metal)


C11_SKIN_GENERATORS = {
    "Env_Urban_Stucco_Brick":   gen_env_urban_stucco_brick,
    "Env_Foliage_Pine_Needles": gen_env_foliage_pine_needles,
    "Env_Hesco_Sandbag_Canvas": gen_env_hesco_sandbag_canvas,
    "Hero_White_Marble_Dome":   gen_hero_white_marble_dome,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C11_SKIN_GENERATORS.items():
        ts = time.perf_counter()
        d_u8, n_u8, arm_u8 = fn(u1, v1)
        lum = c2_skins.mean_luminance(d_u8)
        if not (0.16 <= lum <= 0.52):
            raise RuntimeError(f"{name}: mean_luminance={lum:.4f} outside [0.16, 0.52]")

        mean_rough = float(np.mean(arm_u8[..., 1].astype(np.float32) / 255.0))
        mean_metal = float(np.mean(arm_u8[..., 2].astype(np.float32) / 255.0))

        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"

        b_d = c2_skins.write_rgb_png(d_path, d_u8)
        b_n = c2_skins.write_rgb_png(n_path, n_u8)
        b_arm = c2_skins.write_rgb_png(arm_path, arm_u8)
        for p in (d_path, n_path, arm_path):
            c6.verify_png_ihdr(p, size, size)

        dt = round(time.perf_counter() - ts, 2)
        records.append({
            "name": name,
            "size": size,
            "mean_luminance": round(lum, 4),
            "mean_roughness": round(mean_rough, 4),
            "mean_metallic": round(mean_metal, 4),
            "D_bytes": b_d,
            "N_bytes": b_n,
            "ARM_bytes": b_arm,
            "sec": dt,
        })
        print(
            f"  [OK] {name:30s} ({size}x{size} | lum={lum:.3f} rough={mean_rough:.2f} metal={mean_metal:.2f} | "
            f"D={b_d:,d}B, N={b_n:,d}B, ARM={b_arm:,d}B) in {dt}s",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == len(C11_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle11_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle11_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    if args.only in ("all", "landmarks"):
        build_landmarks(Path(args.landmarks_dir).resolve())
    if args.only in ("all", "maps"):
        build_maps_and_minimaps(Path(args.minimaps_dir).resolve())
    if args.only in ("all", "skins"):
        build_skins_2k(Path(args.skins_dir).resolve(), size=args.skin_size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
