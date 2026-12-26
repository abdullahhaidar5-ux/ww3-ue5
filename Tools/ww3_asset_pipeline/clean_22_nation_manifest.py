#!/usr/bin/env python3
"""Clean and normalize Content/Data/ww3_spec_manifest.json for WW3 Wave 2 (22 nations)."""

from __future__ import annotations

import argparse
import copy
import json
import os
import tempfile
from pathlib import Path
from typing import Any

PLAYABLE_22: list[str] = [
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
]

CLERIC_FACTIONS: set[str] = {"IR", "RS", "DW", "RV"}
SAKA_FACTIONS: set[str] = {"EG"}
COMMISSAR_FACTIONS: set[str] = {"RU", "CN", "KP"}

ATGM_NAMES_BY_FACTION: dict[str, str] = {
    "US": "Javelin ATGM Team",
    "GB": "Javelin ATGM Team",
    "UA": "Javelin ATGM Team",
    "IN": "Javelin ATGM Team",
    "KR": "Javelin ATGM Team",
    "JP": "Javelin ATGM Team",
    "FR": "MILAN/Akeron ATGM Team",
    "DE": "MILAN/Akeron ATGM Team",
    "IL": "Spike ATGM Team",
    "RU": "Kornet ATGM Team",
    "IR": "Kornet ATGM Team",
    "RS": "Kornet ATGM Team",
    "DW": "Kornet ATGM Team",
    "RV": "Kornet ATGM Team",
    "EG": "Kornet ATGM Team",
    "TR": "Kornet ATGM Team",
    "PK": "Kornet ATGM Team",
    "SA": "Kornet ATGM Team",
    "AE": "Kornet ATGM Team",
    "CN": "HJ-12 ATGM Team",
    "KP": "Bulsae ATGM Team",
    "OB": "Tandem ATGM Team",
}

TECH_TIER_1: set[str] = {
    "hq", "gen", "barracks", "depot", "turret",
    "inf", "rpg", "atgm", "medic", "eng", "dozer", "harv",
    "jeep", "recon", "mortar", "sniper", "drone", "boat",
    # Manifest equivalents for basic barracks/engineer/FPV units
    "at", "sapper", "guer", "fpvt",
}

TECH_TIER_2: set[str] = {
    "factory", "econ", "sam", "shipyard", "tunnel", "radio", "coast",
    "tank", "ifv", "apc", "arty", "aa", "heli", "airlift", "ammot",
    "ew", "idome", "cbr", "ship", "sub", "lander", "fast", "minel",
    "sweep", "spy", "hero", "cleric", "commissar", "saka", "raidlead",
    # Manifest officer/hacker/elite infantry slots
    "officer", "hacker", "atk", "champ",
}

TECH_TIER_3: set[str] = {
    "airfield", "uplink", "fort",
    "jet", "dtank", "darty", "dsam", "super_tank", "gunship",
    "carrier", "drone_carrier", "krb", "bmt", "tb2",
}

MOJIBAKE_REPLACEMENTS: tuple[tuple[str, str], ...] = (
    ("Ã©", "é"),
    ("Ã¨", "è"),
    ("Ãª", "ê"),
    ("Ã«", "ë"),
    ("Ã¤", "ä"),
    ("Ã¶", "ö"),
    ("Ã¼", "ü"),
    ("Ã‰", "É"),
    ("Ã„", "Ä"),
    ("Ã–", "Ö"),
    ("Ãœ", "Ü"),
    ("Ã§", "ç"),
    ("ÃŸ", "ß"),
    ("Ã¡", "á"),
    ("Ã­", "í"),
    ("Ã³", "ó"),
    ("Ãº", "ú"),
    ("Ã±", "ñ"),
    ("â€”", "—"),
    ("â€“", "–"),
    ("â€™", "'"),
    ("â€˜", "'"),
    ("â€œ", '"'),
    ("â€\x9d", '"'),
    ("â€¢", "•"),
    ("âˆ’", "−"),
    ("Â·", "·"),
)

