"""Apply Task C4 look/art-director fixes to L_DesertStorm, Desert materials/textures,
Kit material weathering, and Vehicle material roughness/taillight toning.
Strictly Content/ + Tools/coh_slice/ only (NO Source/ edits, NO UBT).
"""
from __future__ import annotations

import json
import math
import os
import random
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import (
    DESERT_ROOT,
    LEVEL_PATH,
    MASK_PATH,
    TerrainSampler,
    const1,
    const3,
    create_or_reset_material,
    import_texture,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    scalar_param,
    tex_sample,
    vec_param,
)

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
DECAL_SRC = os.path.join(GEN_DIR, "decals")
TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"
KIT_MAT_DIR = f"{DESERT_ROOT}/Kit/Materials"
KIT_MESH_DIR = f"{DESERT_ROOT}/Kit/Meshes"
VEH_MAT_DIR = "/Game/Vehicles/Coh/Materials"
IMPORTED_MANIFEST = os.path.join(GEN_DIR, "imported_manifest.json")


def _load_tex(p):
    return unreal.EditorAssetLibrary.load_asset(p) if p else None


def _reimport_c4_textures() -> None:
    mask = import_texture(MASK_PATH, TEX_DIR, "T_DesertStorm_Mask", is_srgb=False)
    if mask:
        mask.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        mask.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        mask.modify()
        unreal.EditorAssetLibrary.save_loaded_asset(mask)

    for stem in ("T_Decal_Crater", "T_Decal_Scorch", "T_Decal_WallGrime"):
        pa = os.path.join(DECAL_SRC, f"{stem}_A.png")
        pn = os.path.join(DECAL_SRC, f"{stem}_N.png")
        pr = os.path.join(DECAL_SRC, f"{stem}_R.png")
        if os.path.isfile(pa):
            t = import_texture(pa, DECAL_DIR, f"{stem}_A", is_srgb=True)
            if t:
                t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
                t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
                t.modify()
                unreal.EditorAssetLibrary.save_loaded_asset(t)
        if os.path.isfile(pn):
            import_texture(pn, DECAL_DIR, f"{stem}_N", is_srgb=False, is_normal=True, flip_green=False)
        if os.path.isfile(pr):
            import_texture(pr, DECAL_DIR, f"{stem}_R", is_srgb=False)
    print("Re-imported C4 mask & decal textures.")


def _world_xy_uv(mat, scale_cm: float, rot_deg: float, x: int, y: int):
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, x, y)
    mxy = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 160, y)
    mxy.set_editor_property("r", True); mxy.set_editor_property("g", True); mxy.set_editor_property("b", False); mxy.set_editor_property("a", False)
    mat_connect(wp, "", mxy, "")
    div = mat_expr(mat, unreal.MaterialExpressionDivide, x + 300, y)
    mat_connect(mxy, "", div, "A"); mat_connect(const1(mat, scale_cm, x + 160, y + 80), "", div, "B")
    if abs(rot_deg) < 0.01:
        return div
    rad = math.radians(rot_deg); cs, sn = math.cos(rad), math.sin(rad)
    mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 440, y - 40)
    mu.set_editor_property("r", True); mu.set_editor_property("g", False); mu.set_editor_property("b", False); mu.set_editor_property("a", False)
    mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 440, y + 40)
    mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
    mat_connect(div, "", mu, ""); mat_connect(div, "", mv, "")
    ucs = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 580, y - 70)
    mat_connect(mu, "", ucs, "A"); mat_connect(const1(mat, cs, x + 440, y - 110), "", ucs, "B")
    vsn = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 580, y - 10)
    mat_connect(mv, "", vsn, "A"); mat_connect(const1(mat, sn, x + 440, y - 10), "", vsn, "B")
    u_out = mat_expr(mat, unreal.MaterialExpressionSubtract, x + 720, y - 50)
    mat_connect(ucs, "", u_out, "A"); mat_connect(vsn, "", u_out, "B")
    usn = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 580, y + 70)
    mat_connect(mu, "", usn, "A"); mat_connect(const1(mat, sn, x + 440, y + 110), "", usn, "B")
    vcs = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 580, y + 130)
    mat_connect(mv, "", vcs, "A"); mat_connect(const1(mat, cs, x + 440, y + 170), "", vcs, "B")
    v_out = mat_expr(mat, unreal.MaterialExpressionAdd, x + 720, y + 90)
    mat_connect(usn, "", v_out, "A"); mat_connect(vcs, "", v_out, "B")
    app = mat_expr(mat, unreal.MaterialExpressionAppendVector, x + 860, y)
    mat_connect(u_out, "", app, "A"); mat_connect(v_out, "", app, "B")
    return app


def _lerp(mat, a, b, alpha, x, y, a_out="", b_out="", al_out=""):
    n = mat_expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    mat_connect(a, a_out, n, "A"); mat_connect(b, b_out, n, "B"); mat_connect(alpha, al_out, n, "Alpha")
    return n


def _mul(mat, a, b, x, y, a_out="", b_out=""):
    n = mat_expr(mat, unreal.MaterialExpressionMultiply, x, y)
    mat_connect(a, a_out, n, "A"); mat_connect(b, b_out, n, "B")
    return n


def _add(mat, a, b, x, y, a_out="", b_out=""):
    n = mat_expr(mat, unreal.MaterialExpressionAdd, x, y)
    mat_connect(a, a_out, n, "A"); mat_connect(b, b_out, n, "B")
    return n


def _sat(mat, a, x, y, a_out=""):
    n = mat_expr(mat, unreal.MaterialExpressionSaturate, x, y)
    mat_connect(a, a_out, n, "")
    return n


def _smooth_range(mat, val, e0, e1, x, y, val_out=""):
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, x, y)
    mat_connect(val, val_out, sub, "A"); mat_connect(const1(mat, e0, x - 110, y + 60), "", sub, "B")
    div = mat_expr(mat, unreal.MaterialExpressionDivide, x + 130, y)
    mat_connect(sub, "", div, "A"); mat_connect(const1(mat, e1 - e0, x, y + 60), "", div, "B")
    return _sat(mat, div, x + 260, y)


