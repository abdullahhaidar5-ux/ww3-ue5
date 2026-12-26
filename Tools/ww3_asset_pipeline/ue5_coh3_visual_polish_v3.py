#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Visual Polish Pass V3 (Sunlit Foliage, Volumetric Cloud Shaders, Deep Mediterranean Water, Legacy Tree Purge).

Transforms dark-grey Interchange foliage into lush sunlit Mediterranean olive-green
MSM_TwoSidedFoliage, builds camera-facing volumetric explosion smoke/fire materials
for AWW3FXActor, refines M_WW3_CoH3_Water to realistic CoH3 Mediterranean slate-navy
with crisp fine wind ripples, and purges legacy low-poly pyramid trees from WW3_Main.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\coh3_polish_v3_report.json")


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def load_or_create_material(pkg_path: str) -> Optional[unreal.Material]:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.Material):
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mat = asset_tools.create_asset(name, parent, unreal.Material, unreal.MaterialFactoryNew())
    return mat if isinstance(mat, unreal.Material) else None


def load_or_create_mi(pkg_path: str, parent_mat: unreal.MaterialInterface) -> Optional[unreal.MaterialInstanceConstant]:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.set_material_instance_parent(obj, parent_mat)
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mi = asset_tools.create_asset(name, parent, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if isinstance(mi, unreal.MaterialInstanceConstant):
        mel.set_material_instance_parent(mi, parent_mat)
        return mi
    return None


# ==============================================================================
# 1. Sunlit Mediterranean Two-Sided Foliage Master Materials & Asset Rebinding
# ==============================================================================
def build_foliage_masters_and_rebind() -> Dict[str, Any]:
    def make_foliage_master(pkg: str, masked: bool) -> Optional[unreal.Material]:
        mat = load_or_create_material(pkg)
        if mat is None:
            return None
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        safe_set(mat, "two_sided", True)
        if masked:
            safe_set(mat, "opacity_mask_clip_value", 0.32)
        safe_set(mat, "used_with_instanced_static_meshes", True)

        # Fallback texture
        def_diff = eal.load_asset("/Game/Textures/CoH3_PBR/sparse_grass/T_PH_sparse_grass_diff")
        def_nor = eal.load_asset("/Game/Textures/CoH3_PBR/sparse_grass/T_PH_sparse_grass_nor")

        p_diff = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -740, -180)
        p_diff.set_editor_property("parameter_name", "DiffuseTex")
        if isinstance(def_diff, unreal.Texture2D):
            p_diff.set_editor_property("texture", def_diff)

        p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -740, -380)
        p_tint.set_editor_property("parameter_name", "LeafTint")
        p_tint.set_editor_property("default_value", unreal.LinearColor(1.05, 1.28, 0.72, 1.0))

        # Lift & tint texture toward rich warm sunlit Mediterranean olive/sage green
        # Mix 62% real texture * LeafTint + 38% warm olive-green base so dark Interchange scans stay vibrant & natural!
        mul_c = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -420, -240)
        mel.connect_material_expressions(p_diff, "RGB", mul_c, "A")
        mel.connect_material_expressions(p_tint, "", mul_c, "B")

        p_lift = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -420, -400)
        p_lift.set_editor_property("parameter_name", "OliveLift")
        p_lift.set_editor_property("default_value", unreal.LinearColor(0.08, 0.13, 0.04, 1.0))

        add_c = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -200, -240)
        mel.connect_material_expressions(mul_c, "", add_c, "A")
        mel.connect_material_expressions(p_lift, "", add_c, "B")
        mel.connect_material_property(add_c, "", unreal.MaterialProperty.MP_BASE_COLOR)

        # Warm golden backlit subsurface transmission (CoH3 afternoon sunlight through canopy!)
        p_sss = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -200, -60)
        p_sss.set_editor_property("parameter_name", "SubsurfaceMul")
        p_sss.set_editor_property("default_value", unreal.LinearColor(0.62, 0.74, 0.24, 1.0))
        mul_sss = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 20, -80)
        mel.connect_material_expressions(add_c, "", mul_sss, "A")
        mel.connect_material_expressions(p_sss, "", mul_sss, "B")
        mel.connect_material_property(mul_sss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR)

        if masked:
            mel.connect_material_expressions(p_diff, "A", p_diff, "UVs") if False else None
            mel.connect_material_property(p_diff, "A", unreal.MaterialProperty.MP_OPACITY_MASK)

        # Normal map
        p_nor = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -540, 220)
        p_nor.set_editor_property("parameter_name", "NormalTex")
        p_nor.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        if isinstance(def_nor, unreal.Texture2D):
            p_nor.set_editor_property("texture", def_nor)
        mel.connect_material_property(p_nor, "RGB", unreal.MaterialProperty.MP_NORMAL)

        kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 0, 120); kr.set_editor_property("r", 0.68)
        ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 0, 200); ks.set_editor_property("r", 0.26)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(ks, "", unreal.MaterialProperty.MP_SPECULAR)

        mel.recompile_material(mat)
        eal.save_asset(pkg, only_if_is_dirty=False)
        return mat

    m_masked = make_foliage_master("/Game/Materials/M_WW3_CoH3_FoliageMasked", True)
    m_opaque = make_foliage_master("/Game/Materials/M_WW3_CoH3_FoliageOpaque", False)
    if not m_masked or not m_opaque:
        return {"status": "MASTER_FAIL"}

    # Ensure every leaf/grass/fern/scrub mesh uses sunlit Mediterranean olive/sage green foliage materials!
    # Map: mesh_name -> list of (slot_match_substr, masked, diff_tex_path, nor_tex_path, tint_rgba, lift_rgba)
    specs: Dict[str, List[Tuple[str, bool, str, str, Tuple[float, float, float], Tuple[float, float, float]]]] = {
        "island_tree_01": [
            ("leaves", True,
             "/Game/Assets/CoH3_Env/island_tree_01_src/island_tree_01/Textures/04_island_tree_01_leaves_diff-island_tree_01_leaves_alpha",
             "/Game/Assets/CoH3_Env/island_tree_01_src/island_tree_01/Textures/05_island_tree_01_leaves_nor_gl",
             (0.95, 1.38, 0.62), (0.07, 0.14, 0.04)),
        ],
        "island_tree_02": [
            ("leaves", True,
             "/Game/Assets/CoH3_Env/island_tree_02_src/island_tree_02/Textures/04_island_tree_02_leaves_diff-island_tree_02_leaves_alpha",
             "/Game/Assets/CoH3_Env/island_tree_02_src/island_tree_02/Textures/05_island_tree_02_leaves_nor_gl",
             (1.02, 1.42, 0.64), (0.08, 0.15, 0.04)),
        ],
        "island_tree_03": [
            ("leaves", True,
             "/Game/Assets/CoH3_Env/island_tree_03_src/island_tree_03/Textures/04_island_tree_03_leaves_diff-island_tree_03_leaves_alpha",
             "/Game/Assets/CoH3_Env/island_tree_03_src/island_tree_03/Textures/05_island_tree_03_leaves_nor_gl",
             (0.92, 1.32, 0.58), (0.07, 0.13, 0.04)),
        ],
        "jacaranda_tree": [
            ("leaves", True,
             "/Game/Assets/CoH3_Env/jacaranda_tree_src/jacaranda_tree/Textures/03_jacaranda_tree_leaves_diff-jacaranda_tree_leaves_alpha",
             "/Game/Assets/CoH3_Env/jacaranda_tree_src/jacaranda_tree/Textures/04_jacaranda_tree_leaves_nor_gl",
             (0.96, 1.42, 0.60), (0.08, 0.15, 0.04)),
        ],
        "fir_tree_01": [
            ("twig", True,
             "/Game/Assets/CoH3_Env/fir_tree_01_src/fir_tree_01/Textures/09_fir_tree_01_twig_diff-fir_tree_01_twig_alpha",
             "/Game/Assets/CoH3_Env/fir_tree_01_src/fir_tree_01/Textures/10_fir_tree_01_twig_nor_gl",
             (0.75, 1.25, 0.58), (0.05, 0.11, 0.03)),
        ],
        "grass_medium_01": [
            ("", True,
             "/Game/Assets/CoH3_Env/grass_medium_01_src/grass_medium_01/Textures/00_grass_medium_01_diff-grass_medium_01_alpha",
             "/Game/Assets/CoH3_Env/grass_medium_01_src/grass_medium_01/Textures/01_grass_medium_01_nor_gl",
             (1.12, 1.30, 0.62), (0.10, 0.14, 0.04)),
        ],
        "grass_medium_02": [
            ("", True,
             "/Game/Assets/CoH3_Env/grass_medium_02_src/grass_medium_02/Textures/00_grass_medium_02_diff-grass_medium_02_alpha",
             "/Game/Assets/CoH3_Env/grass_medium_02_src/grass_medium_02/Textures/01_grass_medium_02_nor_gl",
             (1.22, 1.28, 0.64), (0.11, 0.13, 0.04)),
        ],
        "grass_bermuda_01": [
            ("", False,
             "/Game/Assets/CoH3_Env/grass_bermuda_01_src/grass_bermuda_01/Textures/00_grass_bermuda_01_diff",
             "/Game/Assets/CoH3_Env/grass_bermuda_01_src/grass_bermuda_01/Textures/01_grass_bermuda_01_nor_gl",
             (1.08, 1.32, 0.60), (0.09, 0.14, 0.04)),
        ],
        "fern_02": [
            ("", True,
             "/Game/Assets/CoH3_Env/fern_02_src/fern_02/Textures/00_fern_02_diff-fern_02_alpha",
             "/Game/Assets/CoH3_Env/fern_02_src/fern_02/Textures/01_fern_02_nor_gl",
             (0.92, 1.36, 0.58), (0.06, 0.13, 0.03)),
        ],
        "didelta_spinosa": [
            ("", False,
             "/Game/Assets/CoH3_Env/didelta_spinosa_src/didelta_spinosa/Textures/00_didelta_spinosa_diff",
             "/Game/Assets/CoH3_Env/didelta_spinosa_src/didelta_spinosa/Textures/01_didelta_spinosa_nor_gl",
             (1.10, 1.28, 0.66), (0.09, 0.13, 0.05)),
        ],
        "othonna_cerarioides": [
            ("", False,
             "/Game/Assets/CoH3_Env/othonna_cerarioides_src/othonna_cerarioides/Textures/00_othonna_cerarioides_diff",
             "/Game/Assets/CoH3_Env/othonna_cerarioides_src/othonna_cerarioides/Textures/01_othonna_cerarioides_nor_gl",
             (1.15, 1.25, 0.68), (0.10, 0.12, 0.05)),
        ],
    }

    rebound: Dict[str, int] = {}
    for mname, slot_specs in specs.items():
        mpkg = f"/Game/Assets/CoH3_Env/{mname}"
        sm = eal.load_asset(mpkg) if eal.does_asset_exist(mpkg) else None
        if not isinstance(sm, unreal.StaticMesh):
            continue
        changed = 0
        for sidx in range(12):
            cur = sm.get_material(sidx)
            if cur is None:
                break
            cur_name = cur.get_name().lower()
            for match_sub, masked, diff_p, nor_p, tint, lift in slot_specs:
                if match_sub and match_sub not in cur_name:
                    continue
                mi_pkg = f"/Game/Materials/CoH3_Foliage/MI_Foliage_{mname}_{sidx}"
                mi = load_or_create_mi(mi_pkg, m_masked if masked else m_opaque)
                if not mi:
                    continue
                dt = eal.load_asset(diff_p) if eal.does_asset_exist(diff_p) else None
                nt = eal.load_asset(nor_p) if eal.does_asset_exist(nor_p) else None
                if isinstance(dt, unreal.Texture2D):
                    safe_set(dt, "srgb", True)
                    mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", dt)
                if isinstance(nt, unreal.Texture2D):
                    mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nt)
                mel.set_material_instance_vector_parameter_value(mi, "LeafTint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
                mel.set_material_instance_vector_parameter_value(mi, "OliveLift", unreal.LinearColor(lift[0], lift[1], lift[2], 1.0))
                mel.update_material_instance(mi)
                eal.save_asset(mi_pkg, only_if_is_dirty=False)
                sm.set_material(sidx, mi)
                changed += 1
                break
        if changed > 0:
            eal.save_asset(mpkg, only_if_is_dirty=False)
        rebound[mname] = changed
    return {"status": "OK", "rebound": rebound}


# ==============================================================================
# 2. True CoH3 Volumetric Billboard Explosion Smoke & Fire Materials (for AWW3FXActor)
# ==============================================================================
def build_volumetric_billboard_fx_materials() -> Dict[str, str]:
    smoke_tex = eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_SmokeCloud")
    fire_tex = eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_FireCloud")

    def make_vol_mat(pkg: str, tex: Optional[unreal.Texture2D], is_fire: bool) -> str:
        mat = load_or_create_material(pkg)
        if not mat or not isinstance(tex, unreal.Texture2D):
            return "ERROR"
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "two_sided", True)

        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1080, 0)
        ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -760, 0)
        ts.set_editor_property("texture", tex)
        mel.connect_material_expressions(uv, "", ts, "UVs")

        # Smooth radial edge guard (zero hard card corners!)
        c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1060, 260)
        c_half.set_editor_property("r", 0.5); c_half.set_editor_property("g", 0.5)
        sub_c = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -880, 240)
        mel.connect_material_expressions(uv, "", sub_c, "A"); mel.connect_material_expressions(c_half, "", sub_c, "B")
        dot_r = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -720, 240)
        mel.connect_material_expressions(sub_c, "", dot_r, "A"); mel.connect_material_expressions(sub_c, "", dot_r, "B")
        k4 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, 340); k4.set_editor_property("r", 4.35)
        r2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -560, 240)
        mel.connect_material_expressions(dot_r, "", r2, "A"); mel.connect_material_expressions(k4, "", r2, "B")
        k1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -560, 340); k1.set_editor_property("r", 1.0)
        inv = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -400, 240)
        mel.connect_material_expressions(k1, "", inv, "A"); mel.connect_material_expressions(r2, "", inv, "B")
        sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -240, 240)
        mel.connect_material_expressions(inv, "", sat, "")
        rad = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 240)
        mel.connect_material_expressions(sat, "", rad, "A"); mel.connect_material_expressions(sat, "", rad, "B")

        p_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -320)
        p_col.set_editor_property("parameter_name", "Color")
        p_col.set_editor_property("default_value", unreal.LinearColor(0.54, 0.50, 0.44, 0.78) if not is_fire else unreal.LinearColor(1.0, 0.52, 0.12, 0.88))

        p_boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -560, -160)
        p_boost.set_editor_property("parameter_name", "EmissiveBoost")
        p_boost.set_editor_property("default_value", 0.92 if not is_fire else 3.6)

        if is_fire:
            # Dark warm soot outer rim + incandescent orange-amber licking fire center (CoH3 Screenshot 4!)
            c_soot = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -440)
            c_soot.set_editor_property("constant", unreal.LinearColor(0.14, 0.11, 0.09, 1.0))
            c_hot = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, -240)
            mel.connect_material_expressions(p_col, "", c_hot, "A"); mel.connect_material_expressions(p_boost, "", c_hot, "B")
            kp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -520, 40); kp.set_editor_property("r", 1.8)
            hp = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, 20)
            mel.connect_material_expressions(ts, "R", hp, "Base"); mel.connect_material_expressions(kp, "", hp, "Exp")
            em = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -40, -260)
            mel.connect_material_expressions(c_soot, "", em, "A"); mel.connect_material_expressions(c_hot, "", em, "B")
            mel.connect_material_expressions(hp, "", em, "Alpha")
            mel.connect_material_property(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        else:
            # Sunlit top-lit CoH3 billowing battlefield smoke/dust cloud (CoH3 Screenshot 6!)
            m1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -240)
            mel.connect_material_expressions(ts, "RGB", m1, "A"); mel.connect_material_expressions(p_col, "", m1, "B")
            m2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -100, -240)
            mel.connect_material_expressions(m1, "", m2, "A"); mel.connect_material_expressions(p_boost, "", m2, "B")
            mel.connect_material_property(m2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        # Opacity = TexAlpha * RadialGuard * Color.A * DepthFade
        a1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 100, 180)
        mel.connect_material_expressions(ts, "A", a1, "A"); mel.connect_material_expressions(rad, "", a1, "B")
        a2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 260, 180)
        mel.connect_material_expressions(a1, "", a2, "A"); mel.connect_material_expressions(p_col, "A", a2, "B")
        df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 420, 180)
        safe_set(df, "fade_distance_default", 110.0)
        mel.connect_material_expressions(a2, "", df, "InOpacity")
        mel.connect_material_property(df, "", unreal.MaterialProperty.MP_OPACITY)

        mel.recompile_material(mat)
        return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"

    return {
        "M_WW3_CoH3_VolSmoke": make_vol_mat("/Game/Materials/M_WW3_CoH3_VolSmoke", smoke_tex, False),
        "M_WW3_CoH3_VolFire":  make_vol_mat("/Game/Materials/M_WW3_CoH3_VolFire", fire_tex, True),
    }


