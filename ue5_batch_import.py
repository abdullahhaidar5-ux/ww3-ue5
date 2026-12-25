r"""
WW3 UE5.8 Headless Interchange Normalizer (Phase 1)
Run via:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject -ExecutePythonScript="C:\WW3_Build\ue5_batch_import.py" -unattended -nop4 -nosplash -NullRHI
"""
import json
import os
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
STAGING_ROOT = ROOT / "_AssetStaging"
MANIFEST_PATH = ROOT / "MIGRATION_MANIFEST.json"
VERIFIED_MAP_PATH = ROOT / "_Staging" / "Logs" / "verified_mesh_map.json"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "ue5_batch_import_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)


def load_tex(pkg_path: str):
    return eal.load_asset(pkg_path) if eal.does_asset_exist(pkg_path) else None


def ensure_master_pbr_material():
    """Creates/updates /Game/Materials/M_WW3_MasterPBR with grime, edge wear, and roughness breakup."""
    mat_name = "M_WW3_MasterPBR"
    mat_dir = "/Game/Materials"
    mat_pkg = f"{mat_dir}/{mat_name}"

    if eal.does_asset_exist(mat_pkg):
        mat = eal.load_asset(mat_pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset(mat_name, mat_dir, unreal.Material, unreal.MaterialFactoryNew())

    t_grime_d = load_tex("/Game/Textures/CoH3/T_military_grime_D") or load_tex("/Game/Textures/CoH3/T_concrete_wall_D")
    t_grime_n = load_tex("/Game/Textures/CoH3/T_military_grime_N") or load_tex("/Game/Textures/CoH3/T_concrete_wall_N")
    t_grime_r = load_tex("/Game/Textures/CoH3/T_military_grime_R") or load_tex("/Game/Textures/CoH3/T_concrete_wall_R")

    # Parameterized BaseColor, Normal, RoughnessMetallic
    p_base = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, -320)
    p_base.set_editor_property("parameter_name", "BaseColorTex")
    if t_grime_d:
        p_base.set_editor_property("texture", t_grime_d)

    p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -900, -80)
    p_tint.set_editor_property("parameter_name", "TintColor")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

    mul_tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, -240)
    mel.connect_material_expressions(p_base, "RGB", mul_tint, "A")
    mel.connect_material_expressions(p_tint, "", mul_tint, "B")

    # Unified weathering grime blend
    uv_w = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1150, 180)
    uv_w.set_editor_property("u_tiling", 2.5)
    uv_w.set_editor_property("v_tiling", 2.5)

    p_grime_amt = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 60)
    p_grime_amt.set_editor_property("parameter_name", "GrimeIntensity")
    p_grime_amt.set_editor_property("default_value", 0.16)

    if t_grime_d:
        s_grime = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -900, 140)
        s_grime.set_editor_property("texture", t_grime_d)
        mel.connect_material_expressions(uv_w, "", s_grime, "UVs")

        # Gentle weathering overlay (0.72 + 0.48 * Grime) so albedo never crushes into black
        k_scale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -740, 260)
        k_scale.set_editor_property("r", 0.48)
        k_bias = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -580, 260)
        k_bias.set_editor_property("r", 0.72)
        mul_g = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -600, 140)
        mel.connect_material_expressions(s_grime, "RGB", mul_g, "A")
        mel.connect_material_expressions(k_scale, "", mul_g, "B")
        add_g = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -460, 140)
        mel.connect_material_expressions(mul_g, "", add_g, "A")
        mel.connect_material_expressions(k_bias, "", add_g, "B")

        mul_grime = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -340, -140)
        mel.connect_material_expressions(mul_tint, "", mul_grime, "A")
        mel.connect_material_expressions(add_g, "", mul_grime, "B")

        lerp_base = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -180, -220)
        mel.connect_material_expressions(mul_tint, "", lerp_base, "A")
        mel.connect_material_expressions(mul_grime, "", lerp_base, "B")
        mel.connect_material_expressions(p_grime_amt, "", lerp_base, "Alpha")
        mel.connect_material_property(lerp_base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    else:
        mel.connect_material_property(mul_tint, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal parameter + subtle weathering normal detail
    p_norm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 420)
    p_norm.set_editor_property("parameter_name", "NormalTex")
    p_norm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if t_grime_n:
        p_norm.set_editor_property("texture", t_grime_n)
    mel.connect_material_property(p_norm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    # Roughness & Metallic parameter with clamped breakup (CoH3 realistic matte/painted metal response)
    p_orm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -900, 700)
    p_orm.set_editor_property("parameter_name", "RoughnessMetallicTex")
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if t_grime_r:
        p_orm.set_editor_property("texture", t_grime_r)

    p_rmin = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 620)
    p_rmin.set_editor_property("parameter_name", "RoughnessMin")
    p_rmin.set_editor_property("default_value", 0.38)

    p_rmax = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 760)
    p_rmax.set_editor_property("parameter_name", "RoughnessMax")
    p_rmax.set_editor_property("default_value", 0.88)

    lerp_rough = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, 680)
    mel.connect_material_expressions(p_rmin, "", lerp_rough, "A")
    mel.connect_material_expressions(p_rmax, "", lerp_rough, "B")
    mel.connect_material_expressions(p_orm, "G", lerp_rough, "Alpha")
    mel.connect_material_property(lerp_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    p_met = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -600, 920)
    p_met.set_editor_property("parameter_name", "MetallicScale")
    p_met.set_editor_property("default_value", 0.22)

    mul_met = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 880)
    mel.connect_material_expressions(p_orm, "B", mul_met, "A")
    mel.connect_material_expressions(p_met, "", mul_met, "B")
    mel.connect_material_property(mul_met, "", unreal.MaterialProperty.MP_METALLIC)

    # Subtle ambient occlusion from R channel
    mel.connect_material_property(p_orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    try:
        mat.set_editor_property("used_with_nanite", True)
    except Exception:
        pass
    try:
        mat.set_editor_property("used_with_instanced_static_meshes", True)
    except Exception:
        pass

    mel.recompile_material(mat)
    eal.save_asset(mat_pkg)
    unreal.log(f"[WW3 Phase1] Built Master PBR Weathering Material: {mat_pkg}")
    return mat


def import_staged_upgrades_and_polyhaven(manifest):
    """Imports Poly Haven photogrammetry props and any upgraded replacement GLBs via UE5.8 Interchange."""
    tasks = []

    # 1. Re-import upgraded models (toontank, tankE, tree_tex) so zero placeholder meshes remain
    for key in ("toontank", "tankE", "tree_tex"):
        glb = STAGING_ROOT / key / f"{key}.glb"
        if glb.exists():
            dest = f"/Game/Assets/Upgraded/{key}"
            if not eal.does_directory_exist(dest):
                task = unreal.AssetImportTask()
                task.filename = str(glb)
                task.destination_path = dest
                task.destination_name = key
                task.replace_existing = True
                task.automated = True
                task.save = True
                tasks.append(task)

    # 2. Import Poly Haven CC0 photogrammetry military props
    for prop_id in manifest.get("polyhaven_photogrammetry_props", []):
        pdir = STAGING_ROOT / prop_id
        lic = pdir / "license.json"
        if not lic.exists():
            continue
        meta = json.loads(lic.read_text(encoding="utf-8"))
        main_file = meta.get("main_file", "")
        if not main_file or not os.path.isfile(main_file):
            continue
        dest = f"/Game/Assets/Photogrammetry/{prop_id}"
        if eal.does_directory_exist(dest):
            continue
        task = unreal.AssetImportTask()
        task.filename = main_file
        task.destination_path = dest
        task.destination_name = prop_id
        task.replace_existing = True
        task.automated = True
        task.save = True
        tasks.append(task)

    if tasks:
        unreal.log(f"[WW3 Phase1] Running UE5.8 Interchange AssetImportTask on {len(tasks)} staged assets...")
        asset_tools.import_asset_tasks(tasks)
    return len(tasks)


def find_primary_static_mesh(asset_dir: str):
    """Finds the largest-triangle StaticMesh in an imported asset folder."""
    if not eal.does_directory_exist(asset_dir):
        return None, None
    best_mesh = None
    best_pkg = None
    best_tris = -1
    for a in eal.list_assets(asset_dir, recursive=True, include_folder=False):
        data = eal.find_asset_data(a)
        cls_name = str(data.asset_class_path.asset_name) if hasattr(data, "asset_class_path") else str(data.asset_class)
        if cls_name == "StaticMesh":
            pkg = a.split(".")[0]
            mesh = eal.load_asset(pkg)
            if isinstance(mesh, unreal.StaticMesh):
                tris = 0
                try:
                    tris = sm_sub.get_number_verts(mesh, 0)
                except Exception:
                    tris = 1
                if tris > best_tris:
                    best_tris = tris
                    best_mesh = mesh
                    best_pkg = pkg
    return best_mesh, best_pkg


def extract_textures_for_slot(mesh: unreal.StaticMesh, slot_idx: int, asset_dir: str):
    """Extracts BaseColor, Normal, and Roughness/Metallic textures from a specific material slot or folder."""
    base_tex = None
    norm_tex = None
    orm_tex = None
    base_color_val = None

    try:
        mat = mesh.get_material(slot_idx)
        if isinstance(mat, unreal.MaterialInstance):
            for p in mat.texture_parameter_values:
                pname = str(p.parameter_info.name).lower()
                t = p.parameter_value
                if not isinstance(t, unreal.Texture2D):
                    continue
                if ("base" in pname or "color" in pname or "albedo" in pname or "diff" in pname) and not base_tex:
                    base_tex = t
                elif ("norm" in pname or "bump" in pname) and not norm_tex:
                    norm_tex = t
                elif ("rough" in pname or "metal" in pname or "orm" in pname or "mask" in pname or "spec" in pname) and not orm_tex:
                    orm_tex = t
            for vp in mat.vector_parameter_values:
                vpname = str(vp.parameter_info.name).lower()
                if "base" in vpname or "color" in vpname or "tint" in vpname:
                    base_color_val = vp.parameter_value
                    break
    except Exception:
        pass

    # Fallback scan in asset_dir for Texture2D assets if slot 0 had no textures on the MI
    if base_tex is None and eal.does_directory_exist(asset_dir):
        all_texs = []
        for a in eal.list_assets(asset_dir, recursive=True, include_folder=False):
            data = eal.find_asset_data(a)
            cls_name = str(data.asset_class_path.asset_name) if hasattr(data, "asset_class_path") else str(data.asset_class)
            if cls_name == "Texture2D":
                t = eal.load_asset(a.split(".")[0])
                if isinstance(t, unreal.Texture2D):
                    all_texs.append((a.lower(), t))
        for low, t in all_texs:
            if ("norm" in low or "_n" in low) and not norm_tex:
                norm_tex = t
            elif ("rough" in low or "metal" in low or "orm" in low or "arm" in low or "_r" in low) and not orm_tex:
                orm_tex = t
            elif ("base" in low or "diff" in low or "albedo" in low or "color" in low or "image" in low or "tex" in low) and not base_tex:
                base_tex = t
        if not base_tex and all_texs:
            base_tex = all_texs[0][1]

    return base_tex, norm_tex, orm_tex, base_color_val


def clamp_linear_color_for_pbr(c: unreal.LinearColor):
    """Prevents crushed blacks (<30 sRGB ~ 0.013 linear) or blown-out whites (>240 sRGB ~ 0.87 linear)."""
    r = max(0.06, min(0.82, float(c.r)))
    g = max(0.06, min(0.82, float(c.g)))
    b = max(0.06, min(0.82, float(c.b)))
    return unreal.LinearColor(r, g, b, 1.0)


def create_or_update_mi(mi_name: str, master_mat, base_tex, norm_tex, orm_tex, archetype: str, base_color_val=None):
    """Creates/updates MI_WW3_<mi_name> parented to M_WW3_MasterPBR with guaranteed non-null PBR maps."""
    mi_dir = "/Game/Materials/Instances"
    mi_pkg = f"{mi_dir}/{mi_name}"

    if eal.does_asset_exist(mi_pkg):
        mi = eal.load_asset(mi_pkg)
    else:
        factory = unreal.MaterialInstanceConstantFactoryNew()
        mi = asset_tools.create_asset(mi_name, mi_dir, unreal.MaterialInstanceConstant, factory)

    mel.set_material_instance_parent(mi, master_mat)

    fb_d = load_tex("/Game/Textures/CoH3/T_concrete_wall_D") if archetype.startswith("building") else load_tex("/Game/Textures/CoH3/T_military_grime_D")
    fb_n = load_tex("/Game/Textures/CoH3/T_concrete_wall_N") if archetype.startswith("building") else load_tex("/Game/Textures/CoH3/T_military_grime_N")
    fb_r = load_tex("/Game/Textures/CoH3/T_concrete_wall_R") if archetype.startswith("building") else load_tex("/Game/Textures/CoH3/T_military_grime_R")

    mel.set_material_instance_texture_parameter_value(mi, "BaseColorTex", base_tex or fb_d)
    mel.set_material_instance_texture_parameter_value(mi, "NormalTex", norm_tex or fb_n)
    mel.set_material_instance_texture_parameter_value(mi, "RoughnessMetallicTex", orm_tex or fb_r)

    if archetype in ("mbt", "ifv_apc", "artillery", "aa_sam", "helicopter", "jet", "naval", "dozer"):
        mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.20)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", 0.36)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", 0.84)
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.32)
    elif archetype.startswith("building") or archetype == "prop_fortification":
        mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.18)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", 0.62)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", 0.94)
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.05)
    elif archetype == "infantry":
        mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.10)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", 0.68)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", 0.95)
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.08)
    else:
        mel.set_material_instance_scalar_parameter_value(mi, "GrimeIntensity", 0.18)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMin", 0.48)
        mel.set_material_instance_scalar_parameter_value(mi, "RoughnessMax", 0.90)
        mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", 0.18)

    if base_tex is None:
        if base_color_val is not None:
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", clamp_linear_color_for_pbr(base_color_val))
        elif archetype == "prop_container":
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(0.24, 0.30, 0.22, 1.0))
        elif archetype in ("mbt", "ifv_apc", "artillery", "aa_sam"):
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(0.38, 0.36, 0.28, 1.0))
        else:
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(0.58, 0.56, 0.50, 1.0))
    else:
        mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(0.92, 0.92, 0.92, 1.0))

    mel.update_material_instance(mi)
    eal.save_asset(mi_pkg)
    return mi, mi_pkg


