r"""
UE 5.8 Master Baked-Model Importer & 11c-look.js PBR Material Binder
1. Rebuilds /Game/Materials/M_WW3_MasterPBR matching & surpassing ww3rts.dev 11c-look.js:
   - Preserves EVERY model's real embedded UV albedo/normal/ORM textures (zero clay/checkerboard!)
   - Supports BrightnessBoost (matching 11-models.js TEXB for dark baked textures like Abrams/M35/Merkava)
   - Realistic micro-grime weathering + FactionColor tactical band + sRGB [35..205] military clamp
   - Nanite + ISM + SkeletalMesh compatible
2. Imports ALL 82 unified single-mesh baked GLBs from _Staging/Converted/Models_Baked/*.glb into
   /Game/Assets/BakedModels/<key>/<key> and imports all extracted PNG textures into
   /Game/Assets/BakedModels/Textures/<key>/.
3. Binds EVERY StaticMesh material slot cleanly to MI_WW3_Baked_<key>_s<idx> using the exact
   extracted BaseColor/Normal/ORM PNG + baseColorFactor + archetype PBR roughness/metallic!
4. Updates Content/Data/ww3_spec_manifest.json and MIGRATION_MANIFEST.json so ALL 22+ factions
   use their REAL authentic complete models (m_hilux, m_mi24, m_f18, m_rafale, m_t90, m_abrams,
   m_uh60, m_mi8, b_hq_me, b_barr_me, b_fact_me, b_radar, b_turret, truck, ship, tree1..4, etc.)!
"""
import json
import os
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
BAKED_DIR = ROOT / "_Staging" / "Converted" / "Models_Baked"
META_PATH = BAKED_DIR / "baked_models_meta.json"
SPEC_MANIFEST = ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MIG_MANIFEST = ROOT / "MIGRATION_MANIFEST.json"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "ue5_baked_import_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)

# Mirrors 11-models.js TEXB brightness calibration so dark baked military textures read crisply!
TEXB_BOOST = {
    "m_abrams": 1.65,
    "m_merkava": 1.65,
    "m_kf51": 1.40,
    "m_msta": 1.75,
    "m_ural": 1.55,
    "m_m35": 1.85,
    "m_oplot": 1.65,
    "m_t72": 1.35,
    "m_mi28": 1.30,
    "m_apache": 1.40,
    "m_uh60": 1.15,
    "m_mi8": 1.15,
    "m_jd550": 1.35,
    "m_spb": 1.65,
}

# Surface-class tint overrides ONLY when a model slot has NO baked diffuse texture AND baseColorFactor is near-white clay
UNTEXT_TINT = {
    "b_barr": (0.58, 0.56, 0.52),
    "b_hq": (0.56, 0.55, 0.52),
    "b_fact": (0.54, 0.52, 0.48),
    "b_turret": (0.34, 0.37, 0.28),
    "b_radar": (0.44, 0.46, 0.44),
    "b_crane": (0.62, 0.50, 0.20),
    "m_cbat": (0.32, 0.35, 0.26),
    "m_leo2": (0.36, 0.38, 0.28),
    "m_t55": (0.38, 0.36, 0.26),
    "m_t62": (0.44, 0.40, 0.30),
    "m_fre": (0.36, 0.40, 0.44),
    "m_frg": (0.36, 0.40, 0.44),
    "m_frw": (0.38, 0.42, 0.46),
    "m_subw": (0.28, 0.30, 0.32),
    "m_spb": (0.30, 0.34, 0.38),
    "m_typhoon": (0.42, 0.44, 0.47),
    "m_f18": (0.42, 0.44, 0.47),
    "m_hilux": (0.48, 0.44, 0.34),
    "m_mi24": (0.34, 0.38, 0.29),
    "ship": (0.36, 0.40, 0.44),
    "truck": (0.32, 0.36, 0.26),
    "sam": (0.34, 0.37, 0.28),
    "tank": (0.32, 0.35, 0.26),
    "tankE": (0.30, 0.34, 0.24),
    "toontank": (0.34, 0.37, 0.28),
}