def rebuild_desert_ground(manifest: dict) -> None:
    mat = create_or_reset_material(MAT_DIR, "M_DesertGround")
    gt = manifest["ground_textures"]
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    t_sand_c = _load_tex(gt["SandRipples"].get("color"))
    t_sand_n = _load_tex(gt["SandRipples"].get("normal"))
    t_sand_r = _load_tex(gt["SandRipples"].get("rough"))
    t_fine_c = _load_tex(gt["SandFine"].get("color"))
    t_fine_n = _load_tex(gt["SandFine"].get("normal"))
    t_dirt_c = _load_tex(gt["PackedDirt"].get("color"))
    t_dirt_n = _load_tex(gt["PackedDirt"].get("normal"))
    t_dry_c = _load_tex(gt["DryMud"].get("color"))
    t_dry_n = _load_tex(gt["DryMud"].get("normal"))
    t_grav_c = _load_tex(gt["Gravel"].get("color"))
    t_grav_n = _load_tex(gt["Gravel"].get("normal"))
    t_rock_c = _load_tex(gt["RockGray"].get("color"))
    t_rock_n = _load_tex(gt["RockGray"].get("normal"))
    t_mask = _load_tex(f"{TEX_DIR}/T_DesertStorm_Mask")

    uv_sand_near = _world_xy_uv(mat, 620.0, 14.0, -3400, -1400)
    uv_sand_far = _world_xy_uv(mat, 2150.0, -19.0, -3400, -900)
    uv_sand_det = _world_xy_uv(mat, 260.0, 31.0, -3400, -450)
    uv_dirt = _world_xy_uv(mat, 540.0, 7.0, -3400, 150)
    uv_grav = _world_xy_uv(mat, 420.0, -11.0, -3400, 650)
    uv_mud = _world_xy_uv(mat, 460.0, 23.0, -3400, -100)
    uv_rock = _world_xy_uv(mat, 780.0, 5.0, -3400, 1150)

    cam_pos = mat_expr(mat, unreal.MaterialExpressionCameraPositionWS, -2500, -1900)
    w_pos = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -2500, -1750)
    dist = mat_expr(mat, unreal.MaterialExpressionDistance, -2250, -1820)
    mat_connect(cam_pos, "", dist, "A"); mat_connect(w_pos, "", dist, "B")
    dist_fade = _smooth_range(mat, dist, 2800.0, 13500.0, -2050, -1820)

    # Procedural macro variation (no tiling grid!)
    mac_n = mat_expr(mat, unreal.MaterialExpressionNoise, -2000, 1750)
    mac_n.set_editor_property("scale", 0.000095)
    mac_n.set_editor_property("levels", 3)
    mac_n.set_editor_property("output_min", 0.0)
    mac_n.set_editor_property("output_max", 1.0)
    mat_connect(w_pos, "", mac_n, "Position")
    mac_mult = _lerp(mat, const3(mat, 0.80, 0.78, 0.74, -1700, 1900), const3(mat, 1.12, 1.10, 1.06, -1700, 2020), mac_n, -1450, 1840)

    # ---- Bleached Khaki-Ochre Sand (desaturated 42% so ZERO cheeto orange!) ----
    s_near_c = tex_sample(mat, t_sand_c, -2100, -1450, st_c, uv_sand_near)
    s_far_c = tex_sample(mat, t_sand_c, -2100, -1150, st_c, uv_sand_far)
    s_fine_c = tex_sample(mat, t_fine_c, -2100, -850, st_c, uv_sand_det)
    sand_mix = _lerp(mat, s_near_c, s_fine_c, const1(mat, 0.30, -1850, -1100), -1700, -1350, "RGB", "RGB")
    sand_tiled = _lerp(mat, sand_mix, s_far_c, _mul(mat, dist_fade, const1(mat, 0.72, -1700, -1700), -1550, -1700), -1400, -1250, "", "RGB")
    sand_desat = mat_expr(mat, unreal.MaterialExpressionDesaturation, -1240, -1250)
    mat_connect(sand_tiled, "", sand_desat, ""); mat_connect(const1(mat, 0.42, -1380, -1130), "", sand_desat, "Fraction")
    sand_tint = vec_param(mat, "SandTint", 0.82, 0.78, 0.69, -1240, -1440)
    sand_col = _mul(mat, _mul(mat, sand_desat, sand_tint, -1040, -1280), mac_mult, -860, -1220)

    # Sand normals (crisp wind ripples)
    s_near_n = tex_sample(mat, t_sand_n, -2100, -580, st_n, uv_sand_near)
    s_far_n = tex_sample(mat, t_sand_n, -2100, -320, st_n, uv_sand_far)
    s_det_n = tex_sample(mat, t_fine_n, -2100, -60, st_n, uv_sand_det)
    sn_base = _lerp(mat, s_near_n, s_far_n, const1(mat, 0.38, -1850, -400), -1650, -460, "RGB", "RGB")
    one_m = mat_expr(mat, unreal.MaterialExpressionOneMinus, -1850, -150); mat_connect(dist_fade, "", one_m, "")
    det_w = _mul(mat, one_m, const1(mat, 0.40, -1850, -40), -1650, -80)
    det_rg = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1800, 80)
    det_rg.set_editor_property("r", True); det_rg.set_editor_property("g", True); det_rg.set_editor_property("b", False); det_rg.set_editor_property("a", False)
    mat_connect(s_det_n, "RGB", det_rg, "")
    det_xyz = mat_expr(mat, unreal.MaterialExpressionAppendVector, -1330, 20)
    mat_connect(_mul(mat, det_rg, det_w, -1500, 20), "", det_xyz, "A"); mat_connect(const1(mat, 0.0, -1500, 110), "", det_xyz, "B")
    sn_sum = _add(mat, sn_base, det_xyz, -1150, -340)
    sn_xy = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1040, -340)
    sn_xy.set_editor_property("r", True); sn_xy.set_editor_property("g", True); sn_xy.set_editor_property("b", False); sn_xy.set_editor_property("a", False)
    mat_connect(sn_sum, "", sn_xy, "")
    sn_z = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1040, -240)
    sn_z.set_editor_property("r", False); sn_z.set_editor_property("g", False); sn_z.set_editor_property("b", True); sn_z.set_editor_property("a", False)
    mat_connect(sn_sum, "", sn_z, "")
    sn_pk = mat_expr(mat, unreal.MaterialExpressionAppendVector, -780, -320)
    mat_connect(_mul(mat, sn_xy, const1(mat, 1.45, -1040, -440), -900, -380), "", sn_pk, "A"); mat_connect(sn_z, "", sn_pk, "B")
    sand_norm = mat_expr(mat, unreal.MaterialExpressionNormalize, -660, -320); mat_connect(sn_pk, "", sand_norm, "VectorInput")

    # ---- Packed Dirt (desaturated khaki-grey gravel/mud breakup for compound, refinery, HQ aprons) ----
    d_c = tex_sample(mat, t_dirt_c, -2100, 240, st_c, uv_dirt)
    d_n = tex_sample(mat, t_dirt_n, -2100, 500, st_n, uv_dirt)
    d_grav = tex_sample(mat, t_grav_c, -2100, 620, st_c, _world_xy_uv(mat, 380.0, 41.0, -3400, 400))
    d_mud = tex_sample(mat, t_dry_c, -2100, 40, st_c, uv_mud)
    d_mud_n = tex_sample(mat, t_dry_n, -2100, -210, st_n, uv_mud) if t_dry_n else d_n
    d_mix = _lerp(mat, _lerp(mat, d_c, d_grav, const1(mat, 0.44, -1820, 420), -1680, 320, "RGB", "RGB"), d_mud, const1(mat, 0.30, -1700, 140), -1540, 240, "", "RGB")
    d_desat = mat_expr(mat, unreal.MaterialExpressionDesaturation, -1380, 240)
    mat_connect(d_mix, "", d_desat, ""); mat_connect(const1(mat, 0.68, -1540, 340), "", d_desat, "Fraction")
    d_noise = mat_expr(mat, unreal.MaterialExpressionNoise, -1620, 50)
    d_noise.set_editor_property("scale", 0.00055); d_noise.set_editor_property("levels", 3); d_noise.set_editor_property("output_min", 0.0); d_noise.set_editor_property("output_max", 1.0)
    mat_connect(w_pos, "", d_noise, "Position")
    d_val = _lerp(mat, const3(mat, 0.76, 0.75, 0.73, -1420, 20), const3(mat, 1.22, 1.20, 1.16, -1420, 110), d_noise, -1240, 60)
    dirt_col = _mul(mat, _mul(mat, _mul(mat, d_desat, vec_param(mat, "PackedDirtTint", 0.60, 0.58, 0.51, -1400, 390), -1180, 260), d_val, -1040, 220), mac_mult, -900, 240)

    # ---- Gravel (wadi & shore) ----
    g_c = tex_sample(mat, t_grav_c, -2100, 880, st_c, uv_grav)
    g_n = tex_sample(mat, t_grav_n, -2100, 1100, st_n, uv_grav)
    g_desat = mat_expr(mat, unreal.MaterialExpressionDesaturation, -1520, 880)
    mat_connect(g_c, "RGB", g_desat, ""); mat_connect(const1(mat, 0.40, -1680, 960), "", g_desat, "Fraction")
    grav_col = _mul(mat, _mul(mat, g_desat, vec_param(mat, "GravelTint", 0.90, 0.85, 0.74, -1340, 880), -1180, 880), mac_mult, -1020, 880)

    # ---- Rock (ridges & knolls) ----
    r_c = tex_sample(mat, t_rock_c, -2100, 1280, st_c, uv_rock)
    r_n = tex_sample(mat, t_rock_n, -2100, 1480, st_n, uv_rock)
    r_desat = mat_expr(mat, unreal.MaterialExpressionDesaturation, -1520, 1280)
    mat_connect(r_c, "RGB", r_desat, ""); mat_connect(const1(mat, 0.45, -1680, 1360), "", r_desat, "Fraction")
    rock_col = _mul(mat, _mul(mat, r_desat, vec_param(mat, "RockTint", 1.08, 1.02, 0.90, -1340, 1280), -1180, 1280), mac_mult, -1020, 1280)

    # ---- Oasis wet cracked mud bank ----
    mud_col = _mul(mat, d_mud, const3(mat, 0.44, 0.41, 0.34, -1300, -100), -1120, -100, "RGB", "")

    # ---- Splat mask & slopes ----
    tc0 = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1550, -2200)
    mask_tex = tex_sample(mat, t_mask, -1350, -2200, st_m, tc0)
    vnorm = mat_expr(mat, unreal.MaterialExpressionVertexNormalWS, -1550, -2450)
    vn_z = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1350, -2450)
    vn_z.set_editor_property("r", False); vn_z.set_editor_property("g", False); vn_z.set_editor_property("b", True); vn_z.set_editor_property("a", False)
    mat_connect(vnorm, "", vn_z, "")
    slope_rock = mat_expr(mat, unreal.MaterialExpressionOneMinus, -740, -2450)
    mat_connect(_smooth_range(mat, vn_z, 0.72, 0.90, -1180, -2450), "", slope_rock, "")
    slope_grav = mat_expr(mat, unreal.MaterialExpressionOneMinus, -740, -2300)
    mat_connect(_smooth_range(mat, vn_z, 0.88, 0.96, -1180, -2300), "", slope_grav, "")

    w_grav = _sat(mat, _add(mat, mask_tex, _mul(mat, slope_grav, const1(mat, 0.60, -600, -2200), -460, -2260), -300, -2220, "G", ""), -140, -2220)
    w_rock = _sat(mat, _add(mat, mask_tex, slope_rock, -300, -2380, "B", ""), -140, -2380)

    c_sg = _lerp(mat, sand_col, grav_col, w_grav, -520, -900)
    c_sgd = _lerp(mat, c_sg, dirt_col, mask_tex, -280, -680, "", "", "R")
    c_sgdr = _lerp(mat, c_sgd, rock_col, w_rock, -40, -480)
    final_col = _lerp(mat, c_sgdr, mud_col, _mul(mat, mask_tex, const1(mat, 0.88, 0, -140), 160, -180, "A", ""), 360, -320)

    n_sg = _lerp(mat, sand_norm, g_n, w_grav, -520, 120, "", "RGB")
    n_sgd = _lerp(mat, n_sg, d_n, mask_tex, -280, 260, "", "RGB", "R")
    n_sgdr = _lerp(mat, n_sgd, r_n, w_rock, -40, 380, "", "RGB")
    final_norm = _lerp(mat, n_sgdr, d_mud_n, mask_tex, 260, 380, "", "RGB", "A")

    r_sand = tex_sample(mat, t_sand_r, -980, 960, st_m, uv_sand_near) if t_sand_r else const1(mat, 0.92, -980, 960)
    r_s = _lerp(mat, const1(mat, 0.86, -760, 900), const1(mat, 0.97, -760, 980), r_sand, -560, 940, "", "", "R" if t_sand_r else "")
    r_sgd = _lerp(mat, r_s, const1(mat, 0.90, -380, 1020), mask_tex, -220, 940, "", "", "R")
    r_sgdr = _lerp(mat, r_sgd, const1(mat, 0.92, -120, 1040), w_rock, 40, 940)
    final_rough = _lerp(mat, r_sgdr, const1(mat, 0.44, 180, 1040), mask_tex, 360, 940, "", "", "A")

    mat.set_editor_property("used_with_nanite", True)
    mat_prop(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(final_norm, "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(final_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.0, 560, 620), "", unreal.MaterialProperty.MP_METALLIC)
    mat_prop(const1(mat, 0.20, 560, 720), "", unreal.MaterialProperty.MP_SPECULAR)

    rvt_out = mat_expr(mat, unreal.MaterialExpressionRuntimeVirtualTextureOutput, 680, 150)
    mat_connect(final_col, "", rvt_out, "BaseColor")
    mat_connect(final_norm, "", rvt_out, "Normal")
    mat_connect(final_rough, "", rvt_out, "Roughness")
    mat_connect(const1(mat, 0.20, 560, 360), "", rvt_out, "Specular")

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_DesertGround (bleached khaki-ochre + wide wet oasis mud bank + HQ dirt aprons).")


def rebuild_oasis_water() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_OasisWater")
    # Murky natural olive-khaki desert oasis pond with subtle silty roughness variation
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -820, 120)
    wn_r = mat_expr(mat, unreal.MaterialExpressionNoise, -560, 0)
    wn_r.set_editor_property("scale", 0.0014); wn_r.set_editor_property("levels", 3)
    wn_r.set_editor_property("output_min", 0.0); wn_r.set_editor_property("output_max", 1.0)
    mat_connect(wp, "", wn_r, "Position")

    col = _lerp(mat, const3(mat, 0.075, 0.088, 0.060, -320, -240), const3(mat, 0.135, 0.130, 0.092, -320, -140), wn_r, -80, -180)
    rgh = _lerp(mat, const1(mat, 0.07, -320, 10), const1(mat, 0.28, -320, 80), wn_r, -80, 40)
    mat_prop(col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(rgh, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.62, -80, 140), "", unreal.MaterialProperty.MP_SPECULAR)
    mat_prop(const1(mat, 0.0, -80, 210), "", unreal.MaterialProperty.MP_METALLIC)

    wn = mat_expr(mat, unreal.MaterialExpressionNoise, -560, 280)
    wn.set_editor_property("scale", 0.0028); wn.set_editor_property("levels", 2)
    wn.set_editor_property("output_min", -1.0); wn.set_editor_property("output_max", 1.0)
    mat_connect(wp, "", wn, "Position")
    rp = _mul(mat, wn, const1(mat, 0.032, -340, 360), -180, 280)
    rx = mat_expr(mat, unreal.MaterialExpressionAppendVector, -20, 280); mat_connect(rp, "", rx, "A"); mat_connect(rp, "", rx, "B")
    rxyz = mat_expr(mat, unreal.MaterialExpressionAppendVector, 120, 280); mat_connect(rx, "", rxyz, "A"); mat_connect(const1(mat, 1.0, -20, 370), "", rxyz, "B")
    nrm = mat_expr(mat, unreal.MaterialExpressionNormalize, 260, 280); mat_connect(rxyz, "", nrm, "VectorInput")
    mat_prop(nrm, "", unreal.MaterialProperty.MP_NORMAL)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_OasisWater (murky olive-khaki + roughness variation).")


def rebuild_decal(mat_name: str, tex_stem: str, opacity_mul: float, v_tile: float = 1.0, end_fade: bool = False, lifetime: bool = True) -> None:
    ta = _load_tex(f"{DECAL_DIR}/{tex_stem}_A")
    tn = _load_tex(f"{DECAL_DIR}/{tex_stem}_N")
    tr = _load_tex(f"{DECAL_DIR}/{tex_stem}_R")
    mat = create_or_reset_material(MAT_DIR, mat_name)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, -140)
    if abs(v_tile - 1.0) > 0.01:
        tc.set_editor_property("v_tiling", v_tile)
    sa = tex_sample(mat, ta, -460, -240, st_c, tc)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    op = _mul(mat, sa, const1(mat, opacity_mul, -340, -10), -180, -80, "A", "")

    if end_fade:
        tcu = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, 120)
        mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -620, 120)
        mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
        mat_connect(tcu, "", mv, "")
        om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -460, 170); mat_connect(mv, "", om, "")
        mn = mat_expr(mat, unreal.MaterialExpressionMin, -320, 130); mat_connect(mv, "", mn, "A"); mat_connect(om, "", mn, "B")
        op = _mul(mat, op, _sat(mat, _mul(mat, mn, const1(mat, 4.5, -320, 230), -180, 130), -40, 130), 80, -20)

    if lifetime and hasattr(unreal, "MaterialExpressionDecalLifetimeOpacity"):
        dlo = mat_expr(mat, unreal.MaterialExpressionDecalLifetimeOpacity, 80, 150)
        op = _mul(mat, op, dlo, 240, 20)
    mat_prop(op, "", unreal.MaterialProperty.MP_OPACITY)
    if tn:
        mat_prop(tex_sample(mat, tn, -460, 320, st_n, tc), "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        mat_prop(tex_sample(mat, tr, -460, 540, st_m, tc), "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Rebuilt decal {mat_name} (opacity={opacity_mul}, lifetime={lifetime})")


def rebuild_crater_rim_material() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand_c = _load_tex(f"{TEX_DIR}/T_SandRipples_Color")
    t_sand_n = _load_tex(f"{TEX_DIR}/T_SandRipples_Normal")
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -920, -100)
    # Match exact bleached desert sand at outer skirt r > 0.62!
    uv_s = _world_xy_uv(mat, 620.0, 14.0, -1200, -420)
    ts = tex_sample(mat, t_sand_c, -640, -420, st_c, uv_s)
    s_des = mat_expr(mat, unreal.MaterialExpressionDesaturation, -420, -420)
    mat_connect(ts, "RGB", s_des, ""); mat_connect(const1(mat, 0.42, -560, -320), "", s_des, "Fraction")
    sand_col = _mul(mat, s_des, const3(mat, 0.82, 0.78, 0.69, -420, -540), -220, -420)

    # Radial mask 1 at center, 0 at r >= 0.46 (soft feathery transition, NO bullseye ring!)
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, -720, 140)
    mat_connect(tc, "", sub, "A"); mat_connect(const3(mat, 0.5, 0.5, 0.0, -900, 200), "", sub, "B")
    sub_xy = mat_expr(mat, unreal.MaterialExpressionComponentMask, -580, 140)
    sub_xy.set_editor_property("r", True); sub_xy.set_editor_property("g", True); sub_xy.set_editor_property("b", False); sub_xy.set_editor_property("a", False)
    mat_connect(sub, "", sub_xy, "")
    dist = mat_expr(mat, unreal.MaterialExpressionLength, -440, 140); mat_connect(sub_xy, "", dist, "")
    rad_fade = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 140)
    mat_connect(_smooth_range(mat, dist, 0.14, 0.45, -340, 140), "", rad_fade, "")

    sa = tex_sample(mat, ta, -520, -100, st_c, tc)
    w_ash = _mul(mat, sa, rad_fade, 40, 0, "A", "")
    mat_prop(_lerp(mat, sand_col, sa, w_ash, 240, -180, "", "RGB"), "", unreal.MaterialProperty.MP_BASE_COLOR)

    sn_crater = tex_sample(mat, tn, -520, 280, st_n, tc)
    sn_sand = tex_sample(mat, t_sand_n, -520, 480, st_n, uv_s)
    mat_prop(_lerp(mat, sn_sand, sn_crater, rad_fade, 180, 320, "RGB", "RGB"), "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(const1(mat, 0.94, 180, 460), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.16, 180, 530), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_DesertCraterRim (feathered into bleached sand, zero bullseye).")


