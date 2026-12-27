"""Task E3 polish pass (strictly Content/ + Tools/coh_slice/, NO Source/ edits, NO UBT):
  1. Disable bReceivesDecals on EVERY StaticMeshActor & HISM/ISM in L_DesertStorm
     EXCEPT Terrain_DesertStorm, DirtRoad_*, and CraterRim_*.
  2. Clean up floating/wall-crossing/HQ-clipping straight track decals; keep natural
     convoy tracks from Start_Team0 apron through East Gate (-136, 11.4) into courtyard
     and along DirtRoad_Main; add 4 scorched craters in East Gate killzone (X=-126..-110, Y=5..18).
  3. Break up bullseye donut crater look (re-import asymmetric T_Decal_Crater/Scorch,
     world-space Noise distortion on M_DesertCraterRim); strengthen M_Decal_WallGrime (0.82).
  4. Warm golden-ochre lighting punch (Sun=(255,228,186) 11.0, SkyLight=1.38, Fog=0.018/18m).
  5. Scale down GateE pillars (Z=0.76) & T-walls (0.82, 0.82, 0.74).
  6. Soften blotchy MI_Kit_Container_RustRed & PlasterWhite contrast, calm darker M_OasisWater,
     matte woven OPFOR cloth (RoughnessScale=1.18).
"""
from __future__ import annotations

import math
import os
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
    import_texture,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    tex_sample,
)
from apply_c4 import _lerp, _mul, _sat, _smooth_range, _world_xy_uv, _load_tex, _spawn_decal
from apply_d3 import rebuild_decal_fade_alpha

TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
DECAL_SRC = os.path.join(SCRIPT_DIR, "generated", "decals")
MAT_DIR = f"{DESERT_ROOT}/Materials"
KIT_MAT_DIR = f"{DESERT_ROOT}/Kit/Materials"


def _reimport_craters() -> None:
    for stem in ("T_Decal_Crater", "T_Decal_Scorch"):
        ta = import_texture(os.path.join(DECAL_SRC, f"{stem}_A.png"), DECAL_DIR, f"{stem}_A", is_srgb=True)
        if ta:
            ta.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            ta.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
            ta.modify()
            unreal.EditorAssetLibrary.save_loaded_asset(ta)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_N.png"), DECAL_DIR, f"{stem}_N", is_srgb=False, is_normal=True, flip_green=False)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_R.png"), DECAL_DIR, f"{stem}_R", is_srgb=False)


