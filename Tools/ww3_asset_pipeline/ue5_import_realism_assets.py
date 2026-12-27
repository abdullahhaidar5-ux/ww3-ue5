#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 3 Realism 3D Assets & Combat SFX Headless Importer
======================================================================
Run by orchestrator inside EDITOR.lock (do NOT invoke UnrealEditor* from subagents):
  UnrealEditor-Cmd.exe "C:\\WW3_Build\\WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash ^
    -abslog="C:\\WW3_Build\\Saved\\Logs\\ue5_import_realism_assets.log" ^
    -ExecutePythonScript="C:\\WW3_Build\\Tools\\ww3_asset_pipeline\\ue5_import_realism_assets.py"

Imports:
  1. 6 authentic military PBR StaticMeshes from C:\\WW3_Build\\_Staging\\RealismAssets\\glb\\
     into /Game/Assets/Cycle1/:
       - SM_WW3_Drone_Shahed
       - SM_WW3_Drone_FPV
       - SM_WW3_Missile_Cruise
       - SM_WW3_Missile_Ballistic
       - SM_WW3_Shell_Artillery
       - SM_WW3_OilDerrick
     Creates/updates project-owned /Game/Materials/M_WW3_RealismPBR and per-slot
     MaterialInstanceConstants under /Game/Materials/Realism/ using exact PBR
     colors/metallic/roughness/emissive from realism_assets_manifest.json so no slot
     ever renders flat grey.

  2. 8 48kHz 16-bit mono WAV SFX from C:\\WW3_Build\\_Staging\\RealismAssets\\wav\\
     into /Game/Audio/Combat/Realism/:
       - SFX_Shahed_Buzz_Loop       (looping=True)
       - SFX_Shahed_Dive
       - SFX_Incoming_Whistle_01
       - SFX_Incoming_Whistle_02
       - SFX_Missile_VLS_Launch_01
       - SFX_Missile_VLS_Launch_02
       - SFX_Explosion_Massive_01
       - SFX_Explosion_Massive_02
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT = Path(r"C:\WW3_Build\_Staging\RealismAssets")
GLB_DIR = STAGING_ROOT / "glb"
WAV_DIR = STAGING_ROOT / "wav"
ASSETS_MANIFEST = STAGING_ROOT / "realism_assets_manifest.json"
REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\realism_assets_import_report.json")

MESH_DEST_DIR = "/Game/Assets/Cycle1"
MAT_MASTER_PKG = "/Game/Materials/M_WW3_RealismPBR"
MAT_INST_DIR = "/Game/Materials/Realism"
AUDIO_DEST_DIR = "/Game/Audio/Combat/Realism"

EXPECTED_MESHES = [
    "SM_WW3_Drone_Shahed",
    "SM_WW3_Drone_FPV",
    "SM_WW3_Missile_Cruise",
    "SM_WW3_Missile_Ballistic",
    "SM_WW3_Shell_Artillery",
    "SM_WW3_OilDerrick",
]

WAV_SPECS: List[Tuple[str, bool]] = [
    ("SFX_Shahed_Buzz_Loop", True),
    ("SFX_Shahed_Dive", False),
    ("SFX_Incoming_Whistle_01", False),
    ("SFX_Incoming_Whistle_02", False),
    ("SFX_Missile_VLS_Launch_01", False),
    ("SFX_Missile_VLS_Launch_02", False),
    ("SFX_Explosion_Massive_01", False),
    ("SFX_Explosion_Massive_02", False),
]


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def must_connect(src: Any, src_pin: str, dst: Any, dst_pin: str, lbl: str) -> None:
    if not mel.connect_material_expressions(src, src_pin, dst, dst_pin):
        raise RuntimeError(f"Connect failed [{lbl}]: {src}.{src_pin} -> {dst}.{dst_pin}")


def must_connect_prop(src: Any, src_pin: str, prop: unreal.MaterialProperty, lbl: str) -> None:
    if not mel.connect_material_property(src, src_pin, prop):
        raise RuntimeError(f"Prop connect failed [{lbl}]: {src}.{src_pin} -> {prop}")


def make_import_task(src_path: Path, dest_dir: str, dest_name: str, replace: bool = True, save: bool = True) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", str(src_path))
    t.set_editor_property("destination_path", dest_dir)
    t.set_editor_property("destination_name", dest_name)
    t.set_editor_property("replace_existing", replace)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", save)
    return t