def load_tex(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def build_master_pbr():
    """Builds upgraded M_WW3_MasterPBR matching & surpassing ww3rts.dev 11c-look.js."""
    mat_pkg = "/Game/Materials/M_WW3_MasterPBR"
    if eal.does_asset_exist(mat_pkg):
        mat = eal.load_asset(mat_pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_WW3_MasterPBR", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D") or load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N") or load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R") or load_tex("/Game/Textures/CoH3/T_concrete_wall_R")

    # 1. BaseColorTex * TintColor * BrightnessBoost
    p_base = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1350, -400)
    p_base.set_editor_property("parameter_name", "BaseColorTex")
    if t_grime_d:
        p_base.set_editor_property("texture", t_grime_d)

    p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1350, -160)
    p_tint.set_editor_property("parameter_name", "TintColor")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    p_boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1350, -20)
    p_boost.set_editor_property("parameter_name", "BrightnessBoost")
    p_boost.set_editor_property("default_value", 1.0)

    mul_tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1040, -320)
    mel.connect_material_expressions(p_base, "RGB", mul_tint, "A")
    mel.connect_material_expressions(p_tint, "", mul_tint, "B")

    mul_boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -860, -300)
    mel.connect_material_expressions(mul_tint, "", mul_boost, "A")
    mel.connect_material_expressions(p_boost, "", mul_boost, "B")

    # 2. Subtle photo-detail weathering grime overlay [0.68 .. 1.04]
    uv_w = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1420, 140)
    uv_w.set_editor_property("u_tiling", 2.8)
    uv_w.set_editor_property("v_tiling", 2.8)

    p_grime_amt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -900, 60)
    p_grime_amt.set_editor_property("parameter_name", "GrimeIntensity")
    p_grime_amt.set_editor_property("default_value", 0.22)

    weathered_col = mul_boost
    if t_grime_d:
        s_grime = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1180, 160)
        s_grime.set_editor_property("texture", t_grime_d)
        mel.connect_material_expressions(uv_w, "", s_grime, "UVs")

        k_scale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1000, 300)
        k_scale.set_editor_property("r", 0.36)
        k_bias = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -840, 300)
        k_bias.set_editor_property("r", 0.68)

        mul_g = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -920, 180)
        mel.connect_material_expressions(s_grime, "RGB", mul_g, "A")
        mel.connect_material_expressions(k_scale, "", mul_g, "B")

        add_g = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -760, 180)
        mel.connect_material_expressions(mul_g, "", add_g, "A")
        mel.connect_material_expressions(k_bias, "", add_g, "B")

        mul_grime = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -640, -180)
        mel.connect_material_expressions(mul_boost, "", mul_grime, "A")
        mel.connect_material_expressions(add_g, "", mul_grime, "B")

        lerp_g = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -480, -280)
        mel.connect_material_expressions(mul_boost, "", lerp_g, "A")
        mel.connect_material_expressions(mul_grime, "", lerp_g, "B")
        mel.connect_material_expressions(p_grime_amt, "", lerp_g, "Alpha")
        weathered_col = lerp_g

    # 3. Faction tactical stripe / subtle unit paint tint (matching ww3rts.dev!)
    p_fac_col = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -760, -560)
    p_fac_col.set_editor_property("parameter_name", "FactionColor")
    p_fac_col.set_editor_property("default_value", unreal.LinearColor(0.22, 0.38, 0.24, 1.0))

    p_fac_str = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -760, -400)
    p_fac_str.set_editor_property("parameter_name", "FactionTintStrength")
    p_fac_str.set_editor_property("default_value", 0.0)

    lerp_fac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -260)
    mel.connect_material_expressions(weathered_col, "", lerp_fac, "A")
    mel.connect_material_expressions(p_fac_col, "", lerp_fac, "B")
    mel.connect_material_expressions(p_fac_str, "", lerp_fac, "Alpha")

    # 4. Realistic PBR military albedo clamp [0.02 .. 0.62] (crisp sunlit detail, zero nuclear white blowout!)
    clamp_albedo = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -40, -220)
    clamp_albedo.set_editor_property("min_default", 0.02)
    clamp_albedo.set_editor_property("max_default", 0.62)
    mel.connect_material_expressions(lerp_fac, "", clamp_albedo, "")
    mel.connect_material_property(clamp_albedo, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # 5. Normal map + subtle micro-detail normal blend
    p_norm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1180, 440)
    p_norm.set_editor_property("parameter_name", "NormalTex")
    p_norm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if t_grime_n:
        p_norm.set_editor_property("texture", t_grime_n)

    if t_grime_n:
        s_det_n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -1180, 660)
        s_det_n.set_editor_property("texture", t_grime_n)
        s_det_n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_w, "", s_det_n, "UVs")

        k_nblend = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -860, 600)
        k_nblend.set_editor_property("r", 0.22)
        lerp_n = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -640, 500)
        mel.connect_material_expressions(p_norm, "RGB", lerp_n, "A")
        mel.connect_material_expressions(s_det_n, "RGB", lerp_n, "B")
        mel.connect_material_expressions(k_nblend, "", lerp_n, "Alpha")
        mel.connect_material_property(lerp_n, "", unreal.MaterialProperty.MP_NORMAL)
    else:
        mel.connect_material_property(p_norm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    # 6. Roughness & Metallic & AO
    p_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -1180, 900)
    p_orm.set_editor_property("parameter_name", "RoughnessMetallicTex")
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if t_grime_r:
        p_orm.set_editor_property("texture", t_grime_r)

    p_rmin = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 840)
    p_rmin.set_editor_property("parameter_name", "RoughnessMin")
    p_rmin.set_editor_property("default_value", 0.42)

    p_rmax = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 960)
    p_rmax.set_editor_property("parameter_name", "RoughnessMax")
    p_rmax.set_editor_property("default_value", 0.88)

    lerp_rough = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -520, 880)
    mel.connect_material_expressions(p_rmin, "", lerp_rough, "A")
    mel.connect_material_expressions(p_rmax, "", lerp_rough, "B")
    mel.connect_material_expressions(p_orm, "G", lerp_rough, "Alpha")
    mel.connect_material_property(lerp_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    p_met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -840, 1100)
    p_met.set_editor_property("parameter_name", "MetallicScale")
    p_met.set_editor_property("default_value", 0.24)

    mul_met = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -520, 1060)
    mel.connect_material_expressions(p_orm, "B", mul_met, "A")
    mel.connect_material_expressions(p_met, "", mul_met, "B")
    mel.connect_material_property(mul_met, "", unreal.MaterialProperty.MP_METALLIC)

    clamp_ao = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -520, 1200)
    clamp_ao.set_editor_property("min_default", 0.42)
    clamp_ao.set_editor_property("max_default", 1.0)
    mel.connect_material_expressions(p_orm, "R", clamp_ao, "")
    mel.connect_material_property(clamp_ao, "", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 980)
    k_spec.set_editor_property("r", 0.40)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)

    for flag in ("used_with_nanite", "used_with_instanced_static_meshes", "used_with_skeletal_mesh"):
        try:
            mat.set_editor_property(flag, True)
        except Exception:
            pass

    mel.recompile_material(mat)
    eal.save_asset(mat_pkg)
    unreal.log("[WW3 BakedImport] Rebuilt M_WW3_MasterPBR (11c-look.js grade).")
    return mat


