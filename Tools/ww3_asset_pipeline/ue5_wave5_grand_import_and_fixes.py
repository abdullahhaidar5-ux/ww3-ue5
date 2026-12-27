#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 5 Grand Headless Importer & Level/Material Fixer
====================================================================
Run inside EDITOR.lock:
  UnrealEditor-Cmd.exe "C:\\WW3_Build\\WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash ^
    -abslog="C:\\WW3_Build\\Saved\\Logs\\wave5_grand_import.log" ^
    -ExecutePythonScript="C:/WW3_Build/Tools/ww3_asset_pipeline/ue5_wave5_grand_import_and_fixes.py"

Performs in ONE headless session:
  1. Import 4 military GLBs -> /Game/Assets/Cycle1/ (MissileSilo Base/DoorL/DoorR, DroneCarrier_HD)
  2. Import 4 Arab Salim landmark GLBs -> /Game/Assets/Landmarks/
  3. Import 22 Real-Figure Faction Leader GLBs -> /Game/Assets/Leaders/
  4. Import Arab Salim DEM terrain GLB + Minimap PNG -> /Game/Maps/Terrain/
  5. Import 11 Wave 5 Realism SFX WAVs -> /Game/Audio/Combat/Realism/ (with looping flags)
  6. Fix complex-as-simple Chaos TriMesh collision on ALL /Game/Maps/Terrain/SM_WW3_Terrain_* assets
  7. Upgrade MI_WW3_Gunmetal from rusty green container to dark parkerized ordnance steel
  8. Fix L_MainMenu.umap tilted Abrams & staging pad (Pitch=-28/-8 -> Yaw=-28/-8, Pitch=0, Roll=0)
  9. Disable collision on WW3_Env_WaterPlane inside WW3_Main.umap so coastal NavGrid hits real terrain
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

STAGING_W5 = Path(r"C:\WW3_Build\_Staging\Wave5Assets")
GLB_DIR = STAGING_W5 / "glb"
LEADERS_GLB_DIR = STAGING_W5 / "leaders_glb"
WAV_DIR = STAGING_W5 / "wav"
MODELS_MANIFEST = STAGING_W5 / "wave5_models_manifest.json"
LEADERS_MANIFEST = STAGING_W5 / "wave5_leaders_manifest.json"
TERRAIN_GLB_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Terrains")
REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\wave5_grand_import_report.json")

MAT_MASTER_PKG = "/Game/Materials/M_WW3_RealismPBR"
MAT_INST_DIR = "/Game/Materials/Realism"
CYCLE1_DIR = "/Game/Assets/Cycle1"
LANDMARKS_DIR = "/Game/Assets/Landmarks"
LEADERS_DIR = "/Game/Assets/Leaders"
TERRAIN_DIR = "/Game/Maps/Terrain"
AUDIO_DIR = "/Game/Audio/Combat/Realism"

MILITARY_MODELS = [
    "SM_WW3_MissileSilo_Base",
    "SM_WW3_MissileSilo_DoorL",
    "SM_WW3_MissileSilo_DoorR",
    "SM_WW3_Unit_DroneCarrier_HD",
]

LANDMARK_MODELS = [
    "SM_WW3_LM_NabiSalimShrine",
    "SM_WW3_LM_ArabSalimMosque",
    "SM_WW3_LM_LebaneseVilla",
    "SM_WW3_LM_MleetaLookout",
]

LEADER_NATIONS = [
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
]

WAV_SPECS: List[Tuple[str, bool]] = [
    ("SFX_Silo_Klaxon_Warning", False),
    ("SFX_Silo_Ignition_Roar", False),
    ("SFX_Jet_Afterburner_Loop", True),
    ("SFX_Jet_Flyby_Sonic", False),
    ("SFX_Turret_Traverse_Loop", True),
    ("SFX_Infantry_Footstep_01", False),
    ("SFX_Infantry_Footstep_02", False),
    ("SFX_Infantry_Reload_01", False),
    ("SFX_Gun_Suppressed_01", False),
    ("SFX_Gun_Suppressed_02", False),
    ("SFX_Warzone_Distant_Bed_Loop", True),
]


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def make_import_task(src_path: Path, dest_dir: str, dest_name: str, replace: bool = True, save: bool = True) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", str(src_path))
    t.set_editor_property("destination_path", dest_dir)
    t.set_editor_property("destination_name", dest_name)
    t.set_editor_property("replace_existing", replace)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", save)
    return t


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
        raise RuntimeError(f"Failed creating MI {pkg_path}")
    mel.set_material_instance_parent(mi, parent_mat)
    return mi