def rebuild_crater_rim_asymmetric() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand_c = _load_tex(f"{TEX_DIR}/T_SandRipples_Color")
    t_sand_n = _load_tex(f"{TEX_DIR}/T_SandRipples_Normal")
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, -80)
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -1260, 220)
    # Multi-frequency world-space Noise distortion breaks up circular rim & pit symmetry!
    n_warp = mat_expr(mat, unreal.MaterialExpressionNoise, -1020, 220)
    n_warp.set_editor_property("scale", 0.0042)
    n_warp.set_editor_property("levels", 3)
    n_warp.set_editor_property("output_min", -0.14)
    n_warp.set_editor_property("output_max", 0.14)
    mat_connect(wp, "", n_warp, "Position")

    uv_s = _world_xy_uv(mat, 620.0, 14.0, -1300, -440)
    ts = tex_sample(mat, t_sand_c, -660, -440, st_c, uv_s)
    s_des = mat_expr(mat, unreal.MaterialExpressionDesaturation, -440, -440)
    mat_connect(ts, "RGB", s_des, ""); mat_connect(const1(mat, 0.36, -580, -340), "", s_des, "Fraction")
    sand_col = _mul(mat, s_des, const3(mat, 0.85, 0.79, 0.67, -440, -560), -240, -440)

    # Distorted distance from center (0.5)
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, -820, 80)
    mat_connect(tc, "", sub, "A"); mat_connect(const1(mat, 0.5, -980, 140), "", sub, "B")
    dist = mat_expr(mat, unreal.MaterialExpressionLength, -660, 80); mat_connect(sub, "", dist, "")
    dist_w = mat_expr(mat, unreal.MaterialExpressionAdd, -500, 120)
    mat_connect(dist, "", dist_w, "A"); mat_connect(n_warp, "", dist_w, "B")

    rad_fade = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 120)
    mat_connect(_smooth_range(mat, dist_w, 0.12, 0.48, -360, 120), "", rad_fade, "")
    pit_char = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 270)
    mat_connect(_smooth_range(mat, dist_w, 0.04, 0.34, -360, 270), "", pit_char, "")

    sa = tex_sample(mat, ta, -520, -120, st_c, tc)
    w_ash = _mul(mat, sa, rad_fade, 40, -20, "A", "")
    # Blend full asymmetric scorch splats across entire rim lip so NO pale tan donut ring shows!
    scorch_col = _lerp(mat, sand_col, sa, _sat(mat, _mul(mat, w_ash, const1(mat, 1.35, -60, 60), 120, -40), 220, -40), 320, -180, "", "RGB")
    char_col = const3(mat, 0.09, 0.075, 0.058, 220, 120)
    final_col = _lerp(mat, scorch_col, char_col, _mul(mat, pit_char, const1(mat, 0.72, 220, 240), 360, 120), 480, -80)
    mat_prop(final_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    sn_crater = tex_sample(mat, tn, -520, 420, st_n, tc)
    sn_sand = tex_sample(mat, t_sand_n, -520, 620, st_n, uv_s)
    mat_prop(_lerp(mat, sn_sand, sn_crater, rad_fade, 180, 460, "RGB", "RGB"), "", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(const1(mat, 0.94, 180, 600), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.14, 180, 670), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_DesertCraterRim with world-space noise distortion & asymmetric scorch coverage.")


def rebuild_calm_oasis_water() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_OasisWater")
    # Calm darker reflective olive-brown desert pond (NO marbled cloudy swirls!)
    wp = mat_expr(mat, unreal.MaterialExpressionWorldPosition, -740, 220)
    wn = mat_expr(mat, unreal.MaterialExpressionNoise, -480, 220)
    wn.set_editor_property("scale", 0.0045)
    wn.set_editor_property("levels", 2)
    wn.set_editor_property("output_min", -1.0)
    wn.set_editor_property("output_max", 1.0)
    mat_connect(wp, "", wn, "Position")

    mat_prop(const3(mat, 0.058, 0.064, 0.042, 0, -180), "", unreal.MaterialProperty.MP_BASE_COLOR)
    mat_prop(const1(mat, 0.10, 0, -60), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.68, 0, 20), "", unreal.MaterialProperty.MP_SPECULAR)
    mat_prop(const1(mat, 0.0, 0, 100), "", unreal.MaterialProperty.MP_METALLIC)

    rp = _mul(mat, wn, const1(mat, 0.022, -260, 310), -120, 220)
    rx = mat_expr(mat, unreal.MaterialExpressionAppendVector, 40, 220); mat_connect(rp, "", rx, "A"); mat_connect(rp, "", rx, "B")
    rxyz = mat_expr(mat, unreal.MaterialExpressionAppendVector, 180, 220); mat_connect(rx, "", rxyz, "A"); mat_connect(const1(mat, 1.0, 40, 310), "", rxyz, "B")
    nrm = mat_expr(mat, unreal.MaterialExpressionNormalize, 320, 220); mat_connect(rxyz, "", nrm, "VectorInput")
    mat_prop(nrm, "", unreal.MaterialProperty.MP_NORMAL)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_OasisWater (calm darker reflective olive-brown, no marbled swirls).")


def tune_kit_and_soldier_materials() -> None:
    # 1. Soften blotchy MI_Kit_Container_RustRed & reduce rooftop noise contrast on PlasterWhite
    def tune_mi(pkg_dir, name, scalars, vectors=None):
        mi = unreal.EditorAssetLibrary.load_asset(f"{pkg_dir}/{name}")
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            print(f"WARN: missing MI {pkg_dir}/{name}")
            return False
        for k, v in scalars.items():
            unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, k, float(v))
        for k, (r, g, b) in (vectors or {}).items():
            unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(r, g, b, 1.0))
        unreal.MaterialEditingLibrary.update_material_instance(mi)
        unreal.EditorAssetLibrary.save_loaded_asset(mi)
        print(f"  Tuned {name}: {scalars} {vectors or {}}")
        return True

    # Smooth weathered oxide red-brown container (mask blotchy mottling w/ heavier dust!)
    mi_red = unreal.EditorAssetLibrary.load_asset(f"{KIT_MAT_DIR}/MI_Kit_Container_RustRed")
    bc_tan = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Desert/Kit/Textures/T_Kit_Container_Tan_BC")
    if isinstance(mi_red, unreal.MaterialInstanceConstant) and bc_tan:
        unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi_red, "BaseColor", bc_tan)
    tune_mi(KIT_MAT_DIR, "MI_Kit_Container_RustRed", {"DustStrength": 0.56, "RoughnessScale": 1.08}, {"Tint": (0.64, 0.34, 0.27)})
    tune_mi(KIT_MAT_DIR, "MI_Kit_PlasterWhite", {"DustStrength": 0.72, "RoughnessScale": 1.10}, {"Tint": (0.78, 0.73, 0.65)})
    tune_mi(KIT_MAT_DIR, "MI_Kit_PlasterRuined", {"DustStrength": 0.78, "RoughnessScale": 1.12}, {"Tint": (0.74, 0.69, 0.61)})

    # 2. Matte woven cloth on OPFOR soldier MIs under /Game/Characters/Soldiers/**
    for ap in unreal.EditorAssetLibrary.list_assets("/Game/Characters/Soldiers", recursive=True, include_folder=False):
        bn = ap.rsplit("/", 1)[-1].split(".")[0]
        if bn in ("MI_Sol_OPFOR_Uniform", "MI_Sol_OPFOR_Khaki", "MI_Sol_OPFOR_Charcoal"):
            pkg_dir = ap.rsplit("/", 1)[0]
            tune_mi(pkg_dir, bn, {"RoughnessScale": 1.18, "Roughness": 0.94, "Specular": 0.14})


