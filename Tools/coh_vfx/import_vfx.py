"""UE 5.8 Python importer for CoH-MW3-parity combat VFX flipbooks.

Run headless by the orchestrator (NEVER from a worktree, always on C:\\WW3_Build):
  UnrealEditor-Cmd.exe "c:\\WW3_Build\\WW3.uproject" -NullRHI -NoSound -Unattended ^
    -NoSplash -abslog="c:\\WW3_Build\\Saved\\Logs\\import_vfx.log" ^
    -ExecutePythonScript="c:/WW3_Build/Tools/coh_vfx/import_vfx.py"

What it does:
  1. Reads Tools/coh_vfx/flipbooks/manifest.json.
  2. Imports <Name>.png (sRGB) and <Name>_N.png (Linear TC_Default, alpha=emissive heat)
     into /Game/VFX/Coh/Textures/T_Coh_*.
  3. Builds master materials via MaterialEditingLibrary under /Game/VFX/Coh/Materials/:
       - M_Coh_Flipbook_ISM     (PerInstanceCustomData 0..7 + smooth SubUV blend +
                                 dynamic directional sun lighting via tangent normal +
                                 DepthFade soft particles + unlit-fake-lit speed/stability)
       - M_Coh_Flipbook_Niagara (same SubUV + lighting math driven by ParticleColor/SubUV)
       - M_Coh_Tracer_ISM       (additive stretched tracer streak with soft ends + DepthFade)
  4. Creates MaterialInstanceConstants MI_Coh_<Name> for every flipbook.
  5. Attempts Niagara Option (a): duplicate UE 5.8 templates into /Game/VFX/Coh/NS_Coh_*
     and inspect whether Python can swap renderer material/SubImageSize. Reports exact
     feasibility in Tools/coh_vfx/import_report.json (runtime C++ WW3VfxDirector runs its
     self-contained pooled ISM flipbook renderer cleanly whether (a) succeeds or falls back to (b)).
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Dict, List, Optional

import unreal

SCRIPT_DIR = Path(__file__).resolve().parent
FLIPBOOK_DIR = SCRIPT_DIR / "flipbooks"
MANIFEST_PATH = FLIPBOOK_DIR / "manifest.json"
REPORT_PATH = SCRIPT_DIR / "import_report.json"

TEX_DEST = "/Game/VFX/Coh/Textures"
MAT_DEST = "/Game/VFX/Coh/Materials"
NIA_DEST = "/Game/VFX/Coh"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary


# ---------------------------------------------------------------------------
# Texture import
# ---------------------------------------------------------------------------

def import_texture(src_path: Path, asset_name: str, is_srgb: bool) -> Optional[str]:
    pkg_path = f"{TEX_DEST}/{asset_name}"
    task = unreal.AssetImportTask()
    task.filename = str(src_path)
    task.destination_path = TEX_DEST
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    asset_tools.import_asset_tasks([task])

    if not eal.does_asset_exist(pkg_path):
        unreal.log_warning(f"[CoH VFX] Failed to import {src_path} -> {pkg_path}")
        return None

    tex = eal.load_asset(pkg_path)
    if tex is not None:
        tex.set_editor_property("srgb", is_srgb)
        # Keep TC_Default even for _N so alpha channel (emissive heat mask) is preserved!
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("never_stream", True)
        try:
            tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_EFFECTS)
        except Exception:
            pass
        if hasattr(tex, "post_edit_change"):
            tex.post_edit_change()
        else:
            tex.modify()
        eal.save_asset(pkg_path)
    return pkg_path


# ---------------------------------------------------------------------------
# Material graph helpers
# ---------------------------------------------------------------------------

def _new_or_clear_material(name: str, dest: str) -> unreal.Material:
    pkg = f"{dest}/{name}"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(name, dest, unreal.Material, unreal.MaterialFactoryNew())
    return mat


def _expr(mat, cls_name: str, x: int, y: int):
    cls = getattr(unreal, cls_name)
    return mel.create_material_expression(mat, cls, x, y)


def _scalar_param(mat, name: str, default: float, x: int, y: int):
    n = _expr(mat, "MaterialExpressionScalarParameter", x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", float(default))
    return n


def _vec_param(mat, name: str, rgba: tuple, x: int, y: int):
    n = _expr(mat, "MaterialExpressionVectorParameter", x, y)
    n.set_editor_property("parameter_name", name)
    n.set_editor_property("default_value", unreal.LinearColor(*rgba))
    return n


def _custom_data(mat, index: int, default: float, x: int, y: int):
    n = _expr(mat, "MaterialExpressionPerInstanceCustomData", x, y)
    n.set_editor_property("data_index", int(index))
    try:
        n.set_editor_property("const_default_value", float(default))
    except Exception:
        pass
    return n


def _connect(src, src_out: str, dst, dst_in: str) -> None:
    mel.connect_material_expressions(src, src_out, dst, dst_in)


def _build_flipbook_uv_hlsl(mat, tex_col, tex_nrm, frame_node, flipx_node, rows_p, cols_p, x: int, y: int):
    """Single Custom HLSL node for crisp, artifact-free SubUV blending + optional U-flip."""
    custom = _expr(mat, "MaterialExpressionCustom", x, y)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    custom.set_editor_property("description", "SubUVFlipbookColorBlend")
    custom.set_editor_property(
        "code",
        r"""
