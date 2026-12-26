#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 3 Iconic Global Landmarks & Google Street View Props (Blender 5.3.1)
=========================================================================================
Builds 10 crisp high-detail GLBs with world-metric 2.4m UVs, Z-up orientation
(glTF Y-up exported -> UE Z-up cm), bottom resting cleanly at Z=0, and PBR slot names:
  Mat_Concrete, Mat_Plaster, Mat_Brick, Mat_Stone, Mat_RoofTile,
  Mat_MetalRust, Mat_Metal, Mat_GlassDark, Mat_Wood, Mat_Asphalt, Mat_CarPaint

Output directory:
  C:\\WW3_Build\\_Staging\\Converted\\Cycle3_Landmarks\\

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\blender_build_c3_landmarks_and_streetview.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Dict, List, Sequence, Tuple

DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle3_Landmarks")
METRIC_UV_SCALE_CM = 240.0

# (Name, BaseColor RGBA, Metallic, Roughness, Specular)
MAT_SPECS: List[Tuple[str, Tuple[float, float, float, float], float, float, float]] = [
    ("Mat_Concrete",  (0.42, 0.43, 0.44, 1.0), 0.02, 0.84, 0.34),
    ("Mat_Plaster",   (0.68, 0.64, 0.56, 1.0), 0.00, 0.86, 0.26),
    ("Mat_Brick",     (0.47, 0.20, 0.14, 1.0), 0.00, 0.85, 0.30),
    ("Mat_Stone",     (0.55, 0.52, 0.46, 1.0), 0.00, 0.86, 0.28),
    ("Mat_RoofTile",  (0.54, 0.21, 0.13, 1.0), 0.04, 0.68, 0.40),
    ("Mat_MetalRust", (0.24, 0.19, 0.16, 1.0), 0.76, 0.52, 0.54),
    ("Mat_Metal",     (0.36, 0.39, 0.41, 1.0), 0.86, 0.34, 0.62),
    ("Mat_GlassDark", (0.06, 0.12, 0.17, 1.0), 0.38, 0.12, 0.85),
    ("Mat_Wood",      (0.33, 0.21, 0.13, 1.0), 0.00, 0.78, 0.32),
    ("Mat_Asphalt",   (0.11, 0.11, 0.12, 1.0), 0.00, 0.90, 0.22),
    ("Mat_CarPaint",  (0.18, 0.32, 0.46, 1.0), 0.25, 0.30, 0.65),
]

M_CONCRETE   = 0
M_PLASTER    = 1
M_BRICK      = 2
M_STONE      = 3
M_ROOFTILE   = 4
M_METAL_RUST = 5
M_METAL      = 6
M_GLASS      = 7
M_WOOD       = 8
M_ASPHALT    = 9
M_CARPAINT   = 10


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


def _create_materials(bpy) -> List:
    mats = []
    for name, rgba, metallic, roughness, specular in MAT_SPECS:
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


def _apply_metric_box_uvs(bm, uv_scale_cm: float = METRIC_UV_SCALE_CM) -> None:
    bm.normal_update()
    uv_layer = bm.loops.layers.uv.get("UVMap") or bm.loops.layers.uv.new("UVMap")
    inv = 1.0 / max(1.0, float(uv_scale_cm))
    for f in bm.faces:
        n = f.normal
        if n.length_squared < 1e-10 and len(f.verts) >= 3:
            v0, v1, v2 = f.verts[0].co, f.verts[1].co, f.verts[2].co
            n = (v1 - v0).cross(v2 - v0)
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            co = loop.vert.co
            if az >= ax and az >= ay:
                loop[uv_layer].uv = (co.x * inv, co.y * inv)
            elif ax >= ay:
                loop[uv_layer].uv = (co.y * inv, co.z * inv)
            else:
                loop[uv_layer].uv = (co.x * inv, co.z * inv)


