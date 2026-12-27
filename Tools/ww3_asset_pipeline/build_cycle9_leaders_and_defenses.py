#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 9 HD Bloc Leaders & Fortified Base Defenses Builder (Blender 5.3.1)
========================================================================================
Builds and exports 6 hyper-realistic, Smart-UV-mapped PBR `.glb` meshes into
C:\\WW3_Build\\_Staging\\Converted\\Cycle9_Units\\:

  1. SM_WW3_Leader_West_HD.glb (~1.96m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90, z_min=0.0)
     - NATO 4-Star Field General (peaked officer cap, tactical sunglasses, comms boom mic,
       MOLLE plate carrier, 4-star shoulder boards, slung M4A1 carbine, right arm raised commanding)
     - 4 Slots: Mat_HumanSkin, Mat_Leader_West, Mat_TacGear, Mat_Metal_Gunmetal

  2. SM_WW3_Leader_East_HD.glb (~1.96m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90, z_min=0.0)
     - Eastern/Russian Senior Field Marshal (wide-crowned officer visor cap, heavy trench-coat
       skirt, chest plate, twin epaulets, cross-belt, binoculars, AK-12 carbine, left hand on belt)
     - 4 Slots: Mat_HumanSkin, Mat_Leader_East, Mat_TacGear, Mat_Metal_Gunmetal

  3. SM_WW3_Leader_Axis_HD.glb (~1.95m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90, z_min=0.0)
     - Middle-Eastern / Asymmetric Coalition Commander (full sculpted beard, wrapped officer
       turban/shemagh, draped cloak/scarf, tactical rig + grenades, command tablet, AKS-74U rifle)
     - 4 Slots: Mat_HumanSkin, Mat_Leader_Axis, Mat_TacGear, Mat_Metal_Gunmetal

  4. SM_WW3_Leader_Pac_HD.glb (~1.94m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90, z_min=0.0)
     - Indo-Pacific High-Tech Field Commander (angled beret, ballistic eyepiece visor, combat
       exoshell plate carrier + neck collar + shoulder antenna, bullpup rifle, tactical datapad)
     - 4 Slots: Mat_HumanSkin, Mat_Leader_Pac, Mat_TacGear, Mat_Metal_Gunmetal

  5. SM_WW3_Def_AutocannonBunker_HD.glb (~5.8m x 5.8m x 3.8m tall, +X fwd, z_min=0.0)
     - CoH3/MW Fortified Concrete Autocannon Pillbox Bunker (octagonal sloped casemate, sandbag
       collar, rear blast door, recessed vision slits, rooftop 30mm remote autocannon turret)
     - 4 Slots: Mat_Def_Concrete, Mat_Def_Armor, Mat_Metal_Gunmetal, Mat_Optic_Glass

  6. SM_WW3_Def_MissileBattery_HD.glb (~7.2m x 6.4m x 4.6m tall, +X fwd, z_min=0.0)
     - Fortified Base Air-Defense Patriot / S-400 / Iron Dome Stationary Missile Battery
       (concrete blast pad, hazard blast wall, sandbag revetment, octagonal phased-array radar
       shelter, generator unit, 4-cell inclined SAM launcher rack aimed +38 deg skyward)
     - 4 Slots: Mat_Def_Concrete, Mat_Def_Armor, Mat_Metal_Gunmetal, Mat_Optic_Glass

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle9_leaders_and_defenses.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle9_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 9 HD Bloc Leaders & Fortified Defenses GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle9_Units GLBs.")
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


class HDModeler:
    """Centimeter-space procedural bmesh builder with anatomical lofting, sandbags, weapons & Smart UVs."""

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

    def add_polygon_prism(
        self, pts_xy: Sequence[Tuple[float, float]], z_bot: float, z_top: float,
        mat_idx: int, smooth: bool = False,
    ) -> None:
        bot_v = [self.bm.verts.new((px, py, z_bot)) for px, py in pts_xy]
        top_v = [self.bm.verts.new((px, py, z_top)) for px, py in pts_xy]
        for verts, rev in ((bot_v, True), (top_v, False)):
            try:
                f = self.bm.faces.new(list(reversed(verts)) if rev else verts)
                f.material_index = mat_idx
                f.smooth = smooth
            except ValueError:
                pass
        n = len(pts_xy)
        for i in range(n):
            j = (i + 1) % n
            try:
                fe = self.bm.faces.new((bot_v[i], bot_v[j], top_v[j], top_v[i]))
                fe.material_index = mat_idx
                fe.smooth = smooth
            except ValueError:
                pass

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

    def add_cyl(
        self, cx: float, cy: float, cz: float, r1: float, r2: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=cap_ends, cap_tris=False, segments=max(6, segs),
            radius1=max(0.0, r1), radius2=max(0.0, r2), depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def add_cyl_x(
        self, x0: float, x1: float, cy: float, cz: float, r0: float, r1: float,
        segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        self.add_cyl(0.5 * (x0 + x1), cy, cz, r0, r1, abs(x1 - x0), segs, mat_idx,
                     ry=90.0 if x1 >= x0 else -90.0, smooth=smooth)

    def add_cyl_y(
        self, cx: float, y0: float, y1: float, cz: float, r0: float, r1: float,
        segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        self.add_cyl(cx, 0.5 * (y0 + y1), cz, r0, r1, abs(y1 - y0), segs, mat_idx,
                     rx=-90.0 if y1 >= y0 else 90.0, smooth=smooth)

    def add_sphere(
        self, cx: float, cy: float, cz: float, radius: float,
        segs: int, rings: int, mat_idx: int, sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_hollow_tube(
        self, cx: float, cy: float, cz: float, r_outer: float, r_inner: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True,
    ) -> None:
        hx = length * 0.5
        outer_r, outer_f, inner_f, inner_b = [], [], [], []
        back_depth = max(length * 0.65, length - 20.0)
        x_back_in = hx - back_depth
        for i in range(segs):
            ang = (2.0 * math.pi * i) / segs
            cy_u, cz_u = math.cos(ang), math.sin(ang)
            outer_r.append(self.bm.verts.new((-hx, cy_u * r_outer, cz_u * r_outer)))
            outer_f.append(self.bm.verts.new((+hx, cy_u * r_outer, cz_u * r_outer)))
            inner_f.append(self.bm.verts.new((+hx, cy_u * r_inner, cz_u * r_inner)))
            inner_b.append(self.bm.verts.new((x_back_in, cy_u * r_inner, cz_u * r_inner)))
        new_verts = outer_r + outer_f + inner_f + inner_b
        f_rear = self.bm.faces.new(list(reversed(outer_r)))
        f_rear.material_index = mat_idx
        f_in_back = self.bm.faces.new(inner_b)
        f_in_back.material_index = mat_idx
        for i in range(segs):
            j = (i + 1) % segs
            for quad, sm in (
                ((outer_r[i], outer_f[i], outer_f[j], outer_r[j]), smooth),
                ((outer_f[i], inner_f[i], inner_f[j], outer_f[j]), False),
                ((inner_f[i], inner_b[i], inner_b[j], inner_f[j]), smooth),
            ):
                f = self.bm.faces.new(quad)
                f.material_index = mat_idx
                f.smooth = sm
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, cz, rx, ry, rz), verts=new_verts)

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
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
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

    def add_limb_chain(
        self,
        stations: Sequence[Tuple[Tuple[float, float, float], float, float]],
        segs: int,
        mat_idx: int,
        smooth: bool = True,
    ) -> None:
        """Loft an anatomical limb/tube across stations: ((x,y,z), radius_a, radius_b)."""
        rings: List[List[Tuple[float, float, float]]] = []
        n = len(stations)
        pts = [self.Vector(s[0]) for s in stations]
        prev_u = None
        for idx, (pos, ra, rb) in enumerate(stations):
            p = pts[idx]
            if idx == 0:
                tangent = (pts[1] - pts[0]).normalized()
            elif idx == n - 1:
                tangent = (pts[-1] - pts[-2]).normalized()
            else:
                tangent = (pts[idx + 1] - pts[idx - 1]).normalized()
            if tangent.length < 1e-5:
                tangent = self.Vector((0.0, 0.0, 1.0))
            if prev_u is None:
                ref = self.Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.85 else self.Vector((0.0, 1.0, 0.0))
                u_ax = tangent.cross(ref).normalized()
            else:
                u_ax = (prev_u - tangent * prev_u.dot(tangent))
                if u_ax.length < 1e-5:
                    ref = self.Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.85 else self.Vector((0.0, 1.0, 0.0))
                    u_ax = tangent.cross(ref).normalized()
                else:
                    u_ax.normalize()
            v_ax = tangent.cross(u_ax).normalized()
            prev_u = u_ax
            ring = []
            for si in range(segs):
                ang = (2.0 * math.pi * si) / segs
                pt = p + u_ax * (math.cos(ang) * ra) + v_ax * (math.sin(ang) * rb)
                ring.append((pt.x, pt.y, pt.z))
            rings.append(ring)
        self.add_loft_pts(rings, mat_idx, cap_start=True, cap_end=True, smooth=smooth)

    def add_sandbag(
        self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
        rz: float, mat_idx: int, ry: float = 0.0,
    ) -> None:
        """Sculpted pillow-shaped fortification sandbag with pinched ends & natural slump."""
        hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
        stations = [
            (-hx,        hy * 0.52, hz * 0.28, -hz * 0.15),
            (-hx * 0.65, hy * 0.94, hz * 0.88,  0.0),
            ( 0.0,       hy * 1.02, hz * 1.00,  hz * 0.06),
            ( hx * 0.65, hy * 0.94, hz * 0.88,  0.0),
            ( hx,        hy * 0.52, hz * 0.28, -hz * 0.15),
        ]
        segs = 10
        rings = []
        for lx, ry_l, rz_l, z_sh in stations:
            ring = []
            for i in range(segs):
                ang = (2.0 * math.pi * i) / segs
                py = math.cos(ang) * ry_l
                pz = math.sin(ang) * rz_l + z_sh
                if pz < -hz * 0.72:
                    pz = -hz * 0.72  # Flatten bottom resting on layer below
                ring.append((lx, py, pz))
            rings.append(ring)
        xf = self._xform(cx, cy, cz, 0.0, ry, rz)
        verts_all = []
        bm_rings = []
        for r in rings:
            br = [self.bm.verts.new(xf @ self.Vector(pt)) for pt in r]
            bm_rings.append(br)
            verts_all.extend(br)
        self._loft_rings(bm_rings, mat_idx, cap_start=True, cap_end=True, smooth=True)

    def add_smoke_pod(
        self, cx: float, cy: float, cz: float, side_sign: float,
        mat_metal: int, mat_armor: int, tubes: int = 4, rz_base: float = 18.0,
    ) -> None:
        self.add_box(cx, cy, cz, 18.0, 14.0, 14.0, mat_armor, rz=side_sign * rz_base)
        for ti in range(tubes):
            ang_z = side_sign * (rz_base - 8.0 + ti * 10.0)
            self.add_cyl(
                cx + 12.0, cy + side_sign * (ti - 0.5 * (tubes - 1)) * 3.6,
                cz + 2.0 + (ti % 2) * 4.5,
                2.8, 2.8, 18.0, 8, mat_metal, ry=68.0, rz=ang_z,
            )

    def finalize(
        self, bpy, name: str, mats: Sequence,
        smart_uv_angle_deg: float = 66.0,
        ground_to_zero: bool = True,
        center_xy: bool = True,
        rotate_z_deg: float = 0.0,
        weld_dist: float = 0.02,
    ):
        """Triangulate, compute outward normals, optional Z rotation, cm -> m, ground Z=0, Smart UV [0,1]."""
        self.bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=weld_dist)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        if abs(rotate_z_deg) > 1e-4:
            rot_m = self.Matrix.Rotation(math.radians(rotate_z_deg), 4, "Z")
            self.bmesh.ops.transform(self.bm, matrix=rot_m, verts=self.bm.verts)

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
            island_margin=0.010,
            area_weight=0.0,
            correct_aspect=True,
            scale_to_bounds=True,
        )
        bpy.ops.object.mode_set(mode="OBJECT")

        obj.data.update()
        return obj