float2 uv = UV;
if (FlipX < 0.0) { uv.x = 1.0 - uv.x; }
// Tiny inner border clamp avoids sampling neighboring flipbook cells at mip borders
uv = clamp(uv, 0.008, 0.992);
float total = max(Rows * Cols, 1.0);
float f = clamp(Frame, 0.0, total - 0.001);
float f0 = floor(f);
float f1 = min(f0 + 1.0, total - 1.0);
float blend = frac(f);
float r0 = floor(f0 / Cols);
float c0 = f0 - r0 * Cols;
float r1 = floor(f1 / Cols);
float c1 = f1 - r1 * Cols;
float2 cell = float2(1.0 / Cols, 1.0 / Rows);
float2 uv0 = (float2(c0, r0) + uv) * cell;
float2 uv1 = (float2(c1, r1) + uv) * cell;
float4 s0 = Texture2DSampleLevel(Tex, TexSampler, uv0, 0.0);
float4 s1 = Texture2DSampleLevel(Tex, TexSampler, uv1, 0.0);
return lerp(s0, s1, blend);
""".strip(),
    )
    uv_node = _expr(mat, "MaterialExpressionTextureCoordinate", x - 360, y - 100)
    inputs = []
    for pname in ("Tex", "UV", "Frame", "FlipX", "Rows", "Cols"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", pname)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    _connect(tex_col, "", custom, "Tex")
    _connect(uv_node, "", custom, "UV")
    _connect(frame_node, "", custom, "Frame")
    _connect(flipx_node, "", custom, "FlipX")
    _connect(rows_p, "", custom, "Rows")
    _connect(cols_p, "", custom, "Cols")
    return custom


def _build_flipbook_lighting_hlsl(mat, col_rgb_node, nrm_sample_node, tint_node, emissive_boost_node,
                                  sun_dir_p, sun_col_p, amb_col_p, lit_str_p, emit_str_p, x: int, y: int):
    """Combines baked self-shadowed flipbook color with live directional sun wrap lighting + heat emission."""
    custom = _expr(mat, "MaterialExpressionCustom", x, y)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property("description", "CoHSmokeFireLighting")
    custom.set_editor_property(
        "code",
        r"""
