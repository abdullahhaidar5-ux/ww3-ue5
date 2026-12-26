#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 2 Grand Asset, Hero Landmarks, Street Props, 2K Skins & Multi-Slot Soldier Importer.

Serialized single-process UE 5.8 headless Content import & material wiring script:
  1. Imports 8 bespoke iconic Global Hero Landmarks into /Game/Assets/HeroLandmarks/
     and 5 OSM Street Furniture / Asphalt Road Segment meshes into /Game/Assets/StreetProps/.
  2. Imports 12 weathered 2048x2048 PBR Vehicle/Aircraft/Submarine skin sets (36 2K PNGs)
     into /Game/Textures/UnitSkins2K/, builds MI_Skin2K_* instances, and upgrades EVERY
     legacy/flat BakedModel & split Turret across all 22 factions.
  3. Imports multi-slot human-face/gear/rifle Soldier GLBs into /Game/Assets/Soldiers/
     so every sol_{w,e,m} infantryman renders with M_WW3_CoH3_HumanSkin faces + crisp camo + gunmetal rifles.
  4. Fixes SM_WW3_M_hq slot '10:Dach' (canopy roof) to MI_PH_CanvasTarp and verifies
     used_with_nanite=True + used_with_instanced_static_meshes=True on all opaque/masked masters.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT   = Path(r"C:\WW3_Build\_Staging\Converted")
