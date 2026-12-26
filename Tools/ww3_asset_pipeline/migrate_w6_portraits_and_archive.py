#!/usr/bin/env python3
"""
WW3 — Wave 6 Manifest Portrait Migration & Legacy Archive Cleanup
=================================================================
Run in standard UE 5.8 Python (stdlib only) AFTER `ue5_w6_content_hygiene.py` exits:
  "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\ThirdParty\\Python3\\Win64\\python.exe" ^
      Tools/ww3_asset_pipeline/migrate_w6_portraits_and_archive.py

Tasks executed:
  1. Updates `Content/Data/ww3_spec_manifest.json` cleanly in-place (UTF-8):
     - Replaces every string occurrence of `/Game/ImportedFromBrowser/Textures/art/portraits/`
       with `/Game/UI/Portraits/`.
     - Replaces every string occurrence of `/Game/ImportedFromBrowser/Textures/menu_world`
       with `/Game/UI/Backgrounds/T_MenuWorld`.
     - Verifies 0 occurrences of `ImportedFromBrowser` remain anywhere in the manifest.
  2. Idempotently archives legacy bloat OUT of active `Content/` and repo root:
     - `Content/ImportedFromBrowser` -> `_Archive/ImportedFromBrowser`
     - `Content/Maps/L_AuditStage.umap` -> `_Archive/Maps/L_AuditStage.umap`
     - 14 legacy root `.py` scripts -> `_Archive/legacy_scripts/`
  3. Prints a structured JSON summary of manifest updates and archived counts/sizes.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Tuple

DEFAULT_PROJECT_ROOT = Path(r"C:\WW3_Build")

OLD_PORTRAIT_PREFIX = "/Game/ImportedFromBrowser/Textures/art/portraits/"
NEW_PORTRAIT_PREFIX = "/Game/UI/Portraits/"
OLD_MENU_WORLD = "/Game/ImportedFromBrowser/Textures/menu_world"
NEW_MENU_WORLD = "/Game/UI/Backgrounds/T_MenuWorld"

LEGACY_ROOT_SCRIPTS: Tuple[str, ...] = (
    "create_map.py",
    "fix_lighting.py",
    "fix_sun.py",
    "fix_ww3_map.py",
    "full_ww3_port.py",
    "import_all_ww3_assets.py",
    "import_browser_assets.py",
    "import_music.py",
    "populate_map.py",
    "ue5_batch_import.py",
    "ue5_unit_audit.py",
    "wire_ww3_gameplay.py",
    "_auto_import_browser_assets.py",
    "_ImportBrowserAndAudio.py",
)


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


def rewrite_manifest_strings(node: Any, counts: Dict[str, int]) -> Any:
    """Recursively replace legacy ImportedFromBrowser texture paths across all JSON values."""
    if isinstance(node, str):
        updated = node
        if OLD_PORTRAIT_PREFIX in updated:
            updated = updated.replace(OLD_PORTRAIT_PREFIX, NEW_PORTRAIT_PREFIX)
            counts["portrait_strings_replaced"] += 1
        if OLD_MENU_WORLD in updated:
            updated = updated.replace(OLD_MENU_WORLD, NEW_MENU_WORLD)
            counts["menu_world_strings_replaced"] += 1
        if "/Game/ImportedFromBrowser/Textures/menu-world" in updated:
            updated = updated.replace("/Game/ImportedFromBrowser/Textures/menu-world", NEW_MENU_WORLD)
            counts["menu_world_strings_replaced"] += 1
        return updated
    if isinstance(node, list):
        return [rewrite_manifest_strings(item, counts) for item in node]
    if isinstance(node, dict):
        return {k: rewrite_manifest_strings(v, counts) for k, v in node.items()}
    return node


def migrate_manifest(manifest_path: Path) -> Dict[str, Any]:
    with manifest_path.open("r", encoding="utf-8-sig") as handle:
        data = json.load(handle)

    counts = {
        "portrait_strings_replaced": 0,
        "menu_world_strings_replaced": 0,
    }
    updated_data = rewrite_manifest_strings(data, counts)
    serialized = json.dumps(updated_data, indent=2, ensure_ascii=False) + "\n"

    remaining_hits = serialized.lower().count("importedfrombrowser")
    if remaining_hits != 0:
        raise RuntimeError(
            f"Manifest still contains {remaining_hits} 'ImportedFromBrowser' occurrence(s) after migration."
        )

    atomic_write_utf8(manifest_path, serialized)
    return {
        "manifest": str(manifest_path),
        **counts,
        "remaining_imported_from_browser": remaining_hits,
    }


def measure_path(path: Path) -> Tuple[int, int]:
    """Return (file_count, total_bytes) for a file or directory."""
    if not path.exists():
        return (0, 0)
    if path.is_file():
        return (1, path.stat().st_size)
    files = 0
    total_bytes = 0
    for root, _, filenames in os.walk(path):
        for fname in filenames:
            fpath = Path(root) / fname
            files += 1
            try:
                total_bytes += fpath.stat().st_size
            except OSError:
                pass
    return (files, total_bytes)


def merge_move_dir(src_dir: Path, dst_dir: Path) -> None:
    """Safely merge src_dir into existing dst_dir and remove src_dir."""
    dst_dir.mkdir(parents=True, exist_ok=True)
    for root, dirs, files in os.walk(src_dir):
        rel = Path(root).relative_to(src_dir)
        target_root = dst_dir / rel
        target_root.mkdir(parents=True, exist_ok=True)
        for dname in dirs:
            (target_root / dname).mkdir(parents=True, exist_ok=True)
        for fname in files:
            src_file = Path(root) / fname
            dst_file = target_root / fname
            if dst_file.exists():
                dst_file.unlink()
            shutil.move(str(src_file), str(dst_file))
    shutil.rmtree(src_dir)


def archive_item(src: Path, dst: Path) -> Dict[str, Any]:
    """Idempotently move src -> dst without nesting when dst already exists."""
    if not src.exists():
        if dst.exists():
            files, size_bytes = measure_path(dst)
            return {
                "src": str(src),
                "dst": str(dst),
                "status": "already_archived",
                "files": files,
                "bytes": size_bytes,
            }
        return {
            "src": str(src),
            "dst": str(dst),
            "status": "missing_both",
            "files": 0,
            "bytes": 0,
        }

    files, size_bytes = measure_path(src)
    dst.parent.mkdir(parents=True, exist_ok=True)

    if src.is_dir():
        if dst.exists():
            merge_move_dir(src, dst)
        else:
            shutil.move(str(src), str(dst))
    else:
        if dst.exists():
            dst.unlink()
        shutil.move(str(src), str(dst))

    return {
        "src": str(src),
        "dst": str(dst),
        "status": "moved",
        "files": files,
        "bytes": size_bytes,
    }


def archive_legacy_bloat(project_root: Path) -> Dict[str, Any]:
    archive_root = project_root / "_Archive"
    entries: List[Dict[str, Any]] = []

    entries.append(
        archive_item(
            project_root / "Content" / "ImportedFromBrowser",
            archive_root / "ImportedFromBrowser",
        )
    )
    entries.append(
        archive_item(
            project_root / "Content" / "Maps" / "L_AuditStage.umap",
            archive_root / "Maps" / "L_AuditStage.umap",
        )
    )

    legacy_scripts_dir = archive_root / "legacy_scripts"
    script_entries: List[Dict[str, Any]] = []
    for name in LEGACY_ROOT_SCRIPTS:
        script_entries.append(archive_item(project_root / name, legacy_scripts_dir / name))

    moved_items = [e for e in entries + script_entries if e["status"] == "moved"]
    already_items = [e for e in entries + script_entries if e["status"] == "already_archived"]
    missing_items = [e for e in entries + script_entries if e["status"] == "missing_both"]

    moved_files = sum(e["files"] for e in moved_items)
    moved_bytes = sum(e["bytes"] for e in moved_items)
    total_archived_files = sum(e["files"] for e in entries + script_entries if e["status"] in ("moved", "already_archived"))
    total_archived_bytes = sum(e["bytes"] for e in entries + script_entries if e["status"] in ("moved", "already_archived"))

    return {
        "archive_root": str(archive_root),
        "moved_entries": len(moved_items),
        "already_archived_entries": len(already_items),
        "missing_entries": len(missing_items),
        "moved_files": moved_files,
        "moved_bytes": moved_bytes,
        "moved_mb": round(moved_bytes / (1024 * 1024), 2),
        "total_archived_files": total_archived_files,
        "total_archived_bytes": total_archived_bytes,
        "total_archived_mb": round(total_archived_bytes / (1024 * 1024), 2),
        "content_and_maps": entries,
        "legacy_scripts": {
            "total_expected": len(LEGACY_ROOT_SCRIPTS),
            "moved": sum(1 for e in script_entries if e["status"] == "moved"),
            "already_archived": sum(1 for e in script_entries if e["status"] == "already_archived"),
            "missing": [e["src"] for e in script_entries if e["status"] == "missing_both"],
        },
    }


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Migrate ww3_spec_manifest.json portrait paths and archive legacy Content/root bloat."
    )
    parser.add_argument("--project-root", default=str(DEFAULT_PROJECT_ROOT), help="Path to WW3_Build root")
    args = parser.parse_args()

    project_root = Path(args.project_root).resolve()
    manifest_path = project_root / "Content" / "Data" / "ww3_spec_manifest.json"
    if not manifest_path.is_file():
        raise FileNotFoundError(f"Manifest not found: {manifest_path}")

    manifest_summary = migrate_manifest(manifest_path)
    archive_summary = archive_legacy_bloat(project_root)

    summary = {
        "status": "OK",
        "project_root": str(project_root),
        "manifest_migration": manifest_summary,
        "archive": archive_summary,
    }
    print(json.dumps(summary, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
