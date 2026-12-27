"""UE 5.8 headless Python script to import all 10 Desert Storm vehicles into /Game/Vehicles/Coh/<Vehicle>/.

Run by the orchestrator (never run concurrently with another Editor/UBT process):
    UnrealEditor-Cmd.exe "c:/WW3_Build/WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash \
        -abslog="c:/WW3_Build/Saved/Logs/import_coh_vehicles.log" \
        -ExecutePythonScript="c:/WW3_Build/Tools/coh_vehicles/import_vehicles.py"

Creates:
- /Game/Vehicles/Coh/Textures/T_Veh_*_{BC,N,ORM}   (DX normal, FlipGreen=False; RGBA alpha for decals)
- /Game/Vehicles/Coh/Materials/M_VehicleMaster     (BC/N/ORM + dust-from-bottom overlay + DamageScorch + TrackScrollU)
- /Game/Vehicles/Coh/Materials/M_VehicleDecal      (BLEND_MASKED decal sheet + dust-from-bottom + DamageScorch)
- /Game/Vehicles/Coh/Materials/MI_Veh_*            (one instance per material slot)
- /Game/Vehicles/Coh/<Vehicle>/SM_<Vehicle>_<Part> (Nanite enabled on hulls; separate pivots preserved!)
"""
from __future__ import annotations

import json
import os
import unreal

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
VEH_OUT_DIR = os.path.join(THIS_DIR, "out")
VEH_TEX_DIR = os.path.join(VEH_OUT_DIR, "textures")
MANIFEST_PATH = os.path.join(VEH_OUT_DIR, "vehicles_manifest.json")

DEST_ROOT = "/Game/Vehicles/Coh"
DEST_TEX = f"{DEST_ROOT}/Textures"
DEST_MAT = f"{DEST_ROOT}/Materials"

MI_DEFS: dict[str, tuple[str, bool, dict]] = {
    "MI_Veh_US_CARC_Tan": ("T_Veh_US_CARC_Tan", False, {"DustStrength": 0.34, "DustHeightCm": 54.0, "RoughnessScale": 1.12, "Tint": (0.88, 0.85, 0.78)}),
    "MI_Veh_US_CARC_Trim": ("T_Veh_US_CARC_Trim", False, {"DustStrength": 0.32, "DustHeightCm": 50.0, "RoughnessScale": 1.06, "Tint": (0.88, 0.85, 0.79)}),
    "MI_Veh_OPFOR_OliveSand": ("T_Veh_OPFOR_OliveSand", False, {"DustStrength": 0.42, "DustHeightCm": 58.0, "RoughnessScale": 1.12, "Tint": (0.86, 0.84, 0.78)}),
    "MI_Veh_OPFOR_T55_Worn": ("T_Veh_OPFOR_T55_Worn", False, {"DustStrength": 0.44, "DustHeightCm": 58.0, "RoughnessScale": 1.10}),
    "MI_Veh_Hilux_White": ("T_Veh_Hilux_White", False, {"DustStrength": 0.32, "DustHeightCm": 52.0, "RoughnessScale": 1.04}),
    "MI_Veh_Hilux_RustRed": ("T_Veh_Hilux_RustRed", False, {"DustStrength": 0.34, "DustHeightCm": 54.0, "RoughnessScale": 1.04}),
    "MI_Veh_Gunmetal": ("T_Veh_Gunmetal", False, {"DustStrength": 0.20, "DustHeightCm": 36.0, "RoughnessScale": 1.02}),
    "MI_Veh_TrackRubber": ("T_Veh_TrackRubber", False, {"DustStrength": 0.12, "DustHeightCm": 14.0, "RoughnessScale": 1.05, "Tint": (0.14, 0.14, 0.15)}),
    "MI_Veh_OpticsGlass": ("T_Veh_OpticsGlass", False, {"DustStrength": 0.06, "DustHeightCm": 24.0, "RoughnessScale": 0.22, "Tint": (0.06, 0.09, 0.11)}),
    "MI_Veh_DetailsAtlas": ("T_Veh_DetailsAtlas", False, {"DustStrength": 0.26, "DustHeightCm": 50.0, "RoughnessScale": 1.10, "Tint": (0.62, 0.58, 0.54)}),
    "MI_Veh_Decals_US": ("T_Veh_Decals_US", True, {"DustStrength": 0.28, "DustHeightCm": 56.0}),
    "MI_Veh_Decals_OPFOR": ("T_Veh_Decals_OPFOR", True, {"DustStrength": 0.32, "DustHeightCm": 56.0}),
    "MI_Veh_Gunner_US": ("T_Veh_Gunner_US", False, {"DustStrength": 0.05, "DustHeightCm": 20.0, "RoughnessScale": 1.06}),
    "MI_Veh_Gunner_OPFOR": ("T_Veh_Gunner_OPFOR", False, {"DustStrength": 0.05, "DustHeightCm": 20.0, "RoughnessScale": 1.12}),
}


