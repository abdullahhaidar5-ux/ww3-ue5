#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 3 Iconic Hero Landmarks & Google Street View Props Enricher
================================================================================
Deterministically & idempotently enriches ALL 98 real-world map JSONs in:
  Content/Data/Maps/*_osm.json

Updates:
  1. "hero_landmark" : assigns the 6 new Cycle 3 Hero Landmarks across their
                       signature global conflict theaters while preserving existing
                       Cycle 2 landmarks on their ideal regions.
  2. "street_props"  : preserves existing Cycle 2 props (streetlamp, parked_sedan,
                       concrete_jersey, power_pylon) and idempotently adds 10-16
                       Cycle 3 Street View props per map:
                         - "suburb_fence_yard" (next to residential/suburb/village districts)
                         - "civilian_bus"      (aligned along arterial roads)
                         - "highway_overpass"  (1-2 per urban/plains/corridor map outside bases)
                         - "harbor_pier"       (2-3 along shorelines on coastal/water maps)

Usage:
  "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\ThirdParty\\Python3\\Win64\\python.exe" ^
      Tools\\ww3_asset_pipeline\\enrich_c3_osm_streetview.py
"""

from __future__ import annotations

import hashlib
import json
import math
import random
from collections import Counter
from pathlib import Path
from typing import Any, Dict, List, Sequence, Tuple

REPO_ROOT = Path(__file__).resolve().parents[2]
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

C3_HERO_OVERRIDES: Dict[str, str] = {
    # Korean Peninsula / DMZ -> seoul_namsan_tower
    "korean_dmz": "seoul_namsan_tower",
    "dmz": "seoul_namsan_tower",
    "dmziron": "seoul_namsan_tower",
    "seoul": "seoul_namsan_tower",
    "pyongyang": "seoul_namsan_tower",

    # Persian Gulf / Oil & Strait Chokepoints -> oil_refinery_rig
    "strait": "oil_refinery_rig",
    "hormuz": "oil_refinery_rig",
    "hormuzgate": "oil_refinery_rig",
    "bandar_abbas": "oil_refinery_rig",
    "bushehr_port": "oil_refinery_rig",
    "gulfoil": "oil_refinery_rig",
    "kuwait": "oil_refinery_rig",
    "kuwait_burgan": "oil_refinery_rig",
    "basra": "oil_refinery_rig",

    # Suez / Red Sea Maritime Corridors -> suez_control_tower
    "suez": "suez_control_tower",
    "suez_canal": "suez_control_tower",
    "red_sea": "suez_control_tower",
    "aden": "suez_control_tower",
    "babelmandeb": "suez_control_tower",
    "bab_el_mandeb": "suez_control_tower",
    "port_said": "suez_control_tower",
    "dahlak_islands": "suez_control_tower",
    "farasan_islands": "suez_control_tower",

    # High-Altitude Mountain & Fortified Passes -> alpine_bunker_fort
    "kashmir_lac": "alpine_bunker_fort",
    "kashmir": "alpine_bunker_fort",
    "hindu_kush": "alpine_bunker_fort",
    "hindukush": "alpine_bunker_fort",
    "khyber": "alpine_bunker_fort",
    "khyber_pass": "alpine_bunker_fort",
    "salang": "alpine_bunker_fort",
    "salang_pass": "alpine_bunker_fort",
    "caucasus": "alpine_bunker_fort",
    "alps": "alpine_bunker_fort",
    "hajar_mountains": "alpine_bunker_fort",
    "golan": "alpine_bunker_fort",
    "golanplateau": "alpine_bunker_fort",

    # San Francisco Bay / US Pacific Coast -> golden_gate_pylon
    "alcatraz_rock": "golden_gate_pylon",
    "san_francisco": "golden_gate_pylon",
    "pacific_coast": "golden_gate_pylon",
    "guam": "golden_gate_pylon",

    # Russian / Eastern European Fortified Fronts -> kremlin_tower
    "moscow": "kremlin_tower",
    "kursk": "kremlin_tower",
    "kaliningrad": "kremlin_tower",
    "belarus": "kremlin_tower",
    "murmansk": "kremlin_tower",
    "ural": "kremlin_tower",
}

C3_PROP_KEYS: Tuple[str, ...] = (
    "suburb_fence_yard",
    "civilian_bus",
    "highway_overpass",
    "harbor_pier",
)

C3_PROP_MESH_MAP: Dict[str, str] = {
    "suburb_fence_yard": "SM_WW3_Prop_SuburbFenceYard",
    "civilian_bus":      "SM_WW3_Prop_CivilianBusTruck",
    "highway_overpass":  "SM_WW3_Prop_HighwayOverpass",
    "harbor_pier":       "SM_WW3_Prop_HarborPier",
}


def _seed_rng(map_id: str) -> random.Random:
    h = int(hashlib.sha256(f"c3::{map_id}".encode("utf-8")).hexdigest()[:16], 16)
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
    s = step_cm * 0.65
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


def _is_clear_c3(
    x: float,
    y: float,
    has_water: bool,
    buildings: Sequence[Tuple[float, float, float]],
    hero_pos: Sequence[float],
    existing_props: Sequence[Tuple[float, float]],
    min_bld_dist: float = 820.0,
    min_hero_dist: float = 1400.0,
    min_prop_dist: float = 520.0,
    min_water_x: float = 2400.0,
) -> bool:
    if abs(x) > 18600.0 or abs(y) > 14200.0:
        return False
    if has_water and abs(x) < min_water_x:
        return False
    # Keep clear of primary & secondary HQ bases (±11000, ±7200)
    if math.hypot(x + 11000.0, y) < 2800.0 or math.hypot(x - 11000.0, y) < 2800.0:
        return False
    if math.hypot(x + 7200.0, y) < 1600.0 or math.hypot(x - 7200.0, y) < 1600.0:
        return False
    if math.hypot(x - hero_pos[0], y - hero_pos[1]) < min_hero_dist:
        return False
    for bx, by, bsc in buildings:
        if math.hypot(x - bx, y - by) < max(min_bld_dist, bsc * 0.62):
            return False
    for px, py in existing_props:
        if math.hypot(x - px, y - py) < min_prop_dist:
            return False
    return True


def _is_urban_or_plains(data: Dict[str, Any]) -> bool:
    biome = str(data.get("biome", "")).lower()
    if any(k in biome for k in ("urban", "plains", "river", "corridor", "forest", "lake", "steppe", "coast", "harbor", "canal", "bay", "oilfield", "desert", "marsh")):
        return True
    return False


def build_c3_street_props(data: Dict[str, Any], rng: random.Random) -> List[Dict[str, Any]]:
    """Build 10-16 deterministic Cycle 3 Street View props respecting buildings, roads, bases & shorelines."""
    has_water = bool(data.get("has_water", False))
    hero_pos = data.get("hero_landmark_pos", [0.0, 0.0, 0.0])
    polylines = data.get("road_polylines", [])
    road_spines = data.get("road_spines", [])
    districts = data.get("districts", [])

    buildings: List[Tuple[float, float, float]] = []
    for d in districts:
        for b in d.get("buildings", []):
            buildings.append((float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0))))

    existing_props: List[Tuple[float, float]] = [
        (float(p["x"]), float(p["y"]))
        for p in data.get("street_props", [])
        if str(p.get("prop", "")) not in C3_PROP_KEYS
    ]

    c3_props: List[Dict[str, Any]] = []
    c3_coords: List[Tuple[float, float]] = []

    def try_add(
        prop_kind: str,
        x: float,
        y: float,
        yaw: float,
        min_bld_dist: float = 820.0,
        min_prop_dist: float = 550.0,
        min_c3_sep: float = 900.0,
        min_water_x: float = 2400.0,
    ) -> bool:
        if not _is_clear_c3(
            x, y, has_water, buildings, hero_pos, existing_props,
            min_bld_dist=min_bld_dist, min_hero_dist=1400.0,
            min_prop_dist=min_prop_dist, min_water_x=min_water_x,
        ):
            return False
        for cx, cy in c3_coords:
            if math.hypot(x - cx, y - cy) < min_c3_sep:
                return False
        c3_props.append({
            "prop": prop_kind,
            "mesh": C3_PROP_MESH_MAP[prop_kind],
            "x": round(x, 1),
            "y": round(y, 1),
            "yaw": round(yaw % 360.0, 1),
            "scale": 1.0,
        })
        c3_coords.append((x, y))
        return True

    # 1. Harbor Piers (2-3 along shorelines on coastal/water maps, clear of bridges at Y=0, +6900, -6900)
    if has_water:
        pier_target = rng.randint(2, 3)
        pier_candidates = [
            (-2540.0,  2200.0,   0.0),
            ( 2540.0, -2200.0, 180.0),
            (-2540.0, -4200.0,   0.0),
            ( 2540.0,  4200.0, 180.0),
            (-2540.0,  9100.0,   0.0),
            ( 2540.0, -9100.0, 180.0),
        ]
        rng.shuffle(pier_candidates)
        for px, py, pyaw in pier_candidates:
            if len([p for p in c3_props if p["prop"] == "harbor_pier"]) >= pier_target:
                break
            # Ensure well clear of bridge approaches
            if any(abs(py - by) < 1300.0 for by in (0.0, 6900.0, -6900.0)):
                continue
            try_add("harbor_pier", px, py, pyaw, min_bld_dist=950.0, min_prop_dist=420.0, min_c3_sep=1800.0, min_water_x=2320.0)

    # 2. Highway Overpasses (1-2 per urban/plains/corridor map along arterial corridors outside bases)
    if _is_urban_or_plains(data):
        overpass_target = rng.randint(1, 2)
        arterials = [pl for pl in polylines if pl.get("class") == "arterial"] or polylines[:2]
        overpass_cands: List[Tuple[float, float, float]] = []
        for pl in arterials:
            for sx, sy, yaw in _sample_polyline_with_tangents(pl.get("points", []), step_cm=4200.0):
                overpass_cands.append((sx, sy, yaw))
        rng.shuffle(overpass_cands)
        for ox, oy, oyaw in overpass_cands:
            if len([p for p in c3_props if p["prop"] == "highway_overpass"]) >= overpass_target:
                break
            if has_water and abs(ox) < 3500.0:
                continue
            try_add("highway_overpass", ox, oy, oyaw, min_bld_dist=1150.0, min_prop_dist=380.0, min_c3_sep=2800.0, min_water_x=3400.0)

    # 3. Suburb Fence Yards (next to residential / suburb / village districts, target 4-6)
    res_districts = [d for d in districts if str(d.get("kind", "")).lower() in ("suburb", "village", "urban")]
    if not res_districts:
        res_districts = districts[:3]
    fence_target = rng.randint(4, 6)
    fence_offsets = [
        (-1950.0, -1350.0, 90.0), ( 1950.0, -1350.0, 90.0),
        (-1950.0,  1350.0, 270.0), ( 1950.0,  1350.0, 270.0),
        (-1100.0, -1720.0, 90.0), ( 1100.0, -1720.0, 90.0),
        (-1100.0,  1720.0, 270.0), ( 1100.0,  1720.0, 270.0),
        ( 0.0,    -1780.0, 90.0), ( 0.0,     1780.0, 270.0),
    ]
    for d in res_districts:
        dx, dy = float(d["x"]), float(d["y"])
        offs = list(fence_offsets)
        rng.shuffle(offs)
        for ox, oy, fyaw in offs:
            if len([p for p in c3_props if p["prop"] == "suburb_fence_yard"]) >= fence_target:
                break
            fx = dx + ox + rng.uniform(-90.0, 90.0)
            fy = dy + oy + rng.uniform(-90.0, 90.0)
            if any(_dist_poly(fx, fy, rs.get("points", [])) < 700.0 for rs in road_spines):
                continue
            if any(_dist_poly(fx, fy, pl.get("points", [])) < 620.0 for pl in polylines):
                continue
            try_add("suburb_fence_yard", fx, fy, fyaw, min_bld_dist=960.0, min_prop_dist=520.0, min_c3_sep=1150.0, min_water_x=2750.0)

    # 4. Civilian Transit Buses / Delivery Trucks (aligned along arterial roads, fill up to 10-16 total)
    bus_target = rng.randint(4, 5)
    arterials = [pl for pl in polylines if pl.get("class") == "arterial"] + polylines
    for pl_idx, pl in enumerate(arterials):
        if len([p for p in c3_props if p["prop"] == "civilian_bus"]) >= bus_target and len(c3_props) >= 12:
            break
        w_half = float(pl.get("width_cm", 440.0)) * 0.5 + 140.0
        for s_idx, (sx, sy, yaw) in enumerate(_sample_polyline_with_tangents(pl.get("points", []), step_cm=2850.0)):
            if len([p for p in c3_props if p["prop"] == "civilian_bus"]) >= bus_target and len(c3_props) >= 12:
                break
            if len(c3_props) >= 16:
                break
            side = 1.0 if (s_idx + pl_idx) % 2 == 0 else -1.0
            nx = -math.sin(math.radians(yaw)) * side
            ny =  math.cos(math.radians(yaw)) * side
            bus_yaw = yaw if side > 0 else (yaw + 180.0)
            try_add("civilian_bus", sx + nx * w_half, sy + ny * w_half, bus_yaw,
                    min_bld_dist=720.0, min_prop_dist=420.0, min_c3_sep=950.0, min_water_x=2780.0)

    # Guarantee total Cycle 3 props strictly within [10, 16]
    if len(c3_props) < 10:
        for pl in polylines:
            for s_idx, (sx, sy, yaw) in enumerate(_sample_polyline_with_tangents(pl.get("points", []), step_cm=1650.0)):
                if len(c3_props) >= 12:
                    break
                side = 1.0 if s_idx % 2 == 0 else -1.0
                nx = -math.sin(math.radians(yaw)) * side
                ny =  math.cos(math.radians(yaw)) * side
                bus_yaw = yaw if side > 0 else (yaw + 180.0)
                try_add("civilian_bus", sx + nx * 330.0, sy + ny * 330.0, bus_yaw,
                        min_bld_dist=640.0, min_prop_dist=320.0, min_c3_sep=750.0, min_water_x=2750.0)
    if len(c3_props) < 10:
        # Fallback residential fence yard slots
        for d in districts:
            if len(c3_props) >= 11:
                break
            dx, dy = float(d["x"]), float(d["y"])
            for ox, oy, fyaw in ((-2300.0, 0.0, 0.0), (2300.0, 0.0, 180.0), (0.0, -2100.0, 90.0), (0.0, 2100.0, 270.0)):
                if len(c3_props) >= 11:
                    break
                try_add("suburb_fence_yard", dx + ox, dy + oy, fyaw,
                        min_bld_dist=760.0, min_prop_dist=320.0, min_c3_sep=850.0, min_water_x=2750.0)

    if len(c3_props) > 16:
        c3_props = c3_props[:16]
    return c3_props


def enrich_map_file(path: Path) -> Dict[str, Any]:
    data = json.loads(path.read_text(encoding="utf-8"))
    mid = str(data["map_id"]).lower()

    if mid in C3_HERO_OVERRIDES:
        data["hero_landmark"] = C3_HERO_OVERRIDES[mid]

    # Idempotent: strip any prior Cycle 3 props before regenerating
    base_props = [
        p for p in data.get("street_props", [])
        if str(p.get("prop", "")) not in C3_PROP_KEYS
    ]
    c3_props = build_c3_street_props(data, _seed_rng(mid))
    data["street_props"] = base_props + c3_props

    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

    return {
        "map_id": mid,
        "has_water": bool(data.get("has_water", False)),
        "hero_landmark": data.get("hero_landmark", ""),
        "c3_props_added": len(c3_props),
        "c3_breakdown": Counter(p["prop"] for p in c3_props),
        "total_street_props": len(data["street_props"]),
    }


def main() -> int:
    files = sorted(MAPS_DIR.glob("*_osm.json"))
    if len(files) != 98:
        raise RuntimeError(f"Expected 98 *_osm.json files in {MAPS_DIR}, found {len(files)}")

    landmark_counts: Counter[str] = Counter()
    c3_prop_totals: Counter[str] = Counter()
    violations: List[str] = []

    for f in files:
        info = enrich_map_file(f)
        landmark_counts[info["hero_landmark"]] += 1
        c3_prop_totals.update(info["c3_breakdown"])

        if not (10 <= info["c3_props_added"] <= 16):
            violations.append(f"{info['map_id']}: c3_props_added={info['c3_props_added']} (expected 10..16)")
        if info["has_water"] and info["c3_breakdown"].get("harbor_pier", 0) < 2:
            violations.append(f"{info['map_id']}: water map has only {info['c3_breakdown'].get('harbor_pier', 0)} harbor_piers")

    if violations:
        print("VIOLATIONS:")
        for v in violations:
            print(" -", v)
        return 1

    print(f"[WW3 Cycle3 OSM] Successfully enriched {len(files)} maps.")
    print("  Hero Landmark distribution:")
    for k, v in sorted(landmark_counts.items()):
        print(f"    {k:24s}: {v}")
    print("  Cycle 3 Street Props added across all 98 maps:")
    for k, v in sorted(c3_prop_totals.items()):
        print(f"    {k:24s}: {v}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
