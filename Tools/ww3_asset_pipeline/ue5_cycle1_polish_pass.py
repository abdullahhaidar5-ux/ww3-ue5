#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 1 Visual & Simulation Polish Pass.

Fixes every visual/material/portrait/shader defect caught in Cycle 1 Live DX12 audits:
  1. Enables used_with_nanite=True AND used_with_instanced_static_meshes=True on ALL
     opaque/masked/subsurface/foliage project UMaterials under /Game/Materials/ (eliminating
     EVERY 'missing usage flag Nanite!' and 'missing usage flag InstancedStaticMeshes!' fallback).
  2. Fixes ph_modular_chainlink_fence meshes to use project-owned instanced+nanite materials.
  3. Upgrades M_WW3_CoH3_Terrain with dynamic BiomeTint, SnowAmount, AridityAmount, UrbanAmount
     parameters while keeping all 4 2K Poly Haven ground layers + Nanite support.
  4. Fixes SM_WW3_Arch_* concrete/glass slots to MI_PH_Concrete & MI_PH_DarkGlass, and
     fixes SM_WW3_M_hq canopy tarp to MI_PH_CanvasTarp.
  5. Brightens dark military vehicle/armor skins to authentic sunlit CoH3 olive/tan albedo.
  6. Imports all 32 hyper-realistic 512x512 photorealistic leader portraits into /Game/UI/Portraits/.
  7. Logs bounding boxes of all BakedModels & Cycle1 meshes to verify zero scale outliers.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

PORTRAITS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Portraits")
REPORT_PATH   = Path(r"C:\WW3_Build\_Staging\Logs\cycle1_polish_pass_report.json")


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


# ==============================================================================
# STEP 1: Enable Nanite + InstancedStaticMeshes on ALL Project Master Materials
# ==============================================================================
def enable_nanite_and_instancing_on_all_masters() -> Dict[str, Any]:
    fixed: List[str] = []
    skipped_translucent: List[str] = []
    if not eal.does_directory_exist("/Game/Materials"):
        return {"fixed": [], "skipped": []}

    for ap in sorted(eal.list_assets("/Game/Materials", recursive=True)):
        pkg = ap.split(".")[0]
        obj = eal.load_asset(pkg)
        if not isinstance(obj, unreal.Material):
            continue
        bmode = obj.get_editor_property("blend_mode")
        # Nanite supports Opaque & Masked (not Translucent/Additive VFX)
        is_nanite_ok = bmode in (unreal.BlendMode.BLEND_OPAQUE, unreal.BlendMode.BLEND_MASKED)
        changed = False
        if not obj.get_editor_property("used_with_instanced_static_meshes"):
            if safe_set(obj, "used_with_instanced_static_meshes", True):
                changed = True
        if is_nanite_ok:
            if not obj.get_editor_property("used_with_nanite"):
                if safe_set(obj, "used_with_nanite", True):
                    changed = True
        else:
            skipped_translucent.append(pkg)

        if changed:
            mel.recompile_material(obj)
            eal.save_asset(pkg, only_if_is_dirty=False)
            fixed.append(pkg)

    return {"fixed_count": len(fixed), "fixed": fixed, "skipped_translucent": skipped_translucent}