# ==============================================================================
# SHARED HYPER-REALISTIC HUMAN ANATOMY & GEAR HELPERS (cm, +X fwd prior to -90Z)
# ==============================================================================
def _add_combat_boot(
    m: HDModeler, fx: float, fy: float, yaw_deg: float,
    mat_boot: int, mat_sole: int,
) -> None:
    """Sculpted laced combat boot grounded cleanly at z=0.0."""
    rad = math.radians(yaw_deg)
    ca, sa = math.cos(rad), math.sin(rad)

    def pt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        return (fx + lx * ca - ly * sa, fy + lx * sa + ly * ca, lz)

    # Contoured rounded-toe lugged rubber sole + heel block (Z: 0 .. 2.8 cm) — zero rectangular overhang!
    sole_rings = []
    for sz_l, s_scale in ((0.0, 0.96), (1.3, 1.03), (2.7, 1.00)):
        ring = []
        for si in range(14):
            ang = (2.0 * math.pi * si) / 14.0
            lx = 4.0 + math.cos(ang) * 13.6 * s_scale
            ly = math.sin(ang) * 5.7 * s_scale
            ring.append(pt(lx, ly, sz_l))
        sole_rings.append(ring)
    m.add_loft_pts(sole_rings, mat_sole, cap_start=True, cap_end=True, smooth=False)
    m.add_cyl(*pt(-5.2, 0.0, 1.6), 5.4, 5.2, 2.8, 12, mat_sole)  # Heel pad

    # Rounded leather upper vamp & toe cap + tall laced ankle shaft (Z: 2.4 .. 23.0 cm)
    boot_rings = []
    foot_profile = [
        # (cx_local, cz_local, rx, ry)
        ( 4.0,  2.6, 13.0, 5.4),
        ( 4.2,  5.5, 12.6, 5.2),
        ( 1.5,  8.5, 10.2, 4.9),
        (-2.5, 11.5,  6.8, 4.6),
        (-3.2, 17.5,  5.8, 4.5),
        (-3.4, 23.0,  6.0, 4.7),
    ]
    for lx_c, lz_c, rx_l, ry_l in foot_profile:
        ring = []
        for si in range(14):
            ang = (2.0 * math.pi * si) / 14.0
            lx = lx_c + math.cos(ang) * rx_l
            ly = math.sin(ang) * ry_l
            ring.append(pt(lx, ly, lz_c))
        boot_rings.append(ring)
    m.add_loft_pts(boot_rings, mat_boot, cap_start=True, cap_end=True, smooth=True)

    # Boot tongue & 5 pairs of criss-cross laces + eyelets
    for li in range(5):
        lz = 9.0 + li * 2.5
        lx_f = 3.2 - li * 0.45
        p_l = pt(lx_f,  2.3, lz)
        p_r = pt(lx_f, -2.3, lz)
        m.add_strut(p_l, pt(lx_f - 0.5, -2.1, lz + 1.2), 0.42, 0.42, 6, mat_sole)
        m.add_strut(p_r, pt(lx_f - 0.5,  2.1, lz + 1.2), 0.42, 0.42, 6, mat_sole)
        m.add_sphere(*p_l, 0.55, 6, 4, mat_sole)
        m.add_sphere(*p_r, 0.55, 6, 4, mat_sole)


def _add_sculpted_hand(
    m: HDModeler, wx: float, wy: float, wz: float,
    fwd_dir: Tuple[float, float, float], up_dir: Tuple[float, float, float],
    side_sign: float, mat_skin: int, pose: str = "grip",
) -> None:
    """Sculpted human palm + thumb + 4 articulated fingers (grip, flat_pad, or command_point)."""
    f = m.Vector(fwd_dir).normalized()
    u = m.Vector(up_dir).normalized()
    r = f.cross(u).normalized()
    u = r.cross(f).normalized()

    def p(df: float, dr: float, du: float) -> Tuple[float, float, float]:
        v = m.Vector((wx, wy, wz)) + f * df + r * dr + u * du
        return (v.x, v.y, v.z)

    # Palm body
    m.add_limb_chain([
        (p(0.0, 0.0, 0.0), 3.1, 1.9),
        (p(4.2, 0.0, 0.0), 3.6, 1.8),
        (p(8.2, 0.0, 0.0), 3.5, 1.5),
    ], 10, mat_skin, smooth=True)

    # Thumb
    thumb_curl = 2.6 if pose == "grip" else 1.2
    m.add_limb_chain([
        (p(2.2, -side_sign * 3.0, 0.4), 1.35, 1.15),
        (p(5.2, -side_sign * 4.0, thumb_curl * 0.5), 1.15, 1.00),
        (p(7.6, -side_sign * 2.8, thumb_curl), 0.92, 0.85),
    ], 8, mat_skin, smooth=True)

    # 4 Fingers
    finger_offsets = [(-2.4, 8.2, 1.05), (-0.8, 8.8, 1.00), (0.8, 8.4, 0.95), (2.4, 7.2, 0.85)]
    for fi, (dr_o, f_len, rad_f) in enumerate(finger_offsets):
        if pose == "command_point" and fi == 0:
            # Extended commanding index finger
            m.add_limb_chain([
                (p(7.8, dr_o * side_sign, 0.2), rad_f, rad_f * 0.9),
                (p(12.0, dr_o * side_sign, 0.5), rad_f * 0.85, rad_f * 0.8),
                (p(15.2, dr_o * side_sign, 0.7), rad_f * 0.70, rad_f * 0.65),
            ], 8, mat_skin, smooth=True)
        elif pose == "flat_pad":
            m.add_limb_chain([
                (p(7.8, dr_o * side_sign, 0.0), rad_f, rad_f * 0.85),
                (p(7.8 + f_len * 0.42, dr_o * side_sign, 1.2), rad_f * 0.85, rad_f * 0.75),
                (p(7.8 + f_len * 0.75, dr_o * side_sign, 2.0), rad_f * 0.70, rad_f * 0.65),
            ], 8, mat_skin, smooth=True)
        else:
            # Curled gripping fingers
            m.add_limb_chain([
                (p(7.8, dr_o * side_sign, 0.0), rad_f, rad_f * 0.85),
                (p(9.6, dr_o * side_sign, 2.2), rad_f * 0.88, rad_f * 0.80),
                (p(7.6, dr_o * side_sign, 4.0), rad_f * 0.74, rad_f * 0.70),
            ], 8, mat_skin, smooth=True)