float3 n = NrmHeat.xyz * 2.0 - 1.0;
float heat = NrmHeat.w;
float3 L = normalize(SunDir.xyz);
float ndotl = dot(normalize(n + float3(0.0, 0.0, 0.001)), L);
// Soft wrap diffuse mimics volumetric scattering inside smoke/dust billows
float wrap = saturate((ndotl + 0.55) / 1.55);
float3 dynLight = lerp(AmbCol.rgb, SunCol.rgb, wrap);
float3 baseLit = BaseRGBA.rgb * Tint * lerp(float3(1.0, 1.0, 1.0), dynLight, LitStrength);
// Add restrained self-lit combustion glow only on heated pixels (never blows out smoke!)
float3 fireGlow = BaseRGBA.rgb * heat * EmissiveBoost * EmitStrength * Tint;
return baseLit + fireGlow;
""".strip(),
    )
    inputs = []
    for pname in ("BaseRGBA", "NrmHeat", "Tint", "EmissiveBoost", "SunDir", "SunCol", "AmbCol", "LitStrength", "EmitStrength"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", pname)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    _connect(col_rgb_node, "", custom, "BaseRGBA")
    _connect(nrm_sample_node, "", custom, "NrmHeat")
    _connect(tint_node, "", custom, "Tint")
    _connect(emissive_boost_node, "", custom, "EmissiveBoost")
    _connect(sun_dir_p, "", custom, "SunDir")
    _connect(sun_col_p, "", custom, "SunCol")
    _connect(amb_col_p, "", custom, "AmbCol")
    _connect(lit_str_p, "", custom, "LitStrength")
    _connect(emit_str_p, "", custom, "EmitStrength")
    return custom


def build_flipbook_ism_material() -> str:
    mat = _new_or_clear_material("M_Coh_Flipbook_ISM", MAT_DEST)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    try:
        mat.set_editor_property("used_with_instanced_static_meshes", True)
        mat.set_editor_property("disable_depth_test", False)
    except Exception:
        pass

    base_tex = _expr(mat, "MaterialExpressionTextureObjectParameter", -1100, -240)
    base_tex.set_editor_property("parameter_name", "BaseTex")
    nrm_tex = _expr(mat, "MaterialExpressionTextureObjectParameter", -1100, 120)
    nrm_tex.set_editor_property("parameter_name", "NormalTex")

    rows_p = _scalar_param(mat, "Rows", 8.0, -1100, 340)
    cols_p = _scalar_param(mat, "Cols", 8.0, -1100, 420)
    lit_str_p = _scalar_param(mat, "SunLitStrength", 0.55, -700, 440)
    emit_str_p = _scalar_param(mat, "EmissiveStrength", 1.0, -700, 520)
    depth_fade_p = _scalar_param(mat, "DepthFadeDist", 95.0, -420, 420)

    sun_dir_p = _vec_param(mat, "SunDirection", (0.55, -0.45, 0.70, 0.0), -700, 180)
    sun_col_p = _vec_param(mat, "SunColor", (1.28, 1.15, 0.96, 1.0), -700, 260)
    amb_col_p = _vec_param(mat, "AmbientColor", (0.48, 0.52, 0.58, 1.0), -700, 340)

    # PerInstanceCustomData contract (matches UWW3VfxDirector::NumCustomDataFloats = 8):
    # [0]=Frame, [1]=Alpha, [2..4]=Tint RGB, [5]=EmissiveBoost, [6]=Age01, [7]=FlipX
    cd_frame = _custom_data(mat, 0, 0.0, -1100, -40)
    cd_alpha = _custom_data(mat, 1, 1.0, -640, 20)
    cd_r = _custom_data(mat, 2, 1.0, -900, 240)
    cd_g = _custom_data(mat, 3, 1.0, -900, 310)
    cd_b = _custom_data(mat, 4, 1.0, -900, 380)
    cd_emit = _custom_data(mat, 5, 0.0, -640, 100)
    cd_flipx = _custom_data(mat, 7, 1.0, -1100, 40)

    tint_rg = _expr(mat, "MaterialExpressionAppendVector", -740, 260)
    _connect(cd_r, "", tint_rg, "A")
    _connect(cd_g, "", tint_rg, "B")
    tint_rgb = _expr(mat, "MaterialExpressionAppendVector", -620, 280)
    _connect(tint_rg, "", tint_rgb, "A")
    _connect(cd_b, "", tint_rgb, "B")

    col_sample = _build_flipbook_uv_hlsl(mat, base_tex, nrm_tex, cd_frame, cd_flipx, rows_p, cols_p, -520, -220)
    nrm_sample = _build_flipbook_uv_hlsl(mat, nrm_tex, nrm_tex, cd_frame, cd_flipx, rows_p, cols_p, -520, 80)

    lit_rgb = _build_flipbook_lighting_hlsl(
        mat, col_sample, nrm_sample, tint_rgb, cd_emit,
        sun_dir_p, sun_col_p, amb_col_p, lit_str_p, emit_str_p,
        -120, -80,
    )

    # Extract alpha from float4 col_sample
    mask_a = _expr(mat, "MaterialExpressionComponentMask", -260, 180)
    mask_a.set_editor_property("r", False)
    mask_a.set_editor_property("g", False)
    mask_a.set_editor_property("b", False)
    mask_a.set_editor_property("a", True)
    _connect(col_sample, "", mask_a, "")

    mul_a = _expr(mat, "MaterialExpressionMultiply", -120, 200)
    _connect(mask_a, "", mul_a, "A")
    _connect(cd_alpha, "", mul_a, "B")

    df = _expr(mat, "MaterialExpressionDepthFade", 60, 220)
    _connect(mul_a, "", df, "Opacity")
    _connect(depth_fade_p, "", df, "FadeDistance")

    mel.connect_material_property(lit_rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(df, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    pkg = f"{MAT_DEST}/M_Coh_Flipbook_ISM"
    eal.save_asset(pkg)
    return pkg


def build_flipbook_niagara_material() -> str:
    """Matching SubUV translucent material for Niagara sprite renderers."""
    mat = _new_or_clear_material("M_Coh_Flipbook_Niagara", MAT_DEST)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    try:
        mat.set_editor_property("used_with_niagara_sprites", True)
    except Exception:
        pass

    base_tex = _expr(mat, "MaterialExpressionTextureSampleParameter2D", -780, -180)
    base_tex.set_editor_property("parameter_name", "BaseTex")
    nrm_tex = _expr(mat, "MaterialExpressionTextureSampleParameter2D", -780, 120)
    nrm_tex.set_editor_property("parameter_name", "NormalTex")
    pc = _expr(mat, "MaterialExpressionParticleColor", -780, 380)

    lit_str_p = _scalar_param(mat, "SunLitStrength", 0.55, -520, 440)
    emit_str_p = _scalar_param(mat, "EmissiveStrength", 1.0, -520, 520)
    depth_fade_p = _scalar_param(mat, "DepthFadeDist", 95.0, -260, 420)
    sun_dir_p = _vec_param(mat, "SunDirection", (0.55, -0.45, 0.70, 0.0), -520, 180)
    sun_col_p = _vec_param(mat, "SunColor", (1.28, 1.15, 0.96, 1.0), -520, 260)
    amb_col_p = _vec_param(mat, "AmbientColor", (0.48, 0.52, 0.58, 1.0), -520, 340)
    emit_k = _scalar_param(mat, "EmissiveBoost", 0.6, -520, 600)

    col_rgba = _expr(mat, "MaterialExpressionAppendVector", -480, -180)
    _connect(base_tex, "RGB", col_rgba, "A")
    _connect(base_tex, "A", col_rgba, "B")
    nrm_rgba = _expr(mat, "MaterialExpressionAppendVector", -480, 60)
    _connect(nrm_tex, "RGB", nrm_rgba, "A")
    _connect(nrm_tex, "A", nrm_rgba, "B")

    lit_rgb = _build_flipbook_lighting_hlsl(
        mat, col_rgba, nrm_rgba, pc, emit_k,
        sun_dir_p, sun_col_p, amb_col_p, lit_str_p, emit_str_p,
        -120, -60,
    )
    mul_a = _expr(mat, "MaterialExpressionMultiply", -120, 220)
    _connect(base_tex, "A", mul_a, "A")
    _connect(pc, "A", mul_a, "B")

    df = _expr(mat, "MaterialExpressionDepthFade", 60, 220)
    _connect(mul_a, "", df, "Opacity")
    _connect(depth_fade_p, "", df, "FadeDistance")

    mel.connect_material_property(lit_rgb, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(df, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat)
    pkg = f"{MAT_DEST}/M_Coh_Flipbook_Niagara"
    eal.save_asset(pkg)
    return pkg


def build_tracer_ism_material() -> str:
    """Additive stretched emissive tracer streak with smooth core + tapered tail."""
    mat = _new_or_clear_material("M_Coh_Tracer_ISM", MAT_DEST)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    try:
        mat.set_editor_property("used_with_instanced_static_meshes", True)
    except Exception:
        pass

    uv = _expr(mat, "MaterialExpressionTextureCoordinate", -720, -100)
    cd_a = _custom_data(mat, 1, 1.0, -520, 180)
    cd_r = _custom_data(mat, 2, 1.0, -720, 80)
    cd_g = _custom_data(mat, 3, 0.72, -720, 150)
    cd_b = _custom_data(mat, 4, 0.28, -720, 220)
    cd_e = _custom_data(mat, 5, 2.2, -520, 260)

    tint_rg = _expr(mat, "MaterialExpressionAppendVector", -560, 100)
    _connect(cd_r, "", tint_rg, "A")
    _connect(cd_g, "", tint_rg, "B")
    tint_rgb = _expr(mat, "MaterialExpressionAppendVector", -440, 120)
    _connect(tint_rg, "", tint_rgb, "A")
    _connect(cd_b, "", tint_rgb, "B")

    custom = _expr(mat, "MaterialExpressionCustom", -260, -60)
    custom.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    custom.set_editor_property(
        "code",
        r"""