class KitBuilder:
    """Procedural centimeter-space bmesh builder with automatic metric UV & glTF export."""

    def __init__(self, bmesh, Euler, Matrix, Vector):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.Vector = Vector
        self.bm = bmesh.new()

    def _xform(self, cx: float, cy: float, cz: float, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0):
        rot = self.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
        return self.Matrix.Translation((cx, cy, cz)) @ rot

    def _tag(self, verts, mat_idx: int, xform=None, smooth: bool = False) -> None:
        if xform is not None:
            self.bmesh.ops.transform(self.bm, matrix=xform, verts=verts)
        vset = set(verts)
        for f in self.bm.faces:
            if all(v in vset for v in f.verts):
                f.material_index = mat_idx
                f.smooth = smooth

    def box(self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
            mat: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        sc = self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag(res["verts"], mat, self._xform(cx, cy, cz, rx, ry, rz) @ sc, smooth)

    def frustum(self, cx: float, cy: float, z_bot: float,
                sx0: float, sy0: float, sx1: float, sy1: float, h: float,
                mat: int = 0, rz: float = 0.0, smooth: bool = False) -> None:
        hx0, hy0, hx1, hy1 = sx0 * 0.5, sy0 * 0.5, sx1 * 0.5, sy1 * 0.5
        pts = [
            (-hx0, -hy0, 0.0), (hx0, -hy0, 0.0), (hx0, hy0, 0.0), (-hx0, hy0, 0.0),
            (-hx1, -hy1, h),   (hx1, -hy1, h),   (hx1, hy1, h),   (-hx1, hy1, h),
        ]
        vs = [self.bm.verts.new(p) for p in pts]
        for idxs in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            f = self.bm.faces.new([vs[i] for i in idxs])
            f.material_index = mat
            f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=vs)

    def extrude_profile_x(self, cx: float, cy: float, z_bot: float, length_x: float,
                          profile_yz: Sequence[Tuple[float, float]], mat: int = 0,
                          rz: float = 0.0, smooth: bool = False) -> None:
        hx = length_x * 0.5
        fv = [self.bm.verts.new((hx, py, pz)) for py, pz in profile_yz]
        bv = [self.bm.verts.new((-hx, py, pz)) for py, pz in profile_yz]
        f1 = self.bm.faces.new(fv)
        f1.material_index = mat
        f1.smooth = smooth
        f2 = self.bm.faces.new(list(reversed(bv)))
        f2.material_index = mat
        f2.smooth = smooth
        n = len(profile_yz)
        for i in range(n):
            j = (i + 1) % n
            f = self.bm.faces.new([fv[i], bv[i], bv[j], fv[j]])
            f.material_index = mat
            f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=fv + bv)

    def cyl(self, cx: float, cy: float, cz: float, r0: float, r1: float, length: float,
            segs: int = 16, mat: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag(res["verts"], mat, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def prism(self, cx: float, cy: float, z_bot: float, sides: int, r0: float, r1: float, h: float,
              mat: int = 0, rz: float = 0.0, smooth: bool = False) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(3, sides),
            radius1=r0, radius2=r1, depth=h,
        )
        self._tag(res["verts"], mat, self._xform(cx, cy, z_bot + h * 0.5, rz=rz), smooth)

    def sphere(self, cx: float, cy: float, cz: float, radius: float, segs: int = 20, rings: int = 14,
               mat: int = 0, z_scale: float = 1.0) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        vs = res["verts"]
        for v in vs:
            v.co.z *= z_scale
        self._tag(vs, mat, self.Matrix.Translation((cx, cy, cz)), smooth=True)
        self.bmesh.ops.remove_doubles(self.bm, verts=vs, dist=0.2)

    def dome(self, cx: float, cy: float, z_base: float, radius: float, segs: int = 20, rings: int = 9,
             mat: int = 0, z_scale: float = 1.0, ribbed: bool = False) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings * 2, radius=radius)
        vs = res["verts"]
        for v in vs:
            if v.co.z < 0.0:
                v.co.z = 0.0
            else:
                if ribbed:
                    ang = math.atan2(v.co.y, v.co.x)
                    rib = 1.0 + 0.035 * math.cos(ang * segs * 0.5)
                    v.co.x *= rib
                    v.co.y *= rib
                v.co.z *= z_scale
        self._tag(vs, mat, self.Matrix.Translation((cx, cy, z_base)), smooth=True)
        self.bmesh.ops.remove_doubles(self.bm, verts=vs, dist=0.2)

    def arch(self, cx: float, cy: float, z_base: float, depth_x: float, span_y: float, h_z: float,
             segs: int = 10, mat: int = 0, rz: float = 0.0) -> None:
        hy = span_y * 0.5
        prof = [(-hy, 0.0)]
        for i in range(segs + 1):
            a = math.pi * (1.0 - i / segs)
            prof.append((math.cos(a) * hy, math.sin(a) * h_z))
        prof.append((hy, 0.0))
        self.extrude_profile_x(cx, cy, z_base, depth_x, prof, mat=mat, rz=rz, smooth=False)

    def strut(self, p0: Tuple[float, float, float], p1: Tuple[float, float, float], r: float,
              mat: int = M_METAL, segs: int = 6) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 0.5:
            return
        mid = (v0 + v1) * 0.5
        quat = self.Vector((0.0, 0.0, 1.0)).rotation_difference(diff.normalized())
        xf = self.Matrix.Translation(mid) @ quat.to_matrix().to_4x4()
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r, radius2=r, depth=length,
        )
        self._tag(res["verts"], mat, xf, False)

    def parapet_wall(self, cx: float, cy: float, z_top: float, w: float, d: float, h: float = 65.0,
                     t: float = 28.0, mat: int = M_CONCRETE, cap_mat: int = M_STONE) -> None:
        self.box(cx, cy - d * 0.5 + t * 0.5, z_top + h * 0.5, w, t, h, mat=mat)
        self.box(cx, cy + d * 0.5 - t * 0.5, z_top + h * 0.5, w, t, h, mat=mat)
        self.box(cx - w * 0.5 + t * 0.5, cy, z_top + h * 0.5, t, d - 2 * t, h, mat=mat)
        self.box(cx + w * 0.5 - t * 0.5, cy, z_top + h * 0.5, t, d - 2 * t, h, mat=mat)
        self.box(cx, cy - d * 0.5 + t * 0.5, z_top + h + 6.0, w + 12.0, t + 10.0, 12.0, mat=cap_mat)
        self.box(cx, cy + d * 0.5 - t * 0.5, z_top + h + 6.0, w + 12.0, t + 10.0, 12.0, mat=cap_mat)
        self.box(cx - w * 0.5 + t * 0.5, cy, z_top + h + 6.0, t + 10.0, d - 2 * t, 12.0, mat=cap_mat)
        self.box(cx + w * 0.5 - t * 0.5, cy, z_top + h + 6.0, t + 10.0, d - 2 * t, 12.0, mat=cap_mat)

    def window_row(self, cx: float, cy: float, z_center: float, count: int, spacing: float,
                   win_w: float, win_h: float, facing: str = "X+",
                   mat_frame: int = M_METAL, mat_glass: int = M_GLASS, mat_sill: int = M_STONE) -> None:
        for i in range(count):
            off = (i - 0.5 * (count - 1)) * spacing
            if facing in ("X+", "X-"):
                sgn = 1.0 if facing == "X+" else -1.0
                wx, wy = cx, cy + off
                self.box(wx + sgn * 4.0, wy, z_center, 14.0, win_w + 16.0, win_h + 16.0, mat=mat_frame)
                self.box(wx + sgn * 9.0, wy, z_center, 6.0, win_w, win_h, mat=mat_glass)
                self.box(wx + sgn * 11.0, wy, z_center - win_h * 0.5 - 8.0, 20.0, win_w + 24.0, 12.0, mat=mat_sill)
                self.box(wx + sgn * 9.0, wy, z_center + win_h * 0.5 + 8.0, 18.0, win_w + 22.0, 12.0, mat=mat_frame)
            else:
                sgn = 1.0 if facing == "Y+" else -1.0
                wx, wy = cx + off, cy
                self.box(wx, wy + sgn * 4.0, z_center, win_w + 16.0, 14.0, win_h + 16.0, mat=mat_frame)
                self.box(wx, wy + sgn * 9.0, z_center, win_w, 6.0, win_h, mat=mat_glass)
                self.box(wx, wy + sgn * 11.0, z_center - win_h * 0.5 - 8.0, win_w + 24.0, 20.0, 12.0, mat=mat_sill)
                self.box(wx, wy + sgn * 9.0, z_center + win_h * 0.5 + 8.0, win_w + 22.0, 18.0, 12.0, mat=mat_frame)

    def pitched_roof_x(self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
                       overhang: float = 35.0, mat_roof: int = M_ROOFTILE, mat_gable: int = M_STONE,
                       mat_eave: int = M_WOOD) -> None:
        hx = w * 0.5 + overhang
        hy = d * 0.5 + overhang
        slope = math.hypot(hy, ridge_h)
        ang = math.degrees(math.atan2(ridge_h, hy))
        self.box(cx, cy - hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 18.0, mat=mat_roof, rx=ang)
        self.box(cx, cy + hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 18.0, mat=mat_roof, rx=-ang)
        self.box(cx, cy, z_base + ridge_h + 5.0, hx * 2.0 + 12.0, 26.0, 18.0, mat=mat_eave)
        for gx in (cx - w * 0.5 + 10.0, cx + w * 0.5 - 10.0):
            pts = [
                (gx - 10, -d * 0.5, z_base), (gx - 10, d * 0.5, z_base), (gx - 10, 0.0, z_base + ridge_h),
                (gx + 10, -d * 0.5, z_base), (gx + 10, d * 0.5, z_base), (gx + 10, 0.0, z_base + ridge_h),
            ]
            vs = [self.bm.verts.new((p[0], cy + p[1], p[2])) for p in pts]
            for idxs in ((0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (1, 2, 5, 4), (2, 0, 3, 5)):
                f = self.bm.faces.new([vs[i] for i in idxs])
                f.material_index = mat_gable

    def finalize_and_export(self, bpy, name: str, all_mats: List, out_path: Path,
                            forced_slots: Sequence[int] | None = None) -> Tuple[int, List[str]]:
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        xs = [v.co.x for v in self.bm.verts]
        ys = [v.co.y for v in self.bm.verts]
        zs = [v.co.z for v in self.bm.verts]
        cx = 0.5 * (min(xs) + max(xs))
        cy = 0.5 * (min(ys) + max(ys))
        min_z = min(zs)
        for v in self.bm.verts:
            v.co.x -= cx
            v.co.y -= cy
            v.co.z -= min_z

        _apply_metric_box_uvs(self.bm, METRIC_UV_SCALE_CM)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)

        if forced_slots is not None:
            active_indices = list(forced_slots)
        else:
            used = sorted({f.material_index for f in self.bm.faces})
            active_indices = used if used else [0]
        remap = {old_idx: new_idx for new_idx, old_idx in enumerate(active_indices)}
        for f in self.bm.faces:
            f.material_index = remap.get(f.material_index, 0)

        for v in self.bm.verts:
            v.co *= 0.01  # cm -> meters for glTF standard (UE imports back as exact cm)

        mesh = bpy.data.meshes.new(f"{name}_Mesh")
        self.bm.to_mesh(mesh)
        self.bm.free()

        chosen_mats = [all_mats[i] for i in active_indices]
        for m in chosen_mats:
            mesh.materials.append(m)
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(obj)
        obj.data.update()

        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        out_path.parent.mkdir(parents=True, exist_ok=True)
        bpy.ops.export_scene.gltf(
            filepath=str(out_path),
            export_format="GLB",
            use_selection=True,
            export_apply=True,
            export_yup=True,
            export_normals=True,
            export_tangents=True,
            export_materials="EXPORT",
        )
        sz = out_path.stat().st_size if out_path.is_file() else 0
        return sz, [m.name for m in chosen_mats]


# ==============================================================================
# 1..6: CYCLE 3 HERO LANDMARKS
# ==============================================================================

