#!/usr/bin/env python3
r"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Turret-Splitting Pipeline (`W3-004`)
===========================================================================
Splits raw combat vehicle `.glb` models into separate clean/watertight
`<name>_hull.glb` and `<name>_turret.glb` meshes with normalized `+X` forward,
`+Z` up orientation, grounded hull origin `(0, 0, 0)`, turret pivot translated
to turret ring `(TurretCenterX, TurretCenterY, SplitZ)`, and a sidecar
`turret_manifest.json` containing `turret_ring_offset_cm` for Unreal `TurretPivot`.

Usage:
  blender --background --python Tools/ww3_asset_pipeline/blender_split_turrets.py -- \
      --input-dir C:\WW3_Build\_Staging\Converted\Models \
      --output-dir C:\WW3_Build\_Staging\Converted\Turrets \
      --models m_abrams,m_t90,m_t72,m_leo2,m_kf51,m_merkava,m_oplot,m_t62,m_msta
"""

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple


DEFAULT_INPUT_DIR = r"C:\WW3_Build\_Staging\Converted\Models"
DEFAULT_OUTPUT_DIR = r"C:\WW3_Build\_Staging\Converted\Turrets"
DEFAULT_MODELS = (
    "m_abrams,m_t90,m_t72,m_leo2,m_kf51,m_merkava,m_oplot,m_t62,m_msta"
)

DEFAULT_SPLIT_RATIOS: Dict[str, float] = {
    "m_msta": 0.48,
    "m_t90": 0.54,
    "m_t72": 0.54,
    "m_abrams": 0.54,
    "m_leo2": 0.52,
    "m_kf51": 0.52,
    "m_merkava": 0.52,
    "m_oplot": 0.52,
    "m_t62": 0.52,
}

TURRET_NODE_KEYWORDS = (
    "turret",
    "barrel",
    "cannon",
    "gun",
    "mantlet",
    "cupola",
    "launcher",
)


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]

    parser = argparse.ArgumentParser(
        description="Split vehicle GLBs into <name>_hull.glb + <name>_turret.glb for UE 5.8."
    )
    parser.add_argument(
        "--input-dir",
        default=DEFAULT_INPUT_DIR,
        help=f"Directory containing source vehicle .glb files (default: {DEFAULT_INPUT_DIR}).",
    )
    parser.add_argument(
        "--output-dir",
        default=DEFAULT_OUTPUT_DIR,
        help=f"Directory for *_hull.glb, *_turret.glb, and turret_manifest.json (default: {DEFAULT_OUTPUT_DIR}).",
    )
    parser.add_argument(
        "--models",
        default=DEFAULT_MODELS,
        help="Comma-separated list of model stems to process.",
    )
    parser.add_argument(
        "--target-length-cm",
        type=float,
        default=780.0,
        help="Normalized +X forward length in cm (0 preserves source scale; default: 780.0).",
    )
    parser.add_argument(
        "--default-split-ratio",
        type=float,
        default=0.52,
        help="Fallback SplitZ ratio in [0..1] for unlisted models (default: 0.52).",
    )
    parser.add_argument(
        "--split-ratios",
        default="",
        help="Optional per-model overrides, e.g. 'm_msta=0.48,m_t90=0.54'.",
    )
    parser.add_argument(
        "--smooth-angle-deg",
        type=float,
        default=38.0,
        help="Smooth shading crease angle in degrees (default: 38.0).",
    )
    parser.add_argument(
        "--no-cap-cut",
        action="store_true",
        help="Disable capping open cut-plane loops on Z = SplitZ.",
    )
    return parser.parse_args(argv)


def _require_bpy():
    try:
        import bpy
        import bmesh
        from mathutils import Matrix, Vector
    except ImportError as exc:
        raise RuntimeError(
            "Must run inside Blender 5.3+: "
            "blender --background --python blender_split_turrets.py -- ..."
        ) from exc
    return bpy, bmesh, Matrix, Vector


def _parse_ratio_overrides(spec: str) -> Dict[str, float]:
    out = dict(DEFAULT_SPLIT_RATIOS)
    for item in spec.split(","):
        item = item.strip()
        if not item or "=" not in item:
            continue
        k, v = item.split("=", 1)
        out[k.strip()] = max(0.20, min(0.85, float(v.strip())))
    return out


def _clear_scene(bpy) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0


def _resolve_glb(input_dir: Path, model_name: str) -> Optional[Path]:
    direct = input_dir / f"{model_name}.glb"
    if direct.is_file():
        return direct
    for alt in (input_dir.parent / "Models_Baked", input_dir.parent / "Models"):
        cand = alt / f"{model_name}.glb"
        if cand.is_file():
            return cand
    return None


def _bake_and_collect_meshes(bpy) -> List:
    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError("No MESH objects found in imported GLB.")

    for obj in mesh_objs:
        world_mat = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = world_mat

    for obj in list(bpy.context.scene.objects):
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.ops.object.select_all(action="DESELECT")
    for obj in mesh_objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    return mesh_objs


def _combined_vertex_bounds(objs: List, Vector) -> Tuple:
    min_v = Vector((float("inf"), float("inf"), float("inf")))
    max_v = Vector((float("-inf"), float("-inf"), float("-inf")))
    for obj in objs:
        mat = obj.matrix_world
        for v in obj.data.vertices:
            p = mat @ v.co
            min_v.x = min(min_v.x, p.x)
            min_v.y = min(min_v.y, p.y)
            min_v.z = min(min_v.z, p.z)
            max_v.x = max(max_v.x, p.x)
            max_v.y = max(max_v.y, p.y)
            max_v.z = max(max_v.z, p.z)
    return min_v, max_v


def _detect_forward_rot_z(objs: List, Vector) -> float:
    """Finds Z rotation (0, +90, -90, 180 deg) placing the narrow gun-barrel tip at +X."""
    min_v, max_v = _combined_vertex_bounds(objs, Vector)
    dims = max_v - min_v
    pts = [obj.matrix_world @ v.co for obj in objs for v in obj.data.vertices]
    if not pts:
        return 0.0

    use_y = dims.y > dims.x * 1.15
    long_min, long_max, long_dim = (
        (min_v.y, max_v.y, dims.y) if use_y else (min_v.x, max_v.x, dims.x)
    )
    band = max(long_dim * 0.12, 1e-4)

    def _perp_span(subset: List) -> float:
        if not subset:
            return float("inf")
        vals = [p.x if use_y else p.y for p in subset]
        return max(vals) - min(vals)

    if use_y:
        lo = [p for p in pts if p.y <= long_min + band]
        hi = [p for p in pts if p.y >= long_max - band]
        # +90 deg Z maps -Y -> +X; -90 deg Z maps +Y -> +X
        return 90.0 if _perp_span(lo) <= _perp_span(hi) else -90.0

    lo = [p for p in pts if p.x <= long_min + band]
    hi = [p for p in pts if p.x >= long_max - band]
    return 180.0 if _perp_span(lo) < _perp_span(hi) else 0.0


def _apply_matrix_to_objs(bpy, objs: List, mat) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objs:
        obj.matrix_world = mat @ obj.matrix_world
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)


def _normalize_objs(bpy, objs: List, Matrix, Vector, target_length_cm: float) -> float:
    rot_z = _detect_forward_rot_z(objs, Vector)
    if abs(rot_z) > 1e-3:
        _apply_matrix_to_objs(bpy, objs, Matrix.Rotation(math.radians(rot_z), 4, "Z"))

    min_v, max_v = _combined_vertex_bounds(objs, Vector)
    dims = max_v - min_v
    scale_factor = 1.0
    if target_length_cm > 0.0:
        scale_factor = (target_length_cm / 100.0) / max(dims.x, 1e-4)
        _apply_matrix_to_objs(bpy, objs, Matrix.Scale(scale_factor, 4))
        min_v, max_v = _combined_vertex_bounds(objs, Vector)

    cx = 0.5 * (min_v.x + max_v.x)
    cy = 0.5 * (min_v.y + max_v.y)
    _apply_matrix_to_objs(bpy, objs, Matrix.Translation(Vector((-cx, -cy, -min_v.z))))
    return rot_z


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


def _compute_split_z(verts_z: List[float], ratio: float) -> Tuple[float, float, float]:
    zs = sorted(verts_z)
    min_z, max_z = zs[0], zs[-1]
    p96 = zs[min(len(zs) - 1, int(len(zs) * 0.96))]
    # Guard against tall whip antennas inflating MaxZ above the turret roof
    eff_max_z = min(max_z, p96 * 1.12) if max_z > p96 * 1.25 else max_z
    split_z = min_z + max(eff_max_z - min_z, 1e-4) * ratio
    return split_z, min_z, max_z


def _clean_and_cap_bmesh(bmesh, bm, split_z: float, cap_cut: bool) -> None:
    if cap_cut:
        cut_edges = [
            e
            for e in bm.edges
            if e.is_boundary
            and abs(e.verts[0].co.z - split_z) < 1e-3
            and abs(e.verts[1].co.z - split_z) < 1e-3
        ]
        if cut_edges:
            try:
                bmesh.ops.triangle_fill(bm, edges=cut_edges, use_beauty=True)
            except Exception:
                pass

    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6)
    loose = [v for v in bm.verts if not v.link_faces]
    if loose:
        bmesh.ops.delete(bm, geom=loose, context="VERTS")
    non_tris = [f for f in bm.faces if len(f.verts) > 3]
    if non_tris:
        bmesh.ops.triangulate(bm, faces=non_tris)
    if bm.faces:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.normal_update()


def _split_by_plane(bpy, bmesh, combined, model_name: str, split_z: float, cap_cut: bool):
    bm_full = bmesh.new()
    bm_full.from_mesh(combined.data)
    bmesh.ops.bisect_plane(
        bm_full,
        geom=bm_full.verts[:] + bm_full.edges[:] + bm_full.faces[:],
        plane_co=(0.0, 0.0, split_z),
        plane_no=(0.0, 0.0, 1.0),
    )
    bm_full.to_mesh(combined.data)
    bm_full.free()
    combined.data.update()

    hull_obj = combined
    hull_obj.name = f"{model_name}_hull"
    hull_obj.data.name = f"{model_name}_hull_Mesh"

    turret_obj = combined.copy()
    turret_obj.data = combined.data.copy()
    turret_obj.name = f"{model_name}_turret"
    turret_obj.data.name = f"{model_name}_turret_Mesh"
    bpy.context.collection.objects.link(turret_obj)

    bm_h = bmesh.new()
    bm_h.from_mesh(hull_obj.data)
    del_h = [f for f in bm_h.faces if f.calc_center_median().z >= split_z]
    if del_h:
        bmesh.ops.delete(bm_h, geom=del_h, context="FACES")
    _clean_and_cap_bmesh(bmesh, bm_h, split_z, cap_cut)
    bm_h.to_mesh(hull_obj.data)
    bm_h.free()
    hull_obj.data.validate(clean_customdata=False)
    hull_obj.data.update()

    bm_t = bmesh.new()
    bm_t.from_mesh(turret_obj.data)
    del_t = [f for f in bm_t.faces if f.calc_center_median().z < split_z]
    if del_t:
        bmesh.ops.delete(bm_t, geom=del_t, context="FACES")
    _clean_and_cap_bmesh(bmesh, bm_t, split_z, cap_cut)
    bm_t.to_mesh(turret_obj.data)
    bm_t.free()
    turret_obj.data.validate(clean_customdata=False)
    turret_obj.data.update()

    return hull_obj, turret_obj


def _estimate_turret_ring_xy(hull_obj, turret_obj, split_z: float) -> Tuple[float, float]:
    """Finds turret-ring (X, Y) center near SplitZ while excluding the protruding barrel."""
    t_verts = [v.co for v in turret_obj.data.vertices]
    if not t_verts:
        return 0.0, 0.0

    h_ys = [v.co.y for v in hull_obj.data.vertices]
    hull_w = (max(h_ys) - min(h_ys)) if h_ys else 3.0
    t_max_z = max(v.z for v in t_verts)
    band_hi = split_z + max(0.18, (t_max_z - split_z) * 0.35)

    ring_band = [v for v in t_verts if split_z - 0.03 <= v.z <= band_hi]
    if not ring_band:
        ring_band = t_verts

    min_y_abs = max(0.22, hull_w * 0.08)
    wide = [v for v in ring_band if abs(v.y) > min_y_abs]
    sample = wide if len(wide) >= 12 else ring_band

    xs = sorted(v.x for v in sample)
    ys = sorted(v.y for v in sample)
    lo_i = int(len(xs) * 0.05)
    hi_i = max(lo_i, int(len(xs) * 0.95) - 1)
    cx = 0.5 * (xs[lo_i] + xs[hi_i])
    cy = 0.5 * (ys[lo_i] + ys[hi_i])
    return cx, cy


def _translate_vertices(obj, offset) -> None:
    for v in obj.data.vertices:
        v.co += offset
    obj.location = (0.0, 0.0, 0.0)
    obj.data.update()


def _finalize_mesh_uv_and_normals(bpy, obj, smooth_angle_deg: float) -> None:
    mesh = obj.data
    if len(mesh.uv_layers) == 0 and len(mesh.polygons) > 0:
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(angle_limit=math.radians(66.0), island_margin=0.02)
        bpy.ops.object.mode_set(mode="OBJECT")

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    angle_rad = math.radians(smooth_angle_deg)
    if hasattr(bpy.ops.object, "shade_smooth_by_angle"):
        bpy.ops.object.shade_smooth_by_angle(angle=angle_rad)
    else:
        bpy.ops.object.shade_smooth()
    mesh.update()


def _export_glb(bpy, obj, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    # Remove UV Mapping nodes & force standard PNG/JPEG encoding so UE 5.8 Interchange never rejects extensionsRequired
    for mat in getattr(bpy.data, "materials", []):
        if mat and mat.use_nodes and mat.node_tree:
            for node in list(mat.node_tree.nodes):
                if node.type == "MAPPING":
                    mat.node_tree.nodes.remove(node)
    # Re-encode any packed WebP images into fresh in-memory PNG datablocks so Blender never emits EXT_texture_webp
    for img in list(getattr(bpy.data, "images", [])):
        try:
            if img.size[0] > 0 and img.size[1] > 0 and (img.file_format == "WEBP" or ".webp" in (img.filepath or "").lower() or img.packed_file is not None):
                w, h = img.size[0], img.size[1]
                px = list(img.pixels)
                img.unpack(method="REMOVE") if img.packed_file else None
                img.filepath = ""
                img.file_format = "PNG"
                if img.size[0] == 0:
                    img.scale(w, h)
                img.pixels.foreach_set(px)
                img.pack()
        except Exception:
            pass
    bpy.ops.export_scene.gltf(
        filepath=str(out_path),
        export_format="GLB",
        use_selection=True,
        export_yup=True,
        export_apply=True,
        export_normals=True,
        export_tangents=True,
        export_materials="EXPORT",
        export_image_format="AUTO",
    )


def _bounds_cm(obj, Vector) -> Dict[str, List[float]]:
    if not obj.data.vertices:
        return {"min": [0.0, 0.0, 0.0], "max": [0.0, 0.0, 0.0], "size": [0.0, 0.0, 0.0]}
    xs = [v.co.x for v in obj.data.vertices]
    ys = [v.co.y for v in obj.data.vertices]
    zs = [v.co.z for v in obj.data.vertices]
    mn = [round(min(xs) * 100.0, 2), round(min(ys) * 100.0, 2), round(min(zs) * 100.0, 2)]
    mx = [round(max(xs) * 100.0, 2), round(max(ys) * 100.0, 2), round(max(zs) * 100.0, 2)]
    sz = [round(mx[i] - mn[i], 2) for i in range(3)]
    return {"min": mn, "max": mx, "size": sz}


def process_model(
    bpy,
    bmesh,
    Matrix,
    Vector,
    model_name: str,
    glb_path: Path,
    output_dir: Path,
    split_ratio: float,
    target_length_cm: float,
    smooth_angle_deg: float,
    cap_cut: bool,
) -> Dict[str, object]:
    _clear_scene(bpy)
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    mesh_objs = _bake_and_collect_meshes(bpy)

    named_turret = [
        o for o in mesh_objs if any(kw in o.name.lower() for kw in TURRET_NODE_KEYWORDS)
    ]
    named_hull = [o for o in mesh_objs if o not in named_turret]

    rot_z = _normalize_objs(bpy, mesh_objs, Matrix, Vector, target_length_cm)

    if named_turret and named_hull:
        split_method = "named_nodes"
        hull_obj = _join_objects(bpy, named_hull, f"{model_name}_hull")
        turret_obj = _join_objects(bpy, named_turret, f"{model_name}_turret")
        t_min, t_max = _combined_vertex_bounds([turret_obj], Vector)
        h_min, h_max = _combined_vertex_bounds([hull_obj], Vector)
        split_z = max(t_min.z, h_max.z * 0.95)
        min_z = min(h_min.z, t_min.z)
        max_z = max(h_max.z, t_max.z)
    else:
        split_method = "plane_bisect"
        combined = _join_objects(bpy, mesh_objs, model_name)
        verts_z = [v.co.z for v in combined.data.vertices]
        split_z, min_z, max_z = _compute_split_z(verts_z, split_ratio)
        hull_obj, turret_obj = _split_by_plane(
            bpy, bmesh, combined, model_name, split_z, cap_cut
        )

    h_min, h_max = _combined_vertex_bounds([hull_obj], Vector)
    hull_cx = 0.5 * (h_min.x + h_max.x)
    hull_cy = 0.5 * (h_min.y + h_max.y)
    hull_min_z = h_min.z

    ring_x, ring_y = _estimate_turret_ring_xy(hull_obj, turret_obj, split_z)

    # Hull origin -> hull ground center (0, 0, 0)
    _translate_vertices(hull_obj, Vector((-hull_cx, -hull_cy, -hull_min_z)))
    # Turret origin -> turret ring center (TurretCenterX, TurretCenterY, SplitZ)
    _translate_vertices(turret_obj, Vector((-ring_x, -ring_y, -split_z)))

    _finalize_mesh_uv_and_normals(bpy, hull_obj, smooth_angle_deg)
    _finalize_mesh_uv_and_normals(bpy, turret_obj, smooth_angle_deg)

    hull_out = output_dir / f"{model_name}_hull.glb"
    turret_out = output_dir / f"{model_name}_turret.glb"
    _export_glb(bpy, hull_obj, hull_out)
    _export_glb(bpy, turret_obj, turret_out)

    ring_offset_cm = [
        round((ring_x - hull_cx) * 100.0, 2),
        round((ring_y - hull_cy) * 100.0, 2),
        round((split_z - hull_min_z) * 100.0, 2),
    ]

    return {
        "model": model_name,
        "source_glb": str(glb_path),
        "hull_glb": str(hull_out),
        "turret_glb": str(turret_out),
        "split_method": split_method,
        "applied_rot_z_deg": rot_z,
        "split_ratio": round(split_ratio, 3),
        "split_z_cm": round(split_z * 100.0, 2),
        "source_z_range_cm": [round(min_z * 100.0, 2), round(max_z * 100.0, 2)],
        "turret_ring_offset_cm": ring_offset_cm,
        "hull_faces": len(hull_obj.data.polygons),
        "turret_faces": len(turret_obj.data.polygons),
        "hull_bounds_cm": _bounds_cm(hull_obj, Vector),
        "turret_bounds_cm": _bounds_cm(turret_obj, Vector),
        "materials": [m.name for m in hull_obj.data.materials if m],
    }


def main() -> int:
    args = parse_args()
    bpy, bmesh, Matrix, Vector = _require_bpy()

    input_dir = Path(args.input_dir)
    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    ratios = _parse_ratio_overrides(args.split_ratios)
    models = [m.strip() for m in args.models.split(",") if m.strip()]

    manifest: Dict[str, object] = {
        "input_dir": str(input_dir),
        "output_dir": str(output_dir),
        "target_length_cm": args.target_length_cm,
        "coordinate_system": "UE5_+X_forward_+Z_up_cm",
        "models": {},
        "missing": [],
        "errors": [],
    }

    for name in models:
        glb_path = _resolve_glb(input_dir, name)
        if glb_path is None:
            print(f"[WW3 SplitTurrets] WARN: Missing {name}.glb in {input_dir}", file=sys.stderr)
            manifest["missing"].append(name)
            continue

        ratio = ratios.get(name, args.default_split_ratio)
        try:
            entry = process_model(
                bpy=bpy,
                bmesh=bmesh,
                Matrix=Matrix,
                Vector=Vector,
                model_name=name,
                glb_path=glb_path,
                output_dir=output_dir,
                split_ratio=ratio,
                target_length_cm=args.target_length_cm,
                smooth_angle_deg=args.smooth_angle_deg,
                cap_cut=not args.no_cap_cut,
            )
            manifest["models"][name] = entry
            print(
                f"[WW3 SplitTurrets] OK {name}: hull={entry['hull_faces']}f "
                f"turret={entry['turret_faces']}f offset_cm={entry['turret_ring_offset_cm']}"
            )
        except Exception as exc:
            print(f"[WW3 SplitTurrets] ERROR {name}: {exc}", file=sys.stderr)
            manifest["errors"].append({"model": name, "error": str(exc)})

    manifest_path = output_dir / "turret_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[WW3 SplitTurrets] Manifest written -> {manifest_path}")
    return 1 if manifest["errors"] else 0


if __name__ == "__main__":
    sys.exit(main())
