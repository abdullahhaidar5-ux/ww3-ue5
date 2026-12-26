r"""
WW3 (UE 5.8) — Headless Batch Turret & Hull Importer (`W3-004`)
================================================================
Imports all `*_hull.glb` and `*_turret.glb` meshes from
`C:\WW3_Build\_Staging\Converted\Turrets\` into `/Game/Assets/Turrets/`
via UE 5.8 Interchange (`unreal.AssetImportTask`), preserving materials,
enabling Nanite on every StaticMesh, auto-saving cleanly, and writing
`C:\WW3_Build\_Staging\Logs\w3_turret_import_report.json`.

Usage:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject ^
      -ExecutePythonScript=Tools/ww3_asset_pipeline/ue5_import_turrets.py ^
      -unattended -nop4 -nosplash -NullRHI
"""

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal


DEFAULT_TURRETS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Turrets")
DEFAULT_DEST_ROOT = "/Game/Assets/Turrets"
DEFAULT_REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\w3_turret_import_report.json")


def _parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        argv = sys.argv[1:]
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--input-dir", default=str(DEFAULT_TURRETS_DIR))
    parser.add_argument("--dest-root", default=DEFAULT_DEST_ROOT)
    parser.add_argument("--report", default=str(DEFAULT_REPORT_PATH))
    args, _ = parser.parse_known_args(argv)
    return args


def _find_static_meshes(eal, sm_sub, folder_path: str) -> List[Tuple[str, unreal.StaticMesh]]:
    if not eal.does_directory_exist(folder_path):
        return []
    found: List[Tuple[str, unreal.StaticMesh]] = []
    for asset_path in sorted(eal.list_assets(folder_path, recursive=True, include_folder=False)):
        pkg = asset_path.split(".")[0]
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.StaticMesh):
            found.append((pkg, obj))
    # Sort primary largest-vert StaticMesh first if Interchange emitted sub-meshes
    found.sort(
        key=lambda item: sm_sub.get_number_verts(item[1], 0) if hasattr(sm_sub, "get_number_verts") else 0,
        reverse=True,
    )
    return found


def _enable_nanite_and_save(eal, pkg_path: str, mesh: unreal.StaticMesh) -> Tuple[bool, bool]:
    nanite_ok = False
    try:
        ns = mesh.get_editor_property("nanite_settings")
        if not ns.enabled:
            ns.enabled = True
            mesh.set_editor_property("nanite_settings", ns)
        nanite_ok = bool(mesh.get_editor_property("nanite_settings").enabled)
    except Exception as exc:
        unreal.log_warning(f"[W3TurretImport] Nanite property warn on {pkg_path}: {exc}")

    saved = bool(eal.save_asset(pkg_path, only_if_is_dirty=False))
    return nanite_ok, saved


def import_turrets(input_dir: Path, dest_root: str, report_path: Path) -> Dict[str, Any]:
    eal = unreal.EditorAssetLibrary
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)

    if not input_dir.is_dir():
        report = {
            "status": "ERROR",
            "reason": f"Input directory does not exist: {input_dir}",
            "imported_count": 0,
            "assets": {},
        }
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        unreal.log_error(f"[W3TurretImport] {report['reason']}")
        return report

    glb_files = sorted(
        list(input_dir.glob("*_hull.glb")) + list(input_dir.glob("*_turret.glb")),
        key=lambda p: p.name.lower(),
    )

    tasks: List[unreal.AssetImportTask] = []
    staged: List[Tuple[str, Path, str]] = []
    for glb in glb_files:
        stem = glb.stem
        dest_dir = f"{dest_root.rstrip('/')}/{stem}"
        task = unreal.AssetImportTask()
        task.filename = str(glb)
        task.destination_path = dest_dir
        task.destination_name = stem
        task.replace_existing = True
        task.automated = True
        task.save = True
        tasks.append(task)
        staged.append((stem, glb, dest_dir))

    if tasks:
        unreal.log(f"[W3TurretImport] Importing {len(tasks)} turret/hull GLBs into {dest_root} via Interchange...")
        asset_tools.import_asset_tasks(tasks)

    manifest_path = input_dir / "turret_manifest.json"
    turret_manifest: Dict[str, Any] = {}
    if manifest_path.is_file():
        try:
            turret_manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        except Exception as exc:
            unreal.log_warning(f"[W3TurretImport] Could not parse turret_manifest.json: {exc}")

    assets_report: Dict[str, Any] = {}
    failed: List[str] = []

    for stem, glb, dest_dir in staged:
        meshes = _find_static_meshes(eal, sm_sub, dest_dir)
        if not meshes:
            failed.append(stem)
            unreal.log_warning(f"[W3TurretImport] No StaticMesh found under {dest_dir} for {glb.name}")
            continue

        primary_pkg, primary_mesh = meshes[0]
        nanite_ok, saved_mesh = _enable_nanite_and_save(eal, primary_pkg, primary_mesh)
        eal.save_directory(dest_dir, only_if_is_dirty=False, recursive=True)

        bbox = primary_mesh.get_bounding_box()
        size = bbox.max - bbox.min
        mat_names = [
            str(m.material_interface.get_name()) if m.material_interface else "NONE"
            for m in primary_mesh.static_materials
        ]
        verts = 0
        try:
            verts = int(sm_sub.get_number_verts(primary_mesh, 0))
        except Exception:
            pass

        model_key = stem.rsplit("_", 1)[0]
        ring_offset = (
            turret_manifest.get("models", {}).get(model_key, {}).get("turret_ring_offset_cm")
        )

        assets_report[stem] = {
            "source_glb": str(glb),
            "ue_asset": primary_pkg,
            "nanite_enabled": nanite_ok,
            "saved": saved_mesh,
            "verts_lod0": verts,
            "size_cm": [round(float(size.x), 2), round(float(size.y), 2), round(float(size.z), 2)],
            "bbox_min_cm": [round(float(bbox.min.x), 2), round(float(bbox.min.y), 2), round(float(bbox.min.z), 2)],
            "bbox_max_cm": [round(float(bbox.max.x), 2), round(float(bbox.max.y), 2), round(float(bbox.max.z), 2)],
            "materials": mat_names,
            "turret_ring_offset_cm": ring_offset,
        }

    report = {
        "status": "OK" if not failed and assets_report else ("PARTIAL" if assets_report else "ERROR"),
        "input_dir": str(input_dir),
        "dest_root": dest_root,
        "glb_found": len(glb_files),
        "imported_count": len(assets_report),
        "failed_count": len(failed),
        "failed": failed,
        "assets": assets_report,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(
        f"[W3TurretImport] COMPLETE: {len(assets_report)}/{len(glb_files)} imported -> {report_path}"
    )
    return report


def main() -> None:
    args = _parse_args()
    import_turrets(
        input_dir=Path(args.input_dir),
        dest_root=args.dest_root,
        report_path=Path(args.report),
    )


if __name__ == "__main__":
    main()
