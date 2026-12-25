import json, re
from pathlib import Path
from datetime import datetime, timezone

ROOT = Path(r"C:\WW3_Build")
SPEC_PATH = ROOT / "_Staging" / "ww3_spec_manifest.json"
SIM_PATH = ROOT / "_BrowserSource" / "ww3sim.js"
MODELS_DIR = ROOT / "_BrowserSource" / "models"
OUT_PATH = ROOT / "MIGRATION_MANIFEST.json"

spec = json.loads(SPEC_PATH.read_text(encoding="utf-8"))
sim_txt = SIM_PATH.read_text(encoding="utf-8", errors="ignore")

# Extract PLAYABLE list
m_play = re.search(r"const\s+PLAYABLE\s*=\s*\[([^\]]+)\]", sim_txt)
playable = re.findall(r"'([A-Z0-9]+)'", m_play.group(1)) if m_play else spec["source"]["browser_playable_nations"]

# Extract Battle Maps from MAPS and BMAPS
maps_found = []
seen_maps = set()
# Match entries like: id:{name:'...', ...} or id:{hold:1,nm:'...', th:'...', tg:'...', ...}
for m in re.finditer(r"\b([a-z0-9_]{3,24}):\{(?:hold:\d+,)?(?:nm|name):'([^']+)'", sim_txt):
    mid, mname = m.group(1), m.group(2)
    # filter to likely map entries near MAPS/BMAPS
    snippet = sim_txt[m.start():m.start()+260]
    if any(k in snippet for k in ("th:'", "slots:", "sym:'", "tg:'", "ds:'")):
        if mid not in seen_maps:
            seen_maps.add(mid)
            th_m = re.search(r"th:'([^']+)'", snippet)
            tg_m = re.search(r"tg:'([^']+)'", snippet)
            ds_m = re.search(r"(?:ds|desc):'([^']+)'", snippet)
            maps_found.append({
                "id": mid,
                "name": mname,
                "theme": th_m.group(1) if th_m else "desert",
                "tag": tg_m.group(1) if tg_m else "",
                "desc": ds_m.group(1) if ds_m else "",
                "status": "pending",
            })

# Extract models list (82 glb.gz)
models = []
if MODELS_DIR.exists():
    for f in sorted(MODELS_DIR.glob("*.glb.gz")):
        clean = f.name.split(".")[0]
        models.append({
            "key": clean,
            "source_file": f.name,
            "size_bytes": f.stat().st_size,
            "imported_uasset": f"/Game/ImportedFromBrowser/Models/{clean}",
            "status": "pending",
        })

# Build faction entries (all 22 playable + EU coalition if present)
spec_by_key = {f["key"]: f for f in spec.get("factions", [])}
factions_manifest = []
for fk in playable:
    sf = spec_by_key.get(fk)
    if sf:
        factions_manifest.append({
            "key": fk,
            "name": sf["name"],
            "color": sf["color"],
            "morale_style": sf["morale_style"]["key"],
            "hero": sf.get("hero", {}).get("name", ""),
            "superweapon": sf.get("superweapon", {}).get("name", ""),
            "unit_count": len(sf.get("units", [])),
            "building_count": len(sf.get("buildings", [])),
            "upgrade_count": len(sf.get("upgrades", [])),
            "power_count": len(sf.get("general_powers", [])),
            "in_spec_manifest": True,
            "status": "pending",
        })
    else:
        # OB and KR exist in ww3sim.js NEWNAT/FACTIONS; will be synthesized in Phase 2 batch-port
        factions_manifest.append({
            "key": fk,
            "name": "Palestine Islamic Brigade" if fk == "OB" else ("South Korea" if fk == "KR" else fk),
            "color": "#3c6b3a" if fk == "OB" else "#2a6bb8",
            "morale_style": "zeal" if fk == "OB" else "pro",
            "hero": "",
            "superweapon": "",
            "unit_count": 0,
            "building_count": 0,
            "upgrade_count": 0,
            "power_count": 0,
            "in_spec_manifest": False,
            "status": "pending",
        })

