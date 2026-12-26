r"""
WW3 UE 5.8 Comprehensive AAA World, Material, Texture & Map Overhaul
Executes headlessly via UnrealEditor-Cmd.exe:
  1. Imports newly generated photorealistic bridge deck, foliage leaf, and bark PBR textures.
  2. Fixes M_WW3_CoH3_MilContainer (used_with_nanite = True).
  3. Overhauls M_WW3_CoH3_Water (Translucent TLM_Surface, DepthFade turquoise->navy gradient,
     smooth shoreline alpha feathering, procedural animated shoreline wave foam, 3-scale world-aligned normals).
  4. Overhauls M_WW3_CoH3_Terrain (Safe branchless VertexColor guard, steep-slope rock cliff strata,
     macro world-space tonal variation, preserves GroundTint/SecondaryTint/SnowBlend).
  5. Overhauls M_WW3_CoH3_Concrete (world-aligned UVs, zero stretching) & M_WW3_BridgeDeck (photorealistic deck).
  6. Overhauls M_WW3_LampGlobe (subtle daytime glass fixture, zero blinding white lollipops).
  7. Polishes BakedModel MaterialInstances (m_subm, m_sube, tent, m_humvee, m_jd550, b_radar, m_t72,
     watertower, sandbag, b_barr_me white ground skirt) + builds M_WW3_Foliage & M_WW3_Bark for tree1..4.
  8. Overhauls WW3_Main.umap (deletes shore foam strips, bridge lollipop globes, railroad tracks;
     upgrades bridge posts to hooded military bollard lamps + photogrammetry barriers; repositions bridge sandbags;
     swaps barrel/fence to photogrammetry; scatters coastal boulders; optimizes SkyLight & PPV AO).
  9. Overhauls L_MainMenu.umap (cleans duplicate lights/captures/planes, replaces ground with sculpted
     SM_WW3_StraitsOfThunder_Terrain overlooking shimmering WW3_Menu_WaterPlane, removes stretched road,
     swaps all legacy clay props to BakedModels + Photogrammetry staging with zero clipping).
"""
import json
import math
import random
import sys
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
PBR_DIR = ROOT / "_Staging" / "Downloads" / "PBRTextures"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "aaa_overhaul_report.json"

sys.path.insert(0, str(ROOT / "_Staging" / "scripts"))
from phase3_build_terrain_mesh import sample_terrain, strait_center_x

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def load_asset_safe(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def get_or_create_material(name: str, folder: str = "/Game/Materials"):
    pkg = f"{folder}/{name}"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    return mat, pkg


def get_or_create_mi(name: str, parent_mat, folder: str = "/Game/Materials/Instances"):
    pkg = f"{folder}/{name}"
    if eal.does_asset_exist(pkg):
        mi = eal.load_asset(pkg)
    else:
        mi = asset_tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent_mat)
    return mi, pkg


def set_nanite_usage(mat):
    try:
        mat.set_editor_property("used_with_nanite", True)
    except Exception as e:
        unreal.log_warning(f"[Overhaul] used_with_nanite warning on {mat.get_name()}: {e}")


# ------------------------------------------------------------------------------
# STEP 0: Import New PBR Textures
# ------------------------------------------------------------------------------
def import_new_textures():
    tex_dest = "/Game/Textures/CoH3"
    files = [
        "T_ww3_bridge_deck_D.png",
        "T_ww3_bridge_deck_R.png",
        "T_ww3_foliage_leaf_D.png",
        "T_ww3_foliage_leaf_N.png",
        "T_ww3_bark_D.png",
        "T_ww3_bark_N.png",
    ]
    tasks = []
    imported = []
    for fn in files:
        p = PBR_DIR / fn
        if not p.exists():
            unreal.log_warning(f"[Overhaul] Missing generated PNG: {p}")
            continue
        t = unreal.AssetImportTask()
        t.filename = str(p)
        t.destination_path = tex_dest
        t.destination_name = p.stem
        t.replace_existing = True
        t.automated = True
        t.save = True
        tasks.append(t)
        imported.append(p.stem)
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    # Set proper normal/mask compression flags
    for name, comp in [
        ("T_ww3_foliage_leaf_N", unreal.TextureCompressionSettings.TC_NORMALMAP),
        ("T_ww3_bark_N", unreal.TextureCompressionSettings.TC_NORMALMAP),
        ("T_ww3_bridge_deck_R", unreal.TextureCompressionSettings.TC_MASKS),
    ]:
        pkg = f"{tex_dest}/{name}"
        tex = load_asset_safe(pkg)
        if isinstance(tex, unreal.Texture2D):
            tex.set_editor_property("compression_settings", comp)
            tex.set_editor_property("srgb", False)
            eal.save_asset(pkg)

    unreal.log(f"[Overhaul] Imported {len(imported)} textures: {imported}")
    return imported


# ------------------------------------------------------------------------------
# STEP 1: Fix M_WW3_CoH3_MilContainer Nanite Usage
# ------------------------------------------------------------------------------
def fix_mil_container_nanite():
    pkg = "/Game/Materials/M_WW3_CoH3_MilContainer"
    mat = load_asset_safe(pkg)
    if not mat:
        return False
    set_nanite_usage(mat)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    val = mat.get_editor_property("used_with_nanite")
    unreal.log(f"[Overhaul] M_WW3_CoH3_MilContainer used_with_nanite = {val}")
    return bool(val)


