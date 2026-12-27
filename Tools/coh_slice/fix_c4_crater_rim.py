"""Fix M_DesertCraterRim float2-float3 subtract compile error (use Constant 0.5 broadcast)
and slightly boost oasis shoreline boulder/reed presence to soften waterline curve.
"""
from __future__ import annotations

import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import DESERT_ROOT, LEVEL_PATH, const1, const3, create_or_reset_material, mat_connect, mat_expr, mat_prop, tex_sample
from apply_c4 import _lerp, _mul, _smooth_range, _world_xy_uv, _load_tex

TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"


def fix_crater_rim_material() -> None:
    mat = create_or_reset_material(MAT_DIR, "M_DesertCraterRim")
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_Crater_N")
    t_sand_c = _load_tex(f"{TEX_DIR}/T_SandRipples_Color")
    t_sand_n = _load_tex(f"{TEX_DIR}/T_SandRipples_Normal")
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL

    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -920, -100)
    uv_s = _world_xy_uv(mat, 620.0, 14.0, -1200, -420)
    ts = tex_sample(mat, t_sand_c, -640, -420, st_c, uv_s)
    s_des = mat_expr(mat, unreal.MaterialExpressionDesaturation, -420, -420)
    mat_connect(ts, "RGB", s_des, "")
    mat_connect(const1(mat, 0.42, -560, -320), "", s_des, "Fraction")
    sand_col = _mul(mat, s_des, const3(mat, 0.82, 0.78, 0.69, -420, -540), -220, -420)

    # Scalar 0.5 broadcasts cleanly to float2 UV (fixes float2 - float3 compile error!)
    sub = mat_expr(mat, unreal.MaterialExpressionSubtract, -700, 140)
    mat_connect(tc, "", sub, "A")
    mat_connect(const1(mat, 0.5, -880, 210), "", sub, "B")
    dist = mat_expr(mat, unreal.MaterialExpressionLength, -520, 140)
    mat_connect(sub, "", dist, "")
    rad_fade = mat_expr(mat, unreal.MaterialExpressionOneMinus, -160, 140)
    mat_connect(_smooth_range(mat, dist, 0.14, 0.44, -360, 140), "", rad_fade, "")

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
    print("Fixed M_DesertCraterRim using scalar 0.5 broadcast -> float2.")


def main() -> None:
    fix_crater_rim_material()
    # Slightly enlarge shoreline reeds & rocks right on the oasis waterline
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    bumped = 0
    for act in eas.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl.startswith("HISM_C4_ShoreReeds_"):
            hism = act.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
            if hism:
                n = hism.get_instance_count()
                for i in range(n):
                    xf = hism.get_instance_transform(i, True)
                    s = xf.scale3d
                    xf.scale3d = unreal.Vector(s.x * 1.45, s.y * 1.45, s.z * 1.75)
                    hism.update_instance_transform(i, xf, True, i == n - 1, False)
                bumped += n
        elif lbl.startswith("HISM_C4_ShoreRocks_"):
            hism = act.get_component_by_class(unreal.HierarchicalInstancedStaticMeshComponent)
            if hism:
                n = hism.get_instance_count()
                for i in range(n):
                    xf = hism.get_instance_transform(i, True)
                    s = xf.scale3d
                    xf.scale3d = unreal.Vector(s.x * 1.65, s.y * 1.65, s.z * 1.35)
                    hism.update_instance_transform(i, xf, True, i == n - 1, False)
    print(f"Boosted shoreline reed height ({bumped} tufts) and boulder scale.")
    lvl_sub.save_current_level()


if __name__ == "__main__":
    main()
