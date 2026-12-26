#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 3 Grand Asset, 6 Hero Landmarks, Street View Props, HD Technical/Dozer & 2K Road/Car Skins Importer."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT  = Path(r"C:\WW3_Build\_Staging\Converted")
LANDMARKS_DIR = STAGING_ROOT / "Cycle3_Landmarks"
VEHICLES_DIR  = STAGING_ROOT / "Cycle3_Vehicles"
SKINS2K_DIR   = STAGING_ROOT / "Cycle3_Skins2K"
REPORT_PATH   = Path(r"C:\WW3_Build\_Staging\Logs\cycle3_grand_import_report.json")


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
    else:
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        safe_set(tex, "srgb", True)
    eal.save_asset(pkg, only_if_is_dirty=False)
    return tex


def import_glb_clean(glb_path: Path, target_pkg: str) -> Optional[unreal.StaticMesh]:
    dest_dir, asset_name = target_pkg.rsplit("/", 1)
    src_subdir = f"{dest_dir}/{asset_name}_c3src"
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
        unreal.log_warning(f"[Cycle3Import] No StaticMesh from {glb_path}")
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


# ==============================================================================
# STEP 1: Import 6 Cycle 3 2K Road / Car / Dozer / Tire PBR Skins
# ==============================================================================
def import_c3_2k_skins() -> Dict[str, unreal.MaterialInstanceConstant]:
    m_unit = eal.load_asset("/Game/Materials/M_WW3_CoH3_UnitSkinMaster")
    assert isinstance(m_unit, unreal.Material), "M_WW3_CoH3_UnitSkinMaster missing!"

    pngs = sorted(SKINS2K_DIR.glob("*.png")) if SKINS2K_DIR.is_dir() else []
    tasks = [make_import_task(p, "/Game/Textures/Cycle3_2K", f"T_C3_{p.stem}") for p in pngs]
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    sets: Dict[str, Dict[str, Optional[unreal.Texture2D]]] = {}
    for p in pngs:
        stem = p.stem
        if stem.endswith("_D"): base, kind = stem[:-2], "D"
        elif stem.endswith("_N"): base, kind = stem[:-2], "N"
        elif stem.endswith("_ARM"): base, kind = stem[:-4], "ARM"
        else: continue
        tex = configure_tex(f"/Game/Textures/Cycle3_2K/T_C3_{stem}", kind)
        sets.setdefault(base, {})[kind] = tex

    mis: Dict[str, unreal.MaterialInstanceConstant] = {}
    for name, maps in sorted(sets.items()):
        mi_pkg = f"/Game/Materials/Cycle3_2K/MI_C3_{name}"
        mi = load_or_create_mi(mi_pkg, m_unit)
        if maps.get("D"): mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", maps["D"])
        if maps.get("N"): mel.set_material_instance_texture_parameter_value(mi, "NormalTex", maps["N"])
        if maps.get("ARM"): mel.set_material_instance_texture_parameter_value(mi, "ARMTex", maps["ARM"])
        mel.set_material_instance_scalar_parameter_value(mi, "UVTile", 1.0)
        mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.08, 1.08, 1.06, 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        mis[name] = mi
    return mis


