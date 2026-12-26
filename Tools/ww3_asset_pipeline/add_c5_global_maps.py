#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 5 Global Conflict & Fun Maps Expansion
=============================================================
Cleanly & idempotently adds 4 new global conflict maps to:
  1. Content/Data/ww3_spec_manifest.json  (66 -> 70 canonical maps, preserving all 66 maps & 22 factions)
  2. Content/Data/Maps/<id>_osm.json     (104 -> 108 OSM maps, full Cycle-3/4-enriched schema)
  3. C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<id>.png (4 new 512x512 topo+satellite minimaps)

4 New Maps:
  1. london_thames     — "London: Thames Crossing"    (urban,   has_water=True,  manhattan_skyscraper)
  2. tokyo_bay         — "Tokyo Bay: Harbor Defense"  (coastal, has_water=True,  taipei_tower)
  3. donbas_industrial — "Donbas: Steelworks Front"   (urban,   has_water=False, azovstal_works)
  4. red_sea_convoy    — "Red Sea: Oil Terminal"      (coastal, has_water=True,  oil_refinery_rig)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\add_c5_global_maps.py
"""

from __future__ import annotations

import hashlib
import json
import math
import random
import struct
import sys
from collections import Counter
from pathlib import Path
from typing import Any, Dict, List, Sequence, Tuple

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402

MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"
MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")


C5_MAPS: List[Dict[str, Any]] = [
    {
        "id": "london_thames",
        "name": "London: Thames Crossing",
        "theme": "urban",
        "tag": "london · thames · river bridges",
        "desc": "Central London financial towers and Thames embankments linked by fortified road bridges, docklands, and river barge crossings.",
        "status": "pending",
        "has_water": True,
        "lat": 51.5055,
        "lon": -0.0754,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "manhattan_skyscraper",
        "town_names": ["Westminster", "Canary Wharf", "Southwark", "Tower Hamlets", "Lambeth", "Greenwich"],
        "roads": [
            "Westminster Bridge Rd",
            "Tower Bridge Approach",
            "Victoria Embankment",
            "Canary Wharf Spine",
            "Blackfriars Causeway",
        ],
        "landmarks": ["One Canada Square", "Palace of Westminster", "Tower of London Bastion"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "tokyo_bay",
        "name": "Tokyo Bay: Harbor Defense",
        "theme": "coastal",
        "tag": "tokyo bay · harbor · amphibious",
        "desc": "Metropolitan Tokyo Bay maritime approaches spanning reclaimed Odaiba container terminals, coastal expressways, and naval dockyards.",
        "status": "pending",
        "has_water": True,
        "lat": 35.6267,
        "lon": 139.7765,
        "terrain_archetype": "TaiwanStrait",
        "biome": "coastal_bay",
        "hero_landmark": "taipei_tower",
        "town_names": ["Odaiba", "Minato", "Shinagawa", "Yokohama", "Yokosuka", "Chiba"],
        "roads": [
            "Rainbow Bridge Expressway",
            "Tokyo Bay Aqua-Line",
            "Wangan Coastal Hwy",
            "Shinagawa Port Ring",
            "Yokosuka Naval Causeway",
        ],
        "landmarks": ["Tokyo Bay Control Tower", "Odaiba Container Terminal", "Yokosuka Naval Bastion"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "suburb_house"],
    },
    {
        "id": "donbas_industrial",
        "name": "Donbas: Steelworks Front",
        "theme": "urban",
        "tag": "donbas · steelworks · fortified",
        "desc": "Fortified Eastern European heavy industrial corridor anchored by coking plants, slag heaps, rail yards, and contested highway overpasses.",
        "status": "pending",
        "has_water": False,
        "lat": 48.1389,
        "lon": 37.7436,
        "terrain_archetype": "FuldaGap",
        "biome": "urban_metro",
        "hero_landmark": "azovstal_works",
        "town_names": ["Avdiivka", "Pokrovsk", "Kramatorsk", "Bakhmut", "Marinka", "Toretsk"],
        "roads": [
            "H20 Donetsk-Kramatorsk Hwy",
            "E50 Pokrovsk Supply Rd",
            "T0504 Bakhmut Corridor",
            "Avdiivka Coke Plant Spur",
            "Toretsk Rail Overpass",
        ],
        "landmarks": ["Donbas Steelworks", "Avdiivka Coke Plant", "Kramatorsk Rail Depot"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["industrial_depot", "urban_midrise", "suburb_house"],
    },
    {
        "id": "red_sea_convoy",
        "name": "Red Sea: Oil Terminal",
        "theme": "coastal",
        "tag": "red sea · oil terminal · convoy",
        "desc": "Offshore Red Sea tanker corridor and coastal petrochemical loading terminals defended by desert SAM batteries and patrol piers.",
        "status": "pending",
        "has_water": True,
        "lat": 21.4858,
        "lon": 39.1925,
        "terrain_archetype": "HormuzStrait",
        "biome": "coastal_desert",
        "hero_landmark": "oil_refinery_rig",
        "town_names": ["Yanbu", "Jeddah", "Port Sudan", "Massawa", "Hodeidah", "Safaga"],
        "roads": [
            "Yanbu Terminal Causeway",
            "Jeddah Corniche Hwy",
            "Port Sudan Naval Spur",
            "Red Sea Coastal Route",
            "Safaga Tanker Pier Rd",
        ],
        "landmarks": ["Yanbu Offshore Oil Rig", "Jeddah Container Terminal", "Port Sudan Coastal Battery"],
        "landmark_meshes": ["landmark_port_crane", "landmark_mosque", "landmark_fortress"],
        "civil_meshes": ["industrial_depot", "village_villa", "urban_midrise"],
    },
]


def _seed_rng(tag: str) -> random.Random:
    h = int(hashlib.sha256(tag.encode("utf-8")).hexdigest()[:16], 16)
    return random.Random(h)


def update_manifest(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 4 Cycle 5 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C5_MAPS:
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


def build_base_osm_spec(spec: Dict[str, Any]) -> Dict[str, Any]:
    """Build Cycle-1 base OSM layout (districts, buildings, road_spines) using exact pipeline conventions."""
    mid = spec["id"]
    reg_key = f"c5_{mid}"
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


def _guarantee_c5_overpass(
    osm_spec: Dict[str, Any],
    c3_props: List[Dict[str, Any]],
    buildings: Sequence[Tuple[float, float, float]],
    existing_props: Sequence[Tuple[float, float]],
) -> None:
    """Ensure every Cycle 5 map has >= 1 highway_overpass outside bases & water."""
    if any(p["prop"] == "highway_overpass" for p in c3_props):
        return
    has_water = bool(osm_spec.get("has_water", False))
    hero_pos = osm_spec["hero_landmark_pos"]
    polylines = osm_spec["road_polylines"]
    c3_coords = [(float(p["x"]), float(p["y"])) for p in c3_props]
    arterials = [pl for pl in polylines if pl.get("class") == "arterial"] or polylines[:2]
    for pl in arterials:
        for ox, oy, oyaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=3800.0):
            if has_water and abs(ox) < 3500.0:
                continue
            if not c3_enrich._is_clear_c3(
                ox, oy, has_water, buildings, hero_pos, existing_props,
                min_bld_dist=1050.0, min_hero_dist=1400.0, min_prop_dist=380.0, min_water_x=3400.0,
            ):
                continue
            if any(math.hypot(ox - cx, oy - cy) < 2200.0 for cx, cy in c3_coords):
                continue
            c3_props.append({
                "prop": "highway_overpass",
                "mesh": c3_enrich.C3_PROP_MESH_MAP["highway_overpass"],
                "x": round(ox, 1),
                "y": round(oy, 1),
                "yaw": round(oyaw % 360.0, 1),
                "scale": 1.0,
            })
            return


def build_c5_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    """Assemble full Cycle-3/4-enriched OSM JSON with 6 curved polylines and 40-44 street_props."""
    mid = spec["id"]
    osm_spec = build_base_osm_spec(spec)

    # Cycle 2 enrichment: exact hero_landmark, hero_landmark_pos, 6 road_polylines, dense districts
    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, _seed_rng(f"c2::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, _seed_rng(f"c2::{mid}::roads"))
    assert len(polylines) == 6, f"{mid}: expected 6 road_polylines, got {len(polylines)}"

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, _seed_rng(f"c2::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, _seed_rng(f"c2::{mid}::props"))

    # Cycle 3 Street View props (suburb_fence_yard, civilian_bus, highway_overpass, and harbor_pier if has_water)
    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, _seed_rng(f"c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    _guarantee_c5_overpass(osm_spec, c3_props, buildings, existing_coords)

    # Keep total street_props strictly within [40, 44] while preserving all prop categories
    target_total = 40 + _seed_rng(f"c5::cnt::{mid}").randint(0, 4)  # 40..44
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
        need = max(0, target_base - len(keep))
        base_props = keep + remainder[:need]

    combined_props = base_props + c3_props
    while len(combined_props) > 44:
        c = Counter(p["prop"] for p in combined_props)
        removable = [i for i, p in enumerate(combined_props) if c[p["prop"]] > 3]
        if not removable:
            break
        combined_props.pop(removable[-1])

    # Top up with safe streetlamps along polylines if combined_props < 40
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


def verify_minimap_png(path: Path) -> None:
    raw = path.read_bytes()
    if not raw.startswith(b"\x89PNG\r\n\x1a\n") or raw[12:16] != b"IHDR":
        raise RuntimeError(f"Invalid PNG signature/IHDR: {path}")
    w, h, bit_depth, color_type = struct.unpack(">IIBB", raw[16:26])
    if (w, h, bit_depth, color_type) != (512, 512, 8, 2):
        raise RuntimeError(f"Unexpected minimap format in {path}: {(w, h, bit_depth, color_type)}")


def validate_c5_osm(osm_spec: Dict[str, Any]) -> None:
    mid = osm_spec["map_id"]
    b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
    if not (35 <= b_cnt <= 68):
        raise RuntimeError(f"{mid}: building_count={b_cnt} outside [35, 68]")
    for d in osm_spec["districts"]:
        if d.get("building_count") != len(d["buildings"]):
            raise RuntimeError(f"{mid}: district {d['name']} building_count mismatch")
        for b in d["buildings"]:
            bx, by = float(b["x"]), float(b["y"])
            if math.hypot(bx + 11000.0, by) < 2400.0 or math.hypot(bx - 11000.0, by) < 2400.0:
                raise RuntimeError(f"{mid}: building in HQ base ({bx}, {by})")
            if abs(by) < 750.0:
                raise RuntimeError(f"{mid}: building in main road ({bx}, {by})")
            if osm_spec["has_water"] and abs(bx) < 2450.0:
                raise RuntimeError(f"{mid}: building in water channel ({bx}, {by})")

    if len(osm_spec["road_polylines"]) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(osm_spec['road_polylines'])}")

    sp = osm_spec["street_props"]
    if not (40 <= len(sp) <= 44):
        raise RuntimeError(f"{mid}: street_props={len(sp)} outside [40, 44]")

    kinds = {p["prop"] for p in sp}
    required_c3 = {"suburb_fence_yard", "civilian_bus", "highway_overpass"}
    if osm_spec["has_water"]:
        required_c3.add("harbor_pier")
    missing_c3 = required_c3 - kinds
    if missing_c3:
        raise RuntimeError(f"{mid}: missing Cycle 3 props: {sorted(missing_c3)}")


def main() -> int:
    total_manifest_maps, added = update_manifest(MANIFEST_PATH)
    print(f"[C5 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    MINIMAPS_DIR.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C5_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    for spec in C5_MAPS:
        mid = spec["id"]
        osm_spec = build_c5_enriched_osm(spec)
        validate_c5_osm(osm_spec)

        json_path = MAPS_DIR / f"{mid}_osm.json"
        json_path.write_text(json.dumps(osm_spec, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        mm_path = MINIMAPS_DIR / f"T_Minimap_{mid}.png"
        mm_info = dem_pipe.render_minimap_512(osm_spec, fields[osm_spec["terrain_archetype"]], mm_path)
        verify_minimap_png(mm_path)

        b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
        sp_cnt = len(osm_spec["street_props"])
        c3_cnt = Counter(p["prop"] for p in osm_spec["street_props"])
        print(
            f"  [OK] {mid:22s} | arch={osm_spec['terrain_archetype']:14s} | hero={osm_spec['hero_landmark']:20s} "
            f"| blds={b_cnt} | polys={len(osm_spec['road_polylines'])} | props={sp_cnt} "
            f"(pier={c3_cnt['harbor_pier']}, ovp={c3_cnt['highway_overpass']}, fence={c3_cnt['suburb_fence_yard']}, bus={c3_cnt['civilian_bus']}) "
            f"| minimap={mm_info['bytes']:,d}B"
        )

    total_osm = len(list(MAPS_DIR.glob("*_osm.json")))
    total_mm = len(list(MINIMAPS_DIR.glob("T_Minimap_*.png")))
    print(f"[C5 Maps] Complete: manifest={total_manifest_maps} maps, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