KR_UNIT_NAMES: dict[str, str] = {
    "inf": "ROKA Rifle Squad",
    "at": "AT-1K Raybolt Team",
    "atgm": "Javelin ATGM Team",
    "jeep": "K21 IFV",
    "ifv": "K21 IFV",
    "tank": "K2 Black Panther MBT",
    "dtank": "K2 Black Panther MBT",
    "arty": "K9A1 Thunder SPH",
    "darty": "K9A1 Thunder SPH",
    "aa": "K-SAM Chunma",
    "dsam": "K-SAM Chunma",
    "jet": "KF-21 Boramae",
    "heli": "LAH-1 Miron",
    "ship": "Sejong the Great Destroyer",
    "boat": "PKX-B Patrol Killer",
    "hero": "707th Special Mission Group",
    "champ": "707th Special Mission Group",
}

KR_BUILDING_NAMES: dict[str, str] = {
    "sam": "KM-SAM Cheongung II Battery",
    "coast": "Haeseong Coastal Missile Battery",
    "uplink": "Hyunmoo Strike Command",
    "econ": "Semiconductor & Defense Complex",
}

KR_UPGRADES: list[dict[str, Any]] = [
    {"key": "kr1", "name": "K-Defense Modular Armor", "cost_funds": 1300, "research_time_sec": 28, "requires": None, "desc": "Infantry +20% hit points; Armored vehicles take 10% less anti-tank damage"},
    {"key": "kr2", "name": "K9 Rapid Fire Loader", "cost_funds": 1200, "research_time_sec": 26, "requires": None, "desc": "Artillery fire 20% faster; Artillery +10% weapon range"},
    {"key": "kr3", "name": "AESA Fire Control", "cost_funds": 1300, "research_time_sec": 28, "requires": None, "desc": "Jets and tanks +15% weapon range and +10% damage"},
    {"key": "kr4", "name": "C4I Tactical Datalink", "cost_funds": 1100, "research_time_sec": 24, "requires": None, "desc": "All units +15% vision range and detect stealth units at 2x distance"},
    {"key": "kr5", "name": "Active Protection APS", "cost_funds": 1250, "research_time_sec": 26, "requires": None, "desc": "Tanks +20% hit points; Vehicles take 18% less damage from missiles and rockets"},
    {"key": "kr6", "name": "Precision Guided Munitions", "cost_funds": 1100, "research_time_sec": 24, "requires": None, "desc": "Aircraft and missile teams +20% damage"},
    {"key": "kr7", "name": "Integrated Air Defense", "cost_funds": 1350, "research_time_sec": 28, "requires": None, "desc": "Air-defense batteries and SPAAGs +15% weapon range and +20% hit points"},
    {"key": "kr8", "name": "Logistics Automation", "cost_funds": 1400, "research_time_sec": 30, "requires": None, "desc": "Vehicles and aircraft build 25% faster; Supply trucks carry 20% more"},
    {"key": "kr9", "name": "Expeditionary Readiness", "cost_funds": 750, "research_time_sec": 16, "requires": None, "desc": "Warships +20% damage; Naval and amphibious units +10% speed"},
]

KR_GENERAL_POWERS: list[dict[str, str]] = [
    {"key": "bounty", "name": "Defense Export Rebate", "desc": "Earn 15% of the cost of every enemy unit you destroy"},
    {"key": "recon", "name": "Peace Eye AEW&C Sweep", "desc": "Reveal a target area for 25 seconds with extended sensor radius"},
    {"key": "para", "name": "ROKA Airborne Brigade", "desc": "Air-drop 5 infantry anywhere on land"},
    {"key": "barrage", "name": "K9A1 Counter-Battery Fire", "desc": "Off-map precision artillery barrage across the target zone"},
    {"key": "repair", "name": "Field Maintenance Corps", "desc": "Restore 60% health to friendly forces in an area and reduce incoming damage by 25% for 12 seconds"},
    {"key": "mil", "name": "Homeland Reserve Squad", "desc": "Deploy reserve infantry and anti-tank teams near your supply area"},
    {"key": "smug", "name": "Allied Supply Corridor", "desc": "Dispatch an auxiliary supply convoy generating periodic funds until intercepted"},
    {"key": "nat", "name": "Hyunmoo Precision Salvo", "desc": "Launch a tight salvo of guided ballistic warheads onto a hardened target"},
]