def tune_kit_and_vehicle_materials() -> None:
    def set_mi(pkg_dir: str, name: str, scalars: dict, vectors: dict):
        mi = unreal.EditorAssetLibrary.load_asset(f"{pkg_dir}/{name}")
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            print(f"WARN: missing MI {pkg_dir}/{name}")
            return
        for k, v in scalars.items():
            unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, k, float(v))
        for k, (r, g, b) in vectors.items():
            unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(r, g, b, 1.0))
        unreal.MaterialEditingLibrary.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
        print(f"  Tuned {name}: {scalars} {vectors}")

    # Weather stark white compound walls & kit pieces into dusty ochre-stucco (ref1)
    set_mi(KIT_MAT_DIR, "MI_Kit_PlasterWhite", {"DustStrength": 0.62, "RoughnessScale": 1.08}, {"Tint": (0.76, 0.72, 0.65)})
    set_mi(KIT_MAT_DIR, "MI_Kit_PlasterRuined", {"DustStrength": 0.72, "RoughnessScale": 1.12}, {"Tint": (0.72, 0.67, 0.60)})
    set_mi(KIT_MAT_DIR, "MI_Kit_MudPlaster", {"DustStrength": 0.56, "RoughnessScale": 1.05}, {"Tint": (0.86, 0.82, 0.74)})
    set_mi(KIT_MAT_DIR, "MI_Kit_ConcreteWall", {"DustStrength": 0.58, "RoughnessScale": 1.06}, {"Tint": (0.80, 0.77, 0.71)})
    set_mi(KIT_MAT_DIR, "MI_Kit_Sandbag", {"DustStrength": 0.44, "RoughnessScale": 1.05}, {"Tint": (0.86, 0.82, 0.72)})
    set_mi(KIT_MAT_DIR, "MI_Kit_Hesco", {"DustStrength": 0.46, "RoughnessScale": 1.05}, {"Tint": (0.84, 0.80, 0.71)})
    set_mi(KIT_MAT_DIR, "MI_Kit_RefineryMetal", {"DustStrength": 0.48, "RoughnessScale": 1.04}, {"Tint": (0.84, 0.80, 0.73)})

    # Mute vehicles & kill bright candy-red taillights
    set_mi(VEH_MAT_DIR, "MI_Veh_US_CARC_Tan", {"RoughnessScale": 1.14, "DustStrength": 0.54}, {"Tint": (0.90, 0.88, 0.84)})
    set_mi(VEH_MAT_DIR, "MI_Veh_OPFOR_OliveSand", {"RoughnessScale": 1.14, "DustStrength": 0.60}, {"Tint": (0.86, 0.84, 0.78)})
    set_mi(VEH_MAT_DIR, "MI_Veh_DetailsAtlas", {"RoughnessScale": 1.12, "DustStrength": 0.34}, {"Tint": (0.60, 0.56, 0.52)})


