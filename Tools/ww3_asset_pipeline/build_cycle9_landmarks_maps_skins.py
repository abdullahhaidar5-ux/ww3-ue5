#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 9 Global Hero Landmarks, 6 New World Maps (132 Total!) & 2K Officer Uniform Skins
========================================================================================================
Unified, idempotent builder for Cycle 9 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, metric box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle9_Landmarks\\:
       - SM_WW3_Hero_StatueLiberty.glb      (~48m tall, ~28m star base | Mat_Hero_Concrete, Mat_Hero_Limestone, Mat_Hero_Copper)
       - SM_WW3_Hero_AcropolisParthenon.glb (~46m x 24m x 22m tall    | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_SagradaTowers.glb      (~32m x 22m x 52m tall    | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Glass)
       - SM_WW3_Hero_ChichenPyramid.glb     (~46m x 46m x 30m tall    | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
  2. Add 6 New Real-World Global Maps (88 -> 94 canonical / 126 -> 132 total OSM maps & minimaps):
       - Content/Data/ww3_spec_manifest.json (preserving all existing 88 maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (126 -> 132 OSM maps, full Cycle-3/8-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs, 132 total)
  3. 4 Weathered 2048x2048 PBR Officer Uniform Skin Sets (12 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle9_Skins2K\\:
       - Leader_West_OCP_Multicam
       - Leader_East_EMR_Digiflora
       - Leader_Axis_Desert_Officer
       - Leader_Pac_Type21_Camo

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle9_landmarks_maps_skins.py -- --only all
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
import build_cycle8_landmarks_maps_skins as c8  # noqa: E402
import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle9_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle9_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

SKIN_SIZE = 2048

# Register oxidized verdigris patina copper for Statue of Liberty while preserving existing palette
c6.HERO_MAT_PALETTE["Mat_Hero_Copper"] = ((0.33, 0.57, 0.49, 1.0), 0.28, 0.68, 0.42)


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 9 Hero Landmarks, 6 Global Maps & 4 2K Officer Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

class Cycle9HeroBuilder(c8.Cycle8HeroBuilder):
    """Extends Cycle 8 HeroBuilder with star bastions, parabolic towers, and classical gable pediments."""

    def star_prism(
        self,
        cx: float,
        cy: float,
        z_bot: float,
        points: int,
        r_outer: float,
        r_inner: float,
        h: float,
        mat: int = 0,
        rz: float = 0.0,
        smooth: bool = False,
    ) -> None:
        """Build a closed N-pointed star polygon prism (e.g., Fort Wood 11-point bastion)."""
        n_ring = points * 2
        bot_verts = []
        top_verts = []
        rz_rad = math.radians(rz)
        for k in range(n_ring):
            ang = rz_rad + k * (math.pi / points)
            rad = r_outer if (k % 2 == 0) else r_inner
            px = cx + rad * math.cos(ang)
            py = cy + rad * math.sin(ang)
            bot_verts.append(self.bm.verts.new((px, py, z_bot)))
            top_verts.append(self.bm.verts.new((px, py, z_bot + h)))

        bot_center = self.bm.verts.new((cx, cy, z_bot))
        top_center = self.bm.verts.new((cx, cy, z_bot + h))
        faces = []
        for k in range(n_ring):
            kn = (k + 1) % n_ring
            faces.append(self.bm.faces.new([bot_center, bot_verts[kn], bot_verts[k]]))
            faces.append(self.bm.faces.new([top_center, top_verts[k], top_verts[kn]]))
            faces.append(self.bm.faces.new([bot_verts[k], bot_verts[kn], top_verts[kn], top_verts[k]]))
        for f in faces:
            f.material_index = mat
            f.smooth = smooth

    def gable_prism(
        self,
        cx: float,
        cy: float,
        z_bot: float,
        length_x: float,
        width_y: float,
        peak_h: float,
        mat: int = 0,
        rz: float = 0.0,
        smooth: bool = False,
    ) -> None:
        """Build a solid triangular gable prism extruded along local X with triangular faces at ±length_x/2."""
        hx = length_x * 0.5
        hy = width_y * 0.5
        pts = [
            (-hx, -hy, 0.0),
            (-hx,  hy, 0.0),
            (-hx,  0.0, peak_h),
            ( hx, -hy, 0.0),
            ( hx,  hy, 0.0),
            ( hx,  0.0, peak_h),
        ]
        vs = [self.bm.verts.new(p) for p in pts]
        faces = [
            self.bm.faces.new([vs[0], vs[2], vs[1]]),
            self.bm.faces.new([vs[3], vs[4], vs[5]]),
            self.bm.faces.new([vs[0], vs[1], vs[4], vs[3]]),
            self.bm.faces.new([vs[0], vs[3], vs[5], vs[2]]),
            self.bm.faces.new([vs[1], vs[2], vs[5], vs[4]]),
        ]
        for f in faces:
            f.material_index = mat
            f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=vs)

    def parabolic_tower(
        self,
        cx: float,
        cy: float,
        z_bot: float,
        z_top: float,
        r_bot: float,
        r_top: float,
        sides: int = 12,
        tiers: int = 8,
        mat: int = 0,
        smooth: bool = True,
    ) -> None:
        """Build a smooth Gaudi-style tapered parabolic stone tower body from z_bot to z_top."""
        dz = (z_top - z_bot) / max(1, tiers)
        for i in range(tiers):
            t0 = i / float(tiers)
            t1 = (i + 1) / float(tiers)
            # Gentle convex parabolic taper narrowing cleanly toward summit
            r0 = r_top + (r_bot - r_top) * ((1.0 - t0) ** 0.72)
            r1 = r_top + (r_bot - r_top) * ((1.0 - t1) ** 0.72)
            self.cyl(cx, cy, z_bot + (i + 0.5) * dz, r0, r1, dz + 2.0, segs=sides, mat=mat, smooth=smooth)


def build_hero_statue_liberty(b: Cycle9HeroBuilder) -> None:
    """~48m tall, ~28m wide star base Statue of Liberty: 11-point Fort Wood bastion, colonnade pedestal, robed copper figure, 7-ray crown, tablet & blazing torch."""
    M_CONCRETE, M_LIME, M_COPPER = 0, 1, 2

    # 1. 11-Point Star Fort Wood Stone Masonry Bastion Base (~28m diameter = 2800 cm, z = 0 -> 520 cm)
    b.star_prism(0.0, 0.0, 0.0, points=11, r_outer=1400.0, r_inner=980.0, h=110.0, mat=M_CONCRETE, rz=90.0)
    b.star_prism(0.0, 0.0, 110.0, points=11, r_outer=1320.0, r_inner=925.0, h=355.0, mat=M_LIME, rz=90.0)
    b.star_prism(0.0, 0.0, 465.0, points=11, r_outer=1355.0, r_inner=950.0, h=55.0, mat=M_CONCRETE, rz=90.0)
    # Recessed casemate gunport blocks along the 11 star facets + inner fort terrace deck
    for k in range(11):
        ang = math.radians(90.0 + k * (360.0 / 11.0))
        b.box(math.cos(ang) * 1070.0, math.sin(ang) * 1070.0, 290.0, 120.0, 160.0, 150.0, mat=M_CONCRETE, rz=math.degrees(ang))
    b.cyl(0.0, 0.0, 520.0, 860.0, 850.0, 40.0, segs=22, mat=M_CONCRETE)
    # Monumental Fort Wood approach stairs on +Y and -Y
    for sgn in (-1.0, 1.0):
        for st in range(6):
            sz = 45.0 + st * 75.0
            sy = sgn * (1120.0 - st * 48.0)
            b.box(0.0, sy, sz * 0.5, 420.0, 62.0, sz, mat=M_CONCRETE)

    # 2. Tall Classical Granite Pedestal with Recessed Colonnade Balconies (z = 540 -> 2440 cm)
    # Lower stepped granite foundation plinth
    b.frustum(0.0, 0.0, 540.0, 1140.0, 1140.0, 1020.0, 1020.0, 280.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 845.0, 1050.0, 1050.0, 50.0, mat=M_LIME)

    # Main battered classical pedestal shaft (z = 870 -> 1740 cm)
    b.frustum(0.0, 0.0, 870.0, 940.0, 940.0, 810.0, 810.0, 870.0, mat=M_LIME)
    # Corner rusticated piers & recessed copper commemorative shield plaques on all 4 faces
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 425.0, sy * 425.0, 1305.0, 150.0, 150.0, 860.0, mat=M_CONCRETE)
    for ang_d in (0.0, 90.0, 180.0, 270.0):
        rad = math.radians(ang_d)
        b.box(math.cos(rad) * 442.0, math.sin(rad) * 442.0, 1310.0, 22.0, 240.0, 320.0, mat=M_COPPER, rz=ang_d)
        b.box(math.cos(rad) * 452.0, math.sin(rad) * 452.0, 1020.0, 26.0, 360.0, 90.0, mat=M_CONCRETE, rz=ang_d)

    # Lower balcony cornice ring (z = 1740 -> 1810 cm)
    b.box(0.0, 0.0, 1775.0, 910.0, 910.0, 70.0, mat=M_CONCRETE)

    # Recessed Colonnade Balconies Tier (z = 1810 -> 2120 cm)
    b.box(0.0, 0.0, 1965.0, 670.0, 670.0, 310.0, mat=M_CONCRETE)
    # Corner pilasters + 3 colonnade columns on each of the 4 balcony faces
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 385.0, sy * 385.0, 1965.0, 115.0, 115.0, 310.0, mat=M_LIME)
    for off in (-205.0, 0.0, 205.0):
        for sy in (-395.0, 395.0):
            b.cyl(off, sy, 1965.0, 30.0, 26.0, 300.0, 10, mat=M_LIME)
        for sx in (-395.0, 395.0):
            b.cyl(sx, off, 1965.0, 30.0, 26.0, 300.0, 10, mat=M_LIME)

    # Upper observation balcony deck, copper railings & statue plinth (z = 2120 -> 2440 cm)
    b.box(0.0, 0.0, 2155.0, 900.0, 900.0, 70.0, mat=M_CONCRETE)
    for sx in (-432.0, 432.0):
        b.box(sx, 0.0, 2225.0, 16.0, 864.0, 70.0, mat=M_COPPER)
    for sy in (-432.0, 432.0):
        b.box(0.0, sy, 2225.0, 864.0, 16.0, 70.0, mat=M_COPPER)
    b.frustum(0.0, 0.0, 2190.0, 650.0, 650.0, 510.0, 510.0, 250.0, mat=M_LIME)

    # 3. Sculpted Copper-Patina Robed Figure (z = 2440 -> 4800 cm = 48.0m)
    # Flowing classical stola/chiton gown tiers
    robe_tiers = [
        (2440.0, 240.0, 215.0, 360.0),
        (2800.0, 215.0, 192.0, 340.0),
        (3140.0, 192.0, 175.0, 300.0),
        (3440.0, 175.0, 192.0, 260.0),
    ]
    for z0, r0, r1, h in robe_tiers:
        b.cyl(0.0, 0.0, z0 + h * 0.5, r0, r1, h, 14, mat=M_COPPER, smooth=False)

    # Sculpted vertical classical robe folds & diagonal over-shoulder himation mantle sash
    for k in range(10):
        ang = k * (math.pi / 5.0)
        rx = math.cos(ang) * 194.0
        ry = math.sin(ang) * 176.0
        b.box(rx, ry, 2980.0, 28.0, 42.0, 1060.0, mat=M_COPPER, rz=math.degrees(ang))
    # Trailing gown sweep & diagonal chest mantle
    b.box(15.0, 45.0, 2500.0, 460.0, 480.0, 120.0, mat=M_COPPER)
    b.strut((-165.0, -90.0, 3620.0), (165.0, -140.0, 3020.0), 62.0, mat=M_COPPER, segs=10)

    # Broad classical shoulders & upper chest (z = 3600..3740 cm)
    b.box(0.0, 0.0, 3655.0, 410.0, 225.0, 155.0, mat=M_COPPER)

    # Neck, Sculpted Head (facing -Y) & Iconic 7-Ray Spiked Crown (z = 3730 -> 4035 cm)
    b.cyl(0.0, -8.0, 3765.0, 74.0, 64.0, 95.0, 12, mat=M_COPPER)
    b.cyl(0.0, -18.0, 3885.0, 92.0, 96.0, 175.0, 12, mat=M_COPPER, smooth=False)
    b.box(0.0, -88.0, 3875.0, 96.0, 68.0, 125.0, mat=M_COPPER)
    b.box(0.0, -124.0, 3882.0, 24.0, 30.0, 52.0, mat=M_COPPER)  # nose
    b.box(0.0, -110.0, 3922.0, 88.0, 32.0, 22.0, mat=M_COPPER)  # brow
    b.cyl(0.0, 52.0, 3875.0, 56.0, 44.0, 95.0, 10, mat=M_COPPER)  # classical hair bun
    # Diadem band + 7 unmistakable radiating crown rays!
    b.cyl(0.0, -18.0, 3958.0, 106.0, 106.0, 26.0, 14, mat=M_COPPER)
    for ray_i in range(-3, 4):
        ang_r = math.radians(ray_i * 23.0)
        sx_r = math.sin(ang_r)
        cz_r = math.cos(ang_r)
        p0 = (sx_r * 92.0, -68.0, 3966.0)
        p1 = (sx_r * 208.0, -108.0, 3966.0 + cz_r * 112.0)
        b.strut(p0, p1, 11.0, mat=M_COPPER, segs=6)
        b.cyl(p1[0], p1[1], p1[2], 9.0, 2.5, 42.0, 6, mat=M_COPPER, ry=ray_i * 23.0)

    # Left Arm Cradling the Tabula Ansata Tablet (x = +195..+255, z = 3350..3660 cm)
    b.strut((190.0, -10.0, 3630.0), (240.0, -65.0, 3420.0), 58.0, mat=M_COPPER, segs=10)
    b.strut((240.0, -65.0, 3420.0), (160.0, -175.0, 3480.0), 50.0, mat=M_COPPER, segs=10)
    # Angled rectangular tablet
    b.box(178.0, -182.0, 3530.0, 155.0, 46.0, 225.0, mat=M_COPPER, rx=-14.0, rz=-24.0)
    b.box(178.0, -198.0, 3530.0, 128.0, 16.0, 196.0, mat=M_LIME, rx=-14.0, rz=-24.0)

    # Right Arm Raised Aloft Holding the Blazing Torch (z = 3630 -> 4800 cm = 48.0m!)
    b.strut((-188.0, -15.0, 3650.0), (-228.0, -70.0, 4010.0), 62.0, mat=M_COPPER, segs=10)
    b.strut((-228.0, -70.0, 4010.0), (-238.0, -110.0, 4345.0), 50.0, mat=M_COPPER, segs=10)
    # Draped raised-arm sleeve folds
    b.box(-202.0, -35.0, 3790.0, 92.0, 88.0, 210.0, mat=M_COPPER, ry=-12.0)

    tx, ty = -240.0, -112.0
    # Torch shaft handle & flared observation torch balcony collar
    b.cyl(tx, ty, 4360.0, 32.0, 46.0, 200.0, 10, mat=M_COPPER)
    b.cyl(tx, ty, 4478.0, 86.0, 96.0, 42.0, 14, mat=M_COPPER)
    b.cyl(tx, ty, 4545.0, 58.0, 54.0, 96.0, 12, mat=M_COPPER)
    # Sculpted blazing torch flame finial peaking cleanly at z = 4800 cm (48.0m)
    b.cyl(tx, ty, 4655.0, 62.0, 26.0, 135.0, 10, mat=M_COPPER)
    b.cyl(tx, ty, 4755.0, 26.0, 4.0, 90.0, 8, mat=M_COPPER)
    for f_ang in (0.0, 72.0, 144.0, 216.0, 288.0):
        rad = math.radians(f_ang)
        b.strut((tx + math.cos(rad) * 34.0, ty + math.sin(rad) * 34.0, 4605.0), (tx + math.cos(rad) * 14.0, ty + math.sin(rad) * 14.0, 4745.0), 14.0, mat=M_COPPER, segs=6)


def build_hero_acropolis_parthenon(b: Cycle9HeroBuilder) -> None:
    """~46m x 24m x 22m tall Athens Parthenon: stepped marble rocky acropolis stylobate, full 8x17 fluted Doric colonnade, cella sanctuary & triangular pediments."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Stepped Rocky Acropolis Outcrop & Classical Marble Stylobate Base (46m x 24m, z = 0 -> 580 cm)
    b.box(0.0, 0.0, 95.0, 4600.0, 2400.0, 190.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 250.0, 4240.0, 2140.0, 120.0, mat=M_CONCRETE)
    # Irregular stepped Acropolis bedrock buttresses around perimeter
    for bx, by, bw, bd, bh in (
        (-1960.0, -960.0, 620.0, 440.0, 290.0),
        ( 1940.0,  940.0, 640.0, 460.0, 300.0),
        (-1840.0,  960.0, 720.0, 420.0, 280.0),
        ( 1860.0, -940.0, 700.0, 440.0, 285.0),
    ):
        b.box(bx, by, bh * 0.5, bw, bd, bh, mat=M_CONCRETE)

    # 3-Stepped Marble Crepidoma / Stylobate Platform (z = 310 -> 580 cm)
    b.box(0.0, 0.0, 355.0, 3840.0, 1820.0, 90.0, mat=M_LIME)
    b.box(0.0, 0.0, 445.0, 3700.0, 1700.0, 90.0, mat=M_LIME)
    b.box(0.0, 0.0, 535.0, 3560.0, 1580.0, 90.0, mat=M_LIME)
    # Western Propylaea approach ramp stairs (-X)
    for st in range(6):
        sx = -2240.0 + st * 72.0
        sz = 55.0 + st * 85.0
        b.box(sx, 0.0, sz * 0.5, 86.0, 760.0, sz, mat=M_LIME)

    # 2. Full Outer Peripteral Ring of Fluted Doric Columns (8 x 17 colonnade, z = 580 -> 1540 cm)
    x_cols = [-1660.0 + i * 207.5 for i in range(17)]
    y_cols = [-680.0 + j * (1360.0 / 7.0) for j in range(8)]

    def doric_column(cx: float, cy: float, r_bot: float = 55.0, r_top: float = 43.0) -> None:
        b.cyl(cx, cy, 1020.0, r_bot, r_top, 880.0, 16, mat=M_LIME, smooth=False)
        for ang_i in range(4):
            ang = ang_i * (math.pi / 4.0)
            b.box(cx, cy, 1020.0, r_bot * 1.98, 12.0, 860.0, mat=M_LIME, rz=math.degrees(ang))
        b.cyl(cx, cy, 1482.0, r_top, 64.0, 44.0, 16, mat=M_LIME)
        b.box(cx, cy, 1522.0, 124.0, 124.0, 36.0, mat=M_LIME)

    for ix, cx in enumerate(x_cols):
        for jy, cy in enumerate(y_cols):
            if ix in (0, 16) or jy in (0, 7):
                doric_column(cx, cy)

    # Inner Pronaos & Opisthodomos 6-Column Porticos (x = +-1330 cm)
    for px in (-1330.0, 1330.0):
        for jy in range(1, 7):
            doric_column(px, y_cols[jy], r_bot=46.0, r_top=37.0)

    # 3. Inner Cella Sanctuary Walls & Bronze Sanctuary Portals (z = 580 -> 1600 cm)
    # North & South cella walls + East/West cross walls leaving recessed porch vestibules
    for sy in (-475.0, 475.0):
        b.box(0.0, sy, 1090.0, 2340.0, 88.0, 1020.0, mat=M_LIME)
    for sx in (-1125.0, 1125.0):
        b.box(sx, 0.0, 1090.0, 88.0, 960.0, 1020.0, mat=M_LIME)
        # Monumental dark bronze sanctuary doors
        b.box(sx + (48.0 if sx > 0 else -48.0), 0.0, 920.0, 24.0, 320.0, 620.0, mat=M_STEEL)
    # Internal cella colonnade floor slab
    b.box(0.0, 0.0, 600.0, 2240.0, 900.0, 40.0, mat=M_CONCRETE)

    # 4. Classical Entablature, Triglyph-Metope Frieze, Cornice & Triangular Pediments (z = 1540 -> 2200 cm)
    # Architrave ring
    for sy in (-690.0, 690.0):
        b.box(0.0, sy, 1590.0, 3520.0, 135.0, 100.0, mat=M_LIME)
    for sx in (-1670.0, 1670.0):
        b.box(sx, 0.0, 1590.0, 135.0, 1510.0, 100.0, mat=M_LIME)

    # Triglyph & metope Doric frieze (z = 1640 -> 1750 cm)
    b.box(0.0, 0.0, 1695.0, 3500.0, 1500.0, 110.0, mat=M_LIME)
    for tx in range(-1660, 1680, 140):
        for sy in (-756.0, 756.0):
            b.box(float(tx), sy, 1695.0, 42.0, 24.0, 102.0, mat=M_LIME)
            b.box(float(tx) + 70.0, sy, 1695.0, 70.0, 12.0, 82.0, mat=M_STEEL)
    for ty in range(-660, 680, 140):
        for sx in (-1756.0, 1756.0):
            b.box(sx, float(ty), 1695.0, 24.0, 42.0, 102.0, mat=M_LIME)
            b.box(sx, float(ty) + 70.0, 1695.0, 12.0, 70.0, 82.0, mat=M_STEEL)

    # Projecting Cornice & Iconic Triangular Pediments peaking cleanly at z = 2200 cm (22.0m)
    b.box(0.0, 0.0, 1785.0, 3680.0, 1680.0, 70.0, mat=M_LIME)
    b.gable_prism(0.0, 0.0, 1820.0, length_x=3640.0, width_y=1640.0, peak_h=345.0, mat=M_LIME)
    # Recessed pediment tympanums & sculptural relief figures at East (+X) and West (-X) fronts
    for sx in (-1.0, 1.0):
        gx = sx * 1824.0
        # Raking cornice framing
        b.box(gx, -415.0, 1995.0, 46.0, 855.0, 42.0, mat=M_LIME, rx=22.8)
        b.box(gx,  415.0, 1995.0, 46.0, 855.0, 42.0, mat=M_LIME, rx=-22.8)
        # Sculpted pediment relief figures along tympanum ledge
        for py, ph in ((-420.0, 85.0), (-230.0, 145.0), (0.0, 210.0), (230.0, 145.0), (420.0, 85.0)):
            b.cyl(gx + sx * 12.0, py, 1840.0 + ph * 0.5, 28.0, 20.0, ph, 8, mat=M_STEEL)
        # Apex acroterion palmette ornament peaking at 2200 cm (22.0m)
        b.box(gx, 0.0, 2182.0, 42.0, 74.0, 36.0, mat=M_LIME)


def build_hero_sagrada_towers(b: Cycle9HeroBuilder) -> None:
    """~32m x 22m x 52m tall Barcelona Sagrada Familia Facade: triple-portal Gothic-Modernista nave, grand rose window & 4 soaring parabolic stone bell towers."""
    M_LIME, M_CONCRETE, M_GLASS = 0, 1, 2

    # 1. Granite & Sandstone Cathedral Forecourt Plaza (~32m x 22m, z = 0 -> 160 cm)
    b.box(0.0, 0.0, 45.0, 3200.0, 2200.0, 90.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 125.0, 2940.0, 1960.0, 70.0, mat=M_LIME)
    # Ceremonial front steps (-Y approach)
    for st in range(4):
        b.box(0.0, -1040.0 + st * 48.0, 24.0 + st * 22.0, 1780.0, 62.0, 48.0 + st * 44.0, mat=M_CONCRETE)

    # 2. Ornate Nave Backing Hall & Clerestory Lancet Windows (z = 160 -> 2480 cm)
    b.box(0.0, 180.0, 1300.0, 2660.0, 1460.0, 2280.0, mat=M_LIME)
    b.gable_prism(0.0, 180.0, 2440.0, length_x=1440.0, width_y=2620.0, peak_h=340.0, mat=M_CONCRETE, rz=90.0)
    # Side nave buttress ribs & tall stained-glass lancet windows
    for sx in (-1.0, 1.0):
        for py in (-360.0, -40.0, 280.0, 600.0):
            b.box(sx * 1360.0, py, 1280.0, 110.0, 95.0, 2220.0, mat=M_LIME)
            b.box(sx * 1335.0, py + 160.0, 1420.0, 24.0, 140.0, 1180.0, mat=M_GLASS)

    # 3. Triple-Portal Ornate Stone Nave Facade & Grand Rose Window (y = -880..-550 cm)
    b.box(0.0, -680.0, 1240.0, 2520.0, 320.0, 2160.0, mat=M_LIME)
    # Three grand splayed Gothic portals (Hope, Charity center, Faith)
    portals = [
        (-590.0, 310.0, 680.0, 260.0, 1520.0),
        (   0.0, 440.0, 860.0, 360.0, 1980.0),
        ( 590.0, 310.0, 680.0, 260.0, 1520.0),
    ]
    for px, pw, z_spr, rise, gable_top in portals:
        # Recessed stained-glass portal doors & central trumeau mullion
        b.box(px, -845.0, 160.0 + z_spr * 0.45, pw * 0.84, 34.0, z_spr * 0.88, mat=M_GLASS)
        b.box(px, -860.0, 160.0 + z_spr * 0.48, 36.0, 64.0, z_spr * 0.94, mat=M_LIME)
        # Splayed Gothic archivolts
        b.pointed_arch_span(
            (px - pw * 0.5, -865.0, 160.0),
            (px + pw * 0.5, -865.0, 160.0),
            z_spring=z_spr, arch_rise=rise, z_lintel=gable_top - 180.0, depth=145.0, mat=M_LIME, segs=8,
        )
        # Steep triangular carved stone portal gable & finial pinnacle
        b.gable_prism(px, -855.0, gable_top - 220.0, length_x=150.0, width_y=pw * 1.18, peak_h=380.0, mat=M_LIME, rz=90.0)
        b.cyl(px, -855.0, gable_top + 260.0, 26.0, 6.0, 220.0, 8, mat=M_LIME)

    # Central Grand Stained-Glass Rose Window (x = 0, y = -855, z = 1980 cm)
    b.cyl(0.0, -855.0, 1980.0, 235.0, 235.0, 42.0, 20, mat=M_GLASS, rx=90.0)
    # Stone molding ring & 12 radial stone tracery mullions
    for k in range(12):
        ang = k * (math.pi / 6.0)
        b.box(math.cos(ang) * 115.0, -874.0, 1980.0 + math.sin(ang) * 115.0, 225.0, 26.0, 18.0, mat=M_LIME, ry=-math.degrees(ang))
    b.cyl(0.0, -872.0, 1980.0, 46.0, 46.0, 32.0, 12, mat=M_LIME, rx=90.0)

    # Central soaring Cypress & Cross Gable Pinnacle between the inner towers (z = 2280 -> 3460 cm)
    b.box(0.0, -680.0, 2620.0, 360.0, 260.0, 720.0, mat=M_LIME)
    b.cyl(0.0, -680.0, 3180.0, 110.0, 16.0, 560.0, 10, mat=M_LIME)

    # 4. 4 Soaring Tapered Parabolic Stone Bell Towers (outer pair ~45.5m, inner pair 52.0m!)
    towers = [
        (-1020.0, -480.0, 195.0, 72.0, 4120.0, 4560.0),
        ( -365.0, -650.0, 215.0, 82.0, 4680.0, 5200.0),
        (  365.0, -650.0, 215.0, 82.0, 4680.0, 5200.0),
        ( 1020.0, -480.0, 195.0, 72.0, 4120.0, 4560.0),
    ]
    for tx, ty, r_base, r_neck, z_crown, z_peak in towers:
        # Octagonal carved stone tower base
        b.prism(tx, ty, 160.0, 8, r_base * 1.15, r_base * 1.06, 1140.0, mat=M_LIME)
        # Glazed interior belfry core inside tower shaft
        b.cyl(tx, ty, (1300.0 + z_crown) * 0.5, r_base * 0.72, r_neck * 0.68, z_crown - 1320.0, 10, mat=M_GLASS)
        # Smooth tapered parabolic stone tower outer body
        b.parabolic_tower(tx, ty, 1300.0, z_crown, r_base, r_neck, sides=12, tiers=9, mat=M_LIME)
        # 8 projecting vertical stone acoustic-rib pilasters along parabolic flank
        for k in range(8):
            ang = k * (math.pi / 4.0)
            b.strut(
                (tx + math.cos(ang) * r_base * 0.96, ty + math.sin(ang) * r_base * 0.96, 1300.0),
                (tx + math.cos(ang) * r_neck * 1.02, ty + math.sin(ang) * r_neck * 1.02, z_crown),
                18.0, mat=M_LIME, segs=6,
            )
        # Horizontal decorative gallery ring bands
        for gz in range(1650, int(z_crown) - 200, 480):
            t = (gz - 1300.0) / max(1.0, z_crown - 1300.0)
            gr = r_neck + (r_base - r_neck) * ((1.0 - t) ** 0.72) + 16.0
            b.cyl(tx, ty, float(gz), gr, gr, 32.0, 12, mat=M_CONCRETE)
        # Sculpted Gaudi-style multi-tiered faceted pinnacle & finial crown peaking at z_peak
        crown_h = z_peak - z_crown
        b.cyl(tx, ty, z_crown + crown_h * 0.25, r_neck * 1.25, r_neck * 0.85, crown_h * 0.45, 10, mat=M_CONCRETE)
        b.sphere_cap(tx, ty, z_crown + crown_h * 0.45, r_neck * 1.05, r_neck * 1.05, crown_h * 0.30, segs=10, rings=5, bulb=1.18, mat=M_LIME)
        b.cyl(tx, ty, z_crown + crown_h * 0.86, 22.0, 5.0, crown_h * 0.28, 8, mat=M_LIME)


def build_hero_chichen_pyramid(b: Cycle9HeroBuilder) -> None:
    """~46m x 46m x 30m tall Chichen Itza El Castillo: 9 concentric limestone terraces, 4 axial staircases with balustrades & summit sanctuary temple."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Yucatan Ceremonial Limestone Plaza Apron (46m x 46m, z = 0 -> 140 cm)
    b.box(0.0, 0.0, 50.0, 4600.0, 4600.0, 100.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 120.0, 4380.0, 4380.0, 40.0, mat=M_LIME)

    # 2. 9 Crisp Concentric Stepped Mesoamerican Limestone Terraces (z = 140 -> 2480 cm)
    n_tiers = 9
    tier_h = 260.0
    w_start = 4160.0
    w_step = 325.0
    for t in range(n_tiers):
        z0 = 140.0 + t * tier_h
        wb = w_start - t * w_step
        wt = wb - 110.0
        # Main battered limestone talud terrace body
        b.frustum(0.0, 0.0, z0, wb, wb, wt, wt, tier_h, mat=M_LIME)
        # Recessed tablero panel relief insets on all 4 terrace faces (creating authentic Maya shadow bands)
        panel_w = wb * 0.72
        for ang_d in (0.0, 90.0, 180.0, 270.0):
            rad = math.radians(ang_d)
            off = wb * 0.485
            b.box(math.cos(rad) * off, math.sin(rad) * off, z0 + tier_h * 0.56, 22.0, panel_w, tier_h * 0.36, mat=M_CONCRETE, rz=ang_d)
        # Crisp projecting upper terrace cornice lip
        b.box(0.0, 0.0, z0 + tier_h - 14.0, wt + 34.0, wt + 34.0, 28.0, mat=M_LIME)

    # 3. 4 Grand Steep Axial Staircases Ascending All 4 Sides (+X, -X, +Y, -Y)
    n_steps = 34
    r_base = 2160.0
    r_top = 780.0
    z_base = 140.0
    z_top = 2480.0
    stair_w = 540.0

    for axis, sgn in (("Y", -1.0), ("Y", 1.0), ("X", -1.0), ("X", 1.0)):
        # Crisp stepped stone treads
        for st in range(n_steps):
            frac = st / float(n_steps - 1)
            r_cur = r_base + (r_top - r_base) * frac
            z_cur = z_base + (z_top - z_base) * ((st + 1) / float(n_steps))
            step_d = (r_base - r_top) / n_steps + 35.0
            if axis == "Y":
                b.box(0.0, sgn * r_cur, z_cur * 0.5 + 70.0, stair_w, step_d, z_cur - 140.0, mat=M_LIME)
            else:
                b.box(sgn * r_cur, 0.0, z_cur * 0.5 + 70.0, step_d, stair_w, z_cur - 140.0, mat=M_LIME)

        # Flanking sloped balustrade walls (alfardas) + sculpted Kukulcan serpent heads at base
        for b_off in (-stair_w * 0.5 - 32.0, stair_w * 0.5 + 32.0):
            if axis == "Y":
                p0 = (b_off, sgn * (r_base + 55.0), z_base + 55.0)
                p1 = (b_off, sgn * (r_top - 10.0), z_top + 45.0)
                b.strut(p0, p1, 38.0, mat=M_LIME, segs=6)
                # Sculpted Feathered-Serpent Kukulcan head block at foot of balustrade
                hx, hy = b_off, sgn * (r_base + 115.0)
                b.box(hx, hy, 225.0, 92.0, 145.0, 170.0, mat=M_LIME)
                b.box(hx, hy + sgn * 48.0, 200.0, 74.0, 62.0, 78.0, mat=M_STEEL)
            else:
                p0 = (sgn * (r_base + 55.0), b_off, z_base + 55.0)
                p1 = (sgn * (r_top - 10.0), b_off, z_top + 45.0)
                b.strut(p0, p1, 38.0, mat=M_LIME, segs=6)
                hx, hy = sgn * (r_base + 115.0), b_off
                b.box(hx, hy, 225.0, 145.0, 92.0, 170.0, mat=M_LIME)
                b.box(hx + sgn * 48.0, hy, 200.0, 62.0, 74.0, 78.0, mat=M_STEEL)

    # 4. Crowned Rectangular Summit Sanctuary Temple (z = 2480 -> 3000 cm = 30.0m)
    b.box(0.0, 0.0, 2520.0, 1240.0, 1240.0, 80.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 2710.0, 1060.0, 1060.0, 300.0, mat=M_LIME)
    # Recessed triple-bay main portal (-Y) + single sanctuary portals (+Y, ±X)
    b.box(0.0, -520.0, 2675.0, 520.0, 48.0, 210.0, mat=M_STEEL)
    for mx in (-110.0, 110.0):
        b.cyl(mx, -525.0, 2675.0, 28.0, 24.0, 210.0, 10, mat=M_LIME)
    b.box(0.0, 520.0, 2675.0, 260.0, 48.0, 210.0, mat=M_STEEL)
    for sx in (-520.0, 520.0):
        b.box(sx, 0.0, 2675.0, 48.0, 260.0, 210.0, mat=M_STEEL)

    # Battered upper Maya frieze cornice + carved relief band + crenellated roof comb peaking at 3000 cm (30.0m)
    b.frustum(0.0, 0.0, 2860.0, 1120.0, 1120.0, 1050.0, 1050.0, 95.0, mat=M_LIME)
    for ang_d in (0.0, 90.0, 180.0, 270.0):
        rad = math.radians(ang_d)
        b.box(math.cos(rad) * 555.0, math.sin(rad) * 555.0, 2905.0, 18.0, 720.0, 48.0, mat=M_STEEL, rz=ang_d)
    for mx in range(-440, 480, 145):
        for sy in (-495.0, 495.0):
            b.box(float(mx), sy, 2977.5, 58.0, 44.0, 45.0, mat=M_LIME)
        for sx in (-495.0, 495.0):
            b.box(sx, float(mx), 2977.5, 44.0, 58.0, 45.0, mat=M_LIME)


HERO_SPECS: List[Tuple[str, Callable[[Cycle9HeroBuilder], None], Tuple[str, ...], Optional[str]]] = [
    ("SM_WW3_Hero_StatueLiberty",      build_hero_statue_liberty,      ("Mat_Hero_Concrete", "Mat_Hero_Limestone", "Mat_Hero_Copper"), None),
    ("SM_WW3_Hero_AcropolisParthenon", build_hero_acropolis_parthenon, ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"),  None),
    ("SM_WW3_Hero_SagradaTowers",      build_hero_sagrada_towers,      ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Glass"),  None),
    ("SM_WW3_Hero_ChichenPyramid",     build_hero_chichen_pyramid,     ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"),  None),
]


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = c6._require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        c6._clear_scene(bpy)
        mats = c6._create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = Cycle9HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = c6._fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C9 Landmark] {stem:32s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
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
    report_path = out_dir / "cycle9_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle9_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: 6 New Real-World Global Maps (88 -> 94 Canonical / 126 -> 132 Total!)
# ==============================================================================

C9_MAPS: List[Dict[str, Any]] = [
    {
        "id": "new_york_harbor",
        "name": "New York: Liberty Bay",
        "theme": "coastal",
        "tag": "new york · liberty · harbor",
        "desc": "Upper New York Bay maritime approaches anchored by Liberty Island's 11-point star bastion, Red Hook container slips, and Staten Island ferry corridors.",
        "status": "pending",
        "has_water": True,
        "lat": 40.6892,
        "lon": -74.0445,
        "terrain_archetype": "TaiwanStrait",
        "biome": "temperate_harbor",
        "hero_landmark": "statue_liberty",
        "town_names": ["Liberty Island", "Ellis Island", "Red Hook", "Battery Park", "Bayonne Port", "Governors Island"],
        "roads": [
            "Battery Maritime Causeway",
            "Red Hook Container Ave",
            "Bayonne Peninsula Hwy",
            "Governors Ferry Approach",
            "Upper Bay Seawall Blvd",
        ],
        "landmarks": ["Statue of Liberty Bastion", "Red Hook Grain Pier", "Bayonne Naval Terminal"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "athens_piraeus",
        "name": "Athens: Aegean Port",
        "theme": "coastal",
        "tag": "athens · piraeus · acropolis",
        "desc": "Limestone Acropolis citadel overlooking dense Attica boulevards, Piraeus deep-water container docks, and Saronic Gulf naval approaches.",
        "status": "pending",
        "has_water": True,
        "lat": 37.9715,
        "lon": 23.7257,
        "terrain_archetype": "GibraltarRock",
        "biome": "mediterranean_coast",
        "hero_landmark": "acropolis_parthenon",
        "town_names": ["Plaka", "Piraeus Port", "Syntagma", "Kallithea", "Glyfada", "Keratsini"],
        "roads": [
            "Syngrou Avenue",
            "Poseidonos Coastal Hwy",
            "Piraeus Port Expressway",
            "Kifisou Ring Corridor",
            "Acropolis Promenade",
        ],
        "landmarks": ["Acropolis Parthenon", "Piraeus Container Mole", "Phaleron Naval Quay"],
        "landmark_meshes": ["landmark_cathedral", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    {
        "id": "barcelona_port",
        "name": "Barcelona: Mediterranean Front",
        "theme": "urban",
        "tag": "barcelona · eixample · sagrada",
        "desc": "Eixample gridded urban blocks crowned by Sagrada Familia's parabolic bell towers, Montjuic coastal batteries, and Port Vell logistics piers.",
        "status": "pending",
        "has_water": True,
        "lat": 41.4036,
        "lon": 2.1744,
        "terrain_archetype": "DniproUrban",
        "biome": "mediterranean_coast",
        "hero_landmark": "sagrada_towers",
        "town_names": ["Eixample", "Barceloneta", "Port Vell", "Montjuic", "Poblenou", "El Born"],
        "roads": [
            "Avinguda Diagonal",
            "Gran Via de les Corts",
            "Ronda Litoral Expressway",
            "Passeig de Gracia",
            "Port Vell Terminal Rd",
        ],
        "landmarks": ["Sagrada Familia Towers", "Montjuic Bastion", "Port Vell Container Quay"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "yucatan_cancun",
        "name": "Yucatan: Caribbean Landing",
        "theme": "coastal",
        "tag": "yucatan · cancun · kukulcan",
        "desc": "Stepped Mesoamerican pyramid citadel inland of turquoise Caribbean barrier beaches, lagoon causeways, and amphibious landing piers.",
        "status": "pending",
        "has_water": True,
        "lat": 20.6843,
        "lon": -88.5678,
        "terrain_archetype": "TaiwanStrait",
        "biome": "tropical_coast",
        "hero_landmark": "chichen_pyramid",
        "town_names": ["Zona Hotelera", "Puerto Juarez", "Chichen Sector", "Valladolid", "Playa Delfines", "Isla Mujeres Quay"],
        "roads": [
            "Boulevard Kukulcan",
            "Carretera 180D Highway",
            "Nichupte Lagoon Causeway",
            "Puerto Juarez Ferry Rd",
            "Caribbean Coastal Track",
        ],
        "landmarks": ["El Castillo Pyramid", "Puerto Juarez Terminal", "Nichupte Radar Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["village_villa", "urban_midrise", "industrial_depot"],
    },
    {
        "id": "bosphorus_black_sea",
        "name": "Odessa: Black Sea Grain Port",
        "theme": "coastal",
        "tag": "odessa · black sea · grain port",
        "desc": "Fortified Black Sea maritime grain terminals, Arcadia coastal cliffs, massive industrial steelwork silos, and sea-mine approaches.",
        "status": "pending",
        "has_water": True,
        "lat": 46.4825,
        "lon": 30.7233,
        "terrain_archetype": "CrimeaIsthmus",
        "biome": "steppe_coast",
        "hero_landmark": "azovstal_works",
        "town_names": ["Primorsky", "Peresyp", "Lanzheron", "Arcadia", "Chornomorsk", "Pivdennyi Port"],
        "roads": [
            "Primorsky Port Boulevard",
            "Mykolaivska Coastal Rd",
            "Odesa Grain Terminal Way",
            "Kyiv Highway M05",
            "Chornomorsk Pier Causeway",
        ],
        "landmarks": ["Black Sea Grain Works", "Odesa Commercial Mole", "Arcadia Coastal Battery"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "suburb_house"],
    },
    {
        "id": "taiwan_kaohsiung",
        "name": "Kaohsiung: Southern Naval Base",
        "theme": "coastal",
        "tag": "kaohsiung · zuoying · naval",
        "desc": "Southern Taiwan's strategic Zuoying naval harbor, Cijin barrier spit, 85 Sky Tower command skyline, and deep-water submarine berths.",
        "status": "pending",
        "has_water": True,
        "lat": 22.6273,
        "lon": 120.3014,
        "terrain_archetype": "TaiwanStrait",
        "biome": "coastal_subtropical",
        "hero_landmark": "taipei_tower",
        "town_names": ["Zuoying", "Cijin Island", "Lingya", "Yancheng", "Siaogang", "Nanzih"],
        "roads": [
            "Zhongshan Coastal Hwy",
            "Cross-Harbor Tunnel Rd",
            "Zuoying Naval Causeway",
            "Freeway 1 Southern Spur",
            "Cijin Breakwater Blvd",
        ],
        "landmarks": ["Kaohsiung Command Spire", "Zuoying Naval Dockyard", "Cijin Coastal Battery"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
]


def update_manifest_c9(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 9 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C9_MAPS:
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


def _build_base_osm_spec_c9(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c9_{mid}"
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


def _guarantee_c3_required(
    osm_spec: Dict[str, Any],
    c3_props: List[Dict[str, Any]],
    buildings: Sequence[Tuple[float, float, float]],
    existing_props: Sequence[Tuple[float, float]],
) -> None:
    """Ensure required Cycle 3 prop kinds (suburb_fence_yard, civilian_bus, harbor_pier) exist on dense maps."""
    has_water = bool(osm_spec.get("has_water", False))
    hero_pos = osm_spec["hero_landmark_pos"]
    c3_coords = [(float(p["x"]), float(p["y"])) for p in c3_props]
    used = list(existing_props) + c3_coords

    if not any(p["prop"] == "suburb_fence_yard" for p in c3_props):
        placed = False
        for d in osm_spec.get("districts", []):
            dx, dy = float(d["x"]), float(d["y"])
            for r in (1600.0, 2100.0, 2600.0, 3100.0):
                for deg in range(0, 360, 30):
                    rad = math.radians(deg)
                    fx, fy = dx + math.cos(rad) * r, dy + math.sin(rad) * r
                    if c3_enrich._is_clear_c3(
                        fx, fy, has_water, buildings, hero_pos, used,
                        min_bld_dist=680.0, min_hero_dist=1200.0, min_prop_dist=420.0, min_water_x=2500.0,
                    ):
                        c3_props.append({
                            "prop": "suburb_fence_yard",
                            "mesh": c3_enrich.C3_PROP_MESH_MAP["suburb_fence_yard"],
                            "x": round(fx, 1),
                            "y": round(fy, 1),
                            "yaw": round((deg + 90.0) % 360.0, 1),
                            "scale": 1.0,
                        })
                        used.append((fx, fy))
                        placed = True
                        break
                if placed:
                    break
            if placed:
                break

    if not any(p["prop"] == "civilian_bus" for p in c3_props):
        for pl in osm_spec.get("road_polylines", []):
            placed = False
            for sx, sy, yaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=2000.0):
                nx = -math.sin(math.radians(yaw)) * 260.0
                ny = math.cos(math.radians(yaw)) * 260.0
                bx, by = sx + nx, sy + ny
                if c3_enrich._is_clear_c3(
                    bx, by, has_water, buildings, hero_pos, used,
                    min_bld_dist=620.0, min_hero_dist=1200.0, min_prop_dist=400.0, min_water_x=2500.0,
                ):
                    c3_props.append({
                        "prop": "civilian_bus",
                        "mesh": c3_enrich.C3_PROP_MESH_MAP["civilian_bus"],
                        "x": round(bx, 1),
                        "y": round(by, 1),
                        "yaw": round(yaw % 360.0, 1),
                        "scale": 1.0,
                    })
                    used.append((bx, by))
                    placed = True
                    break
            if placed:
                break


def build_c9_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec_c9(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, c6._seed_rng(f"c9::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, c6._seed_rng(f"c9::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, c6._seed_rng(f"c9::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, c6._seed_rng(f"c9::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, c6._seed_rng(f"c9_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    c6._guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)
    _guarantee_c3_required(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + c6._seed_rng(f"c9::cnt::{mid}").randint(0, 4)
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
    total_manifest_maps, added = update_manifest_c9(MANIFEST_PATH)
    print(f"[C9 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C9_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C9_MAPS:
        mid = spec["id"]
        osm_spec = build_c9_enriched_osm(spec)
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
            f"  [OK] {mid:20s} | hero={osm_spec['hero_landmark']:20s} pos={osm_spec['hero_landmark_pos']} "
            f"| blds={b_cnt} | props={sp_cnt} | minimap={mm_info['bytes']:,d}B",
            flush=True,
        )

    total_osm = len(list(MAPS_DIR.glob("*_osm.json")))
    total_mm = len(list(minimaps_dir.glob("T_Minimap_*.png")))
    elapsed = round(time.perf_counter() - t0, 2)
    print(f"[C9 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {
        "manifest_maps": total_manifest_maps,
        "total_osm": total_osm,
        "total_minimaps": total_mm,
        "maps": records,
    }


# ==============================================================================
# PART 3: 4 Weathered 2048x2048 PBR Officer Uniform Skin Sets (12 Lossless RGB8 PNGs)
# ==============================================================================

def _ripstop_weave(u1: np.ndarray, v1: np.ndarray, thread_freq: float = 384.0, grid_freq: float = 48.0) -> Tuple[np.ndarray, np.ndarray]:
    """Return (weave_height, ripstop_grid_mask) for realistic military uniform ripstop cloth."""
    wx = np.sin(u1 * np.float32(2.0 * np.pi * thread_freq))
    wy = np.sin(v1 * np.float32(2.0 * np.pi * thread_freq))
    twill = 0.5 + 0.5 * (wx * wy)

    gx = np.abs(((u1 * grid_freq) % 1.0) - 0.5) * 2.0
    gy = np.abs(((v1 * grid_freq) % 1.0) - 0.5) * 2.0
    rip_x = np.clip((gx - 0.86) / 0.14, 0.0, 1.0)
    rip_y = np.clip((gy - 0.86) / 0.14, 0.0, 1.0)
    rip_grid = np.maximum(rip_x, rip_y).astype(np.float32)

    height = (0.28 * twill + 0.42 * rip_grid).astype(np.float32)
    return height, rip_grid


def _twill_weave(u1: np.ndarray, v1: np.ndarray, freq: float = 320.0) -> np.ndarray:
    """Diagonal 2/2 cotton-poly military officer twill weave height."""
    diag = np.sin((u1 * np.float32(1.0) + v1 * np.float32(1.0)) * np.float32(2.0 * np.pi * freq))
    cross = np.sin((u1 - v1) * np.float32(2.0 * np.pi * freq * 0.5))
    return (0.5 + 0.35 * diag + 0.15 * cross).astype(np.float32)


def _stitched_uniform_seams(
    u1: np.ndarray,
    v1: np.ndarray,
    seam_w: float = 0.0055,
) -> Dict[str, np.ndarray]:
    """Generate authentic officer jacket panel seams, chest pocket flaps, placket & double-row thread stitches."""
    # Jacket vertical center placket + side seams + horizontal yoke/waist/pocket seams
    v_seams = (0.08, 0.28, 0.50, 0.72, 0.92)
    h_seams = (0.14, 0.34, 0.62, 0.84)

    d_v = np.ones((v1.shape[0], u1.shape[1]), dtype=np.float32)
    for sv in v_seams:
        du = np.minimum(np.abs(u1 - sv), 1.0 - np.abs(u1 - sv))
        d_v = np.minimum(d_v, np.broadcast_to(du, d_v.shape))

    d_h = np.ones((v1.shape[0], u1.shape[1]), dtype=np.float32)
    for sh in h_seams:
        dv = np.minimum(np.abs(v1 - sh), 1.0 - np.abs(v1 - sh))
        d_h = np.minimum(d_h, np.broadcast_to(dv, d_h.shape))

    # Two chest/cargo pockets
    p1_in, p1_gr = c6._rect_hatch(u1, v1, 0.13, 0.39, 0.38, 0.58, seam_w=seam_w)
    p2_in, p2_gr = c6._rect_hatch(u1, v1, 0.61, 0.87, 0.38, 0.58, seam_w=seam_w)
    pocket_in = np.clip(p1_in + p2_in, 0.0, 1.0)
    pocket_gr = np.clip(p1_gr + p2_gr, 0.0, 1.0)

    d_min = np.minimum(d_v, d_h)
    groove = np.clip(np.maximum(np.exp(-((d_min / seam_w) ** 2)), pocket_gr), 0.0, 1.0)

    # Double-row dotted thread stitches flanking main seams
    stitch_band_v = np.exp(-(((d_v - seam_w * 1.45) / (seam_w * 0.36)) ** 2))
    stitch_band_h = np.exp(-(((d_h - seam_w * 1.45) / (seam_w * 0.36)) ** 2))
    dash_v = np.clip(np.sin(v1 * np.float32(2.0 * np.pi * 160.0)) * 2.5, 0.0, 1.0)
    dash_h = np.clip(np.sin(u1 * np.float32(2.0 * np.pi * 160.0)) * 2.5, 0.0, 1.0)
    stitches = np.clip(stitch_band_v * dash_v + stitch_band_h * dash_h, 0.0, 1.0)

    # Subtle seam cloth puckering along seam channels
    pucker = np.clip(1.0 - np.abs(d_min - seam_w * 2.0) / (seam_w * 2.2), 0.0, 1.0)
    return {
        "groove": groove.astype(np.float32),
        "stitches": stitches.astype(np.float32),
        "pocket_in": pocket_in.astype(np.float32),
        "pucker": pucker.astype(np.float32),
    }


def gen_leader_west_ocp_multicam(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Authentic NATO Multicam / OCP ripstop fabric weave with tan/olive/brown organic patches, stitched seams & brass command collar trim."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    weave_h, rip_grid = _ripstop_weave(u1, v1, thread_freq=360.0, grid_freq=52.0)
    seams = _stitched_uniform_seams(u1, v1, seam_w=0.0052)

    # Multi-scale organic NATO Multicam / Scorpion W2 blotches
    n_base = c2_skins.fbm(u1, v1, 4, 4, seed=9101)
    n_grad = c2_skins.fbm(u1, v1, 7, 3, seed=9102)
    n_speck = c2_skins.fbm(u1, v1, 14, 3, seed=9103)
    slub = c2_skins.fbm(u1, v1, 36, 3, seed=9104)
    dust = c2_skins.fbm(u1, v1, 10, 3, seed=9105)

    # Authentic OCP Multicam 6-color palette (sunlit balanced military fabric tones)
    c_tan   = np.array([0.58, 0.53, 0.42], dtype=np.float32)  # cream-tan background gradient
    c_sage  = np.array([0.46, 0.49, 0.35], dtype=np.float32)  # olive-sage midtone
    c_olive = np.array([0.34, 0.39, 0.26], dtype=np.float32)  # woodland green patch
    c_brown = np.array([0.41, 0.33, 0.24], dtype=np.float32)  # coyote brown patch
    c_bark  = np.array([0.24, 0.20, 0.16], dtype=np.float32)  # small dark bark accents
    c_cream = np.array([0.66, 0.61, 0.49], dtype=np.float32)  # small light-tan highlights

    col = c6._broadcast_rgb(tuple(c_tan), h_sz, w_sz)
    m_sage = np.clip((n_grad - 0.42) * 3.8, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_sage) + c_sage * m_sage
    m_olive = np.clip((n_base - 0.52) * 7.5, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_olive) + c_olive * m_olive
    m_brown = np.clip((0.40 - n_base) * 7.5, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_brown) + c_brown * m_brown
    col[n_speck > 0.72] = c_cream
    col[n_speck < 0.24] = c_bark

    # Subtle fabric slub & ripstop grid tint + seam/pocket depth
    col *= (0.93 + 0.10 * slub[..., None] + 0.04 * rip_grid[..., None])
    col *= (1.0 - 0.36 * seams["groove"][..., None])
    col = col * (1.0 - 0.22 * seams["stitches"][..., None]) + seams["stitches"][..., None] * np.array([0.55, 0.51, 0.40], dtype=np.float32) * 0.22

    # Brass command collar & officer rank trim belt (v in [0.055..0.105])
    collar_band = ((v1 >= 0.055) & (v1 <= 0.105)).astype(np.float32)
    brass_edge = np.clip(1.0 - np.abs(v1 - 0.080) / 0.025, 0.0, 1.0)
    braid_rib = 0.5 + 0.5 * np.sin(u1 * np.float32(2.0 * np.pi * 120.0))
    brass_rgb = np.array([0.66, 0.52, 0.23], dtype=np.float32) * (0.86 + 0.22 * braid_rib[..., None])
    col = col * (1.0 - collar_band[..., None]) + brass_rgb * collar_band[..., None]

    # Subtle arid field dust wear on lower tunic
    dust_m = np.clip((dust - 0.48) * 1.4 * np.clip((v1 - 0.55) * 1.8, 0.15, 1.0), 0.0, 0.28)
    col = col * (1.0 - dust_m[..., None]) + np.array([0.58, 0.53, 0.42], dtype=np.float32) * dust_m[..., None]

    h_map = (
        weave_h * (1.0 - collar_band)
        + 0.35 * braid_rib * collar_band
        + 0.18 * seams["pocket_in"]
        - 0.72 * seams["groove"]
        + 0.42 * seams["stitches"]
        + 0.14 * seams["pucker"] * (slub - 0.5)
    )
    ao = np.clip(0.95 - 0.36 * seams["groove"] - 0.14 * dust_m - 0.10 * (1.0 - brass_edge) * collar_band, 0.32, 1.0)
    rough_cloth = np.clip(0.80 + 0.08 * (slub - 0.5) + 0.08 * dust_m - 0.05 * rip_grid, 0.68, 0.92)
    rough = rough_cloth * (1.0 - collar_band) + np.float32(0.32) * collar_band
    metal = np.broadcast_to(
        np.float32(0.02) * (1.0 - collar_band) + np.float32(0.78) * collar_band,
        (h_sz, w_sz),
    )
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.0), c2_skins.pack_arm(ao, rough, metal)


def gen_leader_east_emr_digiflora(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Authentic Russian EMR Digital Flora dark forest/moss pixel ripstop weave with stitched tactical seams & dark leather strap grain."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    weave_h, rip_grid = _ripstop_weave(u1, v1, thread_freq=380.0, grid_freq=48.0)
    seams = _stitched_uniform_seams(u1, v1, seam_w=0.0052)

    # High-density Russian EMR Digital Flora pixel camouflage
    px_macro = c2_skins.pixel_noise(u1, v1, 36, 36, seed=9201)
    px_mid   = c2_skins.pixel_noise(u1, v1, 72, 72, seed=9202)
    px_micro = c2_skins.pixel_noise(u1, v1, 168, 168, seed=9203)
    emr_val = 0.42 * px_macro + 0.36 * px_mid + 0.22 * px_micro

    c_sage   = np.array([0.38, 0.44, 0.30], dtype=np.float32)  # sunlit moss-sage pixel base
    c_forest = np.array([0.24, 0.33, 0.22], dtype=np.float32)  # deep pine-forest green
    c_moss   = np.array([0.46, 0.49, 0.31], dtype=np.float32)  # chartreuse-olive fleck
    c_bark   = np.array([0.26, 0.23, 0.18], dtype=np.float32)  # russet bark brown pixel

    col = c6._broadcast_rgb(tuple(c_sage), h_sz, w_sz)
    col = np.where((emr_val < 0.40)[..., None], c_forest, col)
    col = np.where((emr_val > 0.62)[..., None], c_moss, col)
    col = np.where((px_micro > 0.80)[..., None], c_bark, col)

    slub = c2_skins.fbm(u1, v1, 32, 3, seed=9204)
    col *= (0.93 + 0.10 * slub[..., None] + 0.04 * rip_grid[..., None])
    col *= (1.0 - 0.38 * seams["groove"][..., None])
    col = col * (1.0 - 0.20 * seams["stitches"][..., None]) + seams["stitches"][..., None] * np.array([0.36, 0.40, 0.28], dtype=np.float32) * 0.20

    # Dark pebbled officer leather Sam Browne strap / tactical belt (v in [0.74..0.85]) + steel buckle
    strap_m = ((v1 >= 0.74) & (v1 <= 0.85)).astype(np.float32)
    pebble = c2_skins.fbm(u1, v1, 64, 3, seed=9205)
    buckle_m = ((v1 >= 0.75) & (v1 <= 0.84) & (u1 >= 0.46) & (u1 <= 0.54)).astype(np.float32)
    leather_col = np.array([0.16, 0.12, 0.10], dtype=np.float32) * (0.85 + 0.30 * pebble[..., None])
    steel_col = np.array([0.52, 0.54, 0.56], dtype=np.float32)
    col = col * (1.0 - strap_m[..., None]) + leather_col * strap_m[..., None]
    col = col * (1.0 - buckle_m[..., None]) + steel_col * buckle_m[..., None]

    # Strap edge stitch lines
    strap_edge = np.exp(-(((np.minimum(np.abs(v1 - 0.748), np.abs(v1 - 0.842))) / 0.0025) ** 2)) * strap_m
    col = col * (1.0 - 0.25 * strap_edge[..., None]) + strap_edge[..., None] * np.array([0.38, 0.30, 0.22], dtype=np.float32) * 0.25

    h_map = (
        weave_h * (1.0 - strap_m)
        + (0.55 * pebble + 0.28) * strap_m * (1.0 - buckle_m)
        + 0.45 * buckle_m
        + 0.16 * seams["pocket_in"] * (1.0 - strap_m)
        - 0.70 * seams["groove"] * (1.0 - strap_m)
        + 0.38 * seams["stitches"] * (1.0 - strap_m)
    )
    ao = np.clip(0.94 - 0.38 * seams["groove"] * (1.0 - strap_m) - 0.18 * strap_edge, 0.30, 1.0)
    rough_cloth = np.clip(0.81 + 0.07 * (slub - 0.5) - 0.05 * rip_grid, 0.70, 0.92)
    rough_leather = np.clip(0.46 + 0.10 * (1.0 - pebble), 0.38, 0.58)
    rough = rough_cloth * (1.0 - strap_m) + rough_leather * strap_m * (1.0 - buckle_m) + np.float32(0.28) * buckle_m
    metal = np.float32(0.02) * (1.0 - buckle_m) + np.float32(0.84) * buckle_m
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.1), c2_skins.pack_arm(ao, rough, metal)


def gen_leader_axis_desert_officer(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Authentic Middle-Eastern olive-khaki & arid-sand woven field tunic fabric with woven shemagh check detail & dark tactical webbing."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    twill_h = _twill_weave(u1, v1, freq=300.0)
    seams = _stitched_uniform_seams(u1, v1, seam_w=0.0055)

    # Two-tone olive-khaki upper yoke / arid-sand lower tunic + field wear
    slub = c2_skins.fbm(u1, v1, 28, 4, seed=9301)
    dust = c2_skins.fbm(u1, v1, 10, 3, seed=9302)
    yoke_m = np.clip((0.40 - v1) * 40.0, 0.0, 1.0)

    c_olive_khaki = np.array([0.44, 0.42, 0.30], dtype=np.float32)
    c_arid_sand   = np.array([0.59, 0.52, 0.39], dtype=np.float32)
    col = np.broadcast_to(c_arid_sand * (1.0 - yoke_m[..., None]) + c_olive_khaki * yoke_m[..., None], (h_sz, w_sz, 3)).copy()
    col *= (0.92 + 0.12 * slub[..., None])

    # Woven Shemagh check scarf band across upper chest / collar zone (v in [0.06..0.22])
    shemagh_m = ((v1 >= 0.06) & (v1 <= 0.22)).astype(np.float32)
    chk_u = (np.floor(u1 * 128.0).astype(np.int32) % 2)
    chk_v = (np.floor(v1 * 128.0).astype(np.int32) % 2)
    houndstooth = ((chk_u ^ chk_v) == 1).astype(np.float32)
    border_stripe = (((v1 >= 0.07) & (v1 <= 0.085)) | ((v1 >= 0.195) & (v1 <= 0.21))).astype(np.float32)
    shemagh_col = np.where(
        (houndstooth > 0.5)[..., None],
        np.array([0.68, 0.63, 0.52], dtype=np.float32),
        np.array([0.21, 0.21, 0.19], dtype=np.float32),
    )
    shemagh_col = shemagh_col * (1.0 - border_stripe[..., None]) + np.array([0.20, 0.20, 0.18], dtype=np.float32) * border_stripe[..., None]
    cloth_folds = np.sin(u1 * np.float32(2.0 * np.pi * 14.0) + slub * 2.5) * 0.5 + 0.5
    col = col * (1.0 - shemagh_m[..., None]) + (shemagh_col * (0.85 + 0.18 * cloth_folds[..., None])) * shemagh_m[..., None]

    # Dark tactical nylon MOLLE webbing straps across waist/chest belt (v in [0.68..0.82])
    web_m = ((v1 >= 0.68) & (v1 <= 0.82)).astype(np.float32)
    molle_rib = 0.5 + 0.5 * np.sin(v1 * np.float32(2.0 * np.pi * 180.0))
    bar_tack = (((np.floor(u1 * 24.0).astype(np.int32) % 2) == 0) & (np.abs(((u1 * 24.0) % 1.0) - 0.5) < 0.08)).astype(np.float32) * web_m
    web_col = np.array([0.22, 0.22, 0.19], dtype=np.float32) * (0.86 + 0.20 * molle_rib[..., None])
    col = col * (1.0 - web_m[..., None]) + web_col * web_m[..., None]
    col = col * (1.0 - 0.30 * bar_tack[..., None]) + bar_tack[..., None] * np.array([0.36, 0.35, 0.29], dtype=np.float32) * 0.30

    # Stitched uniform seams + arid desert dust patina
    col *= (1.0 - 0.36 * seams["groove"][..., None] * (1.0 - shemagh_m[..., None]))
    dust_m = np.clip((dust - 0.45) * 1.5, 0.0, 0.26) * (1.0 - 0.5 * web_m)
    col = col * (1.0 - dust_m[..., None]) + np.array([0.62, 0.56, 0.43], dtype=np.float32) * dust_m[..., None]

    h_map = (
        0.35 * twill_h * (1.0 - web_m)
        + (0.40 * cloth_folds + 0.22 * houndstooth) * shemagh_m
        + (0.48 * molle_rib + 0.25 * bar_tack) * web_m
        + 0.16 * seams["pocket_in"] * (1.0 - web_m)
        - 0.70 * seams["groove"] * (1.0 - shemagh_m)
        + 0.38 * seams["stitches"] * (1.0 - shemagh_m)
    )
    ao = np.clip(0.95 - 0.34 * seams["groove"] - 0.14 * (1.0 - cloth_folds) * shemagh_m - 0.16 * web_m * (1.0 - molle_rib), 0.32, 1.0)
    rough = np.clip(0.82 * (1.0 - web_m) + 0.58 * web_m + 0.08 * (slub - 0.5) + 0.06 * dust_m, 0.50, 0.93)
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.0), c2_skins.pack_arm(ao, rough, metal)


def gen_leader_pac_type21_camo(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Authentic Indo-Pacific grey-sage/woodland modern digital uniform fabric weave with stitched tactical reinforcement panels."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    weave_h, rip_grid = _ripstop_weave(u1, v1, thread_freq=360.0, grid_freq=54.0)
    seams = _stitched_uniform_seams(u1, v1, seam_w=0.0052)

    # Modern Indo-Pacific Type-21 grey-sage & woodland digital micro-camo
    px_macro = c2_skins.pixel_noise(u1, v1, 32, 32, seed=9401)
    px_mid   = c2_skins.pixel_noise(u1, v1, 64, 64, seed=9402)
    px_micro = c2_skins.pixel_noise(u1, v1, 144, 144, seed=9403)
    digi = 0.45 * px_macro + 0.35 * px_mid + 0.20 * px_micro

    c_grey_sage = np.array([0.43, 0.46, 0.42], dtype=np.float32)  # modern grey-sage base
    c_pale_moss = np.array([0.52, 0.54, 0.45], dtype=np.float32)  # light sage-stone pixel
    c_woodland  = np.array([0.30, 0.36, 0.29], dtype=np.float32)  # slate woodland green
    c_pine_dark = np.array([0.21, 0.24, 0.22], dtype=np.float32)  # charcoal-pine fleck

    col = c6._broadcast_rgb(tuple(c_grey_sage), h_sz, w_sz)
    col = np.where((digi > 0.60)[..., None], c_pale_moss, col)
    col = np.where((digi < 0.38)[..., None], c_woodland, col)
    col = np.where((px_micro > 0.84)[..., None], c_pine_dark, col)

    slub = c2_skins.fbm(u1, v1, 34, 3, seed=9404)
    col *= (0.94 + 0.08 * slub[..., None] + 0.04 * rip_grid[..., None])

    # Stitched tactical Cordura reinforcement panels (shoulder/elbow pads & lower cuffs)
    r1_in, r1_gr = c6._rect_hatch(u1, v1, 0.08, 0.44, 0.12, 0.30, seam_w=0.0055)
    r2_in, r2_gr = c6._rect_hatch(u1, v1, 0.56, 0.92, 0.12, 0.30, seam_w=0.0055)
    r3_in, r3_gr = c6._rect_hatch(u1, v1, 0.12, 0.88, 0.66, 0.86, seam_w=0.0055)
    reinf_in = np.clip(r1_in + r2_in + r3_in, 0.0, 1.0)
    reinf_gr = np.clip(r1_gr + r2_gr + r3_gr, 0.0, 1.0)

    cordura_grid = 0.5 + 0.5 * np.sin(u1 * np.float32(2.0 * np.pi * 240.0)) * np.sin(v1 * np.float32(2.0 * np.pi * 240.0))
    col = col * (1.0 - 0.18 * reinf_in[..., None]) + reinf_in[..., None] * np.array([0.33, 0.36, 0.34], dtype=np.float32) * 0.18
    all_gr = np.clip(seams["groove"] + reinf_gr, 0.0, 1.0)
    col *= (1.0 - 0.36 * all_gr[..., None])
    col = col * (1.0 - 0.22 * seams["stitches"][..., None]) + seams["stitches"][..., None] * np.array([0.52, 0.54, 0.49], dtype=np.float32) * 0.22

    # Matte polymer tactical snap buttons on pocket corners
    snaps = np.zeros((h_sz, w_sz), dtype=np.float32)
    for sx, sy in ((0.18, 0.40), (0.34, 0.40), (0.66, 0.40), (0.82, 0.40)):
        ds = np.sqrt((u1 - sx) ** 2 + (v1 - sy) ** 2)
        snaps = np.maximum(snaps, np.clip(1.0 - ds / 0.012, 0.0, 1.0))
    col = col * (1.0 - 0.45 * snaps[..., None]) + snaps[..., None] * np.array([0.24, 0.26, 0.25], dtype=np.float32) * 0.45

    h_map = (
        weave_h * (1.0 - reinf_in)
        + 0.42 * cordura_grid * reinf_in
        + 0.22 * reinf_in
        + 0.18 * seams["pocket_in"]
        - 0.72 * all_gr
        + 0.40 * seams["stitches"]
        + 0.55 * snaps
    )
    ao = np.clip(0.95 - 0.38 * all_gr - 0.12 * snaps * 0.3, 0.32, 1.0)
    rough = np.clip(0.82 * (1.0 - reinf_in) + 0.71 * reinf_in + 0.06 * (slub - 0.5) - 0.26 * snaps, 0.42, 0.92)
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.0), c2_skins.pack_arm(ao, rough, metal)


C9_SKIN_GENERATORS = {
    "Leader_West_OCP_Multicam":   gen_leader_west_ocp_multicam,
    "Leader_East_EMR_Digiflora":  gen_leader_east_emr_digiflora,
    "Leader_Axis_Desert_Officer": gen_leader_axis_desert_officer,
    "Leader_Pac_Type21_Camo":     gen_leader_pac_type21_camo,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C9_SKIN_GENERATORS.items():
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
            f"  [OK] {name:28s} ({size}x{size} | lum={lum:.3f} rough={mean_rough:.2f} metal={mean_metal:.2f} | "
            f"D={b_d:,d}B, N={b_n:,d}B, ARM={b_arm:,d}B) in {dt}s",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == len(C9_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle9_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle9_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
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