# ------------------------------------------------------------------------------
# STEP 2: Overhaul M_WW3_CoH3_Water (Translucent + DepthFade + Shore Foam + 3-Scale World Normals)
# ------------------------------------------------------------------------------
def build_aaa_water_material():
    mat, pkg = get_or_create_material("M_WW3_CoH3_Water")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    for prop_name in ("translucency_lighting_mode",):
        try:
            mat.set_editor_property(prop_name, unreal.TranslucencyLightingMode.TLM_SURFACE)
        except Exception as e:
            unreal.log_warning(f"[Overhaul] TLM_SURFACE warning: {e}")

    t_wn = load_asset_safe("/Game/Textures/CoH3/T_ww3_water_normal") or load_asset_safe("/Game/Textures/CoH3/T_desert_sand_N")

    # Keep exact ShallowColor & DeepColor parameters for C++ ApplyMapThemeTint!
    p_shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1100, -520)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.08, 0.34, 0.36, 1.0))

    p_deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1100, -320)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.015, 0.075, 0.14, 1.0))

    # Depth-based shallow-to-deep color gradient (FadeDistance = 260 cm)
    df_col = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -1100, -100)
    df_col.set_editor_property("fade_distance_default", 260.0)
    df_col.set_editor_property("opacity_default", 1.0)

    lerp_depth = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -780, -380)
    mel.connect_material_expressions(p_shallow, "", lerp_depth, "A")
    mel.connect_material_expressions(p_deep, "", lerp_depth, "B")
    mel.connect_material_expressions(df_col, "", lerp_depth, "Alpha")

    # Subtle grazing sky tint via Fresnel
    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -960, -200)
    fres.set_editor_property("exponent", 4.0)
    k_fres_s = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, -110)
    k_fres_s.set_editor_property("r", 0.28)
    mul_fres = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -780, -180)
    mel.connect_material_expressions(fres, "", mul_fres, "A")
    mel.connect_material_expressions(k_fres_s, "", mul_fres, "B")

    c_sky_tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -780, -540)
    c_sky_tint.set_editor_property("constant", unreal.LinearColor(0.16, 0.30, 0.38, 1.0))

    lerp_fres = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -560, -360)
    mel.connect_material_expressions(lerp_depth, "", lerp_fres, "A")
    mel.connect_material_expressions(c_sky_tint, "", lerp_fres, "B")
    mel.connect_material_expressions(mul_fres, "", lerp_fres, "Alpha")

    # WorldPosition XY for procedural wave foam & 3-scale normals
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1850, 260)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1620, 260)
    wp_xy.set_editor_property("r", True)
    wp_xy.set_editor_property("g", True)
    wp_xy.set_editor_property("b", False)
    wp_xy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_xy, "")

    wp_x = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1620, 40)
    wp_x.set_editor_property("r", True)
    wp_x.set_editor_property("g", False)
    wp_x.set_editor_property("b", False)
    wp_x.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_x, "")

    wp_y = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1620, 120)
    wp_y.set_editor_property("r", False)
    wp_y.set_editor_property("g", True)
    wp_y.set_editor_property("b", False)
    wp_y.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_y, "")

    tm = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -1620, -60)

    # Procedural animated shoreline foam band: (1 - DepthFade(90)) * multi-frequency world ripples
    df_foam = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -1100, 60)
    df_foam.set_editor_property("fade_distance_default", 90.0)
    df_foam.set_editor_property("opacity_default", 1.0)
    inv_foam = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -900, 60)
    mel.connect_material_expressions(df_foam, "", inv_foam, "")

    # Ripple wave 1: sin((x*0.015 + y*0.011) + time*0.42)
    k_wx1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1500, -140)
    k_wx1.set_editor_property("r", 0.0085)
    m_wx1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1350, -20)
    mel.connect_material_expressions(wp_x, "", m_wx1, "A")
    mel.connect_material_expressions(k_wx1, "", m_wx1, "B")

    k_wy1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1500, 180)
    k_wy1.set_editor_property("r", 0.0065)
    m_wy1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1350, 100)
    mel.connect_material_expressions(wp_y, "", m_wy1, "A")
    mel.connect_material_expressions(k_wy1, "", m_wy1, "B")

    add_w1 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1200, 40)
    mel.connect_material_expressions(m_wx1, "", add_w1, "A")
    mel.connect_material_expressions(m_wy1, "", add_w1, "B")

    k_ts1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1420, -100)
    k_ts1.set_editor_property("r", 0.28)
    m_ts1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -80)
    mel.connect_material_expressions(tm, "", m_ts1, "A")
    mel.connect_material_expressions(k_ts1, "", m_ts1, "B")

    add_wt1 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1080, -20)
    mel.connect_material_expressions(add_w1, "", add_wt1, "A")
    mel.connect_material_expressions(m_ts1, "", add_wt1, "B")

    sin1 = mel.create_material_expression(mat, unreal.MaterialExpressionSine, -940, -20)
    mel.connect_material_expressions(add_wt1, "", sin1, "")

    # World noise breakup for organic seafoam lace
    f_noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1080, 170)
    f_noise.set_editor_property("scale", 0.0042)
    f_noise.set_editor_property("levels", 3)
    f_noise.set_editor_property("output_min", 0.25)
    f_noise.set_editor_property("output_max", 1.0)

    # Combine ripple wave (0.65 + 0.35*sin1) * noise * shore_band
    k_35 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -940, -90)
    k_35.set_editor_property("r", 0.35)
    m_s1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -820, -40)
    mel.connect_material_expressions(sin1, "", m_s1, "A")
    mel.connect_material_expressions(k_35, "", m_s1, "B")

    k_65 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -820, -110)
    k_65.set_editor_property("r", 0.65)
    a_s1 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -700, -40)
    mel.connect_material_expressions(m_s1, "", a_s1, "A")
    mel.connect_material_expressions(k_65, "", a_s1, "B")

    m_fn = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, 40)
    mel.connect_material_expressions(a_s1, "", m_fn, "A")
    mel.connect_material_expressions(f_noise, "", m_fn, "B")

    m_foam_raw = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, 40)
    mel.connect_material_expressions(inv_foam, "", m_foam_raw, "A")
    mel.connect_material_expressions(m_fn, "", m_foam_raw, "B")

    # Soft threshold so foam forms delicate broken coastal bands
    k_fsub = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -460, 140)
    k_fsub.set_editor_property("r", 0.16)
    sub_f = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -340, 40)
    mel.connect_material_expressions(m_foam_raw, "", sub_f, "A")
    mel.connect_material_expressions(k_fsub, "", sub_f, "B")

    k_fboost = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -340, 140)
    k_fboost.set_editor_property("r", 1.35)
    mul_fb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, 40)
    mel.connect_material_expressions(sub_f, "", mul_fb, "A")
    mel.connect_material_expressions(k_fboost, "", mul_fb, "B")

    foam_alpha = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -100, 40)
    foam_alpha.set_editor_property("min_default", 0.0)
    foam_alpha.set_editor_property("max_default", 0.82)
    mel.connect_material_expressions(mul_fb, "", foam_alpha, "")

    c_foam = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -480)
    c_foam.set_editor_property("constant", unreal.LinearColor(0.86, 0.90, 0.92, 1.0))

    lerp_final_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -60, -320)
    mel.connect_material_expressions(lerp_fres, "", lerp_final_col, "A")
    mel.connect_material_expressions(c_foam, "", lerp_final_col, "B")
    mel.connect_material_expressions(foam_alpha, "", lerp_final_col, "Alpha")
    mel.connect_material_property(lerp_final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Smooth shoreline alpha feathering: DepthFade(55cm) * 0.94 blended with soft foam alpha
    df_op = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -560, 240)
    df_op.set_editor_property("fade_distance_default", 55.0)
    df_op.set_editor_property("opacity_default", 1.0)
    k_op_max = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -560, 340)
    k_op_max.set_editor_property("r", 0.94)
    mul_op = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, 240)
    mel.connect_material_expressions(df_op, "", mul_op, "A")
    mel.connect_material_expressions(k_op_max, "", mul_op, "B")

    # Feather shoreline opacity cleanly from 0.0 at contact edge -> 0.94 in open water
    # (keep outer foam slightly translucent at very edge via df_op_edge)
    df_edge = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, -560, 420)
    df_edge.set_editor_property("fade_distance_default", 14.0)
    df_edge.set_editor_property("opacity_default", 1.0)
    mul_fop = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -220, 320)
    mel.connect_material_expressions(foam_alpha, "", mul_fop, "A")
    mel.connect_material_expressions(df_edge, "", mul_fop, "B")

    max_op = mel.create_material_expression(mat, unreal.MaterialExpressionMax, -80, 240)
    mel.connect_material_expressions(mul_op, "", max_op, "A")
    mel.connect_material_expressions(mul_fop, "", max_op, "B")
    mel.connect_material_property(max_op, "", unreal.MaterialProperty.MP_OPACITY)

    # 3-Scale World-Aligned Non-Harmonic Normals (1/750, 1/1650, 1/3700) — ZERO diagonal tiling!
    if t_wn:
        scales = [
            (1.0 / 750.0,  0.022,  0.013, 480),
            (1.0 / 1650.0, -0.015, 0.019, 700),
            (1.0 / 3700.0, 0.009, -0.014, 920),
        ]
        norm_samples = []
        for inv_s, sx, sy, ypos in scales:
            ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1420, ypos + 60)
            ks.set_editor_property("r", inv_s)
            muv = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1240, ypos)
            mel.connect_material_expressions(wp_xy, "", muv, "A")
            mel.connect_material_expressions(ks, "", muv, "B")

            pan = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -1040, ypos)
            pan.set_editor_property("speed_x", sx)
            pan.set_editor_property("speed_y", sy)
            mel.connect_material_expressions(muv, "", pan, "Coordinate")

            sn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -820, ypos)
            sn.set_editor_property("texture", t_wn)
            sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(pan, "", sn, "UVs")
            norm_samples.append(sn)

        add_n12 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -540, 580)
        mel.connect_material_expressions(norm_samples[0], "RGB", add_n12, "A")
        mel.connect_material_expressions(norm_samples[1], "RGB", add_n12, "B")

        add_n123 = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -360, 680)
        mel.connect_material_expressions(add_n12, "", add_n123, "A")
        mel.connect_material_expressions(norm_samples[2], "RGB", add_n123, "B")

        norm_out = mel.create_material_expression(mat, unreal.MaterialExpressionNormalize, -180, 680)
        mel.connect_material_expressions(add_n123, "", norm_out, "")
        mel.connect_material_property(norm_out, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness: 0.08 on open water -> 0.58 on seafoam; Specular: 0.72
    kr_w = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, -120)
    kr_w.set_editor_property("r", 0.08)
    kr_f = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, -40)
    kr_f.set_editor_property("r", 0.58)
    lerp_rw = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -120, -120)
    mel.connect_material_expressions(kr_w, "", lerp_rw, "A")
    mel.connect_material_expressions(kr_f, "", lerp_rw, "B")
    mel.connect_material_expressions(foam_alpha, "", lerp_rw, "Alpha")
    mel.connect_material_property(lerp_rw, "", unreal.MaterialProperty.MP_ROUGHNESS)

    ks_w = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -120, 120)
    ks_w.set_editor_property("r", 0.72)
    mel.connect_material_property(ks_w, "", unreal.MaterialProperty.MP_SPECULAR)

    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log("[Overhaul] Built AAA translucent DepthFade M_WW3_CoH3_Water with procedural shore foam & 3-scale world normals.")
    return mat


