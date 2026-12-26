#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 6 HD Armor, Logistics & 3D Bridge Builder (Blender 5.3.1)
=============================================================================
Builds and exports 5 hyper-realistic Modern Warfare / CoH3-grade, Smart-UV-mapped
PBR `.glb` meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle6_Units\\:

  1. SM_WW3_Unit_MBT_West_HD.glb (~7.6m hull, ~9.8m w/ gun, ~3.7m wide, ~2.5m tall, +X fwd, z_min=0.0)
     - M1A2 SEP v3 Abrams / Leopard 2A7 NATO MBT
     - 4 Slots: Mat_MBT_West_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  2. SM_WW3_Unit_MBT_East_HD.glb (~6.9m hull, ~9.5m w/ gun, ~3.6m wide, ~2.3m tall, +X fwd, z_min=0.0)
     - T-90M Proryv / Type 99A Eastern MBT
     - 4 Slots: Mat_MBT_East_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  3. SM_WW3_Unit_JLTV_MRAP_HD.glb (~5.6m long, ~2.5m wide, ~2.4m tall, +X fwd, z_min=0.0)
     - Modern Oshkosh JLTV / MRAP armored tactical vehicle
     - 4 Slots: Mat_JLTV_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  4. SM_WW3_Unit_HEMTT_Supply_HD.glb (~9.2m long, ~2.6m wide, ~2.9m tall, +X fwd, z_min=0.0)
     - Modern 8x8 Oshkosh HEMTT / KamAZ Typhoon armored logistics supply truck
     - 4 Slots: Mat_HEMTT_Body, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  5. SM_WW3_Bridge_TrussSpan_HD.glb (16.0m X x 10.0m Y, deck top at Z=0.0, piers to Z=-4.5m, truss to Z=+5.2m)
     - CoH3 / Modern Warfare 3D Steel-Truss Highway Bridge Span
     - 3 Slots: Mat_Bridge_Steel, Mat_Bridge_Concrete, Mat_Bridge_Asphalt

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle6_units_and_bridge.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle6_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 6 HD Armor, Logistics & Bridge GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle6_Units GLBs.")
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
    """Centimeter-space procedural bmesh builder with lofting, extrusions, tracks, wheels & Smart UVs."""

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
        """Extrude a closed 2D (X, Y) polygon vertically from z_bot to z_top."""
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

    def add_extrude_xz(
        self, profile_xz: Sequence[Tuple[float, float]], cy: float, width_y: float,
        mat_idx: int, smooth: bool = False, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
    ) -> None:
        """Extrude a closed 2D (X, Z) polygon symmetrically across Y of total thickness width_y."""
        hy = width_y * 0.5
        pos_v = [self.bm.verts.new((px, +hy, pz)) for px, pz in profile_xz]
        neg_v = [self.bm.verts.new((px, -hy, pz)) for px, pz in profile_xz]
        for verts, rev in ((pos_v, True), (neg_v, False)):
            try:
                f = self.bm.faces.new(list(reversed(verts)) if rev else verts)
                f.material_index = mat_idx
                f.smooth = smooth
            except ValueError:
                pass
        n = len(profile_xz)
        for i in range(n):
            j = (i + 1) % n
            try:
                fe = self.bm.faces.new((pos_v[i], neg_v[i], neg_v[j], pos_v[j]))
                fe.material_index = mat_idx
                fe.smooth = smooth
            except ValueError:
                pass
        if rx or ry or rz or cy:
            self.bmesh.ops.transform(self.bm, matrix=self._xform(0.0, cy, 0.0, rx, ry, rz), verts=pos_v + neg_v)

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

    def add_loft_x(
        self, stations: Sequence[Tuple[float, Sequence[Tuple[float, float]]]],
        mat_idx: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = False,
    ) -> None:
        """Loft a closed ring of (Y, Z) points across multiple X stations."""
        rings = [[self.bm.verts.new((x_pos, py, pz)) for py, pz in ring_yz] for x_pos, ring_yz in stations]
        self._loft_rings(rings, mat_idx, cap_start=cap_start, cap_end=cap_end, smooth=smooth)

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
        smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        xform = self._xform(cx, cy, cz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_hollow_tube(
        self, cx: float, cy: float, cz: float, r_outer: float, r_inner: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True,
    ) -> None:
        """Open-front cylindrical sleeve along local +X with real recessed bore cavity."""
        hx = length * 0.5
        outer_r, outer_f, inner_f, inner_b = [], [], [], []
        back_depth = max(length * 0.65, length - 40.0)
        x_back_in = hx - back_depth
        for i in range(segs):
            ang = (2.0 * math.pi * i) / segs
            cy_u = math.cos(ang)
            cz_u = math.sin(ang)
            outer_r.append(self.bm.verts.new((-hx, cy_u * r_outer, cz_u * r_outer)))
            outer_f.append(self.bm.verts.new((+hx, cy_u * r_outer, cz_u * r_outer)))
            inner_f.append(self.bm.verts.new((+hx, cy_u * r_inner, cz_u * r_inner)))
            inner_b.append(self.bm.verts.new((x_back_in, cy_u * r_inner, cz_u * r_inner)))
        new_verts = outer_r + outer_f + inner_f + inner_b
        f_rear = self.bm.faces.new(list(reversed(outer_r)))
        f_rear.material_index = mat_idx
        f_rear.smooth = False
        f_in_back = self.bm.faces.new(inner_b)
        f_in_back.material_index = mat_idx
        f_in_back.smooth = False
        for i in range(segs):
            j = (i + 1) % segs
            f1 = self.bm.faces.new((outer_r[i], outer_f[i], outer_f[j], outer_r[j]))
            f1.material_index = mat_idx
            f1.smooth = smooth
            f2 = self.bm.faces.new((outer_f[i], inner_f[i], inner_f[j], outer_f[j]))
            f2.material_index = mat_idx
            f2.smooth = False
            f3 = self.bm.faces.new((inner_f[i], inner_b[i], inner_b[j], inner_f[j]))
            f3.material_index = mat_idx
            f3.smooth = smooth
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
        """Rectangular structural beam connecting 3D points p0 -> p1 with cross-section (w, h)."""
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

    def add_wheel(
        self, cx: float, cy: float, cz: float, radius: float, width: float,
        side_sign: float, mat_tire: int, mat_metal: int, segs: int = 20, lugs: int = 12,
        mat_hub: Optional[int] = None,
    ) -> None:
        """Crisp military wheel/roadwheel with beveled tire/rubber band, deep rim dish & hub bolts."""
        if mat_hub is None:
            mat_hub = mat_metal
        hw = width * 0.5
        r_rim = radius * 0.56
        self.add_cyl(cx, cy, cz, radius * 0.96, radius * 0.96, width * 0.82, segs, mat_tire, rx=90.0, smooth=True)
        for dy in (-1.0, 1.0):
            self.add_cyl(cx, cy + dy * hw * 0.78, cz, radius * 0.95, radius * 0.84, width * 0.18, segs, mat_tire,
                         rx=90.0 if dy > 0 else -90.0, smooth=True)
        for i in range(lugs):
            ang = (2.0 * math.pi * i) / lugs
            self.add_box(
                cx + math.cos(ang) * (radius - 0.8), cy, cz + math.sin(ang) * (radius - 0.8),
                2.8, width * 0.74, 3.2, mat_tire, ry=-math.degrees(ang),
            )
        self.add_cyl(cx, cy + side_sign * hw * 0.36, cz, r_rim, r_rim, width * 0.48, segs, mat_hub, rx=90.0, smooth=True)
        self.add_cyl(cx, cy + side_sign * hw * 0.58, cz, r_rim * 0.44, r_rim * 0.36, 4.8, 12, mat_metal, rx=90.0, smooth=True)
        # Hub lug bolt ring
        for bi in range(6):
            ba = (2.0 * math.pi * bi) / 6.0
            self.add_cyl(
                cx + math.cos(ba) * r_rim * 0.68,
                cy + side_sign * (hw * 0.60),
                cz + math.sin(ba) * r_rim * 0.68,
                1.8, 1.8, 2.6, 6, mat_metal, rx=90.0, smooth=False,
            )

    def add_track_loop(
        self, ty: float, width_y: float, track_pts: Sequence[Tuple[float, float]],
        mat_track: int, pad_thickness: float = 9.0, pitch_cm: float = 20.0,
    ) -> None:
        """Build articulated track shoes + end-connectors along a closed (X, Z) loop."""
        n_tp = len(track_pts)
        for i in range(n_tp):
            x0, z0 = track_pts[i]
            x1, z1 = track_pts[(i + 1) % n_tp]
            dx, dz = x1 - x0, z1 - z0
            seg_len = math.hypot(dx, dz)
            n_pads = max(2, int(round(seg_len / pitch_cm)))
            ang = math.degrees(math.atan2(dz, dx))
            for k in range(n_pads):
                t = (k + 0.5) / n_pads
                px = x0 + dx * t
                pz = z0 + dz * t
                self.add_box(px, ty, pz, (seg_len / n_pads) * 0.88, width_y, pad_thickness, mat_track, ry=-ang)

    def add_crows_rws(
        self, cx: float, cy: float, z_base: float, mat_armor: int, mat_metal: int, mat_glass: int,
        caliber_len: float = 128.0,
    ) -> None:
        """Modular CROWS II / remote weapon station with cradle, .50-cal M2HB barrel, ammo box & optic pod."""
        # Pedestal & azimuth yoke
        self.add_cyl(cx, cy, z_base + 5.0, 18.0, 16.0, 10.0, 12, mat_metal)
        self.add_box(cx - 4.0, cy, z_base + 18.0, 34.0, 32.0, 18.0, mat_armor)
        # Dual elevation arms
        for dy in (-15.0, 15.0):
            self.add_box(cx + 2.0, cy + dy, z_base + 30.0, 18.0, 6.0, 20.0, mat_metal)
        # Receiver + heavy barrel + cooling jacket + muzzle flash suppressor
        gz = z_base + 36.0
        self.add_box(cx + 12.0, cy, gz, 46.0, 14.0, 14.0, mat_metal)
        self.add_cyl_x(cx + 34.0, cx + 64.0, cy, gz + 1.0, 3.6, 3.4, 10, mat_metal)
        self.add_cyl_x(cx + 64.0, cx + caliber_len, cy, gz + 1.0, 2.2, 2.0, 10, mat_metal)
        self.add_cyl_x(cx + caliber_len, cx + caliber_len + 8.0, cy, gz + 1.0, 3.0, 2.5, 8, mat_metal)
        # Side ammo box + armored optic sensor housing
        self.add_box(cx + 8.0, cy - 19.0, gz - 4.0, 30.0, 14.0, 18.0, mat_armor)
        self.add_box(cx + 14.0, cy + 19.0, gz + 2.0, 24.0, 14.0, 16.0, mat_armor)
        self.add_box(cx + 26.0, cy + 19.0, gz + 2.0, 4.0, 10.0, 10.0, mat_glass)

    def add_smoke_pod(
        self, cx: float, cy: float, cz: float, side_sign: float,
        mat_metal: int, mat_armor: int, tubes: int = 4, rz_base: float = 18.0,
    ) -> None:
        """Multi-tube smoke grenade discharger pod."""
        self.add_box(cx, cy, cz, 22.0, 18.0, 16.0, mat_armor, rz=side_sign * rz_base)
        for ti in range(tubes):
            ang_z = side_sign * (rz_base - 8.0 + ti * 10.0)
            self.add_cyl(
                cx + 14.0, cy + side_sign * (ti - 0.5 * (tubes - 1)) * 4.2,
                cz + 3.0 + (ti % 2) * 5.0,
                3.2, 3.2, 22.0, 8, mat_metal, ry=68.0, rz=ang_z,
            )

    def add_crate(
        self, cx: float, cy: float, z_bot: float, sx: float, sy: float, sz: float,
        mat_body: int, mat_strap: int, rz: float = 0.0,
    ) -> None:
        """Military supply/ammo crate with reinforced corner ribs & lid cleats."""
        self.add_box(cx, cy, z_bot + sz * 0.5, sx, sy, sz, mat_body, rz=rz)
        self.add_box(cx, cy, z_bot + sz - 2.0, sx + 3.0, sy + 3.0, 4.0, mat_body, rz=rz)
        for dx_off in (-sx * 0.34, sx * 0.34):
            rad = math.radians(rz)
            rx_p = cx + math.cos(rad) * dx_off
            ry_p = cy + math.sin(rad) * dx_off
            self.add_box(rx_p, ry_p, z_bot + sz * 0.5, 4.0, sy + 4.0, sz + 2.0, mat_strap, rz=rz)

    def add_fuel_drum(
        self, cx: float, cy: float, z_bot: float, radius: float, height: float,
        mat_body: int, mat_band: int,
    ) -> None:
        """55-gallon ribbed military fuel drum standing vertically."""
        self.add_cyl(cx, cy, z_bot + height * 0.5, radius, radius, height, 14, mat_body)
        for fz in (0.12, 0.38, 0.62, 0.88):
            self.add_cyl(cx, cy, z_bot + height * fz, radius + 1.2, radius + 1.2, 3.2, 14, mat_band)

    def finalize(
        self, bpy, name: str, mats: Sequence,
        smart_uv_angle_deg: float = 66.0,
        ground_to_zero: bool = True,
        center_xy: bool = True,
    ):
        """Triangulate, compute outward normals, convert cm -> m, optionally ground Z=0, and apply Smart UVs."""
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
# UNIT 1: SM_WW3_Unit_MBT_West_HD (~7.6m hull, ~9.8m w/ gun, ~3.7m wide, ~2.5m tall)
# ==============================================================================
def build_mbt_west_hd(bpy, bmesh, Euler, Matrix, Vector):
    """M1A2 SEP v3 Abrams / Leopard 2A7 NATO Main Battle Tank (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TRACK, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_MBT_West_Armor", (0.48, 0.43, 0.31, 1.0), 0.18, 0.58, 0.42),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.05, 1.0), 0.05, 0.84, 0.25),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.88, 0.38, 0.65),
        ("Mat_Optic_Glass",    (0.06, 0.22, 0.32, 1.0), 0.20, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Low-slung composite armored hull: 7.60m (X: -380 .. +380 cm), Y: +-185 cm (3.70m)
    hull_profile = [
        (-380.0, 56.0), (-380.0, 134.0), (-145.0, 146.0), (145.0, 142.0),
        (366.0, 102.0), (380.0, 74.0), (336.0, 32.0), (-340.0, 32.0),
    ]
    m.add_extrude_xz(hull_profile, 0.0, 232.0, MAT_ARMOR)

    # Upper glacis composite armor applique + lower nose bevel
    m.add_box(258.0, 0.0, 126.0, 195.0, 212.0, 12.0, MAT_ARMOR, ry=10.5)
    m.add_box(356.0, 0.0, 54.0, 44.0, 214.0, 28.0, MAT_ARMOR, ry=-48.0)
    # Front mudguards, heavy tow shackles & armored brush-guarded headlights
    for sy in (-1.0, 1.0):
        m.add_box(352.0, sy * 144.0, 92.0, 68.0, 68.0, 10.0, MAT_ARMOR, ry=18.0)
        m.add_box(370.0, sy * 138.0, 108.0, 22.0, 26.0, 18.0, MAT_METAL)
        m.add_box(382.0, sy * 138.0, 108.0, 5.0, 18.0, 12.0, MAT_OPTIC)  # Headlight lens
        m.add_box(366.0, sy * 82.0, 58.0, 26.0, 14.0, 14.0, MAT_METAL)   # Tow shackle
        # Rear mudguard + taillight
        m.add_box(-372.0, sy * 144.0, 106.0, 36.0, 64.0, 8.0, MAT_ARMOR, ry=-24.0)

    # Driver hatch + 3 recessed wide-angle periscopes
    m.add_cyl(210.0, 0.0, 142.0, 28.0, 26.0, 7.0, 12, MAT_ARMOR)
    for pa in (-26.0, 0.0, 26.0):
        pr = math.radians(pa)
        m.add_box(240.0 + math.cos(pr) * 8.0, math.sin(pr) * 22.0, 146.0, 11.0, 14.0, 8.0, MAT_OPTIC, rz=pa)

    # Rear turbine engine louver deck & exhaust grille (-X)
    m.add_box(-250.0, 0.0, 146.0, 198.0, 204.0, 8.0, MAT_ARMOR)
    for lx_i in range(7):
        lx = -336.0 + lx_i * 28.0
        m.add_box(lx, 0.0, 151.0, 16.0, 178.0, 5.0, MAT_METAL)
    m.add_box(-382.0, 0.0, 96.0, 10.0, 192.0, 54.0, MAT_METAL)  # Rear turbine exhaust grille
    for gz_bar in (76.0, 90.0, 104.0, 118.0):
        m.add_box(-386.0, 0.0, gz_bar, 6.0, 184.0, 4.0, MAT_ARMOR)

    # 2. Running Gear: 7 pairs of dual roadwheels + sprocket + idler + rubber-padded tracks at Z=0
    road_xs = [-252.0, -168.0, -84.0, 0.0, 84.0, 168.0, 252.0]
    wheel_r = 32.0
    wheel_z = 36.5  # Track pad thickness = 9.0 -> bottom of pad at 36.5 - 32.0 - 4.5 = 0.0 cm!
    sprocket_x, sprocket_z = -326.0, 74.0
    idler_x, idler_z = 326.0, 74.0

    for sy in (-1.0, 1.0):
        ty = sy * 145.0
        for rx_w in road_xs:
            m.add_wheel(rx_w, ty, wheel_z, wheel_r, 54.0, sy, MAT_TRACK, MAT_METAL, segs=18, lugs=10, mat_hub=MAT_ARMOR)
        m.add_wheel(sprocket_x, ty, sprocket_z, 33.0, 48.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=12)
        m.add_wheel(idler_x, ty, idler_z, 31.0, 48.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=8)
        for rr_x in (-196.0, -60.0, 75.0, 210.0):
            m.add_cyl(rr_x, ty, 104.0, 10.0, 10.0, 42.0, 10, MAT_METAL, rx=90.0)

        track_pts = [
            (-260.0, 4.5), (260.0, 4.5),
            (326.0, 38.0), (358.0, 74.0), (326.0, 108.0),
            (180.0, 112.0), (0.0, 112.0), (-180.0, 112.0),
            (-326.0, 108.0), (-360.0, 74.0), (-326.0, 38.0),
        ]
        m.add_track_loop(ty, 58.0, track_pts, MAT_TRACK, pad_thickness=9.0, pitch_cm=22.0)

        # Heavy armored ballistic side skirts + ARAT reactive ERA tiles (total width = 370 cm!)
        m.add_box(0.0, sy * 176.0, 82.0, 704.0, 10.0, 62.0, MAT_ARMOR)
        for c_i in range(11):
            tx_e = -305.0 + c_i * 61.0
            m.add_box(tx_e, sy * 182.0, 80.0, 54.0, 6.0, 48.0, MAT_ARMOR)
            m.add_box(tx_e, sy * 184.5, 80.0, 46.0, 2.0, 36.0, MAT_METAL)

    # 3. Angular Composite Turret + Long Bustle + Blowout Panels + 120mm L/55 + CROWS + CITV
    tx = -16.0
    m.add_cyl(tx, 0.0, 144.0, 118.0, 118.0, 10.0, 24, MAT_METAL)  # Turret race ring
    # Main composite turret wedge (M1A2 / Leopard 2A7 angular cheeks)
    turret_pts = [
        (tx - 110.0, -138.0), (tx + 70.0, -148.0), (tx + 178.0, -96.0),
        (tx + 178.0, 96.0),   (tx + 70.0, 148.0),  (tx - 110.0, 138.0),
    ]
    m.add_polygon_prism(turret_pts, 148.0, 206.0, MAT_ARMOR)
    # Sloped composite turret cheek wedges
    for sy in (-1.0, 1.0):
        m.add_frustum(tx + 124.0, sy * 82.0, 148.0, 128.0, 94.0, 76.0, 82.0, 56.0, MAT_ARMOR, rz=sy * -22.0)

    # Long bustle ammo rack with blowout panels & rear stowage basket
    m.add_box(tx - 182.0, 0.0, 178.0, 146.0, 244.0, 56.0, MAT_ARMOR)
    for sy in (-1.0, 1.0):
        m.add_box(tx - 178.0, sy * 62.0, 208.0, 124.0, 104.0, 6.0, MAT_METAL)  # Blowout ammo panels
    # Rear bustle stowage rack cage + stowage crates/packs
    m.add_box(tx - 268.0, 0.0, 172.0, 32.0, 224.0, 38.0, MAT_METAL)
    m.add_crate(tx - 268.0, -56.0, 158.0, 26.0, 56.0, 30.0, MAT_ARMOR, MAT_METAL)
    m.add_crate(tx - 268.0, 56.0, 158.0, 26.0, 56.0, 30.0, MAT_ARMOR, MAT_METAL)

    # 120mm L/55 Smoothbore Gun Barrel extending to +X = +594 cm (total length ~9.80m!)
    gx, gz = tx + 166.0, 180.0
    m.add_box(gx, 0.0, gz, 54.0, 66.0, 42.0, MAT_ARMOR)  # Heavy mantlet block
    m.add_cyl_x(gx + 22.0, gx + 124.0, 0.0, gz, 12.5, 11.2, 16, MAT_ARMOR)  # Thermal sleeve root
    m.add_cyl_x(gx + 124.0, gx + 180.0, 0.0, gz, 15.2, 14.8, 16, MAT_ARMOR)  # Bore evacuator
    m.add_cyl_x(gx + 180.0, gx + 422.0, 0.0, gz, 9.6, 8.6, 16, MAT_ARMOR)   # Thermal sleeve barrel
    m.add_hollow_tube(gx + 430.0, 0.0, gz, 9.8, 6.2, 24.0, 16, MAT_METAL)    # Muzzle collar + real bore!
    m.add_box(gx + 434.0, 0.0, gz + 12.0, 8.0, 4.0, 7.0, MAT_METAL)          # Muzzle Reference Sensor (MRS)
    m.add_cyl_x(gx + 20.0, gx + 88.0, -24.0, gz - 4.0, 2.5, 2.2, 8, MAT_METAL)  # Coax 7.62mm MG

    # Gunner Primary Sight (GPS) + Commander CITV + Loader Hatch + CROWS .50-cal + Smoke + Whip Antennas (Z_max=250cm)
    # Gunner GPS armored housing (right roof)
    m.add_box(tx + 96.0, -68.0, 218.0, 46.0, 38.0, 24.0, MAT_ARMOR)
    m.add_box(tx + 118.0, -68.0, 218.0, 6.0, 28.0, 16.0, MAT_OPTIC)
    # Commander CITV panoramic thermal sight (left roof)
    m.add_cyl(tx + 54.0, 68.0, 216.0, 19.0, 18.0, 24.0, 14, MAT_ARMOR)
    m.add_box(tx + 68.0, 68.0, 222.0, 12.0, 22.0, 14.0, MAT_OPTIC)
    # Loader hatch
    m.add_cyl(tx - 18.0, 64.0, 210.0, 32.0, 30.0, 8.0, 14, MAT_ARMOR)
    # Commander cupola + CROWS remote .50-cal turret (Z up to ~250 cm)
    m.add_cyl(tx - 16.0, -56.0, 212.0, 36.0, 34.0, 12.0, 14, MAT_ARMOR)
    m.add_crows_rws(tx - 16.0, -56.0, 206.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=118.0)

    # Twin 4-tube smoke grenade launchers on turret cheeks
    for sy in (-1.0, 1.0):
        m.add_smoke_pod(tx + 74.0, sy * 138.0, 184.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=22.0)
        # Dual whip antennas reaching Z = 250.0 cm (2.50m!)
        m.add_cyl(tx - 216.0, sy * 108.0, 212.0, 4.5, 3.8, 14.0, 8, MAT_METAL)
        m.add_strut((tx - 216.0, sy * 108.0, 218.0), (tx - 224.0, sy * 110.0, 250.0), 1.5, 0.5, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_MBT_West_HD", mats)


# ==============================================================================
# UNIT 2: SM_WW3_Unit_MBT_East_HD (~6.9m hull, ~9.5m w/ gun, ~3.6m wide, ~2.3m tall)
# ==============================================================================
def build_mbt_east_hd(bpy, bmesh, Euler, Matrix, Vector):
    """T-90M Proryv / Type 99A Eastern Main Battle Tank (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TRACK, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_MBT_East_Armor", (0.20, 0.27, 0.17, 1.0), 0.20, 0.55, 0.45),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.05, 1.0), 0.05, 0.84, 0.25),
        ("Mat_Metal_Gunmetal", (0.13, 0.14, 0.16, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",    (0.08, 0.24, 0.16, 1.0), 0.20, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Low-profile sleek hull: 6.90m (X: -345 .. +345 cm), Y: +-180 cm (3.60m)
    hull_profile = [
        (-345.0, 56.0), (-345.0, 128.0), (-125.0, 134.0), (140.0, 130.0),
        (325.0, 96.0),  (345.0, 68.0),   (302.0, 32.0),  (-310.0, 32.0),
    ]
    m.add_extrude_xz(hull_profile, 0.0, 224.0, MAT_ARMOR)

    # Front Relikt ERA brick wedges across sloped upper glacis + lower rubber skirt
    for row_i, (gx_r, gz_r) in enumerate(((262.0, 114.0), (308.0, 102.0))):
        for ty_e in (-84.0, -42.0, 0.0, 42.0, 84.0):
            m.add_box(gx_r, ty_e, gz_r, 42.0, 38.0, 14.0, MAT_ARMOR, ry=14.0)
            m.add_box(gx_r + 2.0, ty_e, gz_r + 6.0, 34.0, 30.0, 3.0, MAT_METAL, ry=14.0)
    m.add_box(340.0, 0.0, 52.0, 10.0, 218.0, 26.0, MAT_TRACK, ry=12.0)  # Lower glacis rubber skirt
    for sy in (-1.0, 1.0):
        m.add_box(326.0, sy * 134.0, 94.0, 42.0, 58.0, 10.0, MAT_ARMOR, ry=14.0)
        m.add_box(336.0, sy * 124.0, 110.0, 18.0, 18.0, 16.0, MAT_METAL)
        m.add_box(346.0, sy * 124.0, 110.0, 4.0, 14.0, 12.0, MAT_OPTIC)  # Headlight

    # Driver center periscope & hatch + rear engine louver deck
    m.add_cyl(205.0, 0.0, 132.0, 24.0, 22.0, 6.0, 12, MAT_ARMOR)
    m.add_box(228.0, 0.0, 136.0, 12.0, 28.0, 7.0, MAT_OPTIC)
    m.add_box(-228.0, 0.0, 134.0, 164.0, 194.0, 6.0, MAT_METAL)

    # Twin cylindrical rear external fuel drums + rear slat-cage bar armor (-X)!
    for sy in (-1.0, 1.0):
        m.add_cyl(-362.0, sy * 64.0, 98.0, 22.0, 22.0, 98.0, 14, MAT_ARMOR, rx=90.0)
        for dy_b in (-30.0, 0.0, 30.0):
            m.add_cyl(-362.0, sy * 64.0 + dy_b, 98.0, 23.0, 23.0, 3.0, 14, MAT_METAL, rx=90.0)
    # Rear slat-cage bar armor framing rear engine deck & hull sides
    for sy in (-1.0, 1.0):
        for bx_i in range(4):
            m.add_box(-330.0 + bx_i * 42.0, sy * 180.0, 76.0, 4.0, 6.0, 56.0, MAT_METAL)
        for bz_i in (56.0, 70.0, 84.0, 98.0):
            m.add_box(-266.0, sy * 180.0, bz_i, 136.0, 4.0, 4.0, MAT_METAL)
    for rz_bar in (54.0, 68.0, 82.0, 96.0, 110.0):
        m.add_box(-388.0, 0.0, rz_bar, 4.0, 240.0, 4.0, MAT_METAL)

    # 2. Running Gear: 6 pairs of roadwheels + tracks + side Relikt ERA skirts (Y = +-180 cm = 3.60m)
    road_xs = [-225.0, -135.0, -45.0, 45.0, 135.0, 225.0]
    wheel_r = 33.5
    wheel_z = 38.0  # Bottom pad thickness = 9.0 -> 38.0 - 33.5 - 4.5 = 0.0 cm!
    for sy in (-1.0, 1.0):
        ty = sy * 138.0
        for rx_w in road_xs:
            m.add_wheel(rx_w, ty, wheel_z, wheel_r, 52.0, sy, MAT_TRACK, MAT_METAL, segs=18, lugs=8, mat_hub=MAT_ARMOR)
        m.add_wheel(-296.0, ty, 74.0, 32.0, 46.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=12)
        m.add_wheel(296.0, ty, 74.0, 30.0, 46.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=8)
        for rr_x in (-160.0, 0.0, 160.0):
            m.add_cyl(rr_x, ty, 104.0, 9.0, 9.0, 38.0, 10, MAT_METAL, rx=90.0)

        track_pts = [
            (-234.0, 4.5), (234.0, 4.5),
            (296.0, 38.0), (326.0, 74.0), (296.0, 108.0),
            (160.0, 112.0), (0.0, 112.0), (-160.0, 112.0),
            (-296.0, 108.0), (-328.0, 74.0), (-296.0, 38.0),
        ]
        m.add_track_loop(ty, 56.0, track_pts, MAT_TRACK, pad_thickness=9.0, pitch_cm=21.0)

        # Side ERA skirts (Relikt panels along forward & mid hull)
        m.add_box(65.0, sy * 168.0, 82.0, 490.0, 10.0, 58.0, MAT_ARMOR)
        for c_i in range(8):
            tx_e = -125.0 + c_i * 58.0
            m.add_box(tx_e, sy * 176.0, 82.0, 52.0, 8.0, 46.0, MAT_ARMOR)
            m.add_box(tx_e, sy * 179.0, 82.0, 44.0, 2.0, 36.0, MAT_METAL)

    # 3. Low Domed/Angular Welded Turret + Arrowhead Relikt ERA + Twin Shtora + 125mm Gun + Snorkel
    tx = 12.0
    m.add_cyl(tx, 0.0, 134.0, 112.0, 112.0, 8.0, 24, MAT_METAL)
    # Compact welded T-90M turret core
    turret_pts = [
        (tx - 118.0, -104.0), (tx + 35.0, -124.0), (tx + 128.0, -76.0),
        (tx + 128.0, 76.0),   (tx + 35.0, 124.0),  (tx - 118.0, 104.0),
    ]
    m.add_polygon_prism(turret_pts, 138.0, 186.0, MAT_ARMOR)
    m.add_frustum(tx - 4.0, 0.0, 184.0, 210.0, 196.0, 174.0, 162.0, 16.0, MAT_ARMOR)

    # Iconic arrowhead Relikt ERA wedges wrapping the front cheeks!
    for sy in (-1.0, 1.0):
        for w_i, (wx, wy, wz, rz_w) in enumerate((
            (tx + 114.0, sy * 62.0, 162.0, sy * -32.0),
            (tx + 68.0,  sy * 116.0, 162.0, sy * -18.0),
            (tx + 8.0,   sy * 134.0, 162.0, 0.0),
        )):
            m.add_box(wx, wy, wz, 56.0, 26.0, 38.0, MAT_ARMOR, rz=rz_w, ry=10.0)
            m.add_box(wx + 4.0, wy + sy * 8.0, wz, 46.0, 4.0, 30.0, MAT_METAL, rz=rz_w)
        # Roof Relikt ERA tiles
        m.add_box(tx + 24.0, sy * 48.0, 202.0, 78.0, 56.0, 8.0, MAT_ARMOR)

    # Twin Shtora electro-optical IR dazzler boxes flanking the mantlet!
    for sy in (-1.0, 1.0):
        m.add_box(tx + 130.0, sy * 54.0, 166.0, 24.0, 30.0, 24.0, MAT_ARMOR)
        m.add_box(tx + 143.0, sy * 54.0, 166.0, 4.0, 22.0, 18.0, MAT_OPTIC)

    # 125mm 2A46M-5 Gun extending to X = +560 cm (total length w/ rear fuel drums ~9.50m!)
    gx, gz = tx + 130.0, 164.0
    m.add_box(gx, 0.0, gz, 38.0, 44.0, 34.0, MAT_ARMOR)
    m.add_cyl_x(gx + 16.0, gx + 138.0, 0.0, gz, 11.2, 10.2, 16, MAT_ARMOR)
    m.add_cyl_x(gx + 138.0, gx + 194.0, 0.0, gz, 14.5, 14.2, 16, MAT_ARMOR)  # Bore evacuator
    m.add_cyl_x(gx + 194.0, gx + 402.0, 0.0, gz, 9.2, 8.2, 16, MAT_ARMOR)
    m.add_hollow_tube(gx + 410.0, 0.0, gz, 9.2, 6.2, 22.0, 16, MAT_METAL)     # Real recessed 125mm bore
    m.add_box(gx + 412.0, 0.0, gz + 11.0, 8.0, 4.0, 6.0, MAT_METAL)           # MRS sensor

    # Rear turret bustle rack + snorkel tube
    m.add_box(tx - 168.0, 0.0, 166.0, 88.0, 184.0, 44.0, MAT_ARMOR)
    m.add_box(tx - 216.0, 0.0, 166.0, 14.0, 174.0, 38.0, MAT_METAL)
    # Deep-wading snorkel tube strapped across rear of turret
    m.add_cyl(tx - 154.0, 0.0, 198.0, 9.5, 9.5, 166.0, 12, MAT_ARMOR, rx=90.0)

    # Sosna-U gunner sight + PKP-M commander panoramic sight + Remote Kord 12.7mm MG (Z_max = 230.0 cm!)
    m.add_box(tx + 56.0, -52.0, 210.0, 38.0, 32.0, 20.0, MAT_ARMOR)
    m.add_box(tx + 74.0, -52.0, 210.0, 5.0, 22.0, 14.0, MAT_OPTIC)
    m.add_cyl(tx - 10.0, 48.0, 210.0, 18.0, 17.0, 20.0, 14, MAT_ARMOR)
    m.add_box(tx + 2.0, 48.0, 214.0, 10.0, 18.0, 12.0, MAT_OPTIC)
    # Remote Kord 12.7mm roof MG station (Z up to 230 cm)
    m.add_crows_rws(tx - 24.0, -44.0, 186.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=112.0)

    # Side smoke grenade clusters + whip antenna (Z = 230.0 cm)
    for sy in (-1.0, 1.0):
        m.add_smoke_pod(tx + 46.0, sy * 124.0, 168.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=24.0)
    m.add_strut((tx - 134.0, 88.0, 190.0), (tx - 140.0, 90.0, 230.0), 1.4, 0.5, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_MBT_East_HD", mats)


# ==============================================================================
# UNIT 3: SM_WW3_Unit_JLTV_MRAP_HD (~5.6m long, ~2.5m wide, ~2.4m tall)
# ==============================================================================
def build_jltv_mrap_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Oshkosh JLTV / MRAP armored tactical vehicle (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TIRE, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_JLTV_Armor",     (0.52, 0.46, 0.34, 1.0), 0.16, 0.56, 0.42),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.05, 1.0), 0.04, 0.85, 0.24),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.86, 0.38, 0.65),
        ("Mat_Optic_Glass",    (0.06, 0.18, 0.26, 1.0), 0.18, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. V-shaped mine-resistant hull chassis & axles (X: -280 .. +280 cm = 5.60m, Y: +-125 cm = 2.50m)
    m.add_box(-6.0, 0.0, 66.0, 456.0, 96.0, 20.0, MAT_METAL)  # Main frame rails
    # V-hull armored belly pan between axles
    m.add_frustum(-12.0, 0.0, 44.0, 235.0, 46.0, 245.0, 168.0, 38.0, MAT_ARMOR)

    # Sculpted armored hood + slanted nose + slatted radiator grille
    hood_prof = [
        (72.0, 78.0), (72.0, 152.0), (222.0, 134.0), (242.0, 108.0), (242.0, 78.0),
    ]
    m.add_extrude_xz(hood_prof, 0.0, 174.0, MAT_ARMOR)
    # Recessed slatted radiator grille
    m.add_box(244.0, 0.0, 108.0, 8.0, 118.0, 42.0, MAT_METAL)
    for gz_s in (94.0, 102.0, 110.0, 118.0, 126.0):
        m.add_box(248.0, 0.0, gz_s, 6.0, 110.0, 3.5, MAT_ARMOR)

    # Heavy steel bullbar bumper + brush guards + twin tow shackles + headlights
    m.add_box(256.0, 0.0, 78.0, 22.0, 218.0, 22.0, MAT_METAL)
    m.add_box(264.0, 0.0, 106.0, 10.0, 134.0, 34.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(260.0, sy * 48.0, 74.0, 22.0, 10.0, 14.0, MAT_METAL)  # Tow shackle
        m.add_box(246.0, sy * 76.0, 110.0, 8.0, 22.0, 14.0, MAT_OPTIC)  # Headlight
        m.add_box(244.0, sy * 76.0, 110.0, 10.0, 26.0, 18.0, MAT_METAL)
        # Bullbar brush guard hoops
        m.add_cyl(266.0, sy * 62.0, 106.0, 3.0, 3.0, 36.0, 8, MAT_METAL)

    # Armored crew cabin + angled split windshield + 4 armored doors w/ bullet-resistant windows
    cab_prof = [
        (-168.0, 78.0), (-168.0, 194.0), (48.0, 194.0), (78.0, 152.0), (78.0, 78.0),
    ]
    m.add_extrude_xz(cab_prof, 0.0, 196.0, MAT_ARMOR)
    # Split armored windshield (2 glass panes + central mullion)
    for sy in (-1.0, 1.0):
        m.add_box(64.0, sy * 44.0, 174.0, 10.0, 76.0, 34.0, MAT_OPTIC, ry=-38.0)
    m.add_box(65.0, 0.0, 174.0, 12.0, 10.0, 38.0, MAT_ARMOR, ry=-38.0)

    # 4 armored crew doors + recessed windows + door hinges/handles + side mirrors + rock sliders
    for sy in (-1.0, 1.0):
        m.add_box(-60.0, sy * 106.0, 74.0, 210.0, 14.0, 10.0, MAT_METAL)  # Side rock slider step
        for dx_d in (8.0, -100.0):
            m.add_box(dx_d, sy * 100.0, 134.0, 98.0, 6.0, 106.0, MAT_ARMOR)
            m.add_box(dx_d, sy * 103.5, 166.0, 70.0, 4.0, 34.0, MAT_OPTIC)
            m.add_box(dx_d - 28.0, sy * 104.5, 124.0, 14.0, 4.0, 6.0, MAT_METAL)  # Handle
            m.add_box(dx_d + 40.0, sy * 104.0, 142.0, 6.0, 4.0, 12.0, MAT_METAL)  # Hinge
        # Side mirrors
        m.add_box(60.0, sy * 116.0, 162.0, 10.0, 16.0, 26.0, MAT_METAL)

    # Rear cargo/utility bed + spare wheel + jerrycan rack + rear bumper
    m.add_box(-210.0, 0.0, 114.0, 84.0, 196.0, 72.0, MAT_ARMOR)
    m.add_box(-254.0, 0.0, 78.0, 16.0, 212.0, 20.0, MAT_METAL)
    # Rear mounted spare tire (compact tucked within 5.60m envelope!)
    m.add_wheel(-252.0, -34.0, 126.0, 42.0, 28.0, 1.0, MAT_TIRE, MAT_METAL, segs=18, lugs=10, mat_hub=MAT_ARMOR)
    # Jerrycan rack on rear right
    for jy in (38.0, 66.0):
        m.add_box(-262.0, jy, 122.0, 20.0, 20.0, 42.0, MAT_ARMOR)
        m.add_box(-262.0, jy, 145.0, 14.0, 10.0, 6.0, MAT_METAL)

    # 2. 4 Oversized Knobby Off-Road Tires + Deep Rims + Coil Struts + Wheel-Arch Flares (grounded at Z = 0.0!)
    wheel_r = 54.0
    wheel_w = 38.0
    for wx in (164.0, -158.0):
        m.add_cyl(wx, 0.0, wheel_r, 11.0, 11.0, 206.0, 10, MAT_METAL, rx=90.0)  # Solid heavy axle
        for sy in (-1.0, 1.0):
            m.add_wheel(wx, sy * 106.0, wheel_r, wheel_r, wheel_w, sy, MAT_TIRE, MAT_METAL, segs=22, lugs=16, mat_hub=MAT_ARMOR)
            m.add_cyl(wx, sy * 72.0, 86.0, 6.0, 6.0, 48.0, 8, MAT_METAL, rx=sy * 12.0)  # Suspension strut
            # Flared angular armored wheel arches (Y = +-125 cm -> 2.50m total width!)
            m.add_box(wx, sy * 110.0, 116.0, 110.0, 30.0, 10.0, MAT_ARMOR)
            m.add_box(wx + 60.0, sy * 110.0, 96.0, 32.0, 30.0, 10.0, MAT_ARMOR, ry=38.0)
            m.add_box(wx - 60.0, sy * 110.0, 96.0, 32.0, 30.0, 10.0, MAT_ARMOR, ry=-38.0)

    # 3. Roof CROWS RWS Turret + Smoke Launchers + Comms Whip Antenna (Z_max = 240.0 cm = 2.40m!)
    m.add_crows_rws(-32.0, 0.0, 194.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=116.0)
    for sy in (-1.0, 1.0):
        m.add_smoke_pod(-58.0, sy * 44.0, 206.0, sy, MAT_METAL, MAT_ARMOR, tubes=3, rz_base=24.0)
    # Comms whip antenna reaching exact Z = 240.0 cm
    m.add_cyl(-246.0, 82.0, 158.0, 4.5, 3.8, 16.0, 8, MAT_METAL)
    m.add_strut((-246.0, 82.0, 164.0), (-252.0, 84.0, 240.0), 1.5, 0.5, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_JLTV_MRAP_HD", mats)


# ==============================================================================
# UNIT 4: SM_WW3_Unit_HEMTT_Supply_HD (~9.2m long, ~2.6m wide, ~2.9m tall)
# ==============================================================================
def build_hemtt_supply_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern 8x8 Oshkosh HEMTT / KamAZ Typhoon armored logistics supply truck (+X forward, Z=0)."""
    MAT_BODY, MAT_TIRE, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HEMTT_Body",     (0.32, 0.35, 0.25, 1.0), 0.14, 0.60, 0.40),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.05, 1.0), 0.04, 0.85, 0.24),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.86, 0.38, 0.65),
        ("Mat_Optic_Glass",    (0.07, 0.20, 0.28, 1.0), 0.18, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Heavy 8x8 Ladder Chassis Rails (X: -460 .. +460 cm = 9.20m, Y: +-130 cm = 2.60m)
    for sy in (-1.0, 1.0):
        m.add_box(0.0, sy * 44.0, 88.0, 886.0, 14.0, 28.0, MAT_METAL)
    m.add_box(-452.0, 0.0, 86.0, 18.0, 238.0, 24.0, MAT_METAL)  # Rear heavy bumper + pintle hitch

    # 2. Forward Cab-Over Armored Truck Cab (X: +235 .. +458 cm)
    cab_prof = [
        (236.0, 102.0), (236.0, 248.0), (396.0, 248.0), (446.0, 178.0), (456.0, 102.0),
    ]
    m.add_extrude_xz(cab_prof, 0.0, 238.0, MAT_BODY)
    # Heavy armored front bumper + grille slats + headlights + tow hooks
    m.add_box(454.0, 0.0, 88.0, 20.0, 250.0, 26.0, MAT_METAL)
    m.add_box(452.0, 0.0, 134.0, 10.0, 154.0, 42.0, MAT_METAL)
    for gz_s in (118.0, 126.0, 134.0, 142.0, 150.0):
        m.add_box(456.0, 0.0, gz_s, 6.0, 144.0, 3.5, MAT_BODY)
    for sy in (-1.0, 1.0):
        m.add_box(454.0, sy * 94.0, 118.0, 8.0, 26.0, 14.0, MAT_OPTIC)  # Headlight
        m.add_box(460.0, sy * 54.0, 84.0, 18.0, 10.0, 14.0, MAT_METAL)  # Tow pintle

    # Angled split armored windshield + cab doors + side mirrors
    for sy in (-1.0, 1.0):
        m.add_box(420.0, sy * 54.0, 212.0, 12.0, 96.0, 52.0, MAT_OPTIC, ry=-34.0)
        # Cab side doors + recessed glass + boarding step
        m.add_box(334.0, sy * 121.0, 176.0, 124.0, 6.0, 118.0, MAT_BODY)
        m.add_box(348.0, sy * 124.5, 208.0, 86.0, 4.0, 46.0, MAT_OPTIC)
        m.add_box(334.0, sy * 124.0, 92.0, 64.0, 14.0, 8.0, MAT_METAL)  # Boarding step
        m.add_box(418.0, sy * 128.0, 198.0, 10.0, 16.0, 34.0, MAT_METAL)  # Side mirror

    # Roof rack + amber beacon + twin vertical exhaust stacks behind cab
    m.add_box(316.0, 0.0, 256.0, 134.0, 204.0, 12.0, MAT_METAL)
    m.add_cyl(368.0, 0.0, 270.0, 9.0, 8.0, 16.0, 12, MAT_OPTIC)  # Roof beacon
    for sy in (-1.0, 1.0):
        m.add_cyl(218.0, sy * 92.0, 184.0, 8.5, 8.5, 168.0, 12, MAT_METAL)
        m.add_cyl(218.0, sy * 92.0, 206.0, 11.5, 11.5, 92.0, 12, MAT_METAL)  # Perforated heat shield
        m.add_cyl(218.0, sy * 92.0, 276.0, 8.5, 10.5, 18.0, 12, MAT_METAL, ry=-24.0)

    # 3. 4 Axles = 8 Heavy Off-Road Tires (grounded at Z = 0.0!) + Side Fuel Tanks & Stowage Boxes
    wheel_r = 56.0
    wheel_w = 36.0
    axle_xs = [342.0, 182.0, -182.0, -342.0]  # 2 front steer axles, 2 rear drive axles
    for ax in axle_xs:
        m.add_cyl(ax, 0.0, wheel_r, 12.0, 12.0, 208.0, 10, MAT_METAL, rx=90.0)
        for sy in (-1.0, 1.0):
            m.add_wheel(ax, sy * 109.0, wheel_r, wheel_r, wheel_w, sy, MAT_TIRE, MAT_METAL, segs=22, lugs=14, mat_hub=MAT_BODY)
            # Wheel fenders / mudflaps (outer Y = +-129 cm -> ~2.60m width!)
            m.add_box(ax, sy * 110.0, 120.0, 104.0, 26.0, 8.0, MAT_METAL)
    # Side fuel tanks & stowage boxes between axles 2 and 3 (X: -95 .. +95 cm)
    for sy in (-1.0, 1.0):
        m.add_box(0.0, sy * 96.0, 82.0, 154.0, 44.0, 44.0, MAT_METAL)
        m.add_box(0.0, sy * 119.0, 82.0, 140.0, 4.0, 34.0, MAT_BODY)

    # 4. Heavy Flatbed Cargo Deck + Ammo Crates + Palletized Fuel Drums + Ribbed Canvas Tarp + Folded Hydraulic Crane
    m.add_box(-126.0, 0.0, 118.0, 636.0, 248.0, 18.0, MAT_BODY)   # Main flatbed deck (X: -444 .. +192)
    m.add_box(188.0, 0.0, 168.0, 10.0, 244.0, 88.0, MAT_METAL)   # Front headboard bulkhead
    for sy in (-1.0, 1.0):
        m.add_box(-126.0, sy * 122.0, 146.0, 628.0, 6.0, 40.0, MAT_BODY)  # Side stakes/rails

    # Strapped military ammo crates (forward cargo bay)
    m.add_crate(104.0, -54.0, 127.0, 112.0, 96.0, 66.0, MAT_BODY, MAT_METAL)
    m.add_crate(104.0, 54.0, 127.0, 112.0, 96.0, 54.0, MAT_BODY, MAT_METAL)
    m.add_crate(104.0, 54.0, 181.0, 96.0, 82.0, 44.0, MAT_BODY, MAT_METAL)

    # Palletized 55-gallon fuel drums (mid cargo bay)
    m.add_box(-36.0, 0.0, 132.0, 124.0, 214.0, 10.0, MAT_METAL)  # Steel pallet base
    for dx_d in (-32.0, 32.0):
        for dy_d in (-68.0, 0.0, 68.0):
            m.add_fuel_drum(-36.0 + dx_d, dy_d, 137.0, 27.0, 82.0, MAT_BODY, MAT_METAL)

    # Ribbed canvas cargo tarp over rear half (X: -395 .. -115 cm, Z up to 286 cm)
    tarp_stations = []
    n_ribs = 7
    for ri in range(n_ribs):
        rx_t = -392.0 + ri * 46.0
        bulge = 4.0 if (ri % 2 == 0) else 0.0
        ring_yz = [
            (-118.0 - bulge * 0.5, 162.0),
            (-114.0 - bulge * 0.5, 246.0),
            (-64.0,  282.0 + bulge),
            (0.0,    290.0 + bulge),
            (64.0,   282.0 + bulge),
            (114.0 + bulge * 0.5, 246.0),
            (118.0 + bulge * 0.5, 162.0),
        ]
        tarp_stations.append((rx_t, ring_yz))
    m.add_loft_x(tarp_stations, MAT_BODY, cap_start=True, cap_end=True, smooth=False)

    # Folded hydraulic knuckle-boom loading crane arm at rear of flatbed (X: -435 .. -395 cm)
    m.add_cyl(-426.0, -76.0, 162.0, 18.0, 16.0, 68.0, 12, MAT_METAL)  # Crane slewing column
    m.add_beam((-426.0, -76.0, 192.0), (-426.0, 18.0, 266.0), 18.0, 18.0, MAT_METAL)  # Primary boom
    m.add_beam((-426.0, 18.0, 266.0), (-426.0, 86.0, 192.0), 14.0, 14.0, MAT_METAL)   # Folded jib arm
    m.add_cyl(-426.0, -34.0, 224.0, 5.5, 5.5, 64.0, 8, MAT_METAL, rx=-52.0)           # Hydraulic ram
    m.add_box(-426.0, 88.0, 182.0, 16.0, 18.0, 22.0, MAT_BODY)                        # Hook block

    return m.finalize(bpy, "SM_WW3_Unit_HEMTT_Supply_HD", mats)


# ==============================================================================
# ASSET 5: SM_WW3_Bridge_TrussSpan_HD (16.0m X x 10.0m Y, deck Z=0.0, piers Z=-4.5m, truss Z=+5.2m)
# ==============================================================================
def build_bridge_truss_span_hd(bpy, bmesh, Euler, Matrix, Vector):
    """CoH3 / Modern Warfare 3D Steel-Truss Highway Bridge Span (16m x 10m, deck flush at Z=0.0)."""
    MAT_STEEL, MAT_CONCRETE, MAT_ASPHALT = 0, 1, 2
    mats = _create_materials(bpy, [
        ("Mat_Bridge_Steel",    (0.22, 0.25, 0.28, 1.0), 0.82, 0.45, 0.60),
        ("Mat_Bridge_Concrete", (0.52, 0.51, 0.48, 1.0), 0.02, 0.88, 0.30),
        ("Mat_Bridge_Asphalt",  (0.14, 0.14, 0.15, 1.0), 0.02, 0.90, 0.25),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Multi-lane Asphalt Roadbed Slab (16.0m X: -800..+800 cm, 10.0m Y: -500..+500 cm, top flush at Z=0.0!)
    # Subdivided asphalt deck tiles + flush steel expansion joint grates at ends (all top faces EXACTLY Z = 0.0!)
    m.add_box(0.0, 0.0, -16.0, 1568.0, 880.0, 32.0, MAT_ASPHALT)
    for ex_j in (-792.0, 792.0):
        m.add_box(ex_j, 0.0, -16.0, 16.0, 880.0, 32.0, MAT_STEEL)
    # Concrete structural deck sub-slab (Z: -60 .. -32 cm, full 10.0m width)
    m.add_box(0.0, 0.0, -46.0, 1600.0, 1000.0, 28.0, MAT_CONCRETE)

    # 2. Concrete Jersey Safety Curbs along both Y = +-470 cm edges (total width = 1000 cm = 10.0m!)
    for sy in (-1.0, 1.0):
        # Outer curb base (Y: 440..500 -> center 470, width 60 cm; Z: -32..+35 cm)
        m.add_box(0.0, sy * 470.0, 1.5, 1600.0, 60.0, 67.0, MAT_CONCRETE)
        # Tapered Jersey barrier profile rising to Z = +85 cm
        m.add_frustum(0.0, sy * 474.0, 35.0, 1600.0, 48.0, 1600.0, 24.0, 50.0, MAT_CONCRETE)
        # Corrugated double W-beam steel guardrails on inner curb face (Y = +-436 cm)
        for gz_r in (34.0, 58.0):
            m.add_box(0.0, sy * 436.0, gz_r, 1596.0, 6.0, 14.0, MAT_STEEL)
        for px_i in range(17):
            px_g = -760.0 + px_i * 95.0
            m.add_box(px_g, sy * 442.0, 32.0, 12.0, 10.0, 64.0, MAT_STEEL)
            m.add_box(px_g, sy * 433.0, 46.0, 14.0, 4.0, 40.0, MAT_STEEL)
        # Concrete curb drainage scuppers
        for sx_d in (-600.0, -200.0, 200.0, 600.0):
            m.add_box(sx_d, sy * 444.0, 12.0, 46.0, 12.0, 12.0, MAT_STEEL)

    # 3. Underside Steel I-Beams (Flange + Web + Flange) + Twin Reinforced Piers descending to Z = -450.0 cm!
    for gy in (-360.0, -180.0, 0.0, 180.0, 360.0):
        m.add_box(0.0, gy, -94.0, 1596.0, 18.0, 68.0, MAT_CONCRETE)
        m.add_box(0.0, gy, -64.0, 1596.0, 42.0, 8.0, MAT_STEEL)   # Top steel flange
        m.add_box(0.0, gy, -128.0, 1596.0, 44.0, 10.0, MAT_STEEL)  # Bottom I-beam flange
        # Vertical web stiffeners every 2m
        for sx_w in range(-700, 800, 200):
            m.add_box(float(sx_w), gy, -96.0, 8.0, 36.0, 56.0, MAT_STEEL)
    # Transverse floor cross-beams every 2.0m
    for bi in range(9):
        bx_f = -800.0 + bi * 200.0
        m.add_box(bx_f, 0.0, -82.0, 24.0, 980.0, 44.0, MAT_STEEL)
        m.add_box(bx_f, 0.0, -106.0, 36.0, 980.0, 8.0, MAT_STEEL)

    # Twin reinforced concrete bridge piers at X = +-520 cm descending to exact Z = -450.0 cm!
    for px_pier in (-520.0, 520.0):
        # Pier cap beam supporting girders (Z: -132 .. -188 cm)
        m.add_box(px_pier, 0.0, -160.0, 110.0, 940.0, 56.0, MAT_CONCRETE)
        # Twin heavy tapered pier columns with rounded cutwater noses (Z: -188 .. -410 cm)
        for sy in (-1.0, 1.0):
            m.add_frustum(px_pier, sy * 270.0, -410.0, 110.0, 150.0, 90.0, 130.0, 222.0, MAT_CONCRETE)
            m.add_cyl(px_pier - 56.0, sy * 270.0, -300.0, 48.0, 42.0, 218.0, 12, MAT_CONCRETE)
            m.add_cyl(px_pier + 56.0, sy * 270.0, -300.0, 48.0, 42.0, 218.0, 12, MAT_CONCRETE)
            # Flared concrete footing pad grounded at exact Z = -450.0 cm (-4.50m!)
            m.add_box(px_pier, sy * 270.0, -430.0, 160.0, 220.0, 40.0, MAT_CONCRETE)
        # Concrete shear diaphragm wall linking columns
        m.add_box(px_pier, 0.0, -320.0, 56.0, 410.0, 180.0, MAT_CONCRETE)

    # 4. Left & Right Overhead Riveted Steel Pratt Truss Arches (Z = 0.0 to Z = +520.0 cm = +5.20m!)
    n_bays = 8
    bay_x = [-800.0 + i * 200.0 for i in range(n_bays + 1)]
    z_bot = 24.0
    z_top = 498.0  # Inclined end-post corners stay cleanly <= +520.0 cm (+5.20m)!

    for sy in (-1.0, 1.0):
        ty = sy * 474.0
        # Bottom chord (double flanged box girder, flush within X: -800 .. +800 cm)
        m.add_beam((-800.0, ty, z_bot), (800.0, ty, z_bot), 26.0, 28.0, MAT_STEEL)
        m.add_beam((-800.0, ty, z_bot + 16.0), (800.0, ty, z_bot + 16.0), 34.0, 6.0, MAT_STEEL)
        # Top chord (spanning inner 6 bays: -600 .. +600) with top cover flange
        m.add_beam((-600.0, ty, z_top), (600.0, ty, z_top), 28.0, 28.0, MAT_STEEL)
        m.add_beam((-600.0, ty, z_top + 12.0), (600.0, ty, z_top + 12.0), 36.0, 4.0, MAT_STEEL)
        # Inclined end-posts (-790 -> -600 and +790 -> +600 so rotated corners stay inside +-800 cm!)
        m.add_beam((-788.0, ty, z_bot), (-600.0, ty, z_top), 26.0, 26.0, MAT_STEEL)
        m.add_beam((788.0, ty, z_bot),  (600.0, ty, z_top),  26.0, 26.0, MAT_STEEL)

        # Vertical posts at inner stations (-600 .. +600) + riveted gusset plates + rivet stud clusters!
        for xi in range(1, n_bays):
            vx = bay_x[xi]
            m.add_beam((vx, ty, z_bot), (vx, ty, z_top), 20.0, 22.0, MAT_STEEL)
            m.add_beam((vx, ty + sy * 12.0, z_bot), (vx, ty + sy * 12.0, z_top), 28.0, 6.0, MAT_STEEL)
            for gz_n in (z_bot, z_top):
                m.add_box(vx, ty, gz_n, 52.0, 34.0, 44.0, MAT_STEEL)
                # Rivet bolt heads on outer & inner faces of gusset plate
                for rx_off in (-16.0, 0.0, 16.0):
                    for rz_off in (-12.0, 12.0):
                        m.add_cyl(vx + rx_off, ty + sy * 19.0, gz_n + rz_off, 2.2, 2.2, 3.0, 6, MAT_STEEL, rx=90.0)
        # End gusset plates + rivets (kept strictly inside [-800, +800] cm for clean 16.0m span tiling)
        for ex in (-780.0, 780.0):
            m.add_box(ex, ty, z_bot, 40.0, 34.0, 44.0, MAT_STEEL)
            for rx_off in (-10.0, 10.0):
                for rz_off in (-10.0, 10.0):
                    m.add_cyl(ex + rx_off, ty + sy * 19.0, z_bot + rz_off, 2.2, 2.2, 3.0, 6, MAT_STEEL, rx=90.0)

        # Pratt diagonal members (sloping down toward mid-span X=0) + counter-diagonals in center bays
        for xi in range(1, n_bays - 1):
            x0, x1 = bay_x[xi], bay_x[xi + 1]
            if 0.5 * (x0 + x1) < 0.0:
                m.add_beam((x0, ty, z_top), (x1, ty, z_bot), 15.0, 15.0, MAT_STEEL)
            else:
                m.add_beam((x0, ty, z_bot), (x1, ty, z_top), 15.0, 15.0, MAT_STEEL)
        # Center bay X-counter-bracing
        for x0, x1 in ((-200.0, 0.0), (0.0, 200.0)):
            m.add_beam((x0, ty, z_bot), (x1, ty, z_top), 11.0, 11.0, MAT_STEEL)
            m.add_beam((x0, ty, z_top), (x1, ty, z_bot), 11.0, 11.0, MAT_STEEL)

    # Top overhead portal struts & X-bracing across Y (Z = +492..+520 cm -> >4.9m vehicle clearance!)
    for xi in range(1, n_bays):
        px_t = bay_x[xi]
        m.add_beam((px_t, -474.0, z_top), (px_t, 474.0, z_top), 22.0, 26.0, MAT_STEEL)
        m.add_beam((px_t, -474.0, z_top - 28.0), (px_t, 474.0, z_top - 28.0), 14.0, 12.0, MAT_STEEL)
        # Portal knee braces at each overhead cross-strut
        for sy in (-1.0, 1.0):
            m.add_beam((px_t, sy * 474.0, z_top - 82.0), (px_t, sy * 392.0, z_top), 12.0, 12.0, MAT_STEEL)
    # Overhead diagonal wind X-bracing between adjacent top struts
    for xi in range(1, n_bays - 1):
        x0, x1 = bay_x[xi], bay_x[xi + 1]
        m.add_beam((x0, -474.0, z_top), (x1, 474.0, z_top), 10.0, 10.0, MAT_STEEL)
        m.add_beam((x0, 474.0, z_top),  (x1, -474.0, z_top), 10.0, 10.0, MAT_STEEL)

    return m.finalize(bpy, "SM_WW3_Bridge_TrussSpan_HD", mats, ground_to_zero=False, center_xy=True)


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
    expected_asphalt_top_z: Optional[float] = None,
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
    asphalt_zs: List[float] = []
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
                mname = mats[p.material_index]
                used_mat_names.add(mname)
                if mname == "Mat_Bridge_Asphalt":
                    for vi in p.vertices:
                        asphalt_zs.append(world_pts[vi].z)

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
    asphalt_ok = True
    asphalt_top_z = round(max(asphalt_zs), 4) if asphalt_zs else None
    if expected_asphalt_top_z is not None:
        asphalt_ok = (asphalt_top_z is not None) and (abs(asphalt_top_z - expected_asphalt_top_z) <= 0.001)

    if (
        len(all_slot_names) != len(expected_mats)
        or missing_mats
        or empty_slots
        or not uv_ok
        or abs(z_min - expected_z_min) > 0.001
        or not asphalt_ok
        or total_tris < min_tris
        or size_bytes <= 4096
    ):
        raise RuntimeError(
            f"Re-import validation failed for {out_path.name}: "
            f"slots={all_slot_names}, missing={missing_mats}, empty={empty_slots}, "
            f"z_min={z_min} (exp {expected_z_min}), asphalt_top_z={asphalt_top_z}, "
            f"tris={total_tris}, uv_bounds={uv_bounds}, bytes={size_bytes}"
        )

    out_dict: Dict[str, object] = {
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
    if asphalt_top_z is not None:
        out_dict["deck_top_z_m"] = asphalt_top_z
    return out_dict


def build_all(out_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    # (stem, builder_fn, expected_mats, expected_z_min, expected_asphalt_top_z)
    specs: List[Tuple[str, Callable, List[str], float, Optional[float]]] = [
        (
            "SM_WW3_Unit_MBT_West_HD",
            lambda: build_mbt_west_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_MBT_West_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            None,
        ),
        (
            "SM_WW3_Unit_MBT_East_HD",
            lambda: build_mbt_east_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_MBT_East_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            None,
        ),
        (
            "SM_WW3_Unit_JLTV_MRAP_HD",
            lambda: build_jltv_mrap_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_JLTV_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            None,
        ),
        (
            "SM_WW3_Unit_HEMTT_Supply_HD",
            lambda: build_hemtt_supply_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HEMTT_Body", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
            None,
        ),
        (
            "SM_WW3_Bridge_TrussSpan_HD",
            lambda: build_bridge_truss_span_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Bridge_Steel", "Mat_Bridge_Concrete", "Mat_Bridge_Asphalt"],
            -4.5,
            0.0,
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats, exp_z_min, exp_deck_z in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(
            bpy, out_path, expected_mats,
            expected_z_min=exp_z_min, min_tris=3501,
            expected_asphalt_top_z=exp_deck_z,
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
    report_path = out_dir / "cycle6_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle6Units] Built & re-import verified {len(results)}/5 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
