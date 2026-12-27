#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 11 HD Urban Environment, Realistic Foliage & Tactical Infrastructure Builder (Blender 5.3.1)
=================================================================================================================
Builds and fresh-reimport-verifies 5 hyper-realistic CoH3 / Modern Warfare-grade,
Smart/Box-UV-mapped PBR `.glb` meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle11_Env\\:

  1. SM_WW3_Env_UrbanApt_HD.glb (~13.0m x 10.5m x 14.2m tall, z_min=0.0)
     - 4-Story Urban Residential Apartment Block with ground-floor concrete shopfront arcade,
       3 upper stucco/brick stories, deeply recessed multi-pane windows + shutters, wrought-iron
       balconies, cornice roof parapet, elevator penthouse, dual HVAC condensers, water tank & dish
     - 4 Slots: Mat_Env_UrbanWall, Mat_Env_Concrete, Mat_Env_Glass, Mat_Env_Steel

  2. SM_WW3_Env_PineTree_HD.glb (~4.8m wide x 10.6m tall, z_min=0.0)
     - Multi-Tier Boreal Conifer Pine / Spruce Tree with tapered gnarled bark trunk, root flare,
       and 7 organically rotated, drooping tiered whorl layers of sculpted multi-branch spruce boughs
     - 2 Slots: Mat_Env_Bark, Mat_Env_PineFoliage

  3. SM_WW3_Env_PalmTree_HD.glb (~5.4m canopy spread x 9.8m tall, z_min=0.0)
     - Arid / Coastal Date Palm Tree with curved segmented ringed fibrous trunk, hanging date
       clusters, and 14 gracefully arched radial multi-segment palm frond plumes
     - 2 Slots: Mat_Env_Bark, Mat_Env_PineFoliage

  4. SM_WW3_Env_TacticalFOB_HD.glb (~8.4m x 7.2m x 4.2m tall, z_min=0.0)
     - Modern Warfare Hesco Bastion Military Checkpoint / FOB Post with U-shaped Hesco gabions,
       concertina razor-wire rings, tubular steel canopy frame & desert camo tarp, sandbag gun
       emplacement, tripod halogen floodlight mast, stacked ammo crates & comms antenna
     - 4 Slots: Mat_Env_Hesco, Mat_Env_Concrete, Mat_Env_Steel, Mat_Env_UrbanWall

  5. SM_WW3_Env_OilTankDepot_HD.glb (~11.0m x 10.0m x 7.8m tall, z_min=0.0)
     - Strategic Industrial Petroleum Tank Farm & Manifold Depot with concrete spill-containment
       bund wall, massive riveted cylindrical tank with ribbed dome roof, helical outer steel
       staircase, rooftop handrail ring, side pump skid, 4 steel pipelines & valve wheels
     - 3 Slots: Mat_Env_Steel, Mat_Env_Concrete, Mat_Env_Hesco

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle11_env_props.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle11_Env")

# (slot_name, base_color_rgba, metallic, roughness, specular)
MatSpec = Tuple[str, Tuple[float, float, float, float], float, float, float]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 11 HD Urban Environment & Foliage GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle11_Env GLBs.")
    return parser.parse_args(argv)


def _require_bpy():
    import bpy
    import bmesh
    from mathutils import Euler, Matrix, Vector
    return bpy, bmesh, Euler, Matrix, Vector


def _clear_scene(bpy) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0


def _create_materials(bpy, specs: Sequence[MatSpec]) -> List:
    mats = []
    for name, rgba, metallic, roughness, specular in specs:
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
        if "Specular IOR Level" in bsdf.inputs:
            bsdf.inputs["Specular IOR Level"].default_value = specular
        elif "Specular" in bsdf.inputs:
            bsdf.inputs["Specular"].default_value = specular
        mats.append(mat)
    return mats


