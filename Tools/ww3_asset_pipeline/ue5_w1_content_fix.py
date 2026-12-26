"""
WW3 (UE 5.8) — Serialized Wave 1 Content Fix & MBT Bounds Audit (`W1-006`)
==========================================================================
Run strictly on the main project checkout AFTER UBT exits 0 and all Editor/Game processes are closed:
  UnrealEditor-Cmd.exe <ProjectDir>/WW3.uproject ^
      -ExecutePythonScript="<ProjectDir>/Tools/ww3_asset_pipeline/ue5_w1_content_fix.py" ^
      -unattended -nop4 -nosplash -NullRHI

Tasks executed:
  1. Rebuilds /Game/Materials/M_WW3_GPU_FogOfWar_PP with exact SM5/SM6-clean parameters:
       - FoWTexture      (TextureSampleParameter2D)
       - FogDisabled     (ScalarParameter, default 0.0)
       - MapBoundsMinXY  (VectorParameter, default (-28000, -22000, 0, 0))
       - MapExtentXY     (VectorParameter, default ( 56000,  44000, 0, 0))
  2. Exposes FactionColor (VectorParameter, safe non-black default) and
     FactionTintStrength (ScalarParameter, default 0.0) on:
       - /Game/Materials/M_WW3_CoH3_MilContainer
       - /Game/Materials/M_WW3_CoH3_Concrete
     so faction flags & compound curbs tint cleanly instead of rendering solid black.
  3. Inspects /Game/Assets/BakedModels/ for m_karrar, m_t72, and m_t90 StaticMesh bounds
     & aspect ratios, logging any anomalous vertical spikes (Extent.Z > 450 cm or Size.Z > 450 cm)
     to <ProjectDir>/_Staging/Logs/w1_content_fix_report.json.
  4. Saves all modified assets cleanly via unreal.EditorAssetLibrary.save_asset().
"""

import json
from pathlib import Path
from typing import Any, Dict, List, Optional

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

ANOMALOUS_MBT_Z_THRESHOLD_CM = 450.0
MBT_INSPECT_KEYWORDS = ("m_karrar", "m_t72", "m_t90")


def safe_set_prop(obj: Any, prop_name: str, value: Any) -> bool:
    try:
        obj.set_editor_property(prop_name, value)
        return True
    except Exception as exc:
        unreal.log_warning(f"[W1ContentFix] Property '{prop_name}' on {obj}: {exc}")
        return False


def load_or_create_material(pkg_path: str) -> Optional[unreal.Material]:
    if eal.does_asset_exist(pkg_path):
        asset = eal.load_asset(pkg_path)
        if isinstance(asset, unreal.Material):
            return asset
        unreal.log_error(f"[W1ContentFix] Asset at {pkg_path} is not a UMaterial ({type(asset)})")
        return None

    folder, name = pkg_path.rsplit("/", 1)
    created = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    if isinstance(created, unreal.Material):
        unreal.log(f"[W1ContentFix] Created missing material {pkg_path}")
        return created
    return None


def load_optional_texture(pkg_path: str) -> Optional[unreal.Texture2D]:
    if not eal.does_asset_exist(pkg_path):
        return None
    tex = eal.load_asset(pkg_path)
    return tex if isinstance(tex, unreal.Texture2D) else None


