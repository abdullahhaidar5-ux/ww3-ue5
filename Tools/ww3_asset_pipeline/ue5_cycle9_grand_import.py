#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 9 Grand Importer (4 HD 3D Bloc Leaders, 2 HD Base Defenses, 4 Global Hero Landmarks, 4 2K Officer Uniform Skins, 6 New Minimaps -> 132 Total)."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT  = Path(r"C:\WW3_Build\_Staging\Converted")
UNITS_DIR     = STAGING_ROOT / "Cycle9_Units"
LANDMARKS_DIR = STAGING_ROOT / "Cycle9_Landmarks"
SKINS2K_DIR   = STAGING_ROOT / "Cycle9_Skins2K"
MINIMAP_DIR   = STAGING_ROOT / "Minimaps"
REPORT_PATH   = Path(r"C:\WW3_Build\_Staging\Logs\cycle9_grand_import_report.json")

NEW_MINIMAPS = [
    "T_Minimap_new_york_harbor",
    "T_Minimap_athens_piraeus",
    "T_Minimap_barcelona_port",
    "T_Minimap_yucatan_cancun",
    "T_Minimap_bosphorus_black_sea",
    "T_Minimap_taiwan_kaohsiung",
]


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def make_import_task(src_path: Path, dest_dir: str, dest_name: str, replace: bool = True) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", str(src_path))
    t.set_editor_property("destination_path", dest_dir)
    t.set_editor_property("destination_name", dest_name)
    t.set_editor_property("replace_existing", replace)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", True)
    return t


def load_first(paths: List[str]) -> Optional[unreal.MaterialInterface]:
    for p in paths:
        if eal.does_asset_exist(p):
            obj = eal.load_asset(p)
            if isinstance(obj, unreal.MaterialInterface):
                return obj
    return None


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


def configure_tex(pkg: str, kind: str) -> Optional[unreal.Texture2D]:
    tex = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
    if not isinstance(tex, unreal.Texture2D):
        return None
    if kind == "N":
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        safe_set(tex, "srgb", False)
    elif kind == "ARM":
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        safe_set(tex, "srgb", False)
    elif kind == "UI":
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
        safe_set(tex, "srgb", True)
        safe_set(tex, "never_stream", True)
        safe_set(tex, "lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    else:
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        safe_set(tex, "srgb", True)
    eal.save_asset(pkg, only_if_is_dirty=False)
    return tex


def import_glb_clean(glb_path: Path, target_pkg: str) -> Optional[unreal.StaticMesh]:
    dest_dir, asset_name = target_pkg.rsplit("/", 1)
    src_subdir = f"{dest_dir}/{asset_name}_c9src"
    if eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)

    t = make_import_task(glb_path, src_subdir, asset_name, replace=True)
    asset_tools.import_asset_tasks([t])

    cands: List[Tuple[float, str, unreal.StaticMesh]] = []
    for ap in eal.list_assets(src_subdir, recursive=True):
        pkg = ap.split(".")[0]
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.StaticMesh):
            b = obj.get_bounds().box_extent
            vol = float(max(b.x, 1.0) * max(b.y, 1.0) * max(b.z, 1.0))
            bonus = 1e12 if obj.get_name().lower() == asset_name.lower() else 0.0
            cands.append((vol + bonus, pkg, obj))
    if not cands:
        if eal.does_directory_exist(src_subdir):
            eal.delete_directory(src_subdir)
        unreal.log_warning(f"[Cycle9Import] No StaticMesh from {glb_path}")
        return None

    cands.sort(key=lambda x: -x[0])
    best_pkg = cands[0][1]
    if eal.does_asset_exist(target_pkg):
        eal.delete_asset(target_pkg)
    sm = None
    if eal.duplicate_asset(best_pkg, target_pkg):
        sm = eal.load_asset(target_pkg)
    if eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)
    return sm if isinstance(sm, unreal.StaticMesh) else None


