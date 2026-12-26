#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 2 Blender Multi-Slot Soldier Face / Gear / Rifle Splitter
===============================================================================
Upgrades articulated soldier GLBs (`sol_{w,e,m}_{idle,crouch,run0..run5}.glb`)
from 2 material slots into 4 surgical PBR material slots:
  0: Mat_Uniform   (trousers, sleeves, combat blouse)
  1: Mat_HumanSkin (head/face zone 81%..91% forward/sides + weapon grip hands)
  2: Mat_TacGear   (helmet crown >91%, plate carrier & backpack 55%..78% torso core, boots <11%)
  3: Mat_Gunmetal  (assault rifle / extended barrel cluster)

Exports upgraded multi-slot GLBs into:
  C:\\WW3_Build\\_Staging\\Converted\\Cycle2_Soldiers\\<stem>.glb

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\blender_split_soldier_faces.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


DEFAULT_SRC_DIR = Path(r"C:\WW3_Build\_Staging\Converted\ArticulatedSoldiers")
DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle2_Soldiers")


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Split soldier GLBs into 4 surgical PBR material slots.")
    parser.add_argument("--src-dir", default=str(DEFAULT_SRC_DIR), help="Source directory containing sol_*.glb.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for upgraded GLBs.")
    return parser.parse_args(argv)


def _require_bpy():
    import bpy
    import bmesh
    from mathutils import Vector
    return bpy, bmesh, Vector


def _clear_scene(bpy) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "METERS"
    scene.unit_settings.scale_length = 1.0