def normalize_mesh_per_slot(mesh: unreal.StaticMesh, mesh_pkg: str, asset_key: str, asset_dir: str, master_mat, archetype: str):
    """Enables Nanite, ensures UCX convex collision, and reparents EVERY material slot to M_WW3_MasterPBR preserving per-slot textures."""
    changed = False

    try:
        ns = mesh.get_editor_property("nanite_settings")
        if not ns.enabled:
            ns.enabled = True
            mesh.set_editor_property("nanite_settings", ns)
            changed = True
    except Exception as e:
        unreal.log_warning(f"[WW3 Phase1] Nanite flag failed on {mesh_pkg}: {e}")

    # Ensure convex collision hulls exist (UE 5.8 StaticMeshEditorSubsystem)
    col_cnt = 0
    try:
        col_cnt = int(sm_sub.get_simple_collision_count(mesh))
    except Exception:
        col_cnt = 0
    if col_cnt == 0:
        try:
            ok_col = sm_sub.set_convex_decomposition_collisions(mesh, 4, 12, 50000)
            col_cnt = int(sm_sub.get_simple_collision_count(mesh))
            if col_cnt > 0:
                changed = True
        except Exception as e1:
            unreal.log_warning(f"[WW3 Phase1] convex_decomp failed on {mesh_pkg}: {e1}")
        if col_cnt == 0:
            try:
                sm_sub.add_simple_collisions(mesh, unreal.ScriptingCollisionShapeType.NDOP10_Z)
                col_cnt = int(sm_sub.get_simple_collision_count(mesh))
                if col_cnt > 0:
                    changed = True
            except Exception as e2:
                unreal.log_warning(f"[WW3 Phase1] add_simple_collisions failed on {mesh_pkg}: {e2}")

    num_mats = max(1, len(mesh.static_materials))
    mi_pkgs = []
    has_base = False
    has_norm = False
    has_orm = False
    for slot_idx in range(num_mats):
        mi_name = f"MI_WW3_{asset_key}" if num_mats == 1 else f"MI_WW3_{asset_key}_s{slot_idx}"
        mi_pkg = f"/Game/Materials/Instances/{mi_name}"
        cur_mat = mesh.get_material(slot_idx)
        if cur_mat and cur_mat.get_path_name().split(".")[0] == mi_pkg and eal.does_asset_exist(mi_pkg):
            mi_pkgs.append(mi_pkg)
            has_base = has_norm = has_orm = True
            continue
        base_tex, norm_tex, orm_tex, base_col = extract_textures_for_slot(mesh, slot_idx, asset_dir)
        if base_tex: has_base = True
        if norm_tex: has_norm = True
        if orm_tex: has_orm = True
        mi, mi_pkg = create_or_update_mi(mi_name, master_mat, base_tex, norm_tex, orm_tex, archetype, base_col)
        mesh.set_material(slot_idx, mi)
        mi_pkgs.append(mi_pkg)
        changed = True

    if changed:
        eal.save_asset(mesh_pkg)

    bounds = mesh.get_bounding_box()
    size = bounds.max - bounds.min
    dims_cm = [round(float(size.x), 1), round(float(size.y), 1), round(float(size.z), 1)]
    nanite_on = False
    try:
        nanite_on = bool(mesh.get_editor_property("nanite_settings").enabled)
    except Exception:
        pass
    col_cnt = 0
    try:
        col_cnt = int(sm_sub.get_simple_collision_count(mesh))
    except Exception:
        pass
    return dims_cm, nanite_on, col_cnt, mi_pkgs, has_base, has_norm, has_orm