def load_or_create_material(pkg_path: str) -> unreal.Material:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.Material):
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mat = asset_tools.create_asset(name, parent, unreal.Material, unreal.MaterialFactoryNew())
    if not isinstance(mat, unreal.Material):
        raise RuntimeError(f"Failed creating material {pkg_path}")
    return mat


def load_or_create_mi(pkg_path: str, parent_mat: unreal.MaterialInterface) -> unreal.MaterialInstanceConstant:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.set_material_instance_parent(obj, parent_mat)
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mi = asset_tools.create_asset(name, parent, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        raise RuntimeError(f"Failed creating MaterialInstanceConstant {pkg_path}")
    mel.set_material_instance_parent(mi, parent_mat)
    return mi


def ensure_realism_master_material() -> unreal.Material:
    """Create/refresh project-owned PBR master material M_WW3_RealismPBR (instancing-ready)."""
    mat = load_or_create_material(MAT_MASTER_PKG)
    mel.delete_all_material_expressions(mat)
    safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    safe_set(mat, "used_with_instanced_static_meshes", True)

    p_bc = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -420, -240)
    p_bc.set_editor_property("parameter_name", "BaseColor")
    p_bc.set_editor_property("default_value", unreal.LinearColor(0.35, 0.35, 0.35, 1.0))
    must_connect_prop(p_bc, "RGB", unreal.MaterialProperty.MP_BASE_COLOR, "realism.bc")

    p_met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -420, -40)
    p_met.set_editor_property("parameter_name", "Metallic")
    p_met.set_editor_property("default_value", 0.15)
    must_connect_prop(p_met, "", unreal.MaterialProperty.MP_METALLIC, "realism.met")

    p_spec = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -420, 60)
    p_spec.set_editor_property("parameter_name", "Specular")
    p_spec.set_editor_property("default_value", 0.50)
    must_connect_prop(p_spec, "", unreal.MaterialProperty.MP_SPECULAR, "realism.spec")

    p_rough = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -420, 160)
    p_rough.set_editor_property("parameter_name", "Roughness")
    p_rough.set_editor_property("default_value", 0.50)
    must_connect_prop(p_rough, "", unreal.MaterialProperty.MP_ROUGHNESS, "realism.rough")

    p_emc = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -640, 320)
    p_emc.set_editor_property("parameter_name", "EmissiveColor")
    p_emc.set_editor_property("default_value", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))

    p_ems = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -640, 480)
    p_ems.set_editor_property("parameter_name", "EmissiveStrength")
    p_ems.set_editor_property("default_value", 0.0)

    em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 360)
    must_connect(p_emc, "RGB", em_mul, "A", "realism.emA")
    must_connect(p_ems, "", em_mul, "B", "realism.emB")
    must_connect_prop(em_mul, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR, "realism.em")

    mel.recompile_material(mat)
    eal.save_asset(MAT_MASTER_PKG, only_if_is_dirty=False)
    return mat


