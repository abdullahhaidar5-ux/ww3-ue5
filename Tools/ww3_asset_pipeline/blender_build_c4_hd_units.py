#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 4 Hyper-Realistic Combat Unit Replacement Builder (Blender 5.3.1)
======================================================================================
Builds and exports 4 crisp, real-world-proportioned, Smart-UV-mapped PBR `.glb`
replacement meshes into C:\\WW3_Build\\_Staging\\Converted\\Cycle4_Units\\:

  1. SM_WW3_Unit_SAMLauncher_HD.glb (~7.80m x 2.75m x 3.85m, +X forward, Z=0 grounded)
     - Armored sloped forward 8x8 heavy chassis & crew cab with recessed bulletproof
       windshield & roof hatch, 8 detailed knobby off-road heavy tires with deep rims
       resting flush at Z=0, 4 deployed hydraulic outrigger stabilizer pads, rotating
       rear AESA fire-control radar mast, and a 4-tube elevated (38-deg) armored
       cylindrical SAM missile canister pod with visible flared nose cones.
     - 4 Material Slots: Mat_SamArmor, Mat_DarkMetal, Mat_GlassDark, Mat_RubberTire.

  2. SM_WW3_Unit_MLRS_HD.glb (~7.20m x 2.55m x 3.15m, +X forward, Z=0 grounded)
     - Armored cab with sloped nose, radiator grille, headlights & twin mirrors,
       6 detailed heavy tires resting at Z=0, side storage lockers & blast shield, and
       an elevated (32-deg) armored 6-tube rectangular MLRS rocket pod with recessed
       launch tubes & visible rocket warhead tips.
     - 4 Material Slots: Mat_MlrsArmor, Mat_DarkMetal, Mat_GlassDark, Mat_RubberTire.

  3. SM_WW3_Unit_MissileBoat_HD.glb (~14.80m x 3.85m x 4.70m, +X forward, Z=0 grounded)
     - Sharp faceted radar-absorbing stealth V-hull with flared bow & transom wake
       stern, angled stealth bridge superstructure with recessed wrap-around tinted
       windows, forward 57mm stealth-cupola naval gun turret, twin angled 4-cell
       anti-ship missile box launchers amidships, masthead phased-array radar &
       satcom domes, and aft helipad/deck rails.
     - 4 Material Slots: Mat_NavalHull, Mat_DarkMetal, Mat_GlassDark, Mat_RadarPanel.

  4. SM_WW3_Unit_RadarSite_HD.glb (~5.60m x 5.60m x 8.80m, +X forward, Z=0 grounded)
     - Heavy reinforced concrete hexagonal blast-wall revetment base resting at Z=0,
       armored rectangular radar operations shelter with cooling louvers & side door,
       generator unit, tall steel lattice pedestal tower, and a large canted
       octagonal AESA phased-array radar panel with back structural truss & twin
       whip comms antennas.
     - 4 Material Slots: Mat_ConcreteBase, Mat_RadarPanel, Mat_DarkMetal, Mat_SamArmor.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\blender_build_c4_hd_units.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle4_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 4 HD combat unit replacement GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle4_Units GLBs.")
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