def lift_scrub_darkness() -> None:
    """Slightly brighten & warm imported searsia scrub materials so they don't read as black dots."""
    for folder in ("/Game/Environment/Desert/Meshes/Props/scrub",):
        if not unreal.EditorAssetLibrary.does_directory_exist(folder):
            continue
        for ap in unreal.EditorAssetLibrary.list_assets(folder, recursive=True, include_folder=False):
            a = unreal.EditorAssetLibrary.load_asset(ap)
            if isinstance(a, unreal.MaterialInstanceConstant):
                try:
                    unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(
                        a, "BaseColorFactor", unreal.LinearColor(1.45, 1.38, 1.22, 1.0)
                    )
                    unreal.MaterialEditingLibrary.update_material_instance(a)
                    unreal.EditorAssetLibrary.save_loaded_asset(a)
                except Exception:
                    pass


def _spawn_decal(eas, mat, label, folder, sampler, xm, ym, yaw, length_cm, width_cm, depth_cm=420.0):
    zm = sampler.height_m(xm, ym)
    da = eas.spawn_actor_from_class(
        unreal.DecalActor,
        unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 35.0),
        unreal.Rotator(pitch=-90.0, yaw=yaw, roll=0.0),
    )
    da.set_actor_label(label)
    da.set_folder_path(folder)
    dc = da.get_component_by_class(unreal.DecalComponent)
    if dc:
        dc.set_decal_material(mat)
        dc.set_editor_property("decal_size", unreal.Vector(depth_cm, width_cm * 0.5, length_cm * 0.5))
        dc.set_editor_property("fade_screen_size", 0.0)