# ------------------------------------------------------------------------------
# STEP 3: Overhaul M_WW3_CoH3_Terrain (Safe VertexColor + Slope Rock Cliffs + Macro World Variation)
# ------------------------------------------------------------------------------
def build_aaa_terrain_material():
    mat, pkg = get_or_create_material("M_WW3_CoH3_Terrain")

    t_sand_d = load_asset_safe("/Game/Textures/CoH3/T_desert_sand_D")
    t_sand_n = load_asset_safe("/Game/Textures/CoH3/T_desert_sand_N")
    t_earth_d = load_asset_safe("/Game/Textures/CoH3/T_dry_earth_D")
    t_earth_n = load_asset_safe("/Game/Textures/CoH3/T_dry_earth_N")
    t_asph_d = load_asset_safe("/Game/Textures/CoH3/T_asphalt_road_D")
    t_asph_n = load_asset_safe("/Game/Textures/CoH3/T_asphalt_road_N")
    t_rub_d = load_asset_safe("/Game/Textures/CoH3/T_ww3_rubble_D") or t_earth_d
    t_rub_n = load_asset_safe("/Game/Textures/CoH3/T_ww3_rubble_N") or t_earth_n
    t_cliff_d = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_D") or t_rub_d
    t_cliff_n = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_N") or t_rub_n

    # WorldPosition-driven UVs so terrain NEVER depends on plane stretch and macro variation is seamless!
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -2100, -100)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1860, -180)
    wp_xy.set_editor_property("r", True)
    wp_xy.set_editor_property("g", True)
    wp_xy.set_editor_property("b", False)
    wp_xy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_xy, "")

    wp_x = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1860, 420)
    wp_x.set_editor_property("r", True)
    wp_x.set_editor_property("g", False)
    wp_x.set_editor_property("b", False)
    wp_x.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_x, "")

    wp_y = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1860, 500)
    wp_y.set_editor_property("r", False)
    wp_y.set_editor_property("g", True)
    wp_y.set_editor_property("b", False)
    wp_y.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_y, "")

    wp_z = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1860, 580)
    wp_z.set_editor_property("r", False)
    wp_z.set_editor_property("g", False)
    wp_z.set_editor_property("b", True)
    wp_z.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_z, "")

    def make_wp_uv(scale_val, x, y):
        k = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, x - 160, y + 60)
        k.set_editor_property("r", scale_val)
        m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, x, y)
        mel.connect_material_expressions(wp_xy, "", m, "A")
        mel.connect_material_expressions(k, "", m, "B")
        return m

    uv_micro = make_wp_uv(1.0 / 680.0, -1620, -360)
    uv_macro = make_wp_uv(1.0 / 14000.0, -1620, -160)
    uv_road = make_wp_uv(1.0 / 520.0, -1620, 40)

    # Triplanar-style cliff UV: U = (X + Y) / 460, V = Z / 280 -> crisp layered rock strata on steep slopes!
    add_xy = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -1680, 450)
    mel.connect_material_expressions(wp_x, "", add_xy, "A")
    mel.connect_material_expressions(wp_y, "", add_xy, "B")
    k_cu = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1680, 530)
    k_cu.set_editor_property("r", 1.0 / 460.0)
    m_cu = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1520, 450)
    mel.connect_material_expressions(add_xy, "", m_cu, "A")
    mel.connect_material_expressions(k_cu, "", m_cu, "B")

    k_cv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1680, 650)
    k_cv.set_editor_property("r", 1.0 / 280.0)
    m_cv = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1520, 580)
    mel.connect_material_expressions(wp_z, "", m_cv, "A")
    mel.connect_material_expressions(k_cv, "", m_cv, "B")

    uv_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -1380, 500)
    mel.connect_material_expressions(m_cu, "", uv_cliff, "A")
    mel.connect_material_expressions(m_cv, "", uv_cliff, "B")

    # Branchless VertexColor safety mask: if R*G*B > 0.95 (uncolored white mesh!), mask splats to 0.0!
    vcol = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1860, 820)
    m_rg = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1660, 820)
    mel.connect_material_expressions(vcol, "R", m_rg, "A")
    mel.connect_material_expressions(vcol, "G", m_rg, "B")
    m_rgb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1520, 820)
    mel.connect_material_expressions(m_rg, "", m_rgb, "A")
    mel.connect_material_expressions(vcol, "B", m_rgb, "B")

    k_95 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1520, 920)
    k_95.set_editor_property("r", 0.95)
    sub_v = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -1380, 820)
    mel.connect_material_expressions(k_95, "", sub_v, "A")
    mel.connect_material_expressions(m_rgb, "", sub_v, "B")
    k_20 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1380, 920)
    k_20.set_editor_property("r", 20.0)
    mul_v = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1240, 820)
    mel.connect_material_expressions(sub_v, "", mul_v, "A")
    mel.connect_material_expressions(k_20, "", mul_v, "B")
    vc_valid = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -1100, 820)
    mel.connect_material_expressions(mul_v, "", vc_valid, "")

    def safe_vc(ch_name, ypos):
        m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, ypos)
        mel.connect_material_expressions(vcol, ch_name, m, "A")
        mel.connect_material_expressions(vc_valid, "", m, "B")
        return m

    vc_r = safe_vc("R", 720)
    vc_g = safe_vc("G", 820)
    vc_b = safe_vc("B", 920)
    vc_a = safe_vc("A", 1020)

    # Macro world-space noise breakup
    noise_mac = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1360, 240)
    noise_mac.set_editor_property("scale", 0.00024)
    noise_mac.set_editor_property("levels", 4)
    noise_mac.set_editor_property("output_min", 0.0)
    noise_mac.set_editor_property("output_max", 1.0)

    def sample_2d(tex, uv_expr, x, y, normal=False):
        n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        if tex:
            n.set_editor_property("texture", tex)
        if normal:
            n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_expr, "", n, "UVs")
        return n

    s_sand = sample_2d(t_sand_d, uv_micro, -1260, -520)
    s_earth = sample_2d(t_earth_d, uv_micro, -1260, -300)
    s_macro = sample_2d(t_earth_d, uv_macro, -1260, -80)
    s_asph = sample_2d(t_asph_d, uv_road, -1260, 140)
    s_rub = sample_2d(t_rub_d, uv_micro, -1260, 360)
    s_cliff = sample_2d(t_cliff_d, uv_cliff, -1260, 560)

    # Dynamic biome parameters (MUST keep exact names for C++ ApplyMapThemeTint!)
    p_ground_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1020, -680)
    p_ground_tint.set_editor_property("parameter_name", "GroundTint")
    p_ground_tint.set_editor_property("default_value", unreal.LinearColor(0.56, 0.49, 0.37, 1.0))

    p_sec_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1020, -480)
    p_sec_tint.set_editor_property("parameter_name", "SecondaryTint")
    p_sec_tint.set_editor_property("default_value", unreal.LinearColor(0.42, 0.36, 0.27, 1.0))

    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -460, -600)
    p_snow.set_editor_property("parameter_name", "SnowBlend")
    p_snow.set_editor_property("default_value", 0.0)

    mul_sand = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, -500)
    mel.connect_material_expressions(s_sand, "RGB", mul_sand, "A")
    mel.connect_material_expressions(p_ground_tint, "", mul_sand, "B")

    mul_earth = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -940, -280)
    mel.connect_material_expressions(s_earth, "RGB", mul_earth, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_earth, "B")

    # Blend Sand <-> Earth via safe VertexColor.R + macro noise
    add_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -940, 20)
    mel.connect_material_expressions(vc_r, "", add_dirt, "A")
    mel.connect_material_expressions(noise_mac, "", add_dirt, "B")
    k_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -940, 120)
    k_half.set_editor_property("r", 0.54)
    mul_da = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -780, 40)
    mel.connect_material_expressions(add_dirt, "", mul_da, "A")
    mel.connect_material_expressions(k_half, "", mul_da, "B")
    clamp_da = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -660, 40)
    mel.connect_material_expressions(mul_da, "", clamp_da, "")

    lerp_sd = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -720, -380)
    mel.connect_material_expressions(mul_sand, "", lerp_sd, "A")
    mel.connect_material_expressions(mul_earth, "", lerp_sd, "B")
    mel.connect_material_expressions(clamp_da, "", lerp_sd, "Alpha")

    # Macro world-aligned tonal variation (140m scale patches!)
    k_mstr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, -160)
    k_mstr.set_editor_property("r", 0.34)
    mul_mac_col = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, -80)
    mel.connect_material_expressions(s_macro, "RGB", mul_mac_col, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_mac_col, "B")

    lerp_mac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -540, -320)
    mel.connect_material_expressions(lerp_sd, "", lerp_mac, "A")
    mel.connect_material_expressions(mul_mac_col, "", lerp_mac, "B")
    mel.connect_material_expressions(k_mstr, "", lerp_mac, "Alpha")

    # Rubble layer (safe VertexColor.A)
    lerp_rub = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -380, -240)
    mel.connect_material_expressions(lerp_mac, "", lerp_rub, "A")
    mel.connect_material_expressions(s_rub, "RGB", lerp_rub, "B")
    mel.connect_material_expressions(vc_a, "", lerp_rub, "Alpha")

    # Steep-slope Rocky Cliff blending: 1 - saturate((VertexNormalWS.z - 0.72) * 5.0)
    vn_ws = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1040, 1180)
    vn_z = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -860, 1180)
    vn_z.set_editor_property("r", False)
    vn_z.set_editor_property("g", False)
    vn_z.set_editor_property("b", True)
    vn_z.set_editor_property("a", False)
    mel.connect_material_expressions(vn_ws, "", vn_z, "")

    k_c72 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -860, 1270)
    k_c72.set_editor_property("r", 0.72)
    sub_cz = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -700, 1180)
    mel.connect_material_expressions(vn_z, "", sub_cz, "A")
    mel.connect_material_expressions(k_c72, "", sub_cz, "B")

    k_c5 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -700, 1270)
    k_c5.set_editor_property("r", 5.0)
    mul_cz = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -560, 1180)
    mel.connect_material_expressions(sub_cz, "", mul_cz, "A")
    mel.connect_material_expressions(k_c5, "", mul_cz, "B")

    sat_cz = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -440, 1180)
    mel.connect_material_expressions(mul_cz, "", sat_cz, "")

    cliff_mask = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -300, 1180)
    mel.connect_material_expressions(sat_cz, "", cliff_mask, "")

    c_cliff_tint = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -820, 560)
    c_cliff_tint.set_editor_property("constant", unreal.LinearColor(0.46, 0.41, 0.33, 1.0))
    mul_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 520)
    mel.connect_material_expressions(s_cliff, "RGB", mul_cliff, "A")
    mel.connect_material_expressions(c_cliff_tint, "", mul_cliff, "B")

    lerp_cliff = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -180)
    mel.connect_material_expressions(lerp_rub, "", lerp_cliff, "A")
    mel.connect_material_expressions(mul_cliff, "", lerp_cliff, "B")
    mel.connect_material_expressions(cliff_mask, "", lerp_cliff, "Alpha")

    # Cracked Asphalt Roads (safe VertexColor.G)
    k_asph_d = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, 180)
    k_asph_d.set_editor_property("r", 0.56)
    mul_asph = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -420, 160)
    mel.connect_material_expressions(s_asph, "RGB", mul_asph, "A")
    mel.connect_material_expressions(k_asph_d, "", mul_asph, "B")

    lerp_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -120, -140)
    mel.connect_material_expressions(lerp_cliff, "", lerp_road, "A")
    mel.connect_material_expressions(mul_asph, "", lerp_road, "B")
    mel.connect_material_expressions(vc_g, "", lerp_road, "Alpha")

    # Wet Coastal Shoreline darkening (safe VertexColor.B)
    k_wet_dark = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, 320)
    k_wet_dark.set_editor_property("constant", unreal.LinearColor(0.38, 0.35, 0.30, 1.0))
    mul_wet = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 220)
    mel.connect_material_expressions(lerp_road, "", mul_wet, "A")
    mel.connect_material_expressions(k_wet_dark, "", mul_wet, "B")

    lerp_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 0, -100)
    mel.connect_material_expressions(lerp_road, "", lerp_wet, "A")
    mel.connect_material_expressions(mul_wet, "", lerp_wet, "B")
    mel.connect_material_expressions(vc_b, "", lerp_wet, "Alpha")

    # Optional Snow biome blend
    k_snow_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -180, -480)
    k_snow_col.set_editor_property("constant", unreal.LinearColor(0.38, 0.41, 0.44, 1.0))
    lerp_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 120, -160)
    mel.connect_material_expressions(lerp_wet, "", lerp_snow, "A")
    mel.connect_material_expressions(k_snow_col, "", lerp_snow, "B")
    mel.connect_material_expressions(p_snow, "", lerp_snow, "Alpha")

    # Realistic ground albedo clamp [0.025 .. 0.44]
    clamp_col = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, 260, -160)
    clamp_col.set_editor_property("min_default", 0.025)
    clamp_col.set_editor_property("max_default", 0.44)
    mel.connect_material_expressions(lerp_snow, "", clamp_col, "")
    mel.connect_material_property(clamp_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Multi-layer Normals (Sand + Earth + Rubble + Cliff + Asphalt)
    n_sand = sample_2d(t_sand_n, uv_micro, -1260, 1380, normal=True)
    n_earth = sample_2d(t_earth_n, uv_micro, -1260, 1580, normal=True)
    n_rub = sample_2d(t_rub_n, uv_micro, -1260, 1780, normal=True)
    n_cliff = sample_2d(t_cliff_n, uv_cliff, -1260, 1980, normal=True)
    n_asph = sample_2d(t_asph_n, uv_road, -1260, 2180, normal=True)

    ln1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -720, 1460)
    mel.connect_material_expressions(n_sand, "RGB", ln1, "A")
    mel.connect_material_expressions(n_earth, "RGB", ln1, "B")
    mel.connect_material_expressions(clamp_da, "", ln1, "Alpha")

    ln2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -520, 1580)
    mel.connect_material_expressions(ln1, "", ln2, "A")
    mel.connect_material_expressions(n_rub, "RGB", ln2, "B")
    mel.connect_material_expressions(vc_a, "", ln2, "Alpha")

    ln3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, 1700)
    mel.connect_material_expressions(ln2, "", ln3, "A")
    mel.connect_material_expressions(n_cliff, "RGB", ln3, "B")
    mel.connect_material_expressions(cliff_mask, "", ln3, "Alpha")

    ln4 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -120, 1820)
    mel.connect_material_expressions(ln3, "", ln4, "A")
    mel.connect_material_expressions(n_asph, "RGB", ln4, "B")
    mel.connect_material_expressions(vc_g, "", ln4, "Alpha")
    mel.connect_material_property(ln4, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness: 0.90 dry ground -> 0.30 wet coastal shore (safe vc_b!)
    k_rdry = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 480)
    k_rdry.set_editor_property("r", 0.90)
    k_rwet = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -300, 560)
    k_rwet.set_editor_property("r", 0.30)
    lerp_r = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -80, 500)
    mel.connect_material_expressions(k_rdry, "", lerp_r, "A")
    mel.connect_material_expressions(k_rwet, "", lerp_r, "B")
    mel.connect_material_expressions(vc_b, "", lerp_r, "Alpha")
    mel.connect_material_property(lerp_r, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 100, 520)
    k_spec.set_editor_property("r", 0.22)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)

    set_nanite_usage(mat)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log("[Overhaul] Built AAA M_WW3_CoH3_Terrain (safe VertexColor + steep rock cliffs + macro variation).")
    return mat


