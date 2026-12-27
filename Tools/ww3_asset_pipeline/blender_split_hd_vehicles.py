#!/usr/bin/env python3
r"""
WW3 (UE 5.8) — Wave 6 HD Combat Vehicle & Defense Turret-Splitting Pipeline
===========================================================================
Splits the 10 monolithic Cycle 4-9 HD combat vehicle and defense bunker `.glb`
models into clean, watertight `<Stem>_Hull.glb` and `<Stem>_Turret.glb` pairs
while preserving exact native scale, +X forward / +Z up orientation, Z=0 ground,
materials, and UV coordinates.

Each `<Stem>_Turret.glb` has its local origin `(0, 0, 0)` translated to the
exact turret rotation axis `(pivot_x, pivot_y, pivot_z)` recorded as
`pivot_offset_cm` in `hd_turret_manifest.json`.

Usage:
  "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" --background ^
      --python Tools\ww3_asset_pipeline\blender_split_hd_vehicles.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_STAGING_ROOT = Path(r"C:\WW3_Build\_Staging\Converted")
DEFAULT_OUTPUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Wave6_Turrets")

DEFAULT_TARGETS: Tuple[str, ...] = (
    "Cycle4_Units/SM_WW3_Unit_MLRS_HD.glb",
    "Cycle4_Units/SM_WW3_Unit_SAMLauncher_HD.glb",
    "Cycle4_Units/SM_WW3_Unit_RadarSite_HD.glb",
    "Cycle5_Units/SM_WW3_Unit_IFV_HD.glb",
    "Cycle6_Units/SM_WW3_Unit_MBT_West_HD.glb",
    "Cycle6_Units/SM_WW3_Unit_MBT_East_HD.glb",
    "Cycle7_Units/SM_WW3_Unit_SPG_Howitzer_HD.glb",
    "Cycle8_Units/SM_WW3_Unit_SuperTank_HD.glb",
    "Cycle9_Units/SM_WW3_Def_AutocannonBunker_HD.glb",
    "Cycle9_Units/SM_WW3_Def_MissileBattery_HD.glb",
)


@dataclass(frozen=True)
class IslandInfo:
    island_id: int
    face_indices: Tuple[int, ...]
    min_cm: Tuple[float, float, float]
    max_cm: Tuple[float, float, float]
    center_cm: Tuple[float, float, float]
    size_cm: Tuple[float, float, float]
    vert_count: int


@dataclass(frozen=True)
class SplitSpec:
    pivot_cm: Tuple[float, float, float]
    split_method: str
    is_ring_fn: Optional[Callable[[IslandInfo], bool]]
    is_turret_fn: Callable[[IslandInfo], bool]


def _in_box(val: float, lo: float, hi: float) -> bool:
    return lo <= val <= hi


def _build_hd_specs() -> Dict[str, SplitSpec]:
    """Per-model exact turret-ring pivot and primitive-island split rules (cm, native GLB space)."""

    # 1. MLRS: 6-tube rocket pod + trunnions + hydraulics + upper turntable at (-205, 0, 118.6)
    def mlrs_ring(isl: IslandInfo) -> bool:
        cx, cy, cz = isl.center_cm
        return (
            abs(cx - (-205.0)) < 5.0
            and abs(cy) < 5.0
            and 140.0 <= isl.size_cm[0] <= 165.0
            and isl.min_cm[2] < 118.6 < isl.max_cm[2]
        )

    def mlrs_turret(isl: IslandInfo) -> bool:
        cx, cy, cz = isl.center_cm
        if cx > 40.0 or isl.max_cm[2] < 119.0:
            return False
        # Exclude rear wheel-arch fenders and mid-chassis side storage lockers
        if isl.min_cm[2] < 121.0 and isl.max_cm[2] < 123.0 and abs(cy) > 78.0:
            return False
        if isl.max_cm[0] > -80.0 and isl.max_cm[2] < 132.0 and abs(cy) > 65.0:
            return False
        return True

    # 2. SAMLauncher: 4-tube SAM pod + trunnions + hydraulics + upper turntable at (-175, 0, 126.57)
    def sam_ring(isl: IslandInfo) -> bool:
        cx, cy, cz = isl.center_cm
        return (
            abs(cx - (-175.0)) < 5.0
            and abs(cy) < 5.0
            and 150.0 <= isl.size_cm[0] <= 178.0
            and isl.min_cm[2] < 126.57 < isl.max_cm[2]
        )

    def sam_turret(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        # Strictly between rear radar mast (cx < -280) and APU/cab (cx > 85), inside fenders (|cy| <= 84)
        return -265.0 <= cx <= 82.0 and abs(cy) <= 84.0 and isl.max_cm[2] >= 127.0

    # 3. RadarSite: AESA radar head + truss + antennas + upper slewing cylinder at (-72, -45, 650.0)
    def radar_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-72.0)) < 5.0
            and abs(cy - (-45.0)) < 5.0
            and 85.0 <= isl.size_cm[0] <= 108.0
            and isl.min_cm[2] < 650.0 < isl.max_cm[2]
        )

    def radar_turret(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        dx = cx - (-72.0)
        dy = cy - (-45.0)
        # Keep tower service-platform safety guardrails (thin bars on |dx|=62 or |dy|=62, Z<=705) on Hull
        if 628.0 <= isl.min_cm[2] and isl.max_cm[2] <= 705.0:
            if (abs(abs(dx) - 62.0) < 4.5 and isl.size_cm[0] < 8.0) or (
                abs(abs(dy) - 62.0) < 4.5 and isl.size_cm[1] < 8.0
            ):
                return False
        return isl.max_cm[2] >= 651.0

    # 4. IFV: Offset autocannon turret + TOW pod + upper ring at (-12.83, -8.0, 182.0)
    def ifv_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-12.83)) < 6.0
            and abs(cy - (-8.0)) < 6.0
            and 175.0 <= isl.size_cm[0] <= 210.0
            and isl.min_cm[2] < 182.0 < isl.max_cm[2]
        )

    def ifv_turret(isl: IslandInfo) -> bool:
        cx, _, _ = isl.center_cm
        if isl.min_cm[2] < 180.0 or isl.max_cm[2] < 184.5:
            return False
        # Exclude front-right driver periscopes
        if cx > 140.0 and isl.max_cm[2] < 195.0:
            return False
        return True

    # 5. MBT_West: Composite turret + 120mm gun + CROWS + upper ring at (-116.96, 0.0, 148.5)
    def mbtw_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-116.96)) < 6.0
            and abs(cy) < 5.0
            and 220.0 <= isl.size_cm[0] <= 255.0
            and isl.min_cm[2] < 148.5 < isl.max_cm[2]
        )

    def mbtw_turret(isl: IslandInfo) -> bool:
        cx, _, _ = isl.center_cm
        if isl.min_cm[2] < 145.0 or isl.max_cm[2] < 151.0:
            return False
        # Exclude rear engine louver bars and front driver periscopes
        if cx < -250.0 and isl.max_cm[2] < 155.0:
            return False
        if cx > 120.0 and isl.max_cm[2] < 152.0:
            return False
        return True

    # 6. MBT_East: Welded turret + Relikt ERA + 125mm gun + upper ring at (-74.5, 0.0, 136.0)
    def mbte_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-74.5)) < 6.0
            and abs(cy) < 5.0
            and 205.0 <= isl.size_cm[0] <= 240.0
            and isl.min_cm[2] < 136.0 < isl.max_cm[2]
        )

    def mbte_turret(isl: IslandInfo) -> bool:
        cx, _, _ = isl.center_cm
        if isl.min_cm[2] < 137.5 or isl.max_cm[2] < 140.0:
            return False
        # Exclude driver periscope
        if cx > 120.0 and isl.max_cm[2] < 142.0:
            return False
        return True

    # 7. SPG_Howitzer: Rear-set 155mm artillery turret + upper ring at (-240.58, 0.0, 150.0)
    def spg_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-240.58)) < 6.0
            and abs(cy) < 5.0
            and 215.0 <= isl.size_cm[0] <= 250.0
            and isl.min_cm[2] < 150.0 < isl.max_cm[2]
        )

    def spg_turret(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        if isl.min_cm[2] < 148.0 or isl.max_cm[2] < 153.0:
            return False
        # Exclude front driver cab, powerpack louvers, and travel-lock A-frame cradle
        if cx > 15.0 and isl.max_cm[2] < 185.0:
            return False
        if 120.0 < cx < 180.0 and isl.max_cm[2] < 217.0 and (abs(cy) > 13.5 or isl.max_cm[2] < 207.0):
            return False
        return True

    # 8. SuperTank: Heavy 140mm turret + APS + CROWS + upper ring at (-126.5, 0.0, 150.0)
    def super_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-126.5)) < 6.0
            and abs(cy) < 5.0
            and 235.0 <= isl.size_cm[0] <= 275.0
            and isl.min_cm[2] < 150.0 < isl.max_cm[2]
        )

    def super_turret(isl: IslandInfo) -> bool:
        cx, _, _ = isl.center_cm
        if isl.min_cm[2] < 149.0 or isl.max_cm[2] < 153.0:
            return False
        # Exclude rear turbine deck louvers
        if cx < -270.0 and isl.max_cm[2] < 157.0:
            return False
        return True

    # 9. AutocannonBunker: Rooftop 30mm unmanned turret + upper ring at (-0.5, 0.0, 248.0)
    def bunker_ring(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        return (
            abs(cx - (-0.5)) < 5.0
            and abs(cy) < 5.0
            and 205.0 <= isl.size_cm[0] <= 240.0
            and isl.min_cm[2] < 248.0 < isl.max_cm[2]
        )

    def bunker_turret(isl: IslandInfo) -> bool:
        return isl.min_cm[2] >= 248.0

    # 10. MissileBattery: 4-cell inclined Patriot/S-400 launcher rack + upper pedestal at (75.0, -34.0, 72.0)
    def battery_turret(isl: IslandInfo) -> bool:
        cx, cy, _ = isl.center_cm
        if isl.min_cm[2] < 71.5:
            return False
        if not (-108.0 <= cx <= 340.0 and -142.0 <= cy <= 74.0):
            return False
        # Exclude front perimeter sandbags
        if cx > 220.0 and isl.max_cm[2] < 90.0:
            return False
        return True

    return {
        "SM_WW3_Unit_MLRS_HD": SplitSpec((-205.0, 0.0, 118.6), "island_plus_ring_bisect", mlrs_ring, mlrs_turret),
        "SM_WW3_Unit_SAMLauncher_HD": SplitSpec((-175.0, 0.0, 126.57), "island_plus_ring_bisect", sam_ring, sam_turret),
        "SM_WW3_Unit_RadarSite_HD": SplitSpec((-72.0, -45.0, 650.0), "island_plus_ring_bisect", radar_ring, radar_turret),
        "SM_WW3_Unit_IFV_HD": SplitSpec((-12.83, -8.0, 182.0), "island_plus_ring_bisect", ifv_ring, ifv_turret),
        "SM_WW3_Unit_MBT_West_HD": SplitSpec((-116.96, 0.0, 148.5), "island_plus_ring_bisect", mbtw_ring, mbtw_turret),
        "SM_WW3_Unit_MBT_East_HD": SplitSpec((-74.5, 0.0, 136.0), "island_plus_ring_bisect", mbte_ring, mbte_turret),
        "SM_WW3_Unit_SPG_Howitzer_HD": SplitSpec((-240.58, 0.0, 150.0), "island_plus_ring_bisect", spg_ring, spg_turret),
        "SM_WW3_Unit_SuperTank_HD": SplitSpec((-126.5, 0.0, 150.0), "island_plus_ring_bisect", super_ring, super_turret),
        "SM_WW3_Def_AutocannonBunker_HD": SplitSpec((-0.5, 0.0, 248.0), "plane_bisect_ring", bunker_ring, bunker_turret),
        "SM_WW3_Def_MissileBattery_HD": SplitSpec((75.0, -34.0, 72.0), "island_clean_seam", None, battery_turret),
    }


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]

    parser = argparse.ArgumentParser(
        description="Split Wave 6 HD combat vehicles & defense bunkers into *_Hull.glb + *_Turret.glb."
    )
    parser.add_argument(
        "--staging-root",
        default=str(DEFAULT_STAGING_ROOT),
        help=f"Root containing Cycle*_Units directories (default: {DEFAULT_STAGING_ROOT}).",
    )
    parser.add_argument(
        "--output-dir",
        default=str(DEFAULT_OUTPUT_DIR),
        help=f"Output directory for *_Hull.glb, *_Turret.glb, and hd_turret_manifest.json (default: {DEFAULT_OUTPUT_DIR}).",
    )
    parser.add_argument(
        "--target-length-cm",
        type=float,
        default=0.0,
        help="Optional target X length in cm; 0 preserves exact source scale (default: 0.0).",
    )
    parser.add_argument(
        "--only",
        default="",
        help="Optional comma-separated list of model stems to process (default: all 10).",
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
            "blender --background --python blender_split_hd_vehicles.py"
        ) from exc
    return bpy, bmesh, Matrix, Vector


def _clear_scene(bpy) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0


def _bake_single_mesh(bpy, stem: str):
    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError(f"No MESH objects found in {stem}.")

    for obj in mesh_objs:
        mw = obj.matrix_world.copy()
        obj.parent = None
        obj.matrix_world = mw

    for obj in list(bpy.context.scene.objects):
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.ops.object.select_all(action="DESELECT")
    for obj in mesh_objs:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = mesh_objs[0]
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    if len(mesh_objs) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    obj.name = stem
    obj.data.name = f"{stem}_Mesh"
    return obj


def _bounds_cm(obj) -> Tuple[List[float], List[float], List[float]]:
    if not obj.data.vertices:
        return [0.0, 0.0, 0.0], [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
    mw = obj.matrix_world
    xs, ys, zs = [], [], []
    for v in obj.data.vertices:
        p = mw @ v.co
        xs.append(p.x * 100.0)
        ys.append(p.y * 100.0)
        zs.append(p.z * 100.0)
    mn = [round(min(xs), 2), round(min(ys), 2), round(min(zs), 2)]
    mx = [round(max(xs), 2), round(max(ys), 2), round(max(zs), 2)]
    sz = [round(mx[i] - mn[i], 2) for i in range(3)]
    return mn, mx, sz


def _compute_primitive_islands(mesh) -> List[IslandInfo]:
    """Group polygon indices into primitive islands via 0.5mm quantized spatial vertex union-find."""
    n_polys = len(mesh.polygons)
    parent = list(range(n_polys))

    def find(x: int) -> int:
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    def union(a: int, b: int) -> None:
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[rb] = ra

    vert_owner: Dict[Tuple[int, int, int], int] = {}
    verts = mesh.vertices
    for poly in mesh.polygons:
        pi = poly.index
        for vi in poly.vertices:
            co = verts[vi].co
            key = (round(co.x * 2000.0), round(co.y * 2000.0), round(co.z * 2000.0))
            first_poly = vert_owner.get(key)
            if first_poly is None:
                vert_owner[key] = pi
            else:
                union(first_poly, pi)

    groups: Dict[int, List[int]] = {}
    for pi in range(n_polys):
        groups.setdefault(find(pi), []).append(pi)

    islands: List[IslandInfo] = []
    for iid, face_idxs in enumerate(groups.values()):
        v_indices = set()
        for pi in face_idxs:
            for vi in mesh.polygons[pi].vertices:
                v_indices.add(vi)
        pts = [verts[vi].co for vi in v_indices]
        mn = (
            min(p.x for p in pts) * 100.0,
            min(p.y for p in pts) * 100.0,
            min(p.z for p in pts) * 100.0,
        )
        mx = (
            max(p.x for p in pts) * 100.0,
            max(p.y for p in pts) * 100.0,
            max(p.z for p in pts) * 100.0,
        )
        sz = (mx[0] - mn[0], mx[1] - mn[1], mx[2] - mn[2])
        ctr = (0.5 * (mn[0] + mx[0]), 0.5 * (mn[1] + mx[1]), 0.5 * (mn[2] + mx[2]))
        islands.append(
            IslandInfo(
                island_id=iid,
                face_indices=tuple(face_idxs),
                min_cm=mn,
                max_cm=mx,
                center_cm=ctr,
                size_cm=sz,
                vert_count=len(v_indices),
            )
        )
    return islands


def _extract_selected_faces_to_object(
    bpy, bmesh, src_obj, keep_face_indices: set, new_name: str
):
    """Clone src_obj keeping only keep_face_indices, preserving UVs, materials, and smooth flags."""
    dup = src_obj.copy()
    dup.data = src_obj.data.copy()
    dup.name = new_name
    dup.data.name = f"{new_name}_Mesh"
    bpy.context.collection.objects.link(dup)

    bm = bmesh.new()
    bm.from_mesh(dup.data)
    bm.faces.ensure_lookup_table()
    del_faces = [f for f in bm.faces if f.index not in keep_face_indices]
    if del_faces:
        bmesh.ops.delete(bm, geom=del_faces, context="FACES")
    loose_verts = [v for v in bm.verts if not v.link_faces]
    if loose_verts:
        bmesh.ops.delete(bm, geom=loose_verts, context="VERTS")
    bm.normal_update()
    bm.to_mesh(dup.data)
    bm.free()
    dup.data.validate(clean_customdata=False)
    dup.data.update()
    return dup


def _build_bisected_ring_half(
    bmesh, src_obj, ring_face_indices: set, split_z_m: float, keep_above: bool
) -> Tuple:
    """
    Copy ONLY the ring cylinder faces into a temporary bmesh, weld its split seams,
    bisect cleanly at Z = split_z_m, cap the cut loop with triangles, and return
    a fresh Blender Mesh datablock ready to join into Hull or Turret.
    """
    bm = bmesh.new()
    bm.from_mesh(src_obj.data)
    bm.faces.ensure_lookup_table()

    del_other = [f for f in bm.faces if f.index not in ring_face_indices]
    if del_other:
        bmesh.ops.delete(bm, geom=del_other, context="FACES")
    loose = [v for v in bm.verts if not v.link_faces]
    if loose:
        bmesh.ops.delete(bm, geom=loose, context="VERTS")

    # Weld split vertices along the ring cylinder so boundary edges form a closed loop
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.0005)
    bm.faces.ensure_lookup_table()
    ring_mat_idx = bm.faces[0].material_index if bm.faces else 0

    bmesh.ops.bisect_plane(
        bm,
        geom=bm.verts[:] + bm.edges[:] + bm.faces[:],
        plane_co=(0.0, 0.0, split_z_m),
        plane_no=(0.0, 0.0, 1.0),
    )

    if keep_above:
        del_side = [f for f in bm.faces if f.calc_center_median().z < split_z_m]
    else:
        del_side = [f for f in bm.faces if f.calc_center_median().z >= split_z_m]
    if del_side:
        bmesh.ops.delete(bm, geom=del_side, context="FACES")

    cut_edges = [
        e
        for e in bm.edges
        if e.is_boundary
        and abs(e.verts[0].co.z - split_z_m) < 1e-3
        and abs(e.verts[1].co.z - split_z_m) < 1e-3
    ]
    if cut_edges:
        res = bmesh.ops.triangle_fill(bm, edges=cut_edges, use_beauty=True)
        uv_layer = bm.loops.layers.uv.active
        new_faces = [g for g in res.get("geoms", []) if isinstance(g, bmesh.types.BMFace)]
        # Compute normalized planar UVs on cap faces so UV bounds remain in [0, 1]
        if new_faces:
            xs = [v.co.x for f in new_faces for v in f.verts]
            ys = [v.co.y for f in new_faces for v in f.verts]
            min_x, max_x = min(xs), max(xs)
            min_y, max_y = min(ys), max(ys)
            span = max(max_x - min_x, max_y - min_y, 1e-4)
            for f in new_faces:
                f.material_index = ring_mat_idx
                f.smooth = False
                if uv_layer is not None:
                    for loop in f.loops:
                        loop[uv_layer].uv = (
                            (loop.vert.co.x - min_x) / span,
                            (loop.vert.co.y - min_y) / span,
                        )

    bmesh.ops.dissolve_degenerate(bm, edges=bm.edges, dist=1e-6)
    loose2 = [v for v in bm.verts if not v.link_faces]
    if loose2:
        bmesh.ops.delete(bm, geom=loose2, context="VERTS")
    non_tris = [f for f in bm.faces if len(f.verts) > 3]
    if non_tris:
        bmesh.ops.triangulate(bm, faces=non_tris)
    if bm.faces:
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.normal_update()
    return bm


def _append_bmesh_into_object(bpy, bmesh, target_obj, add_bm) -> None:
    """Merge add_bm into target_obj without altering target_obj's existing vertices/UVs."""
    tmp_mesh = target_obj.data.copy()
    tmp_mesh.clear_geometry()
    add_bm.to_mesh(tmp_mesh)
    add_bm.free()

    bm_out = bmesh.new()
    bm_out.from_mesh(target_obj.data)
    bm_out.from_mesh(tmp_mesh)
    bm_out.normal_update()
    bm_out.to_mesh(target_obj.data)
    bm_out.free()

    bpy.data.meshes.remove(tmp_mesh)
    target_obj.data.validate(clean_customdata=False)
    target_obj.data.update()


