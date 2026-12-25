import json
import os
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
MANIFEST_PATH = ROOT / "MIGRATION_MANIFEST.json"
SPEC_PATH = ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
VERIFIED_MAP_PATH = ROOT / "_Staging" / "Logs" / "verified_mesh_map.json"
VENDOR_DIR = ROOT / "_Vendor"

# Real-world target dimensions in centimeters (L x W x H) and minimum hyper-realism triangle thresholds
ARCHETYPES = {
    "mbt":               {"length": 820,  "width": 360,  "height": 250,  "min_extent_cm": 350,  "max_extent_cm": 1400, "min_triangles": 1200},
    "ifv_apc":           {"length": 670,  "width": 310,  "height": 260,  "min_extent_cm": 300,  "max_extent_cm": 1200, "min_triangles": 900},
    "artillery":         {"length": 850,  "width": 340,  "height": 300,  "min_extent_cm": 350,  "max_extent_cm": 1450, "min_triangles": 900},
    "aa_sam":            {"length": 780,  "width": 320,  "height": 340,  "min_extent_cm": 320,  "max_extent_cm": 1400, "min_triangles": 900},
    "truck_utility":     {"length": 650,  "width": 250,  "height": 270,  "min_extent_cm": 280,  "max_extent_cm": 1150, "min_triangles": 700},
    "dozer":             {"length": 560,  "width": 300,  "height": 290,  "min_extent_cm": 280,  "max_extent_cm": 1000, "min_triangles": 700},
    "helicopter":        {"length": 1500, "width": 450,  "height": 420,  "min_extent_cm": 500,  "max_extent_cm": 2400, "min_triangles": 900},
    "jet":               {"length": 1650, "width": 1150, "height": 480,  "min_extent_cm": 600,  "max_extent_cm": 2600, "min_triangles": 900},
    "drone":             {"length": 450,  "width": 700,  "height": 140,  "min_extent_cm": 150,  "max_extent_cm": 1400, "min_triangles": 400},
    "missile":           {"length": 600,  "width": 80,   "height": 80,   "min_extent_cm": 100,  "max_extent_cm": 1500, "min_triangles": 250},
    "naval":             {"length": 2400, "width": 600,  "height": 700,  "min_extent_cm": 400,  "max_extent_cm": 6000, "min_triangles": 600},
    "infantry":          {"length": 65,   "width": 75,   "height": 180,  "min_extent_cm": 120,  "max_extent_cm": 260,  "min_triangles": 500},
    "building_hq":       {"length": 1800, "width": 1600, "height": 850,  "min_extent_cm": 600,  "max_extent_cm": 3600, "min_triangles": 500},
    "building_factory":  {"length": 1700, "width": 1300, "height": 700,  "min_extent_cm": 500,  "max_extent_cm": 3400, "min_triangles": 450},
    "building_barracks": {"length": 1400, "width": 1000, "height": 550,  "min_extent_cm": 400,  "max_extent_cm": 3000, "min_triangles": 400},
    "building_radar":    {"length": 900,  "width": 900,  "height": 1100, "min_extent_cm": 350,  "max_extent_cm": 2600, "min_triangles": 400},
    "building_turret":   {"length": 500,  "width": 500,  "height": 380,  "min_extent_cm": 200,  "max_extent_cm": 1400, "min_triangles": 300},
    "building_pad":      {"length": 1600, "width": 1600, "height": 220,  "min_extent_cm": 400,  "max_extent_cm": 3500, "min_triangles": 200},
    "building_dock":     {"length": 2000, "width": 1400, "height": 650,  "min_extent_cm": 500,  "max_extent_cm": 4000, "min_triangles": 350},
    "prop_fortification":{"length": 350,  "width": 140,  "height": 140,  "min_extent_cm": 80,   "max_extent_cm": 900,  "min_triangles": 200},
    "prop_container":    {"length": 606,  "width": 244,  "height": 259,  "min_extent_cm": 200,  "max_extent_cm": 1250, "min_triangles": 150},
    "prop_foliage":      {"length": 500,  "width": 500,  "height": 900,  "min_extent_cm": 150,  "max_extent_cm": 2200, "min_triangles": 150},
    "prop_tower":        {"length": 550,  "width": 550,  "height": 1200, "min_extent_cm": 300,  "max_extent_cm": 2600, "min_triangles": 200},
    "prop_tent":         {"length": 600,  "width": 400,  "height": 300,  "min_extent_cm": 200,  "max_extent_cm": 1200, "min_triangles": 150},
    "prop_industrial":   {"length": 250,  "width": 200,  "height": 200,  "min_extent_cm": 50,   "max_extent_cm": 1600, "min_triangles": 150},
}