# ------------------------------------------------------------------------------
# STEP 4: Overhaul M_WW3_CoH3_Concrete (World-Aligned) & M_WW3_BridgeDeck
# ------------------------------------------------------------------------------
def build_aaa_concrete_and_bridge():
    t_conc_d = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_D")
    t_conc_n = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_N")
    t_conc_r = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_R")

    # 1. M_WW3_CoH3_Concrete — World-aligned UVs (zero stretching on rails/piers/abutments!)
    mat_c, pkg_c = get_or_create_material("M_WW3_CoH3_Concrete")
    wp = mel.create_material_expression(mat_c, unreal.MaterialExpressionWorldPosition, -1450, 0)
    wx = mel.create_material_expression(mat_c, unreal.MaterialExpressionComponentMask, -1220, -100)
    wx.set_editor_property("r", True)
    wx.set_editor_property("g", False)
    wx.set_editor_property("b", False)
    wx.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wx, "")

    wy = mel.create_material_expression(mat_c, unreal.MaterialExpressionComponentMask, -1220, 0)
    wy.set_editor_property("r", False)
    wy.set_editor_property("g", True)
    wy.set_editor_property("b", False)
    wy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wy, "")

    wz = mel.create_material_expression(mat_c, unreal.MaterialExpressionComponentMask, -1220, 100)
    wz.set_editor_property("r", False)
    wz.set_editor_property("g", False)
    wz.set_editor_property("b", True)
    wz.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wz, "")

    add_u = mel.create_material_expression(mat_c, unreal.MaterialExpressionAdd, -1040, -60)
    mel.connect_material_expressions(wx, "", add_u, "A")
    mel.connect_material_expressions(wy, "", add_u, "B")

    k_35 = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant, -1040, 180)
    k_35.set_editor_property("r", 0.35)
    m_wy = mel.create_material_expression(mat_c, unreal.MaterialExpressionMultiply, -920, 60)
    mel.connect_material_expressions(wy, "", m_wy, "A")
    mel.connect_material_expressions(k_35, "", m_wy, "B")

    add_v = mel.create_material_expression(mat_c, unreal.MaterialExpressionAdd, -780, 100)
    mel.connect_material_expressions(wz, "", add_v, "A")
    mel.connect_material_expressions(m_wy, "", add_v, "B")

    app_uv = mel.create_material_expression(mat_c, unreal.MaterialExpressionAppendVector, -640, 20)
    mel.connect_material_expressions(add_u, "", app_uv, "A")
    mel.connect_material_expressions(add_v, "", app_uv, "B")

    k_inv = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant, -640, 140)
    k_inv.set_editor_property("r", 1.0 / 350.0)
    uv_wa = mel.create_material_expression(mat_c, unreal.MaterialExpressionMultiply, -480, 20)
    mel.connect_material_expressions(app_uv, "", uv_wa, "A")
    mel.connect_material_expressions(k_inv, "", uv_wa, "B")

    if t_conc_d:
        sd = mel.create_material_expression(mat_c, unreal.MaterialExpressionTextureSample, -260, -180)
        sd.set_editor_property("texture", t_conc_d)
        mel.connect_material_expressions(uv_wa, "", sd, "UVs")
        c_tint = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant3Vector, -260, -340)
        c_tint.set_editor_property("constant", unreal.LinearColor(0.62, 0.59, 0.54, 1.0))
        mc = mel.create_material_expression(mat_c, unreal.MaterialExpressionMultiply, -40, -180)
        mel.connect_material_expressions(sd, "RGB", mc, "A")
        mel.connect_material_expressions(c_tint, "", mc, "B")
        mel.connect_material_property(mc, "", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_conc_n:
        sn = mel.create_material_expression(mat_c, unreal.MaterialExpressionTextureSample, -260, 60)
        sn.set_editor_property("texture", t_conc_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_wa, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if t_conc_r:
        sr = mel.create_material_expression(mat_c, unreal.MaterialExpressionTextureSample, -260, 280)
        sr.set_editor_property("texture", t_conc_r)
        sr.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        mel.connect_material_expressions(uv_wa, "", sr, "UVs")
        k_rmin = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant, -260, 440)
        k_rmin.set_editor_property("r", 0.76)
        k_rmax = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant, -260, 520)
        k_rmax.set_editor_property("r", 0.94)
        lr = mel.create_material_expression(mat_c, unreal.MaterialExpressionLinearInterpolate, -40, 320)
        mel.connect_material_expressions(k_rmin, "", lr, "A")
        mel.connect_material_expressions(k_rmax, "", lr, "B")
        mel.connect_material_expressions(sr, "R", lr, "Alpha")
        mel.connect_material_property(lr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        kr = mel.create_material_expression(mat_c, unreal.MaterialExpressionConstant, -40, 260)
        kr.set_editor_property("r", 0.86)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    set_nanite_usage(mat_c)
    mel.recompile_material(mat_c)
    eal.save_asset(pkg_c)

    # 2. M_WW3_BridgeDeck — Photorealistic Poly Haven asphalt+concrete deck with worn markings & roughness map
    t_deck_d = load_asset_safe("/Game/Textures/CoH3/T_ww3_bridge_deck_D")
    t_deck_r = load_asset_safe("/Game/Textures/CoH3/T_ww3_bridge_deck_R")
    t_asph_n = load_asset_safe("/Game/Textures/CoH3/T_asphalt_road_N")
    t_asph_r = load_asset_safe("/Game/Textures/CoH3/T_asphalt_road_R")

    mat_bd, pkg_bd = get_or_create_material("M_WW3_BridgeDeck")
    uv_deck = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureCoordinate, -780, -80)
    uv_deck.set_editor_property("u_tiling", 4.0)
    uv_deck.set_editor_property("v_tiling", 1.0)

    uv_fine = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureCoordinate, -780, 180)
    uv_fine.set_editor_property("u_tiling", 16.0)
    uv_fine.set_editor_property("v_tiling", 4.0)

    if t_deck_d:
        sd = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -460, -160)
        sd.set_editor_property("texture", t_deck_d)
        mel.connect_material_expressions(uv_deck, "", sd, "UVs")
        mel.connect_material_property(sd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_asph_n:
        sn = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -460, 140)
        sn.set_editor_property("texture", t_asph_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_fine, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)

    r_tex = t_deck_r or t_asph_r
    if r_tex:
        sr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -460, 380)
        sr.set_editor_property("texture", r_tex)
        sr.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        mel.connect_material_expressions(uv_deck if t_deck_r else uv_fine, "", sr, "UVs")
        k_r0 = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -460, 560)
        k_r0.set_editor_property("r", 0.66)
        k_r1 = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -460, 640)
        k_r1.set_editor_property("r", 0.94)
        lr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionLinearInterpolate, -180, 420)
        mel.connect_material_expressions(k_r0, "", lr, "A")
        mel.connect_material_expressions(k_r1, "", lr, "B")
        mel.connect_material_expressions(sr, "R", lr, "Alpha")
        mel.connect_material_property(lr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        kr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -180, 380)
        kr.set_editor_property("r", 0.84)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_sp = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -180, 520)
    k_sp.set_editor_property("r", 0.25)
    mel.connect_material_property(k_sp, "", unreal.MaterialProperty.MP_SPECULAR)

    set_nanite_usage(mat_bd)
    mel.recompile_material(mat_bd)
    eal.save_asset(pkg_bd)

    unreal.log("[Overhaul] Built world-aligned M_WW3_CoH3_Concrete & photorealistic M_WW3_BridgeDeck.")
    return mat_c, mat_bd


# ------------------------------------------------------------------------------
# STEP 5: Overhaul M_WW3_LampGlobe (Subtle Daytime Fixture, Zero Lollipops!)
# ------------------------------------------------------------------------------
def build_aaa_lamp_globe():
    mat, pkg = get_or_create_material("M_WW3_LampGlobe")
    c_base = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -140)
    c_base.set_editor_property("constant", unreal.LinearColor(0.22, 0.23, 0.24, 1.0))
    mel.connect_material_property(c_base, "", unreal.MaterialProperty.MP_BASE_COLOR)

    c_em = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, 60)
    c_em.set_editor_property("constant", unreal.LinearColor(0.35, 0.28, 0.16, 1.0))
    mel.connect_material_property(c_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 220)
    kr.set_editor_property("r", 0.25)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 300)
    km.set_editor_property("r", 0.15)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    set_nanite_usage(mat)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log("[Overhaul] Built toned-down daytime M_WW3_LampGlobe.")
    return mat


