"""Apply Task B3 updates directly to /Game/Environment/Desert and /Game/Maps/Slice/L_DesertStorm
without touching Source/ or running UBT:
  1. Wire MaterialExpressionDecalLifetimeOpacity into M_Decal_Crater, M_Decal_Scorch, M_Decal_TireRuts.
  2. Import SM_DesertCraterRim.fbx + build M_DesertCraterRim + place 5 sculpted crater rims at midfield craters.
  3. Remove unused PCG_Volume_DesertScatter actor (silences PIE No surfaces found warning).
  4. Move AWW3PlayerStartMarker Team 0 -> (-114, -18) and Team 1 -> (104, -12) on open flat pads.
"""
from __future__ import annotations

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
    import_static_mesh,
    load_layout,
    mat_connect,
    mat_expr,
    mat_prop,
    tex_sample,
)

MAT_DIR = f"{DESERT_ROOT}/Materials"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MESH_DIR = f"{DESERT_ROOT}/Meshes"
CRATER_FBX = os.path.join(SCRIPT_DIR, "generated", "meshes", "SM_DesertCraterRim.fbx")


def rebuild_decal_with_lifetime(mat_name: str, tex_stem: str, opacity_mul: float, v_tile: float = 1.0, end_fade: bool = False) -> None:
    ta = unreal.EditorAssetLibrary.load_asset(f"{DECAL_DIR}/{tex_stem}_A")
    tn = unreal.EditorAssetLibrary.load_asset(f"{DECAL_DIR}/{tex_stem}_N")
    tr = unreal.EditorAssetLibrary.load_asset(f"{DECAL_DIR}/{tex_stem}_R")
    if not ta:
        print(f"ERROR: missing {tex_stem}_A")
        return

    mat = create_or_reset_material(MAT_DIR, mat_name)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    try:
        mat.set_editor_property("decal_blend_mode", unreal.DecalBlendMode.DBM_D_BUFFER_COLOR_NORMAL_ROUGHNESS)
    except Exception as e:
        print(f"WARN: {mat_name} decal_blend_mode: {e}")

    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_masks = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, -140)
    if abs(v_tile - 1.0) > 0.01:
        tc.set_editor_property("v_tiling", v_tile)

    sa = tex_sample(mat, ta, -460, -240, st_color, tc)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    op = mat_expr(mat, unreal.MaterialExpressionMultiply, -180, -80)
    mat_connect(sa, "A", op, "A")
    mat_connect(const1(mat, opacity_mul, -340, -10), "", op, "B")

    if end_fade:
        tc_u = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, 120)
        mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -620, 120)
        mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
        mat_connect(tc_u, "", mv, "")
        om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -460, 170)
        mat_connect(mv, "", om, "")
        mn = mat_expr(mat, unreal.MaterialExpressionMin, -320, 130)
        mat_connect(mv, "", mn, "A"); mat_connect(om, "", mn, "B")
        mf = mat_expr(mat, unreal.MaterialExpressionMultiply, -180, 130)
        mat_connect(mn, "", mf, "A"); mat_connect(const1(mat, 4.5, -320, 230), "", mf, "B")
        ef = mat_expr(mat, unreal.MaterialExpressionSaturate, -40, 130)
        mat_connect(mf, "", ef, "")
        op2 = mat_expr(mat, unreal.MaterialExpressionMultiply, 80, -20)
        mat_connect(op, "", op2, "A"); mat_connect(ef, "", op2, "B")
        op = op2

    # Smooth alpha fade via DecalLifetimeOpacity (supports SetFadeOut on recycled battle scars!)
    if hasattr(unreal, "MaterialExpressionDecalLifetimeOpacity"):
        dlo = mat_expr(mat, unreal.MaterialExpressionDecalLifetimeOpacity, 80, 150)
        op_final = mat_expr(mat, unreal.MaterialExpressionMultiply, 260, 20)
        mat_connect(op, "", op_final, "A")
        mat_connect(dlo, "", op_final, "B")
        mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)
        print(f"  {mat_name}: wired DecalLifetimeOpacity")
    else:
        print(f"WARN: MaterialExpressionDecalLifetimeOpacity missing on {mat_name}")
        mat_prop(op, "", unreal.MaterialProperty.MP_OPACITY)

    if tn:
        sn = tex_sample(mat, tn, -460, 320, st_norm, tc)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        sr = tex_sample(mat, tr, -460, 540, st_masks, tc)
        mat_prop(sr, "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)


def build_crater_rim_material() -> unreal.Material:
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = unreal.EditorAssetLibrary.load_asset(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = unreal.EditorAssetLibrary.load_asset(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand = unreal.EditorAssetLibrary.load_asset(f"{DESERT_ROOT}/Textures/T_SandRipples_Color")
    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -740, -100)
    sand_col = const3(mat, 0.56, 0.45, 0.31, -480, -320)
    if t_sand:
        ts = tex_sample(mat, t_sand, -520, -320, st_color, tc)
        s_mul = mat_expr(mat, unreal.MaterialExpressionMultiply, -300, -320)
        mat_connect(ts, "RGB", s_mul, "A")
        mat_connect(const3(mat, 0.78, 0.71, 0.59, -520, -450), "", s_mul, "B")
        sand_col = s_mul
    if ta:
        sa = tex_sample(mat, ta, -520, -80, st_color, tc)
        # Blend outer rim into sandy tone using alpha so edges vanish seamlessly into dunes
        lp = mat_expr(mat, unreal.MaterialExpressionLinearInterpolate, -80, -140)
        mat_connect(sand_col, "", lp, "A")
        mat_connect(sa, "RGB", lp, "B")
        mat_connect(sa, "A", lp, "Alpha")
        mat_prop(lp, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mat_prop(sand_col, "", unreal.MaterialProperty.MP_BASE_COLOR)
    if tn:
        sn = tex_sample(mat, tn, -520, 180, st_norm, tc)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    mat_prop(const1(mat, 0.93, -80, 320), "", unreal.MaterialProperty.MP_ROUGHNESS)
    mat_prop(const1(mat, 0.18, -80, 400), "", unreal.MaterialProperty.MP_SPECULAR)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    return mat


def main() -> None:
    print("=== APPLY B3 START ===")
    # 1. Rebuild 3 battle-scar decal materials with DecalLifetimeOpacity
    rebuild_decal_with_lifetime("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.94)
    rebuild_decal_with_lifetime("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.86)
    rebuild_decal_with_lifetime("M_Decal_TireRuts", "T_Decal_TireRuts", opacity_mul=0.72, v_tile=2.4, end_fade=True)

    # 2. Import sculpted crater rim mesh + material
    sm_crater = import_static_mesh(CRATER_FBX, MESH_DIR, "SM_DesertCraterRim", nanite=False)
    m_crater = build_crater_rim_material()

    # 3. Open L_DesertStorm
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    layout = load_layout()
    sampler = TerrainSampler(layout)

    # Remove unused PCGVolume + any prior sculpted crater rims
    removed_pcg = 0
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl == "PCG_Volume_DesertScatter" or isinstance(act, unreal.PCGVolume):
            eas.destroy_actor(act)
            removed_pcg += 1
        elif lbl.startswith("CraterRim_"):
            eas.destroy_actor(act)
    print(f"Removed {removed_pcg} PCGVolume actor(s).")

    # Place 5 sculpted 3D crater rims at the main midfield blast craters
    if sm_crater:
        crater_spots = [
            ("CraterRim_01_Center", -52.0, -18.0, 14.0, 0.88),
            ("CraterRim_02_CenterEast", 12.0, -6.0, 112.0, 1.05),
            ("CraterRim_03_Battlefield", 48.0, 10.0, 80.0, 0.96),
            ("CraterRim_04_MidSouth", 8.0, 24.0, 255.0, 0.90),
            ("CraterRim_05_MidNorth", -10.0, -34.0, 42.0, 0.84),
        ]
        for lbl, xm, ym, yaw, sc in crater_spots:
            zm = sampler.height_m(xm, ym) - 0.02
            ca = eas.spawn_actor_from_object(
                sm_crater,
                unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0),
                unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0),
            )
            if ca:
                ca.set_actor_label(lbl)
                ca.set_folder_path("Terrain/Craters")
                ca.set_actor_scale3d(unreal.Vector(sc, sc, sc * 0.95))
                smc = ca.get_component_by_class(unreal.StaticMeshComponent)
                if smc:
                    smc.set_material(0, m_crater)
                    smc.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
                    smc.set_editor_property("cast_shadow", True)
                    smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        print(f"Placed {len(crater_spots)} sculpted SM_DesertCraterRim meshes.")

    # 4. Move AWW3PlayerStartMarker to clean open flats clear of walls/tanks/T-walls
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl == "Start_Team0_Compound":
            xm, ym, yaw = -114.0, -18.0, -8.0
            zm = sampler.height_m(xm, ym)
            act.set_actor_location_and_rotation(
                unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 40.0),
                unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0),
                False,
                True,
            )
            act.set_editor_property("hq_facing_yaw_deg", yaw)
            print(f"Moved {lbl} -> ({xm}, {ym}, {zm:.2f})m yaw={yaw}")
        elif lbl == "Start_Team1_Refinery":
            xm, ym, yaw = 104.0, -12.0, 175.0
            zm = sampler.height_m(xm, ym)
            act.set_actor_location_and_rotation(
                unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 40.0),
                unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0),
                False,
                True,
            )
            act.set_editor_property("hq_facing_yaw_deg", yaw)
            print(f"Moved {lbl} -> ({xm}, {ym}, {zm:.2f})m yaw={yaw}")

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    unreal.EditorAssetLibrary.save_directory(DESERT_ROOT, only_if_is_dirty=True, recursive=True)
    print("=== APPLY B3 END ===")


if __name__ == "__main__":
    main()