def rebuild_gpu_fow_post_process_material() -> Dict[str, Any]:
    """
    Rebuilds /Game/Materials/M_WW3_GPU_FogOfWar_PP with strictly typed SM5/SM6 expressions:
      UV = clamp((WorldPos.XY - MapBoundsMinXY.XY) / max(MapExtentXY.XY, float2(1, 1)), 0, 1)
      Shroud = lerp(0.48, 1.0, FoWTexture(UV).R)
      FinalMult = lerp(Shroud, 1.0, saturate(FogDisabled))
      Emissive = SceneTexture(PostProcessInput0).RGB * FinalMult
    """
    pkg_path = "/Game/Materials/M_WW3_GPU_FogOfWar_PP"
    mat = load_or_create_material(pkg_path)
    if mat is None:
        return {"status": "ERROR", "reason": f"Could not load or create {pkg_path}"}

    mel.delete_all_material_expressions(mat)
    safe_set_prop(mat, "material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
    safe_set_prop(mat, "blendable_location", unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)

    # 1. SceneColor (PostProcessInput0) masked strictly to RGB (float3) for SM5/SM6
    st = mel.create_material_expression(mat, unreal.MaterialExpressionSceneTexture, -760, -220)
    st.set_editor_property("scene_texture_id", unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    st_rgb = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -500, -220)
    st_rgb.set_editor_property("r", True)
    st_rgb.set_editor_property("g", True)
    st_rgb.set_editor_property("b", True)
    st_rgb.set_editor_property("a", False)
    mel.connect_material_expressions(st, "Color", st_rgb, "")

    # 2. WorldPosition.XY -> UV using MapBoundsMinXY & MapExtentXY (supports arbitrary non-square map extents)
    wpos = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1380, 100)
    wxy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1160, 100)
    wxy.set_editor_property("r", True)
    wxy.set_editor_property("g", True)
    wxy.set_editor_property("b", False)
    wxy.set_editor_property("a", False)
    mel.connect_material_expressions(wpos, "", wxy, "")

    p_min = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1380, 260)
    p_min.set_editor_property("parameter_name", "MapBoundsMinXY")
    p_min.set_editor_property("default_value", unreal.LinearColor(-28000.0, -22000.0, 0.0, 0.0))
    min_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1160, 260)
    min_xy.set_editor_property("r", True)
    min_xy.set_editor_property("g", True)
    min_xy.set_editor_property("b", False)
    min_xy.set_editor_property("a", False)
    mel.connect_material_expressions(p_min, "", min_xy, "")

    p_ext = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1380, 460)
    p_ext.set_editor_property("parameter_name", "MapExtentXY")
    p_ext.set_editor_property("default_value", unreal.LinearColor(56000.0, 44000.0, 0.0, 0.0))
    ext_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1160, 460)
    ext_xy.set_editor_property("r", True)
    ext_xy.set_editor_property("g", True)
    ext_xy.set_editor_property("b", False)
    ext_xy.set_editor_property("a", False)
    mel.connect_material_expressions(p_ext, "", ext_xy, "")

    k_eps2 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1160, 620)
    k_eps2.set_editor_property("r", 1.0)
    k_eps2.set_editor_property("g", 1.0)
    ext_safe = mel.create_material_expression(mat, unreal.MaterialExpressionMax, -960, 480)
    mel.connect_material_expressions(ext_xy, "", ext_safe, "A")
    mel.connect_material_expressions(k_eps2, "", ext_safe, "B")

    rel_xy = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -960, 160)
    mel.connect_material_expressions(wxy, "", rel_xy, "A")
    mel.connect_material_expressions(min_xy, "", rel_xy, "B")

    uv_div = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -780, 220)
    mel.connect_material_expressions(rel_xy, "", uv_div, "A")
    mel.connect_material_expressions(ext_safe, "", uv_div, "B")

    uv_clamp = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -600, 220)
    mel.connect_material_expressions(uv_div, "", uv_clamp, "")

    # 3. Sample FoWTexture (match sampler_type to default texture sRGB flag so SM5/SM6 compiles with 0 warnings)
    p_tex = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -380, 220)
    p_tex.set_editor_property("parameter_name", "FoWTexture")
    t_def = eal.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    if isinstance(t_def, unreal.Texture2D):
        p_tex.set_editor_property("texture", t_def)
        is_srgb = bool(t_def.get_editor_property("srgb"))
        p_tex.set_editor_property(
            "sampler_type",
            unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if is_srgb else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        )
    mel.connect_material_expressions(uv_clamp, "", p_tex, "UVs")

    # 4. CoH3 Tactical Shroud Curve + FogDisabled Bypass
    k_shroud = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 20)
    k_shroud.set_editor_property("r", 0.48)
    k_one = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 100)
    k_one.set_editor_property("r", 1.0)

    lerp_vis = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 120)
    mel.connect_material_expressions(k_shroud, "", lerp_vis, "A")
    mel.connect_material_expressions(k_one, "", lerp_vis, "B")
    mel.connect_material_expressions(p_tex, "R", lerp_vis, "Alpha")

    p_disabled = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -360, 440)
    p_disabled.set_editor_property("parameter_name", "FogDisabled")
    p_disabled.set_editor_property("default_value", 0.0)
    sat_disabled = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -160, 440)
    mel.connect_material_expressions(p_disabled, "", sat_disabled, "")

    lerp_final = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, 180)
    mel.connect_material_expressions(lerp_vis, "", lerp_final, "A")
    mel.connect_material_expressions(k_one, "", lerp_final, "B")
    mel.connect_material_expressions(sat_disabled, "", lerp_final, "Alpha")

    mul_out = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 260, -40)
    mel.connect_material_expressions(st_rgb, "", mul_out, "A")
    mel.connect_material_expressions(lerp_final, "", mul_out, "B")

    mel.connect_material_property(mul_out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg_path, only_if_is_dirty=False))

    unreal.log(f"[W1ContentFix] Rebuilt & saved {pkg_path} (saved={saved})")
    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "asset": pkg_path,
        "parameters": {
            "FoWTexture": "TextureSampleParameter2D",
            "FogDisabled": 0.0,
            "MapBoundsMinXY": [-28000.0, -22000.0, 0.0, 0.0],
            "MapExtentXY": [56000.0, 44000.0, 0.0, 0.0],
        },
        "saved": saved,
    }


