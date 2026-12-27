"""UE 5.8 headless Python script to import the Desert Storm modular kit into
/Game/Environment/Desert/Kit/.

Run by the orchestrator (never run concurrently with another Editor/UBT process):
    UnrealEditor-Cmd.exe "c:/WW3_Build/WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash \
        -abslog="c:/WW3_Build/Saved/Logs/import_coh_kit.log" \
        -ExecutePythonScript="c:/WW3_Build/Tools/coh_kit/import_kit.py"

Creates:
- /Game/Environment/Desert/Kit/Textures/T_Kit_*_{BC,N,ORM}  (DX normal, FlipGreen=False)
- /Game/Environment/Desert/Kit/Materials/M_KitMaster        (BaseColor/Normal/ORM + world-space top dust overlay)
- /Game/Environment/Desert/Kit/Materials/MI_Kit_*           (one instance per texture set)
- /Game/Environment/Desert/Kit/Meshes/SM_*                  (Nanite enabled if tris > 2000, UCX hulls preserved)
"""
from __future__ import annotations

import json
import os
import unreal

KIT_OUT_DIR = r"C:\WW3_Build\Tools\coh_kit\out"
KIT_TEX_DIR = os.path.join(KIT_OUT_DIR, "textures")
MANIFEST_PATH = os.path.join(KIT_OUT_DIR, "kit_manifest.json")

DEST_ROOT = "/Game/Environment/Desert/Kit"
DEST_TEX = f"{DEST_ROOT}/Textures"
DEST_MAT = f"{DEST_ROOT}/Materials"
DEST_MESH = f"{DEST_ROOT}/Meshes"

# Material instance -> (BaseColor texture stem, Normal/ORM texture stem, extra default params)
MI_DEFS: dict[str, tuple[str, str, dict]] = {
    "MI_Kit_PlasterWhite": ("T_Kit_PlasterWhite", "T_Kit_PlasterWhite", {"DustStrength": 0.34, "RoughnessScale": 1.0}),
    "MI_Kit_PlasterRuined": ("T_Kit_PlasterRuined", "T_Kit_PlasterRuined", {"DustStrength": 0.45, "RoughnessScale": 1.05}),
    "MI_Kit_MudPlaster": ("T_Kit_MudPlaster", "T_Kit_MudPlaster", {"DustStrength": 0.38, "RoughnessScale": 1.0}),
    "MI_Kit_ConcreteWall": ("T_Kit_ConcreteWall", "T_Kit_ConcreteWall", {"DustStrength": 0.38, "RoughnessScale": 1.0}),
    "MI_Kit_Hesco": ("T_Kit_Hesco", "T_Kit_Hesco", {"DustStrength": 0.28, "RoughnessScale": 1.0}),
    "MI_Kit_SandFill": ("T_Kit_SandFill", "T_Kit_SandFill", {"DustStrength": 0.15, "RoughnessScale": 1.05}),
    "MI_Kit_Sandbag": ("T_Kit_Sandbag", "T_Kit_Sandbag", {"DustStrength": 0.26, "RoughnessScale": 1.0}),
    "MI_Kit_SteelDark": ("T_Kit_SteelDark", "T_Kit_SteelDark", {"DustStrength": 0.22, "RoughnessScale": 0.95}),
    "MI_Kit_Wood": ("T_Kit_Wood", "T_Kit_Wood", {"DustStrength": 0.30, "RoughnessScale": 1.0}),
    "MI_Kit_TentCanvas": ("T_Kit_TentCanvas", "T_Kit_TentCanvas", {"DustStrength": 0.40, "RoughnessScale": 1.0}),
    "MI_Kit_Corrugated": ("T_Kit_Corrugated", "T_Kit_Corrugated", {"DustStrength": 0.32, "RoughnessScale": 0.95}),
    "MI_Kit_RefineryMetal": ("T_Kit_RefineryMetal", "T_Kit_RefineryMetal", {"DustStrength": 0.30, "RoughnessScale": 0.95}),
    "MI_Kit_Container_Tan": ("T_Kit_Container_Tan", "T_Kit_Container", {"DustStrength": 0.32, "RoughnessScale": 1.0}),
    "MI_Kit_Container_Green": ("T_Kit_Container_Green", "T_Kit_Container", {"DustStrength": 0.30, "RoughnessScale": 1.0}),
    "MI_Kit_Container_RustRed": ("T_Kit_Container_RustRed", "T_Kit_Container", {"DustStrength": 0.30, "RoughnessScale": 1.0}),
    "MI_Kit_Props": ("T_Kit_Props", "T_Kit_Props", {"DustStrength": 0.24, "RoughnessScale": 1.0}),
}


