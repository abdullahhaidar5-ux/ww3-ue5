#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 3 Hyper-Realistic Ground Vehicle Replacement Builder (Blender 5.3.1)
=========================================================================================
Builds 2 crisp, real-world-proportioned, smart-UV-mapped PBR `.glb` replacement meshes into
C:\\WW3_Build\\_Staging\\Converted\\Cycle3_Vehicles\\:

  1. SM_WW3_Unit_MilTechnical_HD.glb (~5.10m x 2.05m x 2.45m, +X forward, Z=0 grounded)
     - Sculpted double-cab pickup body, sloped hood, recessed radiator grille & bullbar,
       headlights, flared wheel arches, 4 knobby off-road wheels with deep rims, tinted
       windows, side mirrors, snorkel, open steel cargo bed with tubular roll-cage,
       spare tire, twin jerry cans, and bed-mounted DShK/KPV 12.7mm HMG on tripod
       pedestal with gun shield & ammo box.
     - 4 Material Slots: Mat_VehBody, Mat_DarkMetal, Mat_GlassDark, Mat_RubberTire.

  2. SM_WW3_Unit_MilDozer_HD.glb (~5.40m x 2.85m x 2.95m, +X forward, Z=0 grounded)
     - Heavy sloped concave steel dozer blade with bright cutting edge, rock guard,
       hydraulic push-arms & twin lift cylinders/pistons; armored engine hood with
       recessed louver vents & exhaust stack; slat-armored operator cab with recessed
       bulletproof glass & rooftop HVAC; twin tracked undercarriages with toothed drive
       sprockets, idlers, rollers, 36 articulated grouser track pads & armored skirts;
       rear 3-shank hydraulic ripper teeth.
     - 4 Material Slots: Mat_DozerArmor, Mat_DarkMetal, Mat_GlassDark, Mat_RubberTire.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\blender_build_c3_hd_vehicles.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle3_Vehicles")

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
    parser = argparse.ArgumentParser(description="Build Cycle 3 HD military vehicle replacement GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle3_Vehicles GLBs.")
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


