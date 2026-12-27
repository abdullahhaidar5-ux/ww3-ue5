"""Fix M_Decal_TireRuts UV axis swap so the TWO parallel tracks stretch cleanly along the
long decal axis (28 m) instead of tiling sideways into short 4 m polka-dot squares!
"""
from __future__ import annotations

import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import DESERT_ROOT, const1, create_or_reset_material, mat_connect, mat_expr, mat_prop, scalar_param, tex_sample
from apply_c4 import _mul, _sat, _load_tex

DECAL_DIR = f"{DESERT_ROOT}/Decals"
MAT_DIR = f"{DESERT_ROOT}/Materials"


def main() -> None:
    ta = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_A")
    tn = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_N")
    tr = _load_tex(f"{DECAL_DIR}/T_Decal_TireRuts_R")

    mat = create_or_reset_material(MAT_DIR, "M_Decal_TireRuts")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    st_c = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_n = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_m = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    # UE DecalComponent (pitch=-90): U runs along LONG DecalSize.Z axis (26-30m), V runs across WIDTH DecalSize.Y (4.4m)!
    # Our texture T_Decal_TireRuts has the 2 tracks across tex_U (0.22 & 0.78) and tiling along tex_V!
    # So map: sample_UV = (decal_V, decal_U * 5.0) and fade ends along decal_U!
    tc = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -1040, -100)
    mu = mat_expr(mat, unreal.MaterialExpressionComponentMask, -840, -180)
    mu.set_editor_property("r", True); mu.set_editor_property("g", False); mu.set_editor_property("b", False); mu.set_editor_property("a", False)
    mv = mat_expr(mat, unreal.MaterialExpressionComponentMask, -840, -40)
    mv.set_editor_property("r", False); mv.set_editor_property("g", True); mv.set_editor_property("b", False); mv.set_editor_property("a", False)
    mat_connect(tc, "", mu, "")
    mat_connect(tc, "", mv, "")

    u_rep = _mul(mat, mu, const1(mat, 5.0, -840, -280), -660, -200)
    uv_rot = mat_expr(mat, unreal.MaterialExpressionAppendVector, -480, -120)
    mat_connect(mv, "", uv_rot, "A")     # tex_U = decal_V (2 parallel tracks across width!)
    mat_connect(u_rep, "", uv_rot, "B")  # tex_V = decal_U * 5.0 (repeating grousers along length!)

    sa = tex_sample(mat, ta, -280, -220, st_c, uv_rot)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)

    # Smooth end fade along decal_U [0..1] so long 28 m track runs taper seamlessly into sand!
    om = mat_expr(mat, unreal.MaterialExpressionOneMinus, -640, 120)
    mat_connect(mu, "", om, "")
    mn = mat_expr(mat, unreal.MaterialExpressionMin, -480, 60)
    mat_connect(mu, "", mn, "A"); mat_connect(om, "", mn, "B")
    ef = _sat(mat, _mul(mat, mn, const1(mat, 5.0, -480, 170), -320, 80), -160, 80)

    op0 = _mul(mat, sa, const1(mat, 0.90, -140, -20), 20, -80, "A", "")
    op1 = _mul(mat, op0, ef, 180, -40)
    p_fade = scalar_param(mat, "FadeAlpha", 1.0, 20, 140)
    op_final = _mul(mat, op1, _sat(mat, p_fade, 180, 140), 340, 0)
    mat_prop(op_final, "", unreal.MaterialProperty.MP_OPACITY)

    if tn:
        mat_prop(tex_sample(mat, tn, -280, 320, st_n, uv_rot), "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        mat_prop(tex_sample(mat, tr, -280, 540, st_m, uv_rot), "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Fixed M_Decal_TireRuts: swapped U/V (tex_U=decal_V, tex_V=decal_U*5.0) + end_fade along decal_U.")


if __name__ == "__main__":
    main()
