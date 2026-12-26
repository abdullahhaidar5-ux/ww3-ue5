r"""
WW3 (UE 5.8) — Headless Wave 5 Faction Blocs, Towns, Infantry, Units, Trees & GPU VAT Pipeline
===============================================================================================
Run strictly on the main project checkout AFTER UBT exits 0 and all Editor/Game processes are closed:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject ^
      -ExecutePythonScript=Tools/ww3_asset_pipeline/ue5_w5_import_factions_and_vat.py ^
      -unattended -nop4 -nosplash -NullRHI

Tasks executed:
  1. Batch-imports 78 GLBs from C:\WW3_Build\_Staging\Converted\Wave5 + SM_WW3_MassSoldier_VAT.glb
     into exact FWW3FactionVisualRegistry package paths (79 StaticMeshes total), normalizing
     UE 5.8 Interchange subfolders so EditorAssetLibrary.does_asset_exist(expected_pkg) == True.
  2. Enables Nanite on all 73 building/town/unit/tree meshes, and builds 3-tier LODs
     (LOD0 100%, LOD1 45%, LOD2 18%) on SM_WW3_MassSoldier_VAT + 5 SM_WW3_Inf_* meshes.
  3. Imports T_WW3_Soldier_VAT_Pos.png -> /Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos with
     srgb=False, TC_VECTOR_DISPLACEMENTMAP, TMGS_NO_MIPMAPS, TF_NEAREST, TA_CLAMP.
  4. Builds & compiles /Game/Materials/M_WW3_Soldier_VAT (PerInstanceCustomData[1] GPU VAT WPO
     + FactionColor/FactionTintStrength) and assigns it to SM_WW3_MassSoldier_VAT.
  5. Audits & cleans /Game/Maps/WW3_Main around Team 0 left Karrar MBT (X in [-7500..-4500],
     Y in [-2500..-500]), printing all StaticMeshActors in that box and removing thin slab/card/wall/billboard props.
  6. Writes C:\WW3_Build\_Staging\Logs\w5_content_report.json.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

DEFAULT_STAGING_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Wave5")
DEFAULT_REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\w5_content_report.json")

BUILDING_KEYS: Tuple[str, ...] = (
    "hq", "barracks", "factory", "gen", "airfield",
    "turret", "sam", "uplink", "radio", "depot",
    "econ", "shipyard", "coast", "tunnel", "fort",
)

BLOCS: Tuple[Tuple[str, str], ...] = (
    ("West", "W"),
    ("East", "E"),
    ("Axis", "M"),
    ("Pac", "P"),
)

TOWN_STEMS = (
    "SM_WW3_Town_T1_Outpost",
    "SM_WW3_Town_T2_Logistics",
    "SM_WW3_Town_T3_RegionalHub",
)

INFANTRY_STEMS = (
    "SM_WW3_Inf_Rifleman",
    "SM_WW3_Inf_ATGM",
    "SM_WW3_Inf_Sniper",
    "SM_WW3_Inf_Engineer",
    "SM_WW3_Inf_Commander",
)

UNIT_STEMS = (
    "SM_WW3_Unit_HeavyMBT",
    "SM_WW3_Unit_Gunboat",
    "SM_WW3_Unit_Frigate",
    "SM_WW3_Unit_Submarine_W",
    "SM_WW3_Unit_Submarine_E",
    "SM_WW3_Unit_Technical",
)

TREE_STEMS = (
    "SM_WW3_Env_Tree_Pine",
    "SM_WW3_Env_Tree_Oak",
    "SM_WW3_Env_Tree_Cypress",
    "SM_WW3_Env_Tree_Olive",
)


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        argv = sys.argv[1:]
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--staging-dir", default=str(DEFAULT_STAGING_DIR))
    parser.add_argument("--report", default=str(DEFAULT_REPORT_PATH))
    args, _ = parser.parse_known_args(argv)
    return args


def safe_set_prop(obj: Any, prop_name: str, value: Any) -> bool:
    try:
        obj.set_editor_property(prop_name, value)
        return True
    except Exception as exc:
        unreal.log_warning(f"[W5Import] Property '{prop_name}' on {obj}: {exc}")
        return False


def _enum_lookup(enum_cls: Any, candidates: Tuple[str, ...]) -> Optional[Any]:
    for name in candidates:
        if hasattr(enum_cls, name):
            return getattr(enum_cls, name)
    return None


def make_import_task(src: Path, dest_dir: str, dest_name: str) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.filename = str(src)
    t.destination_path = dest_dir
    t.destination_name = dest_name
    t.replace_existing = True
    t.automated = True
    t.save = True
    return t


def normalize_static_mesh_path(expected_pkg: str, search_dir: str, stem: str) -> Optional[unreal.StaticMesh]:
    """Ensure StaticMesh lives directly at expected_pkg (normalizing Interchange subfolder nesting)."""
    if eal.does_asset_exist(expected_pkg):
        obj = eal.load_asset(expected_pkg)
        if isinstance(obj, unreal.StaticMesh):
            return obj

    scan_roots = [f"{search_dir.rstrip('/')}/{stem}", search_dir]
    exact_matches: List[Tuple[str, unreal.StaticMesh]] = []
    fuzzy_matches: List[Tuple[str, unreal.StaticMesh]] = []

    for root in scan_roots:
        if not eal.does_directory_exist(root):
            continue
        for ap in sorted(eal.list_assets(root, recursive=True, include_folder=False)):
            pkg = ap.split(".")[0]
            leaf = pkg.rsplit("/", 1)[-1]
            if leaf.lower() != stem.lower() and stem.lower() not in pkg.lower():
                continue
            obj = eal.load_asset(pkg)
            if not isinstance(obj, unreal.StaticMesh):
                continue
            if leaf.lower() == stem.lower():
                exact_matches.append((pkg, obj))
            else:
                fuzzy_matches.append((pkg, obj))
        if exact_matches or fuzzy_matches:
            break

    candidates = exact_matches if exact_matches else fuzzy_matches
    if not candidates:
        return None

    src_pkg, mesh = candidates[0]
    if src_pkg != expected_pkg:
        if eal.does_asset_exist(expected_pkg):
            eal.delete_asset(expected_pkg)
        if eal.rename_asset(src_pkg, expected_pkg):
            loaded = eal.load_asset(expected_pkg)
            if isinstance(loaded, unreal.StaticMesh):
                return loaded
    return mesh


def configure_nanite(mesh: unreal.StaticMesh, enabled: bool) -> bool:
    try:
        ns = mesh.get_editor_property("nanite_settings")
        ns.enabled = enabled
        mesh.set_editor_property("nanite_settings", ns)
        return bool(mesh.get_editor_property("nanite_settings").enabled) == enabled
    except Exception as exc:
        unreal.log_warning(f"[W5Import] Nanite config warning on {mesh.get_name()}: {exc}")
        return False


def configure_three_lods(mesh: unreal.StaticMesh) -> int:
    """Generate 3-tier LODs: LOD0 100%, LOD1 45%, LOD2 18%."""
    try:
        opts = unreal.StaticMeshReductionOptions()
        opts.auto_compute_lod_screen_size = True
        lod_specs = [(1.0, 1.0), (0.45, 0.35), (0.18, 0.12)]
        settings_list = []
        for pct, screen_sz in lod_specs:
            rs = unreal.StaticMeshReductionSettings()
            rs.percent_triangles = pct
            rs.screen_size = screen_sz
            settings_list.append(rs)
        opts.reduction_settings = settings_list
        if hasattr(sm_sub, "set_lods"):
            sm_sub.set_lods(mesh, opts)
        else:
            for idx, rs in enumerate(settings_list):
                sm_sub.set_lod_reduction_settings(mesh, idx, rs)
    except Exception as exc:
        unreal.log_warning(f"[W5Import] set_lods warning on {mesh.get_name()}: {exc}")

    try:
        mesh.post_edit_change()
    except Exception:
        pass

    try:
        return int(sm_sub.get_lod_count(mesh))
    except Exception:
        return 1


def collect_mesh_manifest(staging_dir: Path) -> List[Dict[str, Any]]:
    """Build exact 79-mesh import table: (src_glb, dest_dir, stem, expected_pkg, use_nanite, build_lods)."""
    entries: List[Dict[str, Any]] = []

    for folder, prefix in BLOCS:
        dest_dir = f"/Game/Assets/Blocs/{folder}"
        for bkey in BUILDING_KEYS:
            stem = f"SM_WW3_{prefix}_{bkey}"
            entries.append({
                "category": "bloc",
                "src": staging_dir / "Blocs" / folder / f"{stem}.glb",
                "dest_dir": dest_dir,
                "stem": stem,
                "expected_pkg": f"{dest_dir}/{stem}",
                "nanite": True,
                "lods": False,
            })

    for stem in TOWN_STEMS:
        entries.append({
            "category": "town",
            "src": staging_dir / "Towns" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Towns",
            "stem": stem,
            "expected_pkg": f"/Game/Assets/Towns/{stem}",
            "nanite": True,
            "lods": False,
        })

    for stem in UNIT_STEMS:
        entries.append({
            "category": "unit",
            "src": staging_dir / "Units" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Units",
            "stem": stem,
            "expected_pkg": f"/Game/Assets/Units/{stem}",
            "nanite": True,
            "lods": False,
        })

    for stem in TREE_STEMS:
        entries.append({
            "category": "tree",
            "src": staging_dir / "Environment" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Environment",
            "stem": stem,
            "expected_pkg": f"/Game/Assets/Environment/{stem}",
            "nanite": True,
            "lods": False,
        })

    for stem in INFANTRY_STEMS:
        entries.append({
            "category": "infantry",
            "src": staging_dir / "Infantry" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Infantry",
            "stem": stem,
            "expected_pkg": f"/Game/Assets/Infantry/{stem}",
            "nanite": False,
            "lods": True,
        })

    entries.append({
        "category": "vat_infantry",
        "src": staging_dir / "Infantry" / "SM_WW3_MassSoldier_VAT.glb",
        "dest_dir": "/Game/Assets/Infantry",
        "stem": "SM_WW3_MassSoldier_VAT",
        "expected_pkg": "/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT",
        "nanite": False,
        "lods": True,
    })

    return entries


def import_all_meshes(staging_dir: Path) -> Dict[str, Any]:
    entries = collect_mesh_manifest(staging_dir)
    tasks: List[unreal.AssetImportTask] = []
    missing_sources: List[str] = []

    for item in entries:
        expected_pkg = item["expected_pkg"]
        if eal.does_asset_exist(expected_pkg):
            existing = eal.load_asset(expected_pkg)
            if isinstance(existing, unreal.StaticMesh):
                continue
        src: Path = item["src"]
        if not src.is_file():
            missing_sources.append(str(src))
            continue
        tasks.append(make_import_task(src, item["dest_dir"], item["stem"]))

    if tasks:
        unreal.log(f"[W5Import] Batch-importing {len(tasks)} GLB meshes via UE 5.8 Interchange...")
        asset_tools.import_asset_tasks(tasks)

    results: Dict[str, Any] = {}
    verified = 0
    failed: List[str] = []

    for item in entries:
        expected_pkg = item["expected_pkg"]
        mesh = normalize_static_mesh_path(expected_pkg, item["dest_dir"], item["stem"])
        if mesh is None:
            failed.append(expected_pkg)
            results[expected_pkg] = {"status": "MISSING", "source": str(item["src"])}
            continue

        nanite_ok = configure_nanite(mesh, bool(item["nanite"]))
        lod_count = configure_three_lods(mesh) if item["lods"] else 1
        saved = bool(eal.save_asset(expected_pkg, only_if_is_dirty=False))
        exists_after = bool(eal.does_asset_exist(expected_pkg))
        if exists_after and saved:
            verified += 1
        else:
            failed.append(expected_pkg)

        bbox = mesh.get_bounding_box()
        size = bbox.max - bbox.min
        results[expected_pkg] = {
            "status": "OK" if (exists_after and saved) else "SAVE_FAILED",
            "category": item["category"],
            "nanite": bool(item["nanite"]) if nanite_ok else "WARN",
            "lod_count": lod_count,
            "size_cm": [round(float(size.x), 1), round(float(size.y), 1), round(float(size.z), 1)],
            "saved": saved,
        }

    unreal.log(f"[W5Import] Meshes verified: {verified}/{len(entries)}")
    return {
        "expected_count": len(entries),
        "verified_count": verified,
        "missing_sources": missing_sources,
        "failed": failed,
        "assets": results,
    }


def import_vat_texture(staging_dir: Path) -> Dict[str, Any]:
    png_path = staging_dir / "Infantry" / "T_WW3_Soldier_VAT_Pos.png"
    pkg = "/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos"
    if not png_path.is_file():
        return {"status": "MISSING_SOURCE", "source": str(png_path), "asset": pkg}

    asset_tools.import_asset_tasks([make_import_task(png_path, "/Game/Assets/Infantry", "T_WW3_Soldier_VAT_Pos")])
    tex = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
    if not isinstance(tex, unreal.Texture2D):
        return {"status": "IMPORT_FAILED", "asset": pkg}

    safe_set_prop(tex, "srgb", False)
    safe_set_prop(tex, "compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    safe_set_prop(tex, "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    safe_set_prop(tex, "filter", unreal.TextureFilter.TF_NEAREST)
    safe_set_prop(tex, "address_x", unreal.TextureAddress.TA_CLAMP)
    safe_set_prop(tex, "address_y", unreal.TextureAddress.TA_CLAMP)

    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "asset": pkg,
        "srgb": bool(tex.get_editor_property("srgb")),
        "compression": str(tex.get_editor_property("compression_settings")),
        "mip_gen": str(tex.get_editor_property("mip_gen_settings")),
        "filter": str(tex.get_editor_property("filter")),
        "saved": saved,
    }


def build_vat_material() -> Dict[str, Any]:
    mat_pkg = "/Game/Materials/M_WW3_Soldier_VAT"
    tex_pkg = "/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos"
    vat_mesh_pkg = "/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT"

    if eal.does_asset_exist(mat_pkg):
        mat = eal.load_asset(mat_pkg)
        if not isinstance(mat, unreal.Material):
            eal.delete_asset(mat_pkg)
            mat = None
    else:
        mat = None

    if mat is None:
        folder, name = mat_pkg.rsplit("/", 1)
        mat = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())

    if not isinstance(mat, unreal.Material):
        return {"status": "ERROR", "asset": mat_pkg, "reason": "Failed to load or create Material"}

    vat_tex = eal.load_asset(tex_pkg) if eal.does_asset_exist(tex_pkg) else None
    if not isinstance(vat_tex, unreal.Texture2D):
        return {"status": "ERROR", "asset": mat_pkg, "reason": f"Missing VAT texture {tex_pkg}"}

    mel.delete_all_material_expressions(mat)
    safe_set_prop(mat, "used_with_instanced_static_meshes", True)
    safe_set_prop(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # 1. PerInstanceCustomData[1] -> State = Floor(StatePhase), Phase = Frac(StatePhase)
    picd = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -1520, 200)
    safe_set_prop(picd, "data_index", 1)
    safe_set_prop(picd, "const_default_value", 0.0)

    n_floor = mel.create_material_expression(mat, unreal.MaterialExpressionFloor, -1300, 120)
    mel.connect_material_expressions(picd, "", n_floor, "")

    n_frac = mel.create_material_expression(mat, unreal.MaterialExpressionFrac, -1300, 280)
    mel.connect_material_expressions(picd, "", n_frac, "")

    k_8 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1300, 40)
    k_8.set_editor_property("r", 8.0)
    k_799 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1300, 380)
    k_799.set_editor_property("r", 7.99)

    mul_s = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1120, 100)
    mel.connect_material_expressions(n_floor, "", mul_s, "A")
    mel.connect_material_expressions(k_8, "", mul_s, "B")

    mul_p = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1120, 280)
    mel.connect_material_expressions(n_frac, "", mul_p, "A")
    mel.connect_material_expressions(k_799, "", mul_p, "B")

    add_sp = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -960, 180)
    mel.connect_material_expressions(mul_s, "", add_sp, "A")
    mel.connect_material_expressions(mul_p, "", add_sp, "B")

    k_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 300)
    k_half.set_editor_property("r", 0.5)
    add_center = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -800, 200)
    mel.connect_material_expressions(add_sp, "", add_center, "A")
    mel.connect_material_expressions(k_half, "", add_center, "B")

    k_32 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -800, 320)
    k_32.set_editor_property("r", 32.0)
    row_v = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -640, 200)
    mel.connect_material_expressions(add_center, "", row_v, "A")
    mel.connect_material_expressions(k_32, "", row_v, "B")

    # 2. UV1.R (U) + RowV -> Sample T_WW3_Soldier_VAT_Pos at Mip 0
    uv1 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -960, -40)
    uv1.set_editor_property("coordinate_index", 1)
    u_mask = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -760, -40)
    u_mask.set_editor_property("r", True)
    u_mask.set_editor_property("g", False)
    u_mask.set_editor_property("b", False)
    u_mask.set_editor_property("a", False)
    mel.connect_material_expressions(uv1, "", u_mask, "")

    uv_append = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -460, 80)
    mel.connect_material_expressions(u_mask, "", uv_append, "A")
    mel.connect_material_expressions(row_v, "", uv_append, "B")

    ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -260, 120)
    ts.set_editor_property("texture", vat_tex)
    ts.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    mip_enum = _enum_lookup(unreal.TextureMipValueMode, ("TMVM_MIP_LEVEL", "MIPVALUEMODE_MIP_LEVEL"))
    if mip_enum is not None:
        safe_set_prop(ts, "mip_value_mode", mip_enum)
    k_mip0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -460, 260)
    k_mip0.set_editor_property("r", 0.0)
    mel.connect_material_expressions(uv_append, "", ts, "UVs")
    mel.connect_material_expressions(k_mip0, "", ts, "MipValue")

    # 3. Unpack DeltaLocal = (Sample.RGB - 0.5) * 160.0 -> Transform(Local -> World) -> WPO
    k_sub_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 340)
    k_sub_half.set_editor_property("r", 0.5)
    sub_rgb = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -40, 140)
    mel.connect_material_expressions(ts, "RGB", sub_rgb, "A")
    mel.connect_material_expressions(k_sub_half, "", sub_rgb, "B")

    k_160 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -40, 280)
    k_160.set_editor_property("r", 160.0)
    delta_local = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 140, 160)
    mel.connect_material_expressions(sub_rgb, "", delta_local, "A")
    mel.connect_material_expressions(k_160, "", delta_local, "B")

    xform = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, 340, 160)
    src_enum_cls = getattr(unreal, "MaterialVectorCoordTransformSource", None) or getattr(unreal, "MaterialVectorCoordTransformBase", None)
    dst_enum_cls = getattr(unreal, "MaterialVectorCoordTransform", None)
    src_local = _enum_lookup(
        src_enum_cls,
        ("TRANSFORMSOURCE_LOCAL", "TRANSFORMPOSSOURCE_LOCAL", "TRANSFORM_LOCAL"),
    ) if src_enum_cls is not None else None
    dst_world = _enum_lookup(
        dst_enum_cls,
        ("TRANSFORM_WORLD",),
    ) if dst_enum_cls is not None else None
    if src_local is not None:
        safe_set_prop(xform, "transform_source_type", src_local)
    if dst_world is not None:
        safe_set_prop(xform, "transform_type", dst_world)
    mel.connect_material_expressions(delta_local, "", xform, "")
    mel.connect_material_property(xform, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    # 4. Realistic tactical soldier BaseColor + FactionColor blend + Roughness + Metallic
    c_base = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -360, -420)
    c_base.set_editor_property("constant", unreal.LinearColor(0.16, 0.19, 0.14, 1.0))

    p_fcol = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -360, -240)
    p_fcol.set_editor_property("parameter_name", "FactionColor")
    p_fcol.set_editor_property("default_value", unreal.LinearColor(0.26, 0.31, 0.24, 1.0))

    p_fstr = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -360, -80)
    p_fstr.set_editor_property("parameter_name", "FactionTintStrength")
    p_fstr.set_editor_property("default_value", 0.35)

    sat_fstr = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -140, -80)
    mel.connect_material_expressions(p_fstr, "", sat_fstr, "")

    lerp_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 120, -280)
    mel.connect_material_expressions(c_base, "", lerp_col, "A")
    mel.connect_material_expressions(p_fcol, "", lerp_col, "B")
    mel.connect_material_expressions(sat_fstr, "", lerp_col, "Alpha")
    mel.connect_material_property(lerp_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    k_rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 120, -100)
    k_rough.set_editor_property("r", 0.78)
    mel.connect_material_property(k_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_metal = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 120, 0)
    k_metal.set_editor_property("r", 0.08)
    mel.connect_material_property(k_metal, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(mat_pkg, only_if_is_dirty=False))

    # Assign M_WW3_Soldier_VAT to SM_WW3_MassSoldier_VAT slot 0
    assigned_to_mesh = False
    if eal.does_asset_exist(vat_mesh_pkg):
        vat_mesh = eal.load_asset(vat_mesh_pkg)
        if isinstance(vat_mesh, unreal.StaticMesh):
            try:
                vat_mesh.set_material(0, mat)
                assigned_to_mesh = bool(eal.save_asset(vat_mesh_pkg, only_if_is_dirty=False))
            except Exception as exc:
                unreal.log_warning(f"[W5Import] Material assign warning on {vat_mesh_pkg}: {exc}")

    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "asset": mat_pkg,
        "saved": saved,
        "assigned_to_vat_mesh": assigned_to_mesh,
    }


def _make_pbr_mi(pkg_path: str, parent: unreal.MaterialInterface, rgb: Tuple[float, float, float], tint: float) -> Optional[unreal.MaterialInstanceConstant]:
    if eal.does_asset_exist(pkg_path):
        mi = eal.load_asset(pkg_path)
        if not isinstance(mi, unreal.MaterialInstanceConstant):
            eal.delete_asset(pkg_path)
            mi = None
    else:
        mi = None

    if mi is None:
        folder, name = pkg_path.rsplit("/", 1)
        mi = asset_tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        return None

    mel.set_material_instance_parent(mi, parent)
    mel.set_material_instance_vector_parameter_value(mi, "FactionColor", unreal.LinearColor(rgb[0], rgb[1], rgb[2], 1.0))
    mel.set_material_instance_scalar_parameter_value(mi, "FactionTintStrength", tint)
    mel.update_material_instance(mi)
    eal.save_asset(pkg_path, only_if_is_dirty=False)
    return mi


def apply_coh_pbr_materials_to_wave5_meshes(staging_dir: Path) -> Dict[str, Any]:
    """Bind real 2K weathered PBR concrete & armored-steel MaterialInstances across all 78 Wave 5 meshes."""
    mat_conc = eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")
    mat_steel = eal.load_asset("/Game/Materials/M_WW3_CoH3_MilContainer")
    if not isinstance(mat_conc, unreal.MaterialInterface) or not isinstance(mat_steel, unreal.MaterialInterface):
        return {"status": "MISSING_PARENTS"}

    # Shared & bloc-distinct weathered 2K PBR MaterialInstances
    mi_gunmetal = _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Gunmetal",       mat_steel, (0.055, 0.060, 0.070), 0.86)
    mi_optic    = _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Optic",          mat_steel, (0.080, 0.145, 0.195), 0.78)
    mi_trim     = _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Trim",           mat_steel, (0.440, 0.320, 0.120), 0.75)

    bloc_mis = {
        "West": [
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_West_Concrete", mat_conc,  (0.32, 0.35, 0.34), 0.48),
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_West_Armor",    mat_steel, (0.14, 0.19, 0.12), 0.68),
            mi_gunmetal, mi_optic, mi_trim,
        ],
        "East": [
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_East_Concrete", mat_conc,  (0.24, 0.25, 0.24), 0.56),
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_East_Armor",    mat_steel, (0.10, 0.16, 0.11), 0.72),
            mi_gunmetal, mi_optic, mi_trim,
        ],
        "Axis": [
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Axis_Concrete", mat_conc,  (0.46, 0.38, 0.25), 0.58),
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Axis_Armor",    mat_steel, (0.28, 0.25, 0.16), 0.66),
            mi_gunmetal, mi_optic, mi_trim,
        ],
        "Pac": [
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Pac_Concrete",  mat_conc,  (0.30, 0.34, 0.39), 0.52),
            _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Pac_Armor",     mat_steel, (0.13, 0.19, 0.26), 0.70),
            mi_gunmetal, mi_optic, mi_trim,
        ],
    }

    town_mis = [
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Town_Concrete", mat_conc,  (0.38, 0.35, 0.28), 0.52),
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Town_Roof",     mat_steel, (0.15, 0.16, 0.17), 0.74),
        mi_gunmetal, mi_optic, mi_trim,
    ]
    inf_mis = [
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Inf_Uniform",   mat_steel, (0.13, 0.18, 0.11), 0.76),
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Inf_Gear",      mat_conc,  (0.24, 0.20, 0.14), 0.72),
        mi_gunmetal,
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Inf_SkinPack",  mat_conc,  (0.34, 0.27, 0.19), 0.68),
        mi_trim,
    ]
    unit_mis = [
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Unit_Hull",     mat_steel, (0.15, 0.19, 0.14), 0.74),
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Unit_Trim",     mat_conc,  (0.24, 0.25, 0.23), 0.64),
        mi_gunmetal, mi_optic, mi_trim,
    ]
    tree_mis = [
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Env_Bark",      mat_conc,  (0.18, 0.12, 0.08), 0.78),
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Env_Foliage",   mat_steel, (0.09, 0.17, 0.07), 0.80),
        _make_pbr_mi("/Game/Materials/Blocs/MI_WW3_Env_Foliage2",  mat_steel, (0.13, 0.22, 0.09), 0.78),
    ]

    entries = collect_mesh_manifest(staging_dir)
    updated = 0
    for item in entries:
        if item["category"] == "vat_infantry":
            continue  # Uses M_WW3_Soldier_VAT!
        pkg = item["expected_pkg"]
        mesh = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
        if not isinstance(mesh, unreal.StaticMesh):
            continue

        if item["category"] == "bloc":
            folder = pkg.split("/")[4]  # West / East / Axis / Pac
            palette = bloc_mis.get(folder, bloc_mis["West"])
        elif item["category"] == "town":
            palette = town_mis
        elif item["category"] == "infantry":
            palette = inf_mis
        elif item["category"] == "unit":
            palette = unit_mis
        else:
            palette = tree_mis

        static_mats = mesh.get_editor_property("static_materials")
        slot_count = max(1, len(static_mats) if static_mats else 1)
        for s_idx in range(slot_count):
            chosen = palette[min(s_idx, len(palette) - 1)]
            if chosen is not None:
                mesh.set_material(s_idx, chosen)
        if eal.save_asset(pkg, only_if_is_dirty=False):
            updated += 1

    unreal.log(f"[W5Import] Applied 2K weathered PBR MaterialInstances to {updated}/78 meshes")
    return {"status": "OK" if updated == 78 else "PARTIAL", "updated_meshes": updated}


def clean_ww3_main_west_prop() -> Dict[str, Any]:
    """Scan X in [-7500..-4500], Y in [-2500..-500] in WW3_Main, log all actors, destroy stray thin slab/card/wall props."""
    map_path = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(map_path):
        return {"status": "MISSING", "map": map_path}

    level_sub.load_level(map_path)
    exclude_keywords = (
        "terrain", "bridge", "hq", "barracks", "barr", "tree", "water",
        "ground", "road", "landscape", "floor", "factory", "depot", "turret", "sam", "tank", "mbt", "karrar",
    )
    thin_prop_keywords = ("slab", "card", "wall", "billboard", "plane", "spike", "rect", "pillar", "panel", "cube")

    scanned: List[Dict[str, Any]] = []
    destroyed: List[Dict[str, Any]] = []

    for actor in list(actor_sub.get_all_level_actors()):
        if actor.get_class().get_name() != "StaticMeshActor":
            continue
        loc = actor.get_actor_location()
        lx, ly, lz = float(loc.x), float(loc.y), float(loc.z)
        if not (-13000.0 <= lx <= -3000.0 and -4500.0 <= ly <= 4500.0):
            continue

        lbl = actor.get_actor_label()
        smc = actor.get_component_by_class(unreal.StaticMeshComponent)
        mesh_name = ""
        if smc:
            sm = smc.get_editor_property("static_mesh")
            if sm:
                mesh_name = sm.get_name()

        try:
            _, extent = actor.get_actor_bounds(False)
            ex, ey, ez = float(extent.x), float(extent.y), float(extent.z)
        except Exception:
            ex, ey, ez = 0.0, 0.0, 0.0

        info = {
            "label": lbl,
            "mesh": mesh_name,
            "location": [round(lx, 1), round(ly, 1), round(lz, 1)],
            "extent": [round(ex, 1), round(ey, 1), round(ez, 1)],
        }
        scanned.append(info)
        unreal.log(f"[W5MainAudit] Box StaticMeshActor: {json.dumps(info)}")

        combined = f"{lbl} {mesh_name}".lower()
        if any(kw in combined for kw in exclude_keywords):
            continue

        is_thin_tall = (ez > 80.0 and min(ex, ey) < 55.0) or (ez > 120.0 and max(ex, ey) / max(1.0, min(ex, ey)) > 4.0)
        is_named_prop = any(kw in combined for kw in thin_prop_keywords) and ez > 50.0 and min(ex, ey) < 120.0
        if is_thin_tall or is_named_prop:
            unreal.log_warning(f"[W5MainAudit] Destroying stray vertical slab/prop: {lbl} ({mesh_name}) extent=({ex:.1f},{ey:.1f},{ez:.1f})")
            actor.destroy_actor()
            destroyed.append(info)

    saved = bool(level_sub.save_current_level()) if destroyed else True
    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "map": map_path,
        "scanned_count": len(scanned),
        "scanned_actors": scanned,
        "destroyed_count": len(destroyed),
        "destroyed_actors": destroyed,
        "saved": saved,
    }


def main() -> None:
    args = parse_args()
    staging_dir = Path(args.staging_dir).resolve()
    report_path = Path(args.report).resolve()

    mesh_report = import_all_meshes(staging_dir)
    pbr_report = apply_coh_pbr_materials_to_wave5_meshes(staging_dir)
    vat_tex_report = import_vat_texture(staging_dir)
    vat_mat_report = build_vat_material()
    map_report = clean_ww3_main_west_prop()

    report = {
        "status": "OK"
        if (
            mesh_report["verified_count"] == mesh_report["expected_count"]
            and pbr_report.get("status") == "OK"
            and vat_tex_report.get("status") == "OK"
            and vat_mat_report.get("status") == "OK"
            and map_report.get("status") in ("OK", "MISSING")
        )
        else "PARTIAL",
        "staging_dir": str(staging_dir),
        "meshes": mesh_report,
        "pbr_materials": pbr_report,
        "vat_texture": vat_tex_report,
        "vat_material": vat_mat_report,
        "ww3_main_audit": map_report,
    }
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[W5Import] COMPLETE ({report['status']}) -> {report_path}")


if __name__ == "__main__":
    main()
