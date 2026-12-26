#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 1 Grand Asset, Map, Skin, Drone, Missile, Leader & Icon Importer.

Serialized single-process UE 5.8 headless Content import & material wiring script:
  1. Imports 17 weathered 1K PBR Unit/Soldier/Leader/Vehicle/Aircraft/Naval skin sets
     into /Game/Textures/UnitSkins/, builds M_WW3_CoH3_UnitSkinMaster (Instanced PBR),
     M_WW3_CoH3_HumanSkin (MSM_Subsurface), and M_WW3_RocketExhaust (Additive mach plume).
  2. Rebinds ALL broken/toy/untextured BakedModels, split Turrets, Wave-5 Units & Infantry,
     and creates missing /Game/Materials/Instances/MI_WW3_Soldier_sol_{w,e,m}.
  3. Imports all 12 Cycle-1 GLBs (3 Drones, 3 Missiles, RocketExhaustCone, HeliRotorBlades,
     4 real-human Bloc Leaders) into /Game/Assets/Cycle1/ and wires all material slots.
  4. Imports all 9 modular Neighborhood/Landmark GLBs into /Game/Assets/Neighborhoods/,
     enables used_with_instanced_static_meshes=True on M_WW3_CoH3_MasterArch, and binds
     all slots to 2K Poly Haven PBR MI_PH_* instances.
  5. Imports all 12 real AWS Terrarium DEM terrain GLBs into /Game/Maps/Terrain/ with
     M_WW3_CoH3_Terrain and ComplexAsSimple collision for exact 4-point vehicle suspension.
  6. Imports all 98 topographic Minimap PNGs into /Game/UI/Minimap/ and all 64 crisp
     tactical Command Icons into /Game/UI/Icons/, and removes duplicate Icons/T_Portrait_*.

Run via:
  UnrealEditor-Cmd.exe C:\\WW3_Build\\WW3.uproject -NullRHI -NoSound -Unattended -NoPause -NoSplash
    -ExecutePythonScript="c:/WW3_Build/Tools/ww3_asset_pipeline/ue5_cycle1_grand_import.py"
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

STAGING_ROOT = Path(r"C:\WW3_Build\_Staging\Converted")
SKINS_DIR    = STAGING_ROOT / "UnitSkins"
CYCLE1_DIR   = STAGING_ROOT / "Cycle1_Assets"
NEIGH_DIR    = STAGING_ROOT / "Neighborhoods"
TERRAIN_DIR  = STAGING_ROOT / "Terrains"
MINIMAP_DIR  = STAGING_ROOT / "Minimaps"
ICONS_DIR    = STAGING_ROOT / "UI_Icons"
REPORT_PATH  = Path(r"C:\WW3_Build\_Staging\Logs\cycle1_grand_import_report.json")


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
        raise RuntimeError(f"Failed creating MI {pkg_path}")
    mel.set_material_instance_parent(mi, parent_mat)
    return mi


def make_import_task(src_path: Path, dest_dir: str, dest_name: str, replace: bool = True) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.set_editor_property("filename", str(src_path))
    t.set_editor_property("destination_path", dest_dir)
    t.set_editor_property("destination_name", dest_name)
    t.set_editor_property("replace_existing", replace)
    t.set_editor_property("automated", True)
    t.set_editor_property("save", True)
    return t