def _add_hism(eas, label, folder, sm, transforms, cast_shadow=True, cull_dist=0):
    if not transforms or not isinstance(sm, unreal.StaticMesh):
        return
    actor = eas.spawn_actor_from_class(unreal.Actor, unreal.Vector(0, 0, 0))
    actor.set_actor_label(label)
    actor.set_folder_path(folder)
    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    params = unreal.AddNewSubobjectParams()
    params.parent_handle = handles[0]
    params.new_class = unreal.HierarchicalInstancedStaticMeshComponent
    nh, fail = sds.add_new_subobject(params)
    if not unreal.SubobjectDataBlueprintFunctionLibrary.is_handle_valid(nh):
        return
    hism = unreal.SubobjectDataBlueprintFunctionLibrary.get_associated_object(
        unreal.SubobjectDataBlueprintFunctionLibrary.get_data(nh)
    )
    hism.set_editor_property("static_mesh", sm)
    hism.set_editor_property("cast_shadow", cast_shadow)
    hism.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
    hism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if cull_dist > 0:
        hism.set_editor_property("instance_start_cull_distance", int(cull_dist * 0.8))
        hism.set_editor_property("instance_end_cull_distance", cull_dist)
    hism.add_instances(transforms, False, True)
    print(f"  HISM {label}: {len(transforms)} instances of {sm.get_name()}")