def build_hero_kremlin_tower(b: KitBuilder) -> None:
    """~16m x 16m x 36m Spasskaya-style red-brick fortified clock tower with tented spire, arched gate, stone trim & bastion walls."""
    # Cobblestone/concrete courtyard plinth (~16m x 16m)
    b.box(0.0, 0.0, 22.0, 1600.0, 1600.0, 44.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 56.0, 1540.0, 1540.0, 24.0, mat=M_STONE)

    # Flanking crenelated brick bastion curtain walls (East & West wings, extending full 16m X-span)
    for sx in (-1.0, 1.0):
        wx = sx * 560.0
        b.box(wx, 0.0, 68.0 + 90.0, 480.0, 320.0, 180.0, mat=M_STONE)
        b.box(wx, 0.0, 68.0 + 180.0 + 360.0, 470.0, 290.0, 720.0, mat=M_BRICK)
        b.box(wx, 0.0, 68.0 + 900.0 + 20.0, 500.0, 325.0, 40.0, mat=M_STONE)
        # Iconic Kremlin swallowtail ("M"-shaped) brick merlons along front (-Y) and rear (+Y) parapets
        for sy in (-130.0, 130.0):
            for mx in range(-180, 220, 110):
                cx = wx + mx
                b.box(cx, sy, 1028.0 + 65.0, 66.0, 36.0, 130.0, mat=M_BRICK)
                b.box(cx - 18.0, sy, 1028.0 + 145.0, 24.0, 36.0, 36.0, mat=M_BRICK)
                b.box(cx + 18.0, sy, 1028.0 + 145.0, 24.0, 36.0, 36.0, mat=M_BRICK)
        # Corner bastion watch-buttress piers (giving full 16m x 16m fortified footprint)
        for sy in (-620.0, 620.0):
            b.box(sx * 710.0, sy, 68.0 + 260.0, 180.0, 320.0, 520.0, mat=M_BRICK)
            b.box(sx * 710.0, sy, 68.0 + 532.0, 196.0, 336.0, 28.0, mat=M_STONE)

    # Central Fortified Gatehouse Base (~8.6m x 8.6m, z=68..1280)
    b.frustum(0.0, 0.0, 68.0, 860.0, 860.0, 800.0, 800.0, 320.0, mat=M_STONE)
    b.box(0.0, 0.0, 388.0 + 440.0, 770.0, 770.0, 880.0, mat=M_BRICK)
    # Recessed vaulted arched gate passages (-Y and +Y) + heavy oak/iron doors
    for sy in (-1.0, 1.0):
        b.box(0.0, sy * 388.0, 310.0, 420.0, 44.0, 460.0, mat=M_STONE)
        b.arch(0.0, sy * 396.0, 410.0, 46.0, 310.0, 175.0, segs=12, mat=M_STONE, rz=90.0)
        b.box(0.0, sy * 372.0, 270.0, 280.0, 28.0, 380.0, mat=M_WOOD)
        # Portcullis iron grille bars
        for gx in range(-105, 110, 35):
            b.box(gx, sy * 388.0, 270.0, 8.0, 12.0, 370.0, mat=M_METAL)
    # Gatehouse decorative white-stone pilasters & machicolated cornice
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 375.0, sy * 375.0, 820.0, 84.0, 84.0, 880.0, mat=M_STONE)
    b.box(0.0, 0.0, 1288.0, 830.0, 830.0, 48.0, mat=M_STONE)
    b.parapet_wall(0.0, 0.0, 1312.0, 800.0, 800.0, h=95.0, t=36.0, mat=M_BRICK, cap_mat=M_STONE)

    # Tier 2: Clock Tower Shaft (z=1312..2180)
    b.box(0.0, 0.0, 1312.0 + 430.0, 620.0, 620.0, 860.0, mat=M_BRICK)
    b.box(0.0, 0.0, 1312.0 + 880.0, 660.0, 660.0, 44.0, mat=M_STONE)
    # Corner stone columns & 4 iconic circular clock faces (on all 4 facades)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 295.0, sy * 295.0, 1742.0, 72.0, 72.0, 860.0, mat=M_STONE)
    for axis, sgn in (("Y", -1.0), ("Y", 1.0), ("X", -1.0), ("X", 1.0)):
        if axis == "Y":
            b.cyl(0.0, sgn * 316.0, 1840.0, 175.0, 175.0, 26.0, 20, mat=M_STONE, rx=90.0)
            b.cyl(0.0, sgn * 324.0, 1840.0, 145.0, 145.0, 16.0, 20, mat=M_ASPHALT, rx=90.0)
            b.box(0.0, sgn * 334.0, 1885.0, 14.0, 8.0, 105.0, mat=M_METAL)
            b.box(45.0, sgn * 334.0, 1840.0, 95.0, 8.0, 12.0, mat=M_METAL)
        else:
            b.cyl(sgn * 316.0, 0.0, 1840.0, 175.0, 175.0, 26.0, 20, mat=M_STONE, ry=90.0)
            b.cyl(sgn * 324.0, 0.0, 1840.0, 145.0, 145.0, 16.0, 20, mat=M_ASPHALT, ry=90.0)
            b.box(sgn * 334.0, 0.0, 1885.0, 8.0, 14.0, 105.0, mat=M_METAL)
            b.box(sgn * 334.0, 45.0, 1840.0, 8.0, 95.0, 12.0, mat=M_METAL)

    # Corner octagonal turret pinnacles at z=2216
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.prism(sx * 290.0, sy * 290.0, 2216.0, 8, 56.0, 48.0, 140.0, mat=M_STONE)
            b.prism(sx * 290.0, sy * 290.0, 2356.0, 8, 52.0, 6.0, 150.0, mat=M_METAL)

    # Tier 3: Open Octagonal Belfry Gallery (z=2216..2660)
    b.prism(0.0, 0.0, 2216.0, 8, 255.0, 240.0, 120.0, mat=M_STONE)
    b.prism(0.0, 0.0, 2336.0, 8, 185.0, 185.0, 290.0, mat=M_GLASS)
    for k in range(8):
        ang = k * (2.0 * math.pi / 8.0) + math.pi / 8.0
        px, py = math.cos(ang) * 218.0, math.sin(ang) * 218.0
        b.cyl(px, py, 2480.0, 22.0, 18.0, 295.0, 8, mat=M_STONE)
    b.prism(0.0, 0.0, 2626.0, 8, 245.0, 255.0, 48.0, mat=M_STONE)

    # Tier 4: Stepped Tented Copper Spire & Finial Star (z=2674..3600 cm = 36m)
    b.prism(0.0, 0.0, 2674.0, 8, 235.0, 140.0, 320.0, mat=M_METAL)
    b.prism(0.0, 0.0, 2994.0, 8, 152.0, 56.0, 340.0, mat=M_METAL)
    # Ornamental rib ridges + spire needle + finial emblem
    for k in range(8):
        ang = k * (2.0 * math.pi / 8.0)
        b.strut((math.cos(ang) * 235.0, math.sin(ang) * 235.0, 2674.0),
                (math.cos(ang) * 56.0, math.sin(ang) * 56.0, 3334.0), 8.0, mat=M_METAL_RUST)
    b.cyl(0.0, 0.0, 3430.0, 24.0, 10.0, 200.0, 10, mat=M_METAL)
    b.prism(0.0, 0.0, 3510.0, 5, 58.0, 58.0, 28.0, mat=M_ROOFTILE, rz=90.0)


