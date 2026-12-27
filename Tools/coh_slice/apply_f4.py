"""Wave F4 Desert Environment, High-Contrast Craters, Frontline Decals, Soldier Textures & Golden Daylight Pass.

Run ONCE by orchestrator on C:\\WW3_Build via headless UnrealEditor-Cmd.exe after merging lane-f3-assets:
    UnrealEditor-Cmd.exe "c:/WW3_Build/WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash \
        -abslog="c:/WW3_Build/Saved/Logs/apply_f4.log" \
        -ExecutePythonScript="c:/WW3_Build/Tools/coh_slice/apply_f4.py"

Applies:
  1. Re-imports updated soldier textures (crisp houndstooth keffiyehs + brightened US OCP/gear) into
     /Game/Characters/Soldiers/Textures/.
  2. Re-imports high-contrast blast crater & scorch decals (0.96 / 0.86 opacity) and rebuilds
     M_DesertCraterRim with deep charred charcoal pit & asymmetrical radial soot streaks feathered into sunlit sand.
  3. Imports T_Decal_FrontlineDash and builds M_Decal_FrontlineBlue (#4A90E2) & M_Decal_FrontlineRed (#E0483E).
  4. Upgrades M_Decal_TireRuts longitudinal end-fade to smooth cubic taper pow(sat(min(u,1-u)*3.2), 1.8).
  5. Replaces rigid X-crossing straight courtyard tracks with gently curved multi-segment convoy tracks
     sweeping cleanly through East Gate (-136, 11.4).
  6. Upgrades MI_Kit_Hesco with T_Kit_Hesco_F4_{BC,N,ORM} galvanized welded-wire mesh over bulging burlap.
  7. Imports T_Decal_OasisWetRim + builds M_Decal_OasisWetRim shoreline ring + adds tight waterline grass/reed tufts.
  8. Imports SM_DesertDuneBerm (with matching complex collision & M_DesertGround) and scatters low-profile
     macro desert dune berms along outer roads, sector approaches & compound flanks (keeps Terrain & Collision 100% matched).
  9. Sun-bleached warm-khaki golden Middle East daylight (Sun=15.5, SkyLight=2.35 cool sky bounce lifting shadows,
     warm haze Fog=0.013/22m, PPV EV=+0.22, brightened M_DesertGround +14% warmer ivory-khaki sand) &
     re-applies receives_decals=False on all non-ground static meshes!
"""
from __future__ import annotations

import json
import math
import os
import random
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import (
    DESERT_ROOT,
    LEVEL_PATH,
    TerrainSampler,
    const1,
    const3,
    create_or_reset_material,
    ensure_dir,
    import_static_mesh,
    import_texture,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    scalar_param,
    tex_sample,
    vec_param,
)
from apply_c4 import _lerp, _mul, _sat, _smooth_range, _world_xy_uv, _load_tex, _spawn_decal, _add_hism
from apply_d3 import rebuild_decal_fade_alpha

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
DECAL_SRC = os.path.join(GEN_DIR, "decals")
MESH_SRC = os.path.join(GEN_DIR, "meshes")
SOLDIER_TEX_SRC = os.path.normpath(os.path.join(SCRIPT_DIR, "..", "coh_infantry", "textures"))
IMPORTED_MANIFEST = os.path.join(GEN_DIR, "imported_manifest.json")

TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"
MESH_DIR = f"{DESERT_ROOT}/Meshes"
KIT_TEX_DIR = f"{DESERT_ROOT}/Kit/Textures"
KIT_MAT_DIR = f"{DESERT_ROOT}/Kit/Materials"
SOL_TEX_DIR = "/Game/Characters/Soldiers/Textures"


