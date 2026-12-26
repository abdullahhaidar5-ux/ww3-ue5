#!/usr/bin/env python3
"""
WW3 — Wave 5 Manifest Migration (`ww3_spec_manifest.json`)
=========================================================
Updates C:\\WW3_Build\\Content\\Data\\ww3_spec_manifest.json cleanly in-place (UTF-8):
  1. Maps every faction's 15 building entries (`mesh_key` & `sub_mesh_keys`) to
     exact bloc paths `/Game/Assets/Blocs/{West,East,Axis,Pac}/SM_WW3_{W,E,M,P}_{bkey}`
     guaranteeing 0% cross-bloc building reuse.
  2. Replaces every `/Game/ImportedFromBrowser/Models/sol_*` entry across all 22
     factions' `units` with the 5 role silhouettes
     `/Game/Assets/Infantry/SM_WW3_Inf_{Rifleman,ATGM,Sniper,Engineer,Commander}`.
  3. Replaces legacy/cartoon unit mesh keys (`toontank`, `hero`, `m_cbat`, `m_spb`,
     `m_frw`, `m_fre`, `m_subm`, `m_sube`, `m_subw`, `technical`) with
     `/Game/Assets/Units/SM_WW3_Unit_*` matching `FWW3FactionVisualRegistry`.

Usage (UE 5.8 Python, stdlib only):
  python Tools/ww3_asset_pipeline/migrate_w5_manifest.py ^
      --manifest C:\\WW3_Build\\Content\\Data\\ww3_spec_manifest.json
"""

from __future__ import annotations

import argparse
import json
import os
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


DEFAULT_MANIFEST_PATH = Path(r"C:\WW3_Build\Content\Data\ww3_spec_manifest.json")

EAST_FACTIONS = {"RU", "CN", "KP", "PK"}
AXIS_FACTIONS = {"IR", "RS", "DW", "RV", "OB"}
PAC_FACTIONS = {"IN", "JP", "KR"}


def resolve_bloc(faction_key: str) -> Tuple[str, str, str]:
    """Return (bloc_name, folder, prefix) matching FWW3FactionVisualRegistry."""
    fk = faction_key.strip().upper()
    if fk in EAST_FACTIONS:
        return ("EasternEurasian", "East", "E")
    if fk in AXIS_FACTIONS:
        return ("AxisResistance", "Axis", "M")
    if fk in PAC_FACTIONS:
        return ("IndoPacific", "Pac", "P")
    return ("WesternNATO", "West", "W")


def normalize_building_key(building_key: str) -> str:
    k = building_key.strip().lower()
    canonical = {
        "hq", "barracks", "factory", "gen", "airfield",
        "turret", "sam", "uplink", "radio", "depot",
        "econ", "shipyard", "coast", "tunnel", "fort",
    }
    if k in canonical:
        return k
    if "barrack" in k:
        return "barracks"
    if "fact" in k or "war" in k:
        return "factory"
    if "power" in k or "gen" in k or "react" in k:
        return "gen"
    if "air" in k:
        return "airfield"
    if "sam" in k or "aa" in k:
        return "sam"
    if "turret" in k or "bunk" in k or "def" in k:
        return "turret"
    if "radar" in k or "radio" in k or "comms" in k:
        return "radio"
    if "ship" in k or "dock" in k or "port" in k:
        return "shipyard"
    if "coast" in k:
        return "coast"
    if "tunnel" in k:
        return "tunnel"
    if "fort" in k:
        return "fort"
    if "depot" in k or "supply" in k:
        return "depot"
    if "econ" in k or "market" in k or "bazaar" in k:
        return "econ"
    if "uplink" in k or "super" in k or "silo" in k or "missile" in k:
        return "uplink"
    return "hq"


def resolve_building_mesh_path(faction_key: str, building_key: str) -> str:
    _, folder, prefix = resolve_bloc(faction_key)
    norm_key = normalize_building_key(building_key)
    return f"/Game/Assets/Blocs/{folder}/SM_WW3_{prefix}_{norm_key}"


def resolve_infantry_role(unit_key: str, cls: str, flags: Optional[Dict[str, Any]]) -> str:
    is_leader = bool((flags or {}).get("leader", False))
    k = unit_key.strip().lower()
    c = cls.strip().lower()

    if is_leader or c == "hero":
        return "Commander"
    if any(tok in k for tok in ("hero", "leader", "cmd", "ayatollah", "general", "cleric", "commissar", "officer", "champ")):
        return "Commander"
    if k == "at" or c == "at" or any(tok in k for tok in ("atgm", "rpg", "javelin", "aa_inf", "manpad", "mortar", "fpvt", "atk")):
        return "ATGM"
    if any(tok in k for tok in ("snip", "recon", "spy", "scout", "infil", "drone_op")):
        return "Sniper"
    if c == "hacker" or any(tok in k for tok in ("eng", "medic", "sapper", "repair", "tech", "hacker")):
        return "Engineer"
    return "Rifleman"