def _create_pbr_mat(
    bpy,
    name: str,
    rgba: Tuple[float, float, float, float],
    metallic: float,
    roughness: float,
):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next((n for n in nt.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf is None:
        nt.nodes.clear()
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        out = nt.nodes.new("ShaderNodeOutputMaterial")
        nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    bsdf.inputs["Base Color"].default_value = rgba
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    return mat


def _faction_uniform_rgba(stem: str) -> Tuple[float, float, float, float]:
    s = stem.lower()
    if s.startswith("sol_e"):
        return (0.20, 0.27, 0.17, 1.0)  # Eastern EMR olive-moss
    if s.startswith("sol_m"):
        return (0.45, 0.40, 0.28, 1.0)  # Axis/ME arid khaki-olive
    return (0.31, 0.34, 0.24, 1.0)      # West NATO MultiCam olive-tan


def _build_four_slots(bpy, stem: str) -> List:
    return [
        _create_pbr_mat(bpy, "Mat_Uniform",   _faction_uniform_rgba(stem), 0.02, 0.80),  # 0
        _create_pbr_mat(bpy, "Mat_HumanSkin", (0.64, 0.48, 0.39, 1.0),     0.00, 0.58),  # 1
        _create_pbr_mat(bpy, "Mat_TacGear",   (0.15, 0.16, 0.12, 1.0),     0.08, 0.72),  # 2
        _create_pbr_mat(bpy, "Mat_Gunmetal",  (0.09, 0.10, 0.11, 1.0),     0.85, 0.36),  # 3
    ]


def _import_and_join_meshes(bpy, glb_path: Path):
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not meshes:
        raise RuntimeError(f"No MESH object found in {glb_path}")

    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        wm = o.matrix_world.copy()
        o.parent = None
        o.matrix_world = wm
        o.select_set(True)
    for o in list(bpy.context.scene.objects):
        if o.type != "MESH":
            bpy.data.objects.remove(o, do_unlink=True)

    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = glb_path.stem
    obj.data.name = f"{glb_path.stem}_Mesh"
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    return obj


def _detect_helmet_shell_polys(bmesh, mesh, z_min: float, h: float) -> set:
    """Identify disconnected helmet/goggle shell polygon components at the top of the head."""
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.faces.ensure_lookup_table()
    visited = set()
    helmet_polys = set()
    for f in bm.faces:
        if f.index in visited:
            continue
        stack = [f]
        visited.add(f.index)
        comp = []
        while stack:
            cur = stack.pop()
            comp.append(cur)
            for e in cur.edges:
                for nf in e.link_faces:
                    if nf.index not in visited:
                        visited.add(nf.index)
                        stack.append(nf)
        zs = [v.co.z for cf in comp for v in cf.verts]
        if zs and (max(zs) - z_min) / h > 0.965 and (max(zs) - min(zs)) < 0.26 and len(comp) < 220:
            for cf in comp:
                helmet_polys.add(cf.index)
    bm.free()
    return helmet_polys


def split_soldier_mesh(bpy, bmesh, glb_path: Path, out_path: Path) -> Dict[str, object]:
    _clear_scene(bpy)
    obj = _import_and_join_meshes(bpy, glb_path)
    mesh = obj.data

    zs = [v.co.z for v in mesh.vertices]
    z_min = min(zs)
    z_max = max(zs)
    h = z_max - z_min
    if h < 0.25:
        raise RuntimeError(f"Degenerate soldier height ({h:.3f}m) in {glb_path}")

    # Capture original rifle polygons BEFORE clearing materials (clearing resets material_index to 0)
    orig_rifle_polys = {p.index for p in mesh.polygons if p.material_index != 0}
    helmet_shell_polys = _detect_helmet_shell_polys(bmesh, mesh, z_min, h)

    # Head center (hx, hy) from mid-head slice 88%..93% (robust across idle, crouch, run0..5)
    head_pts = [v.co for v in mesh.vertices if 0.88 <= (v.co.z - z_min) / h <= 0.93]
    if not head_pts:
        head_pts = [v.co for v in mesh.vertices if (v.co.z - z_min) / h >= 0.86]
    hx = sum(p.x for p in head_pts) / len(head_pts)
    hy = sum(p.y for p in head_pts) / len(head_pts)

    # Waist / lower-torso spine anchor (50%..60% height, excluding forward rifle)
    waist_pts = [v.co for v in mesh.vertices if 0.50 <= (v.co.z - z_min) / h <= 0.60]
    if waist_pts:
        wx_mid = sum(p.x for p in waist_pts) / len(waist_pts)
        wy_mid = sum(p.y for p in waist_pts) / len(waist_pts)
    else:
        wx_mid, wy_mid = hx, hy

    # Rifle bounding envelope for weapon & hand-grip detection (-Y is forward in ArticulatedSoldiers)
    if orig_rifle_polys:
        r_verts = {vi for pi in orig_rifle_polys for vi in mesh.polygons[pi].vertices}
        r_pts = [mesh.vertices[vi].co for vi in r_verts]
        rx_min = min(p.x for p in r_pts)
        rx_max = max(p.x for p in r_pts)
        ry_min = min(p.y for p in r_pts)
        ry_max = max(p.y for p in r_pts)
        rz_min = min(p.z for p in r_pts)
        rz_max = max(p.z for p in r_pts)
        rx_mid = 0.5 * (rx_min + rx_max)
    else:
        rx_min, rx_max, rx_mid = hx - 0.12, hx + 0.05, hx - 0.04
        ry_min, ry_max = hy - 0.78, hy + 0.05
        rz_min, rz_max = z_min + 0.58 * h, z_min + 0.78 * h

    # Replace material slots with exact 4-slot layout
    mesh.materials.clear()
    for mat in _build_four_slots(bpy, glb_path.stem):
        mesh.materials.append(mat)

    counts = {0: 0, 1: 0, 2: 0, 3: 0}
    for poly in mesh.polygons:
        c = poly.center
        zn = (c.z - z_min) / h

        # Interpolate leaning spine centerline between waist (0.52) and head (0.90)
        t_spine = max(0.0, min(1.0, (zn - 0.52) / 0.38))
        spine_x = wx_mid + t_spine * (hx - wx_mid)
        spine_y = wy_mid + t_spine * (hy - wy_mid)

        # 3: Mat_Gunmetal (explicit rifle polys OR forward-protruding rifle barrel cluster)
        is_barrel_protrusion = (
            (c.y < min(hy, wy_mid) - 0.55)
            and (abs(c.x - rx_mid) < 0.08)
            and (rz_min - 0.05 <= c.z <= rz_max + 0.05)
        )
        if poly.index in orig_rifle_polys or is_barrel_protrusion:
            poly.material_index = 3
            counts[3] += 1
            continue

        # 2: Mat_TacGear — explicit helmet/goggle shell, upper crown (>94.5%), and boots (<11%)
        if poly.index in helmet_shell_polys or zn > 0.945 or zn < 0.11:
            poly.material_index = 2
            counts[2] += 1
            continue

        # 1: Mat_HumanSkin — head/face zone (83.5%..94.5% facing forward/sides, tight neck radius below 85.5%)
        head_r = math.hypot(c.x - hx, c.y - hy)
        max_r = 0.080 if zn < 0.855 else 0.118
        is_face_head = (0.835 <= zn <= 0.945) and (head_r < max_r) and (c.y < hy + 0.035)

        # 1: Mat_HumanSkin — hands gripping weapon around receiver/handguard (forward of torso)
        is_grip_hand = (
            (ry_min + 0.16 <= c.y <= ry_max - 0.23)
            and (c.y < spine_y - 0.13)
            and (rx_min - 0.060 <= c.x <= rx_max + 0.060)
            and (rz_min - 0.045 <= c.z <= rz_max + 0.045)
        )

        if is_face_head or is_grip_hand:
            poly.material_index = 1
            counts[1] += 1
            continue

        # 2: Mat_TacGear — chest plate carrier & rear backpack within torso core (55%..78% height)
        is_torso_gear = (
            (0.55 <= zn <= 0.78)
            and (abs(c.x - spine_x) < 0.185)
            and (spine_y - 0.18 <= c.y <= spine_y + 0.28)
        )
        if is_torso_gear:
            poly.material_index = 2
            counts[2] += 1
            continue

        # 0: Mat_Uniform — remaining trousers, sleeves, combat blouse
        poly.material_index = 0
        counts[0] += 1

    mesh.update()

    # Export clean glTF GLB
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(
        filepath=str(out_path),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_normals=True,
        export_tangents=True,
        export_materials="EXPORT",
        export_image_format="AUTO",
    )

    size_bytes = out_path.stat().st_size if out_path.is_file() else 0
    return {
        "stem": glb_path.stem,
        "out_glb": str(out_path),
        "bytes": size_bytes,
        "height_m": round(h, 4),
        "slots": ["Mat_Uniform", "Mat_HumanSkin", "Mat_TacGear", "Mat_Gunmetal"],
        "poly_counts": {
            "Mat_Uniform": counts[0],
            "Mat_HumanSkin": counts[1],
            "Mat_TacGear": counts[2],
            "Mat_Gunmetal": counts[3],
        },
        "total_polys": len(mesh.polygons),
    }


def main() -> int:
    args = parse_args()
    bpy, bmesh, _Vector = _require_bpy()
    src_dir = Path(args.src_dir).resolve()
    out_dir = Path(args.out_dir).resolve()

    glbs = sorted(src_dir.glob("sol_*.glb"))
    if not glbs:
        raise FileNotFoundError(f"No sol_*.glb found in {src_dir}")

    t0 = time.perf_counter()
    results: List[Dict[str, object]] = []
    for glb_path in glbs:
        out_path = out_dir / glb_path.name
        info = split_soldier_mesh(bpy, bmesh, glb_path, out_path)
        results.append(info)
        pc = info["poly_counts"]
        print(
            f"  [OK] {glb_path.name:18s} h={info['height_m']:.3f}m "
            f"U={pc['Mat_Uniform']:4d} Skin={pc['Mat_HumanSkin']:4d} "
            f"Gear={pc['Mat_TacGear']:4d} Gun={pc['Mat_Gunmetal']:3d} ({info['bytes']}B)"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK",
        "src_dir": str(src_dir),
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "soldiers": results,
    }
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "cycle2_soldiers_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle2_Soldiers] Split & exported {len(results)} GLBs in {elapsed}s -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