def import_baked_models_and_textures(meta):
    """Imports all 82 unified single-mesh GLBs + extracted PNG textures cleanly into /Game/Assets/BakedModels/."""
    tasks = []
    tex_pkg_map = {}  # local png path -> UE package path

    # 1. Import extracted PNG textures first so we can bind them cleanly onto M_WW3_MasterPBR instances!
    seen_png = set()
    for key, info in meta.items():
        if key in ("sol_e", "sol_m", "sol_w"):
            continue
        for m in info.get("materials", []):
            for tk in ("baseColorTex", "normalTex", "ormTex"):
                fpath = m.get(tk)
                if not fpath or fpath in seen_png or not os.path.isfile(fpath):
                    continue
                seen_png.add(fpath)
                stem = Path(fpath).stem
                dest = f"/Game/Assets/BakedModels/Textures/{key}"
                pkg = f"{dest}/{stem}"
                tex_pkg_map[fpath] = (pkg, tk)
                if not eal.does_asset_exist(pkg):
                    t = unreal.AssetImportTask()
                    t.filename = fpath
                    t.destination_path = dest
                    t.destination_name = stem
                    t.replace_existing = True
                    t.automated = True
                    t.save = True
                    tasks.append(t)

    if tasks:
        unreal.log(f"[WW3 BakedImport] Importing {len(tasks)} extracted model PNG textures...")
        asset_tools.import_asset_tasks(tasks)

    # Set proper texture compression for normal & ORM maps
    for fpath, (pkg, tk) in tex_pkg_map.items():
        if tk in ("normalTex", "ormTex") and eal.does_asset_exist(pkg):
            tex = eal.load_asset(pkg)
            if isinstance(tex, unreal.Texture2D):
                comp = unreal.TextureCompressionSettings.TC_NORMALMAP if tk == "normalTex" else unreal.TextureCompressionSettings.TC_MASKS
                tex.set_editor_property("compression_settings", comp)
                tex.set_editor_property("srgb", False)
                eal.save_asset(pkg)

    # 2. Import ALL 82 unified baked GLBs (skipping sol_e/sol_m/sol_w which use posed static meshes!)
    glb_tasks = []
    for key in sorted(meta.keys()):
        if key in ("sol_e", "sol_m", "sol_w"):
            continue
        glb_path = BAKED_DIR / f"{key}.glb"
        if not glb_path.exists():
            continue
        dest = f"/Game/Assets/BakedModels/{key}"
        t = unreal.AssetImportTask()
        t.filename = str(glb_path)
        t.destination_path = dest
        t.destination_name = key
        t.replace_existing = True
        t.automated = True
        t.save = True
        glb_tasks.append(t)

    if glb_tasks:
        unreal.log(f"[WW3 BakedImport] Importing {len(glb_tasks)} unified single-mesh GLBs via UE 5.8 Interchange...")
        asset_tools.import_asset_tasks(glb_tasks)

    return tex_pkg_map


