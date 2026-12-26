#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 4 Global Conflict & Fun Maps Expansion
=============================================================
Cleanly & idempotently adds 6 new global conflict maps to:
  1. Content/Data/ww3_spec_manifest.json  (60 -> 66 canonical maps, preserving all 60 maps & 22 factions)
  2. Content/Data/Maps/<id>_osm.json     (98 -> 104 OSM maps, full Cycle-3-enriched schema)
  3. C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<id>.png (6 new 512x512 topo+satellite minimaps)

6 New Maps:
  1. manhattan_bridges    — "Manhattan: Five Bridges"       (urban,   has_water=True, manhattan_skyscraper)
  2. arctic_convoy        — "Arctic Convoy: Svalbard Fjord" (snow,    has_water=True, alpine_bunker_fort)
  3. kaliningrad_pocket   — "Kaliningrad: Baltic Bastion"   (temperate,has_water=True, kremlin_tower)
  4. bab_el_mandeb_strait — "Bab el-Mandeb: Red Sea Gate"   (coastal, has_water=True, suez_control_tower)
  5. seoul_han_river      — "Seoul: Han River Bridges"      (urban,   has_water=True, seoul_namsan_tower)
  6. normandy_hedgerows   — "Normandy: Bocage & Coast"      (green,   has_water=True, fulda_cathedral)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      Tools\\ww3_asset_pipeline\\add_c4_global_maps.py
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