OB_UNIT_NAMES: dict[str, str] = {
    "inf": "Urban Defense Squad",
    "sapper": "Tunnel Sapper Cell",
    "at": "Tandem RPG Team",
    "atgm": "Tandem ATGM Team",
    "jeep": "Improvised Armored Technical",
    "tank": "Improvised Armored Technical",
    "dtank": "Improvised Armored Technical",
    "arty": "Mobile Rocket Launcher",
    "darty": "Mobile Rocket Launcher",
    "recon": "Recon Quadcopter Swarm",
    "mortar": "Urban Mortar Team",
    "ew": "Signal Jammer Van",
    "lander": "Coastal Skiff Ferry",
    "hero": "Brigade Field Commander",
    "champ": "Brigade Assault Cell",
}

OB_BUILDING_NAMES: dict[str, str] = {
    "gen": "Concealed Generator",
    "sam": "Mobile Air Defense Battery",
    "coast": "Coastal Rocket Battery",
    "uplink": "Subterranean Rocket Complex",
    "econ": "Subterranean Supply Network",
}

OB_UPGRADES: list[dict[str, Any]] = [
    {"key": "ob1", "name": "Urban Cell Tactics", "cost_funds": 1200, "research_time_sec": 26, "requires": None, "desc": "Infantry +15% damage and +10% morale resilience in urban cover"},
    {"key": "ob2", "name": "Subterranean Fortification", "cost_funds": 1250, "research_time_sec": 26, "requires": None, "desc": "Infantry +20% hit points; Dug-in units take 15% less splash damage"},
    {"key": "ob3", "name": "Tandem Warhead Retrofits", "cost_funds": 1100, "research_time_sec": 24, "requires": None, "desc": "Anti-tank infantry +25% damage and +10% weapon range"},
    {"key": "ob4", "name": "Long-Range Rocket Tubes", "cost_funds": 1300, "research_time_sec": 28, "requires": None, "desc": "Rocket artillery fires 18% faster with +8% range"},
    {"key": "ob5", "name": "Quadcopter Munition Racks", "cost_funds": 1100, "research_time_sec": 24, "requires": None, "desc": "Drones and quadcopters +20% damage and +25% hit points"},
    {"key": "ob6", "name": "Reinforced Tunnel Portals", "cost_funds": 1350, "research_time_sec": 28, "requires": None, "desc": "Buildings take 25% less damage; Defenses +15% weapon range"},
    {"key": "ob7", "name": "Dispersed Supply Caches", "cost_funds": 1350, "research_time_sec": 28, "requires": None, "desc": "Supply trucks carry 25% more funds"},
    {"key": "ob8", "name": "Concealed Command Relays", "cost_funds": 1200, "research_time_sec": 26, "requires": None, "desc": "Detect stealth units at 2x range; Units gain veterancy 30% faster"},
    {"key": "ob9", "name": "Coastal Skiff Raids", "cost_funds": 650, "research_time_sec": 14, "requires": None, "desc": "Patrol skiffs +20% damage and +10% speed"},
]