def build_hero_golden_gate_pylon(b: KitBuilder) -> None:
    """~22m x 10m x 44m Art-Deco twin-leg stepped suspension bridge tower with cross-bracing portals, concrete piers & cable saddles."""
    # Twin stepped reinforced concrete marine base piers (~22m x 10m footprint)
    for sy in (-1.0, 1.0):
        py = sy * 310.0
        # Massive oval-cutwater concrete fender pier
        b.box(0.0, py, 140.0, 760.0, 380.0, 280.0, mat=M_CONCRETE)
        b.cyl(-380.0, py, 140.0, 190.0, 180.0, 280.0, 14, mat=M_CONCRETE)
        b.cyl( 380.0, py, 140.0, 190.0, 180.0, 280.0, 14, mat=M_CONCRETE)
        # Upper stone pier pedestal cap
        b.frustum(0.0, py, 280.0, 560.0, 320.0, 440.0, 260.0, 180.0, mat=M_STONE)

    # Bridge approach roadway deck passing between the twin legs at z=840 (~22m span along X)
    b.box(0.0, 0.0, 790.0, 2200.0, 620.0, 76.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 834.0, 2200.0, 480.0, 16.0, mat=M_ASPHALT)
    for sy in (-255.0, 255.0):
        b.box(0.0, sy, 868.0, 2200.0, 42.0, 84.0, mat=M_CONCRETE)
    # Under-deck steel stiffening truss chords
    for sy in (-240.0, 240.0):
        b.box(0.0, sy, 725.0, 2200.0, 34.0, 56.0, mat=M_ROOFTILE)
        for gx in range(-1000, 1001, 200):
            b.strut((gx, sy, 700.0), (gx + 100.0, sy, 780.0), 10.0, mat=M_ROOFTILE)
            b.strut((gx + 100.0, sy, 780.0), (gx + 200.0, sy, 700.0), 10.0, mat=M_ROOFTILE)

    # Twin Stepped Art-Deco Steel Tower Legs (4 tiers rising to z=4320 cm)
    tiers = [
        ( 460.0, 340.0, 240.0,  980.0),
        (1440.0, 290.0, 210.0,  960.0),
        (2400.0, 240.0, 180.0,  960.0),
        (3360.0, 195.0, 150.0,  920.0),
    ]
    for sy in (-1.0, 1.0):
        py = sy * 310.0
        for z0, sx_w, sy_d, th in tiers:
            b.box(0.0, py, z0 + th * 0.5, sx_w, sy_d, th, mat=M_ROOFTILE)
            # Art-Deco vertical fluted rib pilasters on X and Y faces
            for rx in (-sx_w * 0.34, 0.0, sx_w * 0.34):
                b.box(rx, py - sy_d * 0.5 - 12.0, z0 + th * 0.5, 42.0, 24.0, th - 20.0, mat=M_ROOFTILE)
                b.box(rx, py + sy_d * 0.5 + 12.0, z0 + th * 0.5, 42.0, 24.0, th - 20.0, mat=M_ROOFTILE)
            # Tier setback collar cornice
            b.box(0.0, py, z0 + th, sx_w + 36.0, sy_d + 36.0, 36.0, mat=M_ROOFTILE)
        # Cast-steel cable saddle housing at z=4280..4400 cm (44m)
        b.box(0.0, py, 4340.0, 250.0, 175.0, 120.0, mat=M_METAL)
        b.cyl(0.0, py, 4390.0, 52.0, 52.0, 260.0, 12, mat=M_METAL, ry=90.0)

    # Art-Deco Portal Cross-Struts & Diagonal X-Bracing between Twin Legs
    portals = [
        (1440.0, 280.0),
        (2400.0, 260.0),
        (3360.0, 240.0),
        (4140.0, 210.0),
    ]
    for pz, ph in portals:
        b.box(0.0, 0.0, pz, 165.0, 620.0, ph, mat=M_ROOFTILE)
        # Recessed Art-Deco vertical relief bars on portal beam
        for ry in range(-220, 221, 88):
            b.box(0.0, ry, pz, 185.0, 26.0, ph - 32.0, mat=M_ROOFTILE)
    # X-bracing diagonals in lower and upper bays
    for z_lo, z_hi in ((880.0, 1300.0), (1580.0, 2270.0), (2530.0, 3240.0), (3480.0, 4035.0)):
        b.strut((0.0, -310.0, z_lo), (0.0,  310.0, z_hi), 22.0, mat=M_ROOFTILE)
        b.strut((0.0,  310.0, z_lo), (0.0, -310.0, z_hi), 22.0, mat=M_ROOFTILE)

    # Draped Main Suspension Cables & Vertical Suspender Ropes (spanning X = -1100..+1100 cm)
    for sy in (-1.0, 1.0):
        py = sy * 310.0
        cable_pts = []
        for i in range(13):
            u = -1.0 + 2.0 * (i / 12.0)  # -1..+1
            cx = u * 1100.0
            cz = 4390.0 - 2150.0 * (abs(u) ** 1.65)
            cable_pts.append((cx, py, cz))
        for i in range(len(cable_pts) - 1):
            b.strut(cable_pts[i], cable_pts[i + 1], 24.0, mat=M_METAL, segs=10)
            # Vertical suspender hanger ropes down to bridge deck edge
            hx, hy, hz = cable_pts[i]
            if abs(hx) > 180.0:
                b.strut((hx, hy * 0.92, hz), (hx, hy * 0.92, 850.0), 7.5, mat=M_METAL, segs=6)


def build_hero_suez_control_tower(b: KitBuilder) -> None:
    """~22m x 14m x 26m modern maritime canal traffic control tower with octagonal glazed observation deck, radome, concrete pier & gantry crane."""
    # Heavy reinforced concrete maritime quay pier (~22m x 14m)
    b.box(0.0, 0.0, 70.0, 2200.0, 1400.0, 140.0, mat=M_CONCRETE)
    b.box(0.0, -685.0, 95.0, 2200.0, 42.0, 60.0, mat=M_ASPHALT)  # dockside rubber fender
    # Mooring bollards along quay front
    for bx in range(-900, 950, 360):
        b.cyl(bx, -640.0, 165.0, 28.0, 34.0, 52.0, 10, mat=M_METAL_RUST)

    # Operations Annex Building (west side of pier, X = -520, Y = +120)
    b.box(-520.0, 120.0, 140.0 + 210.0, 820.0, 640.0, 420.0, mat=M_CONCRETE)
    b.window_row(-520.0, -200.0, 380.0, 4, 175.0, 115.0, 105.0, "Y-", mat_sill=M_STONE)
    b.parapet_wall(-520.0, 120.0, 560.0, 820.0, 640.0, h=45.0, t=24.0, mat=M_CONCRETE, cap_mat=M_METAL)

    # Control Tower Flared Concrete Shaft (centered at X = -420, Y = 80, rising to z=1850)
    b.frustum(-420.0, 80.0, 140.0, 580.0, 580.0, 430.0, 430.0, 620.0, mat=M_CONCRETE)
    b.box(-420.0, 80.0, 760.0 + 540.0, 410.0, 410.0, 1080.0, mat=M_PLASTER)
    # Vertical architectural concrete elevator fins
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(-420.0 + sx * 195.0, 80.0 + sy * 195.0, 1300.0, 58.0, 58.0, 1080.0, mat=M_CONCRETE)
    # Mid-shaft dark ribbon windows
    b.window_row(-420.0, -125.0, 1180.0, 3, 105.0, 65.0, 140.0, "Y-", mat_sill=M_METAL)
    b.window_row(-420.0, -125.0, 1480.0, 3, 105.0, 65.0, 140.0, "Y-", mat_sill=M_METAL)

    # Cantilevered Octagonal Glazed Observation Control Deck (z=1820..2160)
    b.prism(-420.0, 80.0, 1800.0, 8, 280.0, 440.0, 110.0, mat=M_CONCRETE)
    b.prism(-420.0, 80.0, 1910.0, 8, 430.0, 460.0, 210.0, mat=M_GLASS)
    # Exterior vertical window mullions & perimeter catwalk guardrail
    for k in range(8):
        ang = k * (2.0 * math.pi / 8.0)
        b.strut((-420.0 + math.cos(ang) * 432.0, 80.0 + math.sin(ang) * 432.0, 1910.0),
                (-420.0 + math.cos(ang) * 462.0, 80.0 + math.sin(ang) * 462.0, 2120.0), 12.0, mat=M_METAL)
        b.strut((-420.0 + math.cos(ang) * 490.0, 80.0 + math.sin(ang) * 490.0, 1900.0),
                (-420.0 + math.cos(ang) * 490.0, 80.0 + math.sin(ang) * 490.0, 1995.0), 6.0, mat=M_METAL)
    b.prism(-420.0, 80.0, 2120.0, 8, 475.0, 420.0, 60.0, mat=M_CONCRETE)

    # Roof Radome + Maritime Traffic Radar Mast (reaching z=2600 cm = 26m)
    b.prism(-420.0, 80.0, 2180.0, 8, 240.0, 210.0, 100.0, mat=M_CONCRETE)
    b.sphere(-420.0, 80.0, 2360.0, 115.0, segs=18, rings=12, mat=M_PLASTER)
    # Adjacent lattice radar mast on roof edge
    b.box(-240.0, 80.0, 2360.0, 56.0, 56.0, 360.0, mat=M_METAL)
    b.box(-240.0, 80.0, 2565.0, 220.0, 28.0, 32.0, mat=M_METAL)  # rotating radar scanner bar
    b.cyl(-240.0, 80.0, 2595.0, 8.0, 5.0, 10.0, 8, mat=M_METAL)

    # Adjacent Maritime Port Gantry Crane on Pier (East side, X = +620)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.strut((620.0 + sx * 220.0, sy * 220.0, 140.0), (620.0 + sx * 140.0, sy * 140.0, 1180.0), 26.0, mat=M_METAL_RUST)
    b.box(620.0, 0.0, 1210.0, 380.0, 380.0, 140.0, mat=M_METAL_RUST)
    # Crane machinery house & jib boom extending out toward -Y canal front
    b.box(620.0, 120.0, 1340.0, 260.0, 320.0, 160.0, mat=M_ROOFTILE)
    b.strut((620.0, 0.0, 1320.0), (620.0, -760.0, 1860.0), 24.0, mat=M_METAL, segs=8)
    b.strut((620.0, 220.0, 1420.0), (620.0, -760.0, 1860.0), 8.0, mat=M_METAL)
    b.strut((620.0, -740.0, 1860.0), (620.0, -740.0, 1120.0), 5.0, mat=M_METAL)
    b.box(620.0, -740.0, 1090.0, 110.0, 110.0, 48.0, mat=M_METAL_RUST)  # cargo hook block