class UnitModeler:
    """Centimeter-space procedural bmesh builder with lofting, extrusions, tubes, and Smart UVs."""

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
        try:
            f_bot = self.bm.faces.new(list(reversed(bot_v)))
            f_bot.material_index = mat_idx
            f_bot.smooth = smooth
        except ValueError:
            pass
        try:
            f_top = self.bm.faces.new(top_v)
            f_top.material_index = mat_idx
            f_top.smooth = smooth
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
        try:
            f1 = self.bm.faces.new(list(reversed(pos_v)))
            f1.material_index = mat_idx
            f1.smooth = smooth
        except ValueError:
            pass
        try:
            f2 = self.bm.faces.new(neg_v)
            f2.material_index = mat_idx
            f2.smooth = smooth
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

    def add_loft_x(
        self, stations: Sequence[Tuple[float, Sequence[Tuple[float, float]]]],
        mat_idx: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = False,
    ) -> None:
        """Loft a closed ring of (Y, Z) points across multiple X stations."""
        rings = []
        for x_pos, ring_yz in stations:
            rings.append([self.bm.verts.new((x_pos, py, pz)) for py, pz in ring_yz])
        n = len(rings[0])
        for s in range(len(rings) - 1):
            r0, r1 = rings[s], rings[s + 1]
            for i in range(n):
                j = (i + 1) % n
                verts = [r0[i], r0[j], r1[j], r1[i]]
                # Deduplicate degenerate bow tip vertices if collapsed
                uniq = []
                for v in verts:
                    if v not in uniq:
                        uniq.append(v)
                if len(uniq) >= 3:
                    try:
                        f = self.bm.faces.new(uniq)
                        f.material_index = mat_idx
                        f.smooth = smooth
                    except ValueError:
                        pass
        if cap_start:
            uniq0 = []
            for v in reversed(rings[0]):
                if v not in uniq0:
                    uniq0.append(v)
            if len(uniq0) >= 3:
                try:
                    f = self.bm.faces.new(uniq0)
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass
        if cap_end:
            uniq1 = []
            for v in rings[-1]:
                if v not in uniq1:
                    uniq1.append(v)
            if len(uniq1) >= 3:
                try:
                    f = self.bm.faces.new(uniq1)
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass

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
        """Create an open-front cylindrical/polygonal launch tube sleeve with real inner recess."""
        hx = length * 0.5
        # Tube axis along local X: rear at -hx (closed), front at +hx (open recessed lip)
        outer_r, outer_f, inner_f, inner_b = [], [], [], []
        back_depth = max(length * 0.65, length - 45.0)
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
        # Rear cap
        f_rear = self.bm.faces.new(list(reversed(outer_r)))
        f_rear.material_index = mat_idx
        f_rear.smooth = False
        # Inner cavity back cap
        f_in_back = self.bm.faces.new(inner_b)
        f_in_back.material_index = mat_idx
        f_in_back.smooth = False
        for i in range(segs):
            j = (i + 1) % segs
            # Outer wall
            f1 = self.bm.faces.new((outer_r[i], outer_f[i], outer_f[j], outer_r[j]))
            f1.material_index = mat_idx
            f1.smooth = smooth
            # Front lip ring
            f2 = self.bm.faces.new((outer_f[i], inner_f[i], inner_f[j], outer_f[j]))
            f2.material_index = mat_idx
            f2.smooth = False
            # Inner bore wall (normals facing inward)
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

    def add_offroad_wheel(
        self, cx: float, cy: float, cz: float,
        radius: float, width: float, side_sign: float,
        mat_tire: int, mat_metal: int, mat_hub: Optional[int] = None,
    ) -> None:
        """Detailed tactical off-road wheel: beveled tire carcass, 18 knobby tread blocks, deep rim & hub."""
        if mat_hub is None:
            mat_hub = mat_metal
        r_rim = radius * 0.54
        hw = width * 0.5
        self.add_cyl(cx, cy, cz, radius * 0.96, radius * 0.96, width * 0.86, 26, mat_tire, rx=90.0, smooth=True)
        for dy in (-1.0, 1.0):
            self.add_cyl(cx, cy + dy * hw * 0.78, cz, radius * 0.95, radius * 0.86, width * 0.18, 26, mat_tire,
                         rx=90.0 if dy > 0 else -90.0, smooth=True)
        self.add_cyl(cx, cy, cz, radius * 0.86, radius * 0.86, width * 0.96, 26, mat_tire, rx=90.0, smooth=True)

        n_lugs = 18
        for i in range(n_lugs):
            ang = (2.0 * math.pi * i) / n_lugs
            lx = cx + math.cos(ang) * (radius - 1.2)
            lz = cz + math.sin(ang) * (radius - 1.2)
            self.add_box(lx, cy, lz, 4.4, width * 0.34, 5.4, mat_tire, ry=-math.degrees(ang), smooth=False)
            for sy in (-1.0, 1.0):
                ang2 = ang + (math.pi / n_lugs)
                lx2 = cx + math.cos(ang2) * (radius - 1.5)
                lz2 = cz + math.sin(ang2) * (radius - 1.5)
                self.add_box(lx2, cy + sy * width * 0.30, lz2, 4.0, width * 0.24, 5.2, mat_tire,
                             ry=-math.degrees(ang2), smooth=False)

        out_y = cy + side_sign * (hw * 0.42)
        self.add_cyl(cx, out_y, cz, r_rim, r_rim, width * 0.56, 20, mat_metal, rx=90.0, smooth=True)
        dish_y = cy + side_sign * (hw * 0.60)
        self.add_cyl(cx, dish_y, cz, r_rim * 0.44, r_rim * 0.44, 6.0, 14, mat_hub, rx=90.0, smooth=True)
        self.add_cyl(cx, dish_y + side_sign * 4.5, cz, r_rim * 0.24, r_rim * 0.19, 6.5, 12, mat_metal, rx=90.0, smooth=True)
        for s in range(6):
            ang = (2.0 * math.pi * s) / 6.0
            sx = cx + math.cos(ang) * (r_rim * 0.60)
            sz = cz + math.sin(ang) * (r_rim * 0.60)
            self.add_box(sx, dish_y + side_sign * 1.5, sz, 4.6, 4.2, r_rim * 0.54, mat_metal,
                         ry=-math.degrees(ang) + 90.0, smooth=False)
            nx = cx + math.cos(ang) * (r_rim * 0.32)
            nz = cz + math.sin(ang) * (r_rim * 0.32)
            self.add_cyl(nx, dish_y + side_sign * 4.0, nz, 1.5, 1.5, 3.0, 6, mat_metal, rx=90.0, smooth=False)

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
# UNIT 1: SM_WW3_Unit_SAMLauncher_HD (~7.80m x 2.75m x 3.85m)
# ==============================================================================
def build_sam_launcher_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern wheeled 8x8 TELAR mobile air-defense launcher (Patriot / S-400 / Bavar-373)."""
    MAT_ARMOR, MAT_METAL, MAT_GLASS, MAT_TIRE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_SamArmor",   (0.34, 0.37, 0.27, 1.0), 0.22, 0.56, 0.46),
        ("Mat_DarkMetal",  (0.12, 0.13, 0.14, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassDark",  (0.06, 0.13, 0.17, 1.0), 0.38, 0.10, 0.85),
        ("Mat_RubberTire", (0.09, 0.09, 0.10, 1.0), 0.04, 0.88, 0.24),
    ])
    m = UnitModeler(bmesh, Euler, Matrix, Vector)

    # 1. Heavy 8x8 Ladder Chassis Rails, Axles, Suspension & Bumpers (X = -390..+390 -> 7.80m)
    for sy in (-1.0, 1.0):
        m.add_box(0.0, sy * 52.0, 82.0, 748.0, 14.0, 22.0, MAT_METAL)
        # Fender skirts along wheel arches
        m.add_box(195.0, sy * 108.0, 125.0, 270.0, 42.0, 8.0, MAT_ARMOR)
        m.add_box(-182.0, sy * 108.0, 125.0, 275.0, 42.0, 8.0, MAT_ARMOR)
        # Side fuel tanks & air reservoirs between axles 2 and 3
        m.add_box(8.0, sy * 92.0, 78.0, 86.0, 42.0, 38.0, MAT_ARMOR)
        m.add_cyl_x(-30.0, 44.0, sy * 74.0, 56.0, 9.0, 9.0, 10, MAT_METAL)
    for cx in (-360.0, -255.0, -110.0, 0.0, 125.0, 265.0, 355.0):
        m.add_box(cx, 0.0, 82.0, 14.0, 110.0, 18.0, MAT_METAL)

    # Heavy front & rear armored bumpers (exact X span -390..+390 = 7.80m)
    m.add_box(381.0, 0.0, 76.0, 18.0, 252.0, 30.0, MAT_METAL)
    m.add_box(386.0, 0.0, 82.0, 8.0, 52.0, 18.0, MAT_ARMOR)   # Winch housing
    m.add_box(-382.0, 0.0, 78.0, 16.0, 248.0, 24.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(389.0, sy * 54.0, 70.0, 6.0, 8.0, 12.0, MAT_METAL)   # Front shackles
        m.add_box(-389.0, sy * 54.0, 72.0, 6.0, 8.0, 12.0, MAT_METAL)  # Rear shackles
        m.add_box(-386.0, sy * 98.0, 96.0, 4.0, 24.0, 12.0, MAT_GLASS) # Taillights

    # 2. 8 Detailed Knobby Off-Road Heavy Tires (R=58cm, cz=58cm -> Z=0.000m!)
    axles_x = (265.0, 125.0, -110.0, -255.0)
    for ax in axles_x:
        m.add_cyl_y(ax, -92.0, 92.0, 58.0, 8.5, 8.5, 10, MAT_METAL)
        m.add_cyl_x(ax - 14.0, ax + 14.0, 0.0, 58.0, 16.0, 16.0, 12, MAT_METAL)
        for sy in (-1.0, 1.0):
            m.add_strut((ax, sy * 58.0, 60.0), (ax, sy * 66.0, 92.0), 5.0, 5.0, 8, MAT_METAL)
            m.add_offroad_wheel(ax, sy * 106.0, 58.0, radius=58.0, width=40.0, side_sign=sy,
                                mat_tire=MAT_TIRE, mat_metal=MAT_METAL, mat_hub=MAT_ARMOR)

    # 3. Armored Sloped Forward Crew Cab (X = +168..+382, Z = 92..252)
    cab_prof = [
        (170.0, 94.0), (380.0, 94.0), (382.0, 164.0), (350.0, 178.0),
        (320.0, 242.0), (170.0, 246.0),
    ]
    m.add_extrude_xz(cab_prof, 0.0, 232.0, MAT_ARMOR)
    # Recessed radiator grille & armored headlights
    m.add_box(381.0, 0.0, 130.0, 4.0, 118.0, 42.0, MAT_METAL)
    for gz in range(114, 149, 7):
        m.add_box(383.5, 0.0, float(gz), 2.5, 112.0, 2.5, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(378.0, sy * 88.0, 130.0, 6.0, 34.0, 22.0, MAT_METAL)
        m.add_box(381.5, sy * 88.0, 130.0, 3.0, 28.0, 16.0, MAT_GLASS)
        m.add_box(385.0, sy * 88.0, 130.0, 2.0, 36.0, 2.5, MAT_METAL)
    # Recessed split bulletproof windshield + center mullion + brow armor + wipers
    for sy in (-1.0, 1.0):
        m.add_box(336.0, sy * 54.0, 206.0, 6.0, 96.0, 50.0, MAT_GLASS, ry=-26.0)
        m.add_strut((349.0, sy * 22.0, 184.0), (330.0, sy * 48.0, 220.0), 1.2, 1.2, 6, MAT_METAL)
    m.add_box(340.0, 0.0, 206.0, 9.0, 12.0, 56.0, MAT_ARMOR, ry=-26.0)
    m.add_box(326.0, 0.0, 240.0, 26.0, 218.0, 7.0, MAT_ARMOR, ry=-12.0)
    # Crew doors, recessed side bulletproof glass, steps & twin mirrors (to Y = ±137.5 -> 2.75m!)
    for sy in (-1.0, 1.0):
        m.add_box(262.0, sy * 117.5, 166.0, 94.0, 4.0, 118.0, MAT_ARMOR)
        m.add_box(268.0, sy * 115.0, 206.0, 68.0, 6.0, 42.0, MAT_GLASS)
        m.add_box(200.0, sy * 115.0, 206.0, 42.0, 6.0, 38.0, MAT_GLASS)
        m.add_box(236.0, sy * 120.5, 162.0, 16.0, 3.5, 5.0, MAT_METAL)
        # Boarding steps & grab rails
        m.add_box(322.0, sy * 126.0, 68.0, 34.0, 16.0, 5.0, MAT_METAL)
        m.add_box(322.0, sy * 124.0, 98.0, 34.0, 12.0, 5.0, MAT_METAL)
        m.add_strut((316.0, sy * 122.0, 112.0), (316.0, sy * 120.0, 224.0), 2.0, 2.0, 6, MAT_METAL)
        # Side mirrors reaching Y = ±137.5 cm
        m.add_strut((312.0, sy * 118.0, 218.0), (316.0, sy * 133.5, 218.0), 1.8, 1.8, 6, MAT_METAL)
        m.add_strut((312.0, sy * 118.0, 186.0), (316.0, sy * 133.5, 192.0), 1.8, 1.8, 6, MAT_METAL)
        m.add_box(316.0, sy * 133.5, 205.0, 9.0, 8.0, 32.0, MAT_METAL)
    # Roof hatch ring + hatch lid + NBC/HVAC unit + exhaust stack behind cab
    m.add_cyl(235.0, 38.0, 249.0, 36.0, 34.0, 10.0, 16, MAT_ARMOR)
    m.add_cyl(235.0, 38.0, 255.0, 32.0, 30.0, 5.0, 16, MAT_METAL)
    m.add_box(225.0, -48.0, 250.0, 74.0, 68.0, 14.0, MAT_ARMOR)
    m.add_cyl(154.0, -96.0, 192.0, 7.5, 7.5, 110.0, 12, MAT_METAL)

    # 4. 4 Deployed Hydraulic Outrigger Stabilizer Pads (resting flush at Z = 0.0!)
    for ox in (42.0, -332.0):
        for sy in (-1.0, 1.0):
            # Outrigger lateral box beam
            m.add_box(ox, sy * 92.0, 88.0, 28.0, 82.0, 26.0, MAT_ARMOR)
            # Vertical hydraulic cylinder housing + chrome piston rod
            m.add_cyl(ox, sy * 124.0, 64.0, 11.0, 11.0, 58.0, 12, MAT_ARMOR)
            m.add_cyl(ox, sy * 124.0, 24.0, 6.5, 6.5, 34.0, 12, MAT_METAL)
            # Broad ribbed steel stabilizer foot pad at Z=0 (outer edge at Y = ±137.5)
            m.add_box(ox, sy * 122.0, 4.0, 44.0, 31.0, 8.0, MAT_METAL)
            m.add_box(ox, sy * 122.0, 9.5, 36.0, 24.0, 4.0, MAT_ARMOR)

    # 5. Mid-Chassis Powerpack Deck, Turntable & Hydraulic Elevation Cradle
    m.add_box(-95.0, 0.0, 108.0, 490.0, 224.0, 24.0, MAT_ARMOR)
    # APU electronics cabinet right behind cab (X = +85..+160)
    m.add_box(122.0, 0.0, 148.0, 68.0, 212.0, 58.0, MAT_ARMOR)
    for sy in (-1.0, 1.0):
        for lz in (132.0, 144.0, 156.0):
            m.add_box(122.0, sy * 107.0, lz, 50.0, 3.0, 5.0, MAT_METAL)
    # Slewing turntable & rear trunnion frame for SAM pod
    m.add_cyl(-175.0, 0.0, 126.0, 82.0, 78.0, 18.0, 20, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(-218.0, sy * 56.0, 154.0, 46.0, 16.0, 46.0, MAT_ARMOR)
        # Twin hydraulic elevation cylinders lifting pod
        m.add_strut((-136.0, sy * 44.0, 134.0), (-92.0, sy * 44.0, 194.0), 8.0, 8.0, 12, MAT_METAL)
        m.add_strut((-92.0, sy * 44.0, 194.0), (-58.0, sy * 44.0, 242.0), 5.0, 5.0, 12, MAT_METAL)

    # 6. 4-Tube Elevated (38-deg) Armored Cylindrical SAM Missile Canister Pod + Flared Nose Cones
    # Pod centered at (-105, 0, 250), length = 290cm, ry = -38.0 deg -> top reaches ~385cm!
    pod_cx, pod_cz, pod_ry = -105.0, 250.0, -38.0
    pod_rot = Euler((0.0, math.radians(pod_ry), 0.0), "XYZ").to_matrix()
    pod_origin = Vector((pod_cx, 0.0, pod_cz))

    def pod_pt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        p = pod_origin + pod_rot @ Vector((lx, ly, lz))
        return (p.x, p.y, p.z)

    # Armored steel cradle spine under/around canisters
    cx_p, cy_p, cz_p = pod_pt(0.0, 0.0, -42.0)
    m.add_box(cx_p, cy_p, cz_p, 248.0, 128.0, 14.0, MAT_ARMOR, ry=pod_ry)
    for lx_collar in (-112.0, -36.0, 40.0, 114.0):
        ccx, ccy, ccz = pod_pt(lx_collar, 0.0, 0.0)
        m.add_box(ccx, ccy, ccz, 16.0, 134.0, 124.0, MAT_METAL, ry=pod_ry)

    # 2x2 array of large cylindrical armored SAM canisters + visible flared missile nose cones
    tube_offsets = [(-32.0, -28.0), (32.0, -28.0), (-32.0, 28.0), (32.0, 28.0)]
    for ty, tz in tube_offsets:
        tx, t_y, t_z = pod_pt(0.0, ty, tz)
        # Main armored launch canister barrel
        m.add_cyl(tx, t_y, t_z, 25.0, 25.0, 288.0, 18, MAT_ARMOR, ry=90.0 + pod_ry)
        # Rear canister blast cap & clamp ring
        rx_p, ry_p, rz_p = pod_pt(-146.0, ty, tz)
        m.add_cyl(rx_p, ry_p, rz_p, 26.5, 25.0, 14.0, 18, MAT_METAL, ry=90.0 + pod_ry)
        # Front flared canister muzzle collar (open recessed ring)
        fx_p, fy_p, fz_p = pod_pt(132.0, ty, tz)
        m.add_hollow_tube(fx_p, fy_p, fz_p, 26.8, 21.0, 36.0, 18, MAT_METAL, ry=pod_ry)
        # Visible flared missile body collar & ogive nose cone protruding from canister front!
        nx0, ny0, nz0 = pod_pt(144.0, ty, tz)
        m.add_cyl(nx0, ny0, nz0, 19.5, 16.0, 22.0, 16, MAT_ARMOR, ry=90.0 + pod_ry)
        nx1, ny1, nz1 = pod_pt(164.0, ty, tz)
        m.add_cyl(nx1, ny1, nz1, 16.0, 5.5, 24.0, 16, MAT_METAL, ry=90.0 + pod_ry)
        nx2, ny2, nz2 = pod_pt(179.0, ty, tz)
        m.add_cyl(nx2, ny2, nz2, 5.5, 0.5, 10.0, 12, MAT_GLASS, ry=90.0 + pod_ry)

    # 7. Rotating Rear AESA Fire-Control Radar Mast (X = -332, Z = 120..378)
    rm_x = -332.0
    m.add_cyl(rm_x, 0.0, 128.0, 44.0, 40.0, 18.0, 16, MAT_METAL)       # Slewing ring
    m.add_box(rm_x, 0.0, 152.0, 68.0, 76.0, 32.0, MAT_ARMOR)            # Turret base box
    m.add_cyl(rm_x, 0.0, 246.0, 14.0, 12.0, 164.0, 14, MAT_METAL)       # Telescopic hydraulic mast
    for dy in (-18.0, 18.0):
        m.add_strut((rm_x - 16.0, dy, 166.0), (rm_x - 8.0, dy, 290.0), 4.0, 4.0, 8, MAT_ARMOR)
    # Rotating radar head & canted AESA phased-array panel
    m.add_box(rm_x - 14.0, 0.0, 342.0, 34.0, 72.0, 54.0, MAT_ARMOR)
    m.add_box(rm_x + 8.0, 0.0, 344.0, 12.0, 110.0, 76.0, MAT_ARMOR, ry=-16.0)
    m.add_box(rm_x + 15.0, 0.0, 344.0, 4.0, 98.0, 64.0, MAT_METAL, ry=-16.0)
    for ay in range(-36, 37, 18):
        m.add_box(rm_x + 18.0, float(ay), 344.0, 2.5, 10.0, 56.0, MAT_ARMOR, ry=-16.0)
    # IFF bar atop radar + warning beacon
    m.add_box(rm_x + 4.0, 0.0, 383.0, 6.0, 78.0, 5.0, MAT_METAL)
    m.add_cyl(rm_x - 18.0, 24.0, 376.0, 4.5, 4.0, 12.0, 10, MAT_GLASS)

    return m.finalize(bpy, "SM_WW3_Unit_SAMLauncher_HD", mats)


# ==============================================================================
# UNIT 2: SM_WW3_Unit_MLRS_HD (~7.20m x 2.55m x 3.15m)
# ==============================================================================
def build_mlrs_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern wheeled 6x6 rocket artillery launcher (M142 HIMARS / Tornado-S / Fajr-5)."""
    MAT_ARMOR, MAT_METAL, MAT_GLASS, MAT_TIRE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_MlrsArmor",  (0.48, 0.44, 0.34, 1.0), 0.20, 0.58, 0.46),
        ("Mat_DarkMetal",  (0.12, 0.13, 0.14, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassDark",  (0.06, 0.13, 0.17, 1.0), 0.38, 0.10, 0.85),
        ("Mat_RubberTire", (0.09, 0.09, 0.10, 1.0), 0.04, 0.88, 0.24),
    ])
    m = UnitModeler(bmesh, Euler, Matrix, Vector)

    # 1. 6x6 Ladder-Frame Chassis & Heavy Bumpers (X = -360..+360 -> 7.20m)
    for sy in (-1.0, 1.0):
        m.add_box(0.0, sy * 48.0, 78.0, 696.0, 12.0, 20.0, MAT_METAL)
        # Flared wheel-arch fenders
        m.add_box(235.0, sy * 102.0, 118.0, 128.0, 38.0, 7.0, MAT_ARMOR)
        m.add_box(-200.0, sy * 102.0, 116.0, 260.0, 38.0, 7.0, MAT_ARMOR)
    for cx in (-330.0, -265.0, -135.0, -20.0, 100.0, 235.0, 330.0):
        m.add_box(cx, 0.0, 78.0, 12.0, 100.0, 16.0, MAT_METAL)

    # Front & rear heavy bumpers (exact X = -360..+360)
    m.add_box(352.0, 0.0, 74.0, 16.0, 236.0, 26.0, MAT_METAL)
    m.add_box(-352.0, 0.0, 74.0, 16.0, 232.0, 22.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(358.0, sy * 50.0, 68.0, 5.0, 7.0, 10.0, MAT_METAL)
        m.add_box(-358.0, sy * 48.0, 68.0, 5.0, 7.0, 10.0, MAT_METAL)
        m.add_box(-356.0, sy * 92.0, 90.0, 4.0, 22.0, 11.0, MAT_GLASS)

    # 2. 6 Detailed Knobby Heavy Tires Resting at Z = 0.0 (R=56cm, cz=56cm)
    for ax in (235.0, -135.0, -265.0):
        m.add_cyl_y(ax, -88.0, 88.0, 56.0, 8.0, 8.0, 10, MAT_METAL)
        m.add_cyl_x(ax - 13.0, ax + 13.0, 0.0, 56.0, 15.0, 15.0, 12, MAT_METAL)
        for sy in (-1.0, 1.0):
            m.add_strut((ax, sy * 54.0, 58.0), (ax, sy * 62.0, 88.0), 4.5, 4.5, 8, MAT_METAL)
            m.add_offroad_wheel(ax, sy * 100.0, 56.0, radius=56.0, width=38.0, side_sign=sy,
                                mat_tire=MAT_TIRE, mat_metal=MAT_METAL, mat_hub=MAT_ARMOR)

    # 3. Armored Cab with Sloped Nose, Radiator Grille, Headlights & Twin Mirrors (X = +122..+356)
    cab_prof = [
        (124.0, 90.0), (352.0, 90.0), (356.0, 146.0), (266.0, 166.0),
        (246.0, 246.0), (124.0, 250.0),
    ]
    m.add_extrude_xz(cab_prof, 0.0, 218.0, MAT_ARMOR)
    # Recessed slatted radiator grille on sloped nose
    m.add_box(352.0, 0.0, 122.0, 5.0, 114.0, 38.0, MAT_METAL, ry=10.0)
    for gz in range(108, 138, 6):
        m.add_box(355.0, 0.0, float(gz), 2.5, 108.0, 2.2, MAT_METAL, ry=10.0)
    # Twin recessed headlights + brush bars
    for sy in (-1.0, 1.0):
        m.add_box(349.0, sy * 82.0, 124.0, 6.0, 30.0, 20.0, MAT_METAL)
        m.add_box(352.5, sy * 82.0, 124.0, 3.0, 24.0, 14.0, MAT_GLASS)
        m.add_box(356.0, sy * 82.0, 124.0, 2.0, 32.0, 2.5, MAT_METAL)
    # Armored hood air intake louver
    m.add_box(306.0, 0.0, 160.0, 38.0, 64.0, 6.0, MAT_METAL, ry=-12.0)

    # Sloped bulletproof windshield, center mullion, side windows & twin mirrors (Y = ±127.5 -> 2.55m!)
    for sy in (-1.0, 1.0):
        m.add_box(255.0, sy * 50.0, 204.0, 6.0, 90.0, 54.0, MAT_GLASS, ry=-16.0)
        m.add_strut((264.0, sy * 20.0, 178.0), (250.0, sy * 44.0, 218.0), 1.2, 1.2, 6, MAT_METAL)
        # Side door skin, recessed window, handle, boarding steps & twin mirrors
        m.add_box(188.0, sy * 110.0, 162.0, 96.0, 4.0, 114.0, MAT_ARMOR)
        m.add_box(196.0, sy * 107.5, 206.0, 74.0, 6.0, 44.0, MAT_GLASS)
        m.add_box(164.0, sy * 113.0, 158.0, 16.0, 3.5, 5.0, MAT_METAL)
        m.add_box(176.0, sy * 118.0, 66.0, 32.0, 14.0, 5.0, MAT_METAL)
        m.add_box(176.0, sy * 116.0, 94.0, 32.0, 11.0, 5.0, MAT_METAL)
        # Twin side mirrors reaching Y = ±127.5 cm
        m.add_strut((236.0, sy * 110.0, 218.0), (238.0, sy * 123.5, 218.0), 1.6, 1.6, 6, MAT_METAL)
        m.add_strut((236.0, sy * 110.0, 184.0), (238.0, sy * 123.5, 190.0), 1.6, 1.6, 6, MAT_METAL)
        m.add_box(238.0, sy * 123.5, 204.0, 8.0, 8.0, 30.0, MAT_METAL)
    m.add_box(258.0, 0.0, 204.0, 8.0, 10.0, 58.0, MAT_ARMOR, ry=-16.0)
    # Cab roof hatch & comms antenna
    m.add_cyl(182.0, 32.0, 252.0, 32.0, 30.0, 8.0, 16, MAT_ARMOR)
    m.add_cyl(182.0, 32.0, 257.0, 28.0, 26.0, 4.0, 16, MAT_METAL)
    m.add_cyl(134.0, -76.0, 272.0, 2.2, 0.8, 48.0, 8, MAT_METAL)

    # 4. Side Storage Lockers, Exhaust & Heavy Armored Blast Shield (X = -85..+116)
    # Cab-protection blast shield with vertical stiffeners
    m.add_box(106.0, 0.0, 188.0, 12.0, 224.0, 140.0, MAT_ARMOR)
    for ry in (-86.0, -43.0, 0.0, 43.0, 86.0):
        m.add_box(99.0, float(ry), 188.0, 6.0, 8.0, 134.0, MAT_METAL)
    m.add_cyl(112.0, -98.0, 190.0, 6.5, 6.5, 122.0, 12, MAT_METAL)  # Vertical exhaust stack

    # Side storage lockers on both sides of mid-chassis
    for sy in (-1.0, 1.0):
        m.add_box(12.0, sy * 92.0, 104.0, 168.0, 44.0, 46.0, MAT_ARMOR)
        for lx in (-40.0, 12.0, 64.0):
            m.add_box(lx, sy * 115.0, 104.0, 44.0, 3.0, 36.0, MAT_ARMOR)
            m.add_box(lx + 14.0, sy * 117.0, 104.0, 5.0, 2.5, 10.0, MAT_METAL)

    # Rear chassis deck, slewing turntable & elevation cradle
    m.add_box(-135.0, 0.0, 102.0, 420.0, 210.0, 22.0, MAT_ARMOR)
    m.add_cyl(-205.0, 0.0, 118.0, 76.0, 72.0, 16.0, 20, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(-250.0, sy * 54.0, 142.0, 42.0, 14.0, 42.0, MAT_ARMOR)
        # Twin hydraulic elevation cylinders
        m.add_strut((-156.0, sy * 42.0, 124.0), (-118.0, sy * 42.0, 170.0), 7.5, 7.5, 12, MAT_METAL)
        m.add_strut((-118.0, sy * 42.0, 170.0), (-86.0, sy * 42.0, 208.0), 4.5, 4.5, 12, MAT_METAL)

    # 5. Elevated (32-deg) Armored 6-Tube Rectangular MLRS Rocket Pod (Z up to 3.15m!)
    # Centered at (-140, 0, 214), L=260cm, W=144cm, H=76cm, ry=-32.0 deg
    pod_cx, pod_cz, pod_ry = -140.0, 214.0, -32.0
    pod_rot = Euler((0.0, math.radians(pod_ry), 0.0), "XYZ").to_matrix()
    pod_origin = Vector((pod_cx, 0.0, pod_cz))

    def mlrs_pt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        p = pod_origin + pod_rot @ Vector((lx, ly, lz))
        return (p.x, p.y, p.z)

    # Outer armored rectangular rocket pod casing (with recessed front face at lx = +130)
    cx_b, cy_b, cz_b = mlrs_pt(-8.0, 0.0, 0.0)
    m.add_box(cx_b, cy_b, cz_b, 242.0, 146.0, 76.0, MAT_ARMOR, ry=pod_ry)
    # Top, bottom & side armored frame collars around front launch face
    for dz_edge in (-34.0, 34.0):
        ex, ey, ez = mlrs_pt(118.0, 0.0, dz_edge)
        m.add_box(ex, ey, ez, 24.0, 148.0, 10.0, MAT_METAL, ry=pod_ry)
    for dy_edge in (-68.0, 68.0):
        ex, ey, ez = mlrs_pt(118.0, dy_edge, 0.0)
        m.add_box(ex, ey, ez, 24.0, 12.0, 78.0, MAT_METAL, ry=pod_ry)
    # External stiffening ribs & lifting lugs along pod sides
    for lx_rib in (-98.0, -32.0, 34.0, 96.0):
        rx_p, ry_p, rz_p = mlrs_pt(lx_rib, 0.0, 0.0)
        m.add_box(rx_p, ry_p, rz_p, 8.0, 152.0, 82.0, MAT_METAL, ry=pod_ry)
    # Rear blast doors/latches
    rx_d, ry_d, rz_d = mlrs_pt(-131.0, 0.0, 0.0)
    m.add_box(rx_d, ry_d, rz_d, 6.0, 138.0, 68.0, MAT_METAL, ry=pod_ry)

    # 6 Recessed Cylindrical Launch Tubes (3 cols x 2 rows) + Visible Rocket Warhead Tips!
    for ty in (-42.0, 0.0, 42.0):
        for tz in (-16.0, 16.0):
            tx, t_y, t_z = mlrs_pt(112.0, ty, tz)
            m.add_hollow_tube(tx, t_y, t_z, 16.0, 13.0, 38.0, 14, MAT_METAL, ry=pod_ry)
            # Rocket body & pointed ogive warhead tip recessed inside front opening
            wx0, wy0, wz0 = mlrs_pt(108.0, ty, tz)
            m.add_cyl(wx0, wy0, wz0, 11.2, 11.2, 18.0, 12, MAT_ARMOR, ry=90.0 + pod_ry)
            wx1, wy1, wz1 = mlrs_pt(124.0, ty, tz)
            m.add_cyl(wx1, wy1, wz1, 11.2, 1.2, 18.0, 12, MAT_METAL, ry=90.0 + pod_ry)

    return m.finalize(bpy, "SM_WW3_Unit_MLRS_HD", mats)


# ==============================================================================
# UNIT 3: SM_WW3_Unit_MissileBoat_HD (~14.80m x 3.85m x 4.70m)
# ==============================================================================
def build_missile_boat_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern stealth fast-attack missile corvette / littoral combat craft."""
    MAT_HULL, MAT_METAL, MAT_GLASS, MAT_RADAR = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_NavalHull",  (0.36, 0.39, 0.43, 1.0), 0.25, 0.52, 0.48),
        ("Mat_DarkMetal",  (0.12, 0.13, 0.14, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassDark",  (0.05, 0.12, 0.16, 1.0), 0.40, 0.10, 0.85),
        ("Mat_RadarPanel", (0.58, 0.56, 0.48, 1.0), 0.35, 0.38, 0.54),
    ])
    m = UnitModeler(bmesh, Euler, Matrix, Vector)

    # 1. Sharp Faceted Radar-Absorbing Stealth V-Hull (X = -740..+740 = 14.80m, Y = ±192.5 = 3.85m)
    # Cross-section ring: keel -> stbd chine -> stbd deck edge -> stbd bulwark -> port bulwark -> port deck edge -> port chine
    def hull_ring(y_chine: float, y_deck: float, y_top: float, z_keel: float, z_chine: float, z_deck: float, z_top: float):
        return [
            (0.0,      z_keel),
            (y_chine,  z_chine),
            (y_deck,   z_deck),
            (y_top,    z_top),
            (-y_top,   z_top),
            (-y_deck,  z_deck),
            (-y_chine, z_chine),
        ]

    stations = [
        (-740.0, hull_ring(136.0, 168.0, 154.0, 18.0,  62.0, 152.0, 174.0)),  # Transom wake stern
        (-520.0, hull_ring(154.0, 184.0, 168.0,  6.0,  58.0, 154.0, 176.0)),  # Aft helipad section
        (-220.0, hull_ring(168.0, 192.5, 174.0,  0.0,  54.0, 156.0, 178.0)),  # Midships max beam (3.85m!)
        ( 120.0, hull_ring(162.0, 188.0, 170.0,  0.0,  56.0, 160.0, 182.0)),  # Forward midships
        ( 380.0, hull_ring(120.0, 148.0, 134.0,  8.0,  68.0, 168.0, 190.0)),  # Foredeck gun station
        ( 590.0, hull_ring( 56.0,  82.0,  72.0, 26.0,  94.0, 182.0, 202.0)),  # Flared bow shoulder
        ( 740.0, hull_ring(  0.0,   0.0,   0.0, 74.0, 142.0, 196.0, 210.0)),  # Sharp raked stealth bow tip
    ]
    m.add_loft_x(stations, MAT_HULL, cap_start=True, cap_end=True, smooth=False)

    # Transom wake stern recess, twin waterjet nozzles & stern trim tabs
    m.add_box(-742.0, 0.0, 72.0, 8.0, 232.0, 48.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_cyl_x(-748.0, -720.0, sy * 62.0, 56.0, 22.0, 24.0, 14, MAT_METAL)
        m.add_box(-744.0, sy * 62.0, 24.0, 16.0, 54.0, 6.0, MAT_METAL, ry=10.0)
    # Bow anchor pocket & mooring bollards
    for sy in (-1.0, 1.0):
        m.add_box(540.0, sy * 78.0, 174.0, 22.0, 10.0, 14.0, MAT_METAL)
        m.add_cyl(610.0, sy * 44.0, 196.0, 5.0, 5.0, 14.0, 8, MAT_METAL)
        m.add_cyl(-680.0, sy * 136.0, 166.0, 5.0, 5.0, 14.0, 8, MAT_METAL)

    # 2. Forward 57mm Stealth-Cupola Naval Gun Turret (X = +410, Z = 172..252)
    gx = 410.0
    m.add_cyl(gx, 0.0, 178.0, 58.0, 56.0, 14.0, 16, MAT_METAL)  # Barbette ring
    # Faceted stealth polygonal turret cupola (octagon-like frustum + forward cheek facets)
    m.add_frustum(gx - 4.0, 0.0, 184.0, 128.0, 114.0, 92.0, 84.0, 52.0, MAT_HULL)
    m.add_frustum(gx + 46.0, 0.0, 184.0, 52.0, 74.0, 28.0, 48.0, 44.0, MAT_HULL)
    # Gun mantlet slot + elevated 57mm barrel + muzzle brake
    m.add_box(gx + 58.0, 0.0, 212.0, 14.0, 18.0, 20.0, MAT_METAL)
    m.add_cyl(gx + 130.0, 0.0, 222.0, 4.5, 3.2, 146.0, 12, MAT_METAL, ry=82.0)
    m.add_cyl(gx + 202.0, 0.0, 232.0, 5.0, 4.8, 12.0, 12, MAT_METAL, ry=82.0)

    # 3. Angled Stealth Bridge Superstructure & Recessed Wrap-Around Tinted Windows (X = -220..+285)
    # Main aft-extending faceted stealth deckhouse (X = -220..+275, Z = 166..260)
    m.add_frustum(26.0, 0.0, 164.0, 495.0, 290.0, 448.0, 250.0, 94.0, MAT_HULL)
    # Angled upper stealth bridge tower (X = +35..+245, Z = 256..330)
    m.add_frustum(140.0, 0.0, 256.0, 210.0, 238.0, 174.0, 204.0, 72.0, MAT_HULL)
    # Recessed wrap-around tinted bridge windows (front, port, stbd + mullions)
    m.add_box(235.0, 0.0, 294.0, 8.0, 184.0, 32.0, MAT_GLASS, ry=-14.0)
    for my in (-64.0, 0.0, 64.0):
        m.add_box(237.0, float(my), 294.0, 10.0, 7.0, 34.0, MAT_HULL, ry=-14.0)
    for sy in (-1.0, 1.0):
        m.add_box(168.0, sy * 109.0, 294.0, 118.0, 8.0, 30.0, MAT_GLASS, rx=sy * 13.0)
        # Navigation wing sponsons & running lights
        m.add_box(198.0, sy * 124.0, 266.0, 38.0, 24.0, 12.0, MAT_HULL)
        m.add_box(212.0, sy * 132.0, 274.0, 8.0, 8.0, 8.0, MAT_GLASS)
        # Recessed superstructure exhaust/cooling louver panels
        for lx in range(-180, -20, 28):
            m.add_box(float(lx), sy * 135.0, 212.0, 16.0, 4.0, 28.0, MAT_METAL, rx=sy * 12.0)

    # 4. Twin Angled 4-Cell Anti-Ship Missile Box Launchers Amidships (X = -125, Y = ±74, Z = 258..330)
    for sy in (-1.0, 1.0):
        # Armored deck launcher pedestal
        m.add_box(-128.0, sy * 68.0, 266.0, 96.0, 56.0, 18.0, MAT_METAL)
        # Elevated 22-deg 4-cell (2x2) missile canister box assembly
        pod_rot = Euler((0.0, math.radians(-22.0), math.radians(sy * 14.0)), "XYZ").to_matrix()
        pod_orig = Vector((-124.0, sy * 72.0, 298.0))
        for dy in (-14.0, 14.0):
            for dz in (-14.0, 14.0):
                p = pod_orig + pod_rot @ Vector((0.0, dy, dz))
                m.add_box(p.x, p.y, p.z, 178.0, 22.0, 22.0, MAT_HULL, ry=-22.0, rz=sy * 14.0)
                # Front missile blast door cap
                pf = pod_orig + pod_rot @ Vector((90.0, dy, dz))
                m.add_box(pf.x, pf.y, pf.z, 4.0, 18.0, 18.0, MAT_METAL, ry=-22.0, rz=sy * 14.0)
        # Strengthening collar around the 4-cell pack
        m.add_box(-124.0, sy * 72.0, 298.0, 26.0, 58.0, 58.0, MAT_METAL, ry=-22.0, rz=sy * 14.0)
        # Aft blast deflector plate behind launchers
        m.add_box(-218.0, sy * 76.0, 274.0, 8.0, 56.0, 34.0, MAT_METAL, ry=16.0)

    # 5. Masthead Phased-Array Radar & Satcom Domes (X = +105, Z = 326..470 -> 4.70m!)
    # Faceted stealth integrated sensor mast
    m.add_frustum(105.0, 0.0, 326.0, 134.0, 126.0, 74.0, 74.0, 96.0, MAT_HULL)
    # 4 Canted Phased-Array Radar Panels on mast faces (Mat_RadarPanel + Mat_DarkMetal frame)
    for ang_deg in (0.0, 90.0, 180.0, 270.0):
        ar = math.radians(ang_deg)
        px = 105.0 + math.cos(ar) * 48.0
        py = math.sin(ar) * 48.0
        m.add_box(px, py, 378.0, 6.0, 54.0, 44.0, MAT_METAL, rz=ang_deg)
        px2 = 105.0 + math.cos(ar) * 51.5
        py2 = math.sin(ar) * 51.5
        m.add_box(px2, py2, 378.0, 3.0, 46.0, 36.0, MAT_RADAR, rz=ang_deg)
    # Masthead navigation radar bar, FLIR ball, twin satcom domes & whip antennas (top at Z = 470cm!)
    m.add_cyl(105.0, 0.0, 434.0, 14.0, 10.0, 26.0, 12, MAT_METAL)
    m.add_box(105.0, 0.0, 448.0, 14.0, 92.0, 9.0, MAT_RADAR, rz=24.0)  # X-band radar bar
    m.add_cyl(105.0, 0.0, 458.0, 2.5, 0.8, 24.0, 8, MAT_METAL)         # Top spire reaches Z = 470 cm!
    # Electro-optical FLIR turret forward of bridge
    m.add_cyl(218.0, 0.0, 336.0, 8.0, 8.0, 16.0, 10, MAT_METAL)
    m.add_sphere(218.0, 0.0, 348.0, 13.0, 14, 10, MAT_METAL)
    m.add_box(229.0, 0.0, 348.0, 4.0, 10.0, 8.0, MAT_GLASS)
    # Twin Satcom Radomes atop deckhouse
    for sy in (-1.0, 1.0):
        m.add_cyl(-24.0, sy * 54.0, 264.0, 20.0, 20.0, 14.0, 14, MAT_METAL)
        m.add_sphere(-24.0, sy * 54.0, 286.0, 25.0, 16, 12, MAT_RADAR)
    # Twin angled whip comms antennas on mast sides
    for sy in (-1.0, 1.0):
        m.add_strut((94.0, sy * 40.0, 412.0), (84.0, sy * 54.0, 468.0), 1.6, 0.6, 6, MAT_METAL)

    # 6. Aft Helipad / UAV Flight Deck & Perimeter Deck Rails (X = -730..-230, Z = 160..210)
    # Raised helipad surface & landing ring
    m.add_box(-475.0, 0.0, 164.0, 470.0, 304.0, 6.0, MAT_METAL)
    ring_segs = 24
    for i in range(ring_segs):
        a0 = (2.0 * math.pi * i) / ring_segs
        a1 = (2.0 * math.pi * (i + 1)) / ring_segs
        p0 = (-475.0 + math.cos(a0) * 112.0, math.sin(a0) * 112.0, 168.0)
        p1 = (-475.0 + math.cos(a1) * 112.0, math.sin(a1) * 112.0, 168.0)
        m.add_strut(p0, p1, 2.5, 2.5, 6, MAT_RADAR)
    # Perimeter deck safety stanchion rails along port, starboard, and stern
    for sy in (-1.0, 1.0):
        rail_xs = list(range(-720, -230, 80))
        for rx_pos in rail_xs:
            m.add_cyl(float(rx_pos), sy * 158.0, 190.0, 2.0, 2.0, 46.0, 6, MAT_METAL)
        m.add_strut((-720.0, sy * 158.0, 212.0), (-240.0, sy * 158.0, 212.0), 1.8, 1.8, 6, MAT_METAL)
        m.add_strut((-720.0, sy * 158.0, 192.0), (-240.0, sy * 158.0, 192.0), 1.4, 1.4, 6, MAT_METAL)
    for ry_pos in (-148.0, -74.0, 0.0, 74.0, 148.0):
        m.add_cyl(-720.0, float(ry_pos), 190.0, 2.0, 2.0, 46.0, 6, MAT_METAL)
    m.add_strut((-720.0, -158.0, 212.0), (-720.0, 158.0, 212.0), 1.8, 1.8, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_MissileBoat_HD", mats)


# ==============================================================================
# UNIT 4: SM_WW3_Unit_RadarSite_HD (~5.60m x 5.60m x 8.80m)
# ==============================================================================
def build_radar_site_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern military air-defense phased-array radar installation."""
    MAT_CONCRETE, MAT_RADAR, MAT_METAL, MAT_ARMOR = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_ConcreteBase", (0.52, 0.51, 0.48, 1.0), 0.04, 0.88, 0.30),
        ("Mat_RadarPanel",   (0.58, 0.56, 0.46, 1.0), 0.32, 0.36, 0.54),
        ("Mat_DarkMetal",    (0.14, 0.15, 0.16, 1.0), 0.86, 0.38, 0.58),
        ("Mat_SamArmor",     (0.34, 0.37, 0.27, 1.0), 0.22, 0.56, 0.46),
    ])
    m = UnitModeler(bmesh, Euler, Matrix, Vector)

    # 1. Heavy Reinforced Concrete Hexagonal Blast-Wall Revetment Base Resting at Z = 0.0 (5.60m x 5.60m)
    # Regular-like 6-sided revetment pad aligned so X and Y extrema both hit ±280.0 cm!
    hex_pts = [
        ( 280.0,   0.0),
        ( 155.0,  280.0),
        (-155.0,  280.0),
        (-280.0,   0.0),
        (-155.0, -280.0),
        ( 155.0, -280.0),
    ]
    m.add_polygon_prism(hex_pts, 0.0, 26.0, MAT_CONCRETE)
    # Concrete perimeter curb & 5 heavy sloped concrete blast-wall segments (leaving front-right entry gap)
    wall_segments = [
        (( 155.0,  280.0), (-155.0,  280.0)),
        ((-155.0,  280.0), (-280.0,    0.0)),
        ((-280.0,    0.0), (-155.0, -280.0)),
        ((-155.0, -280.0), ( 155.0, -280.0)),
        (( 155.0, -280.0), ( 280.0,    0.0)),
    ]
    for (x0, y0), (x1, y1) in wall_segments:
        mx = 0.5 * (x0 + x1)
        my = 0.5 * (y0 + y1)
        dx = x1 - x0
        dy = y1 - y0
        seg_len = math.hypot(dx, dy) - 10.0
        ang_z = math.degrees(math.atan2(dy, dx))
        # Inset slightly toward center so outer wall sits squarely on slab edge
        in_len = math.hypot(mx, my)
        wx = mx * ((in_len - 18.0) / in_len)
        wy = my * ((in_len - 18.0) / in_len)
        m.add_frustum(wx, wy, 26.0, seg_len, 36.0, seg_len * 0.96, 18.0, 96.0, MAT_CONCRETE, rz=ang_z)
        # Reinforced concrete buttress ribs on outer wall face
        for t in (-0.32, 0.0, 0.32):
            bx = wx + math.cos(math.radians(ang_z)) * (seg_len * t)
            by = wy + math.sin(math.radians(ang_z)) * (seg_len * t)
            m.add_box(bx, by, 68.0, 14.0, 40.0, 80.0, MAT_CONCRETE, rz=ang_z)
    # Concrete entryway bollards at the access opening
    m.add_cyl(244.0, 56.0, 62.0, 11.0, 10.0, 72.0, 10, MAT_CONCRETE)
    m.add_cyl(188.0, 224.0, 62.0, 11.0, 10.0, 72.0, 10, MAT_CONCRETE)

    # 2. Armored Rectangular Radar Operations Shelter (X = +35..+190, Y = -140..+50, Z = 26..238)
    sx_c, sy_c = 112.0, -45.0
    m.add_box(sx_c, sy_c, 132.0, 150.0, 185.0, 212.0, MAT_ARMOR)
    # Corner ISO reinforcement castings
    for cx_s in (sx_c - 73.0, sx_c + 73.0):
        for cy_s in (sy_c - 90.0, sy_c + 90.0):
            for cz_s in (32.0, 232.0):
                m.add_box(cx_s, cy_s, cz_s, 12.0, 12.0, 12.0, MAT_METAL)
    # Armored side entry door + frame + steps (facing +X entryway)
    m.add_box(sx_c + 76.0, sy_c + 34.0, 126.0, 6.0, 68.0, 168.0, MAT_METAL)
    m.add_box(sx_c + 78.0, sy_c + 34.0, 126.0, 4.0, 58.0, 158.0, MAT_ARMOR)
    m.add_box(sx_c + 81.0, sy_c + 12.0, 126.0, 4.0, 8.0, 24.0, MAT_METAL)  # Latch bar
    m.add_box(sx_c + 90.0, sy_c + 34.0, 34.0, 22.0, 74.0, 12.0, MAT_METAL)  # Steel entry step
    # Recessed cooling louvers on side walls + rooftop HVAC unit
    for lz in range(112, 185, 14):
        m.add_box(sx_c + 77.0, sy_c - 44.0, float(lz), 4.0, 54.0, 6.0, MAT_METAL)
        m.add_box(sx_c, sy_c - 94.0, float(lz), 78.0, 4.0, 6.0, MAT_METAL)
    m.add_box(sx_c - 10.0, sy_c, 254.0, 84.0, 96.0, 32.0, MAT_ARMOR)
    m.add_box(sx_c - 10.0, sy_c + 49.0, 254.0, 64.0, 4.0, 22.0, MAT_METAL)

    # 3. Tactical Diesel Generator Unit (X = -155..-45, Y = +85..+195, Z = 26..158)
    gx_c, gy_c = -105.0, 145.0
    m.add_box(gx_c, gy_c, 34.0, 118.0, 86.0, 16.0, MAT_METAL)    # Heavy steel skid
    m.add_box(gx_c, gy_c, 98.0, 108.0, 76.0, 112.0, MAT_ARMOR)   # Generator enclosure
    m.add_box(gx_c + 55.0, gy_c, 98.0, 4.0, 58.0, 76.0, MAT_METAL)  # Radiator grille
    m.add_cyl(gx_c - 32.0, gy_c - 20.0, 182.0, 6.5, 6.5, 58.0, 10, MAT_METAL)  # Exhaust muffler stack
    m.add_box(gx_c - 35.0, gy_c - 20.0, 212.0, 14.0, 12.0, 3.0, MAT_METAL, ry=-18.0)
    # Armored power/data cable tray linking generator -> shelter -> tower
    m.add_box(-35.0, 100.0, 32.0, 136.0, 22.0, 10.0, MAT_METAL, rz=-48.0)
    m.add_box(18.0, -32.0, 32.0, 120.0, 22.0, 10.0, MAT_METAL, rz=12.0)

    # 4. Tall Steel Lattice Pedestal Tower (centered at X = -72, Y = -45, Z = 26..630)
    tx_c, ty_c = -72.0, -45.0
    m.add_box(tx_c, ty_c, 46.0, 168.0, 168.0, 40.0, MAT_CONCRETE)  # Concrete pier footing
    z_levels = [66.0, 178.0, 290.0, 402.0, 514.0, 624.0]
    half_widths = [68.0, 62.0, 56.0, 50.0, 44.0, 38.0]

    def corner(lvl: int, sx_s: float, sy_s: float) -> Tuple[float, float, float]:
        hw = half_widths[lvl]
        return (tx_c + sx_s * hw, ty_c + sy_s * hw, z_levels[lvl])

    # 4 tapered corner steel columns + horizontal ring girts + X-bracing struts
    for lvl in range(len(z_levels) - 1):
        for sx_s in (-1.0, 1.0):
            for sy_s in (-1.0, 1.0):
                m.add_strut(corner(lvl, sx_s, sy_s), corner(lvl + 1, sx_s, sy_s), 5.5, 5.0, 8, MAT_METAL)
        # Horizontal girts & X-diagonals on all 4 faces
        faces = [
            ((-1.0, -1.0), ( 1.0, -1.0)),
            (( 1.0, -1.0), ( 1.0,  1.0)),
            (( 1.0,  1.0), (-1.0,  1.0)),
            ((-1.0,  1.0), (-1.0, -1.0)),
        ]
        for (ax0, ay0), (ax1, ay1) in faces:
            p00 = corner(lvl, ax0, ay0)
            p10 = corner(lvl, ax1, ay1)
            p01 = corner(lvl + 1, ax0, ay0)
            p11 = corner(lvl + 1, ax1, ay1)
            m.add_strut(p01, p11, 3.6, 3.6, 6, MAT_METAL)
            m.add_strut(p00, p11, 2.8, 2.8, 6, MAT_METAL)
            m.add_strut(p10, p01, 2.8, 2.8, 6, MAT_METAL)
    # Central armored waveguide / power conduit column inside lattice
    m.add_cyl(tx_c, ty_c, 345.0, 14.0, 12.0, 560.0, 12, MAT_ARMOR)
    # Access ladder along tower face
    for sy_l in (-14.0, 14.0):
        m.add_strut((tx_c + 72.0, ty_c + sy_l, 48.0), (tx_c + 42.0, ty_c + sy_l, 624.0), 2.0, 2.0, 6, MAT_METAL)
    for rung_z in range(72, 620, 32):
        frac = (rung_z - 66.0) / (624.0 - 66.0)
        rx_l = tx_c + 72.0 - frac * 30.0
        m.add_strut((rx_l, ty_c - 14.0, float(rung_z)), (rx_l, ty_c + 14.0, float(rung_z)), 1.5, 1.5, 6, MAT_METAL)

    # Service platform at tower top + safety guardrails + heavy azimuth slewing turret
    m.add_box(tx_c, ty_c, 628.0, 136.0, 136.0, 12.0, MAT_METAL)
    for sx_s in (-1.0, 1.0):
        for sy_s in (-1.0, 1.0):
            m.add_cyl(tx_c + sx_s * 62.0, ty_c + sy_s * 62.0, 666.0, 2.2, 2.2, 68.0, 6, MAT_METAL)
    for rz_h in (664.0, 696.0):
        m.add_strut((tx_c - 62.0, ty_c - 62.0, rz_h), (tx_c + 62.0, ty_c - 62.0, rz_h), 1.8, 1.8, 6, MAT_METAL)
        m.add_strut((tx_c + 62.0, ty_c - 62.0, rz_h), (tx_c + 62.0, ty_c + 62.0, rz_h), 1.8, 1.8, 6, MAT_METAL)
        m.add_strut((tx_c + 62.0, ty_c + 62.0, rz_h), (tx_c - 62.0, ty_c + 62.0, rz_h), 1.8, 1.8, 6, MAT_METAL)
        m.add_strut((tx_c - 62.0, ty_c + 62.0, rz_h), (tx_c - 62.0, ty_c - 62.0, rz_h), 1.8, 1.8, 6, MAT_METAL)
    m.add_cyl(tx_c, ty_c, 650.0, 48.0, 44.0, 32.0, 16, MAT_ARMOR)

    # 5. Large Canted Octagonal AESA Phased-Array Radar Panel + Back Structural Truss + Twin Whip Antennas (Z up to 8.80m!)
    # Tilted back 22 deg facing +X forward
    panel_ry = -22.0
    panel_rot = Euler((0.0, math.radians(panel_ry), 0.0), "XYZ").to_matrix()
    panel_orig = Vector((tx_c + 6.0, ty_c, 748.0))

    def rad_pt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        p = panel_orig + panel_rot @ Vector((lx, ly, lz))
        return (p.x, p.y, p.z)

    # Octagonal armored frame & active phased-array panel face (rotated into panel frame)
    def build_oct_panel(lx_center: float, radius_yz: float, thick_x: float, mat_idx: int):
        oct_pts = []
        for i in range(8):
            ang = math.radians(22.5 + i * 45.0)
            oct_pts.append((math.cos(ang) * radius_yz, math.sin(ang) * radius_yz))
        hx = thick_x * 0.5
        fv = [m.bm.verts.new(rad_pt(lx_center + hx, py, pz)) for py, pz in oct_pts]
        bv = [m.bm.verts.new(rad_pt(lx_center - hx, py, pz)) for py, pz in oct_pts]
        f1 = m.bm.faces.new(fv)
        f1.material_index = mat_idx
        f2 = m.bm.faces.new(list(reversed(bv)))
        f2.material_index = mat_idx
        for i in range(8):
            j = (i + 1) % 8
            fe = m.bm.faces.new((fv[i], bv[i], bv[j], fv[j]))
            fe.material_index = mat_idx

    build_oct_panel(0.0, 118.0, 20.0, MAT_ARMOR)    # Armored octagonal radar housing
    build_oct_panel(11.0, 104.0, 6.0, MAT_RADAR)    # Active AESA array panel
    # Sub-array T/R module tile ribs across the active face
    for ly_t in (-58.0, -20.0, 20.0, 58.0):
        px, py, pz = rad_pt(15.5, ly_t, 0.0)
        m.add_box(px, py, pz, 2.5, 4.0, 154.0, MAT_METAL, ry=panel_ry)
    for lz_t in (-46.0, 0.0, 46.0):
        px, py, pz = rad_pt(15.5, 0.0, lz_t)
        m.add_box(px, py, pz, 2.5, 162.0, 4.0, MAT_METAL, ry=panel_ry)
    # IFF dipole array bar mounted along top bezel
    ix, iy, iz = rad_pt(16.0, 0.0, 114.0)
    m.add_box(ix, iy, iz, 8.0, 128.0, 10.0, MAT_METAL, ry=panel_ry)

    # Back Structural Space-Frame Truss & Transmitter Cooling Cabinet
    m.add_box(tx_c - 42.0, ty_c, 694.0, 68.0, 84.0, 58.0, MAT_ARMOR)  # Rear electronics/cooling box
    truss_back = (tx_c - 74.0, ty_c, 706.0)
    for ty_t, tz_t in [(-68.0, 58.0), (68.0, 58.0), (-68.0, -58.0), (68.0, -58.0), (0.0, 92.0)]:
        tp = rad_pt(-14.0, ty_t, tz_t)
        m.add_strut(truss_back, tp, 4.2, 3.8, 8, MAT_METAL)
    # Cross-bracing on back truss + elevation pivot arms
    for sy in (-1.0, 1.0):
        m.add_strut((tx_c - 18.0, ty_c + sy * 34.0, 662.0), rad_pt(-12.0, sy * 34.0, -48.0), 5.5, 5.5, 8, MAT_METAL)
        m.add_strut(rad_pt(-14.0, -68.0, 58.0 if sy > 0 else -58.0),
                    rad_pt(-14.0,  68.0, 58.0 if sy > 0 else -58.0), 3.4, 3.4, 6, MAT_METAL)

    # Twin Whip Comms Antennas reaching exact Z = 880.0 cm (8.80m!)
    for sy in (-1.0, 1.0):
        base_p = (tx_c - 58.0, ty_c + sy * 36.0, 724.0)
        tip_p = (tx_c - 64.0, ty_c + sy * 42.0, 880.0)
        m.add_cyl(base_p[0], base_p[1], base_p[2] + 8.0, 4.0, 3.5, 16.0, 8, MAT_METAL)
        m.add_strut((base_p[0], base_p[1], base_p[2] + 14.0), tip_p, 1.8, 0.5, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_RadarSite_HD", mats)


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


def _fresh_reimport_verify(bpy, out_path: Path, expected_mats: Sequence[str], min_tris: int = 2501) -> Dict[str, object]:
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
            "SM_WW3_Unit_SAMLauncher_HD",
            lambda: build_sam_launcher_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_SamArmor", "Mat_DarkMetal", "Mat_GlassDark", "Mat_RubberTire"],
        ),
        (
            "SM_WW3_Unit_MLRS_HD",
            lambda: build_mlrs_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_MlrsArmor", "Mat_DarkMetal", "Mat_GlassDark", "Mat_RubberTire"],
        ),
        (
            "SM_WW3_Unit_MissileBoat_HD",
            lambda: build_missile_boat_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_NavalHull", "Mat_DarkMetal", "Mat_GlassDark", "Mat_RadarPanel"],
        ),
        (
            "SM_WW3_Unit_RadarSite_HD",
            lambda: build_radar_site_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_ConcreteBase", "Mat_RadarPanel", "Mat_DarkMetal", "Mat_SamArmor"],
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(bpy, out_path, expected_mats, min_tris=2501)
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
    report_path = out_dir / "cycle4_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle4Units] Built & re-import verified {len(results)}/4 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