class HDEnvModeler:
    """Centimeter-space procedural bmesh builder for Cycle 11 urban, foliage & infrastructure assets."""

    def __init__(self, bmesh, Euler, Matrix, Vector):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.Vector = Vector
        self.bm = bmesh.new()

    def _xform(self, cx: float, cy: float, cz: float, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0):
        rot = self.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
        return self.Matrix.Translation((cx, cy, cz)) @ rot

    def _tag_verts(self, verts, mat_idx: int, xform=None, smooth: bool = False) -> None:
        if xform is not None:
            self.bmesh.ops.transform(self.bm, matrix=xform, verts=verts)
        vset = set(verts)
        for f in self.bm.faces:
            if all(v in vset for v in f.verts):
                f.material_index = mat_idx
                f.smooth = smooth

    def add_box(
        self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
        mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_frustum(
        self, cx: float, cy: float, z_bot: float,
        sx0: float, sy0: float, sx1: float, sy1: float, h: float,
        mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        hx0, hy0, hx1, hy1 = sx0 * 0.5, sy0 * 0.5, sx1 * 0.5, sy1 * 0.5
        pts = [
            (-hx0, -hy0, 0.0), (hx0, -hy0, 0.0), (hx0, hy0, 0.0), (-hx0, hy0, 0.0),
            (-hx1, -hy1, h),   (hx1, -hy1, h),   (hx1, hy1, h),   (-hx1, hy1, h),
        ]
        vs = [self.bm.verts.new(p) for p in pts]
        for idxs in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            f = self.bm.faces.new([vs[i] for i in idxs])
            f.material_index = mat_idx
            f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rx=rx, ry=ry, rz=rz), verts=vs)

    def add_cyl(
        self, cx: float, cy: float, cz: float, r1: float, r2: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=cap_ends, cap_tris=False, segments=max(4, segs),
            radius1=max(0.0, r1), radius2=max(0.0, r2), depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def add_cyl_x(
        self, x0: float, x1: float, cy: float, cz: float, r0: float, r1: float,
        segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        self.add_cyl(
            0.5 * (x0 + x1), cy, cz, r0, r1, abs(x1 - x0), segs, mat_idx,
            ry=90.0 if x1 >= x0 else -90.0, smooth=smooth,
        )

    def add_cyl_y(
        self, cx: float, y0: float, y1: float, cz: float, r0: float, r1: float,
        segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        self.add_cyl(
            cx, 0.5 * (y0 + y1), cz, r0, r1, abs(y1 - y0), segs, mat_idx,
            rx=-90.0 if y1 >= y0 else 90.0, smooth=smooth,
        )

    def add_sphere(
        self, cx: float, cy: float, cz: float, radius: float,
        segs: int, rings: int, mat_idx: int,
        sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_dome(
        self, cx: float, cy: float, z_base: float, radius: float,
        segs: int, rings: int, mat_idx: int, z_scale: float = 1.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings * 2, radius=radius)
        vs = res["verts"]
        for v in vs:
            if v.co.z < 0.0:
                v.co.z = 0.0
            else:
                v.co.z *= z_scale
        self._tag_verts(vs, mat_idx, self.Matrix.Translation((cx, cy, z_base)), smooth=smooth)
        self.bmesh.ops.remove_doubles(self.bm, verts=vs, dist=0.2)

    def add_strut(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        r0: float, r1: float, segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        v0 = self.Vector(p0)
        v1 = self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 0.2:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_beam(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        w: float, h: float, mat_idx: int,
    ) -> None:
        v0 = self.Vector(p0)
        v1 = self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 0.2:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("X", "Z").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot @ self.Matrix.Diagonal((length, w, h, 1.0))
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        self._tag_verts(res["verts"], mat_idx, xform, smooth=False)

    def _loft_rings(
        self, rings: List[List], mat_idx: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = False,
    ) -> None:
        n = len(rings[0])
        for s in range(len(rings) - 1):
            r0, r1 = rings[s], rings[s + 1]
            for i in range(n):
                j = (i + 1) % n
                uniq = []
                for v in (r0[i], r0[j], r1[j], r1[i]):
                    if v not in uniq:
                        uniq.append(v)
                if len(uniq) >= 3:
                    try:
                        f = self.bm.faces.new(uniq)
                        f.material_index = mat_idx
                        f.smooth = smooth
                    except ValueError:
                        pass
        for ring, rev in ((rings[0], True), (rings[-1], False)):
            if (rev and not cap_start) or (not rev and not cap_end):
                continue
            seq = list(reversed(ring)) if rev else ring
            uniq = []
            for v in seq:
                if v not in uniq:
                    uniq.append(v)
            if len(uniq) >= 3:
                try:
                    f = self.bm.faces.new(uniq)
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass

    def add_loft_pts(
        self, rings_xyz: Sequence[Sequence[Tuple[float, float, float]]],
        mat_idx: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = False,
    ) -> None:
        rings = [[self.bm.verts.new(pt) for pt in ring] for ring in rings_xyz]
        self._loft_rings(rings, mat_idx, cap_start=cap_start, cap_end=cap_end, smooth=smooth)

    def add_tube_path(
        self, pts: Sequence[Tuple[float, float, float]], radii: Sequence[float],
        segs: int, mat_idx: int, smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        """Sweep a circular/polygonal ring along a 3D polyline path."""
        rings = []
        n_pts = len(pts)
        for idx, pt in enumerate(pts):
            p = self.Vector(pt)
            if idx == 0:
                tangent = (self.Vector(pts[1]) - p).normalized()
            elif idx == n_pts - 1:
                tangent = (p - self.Vector(pts[-2])).normalized()
            else:
                tangent = (self.Vector(pts[idx + 1]) - self.Vector(pts[idx - 1])).normalized()
            if tangent.length < 1e-6:
                tangent = self.Vector((0.0, 0.0, 1.0))
            rot = tangent.to_track_quat("Z", "Y").to_matrix()
            r = radii[idx]
            ring = []
            for si in range(segs):
                a = (2.0 * math.pi * si) / segs
                local = self.Vector((math.cos(a) * r, math.sin(a) * r, 0.0))
                wp = p + (rot @ local)
                ring.append((wp.x, wp.y, wp.z))
            rings.append(ring)
        self.add_loft_pts(rings, mat_idx, cap_start=cap_ends, cap_end=cap_ends, smooth=smooth)

    def add_torus_ring(
        self, cx: float, cy: float, cz: float, major_r: float, minor_r: float,
        major_segs: int, minor_segs: int, mat_idx: int,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        rings = []
        for i in range(major_segs):
            theta = (2.0 * math.pi * i) / major_segs
            ct, st = math.cos(theta), math.sin(theta)
            ring = []
            for j in range(minor_segs):
                phi = (2.0 * math.pi * j) / minor_segs
                r = major_r + minor_r * math.cos(phi)
                ring.append((r * ct, r * st, minor_r * math.sin(phi)))
            rings.append(ring)
        verts_all = []
        ring_vs = []
        for r_pts in rings:
            vs = [self.bm.verts.new(p) for p in r_pts]
            ring_vs.append(vs)
            verts_all.extend(vs)
        for i in range(major_segs):
            r0 = ring_vs[i]
            r1 = ring_vs[(i + 1) % major_segs]
            for j in range(minor_segs):
                jn = (j + 1) % minor_segs
                f = self.bm.faces.new((r0[j], r1[j], r1[jn], r0[jn]))
                f.material_index = mat_idx
                f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, cz, rx, ry, rz), verts=verts_all)

    def add_parabolic_dish(
        self, cx: float, cy: float, cz: float, radius: float, depth: float,
        segs: int, rings: int, mat_dish: int, mat_metal: int,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
    ) -> None:
        xform = self._xform(cx, cy, cz, rx, ry, rz)
        thick = max(2.2, radius * 0.08)
        front_rings = []
        back_rings = []
        for ri in range(rings + 1):
            t = max(0.03, ri / float(rings))
            r = radius * t
            xf = depth * (t * t)
            xb = xf - thick
            f_ring, b_ring = [], []
            for si in range(segs):
                ang = (2.0 * math.pi * si) / segs
                cy_u, cz_u = math.cos(ang) * r, math.sin(ang) * r
                f_ring.append(self.bm.verts.new((xf, cy_u, cz_u)))
                b_ring.append(self.bm.verts.new((xb, cy_u, cz_u)))
            front_rings.append(f_ring)
            back_rings.append(b_ring)

        all_verts = [v for r_l in front_rings + back_rings for v in r_l]
        for ri in range(rings):
            for si in range(segs):
                sj = (si + 1) % segs
                ff = self.bm.faces.new((
                    front_rings[ri][si], front_rings[ri + 1][si],
                    front_rings[ri + 1][sj], front_rings[ri][sj],
                ))
                ff.material_index = mat_dish
                ff.smooth = True
                fb = self.bm.faces.new((
                    back_rings[ri][si], back_rings[ri][sj],
                    back_rings[ri + 1][sj], back_rings[ri + 1][si],
                ))
                fb.material_index = mat_dish
                fb.smooth = True
        for si in range(segs):
            sj = (si + 1) % segs
            fr = self.bm.faces.new((
                front_rings[-1][si], back_rings[-1][si],
                back_rings[-1][sj], front_rings[-1][sj],
            ))
            fr.material_index = mat_metal
            fr.smooth = False
        for ring_cap, rev in ((front_rings[0], True), (back_rings[0], False)):
            fc = self.bm.faces.new(list(reversed(ring_cap)) if rev else ring_cap)
            fc.material_index = mat_metal
            fc.smooth = False

        feed_x = depth * 1.15
        for fi in range(3):
            fa = (2.0 * math.pi * fi) / 3.0
            p_base = (depth * 0.55, math.cos(fa) * radius * 0.65, math.sin(fa) * radius * 0.65)
            p_tip = (feed_x, 0.0, 0.0)
            v0, v1 = self.Vector(p_base), self.Vector(p_tip)
            diff = v1 - v0
            mid = 0.5 * (v0 + v1)
            rot_s = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
            res = self.bmesh.ops.create_cone(
                self.bm, cap_ends=True, cap_tris=False, segments=6,
                radius1=1.2, radius2=0.9, depth=diff.length,
            )
            self._tag_verts(res["verts"], mat_metal, self.Matrix.Translation(mid) @ rot_s, True)
            all_verts.extend(res["verts"])

        res_head = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=10,
            radius1=radius * 0.14, radius2=radius * 0.09, depth=radius * 0.22,
        )
        head_xf = self.Matrix.Translation((feed_x, 0.0, 0.0)) @ self.Euler((0.0, math.radians(90.0), 0.0), "XYZ").to_matrix().to_4x4()
        self._tag_verts(res_head["verts"], mat_metal, head_xf, True)
        all_verts.extend(res_head["verts"])

        res_col = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=12,
            radius1=radius * 0.24, radius2=radius * 0.28, depth=radius * 0.25,
        )
        col_xf = self.Matrix.Translation((-thick - radius * 0.12, 0.0, 0.0)) @ self.Euler((0.0, math.radians(90.0), 0.0), "XYZ").to_matrix().to_4x4()
        self._tag_verts(res_col["verts"], mat_metal, col_xf, True)
        all_verts.extend(res_col["verts"])

        self.bmesh.ops.transform(self.bm, matrix=xform, verts=all_verts)

    def add_crate(
        self, cx: float, cy: float, z_bot: float, sx: float, sy: float, sz: float,
        mat_body: int, mat_strap: int, rz: float = 0.0,
    ) -> None:
        self.add_box(cx, cy, z_bot + sz * 0.5, sx, sy, sz, mat_body, rz=rz)
        self.add_box(cx, cy, z_bot + sz - 2.0, sx + 3.0, sy + 3.0, 4.0, mat_body, rz=rz)
        rad = math.radians(rz)
        for dx_off in (-sx * 0.34, sx * 0.34):
            rx_p = cx + math.cos(rad) * dx_off
            ry_p = cy + math.sin(rad) * dx_off
            self.add_box(rx_p, ry_p, z_bot + sz * 0.5, 4.0, sy + 4.0, sz + 2.0, mat_strap, rz=rz)

    def finalize(
        self, bpy, name: str, mats: Sequence,
        smart_uv_angle_deg: float = 66.0,
        ground_to_zero: bool = True,
        center_xy: bool = True,
    ):
        """Triangulate, compute outward normals, convert cm -> m, ground Z=0, and apply Box/Smart UV [0,1]."""
        self.bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.05)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        min_x = min(v.co.x for v in self.bm.verts)
        max_x = max(v.co.x for v in self.bm.verts)
        min_y = min(v.co.y for v in self.bm.verts)
        max_y = max(v.co.y for v in self.bm.verts)
        min_z = min(v.co.z for v in self.bm.verts)
        cx_off = 0.5 * (min_x + max_x) if center_xy else 0.0
        cy_off = 0.5 * (min_y + max_y) if center_xy else 0.0
        cz_off = min_z if ground_to_zero else 0.0

        for v in self.bm.verts:
            v.co.x = (v.co.x - cx_off) * 0.01
            v.co.y = (v.co.y - cy_off) * 0.01
            v.co.z = (v.co.z - cz_off) * 0.01

        mesh = bpy.data.meshes.new(f"{name}_Mesh")
        self.bm.to_mesh(mesh)
        self.bm.free()

        for m in mats:
            mesh.materials.append(m)

        obj = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(obj)
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj

        if not obj.data.uv_layers:
            obj.data.uv_layers.new(name="UVMap")
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.uv.smart_project(
            angle_limit=math.radians(smart_uv_angle_deg),
            island_margin=0.012,
            area_weight=0.0,
            correct_aspect=True,
            scale_to_bounds=True,
        )
        bpy.ops.object.mode_set(mode="OBJECT")

        obj.data.update()
        return obj


# ==============================================================================
# ASSET 1: SM_WW3_Env_UrbanApt_HD (~13.0m x 10.5m x 14.2m tall, z_min=0.0)
# ==============================================================================
def build_urban_apt_hd(bpy, bmesh, Euler, Matrix, Vector):
    """4-Story CoH3 / Modern Warfare Urban Residential Apartment Block."""
    MAT_WALL, MAT_CONC, MAT_GLASS, MAT_STEEL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Env_UrbanWall", (0.58, 0.47, 0.36, 1.0), 0.00, 0.88, 0.25),
        ("Mat_Env_Concrete",  (0.39, 0.40, 0.41, 1.0), 0.02, 0.85, 0.32),
        ("Mat_Env_Glass",     (0.05, 0.11, 0.15, 1.0), 0.36, 0.10, 0.90),
        ("Mat_Env_Steel",     (0.17, 0.18, 0.20, 1.0), 0.82, 0.42, 0.58),
    ])
    m = HDEnvModeler(bmesh, Euler, Matrix, Vector)

    # Core building envelope: 1100 x 830 cm; ground arcade & projecting balconies push bounds to ~13.0m x 10.5m x 14.2m
    w, d = 1100.0, 830.0
    z0 = 32.0        # Top of ground plinth
    gf_h = 300.0     # Ground-floor shopfront arcade height
    uf_h = 250.0     # Each of 3 upper stories
    z_gf_top = z0 + gf_h                 # 332 cm
    z_roof = z_gf_top + 3.0 * uf_h       # 1082 cm

    # 1. Ground concrete plinth + entrance steps
    m.add_box(0.0, 0.0, z0 * 0.5, w + 80.0, d + 120.0, z0, MAT_CONC)
    m.add_box(0.0, -d * 0.5 - 78.0, 12.0, 310.0, 48.0, 24.0, MAT_CONC)
    m.add_box(0.0, -d * 0.5 - 98.0, 6.0, 324.0, 28.0, 12.0, MAT_CONC)

    # 2. Ground-floor recessed shopfront arcade core + exterior arcade piers
    m.add_box(0.0, 18.0, z0 + gf_h * 0.5, w - 24.0, d - 68.0, gf_h, MAT_CONC)
    # Recessed front (-Y) arcade piers forming colonnade bays
    pier_xs = (-525.0, -320.0, -140.0, 140.0, 320.0, 525.0)
    for px in pier_xs:
        m.add_box(px, -d * 0.5 + 18.0, z0 + gf_h * 0.5, 48.0, 44.0, gf_h, MAT_CONC)
        m.add_box(px, -d * 0.5 + 18.0, z0 + 22.0, 58.0, 54.0, 44.0, MAT_CONC)
        m.add_box(px, -d * 0.5 + 18.0, z_gf_top - 18.0, 58.0, 54.0, 36.0, MAT_CONC)
    # Arcade lintel beam along front
    m.add_box(0.0, -d * 0.5 + 18.0, z_gf_top - 22.0, w, 46.0, 44.0, MAT_CONC)

    # Recessed central double doorway (-Y) with steel framing, transom & handles
    door_y = -d * 0.5 + 32.0
    m.add_box(0.0, door_y, z0 + 135.0, 236.0, 18.0, 270.0, MAT_STEEL)
    for dx in (-54.0, 54.0):
        m.add_box(dx, door_y - 3.0, z0 + 112.0, 92.0, 10.0, 200.0, MAT_GLASS)
        m.add_box(dx - (32.0 if dx > 0 else -32.0), door_y - 11.0, z0 + 106.0, 5.0, 6.0, 34.0, MAT_STEEL)
    m.add_box(0.0, door_y - 3.0, z0 + 240.0, 210.0, 10.0, 34.0, MAT_GLASS)

    # Flanking recessed shopfront display windows (-Y) + angled ribbed storefront awning
    for side in (-1.0, 1.0):
        sx_bay = side * 242.0
        m.add_box(sx_bay, door_y - 1.0, z0 + 148.0, 148.0, 16.0, 196.0, MAT_STEEL)
        m.add_box(sx_bay, door_y - 3.0, z0 + 148.0, 134.0, 10.0, 180.0, MAT_GLASS)
        m.add_box(sx_bay, door_y - 5.0, z0 + 195.0, 136.0, 10.0, 6.0, MAT_STEEL)
        m.add_box(sx_bay, door_y - 5.0, z0 + 148.0, 6.0, 10.0, 182.0, MAT_STEEL)
        # Outer ground-floor side bays
        sx_out = side * 422.0
        m.add_box(sx_out, door_y - 1.0, z0 + 158.0, 152.0, 16.0, 176.0, MAT_STEEL)
        m.add_box(sx_out, door_y - 3.0, z0 + 158.0, 138.0, 10.0, 160.0, MAT_GLASS)
        m.add_box(sx_out, door_y - 5.0, z0 + 158.0, 6.0, 10.0, 162.0, MAT_STEEL)

    # Central + flanking storefront awnings projecting along -Y
    m.add_box(0.0, -d * 0.5 - 46.0, z0 + 278.0, 620.0, 102.0, 12.0, MAT_STEEL, rx=16.0)
    for ax in range(-280, 281, 70):
        m.add_box(ax, -d * 0.5 - 46.0, z0 + 283.0, 8.0, 102.0, 6.0, MAT_CONC, rx=16.0)
        m.add_strut((ax, -d * 0.5 + 8.0, z0 + 245.0), (ax, -d * 0.5 - 82.0, z0 + 266.0), 3.0, 2.5, 6, MAT_STEEL)

    # 3. Three upper stories of weathered stucco/brick + concrete stringcourses & corner pilasters
    m.add_box(0.0, 0.0, z_gf_top + 1.5 * uf_h, w, d, 3.0 * uf_h, MAT_WALL)
    for s in range(4):
        zs = z_gf_top + s * uf_h
        m.add_box(0.0, 0.0, zs, w + 26.0, d + 26.0, 26.0, MAT_CONC)
    # Corner concrete pilasters + mid-facade vertical piers
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            m.add_box(sx * (w * 0.5 - 12.0), sy * (d * 0.5 - 12.0), z_gf_top + 1.5 * uf_h, 46.0, 46.0, 3.0 * uf_h, MAT_CONC)
    for px in (-210.0, 210.0):
        for sy in (-1.0, 1.0):
            m.add_box(px, sy * (d * 0.5 + 4.0), z_gf_top + 1.5 * uf_h, 34.0, 22.0, 3.0 * uf_h, MAT_CONC)

    # Helper: deeply recessed multi-pane window + sill + lintel + shutters
    def add_hd_window(cx: float, cy: float, cz: float, facing: str, win_w: float, win_h: float, with_shutters: bool):
        is_y = facing in ("Y+", "Y-")
        sgn = 1.0 if facing in ("X+", "Y+") else -1.0
        # Recessed casing (top/bottom/left/right jambs creating deep reveal)
        jamb_t = 10.0
        depth = 22.0
        if is_y:
            m.add_box(cx, cy + sgn * 2.0, cz - win_h * 0.5 - 7.0, win_w + 30.0, depth + 12.0, 14.0, MAT_CONC)  # Sill
            m.add_box(cx, cy + sgn * 1.0, cz + win_h * 0.5 + 8.0, win_w + 26.0, depth + 8.0, 16.0, MAT_CONC)   # Lintel
            for jx in (-win_w * 0.5 - jamb_t * 0.5, win_w * 0.5 + jamb_t * 0.5):
                m.add_box(cx + jx, cy, cz, jamb_t, depth, win_h, MAT_CONC)
            # Dark recessed glass + steel cross-mullions
            gy = cy - sgn * 6.0
            m.add_box(cx, gy, cz, win_w, 6.0, win_h, MAT_GLASS)
            m.add_box(cx, gy + sgn * 2.0, cz, 5.0, 8.0, win_h, MAT_STEEL)
            m.add_box(cx, gy + sgn * 2.0, cz + win_h * 0.14, win_w, 8.0, 5.0, MAT_STEEL)
            m.add_box(cx, gy + sgn * 2.0, cz - win_h * 0.22, win_w, 8.0, 4.0, MAT_STEEL)
            if with_shutters:
                sw = 34.0
                for side_s in (-1.0, 1.0):
                    sh_x = cx + side_s * (win_w * 0.5 + sw * 0.5 + 14.0)
                    m.add_box(sh_x, cy + sgn * 8.0, cz, sw, 6.0, win_h + 6.0, MAT_STEEL)
                    for lz in (-win_h * 0.3, -win_h * 0.1, win_h * 0.1, win_h * 0.3):
                        m.add_box(sh_x, cy + sgn * 11.0, cz + lz, sw - 6.0, 4.0, 4.0, MAT_WALL)
        else:
            m.add_box(cx + sgn * 2.0, cy, cz - win_h * 0.5 - 7.0, depth + 12.0, win_w + 30.0, 14.0, MAT_CONC)
            m.add_box(cx + sgn * 1.0, cy, cz + win_h * 0.5 + 8.0, depth + 8.0, win_w + 26.0, 16.0, MAT_CONC)
            for jy in (-win_w * 0.5 - jamb_t * 0.5, win_w * 0.5 + jamb_t * 0.5):
                m.add_box(cx, cy + jy, cz, depth, jamb_t, win_h, MAT_CONC)
            gx = cx - sgn * 6.0
            m.add_box(gx, cy, cz, 6.0, win_w, win_h, MAT_GLASS)
            m.add_box(gx + sgn * 2.0, cy, cz, 8.0, 5.0, win_h, MAT_STEEL)
            m.add_box(gx + sgn * 2.0, cy, cz + win_h * 0.14, 8.0, win_w, 5.0, MAT_STEEL)
            if with_shutters:
                sw = 34.0
                for side_s in (-1.0, 1.0):
                    sh_y = cy + side_s * (win_w * 0.5 + sw * 0.5 + 14.0)
                    m.add_box(cx + sgn * 8.0, sh_y, cz, 6.0, sw, win_h + 6.0, MAT_STEEL)

    # Upper-floor windows + protruding wrought-iron balconies
    win_xs = (-410.0, -295.0, -90.0, 90.0, 295.0, 410.0)
    for s in range(3):
        zc = z_gf_top + (s + 0.5) * uf_h + 6.0
        for wx in win_xs:
            add_hd_window(wx, -d * 0.5, zc, "Y-", 96.0, 136.0, with_shutters=(abs(wx) < 200.0))
            add_hd_window(wx,  d * 0.5, zc, "Y+", 96.0, 136.0, with_shutters=(abs(wx) < 200.0))
        for wy in (-240.0, 0.0, 240.0):
            add_hd_window(-w * 0.5, wy, zc, "X-", 102.0, 136.0, with_shutters=True)
            add_hd_window( w * 0.5, wy, zc, "X+", 102.0, 136.0, with_shutters=True)

        # Protruding wrought-iron balconies on front (-Y), rear (+Y), and sides (+/-X)
        zb = z_gf_top + s * uf_h + 12.0
        for sy_sgn in (-1.0, 1.0):
            for bx in (-370.0, 370.0):
                cy_bal = sy_sgn * (d * 0.5 + 54.0)
                bw, bd = 264.0, 108.0
                m.add_box(bx, cy_bal, zb, bw, bd, 16.0, MAT_CONC)
                # Under-slab steel brackets
                for kx in (-95.0, 95.0):
                    m.add_strut((bx + kx, sy_sgn * d * 0.5, zb - 34.0), (bx + kx, sy_sgn * (d * 0.5 + 96.0), zb - 8.0), 3.5, 3.0, 6, MAT_STEEL)
                # Wrought-iron top & bottom rails + balusters
                ry_front = cy_bal + sy_sgn * (bd * 0.5 - 5.0)
                m.add_box(bx, ry_front, zb + 96.0, bw - 8.0, 6.0, 6.0, MAT_STEEL)
                m.add_box(bx, ry_front, zb + 16.0, bw - 8.0, 5.0, 5.0, MAT_STEEL)
                for px_off in range(-120, 121, 30):
                    m.add_box(bx + px_off, ry_front, zb + 56.0, 4.0, 4.0, 82.0, MAT_STEEL)
                for sx_end in (-1.0, 1.0):
                    rx_side = bx + sx_end * (bw * 0.5 - 5.0)
                    m.add_box(rx_side, cy_bal, zb + 96.0, 6.0, bd, 6.0, MAT_STEEL)
                    m.add_box(rx_side, cy_bal, zb + 16.0, 5.0, bd, 5.0, MAT_STEEL)
                    for py_off in (-32.0, 0.0, 32.0):
                        m.add_box(rx_side, cy_bal + py_off, zb + 56.0, 4.0, 4.0, 82.0, MAT_STEEL)
        # Side Juliet/protruding balconies on middle floor to establish ~13.0m X span
        if s == 1:
            for sx_sgn in (-1.0, 1.0):
                cx_bal = sx_sgn * (w * 0.5 + 50.0)
                m.add_box(cx_bal, 0.0, zb, 100.0, 240.0, 16.0, MAT_CONC)
                rx_out = cx_bal + sx_sgn * 44.0
                m.add_box(rx_out, 0.0, zb + 94.0, 6.0, 232.0, 6.0, MAT_STEEL)
                for py_off in range(-105, 106, 30):
                    m.add_box(rx_out, py_off, zb + 54.0, 4.0, 4.0, 82.0, MAT_STEEL)
                for sy_end in (-1.0, 1.0):
                    m.add_box(cx_bal, sy_end * 116.0, zb + 94.0, 106.0, 6.0, 6.0, MAT_STEEL)
                    for px_off in (-30.0, 0.0, 30.0):
                        m.add_box(cx_bal + px_off, sy_end * 116.0, zb + 54.0, 4.0, 4.0, 82.0, MAT_STEEL)

    # 4. Cornice roof parapet + coping stones
    m.add_box(0.0, 0.0, z_roof + 14.0, w + 48.0, d + 48.0, 22.0, MAT_CONC)
    par_h = 74.0
    par_t = 30.0
    m.add_box(0.0, -d * 0.5 + par_t * 0.5, z_roof + 25.0 + par_h * 0.5, w, par_t, par_h, MAT_CONC)
    m.add_box(0.0,  d * 0.5 - par_t * 0.5, z_roof + 25.0 + par_h * 0.5, w, par_t, par_h, MAT_CONC)
    m.add_box(-w * 0.5 + par_t * 0.5, 0.0, z_roof + 25.0 + par_h * 0.5, par_t, d - 2 * par_t, par_h, MAT_CONC)
    m.add_box( w * 0.5 - par_t * 0.5, 0.0, z_roof + 25.0 + par_h * 0.5, par_t, d - 2 * par_t, par_h, MAT_CONC)
    m.add_box(0.0, -d * 0.5 + par_t * 0.5, z_roof + 25.0 + par_h + 7.0, w + 16.0, par_t + 12.0, 14.0, MAT_CONC)
    m.add_box(0.0,  d * 0.5 - par_t * 0.5, z_roof + 25.0 + par_h + 7.0, w + 16.0, par_t + 12.0, 14.0, MAT_CONC)
    m.add_box(-w * 0.5 + par_t * 0.5, 0.0, z_roof + 25.0 + par_h + 7.0, par_t + 12.0, d - 2 * par_t, 14.0, MAT_CONC)
    m.add_box( w * 0.5 - par_t * 0.5, 0.0, z_roof + 25.0 + par_h + 7.0, par_t + 12.0, d - 2 * par_t, 14.0, MAT_CONC)

    # 5. Rooftop elevator penthouse (~14.2m total height), dual HVAC condensers, water tank & satellite dish
    z_slab = z_roof + 25.0
    m.add_box(-260.0, 80.0, z_slab + 95.0, 290.0, 240.0, 190.0, MAT_WALL)
    m.add_box(-260.0, 80.0, z_slab + 198.0, 316.0, 266.0, 20.0, MAT_CONC)
    m.add_box(-112.0, 80.0, z_slab + 92.0, 10.0, 88.0, 178.0, MAT_STEEL)  # Penthouse steel service door

    # Dual HVAC AC condenser boxes
    for hy in (-135.0, 10.0):
        hx = 210.0
        m.add_box(hx, hy, z_slab + 48.0, 128.0, 84.0, 96.0, MAT_STEEL)
        m.add_box(hx, hy, z_slab + 4.0, 140.0, 96.0, 12.0, MAT_CONC)
        m.add_cyl(hx + 66.0, hy - 18.0, z_slab + 52.0, 26.0, 26.0, 8.0, 14, MAT_CONC, ry=90.0)
        m.add_cyl(hx + 66.0, hy + 20.0, z_slab + 52.0, 22.0, 22.0, 8.0, 14, MAT_CONC, ry=90.0)
        m.add_box(hx + 68.0, hy - 18.0, z_slab + 52.0, 4.0, 44.0, 6.0, MAT_STEEL)
        m.add_box(hx + 68.0, hy - 18.0, z_slab + 52.0, 4.0, 6.0, 44.0, MAT_STEEL)

    # Rooftop water tank on steel frame
    tx, ty = 280.0, 210.0
    for dx_l in (-52.0, 52.0):
        for dy_l in (-52.0, 52.0):
            m.add_box(tx + dx_l, ty + dy_l, z_slab + 42.0, 10.0, 10.0, 84.0, MAT_STEEL)
    m.add_box(tx, ty, z_slab + 82.0, 130.0, 130.0, 10.0, MAT_STEEL)
    m.add_cyl(tx, ty, z_slab + 150.0, 64.0, 64.0, 126.0, 16, MAT_STEEL)
    m.add_cyl(tx, ty, z_slab + 216.0, 68.0, 18.0, 16.0, 16, MAT_STEEL)
    m.add_cyl(tx, ty, z_slab + 115.0, 66.0, 66.0, 6.0, 16, MAT_CONC)
    m.add_cyl(tx, ty, z_slab + 175.0, 66.0, 66.0, 6.0, 16, MAT_CONC)

    # Angled satellite dish & comms mast on penthouse roof
    m.add_cyl(-260.0, 80.0, z_slab + 225.0, 8.0, 7.0, 42.0, 10, MAT_STEEL)
    m.add_parabolic_dish(-250.0, 80.0, z_slab + 258.0, 46.0, 18.0, 16, 4, MAT_CONC, MAT_STEEL, ry=-32.0, rz=-40.0)
    m.add_cyl(-365.0, 160.0, z_slab + 265.0, 3.5, 1.5, 118.0, 8, MAT_STEEL)

    return m.finalize(bpy, "SM_WW3_Env_UrbanApt_HD", mats)