# ------------------------------------------------------------------------------
# STEP 6: Polish BakedModel MaterialInstances & Build Tree Foliage/Bark Materials
# ------------------------------------------------------------------------------
def build_tree_materials_and_assign():
    t_leaf_d = load_asset_safe("/Game/Textures/CoH3/T_ww3_foliage_leaf_D")
    t_leaf_n = load_asset_safe("/Game/Textures/CoH3/T_ww3_foliage_leaf_N")
    t_bark_d = load_asset_safe("/Game/Textures/CoH3/T_ww3_bark_D")
    t_bark_n = load_asset_safe("/Game/Textures/CoH3/T_ww3_bark_N")

    # M_WW3_Foliage (two-sided matte natural leaves)
    mat_fol, pkg_fol = get_or_create_material("M_WW3_Foliage")
    mat_fol.set_editor_property("two_sided", True)
    uv_f = mel.create_material_expression(mat_fol, unreal.MaterialExpressionTextureCoordinate, -760, 0)
    uv_f.set_editor_property("u_tiling", 2.0)
    uv_f.set_editor_property("v_tiling", 2.0)

    p_ltint = mel.create_material_expression(mat_fol, unreal.MaterialExpressionVectorParameter, -460, -280)
    p_ltint.set_editor_property("parameter_name", "LeafTint")
    p_ltint.set_editor_property("default_value", unreal.LinearColor(0.86, 0.94, 0.78, 1.0))

    if t_leaf_d:
        sf = mel.create_material_expression(mat_fol, unreal.MaterialExpressionTextureSample, -480, -80)
        sf.set_editor_property("texture", t_leaf_d)
        mel.connect_material_expressions(uv_f, "", sf, "UVs")
        mf = mel.create_material_expression(mat_fol, unreal.MaterialExpressionMultiply, -180, -140)
        mel.connect_material_expressions(sf, "RGB", mf, "A")
        mel.connect_material_expressions(p_ltint, "", mf, "B")
        mel.connect_material_property(mf, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mel.connect_material_property(p_ltint, "", unreal.MaterialProperty.MP_BASE_COLOR)

    if t_leaf_n:
        sn = mel.create_material_expression(mat_fol, unreal.MaterialExpressionTextureSample, -480, 160)
        sn.set_editor_property("texture", t_leaf_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_f, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)

    kr_f = mel.create_material_expression(mat_fol, unreal.MaterialExpressionConstant, -180, 140)
    kr_f.set_editor_property("r", 0.78)
    mel.connect_material_property(kr_f, "", unreal.MaterialProperty.MP_ROUGHNESS)
    ks_f = mel.create_material_expression(mat_fol, unreal.MaterialExpressionConstant, -180, 220)
    ks_f.set_editor_property("r", 0.22)
    mel.connect_material_property(ks_f, "", unreal.MaterialProperty.MP_SPECULAR)

    set_nanite_usage(mat_fol)
    mel.recompile_material(mat_fol)
    eal.save_asset(pkg_fol)

    # M_WW3_Bark (warm weathered fibrous bark)
    mat_brk, pkg_brk = get_or_create_material("M_WW3_Bark")
    uv_b = mel.create_material_expression(mat_brk, unreal.MaterialExpressionTextureCoordinate, -760, 0)
    uv_b.set_editor_property("u_tiling", 2.0)
    uv_b.set_editor_property("v_tiling", 3.0)

    p_btint = mel.create_material_expression(mat_brk, unreal.MaterialExpressionVectorParameter, -460, -280)
    p_btint.set_editor_property("parameter_name", "BarkTint")
    p_btint.set_editor_property("default_value", unreal.LinearColor(0.95, 0.88, 0.78, 1.0))

    if t_bark_d:
        sb = mel.create_material_expression(mat_brk, unreal.MaterialExpressionTextureSample, -480, -80)
        sb.set_editor_property("texture", t_bark_d)
        mel.connect_material_expressions(uv_b, "", sb, "UVs")
        mb = mel.create_material_expression(mat_brk, unreal.MaterialExpressionMultiply, -180, -140)
        mel.connect_material_expressions(sb, "RGB", mb, "A")
        mel.connect_material_expressions(p_btint, "", mb, "B")
        mel.connect_material_property(mb, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mel.connect_material_property(p_btint, "", unreal.MaterialProperty.MP_BASE_COLOR)

    if t_bark_n:
        sbn = mel.create_material_expression(mat_brk, unreal.MaterialExpressionTextureSample, -480, 160)
        sbn.set_editor_property("texture", t_bark_n)
        sbn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_b, "", sbn, "UVs")
        mel.connect_material_property(sbn, "RGB", unreal.MaterialProperty.MP_NORMAL)

    kr_b = mel.create_material_expression(mat_brk, unreal.MaterialExpressionConstant, -180, 140)
    kr_b.set_editor_property("r", 0.92)
    mel.connect_material_property(kr_b, "", unreal.MaterialProperty.MP_ROUGHNESS)
    ks_b = mel.create_material_expression(mat_brk, unreal.MaterialExpressionConstant, -180, 220)
    ks_b.set_editor_property("r", 0.14)
    mel.connect_material_property(ks_b, "", unreal.MaterialProperty.MP_SPECULAR)

    set_nanite_usage(mat_brk)
    mel.recompile_material(mat_brk)
    eal.save_asset(pkg_brk)

    # Create species-specific MaterialInstances for organic variety across tree1..4
    def make_fol_mi(name, rgba):
        mi, pkg = get_or_create_mi(name, mat_fol)
        mel.set_material_instance_vector_parameter_value(mi, "LeafTint", unreal.LinearColor(*rgba))
        mel.update_material_instance(mi)
        eal.save_asset(pkg)
        return mi

    def make_bark_mi(name, rgba):
        mi, pkg = get_or_create_mi(name, mat_brk)
        mel.set_material_instance_vector_parameter_value(mi, "BarkTint", unreal.LinearColor(*rgba))
        mel.update_material_instance(mi)
        eal.save_asset(pkg)
        return mi

    mi_bark_oak = make_bark_mi("MI_WW3_Bark_Oak", (0.86, 0.78, 0.68, 1.0))
    mi_bark_palm = make_bark_mi("MI_WW3_Bark_Palm", (0.98, 0.88, 0.74, 1.0))
    mi_bark_pine = make_bark_mi("MI_WW3_Bark_Pine", (0.76, 0.66, 0.56, 1.0))
    mi_bark_olive = make_bark_mi("MI_WW3_Bark_Olive", (0.92, 0.88, 0.80, 1.0))

    mi_leaf_oak_l = make_fol_mi("MI_WW3_Leaf_OakLight", (0.88, 0.96, 0.72, 1.0))
    mi_leaf_oak_d = make_fol_mi("MI_WW3_Leaf_OakDark", (0.64, 0.74, 0.54, 1.0))
    mi_leaf_palm_f = make_fol_mi("MI_WW3_Leaf_PalmFrond", (0.86, 0.94, 0.68, 1.0))
    mi_leaf_palm_c = make_fol_mi("MI_WW3_Leaf_PalmCrown", (0.96, 1.02, 0.74, 1.0))
    mi_leaf_pine_a = make_fol_mi("MI_WW3_Leaf_PineDark", (0.56, 0.72, 0.56, 1.0))
    mi_leaf_pine_b = make_fol_mi("MI_WW3_Leaf_PineMid", (0.68, 0.82, 0.64, 1.0))
    mi_leaf_olive_a = make_fol_mi("MI_WW3_Leaf_Olive", (0.82, 0.88, 0.72, 1.0))
    mi_leaf_olive_s = make_fol_mi("MI_WW3_Leaf_OliveSilver", (0.94, 0.98, 0.84, 1.0))

    tree_assignments = {
        "tree1": [mi_bark_oak, mi_leaf_oak_l, mi_leaf_oak_d],
        "tree2": [mi_bark_palm, mi_leaf_palm_f, mi_leaf_palm_c],
        "tree3": [mi_bark_pine, mi_leaf_pine_a, mi_leaf_pine_b],
        "tree4": [mi_bark_olive, mi_leaf_olive_a, mi_leaf_olive_s],
    }

    updated_trees = []
    for tk, slot_mats in tree_assignments.items():
        sm_pkg = f"/Game/Assets/BakedModels/{tk}/{tk}/StaticMeshes/{tk}"
        sm = load_asset_safe(sm_pkg)
        if not sm:
            continue
        for idx, m in enumerate(slot_mats):
            sm.set_material(idx, m)
        eal.save_asset(sm_pkg)
        updated_trees.append(tk)

    unreal.log(f"[Overhaul] Built M_WW3_Foliage & M_WW3_Bark and assigned to {updated_trees}.")
    return updated_trees


def polish_baked_model_materials():
    t_grime_d = load_asset_safe("/Game/Textures/CoH3/T_military_grime_D")
    t_grime_n = load_asset_safe("/Game/Textures/CoH3/T_military_grime_N")
    t_grime_r = load_asset_safe("/Game/Textures/CoH3/T_military_grime_R")
    t_conc_d = load_asset_safe("/Game/Textures/CoH3/T_concrete_wall_D")
    t_sand_d = load_asset_safe("/Game/Textures/CoH3/T_desert_sand_D")
    t_sand_n = load_asset_safe("/Game/Textures/CoH3/T_desert_sand_N")

    def apply_mi_overrides(mi_pkg: str, tint=None, rmin=None, rmax=None, met=None, boost=None, grime=None, base_tex=None, norm_tex=None, rm_tex=None):
        mi = load_asset_safe(mi_pkg)
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            return False
        if tint is not None:
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(*tint))
        if rmin is not None:
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", float(rmin))
        if rmax is not None:
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", float(rmax))
        if met is not None:
            mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", float(met))
        if boost is not None:
            mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", float(boost))
        if grime is not None:
            mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", float(grime))
        if base_tex is not None:
            mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", base_tex)
        if norm_tex is not None:
            mel.set_material_instance_texture_parameter_value(mi, "NormalTex", norm_tex)
        if rm_tex is not None:
            mel.set_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex", rm_tex)
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg)
        return True

    def list_matching_mis(prefix_tokens):
        hits = []
        for folder in ("/Game/Assets/BakedModels/Materials", "/Game/Materials/Instances"):
            for a in eal.list_assets(folder, recursive=False, include_folder=False):
                pkg = a.split(".")[0]
                name = pkg.split("/")[-1].lower()
                if any(tok in name for tok in prefix_tokens):
                    hits.append(pkg)
        return hits

    counts = {}

    # 1. m_subm*: dark matte naval hull slate (0.12, 0.14, 0.16), Roughness ~0.62, Metallic 0.25 (kills neon cyan!)
    c = 0
    for pkg in list_matching_mis(["_m_subm"]):
        if apply_mi_overrides(pkg, tint=(0.12, 0.14, 0.16, 1.0), rmin=0.56, rmax=0.68, met=0.25, boost=0.95, grime=0.22, base_tex=t_grime_d):
            c += 1
    counts["m_subm"] = c

    # 2. m_sube*: dark matte naval hull (0.14, 0.14, 0.15) (kills neon red glow!)
    c = 0
    for pkg in list_matching_mis(["_m_sube"]):
        if apply_mi_overrides(pkg, tint=(0.14, 0.14, 0.15, 1.0), rmin=0.56, rmax=0.68, met=0.25, boost=0.95, grime=0.22, base_tex=t_grime_d):
            c += 1
    counts["m_sube"] = c

    # 3. tent*: weathered olive/desert-tan military canvas (0.36, 0.34, 0.26), Roughness ~0.90 (kills pitch black!)
    c = 0
    for pkg in list_matching_mis(["_tent"]):
        low = pkg.lower()
        tint = (0.28, 0.27, 0.21, 1.0) if (low.endswith("_s2") or low.endswith("_s4")) else (0.36, 0.34, 0.26, 1.0)
        if apply_mi_overrides(pkg, tint=tint, rmin=0.86, rmax=0.94, met=0.0, boost=1.0, grime=0.20, base_tex=t_conc_d):
            c += 1
    counts["tent"] = c

    # 4. m_humvee*: weathered desert tan (0.58, 0.51, 0.39), Roughness ~0.78, Metallic 0.10 (kills white clay!)
    c = 0
    for pkg in list_matching_mis(["_m_humvee"]):
        if apply_mi_overrides(pkg, tint=(0.58, 0.51, 0.39, 1.0), rmin=0.72, rmax=0.84, met=0.10, boost=0.92, grime=0.18):
            c += 1
    counts["m_humvee"] = c

    # 5. m_jd550*: realistic Caterpillar industrial ochre (0.56, 0.42, 0.12), Roughness ~0.68 (kills blown-out yellow!)
    c = 0
    for pkg in list_matching_mis(["_m_jd550"]):
        if apply_mi_overrides(pkg, tint=(0.56, 0.42, 0.12, 1.0), rmin=0.62, rmax=0.74, met=0.18, boost=0.90, grime=0.22):
            c += 1
    counts["m_jd550"] = c

    # 6. b_radar*: weathered olive-grey military steel (0.30, 0.33, 0.28), Roughness ~0.65, Metallic 0.35 (kills pink clay!)
    c = 0
    for pkg in list_matching_mis(["_b_radar"]):
        low = pkg.lower()
        if low.endswith("_s4"):  # concrete foundation pad
            ok = apply_mi_overrides(pkg, tint=(0.38, 0.36, 0.32, 1.0), rmin=0.82, rmax=0.94, met=0.04, boost=0.95, grime=0.22, base_tex=t_conc_d)
        else:
            ok = apply_mi_overrides(pkg, tint=(0.30, 0.33, 0.28, 1.0), rmin=0.58, rmax=0.72, met=0.35, boost=0.95, grime=0.24, base_tex=t_grime_d, norm_tex=t_grime_n, rm_tex=t_grime_r)
        if ok:
            c += 1
    counts["b_radar"] = c

    # 7. m_t72*: matte olive-drab armor, Roughness ~0.78, Metallic 0.15 (kills chrome sheen!)
    c = 0
    for pkg in list_matching_mis(["_m_t72"]):
        if apply_mi_overrides(pkg, tint=(0.30, 0.34, 0.25, 1.0), rmin=0.72, rmax=0.84, met=0.15, boost=0.92, grime=0.18):
            c += 1
    counts["m_t72"] = c

    # 8. watertower*: dark weathered industrial steel (0.26, 0.28, 0.28), Roughness ~0.72, Metallic 0.45
    c = 0
    for pkg in list_matching_mis(["_watertower"]):
        if apply_mi_overrides(pkg, tint=(0.26, 0.28, 0.28, 1.0), rmin=0.66, rmax=0.78, met=0.45, boost=0.90, grime=0.24):
            c += 1
    counts["watertower"] = c

    # 9. sandbag*: matte desert burlap (0.48, 0.43, 0.34), Roughness ~0.94, Metallic 0.0 (kills glossy brown sausages!)
    c = 0
    for pkg in list_matching_mis(["_sandbag"]):
        if apply_mi_overrides(pkg, tint=(0.48, 0.43, 0.34, 1.0), rmin=0.90, rmax=0.97, met=0.0, boost=1.0, grime=0.18, base_tex=t_conc_d, norm_tex=t_sand_n):
            c += 1
    counts["sandbag"] = c

    # 10. b_barr_me*: fix white ground skirt (slot s6 = SAND_02!) + calm wall brightness
    c = 0
    for pkg in list_matching_mis(["_b_barr_me"]):
        low = pkg.lower()
        if low.endswith("_s6"):
            # Ground skirt -> warm desert sand matching Straits terrain!
            ok = apply_mi_overrides(pkg, tint=(0.48, 0.41, 0.31, 1.0), rmin=0.88, rmax=0.96, met=0.0, boost=0.85, grime=0.18, base_tex=t_sand_d, norm_tex=t_sand_n)
        elif low.endswith("_s2") or low.endswith("_s5"):
            ok = apply_mi_overrides(pkg, tint=(0.82, 0.78, 0.72, 1.0), rmin=0.80, rmax=0.95, met=0.04, boost=0.92, grime=0.18)
        else:
            ok = apply_mi_overrides(pkg, rmin=0.78, rmax=0.94, met=0.06, boost=0.95)
        if ok:
            c += 1
    counts["b_barr_me"] = c

    unreal.log(f"[Overhaul] Polished BakedModel MaterialInstances: {counts}")
    return counts