# ---------------------------------------------------------------------------
# 1. Re-import Updated Soldier Textures (Checkered Keffiyehs + Brightened OCP)
# ---------------------------------------------------------------------------
def reimport_soldier_textures() -> int:
    ensure_dir(SOL_TEX_DIR)
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    eal = unreal.EditorAssetLibrary
    prefixes = [
        "T_Sol_US_OCP",
        "T_Sol_US_Gear",
        "T_Sol_BootsGloves",
        "T_Sol_OPFOR_Uniform",
        "T_Sol_OPFOR_Khaki",
        "T_Sol_OPFOR_Charcoal",
        "T_Sol_OPFOR_Gear",
        "T_Sol_Keffiyeh_Red",
        "T_Sol_Keffiyeh_Black",
        "T_Sol_Keffiyeh_Tan",
        "T_Sol_Skin",
        "T_Sol_Balaclava",
    ]
    count = 0
    for pref in prefixes:
        for suf, srgb, comp, grp in (
            ("_D", True, unreal.TextureCompressionSettings.TC_DEFAULT, unreal.TextureGroup.TEXTUREGROUP_CHARACTER),
            ("_N", False, unreal.TextureCompressionSettings.TC_NORMALMAP, unreal.TextureGroup.TEXTUREGROUP_CHARACTER_NORMAL_MAP),
            ("_ARM", False, unreal.TextureCompressionSettings.TC_MASKS, unreal.TextureGroup.TEXTUREGROUP_CHARACTER_SPECULAR),
        ):
            name = f"{pref}{suf}"
            png = os.path.join(SOLDIER_TEX_SRC, f"{name}.png")
            if not os.path.isfile(png):
                print(f"WARN: missing soldier texture {png}")
                continue
            task = unreal.AssetImportTask()
            task.filename = png
            task.destination_path = SOL_TEX_DIR
            task.destination_name = name
            task.automated = True
            task.replace_existing = True
            task.save = True
            asset_tools.import_asset_tasks([task])
            t = unreal.load_asset(f"{SOL_TEX_DIR}/{name}")
            if isinstance(t, unreal.Texture2D):
                t.set_editor_property("srgb", srgb)
                t.set_editor_property("compression_settings", comp)
                t.set_editor_property("filter", unreal.TextureFilter.TF_TRILINEAR)
                t.set_editor_property("lod_group", grp)
                eal.save_loaded_asset(t, only_if_is_dirty=False)
                count += 1
    print(f"[F4] Re-imported {count} soldier textures into {SOL_TEX_DIR}")
    return count