def resolve_infantry_mesh_path(unit_key: str, cls: str, flags: Optional[Dict[str, Any]]) -> str:
    role = resolve_infantry_role(unit_key, cls, flags)
    return f"/Game/Assets/Infantry/SM_WW3_Inf_{role}"


def resolve_unit_mesh_path(raw_mesh_key: str, faction_key: str, unit: Dict[str, Any]) -> str:
    low = raw_mesh_key.lower()
    uk = str(unit.get("key") or "").lower()
    cls = str(unit.get("cls") or "")
    flags = unit.get("flags") if isinstance(unit.get("flags"), dict) else {}

    if "importedfrombrowser/models/sol_" in low:
        return resolve_infantry_mesh_path(uk, cls, flags)
    if "toontank" in low:
        return "/Game/Assets/Units/SM_WW3_Unit_HeavyMBT"
    if "/hero/" in low or low.endswith("/hero"):
        return "/Game/Assets/Infantry/SM_WW3_Inf_Commander"
    if "m_cbat" in low or "m_spb" in low:
        return "/Game/Assets/Units/SM_WW3_Unit_Gunboat"
    if "m_frw" in low or "m_fre" in low:
        return "/Game/Assets/Units/SM_WW3_Unit_Frigate"
    if any(tok in low for tok in ("m_subm", "m_sube", "m_subw")) or uk == "sub":
        bloc, _, _ = resolve_bloc(faction_key)
        return (
            "/Game/Assets/Units/SM_WW3_Unit_Submarine_E"
            if bloc in ("EasternEurasian", "AxisResistance")
            else "/Game/Assets/Units/SM_WW3_Unit_Submarine_W"
        )
    if "technical" in low:
        return "/Game/Assets/Units/SM_WW3_Unit_Technical"
    return raw_mesh_key


def migrate_manifest(data: Dict[str, Any]) -> Dict[str, int]:
    stats = {
        "factions_processed": 0,
        "buildings_updated": 0,
        "infantry_updated": 0,
        "units_replaced": 0,
    }

    for fac in data.get("factions", []):
        if not isinstance(fac, dict):
            continue
        fkey = str(fac.get("key") or "")
        stats["factions_processed"] += 1

        for b in fac.get("buildings", []):
            if not isinstance(b, dict):
                continue
            bkey = str(b.get("key") or "hq")
            new_path = resolve_building_mesh_path(fkey, bkey)
            b["mesh_key"] = new_path
            b["sub_mesh_keys"] = [new_path]
            stats["buildings_updated"] += 1

        for u in fac.get("units", []):
            if not isinstance(u, dict):
                continue
            raw_mk = str(u.get("mesh_key") or "")
            new_mk = resolve_unit_mesh_path(raw_mk, fkey, u)
            if new_mk != raw_mk:
                u["mesh_key"] = new_mk
                if "importedfrombrowser/models/sol_" in raw_mk.lower():
                    stats["infantry_updated"] += 1
                else:
                    stats["units_replaced"] += 1

            sub_keys = u.get("sub_mesh_keys")
            if isinstance(sub_keys, list) and sub_keys:
                u["sub_mesh_keys"] = [resolve_unit_mesh_path(str(sk), fkey, u) for sk in sub_keys]
            elif new_mk != raw_mk:
                u["sub_mesh_keys"] = [new_mk]

    return stats


def atomic_write_utf8(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=path.name + ".", suffix=".tmp", dir=str(path.parent))
    tmp_path = Path(tmp_name)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
        os.replace(str(tmp_path), str(path))
    except Exception:
        if tmp_path.exists():
            tmp_path.unlink()
        raise


def main() -> int:
    parser = argparse.ArgumentParser(description="Migrate ww3_spec_manifest.json to Wave 5 bloc & infantry paths.")
    parser.add_argument("--manifest", default=str(DEFAULT_MANIFEST_PATH), help="Path to ww3_spec_manifest.json")
    args = parser.parse_args()

    manifest_path = Path(args.manifest).resolve()
    with manifest_path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)

    stats = migrate_manifest(data)
    serialized = json.dumps(data, indent=2, ensure_ascii=False) + "\n"
    atomic_write_utf8(manifest_path, serialized)
    print(f"[W5ManifestMigrate] Updated {manifest_path}: {json.dumps(stats)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