# ==============================================================================
# ASSET 2: SM_WW3_Env_PineTree_HD (~4.8m wide x 10.6m tall, z_min=0.0)
# ==============================================================================
def build_pine_tree_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Realistic Multi-Tier Boreal Conifer Pine / Spruce Tree (NOT a cone — rich sculpted tiered boughs)."""
    MAT_BARK, MAT_NEEDLE = 0, 1
    mats = _create_materials(bpy, [
        ("Mat_Env_Bark",        (0.22, 0.15, 0.10, 1.0), 0.00, 0.92, 0.22),
        ("Mat_Env_PineFoliage", (0.09, 0.19, 0.09, 1.0), 0.00, 0.78, 0.28),
    ])
    m = HDEnvModeler(bmesh, Euler, Matrix, Vector)

    # 1. Sculpted tapered gnarled bark trunk with subtle organic curve & 5 buttress root spurs (z=0..1040)
    trunk_stations = [
        (  0.0,   0.0,   0.0, 29.0, 1.24),
        ( 45.0,   2.0,  -1.0, 22.0, 1.12),
        (160.0,   6.0,  -3.0, 19.0, 1.04),
        (320.0,  11.0,   4.0, 16.5, 1.02),
        (500.0,   4.0,  10.0, 13.5, 1.02),
        (680.0,  -6.0,   6.0, 10.0, 1.00),
        (840.0,  -3.0,  -2.0,  6.5, 1.00),
        (960.0,   0.0,   0.0,  3.5, 1.00),
        (1035.0,  0.0,   0.0,  1.2, 1.00),
    ]
    n_t = 12
    trunk_rings = []
    for z, ox, oy, rad, flare in trunk_stations:
        ring = []
        for i in range(n_t):
            a = (2.0 * math.pi * i) / n_t
            bump = 1.0 + 0.08 * math.sin(a * 5.0 + z * 0.03)
            r_eff = rad * bump * (flare if i % 2 == 0 and z < 60.0 else 1.0)
            ring.append((ox + math.cos(a) * r_eff, oy + math.sin(a) * r_eff, z))
        trunk_rings.append(ring)
    m.add_loft_pts(trunk_rings, MAT_BARK, cap_start=True, cap_end=True, smooth=True)

    # 5 root flare spurs grounded cleanly at z=0.0
    for ri in range(5):
        ang = (2.0 * math.pi * ri) / 5.0 + 0.25
        ca, sa = math.cos(ang), math.sin(ang)
        pts_root = [
            (ca * 58.0, sa * 58.0, 3.0),
            (ca * 36.0, sa * 36.0, 22.0),
            (ca * 16.0, sa * 16.0, 56.0),
        ]
        m.add_tube_path(pts_root, [5.5, 9.5, 13.5], 7, MAT_BARK, smooth=True)

    # Helper: add one realistic sculpted spruce needle bough spray along local +X then rotated into world
    def add_spruce_bough(
        base_pt: Tuple[float, float, float], yaw_deg: float, droop_deg: float,
        length: float, width: float, branch_r: float,
    ) -> None:
        bx, by, bz = base_pt
        yaw_r = math.radians(yaw_deg)
        droop_r = math.radians(droop_deg)
        # Direction unit vector in world
        dx_h, dy_h = math.cos(yaw_r), math.sin(yaw_r)
        tx, ty = -dy_h, dx_h  # lateral tangent

        def bough_pt(u: float, lat: float, dz_off: float) -> Tuple[float, float, float]:
            # Subtle S-droop: dips down mid-span then turns gently upward at tip
            arc_z = -math.sin(droop_r) * (u * length) + 0.14 * length * (u * u * (u - 0.5))
            dist = math.cos(droop_r) * (u * length)
            return (
                bx + dx_h * dist + tx * lat,
                by + dy_h * dist + ty * lat,
                bz + arc_z + dz_off,
            )

        # Woody sub-branch spine
        spine_pts = [bough_pt(u, 0.0, 0.0) for u in (0.0, 0.35, 0.70, 0.96)]
        m.add_tube_path(spine_pts, [branch_r, branch_r * 0.72, branch_r * 0.45, branch_r * 0.18], 5, MAT_BARK, smooth=True)

        # 3 layered sculpted needle-pad lofted sprays along the bough + 2 angled lateral branchlets
        # Main bough needle foliage loft (hexagonal curved frond profile with upturned edges & central ridge)
        stations = []
        for u, w_frac, th in (
            (0.16, 0.45, 7.0),
            (0.36, 0.92, 12.0),
            (0.62, 1.00, 11.0),
            (0.86, 0.62, 7.5),
            (1.03, 0.14, 2.5),
        ):
            hw = width * 0.5 * w_frac
            ring = [
                bough_pt(u, 0.0, th * 0.85),        # Top ridge
                bough_pt(u, hw * 0.65, th * 0.30),  # Right shoulder
                bough_pt(u, hw, -th * 0.25),        # Right needle edge
                bough_pt(u, 0.0, -th * 0.65),       # Bottom keel
                bough_pt(u, -hw, -th * 0.25),       # Left needle edge
                bough_pt(u, -hw * 0.65, th * 0.30), # Left shoulder
            ]
            stations.append(ring)
        m.add_loft_pts(stations, MAT_NEEDLE, cap_start=True, cap_end=True, smooth=False)

        # Left & right feathered sub-branch needle sprays splayed at +-36 deg
        for side_s in (-1.0, 1.0):
            sub_origin = bough_pt(0.38, side_s * width * 0.12, -2.0)
            sub_yaw = yaw_deg + side_s * 38.0
            sy_r = math.radians(sub_yaw)
            sdx, sdy = math.cos(sy_r), math.sin(sy_r)
            stx, sty = -sdy, sdx
            sub_len = length * 0.48
            sub_w = width * 0.52
            sub_rings = []
            for su, sw_f, sth in ((0.0, 0.35, 5.0), (0.45, 1.0, 8.5), (0.82, 0.65, 5.5), (1.0, 0.12, 2.0)):
                shw = sub_w * 0.5 * sw_f
                dist_s = su * sub_len
                sz_s = -math.sin(droop_r * 0.85) * dist_s
                cx_s, cy_s, cz_s = sub_origin[0] + sdx * dist_s, sub_origin[1] + sdy * dist_s, sub_origin[2] + sz_s
                sub_rings.append([
                    (cx_s, cy_s, cz_s + sth * 0.7),
                    (cx_s + stx * shw, cy_s + sty * shw, cz_s - sth * 0.2),
                    (cx_s, cy_s, cz_s - sth * 0.5),
                    (cx_s - stx * shw, cy_s - sty * shw, cz_s - sth * 0.2),
                ])
            m.add_loft_pts(sub_rings, MAT_NEEDLE, cap_start=True, cap_end=True, smooth=False)

    # 2. 7 organically rotated, drooping tiered whorl layers (widest ~4.8m at lower tiers)
    tiers = [
        # (z_attach, n_boughs, bough_len, bough_w, droop_deg, rot_offset, branch_r)
        (215.0, 8, 252.0, 114.0, 21.0,  12.0, 5.0),
        (335.0, 8, 248.0, 110.0, 19.0,  37.0, 4.6),
        (465.0, 8, 208.0,  98.0, 17.0,  64.0, 4.2),
        (595.0, 7, 172.0,  86.0, 14.0,  28.0, 3.6),
        (715.0, 7, 138.0,  72.0, 11.0,  55.0, 3.1),
        (825.0, 6, 104.0,  58.0,  7.0,  18.0, 2.5),
        (925.0, 5,  72.0,  44.0,  3.0,  49.0, 2.0),
    ]
    for tier_idx, (tz, n_boughs, b_len, b_w, droop, rot_off, b_r) in enumerate(tiers):
        # Interpolate trunk lateral offset near tz
        t_frac = min(1.0, tz / 1000.0)
        ox = 8.0 * math.sin(t_frac * math.pi * 1.4)
        oy = 6.0 * math.sin(t_frac * math.pi * 1.8)
        for bi in range(n_boughs):
            yaw = rot_off + (360.0 * bi) / n_boughs + 7.5 * math.sin(bi * 2.3 + tier_idx)
            z_jit = 14.0 * math.sin(bi * 1.9 + tier_idx * 1.3)
            len_jit = b_len * (0.90 + 0.14 * math.cos(bi * 2.1 + tier_idx))
            droop_jit = droop + 4.0 * math.sin(bi * 1.7)
            add_spruce_bough((ox, oy, tz + z_jit), yaw, droop_jit, len_jit, b_w, b_r)

    # 3. Sculpted conifer leader crown tip (z ~ 975 .. 1060 cm)
    for ci in range(4):
        add_spruce_bough((0.0, 0.0, 990.0 + ci * 10.0), ci * 90.0 + 25.0, -28.0, 44.0, 28.0, 1.4)
    crown_rings = [
        [( 14.0,   0.0, 1005.0), (0.0,  14.0, 1005.0), (-14.0,   0.0, 1005.0), (0.0, -14.0, 1005.0)],
        [( 10.0,   0.0, 1032.0), (0.0,  10.0, 1032.0), (-10.0,   0.0, 1032.0), (0.0, -10.0, 1032.0)],
        [(  2.5,   0.0, 1060.0), (0.0,   2.5, 1060.0), ( -2.5,   0.0, 1060.0), (0.0,  -2.5, 1060.0)],
    ]
    m.add_loft_pts(crown_rings, MAT_NEEDLE, cap_start=True, cap_end=True, smooth=False)

    return m.finalize(bpy, "SM_WW3_Env_PineTree_HD", mats)


# ==============================================================================
# ASSET 3: SM_WW3_Env_PalmTree_HD (~5.4m canopy spread x 9.8m tall, z_min=0.0)
# ==============================================================================
def build_palm_tree_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Realistic Arid / Coastal Date Palm Tree with curved segmented trunk, dates & 14 arched fronds."""
    MAT_BARK, MAT_FROND = 0, 1
    mats = _create_materials(bpy, [
        ("Mat_Env_Bark",        (0.34, 0.25, 0.17, 1.0), 0.00, 0.90, 0.22),
        ("Mat_Env_PineFoliage", (0.16, 0.28, 0.11, 1.0), 0.00, 0.72, 0.30),
    ])
    m = HDEnvModeler(bmesh, Euler, Matrix, Vector)

    # 1. Root bole grounded at z=0.0 + gently curved 28-segment ringed fibrous palm trunk
    m.add_cyl(0.0, 0.0, 16.0, 42.0, 32.0, 32.0, 14, MAT_BARK, smooth=True)
    for ri in range(6):
        ra = (2.0 * math.pi * ri) / 6.0
        m.add_strut((math.cos(ra) * 50.0, math.sin(ra) * 50.0, 3.0), (math.cos(ra) * 26.0, math.sin(ra) * 26.0, 34.0), 5.0, 8.0, 6, MAT_BARK)

    def trunk_center(t: float) -> Tuple[float, float, float]:
        # Graceful natural curve peaking laterally around mid-trunk then rising cleanly to crown
        cx = 58.0 * math.sin(t * math.pi * 0.92) + 18.0 * t
        cy = -22.0 * math.sin(t * math.pi * 1.1)
        cz = 24.0 + t * 845.0
        return (cx, cy, cz)

    n_rings = 28
    seg_h = 845.0 / n_rings
    for i in range(n_rings):
        t0 = i / float(n_rings)
        t1 = (i + 1) / float(n_rings)
        p0 = Vector(trunk_center(t0))
        p1 = Vector(trunk_center(t1))
        diff = p1 - p0
        mid = 0.5 * (p0 + p1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        r_base = 25.0 * (1.0 - 0.36 * t0)
        r_flare = r_base * 1.16  # Flared leaf-scar collar at top of every trunk ring
        res = bmesh.ops.create_cone(
            m.bm, cap_ends=True, cap_tris=False, segments=12,
            radius1=r_base, radius2=r_flare, depth=seg_h * 1.08,
        )
        m._tag_verts(res["verts"], MAT_BARK, Matrix.Translation(mid) @ rot, smooth=True)

    crown_pt = trunk_center(1.0)
    cx_c, cy_c, cz_c = crown_pt
    # Fibrous palm crown shaft bulb
    m.add_cyl(cx_c, cy_c, cz_c + 22.0, 21.0, 25.0, 48.0, 12, MAT_BARK, smooth=True)

    # 2. Hanging date fruit clusters beneath crown
    for di in range(4):
        da = (2.0 * math.pi * di) / 4.0 + 0.4
        dx_d, dy_d = math.cos(da), math.sin(da)
        stalk = [
            (cx_c + dx_d * 14.0, cy_c + dy_d * 14.0, cz_c + 10.0),
            (cx_c + dx_d * 34.0, cy_c + dy_d * 34.0, cz_c - 6.0),
            (cx_c + dx_d * 42.0, cy_c + dy_d * 42.0, cz_c - 42.0),
        ]
        m.add_tube_path(stalk, [2.8, 2.2, 1.5], 5, MAT_BARK, smooth=True)
        for fi in range(4):
            fz = cz_c - 24.0 - fi * 9.0
            fa = da + (fi - 1.5) * 0.25
            m.add_sphere(cx_c + math.cos(fa) * 40.0, cy_c + math.sin(fa) * 40.0, fz, 7.5, 8, 6, MAT_BARK, sz=1.5)

    # 3. 14 gracefully arched radial multi-segment palm frond plumes (~5.4m canopy spread, ~9.8m height)
    def add_palm_frond(yaw_deg: float, elev_deg: float, droop_strength: float, frond_len: float, max_w: float) -> None:
        yaw_r = math.radians(yaw_deg)
        dx, dy = math.cos(yaw_r), math.sin(yaw_r)
        tx, ty = -dy, dx

        n_seg = 9
        spine_pts = []
        spine_radii = []
        # Build spine curve from crown outward
        for si in range(n_seg + 1):
            u = si / float(n_seg)
            ang = math.radians(elev_deg) - droop_strength * (u ** 1.45)
            # Integrate radial & vertical steps smoothly
            r_dist = frond_len * (u * math.cos(math.radians(elev_deg) * (1.0 - 0.55 * u)))
            # Parabolic arch height: rises initially at elev_deg, then arcs downward under weight
            z_off = frond_len * (math.sin(math.radians(elev_deg)) * u - 0.52 * droop_strength * (u * u))
            px = cx_c + dx * r_dist
            py = cy_c + dy * r_dist
            pz = cz_c + 34.0 + z_off
            spine_pts.append((px, py, pz))
            spine_radii.append(max(1.0, 3.6 * (1.0 - 0.72 * u)))

        m.add_tube_path(spine_pts, spine_radii, 5, MAT_BARK, smooth=True)

        # Leaflets along segments 1..n_seg: paired V-shaped arched pinnae blades on both sides
        for si in range(1, n_seg):
            u = si / float(n_seg)
            p_cur = Vector(spine_pts[si])
            p_nxt = Vector(spine_pts[si + 1])
            fwd = (p_nxt - p_cur).normalized()
            lat = Vector((tx, ty, 0.0))
            envelope = math.sin(math.pi * min(1.0, max(0.08, (u - 0.06) / 0.94)))
            blade_w = max_w * (0.35 + 0.65 * envelope)
            blade_chord = (frond_len / n_seg) * 0.88

            for side_s in (-1.0, 1.0):
                # Subdivide each side leaflet blade into base -> mid-arch -> drooping tip
                p0 = p_cur
                p1 = p_cur + fwd * (blade_chord * 0.25) + lat * (side_s * blade_w * 0.52) + Vector((0.0, 0.0, 6.0))
                p2 = p_cur + fwd * (blade_chord * 0.52) + lat * (side_s * blade_w * 0.95) - Vector((0.0, 0.0, 14.0 + 12.0 * u))
                p3 = p_cur + fwd * (blade_chord * 0.62) + lat * (side_s * blade_w * 1.02) - Vector((0.0, 0.0, 22.0 + 16.0 * u))
                half_c = fwd * (blade_chord * 0.42)
                ring_a = [p0 - half_c * 0.5, p0 + half_c * 0.5, p1 + half_c * 0.45, p1 - half_c * 0.45]
                ring_b = [p1 - half_c * 0.45, p1 + half_c * 0.45, p2 + half_c * 0.22, p2 - half_c * 0.22]
                ring_c = [p2 - half_c * 0.22, p2 + half_c * 0.22, p3]
                for quad in (ring_a, ring_b, ring_c):
                    vs = [m.bm.verts.new((pt.x, pt.y, pt.z)) for pt in quad]
                    f = m.bm.faces.new(vs if side_s > 0 else list(reversed(vs)))
                    f.material_index = MAT_FROND
                    f.smooth = False
                    # Give leaflet real solid thin underside thickness? Keep clean double-sided or thin wedge:
                    # Add slight ridge thickness so backfaces aren't invisible in single-sided UE5 shaders!
                    vs_back = [m.bm.verts.new((pt.x, pt.y, pt.z - 1.8)) for pt in quad]
                    fb = m.bm.faces.new(list(reversed(vs_back)) if side_s > 0 else vs_back)
                    fb.material_index = MAT_FROND
                    fb.smooth = False

    # 5 upper arching crown fronds + 9 sweeping outer fronds = 14 plumes total
    for i in range(5):
        add_palm_frond(yaw_deg=i * 72.0 + 18.0, elev_deg=60.0, droop_strength=0.90, frond_len=205.0, max_w=46.0)
    for i in range(9):
        add_palm_frond(yaw_deg=i * 40.0 + 6.0, elev_deg=34.0 + (i % 2) * 8.0, droop_strength=1.18, frond_len=288.0, max_w=54.0)

    return m.finalize(bpy, "SM_WW3_Env_PalmTree_HD", mats)


# ==============================================================================
# ASSET 4: SM_WW3_Env_TacticalFOB_HD (~8.4m x 7.2m x 4.2m tall, z_min=0.0)
# ==============================================================================
def build_tactical_fob_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Warfare Hesco Bastion Military Checkpoint / FOB Post."""
    MAT_HESCO, MAT_CONC, MAT_STEEL, MAT_TARP = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Env_Hesco",     (0.58, 0.50, 0.36, 1.0), 0.00, 0.92, 0.20),
        ("Mat_Env_Concrete",  (0.42, 0.43, 0.43, 1.0), 0.02, 0.86, 0.30),
        ("Mat_Env_Steel",     (0.21, 0.22, 0.24, 1.0), 0.84, 0.40, 0.60),
        ("Mat_Env_UrbanWall", (0.47, 0.42, 0.31, 1.0), 0.00, 0.82, 0.26),
    ])
    m = HDEnvModeler(bmesh, Euler, Matrix, Vector)

    # 1. Concrete tactical FOB apron slab (~8.4m x 7.2m)
    m.add_box(0.0, 0.0, 7.0, 840.0, 720.0, 14.0, MAT_CONC)
    # Beveled concrete entry curb ramps on front (-Y)
    m.add_box(-160.0, -342.0, 10.0, 260.0, 36.0, 20.0, MAT_CONC)
    m.add_box( 160.0, -342.0, 10.0, 260.0, 36.0, 20.0, MAT_CONC)

    # Helper: modular Hesco gabion bastion cell (geotextile sand fill + welded wire mesh frame)
    def add_hesco_cell(cx: float, cy: float, z_bot: float, sx: float, sy: float, sz: float) -> None:
        m.add_box(cx, cy, z_bot + sz * 0.48, sx - 3.0, sy - 3.0, sz * 0.96, MAT_HESCO)
        # Pillowed packed-sand top mound
        m.add_frustum(cx, cy, z_bot + sz * 0.94, sx - 8.0, sy - 8.0, sx * 0.65, sy * 0.65, sz * 0.09, MAT_HESCO)
        # Welded steel mesh cage frame (vertical corner posts + mid ribs + 3 horizontal wire bands)
        for dx_s in (-sx * 0.5, sx * 0.5):
            for dy_s in (-sy * 0.5, sy * 0.5):
                m.add_box(cx + dx_s, cy + dy_s, z_bot + sz * 0.5, 4.0, 4.0, sz, MAT_STEEL)
        for hz in (z_bot + sz * 0.25, z_bot + sz * 0.55, z_bot + sz * 0.85):
            m.add_box(cx, cy - sy * 0.5, hz, sx + 2.0, 3.0, 3.0, MAT_STEEL)
            m.add_box(cx, cy + sy * 0.5, hz, sx + 2.0, 3.0, 3.0, MAT_STEEL)
            m.add_box(cx - sx * 0.5, cy, hz, 3.0, sy + 2.0, 3.0, MAT_STEEL)
            m.add_box(cx + sx * 0.5, cy, hz, 3.0, sy + 2.0, 3.0, MAT_STEEL)

    # 2. U-shaped perimeter of modular Hesco bastion cells (left X-, back Y+, right X+, plus front guard wings)
    cell_w, cell_h = 122.0, 156.0
    # Back wall (+Y = +280): 6 cells across X = -305 .. +305
    for i in range(6):
        add_hesco_cell(-305.0 + i * 122.0, 280.0, 14.0, cell_w, 118.0, cell_h)
    # Left wall (-X = -340) & Right wall (+X = +340): 4 cells each
    for j in range(4):
        yc = -205.0 + j * 122.0
        add_hesco_cell(-340.0, yc, 14.0, 118.0, cell_w, cell_h)
        add_hesco_cell( 340.0, yc, 14.0, 118.0, cell_w, cell_h)
    # Front-left & front-right checkpoint wing cells leaving central entry gap
    add_hesco_cell(-220.0, -255.0, 14.0, cell_w, 114.0, 128.0)
    add_hesco_cell( 220.0, -255.0, 14.0, cell_w, 114.0, 128.0)

    # 3. Coiled concertina razor-wire rings mounted along top of Hesco U-perimeter
    def add_concertina_run(p_start: Tuple[float, float], p_end: Tuple[float, float], z_base: float, n_coils: int) -> None:
        x0, y0 = p_start
        x1, y1 = p_end
        dx, dy = x1 - x0, y1 - y0
        run_len = math.hypot(dx, dy)
        yaw = math.degrees(math.atan2(dy, dx))
        # Support angle-iron pickets
        for pi in range(0, n_coils + 1, 4):
            t = pi / float(n_coils)
            px, py = x0 + dx * t, y0 + dy * t
            m.add_box(px, py, z_base + 24.0, 4.0, 4.0, 52.0, MAT_STEEL, rz=yaw)
        for ci in range(n_coils):
            t = (ci + 0.5) / float(n_coils)
            cx_r, cy_r = x0 + dx * t, y0 + dy * t
            # Alternating tilted rings forming authentic concertina cross-mesh silhouette
            tilt_y = 74.0 if (ci % 2 == 0) else 104.0
            m.add_torus_ring(cx_r, cy_r, z_base + 30.0, 26.0, 2.0, 14, 5, MAT_STEEL, ry=tilt_y, rz=yaw, smooth=False)

    add_concertina_run((-360.0, 280.0), (360.0, 280.0), 170.0, 18)
    add_concertina_run((-340.0, -250.0), (-340.0, 230.0), 170.0, 12)
    add_concertina_run(( 340.0, -250.0), ( 340.0, 230.0), 170.0, 12)

    # 4. Angled tubular steel frame supporting a taut desert camo canopy tarp
    # 4 corner steel posts inside the Hesco U-enclosure + roof trusses + catenary tarp
    posts = [(-245.0, -135.0, 255.0), (245.0, -135.0, 255.0), (245.0, 195.0, 288.0), (-245.0, 195.0, 288.0)]
    for px, py, pz_top in posts:
        m.add_cyl(px, py, 14.0 + (pz_top - 14.0) * 0.5, 6.5, 6.5, pz_top - 14.0, 10, MAT_STEEL)
        m.add_box(px, py, 18.0, 22.0, 22.0, 8.0, MAT_STEEL)  # Base flange plate
    # Perimeter eaves beams & central ridge truss
    for i in range(4):
        p0 = posts[i]
        p1 = posts[(i + 1) % 4]
        m.add_strut(p0, p1, 4.8, 4.8, 8, MAT_STEEL)
    m.add_strut((-245.0, 30.0, 298.0), (245.0, 30.0, 298.0), 5.0, 5.0, 8, MAT_STEEL)
    for px_t in (-245.0, 0.0, 245.0):
        m.add_strut((px_t, -135.0, 255.0), (px_t, 30.0, 298.0), 4.0, 4.0, 6, MAT_STEEL)
        m.add_strut((px_t,  195.0, 288.0), (px_t, 30.0, 298.0), 4.0, 4.0, 6, MAT_STEEL)
    # Corner knee braces
    for px, py, pz_top in posts:
        sx = -1.0 if px > 0 else 1.0
        sy = -1.0 if py > 30 else 1.0
        m.add_strut((px, py, pz_top - 52.0), (px + sx * 55.0, py, pz_top - 3.0), 3.2, 3.2, 6, MAT_STEEL)
        m.add_strut((px, py, pz_top - 52.0), (px, py + sy * 55.0, pz_top - 3.0), 3.2, 3.2, 6, MAT_STEEL)

    # Taut sculpted desert camo canopy tarp (7x7 grid membrane with slight ridge peak & natural edge sag)
    nx_g, ny_g = 9, 9
    tarp_top, tarp_bot = [], []
    for iy in range(ny_g):
        vy = iy / float(ny_g - 1)
        y = -152.0 + vy * 364.0
        row_t, row_b = [], []
        for ix in range(nx_g):
            vx = ix / float(nx_g - 1)
            x = -266.0 + vx * 532.0
            # Linear base slope from front (255) -> ridge (302) -> back (288)
            z_ridge = 256.0 + vy * 34.0 + (1.0 - abs(2.0 * vy - 1.0)) * 34.0
            sag = -9.0 * math.sin(math.pi * vx) * math.sin(math.pi * abs(2.0 * vy - 1.0))
            zt = z_ridge + sag
            row_t.append(m.bm.verts.new((x, y, zt)))
            row_b.append(m.bm.verts.new((x, y, zt - 3.5)))
        tarp_top.append(row_t)
        tarp_bot.append(row_b)
    for iy in range(ny_g - 1):
        for ix in range(nx_g - 1):
            ft = m.bm.faces.new((tarp_top[iy][ix], tarp_top[iy][ix + 1], tarp_top[iy + 1][ix + 1], tarp_top[iy + 1][ix]))
            ft.material_index = MAT_TARP
            ft.smooth = True
            fb = m.bm.faces.new((tarp_bot[iy][ix], tarp_bot[iy + 1][ix], tarp_bot[iy + 1][ix + 1], tarp_bot[iy][ix + 1]))
            fb.material_index = MAT_TARP
            fb.smooth = True
    # Stitch tarp perimeter thickness
    for ix in range(nx_g - 1):
        for row_idx, rev in ((0, False), (ny_g - 1, True)):
            q = (tarp_top[row_idx][ix], tarp_bot[row_idx][ix], tarp_bot[row_idx][ix + 1], tarp_top[row_idx][ix + 1])
            fe = m.bm.faces.new(list(reversed(q)) if rev else q)
            fe.material_index = MAT_TARP
    for iy in range(ny_g - 1):
        for col_idx, rev in ((0, True), (nx_g - 1, False)):
            q = (tarp_top[iy][col_idx], tarp_bot[iy][col_idx], tarp_bot[iy + 1][col_idx], tarp_top[iy + 1][col_idx])
            fe = m.bm.faces.new(list(reversed(q)) if rev else q)
            fe.material_index = MAT_TARP

    # 5. Sandbag gun emplacement (front-center firing position)
    for course in range(5):
        zc_sb = 21.0 + course * 16.0
        n_bags = 7
        for bi in range(n_bags):
            a = math.radians(-145.0 + (bi + 0.5 * (course % 2)) * (110.0 / n_bags))
            sx_b = 0.0 + math.cos(a) * 115.0
            sy_b = -195.0 + math.sin(a) * 76.0
            m.add_sphere(sx_b, sy_b, zc_sb, 20.0, 8, 6, MAT_HESCO, sx=1.35, sy=0.82, sz=0.48, rz=math.degrees(a) + 90.0, smooth=True)
    # Tripod pintle weapon mount behind sandbag arc
    m.add_cyl(0.0, -175.0, 74.0, 4.0, 3.5, 118.0, 8, MAT_STEEL)
    for la in (-150.0, -30.0, 90.0):
        lr = math.radians(la)
        m.add_strut((0.0, -175.0, 96.0), (math.cos(lr) * 34.0, -175.0 + math.sin(lr) * 34.0, 14.0), 2.5, 2.2, 6, MAT_STEEL)
    m.add_box(0.0, -182.0, 136.0, 16.0, 42.0, 14.0, MAT_STEEL)

    # 6. Tripod halogen floodlight mast + stacked wood/metal ammo crates + comms antenna (~4.2m tall)
    fx, fy = -185.0, 95.0
    for la in (30.0, 150.0, 270.0):
        lr = math.radians(la)
        m.add_strut((fx, fy, 118.0), (fx + math.cos(lr) * 52.0, fy + math.sin(lr) * 52.0, 14.0), 3.0, 2.5, 6, MAT_STEEL)
    m.add_cyl(fx, fy, 200.0, 4.2, 3.0, 340.0, 8, MAT_STEEL)
    m.add_box(fx, fy, 368.0, 92.0, 10.0, 10.0, MAT_STEEL)
    for lx in (-32.0, 32.0):
        m.add_box(fx + lx, fy - 12.0, 384.0, 34.0, 24.0, 26.0, MAT_STEEL, rx=18.0)
        m.add_box(fx + lx, fy - 24.0, 380.0, 28.0, 4.0, 20.0, MAT_TARP, rx=18.0)

    # Stacked ammo crates
    m.add_crate(160.0, 105.0, 14.0, 96.0, 64.0, 52.0, MAT_TARP, MAT_STEEL, rz=6.0)
    m.add_crate(168.0,  25.0, 14.0, 92.0, 62.0, 48.0, MAT_TARP, MAT_STEEL, rz=-12.0)
    m.add_crate(162.0,  96.0, 66.0, 74.0, 52.0, 42.0, MAT_TARP, MAT_STEEL, rz=-18.0)
    m.add_crate( 72.0, 118.0, 14.0, 68.0, 46.0, 44.0, MAT_STEEL, MAT_HESCO, rz=24.0)

    # Tactical field radio rack + 4.2m comms antenna mast
    ax, ay = 205.0, 170.0
    m.add_box(ax, ay, 56.0, 64.0, 48.0, 84.0, MAT_STEEL)
    m.add_cyl(ax + 18.0, ay + 12.0, 255.0, 4.0, 1.4, 330.0, 8, MAT_STEEL)
    for r_ang in (0.0, 90.0, 180.0, 270.0):
        rr = math.radians(r_ang)
        m.add_strut((ax + 18.0, ay + 12.0, 395.0), (ax + 18.0 + math.cos(rr) * 34.0, ay + 12.0 + math.sin(rr) * 34.0, 378.0), 1.0, 0.7, 5, MAT_STEEL)

    return m.finalize(bpy, "SM_WW3_Env_TacticalFOB_HD", mats)


# ==============================================================================
# ASSET 5: SM_WW3_Env_OilTankDepot_HD (~11.0m x 10.0m x 7.8m tall, z_min=0.0)
# ==============================================================================
def build_oil_tank_depot_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Strategic Industrial Petroleum Tank Farm & Manifold Depot."""
    MAT_STEEL, MAT_CONC, MAT_TRIM = 0, 1, 2
    mats = _create_materials(bpy, [
        ("Mat_Env_Steel",    (0.36, 0.39, 0.42, 1.0), 0.78, 0.44, 0.56),
        ("Mat_Env_Concrete", (0.43, 0.44, 0.45, 1.0), 0.02, 0.86, 0.32),
        ("Mat_Env_Hesco",    (0.58, 0.47, 0.28, 1.0), 0.14, 0.66, 0.36),
    ])
    m = HDEnvModeler(bmesh, Euler, Matrix, Vector)

    # 1. Reinforced concrete spill-containment bund wall (~11.0m x 10.0m outer bounds)
    bw, bd = 1084.0, 960.0
    m.add_box(0.0, 0.0, 12.0, bw - 16.0, bd - 16.0, 24.0, MAT_CONC)
    bund_h = 118.0
    bund_t = 34.0
    # 4 perimeter containment walls + coping cap + external buttresses
    m.add_box(0.0, -bd * 0.5 + bund_t * 0.5, 24.0 + bund_h * 0.5, bw, bund_t, bund_h, MAT_CONC)
    m.add_box(0.0,  bd * 0.5 - bund_t * 0.5, 24.0 + bund_h * 0.5, bw, bund_t, bund_h, MAT_CONC)
    m.add_box(-bw * 0.5 + bund_t * 0.5, 0.0, 24.0 + bund_h * 0.5, bund_t, bd - 2 * bund_t, bund_h, MAT_CONC)
    m.add_box( bw * 0.5 - bund_t * 0.5, 0.0, 24.0 + bund_h * 0.5, bund_t, bd - 2 * bund_t, bund_h, MAT_CONC)
    # Coping ledges
    m.add_box(0.0, -bd * 0.5 + bund_t * 0.5, 24.0 + bund_h + 7.0, bw + 12.0, bund_t + 10.0, 14.0, MAT_CONC)
    m.add_box(0.0,  bd * 0.5 - bund_t * 0.5, 24.0 + bund_h + 7.0, bw + 12.0, bund_t + 10.0, 14.0, MAT_CONC)
    m.add_box(-bw * 0.5 + bund_t * 0.5, 0.0, 24.0 + bund_h + 7.0, bund_t + 10.0, bd - 2 * bund_t, 14.0, MAT_CONC)
    m.add_box( bw * 0.5 - bund_t * 0.5, 0.0, 24.0 + bund_h + 7.0, bund_t + 10.0, bd - 2 * bund_t, 14.0, MAT_CONC)
    for bx in (-360.0, 0.0, 360.0):
        for sy in (-1.0, 1.0):
            m.add_box(bx, sy * (bd * 0.5 - 6.0), 24.0 + bund_h * 0.45, 28.0, 28.0, bund_h * 0.9, MAT_CONC)
    # Concrete access step-over stairs at front-left
    for si in range(4):
        m.add_box(-330.0, -bd * 0.5 - 16.0 + si * 10.0, 18.0 + si * 28.0, 96.0, 32.0, 24.0, MAT_CONC)
        m.add_box(-330.0, -bd * 0.5 + 48.0 - si * 10.0, 18.0 + si * 28.0, 96.0, 32.0, 24.0, MAT_CONC)

    # 2. Massive cylindrical riveted industrial oil storage tank (shifted -X to leave room for manifold skid)
    tx, ty = -145.0, 35.0
    tank_r = 328.0
    tank_h = 540.0
    z_tank_bot = 40.0
    m.add_cyl(tx, ty, 32.0, tank_r + 18.0, tank_r + 14.0, 16.0, 32, MAT_CONC, smooth=True)
    m.add_cyl(tx, ty, z_tank_bot + tank_h * 0.5, tank_r, tank_r, tank_h, 32, MAT_STEEL, smooth=True)

    # Horizontal welded shell-course rings + hazard trim band
    for ring_z in (120.0, 230.0, 340.0, 450.0, 560.0):
        mat_band = MAT_TRIM if ring_z == 450.0 else MAT_STEEL
        m.add_cyl(tx, ty, ring_z, tank_r + 4.5, tank_r + 4.5, 10.0, 32, mat_band, smooth=True)
    # Riveted vertical seam ribs around shell
    for ri in range(16):
        ra = (2.0 * math.pi * ri) / 16.0
        rx_p = tx + math.cos(ra) * (tank_r + 2.0)
        ry_p = ty + math.sin(ra) * (tank_r + 2.0)
        m.add_box(rx_p, ry_p, z_tank_bot + tank_h * 0.5, 6.0, 6.0, tank_h - 10.0, MAT_STEEL, rz=math.degrees(ra))

    # Ribbed dome roof (z = 580 .. 692 cm) + pressure breather vents + perimeter handrail ring (top ~780 cm)
    z_eave = z_tank_bot + tank_h
    m.add_dome(tx, ty, z_eave, tank_r + 6.0, 32, 8, MAT_STEEL, z_scale=0.33, smooth=True)
    for ri in range(16):
        ra = (2.0 * math.pi * ri) / 16.0
        ca, sa = math.cos(ra), math.sin(ra)
        m.add_strut(
            (tx + ca * (tank_r + 2.0), ty + sa * (tank_r + 2.0), z_eave + 4.0),
            (tx + ca * 44.0, ty + sa * 44.0, z_eave + 112.0),
            4.0, 3.0, 6, MAT_STEEL,
        )
    # Apex breather vent + rooftop gauging hatch + top handrail ring (~7.8m total height)
    m.add_cyl(tx, ty, z_eave + 148.0, 32.0, 32.0, 64.0, 16, MAT_STEEL, smooth=True)
    m.add_cyl(tx, ty, z_eave + 188.0, 48.0, 16.0, 20.0, 16, MAT_TRIM, smooth=True)
    m.add_cyl(tx + 120.0, ty - 65.0, z_eave + 122.0, 24.0, 24.0, 36.0, 12, MAT_TRIM, smooth=True)

    # Rooftop safety handrail ring around upper dome deck (z ~ 690 .. 780 cm -> 7.8m!)
    rail_r = tank_r * 0.86
    z_rail_base = z_eave + 58.0
    for si in range(20):
        a0 = (2.0 * math.pi * si) / 20.0
        a1 = (2.0 * math.pi * (si + 1)) / 20.0
        p0 = (tx + math.cos(a0) * rail_r, ty + math.sin(a0) * rail_r)
        p1 = (tx + math.cos(a1) * rail_r, ty + math.sin(a1) * rail_r)
        m.add_cyl(p0[0], p0[1], z_rail_base + 48.0, 3.0, 3.0, 96.0, 6, MAT_STEEL)
        m.add_strut((p0[0], p0[1], z_rail_base + 94.0), (p1[0], p1[1], z_rail_base + 94.0), 2.5, 2.5, 6, MAT_TRIM)
        m.add_strut((p0[0], p0[1], z_rail_base + 50.0), (p1[0], p1[1], z_rail_base + 50.0), 2.0, 2.0, 6, MAT_STEEL)

    # Bolted side manway hatch
    m.add_cyl_y(tx - 40.0, ty - tank_r - 22.0, ty - tank_r + 6.0, z_tank_bot + 76.0, 36.0, 36.0, 14, MAT_STEEL)
    m.add_cyl_y(tx - 40.0, ty - tank_r - 28.0, ty - tank_r - 20.0, z_tank_bot + 76.0, 42.0, 42.0, 14, MAT_TRIM)

    # 3. Helical outer steel maintenance staircase wrapping around tank wall
    n_steps = 24
    ang_start = math.radians(-145.0)
    ang_end = math.radians(25.0)
    stair_r_in = tank_r + 6.0
    stair_r_out = tank_r + 74.0
    stair_r_mid = 0.5 * (stair_r_in + stair_r_out)
    z_stair_0 = z_tank_bot + 10.0
    z_stair_1 = z_eave + 10.0
    prev_rail_top = None
    prev_rail_mid = None
    prev_str_out = None
    for si in range(n_steps + 1):
        t = si / float(n_steps)
        ang = ang_start + t * (ang_end - ang_start)
        ca, sa = math.cos(ang), math.sin(ang)
        z_cur = z_stair_0 + t * (z_stair_1 - z_stair_0)
        # Stair tread
        m.add_box(tx + ca * stair_r_mid, ty + sa * stair_r_mid, z_cur, 64.0, 28.0, 5.0, MAT_STEEL, rz=math.degrees(ang))
        # Cantilevered bracket every 3 steps
        if si % 3 == 0:
            m.add_strut((tx + ca * tank_r, ty + sa * tank_r, z_cur - 38.0), (tx + ca * stair_r_out, ty + sa * stair_r_out, z_cur - 3.0), 3.0, 2.5, 6, MAT_STEEL)
        # Outer handrail post & continuous stringer/rails
        p_out = (tx + ca * stair_r_out, ty + sa * stair_r_out, z_cur)
        p_top = (p_out[0], p_out[1], z_cur + 96.0)
        p_mid = (p_out[0], p_out[1], z_cur + 48.0)
        if si % 2 == 0 or si == n_steps:
            m.add_strut(p_out, p_top, 2.4, 2.4, 6, MAT_STEEL)
        if prev_rail_top is not None:
            m.add_strut(prev_rail_top, p_top, 2.2, 2.2, 6, MAT_TRIM)
            m.add_strut(prev_rail_mid, p_mid, 1.8, 1.8, 6, MAT_STEEL)
            m.add_strut(prev_str_out, p_out, 3.2, 3.2, 6, MAT_STEEL)
        prev_rail_top = p_top
        prev_rail_mid = p_mid
        prev_str_out = p_out
    # Top landing platform connecting stair top to dome roof
    m.add_box(tx + math.cos(ang_end) * (tank_r + 36.0), ty + math.sin(ang_end) * (tank_r + 36.0), z_stair_1, 78.0, 86.0, 8.0, MAT_STEEL, rz=math.degrees(ang_end))

    # 4. Side manifold pump skid + 4 horizontal steel pipelines + valve wheels
    sx_skid, sy_skid = 355.0, -40.0
    m.add_box(sx_skid, sy_skid, 30.0, 220.0, 420.0, 14.0, MAT_CONC)
    m.add_box(sx_skid, sy_skid, 42.0, 204.0, 404.0, 10.0, MAT_STEEL)
    # 2 industrial centrifugal pumps + electric motors on skid
    for py_p in (-145.0, 65.0):
        m.add_cyl_x(sx_skid - 65.0, sx_skid + 15.0, sy_skid + py_p, 74.0, 26.0, 26.0, 14, MAT_STEEL)
        m.add_cyl_x(sx_skid + 20.0, sx_skid + 72.0, sy_skid + py_p, 76.0, 20.0, 18.0, 12, MAT_TRIM)
        m.add_box(sx_skid - 25.0, sy_skid + py_p, 54.0, 125.0, 44.0, 16.0, MAT_STEEL)

    # 4 horizontal steel pipelines running from tank -> manifold skid -> outer bund wall
    pipe_ys = (-235.0, -155.0, -75.0, 5.0)
    for idx, py in enumerate(pipe_ys):
        pz = 86.0 + (idx % 2) * 18.0
        # Concrete pipe sleepers
        for px_sl in (185.0, 285.0, 455.0):
            m.add_box(px_sl, py, 44.0, 24.0, 58.0, 40.0, MAT_CONC)
        # Main horizontal pipe run from tank wall out through eastern bund wall
        x_start = tx + math.sqrt(max(100.0, tank_r * tank_r - (py - ty) ** 2)) - 10.0
        x_end = bw * 0.5 + 10.0
        m.add_cyl_x(x_start, x_end, py, pz, 11.0, 11.0, 12, MAT_STEEL)
        # Bolted flanges along pipe
        for fx_fl in (x_start + 35.0, 260.0, 445.0):
            m.add_cyl_x(fx_fl - 4.0, fx_fl + 4.0, py, pz, 16.5, 16.5, 12, MAT_TRIM)
        # Vertical gate-valve stem & spoked handwheel
        vx = 290.0 + (idx % 2) * 42.0
        m.add_cyl(vx, py, pz + 24.0, 14.0, 12.0, 28.0, 10, MAT_STEEL)
        m.add_cyl(vx, py, pz + 46.0, 3.0, 3.0, 24.0, 8, MAT_STEEL)
        m.add_torus_ring(vx, py, pz + 58.0, 18.0, 2.5, 14, 6, MAT_TRIM, smooth=False)
        for sa_deg in (0.0, 60.0, 120.0):
            sr = math.radians(sa_deg)
            m.add_box(vx, py, pz + 58.0, 36.0, 2.8, 2.8, MAT_TRIM, rz=sa_deg)

    return m.finalize(bpy, "SM_WW3_Env_OilTankDepot_HD", mats)


# ==============================================================================
# Export & Fresh Re-Import Verification
# ==============================================================================
def _export_glb(bpy, obj, out_path: Path) -> None:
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


def _fresh_reimport_verify(
    bpy, out_path: Path, expected_mats: Sequence[str],
    expected_z_min: float = 0.0, min_tris: int = 2501,
) -> Dict[str, object]:
    """Clear Blender scene completely, freshly re-import the GLB, and verify all metrics."""
    _clear_scene(bpy)
    bpy.ops.import_scene.gltf(filepath=str(out_path))

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError(f"Fresh re-import produced 0 mesh objects for {out_path.name}")

    xs: List[float] = []
    ys: List[float] = []
    zs: List[float] = []
    total_verts = 0
    total_tris = 0
    used_mat_names = set()
    all_slot_names: List[str] = []
    uv_layers_found: List[str] = []
    uv_us: List[float] = []
    uv_vs: List[float] = []

    for obj in mesh_objs:
        me = obj.data
        mw = obj.matrix_world
        total_verts += len(me.vertices)
        total_tris += len(me.polygons)
        for v in me.vertices:
            wp = mw @ v.co
            xs.append(wp.x)
            ys.append(wp.y)
            zs.append(wp.z)

        mats = [m.name if m else "" for m in me.materials]
        for mn in mats:
            if mn and mn not in all_slot_names:
                all_slot_names.append(mn)
        for p in me.polygons:
            if 0 <= p.material_index < len(mats) and mats[p.material_index]:
                used_mat_names.add(mats[p.material_index])

        for uv in me.uv_layers:
            if uv.name not in uv_layers_found:
                uv_layers_found.append(uv.name)
        if me.uv_layers.active:
            for d in me.uv_layers.active.data:
                uv_us.append(d.uv.x)
                uv_vs.append(d.uv.y)

    min_pt = [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)]
    max_pt = [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)]
    dims_m = [round(max(xs) - min(xs), 3), round(max(ys) - min(ys), 3), round(max(zs) - min(zs), 3)]
    z_min = min_pt[2]
    uv_bounds = [round(min(uv_us), 4), round(min(uv_vs), 4), round(max(uv_us), 4), round(max(uv_vs), 4)] if uv_us else []
    size_bytes = out_path.stat().st_size if out_path.is_file() else 0

    missing_mats = [m for m in expected_mats if m not in used_mat_names]
    empty_slots = [m for m in all_slot_names if m not in used_mat_names]
    uv_ok = (
        bool(uv_layers_found)
        and bool(uv_bounds)
        and uv_bounds[0] >= -0.001
        and uv_bounds[1] >= -0.001
        and uv_bounds[2] <= 1.001
        and uv_bounds[3] <= 1.001
    )

    if (
        len(all_slot_names) != len(expected_mats)
        or missing_mats
        or empty_slots
        or not uv_ok
        or abs(z_min - expected_z_min) > 0.001
        or total_tris < min_tris
        or size_bytes <= 4096
    ):
        raise RuntimeError(
            f"Re-import validation failed for {out_path.name}: "
            f"slots={all_slot_names}, missing={missing_mats}, empty={empty_slots}, "
            f"z_min={z_min} (exp {expected_z_min}), tris={total_tris}, "
            f"uv_bounds={uv_bounds}, bytes={size_bytes}"
        )

    return {
        "name": out_path.stem,
        "path": str(out_path),
        "bytes": size_bytes,
        "verts": total_verts,
        "tris": total_tris,
        "bounds_min_m": min_pt,
        "bounds_max_m": max_pt,
        "dims_m": dims_m,
        "z_min_m": z_min,
        "materials": all_slot_names,
        "empty_slots": empty_slots,
        "uv_layers": uv_layers_found,
        "uv_bounds": uv_bounds,
    }


