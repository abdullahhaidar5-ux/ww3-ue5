#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 8 Global Hero Landmarks, 6 New World Maps (126 Total!) & 2K PBR Skins
===========================================================================================
Unified, idempotent builder for Cycle 8 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, metric box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle8_Landmarks\\:
       - SM_WW3_Hero_BrandenburgGate.glb   (~36m x 14m x 24m | Mat_Hero_Limestone, Mat_Hero_Steel, Mat_Hero_Concrete)
       - SM_WW3_Hero_TajGateway.glb        (~32m x 16m x 28m | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_ChristRedeemer.glb    (~28m span x 14m x 38m | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_PentagonCitadel.glb   (~52m dia x 16m | Mat_Hero_Concrete, Mat_Hero_Glass, Mat_Hero_Steel)
  2. Add 6 New Real-World Global Maps (82 -> 88 canonical / 120 -> 126 total OSM maps & minimaps):
       - Content/Data/ww3_spec_manifest.json (preserving all existing 82 maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (120 -> 126 OSM maps, full Cycle-3/7-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs, 126 total)
  3. 4 Weathered 2048x2048 PBR Skin Sets (12 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle8_Skins2K\\:
       - Airlift_Grey_Tactical
       - Hovercraft_Naval_Skirt
       - EW_Urban_Digicam
       - SuperTank_Heavy_ERA_Charcoal

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle8_landmarks_maps_skins.py -- --only all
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
import build_cycle7_landmarks_maps_skins as c7  # noqa: E402
import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle8_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle8_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

SKIN_SIZE = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 8 Hero Landmarks, 6 Global Maps & 4 2K PBR Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

class Cycle8HeroBuilder(c7.Cycle7HeroBuilder):
    """Extends Cycle 7 HeroBuilder with pointed Indo-Saracenic arches, domes, and sculpted forms."""

    def sphere_cap(
        self,
        cx: float,
        cy: float,
        z_base: float,
        rx: float,
        ry: float,
        h: float,
        segs: int = 16,
        rings: int = 8,
        bulb: float = 1.0,
        mat: int = 0,
        smooth: bool = True,
    ) -> None:
        """Build a closed ribbed/bulbous dome shell resting at z_base and peaking at z_base + h."""
        ring_verts: List[List[Any]] = []
        for r_i in range(rings):
            t = r_i / float(rings)  # 0 (equator/base) -> < 1 (near apex)
            phi = t * (math.pi * 0.5)
            # Bulbous profile swells slightly above base before curving into apex
            scale_r = math.cos(phi) * (1.0 + (bulb - 1.0) * math.sin(phi * 1.4))
            z = z_base + h * math.sin(phi)
            row = []
            for s_i in range(segs):
                ang = 2.0 * math.pi * (s_i / segs)
                row.append(self.bm.verts.new((cx + rx * scale_r * math.cos(ang), cy + ry * scale_r * math.sin(ang), z)))
            ring_verts.append(row)

        apex = self.bm.verts.new((cx, cy, z_base + h))
        bottom_center = self.bm.verts.new((cx, cy, z_base))
        faces = []

        # Base cap
        for s_i in range(segs):
            s_n = (s_i + 1) % segs
            faces.append(self.bm.faces.new([bottom_center, ring_verts[0][s_n], ring_verts[0][s_i]]))

        # Side quad rings
        for r_i in range(rings - 1):
            for s_i in range(segs):
                s_n = (s_i + 1) % segs
                faces.append(self.bm.faces.new([
                    ring_verts[r_i][s_i],
                    ring_verts[r_i][s_n],
                    ring_verts[r_i + 1][s_n],
                    ring_verts[r_i + 1][s_i],
                ]))

        # Top cap triangles to apex
        top_row = ring_verts[-1]
        for s_i in range(segs):
            s_n = (s_i + 1) % segs
            faces.append(self.bm.faces.new([top_row[s_i], top_row[s_n], apex]))

        for f in faces:
            f.material_index = mat
            f.smooth = smooth

    def pointed_arch_span(
        self,
        p0: Tuple[float, float, float],
        p1: Tuple[float, float, float],
        z_spring: float,
        arch_rise: float,
        z_lintel: float,
        depth: float,
        mat: int = 0,
        segs: int = 8,
    ) -> None:
        """Build an Indo-Saracenic pointed/ogive arch ring + spandrel fill between p0 and p1."""
        dx = p1[0] - p0[0]
        dy = p1[1] - p0[1]
        span = math.hypot(dx, dy)
        if span < 10.0:
            return
        yaw = math.degrees(math.atan2(dy, dx))
        mx, my = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
        ux, uy = dx / span, dy / span
        crown_z = z_spring + arch_rise
        if z_lintel > crown_z + 10.0:
            bh = z_lintel - crown_z
            self.box(mx, my, crown_z + bh * 0.5, span, depth, bh, mat=mat, rz=yaw)

        # Pointed two-center ogive curve: left half rises smoothly to sharp apex, right mirrors
        pts: List[Tuple[float, float]] = []
        half_n = max(3, segs // 2)
        for k in range(half_n + 1):
            t = k / float(half_n)  # 0 at left impost -> 1 at apex
            u = -0.5 * span * (1.0 - t) ** 1.18
            z = z_spring + arch_rise * (math.sin(t * math.pi * 0.5) ** 0.85)
            pts.append((u, z))
        for k in range(1, half_n + 1):
            t = k / float(half_n)  # 0 at apex -> 1 at right impost
            u = 0.5 * span * (t ** 1.18)
            z = z_spring + arch_rise * (math.cos(t * math.pi * 0.5) ** 0.85)
            pts.append((u, z))

        for k in range(len(pts) - 1):
            u0, z0 = pts[k]
            u1, z1 = pts[k + 1]
            q0 = (mx + ux * u0, my + uy * u0, z0)
            q1 = (mx + ux * u1, my + uy * u1, z1)
            self.strut(q0, q1, depth * 0.30, mat=mat, segs=6)
            um = 0.5 * (u0 + u1)
            zm = 0.5 * (z0 + z1)
            seg_len = max(12.0, abs(u1 - u0) * 1.06)
            if z_lintel > zm + 8.0:
                fill_h = z_lintel - zm
                self.box(mx + ux * um, my + uy * um, zm + fill_h * 0.5, seg_len, depth * 0.88, fill_h, mat=mat, rz=yaw)


def build_hero_brandenburg_gate(b: Cycle8HeroBuilder) -> None:
    """~36m wide x 14m deep x 24m tall Berlin Brandenburg Gate: 12 fluted Doric columns (5 passageways), wing pavilions, dentil attic & bronze Quadriga."""
    M_LIME, M_STEEL, M_CONCRETE = 0, 1, 2

    # 1. Pariser Platz Stepped Stone Plaza (~36m x 14m footprint)
    b.box(0.0, 0.0, 22.0, 3600.0, 1400.0, 44.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 56.0, 3440.0, 1260.0, 24.0, mat=M_LIME)
    # Processional central cobbled approach stripes + perimeter bollards
    b.box(0.0, 0.0, 72.0, 2360.0, 1180.0, 12.0, mat=M_CONCRETE)
    for bx in range(-1620, 1650, 270):
        for sy in (-660.0, 660.0):
            b.cyl(float(bx), sy, 92.0, 16.0, 14.0, 96.0, 8, mat=M_STEEL)

    # 2. Flanking Neoclassical Doric Wing Pavilions (Guardhouses at x = +-1460 cm)
    for sx in (-1.0, 1.0):
        px = sx * 1455.0
        b.box(px, 0.0, 465.0, 560.0, 960.0, 790.0, mat=M_LIME)
        b.box(px, 0.0, 875.0, 610.0, 1010.0, 38.0, mat=M_LIME)
        b.box(px, 0.0, 925.0, 580.0, 980.0, 62.0, mat=M_LIME)
        # Wing colonnade portico columns on front/back faces & wrought-iron grille doors
        for cx in (px - 180.0, px, px + 180.0):
            for sy in (-515.0, 515.0):
                b.box(cx, sy, 96.0, 92.0, 92.0, 56.0, mat=M_LIME)
                b.cyl(cx, sy, 490.0, 38.0, 32.0, 730.0, 12, mat=M_LIME)
                b.box(cx, sy, 868.0, 84.0, 84.0, 30.0, mat=M_LIME)
        for sy in (-484.0, 484.0):
            b.box(px, sy, 360.0, 240.0, 24.0, 480.0, mat=M_STEEL)
        # Roof balustrade merlons on wing pavilions
        for off in range(-220, 240, 110):
            for sy in (-465.0, 465.0):
                b.box(px + float(off), sy, 985.0, 48.0, 36.0, 62.0, mat=M_LIME)

    # 3. 12 Fluted Doric Columns in 2 Rows forming 5 Grand Passageways (z = 68 -> 1360 cm)
    col_xs = [-1025.0, -615.0, -205.0, 205.0, 615.0, 1025.0]
    col_ys = [-345.0, 345.0]
    for cx in col_xs:
        for cy in col_ys:
            # Stepped Doric base block
            b.box(cx, cy, 94.0, 168.0, 168.0, 52.0, mat=M_LIME)
            # 16-segment fluted/faceted Doric shaft (slight entasis taper)
            b.cyl(cx, cy, 690.0, 74.0, 61.0, 1140.0, 16, mat=M_LIME, smooth=False)
            # Subtle vertical flute ribs on front/back/sides
            for ang_i in range(8):
                ang = ang_i * (math.pi / 4.0)
                fx = cx + math.cos(ang) * 67.0
                fy = cy + math.sin(ang) * 67.0
                b.box(fx, fy, 690.0, 12.0, 12.0, 1100.0, mat=M_LIME, rz=math.degrees(ang))
            # Echinus capital collar + square abacus block
            b.cyl(cx, cy, 1280.0, 62.0, 88.0, 48.0, 16, mat=M_LIME)
            b.box(cx, cy, 1322.0, 166.0, 166.0, 38.0, mat=M_LIME)

    # Internal transverse stone partition walls between the 6 column pairs (leaving 5 open drive-through passageways!)
    for cx in col_xs:
        b.box(cx, 0.0, 690.0, 112.0, 560.0, 1180.0, mat=M_LIME)
        # Bronze classical relief plaque & plinth trim on each internal passageway pier
        for sx in (-1.0, 1.0):
            b.box(cx + sx * 60.0, 0.0, 680.0, 10.0, 260.0, 340.0, mat=M_STEEL)
        # Coffered archway lintel tie between paired columns
        b.box(cx, 0.0, 1295.0, 150.0, 820.0, 92.0, mat=M_LIME)

    # 4. Classical Entablature, Triglyph Frieze, Dentil Cornice & Attic Story (z = 1340 -> 1860 cm)
    # Main architrave beam
    b.box(0.0, 0.0, 1395.0, 2320.0, 920.0, 110.0, mat=M_LIME)
    # Triglyph & metope Doric frieze band
    b.box(0.0, 0.0, 1505.0, 2300.0, 900.0, 118.0, mat=M_LIME)
    for tx in range(-1080, 1120, 120):
        for sy in (-462.0, 462.0):
            b.box(float(tx), sy, 1505.0, 36.0, 24.0, 108.0, mat=M_LIME)
            b.box(float(tx) + 60.0, sy, 1505.0, 64.0, 10.0, 84.0, mat=M_STEEL)

    # Projecting Dentil-Trimmed Cornice
    b.box(0.0, 0.0, 1585.0, 2430.0, 1030.0, 48.0, mat=M_LIME)
    for dx in range(-1150, 1180, 72):
        for sy in (-500.0, 500.0):
            b.box(float(dx), sy, 1562.0, 34.0, 46.0, 28.0, mat=M_LIME)
    for dy in range(-450, 480, 72):
        for sx in (-1200.0, 1200.0):
            b.box(sx, float(dy), 1562.0, 46.0, 34.0, 28.0, mat=M_LIME)

    # Stepped Neoclassical Attic Wall & Central Relief Panel (z = 1610 -> 1860 cm)
    b.box(0.0, 0.0, 1730.0, 2240.0, 840.0, 240.0, mat=M_LIME)
    for px in (-1060.0, -640.0, -220.0, 220.0, 640.0, 1060.0):
        for sy in (-428.0, 428.0):
            b.box(px, sy, 1730.0, 64.0, 26.0, 240.0, mat=M_LIME)
    # Central sculptural bronze relief frieze over the main royal passageway
    for sy in (-426.0, 426.0):
        b.box(0.0, sy, 1730.0, 740.0, 18.0, 140.0, mat=M_STEEL)
    b.box(0.0, 0.0, 1868.0, 2320.0, 910.0, 42.0, mat=M_LIME)

    # 5. Roof Pedestal & Crowning Sculpted Bronze Quadriga Chariot + 4 Horses (z = 1890 -> 2400 cm)
    b.box(0.0, 0.0, 1945.0, 740.0, 460.0, 115.0, mat=M_LIME)
    b.box(0.0, 0.0, 2015.0, 680.0, 410.0, 32.0, mat=M_LIME)

    # Bronze Chariot Box + Two Spoked Wheels (at y = +95 cm, horses galloping toward -Y)
    b.box(0.0, 95.0, 2115.0, 130.0, 125.0, 92.0, mat=M_STEEL)
    b.box(0.0, 38.0, 2130.0, 136.0, 22.0, 110.0, mat=M_STEEL)
    for wx in (-78.0, 78.0):
        b.cyl(wx, 95.0, 2085.0, 56.0, 56.0, 18.0, 14, mat=M_STEEL, ry=90.0)
        b.cyl(wx, 95.0, 2085.0, 16.0, 16.0, 28.0, 8, mat=M_STEEL, ry=90.0)

    # Victoria Charioteer Figure + Raised Staff with Eagle & Wreath peaking cleanly at 2400 cm (24.0m)
    b.cyl(0.0, 98.0, 2195.0, 26.0, 18.0, 118.0, 10, mat=M_STEEL)  # draped torso/skirt
    b.cyl(0.0, 98.0, 2270.0, 15.0, 15.0, 32.0, 10, mat=M_STEEL)   # head
    # Swept wings
    for sx in (-1.0, 1.0):
        b.box(sx * 48.0, 120.0, 2245.0, 74.0, 16.0, 86.0, mat=M_STEEL, ry=-sx * 24.0, rz=sx * 16.0)
    # Victory standard staff + wreath ring peaking at z = 2400 cm
    b.strut((14.0, 86.0, 2205.0), (22.0, 40.0, 2378.0), 5.5, mat=M_STEEL, segs=6)
    b.cyl(22.0, 40.0, 2372.0, 28.0, 28.0, 10.0, 12, mat=M_STEEL, rx=90.0)

    # 4 Galloping Bronze Horses fanned abreast (facing -Y)
    for hx, yaw_h, lift in ((-195.0, -10.0, 18.0), (-65.0, -3.0, 6.0), (65.0, 3.0, 12.0), (195.0, 10.0, 22.0)):
        rad = math.radians(yaw_h)
        sx_d, sy_d = math.sin(rad), -math.cos(rad)
        hy_c = -62.0
        # Barrel torso
        b.cyl(hx, hy_c, 2138.0, 28.0, 26.0, 128.0, 10, mat=M_STEEL, rx=90.0, rz=yaw_h)
        # Arched neck & sculpted head
        neck_x, neck_y = hx + sx_d * 56.0, hy_c + sy_d * 56.0
        b.strut((hx + sx_d * 38.0, hy_c + sy_d * 38.0, 2150.0), (neck_x + sx_d * 26.0, neck_y + sy_d * 26.0, 2232.0 + lift * 0.4), 19.0, mat=M_STEEL, segs=8)
        head_x, head_y = neck_x + sx_d * 28.0, neck_y + sy_d * 28.0
        b.strut((head_x, head_y, 2232.0 + lift * 0.4), (head_x + sx_d * 42.0, head_y + sy_d * 42.0, 2202.0 + lift * 0.4), 12.0, mat=M_STEEL, segs=8)
        # Hind legs & rearing forelegs
        for lx_off in (-14.0, 14.0):
            b.strut((hx + lx_off - sx_d * 42.0, hy_c - sy_d * 42.0, 2128.0), (hx + lx_off - sx_d * 52.0, hy_c - sy_d * 52.0, 2032.0), 7.5, mat=M_STEEL, segs=6)
            b.strut((hx + lx_off + sx_d * 44.0, hy_c + sy_d * 44.0, 2132.0), (hx + lx_off + sx_d * 78.0, hy_c + sy_d * 78.0, 2060.0 + lift), 7.0, mat=M_STEEL, segs=6)
        # Flowing tail & rein traces back to chariot
        b.strut((hx - sx_d * 58.0, hy_c - sy_d * 58.0, 2145.0), (hx - sx_d * 86.0, hy_c - sy_d * 86.0, 2092.0), 6.0, mat=M_STEEL, segs=6)
        b.strut((hx, hy_c + sy_d * 20.0, 2140.0), (hx * 0.35, 65.0, 2130.0), 3.2, mat=M_STEEL, segs=4)


def build_hero_taj_gateway(b: Cycle8HeroBuilder) -> None:
    """~32m wide x 16m deep x 28m tall Mumbai Gateway of India: grand pointed Indo-Saracenic arch, 4 octagonal dome turrets & stepped harbor plaza."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Stepped Apollo Bunder Harbor Waterfront Plaza (~32m x 16m)
    b.box(0.0, 0.0, 38.0, 3200.0, 1600.0, 76.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 96.0, 2960.0, 1380.0, 40.0, mat=M_LIME)
    # Harbor promenade stairs on front (-Y) and rear (+Y) sea-wall approach
    for st in range(4):
        z_s = 18.0 + st * 24.0
        b.box(0.0, -760.0 + st * 42.0, z_s * 0.5, 1360.0, 56.0, z_s, mat=M_CONCRETE)
        b.box(0.0,  760.0 - st * 42.0, z_s * 0.5, 1360.0, 56.0, z_s, mat=M_CONCRETE)
    # Sea-wall mooring bollards & perimeter iron railings
    for bx in range(-1400, 1450, 350):
        for sy in (-660.0, 660.0):
            b.cyl(float(bx), sy, 138.0, 20.0, 16.0, 52.0, 8, mat=M_STEEL)

    # 2. Central Indo-Saracenic Triumphal Arch Structure (z = 116 -> 2080 cm)
    # Flanking massive basalt-sandstone arch piers around the 760cm wide grand central portal
    for sx in (-1.0, 1.0):
        # Inner grand portal pier (x = +-510 cm)
        b.box(sx * 525.0, 0.0, 1080.0, 310.0, 880.0, 1930.0, mat=M_LIME)
        # Outer pavilion wing block with recessed side pointed archways (x = +-940 cm)
        b.box(sx * 950.0, 0.0, 980.0, 260.0, 820.0, 1730.0, mat=M_LIME)
        # Pointed side archways spanning x = +-680..+-820
        b.pointed_arch_span(
            (sx * 645.0, 0.0, 116.0), (sx * 855.0, 0.0, 116.0),
            z_spring=740.0, arch_rise=260.0, z_lintel=1480.0, depth=760.0, mat=M_LIME, segs=6,
        )
        # Ornate bronze jali lattice screen inside side archways
        b.box(sx * 750.0, 0.0, 560.0, 190.0, 36.0, 740.0, mat=M_STEEL)
        # Upper jharokha stone cornice balcony & carved corbels on flanking piers
        for sy in (-475.0, 475.0):
            b.box(sx * 525.0, sy, 1360.0, 240.0, 95.0, 36.0, mat=M_LIME)
            b.box(sx * 525.0, sy, 1425.0, 210.0, 20.0, 96.0, mat=M_STEEL)
            b.box(sx * 950.0, sy * 0.94, 1280.0, 200.0, 84.0, 34.0, mat=M_LIME)

    # Grand Central Pointed Indo-Saracenic Triumphal Arch (span = 760 cm, crown ~1640 cm)
    b.pointed_arch_span(
        (-380.0, 0.0, 116.0), (380.0, 0.0, 116.0),
        z_spring=1060.0, arch_rise=560.0, z_lintel=2050.0, depth=860.0, mat=M_LIME, segs=10,
    )
    # Recessed bronze archway spandrel boss medallions & vaulted rib trim
    for sy in (-442.0, 442.0):
        for sx in (-260.0, 260.0):
            b.cyl(sx, sy, 1690.0, 46.0, 46.0, 18.0, 12, mat=M_STEEL, rx=90.0)
    # Deep projecting Indo-Saracenic chhajja cornice & parapet cresting (z = 2020..2160 cm)
    b.box(0.0, 0.0, 2065.0, 2180.0, 980.0, 54.0, mat=M_LIME)
    b.box(0.0, 0.0, 2130.0, 2040.0, 880.0, 84.0, mat=M_LIME)
    for mx in range(-920, 960, 140):
        for sy in (-440.0, 440.0):
            b.box(float(mx), sy, 2195.0, 62.0, 34.0, 52.0, mat=M_LIME)

    # 3. 4 Octagonal Corner Turrets with Balcony Collars, Onion Domes & Spires (x = +-1050, y = +-440)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            tx, ty = sx * 1060.0, sy * 440.0
            b.prism(tx, ty, 116.0, 8, 175.0, 160.0, 1980.0, mat=M_LIME)
            # Projecting octagonal gallery balcony rings
            for bz in (980.0, 1520.0, 2090.0):
                b.prism(tx, ty, bz, 8, 205.0, 205.0, 42.0, mat=M_LIME)
            # Open octagonal chhatri lantern columns (z = 2132..2340 cm)
            b.prism(tx, ty, 2132.0, 8, 130.0, 130.0, 210.0, mat=M_STEEL)
            for k in range(8):
                ang = k * (math.pi / 4.0)
                px = tx + math.cos(ang) * 145.0
                py = ty + math.sin(ang) * 145.0
                b.box(px, py, 2237.0, 24.0, 24.0, 210.0, mat=M_LIME)
            # Turret octagonal cornice & bulbous dome + spire
            b.prism(tx, ty, 2342.0, 8, 175.0, 175.0, 38.0, mat=M_LIME)
            b.sphere_cap(tx, ty, 2380.0, 152.0, 152.0, 175.0, segs=12, rings=6, bulb=1.12, mat=M_LIME)
            b.cyl(tx, ty, 2595.0, 14.0, 4.0, 95.0, 8, mat=M_STEEL)

    # 4. Grand Central Octagonal Drum, Ribbed Bulbous Dome & Finial Spire peaking at 2800 cm (28.0m)
    b.prism(0.0, 0.0, 2130.0, 8, 520.0, 485.0, 250.0, mat=M_LIME)
    # Recessed clerestory arches around the central drum
    for k in range(8):
        ang = k * (math.pi / 4.0)
        dx, dy = math.cos(ang) * 470.0, math.sin(ang) * 470.0
        b.box(dx, dy, 2255.0, 22.0, 140.0, 145.0, mat=M_STEEL, rz=math.degrees(ang))
    b.prism(0.0, 0.0, 2380.0, 8, 515.0, 515.0, 42.0, mat=M_LIME)
    b.sphere_cap(0.0, 0.0, 2422.0, 465.0, 465.0, 258.0, segs=16, rings=8, bulb=1.10, mat=M_LIME)
    # Lotus base & bronze pinnacle finial reaching 2800 cm (28.0m)
    b.cyl(0.0, 0.0, 2685.0, 56.0, 24.0, 45.0, 10, mat=M_LIME)
    b.cyl(0.0, 0.0, 2745.0, 14.0, 4.0, 110.0, 8, mat=M_STEEL)


def build_hero_christ_redeemer(b: Cycle8HeroBuilder) -> None:
    """~28m arm span x 14m terrace x 38m tall Rio Corcovado Christ the Redeemer: stepped granite mountain terrace, Art Deco pedestal & outstretched-arms limestone statue."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # 1. Corcovado Granite Summit Terrace & Monumental Viewing Stairs (z = 0 -> 580 cm)
    b.prism(0.0, 0.0, 0.0, 10, 860.0, 790.0, 180.0, mat=M_CONCRETE)
    b.prism(0.0, 0.0, 180.0, 10, 770.0, 710.0, 160.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 425.0, 1280.0, 1180.0, 170.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 535.0, 1220.0, 1120.0, 52.0, mat=M_LIME)

    # Sweeping granite viewing stairs descending -Y approach (z = 40 -> 540 cm)
    for st in range(12):
        sz = 42.0 + st * 42.0
        sy = -780.0 + st * 36.0
        b.box(0.0, sy, sz * 0.5, 520.0, 44.0, sz, mat=M_CONCRETE)
    for sx in (-285.0, 285.0):
        b.strut((sx, -780.0, 85.0), (sx, -350.0, 560.0), 26.0, mat=M_LIME, segs=6)

    # Observation deck steel perimeter safety railings
    for sx in (-590.0, 590.0):
        b.box(sx, 0.0, 598.0, 12.0, 1080.0, 68.0, mat=M_STEEL)
    for sy in (-540.0, 540.0):
        b.box(0.0, sy, 598.0, 1180.0, 12.0, 68.0, mat=M_STEEL)

    # 2. Octagonal Art Deco Granite/Limestone Pedestal (z = 560 -> 1400 cm = 14.0m)
    b.box(0.0, 0.0, 620.0, 760.0, 760.0, 120.0, mat=M_CONCRETE)
    b.prism(0.0, 0.0, 680.0, 8, 370.0, 325.0, 640.0, mat=M_LIME)
    # Vertical Art Deco fluted pedestal pilasters + recessed chapel bronze portal
    for k in range(8):
        ang = k * (math.pi / 4.0)
        px, py = math.cos(ang) * 340.0, math.sin(ang) * 340.0
        b.box(px, py, 990.0, 38.0, 42.0, 600.0, mat=M_CONCRETE, rz=math.degrees(ang))
    b.box(0.0, -342.0, 810.0, 155.0, 24.0, 250.0, mat=M_STEEL)
    # Pedestal observation crown collar & flared statue plinth
    b.prism(0.0, 0.0, 1320.0, 8, 365.0, 365.0, 48.0, mat=M_CONCRETE)
    b.prism(0.0, 0.0, 1368.0, 8, 315.0, 285.0, 42.0, mat=M_LIME)

    # 3. Monumental Limestone Art Deco Statue (z = 1410 -> 3800 cm, 28m arm span!)
    # Sculpted flowing Art Deco columnar robe with stylized vertical fold ribs
    robe_tiers = [
        (1410.0, 265.0, 242.0, 480.0),
        (1890.0, 242.0, 226.0, 520.0),
        (2410.0, 226.0, 238.0, 460.0),
        (2870.0, 238.0, 258.0, 310.0),
    ]
    for z0, r0, r1, h in robe_tiers:
        b.cyl(0.0, 0.0, z0 + h * 0.5, r0, r1, h, 14, mat=M_LIME, smooth=False)
    # Vertical Art Deco robe pleats & central draped mantle sash
    for k in range(10):
        ang = k * (math.pi / 5.0)
        rx = math.cos(ang) * 235.0
        ry = math.sin(ang) * 215.0
        b.box(rx, ry, 2280.0, 28.0, 38.0, 1680.0, mat=M_LIME, rz=math.degrees(ang))
    b.box(0.0, -215.0, 2460.0, 185.0, 72.0, 1280.0, mat=M_LIME)

    # Broad Art Deco Shoulders & Chest Mantle (z = 3040..3240 cm)
    b.box(0.0, 0.0, 3130.0, 760.0, 340.0, 230.0, mat=M_LIME)
    b.cyl(0.0, -30.0, 3180.0, 250.0, 210.0, 180.0, 12, mat=M_LIME)

    # Outstretched Arms spanning 28.0 meters (x = -1400 .. +1400 cm)
    for sx in (-1.0, 1.0):
        # Upper arm + forearm cylinder core
        b.strut((sx * 320.0, 0.0, 3155.0), (sx * 1245.0, 0.0, 3145.0), 112.0, mat=M_LIME, segs=12)
        # Hanging Art Deco draped sleeve cloak wedge under each outstretched arm
        for seg in range(5):
            ax = sx * (440.0 + seg * 165.0)
            drop_h = 280.0 - seg * 42.0
            b.box(ax, 12.0, 3135.0 - drop_h * 0.45, 168.0, 105.0, drop_h, mat=M_LIME)
        # Wrist cuff & stylized open outstretched hand reaching x = +-1400 cm (28.0m total span!)
        b.box(sx * 1315.0, 0.0, 3145.0, 170.0, 96.0, 130.0, mat=M_LIME)
        for fy in (-32.0, -10.0, 12.0, 34.0):
            b.box(sx * 1385.0, fy, 3145.0, 48.0, 16.0, 22.0, mat=M_LIME)
        # Subtle lightning arrester pin on wrist/hand
        b.cyl(sx * 1310.0, 0.0, 3230.0, 4.0, 2.0, 45.0, 6, mat=M_STEEL)

    # Sculpted Art Deco Neck & Serene Downward-Tilted Head (peaking at z = 3800 cm = 38.0m)
    b.cyl(0.0, -12.0, 3315.0, 118.0, 104.0, 175.0, 12, mat=M_LIME)
    # Head cranium + faceted Art Deco beard/face tilted slightly forward (-Y)
    b.cyl(0.0, -32.0, 3550.0, 152.0, 165.0, 380.0, 12, mat=M_LIME, rx=10.0, smooth=False)
    b.box(0.0, -128.0, 3525.0, 165.0, 115.0, 240.0, mat=M_LIME, rx=10.0)
    b.box(0.0, -178.0, 3555.0, 38.0, 44.0, 95.0, mat=M_LIME, rx=8.0)   # nose bridge
    b.box(0.0, -162.0, 3625.0, 155.0, 48.0, 34.0, mat=M_LIME, rx=10.0)  # brow ridge
    # Swept Art Deco crown hair mass & summit lightning rod peaking at 3800 cm (38.0m)
    b.sphere_cap(0.0, -18.0, 3690.0, 168.0, 175.0, 92.0, segs=12, rings=5, bulb=1.0, mat=M_LIME, smooth=False)
    b.cyl(0.0, -18.0, 3782.0, 4.5, 2.0, 36.0, 6, mat=M_STEEL)


def build_hero_pentagon_citadel(b: Cycle8HeroBuilder) -> None:
    """~52m diameter x 16m tall Washington DC Pentagon Citadel: 5 concentric pentagonal rings, radial spoke corridors, central green courtyard pavilion, helipad & comms radomes."""
    M_CONCRETE, M_GLASS, M_STEEL = 0, 1, 2

    def pent_ring(
        r_mid: float,
        wall_w: float,
        z_bot: float,
        height: float,
        has_windows: bool = True,
        has_roof: bool = True,
    ) -> None:
        verts = []
        for k in range(5):
            ang = math.radians(k * 72.0 - 90.0)
            verts.append((r_mid * math.cos(ang), r_mid * math.sin(ang)))
        for k in range(5):
            p0 = verts[k]
            p1 = verts[(k + 1) % 5]
            mx, my = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
            seg_len = math.hypot(p1[0] - p0[0], p1[1] - p0[1]) + wall_w * 0.62
            yaw = math.degrees(math.atan2(p1[1] - p0[1], p1[0] - p0[0]))
            # Concrete structural facade wall
            b.box(mx, my, z_bot + height * 0.5, seg_len, wall_w, height, mat=M_CONCRETE, rz=yaw)
            if has_windows:
                # 3 continuous horizontal ribbon-glass window tiers
                for f_i in range(3):
                    wz = z_bot + 240.0 + f_i * 310.0
                    b.box(mx, my, wz, seg_len * 0.94, wall_w + 18.0, 145.0, mat=M_GLASS, rz=yaw)
                # Vertical stripped-classical limestone pilasters along the outer bay
                n_pil = 6
                for pi in range(-n_pil, n_pil + 1):
                    t = pi / float(n_pil + 1)
                    ux = (p1[0] - p0[0]) / max(1.0, math.hypot(p1[0] - p0[0], p1[1] - p0[1]))
                    uy = (p1[1] - p0[1]) / max(1.0, math.hypot(p1[0] - p0[0], p1[1] - p0[1]))
                    px = mx + ux * (t * seg_len * 0.44)
                    py = my + uy * (t * seg_len * 0.44)
                    b.box(px, py, z_bot + height * 0.5, 28.0, wall_w + 26.0, height - 30.0, mat=M_CONCRETE, rz=yaw)
            if has_roof:
                # Pitched dark-steel hipped roof ridge over each concentric ring
                b.box(mx, my, z_bot + height + 32.0, seg_len * 1.01, wall_w + 32.0, 64.0, mat=M_STEEL, rz=yaw)
                b.box(mx, my, z_bot + height + 78.0, seg_len * 0.98, wall_w * 0.44, 42.0, mat=M_STEEL, rz=yaw)

    # 1. 5-Sided Pentagonal Base Plaza & Security Bollard Perimeter (~52m diameter)
    b.prism(0.0, 0.0, 0.0, 5, 2740.0, 2700.0, 60.0, mat=M_CONCRETE, rz=18.0)
    b.prism(0.0, 0.0, 60.0, 5, 2580.0, 2560.0, 32.0, mat=M_CONCRETE, rz=18.0)
    # Perimeter blast barriers around the 5 corners & approaches
    for k in range(5):
        ang0 = math.radians(k * 72.0 - 90.0)
        ang1 = math.radians(((k + 1) % 5) * 72.0 - 90.0)
        p0 = (2640.0 * math.cos(ang0), 2640.0 * math.sin(ang0))
        p1 = (2640.0 * math.cos(ang1), 2640.0 * math.sin(ang1))
        for t in (0.15, 0.35, 0.50, 0.65, 0.85):
            bx = p0[0] + (p1[0] - p0[0]) * t
            by = p0[1] + (p1[1] - p0[1]) * t
            b.box(bx, by, 102.0, 65.0, 65.0, 60.0, mat=M_STEEL)

    # 2. Concentric Pentagonal Building Rings (Outer Ring E, Ring C, Inner Ring A, z = 92 -> 1240 cm)
    pent_ring(r_mid=2220.0, wall_w=300.0, z_bot=92.0, height=1120.0, has_windows=True, has_roof=True)
    pent_ring(r_mid=1680.0, wall_w=240.0, z_bot=92.0, height=1060.0, has_windows=True, has_roof=True)
    pent_ring(r_mid=1160.0, wall_w=220.0, z_bot=92.0, height=1000.0, has_windows=True, has_roof=True)

    # Monumental River & Mall Entrance Porticos on two faces of Outer Ring E
    for k in (0, 2):
        ang0 = math.radians(k * 72.0 - 90.0)
        ang1 = math.radians(((k + 1) % 5) * 72.0 - 90.0)
        mx = 0.5 * (2220.0 * math.cos(ang0) + 2220.0 * math.cos(ang1))
        my = 0.5 * (2220.0 * math.sin(ang0) + 2220.0 * math.sin(ang1))
        nx, ny = math.cos(math.radians(k * 72.0 - 54.0)), math.sin(math.radians(k * 72.0 - 54.0))
        yaw = k * 72.0 - 54.0
        b.box(mx + nx * 185.0, my + ny * 185.0, 620.0, 140.0, 560.0, 960.0, mat=M_CONCRETE, rz=yaw)
        b.box(mx + nx * 245.0, my + ny * 245.0, 1110.0, 190.0, 620.0, 75.0, mat=M_CONCRETE, rz=yaw)
        b.box(mx + nx * 255.0, my + ny * 255.0, 420.0, 24.0, 320.0, 540.0, mat=M_GLASS, rz=yaw)

    # 3. 10 Radial Connecting Spoke Corridors spanning Outer -> Inner rings across light-well courts
    for k in range(10):
        ang = math.radians(k * 36.0 - 90.0)
        rx, ry = math.cos(ang), math.sin(ang)
        mid_r = 1690.0
        b.box(rx * mid_r, ry * mid_r, 560.0, 1120.0, 130.0, 880.0, mat=M_CONCRETE, rz=math.degrees(ang))
        b.box(rx * mid_r, ry * mid_r, 1020.0, 1100.0, 148.0, 48.0, mat=M_STEEL, rz=math.degrees(ang))

    # 4. Central Open 5-Sided Courtyard & Glazed Ground-Zero Command Pavilion
    b.prism(0.0, 0.0, 92.0, 5, 920.0, 920.0, 16.0, mat=M_CONCRETE, rz=18.0)
    # Central pentagonal cafe / command atrium pavilion
    b.prism(0.0, 0.0, 108.0, 5, 220.0, 220.0, 240.0, mat=M_GLASS, rz=18.0)
    b.prism(0.0, 0.0, 348.0, 5, 260.0, 240.0, 46.0, mat=M_STEEL, rz=18.0)
    # Courtyard diagonal walkways meeting the central pavilion
    for k in range(5):
        ang = math.radians(k * 72.0 - 54.0)
        b.box(math.cos(ang) * 520.0, math.sin(ang) * 520.0, 112.0, 620.0, 95.0, 16.0, mat=M_CONCRETE, rz=math.degrees(ang))

    # 5. Rooftop Helipad Pad & Communications Radomes peaking at 1600 cm (16.0m)
    # Helipad deck perched on the +X / -Y outer ring wing
    hx, hy = 1580.0, -1080.0
    b.cyl(hx, hy, 1315.0, 360.0, 350.0, 48.0, 16, mat=M_STEEL)
    b.cyl(hx, hy, 1344.0, 330.0, 330.0, 14.0, 16, mat=M_CONCRETE)
    # Painted raised "H" bars on helipad
    b.box(hx - 85.0, hy, 1356.0, 28.0, 190.0, 10.0, mat=M_STEEL)
    b.box(hx + 85.0, hy, 1356.0, 28.0, 190.0, 10.0, mat=M_STEEL)
    b.box(hx, hy, 1356.0, 170.0, 28.0, 10.0, mat=M_STEEL)

    # 3 Rooftop Communications Radomes & Command Lattice Mast peaking at 1600 cm (16.0m)
    radome_sites = [(-1540.0, 1120.0, 165.0), (-1820.0, -780.0, 135.0), (1450.0, 1280.0, 145.0)]
    for rx, ry, rad in radome_sites:
        b.box(rx, ry, 1335.0, rad * 1.9, rad * 1.9, 65.0, mat=M_CONCRETE)
        b.sphere_cap(rx, ry, 1368.0, rad, rad, rad * 1.25, segs=14, rings=6, bulb=1.05, mat=M_CONCRETE)
    # Central rooftop tactical communications lattice mast (z = 1310 -> 1600 cm = 16.0m)
    mx, my = -1540.0, 1120.0
    b.box(mx + 260.0, my - 180.0, 1390.0, 110.0, 110.0, 175.0, mat=M_STEEL)
    b.cyl(mx + 260.0, my - 180.0, 1525.0, 18.0, 5.0, 150.0, 8, mat=M_STEEL)


HERO_SPECS: List[Tuple[str, Callable[[Cycle8HeroBuilder], None], Tuple[str, ...], Optional[str]]] = [
    ("SM_WW3_Hero_BrandenburgGate", build_hero_brandenburg_gate, ("Mat_Hero_Limestone", "Mat_Hero_Steel",    "Mat_Hero_Concrete"), None),
    ("SM_WW3_Hero_TajGateway",      build_hero_taj_gateway,      ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"),    None),
    ("SM_WW3_Hero_ChristRedeemer",  build_hero_christ_redeemer,  ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"),    None),
    ("SM_WW3_Hero_PentagonCitadel", build_hero_pentagon_citadel, ("Mat_Hero_Concrete",  "Mat_Hero_Glass",    "Mat_Hero_Steel"),    None),
]


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = c6._require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        c6._clear_scene(bpy)
        mats = c6._create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = Cycle8HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = c6._fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C8 Landmark] {stem:30s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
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
    report_path = out_dir / "cycle8_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle8_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: 6 New Real-World Global Maps (82 -> 88 Canonical / 120 -> 126 Total!)
# ==============================================================================

C8_MAPS: List[Dict[str, Any]] = [
    {
        "id": "berlin_spree",
        "name": "Berlin: Spree Government Quarter",
        "theme": "urban",
        "tag": "berlin · spree · brandenburg",
        "desc": "Neoclassical Pariser Platz colonnade, Spree River crossings, Tiergarten avenues, and fortified Reichstag government boulevards.",
        "status": "pending",
        "has_water": True,
        "lat": 52.5163,
        "lon": 13.3777,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "brandenburg_gate",
        "town_names": ["Mitte", "Tiergarten", "Moabit", "Kreuzberg", "Potsdamer Platz", "Spreebogen"],
        "roads": [
            "Strasse des 17. Juni",
            "Unter den Linden",
            "Friedrichstrasse",
            "Wilhelmstrasse",
            "Moltke Bridge Crossing",
        ],
        "landmarks": ["Brandenburg Gate", "Reichstag Citadel", "Spreebend Terminal"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "washington_potomac",
        "name": "Washington: Potomac Bridges",
        "theme": "urban",
        "tag": "washington · potomac · pentagon",
        "desc": "Pentagon concentric defense citadel, Arlington Memorial Bridge approaches, Potomac riverfront parks, and federal monument avenues.",
        "status": "pending",
        "has_water": True,
        "lat": 38.8719,
        "lon": -77.0563,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "pentagon_citadel",
        "town_names": ["Arlington", "Foggy Bottom", "Rosslyn", "Crystal City", "National Mall", "Georgetown"],
        "roads": [
            "I-395 Potomac Crossing",
            "Memorial Bridge Causeway",
            "Constitution Avenue",
            "George Washington Pkwy",
            "Route 110 Pentagon Loop",
        ],
        "landmarks": ["Pentagon Citadel", "Potomac Command Quay", "Federal Reserve Bastion"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "mumbai_harbor",
        "name": "Mumbai: Arabian Sea Port",
        "theme": "coastal",
        "tag": "mumbai · arabian · gateway",
        "desc": "Colaba waterfront basalt triumphal arch, Apollo Bunder ferry slips, Ballard Estate container piers, and Arabian Sea naval approaches.",
        "status": "pending",
        "has_water": True,
        "lat": 18.9220,
        "lon": 72.8347,
        "terrain_archetype": "TaiwanStrait",
        "biome": "tropical_coast",
        "hero_landmark": "taj_gateway",
        "town_names": ["Colaba", "Apollo Bunder", "Fort District", "Ballard Estate", "Nariman Point", "Mazgaon"],
        "roads": [
            "Marine Drive Promenade",
            "Chhatrapati Shivaji Marg",
            "Shahid Bhagat Singh Rd",
            "Eastern Freeway Causeway",
            "Bandra-Worli Sea Link",
        ],
        "landmarks": ["Gateway of India", "Mumbai Container Quay", "Naval Dockyard Tower"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "village_villa"],
    },
    {
        "id": "rio_guanabara",
        "name": "Rio: Guanabara Bay",
        "theme": "coastal",
        "tag": "rio · guanabara · corcovado",
        "desc": "Steep Atlantic granite coastal peaks crowned by the Corcovado monument, Copacabana causeways, and Guanabara Bay naval berths.",
        "status": "pending",
        "has_water": True,
        "lat": -22.9519,
        "lon": -43.2105,
        "terrain_archetype": "GibraltarRock",
        "biome": "tropical_coast",
        "hero_landmark": "christ_redeemer",
        "town_names": ["Botafogo", "Copacabana", "Flamengo", "Santa Teresa", "Laranjeiras", "Urca"],
        "roads": [
            "Avenida Atlantica",
            "Estrada das Paineiras",
            "Aterro do Flamengo Hwy",
            "Rio-Niteroi Bridge Approach",
            "Tunel Reboucas Corridor",
        ],
        "landmarks": ["Corcovado Summit Statue", "Guanabara Naval Quay", "Sugarloaf Signal Bastion"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "village_villa", "suburb_house"],
    },
    {
        "id": "kashmir_siachen",
        "name": "Kashmir: High-Altitude Pass",
        "theme": "snow",
        "tag": "kashmir · siachen · glacier",
        "desc": "Glacial Himalayan razorback ridges, fortified high-altitude concrete bunkers, avalanche switchbacks, and frozen helipad supply depots.",
        "status": "pending",
        "has_water": False,
        "lat": 35.4212,
        "lon": 77.1095,
        "terrain_archetype": "SalangPass",
        "biome": "snow_ridge",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Nubra Base", "Bilafond Ridge", "Saltoro Sector", "Partapur", "Sasoma", "Bana Post"],
        "roads": [
            "Saltoro Ridge Supply Track",
            "Nubra Valley Convoy Hwy",
            "Khardung Switchback",
            "Glacier Forward Approach",
            "Siachen Helipad Spur",
        ],
        "landmarks": ["Saltoro Command Bunker", "Nubra Forward Depot", "Glacier Radar Spire"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["industrial_depot", "village_villa", "suburb_house"],
    },
    {
        "id": "singapore_malacca",
        "name": "Malacca Strait: Container Hub",
        "theme": "coastal",
        "tag": "singapore · malacca · strait",
        "desc": "Ultra-dense container mega-terminal piers, Keppel Harbor shipping lanes, Marina Bay skyline towers, and Malacca Strait choke point.",
        "status": "pending",
        "has_water": True,
        "lat": 1.2644,
        "lon": 103.8220,
        "terrain_archetype": "TaiwanStrait",
        "biome": "tropical_coast",
        "hero_landmark": "taipei_tower",
        "town_names": ["Marina Bay", "Tanjong Pagar", "Keppel Harbor", "Sentosa", "Jurong Port", "Pasir Panjang"],
        "roads": [
            "Marina Coastal Expressway",
            "Ayer Rajah Expressway",
            "Keppel Road Terminal",
            "Sentosa Gateway Causeway",
            "West Coast Highway",
        ],
        "landmarks": ["Marina Spire Tower", "Tanjong Pagar Mega-Port", "Sentosa Coastal Battery"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
]


def update_manifest_c8(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 8 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C8_MAPS:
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


def _build_base_osm_spec_c8(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c8_{mid}"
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


def build_c8_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec_c8(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, c6._seed_rng(f"c8::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, c6._seed_rng(f"c8::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, c6._seed_rng(f"c8::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, c6._seed_rng(f"c8::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, c6._seed_rng(f"c8_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    c6._guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + c6._seed_rng(f"c8::cnt::{mid}").randint(0, 4)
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
    total_manifest_maps, added = update_manifest_c8(MANIFEST_PATH)
    print(f"[C8 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C8_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C8_MAPS:
        mid = spec["id"]
        osm_spec = build_c8_enriched_osm(spec)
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
    print(f"[C8 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {
        "manifest_maps": total_manifest_maps,
        "total_osm": total_osm,
        "total_minimaps": total_mm,
        "maps": records,
    }


# ==============================================================================
# PART 3: 4 Weathered 2048x2048 PBR Skin Sets (12 Lossless RGB8 PNGs)
# ==============================================================================

def gen_airlift_grey_tactical(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. AMC tactical slate-grey aircraft fuselage panels, flush rivet lines, cargo door seams & turbine exhaust streaks."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 10, stagger=True, seam_w=0.0075, bolt_freq=14, flush_fasteners=True, weld_strength=0.0)

    micro = c2_skins.fbm(u1, v1, 32, 4, seed=8101)
    wear_n = c2_skins.fbm(u1, v1, 14, 3, seed=8102)
    exhaust_n = c2_skins.fbm(u1, v1, 18, 4, seed=8103, base_py=3)
    chip_n = c2_skins.fbm(u1, v1, 28, 3, seed=8104)

    # AMC tactical slate-grey aircraft fuselage base
    col = c6._broadcast_rgb((0.41, 0.44, 0.47), h_sz, w_sz)
    col *= (0.91 + 0.12 * p["pvar"][..., None] + 0.08 * micro[..., None])

    # Recessed rear cargo ramp / paratroop crew doors & recessed gasket seams
    d1_in, d1_gr = c6._rect_hatch(u1, v1, 0.12, 0.36, 0.24, 0.74, seam_w=0.0055)
    d2_in, d2_gr = c6._rect_hatch(u1, v1, 0.62, 0.88, 0.34, 0.68, seam_w=0.0055)
    door_gr = np.clip(d1_gr + d2_gr, 0.0, 1.0)
    door_in = np.clip(d1_in + d2_in, 0.0, 1.0)

    # Dark anti-glare / walkway wing-root stripes + high-vis caution rescue outline
    walk_band = ((v1 >= 0.12) & (v1 <= 0.165)).astype(np.float32)
    caution_line = ((v1 >= 0.168) & (v1 <= 0.178) & (u1 >= 0.10) & (u1 <= 0.90)).astype(np.float32)
    col = col * (1.0 - 0.55 * walk_band[..., None]) + np.array([0.23, 0.25, 0.27], dtype=np.float32) * (0.55 * walk_band[..., None])
    col = col * (1.0 - 0.75 * caution_line[..., None]) + np.array([0.66, 0.54, 0.18], dtype=np.float32) * (0.75 * caution_line[..., None])

    # Turbine exhaust soot plumes along upper-mid nacelle belt (v in [0.42, 0.68])
    plume_zone = np.exp(-(((v1 - 0.55) / 0.12) ** 2))
    exhaust_m = np.clip((exhaust_n - 0.44) * 2.1 * plume_zone, 0.0, 0.62)
    col = col * (1.0 - exhaust_m[..., None]) + np.array([0.16, 0.17, 0.18], dtype=np.float32) * exhaust_m[..., None]

    # Bare aluminum skin chips around panel edges & door latches
    chips = np.clip(p["edge_band"] * (chip_n - 0.40) * 2.5, 0.0, 0.78)
    alum = np.array([0.62, 0.65, 0.68], dtype=np.float32)
    col = col * (1.0 - chips[..., None]) + alum * chips[..., None]

    # Panel seams, cargo door grooves & flush rivets
    col *= (1.0 - 0.44 * p["seam"][..., None])
    col *= (1.0 - 0.48 * door_gr[..., None])
    riv_neg = np.clip(-p["bolts"], 0.0, 1.0)
    riv_pos = np.clip(p["bolts"], 0.0, 1.0)
    col = col * (1.0 - 0.34 * riv_neg[..., None]) + riv_pos[..., None] * (alum * 0.28)

    h_map = (
        0.22 * micro
        - 0.72 * p["seam"]
        + 0.48 * p["bolts"]
        + 0.18 * door_in
        - 0.88 * door_gr
        - 0.16 * chips
        + 0.08 * (wear_n - 0.5)
    )
    ao = np.clip(0.95 - 0.38 * p["seam"] - 0.42 * door_gr - 0.18 * exhaust_m - 0.10 * riv_neg, 0.26, 1.0)
    rough = np.clip(0.49 + 0.10 * (micro - 0.5) + 0.24 * exhaust_m + 0.18 * walk_band - 0.22 * chips, 0.24, 0.84)
    metal = np.clip(0.18 + 0.66 * chips + 0.45 * riv_pos - 0.10 * exhaust_m, 0.08, 0.86)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.2), c2_skins.pack_arm(ao, rough, metal)


def gen_hovercraft_naval_skirt(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Weathered marine grey-steel deck plating, non-skid walkways, salt-spray wear & tie-down rings."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 8, stagger=True, seam_w=0.009, bolt_freq=10, weld_strength=0.68)

    micro = c2_skins.fbm(u1, v1, 36, 4, seed=8201)
    grit = c2_skins.fbm(u1, v1, 92, 3, seed=8202)
    salt_n = c2_skins.fbm(u1, v1, 14, 4, seed=8203, base_py=5)

    # Marine haze-grey naval steel plating
    col = c6._broadcast_rgb((0.39, 0.42, 0.45), h_sz, w_sz)

    # Coarse dark non-skid walkway strips along u in [0.16..0.34] and [0.66..0.84]
    walkway = (((u1 >= 0.16) & (u1 <= 0.34)) | ((u1 >= 0.66) & (u1 <= 0.84))).astype(np.float32)
    col = col * (1.0 - 0.56 * walkway[..., None]) + np.array([0.19, 0.21, 0.23], dtype=np.float32) * (0.56 * walkway[..., None])

    # Recessed steel tie-down rings / padeye sockets (8x8 deck grid)
    tx = (u1 * 8.0) % 1.0 - 0.5
    ty = (v1 * 8.0) % 1.0 - 0.5
    d_ring = np.sqrt((tx / 8.0) ** 2 + (ty / 8.0) ** 2)
    pad_pit = np.clip(1.0 - d_ring / 0.011, 0.0, 1.0) * (1.0 - 0.6 * walkway)
    pad_ring = np.clip(1.0 - np.abs(d_ring - 0.0125) / 0.0038, 0.0, 1.0)

    # White/yellow sea-spray deck edge hazard stripe along u ~ 0.145 & 0.855
    stripe = (((u1 >= 0.142) & (u1 <= 0.156)) | ((u1 >= 0.844) & (u1 <= 0.858))).astype(np.float32)
    col = col * (1.0 - 0.72 * stripe[..., None]) + np.array([0.74, 0.62, 0.20], dtype=np.float32) * (0.72 * stripe[..., None])

    # Salt-spray mineral crust along lower hull / skirt zone
    salt_band = np.clip((v1 - 0.42) * 1.9, 0.20, 1.0)
    salt_m = np.clip((salt_n - 0.47) * 2.1 * salt_band, 0.0, 0.48)
    col = col * (1.0 - salt_m[..., None]) + np.array([0.58, 0.60, 0.62], dtype=np.float32) * salt_m[..., None]
    col = col * (1.0 - 0.52 * pad_pit[..., None]) + pad_ring[..., None] * np.array([0.46, 0.48, 0.51], dtype=np.float32) * 0.65

    extra_h = 0.45 * grit * walkway - 0.85 * pad_pit + 0.42 * pad_ring + 0.14 * salt_m + 0.12 * micro
    extra_ao = 0.44 * pad_pit
    d_u8, n_u8, arm_u8 = c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=8210, base_rough=0.68,
        steel_rgb=(0.52, 0.54, 0.56),
        mud_rgb=None, mud_strength=0.0,
        chip_strength=0.58, streak_strength=0.45, rust_strength=0.52,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.8,
    )
    # Increase roughness on coarse non-skid walkway bands
    rough_f = np.clip(arm_u8[..., 1].astype(np.float32) / 255.0 + 0.16 * walkway + 0.06 * salt_m, 0.25, 0.94)
    metal_f = np.clip(arm_u8[..., 2].astype(np.float32) / 255.0 + 0.52 * pad_ring - 0.10 * walkway, 0.04, 0.84)
    arm_u8 = c2_skins.pack_arm(arm_u8[..., 0].astype(np.float32) / 255.0, rough_f, metal_f)
    return d_u8, n_u8, arm_u8


def gen_ew_urban_digicam(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Modern pixelated urban-olive digital camouflage armor panels, sensor vents & latch hardware."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 8, stagger=False, seam_w=0.0085, bolt_freq=10, weld_strength=0.45)

    # Multi-scale pixelated digital camouflage blocks
    px_macro = c2_skins.pixel_noise(u1, v1, 24, 24, seed=8301)
    px_mid   = c2_skins.pixel_noise(u1, v1, 48, 48, seed=8302)
    px_micro = c2_skins.pixel_noise(u1, v1, 96, 96, seed=8303)
    digi_val = 0.50 * px_macro + 0.34 * px_mid + 0.16 * px_micro

    c_dark_olive = np.array([0.23, 0.26, 0.22], dtype=np.float32)
    c_mid_olive  = np.array([0.36, 0.40, 0.33], dtype=np.float32)
    c_urban_grey = np.array([0.46, 0.48, 0.45], dtype=np.float32)
    c_sand_olive = np.array([0.52, 0.49, 0.40], dtype=np.float32)

    col = c6._broadcast_rgb(tuple(c_mid_olive), h_sz, w_sz)
    col = np.where((digi_val < 0.36)[..., None], c_dark_olive, col)
    col = np.where((digi_val > 0.56)[..., None], c_urban_grey, col)
    col = np.where((digi_val > 0.72)[..., None], c_sand_olive, col)

    # Louvered EW avionics / radar cooling vents + armored sensor access hatches
    l1_m, l1_h = c2_skins.louver_vents(u1, v1, 0.10, 0.38, 0.12, 0.30, slats=12)
    l2_m, l2_h = c2_skins.louver_vents(u1, v1, 0.62, 0.90, 0.12, 0.30, slats=12)
    vent_m = np.clip(l1_m + l2_m, 0.0, 1.0)
    vent_h = l1_h + l2_h

    h1_in, h1_gr = c6._rect_hatch(u1, v1, 0.14, 0.42, 0.46, 0.80)
    h2_in, h2_gr = c6._rect_hatch(u1, v1, 0.58, 0.86, 0.46, 0.80)
    hatch_in = np.clip(h1_in + h2_in, 0.0, 1.0)
    hatch_gr = np.clip(h1_gr + h2_gr, 0.0, 1.0)

    # Heavy external cam-latch hardware bars along hatch openings
    latches = np.zeros((h_sz, w_sz), dtype=np.float32)
    for lx, ly in ((0.405, 0.56), (0.405, 0.70), (0.595, 0.56), (0.595, 0.70)):
        dl = np.sqrt(((u1 - lx) / 0.011) ** 2 + ((v1 - ly) / 0.022) ** 2)
        latches = np.maximum(latches, np.clip(1.0 - dl, 0.0, 1.0))

    col *= (1.0 - 0.44 * hatch_gr[..., None])
    col = col * (1.0 - 0.24 * vent_m[..., None]) + vent_m[..., None] * np.array([0.22, 0.24, 0.22], dtype=np.float32) * 0.24
    col = col * (1.0 - 0.22 * latches[..., None]) + latches[..., None] * np.array([0.50, 0.52, 0.54], dtype=np.float32) * 0.22

    extra_h = 0.24 * hatch_in - 0.82 * hatch_gr + 0.62 * vent_h + 0.58 * latches
    extra_ao = 0.42 * hatch_gr + 0.28 * vent_m
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=8310, base_rough=0.69,
        steel_rgb=(0.51, 0.53, 0.54),
        mud_rgb=(0.38, 0.36, 0.30), mud_strength=0.36,
        chip_strength=0.58, streak_strength=0.40,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.7,
    )


def gen_supertank_heavy_era_charcoal(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Heavy matte gunmetal-charcoal composite armor with thick beveled ERA brick array & battle scorch weathering."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=10, weld_strength=0.80)
    era = c2_skins.era_brick_layer(u1, v1, 10, 6, band_v_min=0.14, band_v_max=0.72, seed=8401)

    # Matte gunmetal-charcoal composite armor (balanced non-crushed PBR dark tone)
    col = c6._broadcast_rgb((0.25, 0.26, 0.28), h_sz, w_sz)
    col *= era["var"][..., None]
    # Thick chamfered ERA brick border grooves & angled heavy bolt bosses
    col *= (1.0 - 0.54 * era["gap"][..., None])
    col = col * (1.0 - 0.16 * era["bolts"][..., None]) + era["bolts"][..., None] * np.array([0.48, 0.50, 0.52], dtype=np.float32) * 0.16

    # Chipped bare-steel highlights along beveled ERA brick edges
    era_edge = np.clip(era["bevel"] * (1.0 - era["bevel"]) * 4.0, 0.0, 1.0)
    edge_wear_n = c2_skins.fbm(u1, v1, 24, 3, seed=8402)
    era_chips = np.clip(era_edge * (edge_wear_n - 0.42) * 2.8, 0.0, 0.85)
    col = col * (1.0 - era_chips[..., None]) + np.array([0.52, 0.54, 0.56], dtype=np.float32) * era_chips[..., None]

    extra_h = 0.42 * era["bevel"] - 0.90 * era["gap"] + 0.64 * era["bolts"] - 0.18 * era_chips
    extra_ao = 0.48 * era["gap"]
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=8410, base_rough=0.74,
        steel_rgb=(0.54, 0.56, 0.58),
        mud_rgb=(0.28, 0.24, 0.19), mud_strength=0.40,
        chip_strength=0.76, streak_strength=0.50, soot_strength=0.68,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=4.0,
    )


C8_SKIN_GENERATORS = {
    "Airlift_Grey_Tactical":        gen_airlift_grey_tactical,
    "Hovercraft_Naval_Skirt":       gen_hovercraft_naval_skirt,
    "EW_Urban_Digicam":             gen_ew_urban_digicam,
    "SuperTank_Heavy_ERA_Charcoal": gen_supertank_heavy_era_charcoal,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C8_SKIN_GENERATORS.items():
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
        "status": "OK" if len(records) == len(C8_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle8_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle8_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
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
