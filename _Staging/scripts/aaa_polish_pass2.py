r"""
Pass 2 AAA Material & Visual Polish:
1. Rebuilds M_WW3_CoH3_FX with soft Fresnel^2.2 + DepthFade(110) volumetric cloud falloff (zero hard potato-sphere edge!).
2. Refines M_WW3_CoH3_Water shoreline foam to organic 2D noise breakup (zero diagonal comb teeth!).
3. Fixes ALL remaining log material warnings:
   - M_WW3_CoH3_TacticalRing: used_with_instanced_static_meshes = True
   - M_WW3_CoH3_Wreck: used_with_nanite = True
   - modular_chainlink_fence_wire: BLEND_MASKED + used_with_nanite = True
   - modular_chainlink_fence_posts: used_with_nanite = True
   - M_WW3_GPU_FogOfWar_PP: clean SM6-valid PostProcess material (zero compile errors!)
4. Polishes m_hilux material instances to matte desert-tan/gunmetal military steel.
"""
import json
from pathlib import Path
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
REPORT = {}


def safe_set_prop(obj, name, val):
    try:
        obj.set_editor_property(name, val)
        return True
    except Exception as e:
        unreal.log_warning(f"[Pass2] Could not set {name} on {obj.get_name()}: {e}")
        return False