# ------------------------------------------------------------------------------
# SHARED LIGHTING CALIBRATION HELPER
# ------------------------------------------------------------------------------
def setup_clean_golden_hour_lighting(is_menu: bool = False):
    """Ensures ONE clean physical golden-hour lighting rig (zero duplicate lights/PPVs/captures, SkyLight RT=False)."""
    removed_lighting = 0
    for a in list(actor_sub.get_all_level_actors()):
        cls = a.get_class().get_name()
        if cls in ("DirectionalLight", "SkyLight", "SkyAtmosphere", "ExponentialHeightFog", "PostProcessVolume", "SceneCapture2D"):
            a.destroy_actor()
            removed_lighting += 1

    # 1. Golden-hour DirectionalLight
    sun_rot = unreal.Rotator(roll=0.0, pitch=-28.0 if is_menu else -32.0, yaw=-46.0)
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 2000.0), sun_rot)
    sun.set_actor_label("WW3_Sun_DirectionalLight")
    dlc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    dlc.set_mobility(unreal.ComponentMobility.MOVABLE)
    dlc.set_editor_property("intensity", 8.2 if is_menu else 8.5)
    dlc.set_editor_property("atmosphere_sun_light", True)
    dlc.set_editor_property("cast_shadows", True)
    dlc.set_editor_property("use_temperature", True)
    dlc.set_editor_property("temperature", 5450.0)
    dlc.set_editor_property("light_color", unreal.Color(255, 243, 222, 255))
    for prop, val in [
        ("dynamic_shadow_distance_movable_light", 35000.0),
        ("cast_shadows_on_atmosphere", True),
        ("cast_shadows_on_clouds", True),
        ("contact_shadow_length", 0.06),
    ]:
        try:
            dlc.set_editor_property(prop, val)
        except Exception:
            pass

    # 2. SkyAtmosphere
    atmo = actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0))
    atmo.set_actor_label("WW3_SkyAtmosphere")

    # 3. SkyLight: RealTimeCapture=False (saves GPU!) + single clean recapture
    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0.0, 0.0, 1200.0))
    sky.set_actor_label("WW3_SkyLight")
    slc = sky.get_component_by_class(unreal.SkyLightComponent)
    slc.set_mobility(unreal.ComponentMobility.MOVABLE)
    slc.set_editor_property("real_time_capture", False)
    slc.set_editor_property("intensity", 1.1)
    for prop, val in [("cast_shadows", True), ("lower_hemisphere_is_black", True)]:
        try:
            slc.set_editor_property(prop, val)
        except Exception:
            pass
    try:
        slc.recapture_sky()
    except Exception:
        pass

    # 4. Warm golden-hour HeightFog
    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 140.0))
    fog.set_actor_label("WW3_Battlefield_HeightFog")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fc.set_mobility(unreal.ComponentMobility.MOVABLE)
    fc.set_editor_property("fog_density", 0.0038 if is_menu else 0.0045)
    fc.set_editor_property("fog_height_falloff", 0.24)
    fc.set_editor_property("fog_max_opacity", 0.50)
    fc.set_editor_property("start_distance", 2200.0 if is_menu else 2600.0)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.74, 0.66, 0.52, 1.0))

    # 5. Master PostProcessVolume (Locked Manual EV100=0.0 + balanced AO=0.35 over Lumen GI)
    ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0.0, 0.0, 500.0))
    ppv.set_actor_label("WW3_Master_PostProcessVolume")
    ppv.set_editor_property("unbound", True)
    ppv.set_editor_property("priority", 5.0)
    s = ppv.get_editor_property("settings")
    pp_props = [
        ("override_auto_exposure_method", True),
        ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
        ("override_auto_exposure_apply_physical_camera_exposure", True),
        ("auto_exposure_apply_physical_camera_exposure", False),
        ("override_auto_exposure_min_brightness", True),
        ("auto_exposure_min_brightness", 0.0),
        ("override_auto_exposure_max_brightness", True),
        ("auto_exposure_max_brightness", 0.0),
        ("override_auto_exposure_bias", True),
        ("auto_exposure_bias", 0.0),
        ("override_bloom_intensity", True),
        ("bloom_intensity", 0.24),
        ("override_vignette_intensity", True),
        ("vignette_intensity", 0.22),
        ("override_ambient_occlusion_intensity", True),
        ("ambient_occlusion_intensity", 0.35),
        ("override_ambient_occlusion_radius", True),
        ("ambient_occlusion_radius", 120.0),
        ("override_film_slope", True),
        ("film_slope", 0.90),
        ("override_film_toe", True),
        ("film_toe", 0.55),
        ("override_dynamic_global_illumination_method", True),
        ("dynamic_global_illumination_method", unreal.DynamicGlobalIlluminationMethod.LUMEN),
        ("override_reflection_method", True),
        ("reflection_method", unreal.ReflectionMethod.LUMEN),
    ]
    for pname, pval in pp_props:
        try:
            s.set_editor_property(pname, pval)
        except Exception:
            pass
    ppv.set_editor_property("settings", s)
    return removed_lighting


def place_grounded_mesh(label, mesh, x, y, yaw, target_dim_cm, z_func, z_bias=0.0):
    if not mesh:
        return None
    zg = z_func(x, y)
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, zg), unreal.Rotator(0.0, yaw, 0.0))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounding_box()
    sz = b.max - b.min
    max_d = max(float(sz.x), float(sz.y), float(sz.z), 1.0)
    sc = target_dim_cm / max_d
    a.set_actor_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = float(b.min.z) * sc
    a.set_actor_location(unreal.Vector(x, y, zg - bottom_z + z_bias), False, False)
    return a