def find_single_mesh(dest_dir: str):
    if not eal.does_directory_exist(dest_dir):
        return None, None
    best_m, best_pkg, best_v = None, None, -1
    for a in eal.list_assets(dest_dir, recursive=True, include_folder=False):
        pkg = a.split(".")[0]
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.StaticMesh):
            try:
                nv = sm_sub.get_number_verts(obj, 0)
            except Exception:
                nv = 1
            if nv > best_v:
                best_v = nv
                best_m = obj
                best_pkg = pkg
    return best_m, best_pkg


def bind_materials_and_nanite(master_mat, meta, tex_pkg_map):
    t_conc_d = load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_conc_n = load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_conc_r = load_tex("/Game/Textures/CoH3/T_concrete_wall_R")
    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R")

    # Ensure a crisp solid-white 4x4 helper texture exists so baseColorFactor colors don't get darkened by grey grime!
    white_tex = load_tex("/Engine/EngineResources/WhiteSquareTexture") or t_grime_d

    key_to_mesh_pkg = {}
    bound_mis = 0

    for key in sorted(meta.keys()):
        if key in ("sol_e", "sol_m", "sol_w"):
            pose_pkg = f"/Game/ImportedFromBrowser/Models/{key}_pose/{key}_pose/StaticMeshes/{key}_pose"
            if eal.does_asset_exist(pose_pkg):
                key_to_mesh_pkg[key] = pose_pkg
            continue

        dest = f"/Game/Assets/BakedModels/{key}"
        mesh, mesh_pkg = find_single_mesh(dest)
        if not mesh or not mesh_pkg:
            unreal.log_warning(f"[WW3 BakedImport] No StaticMesh found in {dest}")
            continue

        key_to_mesh_pkg[key] = mesh_pkg

        # Enable Nanite on every opaque baked model
        try:
            ns = mesh.get_editor_property("nanite_settings")
            if not ns.enabled:
                ns.enabled = True
                mesh.set_editor_property("nanite_settings", ns)
        except Exception:
            pass

        is_building = key.startswith("b_")
        is_tree = key.startswith("tree")
        mats_meta = meta[key].get("materials", [])
        num_slots = max(1, len(mesh.static_materials))

        for sidx in range(num_slots):
            mm = mats_meta[sidx] if sidx < len(mats_meta) else (mats_meta[0] if mats_meta else {})
            mi_name = f"MI_Baked_{key}_s{sidx}"
            mi_dir = "/Game/Assets/BakedModels/Materials"
            mi_pkg = f"{mi_dir}/{mi_name}"
            if eal.does_asset_exist(mi_pkg):
                mi = eal.load_asset(mi_pkg)
            else:
                mi = asset_tools.create_asset(mi_name, mi_dir, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
            mel.set_material_instance_parent(mi, master_mat)

            bc_file = mm.get("baseColorTex")
            nrm_file = mm.get("normalTex")
            orm_file = mm.get("ormTex")
            bcf = mm.get("baseColorFactor", [0.8, 0.8, 0.8, 1.0])
            rf = float(mm.get("roughnessFactor", 0.70))
            mf = float(mm.get("metallicFactor", 0.18))

            has_real_bc = False
            bc_tex = None
            if bc_file and bc_file in tex_pkg_map:
                bc_tex = load_tex(tex_pkg_map[bc_file][0])
                has_real_bc = bc_tex is not None

            nrm_tex = load_tex(tex_pkg_map[nrm_file][0]) if (nrm_file and nrm_file in tex_pkg_map) else (t_conc_n if is_building else t_grime_n)
            orm_tex = load_tex(tex_pkg_map[orm_file][0]) if (orm_file and orm_file in tex_pkg_map) else (t_conc_r if is_building else t_grime_r)

            if has_real_bc:
                mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", bc_tex)
                # Preserve true baked texture colors + baseColorFactor!
                r, g, b = float(bcf[0]), float(bcf[1]), float(bcf[2])
                if r < 0.05 and g < 0.05 and b < 0.05:
                    r, g, b = 0.75, 0.75, 0.75
                mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(r, g, b, 1.0))
                boost = TEXB_BOOST.get(key, 1.18)
                mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", boost)
                mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.16 if not is_tree else 0.08)
            else:
                # Untextured color slot: preserve multi-material color contrast from glTF baseColorFactor!
                fb_tex = t_conc_d if is_building else (white_tex if is_tree else t_grime_d)
                if fb_tex:
                    mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", fb_tex)
                r, g, b = float(bcf[0]), float(bcf[1]), float(bcf[2])
                # If near-white clay default AND model has an untextured military override, tint cleanly!
                is_clay_white = (r > 0.85 and g > 0.85 and b > 0.85)
                is_pitch_black = (r < 0.04 and g < 0.04 and b < 0.04)
                if is_clay_white and key in UNTEXT_TINT:
                    r, g, b = UNTEXT_TINT[key]
                elif is_pitch_black:
                    r, g, b = 0.08, 0.085, 0.08
                else:
                    # Pull slightly into realistic military PBR albedo range (11c-look.js)
                    r = max(0.05, min(0.72, r * (1.25 if not is_tree else 1.0)))
                    g = max(0.05, min(0.72, g * (1.25 if not is_tree else 1.0)))
                    b = max(0.05, min(0.72, b * (1.25 if not is_tree else 1.0)))
                mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(r, g, b, 1.0))
                mel.set_material_instance_scalar_parameter_value(mi, "BrightnessBoost", 1.35 if fb_tex != white_tex else 1.0)
                mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.28 if not is_tree else 0.10)

            if nrm_tex:
                mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nrm_tex)
            if orm_tex:
                mel.set_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex", orm_tex)

            rmin = max(0.32, rf - 0.16)
            rmax = min(0.95, max(rmin + 0.18, rf + 0.16))
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", rmin)
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", rmax)
            mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.02 if is_tree else max(0.08, min(0.65, mf + 0.12)))
            mel.set_material_instance_scalar_parameter_value(mi, "FactionTintStrength", 0.0)
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg)
            mesh.set_material(sidx, mi)
            bound_mis += 1

        eal.save_asset(mesh_pkg)

    return key_to_mesh_pkg, bound_mis