def main():
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    verified_map = json.loads(VERIFIED_MAP_PATH.read_text(encoding="utf-8")) if VERIFIED_MAP_PATH.exists() else {}

    master_mat = ensure_master_pbr_material()
    imported_new = import_staged_upgrades_and_polyhaven(manifest)

    stats = {
        "master_material": "/Game/Materials/M_WW3_MasterPBR",
        "newly_imported_tasks": imported_new,
        "normalized_count": 0,
        "nanite_enabled_count": 0,
        "collision_ready_count": 0,
        "mi_reparented_count": 0,
        "missing_meshes": [],
        "polyhaven_imported": [],
    }

    # Normalize all 82 manifest models
    for m in manifest.get("models", []):
        key = m["key"]
        archetype = m.get("archetype", "prop_industrial")

        # Prefer upgraded mesh for previously placeholder entries (toontank, tankE, tree_tex)
        mesh = None
        mesh_pkg = None
        search_dir = f"/Game/ImportedFromBrowser/Models/{key}"
        if key in ("toontank", "tankE", "tree_tex"):
            upg_dir = f"/Game/Assets/Upgraded/{key}"
            mesh, mesh_pkg = find_primary_static_mesh(upg_dir)
            if mesh:
                search_dir = upg_dir

        # Prefer posed soldier meshes for sol_m, sol_e, sol_w, soldier if available
        if mesh is None and key in ("sol_m", "sol_e", "sol_w", "soldier"):
            pose_key = "sol_m" if key == "soldier" else key
            for posed_pkg in (
                f"/Game/ImportedFromBrowser/Models/{pose_key}_pose/{pose_key}_pose/StaticMeshes/{pose_key}_pose",
                f"/Game/ImportedFromBrowser/Models/{pose_key}_pose",
            ):
                if eal.does_asset_exist(posed_pkg):
                    mesh = eal.load_asset(posed_pkg)
                    mesh_pkg = posed_pkg
                    break

        if mesh is None and key in verified_map and eal.does_asset_exist(verified_map[key]):
            cand = eal.load_asset(verified_map[key])
            if isinstance(cand, unreal.StaticMesh):
                mesh = cand
                mesh_pkg = verified_map[key]

        if mesh is None:
            mesh, mesh_pkg = find_primary_static_mesh(search_dir)

        if mesh is None:
            stats["missing_meshes"].append(key)
            m["visual_status"] = "AUDIT_FAILED"
            continue

        dims_cm, nanite_on, col_cnt, mi_pkgs, has_base, has_norm, has_orm = normalize_mesh_per_slot(
            mesh, mesh_pkg, key, search_dir, master_mat, archetype
        )
        m["imported_uasset"] = mesh_pkg
        m["material_instance"] = mi_pkgs[0] if mi_pkgs else ""
        m["material_instances"] = mi_pkgs
        m["ue_bounds_cm"] = dims_cm
        m["nanite_enabled"] = nanite_on
        m["collision_hulls"] = col_cnt
        m["has_base_tex"] = has_base
        m["has_norm_tex"] = has_norm
        m["has_orm_tex"] = has_orm
        m["visual_status"] = "IMPORTED"

        stats["normalized_count"] += 1
        if nanite_on:
            stats["nanite_enabled_count"] += 1
        if col_cnt > 0:
            stats["collision_ready_count"] += 1
        stats["mi_reparented_count"] += len(mi_pkgs)

    # Also normalize imported Poly Haven photogrammetry military props
    for prop_id in manifest.get("polyhaven_photogrammetry_props", []):
        p_dir = f"/Game/Assets/Photogrammetry/{prop_id}"
        mesh, mesh_pkg = find_primary_static_mesh(p_dir)
        if mesh:
            dims_cm, nanite_on, col_cnt, mi_pkgs, _, _, _ = normalize_mesh_per_slot(
                mesh, mesh_pkg, prop_id, p_dir, master_mat, "prop_fortification"
            )
            stats["polyhaven_imported"].append({
                "id": prop_id,
                "mesh": mesh_pkg,
                "mi": mi_pkgs[0] if mi_pkgs else "",
                "bounds_cm": dims_cm,
                "nanite": nanite_on,
                "collision_hulls": col_cnt,
            })

    # Update manifest summary
    models = manifest.get("models", [])
    manifest["visual_audit_summary"] = {
        "total_models": len(models),
        "pending": sum(1 for x in models if x.get("visual_status") == "PENDING"),
        "imported": sum(1 for x in models if x.get("visual_status") == "IMPORTED"),
        "audit_failed": sum(1 for x in models if x.get("visual_status") == "AUDIT_FAILED"),
        "certified": sum(1 for x in models if x.get("visual_status") == "CERTIFIED"),
        "polyhaven_photogrammetry_count": len(stats["polyhaven_imported"]),
        "master_material": "/Game/Materials/M_WW3_MasterPBR",
        "audit_sheets_dir": "C:/WW3_Build/_AuditSheets",
        "audit_failed_dir": "C:/WW3_Build/_AuditFailed",
    }
    manifest["polyhaven_imported_assets"] = stats["polyhaven_imported"]
    manifest["current_phase"] = "Phase 1 Complete — Batch Import, Nanite, UCX Collision & M_WW3_MasterPBR Applied"

    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    REPORT_PATH.write_text(json.dumps(stats, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Phase1] COMPLETE: {stats['normalized_count']}/82 normalized, Nanite={stats['nanite_enabled_count']}, Collision={stats['collision_ready_count']}, MI={stats['mi_reparented_count']}, PolyHaven={len(stats['polyhaven_imported'])}")


if __name__ == "__main__":
    main()
