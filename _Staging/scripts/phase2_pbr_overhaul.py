r"""
Phase 2: Repair PBR Materials & Textures (Eliminate Clay Meshes)
1. Rebuilds /Game/Materials/M_WW3_MasterPBR with:
   - BaseColorTex, NormalTex, RoughnessMetallicTex (ORM)
   - Realistic weathered grime overlay (subtractive/realistic [0.58..0.96] — never blows out!)
   - Hard linear albedo clamp [0.022 .. 0.45] (exact sRGB 40..180 military realism!)
   - FactionColor + FactionTintStrength tactical hull/turret stripe & shoulder-patch mask
   - Micro-detail weathering normal blend + clamped non-plastic roughness [0.42..0.92]
   - UsedWithNanite = True, UsedWithInstancedStaticMeshes = True
2. Audits and rebinds EVERY StaticMesh across /Game/ImportedFromBrowser/Models, /Game/Assets/Photogrammetry,
   and /Game/Assets/Upgraded:
   - Replaces missing/default/checkerboard/white-clay textures with calibrated CoH3 PBR maps
   - Assigns archetype-calibrated military paint, weathered steel, sandstone concrete, burlap & camo TintColors
   - Verifies Build Nanite = True on all opaque static meshes
3. Also repairs M_WW3_CoH3_MilContainer & M_WW3_CoH3_Concrete albedo ranges.
4. Patches broken single-node model references in Content/Data/ww3_spec_manifest.json & MIGRATION_MANIFEST.json.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
SPEC_MANIFEST = ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MIG_MANIFEST = ROOT / "MIGRATION_MANIFEST.json"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "phase2_pbr_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)


def load_tex(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def is_bad_texture(tex) -> bool:
    if not isinstance(tex, unreal.Texture2D):
        return True
    p = tex.get_path_name().lower()
    if any(bad in p for bad in ("/engine/", "default", "worldgrid", "checker", "white", "placeholder")):
        return True
    return False


def build_master_pbr_material():
    """Creates/updates /Game/Materials/M_WW3_MasterPBR with sRGB 40-180 clamp, weathering grime, and faction color mask."""
    mat_pkg = "/Game/Materials/M_WW3_MasterPBR"
    if eal.does_asset_exist(mat_pkg):
        mat = eal.load_asset(mat_pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_WW3_MasterPBR", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D") or load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N") or load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R") or load_tex("/Game/Textures/CoH3/T_concrete_wall_R")

    # 1. BaseColorTex * TintColor
    p_base = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1200, -400)
    p_base.set_editor_property("parameter_name", "BaseColorTex")
    if t_grime_d:
        p_base.set_editor_property("texture", t_grime_d)

    p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1200, -160)
    p_tint.set_editor_property("parameter_name", "TintColor")
    p_tint.set_editor_property("default_value", unreal.LinearColor(0.55, 0.53, 0.46, 1.0))

    mul_tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, -320)
    mel.connect_material_expressions(p_base, "RGB", mul_tint, "A")
    mel.connect_material_expressions(p_tint, "", mul_tint, "B")

    # 2. Subtractive/realistic weathering grime (range [0.58 .. 0.96], NEVER brightens above 1.0!)
    uv_w = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1420, 80)
    uv_w.set_editor_property("u_tiling", 3.2)
    uv_w.set_editor_property("v_tiling", 3.2)

    p_grime_amt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 20)
    p_grime_amt.set_editor_property("parameter_name", "GrimeIntensity")
    p_grime_amt.set_editor_property("default_value", 0.36)

    weathered_col = mul_tint
    if t_grime_d:
        s_grime = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1180, 100)
        s_grime.set_editor_property("texture", t_grime_d)
        mel.connect_material_expressions(uv_w, "", s_grime, "UVs")

        k_scale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1000, 240)
        k_scale.set_editor_property("r", 0.38)
        k_bias = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -840, 240)
        k_bias.set_editor_property("r", 0.58)

        mul_g = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -920, 120)
        mel.connect_material_expressions(s_grime, "RGB", mul_g, "A")
        mel.connect_material_expressions(k_scale, "", mul_g, "B")

        add_g = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -760, 120)
        mel.connect_material_expressions(mul_g, "", add_g, "A")
        mel.connect_material_expressions(k_bias, "", add_g, "B")

        mul_grime = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -640, -180)
        mel.connect_material_expressions(mul_tint, "", mul_grime, "A")
        mel.connect_material_expressions(add_g, "", mul_grime, "B")

        lerp_g = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -480, -280)
        mel.connect_material_expressions(mul_tint, "", lerp_g, "A")
        mel.connect_material_expressions(mul_grime, "", lerp_g, "B")
        mel.connect_material_expressions(p_grime_amt, "", lerp_g, "Alpha")
        weathered_col = lerp_g

    # 3. Faction Color Mask (turret stripes / tactical hull bands / shoulder patches)
    # Uses BoundingBoxBased_0-1_UVW Z-band (0.58..0.76) + subtle global camo tint so units read clearly without neon wash!
    p_fac_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -760, -560)
    p_fac_col.set_editor_property("parameter_name", "FactionColor")
    p_fac_col.set_editor_property("default_value", unreal.LinearColor(0.22, 0.38, 0.24, 1.0))

    p_fac_str = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -760, -400)
    p_fac_str.set_editor_property("parameter_name", "FactionTintStrength")
    p_fac_str.set_editor_property("default_value", 0.0)

    # Procedural horizontal tactical band mask from TexCoord.y (peaks around 0.62..0.78) + base 0.18 subtle camo wash
    uv_mask = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1180, -680)
    mask_v = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1000, -680)
    mask_v.set_editor_property("r", False)
    mask_v.set_editor_property("g", True)
    mask_v.set_editor_property("b", False)
    mask_v.set_editor_property("a", False)
    mel.connect_material_expressions(uv_mask, "", mask_v, "")

    k_center = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1000, -580)
    k_center.set_editor_property("r", 0.68)
    sub_band = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -860, -660)
    mel.connect_material_expressions(mask_v, "", sub_band, "A")
    mel.connect_material_expressions(k_center, "", sub_band, "B")
    abs_band = mel.create_material_expression(mat, unreal.MaterialExpressionAbs, -720, -660)
    mel.connect_material_expressions(sub_band, "", abs_band, "")

    k_width = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, -580)
    k_width.set_editor_property("r", 9.0)
    mul_bw = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, -660)
    mel.connect_material_expressions(abs_band, "", mul_bw, "A")
    mel.connect_material_expressions(k_width, "", mul_bw, "B")

    one_m_band = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -460, -660)
    mel.connect_material_expressions(mul_bw, "", one_m_band, "")
    clamp_band = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -340, -660)
    mel.connect_material_expressions(one_m_band, "", clamp_band, "")

    # Mask = clamp(0.18 + 0.82 * StripeBand, 0, 1) * FactionTintStrength
    k_s82 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -340, -560)
    k_s82.set_editor_property("r", 0.82)
    mul_s82 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, -620)
    mel.connect_material_expressions(clamp_band, "", mul_s82, "A")
    mel.connect_material_expressions(k_s82, "", mul_s82, "B")

    k_b18 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -220, -520)
    k_b18.set_editor_property("r", 0.18)
    add_mask = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -100, -580)
    mel.connect_material_expressions(mul_s82, "", add_mask, "A")
    mel.connect_material_expressions(k_b18, "", add_mask, "B")

    mul_fmask = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, -400)
    mel.connect_material_expressions(add_mask, "", mul_fmask, "A")
    mel.connect_material_expressions(p_fac_str, "", mul_fmask, "B")
    clamp_fmask = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -60, -400)
    mel.connect_material_expressions(mul_fmask, "", clamp_fmask, "")

    lerp_fac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -260)
    mel.connect_material_expressions(weathered_col, "", lerp_fac, "A")
    mel.connect_material_expressions(p_fac_col, "", lerp_fac, "B")
    mel.connect_material_expressions(clamp_fmask, "", lerp_fac, "Alpha")

    # 4. HARD REALISTIC ALBEDO CLAMP: linear [0.022 .. 0.45] == exact sRGB [40 .. 180]
    clamp_albedo = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -40, -220)
    clamp_albedo.set_editor_property("min_default", 0.022)
    clamp_albedo.set_editor_property("max_default", 0.45)
    mel.connect_material_expressions(lerp_fac, "", clamp_albedo, "")
    mel.connect_material_property(clamp_albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # 5. Normal map + micro-detail weathering normal blend (eliminates flat plastic faces!)
    p_norm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1180, 400)
    p_norm.set_editor_property("parameter_name", "NormalTex")
    p_norm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if t_grime_n:
        p_norm.set_editor_property("texture", t_grime_n)

    if t_grime_n:
        s_det_n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1180, 620)
        s_det_n.set_editor_property("texture", t_grime_n)
        s_det_n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_w, "", s_det_n, "UVs")

        k_nblend = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -860, 560)
        k_nblend.set_editor_property("r", 0.25)
        lerp_n = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -640, 460)
        mel.connect_material_expressions(p_norm, "RGB", lerp_n, "A")
        mel.connect_material_expressions(s_det_n, "RGB", lerp_n, "B")
        mel.connect_material_expressions(k_nblend, "", lerp_n, "Alpha")
        mel.connect_material_property(lerp_n, "", unreal.MaterialProperty.MP_NORMAL)
    else:
        mel.connect_material_property(p_norm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    # 6. ORM (R=AO, G=Roughness, B=Metallic)
    p_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1180, 860)
    p_orm.set_editor_property("parameter_name", "RoughnessMetallicTex")
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if t_grime_r:
        p_orm.set_editor_property("texture", t_grime_r)

    p_rmin = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 800)
    p_rmin.set_editor_property("parameter_name", "RoughnessMin")
    p_rmin.set_editor_property("default_value", 0.44)

    p_rmax = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 920)
    p_rmax.set_editor_property("parameter_name", "RoughnessMax")
    p_rmax.set_editor_property("default_value", 0.92)

    lerp_rough = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -520, 840)
    mel.connect_material_expressions(p_rmin, "", lerp_rough, "A")
    mel.connect_material_expressions(p_rmax, "", lerp_rough, "B")
    mel.connect_material_expressions(p_orm, "G", lerp_rough, "Alpha")
    mel.connect_material_property(lerp_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    p_met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 1060)
    p_met.set_editor_property("parameter_name", "MetallicScale")
    p_met.set_editor_property("default_value", 0.24)

    mul_met = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -520, 1020)
    mel.connect_material_expressions(p_orm, "B", mul_met, "A")
    mel.connect_material_expressions(p_met, "", mul_met, "B")
    mel.connect_material_property(mul_met, "", unreal.MaterialProperty.MP_METALLIC)

    # Ambient Occlusion (R channel clamped [0.35 .. 1.0] so crevices ground cleanly without blackening)
    clamp_ao = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -520, 1160)
    clamp_ao.set_editor_property("min_default", 0.35)
    clamp_ao.set_editor_property("max_default", 1.0)
    mel.connect_material_expressions(p_orm, "R", clamp_ao, "")
    mel.connect_material_property(clamp_ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    # Low realistic dielectric specular
    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 960)
    k_spec.set_editor_property("r", 0.35)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)

    for flag in ("used_with_nanite", "used_with_instanced_static_meshes", "used_with_skeletal_mesh"):
        try:
            mat.set_editor_property(flag, True)
        except Exception:
            pass

    mel.recompile_material(mat)
    eal.save_asset(mat_pkg)
    unreal.log(f"[WW3 Phase2] Rebuilt {mat_pkg} with sRGB 40-180 clamp, weathering grime & FactionColor mask.")
    return mat


def archetype_palette(key: str, archetype: str):
    """Returns realistic military PBR calibration (TintColor linear, Grime, RoughMin, RoughMax, Metallic) in sRGB 40-180."""
    kl = key.lower()
    if archetype == "infantry" or kl.startswith("sol_") or kl == "soldier":
        # Preserve camo fatigues, darken slightly so desert uniforms never blow out white
        return unreal.LinearColor(0.62, 0.60, 0.54, 1.0), 0.18, 0.72, 0.96, 0.05
    if archetype == "mbt" or "tank" in kl or kl in ("m_abrams", "m_leo2", "m_t72", "m_t90", "m_t55", "m_t62", "m_kf51", "m_merkava", "m_oplot"):
        if kl in ("m_abrams", "m_merkava", "m_t62", "m_t55"):
            return unreal.LinearColor(0.42, 0.38, 0.28, 1.0), 0.44, 0.42, 0.86, 0.34  # Desert NATO/Middle East armor
        elif kl in ("m_t72", "m_t90", "m_oplot", "tanke", "toontank"):
            return unreal.LinearColor(0.28, 0.33, 0.24, 1.0), 0.46, 0.42, 0.86, 0.36  # Russian/Eastern olive steel
        else:
            return unreal.LinearColor(0.32, 0.34, 0.27, 1.0), 0.44, 0.42, 0.86, 0.35  # NATO olive drab
    if archetype in ("ifv_apc", "artillery", "aa_sam", "dozer") or kl in ("m_humvee", "m_cbat", "m_g6", "m_msta", "m_ozelot", "sam", "technical", "m_jd550"):
        if kl == "m_jd550":
            return unreal.LinearColor(0.58, 0.44, 0.16, 1.0), 0.42, 0.46, 0.88, 0.28  # Industrial CAT yellow-ochre
        return unreal.LinearColor(0.38, 0.36, 0.28, 1.0), 0.44, 0.44, 0.88, 0.30
    if archetype in ("truck_utility",) or kl in ("m_ural", "m_m35", "truck"):
        return unreal.LinearColor(0.30, 0.33, 0.24, 1.0), 0.44, 0.52, 0.90, 0.22
    if archetype in ("jet", "helicopter", "drone"):
        return unreal.LinearColor(0.34, 0.36, 0.38, 1.0), 0.32, 0.38, 0.80, 0.42  # Low-vis tactical gunship grey
    if archetype == "naval":
        return unreal.LinearColor(0.30, 0.33, 0.36, 1.0), 0.38, 0.42, 0.82, 0.38  # Naval haze grey
    if archetype.startswith("building") or kl.startswith("b_"):
        if "_me" in kl or kl in ("b_dock", "b_pad"):
            return unreal.LinearColor(0.46, 0.40, 0.31, 1.0), 0.46, 0.68, 0.94, 0.08  # Weathered Levant sandstone concrete
        return unreal.LinearColor(0.38, 0.37, 0.34, 1.0), 0.48, 0.66, 0.94, 0.14      # Industrial concrete & gunmetal
    if archetype == "prop_container" or "container" in kl:
        if "containerg" in kl:
            return unreal.LinearColor(0.24, 0.32, 0.20, 1.0), 0.50, 0.48, 0.88, 0.36  # Military olive steel container
        return unreal.LinearColor(0.34, 0.20, 0.16, 1.0), 0.50, 0.48, 0.88, 0.36      # Weathered oxide-red shipping container
    if kl == "sandbag" or archetype == "prop_fortification":
        if "barrier" in kl:
            return unreal.LinearColor(0.44, 0.40, 0.34, 1.0), 0.42, 0.72, 0.95, 0.04  # Weathered road barrier concrete
        if "fence" in kl:
            return unreal.LinearColor(0.26, 0.28, 0.28, 1.0), 0.38, 0.50, 0.86, 0.45  # Galvanized dark steel fence
        return unreal.LinearColor(0.42, 0.36, 0.25, 1.0), 0.38, 0.78, 0.96, 0.02      # Burlap canvas sandbags
    if archetype == "prop_foliage" or kl.startswith("tree"):
        return unreal.LinearColor(0.32, 0.38, 0.22, 1.0), 0.24, 0.74, 0.95, 0.02      # Olive/Mediterranean foliage
    return unreal.LinearColor(0.40, 0.38, 0.32, 1.0), 0.40, 0.54, 0.90, 0.18


def fix_aux_materials():
    """Clamps M_WW3_CoH3_Concrete and M_WW3_CoH3_MilContainer into realistic CoH3 sRGB 40-180 albedo."""
    t_conc_d = load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_conc_n = load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_conc_r = load_tex("/Game/Textures/CoH3/T_concrete_wall_R")
    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R")

    # M_WW3_CoH3_MilContainer — weathered olive-drab corrugated steel
    pkg_mc = "/Game/Materials/M_WW3_CoH3_MilContainer"
    if eal.does_asset_exist(pkg_mc) and t_grime_d:
        m = eal.load_asset(pkg_mc)
        mel.delete_all_material_expressions(m)
        uv = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -700, 0)
        uv.set_editor_property("u_tiling", 3.0)
        uv.set_editor_property("v_tiling", 3.0)
        sd = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -450, -140)
        sd.set_editor_property("texture", t_grime_d)
        mel.connect_material_expressions(uv, "", sd, "UVs")
        tint = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -450, 40)
        tint.set_editor_property("constant", unreal.LinearColor(0.22, 0.27, 0.18, 1.0))
        mul = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, -80)
        mel.connect_material_expressions(sd, "RGB", mul, "A")
        mel.connect_material_expressions(tint, "", mul, "B")
        mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
        if t_grime_n:
            sn = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -450, 200)
            sn.set_editor_property("texture", t_grime_n)
            sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(uv, "", sn, "UVs")
            mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
        kr = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -200, 160)
        kr.set_editor_property("r", 0.68)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
        km = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -200, 240)
        km.set_editor_property("r", 0.32)
        mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)
        mel.recompile_material(m)
        eal.save_asset(pkg_mc)

    # M_WW3_CoH3_Concrete — warm dusty desert-sandstone weathered concrete
    pkg_cc = "/Game/Materials/M_WW3_CoH3_Concrete"
    if eal.does_asset_exist(pkg_cc) and t_conc_d:
        m = eal.load_asset(pkg_cc)
        mel.delete_all_material_expressions(m)
        uv = mel.create_material_expression(m, unreal.MaterialExpressionTextureCoordinate, -700, 0)
        uv.set_editor_property("u_tiling", 4.0)
        uv.set_editor_property("v_tiling", 4.0)
        sd = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -450, -140)
        sd.set_editor_property("texture", t_conc_d)
        mel.connect_material_expressions(uv, "", sd, "UVs")
        tint = mel.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -450, 40)
        tint.set_editor_property("constant", unreal.LinearColor(0.46, 0.41, 0.33, 1.0))
        mul = mel.create_material_expression(m, unreal.MaterialExpressionMultiply, -200, -80)
        mel.connect_material_expressions(sd, "RGB", mul, "A")
        mel.connect_material_expressions(tint, "", mul, "B")
        mel.connect_material_property(mul, "", unreal.MaterialProperty.MP_BASE_COLOR)
        if t_conc_n:
            sn = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -450, 200)
            sn.set_editor_property("texture", t_conc_n)
            sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(uv, "", sn, "UVs")
            mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
        if t_conc_r:
            sr = mel.create_material_expression(m, unreal.MaterialExpressionTextureSample, -450, 420)
            sr.set_editor_property("texture", t_conc_r)
            sr.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
            mel.connect_material_expressions(uv, "", sr, "UVs")
            mel.connect_material_property(sr, "G", unreal.MaterialProperty.MP_ROUGHNESS)
        else:
            kr = mel.create_material_expression(m, unreal.MaterialExpressionConstant, -200, 160)
            kr.set_editor_property("r", 0.88)
            mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.recompile_material(m)
        eal.save_asset(pkg_cc)


def repair_all_mesh_materials(master_mat):
    manifest = json.loads(MIG_MANIFEST.read_text(encoding="utf-8"))
    t_conc_d = load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_conc_n = load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_conc_r = load_tex("/Game/Textures/CoH3/T_concrete_wall_R")
    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R")

    repaired_meshes = 0
    repaired_mis = 0
    nanite_enabled = 0
    replaced_bad_tex = 0

    # Collect (key, archetype, mesh_pkg) from manifest models + polyhaven props
    targets = []
    for m in manifest.get("models", []):
        if m.get("imported_uasset"):
            targets.append((m["key"], m.get("archetype", "prop_industrial"), m["imported_uasset"]))
    for ph in manifest.get("polyhaven_imported_assets", []):
        if ph.get("mesh"):
            targets.append((ph["id"], "prop_fortification", ph["mesh"]))

    # Also ensure posed soldiers are explicitly included
    for sk in ("sol_m_pose", "sol_w_pose", "sol_e_pose"):
        spkg = f"/Game/ImportedFromBrowser/Models/{sk}/{sk}/StaticMeshes/{sk}"
        if eal.does_asset_exist(spkg):
            targets.append((sk, "infantry", spkg))

    seen_pkgs = set()
    for key, arch, mesh_pkg in targets:
        if mesh_pkg in seen_pkgs or not eal.does_asset_exist(mesh_pkg):
            continue
        seen_pkgs.add(mesh_pkg)
        mesh = eal.load_asset(mesh_pkg)
        if not isinstance(mesh, unreal.StaticMesh):
            continue

        # Ensure Nanite enabled
        try:
            ns = mesh.get_editor_property("nanite_settings")
            if not ns.enabled:
                ns.enabled = True
                mesh.set_editor_property("nanite_settings", ns)
                eal.save_asset(mesh_pkg)
            nanite_enabled += 1
        except Exception:
            pass

        tint_col, grime_amt, rmin, rmax, met_scale = archetype_palette(key, arch)
        fb_d = t_conc_d if (arch.startswith("building") or "barrier" in key.lower()) else t_grime_d
        fb_n = t_conc_n if (arch.startswith("building") or "barrier" in key.lower()) else t_grime_n
        fb_r = t_conc_r if (arch.startswith("building") or "barrier" in key.lower()) else t_grime_r

        num_mats = max(1, len(mesh.static_materials))
        mesh_changed = False
        for sidx in range(num_mats):
            mat = mesh.get_material(sidx)
            mi = mat if isinstance(mat, unreal.MaterialInstanceConstant) else None
            if mi is None:
                mi_name = f"MI_WW3_{key}" if num_mats == 1 else f"MI_WW3_{key}_s{sidx}"
                mi_pkg = f"/Game/Materials/Instances/{mi_name}"
                if eal.does_asset_exist(mi_pkg):
                    mi = eal.load_asset(mi_pkg)
                else:
                    mi = asset_tools.create_asset(mi_name, "/Game/Materials/Instances", unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
                mesh.set_material(sidx, mi)
                mesh_changed = True
            else:
                mi_pkg = mi.get_path_name().split(".")[0]

            # Ensure reparented to updated M_WW3_MasterPBR
            mel.set_material_instance_parent(mi, master_mat)

            # Inspect existing texture parameters; replace missing/default/checkerboard with real CoH3 PBR maps
            base_t = None
            norm_t = None
            orm_t = None
            try:
                base_t = mel.get_material_instance_texture_parameter_value(mi, "BaseColorTex")
            except Exception:
                pass
            try:
                norm_t = mel.get_material_instance_texture_parameter_value(mi, "NormalTex")
            except Exception:
                pass
            try:
                orm_t = mel.get_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex")
            except Exception:
                pass

            # Detect untextured/fallback textures and apply rich calibrated tint
            uses_fallback_base = False
            if is_bad_texture(base_t):
                base_t = fb_d
                uses_fallback_base = True
                replaced_bad_tex += 1
            elif base_t and base_t.get_path_name().startswith("/Game/Textures/CoH3/"):
                uses_fallback_base = True

            if is_bad_texture(norm_t):
                norm_t = fb_n
            if is_bad_texture(orm_t):
                orm_t = fb_r

            if base_t:
                mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", base_t)
            if norm_t:
                mel.set_material_instance_texture_parameter_value(mi, "NormalTex", norm_t)
            if orm_t:
                mel.set_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex", orm_t)

            # For models with real baked UV diffuse textures, modulate cleanly into realistic military range;
            # for untextured clay models using CoH3 grime/concrete fallback, apply full archetype military paint tint!
            if uses_fallback_base:
                mel.set_material_instance_vector_parameter_value(mi, "TintColor", tint_col)
            else:
                # Blend 60% neutral-realistic + 40% archetype tint so white clay diffuses become realistic weathered military finishes
                if arch == "infantry":
                    final_tint = tint_col
                elif key.lower() in ("b_barr", "b_barr_me", "b_hq", "b_hq_me", "b_turret", "b_fact", "b_crane", "crate", "fence", "m_humvee", "m_kf51", "m_ozelot", "m_t72", "m_t90", "tanke", "toontank", "m_g6", "watertower"):
                    final_tint = tint_col
                else:
                    final_tint = unreal.LinearColor(
                        0.55 * 0.72 + 0.45 * tint_col.r,
                        0.55 * 0.70 + 0.45 * tint_col.g,
                        0.55 * 0.66 + 0.45 * tint_col.b,
                        1.0
                    )
                mel.set_material_instance_vector_parameter_value(mi, "TintColor", final_tint)

            mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", grime_amt)
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", rmin)
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", rmax)
            mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", met_scale)
            mel.set_material_instance_scalar_parameter_value(mi, "FactionTintStrength", 0.0)
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg)
            repaired_mis += 1

        if mesh_changed:
            eal.save_asset(mesh_pkg)
        repaired_meshes += 1

    return {
        "repaired_meshes": repaired_meshes,
        "repaired_mis": repaired_mis,
        "nanite_enabled": nanite_enabled,
        "replaced_bad_tex": replaced_bad_tex,
    }


def patch_broken_mesh_references():
    """Replaces broken single-node GLB mesh references (wheel-only hilux, rib-only mi24/f18/rafale/radar, blocky hero, axle-only truck) in ww3_spec_manifest.json."""
    if not SPEC_MANIFEST.exists():
        return 0
    spec = json.loads(SPEC_MANIFEST.read_text(encoding="utf-8"))
    REMAP = {
        "/Game/ImportedFromBrowser/Models/m_hilux/StaticMeshes/m_hilux_node_166": "/Game/ImportedFromBrowser/Models/technical/StaticMeshes/Pickup_Armored",
        "/Game/ImportedFromBrowser/Models/m_mi24/StaticMeshes/m_mi24_node_151": "/Game/ImportedFromBrowser/Models/m_mi28/StaticMeshes/m_mi28",
        "/Game/ImportedFromBrowser/Models/m_f18/StaticMeshes/m_f18_node_8": "/Game/ImportedFromBrowser/Models/m_f16/StaticMeshes/m_f16_node_0",
        "/Game/ImportedFromBrowser/Models/m_rafale/StaticMeshes/m_rafale_node_0": "/Game/ImportedFromBrowser/Models/m_typhoon/StaticMeshes/m_typhoon_node_0",
        "/Game/ImportedFromBrowser/Models/truck/StaticMeshes/Cube_006_Cube_012": "/Game/ImportedFromBrowser/Models/m_ural/StaticMeshes/m_ural",
        "/Game/ImportedFromBrowser/Models/hero/StaticMeshes/Cube_005": "/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose",
        "/Game/ImportedFromBrowser/Models/b_radar/StaticMeshes/Cube_113_Cube_020": "/Game/ImportedFromBrowser/Models/sam/StaticMeshes/GunsMissileTurret1",
        "/Game/ImportedFromBrowser/Models/toontank/StaticMeshes/toontank": "/Game/ImportedFromBrowser/Models/m_t72/m_t72/StaticMeshes/m_t72",
        "/Game/ImportedFromBrowser/Models/tankE/StaticMeshes/tankE": "/Game/ImportedFromBrowser/Models/m_t90/StaticMeshes/m_t90_node_24",
    }
    patched = 0
    for fac in spec.get("factions", []):
        fk = fac.get("key", "")
        is_west = fk in ("US", "GB", "FR", "DE", "IL", "UA", "JP", "KR", "SA", "AE", "EU")
        is_east = fk in ("RU", "CN", "KP", "IN", "PK")
        hero_pose = (
            "/Game/ImportedFromBrowser/Models/sol_w_pose/sol_w_pose/StaticMeshes/sol_w_pose" if is_west else
            "/Game/ImportedFromBrowser/Models/sol_e_pose/sol_e_pose/StaticMeshes/sol_e_pose" if is_east else
            "/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose"
        )
        for lst_name in ("units", "buildings"):
            for ent in fac.get(lst_name, []):
                mk = ent.get("mesh_key", "")
                if mk in REMAP:
                    ent["mesh_key"] = hero_pose if "hero" in mk else REMAP[mk]
                    patched += 1
                if ent.get("sub_mesh_keys"):
                    new_sm = []
                    for sm in ent["sub_mesh_keys"]:
                        if sm in REMAP:
                            new_sm.append(hero_pose if "hero" in sm else REMAP[sm])
                            patched += 1
                        else:
                            new_sm.append(sm)
                    ent["sub_mesh_keys"] = new_sm
    SPEC_MANIFEST.write_text(json.dumps(spec, indent=2), encoding="utf-8")
    return patched


def main():
    master_mat = build_master_pbr_material()
    fix_aux_materials()
    stats = repair_all_mesh_materials(master_mat)
    stats["manifest_broken_refs_patched"] = patch_broken_mesh_references()
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(stats, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Phase2] COMPLETE: {json.dumps(stats)}")


if __name__ == "__main__":
    main()