def import_glb_as_static_mesh(glb_path: Path, dest_dir: str, asset_name: str) -> Tuple[Optional[unreal.StaticMesh], str]:
    """Import GLB via Interchange into a staging subdir and consolidate/promote primary StaticMesh to dest_dir/asset_name."""
    target_pkg = f"{dest_dir}/{asset_name}"
    src_subdir = f"{dest_dir}/{asset_name}_src"
    if eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)

    t = make_import_task(glb_path, src_subdir, asset_name, replace=True)
    asset_tools.import_asset_tasks([t])

    # Find imported StaticMesh (pick largest bounds if multiple submeshes, or exact name match)
    candidates: List[Tuple[float, str, unreal.StaticMesh]] = []
    for ap in eal.list_assets(src_subdir, recursive=True):
        pkg = ap.split(".")[0]
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.StaticMesh):
            b = obj.get_bounds().box_extent
            vol = float(max(b.x, 1.0) * max(b.y, 1.0) * max(b.z, 1.0))
            bonus = 1e12 if obj.get_name().lower() == asset_name.lower() else 0.0
            candidates.append((vol + bonus, pkg, obj))
    if not candidates:
        unreal.log_warning(f"[Cycle1Import] No StaticMesh produced from {glb_path}")
        return None, src_subdir
    candidates.sort(key=lambda x: -x[0])
    best_pkg = candidates[0][1]

    if eal.does_asset_exist(target_pkg):
        eal.delete_asset(target_pkg)
    if eal.duplicate_asset(best_pkg, target_pkg):
        sm = eal.load_asset(target_pkg)
        if isinstance(sm, unreal.StaticMesh):
            eal.save_asset(target_pkg, only_if_is_dirty=False)
            return sm, src_subdir
    return candidates[0][2], src_subdir


def cleanup_src_subdir(src_subdir: str) -> None:
    if src_subdir and eal.does_directory_exist(src_subdir):
        eal.delete_directory(src_subdir)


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


