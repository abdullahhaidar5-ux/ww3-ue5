#!/usr/bin/env python3
"""
WW3 — Wave 5 Uniqueness & Asset Parity CI Gate
==============================================
Verifies Content/Data/ww3_spec_manifest.json (and optionally Content/*.uasset on disk):
  1. All 22 canonical nations present (no EU, no extras).
  2. 0% cross-bloc building mesh overlap across WesternNATO, EasternEurasian,
     AxisResistance, and IndoPacific (60 distinct building paths total, 0 shared
     between any two blocs, matching /Game/Assets/Blocs/{West,East,Axis,Pac}/SM_WW3_{W,E,M,P}_{bkey}).
  3. 0 `/Game/ImportedFromBrowser/Models/` references in any `mesh_key` or `sub_mesh_keys`.
  4. All 5 infantry role paths (`/Game/Assets/Infantry/SM_WW3_Inf_{Rifleman,ATGM,Sniper,Engineer,Commander}`)
     used across the roster.
  5. With `--check-uassets`, verifies all 79 `.uasset` StaticMeshes + `T_WW3_Soldier_VAT_Pos.uasset`
     + `M_WW3_Soldier_VAT.uasset` exist on disk under `--content-dir` (default `C:\\WW3_Build\\Content`).

Usage:
  python Tools/ww3_asset_pipeline/validate_w5_uniqueness.py ^
      --manifest C:\\WW3_Build\\Content\\Data\\ww3_spec_manifest.json [--check-uassets]
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any, Dict, List, Set, Tuple


DEFAULT_MANIFEST_PATH = Path(r"C:\WW3_Build\Content\Data\ww3_spec_manifest.json")
DEFAULT_CONTENT_DIR = Path(r"C:\WW3_Build\Content")

PLAYABLE_22: Set[str] = {
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
}

EAST_FACTIONS = {"RU", "CN", "KP", "PK"}
AXIS_FACTIONS = {"IR", "RS", "DW", "RV", "OB"}
PAC_FACTIONS = {"IN", "JP", "KR"}

BUILDING_KEYS: Tuple[str, ...] = (
    "hq", "barracks", "factory", "gen", "airfield",
    "turret", "sam", "uplink", "radio", "depot",
    "econ", "shipyard", "coast", "tunnel", "fort",
)

BLOCS: Tuple[Tuple[str, str, str], ...] = (
    ("WesternNATO", "West", "W"),
    ("EasternEurasian", "East", "E"),
    ("AxisResistance", "Axis", "M"),
    ("IndoPacific", "Pac", "P"),
)

INFANTRY_ROLES: Tuple[str, ...] = ("Rifleman", "ATGM", "Sniper", "Engineer", "Commander")
INFANTRY_ROLE_PATHS: Set[str] = {f"/Game/Assets/Infantry/SM_WW3_Inf_{r}" for r in INFANTRY_ROLES}

TOWN_PATHS: Tuple[str, ...] = (
    "/Game/Assets/Towns/SM_WW3_Town_T1_Outpost",
    "/Game/Assets/Towns/SM_WW3_Town_T2_Logistics",
    "/Game/Assets/Towns/SM_WW3_Town_T3_RegionalHub",
)

UNIT_PATHS: Tuple[str, ...] = (
    "/Game/Assets/Units/SM_WW3_Unit_HeavyMBT",
    "/Game/Assets/Units/SM_WW3_Unit_Gunboat",
    "/Game/Assets/Units/SM_WW3_Unit_Frigate",
    "/Game/Assets/Units/SM_WW3_Unit_Submarine_W",
    "/Game/Assets/Units/SM_WW3_Unit_Submarine_E",
    "/Game/Assets/Units/SM_WW3_Unit_Technical",
)

TREE_PATHS: Tuple[str, ...] = (
    "/Game/Assets/Environment/SM_WW3_Env_Tree_Pine",
    "/Game/Assets/Environment/SM_WW3_Env_Tree_Oak",
    "/Game/Assets/Environment/SM_WW3_Env_Tree_Cypress",
    "/Game/Assets/Environment/SM_WW3_Env_Tree_Olive",
)

VAT_PATHS: Tuple[str, ...] = (
    "/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT",
    "/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos",
    "/Game/Materials/M_WW3_Soldier_VAT",
)


def resolve_bloc(faction_key: str) -> Tuple[str, str, str]:
    fk = faction_key.strip().upper()
    if fk in EAST_FACTIONS:
        return ("EasternEurasian", "East", "E")
    if fk in AXIS_FACTIONS:
        return ("AxisResistance", "Axis", "M")
    if fk in PAC_FACTIONS:
        return ("IndoPacific", "Pac", "P")
    return ("WesternNATO", "West", "W")


def expected_w5_uassets() -> List[str]:
    pkgs: List[str] = []
    for _, folder, prefix in BLOCS:
        for bkey in BUILDING_KEYS:
            pkgs.append(f"/Game/Assets/Blocs/{folder}/SM_WW3_{prefix}_{bkey}")
    pkgs.extend(TOWN_PATHS)
    pkgs.extend(sorted(INFANTRY_ROLE_PATHS))
    pkgs.extend(UNIT_PATHS)
    pkgs.extend(TREE_PATHS)
    pkgs.extend(VAT_PATHS)
    return pkgs  # 60 + 3 + 5 + 6 + 4 + 3 = 81 assets (79 meshes + 1 VAT tex + 1 VAT mat)


def game_pkg_to_uasset(content_dir: Path, pkg_path: str) -> Path:
    rel = pkg_path.removeprefix("/Game/")
    return content_dir / f"{rel}.uasset"


def validate_manifest(data: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    factions = data.get("factions")
    if not isinstance(factions, list):
        return ["Top-level 'factions' must be a list."]

    keys = [str(fac.get("key") or "") for fac in factions if isinstance(fac, dict)]
    if "EU" in keys:
        errors.append("Forbidden faction 'EU' present in 'factions'.")
    if len(keys) != 22 or set(keys) != PLAYABLE_22:
        missing = sorted(PLAYABLE_22 - set(keys))
        extra = sorted(set(keys) - PLAYABLE_22)
        errors.append(f"Canonical 22-nation check failed (count={len(keys)}): missing={missing}, extra={extra}")

    bloc_building_meshes: Dict[str, Set[str]] = {b[0]: set() for b in BLOCS}
    all_building_meshes: Set[str] = set()
    legacy_refs: List[str] = []
    used_infantry_paths: Set[str] = set()

    for fac in factions:
        if not isinstance(fac, dict):
            continue
        fkey = str(fac.get("key") or "")
        bloc_name, folder, prefix = resolve_bloc(fkey)
        expected_prefix = f"/Game/Assets/Blocs/{folder}/SM_WW3_{prefix}_"

        buildings = fac.get("buildings", [])
        if len(buildings) != 15:
            errors.append(f"Faction {fkey} has {len(buildings)} buildings (expected 15).")

        for b in buildings:
            if not isinstance(b, dict):
                continue
            bkey = str(b.get("key") or "")
            mk = str(b.get("mesh_key") or "")
            smk = b.get("sub_mesh_keys") or []
            if not mk.startswith(expected_prefix):
                errors.append(f"Faction {fkey} building {bkey!r} mesh_key={mk!r} does not start with {expected_prefix!r}.")
            if smk != [mk]:
                errors.append(f"Faction {fkey} building {bkey!r} sub_mesh_keys={smk!r} != [{mk!r}].")
            if "/Game/ImportedFromBrowser/Models/" in mk:
                legacy_refs.append(f"{fkey}.buildings.{bkey}.mesh_key={mk}")
            for s in smk:
                if "/Game/ImportedFromBrowser/Models/" in str(s):
                    legacy_refs.append(f"{fkey}.buildings.{bkey}.sub_mesh_keys={s}")
            bloc_building_meshes[bloc_name].add(mk)
            all_building_meshes.add(mk)

        for u in fac.get("units", []):
            if not isinstance(u, dict):
                continue
            ukey = str(u.get("key") or "")
            mk = str(u.get("mesh_key") or "")
            smk = u.get("sub_mesh_keys") or []
            for field, val in [("mesh_key", mk)] + [(f"sub_mesh_keys[{i}]", str(v)) for i, v in enumerate(smk)]:
                if "/Game/ImportedFromBrowser/Models/" in val:
                    legacy_refs.append(f"{fkey}.units.{ukey}.{field}={val}")
            if mk in INFANTRY_ROLE_PATHS:
                used_infantry_paths.add(mk)

    # Verify 60 distinct building paths total and 0% cross-bloc overlap
    if len(all_building_meshes) != 60:
        errors.append(f"Expected 60 distinct bloc building paths across 4 blocs, got {len(all_building_meshes)}.")

    bloc_names = [b[0] for b in BLOCS]
    for i in range(len(bloc_names)):
        for j in range(i + 1, len(bloc_names)):
            b0, b1 = bloc_names[i], bloc_names[j]
            overlap = bloc_building_meshes[b0] & bloc_building_meshes[b1]
            if overlap:
                errors.append(f"Cross-bloc building overlap between {b0} and {b1}: {sorted(overlap)}")

    if legacy_refs:
        errors.append(
            f"Found {len(legacy_refs)} forbidden /Game/ImportedFromBrowser/Models/ references (sample: {legacy_refs[:5]})."
        )

    missing_inf_roles = sorted(INFANTRY_ROLE_PATHS - used_infantry_paths)
    if missing_inf_roles:
        errors.append(f"Unused infantry role silhouettes in manifest: {missing_inf_roles}")

    return errors


def validate_uassets(content_dir: Path) -> List[str]:
    expected = expected_w5_uassets()
    missing: List[str] = []
    for pkg in expected:
        uasset_path = game_pkg_to_uasset(content_dir, pkg)
        if not uasset_path.is_file():
            missing.append(str(uasset_path))
    if missing:
        return [f"Missing {len(missing)}/{len(expected)} Wave 5 .uasset files (sample: {missing[:10]})"]
    return []


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate Wave 5 faction uniqueness and asset parity.")
    parser.add_argument("--manifest", default=str(DEFAULT_MANIFEST_PATH), help="Path to ww3_spec_manifest.json")
    parser.add_argument("--check-uassets", action="store_true", help="Verify all 81 Wave 5 .uasset files exist on disk.")
    parser.add_argument("--content-dir", default=str(DEFAULT_CONTENT_DIR), help="UE Content directory for --check-uassets.")
    args = parser.parse_args()

    manifest_path = Path(args.manifest).resolve()
    with manifest_path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)

    errors = validate_manifest(data)
    if args.check_uassets:
        errors.extend(validate_uassets(Path(args.content_dir).resolve()))

    if errors:
        for err in errors:
            print(f"[FAIL] {err}")
        return 1

    extra_msg = " + 81 .uasset files on disk" if args.check_uassets else ""
    print(f"[PASS] 22 nations, 60 unique bloc buildings (0% overlap), 0 legacy sol_*/ImportedFromBrowser refs, 5 infantry roles{extra_msg}.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
