r"""
WW3 (UE 5.8) — Wave 6 Headless Content Hygiene & Portrait Relocation
====================================================================
Run headless inside UE 5.8 Editor Python AFTER UBT exits 0 and Editor/Game processes are closed:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject ^
      -ExecutePythonScript=Tools/ww3_asset_pipeline/ue5_w6_content_hygiene.py ^
      -unattended -nop4 -nosplash -NullRHI

Tasks executed:
  1. Relocates `/Game/ImportedFromBrowser/Textures/menu_world` -> `/Game/UI/Backgrounds/T_MenuWorld`
     using `EditorAssetLibrary.duplicate_asset` (ZERO redirector stubs left behind),
     configures `lod_group = TEXTUREGROUP_UI` and `srgb = True`, and saves cleanly.
  2. Relocates every Texture2D under `/Game/ImportedFromBrowser/Textures/art/portraits/` (`<stem>`)
     -> `/Game/UI/Portraits/<stem>` using `duplicate_asset`, configures `TEXTUREGROUP_UI` + `srgb = True`,
     and saves cleanly.
  3. Verifies `T_MenuWorld` and all 22 canonical nation portraits load cleanly via
     `EditorAssetLibrary.load_asset`.
  4. Verifies all 22 Flag textures under `/Game/UI/Flags/T_Flag_<KEY>` load cleanly.
  5. Writes report to `C:\WW3_Build\_Staging\Logs\w6_hygiene_report.json`.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary

DEFAULT_PROJECT_ROOT = Path(r"C:\WW3_Build")
DEFAULT_REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\w6_hygiene_report.json")

CANONICAL_22: Tuple[str, ...] = (
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
)

FALLBACK_PORTRAIT_STEMS: Dict[str, str] = {
    "IR": "/Game/UI/Portraits/IR_leader0",
    "RS": "/Game/UI/Portraits/RS_leader0",
    "DW": "/Game/UI/Portraits/DW_leader0",
    "RV": "/Game/UI/Portraits/RV_leader0",
    "OB": "/Game/UI/Flags/T_Flag_OB",
    "US": "/Game/UI/Portraits/US_leader0",
    "GB": "/Game/UI/Portraits/GB_minister0",
    "FR": "/Game/UI/Portraits/FR_minister2",
    "DE": "/Game/UI/Portraits/DE_leader0",
    "IL": "/Game/UI/Portraits/IL_leader0",
    "UA": "/Game/UI/Portraits/UA_minister1",
    "RU": "/Game/UI/Portraits/RU_leader0",
    "CN": "/Game/UI/Portraits/CN_leader0",
    "KP": "/Game/UI/Portraits/KP_leader0",
    "IN": "/Game/UI/Portraits/IN_leader0",
    "JP": "/Game/UI/Portraits/JP_leader0",
    "KR": "/Game/UI/Portraits/KR_minister1",
    "PK": "/Game/UI/Portraits/PK_minister3",
    "SA": "/Game/UI/Portraits/SA_leader0",
    "AE": "/Game/UI/Portraits/AE_leader0",
    "TR": "/Game/UI/Portraits/TR_leader0",
    "EG": "/Game/UI/Portraits/EG_leader0",
}

LEGACY_PORTRAITS_ROOT = "/Game/ImportedFromBrowser/Textures/art/portraits"
LEGACY_MENU_WORLD = "/Game/ImportedFromBrowser/Textures/menu_world"
DEST_PORTRAITS_ROOT = "/Game/UI/Portraits"
DEST_BACKGROUNDS_ROOT = "/Game/UI/Backgrounds"
DEST_MENU_WORLD = f"{DEST_BACKGROUNDS_ROOT}/T_MenuWorld"
DEST_FLAGS_ROOT = "/Game/UI/Flags"


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        argv = sys.argv[1:]
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--project-root", default=str(DEFAULT_PROJECT_ROOT))
    parser.add_argument("--report", default=str(DEFAULT_REPORT_PATH))
    args, _ = parser.parse_known_args(argv)
    return args


def safe_set_prop(obj: Any, prop_name: str, value: Any) -> bool:
    try:
        obj.set_editor_property(prop_name, value)
        return True
    except Exception as exc:
        unreal.log_warning(f"[W6Hygiene] Property '{prop_name}' on {obj}: {exc}")
        return False


def configure_and_save_ui_texture(pkg_path: str) -> Tuple[bool, Optional[unreal.Texture2D], str]:
    """Load Texture2D at pkg_path, enforce TEXTUREGROUP_UI + sRGB=True, and save."""
    obj = eal.load_asset(pkg_path)
    if not isinstance(obj, unreal.Texture2D):
        return (False, None, f"NOT_TEXTURE2D:{type(obj).__name__ if obj else 'None'}")

    ok_lod = safe_set_prop(obj, "lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    ok_srgb = safe_set_prop(obj, "srgb", True)
    try:
        obj.post_edit_change()
    except Exception:
        pass
    saved = bool(eal.save_asset(pkg_path, only_if_is_dirty=False))
    if not (ok_lod and ok_srgb and saved):
        return (False, obj, f"CONFIG_OR_SAVE_FAILED(lod={ok_lod},srgb={ok_srgb},saved={saved})")
    return (True, obj, "OK")


def duplicate_and_configure_texture(src_pkg: str, dest_pkg: str) -> Dict[str, Any]:
    """Duplicate src_pkg -> dest_pkg (if absent) with zero redirectors, then configure UI texture."""
    dest_dir = dest_pkg.rsplit("/", 1)[0]
    if not eal.does_directory_exist(dest_dir):
        eal.make_directory(dest_dir)

    existed_before = bool(eal.does_asset_exist(dest_pkg))
    duplicated = False
    if not existed_before:
        if not eal.does_asset_exist(src_pkg):
            return {
                "src": src_pkg,
                "dest": dest_pkg,
                "status": "SOURCE_MISSING",
                "existed_before": False,
                "duplicated": False,
            }
        duplicated = bool(eal.duplicate_asset(src_pkg, dest_pkg))
        if not duplicated or not eal.does_asset_exist(dest_pkg):
            return {
                "src": src_pkg,
                "dest": dest_pkg,
                "status": "DUPLICATE_FAILED",
                "existed_before": False,
                "duplicated": duplicated,
            }

    ok, tex, detail = configure_and_save_ui_texture(dest_pkg)
    return {
        "src": src_pkg,
        "dest": dest_pkg,
        "status": "OK" if ok else detail,
        "existed_before": existed_before,
        "duplicated": duplicated,
        "lod_group": str(tex.get_editor_property("lod_group")) if tex is not None else None,
        "srgb": bool(tex.get_editor_property("srgb")) if tex is not None else None,
    }


def relocate_portraits() -> Dict[str, Any]:
    """Duplicate all Texture2D assets from LEGACY_PORTRAITS_ROOT into DEST_PORTRAITS_ROOT."""
    if not eal.does_directory_exist(DEST_PORTRAITS_ROOT):
        eal.make_directory(DEST_PORTRAITS_ROOT)

    items: List[Dict[str, Any]] = []
    seen_dests: set[str] = set()

    if eal.does_directory_exist(LEGACY_PORTRAITS_ROOT):
        for asset_path in sorted(eal.list_assets(LEGACY_PORTRAITS_ROOT, recursive=True, include_folder=False)):
            src_pkg = asset_path.split(".")[0]
            src_obj = eal.load_asset(src_pkg)
            if not isinstance(src_obj, unreal.Texture2D):
                continue
            stem = src_pkg.rsplit("/", 1)[-1]
            dest_pkg = f"{DEST_PORTRAITS_ROOT}/{stem}"
            seen_dests.add(dest_pkg)
            items.append(duplicate_and_configure_texture(src_pkg, dest_pkg))

    # Idempotent pass: configure any Texture2D already residing in DEST_PORTRAITS_ROOT
    if eal.does_directory_exist(DEST_PORTRAITS_ROOT):
        for asset_path in sorted(eal.list_assets(DEST_PORTRAITS_ROOT, recursive=False, include_folder=False)):
            dest_pkg = asset_path.split(".")[0]
            if dest_pkg in seen_dests:
                continue
            ok, tex, detail = configure_and_save_ui_texture(dest_pkg)
            items.append({
                "src": None,
                "dest": dest_pkg,
                "status": "OK" if ok else detail,
                "existed_before": True,
                "duplicated": False,
                "lod_group": str(tex.get_editor_property("lod_group")) if tex is not None else None,
                "srgb": bool(tex.get_editor_property("srgb")) if tex is not None else None,
            })

    ok_count = sum(1 for item in items if item["status"] == "OK")
    fail_items = [item for item in items if item["status"] != "OK"]
    return {
        "total": len(items),
        "ok_count": ok_count,
        "failed_count": len(fail_items),
        "failed": fail_items,
        "assets": items,
    }


def resolve_expected_canonical_portraits(project_root: Path) -> Dict[str, str]:
    """Build mapping {FACTION_KEY: /Game/UI/...} for all 22 canonical factions."""
    expected = dict(FALLBACK_PORTRAIT_STEMS)
    manifest_path = project_root / "Content" / "Data" / "ww3_spec_manifest.json"
    if manifest_path.is_file():
        try:
            data = json.loads(manifest_path.read_text(encoding="utf-8-sig"))
            for fac in data.get("factions", []):
                if not isinstance(fac, dict):
                    continue
                fkey = str(fac.get("key") or "").strip().upper()
                if fkey not in expected:
                    continue
                raw = str(fac.get("portrait_texture_key") or "").strip()
                if raw.startswith(f"{LEGACY_PORTRAITS_ROOT}/"):
                    stem = raw.rsplit("/", 1)[-1]
                    expected[fkey] = f"{DEST_PORTRAITS_ROOT}/{stem}"
                elif raw.startswith("/Game/"):
                    expected[fkey] = raw
        except Exception as exc:
            unreal.log_warning(f"[W6Hygiene] Manifest portrait lookup fallback used: {exc}")
    return expected


def verify_loaded_texture(pkg_path: str) -> Dict[str, Any]:
    exists = bool(eal.does_asset_exist(pkg_path))
    obj = eal.load_asset(pkg_path) if exists else None
    loaded = isinstance(obj, unreal.Texture2D)
    return {
        "asset": pkg_path,
        "exists": exists,
        "loaded": loaded,
        "status": "OK" if loaded else "MISSING_OR_INVALID",
    }


def verify_canonical_22(project_root: Path) -> Dict[str, Any]:
    portrait_map = resolve_expected_canonical_portraits(project_root)

    portrait_checks: Dict[str, Any] = {}
    flag_checks: Dict[str, Any] = {}
    for fkey in CANONICAL_22:
        p_pkg = portrait_map[fkey]
        # Prefer dedicated /Game/UI/Portraits/<fkey>_leader0 if present for OB, else manifest target (T_Flag_OB)
        if fkey == "OB" and not p_pkg.startswith(f"{DEST_PORTRAITS_ROOT}/"):
            candidate = f"{DEST_PORTRAITS_ROOT}/OB_leader0"
            if eal.does_asset_exist(candidate):
                p_pkg = candidate
        portrait_checks[fkey] = verify_loaded_texture(p_pkg)
        flag_checks[fkey] = verify_loaded_texture(f"{DEST_FLAGS_ROOT}/T_Flag_{fkey}")

    portraits_ok = sum(1 for v in portrait_checks.values() if v["loaded"])
    flags_ok = sum(1 for v in flag_checks.values() if v["loaded"])
    return {
        "portraits_verified": portraits_ok,
        "portraits_expected": len(CANONICAL_22),
        "portraits": portrait_checks,
        "flags_verified": flags_ok,
        "flags_expected": len(CANONICAL_22),
        "flags": flag_checks,
    }


def main() -> None:
    args = parse_args()
    project_root = Path(args.project_root).resolve()
    report_path = Path(args.report).resolve()

    unreal.log("[W6Hygiene] Relocating menu_world -> /Game/UI/Backgrounds/T_MenuWorld")
    menu_world_reloc = duplicate_and_configure_texture(LEGACY_MENU_WORLD, DEST_MENU_WORLD)
    menu_world_verify = verify_loaded_texture(DEST_MENU_WORLD)

    unreal.log("[W6Hygiene] Relocating portraits -> /Game/UI/Portraits/")
    portraits_reloc = relocate_portraits()

    unreal.log("[W6Hygiene] Verifying 22 canonical nation portraits & flags")
    canonical_verify = verify_canonical_22(project_root)

    all_ok = (
        menu_world_reloc["status"] == "OK"
        and menu_world_verify["loaded"]
        and portraits_reloc["failed_count"] == 0
        and portraits_reloc["ok_count"] > 0
        and canonical_verify["portraits_verified"] == canonical_verify["portraits_expected"]
        and canonical_verify["flags_verified"] == canonical_verify["flags_expected"]
    )

    report = {
        "status": "OK" if all_ok else "FAILED",
        "project_root": str(project_root),
        "menu_world": {
            "relocation": menu_world_reloc,
            "verification": menu_world_verify,
        },
        "portraits": portraits_reloc,
        "canonical_22": canonical_verify,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(
        f"[W6Hygiene] COMPLETE ({report['status']}) "
        f"menu_world={menu_world_verify['status']} "
        f"portraits={portraits_reloc['ok_count']}/{portraits_reloc['total']} "
        f"canonical_portraits={canonical_verify['portraits_verified']}/22 "
        f"flags={canonical_verify['flags_verified']}/22 -> {report_path}"
    )
    if not all_ok:
        unreal.log_error(f"[W6Hygiene] Content hygiene failed; inspect {report_path}")
        raise SystemExit(1)


if __name__ == "__main__":
    main()