def rebuild_faction_tintable_pbr_material(
    pkg_path: str,
    diffuse_tex_path: str,
    normal_tex_path: str,
    rough_tex_path: str,
    uv_tiling: float,
    base_tint: unreal.LinearColor,
    default_faction_color: unreal.LinearColor,
    default_roughness: float,
    default_metallic: float,
) -> Dict[str, Any]:
    """
    Rebuilds a CoH3 PBR surface material exposing FactionColor (VectorParameter) and
    FactionTintStrength (ScalarParameter, default 0.0) while preserving weathered surface texture detail.
    """
    mat = load_or_create_material(pkg_path)
    if mat is None:
        return {"status": "ERROR", "asset": pkg_path, "reason": "Could not load or create material"}

    t_diff = load_optional_texture(diffuse_tex_path)
    t_norm = load_optional_texture(normal_tex_path)
    t_rough = load_optional_texture(rough_tex_path)

    mel.delete_all_material_expressions(mat)
    safe_set_prop(mat, "used_with_instanced_static_meshes", True)

    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -980, 0)
    uv.set_editor_property("u_tiling", uv_tiling)
    uv.set_editor_property("v_tiling", uv_tiling)

    # Base textured albedo
    k_base = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -720, -260)
    k_base.set_editor_property("constant", base_tint)

    if t_diff is not None:
        sd = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -720, -80)
        sd.set_editor_property("texture", t_diff)
        mel.connect_material_expressions(uv, "", sd, "UVs")

        base_albedo = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, -180)
        mel.connect_material_expressions(sd, "RGB", base_albedo, "A")
        mel.connect_material_expressions(k_base, "", base_albedo, "B")

        # Preserve weathered grime modulation under faction tint so flags & curbs never look flat or solid black
        k_detail_lo = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, 120)
        k_detail_lo.set_editor_property("r", 0.48)
        k_detail_hi = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, 190)
        k_detail_hi.set_editor_property("r", 1.0)
        detail_mod = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -480, 40)
        mel.connect_material_expressions(k_detail_lo, "", detail_mod, "A")
        mel.connect_material_expressions(k_detail_hi, "", detail_mod, "B")
        mel.connect_material_expressions(sd, "RGB", detail_mod, "Alpha")
    else:
        base_albedo = k_base
        detail_mod = None

    # FactionColor (VectorParameter) + FactionTintStrength (ScalarParameter, default 0.0)
    p_fac_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -480, 220)
    p_fac_col.set_editor_property("parameter_name", "FactionColor")
    p_fac_col.set_editor_property("default_value", default_faction_color)

    if detail_mod is not None:
        tinted_albedo = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -240, 140)
        mel.connect_material_expressions(p_fac_col, "", tinted_albedo, "A")
        mel.connect_material_expressions(detail_mod, "", tinted_albedo, "B")
    else:
        tinted_albedo = p_fac_col

    p_fac_str = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -480, 420)
    p_fac_str.set_editor_property("parameter_name", "FactionTintStrength")
    p_fac_str.set_editor_property("default_value", 0.0)
    sat_str = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -240, 420)
    mel.connect_material_expressions(p_fac_str, "", sat_str, "")

    final_albedo = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -20, -40)
    mel.connect_material_expressions(base_albedo, "", final_albedo, "A")
    mel.connect_material_expressions(tinted_albedo, "", final_albedo, "B")
    mel.connect_material_expressions(sat_str, "", final_albedo, "Alpha")
    mel.connect_material_property(final_albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal map
    if t_norm is not None:
        sn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -480, 560)
        sn.set_editor_property("texture", t_norm)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)

    # Roughness (modulated by roughness map if available, else scalar default)
    if t_rough is not None:
        sr = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -480, 760)
        sr.set_editor_property("texture", t_rough)
        is_srgb_r = bool(t_rough.get_editor_property("srgb"))
        sr.set_editor_property(
            "sampler_type",
            unreal.MaterialSamplerType.SAMPLERTYPE_COLOR if is_srgb_r else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
        )
        mel.connect_material_expressions(uv, "", sr, "UVs")
        k_rmin = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 740)
        k_rmin.set_editor_property("r", max(0.35, default_roughness - 0.16))
        k_rmax = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 810)
        k_rmax.set_editor_property("r", min(0.96, default_roughness + 0.12))
        lerp_r = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -60, 760)
        mel.connect_material_expressions(k_rmin, "", lerp_r, "A")
        mel.connect_material_expressions(k_rmax, "", lerp_r, "B")
        mel.connect_material_expressions(sr, "R", lerp_r, "Alpha")
        mel.connect_material_property(lerp_r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    else:
        kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -60, 760)
        kr.set_editor_property("r", default_roughness)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -60, 880)
    km.set_editor_property("r", default_metallic)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg_path, only_if_is_dirty=False))

    unreal.log(f"[W1ContentFix] Rebuilt & saved {pkg_path} (saved={saved})")
    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "asset": pkg_path,
        "textures": {
            "diffuse": diffuse_tex_path if t_diff else None,
            "normal": normal_tex_path if t_norm else None,
            "roughness": rough_tex_path if t_rough else None,
        },
        "parameters": ["FactionColor", "FactionTintStrength"],
        "saved": saved,
    }