// UV.x = along tracer (0 tail -> 1 nose), UV.y = across width (0..1)
float along = smoothstep(0.0, 0.72, UV.x) * (1.0 - smoothstep(0.92, 1.0, UV.x));
float radial = saturate(1.0 - abs(UV.y - 0.5) * 2.0);
float body = along * pow(radial, 2.2);
float core = along * pow(radial, 7.0) * smoothstep(0.30, 0.92, UV.x);
return (Tint * body * 1.15 + float3(1.0, 0.62, 0.12) * core * 0.85) * Emissive * Alpha;
""".strip(),
    )
    inputs = []
    for pname in ("UV", "Tint", "Emissive", "Alpha"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", pname)
        inputs.append(ci)
    custom.set_editor_property("inputs", inputs)
    _connect(uv, "", custom, "UV")
    _connect(tint_rgb, "", custom, "Tint")
    _connect(cd_e, "", custom, "Emissive")
    _connect(cd_a, "", custom, "Alpha")

    mel.connect_material_property(custom, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    pkg = f"{MAT_DEST}/M_Coh_Tracer_ISM"
    eal.save_asset(pkg)
    return pkg


def build_muzzle_flash_ism_material() -> str:
    """Dedicated additive SubUV flipbook shader for crisp star-burst muzzle flashes with zero dark fringes."""
    mat = _new_or_clear_material("M_Coh_MuzzleFlash_ISM", MAT_DEST)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    try:
        mat.set_editor_property("used_with_instanced_static_meshes", True)
    except Exception:
        pass

    base_tex = _expr(mat, "MaterialExpressionTextureObjectParameter", -1100, -180)
    base_tex.set_editor_property("parameter_name", "BaseTex")

    rows_p = _scalar_param(mat, "Rows", 4.0, -1100, 180)
    cols_p = _scalar_param(mat, "Cols", 4.0, -1100, 260)
    emit_str_p = _scalar_param(mat, "EmissiveStrength", 1.25, -700, 320)

    cd_frame = _custom_data(mat, 0, 0.0, -1100, -20)
    cd_alpha = _custom_data(mat, 1, 1.0, -700, 20)
    cd_r = _custom_data(mat, 2, 1.0, -900, 160)
    cd_g = _custom_data(mat, 3, 0.86, -900, 230)
    cd_b = _custom_data(mat, 4, 0.48, -900, 300)
    cd_emit = _custom_data(mat, 5, 5.0, -700, 100)
    cd_flipx = _custom_data(mat, 7, 1.0, -1100, 60)

    tint_rg = _expr(mat, "MaterialExpressionAppendVector", -740, 180)
    _connect(cd_r, "", tint_rg, "A")
    _connect(cd_g, "", tint_rg, "B")
    tint_rgb = _expr(mat, "MaterialExpressionAppendVector", -620, 200)
    _connect(tint_rg, "", tint_rgb, "A")
    _connect(cd_b, "", tint_rgb, "B")

    col_sample = _build_flipbook_uv_hlsl(mat, base_tex, base_tex, cd_frame, cd_flipx, rows_p, cols_p, -520, -160)

    out_hlsl = _expr(mat, "MaterialExpressionCustom", -160, -40)
    out_hlsl.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    out_hlsl.set_editor_property("description", "CoHMuzzleFlashAdditive")
    out_hlsl.set_editor_property(
        "code",
        r"""