C4_MAPS: List[Dict[str, Any]] = [
    {
        "id": "manhattan_bridges",
        "name": "Manhattan: Five Bridges",
        "theme": "urban",
        "tag": "nyc · east river · five bridges",
        "desc": "Dense Lower Manhattan and Brooklyn waterfronts linked by East River bridge approaches, skyscraper canyons, and barge piers.",
        "status": "pending",
        "has_water": True,
        "lat": 40.7081,
        "lon": -73.9978,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "manhattan_skyscraper",
        "town_names": ["DUMBO", "Lower East Side", "Chinatown", "Williamsburg", "Two Bridges", "Battery Park"],
        "roads": [
            "Manhattan Bridge Rd",
            "Brooklyn Bridge Causeway",
            "Williamsburg Bridge Approach",
            "FDR Drive",
            "Canal Street",
        ],
        "landmarks": ["One World Trade Plaza", "Manhattan Bridge Arch", "Brooklyn Navy Yard"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "arctic_convoy",
        "name": "Arctic Convoy: Svalbard Fjord",
        "theme": "snow",
        "tag": "arctic · fjord · naval strait",
        "desc": "Glacial Svalbard fjord and icy North Atlantic shipping channel flanked by coastal radar bunkers and permafrost coal ports.",
        "status": "pending",
        "has_water": True,
        "lat": 78.2232,
        "lon": 15.6267,
        "terrain_archetype": "GibraltarRock",
        "biome": "arctic_tundra",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Longyearbyen", "Barentsburg", "Ny-Alesund", "Sveagruva", "Pyramiden", "Adventdalen"],
        "roads": [
            "Adventdalen Ice Highway",
            "Isfjorden Coastal Rd",
            "Barentsburg Pier Causeway",
            "Hotellneset Airfield Spur",
            "Svalbard Ridge Route",
        ],
        "landmarks": ["Isfjorden Coastal Bunker", "Longyearbyen Ice Port", "Svalbard Seed Vault Bastion"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["industrial_depot", "suburb_house", "village_villa"],
    },
    {
        "id": "kaliningrad_pocket",
        "name": "Kaliningrad: Baltic Bastion",
        "theme": "temperate",
        "tag": "baltic · enclave · naval bastion",
        "desc": "Heavily fortified Baltic enclave split by the Pregolya lagoon channel, built for combined-arms armored breakthrough.",
        "status": "pending",
        "has_water": True,
        "lat": 54.7104,
        "lon": 20.4522,
        "terrain_archetype": "CrimeaIsthmus",
        "biome": "baltic_corridor",
        "hero_landmark": "kremlin_tower",
        "town_names": ["Baltiysk", "Svetly", "Zelenogradsk", "Chernyakhovsk", "Gusev", "Sovetsk"],
        "roads": [
            "Baltiysk Naval Highway",
            "Pregolya Canal Causeway",
            "Primorskoye Ring Rd",
            "Sovetsk Armored Corridor",
            "Moskovsky Prospekt",
        ],
        "landmarks": ["Baltiysk Citadel", "Kaliningrad Naval Yard", "Konigsberg Cathedral"],
        "landmark_meshes": ["landmark_fortress", "landmark_port_crane", "landmark_cathedral"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "bab_el_mandeb_strait",
        "name": "Bab el-Mandeb: Red Sea Gate",
        "theme": "coastal",
        "tag": "red sea · strait · choke point",
        "desc": "Strategic Red Sea maritime chokepoint flanking Perim Island, coastal anti-ship missile batteries, and desert port approaches.",
        "status": "pending",
        "has_water": True,
        "lat": 12.6500,
        "lon": 43.4200,
        "terrain_archetype": "HormuzStrait",
        "biome": "coastal_desert",
        "hero_landmark": "suez_control_tower",
        "town_names": ["Perim Island", "Mocha", "Obock", "Assab", "Dhubab", "Ras Siyyan"],
        "roads": [
            "Red Sea Coastal Hwy",
            "Perim Causeway Bridge",
            "Mocha Port Boulevard",
            "Dhubab Ridge Track",
            "Obock Naval Spur",
        ],
        "landmarks": ["Perim Strait Control Tower", "Mocha Container Pier", "Ras Siyyan Battery"],
        "landmark_meshes": ["landmark_port_crane", "landmark_mosque", "landmark_fortress"],
        "civil_meshes": ["village_villa", "industrial_depot", "urban_midrise"],
    },
    {
        "id": "seoul_han_river",
        "name": "Seoul: Han River Bridges",
        "theme": "urban",
        "tag": "han river · megacity · bridges",
        "desc": "High-density Korean capital bisected by the wide Han River, dense tower blocks, and multi-lane river crossing bridges.",
        "status": "pending",
        "has_water": True,
        "lat": 37.5285,
        "lon": 126.9330,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "seoul_namsan_tower",
        "town_names": ["Gangnam", "Yongsan", "Yeouido", "Mapo", "Itaewon", "Jamsil"],
        "roads": [
            "Olympic-daero Expressway",
            "Gangbyeonbuk-ro Hwy",
            "Mapo Bridge Causeway",
            "Hangang-daero Ave",
            "Yeouido Loop",
        ],
        "landmarks": ["Namsan Observatory", "Yeouido Financial Plaza", "Yongsan Command Bastion"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "normandy_hedgerows",
        "name": "Normandy: Bocage & Coast",
        "theme": "green",
        "tag": "bocage · coast · hedgerows",
        "desc": "Classic Normandy bocage hedgerows, stone farmsteads, and fortified coastal beaches bisected by tidal river causeways.",
        "status": "pending",
        "has_water": True,
        "lat": 49.3394,
        "lon": -0.8736,
        "terrain_archetype": "TaiwanStrait",
        "biome": "temperate_coast",
        "hero_landmark": "fulda_cathedral",
        "town_names": ["Sainte-Mere-Eglise", "Carentan", "Bayeux", "Arromanches", "Vierville", "Ouistreham"],
        "roads": [
            "N13 Cherbourg-Bayeux Hwy",
            "Carentan Causeway Rd",
            "D514 Coastal Route",
            "Saint-Lo Hedgerow Lane",
            "Ouistreham Harbor Rd",
        ],
        "landmarks": ["Bayeux Cathedral", "Arromanches Mulberry Pier", "Pointe du Hoc Bastion"],
        "landmark_meshes": ["landmark_cathedral", "landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["village_villa", "suburb_house", "industrial_depot"],
    },
]


def _seed_rng(tag: str) -> random.Random:
    h = int(hashlib.sha256(tag.encode("utf-8")).hexdigest()[:16], 16)
    return random.Random(h)


def update_manifest(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 4 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C4_MAPS:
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
    reg_key = f"c4_{mid}"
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


def _guarantee_c4_overpass(
    osm_spec: Dict[str, Any],
    c3_props: List[Dict[str, Any]],
    buildings: Sequence[Tuple[float, float, float]],
    existing_props: Sequence[Tuple[float, float]],
) -> None:
    """Ensure every Cycle 4 map (including arctic_tundra) has >= 1 highway_overpass."""
    if any(p["prop"] == "highway_overpass" for p in c3_props):
        return
    hero_pos = osm_spec["hero_landmark_pos"]
    polylines = osm_spec["road_polylines"]
    c3_coords = [(float(p["x"]), float(p["y"])) for p in c3_props]
    arterials = [pl for pl in polylines if pl.get("class") == "arterial"] or polylines[:2]
    for pl in arterials:
        for ox, oy, oyaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=3800.0):
            if abs(ox) < 3500.0:
                continue
            if not c3_enrich._is_clear_c3(
                ox, oy, True, buildings, hero_pos, existing_props,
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


def build_c4_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    """Assemble full Cycle-3-enriched OSM JSON with 6 curved polylines and 38-44 street_props."""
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

    # Cycle 3 Street View props (suburb_fence_yard, civilian_bus, harbor_pier, highway_overpass)
    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, _seed_rng(f"c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    _guarantee_c4_overpass(osm_spec, c3_props, buildings, existing_coords)

    # Keep total street_props strictly within [38, 44] while preserving all 8 prop categories
    target_total = 41 + (_seed_rng(f"c4::cnt::{mid}").randint(-2, 3))  # 39..44
    target_base = max(24, min(len(base_props), target_total - len(c3_props)))
    if len(base_props) > target_base:
        # Preserve at least 2 of each Cycle-2 category while trimming excess streetlamps/sedans evenly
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
    if len(combined_props) > 44:
        # Trim excess civilian_bus/streetlamp from tail while keeping all 8 types
        while len(combined_props) > 44:
            c = Counter(p["prop"] for p in combined_props)
            removable = [i for i, p in enumerate(combined_props) if c[p["prop"]] > 3]
            if not removable:
                break
            combined_props.pop(removable[-1])

    osm_spec["street_props"] = combined_props
    return osm_spec


def verify_minimap_png(path: Path) -> None:
    raw = path.read_bytes()
    if not raw.startswith(b"\x89PNG\r\n\x1a\n") or raw[12:16] != b"IHDR":
        raise RuntimeError(f"Invalid PNG signature/IHDR: {path}")
    w, h, bit_depth, color_type = struct.unpack(">IIBB", raw[16:26])
    if (w, h, bit_depth, color_type) != (512, 512, 8, 2):
        raise RuntimeError(f"Unexpected minimap format in {path}: {(w, h, bit_depth, color_type)}")


def validate_c4_osm(osm_spec: Dict[str, Any]) -> None:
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
    if not (38 <= len(sp) <= 44):
        raise RuntimeError(f"{mid}: street_props={len(sp)} outside [38, 44]")

    kinds = {p["prop"] for p in sp}
    required_c3 = {"suburb_fence_yard", "civilian_bus", "harbor_pier", "highway_overpass"}
    missing_c3 = required_c3 - kinds
    if missing_c3:
        raise RuntimeError(f"{mid}: missing Cycle 3 props: {sorted(missing_c3)}")


def main() -> int:
    total_manifest_maps, added = update_manifest(MANIFEST_PATH)
    print(f"[C4 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    MINIMAPS_DIR.mkdir(parents=True, exist_ok=True)

    # Sculpt only the needed real-world DEM terrain fields (cached Terrarium tiles)
    needed_arches = sorted({m["terrain_archetype"] for m in C4_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    for spec in C4_MAPS:
        mid = spec["id"]
        osm_spec = build_c4_enriched_osm(spec)
        validate_c4_osm(osm_spec)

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
    print(f"[C4 Maps] Complete: manifest={total_manifest_maps} maps, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