OB_GENERAL_POWERS: list[dict[str, str]] = [
    {"key": "bounty", "name": "Salvaged Equipment", "desc": "Earn 15% of the cost of every enemy unit destroyed"},
    {"key": "recon", "name": "Spotter Network", "desc": "Reveal a target area for 25 seconds"},
    {"key": "para", "name": "Tunnel Emergence Cell", "desc": "Deploy 5 ambush infantry at any accessible land coordinate"},
    {"key": "barrage", "name": "Rocket Saturation Barrage", "desc": "Launch a wide-area unguided rocket salvo against enemy armor and fortifications"},
    {"key": "repair", "name": "Subterranean Workshops", "desc": "Repair friendly units in an area and rally morale for 15 seconds"},
    {"key": "mil", "name": "Urban Defense Volunteers", "desc": "Call in local rifle and RPG teams near your supply area"},
    {"key": "smug", "name": "Subterranean Supply Run", "desc": "Dispatch a concealed supply truck that generates steady funds"},
    {"key": "nat", "name": "Brigade Surge", "desc": "Infantry heal 50%, rally immediately, and deal 20% more damage for 25 seconds"},
]


def fix_mojibake_str(text: str) -> str:
    """Fix common UTF-8-as-Latin1/CP1252 mojibake sequences in a string."""
    out = text
    for bad, good in MOJIBAKE_REPLACEMENTS:
        if bad in out:
            out = out.replace(bad, good)
    if any(marker in out for marker in ("Ã", "â€")):
        try:
            recovered = out.encode("latin-1").decode("utf-8")
            out = recovered
        except (UnicodeEncodeError, UnicodeDecodeError):
            pass
    return out


def fix_mojibake_recursive(obj: Any) -> Any:
    """Recursively clean UTF-8 mojibake in dicts, lists, and strings."""
    if isinstance(obj, str):
        return fix_mojibake_str(obj)
    if isinstance(obj, list):
        return [fix_mojibake_recursive(item) for item in obj]
    if isinstance(obj, dict):
        return {fix_mojibake_str(k) if isinstance(k, str) else k: fix_mojibake_recursive(v) for k, v in obj.items()}
    return obj


def resolve_tech_tier(key: str) -> int:
    """Return canonical tech_tier in {1, 2, 3} for a unit or building key."""
    if key in TECH_TIER_1:
        return 1
    if key in TECH_TIER_3:
        return 3
    return 2


def resolve_morale_style(manifest: dict[str, Any], style_key: str) -> dict[str, Any]:
    """Return the full morale_style object matching systems.morale.styles."""
    styles = manifest.get("systems", {}).get("morale", {}).get("styles", {})
    if style_key in styles and isinstance(styles[style_key], dict):
        style_obj = copy.deepcopy(styles[style_key])
        style_obj["key"] = style_key
        return style_obj
    if style_key == "zeal":
        return {
            "key": "zeal",
            "n": "Zealous",
            "rout": 0,
            "cour": 1.6,
            "loss": 0.2,
            "ferv": 0.07,
            "taken": 1.07,
            "zeal": 1,
            "desc": "Slow to break; fervor rises as comrades fall and banners rally the faithful. They hold their ground, so they take heavier losses.",
        }
    return {
        "key": "prof",
        "n": "Professional",
        "rout": 0.15,
        "cour": 1.25,
        "loss": 1.3,
        "art": 0.7,
        "off": 1.9,
        "desc": "Steady under artillery and quick to rally near officers; heavy losses sap them more than other armies.",
    }