def main() -> None:
    print("=== APPLY E3 START ===")
    _reimport_craters()
    rebuild_decal_fade_alpha("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.94)
    rebuild_decal_fade_alpha("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.78)
    rebuild_decal_fade_alpha("M_Decal_WallGrime", "T_Decal_WallGrime", opacity_mul=0.82)
    rebuild_crater_rim_asymmetric()
    rebuild_calm_oasis_water()
    tune_kit_and_soldier_materials()

    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    layout = load_layout()
    sampler = TerrainSampler(layout)

    # 1. Disable bReceivesDecals on EVERY StaticMeshActor & HISM/ISM EXCEPT terrain, roads & crater rims!
    keep_decals = {"Terrain_DesertStorm", "DirtRoad_Main", "DirtRoad_Oasis"}
    disabled_cnt = 0
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl in keep_decals or lbl.startswith("CraterRim_"):
            continue
        for c in act.get_components_by_class(unreal.PrimitiveComponent):
            if isinstance(c, (unreal.StaticMeshComponent, unreal.InstancedStaticMeshComponent, unreal.HierarchicalInstancedStaticMeshComponent)):
                try:
                    c.set_editor_property("receives_decals", False)
                    disabled_cnt += 1
                except Exception:
                    pass
    print(f"Disabled receives_decals on {disabled_cnt} static structure/prop/HISM components.")

    # 2. Clean up floating/HQ-clipping/wall-crossing straight track decals
    remove_ruts = {
        "Decal_Ruts_Midfield1",
        "Decal_Ruts_Midfield2",
        "Decal_Ruts_Midfield3",
        "Decal_Ruts_Midfield4",
        "Decal_Ruts_FOBEntry",
        "Decal_Ruts_CompoundWest",
        "Decal_Ruts_RefineryTurn",
    }
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl in remove_ruts or lbl.startswith(("Decal_HQRuts_", "Decal_E3_")):
            eas.destroy_actor(act)

    m_ruts = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_TireRuts")
    m_crater = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_Crater")
    m_scorch = unreal.EditorAssetLibrary.load_asset(f"{MAT_DIR}/M_Decal_Scorch")

    # Natural convoy tracks ONLY along Start_Team0 apron -> East Gate (-136, 11.4) -> courtyard & DirtRoad_Main!
    if m_ruts:
        e3_ruts = [
            # From open Team 0 apron (-114, -18) curving cleanly toward East Gate (-136, 11.4)
            ("Decal_E3_Rut_ApronToGate1", -114.0, -4.0, 128.0, 2200.0, 420.0),
            ("Decal_E3_Rut_ApronToGate2", -125.0, 8.0, 162.0, 2200.0, 420.0),
            # Straight down DirtRoad_Main past East Gate & wadi ford
            ("Decal_E3_Rut_GateRoad", -142.0, 11.4, 2.0, 2400.0, 430.0),
            ("Decal_E3_Rut_EastApproach", -102.0, 10.5, 4.0, 2400.0, 430.0),
            # Inside Refinery road gate (aligned with DirtRoad_Main!)
            ("Decal_E3_Rut_RefineryIn", 122.0, -10.0, -10.0, 2400.0, 430.0),
        ]
        for lbl, xm, ym, yaw, ln, wd in e3_ruts:
            _spawn_decal(eas, m_ruts, lbl, "Decals/E3", sampler, xm, ym, yaw, ln, wd)
        print(f"Placed {len(e3_ruts)} natural convoy track decals aligned with East Gate & DirtRoad_Main.")

    # 4 scorched ground craters right in midfield killzone outside East Gate (X=-126..-110, Y=5..18)
    killzone = [
        ("Decal_E3_KZ_Crater1", m_crater, -124.0, 8.5, 28.0, 740.0),
        ("Decal_E3_KZ_Crater2", m_scorch, -118.0, 14.5, 118.0, 680.0),
        ("Decal_E3_KZ_Crater3", m_crater, -111.5, 7.0, 205.0, 780.0),
        ("Decal_E3_KZ_Crater4", m_scorch, -121.0, 17.2, 64.0, 620.0),
    ]
    for lbl, mat, xm, ym, yaw, sz in killzone:
        if mat:
            _spawn_decal(eas, mat, lbl, "Decals/E3", sampler, xm, ym, yaw, sz, sz, depth_cm=450.0)
    print(f"Placed {len(killzone)} scorched craters in East Gate killzone.")

    # 3. Warm golden-ochre lighting punch + scale GateE pillars & T-walls
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "Sun_Afternoon":
            lc = act.get_component_by_class(unreal.DirectionalLightComponent)
            lc.set_editor_property("intensity", 11.0)
            lc.set_editor_property("light_color", unreal.Color(r=255, g=228, b=186, a=255))
            print("  Sun_Afternoon -> intensity=11.0, warm golden (255,228,186)")
        elif lbl == "SkyLight_Desert":
            slc = act.get_component_by_class(unreal.SkyLightComponent)
            slc.set_editor_property("intensity", 1.38)
            slc.set_editor_property("light_color", unreal.Color(r=220, g=216, b=206, a=255))
            print("  SkyLight_Desert -> intensity=1.38")
        elif lbl == "HeightFog_DesertDust":
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            fc.set_editor_property("fog_density", 0.018)
            fc.set_editor_property("start_distance", 1800.0)
            fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.64, 0.56, 0.44, 1.0))
            print("  HeightFog_DesertDust -> density=0.018, start=18m, golden (0.64,0.56,0.44)")
        elif lbl == "Kit_C_GateE":
            act.set_actor_scale3d(unreal.Vector(1.0, 1.42, 0.76))
            print("  Scaled Kit_C_GateE -> (1.0, 1.42, 0.76)")
        elif lbl.startswith(("Kit_FL_CompTWall", "Kit_Ref_TWall")):
            act.set_actor_scale3d(unreal.Vector(0.82, 0.82, 0.74))

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== APPLY E3 END ===")


if __name__ == "__main__":
    main()