def classify_model(key: str) -> str:
    k = key.lower()
    if k in ("sol_m", "sol_e", "sol_w", "hero", "inf", "soldier", "sniper", "atgm"):
        return "infantry"
    if k.startswith("sol_") or "soldier" in k:
        return "infantry"
    if k in ("m_fre", "m_frg", "m_frw", "m_spb", "m_sube", "m_subm", "m_subw"):
        return "naval"
    if k == "m_g6":
        return "artillery"
    if k == "m_hilux":
        return "ifv_apc"
    if k == "m_mi8":
        return "helicopter"
    if k == "m_ozelot":
        return "aa_sam"
    if k.startswith("tree"):
        return "prop_foliage"
    if k == "watertower":
        return "prop_tower"
    if k == "tent":
        return "prop_tent"
    if any(x in k for x in ("abrams", "merkava", "t72", "t90", "t62", "t55", "leo2", "kf51", "oplot", "chall", "leclerc", "type99", "k2", "arjun", "altay", "tank", "mbt")):
        return "mbt"
    if any(x in k for x in ("brad", "bmp", "btr", "stryk", "lav", "warrior", "puma", "marder", "zbd", "humvee", "mrp", "mrap", "ifv", "apc", "scout", "cbat", "tech")):
        return "ifv_apc"
    if any(x in k for x in ("msta", "paladin", "pzh", "caesar", "grad", "himars", "mlrs", "arty", "howitz", "smerch", "tos", "scud", "katyusha")):
        return "artillery"
    if any(x in k for x in ("sam", "patriot", "s300", "s400", "pantsir", "buk", "tor", "gepard", "shilka", "tunguska", "aa", "radar_veh", "iron")):
        return "aa_sam"
    if any(x in k for x in ("jd550", "dozer", "bulldoz", "excav")):
        return "dozer"
    if any(x in k for x in ("m35", "ural", "kamaz", "truck", "harv", "supply", "oshkosh", "hemtt")):
        return "truck_utility"
    if any(x in k for x in ("apache", "ah1", "ah64", "ka52", "mi28", "mi24", "uh60", "blackhawk", "chinook", "heli", "tiger", "z10")):
        return "helicopter"
    if any(x in k for x in ("f15", "f16", "f18", "f22", "f35", "su25", "su27", "su34", "su35", "su57", "mig29", "rafale", "typhoon", "j20", "j10", "jet", "a10", "b2", "tu160")):
        return "jet"
    if any(x in k for x in ("drone", "uav", "shahed", "reaper", "predator", "tb2", "bayraktar", "orion", "lancet")):
        return "drone"
    if any(x in k for x in ("missile", "rocket", "cruise", "ballistic", "tomahawk", "iskander", "fateh")):
        return "missile"
    if any(x in k for x in ("boat", "ship", "frigate", "destroyer", "corvette", "sub", "carrier", "naval")):
        return "naval"
    if k.startswith("b_hq"):
        return "building_hq"
    if k.startswith("b_fact"):
        return "building_factory"
    if k.startswith("b_barr"):
        return "building_barracks"
    if k.startswith("b_radar") or k.startswith("b_uplink") or k.startswith("b_gen") or k.startswith("b_power"):
        return "building_radar"
    if k.startswith("b_turret") or k.startswith("b_bunker") or k.startswith("b_fort"):
        return "building_turret"
    if k.startswith("b_pad") or k.startswith("b_air"):
        return "building_pad"
    if k.startswith("b_dock") or k.startswith("b_port"):
        return "building_dock"
    if k.startswith("b_crane") or k.startswith("b_oil") or k.startswith("b_"):
        return "building_factory"
    if any(x in k for x in ("sandbag", "trench", "barricade", "fence", "wall", "wire", "hedgehog", "bunker")):
        return "prop_fortification"
    if "container" in k:
        return "prop_container"
    return "prop_industrial"

def main():
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    verified_map = {}
    if VERIFIED_MAP_PATH.exists():
        verified_map = json.loads(VERIFIED_MAP_PATH.read_text(encoding="utf-8"))

    # Add vendor_repos section pointing to C:/WW3_Build/_Vendor
    vendor_repos = []
    if VENDOR_DIR.exists():
        for p in sorted(VENDOR_DIR.iterdir()):
            if p.is_dir():
                vendor_repos.append({
                    "name": p.name,
                    "path": f"C:/WW3_Build/_Vendor/{p.name}",
                    "status": "vendored"
                })
    manifest["vendor_repos"] = vendor_repos

    models = manifest.get("models", [])
    print(f"Upgrading {len(models)} models in MIGRATION_MANIFEST.json...")
    for m in models:
        key = m["key"]
        cat = classify_model(key)
        dims = ARCHETYPES[cat]
        m["archetype"] = cat
        m["target_dimensions_cm"] = dict(dims)
        m["visual_status"] = "PENDING"
        m["asset_staging_dir"] = f"C:/WW3_Build/_AssetStaging/{key}"
        m["master_material"] = "/Game/Materials/M_WW3_MasterPBR"
        if key in verified_map and not m.get("imported_uasset"):
            m["imported_uasset"] = verified_map[key]
        print(f"  {key:20s} | {cat:18s} | {dims['length']}x{dims['width']}x{dims['height']} cm | min_tris={dims['min_triangles']} | {m.get('imported_uasset','')}")

    # Also add visual_status & target_dimensions_cm to factions summary entries if not already present
    for f in manifest.get("factions", []):
        f.setdefault("visual_status", "PENDING")

    manifest["visual_audit_summary"] = {
        "total_models": len(models),
        "pending": len(models),
        "imported": 0,
        "audit_failed": 0,
        "certified": 0,
        "master_material": "/Game/Materials/M_WW3_MasterPBR",
        "audit_sheets_dir": "C:/WW3_Build/_AuditSheets",
        "audit_failed_dir": "C:/WW3_Build/_AuditFailed",
    }
    manifest["current_phase"] = "Phase 0 Complete — _Vendor Wired & MIGRATION_MANIFEST.json Enriched with Visual Audit Schema"
    manifest["updated_at"] = datetime.now(timezone.utc).isoformat()

    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print("Wrote upgraded MIGRATION_MANIFEST.json successfully.")

if __name__ == "__main__":
    main()
