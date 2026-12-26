#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender (bpy) Path 2 Asset Refinement CLI
=================================================================
Normalizes raw Tripo/Meshy/CAD vehicle, building, and prop meshes into
UE 5.8 Interchange-ready glTF/GLB or FBX assets:
  - Canonical UE orientation: +X forward, +Z up, XY centered, grounded Z = 0
  - Metric scale calibration via --target-length-cm (cm -> Blender meters for glTF / cm for FBX)
  - Mesh hygiene: weld doubles, remove degenerate faces & loose verts, outward normals, UV validation
  - Optional --split-turret: splits <Asset>_Hull and <Asset>_Turret with turret ring pivot
  - Optional --generate-lods: exports true geometric decimated LOD0 / LOD1 / LOD2 meshes
  - Optional --gen-ucx: generates UE convex hull collision mesh UCX_<Asset>_00

Usage:
  blender --background --python Tools/ww3_asset_pipeline/blender_refine_asset.py -- \
      --input raw_tank.glb --output refined_tank.glb \
      --target-length-cm 780 --split-turret --generate-lods --gen-ucx
"""

import argparse
import json
import math
import os
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        else:
            argv = raw[1:]

    parser = argparse.ArgumentParser(
        description="WW3 UE 5.8 headless Blender asset normalizer (scale, normals, pivot, turret split, LODs, UCX)."
    )
    parser.add_argument("--input", required=True, help="Input mesh path (.glb, .gltf, .fbx, .obj).")
    parser.add_argument("--output", required=True, help="Output mesh path (.glb, .gltf, .fbx).")
    parser.add_argument(
        "--target-length-cm",
        type=float,
        default=0.0,
        help="Target forward (+X) length in centimeters (e.g., 780 for MBT, 2100 for Barracks). 0 preserves source scale.",
    )
    parser.add_argument(
        "--rotate-z-deg",
        type=float,
        default=None,
        help="Explicit Z rotation in degrees before +X forward alignment (overrides auto-orient).",
    )
    parser.add_argument(
        "--no-auto-orient",
        action="store_true",
        help="Disable automatic longest-horizontal-axis to +X alignment.",
    )
    parser.add_argument(
        "--split-turret",
        action="store_true",
        help="Split combat vehicle into <Asset>_Hull and <Asset>_Turret with independent turret ring pivot.",
    )
    parser.add_argument(
        "--turret-split-z-ratio",
        type=float,
        default=0.58,
        help="Normalized height ratio (0..1) used to separate upper turret components if unnamed (default: 0.58).",
    )
    parser.add_argument(
        "--generate-lods",
        action="store_true",
        help="Generate geometric decimated LOD1 and LOD2 companion exports alongside LOD0.",
    )
    parser.add_argument(
        "--lod-ratios",
        type=str,
        default="1.0,0.45,0.18",
        help="Comma-separated decimation ratios for LOD0,LOD1,LOD2 (default: 1.0,0.45,0.18).",
    )
    parser.add_argument(
        "--gen-ucx",
        action="store_true",
        help="Generate UE 5.8 convex hull collision mesh UCX_<Asset>_00.",
    )
    parser.add_argument(
        "--weld-distance-m",
        type=float,
        default=0.0005,
        help="Vertex weld threshold in meters (default: 0.0005).",
    )
    parser.add_argument(
        "--smooth-angle-deg",
        type=float,
        default=38.0,
        help="Hard-surface normal auto-smooth crease angle in degrees (default: 38.0).",
    )
    parser.add_argument(
        "--report-json",
        type=str,
        default="",
        help="Optional output path for JSON refinement diagnostics report.",
    )
    return parser.parse_args(argv)


def _require_bpy():
    try:
        import bpy
        import bmesh
        from mathutils import Matrix, Vector
    except ImportError as exc:
        raise RuntimeError(
            "This script must be executed inside Blender: "
            "`blender --background --python blender_refine_asset.py -- --input ... --output ...`"
        ) from exc
    return bpy, bmesh, Matrix, Vector


def _clear_scene(bpy) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0  # 1 Blender unit = 1 meter = 100 cm in UE Interchange


def _import_mesh(bpy, input_path: Path) -> None:
    ext = input_path.suffix.lower()
    path_str = str(input_path)
    if ext in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=path_str)
    elif ext == ".fbx":
        bpy.ops.import_scene.fbx(filepath=path_str, use_custom_normals=True)
    elif ext == ".obj":
        if hasattr(bpy.ops.wm, "obj_import"):
            bpy.ops.wm.obj_import(filepath=path_str)
        else:
            bpy.ops.import_scene.obj(filepath=path_str)
    else:
        raise ValueError(f"Unsupported input format '{ext}'. Expected .glb, .gltf, .fbx, or .obj.")


def _purge_non_meshes(bpy) -> List:
    # Remove cameras, lights, empties, armatures after baking mesh world transforms
    mesh_objs = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError("No MESH objects found in input file.")

    # Bake parent transforms cleanly before unparenting
    bpy.ops.object.select_all(action="DESELECT")
    for obj in mesh_objs:
        world_mat = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = world_mat

    for obj in list(bpy.context.scene.objects):
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)

    return [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]


def _apply_transforms(bpy, objs: List) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)


def _compute_combined_bounds(objs: List, Vector) -> Tuple:
    min_v = Vector((float("inf"), float("inf"), float("inf")))
    max_v = Vector((float("-inf"), float("-inf"), float("-inf")))
    for obj in objs:
        for corner in obj.bound_box:
            wc = obj.matrix_world @ Vector(corner)
            min_v.x = min(min_v.x, wc.x)
            min_v.y = min(min_v.y, wc.y)
            min_v.z = min(min_v.z, wc.z)
            max_v.x = max(max_v.x, wc.x)
            max_v.y = max(max_v.y, wc.y)
            max_v.z = max(max_v.z, wc.z)
    return min_v, max_v


def _clean_mesh_geometry(bpy, bmesh, obj, weld_dist_m: float, smooth_angle_deg: float) -> Dict[str, int]:
    mesh = obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)

    # 1. Remove loose geometry and weld coincident vertices
    if weld_dist_m > 0.0:
        bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=weld_dist_m)
    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6)

    loose_verts = [v for v in bm.verts if len(v.link_faces) == 0]
    if loose_verts:
        bmesh.ops.delete(bm, geom=loose_verts, context="VERTS")

    # 2. Recalculate consistent outward face normals
    if bm.faces:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    # 3. Triangulate high-order ngons (>4 sides) to prevent shading artifacts in UE
    ngons = [f for f in bm.faces if len(f.verts) > 4]
    if ngons:
        bmesh.ops.triangulate(bm, faces=ngons)

    bm.normal_update()
    bm.to_mesh(mesh)
    bm.free()

    # 4. Ensure at least one UV map exists
    if len(mesh.uv_layers) == 0:
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.02)
        bpy.ops.object.mode_set(mode="OBJECT")

    # 5. Apply smooth shading by crease angle (Blender 3.6 & 4.1+ compatible)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    angle_rad = math.radians(smooth_angle_deg)
    if hasattr(bpy.ops.object, "shade_smooth_by_angle"):
        bpy.ops.object.shade_smooth_by_angle(angle=angle_rad)
    else:
        bpy.ops.object.shade_smooth()
        if hasattr(mesh, "use_auto_smooth"):
            mesh.use_auto_smooth = True
            mesh.auto_smooth_angle = angle_rad

    mesh.update()
    tri_count = sum(max(1, len(p.vertices) - 2) for p in mesh.polygons)
    return {"vertices": len(mesh.vertices), "polygons": len(mesh.polygons), "triangles": tri_count}


def _normalize_orientation_scale_pivot(
    bpy,
    objs: List,
    Vector,
    Matrix,
    target_length_cm: float,
    rotate_z_deg: Optional[float],
    auto_orient: bool,
) -> Dict[str, object]:
    _apply_transforms(bpy, objs)
    min_v, max_v = _compute_combined_bounds(objs, Vector)
    dims = max_v - min_v

    # 1. Orient forward axis to +X, up axis to +Z
    applied_rot_z = 0.0
    if rotate_z_deg is not None:
        applied_rot_z = float(rotate_z_deg)
    elif auto_orient and dims.y > dims.x * 1.15:
        # Many glTF/AI assets arrive with +Y or -Y as the vehicle length axis -> rotate -90 deg around Z so length aligns +X
        applied_rot_z = -90.0

    if abs(applied_rot_z) > 1e-4:
        rot_mat = Matrix.Rotation(math.radians(applied_rot_z), 4, "Z")
        for obj in objs:
            obj.matrix_world = rot_mat @ obj.matrix_world
        _apply_transforms(bpy, objs)
        min_v, max_v = _compute_combined_bounds(objs, Vector)
        dims = max_v - min_v

    # 2. Scale uniformly to target metric length (1 Blender unit = 100 cm)
    scale_factor = 1.0
    if target_length_cm > 0.0:
        ref_dim = max(dims.x, 1e-4)
        target_m = target_length_cm / 100.0
        scale_factor = target_m / ref_dim
        scale_mat = Matrix.Scale(scale_factor, 4)
        for obj in objs:
            obj.matrix_world = scale_mat @ obj.matrix_world
        _apply_transforms(bpy, objs)
        min_v, max_v = _compute_combined_bounds(objs, Vector)
        dims = max_v - min_v

    # 3. Ground pivot: center XY at (0, 0), bottom resting on Z = 0.0
    cx = 0.5 * (min_v.x + max_v.x)
    cy = 0.5 * (min_v.y + max_v.y)
    shift = Vector((-cx, -cy, -min_v.z))
    trans_mat = Matrix.Translation(shift)
    for obj in objs:
        obj.matrix_world = trans_mat @ obj.matrix_world
    _apply_transforms(bpy, objs)

    min_v, max_v = _compute_combined_bounds(objs, Vector)
    dims_cm = (max_v - min_v) * 100.0
    return {
        "applied_rot_z_deg": applied_rot_z,
        "scale_factor": scale_factor,
        "bounds_cm": {
            "x_length": round(dims_cm.x, 2),
            "y_width": round(dims_cm.y, 2),
            "z_height": round(dims_cm.z, 2),
            "min_z": round(min_v.z * 100.0, 3),
        },
    }


def _join_objects(bpy, objs: List, name: str):
    if len(objs) == 1:
        objs[0].name = name
        objs[0].data.name = f"{name}_Mesh"
        return objs[0]
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.join()
    joined = bpy.context.view_layer.objects.active
    joined.name = name
    joined.data.name = f"{name}_Mesh"
    return joined


def _split_hull_and_turret(bpy, bmesh, Vector, objs: List, asset_name: str, z_ratio: float) -> Tuple[object, Optional[object]]:
    """Splits named turret sub-meshes or upper connected components into <Asset>_Hull and <Asset>_Turret."""
    turret_keywords = ("turret", "barrel", "cannon", "gun", "mantlet", "cupola", "launcher", "radar")

    named_turret = [o for o in objs if any(k in o.name.lower() for k in turret_keywords)]
    named_hull = [o for o in objs if o not in named_turret]

    if named_turret and named_hull:
        hull_obj = _join_objects(bpy, named_hull, f"{asset_name}_Hull")
        turret_obj = _join_objects(bpy, named_turret, f"{asset_name}_Turret")
    else:
        combined = _join_objects(bpy, objs, f"{asset_name}_Hull")
        min_v, max_v = _compute_combined_bounds([combined], Vector)
        height = max(max_v.z - min_v.z, 1e-4)
        split_z = min_v.z + height * max(0.25, min(0.85, z_ratio))

        # Partition faces by connected island centroid Z (or face centroid Z if monolithic)
        bm = bmesh.new()
        bm.from_mesh(combined.data)
        bm.faces.ensure_lookup_table()

        visited = set()
        turret_face_indices = set()
        for f in bm.faces:
            if f.index in visited:
                continue
            stack = [f]
            island = []
            visited.add(f.index)
            while stack:
                cur = stack.pop()
                island.append(cur)
                for e in cur.edges:
                    for nf in e.link_faces:
                        if nf.index not in visited:
                            visited.add(nf.index)
                            stack.append(nf)
            z_vals = [face.calc_center_median().z for face in island]
            avg_z = sum(z_vals) / max(1, len(z_vals))
            if avg_z >= split_z:
                for face in island:
                    turret_face_indices.add(face.index)

        # Fallback for single welded mesh: select faces strictly above split_z
        if not turret_face_indices or len(turret_face_indices) == len(bm.faces):
            turret_face_indices = {f.index for f in bm.faces if f.calc_center_median().z >= split_z}

        bm.free()

        if not turret_face_indices or len(turret_face_indices) == len(combined.data.polygons):
            return combined, None

        bpy.ops.object.select_all(action="DESELECT")
        combined.select_set(True)
        bpy.context.view_layer.objects.active = combined
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_mode(type="FACE")
        bpy.ops.mesh.select_all(action="DESELECT")
        bpy.ops.object.mode_set(mode="OBJECT")

        for poly in combined.data.polygons:
            poly.select = poly.index in turret_face_indices

        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.separate(type="SELECTED")
        bpy.ops.object.mode_set(mode="OBJECT")

        separated = [o for o in bpy.context.selected_objects if o != combined]
        hull_obj = combined
        turret_obj = _join_objects(bpy, separated, f"{asset_name}_Turret") if separated else None

    # Set turret object origin cleanly at turret ring base center (cx, cy, min_z) while preserving world position
    if turret_obj is not None:
        t_min, t_max = _compute_combined_bounds([turret_obj], Vector)
        ring_pivot = Vector((0.5 * (t_min.x + t_max.x), 0.5 * (t_min.y + t_max.y), t_min.z))
        for v in turret_obj.data.vertices:
            v.co -= ring_pivot
        turret_obj.location = ring_pivot
        turret_obj.data.update()

    return hull_obj, turret_obj


def _create_ucx_convex_hull(bpy, bmesh, Vector, source_objs: List, asset_name: str):
    """Builds a UE 5.8 Interchange-compliant convex hull collision mesh named UCX_<AssetName>_00."""
    bm = bmesh.new()
    for obj in source_objs:
        mat = obj.matrix_world
        for v in obj.data.vertices:
            bm.verts.new(mat @ v.co)
    bm.verts.ensure_lookup_table()
    if len(bm.verts) < 4:
        bm.free()
        return None

    res = bmesh.ops.convex_hull(bm, input=list(bm.verts))
    # Delete interior vertices not part of outer convex hull
    geom_interior = res.get("geom_interior", [])
    if geom_interior:
        bmesh.ops.delete(bm, geom=geom_interior, context="VERTS")
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    ucx_name = f"UCX_{asset_name}_00"
    ucx_mesh = bpy.data.meshes.new(f"{ucx_name}_Mesh")
    bm.to_mesh(ucx_mesh)
    bm.free()

    ucx_obj = bpy.data.objects.new(ucx_name, ucx_mesh)
    bpy.context.collection.objects.link(ucx_obj)

    # Keep collision hull lightweight (< 64 triangles) for Chaos physics
    if len(ucx_mesh.polygons) > 64:
        mod = ucx_obj.modifiers.new(name="UCX_Decimate", type="DECIMATE")
        mod.decimate_type = "COLLAPSE"
        mod.ratio = max(0.15, 48.0 / float(len(ucx_mesh.polygons)))
        bpy.ops.object.select_all(action="DESELECT")
        ucx_obj.select_set(True)
        bpy.context.view_layer.objects.active = ucx_obj
        bpy.ops.object.modifier_apply(modifier=mod.name)

    return ucx_obj


def _export_selection(bpy, output_path: Path, objs: List) -> None:
    output_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]

    ext = output_path.suffix.lower()
    if ext in (".glb", ".gltf"):
        export_fmt = "GLB" if ext == ".glb" else "GLTF_SEPARATE"
        bpy.ops.export_scene.gltf(
            filepath=str(output_path),
            export_format=export_fmt,
            use_selection=True,
            export_yup=True,
            export_apply=True,
            export_normals=True,
            export_tangents=True,
            export_materials="EXPORT",
        )
    elif ext == ".fbx":
        bpy.ops.export_scene.fbx(
            filepath=str(output_path),
            use_selection=True,
            global_scale=1.0,
            apply_unit_scale=True,
            apply_scale_options="FBX_SCALE_ALL",
            axis_forward="X",
            axis_up="Z",
            mesh_smooth_type="FACE",
            use_tspace=True,
            bake_space_transform=True,
        )
    else:
        raise ValueError(f"Unsupported output format '{ext}'. Expected .glb, .gltf, or .fbx.")


def _export_decimated_lods(bpy, base_objs: List, output_path: Path, ratios: List[float]) -> List[Dict[str, object]]:
    lod_reports = []
    for lod_idx, ratio in enumerate(ratios):
        if lod_idx == 0:
            tris = sum(sum(max(1, len(p.vertices) - 2) for p in o.data.polygons) for o in base_objs)
            lod_reports.append({"lod": 0, "ratio": 1.0, "triangles": tris, "path": str(output_path)})
            continue

        clamped_ratio = max(0.05, min(0.95, float(ratio)))
        clones = []
        for src in base_objs:
            clone = src.copy()
            clone.data = src.data.copy()
            clone.name = f"{src.name}_LOD{lod_idx}"
            bpy.context.collection.objects.link(clone)

            mod = clone.modifiers.new(name=f"LOD{lod_idx}_Decimate", type="DECIMATE")
            mod.decimate_type = "COLLAPSE"
            mod.ratio = clamped_ratio
            mod.use_collapse_triangulate = True

            bpy.ops.object.select_all(action="DESELECT")
            clone.select_set(True)
            bpy.context.view_layer.objects.active = clone
            bpy.ops.object.modifier_apply(modifier=mod.name)
            clones.append(clone)

        lod_path = output_path.with_name(f"{output_path.stem}_LOD{lod_idx}{output_path.suffix}")
        _export_selection(bpy, lod_path, clones)
        tris = sum(sum(max(1, len(p.vertices) - 2) for p in o.data.polygons) for o in clones)
        lod_reports.append({"lod": lod_idx, "ratio": clamped_ratio, "triangles": tris, "path": str(lod_path)})

        for clone in clones:
            mesh_data = clone.data
            bpy.data.objects.remove(clone, do_unlink=True)
            bpy.data.meshes.remove(mesh_data, do_unlink=True)

    return lod_reports


def main() -> int:
    args = parse_args()
    input_path = Path(args.input).resolve()
    output_path = Path(args.output).resolve()
    asset_name = output_path.stem

    if not input_path.exists():
        print(f"[WW3 Blender Refine] ERROR: Input file not found: {input_path}", file=sys.stderr)
        return 1

    bpy, bmesh, Matrix, Vector = _require_bpy()
    _clear_scene(bpy)
    _import_mesh(bpy, input_path)
    mesh_objs = _purge_non_meshes(bpy)

    # Clean every imported sub-mesh first
    for obj in mesh_objs:
        _clean_mesh_geometry(bpy, bmesh, obj, args.weld_distance_m, args.smooth_angle_deg)

    # Normalize orientation (+X forward, +Z up), metric cm scale, and grounded pivot
    norm_stats = _normalize_orientation_scale_pivot(
        bpy,
        mesh_objs,
        Vector,
        Matrix,
        target_length_cm=args.target_length_cm,
        rotate_z_deg=args.rotate_z_deg,
        auto_orient=not args.no_auto_orient,
    )

    # Split Hull / Turret or join into canonical single asset
    render_objs: List = []
    turret_split_ok = False
    if args.split_turret:
        hull_obj, turret_obj = _split_hull_and_turret(bpy, bmesh, Vector, mesh_objs, asset_name, args.turret_split_z_ratio)
        render_objs.append(hull_obj)
        if turret_obj is not None:
            render_objs.append(turret_obj)
            turret_split_ok = True
    else:
        render_objs.append(_join_objects(bpy, mesh_objs, asset_name))

    # Re-verify normals & stats on final render meshes
    mesh_stats = {}
    for obj in render_objs:
        mesh_stats[obj.name] = _clean_mesh_geometry(bpy, bmesh, obj, 0.0, args.smooth_angle_deg)

    export_objs = list(render_objs)
    ucx_info = None
    if args.gen_ucx:
        ucx_obj = _create_ucx_convex_hull(bpy, bmesh, Vector, render_objs, asset_name)
        if ucx_obj is not None:
            export_objs.append(ucx_obj)
            ucx_info = {
                "name": ucx_obj.name,
                "vertices": len(ucx_obj.data.vertices),
                "polygons": len(ucx_obj.data.polygons),
            }

    # Export primary LOD0 (+ optional UCX collision)
    _export_selection(bpy, output_path, export_objs)

    # Optionally export geometric LOD1/LOD2 companions
    lod_reports = []
    if args.generate_lods:
        ratios = [float(x.strip()) for x in args.lod_ratios.split(",") if x.strip()]
        if not ratios:
            ratios = [1.0, 0.45, 0.18]
        lod_reports = _export_decimated_lods(bpy, render_objs, output_path, ratios)

    report = {
        "status": "OK",
        "input": str(input_path),
        "output": str(output_path),
        "asset_name": asset_name,
        "orientation": "+X_forward_+Z_up",
        "normalization": norm_stats,
        "turret_split_requested": bool(args.split_turret),
        "turret_split_succeeded": turret_split_ok,
        "meshes": mesh_stats,
        "ucx_collision": ucx_info,
        "lods": lod_reports,
    }

    if args.report_json:
        rep_path = Path(args.report_json)
        rep_path.parent.mkdir(parents=True, exist_ok=True)
        rep_path.write_text(json.dumps(report, indent=2), encoding="utf-8")

    print(f"[WW3 Blender Refine] COMPLETE: {json.dumps(report)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