def _translate_vertices(obj, offset) -> None:
    for v in obj.data.vertices:
        v.co += offset
    obj.location = (0.0, 0.0, 0.0)
    obj.data.update()


def _export_glb(bpy, obj, out_path: Path) -> None:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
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


def _verify_reimported_glb(bpy, glb_path: Path) -> Dict[str, object]:
    _clear_scene(bpy)
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not objs:
        raise RuntimeError(f"Re-imported GLB has 0 mesh objects: {glb_path}")
    total_verts = sum(len(o.data.vertices) for o in objs)
    total_faces = sum(len(o.data.polygons) for o in objs)
    mn, mx, sz = _bounds_cm(objs[0])
    mats = [m.name for o in objs for m in o.data.materials if m]
    uvs = sum(len(o.data.uv_layers) for o in objs)
    return {
        "verts": total_verts,
        "faces": total_faces,
        "bounds_min_cm": mn,
        "bounds_max_cm": mx,
        "bounds_size_cm": sz,
        "materials": mats,
        "uv_layers": uvs,
    }


def process_model(
    bpy,
    bmesh,
    Matrix,
    Vector,
    stem: str,
    src_glb: Path,
    output_dir: Path,
    spec: SplitSpec,
    target_length_cm: float,
) -> Dict[str, object]:
    _clear_scene(bpy)
    bpy.ops.import_scene.gltf(filepath=str(src_glb))
    src_obj = _bake_single_mesh(bpy, stem)

    if target_length_cm > 0.0:
        _, _, orig_sz = _bounds_cm(src_obj)
        scale_factor = target_length_cm / max(orig_sz[0], 1e-4)
        src_obj.scale = (scale_factor, scale_factor, scale_factor)
        bpy.context.view_layer.objects.active = src_obj
        bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    orig_mn, orig_mx, orig_sz = _bounds_cm(src_obj)
    islands = _compute_primitive_islands(src_obj.data)

    hull_faces: set = set()
    turret_faces: set = set()
    ring_faces: set = set()

    for isl in islands:
        if spec.is_ring_fn is not None and spec.is_ring_fn(isl):
            ring_faces.update(isl.face_indices)
        elif spec.is_turret_fn(isl):
            turret_faces.update(isl.face_indices)
        else:
            hull_faces.update(isl.face_indices)

    if not turret_faces and not ring_faces:
        raise RuntimeError(f"{stem}: 0 turret faces matched split rules!")
    if not hull_faces:
        raise RuntimeError(f"{stem}: 0 hull faces matched split rules!")

    hull_obj = _extract_selected_faces_to_object(bpy, bmesh, src_obj, hull_faces, f"{stem}_Hull")
    turret_obj = _extract_selected_faces_to_object(bpy, bmesh, src_obj, turret_faces, f"{stem}_Turret")

    px_cm, py_cm, pz_cm = spec.pivot_cm
    if ring_faces:
        split_z_m = pz_cm * 0.01
        bm_ring_h = _build_bisected_ring_half(bmesh, src_obj, ring_faces, split_z_m, keep_above=False)
        bm_ring_t = _build_bisected_ring_half(bmesh, src_obj, ring_faces, split_z_m, keep_above=True)
        _append_bmesh_into_object(bpy, bmesh, hull_obj, bm_ring_h)
        _append_bmesh_into_object(bpy, bmesh, turret_obj, bm_ring_t)

    # Remove source mesh before exporting
    bpy.data.objects.remove(src_obj, do_unlink=True)

    # Hull stays at original model origin (grounded Z = 0).
    # Turret is translated so (0, 0, 0) is at the exact turret rotation axis (pivot_x, pivot_y, pivot_z).
    pivot_m = Vector((px_cm * 0.01, py_cm * 0.01, pz_cm * 0.01))
    _translate_vertices(turret_obj, -pivot_m)

    hull_out = output_dir / f"{stem}_Hull.glb"
    turret_out = output_dir / f"{stem}_Turret.glb"
    _export_glb(bpy, hull_obj, hull_out)
    _export_glb(bpy, turret_obj, turret_out)

    # Fresh re-import verification to record exact exported GLB vertex counts & bounds
    hull_chk = _verify_reimported_glb(bpy, hull_out)
    turret_chk = _verify_reimported_glb(bpy, turret_out)

    return {
        "hull_glb": str(hull_out),
        "turret_glb": str(turret_out),
        "source_glb": str(src_glb),
        "pivot_offset_cm": [round(px_cm, 2), round(py_cm, 2), round(pz_cm, 2)],
        "hull_verts": hull_chk["verts"],
        "turret_verts": turret_chk["verts"],
        "hull_faces": hull_chk["faces"],
        "turret_faces": turret_chk["faces"],
        "split_method": spec.split_method,
        "original_bounds_cm": orig_sz,
        "original_min_cm": orig_mn,
        "original_max_cm": orig_mx,
        "hull_bounds_cm": hull_chk["bounds_size_cm"],
        "turret_bounds_cm": turret_chk["bounds_size_cm"],
        "materials": list(dict.fromkeys(hull_chk["materials"] + turret_chk["materials"])),
        "hull_materials": hull_chk["materials"],
        "turret_materials": turret_chk["materials"],
    }


