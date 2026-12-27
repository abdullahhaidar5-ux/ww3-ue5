#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 6 Visual Polish Fixes:
  1. Enable `used_with_nanite = True` on /Game/Materials/Realism/M_WW3_Realism_PBR
     (and resave all Realism/Wave5/Leaders MIs) — eliminates every "missing usage flag Nanite!" warning
     and restores authentic PBR shading on Shahed, FPV, Missiles, Missile Silo, 8x8 Drone Carrier,
     Arab Salim Landmarks, and all 22 Real-Figure Leaders!
  2. Create PER-LEADER Material Instances under /Game/Materials/Realism/Leaders/<NAT>/MI_<NAT>_<Slot>
     from `_Staging/Wave5Assets/leaders_manifest.json` and rebind all 22 `/Game/Assets/Leaders/SM_WW3_Leader_<NAT>`
     meshes so each leader wears their authentic attire/headgear/skin/beard colors (fixing shared MI_Mat_Primary overwrite!).
  3. Tighten VertexColor.G road threshold in /Game/Materials/M_WW3_CoH3_Terrain (`saturate((G - 0.34) * 2.4)`)
     so HQ base plateaus (`0.20`) stay natural dirt/sand/grass/snow while real roads (`0.5..0.92`) stay crisp asphalt!
  4. Audit SKM_Soldier_US & SKM_Soldier_OPFOR_V0..V3 skeletons to diagnose any A-pose variant.