def import_c9_skins() -> Dict[str, unreal.MaterialInstanceConstant]:
    m_unit = eal.load_asset("/Game/Materials/M_WW3_CoH3_UnitSkinMaster")
    assert isinstance(m_unit, unreal.Material), "M_WW3_CoH3_UnitSkinMaster missing!"

    pngs = sorted(SKINS2K_DIR.glob("*.png")) if SKINS2K_DIR.is_dir() else []
    tasks = [make_import_task(p, "/Game/Textures/Cycle9_2K", f"T_C9_{p.stem}") for p in pngs]
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    sets: Dict[str, Dict[str, Optional[unreal.Texture2D]]] = {}
    for p in pngs:
        stem = p.stem
        if stem.endswith("_D"): base, kind = stem[:-2], "D"
        elif stem.endswith("_N"): base, kind = stem[:-2], "N"
        elif stem.endswith("_ARM"): base, kind = stem[:-4], "ARM"
        else: continue
        tex = configure_tex(f"/Game/Textures/Cycle9_2K/T_C9_{stem}", kind)
        sets.setdefault(base, {})[kind] = tex

    mis: Dict[str, unreal.MaterialInstanceConstant] = {}
    for name, maps in sorted(sets.items()):
        mi_pkg = f"/Game/Materials/Cycle9_2K/MI_C9_{name}"
        mi = load_or_create_mi(mi_pkg, m_unit)
        if maps.get("D"): mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", maps["D"])
        if maps.get("N"): mel.set_material_instance_texture_parameter_value(mi, "NormalTex", maps["N"])
        if maps.get("ARM"): mel.set_material_instance_texture_parameter_value(mi, "ARMTex", maps["ARM"])
        mel.set_material_instance_scalar_parameter_value(mi, "UVTile", 2.0)
        mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.06, 1.06, 1.05, 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        mis[name] = mi

    # Also create authentic oxidized Copper-Patina MI for Statue of Liberty (using weathered steel normal/ARM + verdigris tint!)
    copper_pkg = "/Game/Materials/Cycle9_2K/MI_C9_Statue_Copper_Patina"
    mi_cop = load_or_create_mi(copper_pkg, m_unit)
    t_steel_d = eal.load_asset("/Game/Textures/Cycle6_2K/T_C6_Bridge_Weathered_Steel_D")
    t_steel_n = eal.load_asset("/Game/Textures/Cycle6_2K/T_C6_Bridge_Weathered_Steel_N")
    t_steel_a = eal.load_asset("/Game/Textures/Cycle6_2K/T_C6_Bridge_Weathered_Steel_ARM")
    if isinstance(t_steel_d, unreal.Texture2D): mel.set_material_instance_texture_parameter_value(mi_cop, "DiffuseTex", t_steel_d)
    if isinstance(t_steel_n, unreal.Texture2D): mel.set_material_instance_texture_parameter_value(mi_cop, "NormalTex", t_steel_n)
    if isinstance(t_steel_a, unreal.Texture2D): mel.set_material_instance_texture_parameter_value(mi_cop, "ARMTex", t_steel_a)
    mel.set_material_instance_scalar_parameter_value(mi_cop, "UVTile", 2.0)
    mel.set_material_instance_vector_parameter_value(mi_cop, "ColorTint", unreal.LinearColor(0.44, 0.78, 0.68, 1.0))
    mel.update_material_instance(mi_cop)
    eal.save_asset(copper_pkg, only_if_is_dirty=False)
    mis["Statue_Copper_Patina"] = mi_cop
    return mis