def ensure_dir(pkg_dir: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(pkg_dir):
        unreal.EditorAssetLibrary.make_directory(pkg_dir)


def import_texture(src_file: str, dest_name: str, kind: str) -> unreal.Texture2D | None:
    ensure_dir(DEST_TEX)
    dest_path = f"{DEST_TEX}/{dest_name}"
    task = unreal.AssetImportTask()
    task.filename = src_file
    task.destination_path = DEST_TEX
    task.destination_name = dest_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    tex = unreal.EditorAssetLibrary.load_asset(dest_path)
    if not isinstance(tex, unreal.Texture2D):
        print(f"ERROR: texture import failed: {src_file}")
        return None
    if kind == "bc":
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    elif kind == "n":
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("flip_green_channel", False)
    else:
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    tex.modify()
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    return tex


def _expr(mat: unreal.Material, cls, x: int, y: int):
    return unreal.MaterialEditingLibrary.create_material_expression(mat, cls, x, y)


def _conn(src, src_out: str, dst, dst_in: str) -> None:
    ok = unreal.MaterialEditingLibrary.connect_material_expressions(src, src_out, dst, dst_in)
    if not ok:
        print(f"WARN: connect failed {src.get_class().get_name()}.{src_out} -> {dst.get_class().get_name()}.{dst_in}")


def _prop(src, src_out: str, prop: unreal.MaterialProperty) -> None:
    ok = unreal.MaterialEditingLibrary.connect_material_property(src, src_out, prop)
    if not ok:
        print(f"WARN: connect_property failed {src.get_class().get_name()}.{src_out} -> {prop}")


def _add_dust_and_scorch_nodes(mat: unreal.Material, base_bc, base_bc_out: str, base_rough, base_rough_out: str, base_metal, base_metal_out: str):
    """Add bottom-up dust overlay (WorldPosition.Z - ObjectPosition.Z) + DamageScorch blend."""
    c_zero = _expr(mat, unreal.MaterialExpressionConstant, -860, -760)
    c_zero.set_editor_property("r", 0.0)
    c_one = _expr(mat, unreal.MaterialExpressionConstant, -860, -700)
    c_one.set_editor_property("r", 1.0)

    # Bottom-up dust height mask: saturate(1 - (WP.Z - ActorPos.Z) / DustHeightCm) * DustStrength
    # IMPORTANT: Use ActorPositionWS (vehicle ground-contact pivot Z=0), NOT ObjectPositionWS (per-component bounds center!),
    # otherwise elevated modular parts (Turret at Z=132cm, Gun barrel at Z=172cm) get WP.Z - ObjCenter.Z <= 0 and coat in solid tan!
    wp = _expr(mat, unreal.MaterialExpressionWorldPosition, -1100, -900)
    op_cls = getattr(unreal, "MaterialExpressionActorPositionWS", None) or getattr(unreal, "MaterialExpressionObjectPositionWS", None)
    op = _expr(mat, op_cls, -1100, -760)
    sub = _expr(mat, unreal.MaterialExpressionSubtract, -900, -840)
    _conn(wp, "", sub, "A")
    _conn(op, "", sub, "B")

    local_z = _expr(mat, unreal.MaterialExpressionComponentMask, -740, -840)
    local_z.set_editor_property("r", False)
    local_z.set_editor_property("g", False)
    local_z.set_editor_property("b", True)
    local_z.set_editor_property("a", False)
    _conn(sub, "", local_z, "")

    p_dh = _expr(mat, unreal.MaterialExpressionScalarParameter, -740, -720)
    p_dh.set_editor_property("parameter_name", "DustHeightCm")
    p_dh.set_editor_property("default_value", 55.0)
    div_z = _expr(mat, unreal.MaterialExpressionDivide, -560, -820)
    _conn(local_z, "", div_z, "A")
    _conn(p_dh, "", div_z, "B")

    inv_z = _expr(mat, unreal.MaterialExpressionSubtract, -400, -820)
    _conn(c_one, "", inv_z, "A")
    _conn(div_z, "", inv_z, "B")

    clamp_z = _expr(mat, unreal.MaterialExpressionClamp, -240, -820)
    _conn(inv_z, "", clamp_z, "")
    _conn(c_zero, "", clamp_z, "Min")
    _conn(c_one, "", clamp_z, "Max")

    p_dstr = _expr(mat, unreal.MaterialExpressionScalarParameter, -240, -680)
    p_dstr.set_editor_property("parameter_name", "DustStrength")
    p_dstr.set_editor_property("default_value", 0.32)
    d_mask = _expr(mat, unreal.MaterialExpressionMultiply, -60, -780)
    _conn(clamp_z, "", d_mask, "A")
    _conn(p_dstr, "", d_mask, "B")

    # True linear-space earthy desert dust (sRGB ~0.55, 0.47, 0.36 -> linear ~0.26, 0.19, 0.11)
    # so dark OPFOR olive and black rubber skirts don't blow out to bright cream-tan!
    p_dcol = _expr(mat, unreal.MaterialExpressionVectorParameter, -240, -540)
    p_dcol.set_editor_property("parameter_name", "DustColor")
    p_dcol.set_editor_property("default_value", unreal.LinearColor(0.26, 0.19, 0.11, 1.0))

    bc_dust = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 140, -400)
    _conn(base_bc, base_bc_out, bc_dust, "A")
    _conn(p_dcol, "", bc_dust, "B")
    _conn(d_mask, "", bc_dust, "Alpha")

    # Damage / Scorch overlay [0..1]
    p_scorch = _expr(mat, unreal.MaterialExpressionScalarParameter, 140, -640)
    p_scorch.set_editor_property("parameter_name", "DamageScorch")
    p_scorch.set_editor_property("default_value", 0.0)
    p_scol = _expr(mat, unreal.MaterialExpressionVectorParameter, 140, -520)
    p_scol.set_editor_property("parameter_name", "ScorchColor")
    p_scol.set_editor_property("default_value", unreal.LinearColor(0.035, 0.030, 0.025, 1.0))

    bc_final = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 360, -340)
    _conn(bc_dust, "", bc_final, "A")
    _conn(p_scol, "", bc_final, "B")
    _conn(p_scorch, "", bc_final, "Alpha")
    _prop(bc_final, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Roughness: dust raises to 0.94, scorch raises to 0.96
    c_dr = _expr(mat, unreal.MaterialExpressionConstant, 0, 220)
    c_dr.set_editor_property("r", 0.94)
    r_dust = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 160, 260)
    _conn(base_rough, base_rough_out, r_dust, "A")
    _conn(c_dr, "", r_dust, "B")
    _conn(d_mask, "", r_dust, "Alpha")

    c_sr = _expr(mat, unreal.MaterialExpressionConstant, 180, 380)
    c_sr.set_editor_property("r", 0.96)
    r_final = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 360, 280)
    _conn(r_dust, "", r_final, "A")
    _conn(c_sr, "", r_final, "B")
    _conn(p_scorch, "", r_final, "Alpha")
    _prop(r_final, "", unreal.MaterialProperty.MP_ROUGHNESS)

    # Metallic attenuated by dust and scorch
    m_dust = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 160, 480)
    _conn(base_metal, base_metal_out, m_dust, "A")
    _conn(c_zero, "", m_dust, "B")
    _conn(d_mask, "", m_dust, "Alpha")
    m_final = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 360, 480)
    _conn(m_dust, "", m_final, "A")
    _conn(c_zero, "", m_final, "B")
    _conn(p_scorch, "", m_final, "Alpha")
    _prop(m_final, "", unreal.MaterialProperty.MP_METALLIC)