# ==============================================================================
# STEP 1: Import 17 Unit Skin PBR Sets & Build Master Shaders
# ==============================================================================
def import_skins_and_build_masters() -> Dict[str, Any]:
    pngs = sorted(SKINS_DIR.glob("*.png")) if SKINS_DIR.is_dir() else []
    tasks = [make_import_task(p, "/Game/Textures/UnitSkins", f"T_Skin_{p.stem}") for p in pngs]
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    # Group by set stem and enforce exact UE compression
    sets: Dict[str, Dict[str, Optional[unreal.Texture2D]]] = {}
    for p in pngs:
        stem = p.stem
        if stem.endswith("_D"):
            base, kind = stem[:-2], "D"
        elif stem.endswith("_N"):
            base, kind = stem[:-2], "N"
        elif stem.endswith("_ARM"):
            base, kind = stem[:-4], "ARM"
        else:
            continue
        tex = configure_tex(f"/Game/Textures/UnitSkins/T_Skin_{stem}", kind)
        sets.setdefault(base, {})[kind] = tex

    def_d = sets.get("Veh_Armor_NATO", {}).get("D") or eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_green_metal_rust_D")
    def_n = sets.get("Veh_Armor_NATO", {}).get("N") or eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_green_metal_rust_N")
    def_a = sets.get("Veh_Armor_NATO", {}).get("ARM") or eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_green_metal_rust_ARM")
    assert def_d and def_n and def_a, "Default unit skin PBR maps missing!"

    # A. M_WW3_CoH3_UnitSkinMaster (Full weathered military PBR + optional subtle FactionColor tint + Instancing!)
    m_unit = load_or_create_material("/Game/Materials/M_WW3_CoH3_UnitSkinMaster")
    mel.delete_all_material_expressions(m_unit)
    safe_set(m_unit, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(m_unit, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    assert safe_set(m_unit, "used_with_instanced_static_meshes", True)

    td = mel.create_material_expression(m_unit, unreal.MaterialExpressionTextureSampleParameter2D, -760, -200)
    td.set_editor_property("parameter_name", "DiffuseTex")
    td.set_editor_property("texture", def_d)
    td.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    p_uv = mel.create_material_expression(m_unit, unreal.MaterialExpressionTextureCoordinate, -1120, 0)
    p_tile = mel.create_material_expression(m_unit, unreal.MaterialExpressionScalarParameter, -1120, 120)
    p_tile.set_editor_property("parameter_name", "UVTile")
    p_tile.set_editor_property("default_value", 1.0)
    uv_m = mel.create_material_expression(m_unit, unreal.MaterialExpressionMultiply, -940, 20)
    must_connect(p_uv, "", uv_m, "A", "unit.uvA"); must_connect(p_tile, "", uv_m, "B", "unit.uvB")
    must_connect(uv_m, "", td, "UVs", "unit.tdUV")

    p_tint = mel.create_material_expression(m_unit, unreal.MaterialExpressionVectorParameter, -760, -400)
    p_tint.set_editor_property("parameter_name", "ColorTint")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    p_fac = mel.create_material_expression(m_unit, unreal.MaterialExpressionVectorParameter, -760, -560)
    p_fac.set_editor_property("parameter_name", "FactionColor")
    p_fac.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    p_fstr = mel.create_material_expression(m_unit, unreal.MaterialExpressionScalarParameter, -760, -680)
    p_fstr.set_editor_property("parameter_name", "FactionTintStrength")
    p_fstr.set_editor_property("default_value", 0.0)

    tm = mel.create_material_expression(m_unit, unreal.MaterialExpressionLinearInterpolate, -460, -440)
    must_connect(p_tint, "RGB", tm, "A", "unit.tmA"); must_connect(p_fac, "RGB", tm, "B", "unit.tmB")
    must_connect(p_fstr, "", tm, "Alpha", "unit.tmAl")

    bc = mel.create_material_expression(m_unit, unreal.MaterialExpressionMultiply, -200, -240)
    must_connect(td, "RGB", bc, "A", "unit.bcA"); must_connect(tm, "", bc, "B", "unit.bcB")
    must_connect_prop(bc, "", unreal.MaterialProperty.MP_BASE_COLOR, "unit.basecol")

    tn = mel.create_material_expression(m_unit, unreal.MaterialExpressionTextureSampleParameter2D, -720, 80)
    tn.set_editor_property("parameter_name", "NormalTex")
    tn.set_editor_property("texture", def_n)
    tn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    must_connect(uv_m, "", tn, "UVs", "unit.tnUV")
    must_connect_prop(tn, "RGB", unreal.MaterialProperty.MP_NORMAL, "unit.normal")

    ta = mel.create_material_expression(m_unit, unreal.MaterialExpressionTextureSampleParameter2D, -720, 320)
    ta.set_editor_property("parameter_name", "ARMTex")
    ta.set_editor_property("texture", def_a)
    ta.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    must_connect(uv_m, "", ta, "UVs", "unit.taUV")
    must_connect_prop(ta, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, "unit.ao")
    must_connect_prop(ta, "G", unreal.MaterialProperty.MP_ROUGHNESS, "unit.rough")
    must_connect_prop(ta, "B", unreal.MaterialProperty.MP_METALLIC, "unit.metal")

    mel.recompile_material(m_unit)
    eal.save_asset("/Game/Materials/M_WW3_CoH3_UnitSkinMaster", only_if_is_dirty=False)

    # B. M_WW3_CoH3_HumanSkin (Realistic subsurface-scattered skin — replaces concrete skin!)
    m_skin = load_or_create_material("/Game/Materials/M_WW3_CoH3_HumanSkin")
    mel.delete_all_material_expressions(m_skin)
    safe_set(m_skin, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(m_skin, "shading_model", unreal.MaterialShadingModel.MSM_SUBSURFACE)
    assert safe_set(m_skin, "used_with_instanced_static_meshes", True)
    sk_d = sets.get("Inf_HumanSkin", {}).get("D") or def_d
    sk_n = sets.get("Inf_HumanSkin", {}).get("N") or def_n
    sd = mel.create_material_expression(m_skin, unreal.MaterialExpressionTextureSample, -520, -180)
    sd.set_editor_property("texture", sk_d)
    sd.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    must_connect_prop(sd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR, "skin.bc")
    sn = mel.create_material_expression(m_skin, unreal.MaterialExpressionTextureSample, -520, 120)
    sn.set_editor_property("texture", sk_n)
    sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    must_connect_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL, "skin.nor")
    kr = mel.create_material_expression(m_skin, unreal.MaterialExpressionConstant, -180, 60); kr.set_editor_property("r", 0.56)
    ks = mel.create_material_expression(m_skin, unreal.MaterialExpressionConstant, -180, 140); ks.set_editor_property("r", 0.36)
    ss = mel.create_material_expression(m_skin, unreal.MaterialExpressionConstant3Vector, -180, -80)
    ss.set_editor_property("constant", unreal.LinearColor(0.52, 0.22, 0.14, 1.0))
    must_connect_prop(kr, "", unreal.MaterialProperty.MP_ROUGHNESS, "skin.r")
    must_connect_prop(ks, "", unreal.MaterialProperty.MP_SPECULAR, "skin.s")
    must_connect_prop(ss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR, "skin.sss")
    mel.recompile_material(m_skin)
    eal.save_asset("/Game/Materials/M_WW3_CoH3_HumanSkin", only_if_is_dirty=False)

    # C. M_WW3_RocketExhaust (Additive glowing incandescent mach-diamond rocket exhaust plume!)
    m_exh = load_or_create_material("/Game/Materials/M_WW3_RocketExhaust")
    mel.delete_all_material_expressions(m_exh)
    safe_set(m_exh, "blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    safe_set(m_exh, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    safe_set(m_exh, "two_sided", True)
    uv_e = mel.create_material_expression(m_exh, unreal.MaterialExpressionTextureCoordinate, -920, 0)
    v_ch = mel.create_material_expression(m_exh, unreal.MaterialExpressionComponentMask, -720, 0)
    v_ch.set_editor_property("r", False); v_ch.set_editor_property("g", True); v_ch.set_editor_property("b", False)
    must_connect(uv_e, "", v_ch, "", "exh.v")
    k1 = mel.create_material_expression(m_exh, unreal.MaterialExpressionConstant, -720, 120); k1.set_editor_property("r", 1.0)
    inv_v = mel.create_material_expression(m_exh, unreal.MaterialExpressionSubtract, -540, 40)
    must_connect(k1, "", inv_v, "A", "exh.iA"); must_connect(v_ch, "", inv_v, "B", "exh.iB")
    sat_v = mel.create_material_expression(m_exh, unreal.MaterialExpressionSaturate, -380, 40)
    must_connect(inv_v, "", sat_v, "", "exh.sat")
    c_core = mel.create_material_expression(m_exh, unreal.MaterialExpressionConstant3Vector, -420, -280)
    c_core.set_editor_property("constant", unreal.LinearColor(12.0, 8.5, 3.2, 1.0))
    c_tail = mel.create_material_expression(m_exh, unreal.MaterialExpressionConstant3Vector, -420, -140)
    c_tail.set_editor_property("constant", unreal.LinearColor(2.2, 0.45, 0.05, 1.0))
    col_e = mel.create_material_expression(m_exh, unreal.MaterialExpressionLinearInterpolate, -140, -200)
    must_connect(c_tail, "", col_e, "A", "exh.cA"); must_connect(c_core, "", col_e, "B", "exh.cB")
    must_connect(sat_v, "", col_e, "Alpha", "exh.cAl")
    fade_e = mel.create_material_expression(m_exh, unreal.MaterialExpressionMultiply, 80, -120)
    must_connect(col_e, "", fade_e, "A", "exh.fA"); must_connect(sat_v, "", fade_e, "B", "exh.fB")
    must_connect_prop(fade_e, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR, "exh.em")
    mel.recompile_material(m_exh)
    eal.save_asset("/Game/Materials/M_WW3_RocketExhaust", only_if_is_dirty=False)

    # Create all 17 MI_Skin_<name> instances
    skin_mis: Dict[str, unreal.MaterialInstanceConstant] = {}
    for name, maps in sorted(sets.items()):
        mi_pkg = f"/Game/Materials/UnitSkins/MI_Skin_{name}"
        mi = load_or_create_mi(mi_pkg, m_unit)
        if maps.get("D"): mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", maps["D"])
        if maps.get("N"): mel.set_material_instance_texture_parameter_value(mi, "NormalTex", maps["N"])
        if maps.get("ARM"): mel.set_material_instance_texture_parameter_value(mi, "ARMTex", maps["ARM"])
        uv_tile = 2.0 if name.startswith("Inf_Camo") else (1.5 if "Naval" in name or "Armor" in name else 1.0)
        mel.set_material_instance_scalar_parameter_value(mi, "UVTile", uv_tile)
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        skin_mis[name] = mi

    return {"skin_sets": len(sets), "skin_mis": skin_mis, "m_unit": m_unit, "m_skin": m_skin, "m_exh": m_exh}


# ==============================================================================
# STEP 2: Fix ALL Legacy Untextured/Toy/Concrete Unit, Soldier & Turret Skins
# ==============================================================================
def upgrade_all_existing_unit_skins(ctx: Dict[str, Any]) -> Dict[str, Any]:
    skin_mis = ctx["skin_mis"]
    m_skin = ctx["m_skin"]
    m_unit = ctx["m_unit"]
    updated: List[str] = []

    def bind_sm_all(sm_pkg: str, mi: unreal.MaterialInterface) -> bool:
        if not eal.does_asset_exist(sm_pkg):
            return False
        sm = eal.load_asset(sm_pkg)
        if not isinstance(sm, unreal.StaticMesh):
            return False
        for i in range(64):
            if sm.get_material(i) is None:
                break
            sm.set_material(i, mi)
        eal.save_asset(sm_pkg, only_if_is_dirty=False)
        return True

    # 1. Recreate missing /Game/Materials/Instances/MI_WW3_Soldier_sol_{w,e,m} (fixes grey soldiers!)
    for suffix, skin_key in [("w", "Inf_Camo_West"), ("e", "Inf_Camo_East"), ("m", "Inf_Camo_Axis")]:
        mi_pkg = f"/Game/Materials/Instances/MI_WW3_Soldier_sol_{suffix}"
        src_mi = skin_mis.get(skin_key)
        if src_mi:
            mi = load_or_create_mi(mi_pkg, m_unit)
            for tp in src_mi.get_editor_property("texture_parameter_values"):
                if tp.parameter_value:
                    mel.set_material_instance_texture_parameter_value(mi, str(tp.parameter_info.name), tp.parameter_value)
            mel.set_material_instance_scalar_parameter_value(mi, "UVTile", 2.0)
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg, only_if_is_dirty=False)
            updated.append(mi_pkg)

    # 2. Replace concrete human skin & container uniform on Wave-5 Infantry & Units!
    reparent_specs = [
        ("/Game/Materials/Blocs/MI_WW3_Inf_SkinPack", m_skin, None),
        ("/Game/Materials/Blocs/MI_WW3_Inf_Uniform",  m_unit, "Inf_Camo_Axis"),
        ("/Game/Materials/Blocs/MI_WW3_Inf_Gear",     m_unit, "Inf_TacGear"),
        ("/Game/Materials/Blocs/MI_WW3_Unit_Hull",    m_unit, "Naval_HazeGrey_Steel"),
        ("/Game/Materials/Blocs/MI_WW3_Unit_Trim",    m_unit, "Veh_Armor_NATO"),
    ]
    for mi_pkg, par, sk_key in reparent_specs:
        mi = load_or_create_mi(mi_pkg, par)
        if sk_key and sk_key in skin_mis:
            for tp in skin_mis[sk_key].get_editor_property("texture_parameter_values"):
                if tp.parameter_value:
                    mel.set_material_instance_texture_parameter_value(mi, str(tp.parameter_info.name), tp.parameter_value)
            mel.set_material_instance_scalar_parameter_value(mi, "UVTile", 1.8)
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        updated.append(mi_pkg)

    # 3. Replace toy-colored / untextured BakedModels & split Turret meshes!
    baked_upgrades = [
        ("/Game/Assets/BakedModels/m_jd550/m_jd550/StaticMeshes/m_jd550",       "Veh_Dozer_Mil"),
        ("/Game/Assets/BakedModels/sam/sam/StaticMeshes/sam",                   "Veh_SAM_Tactical"),
        ("/Game/Assets/BakedModels/boat/boat/StaticMeshes/boat",                "Naval_HazeGrey_Steel"),
        ("/Game/Assets/BakedModels/ship/ship/StaticMeshes/ship",                "Naval_HazeGrey_Steel"),
        ("/Game/Assets/BakedModels/m_frg/m_frg/StaticMeshes/m_frg",             "Naval_HazeGrey_Steel"),
        ("/Game/Assets/BakedModels/b_radar/b_radar/StaticMeshes/b_radar",       "Veh_Radar_Mil"),
        ("/Game/Assets/BakedModels/m_hilux/m_hilux/StaticMeshes/m_hilux",       "Veh_Armor_Desert"),
        ("/Game/Assets/BakedModels/m_leo2/m_leo2/StaticMeshes/m_leo2",          "Veh_Armor_NATO"),
        ("/Game/Assets/BakedModels/m_t62/m_t62/StaticMeshes/m_t62",             "Veh_Armor_East"),
        ("/Game/Assets/BakedModels/drone/drone/StaticMeshes/drone",             "Drone_Carbon_Slate"),
        ("/Game/Assets/BakedModels/m_mi24/m_mi24/StaticMeshes/m_mi24",          "Air_Heli_Olive"),
        ("/Game/Assets/BakedModels/m_typhoon/m_typhoon/StaticMeshes/m_typhoon", "Air_Stealth_Grey"),
        ("/Game/Assets/BakedModels/m_f18/m_f18/StaticMeshes/m_f18",             "Air_Stealth_Grey"),
        ("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank",                "Veh_Armor_NATO"),
        ("/Game/Assets/BakedModels/tankE/tankE/StaticMeshes/tankE",             "Veh_Armor_East"),
        ("/Game/Assets/BakedModels/heli/heli/StaticMeshes/heli",                "Air_Heli_Olive"),
        ("/Game/Assets/BakedModels/jet/jet/StaticMeshes/jet",                   "Air_Stealth_Grey"),
        ("/Game/Assets/Turrets/m_leo2_hull",                                    "Veh_Armor_NATO"),
        ("/Game/Assets/Turrets/m_leo2_turret",                                  "Veh_Armor_NATO"),
        ("/Game/Assets/Turrets/m_t62_hull",                                     "Veh_Armor_East"),
        ("/Game/Assets/Turrets/m_t62_turret",                                   "Veh_Armor_East"),
    ]
    for sm_pkg, sk_key in baked_upgrades:
        mi = skin_mis.get(sk_key)
        if mi and bind_sm_all(sm_pkg, mi):
            updated.append(sm_pkg)

    return {"updated_count": len(updated), "updated": updated}


# ==============================================================================
# STEP 3: Import All 12 Cycle-1 GLBs (Drones, Missiles, Exhaust, Rotors, Leaders)
# ==============================================================================
def import_cycle1_models(ctx: Dict[str, Any]) -> Dict[str, Any]:
    skin_mis = ctx["skin_mis"]
    m_skin = ctx["m_skin"]
    m_exh  = ctx["m_exh"]
    m_metal = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal") or skin_mis.get("Air_Stealth_Grey")
    m_optic = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Optic") or skin_mis.get("Drone_Carbon_Slate")

    imported: Dict[str, int] = {}
    for glb in sorted(CYCLE1_DIR.glob("*.glb")):
        name = glb.stem
        sm, src_subdir = import_glb_as_static_mesh(glb, "/Game/Assets/Cycle1", name)
        if not sm:
            cleanup_src_subdir(src_subdir)
            imported[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sname = str(entry.material_slot_name).lower()
            mat: Optional[unreal.MaterialInterface] = None
            if "humanskin" in sname or "skin" in sname:
                mat = m_skin
            elif "leaderuniform" in sname or "uniform" in sname:
                if "west" in name.lower(): mat = skin_mis.get("Inf_Camo_West")
                elif "east" in name.lower(): mat = skin_mis.get("Inf_Camo_East")
                elif "pac" in name.lower(): mat = skin_mis.get("Inf_Camo_Pac")
                else: mat = skin_mis.get("Inf_Camo_Axis")
            elif "tacgear" in sname or "gear" in sname:
                mat = skin_mis.get("Inf_TacGear")
            elif "exhaust" in sname:
                mat = m_exh
            elif "warheadband" in sname:
                mat = skin_mis.get("Veh_SAM_Tactical") or m_metal
            elif "missilebody" in sname:
                mat = skin_mis.get("Missile_Tactical_White")
            elif "dronetan" in sname:
                mat = skin_mis.get("Veh_Armor_Desert")
            elif "drone" in sname or "rotorcomposite" in sname:
                mat = skin_mis.get("Drone_Carbon_Slate")
            elif "optic" in sname:
                mat = m_optic
            else:
                mat = m_metal
            if mat:
                sm.set_material(idx, mat)
        eal.save_asset(f"/Game/Assets/Cycle1/{name}", only_if_is_dirty=False)
        cleanup_src_subdir(src_subdir)
        imported[name] = len(sm_mats)
    return imported


# ==============================================================================
# STEP 4: Import 9 Modular Neighborhood & Landmark GLBs (Instanced 2K PBR!)
# ==============================================================================
def import_neighborhood_kit() -> Dict[str, int]:
    slot_to_mi = {
        "plaster":   eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DamagedPlaster"),
        "brick":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_ClayPlaster"),
        "rooftile":  eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_TerracottaRoof"),
        "concrete":  eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_ChippedConcrete"),
        "stone":     eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_StoneWall"),
        "wood":      eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkWood"),
        "metalrust": eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CorrugatedIron"),
        "glassdark": eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Asphalt"),
    }
    def_mi = slot_to_mi["concrete"] or eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")

    # Ensure EVERY base material backing these MIs has used_with_instanced_static_meshes=True!
    checked_bases = set()
    for candidate_mi in list(slot_to_mi.values()) + [def_mi, eal.load_asset("/Game/Materials/CoH3_PBR/M_WW3_CoH3_MasterArch")]:
        if not candidate_mi:
            continue
        base_m = candidate_mi.get_base_material() if hasattr(candidate_mi, "get_base_material") else candidate_mi
        if isinstance(base_m, unreal.Material):
            bpath = base_m.get_path_name().split(".")[0]
            if bpath not in checked_bases and bpath.startswith("/Game/"):
                checked_bases.add(bpath)
                if not base_m.get_editor_property("used_with_instanced_static_meshes"):
                    safe_set(base_m, "used_with_instanced_static_meshes", True)
                    mel.recompile_material(base_m)
                    eal.save_asset(bpath, only_if_is_dirty=False)

    out: Dict[str, int] = {}
    for glb in sorted(NEIGH_DIR.glob("*.glb")):
        name = glb.stem
        sm, src_subdir = import_glb_as_static_mesh(glb, "/Game/Assets/Neighborhoods", name)
        if not sm:
            cleanup_src_subdir(src_subdir)
            out[name] = 0
            continue
        sm_mats = sm.get_editor_property("static_materials")
        for idx, entry in enumerate(sm_mats):
            sname = str(entry.material_slot_name).lower()
            chosen = def_mi
            for k, mi in slot_to_mi.items():
                if k in sname and mi:
                    chosen = mi
                    break
            if chosen:
                sm.set_material(idx, chosen)
        eal.save_asset(f"/Game/Assets/Neighborhoods/{name}", only_if_is_dirty=False)
        cleanup_src_subdir(src_subdir)
        out[name] = len(sm_mats)
    return out


# ==============================================================================
# STEP 5: Import 12 Real-DEM Sculpted Terrain GLBs (ComplexAsSimple Collision!)
# ==============================================================================
def import_dem_terrains() -> Dict[str, str]:
    tmat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain")
    out: Dict[str, str] = {}
    for glb in sorted(TERRAIN_DIR.glob("SM_WW3_Terrain_*.glb")):
        name = glb.stem
        sm, src_subdir = import_glb_as_static_mesh(glb, "/Game/Maps/Terrain", name)
        if not sm:
            cleanup_src_subdir(src_subdir)
            out[name] = "FAIL"
            continue
        if isinstance(tmat, unreal.MaterialInterface):
            sm.set_material(0, tmat)
        # Enable per-triangle ComplexAsSimple collision for accurate 4-point vehicle suspension & terrain raycasts!
        try:
            bs = sm.get_editor_property("body_setup")
            if bs:
                bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        except Exception:
            pass
        eal.save_asset(f"/Game/Maps/Terrain/{name}", only_if_is_dirty=False)
        cleanup_src_subdir(src_subdir)
        out[name] = "OK"
    return out


# ==============================================================================
# STEP 6: Import 98 Topographic Minimaps & 64 Tactical Icons + Clean Dup Portraits
# ==============================================================================
def import_minimaps_and_icons() -> Dict[str, Any]:
    mm_pngs = sorted(MINIMAP_DIR.glob("T_Minimap_*.png")) if MINIMAP_DIR.is_dir() else []
    if mm_pngs:
        asset_tools.import_asset_tasks([make_import_task(p, "/Game/UI/Minimap", p.stem) for p in mm_pngs])
        for p in mm_pngs:
            configure_tex(f"/Game/UI/Minimap/{p.stem}", "UI")

    ic_pngs = sorted(ICONS_DIR.glob("T_Cmd_*.png")) if ICONS_DIR.is_dir() else []
    if ic_pngs:
        asset_tools.import_asset_tasks([make_import_task(p, "/Game/UI/Icons", p.stem) for p in ic_pngs])
        for p in ic_pngs:
            configure_tex(f"/Game/UI/Icons/{p.stem}", "UI")

    # Purge duplicate Icons/T_Portrait_* assets (active portraits live cleanly in /Game/UI/Portraits/)
    removed_dups = 0
    if eal.does_directory_exist("/Game/UI/Icons"):
        for ap in list(eal.list_assets("/Game/UI/Icons", recursive=False)):
            pkg = ap.split(".")[0]
            if pkg.rsplit("/", 1)[-1].startswith("T_Portrait_"):
                if eal.delete_asset(pkg):
                    removed_dups += 1

    return {"minimaps_imported": len(mm_pngs), "icons_imported": len(ic_pngs), "dup_portraits_removed": removed_dups}


def main() -> None:
    ctx = import_skins_and_build_masters()
    leg = upgrade_all_existing_unit_skins(ctx)
    c1m = import_cycle1_models(ctx)
    nbh = import_neighborhood_kit()
    ter = import_dem_terrains()
    ui  = import_minimaps_and_icons()

    report = {
        "skin_sets": ctx["skin_sets"],
        "existing_skins_upgraded": leg["updated_count"],
        "cycle1_models": c1m,
        "neighborhood_kit": nbh,
        "dem_terrains": ter,
        "ui": ui,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle1Import] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