def declone_kr(fac: dict[str, Any], manifest: dict[str, Any]) -> None:
    """Rewrite South Korea (KR) metadata, hero, superweapon, upgrades, powers, units, and buildings."""
    kr_tex = "/Game/ImportedFromBrowser/Textures/art/portraits/KR_minister1"
    fac["name"] = "South Korea"
    fac["sim_name"] = "South Korea"
    fac["color"] = "#2b6cb0"
    fac["language"] = "ko"
    fac["flag_id"] = "Flag_KR"
    fac["flag_texture_key"] = "/Game/UI/Flags/T_Flag_KR"
    fac["portrait_texture_key"] = kr_tex
    fac["morale_style"] = resolve_morale_style(manifest, "prof")
    fac["hero"] = {
        "name": "707th Special Mission Group",
        "title": "Special Mission Group",
        "unit_key": "hero",
        "ability": "strike",
    }
    fac["passive_bonus"] = {
        "doctrine": "K-Defense Firepower",
        "summary": "K-Defense Firepower · morale: Professional",
        "description": (
            "Doctrine: Active Defense & Precision Firepower (+15% damage near friendly structures). "
            "Morale: Professional. K2 Black Panther armor, K9A1 self-propelled artillery, and networked "
            "AESA sensors provide superior fire control, self-repair, and sustained combat readiness."
        ),
        "modifiers": {"dmg": 1.04, "regen": 3, "sight": 1.12},
    }
    sw = fac.get("superweapon") if isinstance(fac.get("superweapon"), dict) else {}
    sw["name"] = "Hyunmoo-5 Ballistic Salvo"
    sw["legacy_name"] = "Hyunmoo-5 Ballistic Salvo"
    sw["building_key"] = "uplink"
    sw["building_name"] = "Hyunmoo Strike Command"
    fac["superweapon"] = sw
    fac["economy_building"] = "Semiconductor & Defense Complex"

    gpr_upgrade = next((copy.deepcopy(u) for u in fac.get("upgrades", []) if u.get("key") == "gpr"), None)
    fac["upgrades"] = copy.deepcopy(KR_UPGRADES)
    if gpr_upgrade is not None:
        fac["upgrades"].append(gpr_upgrade)

    fac["general_powers"] = copy.deepcopy(KR_GENERAL_POWERS)

    for u in fac.get("units", []):
        ukey = u.get("key", "")
        if ukey in KR_UNIT_NAMES:
            u["name"] = KR_UNIT_NAMES[ukey]
        u["texture_key"] = kr_tex
        if u.get("audio_cue_key") == "/Game/Audio/Music/JP":
            u["audio_cue_key"] = "/Game/Audio/Music/KR"

    for b in fac.get("buildings", []):
        bkey = b.get("key", "")
        if bkey in KR_BUILDING_NAMES:
            b["name"] = KR_BUILDING_NAMES[bkey]
        b["texture_key"] = kr_tex


def declone_ob(fac: dict[str, Any], manifest: dict[str, Any]) -> None:
    """Rewrite Palestine Islamic Brigade (OB) cleanly without RS/Lebanese remnants."""
    ob_flag = "/Game/UI/Flags/T_Flag_OB"
    ob_tex = "/Game/ImportedFromBrowser/Textures/menu-world"
    fac["name"] = "Palestine Islamic Brigade"
    fac["sim_name"] = "Palestine Islamic Brigade"
    fac["color"] = "#3c6b3a"
    fac["language"] = "ar-PS"
    fac["flag_id"] = "Flag_OB"
    fac["flag_texture_key"] = ob_flag
    fac["portrait_texture_key"] = ob_flag
    fac["morale_style"] = resolve_morale_style(manifest, "zeal")
    fac["hero"] = {
        "ability": "leader",
        "fearless_aura": True,
        "special_forces": "Tunnel Sapper Cell",
        "name": "Brigade Field Commander",
        "title": "Brigade Field Commander",
        "unit_key": "hero",
    }
    fac["passive_bonus"] = {
        "doctrine": "Urban Tunnel Resistance",
        "summary": "Urban Tunnel Resistance · morale: Zealous",
        "description": (
            "Doctrine: Urban Tunnel Resistance (infantry, AT teams, and drones holding position or in cover "
            "deal 20% more damage; +15% damage near friendly structures). Morale: Zealous. Asymmetrical tunnel "
            "networks, tandem anti-armor ambush cells, mobile rocket launchers, and recon quadcopters offset "
            "lack of heavy armor and airpower."
        ),
        "modifiers": {"cost": 1, "dugIn": 0.7},
    }
    sw = fac.get("superweapon") if isinstance(fac.get("superweapon"), dict) else {}
    sw["name"] = "Long-Range Rocket Salvo"
    sw["legacy_name"] = "Long-Range Rocket Salvo"
    sw["building_key"] = "uplink"
    sw["building_name"] = "Subterranean Rocket Complex"
    fac["superweapon"] = sw
    fac["economy_building"] = "Subterranean Supply Network"

    fac["upgrades"] = copy.deepcopy(OB_UPGRADES)
    fac["general_powers"] = copy.deepcopy(OB_GENERAL_POWERS)

    for u in fac.get("units", []):
        ukey = u.get("key", "")
        if ukey in OB_UNIT_NAMES:
            u["name"] = OB_UNIT_NAMES[ukey]
        u["texture_key"] = ob_tex
        if u.get("audio_cue_key") == "/Game/Audio/Music/RS":
            u["audio_cue_key"] = "/Game/Audio/Music/OB"

    for b in fac.get("buildings", []):
        bkey = b.get("key", "")
        if bkey in OB_BUILDING_NAMES:
            b["name"] = OB_BUILDING_NAMES[bkey]
        b["texture_key"] = ob_tex