def _add_sculpted_head(
    m: HDModeler, hx: float, hy: float, z_neck_top: float,
    mat_skin: int, mat_beard: Optional[int] = None,
    has_sunglasses: bool = False, mat_glass_metal: int = 3,
    jaw_width: float = 1.0,
) -> float:
    """Sculpted realistic adult human head (jaw, chin, cheekbones, brow, eyes, nose, lips, ears)."""
    # Multi-station anatomical cranium + jaw loft (Z: z_neck_top .. z_neck_top + 23.0 cm)
    head_stations = [
        # (dx, dz_rel, rx_front, rx_back, ry_side, jaw_pinch)
        (0.5,  0.0,  6.2,  5.5, 5.2 * jaw_width, 0.90),  # Neck-jaw junction
        (1.6,  3.0,  8.4,  6.4, 6.2 * jaw_width, 0.78),  # Chin & lower jaw
        (1.4,  6.8,  9.4,  7.4, 6.9 * jaw_width, 0.84),  # Mouth / lower cheek
        (1.2, 10.6,  9.8,  8.4, 7.4 * jaw_width, 0.94),  # Cheekbones / mid-face
        (0.9, 14.2, 10.0,  9.0, 7.5,             0.98),  # Brow / orbital level
        (0.2, 18.0,  9.4,  9.2, 7.3,             1.00),  # Forehead / parietal
        (-0.5, 21.0, 7.2,  7.5, 5.8,             1.00),  # Upper cranium
        (-0.8, 22.8, 3.2,  3.4, 2.8,             1.00),  # Crown
    ]
    n_seg = 22
    rings = []
    for dx, dz_r, rxf, rxb, ry_s, j_pinch in head_stations:
        ring = []
        for si in range(n_seg):
            ang = (2.0 * math.pi * si) / n_seg
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = rxf if ca >= 0.0 else rxb
            # Subtle cheekbones / chin sculpting on front face
            if ca > 0.65 and 2.5 <= dz_r <= 5.0:
                rx_u *= 1.06
            py = hy + sa * ry_s * (j_pinch if ca > 0.0 else 1.0)
            px = hx + dx + ca * rx_u
            ring.append((px, py, z_neck_top + dz_r))
        rings.append(ring)
    m.add_loft_pts(rings, mat_skin, cap_start=True, cap_end=True, smooth=True)

    # Defined Brow Ridge + Orbital Sockets
    z_eye = z_neck_top + 13.0
    m.add_limb_chain([
        ((hx + 9.2, hy - 5.2, z_eye + 1.4), 1.4, 1.1),
        ((hx + 10.8, hy - 2.4, z_eye + 1.8), 1.5, 1.2),
        ((hx + 10.9, hy,       z_eye + 1.5), 1.4, 1.1),
        ((hx + 10.8, hy + 2.4, z_eye + 1.8), 1.5, 1.2),
        ((hx + 9.2, hy + 5.2, z_eye + 1.4), 1.4, 1.1),
    ], 8, mat_skin, smooth=True)

    # Eyeballs & Eyelids recessed under brow
    for sy in (-1.0, 1.0):
        m.add_sphere(hx + 9.6, hy + sy * 3.1, z_eye, 1.35, 10, 8, mat_skin, sx=0.9, sy=1.1, sz=0.8)

    # Sculpted Nose Bridge, Tip & Nostrils
    m.add_limb_chain([
        ((hx + 10.4, hy, z_eye + 1.0), 1.1, 1.1),
        ((hx + 11.8, hy, z_eye - 1.5), 1.1, 1.0),
        ((hx + 12.6, hy, z_eye - 3.2), 1.3, 1.2),
    ], 8, mat_skin, smooth=True)
    for sy in (-1.0, 1.0):
        m.add_sphere(hx + 11.4, hy + sy * 1.15, z_eye - 3.4, 0.95, 8, 6, mat_skin)

    # Defined Upper & Lower Lips + Chin Prominence
    z_mouth = z_neck_top + 6.8
    m.add_limb_chain([
        ((hx + 9.2, hy - 2.6, z_mouth + 0.5), 0.75, 0.65),
        ((hx + 10.6, hy, z_mouth + 0.6), 0.90, 0.75),
        ((hx + 9.2, hy + 2.6, z_mouth + 0.5), 0.75, 0.65),
    ], 8, mat_skin, smooth=True)
    m.add_limb_chain([
        ((hx + 9.1, hy - 2.3, z_mouth - 0.8), 0.75, 0.65),
        ((hx + 10.5, hy, z_mouth - 0.9), 0.95, 0.80),
        ((hx + 9.1, hy + 2.3, z_mouth - 0.8), 0.75, 0.65),
    ], 8, mat_skin, smooth=True)
    m.add_sphere(hx + 9.7, hy, z_neck_top + 3.2, 2.2, 10, 8, mat_skin, sx=1.0, sy=1.35, sz=0.9)

    # Sculpted Left & Right Ears (auricle shell + outer rim)
    for sy in (-1.0, 1.0):
        m.add_sphere(hx - 0.2, hy + sy * 7.6, z_eye - 1.2, 2.4, 10, 8, mat_skin, sx=0.72, sy=0.36, sz=1.38, rz=sy * -12.0)

    # Optional Full Sculpted Beard (Axis Coalition Commander)
    if mat_beard is not None:
        beard_stations = [
            ((hx + 6.5, hy, z_neck_top - 1.2), 2.8, 3.6),
            ((hx + 8.6, hy, z_neck_top + 1.8), 4.2, 5.2),
            ((hx + 9.6, hy, z_neck_top + 4.5), 4.5, 5.8),
        ]
        m.add_limb_chain(beard_stations, 12, mat_beard, smooth=True)
        # Side jaw beard & sculpted mustache
        for sy in (-1.0, 1.0):
            m.add_limb_chain([
                ((hx + 8.2, hy + sy * 2.5, z_neck_top + 3.2), 2.2, 1.8),
                ((hx + 5.2, hy + sy * 5.8, z_neck_top + 6.5), 2.4, 1.6),
                ((hx + 2.5, hy + sy * 6.8, z_neck_top + 10.5), 1.8, 1.2),
            ], 8, mat_beard, smooth=True)
        m.add_limb_chain([
            ((hx + 9.5, hy - 3.0, z_mouth + 1.0), 1.1, 0.9),
            ((hx + 11.2, hy, z_mouth + 1.5), 1.2, 1.0),
            ((hx + 9.5, hy + 3.0, z_mouth + 1.0), 1.1, 0.9),
        ], 8, mat_beard, smooth=True)

    # Optional Dark Tactical Ballistic Sunglasses (West General)
    if has_sunglasses:
        for sy in (-1.0, 1.0):
            m.add_box(hx + 10.8, hy + sy * 3.1, z_eye + 0.1, 1.6, 5.2, 3.2, mat_glass_metal, rz=sy * -12.0)
            m.add_strut((hx + 10.2, hy + sy * 5.6, z_eye + 0.4), (hx + 0.6, hy + sy * 7.6, z_eye + 0.5), 0.45, 0.40, 6, mat_glass_metal)
        m.add_box(hx + 11.3, hy, z_eye + 0.6, 1.4, 2.6, 1.0, mat_glass_metal)

    return z_neck_top + 22.8


def _build_human_body_base(
    m: HDModeler,
    mat_skin: int, mat_uniform: int, mat_gear: int, mat_metal: int,
    height_cm: float,
    l_foot: Tuple[float, float, float], r_foot: Tuple[float, float, float],
    l_shoulder_to_hand: Tuple[Tuple[float, float, float], Tuple[float, float, float], Tuple[float, float, float], str],
    r_shoulder_to_hand: Tuple[Tuple[float, float, float], Tuple[float, float, float], Tuple[float, float, float], str],
    has_beard: bool = False,
    has_sunglasses: bool = False,
    shoulder_scale: float = 1.0,
) -> Dict[str, float]:
    """Build full heroic anatomical adult human body in cm (+X fwd) and return key anchors."""
    sc = height_cm / 192.0  # Base anatomical skeleton at 192 cm before headgear

    # 1. Sculpted Combat Boots & Articulated Legs with Creased Cargo Trousers + Kneepads
    _add_combat_boot(m, l_foot[0], l_foot[1], l_foot[2], mat_metal, mat_gear)
    _add_combat_boot(m, r_foot[0], r_foot[1], r_foot[2], mat_metal, mat_gear)

    leg_specs = [
        (l_foot[0], l_foot[1], +1.0, +4.5),
        (r_foot[0], r_foot[1], -1.0, -3.5),
    ]
    for fx, fy, sy, knee_fwd in leg_specs:
        hip_p   = (0.0, sy * 10.6 * sc, 94.0 * sc)
        thigh_m = (fx * 0.35 + 2.5, sy * 11.4 * sc, 72.0 * sc)
        knee_p  = (fx * 0.65 + knee_fwd, sy * 11.2 * sc, 51.0 * sc)
        calf_p  = (fx * 0.85 - 1.5, sy * 10.8 * sc, 34.0 * sc)
        ankle_p = (fx - 2.5, sy * 10.5 * sc, 21.0 * sc)

        m.add_limb_chain([
            (hip_p,   10.6 * sc, 10.2 * sc),
            (thigh_m,  9.6 * sc,  9.2 * sc),
            (knee_p,   7.4 * sc,  7.2 * sc),
            (calf_p,   7.6 * sc,  7.2 * sc),
            (ankle_p,  6.2 * sc,  5.8 * sc),
        ], 14, mat_uniform, smooth=True)

        # Fabric trouser folds around knee/shin + bellowed cargo pocket + hard-shell kneepad
        for fz_o in (-3.5, 3.5):
            m.add_cyl(knee_p[0], knee_p[1], knee_p[2] + fz_o, 7.6 * sc, 7.2 * sc, 2.2, 12, mat_uniform)
        m.add_box(thigh_m[0] - 0.5, thigh_m[1] + sy * 8.6 * sc, thigh_m[2] - 2.0, 12.0, 4.0, 16.0, mat_uniform, rz=sy * 4.0)
        m.add_box(knee_p[0] + 6.4 * sc, knee_p[1], knee_p[2], 4.2, 10.5, 13.5, mat_gear, ry=8.0)
        m.add_box(knee_p[0] + 7.6 * sc, knee_p[1], knee_p[2], 2.2, 7.5, 9.5, mat_metal, ry=8.0)

    # 2. Heroic Athletic Pelvis, Waist, Ribcage, Pectorals, Deltoid Shelf & Neck Loft
    torso_stations = [
        # (dx, z, rx_front, rx_back, ry_side)
        (-1.0,  89.0 * sc, 11.2, 12.4, 17.5),  # Pelvis / glute base
        ( 0.0, 100.0 * sc, 11.5, 11.8, 17.8),  # Hip crest / belt line
        ( 0.5, 112.0 * sc, 10.8, 10.6, 15.6),  # Athletic tapered waist
        ( 1.2, 126.0 * sc, 13.2, 12.0, 18.8),  # Lower ribcage / lats
        ( 1.8, 138.0 * sc, 14.4, 12.6, 20.8 * shoulder_scale),  # Broad pectorals
        ( 1.0, 148.0 * sc, 12.4, 11.6, 22.4 * shoulder_scale),  # Clavicle / shoulder shelf
        ( 0.5, 155.5 * sc,  7.6,  8.0,  8.8),  # Trapezius collar transition
    ]
    t_rings = []
    for dx, pz, rxf, rxb, ry_s in torso_stations:
        ring = []
        for si in range(18):
            ang = (2.0 * math.pi * si) / 18.0
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = rxf if ca >= 0.0 else rxb
            ring.append((dx + ca * rx_u, sa * ry_s, pz))
        t_rings.append(ring)
    m.add_loft_pts(t_rings, mat_uniform, cap_start=True, cap_end=True, smooth=True)

    # Uniform collar wrapping base of neck + Muscular Neck (Z: 155 .. 162 * sc)
    m.add_cyl(0.6, 0.0, 156.0 * sc, 8.2, 7.6, 4.8, 16, mat_uniform)
    m.add_limb_chain([
        ((0.6, 0.0, 155.0 * sc), 6.5, 6.6),
        ((1.0, 0.0, 159.0 * sc), 6.0, 6.0),
        ((1.3, 0.0, 162.5 * sc), 5.8, 5.7),
    ], 14, mat_skin, smooth=True)

    # Heavy Tactical Waist Belt + Buckle + Drop-Leg Holster on Right Thigh (-Y)
    m.add_cyl(0.2, 0.0, 102.0 * sc, 18.2, 18.0, 6.5, 18, mat_gear)
    m.add_box(12.2, 0.0, 102.0 * sc, 2.8, 8.0, 6.0, mat_metal)
    m.add_box(r_foot[0] * 0.35 + 2.0, -19.5 * sc, 74.0 * sc, 11.5, 5.0, 17.5, mat_gear)
    m.add_box(r_foot[0] * 0.35 + 3.5, -20.5 * sc, 80.0 * sc, 13.0, 3.2, 4.8, mat_metal)

    # 3. Sculpted Realistic Human Head
    head_top_z = _add_sculpted_head(
        m, hx=1.4, hy=0.0, z_neck_top=160.5 * sc,
        mat_skin=mat_skin,
        mat_beard=(mat_gear if has_beard else None),
        has_sunglasses=has_sunglasses,
        mat_glass_metal=mat_metal,
    )

    # 4. Articulated Left (+Y) & Right (-Y) Arms + Exposed Forearms/Hands
    for sy_s, arm_spec in ((+1.0, l_shoulder_to_hand), (-1.0, r_shoulder_to_hand)):
        sh, el, wr, hand_pose = arm_spec
        # Upper sleeve (shoulder -> elbow) + rolled/cuffed forearm transition
        mid_bicep = (0.5 * (sh[0] + el[0]), 0.5 * (sh[1] + el[1]), 0.5 * (sh[2] + el[2]))
        m.add_limb_chain([
            (sh, 7.2 * sc, 6.8 * sc),
            (mid_bicep, 6.4 * sc, 6.0 * sc),
            (el, 5.6 * sc, 5.4 * sc),
            (wr, 4.4 * sc, 4.2 * sc),
        ], 12, mat_uniform, smooth=True)
        # Deltoid shoulder cap
        m.add_sphere(sh[0], sh[1], sh[2], 6.8 * sc, 12, 8, mat_uniform)
        # Tactical glove/wrist cuff + sculpted hand
        m.add_sphere(wr[0], wr[1], wr[2], 3.8 * sc, 10, 6, mat_gear)
        fore_vec = m.Vector(wr) - m.Vector(el)
        if fore_vec.length < 1e-3:
            fore_vec = m.Vector((1.0, 0.0, 0.0))
        _add_sculpted_hand(
            m, wr[0], wr[1], wr[2],
            fwd_dir=(fore_vec.x, fore_vec.y, fore_vec.z),
            up_dir=(0.0, 0.0, 1.0),
            side_sign=sy_s,
            mat_skin=mat_skin,
            pose=hand_pose,
        )

    return {
        "sc": sc,
        "head_top_z": head_top_z,
        "chest_z": 132.0 * sc,
        "shoulder_z": 149.0 * sc,
        "waist_z": 102.0 * sc,
    }