def build_hero_seoul_namsan_tower(b: KitBuilder) -> None:
    """~14m x 14m x 46m iconic octagonal hillside observation tower on tiered pedestal with slender shaft, overhanging glass pod & lattice spire."""
    # Tiered hillside concrete & granite plaza pedestal (~14m x 14m)
    b.box(0.0, 0.0, 60.0, 1400.0, 1400.0, 120.0, mat=M_STONE)
    b.box(0.0, 0.0, 175.0, 1180.0, 1180.0, 110.0, mat=M_CONCRETE)
    # Glazed hillside visitor pavilion around tower base
    b.prism(0.0, 0.0, 230.0, 8, 490.0, 470.0, 340.0, mat=M_GLASS)
    b.prism(0.0, 0.0, 570.0, 8, 520.0, 500.0, 52.0, mat=M_CONCRETE)
    b.parapet_wall(0.0, 0.0, 230.0, 1160.0, 1160.0, h=55.0, t=22.0, mat=M_STONE, cap_mat=M_METAL)

    # Slender Concrete Tower Shaft (octagonal + vertical ribs, z=622..2460)
    b.prism(0.0, 0.0, 622.0, 8, 225.0, 195.0, 1840.0, mat=M_CONCRETE)
    for k in range(8):
        ang = k * (2.0 * math.pi / 8.0)
        b.strut((math.cos(ang) * 222.0, math.sin(ang) * 222.0, 622.0),
                (math.cos(ang) * 194.0, math.sin(ang) * 194.0, 2462.0), 16.0, mat=M_PLASTER)

    # Iconic Multi-Tier Overhanging Panoramic Glass Observation Pod (z=2460..3240)
    b.prism(0.0, 0.0, 2440.0, 8, 200.0, 440.0, 140.0, mat=M_CONCRETE)
    # Lower digital observation deck
    b.prism(0.0, 0.0, 2580.0, 8, 450.0, 480.0, 190.0, mat=M_GLASS)
    b.prism(0.0, 0.0, 2770.0, 8, 495.0, 495.0, 45.0, mat=M_METAL)
    # Upper overhanging revolving-restaurant pod
    b.prism(0.0, 0.0, 2815.0, 8, 460.0, 535.0, 230.0, mat=M_GLASS)
    # Vertical glass mullions around both observation tiers
    for k in range(16):
        ang = k * (2.0 * math.pi / 16.0)
        b.strut((math.cos(ang) * 452.0, math.sin(ang) * 452.0, 2580.0),
                (math.cos(ang) * 482.0, math.sin(ang) * 482.0, 2770.0), 8.0, mat=M_METAL)
        b.strut((math.cos(ang) * 462.0, math.sin(ang) * 462.0, 2815.0),
                (math.cos(ang) * 536.0, math.sin(ang) * 536.0, 3045.0), 9.0, mat=M_METAL)
    # Pod roof terrace & communications base collar
    b.prism(0.0, 0.0, 3045.0, 8, 545.0, 420.0, 75.0, mat=M_CONCRETE)
    b.prism(0.0, 0.0, 3120.0, 8, 320.0, 260.0, 130.0, mat=M_METAL)

    # Tall Steel Lattice Broadcast Spire & Antenna Mast (z=3250..4600 cm = 46m)
    bays = [
        (3250.0, 145.0, 3580.0, 110.0),
        (3580.0, 110.0, 3910.0,  78.0),
        (3910.0,  78.0, 4220.0,  48.0),
    ]
    for z0, r0, z1, r1 in bays:
        c0 = [(-r0, -r0), (r0, -r0), (r0, r0), (-r0, r0)]
        c1 = [(-r1, -r1), (r1, -r1), (r1, r1), (-r1, r1)]
        for i in range(4):
            j = (i + 1) % 4
            p0, p1 = (c0[i][0], c0[i][1], z0), (c1[i][0], c1[i][1], z1)
            q0, q1 = (c0[j][0], c0[j][1], z0), (c1[j][0], c1[j][1], z1)
            b.strut(p0, p1, 11.0, mat=M_METAL)
            b.strut(p1, q1, 8.0, mat=M_METAL)
            b.strut(p0, q1, 6.0, mat=M_METAL)
            b.strut(q0, p1, 6.0, mat=M_METAL)
        # Microwave broadcast ring platform
        b.prism(0.0, 0.0, z1 - 18.0, 8, r1 * 1.45, r1 * 1.45, 22.0, mat=M_PLASTER)
    # Top red/white needle mast reaching 4600 cm
    b.cyl(0.0, 0.0, 4340.0, 22.0, 12.0, 240.0, 10, mat=M_ROOFTILE)
    b.cyl(0.0, 0.0, 4530.0, 12.0, 5.0, 140.0, 10, mat=M_PLASTER)


def build_hero_alpine_bunker_fort(b: KitBuilder) -> None:
    """~26m x 20m x 14m reinforced concrete mountain fortress bunker with sloped blast glacis, armored embrasures, twin radar domes & helipad."""
    # Broad mountain granite/concrete bastion foundation (~26m x 20m)
    b.box(0.0, 0.0, 75.0, 2600.0, 2000.0, 150.0, mat=M_STONE)
    b.frustum(0.0, 0.0, 150.0, 2480.0, 1880.0, 2260.0, 1680.0, 260.0, mat=M_CONCRETE)

    # Main West Casemate Fortress Block with Sloped Blast Glacis (X = -320, Y = 0)
    b.frustum(-320.0, 0.0, 410.0, 1540.0, 1520.0, 1340.0, 1320.0, 380.0, mat=M_CONCRETE)
    # Heavy concrete corner buttresses
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.frustum(-320.0 + sx * 680.0, sy * 670.0, 410.0, 240.0, 240.0, 170.0, 170.0, 420.0, mat=M_CONCRETE)

    # Recessed Armored Gun Embrasures (front -Y, rear +Y, west -X)
    for ex in (-680.0, -320.0, 40.0):
        # Concrete hood brow & dark slit interior + armored steel gun barrel
        b.box(ex, -735.0, 620.0, 260.0, 90.0, 120.0, mat=M_CONCRETE)
        b.box(ex, -715.0, 560.0, 210.0, 48.0, 75.0, mat=M_ASPHALT)
        b.cyl(ex, -785.0, 560.0, 18.0, 14.0, 160.0, 10, mat=M_METAL, rx=90.0)
    for ey in (-260.0, 260.0):
        b.box(-1040.0, ey, 610.0, 90.0, 240.0, 110.0, mat=M_CONCRETE)
        b.box(-1020.0, ey, 555.0, 48.0, 190.0, 70.0, mat=M_ASPHALT)
        b.cyl(-1085.0, ey, 555.0, 16.0, 13.0, 140.0, 10, mat=M_METAL, ry=90.0)

    # Armored Blast Door Entrance (+Y flank)
    b.box(-320.0, 710.0, 535.0, 340.0, 65.0, 250.0, mat=M_METAL)
    b.box(-320.0, 748.0, 680.0, 400.0, 95.0, 46.0, mat=M_CONCRETE)

    # Upper Command Observation Cupola & Twin Steel Radar Domes (z=790..1400 cm = 14m)
    b.frustum(-320.0, 0.0, 790.0, 1040.0, 920.0, 920.0, 800.0, 220.0, mat=M_CONCRETE)
    b.window_row(-320.0, -430.0, 910.0, 4, 180.0, 125.0, 65.0, "Y-", mat_sill=M_METAL)
    # Twin Armored Radar Domes on octagonal bases
    for rx in (-580.0, -60.0):
        b.prism(rx, 0.0, 1010.0, 8, 200.0, 185.0, 110.0, mat=M_CONCRETE)
        b.dome(rx, 0.0, 1120.0, 175.0, segs=20, rings=10, mat=M_METAL, z_scale=1.05, ribbed=True)
    # Comms lattice mast peaking at 1400 cm
    b.box(-320.0, 240.0, 1185.0, 52.0, 52.0, 380.0, mat=M_METAL)
    b.cyl(-320.0, 240.0, 1385.0, 16.0, 6.0, 30.0, 8, mat=M_PLASTER)

    # East Elevated Helipad Apron (X = +790, Y = 0)
    b.box(790.0, 0.0, 450.0, 760.0, 960.0, 80.0, mat=M_CONCRETE)
    b.cyl(790.0, 0.0, 494.0, 340.0, 340.0, 10.0, 24, mat=M_ASPHALT)
    # Crisp white "H" landing marker + perimeter safety lights
    b.box(715.0, 0.0, 502.0, 32.0, 240.0, 6.0, mat=M_PLASTER)
    b.box(865.0, 0.0, 502.0, 32.0, 240.0, 6.0, mat=M_PLASTER)
    b.box(790.0, 0.0, 502.0, 150.0, 32.0, 6.0, mat=M_PLASTER)
    for k in range(8):
        ang = k * (2.0 * math.pi / 8.0)
        b.cyl(790.0 + math.cos(ang) * 350.0, math.sin(ang) * 350.0, 502.0, 14.0, 14.0, 18.0, 8, mat=M_ROOFTILE)