def clean_manifest(manifest: dict[str, Any]) -> dict[str, Any]:
    """Apply all Wave 2 22-nation cleanup rules and return cleaned manifest dict."""
    raw_factions = manifest.get("factions", [])
    by_key: dict[str, dict[str, Any]] = {
        fac["key"]: fac for fac in raw_factions if isinstance(fac, dict) and "key" in fac
    }

    missing = [code for code in PLAYABLE_22 if code not in by_key]
    if missing:
        raise ValueError(f"Manifest is missing canonical factions: {missing}")

    cleaned_factions: list[dict[str, Any]] = []
    for code in PLAYABLE_22:
        fac = copy.deepcopy(by_key[code])

        if code == "KR":
            declone_kr(fac, manifest)
        elif code == "OB":
            declone_ob(fac, manifest)

        # Purge cross-faction special units and rename ATGM per bloc
        filtered_units: list[dict[str, Any]] = []
        for u in fac.get("units", []):
            ukey = u.get("key", "")
            if ukey == "cleric" and code not in CLERIC_FACTIONS:
                continue
            if ukey == "saka" and code not in SAKA_FACTIONS:
                continue
            if ukey == "commissar" and code not in COMMISSAR_FACTIONS:
                continue
            if ukey == "atgm":
                u["name"] = ATGM_NAMES_BY_FACTION[code]
            u["tech_tier"] = resolve_tech_tier(ukey)
            filtered_units.append(u)
        fac["units"] = filtered_units

        for b in fac.get("buildings", []):
            bkey = b.get("key", "")
            b["tech_tier"] = resolve_tech_tier(bkey)

        cleaned_factions.append(fac)

    manifest["factions"] = cleaned_factions
    manifest["roster_note"] = (
        "22 canonical playable factions (IR, RS, DW, RV, OB, US, GB, FR, DE, IL, UA, RU, CN, KP, IN, JP, KR, PK, SA, AE, TR, EG); "
        "EU removed and KR/OB de-cloned."
    )
    return fix_mojibake_recursive(manifest)


def atomic_write_json(path: Path, data: dict[str, Any]) -> None:
    """Atomically write UTF-8 JSON without BOM to target path."""
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", suffix=".tmp", dir=str(path.parent))
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as handle:
            json.dump(data, handle, indent=2, ensure_ascii=False)
            handle.write("\n")
        os.replace(tmp_name, path)
    except Exception:
        if os.path.exists(tmp_name):
            os.remove(tmp_name)
        raise


def main() -> int:
    parser = argparse.ArgumentParser(description="Clean ww3_spec_manifest.json for Wave 2 22-nation roster.")
    parser.add_argument("--manifest", required=True, help="Path to Content/Data/ww3_spec_manifest.json")
    args = parser.parse_args()

    manifest_path = Path(args.manifest).resolve()
    with manifest_path.open("r", encoding="utf-8-sig") as handle:
        data = json.load(handle)

    cleaned = clean_manifest(data)
    atomic_write_json(manifest_path, cleaned)
    print(f"Cleaned manifest written atomically (22 factions): {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