def _add_plate_carrier(
    m: HDModeler, sc: float, mat_gear: int, mat_metal: int, mat_uniform: int,
    with_molle_pouches: bool = True, with_radio: bool = True,
) -> None:
    """Detailed sculpted MOLLE tactical plate carrier with beveled SAPI plates, straps & mag pouches."""
    # Front & back angled SAPI armor plates
    m.add_frustum(11.6, 0.0, 114.0 * sc, 7.5, 29.0, 5.5, 25.0, 30.0 * sc, mat_gear, ry=-4.0)
    m.add_frustum(-10.8, 0.0, 114.0 * sc, 7.5, 29.0, 5.5, 25.0, 30.0 * sc, mat_gear, ry=4.0)
    # Side cummerbund wrap panels
    for sy in (-1.0, 1.0):
        m.add_box(0.5, sy * 18.2, 121.0 * sc, 21.0, 4.2, 18.0 * sc, mat_gear)
        # Padded shoulder straps
        m.add_box(1.0, sy * 12.2, 148.0 * sc, 22.0, 7.2, 4.5, mat_gear)
        # MOLLE PALS horizontal webbing strips on chest
        for wi in range(4):
            m.add_box(15.2, sy * 5.0, (118.0 + wi * 5.2) * sc, 1.4, 9.0, 2.0, mat_metal)

    if with_molle_pouches:
        # Triple front magazine shingle + bungee retention tabs
        for my in (-8.2, 0.0, 8.2):
            m.add_box(16.8, my, 121.0 * sc, 5.2, 6.8, 13.5 * sc, mat_gear)
            m.add_box(17.2, my, 128.5 * sc, 4.4, 5.6, 3.2, mat_metal)
        # Admin chest pouch + Velcro patch panel
        m.add_box(16.0, 0.0, 137.5 * sc, 3.6, 15.0, 8.0, mat_gear)

    if with_radio:
        # PRC tactical radio pouch on left chest/rib + flexible whip antenna + shoulder handset
        m.add_box(12.5, 14.5, 131.0 * sc, 6.5, 6.0, 14.0, mat_metal, rz=16.0)
        m.add_cyl(12.5, 15.2, 149.0 * sc, 0.7, 0.35, 28.0, 8, mat_metal)
        m.add_box(12.2, 11.2, 144.0 * sc, 4.0, 4.5, 7.5, mat_metal, ry=-20.0)


# ==============================================================================
# DETAILED WEAPONS & TACTICAL COMMAND TABLETS (cm)
# ==============================================================================
def _add_rifle_m4a1(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
) -> None:
    """Detailed M4A1 Carbine (receiver, SOPMOD stock, quad-rail, ACOG optic, PMAG, barrel, flash hider)."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lry=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, ry=lry) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=10, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(0.0, 0.0, 0.0, 22.0, 4.2, 7.2, mat_metal)              # Upper/lower receiver
    box(-18.0, 0.0, -0.5, 16.0, 3.8, 10.5, mat_gear)          # SOPMOD buttstock
    cyl_x(-22.0, -10.0, 0.0, 1.5, 1.8, 1.8, mat_metal)        # Buffer tube
    box(-4.5, 0.0, -7.2, 4.5, 3.0, 9.5, mat_gear, lry=22.0)   # Pistol grip
    box(6.5, 0.0, -9.5, 6.2, 2.8, 15.0, mat_gear, lry=-12.0)  # 30-rd curved PMAG
    box(20.0, 0.0, 0.8, 22.0, 4.6, 5.2, mat_metal)            # Quad-rail handguard
    box(18.0, 0.0, -4.5, 3.2, 3.0, 7.0, mat_gear)             # Vertical foregrip
    box(2.0, 0.0, 5.2, 11.0, 3.4, 3.8, mat_metal)             # ACOG / holographic optic
    cyl_x(31.0, 48.0, 0.0, 0.8, 1.3, 1.2, mat_metal)          # Barrel
    cyl_x(48.0, 53.0, 0.0, 0.8, 1.6, 1.5, mat_metal)          # Flash hider
    box(34.0, 0.0, 3.6, 3.2, 1.4, 4.5, mat_metal)             # Front sight post


def _add_rifle_ak12(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
) -> None:
    """Detailed AK-12 Carbine (ribbed receiver, folding polymer stock, top rail optic, curved 5.45 mag)."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lry=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, ry=lry) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=10, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(0.0, 0.0, 0.0, 24.0, 4.0, 6.8, mat_metal)               # Stamped receiver
    box(-19.0, 0.0, -1.0, 18.0, 3.4, 9.8, mat_gear, lry=6.0)    # Folding polymer stock
    box(-5.0, 0.0, -6.8, 4.2, 3.0, 9.5, mat_gear, lry=24.0)     # Pistol grip
    box(6.0, 0.0, -9.2, 6.4, 2.8, 16.5, mat_gear, lry=-18.0)    # Curved 5.45 mag
    box(20.0, 0.0, 0.6, 20.0, 4.2, 5.4, mat_gear)               # Polymer railed handguard
    box(3.0, 0.0, 5.0, 9.5, 3.2, 3.6, mat_metal)                # Red-dot optic
    cyl_x(30.0, 48.0, 0.0, 0.8, 1.25, 1.15, mat_metal)          # Barrel
    cyl_x(48.0, 54.0, 0.0, 0.8, 1.75, 1.65, mat_metal)          # Slotted AK-12 muzzle brake


def _add_rifle_aks74u(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
) -> None:
    """Detailed compact AKS-74U carbine with triangle skeleton stock & Krinkov flash suppressor."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lry=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, ry=lry) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=10, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(0.0, 0.0, 0.0, 22.0, 3.8, 6.6, mat_metal)
    # Triangle skeleton stock bars
    box(-18.0, 0.0, 2.2, 16.0, 1.8, 2.2, mat_metal)
    box(-18.0, 0.0, -2.5, 16.0, 1.8, 2.2, mat_metal, lry=14.0)
    box(-25.0, 0.0, -0.5, 2.4, 2.0, 8.8, mat_metal)
    box(-5.0, 0.0, -6.5, 4.0, 2.8, 9.0, mat_gear, lry=24.0)
    box(6.0, 0.0, -9.0, 6.2, 2.8, 16.0, mat_gear, lry=-20.0)
    box(16.0, 0.0, 0.5, 13.0, 4.2, 5.4, mat_gear)
    cyl_x(22.5, 31.0, 0.0, 0.8, 1.3, 1.3, mat_metal)
    cyl_x(31.0, 38.0, 0.0, 0.8, 2.2, 1.8, mat_metal)  # Krinkov conical booster


def _add_rifle_bullpup(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
) -> None:
    """Modern Indo-Pacific Bullpup Rifle (QBZ-191/95 silhouette: mag behind grip, full rail, optic)."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lry=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, ry=lry) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=10, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(-4.0, 0.0, 0.0, 38.0, 4.4, 8.2, mat_gear)               # Bullpup chassis
    box(-14.0, 0.0, -8.5, 6.2, 2.8, 14.5, mat_metal, lry=-14.0) # Rear bullpup mag behind grip!
    box(3.5, 0.0, -7.2, 4.2, 3.0, 9.5, mat_metal, lry=20.0)     # Forward pistol grip
    box(2.0, 0.0, 5.4, 26.0, 2.8, 2.6, mat_metal)               # Full-length top picatinny rail
    box(4.0, 0.0, 8.2, 10.0, 3.4, 3.6, mat_metal)               # Holographic optic
    cyl_x(15.0, 34.0, 0.0, 0.8, 1.35, 1.35, mat_metal)          # Barrel + tactical suppressor
    cyl_x(34.0, 46.0, 0.0, 0.8, 2.1, 2.1, mat_metal)