LANDMARKS_DIR  = STAGING_ROOT / "Cycle2_Landmarks"
SKINS2K_DIR    = STAGING_ROOT / "Cycle2_Skins2K"
SOLDIERS_DIR   = STAGING_ROOT / "Cycle2_Soldiers"
REPORT_PATH    = Path(r"C:\WW3_Build\_Staging\Logs\cycle2_grand_import_report.json")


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
    """Import GLB into temporary _src folder, duplicate primary StaticMesh to target_pkg, return mesh & cleanup caller."""
    dest_dir, asset_name = target_pkg.rsplit("/", 1)
    src_subdir = f"{dest_dir}/{asset_name}_c2src"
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
        unreal.log_warning(f"[Cycle2Import] No StaticMesh from {glb_path}")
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
# STEP 1: Import 8 Hero Landmarks + 5 Street Props / Road Segment
# ==============================================================================
def import_landmarks_and_streets() -> Dict[str, Any]:
    m_arch = eal.load_asset("/Game/Materials/CoH3_PBR/M_WW3_CoH3_MasterArch")
    # Build dark weathered asphalt MI for OSM roads & tires (guaranteed Nanite + Instanced!)
    mi_asphalt = None
    if isinstance(m_arch, unreal.Material):
        mi_asphalt = load_or_create_mi("/Game/Materials/CoH3_PBR/MI_PH_OSM_Asphalt", m_arch)
        conc_d = eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_chipped_concrete_D")
        conc_n = eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_chipped_concrete_N")
        conc_a = eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_chipped_concrete_ARM")
        if conc_d: mel.set_material_instance_texture_parameter_value(mi_asphalt, "BaseMap", conc_d)
        if conc_n: mel.set_material_instance_texture_parameter_value(mi_asphalt, "NormalMap", conc_n)
        if conc_a: mel.set_material_instance_texture_parameter_value(mi_asphalt, "ARMMap", conc_a)
        mel.set_material_instance_vector_parameter_value(mi_asphalt, "TintColor", unreal.LinearColor(0.24, 0.25, 0.27, 1.0))
        mel.set_material_instance_scalar_parameter_value(mi_asphalt, "UVTile", 1.5)
        mel.update_material_instance(mi_asphalt)
        eal.save_asset("/Game/Materials/CoH3_PBR/MI_PH_OSM_Asphalt", only_if_is_dirty=False)

    slot_map = {
        "asphalt":   mi_asphalt or eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Cobble"),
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
    def_mi = slot_map["concrete"] or eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")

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
# STEP 2: Import 12 2K Vehicle/Aircraft/Submarine Skins & Upgrade BakedModels
# ==============================================================================
def import_2k_skins_and_rebind() -> Dict[str, Any]:
    m_unit = eal.load_asset("/Game/Materials/M_WW3_CoH3_UnitSkinMaster")
    assert isinstance(m_unit, unreal.Material), "M_WW3_CoH3_UnitSkinMaster missing!"

    pngs = sorted(SKINS2K_DIR.glob("*.png")) if SKINS2K_DIR.is_dir() else []
    tasks = [make_import_task(p, "/Game/Textures/UnitSkins2K", f"T_Skin2K_{p.stem}") for p in pngs]
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    sets: Dict[str, Dict[str, Optional[unreal.Texture2D]]] = {}
    for p in pngs:
        stem = p.stem
        if stem.endswith("_D"): base, kind = stem[:-2], "D"
        elif stem.endswith("_N"): base, kind = stem[:-2], "N"
        elif stem.endswith("_ARM"): base, kind = stem[:-4], "ARM"
        else: continue
        tex = configure_tex(f"/Game/Textures/UnitSkins2K/T_Skin2K_{stem}", kind)
        sets.setdefault(base, {})[kind] = tex

    mis: Dict[str, unreal.MaterialInstanceConstant] = {}
    for name, maps in sorted(sets.items()):
        mi_pkg = f"/Game/Materials/UnitSkins2K/MI_Skin2K_{name}"
        mi = load_or_create_mi(mi_pkg, m_unit)
        if maps.get("D"): mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", maps["D"])
        if maps.get("N"): mel.set_material_instance_texture_parameter_value(mi, "NormalTex", maps["N"])
        if maps.get("ARM"): mel.set_material_instance_texture_parameter_value(mi, "ARMTex", maps["ARM"])
        mel.set_material_instance_scalar_parameter_value(mi, "UVTile", 1.0)
        mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.18, 1.18, 1.15, 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        mis[name] = mi

    # Upgrade legacy/flat BakedModels & Split Turrets to 2K PBR!
    # Keep high-quality existing multi-texture meshes (like m_m35, m_ural) intact; upgrade flat/low-res armor/air/sub/technical!
    rebind_targets = [
        ("/Game/Assets/BakedModels/m_hilux/m_hilux/StaticMeshes/m_hilux",       "Technical_Weathered_Pickup"),
        ("/Game/Assets/BakedModels/technical/technical/StaticMeshes/technical", "Technical_Weathered_Pickup"),
        ("/Game/Assets/BakedModels/m_humvee/m_humvee/StaticMeshes/m_humvee",    "Tank_NATO_Desert"),
        ("/Game/Assets/BakedModels/m_abrams/m_abrams/StaticMeshes/m_abrams",    "Tank_NATO_Desert"),
        ("/Game/Assets/BakedModels/m_kf51/m_kf51/StaticMeshes/m_kf51",          "Tank_NATO_Woodland"),
        ("/Game/Assets/BakedModels/m_leo2/m_leo2/StaticMeshes/m_leo2",          "Tank_NATO_Woodland"),
        ("/Game/Assets/BakedModels/m_merkava/m_merkava/StaticMeshes/m_merkava", "Tank_NATO_Desert"),
        ("/Game/Assets/BakedModels/m_t90/m_t90/StaticMeshes/m_t90",             "Tank_East_EMR"),
        ("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72",             "Tank_Axis_OliveSand"),
        ("/Game/Assets/BakedModels/m_t62/m_t62/StaticMeshes/m_t62",             "Tank_Axis_OliveSand"),
        ("/Game/Assets/BakedModels/m_t55/m_t55/StaticMeshes/m_t55",             "Tank_Axis_OliveSand"),
        ("/Game/Assets/BakedModels/m_oplot/m_oplot/StaticMeshes/m_oplot",       "Tank_Ukraine_MM14"),
        ("/Game/Assets/BakedModels/m_msta/m_msta/StaticMeshes/m_msta",          "Arty_SPG_Camo"),
        ("/Game/Assets/BakedModels/m_g6/m_g6/StaticMeshes/m_g6",                "Tank_NATO_Desert"),
        ("/Game/Assets/BakedModels/m_ozelot/m_ozelot/StaticMeshes/m_ozelot",    "Tank_NATO_Woodland"),
        ("/Game/Assets/BakedModels/m_apache/m_apache/StaticMeshes/m_apache",    "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_mi24/m_mi24/StaticMeshes/m_mi24",          "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_mi28/m_mi28/StaticMeshes/m_mi28",          "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_ka52/m_ka52/StaticMeshes/m_ka52",          "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_uh60/m_uh60/StaticMeshes/m_uh60",          "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_ah1/m_ah1/StaticMeshes/m_ah1",             "Heli_Gunship_Drab"),
        ("/Game/Assets/BakedModels/m_f15/m_f15/StaticMeshes/m_f15",             "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_f16/m_f16/StaticMeshes/m_f16",             "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_f18/m_f18/StaticMeshes/m_f18",             "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_typhoon/m_typhoon/StaticMeshes/m_typhoon", "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_rafale/m_rafale/StaticMeshes/m_rafale",    "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_j10/m_j10/StaticMeshes/m_j10",             "Jet_AirSup_Grey"),
        ("/Game/Assets/BakedModels/m_su35/m_su35/StaticMeshes/m_su35",          "Jet_East_Splinter"),
        ("/Game/Assets/BakedModels/m_mig29/m_mig29/StaticMeshes/m_mig29",       "Jet_East_Splinter"),
        ("/Game/Assets/BakedModels/m_subw/m_subw/StaticMeshes/m_subw",          "Submarine_AnEco_Hull"),
        ("/Game/Assets/BakedModels/m_sube/m_sube/StaticMeshes/m_sube",          "Submarine_AnEco_Hull"),
        ("/Game/Assets/BakedModels/m_subm/m_subm/StaticMeshes/m_subm",          "Submarine_AnEco_Hull"),
        ("/Game/Assets/Turrets/m_leo2_hull",                                    "Tank_NATO_Woodland"),
        ("/Game/Assets/Turrets/m_leo2_turret",                                  "Tank_NATO_Woodland"),
        ("/Game/Assets/Turrets/m_t62_hull",                                     "Tank_Axis_OliveSand"),
        ("/Game/Assets/Turrets/m_t62_turret",                                   "Tank_Axis_OliveSand"),
        ("/Game/Assets/Turrets/m_abrams_hull",                                  "Tank_NATO_Desert"),
        ("/Game/Assets/Turrets/m_abrams_turret",                                "Tank_NATO_Desert"),
        ("/Game/Assets/Turrets/m_t90_hull",                                     "Tank_East_EMR"),
        ("/Game/Assets/Turrets/m_t90_turret",                                   "Tank_East_EMR"),
        ("/Game/Assets/Turrets/m_t72_hull",                                     "Tank_Axis_OliveSand"),
        ("/Game/Assets/Turrets/m_t72_turret",                                   "Tank_Axis_OliveSand"),
        ("/Game/Assets/Turrets/m_oplot_hull",                                   "Tank_Ukraine_MM14"),
        ("/Game/Assets/Turrets/m_oplot_turret",                                 "Tank_Ukraine_MM14"),
        ("/Game/Assets/Turrets/m_kf51_hull",                                    "Tank_NATO_Woodland"),
        ("/Game/Assets/Turrets/m_kf51_turret",                                  "Tank_NATO_Woodland"),
        ("/Game/Assets/Turrets/m_merkava_hull",                                 "Tank_NATO_Desert"),
        ("/Game/Assets/Turrets/m_merkava_turret",                               "Tank_NATO_Desert"),
    ]
    rebound = 0
    for sm_pkg, sk in rebind_targets:
        mi = mis.get(sk)
        if not mi or not eal.does_asset_exist(sm_pkg):
            continue
        sm = eal.load_asset(sm_pkg)
        if isinstance(sm, unreal.StaticMesh):
            for idx in range(len(sm.get_editor_property("static_materials"))):
                sm.set_material(idx, mi)
            eal.save_asset(sm_pkg, only_if_is_dirty=False)
            rebound += 1

    return {"skin2k_sets": len(sets), "models_rebound": rebound}


# ==============================================================================
# STEP 3: Import Upgraded Multi-Slot Human-Face Soldiers (sol_{w,e,m}_*)
# ==============================================================================
def import_multislot_soldiers() -> Dict[str, Any]:
    mi_w = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_West")
    mi_e = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_East")
    mi_m = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_Axis")
    mi_gear = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_TacGear")
    m_skin = eal.load_asset("/Game/Materials/M_WW3_CoH3_HumanSkin")
    m_metal = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal") or mi_gear

    imported: Dict[str, int] = {}
    if not SOLDIERS_DIR.is_dir():
        return {"soldiers_upgraded": 0, "details": imported}

    for glb in sorted(SOLDIERS_DIR.glob("sol_*.glb")):
        stem = glb.stem  # e.g. sol_w_idle, sol_e_run0, sol_m_crouch
        parts = stem.split("_")
        if len(parts) < 2:
            continue
        bloc_key = f"{parts[0]}_{parts[1]}"  # sol_w, sol_e, sol_m
        uni_mi = mi_w if bloc_key == "sol_w" else (mi_e if bloc_key == "sol_e" else mi_m)
        target_pkg = f"/Game/Assets/Soldiers/{bloc_key}/StaticMeshes/{stem}"
        sm = import_glb_clean(glb, target_pkg)
        if not sm:
            imported[stem] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sn = str(entry.material_slot_name).lower()
            if "skin" in sn or "face" in sn:
                mat = m_skin
            elif "gear" in sn:
                mat = mi_gear
            elif "gun" in sn or "metal" in sn or "weapon" in sn:
                mat = m_metal
            else:
                mat = uni_mi
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(target_pkg, only_if_is_dirty=False)
        imported[stem] = len(sm_mats)

    return {"soldiers_upgraded": len(imported), "details": imported}


# ==============================================================================
# STEP 4: Fix Axis HQ Roof Tarp ('10:Dach') + Enforce Nanite/Instancing Everywhere
# ==============================================================================
def fix_hq_dach_and_master_flags() -> Dict[str, Any]:
    hq_fixed = False
    mi_tarp = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CanvasTarp")
    hq_pkg = "/Game/Assets/Blocs/Axis/SM_WW3_M_hq"
    if mi_tarp and eal.does_asset_exist(hq_pkg):
        hq = eal.load_asset(hq_pkg)
        if isinstance(hq, unreal.StaticMesh):
            for idx, entry in enumerate(hq.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                if "dach" in sn or "tarp" in sn or "canopy" in sn:
                    hq.set_material(idx, mi_tarp)
                    hq_fixed = True
            if hq_fixed:
                eal.save_asset(hq_pkg, only_if_is_dirty=False)

    masters_checked = 0
    for ap in sorted(eal.list_assets("/Game/Materials", recursive=True)):
        pkg = ap.split(".")[0]
        obj = eal.load_asset(pkg)
        if not isinstance(obj, unreal.Material):
            continue
        bmode = obj.get_editor_property("blend_mode")
        changed = False
        if not obj.get_editor_property("used_with_instanced_static_meshes"):
            changed |= safe_set(obj, "used_with_instanced_static_meshes", True)
        if bmode in (unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_MASKED):
            if not obj.get_editor_property("used_with_nanite"):
                changed |= safe_set(obj, "used_with_nanite", True)
        if changed:
            mel.recompile_material(obj)
            eal.save_asset(pkg, only_if_is_dirty=False)
            masters_checked += 1

    return {"hq_dach_tarp_fixed": hq_fixed, "masters_recompiled": masters_checked}


def main() -> None:
    lm = import_landmarks_and_streets()
    sk = import_2k_skins_and_rebind()
    so = import_multislot_soldiers()
    hq = fix_hq_dach_and_master_flags()
    report = {
        "landmarks_and_streets": lm,
        "skins2k_and_rebind": sk,
        "multislot_soldiers": so,
        "hq_and_masters": hq,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle2Import] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
