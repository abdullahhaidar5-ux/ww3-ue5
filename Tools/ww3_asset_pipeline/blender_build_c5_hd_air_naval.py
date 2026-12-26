#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 5 Hyper-Realistic Air, Naval & Armored IFV Builder (Blender 5.3.1)
========================================================================================
Builds and exports 4 crisp, real-world-proportioned, Smart-UV-mapped PBR `.glb`
meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle5_Units\\:

  1. SM_WW3_Unit_StealthJet_HD.glb (~15.6m x 11.4m x 3.9m, +X forward, Z=0 grounded)
     - Modern 5th-gen air superiority stealth fighter (F-22 / F-35 / J-20 / Su-57).
     - Chined diamond stealth fuselage, radar-deflecting nose cone, twin DSI air
       intakes, swept trapezoidal main wings & stabilators, canted twin V-tails,
       tear-drop gold-tinted bubble canopy with cockpit seat & HUD detail, twin 2D
       thrust-vectoring nozzles, tricycle gear at Z=0, and underwing AMRAAM/JDAM pylons.
     - 4 Slots: Mat_JetAirframe, Mat_DarkMetal, Mat_GlassCanopy, Mat_MissileWhite.

  2. SM_WW3_Unit_Gunship_HD.glb (~13.8m x 4.8m x 3.85m, +X forward, Z=0 grounded)
     - Modern tandem attack helicopter (AH-64E / Mi-28 / Z-10).
     - Faceted tandem-cockpit fuselage with stepped flat armored glass canopy &
       interior cockpit detail, nose TADS/PNVS twin sensor turret, under-chin 30mm
       M230 chain gun, twin turbine nacelles with IR suppressor exhausts, stub wings
       with 8 Hellfire ATGMs on twin quad rails + twin 19-tube Hydra rocket pods,
       main rotor mast hub (mates with SM_WW3_HeliRotorBlades), wheeled tail-dragger
       landing gear at Z=0, and swept tail boom with horizontal stabilator & tail rotor.
     - 4 Slots: Mat_GunshipArmor, Mat_DarkMetal, Mat_GlassCanopy, Mat_MissileWhite.

  3. SM_WW3_Unit_Destroyer_HD.glb (~28.0m x 5.2m x 8.8m, +X forward, Z=0 grounded)
     - Modern Aegis guided-missile destroyer (Arleigh Burke / Type 055).
     - Sharp flared stealth bow hull with knuckle chine & transom stern, forward
       127mm/54 stealth turret, recessed 32-cell Mk 41 VLS missile deck hatches,
       angled octagonal Aegis bridge with wrap-around windows & 4 flat octagonal SPY
       phased-array radar faces, twin raked stealth funnels, twin Harpoon box
       launchers amidships, fore & aft Phalanx CIWS domes, tall lattice mast,
       helicopter hangar, and aft flight deck with safety rails.
     - 4 Slots: Mat_DestroyerHull, Mat_DarkMetal, Mat_GlassCanopy, Mat_RadarPanel.

  4. SM_WW3_Unit_IFV_HD.glb (~6.85m x 3.25m x 2.9m, +X forward, Z=0 grounded)
     - Modern tracked infantry fighting vehicle (M2A3 Bradley / BMP-3 / Puma).
     - Sloped armored hull with reactive ERA side-skirt tiles, rear troop ramp &
       commander hatches, twin armored tracks with 6 road wheels, drive sprockets &
       articulated track pads resting cleanly at Z=0, offset armored turret with
       25/30mm Bushmaster autocannon barrel, side-mounted twin TOW/Kornet ATGM
       launcher box, 8-tube smoke grenade dischargers, and panoramic CITV sight.
     - 4 Slots: Mat_IfvArmor, Mat_DarkMetal, Mat_GlassCanopy, Mat_RubberTrack.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\blender_build_c5_hd_air_naval.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle5_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 5 HD Air, Naval & IFV GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle5_Units GLBs.")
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
    """Centimeter-space procedural bmesh builder with lofting, airfoils, tubes, tracks & Smart UVs."""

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
        """Loft arbitrary 3D rings (useful for swept/canted airfoils & V-tails)."""
        rings = [[self.bm.verts.new(pt) for pt in ring] for ring in rings_xyz]
        self._loft_rings(rings, mat_idx, cap_start=cap_start, cap_end=cap_end, smooth=smooth)

    def add_airfoil_wing(
        self, stations: Sequence[Tuple[float, float, float, float, float]],
        mat_idx: int, smooth: bool = False,
    ) -> None:
        """
        Loft a sharp faceted supersonic diamond/hex airfoil wing across span stations.
        Each station: (x_le, x_te, y, z, thickness_half).
        """
        rings = []
        for x_le, x_te, y, z, th in stations:
            chord = x_le - x_te
            x_mid_f = x_le - chord * 0.34
            x_mid_r = x_le - chord * 0.68
            # 6-point hexagonal diamond supersonic airfoil section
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
        """Open-front cylindrical/polygonal sleeve along local +X with real recessed cavity."""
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

    def add_missile(
        self, cx: float, cy: float, cz: float, length: float, radius: float,
        mat_body: int, mat_metal: int, mat_seeker: Optional[int] = None,
        ry: float = 0.0, rz: float = 0.0, fin_span: float = 2.6,
    ) -> None:
        """Reusable sculpted tactical missile (Hellfire / AMRAAM) aligned along local +X."""
        if mat_seeker is None:
            mat_seeker = mat_metal
        rot = self.Euler((0.0, math.radians(ry), math.radians(rz)), "XYZ").to_matrix()
        orig = self.Vector((cx, cy, cz))

        def wpt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
            p = orig + rot @ self.Vector((lx, ly, lz))
            return (p.x, p.y, p.z)

        body_len = length * 0.78
        nose_len = length * 0.18
        # Main fuselage tube
        p_body = wpt(-length * 0.09, 0.0, 0.0)
        self.add_cyl(p_body[0], p_body[1], p_body[2], radius, radius, body_len, 12, mat_body,
                     ry=90.0 + ry, rz=rz, smooth=True)
        # Tapered warhead shoulder + seeker dome
        p_nose = wpt(length * 0.36, 0.0, 0.0)
        self.add_cyl(p_nose[0], p_nose[1], p_nose[2], radius, radius * 0.55, nose_len * 0.7, 12, mat_body,
                     ry=90.0 + ry, rz=rz, smooth=True)
        p_seek = wpt(length * 0.46, 0.0, 0.0)
        self.add_sphere(p_seek[0], p_seek[1], p_seek[2], radius * 0.58, 10, 8, mat_seeker)
        # Rear rocket motor nozzle
        p_noz = wpt(-length * 0.50, 0.0, 0.0)
        self.add_cyl(p_noz[0], p_noz[1], p_noz[2], radius * 0.72, radius * 0.92, length * 0.08, 10, mat_metal,
                     ry=90.0 + ry, rz=rz, smooth=True)
        # 4 rear cruciform fins + 4 mid-body strakes (rotated 45 deg X-cruciform)
        for f_ang in (45.0, 135.0, 225.0, 315.0):
            ar = math.radians(f_ang)
            dy_u, dz_u = math.cos(ar), math.sin(ar)
            pr = wpt(-length * 0.38, dy_u * radius * fin_span * 0.55, dz_u * radius * fin_span * 0.55)
            self.add_box(pr[0], pr[1], pr[2], length * 0.14, 1.4, radius * fin_span, mat_metal,
                         rx=f_ang - 90.0, ry=ry, rz=rz)
            pm = wpt(length * 0.08, dy_u * radius * fin_span * 0.45, dz_u * radius * fin_span * 0.45)
            self.add_box(pm[0], pm[1], pm[2], length * 0.16, 1.2, radius * fin_span * 0.8, mat_metal,
                         rx=f_ang - 90.0, ry=ry, rz=rz)

    def add_wheel(
        self, cx: float, cy: float, cz: float, radius: float, width: float,
        side_sign: float, mat_tire: int, mat_metal: int, segs: int = 20, lugs: int = 12,
    ) -> None:
        """Crisp aircraft/AFV wheel with beveled rubber sidewall, deep rim dish & hub bolts."""
        hw = width * 0.5
        r_rim = radius * 0.54
        self.add_cyl(cx, cy, cz, radius * 0.96, radius * 0.96, width * 0.82, segs, mat_tire, rx=90.0, smooth=True)
        for dy in (-1.0, 1.0):
            self.add_cyl(cx, cy + dy * hw * 0.78, cz, radius * 0.95, radius * 0.86, width * 0.18, segs, mat_tire,
                         rx=90.0 if dy > 0 else -90.0, smooth=True)
        for i in range(lugs):
            ang = (2.0 * math.pi * i) / lugs
            self.add_box(
                cx + math.cos(ang) * (radius - 0.8), cy, cz + math.sin(ang) * (radius - 0.8),
                2.6, width * 0.74, 3.0, mat_tire, ry=-math.degrees(ang),
            )
        self.add_cyl(cx, cy + side_sign * hw * 0.36, cz, r_rim, r_rim, width * 0.46, segs, mat_metal, rx=90.0, smooth=True)
        self.add_cyl(cx, cy + side_sign * hw * 0.58, cz, r_rim * 0.42, r_rim * 0.36, 4.5, 12, mat_metal, rx=90.0, smooth=True)

    def finalize(self, bpy, name: str, mats: Sequence, smart_uv_angle_deg: float = 66.0):
        """Triangulate, compute outward normals, convert cm -> m, ground Z=0, and apply Smart UVs."""
        self.bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.05)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        min_x = min(v.co.x for v in self.bm.verts)
        max_x = max(v.co.x for v in self.bm.verts)
        min_y = min(v.co.y for v in self.bm.verts)
        max_y = max(v.co.y for v in self.bm.verts)
        min_z = min(v.co.z for v in self.bm.verts)
        cx_off = 0.5 * (min_x + max_x)
        cy_off = 0.5 * (min_y + max_y)
        for v in self.bm.verts:
            v.co.x = (v.co.x - cx_off) * 0.01
            v.co.y = (v.co.y - cy_off) * 0.01
            v.co.z = (v.co.z - min_z) * 0.01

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
# UNIT 1: SM_WW3_Unit_StealthJet_HD (~15.60m x 11.40m x 3.90m)
# ==============================================================================
def build_stealth_jet_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern 5th-gen air superiority stealth fighter (F-22 / F-35 / J-20 silhouette)."""
    MAT_AIRFRAME, MAT_METAL, MAT_CANOPY, MAT_MISSILE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_JetAirframe",  (0.29, 0.32, 0.36, 1.0), 0.34, 0.44, 0.54),
        ("Mat_DarkMetal",    (0.11, 0.12, 0.13, 1.0), 0.88, 0.32, 0.66),
        ("Mat_GlassCanopy",  (0.66, 0.46, 0.14, 1.0), 0.72, 0.08, 0.92),  # Gold-tinted ITO stealth canopy
        ("Mat_MissileWhite", (0.82, 0.83, 0.84, 1.0), 0.12, 0.38, 0.48),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Chined Diamond Stealth Fuselage Loft (X = -680..+780 = 14.6m body + 100cm exhaust = 15.60m!)
    # Ring (10 pts): top_spine -> stbd_upper -> stbd_chine -> stbd_lower -> belly_stbd -> belly_port -> port_lower -> port_chine -> port_upper
    def fuse_ring(y_chine: float, y_belly: float, z_bot: float, z_chine: float, z_up: float, z_top: float):
        return [
            (0.0,            z_top),
            (y_chine * 0.48, z_up),
            (y_chine,        z_chine),
            (y_belly,        z_bot + 10.0),
            (y_belly * 0.65, z_bot),
            (-y_belly * 0.65, z_bot),
            (-y_belly,       z_bot + 10.0),
            (-y_chine,       z_chine),
            (-y_chine * 0.48, z_up),
        ]

    stations = [
        (-660.0, fuse_ring(126.0, 96.0, 114.0, 142.0, 174.0, 186.0)),   # Exhaust bulkhead & beaver tail
        (-470.0, fuse_ring(156.0, 118.0, 102.0, 144.0, 188.0, 206.0)),  # Twin engine humps
        (-190.0, fuse_ring(172.0, 128.0,  94.0, 146.0, 196.0, 218.0)),  # Mid weapon-bay & wingbox
        (  80.0, fuse_ring(158.0, 112.0,  96.0, 146.0, 198.0, 220.0)),  # Forward LERX / DSI junction
        ( 330.0, fuse_ring(108.0,  76.0, 102.0, 144.0, 194.0, 208.0)),  # Cockpit fuselage section
        ( 520.0, fuse_ring( 74.0,  48.0, 112.0, 142.0, 172.0, 182.0)),  # Radome shoulder chine
        ( 670.0, fuse_ring( 36.0,  22.0, 124.0, 140.0, 154.0, 159.0)),  # Tapered radar nose
        ( 780.0, fuse_ring(  1.2,   0.8, 137.0, 138.0, 139.0, 139.5)),  # Sharp radar-deflecting tip (X=+780)
    ]
    m.add_loft_x(stations, MAT_AIRFRAME, cap_start=True, cap_end=True, smooth=False)

    # Dorsal twin engine fairing spines & chin EO-DAS diamond sensor pod under nose
    for sy in (-1.0, 1.0):
        m.add_frustum(-320.0, sy * 54.0, 188.0, 560.0, 74.0, 420.0, 44.0, 32.0, MAT_AIRFRAME)
    m.add_frustum(595.0, 0.0, 108.0, 38.0, 24.0, 22.0, 14.0, 14.0, MAT_METAL, ry=180.0)
    m.add_box(608.0, 0.0, 102.0, 10.0, 12.0, 10.0, MAT_CANOPY, ry=25.0)  # EO-DAS faceted sapphire window
    # Dorsal air-refueling receptacle & spine blade antenna
    m.add_box(-95.0, 0.0, 220.0, 62.0, 22.0, 4.0, MAT_METAL)
    m.add_extrude_xz([(-240.0, 214.0), (-212.0, 214.0), (-224.0, 240.0), (-244.0, 240.0)], 0.0, 3.0, MAT_AIRFRAME)

    # 2. Twin Side DSI (Diverterless Supersonic Inlet) Air Intakes (X = +95..+315, Y = ±118)
    for sy in (-1.0, 1.0):
        # Forward-swept caret stealth DSI cowling & compression bump
        m.add_frustum(205.0, sy * 124.0, 114.0, 225.0, 62.0, 198.0, 54.0, 56.0, MAT_AIRFRAME, rz=sy * -4.0)
        # DSI boundary-layer diverter bump dome
        m.add_sphere(286.0, sy * 98.0, 142.0, 24.0, 14, 10, MAT_AIRFRAME, sx=1.8, sy=0.75, sz=1.1)
        # Recessed dark intake throat cavity
        m.add_box(314.0, sy * 124.0, 142.0, 18.0, 46.0, 42.0, MAT_METAL, ry=-12.0, rz=sy * -16.0)
        m.add_box(280.0, sy * 122.0, 142.0, 64.0, 36.0, 34.0, MAT_METAL)

    # 3. Swept Trapezoidal Main Wings (total wingspan Y = -570..+570 = 11.40m!)
    for sy in (-1.0, 1.0):
        wing_stations = [
            # (x_le, x_te, y, z, half_thick)
            ( 155.0, -395.0, sy * 140.0, 148.0, 14.0),
            (  35.0, -370.0, sy * 270.0, 147.0, 11.0),
            (-165.0, -352.0, sy * 440.0, 145.0,  8.0),
            (-295.0, -346.0, sy * 566.0, 143.0,  4.5),  # Clipped wingtip near Y=±570
        ]
        m.add_airfoil_wing(wing_stations, MAT_AIRFRAME)
        # Wingtip stealth launcher/sensor rail capping exact Y = ±570 cm (11.40m span!)
        m.add_box(-318.0, sy * 566.0, 143.0, 68.0, 8.0, 7.0, MAT_METAL)
        # Control surface actuator fairings under trailing edge (flaperons)
        for ay in (225.0, 345.0, 465.0):
            m.add_cyl_x(-370.0, -320.0, sy * ay, 138.0, 4.0, 2.5, 8, MAT_AIRFRAME)

    # 4. Swept Trapezoidal Horizontal Stabilators (X = -675..-445, Y = ±318)
    for sy in (-1.0, 1.0):
        stab_stations = [
            (-455.0, -645.0, sy * 116.0, 144.0, 8.0),
            (-555.0, -672.0, sy * 240.0, 142.0, 5.5),
            (-618.0, -675.0, sy * 316.0, 140.0, 3.5),
        ]
        m.add_airfoil_wing(stab_stations, MAT_AIRFRAME)

    # 5. Canted Twin V-Tail Vertical Stabilizers (canted ~28 deg outward, top reaching Z = 390 cm = 3.90m!)
    for sy in (-1.0, 1.0):
        vtail_stations = [
            (-365.0, -640.0, sy *  94.0, 186.0, 9.5),
            (-460.0, -650.0, sy * 144.0, 286.0, 6.5),
            (-548.0, -655.0, sy * 194.0, 386.0, 4.0),  # Tip near Z=390
        ]
        m.add_airfoil_wing(vtail_stations, MAT_AIRFRAME)
        # Top RWR / ECM stealth tip cap reaching exact Z = 390.0 cm
        m.add_box(-602.0, sy * 196.0, 387.5, 108.0, 8.0, 5.0, MAT_METAL)

    # 6. Tear-Drop Gold-Tinted Bubble Stealth Canopy + Cockpit Seat & HUD Detail Inside!
    # Raised cockpit coaming sill
    m.add_frustum(365.0, 0.0, 198.0, 265.0, 96.0, 240.0, 82.0, 16.0, MAT_AIRFRAME)
    # Interior cockpit tub, Martin-Baker style ejection seat, side consoles & HUD
    m.add_box(360.0, 0.0, 202.0, 185.0, 62.0, 14.0, MAT_METAL)  # Tub floor
    m.add_box(336.0, 0.0, 224.0, 42.0, 42.0, 34.0, MAT_METAL, ry=-16.0)  # Seat back
    m.add_box(330.0, 0.0, 242.0, 22.0, 30.0, 18.0, MAT_METAL, ry=-12.0)  # Headbox + ejection loop
    m.add_box(362.0, 0.0, 208.0, 34.0, 38.0, 12.0, MAT_METAL)  # Seat cushion
    for sy in (-1.0, 1.0):
        m.add_box(380.0, sy * 25.0, 212.0, 90.0, 14.0, 14.0, MAT_METAL)  # Side avionics consoles
    # Forward instrument glare shield & angled holographic HUD glass!
    m.add_box(428.0, 0.0, 214.0, 36.0, 52.0, 18.0, MAT_METAL)
    m.add_box(436.0, 0.0, 232.0, 3.0, 24.0, 20.0, MAT_CANOPY, ry=-34.0)
    # Multi-station gold-tinted tear-drop bubble canopy (X = +232..+492, peak Z = 262 cm)
    def canopy_ring(w: float, z_base: float, z_peak: float):
        return [
            (0.0,     z_peak),
            (w * 0.6, z_base + (z_peak - z_base) * 0.72),
            (w,       z_base),
            (-w,      z_base),
            (-w * 0.6, z_base + (z_peak - z_base) * 0.72),
        ]

    canopy_stations = [
        (225.0, canopy_ring( 4.0, 214.0, 216.0)),
        (285.0, canopy_ring(28.0, 212.0, 242.0)),
        (355.0, canopy_ring(38.0, 211.0, 262.0)),
        (425.0, canopy_ring(34.0, 210.0, 252.0)),
        (475.0, canopy_ring(20.0, 206.0, 226.0)),
        (505.0, canopy_ring( 2.0, 198.0, 200.0)),
    ]
    m.add_loft_x(canopy_stations, MAT_CANOPY, cap_start=True, cap_end=True, smooth=True)
    # Stealth canopy bow frame arch
    m.add_frustum(445.0, 0.0, 208.0, 18.0, 74.0, 10.0, 62.0, 44.0, MAT_AIRFRAME)

    # 7. Twin 2D Thrust-Vectoring Metallic Exhaust Nozzles (X = -780..-655 = rear limit!)
    for sy in (-1.0, 1.0):
        yc = sy * 62.0
        # Shroud collar
        m.add_frustum(-668.0, yc, 118.0, 48.0, 96.0, 42.0, 88.0, 56.0, MAT_AIRFRAME)
        # Upper & lower 2D TVC paddle flaps (titanium/Inconel)
        m.add_box(-725.0, yc, 166.0, 108.0, 76.0, 9.0, MAT_METAL, ry=7.0)
        m.add_box(-725.0, yc, 124.0, 108.0, 76.0, 9.0, MAT_METAL, ry=-7.0)
        # Sawtooth side nozzle cheeks
        for side_z in (-1.0, 1.0):
            m.add_box(-722.0, yc + side_z * 38.0, 145.0, 104.0, 10.0, 44.0, MAT_METAL)
        # Dark recessed inner turbine/afterburner cavity
        m.add_hollow_tube(-695.0, yc, 145.0, 28.0, 22.0, 65.0, 16, MAT_METAL, ry=180.0)
        m.add_cyl_x(-695.0, -680.0, yc, 145.0, 14.0, 6.0, 12, MAT_METAL)

    # 8. Sleek Underwing AMRAAM / JDAM Pylons & Ordnance!
    for sy in (-1.0, 1.0):
        # Inner pylon (Y = ±195): Sleek JDAM precision guided bomb
        py_in = sy * 195.0
        m.add_extrude_xz([(-105.0, 144.0), (55.0, 144.0), (35.0, 124.0), (-95.0, 124.0)], py_in, 8.0, MAT_AIRFRAME)
        m.add_cyl_x(-135.0, 55.0, py_in, 108.0, 14.5, 14.5, 14, MAT_MISSILE)
        m.add_cyl_x(55.0, 98.0, py_in, 108.0, 14.5, 5.0, 14, MAT_METAL)  # Seeker kit nose
        m.add_cyl_x(-155.0, -135.0, py_in, 108.0, 11.0, 14.5, 12, MAT_METAL)  # Tail cone
        for fa in (45.0, 135.0, 225.0, 315.0):
            m.add_box(-142.0, py_in, 108.0, 24.0, 1.5, 36.0, MAT_METAL, rx=fa)
            m.add_box(-30.0, py_in, 108.0, 88.0, 1.5, 22.0, MAT_METAL, rx=fa)
        # Outer pylon (Y = ±305): Sleek AIM-120 AMRAAM air-to-air missile
        py_out = sy * 305.0
        m.add_extrude_xz([(-175.0, 142.0), (-25.0, 142.0), (-45.0, 124.0), (-165.0, 124.0)], py_out, 7.0, MAT_AIRFRAME)
        m.add_missile(-115.0, py_out, 112.0, 260.0, 8.2, MAT_MISSILE, MAT_METAL, MAT_CANOPY, fin_span=2.8)

    # 9. Tricycle Stealth Landing Gear Resting Cleanly at Z = 0.0!
    # Nose gear (X = +465, twin wheels radius 22 cm -> wheel center Z = 22.0 cm)
    m.add_cyl(465.0, 0.0, 72.0, 6.5, 7.5, 94.0, 10, MAT_METAL, ry=10.0)
    m.add_strut((455.0, 0.0, 106.0), (470.0, 0.0, 38.0), 4.2, 3.6, 8, MAT_METAL)
    m.add_cyl_y(460.0, -18.0, 18.0, 22.0, 4.0, 4.0, 8, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_wheel(460.0, sy * 13.0, 22.0, 22.0, 14.0, sy, MAT_METAL, MAT_AIRFRAME, segs=18, lugs=8)
    m.add_box(470.0, -24.0, 78.0, 78.0, 4.0, 42.0, MAT_AIRFRAME)  # Open sawtooth nose gear door
    # Main gear (X = -155, Y = ±128, single heavy wheel radius 31 cm -> Z = 31.0 cm)
    for sy in (-1.0, 1.0):
        m.add_strut((-155.0, sy * 102.0, 102.0), (-155.0, sy * 128.0, 31.0), 7.5, 6.5, 10, MAT_METAL)
        m.add_strut((-120.0, sy * 88.0, 102.0), (-155.0, sy * 120.0, 48.0), 4.5, 4.0, 8, MAT_METAL)
        m.add_wheel(-155.0, sy * 138.0, 31.0, 31.0, 22.0, sy, MAT_METAL, MAT_AIRFRAME, segs=22, lugs=10)
        m.add_box(-155.0, sy * 158.0, 68.0, 96.0, 4.0, 52.0, MAT_AIRFRAME, rx=sy * -8.0)  # Open main gear door

    return m.finalize(bpy, "SM_WW3_Unit_StealthJet_HD", mats)


# ==============================================================================
# UNIT 2: SM_WW3_Unit_Gunship_HD (~13.80m x 4.80m x 3.85m)
# ==============================================================================
def build_gunship_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern tandem attack helicopter (AH-64E / Mi-28 / Z-10 silhouette)."""
    MAT_ARMOR, MAT_METAL, MAT_GLASS, MAT_MISSILE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_GunshipArmor", (0.20, 0.22, 0.18, 1.0), 0.22, 0.56, 0.46),
        ("Mat_DarkMetal",    (0.11, 0.12, 0.13, 1.0), 0.88, 0.34, 0.64),
        ("Mat_GlassCanopy",  (0.06, 0.14, 0.17, 1.0), 0.42, 0.08, 0.88),
        ("Mat_MissileWhite", (0.80, 0.81, 0.80, 1.0), 0.12, 0.40, 0.46),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Armored Faceted Tandem-Cockpit Fuselage & Tail Boom (X = -680..+560)
    def body_ring(y_ch: float, y_mid: float, y_top: float, z_bot: float, z_ch: float, z_mid: float, z_top: float):
        return [
            (0.0,   z_top),
            (y_top, z_top - 8.0),
            (y_mid, z_mid),
            (y_ch,  z_ch),
            (y_ch * 0.68, z_bot),
            (-y_ch * 0.68, z_bot),
            (-y_ch, z_ch),
            (-y_mid, z_mid),
            (-y_top, z_top - 8.0),
        ]

    fuse_stations = [
        (-135.0, body_ring(52.0, 62.0, 44.0, 108.0, 134.0, 198.0, 256.0)),  # Aft fuselage-boom transition
        ( -25.0, body_ring(66.0, 72.0, 52.0,  94.0, 128.0, 208.0, 268.0)),  # Main rotor gearbox bay
        ( 125.0, body_ring(76.0, 68.0, 48.0,  90.0, 128.0, 202.0, 258.0)),  # Rear pilot cockpit deck
        ( 265.0, body_ring(78.0, 62.0, 42.0,  90.0, 124.0, 186.0, 214.0)),  # Stepped gunner cockpit sill
        ( 395.0, body_ring(62.0, 50.0, 32.0,  96.0, 122.0, 168.0, 186.0)),  # Forward gunner nose
        ( 495.0, body_ring(38.0, 32.0, 20.0, 110.0, 126.0, 148.0, 158.0)),  # TADS mounting bulkhead
    ]
    m.add_loft_x(fuse_stations, MAT_ARMOR, cap_start=True, cap_end=True, smooth=False)

    # Large side EFABs (Extended Forward Avionics Bays) sponsons flanking cockpit
    for sy in (-1.0, 1.0):
        m.add_frustum(215.0, sy * 84.0, 92.0, 300.0, 34.0, 255.0, 26.0, 48.0, MAT_ARMOR, rz=sy * -4.0)
        # Avionics access latches & wire-strike cutter
        m.add_box(235.0, sy * 100.0, 118.0, 160.0, 4.0, 24.0, MAT_METAL)
    m.add_extrude_xz([(380.0, 184.0), (412.0, 184.0), (390.0, 232.0), (374.0, 232.0)], 0.0, 4.0, MAT_METAL)  # Upper WSPS cutter

    # 2. Stepped Flat Armored Glass Canopy + Interior Seats & Consoles
    # Front gunner armored glass & stepped rear pilot canopy frame
    # Interior cockpit seats + HUDs
    m.add_box(290.0, 0.0, 198.0, 44.0, 38.0, 34.0, MAT_METAL, ry=-12.0)  # Gunner seat
    m.add_box(185.0, 0.0, 228.0, 44.0, 40.0, 38.0, MAT_METAL, ry=-12.0)  # Pilot seat (stepped higher)
    m.add_box(345.0, 0.0, 194.0, 36.0, 42.0, 20.0, MAT_METAL)             # Gunner dash
    m.add_box(235.0, 0.0, 224.0, 36.0, 44.0, 20.0, MAT_METAL)             # Pilot dash
    # Flat-faceted tandem armored glass panes (front sloped + side panels + roof armor frames)
    m.add_frustum(295.0, 0.0, 186.0, 145.0, 86.0, 118.0, 62.0, 42.0, MAT_GLASS)
    m.add_frustum(190.0, 0.0, 214.0, 148.0, 92.0, 120.0, 66.0, 48.0, MAT_GLASS)
    # Crisp armored canopy divider pillars & overhead roof spine
    m.add_box(242.0, 0.0, 234.0, 14.0, 84.0, 42.0, MAT_ARMOR, ry=-12.0)  # Center armored blast shield divider
    m.add_box(362.0, 0.0, 204.0, 10.0, 68.0, 44.0, MAT_ARMOR, ry=-48.0)  # Front windshield frame
    m.add_box(212.0, 0.0, 260.0, 165.0, 64.0, 10.0, MAT_ARMOR)           # Canopy roof armor cap
    for sy in (-1.0, 1.0):
        m.add_strut((340.0, sy * 34.0, 186.0), (318.0, sy * 28.0, 228.0), 3.2, 3.0, 6, MAT_ARMOR)
        m.add_strut((245.0, sy * 38.0, 210.0), (230.0, sy * 30.0, 260.0), 3.5, 3.2, 6, MAT_ARMOR)
        m.add_strut((135.0, sy * 42.0, 216.0), (140.0, sy * 32.0, 260.0), 3.8, 3.5, 6, MAT_ARMOR)

    # 3. Nose-Mounted TADS/PNVS Twin Electro-Optical Sensor Turret (X = +495..+565)
    m.add_cyl(528.0, 0.0, 132.0, 32.0, 28.0, 48.0, 16, MAT_ARMOR, ry=90.0)
    m.add_sphere(546.0, 0.0, 130.0, 26.0, 16, 12, MAT_METAL, sx=0.9, sy=1.1, sz=0.95)
    # Multi-aperture FLIR / laser target designator lenses
    for ly, lr in ((-10.0, 8.5), (10.0, 7.0)):
        m.add_cyl_x(552.0, 565.0, ly, 130.0, lr, lr, 12, MAT_GLASS)
    # Upper PNVS rotating pilot night-vision turret above nose
    m.add_cyl(512.0, 0.0, 164.0, 12.0, 12.0, 18.0, 12, MAT_METAL)
    m.add_sphere(514.0, 0.0, 174.0, 14.0, 12, 10, MAT_METAL)
    m.add_cyl_x(516.0, 530.0, 0.0, 174.0, 7.5, 7.5, 10, MAT_GLASS)

    # 4. Under-Chin 30mm M230 Chain Gun on Swivel Mount (X = +260..+470, Z = 56..96)
    m.add_cyl(335.0, 0.0, 86.0, 24.0, 22.0, 18.0, 14, MAT_METAL)  # Azimuth turret ring
    m.add_box(335.0, 0.0, 68.0, 56.0, 26.0, 28.0, MAT_METAL)       # Gun receiver housing
    m.add_cyl_x(355.0, 415.0, 0.0, 66.0, 6.2, 5.4, 10, MAT_METAL)  # Perforated barrel jacket
    m.add_cyl_x(415.0, 488.0, 0.0, 66.0, 3.2, 2.8, 10, MAT_METAL)  # 30mm M230 barrel
    m.add_cyl_x(486.0, 498.0, 0.0, 66.0, 4.0, 3.6, 10, MAT_METAL)  # Flash suppressor

    # 5. Twin Side Turbine Nacelles with IR Suppressor Exhausts (Y = ±78, Z = 228)
    for sy in (-1.0, 1.0):
        ny = sy * 82.0
        m.add_cyl_x(-95.0, 130.0, ny, 232.0, 34.0, 34.0, 16, MAT_ARMOR)
        # Forward circular air intake scoop + inner spinner nose
        m.add_hollow_tube(142.0, ny, 232.0, 31.0, 23.0, 42.0, 16, MAT_ARMOR)
        m.add_cyl_x(122.0, 152.0, ny, 232.0, 14.0, 4.0, 12, MAT_METAL)
        # Aft "Black Hole" IR suppressor baffled exhaust duct
        m.add_box(-128.0, ny, 232.0, 74.0, 46.0, 54.0, MAT_METAL, rz=sy * 12.0)
        m.add_hollow_tube(-156.0, ny, 234.0, 20.0, 15.0, 38.0, 12, MAT_METAL, ry=180.0, rz=sy * 18.0)

    # 6. Heavy Stub Weapon Wings (Y = -240..+240 = 4.80m span!) + 8 Hellfires + Twin 19-Tube Rocket Pods!
    for sy in (-1.0, 1.0):
        wing_pts = [
            (110.0, 18.0, sy *  68.0, 168.0, 10.0),
            ( 90.0, 12.0, sy * 222.0, 164.0,  7.0),
        ]
        m.add_airfoil_wing(wing_pts, MAT_ARMOR)
        # Wingtip ECM / chaff-flare endplate pod reaching exact Y = ±240.0 cm (4.80m!)
        m.add_box(55.0, sy * 232.0, 165.0, 118.0, 16.0, 24.0, MAT_ARMOR)
        m.add_box(116.0, sy * 232.0, 165.0, 10.0, 12.0, 16.0, MAT_GLASS)

        # Inner Pylon (Y = ±128): Twin 19-Tube M261 Hydra-70 Rocket Pod!
        iy = sy * 128.0
        m.add_box(58.0, iy, 150.0, 72.0, 10.0, 24.0, MAT_ARMOR)  # Pylon
        m.add_cyl_x(-30.0, 146.0, iy, 126.0, 21.0, 21.0, 18, MAT_ARMOR)  # Rocket pod body
        m.add_cyl_x(146.0, 168.0, iy, 126.0, 21.0, 18.0, 18, MAT_METAL)  # Front aerodynamic fairing ring
        # Recessed 19-tube launcher face (center + ring of 6 + outer ring of 12!)
        m.add_cyl_x(156.0, 170.0, iy, 126.0, 3.2, 3.2, 8, MAT_MISSILE)
        for ring_r, count in ((7.6, 6), (14.4, 12)):
            for k in range(count):
                ka = (2.0 * math.pi * k) / count
                ty = iy + math.cos(ka) * ring_r
                tz = 126.0 + math.sin(ka) * ring_r
                m.add_hollow_tube(160.0, ty, tz, 3.2, 2.2, 16.0, 8, MAT_METAL)
                m.add_cyl_x(154.0, 166.0, ty, tz, 1.8, 0.5, 8, MAT_MISSILE)

        # Outer Pylon (Y = ±192): M299 Quad-Rail Launcher carrying 4 Sculpted AGM-114 Hellfire ATGMs (= 8 total!)
        oy = sy * 192.0
        m.add_box(52.0, oy, 150.0, 72.0, 10.0, 22.0, MAT_ARMOR)  # Pylon
        m.add_box(48.0, oy, 124.0, 108.0, 24.0, 24.0, MAT_METAL) # M299 quad rail spine
        for dy in (-14.5, 14.5):
            for dz in (-12.5, 12.5):
                m.add_missile(62.0, oy + dy, 124.0 + dz, 162.0, 8.8, MAT_METAL, MAT_MISSILE, MAT_GLASS, fin_span=2.4)

    # 7. Main Rotor Mast Hub (mates cleanly with separate SM_WW3_HeliRotorBlades!)
    mx, mz = 45.0, 266.0
    m.add_cyl(mx, 0.0, mz + 10.0, 38.0, 32.0, 22.0, 16, MAT_ARMOR)     # Transmission cowling collar
    m.add_cyl(mx, 0.0, mz + 36.0, 14.0, 14.0, 46.0, 16, MAT_METAL)     # Main rotor shaft
    m.add_cyl(mx, 0.0, mz + 32.0, 26.0, 26.0, 8.0, 16, MAT_METAL)      # Lower swashplate
    m.add_cyl(mx, 0.0, mz + 44.0, 24.0, 24.0, 14.0, 16, MAT_METAL)     # Main rotor hub block
    m.add_sphere(mx, 0.0, mz + 56.0, 20.0, 14, 10, MAT_ARMOR, sz=0.55) # Hub aerodynamic dome cap
    for idx in range(4):
        yaw = idx * 90.0
        yr = math.radians(yaw)
        m.add_box(mx + math.cos(yr) * 28.0, math.sin(yr) * 28.0, mz + 44.0, 24.0, 14.0, 10.0, MAT_METAL, rz=yaw)

    # 8. Wheeled Tail-Dragger Landing Gear Resting Cleanly at Z = 0.0!
    for sy in (-1.0, 1.0):
        # Trailing-arm main gear strut + oleo shock piston + tire at Z=0 (radius 26 cm -> center Z=26.0)
        m.add_strut((215.0, sy * 62.0, 96.0), (150.0, sy * 92.0, 26.0), 6.5, 5.5, 10, MAT_METAL)
        m.add_strut((188.0, sy * 68.0, 114.0), (160.0, sy * 88.0, 42.0), 4.5, 4.0, 8, MAT_METAL)
        m.add_wheel(150.0, sy * 102.0, 26.0, 26.0, 18.0, sy, MAT_METAL, MAT_ARMOR, segs=20, lugs=10)
    # Tailwheel strut & wheel resting at Z = 0.0 (X = -565, radius 15 cm -> center Z = 15.0)
    m.add_strut((-555.0, 0.0, 134.0), (-568.0, 0.0, 15.0), 5.0, 4.0, 8, MAT_METAL)
    m.add_strut((-520.0, 0.0, 138.0), (-564.0, 0.0, 38.0), 3.5, 3.0, 8, MAT_METAL)
    m.add_wheel(-568.0, 0.0, 15.0, 15.0, 12.0, 1.0, MAT_METAL, MAT_ARMOR, segs=16, lugs=6)

    # 9. Swept Tail Boom, Horizontal Stabilator, Vertical Tail Fin & 4-Blade X-Tail Rotor (X = -820..-120, Z_max = 385 cm!)
    boom_stations = [
        (-610.0, body_ring(14.0, 18.0, 11.0, 132.0, 146.0, 178.0, 198.0)),
        (-360.0, body_ring(26.0, 32.0, 22.0, 124.0, 142.0, 188.0, 218.0)),
        (-130.0, body_ring(50.0, 60.0, 42.0, 110.0, 136.0, 198.0, 254.0)),
    ]
    m.add_loft_x(boom_stations, MAT_ARMOR, cap_start=True, cap_end=True, smooth=False)
    # Swept vertical tail fin reaching Z = 355 cm + tail rotor reaching exact Z = 385.0 cm!
    vfin_pts = [
        (-545.0, -675.0, 0.0, 186.0, 9.0),
        (-645.0, -775.0, 0.0, 345.0, 5.5),
    ]
    m.add_airfoil_wing(vfin_pts, MAT_ARMOR)
    # Low-mounted horizontal stabilator (X = -760..-660, Y = ±148)
    for sy in (-1.0, 1.0):
        hstab = [
            (-645.0, -735.0, sy *  16.0, 156.0, 6.0),
            (-675.0, -750.0, sy * 148.0, 160.0, 4.0),
        ]
        m.add_airfoil_wing(hstab, MAT_ARMOR)
    # Port-side 4-blade scissors X-pattern tail rotor (center X=-725, Y=-24, Z=315, blade radius=70 -> top Z=385 cm!)
    m.add_cyl_y(-725.0, -34.0, -4.0, 315.0, 12.0, 12.0, 12, MAT_METAL)
    for ang_deg in (30.0, 90.0, 210.0, 270.0):
        ar = math.radians(ang_deg)
        bx = -725.0 + math.cos(ar) * 38.0
        bz = 315.0 + math.sin(ar) * 38.0
        m.add_box(bx, -32.0, bz, 66.0, 3.0, 11.0, MAT_METAL, ry=-ang_deg)
    # Compact rear tail fin RWR/IRCM pod fairing (X = -815..-755 -> total length ~13.80m!)
    m.add_frustum(-785.0, 0.0, 326.0, 60.0, 14.0, 52.0, 11.0, 18.0, MAT_ARMOR)

    return m.finalize(bpy, "SM_WW3_Unit_Gunship_HD", mats)