def _add_command_tablet(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_armor: int, mat_metal: int,
) -> None:
    """Ruggedized tactical command tablet with corner bumpers and recessed screen."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)
    res = m.bmesh.ops.create_cube(m.bm, size=1.0)
    m._tag_verts(res["verts"], mat_armor, xf @ m.Matrix.Diagonal((24.0, 17.0, 2.2, 1.0)), False)
    res_s = m.bmesh.ops.create_cube(m.bm, size=1.0)
    m._tag_verts(res_s["verts"], mat_metal, xf @ m._xform(0.0, 0.0, 0.9) @ m.Matrix.Diagonal((20.5, 13.5, 0.8, 1.0)), False)
    for dx in (-11.0, 11.0):
        for dy in (-7.5, 7.5):
            res_b = m.bmesh.ops.create_cube(m.bm, size=1.0)
            m._tag_verts(res_b["verts"], mat_metal, xf @ m._xform(dx, dy, 0.0) @ m.Matrix.Diagonal((3.5, 3.5, 2.8, 1.0)), False)


# ==============================================================================
# LEADER 1: SM_WW3_Leader_West_HD (~1.96m tall)
# ==============================================================================
def build_leader_west_hd(bpy, bmesh, Euler, Matrix, Vector):
    """NATO 4-Star Field General (~1.96m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.64, 0.48, 0.39, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Leader_West",    (0.24, 0.27, 0.20, 1.0), 0.02, 0.78, 0.30),
        ("Mat_TacGear",        (0.21, 0.19, 0.15, 1.0), 0.08, 0.66, 0.38),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.13, 1.0), 0.86, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Commanding asymmetric stance: left foot forward, right arm raised outward gesturing forward!
    anc = _build_human_body_base(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=198.0,
        l_foot=(9.0, 11.5, 8.0),
        r_foot=(-7.0, -11.5, -10.0),
        l_shoulder_to_hand=((2.0, 23.0, 151.0), (9.0, 24.0, 123.0), (20.0, 11.0, 115.0), "grip"),
        r_shoulder_to_hand=((1.0, -23.0, 151.0), (11.0, -32.0, 146.0), (33.0, -35.0, 162.0), "command_point"),
        has_beard=False,
        has_sunglasses=True,
    )
    sc = anc["sc"]
    hz = anc["head_top_z"] - 6.2

    # MOLLE plate carrier + mag pouches + radio + 4-star shoulder rank boards
    _add_plate_carrier(m, sc, MAT_GEAR, MAT_METAL, MAT_UNI, with_molle_pouches=True, with_radio=True)
    for sy in (-1.0, 1.0):
        m.add_box(1.0, sy * 15.5, 151.5 * sc, 13.0, 6.2, 2.2, MAT_UNI, rx=sy * -8.0)
        for si in range(4):  # 4-star general rank pips!
            m.add_sphere(1.0, sy * (12.6 + si * 2.1), 152.8 * sc, 0.75, 6, 4, MAT_METAL)

    # Iconic NATO Peaked Officer Cap with visor brim, dark chinstrap band & metallic cap badge
    m.add_cyl(1.4, 0.0, hz + 1.0, 10.6, 10.5, 4.2, 20, MAT_METAL)         # Cap band
    m.add_cyl(0.6, 0.0, hz + 5.2, 10.8, 13.2, 5.2, 20, MAT_UNI, ry=-6.0) # Tapered peaked crown
    m.add_sphere(0.4, 0.0, hz + 7.2, 13.0, 20, 8, MAT_UNI, sx=1.06, sy=1.02, sz=0.22, ry=-6.0)
    m.add_box(12.0, 0.0, hz - 0.6, 9.2, 15.2, 1.6, MAT_METAL, ry=18.0)    # Glossy visor brim
    m.add_box(12.6, 0.0, hz + 5.4, 1.8, 3.6, 4.2, MAT_METAL)              # Gold/metal NATO crest

    # Comms headset earcup on left ear + boom mic curving toward mouth
    m.add_cyl(1.2, 9.2, hz - 3.6, 3.8, 3.6, 3.2, 12, MAT_METAL, rx=90.0)
    m.add_strut((2.2, 10.2, hz - 4.2), (11.5, 3.2, hz - 8.2), 0.55, 0.42, 6, MAT_METAL)

    # M4A1 Carbine slung diagonally across chest/hip (barrel forward-right, supported by left hand)
    _add_rifle_m4a1(m, 20.5, 1.5, 113.0 * sc, rx=12.0, ry=28.0, rz=-42.0, mat_metal=MAT_METAL, mat_gear=MAT_GEAR)
    m.add_strut((3.0, 12.0, 146.0 * sc), (14.0, 8.0, 114.0 * sc), 0.7, 0.7, 6, MAT_GEAR)  # Rifle sling

    return m.finalize(bpy, "SM_WW3_Leader_West_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# LEADER 2: SM_WW3_Leader_East_HD (~1.96m tall)
# ==============================================================================
def build_leader_east_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Eastern/Russian Senior Field Marshal (~1.96m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.62, 0.47, 0.38, 1.0), 0.00, 0.58, 0.32),
        ("Mat_Leader_East",    (0.18, 0.22, 0.16, 1.0), 0.02, 0.78, 0.30),
        ("Mat_TacGear",        (0.14, 0.14, 0.12, 1.0), 0.08, 0.68, 0.38),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.12, 1.0), 0.88, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Pose: Right hand holding AK-12 carbine angled forward-down; Left hand braced firmly on belt!
    anc = _build_human_body_base(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=196.0,
        l_foot=(5.0, 11.5, 6.0),
        r_foot=(-5.0, -11.5, -8.0),
        l_shoulder_to_hand=((0.0, 23.5, 150.0), (-4.0, 33.5, 123.0), (2.0, 20.5, 104.0), "grip"),
        r_shoulder_to_hand=((1.0, -23.5, 150.0), (7.0, -29.0, 123.0), (19.0, -24.0, 108.0), "grip"),
        has_beard=False,
        has_sunglasses=False,
        shoulder_scale=1.06,
    )
    sc = anc["sc"]
    hz = anc["head_top_z"] - 6.2

    # Armored Heavy Field Trench-Coat Skirt flaring cleanly over boots (Z: 48 .. 104 * sc)
    coat_rings = []
    for dz_c, rx_f, rx_b, ry_c in (
        ( 48.0 * sc, 18.2, 22.5, 25.8),
        ( 72.0 * sc, 16.0, 19.5, 22.5),
        (102.0 * sc, 13.0, 13.8, 19.0),
    ):
        ring = []
        for si in range(20):
            ang = (2.0 * math.pi * si) / 20.0
            ca, sa = math.cos(ang), math.sin(ang)
            if ca > 0.85 and dz_c < 85.0 * sc:
                ca = 0.85
            rx_u = rx_f if ca >= 0.0 else rx_b
            ring.append((ca * rx_u, sa * ry_c, dz_c))
        coat_rings.append(ring)
    m.add_loft_pts(coat_rings, MAT_UNI, cap_start=False, cap_end=True, smooth=True)

    # Chest armor plate + Sam Browne officer cross-belt + twin broad Marshal shoulder epaulets
    m.add_frustum(11.4, 0.0, 114.0 * sc, 7.0, 27.0, 5.2, 24.0, 28.0 * sc, MAT_GEAR, ry=-4.0)
    m.add_frustum(-10.8, 0.0, 114.0 * sc, 7.0, 27.0, 5.2, 24.0, 28.0 * sc, MAT_GEAR, ry=4.0)
    m.add_strut((13.0, -11.0, 102.0 * sc), (12.0, 12.0, 147.0 * sc), 2.2, 2.2, 8, MAT_GEAR)  # Front cross-belt
    m.add_strut((-11.5, 12.0, 147.0 * sc), (-12.5, -11.0, 102.0 * sc), 2.2, 2.2, 8, MAT_GEAR) # Rear cross-belt
    for sy in (-1.0, 1.0):
        m.add_box(1.0, sy * 16.5, 151.5 * sc, 14.0, 7.2, 2.8, MAT_METAL, rx=sy * -10.0)  # Marshal epaulets
        m.add_box(1.0, sy * 16.5, 153.2 * sc, 11.5, 5.4, 1.2, MAT_UNI, rx=sy * -10.0)

    # Field Binoculars slung on chest + lanyard
    bx, bz = 16.2, 134.0 * sc
    for sy in (-3.2, 3.2):
        m.add_cyl(bx, sy, bz, 2.9, 2.2, 12.0, 12, MAT_METAL, rx=12.0, ry=26.0)
    m.add_box(bx, 0.0, bz + 1.5, 4.5, 6.8, 3.4, MAT_GEAR, ry=26.0)
    m.add_strut((14.5, -3.5, 138.0 * sc), (9.0, -8.0, 154.0 * sc), 0.5, 0.5, 6, MAT_GEAR)
    m.add_strut((14.5,  3.5, 138.0 * sc), (9.0,  8.0, 154.0 * sc), 0.5, 0.5, 6, MAT_GEAR)

    # Iconic Wide-Crowned Soviet/Russian Officer Visor Cap with emblem badge
    m.add_cyl(1.4, 0.0, hz + 0.8, 10.6, 10.5, 4.4, 22, MAT_GEAR)          # Cap band
    m.add_cyl(0.4, 0.0, hz + 5.8, 11.0, 16.4, 6.2, 22, MAT_UNI, ry=-8.0)  # Wide flared crown!
    m.add_sphere(-0.2, 0.0, hz + 8.6, 16.2, 22, 8, MAT_UNI, sx=1.08, sy=1.06, sz=0.18, ry=-8.0)
    m.add_box(12.2, 0.0, hz - 0.8, 9.6, 15.6, 1.8, MAT_METAL, ry=20.0)     # Glossy peaked visor
    m.add_box(14.0, 0.0, hz + 5.6, 2.0, 4.0, 4.6, MAT_METAL)               # Emblem cockade

    # AK-12 Carbine held cleanly at right hip angled forward-down
    _add_rifle_ak12(m, 23.0, -23.0, 103.0 * sc, rx=6.0, ry=18.0, rz=-8.0, mat_metal=MAT_METAL, mat_gear=MAT_GEAR)

    return m.finalize(bpy, "SM_WW3_Leader_East_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# LEADER 3: SM_WW3_Leader_Axis_HD (~1.95m tall)
# ==============================================================================
def build_leader_axis_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Middle-Eastern / Asymmetric Coalition Commander (~1.95m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.52, 0.36, 0.26, 1.0), 0.00, 0.58, 0.32),
        ("Mat_Leader_Axis",    (0.48, 0.41, 0.30, 1.0), 0.02, 0.82, 0.28),
        ("Mat_TacGear",        (0.18, 0.14, 0.11, 1.0), 0.06, 0.72, 0.34),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.12, 1.0), 0.88, 0.35, 0.62),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Pose: Left hand holding ruggedized tactical command tablet; Right hand holding compact AKS-74U rifle!
    anc = _build_human_body_base(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=194.0,
        l_foot=(7.0, 11.5, 8.0),
        r_foot=(-6.0, -11.5, -8.0),
        l_shoulder_to_hand=((1.0, 23.0, 148.0), (5.0, 27.0, 121.0), (22.0, 14.0, 125.0), "flat_pad"),
        r_shoulder_to_hand=((1.0, -23.0, 148.0), (6.0, -28.0, 121.0), (19.0, -22.5, 108.0), "grip"),
        has_beard=True,
        has_sunglasses=False,
    )
    sc = anc["sc"]
    hz = anc["head_top_z"] - 6.0

    # Tactical desert officer tunic skirt + draped waist sash
    m.add_cyl(0.0, 0.0, 88.0 * sc, 19.6, 17.8, 22.0 * sc, 18, MAT_UNI)
    m.add_cyl(0.2, 0.0, 102.0 * sc, 19.2, 18.8, 8.5, 18, MAT_GEAR)  # Waist sash

    # Tactical chest rig with frag grenades, mag pouches & comms radio
    _add_plate_carrier(m, sc, MAT_GEAR, MAT_METAL, MAT_UNI, with_molle_pouches=True, with_radio=True)
    for gy in (-12.5, -8.0):
        m.add_sphere(16.2, gy, 134.0 * sc, 2.8, 10, 8, MAT_METAL, sx=0.9, sy=0.9, sz=1.25)  # Frag grenades

    # Draped Shoulder Cloak / Scarf flowing across upper chest & back
    m.add_limb_chain([
        ((13.0, -14.0, 138.0 * sc), 5.2, 2.6),
        (( 8.0, -17.0, 149.0 * sc), 6.2, 3.2),
        ((-9.0, -11.0, 151.0 * sc), 7.5, 3.5),
        ((-12.5,  0.0, 148.0 * sc), 9.0, 3.8),
        ((-9.0,  11.0, 151.0 * sc), 7.5, 3.5),
        (( 8.0,  17.0, 149.0 * sc), 6.2, 3.2),
        ((13.0,  14.0, 138.0 * sc), 5.2, 2.6),
    ], 10, MAT_UNI, smooth=True)
    # Rear cloak cape drape down back
    m.add_frustum(-13.5, 0.0, 74.0 * sc, 4.0, 44.0, 5.5, 34.0, 74.0 * sc, MAT_UNI, ry=5.0)

    # Wrapped Officer Turban / Shemagh Headdress seated tightly on brow with agal cord & side folds
    m.add_cyl(1.0, 0.0, hz + 0.6, 10.8, 11.4, 3.8, 20, MAT_UNI)
    m.add_sphere(0.8, 0.0, hz + 3.4, 12.6, 20, 12, MAT_UNI, sx=1.14, sy=1.10, sz=0.76)
    m.add_cyl(0.8, 0.0, hz + 5.2, 12.4, 12.2, 2.8, 20, MAT_METAL)  # Black agal cord ring
    for sy in (-1.0, 1.0):
        m.add_limb_chain([
            ((1.5, sy * 9.8, hz + 1.2), 3.4, 2.0),
            ((-1.5, sy * 11.0, hz - 8.5), 3.8, 2.2),
            ((-3.2, sy * 12.0, hz - 17.5), 4.2, 1.8),
        ], 8, MAT_UNI, smooth=True)

    # Left Hand holding Ruggedized Tactical Command Tablet + Right Hand holding AKS-74U
    _add_command_tablet(m, 26.0, 13.5, 129.0 * sc, rx=-14.0, ry=-32.0, rz=-18.0, mat_armor=MAT_GEAR, mat_metal=MAT_METAL)
    _add_rifle_aks74u(m, 22.0, -21.5, 101.0 * sc, rx=8.0, ry=22.0, rz=-8.0, mat_metal=MAT_METAL, mat_gear=MAT_GEAR)

    return m.finalize(bpy, "SM_WW3_Leader_Axis_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# LEADER 4: SM_WW3_Leader_Pac_HD (~1.94m tall)
# ==============================================================================
def build_leader_pac_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Indo-Pacific High-Tech Field Commander (~1.94m tall, -Y Blender fwd -> +Y UE -> +X via bAlignYaw90)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.59, 0.45, 0.34, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Leader_Pac",     (0.19, 0.24, 0.22, 1.0), 0.04, 0.76, 0.32),
        ("Mat_TacGear",        (0.13, 0.16, 0.18, 1.0), 0.14, 0.58, 0.44),
        ("Mat_Metal_Gunmetal", (0.10, 0.12, 0.14, 1.0), 0.88, 0.32, 0.66),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Pose: Right arm holding modern bullpup rifle; Left forearm holding tactical datapad!
    anc = _build_human_body_base(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=198.0,
        l_foot=(7.0, 11.0, 6.0),
        r_foot=(-6.0, -11.0, -8.0),
        l_shoulder_to_hand=((1.0, 22.5, 151.0), (5.0, 26.0, 123.0), (22.0, 13.0, 126.0), "flat_pad"),
        r_shoulder_to_hand=((1.0, -22.5, 151.0), (7.0, -28.0, 124.0), (20.0, -22.0, 111.0), "grip"),
        has_beard=False,
        has_sunglasses=False,
    )
    sc = anc["sc"]
    hz = anc["head_top_z"] - 7.0

    # Sleek Combat Exoshell Plate Carrier + Curved Armored Neck Collar + Shoulder Exo-Struts & Comms Antenna
    _add_plate_carrier(m, sc, MAT_GEAR, MAT_METAL, MAT_UNI, with_molle_pouches=True, with_radio=False)
    m.add_cyl(0.6, 0.0, 153.5 * sc, 13.2, 11.8, 7.5, 16, MAT_GEAR)        # Curved ballistic neck collar
    m.add_box(-13.5, 0.0, 128.0 * sc, 8.0, 14.0, 36.0 * sc, MAT_METAL)     # Exoshell dorsal spine power pack
    for sy in (-1.0, 1.0):
        # Angular shoulder exo-pauldrons & forearm exo-rails
        m.add_box(1.0, sy * 21.5, 148.0 * sc, 13.5, 5.5, 11.0, MAT_GEAR, rx=sy * -16.0)
        m.add_strut((-11.0, sy * 6.0, 142.0 * sc), (1.0, sy * 20.0, 150.0 * sc), 1.4, 1.2, 8, MAT_METAL)
    # Tall tactical shoulder comms antenna on left back
    m.add_box(-11.0, 12.0, 142.0 * sc, 5.0, 5.0, 10.0, MAT_METAL)
    m.add_cyl(-11.5, 12.5, 164.0 * sc, 0.7, 0.3, 38.0, 8, MAT_METAL)

    # Angled Tactical Officer Beret seated cleanly on brow + High-Tech Ballistic Eyepiece HUD Visor
    m.add_cyl(1.2, 0.0, hz + 0.4, 10.5, 10.4, 3.2, 20, MAT_METAL)
    m.add_sphere(0.6, -1.6, hz + 3.0, 12.4, 20, 10, MAT_UNI, sx=1.10, sy=1.16, sz=0.48, rx=-16.0)
    m.add_box(10.6, 3.8, hz + 1.6, 1.8, 3.6, 3.8, MAT_METAL)  # Beret flash badge
    # Ballistic monocle eyepiece visor mounted from right temple over right eye
    m.add_box(3.0, -7.8, hz - 3.2, 7.5, 2.2, 2.8, MAT_METAL)
    m.add_box(11.4, -3.2, hz - 3.4, 1.6, 6.4, 3.0, MAT_METAL, rz=12.0)

    # Modern Bullpup Rifle (Right Hand) + Tactical Datapad (Left Hand)
    _add_rifle_bullpup(m, 23.0, -21.0, 106.0 * sc, rx=6.0, ry=18.0, rz=-8.0, mat_metal=MAT_METAL, mat_gear=MAT_GEAR)
    _add_command_tablet(m, 25.5, 13.0, 128.0 * sc, rx=-12.0, ry=-30.0, rz=-16.0, mat_armor=MAT_GEAR, mat_metal=MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Leader_Pac_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# DEFENSE 1: SM_WW3_Def_AutocannonBunker_HD (~5.8m x 5.8m x 3.8m tall, +X fwd)
# ==============================================================================
def build_autocannon_bunker_hd(bpy, bmesh, Euler, Matrix, Vector):
    """CoH3/MW Fortified Concrete Autocannon Pillbox Bunker (+X forward, z_min = 0.0)."""
    MAT_CONC, MAT_ARMOR, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Def_Concrete",   (0.46, 0.45, 0.41, 1.0), 0.02, 0.88, 0.25),
        ("Mat_Def_Armor",      (0.24, 0.27, 0.21, 1.0), 0.22, 0.56, 0.42),
        ("Mat_Metal_Gunmetal", (0.12, 0.13, 0.15, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",    (0.05, 0.22, 0.32, 1.0), 0.22, 0.07, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Grounded Reinforced Concrete Foundation Plinth (5.80m x 5.80m footprint, Z: 0 .. 28 cm)
    oct_base = [
        ( 288.0 * math.cos(2 * math.pi * (i + 0.5) / 8.0),
          288.0 * math.sin(2 * math.pi * (i + 0.5) / 8.0))
        for i in range(8)
    ]
    m.add_polygon_prism(oct_base, 0.0, 26.0, MAT_CONC)

    # 2. Staggered Sandbag Perimeter Revetment Collar around base (Z: 12 .. 76 cm, reaching +-290 cm!)
    for ring_i, (r_sb, z_sb, n_bags) in enumerate(((266.0, 20.0, 24), (254.0, 40.0, 22), (242.0, 60.0, 20))):
        for bi in range(n_bags):
            ang_deg = (360.0 * (bi + 0.5 * (ring_i % 2))) / n_bags
            ang = math.radians(ang_deg)
            # Leave rear blast door entryway open around 180 deg (-X)
            if abs(math.degrees(math.atan2(math.sin(ang), math.cos(ang)))) > 152.0:
                continue
            bx = math.cos(ang) * r_sb
            by = math.sin(ang) * r_sb
            m.add_sandbag(bx, by, z_sb, 34.0, 56.0, 20.0, rz=ang_deg, mat_idx=MAT_CONC)

    # 3. Heavy Octagonal Sloped Reinforced-Concrete Casemate (Z: 24 .. 224 cm)
    casemate_rings = [
        [(246.0 * math.cos(2 * math.pi * (i + 0.5) / 8.0),
          246.0 * math.sin(2 * math.pi * (i + 0.5) / 8.0), 24.0) for i in range(8)],
        [(228.0 * math.cos(2 * math.pi * (i + 0.5) / 8.0),
          228.0 * math.sin(2 * math.pi * (i + 0.5) / 8.0), 120.0) for i in range(8)],
        [(196.0 * math.cos(2 * math.pi * (i + 0.5) / 8.0),
          196.0 * math.sin(2 * math.pi * (i + 0.5) / 8.0), 216.0) for i in range(8)],
    ]
    m.add_loft_pts(casemate_rings, MAT_CONC, cap_start=True, cap_end=True, smooth=False)

    # Concrete Roof Overhang Slab & Raised Parapet Collar (Z: 214 .. 244 cm)
    oct_roof = [
        (214.0 * math.cos(2 * math.pi * (i + 0.5) / 8.0),
         214.0 * math.sin(2 * math.pi * (i + 0.5) / 8.0))
        for i in range(8)
    ]
    m.add_polygon_prism(oct_roof, 214.0, 238.0, MAT_CONC)

    # 8 Corner Concrete Buttress Ribs + Steel Lifting/Tie-Down Rings
    for i in range(8):
        ang = 2.0 * math.pi * (i + 0.5) / 8.0
        ca, sa = math.cos(ang), math.sin(ang)
        m.add_beam((ca * 242.0, sa * 242.0, 32.0), (ca * 204.0, sa * 204.0, 214.0), 28.0, 26.0, MAT_CONC)

    # 4. Recessed Armored Firing / Vision Slits on 5 Forward & Flank Faces
    for face_deg in (0.0, 45.0, -45.0, 90.0, -90.0):
        rad = math.radians(face_deg)
        fx, fy = math.cos(rad), math.sin(rad)
        # Concrete recessed embrasure eyebrow + armored steel vision slit frame + dark optic backing
        m.add_box(fx * 198.0, fy * 198.0, 166.0, 28.0, 118.0, 14.0, MAT_CONC, rz=face_deg)
        m.add_box(fx * 194.0, fy * 194.0, 142.0, 22.0, 104.0, 24.0, MAT_METAL, rz=face_deg)
        m.add_box(fx * 199.0, fy * 199.0, 142.0, 14.0, 88.0, 11.0, MAT_OPTIC, rz=face_deg)
        # Armored steel vertical slit dividers
        for sy_d in (-24.0, 24.0):
            dx_d = -math.sin(rad) * sy_d
            dy_d =  math.cos(rad) * sy_d
            m.add_box(fx * 202.0 + dx_d, fy * 202.0 + dy_d, 142.0, 10.0, 6.0, 18.0, MAT_METAL, rz=face_deg)

    # 5. Rear Armored Blast Door Entry Alcove (-X: -245 .. -285 cm)
    m.add_box(-226.0, 0.0, 110.0, 46.0, 134.0, 174.0, MAT_CONC)       # Entryway concrete frame
    m.add_box(-246.0, 0.0, 104.0, 16.0, 96.0, 154.0, MAT_ARMOR)       # Heavy armored blast door
    m.add_box(-254.0, 0.0, 104.0, 6.0, 78.0, 138.0, MAT_METAL)        # Inner blast door plate
    m.add_cyl(-257.0, 16.0, 106.0, 9.0, 9.0, 6.0, 12, MAT_METAL, ry=90.0)  # Locking handwheel
    for hz_d in (58.0, 146.0):
        m.add_box(-254.0, -40.0, hz_d, 10.0, 18.0, 10.0, MAT_METAL)   # Heavy hinges
    # Rear concrete steps (Z: 0 .. 26 cm)
    m.add_box(-266.0, 0.0, 13.0, 38.0, 128.0, 26.0, MAT_CONC)
    # Rear ventilation exhaust louvers
    for sy_v in (-1.0, 1.0):
        m.add_box(-218.0, sy_v * 92.0, 176.0, 18.0, 36.0, 28.0, MAT_METAL)

    # 6. Rooftop Armored Turret Ring + Remote 30mm Unmanned Autocannon Turret (Z: 238 .. 380 cm = 3.80m!)
    tz = 238.0
    m.add_cyl(0.0, 0.0, tz + 10.0, 112.0, 106.0, 20.0, 24, MAT_METAL)       # Armored turret race ring
    m.add_cyl(0.0, 0.0, tz + 26.0,  94.0,  86.0, 14.0, 20, MAT_ARMOR)       # Slewing pedestal
    # Faceted unmanned 30mm turret housing
    turret_pts = [
        (-86.0, -68.0), (54.0, -72.0), (96.0, -44.0),
        ( 96.0,  44.0), (54.0,  72.0), (-86.0,  68.0),
    ]
    m.add_polygon_prism(turret_pts, tz + 32.0, tz + 84.0, MAT_ARMOR)
    m.add_frustum(0.0, 0.0, tz + 84.0, 168.0, 130.0, 136.0, 104.0, 16.0, MAT_ARMOR)

    # Central Armored Gun Mantlet + Long Fluted 30mm Autocannon Barrel + Slotted Muzzle Brake
    gz = tz + 62.0
    m.add_box(84.0, 0.0, gz, 46.0, 44.0, 34.0, MAT_ARMOR)                   # Armored gun cradle
    m.add_cyl_x(98.0, 148.0, 0.0, gz, 12.0, 10.5, 16, MAT_METAL)            # Recoil recuperator sleeve
    m.add_cyl_x(148.0, 268.0, 0.0, gz, 5.8, 5.0, 14, MAT_METAL)             # 30mm heavy barrel
    # Cooling flutes along 30mm barrel
    for fx_b in (164.0, 192.0, 220.0):
        m.add_cyl_x(fx_b, fx_b + 14.0, 0.0, gz, 6.8, 6.8, 12, MAT_METAL)
    m.add_hollow_tube(276.0, 0.0, gz, 8.6, 4.6, 20.0, 14, MAT_METAL)        # Slotted 30mm muzzle brake!
    # Coaxial 7.62mm MG right of mantlet
    m.add_cyl_x(96.0, 154.0, -24.0, gz - 2.0, 2.2, 1.8, 10, MAT_METAL)

    # Twin Side 30mm Dual-Feed Ammo Hoppers
    for sy in (-1.0, 1.0):
        m.add_box(-8.0, sy * 84.0, gz - 2.0, 96.0, 30.0, 42.0, MAT_ARMOR)
        m.add_box(-8.0, sy * 100.0, gz - 2.0, 74.0, 4.0, 26.0, MAT_METAL)
        # Smoke grenade discharger pods on turret cheeks
        m.add_smoke_pod(58.0, sy * 68.0, tz + 56.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=22.0)

    # Elevated Gimballed Thermal / EO Sensor Optic Ball + Whip Antenna (Z up to 380.0 cm = 3.80m!)
    m.add_cyl(-22.0, 42.0, tz + 106.0, 12.0, 10.0, 16.0, 12, MAT_METAL)
    m.add_sphere(-22.0, 42.0, tz + 124.0, 16.0, 14, 10, MAT_ARMOR)
    m.add_box(-7.0, 42.0, tz + 124.0, 8.0, 18.0, 14.0, MAT_OPTIC)          # Thermal sensor aperture
    m.add_cyl(-68.0, -48.0, tz + 106.0, 4.5, 3.8, 14.0, 8, MAT_METAL)
    m.add_cyl(-68.0, -48.0, tz + 126.0, 1.2, 0.5, 32.0, 8, MAT_METAL)       # Antenna top -> ~380 cm!

    return m.finalize(bpy, "SM_WW3_Def_AutocannonBunker_HD", mats, weld_dist=0.05)


# ==============================================================================
# DEFENSE 2: SM_WW3_Def_MissileBattery_HD (~7.2m x 6.4m x 4.6m tall, +X fwd)
# ==============================================================================
def build_missile_battery_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Fortified Base Air-Defense Patriot / S-400 / Iron Dome Stationary Missile Battery (+X fwd, z_min=0)."""
    MAT_CONC, MAT_ARMOR, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Def_Concrete",   (0.47, 0.46, 0.42, 1.0), 0.02, 0.88, 0.25),
        ("Mat_Def_Armor",      (0.25, 0.28, 0.22, 1.0), 0.22, 0.54, 0.44),
        ("Mat_Metal_Gunmetal", (0.12, 0.13, 0.15, 1.0), 0.88, 0.35, 0.65),
        ("Mat_Optic_Glass",    (0.05, 0.23, 0.34, 1.0), 0.22, 0.07, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Heavy Reinforced Concrete Blast Pad (7.20m X x 6.40m Y, Z: 0 .. 24 cm)
    #    X: -360 .. +360 cm, Y: -320 .. +320 cm
    m.add_box(0.0, 0.0, 11.0, 712.0, 632.0, 22.0, MAT_CONC)
    # Beveled perimeter pad curb & blast deflector steel grille under launcher
    m.add_box(60.0, 0.0, 23.0, 320.0, 280.0, 4.0, MAT_METAL)
    for gi in range(9):
        m.add_box(-76.0 + gi * 34.0, 0.0, 26.0, 10.0, 268.0, 3.0, MAT_ARMOR)

    # 2. Rear & Flank Fortified Hazard Blast Wall + Sandbag Revetment Collar (Z: 22 .. 138 cm)
    #    Rear blast wall (-X = -325 cm) with angled concrete buttresses & steel hazard armor caps
    m.add_box(-324.0, 0.0, 78.0, 36.0, 580.0, 112.0, MAT_CONC)
    for wi in range(11):
        wy_b = -260.0 + wi * 52.0
        # Alternating armor/concrete hazard chevron ribs along blast wall
        m.add_box(-304.0, wy_b, 82.0, 10.0, 26.0, 96.0, MAT_ARMOR if wi % 2 == 0 else MAT_METAL)
        m.add_beam((-344.0, wy_b, 22.0), (-328.0, wy_b, 128.0), 18.0, 18.0, MAT_CONC)
    # Side blast walls (Y = +-295 cm, X: -320 .. +60 cm)
    for sy in (-1.0, 1.0):
        m.add_box(-130.0, sy * 296.0, 68.0, 380.0, 32.0, 92.0, MAT_CONC)
        m.add_box(-130.0, sy * 296.0, 118.0, 372.0, 36.0, 10.0, MAT_METAL)

    # Staggered multi-tier Sandbag Revetment along front & outer side perimeters (reaching X=+-360, Y=+-320!)
    for ix in range(-320, 330, 50):
        m.add_sandbag(float(ix),  302.0, 30.0, 34.0, 52.0, 18.0, 90.0, MAT_CONC)
        m.add_sandbag(float(ix), -302.0, 30.0, 34.0, 52.0, 18.0, 90.0, MAT_CONC)
        if ix > 60:
            m.add_sandbag(float(ix) - 22.0,  298.0, 48.0, 30.0, 48.0, 16.0, 88.0, MAT_CONC)
            m.add_sandbag(float(ix) - 22.0, -298.0, 48.0, 30.0, 48.0, 16.0, 92.0, MAT_CONC)
    for iy in range(-270, 280, 50):
        m.add_sandbag( 342.0, float(iy), 30.0, 34.0, 52.0, 18.0, 0.0, MAT_CONC)
        m.add_sandbag( 338.0, float(iy) + 20.0, 48.0, 30.0, 48.0, 16.0, 4.0, MAT_CONC)
        m.add_sandbag( 334.0, float(iy), 65.0, 28.0, 44.0, 15.0, -4.0, MAT_CONC)
        m.add_sandbag(-344.0, float(iy), 30.0, 34.0, 52.0, 18.0, 0.0, MAT_CONC)

    # 3. Armored Fire-Control Phased-Array Radar Shelter (Port Rear: X=-155, Y=+188, Z: 22 .. 220 cm)
    rx_s, ry_s = -155.0, 188.0
    m.add_box(rx_s, ry_s, 112.0, 210.0, 164.0, 180.0, MAT_ARMOR)      # Armored shelter box
    m.add_box(rx_s, ry_s, 206.0, 218.0, 172.0, 14.0, MAT_METAL)       # Roof armor deck
    # Shelter side access door + HVAC cooling louvers
    m.add_box(rx_s - 20.0, ry_s - 84.0, 96.0, 64.0, 8.0, 128.0, MAT_METAL)
    m.add_box(rx_s + 54.0, ry_s - 84.0, 134.0, 52.0, 8.0, 48.0, MAT_METAL)
    for li in range(4):
        m.add_box(rx_s + 54.0, ry_s - 88.0, 118.0 + li * 10.0, 42.0, 4.0, 4.0, MAT_ARMOR)

    # Prominent Angled Octagonal Phased-Array Radar Face atop shelter (+X forward-upward, Z up to ~395 cm!)
    rad_cx, rad_cy, rad_cz = rx_s + 42.0, ry_s, 305.0
    m.add_cyl(rad_cx - 24.0, rad_cy, 228.0, 44.0, 40.0, 34.0, 16, MAT_METAL)  # Radar azimuth pedestal
    oct_r = 82.0
    oct_yz = [(math.cos(2.0 * math.pi * (i + 0.5) / 8.0) * oct_r,
               math.sin(2.0 * math.pi * (i + 0.5) / 8.0) * oct_r) for i in range(8)]
    # Build octagonal armored housing + inset phased-array emitter face angled skyward (-26 deg pitch)
    oct_back = [(-26.0, py * 1.06, pz * 1.06) for py, pz in oct_yz]
    oct_front = [(12.0, py, pz) for py, pz in oct_yz]
    vs_b = [m.bm.verts.new(p) for p in oct_back]
    vs_f = [m.bm.verts.new(p) for p in oct_front]
    f_b = m.bm.faces.new(list(reversed(vs_b))); f_b.material_index = MAT_ARMOR
    f_f = m.bm.faces.new(vs_f); f_f.material_index = MAT_OPTIC  # Phased-array radar face!
    for i in range(8):
        j = (i + 1) % 8
        fe = m.bm.faces.new((vs_b[i], vs_b[j], vs_f[j], vs_f[i]))
        fe.material_index = MAT_ARMOR
    m.bmesh.ops.transform(m.bm, matrix=m._xform(rad_cx, rad_cy, rad_cz, ry=-26.0), verts=vs_b + vs_f)
    # Radar rear cooling fins & IFF bar above octagonal dish
    m.add_box(rad_cx + 12.0, rad_cy, rad_cz + 86.0, 14.0, 88.0, 14.0, MAT_METAL, ry=-26.0)

    # 4. Heavy Diesel Generator Unit + Cable Conduits (Starboard Rear: X=-195, Y=-180, Z: 22 .. 154 cm)
    gx_u, gy_u = -195.0, -180.0
    m.add_box(gx_u, gy_u, 82.0, 164.0, 118.0, 120.0, MAT_METAL)
    m.add_box(gx_u, gy_u, 144.0, 170.0, 124.0, 10.0, MAT_ARMOR)
    m.add_cyl(gx_u - 44.0, gy_u - 36.0, 172.0, 9.0, 8.0, 52.0, 10, MAT_METAL)  # Exhaust muffler stack
    for vi in range(5):
        m.add_box(gx_u - 52.0 + vi * 26.0, gy_u + 60.0, 88.0, 12.0, 4.0, 68.0, MAT_ARMOR)
    # Heavy armored power/data cable trays running across pad to launcher pedestal
    m.add_beam((rx_s + 40.0, ry_s - 70.0, 26.0), (50.0, 20.0, 26.0), 16.0, 8.0, MAT_METAL)
    m.add_beam((gx_u + 60.0, gy_u + 50.0, 26.0), (50.0, -50.0, 26.0), 16.0, 8.0, MAT_METAL)

    # 5. Elevated 4-Cell Inclined SAM Missile Canister Launcher Rack Aimed Skyward (+38 deg, Z up to 460.0 cm!)
    lx_p, ly_p = 74.0, -34.0
    # Heavy turntable slewing pedestal + twin side trunnion stanchions
    m.add_cyl(lx_p, ly_p, 48.0, 96.0, 90.0, 48.0, 20, MAT_METAL)
    m.add_cyl(lx_p, ly_p, 88.0, 82.0, 76.0, 32.0, 20, MAT_ARMOR)
    for sy_t in (-1.0, 1.0):
        m.add_frustum(lx_p - 12.0, ly_p + sy_t * 78.0, 92.0, 104.0, 28.0, 68.0, 24.0, 112.0, MAT_ARMOR)
        # Twin hydraulic elevation rams tilting launcher rack to +38 deg
        m.add_strut((lx_p + 28.0, ly_p + sy_t * 58.0, 96.0), (lx_p + 68.0, ly_p + sy_t * 58.0, 204.0), 6.5, 5.0, 10, MAT_METAL)

    # 4-Cell Missile Canister Rack pitched +38 deg skyward (Blender ry = -38.0 deg raises +X end UP!)
    # Pivot at (lx_p, ly_p, 198.0); canister length = 420 cm -> front tip Z ~ 460 cm!
    elev_deg = -38.0
    xf_rack = m._xform(lx_p + 24.0, ly_p, 255.0, ry=elev_deg)

    def rack_box(lx, ly, lz, sx, sy, sz, mat):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf_rack @ m._xform(lx, ly, lz) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def rack_cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=12, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf_rack @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    # Structural steel launcher cradle & rear blast deflector frame
    rack_box(-20.0, 0.0, -34.0, 290.0, 186.0, 18.0, MAT_METAL)
    for bi in (-110.0, 0.0, 110.0):
        rack_box(bi, 0.0, 24.0, 22.0, 206.0, 106.0, MAT_METAL)

    # 4 Heavy Ribbed Rectangular/Beveled Patriot-Style SAM Canisters (2x2 array)
    cell_offsets = [
        (-52.0, -14.0), (52.0, -14.0),
        (-52.0,  62.0), (52.0,  62.0),
    ]
    for cy_c, cz_c in cell_offsets:
        rack_box(0.0, cy_c, cz_c, 420.0, 68.0, 64.0, MAT_ARMOR)              # Main armored SAM canister
        # Structural stiffening rib collars along canister
        for rx_c in (-165.0, -65.0, 35.0, 135.0):
            rack_box(rx_c, cy_c, cz_c, 12.0, 74.0, 70.0, MAT_METAL)
        # Forward frangible launch cover bezel & optic/umbilical port
        rack_box(212.0, cy_c, cz_c, 8.0, 62.0, 58.0, MAT_METAL)
        rack_box(216.0, cy_c, cz_c, 4.0, 48.0, 44.0, MAT_OPTIC)
        # Rear exhaust blowout nozzle cap
        rack_cyl_x(-218.0, -206.0, cy_c, cz_c, 26.0, 28.0, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Def_MissileBattery_HD", mats, weld_dist=0.05)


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
    expected_z_min: float = 0.0, min_tris: int = 3501,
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
        world_pts = [mw @ v.co for v in me.vertices]
        for wp in world_pts:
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

    specs: List[Tuple[str, Callable, List[str], float, str]] = [
        (
            "SM_WW3_Leader_West_HD",
            lambda: build_leader_west_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Leader_West", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Leader_East_HD",
            lambda: build_leader_east_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Leader_East", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Leader_Axis_HD",
            lambda: build_leader_axis_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Leader_Axis", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Leader_Pac_HD",
            lambda: build_leader_pac_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Leader_Pac", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Def_AutocannonBunker_HD",
            lambda: build_autocannon_bunker_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Def_Concrete", "Mat_Def_Armor", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            "+X_blender/+X_gltf/+X_ue",
        ),
        (
            "SM_WW3_Def_MissileBattery_HD",
            lambda: build_missile_battery_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Def_Concrete", "Mat_Def_Armor", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            "+X_blender/+X_gltf/+X_ue",
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats, exp_z_min, fwd_axis in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(
            bpy, out_path, expected_mats,
            expected_z_min=exp_z_min, min_tris=3501,
        )
        info["forward_axis"] = fwd_axis
        results.append(info)
        print(
            f"  [OK] {stem}.glb | {info['bytes']:,d} B | {info['verts']:,d}v / {info['tris']:,d} tris | "
            f"dims={info['dims_m']}m | z_min={info['z_min_m']}m | uvs={info['uv_bounds']} | mats={info['materials']}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 6 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle9_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle9Units] Built & re-import verified {len(results)}/6 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
