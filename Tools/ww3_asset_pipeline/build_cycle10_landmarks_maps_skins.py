#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 10 Global Hero Landmarks, 6 New World Maps (138 Total!) & 2K Infantry/Monument Skins
=============================================================================================================
Unified, idempotent builder for Cycle 10 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, metric box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle10_Landmarks\\:
       - SM_WW3_Hero_PetronasTowers.glb   (~34m x 19m x 54m | Mat_Hero_Glass, Mat_Hero_Steel, Mat_Hero_Concrete)
       - SM_WW3_Hero_CNSpireTower.glb     (~20m base x 56m  | Mat_Hero_Concrete, Mat_Hero_Glass, Mat_Hero_Steel)
       - SM_WW3_Hero_ForbiddenPavilion.glb (~44m x 24m x 28m | Mat_Hero_Imperial, Mat_Hero_Limestone, Mat_Hero_Concrete)
       - SM_WW3_Hero_TowerBridge.glb      (~44m x 14m x 36m | Mat_Hero_Limestone, Mat_Hero_Steel, Mat_Hero_Concrete)
  2. Add 6 New Real-World Global Maps (94 -> 100 canonical / 132 -> 138 total OSM maps & minimaps):
       - Content/Data/ww3_spec_manifest.json (preserving all existing 94 maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (132 -> 138 OSM maps, full Cycle-3/9-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs, 138 total)
  3. 4 Crisp 2048x2048 PBR Skin Sets (12 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle10_Skins2K\\:
       - Inf_Modern_Multicam
       - Inf_SpecOps_NightBlack
       - Inf_Sniper_Ghillie_Woodland
       - Hero_Imperial_Vermilion_Gold

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle10_landmarks_maps_skins.py -- --only all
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
import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle10_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle10_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

SKIN_SIZE = 2048

# Register vermilion-imperial glazed lacquer palette for Forbidden Pavilion while preserving existing palette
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
    parser = argparse.ArgumentParser(description="Build Cycle 10 Hero Landmarks, 6 Global Maps & 4 2K Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

class Cycle10HeroBuilder(c9.Cycle9HeroBuilder):
    """Extends Cycle 9 HeroBuilder with curved upturned Chinese imperial roofs and Gothic/supertall primitives."""

    def imperial_curved_roof(
        self,
        cx: float,
        cy: float,
        z_eave: float,
        span_x: float,
        span_y: float,
        height: float,
        upturn: float = 110.0,
        thickness: float = 38.0,
        mat: int = 0,
        rib_mat: Optional[int] = None,
    ) -> None:
        """
        Build a solid sweeping concave Chinese imperial hip roof (Wuding) with upturned flying corner eaves.
        Closed solid quad-grid shell resting at z_eave and rising to a central ridge line along X.
        """
        nx, ny = 16, 12
        hx = span_x * 0.5
        hy = span_y * 0.5
        ridge_hx = max(120.0, hx - hy * 0.85)

        outer_grid: List[List[Tuple[float, float, float]]] = []
        inner_grid: List[List[Tuple[float, float, float]]] = []

        for ix in range(nx + 1):
            ux = -1.0 + 2.0 * (ix / float(nx))
            ax = abs(ux)
            px = cx + ux * hx
            row_o: List[Tuple[float, float, float]] = []
            row_i: List[Tuple[float, float, float]] = []
            for iy in range(ny + 1):
                vy = -1.0 + 2.0 * (iy / float(ny))
                ay = abs(vy)
                # Distance to the central horizontal ridge segment [-ridge_hx..+ridge_hx, 0]
                dx_ridge = max(0.0, abs(ux * hx) - ridge_hx) / max(1.0, hx - ridge_hx)
                t_slope = max(ay, dx_ridge)  # 0 at ridge crest -> 1 at perimeter eave
                # Concave imperial sag profile (steep near ridge, flaring flat near eaves)
                sag = (1.0 - t_slope) ** 1.65
                # Iconic flying eave upturn concentrated toward the 4 outer corners
                corner_lift = upturn * (ax ** 2.4) * (ay ** 2.4)
                # Slight flare outward at corners
                flare = 1.0 + 0.06 * (ax ** 2.0) * (ay ** 2.0)
                wx = cx + ux * hx * flare
                wy = cy + vy * hy * flare
                wz = z_eave + height * sag + corner_lift
                row_o.append((wx, wy, wz))
                row_i.append((wx, wy, wz - thickness))
            outer_grid.append(row_o)
            inner_grid.append(row_i)

        self.add_solid_grid(outer_grid, inner_grid, mat=mat, smooth=False)

        # Raised glazed tile ribbing lines running from ridge down to front/back eaves
        r_mat = mat if rib_mat is None else rib_mat
        n_ribs = 15
        for k in range(n_ribs):
            frac = -0.92 + 1.84 * (k / float(n_ribs - 1))
            rx = cx + frac * hx * 0.92
            for sgn in (-1.0, 1.0):
                pts: List[Tuple[float, float, float]] = []
                for step in range(6):
                    t = step / 5.0
                    dx_r = max(0.0, abs(frac * hx * 0.92) - ridge_hx) / max(1.0, hx - ridge_hx)
                    ts = max(t, dx_r)
                    sag = (1.0 - ts) ** 1.65
                    clift = upturn * (abs(frac) ** 2.4) * (t ** 2.4)
                    pts.append((rx, cy + sgn * t * hy, z_eave + height * sag + clift + 10.0))
                for s in range(len(pts) - 1):
                    self.strut(pts[s], pts[s + 1], 10.0, mat=r_mat, segs=4)

        # Heavy main imperial ridge spine (Zhengji) & 4 swept corner hip ridges (Chuiji)
        z_ridge = z_eave + height + 18.0
        self.box(cx, cy, z_ridge, ridge_hx * 2.05, 58.0, 56.0, mat=r_mat)
        for sx in (-1.0, 1.0):
            # Dragon-tail Chiwen ridge end finials
            fx = cx + sx * ridge_hx
            self.box(fx, cy, z_ridge + 52.0, 68.0, 52.0, 96.0, mat=r_mat)
            self.cyl(fx + sx * 12.0, cy, z_ridge + 115.0, 26.0, 10.0, 56.0, 8, mat=r_mat)
            for sy in (-1.0, 1.0):
                c_pts = []
                for step in range(6):
                    t = step / 5.0
                    px = cx + sx * (ridge_hx + t * (hx * 1.06 - ridge_hx))
                    py = cy + sy * t * hy * 1.06
                    pz = z_eave + height * ((1.0 - t) ** 1.65) + upturn * (t ** 4.8) + 22.0
                    c_pts.append((px, py, pz))
                for s in range(len(c_pts) - 1):
                    self.strut(c_pts[s], c_pts[s + 1], 18.0, mat=r_mat, segs=6)


def build_hero_petronas_towers(b: Cycle10HeroBuilder) -> None:
    """~34m x 19m x 54m tall Kuala Lumpur Petronas Twin Towers: twin 8-pointed Rub el Hizb star glass-and-steel towers + double-decker skybridge on V-struts."""
    M_GLASS, M_STEEL, M_CONCRETE = 0, 1, 2

    # 1. KLCC Granite Podium & Suria Concourse Atrium (~34m x 19m, z = 0 -> 260 cm)
    b.box(0.0, 0.0, 40.0, 3400.0, 1900.0, 80.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 110.0, 3160.0, 1680.0, 60.0, mat=M_CONCRETE)
    # Central glazed KLCC concourse lobby connecting the two tower bases
    b.box(0.0, 0.0, 200.0, 1480.0, 920.0, 140.0, mat=M_GLASS)
    b.box(0.0, 0.0, 278.0, 1520.0, 960.0, 24.0, mat=M_STEEL)
    for lx in range(-600, 660, 240):
        for sy in (-465.0, 465.0):
            b.cyl(float(lx), sy, 205.0, 20.0, 18.0, 145.0, 8, mat=M_STEEL)

    def build_islamic_star_tier(cx: float, cy: float, z0: float, z1: float, r_sq: float, n_rings: int) -> None:
        """Build one stepped setback tier using the authentic 8-pointed Rub el Hizb star footprint + 8 scalloped lobes."""
        h = z1 - z0
        cz = z0 + h * 0.5
        w = r_sq * 1.48
        # Two intersecting squares rotated 45 deg forming the 8-pointed Rub el Hizb star
        b.box(cx, cy, cz, w, w, h, mat=M_GLASS, rz=0.0)
        b.box(cx, cy, cz, w, w, h, mat=M_GLASS, rz=45.0)
        # 8 alternating curved cylindrical glass-and-steel scallop lobes tucked in the star notches
        r_lobe = r_sq * 0.24
        d_lobe = r_sq * 0.80
        for k in range(8):
            ang = math.radians(k * 45.0 + 22.5)
            lx = cx + math.cos(ang) * d_lobe
            ly = cy + math.sin(ang) * d_lobe
            b.cyl(lx, ly, cz, r_lobe, r_lobe, h, 10, mat=M_GLASS)
            # Crisp stainless-steel vertical corner mullion fins at the 8 star points
            ang_p = math.radians(k * 45.0)
            px = cx + math.cos(ang_p) * (r_sq * 1.04)
            py = cy + math.sin(ang_p) * (r_sq * 1.04)
            b.box(px, py, cz, 22.0, 22.0, h, mat=M_STEEL, rz=k * 45.0)
        # Horizontal stainless-steel sunshade spandrel collars
        for r_i in range(n_rings):
            rz_pos = z0 + (r_i + 1) * (h / float(n_rings))
            b.box(cx, cy, rz_pos, w + 24.0, w + 24.0, 18.0, mat=M_STEEL, rz=0.0)
            b.box(cx, cy, rz_pos, w + 24.0, w + 24.0, 18.0, mat=M_STEEL, rz=45.0)

    # 2. Twin 88-Story Stepped Setback Towers at x = +-780 cm (z = 140 -> 5400 cm = 54.0m)
    tower_xs = (-780.0, 780.0)
    tiers = [
        ( 140.0, 1820.0, 485.0, 6),
        (1820.0, 2860.0, 415.0, 4),
        (2860.0, 3660.0, 335.0, 3),
        (3660.0, 4240.0, 255.0, 2),
        (4240.0, 4640.0, 178.0, 2),
    ]
    for tx in tower_xs:
        # Heavy concrete foundation collar
        b.cyl(tx, 0.0, 180.0, 560.0, 540.0, 80.0, 16, mat=M_CONCRETE)
        for z0, z1, r_sq, n_rings in tiers:
            build_islamic_star_tier(tx, 0.0, z0, z1, r_sq, n_rings)
            # Stepped mechanical setback crown cap
            b.cyl(tx, 0.0, z1 + 12.0, r_sq * 0.96, r_sq * 0.86, 26.0, 16, mat=M_STEEL)

        # Tapered faceted stainless-steel lantern cone & iconic needle pinnacle peaking at z = 5400 cm (54.0m)
        b.cyl(tx, 0.0, 4790.0, 155.0, 86.0, 300.0, 16, mat=M_STEEL)
        b.cyl(tx, 0.0, 4960.0, 96.0, 96.0, 38.0, 16, mat=M_GLASS)
        b.cyl(tx, 0.0, 5130.0, 52.0, 24.0, 320.0, 12, mat=M_STEEL)
        b.cyl(tx, 0.0, 5340.0, 16.0, 4.0, 120.0, 8, mat=M_STEEL)
        # Signature spherical steel ring-knobs along spire
        b.cyl(tx, 0.0, 5020.0, 68.0, 68.0, 24.0, 12, mat=M_STEEL)
        b.cyl(tx, 0.0, 5210.0, 38.0, 38.0, 20.0, 10, mat=M_STEEL)

    # 3. Iconic Double-Decker Skybridge & Two-Hinged V-Strut Arch Legs (z = 1460 -> 2490 cm)
    # Lower & upper enclosed skybridge decks spanning between the two inner tower faces
    for dz in (2255.0, 2375.0):
        b.box(0.0, 0.0, dz - 38.0, 1180.0, 280.0, 28.0, mat=M_STEEL)
        b.box(0.0, 0.0, dz + 12.0, 1160.0, 250.0, 74.0, mat=M_GLASS)
        b.box(0.0, 0.0, dz + 56.0, 1190.0, 290.0, 22.0, mat=M_STEEL)
    # Vertical steel structural truss ribs along skybridge sides
    for rx in range(-520, 540, 130):
        for sy in (-134.0, 134.0):
            b.box(float(rx), sy, 2325.0, 16.0, 18.0, 210.0, mat=M_STEEL)
    # Central skybridge bearing saddle
    b.box(0.0, 0.0, 2205.0, 210.0, 310.0, 54.0, mat=M_STEEL)

    # Angled V-Struts descending from skybridge midpoint (x=0, z=2200) to lower tower thrust bearings (x=+-480, z=1460)
    for sx in (-1.0, 1.0):
        for sy in (-110.0, 110.0):
            b.strut((0.0, sy, 2200.0), (sx * 490.0, sy * 1.45, 1460.0), 26.0, mat=M_STEEL, segs=10)
            # Secondary mid-span V-brace up to skybridge quarter points
            b.strut((sx * 245.0, sy * 1.22, 1830.0), (sx * 390.0, sy * 1.05, 2210.0), 15.0, mat=M_STEEL, segs=8)
        # Reinforced concrete-and-steel anchor corbel on tower flank
        b.box(sx * 505.0, 0.0, 1445.0, 160.0, 360.0, 95.0, mat=M_CONCRETE)


def build_hero_cn_spire_tower(b: Cycle10HeroBuilder) -> None:
    """~20m base x 56m tall Toronto CN Tower: sweeping tri-fluted concrete tripod shaft, circular cantilevered glass SkyPod ring, radar collar & broadcast spire."""
    M_CONCRETE, M_GLASS, M_STEEL = 0, 1, 2

    # 1. Base Plaza & Exhibition Rotunda (~20m base diameter = 2000 cm, z = 0 -> 260 cm)
    b.cyl(0.0, 0.0, 35.0, 1000.0, 980.0, 70.0, 18, mat=M_CONCRETE)
    b.cyl(0.0, 0.0, 95.0, 880.0, 850.0, 50.0, 18, mat=M_CONCRETE)
    # Glazed base exhibition pavilion tucked between the tripod legs
    b.cyl(0.0, 0.0, 180.0, 540.0, 520.0, 130.0, 18, mat=M_GLASS)
    b.cyl(0.0, 0.0, 255.0, 560.0, 540.0, 28.0, 18, mat=M_CONCRETE)

    # 2. Sweeping Tri-Fluted Concrete Tripod Shaft (z = 120 -> 3460 cm)
    # Central hexagonal concrete shaft core
    n_segs = 14
    z_start = 120.0
    z_neck = 3450.0
    dz = (z_neck - z_start) / float(n_segs)
    for i in range(n_segs):
        t0 = i / float(n_segs)
        t1 = (i + 1) / float(n_segs)
        z0 = z_start + i * dz
        zc = z0 + dz * 0.5
        # Smooth hyperbolic/exponential CN Tower taper profile
        rc0 = 135.0 + 130.0 * ((1.0 - t0) ** 1.45)
        rc1 = 135.0 + 130.0 * ((1.0 - t1) ** 1.45)
        b.cyl(0.0, 0.0, zc, rc0, rc1, dz + 4.0, 12, mat=M_CONCRETE)

        # 3 sweeping radial fluted concrete buttress wings at 90, 210, 330 deg
        reach0 = 215.0 + 510.0 * ((1.0 - t0) ** 1.65)
        reach1 = 215.0 + 510.0 * ((1.0 - t1) ** 1.65)
        reach_m = 0.5 * (reach0 + reach1)
        thick_m = 95.0 + 80.0 * ((1.0 - 0.5 * (t0 + t1)) ** 1.2)
        for deg in (90.0, 210.0, 330.0):
            rad = math.radians(deg)
            ux, uy = math.cos(rad), math.sin(rad)
            # Wing buttress body
            b.box(ux * (reach_m * 0.5), uy * (reach_m * 0.5), zc, reach_m, thick_m, dz + 4.0, mat=M_CONCRETE, rz=deg)
            # Rounded outer nose fillet along each concrete flute edge
            b.cyl(ux * reach_m, uy * reach_m, zc, thick_m * 0.44, thick_m * 0.40, dz + 4.0, 10, mat=M_CONCRETE)

    # Iconic vertical glass exterior elevator spine facing -Y (front) between the front two flutes
    b.box(0.0, -185.0, 1820.0, 78.0, 62.0, 3220.0, mat=M_GLASS)
    for ez in range(360, 3420, 280):
        b.box(0.0, -188.0, float(ez), 88.0, 68.0, 16.0, mat=M_STEEL)

    # 3. Wide Circular Cantilevered Glass SkyPod Observation Ring (z = 3420 -> 3940 cm)
    # Iconic flared conical concrete under-bowl
    b.cyl(0.0, 0.0, 3500.0, 215.0, 650.0, 160.0, 24, mat=M_CONCRETE)
    # Lower cantilevered structural ring deck
    b.cyl(0.0, 0.0, 3592.0, 675.0, 685.0, 32.0, 24, mat=M_CONCRETE)
    # Main tilted panoramic glass observation & 360-degree restaurant drum
    b.cyl(0.0, 0.0, 3685.0, 655.0, 680.0, 155.0, 24, mat=M_GLASS)
    # 24 crisp radial steel window mullions around SkyPod glass ring
    for k in range(24):
        ang = k * (2.0 * math.pi / 24.0)
        b.box(math.cos(ang) * 665.0, math.sin(ang) * 665.0, 3685.0, 18.0, 18.0, 155.0, mat=M_STEEL, rz=math.degrees(ang))
    # Mid observation ring cornice & outdoor observation gallery
    b.cyl(0.0, 0.0, 3778.0, 695.0, 695.0, 34.0, 24, mat=M_CONCRETE)
    b.cyl(0.0, 0.0, 3825.0, 610.0, 585.0, 68.0, 24, mat=M_GLASS)
    # Sloped upper roof deck of main SkyPod ring
    b.cyl(0.0, 0.0, 3895.0, 625.0, 245.0, 78.0, 24, mat=M_CONCRETE)

    # 4. Upper Concrete Shaft, Space Deck / Radar Collar & Slender Broadcast Spire (z = 3930 -> 5600 cm = 56.0m)
    b.cyl(0.0, 0.0, 4150.0, 210.0, 165.0, 440.0, 18, mat=M_CONCRETE)
    # Upper Space Deck & Radar Collar (z = 4370 -> 4560 cm)
    b.cyl(0.0, 0.0, 4400.0, 165.0, 265.0, 60.0, 18, mat=M_CONCRETE)
    b.cyl(0.0, 0.0, 4465.0, 265.0, 265.0, 72.0, 18, mat=M_GLASS)
    b.cyl(0.0, 0.0, 4520.0, 275.0, 190.0, 44.0, 18, mat=M_STEEL)
    # Ice-shield radome ring collar
    b.cyl(0.0, 0.0, 4565.0, 155.0, 135.0, 50.0, 16, mat=M_STEEL)

    # Slender Stepped Steel Broadcast Antenna Spire peaking cleanly at z = 5600 cm (56.0m)
    b.cyl(0.0, 0.0, 4795.0, 88.0, 64.0, 410.0, 14, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5130.0, 56.0, 34.0, 260.0, 12, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5365.0, 28.0, 14.0, 210.0, 10, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5535.0, 10.0, 3.0, 130.0, 8, mat=M_STEEL)
    # Aviation obstruction flange collars along mast
    for fz, fr in ((4720.0, 102.0), (4960.0, 84.0), (5220.0, 56.0), (5420.0, 34.0)):
        b.cyl(0.0, 0.0, fz, fr, fr, 22.0, 12, mat=M_STEEL)


def build_hero_forbidden_pavilion(b: Cycle10HeroBuilder) -> None:
    """~44m x 24m x 28m tall Beijing Forbidden City Meridian Gate Pavilion: marble balustrade terrace, triple-arched vermilion bastion & double-eaved upturned golden imperial roof."""
    M_IMPERIAL, M_LIME, M_CONCRETE = 0, 1, 2

    # 1. Imperial Stone Courtyard & Carved White Marble Xumizuo Terrace (~44m x 24m, z = 0 -> 420 cm)
    b.box(0.0, 0.0, 40.0, 4400.0, 2400.0, 80.0, mat=M_CONCRETE)
    # 3 stepped white marble terrace plinths
    b.box(0.0, 0.0, 135.0, 4220.0, 2220.0, 110.0, mat=M_LIME)
    b.box(0.0, 0.0, 240.0, 4060.0, 2040.0, 100.0, mat=M_LIME)
    b.box(0.0, 0.0, 340.0, 3920.0, 1880.0, 100.0, mat=M_LIME)

    # Carved white marble balustrade railings along front/back terrace edges (z = 390 -> 485 cm)
    for sy in (-910.0, 910.0):
        b.box(0.0, sy, 468.0, 3880.0, 26.0, 26.0, mat=M_LIME)
        for px in range(-1880, 1920, 235):
            if abs(px) < 420:
                continue  # leave center ceremonial stair approach clear
            b.box(float(px), sy, 438.0, 34.0, 34.0, 96.0, mat=M_LIME)
            b.box(float(px), sy, 496.0, 42.0, 42.0, 22.0, mat=M_LIME)
    for sx in (-1930.0, 1930.0):
        b.box(sx, 0.0, 468.0, 26.0, 1820.0, 26.0, mat=M_LIME)
        for py in range(-840, 880, 240):
            b.box(sx, float(py), 438.0, 34.0, 34.0, 96.0, mat=M_LIME)

    # Triple ceremonial approach staircases & carved imperial dragon ramp on front (-Y) and rear (+Y)
    for sgn in (-1.0, 1.0):
        for st in range(6):
            sz = 65.0 + st * 58.0
            sy = sgn * (1140.0 - st * 44.0)
            b.box(0.0, sy, sz * 0.5, 860.0, 56.0, sz, mat=M_LIME)
        # Central carved dragon-ramp slope slab & 4 stair cheek balustrades
        b.strut((0.0, sgn * 1160.0, 95.0), (0.0, sgn * 890.0, 405.0), 46.0, mat=M_LIME, segs=6)
        for bx in (-420.0, -135.0, 135.0, 420.0):
            b.strut((bx, sgn * 1160.0, 120.0), (bx, sgn * 890.0, 445.0), 24.0, mat=M_LIME, segs=6)

    # 2. Monumental Triple-Arched Vermilion Bastion Wall (Meridian Gate style, z = 390 -> 1410 cm)
    # Central main battered bastion wall pierced by 3 vaulted arches at x = -560, 0, +560 cm
    # Left & right outer bastion piers
    for sx in (-1.0, 1.0):
        b.frustum(sx * 1245.0, 0.0, 390.0, 990.0, 1380.0, 920.0, 1290.0, 980.0, mat=M_IMPERIAL)
        # Meridian Gate forward flanking U-wings at x = +-1680 cm
        b.frustum(sx * 1680.0, -240.0, 390.0, 620.0, 1820.0, 570.0, 1730.0, 980.0, mat=M_IMPERIAL)
        b.box(sx * 1680.0, -240.0, 1405.0, 610.0, 1770.0, 70.0, mat=M_LIME)
    # Intermediate piers between the 3 grand gate arches
    for px in (-280.0, 280.0):
        b.box(px, 0.0, 880.0, 200.0, 1320.0, 980.0, mat=M_IMPERIAL)

    # 3 Grand Semicircular Arched Gateways (x = -560, 0, +560 cm)
    for gx, gw, g_spr, g_rise in ((-560.0, 360.0, 790.0, 195.0), (0.0, 400.0, 830.0, 220.0), (560.0, 360.0, 790.0, 195.0)):
        # Semicircular arched voussoir stone frame & vermilion spandrel fill up to bastion top (z = 1370)
        b.pointed_arch_span(
            (gx - gw * 0.5, 0.0, 390.0),
            (gx + gw * 0.5, 0.0, 390.0),
            z_spring=g_spr, arch_rise=g_rise, z_lintel=1370.0, depth=1290.0, mat=M_IMPERIAL, segs=10,
        )
        # Pale limestone voussoir trim & recessed dark bronze-studded gate portals
        for sy in (-650.0, 650.0):
            b.pointed_arch_span(
                (gx - gw * 0.52, sy, 390.0),
                (gx + gw * 0.52, sy, 390.0),
                z_spring=g_spr, arch_rise=g_rise + 14.0, z_lintel=g_spr + g_rise + 34.0, depth=34.0, mat=M_LIME, segs=10,
            )
        b.box(gx, 0.0, 640.0, gw * 0.88, 1180.0, 500.0, mat=M_CONCRETE)
        # White marble threshold lintel & recessed imperial gate doors
        b.box(gx, -600.0, 610.0, gw * 0.84, 24.0, 440.0, mat=M_IMPERIAL)

    # Bastion top white limestone cornice & crenellated parapet merlons (z = 1370 -> 1470 cm)
    b.box(0.0, 0.0, 1405.0, 3440.0, 1340.0, 70.0, mat=M_LIME)
    for mx in range(-1620, 1660, 180):
        for sy in (-645.0, 645.0):
            b.box(float(mx), sy, 1465.0, 95.0, 34.0, 55.0, mat=M_LIME)

    # 3. Imperial Gate Hall Colonnade & Dougong Eave Brackets (z = 1440 -> 2080 cm)
    b.box(0.0, 0.0, 1465.0, 2960.0, 1140.0, 50.0, mat=M_LIME)
    b.box(0.0, 0.0, 1755.0, 2580.0, 760.0, 530.0, mat=M_IMPERIAL)
    # Recessed dark bronze-lacquer window lattice screens between outer pillars
    for wx in range(-1080, 1140, 270):
        for sy in (-385.0, 385.0):
            b.box(float(wx), sy, 1740.0, 165.0, 24.0, 330.0, mat=M_CONCRETE)
    # Outer vermilion palace columns on white marble plinth drums
    for cx in range(-1260, 1320, 280):
        for sy in (-495.0, 495.0):
            b.cyl(float(cx), sy, 1505.0, 38.0, 34.0, 36.0, 12, mat=M_LIME)
            b.cyl(float(cx), sy, 1760.0, 28.0, 25.0, 480.0, 12, mat=M_IMPERIAL)
    # Dark Dougong bracket frieze under lower eaves
    b.box(0.0, 0.0, 2005.0, 2860.0, 1020.0, 65.0, mat=M_CONCRETE)

    # 4. Sweeping Double-Eaved Upturned Golden-Tiled Imperial Roof (z = 1960 -> 2800 cm = 28.0m)
    # Lower upturned eaves collar
    b.imperial_curved_roof(
        0.0, 0.0, z_eave=1950.0, span_x=3320.0, span_y=1420.0,
        height=310.0, upturn=105.0, thickness=36.0, mat=M_IMPERIAL, rib_mat=M_LIME,
    )
    # Upper clerestory frieze & Dougong cornice
    b.box(0.0, 0.0, 2245.0, 2320.0, 740.0, 180.0, mat=M_IMPERIAL)
    b.box(0.0, 0.0, 2315.0, 2420.0, 840.0, 56.0, mat=M_CONCRETE)
    # Grand Upper Upturned Imperial Roof peaking at z = 2800 cm (28.0m)
    b.imperial_curved_roof(
        0.0, 0.0, z_eave=2290.0, span_x=2840.0, span_y=1180.0,
        height=375.0, upturn=125.0, thickness=40.0, mat=M_IMPERIAL, rib_mat=M_IMPERIAL,
    )


def build_hero_tower_bridge(b: Cycle10HeroBuilder) -> None:
    """~44m x 14m x 36m tall London Tower Bridge: twin Gothic stone corner-turreted towers, steep pitched roofs, twin high-level steel truss walkways, suspension chains & bascule deck."""
    M_LIME, M_STEEL, M_CONCRETE = 0, 1, 2

    # 1. Twin Granite River Cutwater Piers & East/West Approach Abutments (~44m x 14m footprint)
    for sx in (-1.0, 1.0):
        px = sx * 960.0
        # Massive river pier with pointed upstream/downstream cutwaters
        b.box(px, 0.0, 370.0, 900.0, 1020.0, 740.0, mat=M_CONCRETE)
        b.prism(px, -510.0, 0.0, 3, 210.0, 185.0, 740.0, mat=M_CONCRETE, rz=-90.0)
        b.prism(px,  510.0, 0.0, 3, 210.0, 185.0, 740.0, mat=M_CONCRETE, rz=90.0)
        b.box(px, 0.0, 755.0, 960.0, 1120.0, 48.0, mat=M_LIME)

        # Outer shore abutments (at x = +-2020 cm -> total span 44.0m)
        ax = sx * 2020.0
        b.box(ax, 0.0, 380.0, 360.0, 1140.0, 760.0, mat=M_CONCRETE)
        b.box(ax, 0.0, 780.0, 390.0, 1180.0, 48.0, mat=M_LIME)
        # Small Victorian octagonal abutment gate turrets
        for sy in (-490.0, 490.0):
            b.prism(ax, sy, 800.0, 8, 95.0, 88.0, 460.0, mat=M_LIME)
            b.prism(ax, sy, 1260.0, 8, 105.0, 8.0, 220.0, mat=M_CONCRETE)

    # 2. Bascule Roadway Deck & Steel Plate Girders (x = -2200..+2200, z = 740 -> 885 cm)
    b.box(0.0, 0.0, 775.0, 4400.0, 860.0, 72.0, mat=M_STEEL)
    b.box(0.0, 0.0, 822.0, 4400.0, 740.0, 24.0, mat=M_CONCRETE)
    # Central bascule leaf seam collar & cast-iron Gothic parapets
    b.box(0.0, 0.0, 828.0, 28.0, 880.0, 44.0, mat=M_STEEL)
    for sy in (-415.0, 415.0):
        b.box(0.0, sy, 865.0, 4400.0, 26.0, 62.0, mat=M_STEEL)
    for dx in range(-2080, 2120, 160):
        for sy in (-415.0, 415.0):
            b.box(float(dx), sy, 880.0, 20.0, 32.0, 86.0, mat=M_STEEL)

    # 3. Twin Victorian Gothic Stone Corner-Turreted Bridge Towers (x = +-960 cm, z = 780 -> 3600 cm = 36.0m)
    for sx in (-1.0, 1.0):
        tx = sx * 960.0

        # Lower tower legs flanking the grand drive-through Gothic road archway along X
        for sy in (-310.0, 310.0):
            b.box(tx, sy, 1105.0, 700.0, 220.0, 650.0, mat=M_LIME)
        # Pointed Gothic drive-through archways on West/East faces of each tower (spanning Y = -200..+200)
        for fx in (tx - 320.0, tx + 320.0):
            b.pointed_arch_span(
                (fx, -200.0, 780.0),
                (fx,  200.0, 780.0),
                z_spring=1080.0, arch_rise=240.0, z_lintel=1440.0, depth=66.0, mat=M_LIME, segs=8,
            )

        # Main Gothic tower shaft rising above road arch (z = 1430 -> 2760 cm)
        b.box(tx, 0.0, 2095.0, 700.0, 780.0, 1330.0, mat=M_LIME)
        # Stringcourse stone cornice belts separating the 3 Victorian stories
        for sz in (1440.0, 1880.0, 2320.0, 2740.0):
            b.box(tx, 0.0, sz, 745.0, 825.0, 42.0, mat=M_LIME)

        # 3 Tiers of paired Gothic lancet mullion windows on Front/Back (-Y/+Y) & Outer/Inner (-X/+X) faces
        for wz in (1660.0, 2100.0, 2530.0):
            for wx_off in (-145.0, 145.0):
                for sy in (-394.0, 394.0):
                    b.box(tx + wx_off, sy, wz, 130.0, 24.0, 260.0, mat=M_CONCRETE)
                    b.box(tx + wx_off, sy, wz, 20.0, 32.0, 260.0, mat=M_LIME)
            for wy_off in (-155.0, 155.0):
                for side_x in (-354.0, 354.0):
                    b.box(tx + side_x, wy_off, wz, 24.0, 130.0, 260.0, mat=M_CONCRETE)
                    b.box(tx + side_x, wy_off, wz, 32.0, 20.0, 260.0, mat=M_LIME)

        # 4 Ornate Octagonal Stone Corner Turrets + Steep Slate Spire Pinnacles
        for cx_off in (-345.0, 345.0):
            for cy_off in (-385.0, 385.0):
                b.prism(tx + cx_off, cy_off, 780.0, 8, 92.0, 88.0, 1980.0, mat=M_LIME)
                b.prism(tx + cx_off, cy_off, 2760.0, 8, 104.0, 104.0, 44.0, mat=M_LIME)
                b.prism(tx + cx_off, cy_off, 2804.0, 8, 94.0, 8.0, 410.0, mat=M_CONCRETE)
                b.cyl(tx + cx_off, cy_off, 3255.0, 12.0, 3.0, 90.0, 8, mat=M_STEEL)

        # Steep Pitched Central Victorian Hip-and-Gable Roof + Ornamental Steel Cresting peaking at 3600 cm (36.0m)
        b.frustum(tx, 0.0, 2760.0, 680.0, 740.0, 280.0, 280.0, 560.0, mat=M_CONCRETE)
        b.box(tx, 0.0, 3335.0, 300.0, 300.0, 42.0, mat=M_STEEL)
        # Central ornamental steel turret crown spire peaking cleanly at z = 3600 cm (36.0m)
        b.cyl(tx, 0.0, 3440.0, 42.0, 14.0, 180.0, 10, mat=M_STEEL)
        b.cyl(tx, 0.0, 3565.0, 14.0, 3.0, 70.0, 8, mat=M_STEEL)

    # 4. Twin High-Level Steel Truss Pedestrian Walkways (z = 2460 -> 2700 cm, y = +-230 cm)
    for sy in (-230.0, 230.0):
        # Walkway floor & roof beams
        b.box(0.0, sy, 2475.0, 1340.0, 170.0, 34.0, mat=M_CONCRETE)
        b.box(0.0, sy, 2675.0, 1340.0, 170.0, 30.0, mat=M_STEEL)
        # Full Warren steel truss chords & diagonals along both walkway sides
        for wy in (sy - 82.0, sy + 82.0):
            for kx in range(-620, 620, 155):
                x0, x1 = float(kx), float(kx + 155)
                b.strut((x0, wy, 2475.0), (x0, wy, 2675.0), 10.0, mat=M_STEEL, segs=6)
                b.strut((x0, wy, 2475.0), (x1, wy, 2675.0), 8.5, mat=M_STEEL, segs=4)
                b.strut((x0, wy, 2675.0), (x1, wy, 2475.0), 8.5, mat=M_STEEL, segs=4)
            b.strut((620.0, wy, 2475.0), (620.0, wy, 2675.0), 10.0, mat=M_STEEL, segs=6)
        # Cross tie-beams connecting the twin walkways at quarter points
    for cx in (-320.0, 0.0, 320.0):
        b.box(cx, 0.0, 2475.0, 36.0, 300.0, 28.0, mat=M_STEEL)

    # 5. Iconic Rigid Steel Suspension Chains & Vertical Hanger Rods (Outer Spans x = +-960 -> +-2020)
    for sx in (-1.0, 1.0):
        n_cseg = 8
        x_tow = sx * 680.0
        x_abut = sx * 2020.0
        z_tow = 2470.0
        z_abut = 920.0
        for sy in (-395.0, 395.0):
            # Tower saddle bracket
            b.box(sx * 960.0, sy, 2495.0, 740.0, 56.0, 48.0, mat=M_STEEL)
            pts: List[Tuple[float, float, float]] = []
            for k in range(n_cseg + 1):
                t = k / float(n_cseg)
                cx = x_tow + (x_abut - x_tow) * t
                # Gentle catenary/rigid-chain curve descending from tower saddle to abutment
                cz = z_tow * ((1.0 - t) ** 1.35) + z_abut * (1.0 - (1.0 - t) ** 1.35)
                pts.append((cx, sy, cz))
            for k in range(n_cseg):
                b.strut(pts[k], pts[k + 1], 19.0, mat=M_STEEL, segs=8)
                if 2 <= k <= n_cseg - 1:
                    hx, hy, hz = pts[k]
                    b.strut((hx, hy, hz), (hx, hy, 835.0), 8.5, mat=M_STEEL, segs=6)


HERO_SPECS: List[Tuple[str, Callable[[Cycle10HeroBuilder], None], Tuple[str, ...], Optional[str]]] = [
    ("SM_WW3_Hero_PetronasTowers",    build_hero_petronas_towers,    ("Mat_Hero_Glass", "Mat_Hero_Steel", "Mat_Hero_Concrete"), None),
    ("SM_WW3_Hero_CNSpireTower",      build_hero_cn_spire_tower,      ("Mat_Hero_Concrete", "Mat_Hero_Glass", "Mat_Hero_Steel"), None),
    ("SM_WW3_Hero_ForbiddenPavilion", build_hero_forbidden_pavilion, ("Mat_Hero_Imperial", "Mat_Hero_Limestone", "Mat_Hero_Concrete"), None),
    ("SM_WW3_Hero_TowerBridge",       build_hero_tower_bridge,       ("Mat_Hero_Limestone", "Mat_Hero_Steel", "Mat_Hero_Concrete"), None),
]


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = c6._require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        c6._clear_scene(bpy)
        mats = c6._create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = Cycle10HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = c6._fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C10 Landmark] {stem:32s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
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
    report_path = out_dir / "cycle10_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle10_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: 6 New Real-World Global Maps (94 -> 100 Canonical / 132 -> 138 Total!)
# ==============================================================================

C10_MAPS: List[Dict[str, Any]] = [
    {
        "id": "beijing_ring",
        "name": "Beijing: Central Axis",
        "theme": "urban",
        "tag": "beijing · forbidden city · axis",
        "desc": "Imperial Meridian Gate bastion anchoring Beijing's grand Central Axis, Chang'an Avenue armored corridors, and concentric urban ring boulevards.",
        "status": "pending",
        "has_water": False,
        "lat": 39.9163,
        "lon": 116.3972,
        "terrain_archetype": "FuldaGap",
        "biome": "urban_metro",
        "hero_landmark": "forbidden_pavilion",
        "town_names": ["Tiananmen", "Dongcheng", "Xicheng", "Qianmen", "Jingshan", "Chaoyang"],
        "roads": [
            "Chang'an Grand Avenue",
            "Central Axis Promenade",
            "Second Ring Expressway",
            "Qianmen Outer Street",
            "Dongzhimen Arterial",
        ],
        "landmarks": ["Forbidden Meridian Pavilion", "Tiananmen Watchtower", "Jingshan Command Hill"],
        "landmark_meshes": ["landmark_fortress", "landmark_tower", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "kuala_lumpur_twin",
        "name": "Kuala Lumpur: City Center",
        "theme": "urban",
        "tag": "kuala lumpur · petronas · klcc",
        "desc": "Twin 88-story Petronas glass-and-steel supertalls rising above KLCC's urban jungle, Klang River bridges, and tropical highway interchanges.",
        "status": "pending",
        "has_water": True,
        "lat": 3.1579,
        "lon": 101.7116,
        "terrain_archetype": "DniproUrban",
        "biome": "tropical_coast",
        "hero_landmark": "petronas_towers",
        "town_names": ["KLCC", "Bukit Bintang", "Kampung Baru", "Chow Kit", "Ampang", "Brickfields"],
        "roads": [
            "Jalan Ampang Corridor",
            "AKLEH Elevated Highway",
            "Jalan Tun Razak Ring",
            "Klang River Bridgeway",
            "Bukit Bintang Boulevard",
        ],
        "landmarks": ["Petronas Twin Towers", "KLCC Logistics Hub", "Klang River Terminal"],
        "landmark_meshes": ["landmark_tower", "landmark_mosque", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "toronto_lakefront",
        "name": "Toronto: Great Lakes Front",
        "theme": "urban",
        "tag": "toronto · cn tower · ontario",
        "desc": "Lake Ontario harborfront dominated by the CN Spire Tower's SkyPod, Gardiner elevated expressway, Billy Bishop island causeway, and rail yards.",
        "status": "pending",
        "has_water": True,
        "lat": 43.6426,
        "lon": -79.3871,
        "terrain_archetype": "TaiwanStrait",
        "biome": "temperate_harbor",
        "hero_landmark": "cn_spire_tower",
        "town_names": ["Harbourfront", "Financial District", "Toronto Islands", "Port Lands", "Liberty Village", "Yorkville"],
        "roads": [
            "Gardiner Expressway",
            "Lakeshore Boulevard",
            "Yonge Street Corridor",
            "Spadina Quay Approach",
            "Port Lands Causeway",
        ],
        "landmarks": ["CN Spire Tower", "Port Lands Container Dock", "Billy Bishop Terminal"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "rotterdam_europoort",
        "name": "Rotterdam: North Sea Port",
        "theme": "coastal",
        "tag": "rotterdam · europoort · north sea",
        "desc": "Europe's largest deep-water North Sea logistics hub, Nieuwe Maas bascule tower crossings, Maasvlakte container cranes, and fortified dikes.",
        "status": "pending",
        "has_water": True,
        "lat": 51.9074,
        "lon": 4.4869,
        "terrain_archetype": "DniproUrban",
        "biome": "temperate_coast",
        "hero_landmark": "tower_bridge",
        "town_names": ["Europoort", "Maasvlakte", "Kop van Zuid", "Delfshaven", "Botlek", "Hoek van Holland"],
        "roads": [
            "A15 Europoort Motorway",
            "Nieuwe Maas Bascule Span",
            "Maasvlakte Terminal Rd",
            "Boompjes Quay Blvd",
            "Botlek Tanker Corridor",
        ],
        "landmarks": ["North Sea Bascule Towers", "Maasvlakte Mega-Port", "Botlek Refinery Bastion"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "suburb_house"],
    },
    {
        "id": "taiwan_penghu",
        "name": "Penghu Islands: Amphibious Strait",
        "theme": "coastal",
        "tag": "penghu · strait · amphibious",
        "desc": "Strategic Taiwan Strait basalt archipelago featuring Magong naval berths, Penghu Great Bridge causeways, and coastal anti-landing bunkers.",
        "status": "pending",
        "has_water": True,
        "lat": 23.5712,
        "lon": 119.5793,
        "terrain_archetype": "TaiwanStrait",
        "biome": "coastal_subtropical",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Magong", "Baisha", "Xiyu", "Huxi", "Zhongtun", "Suogang"],
        "roads": [
            "Penghu Great Causeway",
            "County Route 203",
            "Magong Naval Pier Rd",
            "Xiyu Coastal Battery Track",
            "Huxi Airfield Bypass",
        ],
        "landmarks": ["Xiyu Coastal Bunker Fort", "Magong Naval Quay", "Zhongtun Radar Ridge"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_tower"],
        "civil_meshes": ["village_villa", "industrial_depot", "suburb_house"],
    },
    {
        "id": "sinai_suez_south",
        "name": "Suez: Red Sea Entrance",
        "theme": "desert",
        "tag": "suez · red sea · port tawfiq",
        "desc": "Southern Red Sea mouth of the Suez Canal at Port Tawfiq, flanked by Sinai desert escarpments, oil tanker anchorages, and canal control towers.",
        "status": "pending",
        "has_water": True,
        "lat": 29.9668,
        "lon": 32.5498,
        "terrain_archetype": "SuezCanal",
        "biome": "desert_canal",
        "hero_landmark": "suez_control_tower",
        "town_names": ["Port Tawfiq", "Suez City", "Ain Sokhna", "Oyoun Mousa", "Adabiya", "Ataka"],
        "roads": [
            "Ahmed Hamdi Tunnel Rd",
            "Port Tawfiq Corniche",
            "Adabiya Freight Highway",
            "Sinai Red Sea Track",
            "Suez Refinery Causeway",
        ],
        "landmarks": ["Suez Southern Control Tower", "Adabiya Container Pier", "Ataka Desert Bastion"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["industrial_depot", "village_villa", "urban_midrise"],
    },
]


def update_manifest_c10(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 10 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C10_MAPS:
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


def _build_base_osm_spec_c10(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c10_{mid}"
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


def _guarantee_c10_c3_required(
    osm_spec: Dict[str, Any],
    c3_props: List[Dict[str, Any]],
    buildings: Sequence[Tuple[float, float, float]],
    existing_props: Sequence[Tuple[float, float]],
) -> None:
    """Ensure required Cycle 3 prop kinds (suburb_fence_yard, civilian_bus, harbor_pier if has_water) exist."""
    c9._guarantee_c3_required(osm_spec, c3_props, buildings, existing_props)
    has_water = bool(osm_spec.get("has_water", False))
    if has_water and not any(p["prop"] == "harbor_pier" for p in c3_props):
        hero_pos = osm_spec["hero_landmark_pos"]
        used = list(existing_props) + [(float(p["x"]), float(p["y"])) for p in c3_props]
        for sx in (-1.0, 1.0):
            for py in range(-8000, 8500, 1500):
                px = sx * 2700.0
                if c3_enrich._is_clear_c3(
                    px, float(py), False, buildings, hero_pos, used,
                    min_bld_dist=650.0, min_hero_dist=1200.0, min_prop_dist=420.0, min_water_x=0.0,
                ):
                    c3_props.append({
                        "prop": "harbor_pier",
                        "mesh": c3_enrich.C3_PROP_MESH_MAP["harbor_pier"],
                        "x": round(px, 1),
                        "y": round(float(py), 1),
                        "yaw": 0.0 if sx < 0 else 180.0,
                        "scale": 1.0,
                    })
                    return


def build_c10_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec_c10(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, c6._seed_rng(f"c10::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, c6._seed_rng(f"c10::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, c6._seed_rng(f"c10::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, c6._seed_rng(f"c10::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, c6._seed_rng(f"c10_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    c6._guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)
    _guarantee_c10_c3_required(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + c6._seed_rng(f"c10::cnt::{mid}").randint(0, 4)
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
    total_manifest_maps, added = update_manifest_c10(MANIFEST_PATH)
    print(f"[C10 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C10_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C10_MAPS:
        mid = spec["id"]
        osm_spec = build_c10_enriched_osm(spec)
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
    print(f"[C10 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {
        "manifest_maps": total_manifest_maps,
        "total_osm": total_osm,
        "total_minimaps": total_mm,
        "maps": records,
    }


# ==============================================================================
# PART 3: 4 Crisp 2048x2048 PBR Infantry & Monument Skin Sets (12 Lossless PNGs)
# ==============================================================================

def gen_inf_modern_multicam(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Crisp weathered combat OCP/Multicam ripstop uniform fabric with cloth normal weave, knee/elbow dust & pocket stitching."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    weave_h, rip_grid = c9._ripstop_weave(u1, v1, thread_freq=390.0, grid_freq=56.0)
    seams = c9._stitched_uniform_seams(u1, v1, seam_w=0.0048)

    n_base = c2_skins.fbm(u1, v1, 5, 4, seed=10101)
    n_grad = c2_skins.fbm(u1, v1, 9, 3, seed=10102)
    n_speck = c2_skins.fbm(u1, v1, 18, 3, seed=10103)
    slub = c2_skins.fbm(u1, v1, 40, 3, seed=10104)
    dust = c2_skins.fbm(u1, v1, 12, 3, seed=10105)

    c_tan   = np.array([0.56, 0.51, 0.40], dtype=np.float32)
    c_sage  = np.array([0.45, 0.48, 0.34], dtype=np.float32)
    c_olive = np.array([0.32, 0.38, 0.25], dtype=np.float32)
    c_brown = np.array([0.40, 0.31, 0.22], dtype=np.float32)
    c_bark  = np.array([0.22, 0.18, 0.14], dtype=np.float32)
    c_cream = np.array([0.65, 0.60, 0.47], dtype=np.float32)

    col = c6._broadcast_rgb(tuple(c_tan), h_sz, w_sz)
    m_sage = np.clip((n_grad - 0.40) * 4.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_sage) + c_sage * m_sage
    m_olive = np.clip((n_base - 0.51) * 8.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_olive) + c_olive * m_olive
    m_brown = np.clip((0.41 - n_base) * 8.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_brown) + c_brown * m_brown
    col[n_speck > 0.73] = c_cream
    col[n_speck < 0.23] = c_bark

    # Reinforced cargo-pocket & knee/elbow pad Cordura panels
    k1_in, k1_gr = c6._rect_hatch(u1, v1, 0.14, 0.38, 0.67, 0.86, seam_w=0.0048)
    k2_in, k2_gr = c6._rect_hatch(u1, v1, 0.62, 0.86, 0.67, 0.86, seam_w=0.0048)
    pad_in = np.clip(k1_in + k2_in, 0.0, 1.0)
    pad_gr = np.clip(k1_gr + k2_gr, 0.0, 1.0)

    # Knee/elbow dirt & field dust patina concentrated around pads & lower cuffs
    pad_dust = np.clip((dust - 0.40) * 1.8 * (0.35 + 0.65 * pad_in) * np.clip((v1 - 0.42) * 2.0, 0.20, 1.0), 0.0, 0.36)
    col *= (0.93 + 0.10 * slub[..., None] + 0.04 * rip_grid[..., None])
    col = col * (1.0 - 0.16 * pad_in[..., None]) + pad_in[..., None] * np.array([0.42, 0.39, 0.31], dtype=np.float32) * 0.16
    col = col * (1.0 - pad_dust[..., None]) + np.array([0.55, 0.50, 0.39], dtype=np.float32) * pad_dust[..., None]

    all_gr = np.clip(seams["groove"] + pad_gr, 0.0, 1.0)
    col *= (1.0 - 0.38 * all_gr[..., None])
    col = col * (1.0 - 0.24 * seams["stitches"][..., None]) + seams["stitches"][..., None] * np.array([0.58, 0.53, 0.41], dtype=np.float32) * 0.24

    h_map = (
        weave_h * (1.0 - 0.3 * pad_in)
        + 0.20 * pad_in
        + 0.18 * seams["pocket_in"]
        - 0.74 * all_gr
        + 0.44 * seams["stitches"]
        + 0.14 * seams["pucker"] * (slub - 0.5)
    )
    ao = np.clip(0.95 - 0.38 * all_gr - 0.12 * pad_dust, 0.30, 1.0)
    rough = np.clip(0.81 + 0.07 * (slub - 0.5) + 0.08 * pad_dust - 0.06 * rip_grid - 0.08 * pad_in, 0.64, 0.93)
    metal = np.full((h_sz, w_sz), 0.02, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.1), c2_skins.pack_arm(ao, rough, metal)


def gen_inf_specops_nightblack(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Dark tactical charcoal-navy Crye combat uniform with Cordura nylon sheen, Kevlar weave & tactical seam lines."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    weave_h, rip_grid = c9._ripstop_weave(u1, v1, thread_freq=400.0, grid_freq=60.0)
    seams = c9._stitched_uniform_seams(u1, v1, seam_w=0.0046)

    slub = c2_skins.fbm(u1, v1, 32, 4, seed=10201)
    wear = c2_skins.fbm(u1, v1, 14, 3, seed=10202)

    # Balanced PBR charcoal-navy tactical fabric (avoids crushed black, luminance ~0.18-0.21)
    c_charcoal = np.array([0.19, 0.21, 0.25], dtype=np.float32)
    c_navy_slate = np.array([0.23, 0.26, 0.31], dtype=np.float32)
    col = c6._broadcast_rgb(tuple(c_charcoal), h_sz, w_sz)

    # Matte Kevlar diamond micro-weave on torso/elbow Crye reinforcement panels
    kev_d1 = np.sin((u1 + v1) * np.float32(2.0 * np.pi * 240.0))
    kev_d2 = np.sin((u1 - v1) * np.float32(2.0 * np.pi * 240.0))
    kevlar_h = 0.5 + 0.5 * (kev_d1 * kev_d2)

    r1_in, r1_gr = c6._rect_hatch(u1, v1, 0.08, 0.44, 0.10, 0.30, seam_w=0.0048)
    r2_in, r2_gr = c6._rect_hatch(u1, v1, 0.56, 0.92, 0.10, 0.30, seam_w=0.0048)
    r3_in, r3_gr = c6._rect_hatch(u1, v1, 0.10, 0.42, 0.66, 0.88, seam_w=0.0048)
    r4_in, r4_gr = c6._rect_hatch(u1, v1, 0.58, 0.90, 0.66, 0.88, seam_w=0.0048)
    cordura_m = np.clip(r1_in + r2_in + r3_in + r4_in, 0.0, 1.0)
    cordura_gr = np.clip(r1_gr + r2_gr + r3_gr + r4_gr, 0.0, 1.0)

    col = col * (1.0 - cordura_m[..., None]) + c_navy_slate * cordura_m[..., None]
    col *= (0.92 + 0.12 * slub[..., None] + 0.05 * rip_grid[..., None])

    # Subtle MOLLE tactical nylon webbing band across chest/waist (v in [0.60..0.66])
    molle_m = ((v1 >= 0.59) & (v1 <= 0.65)).astype(np.float32)
    molle_rib = 0.5 + 0.5 * np.sin(v1 * np.float32(2.0 * np.pi * 220.0))
    col = col * (1.0 - molle_m[..., None]) + np.array([0.16, 0.18, 0.21], dtype=np.float32) * (0.90 + 0.18 * molle_rib[..., None]) * molle_m[..., None]

    # Brushed gunmetal tactical snaps & matte Velcro cuff tabs
    snaps = np.zeros((h_sz, w_sz), dtype=np.float32)
    for sx, sy in ((0.18, 0.40), (0.34, 0.40), (0.66, 0.40), (0.82, 0.40), (0.50, 0.22), (0.50, 0.50)):
        ds = np.sqrt((u1 - sx) ** 2 + (v1 - sy) ** 2)
        snaps = np.maximum(snaps, np.clip(1.0 - ds / 0.011, 0.0, 1.0))

    all_gr = np.clip(seams["groove"] + cordura_gr, 0.0, 1.0)
    col *= (1.0 - 0.36 * all_gr[..., None])
    # Subtle slate-grey tactical seam thread & edge dust highlights
    col = col * (1.0 - 0.26 * seams["stitches"][..., None]) + seams["stitches"][..., None] * np.array([0.34, 0.37, 0.43], dtype=np.float32) * 0.26
    col = col * (1.0 - 0.55 * snaps[..., None]) + snaps[..., None] * np.array([0.42, 0.45, 0.49], dtype=np.float32) * 0.55
    edge_wear = np.clip((wear - 0.54) * 1.4 * cordura_m, 0.0, 0.22)
    col = col * (1.0 - edge_wear[..., None]) + np.array([0.31, 0.34, 0.38], dtype=np.float32) * edge_wear[..., None]

    h_map = (
        weave_h * (1.0 - cordura_m)
        + 0.46 * kevlar_h * cordura_m
        + 0.22 * cordura_m
        + 0.42 * molle_rib * molle_m
        + 0.16 * seams["pocket_in"]
        - 0.72 * all_gr
        + 0.42 * seams["stitches"]
        + 0.58 * snaps
    )
    ao = np.clip(0.94 - 0.36 * all_gr - 0.14 * molle_m * (1.0 - molle_rib), 0.32, 1.0)
    # Cordura nylon sheen vs matte Kevlar/ripstop weave
    rough = np.clip(0.76 * (1.0 - cordura_m) + 0.56 * cordura_m - 0.10 * molle_m + 0.06 * (slub - 0.5) - 0.32 * snaps, 0.28, 0.88)
    metal = np.clip(0.03 * (1.0 - snaps) + 0.72 * snaps, 0.02, 0.76)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.1), c2_skins.pack_arm(ao, rough, metal)


def gen_inf_sniper_ghillie_woodland(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Layered mossy woodland burlap & foliage camo fabric texture with high-contrast dappled forest/olive/brown micro-detail."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    # Coarse woven burlap/jute netting foundation
    bx = np.sin(u1 * np.float32(2.0 * np.pi * 190.0))
    by = np.sin(v1 * np.float32(2.0 * np.pi * 190.0))
    burlap_h = (0.5 + 0.30 * bx + 0.20 * by + 0.22 * (bx * by)).astype(np.float32)

    n_macro = c2_skins.fbm(u1, v1, 6, 4, seed=10301)
    n_leaf  = c2_skins.fbm(u1, v1, 22, 4, seed=10302)
    n_fiber = c2_skins.fbm(u1, v1, 76, 3, seed=10303)

    # Multi-layered woodland ghillie colors: deep pine, moss green, dried sedge burlap, loamy bark
    c_pine   = np.array([0.20, 0.29, 0.17], dtype=np.float32)
    c_moss   = np.array([0.36, 0.44, 0.24], dtype=np.float32)
    c_burlap = np.array([0.52, 0.45, 0.31], dtype=np.float32)
    c_bark   = np.array([0.28, 0.22, 0.16], dtype=np.float32)
    c_lichen = np.array([0.48, 0.52, 0.35], dtype=np.float32)

    col = c6._broadcast_rgb(tuple(c_pine), h_sz, w_sz)
    m_moss = np.clip((n_macro - 0.38) * 3.8, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_moss) + c_moss * m_moss
    m_bark = np.clip((0.36 - n_leaf) * 5.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - m_bark) + c_bark * m_bark

    # High-contrast shredded burlap scrim strips (diagonal/wavy fiber tufts layered across mesh)
    strip_wave = np.sin(u1 * np.float32(2.0 * np.pi * 14.0) + n_macro * 5.5) * 0.5 + 0.5
    tuft_mask = np.clip((n_leaf * 0.65 + strip_wave * 0.35 - 0.46) * 4.5, 0.0, 1.0)
    tuft_col = np.where((n_fiber > 0.52)[..., None], c_burlap, c_lichen)
    col = col * (1.0 - 0.72 * tuft_mask[..., None]) + tuft_col * (0.72 * tuft_mask[..., None])

    # Fine shredded jute strand ridges & dappled canopy leaf shadow contrast
    strand_rib = 0.5 + 0.5 * np.sin((u1 * 1.4 + v1 * 0.6) * np.float32(2.0 * np.pi * 140.0) + n_leaf * 4.0)
    col *= (0.86 + 0.24 * n_fiber[..., None] + 0.08 * strand_rib[..., None])

    # Underlying combat smock seam channels peeking beneath ghillie netting
    seams = c9._stitched_uniform_seams(u1, v1, seam_w=0.0050)
    col *= (1.0 - 0.24 * seams["groove"][..., None])

    h_map = (
        0.48 * burlap_h * (1.0 - 0.5 * tuft_mask)
        + 0.52 * tuft_mask * (0.6 + 0.4 * strand_rib)
        + 0.24 * n_fiber
        - 0.38 * seams["groove"]
    )
    ao = np.clip(0.92 - 0.28 * (1.0 - tuft_mask) * (1.0 - burlap_h) - 0.22 * seams["groove"], 0.28, 1.0)
    rough = np.clip(0.87 + 0.07 * (n_fiber - 0.5) + 0.04 * tuft_mask, 0.76, 0.96)
    metal = np.full((h_sz, w_sz), 0.01, dtype=np.float32)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.6), c2_skins.pack_arm(ao, rough, metal)


def gen_hero_imperial_vermilion_gold(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Rich deep crimson-vermilion palace lacquer & weathered glazed imperial gold roof tile ribbing for Forbidden Pavilion."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]

    craq = c2_skins.fbm(u1, v1, 24, 4, seed=10401)
    soot = c2_skins.fbm(u1, v1, 10, 3, seed=10402)
    grain = c2_skins.fbm(u1, v1, 48, 3, seed=10403, base_py=8)

    # Band 1 (v < 0.46): Glazed Imperial Gold Roof Tile Ribbing (Liuliwa half-cylinders)
    roof_m = (v1 < 0.46).astype(np.float32)
    tile_wave = np.sin(u1 * np.float32(2.0 * np.pi * 44.0))
    tile_rib = np.clip(0.5 + 0.5 * tile_wave, 0.0, 1.0)
    # Horizontal overlapping bamboo-joint ceramic tile courses
    course_v = (v1 * 28.0) % 1.0
    course_lip = np.exp(-(((course_v - 0.92) / 0.05) ** 2))

    c_gold_hi  = np.array([0.78, 0.58, 0.17], dtype=np.float32)
    c_gold_val = np.array([0.46, 0.31, 0.09], dtype=np.float32)
    roof_col = c_gold_val * (1.0 - tile_rib[..., None]) + c_gold_hi * tile_rib[..., None]
    roof_col = roof_col * (0.90 + 0.16 * craq[..., None]) * (1.0 - 0.36 * course_lip[..., None])
    # Subtle moss/soot patina nestled in deep tile valleys
    moss_val = np.clip((soot - 0.50) * 1.8 * (1.0 - tile_rib), 0.0, 0.38)
    roof_col = roof_col * (1.0 - moss_val[..., None]) + np.array([0.26, 0.28, 0.16], dtype=np.float32) * moss_val[..., None]

    # Band 2 (0.46 <= v < 0.54): Imperial Gold & Jade-Blue Palace Key-Fret Cornice Trim
    trim_m = ((v1 >= 0.46) & (v1 < 0.54)).astype(np.float32)
    fret_u = (np.floor(u1 * 64.0).astype(np.int32) % 2)
    fret_v = (np.floor(v1 * 64.0).astype(np.int32) % 2)
    fret_pat = ((fret_u ^ fret_v) == 1).astype(np.float32)
    trim_col = np.where(
        (fret_pat > 0.5)[..., None],
        np.array([0.74, 0.56, 0.18], dtype=np.float32),
        np.array([0.14, 0.28, 0.34], dtype=np.float32),
    )

    # Band 3 (v >= 0.54): Deep Crimson-Vermilion Palace Lacquer & Studded Gate Masonry
    wall_m = (v1 >= 0.54).astype(np.float32)
    c_vermilion = np.array([0.55, 0.13, 0.10], dtype=np.float32)
    c_crimson   = np.array([0.42, 0.09, 0.08], dtype=np.float32)
    wall_col = c_vermilion * (0.88 + 0.18 * grain[..., None]) * (0.94 + 0.12 * craq[..., None])
    # Horizontal timber/masonry panel grooves
    panel_seams = np.exp(-(((np.minimum(np.abs(v1 - 0.54), np.minimum(np.abs(v1 - 0.77), np.abs(v1 - 0.96)))) / 0.005) ** 2))
    vert_seams = np.exp(-((((u1 * 8.0) % 1.0 - 0.5) / 0.025) ** 2))
    seam_gr = np.clip(np.maximum(panel_seams, vert_seams * 0.65), 0.0, 1.0) * wall_m
    wall_col = wall_col * (1.0 - 0.42 * seam_gr[..., None]) + c_crimson * (0.42 * seam_gr[..., None])

    # Brass imperial gate studs (Mending) in lower door zone (v in [0.60..0.90])
    stud_grid_u = (u1 * 18.0) % 1.0 - 0.5
    stud_grid_v = (v1 * 18.0) % 1.0 - 0.5
    d_stud = np.sqrt(stud_grid_u ** 2 + stud_grid_v ** 2)
    studs = np.clip(1.0 - d_stud / 0.18, 0.0, 1.0) * ((v1 >= 0.60) & (v1 <= 0.90)).astype(np.float32)
    wall_col = wall_col * (1.0 - studs[..., None]) + np.array([0.76, 0.60, 0.22], dtype=np.float32) * studs[..., None]

    # Lower courtyard dust wear near v -> 1.0
    base_dust = np.clip((soot - 0.44) * 1.4 * np.clip((v1 - 0.84) * 6.0, 0.0, 1.0), 0.0, 0.30)
    wall_col = wall_col * (1.0 - base_dust[..., None]) + np.array([0.48, 0.43, 0.36], dtype=np.float32) * base_dust[..., None]

    col = roof_col * roof_m[..., None] + trim_col * trim_m[..., None] + wall_col * wall_m[..., None]

    h_map = (
        (0.75 * tile_rib - 0.45 * course_lip) * roof_m
        + (0.38 * fret_pat + 0.18) * trim_m
        + (0.18 * grain - 0.65 * seam_gr + 0.62 * studs) * wall_m
    )
    ao = np.clip(
        0.96 - 0.28 * (1.0 - tile_rib) * roof_m - 0.24 * course_lip * roof_m - 0.40 * seam_gr - 0.12 * base_dust,
        0.28,
        1.0,
    )
    rough_roof = np.clip(0.32 + 0.12 * (1.0 - tile_rib) + 0.25 * moss_val, 0.24, 0.72)
    rough_trim = np.clip(0.38 * fret_pat + 0.54 * (1.0 - fret_pat), 0.30, 0.65)
    rough_wall = np.clip(0.46 + 0.14 * (1.0 - grain) + 0.22 * base_dust - 0.18 * studs, 0.24, 0.84)
    rough = rough_roof * roof_m + rough_trim * trim_m + rough_wall * wall_m

    metal = np.clip(
        0.18 * roof_m * tile_rib + 0.58 * trim_m * fret_pat + 0.82 * studs + 0.03 * wall_m * (1.0 - studs),
        0.02,
        0.86,
    )
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.3), c2_skins.pack_arm(ao, rough, metal)


C10_SKIN_GENERATORS = {
    "Inf_Modern_Multicam":          gen_inf_modern_multicam,
    "Inf_SpecOps_NightBlack":       gen_inf_specops_nightblack,
    "Inf_Sniper_Ghillie_Woodland":  gen_inf_sniper_ghillie_woodland,
    "Hero_Imperial_Vermilion_Gold": gen_hero_imperial_vermilion_gold,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C10_SKIN_GENERATORS.items():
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
        "status": "OK" if len(records) == len(C10_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle10_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle10_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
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