# ------------------------------------------------------------------------------
# STEP 7: Overhaul Content/Maps/WW3_Main.umap
# ------------------------------------------------------------------------------
def overhaul_ww3_main(mat_terr, mat_water, mat_conc, mat_bd, mat_lamp):
    level_sub.load_level("/Game/Maps/WW3_Main")
    removed_lights = setup_clean_golden_hour_lighting(is_menu=False)

    cube_mesh = load_asset_safe("/Engine/BasicShapes/Cube")
    cyl_mesh = load_asset_safe("/Engine/BasicShapes/Cylinder")
    mat_steel = load_asset_safe("/Game/Materials/M_WW3_CoH3_MilContainer")

    ph_barrel = load_asset_safe("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01")
    ph_fence = load_asset_safe("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/modular_chainlink_fence")
    ph_barrier = load_asset_safe("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier")
    ph_barrier2 = load_asset_safe("/Game/Assets/Photogrammetry/ph_concrete_road_barrier_02/concrete_road_barrier_02_1k/StaticMeshes/ph_concrete_road_barrier_02")
    ph_boulder = load_asset_safe("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01")

    stats = {
        "deleted_shore_foam": 0,
        "deleted_bridge_globes": 0,
        "deleted_tracks": 0,
        "upgraded_bridge_posts": 0,
        "repositioned_bridge_sb": 0,
        "swapped_barrels": 0,
        "swapped_fences": 0,
        "added_bridge_barriers": 0,
        "added_coastal_boulders": 0,
    }

    z_main = lambda x, y: sample_terrain(x, y)[0]

    # Walk all existing StaticMeshActors in WW3_Main
    for a in list(actor_sub.get_all_level_actors()):
        if a.get_class().get_name() != "StaticMeshActor":
            continue
        lbl = a.get_actor_label()
        smc = a.get_component_by_class(unreal.StaticMeshComponent)
        if not smc:
            continue

        # 1. DELETE all floating shoreline foam strips & white lollipop bridge globes & harsh hovering tracks
        if lbl.startswith("WW3_Env_ShoreFoam_"):
            a.destroy_actor()
            stats["deleted_shore_foam"] += 1
            continue
        if lbl.startswith("WW3_Env_BridgeGlobe_"):
            a.destroy_actor()
            stats["deleted_bridge_globes"] += 1
            continue
        if lbl.startswith("WW3_Env_Tracks_"):
            a.destroy_actor()
            stats["deleted_tracks"] += 1
            continue
        if lbl.startswith("WW3_Env_BridgeHood_") or lbl.startswith("WW3_Env_BridgeLens_") or lbl.startswith("WW3_Env_BridgeBar_") or lbl.startswith("WW3_Env_CoastBoulder_"):
            a.destroy_actor()
            continue

        # 2. Re-bind upgraded terrain, water, concrete, bridge deck materials explicitly
        if lbl == "WW3_Battlefield_Ground" and mat_terr:
            smc.set_material(0, mat_terr)
        elif lbl == "WW3_Env_WaterPlane" and mat_water:
            smc.set_material(0, mat_water)
        elif lbl.startswith("WW3_Env_BridgeDeck_") and mat_bd:
            smc.set_material(0, mat_bd)
        elif (lbl.startswith("WW3_Env_BridgeRail_") or lbl.startswith("WW3_Env_BridgeCap_") or lbl.startswith("WW3_Env_BridgeAbut") or lbl.startswith("WW3_Env_BridgePier_")) and mat_conc:
            smc.set_material(0, mat_conc)

        # 3. Upgrade WW3_Env_BridgePost_* into sleek low-profile military bollard/hooded lamp posts!
        elif lbl.startswith("WW3_Env_BridgePost_"):
            loc = a.get_actor_location()
            # Sleek lower dark-steel military bollard post sitting cleanly on parapet cap (deck_z=16, cap top=91)
            post_z = 16.0 + 135.0
            a.set_actor_location(unreal.Vector(loc.x, loc.y, post_z), False, False)
            smc.set_static_mesh(cyl_mesh)
            smc.set_world_scale3d(unreal.Vector(0.11, 0.11, 1.35))
            if mat_steel:
                smc.set_material(0, mat_steel)
            # Add sleek angled dark steel hood cap + subtle recessed lamp lens underneath
            hood_lbl = lbl.replace("WW3_Env_BridgePost_", "WW3_Env_BridgeHood_")
            hood = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(loc.x, loc.y, post_z + 72.0), unreal.Rotator(0.0, 0.0, 0.0))
            hood.set_actor_label(hood_lbl)
            hsmc = hood.get_component_by_class(unreal.StaticMeshComponent)
            hsmc.set_mobility(unreal.ComponentMobility.STATIC)
            hsmc.set_static_mesh(cube_mesh)
            hsmc.set_world_scale3d(unreal.Vector(0.32, 0.44, 0.09))
            hsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            if mat_steel:
                hsmc.set_material(0, mat_steel)

            lens_lbl = lbl.replace("WW3_Env_BridgePost_", "WW3_Env_BridgeLens_")
            lens = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(loc.x, loc.y, post_z + 64.0), unreal.Rotator(0.0, 0.0, 0.0))
            lens.set_actor_label(lens_lbl)
            lsmc = lens.get_component_by_class(unreal.StaticMeshComponent)
            lsmc.set_mobility(unreal.ComponentMobility.STATIC)
            lsmc.set_static_mesh(cube_mesh)
            lsmc.set_world_scale3d(unreal.Vector(0.22, 0.30, 0.05))
            lsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            lsmc.set_cast_shadow(False)
            if mat_lamp:
                lsmc.set_material(0, mat_lamp)
            stats["upgraded_bridge_posts"] += 1

        # 4. Reposition WW3_Env_BridgeSB_* sandbags well clear of bridge rails/abutments/posts!
        elif lbl.startswith("WW3_Env_BridgeSB_"):
            loc = a.get_actor_location()
            parts = lbl.split("_")
            side = parts[3] if len(parts) > 3 else "W"
            b_idx = int(parts[4]) if len(parts) > 4 and parts[4].isdigit() else 0
            by = (-4800.0, 0.0, 4800.0)[b_idx % 3]
            cx = strait_center_x(by)
            # Place cleanly 2650cm out on bank and 980cm lateral off bridge parapet (100% clear of abutments & road!)
            nx = cx - 2680.0 if side == "W" else cx + 2680.0
            ny = by + 980.0 if side == "W" else by - 980.0
            nyaw = 24.0 if side == "W" else 204.0
            zg = z_main(nx, ny)
            sm = smc.static_mesh
            b = sm.get_bounding_box() if sm else None
            sc = a.get_actor_scale3d().z
            bz = float(b.min.z) * sc if b else 0.0
            a.set_actor_location(unreal.Vector(nx, ny, zg - bz), False, False)
            a.set_actor_rotation(unreal.Rotator(0.0, nyaw, 0.0), False)
            stats["repositioned_bridge_sb"] += 1

        # 5. Swap any BakedModels/barrel -> Photogrammetry ph_Barrel_01 & BakedModels/fence -> ph_modular_chainlink_fence
        elif smc.static_mesh:
            mpath = smc.static_mesh.get_path_name().lower()
            if "/bakedmodels/barrel/" in mpath and ph_barrel:
                smc.set_static_mesh(ph_barrel)
                stats["swapped_barrels"] += 1
            elif "/bakedmodels/fence/" in mpath and ph_fence:
                smc.set_static_mesh(ph_fence)
                stats["swapped_fences"] += 1

    # 6. Line bridge approaches cleanly with Photogrammetry concrete Jersey barriers
    if ph_barrier:
        for b_idx, by in enumerate((-4800.0, 0.0, 4800.0)):
            cx = strait_center_x(by)
            # West & East checkpoint approaches, flanking the road well clear of driving lane
            bar_spots = [
                (cx - 2280.0, by + 620.0,  6.0, ph_barrier),
                (cx - 2520.0, by + 650.0, 14.0, ph_barrier2 or ph_barrier),
                (cx - 2280.0, by - 620.0, -6.0, ph_barrier),
                (cx + 2280.0, by - 620.0, 186.0, ph_barrier),
                (cx + 2520.0, by - 650.0, 194.0, ph_barrier2 or ph_barrier),
                (cx + 2280.0, by + 620.0, 174.0, ph_barrier),
            ]
            for bi, (bx, bby, byaw, bmesh) in enumerate(bar_spots):
                if place_grounded_mesh(f"WW3_Env_BridgeBar_{b_idx}_{bi}", bmesh, bx, bby, byaw, 270.0, z_main):
                    stats["added_bridge_barriers"] += 1

    # 7. Scatter 16 Photogrammetry coastal rock outcrops along strait banks & strategic ridges!
    if ph_boulder:
        coastal_boulders = [
            (-1680.0,  2200.0, 560.0,  22.0), (-2120.0,  2550.0, 390.0, 118.0),
            ( 2050.0,  2100.0, 580.0,  75.0), ( 2420.0,  1820.0, 410.0, 210.0),
            (-2150.0, -2300.0, 540.0,  48.0), (-2480.0, -2680.0, 370.0, 162.0),
            ( 1750.0, -2250.0, 590.0, 305.0), ( 2200.0, -2580.0, 430.0,  88.0),
            (-1850.0,  6600.0, 620.0,  15.0), ( 1650.0,  6750.0, 520.0, 140.0),
            (-1700.0, -6700.0, 540.0, 235.0), ( 2150.0, -6600.0, 630.0,  55.0),
            (-5800.0,  5800.0, 680.0,  94.0), ( 5800.0, -5800.0, 660.0, 274.0),
            (-4200.0, -7200.0, 540.0, 182.0), ( 4200.0,  7200.0, 560.0, 332.0),
        ]
        for idx, (rx, ry, rdim, ryaw) in enumerate(coastal_boulders):
            if place_grounded_mesh(f"WW3_Env_CoastBoulder_{idx}", ph_boulder, rx, ry, ryaw, rdim, z_main, z_bias=-28.0):
                stats["added_coastal_boulders"] += 1

    level_sub.save_current_level()
    unreal.log(f"[Overhaul] Saved upgraded WW3_Main.umap: {stats} (replaced {removed_lights} lights)")
    return stats