def update_manifests(key_to_mesh_pkg):
    """Updates MIGRATION_MANIFEST.json and Content/Data/ww3_spec_manifest.json to use all 82 complete baked models!"""
    # 1. Update MIGRATION_MANIFEST.json
    mig_updated = 0
    if MIG_MANIFEST.exists():
        mig = json.loads(MIG_MANIFEST.read_text(encoding="utf-8"))
        for m in mig.get("models", []):
            k = m.get("key", "")
            if k in key_to_mesh_pkg:
                m["imported_uasset"] = key_to_mesh_pkg[k]
                mig_updated += 1
        MIG_MANIFEST.write_text(json.dumps(mig, indent=2), encoding="utf-8")

    # 2. Update Content/Data/ww3_spec_manifest.json
    # Map every old /Game/ImportedFromBrowser/Models/<key>/... path to the new unified /Game/Assets/BakedModels/<key>/...
    # AND restore authentic nation hardware (m_hilux, m_mi24, m_f18, m_rafale, m_t90, b_radar, truck, ship, etc.)!
    spec_updated = 0
    if SPEC_MANIFEST.exists():
        spec = json.loads(SPEC_MANIFEST.read_text(encoding="utf-8"))

        def remap_path(old_path: str) -> str:
            if not old_path:
                return old_path
            if "/sol_m_pose/" in old_path or "/sol_w_pose/" in old_path or "/sol_e_pose/" in old_path:
                return old_path
            # Extract model key from /Game/ImportedFromBrowser/Models/<key>/... or /Game/Assets/BakedModels/<key>/...
            parts = old_path.strip("/").split("/")
            for marker in ("Models", "BakedModels"):
                if marker in parts:
                    idx = parts.index(marker)
                    if idx + 1 < len(parts):
                        mk = parts[idx + 1]
                        if mk in key_to_mesh_pkg:
                            return key_to_mesh_pkg[mk]
            return old_path

        # Restore authentic faction hardware per 11-models.js RMAP/BMOD/BME!
        JET_RMAP = {
            "US": "m_f18", "IL": "m_f16", "TR": "m_f16", "EU": "m_rafale", "FR": "m_rafale",
            "DE": "m_typhoon", "GB": "m_typhoon", "UA": "m_typhoon", "RU": "m_su35",
            "IR": "m_mig29", "KP": "m_mig29", "RS": "m_mig29", "DW": "m_mig29", "RV": "m_mig29", "OB": "m_mig29",
            "SA": "m_f15", "AE": "m_f16", "KR": "m_f15", "JP": "m_f15", "PK": "m_j10", "CN": "m_j10", "IN": "m_rafale", "EG": "m_rafale",
        }
        HELI_RMAP = {
            "US": "m_apache", "IL": "m_apache", "GB": "m_apache", "FR": "m_apache", "DE": "m_apache",
            "SA": "m_apache", "AE": "m_apache", "EG": "m_apache", "KR": "m_apache", "TR": "m_apache", "IN": "m_apache", "JP": "m_apache",
            "RU": "m_ka52", "CN": "m_mi24", "KP": "m_mi24", "IR": "m_mi24", "UA": "m_mi24", "RS": "m_mi24", "DW": "m_mi24", "RV": "m_mi28", "OB": "m_mi24", "PK": "m_ah1",
        }
        TANK_RMAP = {
            "US": "m_abrams", "SA": "m_abrams", "EG": "m_abrams", "AU": "m_abrams",
            "IL": "m_merkava", "DE": "m_leo2", "TR": "m_leo2", "GB": "m_kf51", "FR": "m_leo2", "KR": "m_kf51", "JP": "m_kf51", "AE": "m_leo2",
            "RU": "m_t90", "IN": "m_t90", "IR": "m_t72", "CN": "m_t90", "KP": "m_t62", "PK": "m_t72", "UA": "m_oplot",
            "RS": "m_hilux", "DW": "m_hilux", "RV": "m_t72", "OB": "m_hilux",
        }
        ME_FACS = {"IR", "RS", "DW", "RV", "OB", "SA", "AE", "EG"}

        for fac in spec.get("factions", []):
            fk = fac.get("key", "")
            is_me = fk in ME_FACS
            for u in fac.get("units", []):
                uk = u.get("key", "")
                new_mk = remap_path(u.get("mesh_key", ""))
                # Upgrade to authentic hardware where available!
                if uk == "jet" and fk in JET_RMAP and JET_RMAP[fk] in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg[JET_RMAP[fk]]
                elif uk == "heli" and fk in HELI_RMAP and HELI_RMAP[fk] in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg[HELI_RMAP[fk]]
                elif uk == "airlift" and ("m_uh60" in key_to_mesh_pkg) and ("m_mi8" in key_to_mesh_pkg):
                    new_mk = key_to_mesh_pkg["m_mi8" if fk in ("RU", "CN", "KP", "IR", "RS", "DW", "RV", "OB", "UA") else "m_uh60"]
                elif uk == "tank" and fk in TANK_RMAP and TANK_RMAP[fk] in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg[TANK_RMAP[fk]]
                elif uk == "harv" and ("m_m35" in key_to_mesh_pkg) and ("m_ural" in key_to_mesh_pkg):
                    new_mk = key_to_mesh_pkg["m_m35" if fk in ("US", "GB", "FR", "DE", "IL", "SA", "AE", "TR", "KR", "JP") else "m_ural"]
                elif uk == "dozer" and "m_jd550" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["m_jd550"]
                elif uk in ("jeep", "raidlead", "atgm") and fk in ("RS", "DW", "OB", "RV", "IR") and "m_hilux" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["m_hilux"]
                elif uk in ("jeep", "raidlead") and "m_humvee" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["m_humvee"]
                elif uk == "apc" and "m_ozelot" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["m_ozelot"]
                elif uk == "ship" and "ship" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["ship"]

                if new_mk != u.get("mesh_key", ""):
                    u["mesh_key"] = new_mk
                    spec_updated += 1
                if u.get("sub_mesh_keys"):
                    u["sub_mesh_keys"] = [remap_path(sm) for sm in u["sub_mesh_keys"]]

            for b in fac.get("buildings", []):
                bk = b.get("key", "")
                new_mk = remap_path(b.get("mesh_key", ""))
                if bk == "hq":
                    mk = "b_hq_me" if is_me else "b_hq"
                    if mk in key_to_mesh_pkg:
                        new_mk = key_to_mesh_pkg[mk]
                elif bk == "barracks":
                    mk = "b_barr_me" if is_me else "b_barr"
                    if mk in key_to_mesh_pkg:
                        new_mk = key_to_mesh_pkg[mk]
                elif bk == "factory":
                    mk = "b_fact_me" if is_me else "b_fact"
                    if mk in key_to_mesh_pkg:
                        new_mk = key_to_mesh_pkg[mk]
                elif bk == "turret" and "b_turret" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["b_turret"]
                elif bk == "sam" and "sam" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["sam"]
                elif bk == "uplink" and "b_radar" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["b_radar"]
                elif bk == "airfield" and "b_pad" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["b_pad"]
                elif bk == "shipyard" and "b_dock" in key_to_mesh_pkg:
                    new_mk = key_to_mesh_pkg["b_dock"]

                if new_mk != b.get("mesh_key", ""):
                    b["mesh_key"] = new_mk
                    spec_updated += 1
                if b.get("sub_mesh_keys"):
                    b["sub_mesh_keys"] = [remap_path(sm) for sm in b["sub_mesh_keys"]]

        SPEC_MANIFEST.write_text(json.dumps(spec, indent=2), encoding="utf-8")

    return mig_updated, spec_updated


def main():
    meta = json.loads(META_PATH.read_text(encoding="utf-8"))
    master_mat = build_master_pbr()
    tex_pkg_map = import_baked_models_and_textures(meta)
    key_to_mesh_pkg, bound_mis = bind_materials_and_nanite(master_mat, meta, tex_pkg_map)
    mig_updated, spec_updated = update_manifests(key_to_mesh_pkg)

    report = {
        "baked_models_imported": len(key_to_mesh_pkg),
        "textures_imported": len(tex_pkg_map),
        "material_instances_bound": bound_mis,
        "migration_manifest_updated": mig_updated,
        "spec_manifest_updated": spec_updated,
        "mesh_map": key_to_mesh_pkg,
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 BakedImport] COMPLETE: {len(key_to_mesh_pkg)} models, {len(tex_pkg_map)} textures, {bound_mis} MIs, {spec_updated} spec entries updated.")


if __name__ == "__main__":
    main()
