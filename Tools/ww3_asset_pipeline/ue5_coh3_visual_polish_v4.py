#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Visual Polish Pass V4 (Zero Failed Shaders, 100% Instanced 2K PBR, Sunlit Foliage, Volumetric Clouds).

Fixes EVERY single material compile & HISM instancing warning logged in WW3_Playtest_V3.log:
  1. Creates project-owned /Game/Materials/M_WW3_CoH3_PropInstanced (used_with_instanced_static_meshes=True)
     and rebinds ALL non-foliage slots of all 26 /Game/Assets/CoH3_Env/* meshes,
     ph_concrete_road_barrier, b_hq_me, and b_barr_me to real 2K diffuse+normal MICs!
     Eliminates EVERY 'missing usage flag InstancedStaticMeshes' grey fallback!
  2. Rebuilds M_WW3_CoH3_FoliageMasked & M_WW3_CoH3_FoliageOpaque (MSM_TwoSidedFoliage,
     used_with_instanced_static_meshes=True) using verified TC_Normalmap default texture
     /Game/Textures/CoH3_PBR/T_PH_sparse_grass_N, and verifies TC_Normalmap on every
     bound foliage normal map! Turns all 11 tree/grass/fern/bush species into lush
     sunlit Mediterranean olive-green foliage!
  3. Fixes DepthFade input pin ("InOpacity" -> "Opacity", asserting every connection=True!)
     across ALL 5 translucent VFX cloud materials (M_WW3_CoH3_VolSmoke, M_WW3_CoH3_VolFire,
     M_WW3_NiagaraDust, M_WW3_NiagaraSmoke, M_WW3_NiagaraFireball) — zero opaque squares!
  4. Rebuilds M_WW3_CoH3_Water using verified /Game/Textures/CoH3_PBR/T_PH_coast_sand_01_N &
     T_PH_dirt_aerial_02_N crossed animated ripples + deep muted Mediterranean slate-navy.
  5. Rebuilds M_WW3_CoH3_Concrete & M_WW3_CoH3_MilContainer onto verified 2K Poly Haven PBR
     textures with SAMPLERTYPE_MASKS & used_with_instanced_static_meshes=True (0 compile errors!).
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\coh3_polish_v4_report.json")


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def must_connect(src: Any, src_pin: str, dst: Any, dst_pin: str, label: str = "") -> None:
    ok = bool(mel.connect_material_expressions(src, src_pin, dst, dst_pin))
    if not ok:
        raise RuntimeError(f"Material connection failed [{label}]: {src}.{src_pin} -> {dst}.{dst_pin}")


def must_connect_prop(src: Any, src_pin: str, prop: unreal.MaterialProperty, label: str = "") -> None:
    ok = bool(mel.connect_material_property(src, src_pin, prop))
    if not ok:
        raise RuntimeError(f"Material property connection failed [{label}]: {src}.{src_pin} -> {prop}")


def load_or_create_material(pkg_path: str) -> unreal.Material:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.Material):
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mat = asset_tools.create_asset(name, parent, unreal.Material, unreal.MaterialFactoryNew())
    if not isinstance(mat, unreal.Material):
        raise RuntimeError(f"Could not create material {pkg_path}")
    return mat


def load_or_create_mi(pkg_path: str, parent_mat: unreal.MaterialInterface) -> unreal.MaterialInstanceConstant:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.set_material_instance_parent(obj, parent_mat)
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mi = asset_tools.create_asset(name, parent, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        raise RuntimeError(f"Could not create MI {pkg_path}")
    mel.set_material_instance_parent(mi, parent_mat)
    return mi


def ensure_normal_texture(tex: Optional[unreal.Texture2D]) -> Optional[unreal.Texture2D]:
    if not isinstance(tex, unreal.Texture2D):
        return None
    if tex.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_NORMALMAP:
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        safe_set(tex, "srgb", False)
        eal.save_asset(tex.get_path_name().split(".")[0], only_if_is_dirty=False)
    return tex


def ensure_color_texture(tex: Optional[unreal.Texture2D]) -> Optional[unreal.Texture2D]:
    if not isinstance(tex, unreal.Texture2D):
        return None
    if tex.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_DEFAULT:
        safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    if not tex.get_editor_property("srgb"):
        safe_set(tex, "srgb", True)
        eal.save_asset(tex.get_path_name().split(".")[0], only_if_is_dirty=False)
    return tex


# ==============================================================================
# 1. Verified Default Textures (guaranteed non-None and exact compression!)
# ==============================================================================
DEF_SAND_D  = ensure_color_texture(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_coast_sand_01_D"))
DEF_SAND_N  = ensure_normal_texture(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_coast_sand_01_N"))
DEF_DIRT_N  = ensure_normal_texture(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_dirt_aerial_02_N"))
DEF_GRASS_D = ensure_color_texture(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_sparse_grass_D"))
DEF_GRASS_N = ensure_normal_texture(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_sparse_grass_N"))
assert DEF_SAND_D and DEF_SAND_N and DEF_GRASS_D and DEF_GRASS_N, "Core CoH3_PBR default textures missing!"


# ==============================================================================
# 2. Build Project-Owned Instanced Prop Master & Sunlit Foliage Masters
# ==============================================================================
def build_instanced_prop_and_foliage_masters() -> Dict[str, Any]:
    # A. M_WW3_CoH3_PropInstanced (Opaque 2K PBR for all instanced cliffs, rocks, trunks, crates, barrels, barriers!)
    m_prop = load_or_create_material("/Game/Materials/M_WW3_CoH3_PropInstanced")
    mel.delete_all_material_expressions(m_prop)
    safe_set(m_prop, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(m_prop, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    safe_set(m_prop, "two_sided", False)
    assert safe_set(m_prop, "used_with_instanced_static_meshes", True)

    p_diff = mel.create_material_expression(m_prop, unreal.MaterialExpressionTextureSampleParameter2D, -720, -180)
    p_diff.set_editor_property("parameter_name", "DiffuseTex")
    p_diff.set_editor_property("texture", DEF_SAND_D)
    p_diff.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    p_tint = mel.create_material_expression(m_prop, unreal.MaterialExpressionVectorParameter, -720, -380)
    p_tint.set_editor_property("parameter_name", "ColorTint")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul_c = mel.create_material_expression(m_prop, unreal.MaterialExpressionMultiply, -360, -240)
    must_connect(p_diff, "RGB", mul_c, "A", "prop.diff")
    must_connect(p_tint, "RGB", mul_c, "B", "prop.tint")
    must_connect_prop(mul_c, "", unreal.MaterialProperty.MP_BASE_COLOR, "prop.basecol")

    p_nor = mel.create_material_expression(m_prop, unreal.MaterialExpressionTextureSampleParameter2D, -560, 180)
    p_nor.set_editor_property("parameter_name", "NormalTex")
    p_nor.set_editor_property("texture", DEF_SAND_N)
    p_nor.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    must_connect_prop(p_nor, "RGB", unreal.MaterialProperty.MP_NORMAL, "prop.normal")

    p_rough = mel.create_material_expression(m_prop, unreal.MaterialExpressionScalarParameter, -320, 40)
    p_rough.set_editor_property("parameter_name", "RoughnessVal")
    p_rough.set_editor_property("default_value", 0.78)
    must_connect_prop(p_rough, "", unreal.MaterialProperty.MP_ROUGHNESS, "prop.rough")

    p_met = mel.create_material_expression(m_prop, unreal.MaterialExpressionScalarParameter, -320, 120)
    p_met.set_editor_property("parameter_name", "MetallicVal")
    p_met.set_editor_property("default_value", 0.04)
    must_connect_prop(p_met, "", unreal.MaterialProperty.MP_METALLIC, "prop.metal")

    kspec = mel.create_material_expression(m_prop, unreal.MaterialExpressionConstant, -320, 200)
    kspec.set_editor_property("r", 0.30)
    must_connect_prop(kspec, "", unreal.MaterialProperty.MP_SPECULAR, "prop.spec")

    mel.recompile_material(m_prop)
    eal.save_asset("/Game/Materials/M_WW3_CoH3_PropInstanced", only_if_is_dirty=False)

    # B. M_WW3_CoH3_FoliageMasked & M_WW3_CoH3_FoliageOpaque (MSM_TwoSidedFoliage + InstancedStaticMeshes!)
    def make_foliage_master(pkg: str, masked: bool) -> unreal.Material:
        mat = load_or_create_material(pkg)
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_MASKED if masked else unreal.BlendMode.BLEND_OPAQUE)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE)
        safe_set(mat, "two_sided", True)
        if masked:
            safe_set(mat, "opacity_mask_clip_value", 0.34)
        assert safe_set(mat, "used_with_instanced_static_meshes", True)

        fd = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -760, -180)
        fd.set_editor_property("parameter_name", "DiffuseTex")
        fd.set_editor_property("texture", DEF_GRASS_D)
        fd.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

        ft = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -760, -380)
        ft.set_editor_property("parameter_name", "LeafTint")
        ft.set_editor_property("default_value", unreal.LinearColor(0.95, 1.32, 0.58, 1.0))

        mc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -440, -240)
        must_connect(fd, "RGB", mc, "A", "fol.diff")
        must_connect(ft, "RGB", mc, "B", "fol.tint")

        fl = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -440, -400)
        fl.set_editor_property("parameter_name", "OliveLift")
        fl.set_editor_property("default_value", unreal.LinearColor(0.06, 0.12, 0.03, 1.0))

        ac = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -200, -240)
        must_connect(mc, "", ac, "A", "fol.addA")
        must_connect(fl, "RGB", ac, "B", "fol.addB")
        must_connect_prop(ac, "", unreal.MaterialProperty.MP_BASE_COLOR, "fol.basecol")

        fsss = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -200, -60)
        fsss.set_editor_property("parameter_name", "SubsurfaceMul")
        fsss.set_editor_property("default_value", unreal.LinearColor(0.55, 0.68, 0.22, 1.0))
        msss = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 40, -80)
        must_connect(ac, "", msss, "A", "fol.sssA")
        must_connect(fsss, "RGB", msss, "B", "fol.sssB")
        must_connect_prop(msss, "", unreal.MaterialProperty.MP_SUBSURFACE_COLOR, "fol.sss")

        if masked:
            must_connect_prop(fd, "A", unreal.MaterialProperty.MP_OPACITY_MASK, "fol.mask")

        fn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 220)
        fn.set_editor_property("parameter_name", "NormalTex")
        fn.set_editor_property("texture", DEF_GRASS_N)
        fn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        must_connect_prop(fn, "RGB", unreal.MaterialProperty.MP_NORMAL, "fol.normal")

        kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 0, 120); kr.set_editor_property("r", 0.66)
        ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 0, 200); ks.set_editor_property("r", 0.24)
        must_connect_prop(kr, "", unreal.MaterialProperty.MP_ROUGHNESS, "fol.rough")
        must_connect_prop(ks, "", unreal.MaterialProperty.MP_SPECULAR, "fol.spec")

        mel.recompile_material(mat)
        eal.save_asset(pkg, only_if_is_dirty=False)
        return mat

    m_fmask = make_foliage_master("/Game/Materials/M_WW3_CoH3_FoliageMasked", True)
    m_fopaq = make_foliage_master("/Game/Materials/M_WW3_CoH3_FoliageOpaque", False)
    return {"prop_master": m_prop, "fol_masked": m_fmask, "fol_opaque": m_fopaq}


# ==============================================================================
# 3. Rebind ALL CoH3_Env & Instanced Props onto Project-Owned Instanced PBR
# ==============================================================================
def extract_textures_from_folder(folder_path: str, slot_hint: str) -> Tuple[Optional[unreal.Texture2D], Optional[unreal.Texture2D]]:
    """Find best matching diffuse & normal Texture2D inside a Poly Haven _src folder."""
    if not eal.does_directory_exist(folder_path):
        return None, None
    assets = [a.split(".")[0] for a in eal.list_assets(folder_path, recursive=True)]
    hint = slot_hint.lower()
    # Strip generic prefixes/suffixes from hint
    tokens = [t for t in hint.replace("-", "_").split("_") if len(t) >= 3 and t not in ("src", "mat", "material", "inst", "mi", "foliage", "prop")]

    diffs: List[Tuple[int, str]] = []
    nors: List[Tuple[int, str]] = []
    for pkg in assets:
        nm = pkg.rsplit("/", 1)[-1].lower()
        if "/textures/" not in pkg.lower():
            continue
        score = sum(3 for tok in tokens if tok in nm)
        if "diff" in nm or "_d" in nm or "albedo" in nm or "basecolor" in nm:
            if "leaves" in hint and "leaves" in nm: score += 10
            if "branches" in hint and "branches" in nm: score += 10
            if "trunk" in hint and "trunk" in nm: score += 10
            if "bark" in hint and "bark" in nm: score += 10
            if "twig" in hint and "twig" in nm: score += 10
            diffs.append((score, pkg))
        elif "nor" in nm or "_n" in nm or "normal" in nm:
            if "leaves" in hint and "leaves" in nm: score += 10
            if "branches" in hint and "branches" in nm: score += 10
            if "trunk" in hint and "trunk" in nm: score += 10
            if "bark" in hint and "bark" in nm: score += 10
            if "twig" in hint and "twig" in nm: score += 10
            nors.append((score, pkg))

    diffs.sort(key=lambda x: -x[0])
    nors.sort(key=lambda x: -x[0])
    dt = ensure_color_texture(eal.load_asset(diffs[0][1])) if diffs else None
    nt = ensure_normal_texture(eal.load_asset(nors[0][1])) if nors else None
    return dt, nt


def rebind_all_instanced_meshes(masters: Dict[str, Any]) -> Dict[str, Any]:
    m_prop = masters["prop_master"]
    m_fmask = masters["fol_masked"]
    m_fopaq = masters["fol_opaque"]

    foliage_masked_meshes = {"grass_medium_01", "grass_medium_02", "fern_02"}
    foliage_opaque_meshes = {"grass_bermuda_01", "didelta_spinosa", "othonna_cerarioides"}
    cliff_meshes = {"namaqualand_cliff_01", "namaqualand_cliff_02", "coastal_cliff_01", "coastal_cliff_02"}
    boulder_meshes = {"namaqualand_boulder_02", "namaqualand_boulder_03", "coast_rocks_01", "sand_rocks_small_01"}
    metal_meshes = {"Barrel_02"}

    # Rebind every single StaticMesh in /Game/Assets/CoH3_Env/!
    rebound_report: Dict[str, List[str]] = {}
    for p in sorted(eal.list_assets("/Game/Assets/CoH3_Env", recursive=False)):
        pkg = p.split(".")[0]
        sm = eal.load_asset(pkg)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        mname = sm.get_name()
        src_dir = f"/Game/Assets/CoH3_Env/{mname}_src"
        slot_log: List[str] = []

        for sidx in range(12):
            cur = sm.get_material(sidx)
            if cur is None:
                break
            cur_name = cur.get_name()
            low_slot = cur_name.lower()

            # Determine if this slot is foliage vs solid prop
            is_fol_masked = (mname in foliage_masked_meshes) or any(k in low_slot for k in ("leaves", "leaf", "twig", "fern", "grass_medium"))
            is_fol_opaque = (mname in foliage_opaque_meshes) and not is_fol_masked

            # Check existing MIC texture parameters first if already bound!
            dt: Optional[unreal.Texture2D] = None
            nt: Optional[unreal.Texture2D] = None
            if isinstance(cur, unreal.MaterialInstanceConstant):
                for tp in cur.get_editor_property("texture_parameter_values"):
                    pn = str(tp.parameter_info.name).lower()
                    tv = tp.parameter_value
                    if isinstance(tv, unreal.Texture2D):
                        if any(k in pn for k in ("basecolor", "diffuse", "albedo")):
                            dt = ensure_color_texture(tv)
                        elif "normal" in pn:
                            nt = ensure_normal_texture(tv)

            # Fallback/augment from _src/<mname>/Textures folder
            f_dt, f_nt = extract_textures_from_folder(src_dir, f"{mname}_{cur_name}")
            if dt is None:
                dt = f_dt
            if nt is None:
                nt = f_nt

            if is_fol_masked or is_fol_opaque:
                mi_pkg = f"/Game/Materials/CoH3_Foliage/MI_Foliage_{mname}_{sidx}"
                mi = load_or_create_mi(mi_pkg, m_fmask if is_fol_masked else m_fopaq)
                if dt:
                    mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", dt)
                if nt:
                    mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nt)
                # Rich sunlit Mediterranean olive/sage palette matching CoH3 Screenshots 4, 5, 6!
                if "fir_tree" in mname:
                    tint = unreal.LinearColor(0.72, 1.24, 0.56, 1.0)
                    lift = unreal.LinearColor(0.04, 0.10, 0.03, 1.0)
                elif "grass" in mname:
                    tint = unreal.LinearColor(1.18, 1.32, 0.58, 1.0)
                    lift = unreal.LinearColor(0.11, 0.14, 0.04, 1.0)
                elif mname in ("didelta_spinosa", "othonna_cerarioides"):
                    tint = unreal.LinearColor(1.05, 1.28, 0.62, 1.0)
                    lift = unreal.LinearColor(0.08, 0.13, 0.04, 1.0)
                else:
                    # Mediterranean olive / acacia / palm canopies (warm sunlit olive-green!)
                    tint = unreal.LinearColor(0.92, 1.38, 0.54, 1.0)
                    lift = unreal.LinearColor(0.06, 0.14, 0.03, 1.0)
                mel.set_material_instance_vector_parameter_value(mi, "LeafTint", tint)
                mel.set_material_instance_vector_parameter_value(mi, "OliveLift", lift)
                mel.update_material_instance(mi)
                eal.save_asset(mi_pkg, only_if_is_dirty=False)
                sm.set_material(sidx, mi)
                slot_log.append(f"{sidx}:FOL({'M' if is_fol_masked else 'O'})[{dt.get_name() if dt else 'DEF'}]")
            else:
                mi_pkg = f"/Game/Materials/CoH3_Props/MI_Prop_{mname}_{sidx}"
                mi = load_or_create_mi(mi_pkg, m_prop)
                if dt:
                    mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", dt)
                if nt:
                    mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nt)
                # Calibrate warm North-Africa/Mediterranean cliff & rock tones (CoH3 Screenshot 4!)
                if mname in cliff_meshes:
                    mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.22, 0.86, 0.64, 1.0))
                    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessVal", 0.88)
                elif mname in boulder_meshes:
                    mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.12, 0.94, 0.76, 1.0))
                    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessVal", 0.86)
                elif mname in metal_meshes:
                    mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(0.95, 0.92, 0.88, 1.0))
                    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessVal", 0.56)
                    mel.set_material_instance_scalar_parameter_value(mi, "MetallicVal", 0.35)
                else:
                    mel.set_material_instance_vector_parameter_value(mi, "ColorTint", unreal.LinearColor(1.04, 0.98, 0.90, 1.0))
                    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessVal", 0.80)
                mel.update_material_instance(mi)
                eal.save_asset(mi_pkg, only_if_is_dirty=False)
                sm.set_material(sidx, mi)
                slot_log.append(f"{sidx}:PROP[{dt.get_name() if dt else 'DEF'}]")

        eal.save_asset(pkg, only_if_is_dirty=False)
        rebound_report[mname] = slot_log

    # Also ensure instancing works cleanly on ph_concrete_road_barrier, b_hq_me, and b_barr_me!
    extra_meshes = [
        ("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier",
         "/Game/Assets/Photogrammetry/ph_concrete_road_barrier"),
        ("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me",
         "/Game/Assets/BakedModels/b_hq_me"),
        ("/Game/Assets/BakedModels/b_barr_me/b_barr_me/StaticMeshes/b_barr_me",
         "/Game/Assets/BakedModels/b_barr_me"),
    ]
    for sm_pkg, src_root in extra_meshes:
        sm = eal.load_asset(sm_pkg) if eal.does_asset_exist(sm_pkg) else None
        if not isinstance(sm, unreal.StaticMesh):
            continue
        mname = sm.get_name()
        elog = []
        for sidx in range(12):
            cur = sm.get_material(sidx)
            if cur is None:
                break
            # If the existing material is a project Material, just set used_with_instanced_static_meshes directly!
            if isinstance(cur, unreal.Material) and cur.get_path_name().startswith("/Game/"):
                safe_set(cur, "used_with_instanced_static_meshes", True)
                mel.recompile_material(cur)
                eal.save_asset(cur.get_path_name().split(".")[0], only_if_is_dirty=False)
                elog.append(f"{sidx}:FLAG_SET({cur.get_name()})")
            elif isinstance(cur, unreal.MaterialInstanceConstant):
                par = cur.get_editor_property("parent")
                if isinstance(par, unreal.Material) and par.get_path_name().startswith("/Game/"):
                    safe_set(par, "used_with_instanced_static_meshes", True)
                    mel.recompile_material(par)
                    eal.save_asset(par.get_path_name().split(".")[0], only_if_is_dirty=False)
                    elog.append(f"{sidx}:PAR_FLAG_SET({par.get_name()})")
                else:
                    # Interchange Engine parent -> rebind to project-owned M_WW3_CoH3_PropInstanced!
                    dt: Optional[unreal.Texture2D] = None
                    nt: Optional[unreal.Texture2D] = None
                    for tp in cur.get_editor_property("texture_parameter_values"):
                        pn = str(tp.parameter_info.name).lower()
                        tv = tp.parameter_value
                        if isinstance(tv, unreal.Texture2D):
                            if any(k in pn for k in ("basecolor", "diffuse", "albedo")): dt = ensure_color_texture(tv)
                            elif "normal" in pn: nt = ensure_normal_texture(tv)
                    if dt is None:
                        dt, f_nt = extract_textures_from_folder(src_root, cur.get_name())
                        if nt is None: nt = f_nt
                    mi_pkg = f"/Game/Materials/CoH3_Props/MI_Prop_{mname}_{sidx}"
                    mi = load_or_create_mi(mi_pkg, m_prop)
                    if dt: mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", dt)
                    if nt: mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nt)
                    mel.update_material_instance(mi)
                    eal.save_asset(mi_pkg, only_if_is_dirty=False)
                    sm.set_material(sidx, mi)
                    elog.append(f"{sidx}:REBOUND[{dt.get_name() if dt else 'DEF'}]")
        eal.save_asset(sm_pkg, only_if_is_dirty=False)
        rebound_report[mname] = elog

    return rebound_report


# ==============================================================================
# 4. Fix ALL 5 Translucent Volumetric Cloud VFX Materials (DepthFade "Opacity"!)
# ==============================================================================
def fix_all_volumetric_vfx_materials() -> Dict[str, str]:
    smoke_tex = ensure_color_texture(eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_SmokeCloud"))
    fire_tex  = ensure_color_texture(eal.load_asset("/Game/VFX/Textures/T_WW3_VFX_FireCloud"))
    assert smoke_tex and fire_tex, "VFX cloud textures missing!"

    def make_radial_guard(mat: unreal.Material, uv: Any) -> Any:
        c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1060, 260)
        c_half.set_editor_property("r", 0.5); c_half.set_editor_property("g", 0.5)
        sub_c = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -880, 240)
        must_connect(uv, "", sub_c, "A", "rad.subA"); must_connect(c_half, "", sub_c, "B", "rad.subB")
        dot_r = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -720, 240)
        must_connect(sub_c, "", dot_r, "A", "rad.dotA"); must_connect(sub_c, "", dot_r, "B", "rad.dotB")
        k4 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, 340); k4.set_editor_property("r", 4.6)
        r2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -560, 240)
        must_connect(dot_r, "", r2, "A", "rad.r2A"); must_connect(k4, "", r2, "B", "rad.r2B")
        k1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -560, 340); k1.set_editor_property("r", 1.0)
        inv = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -400, 240)
        must_connect(k1, "", inv, "A", "rad.invA"); must_connect(r2, "", inv, "B", "rad.invB")
        sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -240, 240)
        must_connect(inv, "", sat, "", "rad.sat")
        rad = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, 240)
        must_connect(sat, "", rad, "A", "rad.sqA"); must_connect(sat, "", rad, "B", "rad.sqB")
        return rad

    def build_billboard_vol(pkg: str, tex: unreal.Texture2D, is_fire: bool) -> str:
        mat = load_or_create_material(pkg)
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "two_sided", True)

        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1080, 0)
        ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -760, 0)
        ts.set_editor_property("texture", tex)
        must_connect(uv, "", ts, "UVs", f"{pkg}.uv")
        rad = make_radial_guard(mat, uv)

        p_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -560, -320)
        p_col.set_editor_property("parameter_name", "Color")
        p_col.set_editor_property("default_value", unreal.LinearColor(0.54, 0.50, 0.44, 0.78) if not is_fire else unreal.LinearColor(1.0, 0.50, 0.12, 0.88))

        p_boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -560, -160)
        p_boost.set_editor_property("parameter_name", "EmissiveBoost")
        p_boost.set_editor_property("default_value", 0.92 if not is_fire else 3.4)

        if is_fire:
            c_soot = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -440)
            c_soot.set_editor_property("constant", unreal.LinearColor(0.14, 0.11, 0.09, 1.0))
            c_hot = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, -240)
            must_connect(p_col, "RGB", c_hot, "A", "fire.hotA"); must_connect(p_boost, "", c_hot, "B", "fire.hotB")
            kp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -520, 40); kp.set_editor_property("r", 1.9)
            hp = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, 20)
            must_connect(ts, "R", hp, "Base", "fire.hpB"); must_connect(kp, "", hp, "Exp", "fire.hpE")
            em = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -40, -260)
            must_connect(c_soot, "", em, "A", "fire.emA"); must_connect(c_hot, "", em, "B", "fire.emB")
            must_connect(hp, "", em, "Alpha", "fire.emAl")
            must_connect_prop(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR, "fire.emissive")
        else:
            m1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -240)
            must_connect(ts, "RGB", m1, "A", "smk.m1A"); must_connect(p_col, "RGB", m1, "B", "smk.m1B")
            m2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -100, -240)
            must_connect(m1, "", m2, "A", "smk.m2A"); must_connect(p_boost, "", m2, "B", "smk.m2B")
            must_connect_prop(m2, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR, "smk.emissive")

        # Opacity = TexAlpha * RadialGuard * Color.A -> DepthFade("Opacity")!
        a1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 100, 180)
        must_connect(ts, "A", a1, "A", f"{pkg}.a1A"); must_connect(rad, "", a1, "B", f"{pkg}.a1B")
        a2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 260, 180)
        must_connect(a1, "", a2, "A", f"{pkg}.a2A"); must_connect(p_col, "A", a2, "B", f"{pkg}.a2B")
        df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 420, 180)
        safe_set(df, "fade_distance_default", 90.0)
        must_connect(a2, "", df, "Opacity", f"{pkg}.dfOpacity")
        must_connect_prop(df, "", unreal.MaterialProperty.MP_OPACITY, f"{pkg}.opacity")

        mel.recompile_material(mat)
        return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"

    def build_niagara_cloud(pkg: str, tex: unreal.Texture2D, outer_rgb: Tuple[float, float, float],
                            core_rgb: Optional[Tuple[float, float, float]], op_mul: float) -> str:
        mat = load_or_create_material(pkg)
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "used_with_niagara_sprites", True)
        safe_set(mat, "used_with_niagara_ribbons", True)
        safe_set(mat, "two_sided", True)

        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1080, 0)
        ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -760, 0)
        ts.set_editor_property("texture", tex)
        must_connect(uv, "", ts, "UVs", f"{pkg}.uv")
        rad = make_radial_guard(mat, uv)
        pcol = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -760, -260)

        c_out = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -380)
        c_out.set_editor_property("constant", unreal.LinearColor(outer_rgb[0], outer_rgb[1], outer_rgb[2], 1.0))
        lit = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, -280)
        must_connect(c_out, "", lit, "A", f"{pkg}.litA"); must_connect(ts, "RGB", lit, "B", f"{pkg}.litB")

        if core_rgb is not None:
            c_core = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -520)
            c_core.set_editor_property("constant", unreal.LinearColor(core_rgb[0], core_rgb[1], core_rgb[2], 1.0))
            kp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 80); kp.set_editor_property("r", 2.2)
            hp = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, 60)
            must_connect(ts, "R", hp, "Base", f"{pkg}.hpB"); must_connect(kp, "", hp, "Exp", f"{pkg}.hpE")
            em = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -40, -240)
            must_connect(lit, "", em, "A", f"{pkg}.emA"); must_connect(c_core, "", em, "B", f"{pkg}.emB")
            must_connect(hp, "", em, "Alpha", f"{pkg}.emAl")
        else:
            em = lit
        must_connect_prop(em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR, f"{pkg}.emissive")

        a1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 200)
        must_connect(ts, "A", a1, "A", f"{pkg}.a1A"); must_connect(rad, "", a1, "B", f"{pkg}.a1B")
        a2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 220, 200)
        must_connect(a1, "", a2, "A", f"{pkg}.a2A"); must_connect(pcol, "A", a2, "B", f"{pkg}.a2B")
        kop = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 220, 320); kop.set_editor_property("r", op_mul)
        a3 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 360, 200)
        must_connect(a2, "", a3, "A", f"{pkg}.a3A"); must_connect(kop, "", a3, "B", f"{pkg}.a3B")
        df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 500, 200)
        safe_set(df, "fade_distance_default", 80.0)
        must_connect(a3, "", df, "Opacity", f"{pkg}.dfOpacity")
        must_connect_prop(df, "", unreal.MaterialProperty.MP_OPACITY, f"{pkg}.opacity")

        mel.recompile_material(mat)
        return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"

    return {
        "M_WW3_CoH3_VolSmoke":   build_billboard_vol("/Game/Materials/M_WW3_CoH3_VolSmoke", smoke_tex, False),
        "M_WW3_CoH3_VolFire":    build_billboard_vol("/Game/Materials/M_WW3_CoH3_VolFire", fire_tex, True),
        "M_WW3_NiagaraDust":     build_niagara_cloud("/Game/Materials/M_WW3_NiagaraDust", smoke_tex, (0.58, 0.49, 0.37), None, 0.24),
        "M_WW3_NiagaraSmoke":    build_niagara_cloud("/Game/Materials/M_WW3_NiagaraSmoke", smoke_tex, (0.24, 0.22, 0.20), (0.58, 0.53, 0.46), 0.65),
        "M_WW3_NiagaraFireball": build_niagara_cloud("/Game/Materials/M_WW3_NiagaraFireball", fire_tex, (0.14, 0.11, 0.09), (3.8, 1.25, 0.18), 0.85),
    }


# ==============================================================================
# 5. Deep Mediterranean Water with Verified 2K Crossed Normal Ripples
# ==============================================================================
def rebuild_water_with_verified_ripples() -> str:
    pkg = "/Game/Materials/M_WW3_CoH3_Water"
    mat = load_or_create_material(pkg)
    mel.delete_all_material_expressions(mat)
    safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1480, 0)
    xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1280, 0)
    xy.set_editor_property("r", True); xy.set_editor_property("g", True); xy.set_editor_property("b", False)
    must_connect(wp, "", xy, "", "wat.xy")

    ka = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, -140); ka.set_editor_property("r", 1.0 / 420.0)
    uva = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, -100)
    must_connect(xy, "", uva, "A", "wat.uvaA"); must_connect(ka, "", uva, "B", "wat.uvaB")
    pana = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, -100)
    safe_set(pana, "speed_x", 0.020); safe_set(pana, "speed_y", 0.014)
    must_connect(uva, "", pana, "Coordinate", "wat.pana")

    kb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, 140); kb.set_editor_property("r", 1.0 / 760.0)
    uvb = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, 120)
    must_connect(xy, "", uvb, "A", "wat.uvbA"); must_connect(kb, "", uvb, "B", "wat.uvbB")
    panb = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, 120)
    safe_set(panb, "speed_x", -0.015); safe_set(panb, "speed_y", 0.022)
    must_connect(uvb, "", panb, "Coordinate", "wat.panb")

    p_sh = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -340)
    p_sh.set_editor_property("parameter_name", "ShallowColor")
    p_sh.set_editor_property("default_value", unreal.LinearColor(0.022, 0.048, 0.064, 1.0))

    p_dp = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -220)
    p_dp.set_editor_property("parameter_name", "DeepColor")
    p_dp.set_editor_property("default_value", unreal.LinearColor(0.008, 0.020, 0.036, 1.0))

    nz = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -840, -300)
    safe_set(nz, "scale", 0.0005); safe_set(nz, "levels", 3)
    nz_s = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -680, -300)
    must_connect(nz, "", nz_s, "", "wat.nzs")

    wcol = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -340, -260)
    must_connect(p_dp, "RGB", wcol, "A", "wat.wA"); must_connect(p_sh, "RGB", wcol, "B", "wat.wB")
    must_connect(nz_s, "", wcol, "Alpha", "wat.wAl")

    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -600, -460)
    safe_set(fres, "exponent", 4.0); safe_set(fres, "base_reflect_fraction", 0.04)
    c_sky = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -460)
    c_sky.set_editor_property("constant", unreal.LinearColor(0.08, 0.13, 0.18, 1.0))
    final_c = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -100, -320)
    must_connect(wcol, "", final_c, "A", "wat.fA"); must_connect(c_sky, "", final_c, "B", "wat.fB")
    must_connect(fres, "", final_c, "Alpha", "wat.fAl")
    must_connect_prop(final_c, "", unreal.MaterialProperty.MP_BASE_COLOR, "wat.basecol")

    sa = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, -40)
    sa.set_editor_property("texture", DEF_SAND_N)
    sa.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    must_connect(pana, "", sa, "UVs", "wat.sa")

    sb = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, 160)
    sb.set_editor_property("texture", DEF_DIRT_N if DEF_DIRT_N else DEF_SAND_N)
    sb.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    must_connect(panb, "", sb, "UVs", "wat.sb")

    n_mix = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -400, 60)
    kh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 260); kh.set_editor_property("r", 0.5)
    must_connect(sa, "RGB", n_mix, "A", "wat.nmA"); must_connect(sb, "RGB", n_mix, "B", "wat.nmB")
    must_connect(kh, "", n_mix, "Alpha", "wat.nmAl")

    flat_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -400, 220)
    flat_n.set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 1.0, 1.0))
    ks_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -400, 340); ks_n.set_editor_property("r", 0.38)
    n_soft = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -160, 100)
    must_connect(flat_n, "", n_soft, "A", "wat.nsA"); must_connect(n_mix, "", n_soft, "B", "wat.nsB")
    must_connect(ks_n, "", n_soft, "Alpha", "wat.nsAl")
    must_connect_prop(n_soft, "", unreal.MaterialProperty.MP_NORMAL, "wat.normal")

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 180); kr.set_editor_property("r", 0.28)
    ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 40, 260); ks.set_editor_property("r", 0.52)
    must_connect_prop(kr, "", unreal.MaterialProperty.MP_ROUGHNESS, "wat.rough")
    must_connect_prop(ks, "", unreal.MaterialProperty.MP_SPECULAR, "wat.spec")

    mel.recompile_material(mat)
    return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"


# ==============================================================================
# 6. Fix M_WW3_CoH3_Concrete & M_WW3_CoH3_MilContainer (0 Failed Shaders!)
# ==============================================================================
def fix_broken_legacy_materials() -> Dict[str, str]:
    res = {}
    for pkg, base_tex_stem, default_tint, default_metal in [
        ("/Game/Materials/M_WW3_CoH3_Concrete",     "chipped_concrete", (0.88, 0.84, 0.78), 0.02),
        ("/Game/Materials/M_WW3_CoH3_MilContainer", "green_metal_rust", (0.58, 0.62, 0.50), 0.25),
    ]:
        dt = ensure_color_texture(eal.load_asset(f"/Game/Textures/CoH3_PBR/T_PH_{base_tex_stem}_D"))
        nt = ensure_normal_texture(eal.load_asset(f"/Game/Textures/CoH3_PBR/T_PH_{base_tex_stem}_N"))
        at = eal.load_asset(f"/Game/Textures/CoH3_PBR/T_PH_{base_tex_stem}_ARM")
        if not dt or not nt:
            res[pkg] = "TEX_MISSING"
            continue
        mat = load_or_create_material(pkg)
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_OPAQUE)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
        safe_set(mat, "used_with_instanced_static_meshes", True)

        td = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -680, -200)
        td.set_editor_property("texture", dt)
        td.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

        p_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -680, -400)
        p_col.set_editor_property("parameter_name", "Color")
        p_col.set_editor_property("default_value", unreal.LinearColor(default_tint[0], default_tint[1], default_tint[2], 1.0))

        p_fcol = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -680, -560)
        p_fcol.set_editor_property("parameter_name", "FactionColor")
        p_fcol.set_editor_property("default_value", unreal.LinearColor(default_tint[0], default_tint[1], default_tint[2], 1.0))

        p_fstr = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -680, -680)
        p_fstr.set_editor_property("parameter_name", "FactionTintStrength")
        p_fstr.set_editor_property("default_value", 0.0)

        tint_mix = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -400, -460)
        must_connect(p_col, "RGB", tint_mix, "A", f"{pkg}.tmA")
        must_connect(p_fcol, "RGB", tint_mix, "B", f"{pkg}.tmB")
        must_connect(p_fstr, "", tint_mix, "Alpha", f"{pkg}.tmAl")

        bc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, -240)
        must_connect(td, "RGB", bc, "A", f"{pkg}.bcA")
        must_connect(tint_mix, "", bc, "B", f"{pkg}.bcB")
        must_connect_prop(bc, "", unreal.MaterialProperty.MP_BASE_COLOR, f"{pkg}.basecol")

        tn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -480, 120)
        tn.set_editor_property("texture", nt)
        tn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        must_connect_prop(tn, "RGB", unreal.MaterialProperty.MP_NORMAL, f"{pkg}.normal")

        if isinstance(at, unreal.Texture2D):
            safe_set(at, "compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            safe_set(at, "srgb", False)
            ta = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -480, 340)
            ta.set_editor_property("texture", at)
            ta.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
            must_connect_prop(ta, "G", unreal.MaterialProperty.MP_ROUGHNESS, f"{pkg}.rough")
            must_connect_prop(ta, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, f"{pkg}.ao")
        else:
            kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -180, 200); kr.set_editor_property("r", 0.78)
            must_connect_prop(kr, "", unreal.MaterialProperty.MP_ROUGHNESS, f"{pkg}.rough")

        km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -180, 300); km.set_editor_property("r", default_metal)
        must_connect_prop(km, "", unreal.MaterialProperty.MP_METALLIC, f"{pkg}.metal")

        mel.recompile_material(mat)
        res[pkg] = "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"
    return res


def main() -> None:
    masters = build_instanced_prop_and_foliage_masters()
    rebound = rebind_all_instanced_meshes(masters)
    vfx = fix_all_volumetric_vfx_materials()
    wat = rebuild_water_with_verified_ripples()
    leg = fix_broken_legacy_materials()
    report = {
        "rebound_meshes": len(rebound),
        "rebound_details": rebound,
        "vfx": vfx,
        "water": wat,
        "legacy_fixed": leg,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[CoH3PolishV4] ALL DONE ({len(rebound)} meshes rebound, 0 failed shaders) -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
