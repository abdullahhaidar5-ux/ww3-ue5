#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 7 HD Heavy Artillery, Naval & Strategic Air Builder (Blender 5.3.1)
=========================================================================================
Builds and exports 4 hyper-realistic Modern Warfare / CoH3-grade, Smart-UV-mapped
PBR `.glb` meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle7_Units\\:

  1. SM_WW3_Unit_SPG_Howitzer_HD.glb (~7.4m hull, ~10.8m w/ 155mm gun, ~3.4m wide, ~3.2m tall, +X fwd, z_min=0.0)
     - Modern 155mm Self-Propelled Howitzer (M109A7 Paladin / PzH 2000 hybrid)
     - 4 Slots: Mat_SPG_Armor, Mat_Track_Rubber, Mat_Metal_Gunmetal, Mat_Optic_Glass

  2. SM_WW3_Unit_Submarine_HD.glb (~22.0m long, ~3.2m beam, ~4.6m tall, +X fwd, z_min=0.0)
     - Modern Virginia / Yasen-M Nuclear Attack / Missile Submarine
     - 3 Slots: Mat_Sub_Hull, Mat_Metal_Gunmetal, Mat_Optic_Glass

  3. SM_WW3_Unit_Carrier_HD.glb (~34.0m long, ~9.5m flight deck beam, ~7.4m tall, +X fwd, z_min=0.0)
     - Modern Gerald R. Ford Supercarrier with angled flight deck, island & 3 parked carrier jets
     - 4 Slots: Mat_Carrier_Deck, Mat_Carrier_Hull, Mat_Metal_Gunmetal, Mat_Optic_Glass

  4. SM_WW3_Unit_HeavyBomber_HD.glb (~16.5m wingspan Y, ~7.8m length X, ~2.2m tall, +X fwd, z_min=0.0)
     - Modern B-21 Raider / B-2 Spirit Stealth Flying-Wing Strategic Bomber
     - 3 Slots: Mat_Bomber_RAM, Mat_Metal_Gunmetal, Mat_Optic_Glass

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle7_heavy_units.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle7_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 7 HD Heavy Artillery, Naval & Strategic Air GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle7_Units GLBs.")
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
        caliber_len: float = 124.0,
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

    def add_ciws_mount(
        self, cx: float, cy: float, z_base: float,
        mat_hull: int, mat_metal: int, scale: float = 1.0,
    ) -> None:
        """Phalanx CIWS / SeaRAM close-in defense mount with radome & rotary cannon."""
        s = scale
        self.add_cyl(cx, cy, z_base + 12.0 * s, 36.0 * s, 32.0 * s, 24.0 * s, 14, mat_metal)
        self.add_cyl(cx, cy, z_base + 44.0 * s, 24.0 * s, 24.0 * s, 40.0 * s, 16, mat_hull)
        self.add_sphere(cx, cy, z_base + 64.0 * s, 24.0 * s, 14, 10, mat_hull)
        self.add_cyl_x(cx + 14.0 * s, cx + 82.0 * s, cy, z_base + 34.0 * s, 6.2 * s, 5.2 * s, 10, mat_metal)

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
# UNIT 1: SM_WW3_Unit_SPG_Howitzer_HD (~7.4m hull, ~10.8m w/ barrel, ~3.4m wide, ~3.2m tall)
# ==============================================================================
def build_spg_howitzer_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern 155mm Self-Propelled Howitzer — M109A7 Paladin / PzH 2000 hybrid (+X forward, Z=0)."""
    MAT_ARMOR, MAT_TRACK, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_SPG_Armor",      (0.42, 0.43, 0.31, 1.0), 0.18, 0.56, 0.42),
        ("Mat_Track_Rubber",   (0.05, 0.05, 0.05, 1.0), 0.05, 0.84, 0.25),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.88, 0.38, 0.65),
        ("Mat_Optic_Glass",    (0.06, 0.22, 0.32, 1.0), 0.20, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Heavy Tracked Hull Chassis: 7.40m hull (X: -370 .. +370 cm), Y: +-170 cm (3.40m wide)
    hull_profile = [
        (-370.0, 52.0), (-370.0, 142.0), (-150.0, 146.0), (140.0, 144.0),
        (348.0, 112.0), (370.0, 82.0),   (326.0, 34.0),   (-330.0, 34.0),
    ]
    m.add_extrude_xz(hull_profile, 0.0, 212.0, MAT_ARMOR)

    # Sloped front glacis applique plate + lower hull nose beak + front tow shackles
    m.add_box(254.0, 0.0, 132.0, 184.0, 198.0, 12.0, MAT_ARMOR, ry=11.0)
    m.add_box(348.0, 0.0, 58.0, 44.0, 198.0, 28.0, MAT_ARMOR, ry=-48.0)
    for sy in (-1.0, 1.0):
        m.add_box(352.0, sy * 134.0, 96.0, 54.0, 62.0, 10.0, MAT_ARMOR, ry=18.0)   # Front mudguards
        m.add_box(366.0, sy * 126.0, 112.0, 22.0, 24.0, 18.0, MAT_METAL)            # Brush guard
        m.add_box(378.0, sy * 126.0, 112.0, 5.0, 18.0, 12.0, MAT_OPTIC)             # Headlight lens
        m.add_box(360.0, sy * 72.0, 62.0, 24.0, 14.0, 14.0, MAT_METAL)              # Tow shackle
        m.add_box(-364.0, sy * 134.0, 106.0, 34.0, 58.0, 8.0, MAT_ARMOR, ry=-24.0)  # Rear mudguard

    # Armored driver cab (left-front) + 3 recessed periscopes + front-right powerpack cooling louvers
    m.add_frustum(220.0, 58.0, 138.0, 126.0, 84.0, 102.0, 74.0, 28.0, MAT_ARMOR)
    m.add_cyl(214.0, 58.0, 168.0, 26.0, 24.0, 6.0, 12, MAT_ARMOR)  # Driver hatch
    for pa in (-24.0, 0.0, 24.0):
        pr = math.radians(pa)
        m.add_box(252.0 + math.cos(pr) * 6.0, 58.0 + math.sin(pr) * 20.0, 164.0, 10.0, 12.0, 8.0, MAT_OPTIC, rz=pa)

    # Powerpack cooling intake grille deck (front-right, Y = -58) & side exhaust louver
    m.add_box(225.0, -56.0, 146.0, 152.0, 78.0, 6.0, MAT_METAL)
    for gi in range(6):
        m.add_box(164.0 + gi * 24.0, -56.0, 150.0, 12.0, 68.0, 4.0, MAT_ARMOR)
    m.add_box(240.0, -108.0, 122.0, 72.0, 6.0, 22.0, MAT_METAL)

    # Travel-lock A-frame mounted on front glacis (raised/stowed cradle lock supporting barrel neck!)
    for sy in (-1.0, 1.0):
        m.add_strut((294.0, sy * 48.0, 126.0), (274.0, sy * 16.0, 198.0), 5.2, 4.5, 8, MAT_METAL)
    m.add_box(274.0, 0.0, 200.0, 22.0, 42.0, 12.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(274.0, sy * 19.0, 208.0, 20.0, 6.0, 14.0, MAT_METAL, rx=sy * -16.0)

    # Twin hydraulic recoil spades mounted at rear hull (-X = -370..-400 cm)
    for sy in (-1.0, 1.0):
        sy_c = sy * 78.0
        m.add_box(-372.0, sy_c, 74.0, 16.0, 44.0, 42.0, MAT_METAL)  # Rear hull spade hinge bracket
        m.add_strut((-372.0, sy_c, 92.0), (-394.0, sy_c, 42.0), 5.0, 4.5, 8, MAT_METAL)  # Hydraulic piston
        m.add_box(-392.0, sy_c, 42.0, 18.0, 62.0, 56.0, MAT_ARMOR, ry=22.0)              # Heavy recoil spade blade
        m.add_box(-398.0, sy_c, 22.0, 12.0, 66.0, 14.0, MAT_METAL, ry=22.0)              # Ground-anchor teeth bar

    # 2. Running Gear: 7 pairs of dual roadwheels + sprocket + idler + return rollers + rubber-padded tracks + side skirts
    road_xs = [-246.0, -164.0, -82.0, 0.0, 82.0, 164.0, 246.0]
    wheel_r = 32.0
    wheel_z = 36.5  # Track pad thickness = 9.0 -> bottom of pad at 36.5 - 32.0 - 4.5 = 0.0 cm!
    for sy in (-1.0, 1.0):
        ty = sy * 134.0
        for rx_w in road_xs:
            m.add_wheel(rx_w, ty, wheel_z, wheel_r, 50.0, sy, MAT_TRACK, MAT_METAL, segs=18, lugs=10, mat_hub=MAT_ARMOR)
        m.add_wheel(322.0, ty, 74.0, 32.0, 46.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=12)   # Front drive sprocket
        m.add_wheel(-322.0, ty, 74.0, 30.0, 46.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=8)   # Rear idler
        for rr_x in (-196.0, -64.0, 64.0, 196.0):
            m.add_cyl(rr_x, ty, 104.0, 9.5, 9.5, 38.0, 10, MAT_METAL, rx=90.0)

        track_pts = [
            (-254.0, 4.5), (254.0, 4.5),
            (322.0, 38.0), (354.0, 74.0), (322.0, 108.0),
            (180.0, 112.0), (0.0, 112.0), (-180.0, 112.0),
            (-322.0, 108.0), (-354.0, 74.0), (-322.0, 38.0),
        ]
        m.add_track_loop(ty, 54.0, track_pts, MAT_TRACK, pad_thickness=9.0, pitch_cm=22.0)

        # Armored ballistic side skirts (Y = +-170 cm -> 3.40m total width!)
        m.add_box(0.0, sy * 165.0, 88.0, 686.0, 10.0, 56.0, MAT_ARMOR)
        for p_i in range(10):
            px_s = -292.0 + p_i * 65.0
            m.add_box(px_s, sy * 169.0, 88.0, 58.0, 3.0, 44.0, MAT_ARMOR)
            m.add_box(px_s, sy * 170.5, 106.0, 48.0, 2.0, 6.0, MAT_METAL)

    # 3. Large Rear-Set Boxy Armored Artillery Turret + Angled Bustle + Stowage Baskets + 155mm L/52 Barrel
    tx = -112.0
    m.add_cyl(tx, 0.0, 146.0, 116.0, 116.0, 10.0, 24, MAT_METAL)  # Turret race ring
    # Main boxy Paladin/PzH2000 casemate hull
    turret_pts = [
        (tx - 135.0, -148.0), (tx + 55.0, -148.0), (tx + 158.0, -112.0),
        (tx + 158.0, 112.0),  (tx + 55.0, 148.0),  (tx - 135.0, 148.0),
    ]
    m.add_polygon_prism(turret_pts, 150.0, 252.0, MAT_ARMOR)
    # Beveled upper turret roof cap
    m.add_frustum(tx + 6.0, 0.0, 250.0, 268.0, 282.0, 218.0, 232.0, 26.0, MAT_ARMOR)
    # Sloped front cheek armor wedges flanking the mantlet
    for sy in (-1.0, 1.0):
        m.add_frustum(tx + 130.0, sy * 86.0, 152.0, 96.0, 74.0, 64.0, 64.0, 98.0, MAT_ARMOR, rz=sy * -16.0)

    # Angled ammo-loading bustle extending aft (-X) + rear reload hatches
    m.add_frustum(tx - 196.0, 0.0, 174.0, 132.0, 274.0, 116.0, 252.0, 86.0, MAT_ARMOR)
    for sy in (-1.0, 1.0):
        m.add_box(tx - 262.0, sy * 58.0, 218.0, 8.0, 86.0, 62.0, MAT_METAL)  # Twin bustle ammo doors
    m.add_box(tx - 190.0, 0.0, 262.0, 88.0, 168.0, 6.0, MAT_METAL)          # Bustle roof blowout/reload hatch

    # Side & rear tubular stowage baskets + stowed ammo/gear crates
    for sy in (-1.0, 1.0):
        m.add_box(tx - 52.0, sy * 158.0, 198.0, 168.0, 20.0, 44.0, MAT_METAL)
        m.add_crate(tx - 52.0, sy * 158.0, 182.0, 140.0, 16.0, 32.0, MAT_ARMOR, MAT_METAL)
    m.add_box(tx - 274.0, 0.0, 198.0, 22.0, 228.0, 42.0, MAT_METAL)
    m.add_crate(tx - 274.0, -56.0, 184.0, 18.0, 84.0, 34.0, MAT_ARMOR, MAT_METAL)
    m.add_crate(tx - 274.0, 56.0, 184.0, 18.0, 84.0, 34.0, MAT_ARMOR, MAT_METAL)

    # Massive Long 52-Caliber 155mm Barrel Extending Forward (+X up to +664 cm -> 10.80m total length!)
    gx, gz = tx + 148.0, 216.0  # X = +36 cm
    m.add_box(gx, 0.0, gz, 64.0, 74.0, 58.0, MAT_ARMOR)  # Heavy mantlet block
    # Twin hydro-pneumatic recoil cradle & recuperator cylinders flanking barrel root
    m.add_box(gx + 52.0, 0.0, gz - 14.0, 108.0, 56.0, 24.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_cyl_x(gx + 10.0, gx + 146.0, sy * 20.0, gz + 16.0, 10.5, 10.0, 12, MAT_METAL)
        m.add_cyl_x(gx + 10.0, gx + 132.0, sy * 20.0, gz - 18.0, 9.5, 9.0, 12, MAT_METAL)
    # Stepped breech sleeve + long 155mm L/52 tube + prominent fume extractor bulge
    m.add_cyl_x(gx + 28.0, gx + 164.0, 0.0, gz, 15.5, 13.5, 18, MAT_ARMOR)    # Armored barrel jacket
    m.add_cyl_x(gx + 164.0, gx + 252.0, 0.0, gz, 12.2, 11.8, 18, MAT_ARMOR)
    m.add_cyl_x(gx + 252.0, gx + 336.0, 0.0, gz, 17.5, 17.2, 18, MAT_ARMOR)   # Fume extractor / bore evacuator
    m.add_cyl_x(gx + 336.0, gx + 572.0, 0.0, gz, 10.8, 9.8, 18, MAT_ARMOR)    # Main 52-caliber barrel tube
    # Heavy double-baffle slotted muzzle brake (X: +608 .. +664 cm!)
    m.add_cyl_x(gx + 572.0, gx + 588.0, 0.0, gz, 12.5, 12.5, 16, MAT_METAL)    # Brake collar
    m.add_box(gx + 608.0, 0.0, gz, 44.0, 36.0, 26.0, MAT_METAL)                # Brake main body
    for bx_b in (gx + 596.0, gx + 620.0):
        for sy in (-1.0, 1.0):
            m.add_box(bx_b, sy * 22.0, gz, 9.0, 18.0, 28.0, MAT_METAL, rz=sy * -22.0)  # Double-baffle wings
    m.add_hollow_tube(gx + 622.0, 0.0, gz, 12.5, 7.8, 20.0, 16, MAT_METAL)     # Real 155mm hollow muzzle bore!

    # Commander Cupola + Roof .50-Cal MG + Direct-Fire Optic + Twin Smoke Pods + Whip Antennas (Z_max=320 cm!)
    m.add_cyl(tx - 16.0, -56.0, 282.0, 34.0, 32.0, 14.0, 14, MAT_ARMOR)
    m.add_crows_rws(tx - 16.0, -56.0, 276.0, MAT_ARMOR, MAT_METAL, MAT_OPTIC, caliber_len=118.0)
    # Loader hatch + panoramic periscope + direct-fire gunner optic housing
    m.add_cyl(tx - 16.0, 56.0, 280.0, 30.0, 28.0, 8.0, 14, MAT_ARMOR)
    m.add_cyl(tx + 54.0, 58.0, 286.0, 16.0, 15.0, 20.0, 12, MAT_ARMOR)
    m.add_box(tx + 66.0, 58.0, 290.0, 10.0, 18.0, 12.0, MAT_OPTIC)
    m.add_box(tx + 82.0, -64.0, 286.0, 38.0, 32.0, 20.0, MAT_ARMOR)
    m.add_box(tx + 100.0, -64.0, 286.0, 5.0, 22.0, 14.0, MAT_OPTIC)
    # Twin 4-tube smoke pods + dual whip antennas reaching Z = 320.0 cm (3.20m!)
    for sy in (-1.0, 1.0):
        m.add_smoke_pod(tx + 84.0, sy * 134.0, 226.0, sy, MAT_METAL, MAT_ARMOR, tubes=4, rz_base=22.0)
        m.add_cyl(tx - 232.0, sy * 102.0, 266.0, 4.5, 3.8, 12.0, 8, MAT_METAL)
        m.add_strut((tx - 232.0, sy * 102.0, 270.0), (tx - 242.0, sy * 104.0, 320.0), 1.5, 0.5, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_SPG_Howitzer_HD", mats)


# ==============================================================================
# UNIT 2: SM_WW3_Unit_Submarine_HD (~22.0m long, ~3.2m beam, ~4.6m tall)
# ==============================================================================
def build_submarine_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Virginia / Yasen-M Nuclear Attack / Missile Submarine (+X forward, Z=0)."""
    MAT_HULL, MAT_METAL, MAT_OPTIC = 0, 1, 2
    mats = _create_materials(bpy, [
        ("Mat_Sub_Hull",       (0.09, 0.10, 0.11, 1.0), 0.15, 0.72, 0.35),
        ("Mat_Metal_Gunmetal", (0.18, 0.20, 0.22, 1.0), 0.88, 0.34, 0.65),
        ("Mat_Optic_Glass",    (0.06, 0.24, 0.34, 1.0), 0.25, 0.08, 0.95),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Multi-Segment Teardrop Anechoic Hull (X: -1010 .. +1100 cm, centerline Z = 140 cm, max radius = 138 cm)
    # 36-segment cross-section with subtle dorsal flat casing deck
    n_seg = 36
    def sub_ring(rx_y: float, rz_bot: float, rz_top: float, deck_half_w: float, z_c: float = 140.0):
        pts = []
        for i in range(n_seg):
            ang = (2.0 * math.pi * i) / n_seg
            py = math.sin(ang) * rx_y
            pz_raw = math.cos(ang)
            if pz_raw >= 0.0:
                pz = z_c + pz_raw * rz_top
                if abs(py) < deck_half_w and pz > z_c + rz_top * 0.86:
                    pz = z_c + rz_top * 0.88
            else:
                pz = z_c + pz_raw * rz_bot
            pts.append((py, pz))
        return pts

    hull_stations = [
        ( -990.0, sub_ring( 26.0,  26.0,  26.0,  10.0)),  # Stern shaft root before pump-jet
        ( -910.0, sub_ring( 48.0,  48.0,  47.0,  18.0)),
        ( -820.0, sub_ring( 76.0,  76.0,  74.0,  28.0)),  # Stern fin taper
        ( -680.0, sub_ring(108.0, 108.0, 106.0,  42.0)),  # Aft taper shoulder
        ( -520.0, sub_ring(128.0, 128.0, 126.0,  52.0)),
        ( -340.0, sub_ring(136.0, 136.0, 134.0,  58.0)),  # Full cylindrical hull
        ( -120.0, sub_ring(138.0, 138.0, 136.0,  62.0)),  # Midships VLS deck
        (  120.0, sub_ring(138.0, 138.0, 136.0,  62.0)),
        (  340.0, sub_ring(138.0, 138.0, 136.0,  62.0)),  # Sail root section
        (  560.0, sub_ring(136.0, 136.0, 134.0,  58.0)),  # Forward casing
        (  740.0, sub_ring(128.0, 128.0, 126.0,  48.0)),
        (  860.0, sub_ring(114.0, 114.0, 112.0,  34.0)),  # Bow shoulder
        (  960.0, sub_ring( 92.0,  92.0,  90.0,  18.0)),  # Sonar dome taper
        ( 1040.0, sub_ring( 62.0,  62.0,  62.0,   0.0)),  # Nose cone curvature
        ( 1085.0, sub_ring( 28.0,  28.0,  28.0,   0.0)),  # Bow tip dome
        ( 1100.0, sub_ring(  4.0,   4.0,   4.0,   0.0)),  # Bow apex (+1100 cm)
    ]
    m.add_loft_x(hull_stations, MAT_HULL, cap_start=True, cap_end=True, smooth=True)

    # Keel sonar skeg fairing grounding hull cleanly at Z = 0.0!
    m.add_frustum(60.0, 0.0, 0.0, 1460.0, 34.0, 1520.0, 46.0, 18.0, MAT_HULL)
    # Recessed bow torpedo tube shutters, mooring cleats & anechoic casing limber vents
    for sy in (-1.0, 1.0):
        for tz_off in (122.0, 152.0):
            m.add_box(845.0, sy * 116.0, tz_off, 52.0, 6.0, 14.0, MAT_METAL, rz=sy * 12.0)
        # Casing deck limber flood-slot strips & hull weld ribs along port/starboard shoulder
        for lx_i in range(22):
            lx = -610.0 + lx_i * 62.0
            m.add_box(lx, sy * 72.0, 250.0, 34.0, 8.0, 8.0, MAT_METAL)
            m.add_box(lx, sy * 108.0, 212.0, 6.0, 8.0, 16.0, MAT_METAL)
        # Retractable casing mooring bollards (fore & aft)
        for bx_m in (-560.0, -390.0, 680.0, 810.0):
            m.add_cyl(bx_m, sy * 34.0, 268.0, 5.0, 5.0, 10.0, 10, MAT_METAL)

    # 2. Dorsal Casing Deck + 2 Rows of 6 Recessed VLS Missile Launch Hatches (12 VLS Cells!)
    m.add_box(-30.0, 0.0, 260.0, 1180.0, 112.0, 12.0, MAT_HULL)
    for row_i in range(6):
        vx = -225.0 + row_i * 68.0
        for sy in (-1.0, 1.0):
            vy = sy * 28.0
            m.add_cyl(vx, vy, 267.0, 21.0, 19.5, 5.0, 18, MAT_METAL)  # Raised VLS coaming ring
            m.add_cyl(vx, vy, 269.0, 16.5, 16.5, 3.0, 18, MAT_HULL)   # Recessed VLS hatch lid
            m.add_box(vx + 18.0, vy, 268.5, 7.0, 12.0, 4.0, MAT_METAL)  # Hinge latch block
            m.add_box(vx - 16.0, vy, 270.0, 5.0, 8.0, 3.0, MAT_METAL)   # Locking latch
    # Forward & aft submarine rescue/escape trunk hatches
    for ex_h in (620.0, -490.0):
        m.add_cyl(ex_h, 0.0, 268.0, 24.0, 22.0, 8.0, 18, MAT_METAL)
        m.add_cyl(ex_h, 0.0, 273.0, 16.0, 16.0, 4.0, 18, MAT_HULL)

    # 3. Forward Retractable Bow Dive Planes (total span Y = +-160 cm = 3.20m beam!)
    for sy in (-1.0, 1.0):
        m.add_box(745.0, sy * 118.0, 168.0, 68.0, 24.0, 12.0, MAT_METAL)  # Retraction slot pocket
        bow_planes = [
            (782.0, 706.0, sy * 112.0, 168.0, 6.5),
            (772.0, 707.0, sy * 138.0, 168.0, 5.0),
            (764.0, 708.0, sy * 160.0, 168.0, 3.8),  # Tip at exact Y = +-160 cm!
        ]
        m.add_airfoil_wing(bow_planes, MAT_HULL)

    # 4. Cruciform Stern Stabilizer Fins + Rudder + Towed-Array Pod & Shrouded Pump-Jet Propulsor (-940 .. -1100 cm)
    # Dorsal vertical fin + rudder + cylindrical towed-array sonar pod atop dorsal fin tip
    dorsal_fin = [
        (-865.0, -985.0, 0.0, 185.0, 8.0),
        (-900.0, -996.0, 0.0, 232.0, 6.5),
        (-925.0, -1005.0, 0.0, 272.0, 5.0),
    ]
    m.add_airfoil_wing(dorsal_fin, MAT_HULL)
    m.add_cyl_x(-1025.0, -915.0, 0.0, 274.0, 7.5, 9.5, 14, MAT_METAL)  # Towed-array sonar pod
    # Ventral vertical fin (lower tip at Z = 6.0 cm above keel plane)
    ventral_fin = [
        (-865.0, -985.0, 0.0, 95.0, 8.0),
        (-925.0, -1005.0, 0.0, 10.0, 5.0),
    ]
    m.add_airfoil_wing(ventral_fin, MAT_HULL)
    # Port & starboard horizontal stern hydroplanes
    for sy in (-1.0, 1.0):
        stern_planes = [
            (-865.0, -985.0, sy *  38.0, 140.0, 8.0),
            (-925.0, -1005.0, sy * 142.0, 140.0, 4.5),
        ]
        m.add_airfoil_wing(stern_planes, MAT_HULL)
        m.add_box(-965.0, sy * 142.0, 140.0, 82.0, 8.0, 18.0, MAT_METAL)  # Fin tip fairing

    # Stern Shrouded Pump-Jet Propulsor (X = -1010 .. -1100 cm, Z = 140 cm)
    px_c = -1045.0
    m.add_hollow_tube(px_c, 0.0, 140.0, 58.0, 46.0, 74.0, 36, MAT_HULL, ry=180.0, smooth=True)
    m.add_cyl_x(-1010.0, -1100.0, 0.0, 140.0, 24.0, 4.0, 20, MAT_METAL)  # Central propulsor hub & tailcone
    for bi in range(9):
        ang = (2.0 * math.pi * bi) / 9.0
        by = math.cos(ang) * 32.0
        bz = 140.0 + math.sin(ang) * 32.0
        m.add_box(px_c - 6.0, by, bz, 26.0, 3.8, 26.0, MAT_METAL, rx=math.degrees(ang) + 28.0)
    for si in range(6):
        ang = math.radians(30.0 + si * 60.0)
        m.add_strut((-1018.0, math.cos(ang) * 20.0, 140.0 + math.sin(ang) * 20.0),
                    (-1018.0, math.cos(ang) * 48.0, 140.0 + math.sin(ang) * 48.0), 3.0, 3.0, 6, MAT_METAL)

    # 5. Streamlined Hydrofoil Conning Tower / Sail + Bridge Cockpit Recess + 4 Masts (Z up to 460 cm = 4.60m!)
    def sail_ring(x_f: float, x_r: float, half_w: float, z: float):
        chord = x_f - x_r
        return [
            (x_f,                0.0,              z),
            (x_f - chord * 0.08,  half_w * 0.48,   z),
            (x_f - chord * 0.20,  half_w * 0.84,   z),
            (x_f - chord * 0.38,  half_w,          z),
            (x_f - chord * 0.65,  half_w * 0.80,   z),
            (x_f - chord * 0.84,  half_w * 0.42,   z),
            (x_r,                0.0,              z),
            (x_f - chord * 0.84, -half_w * 0.42,   z),
            (x_f - chord * 0.65, -half_w * 0.80,   z),
            (x_f - chord * 0.38, -half_w,          z),
            (x_f - chord * 0.20, -half_w * 0.84,   z),
            (x_f - chord * 0.08, -half_w * 0.48,   z),
        ]

    sail_rings = [
        sail_ring(530.0, 220.0, 50.0, 256.0),  # Blended root fillet
        sail_ring(516.0, 234.0, 40.0, 274.0),
        sail_ring(508.0, 242.0, 37.0, 304.0),
        sail_ring(502.0, 248.0, 35.0, 344.0),
        sail_ring(494.0, 256.0, 34.0, 388.0),  # Sail top deck
    ]
    m.add_loft_pts(sail_rings, MAT_HULL, cap_start=True, cap_end=True, smooth=True)

    # Raised bridge cockpit recess near sail forward crown + navigation light glass strip
    m.add_box(456.0, 0.0, 387.0, 52.0, 42.0, 8.0, MAT_METAL)
    m.add_box(482.0, 0.0, 392.0, 12.0, 46.0, 8.0, MAT_HULL, ry=-22.0)  # Bridge spray shield
    m.add_box(488.0, 0.0, 384.0, 6.0, 34.0, 6.0, MAT_OPTIC)             # Bridge windshield / nav optic
    for sy in (-1.0, 1.0):
        m.add_box(456.0, sy * 35.0, 368.0, 10.0, 4.0, 6.0, MAT_OPTIC)   # Port/starboard running lights

    # 4 Deployed Sail Masts: Photonics, Comms (Z=460.0 cm), Snorkel & Navigation Radar Dish
    # 1) Photonics mast (X=412)
    m.add_cyl(412.0, 0.0, 418.0, 7.5, 6.5, 60.0, 12, MAT_METAL)
    m.add_box(414.0, 0.0, 448.0, 18.0, 16.0, 14.0, MAT_HULL)
    m.add_box(422.0, 0.0, 448.0, 5.0, 12.0, 9.0, MAT_OPTIC)
    # 2) Communications mast reaching exact Z = 460.0 cm (4.60m!)
    m.add_cyl(366.0, -10.0, 424.0, 4.2, 2.2, 72.0, 10, MAT_METAL)  # 424 + 36 = 460.0 cm!
    # 3) Snorkel induction mast (X=322)
    m.add_cyl(322.0, 8.0, 412.0, 9.0, 8.5, 48.0, 12, MAT_METAL)
    m.add_cyl(322.0, 8.0, 438.0, 11.5, 10.0, 8.0, 12, MAT_HULL)
    # 4) Snorkel radar dish / navigation radar mast (X=280)
    m.add_cyl(280.0, 0.0, 410.0, 6.0, 5.2, 44.0, 10, MAT_METAL)
    m.add_box(280.0, 0.0, 434.0, 14.0, 44.0, 9.0, MAT_METAL, rz=24.0)  # Rotating radar bar
    m.add_box(284.0, 0.0, 434.0, 6.0, 38.0, 6.0, MAT_OPTIC, rz=24.0)

    return m.finalize(bpy, "SM_WW3_Unit_Submarine_HD", mats)


# ==============================================================================
# UNIT 3: SM_WW3_Unit_Carrier_HD (~34.0m long, ~9.5m beam, ~7.4m tall)
# ==============================================================================
def build_carrier_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Gerald R. Ford Supercarrier (+X forward, Z=0)."""
    MAT_DECK, MAT_HULL, MAT_METAL, MAT_OPTIC = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_Carrier_Deck",   (0.11, 0.12, 0.13, 1.0), 0.08, 0.85, 0.30),
        ("Mat_Carrier_Hull",   (0.40, 0.43, 0.46, 1.0), 0.25, 0.50, 0.48),
        ("Mat_Metal_Gunmetal", (0.14, 0.15, 0.17, 1.0), 0.86, 0.36, 0.62),
        ("Mat_Optic_Glass",    (0.06, 0.18, 0.26, 1.0), 0.35, 0.08, 0.90),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Flared Warship Hull (X: -1680 .. +1700 = 33.8m hull, +20cm stern gallery = 34.0m; Z: 0 .. 282 cm)
    def carrier_hull_ring(y_wl: float, y_hangar: float, y_flare: float, z_hangar: float = 162.0, z_top: float = 282.0):
        return [
            (0.0,       0.0),
            (y_wl,      0.0),
            (y_hangar,  z_hangar),
            (y_flare,   z_top),
            (-y_flare,  z_top),
            (-y_hangar, z_hangar),
            (-y_wl,     0.0),
        ]

    hull_stations = [
        (-1680.0, carrier_hull_ring(165.0, 225.0, 275.0)),   # Transom stern
        (-1180.0, carrier_hull_ring(220.0, 265.0, 325.0)),   # Aft quarters
        ( -420.0, carrier_hull_ring(245.0, 285.0, 355.0)),   # Midships full hull
        (  380.0, carrier_hull_ring(230.0, 275.0, 345.0)),   # Forward midships
        (  980.0, carrier_hull_ring(142.0, 200.0, 285.0)),   # Flared bow waist
        ( 1420.0, carrier_hull_ring( 54.0, 108.0, 205.0)),   # Sharp flared bow shoulder
        ( 1700.0, carrier_hull_ring(  2.0,   4.0,  10.0)),   # Sharp bow stem (+1700 cm)
    ]
    m.add_loft_x(hull_stations, MAT_HULL, cap_start=True, cap_end=True, smooth=False)

    # Hangar bay side openings + bow anchor hawse pockets + stern transom gallery
    for sy in (-1.0, 1.0):
        for hx in (-950.0, -520.0, 180.0):
            m.add_box(hx, sy * 278.0, 198.0, 160.0, 18.0, 68.0, MAT_METAL)
        m.add_box(1380.0, sy * 112.0, 206.0, 38.0, 18.0, 30.0, MAT_METAL)  # Anchor hawse pocket
    m.add_box(-1686.0, 0.0, 128.0, 28.0, 320.0, 96.0, MAT_METAL)           # Stern transom recess

    # 2. Overhanging +9 deg Angled Flight Deck (Z: 282 .. 310 cm, total width Y: -445 .. +505 = 950 cm = 9.50m!)
    # Note: +X forward, +Z up -> +Y is PORT (angled landing runway), -Y is STARBOARD (island & parking apron)
    deck_pts = [
        ( 1685.0,  165.0),  # Port bow corner
        ( 1685.0, -195.0),  # Starboard bow corner
        ( 1040.0, -355.0),  # Starboard waist
        (  540.0, -385.0),  # Starboard elevator 1 forward
        (-1360.0, -385.0),  # Starboard aft
        (-1680.0, -245.0),  # Starboard stern
        (-1680.0,  225.0),  # Port stern (angled runway aft threshold)
        ( -520.0,  505.0),  # Port angled landing deck corner (Y = +505 cm!)
        (  460.0,  345.0),  # Port waist catapult sponson
        ( 1120.0,  225.0),  # Port bow shoulder
    ]
    m.add_polygon_prism(deck_pts, 282.0, 298.0, MAT_HULL)   # Structural grey overhang underside
    m.add_polygon_prism(deck_pts, 298.0, 310.0, MAT_DECK)   # Dark non-skid flight deck surface (top Z=310.0 cm)

    # Angled +9 deg landing runway centerline & edge strips strictly within deck polygon (total width = 9.50m!)
    m.add_box(-760.0, 200.0, 310.5, 1680.0, 12.0, 2.0, MAT_HULL, rz=9.0)
    m.add_box(-760.0, 326.0, 310.5, 1620.0, 8.0, 2.0, MAT_HULL, rz=9.0)
    m.add_box(-760.0,  74.0, 310.5, 1620.0, 8.0, 2.0, MAT_HULL, rz=9.0)
    # Bow axial centerline strip + foul lines
    m.add_box(840.0, -10.0, 310.5, 1480.0, 10.0, 2.0, MAT_HULL)

    # 4 Catapult Tracks (2 bow, 2 waist) + 4 Raised Jet Blast Deflectors (JBDs)
    cat_specs = [
        (1140.0,   68.0, 960.0,  0.0),   # Cat 1 (bow port)
        (1140.0,  -88.0, 960.0,  0.0),   # Cat 2 (bow stbd)
        ( -15.0,  158.0, 920.0,  9.0),   # Cat 3 (waist port)
        ( -35.0,  288.0, 880.0,  9.0),   # Cat 4 (waist outer)
    ]
    for cx_c, cy_c, clen, c_rz in cat_specs:
        m.add_box(cx_c, cy_c, 310.8, clen, 10.0, 2.5, MAT_METAL, rz=c_rz)
        rad = math.radians(c_rz)
        jbd_x = cx_c - math.cos(rad) * (clen * 0.48)
        jbd_y = cy_c - math.sin(rad) * (clen * 0.48)
        m.add_box(jbd_x, jbd_y, 318.0, 24.0, 54.0, 14.0, MAT_METAL, ry=-26.0, rz=c_rz)

    # 4 Arresting Gear Wire Strips across aft angled landing zone + Port LSO & IFLOLS "Meatball" Platform
    for ai in range(4):
        ax_w = -1460.0 + ai * 96.0
        ay_w = 200.0 + (ax_w + 760.0) * math.tan(math.radians(9.0))
        m.add_box(ax_w, ay_w, 311.5, 5.0, 236.0, 3.0, MAT_METAL, rz=9.0)
    m.add_box(-1480.0, 330.0, 304.0, 110.0, 62.0, 18.0, MAT_HULL)   # Port LSO platform
    m.add_box(-760.0,  472.0, 316.0, 64.0, 36.0, 22.0, MAT_METAL)   # IFLOLS optical landing system pod
    m.add_box(-726.0,  472.0, 320.0, 6.0, 26.0, 16.0, MAT_OPTIC)

    # 3 Deck-Edge Aircraft Elevators (2 Starboard [-Y], 1 Port [+Y])
    # Starboard fwd & aft elevators extend outer edge to Y = -445 cm -> total beam 505 - (-445) = 950 cm = 9.50m!
    elev_specs = [
        (  310.0, -405.0, 260.0, 80.0),   # Stbd Fwd Elevator (outer Y = -445 cm)
        (-1060.0, -405.0, 260.0, 80.0),   # Stbd Aft Elevator (outer Y = -445 cm)
        (-1120.0,  375.0, 240.0, 76.0),   # Port Aft Elevator
    ]
    for ex_el, ey_el, sx_el, sy_el in elev_specs:
        m.add_box(ex_el, ey_el, 304.0, sx_el, sy_el, 14.0, MAT_DECK)
        m.add_box(ex_el, ey_el, 292.0, sx_el - 12.0, sy_el - 10.0, 12.0, MAT_METAL)
        for dx_g in (-sx_el * 0.35, sx_el * 0.35):
            m.add_strut((ex_el + dx_g, ey_el * 0.72, 224.0), (ex_el + dx_g, ey_el, 290.0), 5.0, 4.0, 6, MAT_METAL)

    # Perimeter Safety Catwalks, Rails & Stanchions along deck edges
    for rx_s in range(-1580, 1520, 150):
        y_p = 355.0 if -600 <= rx_s <= 400 else 235.0
        if -1400 <= rx_s <= 1100:
            m.add_cyl(float(rx_s), -388.0, 316.0, 2.5, 2.5, 18.0, 6, MAT_METAL)
        m.add_cyl(float(rx_s), y_p, 316.0, 2.5, 2.5, 18.0, 6, MAT_METAL)
    m.add_box(-640.0, -392.0, 294.0, 1980.0, 16.0, 10.0, MAT_METAL)  # Starboard catwalk lip
    m.add_strut((-1360.0, -388.0, 323.0), (540.0, -388.0, 323.0), 1.8, 1.8, 6, MAT_METAL)
    m.add_strut((-1660.0,  228.0, 323.0), (-520.0, 498.0, 323.0), 1.8, 1.8, 6, MAT_METAL)
    m.add_strut(( -520.0,  498.0, 323.0), ( 460.0, 342.0, 323.0), 1.8, 1.8, 6, MAT_METAL)
    # Mobile deck salvage crane parked fwd of island
    m.add_box(-250.0, -310.0, 322.0, 64.0, 34.0, 22.0, MAT_HULL)
    m.add_strut((-240.0, -310.0, 332.0), (-165.0, -290.0, 378.0), 4.5, 3.8, 8, MAT_METAL)

    # 3. Starboard Aft Stealth Island Superstructure (X: -820 .. -340, Y = -325 cm, Z: 310 .. 740 cm!)
    ix, iy = -580.0, -322.0
    m.add_frustum(ix, iy, 310.0, 460.0, 126.0, 390.0, 106.0, 132.0, MAT_HULL)   # Main stealth deckhouse
    m.add_frustum(ix - 20.0, iy, 442.0, 330.0, 96.0, 270.0, 82.0, 98.0, MAT_HULL)  # Upper island & radar tier
    # Tiered angled Navigation Bridge & Pri-Fly control windows (Mat_Optic_Glass)
    m.add_box(ix + 188.0, iy, 412.0, 12.0, 82.0, 22.0, MAT_OPTIC, ry=-14.0)      # Fwd bridge windows
    m.add_box(ix + 120.0, iy + 52.0, 412.0, 150.0, 10.0, 22.0, MAT_OPTIC, rx=14.0)  # Port bridge overlook
    m.add_box(ix + 30.0, iy + 46.0, 492.0, 120.0, 10.0, 20.0, MAT_OPTIC, rx=14.0)   # Pri-Fly upper windows
    m.add_box(ix - 150.0, iy, 488.0, 10.0, 68.0, 18.0, MAT_OPTIC, ry=14.0)        # Aft Pri-Fly windows

    # 4 SPY Dual-Band Phased-Array Radar Panels integrated into stealth island
    for r_x, r_y, r_rz in (
        (ix + 128.0, iy + 44.0, 32.0),
        (ix + 128.0, iy - 44.0, -32.0),
        (ix - 148.0, iy + 44.0, 148.0),
        (ix - 148.0, iy - 44.0, -148.0),
    ):
        ar = math.radians(r_rz)
        m.add_box(r_x, r_y, 496.0, 8.0, 56.0, 52.0, MAT_METAL, rz=r_rz)
        m.add_box(r_x + math.cos(ar) * 4.0, r_y + math.sin(ar) * 4.0, 496.0, 5.0, 46.0, 42.0, MAT_OPTIC, rz=r_rz)

    # Lattice Communications Mast, Twin SATCOM Radomes & Air-Search Radar Bar reaching Z = 740.0 cm!
    m.add_frustum(ix - 18.0, iy, 540.0, 128.0, 74.0, 74.0, 54.0, 84.0, MAT_HULL)  # Stealth mast base
    # Steel lattice tower from Z=620 to Z=716
    for sy_l in (-1.0, 1.0):
        for sx_l in (-24.0, 24.0):
            m.add_strut((ix - 18.0 + sx_l, iy + sy_l * 22.0, 620.0),
                        (ix - 18.0 + sx_l * 0.65, iy + sy_l * 14.0, 716.0), 3.2, 2.5, 6, MAT_METAL)
        m.add_strut((ix - 40.0, iy + sy_l * 22.0, 620.0), (ix + 4.0, iy + sy_l * 14.0, 716.0), 2.2, 2.0, 6, MAT_METAL)
    # Yardarms + rotating radar bar + top comms spire at exact Z = 740.0 cm (7.40m!)
    m.add_box(ix - 18.0, iy, 668.0, 12.0, 142.0, 8.0, MAT_METAL)
    m.add_box(ix - 18.0, iy, 716.0, 26.0, 42.0, 10.0, MAT_METAL)
    m.add_box(ix - 18.0, iy, 728.0, 16.0, 118.0, 12.0, MAT_HULL, rz=24.0)
    m.add_cyl(ix - 18.0, iy, 730.0, 3.2, 1.2, 20.0, 8, MAT_METAL)  # 730 + 10 = 740.0 cm!
    # Twin spherical SATCOM radomes on island roof
    for dx_s in (-105.0, 65.0):
        m.add_cyl(ix + dx_s, iy, 550.0, 18.0, 16.0, 18.0, 12, MAT_METAL)
        m.add_sphere(ix + dx_s, iy, 578.0, 26.0, 14, 10, MAT_HULL)

    # 4. Twin Port & Starboard CIWS Defense Sponsons (4 Quarter Sponsons)
    sponson_locs = [
        ( 1040.0,  255.0, 244.0),   # Port bow CIWS
        (  960.0, -355.0, 244.0),   # Stbd bow CIWS
        (-1600.0,  245.0, 244.0),   # Port stern CIWS
        (-1560.0, -285.0, 244.0),   # Stbd stern CIWS
    ]
    for sx_c, sy_c, sz_c in sponson_locs:
        m.add_box(sx_c, sy_c, sz_c, 84.0, 74.0, 24.0, MAT_HULL)
        m.add_ciws_mount(sx_c, sy_c, sz_c + 12.0, MAT_HULL, MAT_METAL, scale=0.82)

    # 5. Three Sculpted Low-Poly Parked Swept-Wing Carrier Jets on Starboard Parking Apron (Z = 310 cm!)
    def add_parked_carrier_jet(jx: float, jy: float, jz: float, yaw_deg: float):
        rot = Euler((0.0, 0.0, math.radians(yaw_deg)), "XYZ").to_matrix()
        orig = Vector((jx, jy, jz))

        def wpt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
            p = orig + rot @ Vector((lx, ly, lz))
            return (p.x, p.y, p.z)

        # Compact F/A-18E / F-35C ~2.2m scaled carrier jet resting on deck
        pf = wpt(0.0, 0.0, 24.0)
        m.add_cyl(pf[0], pf[1], pf[2], 14.0, 12.0, 148.0, 10, MAT_HULL, ry=90.0, rz=yaw_deg)
        pn = wpt(98.0, 0.0, 23.0)
        m.add_cyl(pn[0], pn[1], pn[2], 12.0, 2.5, 50.0, 10, MAT_HULL, ry=90.0, rz=yaw_deg)
        # Glass bubble canopy
        pc = wpt(46.0, 0.0, 36.0)
        m.add_box(pc[0], pc[1], pc[2], 44.0, 15.0, 13.0, MAT_OPTIC, rz=yaw_deg)
        # Swept main wings + twin canted V-tails + engine nozzles
        for sy_w in (-1.0, 1.0):
            w_pts = [
                wpt( 22.0, sy_w * 12.0, 24.0),
                wpt(-28.0, sy_w * 12.0, 24.0),
                wpt(-36.0, sy_w * 78.0, 22.0),
                wpt(-52.0, sy_w * 78.0, 22.0),
            ]
            # Swept wing quad slab via loft + wingtip missile rail
            m.add_loft_pts([
                [wpt( 22.0, sy_w * 12.0, 26.0), wpt(-28.0, sy_w * 12.0, 26.0),
                 wpt(-28.0, sy_w * 12.0, 21.0), wpt( 22.0, sy_w * 12.0, 21.0)],
                [wpt(-34.0, sy_w * 78.0, 23.5), wpt(-54.0, sy_w * 78.0, 23.5),
                 wpt(-54.0, sy_w * 78.0, 20.5), wpt(-34.0, sy_w * 78.0, 20.5)],
            ], MAT_HULL)
            wr = wpt(-44.0, sy_w * 80.0, 22.0)
            m.add_box(wr[0], wr[1], wr[2], 32.0, 3.0, 4.0, MAT_METAL, rz=yaw_deg)
            # Intake cowl + Canted V-tail + horizontal stabilator
            ink = wpt(28.0, sy_w * 14.0, 23.0)
            m.add_box(ink[0], ink[1], ink[2], 24.0, 8.0, 9.0, MAT_METAL, rz=yaw_deg)
            vt = wpt(-64.0, sy_w * 16.0, 42.0)
            m.add_box(vt[0], vt[1], vt[2], 28.0, 4.0, 30.0, MAT_HULL, rx=sy_w * 24.0, rz=yaw_deg)
            hs = wpt(-70.0, sy_w * 30.0, 22.0)
            m.add_box(hs[0], hs[1], hs[2], 20.0, 30.0, 3.5, MAT_HULL, rz=yaw_deg + sy_w * -18.0)
            # Exhaust nozzle
            ex = wpt(-80.0, sy_w * 7.0, 23.0)
            m.add_cyl(ex[0], ex[1], ex[2], 6.5, 5.5, 16.0, 8, MAT_METAL, ry=90.0, rz=yaw_deg)
            # Main gear strut & wheel touching deck (Z=310 -> local Z=0)
            mg = wpt(-18.0, sy_w * 14.0, 10.0)
            m.add_cyl(mg[0], mg[1], mg[2], 3.5, 3.5, 20.0, 8, MAT_METAL)
            mw_p = wpt(-18.0, sy_w * 16.0, 6.0)
            m.add_cyl(mw_p[0], mw_p[1], mw_p[2], 6.0, 6.0, 5.0, 10, MAT_METAL, rx=90.0, rz=yaw_deg)
        ng = wpt(58.0, 0.0, 10.0)
        m.add_cyl(ng[0], ng[1], ng[2], 3.0, 3.0, 20.0, 8, MAT_METAL)
        nw_p = wpt(58.0, 0.0, 5.0)
        m.add_cyl(nw_p[0], nw_p[1], nw_p[2], 5.0, 5.0, 4.0, 10, MAT_METAL, rx=90.0, rz=yaw_deg)

    # Stage 3 jets neatly along the starboard (-Y) parking apron (2 fwd of island, 1 aft of island)
    add_parked_carrier_jet( 440.0, -245.0, 310.0, -142.0)
    add_parked_carrier_jet( 140.0, -245.0, 310.0, -142.0)
    add_parked_carrier_jet(-1160.0, -245.0, 310.0,  145.0)

    return m.finalize(bpy, "SM_WW3_Unit_Carrier_HD", mats)


# ==============================================================================
# UNIT 4: SM_WW3_Unit_HeavyBomber_HD (~16.5m span Y, ~7.8m length X, ~2.2m tall)
# ==============================================================================
def build_heavy_bomber_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern B-21 Raider / B-2 Spirit Stealth Flying-Wing Strategic Bomber (+X forward, Z=0)."""
    MAT_RAM, MAT_METAL, MAT_OPTIC = 0, 1, 2
    mats = _create_materials(bpy, [
        ("Mat_Bomber_RAM",     (0.13, 0.14, 0.16, 1.0), 0.12, 0.68, 0.38),
        ("Mat_Metal_Gunmetal", (0.16, 0.17, 0.19, 1.0), 0.85, 0.36, 0.62),
        ("Mat_Optic_Glass",    (0.08, 0.16, 0.22, 1.0), 0.45, 0.06, 0.94),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Continuous Blended Flying-Wing Lifting Body:
    #    - Wingspan Y: -825 .. +825 cm (16.50m)
    #    - Length X:   -390 .. +390 cm (7.80m)
    #    - +33 deg swept leading edges & unmistakable W-shaped sawtooth trailing edge (4 V-notches!)
    tan33 = math.tan(math.radians(33.0))

    def bomber_x_le(ay: float) -> float:
        return 390.0 - ay * tan33

    def bomber_x_te(ay: float) -> float:
        # 4 crisp V-notches across full wingspan (-825..+825): valleys at +-210 & +-630, peaks at 0, +-420, +-755
        if ay <= 210.0:
            t = ay / 210.0
            return -390.0 + t * (-254.0 - (-390.0))
        if ay <= 420.0:
            t = (ay - 210.0) / 210.0
            return -254.0 + t * (-389.0 - (-254.0))
        if ay <= 630.0:
            t = (ay - 420.0) / 210.0
            return -389.0 + t * (-254.0 - (-389.0))
        if ay <= 755.0:
            t = (ay - 630.0) / 125.0
            return -254.0 + t * (-335.0 - (-254.0))
        t = (ay - 755.0) / 70.0
        return -335.0 + t * (-146.0 - (-335.0))

    # Spanwise stations including all exact W-sawtooth vertices + intermediate blending stations
    y_stations = [
        -825.0, -790.0, -755.0, -695.0, -630.0, -525.0, -420.0, -315.0, -210.0,
        -150.0, -100.0, -55.0, -25.0, 0.0,
        25.0, 55.0, 100.0, 150.0, 210.0, 315.0, 420.0, 525.0, 630.0, 695.0, 755.0, 790.0, 825.0,
    ]

    # 20-point airfoil section per station (sharp leading edge -> smooth blended dorsal spine -> sharp trailing edge -> belly)
    n_upper = 10
    wing_rings = []
    for y in y_stations:
        ay = abs(y)
        x_le = bomber_x_le(ay)
        x_te = bomber_x_te(ay)
        chord = max(2.0, x_le - x_te)

        # Smooth blended central fuselage spine thickness vs sleek outer wing thickness
        spine_blend = math.exp(-((ay / 125.0) ** 2.2))
        wing_taper = max(0.08, 1.0 - (ay / 840.0) ** 1.15)
        z_mid = 112.0 - 8.0 * (ay / 825.0)
        z_up_max = 112.0 + 38.0 * wing_taper + 70.0 * spine_blend  # Peak ~220 cm at center spine!
        z_lo_min = 112.0 - 24.0 * wing_taper - 20.0 * spine_blend  # Belly ~68 cm at center bay!

        ring = []
        # Upper surface from leading edge (u=0) to trailing edge (u=1)
        for k in range(n_upper):
            u = k / float(n_upper)
            x = x_le - u * chord
            # Airfoil upper dome peaking near 30% chord
            dome = math.sin(math.pi * (u ** 0.72)) if u > 0.0 else 0.0
            z = z_mid + (z_up_max - z_mid) * dome
            ring.append((x, y, z))
        # Trailing edge razor vertex
        ring.append((x_te, y, z_mid))
        # Lower surface from trailing edge back to leading edge
        for k in range(1, n_upper):
            u = 1.0 - (k / float(n_upper))
            x = x_le - u * chord
            dome = math.sin(math.pi * (u ** 0.75))
            z = z_mid - (z_mid - z_lo_min) * dome
            ring.append((x, y, z))
        wing_rings.append(ring)

    m.add_loft_pts(wing_rings, MAT_RAM, cap_start=True, cap_end=True, smooth=True)

    # 2. Articulated W-Trailing-Edge Control Elevons & Split-Rudder Wingtip Decelerons
    te_segments = [
        ( 210.0,  420.0, -254.0, -389.0),
        ( 420.0,  630.0, -389.0, -254.0),
        ( 630.0,  755.0, -254.0, -335.0),
    ]
    for y0, y1, x0, x1 in te_segments:
        for sy in (-1.0, 1.0):
            p0 = (x0, sy * y0, 112.0)
            p1 = (x1, sy * y1, 112.0)
            dx = p1[0] - p0[0]
            dy = p1[1] - p0[1]
            seg_len = math.hypot(dx, dy) * 0.86
            # Align local +Y axis along trailing edge vector (dx, dy) -> rz = atan2(-dx, dy)
            rz_edge = math.degrees(math.atan2(-dx, dy))
            xm = 0.5 * (p0[0] + p1[0]) + 16.0
            ym = 0.5 * (p0[1] + p1[1])
            m.add_box(xm, ym, 112.0, 26.0, seg_len, 6.0, MAT_RAM, rz=rz_edge)
            m.add_box(xm + 14.0, ym, 113.0, 4.0, seg_len * 0.94, 4.0, MAT_METAL, rz=rz_edge)  # Hinge seam
            # Flush underside actuator fairings aligned along +X
            for f_t in (-0.28, 0.28):
                fx = xm + dx * f_t + 8.0
                fy = ym + dy * f_t
                m.add_cyl_x(fx - 14.0, fx + 18.0, fy, 106.0, 3.5, 2.0, 8, MAT_RAM)

    # 3. Flush 4-Pane Faceted Stealth Cockpit Windshield (blended cleanly into forward dorsal spine!)
    # Sleek tapered cockpit hood rising subtly above the dorsal spine with 4 crisp angled glass panes
    cockpit_rings = [
        [(165.0, -54.0, 198.0), (165.0,  54.0, 198.0), (165.0,  34.0, 218.0), (165.0, -34.0, 218.0)],
        [(235.0, -56.0, 184.0), (235.0,  56.0, 184.0), (235.0,  36.0, 215.0), (235.0, -36.0, 215.0)],
        [(305.0, -40.0, 162.0), (305.0,  40.0, 162.0), (290.0,  22.0, 194.0), (290.0, -22.0, 194.0)],
        [(332.0, -14.0, 146.0), (332.0,  14.0, 146.0), (326.0,   8.0, 156.0), (326.0,  -8.0, 156.0)],
    ]
    m.add_loft_pts(cockpit_rings, MAT_RAM, cap_start=True, cap_end=True, smooth=False)
    for sy in (-1.0, 1.0):
        # Inner forward stealth windshield pane (angled ~32 deg flush with brow)
        m.add_box(274.0, sy * 17.0, 196.0, 42.0, 28.0, 7.0, MAT_OPTIC, ry=30.0, rz=sy * -16.0)
        # Outer cheek stealth windshield pane
        m.add_box(252.0, sy * 41.0, 192.0, 38.0, 26.0, 7.0, MAT_OPTIC, rx=sy * 14.0, ry=28.0, rz=sy * -42.0)
    # Crisp stealth frame mullions separating the 4 windshield panes + aerial refueling slipway behind cockpit
    m.add_box(275.0, 0.0, 198.0, 44.0, 5.0, 9.0, MAT_RAM, ry=30.0)
    for sy in (-1.0, 1.0):
        m.add_box(264.0, sy * 30.0, 195.0, 42.0, 5.0, 9.0, MAT_RAM, ry=29.0, rz=sy * -29.0)
    m.add_box(40.0, 0.0, 214.0, 56.0, 24.0, 4.0, MAT_METAL)  # Dorsal aerial refueling slipway

    # 4. Twin Recessed Dorsal S-Duct Stealth Engine Intakes Flanking the Spine (X: -20 .. +155, Y = +-112)
    for sy in (-1.0, 1.0):
        iy = sy * 112.0
        # Smooth lofted blended intake cowling fairing
        intake_rings = [
            [(145.0, iy - 34.0, 148.0), (145.0, iy + 34.0, 148.0),
             (156.0, iy + 28.0, 178.0), (156.0, iy - 28.0, 178.0)],
            [( 55.0, iy - 42.0, 148.0), ( 55.0, iy + 42.0, 148.0),
             ( 55.0, iy + 34.0, 184.0), ( 55.0, iy - 34.0, 184.0)],
            [(-45.0, iy - 40.0, 144.0), (-45.0, iy + 40.0, 144.0),
             (-45.0, iy + 28.0, 166.0), (-45.0, iy - 28.0, 166.0)],
        ]
        m.add_loft_pts(intake_rings, MAT_RAM, cap_start=True, cap_end=True, smooth=False)
        # Recessed dark S-duct intake throat + central stealth splitter vane
        m.add_box(152.0, iy - sy * 14.0, 164.0, 12.0, 22.0, 20.0, MAT_METAL)
        m.add_box(152.0, iy + sy * 14.0, 164.0, 12.0, 22.0, 20.0, MAT_METAL)
        m.add_box(156.0, iy, 164.0, 16.0, 6.0, 24.0, MAT_RAM)

    # 5. Twin Flush Stealth Exhaust Troughs Behind the Wing Box (X: -270 .. -120, Y = +-104)
    for sy in (-1.0, 1.0):
        ey = sy * 104.0
        m.add_box(-195.0, ey, 144.0, 144.0, 62.0, 8.0, MAT_METAL)             # Titanium thermal trough liner
        m.add_box(-126.0, ey, 152.0, 22.0, 66.0, 14.0, MAT_RAM, ry=16.0)       # Overbite stealth exhaust cowl
        for side_v in (-1.0, 1.0):
            m.add_box(-195.0, ey + side_v * 32.0, 148.0, 142.0, 6.0, 12.0, MAT_RAM)
        for dy_n in (-15.0, 15.0):
            m.add_box(-134.0, ey + dy_n, 148.0, 18.0, 22.0, 10.0, MAT_METAL)

    # 6. Subtle Underside Bomb-Bay Doors + Stealth Tricycle Landing Gear (Z = 0.0 -> Z = 220.0 cm!)
    # Twin long ventral bomb-bay doors with serrated edge frame & center hinge seam (Z ~ 68 cm)
    m.add_box(-15.0, 0.0, 68.0, 248.0, 124.0, 5.0, MAT_METAL)  # Recessed bomb-bay frame
    for sy in (-1.0, 1.0):
        m.add_box(-15.0, sy * 30.0, 66.0, 238.0, 56.0, 4.0, MAT_RAM)
        for hi in range(4):
            m.add_box(-110.0 + hi * 64.0, sy * 59.0, 66.0, 14.0, 6.0, 5.0, MAT_METAL)

    # Forward nose landing gear (X = +215, twin nose wheels radius 16 cm -> center Z = 16.0 -> z_min = 0.0!)
    m.add_cyl(215.0, 0.0, 52.0, 5.5, 6.5, 72.0, 10, MAT_METAL, ry=8.0)
    m.add_strut((206.0, 0.0, 74.0), (218.0, 0.0, 26.0), 3.8, 3.2, 8, MAT_METAL)
    m.add_cyl_y(212.0, -14.0, 14.0, 16.0, 3.5, 3.5, 8, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_wheel(212.0, sy * 10.0, 16.0, 16.0, 10.0, sy, MAT_METAL, MAT_RAM, segs=18, lugs=8)
    m.add_box(218.0, -22.0, 56.0, 64.0, 4.0, 36.0, MAT_RAM)  # Open nose gear door

    # Twin main 4-wheel bogie landing gear (X = -42, Y = +-158, wheel radius 19 cm -> center Z = 19.0 -> z_min = 0.0!)
    for sy in (-1.0, 1.0):
        gy = sy * 158.0
        m.add_strut((-42.0, sy * 136.0, 92.0), (-42.0, gy, 24.0), 6.5, 5.8, 10, MAT_METAL)
        m.add_strut((-12.0, sy * 124.0, 92.0), (-42.0, gy - sy * 8.0, 40.0), 4.2, 3.8, 8, MAT_METAL)
        m.add_box(-42.0, gy, 19.0, 56.0, 18.0, 8.0, MAT_METAL)  # Bogie beam
        for dx_w in (-22.0, 22.0):
            m.add_cyl_y(-42.0 + dx_w, gy - 16.0, gy + 16.0, 19.0, 3.5, 3.5, 8, MAT_METAL)
            for wy_o in (-12.0, 12.0):
                m.add_wheel(-42.0 + dx_w, gy + wy_o, 19.0, 19.0, 12.0, 1.0 if wy_o > 0 else -1.0,
                            MAT_METAL, MAT_RAM, segs=18, lugs=8)
        m.add_box(-42.0, gy + sy * 24.0, 54.0, 88.0, 4.0, 46.0, MAT_RAM, rx=sy * -8.0)  # Open sawtooth main gear door

    return m.finalize(bpy, "SM_WW3_Unit_HeavyBomber_HD", mats)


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
            "SM_WW3_Unit_SPG_Howitzer_HD",
            lambda: build_spg_howitzer_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_SPG_Armor", "Mat_Track_Rubber", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_Submarine_HD",
            lambda: build_submarine_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Sub_Hull", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_Carrier_HD",
            lambda: build_carrier_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Carrier_Deck", "Mat_Carrier_Hull", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
            0.0,
        ),
        (
            "SM_WW3_Unit_HeavyBomber_HD",
            lambda: build_heavy_bomber_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_Bomber_RAM", "Mat_Metal_Gunmetal", "Mat_Optic_Glass"],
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
    report_path = out_dir / "cycle7_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle7Units] Built & re-import verified {len(results)}/4 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