class VehicleModeler:
    """Centimeter-space procedural bmesh builder with lofting, extrusions, struts, and clean Smart UVs."""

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
        mat_idx: int, rz: float = 0.0, smooth: bool = False,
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
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=vs)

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

    def add_extrude_yz(
        self, profile_yz: Sequence[Tuple[float, float]], cx: float, length_x: float,
        mat_idx: int, smooth: bool = False,
    ) -> None:
        """Extrude a closed 2D (Y, Z) polygon along X of total length_x."""
        hx = length_x * 0.5
        fv = [self.bm.verts.new((cx + hx, py, pz)) for py, pz in profile_yz]
        bv = [self.bm.verts.new((cx - hx, py, pz)) for py, pz in profile_yz]
        try:
            f1 = self.bm.faces.new(fv)
            f1.material_index = mat_idx
            f1.smooth = smooth
        except ValueError:
            pass
        try:
            f2 = self.bm.faces.new(list(reversed(bv)))
            f2.material_index = mat_idx
            f2.smooth = smooth
        except ValueError:
            pass
        n = len(profile_yz)
        for i in range(n):
            j = (i + 1) % n
            try:
                fe = self.bm.faces.new((fv[i], bv[i], bv[j], fv[j]))
                fe.material_index = mat_idx
                fe.smooth = smooth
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
        mat_tire: int, mat_metal: int,
    ) -> None:
        """Detailed off-road wheel: beveled tire carcass, 18 knobby tread blocks, deep rim, 6 spokes & hub."""
        r_rim = radius * 0.54
        hw = width * 0.5
        # Sculpted tire profile (beveled shoulders via 4 axial segments)
        self.add_cyl(cx, cy, cz, radius * 0.96, radius * 0.96, width * 0.86, 28, mat_tire, rx=90.0, smooth=True)
        for dy in (-1.0, 1.0):
            self.add_cyl(cx, cy + dy * hw * 0.78, cz, radius * 0.95, radius * 0.86, width * 0.18, 28, mat_tire,
                         rx=90.0 if dy > 0 else -90.0, smooth=True)
        # Sidewall ring
        self.add_cyl(cx, cy, cz, radius * 0.86, radius * 0.86, width * 0.96, 28, mat_tire, rx=90.0, smooth=True)

        # 18 radial knobby tread lugs (staggered outer + center blocks)
        n_lugs = 18
        for i in range(n_lugs):
            ang = (2.0 * math.pi * i) / n_lugs
            lx = cx + math.cos(ang) * (radius - 1.2)
            lz = cz + math.sin(ang) * (radius - 1.2)
            tilt_y = -math.degrees(ang)
            self.add_box(lx, cy, lz, 4.0, width * 0.34, 5.2, mat_tire, ry=tilt_y, smooth=False)
            for sy in (-1.0, 1.0):
                ang2 = ang + (math.pi / n_lugs)
                lx2 = cx + math.cos(ang2) * (radius - 1.4)
                lz2 = cz + math.sin(ang2) * (radius - 1.4)
                self.add_box(lx2, cy + sy * width * 0.30, lz2, 3.8, width * 0.24, 5.0, mat_tire,
                             ry=-math.degrees(ang2), smooth=False)

        # Deep-dish steel rim barrel + outer lip
        out_y = cy + side_sign * (hw * 0.42)
        self.add_cyl(cx, out_y, cz, r_rim, r_rim, width * 0.56, 20, mat_metal, rx=90.0, smooth=True)
        # Recessed wheel dish face + 6 forged spokes + center locking hub + 6 lug nuts
        dish_y = cy + side_sign * (hw * 0.60)
        self.add_cyl(cx, dish_y, cz, r_rim * 0.42, r_rim * 0.42, 6.0, 14, mat_metal, rx=90.0, smooth=True)
        self.add_cyl(cx, dish_y + side_sign * 4.5, cz, r_rim * 0.22, r_rim * 0.18, 6.0, 12, mat_metal, rx=90.0, smooth=True)
        for s in range(6):
            ang = (2.0 * math.pi * s) / 6.0
            sx = cx + math.cos(ang) * (r_rim * 0.58)
            sz = cz + math.sin(ang) * (r_rim * 0.58)
            self.add_box(sx, dish_y + side_sign * 1.5, sz, 4.2, 4.0, r_rim * 0.55, mat_metal,
                         ry=-math.degrees(ang) + 90.0, smooth=False)
            nx = cx + math.cos(ang) * (r_rim * 0.30)
            nz = cz + math.sin(ang) * (r_rim * 0.30)
            self.add_cyl(nx, dish_y + side_sign * 3.8, nz, 1.3, 1.3, 2.8, 6, mat_metal, rx=90.0, smooth=False)

    def finalize(self, bpy, name: str, mats: Sequence, smart_uv_angle_deg: float = 66.0):
        """Triangulate, compute outward normals, convert cm -> m, and apply clean 1:1 non-overlapping Smart UVs."""
        self.bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=0.05)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        # Convert centimeters -> meters (1 Blender unit = 1m, UE Interchange multiplies by 100)
        # Ground cleanly so min_z == 0.0000m and center XY around origin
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

        # Ensure clean 1:1 non-overlapping Smart UV projection in [0, 1]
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
# VEHICLE 1: SM_WW3_Unit_MilTechnical_HD (~5.10m x 2.05m x 2.45m)
# ==============================================================================
def build_mil_technical_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Armored modern Toyota-style double-cab combat technical with DShK/KPV 12.7mm HMG."""
    MAT_BODY, MAT_METAL, MAT_GLASS, MAT_TIRE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_VehBody",    (0.49, 0.44, 0.33, 1.0), 0.16, 0.58, 0.48),
        ("Mat_DarkMetal",  (0.11, 0.12, 0.13, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassDark",  (0.06, 0.12, 0.16, 1.0), 0.36, 0.10, 0.85),
        ("Mat_RubberTire", (0.09, 0.09, 0.10, 1.0), 0.03, 0.86, 0.25),
    ])
    m = VehicleModeler(bmesh, Euler, Matrix, Vector)

    # 1. Ladder-frame chassis rails, crossmembers, differentials & exhaust (Z = 28..48)
    for sy in (-1.0, 1.0):
        m.add_box(0.0, sy * 42.0, 42.0, 480.0, 10.0, 12.0, MAT_METAL)
        # Rear leaf springs & front coil struts
        m.add_box(-152.0, sy * 46.0, 38.0, 96.0, 7.0, 6.0, MAT_METAL)
        m.add_strut((158.0, sy * 48.0, 40.0), (158.0, sy * 56.0, 74.0), 4.5, 4.5, 8, MAT_METAL)
        # Heavy side rock-slider step rails
        m.add_box(55.0, sy * 91.0, 48.0, 185.0, 12.0, 6.0, MAT_METAL)
        m.add_strut((130.0, sy * 62.0, 44.0), (130.0, sy * 90.0, 48.0), 2.5, 2.5, 6, MAT_METAL)
        m.add_strut((-20.0, sy * 62.0, 44.0), (-20.0, sy * 90.0, 48.0), 2.5, 2.5, 6, MAT_METAL)

    for cx in (-225.0, -152.0, -40.0, 60.0, 158.0, 225.0):
        m.add_box(cx, 0.0, 42.0, 10.0, 86.0, 10.0, MAT_METAL)
    # Front & rear axle tubes + differentials
    for ax in (-152.0, 158.0):
        m.add_cyl_y(ax, -76.0, 76.0, 44.0, 5.5, 5.5, 10, MAT_METAL)
        m.add_cyl_x(ax - 12.0, ax + 12.0, 0.0, 44.0, 12.0, 12.0, 12, MAT_METAL)
    # Front armored skid plate & exhaust pipe
    m.add_box(224.0, 0.0, 38.0, 56.0, 78.0, 4.0, MAT_METAL, ry=-24.0)
    m.add_cyl_x(-242.0, 80.0, 32.0, 34.0, 3.2, 3.2, 8, MAT_METAL)

    # 2. 4 Off-road wheels (radius 44 cm -> center Z=44 -> bottom EXACTLY Z=0.0!)
    for wx in (158.0, -152.0):
        for sy in (-1.0, 1.0):
            m.add_offroad_wheel(wx, sy * 82.0, 44.0, radius=44.0, width=30.0, side_sign=sy,
                                mat_tire=MAT_TIRE, mat_metal=MAT_METAL)
            # Flared off-road wheel arches & rear mudflaps
            for a_idx, (dx, dz, ry) in enumerate([(-42.0, 82.0, 36.0), (0.0, 99.0, 0.0), (42.0, 82.0, -36.0)]):
                m.add_box(wx + dx, sy * 87.0, dz, 42.0, 20.0, 7.0, MAT_BODY if a_idx == 1 else MAT_METAL, ry=ry)
            m.add_box(wx - 48.0, sy * 84.0, 34.0, 3.5, 28.0, 34.0, MAT_TIRE)

    # 3. Sculpted double-cab body & sloped hood (X = -20..+242)
    # Cab floor & rocker panels
    m.add_box(66.0, 0.0, 62.0, 196.0, 174.0, 26.0, MAT_BODY)
    # Sculpted cab side door panels (recessed beltline + lower armor appliqué)
    for sy in (-1.0, 1.0):
        # Front & rear door skins with crisp panel gap at X = +52
        m.add_box(94.0, sy * 85.0, 92.0, 82.0, 10.0, 44.0, MAT_BODY)
        m.add_box(13.0, sy * 85.0, 92.0, 76.0, 10.0, 44.0, MAT_BODY)
        # Side armor trim strip & door handles
        m.add_box(55.0, sy * 90.5, 76.0, 162.0, 3.0, 10.0, MAT_METAL)
        m.add_box(70.0, sy * 91.0, 98.0, 14.0, 3.5, 4.5, MAT_METAL)
        m.add_box(-6.0, sy * 91.0, 98.0, 14.0, 3.5, 4.5, MAT_METAL)
        # Front fender sides around wheel well
        m.add_box(205.0, sy * 84.0, 84.0, 68.0, 12.0, 38.0, MAT_BODY)
        m.add_box(158.0, sy * 84.0, 104.0, 90.0, 12.0, 18.0, MAT_BODY)

    # Sloped hood & center intake scoop (XZ profile extruded across Y = 158)
    hood_prof = [
        (134.0, 68.0), (242.0, 68.0), (243.0, 96.0), (235.0, 100.0), (134.0, 114.0),
    ]
    m.add_extrude_xz(hood_prof, 0.0, 158.0, MAT_BODY)
    # Hood power bulge + intercooler scoop
    m.add_frustum(184.0, 0.0, 105.0, 56.0, 52.0, 42.0, 40.0, 8.0, MAT_BODY)
    m.add_box(196.0, 0.0, 111.0, 16.0, 36.0, 6.0, MAT_METAL)

    # Front recessed grille, headlights & heavy steel bullbar (front at X = +255)
    m.add_box(241.0, 0.0, 83.0, 5.0, 86.0, 24.0, MAT_METAL)
    for gz in (75.0, 80.0, 85.0, 90.0):
        m.add_box(244.0, 0.0, gz, 2.5, 80.0, 2.2, MAT_METAL)
    for sy in (-1.0, 1.0):
        # Headlight housing + lens + brush guard bar
        m.add_box(240.0, sy * 62.0, 83.0, 6.0, 30.0, 16.0, MAT_METAL)
        m.add_box(242.5, sy * 62.0, 83.0, 3.0, 25.0, 12.0, MAT_GLASS)
        m.add_box(248.0, sy * 64.0, 83.0, 2.0, 34.0, 2.5, MAT_METAL)
        m.add_box(248.0, sy * 64.0, 92.0, 2.0, 34.0, 2.5, MAT_METAL)
    # Welded bullbar bumper, winch, shackles & tubular A-bar
    m.add_box(248.0, 0.0, 58.0, 14.0, 188.0, 20.0, MAT_METAL)
    m.add_box(249.0, 0.0, 62.0, 16.0, 38.0, 14.0, MAT_METAL)  # Winch mount
    m.add_cyl_y(253.0, -14.0, 14.0, 62.0, 6.5, 6.5, 12, MAT_METAL)  # Winch drum
    for sy in (-1.0, 1.0):
        m.add_box(255.0, sy * 34.0, 56.0, 6.0, 5.0, 9.0, MAT_METAL)  # Recovery shackle
        m.add_strut((250.0, sy * 36.0, 68.0), (249.0, sy * 28.0, 102.0), 2.8, 2.8, 8, MAT_METAL)
        m.add_strut((250.0, sy * 86.0, 68.0), (248.0, sy * 82.0, 96.0), 2.4, 2.4, 8, MAT_METAL)
        m.add_strut((249.0, sy * 28.0, 102.0), (248.0, sy * 82.0, 96.0), 2.4, 2.4, 8, MAT_METAL)
    m.add_strut((249.0, -28.0, 102.0), (249.0, 28.0, 102.0), 2.8, 2.8, 8, MAT_METAL)

    # 4. Double-cab greenhouse, tinted windows, pillars, mirrors & snorkel
    # Roof shell
    m.add_frustum(42.0, 0.0, 160.0, 126.0, 154.0, 114.0, 144.0, 12.0, MAT_BODY)
    # Armored cab rear wall (below + flanking rear window)
    m.add_box(-25.0, 0.0, 134.0, 10.0, 162.0, 48.0, MAT_BODY)
    m.add_box(-27.0, 0.0, 140.0, 7.0, 106.0, 32.0, MAT_GLASS)
    # Front sloped windshield frame & glass
    m.add_box(114.0, 0.0, 138.0, 8.0, 146.0, 56.0, MAT_GLASS, ry=-36.0)
    # Windshield wipers
    for wy in (-26.0, 24.0):
        m.add_strut((128.0, wy, 116.0), (110.0, wy + 18.0, 142.0), 1.0, 1.0, 6, MAT_METAL)
    # A, B, C pillars & side window glass
    for sy in (-1.0, 1.0):
        m.add_strut((133.0, sy * 77.0, 112.0), (96.0, sy * 71.0, 166.0), 4.5, 4.0, 6, MAT_BODY)  # A-pillar
        m.add_strut((52.0, sy * 79.0, 112.0), (50.0, sy * 71.0, 166.0), 5.0, 4.5, 6, MAT_BODY)   # B-pillar
        m.add_strut((-24.0, sy * 79.0, 112.0), (-19.0, sy * 71.0, 166.0), 6.0, 5.5, 6, MAT_BODY) # C-pillar
        # Side door glass panels (front + rear)
        m.add_box(88.0, sy * 75.0, 138.0, 54.0, 4.0, 42.0, MAT_GLASS, rx=sy * 10.0)
        m.add_box(15.0, sy * 75.0, 138.0, 58.0, 4.0, 42.0, MAT_GLASS, rx=sy * 10.0)
        # Side mirrors (reaching Y = ±102.5 cm -> 2.05m total width!)
        m.add_strut((104.0, sy * 83.0, 114.0), (102.0, sy * 97.0, 120.0), 1.8, 1.8, 6, MAT_METAL)
        m.add_box(100.0, sy * 97.5, 122.0, 10.0, 10.0, 16.0, MAT_METAL)
        m.add_box(94.5, sy * 97.5, 122.0, 2.0, 8.0, 13.0, MAT_GLASS)
    # Right-side raised snorkel intake
    m.add_cyl_x(138.0, 164.0, -89.0, 104.0, 4.2, 4.2, 10, MAT_METAL)
    m.add_strut((138.0, -89.0, 104.0), (102.0, -81.0, 166.0), 4.0, 4.0, 10, MAT_METAL)
    m.add_box(100.0, -81.0, 173.0, 11.0, 10.0, 12.0, MAT_METAL)

    # 5. Open recessed steel cargo bed (X = -252..-32) + tubular roll-cage + spare tire & jerry cans
    # Ribbed bed floor
    m.add_box(-142.0, 0.0, 64.0, 218.0, 166.0, 10.0, MAT_BODY)
    for ry in range(-66, 67, 16):
        m.add_box(-142.0, float(ry), 70.0, 210.0, 5.0, 2.5, MAT_METAL)
    # Left/right bed walls & wheelhouse tubs inside bed
    for sy in (-1.0, 1.0):
        m.add_box(-142.0, sy * 84.0, 91.0, 218.0, 10.0, 46.0, MAT_BODY)
        m.add_box(-142.0, sy * 88.0, 115.0, 218.0, 12.0, 4.0, MAT_METAL)  # Top rail cap
        m.add_box(-152.0, sy * 64.0, 80.0, 84.0, 28.0, 24.0, MAT_BODY)     # Inner wheelhouse tub
        # Rear corner taillights
        m.add_box(-251.5, sy * 78.0, 92.0, 4.0, 14.0, 24.0, MAT_GLASS)
    # Front bed bulkhead & rear tailgate (with latch)
    m.add_box(-36.0, 0.0, 91.0, 8.0, 166.0, 46.0, MAT_BODY)
    m.add_box(-248.0, 0.0, 90.0, 8.0, 164.0, 44.0, MAT_BODY)
    m.add_box(-252.5, 0.0, 104.0, 3.0, 22.0, 6.0, MAT_METAL)
    # Rear heavy steel bumper + tow pintle (reaches X = -255 -> 5.10m total length)
    m.add_box(-250.0, 0.0, 54.0, 10.0, 184.0, 14.0, MAT_METAL)
    m.add_box(-254.0, 0.0, 52.0, 6.0, 16.0, 10.0, MAT_METAL)

    # Welded tubular roll-cage above cargo bed
    for sy in (-1.0, 1.0):
        m.add_strut((-44.0, sy * 82.0, 116.0), (-48.0, sy * 74.0, 178.0), 3.2, 3.2, 8, MAT_METAL)
        m.add_strut((-238.0, sy * 82.0, 116.0), (-228.0, sy * 74.0, 176.0), 3.0, 3.0, 8, MAT_METAL)
        m.add_strut((-48.0, sy * 74.0, 178.0), (-228.0, sy * 74.0, 176.0), 3.0, 3.0, 8, MAT_METAL)
        m.add_strut((-48.0, sy * 74.0, 178.0), (-118.0, sy * 82.0, 116.0), 2.5, 2.5, 8, MAT_METAL)
    m.add_strut((-48.0, -74.0, 178.0), (-48.0, 74.0, 178.0), 3.2, 3.2, 8, MAT_METAL)
    m.add_strut((-228.0, -74.0, 176.0), (-228.0, 74.0, 176.0), 3.0, 3.0, 8, MAT_METAL)

    # Spare tire inside front-left of bed & twin jerry cans in rear-right
    m.add_cyl(-72.0, 52.0, 102.0, 36.0, 36.0, 24.0, 18, MAT_TIRE, rx=90.0, rz=12.0)
    m.add_cyl(-72.0, 54.0, 102.0, 20.0, 20.0, 25.0, 12, MAT_METAL, rx=90.0, rz=12.0)
    for jx in (-214.0, -192.0):
        m.add_box(jx, -58.0, 92.0, 17.0, 32.0, 44.0, MAT_BODY)
        m.add_box(jx, -58.0, 116.0, 12.0, 18.0, 4.0, MAT_METAL)  # Carry handle
        m.add_cyl(jx, -66.0, 116.0, 2.8, 2.8, 4.0, 8, MAT_METAL)  # Cap
    # Ammo crate strapped in bed
    m.add_box(-206.0, 46.0, 84.0, 54.0, 36.0, 28.0, MAT_METAL)

    # 6. Bed-Mounted DShK / KPV 12.7mm Heavy Machine Gun on Tripod Pedestal + Gun Shield (Z up to 228 cm)
    gx, gy = -132.0, 0.0
    # Tripod legs + central pintle column
    m.add_cyl(gx, gy, 118.0, 6.5, 5.5, 96.0, 12, MAT_METAL)
    for leg_ang in (0.0, 120.0, 240.0):
        la = math.radians(leg_ang)
        m.add_strut((gx, gy, 115.0), (gx + math.cos(la) * 34.0, gy + math.sin(la) * 34.0, 70.0), 3.0, 3.0, 8, MAT_METAL)
    # Traversing cradle yoke
    m.add_box(gx, gy, 168.0, 18.0, 22.0, 8.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_box(gx, sy * 10.0, 178.0, 12.0, 4.0, 18.0, MAT_METAL)

    # Armored V-angled Gun Shield (Z = 158..214)
    for sy in (-1.0, 1.0):
        m.add_box(gx + 16.0, sy * 20.0, 186.0, 4.0, 32.0, 52.0, MAT_METAL, rz=-sy * 16.0)
    m.add_box(gx + 21.0, 0.0, 168.0, 4.0, 18.0, 18.0, MAT_METAL)  # Lower shield apron

    # 12.7mm Receiver, fluted barrel, slotted muzzle brake, sights, spade grips & 50rd ammo box
    m.add_box(gx - 6.0, 0.0, 188.0, 64.0, 14.0, 16.0, MAT_METAL)       # Receiver
    m.add_box(gx + 20.0, 0.0, 198.0, 16.0, 10.0, 8.0, MAT_METAL)       # Feed cover
    m.add_cyl_x(gx + 26.0, gx + 128.0, 0.0, 189.0, 4.2, 2.8, 12, MAT_METAL)  # Heavy finned barrel
    m.add_cyl_x(gx + 26.0, gx + 70.0, 0.0, 189.0, 5.2, 5.2, 12, MAT_METAL)   # Cooling jacket
    m.add_cyl_x(gx + 30.0, gx + 104.0, 0.0, 182.0, 2.2, 2.2, 8, MAT_METAL)   # Gas piston tube
    m.add_box(gx + 132.0, 0.0, 189.0, 14.0, 7.5, 6.5, MAT_METAL)       # Slotted DShK muzzle brake
    # Rear spade grips & reflex sight
    m.add_box(gx - 42.0, 0.0, 188.0, 10.0, 18.0, 12.0, MAT_METAL)
    for sy in (-1.0, 1.0):
        m.add_cyl(gx - 46.0, sy * 9.0, 188.0, 1.6, 1.6, 14.0, 8, MAT_METAL)
    m.add_box(gx - 10.0, 4.0, 201.0, 14.0, 5.0, 7.0, MAT_METAL)
    # Side-mounted 50-rd steel ammo box + belt chute
    m.add_box(gx + 4.0, -21.0, 184.0, 28.0, 16.0, 22.0, MAT_BODY)
    m.add_box(gx + 4.0, -12.0, 190.0, 14.0, 8.0, 6.0, MAT_METAL)

    # Tall tactical whip antenna on cab roof / rear corner (reaches Z = 245 cm -> 2.45m!)
    m.add_cyl(-22.0, -68.0, 174.0, 3.0, 2.5, 8.0, 8, MAT_METAL)
    m.add_cyl(-22.0, -68.0, 210.0, 1.0, 0.4, 70.0, 6, MAT_METAL)

    return m.finalize(bpy, "SM_WW3_Unit_MilTechnical_HD", mats)


# ==============================================================================
# VEHICLE 2: SM_WW3_Unit_MilDozer_HD (~5.40m x 2.85m x 2.95m)
# ==============================================================================
def build_mil_dozer_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Armored military combat engineer bulldozer (IDF D9R / US D7G inspired)."""
    MAT_ARMOR, MAT_METAL, MAT_GLASS, MAT_TIRE = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_DozerArmor", (0.44, 0.43, 0.32, 1.0), 0.24, 0.64, 0.44),
        ("Mat_DarkMetal",  (0.12, 0.13, 0.14, 1.0), 0.86, 0.36, 0.60),
        ("Mat_GlassDark",  (0.06, 0.13, 0.17, 1.0), 0.38, 0.10, 0.85),
        ("Mat_RubberTire", (0.10, 0.10, 0.10, 1.0), 0.04, 0.88, 0.24),
    ])
    m = VehicleModeler(bmesh, Euler, Matrix, Vector)

    # 1. Twin Tracked Undercarriages (Y = ±102, X = -175..+145, Z = 0..88)
    for sy in (-1.0, 1.0):
        ty = sy * 102.0
        # Heavy track roller frame beam
        m.add_box(-16.0, ty, 44.0, 268.0, 32.0, 30.0, MAT_METAL)
        # Rear toothed drive sprocket (X = -142, Z = 44, R = 36)
        m.add_cyl(-142.0, ty, 44.0, 34.0, 34.0, 34.0, 18, MAT_METAL, rx=90.0)
        m.add_cyl(-142.0, ty + sy * 18.0, 44.0, 20.0, 16.0, 14.0, 12, MAT_ARMOR, rx=90.0)
        for t in range(14):
            ang = (2.0 * math.pi * t) / 14.0
            m.add_box(-142.0 + math.cos(ang) * 35.5, ty, 44.0 + math.sin(ang) * 35.5,
                      4.5, 22.0, 5.5, MAT_METAL, ry=-math.degrees(ang), smooth=False)
        # Front idler wheel (X = +116, Z = 44, R = 36)
        m.add_cyl(116.0, ty, 44.0, 36.0, 36.0, 34.0, 18, MAT_METAL, rx=90.0)
        m.add_cyl(116.0, ty + sy * 16.0, 44.0, 18.0, 18.0, 12.0, 12, MAT_METAL, rx=90.0)
        # 6 bottom road rollers (Z = 21, R = 16 -> pad thickness 5 cm below -> Z=0!)
        for rx_pos in (-104.0, -64.0, -24.0, 16.0, 56.0, 92.0):
            m.add_cyl(rx_pos, ty, 21.0, 15.5, 15.5, 40.0, 12, MAT_METAL, rx=90.0)
        # 2 top carrier rollers
        for cx_pos in (-55.0, 38.0):
            m.add_cyl(cx_pos, ty, 73.0, 11.0, 11.0, 38.0, 10, MAT_METAL, rx=90.0)

        # Articulated grouser track belt + 38 individual track pads resting cleanly at Z=0.0!
        # Bottom run (Z = 0..5), Top run (Z = 82..87), Front arc, Rear arc
        for px in range(-138, 122, 22):
            # Bottom pad (bottom exactly at Z = 0.0)
            m.add_box(float(px), ty, 3.0, 19.0, 54.0, 6.0, MAT_METAL)
            m.add_box(float(px), ty, 0.9, 5.0, 52.0, 1.8, MAT_TIRE)  # Rubber road pad grouser at Z=0
            # Top pad
            m.add_box(float(px), ty, 84.5, 19.0, 54.0, 5.5, MAT_METAL)
            m.add_box(float(px), ty, 87.8, 5.0, 52.0, 1.8, MAT_TIRE)
        # Front & rear curved track wrap pads
        for end_x, start_deg, end_deg in [(116.0, -70.0, 75.0), (-142.0, 105.0, 250.0)]:
            for step in range(6):
                deg = start_deg + (end_deg - start_deg) * (step / 5.0)
                rad = math.radians(deg)
                px = end_x + math.cos(rad) * 40.5
                pz = 44.0 + math.sin(rad) * 40.5
                m.add_box(px, ty, pz, 5.5, 54.0, 18.0, MAT_METAL, ry=-deg)
                m.add_box(end_x + math.cos(rad) * 43.2, ty, 44.0 + math.sin(rad) * 43.2,
                          2.0, 52.0, 5.0, MAT_TIRE, ry=-deg)

        # Heavy armored track skirts & final-drive guard
        m.add_box(-16.0, ty + sy * 32.0, 74.0, 294.0, 10.0, 38.0, MAT_ARMOR)
        m.add_box(-16.0, ty, 94.0, 296.0, 62.0, 8.0, MAT_ARMOR)
        m.add_box(-142.0, ty + sy * 33.0, 52.0, 74.0, 12.0, 56.0, MAT_ARMOR)

    # 2. Main Armored Hull Tub & Sloped Engine Hood (X = -180..+145, Y = ±72)
    m.add_box(-22.0, 0.0, 66.0, 315.0, 142.0, 62.0, MAT_ARMOR)
    # Sloped engine hood (X = +10..+148)
    hood_prof = [
        (10.0, 96.0), (146.0, 96.0), (148.0, 152.0), (126.0, 174.0), (10.0, 182.0),
    ]
    m.add_extrude_xz(hood_prof, 0.0, 134.0, MAT_ARMOR)
    # Front armored radiator grille & armored brush guard
    m.add_box(147.0, 0.0, 126.0, 6.0, 104.0, 44.0, MAT_METAL)
    for gz in range(108, 145, 7):
        m.add_box(150.5, 0.0, float(gz), 3.0, 98.0, 2.8, MAT_METAL)
    # Side recessed engine cooling louver vents
    for sy in (-1.0, 1.0):
        m.add_box(82.0, sy * 68.5, 136.0, 94.0, 4.0, 42.0, MAT_METAL)
        for lx in range(42, 124, 10):
            m.add_box(float(lx), sy * 70.5, 136.0, 4.0, 3.0, 36.0, MAT_ARMOR, rz=sy * 18.0)
        # Twin forward floodlights on armored brackets
        m.add_box(134.0, sy * 54.0, 174.0, 16.0, 18.0, 14.0, MAT_METAL)
        m.add_box(142.5, sy * 54.0, 174.0, 3.0, 13.0, 10.0, MAT_GLASS)
    # Vertical armored exhaust stack + rain cap + air pre-cleaner
    m.add_cyl(56.0, -44.0, 214.0, 8.5, 8.5, 78.0, 12, MAT_METAL)
    m.add_cyl(56.0, -44.0, 206.0, 12.0, 12.0, 44.0, 12, MAT_METAL)  # Perforated heat shield
    m.add_box(52.0, -44.0, 255.0, 18.0, 14.0, 3.0, MAT_METAL, ry=-18.0)
    m.add_cyl(92.0, 42.0, 192.0, 7.0, 7.0, 26.0, 10, MAT_METAL)
    m.add_cyl(92.0, 42.0, 208.0, 13.0, 11.0, 10.0, 12, MAT_METAL)

    # 3. Heavy Slat-Armored Operator Cab (X = -140..+15, Z = 135..295 = 2.95m!)
    # Armored cab base & sloped upper shell
    m.add_box(-64.0, 0.0, 134.0, 152.0, 156.0, 76.0, MAT_ARMOR)
    m.add_frustum(-66.0, 0.0, 172.0, 148.0, 152.0, 128.0, 134.0, 104.0, MAT_ARMOR)
    # Rooftop armored HVAC unit + warning beacon (top at Z = 295 cm!)
    m.add_box(-76.0, 0.0, 284.0, 88.0, 96.0, 18.0, MAT_ARMOR)
    m.add_box(-76.0, 0.0, 284.0, 92.0, 66.0, 10.0, MAT_METAL)
    m.add_cyl(-24.0, 42.0, 285.0, 6.0, 5.0, 18.0, 10, MAT_GLASS)
    # Recessed bulletproof windows (front, rear, left, right)
    m.add_box(4.0, 0.0, 224.0, 6.0, 108.0, 56.0, MAT_GLASS, ry=-10.0)
    m.add_box(-132.0, 0.0, 224.0, 6.0, 100.0, 52.0, MAT_GLASS, ry=10.0)
    for sy in (-1.0, 1.0):
        m.add_box(-66.0, sy * 72.0, 224.0, 96.0, 6.0, 54.0, MAT_GLASS, rx=sy * 6.0)
        # Side access ladders & grab rails
        m.add_box(-62.0, sy * 88.0, 126.0, 52.0, 14.0, 6.0, MAT_METAL)
        m.add_strut((-40.0, sy * 84.0, 130.0), (-40.0, sy * 82.0, 200.0), 2.2, 2.2, 6, MAT_METAL)
        m.add_strut((-86.0, sy * 84.0, 130.0), (-86.0, sy * 82.0, 200.0), 2.2, 2.2, 6, MAT_METAL)

    # 3D Bar/Slat Armor Cage around operator cab (stand-off brackets + horizontal & vertical slats)
    for sy in (-1.0, 1.0):
        # Stand-off brackets & vertical uprights on sides
        for bx in (-126.0, -66.0, -6.0):
            m.add_strut((bx, sy * 74.0, 184.0), (bx, sy * 92.0, 184.0), 2.5, 2.5, 6, MAT_METAL)
            m.add_strut((bx, sy * 68.0, 266.0), (bx, sy * 90.0, 266.0), 2.5, 2.5, 6, MAT_METAL)
            m.add_box(bx, sy * 91.0, 225.0, 4.0, 4.0, 86.0, MAT_METAL)
        # 6 horizontal side armor slats
        for sz in range(186, 266, 15):
            m.add_box(-66.0, sy * 92.5, float(sz), 132.0, 3.5, 4.0, MAT_METAL)
    # Front & rear slat armor bars
    for fx, fz_list in [(16.0, range(190, 265, 14)), (-146.0, range(190, 265, 14))]:
        for sy in (-56.0, 0.0, 56.0):
            m.add_box(fx, sy, 226.0, 4.0, 4.0, 80.0, MAT_METAL)
            m.add_strut((fx - (14.0 if fx > 0 else -14.0), sy, 186.0), (fx, sy, 186.0), 2.5, 2.5, 6, MAT_METAL)
            m.add_strut((fx - (14.0 if fx > 0 else -14.0), sy, 264.0), (fx, sy, 264.0), 2.5, 2.5, 6, MAT_METAL)
        for sz in fz_list:
            m.add_box(fx, 0.0, float(sz), 3.5, 126.0, 4.0, MAT_METAL)

    # 4. Heavy Sloped Front Concave Steel Dozer Blade (X = +195..+270, Y = ±142.5 -> 2.85m wide!)
    # Concave C-section blade profile extruded across 285 cm width
    blade_prof = [
        (266.0,   1.5),
        (246.0,  16.0),
        (228.0,  46.0),
        (224.0,  82.0),
        (234.0, 118.0),
        (250.0, 138.0),
        (236.0, 142.0),
        (214.0, 120.0),
        (206.0,  82.0),
        (210.0,  44.0),
        (228.0,  14.0),
        (254.0,   1.5),
    ]
    m.add_extrude_xz(blade_prof, 0.0, 275.0, MAT_ARMOR, smooth=False)
    # Bolted forged-steel lower cutting edge & left/right angled end-bits (exact width 285 cm)
    m.add_box(261.0, 0.0, 7.0, 18.0, 285.0, 12.0, MAT_METAL, ry=28.0)
    for sy in (-1.0, 1.0):
        # Curved blade end cheek plates
        m.add_box(236.0, sy * 139.0, 72.0, 56.0, 7.0, 136.0, MAT_ARMOR)
        m.add_box(258.0, sy * 139.0, 18.0, 22.0, 8.0, 32.0, MAT_METAL)
    # Rear vertical blade stiffener ribs & push-arm mounting lugs
    for ry in (-104.0, -56.0, 0.0, 56.0, 104.0):
        m.add_box(210.0, float(ry), 70.0, 20.0, 8.0, 118.0, MAT_ARMOR)
    # Top perforated steel rock/spill guard (Z = 140..164)
    m.add_box(236.0, 0.0, 152.0, 6.0, 266.0, 24.0, MAT_METAL, ry=16.0)
    for px in range(-120, 121, 24):
        m.add_box(234.0, float(px), 152.0, 9.0, 5.0, 26.0, MAT_ARMOR, ry=16.0)

    # Heavy Box-Section Push Arms & Diagonal Struts (track trunnions X=-45 to blade X=+212)
    for sy in (-1.0, 1.0):
        m.add_strut((-45.0, sy * 134.0, 48.0), (208.0, sy * 104.0, 36.0), 10.5, 10.5, 8, MAT_ARMOR)
        m.add_strut((85.0, sy * 116.0, 44.0), (206.0, sy * 56.0, 64.0), 6.5, 6.5, 8, MAT_METAL)
        # Trunnion ball-joint housing
        m.add_cyl(-45.0, sy * 134.0, 48.0, 14.0, 14.0, 14.0, 12, MAT_METAL, rx=90.0)
        # Twin Hydraulic Lift Cylinders (hood bracket -> blade lift bracket)
        m.add_box(138.0, sy * 54.0, 162.0, 18.0, 16.0, 18.0, MAT_ARMOR)
        m.add_strut((142.0, sy * 54.0, 160.0), (186.0, sy * 54.0, 114.0), 8.5, 8.5, 12, MAT_METAL)   # Cylinder barrel
        m.add_strut((186.0, sy * 54.0, 114.0), (212.0, sy * 54.0, 82.0), 4.6, 4.6, 12, MAT_METAL)    # Chrome piston rod

    # 5. Rear 3-Shank Hydraulic Ripper Assembly (X = -270..-175 -> total length 5.40m!)
    # Rear parallelogram mounting frame
    m.add_box(-184.0, 0.0, 86.0, 26.0, 136.0, 74.0, MAT_ARMOR)
    for sy in (-1.0, 1.0):
        m.add_strut((-186.0, sy * 50.0, 118.0), (-234.0, sy * 50.0, 106.0), 6.5, 6.5, 8, MAT_ARMOR)
        m.add_strut((-186.0, sy * 50.0, 62.0), (-234.0, sy * 50.0, 80.0), 7.5, 7.5, 8, MAT_ARMOR)
        # Twin ripper hydraulic lift/tilt cylinders
        m.add_strut((-176.0, sy * 34.0, 132.0), (-212.0, sy * 34.0, 116.0), 7.0, 7.0, 10, MAT_METAL)
        m.add_strut((-212.0, sy * 34.0, 116.0), (-234.0, sy * 34.0, 100.0), 4.0, 4.0, 10, MAT_METAL)
    # Transverse heavy ripper toolbeam
    m.add_box(-236.0, 0.0, 92.0, 24.0, 168.0, 28.0, MAT_ARMOR)
    # 3 Curved Forged Ripper Shanks & Replaceable Teeth (reaching X = -270)
    shank_prof = [
        (-226.0, 116.0), (-246.0, 116.0), (-252.0, 66.0), (-270.0, 20.0),
        (-256.0, 16.0), (-236.0, 60.0),
    ]
    for ry in (-66.0, 0.0, 66.0):
        m.add_extrude_xz(shank_prof, ry, 11.0, MAT_METAL, smooth=False)
        m.add_box(-236.0, ry, 92.0, 32.0, 18.0, 34.0, MAT_ARMOR)  # Ripper pocket collar

    return m.finalize(bpy, "SM_WW3_Unit_MilDozer_HD", mats)