# ==============================================================================
# UNIT 3: SM_WW3_Unit_Destroyer_HD (~28.00m x 5.20m x 8.80m)
# ==============================================================================
def build_destroyer_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Aegis guided-missile destroyer (Arleigh Burke / Type 055 silhouette)."""
    MAT_HULL, MAT_METAL, MAT_GLASS, MAT_RADAR = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_DestroyerHull", (0.41, 0.44, 0.47, 1.0), 0.24, 0.50, 0.48),
        ("Mat_DarkMetal",     (0.14, 0.15, 0.16, 1.0), 0.84, 0.38, 0.58),
        ("Mat_GlassCanopy",   (0.05, 0.13, 0.18, 1.0), 0.42, 0.08, 0.88),
        ("Mat_RadarPanel",    (0.64, 0.61, 0.52, 1.0), 0.28, 0.38, 0.52),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Sharp Flared Stealth Bow Hull with Knuckle Chine & Transom Stern (X = -1400..+1400 = 28.0m, Y = ±260 = 5.20m!)
    def hull_ring(y_wl: float, y_knuckle: float, y_deck: float, z_wl: float, z_knuckle: float, z_deck: float):
        return [
            (0.0,       z_wl),
            (y_wl,      z_wl),
            (y_knuckle, z_knuckle),
            (y_deck,    z_deck),
            (-y_deck,   z_deck),
            (-y_knuckle, z_knuckle),
            (-y_wl,     z_wl),
        ]

    hull_stations = [
        (-1400.0, hull_ring(176.0, 204.0, 198.0, 0.0,  92.0, 190.0)),  # Transom stern
        (-1020.0, hull_ring(208.0, 234.0, 228.0, 0.0, 102.0, 196.0)),  # Flight deck beam
        ( -450.0, hull_ring(236.0, 260.0, 250.0, 0.0, 114.0, 208.0)),  # Max beam midships (5.20m!)
        (  250.0, hull_ring(220.0, 248.0, 240.0, 0.0, 124.0, 224.0)),  # Forward midships
        (  760.0, hull_ring(136.0, 178.0, 186.0, 0.0, 144.0, 248.0)),  # Flared VLS foredeck
        ( 1140.0, hull_ring( 54.0,  92.0, 116.0, 0.0, 168.0, 274.0)),  # Flared hurricane bow shoulder
        ( 1400.0, hull_ring(  1.0,   1.2,   1.5, 0.0, 196.0, 304.0)),  # Sharp raked clipper bow tip!
    ]
    m.add_loft_x(hull_stations, MAT_HULL, cap_start=True, cap_end=True, smooth=False)

    # Dark non-skid weather deck inlay, transom stern wake plate & anchor pockets
    m.add_box(-1402.0, 0.0, 92.0, 8.0, 340.0, 96.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(1120.0, sy * 104.0, 212.0, 32.0, 16.0, 26.0, MAT_METAL)  # Anchor hawse pockets
        # Deck wave-break coaming & mooring bollards
        for bx in (-1340.0, -980.0, 920.0, 1180.0):
            m.add_cyl(float(bx), sy * 155.0, 245.0 if bx > 0 else 206.0, 7.0, 7.0, 18.0, 8, MAT_METAL)

    # 2. Forward 127mm/54 (5-inch) Mk 45 Stealth Naval Gun Turret (X = +940)
    gx = 940.0
    gz = 258.0
    m.add_cyl(gx, 0.0, gz + 6.0, 68.0, 66.0, 16.0, 16, MAT_METAL)  # Barbette ring
    m.add_frustum(gx - 8.0, 0.0, gz + 12.0, 138.0, 118.0, 96.0, 86.0, 68.0, MAT_HULL)
    m.add_frustum(gx + 54.0, 0.0, gz + 12.0, 56.0, 76.0, 26.0, 48.0, 58.0, MAT_HULL)
    m.add_box(gx + 68.0, 0.0, gz + 48.0, 18.0, 24.0, 24.0, MAT_METAL)
    m.add_cyl(gx + 168.0, 0.0, gz + 62.0, 6.2, 4.4, 210.0, 12, MAT_METAL, ry=82.0)  # 127mm/54 barrel
    m.add_cyl(gx + 268.0, 0.0, gz + 76.0, 7.2, 6.8, 16.0, 12, MAT_METAL, ry=82.0)   # Muzzle collar

    # 3. Recessed 32-Cell Mk 41 VLS Missile Deck Hatches (4 rows x 8 cols = 32 cells! X = +540..+780)
    m.add_frustum(660.0, 0.0, 238.0, 236.0, 196.0, 224.0, 184.0, 26.0, MAT_METAL)
    for r_i in range(8):
        vx = 568.0 + r_i * 26.0
        for c_i in range(4):
            vy = -63.0 + c_i * 42.0
            m.add_box(vx, vy, 265.0, 20.0, 34.0, 5.0, MAT_HULL)
            m.add_box(vx, vy, 268.0, 14.0, 26.0, 3.0, MAT_METAL)

    # 4. Angled Octagonal Aegis Bridge Superstructure + 4 Octagonal SPY Phased-Array Radar Faces
    # Lower forward superstructure tier (X = +60..+500, Z = 216..375)
    m.add_frustum(280.0, 0.0, 216.0, 440.0, 340.0, 400.0, 304.0, 160.0, MAT_HULL)
    # Octagonal Aegis Deckhouse Tier with 4 Canted SPY Radar Faces (X = +170..+430, Z = 372..535)
    oct_pts_bot = [(428.0, 74.0), (362.0, 144.0), (228.0, 144.0), (168.0, 74.0),
                   (168.0, -74.0), (228.0, -144.0), (362.0, -144.0), (428.0, -74.0)]
    m.add_polygon_prism(oct_pts_bot, 372.0, 510.0, MAT_HULL)
    # 4 Flat Octagonal AN/SPY-1D / SPY-6 Phased-Array Radar Panels on the 4 angled corners!
    for cx_r, cy_r, rz_deg in ((396.0, 110.0, 46.0), (396.0, -110.0, -46.0), (196.0, 110.0, 134.0), (196.0, -110.0, -134.0)):
        # Bezel frame + octagonal/chamfered tan-grey radar panel
        m.add_box(cx_r, cy_r, 438.0, 10.0, 96.0, 96.0, MAT_METAL, rz=rz_deg)
        ar = math.radians(rz_deg)
        m.add_box(cx_r + math.cos(ar) * 5.0, cy_r + math.sin(ar) * 5.0, 438.0, 6.0, 82.0, 82.0, MAT_RADAR, rz=rz_deg)
        m.add_box(cx_r + math.cos(ar) * 5.5, cy_r + math.sin(ar) * 5.5, 438.0, 6.0, 56.0, 92.0, MAT_RADAR, rz=rz_deg)
        m.add_box(cx_r + math.cos(ar) * 5.5, cy_r + math.sin(ar) * 5.5, 438.0, 6.0, 92.0, 56.0, MAT_RADAR, rz=rz_deg)

    # Wrap-Around Recessed Bridge Windows & Bridge Wings (X = +360..+465, Z = 508..576)
    m.add_frustum(365.0, 0.0, 508.0, 210.0, 260.0, 188.0, 236.0, 68.0, MAT_HULL)
    m.add_box(458.0, 0.0, 542.0, 10.0, 198.0, 28.0, MAT_GLASS, ry=-12.0)  # Forward panoramic bridge windows
    for my in (-68.0, 0.0, 68.0):
        m.add_box(460.0, float(my), 542.0, 12.0, 8.0, 30.0, MAT_HULL, ry=-12.0)
    for sy in (-1.0, 1.0):
        m.add_box(392.0, sy * 118.0, 542.0, 120.0, 10.0, 26.0, MAT_GLASS, rx=sy * 12.0)
        # Bridge wing sponsons
        m.add_box(412.0, sy * 144.0, 514.0, 56.0, 54.0, 16.0, MAT_HULL)
        m.add_box(412.0, sy * 168.0, 526.0, 54.0, 6.0, 14.0, MAT_HULL)
    # Mk 99 illuminator radar directors atop bridge roof
    for sy in (-1.0, 1.0):
        m.add_cyl(335.0, sy * 54.0, 588.0, 16.0, 14.0, 24.0, 12, MAT_METAL)
        m.add_cyl(345.0, sy * 54.0, 610.0, 22.0, 18.0, 12.0, 14, MAT_RADAR, ry=78.0)

    # 5. Aft Superstructure, Twin Raked Stealth Exhaust Funnels & Helicopter Hangar (X = -860..+60)
    m.add_frustum(-410.0, 0.0, 204.0, 880.0, 344.0, 820.0, 302.0, 154.0, MAT_HULL)
    # Twin raked stealth exhaust funnels (Forward funnel X=+15, Aft funnel X=-370)
    for fx in (15.0, -370.0):
        m.add_frustum(fx, 0.0, 354.0, 174.0, 162.0, 134.0, 126.0, 118.0, MAT_HULL, ry=-10.0)
        m.add_box(fx - 10.0, 0.0, 474.0, 126.0, 118.0, 12.0, MAT_METAL, ry=-10.0)
        for sy in (-1.0, 1.0):
            m.add_hollow_tube(fx - 12.0, sy * 28.0, 482.0, 22.0, 17.0, 28.0, 12, MAT_METAL, ry=-90.0)

    # 6. Twin Harpoon / Anti-Ship Quad Box Launchers Amidships (X = -175, Y = ±118, Z = 368..436)
    for sy in (-1.0, 1.0):
        m.add_box(-175.0, sy * 116.0, 366.0, 110.0, 68.0, 18.0, MAT_METAL)
        for dy in (-18.0, 18.0):
            for dz in (-14.0, 14.0):
                m.add_cyl(-175.0, sy * 116.0 + dy, 404.0 + dz, 11.5, 11.5, 148.0, 12, MAT_HULL,
                          ry=72.0, rz=sy * 18.0)
                m.add_cyl(-108.0, sy * 116.0 + dy, 424.0 + dz, 11.5, 10.0, 12.0, 12, MAT_METAL,
                          ry=72.0, rz=sy * 18.0)

    # 7. Fore & Aft Phalanx CIWS Domes (Fore at X=+505 Z=376; Aft atop hangar at X=-740 Z=358)
    for cx_c, cz_c in ((505.0, 376.0), (-740.0, 358.0)):
        m.add_cyl(cx_c, 0.0, cz_c + 12.0, 38.0, 34.0, 24.0, 14, MAT_METAL)
        m.add_cyl(cx_c, 0.0, cz_c + 44.0, 26.0, 26.0, 42.0, 16, MAT_RADAR)
        m.add_sphere(cx_c, 0.0, cz_c + 66.0, 26.0, 16, 10, MAT_RADAR)  # Characteristic Phalanx white radome
        m.add_cyl_x(cx_c + 16.0, cx_c + 86.0, 0.0, cz_c + 34.0, 6.5, 5.5, 10, MAT_METAL)  # 20mm Vulcan Gatling

    # 8. Tall Lattice / Stealth Radar Mast Reaching Z = 880 cm (8.80m!) (X = +225, Z = 530..880)
    # Angled main stealth mast pylon + lattice truss struts
    m.add_frustum(225.0, 0.0, 510.0, 132.0, 118.0, 64.0, 64.0, 220.0, MAT_HULL, ry=-8.0)
    # Upper lattice steel tower from Z=720 to Z=848
    for sy in (-1.0, 1.0):
        for sx_o in (-22.0, 22.0):
            m.add_strut((212.0 + sx_o, sy * 26.0, 720.0), (206.0 + sx_o * 0.6, sy * 16.0, 848.0), 3.4, 2.8, 6, MAT_METAL)
        m.add_strut((190.0, sy * 26.0, 720.0), (220.0, sy * 16.0, 848.0), 2.4, 2.2, 6, MAT_METAL)
    # Yardarm comms spars + SPS-67 surface-search radar bar + TACAN top spire reaching Z=880 cm!
    m.add_box(212.0, 0.0, 745.0, 14.0, 196.0, 10.0, MAT_METAL)
    m.add_box(236.0, 0.0, 745.0, 22.0, 142.0, 16.0, MAT_RADAR, rz=22.0)  # Rotating X-band radar bar
    m.add_box(206.0, 0.0, 848.0, 32.0, 44.0, 12.0, MAT_METAL)
    m.add_cyl(206.0, 0.0, 868.0, 3.8, 1.2, 24.0, 8, MAT_METAL)          # Top TACAN mast tip = exact Z=880.0 cm!
    # Twin spherical SATCOM radomes atop aft deckhouse
    for sy in (-1.0, 1.0):
        m.add_cyl(-245.0, sy * 88.0, 366.0, 24.0, 22.0, 22.0, 14, MAT_METAL)
        m.add_sphere(-245.0, sy * 88.0, 398.0, 32.0, 16, 12, MAT_RADAR)

    # 9. Helicopter Hangar Doors & Aft Flight Deck with Safety Rails (X = -1390..-840)
    # Recessed dual hangar bay doors facing aft (-X)
    for sy in (-1.0, 1.0):
        m.add_box(-846.0, sy * 68.0, 276.0, 14.0, 102.0, 114.0, MAT_METAL)
    # Flight deck non-skid surface & helipad landing circle
    m.add_box(-1120.0, 0.0, 198.0, 520.0, 340.0, 6.0, MAT_METAL)
    ring_segs = 24
    for i in range(ring_segs):
        a0 = (2.0 * math.pi * i) / ring_segs
        a1 = (2.0 * math.pi * (i + 1)) / ring_segs
        p0 = (-1125.0 + math.cos(a0) * 124.0, math.sin(a0) * 124.0, 202.0)
        p1 = (-1125.0 + math.cos(a1) * 124.0, math.sin(a1) * 124.0, 202.0)
        m.add_strut(p0, p1, 3.0, 3.0, 6, MAT_RADAR)
    # Flight deck perimeter safety rails (port, starboard & stern)
    for sy in (-1.0, 1.0):
        for rx_p in range(-1375, -850, 85):
            m.add_cyl(float(rx_p), sy * 184.0, 222.0, 2.2, 2.2, 48.0, 6, MAT_METAL)
        m.add_strut((-1375.0, sy * 184.0, 244.0), (-865.0, sy * 184.0, 244.0), 2.0, 2.0, 6, MAT_METAL)
        m.add_strut((-1375.0, sy * 184.0, 224.0), (-865.0, sy * 184.0, 224.0), 1.6, 1.6, 6, MAT_METAL)
    for ry_p in (-160.0, -80.0, 0.0, 80.0, 160.0):
        m.add_cyl(-1375.0, float(ry_p), 220.0, 2.2, 2.2, 48.0, 6, MAT_METAL)
    m.add_strut((-1375.0, -184.0, 244.0), (-1375.0, 184.0, 244.0), 2.0, 2.0, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_Destroyer_HD", mats)


# ==============================================================================
# UNIT 4: SM_WW3_Unit_IFV_HD (~6.85m x 3.25m x 2.90m)
# ==============================================================================
def build_ifv_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern tracked infantry fighting vehicle (M2A3 Bradley / BMP-3 / Puma silhouette)."""
    MAT_ARMOR, MAT_METAL, MAT_GLASS, MAT_TRACK = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_IfvArmor",    (0.35, 0.36, 0.27, 1.0), 0.22, 0.56, 0.46),
        ("Mat_DarkMetal",   (0.12, 0.13, 0.14, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassCanopy", (0.06, 0.14, 0.17, 1.0), 0.40, 0.08, 0.88),
        ("Mat_RubberTrack", (0.09, 0.09, 0.10, 1.0), 0.05, 0.88, 0.22),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # 1. Sloped Armored Hull, Rear Troop Ramp & Roof Hatches (X = -342.5..+342.5 = 6.85m!)
    hull_profile = [
        (-336.0,  46.0),
        ( 268.0,  46.0),
        ( 342.5, 102.0),  # Sharp armored nose beak (X = +342.5)
        ( 218.0, 166.0),  # Sloped upper glacis
        ( 155.0, 178.0),  # Driver & powerpack roof
        (-322.0, 178.0),  # Troop compartment roof
        (-342.5, 152.0),  # Sloped rear upper stern (X = -342.5)
    ]
    m.add_extrude_xz(hull_profile, 0.0, 224.0, MAT_ARMOR)

    # Upper sloped sponson hull shoulders above tracks (Y = ±148)
    for sy in (-1.0, 1.0):
        m.add_frustum(-35.0, sy * 124.0, 114.0, 610.0, 68.0, 585.0, 52.0, 62.0, MAT_ARMOR)
    # Front glacis ERA tiles + tow shackles + brush-guarded headlights
    for ty_e in (-66.0, -22.0, 22.0, 66.0):
        m.add_box(274.0, ty_e, 144.0, 74.0, 38.0, 12.0, MAT_ARMOR, ry=27.0)
    for sy in (-1.0, 1.0):
        m.add_box(316.0, sy * 122.0, 134.0, 22.0, 24.0, 18.0, MAT_METAL)
        m.add_box(328.0, sy * 122.0, 134.0, 6.0, 16.0, 12.0, MAT_GLASS)  # Headlight
        m.add_box(320.0, sy * 88.0, 86.0, 24.0, 12.0, 14.0, MAT_METAL)   # Tow shackle

    # Driver hatch & 3 recessed vision periscopes + engine cooling louver deck
    m.add_cyl(142.0, 66.0, 180.0, 28.0, 26.0, 8.0, 12, MAT_ARMOR)
    for pa in (-24.0, 0.0, 24.0):
        pr = math.radians(pa)
        m.add_box(170.0 + math.cos(pr) * 8.0, 66.0 + math.sin(pr) * 20.0, 186.0, 10.0, 14.0, 8.0, MAT_GLASS, rz=pa)
    m.add_box(148.0, -48.0, 180.0, 96.0, 74.0, 5.0, MAT_METAL)  # Powerpack radiator grille
    # Rear troop hatches & hydraulic troop ramp (-X)
    for sy in (-1.0, 1.0):
        m.add_box(-245.0, sy * 48.0, 180.0, 58.0, 48.0, 7.0, MAT_ARMOR)
    m.add_box(-334.0, 0.0, 114.0, 18.0, 134.0, 96.0, MAT_ARMOR, ry=-12.0)  # Hinged rear troop ramp
    m.add_box(-342.0, -28.0, 112.0, 6.0, 56.0, 76.0, MAT_METAL, ry=-12.0)  # Embedded troop door relief
    for rz_rib in (82.0, 112.0, 142.0):
        m.add_box(-338.0, 32.0, rz_rib, 10.0, 54.0, 8.0, MAT_METAL, ry=-12.0)

    # 2. Heavy Reactive ERA Side-Skirt Armor Tiles (Y = ±162.5 = 3.25m total width!)
    for sy in (-1.0, 1.0):
        # Backing heavy side-skirt plate
        m.add_box(-16.0, sy * 150.0, 88.0, 616.0, 10.0, 68.0, MAT_ARMOR)
        # 2 rows x 9 columns of beveled ERA reactive armor tile bricks!
        for c_i in range(9):
            tx = -266.0 + c_i * 62.0
            for rz_tile in (74.0, 106.0):
                m.add_box(tx, sy * 158.0, rz_tile, 54.0, 9.0, 26.0, MAT_ARMOR)
                m.add_box(tx, sy * 161.0, rz_tile, 46.0, 3.0, 20.0, MAT_METAL)  # Tile bezel/bolt line

    # 3. Twin Armored Tracks with 6 Road Wheels, Drive Sprockets & Articulated Track Pads at Z = 0.0!
    road_xs = [-214.0, -130.0, -46.0, 38.0, 122.0, 206.0]
    sprocket_x, sprocket_z, sprocket_r = 286.0, 74.0, 33.0
    idler_x, idler_z, idler_r = -292.0, 72.0, 31.0
    wheel_r = 32.0  # Bottom of bottom track pad = 0.0 cm -> wheel center at Z = 32 + 4.5 = 36.5 cm!
    wheel_z = 36.5

    for sy in (-1.0, 1.0):
        ty = sy * 124.0
        # 6 Dual Road Wheels
        for rx_w in road_xs:
            m.add_wheel(rx_w, ty, wheel_z, wheel_r, 38.0, sy, MAT_TRACK, MAT_METAL, segs=18, lugs=8)
        # Front toothed drive sprocket + rear idler wheel + 3 return rollers
        m.add_wheel(sprocket_x, ty, sprocket_z, sprocket_r, 36.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=12)
        m.add_wheel(idler_x, ty, idler_z, idler_r, 34.0, sy, MAT_METAL, MAT_METAL, segs=16, lugs=8)
        for rr_x in (-155.0, 0.0, 155.0):
            m.add_cyl(rr_x, ty, 102.0, 10.0, 10.0, 32.0, 10, MAT_METAL, rx=90.0)

        # Track loop path resting flush at Z = 0.0 cm!
        track_pts = [
            (-222.0, 4.5), (214.0, 4.5),                   # Bottom ground contact run (pad bottom = 0.0!)
            (286.0, 38.0), (318.0, 74.0), (286.0, 108.0),  # Sprocket wrap
            (155.0, 112.0), (0.0, 112.0), (-155.0, 112.0), # Top run
            (-292.0, 104.0), (-322.0, 72.0), (-292.0, 40.0),  # Idler wrap
        ]
        n_tp = len(track_pts)
        for i in range(n_tp):
            x0, z0 = track_pts[i]
            x1, z1 = track_pts[(i + 1) % n_tp]
            dx, dz = x1 - x0, z1 - z0
            seg_len = math.hypot(dx, dz)
            n_pads = max(2, int(round(seg_len / 22.0)))
            ang = math.degrees(math.atan2(dz, dx))
            for k in range(n_pads):
                t = (k + 0.5) / n_pads
                px = x0 + dx * t
                pz = z0 + dz * t
                m.add_box(px, ty, pz, (seg_len / n_pads) * 0.88, 44.0, 9.0, MAT_TRACK, ry=-ang)

    # 4. Sculpted Offset Armored Turret + 25/30mm Bushmaster + Twin TOW Launcher + 8 Smoke Tubes + CITV
    tx, ty_tur = -18.0, -8.0
    m.add_cyl(tx, ty_tur, 180.0, 96.0, 96.0, 10.0, 20, MAT_METAL)  # Turret ring
    # Faceted sloped armored turret body
    m.add_frustum(tx - 6.0, ty_tur, 184.0, 206.0, 184.0, 172.0, 152.0, 56.0, MAT_ARMOR)
    m.add_frustum(tx + 96.0, ty_tur, 184.0, 62.0, 136.0, 32.0, 104.0, 52.0, MAT_ARMOR)
    # Rear turret bustle stowage basket & armored ammo rack
    m.add_box(tx - 122.0, ty_tur, 212.0, 64.0, 144.0, 38.0, MAT_ARMOR)
    m.add_box(tx - 156.0, ty_tur, 212.0, 14.0, 136.0, 34.0, MAT_METAL)

    # 25mm/30mm Bushmaster Autocannon Barrel + Fluted Cooling Ribs + Coaxial MG
    gx_t, gz_t = tx + 114.0, 212.0
    m.add_box(gx_t, ty_tur, gz_t, 36.0, 46.0, 34.0, MAT_METAL)         # Armored gun mantlet
    m.add_cyl_x(gx_t + 16.0, gx_t + 96.0, ty_tur, gz_t, 8.2, 6.8, 12, MAT_METAL)  # Heavy barrel shroud
    # Fluted Bushmaster barrel ribs
    for rib_x in (gx_t + 104.0, gx_t + 124.0, gx_t + 144.0, gx_t + 164.0):
        m.add_cyl_x(rib_x, rib_x + 8.0, ty_tur, gz_t, 5.2, 5.2, 10, MAT_METAL)
    m.add_cyl_x(gx_t + 94.0, gx_t + 228.0, ty_tur, gz_t, 4.0, 3.4, 12, MAT_METAL)   # Main 30mm barrel (out to X=+324)
    m.add_cyl_x(gx_t + 228.0, gx_t + 244.0, ty_tur, gz_t, 5.6, 5.0, 10, MAT_METAL)  # Slotted muzzle brake
    m.add_cyl_x(gx_t + 14.0, gx_t + 74.0, ty_tur + 16.0, gz_t - 4.0, 2.2, 2.0, 8, MAT_METAL)  # Coax 7.62mm MG

    # Side-Mounted Twin TOW / Kornet ATGM Launcher Box (port/left side of turret)
    ly_tow = ty_tur + 102.0
    m.add_box(tx - 6.0, ly_tow - 12.0, 210.0, 32.0, 22.0, 24.0, MAT_METAL)  # Elevation pivot arm
    m.add_box(tx + 4.0, ly_tow + 6.0, 216.0, 146.0, 46.0, 34.0, MAT_ARMOR, ry=-8.0)  # Armored twin pod
    for dy_tube in (-11.0, 11.0):
        m.add_hollow_tube(tx + 72.0, ly_tow + 6.0 + dy_tube, 224.0, 9.5, 7.0, 22.0, 12, MAT_METAL, ry=-8.0)
        m.add_cyl_x(tx + 66.0, tx + 80.0, ly_tow + 6.0 + dy_tube, 224.0, 6.2, 2.0, 10, MAT_ARMOR)

    # 8-Tube Smoke Grenade Dischargers (2 clusters x 4 tubes on turret front cheeks!)
    for sy in (-1.0, 1.0):
        cy_s = ty_tur + sy * 64.0
        m.add_box(tx + 74.0, cy_s, 206.0, 22.0, 20.0, 18.0, MAT_METAL, rz=sy * 18.0)
        for ti in range(4):
            ang_z = sy * (10.0 + ti * 11.0)
            m.add_cyl(tx + 88.0, cy_s + sy * (ti - 1.5) * 4.2, 210.0 + (ti % 2) * 5.0,
                      3.4, 3.4, 24.0, 8, MAT_METAL, ry=68.0, rz=ang_z)

    # Panoramic CITV Thermal Sight + Gunner Primary Sight + Commander Cupola + Whip Antennas (Z_max = 290 cm!)
    # Gunner ISU armored sight box
    m.add_box(tx + 56.0, ty_tur - 38.0, 250.0, 42.0, 34.0, 26.0, MAT_ARMOR)
    m.add_box(tx + 76.0, ty_tur - 38.0, 250.0, 6.0, 24.0, 16.0, MAT_GLASS)
    # Commander cupola + panoramic CITV thermal sight dome
    m.add_cyl(tx - 26.0, ty_tur - 34.0, 246.0, 34.0, 32.0, 16.0, 14, MAT_ARMOR)
    m.add_cyl(tx - 6.0, ty_tur + 32.0, 256.0, 20.0, 19.0, 32.0, 14, MAT_ARMOR)   # Panoramic CITV housing
    m.add_box(tx + 12.0, ty_tur + 32.0, 260.0, 8.0, 22.0, 16.0, MAT_GLASS)        # CITV thermal optic lens
    # Whip comms antennas reaching exact Z = 290.0 cm (2.90m!)
    m.add_cyl(tx - 118.0, ty_tur + 52.0, 240.0, 5.0, 4.0, 18.0, 8, MAT_METAL)
    m.add_strut((tx - 118.0, ty_tur + 52.0, 248.0), (tx - 124.0, ty_tur + 54.0, 290.0), 1.6, 0.6, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_IFV_HD", mats)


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


def _fresh_reimport_verify(bpy, out_path: Path, expected_mats: Sequence[str], min_tris: int = 3501) -> Dict[str, object]:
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
        len(all_slot_names) != 4
        or missing_mats
        or empty_slots
        or not uv_ok
        or abs(z_min) > 0.001
        or total_tris < min_tris
        or size_bytes <= 4096
    ):
        raise RuntimeError(
            f"Re-import validation failed for {out_path.name}: "
            f"slots={all_slot_names}, missing={missing_mats}, empty={empty_slots}, "
            f"z_min={z_min}, tris={total_tris}, uv_bounds={uv_bounds}, bytes={size_bytes}"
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

    specs: List[Tuple[str, Callable, List[str]]] = [
        (
            "SM_WW3_Unit_StealthJet_HD",
            lambda: build_stealth_jet_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_JetAirframe", "Mat_DarkMetal", "Mat_GlassCanopy", "Mat_MissileWhite"],
        ),
        (
            "SM_WW3_Unit_Gunship_HD",
            lambda: build_gunship_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_GunshipArmor", "Mat_DarkMetal", "Mat_GlassCanopy", "Mat_MissileWhite"],
        ),
        (
            "SM_WW3_Unit_Destroyer_HD",
            lambda: build_destroyer_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_DestroyerHull", "Mat_DarkMetal", "Mat_GlassCanopy", "Mat_RadarPanel"],
        ),
        (
            "SM_WW3_Unit_IFV_HD",
            lambda: build_ifv_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_IfvArmor", "Mat_DarkMetal", "Mat_GlassCanopy", "Mat_RubberTrack"],
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(bpy, out_path, expected_mats, min_tris=3501)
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
    report_path = out_dir / "cycle5_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle5Units] Built & re-import verified {len(results)}/4 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