def build_master_material(def_bc, def_n, def_orm) -> unreal.Material:
    ensure_dir(DEST_MAT)
    path = f"{DEST_MAT}/M_VehicleMaster"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(mat, unreal.Material):
            unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_VehicleMaster", DEST_MAT, unreal.Material, unreal.MaterialFactoryNew()
        )
    assert isinstance(mat, unreal.Material)

    # UV + optional TrackScrollU for animating tank tread loops!
    uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, -1200, 0)
    p_tile = _expr(mat, unreal.MaterialExpressionScalarParameter, -1200, 130)
    p_tile.set_editor_property("parameter_name", "UVTiling")
    p_tile.set_editor_property("default_value", 1.0)
    uv_mul = _expr(mat, unreal.MaterialExpressionMultiply, -1000, 0)
    _conn(uv, "", uv_mul, "A")
    _conn(p_tile, "", uv_mul, "B")

    p_scroll = _expr(mat, unreal.MaterialExpressionScalarParameter, -1200, 260)
    p_scroll.set_editor_property("parameter_name", "TrackScrollU")
    p_scroll.set_editor_property("default_value", 0.0)
    c_z = _expr(mat, unreal.MaterialExpressionConstant, -1200, 350)
    c_z.set_editor_property("r", 0.0)
    app_vec = _expr(mat, unreal.MaterialExpressionAppendVector, -1000, 260)
    _conn(p_scroll, "", app_vec, "A")
    _conn(c_z, "", app_vec, "B")
    uv_add = _expr(mat, unreal.MaterialExpressionAdd, -820, 60)
    _conn(uv_mul, "", uv_add, "A")
    _conn(app_vec, "", uv_add, "B")

    p_bc = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, -280)
    p_bc.set_editor_property("parameter_name", "BaseColor")
    p_bc.set_editor_property("texture", def_bc)
    _conn(uv_add, "", p_bc, "UVs")

    p_n = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, 40)
    p_n.set_editor_property("parameter_name", "Normal")
    p_n.set_editor_property("texture", def_n)
    p_n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    _conn(uv_add, "", p_n, "UVs")

    p_orm = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -620, 340)
    p_orm.set_editor_property("parameter_name", "ORM")
    p_orm.set_editor_property("texture", def_orm)
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    _conn(uv_add, "", p_orm, "UVs")

    p_tint = _expr(mat, unreal.MaterialExpressionVectorParameter, -380, -440)
    p_tint.set_editor_property("parameter_name", "Tint")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    bc_tint = _expr(mat, unreal.MaterialExpressionMultiply, -180, -300)
    _conn(p_bc, "RGB", bc_tint, "A")
    _conn(p_tint, "", bc_tint, "B")

    _prop(p_n, "RGB", unreal.MaterialProperty.MP_NORMAL)
    _prop(p_orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    p_rscale = _expr(mat, unreal.MaterialExpressionScalarParameter, -300, 300)
    p_rscale.set_editor_property("parameter_name", "RoughnessScale")
    p_rscale.set_editor_property("default_value", 1.0)
    r_mul = _expr(mat, unreal.MaterialExpressionMultiply, -120, 280)
    _conn(p_orm, "G", r_mul, "A")
    _conn(p_rscale, "", r_mul, "B")

    # Separate outputs for helpers
    c0 = _expr(mat, unreal.MaterialExpressionConstant, -120, 390)
    c0.set_editor_property("r", 0.0)
    c1 = _expr(mat, unreal.MaterialExpressionConstant, -120, 440)
    c1.set_editor_property("r", 1.0)
    r_cl = _expr(mat, unreal.MaterialExpressionClamp, 20, 280)
    _conn(r_mul, "", r_cl, "")
    _conn(c0, "", r_cl, "Min")
    _conn(c1, "", r_cl, "Max")

    _add_dust_and_scorch_nodes(mat, bc_tint, "", r_cl, "", p_orm, "B")
    mat.set_editor_property("used_with_nanite", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)
    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Built master material: {path}")
    return mat


def build_decal_material(def_bc, def_n, def_orm) -> unreal.Material:
    ensure_dir(DEST_MAT)
    path = f"{DEST_MAT}/M_VehicleDecal"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(mat, unreal.Material):
            unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_VehicleDecal", DEST_MAT, unreal.Material, unreal.MaterialFactoryNew()
        )
    assert isinstance(mat, unreal.Material)
    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.35)

    p_bc = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, -240)
    p_bc.set_editor_property("parameter_name", "BaseColor")
    p_bc.set_editor_property("texture", def_bc)
    _prop(p_bc, "A", unreal.MaterialProperty.MP_OPACITY_MASK)

    p_n = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 60)
    p_n.set_editor_property("parameter_name", "Normal")
    p_n.set_editor_property("texture", def_n)
    p_n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    _prop(p_n, "RGB", unreal.MaterialProperty.MP_NORMAL)

    p_orm = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -560, 340)
    p_orm.set_editor_property("parameter_name", "ORM")
    p_orm.set_editor_property("texture", def_orm)
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    _prop(p_orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    c0 = _expr(mat, unreal.MaterialExpressionConstant, -180, 480)
    c0.set_editor_property("r", 0.0)
    _add_dust_and_scorch_nodes(mat, p_bc, "RGB", p_orm, "G", c0, "")
    mat.set_editor_property("used_with_nanite", True)
    mat.set_editor_property("used_with_instanced_static_meshes", True)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Built decal master material: {path}")
    return mat


def create_mi(mi_name: str, parent: unreal.Material, bc, n, orm, params: dict) -> unreal.MaterialInstanceConstant:
    ensure_dir(DEST_MAT)
    path = f"{DEST_MAT}/{mi_name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mi = unreal.EditorAssetLibrary.load_asset(path)
    else:
        mi = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            mi_name, DEST_MAT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    assert isinstance(mi, unreal.MaterialInstanceConstant)
    unreal.MaterialEditingLibrary.set_material_instance_parent(mi, parent)
    unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "BaseColor", bc)
    unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "Normal", n)
    unreal.MaterialEditingLibrary.set_material_instance_texture_parameter_value(mi, "ORM", orm)
    for k, v in params.items():
        if isinstance(v, (tuple, list)):
            unreal.MaterialEditingLibrary.set_material_instance_vector_parameter_value(
                mi, k, unreal.LinearColor(float(v[0]), float(v[1]), float(v[2]), 1.0)
            )
        else:
            unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, k, float(v))
    unreal.MaterialEditingLibrary.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    return mi