# ==============================================================================
# STEP 2: Upgrade Existing AsphaltRoadSeg & ParkedSedan with Worn Asphalt & Car Paint!
# ==============================================================================
def upgrade_existing_street_assets(c3_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, bool]:
    out = {"road_upgraded": False, "sedan_upgraded": False}
    mi_asph = c3_mis.get("OSM_Asphalt_Worn")
    mi_car  = c3_mis.get("Car_Sedan_Slate")
    mi_tire = c3_mis.get("Tire_Rubber_Mud")
    mi_glass = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkGlass")

    road_pkg = "/Game/Assets/StreetProps/SM_WW3_Prop_AsphaltRoadSeg"
    if mi_asph and eal.does_asset_exist(road_pkg):
        sm = eal.load_asset(road_pkg)
        if isinstance(sm, unreal.StaticMesh):
            for idx, entry in enumerate(sm.get_editor_property("static_materials")):
                if "asphalt" in str(entry.material_slot_name).lower():
                    sm.set_material(idx, mi_asph)
                    out["road_upgraded"] = True
            if out["road_upgraded"]:
                eal.save_asset(road_pkg, only_if_is_dirty=False)

    sedan_pkg = "/Game/Assets/StreetProps/SM_WW3_Prop_ParkedSedan"
    if mi_car and eal.does_asset_exist(sedan_pkg):
        sm = eal.load_asset(sedan_pkg)
        if isinstance(sm, unreal.StaticMesh):
            for idx, entry in enumerate(sm.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                if "glass" in sn and mi_glass:
                    sm.set_material(idx, mi_glass)
                elif ("asphalt" in sn or "tire" in sn) and mi_tire:
                    sm.set_material(idx, mi_tire)
                else:
                    sm.set_material(idx, mi_car)
                    out["sedan_upgraded"] = True
            if out["sedan_upgraded"]:
                eal.save_asset(sedan_pkg, only_if_is_dirty=False)
    return out


# ==============================================================================
# STEP 3: Import 6 New Hero Landmarks + 4 New Google Street View Props
# ==============================================================================
def import_c3_landmarks_and_props(c3_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, Any]:
    slot_map = {
        "carpaint":  c3_mis.get("Car_Sedan_White") or c3_mis.get("Car_Sedan_Slate"),
        "asphalt":   c3_mis.get("OSM_Asphalt_Worn") or eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_OSM_Asphalt"),
        "concrete":  eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Concrete"),
        "plaster":   eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DamagedPlaster"),
        "brick":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_ClayPlaster"),
        "stone":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_StoneWall"),
        "rooftile":  eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_TerracottaRoof"),
        "metalrust": eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CorrugatedIron"),
        "metal":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Gunmetal"),
        "glass":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkGlass"),
        "wood":      eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkWood"),
    }
    def_mi = slot_map["concrete"]

    heroes: Dict[str, int] = {}
    props: Dict[str, int] = {}
    if not LANDMARKS_DIR.is_dir():
        return {"heroes": heroes, "props": props}

    for glb in sorted(LANDMARKS_DIR.glob("*.glb")):
        name = glb.stem
        is_hero = name.startswith("SM_WW3_Hero_")
        dest_dir = "/Game/Assets/HeroLandmarks" if is_hero else "/Game/Assets/StreetProps"
        target_pkg = f"{dest_dir}/{name}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            (heroes if is_hero else props)[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sname = str(entry.material_slot_name).lower()
            chosen = def_mi
            for k, mi in slot_map.items():
                if k in sname and mi:
                    chosen = mi
                    break
            if chosen:
                sm.set_material(idx, chosen)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        (heroes if is_hero else props)[name] = len(sm_mats)

    return {"heroes": heroes, "props": props}


# ==============================================================================
# STEP 4: Import HD Blender Replacement Technical & Armored Dozer
# ==============================================================================
def import_c3_hd_vehicles(c3_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, int]:
    mi_tech  = eal.load_asset("/Game/Materials/UnitSkins2K/MI_Skin2K_Technical_Weathered_Pickup")
    mi_dozer = c3_mis.get("Dozer_Armored_CARC") or eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Veh_Dozer_Mil")
    mi_tire  = c3_mis.get("Tire_Rubber_Mud") or eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal")
    mi_metal = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal")
    mi_glass = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkGlass")

    out: Dict[str, int] = {}
    if not VEHICLES_DIR.is_dir():
        return out

    for glb in sorted(VEHICLES_DIR.glob("SM_WW3_*.glb")):
        name = glb.stem
        target_pkg = f"/Game/Assets/Cycle3/{name}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            out[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sn = str(entry.material_slot_name).lower()
            if "glass" in sn:
                mat = mi_glass
            elif "tire" in sn or "rubber" in sn or "track" in sn:
                mat = mi_tire
            elif "metal" in sn or "gun" in sn:
                mat = mi_metal
            elif "dozer" in sn or "dozer" in name.lower():
                mat = mi_dozer
            else:
                mat = mi_tech or mi_dozer
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        out[name] = len(sm_mats)
    return out


def main() -> None:
    c3_mis = import_c3_2k_skins()
    upg = upgrade_existing_street_assets(c3_mis)
    lm  = import_c3_landmarks_and_props(c3_mis)
    veh = import_c3_hd_vehicles(c3_mis)

    report = {
        "c3_skins2k": sorted(list(c3_mis.keys())),
        "street_upgrades": upg,
        "landmarks_and_props": lm,
        "hd_vehicles": veh,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle3Import] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
