"""Build /Game/Maps/Slice/L_DesertStorm headlessly via UE 5.8 Python.

Creates:
  - /Game/Environment/Desert/RVT_DesertGround (RuntimeVirtualTexture asset)
  - /Game/Environment/Desert/Materials/M_DesertGround (auto-blend sand/dirt/gravel/rock + 2-scale ripples
    + distance blend + macro variation + detail normal + RVT write path)
  - /Game/Environment/Desert/Materials/M_OasisWater
  - /Game/Environment/Desert/Materials/M_DirtRoadRibbon
  - /Game/Environment/Desert/Materials/M_Decal_{Crater,Scorch,TireRuts,OilStain}
  - /Game/Environment/Desert/PCG/PCG_DesertScatter (PCGGraph asset)
  - /Game/Maps/Slice/L_DesertStorm:
      Nanite terrain mesh (505x505 from 1009x1009 heightmap), RVT Volume, Oasis Pond,
      Dirt Road spline + ribbons, Sun/Sky/Fog/Cloud/Manual-Exposure PPV rig,
      PCGVolume + deterministic baked HISM scatter (boulders/cliffs, pebbles/rocks, clustered dry scrub, oasis palms),
      13 ground decals (tire ruts, craters/scorches, oil stains),
      PlayerStart, RefCam_1 (~45°), RefCam_2 (~20°), RefCam_Overview, RefCam_Oasis.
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
    TerrainSampler,
    const1,
    const3,
    create_or_reset_material,
    ensure_dir,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    scalar_param,
    tex_sample,
    vec_param,
)

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
MAT_DIR = f"{DESERT_ROOT}/Materials"
PCG_DIR = f"{DESERT_ROOT}/PCG"
IMPORTED_MANIFEST = os.path.join(GEN_DIR, "imported_manifest.json")

# Tunable look parameters (Iteration 3: CoH MW3 exposure, cool shadows, warm dust haze)
SUN_PITCH = -35.0
SUN_YAW = -54.0
SUN_INTENSITY = 11.0
SUN_COLOR = unreal.Color(r=255, g=228, b=192, a=255)
SKY_INTENSITY = 1.10
SKY_COLOR = unreal.Color(r=206, g=224, b=250, a=255)
FOG_DENSITY = 0.0115
FOG_FALLOFF = 0.085
FOG_START_CM = 4500.0
FOG_COLOR = unreal.LinearColor(0.58, 0.52, 0.43, 1.0)
EXPOSURE_BIAS = -0.50  # Manual EV stops: iter2 (+0.55) clipped white walls & sandbags; -0.50 restores gritty ochre!


def load_manifest() -> dict:
    with open(IMPORTED_MANIFEST, "r", encoding="utf-8") as f:
        return json.load(f)


def load_tex(path: str | None) -> unreal.Texture2D | None:
    if not path:
        return None
    return unreal.EditorAssetLibrary.load_asset(path)


def create_rvt_asset() -> unreal.RuntimeVirtualTexture:
    ensure_dir(DESERT_ROOT)
    rvt_path = f"{DESERT_ROOT}/RVT_DesertGround"
    if unreal.EditorAssetLibrary.does_asset_exist(rvt_path):
        rvt = unreal.EditorAssetLibrary.load_asset(rvt_path)
    else:
        factory = unreal.RuntimeVirtualTextureFactory()
        rvt = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "RVT_DesertGround", DESERT_ROOT, unreal.RuntimeVirtualTexture, factory
        )
    try:
        rvt.set_editor_property(
            "material_type", unreal.RuntimeVirtualTextureMaterialType.BASE_COLOR_NORMAL_ROUGHNESS
        )
    except Exception as e:
        print(f"WARN: rvt material_type: {e}")
    for prop, val in [("tile_count", 10), ("tile_size", 512), ("tile_border_size", 4), ("continuous_update", False)]:
        try:
            rvt.set_editor_property(prop, val)
        except Exception:
            pass
    unreal.EditorAssetLibrary.save_loaded_asset(rvt)
    print(f"RVT asset ready: {rvt.get_path_name()}")
    return rvt


def _world_xy_uv(mat, scale_cm: float, rot_deg: float, x: int, y: int):
    """Build world-space XY UV divided by scale_cm and optionally rotated."""
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, x, y)
    mask_xy = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 180, y)
    mask_xy.set_editor_property("r", True)
    mask_xy.set_editor_property("g", True)
    mask_xy.set_editor_property("b", False)
    mask_xy.set_editor_property("a", False)
    mat_connect(wp, "", mask_xy, "")

    div_scale = mat_expr(mat, unreal.MaterialExpressionDivide, x + 320, y)
    c_scale = const1(mat, scale_cm, x + 180, y + 90)
    mat_connect(mask_xy, "", div_scale, "A")
    mat_connect(c_scale, "", div_scale, "B")

    if abs(rot_deg) < 0.01:
        return div_scale

    rad = math.radians(rot_deg)
    cs, sn = math.cos(rad), math.sin(rad)
    # Custom Rotator: U' = U*cs - V*sn, V' = U*sn + V*cs
    mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 460, y - 40)
    mu.set_editor_property("r", True); mu.set_editor_property("g", False); mu.set_editor_property("b", False); mu.set_editor_property("a", False)
    mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, x + 460, y + 40)
    mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
    mat_connect(div_scale, "", mu, "")
    mat_connect(div_scale, "", mv, "")

    # U*cs - V*sn
    ucs = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 600, y - 80)
    mat_connect(mu, "", ucs, "A"); mat_connect(const1(mat, cs, x + 460, y - 120), "", ucs, "B")
    vsn = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 600, y - 10)
    mat_connect(mv, "", vsn, "A"); mat_connect(const1(mat, sn, x + 460, y - 10), "", vsn, "B")
    u_out = mat_expr(mat, unreal.MaterialExpressionSubtract, x + 740, y - 60)
    mat_connect(ucs, "", u_out, "A"); mat_connect(vsn, "", u_out, "B")

    # U*sn + V*cs
    usn = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 600, y + 70)
    mat_connect(mu, "", usn, "A"); mat_connect(const1(mat, sn, x + 460, y + 110), "", usn, "B")
    vcs = mat_expr(mat, unreal.MaterialExpressionMultiply, x + 600, y + 140)
    mat_connect(mv, "", vcs, "A"); mat_connect(const1(mat, cs, x + 460, y + 180), "", vcs, "B")
    v_out = mat_expr(mat, unreal.MaterialExpressionAdd, x + 740, y + 100)
    mat_connect(usn, "", v_out, "A"); mat_connect(vcs, "", v_out, "B")

    app = mat_expr(mat, unreal.MaterialExpressionAppendVector, x + 880, y)
    mat_connect(u_out, "", app, "A"); mat_connect(v_out, "", app, "B")
    return app


def _lerp(mat, a, b, alpha, x: int, y: int, a_out: str = "RGB", b_out: str = "RGB", al_out: str = ""):
    n = mat_expr(mat, unreal.MaterialExpressionLinearInterpolate, x, y)
    mat_connect(a, a_out, n, "A")
    mat_connect(b, b_out, n, "B")
    mat_connect(alpha, al_out, n, "Alpha")
    return n


def _mul(mat, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    n = mat_expr(mat, unreal.MaterialExpressionMultiply, x, y)
    mat_connect(a, a_out, n, "A")
    mat_connect(b, b_out, n, "B")
    return n


def _add(mat, a, b, x: int, y: int, a_out: str = "", b_out: str = ""):
    n = mat_expr(mat, unreal.MaterialExpressionAdd, x, y)
    mat_connect(a, a_out, n, "A")
    mat_connect(b, b_out, n, "B")
    return n


def _saturate(mat, a, x: int, y: int, a_out: str = ""):
    n = mat_expr(mat, unreal.MaterialExpressionSaturate, x, y)
    mat_connect(a, a_out, n, "")
    return n


def _smooth_range(mat, val, edge0: float, edge1: float, x: int, y: int, val_out: str = ""):
    """Compute saturate((val - edge0) / (edge1 - edge0)) cleanly."""
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, x, y)
    mat_connect(val, val_out, sub, "A")
    mat_connect(const1(mat, edge0, x - 120, y + 70), "", sub, "B")
    div = mat_expr(mat, unreal.MaterialExpressionDivide, x + 140, y)
    mat_connect(sub, "", div, "A")
    mat_connect(const1(mat, edge1 - edge0, x, y + 70), "", div, "B")
    return _saturate(mat, div, x + 280, y)


def build_desert_ground_material(manifest: dict, rvt: unreal.RuntimeVirtualTexture) -> unreal.Material:
    mat = create_or_reset_material(MAT_DIR, "M_DesertGround")
    gt = manifest["ground_textures"]
    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_lin = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    t_sand_c = load_tex(gt["SandRipples"].get("color"))
    t_sand_n = load_tex(gt["SandRipples"].get("normal"))
    t_sand_r = load_tex(gt["SandRipples"].get("rough"))
    t_fine_c = load_tex(gt["SandFine"].get("color"))
    t_fine_n = load_tex(gt["SandFine"].get("normal"))
    t_dirt_c = load_tex(gt["PackedDirt"].get("color"))
    t_dirt_n = load_tex(gt["PackedDirt"].get("normal"))
    t_dirt_r = load_tex(gt["PackedDirt"].get("rough"))
    t_grav_c = load_tex(gt["Gravel"].get("color"))
    t_grav_n = load_tex(gt["Gravel"].get("normal"))
    t_rock_c = load_tex(gt["RockGray"].get("color"))
    t_rock_n = load_tex(gt["RockGray"].get("normal"))
    t_mask = load_tex(manifest.get("mask_texture"))

    # World-space UVs (scales in cm!)
    uv_sand_near = _world_xy_uv(mat, 620.0, 14.0, -3400, -1400)     # ~6.2 m ripples
    uv_sand_far = _world_xy_uv(mat, 2150.0, -19.0, -3400, -900)     # ~21.5 m broad drift ripples (kills tiling!)
    uv_sand_detail = _world_xy_uv(mat, 260.0, 31.0, -3400, -450)    # ~2.6 m close-up grain/micro ripples
    uv_dirt = _world_xy_uv(mat, 540.0, 7.0, -3400, 150)
    uv_gravel = _world_xy_uv(mat, 420.0, -11.0, -3400, 650)
    uv_rock = _world_xy_uv(mat, 780.0, 5.0, -3400, 1150)
    uv_macro_a = _world_xy_uv(mat, 14500.0, 23.0, -3400, 1650)      # ~145 m macro hue variation
    uv_macro_b = _world_xy_uv(mat, 33000.0, -37.0, -3400, 2000)     # ~330 m large desert patches

    # Distance-based fade (0 near camera, 1 beyond 130 m)
    cam_pos = mat_expr(mat, unreal.MaterialExpressionCameraPositionWS, -2500, -1900)
    w_pos = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -2500, -1750)
    dist = mat_expr(mat, unreal.MaterialExpressionDistance, -2250, -1820)
    mat_connect(cam_pos, "", dist, "A")
    mat_connect(w_pos, "", dist, "B")
    dist_fade = _smooth_range(mat, dist, 2800.0, 13500.0, -2050, -1820)

    # ---- Sand: two-scale blend + macro variation + ochre palette tint ----
    s_near_c = tex_sample(mat, t_sand_c, -2100, -1450, st_color, uv_sand_near)
    s_far_c = tex_sample(mat, t_sand_c, -2100, -1150, st_color, uv_sand_far)
    s_fine_c = tex_sample(mat, t_fine_c, -2100, -850, st_color, uv_sand_detail)
    # Near mix: 72% ripples + 28% fine sand so ripples pop cleanly without looking harsh
    sand_mix_near = _lerp(mat, s_near_c, s_fine_c, const1(mat, 0.28, -1850, -1100), -1700, -1350, "RGB", "RGB", "")
    # Far blend eliminates tiling across dunes
    sand_tiled = _lerp(mat, sand_mix_near, s_far_c, _mul(mat, dist_fade, const1(mat, 0.72, -1700, -1700), -1550, -1700), -1350, -1250, "", "RGB", "")

    # Macro variation (pure procedural world-space Noise -> ZERO tile grid seams!)
    mac_noise = mat_expr(mat, unreal.MaterialExpressionNoise, -1950, 1750)
    mac_noise.set_editor_property("scale", 0.000095)
    mac_noise.set_editor_property("levels", 3)
    mac_noise.set_editor_property("output_min", 0.0)
    mac_noise.set_editor_property("output_max", 1.0)
    mac_wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -2180, 1750)
    mat_connect(mac_wp, "", mac_noise, "Position")
    mac_mult = _lerp(
        mat,
        const3(mat, 0.78, 0.74, 0.68, -1620, 1940),
        const3(mat, 1.14, 1.10, 1.04, -1620, 2060),
        mac_noise,
        -1380,
        1860,
        "",
        "",
        "",
    )

    # Tint sand to CoH MW3 desaturated khaki-ochre (not orange/peach!)
    sand_tint = vec_param(mat, "SandTint", 0.80, 0.73, 0.61, -1350, -1480)
    sand_col = _mul(mat, _mul(mat, sand_tiled, sand_tint, -1120, -1320), mac_mult, -940, -1250)

    # Sand normals: two-scale ripples + subtle close detail normal
    s_near_n = tex_sample(mat, t_sand_n, -2100, -580, st_norm, uv_sand_near)
    s_far_n = tex_sample(mat, t_sand_n, -2100, -320, st_norm, uv_sand_far)
    s_det_n = tex_sample(mat, t_fine_n, -2100, -60, st_norm, uv_sand_detail)
    # Mix near & far ripple normals so ripples flow organically without repetition
    sn_base = _lerp(mat, s_near_n, s_far_n, const1(mat, 0.38, -1850, -400), -1650, -460, "RGB", "RGB", "")
    # Add close-up detail normal (fade out with distance)
    one_m = mat_expr(mat, unreal.MaterialExpressionOneMinus, -1850, -150)
    mat_connect(dist_fade, "", one_m, "")
    det_strength = _mul(mat, one_m, const1(mat, 0.42, -1850, -40), -1650, -80)
    det_rg = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1800, 80)
    det_rg.set_editor_property("r", True); det_rg.set_editor_property("g", True); det_rg.set_editor_property("b", False); det_rg.set_editor_property("a", False)
    mat_connect(s_det_n, "RGB", det_rg, "")
    det_xy = _mul(mat, det_rg, det_strength, -1500, 20)
    det_xyz = mat_expr(mat, unreal.MaterialExpressionAppendVector, -1330, 20)
    mat_connect(det_xy, "", det_xyz, "A")
    mat_connect(const1(mat, 0.0, -1500, 120), "", det_xyz, "B")
    sand_n_sum = _add(mat, sn_base, det_xyz, -1150, -340)
    # Boost wind-ripple normal relief slightly so ripples read boldly at RTS height
    sn_boost_xy = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1040, -340)
    sn_boost_xy.set_editor_property("r", True); sn_boost_xy.set_editor_property("g", True); sn_boost_xy.set_editor_property("b", False); sn_boost_xy.set_editor_property("a", False)
    mat_connect(sand_n_sum, "", sn_boost_xy, "")
    sn_b_z = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1040, -240)
    sn_b_z.set_editor_property("r", False); sn_b_z.set_editor_property("g", False); sn_b_z.set_editor_property("b", True); sn_b_z.set_editor_property("a", False)
    mat_connect(sand_n_sum, "", sn_b_z, "")
    sn_scaled_xy = _mul(mat, sn_boost_xy, const1(mat, 1.55, -1040, -440), -900, -380)
    sn_packed = mat_expr(mat, unreal.MaterialExpressionAppendVector, -780, -320)
    mat_connect(sn_scaled_xy, "", sn_packed, "A"); mat_connect(sn_b_z, "", sn_packed, "B")
    sand_norm = mat_expr(mat, unreal.MaterialExpressionNormalize, -660, -320)
    mat_connect(sn_packed, "", sand_norm, "VectorInput")

    # ---- Packed Dirt (compound plateau, refinery apron, roads — desaturated khaki-grey w/ gravel & dust breakup like ref1!) ----
    t_drymud_c = load_tex(gt["DryMud"].get("color"))
    d_c = tex_sample(mat, t_dirt_c, -2100, 240, st_color, uv_dirt)
    d_n = tex_sample(mat, t_dirt_n, -2100, 500, st_norm, uv_dirt)
    d_r = tex_sample(mat, t_dirt_r, -2100, 720, st_lin, uv_dirt) if t_dirt_r else const1(mat, 0.88, -2100, 720)
    d_grav_c = tex_sample(mat, t_grav_c, -2100, 620, st_color, _world_xy_uv(mat, 380.0, 41.0, -3400, 400))
    d_dry_c = tex_sample(mat, t_drymud_c, -2100, 40, st_color, _world_xy_uv(mat, 680.0, -17.0, -3400, -100)) if t_drymud_c else d_c
    # Desaturate reddish brown_mud_dry strongly, mix gravel + dry silt for value breakup
    d_mix1 = _lerp(mat, d_c, d_grav_c, const1(mat, 0.42, -1820, 420), -1680, 320, "RGB", "RGB", "")
    d_mix2 = _lerp(mat, d_mix1, d_dry_c, const1(mat, 0.30, -1700, 140), -1540, 240, "", "RGB", "")
    d_desat = mat_expr(mat, unreal.MaterialExpressionDesaturation, -1380, 240)
    mat_connect(d_mix2, "", d_desat, "")
    mat_connect(const1(mat, 0.62, -1540, 340), "", d_desat, "Fraction")
    # Medium-scale dirt value breakup Noise (~18 m scale) so courtyard is never flat!
    d_noise = mat_expr(mat, unreal.MaterialExpressionNoise, -1620, 50)
    d_noise.set_editor_property("scale", 0.00055)
    d_noise.set_editor_property("levels", 3)
    d_noise.set_editor_property("output_min", 0.0)
    d_noise.set_editor_property("output_max", 1.0)
    d_wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -1820, 50)
    mat_connect(d_wp, "", d_noise, "Position")
    d_val = _lerp(mat, const3(mat, 0.72, 0.72, 0.70, -1420, 20), const3(mat, 1.24, 1.22, 1.18, -1420, 110), d_noise, -1240, 60, "", "", "")
    dirt_tint = vec_param(mat, "PackedDirtTint", 0.62, 0.59, 0.50, -1400, 390)
    dirt_col = _mul(mat, _mul(mat, _mul(mat, d_desat, dirt_tint, -1180, 260), d_val, -1040, 220), mac_mult, -900, 240)

    # ---- Gravel (wadi bed & talus — warm dusty grey-ochre!) ----
    g_c = tex_sample(mat, t_grav_c, -2100, 880, st_color, uv_gravel)
    g_n = tex_sample(mat, t_grav_n, -2100, 1100, st_norm, uv_gravel)
    grav_tint = vec_param(mat, "GravelTint", 0.96, 0.85, 0.68, -1500, 880)
    grav_col = _mul(mat, _mul(mat, g_c, grav_tint, -1250, 880, "RGB", ""), mac_mult, -1020, 880)

    # ---- Rock (ridges, knolls, steep slopes — weathered buff sandstone/slate!) ----
    r_c = tex_sample(mat, t_rock_c, -2100, 1280, st_color, uv_rock)
    r_n = tex_sample(mat, t_rock_n, -2100, 1480, st_norm, uv_rock)
    rock_tint = vec_param(mat, "RockTint", 1.15, 1.00, 0.80, -1500, 1280)
    rock_col = _mul(mat, _mul(mat, r_c, rock_tint, -1250, 1280, "RGB", ""), mac_mult, -1020, 1280)

    # ---- Splat Mask (UV0 = [0..1] exact terrain map) ----
    tc0 = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1550, -2200)
    mask_tex = tex_sample(mat, t_mask, -1350, -2200, st_lin, tc0)

    # Slope factor from VertexNormalWS.Z: 0 = flat, 1 = steep rock (>~24°)
    vnorm = mat_expr(mat, unreal.MaterialExpressionVertexNormalWS, -1550, -2450)
    vn_z = mat_expr(mat, unreal.MaterialExpressionComponentMask, -1350, -2450)
    vn_z.set_editor_property("r", False); vn_z.set_editor_property("g", False); vn_z.set_editor_property("b", True); vn_z.set_editor_property("a", False)
    mat_connect(vnorm, "", vn_z, "")
    # slope_rock = 1 - saturate((vn_z - 0.72) / 0.18)
    flat_factor = _smooth_range(mat, vn_z, 0.72, 0.90, -1180, -2450)
    slope_rock = mat_expr(mat, unreal.MaterialExpressionOneMinus, -740, -2450)
    mat_connect(flat_factor, "", slope_rock, "")
    # gentle gravel slope (> ~12°)
    g_flat = _smooth_range(mat, vn_z, 0.88, 0.96, -1180, -2300)
    slope_gravel = mat_expr(mat, unreal.MaterialExpressionOneMinus, -740, -2300)
    mat_connect(g_flat, "", slope_gravel, "")

    w_gravel = _saturate(mat, _add(mat, mask_tex, _mul(mat, slope_gravel, const1(mat, 0.65, -600, -2200), -460, -2260), -300, -2220, "G", ""), -140, -2220)
    w_rock = _saturate(mat, _add(mat, mask_tex, slope_rock, -300, -2380, "B", ""), -140, -2380)

    # ---- Layer compositing: Sand -> Gravel -> Packed Dirt -> Rock -> Oasis Dampness ----
    c_sg = _lerp(mat, sand_col, grav_col, w_gravel, -520, -900, "", "", "")
    c_sgd = _lerp(mat, c_sg, dirt_col, mask_tex, -280, -680, "", "", "R")
    c_sgdr = _lerp(mat, c_sgd, rock_col, w_rock, -40, -480, "", "", "")
    # Oasis dampness (mask A): darker wet silt rim around pond
    damp_col = _mul(mat, c_sgdr, const3(mat, 0.56, 0.53, 0.45, -40, -250), 160, -350)
    final_col = _lerp(mat, c_sgdr, damp_col, _mul(mat, mask_tex, const1(mat, 0.82, 0, -140), 160, -180, "A", ""), 360, -320, "", "", "")

    # Normals composite
    n_sg = _lerp(mat, sand_norm, g_n, w_gravel, -520, 120, "", "RGB", "")
    n_sgd = _lerp(mat, n_sg, d_n, mask_tex, -280, 260, "", "RGB", "R")
    final_norm = _lerp(mat, n_sgd, r_n, w_rock, -40, 380, "", "RGB", "")

    # Roughness: sand 0.90, gravel 0.92, dirt 0.86, rock 0.89, oasis wet edge 0.42
    r_sand = tex_sample(mat, t_sand_r, -980, 960, st_lin, uv_sand_near) if t_sand_r else const1(mat, 0.90, -980, 960)
    r_s = _lerp(mat, const1(mat, 0.82, -760, 900), const1(mat, 0.96, -760, 980), r_sand, -560, 940, "", "", "R" if t_sand_r else "")
    r_sgd = _lerp(mat, r_s, const1(mat, 0.86, -380, 1020), mask_tex, -220, 940, "", "", "R")
    r_sgdr = _lerp(mat, r_sgd, const1(mat, 0.90, -120, 1040), w_rock, 40, 940, "", "", "")
    final_rough = _lerp(mat, r_sgdr, const1(mat, 0.42, 180, 1040), mask_tex, 360, 940, "", "", "A")

    # Main shader connections
    mat.set_editor_property("used_with_nanite", True)
    mat_prop(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(final_norm, "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(final_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.0, 560, 620), "", unreal.MaterialProperty.MP_METALLIC)
    mat_prop(const1(mat, 0.25, 560, 720), "", unreal.MaterialProperty.MP_SPECULAR)

    # RVT write output (enables future battle-scar/crater decals to write into RVT_DesertGround)
    rvt_out = mat_expr(mat, unreal.MaterialExpressionRuntimeVirtualTextureOutput, 680, 150)
    mat_connect(final_col, "", rvt_out, "BaseColor")
    mat_connect(final_norm, "", rvt_out, "Normal")
    mat_connect(final_rough, "", rvt_out, "Roughness")
    mat_connect(const1(mat, 0.25, 560, 360), "", rvt_out, "Specular")

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Built {mat.get_path_name()}")
    return mat


def build_oasis_water_material(manifest: dict) -> unreal.Material:
    mat = create_or_reset_material(MAT_DIR, "M_OasisWater")
    # Calm murky desert oasis water (matching ref5): smooth, glossy sky reflection, NO sand-grain sparkle
    mat_prop(const3(mat, 0.045, 0.075, 0.068, 0, -180), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(const1(mat, 0.05, 0, -40), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.72, 0, 40), "", unreal.MaterialProperty.MP_SPECULAR)
    mat_prop(const1(mat, 0.0, 0, 120), "", unreal.MaterialProperty.MP_METALLIC)

    # Very gentle macro water swell from Noise (no high-freq grit!)
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -720, 220)
    wn = mat_expr(mat, unreal.MaterialExpressionNoise, -480, 220)
    wn.set_editor_property("scale", 0.0025)
    wn.set_editor_property("levels", 2)
    wn.set_editor_property("output_min", -1.0)
    wn.set_editor_property("output_max", 1.0)
    mat_connect(wp, "", wn, "Position")
    ripple = _mul(mat, wn, const1(mat, 0.04, -280, 320), -140, 220)
    rx = mat_expr(mat, unreal.MaterialExpressionAppendVector, 40, 220)
    mat_connect(ripple, "", rx, "A"); mat_connect(ripple, "", rx, "B")
    rxyz = mat_expr(mat, unreal.MaterialExpressionAppendVector, 180, 220)
    mat_connect(rx, "", rxyz, "A"); mat_connect(const1(mat, 1.0, 40, 320), "", rxyz, "B")
    nrm = mat_expr(mat, unreal.MaterialExpressionNormalize, 320, 220)
    mat_connect(rxyz, "", nrm, "VectorInput")
    mat_prop(nrm, "", unreal.MaterialProperty.MP_NORMAL)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


def build_road_ribbon_material(manifest: dict) -> unreal.Material:
    mat = create_or_reset_material(MAT_DIR, "M_DirtRoadRibbon")
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", False)
    d = manifest["decals"].get("T_Decal_DirtRoadStrip", {})
    ta = load_tex(d.get("albedo"))
    tn = load_tex(d.get("normal"))
    tr = load_tex(d.get("rough"))
    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_lin = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -650, -100)
    if ta:
        sa = tex_sample(mat, ta, -400, -180, st_color, tc)
        tinted = _mul(mat, sa, const3(mat, 1.48, 1.38, 1.18, -320, -280), -180, -180, "RGB", "")
        mat_prop(tinted, "", unreal.MaterialProperty.MP_BASE_COLOR)
        op = _mul(mat, sa, const1(mat, 0.36, -220, 20), -60, -20, "A", "")
        mat_prop(op, "", unreal.MaterialProperty.MP_OPACITY)
    if tn:
        sn = tex_sample(mat, tn, -400, 120, st_norm, tc)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        sr = tex_sample(mat, tr, -400, 360, st_lin, tc)
        mat_prop(sr, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        mat_prop(const1(mat, 0.88, -200, 360), "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


def build_decal_material(mat_name: str, tex_entry: dict, opacity_mul: float = 0.92, uv_v_tile: float = 1.0) -> unreal.Material:
    mat = create_or_reset_material(MAT_DIR, mat_name)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    try:
        mat.set_editor_property("decal_blend_mode", unreal.DecalBlendMode.DBM_D_BUFFER_COLOR_NORMAL_ROUGHNESS)
    except Exception as e:
        print(f"WARN: decal_blend_mode on {mat_name}: {e}")

    ta = load_tex(tex_entry.get("albedo"))
    tn = load_tex(tex_entry.get("normal"))
    tr = load_tex(tex_entry.get("rough"))
    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_lin = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -750, -100)
    if abs(uv_v_tile - 1.0) > 0.01:
        tc.set_editor_property("v_tiling", uv_v_tile)
    if ta:
        sa = tex_sample(mat, ta, -420, -200, st_color, tc)
        mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        op = _mul(mat, sa, const1(mat, opacity_mul, -200, 0), -60, -60, "A", "")
        if "TireRuts" in mat_name:
            # Soft end fade along V [0..1] so strips never terminate in hard rectangles
            tc_u = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -750, 140)
            mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -560, 140)
            mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
            mat_connect(tc_u, "", mv, "")
            om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -420, 190)
            mat_connect(mv, "", om, "")
            mn = mat_expr(mat, unreal.MaterialExpressionMin, -280, 140)
            mat_connect(mv, "", mn, "A"); mat_connect(om, "", mn, "B")
            mf = _mul(mat, mn, const1(mat, 4.5, -280, 230), -140, 140)
            ef = _saturate(mat, mf, 0, 140)
            op = _mul(mat, op, ef, 120, -20)
        mat_prop(op, "", unreal.MaterialProperty.MP_OPACITY)
    if tn:
        sn = tex_sample(mat, tn, -420, 120, st_norm, tc)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        sr = tex_sample(mat, tr, -420, 360, st_lin, tc)
        mat_prop(sr, "R", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        mat_prop(const1(mat, 0.90, -200, 360), "", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


def build_pcg_graph(manifest: dict) -> unreal.PCGGraph | None:
    """Create a real authored PCGGraph asset wired to desert rock/scrub meshes."""
    ensure_dir(PCG_DIR)
    graph_path = f"{PCG_DIR}/PCG_DesertScatter"
    if unreal.EditorAssetLibrary.does_asset_exist(graph_path):
        graph = unreal.EditorAssetLibrary.load_asset(graph_path)
    else:
        factory = unreal.PCGGraphFactory()
        graph = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "PCG_DesertScatter", PCG_DIR, unreal.PCGGraph, factory
        )
    if not graph:
        return None
    try:
        # Add standard SurfaceSampler -> TransformPoints -> DensityFilter -> StaticMeshSpawner
        existing_nodes = list(graph.get_editor_property("nodes")) if hasattr(graph, "get_editor_property") else []
        if not existing_nodes:
            sampler_node = graph.add_node_of_type(unreal.PCGSurfaceSamplerSettings)[0]
            s_set = sampler_node.get_settings()
            s_set.set_editor_property("points_per_squared_meter", 0.015)
            s_set.set_editor_property("point_extents", unreal.Vector(120, 120, 120))
            s_set.set_editor_property("looseness", 1.2)

            xf_node = graph.add_node_of_type(unreal.PCGTransformPointsSettings)[0]
            x_set = xf_node.get_settings()
            x_set.set_editor_property("rotation_max", unreal.Rotator(0.0, 360.0, 0.0))
            x_set.set_editor_property("scale_min", unreal.Vector(0.6, 0.6, 0.6))
            x_set.set_editor_property("scale_max", unreal.Vector(1.5, 1.5, 1.5))

            spawner_node = graph.add_node_of_type(unreal.PCGStaticMeshSpawnerSettings)[0]
            sp_set = spawner_node.get_settings()
            rock_paths = manifest["props"].get("rocks", []) + manifest["props"].get("boulders", [])[:2]
            if rock_paths:
                selector = sp_set.get_editor_property("mesh_selector_parameters")
                entries = []
                for rp in rock_paths:
                    sm = unreal.EditorAssetLibrary.load_asset(rp)
                    if sm:
                        entry = unreal.PCGMeshSelectorWeightedEntry()
                        entry.set_editor_property("weight", 1)
                        desc = entry.get_editor_property("descriptor")
                        desc.set_editor_property("static_mesh", sm)
                        entry.set_editor_property("descriptor", desc)
                        entries.append(entry)
                if entries:
                    selector.set_editor_property("mesh_entries", entries)

            in_node = graph.get_input_node()
            graph.add_edge(in_node, "In", sampler_node, "Surface")
            graph.add_edge(sampler_node, "Out", xf_node, "In")
            graph.add_edge(xf_node, "Out", spawner_node, "In")
        unreal.EditorAssetLibrary.save_loaded_asset(graph)
        print(f"PCG graph ready: {graph.get_path_name()}")
    except Exception as e:
        print(f"WARN: PCG graph wiring partial: {e}")
    return graph


def _dist_to_polyline_m(x: float, y: float, pts: list[list[float]]) -> float:
    best = 1e9
    for i in range(len(pts) - 1):
        ax, ay = pts[i][0], pts[i][1]
        bx, by = pts[i + 1][0], pts[i + 1][1]
        abx, aby = bx - ax, by - ay
        denom = abx * abx + aby * aby
        if denom < 1e-6:
            continue
        t = max(0.0, min(1.0, ((x - ax) * abx + (y - ay) * aby) / denom))
        d = math.hypot(x - (ax + t * abx), y - (ay + t * aby))
        if d < best:
            best = d
    return best


def _is_excluded(x: float, y: float, layout: dict, pad_m: float = 0.0) -> bool:
    c = layout["compound"]
    if abs(x - c["cx"]) < c["hx"] + 4.0 + pad_m and abs(y - c["cy"]) < c["hy"] + 4.0 + pad_m:
        return True
    r = layout["refinery"]
    if abs(x - r["cx"]) < r["hx"] + 4.0 + pad_m and abs(y - r["cy"]) < r["hy"] + 4.0 + pad_m:
        return True
    o = layout["oasis"]
    if ((x - o["cx"]) / (o["rx"] * 0.72 + pad_m)) ** 2 + ((y - o["cy"]) / (o["ry"] * 0.72 + pad_m)) ** 2 < 1.0:
        return True
    if _dist_to_polyline_m(x, y, layout["main_road_dense"]) < 8.5 + pad_m:
        return True
    if _dist_to_polyline_m(x, y, layout["oasis_road_dense"]) < 6.0 + pad_m:
        return True
    return False


def _add_component(actor: unreal.Actor, comp_cls) -> unreal.ActorComponent | None:
    """UE 5.8 Python-safe component creation via SubobjectDataSubsystem."""
    sds = unreal.get_engine_subsystem(unreal.SubobjectDataSubsystem)
    handles = sds.k2_gather_subobject_data_for_instance(actor)
    if not handles:
        return None
    params = unreal.AddNewSubobjectParams()
    params.parent_handle = handles[0]
    params.new_class = comp_cls
    new_h, fail_reason = sds.add_new_subobject(params)
    if not unreal.SubobjectDataBlueprintFunctionLibrary.is_handle_valid(new_h):
        print(f"WARN: add_new_subobject({comp_cls}) failed: {fail_reason}")
        return None
    sub_data = unreal.SubobjectDataBlueprintFunctionLibrary.get_data(new_h)
    return unreal.SubobjectDataBlueprintFunctionLibrary.get_associated_object(sub_data)


def _ensure_hism_material_flags(sm: unreal.StaticMesh) -> None:
    """Ensure Interchange/glTF materials on HISM meshes have InstancedStaticMeshes & Nanite flags."""
    try:
        mats = sm.get_editor_property("static_materials")
        for smat in mats:
            mi = smat.get_editor_property("material_interface")
            if not mi:
                continue
            base = mi.get_base_material() if hasattr(mi, "get_base_material") else mi
            if isinstance(base, unreal.Material):
                changed = False
                for flag in ("used_with_instanced_static_meshes", "used_with_nanite"):
                    try:
                        if not base.get_editor_property(flag):
                            base.set_editor_property(flag, True)
                            changed = True
                    except Exception:
                        pass
                if changed:
                    unreal.MaterialEditingLibrary.recompile_material(base)
                    unreal.EditorAssetLibrary.save_loaded_asset(base)
    except Exception as e:
        print(f"WARN: material flags on {sm.get_name()}: {e}")


def _spawn_hism_group(actor_label: str, mesh_path: str, transforms: list[unreal.Transform], cast_shadow: bool = True, cull_dist: int = 0) -> None:
    if not transforms:
        return
    sm = unreal.EditorAssetLibrary.load_asset(mesh_path)
    if not isinstance(sm, unreal.StaticMesh):
        return
    _ensure_hism_material_flags(sm)
    ell = unreal.EditorLevelLibrary
    actor = ell.spawn_actor_from_class(unreal.Actor, unreal.Vector(0, 0, 0))
    actor.set_actor_label(actor_label)
    actor.set_folder_path("Scatter")
    hism = _add_component(actor, unreal.HierarchicalInstancedStaticMeshComponent)
    if not hism:
        print(f"ERROR: Could not add HISM to {actor_label}")
        return
    hism.set_editor_property("static_mesh", sm)
    hism.set_editor_property("cast_shadow", cast_shadow)
    hism.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
    hism.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    if cull_dist > 0:
        hism.set_editor_property("instance_end_cull_distance", cull_dist)
        hism.set_editor_property("instance_start_cull_distance", int(cull_dist * 0.8))
    hism.add_instances(transforms, False, True)
    print(f"  HISM {actor_label}: {len(transforms)} instances of {sm.get_name()}")


def scatter_environment(manifest: dict, layout: dict, sampler: TerrainSampler) -> None:
    rng = random.Random(4207)
    props = manifest["props"]
    boulders = [p for p in props.get("boulders", [])]
    cliffs = [p for p in props.get("cliffs", [])]
    rocks = [p for p in props.get("rocks", [])]
    scrub = [p for p in props.get("scrub", []) if "branch" not in p.lower() and "grass" not in p.lower() and "rooibos" not in p.lower()]
    branches = [p for p in props.get("scrub", []) if "branch" in p.lower()]
    grass = [p for p in props.get("scrub", []) if "grass" in p.lower()]
    palms = [p for p in props.get("palms", []) if "palmtree_1" not in p.lower()]
    if not palms and manifest["meshes"].get("palm_fallback"):
        palms = [manifest["meshes"]["palm_fallback"]]

    def make_xf(x_m, y_m, z_off_m, yaw, pitch, roll, scale):
        z_m = sampler.height_m(x_m, y_m) + z_off_m
        return unreal.Transform(
            location=unreal.Vector(x_m * 100.0, y_m * 100.0, z_m * 100.0),
            rotation=unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll),
            scale=unreal.Vector(scale, scale, scale),
        )

    # 1. Cliffs & large boulders along North & South/SE ridges and knolls
    bounds_map: dict[str, dict] = {}
    bpath = os.path.join(GEN_DIR, "mesh_bounds.json")
    if os.path.isfile(bpath):
        with open(bpath, "r", encoding="utf-8") as bf:
            bdata = json.load(bf)
        for lst in bdata.get("props", {}).values():
            for item in lst:
                bounds_map[item["path"]] = item

    def make_norm_xf(asset_path: str, x_m: float, y_m: float, target_h_m: float, sink_frac: float, yaw: float, pitch: float, roll: float):
        inf = bounds_map.get(asset_path)
        if inf and inf["size_cm"][2] > 1.0:
            raw_h_m = inf["size_cm"][2] / 100.0
            scale = target_h_m / raw_h_m
            min_z_m = inf["min_z_cm"] / 100.0
        else:
            scale = 1.0
            min_z_m = 0.0
        z_m = sampler.height_m(x_m, y_m) - min_z_m * scale - target_h_m * sink_frac
        return unreal.Transform(
            location=unreal.Vector(x_m * 100.0, y_m * 100.0, z_m * 100.0),
            rotation=unreal.Rotator(pitch=pitch, yaw=yaw, roll=roll),
            scale=unreal.Vector(scale, scale, scale),
        )

    cliff_xfs: dict[str, list] = {p: [] for p in cliffs}
    boulder_xfs: dict[str, list] = {p: [] for p in boulders}
    if cliffs:
        for _ in range(56):
            # Place along North escarpment or SE ridge, well sunk so zero floating bottoms!
            if rng.random() < 0.58:
                xm = rng.uniform(-380.0, 380.0)
                ym = rng.uniform(-445.0, -318.0)
            else:
                xm = rng.uniform(-160.0, 445.0)
                ym = rng.uniform(315.0, 445.0) if rng.random() < 0.72 else rng.uniform(-90.0, 360.0)
                if ym < 315.0 and xm < 345.0:
                    xm = rng.uniform(350.0, 455.0)
            if _is_excluded(xm, ym, layout, pad_m=15.0):
                continue
            p = rng.choice(cliffs)
            cliff_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(11.0, 19.5), 0.44, rng.uniform(0, 360), rng.uniform(-6, 6), rng.uniform(-6, 6)))

    if boulders:
        # Cluster boulders around every knoll + slopes + wadi banks
        for k in layout["knolls"]:
            for _ in range(20):
                ang = rng.uniform(0, 2 * math.pi)
                rad = rng.uniform(0.18, 1.08)
                xm = k["x"] + math.cos(ang) * k["rx"] * rad
                ym = k["y"] + math.sin(ang) * k["ry"] * rad
                if _is_excluded(xm, ym, layout, pad_m=5.0):
                    continue
                p = rng.choice(boulders)
                boulder_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(1.6, 4.4), 0.34, rng.uniform(0, 360), rng.uniform(-10, 10), rng.uniform(-10, 10)))
        # Scattered ridge boulders
        for _ in range(220):
            xm = rng.uniform(-420.0, 420.0)
            ym = rng.uniform(-420.0, 420.0)
            if _is_excluded(xm, ym, layout, pad_m=7.0):
                continue
            _, grav, rock, _ = sampler.mask_rgba(xm, ym)
            sl = sampler.slope_deg(xm, ym)
            if rock > 0.22 or sl > 10.0 or (grav > 0.45 and rng.random() < 0.38):
                p = rng.choice(boulders)
                boulder_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(1.3, 3.8), 0.35, rng.uniform(0, 360), rng.uniform(-10, 10), rng.uniform(-10, 10)))

    # 2. Dense pebbles & small rocks across desert & wadi (kept off flats/roads, sunk snugly!)
    rock_pool = rocks if rocks else boulders
    rock_xfs: dict[str, list] = {p: [] for p in rock_pool}
    if rock_pool:
        for _ in range(3600):
            xm = rng.uniform(-320.0, 320.0)
            ym = rng.uniform(-320.0, 320.0)
            if _is_excluded(xm, ym, layout, pad_m=1.5):
                continue
            _, grav, rock, _ = sampler.mask_rgba(xm, ym)
            keep_prob = 0.38 + 0.45 * grav + 0.40 * rock
            if rng.random() > keep_prob:
                continue
            p = rng.choice(rock_pool)
            rock_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(0.20, 0.68), 0.44, rng.uniform(0, 360), rng.uniform(-12, 12), rng.uniform(-12, 12)))

    # 3. Clustered dry scrub bushes (true human-knee-to-chest height 0.8..1.75 m, NOT 10 m trees!)
    scrub_xfs: dict[str, list] = {p: [] for p in scrub}
    if scrub:
        cluster_centers = []
        o = layout["oasis"]
        for i in range(16):
            a = 2 * math.pi * i / 16.0 + rng.uniform(-0.12, 0.12)
            cluster_centers.append((o["cx"] + math.cos(a) * (o["rx"] * 0.96), o["cy"] + math.sin(a) * (o["ry"] * 0.98), 8, 10.0))
        for k in layout["knolls"]:
            cluster_centers.append((k["x"], k["y"], 14, k["rx"] * 1.15))
        c = layout["compound"]
        for ox, oy in [(-72, -32), (-74, 28), (68, -44), (72, 34), (10, -60), (-25, 62)]:
            cluster_centers.append((c["cx"] + ox, c["cy"] + oy, 6, 12.0))
        for wp in layout["wadi_pts"][1:-1]:
            cluster_centers.append((wp[0] + rng.uniform(-16, 16), wp[1] + rng.uniform(-16, 16), 10, 16.0))
        # Extra midfield battleground scrub clusters so RefCam_2 ground feels lived-in (ref3/ref7)
        for mx, my in [(-55, -25), (-18, -32), (24, -14), (15, -52), (-2, 22), (38, -58), (-78, 22)]:
            cluster_centers.append((mx, my, 9, 14.0))
        for _ in range(65):
            cluster_centers.append((rng.uniform(-310, 310), rng.uniform(-310, 310), 6, 18.0))

        for cx, cy, count, rad in cluster_centers:
            for _ in range(count):
                a = rng.uniform(0, 2 * math.pi)
                d = rad * (rng.random() ** 0.7)
                xm, ym = cx + math.cos(a) * d, cy + math.sin(a) * d
                if _is_excluded(xm, ym, layout, pad_m=2.0):
                    continue
                if sampler.height_m(xm, ym) < o["water_z"] + 0.18:
                    continue
                p = rng.choice(scrub)
                scrub_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(0.75, 1.75), 0.12, rng.uniform(0, 360), rng.uniform(-4, 4), rng.uniform(-4, 4)))

    # 4. Dry branches & sparse tufts near rocks/oasis
    branch_xfs: dict[str, list] = {p: [] for p in branches}
    grass_xfs: dict[str, list] = {p: [] for p in grass}
    if branches:
        for _ in range(180):
            xm, ym = rng.uniform(-290, 290), rng.uniform(-290, 290)
            if _is_excluded(xm, ym, layout, pad_m=2.0):
                continue
            p = rng.choice(branches)
            branch_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(0.20, 0.55), 0.15, rng.uniform(0, 360), rng.uniform(-6, 6), rng.uniform(-6, 6)))
    if grass:
        o = layout["oasis"]
        for _ in range(280):
            a = rng.uniform(0, 2 * math.pi)
            rf = rng.uniform(0.76, 1.32)
            xm = o["cx"] + math.cos(a) * o["rx"] * rf
            ym = o["cy"] + math.sin(a) * o["ry"] * rf
            if _is_excluded(xm, ym, layout, pad_m=0.0):
                continue
            if sampler.height_m(xm, ym) < o["water_z"] + 0.08:
                continue
            p = rng.choice(grass)
            grass_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(0.45, 0.95), 0.08, rng.uniform(0, 360), 0.0, 0.0))

    # 5. Tall iconic date palms (9.0..13.2 m!) ringing the Oasis pond + 2 clusters near compound/road
    palm_xfs: dict[str, list] = {p: [] for p in palms}
    if palms:
        o = layout["oasis"]
        for i in range(30):
            a = 2.0 * math.pi * i / 30.0 + rng.uniform(-0.10, 0.10)
            if 2.25 < a < 2.85:
                continue
            rf = rng.uniform(0.78, 1.24)
            xm = o["cx"] + math.cos(a) * o["rx"] * rf
            ym = o["cy"] + math.sin(a) * o["ry"] * rf
            if sampler.height_m(xm, ym) < o["water_z"] + 0.12:
                continue
            if _dist_to_polyline_m(xm, ym, layout["oasis_road_dense"]) < 5.5:
                continue
            p = rng.choice(palms)
            palm_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(9.2, 13.6), 0.06, rng.uniform(0, 360), rng.uniform(-6, 6), rng.uniform(-6, 6)))

        extra_palm_spots = [
            (-116.0, -28.0), (-110.0, -22.0), (-121.0, -20.0),
            (-128.0, 34.0), (-122.0, 38.0),
            (36.0, -18.0), (43.0, -12.0), (40.0, -25.0),
            (116.0, -68.0), (122.0, -63.0), (128.0, -70.0),
        ]
        for xm, ym in extra_palm_spots:
            p = rng.choice(palms)
            palm_xfs[p].append(make_norm_xf(p, xm, ym, rng.uniform(8.8, 12.6), 0.06, rng.uniform(0, 360), rng.uniform(-5, 5), rng.uniform(-5, 5)))

    # Spawn HISMs
    for idx, (p, xfs) in enumerate(cliff_xfs.items()):
        _spawn_hism_group(f"HISM_Cliffs_{idx}", p, xfs, cast_shadow=True)
    for idx, (p, xfs) in enumerate(boulder_xfs.items()):
        _spawn_hism_group(f"HISM_Boulders_{idx}", p, xfs, cast_shadow=True)
    for idx, (p, xfs) in enumerate(rock_xfs.items()):
        _spawn_hism_group(f"HISM_Rocks_{idx}", p, xfs, cast_shadow=True, cull_dist=28000)
    for idx, (p, xfs) in enumerate(scrub_xfs.items()):
        _spawn_hism_group(f"HISM_Scrub_{idx}", p, xfs, cast_shadow=True, cull_dist=26000)
    for idx, (p, xfs) in enumerate(branch_xfs.items()):
        _spawn_hism_group(f"HISM_Branches_{idx}", p, xfs, cast_shadow=False, cull_dist=18000)
    for idx, (p, xfs) in enumerate(grass_xfs.items()):
        _spawn_hism_group(f"HISM_OasisGrass_{idx}", p, xfs, cast_shadow=False, cull_dist=16000)
    for idx, (p, xfs) in enumerate(palm_xfs.items()):
        _spawn_hism_group(f"HISM_Palms_{idx}", p, xfs, cast_shadow=True)


def place_decals(materials: dict, layout: dict, sampler: TerrainSampler) -> None:
    ell = unreal.EditorLevelLibrary
    decal_specs = [
        # (label, mat_key, x_m, y_m, yaw_deg, size_length_cm, size_width_cm, depth_cm)
        # Tire rut strips aligned ALONG road & denser criss-crossing tracks into compound courtyard (ref1/ref7)
        ("Decal_Ruts_CompoundWest", "ruts", -196.0, 15.0, -12.0, 2800.0, 440.0, 400.0),
        ("Decal_Ruts_CompoundGate", "ruts", -114.0, 10.0, 4.0, 2600.0, 440.0, 400.0),
        ("Decal_Ruts_CompoundCourtyard", "ruts", -155.0, 12.0, 8.0, 2600.0, 430.0, 400.0),
        ("Decal_Ruts_CourtyardArc1", "ruts", -148.0, 10.0, -28.0, 2200.0, 400.0, 400.0),
        ("Decal_Ruts_CourtyardArc2", "ruts", -157.0, 15.0, 34.0, 1900.0, 390.0, 400.0),
        ("Decal_Ruts_FOBEntry", "ruts", -166.0, -12.0, -56.0, 2100.0, 410.0, 400.0),
        ("Decal_Ruts_WadiFord", "ruts", -36.0, 20.0, 8.0, 2900.0, 460.0, 500.0),
        ("Decal_Ruts_WadiApproach2", "ruts", -66.0, 14.0, -14.0, 2600.0, 420.0, 450.0),
        ("Decal_Ruts_OasisTurn", "ruts", -66.0, -48.0, -66.0, 2600.0, 420.0, 450.0),
        # Extra curving midfield tire/track ruts (ref7 battle-scarred crossing!)
        ("Decal_Ruts_Midfield1", "ruts", -4.0, -4.0, 28.0, 3000.0, 440.0, 420.0),
        ("Decal_Ruts_Midfield2", "ruts", 26.0, -34.0, -24.0, 3200.0, 440.0, 420.0),
        ("Decal_Ruts_Midfield3", "ruts", 58.0, 14.0, 14.0, 2800.0, 440.0, 420.0),
        ("Decal_Ruts_Midfield4", "ruts", -92.0, -4.0, -32.0, 2400.0, 410.0, 420.0),
        ("Decal_Ruts_RefineryYard", "ruts", 162.0, -16.0, 6.0, 3000.0, 440.0, 420.0),
        ("Decal_Ruts_RefineryTurn", "ruts", 142.0, -10.0, 38.0, 2100.0, 400.0, 420.0),
        # 10 shell craters & scorch marks across central battleground & compound approach
        ("Decal_Crater_01_Center", "crater", -52.0, -18.0, 14.0, 920.0, 920.0, 420.0),
        ("Decal_Crater_02_CenterEast", "crater", 12.0, -6.0, 112.0, 1120.0, 1060.0, 420.0),
        ("Decal_Crater_03_CompoundNE", "crater", -118.0, -18.0, 215.0, 820.0, 820.0, 420.0),
        ("Decal_Scorch_04_RoadSide", "scorch", -82.0, 34.0, 62.0, 980.0, 940.0, 420.0),
        ("Decal_Scorch_05_WadiEdge", "scorch", -8.0, 46.0, 305.0, 880.0, 880.0, 420.0),
        ("Decal_Crater_06_Battlefield", "crater", 48.0, 10.0, 80.0, 1040.0, 980.0, 420.0),
        ("Decal_Crater_07_MidNorth", "crater", -10.0, -34.0, 42.0, 860.0, 820.0, 420.0),
        ("Decal_Scorch_08_MidWest", "scorch", -34.0, -8.0, 175.0, 780.0, 760.0, 420.0),
        ("Decal_Crater_09_MidSouth", "crater", 8.0, 24.0, 255.0, 960.0, 900.0, 420.0),
        ("Decal_Scorch_10_OasisApp", "scorch", -28.0, -66.0, 90.0, 840.0, 820.0, 420.0),
        # 3 oil stains on refinery apron
        ("Decal_Oil_01_Refinery", "oil", 162.0, -24.0, 18.0, 680.0, 540.0, 350.0),
        ("Decal_Oil_02_Refinery", "oil", 188.0, -4.0, 142.0, 820.0, 660.0, 350.0),
        ("Decal_Oil_03_Refinery", "oil", 204.0, -28.0, 260.0, 560.0, 480.0, 350.0),
    ]
    for label, key, xm, ym, yaw, length_cm, width_cm, depth_cm in decal_specs:
        mat = materials.get(key)
        if not mat:
            continue
        zm = sampler.height_m(xm, ym)
        # UE DecalComponent projects along its local -X axis! Rotate pitch=-90 to point straight down (-Z).
        da = ell.spawn_actor_from_class(
            unreal.DecalActor,
            unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 40.0),
            unreal.Rotator(pitch=-90.0, yaw=yaw, roll=0.0),
        )
        da.set_actor_label(label)
        da.set_folder_path("Decals")
        dc = da.get_component_by_class(unreal.DecalComponent)
        if dc:
            dc.set_decal_material(mat)
            # DecalComponent X = projection depth half-extent, Y/Z = width/length half-extents
            dc.set_editor_property("decal_size", unreal.Vector(depth_cm, width_cm * 0.5, length_cm * 0.5))
            dc.set_editor_property("fade_screen_size", 0.0)
    print(f"Placed {len(decal_specs)} ground decals.")


def setup_lighting_and_ppv() -> None:
    ell = unreal.EditorLevelLibrary

    # 1. Directional Sun (warm afternoon ~37° elevation, crisp long shadows!)
    sun = ell.spawn_actor_from_class(
        unreal.DirectionalLight,
        unreal.Vector(0, 0, 8000),
        unreal.Rotator(pitch=SUN_PITCH, yaw=SUN_YAW, roll=0.0),
    )
    sun.set_actor_label("Sun_Afternoon")
    sun.set_folder_path("Lighting")
    lc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    lc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    lc.set_editor_property("intensity", SUN_INTENSITY)
    lc.set_editor_property("light_color", SUN_COLOR)
    lc.set_editor_property("atmosphere_sun_light", True)
    lc.set_editor_property("cast_shadows", True)
    lc.set_editor_property("dynamic_shadow_distance_movable_light", 65000.0)
    lc.set_editor_property("cast_cloud_shadows", True)
    lc.set_editor_property("light_source_angle", 0.65)

    # 2. SkyAtmosphere (extra desert Mie dust scattering)
    sky_atm = ell.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
    sky_atm.set_actor_label("SkyAtmosphere_Desert")
    sky_atm.set_folder_path("Lighting")
    sac = sky_atm.get_component_by_class(unreal.SkyAtmosphereComponent)
    if sac:
        sac.set_editor_property("mie_scattering_scale", 0.0085)
        sac.set_editor_property("mie_absorption_scale", 0.0012)
        sac.set_editor_property("mie_anisotropy", 0.78)
        sac.set_editor_property("ground_albedo", unreal.Color(r=166, g=138, b=102, a=255))

    # 3. SkyLight (real-time capture, cool fill so shadow sides read slate-taupe against warm sand)
    sky_l = ell.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 5000))
    sky_l.set_actor_label("SkyLight_Desert")
    sky_l.set_folder_path("Lighting")
    slc = sky_l.get_component_by_class(unreal.SkyLightComponent)
    slc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
    slc.set_editor_property("real_time_capture", True)
    slc.set_editor_property("intensity", SKY_INTENSITY)
    slc.set_editor_property("light_color", SKY_COLOR)
    slc.set_editor_property("lower_hemisphere_is_black", False)
    slc.set_editor_property("lower_hemisphere_color", unreal.LinearColor(0.22, 0.19, 0.15, 1.0))

    # 4. ExponentialHeightFog (warm ground-hugging dust haze, low falloff, subtle volumetric)
    fog = ell.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 200))
    fog.set_actor_label("HeightFog_DesertDust")
    fog.set_folder_path("Lighting")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fc.set_editor_property("fog_density", FOG_DENSITY)
    fc.set_editor_property("fog_height_falloff", FOG_FALLOFF)
    fc.set_editor_property("fog_inscattering_luminance", FOG_COLOR)
    fc.set_editor_property("start_distance", FOG_START_CM)
    fc.set_editor_property("fog_max_opacity", 0.72)
    for fp, fv in [
        ("enable_volumetric_fog", True),
        ("volumetric_fog_scattering_distribution", 0.55),
        ("volumetric_fog_albedo", unreal.Color(r=205, g=186, b=156, a=255)),
        ("volumetric_fog_extinction_scale", 0.45),
    ]:
        try:
            fc.set_editor_property(fp, fv)
        except Exception as e:
            print(f"WARN: fog {fp}: {e}")

    # 5. Light VolumetricCloud (high wispy desert haze clouds)
    try:
        cloud = ell.spawn_actor_from_class(unreal.VolumetricCloud, unreal.Vector(0, 0, 0))
        cloud.set_actor_label("VolumetricCloud_Light")
        cloud.set_folder_path("Lighting")
        cc = cloud.get_component_by_class(unreal.VolumetricCloudComponent)
        if cc:
            cc.set_editor_property("layer_bottom_altitude", 6.5)
            cc.set_editor_property("layer_height", 3.5)
    except Exception as e:
        print(f"WARN: VolumetricCloud skipped: {e}")

    # 6. PostProcessVolume unbound: MANUAL exposure, filmic tonemap, desaturated warm-hi/cool-sh grade
    ppv = ell.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
    ppv.set_actor_label("PPV_DesertStorm_Grade")
    ppv.set_folder_path("Lighting")
    ppv.set_editor_property("unbound", True)

    s = ppv.get_editor_property("settings")
    overrides = [
        ("override_auto_exposure_method", True),
        ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
        ("override_auto_exposure_apply_physical_camera_exposure", True),
        ("auto_exposure_apply_physical_camera_exposure", False),
        ("override_auto_exposure_bias", True),
        ("auto_exposure_bias", EXPOSURE_BIAS),
        ("override_vignette_intensity", True),
        ("vignette_intensity", 0.25),
        ("override_bloom_intensity", True),
        ("bloom_intensity", 0.18),
        ("override_motion_blur_amount", True),
        ("motion_blur_amount", 0.0),
        ("override_film_slope", True),
        ("film_slope", 0.92),
        ("override_film_toe", True),
        ("film_toe", 0.58),
        ("override_film_shoulder", True),
        ("film_shoulder", 0.30),
        ("override_color_saturation", True),
        ("color_saturation", unreal.Vector4(0.76, 0.75, 0.74, 1.0)),
        ("override_color_contrast", True),
        ("color_contrast", unreal.Vector4(1.06, 1.06, 1.06, 1.0)),
        ("override_color_gain_highlights", True),
        ("color_gain_highlights", unreal.Vector4(1.01, 0.99, 0.94, 1.0)),
        ("override_color_gain_shadows", True),
        ("color_gain_shadows", unreal.Vector4(0.88, 0.93, 1.04, 1.0)),
        ("override_color_offset", True),
        ("color_offset", unreal.Vector4(0.0, 0.0, 0.0, 0.0)),
    ]
    for prop, val in overrides:
        try:
            s.set_editor_property(prop, val)
        except Exception as e:
            print(f"WARN: PPV {prop}: {e}")
    ppv.set_editor_property("settings", s)
    print("Lighting rig and unbound PostProcessVolume created.")


def spawn_cameras(layout: dict, sampler: TerrainSampler) -> None:
    ell = unreal.EditorLevelLibrary

    def make_cam(label: str, pos_m: tuple[float, float, float], target_m: tuple[float, float, float], fov: float = 46.0):
        px, py, pz = pos_m[0] * 100.0, pos_m[1] * 100.0, pos_m[2] * 100.0
        tx, ty, tz = target_m[0] * 100.0, target_m[1] * 100.0, target_m[2] * 100.0
        dx, dy, dz = tx - px, ty - py, tz - pz
        yaw = math.degrees(math.atan2(dy, dx))
        pitch = math.degrees(math.atan2(dz, math.hypot(dx, dy)))
        cam = ell.spawn_actor_from_class(
            unreal.CameraActor,
            unreal.Vector(px, py, pz),
            unreal.Rotator(pitch=pitch, yaw=yaw, roll=0.0),
        )
        cam.set_actor_label(label)
        cam.set_folder_path("Cameras")
        cc = cam.get_component_by_class(unreal.CameraComponent)
        cc.set_editor_property("field_of_view", fov)
        cc.set_editor_property("constrain_aspect_ratio", True)
        cc.set_editor_property("aspect_ratio", 16.0 / 9.0)
        print(f"  Camera {label}: pos_m={pos_m}, pitch={pitch:.1f} deg, yaw={yaw:.1f} deg")
        return cam

    c = layout["compound"]
    cz = c["z"]
    # RefCam_1: ~45° pitch, ~56 m height framing full dressed West Compound + Hesco FOB + breaches + eastern sand!
    make_cam("RefCam_1", (c["cx"] - 16.0, c["cy"] + 58.0, cz + 56.0), (c["cx"] + 2.0, c["cy"] + 4.0, cz + 1.0), fov=46.0)
    # RefCam_2: ~20° pitch low tactical angle looking across frontline hedgehogs/craters/ruts/road toward oasis palms & hazy northern cliffs!
    cam2_x, cam2_y = -20.0, 56.0
    cam2_z = sampler.height_m(cam2_x, cam2_y) + 27.0
    make_cam("RefCam_2", (cam2_x, cam2_y, cam2_z), (2.0, -18.0, sampler.height_m(2.0, -18.0) + 1.0), fov=46.0)
    # Diagnostic oasis & refinery cameras
    o = layout["oasis"]
    make_cam("RefCam_Oasis", (o["cx"] - 42.0, o["cy"] + 84.0, sampler.height_m(o["cx"] - 42.0, o["cy"] + 84.0) + 32.0), (o["cx"] + 4.0, o["cy"] - 2.0, o["water_z"]), fov=48.0)
    r = layout["refinery"]
    rz = r["z"]
    make_cam("RefCam_Refinery", (r["cx"] - 72.0, r["cy"] + 66.0, rz + 46.0), (r["cx"] + 6.0, r["cy"] - 12.0, rz + 2.0), fov=48.0)
    make_cam("RefCam_Overview", (-35.0, 310.0, 200.0), (8.0, -25.0, 2.0), fov=54.0)


def _polish_scrub_and_palm_materials(manifest: dict) -> None:
    """Fix pitch-black scrub silhouettes and mute shiny bright palm green into dusty desert olive."""
    # Replace dark glTF scrub leaf materials with clean dusty dry desert scrub material,
    # and mute Quaternius palm fronds/trunks so they match CoH MW3 desaturated desert palette.
    m_scrub = create_or_reset_material(MAT_DIR, "M_DesertScrub")
    m_scrub.set_editor_property("two_sided", True)
    m_scrub.set_editor_property("used_with_instanced_static_meshes", True)
    m_scrub.set_editor_property("used_with_nanite", True)
    mat_prop(const3(m_scrub, 0.24, 0.21, 0.14, 0, -120), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(const1(m_scrub, 0.90, 0, 20), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(m_scrub, 0.15, 0, 100), "", unreal.MaterialProperty.MP_SPECULAR)
    unreal.MaterialEditingLibrary.recompile_material(m_scrub)
    unreal.EditorAssetLibrary.save_loaded_asset(m_scrub)

    m_palm_leaf = create_or_reset_material(MAT_DIR, "M_PalmLeaf_Muted")
    m_palm_leaf.set_editor_property("two_sided", True)
    m_palm_leaf.set_editor_property("used_with_instanced_static_meshes", True)
    mat_prop(const3(m_palm_leaf, 0.18, 0.23, 0.12, 0, -120), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(const1(m_palm_leaf, 0.78, 0, 20), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(m_palm_leaf, 0.22, 0, 100), "", unreal.MaterialProperty.MP_SPECULAR)
    unreal.MaterialEditingLibrary.recompile_material(m_palm_leaf)
    unreal.EditorAssetLibrary.save_loaded_asset(m_palm_leaf)

    m_palm_trunk = create_or_reset_material(MAT_DIR, "M_PalmTrunk_Muted")
    m_palm_trunk.set_editor_property("used_with_instanced_static_meshes", True)
    mat_prop(const3(m_palm_trunk, 0.24, 0.17, 0.11, 0, -120), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(const1(m_palm_trunk, 0.90, 0, 20), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(m_palm_trunk, 0.15, 0, 100), "", unreal.MaterialProperty.MP_SPECULAR)
    unreal.MaterialEditingLibrary.recompile_material(m_palm_trunk)
    unreal.EditorAssetLibrary.save_loaded_asset(m_palm_trunk)

    # Keep masked scrub foliage textures intact (never overwrite opacity masks with opaque color!).
    # Fix palms (solid low-poly geometry) with muted dusty desert olive/bark materials.
    for sp in manifest.get("props", {}).get("scrub", []):
        sm = unreal.EditorAssetLibrary.load_asset(sp)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        for i, smat in enumerate(sm.get_editor_property("static_materials")):
            mi = smat.get_editor_property("material_interface")
            if not mi:
                continue
            base = mi.get_base_material() if hasattr(mi, "get_base_material") else mi
            if isinstance(base, unreal.Material):
                try:
                    bm = base.get_editor_property("blend_mode")
                    if "wild_rooibos" in sp.lower():
                        # Brighten dark brown/black twig albedo & set two-sided
                        base.set_editor_property("two_sided", True)
                        unreal.MaterialEditingLibrary.recompile_material(base)
                        unreal.EditorAssetLibrary.save_loaded_asset(base)
                except Exception:
                    pass
                print(f"  Scrub mat: {sm.get_name()}[{i}] = {mi.get_name()} (base={base.get_name()})")

    for pp in manifest.get("props", {}).get("palms", []):
        if "palmtree_1" in pp.lower():
            continue
        sm = unreal.EditorAssetLibrary.load_asset(pp)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        sm_mats = list(sm.get_editor_property("static_materials"))
        for i, smat in enumerate(sm_mats):
            mi = smat.get_editor_property("material_interface")
            sname = str(smat.get_editor_property("material_slot_name")).lower()
            mname = (mi.get_name() if mi else "").lower()
            if "leaf" in sname or "frond" in sname or "green" in sname or "leaf" in mname or "leaves" in mname or "foliage" in mname:
                sm.set_material(i, m_palm_leaf)
            elif "bark" in sname or "trunk" in sname or "wood" in sname or "brown" in sname or "trunk" in mname:
                sm.set_material(i, m_palm_trunk)
            print(f"  Palm mat: {sm.get_name()}[{i}] slot={sname} orig={mname}")
        unreal.EditorAssetLibrary.save_loaded_asset(sm)
    print("Polished scrub and palm materials for desert palette.")


def main() -> None:
    print("=== COH SLICE BUILD LEVEL START ===")
    layout = load_layout()
    manifest = load_manifest()
    sampler = TerrainSampler(layout)

    # Create fresh level /Game/Maps/Slice/L_DesertStorm
    ensure_dir("/Game/Maps/Slice")
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if unreal.EditorAssetLibrary.does_asset_exist(LEVEL_PATH):
        lvl_sub.new_level("/Temp/COH_TempClear")
        deleted = unreal.EditorAssetLibrary.delete_asset(LEVEL_PATH)
        print(f"delete existing {LEVEL_PATH} -> {deleted}")
    ok = lvl_sub.new_level(LEVEL_PATH)
    print(f"new_level({LEVEL_PATH}) -> {ok}")
    if not ok:
        lvl_sub.load_level(LEVEL_PATH)
        ell_tmp = unreal.EditorLevelLibrary
        for a in list(ell_tmp.get_all_level_actors()):
            if not isinstance(a, (unreal.WorldSettings, unreal.Brush)):
                try:
                    ell_tmp.destroy_actor(a)
                except Exception:
                    pass

    # Assets: RVT + Materials + PCG Graph
    rvt = create_rvt_asset()
    m_ground = build_desert_ground_material(manifest, rvt)
    m_water = build_oasis_water_material(manifest)
    m_road = build_road_ribbon_material(manifest)
    decal_mats = {
        "crater": build_decal_material("M_Decal_Crater", manifest["decals"].get("T_Decal_Crater", {}), opacity_mul=0.94),
        "scorch": build_decal_material("M_Decal_Scorch", manifest["decals"].get("T_Decal_Scorch", {}), opacity_mul=0.86),
        "ruts": build_decal_material("M_Decal_TireRuts", manifest["decals"].get("T_Decal_TireRuts", {}), opacity_mul=0.72, uv_v_tile=2.4),
        "oil": build_decal_material("M_Decal_OilStain", manifest["decals"].get("T_Decal_OilStain", {}), opacity_mul=0.88),
    }
    pcg_graph = build_pcg_graph(manifest)
    _polish_scrub_and_palm_materials(manifest)

    ell = unreal.EditorLevelLibrary

    # 1. Nanite Terrain StaticMeshActor (RVT writer)
    sm_terrain = unreal.EditorAssetLibrary.load_asset(manifest["meshes"]["terrain"])
    t_actor = ell.spawn_actor_from_object(sm_terrain, unreal.Vector(0, 0, 0))
    t_actor.set_actor_label("Terrain_DesertStorm")
    t_actor.set_folder_path("Terrain")
    t_actor.set_editor_property("tags", [unreal.Name("DesertTerrain")])
    smc = t_actor.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_material(0, m_ground)
    smc.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
    smc.set_editor_property("cast_shadow", True)
    try:
        smc.set_editor_property("runtime_virtual_textures", [rvt])
        smc.set_editor_property(
            "virtual_texture_render_pass_type", unreal.RuntimeVirtualTextureMainPassType.ALWAYS
        )
    except Exception as e:
        print(f"WARN: terrain RVT binding: {e}")

    # 2. RuntimeVirtualTextureVolume spanning full 1008 m x 1008 m map
    rvt_vol = ell.spawn_actor_from_class(
        unreal.RuntimeVirtualTextureVolume, unreal.Vector(-50400.0, -50400.0, -400.0)
    )
    rvt_vol.set_actor_label("RVT_Volume_DesertGround")
    rvt_vol.set_folder_path("Terrain")
    rvt_vol.set_actor_scale3d(unreal.Vector(100800.0, 100800.0, 4000.0))
    rvc = rvt_vol.get_component_by_class(unreal.RuntimeVirtualTextureComponent)
    if rvc:
        rvc.set_editor_property("virtual_texture", rvt)

    # 3. Oasis pond water disc
    if manifest["meshes"].get("oasis_pond"):
        sm_pond = unreal.EditorAssetLibrary.load_asset(manifest["meshes"]["oasis_pond"])
        p_actor = ell.spawn_actor_from_object(sm_pond, unreal.Vector(0, 0, 0))
        p_actor.set_actor_label("Oasis_Pond")
        p_actor.set_folder_path("Terrain")
        pm = p_actor.get_component_by_class(unreal.StaticMeshComponent)
        pm.set_material(0, m_water)
        pm.set_editor_property("cast_shadow", False)
        pm.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    # 4. Dirt road ribbons + metadata SplineComponent
    for key, label in [("road_main", "DirtRoad_Main"), ("road_oasis", "DirtRoad_Oasis")]:
        if manifest["meshes"].get(key):
            sm_r = unreal.EditorAssetLibrary.load_asset(manifest["meshes"][key])
            r_actor = ell.spawn_actor_from_object(sm_r, unreal.Vector(0, 0, 0))
            r_actor.set_actor_label(label)
            r_actor.set_folder_path("Terrain")
            rm = r_actor.get_component_by_class(unreal.StaticMeshComponent)
            rm.set_material(0, m_road)
            rm.set_editor_property("cast_shadow", False)
            rm.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    sp_actor = ell.spawn_actor_from_class(unreal.Actor, unreal.Vector(0, 0, 0))
    sp_actor.set_actor_label("RoadSpline_Main")
    sp_actor.set_folder_path("Terrain")
    sc = _add_component(sp_actor, unreal.SplineComponent)
    if sc:
        sc.clear_spline_points()
        for i, pt in enumerate(layout["main_road_pts"]):
            sc.add_spline_point(unreal.Vector(pt[0] * 100.0, pt[1] * 100.0, pt[2] * 100.0), unreal.SplineCoordinateSpace.WORLD, i == len(layout["main_road_pts"]) - 1)

    # 5. Lighting & PostProcess
    setup_lighting_and_ppv()

    # 6. PCG Volume referencing PCG_DesertScatter
    if pcg_graph:
        pcg_vol = ell.spawn_actor_from_class(unreal.PCGVolume, unreal.Vector(0, 0, 500))
        pcg_vol.set_actor_label("PCG_Volume_DesertScatter")
        pcg_vol.set_folder_path("Scatter")
        pcg_vol.set_actor_scale3d(unreal.Vector(400.0, 400.0, 30.0))
        for bc in pcg_vol.get_components_by_class(unreal.PrimitiveComponent):
            bc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        pcg_comp = pcg_vol.get_component_by_class(unreal.PCGComponent)
        if pcg_comp:
            try:
                pcg_comp.set_graph(pcg_graph)
            except Exception as e:
                print(f"WARN: pcg_comp.set_graph: {e}")

    # 7. Deterministic terrain-aware HISM scatter (boulders, cliffs, rocks, scrub clusters, palms)
    scatter_environment(manifest, layout, sampler)

    # 8. Ground decals (tire ruts, craters/scorches, oil stains)
    place_decals(decal_mats, layout, sampler)

    # 8b. Modular desert kit dressing (West Compound, FOB, East Refinery, Frontline)
    if unreal.EditorAssetLibrary.does_directory_exist("/Game/Environment/Desert/Kit/Meshes"):
        try:
            import dress_kit
            dress_kit.dress_all(sampler)
        except Exception as e:
            print(f"WARN: dress_kit failed: {e}")

    # 9. PlayerStart + Reference Cameras
    c = layout["compound"]
    ell.spawn_actor_from_class(
        unreal.PlayerStart,
        unreal.Vector(c["cx"] * 100.0, c["cy"] * 100.0, (c["z"] + 1.2) * 100.0),
    ).set_actor_label("PlayerStart_DesertStorm")
    spawn_cameras(layout, sampler)

    # Save level & dirty packages
    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== COH SLICE BUILD LEVEL END ===")


if __name__ == "__main__":
    main()