def build_hero_oil_refinery_rig(b: KitBuilder) -> None:
    """~28m x 20m x 26m Persian Gulf petrochemical refinery with 3 distillation towers, 2 spherical LNG tanks, piping rack & gas flare stack."""
    # Concrete containment bund pad (~28m x 20m)
    b.box(0.0, 0.0, 35.0, 2800.0, 2000.0, 70.0, mat=M_CONCRETE)
    b.parapet_wall(0.0, 0.0, 70.0, 2760.0, 1960.0, h=42.0, t=24.0, mat=M_CONCRETE, cap_mat=M_STONE)

    # 3 Tall Steel Fractional Distillation Cracking Towers (West cluster)
    towers = [
        (-960.0,  380.0, 145.0, 1680.0),
        (-560.0,  420.0, 170.0, 2040.0),
        (-160.0,  360.0, 130.0, 1480.0),
    ]
    for tx, ty, tr, th in towers:
        b.cyl(tx, ty, 70.0 + 110.0, tr + 30.0, tr + 15.0, 220.0, 16, mat=M_CONCRETE)
        b.cyl(tx, ty, 290.0 + (th - 220.0) * 0.5, tr, tr * 0.94, th - 220.0, 16, mat=M_METAL)
        b.dome(tx, ty, 70.0 + th, tr * 0.94, segs=16, rings=8, mat=M_METAL, z_scale=0.65)
        # Exterior circular inspection catwalk rings
        for rz in (580.0, 1020.0, 1440.0):
            if rz < th:
                b.cyl(tx, ty, rz, tr + 42.0, tr + 42.0, 18.0, 16, mat=M_METAL_RUST)
        # Vertical ladder cage spine
        b.box(tx, ty - tr - 18.0, 70.0 + th * 0.5, 34.0, 22.0, th - 120.0, mat=M_METAL_RUST)

    # Overhead vapor transfer pipes connecting the 3 distillation columns
    b.strut((-960.0, 380.0, 1520.0), (-560.0, 420.0, 1520.0), 32.0, mat=M_METAL, segs=10)
    b.strut((-560.0, 420.0, 1380.0), (-160.0, 360.0, 1380.0), 28.0, mat=M_METAL, segs=10)

    # 2 Spherical LNG Horton Storage Tanks on 6 Angled Steel Legs (South-East cluster)
    for lx, ly, sr in ((340.0, -340.0, 310.0), (1020.0, -320.0, 290.0)):
        cz = 70.0 + 180.0 + sr
        b.sphere(lx, ly, cz, sr, segs=22, rings=14, mat=M_PLASTER)
        # Top pressure relief valve dome & catwalk
        b.cyl(lx, ly, cz + sr + 28.0, 42.0, 32.0, 56.0, 10, mat=M_METAL)
        for k in range(6):
            ang = k * (2.0 * math.pi / 6.0)
            px = lx + math.cos(ang) * (sr * 0.92)
            py = ly + math.sin(ang) * (sr * 0.92)
            b.box(px, py, 70.0 + 25.0, 55.0, 55.0, 50.0, mat=M_CONCRETE)
            b.strut((px, py, 95.0), (lx + math.cos(ang) * (sr * 0.78), ly + math.sin(ang) * (sr * 0.78), cz - 10.0), 18.0, mat=M_METAL_RUST)
        # Equatorial ring girder
        b.cyl(lx, ly, cz, sr + 14.0, sr + 14.0, 24.0, 22, mat=M_METAL)

    # Multi-Level Steel Piping Rack & Pump Manifold Shed (center corridor)
    b.box(-460.0, -380.0, 70.0 + 170.0, 720.0, 480.0, 340.0, mat=M_METAL_RUST)
    b.pitched_roof_x(-460.0, -380.0, 410.0, 720.0, 480.0, 110.0, overhang=20.0, mat_roof=M_METAL, mat_gable=M_METAL_RUST, mat_eave=M_METAL)
    # Pipe rack trestle & 3 parallel pipelines
    for px in range(-860, 1050, 380):
        b.box(px, -40.0, 360.0, 26.0, 260.0, 580.0, mat=M_METAL_RUST)
    for py_off in (-75.0, 0.0, 75.0):
        b.strut((-960.0, py_off, 540.0), (1020.0, py_off, 540.0), 22.0, mat=M_METAL, segs=8)
        b.strut((-960.0, py_off, 420.0), (1020.0, py_off, 420.0), 18.0, mat=M_METAL_RUST, segs=8)

    # Tall Guyed Gas Flare Stack (North-East corner, z=2600 cm = 26m)
    fx, fy = 1040.0, 520.0
    b.box(fx, fy, 70.0 + 90.0, 280.0, 280.0, 180.0, mat=M_CONCRETE)
    # 3-legged lattice derrick frame surrounding flare riser pipe
    b.cyl(fx, fy, 250.0 + 1060.0, 46.0, 34.0, 2120.0, 12, mat=M_METAL_RUST)
    for z0, r0, z1, r1 in ((250.0, 155.0, 950.0, 120.0), (950.0, 120.0, 1650.0, 88.0), (1650.0, 88.0, 2260.0, 62.0)):
        for k in range(3):
            a0 = k * (2.0 * math.pi / 3.0)
            a1 = ((k + 1) % 3) * (2.0 * math.pi / 3.0)
            p0 = (fx + math.cos(a0) * r0, fy + math.sin(a0) * r0, z0)
            p1 = (fx + math.cos(a0) * r1, fy + math.sin(a0) * r1, z1)
            q1 = (fx + math.cos(a1) * r1, fy + math.sin(a1) * r1, z1)
            b.strut(p0, p1, 10.0, mat=M_METAL)
            b.strut(p1, q1, 7.0, mat=M_METAL)
            b.strut(p0, q1, 5.5, mat=M_METAL)
    # Aviation warning top + flare burner nozzle reaching 2600 cm
    b.cyl(fx, fy, 2410.0, 44.0, 40.0, 110.0, 12, mat=M_ROOFTILE)
    b.cyl(fx, fy, 2515.0, 40.0, 36.0, 100.0, 12, mat=M_PLASTER)
    b.cyl(fx, fy, 2582.0, 48.0, 32.0, 36.0, 12, mat=M_METAL)


# ==============================================================================
# 7..10: CYCLE 3 GOOGLE STREET VIEW PROPS
# ==============================================================================

def build_prop_highway_overpass(b: KitBuilder) -> None:
    """~18m x 6.5m x 6.2m concrete highway bridge overpass span on 4 cylindrical concrete piers with Jersey guardrails & asphalt deck."""
    # 2 Wide Concrete Pier Footings + 4 Cylindrical Concrete Piers (X = ±480, Y = ±175)
    for sx in (-1.0, 1.0):
        px = sx * 480.0
        b.box(px, 0.0, 22.0, 165.0, 560.0, 44.0, mat=M_CONCRETE)
        for sy in (-1.0, 1.0):
            b.cyl(px, sy * 175.0, 44.0 + 190.0, 56.0, 52.0, 380.0, 16, mat=M_CONCRETE)
        # Hammerhead pier-cap crossbeam
        b.frustum(px, 0.0, 424.0, 145.0, 540.0, 165.0, 620.0, 76.0, mat=M_CONCRETE)

    # Prestressed Concrete Box-Girder Superstructure (~18m long along X, 6.5m wide along Y)
    b.frustum(0.0, 0.0, 500.0, 1800.0, 520.0, 1800.0, 650.0, 46.0, mat=M_CONCRETE)
    # 4 Longitudinal concrete I-girder ribs underneath
    for gy in (-210.0, -70.0, 70.0, 210.0):
        b.box(0.0, gy, 488.0, 1780.0, 38.0, 32.0, mat=M_CONCRETE)

    # Asphalt Carriageway Deck + Center Dashed Lane Markings
    b.box(0.0, 0.0, 554.0, 1800.0, 535.0, 16.0, mat=M_ASPHALT)
    for dx in range(-760, 780, 220):
        b.box(dx, 0.0, 563.0, 110.0, 14.0, 2.0, mat=M_PLASTER)

    # Continuous New Jersey Concrete Side Guardrails + Steel Top Rail (reaching z=620 cm = 6.2m)
    nj_prof = [
        (-24.0,  0.0), (-24.0, 12.0), (-14.0, 28.0), (-8.0, 68.0),
        (  8.0, 68.0), ( 14.0, 28.0), ( 24.0, 12.0), (24.0,  0.0),
    ]
    for sy in (-1.0, 1.0):
        b.extrude_profile_x(0.0, sy * 298.0, 546.0, 1800.0, nj_prof, mat=M_CONCRETE)
        # Expansion joint posts & galvanized steel pipe safety rail
        for rx in range(-800, 820, 200):
            b.box(rx, sy * 298.0, 616.0, 14.0, 12.0, 16.0, mat=M_METAL)
        b.cyl(0.0, sy * 298.0, 614.0, 6.0, 6.0, 1800.0, 8, mat=M_METAL, ry=90.0)