def main() -> int:
    args = parse_args()
    bpy, bmesh, Matrix, Vector = _require_bpy()

    staging_root = Path(args.staging_root)
    output_dir = Path(args.output_dir)
    output_dir.mkdir(parents=True, exist_ok=True)

    specs = _build_hd_specs()
    only_set = {s.strip() for s in args.only.split(",") if s.strip()}

    manifest: Dict[str, object] = {}
    errors: List[str] = []

    for rel in DEFAULT_TARGETS:
        src_glb = staging_root / rel
        stem = src_glb.stem
        if only_set and stem not in only_set:
            continue
        if not src_glb.is_file():
            msg = f"Missing source GLB: {src_glb}"
            print(f"[Wave6 Split] ERROR: {msg}", file=sys.stderr)
            errors.append(msg)
            continue
        spec = specs.get(stem)
        if spec is None:
            msg = f"No SplitSpec registered for {stem}"
            print(f"[Wave6 Split] ERROR: {msg}", file=sys.stderr)
            errors.append(msg)
            continue

        entry = process_model(
            bpy=bpy,
            bmesh=bmesh,
            Matrix=Matrix,
            Vector=Vector,
            stem=stem,
            src_glb=src_glb,
            output_dir=output_dir,
            spec=spec,
            target_length_cm=args.target_length_cm,
        )
        manifest[stem] = entry
        print(
            f"[Wave6 Split] OK {stem}: "
            f"hull={entry['hull_verts']}v/{entry['hull_faces']}f, "
            f"turret={entry['turret_verts']}v/{entry['turret_faces']}f, "
            f"pivot_cm={entry['pivot_offset_cm']}"
        )

    manifest_path = output_dir / "hd_turret_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[Wave6 Split] Manifest written -> {manifest_path}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