def inspect_mbt_baked_models() -> Dict[str, Any]:
    """
    Inspects /Game/Assets/BakedModels/ for m_karrar, m_t72, and m_t90 StaticMesh assets,
    recording bounds, aspect ratios, and flagging anomalous vertical spikes (> 450 cm).
    """
    search_root = "/Game/Assets/BakedModels"
    inspected: List[Dict[str, Any]] = []
    anomalies: List[Dict[str, Any]] = []

    if not eal.does_directory_exist(search_root):
        return {
            "status": "MISSING_DIRECTORY",
            "search_root": search_root,
            "inspected_count": 0,
            "anomaly_count": 0,
            "models": [],
            "anomalies": [],
        }

    sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    all_assets = eal.list_assets(search_root, recursive=True, include_folder=False)
    for asset_path in sorted(all_assets):
        lower_path = asset_path.lower()
        if not any(kw in lower_path for kw in MBT_INSPECT_KEYWORDS):
            continue

        pkg = asset_path.split(".")[0]
        asset = eal.load_asset(pkg)
        if not isinstance(asset, unreal.StaticMesh):
            continue

        bbox = asset.get_bounding_box()
        size_x = float(bbox.max.x - bbox.min.x)
        size_y = float(bbox.max.y - bbox.min.y)
        size_z = float(bbox.max.z - bbox.min.z)

        bounds = asset.get_bounds()
        half_ext_x = float(bounds.box_extent.x)
        half_ext_y = float(bounds.box_extent.y)
        half_ext_z = float(bounds.box_extent.z)

        max_xy = max(1.0, size_x, size_y)
        min_xy = max(1.0, min(size_x, size_y))
        z_to_xy_ratio = size_z / max_xy
        xy_aspect = max_xy / min_xy

        lod0_verts = 0
        lod_count = 0
        try:
            lod_count = int(sm_sub.get_lod_count(asset))
            lod0_verts = int(sm_sub.get_number_verts(asset, 0))
        except Exception:
            pass

        # Flag anomalous vertical spike if full height OR half-extent exceeds 450 cm on an MBT
        is_vertical_spike = (size_z > ANOMALOUS_MBT_Z_THRESHOLD_CM) or (half_ext_z > ANOMALOUS_MBT_Z_THRESHOLD_CM)

        entry = {
            "asset": pkg,
            "size_cm": [round(size_x, 2), round(size_y, 2), round(size_z, 2)],
            "extent_cm": [round(half_ext_x, 2), round(half_ext_y, 2), round(half_ext_z, 2)],
            "bbox_min_cm": [round(float(bbox.min.x), 2), round(float(bbox.min.y), 2), round(float(bbox.min.z), 2)],
            "bbox_max_cm": [round(float(bbox.max.x), 2), round(float(bbox.max.y), 2), round(float(bbox.max.z), 2)],
            "z_to_max_xy_ratio": round(z_to_xy_ratio, 3),
            "xy_aspect_ratio": round(xy_aspect, 3),
            "lod_count": lod_count,
            "lod0_verts": lod0_verts,
            "anomalous_vertical_spike": is_vertical_spike,
        }
        inspected.append(entry)
        if is_vertical_spike:
            anomalies.append(entry)
            unreal.log_warning(
                f"[W1ContentFix] ANOMALOUS MBT VERTICAL SPIKE: {pkg} "
                f"SizeZ={size_z:.1f}cm ExtentZ={half_ext_z:.1f}cm (threshold={ANOMALOUS_MBT_Z_THRESHOLD_CM:.0f}cm)"
            )

    return {
        "status": "OK",
        "search_root": search_root,
        "threshold_z_cm": ANOMALOUS_MBT_Z_THRESHOLD_CM,
        "inspected_count": len(inspected),
        "anomaly_count": len(anomalies),
        "models": inspected,
        "anomalies": anomalies,
    }