manifest = {
    "schema": "ww3_ue58_migration_manifest/1",
    "updated_at": datetime.now(timezone.utc).isoformat(),
    "engine": "UE 5.8",
    "project": "C:/WW3_Build/WW3.uproject",
    "current_phase": "Phase 0",
    "migration_percent": 5,
    "modules": {
        "WW3RTSCore": {"status": "in_progress", "desc": "GameMode/State, PlayerController/Camera, Subsystems (Territory/Supply, Combat/Cover/Suppression, Morale, AI, Audio, FogOfWar)"},
        "WW3RTSUnits": {"status": "in_progress", "desc": "DataAssets/DataTables, Unit/Squad/Building actors, Cover/Dugout/Garrison, Tank Turret/Ballistics, Chaos destruction"},
        "WW3RTSUI": {"status": "in_progress", "desc": "CoH3 Tactical HUD, Render-Target Minimap with Supply Overlay, Command Card, Production Queues, Main Menu & Skirmish Setup"},
        "WW3": {"status": "done", "desc": "Entry game module binding WW3GameMode/PlayerController/HUD"}
    },
    "plugins": {
        "Tactix": {"status": "in_progress", "source": "_Staging/Vendor/Tactix"},
        "SimpleFoW": {"status": "in_progress", "source": "_Staging/Vendor/IsvulfesFogOfWarUE5/Plugins/SimpleFoW"},
        "EnhancedInput": {"status": "in_progress", "source": "Engine"},
        "Niagara": {"status": "in_progress", "source": "Engine"},
        "Metasound": {"status": "in_progress", "source": "Engine"}
    },
    "systems": {
        "camera_and_selection": {"status": "pending", "spec": "WASD pan, Q rotate, zoom pitch curve, box/double-click/Shift/Ctrl+A selection, right-click move/attack/line-drag"},
        "economy_and_production": {"status": "pending", "spec": "Funds, Power, HQ trickle, Supply Trucks, Dozer construction, per-building production queues + rally points"},
        "territory_and_supply_lines": {"status": "pending", "spec": "4 capturables (quarry/mine/plant/hosp) + oil derricks, road supply network (LG_REACH=1500), ammo refill inside supply area, craters cut supply"},
        "cover_suppression_dugout": {"status": "pending", "spec": "Tactix directional cover (none/light/heavy), suppression tiers (suppressed 0.4 / pinned 0.75), Dig In (I) dugout & building garrisoning"},
        "morale_and_leaders": {"status": "pending", "spec": "4 morale styles (Zealous NEVER routs, Pro 15%, Home 8/20%, Firepower 25%), Leader aura & abilities (Ayatollah / Dear Leader / Sub-leaders)"},
        "combat_and_ballistics": {"status": "pending", "spec": "Damage matrix (weapon vs armor), turret tracking, linetraced/arcing projectiles, splash craters, Chaos destruction"},
        "general_powers_and_superweapons": {"status": "pending", "spec": "Per-faction upgrades, General Powers, Superweapon countdown & salvo strikes"},
        "fog_of_war_and_minimap": {"status": "pending", "spec": "Threaded Fog of War + interactive tactical minimap with unit blips, camera frustum & supply lines"},
        "skirmish_ai": {"status": "pending", "spec": "Tactix InfluenceMap + Utility AI: build order, economy, supply defense, crater repair, flanking attack waves, fair Hard difficulty"},
        "ui_menus_and_hud": {"status": "pending", "spec": "Top-level Play / Multiplayer / Test Range, 22-faction picker, map picker, CoH3 tactical HUD, Command Card, unit/building portraits"},
        "assets_3d_models_batch": {"status": "pending", "spec": "Decompress & batch-import all 82 GLB models with UE cm scale, +X forward, Z up, PBR materials"},
        "audio_sfx_vo_music": {"status": "pending", "spec": "236+ native VO/SFX/Music cues wired to combat, orders, calm<->combat dynamic switching (no anthems)"},
        "coh3_visual_realism": {"status": "pending", "spec": "Lumen Lite, textured terrain + roads + cover props + craters, Niagara tracers/explosions/muzzle/smoke, 3x3 contact-sheet calibration"},
        "packaging_icon_shortcut": {"status": "pending", "spec": "Multi-res tactical WW3 .ico, Win64 BuildCookRun, Desktop WW3.lnk, 10s launch smoke test"}
    },
    "factions": factions_manifest,
    "maps": maps_found,
    "models": models,
    "blockers": []
}

OUT_PATH.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
print(f"Wrote {OUT_PATH}: {len(factions_manifest)} factions, {len(maps_found)} maps, {len(models)} models")