def import_c9_units(c9_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, int]:
    mi_skin   = load_first(["/Game/Materials/M_WW3_CoH3_HumanSkin"])
    mi_west   = c9_mis.get("Leader_West_OCP_Multicam")   or load_first(["/Game/Materials/UnitSkins2K/MI_Skin2K_Tank_NATO_Woodland"])
    mi_east   = c9_mis.get("Leader_East_EMR_Digiflora")  or load_first(["/Game/Materials/UnitSkins2K/MI_Skin2K_Tank_East_Olive"])
    mi_axis   = c9_mis.get("Leader_Axis_Desert_Officer") or load_first(["/Game/Materials/UnitSkins2K/MI_Skin2K_Tank_Desert_Tan"])
    mi_pac    = c9_mis.get("Leader_Pac_Type21_Camo")     or mi_west
    mi_gear   = load_first(["/Game/Materials/Cycle6_2K/MI_C6_HEMTT_Logistics_Drab", "/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_conc   = load_first(["/Game/Materials/CoH3_PBR/MI_PH_Concrete"])
    mi_armor  = load_first(["/Game/Materials/Cycle4_2K/MI_C4_SAM_Desert_Tan", "/Game/Materials/Cycle6_2K/MI_C6_MBT_NATO_Tan_ERA"])
    mi_metal  = load_first(["/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_glass  = load_first(["/Game/Materials/CoH3_PBR/MI_PH_DarkGlass"])

    out: Dict[str, int] = {}
    if not UNITS_DIR.is_dir():
        return out

    for glb in sorted(UNITS_DIR.glob("SM_WW3_*.glb")):
        name = glb.stem
        target_pkg = f"/Game/Assets/Cycle9/{name}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            out[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sn = str(entry.material_slot_name).lower()
            if "humanskin" in sn or "skin" in sn:
                mat = mi_skin
            elif "leader_west" in sn or ("west" in name.lower() and "leader" in sn):
                mat = mi_west
            elif "leader_east" in sn or ("east" in name.lower() and "leader" in sn):
                mat = mi_east
            elif "leader_axis" in sn or ("axis" in name.lower() and "leader" in sn):
                mat = mi_axis
            elif "leader_pac" in sn or ("pac" in name.lower() and "leader" in sn):
                mat = mi_pac
            elif "tacgear" in sn or "gear" in sn:
                mat = mi_gear
            elif "glass" in sn or "optic" in sn:
                mat = mi_glass
            elif "concrete" in sn:
                mat = mi_conc
            elif "def_armor" in sn or "armor" in sn:
                mat = mi_armor
            elif "metal" in sn or "gunmetal" in sn:
                mat = mi_metal
            else:
                mat = mi_armor
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        out[name] = len(sm_mats)
    return out


def import_c9_landmarks(c9_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, int]:
    mi_copper = c9_mis.get("Statue_Copper_Patina") or load_first(["/Game/Materials/Cycle6_2K/MI_C6_Bridge_Weathered_Steel"])
    mi_steel  = load_first(["/Game/Materials/Cycle6_2K/MI_C6_Bridge_Weathered_Steel", "/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_conc   = load_first(["/Game/Materials/CoH3_PBR/MI_PH_Concrete"])
    mi_glass  = load_first(["/Game/Materials/CoH3_PBR/MI_PH_DarkGlass"])
    mi_lime   = load_first(["/Game/Materials/CoH3_PBR/MI_PH_StoneRuin", "/Game/Materials/CoH3_PBR/MI_PH_PlasterWall", "/Game/Materials/CoH3_PBR/MI_PH_Concrete"])

    out: Dict[str, int] = {}
    if not LANDMARKS_DIR.is_dir():
        return out

    for glb in sorted(LANDMARKS_DIR.glob("SM_WW3_Hero_*.glb")):
        name = glb.stem
        target_pkg = f"/Game/Assets/HeroLandmarks/{name}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            out[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sn = str(entry.material_slot_name).lower()
            if "copper" in sn:
                mat = mi_copper
            elif "glass" in sn:
                mat = mi_glass
            elif "limestone" in sn or "stone" in sn:
                mat = mi_lime
            elif "concrete" in sn:
                mat = mi_conc
            else:
                mat = mi_steel
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        out[name] = len(sm_mats)
    return out


def import_c9_minimaps() -> int:
    tasks = []
    imported_stems: List[str] = []
    for stem in NEW_MINIMAPS:
        p = MINIMAP_DIR / f"{stem}.png"
        if p.is_file():
            tasks.append(make_import_task(p, "/Game/UI/Minimap", stem))
            imported_stems.append(stem)
    if tasks:
        asset_tools.import_asset_tasks(tasks)
        for stem in imported_stems:
            configure_tex(f"/Game/UI/Minimap/{stem}", "UI")
    return len(imported_stems)


def main() -> None:
    c9_mis    = import_c9_skins()
    units     = import_c9_units(c9_mis)
    landmarks = import_c9_landmarks(c9_mis)
    mms       = import_c9_minimaps()

    report = {
        "c9_skins2k": sorted(list(c9_mis.keys())),
        "c9_hd_leaders_and_defenses": units,
        "c9_hero_landmarks": landmarks,
        "c9_minimaps_imported": mms,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle9Import] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