def main() -> None:
    project_dir = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()))
    report_path = project_dir / "_Staging" / "Logs" / "w1_content_fix_report.json"

    report: Dict[str, Any] = {
        "project_dir": str(project_dir),
        "fog_of_war_pp": rebuild_gpu_fow_post_process_material(),
        "faction_tint_materials": {
            "M_WW3_CoH3_MilContainer": rebuild_faction_tintable_pbr_material(
                pkg_path="/Game/Materials/M_WW3_CoH3_MilContainer",
                diffuse_tex_path="/Game/Textures/CoH3/T_military_grime_D",
                normal_tex_path="/Game/Textures/CoH3/T_military_grime_N",
                rough_tex_path="/Game/Textures/CoH3/T_military_grime_R",
                uv_tiling=3.0,
                base_tint=unreal.LinearColor(0.26, 0.30, 0.21, 1.0),
                default_faction_color=unreal.LinearColor(0.32, 0.36, 0.26, 1.0),
                default_roughness=0.68,
                default_metallic=0.30,
            ),
            "M_WW3_CoH3_Concrete": rebuild_faction_tintable_pbr_material(
                pkg_path="/Game/Materials/M_WW3_CoH3_Concrete",
                diffuse_tex_path="/Game/Textures/CoH3/T_concrete_wall_D",
                normal_tex_path="/Game/Textures/CoH3/T_concrete_wall_N",
                rough_tex_path="/Game/Textures/CoH3/T_concrete_wall_R",
                uv_tiling=4.0,
                base_tint=unreal.LinearColor(0.46, 0.41, 0.33, 1.0),
                default_faction_color=unreal.LinearColor(0.46, 0.41, 0.33, 1.0),
                default_roughness=0.82,
                default_metallic=0.04,
            ),
        },
        "mbt_bounds_audit": inspect_mbt_baked_models(),
    }

    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[W1ContentFix] COMPLETE — report written to {report_path}")


if __name__ == "__main__":
    main()