# ---------------------------------------------------------------------------
# 2. High-Contrast Craters, Scorch & Charred M_DesertCraterRim
# ---------------------------------------------------------------------------
def reimport_f4_craters_and_rebuild_rim() -> None:
    for stem in ("T_Decal_Crater", "T_Decal_Scorch"):
        ta = import_texture(os.path.join(DECAL_SRC, f"{stem}_A.png"), DECAL_DIR, f"{stem}_A", is_srgb=True)
        if ta:
            ta.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            ta.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
            ta.modify()
            unreal.EditorAssetLibrary.save_loaded_asset(ta)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_N.png"), DECAL_DIR, f"{stem}_N", is_srgb=False, is_normal=True, flip_green=False)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_R.png"), DECAL_DIR, f"{stem}_R", is_srgb=False)

    rebuild_decal_fade_alpha("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.96)
    rebuild_decal_fade_alpha("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.86)

    # Rebuild M_DesertCraterRim: deep charred charcoal pit + jagged radial soot streaks feathered into bright sunlit sand!
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand_c = _load_tex(f"{TEX_DIR}/T_SandRipples_Color")
    t_sand_n = _load_tex(f"{TEX_DIR}/T_SandRipples_Normal")
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, -80)
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -1260, 220)
    n_warp = mat_expr(mat, unreal.MaterialExpressionNoise, -1020, 220)
    n_warp.set_editor_property("scale", 0.0052)
    n_warp.set_editor_property("levels", 4)
    n_warp.set_editor_property("output_min", -0.16)
    n_warp.set_editor_property("output_max", 0.16)
    mat_connect(wp, "", n_warp, "Position")

    # Match brightened sun-bleached ivory-khaki M_DesertGround sand cleanly at outer rim skirt!
    uv_s = _world_xy_uv(mat, 620.0, 14.0, -1300, -440)
    ts = tex_sample(mat, t_sand_c, -660, -440, st_c, uv_s)
    s_des = mat_expr(mat, unreal.MaterialExpressionDesaturation, -440, -440)
    mat_connect(ts, "RGB", s_des, "")
    mat_connect(const1(mat, 0.36, -580, -340), "", s_des, "Fraction")
    sand_col = _mul(mat, s_des, const3(mat, 0.94, 0.89, 0.78, -440, -560), -240, -440)

    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, -820, 80)
    mat_connect(tc, "", sub, "A")
    mat_connect(const1(mat, 0.5, -980, 140), "", sub, "B")
    dist = mat_expr(mat, unreal.MaterialExpressionLength, -660, 80)
    mat_connect(sub, "", dist, "")
    dist_w = mat_expr(mat, unreal.MaterialExpressionAdd, -500, 120)
    mat_connect(dist, "", dist_w, "A")
    mat_connect(n_warp, "", dist_w, "B")

    rad_fade = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 120)
    mat_connect(_smooth_range(mat, dist_w, 0.10, 0.47, -360, 120), "", rad_fade, "")
    pit_char = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 270)
    mat_connect(_smooth_range(mat, dist_w, 0.03, 0.34, -360, 270), "", pit_char, "")

    sa = tex_sample(mat, ta, -520, -120, st_c, tc)
    w_ash = _mul(mat, sa, rad_fade, 40, -20, "A", "")
    # High-contrast radial blast coverage right over rim lip (kills pale grey clay-saucer look!)
    scorch_col = _lerp(
        mat, sand_col, sa,
        _sat(mat, _mul(mat, w_ash, const1(mat, 1.55, -60, 60), 120, -40), 220, -40),
        320, -180, "", "RGB",
    )
    char_col = const3(mat, 0.042, 0.036, 0.030, 220, 120)
    final_col = _lerp(mat, scorch_col, char_col, _mul(mat, pit_char, const1(mat, 0.86, 220, 240), 360, 120), 480, -80)
    mat_prop(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    sn_crater = tex_sample(mat, tn, -520, 420, st_n, tc)
    sn_sand = tex_sample(mat, t_sand_n, -520, 620, st_n, uv_s)
    mat_prop(_lerp(mat, sn_sand, sn_crater, rad_fade, 180, 460, "RGB", "RGB"), "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(const1(mat, 0.94, 180, 600), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.12, 180, 670), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("[F4] Rebuilt M_Decal_Crater (0.96), M_Decal_Scorch (0.86) & charred M_DesertCraterRim.")


# ---------------------------------------------------------------------------
# 3. Terrain-Only CoH Dashed Frontline Decal Materials (Blue #4A90E2 / Red #E0483E)
# ---------------------------------------------------------------------------
def build_frontline_decals() -> None:
    dash_path = os.path.join(DECAL_SRC, "T_Decal_FrontlineDash.png")
    t_dash = import_texture(dash_path, DECAL_DIR, "T_Decal_FrontlineDash", is_srgb=True)
    if t_dash:
        t_dash.set_editor_property("address_x", unreal.TextureAddress.TA_WRAP)
        t_dash.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t_dash.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(t_dash)

    # sRGB #4A90E2 -> linear (0.068, 0.279, 0.761); sRGB #E0483E -> linear (0.745, 0.065, 0.048)
    specs = [
        ("M_Decal_FrontlineBlue", (0.068, 0.279, 0.761), 0.78),
        ("M_Decal_FrontlineRed", (0.745, 0.065, 0.048), 0.78),
    ]
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    for mat_name, (cr, cg, cb), op_mul in specs:
        mat = create_or_reset_material(MAT_DIR, mat_name)
        mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

        tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -920, -80)
        mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, -720, -140)
        mu.set_editor_property("r", True); mu.set_editor_property("g", False); mu.set_editor_property("b", False); mu.set_editor_property("a", False)
        mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -720, -20)
        mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
        mat_connect(tc, "", mu, "")
        mat_connect(tc, "", mv, "")

        p_utile = scalar_param(mat, "UTile", 1.0, -720, -260)
        u_scaled = _mul(mat, mu, p_utile, -540, -160)
        uv_app = mat_expr(mat, unreal.MaterialExpressionAppendVector, -380, -80)
        mat_connect(u_scaled, "", uv_app, "A")
        mat_connect(mv, "", uv_app, "B")

        sa = tex_sample(mat, t_dash, -200, -140, st_c, uv_app)
        p_col = vec_param(mat, "LineColor", cr, cg, cb, -200, -340)
        bc = _mul(mat, sa, p_col, 40, -220, "RGB", "")
        mat_prop(bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

        p_fade = scalar_param(mat, "FadeAlpha", 1.0, 20, 140)
        op0 = _mul(mat, sa, const1(mat, op_mul, -40, 20), 80, -20, "A", "")
        op_final = _mul(mat, op0, _sat(mat, p_fade, 160, 140), 280, 20)
        mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
        mat_prop(const1(mat, 0.92, 280, 220), "", unreal.MaterialProperty.MP_ROUGHNESS)

        unreal.MaterialEditingLibrary.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        print(f"[F4] Built {MAT_DIR}/{mat_name} (opacity={op_mul}, FadeAlpha=1.0)")


# ---------------------------------------------------------------------------
# 4. Upgrade M_Decal_TireRuts Smooth Cubic End-Fade (pow(sat(min(u,1-u)*3.2), 1.8))
# ---------------------------------------------------------------------------
def upgrade_tire_ruts_end_fade() -> None:
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_N")
    tr = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_R")

    mat = create_or_reset_material(MAT_DIR, "M_Decal_TireRuts")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    # Preserves fix_rut_uv.py U/V swap: tex_U = decal_V (2 parallel tracks), tex_V = decal_U * 5.0!
    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, -100)
    mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, -880, -180)
    mu.set_editor_property("r", True); mu.set_editor_property("g", False); mu.set_editor_property("b", False); mu.set_editor_property("a", False)
    mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -880, -40)
    mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
    mat_connect(tc, "", mu, "")
    mat_connect(tc, "", mv, "")

    u_rep = _mul(mat, mu, const1(mat, 5.0, -880, -280), -700, -200)
    uv_rot = mat_expr(mat, unreal.MaterialExpressionAppendVector, -520, -120)
    mat_connect(mv, "", uv_rot, "A")
    mat_connect(u_rep, "", uv_rot, "B")

    sa = tex_sample(mat, ta, -300, -220, st_c, uv_rot)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    # Smooth cubic-style longitudinal end-fade over ~32% at BOTH ends: pow(sat(min(u, 1-u) * 3.2), 1.8)
    om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -680, 120)
    mat_connect(mu, "", om, "")
    mn = mat_expr(mat, unreal.MaterialExpressionMin, -520, 60)
    mat_connect(mu, "", mn, "A")
    mat_connect(om, "", mn, "B")
    ef_lin = _sat(mat, _mul(mat, mn, const1(mat, 3.2, -520, 180), -360, 80), -200, 80)
    ef_pow = mat_expr(mat, unreal.MaterialExpressionPower, -40, 80)
    mat_connect(ef_lin, "", ef_pow, "Base")
    mat_connect(const1(mat, 1.8, -180, 180), "", ef_pow, "Exp")

    op0 = _mul(mat, sa, const1(mat, 0.88, -120, -40), 40, -80, "A", "")
    op1 = _mul(mat, op0, ef_pow, 200, -20)
    p_fade = scalar_param(mat, "FadeAlpha", 1.0, 60, 160)
    op_final = _mul(mat, op1, _sat(mat, p_fade, 200, 160), 360, 20)
    mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)

    if tn:
        mat_prop(tex_sample(mat, tn, -300, 320, st_n, uv_rot), "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        mat_prop(tex_sample(mat, tr, -300, 540, st_m, uv_rot), "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("[F4] Upgraded M_Decal_TireRuts with cubic end-fade pow(sat(min(u,1-u)*3.2), 1.8).")


# ---------------------------------------------------------------------------
# 6. Gritty Galvanized Wire-Mesh HESCO Barrier Material Upgrade
# ---------------------------------------------------------------------------
def upgrade_hesco_material() -> None:
    t_bc = import_texture(os.path.join(DECAL_SRC, "T_Kit_Hesco_F4_BC.png"), KIT_TEX_DIR, "T_Kit_Hesco_F4_BC", is_srgb=True)
    t_n = import_texture(os.path.join(DECAL_SRC, "T_Kit_Hesco_F4_N.png"), KIT_TEX_DIR, "T_Kit_Hesco_F4_N", is_srgb=False, is_normal=True, flip_green=False)
    t_orm = import_texture(os.path.join(DECAL_SRC, "T_Kit_Hesco_F4_ORM.png"), KIT_TEX_DIR, "T_Kit_Hesco_F4_ORM", is_srgb=False)

    mi = unreal.EditorAssetLibrary.load_asset(f"{KIT_MAT_DIR}/MI_Kit_Hesco")
    if isinstance(mi, unreal.MaterialInstanceConstant):
        if t_bc:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "BaseColor", t_bc)
        if t_n:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "Normal", t_n)
        if t_orm:
            unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "ORM", t_orm)
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "DustStrength", 0.32)
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", 1.02)
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, "NormalStrength", 1.25)
        unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(0.95, 0.93, 0.89, 1.0))
        unreal.MaterialEditingLibrary.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
        print("[F4] Upgraded MI_Kit_Hesco with gritty galvanized wire-mesh cage + bulging burlap fill.")
    else:
        print(f"WARN: missing {KIT_MAT_DIR}/MI_Kit_Hesco")