def update_level_c4(manifest: dict, layout: dict) -> None:
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    sampler = TerrainSampler(layout)

    # Clear prior C4 actors cleanly so script is idempotent
    for act in list(eas.get_all_level_actors()):
        if act.get_actor_label().startswith(("Decal_WallGrime_", "Decal_OasisMud_", "Decal_HQRuts_", "C4_HQProp_", "HISM_C4_")):
            eas.destroy_actor(act)

    # 1. Lighting & PPV (bleached khaki CoH palette, lifted shadows, strong warm ground haze!)
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "SkyLight_Desert":
            slc = act.get_component_by_class(unreal.SkyLightComponent)
            slc.set_editor_property("intensity", 1.85)
            slc.set_editor_property("light_color", unreal.Color(r=224, g=222, b=214, a=255))
            slc.set_editor_property("lower_hemisphere_color", unreal.LinearColor(0.36, 0.33, 0.28, 1.0))
            print("  Updated SkyLight_Desert (intensity=1.85, warm-dusty fill)")
        elif lbl == "HeightFog_DesertDust":
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            fc.set_editor_property("fog_density", 0.022)
            fc.set_editor_property("fog_height_falloff", 0.055)
            fc.set_editor_property("start_distance", 2200.0)
            fc.set_editor_property("fog_max_opacity", 0.80)
            fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.56, 0.52, 0.44, 1.0))
            print("  Updated HeightFog_DesertDust (density=0.022, falloff=0.055, start=22m)")
        elif lbl == "Sun_Afternoon":
            lc = act.get_component_by_class(unreal.DirectionalLightComponent)
            lc.set_editor_property("intensity", 10.2)
            lc.set_editor_property("light_color", unreal.Color(r=255, g=236, b=208, a=255))
        elif lbl == "PPV_DesertStorm_Grade":
            s = act.get_editor_property("settings")
            for k, v in [
                ("override_auto_exposure_method", True),
                ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
                ("override_auto_exposure_apply_physical_camera_exposure", True),
                ("auto_exposure_apply_physical_camera_exposure", False),
                ("override_auto_exposure_bias", True),
                ("auto_exposure_bias", -0.35),
                ("override_film_toe", True),
                ("film_toe", 0.40),
                ("override_film_slope", True),
                ("film_slope", 0.88),
                ("override_film_shoulder", True),
                ("film_shoulder", 0.28),
                ("override_color_saturation", True),
                ("color_saturation", unreal.Vector4(0.74, 0.73, 0.72, 1.0)),
                ("override_color_contrast", True),
                ("color_contrast", unreal.Vector4(1.02, 1.02, 1.02, 1.0)),
                ("override_color_gain_highlights", True),
                ("color_gain_highlights", unreal.Vector4(1.00, 0.99, 0.96, 1.0)),
                ("override_color_gain_shadows", True),
                ("color_gain_shadows", unreal.Vector4(0.95, 0.96, 0.98, 1.0)),
            ]:
                try:
                    s.set_editor_property(k, v)
                except Exception:
                    pass
            act.set_editor_property("settings", s)
            print("  Updated PPV_DesertStorm_Grade (FilmToe=0.40, sat=0.74, EV=-0.35)")

    m_grime = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_WallGrime")
    m_ruts = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_TireRuts")

    # 2. Wall-footing grime decals hugging West Compound walls & houses
    if m_grime:
        wall_grime = [
            ("N1", -165.0, -3.5, 0.0, 1400.0, 420.0),
            ("N2", -144.0, -3.5, 0.0, 1200.0, 420.0),
            ("S1", -163.0, 27.5, 0.0, 1500.0, 420.0),
            ("S2", -146.0, 27.5, 0.0, 1500.0, 420.0),
            ("W1", -173.5, 4.0, 90.0, 1400.0, 420.0),
            ("W2", -173.5, 22.0, 90.0, 1100.0, 420.0),
            ("E1", -136.5, 3.0, 90.0, 1100.0, 420.0),
            ("E2", -136.5, 22.0, 90.0, 1100.0, 420.0),
            ("H2F", -165.0, 2.5, 12.0, 1250.0, 1050.0),
            ("H2R", -164.5, 21.5, 20.0, 1300.0, 1080.0),
            ("H1F", -145.5, 22.0, 0.0, 1320.0, 1060.0),
        ]
        for suf, xm, ym, yaw, ln, wd in wall_grime:
            _spawn_decal(eas, m_grime, f"Decal_WallGrime_{suf}", "Decals/C4", sampler, xm, ym, yaw, ln, wd)
        print(f"  Placed {len(wall_grime)} wall-footing grime decals.")

    # 3. Oasis waterline contour rocks, reeds, brush & mud decals (NO cookie-cutter rim!)
    o = layout["oasis"]
    rng = random.Random(9404)
    shore_pts = []
    for i in range(96):
        a = 2.0 * math.pi * i / 96.0
        # Binary-search exact radius along ray `a` where terrain height crosses water_z!
        r_lo, r_hi = 0.25, 1.45
        for _ in range(10):
            rm = 0.5 * (r_lo + r_hi)
            px = o["cx"] + math.cos(a) * o["rx"] * rm
            py = o["cy"] + math.sin(a) * o["ry"] * rm
            if sampler.height_m(px, py) < o["water_z"]:
                r_lo = rm
            else:
                r_hi = rm
        shore_pts.append((a, o["cx"] + math.cos(a) * o["rx"] * r_hi, o["cy"] + math.sin(a) * o["ry"] * r_hi))

    if m_grime:
        for i in range(0, len(shore_pts), 8):
            a, sx, sy = shore_pts[i]
            _spawn_decal(eas, m_grime, f"Decal_OasisMud_{i}", "Decals/C4", sampler, sx, sy, math.degrees(a) + 90.0, 1150.0, 680.0)

    # Shoreline HISM packs
    rock_paths = manifest["props"].get("rocks", []) + manifest["props"].get("boulders", [])[:3]
    grass_paths = [p for p in manifest["props"].get("scrub", []) if "grass" in p.lower()]
    brush_paths = [p for p in manifest["props"].get("scrub", []) if "searsia_lucida_" in p.lower() and any(k in p.lower() for k in ("_e", "_f", "_g", "_d"))]

    shore_rock_xfs: dict[str, list] = {}
    shore_reed_xfs: dict[str, list] = {}
    shore_brush_xfs: dict[str, list] = {}
    for a, sx, sy in shore_pts:
        nx, ny = math.cos(a), math.sin(a)
        # Rocks & pebbles hugging waterline (-0.5m..+3.5m outward)
        if rock_paths:
            for _ in range(2):
                off = rng.uniform(-0.4, 3.6)
                px, py = sx + nx * off, sy + ny * off
                rp = rng.choice(rock_paths)
                sc = rng.uniform(0.6, 1.8) if "boulder" not in rp.lower() else rng.uniform(0.28, 0.72)
                pz = sampler.height_m(px, py) - 0.16 * sc
                shore_rock_xfs.setdefault(rp, []).append(unreal.Transform(
                    unreal.Vector(px * 100.0, py * 100.0, pz * 100.0),
                    unreal.Rotator(pitch=rng.uniform(-12, 12), yaw=rng.uniform(0, 360), roll=rng.uniform(-12, 12)),
                    unreal.Vector(sc, sc, sc * rng.uniform(0.65, 1.0)),
                ))
        # Reeds / grass tufts right along waterline edge (+0.1..+4.2 m outward)
        if grass_paths:
            for _ in range(3):
                off = rng.uniform(0.1, 4.4)
                px, py = sx + nx * off, sy + ny * off
                gp = rng.choice(grass_paths)
                sc = rng.uniform(1.8, 3.6)
                pz = sampler.height_m(px, py) - 0.04
                shore_reed_xfs.setdefault(gp, []).append(unreal.Transform(
                    unreal.Vector(px * 100.0, py * 100.0, pz * 100.0),
                    unreal.Rotator(pitch=0.0, yaw=rng.uniform(0, 360), roll=0.0),
                    unreal.Vector(sc, sc, sc * rng.uniform(1.1, 1.7)),
                ))
        # Dry scrub tucked slightly further back (+2.2..+7.5 m)
        if brush_paths and rng.random() < 0.42:
            off = rng.uniform(2.2, 7.5)
            px, py = sx + nx * off, sy + ny * off
            bp = rng.choice(brush_paths)
            sc = rng.uniform(0.65, 1.25)
            pz = sampler.height_m(px, py) - 0.06
            shore_brush_xfs.setdefault(bp, []).append(unreal.Transform(
                unreal.Vector(px * 100.0, py * 100.0, pz * 100.0),
                unreal.Rotator(pitch=rng.uniform(-4, 4), yaw=rng.uniform(0, 360), roll=rng.uniform(-4, 4)),
                unreal.Vector(sc, sc, sc),
            ))

    for i, (p, xfs) in enumerate(shore_rock_xfs.items()):
        _add_hism(eas, f"HISM_C4_ShoreRocks_{i}", "Scatter/OasisShore", unreal.EditorAssetLibrary.load_asset(p), xfs, cast_shadow=True, cull_dist=26000)
    for i, (p, xfs) in enumerate(shore_reed_xfs.items()):
        _add_hism(eas, f"HISM_C4_ShoreReeds_{i}", "Scatter/OasisShore", unreal.EditorAssetLibrary.load_asset(p), xfs, cast_shadow=False, cull_dist=18000)
    for i, (p, xfs) in enumerate(shore_brush_xfs.items()):
        _add_hism(eas, f"HISM_C4_ShoreBrush_{i}", "Scatter/OasisShore", unreal.EditorAssetLibrary.load_asset(p), xfs, cast_shadow=True, cull_dist=22000)

    # 4. HQ apron perimeter props + 16 radiating convoy tire/tank track ruts at BOTH start pads!
    hq_props = [
        # Team 0 (-114, -18) outer perimeter ring (keeps center 20m clear for SpawnStartingBase!)
        ("SM_Sandbag_Curved", -114.0 + 23.0, -18.0 - 12.0, 165.0),
        ("SM_Sandbag_Curved", -114.0 + 23.0, -18.0 + 13.0, 195.0),
        ("SM_Prop_DrumCluster", -114.0 - 14.0, -18.0 + 21.0, 22.0),
        ("SM_Prop_AmmoCrates", -114.0 + 16.0, -18.0 + 21.0, 14.0),
        ("SM_Prop_PalletJerrycans", -114.0 + 12.0, -18.0 - 20.0, -35.0),
        ("SM_Prop_TirePile", -114.0 - 18.0, -18.0 - 14.0, 48.0),
        # Team 1 (104, -12) outer perimeter ring
        ("SM_Sandbag_Curved", 104.0 - 23.0, -12.0 - 11.0, 12.0),
        ("SM_Sandbag_Curved", 104.0 - 23.0, -12.0 + 14.0, -15.0),
        ("SM_Prop_DrumCluster", 104.0 + 14.0, -12.0 + 22.0, 140.0),
        ("SM_Prop_AmmoCrates", 104.0 - 15.0, -12.0 + 22.0, 82.0),
        ("SM_Prop_PalletJerrycans", 104.0 - 14.0, -12.0 - 20.0, 40.0),
        ("SM_Prop_TirePile", 104.0 + 12.0, -12.0 - 21.0, 108.0),
    ]
    for idx, (mname, px, py, pyaw) in enumerate(hq_props):
        sm = unreal.EditorAssetLibrary.load_asset(f"{KIT_MESH_DIR}/{mname}")
        if isinstance(sm, unreal.StaticMesh):
            pz = sampler.height_m(px, py) - 0.04
            pa = eas.spawn_actor_from_object(sm, unreal.Vector(px * 100.0, py * 100.0, pz * 100.0), unreal.Rotator(pitch=0.0, yaw=pyaw, roll=0.0))
            if pa:
                pa.set_actor_label(f"C4_HQProp_{idx}")
                pa.set_folder_path("Kit/HQAprons")

    if m_ruts:
        hq_ruts = [
            # Radiating from Start_Team0 (-114, -18)
            (-114, -18, 0, 2600, 440), (-118, -10, -28, 2500, 440), (-125, -4, -52, 2400, 440),
            (-100, -16, 14, 2800, 450), (-96, -28, -22, 2600, 430), (-102, -4, 34, 2500, 430),
            (-126, -24, 18, 2200, 420), (-84, -14, 8, 2800, 440),
            # Radiating from Start_Team1 (104, -12)
            (104, -12, 0, 2600, 440), (116, -12, 12, 2600, 440), (92, -14, -18, 2700, 440),
            (88, -2, 24, 2500, 440), (114, 2, -32, 2300, 420), (86, -26, -38, 2400, 430),
            (72, -8, 12, 2700, 440), (118, -22, -14, 2200, 420),
        ]
        for i, (rx, ry, yaw, ln, wd) in enumerate(hq_ruts):
            _spawn_decal(eas, m_ruts, f"Decal_HQRuts_{i}", "Decals/C4", sampler, float(rx), float(ry), float(yaw), float(ln), float(wd))
        print(f"  Placed {len(hq_ruts)} convoy rut decals radiating from both HQ aprons.")

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)


def main() -> None:
    print("=== APPLY C4 START ===")
    with open(IMPORTED_MANIFEST, "r", encoding="utf-8") as f:
        manifest = json.load(f)
    layout = load_layout()
    _reimport_c4_textures()
    rebuild_desert_ground(manifest)
    rebuild_oasis_water()
    rebuild_decal("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.80, lifetime=True)
    rebuild_decal("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.56, lifetime=True)
    rebuild_decal("M_Decal_TireRuts", "T_Decal_TireRuts", opacity_mul=0.72, v_tile=2.4, end_fade=True, lifetime=True)
    rebuild_decal("M_Decal_WallGrime", "T_Decal_WallGrime", opacity_mul=0.68, lifetime=False)
    rebuild_crater_rim_material()
    tune_kit_and_vehicle_materials()
    lift_scrub_darkness()
    update_level_c4(manifest, layout)
    print("=== APPLY C4 END ===")


if __name__ == "__main__":
    main()