# ==============================================================================
# Export & Verification
# ==============================================================================
def export_and_verify_glb(bpy, obj, out_path: Path) -> Dict[str, object]:
    from mathutils import Vector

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

    # Compute exact world bounds
    pts = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    xs = [p.x for p in pts]
    ys = [p.y for p in pts]
    zs = [p.z for p in pts]
    min_pt = [round(min(xs), 4), round(min(ys), 4), round(min(zs), 4)]
    max_pt = [round(max(xs), 4), round(max(ys), 4), round(max(zs), 4)]
    dims_m = [round(max(xs) - min(xs), 3), round(max(ys) - min(ys), 3), round(max(zs) - min(zs), 3)]

    # Verify non-empty material slots
    used_mat_indices = {p.material_index for p in obj.data.polygons}
    mats = [m.name for m in obj.data.materials]
    empty_slots = [mats[i] for i in range(len(mats)) if i not in used_mat_indices]

    uv_layers = [u.name for u in obj.data.uv_layers]
    uv_data = obj.data.uv_layers.active.data if obj.data.uv_layers.active else []
    uv_us = [d.uv.x for d in uv_data]
    uv_vs = [d.uv.y for d in uv_data]
    uv_bounds = (
        [round(min(uv_us), 4), round(min(uv_vs), 4), round(max(uv_us), 4), round(max(uv_vs), 4)]
        if uv_us else []
    )
    size_bytes = out_path.stat().st_size if out_path.is_file() else 0

    if len(mats) != 4 or empty_slots or not uv_layers or not uv_bounds or size_bytes <= 4096:
        raise RuntimeError(
            f"Validation failed for {out_path.name}: mats={mats}, empty={empty_slots}, uvs={uv_layers}, bytes={size_bytes}"
        )

    return {
        "name": obj.name,
        "path": str(out_path),
        "bytes": size_bytes,
        "verts": len(obj.data.vertices),
        "tris": len(obj.data.polygons),
        "bounds_min_m": min_pt,
        "bounds_max_m": max_pt,
        "dims_m": dims_m,
        "materials": mats,
        "empty_slots": empty_slots,
        "uv_layers": uv_layers,
        "uv_bounds": uv_bounds,
    }


def build_all(out_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    builders: List[Tuple[str, Callable]] = [
        ("SM_WW3_Unit_MilTechnical_HD", lambda: build_mil_technical_hd(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Unit_MilDozer_HD",     lambda: build_mil_dozer_hd(bpy, bmesh, Euler, Matrix, Vector)),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn in builders:
        _clear_scene(bpy)
        obj = fn()
        info = export_and_verify_glb(bpy, obj, out_dir / f"{stem}.glb")
        results.append(info)
        print(
            f"  [OK] {stem}.glb | {info['bytes']:,d} B | {info['verts']:,d}v / {info['tris']:,d} tris | "
            f"dims={info['dims_m']}m | z_min={info['bounds_min_m'][2]}m | mats={info['materials']}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 2 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle3_vehicles_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle3Vehicles] Built {len(results)}/2 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
