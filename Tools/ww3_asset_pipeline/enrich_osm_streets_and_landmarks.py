#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 2 Living OSM Street Networks & Hero Landmarks Enricher
=============================================================================
Deterministically enriches ALL 98 real-world map JSONs in:
  Content/Data/Maps/*_osm.json

Preserves all existing fields and adds/updates:
  1. "hero_landmark"     : one of the 8 iconic hero landmark keys mapped by geography
  2. "hero_landmark_pos" : [x_uu, y_uu, yaw_deg] safely inside the primary landmark district
  3. "road_polylines"    : 5-6 smooth multi-point curved arterial & residential street polylines
  4. "street_props"      : 28-45 streetlamps, parked sedans, jersey barriers & power pylons
                           aligned tangent to road_polylines and neighborhood blocks
  5. District "building_count" & enriched residential/urban block density

Usage:
  "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\ThirdParty\\Python3\\Win64\\python.exe" ^
      Tools\\ww3_asset_pipeline\\enrich_osm_streets_and_landmarks.py
"""

from __future__ import annotations

import hashlib
import json
import math
import random
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple

REPO_ROOT = Path(__file__).resolve().parents[2]
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

HERO_LANDMARK_KEYS: Tuple[str, ...] = (
    "taipei_tower",
    "azovstal_works",
    "miraflores_locks",
    "gibraltar_bastion",
    "alcatraz_cellhouse",
    "manhattan_skyscraper",
    "fulda_cathedral",
    "minaret_dome",
)

HERO_LANDMARK_BY_MAP: Dict[str, str] = {
    # East Asia & Indo-Pacific -> taipei_tower
    "taiwan": "taipei_tower",
    "taiwan_strait": "taipei_tower",
    "south_china_sea": "taipei_tower",
    "okinawa": "taipei_tower",
    "honshu": "taipei_tower",
    "yangtze": "taipei_tower",
    "yangtze_gorges": "taipei_tower",
    "islands": "taipei_tower",
    "tokyo": "taipei_tower",
    "seoul": "taipei_tower",
    "singapore": "taipei_tower",

    # Eastern Europe / Post-Soviet Heavy Industrial -> azovstal_works
    "dnipro": "azovstal_works",
    "mariupol": "azovstal_works",
    "donbas": "azovstal_works",
    "donbas_steppe": "azovstal_works",
    "kharkiv": "azovstal_works",
    "crimea": "azovstal_works",
    "odessa": "azovstal_works",
    "kursk": "azovstal_works",
    "kaliningrad": "azovstal_works",
    "black_sea_coast": "azovstal_works",
    "caspian": "azovstal_works",
    "murmansk": "azovstal_works",
    "siberian_taiga": "azovstal_works",
    "taiga": "azovstal_works",
    "ural": "azovstal_works",
    "caucasus": "azovstal_works",

    # Strategic Canals, Locks & Shipping Chokepoints -> miraflores_locks
    "panama_canal": "miraflores_locks",
    "suez": "miraflores_locks",
    "suez_canal": "miraflores_locks",
    "bosphorus": "miraflores_locks",
    "strait_malacca": "miraflores_locks",
    "harbour": "miraflores_locks",
    "ferryquarter": "miraflores_locks",
    "nile": "miraflores_locks",

    # Coastal Straits, Sea Fortresses & Mediterranean/Arctic Bastions -> gibraltar_bastion
    "gibraltar": "gibraltar_bastion",
    "cyprus": "gibraltar_bastion",
    "crete": "gibraltar_bastion",
    "malta": "gibraltar_bastion",
    "hormuz": "gibraltar_bastion",
    "hormuzgate": "gibraltar_bastion",
    "bab_el_mandeb": "gibraltar_bastion",
    "babelmandeb": "gibraltar_bastion",
    "aegean": "gibraltar_bastion",
    "aegean_islands": "gibraltar_bastion",
    "dodecanese": "gibraltar_bastion",
    "lofoten": "gibraltar_bastion",
    "arctic": "gibraltar_bastion",

    # Island Prisons, Reefs & Fortified Pacific Rocks -> alcatraz_cellhouse
    "alcatraz_rock": "alcatraz_cellhouse",
    "guam": "alcatraz_cellhouse",
    "spratly": "alcatraz_cellhouse",
    "okinawa_rock": "alcatraz_cellhouse",
    "atoll": "alcatraz_cellhouse",
    "coral": "alcatraz_cellhouse",
    "mariana_islands": "alcatraz_cellhouse",
    "marshall_islands": "alcatraz_cellhouse",
    "caribbean": "alcatraz_cellhouse",
    "breakwater": "alcatraz_cellhouse",

    # Megacity Financial & Metropolitan Skylines -> manhattan_skyscraper
    "downtown_metro": "manhattan_skyscraper",
    "new_york": "manhattan_skyscraper",
    "london": "manhattan_skyscraper",
    "paris": "manhattan_skyscraper",
    "berlin": "manhattan_skyscraper",
    "moscow": "manhattan_skyscraper",
    "shanghai": "manhattan_skyscraper",
    "emirates": "manhattan_skyscraper",
    "sixroads": "manhattan_skyscraper",

    # European / Alpine / Fortified Mountain Fronts -> fulda_cathedral
    "fulda_gap": "fulda_cathedral",
    "suwalki_gap": "fulda_cathedral",
    "baltic": "fulda_cathedral",
    "poland": "fulda_cathedral",
    "alps": "fulda_cathedral",
    "korean_dmz": "fulda_cathedral",
    "dmz": "fulda_cathedral",
    "dmziron": "fulda_cathedral",
    "kashmir_lac": "fulda_cathedral",
    "kashmir": "fulda_cathedral",
    "carpathian": "fulda_cathedral",
    "lake_balaton": "fulda_cathedral",
    "koblenz_rhine": "fulda_cathedral",
    "rhine": "fulda_cathedral",
    "rhine_front": "fulda_cathedral",
    "fourmills": "fulda_cathedral",
    "splitridge": "fulda_cathedral",
    "indus": "fulda_cathedral",
    "punjab": "fulda_cathedral",

    # MENA & Central/SW Asia -> minaret_dome
    "strait": "minaret_dome",
    "gaza": "minaret_dome",
    "beirut": "minaret_dome",
    "damascus": "minaret_dome",
    "baghdad": "minaret_dome",
    "tehran": "minaret_dome",
    "yemen": "minaret_dome",
    "riyadh": "minaret_dome",
    "cairo": "minaret_dome",
    "sinai": "minaret_dome",
    "golan": "minaret_dome",
    "golanplateau": "minaret_dome",
    "karbala": "minaret_dome",
    "basra": "minaret_dome",
    "aden": "minaret_dome",
    "mosul": "minaret_dome",
    "aleppo": "minaret_dome",
    "anatolia": "minaret_dome",
    "bandar_abbas": "minaret_dome",
    "beqaa": "minaret_dome",
    "bushehr_port": "minaret_dome",
    "dahlak_islands": "minaret_dome",
    "empty_quarter": "minaret_dome",
    "euphrates": "minaret_dome",
    "farasan_islands": "minaret_dome",
    "gulfoil": "minaret_dome",
    "hajar_mountains": "minaret_dome",
    "hawizeh": "minaret_dome",
    "hawizeh_marshes": "minaret_dome",
    "hindu_kush": "minaret_dome",
    "hindukush": "minaret_dome",
    "khyber": "minaret_dome",
    "khyber_pass": "minaret_dome",
    "kuwait": "minaret_dome",
    "kuwait_burgan": "minaret_dome",
    "mesopotamia": "minaret_dome",
    "najd": "minaret_dome",
    "oasis": "minaret_dome",
    "persian_plateau": "minaret_dome",
    "rubalkhali": "minaret_dome",
    "sahara": "minaret_dome",
    "salang_pass": "minaret_dome",
    "sinai_mesa": "minaret_dome",
    "siwa_oasis": "minaret_dome",
    "south_lebanon": "minaret_dome",
    "southern_marshes": "minaret_dome",
    "tarbasin": "minaret_dome",
    "tihama": "minaret_dome",
    "yemen_highlands": "minaret_dome",
    "yemen_tihama": "minaret_dome",
    "zagros": "minaret_dome",
}

PROP_MESH_MAP: Dict[str, str] = {
    "streetlamp": "SM_WW3_Prop_Streetlamp",
    "parked_sedan": "SM_WW3_Prop_ParkedSedan",
    "concrete_jersey": "SM_WW3_Prop_ConcreteJersey",
    "power_pylon": "SM_WW3_Prop_PowerPylon",
}


def _seed_rng(map_id: str) -> random.Random:
    h = int(hashlib.sha256(f"c2::{map_id}".encode("utf-8")).hexdigest()[:16], 16)
    return random.Random(h)


def _dist_seg(px: float, py: float, ax: float, ay: float, bx: float, by: float) -> float:
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    vv = vx * vx + vy * vy
    if vv < 1e-6:
        return math.hypot(wx, wy)
    t = max(0.0, min(1.0, (wx * vx + wy * vy) / vv))
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def _dist_poly(px: float, py: float, pts: Sequence[Sequence[float]]) -> float:
    best = 1e9
    for i in range(len(pts) - 1):
        d = _dist_seg(px, py, pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1])
        if d < best:
            best = d
    return best


def _catmull_rom_chain(ctrl: Sequence[Tuple[float, float]], subs_per_seg: int = 3) -> List[List[float]]:
    """Smooth open Catmull-Rom curve preserving exact endpoints and smooth interior curves."""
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
    """Return evenly spaced (x, y, tangent_deg) samples along a polyline."""
    if len(pts) < 2:
        return []
    cum = [0.0]
    for i in range(len(pts) - 1):
        cum.append(cum[-1] + math.hypot(pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]))
    total = cum[-1]
    if total < step_cm * 0.5:
        return []

    samples: List[Tuple[float, float, float]] = []
    s = step_cm * 0.5
    seg_idx = 0
    while s < total - step_cm * 0.25:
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


def resolve_hero_landmark(data: Dict[str, Any]) -> str:
    mid = str(data.get("map_id", "")).lower()
    if mid in HERO_LANDMARK_BY_MAP:
        return HERO_LANDMARK_BY_MAP[mid]
    arch = str(data.get("terrain_archetype", "")).lower()
    biome = str(data.get("biome", "")).lower()
    if "taiwan" in arch:
        return "taipei_tower"
    if "dnipro" in arch or "crimea" in arch:
        return "azovstal_works"
    if "panama" in arch or "suez" in arch:
        return "miraflores_locks"
    if "gibraltar" in arch:
        return "gibraltar_bastion"
    if "fulda" in arch or "suwalki" in arch or "korean" in arch or "alpine" in arch:
        return "fulda_cathedral"
    if "urban_metro" in biome:
        return "manhattan_skyscraper"
    return "minaret_dome"


def choose_hero_landmark_pos(
    data: Dict[str, Any],
    rng: random.Random,
) -> Tuple[List[float], Dict[str, Any]]:
    """Choose [x_uu, y_uu, yaw_deg] safely inside the primary landmark district."""
    districts = data.get("districts", [])
    has_water = bool(data.get("has_water", False))
    lm_districts = [d for d in districts if d.get("kind") == "landmark"]
    if not lm_districts:
        lm_districts = districts[:1]

    # Pick northern or southern landmark district deterministically
    primary = lm_districts[0]
    dx, dy = float(primary["x"]), float(primary["y"])
    # Place inside the primary landmark district (radius 1750), offset -1080 along Y toward plaza boulevard
    # so it stays clear of existing landmark_tower at (dx, dy) and clear of road_spines!
    sign_toward_center = -1.0 if dy > 0 else 1.0
    hx = dx + rng.uniform(-160.0, 160.0)
    hy = dy + sign_toward_center * 1080.0 + rng.uniform(-60.0, 60.0)

    # Enforce strict safety invariants: outside HQ bases (±7200 and ±11000) & outside water channel |X|<900
    if has_water and abs(hx) < 2800.0:
        hx = -4800.0 if hx <= 0 else 4800.0
    if math.hypot(hx + 7200.0, hy) < 2400.0 or math.hypot(hx - 7200.0, hy) < 2400.0:
        hy = dy
    if math.hypot(hx + 11000.0, hy) < 3200.0 or math.hypot(hx - 11000.0, hy) < 3200.0:
        hy = dy

    # Face toward theater center / avenue
    yaw = math.degrees(math.atan2(-hy, -hx))
    # Snap nicely near cardinal/diagonal aesthetic angle
    yaw = round((yaw + rng.uniform(-10.0, 10.0)) % 360.0, 1)
    return [round(hx, 1), round(hy, 1), yaw], primary


def build_road_polylines(
    data: Dict[str, Any],
    hero_pos: Sequence[float],
    rng: random.Random,
) -> List[Dict[str, Any]]:
    """Build 5-6 smooth multi-point curved arterial & residential street polylines respecting water/bridge crossings."""
    has_water = bool(data.get("has_water", False))
    road_spines = data.get("road_spines", [])
    names = [r.get("name", f"Arterial Route {i+1}") for i, r in enumerate(road_spines)]
    r0 = names[0] if len(names) > 0 else "Central Arterial Highway"
    r1 = names[1] if len(names) > 1 else "Northern Bypass Boulevard"
    r2 = names[2] if len(names) > 2 else "Southern Parkway"
    r3 = names[3] if len(names) > 3 else "Westside Residential Loop"
    r4 = names[4] if len(names) > 4 else "Eastside Industrial Avenue"

    hx, hy = float(hero_pos[0]), float(hero_pos[1])
    wobble = rng.uniform(-180.0, 180.0)

    # 1. Central East-West Arterial & Bridge Corridor (straight perpendicular across X=0 bridge [-2500..2500] at y=0)
    p1_ctrl = [
        (-16200.0, 1200.0 + wobble),
        (-14600.0, 2600.0),
        (-10200.0, 1900.0),
        (-6200.0, 750.0),
        (-2800.0, 0.0),
        (0.0, 0.0),
        (2800.0, 0.0),
        (6200.0, -750.0),
        (10200.0, -1900.0),
        (14600.0, -2600.0),
        (16200.0, -1200.0 - wobble),
    ]

    # 2. Northern Districts & Hero Landmark Boulevard (crosses North Bridge at y=6900)
    p2_ctrl = [
        (-14600.0, 4600.0),
        (-10400.0, 4200.0),
        (-6800.0, 3100.0),
        (-5200.0, 5600.0),
        (hx - 250.0, hy - 520.0),
        (-2700.0, 6900.0),
        (0.0, 6900.0),
        (2700.0, 6900.0),
        (5200.0, 4600.0 + wobble * 0.5),
        (7800.0, 3100.0),
    ]

    # 3. Southern Industrial & Port Parkway (crosses South Bridge at y=-6900)
    p3_ctrl = [
        (-7800.0, -3100.0),
        (-5200.0, -4500.0 - wobble * 0.5),
        (-2700.0, -6900.0),
        (0.0, -6900.0),
        (2700.0, -6900.0),
        (4800.0, -8200.0),
        (6800.0, -4800.0),
        (9800.0, -3400.0),
        (14600.0, -4600.0),
    ]

    # 4. Westside Neighborhood Residential Street (runs down the middle of NW/SW blocks & loops to Landmark)
    p4_ctrl = [
        (-6900.0, 3100.0),
        (-5200.0, 3100.0),
        (-3600.0, 3100.0),
        (-3450.0, 5400.0),
        (-4800.0, 7200.0),
        (-6600.0, 6200.0),
        (-7100.0, 3400.0),
        (-6900.0, -2400.0),
        (-5200.0, -3100.0),
        (-3600.0, -3100.0),
    ]

    # 5. Eastside Residential & Industrial Street Loop (strictly on East Bank X >= 3400)
    p5_ctrl = [
        (3600.0, 3100.0),
        (5200.0, 3100.0),
        (6900.0, 3100.0),
        (7300.0, 900.0),
        (7300.0, -1400.0),
        (6800.0, -3100.0),
        (5200.0, -3100.0),
        (3600.0, -3100.0),
    ]

    polylines: List[Dict[str, Any]] = [
        {"name": f"{r0} Expressway",      "class": "arterial",    "width_cm": 560.0, "points": _catmull_rom_chain(p1_ctrl, 2)},
        {"name": f"{r1} Boulevard",       "class": "arterial",    "width_cm": 440.0, "points": _catmull_rom_chain(p2_ctrl, 2)},
        {"name": f"{r2} Parkway",         "class": "arterial",    "width_cm": 440.0, "points": _catmull_rom_chain(p3_ctrl, 2)},
        {"name": f"{r3} Street",          "class": "residential", "width_cm": 340.0, "points": _catmull_rom_chain(p4_ctrl, 2)},
        {"name": f"{r4} Connector",       "class": "residential", "width_cm": 340.0, "points": _catmull_rom_chain(p5_ctrl, 2)},
    ]

    # 6th polyline: Cross-town avenue on dry-land maps, or Western Outer Suburb Corniche on water maps
    if not has_water:
        p6_ctrl = [
            (-5200.0, -3100.0),
            (-2600.0, -1800.0 + wobble * 0.5),
            (0.0, 0.0),
            (2600.0, 1800.0 - wobble * 0.5),
            (5200.0, 3100.0),
        ]
        polylines.append({"name": "Cross-Theater Avenue", "class": "residential", "width_cm": 360.0, "points": _catmull_rom_chain(p6_ctrl, 3)})
    else:
        p6_ctrl = [
            (-16100.0, 4600.0),
            (-14600.0, 4600.0),
            (-13000.0, 4600.0),
            (-11600.0, 6200.0),
            (-8200.0, 7400.0),
            (-5200.0, 9400.0),
        ]
        polylines.append({"name": "Western Promenade Rd", "class": "residential", "width_cm": 340.0, "points": _catmull_rom_chain(p6_ctrl, 2)})

    # Snap bridge crossing points strictly onto dry-bridge corridors on water maps so no point dips into open water
    if has_water:
        for pl in polylines:
            pts = pl["points"]
            for i in range(len(pts)):
                px, py = pts[i]
                if abs(px) < 2550.0:
                    # Snap Y to nearest valid bridge deck (0, +6900, -6900)
                    nearest_y = min((0.0, 6900.0, -6900.0), key=lambda by: abs(py - by))
                    pts[i][1] = nearest_y

    return polylines


def _is_clear_pos(
    x: float,
    y: float,
    has_water: bool,
    buildings: Sequence[Tuple[float, float, float]],
    hero_pos: Sequence[float],
    min_bld_dist: float = 620.0,
    min_hero_dist: float = 1350.0,
    allow_bases: bool = False,
) -> bool:
    if abs(x) > 19000.0 or abs(y) > 14800.0:
        return False
    if has_water and abs(x) < 2720.0:
        return False
    if not allow_bases:
        if math.hypot(x + 11000.0, y) < 2800.0 or math.hypot(x - 11000.0, y) < 2800.0:
            return False
        if math.hypot(x + 7200.0, y) < 1150.0 or math.hypot(x - 7200.0, y) < 1150.0:
            return False
    if math.hypot(x - hero_pos[0], y - hero_pos[1]) < min_hero_dist:
        return False
    for bx, by, bsc in buildings:
        if math.hypot(x - bx, y - by) < max(min_bld_dist, bsc * 0.56):
            return False
    return True


def enrich_district_density(
    data: Dict[str, Any],
    hero_pos: Sequence[float],
    polylines: Sequence[Dict[str, Any]],
    rng: random.Random,
) -> None:
    """Smoothly increase suburban/urban district building_count & infill lots while preserving existing buildings."""
    has_water = bool(data.get("has_water", False))
    road_spines = data.get("road_spines", [])
    districts = data.get("districts", [])

    # Collect all existing building footprints across all districts
    placed: List[Tuple[float, float, float]] = []
    for d in districts:
        for b in d.get("buildings", []):
            placed.append((float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0))))

    for d in districts:
        kind = str(d.get("kind", "suburb")).lower()
        blds = d.get("buildings", [])
        dx, dy = float(d["x"]), float(d["y"])

        if kind in ("suburb", "urban", "village"):
            target = 10 if kind in ("suburb", "urban") else 8
            # Candidate dense street-block offsets lining north/south residential sides (clear of y=dy street centerline!)
            if kind == "urban":
                mesh_pool = ("urban_midrise", "suburb_house")
                scale_lo, scale_hi = 940.0, 1140.0
            elif kind == "suburb":
                mesh_pool = ("suburb_house",)
                scale_lo, scale_hi = 830.0, 960.0
            else:
                mesh_pool = ("village_villa", "suburb_house")
                scale_lo, scale_hi = 860.0, 1000.0

            candidates = [
                (-1480.0, -1340.0), (-500.0, -1340.0), (500.0, -1340.0), (1480.0, -1340.0),
                (-1480.0,  1340.0), (-500.0,  1340.0), (500.0,  1340.0), (1480.0,  1340.0),
                (-720.0,  -680.0),  (720.0,  -680.0),  (-720.0,  680.0), (720.0,   680.0),
                (-1920.0, -680.0),  (1920.0, -680.0),  (-1920.0, 680.0), (1920.0,  680.0),
            ]
            rng.shuffle(candidates)
            for ox, oy in candidates:
                if len(blds) >= target:
                    break
                wx = dx + ox + rng.uniform(-45.0, 45.0)
                wy = dy + oy + rng.uniform(-45.0, 45.0)
                sc = rng.uniform(scale_lo, scale_hi)
                if not _is_clear_pos(wx, wy, has_water, placed, hero_pos, min_bld_dist=760.0, min_hero_dist=1450.0):
                    continue
                if abs(wy) < 980.0:
                    continue
                # Keep clear of road spines and arterial polylines
                if any(_dist_poly(wx, wy, rs["points"]) < (rs.get("width_cm", 420.0) * 0.5 + sc * 0.45 + 120.0) for rs in road_spines):
                    continue
                if any(_dist_poly(wx, wy, pl["points"]) < (pl.get("width_cm", 360.0) * 0.5 + sc * 0.42 + 90.0) for pl in polylines):
                    continue

                mkey = mesh_pool[len(blds) % len(mesh_pool)]
                # Face toward the district street centerline (y = dy)
                yaw = 90.0 if oy < 0 else 270.0
                if abs(ox) > 1700.0:
                    yaw = rng.choice([0.0, 90.0, 180.0, 270.0])
                blds.append({
                    "mesh": mkey,
                    "x": round(wx, 1),
                    "y": round(wy, 1),
                    "yaw": float(yaw),
                    "scale_cm": round(sc, 1),
                })
                placed.append((wx, wy, sc))

        d["buildings"] = blds
        d["building_count"] = len(blds)


def build_street_props(
    data: Dict[str, Any],
    hero_pos: Sequence[float],
    polylines: Sequence[Dict[str, Any]],
    rng: random.Random,
) -> List[Dict[str, Any]]:
    """Generate 28-45 realistically placed streetlamps, parked sedans, jersey barriers & power pylons."""
    has_water = bool(data.get("has_water", False))
    buildings: List[Tuple[float, float, float]] = []
    for d in data.get("districts", []):
        for b in d.get("buildings", []):
            buildings.append((float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0))))

    props: List[Dict[str, Any]] = []
    prop_coords: List[Tuple[float, float]] = []

    def try_add(prop_kind: str, x: float, y: float, yaw: float, min_sep: float = 380.0) -> bool:
        if not _is_clear_pos(x, y, has_water, buildings, hero_pos, min_bld_dist=540.0, min_hero_dist=1150.0):
            return False
        for px, py in prop_coords:
            if math.hypot(x - px, y - py) < min_sep:
                return False
        props.append({
            "prop": prop_kind,
            "mesh": PROP_MESH_MAP[prop_kind],
            "x": round(x, 1),
            "y": round(y, 1),
            "yaw": round(yaw % 360.0, 1),
            "scale": 1.0,
        })
        prop_coords.append((x, y))
        return True

    # 1. Streetlamps along arterial & residential polylines (target ~15-17)
    lamp_target = rng.randint(15, 17)
    for pl_idx, pl in enumerate(polylines):
        if len([p for p in props if p["prop"] == "streetlamp"]) >= lamp_target:
            break
        w_half = float(pl.get("width_cm", 400.0)) * 0.5 + 145.0
        samples = _sample_polyline_with_tangents(pl["points"], step_cm=2550.0)
        for s_idx, (sx, sy, yaw) in enumerate(samples):
            if len([p for p in props if p["prop"] == "streetlamp"]) >= lamp_target:
                break
            side = 1.0 if (s_idx + pl_idx) % 2 == 0 else -1.0
            nx = -math.sin(math.radians(yaw)) * side
            ny =  math.cos(math.radians(yaw)) * side
            # Arm extends along local +Y in SM_WW3_Prop_Streetlamp, so orient yaw inward toward road centerline
            lamp_yaw = math.degrees(math.atan2(-ny, -nx)) - 90.0
            try_add("streetlamp", sx + nx * w_half, sy + ny * w_half, lamp_yaw, min_sep=650.0)

    # 2. Parked civilian sedans along residential streets & neighborhood edges (target ~7-9)
    sedan_target = rng.randint(7, 9)
    res_lines = [pl for pl in polylines if pl.get("class") == "residential"] + polylines[:2]
    for pl_idx, pl in enumerate(res_lines):
        if len([p for p in props if p["prop"] == "parked_sedan"]) >= sedan_target:
            break
        w_half = float(pl.get("width_cm", 340.0)) * 0.5 + 115.0
        samples = _sample_polyline_with_tangents(pl["points"], step_cm=2250.0)
        for s_idx, (sx, sy, yaw) in enumerate(samples):
            if len([p for p in props if p["prop"] == "parked_sedan"]) >= sedan_target:
                break
            if (s_idx + pl_idx) % 2 == 0:
                continue
            side = 1.0 if (s_idx % 4 < 2) else -1.0
            nx = -math.sin(math.radians(yaw)) * side
            ny =  math.cos(math.radians(yaw)) * side
            car_yaw = yaw if side > 0 else (yaw + 180.0)
            try_add("parked_sedan", sx + nx * w_half, sy + ny * w_half, car_yaw, min_sep=520.0)

    # 3. Concrete Jersey Barriers near bridge approaches, intersections & hero landmark perimeter (target ~5-7)
    jersey_candidates = [
        (-3150.0,  390.0, 0.0),   (-3150.0, -390.0, 0.0),
        ( 3150.0,  390.0, 180.0), ( 3150.0, -390.0, 180.0),
        (-3200.0, 6540.0, 0.0),   ( 3200.0, 6540.0, 180.0),
        (-3200.0, -6540.0, 0.0),  ( 3200.0, -6540.0, 180.0),
        (hero_pos[0] - 1350.0, hero_pos[1] - 450.0, 90.0),
        (hero_pos[0] + 1350.0, hero_pos[1] - 450.0, 90.0),
    ]
    rng.shuffle(jersey_candidates)
    jersey_target = rng.randint(5, 7)
    for jx, jy, jyaw in jersey_candidates:
        if len([p for p in props if p["prop"] == "concrete_jersey"]) >= jersey_target:
            break
        try_add("concrete_jersey", jx, jy, jyaw, min_sep=420.0)

    # 4. High-voltage Power Pylons along outer arterial powerline corridors (target ~5-6)
    pylon_target = rng.randint(5, 6)
    for pl in polylines[:3]:
        if len([p for p in props if p["prop"] == "power_pylon"]) >= pylon_target:
            break
        samples = _sample_polyline_with_tangents(pl["points"], step_cm=4800.0)
        for sx, sy, yaw in samples:
            if len([p for p in props if p["prop"] == "power_pylon"]) >= pylon_target:
                break
            nx = -math.sin(math.radians(yaw))
            ny =  math.cos(math.radians(yaw))
            try_add("power_pylon", sx + nx * 920.0, sy + ny * 920.0, yaw, min_sep=1800.0)

    # Guarantee total count strictly within [28, 45]
    if len(props) < 28:
        for pl in polylines:
            samples = _sample_polyline_with_tangents(pl["points"], step_cm=1600.0)
            for s_idx, (sx, sy, yaw) in enumerate(samples):
                if len(props) >= 30:
                    break
                side = 1.0 if s_idx % 2 == 0 else -1.0
                nx = -math.sin(math.radians(yaw)) * side
                ny =  math.cos(math.radians(yaw)) * side
                lamp_yaw = math.degrees(math.atan2(-ny, -nx)) - 90.0
                try_add("streetlamp", sx + nx * 360.0, sy + ny * 360.0, lamp_yaw, min_sep=480.0)
    if len(props) > 45:
        props = props[:45]

    return props


def enrich_map_file(path: Path) -> Dict[str, Any]:
    data = json.loads(path.read_text(encoding="utf-8"))
    mid = str(data["map_id"])

    hero_key = resolve_hero_landmark(data)
    hero_pos, _ = choose_hero_landmark_pos(data, _seed_rng(f"{mid}::hero"))
    polylines = build_road_polylines(data, hero_pos, _seed_rng(f"{mid}::roads"))
    enrich_district_density(data, hero_pos, polylines, _seed_rng(f"{mid}::dense"))
    street_props = build_street_props(data, hero_pos, polylines, _seed_rng(f"{mid}::props"))

    # Preserve all existing fields; add/update Cycle 2 fields cleanly
    data["hero_landmark"] = hero_key
    data["hero_landmark_pos"] = hero_pos
    data["road_polylines"] = polylines
    data["street_props"] = street_props

    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    return {
        "map_id": mid,
        "hero_landmark": hero_key,
        "hero_landmark_pos": hero_pos,
        "road_polylines": len(polylines),
        "street_props": len(street_props),
        "total_buildings": sum(int(d.get("building_count", len(d.get("buildings", [])))) for d in data.get("districts", [])),
    }


def main() -> int:
    files = sorted(MAPS_DIR.glob("*_osm.json"))
    if not files:
        raise RuntimeError(f"No *_osm.json files found in {MAPS_DIR}")

    results: List[Dict[str, Any]] = []
    landmark_counts: Dict[str, int] = {k: 0 for k in HERO_LANDMARK_KEYS}
    violations: List[str] = []

    for f in files:
        info = enrich_map_file(f)
        results.append(info)
        landmark_counts[info["hero_landmark"]] += 1

        # Strict validation
        raw = json.loads(f.read_text(encoding="utf-8"))
        hx, hy, _ = raw["hero_landmark_pos"]
        if raw.get("has_water") and abs(hx) < 900.0:
            violations.append(f"{info['map_id']}: hero_landmark in water channel x={hx}")
        if math.hypot(hx + 7200.0, hy) < 1800.0 or math.hypot(hx - 7200.0, hy) < 1800.0:
            violations.append(f"{info['map_id']}: hero_landmark near 7200 base ({hx},{hy})")
        if not (4 <= len(raw["road_polylines"]) <= 6):
            violations.append(f"{info['map_id']}: road_polylines={len(raw['road_polylines'])}")
        if not (28 <= len(raw["street_props"]) <= 45):
            violations.append(f"{info['map_id']}: street_props={len(raw['street_props'])}")
        for d in raw["districts"]:
            if "building_count" not in d or d["building_count"] != len(d["buildings"]):
                violations.append(f"{info['map_id']}: district {d['name']} building_count mismatch")

    if violations:
        raise RuntimeError(f"Validation failed ({len(violations)} issues): {violations[:10]}")

    prop_counts = [r["street_props"] for r in results]
    poly_counts = [r["road_polylines"] for r in results]
    bld_counts = [r["total_buildings"] for r in results]
    print(f"[WW3 Cycle2 OSM] Enriched {len(results)} maps cleanly!")
    print(f"  Hero landmark distribution: {landmark_counts}")
    print(f"  road_polylines/map: min={min(poly_counts)}, max={max(poly_counts)}")
    print(f"  street_props/map:   min={min(prop_counts)}, max={max(prop_counts)}")
    print(f"  buildings/map:      min={min(bld_counts)}, max={max(bld_counts)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
