#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 8 HD Airlift, Amphibious Hovercraft, EW & Super-Tank Builder (Blender 5.3.1)
==================================================================================================
Builds and exports 4 hyper-realistic Modern Warfare / CoH3-grade, Smart-UV-mapped
PBR `.glb` meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle8_Units\\:

  1. SM_WW3_Unit_Airlift_HD.glb (~16.0m wingspan Y, ~13.8m fuselage X, ~4.6m tall, +X fwd, z_min=0.0)
     - C-130J Super Hercules / Y-20 4-Engine Tactical Military Transport Aircraft
     - 3 Slots: Mat_Airlift_Body, Mat_Metal_Gunmetal, Mat_Optic_Glass

  2. SM_WW3_Unit_LandingCraft_HD.glb (~18.0m long X, ~9.4m wide Y, ~4.4m tall, +X fwd, z_min=0.0)
     - USN LCAC Amphibious Assault Hovercraft / Landing Craft
     - 4 Slots: Mat_Hover_Hull, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  3. SM_WW3_Unit_EW_Vehicle_HD.glb (~7.6m long X, ~2.8m wide Y, ~3.4m tall, +X fwd, z_min=0.0)
     - Modern 8x8 Armored Electronic Warfare & Counter-Drone Jammer Vehicle (Stryker-EW / Krasukha)
     - 4 Slots: Mat_EW_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  4. SM_WW3_Unit_SuperTank_HD.glb (~10.6m w/ gun, ~8.2m hull, ~4.2m wide, ~2.8m tall, +X fwd, z_min=0.0)
     - Tier-3 Heavy Breakthrough Super-Tank (AbramsX / Armata / Challenger-3 Dreadnought)
     - 4 Slots: Mat_SuperTank_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle8_support_craft.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle8_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 8 HD Airlift, Hovercraft, EW & Super-Tank GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle8_Units GLBs.")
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
    """Centimeter-space procedural bmesh builder with lofting, extrusions, airfoils, tracks & Smart UVs."""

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

    def add_airfoil_wing(
        self, stations: Sequence[Tuple[float, float, float, float, float]],
        mat_idx: int, smooth: bool = False,
    ) -> None:
        """Loft a sharp faceted diamond/hex airfoil wing across span stations: (x_le, x_te, y, z, half_thick)."""
        rings = []
        for x_le, x_te, y, z, th in stations:
            chord = x_le - x_te
            x_mid_f = x_le - chord * 0.34
            x_mid_r = x_le - chord * 0.68
            rings.append([
                (x_le,    y, z),
                (x_mid_f, y, z + th),
                (x_mid_r, y, z + th * 0.85),
                (x_te,    y, z),
                (x_mid_r, y, z - th * 0.65),
                (x_mid_f, y, z - th * 0.75),
            ])
        self.add_loft_pts(rings, mat_idx, cap_start=True, cap_end=True, smooth=smooth)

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
        smooth: bool = True, through_bore: bool = False,
    ) -> None:
        """Open-front cylindrical sleeve along local +X, or open both-ends shroud if through_bore=True."""
        hx = length * 0.5
        if through_bore:
            outer_r, outer_f, inner_f, inner_r_end = [], [], [], []
            for i in range(segs):
                ang = (2.0 * math.pi * i) / segs
                cu, su = math.cos(ang), math.sin(ang)
                outer_r.append(self.bm.verts.new((-hx, cu * r_outer, su * r_outer)))
                outer_f.append(self.bm.verts.new((+hx, cu * r_outer, su * r_outer)))
                inner_f.append(self.bm.verts.new((+hx, cu * r_inner, su * r_inner)))
                inner_r_end.append(self.bm.verts.new((-hx, cu * r_inner, su * r_inner)))
            new_verts = outer_r + outer_f + inner_f + inner_r_end
            for i in range(segs):
                j = (i + 1) % segs
                for quad, sm in (
                    ((outer_r[i], outer_f[i], outer_f[j], outer_r[j]), smooth),
                    ((outer_f[i], inner_f[i], inner_f[j], outer_f[j]), False),
                    ((inner_f[i], inner_r_end[i], inner_r_end[j], inner_f[j]), smooth),
                    ((inner_r_end[i], outer_r[i], outer_r[j], inner_r_end[j]), False),
                ):
                    f = self.bm.faces.new(quad)
                    f.material_index = mat_idx
                    f.smooth = sm
            self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, cz, rx, ry, rz), verts=new_verts)
            return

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
        caliber_len: float = 124.0, with_atgm_pod: bool = False,
    ) -> None:
        """Modular CROWS / .50-cal M2HB roof weapon station with armored cradle, barrel, ammo box & optic."""
        self.add_cyl(cx, cy, z_base + 5.0, 18.0, 16.0, 10.0, 12, mat_metal)
        self.add_box(cx - 4.0, cy, z_base + 18.0, 34.0, 32.0, 18.0, mat_armor)
        for dy in (-15.0, 15.0):
            self.add_box(cx + 2.0, cy + dy, z_base + 30.0, 18.0, 6.0, 20.0, mat_metal)
        gz = z_base + 36.0
        self.add_box(cx + 12.0, cy, gz, 46.0, 14.0, 14.0, mat_metal)
        self.add_cyl_x(cx + 34.0, cx + 64.0, cy, gz + 1.0, 3.6, 3.4, 10, mat_metal)
        self.add_cyl_x(cx + 64.0, cx + caliber_len, cy, gz + 1.0, 2.2, 2.0, 10, mat_metal)
        self.add_cyl_x(cx + caliber_len, cx + caliber_len + 8.0, cy, gz + 1.0, 3.0, 2.5, 8, mat_metal)
        self.add_box(cx + 8.0, cy - 19.0, gz - 4.0, 30.0, 14.0, 18.0, mat_armor)
        self.add_box(cx + 14.0, cy + 19.0, gz + 2.0, 24.0, 14.0, 16.0, mat_armor)
        self.add_box(cx + 26.0, cy + 19.0, gz + 2.0, 4.0, 10.0, 10.0, mat_glass)
        if with_atgm_pod:
            self.add_box(cx - 2.0, cy - 30.0, gz + 2.0, 64.0, 16.0, 22.0, mat_armor)
            for dz_m in (-5.0, 6.0):
                self.add_cyl_x(cx - 32.0, cx + 34.0, cy - 30.0, gz + 2.0 + dz_m, 5.2, 5.2, 10, mat_metal)
                self.add_cyl_x(cx + 34.0, cx + 38.0, cy - 30.0, gz + 2.0 + dz_m, 4.2, 3.0, 10, mat_glass)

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

    def add_parabolic_dish(
        self, cx: float, cy: float, cz: float, radius: float, depth: float,
        segs: int, rings: int, mat_dish: int, mat_metal: int,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
    ) -> None:
        """Concave parabolic EW jamming dish facing local +X with rim, backing ribs & tripod feed horn."""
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
        # Front concave bowl + back convex shell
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
        # Outer rim & center caps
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

        # Central tripod feed horn protruding along +X
        feed_x = depth * 1.15
        for fi in range(3):
            fa = (2.0 * math.pi * fi) / 3.0
            p_base = (depth * 0.55, math.cos(fa) * radius * 0.65, math.sin(fa) * radius * 0.65)
            p_tip = (feed_x, 0.0, 0.0)
            v0 = self.Vector(p_base)
            v1 = self.Vector(p_tip)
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

        # Rear mounting collar
        res_col = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=12,
            radius1=radius * 0.24, radius2=radius * 0.28, depth=radius * 0.25,
        )
        col_xf = self.Matrix.Translation((-thick - radius * 0.12, 0.0, 0.0)) @ self.Euler((0.0, math.radians(90.0), 0.0), "XYZ").to_matrix().to_4x4()
        self._tag_verts(res_col["verts"], mat_metal, col_xf, True)
        all_verts.extend(res_col["verts"])

        self.bmesh.ops.transform(self.bm, matrix=xform, verts=all_verts)

    def add_propeller_6blade(
        self, cx: float, cy: float, cz: float, spinner_r: float, spinner_len: float,
        blade_len: float, blade_w: float, mat_spinner: int, mat_blade: int,
    ) -> None:
        """6-blade angled scimitar propeller hub + nose spinner cone pointing along +X."""
        self.add_cyl_x(cx, cx + spinner_len, cy, cz, spinner_r, spinner_r * 0.16, 16, mat_spinner, smooth=True)
        self.add_cyl(cx - 4.0, cy, cz, spinner_r * 0.96, spinner_r * 0.96, 14.0, 16, mat_blade, ry=90.0, smooth=True)
        for bi in range(6):
            ang = (2.0 * math.pi * bi) / 6.0
            ca, sa = math.cos(ang), math.sin(ang)
            r0 = spinner_r * 0.72
            r_mid = r0 + blade_len * 0.55
            r_tip = r0 + blade_len
            # Pitched scimitar blade via 3-station loft
            rings = []
            for r_cur, cw, sweep, pitch in (
                (r0,    blade_w * 0.55, 0.0,          22.0),
                (r_mid, blade_w * 1.05, blade_w * 0.25, 34.0),
                (r_tip, blade_w * 0.42, blade_w * 0.85, 44.0),
            ):
                pr = math.radians(pitch)
                dx_w = math.sin(pr) * cw * 0.5
                dt_w = math.cos(pr) * cw * 0.5
                th = max(0.8, cw * 0.14)
                py_c, pz_c = cy + ca * r_cur, cz + sa * r_cur
                ty_u, tz_u = -sa, ca
                rings.append([
                    (cx - sweep + dx_w, py_c + ty_u * dt_w, pz_c + tz_u * dt_w),
                    (cx - sweep + th,   py_c,               pz_c),
                    (cx - sweep - dx_w, py_c - ty_u * dt_w, pz_c - tz_u * dt_w),
                    (cx - sweep - th,   py_c,               pz_c),
                ])
            self.add_loft_pts(rings, mat_blade, cap_start=True, cap_end=True, smooth=False)

    def finalize(
        self, bpy, name: str, mats: Sequence,
        smart_uv_angle_deg: float = 66.0,
        ground_to_zero: bool = True,
        center_xy: bool = True,
    ):
        """Triangulate, compute outward normals, convert cm -> m, ground Z=0, and apply Smart/Box UV [0,1]."""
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
# UNIT 1: SM_WW3_Unit_Airlift_HD (~16.0m span Y, ~13.8m length X, ~4.6m tall)
# ==============================================================================
def build_airlift_hd(bpy, bmesh, Euler, Matrix, Vector):
    """C-130J Super Hercules / Y-20 4-Engine Tactical Military Transport Aircraft (+X forward, Z=0)."""
    MAT_BODY, MAT_METAL, MAT_OPTIC = 0, 1, 2
    mats = _create_materials(bpy, [
        ("Mat_Airlift_Body",   (0.31, 0.34, 0.37, 1.0), 0.16, 0.58, 0.42),
        ("Mat_Metal_Gunmetal", (0.13, 0.14, 0.16, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",    (0.05, 0.19, 0.29, 1.0), 0.24, 0.06, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Cylindrical Heavy Cargo Fuselage with Flat Belly, Stepped Flight Deck & Upswept Beaver-Tail Ramp
    #    X: -690 .. +690 cm (13.80m), fuselage centerline ~Z = 152 cm
    n_seg = 24
    def fuse_ring(ry: float, rz_top: float, rz_bot: float, z_c: float, flat_floor_z: float):
        pts = []
        for i in range(n_seg):
            ang = (2.0 * math.pi * i) / n_seg
            py = math.sin(ang) * ry
            c = math.cos(ang)
            pz = z_c + (c * rz_top if c >= 0.0 else c * rz_bot)
            if pz < flat_floor_z:
                pz = flat_floor_z + (pz - flat_floor_z) * 0.15
            pts.append((py, pz))
        return pts

    # Main fuselage body up to radome collar X=+650
    fuse_stations = [
        (-690.0, fuse_ring( 12.0,  12.0,  12.0, 212.0, 200.0)),  # Tailcone tip
        (-620.0, fuse_ring( 32.0,  34.0,  30.0, 206.0, 176.0)),  # Aft beaver-tail ramp end
        (-500.0, fuse_ring( 62.0,  64.0,  58.0, 186.0, 128.0)),  # Upswept cargo ramp slope
        (-360.0, fuse_ring( 92.0,  94.0,  88.0, 166.0,  78.0)),  # Aft fuselage shoulder
        (-220.0, fuse_ring(106.0, 108.0, 104.0, 158.0,  56.0)),  # Full cargo cabin
        (   0.0, fuse_ring(108.0, 110.0, 104.0, 158.0,  56.0)),  # Wing box mid-fuselage
        ( 260.0, fuse_ring(108.0, 110.0, 104.0, 158.0,  56.0)),  # Forward cargo bay
        ( 420.0, fuse_ring(104.0, 108.0,  98.0, 158.0,  58.0)),  # Crew cabin transition
        ( 520.0, fuse_ring( 92.0,  98.0,  88.0, 156.0,  68.0)),  # Flight deck step base
        ( 605.0, fuse_ring( 68.0,  64.0,  66.0, 140.0,  76.0)),  # Nose cone shoulder
        ( 652.0, fuse_ring( 42.0,  42.0,  42.0, 134.0,  92.0)),  # Radome seam collar
    ]
    m.add_loft_x(fuse_stations, MAT_BODY, cap_start=True, cap_end=True, smooth=True)

    # Blunt Dark Radar Nose Radome (+X: +652 .. +690 cm) + pitot probes & nose FLIR turret
    radome_stations = [
        (652.0, fuse_ring(42.0, 42.0, 42.0, 134.0, 92.0)),
        (674.0, fuse_ring(28.0, 28.0, 28.0, 133.0, 105.0)),
        (687.0, fuse_ring(12.0, 12.0, 12.0, 132.0, 120.0)),
        (690.0, fuse_ring( 3.0,  3.0,  3.0, 132.0, 129.0)),
    ]
    m.add_loft_x(radome_stations, MAT_METAL, cap_start=True, cap_end=True, smooth=True)
    for sy in (-1.0, 1.0):
        m.add_cyl_x(642.0, 668.0, sy * 36.0, 124.0, 1.6, 0.7, 6, MAT_METAL)  # Pitot probe
    # Under-nose EO/FLIR targeting turret ball
    m.add_cyl(605.0, 0.0, 74.0, 13.0, 12.0, 12.0, 12, MAT_METAL)
    m.add_sphere(605.0, 0.0, 64.0, 13.0, 14, 10, MAT_METAL)
    m.add_box(616.0, 0.0, 64.0, 6.0, 12.0, 10.0, MAT_OPTIC)

    # Stepped Multi-Pane Armored Cockpit Windshield Brow (X: +460 .. +605 cm)
    cockpit_rings = [
        [(460.0, -76.0, 210.0), (460.0, 76.0, 210.0), (460.0, 48.0, 260.0), (460.0, -48.0, 260.0)],
        [(526.0, -74.0, 198.0), (526.0, 74.0, 198.0), (526.0, 48.0, 248.0), (526.0, -48.0, 248.0)],
        [(575.0, -64.0, 174.0), (575.0, 64.0, 174.0), (560.0, 44.0, 216.0), (560.0, -44.0, 216.0)],
        [(612.0, -42.0, 156.0), (612.0, 42.0, 156.0), (598.0, 26.0, 182.0), (598.0, -26.0, 182.0)],
    ]
    m.add_loft_pts(cockpit_rings, MAT_BODY, cap_start=True, cap_end=True, smooth=False)
    # 6-pane wrap-around windshield glazing + crisp mullions + lower chin observation panes
    for sy in (-1.0, 1.0):
        m.add_box(580.0, sy * 18.0, 194.0, 32.0, 28.0, 8.0, MAT_OPTIC, ry=34.0, rz=sy * -16.0)
        m.add_box(564.0, sy * 44.0, 192.0, 30.0, 24.0, 8.0, MAT_OPTIC, rx=sy * 16.0, ry=28.0, rz=sy * -44.0)
        m.add_box(540.0, sy * 62.0, 196.0, 32.0, 10.0, 20.0, MAT_OPTIC, rx=sy * 22.0, rz=sy * -10.0)
        # Lower chin observer windows + fuselage side portholes
        m.add_box(585.0, sy * 42.0, 156.0, 24.0, 16.0, 10.0, MAT_OPTIC, rx=sy * 24.0, ry=20.0, rz=sy * -36.0)
        m.add_box(556.0, sy * 62.0, 208.0, 4.0, 4.0, 26.0, MAT_BODY, rx=sy * 20.0)  # Mullion
        # Side cockpit frame divider & cabin porthole windows + paratroop jump door
        m.add_box(420.0, sy * 102.0, 180.0, 36.0, 6.0, 56.0, MAT_METAL)  # Crew/paratroop door outline
        for wx in (-290.0, -180.0, 120.0, 230.0, 340.0):
            m.add_cyl(wx, sy * 106.0, 178.0, 9.0, 9.0, 6.0, 10, MAT_OPTIC, rx=90.0)
    m.add_box(582.0, 0.0, 196.0, 34.0, 5.0, 10.0, MAT_BODY, ry=34.0)  # Center windshield post

    # Bulging Side Main Landing-Gear Sponsons (X: -195 .. +175, Y: +-98 .. +-156, Z: 58 .. 138)
    for sy in (-1.0, 1.0):
        sy_in = sy * 92.0
        sy_mid = sy * 136.0
        sy_out = sy * 158.0
        sponson_pts = [
            [( 185.0, sy_in,  66.0), ( 185.0, sy_in,  122.0), ( 165.0, sy_mid, 114.0), ( 165.0, sy_mid, 72.0)],
            [( 105.0, sy_in,  56.0), ( 105.0, sy_in,  140.0), ( 105.0, sy_out, 128.0), ( 105.0, sy_out, 62.0)],
            [(-115.0, sy_in,  56.0), (-115.0, sy_in,  140.0), (-115.0, sy_out, 128.0), (-115.0, sy_out, 62.0)],
            [(-205.0, sy_in,  66.0), (-205.0, sy_in,  124.0), (-185.0, sy_mid, 116.0), (-185.0, sy_mid, 74.0)],
        ]
        m.add_loft_pts(sponson_pts, MAT_BODY, cap_start=True, cap_end=True, smooth=False)
        # Sponson forward cooling intake scoop + aft chaff/flare dispenser pod
        m.add_box(168.0, sy * 124.0, 96.0, 18.0, 20.0, 18.0, MAT_METAL)
        m.add_box(-195.0, sy * 126.0, 94.0, 24.0, 16.0, 16.0, MAT_METAL)
        # Recessed wheel well dark cavity & open landing gear doors
        m.add_box(-20.0, sy * 136.0, 62.0, 172.0, 38.0, 10.0, MAT_METAL)
        m.add_box(-20.0, sy * 158.0, 48.0, 168.0, 5.0, 34.0, MAT_BODY, rx=sy * 10.0)

    # Upswept Rear Beaver-Tail Cargo Ramp Door Frame & Ventral Strakes
    m.add_box(-475.0, 0.0, 124.0, 176.0, 92.0, 12.0, MAT_METAL, ry=-18.0)  # Recessed cargo ramp door
    for sy in (-1.0, 1.0):
        m.add_box(-475.0, sy * 48.0, 124.0, 170.0, 8.0, 14.0, MAT_BODY, ry=-18.0)
        m.add_box(-560.0, sy * 34.0, 152.0, 110.0, 5.0, 22.0, MAT_BODY, rx=sy * -26.0, ry=-14.0)  # Aft ventral strake

    # Dorsal SATCOM Dome, Aerial Refueling Probe/Slipway & Blade Antennas
    m.add_cyl(280.0, 0.0, 272.0, 24.0, 18.0, 12.0, 14, MAT_BODY)
    m.add_sphere(280.0, 0.0, 278.0, 20.0, 14, 10, MAT_BODY, sx=1.5, sy=1.0, sz=0.6)
    m.add_cyl_x(395.0, 465.0, 16.0, 268.0, 4.5, 3.0, 10, MAT_METAL)  # Refueling probe fairing
    for ax in (-180.0, 140.0, 385.0):
        m.add_box(ax, 0.0, 278.0, 24.0, 3.5, 18.0, MAT_METAL, ry=-14.0)

    # 2. Landing Gear Grounded Cleanly at z_min = 0.0 (Nose Gear + Tandem Main Gear Bogies)
    # Nose gear at X=+505, twin wheels radius=20 cm -> cz=20.6 -> z_min ~ 0.0
    m.add_cyl(505.0, 0.0, 58.0, 6.0, 7.0, 72.0, 10, MAT_METAL, ry=8.0)
    m.add_strut((482.0, 0.0, 78.0), (505.0, 0.0, 32.0), 3.8, 3.2, 8, MAT_METAL)
    m.add_cyl_y(505.0, -18.0, 18.0, 20.6, 4.2, 4.2, 10, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_wheel(505.0, sy * 12.0, 20.6, 20.0, 12.0, sy, MAT_METAL, MAT_BODY, segs=18, lugs=8)
    m.add_box(505.0, -24.0, 56.0, 54.0, 4.0, 34.0, MAT_BODY)

    # Tandem main gear bogies under sponsons (X=-75, X=+25, Y=+-134, wheel radius=26 cm -> cz=26.6 -> z_min ~ 0.0)
    for sy in (-1.0, 1.0):
        gy = sy * 134.0
        for gx_m in (-75.0, 25.0):
            m.add_cyl(gx_m, gy, 54.0, 6.5, 7.5, 58.0, 10, MAT_METAL)
            m.add_strut((gx_m, sy * 114.0, 78.0), (gx_m, gy, 34.0), 4.0, 3.5, 8, MAT_METAL)
            m.add_cyl_y(gx_m, gy - 16.0, gy + 16.0, 26.6, 4.5, 4.5, 10, MAT_METAL)
            for wy_o in (-11.0, 11.0):
                m.add_wheel(gx_m, gy + wy_o, 26.6, 26.0, 14.0, 1.0 if wy_o > 0 else -1.0,
                            MAT_METAL, MAT_BODY, segs=18, lugs=10)

    # 3. High Shoulder-Mounted Tapered Wing (Wingspan Y: -800 .. +800 cm = 16.00m!)
    #    Root chord X: -100 .. +155 (255 cm), Tip chord X: -72 .. +44 (116 cm)
    for sy in (-1.0, 1.0):
        wing_stations = [
            (156.0, -104.0, sy *   0.0, 252.0, 22.0),
            (152.0, -100.0, sy * 105.0, 254.0, 20.0),
            (126.0,  -90.0, sy * 280.0, 251.0, 16.0),
            ( 94.0,  -82.0, sy * 480.0, 246.0, 12.0),
            ( 62.0,  -75.0, sy * 680.0, 241.0,  8.5),
            ( 44.0,  -70.0, sy * 800.0, 238.0,  5.5),  # Tip at exact Y = +-800 cm!
        ]
        m.add_airfoil_wing(wing_stations, MAT_BODY)
        # Wingtip navigation pod + trailing-edge flap track fairings (4 per wing)
        m.add_cyl_x(-70.0, 44.0, sy * 799.0, 238.0, 5.5, 4.5, 10, MAT_METAL)
        m.add_box(42.0, sy * 799.0, 238.0, 12.0, 7.0, 7.0, MAT_OPTIC)
        for fy in (190.0, 365.0, 540.0, 675.0):
            t_y = fy / 800.0
            fx_te = -104.0 + t_y * 34.0
            fz_w = 252.0 - t_y * 14.0
            m.add_cyl_x(fx_te - 22.0, fx_te + 32.0, sy * fy, fz_w - 8.0, 4.0, 6.5, 8, MAT_BODY)

    # 4. 4 Underslung Turboprop Engine Nacelles (Y = +-270 & +-475 cm) + 6-Blade Scimitar Propellers + Drop Tanks!
    nacelle_specs = [
        # (y_pos, x_prop, x_aft, z_nacelle, rad)
        (270.0, 286.0,  68.0, 230.0, 28.0),
        (475.0, 252.0,  46.0, 224.0, 26.0),
    ]
    for sy in (-1.0, 1.0):
        for ny_base, x_prop, x_aft, nz, nr in nacelle_specs:
            ny = sy * ny_base
            # Streamlined lofted turboprop cowling
            nac_stations = [
                (x_aft,           [(ny + math.cos(a) * nr * 0.45, nz + math.sin(a) * nr * 0.45) for a in [2 * math.pi * k / 16 for k in range(16)]]),
                (x_aft + 75.0,    [(ny + math.cos(a) * nr * 0.92, nz + math.sin(a) * nr * 0.96) for a in [2 * math.pi * k / 16 for k in range(16)]]),
                (x_prop - 58.0,   [(ny + math.cos(a) * nr,        nz + math.sin(a) * nr * 1.04) for a in [2 * math.pi * k / 16 for k in range(16)]]),
                (x_prop - 12.0,   [(ny + math.cos(a) * nr * 0.86, nz + math.sin(a) * nr * 0.88) for a in [2 * math.pi * k / 16 for k in range(16)]]),
            ]
            m.add_loft_x(nac_stations, MAT_BODY, cap_start=True, cap_end=True, smooth=True)
            # Chin oil-cooler air scoop + dark recessed intake + dorsal exhaust tailpipe
            m.add_box(x_prop - 44.0, ny, nz - nr - 6.0, 56.0, nr * 0.95, 16.0, MAT_BODY)
            m.add_box(x_prop - 15.0, ny, nz - nr - 6.0, 8.0, nr * 0.72, 11.0, MAT_METAL)
            m.add_cyl_x(x_aft - 18.0, x_aft + 48.0, ny, nz + nr * 0.78, 8.5, 10.5, 12, MAT_METAL)
            # 6-blade angled scimitar propeller + nose spinner cone
            m.add_propeller_6blade(
                x_prop, ny, nz, spinner_r=nr * 0.64, spinner_len=36.0,
                blade_len=78.0, blade_w=13.5, mat_spinner=MAT_BODY, mat_blade=MAT_METAL,
            )

        # Underwing external drop tanks (between inner & outer engines or outboard at Y = +-595)
        dy_tank = sy * 595.0
        m.add_box(24.0, dy_tank, 224.0, 74.0, 7.0, 26.0, MAT_BODY)  # Wing pylon
        m.add_cyl_x(-84.0, 124.0, dy_tank, 200.0, 15.0, 15.0, 14, MAT_BODY)
        m.add_cyl_x(124.0, 166.0, dy_tank, 200.0, 15.0,  2.5, 14, MAT_BODY)  # Nose cap
        m.add_cyl_x(-122.0, -84.0, dy_tank, 200.0, 3.0, 15.0, 14, MAT_BODY)  # Tail cone
        for fa in (45.0, 135.0, 225.0, 315.0):
            fr = math.radians(fa)
            m.add_box(-108.0, dy_tank + math.cos(fr) * 14.0, 200.0 + math.sin(fr) * 14.0, 22.0, 2.5, 12.0, MAT_METAL, rx=fa)

    # 5. Tall Swept Vertical Tail Fin (Z up to 460.0 cm = 4.60m!) + Horizontal Stabilizers
    # Dorsal fin fillet strake + tall vertical stabilizer
    vtail_stations = [
        (-285.0, -610.0, 0.0, 240.0, 14.0),
        (-420.0, -635.0, 0.0, 290.0, 12.0),
        (-525.0, -665.0, 0.0, 385.0,  9.5),
        (-570.0, -685.0, 0.0, 460.0,  7.0),  # Tail tip at exact Z = 460.0 cm!
    ]
    m.add_airfoil_wing(vtail_stations, MAT_BODY)
    m.add_box(-668.0, 0.0, 365.0, 6.0, 16.0, 150.0, MAT_METAL, ry=14.0)  # Rudder hinge seam
    m.add_box(-595.0, 0.0, 456.0, 56.0, 8.0, 8.0, MAT_METAL)            # Tail-top antenna fairing

    # Broad Tapered Horizontal Stabilizers (Y: -278 .. +278 cm, Z = 228 cm)
    for sy in (-1.0, 1.0):
        htail_stations = [
            (-525.0, -665.0, sy *   0.0, 228.0, 10.0),
            (-565.0, -675.0, sy * 140.0, 230.0,  7.5),
            (-605.0, -682.0, sy * 278.0, 232.0,  4.5),
        ]
        m.add_airfoil_wing(htail_stations, MAT_BODY)

    return m.finalize(bpy, "SM_WW3_Unit_Airlift_HD", mats)


# ==============================================================================
# UNIT 2: SM_WW3_Unit_LandingCraft_HD (~18.0m long X, ~9.4m wide Y, ~4.4m tall)
# ==============================================================================
def build_landing_craft_hd(bpy, bmesh, Euler, Matrix, Vector):
    """USN LCAC Amphibious Assault Hovercraft / Landing Craft (+X forward, Z=0)."""
    MAT_HULL, MAT_SKIRT, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Hover_Hull",     (0.32, 0.35, 0.38, 1.0), 0.25, 0.54, 0.45),
        ("Mat_Track_Rubber",   (0.04, 0.04, 0.045, 1.0), 0.04, 0.86, 0.22),
        ("Mat_Metal_Gunmetal", (0.13, 0.14, 0.16, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",    (0.05, 0.20, 0.30, 1.0), 0.22, 0.07, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Thick Ribbed Black Flexible Rubber Air-Cushion Hover Skirt Framing Entire Base (z_min = 0.0)
    #    Outer footprint: X: -880 .. +820 (hull skirt), bow ramp reaches +920 -> total 18.00m!
    #    Width Y: -470 .. +470 cm = 9.40m!
    def rounded_rect_pts(x0: float, x1: float, y0: float, y1: float, rad: float, corner_segs: int = 5):
        pts = []
        corners = [
            (x1 - rad, y1 - rad, 0.0, 0.5 * math.pi),
            (x0 + rad, y1 - rad, 0.5 * math.pi, math.pi),
            (x0 + rad, y0 + rad, math.pi, 1.5 * math.pi),
            (x1 - rad, y0 + rad, 1.5 * math.pi, 2.0 * math.pi),
        ]
        for cx_c, cy_c, a0, a1 in corners:
            for k in range(corner_segs + 1):
                ang = a0 + (a1 - a0) * (k / float(corner_segs))
                pts.append((cx_c + math.cos(ang) * rad, cy_c + math.sin(ang) * rad))
        return pts

    # Multi-tier inflated air-cushion bag skirt (Z: 0 .. 76 cm)
    skirt_bot = rounded_rect_pts(-862.0, 804.0, -456.0, 456.0, 96.0)
    skirt_mid = rounded_rect_pts(-878.0, 820.0, -470.0, 470.0, 102.0)  # Bulging cushion max Y=+-470!
    skirt_top = rounded_rect_pts(-852.0, 794.0, -448.0, 448.0, 92.0)
    m.add_loft_pts(
        [
            [(px, py,  0.0) for px, py in skirt_bot],
            [(px, py, 36.0) for px, py in skirt_mid],
            [(px, py, 76.0) for px, py in skirt_top],
        ],
        MAT_SKIRT, cap_start=True, cap_end=True, smooth=True,
    )

    # Ribbed vertical finger-skirt cushions along port/starboard & bow/stern perimeters
    for rx_f in range(-735, 705, 52):
        for sy in (-1.0, 1.0):
            m.add_cyl(float(rx_f), sy * 462.0, 26.0, 18.0, 16.0, 52.0, 10, MAT_SKIRT, rx=sy * 6.0)
    for ry_f in range(-330, 331, 52):
        for sx in (-1.0, 1.0):
            cx_f = 812.0 if sx > 0 else -870.0
            m.add_cyl(cx_f, float(ry_f), 26.0, 18.0, 16.0, 52.0, 10, MAT_SKIRT, ry=sx * -6.0)
    # Clamping steel skirt retainer rim
    m.add_polygon_prism(rounded_rect_pts(-850.0, 792.0, -446.0, 446.0, 90.0), 74.0, 84.0, MAT_METAL)

    # 2. Flat Armored Aluminum Buoyancy Hull + Wide Open Central Vehicle Well-Deck
    #    Side sponson decks (Y: +-225 .. +-442) & open recessed well-deck floor (Z=108 cm)
    m.add_box(-28.0, 0.0, 96.0, 1630.0, 880.0, 28.0, MAT_HULL)  # Main aluminum buoyancy hull box
    # Recessed well-deck heavy tread strips & cargo tie-down padeyes
    for wx_t in range(-720, 740, 88):
        m.add_box(float(wx_t), 0.0, 111.0, 22.0, 404.0, 3.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        for px_t in range(-660, 680, 130):
            m.add_box(float(px_t), sy * 195.0, 112.0, 18.0, 16.0, 4.0, MAT_METAL)

    # Raised Port & Starboard Side Blast Walls / Sponson Walkways (Y: +-228 .. +-440, Z: 110 .. 188)
    for sy in (-1.0, 1.0):
        m.add_box(-25.0, sy * 334.0, 138.0, 1520.0, 206.0, 56.0, MAT_HULL)
        # Inner coaming blast wall bordering vehicle well-deck
        m.add_box(-25.0, sy * 234.0, 174.0, 1500.0, 18.0, 32.0, MAT_HULL)
        for ri in range(13):
            rx_r = -730.0 + ri * 118.0
            m.add_box(rx_r, sy * 224.0, 162.0, 12.0, 10.0, 44.0, MAT_METAL)  # Well-deck vertical gusset ribs
        # Outer deck safety stanchions & handrail
        for rx_s in range(-740, 750, 140):
            m.add_cyl(float(rx_s), sy * 432.0, 186.0, 2.5, 2.5, 38.0, 6, MAT_METAL)
        m.add_strut((-740.0, sy * 432.0, 204.0), (740.0, sy * 432.0, 204.0), 2.0, 2.0, 6, MAT_METAL)
        # Mooring bollards & liferaft canisters
        for bx in (-755.0, 745.0):
            m.add_cyl(bx, sy * 395.0, 174.0, 8.0, 7.5, 18.0, 10, MAT_METAL)
        for lx in (-420.0, 60.0):
            m.add_cyl(lx, sy * 426.0, 176.0, 14.0, 14.0, 46.0, 10, MAT_HULL, ry=90.0)

    # Lowered Front Bow Assault Ramp (+X: +775 .. +920 cm -> X_max = +920 -> 18.00m total length!)
    m.add_box(848.0, 0.0, 58.0, 148.0, 430.0, 16.0, MAT_HULL, ry=36.0)
    for sy_g in (-1.0, 1.0):
        m.add_box(848.0, sy_g * 212.0, 62.0, 148.0, 14.0, 24.0, MAT_METAL, ry=36.0)  # Ramp side rails
        # Bow hydraulic ramp winch post & lifting cable
        m.add_box(768.0, sy_g * 244.0, 198.0, 32.0, 28.0, 68.0, MAT_HULL)
        m.add_strut((772.0, sy_g * 230.0, 224.0), (898.0, sy_g * 212.0, 24.0), 2.2, 2.2, 6, MAT_METAL)
        # Bow armored splash shield & navigation light
        m.add_box(775.0, sy_g * 336.0, 184.0, 28.0, 174.0, 40.0, MAT_HULL, ry=-18.0)
        m.add_box(788.0, sy_g * 380.0, 196.0, 8.0, 14.0, 12.0, MAT_OPTIC)
    for ri_c in range(6):
        t_c = (ri_c + 0.5) / 6.0
        cx_c = 790.0 + t_c * 116.0
        cz_c = 104.0 - t_c * 78.0
        m.add_box(cx_c, 0.0, cz_c, 8.0, 402.0, 5.0, MAT_METAL, ry=36.0)  # Ramp anti-slip cleats

    # Stern Loading Gate (-X: -840 .. -775 cm)
    m.add_box(-812.0, 0.0, 128.0, 22.0, 424.0, 56.0, MAT_HULL, ry=-14.0)
    for sy_g in (-1.0, 1.0):
        m.add_box(-805.0, sy_g * 195.0, 134.0, 28.0, 20.0, 48.0, MAT_METAL)

    # 3. Starboard (-Y) Armored Pilot Control Cabin + Communications Radar Mast (Z up to 440.0 cm!)
    cx_p, cy_p = 275.0, -334.0
    m.add_frustum(cx_p, cy_p, 166.0, 260.0, 164.0, 224.0, 142.0, 118.0, MAT_HULL)   # Pilot cabin house
    m.add_frustum(cx_p + 12.0, cy_p, 284.0, 210.0, 136.0, 228.0, 146.0, 26.0, MAT_HULL)  # Bridge overhang roof
    # Wrap-around tinted armored bridge windows (front, port overlooking well-deck, starboard)
    m.add_box(cx_p + 108.0, cy_p, 254.0, 10.0, 118.0, 28.0, MAT_OPTIC, ry=-12.0)
    m.add_box(cx_p + 28.0, cy_p + 70.0, 254.0, 144.0, 10.0, 28.0, MAT_OPTIC, rx=10.0)
    m.add_box(cx_p + 28.0, cy_p - 70.0, 254.0, 144.0, 10.0, 28.0, MAT_OPTIC, rx=-10.0)
    for mx_w in (-18.0, 32.0, 82.0):
        m.add_box(cx_p + mx_w, cy_p + 72.0, 254.0, 6.0, 8.0, 30.0, MAT_HULL, rx=10.0)
    # Cabin side door & roof HVAC + searchlight
    m.add_box(cx_p - 86.0, cy_p + 76.0, 214.0, 44.0, 6.0, 74.0, MAT_METAL)
    m.add_box(cx_p - 38.0, cy_p, 318.0, 68.0, 76.0, 18.0, MAT_METAL)
    m.add_cyl(cx_p + 86.0, cy_p + 46.0, 320.0, 10.0, 10.0, 16.0, 10, MAT_METAL, ry=90.0)
    m.add_box(cx_p + 95.0, cy_p + 46.0, 320.0, 4.0, 14.0, 14.0, MAT_OPTIC)

    # Communications & Navigation Radar Mast on cabin roof (Z: 310 -> 440.0 cm = 4.40m!)
    mx_m, my_m = cx_p - 12.0, cy_p
    for sx_l in (-18.0, 18.0):
        for sy_l in (-18.0, 18.0):
            m.add_strut((mx_m + sx_l, my_m + sy_l, 310.0), (mx_m + sx_l * 0.5, my_m + sy_l * 0.5, 412.0), 3.2, 2.2, 6, MAT_METAL)
    m.add_box(mx_m, my_m, 368.0, 8.0, 88.0, 6.0, MAT_METAL)   # Yardarm
    m.add_box(mx_m, my_m, 412.0, 28.0, 32.0, 10.0, MAT_METAL)  # Mast platform
    m.add_box(mx_m, my_m, 424.0, 14.0, 112.0, 12.0, MAT_HULL, rz=18.0)  # Rotating X-band radar bar
    m.add_cyl(mx_m - 64.0, my_m - 26.0, 322.0, 12.0, 10.0, 14.0, 12, MAT_METAL)
    m.add_sphere(mx_m - 64.0, my_m - 26.0, 336.0, 16.0, 12, 8, MAT_HULL)  # SATCOM dome
    m.add_cyl(mx_m, my_m, 426.0, 2.4, 1.0, 28.0, 8, MAT_METAL)  # Top spire -> 426 + 14 = 440.0 cm!

    # Forward Deck Self-Defense RWS / .50-cal Mount (Port Bow Deck)
    m.add_crows_rws(560.0, 334.0, 166.0, MAT_HULL, MAT_METAL, MAT_OPTIC, caliber_len=110.0)

    # 4. Portside (+Y) & Starboard Turbine Intake Housings + Twin Bow-Thruster Vectoring Nozzles
    for sy in (-1.0, 1.0):
        ty_h = sy * 334.0
        # Main turbine machinery deckhouse
        m.add_box(-210.0, ty_h, 214.0, 590.0, 164.0, 96.0, MAT_HULL)
        # Forward-facing filtered turbine demister air-intake grille louvers
        m.add_frustum(108.0, ty_h, 166.0, 58.0, 152.0, 32.0, 136.0, 92.0, MAT_METAL)
        for li in range(5):
            m.add_box(134.0, ty_h, 178.0 + li * 16.0, 8.0, 132.0, 5.0, MAT_HULL)
        # Twin vertical turbine exhaust stacks atop machinery house
        for ex_x in (-110.0, -290.0):
            m.add_cyl(ex_x, ty_h, 278.0, 22.0, 20.0, 38.0, 14, MAT_METAL)
            m.add_hollow_tube(ex_x, ty_h, 294.0, 20.0, 15.0, 16.0, 14, MAT_METAL, ry=-90.0)
        # Side intake louver screens
        for vx in (-410.0, -240.0, -60.0):
            m.add_box(vx, ty_h + sy * 84.0, 218.0, 98.0, 6.0, 48.0, MAT_METAL)

        # Rotating bow-thruster vectoring nozzle (signature LCAC swivel duct at X=+480)
        m.add_cyl(480.0, ty_h, 184.0, 44.0, 42.0, 38.0, 16, MAT_HULL)
        m.add_hollow_tube(505.0, ty_h, 214.0, 28.0, 21.0, 56.0, 14, MAT_METAL, rz=sy * -24.0, through_bore=True)

    # Port auxiliary crew/engineering cabin matching portside silhouette
    m.add_frustum(260.0, 334.0, 166.0, 185.0, 148.0, 160.0, 130.0, 74.0, MAT_HULL)
    m.add_box(348.0, 334.0, 214.0, 8.0, 96.0, 20.0, MAT_OPTIC)

    # 5. Twin Massive Circular Shrouded Rear Ducted-Fan Propulsion Shrouds + Multi-Blade Fans & Dual Rudder Vanes
    #    Positioned at X = -645 cm, Y = +-248 cm, center Z = 256 cm (shroud R_outer = 148 cm -> Z: 108..404 cm)
    for sy in (-1.0, 1.0):
        fy = sy * 248.0
        fx, fz = -645.0, 256.0
        # Pylon pedestal supporting shroud
        m.add_box(fx, fy, 142.0, 140.0, 96.0, 64.0, MAT_HULL)
        # Massive circular shrouded propulsion ring (open through-bore!)
        m.add_hollow_tube(fx, fy, fz, 148.0, 124.0, 136.0, 32, MAT_HULL, through_bore=True, smooth=True)
        # Rounded aerodynamic front intake lip ring (metal collar)
        m.add_hollow_tube(fx + 70.0, fy, fz, 142.0, 124.0, 16.0, 32, MAT_METAL, through_bore=True, smooth=True)
        # Central gearbox nacelle hub + nose cone + 4 radial stator struts
        m.add_cyl_x(fx - 54.0, fx + 58.0, fy, fz, 26.0, 24.0, 16, MAT_METAL)
        m.add_cyl_x(fx + 58.0, fx + 88.0, fy, fz, 24.0,  5.0, 16, MAT_HULL)
        for si in range(4):
            sa = (2.0 * math.pi * si) / 4.0 + math.pi * 0.25
            m.add_strut((fx - 22.0, fy, fz), (fx - 22.0, fy + math.cos(sa) * 124.0, fz + math.sin(sa) * 124.0), 4.5, 4.0, 6, MAT_METAL)
        # 6 variable-pitch ducted fan blades inside shroud
        for bi in range(6):
            ba = (2.0 * math.pi * bi) / 6.0
            ca, sa = math.cos(ba), math.sin(ba)
            # Clean radial airfoil blade using loft along radius
            r_in, r_out = 24.0, 118.0
            m.add_loft_pts([
                [(fx + 28.0, fy + ca * r_in - sa * 8.0, fz + sa * r_in + ca * 8.0),
                 (fx +  8.0, fy + ca * r_in + sa * 8.0, fz + sa * r_in - ca * 8.0),
                 (fx +  5.0, fy + ca * r_in + sa * 8.0, fz + sa * r_in - ca * 8.0),
                 (fx + 25.0, fy + ca * r_in - sa * 8.0, fz + sa * r_in + ca * 8.0)],
                [(fx + 26.0, fy + ca * r_out - sa * 12.0, fz + sa * r_out + ca * 12.0),
                 (fx + 10.0, fy + ca * r_out + sa * 12.0, fz + sa * r_out - ca * 12.0),
                 (fx +  7.0, fy + ca * r_out + sa * 12.0, fz + sa * r_out - ca * 12.0),
                 (fx + 23.0, fy + ca * r_out - sa * 12.0, fz + sa * r_out + ca * 12.0)],
            ], MAT_METAL)

        # Dual Rudder Vanes behind each ducted fan shroud + top/bottom yoke arms
        for dy_r in (-48.0, 48.0):
            m.add_box(fx - 105.0, fy + dy_r, fz, 64.0, 9.0, 212.0, MAT_HULL, rz=sy * 12.0)
            m.add_cyl(fx - 82.0, fy + dy_r, fz, 4.5, 4.5, 224.0, 8, MAT_METAL)
        m.add_box(fx - 92.0, fy, fz + 114.0, 44.0, 124.0, 8.0, MAT_METAL)
        m.add_box(fx - 92.0, fy, fz - 114.0, 44.0, 124.0, 8.0, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_LandingCraft_HD", mats)


# ==============================================================================
# UNIT 3: SM_WW3_Unit_EW_Vehicle_HD (~7.6m long X, ~2.8m wide Y, ~3.4m tall)
# ==============================================================================
def build_ew_vehicle_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern 8x8 Armored Electronic Warfare & Counter-Drone Jammer Vehicle (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TIRE, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_EW_Armor",       (0.26, 0.30, 0.24, 1.0), 0.18, 0.56, 0.42),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.055, 1.0), 0.04, 0.85, 0.25),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",    (0.05, 0.22, 0.32, 1.0), 0.22, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Sloped 8x8 Armored Wheeled Chassis (X: -365 .. +365 cm, bullbar to +385 cm -> 7.60m total!)
    #    Width across tires Y: +-140 cm (2.80m total!)
    hull_profile = [
        (-365.0,  72.0), (-365.0, 198.0), (140.0, 198.0), (265.0, 168.0),
        ( 368.0, 128.0), ( 368.0,  94.0), (315.0,  58.0), (-320.0,  58.0),
    ]
    m.add_extrude_xz(hull_profile, 0.0, 196.0, MAT_ARMOR)

    # Angled upper side hull sponsons above wheel wells (Y flaring to +-130 cm)
    for sy in (-1.0, 1.0):
        m.add_frustum(-45.0, sy * 108.0, 134.0, 580.0, 44.0, 560.0, 26.0, 62.0, MAT_ARMOR)
        # Side armor applique composite plates + bolt strips
        for px_a in (-240.0, -105.0, 35.0, 175.0):
            m.add_box(px_a, sy * 131.0, 152.0, 116.0, 8.0, 34.0, MAT_ARMOR, rx=sy * -12.0)
            m.add_box(px_a, sy * 135.0, 152.0, 102.0, 3.0, 22.0, MAT_METAL, rx=sy * -12.0)
        # Wheel-arch mudguard fenders over 4 axles
        for ax_f in (-238.0, -82.0, 82.0, 238.0):
            m.add_box(ax_f, sy * 116.0, 118.0, 96.0, 44.0, 6.0, MAT_ARMOR)
        # External EW auxiliary power unit (APU) generator housing with cooling louvers (port/stbd mid-aft)
        m.add_box(-255.0, sy * 134.0, 168.0, 124.0, 16.0, 38.0, MAT_METAL)
        for gi in range(5):
            m.add_box(-298.0 + gi * 21.0, sy * 143.0, 168.0, 10.0, 4.0, 26.0, MAT_ARMOR)
        # Smoke grenade launcher pod on forward flank
        m.add_smoke_pod(210.0, sy * 124.0, 168.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=18.0)

    # Angled Glacis Driver Visor (Front-Left Y=+48) + Engine Louver Deck (Front-Right Y=-48)
    m.add_frustum(220.0, 50.0, 178.0, 114.0, 74.0, 90.0, 64.0, 28.0, MAT_ARMOR)
    for pa in (-26.0, 0.0, 26.0):
        pr = math.radians(pa)
        m.add_box(264.0 + math.cos(pr) * 4.0, 50.0 + math.sin(pr) * 20.0, 198.0, 8.0, 16.0, 12.0, MAT_OPTIC, rz=pa)
    m.add_cyl(205.0, 50.0, 208.0, 24.0, 22.0, 6.0, 12, MAT_ARMOR)  # Driver hatch

    # Powerpack intake louver deck (front-right) + side armored exhaust manifold
    m.add_box(230.0, -48.0, 178.0, 138.0, 70.0, 8.0, MAT_METAL, ry=13.0)
    for li in range(6):
        m.add_box(176.0 + li * 21.0, -48.0, 182.0 + (5 - li) * 4.5, 11.0, 60.0, 5.0, MAT_ARMOR, ry=13.0)
    m.add_box(155.0, -104.0, 168.0, 132.0, 10.0, 16.0, MAT_METAL)

    # Front Heavy Bullbar, Recovery Winch, Wire-Cutter & Brush-Guarded Headlights (+X up to +388 cm)
    m.add_box(376.0, 0.0, 102.0, 24.0, 166.0, 22.0, MAT_METAL)       # Heavy front bumper bar
    m.add_box(384.0, 0.0, 126.0, 10.0, 152.0,  8.0, MAT_METAL)       # Upper bullbar crossbeam
    m.add_cyl_y(376.0, -24.0, 24.0, 96.0, 12.0, 12.0, 12, MAT_METAL) # Recovery winch drum
    for sy in (-1.0, 1.0):
        m.add_box(378.0, sy * 62.0, 116.0, 14.0, 10.0, 32.0, MAT_METAL)   # Bullbar uprights
        m.add_box(364.0, sy * 88.0, 136.0, 22.0, 24.0, 16.0, MAT_METAL)   # Headlight cage
        m.add_box(374.0, sy * 88.0, 136.0, 5.0, 18.0, 11.0, MAT_OPTIC)    # Headlight lens
    m.add_box(336.0, 0.0, 152.0, 28.0, 6.0, 30.0, MAT_METAL, ry=-24.0)    # Wire-cutter blade

    # Rear Armored Ramp Door, Twin Jerrycans & Spare/Stowage Rack (-X = -372 cm)
    m.add_box(-368.0, 0.0, 136.0, 12.0, 124.0, 98.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(-368.0, sy * 82.0, 138.0, 16.0, 28.0, 36.0, MAT_ARMOR)  # Rear stowage boxes
        m.add_box(-372.0, sy * 102.0, 158.0, 6.0, 18.0, 10.0, MAT_OPTIC)  # Taillight

    # 2. 8 Large Heavy Knobby Off-Road Tires Grounded Cleanly at z_min = 0.0
    #    Axles X = -238, -82, +82, +238 cm | Track Y = +-118 cm, width 42 cm -> outer Y = +-139..140 cm (2.80m!)
    #    Wheel radius = 53.0 cm, cz = 53.6 cm -> z_min = 0.0 cm!
    axle_xs = [-238.0, -82.0, 82.0, 238.0]
    for ax_x in axle_xs:
        m.add_cyl_y(ax_x, -112.0, 112.0, 54.0, 8.0, 8.0, 10, MAT_METAL)  # Solid differential axle beam
        for sy in (-1.0, 1.0):
            wy = sy * 118.0
            m.add_wheel(ax_x, wy, 53.6, 53.0, 42.0, sy, MAT_TIRE, MAT_METAL, segs=22, lugs=14, mat_hub=MAT_ARMOR)
            # Suspension coil-over strut & upper control arm
            m.add_strut((ax_x, sy * 82.0, 104.0), (ax_x, sy * 106.0, 58.0), 4.2, 3.8, 8, MAT_METAL)

    # 3. Roof Tactical EW Suite: Raised Mast, Twin Parabolic Dishes, Octagonal Phased-Array Panel, 4 Whip Antennas & RWS
    #    Roof deck at Z = 198 cm, mast + dishes reach Z = 340.0 cm (3.40m!)
    # Compact armored self-defense RWS pod on forward roof (X=+96, Y=-42)
    m.add_crows_rws(96.0, -42.0, 198.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=92.0)

    # Commander armored cupola & roof EW equipment HVAC cooling pods
    m.add_cyl(82.0, 48.0, 206.0, 26.0, 24.0, 14.0, 14, MAT_ARMOR)
    m.add_box(102.0, 48.0, 212.0, 8.0, 18.0, 10.0, MAT_OPTIC)
    m.add_box(-245.0, 0.0, 212.0, 112.0, 138.0, 26.0, MAT_ARMOR)  # Rear roof EW electronics cooling box
    for sy in (-1.0, 1.0):
        m.add_box(-245.0, sy * 71.0, 212.0, 94.0, 5.0, 18.0, MAT_METAL)

    # Raised Hydraulic Telescoping EW Mast (X = -88, Y = 0, Z: 198 -> 304 cm)
    mx_ew = -88.0
    m.add_cyl(mx_ew, 0.0, 208.0, 28.0, 26.0, 20.0, 16, MAT_ARMOR)       # Armored mast turret base
    m.add_cyl(mx_ew, 0.0, 238.0, 14.0, 13.0, 56.0, 14, MAT_METAL)       # Lower hydraulic stage
    m.add_cyl(mx_ew, 0.0, 276.0, 10.0,  9.5, 48.0, 14, MAT_METAL)       # Upper telescoping stage
    m.add_box(mx_ew, 0.0, 302.0, 30.0, 126.0, 12.0, MAT_METAL)          # Rotary EW cross-arm yoke

    # Twin Directional Parabolic Jamming Dishes flanking the mast yoke (Y = +-56, Z = 312, top ~340 cm!)
    for sy in (-1.0, 1.0):
        m.add_parabolic_dish(
            mx_ew + 6.0, sy * 56.0, 312.0, radius=28.0, depth=14.0,
            segs=18, rings=4, mat_dish=MAT_ARMOR, mat_metal=MAT_METAL, ry=-18.0, rz=sy * -10.0,
        )

    # Octagonal Phased-Array Counter-UAS Radar Panel mounted centrally atop mast head (Z = 318 -> 340 cm!)
    oct_r = 22.0
    oct_pts_yz = [(math.cos(2.0 * math.pi * (i + 0.5) / 8.0) * oct_r, math.sin(2.0 * math.pi * (i + 0.5) / 8.0) * oct_r) for i in range(8)]
    # Build octagonal radar bezel & face oriented forward-upward (ry=-22 deg)
    oct_rings = [
        [(-8.0, py, pz) for py, pz in oct_pts_yz],
        [( 0.0, py, pz) for py, pz in oct_pts_yz],
    ]
    oct_vs_b = [m.bm.verts.new(p) for p in oct_rings[0]]
    oct_vs_f = [m.bm.verts.new(p) for p in oct_rings[1]]
    f_back = m.bm.faces.new(list(reversed(oct_vs_b)))
    f_back.material_index = MAT_METAL
    f_front = m.bm.faces.new(oct_vs_f)
    f_front.material_index = MAT_OPTIC  # High-tech phased-array antenna face!
    for i in range(8):
        j = (i + 1) % 8
        fe = m.bm.faces.new((oct_vs_b[i], oct_vs_b[j], oct_vs_f[j], oct_vs_f[i]))
        fe.material_index = MAT_METAL
    m.bmesh.ops.transform(m.bm, matrix=m._xform(mx_ew + 14.0, 0.0, 318.0, ry=-20.0), verts=oct_vs_b + oct_vs_f)
    m.add_cyl(mx_ew, 0.0, 310.0, 8.0, 8.0, 14.0, 10, MAT_METAL)

    # 4 Angled Omnidirectional Jamming Whip Antennas at roof corners (reaching Z ~ 334 cm)
    whip_locs = [
        ( 155.0,  98.0, 198.0,  14.0),
        ( 155.0, -98.0, 198.0, -14.0),
        (-320.0,  96.0, 198.0,  16.0),
        (-320.0, -96.0, 198.0, -16.0),
    ]
    for wx_a, wy_a, wz_a, lean_y in whip_locs:
        m.add_cyl(wx_a, wy_a, wz_a + 10.0, 6.0, 5.0, 20.0, 10, MAT_METAL)
        m.add_cyl(wx_a, wy_a, wz_a + 26.0, 4.2, 3.8, 16.0, 10, MAT_ARMOR)  # Thick helical EW coil base
        m.add_strut((wx_a, wy_a, wz_a + 32.0), (wx_a - 14.0, wy_a + lean_y, 336.0), 1.8, 0.7, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_EW_Vehicle_HD", mats)


# ==============================================================================
# UNIT 4: SM_WW3_Unit_SuperTank_HD (~10.6m w/ gun, ~8.2m hull, ~4.2m wide, ~2.8m tall)
# ==============================================================================
def build_super_tank_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Tier-3 Heavy Breakthrough Super-Tank — AbramsX / Armata / Challenger-3 Dreadnought (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TRACK, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_SuperTank_Armor", (0.24, 0.26, 0.22, 1.0), 0.24, 0.52, 0.45),
        ("Mat_Track_Rubber",    (0.05, 0.05, 0.05, 1.0), 0.05, 0.84, 0.25),
        ("Mat_Metal_Gunmetal",  (0.13, 0.14, 0.16, 1.0), 0.88, 0.36, 0.65),
        ("Mat_Optic_Glass",     (0.05, 0.24, 0.34, 1.0), 0.22, 0.07, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Extra-Wide Heavy Composite Chassis: 8.20m hull (X: -410 .. +410 cm), width Y: +-210 cm (4.20m)
    hull_profile = [
        (-410.0,  58.0), (-410.0, 138.0), (-155.0, 148.0), (165.0, 144.0),
        ( 392.0, 102.0), ( 410.0,  72.0), ( 362.0,  34.0), (-368.0,  34.0),
    ]
    m.add_extrude_xz(hull_profile, 0.0, 260.0, MAT_ARMOR)

    # Upper glacis ERA brick rows + 3 crew capsule hatches & periscopes (Armata/AbramsX style)
    m.add_box(282.0, 0.0, 126.0, 212.0, 240.0, 12.0, MAT_ARMOR, ry=10.5)
    for row_x in (325.0, 368.0):
        for col_y in (-82.0, -28.0, 28.0, 82.0):
            m.add_box(row_x, col_y, 124.0 if row_x < 350.0 else 115.0, 34.0, 44.0, 10.0, MAT_ARMOR, ry=10.5)
    for hy_c in (-66.0, 0.0, 66.0):
        m.add_cyl(218.0, hy_c, 142.0, 22.0, 20.0, 6.0, 12, MAT_ARMOR)
        m.add_box(242.0, hy_c, 144.0, 8.0, 14.0, 7.0, MAT_OPTIC)

    # Front mudguards, brush-guarded headlights & heavy tow clevises
    for sy in (-1.0, 1.0):
        m.add_box(382.0, sy * 164.0, 96.0, 64.0, 78.0, 10.0, MAT_ARMOR, ry=18.0)
        m.add_box(398.0, sy * 160.0, 112.0, 22.0, 28.0, 18.0, MAT_METAL)
        m.add_box(410.0, sy * 160.0, 112.0, 5.0, 18.0, 12.0, MAT_OPTIC)
        m.add_box(-402.0, sy * 164.0, 108.0, 38.0, 74.0, 8.0, MAT_ARMOR, ry=-24.0)

    # Reinforced Angled Mine-Clearing Front Dozer Ram Blade (X: +385 .. +456 cm, Y: +-196 cm, Z: 16 .. 86 cm)
    for sy in (-1.0, 1.0):
        # Twin V-angled heavy plow wings meeting at center nose X=+456
        m.add_box(432.0, sy * 98.0, 52.0, 16.0, 196.0, 64.0, MAT_ARMOR, ry=-18.0, rz=sy * 12.0)
        m.add_box(436.0, sy * 98.0, 20.0, 18.0, 198.0, 12.0, MAT_METAL, ry=-18.0, rz=sy * 12.0)
        # Hardened mine-clearing scarifier teeth along bottom edge
        for ti in range(4):
            ty_t = sy * (26.0 + ti * 46.0)
            m.add_box(452.0 - ti * 9.0, ty_t, 14.0, 24.0, 10.0, 10.0, MAT_METAL, ry=12.0)
        # Hydraulic push arms & lift pistons connecting dozer blade back to lower hull
        m.add_beam((362.0, sy * 94.0, 42.0), (424.0, sy * 98.0, 36.0), 14.0, 14.0, MAT_METAL)
        m.add_strut((384.0, sy * 72.0, 78.0), (428.0, sy * 72.0, 58.0), 5.5, 4.8, 8, MAT_METAL)
    m.add_box(450.0, 0.0, 48.0, 20.0, 26.0, 68.0, MAT_METAL, ry=-18.0)  # Center plow wedge spine

    # Rear Armored Turbine Deck with Dual Exhaust Stacks (-X = -410 cm)
    m.add_box(-275.0, 0.0, 148.0, 232.0, 236.0, 8.0, MAT_ARMOR)
    for lx_i in range(8):
        lx = -376.0 + lx_i * 28.0
        m.add_box(lx, 0.0, 153.0, 16.0, 206.0, 5.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        # Dual armored rear turbine exhaust stacks
        m.add_box(-392.0, sy * 84.0, 118.0, 36.0, 58.0, 48.0, MAT_ARMOR)
        m.add_cyl_x(-416.0, -378.0, sy * 84.0, 122.0, 18.0, 18.0, 12, MAT_METAL)
        m.add_hollow_tube(-412.0, sy * 84.0, 122.0, 17.0, 12.0, 18.0, 12, MAT_METAL, rz=180.0)
    m.add_box(-410.0, 0.0, 86.0, 10.0, 112.0, 44.0, MAT_METAL)  # Center rear radiator grille

    # 2. Running Gear: 8 Pairs of Dual Roadwheels + Extra-Wide Armored Tracks + Heavy Side ERA Skirts (Y = +-210 cm)
    road_xs = [-294.0, -210.0, -126.0, -42.0, 42.0, 126.0, 210.0, 294.0]
    wheel_r = 32.0
    wheel_z = 36.5  # Track pad thickness = 9.0 -> z_min = 0.0 cm!
    for sy in (-1.0, 1.0):
        ty = sy * 164.0
        for rx_w in road_xs:
            m.add_wheel(rx_w, ty, wheel_z, wheel_r, 60.0, sy, MAT_TRACK, MAT_METAL, segs=18, lugs=10, mat_hub=MAT_ARMOR)
        m.add_wheel(-364.0, ty, 74.0, 33.0, 54.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=12)  # Drive sprocket
        m.add_wheel( 364.0, ty, 74.0, 31.0, 54.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=8)   # Front idler
        for rr_x in (-235.0, -78.0, 78.0, 235.0):
            m.add_cyl(rr_x, ty, 106.0, 10.0, 10.0, 48.0, 10, MAT_METAL, rx=90.0)

        track_pts = [
            (-302.0, 4.5), (302.0, 4.5),
            (364.0, 38.0), (396.0, 74.0), (364.0, 108.0),
            (200.0, 114.0), (0.0, 114.0), (-200.0, 114.0),
            (-364.0, 108.0), (-398.0, 74.0), (-364.0, 38.0),
        ]
        m.add_track_loop(ty, 64.0, track_pts, MAT_TRACK, pad_thickness=9.0, pitch_cm=22.0)

        # Heavy ballistic side skirts + 12 thick modular ERA armor bricks (outer Y = +-210 cm = 4.20m!)
        m.add_box(0.0, sy * 198.0, 84.0, 772.0, 12.0, 64.0, MAT_ARMOR)
        for e_i in range(12):
            ex_b = -342.0 + e_i * 62.0
            m.add_box(ex_b, sy * 206.0, 82.0, 56.0, 8.0, 52.0, MAT_ARMOR)
            m.add_box(ex_b, sy * 209.5, 82.0, 46.0, 2.0, 38.0, MAT_METAL)

    # 3. Imposing Low-Profile Angular Heavy Turret + Thick ERA Cheeks + 4 Corner Trophy APS + 140mm Rail-Shrouded Gun
    tx = -12.0
    m.add_cyl(tx, 0.0, 146.0, 128.0, 128.0, 10.0, 24, MAT_METAL)  # Turret race ring
    turret_pts = [
        (tx - 125.0, -158.0), (tx + 82.0, -166.0), (tx + 194.0, -108.0),
        (tx + 194.0,  108.0), (tx + 82.0,  166.0), (tx - 125.0,  158.0),
    ]
    m.add_polygon_prism(turret_pts, 150.0, 212.0, MAT_ARMOR)
    m.add_frustum(tx + 12.0, 0.0, 210.0, 286.0, 294.0, 232.0, 246.0, 16.0, MAT_ARMOR)

    # Thick modular ERA cheek wedges flanking the 140mm mantlet
    for sy in (-1.0, 1.0):
        m.add_frustum(tx + 140.0, sy * 92.0, 150.0, 138.0, 104.0, 82.0, 88.0, 62.0, MAT_ARMOR, rz=sy * -22.0)
        for ei in range(3):
            m.add_box(tx + 158.0 - ei * 18.0, sy * (64.0 + ei * 30.0), 182.0, 16.0, 34.0, 44.0, MAT_ARMOR, ry=-18.0, rz=sy * -22.0)

    # 4 Corner Trophy Active Protection System (APS) Flat-Panel Radar Arrays + Launcher Pods
    aps_corners = [
        (tx + 114.0,  156.0,  34.0),
        (tx + 114.0, -156.0, -34.0),
        (tx - 118.0,  154.0, 146.0),
        (tx - 118.0, -154.0, -146.0),
    ]
    for ax_c, ay_c, arz in aps_corners:
        ar = math.radians(arz)
        m.add_box(ax_c, ay_c, 186.0, 12.0, 34.0, 26.0, MAT_METAL, rz=arz)
        m.add_box(ax_c + math.cos(ar) * 5.0, ay_c + math.sin(ar) * 5.0, 186.0, 4.0, 26.0, 18.0, MAT_OPTIC, rz=arz)
        # Dual-tube trainable Trophy countermeasure interceptor pod on roof edge above radar
        m.add_box(ax_c, ay_c * 0.90, 218.0, 28.0, 26.0, 18.0, MAT_ARMOR, rz=arz)
        for dz_t in (-4.0, 5.0):
            m.add_cyl(ax_c + math.cos(ar) * 14.0, ay_c * 0.90 + math.sin(ar) * 14.0, 218.0 + dz_t,
                      3.6, 3.6, 22.0, 8, MAT_METAL, ry=76.0, rz=arz)

    # Rear Powerpack / Autoloader Bustle + Blowout Panels + Stowage Cage
    m.add_box(tx - 208.0, 0.0, 184.0, 168.0, 276.0, 62.0, MAT_ARMOR)
    for sy in (-1.0, 1.0):
        m.add_box(tx - 204.0, sy * 70.0, 216.0, 140.0, 114.0, 7.0, MAT_METAL)  # Blowout panels
    m.add_box(tx - 306.0, 0.0, 178.0, 34.0, 246.0, 40.0, MAT_METAL)  # Bustle stowage cage
    m.add_crate(tx - 306.0, -64.0, 164.0, 26.0, 64.0, 30.0, MAT_ARMOR, MAT_METAL)
    m.add_crate(tx - 306.0,  64.0, 164.0, 26.0, 64.0, 30.0, MAT_ARMOR, MAT_METAL)

    # Massive Rail-Shrouded 140mm Main Gun with Heavy Slotted Muzzle Brake (extending to X = +650 cm -> 10.60m!)
    gx, gz = tx + 182.0, 184.0  # gx = +170 cm
    m.add_box(gx, 0.0, gz, 62.0, 76.0, 48.0, MAT_ARMOR)  # Heavy mantlet block
    # Angular faceted composite rail-shroud sleeve covering proximal barrel (X: +192 .. +418)
    m.add_frustum(gx + 132.0, 0.0, gz - 19.0, 226.0, 44.0, 218.0, 36.0, 38.0, MAT_ARMOR)
    m.add_box(gx + 132.0, 0.0, gz + 20.0, 214.0, 20.0, 6.0, MAT_METAL)  # Top rail cooling rib
    # Heavy 140mm bore evacuator + forward barrel tube
    m.add_cyl_x(gx + 240.0, gx + 312.0, 0.0, gz, 18.5, 18.0, 18, MAT_ARMOR)  # Bore evacuator
    m.add_cyl_x(gx + 312.0, gx + 432.0, 0.0, gz, 12.2, 11.4, 18, MAT_ARMOR)  # Forward barrel tube
    # Heavy slotted multi-baffle muzzle brake (X: +602 .. +650 cm!)
    m.add_cyl_x(gx + 432.0, gx + 448.0, 0.0, gz, 14.5, 14.5, 16, MAT_METAL)  # Brake collar
    m.add_box(gx + 462.0, 0.0, gz, 34.0, 40.0, 30.0, MAT_METAL)              # Brake housing
    for bx_b in (gx + 452.0, gx + 470.0):
        for sy in (-1.0, 1.0):
            m.add_box(bx_b, sy * 22.0, gz, 8.0, 16.0, 32.0, MAT_METAL, rz=sy * -20.0)
    m.add_hollow_tube(gx + 470.0, 0.0, gz, 13.5, 8.2, 20.0, 16, MAT_METAL)   # Real 140mm hollow muzzle bore!
    m.add_box(gx + 466.0, 0.0, gz + 18.0, 10.0, 5.0, 8.0, MAT_METAL)         # Muzzle reference sensor

    # Coaxial 20mm/30mm Autocannon flanking mantlet
    m.add_box(gx + 22.0, -40.0, gz - 2.0, 52.0, 14.0, 16.0, MAT_METAL)
    m.add_cyl_x(gx + 46.0, gx + 128.0, -40.0, gz - 2.0, 3.6, 3.2, 10, MAT_METAL)

    # Roof CROWS Missile/MG Remote Station (Z up to 280.0 cm = 2.80m!), CITV & Gunner Sights, Smoke Pods
    m.add_box(tx + 104.0, -76.0, 224.0, 48.0, 40.0, 24.0, MAT_ARMOR)  # Gunner primary thermal sight
    m.add_box(tx + 128.0, -76.0, 224.0,  6.0, 30.0, 16.0, MAT_OPTIC)
    m.add_cyl(tx + 62.0, 76.0, 224.0, 20.0, 19.0, 26.0, 14, MAT_ARMOR)  # Commander panoramic CITV
    m.add_box(tx + 76.0, 76.0, 230.0, 12.0, 24.0, 14.0, MAT_OPTIC)
    m.add_cyl(tx - 16.0, 68.0, 222.0, 32.0, 30.0, 8.0, 14, MAT_ARMOR)   # Crew hatch
    m.add_cyl(tx - 16.0, -62.0, 222.0, 36.0, 34.0, 12.0, 14, MAT_ARMOR)
    m.add_crows_rws(tx - 16.0, -62.0, 224.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=116.0, with_atgm_pod=True)

    for sy in (-1.0, 1.0):
        m.add_smoke_pod(tx + 82.0, sy * 150.0, 194.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=20.0)
        m.add_cyl(tx - 246.0, sy * 114.0, 220.0, 4.5, 3.8, 14.0, 8, MAT_METAL)
        m.add_strut((tx - 246.0, sy * 114.0, 226.0), (tx - 256.0, sy * 116.0, 280.0), 1.6, 0.6, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_SuperTank_HD", mats)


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

    specs: List[Tuple[str, Callable, List[str], float]] = [
        (
            "SM_WW3_Unit_Airlift_HD",
            lambda: build_airlift_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Airlift_Body", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_LandingCraft_HD",
            lambda: build_landing_craft_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Hover_Hull", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_EW_Vehicle_HD",
            lambda: build_ew_vehicle_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_EW_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_SuperTank_HD",
            lambda: build_super_tank_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_SuperTank_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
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
            expected_z_min=exp_z_min, min_tris=3501,
        )
        results.append(info)
        print(
            f"  [OK] {stem}.glb | {info['bytes']:,d} B | {info['verts']:,d}v / {info['tris']:,d} tris | "
            f"dims={info['dims_m']}m | z_min={info['z_min_m']}m | uvs={info['uv_bounds']} | mats={info['materials']}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 4 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle8_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle8Units] Built & re-import verified {len(results)}/4 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