def ensure_dir(pkg_dir: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(pkg_dir):
        unreal.EditorAssetLibrary.make_directory(pkg_dir)


def import_texture(src_file: str, dest_name: str, kind: str) -> unreal.Texture2D | None:
    """kind in {'bc', 'n', 'orm'}. Normals are pre-converted to DirectX (-Y), so FlipGreen=False."""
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
    else:  # orm linear masks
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


def build_master_material(default_bc: unreal.Texture2D, default_n: unreal.Texture2D, default_orm: unreal.Texture2D) -> unreal.Material:
    ensure_dir(DEST_MAT)
    path = f"{DEST_MAT}/M_KitMaster"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        mat = unreal.EditorAssetLibrary.load_asset(path)
        if isinstance(mat, unreal.Material):
            unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
    else:
        mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
            "M_KitMaster", DEST_MAT, unreal.Material, unreal.MaterialFactoryNew()
        )
    assert isinstance(mat, unreal.Material)

    # UV tiling
    uv = _expr(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 0)
    uv_tile = _expr(mat, unreal.MaterialExpressionScalarParameter, -1100, 140)
    uv_tile.set_editor_property("parameter_name", "UVTiling")
    uv_tile.set_editor_property("default_value", 1.0)
    uv_mul = _expr(mat, unreal.MaterialExpressionMultiply, -900, 0)
    _conn(uv, "", uv_mul, "A")
    _conn(uv_tile, "", uv_mul, "B")

    # Texture params
    p_bc = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -680, -300)
    p_bc.set_editor_property("parameter_name", "BaseColor")
    p_bc.set_editor_property("texture", default_bc)
    _conn(uv_mul, "", p_bc, "UVs")

    p_n = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -680, 40)
    p_n.set_editor_property("parameter_name", "Normal")
    p_n.set_editor_property("texture", default_n)
    p_n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    _conn(uv_mul, "", p_n, "UVs")

    p_orm = _expr(mat, unreal.MaterialExpressionTextureSampleParameter2D, -680, 360)
    p_orm.set_editor_property("parameter_name", "ORM")
    p_orm.set_editor_property("texture", default_orm)
    p_orm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    _conn(uv_mul, "", p_orm, "UVs")

    # Tint
    p_tint = _expr(mat, unreal.MaterialExpressionVectorParameter, -400, -480)
    p_tint.set_editor_property("parameter_name", "Tint")
    p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    bc_tint = _expr(mat, unreal.MaterialExpressionMultiply, -240, -340)
    _conn(p_bc, "RGB", bc_tint, "A")
    _conn(p_tint, "", bc_tint, "B")

    # World-space top-down desert dust mask: saturate(pow(saturate(VertexNormalWS.Z), sharpness)) * DustStrength * noise
    vn = _expr(mat, unreal.MaterialExpressionVertexNormalWS, -960, -780)
    vn_z = _expr(mat, unreal.MaterialExpressionComponentMask, -760, -780)
    vn_z.set_editor_property("r", False)
    vn_z.set_editor_property("g", False)
    vn_z.set_editor_property("b", True)
    vn_z.set_editor_property("a", False)
    _conn(vn, "", vn_z, "")

    c_zero = _expr(mat, unreal.MaterialExpressionConstant, -760, -680)
    c_zero.set_editor_property("r", 0.0)
    c_one = _expr(mat, unreal.MaterialExpressionConstant, -760, -620)
    c_one.set_editor_property("r", 1.0)
    z_clamp = _expr(mat, unreal.MaterialExpressionClamp, -580, -760)
    _conn(vn_z, "", z_clamp, "")
    _conn(c_zero, "", z_clamp, "Min")
    _conn(c_one, "", z_clamp, "Max")

    p_sharp = _expr(mat, unreal.MaterialExpressionScalarParameter, -580, -640)
    p_sharp.set_editor_property("parameter_name", "DustTopSharpness")
    p_sharp.set_editor_property("default_value", 2.2)
    z_pow = _expr(mat, unreal.MaterialExpressionPower, -400, -740)
    _conn(z_clamp, "", z_pow, "Base")
    _conn(p_sharp, "", z_pow, "Exp")

    # Subtle world-space breakup via sine product so it stays fast in Lumen/Nanite with zero noise texture cost
    dust_str = _expr(mat, unreal.MaterialExpressionScalarParameter, -400, -600)
    dust_str.set_editor_property("parameter_name", "DustStrength")
    dust_str.set_editor_property("default_value", 0.30)

    dust_mask = _expr(mat, unreal.MaterialExpressionMultiply, -200, -700)
    _conn(z_pow, "", dust_mask, "A")
    _conn(dust_str, "", dust_mask, "B")

    # Multiply by gentle procedural world-pos breakup if Noise node exists
    if hasattr(unreal, "MaterialExpressionNoise"):
        wp = _expr(mat, unreal.MaterialExpressionWorldPosition, -960, -960)
        nz = _expr(mat, unreal.MaterialExpressionNoise, -720, -960)
        try:
            nz.set_editor_property("scale", 0.015)
            nz.set_editor_property("levels", 2)
        except Exception:
            pass
        _conn(wp, "", nz, "Position")
        # remap 0.45..1.05
        n_mul = _expr(mat, unreal.MaterialExpressionMultiply, -520, -960)
        n_amp = _expr(mat, unreal.MaterialExpressionConstant, -680, -880)
        n_amp.set_editor_property("r", 0.6)
        _conn(nz, "", n_mul, "A")
        _conn(n_amp, "", n_mul, "B")
        n_add = _expr(mat, unreal.MaterialExpressionAdd, -360, -940)
        n_base = _expr(mat, unreal.MaterialExpressionConstant, -520, -860)
        n_base.set_editor_property("r", 0.55)
        _conn(n_mul, "", n_add, "A")
        _conn(n_base, "", n_add, "B")
        dm_var = _expr(mat, unreal.MaterialExpressionMultiply, -40, -700)
        _conn(dust_mask, "", dm_var, "A")
        _conn(n_add, "", dm_var, "B")
        dm_cl = _expr(mat, unreal.MaterialExpressionClamp, 100, -700)
        _conn(dm_var, "", dm_cl, "")
        _conn(c_zero, "", dm_cl, "Min")
        _conn(c_one, "", dm_cl, "Max")
        final_dust = dm_cl
    else:
        final_dust = dust_mask

    p_dust_col = _expr(mat, unreal.MaterialExpressionVectorParameter, -240, -520)
    p_dust_col.set_editor_property("parameter_name", "DustColor")
    p_dust_col.set_editor_property("default_value", unreal.LinearColor(0.56, 0.44, 0.28, 1.0))  # ochre linear

    bc_lerp = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 220, -340)
    _conn(bc_tint, "", bc_lerp, "A")
    _conn(p_dust_col, "", bc_lerp, "B")
    _conn(final_dust, "", bc_lerp, "Alpha")
    _prop(bc_lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal strength
    p_nstr = _expr(mat, unreal.MaterialExpressionScalarParameter, -320, 140)
    p_nstr.set_editor_property("parameter_name", "NormalStrength")
    p_nstr.set_editor_property("default_value", 1.0)
    if hasattr(unreal, "MaterialExpressionFlattenNormal"):
        # 1 - strength controls flatten amount
        one_minus = _expr(mat, unreal.MaterialExpressionSubtract, -160, 140)
        _conn(c_one, "", one_minus, "A")
        _conn(p_nstr, "", one_minus, "B")
        n_flat = _expr(mat, unreal.MaterialExpressionFlattenNormal, 20, 60)
        _conn(p_n, "RGB", n_flat, "Normal")
        _conn(one_minus, "", n_flat, "Flatness")
        _prop(n_flat, "", unreal.MaterialProperty.MP_NORMAL)
    else:
        _prop(p_n, "RGB", unreal.MaterialProperty.MP_NORMAL)

    # ORM: R=AO, G=Roughness (scaled + lerped to dust rough), B=Metallic (attenuated by dust)
    _prop(p_orm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    p_rscale = _expr(mat, unreal.MaterialExpressionScalarParameter, -360, 320)
    p_rscale.set_editor_property("parameter_name", "RoughnessScale")
    p_rscale.set_editor_property("default_value", 1.0)
    r_mul = _expr(mat, unreal.MaterialExpressionMultiply, -180, 300)
    _conn(p_orm, "G", r_mul, "A")
    _conn(p_rscale, "", r_mul, "B")
    r_cl = _expr(mat, unreal.MaterialExpressionClamp, -30, 300)
    _conn(r_mul, "", r_cl, "")
    _conn(c_zero, "", r_cl, "Min")
    _conn(c_one, "", r_cl, "Max")
    p_dr = _expr(mat, unreal.MaterialExpressionScalarParameter, -30, 420)
    p_dr.set_editor_property("parameter_name", "DustRoughness")
    p_dr.set_editor_property("default_value", 0.94)
    r_lerp = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 180, 320)
    _conn(r_cl, "", r_lerp, "A")
    _conn(p_dr, "", r_lerp, "B")
    _conn(final_dust, "", r_lerp, "Alpha")
    _prop(r_lerp, "", unreal.MaterialProperty.MP_ROUGHNESS)

    m_lerp = _expr(mat, unreal.MaterialExpressionLinearInterpolate, 180, 480)
    _conn(p_orm, "B", m_lerp, "A")
    _conn(c_zero, "", m_lerp, "B")
    _conn(final_dust, "", m_lerp, "Alpha")
    _prop(m_lerp, "", unreal.MaterialProperty.MP_METALLIC)

    unreal.MaterialEditingLibrary.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    print(f"Built master material: {path}")
    return mat


def create_mi(mi_name: str, parent: unreal.Material, bc: unreal.Texture2D, n: unreal.Texture2D, orm: unreal.Texture2D, params: dict) -> unreal.MaterialInstanceConstant:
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
        unreal.MaterialEditingLibrary.set_material_instance_scalar_parameter_value(mi, k, float(v))
    unreal.MaterialEditingLibrary.update_material_instance(mi)
    unreal.EditorAssetLibrary.save_loaded_asset(mi)
    return mi


def import_kit_mesh(fbx_path: str, mesh_name: str, target_tris: int, mis: dict[str, unreal.MaterialInstanceConstant]) -> dict:
    ensure_dir(DEST_MESH)
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = DEST_MESH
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
    sm_opts.auto_generate_collision = False   # Keep bundled UCX_* convex hulls!
    sm_opts.one_convex_hull_per_ucx = True
    sm_opts.convert_scene = True
    sm_opts.convert_scene_unit = True
    sm_opts.force_front_x_axis = False
    sm_opts.import_uniform_scale = 1.0
    sm_opts.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS
    task.options = opts

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    asset = unreal.EditorAssetLibrary.load_asset(f"{DEST_MESH}/{mesh_name}")
    if not isinstance(asset, unreal.StaticMesh) and task.imported_object_paths:
        for p in task.imported_object_paths:
            cand = unreal.EditorAssetLibrary.load_asset(p)
            if isinstance(cand, unreal.StaticMesh):
                asset = cand
                break
    if not isinstance(asset, unreal.StaticMesh):
        print(f"ERROR: Could not load StaticMesh for {mesh_name}")
        return {"name": mesh_name, "status": "FAILED"}

    # Assign MI_Kit_* per material slot name
    static_mats = list(asset.get_editor_property("static_materials"))
    assigned = []
    for idx, smat in enumerate(static_mats):
        slot_name = str(smat.get_editor_property("material_slot_name"))
        if slot_name in mis:
            asset.set_material(idx, mis[slot_name])
            assigned.append(slot_name)
        else:
            # fallback prefix match (e.g. ".001" suffixes)
            base = slot_name.split(".")[0]
            if base in mis:
                asset.set_material(idx, mis[base])
                assigned.append(base)
            else:
                print(f"WARN: {mesh_name} slot '{slot_name}' has no matching MI")

    # Enable Nanite on meshes over 2000 tris
    nanite_on = target_tris > 2000
    try:
        ns = asset.get_editor_property("nanite_settings")
        ns.enabled = nanite_on
        asset.set_editor_property("nanite_settings", ns)
    except Exception as e:
        print(f"WARN: nanite flag failed on {mesh_name}: {e}")

    # Verify UCX convex collision hulls
    convex_count = 0
    try:
        body = asset.get_editor_property("body_setup")
        if body:
            body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_DEFAULT)
            agg = body.get_editor_property("agg_geom")
            convex_count = len(agg.get_editor_property("convex_elems"))
    except Exception as e:
        print(f"WARN: body_setup inspect failed on {mesh_name}: {e}")

    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    return {
        "name": mesh_name,
        "status": "OK",
        "path": asset.get_path_name(),
        "nanite": nanite_on,
        "convex_hulls": convex_count,
        "materials_assigned": assigned,
    }