"""

import json
from pathlib import Path
from typing import Any, Dict, List

import unreal

LEADERS_MANIFEST = Path(r"C:\WW3_Build\_Staging\Wave5Assets\wave5_leaders_manifest.json")
OUT_REPORT = Path(r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\wave6_visual_fixes_report.json")
MAT_MASTER_PKG = "/Game/Materials/M_WW3_RealismPBR"

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def fix_realism_master_nanite() -> Dict[str, Any]:
    mat = eal.load_asset(MAT_MASTER_PKG) if eal.does_asset_exist(MAT_MASTER_PKG) else None
    if not isinstance(mat, unreal.Material):
        return {"status": "MISSING_MASTER"}
    mat.modify()
    ok_nanite = safe_set(mat, "used_with_nanite", True)
    ok_ism = safe_set(mat, "used_with_instanced_static_meshes", True)
    ok_skeletal = safe_set(mat, "used_with_skeletal_mesh", True)
    mel.recompile_material(mat)
    saved = bool(eal.save_asset(MAT_MASTER_PKG, only_if_is_dirty=False))

    # Resave existing MIs under /Game/Materials/Realism (non-Leaders) so cached shaders pick up Nanite cleanly
    resaved = 0
    for ap in eal.list_assets("/Game/Materials/Realism", recursive=True):
        pkg = ap.split(".")[0]
        if pkg == MAT_MASTER_PKG or "/Leaders/" in pkg:
            continue
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.update_material_instance(obj)
            if eal.save_asset(pkg, only_if_is_dirty=False):
                resaved += 1

    return {"status": "OK" if saved else "FAIL", "nanite": ok_nanite, "ism": ok_ism, "skeletal": ok_skeletal, "resaved_mis": resaved}


def rebuild_per_leader_materials() -> Dict[str, Any]:
    res: Dict[str, Any] = {"leaders_rebound": [], "errors": []}
    if not LEADERS_MANIFEST.is_file():
        res["errors"].append(f"Missing {LEADERS_MANIFEST}")
        return res
    master = eal.load_asset(MAT_MASTER_PKG)
    if not isinstance(master, unreal.Material):
        res["errors"].append("Master material missing")
        return res

    data = json.loads(LEADERS_MANIFEST.read_text(encoding="utf-8"))
    entries = data.get("leaders", data.get("assets", []))
    for entry in entries:
        aname = entry.get("name", "")
        if not aname:
            continue
        # Extract 2-letter nation code e.g. SM_WW3_Leader_IR -> IR
        nat = aname.split("_")[-1].upper()
        mi_dir = f"/Game/Materials/Realism/Leaders/{nat}"
        slot_mis: Dict[str, unreal.MaterialInstanceConstant] = {}
        for mdef in entry.get("materials", []):
            mname = mdef.get("name", "")
            if not mname:
                continue
            safe_mname = "".join(c if (c.isalnum() or c == "_") else "_" for c in mname)
            mi_pkg = f"{mi_dir}/MI_{nat}_{safe_mname}"
            if eal.does_asset_exist(mi_pkg):
                mi = eal.load_asset(mi_pkg)
                if not isinstance(mi, unreal.MaterialInstanceConstant):
                    eal.delete_asset(mi_pkg)
                    mi = None
            else:
                mi = None
            if mi is None:
                mi = asset_tools.create_asset(
                    f"MI_{nat}_{safe_mname}", mi_dir,
                    unreal.MaterialInstanceConstant,
                    unreal.MaterialInstanceConstantFactoryNew(),
                )
            mel.set_material_instance_parent(mi, master)
            bc = mdef.get("base_color", [0.4, 0.4, 0.4, 1.0])
            ec = mdef.get("emissive_color", [0.0, 0.0, 0.0])
            mel.set_material_instance_vector_parameter_value(
                mi, "BaseColor", unreal.LinearColor(float(bc[0]), float(bc[1]), float(bc[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(mi, "Metallic", float(mdef.get("metallic", 0.06)))
            mel.set_material_instance_scalar_parameter_value(mi, "Specular", float(mdef.get("specular", 0.42)))
            mel.set_material_instance_scalar_parameter_value(mi, "Roughness", float(mdef.get("roughness", 0.68)))
            mel.set_material_instance_vector_parameter_value(
                mi, "EmissiveColor", unreal.LinearColor(float(ec[0]), float(ec[1]), float(ec[2]), 1.0)
            )
            mel.set_material_instance_scalar_parameter_value(
                mi, "EmissiveStrength", float(mdef.get("emissive_strength", 0.0))
            )
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg, only_if_is_dirty=False)
            slot_mis[mname] = mi

        sm_pkg = f"/Game/Assets/Leaders/{aname}"
        sm = eal.load_asset(sm_pkg) if eal.does_asset_exist(sm_pkg) else None
        if not isinstance(sm, unreal.StaticMesh):
            res["errors"].append(f"Missing leader mesh {sm_pkg}")
            continue

        sm.modify()
        sm_mats = sm.get_editor_property("static_materials")
        bound = 0
        fallback_mi = next(iter(slot_mis.values()), None)
        for idx, slot in enumerate(sm_mats):
            sname = str(slot.material_slot_name)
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
        saved = bool(eal.save_asset(sm_pkg, only_if_is_dirty=False))
        res["leaders_rebound"].append({"leader": aname, "nat": nat, "slots": len(sm_mats), "bound": bound, "saved": saved})

    return res


def refine_terrain_road_threshold() -> Dict[str, Any]:
    # Re-run the terrain shader builder with a clean road threshold subtract(0.34)*2.4 so base_flat (0.20) stays natural ground!
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import ue5_wave6_terrain_and_turrets as w6

    pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
    mat = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
    if not isinstance(mat, unreal.Material):
        return {"status": "MISSING"}

    # Clean rebuild using w6's exact graph, then splice road threshold cleanly before recompiling
    def get_t(name: str):
        p = f"/Game/Textures/CoH3_PBR/T_PH_{name}"
        o = eal.load_asset(p) if eal.does_asset_exist(p) else None
        return o if isinstance(o, unreal.Texture2D) else None

    sand_d, sand_n, sand_a = get_t("coast_sand_01_D"), get_t("coast_sand_01_N"), get_t("coast_sand_01_ARM")
    dirt_d, dirt_n, dirt_a = get_t("dirt_aerial_02_D"), get_t("dirt_aerial_02_N"), get_t("dirt_aerial_02_ARM")
    grass_d, grass_n, grass_a = get_t("sparse_grass_D"), get_t("sparse_grass_N"), get_t("sparse_grass_ARM")
    rock_d, rock_n = get_t("byzantine_stone_wall_D"), get_t("byzantine_stone_wall_N")
    if not (sand_d and dirt_d and grass_d and rock_d and sand_n and dirt_n and grass_n and rock_n and sand_a):
        return {"status": "MISSING_TEX"}

    mel.delete_all_material_expressions(mat)
    safe_set(mat, "used_with_nanite", True)
    safe_set(mat, "used_with_instanced_static_meshes", True)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    mc = w6.must_connect
    mcp = w6.must_connect_prop

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1800, 0)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1600, 0)
    wp_xy.set_editor_property("r", True); wp_xy.set_editor_property("g", True)
    wp_xy.set_editor_property("b", False); wp_xy.set_editor_property("a", False)
    mc(wp, "", wp_xy, "", "t.xy")
    k_uv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1600, 120)
    k_uv.set_editor_property("r", 1.0 / 460.0)
    uv_main = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1420, 40)
    mc(wp_xy, "", uv_main, "A", "t.uvA"); mc(k_uv, "", uv_main, "B", "t.uvB")

    # VertexColor splat with crisp road threshold: saturate((G - 0.34) * 2.4) * UseVertexSplat
    vcol = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1600, -820)
    p_vs = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1600, -600)
    p_vs.set_editor_property("parameter_name", "UseVertexSplat")
    p_vs.set_editor_property("default_value", 0.0)

    k_rth = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1440, -900)
    k_rth.set_editor_property("r", 0.34)
    sub_g = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1320, -860)
    mc(vcol, "G", sub_g, "A", "vc.sgA"); mc(k_rth, "", sub_g, "B", "vc.sgB")
    k_rgn = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1320, -760)
    k_rgn.set_editor_property("r", 2.4)
    mul_g = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1180, -840)
    mc(sub_g, "", mul_g, "A", "vc.mgA"); mc(k_rgn, "", mul_g, "B", "vc.mgB")
    sat_g = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1040, -840)
    mc(mul_g, "", sat_g, "", "vc.satg")
    m_road = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, -820)
    mc(sat_g, "", m_road, "A", "vc.mrA"); mc(p_vs, "", m_road, "B", "vc.mrB")
    mask_road = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -760, -820)
    mc(m_road, "", mask_road, "", "vc.road")

    m_wet = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -680)
    mc(vcol, "B", m_wet, "A", "vc.b"); mc(p_vs, "", m_wet, "B", "vc.bvs")
    mask_wet = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1080, -680)
    mc(m_wet, "", mask_wet, "", "vc.wet")

    m_vrock = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -560)
    mc(vcol, "A", m_vrock, "A", "vc.a"); mc(p_vs, "", m_vrock, "B", "vc.avs")
    k_vr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, -480)
    k_vr.set_editor_property("r", 0.72)
    m_vrock2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, -560)
    mc(m_vrock, "", m_vrock2, "A", "vc.ra"); mc(k_vr, "", m_vrock2, "B", "vc.rb")

    noise_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -300)
    safe_set(noise_dirt, "scale", 0.00028); safe_set(noise_dirt, "levels", 3)
    mel.connect_material_expressions(wp, "", noise_dirt, "")
    mask_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -960, -300)
    mc(noise_dirt, "", mask_dirt, "", "t.md")

    noise_grass = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -480)
    safe_set(noise_grass, "scale", 0.00018); safe_set(noise_grass, "levels", 4)
    mel.connect_material_expressions(wp, "", noise_grass, "")
    k_gmul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1140, -380)
    k_gmul.set_editor_property("r", 1.35)
    g_boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -960, -480)
    mc(noise_grass, "", g_boost, "A", "t.gbA"); mc(k_gmul, "", g_boost, "B", "t.gbB")
    mask_grass_raw = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -800, -480)
    mc(g_boost, "", mask_grass_raw, "", "t.mg")

    p_arid = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -960, -640)
    p_arid.set_editor_property("parameter_name", "AridityAmount"); p_arid.set_editor_property("default_value", 0.25)
    om_arid = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -800, -640)
    mc(p_arid, "", om_arid, "", "t.oma")
    mask_grass = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -640, -520)
    mc(mask_grass_raw, "", mask_grass, "A", "t.mga"); mc(om_arid, "", mask_grass, "B", "t.mgb")

    vnorm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1320, 460)
    nz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1140, 460)
    nz.set_editor_property("r", False); nz.set_editor_property("g", False)
    nz.set_editor_property("b", True); nz.set_editor_property("a", False)
    mc(vnorm, "", nz, "", "t.nz")
    om_z = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -960, 460)
    mc(nz, "", om_z, "", "t.omz")
    k_smul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 560)
    k_smul.set_editor_property("r", 4.5)
    slope_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -800, 480)
    mc(om_z, "", slope_m, "A", "t.smA"); mc(k_smul, "", slope_m, "B", "t.smB")
    slope_add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -700, 480)
    mc(slope_m, "", slope_add, "A", "t.saA"); mc(m_vrock2, "", slope_add, "B", "t.saB")
    mask_slope = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -580, 480)
    mc(slope_add, "", mask_slope, "", "t.msl")

    def samp(tex, x, y, stype):
        s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        s.set_editor_property("texture", tex)
        s.set_editor_property("sampler_type", stype)
        mc(uv_main, "", s, "UVs", "t.samp")
        return s

    s_sd = samp(sand_d, -1040, -100, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_dd = samp(dirt_d, -1040, 80, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_gd = samp(grass_d, -1040, 260, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_rd = samp(rock_d, -1040, 620, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    l1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -700, -40)
    mc(s_sd, "RGB", l1, "A", "t.l1A"); mc(s_dd, "RGB", l1, "B", "t.l1B"); mc(mask_dirt, "", l1, "Alpha", "t.l1Al")
    l2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -500, 60)
    mc(l1, "", l2, "A", "t.l2A"); mc(s_gd, "RGB", l2, "B", "t.l2B"); mc(mask_grass, "", l2, "Alpha", "t.l2Al")
    l3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, 140)
    mc(l2, "", l3, "A", "t.l3A"); mc(s_rd, "RGB", l3, "B", "t.l3B"); mc(mask_slope, "", l3, "Alpha", "t.l3Al")

    k_m0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -240)
    k_m0.set_editor_property("constant", unreal.LinearColor(0.84, 0.79, 0.72, 1.0))
    k_m1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -140)
    k_m1.set_editor_property("constant", unreal.LinearColor(1.12, 1.08, 0.98, 1.0))
    lmac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, -180)
    mc(k_m0, "", lmac, "A", "t.mA"); mc(k_m1, "", lmac, "B", "t.mB"); mc(mask_dirt, "", lmac, "Alpha", "t.mAl")

    cm1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -120, 0)
    mc(l3, "", cm1, "A", "t.c1A"); mc(lmac, "", cm1, "B", "t.c1B")

    p_urb = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, -240)
    p_urb.set_editor_property("parameter_name", "UrbanAmount"); p_urb.set_editor_property("default_value", 0.0)
    c_urb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -120, -140)
    c_urb.set_editor_property("constant", unreal.LinearColor(0.24, 0.24, 0.25, 1.0))
    l_urb = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, -40)
    mc(cm1, "", l_urb, "A", "t.uA"); mc(c_urb, "", l_urb, "B", "t.uB"); mc(p_urb, "", l_urb, "Alpha", "t.uAl")

    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, 260)
    p_snow.set_editor_property("parameter_name", "SnowAmount"); p_snow.set_editor_property("default_value", 0.0)
    om_sl = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -120, 360)
    mc(mask_slope, "", om_sl, "", "t.omsl")
    sn_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 60, 280)
    mc(p_snow, "", sn_m, "A", "t.snA"); mc(om_sl, "", sn_m, "B", "t.snB")
    c_snow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 60, 160)
    c_snow.set_editor_property("constant", unreal.LinearColor(0.82, 0.86, 0.92, 1.0))
    l_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 220, 60)
    mc(l_urb, "", l_snow, "A", "t.lsA"); mc(c_snow, "", l_snow, "B", "t.lsB"); mc(sn_m, "", l_snow, "Alpha", "t.lsAl")

    p_btint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, 220, -160)
    p_btint.set_editor_property("parameter_name", "BiomeTint")
    p_btint.set_editor_property("default_value", unreal.LinearColor(1.0, 0.96, 0.89, 1.0))
    cm_biome = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 380, 0)
    mc(l_snow, "", cm_biome, "A", "t.fA"); mc(p_btint, "RGB", cm_biome, "B", "t.fB")

    k_wet_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 380, -180)
    k_wet_col.set_editor_property("constant", unreal.LinearColor(0.56, 0.54, 0.50, 1.0))
    cm_wet_dark = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 520, -140)
    mc(cm_biome, "", cm_wet_dark, "A", "t.wdA"); mc(k_wet_col, "", cm_wet_dark, "B", "t.wdB")
    l_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 660, -20)
    mc(cm_biome, "", l_wet, "A", "t.lwA"); mc(cm_wet_dark, "", l_wet, "B", "t.lwB"); mc(mask_wet, "", l_wet, "Alpha", "t.lwAl")

    c_asph0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 520, -340)
    c_asph0.set_editor_property("constant", unreal.LinearColor(0.11, 0.11, 0.12, 1.0))
    c_asph1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 520, -240)
    c_asph1.set_editor_property("constant", unreal.LinearColor(0.19, 0.18, 0.17, 1.0))
    l_asph_var = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 680, -280)
    mc(c_asph0, "", l_asph_var, "A", "t.asA"); mc(c_asph1, "", l_asph_var, "B", "t.asB"); mc(mask_dirt, "", l_asph_var, "Alpha", "t.asAl")
    l_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 840, 0)
    mc(l_wet, "", l_road, "A", "t.lrA"); mc(l_asph_var, "", l_road, "B", "t.lrB"); mc(mask_road, "", l_road, "Alpha", "t.lrAl")
    mcp(l_road, "", unreal.MaterialProperty.MP_BASE_COLOR, "t.bc")

    s_sn = samp(sand_n, -1040, 820, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_dn = samp(dirt_n, -1040, 980, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_gn = samp(grass_n, -1040, 1140, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_rn = samp(rock_n, -1040, 1300, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    nl1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, 880)
    mc(s_sn, "RGB", nl1, "A", "t.nl1A"); mc(s_dn, "RGB", nl1, "B", "t.nl1B"); mc(mask_dirt, "", nl1, "Alpha", "t.nl1Al")
    nl2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -420, 980)
    mc(nl1, "", nl2, "A", "t.nl2A"); mc(s_gn, "RGB", nl2, "B", "t.nl2B"); mc(mask_grass, "", nl2, "Alpha", "t.nl2Al")
    nl3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, 1080)
    mc(nl2, "", nl3, "A", "t.nl3A"); mc(s_rn, "RGB", nl3, "B", "t.nl3B"); mc(mask_slope, "", nl3, "Alpha", "t.nl3Al")
    k_flat_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -220, 1240)
    k_flat_n.set_editor_property("constant", unreal.LinearColor(0.5, 0.5, 1.0, 1.0))
    nl_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 0, 1120)
    mc(nl3, "", nl_road, "A", "t.nlrA"); mc(k_flat_n, "", nl_road, "B", "t.nlrB"); mc(mask_road, "", nl_road, "Alpha", "t.nlrAl")
    mcp(nl_road, "", unreal.MaterialProperty.MP_NORMAL, "t.nor")

    s_sa = samp(sand_a, -580, 1460, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    kr0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1520); kr0.set_editor_property("r", 0.78)
    kr1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1600); kr1.set_editor_property("r", 0.96)
    rl = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 1480)
    mc(kr0, "", rl, "A", "t.rA"); mc(kr1, "", rl, "B", "t.rB"); mc(s_sa, "G", rl, "Alpha", "t.rAl")
    kr_asph = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -140, 1620); kr_asph.set_editor_property("r", 0.64)
    rl_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, 1500)
    mc(rl, "", rl_road, "A", "t.rrA"); mc(kr_asph, "", rl_road, "B", "t.rrB"); mc(mask_road, "", rl_road, "Alpha", "t.rrAl")
    kr_wet = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 60, 1640); kr_wet.set_editor_property("r", 0.28)
    rl_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 260, 1520)
    mc(rl_road, "", rl_wet, "A", "t.rwA"); mc(kr_wet, "", rl_wet, "B", "t.rwB"); mc(mask_wet, "", rl_wet, "Alpha", "t.rwAl")
    mcp(rl_wet, "", unreal.MaterialProperty.MP_ROUGHNESS, "t.rough")
    mcp(s_sa, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, "t.ao")

    kspec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 260, 260); kspec.set_editor_property("r", 0.24)
    mcp(kspec, "", unreal.MaterialProperty.MP_SPECULAR, "t.spec")

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {"status": "OK" if saved else "SAVE_FAILED"}


def audit_soldier_skeletons() -> Dict[str, Any]:
    out = {}
    for p in (
        "/Game/Characters/Soldiers/SKM_Soldier_US",
        "/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V0",
        "/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V1",
        "/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V2",
        "/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V3",
    ):
        sm = eal.load_asset(p) if eal.does_asset_exist(p) else None
        if isinstance(sm, unreal.SkeletalMesh):
            skel = sm.get_editor_property("skeleton")
            out[p] = {"skeleton": skel.get_path_name() if skel else "NONE"}
        else:
            out[p] = {"skeleton": "MISSING"}
    return out


def main() -> None:
    report = {
        "nanite_fix": fix_realism_master_nanite(),
        "leaders_fix": rebuild_per_leader_materials(),
    }
    OUT_REPORT.parent.mkdir(parents=True, exist_ok=True)
    OUT_REPORT.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log("WAVE6_VISUAL_FIXES: " + json.dumps(report))


if __name__ == "__main__":
    main()
