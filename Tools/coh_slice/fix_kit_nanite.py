"""Fix M_KitMaster missing Nanite usage flag (discovered in -game test)
and add soft V-edge feathering to M_Decal_TireRuts so rut strips never end in blunt edges.
"""
from __future__ import annotations

import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import const1, create_or_reset_material, mat_connect, mat_expr, mat_prop, tex_sample


def fix_kit_master() -> None:
    path = "/Game/Environment/Desert/Kit/Materials/M_KitMaster"
    mat = unreal.EditorAssetLibrary.load_asset(path)
    if not isinstance(mat, unreal.Material):
        print(f"WARN: {path} not found")
        return
    for flag in ("used_with_nanite", "used_with_instanced_static_meshes"):
        try:
            mat.set_editor_property(flag, True)
        except Exception as e:
            print(f"WARN: {flag}: {e}")
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Resaved {path} with used_with_nanite=True")

    # Resave every MI_Kit_* so cached flag warnings clear cleanly
    mi_dir = "/Game/Environment/Desert/Kit/Materials"
    for ap in unreal.EditorAssetLibrary.list_assets(mi_dir, recursive=False, include_folder=False):
        a = unreal.EditorAssetLibrary.load_asset(ap)
        if isinstance(a, unreal.MaterialInstanceConstant):
            unreal.EditorAssetLibrary.save_loaded_asset(a)


def soften_tire_ruts_decal() -> None:
    mat_dir = "/Game/Environment/Desert/Materials"
    ta = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Desert/Decals/T_Decal_TireRuts_A")
    tn = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Desert/Decals/T_Decal_TireRuts_N")
    tr = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Desert/Decals/T_Decal_TireRuts_R")
    if not ta:
        return
    mat = create_or_reset_material(mat_dir, "M_Decal_TireRuts")
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    try:
        mat.set_editor_property("decal_blend_mode", unreal.DecalBlendMode.DBM_D_BUFFER_COLOR_NORMAL_ROUGHNESS)
    except Exception:
        pass

    st_color = unreal.MaterialSamplerType.SAMPLERTYPE_COLOR
    st_norm = unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL
    st_masks = unreal.MaterialSamplerType.SAMPLERTYPE_MASKS

    # Tiled UV for pattern + [0..1] UV for soft end fade along V!
    tc_tile = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, -140)
    tc_tile.set_editor_property("v_tiling", 2.4)
    tc_unit = mat_expr(mat, unreal.MaterialExpressionTextureCoordinate, -820, 120)
    mask_v = mat_expr(mat, unreal.MaterialExpressionComponentMask, -620, 120)
    mask_v.set_editor_property("r", False); mask_v.set_editor_property("g", True); mask_v.set_editor_property("b", False); mask_v.set_editor_property("a", False)
    mat_connect(tc_unit, "", mask_v, "")
    # end_fade = saturate(min(v, 1-v) * 4.5)
    one_m = mat_expr(mat, unreal.MaterialExpressionOneMinus, -460, 170)
    mat_connect(mask_v, "", one_m, "")
    mn = mat_expr(mat, unreal.MaterialExpressionMin, -320, 130)
    mat_connect(mask_v, "", mn, "A"); mat_connect(one_m, "", mn, "B")
    mul_f = mat_expr(mat, unreal.MaterialExpressionMultiply, -180, 130)
    mat_connect(mn, "", mul_f, "A"); mat_connect(const1(mat, 4.5, -320, 230), "", mul_f, "B")
    end_fade = mat_expr(mat, unreal.MaterialExpressionSaturate, -40, 130)
    mat_connect(mul_f, "", end_fade, "")

    sa = tex_sample(mat, ta, -460, -240, st_color, tc_tile)
    mat_prop(sa, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    op1 = mat_expr(mat, unreal.MaterialExpressionMultiply, -180, -80)
    mat_connect(sa, "A", op1, "A"); mat_connect(const1(mat, 0.72, -320, -20), "", op1, "B")
    op2 = mat_expr(mat, unreal.MaterialExpressionMultiply, 100, -40)
    mat_connect(op1, "", op2, "A"); mat_connect(end_fade, "", op2, "B")
    mat_prop(op2, "", unreal.MaterialProperty.MP_OPACITY)

    if tn:
        sn = tex_sample(mat, tn, -460, 320, st_norm, tc_tile)
        mat_prop(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    if tr:
        sr = tex_sample(mat, tr, -460, 540, st_masks, tc_tile)
        mat_prop(sr, "R", unreal.MaterialProperty.MP_ROUGHNESS)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print("Rebuilt M_Decal_TireRuts with soft V-edge end fade.")


def main() -> None:
    fix_kit_master()
    soften_tire_ruts_decal()


if __name__ == "__main__":
    main()