def main() -> None:
    print("=== IMPORT COH DESERT KIT START ===")
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    # 1. Import textures
    tex_cache: dict[str, unreal.Texture2D] = {}
    for fn in sorted(os.listdir(KIT_TEX_DIR)):
        if not fn.lower().endswith(".png"):
            continue
        stem = os.path.splitext(fn)[0]
        if stem.endswith("_BC"):
            kind = "bc"
        elif stem.endswith("_N"):
            kind = "n"
        elif stem.endswith("_ORM"):
            kind = "orm"
        else:
            continue
        tex = import_texture(os.path.join(KIT_TEX_DIR, fn), stem, kind)
        if tex:
            tex_cache[stem] = tex
    print(f"Imported {len(tex_cache)} textures into {DEST_TEX}")

    # 2. Build M_KitMaster & MI_Kit_*
    master = build_master_material(
        tex_cache["T_Kit_ConcreteWall_BC"],
        tex_cache["T_Kit_ConcreteWall_N"],
        tex_cache["T_Kit_ConcreteWall_ORM"],
    )
    mis: dict[str, unreal.MaterialInstanceConstant] = {}
    for mi_name, (bc_stem, n_stem, params) in MI_DEFS.items():
        bc = tex_cache.get(f"{bc_stem}_BC")
        n = tex_cache.get(f"{n_stem}_N")
        orm = tex_cache.get(f"{n_stem}_ORM")
        if bc and n and orm:
            mis[mi_name] = create_mi(mi_name, master, bc, n, orm, params)
        else:
            print(f"ERROR: Missing textures for {mi_name}: bc={bool(bc)} n={bool(n)} orm={bool(orm)}")
    print(f"Created {len(mis)} material instances under {DEST_MAT}")

    # 3. Import all static meshes
    results = []
    for piece in manifest["pieces"]:
        fbx_path = os.path.join(KIT_OUT_DIR, piece["fbx"])
        res = import_kit_mesh(fbx_path, piece["name"], int(piece["tris"]), mis)
        results.append(res)
        print(f"  {piece['name']:30s} nanite={str(res.get('nanite')):5s} ucx={res.get('convex_hulls', 0)} status={res['status']}")

    report_path = os.path.join(KIT_OUT_DIR, "ue_import_report.json")
    with open(report_path, "w", encoding="utf-8") as f:
        json.dump({"textures": len(tex_cache), "materials": list(mis.keys()), "meshes": results}, f, indent=2)
    print(f"=== IMPORT COH DESERT KIT DONE ({len(results)} meshes) -> {report_path} ===")


if __name__ == "__main__":
    main()