# ------------------------------------------------------------------------------
# STEP 8: Overhaul Content/Maps/L_MainMenu.umap (AAA War-Room Coastal Diorama)
# ------------------------------------------------------------------------------
def overhaul_l_main_menu(mat_terr, mat_water, mat_conc, mat_bd):
    level_sub.load_level("/Game/Maps/L_MainMenu")
    removed_lights = setup_clean_golden_hour_lighting(is_menu=True)

    # Purge ALL old StaticMeshActors (stale BasicShapes/Plane ground, corduroy road,
    # duplicate concrete planes StaticMeshActor13/14, legacy untextured ImportedFromBrowser props!)
    purged_mesh_actors = 0
    for a in list(actor_sub.get_all_level_actors()):
        if a.get_class().get_name() == "StaticMeshActor":
            a.destroy_actor()
            purged_mesh_actors += 1

    # Load verified AAA meshes
    terrain_mesh = load_asset_safe("/Game/Maps/Terrain/SM_WW3_StraitsOfThunder_Terrain/StaticMeshes/SM_WW3_StraitsOfThunder_Terrain")
    plane_mesh = load_asset_safe("/Engine/BasicShapes/Plane")

    def bm(key):
        return load_asset_safe(f"/Game/Assets/BakedModels/{key}/{key}/StaticMeshes/{key}")

    m_abrams = bm("m_abrams")
    m_t72 = bm("m_t72")
    m_leo2 = bm("m_leo2")
    m_ural = bm("m_ural")
    m_m35 = bm("m_m35")
    m_apache = bm("m_apache")
    m_sandbag = bm("sandbag")
    m_b_fact = bm("b_fact_me")
    m_b_hq = bm("b_hq_me")
    m_tree2 = bm("tree2")
    m_tree4 = bm("tree4")
    m_sol_m = load_asset_safe("/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose")
    m_sol_w = load_asset_safe("/Game/ImportedFromBrowser/Models/sol_w_pose/sol_w_pose/StaticMeshes/sol_w_pose")

    ph_bar1 = load_asset_safe("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier")
    ph_bar2 = load_asset_safe("/Game/Assets/Photogrammetry/ph_concrete_road_barrier_02/concrete_road_barrier_02_1k/StaticMeshes/ph_concrete_road_barrier_02")
    ph_barrel = load_asset_safe("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01")
    ph_ammo = load_asset_safe("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box")
    ph_jerry = load_asset_safe("/Game/Assets/Photogrammetry/ph_metal_jerrycan_green/metal_jerrycan_green_1k/StaticMeshes/metal_jerrycan_green_body")
    ph_fence = load_asset_safe("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/modular_chainlink_fence")
    ph_boulder = load_asset_safe("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01")

    # Position SM_WW3_StraitsOfThunder_Terrain so our hero diorama at (X=500, Y=0) sits on flat coastal desert
    # plateau (terrain-local X=-2700, Y=2200) looking East (+X) right across the shimmering Persian Gulf strait!
    ox, oy = 3200.0, -2200.0
    z0 = sample_terrain(500.0 - ox, 0.0 - oy)[0]
    z_menu = lambda wx, wy: sample_terrain(wx - ox, wy - oy)[0] - z0

    # 1. Sculpted Coastal Terrain Ground
    g = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(ox, oy, -z0), unreal.Rotator(0.0, 0.0, 0.0))
    g.set_actor_label("WW3_MenuDiorama_Ground")
    gsmc = g.get_component_by_class(unreal.StaticMeshComponent)
    gsmc.set_mobility(unreal.ComponentMobility.STATIC)
    gsmc.set_static_mesh(terrain_mesh if terrain_mesh else plane_mesh)
    if mat_terr:
        gsmc.set_material(0, mat_terr)

    # 2. Shimmering Translucent Persian Gulf Strait Water Plane in the Background
    w = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(ox, oy, -65.0 - z0), unreal.Rotator(0.0, 0.0, 0.0))
    w.set_actor_label("WW3_Menu_WaterPlane")
    wsmc = w.get_component_by_class(unreal.StaticMeshComponent)
    wsmc.set_mobility(unreal.ComponentMobility.STATIC)
    wsmc.set_static_mesh(plane_mesh)
    wsmc.set_world_scale3d(unreal.Vector(540.0, 420.0, 1.0))
    wsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    wsmc.set_cast_shadow(False)
    if mat_water:
        wsmc.set_material(0, mat_water)

    # 3. Clean Concrete Staging Apron (world-aligned M_WW3_CoH3_Concrete — ZERO stretched corduroy!)
    cube_mesh = load_asset_safe("/Engine/BasicShapes/Cube")
    pad_z = z_menu(560.0, 60.0) - 10.0
    pad = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(560.0, 60.0, pad_z), unreal.Rotator(0.0, -8.0, 0.0))
    pad.set_actor_label("WW3_MenuDiorama_StagingPad")
    psmc = pad.get_component_by_class(unreal.StaticMeshComponent)
    psmc.set_mobility(unreal.ComponentMobility.STATIC)
    psmc.set_static_mesh(cube_mesh)
    psmc.set_world_scale3d(unreal.Vector(13.5, 11.0, 0.24))
    if mat_conc:
        psmc.set_material(0, mat_conc)

    placed = 3
    def add_prop(label, mesh, x, y, yaw, dim_cm, z_bias=0.0):
        nonlocal placed
        if place_grounded_mesh(label, mesh, x, y, yaw, dim_cm, z_menu, z_bias=z_bias):
            placed += 1

    # 4. Hero Foreground Armored Staging (Zero clipping! Camera at (-2192, 0, 976) looking +X toward (0,0,0))
    # Hero M1A2 Abrams angled dramatically in foreground-right
    add_prop("WW3_Menu_HeroAbrams", m_abrams, 540.0, 260.0, -28.0, 740.0, z_bias=2.0)

    # Fireteam of soldiers taking tactical posture by ammo crate & cover on foreground-left
    add_prop("WW3_Menu_Soldier_1", m_sol_w or m_sol_m, 340.0, -230.0, -18.0, 178.0, z_bias=2.0)
    add_prop("WW3_Menu_Soldier_2", m_sol_m or m_sol_w, 460.0, -340.0, -32.0, 178.0, z_bias=2.0)
    add_prop("WW3_Menu_Soldier_3", m_sol_w or m_sol_m, 220.0, -320.0,  12.0, 178.0, z_bias=2.0)

    # Tactical Sandbags & Photogrammetry Concrete Jersey Barriers WELL CLEAR of Abrams!
    add_prop("WW3_Menu_Sandbag_1", m_sandbag, 780.0, -340.0,  58.0, 320.0)
    add_prop("WW3_Menu_Sandbag_2", m_sandbag, 640.0, -480.0,  22.0, 300.0)
    add_prop("WW3_Menu_Barrier_1", ph_bar1,   240.0,  640.0,  16.0, 275.0)
    add_prop("WW3_Menu_Barrier_2", ph_bar2 or ph_bar1, 510.0, 690.0, 8.0, 275.0)
    add_prop("WW3_Menu_Barrier_3", ph_bar1,   860.0,  660.0, -12.0, 275.0)

    # Supply & Field Props (Photogrammetry Barrels, Ammo Boxes, Jerrycans, Chainlink Fence)
    add_prop("WW3_Menu_AmmoBox_1", ph_ammo,   410.0, -170.0,  24.0,  86.0, z_bias=2.0)
    add_prop("WW3_Menu_AmmoBox_2", ph_ammo,   375.0, -205.0,  72.0,  78.0, z_bias=2.0)
    add_prop("WW3_Menu_Barrel_1",  ph_barrel, 820.0, -620.0,  12.0, 118.0)
    add_prop("WW3_Menu_Barrel_2",  ph_barrel, 885.0, -565.0,  85.0, 118.0)
    add_prop("WW3_Menu_Jerrycan_1", ph_jerry, 745.0, -575.0, -34.0,  62.0)
    add_prop("WW3_Menu_Jerrycan_2", ph_jerry, 710.0, -540.0,  18.0,  62.0)
    add_prop("WW3_Menu_Fence_1",   ph_fence,  150.0,  840.0,  -8.0, 440.0)
    add_prop("WW3_Menu_Fence_2",   ph_fence,  570.0,  890.0,  -8.0, 440.0)

    # 5. Midground Allied Vehicles & Command Outpost (ALL BakedModels, ZERO legacy clay!)
    add_prop("WW3_Menu_SupplyTruck", m_ural or m_m35, 1020.0, -820.0,  36.0, 620.0)
    add_prop("WW3_Menu_MidTank_T72", m_t72,           1560.0,  580.0, 148.0, 680.0)
    add_prop("WW3_Menu_MidTank_Leo", m_leo2,          1480.0, -420.0, -14.0, 710.0)
    add_prop("WW3_Menu_CommandPost", m_b_hq or m_b_fact, 1280.0, -1280.0, 24.0, 1020.0)
    add_prop("WW3_Menu_DepotBldg",   m_b_fact or m_b_hq, 1520.0,  1260.0, -32.0, 1080.0)

    # 6. Overhead Attack Helicopter on Patrol Silhouette
    if m_apache:
        heli_z = z_menu(1450.0, 620.0) + 640.0
        ha = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(1450.0, 620.0, heli_z), unreal.Rotator(-5.0, -138.0, 7.0))
        ha.set_actor_label("WW3_Menu_PatrolApache")
        hsmc = ha.get_component_by_class(unreal.StaticMeshComponent)
        hsmc.set_mobility(unreal.ComponentMobility.STATIC)
        hsmc.set_static_mesh(m_apache)
        hb = m_apache.get_bounding_box()
        hsz = hb.max - hb.min
        hsc = 820.0 / max(float(hsz.x), float(hsz.y), float(hsz.z), 1.0)
        ha.set_actor_scale3d(unreal.Vector(hsc, hsc, hsc))
        placed += 1

    # 7. Coastal Rock Outcrops & Realistic Mediterranean Palm/Olive Trees framing the strait vista
    add_prop("WW3_Menu_Boulder_1", ph_boulder, 1920.0,  -950.0,  42.0, 480.0, z_bias=-24.0)
    add_prop("WW3_Menu_Boulder_2", ph_boulder, 2060.0,   980.0, 156.0, 520.0, z_bias=-28.0)
    add_prop("WW3_Menu_Boulder_3", ph_boulder,  960.0,  1120.0, 230.0, 380.0, z_bias=-18.0)
    add_prop("WW3_Menu_Tree_Palm1",  m_tree2,  1120.0,  1040.0,  32.0, 760.0)
    add_prop("WW3_Menu_Tree_Palm2",  m_tree2,  1680.0, -1080.0, 128.0, 820.0)
    add_prop("WW3_Menu_Tree_Olive1", m_tree4,   940.0, -1180.0,  75.0, 640.0)
    add_prop("WW3_Menu_Tree_Olive2", m_tree4,  1880.0,  1180.0, 210.0, 680.0)

    level_sub.save_current_level()
    unreal.log(f"[Overhaul] Saved upgraded L_MainMenu.umap (purged {purged_mesh_actors} old meshes, {removed_lights} stale lights; placed {placed} AAA diorama actors).")
    return {"purged_old_meshes": purged_mesh_actors, "removed_stale_lights": removed_lights, "placed_diorama_actors": placed}


def main():
    report = {}
    report["imported_textures"] = import_new_textures()
    report["mil_container_nanite"] = fix_mil_container_nanite()
    mat_water = build_aaa_water_material()
    mat_terr = build_aaa_terrain_material()
    mat_conc, mat_bd = build_aaa_concrete_and_bridge()
    mat_lamp = build_aaa_lamp_globe()
    report["updated_trees"] = build_tree_materials_and_assign()
    report["polished_material_instances"] = polish_baked_model_materials()
    report["ww3_main"] = overhaul_ww3_main(mat_terr, mat_water, mat_conc, mat_bd, mat_lamp)
    report["l_main_menu"] = overhaul_l_main_menu(mat_terr, mat_water, mat_conc, mat_bd)
    report["status"] = "OK"

    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 AAA Overhaul] COMPLETE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