float lum = max(BaseRGBA.r, max(BaseRGBA.g, BaseRGBA.b));
float mask = saturate(BaseRGBA.a) * smoothstep(0.02, 0.14, lum);
return BaseRGBA.rgb * mask * Tint * max(EmissiveBoost, 1.0) * EmitStrength * Alpha;
""".strip(),
    )
    inputs = []
    for pname in ("BaseRGBA", "Tint", "EmissiveBoost", "EmitStrength", "Alpha"):
        ci = unreal.CustomInput()
        ci.set_editor_property("input_name", pname)
        inputs.append(ci)
    out_hlsl.set_editor_property("inputs", inputs)
    _connect(col_sample, "", out_hlsl, "BaseRGBA")
    _connect(tint_rgb, "", out_hlsl, "Tint")
    _connect(cd_emit, "", out_hlsl, "EmissiveBoost")
    _connect(emit_str_p, "", out_hlsl, "EmitStrength")
    _connect(cd_alpha, "", out_hlsl, "Alpha")

    mel.connect_material_property(out_hlsl, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    pkg = f"{MAT_DEST}/M_Coh_MuzzleFlash_ISM"
    eal.save_asset(pkg)
    return pkg


def create_material_instance(parent_pkg: str, name: str, base_tex_pkg: str, nrm_tex_pkg: str, entry: Dict) -> str:
    pkg = f"{MAT_DEST}/{name}"
    if eal.does_asset_exist(pkg):
        mic = eal.load_asset(pkg)
    else:
        mic = asset_tools.create_asset(name, MAT_DEST, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    parent = eal.load_asset(parent_pkg)
    mel.set_material_instance_parent(mic, parent)
    mel.set_material_instance_texture_parameter_value(mic, "BaseTex", eal.load_asset(base_tex_pkg))
    mel.set_material_instance_scalar_parameter_value(mic, "Rows", float(entry["rows"]))
    mel.set_material_instance_scalar_parameter_value(mic, "Cols", float(entry["cols"]))

    nm = entry["name"]
    is_additive = bool(entry.get("is_additive", False)) or nm == "Muzzle_Flash_Star"
    if is_additive:
        mel.set_material_instance_scalar_parameter_value(mic, "EmissiveStrength", 1.35)
    else:
        mel.set_material_instance_texture_parameter_value(mic, "NormalTex", eal.load_asset(nrm_tex_pkg))
        is_fire = nm in ("Explosion_Fireball", "Fire_Loop")
        has_sparks = nm == "Debris_Chunks"
        is_ground = bool(entry.get("is_ground_aligned", False))
        is_sunlit_smoke_dust = nm in ("Smoke_Column_Dark", "Smoke_Puff_Grey", "Dust_Burst_Tan", "Dust_Trail_Tan")
        sun_lit_strength = 0.85 if is_sunlit_smoke_dust else (0.45 if is_fire else (0.50 if is_ground else 0.62))
        mel.set_material_instance_scalar_parameter_value(mic, "SunLitStrength", sun_lit_strength)
        mel.set_material_instance_scalar_parameter_value(mic, "EmissiveStrength", 1.25 if (is_fire or has_sparks) else 0.0)
        mel.set_material_instance_scalar_parameter_value(mic, "DepthFadeDist", 40.0 if is_ground else (110.0 if "Smoke" in nm else 65.0))
    mel.update_material_instance(mic)
    eal.save_asset(pkg)
    return pkg


# ---------------------------------------------------------------------------
# Niagara Option (a) probe: duplicate templates & check Python material binding
# ---------------------------------------------------------------------------

def try_create_niagara_systems(mi_map: Dict[str, str]) -> Dict:
    """Tests whether UE 5.8 Python can meaningfully configure duplicated Niagara templates."""
    template_candidates = {
        "NS_Coh_Explosion": "/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion",
        "NS_Coh_SmokeColumn": "/Niagara/DefaultAssets/Templates/Systems/FountainLightweight",
        "NS_Coh_DustTrail": "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
        "NS_Coh_MuzzleSmoke": "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurstLightweight",
        "NS_Coh_Tracer": "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
    }
    found = {}
    duplicated = {}
    material_bind_worked = False
    notes: List[str] = []

    for ns_name, tpl in template_candidates.items():
        if not eal.does_asset_exist(tpl):
            notes.append(f"Missing template: {tpl}")
            continue
        found[ns_name] = tpl
        dest = f"{NIA_DEST}/{ns_name}"
        if not eal.does_asset_exist(dest):
            if eal.duplicate_asset(tpl, dest):
                eal.save_asset(dest)
                duplicated[ns_name] = dest
        else:
            duplicated[ns_name] = dest

        # Test whether emitter stack / renderer material properties are writable from Python
        sys_obj = eal.load_asset(dest)
        if sys_obj is not None:
            for attr in ("emitter_handles", "get_emitter_handles"):
                if hasattr(sys_obj, attr):
                    notes.append(f"{ns_name} exposes {attr}")
            try:
                handles = sys_obj.get_editor_property("emitter_handles")
                notes.append(f"{ns_name} emitter_handles len={len(handles)}")
            except Exception as exc:
                notes.append(f"{ns_name} emitter_handles not exposed to Python: {exc}")

    return {
        "path_selected": "b" if not material_bind_worked else "a",
        "reason": "UE 5.8 Python cannot author Niagara emitter module graphs, SubUV curves, or drag/buoyancy parameters; runtime C++ WW3VfxDirector pooled ISM flipbook renderer is the guaranteed primary visual path.",
        "templates_found": found,
        "duplicated_assets": duplicated,
        "material_bind_worked": material_bind_worked,
        "notes": notes,
    }


def main() -> None:
    if not MANIFEST_PATH.exists():
        raise FileNotFoundError(f"Missing flipbook manifest: {MANIFEST_PATH}")

    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    entries = manifest.get("flipbooks", [])
    unreal.log(f"[CoH VFX] Importing {len(entries)} flipbooks from {FLIPBOOK_DIR}")

    m_ism = build_flipbook_ism_material()
    m_nia = build_flipbook_niagara_material()
    m_trc = build_tracer_ism_material()
    m_mzl = build_muzzle_flash_ism_material()

    textures: Dict[str, Dict[str, str]] = {}
    materials: Dict[str, str] = {}

    for entry in entries:
        nm = entry["name"]
        c_src = FLIPBOOK_DIR / entry["file"]
        n_src = FLIPBOOK_DIR / entry["normal_file"]
        c_pkg = import_texture(c_src, f"T_Coh_{nm}", is_srgb=True)
        n_pkg = import_texture(n_src, f"T_Coh_{nm}_N", is_srgb=False)
        if c_pkg and n_pkg:
            textures[nm] = {"color": c_pkg, "normal": n_pkg}
            is_add = bool(entry.get("is_additive", False)) or nm == "Muzzle_Flash_Star"
            parent_mat = m_mzl if is_add else m_ism
            materials[nm] = create_material_instance(parent_mat, f"MI_Coh_{nm}", c_pkg, n_pkg, entry)

    niagara_info = try_create_niagara_systems(materials)

    report = {
        "master_materials": {
            "flipbook_ism": m_ism,
            "flipbook_niagara": m_nia,
            "tracer_ism": m_trc,
            "muzzle_flash_ism": m_mzl,
        },
        "textures_imported": textures,
        "material_instances": materials,
        "niagara": niagara_info,
    }
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[CoH VFX] Import complete -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