def build_prop_harbor_pier(b: KitBuilder) -> None:
    """~16m x 7.5m x 2.6m weathered timber & concrete coastal dock pier with wooden mooring bollards, steel cargo cleats & support pilings."""
    # 12 Heavy Cylindrical Support Pilings (z=0 up to deck z=155; fender corner dolphins up to z=260 cm)
    for ix, px in enumerate((-720.0, -360.0, 0.0, 360.0, 720.0)):
        for sy in (-1.0, 0.0, 1.0):
            py = sy * 320.0
            is_dolphin = (ix in (0, 4)) and (abs(sy) > 0.5)
            ph = 260.0 if is_dolphin else 155.0
            r = 28.0 if is_dolphin else 23.0
            b.cyl(px, py, ph * 0.5, r, r * 0.94, ph, 12, mat=M_WOOD)
            if is_dolphin:
                b.cyl(px, py, 210.0, r + 2.5, r + 2.5, 16.0, 12, mat=M_METAL_RUST)
                b.cyl(px, py, 140.0, r + 2.5, r + 2.5, 14.0, 12, mat=M_METAL_RUST)

    # Under-deck Longitudinal Stringer Beams & Concrete Land Abutment Beam
    b.box(-740.0, 0.0, 95.0, 120.0, 730.0, 190.0, mat=M_CONCRETE)
    for sy in (-320.0, -160.0, 0.0, 160.0, 320.0):
        b.box(0.0, sy, 148.0, 1560.0, 26.0, 28.0, mat=M_WOOD)
    for px in (-720.0, -360.0, 0.0, 360.0, 720.0):
        b.box(px, 0.0, 130.0, 28.0, 700.0, 26.0, mat=M_CONCRETE)

    # Planked Weathered Timber Pier Deck (~16m x 7.5m, individual bevel-gapped planks)
    for i in range(28):
        px = -770.0 + i * 57.0
        b.box(px, 0.0, 170.0, 50.0, 748.0, 16.0, mat=M_WOOD)
    # Concrete / timber quay edge kerbs
    for sy in (-358.0, 358.0):
        b.box(0.0, sy, 188.0, 1600.0, 34.0, 24.0, mat=M_CONCRETE)

    # Wooden Mooring Bollards + T-Shaped Steel Cargo Cleats + Rubber Tire Fenders
    for bx in (-540.0, -180.0, 180.0, 540.0):
        for sy in (-1.0, 1.0):
            # Mooring bollard
            b.cyl(bx, sy * 345.0, 218.0, 20.0, 18.0, 62.0, 10, mat=M_WOOD)
            b.cyl(bx, sy * 345.0, 246.0, 24.0, 22.0, 12.0, 10, mat=M_METAL_RUST)
            # Steel cargo mooring cleat offset between bollards
            cx = bx + 95.0
            b.box(cx, sy * 352.0, 205.0, 18.0, 14.0, 16.0, mat=M_METAL)
            b.box(cx, sy * 352.0, 216.0, 56.0, 14.0, 10.0, mat=M_METAL)
            # Dockside hanging rubber tire fender
            b.cyl(bx, sy * 380.0, 132.0, 32.0, 32.0, 22.0, 12, mat=M_ASPHALT, rx=90.0)


def build_prop_suburb_fence_yard(b: KitBuilder) -> None:
    """~10m x 8m x 2.1m weathered suburban perimeter wood-slat/stone fence enclosure with open driveway gateposts & garden shed corner."""
    # Perimeter Stone Curb Plinth (~10m x 8m, open 3.2m driveway on -Y front side)
    # Rear (+Y) wall
    b.box(0.0, 388.0, 25.0, 1000.0, 28.0, 50.0, mat=M_STONE)
    # West (-X) & East (+X) walls
    b.box(-486.0, 0.0, 25.0, 28.0, 800.0, 50.0, mat=M_STONE)
    b.box( 486.0, 0.0, 25.0, 28.0, 800.0, 50.0, mat=M_STONE)
    # Front (-Y) flanking walls leaving central 320 cm driveway opening
    b.box(-330.0, -388.0, 25.0, 340.0, 28.0, 50.0, mat=M_STONE)
    b.box( 330.0, -388.0, 25.0, 340.0, 28.0, 50.0, mat=M_STONE)
    # Concrete driveway apron
    b.box(0.0, -340.0, 4.0, 320.0, 180.0, 8.0, mat=M_CONCRETE)

    # Wood-slat Fence Panels along Rear, West, East & Front Wings
    # Rear (+Y) horizontal & vertical slats
    for rx in range(-440, 460, 40):
        b.box(rx, 388.0, 118.0, 28.0, 10.0, 136.0, mat=M_WOOD)
    for rz in (75.0, 155.0):
        b.box(0.0, 382.0, rz, 980.0, 10.0, 14.0, mat=M_WOOD)
    # West (-X) & East (+X) slats
    for sx in (-486.0, 486.0):
        for ry in range(-340, 360, 40):
            b.box(sx, ry, 118.0, 10.0, 28.0, 136.0, mat=M_WOOD)
        for rz in (75.0, 155.0):
            b.box(sx * 0.985, 0.0, rz, 10.0, 780.0, 14.0, mat=M_WOOD)
    # Front (-Y) slats on left & right wings
    for fx0, fx1 in ((-460, -200), (200, 460)):
        for rx in range(fx0, fx1, 40):
            b.box(rx, -388.0, 118.0, 28.0, 10.0, 136.0, mat=M_WOOD)

    # Periodic Stone Fence Pillars + Twin Heavy Driveway Gateposts (200 cm tall)
    pillar_pts = [
        (-486.0, -388.0), (-486.0, 0.0), (-486.0, 388.0),
        (0.0, 388.0),
        (486.0, -388.0), (486.0, 0.0), (486.0, 388.0),
    ]
    for px, py in pillar_pts:
        b.box(px, py, 95.0, 44.0, 44.0, 190.0, mat=M_STONE)
        b.box(px, py, 196.0, 54.0, 54.0, 14.0, mat=M_CONCRETE)
    for gx in (-170.0, 170.0):
        b.box(gx, -388.0, 102.0, 56.0, 56.0, 204.0, mat=M_BRICK)
        b.box(gx, -388.0, 208.0, 68.0, 68.0, 16.0, mat=M_STONE)
    # Open inward-swung steel driveway gate leaves
    for sx in (-1.0, 1.0):
        gx = sx * 165.0
        b.box(gx, -305.0, 95.0, 10.0, 145.0, 14.0, mat=M_METAL)
        b.box(gx, -305.0, 155.0, 10.0, 145.0, 14.0, mat=M_METAL)
        for py in range(-360, -230, 28):
            b.box(gx, py, 118.0, 8.0, 8.0, 136.0, mat=M_METAL)

    # Corner Garden Tool Shed (North-West corner inside yard, total height 210 cm = 2.1m)
    b.box(-330.0, 240.0, 8.0, 260.0, 220.0, 16.0, mat=M_CONCRETE)
    b.box(-330.0, 240.0, 88.0, 240.0, 200.0, 144.0, mat=M_WOOD)
    b.box(-208.0, 240.0, 82.0, 12.0, 76.0, 132.0, mat=M_PLASTER)  # shed door
    b.box(-330.0, 138.0, 98.0, 64.0, 10.0, 56.0, mat=M_GLASS)      # small shed window
    b.pitched_roof_x(-330.0, 240.0, 160.0, 240.0, 200.0, 50.0, overhang=18.0,
                     mat_roof=M_ROOFTILE, mat_gable=M_WOOD, mat_eave=M_WOOD)