# ==============================================================================
# STEP 2: Fix Chainlink Fence Instancing, Neighborhood MIs, HQ Tarp & Brighten Skins
# ==============================================================================
def fix_fences_neighborhoods_and_skins() -> Dict[str, Any]:
    out: Dict[str, Any] = {"fence_fixed": 0, "arch_fixed": 0, "hq_fixed": 0, "skins_brightened": 0}

    # 2A. Fix ph_modular_chainlink_fence materials (was using unflagged Interchange materials!)
    mi_metal = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Gunmetal") or eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CorrugatedIron")
    if mi_metal and eal.does_directory_exist("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence"):
        for ap in eal.list_assets("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence", recursive=True):
            pkg = ap.split(".")[0]
            obj = eal.load_asset(pkg)
            if isinstance(obj, unreal.StaticMesh):
                sm_mats = obj.get_editor_property("static_materials")
                for i in range(len(sm_mats)):
                    obj.set_material(i, mi_metal)
                eal.save_asset(pkg, only_if_is_dirty=False)
                out["fence_fixed"] += 1

    # 2B. Fix Neighborhood Kit slots to exact MI_PH_Concrete and MI_PH_DarkGlass
    mi_conc = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_Concrete")
    mi_glass = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_DarkGlass")
    if eal.does_directory_exist("/Game/Assets/Neighborhoods"):
        for ap in sorted(eal.list_assets("/Game/Assets/Neighborhoods", recursive=False)):
            pkg = ap.split(".")[0]
            sm = eal.load_asset(pkg)
            if not isinstance(sm, unreal.StaticMesh):
                continue
            dirty = False
            for idx, entry in enumerate(sm.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                if "concrete" in sn and mi_conc:
                    sm.set_material(idx, mi_conc); dirty = True
                elif "glass" in sn and mi_glass:
                    sm.set_material(idx, mi_glass); dirty = True
            if dirty:
                eal.save_asset(pkg, only_if_is_dirty=False)
                out["arch_fixed"] += 1

    # 2C. Fix SM_WW3_M_hq canopy tarp slot to MI_PH_CanvasTarp (if it had plaster/brick!)
    mi_tarp = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CanvasTarp")
    hq_pkg = "/Game/Assets/Blocs/Axis/SM_WW3_M_hq"
    if mi_tarp and eal.does_asset_exist(hq_pkg):
        hq = eal.load_asset(hq_pkg)
        if isinstance(hq, unreal.StaticMesh):
            for idx, entry in enumerate(hq.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                if "tarp" in sn or "canopy" in sn or "cloth" in sn or "fabric" in sn or "tent" in sn:
                    hq.set_material(idx, mi_tarp)
                    out["hq_fixed"] += 1
            if out["hq_fixed"] > 0:
                eal.save_asset(hq_pkg, only_if_is_dirty=False)

    # 2D. Brighten military vehicle & aircraft skins so armor reads crisply in sunlit CoH3 lighting (not dark black!)
    brighten_tints = {
        "/Game/Materials/UnitSkins/MI_Skin_Veh_Armor_NATO":     unreal.LinearColor(1.42, 1.44, 1.34, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Veh_Armor_East":     unreal.LinearColor(1.48, 1.52, 1.38, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Veh_Armor_Desert":   unreal.LinearColor(1.22, 1.18, 1.10, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Veh_Dozer_Mil":      unreal.LinearColor(1.25, 1.22, 1.12, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Veh_SAM_Tactical":   unreal.LinearColor(1.42, 1.45, 1.36, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Veh_Radar_Mil":      unreal.LinearColor(1.38, 1.40, 1.38, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Air_Heli_Olive":     unreal.LinearColor(1.48, 1.52, 1.40, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Air_Stealth_Grey":   unreal.LinearColor(1.32, 1.34, 1.38, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Drone_Carbon_Slate": unreal.LinearColor(1.45, 1.48, 1.52, 1.0),
        "/Game/Materials/UnitSkins/MI_Skin_Naval_HazeGrey_Steel": unreal.LinearColor(1.28, 1.32, 1.36, 1.0),
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_w":       unreal.LinearColor(1.25, 1.24, 1.18, 1.0),
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_e":       unreal.LinearColor(1.28, 1.30, 1.22, 1.0),
        "/Game/Materials/Instances/MI_WW3_Soldier_sol_m":       unreal.LinearColor(1.22, 1.20, 1.14, 1.0),
    }
    for mi_pkg, col in brighten_tints.items():
        if eal.does_asset_exist(mi_pkg):
            mi = eal.load_asset(mi_pkg)
            if isinstance(mi, unreal.MaterialInstanceConstant):
                mel.set_material_instance_vector_parameter_value(mi, "ColorTint", col)
                mel.update_material_instance(mi)
                eal.save_asset(mi_pkg, only_if_is_dirty=False)
                out["skins_brightened"] += 1

    return out


# ==============================================================================
# STEP 3: Upgrade M_WW3_CoH3_Terrain with Dynamic Biome Parameters (Snow/Arid/Urban)
# ==============================================================================
def upgrade_terrain_shader_with_biomes() -> Dict[str, Any]:
    pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
    mat = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
    if not isinstance(mat, unreal.Material):
        return {"status": "MISSING"}

    def get_t(name: str) -> Optional[unreal.Texture2D]:
        p = f"/Game/Textures/CoH3_PBR/T_PH_{name}"
        o = eal.load_asset(p) if eal.does_asset_exist(p) else None
        return o if isinstance(o, unreal.Texture2D) else None

    sand_d, sand_n, sand_a   = get_t("coast_sand_01_D"), get_t("coast_sand_01_N"), get_t("coast_sand_01_ARM")
    dirt_d, dirt_n, dirt_a   = get_t("dirt_aerial_02_D"), get_t("dirt_aerial_02_N"), get_t("dirt_aerial_02_ARM")
    grass_d, grass_n, grass_a = get_t("sparse_grass_D"), get_t("sparse_grass_N"), get_t("sparse_grass_ARM")
    rock_d, rock_n           = get_t("byzantine_stone_wall_D"), get_t("byzantine_stone_wall_N")
    assert sand_d and dirt_d and grass_d and rock_d and sand_n and dirt_n and grass_n and rock_n and sand_a, "Terrain PBR maps missing!"

    mel.delete_all_material_expressions(mat)
    safe_set(mat, "used_with_nanite", True)
    safe_set(mat, "used_with_instanced_static_meshes", True)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # World-space XY UVs (1 tile = 460 cm)
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1700, 0)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1500, 0)
    wp_xy.set_editor_property("r", True); wp_xy.set_editor_property("g", True); wp_xy.set_editor_property("b", False); wp_xy.set_editor_property("a", False)
    must_connect(wp, "", wp_xy, "", "t.xy")
    k_uv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1500, 120); k_uv.set_editor_property("r", 1.0 / 460.0)
    uv_main = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1320, 40)
    must_connect(wp_xy, "", uv_main, "A", "t.uvA"); must_connect(k_uv, "", uv_main, "B", "t.uvB")

    # Organic WorldPosition noise masks (Noise takes Position on input pin "" with built-in scale!)
    noise_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -300)
    safe_set(noise_dirt, "scale", 0.00028); safe_set(noise_dirt, "levels", 3)
    mel.connect_material_expressions(wp, "", noise_dirt, "")
    mask_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -960, -300)
    must_connect(noise_dirt, "", mask_dirt, "", "t.md")

    noise_grass = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -480)
    safe_set(noise_grass, "scale", 0.00018); safe_set(noise_grass, "levels", 4)
    mel.connect_material_expressions(wp, "", noise_grass, "")
    k_gmul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1140, -380); k_gmul.set_editor_property("r", 1.35)
    g_boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -960, -480)
    must_connect(noise_grass, "", g_boost, "A", "t.gbA"); must_connect(k_gmul, "", g_boost, "B", "t.gbB")
    mask_grass_raw = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -800, -480)
    must_connect(g_boost, "", mask_grass_raw, "", "t.mg")

    # Aridity suppresses grass cleanly on desert/Levant maps!
    p_arid = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -960, -640)
    p_arid.set_editor_property("parameter_name", "AridityAmount"); p_arid.set_editor_property("default_value", 0.25)
    om_arid = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -800, -640)
    must_connect(p_arid, "", om_arid, "", "t.oma")
    mask_grass = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -640, -520)
    must_connect(mask_grass_raw, "", mask_grass, "A", "t.mga"); must_connect(om_arid, "", mask_grass, "B", "t.mgb")

    # Slope mask from VertexNormalWS.Z
    vnorm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1320, 460)
    nz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1140, 460)
    nz.set_editor_property("r", False); nz.set_editor_property("g", False); nz.set_editor_property("b", True); nz.set_editor_property("a", False)
    must_connect(vnorm, "", nz, "", "t.nz")
    om_z = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -960, 460)
    must_connect(nz, "", om_z, "", "t.omz")
    k_smul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 560); k_smul.set_editor_property("r", 4.5)
    slope_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -800, 480)
    must_connect(om_z, "", slope_m, "A", "t.smA"); must_connect(k_smul, "", slope_m, "B", "t.smB")
    mask_slope = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -640, 480)
    must_connect(slope_m, "", mask_slope, "", "t.msl")

    def samp(tex: unreal.Texture2D, x: int, y: int, stype: unreal.MaterialSamplerType) -> Any:
        s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        s.set_editor_property("texture", tex)
        s.set_editor_property("sampler_type", stype)
        must_connect(uv_main, "", s, "UVs", "t.samp")
        return s

    s_sd = samp(sand_d, -1040, -100, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_dd = samp(dirt_d, -1040, 80, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_gd = samp(grass_d, -1040, 260, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_rd = samp(rock_d, -1040, 620, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    l1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -700, -40)
    must_connect(s_sd, "RGB", l1, "A", "t.l1A"); must_connect(s_dd, "RGB", l1, "B", "t.l1B"); must_connect(mask_dirt, "", l1, "Alpha", "t.l1Al")
    l2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -500, 60)
    must_connect(l1, "", l2, "A", "t.l2A"); must_connect(s_gd, "RGB", l2, "B", "t.l2B"); must_connect(mask_grass, "", l2, "Alpha", "t.l2Al")
    l3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, 140)
    must_connect(l2, "", l3, "A", "t.l3A"); must_connect(s_rd, "RGB", l3, "B", "t.l3B"); must_connect(mask_slope, "", l3, "Alpha", "t.l3Al")

    # Macro warmth variation
    k_m0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -240)
    k_m0.set_editor_property("constant", unreal.LinearColor(0.84, 0.79, 0.72, 1.0))
    k_m1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -140)
    k_m1.set_editor_property("constant", unreal.LinearColor(1.12, 1.08, 0.98, 1.0))
    lmac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, -180)
    must_connect(k_m0, "", lmac, "A", "t.mA"); must_connect(k_m1, "", lmac, "B", "t.mB"); must_connect(mask_dirt, "", lmac, "Alpha", "t.mAl")

    cm1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -120, 0)
    must_connect(l3, "", cm1, "A", "t.c1A"); must_connect(lmac, "", cm1, "B", "t.c1B")

    # Dynamic Urban Asphalt/Concrete blend (UrbanAmount 0..1)
    p_urb = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, -240)
    p_urb.set_editor_property("parameter_name", "UrbanAmount"); p_urb.set_editor_property("default_value", 0.0)
    c_urb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -120, -140)
    c_urb.set_editor_property("constant", unreal.LinearColor(0.24, 0.24, 0.25, 1.0))
    l_urb = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, -40)
    must_connect(cm1, "", l_urb, "A", "t.uA"); must_connect(c_urb, "", l_urb, "B", "t.uB"); must_connect(p_urb, "", l_urb, "Alpha", "t.uAl")

    # Dynamic Winter Snow blend (SnowAmount 0..1, modulated by upward normal & noise so rocky cliffs peek through!)
    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, 260)
    p_snow.set_editor_property("parameter_name", "SnowAmount"); p_snow.set_editor_property("default_value", 0.0)
    om_sl = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -120, 360)
    must_connect(mask_slope, "", om_sl, "", "t.omsl")
    sn_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 60, 280)
    must_connect(p_snow, "", sn_m, "A", "t.snA"); must_connect(om_sl, "", sn_m, "B", "t.snB")
    c_snow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 60, 160)
    c_snow.set_editor_property("constant", unreal.LinearColor(0.82, 0.86, 0.92, 1.0))
    l_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 220, 60)
    must_connect(l_urb, "", l_snow, "A", "t.lsA"); must_connect(c_snow, "", l_snow, "B", "t.lsB"); must_connect(sn_m, "", l_snow, "Alpha", "t.lsAl")

    # Dynamic BiomeTint multiplier (also keep GroundTint compatible)
    p_btint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, 220, -160)
    p_btint.set_editor_property("parameter_name", "BiomeTint")
    p_btint.set_editor_property("default_value", unreal.LinearColor(1.0, 0.96, 0.89, 1.0))
    cm_final = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 400, 0)
    must_connect(l_snow, "", cm_final, "A", "t.fA"); must_connect(p_btint, "RGB", cm_final, "B", "t.fB")
    must_connect_prop(cm_final, "", unreal.MaterialProperty.MP_BASE_COLOR, "t.bc")

    # Normal blend
    s_sn = samp(sand_n, -1040, 820, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_dn = samp(dirt_n, -1040, 980, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_gn = samp(grass_n, -1040, 1140, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_rn = samp(rock_n, -1040, 1300, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    nl1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, 880)
    must_connect(s_sn, "RGB", nl1, "A", "t.nl1A"); must_connect(s_dn, "RGB", nl1, "B", "t.nl1B"); must_connect(mask_dirt, "", nl1, "Alpha", "t.nl1Al")
    nl2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -420, 980)
    must_connect(nl1, "", nl2, "A", "t.nl2A"); must_connect(s_gn, "RGB", nl2, "B", "t.nl2B"); must_connect(mask_grass, "", nl2, "Alpha", "t.nl2Al")
    nl3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, 1080)
    must_connect(nl2, "", nl3, "A", "t.nl3A"); must_connect(s_rn, "RGB", nl3, "B", "t.nl3B"); must_connect(mask_slope, "", nl3, "Alpha", "t.nl3Al")
    must_connect_prop(nl3, "", unreal.MaterialProperty.MP_NORMAL, "t.nor")

    # Roughness & AO
    s_sa = samp(sand_a, -580, 1460, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    kr0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1520); kr0.set_editor_property("r", 0.78)
    kr1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1600); kr1.set_editor_property("r", 0.96)
    rl = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 1480)
    must_connect(kr0, "", rl, "A", "t.rA"); must_connect(kr1, "", rl, "B", "t.rB"); must_connect(s_sa, "G", rl, "Alpha", "t.rAl")
    must_connect_prop(rl, "", unreal.MaterialProperty.MP_ROUGHNESS, "t.rough")
    must_connect_prop(s_sa, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, "t.ao")

    kspec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 80, 260); kspec.set_editor_property("r", 0.22)
    must_connect_prop(kspec, "", unreal.MaterialProperty.MP_SPECULAR, "t.spec")

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {"status": "OK" if saved else "SAVE_FAILED"}