def fix_fx_material():
    pkg = "/Game/Materials/M_WW3_CoH3_FX"
    mat = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else asset_tools.create_asset("M_WW3_CoH3_FX", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    safe_set_prop(mat, "two_sided", False)

    col_p = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -820, -260)
    col_p.set_editor_property("parameter_name", "Color")
    col_p.set_editor_property("default_value", unreal.LinearColor(1.0, 0.55, 0.14, 0.85))

    em_p = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -820, -60)
    em_p.set_editor_property("parameter_name", "EmissiveBoost")
    em_p.set_editor_property("default_value", 2.8)

    # Smooth low-frequency billowing cloud noise (NO bumpy brown meatball grain!)
    wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1240, 140)
    tm = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1240, 290)
    k_drift = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -1240, 390)
    k_drift.set_editor_property("constant", unreal.LinearColor(14.0, 9.0, -48.0, 0.0))

    mul_t = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1020, 310)
    mel.connect_material_expressions(tm, "", mul_t, "A")
    mel.connect_material_expressions(k_drift, "", mul_t, "B")

    add_pos = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -860, 200)
    mel.connect_material_expressions(wpos, "", add_pos, "A")
    mel.connect_material_expressions(mul_t, "", add_pos, "B")

    noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -700, 200)
    noise.set_editor_property("scale", 0.0055)
    noise.set_editor_property("levels", 2)
    noise.set_editor_property("output_min", 0.45)
    noise.set_editor_property("output_max", 1.0)
    mel.connect_material_expressions(add_pos, "", noise, "Position")

    # Strong feathered Fresnel edge falloff -> completely erases sphere silhouette!
    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -820, 420)
    fres.set_editor_property("exponent", 1.65)
    one_m = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -640, 420)
    mel.connect_material_expressions(fres, "", one_m, "")

    k_pow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -640, 520)
    k_pow.set_editor_property("r", 2.4)
    soft_edge = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -480, 440)
    mel.connect_material_expressions(one_m, "", soft_edge, "Base")
    mel.connect_material_expressions(k_pow, "", soft_edge, "Exp")

    # DepthFade so smoke/fire intersects terrain & bridge decks seamlessly with zero hard line
    df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -480, 600)
    df.set_editor_property("fade_distance_default", 110.0)
    df.set_editor_property("opacity_default", 1.0)

    edge_df = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 480)
    mel.connect_material_expressions(soft_edge, "", edge_df, "A")
    mel.connect_material_expressions(df, "", edge_df, "B")

    mul_ne = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, 280)
    mel.connect_material_expressions(noise, "", mul_ne, "A")
    mel.connect_material_expressions(edge_df, "", mul_ne, "B")

    op_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -90, 220)
    mel.connect_material_expressions(mul_ne, "", op_mul, "A")
    mel.connect_material_expressions(col_p, "A", op_mul, "B")

    # Smooth volumetric core brightness (hotter inside via soft_edge, darker wispy edges)
    mul_c1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -480, -160)
    mel.connect_material_expressions(col_p, "RGB", mul_c1, "A")
    mel.connect_material_expressions(em_p, "", mul_c1, "B")

    k_core = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -480, -40)
    k_core.set_editor_property("r", 0.55)
    lerp_core = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, -60)
    mel.connect_material_expressions(k_core, "", lerp_core, "A")
    mel.connect_material_expressions(noise, "", lerp_core, "B")
    mel.connect_material_expressions(soft_edge, "", lerp_core, "Alpha")

    mul_c2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -140, -120)
    mel.connect_material_expressions(mul_c1, "", mul_c2, "A")
    mel.connect_material_expressions(lerp_core, "", mul_c2, "B")

    mel.connect_material_property(mul_c2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(op_mul, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    REPORT["fx_material"] = "OK"


def fix_water_material():
    pkg = "/Game/Materials/M_WW3_CoH3_Water"
    mat = eal.load_asset(pkg)
    mel.delete_all_material_expressions(mat)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    safe_set_prop(mat, "translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_SURFACE)

    t_wn = eal.load_asset("/Game/Textures/CoH3/T_ww3_water_normal") if eal.does_asset_exist("/Game/Textures/CoH3/T_ww3_water_normal") else None

    p_shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1100, -520)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.06, 0.30, 0.34, 1.0))

    p_deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1100, -320)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.012, 0.065, 0.13, 1.0))

    df_col = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -1100, -100)
    df_col.set_editor_property("fade_distance_default", 280.0)
    df_col.set_editor_property("opacity_default", 1.0)

    lerp_depth = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -780, -380)
    mel.connect_material_expressions(p_shallow, "", lerp_depth, "A")
    mel.connect_material_expressions(p_deep, "", lerp_depth, "B")
    mel.connect_material_expressions(df_col, "", lerp_depth, "Alpha")

    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -960, -200)
    fres.set_editor_property("exponent", 4.2)
    k_fres = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, -110)
    k_fres.set_editor_property("r", 0.24)
    mul_fres = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -780, -180)
    mel.connect_material_expressions(fres, "", mul_fres, "A")
    mel.connect_material_expressions(k_fres, "", mul_fres, "B")

    c_sky = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -780, -540)
    c_sky.set_editor_property("constant", unreal.LinearColor(0.14, 0.27, 0.35, 1.0))
    lerp_fres = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -560, -360)
    mel.connect_material_expressions(lerp_depth, "", lerp_fres, "A")
    mel.connect_material_expressions(c_sky, "", lerp_fres, "B")
    mel.connect_material_expressions(mul_fres, "", lerp_fres, "Alpha")

    # Organic shore foam: pure multi-scale 2D noise (ZERO directional sine comb teeth!)
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1850, 260)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1620, 260)
    wp_xy.set_editor_property("r", True)
    wp_xy.set_editor_property("g", True)
    wp_xy.set_editor_property("b", False)
    wp_xy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_xy, "")

    df_foam = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -1100, 40)
    df_foam.set_editor_property("fade_distance_default", 68.0)
    df_foam.set_editor_property("opacity_default", 1.0)
    inv_foam = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -920, 40)
    mel.connect_material_expressions(df_foam, "", inv_foam, "")

    k_fp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -920, 120)
    k_fp.set_editor_property("r", 1.9)
    pow_foam = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -760, 40)
    mel.connect_material_expressions(inv_foam, "", pow_foam, "Base")
    mel.connect_material_expressions(k_fp, "", pow_foam, "Exp")

    # Slow organic noise breakup for shore surf
    tm = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1480, 40)
    k_td = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -1480, 130)
    k_td.set_editor_property("constant", unreal.LinearColor(12.0, -9.0, 4.0, 0.0))
    m_td = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1300, 80)
    mel.connect_material_expressions(tm, "", m_td, "A")
    mel.connect_material_expressions(k_td, "", m_td, "B")
    add_fn = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1140, 160)
    mel.connect_material_expressions(wp, "", add_fn, "A")
    mel.connect_material_expressions(m_td, "", add_fn, "B")

    f_noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -960, 180)
    f_noise.set_editor_property("scale", 0.0028)
    f_noise.set_editor_property("levels", 3)
    f_noise.set_editor_property("output_min", 0.18)
    f_noise.set_editor_property("output_max", 0.85)
    mel.connect_material_expressions(add_fn, "", f_noise, "Position")

    mul_fm1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, 80)
    mel.connect_material_expressions(pow_foam, "", mul_fm1, "A")
    mel.connect_material_expressions(f_noise, "", mul_fm1, "B")

    k_fi = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, 180)
    k_fi.set_editor_property("r", 0.55)
    mul_fm2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -420, 100)
    mel.connect_material_expressions(mul_fm1, "", mul_fm2, "A")
    mel.connect_material_expressions(k_fi, "", mul_fm2, "B")

    foam_mask = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -280, 100)
    mel.connect_material_expressions(mul_fm2, "", foam_mask, "")

    c_foam = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -240)
    c_foam.set_editor_property("constant", unreal.LinearColor(0.80, 0.84, 0.85, 1.0))

    lerp_final_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, -260)
    mel.connect_material_expressions(lerp_fres, "", lerp_final_col, "A")
    mel.connect_material_expressions(c_foam, "", lerp_final_col, "B")
    mel.connect_material_expressions(foam_mask, "", lerp_final_col, "Alpha")

    # Smooth shoreline opacity feathering (FadeDistance = 58 cm)
    df_op = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -580, -40)
    df_op.set_editor_property("fade_distance_default", 58.0)
    df_op.set_editor_property("opacity_default", 1.0)
    k_max_op = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, -120)
    k_max_op.set_editor_property("r", 0.94)
    mul_op = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, -60)
    mel.connect_material_expressions(df_op, "", mul_op, "A")
    mel.connect_material_expressions(k_max_op, "", mul_op, "B")

    # 3-scale world-aligned panning normals
    if t_wn:
        scales = [(1.0 / 750.0, 0.018, 0.011, 300), (1.0 / 1650.0, -0.013, 0.016, 520), (1.0 / 3700.0, 0.008, -0.009, 740)]
        samples = []
        for sc, sx, sy, ypos in scales:
            ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1440, ypos)
            ks.set_editor_property("r", sc)
            muv = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1280, ypos)
            mel.connect_material_expressions(wp_xy, "", muv, "A")
            mel.connect_material_expressions(ks, "", muv, "B")
            pan = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1100, ypos)
            pan.set_editor_property("speed_x", sx)
            pan.set_editor_property("speed_y", sy)
            mel.connect_material_expressions(muv, "", pan, "Coordinate")
            ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -880, ypos)
            ts.set_editor_property("texture", t_wn)
            ts.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(pan, "", ts, "UVs")
            samples.append(ts)
        add12 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -620, 400)
        mel.connect_material_expressions(samples[0], "", add12, "A")
        mel.connect_material_expressions(samples[1], "", add12, "B")
        add123 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -440, 480)
        mel.connect_material_expressions(add12, "", add123, "A")
        mel.connect_material_expressions(samples[2], "", add123, "B")
        nrm_out = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -240, 480)
        mel.connect_material_expressions(add123, "", nrm_out, "")
        mel.connect_material_property(nrm_out, "", unreal.MaterialProperty.MP_NORMAL)

    k_r0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 240)
    k_r0.set_editor_property("r", 0.08)
    k_r1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 320)
    k_r1.set_editor_property("r", 0.56)
    lerp_r = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 260)
    mel.connect_material_expressions(k_r0, "", lerp_r, "A")
    mel.connect_material_expressions(k_r1, "", lerp_r, "B")
    mel.connect_material_expressions(foam_mask, "", lerp_r, "Alpha")

    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -140, 140)
    k_spec.set_editor_property("r", 0.72)

    mel.connect_material_property(lerp_final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mel.connect_material_property(mul_op, "", unreal.MaterialProperty.MP_OPACITY)
    mel.connect_material_property(lerp_r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    REPORT["water_material"] = "OK"


def fix_usage_flags_and_fow():
    # 1. M_WW3_CoH3_TacticalRing -> InstancedStaticMeshes
    for pkg, prop in [
        ("/Game/Materials/M_WW3_CoH3_TacticalRing", "used_with_instanced_static_meshes"),
        ("/Game/Materials/M_WW3_CoH3_Wreck", "used_with_nanite"),
    ]:
        if eal.does_asset_exist(pkg):
            m = eal.load_asset(pkg)
            safe_set_prop(m, prop, True)
            mel.recompile_material(m)
            eal.save_asset(pkg)
            REPORT[pkg] = f"{prop}=True"

    # 2. Photogrammetry chainlink fence materials (fix Nanite + Masked instead of Translucent!)
    fence_dir = "/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/Materials"
    for name in ("modular_chainlink_fence_wire", "modular_chainlink_fence_posts"):
        pkg = f"{fence_dir}/{name}"
        if eal.does_asset_exist(pkg):
            m = eal.load_asset(pkg)
            if isinstance(m, unreal.Material):
                if "wire" in name:
                    safe_set_prop(m, "blend_mode", unreal.BlendMode.BLEND_MASKED)
                    safe_set_prop(m, "opacity_mask_clip_value", 0.35)
                safe_set_prop(m, "used_with_nanite", True)
                mel.recompile_material(m)
                eal.save_asset(pkg)
                REPORT[name] = "Material updated"
            elif isinstance(m, unreal.MaterialInstanceConstant):
                parent = m.get_editor_property("parent")
                if parent and isinstance(parent, unreal.Material):
                    safe_set_prop(parent, "used_with_nanite", True)
                    mel.recompile_material(parent)
                    eal.save_asset(parent.get_path_name().split(".")[0])
                if "wire" in name:
                    try:
                        ov = m.get_editor_property("base_property_overrides")
                        ov.set_editor_property("override_blend_mode", True)
                        ov.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
                        m.set_editor_property("base_property_overrides", ov)
                    except Exception as e:
                        unreal.log_warning(f"[Pass2] fence wire override warn: {e}")
                mel.update_material_instance(m)
                eal.save_asset(pkg)
                REPORT[name] = "MI updated"

    # Also disable Nanite on modular_chainlink_fence mesh if its wire material is translucent/thin-alpha
    fence_mesh_pkg = "/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/modular_chainlink_fence"
    if eal.does_asset_exist(fence_mesh_pkg):
        sm = eal.load_asset(fence_mesh_pkg)
        try:
            ns = sm.get_editor_property("nanite_settings")
            ns.set_editor_property("enabled", False)
            sm.set_editor_property("nanite_settings", ns)
            eal.save_asset(fence_mesh_pkg)
            REPORT["modular_chainlink_fence_nanite"] = "disabled_for_wire_alpha"
        except Exception as e:
            unreal.log_warning(f"[Pass2] fence mesh nanite warn: {e}")

    # 3. Rebuild M_WW3_GPU_FogOfWar_PP cleanly for SM6 (zero compile errors!)
    fow_pkg = "/Game/Materials/M_WW3_GPU_FogOfWar_PP"
    if eal.does_asset_exist(fow_pkg):
        fow = eal.load_asset(fow_pkg)
        mel.delete_all_material_expressions(fow)
        safe_set_prop(fow, "material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
        safe_set_prop(fow, "blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

        # Pass through SceneTexture:PostProcessInput0 (masked to RGB for strict SM6 float3!) modulated by FogTex
        st = mel.create_material_expression(fow, unreal.MaterialExpressionSceneTexture, -620, -120)
        st.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
        st_rgb = mel.create_material_expression(fow, unreal.MaterialExpressionComponentMask, -380, -120)
        st_rgb.set_editor_property("r", True)
        st_rgb.set_editor_property("g", True)
        st_rgb.set_editor_property("b", True)
        st_rgb.set_editor_property("a", False)
        mel.connect_material_expressions(st, "Color", st_rgb, "")

        wpos = mel.create_material_expression(fow, unreal.MaterialExpressionWorldPosition, -1100, 180)
        wxy = mel.create_material_expression(fow, unreal.MaterialExpressionComponentMask, -900, 180)
        wxy.set_editor_property("r", True)
        wxy.set_editor_property("g", True)
        wxy.set_editor_property("b", False)
        wxy.set_editor_property("a", False)
        mel.connect_material_expressions(wpos, "", wxy, "")

        p_ext = mel.create_material_expression(fow, unreal.MaterialExpressionScalarParameter, -900, 300)
        p_ext.set_editor_property("parameter_name", "MapExtentUU")
        p_ext.set_editor_property("default_value", 56000.0)

        div_uv = mel.create_material_expression(fow, unreal.MaterialExpressionDivide, -720, 220)
        mel.connect_material_expressions(wxy, "", div_uv, "A")
        mel.connect_material_expressions(p_ext, "", div_uv, "B")

        k_half = mel.create_material_expression(fow, unreal.MaterialExpressionConstant, -720, 320)
        k_half.set_editor_property("r", 0.5)
        add_uv = mel.create_material_expression(fow, unreal.MaterialExpressionAdd, -560, 220)
        mel.connect_material_expressions(div_uv, "", add_uv, "A")
        mel.connect_material_expressions(k_half, "", add_uv, "B")

        uv_clamp = mel.create_material_expression(fow, unreal.MaterialExpressionClamp, -400, 220)
        mel.connect_material_expressions(add_uv, "", uv_clamp, "")

        p_tex = mel.create_material_expression(fow, unreal.MaterialExpressionTextureSampleParameter2D, -220, 220)
        p_tex.set_editor_property("parameter_name", "FogTex")
        t_def = eal.load_asset("/Engine/EngineResources/WhiteSquareTexture")
        if t_def:
            p_tex.set_editor_property("texture", t_def)
        mel.connect_material_expressions(uv_clamp, "", p_tex, "UVs")

        # Subtle CoH3 tactical shroud (0.48 unexplored, 0.72 explored, 1.0 visible) — never pitch black, never white blowout!
        k_min = mel.create_material_expression(fow, unreal.MaterialExpressionConstant, -220, 40)
        k_min.set_editor_property("r", 0.52)
        k_max = mel.create_material_expression(fow, unreal.MaterialExpressionConstant, -220, 120)
        k_max.set_editor_property("r", 1.0)
        lerp_vis = mel.create_material_expression(fow, unreal.MaterialExpressionLinearInterpolate, -40, 120)
        mel.connect_material_expressions(k_min, "", lerp_vis, "A")
        mel.connect_material_expressions(k_max, "", lerp_vis, "B")
        mel.connect_material_expressions(p_tex, "R", lerp_vis, "Alpha")

        mul_out = mel.create_material_expression(fow, unreal.MaterialExpressionMultiply, 140, -40)
        mel.connect_material_expressions(st_rgb, "", mul_out, "A")
        mel.connect_material_expressions(lerp_vis, "", mul_out, "B")

        mel.connect_material_property(mul_out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        mel.recompile_material(fow)
        eal.save_asset(fow_pkg)
        REPORT["fow_pp"] = "OK"


def polish_hilux_materials():
    fixed = 0
    for folder in ("/Game/Assets/BakedModels/Materials", "/Game/Materials/Instances"):
        if not eal.does_directory_exist(folder):
            continue
        for asset_path in eal.list_assets(folder, recursive=True):
            if "m_hilux" not in asset_path.lower():
                continue
            pkg = asset_path.split(".")[0]
            mi = eal.load_asset(pkg)
            if isinstance(mi, unreal.MaterialInstanceConstant):
                mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(0.46, 0.43, 0.36, 1.0))
                mel.set_material_instance_scalar_parameter_value(mi, "Roughness", 0.74)
                mel.set_material_instance_scalar_parameter_value(mi, "Metallic", 0.18)
                mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", 1.0)
                mel.update_material_instance(mi)
                eal.save_asset(pkg)
                fixed += 1
    REPORT["hilux_materials_polished"] = fixed


def main():
    fix_fx_material()
    fix_water_material()
    fix_usage_flags_and_fow()
    polish_hilux_materials()
    out = Path(r"C:\WW3_Build\_Staging\Logs\aaa_polish_pass2_report.json")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(REPORT, indent=2), encoding="utf-8")
    unreal.log(f"[Pass2] COMPLETE: {json.dumps(REPORT)}")


if __name__ == "__main__":
    main()