def import_part_mesh(fbx_path: str, dest_pkg: str, mesh_name: str, role: str, mis: dict) -> dict:
    ensure_dir(dest_pkg)
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = dest_pkg
    task.destination_name = mesh_name
    task.automated = True
    task.replace_existing = True
    task.save = True

    opts = unreal.FbxImportUI()
    opts.import_mesh = True
    opts.import_as_skeletal = False
    opts.import_materials = False
    opts.import_textures = False
    opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    sm_opts = opts.static_mesh_import_data
    sm_opts.combine_meshes = True
    sm_opts.auto_generate_collision = (role == "hull")
    sm_opts.convert_scene = True
    sm_opts.convert_scene_unit = True
    sm_opts.force_front_x_axis = False
    sm_opts.import_uniform_scale = 1.0
    sm_opts.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
    task.options = opts

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    asset = unreal.EditorAssetLibrary.load_asset(f"{dest_pkg}/{mesh_name}")
    if not isinstance(asset, unreal.StaticMesh):
        for p in task.imported_object_paths or []:
            cand = unreal.EditorAssetLibrary.load_asset(p)
            if isinstance(cand, unreal.StaticMesh):
                asset = cand
                break
    if not isinstance(asset, unreal.StaticMesh):
        print(f"ERROR: StaticMesh import failed: {mesh_name}")
        return {"name": mesh_name, "status": "FAILED"}

    # Assign MI_Veh_* slots
    static_mats = list(asset.get_editor_property("static_materials"))
    assigned = []
    for idx, smat in enumerate(static_mats):
        sn = str(smat.get_editor_property("material_slot_name")).split(".")[0]
        if sn in mis:
            asset.set_material(idx, mis[sn])
            assigned.append(sn)
        else:
            print(f"WARN: {mesh_name} slot '{sn}' has no matching MI")

    # Enable Nanite on hulls per spec
    nanite_on = (role == "hull")
    try:
        ns = asset.get_editor_property("nanite_settings")
        ns.enabled = nanite_on
        asset.set_editor_property("nanite_settings", ns)
    except Exception as e:
        print(f"WARN: nanite flag failed on {mesh_name}: {e}")

    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    return {
        "name": mesh_name,
        "role": role,
        "path": asset.get_path_name(),
        "nanite": nanite_on,
        "materials": assigned,
        "status": "OK",
    }


