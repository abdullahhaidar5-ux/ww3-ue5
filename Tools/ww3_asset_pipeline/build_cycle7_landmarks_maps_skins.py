#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 7 Global Hero Landmarks, 6 New World Maps (120 Total!) & 2K PBR Skins
===========================================================================================
Unified, idempotent builder for Cycle 7 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, metric box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle7_Landmarks\\:
       - SM_WW3_Hero_BigBenTower.glb  (~48m tall, ~16m base | Mat_Hero_Limestone, Mat_Hero_Steel, Mat_Hero_Glass, Mat_Hero_Concrete)
       - SM_WW3_Hero_SydneyOpera.glb  (~24m tall, ~44m wide | Mat_Hero_Concrete, Mat_Hero_Glass, Mat_Hero_Limestone)
       - SM_WW3_Hero_Colosseum.glb    (~24m tall, ~46m x 38m | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_TokyoTower.glb   (~52m tall, ~20m base | Mat_Hero_Steel, Mat_Hero_Concrete, Mat_Hero_Glass)
  2. Upgrade London & Tokyo Hero Landmarks + Add 6 New Global Maps:
       - Content/Data/Maps/london_thames_osm.json -> hero_landmark = "big_ben_tower"
       - Content/Data/Maps/tokyo_bay_osm.json     -> hero_landmark = "tokyo_tower"
       - Content/Data/ww3_spec_manifest.json (76 -> 82 canonical maps, preserving all existing maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (114 -> 120 OSM maps, full Cycle-3/6-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs, 120 total)
  3. 4 Weathered 2048x2048 PBR Skin Sets (12 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle7_Skins2K\\:
       - SPG_NATO_Camo_CARC
       - Submarine_Anechoic_Black
       - Carrier_FlightDeck_NonSkid
       - Bomber_Stealth_RAM_Charcoal

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle7_landmarks_maps_skins.py -- --only all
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
import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle7_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle7_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

SKIN_SIZE = 2048

# Register vivid international-orange steel for Tokyo Tower while preserving Cycle 6's palette
c6.HERO_MAT_PALETTE["Mat_Hero_TokyoRed"] = ((0.64, 0.16, 0.10, 1.0), 0.72, 0.38, 0.60)


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 7 Hero Landmarks, 6 Global Maps & 4 2K PBR Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

class Cycle7HeroBuilder(c6.HeroBuilder):
    """Extends Cycle 6 HeroBuilder with curved Opera sail shells and elliptical/arch primitives."""

    def add_solid_grid(
        self,
        outer_grid: List[List[Tuple[float, float, float]]],
        inner_grid: List[List[Tuple[float, float, float]]],
        mat: int = 0,
        smooth: bool = True,
    ) -> None:
        """Stitch an open quad-grid pair (outer + inner surfaces + perimeter rim) into a closed solid shell."""
        rows = len(outer_grid)
        cols = len(outer_grid[0])
        out_v = [[self.bm.verts.new(p) for p in row] for row in outer_grid]
        in_v = [[self.bm.verts.new(p) for p in row] for row in inner_grid]

        created_faces = []
        for r in range(rows - 1):
            for c in range(cols - 1):
                f1 = self.bm.faces.new([out_v[r][c], out_v[r + 1][c], out_v[r + 1][c + 1], out_v[r][c + 1]])
                f2 = self.bm.faces.new([in_v[r][c], in_v[r][c + 1], in_v[r + 1][c + 1], in_v[r + 1][c]])
                created_faces.extend((f1, f2))

        # Perimeter walls along r=0, r=rows-1, c=0, c=cols-1
        for c in range(cols - 1):
            created_faces.append(self.bm.faces.new([out_v[0][c], out_v[0][c + 1], in_v[0][c + 1], in_v[0][c]]))
            created_faces.append(self.bm.faces.new([out_v[-1][c + 1], out_v[-1][c], in_v[-1][c], in_v[-1][c + 1]]))
        for r in range(rows - 1):
            created_faces.append(self.bm.faces.new([out_v[r + 1][0], out_v[r][0], in_v[r][0], in_v[r + 1][0]]))
            created_faces.append(self.bm.faces.new([out_v[r][-1], out_v[r + 1][-1], in_v[r + 1][-1], in_v[r][-1]]))

        for f in created_faces:
            f.material_index = mat
            f.smooth = smooth

    def opera_sail_shell(
        self,
        bx: float,
        by: float,
        bz: float,
        reach_x: float,
        half_w: float,
        height: float,
        yaw_deg: float = 0.0,
        lean_deg: float = 16.0,
        thickness: float = 34.0,
        mat: int = 0,
        glass_mat: Optional[int] = None,
        rib_mat: Optional[int] = None,
    ) -> None:
        """
        Build one iconic spherical-ribbed Sydney Opera House concrete sail shell + optional fanned glass mouth.
        Local coordinates before yaw_deg: shell opens toward +X (or -X if reach_x < 0), spans Y in [-half_w, +half_w].
        """
        nu, nv = 12, 12
        dir_x = 1.0 if reach_x >= 0.0 else -1.0
        span_x = abs(reach_x)
        lean_rad = math.radians(lean_deg)
        cos_y, sin_y = math.cos(math.radians(yaw_deg)), math.sin(math.radians(yaw_deg))

        def to_world(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
            return (bx + lx * cos_y - ly * sin_y, by + lx * sin_y + ly * cos_y, bz + lz)

        outer_grid: List[List[Tuple[float, float, float]]] = []
        inner_grid: List[List[Tuple[float, float, float]]] = []

        for iu in range(nu + 1):
            u = iu / float(nu)  # 0 = rear base hinge -> 1 = pointed ridge apex
            # Sweeping curved spine rising and thrusting toward dir_x
            x_sp = dir_x * span_x * (0.12 + 0.88 * math.sin(u * math.pi * 0.5)) + dir_x * height * math.sin(lean_rad) * (u ** 1.35)
            z_sp = height * (math.sin(u * math.pi * 0.5) ** 0.92)
            # Transverse half-width swells slightly mid-vault then tapers cleanly to a sharp ridge crest
            w_u = half_w * math.sin((1.0 - 0.86 * u) * math.pi * 0.5) * (1.0 - 0.14 * u)
            w_u = max(18.0, w_u)
            row_o: List[Tuple[float, float, float]] = []
            row_i: List[Tuple[float, float, float]] = []
            for iv in range(nv + 1):
                v = -1.0 + 2.0 * (iv / float(nv))  # -1..+1 transverse arch
                av = abs(v)
                # Pointed gothic-spherical cross-section arching downward at edges
                arch_drop = height * (0.34 * (1.0 - u * 0.55)) * (av ** 1.65)
                x_back = -dir_x * span_x * 0.22 * (av ** 1.5) * (1.0 - 0.35 * u)
                lx = x_sp + x_back
                ly = v * w_u
                lz = max(0.0, z_sp - arch_drop)
                row_o.append(to_world(lx, ly, lz))

                # Inner surface offset inward along approximate normal (toward spine center)
                nx_in = -dir_x * thickness * 0.55
                ny_in = -v * thickness * 0.65
                nz_in = -thickness * (0.85 - 0.35 * av)
                row_i.append(to_world(lx + nx_in, ly + ny_in, max(0.0, lz + nz_in)))
            outer_grid.append(row_o)
            inner_grid.append(row_i)

        self.add_solid_grid(outer_grid, inner_grid, mat=mat, smooth=True)

        # Fanned glass curtain wall & radial structural mullions closing the front shell mouth (u ~ 0.68..0.95)
        if glass_mat is not None:
            m_rib = rib_mat if rib_mat is not None else mat
            mouth_u = 0.88
            x_top = dir_x * span_x * (0.12 + 0.88 * math.sin(mouth_u * math.pi * 0.5)) + dir_x * height * math.sin(lean_rad) * (mouth_u ** 1.35)
            z_top = height * (math.sin(mouth_u * math.pi * 0.5) ** 0.92) * 0.94
            w_m = half_w * 0.82
            # Stepped/fanned glass wall wedge under the shell mouth
            fan_segs = 6
            for k in range(fan_segs):
                t0 = -1.0 + 2.0 * (k / fan_segs)
                t1 = -1.0 + 2.0 * ((k + 1) / fan_segs)
                tm = 0.5 * (t0 + t1)
                h_pane = z_top * (1.0 - 0.42 * (tm * tm))
                w_pane = (w_m / fan_segs) * 1.95
                px = x_top * (0.72 - 0.14 * abs(tm))
                py = tm * w_m
                wx, wy, wz = to_world(px, py, h_pane * 0.5)
                self.box(wx, wy, wz, 26.0, w_pane, h_pane, mat=glass_mat, rz=yaw_deg)
                # Structural mullion rib
                mx, my, mz = to_world(px + dir_x * 10.0, py, h_pane * 0.5)
                self.box(mx, my, mz, 18.0, 14.0, h_pane + 14.0, mat=m_rib, rz=yaw_deg)

    def arch_span(
        self,
        p0: Tuple[float, float, float],
        p1: Tuple[float, float, float],
        z_spring: float,
        arch_rise: float,
        z_lintel: float,
        depth: float,
        mat: int = 0,
        segs: int = 6,
    ) -> None:
        """Build a stone arcade arch lintel + spandrel spanning between two columns p0 and p1."""
        dx = p1[0] - p0[0]
        dy = p1[1] - p0[1]
        span = math.hypot(dx, dy)
        if span < 10.0:
            return
        yaw = math.degrees(math.atan2(dy, dx))
        mx, my = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
        # Spandrel lintel beam above the arch crown
        crown_z = z_spring + arch_rise
        if z_lintel > crown_z + 10.0:
            bh = z_lintel - crown_z
            self.box(mx, my, crown_z + bh * 0.5, span, depth, bh, mat=mat, rz=yaw)
        # Semicircular arch voussoir ring segments
        for k in range(segs):
            a0 = math.pi * (k / segs)
            a1 = math.pi * ((k + 1) / segs)
            am = 0.5 * (a0 + a1)
            u0 = -0.5 * span * math.cos(a0)
            u1 = -0.5 * span * math.cos(a1)
            z0 = z_spring + arch_rise * math.sin(a0)
            z1 = z_spring + arch_rise * math.sin(a1)
            ux, uy = dx / span, dy / span
            q0 = (mx + ux * u0, my + uy * u0, z0)
            q1 = (mx + ux * u1, my + uy * u1, z1)
            self.strut(q0, q1, depth * 0.34, mat=mat, segs=6)
            # Fill spandrel drop up to lintel
            um = 0.5 * (u0 + u1)
            zm = 0.5 * (z0 + z1)
            if z_lintel > zm + 8.0:
                fill_h = z_lintel - zm
                self.box(mx + ux * um, my + uy * um, zm + fill_h * 0.5, (span / segs) * 0.96, depth * 0.88, fill_h, mat=mat, rz=yaw)


def build_hero_big_ben_tower(b: Cycle7HeroBuilder) -> None:
    """~16m x 16m x 48m Elizabeth Tower (Big Ben) + Westminster gothic stone terrace & 4 circular clock dials."""
    M_LIME, M_STEEL, M_GLASS, M_CONCRETE = 0, 1, 2, 3

    # 1. Westminster Embankment Terrace Plinth & Flanking Palace Gothic Wings (~16m x 16m base)
    b.box(0.0, 0.0, 35.0, 1600.0, 1600.0, 70.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 90.0, 1460.0, 1460.0, 40.0, mat=M_LIME)
    for st in range(4):
        b.box(0.0, -760.0 + st * 45.0, 22.0 + st * 18.0, 720.0, 60.0, 22.0, mat=M_CONCRETE)

    # Flanking Palace of Westminster wings on -X and +X
    for sx in (-1.0, 1.0):
        wx = sx * 530.0
        b.box(wx, 0.0, 360.0, 460.0, 1080.0, 500.0, mat=M_LIME)
        b.box(wx, 0.0, 622.0, 480.0, 1100.0, 28.0, mat=M_LIME)
        # Crenellated gothic parapet merlons & lancet windows
        for py in range(-450, 500, 150):
            b.box(wx + sx * 210.0, float(py), 658.0, 54.0, 74.0, 48.0, mat=M_LIME)
            b.box(wx + sx * 226.0, float(py), 370.0, 18.0, 66.0, 280.0, mat=M_GLASS)
            b.box(wx + sx * 234.0, float(py), 370.0, 10.0, 12.0, 280.0, mat=M_STEEL)
        for py in (-500.0, -180.0, 180.0, 500.0):
            b.box(wx + sx * 236.0, py, 390.0, 44.0, 44.0, 580.0, mat=M_LIME)
            b.frustum(wx + sx * 236.0, py, 680.0, 42.0, 42.0, 8.0, 8.0, 95.0, mat=M_LIME)

    # 2. Main Elizabeth Tower Gothic Stone Shaft (z = 110 -> 2780 cm)
    b.box(0.0, 0.0, 270.0, 780.0, 780.0, 320.0, mat=M_LIME)
    b.frustum(0.0, 0.0, 430.0, 760.0, 760.0, 690.0, 690.0, 2350.0, mat=M_LIME)

    # Corner octagonal stone buttresses & vertical gothic pilaster ribs
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.cyl(sx * 345.0, sy * 345.0, 1450.0, 62.0, 52.0, 2680.0, 8, mat=M_LIME)
    for k in (-165.0, 0.0, 165.0):
        for sgn in (-1.0, 1.0):
            # Vertical gothic stone mullions on all 4 faces
            b.box(k, sgn * 356.0, 1590.0, 26.0, 24.0, 2240.0, mat=M_LIME)
            b.box(sgn * 356.0, k, 1590.0, 24.0, 26.0, 2240.0, mat=M_LIME)

    # 5 Horizontal Gothic Stringcourse Cornices + Recessed Lancet Glass Windows
    for sz in (740.0, 1220.0, 1720.0, 2220.0, 2760.0):
        w_corn = 775.0 - (sz - 740.0) * 0.025
        b.box(0.0, 0.0, sz, w_corn, w_corn, 42.0, mat=M_LIME)
        if sz < 2700.0:
            wz = sz + 240.0
            for off in (-165.0, -55.0, 55.0, 165.0):
                for sgn in (-1.0, 1.0):
                    b.box(off, sgn * 348.0, wz, 48.0, 16.0, 320.0, mat=M_GLASS)
                    b.box(sgn * 348.0, off, wz, 16.0, 48.0, 320.0, mat=M_GLASS)
                    b.box(off, sgn * 354.0, wz, 10.0, 10.0, 320.0, mat=M_STEEL)
                    b.box(sgn * 354.0, off, wz, 10.0, 10.0, 320.0, mat=M_STEEL)

    # 3. Upper Belfry Clock Chamber (z = 2780 -> 3520 cm) with 4 Framed Circular Clock Dials + Hands
    b.frustum(0.0, 0.0, 2750.0, 700.0, 700.0, 790.0, 790.0, 90.0, mat=M_LIME)
    b.box(0.0, 0.0, 3160.0, 760.0, 760.0, 680.0, mat=M_LIME)
    b.box(0.0, 0.0, 3515.0, 810.0, 810.0, 56.0, mat=M_LIME)

    # 4 Corner Gothic Belfry Turret Pinnacles
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.cyl(sx * 375.0, sy * 375.0, 3320.0, 58.0, 52.0, 1020.0, 8, mat=M_LIME)
            b.frustum(sx * 375.0, sy * 375.0, 3830.0, 82.0, 82.0, 8.0, 8.0, 250.0, mat=M_STEEL)

    # 4 Cardinal Circular Clock Dials (z_center = 3160 cm, dial radius = 215 cm)
    clock_z = 3160.0
    dial_r = 212.0
    for face_idx in range(4):
        yaw = face_idx * 90.0
        rad = math.radians(yaw)
        nx, ny = math.cos(rad), math.sin(rad)
        tx, ty = -ny, nx  # tangent along face
        fcx, fcy = nx * 386.0, ny * 386.0

        # Gothic square surround molding framing the circular dial
        b.box(fcx, fcy, clock_z, 34.0, 520.0, 520.0, mat=M_LIME, rz=yaw)
        # Circular iron dial bezel ring + recessed glass clock face
        b.cyl(fcx + nx * 16.0, fcy + ny * 16.0, clock_z, dial_r + 28.0, dial_r + 24.0, 34.0, 24, mat=M_STEEL, ry=90.0, rz=yaw)
        b.cyl(fcx + nx * 24.0, fcy + ny * 24.0, clock_z, dial_r, dial_r, 22.0, 24, mat=M_GLASS, ry=90.0, rz=yaw)

        # 12 radial iron hour markers around the dial ring
        for hr in range(12):
            ang = hr * (math.pi / 6.0)
            mr = dial_r * 0.84
            hx = fcx + nx * 36.0 + tx * (math.sin(ang) * mr)
            hy = fcy + ny * 36.0 + ty * (math.sin(ang) * mr)
            hz = clock_z + math.cos(ang) * mr
            b.box(hx, hy, hz, 12.0, 14.0, 30.0, mat=M_STEEL, rx=math.degrees(ang) if abs(nx) > 0.5 else 0.0, ry=math.degrees(ang) if abs(ny) > 0.5 else 0.0, rz=yaw)

        # Center hub + minute hand (long, pointing ~1 o'clock) & hour hand (short, pointing ~9:30)
        hub_x, hub_y = fcx + nx * 40.0, fcy + ny * 40.0
        b.cyl(hub_x, hub_y, clock_z, 18.0, 14.0, 20.0, 10, mat=M_STEEL, ry=90.0, rz=yaw)
        min_ang = math.radians(28.0)
        hr_ang = math.radians(-105.0)
        b.strut(
            (hub_x, hub_y, clock_z),
            (hub_x + tx * math.sin(min_ang) * 175.0, hub_y + ty * math.sin(min_ang) * 175.0, clock_z + math.cos(min_ang) * 175.0),
            9.0, mat=M_STEEL, segs=6,
        )
        b.strut(
            (hub_x, hub_y, clock_z),
            (hub_x + tx * math.sin(hr_ang) * 115.0, hub_y + ty * math.sin(hr_ang) * 115.0, clock_z + math.cos(hr_ang) * 115.0),
            12.0, mat=M_STEEL, segs=6,
        )

    # 4. Open Belfry Bell Arcade + Steeped Iron Gothic Spire Roof + Gilded Finial (z = 3520 -> 4800 cm)
    b.box(0.0, 0.0, 3695.0, 500.0, 500.0, 310.0, mat=M_STEEL)  # inner belfry iron core
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 290.0, sy * 290.0, 3695.0, 75.0, 75.0, 330.0, mat=M_LIME)
    b.box(0.0, 0.0, 3865.0, 670.0, 670.0, 44.0, mat=M_LIME)

    # Steeped 2-tier iron gothic pyramidal spire + dormer gablets
    b.frustum(0.0, 0.0, 3885.0, 620.0, 620.0, 290.0, 290.0, 360.0, mat=M_STEEL)
    for yaw in (0.0, 90.0, 180.0, 270.0):
        rad = math.radians(yaw)
        dx, dy = math.cos(rad) * 235.0, math.sin(rad) * 235.0
        b.box(dx, dy, 4020.0, 64.0, 90.0, 125.0, mat=M_STEEL, rz=yaw)
        b.box(dx * 1.12, dy * 1.12, 4020.0, 16.0, 44.0, 78.0, mat=M_GLASS, rz=yaw)

    # Upper octagonal spire lantern + tall finial pinnacle peaking at 4800 cm (48.0m)
    b.frustum(0.0, 0.0, 4245.0, 270.0, 270.0, 110.0, 110.0, 255.0, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4560.0, 38.0, 18.0, 140.0, 10, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4715.0, 12.0, 4.0, 170.0, 8, mat=M_STEEL)
    b.box(0.0, 0.0, 4710.0, 42.0, 10.0, 12.0, mat=M_STEEL)


def build_hero_sydney_opera(b: Cycle7HeroBuilder) -> None:
    """~44m wide x 24m tall Sydney Opera House: two dramatic clusters of curved concrete sail shells on a stepped granite podium."""
    M_CONCRETE, M_GLASS, M_LIME = 0, 1, 2

    # 1. Grand Stepped Granite Harbor Podium & Waterfront Promenade Stairs (~44m wide)
    b.box(0.0, 0.0, 65.0, 4400.0, 2560.0, 130.0, mat=M_LIME)
    b.box(140.0, 0.0, 195.0, 3820.0, 2240.0, 130.0, mat=M_LIME)
    b.box(220.0, 0.0, 285.0, 3540.0, 2040.0, 52.0, mat=M_CONCRETE)

    # Monumental Bennelong waterfront promenade staircase (-X approach, z = 20 -> 310 cm)
    for st in range(10):
        sx = -2080.0 + st * 44.0
        sz = 26.0 + st * 28.0
        b.box(sx, 0.0, sz * 0.5, 52.0, 1840.0, sz, mat=M_LIME)
    for sy in (-960.0, 960.0):
        b.box(-1880.0, sy, 180.0, 480.0, 76.0, 240.0, mat=M_LIME)

    # Elevated podium plinths beneath the two primary auditorium clusters
    b.box( 680.0,  260.0, 365.0, 1880.0, 1180.0, 110.0, mat=M_LIME)
    b.box(-460.0, -340.0, 355.0, 1540.0,  980.0,  90.0, mat=M_LIME)

    # 2. Cluster A (Concert Hall — larger eastern cluster peaking at z = 2400 cm = 24.0m)
    # 4 ascending forward sails (+X / +12 deg) + 2 interlocking opposing shells (-X)
    concert_shells = [
        # (bx, by, bz, reach_x, half_w, height, yaw, lean)
        (  80.0,  280.0, 410.0,  620.0, 420.0, 1160.0,  10.0, 14.0),
        ( 420.0,  290.0, 410.0,  760.0, 480.0, 1580.0,  10.0, 16.0),
        ( 800.0,  300.0, 410.0,  880.0, 520.0, 1990.0,  10.0, 18.0),
        (1140.0,  310.0, 410.0, -680.0, 450.0, 1520.0,  10.0, 15.0),
        ( 520.0,  280.0, 410.0, -560.0, 390.0, 1180.0,  10.0, 14.0),
    ]
    for bx, by, bz, rx, hw, h, yaw, lean in concert_shells:
        b.opera_sail_shell(
            bx, by, bz, rx, hw, h, yaw_deg=yaw, lean_deg=lean, thickness=34.0,
            mat=M_CONCRETE, glass_mat=M_GLASS if h > 1400.0 else None, rib_mat=M_LIME,
        )

    # 3. Cluster B (Joan Sutherland Theatre — western/southern cluster peaking at ~19.5m)
    theatre_shells = [
        (-860.0, -330.0, 395.0,  540.0, 370.0, 1020.0, -12.0, 14.0),
        (-540.0, -340.0, 395.0,  680.0, 430.0, 1420.0, -12.0, 16.0),
        (-200.0, -350.0, 395.0,  780.0, 460.0, 1740.0, -12.0, 17.0),
        ( 120.0, -350.0, 395.0, -580.0, 390.0, 1280.0, -12.0, 15.0),
    ]
    for bx, by, bz, rx, hw, h, yaw, lean in theatre_shells:
        b.opera_sail_shell(
            bx, by, bz, rx, hw, h, yaw_deg=yaw, lean_deg=lean, thickness=32.0,
            mat=M_CONCRETE, glass_mat=M_GLASS if h > 1300.0 else None, rib_mat=M_LIME,
        )

    # 4. Bennelong Harbour Prow Shell Pair (+X waterfront tip)
    b.opera_sail_shell(
        1580.0, -180.0, 310.0, 440.0, 300.0, 820.0, yaw_deg=24.0, lean_deg=15.0,
        thickness=28.0, mat=M_CONCRETE, glass_mat=M_GLASS, rib_mat=M_LIME,
    )
    b.opera_sail_shell(
        1720.0, -150.0, 310.0, -380.0, 260.0, 680.0, yaw_deg=24.0, lean_deg=14.0,
        thickness=26.0, mat=M_CONCRETE, glass_mat=None, rib_mat=M_LIME,
    )


def build_hero_colosseum(b: Cycle7HeroBuilder) -> None:
    """~46m x 38m x 24m Roman Colosseum: 3 tiers of radial travertine colonnade arches, authentic stepped ruined wall & sunken hypogeum arena."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    rx_ext, ry_ext = 2250.0, 1850.0
    rx_mid, ry_mid = 1780.0, 1420.0
    rx_arena, ry_arena = 1040.0, 740.0
    n_bays = 36

    # 1. Travertine Elliptical Piazza Plinth (z = 0..80 cm)
    for step_i, (rx, ry, h, mat) in enumerate([
        (2300.0, 1900.0, 44.0, M_CONCRETE),
        (2270.0, 1870.0, 36.0, M_LIME),
    ]):
        # Build elliptical ring slab via trapezoidal segments
        z_mid = 22.0 if step_i == 0 else 62.0
        for i in range(n_bays):
            a0 = 2.0 * math.pi * (i / n_bays)
            a1 = 2.0 * math.pi * ((i + 1) / n_bays)
            am = 0.5 * (a0 + a1)
            px = math.cos(am) * (rx * 0.72)
            py = math.sin(am) * (ry * 0.72)
            seg_len = math.hypot(rx * (math.cos(a1) - math.cos(a0)), ry * (math.sin(a1) - math.sin(a0)))
            yaw = math.degrees(math.atan2(ry * (math.sin(a1) - math.sin(a0)), rx * (math.cos(a1) - math.cos(a0))))
            b.box(px, py, z_mid, seg_len * 1.15, rx * 0.62, h, mat=mat, rz=yaw)

    # 2. 3 Tiers of Radial Travertine Arches + 4th Attic Wall with Authentic Stepped Ruined Section
    tier_h = 540.0
    z_base = 80.0
    outer_pts = [(rx_ext * math.cos(2.0 * math.pi * i / n_bays), ry_ext * math.sin(2.0 * math.pi * i / n_bays)) for i in range(n_bays)]
    mid_pts = [(rx_mid * math.cos(2.0 * math.pi * i / n_bays), ry_mid * math.sin(2.0 * math.pi * i / n_bays)) for i in range(n_bays)]

    def max_tiers_for_bay(i: int) -> int:
        # Northern/western arc (bays 12..32) stands full 4 tiers (24m); southern arc steps down authentically (2 -> 3 tiers)
        if 12 <= i <= 32:
            return 4
        if i in (10, 11, 33, 34):
            return 3
        return 2

    for i in range(n_bays):
        j = (i + 1) % n_bays
        p0, p1 = outer_pts[i], outer_pts[j]
        q0, q1 = mid_pts[i], mid_pts[j]
        tiers_here = max_tiers_for_bay(i)
        pier_tiers = max(tiers_here, max_tiers_for_bay((i - 1) % n_bays))
        yaw_out = math.degrees(math.atan2(p1[1] - p0[1], p1[0] - p0[0]))
        yaw_mid = math.degrees(math.atan2(q1[1] - q0[1], q1[0] - q0[0]))

        # Outer radial travertine pier + engaged half-column
        pier_h = min(3, pier_tiers) * tier_h
        b.box(p0[0], p0[1], z_base + pier_h * 0.5, 96.0, 118.0, pier_h, mat=M_LIME, rz=yaw_out)
        # Inner concentric arcade pier (max 2 tiers high around whole ellipse)
        b.box(q0[0], q0[1], z_base + tier_h, 88.0, 102.0, tier_h * 2.0, mat=M_LIME, rz=yaw_mid)
        # Radial barrel-vault buttress tie connecting outer & inner piers on Tier 1
        b.strut((p0[0], p0[1], z_base + tier_h - 45.0), (q0[0], q0[1], z_base + tier_h - 45.0), 34.0, mat=M_CONCRETE, segs=6)

        # Arches & entablature cornices for Tiers 1..3 on outer ring
        for t in range(min(3, tiers_here)):
            zt0 = z_base + t * tier_h
            b.arch_span(
                (p0[0], p0[1], zt0), (p1[0], p1[1], zt0),
                z_spring=zt0 + 275.0, arch_rise=165.0, z_lintel=zt0 + tier_h,
                depth=86.0, mat=M_LIME, segs=6,
            )
            # Projecting horizontal cornice belt
            mx, my = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
            seg_w = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
            b.box(mx, my, zt0 + tier_h - 18.0, seg_w * 1.06, 126.0, 38.0, mat=M_LIME, rz=yaw_out)

        # Inner concentric ring arches (Tiers 1 & 2)
        for t in range(2):
            zt0 = z_base + t * tier_h
            b.arch_span(
                (q0[0], q0[1], zt0), (q1[0], q1[1], zt0),
                z_spring=zt0 + 270.0, arch_rise=155.0, z_lintel=zt0 + tier_h,
                depth=76.0, mat=M_LIME, segs=5,
            )

        # Tier 4 Attic Wall (z = 1700 -> 2400 cm = 24.0m) on surviving northern arc
        if tiers_here == 4:
            zt4 = z_base + 3 * tier_h  # 1700 cm
            attic_h = 700.0
            mx, my = 0.5 * (p0[0] + p1[0]), 0.5 * (p0[1] + p1[1])
            seg_w = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
            b.box(mx, my, zt4 + attic_h * 0.5, seg_w * 1.04, 82.0, attic_h, mat=M_LIME, rz=yaw_out)
            # Attic pilaster strip & recessed bronze/iron window louver
            b.box(p0[0], p0[1], zt4 + attic_h * 0.5, 58.0, 106.0, attic_h, mat=M_LIME, rz=yaw_out)
            if i % 2 == 0:
                b.box(mx, my, zt4 + 320.0, 120.0, 92.0, 165.0, mat=M_STEEL, rz=yaw_out)
            # Crown cornice at z = 2400 cm
            b.box(mx, my, zt4 + attic_h - 24.0, seg_w * 1.06, 124.0, 48.0, mat=M_LIME, rz=yaw_out)

    # 3. Sloped Elliptical Cavea Seating Tiers + Arena Perimeter Podium Wall
    cavea_rings = [
        (1640.0, 1290.0, 940.0, 160.0),
        (1460.0, 1130.0, 740.0, 160.0),
        (1280.0,  970.0, 540.0, 160.0),
        (1110.0,  810.0, 340.0, 160.0),
    ]
    for rx, ry, z_top, ring_h in cavea_rings:
        for i in range(n_bays):
            a0 = 2.0 * math.pi * (i / n_bays)
            a1 = 2.0 * math.pi * ((i + 1) / n_bays)
            am = 0.5 * (a0 + a1)
            px, py = math.cos(am) * rx, math.sin(am) * ry
            seg_w = math.hypot(rx * (math.cos(a1) - math.cos(a0)), ry * (math.sin(a1) - math.sin(a0)))
            yaw = math.degrees(math.atan2(ry * (math.sin(a1) - math.sin(a0)), rx * (math.cos(a1) - math.cos(a0))))
            b.box(px, py, z_top - ring_h * 0.5, seg_w * 1.08, 210.0, ring_h, mat=M_CONCRETE, rz=yaw)

    # Arena inner podium wall + iron cage railing
    for i in range(n_bays):
        a0 = 2.0 * math.pi * (i / n_bays)
        a1 = 2.0 * math.pi * ((i + 1) / n_bays)
        am = 0.5 * (a0 + a1)
        px, py = math.cos(am) * rx_arena, math.sin(am) * ry_arena
        seg_w = math.hypot(rx_arena * (math.cos(a1) - math.cos(a0)), ry_arena * (math.sin(a1) - math.sin(a0)))
        yaw = math.degrees(math.atan2(ry_arena * (math.sin(a1) - math.sin(a0)), rx_arena * (math.cos(a1) - math.cos(a0))))
        b.box(px, py, 190.0, seg_w * 1.08, 72.0, 260.0, mat=M_LIME, rz=yaw)
        if i % 3 == 0:
            b.box(px, py, 340.0, seg_w * 0.9, 14.0, 52.0, mat=M_STEEL, rz=yaw)

    # 4. Sunken Arena Floor Corridors (Hypogeum Labyrinth) + Half-Reconstructed Arena Deck
    # Sunken stone floor slab
    b.cyl(0.0, 0.0, 40.0, 960.0, 960.0, 40.0, 24, mat=M_CONCRETE)
    # Hypogeum parallel & curved masonry corridor walls (z = 60..215 cm)
    for hy in (-420.0, -250.0, -90.0, 90.0, 250.0, 420.0):
        half_len = rx_arena * math.sqrt(max(0.05, 1.0 - (hy / ry_arena) ** 2)) * 0.86
        b.box(0.0, hy, 138.0, half_len * 2.0, 42.0, 156.0, mat=M_LIME)
        for hx in range(int(-half_len + 160), int(half_len - 120), 220):
            b.box(float(hx), hy, 150.0, 52.0, 62.0, 170.0, mat=M_CONCRETE)
    # Reconstructed partial arena stage deck on the -X western half
    b.box(-460.0, 0.0, 245.0, 860.0, 1140.0, 32.0, mat=M_CONCRETE)
    for lx in (-740.0, -500.0, -260.0):
        b.box(lx, 0.0, 266.0, 14.0, 1080.0, 12.0, mat=M_STEEL)


def build_hero_tokyo_tower(b: Cycle7HeroBuilder) -> None:
    """~20m x 20m x 52m Red-and-White Lattice Tokyo Tower: 4 splayed truss legs, FootTown podium, Main & Top Observatories & broadcast spire."""
    M_STEEL, M_CONCRETE, M_GLASS = 0, 1, 2  # M_STEEL uses Mat_Hero_TokyoRed!

    # 1. Ground Concrete Plaza & FootTown Modernist Podium Building (~20m x 20m base)
    b.box(0.0, 0.0, 30.0, 2000.0, 2000.0, 60.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 80.0, 1760.0, 1760.0, 40.0, mat=M_CONCRETE)
    # FootTown 4-story podium nestled inside the tower legs
    b.box(0.0, 0.0, 320.0, 1420.0, 1420.0, 440.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 230.0, 1445.0, 1445.0, 110.0, mat=M_GLASS)
    b.box(0.0, 0.0, 410.0, 1445.0, 1445.0, 110.0, mat=M_GLASS)
    b.box(0.0, 0.0, 555.0, 1490.0, 1490.0, 34.0, mat=M_STEEL)
    # Vertical steel mullions on FootTown facade
    for off in (-520.0, -260.0, 0.0, 260.0, 520.0):
        for sgn in (-1.0, 1.0):
            b.box(off, sgn * 726.0, 320.0, 22.0, 18.0, 440.0, mat=M_STEEL)
            b.box(sgn * 726.0, off, 320.0, 18.0, 22.0, 440.0, mat=M_STEEL)

    # 2. 4 Splayed Red-and-White Lattice Steel Legs (z = 60 -> 2180 cm)
    leg_levels = [
        # (z_cm, center_offset, half_width, mat_idx)
        (  60.0, 830.0, 138.0, M_STEEL),
        ( 460.0, 710.0, 120.0, M_STEEL),
        ( 860.0, 595.0, 105.0, M_CONCRETE),
        (1300.0, 485.0,  92.0, M_STEEL),
        (1740.0, 395.0,  80.0, M_CONCRETE),
        (2180.0, 325.0,  70.0, M_STEEL),
    ]
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            for idx in range(len(leg_levels) - 1):
                z0, off0, hr0, mat0 = leg_levels[idx]
                z1, off1, hr1, _ = leg_levels[idx + 1]
                cx0, cy0 = sx * off0, sy * off0
                cx1, cy1 = sx * off1, sy * off1
                c0 = [(cx0 - hr0, cy0 - hr0), (cx0 + hr0, cy0 - hr0), (cx0 + hr0, cy0 + hr0), (cx0 - hr0, cy0 + hr0)]
                c1 = [(cx1 - hr1, cy1 - hr1), (cx1 + hr1, cy1 - hr1), (cx1 + hr1, cy1 + hr1), (cx1 - hr1, cy1 + hr1)]
                b.truss_bay(c0, z0, c1, z1, chord_r=15.0, brace_r=8.5, mat=mat0)

    # Portal Cross-Trusses linking the 4 splayed legs above FootTown (z = 740..900 & 1480..1620)
    for pz, poff, ph, pmat in ((780.0, 620.0, 140.0, M_STEEL), (1520.0, 440.0, 120.0, M_CONCRETE)):
        for sgn in (-1.0, 1.0):
            b.box(0.0, sgn * poff, pz, poff * 2.0, 75.0, ph, mat=pmat)
            b.box(sgn * poff, 0.0, pz, 75.0, poff * 2.0, ph, mat=pmat)

    # Central elevator/stair core shaft rising through the tower
    b.frustum(0.0, 0.0, 540.0, 180.0, 180.0, 96.0, 96.0, 3180.0, mat=M_STEEL)

    # 3. Square Main Observatory Deck (z = 2180 -> 2560 cm, ~9.6m x 9.6m)
    b.frustum(0.0, 0.0, 2120.0, 720.0, 720.0, 940.0, 940.0, 80.0, mat=M_STEEL)
    b.box(0.0, 0.0, 2225.0, 960.0, 960.0, 50.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 2330.0, 890.0, 890.0, 160.0, mat=M_GLASS)
    b.box(0.0, 0.0, 2430.0, 940.0, 940.0, 44.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 2500.0, 820.0, 820.0, 100.0, mat=M_GLASS)
    b.box(0.0, 0.0, 2565.0, 880.0, 880.0, 36.0, mat=M_STEEL)
    for k in (-360.0, -180.0, 0.0, 180.0, 360.0):
        for sgn in (-1.0, 1.0):
            b.box(k, sgn * 452.0, 2330.0, 18.0, 18.0, 165.0, mat=M_STEEL)
            b.box(sgn * 452.0, k, 2330.0, 18.0, 18.0, 165.0, mat=M_STEEL)

    # 4. Mid-Upper Red-and-White Alternating Lattice Shaft (z = 2580 -> 3720 cm)
    mid_bays = [
        (2580.0, 260.0, M_CONCRETE),
        (2860.0, 225.0, M_STEEL),
        (3140.0, 195.0, M_CONCRETE),
        (3430.0, 168.0, M_STEEL),
        (3720.0, 145.0, M_CONCRETE),
    ]
    for idx in range(len(mid_bays) - 1):
        z0, r0, mat0 = mid_bays[idx]
        z1, r1, _ = mid_bays[idx + 1]
        c0 = [(-r0, -r0), (r0, -r0), (r0, r0), (-r0, r0)]
        c1 = [(-r1, -r1), (r1, -r1), (r1, r1), (-r1, r1)]
        b.truss_bay(c0, z0, c1, z1, chord_r=13.0, brace_r=7.0, mat=mat0)

    # 5. Upper Top Deck (Special Observatory, z = 3720 -> 4020 cm)
    b.frustum(0.0, 0.0, 3680.0, 340.0, 340.0, 480.0, 480.0, 60.0, mat=M_STEEL)
    b.box(0.0, 0.0, 3765.0, 500.0, 500.0, 50.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 3860.0, 440.0, 440.0, 140.0, mat=M_GLASS)
    b.box(0.0, 0.0, 3955.0, 480.0, 480.0, 42.0, mat=M_STEEL)

    # 6. Slender Red-and-White Broadcast Antenna Spire peaking at z = 5200 cm (52.0m)
    spire_bays = [
        (3975.0, 128.0, M_CONCRETE),
        (4250.0,  96.0, M_STEEL),
        (4520.0,  70.0, M_CONCRETE),
    ]
    for idx in range(len(spire_bays) - 1):
        z0, r0, mat0 = spire_bays[idx]
        z1, r1, _ = spire_bays[idx + 1]
        c0 = [(-r0, -r0), (r0, -r0), (r0, r0), (-r0, r0)]
        c1 = [(-r1, -r1), (r1, -r1), (r1, r1), (-r1, r1)]
        b.truss_bay(c0, z0, c1, z1, chord_r=10.0, brace_r=5.5, mat=mat0)

    # Cylindrical red-and-white striped broadcast mast + microwave dish rings (z = 4520 -> 5200 cm)
    b.cyl(0.0, 0.0, 4635.0, 44.0, 34.0, 230.0, 12, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4845.0, 32.0, 22.0, 190.0, 12, mat=M_CONCRETE)
    b.cyl(0.0, 0.0, 5030.0, 20.0, 10.0, 180.0, 10, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5160.0, 8.0, 3.0, 80.0, 8, mat=M_CONCRETE)
    for rz in (4480.0, 4740.0):
        b.cyl(0.0, 0.0, rz, 88.0, 88.0, 20.0, 14, mat=M_CONCRETE)


HERO_SPECS: List[Tuple[str, Callable[[Cycle7HeroBuilder], None], Tuple[str, ...], Optional[str]]] = [
    ("SM_WW3_Hero_BigBenTower", build_hero_big_ben_tower, ("Mat_Hero_Limestone", "Mat_Hero_Steel",    "Mat_Hero_Glass",    "Mat_Hero_Concrete"), None),
    ("SM_WW3_Hero_SydneyOpera", build_hero_sydney_opera,  ("Mat_Hero_Concrete",  "Mat_Hero_Glass",    "Mat_Hero_Limestone"), None),
    ("SM_WW3_Hero_Colosseum",   build_hero_colosseum,     ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"),     None),
    ("SM_WW3_Hero_TokyoTower",  build_hero_tokyo_tower,   ("Mat_Hero_Steel",     "Mat_Hero_Concrete", "Mat_Hero_Glass"),     "Mat_Hero_TokyoRed"),
]


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = c6._require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        c6._clear_scene(bpy)
        mats = c6._create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = Cycle7HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = c6._fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C7 Landmark] {stem:30s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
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
    report_path = out_dir / "cycle7_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle7_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: Upgrade London & Tokyo + 6 New Real-World Global Maps (120 Total!)
# ==============================================================================

C7_HERO_UPGRADES: Dict[str, str] = {
    "london_thames": "big_ben_tower",
    "tokyo_bay":     "tokyo_tower",
}

C7_MAPS: List[Dict[str, Any]] = [
    {
        "id": "sydney_harbor",
        "name": "Sydney: Harbor Approaches",
        "theme": "coastal",
        "tag": "sydney · harbor · opera",
        "desc": "Iconic Bennelong Point white sail shells overlooking Sydney Cove, Circular Quay ferry piers, and the steel arch harbor approaches.",
        "status": "pending",
        "has_water": True,
        "lat": -33.8568,
        "lon": 151.2153,
        "terrain_archetype": "TaiwanStrait",
        "biome": "coastal_bay",
        "hero_landmark": "sydney_opera",
        "town_names": ["Circular Quay", "The Rocks", "Barangaroo", "Bennelong Point", "Woolloomooloo", "Kirribilli"],
        "roads": [
            "Cahill Harbor Expressway",
            "Macquarie Street",
            "Hickson Waterfront Rd",
            "George Street North",
            "Bradfield Highway",
        ],
        "landmarks": ["Sydney Opera House", "Circular Quay Terminal", "Mrs Macquarie Bastion"],
        "landmark_meshes": ["landmark_port_crane", "landmark_tower", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "rome_tiber",
        "name": "Rome: Tiber Bridges",
        "theme": "urban",
        "tag": "rome · tiber · colosseum",
        "desc": "Historic Tiber river crossings, Via dei Fori Imperiali boulevards, and dense travertine city blocks anchored by the Colosseum arena.",
        "status": "pending",
        "has_water": True,
        "lat": 41.8902,
        "lon": 12.4922,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "colosseum",
        "town_names": ["Celio", "Monti", "Trastevere", "Testaccio", "Esquilino", "Prati"],
        "roads": [
            "Via dei Fori Imperiali",
            "Lungotevere Aventino",
            "Via Labicana",
            "Corso Vittorio Emanuele",
            "Ponte Palatino Crossing",
        ],
        "landmarks": ["Flavian Amphitheatre", "Palatine Citadel", "Tiber River Quay"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    {
        "id": "okinawa_naha",
        "name": "Okinawa: Naha Beachhead",
        "theme": "coastal",
        "tag": "okinawa · naha · beachhead",
        "desc": "Subtropical Ryukyu amphibious landing corridor linking Naha container quays, Route 58 coastal highway, and fortified Shuri limestone ridges.",
        "status": "pending",
        "has_water": True,
        "lat": 26.2124,
        "lon": 127.6809,
        "terrain_archetype": "HormuzStrait",
        "biome": "tropical_coast",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Naha Port", "Shuri Ridge", "Omoromachi", "Tomigusuku", "Oroku", "Urasoe"],
        "roads": [
            "Route 58 Coastal Hwy",
            "Naha Port Causeway",
            "Shuri Castle Bypass",
            "Kokusai-dori Avenue",
            "Tomigusuku Ring Rd",
        ],
        "landmarks": ["Shuri Command Bunker", "Naha Container Quay", "Oroku Airfield Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "golan_heights",
        "name": "Golan Heights Ridge",
        "theme": "desert",
        "tag": "golan · basalt · highland",
        "desc": "Elevated basalt volcanic ridge, anti-tank ditch lines, and fortified hilltop observation posts overlooking the Galilee-Damascus plateau.",
        "status": "pending",
        "has_water": False,
        "lat": 33.1306,
        "lon": 35.7864,
        "terrain_archetype": "SalangPass",
        "biome": "levant_mountain",
        "hero_landmark": "minaret_dome",
        "town_names": ["Katzrin", "Majdal Shams", "Quneitra", "Merom Golan", "Ein Zivan", "Mas'ade"],
        "roads": [
            "Route 98 Hermon Ridge",
            "Route 91 Basalt Hwy",
            "Quneitra Crossing Rd",
            "Mount Bental Track",
            "Tapline Petroleum Rd",
        ],
        "landmarks": ["Quneitra Grand Mosque", "Nimrod Citadel", "Mount Bental Observatory"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["village_villa", "industrial_depot", "suburb_house"],
    },
    {
        "id": "black_sea_crimea",
        "name": "Crimea: Sevastopol Bay",
        "theme": "coastal",
        "tag": "crimea · sevastopol · naval",
        "desc": "Deep-water Black Sea naval stronghold ringed by limestone coastal batteries, Inkerman rail viaducts, and drydock submarine pens.",
        "status": "pending",
        "has_water": True,
        "lat": 44.6166,
        "lon": 33.5254,
        "terrain_archetype": "CrimeaIsthmus",
        "biome": "steppe_coast",
        "hero_landmark": "kremlin_tower",
        "town_names": ["Sevastopol Bay", "Inkerman", "Balaklava", "Severnaya", "Chersonesus", "Streletskaya"],
        "roads": [
            "Tavrida Approach Hwy",
            "Nakhimova Quay Ave",
            "Inkerman Viaduct Rd",
            "Balaklava Naval Spur",
            "Heroiv Sevastopolya",
        ],
        "landmarks": ["Sevastopol Naval Pier", "Chersonesus Bastion", "Grafskaya Signal Tower"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "panama_gatun",
        "name": "Panama: Gatun Locks",
        "theme": "coastal",
        "tag": "panama · gatun · locks",
        "desc": "Strategic Atlantic-side Panama Canal triple lock chambers, tropical jungle embankments, and Cristobal container port causeways.",
        "status": "pending",
        "has_water": True,
        "lat": 9.2719,
        "lon": -79.9225,
        "terrain_archetype": "PanamaLocks",
        "biome": "tropical_canal",
        "hero_landmark": "miraflores_locks",
        "town_names": ["Gatun", "Cristobal", "Colon", "Margarita", "Escobal", "Davis"],
        "roads": [
            "Gatun Locks Causeway",
            "Atlantic Bridge Hwy",
            "Transisthmian Corridor",
            "Cristobal Port Ave",
            "Chagres Spillway Rd",
        ],
        "landmarks": ["Gatun Triple Locks", "Cristobal Container Quay", "Fort San Lorenzo"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["industrial_depot", "suburb_house", "urban_midrise"],
    },
]


def _upgrade_existing_hero_landmarks() -> List[Dict[str, str]]:
    upgraded: List[Dict[str, str]] = []
    for map_id, new_hero in C7_HERO_UPGRADES.items():
        json_path = MAPS_DIR / f"{map_id}_osm.json"
        if not json_path.is_file():
            raise RuntimeError(f"Expected existing map file missing: {json_path}")
        data = json.loads(json_path.read_text(encoding="utf-8"))
        prev_hero = str(data.get("hero_landmark", ""))
        data["hero_landmark"] = new_hero
        json_path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
        upgraded.append({"map_id": map_id, "previous": prev_hero, "updated": new_hero})
        print(f"  [Upgrade] {map_id:20s}: hero_landmark {prev_hero!r} -> {new_hero!r}", flush=True)
    return upgraded


def update_manifest_c7(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 7 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C7_MAPS:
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


def _build_base_osm_spec_c7(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c7_{mid}"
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


def build_c7_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec_c7(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, c6._seed_rng(f"c7::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, c6._seed_rng(f"c7::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, c6._seed_rng(f"c7::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, c6._seed_rng(f"c7::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, c6._seed_rng(f"c7_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    c6._guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + c6._seed_rng(f"c7::cnt::{mid}").randint(0, 4)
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
    upgrades = _upgrade_existing_hero_landmarks()
    total_manifest_maps, added = update_manifest_c7(MANIFEST_PATH)
    print(f"[C7 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C7_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C7_MAPS:
        mid = spec["id"]
        osm_spec = build_c7_enriched_osm(spec)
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
    print(f"[C7 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {
        "upgrades": upgrades,
        "manifest_maps": total_manifest_maps,
        "total_osm": total_osm,
        "total_minimaps": total_mm,
        "maps": records,
    }


# ==============================================================================
# PART 3: 4 Weathered 2048x2048 PBR Skin Sets (12 Lossless RGB8 PNGs)
# ==============================================================================

def gen_spg_nato_camo_carc(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. 3-tone NATO forest/olive/tan matte CARC armor panels, bolts, hatches & artillery propellant soot."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.010, bolt_freq=10, weld_strength=0.72)

    # 3-tone NATO CARC woodland-olive-tan camouflage
    c_forest = np.array([0.27, 0.35, 0.23], dtype=np.float32)
    c_olive  = np.array([0.39, 0.43, 0.28], dtype=np.float32)
    c_tan    = np.array([0.54, 0.46, 0.32], dtype=np.float32)

    camo1 = c2_skins.fbm(u1, v1, 3, 3, seed=7101)
    camo2 = c2_skins.fbm(u1, v1, 4, 3, seed=7102)
    col = c6._broadcast_rgb(tuple(c_olive), h_sz, w_sz)
    m_for = np.clip((0.40 - camo1) * 9.0, 0.0, 1.0)[..., None]
    m_tan = np.clip((camo2 - 0.56) * 9.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_for) + c_forest * m_for
    col = col * (1.0 - m_tan) + c_tan * m_tan

    # Recessed crew & breech/ammunition loading hatches + heavy hinge knuckles
    h1_in, h1_gr = c6._rect_hatch(u1, v1, 0.12, 0.38, 0.18, 0.44)
    h2_in, h2_gr = c6._rect_hatch(u1, v1, 0.60, 0.88, 0.54, 0.82)
    hatch_in = np.clip(h1_in + h2_in, 0.0, 1.0)
    hatch_gr = np.clip(h1_gr + h2_gr, 0.0, 1.0)
    hinges = np.zeros((h_sz, w_sz), dtype=np.float32)
    for hx, hy in ((0.125, 0.25), (0.125, 0.37), (0.605, 0.62), (0.605, 0.74)):
        dh = np.sqrt(((u1 - hx) / 0.011) ** 2 + ((v1 - hy) / 0.020) ** 2)
        hinges = np.maximum(hinges, np.clip(1.0 - dh, 0.0, 1.0))

    col *= (1.0 - 0.46 * hatch_gr[..., None])
    col = col * (1.0 - 0.16 * hinges[..., None]) + hinges[..., None] * np.array([0.36, 0.38, 0.35], dtype=np.float32) * 0.16

    extra_h = 0.24 * hatch_in - 0.84 * hatch_gr + 0.58 * hinges
    extra_ao = 0.44 * hatch_gr
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=7110, base_rough=0.73,
        steel_rgb=(0.50, 0.51, 0.52),
        mud_rgb=(0.35, 0.29, 0.20), mud_strength=0.48,
        chip_strength=0.64, streak_strength=0.52, soot_strength=0.72,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.8,
    )


def gen_submarine_anechoic_black(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Dark graphite matte rubber anechoic tile grid, flood-vent louvers & subtle salt-water waterline grime."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 14, 18, stagger=True, seam_w=0.020, bolt_freq=4, flush_fasteners=True, weld_strength=0.35)
    l1_m, l1_h = c2_skins.louver_vents(u1, v1, 0.10, 0.38, 0.22, 0.42, slats=11)
    l2_m, l2_h = c2_skins.louver_vents(u1, v1, 0.62, 0.90, 0.22, 0.42, slats=11)
    vent_m = np.clip(l1_m + l2_m, 0.0, 1.0)
    vent_h = l1_h + l2_h

    micro = c2_skins.fbm(u1, v1, 28, 4, seed=7201)
    fine = c2_skins.fbm(u1, v1, 80, 3, seed=7202)
    salt_n = c2_skins.fbm(u1, v1, 16, 4, seed=7203, base_py=5)

    # Dark graphite rubber base (non-crushed PBR dark tone) with subtle per-tile tonal variation
    col = c6._broadcast_rgb((0.18, 0.19, 0.21), h_sz, w_sz)
    col *= (0.90 + 0.14 * p["pvar"][..., None] + 0.08 * micro[..., None])

    # Occasional detached acoustic tile exposing dark primed steel backing
    ix = np.floor(u1 * 14).astype(np.int32) % 14
    iy = np.floor(v1 * 18).astype(np.int32) % 18
    missing_tile = (((ix * 37 + iy * 19) % 41) == 0).astype(np.float32)
    col = col * (1.0 - missing_tile[..., None]) + np.array([0.29, 0.31, 0.33], dtype=np.float32) * missing_tile[..., None]

    # Subtle salt-water mineral waterline crust around v in [0.46, 0.64]
    waterline = np.exp(-(((v1 - 0.54) / 0.085) ** 2))
    salt_m = np.clip((salt_n - 0.48) * 2.1 * (0.25 + 0.75 * waterline), 0.0, 0.42)[..., None]
    col = col * (1.0 - salt_m) + np.array([0.46, 0.48, 0.50], dtype=np.float32) * salt_m

    # Deep recessed tile gaps & louver shadows
    col *= (1.0 - 0.52 * p["seam"][..., None])
    col *= (1.0 - 0.24 * vent_m[..., None])

    h_map = (
        0.24 * micro
        + 0.14 * fine
        - 0.90 * p["seam"]
        + 0.35 * p["bolts"]
        + 0.85 * vent_h
        - 0.48 * missing_tile
        + 0.14 * salt_m[..., 0]
    )
    ao = np.clip(0.92 - 0.48 * p["seam"] - np.clip(-vent_h, 0.0, 1.0) * 0.45 - 0.18 * missing_tile, 0.22, 1.0)
    rough = np.clip(0.84 + 0.08 * (micro - 0.5) + 0.06 * salt_m[..., 0] - 0.32 * missing_tile, 0.42, 0.95)
    metal = np.clip(0.05 + 0.65 * missing_tile + 0.18 * vent_m, 0.03, 0.78)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.5), c2_skins.pack_arm(ao, rough, metal)


def gen_carrier_flightdeck_nonskid(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Dark charcoal non-skid flight-deck asphalt with crisp white/yellow catapult markings, tire skid marks & oil stains."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 8, stagger=False, seam_w=0.0055, bolt_freq=6, flush_fasteners=True, weld_strength=0.0)

    grit = c2_skins.fbm(u1, v1, 96, 4, seed=7301)
    coarse = c2_skins.fbm(u1, v1, 20, 4, seed=7302)
    wear_n = c2_skins.fbm(u1, v1, 10, 3, seed=7303)
    oil_n = c2_skins.fbm(u1, v1, 12, 4, seed=7304)

    # Coarse dark charcoal non-skid flight-deck epoxy-asphalt
    col = c6._broadcast_rgb((0.20, 0.21, 0.23), h_sz, w_sz)
    col *= (0.88 + 0.16 * coarse[..., None] + 0.10 * grit[..., None])

    # Recessed steel padeye tie-down grid (10x10 circular sockets)
    px = (u1 * 10.0) % 1.0 - 0.5
    py = (v1 * 10.0) % 1.0 - 0.5
    d_pad = np.sqrt((px / 10.0) ** 2 + (py / 10.0) ** 2)
    padeye = np.clip(1.0 - d_pad / 0.011, 0.0, 1.0)
    pad_rim = np.clip(1.0 - np.abs(d_pad - 0.012) / 0.0035, 0.0, 1.0)

    # Crisp yellow & white flight-deck catapult / foul-line markings
    y_band1 = (u1 > 0.12) & (u1 < 0.165)
    y_band2 = (u1 > 0.835) & (u1 < 0.88)
    w_dash = (u1 > 0.482) & (u1 < 0.518) & (((v1 * 8.0) % 1.0) < 0.55)
    # Catapult shuttle track groove along u ~ 0.34
    cat_slot = np.clip(1.0 - np.abs(u1 - 0.34) / 0.012, 0.0, 1.0)
    cat_rail = np.clip(1.0 - np.abs(np.abs(u1 - 0.34) - 0.018) / 0.006, 0.0, 1.0)

    paint_wear = np.clip(1.0 - np.clip((wear_n - 0.52) * 2.4, 0.0, 0.55), 0.35, 1.0)
    yellow_mask = (y_band1 | y_band2).astype(np.float32) * paint_wear
    white_mask = w_dash.astype(np.float32) * paint_wear
    col = col * (1.0 - yellow_mask[..., None]) + np.array([0.78, 0.62, 0.15], dtype=np.float32) * yellow_mask[..., None]
    col = col * (1.0 - white_mask[..., None]) + np.array([0.82, 0.82, 0.80], dtype=np.float32) * white_mask[..., None]

    # Tire skid marks (directional black-rubber streaks in landing corridor u in [0.42, 0.72])
    skid_n = c2_skins.fbm(u1, v1, 24, 3, seed=7305, base_py=3)
    landing_zone = np.exp(-(((u1 - 0.58) / 0.16) ** 2))
    skids = np.clip((skid_n - 0.48) * 2.6 * landing_zone, 0.0, 0.72)
    col = col * (1.0 - skids[..., None]) + np.array([0.09, 0.09, 0.10], dtype=np.float32) * skids[..., None]

    # Hydraulic oil / fuel blotches
    oil_m = np.clip((oil_n - 0.60) * 3.0, 0.0, 0.55)
    col = col * (1.0 - oil_m[..., None] * 0.52) + np.array([0.11, 0.10, 0.09], dtype=np.float32) * (oil_m[..., None] * 0.52)

    # Deck expansion seams, tie-down padeyes & catapult slot
    col *= (1.0 - 0.42 * p["seam"][..., None])
    col *= (1.0 - 0.65 * cat_slot[..., None])
    col = col * (1.0 - 0.55 * padeye[..., None]) + np.array([0.38, 0.40, 0.42], dtype=np.float32) * (pad_rim[..., None] * 0.55)

    h_map = 0.52 * grit + 0.22 * coarse - 0.65 * p["seam"] - 0.90 * padeye + 0.36 * pad_rim - 0.95 * cat_slot + 0.42 * cat_rail
    ao = np.clip(0.92 - 0.38 * p["seam"] - 0.45 * padeye - 0.50 * cat_slot - 0.15 * oil_m, 0.20, 1.0)
    rough = np.clip(0.86 + 0.08 * (grit - 0.5) - 0.32 * (yellow_mask + white_mask) - 0.42 * oil_m - 0.20 * skids, 0.28, 0.95)
    metal = np.clip(0.04 + 0.55 * pad_rim + 0.45 * cat_rail, 0.02, 0.72)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=4.1), c2_skins.pack_arm(ao, rough, metal)


def gen_bomber_stealth_ram_charcoal(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Dark satin-matte radar-absorbent composite panels with sawtooth access-hatch tape seams & subtle metallic sheen."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.006, bolt_freq=10, flush_fasteners=True, weld_strength=0.0)

    micro = c2_skins.fbm(u1, v1, 32, 4, seed=7401)
    sheen_n = c2_skins.fbm(u1, v1, 8, 3, seed=7402)
    streak_n = c2_skins.fbm(u1, v1, 16, 3, seed=7403, base_py=4)

    # Dark satin-matte RAM composite charcoal
    col = c6._broadcast_rgb((0.19, 0.20, 0.22), h_sz, w_sz)
    col *= (0.91 + 0.12 * p["pvar"][..., None] + 0.08 * micro[..., None] + 0.06 * sheen_n[..., None])

    # Crisp sawtooth RAM access-hatch conductive tape seams (horizontal & vertical sawtooth ribbons)
    saw_v1 = np.abs(((u1 * 4.0) % 1.0) - np.abs(((v1 * 24.0) % 1.0) - 0.5) * 0.22 - 0.5)
    saw_v2 = np.abs(((v1 * 4.0) % 1.0) - np.abs(((u1 * 24.0) % 1.0) - 0.5) * 0.22 - 0.5)
    tape_mask = np.clip(1.0 - np.minimum(saw_v1, saw_v2) / 0.015, 0.0, 1.0)
    tape_edge = np.clip(1.0 - np.abs(np.minimum(saw_v1, saw_v2) - 0.015) / 0.004, 0.0, 1.0)

    # Diagonal stealth diamond access hatch in center
    diag = np.abs(u1 - 0.5) * 1.1 + np.abs(v1 - 0.5) * 1.1
    hatch_fill = ((diag >= 0.18) & (diag <= 0.32)).astype(np.float32)
    hatch_tape = np.clip(1.0 - np.abs(diag - 0.25) / 0.016, 0.0, 1.0)
    all_tape = np.clip(np.maximum(tape_mask, hatch_tape), 0.0, 1.0)

    # RAM tape is slightly lighter conductive silver-graphite putty
    col = col * (1.0 - hatch_fill[..., None] * 0.12) + np.array([0.23, 0.24, 0.27], dtype=np.float32) * (hatch_fill[..., None] * 0.12)
    col = col * (1.0 - all_tape[..., None] * 0.65) + np.array([0.33, 0.35, 0.38], dtype=np.float32) * (all_tape[..., None] * 0.65)

    # Subtle airflow soot/oil streaks
    streak_m = np.clip((streak_n - 0.52) * 1.6, 0.0, 0.30)
    col *= (1.0 - streak_m[..., None] * 0.28)
    col *= (1.0 - 0.34 * p["seam"][..., None])

    h_map = 0.20 * micro - 0.52 * p["seam"] + 0.30 * p["bolts"] + 0.38 * all_tape - 0.22 * tape_edge
    ao = np.clip(0.95 - 0.34 * p["seam"] - 0.22 * tape_edge - 0.08 * streak_m, 0.30, 1.0)
    rough = np.clip(0.52 + 0.10 * (micro - 0.5) - 0.10 * all_tape + 0.08 * streak_m, 0.36, 0.70)
    metal = np.clip(0.20 + 0.26 * all_tape + 0.10 * sheen_n, 0.14, 0.54)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=2.9), c2_skins.pack_arm(ao, rough, metal)


C7_SKIN_GENERATORS = {
    "SPG_NATO_Camo_CARC":          gen_spg_nato_camo_carc,
    "Submarine_Anechoic_Black":    gen_submarine_anechoic_black,
    "Carrier_FlightDeck_NonSkid":  gen_carrier_flightdeck_nonskid,
    "Bomber_Stealth_RAM_Charcoal": gen_bomber_stealth_ram_charcoal,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C7_SKIN_GENERATORS.items():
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
        "status": "OK" if len(records) == len(C7_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle7_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle7_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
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
