#!/usr/bin/env python3
"""
WW3 — Wave 6 Ship-Readiness CI Gate
===================================
Verifies all Wave 6 hygiene, manifest, config, plugin, UI asset, and C++ runtime invariants
on `C:\\WW3_Build` (stdlib only):

  1. `Content/ImportedFromBrowser` does NOT exist.
  2. `Content/Maps/L_AuditStage.umap` does NOT exist.
  3. `Content/Data/ww3_spec_manifest.json` has 0 occurrences of `ImportedFromBrowser`.
  4. `Config/DefaultGame.ini` has 0 occurrences of `ImportedFromBrowser` and includes `/Game/VFX`.
  5. `WW3.uproject` has `WebBrowserWidget` disabled (`"Enabled": false`).
  6. `Content/UI/Portraits/` has >= 22 `.uasset` files AND `Content/UI/Backgrounds/T_MenuWorld.uasset` exists.
  7. `Content/UI/Flags/` has all 22 canonical `T_Flag_<KEY>.uasset` files.
  8. `Source/` has 0 active runtime path strings containing `/Game/ImportedFromBrowser/`
     (excluding self-test verification check strings in `RunWave5SelfTest` / `RunWave6SelfTest`).
  9. 0 legacy dead `.py` scripts remaining in repo root `C:\\WW3_Build\\`.

Usage:
  "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\ThirdParty\\Python3\\Win64\\python.exe" ^
      Tools/ww3_asset_pipeline/validate_w6_ship_ready.py [--project-root C:\\WW3_Build]
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path
from typing import Dict, List, Tuple

DEFAULT_PROJECT_ROOT = Path(r"C:\WW3_Build")

CANONICAL_22: Tuple[str, ...] = (
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
)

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

SELFTEST_SIG_RE = re.compile(r"\b(?:RunWave5SelfTest|RunWave6SelfTest)\s*\(")


def strip_cpp_comments_preserving_lines(text: str) -> List[str]:
    """Strip C/C++ `/* ... */` and `// ...` comments while keeping 1:1 line numbers."""
    out: List[str] = []
    i = 0
    n = len(text)
    in_block = False
    in_string = False
    in_char = False

    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""

        if in_block:
            if ch == "*" and nxt == "/":
                in_block = False
                out.append("  ")
                i += 2
            elif ch == "\n":
                out.append("\n")
                i += 1
            else:
                out.append(" ")
                i += 1
            continue

        if in_string:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == '"':
                in_string = False
            elif ch == "\n":
                in_string = False
            i += 1
            continue

        if in_char:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == "'" or ch == "\n":
                in_char = False
            i += 1
            continue

        if ch == "/" and nxt == "*":
            in_block = True
            out.append("  ")
            i += 2
            continue
        if ch == "/" and nxt == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == '"':
            in_string = True
        elif ch == "'":
            in_char = True

        out.append(ch)
        i += 1

    return "".join(out).splitlines()


def find_active_source_legacy_refs(source_dir: Path) -> List[str]:
    """Find active runtime `/Game/ImportedFromBrowser/` strings outside Wave5/Wave6 self-tests."""
    hits: List[str] = []
    if not source_dir.is_dir():
        return [f"Source directory missing: {source_dir}"]

    exts = {".h", ".hpp", ".cpp", ".inl", ".cs"}
    for path in sorted(source_dir.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in exts:
            continue
        raw = path.read_text(encoding="utf-8", errors="replace")
        if "/game/importedfrombrowser/" not in raw.lower():
            continue

        lines = strip_cpp_comments_preserving_lines(raw)
        in_selftest = False
        brace_depth = 0
        saw_open_brace = False

        for lineno, line in enumerate(lines, start=1):
            if not in_selftest and SELFTEST_SIG_RE.search(line) and ";" not in line.split(")", 1)[-1]:
                in_selftest = True
                brace_depth = 0
                saw_open_brace = False

            if in_selftest:
                opens = line.count("{")
                closes = line.count("}")
                if opens > 0:
                    saw_open_brace = True
                brace_depth += opens - closes
                if saw_open_brace and brace_depth <= 0:
                    in_selftest = False
                continue

            if "/game/importedfrombrowser/" in line.lower():
                rel = path.relative_to(source_dir.parent)
                hits.append(f"{rel}:{lineno}: {line.strip()}")

    return hits


def run_checks(project_root: Path) -> List[Tuple[str, bool, str]]:
    results: List[Tuple[str, bool, str]] = []

    # 1. Content/ImportedFromBrowser does NOT exist
    imp_dir = project_root / "Content" / "ImportedFromBrowser"
    results.append((
        "1_no_content_imported_from_browser",
        not imp_dir.exists(),
        f"Absent ({imp_dir})" if not imp_dir.exists() else f"Directory still exists: {imp_dir}",
    ))

    # 2. Content/Maps/L_AuditStage.umap does NOT exist
    audit_map = project_root / "Content" / "Maps" / "L_AuditStage.umap"
    results.append((
        "2_no_audit_stage_map",
        not audit_map.exists(),
        f"Absent ({audit_map})" if not audit_map.exists() else f"File still exists: {audit_map}",
    ))

    # 3. ww3_spec_manifest.json has 0 occurrences of ImportedFromBrowser
    manifest_path = project_root / "Content" / "Data" / "ww3_spec_manifest.json"
    if not manifest_path.is_file():
        results.append(("3_manifest_zero_legacy", False, f"Missing manifest: {manifest_path}"))
    else:
        manifest_text = manifest_path.read_text(encoding="utf-8-sig")
        count = manifest_text.lower().count("importedfrombrowser")
        results.append((
            "3_manifest_zero_legacy",
            count == 0,
            f"0 ImportedFromBrowser occurrences in {manifest_path.name}"
            if count == 0
            else f"Found {count} ImportedFromBrowser occurrence(s) in {manifest_path}",
        ))

    # 4. Config/DefaultGame.ini has 0 occurrences of ImportedFromBrowser and includes /Game/VFX
    ini_path = project_root / "Config" / "DefaultGame.ini"
    if not ini_path.is_file():
        results.append(("4_default_game_ini", False, f"Missing DefaultGame.ini: {ini_path}"))
    else:
        ini_text = ini_path.read_text(encoding="utf-8", errors="replace")
        legacy_count = ini_text.lower().count("importedfrombrowser")
        has_vfx = "/game/vfx" in ini_text.lower()
        ok4 = legacy_count == 0 and has_vfx
        results.append((
            "4_default_game_ini",
            ok4,
            "0 ImportedFromBrowser refs and /Game/VFX present"
            if ok4
            else f"legacy_refs={legacy_count}, has_vfx={has_vfx}",
        ))

    # 5. WW3.uproject has WebBrowserWidget disabled ("Enabled": false)
    uproject_path = project_root / "WW3.uproject"
    if not uproject_path.is_file():
        results.append(("5_uproject_webbrowser_disabled", False, f"Missing uproject: {uproject_path}"))
    else:
        uproj = json.loads(uproject_path.read_text(encoding="utf-8-sig"))
        plugins = uproj.get("Plugins", [])
        wb = [p for p in plugins if isinstance(p, dict) and p.get("Name") == "WebBrowserWidget"]
        ok5 = len(wb) == 1 and wb[0].get("Enabled") is False
        detail5 = (
            "WebBrowserWidget Enabled=false"
            if ok5
            else f"Expected WebBrowserWidget Enabled=false, found={wb}"
        )
        results.append(("5_uproject_webbrowser_disabled", ok5, detail5))

    # 6. Content/UI/Portraits/ has >= 22 .uasset files AND Content/UI/Backgrounds/T_MenuWorld.uasset exists
    portraits_dir = project_root / "Content" / "UI" / "Portraits"
    portrait_files = sorted(portraits_dir.glob("*.uasset")) if portraits_dir.is_dir() else []
    menu_world_uasset = project_root / "Content" / "UI" / "Backgrounds" / "T_MenuWorld.uasset"
    ok6 = len(portrait_files) >= 22 and menu_world_uasset.is_file()
    results.append((
        "6_ui_portraits_and_menu_world",
        ok6,
        f"portraits={len(portrait_files)} (>=22), T_MenuWorld={menu_world_uasset.is_file()}",
    ))

    # 7. Content/UI/Flags/ has all 22 canonical T_Flag_<KEY>.uasset files
    flags_dir = project_root / "Content" / "UI" / "Flags"
    missing_flags = [
        f"T_Flag_{k}.uasset"
        for k in CANONICAL_22
        if not (flags_dir / f"T_Flag_{k}.uasset").is_file()
    ]
    ok7 = len(missing_flags) == 0
    results.append((
        "7_ui_flags_22",
        ok7,
        "All 22 canonical T_Flag_<KEY>.uasset files present"
        if ok7
        else f"Missing flags ({len(missing_flags)}): {missing_flags}",
    ))

    # 8. Source/ has 0 active runtime /Game/ImportedFromBrowser/ strings (excluding RunWave5SelfTest / RunWave6SelfTest)
    source_hits = find_active_source_legacy_refs(project_root / "Source")
    ok8 = len(source_hits) == 0
    results.append((
        "8_source_zero_active_legacy_paths",
        ok8,
        "0 active /Game/ImportedFromBrowser/ strings in Source/"
        if ok8
        else f"Found {len(source_hits)} active ref(s): {source_hits[:5]}",
    ))

    # 9. 0 legacy dead .py scripts remaining in repo root
    root_py = sorted(p.name for p in project_root.glob("*.py"))
    legacy_present = [name for name in LEGACY_ROOT_SCRIPTS if (project_root / name).exists()]
    ok9 = len(root_py) == 0 and len(legacy_present) == 0
    results.append((
        "9_root_zero_legacy_py",
        ok9,
        "0 .py scripts in repo root"
        if ok9
        else f"Root .py files present ({len(root_py)}): {root_py}",
    ))

    return results


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate Wave 6 ship-readiness invariants.")
    parser.add_argument("--project-root", default=str(DEFAULT_PROJECT_ROOT), help="Path to WW3_Build root")
    args = parser.parse_args()

    project_root = Path(args.project_root).resolve()
    results = run_checks(project_root)

    failures = 0
    for name, passed, detail in results:
        tag = "PASS" if passed else "FAIL"
        print(f"[{tag}] {name}: {detail}")
        if not passed:
            failures += 1

    overall = "PASS" if failures == 0 else "FAIL"
    print(f"WW3_W6_SHIP_GATE={overall} ({len(results) - failures}/{len(results)} checks passed)")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