def main() -> None:
    print("=== IMPORT COH VEHICLES START ===")
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    # 1. Import all 2K textures
    tex_cache: dict[str, unreal.Texture2D] = {}
    for fn in sorted(os.listdir(VEH_TEX_DIR)):
        if not fn.lower().endswith(".png"):
            continue
        stem = os.path.splitext(fn)[0]
        kind = "bc" if stem.endswith("_BC") else ("n" if stem.endswith("_N") else ("orm" if stem.endswith("_ORM") else ""))
        if not kind:
            continue
        t = import_texture(os.path.join(VEH_TEX_DIR, fn), stem, kind)
        if t:
            tex_cache[stem] = t
    print(f"Imported {len(tex_cache)} textures into {DEST_TEX}")

    # 2. Build M_VehicleMaster & M_VehicleDecal + MI_Veh_*
    master = build_master_material(
        tex_cache["T_Veh_US_CARC_Tan_BC"], tex_cache["T_Veh_US_CARC_Tan_N"], tex_cache["T_Veh_US_CARC_Tan_ORM"]
    )
    decal_master = build_decal_material(
        tex_cache["T_Veh_Decals_US_BC"], tex_cache["T_Veh_Decals_US_N"], tex_cache["T_Veh_Decals_US_ORM"]
    )
    mis = {}
    for mi_name, (stem, is_dec, params) in MI_DEFS.items():
        bc, n, orm = tex_cache.get(f"{stem}_BC"), tex_cache.get(f"{stem}_N"), tex_cache.get(f"{stem}_ORM")
        if bc and n and orm:
            mis[mi_name] = create_mi(mi_name, decal_master if is_dec else master, bc, n, orm, params)
    print(f"Created {len(mis)} material instances under {DEST_MAT}")

    # 3. Import every vehicle part FBX to /Game/Vehicles/Coh/<Vehicle>/
    report_vehs = []
    for veh in manifest["vehicles"]:
        vn = veh["name"]
        dest_pkg = f"{DEST_ROOT}/{vn}"
        p_res = []
        for part in veh["parts"]:
            fbx_full = os.path.join(VEH_OUT_DIR, part["fbx_rel"])
            res = import_part_mesh(fbx_full, dest_pkg, part["name"], part["role"], mis)
            p_res.append(res)
            print(f"  {part['name']:28s} role={part['role']:12s} nanite={str(res.get('nanite')):5s} {res['status']}")
        report_vehs.append({"name": vn, "parts": p_res})

    rpath = os.path.join(VEH_OUT_DIR, "ue_vehicles_import_report.json")
    with open(rpath, "w", encoding="utf-8") as f:
        json.dump({"textures": len(tex_cache), "materials": list(mis.keys()), "vehicles": report_vehs}, f, indent=2)
    print(f"=== IMPORT COH VEHICLES DONE -> {rpath} ===")


if __name__ == "__main__":
    main()