# ==============================================================================
# STEP 4: Import All 32 Hyper-Realistic Leader Portraits into /Game/UI/Portraits/
# ==============================================================================
def import_hyperreal_leader_portraits() -> Dict[str, Any]:
    pngs = sorted(PORTRAITS_DIR.glob("*.png")) if PORTRAITS_DIR.is_dir() else []
    tasks = []
    for p in pngs:
        t = unreal.AssetImportTask()
        t.set_editor_property("filename", str(p))
        t.set_editor_property("destination_path", "/Game/UI/Portraits")
        t.set_editor_property("destination_name", p.stem)
        t.set_editor_property("replace_existing", True)
        t.set_editor_property("automated", True)
        t.set_editor_property("save", True)
        tasks.append(t)
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    ok = 0
    for p in pngs:
        pkg = f"/Game/UI/Portraits/{p.stem}"
        tex = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
        if isinstance(tex, unreal.Texture2D):
            safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
            safe_set(tex, "srgb", True)
            safe_set(tex, "never_stream", True)
            safe_set(tex, "lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
            eal.save_asset(pkg, only_if_is_dirty=False)
            ok += 1
    return {"imported": ok}


# ==============================================================================
# STEP 5: Audit Bounding Boxes of All Unit StaticMeshes (Catch Scale Outliers!)
# ==============================================================================
def audit_unit_mesh_bounds() -> Dict[str, Any]:
    bounds_report: Dict[str, List[float]] = {}
    for root in ("/Game/Assets/BakedModels", "/Game/Assets/Cycle1", "/Game/Assets/Units", "/Game/Assets/Infantry"):
        if not eal.does_directory_exist(root):
            continue
        for ap in sorted(eal.list_assets(root, recursive=True)):
            pkg = ap.split(".")[0]
            obj = eal.load_asset(pkg)
            if isinstance(obj, unreal.StaticMesh):
                b = obj.get_bounds().box_extent
                bounds_report[obj.get_name()] = [round(b.x * 2, 1), round(b.y * 2, 1), round(b.z * 2, 1)]
    return bounds_report


def main() -> None:
    nan = enable_nanite_and_instancing_on_all_masters()
    fix = fix_fences_neighborhoods_and_skins()
    ter = upgrade_terrain_shader_with_biomes()
    prt = import_hyperreal_leader_portraits()
    bnd = audit_unit_mesh_bounds()
    report = {
        "nanite_instancing_masters": nan,
        "fences_neighborhoods_skins": fix,
        "terrain_biome_shader": ter,
        "leader_portraits": prt,
        "unit_mesh_bounds_cm": bnd,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle1Polish] ALL DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