def build_prop_civilian_bus_truck(b: KitBuilder) -> None:
    """~9.2m x 2.55m x 3.1m realistic modern city transit bus facing +X (strictly Mat_CarPaint, Mat_GlassDark, Mat_Asphalt, Mat_Metal)."""
    # Lower Chassis Frame & Front/Rear Bumpers (ground clearance z=34)
    b.box(0.0, 0.0, 54.0, 895.0, 238.0, 42.0, mat=M_ASPHALT)
    b.box( 452.0, 0.0, 52.0, 24.0, 248.0, 38.0, mat=M_ASPHALT)  # front bumper
    b.box(-452.0, 0.0, 52.0, 24.0, 248.0, 40.0, mat=M_ASPHALT)  # rear bumper

    # Lower Body Skirt Panels (Mat_CarPaint) & Side Rub Rails (Mat_Metal)
    b.box(0.0, 0.0, 102.0, 908.0, 250.0, 64.0, mat=M_CARPAINT)
    for sy in (-127.0, 127.0):
        b.box(0.0, sy, 84.0, 895.0, 6.0, 12.0, mat=M_METAL)

    # Upper Window Band Core (recessed dark tinted glass greenhouse + painted roof/pillars)
    b.box(0.0, 0.0, 198.0, 888.0, 236.0, 128.0, mat=M_GLASS)
    # Front tapered nose & windshield frame (+X)
    b.frustum(442.0, 0.0, 72.0, 36.0, 246.0, 22.0, 238.0, 190.0, mat=M_CARPAINT)
    b.box(454.0, 0.0, 186.0, 14.0, 218.0, 110.0, mat=M_GLASS)  # panoramic windshield
    b.box(455.0, 0.0, 252.0, 18.0, 175.0, 24.0, mat=M_METAL)   # destination header
    # Rear body bulkhead & rear window (-X)
    b.box(-444.0, 0.0, 170.0, 28.0, 248.0, 188.0, mat=M_CARPAINT)
    b.box(-458.0, 0.0, 205.0, 8.0, 180.0, 75.0, mat=M_GLASS)

    # Roof Cap & Streamlined HVAC Pod (total height 310 cm = 3.1m)
    b.box(0.0, 0.0, 272.0, 906.0, 246.0, 22.0, mat=M_CARPAINT)
    b.frustum(-40.0, 0.0, 283.0, 340.0, 155.0, 290.0, 132.0, 27.0, mat=M_CARPAINT)  # HVAC pod
    b.box(-40.0, 0.0, 296.0, 220.0, 162.0, 12.0, mat=M_METAL)                      # HVAC side louver vents
    b.box(210.0, 0.0, 287.0, 76.0, 82.0, 8.0, mat=M_METAL)                         # front roof hatch

    # Structural Window Pillars on Both Sides + Passenger Bi-Fold Doors (+Y side)
    for px in (-420.0, -255.0, -90.0, 75.0, 240.0, 395.0):
        for sy in (-122.0, 122.0):
            b.box(px, sy, 198.0, 22.0, 12.0, 128.0, mat=M_METAL)
    # Bi-fold curb-side passenger doors (+Y at X = +315 and -170)
    for dx in (315.0, -170.0):
        b.box(dx, 124.0, 145.0, 110.0, 10.0, 195.0, mat=M_METAL)
        b.box(dx - 24.0, 128.0, 158.0, 38.0, 6.0, 145.0, mat=M_GLASS)
        b.box(dx + 24.0, 128.0, 158.0, 38.0, 6.0, 145.0, mat=M_GLASS)

    # Long-Arm Side Mirrors, Headlights (+X), Taillights (-X) & Front Grille
    for sy in (-1.0, 1.0):
        b.strut((438.0, sy * 124.0, 210.0), (464.0, sy * 142.0, 195.0), 3.5, mat=M_METAL)
        b.box(465.0, sy * 142.0, 185.0, 14.0, 12.0, 34.0, mat=M_METAL)
        b.box(460.0, sy * 92.0, 82.0, 8.0, 34.0, 18.0, mat=M_GLASS)
        b.box(-460.0, sy * 92.0, 92.0, 8.0, 32.0, 24.0, mat=M_GLASS)
    b.box(460.0, 0.0, 82.0, 8.0, 110.0, 24.0, mat=M_ASPHALT)

    # 4 Heavy Bus Wheels (radius 46 cm -> center at z=46 so bottom rests cleanly at z=0) & Wheel Arches
    for wx in (-270.0, 270.0):
        for sy in (-1.0, 1.0):
            wy = sy * 108.0
            b.cyl(wx, wy, 46.0, 46.0, 46.0, 34.0, 18, mat=M_ASPHALT, rx=90.0)
            b.cyl(wx, wy + sy * 3.0, 46.0, 26.0, 26.0, 32.0, 14, mat=M_METAL, rx=90.0)
            # Wheel-arch fender flare
            b.box(wx, sy * 126.0, 94.0, 116.0, 12.0, 16.0, mat=M_ASPHALT)


# ==============================================================================
# BUILDER REGISTRY
# ==============================================================================

ASSETS: List[Tuple[str, object, Sequence[int] | None]] = [
    ("SM_WW3_Hero_KremlinTower",     build_hero_kremlin_tower,     None),
    ("SM_WW3_Hero_GoldenGatePylon",  build_hero_golden_gate_pylon,  None),
    ("SM_WW3_Hero_SuezControlTower", build_hero_suez_control_tower, None),
    ("SM_WW3_Hero_SeoulNamsanTower", build_hero_seoul_namsan_tower, None),
    ("SM_WW3_Hero_AlpineBunkerFort", build_hero_alpine_bunker_fort, None),
    ("SM_WW3_Hero_OilRefineryRig",   build_hero_oil_refinery_rig,   None),
    ("SM_WW3_Prop_HighwayOverpass",  build_prop_highway_overpass,  None),
    ("SM_WW3_Prop_HarborPier",       build_prop_harbor_pier,       None),
    ("SM_WW3_Prop_SuburbFenceYard",  build_prop_suburb_fence_yard,  None),
    ("SM_WW3_Prop_CivilianBusTruck", build_prop_civilian_bus_truck, (M_CARPAINT, M_GLASS, M_ASPHALT, M_METAL)),
]


def parse_args() -> argparse.Namespace:
    raw = sys.argv
    if "--" in raw:
        argv = raw[raw.index("--") + 1:]
    elif raw and "blender" in Path(raw[0]).name.lower():
        argv = []
    else:
        argv = raw[1:]
    p = argparse.ArgumentParser(description="Build 10 Cycle-3 Hero Landmark & Google Street View Prop GLBs.")
    p.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR))
    return p.parse_args(argv)


def main() -> int:
    args = parse_args()
    out_dir = Path(args.out_dir)
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()
    t0 = time.time()
    report: Dict[str, dict] = {}

    for mesh_name, fn, forced_slots in ASSETS:
        _clear_scene(bpy)
        mats = _create_materials(bpy)
        b = KitBuilder(bmesh, Euler, Matrix, Vector)
        fn(b)
        out_path = out_dir / f"{mesh_name}.glb"
        sz_bytes, mat_names = b.finalize_and_export(bpy, mesh_name, mats, out_path, forced_slots)
        obj = bpy.data.objects[mesh_name]
        dims = obj.dimensions
        min_z_m = min(v.co.z for v in obj.data.vertices)
        report[mesh_name] = {
            "file": str(out_path),
            "bytes": sz_bytes,
            "verts": len(obj.data.vertices),
            "tris": len(obj.data.polygons),
            "dims_m": [round(dims.x, 2), round(dims.y, 2), round(dims.z, 2)],
            "min_z_m": round(min_z_m, 4),
            "materials": mat_names,
        }
        print(
            f"  [C3] {mesh_name:30s} -> {sz_bytes:7,d} B | "
            f"dims={report[mesh_name]['dims_m']}m | min_z={report[mesh_name]['min_z_m']:.4f} | "
            f"verts={report[mesh_name]['verts']:5d} | tris={report[mesh_name]['tris']:5d} | mats={mat_names}"
        )

    rep_path = out_dir / "cycle3_landmarks_report.json"
    rep_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[WW3 Cycle3] Exported {len(report)} GLBs in {time.time() - t0:.2f}s -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