def ensure_master_material() -> unreal.Material:
    if eal.does_asset_exist(MAT_MASTER_PKG):
        m = eal.load_asset(MAT_MASTER_PKG)
        if isinstance(m, unreal.Material):
            return m
    raise RuntimeError(f"Missing master material {MAT_MASTER_PKG}")


def build_mis_from_manifest(master_mat: unreal.Material, manifest_path: Path, mi_subdir: str) -> Dict[str, Dict[str, unreal.MaterialInstanceConstant]]:
    by_asset: Dict[str, Dict[str, unreal.MaterialInstanceConstant]] = {}
    if not manifest_path.is_file():
        unreal.log_warning(f"[Wave5Import] Manifest not found: {manifest_path}")
        return by_asset
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    entries = data.get("assets", data.get("leaders", []))
    created_cache: Dict[str, unreal.MaterialInstanceConstant] = {}
    for entry in entries:
        aname = entry.get("name", "")
        if not aname:
            continue
        slot_map: Dict[str, unreal.MaterialInstanceConstant] = {}
        for mdef in entry.get("materials", []):
            mname = mdef.get("name", "")
            if not mname:
                continue
            safe_mname = "".join(c if (c.isalnum() or c == "_") else "_" for c in mname)
            mi_pkg = f"{mi_subdir}/MI_{safe_mname}"
            if mi_pkg in created_cache:
                slot_map[mname] = created_cache[mi_pkg]
                continue
            mi = load_or_create_mi(mi_pkg, master_mat)
            bc = mdef.get("base_color", [0.4, 0.4, 0.4, 1.0])
            ec = mdef.get("emissive_color", [0.0, 0.0, 0.0])
            mel.set_material_instance_vector_parameter_value(
                mi, "BaseColor", unreal.LinearColor(float(bc[0]), float(bc[1]), float(bc[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(mi, "Metallic", float(mdef.get("metallic", 0.08)))
            mel.set_material_instance_scalar_parameter_value(mi, "Specular", float(mdef.get("specular", 0.45)))
            mel.set_material_instance_scalar_parameter_value(mi, "Roughness", float(mdef.get("roughness", 0.62)))
            mel.set_material_instance_vector_parameter_value(
                mi, "EmissiveColor", unreal.LinearColor(float(ec[0]), float(ec[1]), float(ec[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(
                mi, "EmissiveStrength", float(mdef.get("emissive_strength", 0.0))
            )
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg, only_if_is_dirty=False)
            created_cache[mi_pkg] = mi
            slot_map[mname] = mi
        by_asset[aname] = slot_map
    return by_asset


def import_glb_to_pkg(glb_path: Path, dest_dir: str, asset_name: str) -> Optional[unreal.StaticMesh]:
    target_pkg = f"{dest_dir}/{asset_name}"
    src_subdir = f"{dest_dir}/{asset_name}_w5src"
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
        if eal.does_directory_exist(src_subdir):
            eal.delete_directory(src_subdir)
        return None

    candidates.sort(key=lambda x: -x[0])
    best_pkg = candidates[0][1]

    if eal.does_asset_exist(target_pkg):
        if not eal.delete_asset(target_pkg):
            t_dir = make_import_task(glb_path, dest_dir, asset_name, replace=True, save=True)
            asset_tools.import_asset_tasks([t_dir])
            sm_direct = eal.load_asset(target_pkg)
            if eal.does_directory_exist(src_subdir):
                eal.delete_directory(src_subdir)
            return sm_direct if isinstance(sm_direct, unreal.StaticMesh) else None

    if eal.duplicate_asset(best_pkg, target_pkg):
        sm = eal.load_asset(target_pkg)
        if eal.does_directory_exist(src_subdir):
            eal.delete_directory(src_subdir)
        if isinstance(sm, unreal.StaticMesh):
            eal.save_asset(target_pkg, only_if_is_dirty=False)
            return sm

    if eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)
    return None


def bind_slots(sm: unreal.StaticMesh, target_pkg: str, slot_mis: Dict[str, unreal.MaterialInstanceConstant]) -> int:
    fallback_mi = next(iter(slot_mis.values()), None)
    sm_mats = sm.get_editor_property("static_materials")
    bound = 0
    for idx, entry in enumerate(sm_mats):
        sname = str(entry.material_slot_name)
        mi = slot_mis.get(sname)
        if mi is None:
            low = sname.lower()
            for k, v in slot_mis.items():
                if k.lower() == low or k.lower() in low or low in k.lower():
                    mi = v
                    break
        if mi is None:
            mi = fallback_mi
        if mi is not None:
            sm.set_material(idx, mi)
            bound += 1
    eal.save_asset(target_pkg, only_if_is_dirty=False)
    return bound


def import_models_and_leaders(master_mat: unreal.Material) -> Dict[str, Any]:
    models_mis = build_mis_from_manifest(master_mat, MODELS_MANIFEST, f"{MAT_INST_DIR}/Wave5")
    leaders_mis = build_mis_from_manifest(master_mat, LEADERS_MANIFEST, f"{MAT_INST_DIR}/Leaders")

    res_models: Dict[str, Any] = {}
    failed: List[str] = []

    for name in MILITARY_MODELS:
        glb = GLB_DIR / f"{name}.glb"
        if not glb.is_file():
            res_models[name] = "MISSING_GLB"
            failed.append(name)
            continue
        sm = import_glb_to_pkg(glb, CYCLE1_DIR, name)
        if sm is None:
            res_models[name] = "IMPORT_FAIL"
            failed.append(name)
            continue
        b = bind_slots(sm, f"{CYCLE1_DIR}/{name}", models_mis.get(name, {}))
        res_models[name] = {"status": "OK", "slots_bound": b}

    for name in LANDMARK_MODELS:
        glb = GLB_DIR / f"{name}.glb"
        if not glb.is_file():
            res_models[name] = "MISSING_GLB"
            failed.append(name)
            continue
        sm = import_glb_to_pkg(glb, LANDMARKS_DIR, name)
        if sm is None:
            res_models[name] = "IMPORT_FAIL"
            failed.append(name)
            continue
        b = bind_slots(sm, f"{LANDMARKS_DIR}/{name}", models_mis.get(name, {}))
        res_models[name] = {"status": "OK", "slots_bound": b}

    res_leaders: Dict[str, Any] = {}
    for nat in LEADER_NATIONS:
        name = f"SM_WW3_Leader_{nat}"
        glb = LEADERS_GLB_DIR / f"{name}.glb"
        if not glb.is_file():
            res_leaders[name] = "MISSING_GLB"
            failed.append(name)
            continue
        sm = import_glb_to_pkg(glb, LEADERS_DIR, name)
        if sm is None:
            res_leaders[name] = "IMPORT_FAIL"
            failed.append(name)
            continue
        b = bind_slots(sm, f"{LEADERS_DIR}/{name}", leaders_mis.get(name, {}))
        res_leaders[name] = {"status": "OK", "slots_bound": b}

    return {"models": res_models, "leaders": res_leaders, "failed": failed}


def import_arab_salim_terrain() -> Dict[str, Any]:
    out: Dict[str, Any] = {}
    glb = TERRAIN_GLB_DIR / "SM_WW3_Terrain_ArabSalim.glb"
    if glb.is_file():
        sm = import_glb_to_pkg(glb, TERRAIN_DIR, "SM_WW3_Terrain_ArabSalim")
        if sm is not None:
            # Apply M_WW3_CoH3_Terrain if present
            tmat_pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
            if eal.does_asset_exist(tmat_pkg):
                tmat = eal.load_asset(tmat_pkg)
                if tmat is not None:
                    sm.set_material(0, tmat)
            eal.save_asset(f"{TERRAIN_DIR}/SM_WW3_Terrain_ArabSalim", only_if_is_dirty=False)
            out["terrain_mesh"] = "OK"
        else:
            out["terrain_mesh"] = "IMPORT_FAIL"
    else:
        out["terrain_mesh"] = "MISSING_GLB"

    mm = TERRAIN_GLB_DIR / "T_WW3_Minimap_ArabSalim.png"
    if mm.is_file():
        t = make_import_task(mm, TERRAIN_DIR, "T_WW3_Minimap_ArabSalim", replace=True, save=True)
        asset_tools.import_asset_tasks([t])
        tex = eal.load_asset(f"{TERRAIN_DIR}/T_WW3_Minimap_ArabSalim")
        if tex is not None:
            safe_set(tex, "srgb", True)
            eal.save_loaded_asset(tex, only_if_is_dirty=False)
            out["minimap_tex"] = "OK"
        else:
            out["minimap_tex"] = "LOAD_FAIL"
    else:
        out["minimap_tex"] = "MISSING_PNG"
    return out


def fix_all_terrain_collisions() -> Dict[str, Any]:
    """Fix Chaos TriMesh Complex-As-Simple collision on ALL /Game/Maps/Terrain/SM_WW3_Terrain_* assets."""
    fixed: List[str] = []
    errors: List[str] = []
    if not eal.does_directory_exist(TERRAIN_DIR):
        return {"fixed": fixed, "errors": ["MISSING_TERRAIN_DIR"]}

    for ap in sorted(eal.list_assets(TERRAIN_DIR, recursive=False)):
        pkg = ap.split(".")[0]
        if "SM_WW3_Terrain_" not in pkg:
            continue
        sm = eal.load_asset(pkg)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        try:
            safe_set(sm, "allow_cpu_access", True)
            bs = sm.get_editor_property("body_setup")
            if bs is not None:
                bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
                try:
                    agg = bs.get_editor_property("agg_geom")
                    if agg is not None:
                        safe_set(agg, "convex_elems", [])
                        safe_set(agg, "box_elems", [])
                        safe_set(agg, "sphere_elems", [])
                        safe_set(agg, "sphyl_elems", [])
                        bs.set_editor_property("agg_geom", agg)
                except Exception:
                    pass
                sm.set_editor_property("body_setup", bs)
            try:
                unreal.EditorStaticMeshLibrary.set_allow_cpu_access(sm, True)
            except Exception:
                pass
            sm.post_edit_change()
            eal.save_asset(pkg, only_if_is_dirty=False)
            fixed.append(pkg.rsplit("/", 1)[-1])
        except Exception as exc:
            errors.append(f"{pkg}: {exc}")
    return {"fixed_count": len(fixed), "fixed": fixed, "errors": errors}


def import_wave5_audio() -> Dict[str, Any]:
    tasks: List[unreal.AssetImportTask] = []
    meta: Dict[str, Tuple[str, bool]] = {}
    missing: List[str] = []
    for wav_name, is_loop in WAV_SPECS:
        p = WAV_DIR / f"{wav_name}.wav"
        if not p.is_file():
            missing.append(wav_name)
            continue
        tasks.append(make_import_task(p, AUDIO_DIR, wav_name, replace=True, save=False))
        meta[f"{AUDIO_DIR}/{wav_name}"] = (wav_name, is_loop)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    ok: List[str] = []
    failed: List[str] = list(missing)
    for pkg, (wav_name, is_loop) in meta.items():
        asset = eal.load_asset(pkg)
        if asset is None:
            failed.append(wav_name)
            continue
        safe_set(asset, "looping", is_loop)
        safe_set(
            asset,
            "virtualization_mode",
            unreal.VirtualizationMode.PLAY_WHEN_SILENT if is_loop else unreal.VirtualizationMode.RESTART,
        )
        safe_set(asset, "sound_group", unreal.SoundGroup.SOUNDGROUP_EFFECTS)
        if eal.save_loaded_asset(asset, only_if_is_dirty=False):
            ok.append(f"{wav_name}(loop={is_loop})")
        else:
            failed.append(wav_name)
    return {"ok_count": len(ok), "ok": ok, "failed": failed}


def upgrade_gunmetal_material(master_mat: unreal.Material) -> str:
    """Reparent MI_WW3_Gunmetal from rusty green shipping container to dark parkerized ordnance steel."""
    pkg = "/Game/Materials/Blocs/MI_WW3_Gunmetal"
    if not eal.does_asset_exist(pkg):
        return "NOT_FOUND"
    mi = eal.load_asset(pkg)
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        return "NOT_MI"
    mel.set_material_instance_parent(mi, master_mat)
    mel.set_material_instance_vector_parameter_value(mi, "BaseColor", unreal.LinearColor(0.13, 0.14, 0.15, 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "Metallic", 0.86)
    mel.set_material_instance_scalar_parameter_value(mi, "Specular", 0.58)
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", 0.32)
    mel.set_material_instance_scalar_parameter_value(mi, "EmissiveStrength", 0.0)
    mel.update_material_instance(mi)
    eal.save_asset(pkg, only_if_is_dirty=False)
    return "OK_PARKERIZED_STEEL"


def fix_main_menu_tilted_actors() -> Dict[str, Any]:
    """Fix L_MainMenu.umap actors tilted in Pitch instead of Yaw due to Rotator(roll,pitch,yaw) arg order."""
    lvl_pkg = "/Game/Maps/L_MainMenu"
    if not eal.does_asset_exist(lvl_pkg):
        return {"status": "MISSING_LEVEL"}
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(lvl_pkg)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    fixed_actors: List[str] = []
    for a in actor_sub.get_all_level_actors():
        lbl = a.get_actor_label()
        if not lbl.startswith("WW3_Menu"):
            continue
        if isinstance(a, (unreal.CameraActor, unreal.DirectionalLight, unreal.SpotLight, unreal.PointLight)):
            continue
        rot = a.get_actor_rotation()
        # Any grounded diorama prop/tank/pad/soldier with |Pitch| > 2 deg and Yaw == 0 had Yaw accidentally placed in Pitch!
        if abs(rot.pitch) > 2.0 and abs(rot.yaw) < 0.5 and abs(rot.roll) < 0.5:
            new_yaw = rot.pitch
            a.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=new_yaw), teleport_physics=True)
            fixed_actors.append(f"{lbl}: pitch={rot.pitch:.1f} -> yaw={new_yaw:.1f}")
    lvl_sub.save_current_level()
    return {"status": "OK", "fixed_count": len(fixed_actors), "fixed": fixed_actors}


def fix_ww3_main_waterplane_collision() -> Dict[str, Any]:
    """Disable physics/query collision on WW3_Env_WaterPlane in WW3_Main.umap so coastal NavGrid hits real DEM terrain."""
    lvl_pkg = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(lvl_pkg):
        return {"status": "MISSING_LEVEL"}
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(lvl_pkg)
    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    changed: List[str] = []
    for a in actor_sub.get_all_level_actors():
        lbl = a.get_actor_label()
        if "WaterPlane" in lbl or "ShoreFoam" in lbl:
            a.set_actor_enable_collision(False)
            for comp in a.get_components_by_class(unreal.PrimitiveComponent):
                comp.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            changed.append(lbl)
    lvl_sub.save_current_level()
    return {"status": "OK", "changed": changed}


def main() -> int:
    master_mat = ensure_master_material()
    report: Dict[str, Any] = {}
    report["models_and_leaders"] = import_models_and_leaders(master_mat)
    report["arab_salim_terrain"] = import_arab_salim_terrain()
    report["terrain_collisions"] = fix_all_terrain_collisions()
    report["wave5_audio"] = import_wave5_audio()
    report["gunmetal_upgrade"] = upgrade_gunmetal_material(master_mat)
    report["main_menu_fix"] = fix_main_menu_tilted_actors()
    report["ww3_main_waterplane"] = fix_ww3_main_waterplane_collision()

    has_fail = bool(report["models_and_leaders"]["failed"] or report["wave5_audio"]["failed"])
    report["status"] = "PARTIAL_FAIL" if has_fail else "OK"
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Wave5GrandImport] COMPLETE ({report['status']}) -> {REPORT_PATH}")
    return 0 if not has_fail else 2


if __name__ == "__main__":
    rc = main()
    if rc != 0:
        sys.exit(rc)