# ==============================================================================
# 3. Refine M_WW3_CoH3_Water — Muted Deep Mediterranean Slate-Navy + Crisp Chop
# ==============================================================================
def refine_coh3_water_material() -> str:
    pkg = "/Game/Materials/M_WW3_CoH3_Water"
    mat = load_or_create_material(pkg)
    if not mat:
        return "ERROR"
    mel.delete_all_material_expressions(mat)
    safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    nor_tex = eal.load_asset("/Game/Textures/CoH3_PBR/coast_sand_01/T_PH_coast_sand_01_nor")
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1480, 0)
    xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1280, 0)
    xy.set_editor_property("r", True); xy.set_editor_property("g", True); xy.set_editor_property("b", False)
    mel.connect_material_expressions(wp, "", xy, "")

    # Fine realistic sea chop (3.5x higher frequency than V2 so zero giant smooth oil blobs!)
    ka = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, -140); ka.set_editor_property("r", 1.0 / 460.0)
    uva = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, -100)
    mel.connect_material_expressions(xy, "", uva, "A"); mel.connect_material_expressions(ka, "", uva, "B")
    pana = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, -100)
    safe_set(pana, "speed_x", 0.022); safe_set(pana, "speed_y", 0.015)
    mel.connect_material_expressions(uva, "", pana, "Coordinate")

    kb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, 140); kb.set_editor_property("r", 1.0 / 820.0)
    uvb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, 120)
    mel.connect_material_expressions(xy, "", uvb, "A"); mel.connect_material_expressions(kb, "", uvb, "B")
    panb = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, 120)
    safe_set(panb, "speed_x", -0.016); safe_set(panb, "speed_y", 0.024)
    mel.connect_material_expressions(uvb, "", panb, "Coordinate")

    # Deep muted Mediterranean slate-navy-teal (matches CoH3 Screenshot 6 top-left!)
    p_shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -340)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.028, 0.056, 0.072, 1.0))

    p_deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -220)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.012, 0.026, 0.044, 1.0))

    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, -460)
    safe_set(fres, "exponent", 3.5); safe_set(fres, "base_reflect_fraction", 0.06)

    c_sky = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -460)
    c_sky.set_editor_property("constant", unreal.LinearColor(0.18, 0.24, 0.29, 1.0))

    nz = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -840, -300)
    safe_set(nz, "scale", 0.00045); safe_set(nz, "levels", 3)
    nz_s = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -680, -300)
    mel.connect_material_expressions(nz, "", nz_s, "")

    wcol = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -340, -260)
    mel.connect_material_expressions(p_deep, "", wcol, "A"); mel.connect_material_expressions(p_shallow, "", wcol, "B")
    mel.connect_material_expressions(nz_s, "", wcol, "Alpha")

    final_c = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -100, -320)
    mel.connect_material_expressions(wcol, "", final_c, "A"); mel.connect_material_expressions(c_sky, "", final_c, "B")
    mel.connect_material_expressions(fres, "", final_c, "Alpha")
    mel.connect_material_property(final_c, "", unreal.MaterialProperty.MP_BASE_COLOR)

    if isinstance(nor_tex, unreal.Texture2D):
        sa = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, -40)
        sa.set_editor_property("texture", nor_tex)
        sa.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pana, "", sa, "UVs")
        sb = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, 160)
        sb.set_editor_property("texture", nor_tex)
        sb.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(panb, "", sb, "UVs")
        n_mix = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -400, 60)
        kh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 260); kh.set_editor_property("r", 0.5)
        mel.connect_material_expressions(sa, "RGB", n_mix, "A"); mel.connect_material_expressions(sb, "RGB", n_mix, "B")
        mel.connect_material_expressions(kh, "", n_mix, "Alpha")
        flat_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -400, 220)
        flat_n.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
        ks_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 340); ks_n.set_editor_property("r", 0.30)
        n_soft = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -160, 100)
        mel.connect_material_expressions(flat_n, "", n_soft, "A"); mel.connect_material_expressions(n_mix, "", n_soft, "B")
        mel.connect_material_expressions(ks_n, "", n_soft, "Alpha")
        mel.connect_material_property(n_soft, "", unreal.MaterialProperty.MP_NORMAL)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 180); kr.set_editor_property("r", 0.24)
    ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 260); ks.set_editor_property("r", 0.55)
    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 340); km.set_editor_property("r", 0.0)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(ks, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"


# ==============================================================================
# 4. Purge Legacy Low-Poly Pyramid Trees (tree1..4) from WW3_Main
# ==============================================================================
def purge_legacy_lowpoly_trees() -> Dict[str, Any]:
    map_path = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(map_path):
        return {"status": "MISSING"}
    level_sub.load_level(map_path)
    purged = 0
    for act in list(actor_sub.get_all_level_actors()):
        if act.get_class().get_name() != "StaticMeshActor":
            continue
        smc = act.get_component_by_class(unreal.StaticMeshComponent)
        sm = smc.get_editor_property("static_mesh") if smc else None
        mname = sm.get_name().lower() if sm else ""
        if mname in ("tree1", "tree2", "tree3", "tree4", "tree_tex", "b_pow"):
            act.destroy_actor()
            purged += 1
    saved = bool(level_sub.save_current_level())
    return {"status": "OK" if saved else "SAVE_FAILED", "purged_legacy_trees": purged}


def main() -> None:
    fol = build_foliage_masters_and_rebind()
    vfx = build_volumetric_billboard_fx_materials()
    wat = refine_coh3_water_material()
    lvl = purge_legacy_lowpoly_trees()
    report = {"foliage": fol, "vol_vfx": vfx, "water": wat, "ww3_main": lvl}
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[CoH3PolishV3] DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