# ---------------------------------------------------------------------------
# 7. Dark Wet-Sand Oasis Shoreline Ring Material
# ---------------------------------------------------------------------------
def build_oasis_wet_rim_material() -> unreal.Material | None:
    t_wet = import_texture(os.path.join(DECAL_SRC, "T_Decal_OasisWetRim.png"), DECAL_DIR, "T_Decal_OasisWetRim", is_srgb=True)
    if t_wet:
        t_wet.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        t_wet.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        t_wet.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(t_wet)
    if not t_wet:
        return None

    mat = create_or_reset_material(MAT_DIR, "M_Decal_OasisWetRim")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -640, -80)
    sa = tex_sample(mat, t_wet, -360, -140, st_c, tc)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    p_fade = scalar_param(mat, "FadeAlpha", 1.0, -80, 140)
    op0 = _mul(mat, sa, const1(mat, 0.88, -140, 20), 40, -20, "A", "")
    op_final = _mul(mat, op0, _sat(mat, p_fade, 100, 140), 220, 20)
    mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
    # Damp wet-sand shoreline sheen
    mat_prop(const1(mat, 0.34, 220, 200), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.45, 220, 280), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("[F4] Built M_Decal_OasisWetRim (damp wet-sand shoreline ring).")
    return mat


# ---------------------------------------------------------------------------
# 9a. Brighten M_DesertGround Base Sand (+14% warmer sun-bleached ivory-khaki)
# ---------------------------------------------------------------------------
def brighten_desert_ground_sand() -> None:
    mat = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_DesertGround")
    if not isinstance(mat, unreal.Material):
        print("WARN: M_DesertGround not found")
        return

    updated = False
    if hasattr(unreal.MaterialEditingLibrary, "get_material_expressions"):
        for expr in unreal.MaterialEditingLibrary.get_material_expressions(mat):
            if isinstance(expr, unreal.MaterialExpressionVectorParameter):
                pname = str(expr.get_editor_property("parameter_name"))
                if pname == "SandTint":
                    # +14% warmer sun-bleached ivory-khaki (from 0.82, 0.78, 0.69 -> 0.94, 0.89, 0.78)
                    expr.set_editor_property("default_value", unreal.LinearColor(0.94, 0.89, 0.78, 1.0))
                    updated = True
                elif pname == "PackedDirtTint":
                    expr.set_editor_property("default_value", unreal.LinearColor(0.54, 0.50, 0.43, 1.0))
                elif pname == "GravelTint":
                    expr.set_editor_property("default_value", unreal.LinearColor(0.98, 0.93, 0.82, 1.0))

    if updated:
        unreal.MaterialEditingLibrary.recompile_material(mat)
        unreal.EditorAssetLibrary.save_loaded_asset(mat)
        print("[F4] Brightened M_DesertGround SandTint -> (0.94, 0.89, 0.78) (+14% warmer ivory-khaki).")
    else:
        # Fallback: rebuild cleanly via apply_c4 with patched vec_param defaults
        import apply_c4
        with open(IMPORTED_MANIFEST, "r", encoding="utf-8") as f:
            manifest = json.load(f)
        orig_vp = apply_c4.vec_param

        def _vp_f4(m, name, r, g, b, x, y):
            if name == "SandTint":
                r, g, b = 0.94, 0.89, 0.78
            elif name == "PackedDirtTint":
                r, g, b = 0.54, 0.50, 0.43
            elif name == "GravelTint":
                r, g, b = 0.98, 0.93, 0.82
            return orig_vp(m, name, r, g, b, x, y)

        apply_c4.vec_param = _vp_f4
        try:
            apply_c4.rebuild_desert_ground(manifest)
        finally:
            apply_c4.vec_param = orig_vp
        print("[F4] Rebuilt M_DesertGround with +14% warmer ivory-khaki SandTint.")