def create_material_instances_from_manifest(
    master_mat: unreal.Material,
    manifest_data: Dict[str, Any],
) -> Dict[str, Dict[str, unreal.MaterialInstanceConstant]]:
    """Create MI_<SlotName> under /Game/Materials/Realism/ for every asset/slot in manifest."""
    by_asset: Dict[str, Dict[str, unreal.MaterialInstanceConstant]] = {}
    for asset_entry in manifest_data.get("assets", []):
        asset_name = asset_entry["name"]
        slot_map: Dict[str, unreal.MaterialInstanceConstant] = {}
        for mdef in asset_entry.get("materials", []):
            mname = mdef["name"]
            mi_pkg = f"{MAT_INST_DIR}/MI_{mname}"
            mi = load_or_create_mi(mi_pkg, master_mat)

            bc = mdef.get("base_color", [0.4, 0.4, 0.4, 1.0])
            ec = mdef.get("emissive_color", [0.0, 0.0, 0.0])
            mel.set_material_instance_vector_parameter_value(
                mi, "BaseColor", unreal.LinearColor(float(bc[0]), float(bc[1]), float(bc[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(mi, "Metallic", float(mdef.get("metallic", 0.1)))
            mel.set_material_instance_scalar_parameter_value(mi, "Specular", float(mdef.get("specular", 0.5)))
            mel.set_material_instance_scalar_parameter_value(mi, "Roughness", float(mdef.get("roughness", 0.5)))
            mel.set_material_instance_vector_parameter_value(
                mi, "EmissiveColor", unreal.LinearColor(float(ec[0]), float(ec[1]), float(ec[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(
                mi, "EmissiveStrength", float(mdef.get("emissive_strength", 0.0))
            )
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg, only_if_is_dirty=False)
            slot_map[mname] = mi
        by_asset[asset_name] = slot_map
    return by_asset


def import_glb_as_static_mesh(glb_path: Path, dest_dir: str, asset_name: str) -> Tuple[Optional[unreal.StaticMesh], str]:
    """Import GLB into staging subdir and promote primary StaticMesh cleanly to dest_dir/asset_name."""
    target_pkg = f"{dest_dir}/{asset_name}"
    src_subdir = f"{dest_dir}/{asset_name}_realism_src"
    if eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)

    t = make_import_task(glb_path, src_subdir, asset_name, replace=True, save=True)
    asset_tools.import_asset_tasks([t])

    candidates: List[Tuple[float, str, unreal.StaticMesh]] = []
    if eal.does_directory_exist(src_subdir):
        for ap in eal.list_assets(src_subdir, recursive=True):
            pkg = ap.split(".")[0]
            obj = eal.load_asset(pkg)
            if isinstance(obj, unreal.StaticMesh):
                b = obj.get_bounds().box_extent
                vol = float(max(b.x, 1.0) * max(b.y, 1.0) * max(b.z, 1.0))
                bonus = 1e12 if obj.get_name().lower() == asset_name.lower() else 0.0
                candidates.append((vol + bonus, pkg, obj))

    if not candidates:
        unreal.log_warning(f"[RealismImport] No StaticMesh produced from {glb_path}")
        return None, src_subdir

    candidates.sort(key=lambda x: -x[0])
    best_pkg = candidates[0][1]

    if eal.does_asset_exist(target_pkg):
        if not eal.delete_asset(target_pkg):
            # Fallback: import directly onto target_pkg if existing asset is referenced
            t_direct = make_import_task(glb_path, dest_dir, asset_name, replace=True, save=True)
            asset_tools.import_asset_tasks([t_direct])
            sm_direct = eal.load_asset(target_pkg)
            if isinstance(sm_direct, unreal.StaticMesh):
                return sm_direct, src_subdir

    if eal.duplicate_asset(best_pkg, target_pkg):
        sm = eal.load_asset(target_pkg)
        if isinstance(sm, unreal.StaticMesh):
            eal.save_asset(target_pkg, only_if_is_dirty=False)
            return sm, src_subdir

    return candidates[0][2], src_subdir


def resolve_slot_mi(
    slot_name: str,
    asset_mis: Dict[str, unreal.MaterialInstanceConstant],
    fallback_mi: Optional[unreal.MaterialInstanceConstant],
) -> Optional[unreal.MaterialInstanceConstant]:
    if slot_name in asset_mis:
        return asset_mis[slot_name]
    low = slot_name.lower()
    for k, mi in asset_mis.items():
        if k.lower() == low or k.lower() in low or low in k.lower():
            return mi
    return fallback_mi


def import_realism_meshes(manifest_data: Dict[str, Any]) -> Dict[str, Any]:
    master_mat = ensure_realism_master_material()
    asset_mi_map = create_material_instances_from_manifest(master_mat, manifest_data)

    results: Dict[str, Any] = {}
    failed: List[str] = []

    for mesh_name in EXPECTED_MESHES:
        glb_path = GLB_DIR / f"{mesh_name}.glb"
        if not glb_path.is_file():
            unreal.log_error(f"[RealismImport] Missing GLB: {glb_path}")
            results[mesh_name] = {"status": "MISSING_GLB"}
            failed.append(mesh_name)
            continue

        sm, src_subdir = import_glb_as_static_mesh(glb_path, MESH_DEST_DIR, mesh_name)
        if not isinstance(sm, unreal.StaticMesh):
            if eal.does_directory_exist(src_subdir):
                eal.delete_directory(src_subdir)
            results[mesh_name] = {"status": "IMPORT_FAILED"}
            failed.append(mesh_name)
            continue

        slot_mis = asset_mi_map.get(mesh_name, {})
        fallback_mi = next(iter(slot_mis.values()), None)
        sm_mats = sm.get_editor_property("static_materials")
        bound_slots: List[str] = []

        for idx, entry in enumerate(sm_mats):
            sname = str(entry.material_slot_name)
            mi = resolve_slot_mi(sname, slot_mis, fallback_mi)
            if mi is not None:
                sm.set_material(idx, mi)
                bound_slots.append(f"{idx}:{sname}->{mi.get_name()}")
            else:
                bound_slots.append(f"{idx}:{sname}->UNBOUND")

        target_pkg = f"{MESH_DEST_DIR}/{mesh_name}"
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        if eal.does_directory_exist(src_subdir):
            eal.delete_directory(src_subdir)

        results[mesh_name] = {
            "status": "OK",
            "ue_path": target_pkg,
            "slot_count": len(sm_mats),
            "slots": bound_slots,
        }
        unreal.log(f"[RealismImport] Mesh OK: {target_pkg} ({len(sm_mats)} slots)")

    eal.save_directory(MESH_DEST_DIR, only_if_is_dirty=False, recursive=False)
    eal.save_directory(MAT_INST_DIR, only_if_is_dirty=False, recursive=False)
    return {"meshes": results, "failed": failed}


def import_realism_audio() -> Dict[str, Any]:
    tasks: List[unreal.AssetImportTask] = []
    meta_by_pkg: Dict[str, Tuple[str, bool]] = {}
    missing: List[str] = []

    for wav_name, is_loop in WAV_SPECS:
        wav_path = WAV_DIR / f"{wav_name}.wav"
        if not wav_path.is_file():
            unreal.log_error(f"[RealismImport] Missing WAV: {wav_path}")
            missing.append(wav_name)
            continue
        t = make_import_task(wav_path, AUDIO_DEST_DIR, wav_name, replace=True, save=False)
        tasks.append(t)
        meta_by_pkg[f"{AUDIO_DEST_DIR}/{wav_name}"] = (wav_name, is_loop)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    results: Dict[str, Any] = {}
    failed: List[str] = list(missing)

    for pkg_path, (wav_name, is_loop) in meta_by_pkg.items():
        asset = eal.load_asset(pkg_path)
        if asset is None:
            unreal.log_error(f"[RealismImport] Failed to load imported USoundWave: {pkg_path}")
            results[wav_name] = {"status": "LOAD_FAILED"}
            failed.append(wav_name)
            continue

        # UE C++ USoundWave::bLooping is exposed in UE Python as "looping"
        loop_ok = safe_set(asset, "looping", is_loop)
        safe_set(
            asset,
            "virtualization_mode",
            unreal.VirtualizationMode.PLAY_WHEN_SILENT if is_loop else unreal.VirtualizationMode.RESTART,
        )
        safe_set(asset, "sound_group", unreal.SoundGroup.SOUNDGROUP_EFFECTS)

        saved = eal.save_loaded_asset(asset, only_if_is_dirty=False)
        results[wav_name] = {
            "status": "OK" if saved else "SAVE_FAILED",
            "ue_path": pkg_path,
            "looping": is_loop,
            "loop_prop_set": loop_ok,
        }
        if not saved:
            failed.append(wav_name)
        else:
            unreal.log(f"[RealismImport] Audio OK: {pkg_path} (looping={is_loop})")

    eal.save_directory(AUDIO_DEST_DIR, only_if_is_dirty=False, recursive=True)
    return {"audio": results, "failed": failed}


def main() -> int:
    if not ASSETS_MANIFEST.is_file():
        unreal.log_error(f"[RealismImport] Manifest not found: {ASSETS_MANIFEST}")
        return 1

    manifest_data = json.loads(ASSETS_MANIFEST.read_text(encoding="utf-8"))
    mesh_res = import_realism_meshes(manifest_data)
    audio_res = import_realism_audio()

    report = {
        "status": "OK" if not mesh_res["failed"] and not audio_res["failed"] else "PARTIAL_FAIL",
        "meshes": mesh_res,
        "audio": audio_res,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[RealismImport] COMPLETE ({report['status']}) -> {REPORT_PATH}")
    return 0 if report["status"] == "OK" else 2


if __name__ == "__main__":
    rc = main()
    if rc != 0:
        sys.exit(rc)