def build_all(out_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    specs: List[Tuple[str, Callable, List[str], float]] = [
        (
            "SM_WW3_Env_UrbanApt_HD",
            lambda: build_urban_apt_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Env_UrbanWall", "Mat_Env_Concrete", "Mat_Env_Glass", "Mat_Env_Steel"],
            0.0,
        ),
        (
            "SM_WW3_Env_PineTree_HD",
            lambda: build_pine_tree_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Env_Bark", "Mat_Env_PineFoliage"],
            0.0,
        ),
        (
            "SM_WW3_Env_PalmTree_HD",
            lambda: build_palm_tree_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Env_Bark", "Mat_Env_PineFoliage"],
            0.0,
        ),
        (
            "SM_WW3_Env_TacticalFOB_HD",
            lambda: build_tactical_fob_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Env_Hesco", "Mat_Env_Concrete", "Mat_Env_Steel", "Mat_Env_UrbanWall"],
            0.0,
        ),
        (
            "SM_WW3_Env_OilTankDepot_HD",
            lambda: build_oil_tank_depot_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Env_Steel", "Mat_Env_Concrete", "Mat_Env_Hesco"],
            0.0,
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats, exp_z_min in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(
            bpy, out_path, expected_mats,
            expected_z_min=exp_z_min, min_tris=2501,
        )
        results.append(info)
        print(
            f"  [OK] {stem}.glb | {info['bytes']:,d} B | {info['verts']:,d}v / {info['tris']:,d} tris | "
            f"dims={info['dims_m']}m | z_min={info['z_min_m']}m | uvs={info['uv_bounds']} | mats={info['materials']}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 5 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle11_env_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle11Env] Built & re-import verified {len(results)}/5 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