# ---------------------------------------------------------------------------
# Level Updates (Tracks, Oasis Shoreline, Sculpted Dune Berms, Golden Daylight, Decals)
# ---------------------------------------------------------------------------
def main() -> None:
    print("=== APPLY F4 START ===")
    reimport_soldier_textures()
    reimport_f4_craters_and_rebuild_rim()
    build_frontline_decals()
    upgrade_tire_ruts_end_fade()
    upgrade_hesco_material()
    m_wet_rim = build_oasis_wet_rim_material()
    brighten_desert_ground_sand()

    # Import SM_DesertDuneBerm with exact complex-as-simple collision + M_DesertGround!
    dune_fbx = os.path.join(MESH_SRC, "SM_DesertDuneBerm.fbx")
    sm_dune = None
    if os.path.isfile(dune_fbx):
        sm_dune = import_static_mesh(
            dune_fbx, MESH_DIR, "SM_DesertDuneBerm",
            nanite=True, build_complex_collision=True,
        )
        m_ground = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_DesertGround")
        if isinstance(sm_dune, unreal.StaticMesh) and m_ground:
            sm_dune.set_material(0, m_ground)
            unreal.EditorAssetLibrary.save_loaded_asset(sm_dune)
            print("[F4] Imported SM_DesertDuneBerm (Nanite + complex collision + M_DesertGround).")

    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    layout = load_layout()
    sampler = TerrainSampler(layout)
    with open(IMPORTED_MANIFEST, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    # Clear prior F4 actors & rigid X-crossing straight courtyard tracks!
    remove_exact = {
        "Decal_Ruts_CompoundCourtyard",
        "Decal_Ruts_CourtyardArc1",
        "Decal_Ruts_CourtyardArc2",
        "Decal_Ruts_CompoundGate",
        "Decal_E3_Rut_ApronToGate1",
        "Decal_E3_Rut_ApronToGate2",
        "Decal_E3_Rut_GateRoad",
        "Decal_E3_Rut_EastApproach",
        "Decal_F4_OasisWetRim",
    }
    removed = 0
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl in remove_exact or lbl.startswith(("Decal_F4_", "HISM_F4_", "DuneBerm_F4_")):
            eas.destroy_actor(act)
            removed += 1
    print(f"[F4] Cleared {removed} old/crossing decals & prior F4 actors.")

    # 5. Gently curved multi-segment convoy tracks sweeping cleanly through East Gate (-136, 11.4)!
    m_ruts = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_TireRuts")
    if m_ruts:
        # Smooth continuous polyline segments curving naturally from Start_Team0 (-114,-18)
        # around to East Gate (-136, 11.4) and sweeping into the compound courtyard without any X-crossing!
        curved_convoy = [
            # Curve from Team 0 apron northward toward East Gate approach
            ("Decal_F4_Rut_ApronCurve1", -114.5, -10.5, 108.0, 1550.0, 400.0),
            ("Decal_F4_Rut_ApronCurve2", -119.5, 0.5, 128.0, 1550.0, 400.0),
            ("Decal_F4_Rut_ApronCurve3", -127.5, 8.2, 156.0, 1550.0, 400.0),
            # Smooth sweep cleanly through East Gate (-136, 11.4) into West Compound courtyard
            ("Decal_F4_Rut_EastGateIn", -136.5, 11.4, 176.0, 1700.0, 410.0),
            ("Decal_F4_Rut_CourtyardSweep1", -147.0, 12.2, 172.0, 1650.0, 405.0),
            ("Decal_F4_Rut_CourtyardSweep2", -157.5, 14.0, 160.0, 1600.0, 395.0),
            # Clean eastbound convoy run heading out from East Gate along DirtRoad_Main
            ("Decal_F4_Rut_RoadEast1", -118.0, 10.6, 2.0, 1900.0, 415.0),
            ("Decal_F4_Rut_RoadEast2", -98.0, 11.4, 6.0, 2000.0, 420.0),
        ]
        for lbl, xm, ym, yaw, ln, wd in curved_convoy:
            _spawn_decal(eas, m_ruts, lbl, "Decals/F4", sampler, xm, ym, yaw, ln, wd)
        print(f"[F4] Placed {len(curved_convoy)} gently curved convoy track segments through East Gate.")

    # 7. Darkened wet-sand shoreline decal ring + extra tight waterline grass/reed tufts around Oasis!
    o = layout["oasis"]
    if m_wet_rim:
        _spawn_decal(
            eas, m_wet_rim, "Decal_F4_OasisWetRim", "Decals/Oasis", sampler,
            float(o["cx"]), float(o["cy"]), 0.0,
            length_cm=float(o["rx"]) * 242.0,
            width_cm=float(o["ry"]) * 242.0,
            depth_cm=600.0,
        )
        print("[F4] Placed Decal_F4_OasisWetRim wet-sand shoreline ring around oasis waterline.")

    grass_paths = [p for p in manifest["props"].get("scrub", []) if "grass" in p.lower()]
    if grass_paths:
        rng = random.Random(4404)
        tight_reeds: dict[str, list] = {}
        for i in range(120):
            a = 2.0 * math.pi * i / 120.0
            r_lo, r_hi = 0.25, 1.45
            for _ in range(10):
                rm = 0.5 * (r_lo + r_hi)
                px = o["cx"] + math.cos(a) * o["rx"] * rm
                py = o["cy"] + math.sin(a) * o["ry"] * rm
                if sampler.height_m(px, py) < o["water_z"]:
                    r_lo = rm
                else:
                    r_hi = rm
            sx = o["cx"] + math.cos(a) * o["rx"] * r_hi
            sy = o["cy"] + math.sin(a) * o["ry"] * r_hi
            nx, ny = math.cos(a), math.sin(a)
            for _ in range(2):
                off = rng.uniform(0.05, 2.35)
                px, py = sx + nx * off, sy + ny * off
                gp = rng.choice(grass_paths)
                sc = rng.uniform(2.2, 4.2)
                pz = sampler.height_m(px, py) - 0.05
                tight_reeds.setdefault(gp, []).append(unreal.Transform(
                    unreal.Vector(px * 100.0, py * 100.0, pz * 100.0),
                    unreal.Rotator(pitch=0.0, yaw=rng.uniform(0, 360), roll=0.0),
                    unreal.Vector(sc, sc, sc * rng.uniform(1.25, 1.85)),
                ))
        for i, (gp, xfs) in enumerate(tight_reeds.items()):
            _add_hism(eas, f"HISM_F4_OasisReeds_{i}", "Scatter/OasisShore", unreal.EditorAssetLibrary.load_asset(gp), xfs, cast_shadow=False, cull_dist=20000)
        print("[F4] Added tight waterline desert grass/reed tufts ringing oasis shoreline.")

    # 8. Subtle low-profile sculpted macro desert dune berms along sector approaches & compound flanks
    #    (strictly clear of roads, HQ pads, gates, compound interior, and oasis pond!)
    if isinstance(sm_dune, unreal.StaticMesh):
        dune_specs = [
            # Compound northern & southern perimeter sand flanks
            ("DuneBerm_F4_CompNorth1", -158.0, -34.0, 12.0, 1.15, 1.05, 0.85),
            ("DuneBerm_F4_CompSouth1", -156.0, 52.0, -16.0, 1.20, 1.10, 0.90),
            ("DuneBerm_F4_CompSW", -202.0, 48.0, 26.0, 1.35, 1.15, 1.05),
            # Midfield wadi shoulders & sector approach embankments
            ("DuneBerm_F4_MidNW", -78.0, -48.0, -28.0, 1.25, 1.10, 0.92),
            ("DuneBerm_F4_MidSW", -72.0, 56.0, 18.0, 1.30, 1.15, 0.95),
            ("DuneBerm_F4_MidNorth", 22.0, -56.0, -12.0, 1.35, 1.20, 0.98),
            ("DuneBerm_F4_MidSouth1", -8.0, 62.0, 8.0, 1.40, 1.18, 1.00),
            ("DuneBerm_F4_MidSouth2", 52.0, 66.0, -20.0, 1.25, 1.10, 0.88),
            # Oasis outer flanking dunes
            ("DuneBerm_F4_OasisWest", -48.0, -172.0, 74.0, 1.30, 1.15, 0.95),
            ("DuneBerm_F4_OasisEast", 74.0, -168.0, -68.0, 1.35, 1.18, 1.02),
            ("DuneBerm_F4_OasisNorth", 16.0, -126.0, 6.0, 1.15, 1.00, 0.78),
            # Refinery outer approach ridges
            ("DuneBerm_F4_RefNorth", 164.0, -68.0, 14.0, 1.30, 1.15, 0.95),
            ("DuneBerm_F4_RefSouth", 168.0, 44.0, -18.0, 1.35, 1.20, 1.00),
            ("DuneBerm_F4_EastFlank", 92.0, 52.0, -32.0, 1.20, 1.05, 0.85),
        ]
        for lbl, xm, ym, yaw, sx, sy, sz in dune_specs:
            zm = sampler.height_m(xm, ym) - 0.06
            act = eas.spawn_actor_from_object(
                sm_dune,
                unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0),
                unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0),
            )
            if act:
                act.set_actor_label(lbl)
                act.set_folder_path("Terrain/DuneBerms")
                act.set_actor_scale3d(unreal.Vector(sx, sy, sz))
        print(f"[F4] Placed {len(dune_specs)} sculpted macro desert dune berms with matching collision.")

    # 9. Sun-Bleached Warm-Khaki Golden Middle East Daylight & Lifted Shadows (Rule 2!)
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "Sun_Afternoon":
            lc = act.get_component_by_class(unreal.DirectionalLightComponent)
            lc.set_editor_property("intensity", 15.5)
            lc.set_editor_property("light_color", unreal.Color(r=255, g=236, b=198, a=255))
            print("[F4] Sun_Afternoon -> intensity=15.5, golden-ivory (255,236,198)")
        elif lbl == "SkyLight_Desert":
            slc = act.get_component_by_class(unreal.SkyLightComponent)
            slc.set_editor_property("intensity", 2.35)
            slc.set_editor_property("light_color", unreal.Color(r=212, g=224, b=242, a=255))
            try:
                slc.set_editor_property("lower_hemisphere_color", unreal.LinearColor(0.42, 0.38, 0.30, 1.0))
            except Exception:
                pass
            print("[F4] SkyLight_Desert -> intensity=2.35, cool sky bounce (212,224,242)")
        elif lbl == "HeightFog_DesertDust":
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            fc.set_editor_property("fog_density", 0.013)
            fc.set_editor_property("start_distance", 2200.0)
            fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.78, 0.70, 0.56, 1.0))
            print("[F4] HeightFog_DesertDust -> density=0.013, start=22m, warm golden haze (0.78,0.70,0.56)")
        elif lbl == "PPV_DesertStorm_Grade":
            s = act.get_editor_property("settings")
            for k, v in [
                ("override_auto_exposure_method", True),
                ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
                ("override_auto_exposure_apply_physical_camera_exposure", True),
                ("auto_exposure_apply_physical_camera_exposure", False),
                ("override_auto_exposure_bias", True),
                ("auto_exposure_bias", 0.22),
                ("override_film_toe", True),
                ("film_toe", 0.36),
                ("override_film_slope", True),
                ("film_slope", 0.88),
                ("override_film_shoulder", True),
                ("film_shoulder", 0.28),
                ("override_color_saturation", True),
                ("color_saturation", unreal.Vector4(0.92, 0.91, 0.90, 1.0)),
                ("override_color_contrast", True),
                ("color_contrast", unreal.Vector4(1.04, 1.04, 1.04, 1.0)),
                ("override_color_gain_highlights", True),
                ("color_gain_highlights", unreal.Vector4(1.02, 1.00, 0.95, 1.0)),
                ("override_color_gain_shadows", True),
                ("color_gain_shadows", unreal.Vector4(0.98, 1.00, 1.03, 1.0)),
            ]:
                try:
                    s.set_editor_property(k, v)
                except Exception:
                    pass
            act.set_editor_property("settings", s)
            print("[F4] PPV_DesertStorm_Grade -> EV=+0.22, sat=0.92, contrast=1.04, warm bleached-khaki balance.")

    # Re-apply receives_decals = False on all non-ground static meshes & new props
    # (keeping Terrain_DesertStorm, DirtRoad_*, CraterRim_*, and DuneBerm_F4_* receiving decals!)
    keep_exact = {"Terrain_DesertStorm", "DirtRoad_Main", "DirtRoad_Oasis"}
    disabled_cnt = 0
    enabled_cnt = 0
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        is_ground = (lbl in keep_exact) or lbl.startswith(("CraterRim_", "DuneBerm_F4_"))
        for c in act.get_components_by_class(unreal.PrimitiveComponent):
            if isinstance(c, (unreal.StaticMeshComponent, unreal.InstancedStaticMeshComponent, unreal.HierarchicalInstancedStaticMeshComponent)):
                try:
                    c.set_editor_property("receives_decals", is_ground)
                    if is_ground:
                        enabled_cnt += 1
                    else:
                        disabled_cnt += 1
                except Exception:
                    pass
    print(f"[F4] receives_decals -> True on {enabled_cnt} ground/road/crater/dune comps, False on {disabled_cnt} structure/prop comps.")

    saved = lvl_sub.save_current_level()
    print(f"[F4] save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    unreal.EditorAssetLibrary.save_directory("/Game/Characters/Soldiers", only_if_is_dirty=True, recursive=True)
    print("=== APPLY F4 END ===")


if __name__ == "__main__":
    main()
