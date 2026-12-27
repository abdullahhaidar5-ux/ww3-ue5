#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 7 Grand Importer (4 HD Strategic Units: SPG/Sub/Carrier/Bomber, 4 Global Hero Landmarks, 4 2K PBR Skin Sets, 6 New Minimaps -> 120 Total)."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT  = Path(r"C:\WW3_Build\_Staging\Converted")
UNITS_DIR     = STAGING_ROOT / "Cycle7_Units"
LANDMARKS_DIR = STAGING_ROOT / "Cycle7_Landmarks"
SKINS2K_DIR   = STAGING_ROOT / "Cycle7_Skins2K"
MINIMAP_DIR   = STAGING_ROOT / "Minimaps"
REPORT_PATH   = Path(r"C:\WW3_Build\_Staging\Logs\cycle7_grand_import_report.json")

NEW_MINIMAPS = [
    "T_Minimap_sydney_harbor",
    "T_Minimap_rome_tiber",
    "T_Minimap_okinawa_naha",
    "T_Minimap_golan_heights",
    "T_Minimap_black_sea_crimea",
    "T_Minimap_panama_gatun",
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
    src_subdir = f"{dest_dir}/{asset_name}_c7src"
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
        unreal.log_warning(f"[Cycle7Import] No StaticMesh from {glb_path}")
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


def import_c7_skins() -> Dict[str, unreal.MaterialInstanceConstant]:
    m_unit = eal.load_asset("/Game/Materials/M_WW3_CoH3_UnitSkinMaster")
    assert isinstance(m_unit, unreal.Material), "M_WW3_CoH3_UnitSkinMaster missing!"

    pngs = sorted(SKINS2K_DIR.glob("*.png")) if SKINS2K_DIR.is_dir() else []
    tasks = [make_import_task(p, "/Game/Textures/Cycle7_2K", f"T_C7_{p.stem}") for p in pngs]
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    sets: Dict[str, Dict[str, Optional[unreal.Texture2D]]] = {}
    for p in pngs:
        stem = p.stem
        if stem.endswith("_D"): base, kind = stem[:-2], "D"
        elif stem.endswith("_N"): base, kind = stem[:-2], "N"
        elif stem.endswith("_ARM"): base, kind = stem[:-4], "ARM"
        else: continue
        tex = configure_tex(f"/Game/Textures/Cycle7_2K/T_C7_{stem}", kind)
        sets.setdefault(base, {})[kind] = tex

    mis: Dict[str, unreal.MaterialInstanceConstant] = {}
    for name, maps in sorted(sets.items()):
        mi_pkg = f"/Game/Materials/Cycle7_2K/MI_C7_{name}"
        mi = load_or_create_mi(mi_pkg, m_unit)
        if maps.get("D"): mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", maps["D"])
        if maps.get("N"): mel.set_material_instance_texture_parameter_value(mi, "NormalTex", maps["N"])
        if maps.get("ARM"): mel.set_material_instance_texture_parameter_value(mi, "ARMTex", maps["ARM"])
        uv_tile = 2.2 if name in ("SPG_NATO_Camo_CARC", "Submarine_Anechoic_Black") else 1.4
        mel.set_material_instance_scalar_parameter_value(mi, "UVTile", uv_tile)
        mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.08, 1.08, 1.06, 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        mis[name] = mi
    return mis


def import_c7_units(c7_mis: Dict[str, unreal.MaterialInstanceConstant]) -> Dict[str, int]:
    mi_spg    = c7_mis.get("SPG_NATO_Camo_CARC")        or load_first(["/Game/Materials/UnitSkins2K/MI_Skin2K_Tank_NATO_Woodland"])
    mi_sub    = c7_mis.get("Submarine_Anechoic_Black")  or load_first(["/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_deck   = c7_mis.get("Carrier_FlightDeck_NonSkid") or load_first(["/Game/Materials/Cycle3_2K/MI_C3_OSM_Asphalt_Worn"])
    mi_bomber = c7_mis.get("Bomber_Stealth_RAM_Charcoal") or load_first(["/Game/Materials/Cycle5_2K/MI_C5_StealthJet_RAM_Grey"])
    mi_hull   = load_first(["/Game/Materials/Cycle5_2K/MI_C5_Destroyer_Aegis_Steel", "/Game/Materials/Cycle4_2K/MI_C4_Naval_Stealth_Corvette"])
    mi_track  = load_first(["/Game/Materials/Cycle3_2K/MI_C3_Tire_Rubber_Mud", "/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_metal  = load_first(["/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_glass  = load_first(["/Game/Materials/CoH3_PBR/MI_PH_DarkGlass"])

    out: Dict[str, int] = {}
    if not UNITS_DIR.is_dir():
        return out

    for glb in sorted(UNITS_DIR.glob("SM_WW3_*.glb")):
        name = glb.stem
        target_pkg = f"/Game/Assets/Cycle7/{name}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            out[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sn = str(entry.material_slot_name).lower()
            if "glass" in sn or "optic" in sn:
                mat = mi_glass
            elif "track" in sn or "rubber" in sn:
                mat = mi_track
            elif "carrier_deck" in sn or "deck" in sn:
                mat = mi_deck
            elif "carrier_hull" in sn:
                mat = mi_hull
            elif "sub_hull" in sn or "submarine" in name.lower():
                mat = mi_sub
            elif "bomber" in sn or "bomber" in name.lower():
                mat = mi_bomber
            elif "metal" in sn or "gunmetal" in sn:
                mat = mi_metal
            elif "spg" in sn or "spg" in name.lower():
                mat = mi_spg
            else:
                mat = mi_hull
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        out[name] = len(sm_mats)
    return out


def import_c7_landmarks() -> Dict[str, int]:
    mi_steel = load_first(["/Game/Materials/Cycle6_2K/MI_C6_Bridge_Weathered_Steel", "/Game/Materials/Blocs/MI_WW3_Gunmetal"])
    mi_conc  = load_first(["/Game/Materials/CoH3_PBR/MI_PH_Concrete"])
    mi_glass = load_first(["/Game/Materials/CoH3_PBR/MI_PH_DarkGlass"])
    mi_lime  = load_first(["/Game/Materials/CoH3_PBR/MI_PH_StoneRuin", "/Game/Materials/CoH3_PBR/MI_PH_PlasterWall", "/Game/Materials/CoH3_PBR/MI_PH_Concrete"])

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
            if "glass" in sn:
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


def import_c7_minimaps() -> int:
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
    c7_mis    = import_c7_skins()
    units     = import_c7_units(c7_mis)
    landmarks = import_c7_landmarks()
    mms       = import_c7_minimaps()

    report = {
        "c7_skins2k": sorted(list(c7_mis.keys())),
        "c7_hd_units": units,
        "c7_hero_landmarks": landmarks,
        "c7_minimaps_imported": mms,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle7Import] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
