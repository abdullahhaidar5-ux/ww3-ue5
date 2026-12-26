#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Hyper-Detailed Neighborhood Architectural Kit
===================================================================================
Builds 9 modular, metric-UV-mapped (240 cm) PBR architectural GLBs with realistic
multi-material slot names into:
  C:\\WW3_Build\\_Staging\\Converted\\Neighborhoods\\SM_WW3_Arch_<key>.glb

Material Slots (consistent across all 9 meshes):
  0: Mat_Plaster
  1: Mat_Brick
  2: Mat_RoofTile
  3: Mat_Concrete
  4: Mat_Stone
  5: Mat_Wood
  6: Mat_MetalRust
  7: Mat_GlassDark

Keys:
  urban_midrise, suburb_house, village_villa, industrial_depot,
  landmark_tower, landmark_mosque, landmark_cathedral,
  landmark_port_crane, landmark_fortress

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\blender_build_urban_neighborhood_kit.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Dict, List, Sequence, Tuple

DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Neighborhoods")
METRIC_UV_SCALE_CM = 240.0

# (Name, BaseColor RGBA, Metallic, Roughness, Specular)
MAT_SPECS: List[Tuple[str, Tuple[float, float, float, float], float, float, float]] = [
    ("Mat_Plaster",   (0.64, 0.58, 0.48, 1.0), 0.00, 0.88, 0.25),
    ("Mat_Brick",     (0.45, 0.21, 0.16, 1.0), 0.00, 0.86, 0.30),
    ("Mat_RoofTile",  (0.48, 0.22, 0.14, 1.0), 0.02, 0.72, 0.38),
    ("Mat_Concrete",  (0.38, 0.40, 0.41, 1.0), 0.02, 0.84, 0.34),
    ("Mat_Stone",     (0.46, 0.44, 0.39, 1.0), 0.00, 0.88, 0.28),
    ("Mat_Wood",      (0.31, 0.20, 0.12, 1.0), 0.00, 0.78, 0.32),
    ("Mat_MetalRust", (0.20, 0.17, 0.15, 1.0), 0.76, 0.54, 0.55),
    ("Mat_GlassDark", (0.07, 0.12, 0.16, 1.0), 0.36, 0.14, 0.82),
]

M_PLASTER = 0
M_BRICK = 1
M_ROOFTILE = 2
M_CONCRETE = 3
M_STONE = 4
M_WOOD = 5
M_METAL = 6
M_GLASS = 7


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


class ArchBuilder:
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
                mat: int = 0, rz: float = 0.0) -> None:
        hx0, hy0, hx1, hy1 = sx0 * 0.5, sy0 * 0.5, sx1 * 0.5, sy1 * 0.5
        pts = [
            (-hx0, -hy0, 0.0), (hx0, -hy0, 0.0), (hx0, hy0, 0.0), (-hx0, hy0, 0.0),
            (-hx1, -hy1, h), (hx1, -hy1, h), (hx1, hy1, h), (-hx1, hy1, h),
        ]
        vs = [self.bm.verts.new(p) for p in pts]
        for idxs in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            f = self.bm.faces.new([vs[i] for i in idxs])
            f.material_index = mat
            f.smooth = False
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=vs)

    def cyl(self, cx: float, cy: float, cz: float, r0: float, r1: float, length: float,
            segs: int = 14, mat: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True) -> None:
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

    def dome(self, cx: float, cy: float, z_base: float, radius: float, segs: int = 18, rings: int = 8,
             mat: int = 0, z_scale: float = 1.0) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings * 2, radius=radius)
        vs = res["verts"]
        for v in vs:
            if v.co.z < 0.0:
                v.co.z = 0.0
            else:
                v.co.z *= z_scale
        self._tag(vs, mat, self.Matrix.Translation((cx, cy, z_base)), smooth=True)
        self.bmesh.ops.remove_doubles(self.bm, verts=vs, dist=0.2)

    def arch(self, cx: float, cy: float, z_base: float, depth_x: float, span_y: float, h_z: float,
             segs: int = 10, mat: int = 0, rz: float = 0.0) -> None:
        hx, hy = depth_x * 0.5, span_y * 0.5
        prof = [(-hy, 0.0)]
        for i in range(segs + 1):
            a = math.pi * (1.0 - i / segs)
            prof.append((math.cos(a) * hy, math.sin(a) * h_z))
        prof.append((hy, 0.0))
        fv = [self.bm.verts.new((hx, py, pz)) for py, pz in prof]
        bv = [self.bm.verts.new((-hx, py, pz)) for py, pz in prof]
        f1 = self.bm.faces.new(fv); f1.material_index = mat
        f2 = self.bm.faces.new(list(reversed(bv))); f2.material_index = mat
        n = len(prof)
        for i in range(n):
            j = (i + 1) % n
            f = self.bm.faces.new([fv[i], bv[i], bv[j], fv[j]])
            f.material_index = mat
            f.smooth = (1 <= i < n - 2)
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_base, rz=rz), verts=fv + bv)

    def strut(self, p0: Tuple[float, float, float], p1: Tuple[float, float, float], r: float,
              mat: int = M_METAL, segs: int = 6) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1.0:
            return
        mid = (v0 + v1) * 0.5
        quat = self.Vector((0.0, 0.0, 1.0)).rotation_difference(diff.normalized())
        xf = self.Matrix.Translation(mid) @ quat.to_matrix().to_4x4()
        res = self.bmesh.ops.create_cone(self.bm, cap_ends=True, cap_tris=False, segments=segs, radius1=r, radius2=r, depth=length)
        self._tag(res["verts"], mat, xf, False)

    def pitched_roof_x(self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
                       overhang: float = 30.0, mat_roof: int = M_ROOFTILE, mat_gable: int = M_PLASTER, mat_eave: int = M_WOOD) -> None:
        hx = w * 0.5 + overhang
        hy = d * 0.5 + overhang
        slope = math.hypot(hy, ridge_h)
        ang = math.degrees(math.atan2(ridge_h, hy))
        self.box(cx, cy - hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 16.0, mat=mat_roof, rx=ang)
        self.box(cx, cy + hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 16.0, mat=mat_roof, rx=-ang)
        self.box(cx, cy, z_base + ridge_h + 4.0, hx * 2.0 + 10.0, 22.0, 16.0, mat=mat_eave)
        self.box(cx, cy - hy + 6.0, z_base - 4.0, hx * 2.0, 14.0, 18.0, mat=mat_eave)
        self.box(cx, cy + hy - 6.0, z_base - 4.0, hx * 2.0, 14.0, 18.0, mat=mat_eave)
        for gx in (cx - w * 0.5 + 8.0, cx + w * 0.5 - 8.0):
            pts = [(gx - 8, -d * 0.5, z_base), (gx - 8, d * 0.5, z_base), (gx - 8, 0.0, z_base + ridge_h),
                   (gx + 8, -d * 0.5, z_base), (gx + 8, d * 0.5, z_base), (gx + 8, 0.0, z_base + ridge_h)]
            vs = [self.bm.verts.new((p[0], cy + p[1], p[2])) for p in pts]
            for idxs in ((0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (1, 2, 5, 4), (2, 0, 3, 5)):
                f = self.bm.faces.new([vs[i] for i in idxs])
                f.material_index = mat_gable

    def hipped_roof(self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
                    overhang: float = 28.0, mat_roof: int = M_ROOFTILE, mat_eave: int = M_WOOD) -> None:
        self.box(cx, cy, z_base + 7.0, w + overhang * 2.0, d + overhang * 2.0, 14.0, mat=mat_eave)
        self.frustum(cx, cy, z_base + 14.0, w + overhang * 1.85, d + overhang * 1.85, max(90.0, w * 0.42), max(90.0, d * 0.42), ridge_h, mat=mat_roof)
        self.box(cx, cy, z_base + 14.0 + ridge_h + 6.0, max(100.0, w * 0.44), max(100.0, d * 0.44), 12.0, mat=mat_eave)

    def window_row(self, cx: float, cy: float, z_center: float, count: int, spacing: float,
                   win_w: float, win_h: float, facing: str = "X+",
                   mat_frame: int = M_METAL, mat_glass: int = M_GLASS, mat_sill: int = M_CONCRETE,
                   shutters: bool = False, mat_shutter: int = M_WOOD) -> None:
        for i in range(count):
            off = (i - 0.5 * (count - 1)) * spacing
            if facing in ("X+", "X-"):
                sgn = 1.0 if facing == "X+" else -1.0
                wx, wy = cx, cy + off
                self.box(wx + sgn * 4.0, wy, z_center, 14.0, win_w + 16.0, win_h + 16.0, mat=mat_frame)
                self.box(wx + sgn * 9.0, wy, z_center, 6.0, win_w, win_h, mat=mat_glass)
                self.box(wx + sgn * 11.0, wy, z_center - win_h * 0.5 - 8.0, 20.0, win_w + 24.0, 12.0, mat=mat_sill)
                self.box(wx + sgn * 9.0, wy, z_center + win_h * 0.5 + 8.0, 18.0, win_w + 22.0, 12.0, mat=mat_frame)
                if shutters:
                    sw = win_w * 0.38
                    self.box(wx + sgn * 10.0, wy - win_w * 0.5 - sw * 0.5 - 10.0, z_center, 8.0, sw, win_h + 8.0, mat=mat_shutter)
                    self.box(wx + sgn * 10.0, wy + win_w * 0.5 + sw * 0.5 + 10.0, z_center, 8.0, sw, win_h + 8.0, mat=mat_shutter)
            else:
                sgn = 1.0 if facing == "Y+" else -1.0
                wx, wy = cx + off, cy
                self.box(wx, wy + sgn * 4.0, z_center, win_w + 16.0, 14.0, win_h + 16.0, mat=mat_frame)
                self.box(wx, wy + sgn * 9.0, z_center, win_w, 6.0, win_h, mat=mat_glass)
                self.box(wx, wy + sgn * 11.0, z_center - win_h * 0.5 - 8.0, win_w + 24.0, 20.0, 12.0, mat=mat_sill)
                self.box(wx, wy + sgn * 9.0, z_center + win_h * 0.5 + 8.0, win_w + 22.0, 18.0, 12.0, mat=mat_frame)
                if shutters:
                    sw = win_w * 0.38
                    self.box(wx - win_w * 0.5 - sw * 0.5 - 10.0, wy + sgn * 10.0, z_center, sw, 8.0, win_h + 8.0, mat=mat_shutter)
                    self.box(wx + win_w * 0.5 + sw * 0.5 + 10.0, wy + sgn * 10.0, z_center, sw, 8.0, win_h + 8.0, mat=mat_shutter)

    def ac_unit(self, cx: float, cy: float, cz: float, facing: str = "X+") -> None:
        if facing in ("X+", "X-"):
            sgn = 1.0 if facing == "X+" else -1.0
            self.box(cx + sgn * 22.0, cy, cz, 44.0, 74.0, 54.0, mat=M_METAL)
            self.cyl(cx + sgn * 45.0, cy - 12.0, cz, 19.0, 19.0, 8.0, 12, mat=M_CONCRETE, ry=90.0)
        else:
            sgn = 1.0 if facing == "Y+" else -1.0
            self.box(cx, cy + sgn * 22.0, cz, 74.0, 44.0, 54.0, mat=M_METAL)
            self.cyl(cx - 12.0, cy + sgn * 45.0, cz, 19.0, 19.0, 8.0, 12, mat=M_CONCRETE, rx=90.0)

    def parapet_wall(self, cx: float, cy: float, z_top: float, w: float, d: float, h: float = 65.0,
                     mat: int = M_CONCRETE, cap_mat: int = M_STONE) -> None:
        t = 28.0
        self.box(cx, cy - d * 0.5 + t * 0.5, z_top + h * 0.5, w, t, h, mat=mat)
        self.box(cx, cy + d * 0.5 - t * 0.5, z_top + h * 0.5, w, t, h, mat=mat)
        self.box(cx - w * 0.5 + t * 0.5, cy, z_top + h * 0.5, t, d - 2 * t, h, mat=mat)
        self.box(cx + w * 0.5 - t * 0.5, cy, z_top + h * 0.5, t, d - 2 * t, h, mat=mat)
        self.box(cx, cy - d * 0.5 + t * 0.5, z_top + h + 6.0, w + 12.0, t + 10.0, 12.0, mat=cap_mat)
        self.box(cx, cy + d * 0.5 - t * 0.5, z_top + h + 6.0, w + 12.0, t + 10.0, 12.0, mat=cap_mat)
        self.box(cx - w * 0.5 + t * 0.5, cy, z_top + h + 6.0, t + 10.0, d - 2 * t, 12.0, mat=cap_mat)
        self.box(cx + w * 0.5 - t * 0.5, cy, z_top + h + 6.0, t + 10.0, d - 2 * t, 12.0, mat=cap_mat)

    def finalize_and_export(self, bpy, name: str, mats: List, out_path: Path) -> int:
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
        for v in self.bm.verts:
            v.co *= 0.01

        mesh = bpy.data.meshes.new(f"{name}_Mesh")
        self.bm.to_mesh(mesh)
        self.bm.free()
        for m in mats:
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
        return out_path.stat().st_size if out_path.is_file() else 0


# ------------------------------------------------------------------------------
# 9 Hyper-Detailed Architectural Builders
# ------------------------------------------------------------------------------
def build_urban_midrise(b: ArchBuilder) -> None:
    """4-story modern MW apartment block with balconies, AC units, recessed windows, rooftop parapet."""
    w, d = 1040.0, 780.0
    story_h = 310.0
    # Concrete plinth + 1st floor brick + upper 3 stories plaster + cornice bands
    b.box(0, 0, 22.0, w + 40.0, d + 40.0, 44.0, mat=M_CONCRETE)
    b.box(0, 0, 44.0 + story_h * 0.5, w, d, story_h, mat=M_BRICK)
    b.box(0, 0, 44.0 + story_h + story_h * 1.5, w - 16.0, d - 16.0, story_h * 3.0, mat=M_PLASTER)

    # Concrete floor slab bands & vertical pilasters
    for s in range(1, 5):
        zf = 44.0 + s * story_h
        b.box(0, 0, zf, w + 18.0, d + 18.0, 24.0, mat=M_CONCRETE)
    for px in (-w * 0.48, -w * 0.16, w * 0.16, w * 0.48):
        b.box(px, -d * 0.5, 44.0 + story_h * 2.0, 36.0, 28.0, story_h * 4.0, mat=M_CONCRETE)
        b.box(px,  d * 0.5, 44.0 + story_h * 2.0, 36.0, 28.0, story_h * 4.0, mat=M_CONCRETE)

    # Ground floor recessed retail storefront + canopy
    b.box(0, -d * 0.5 - 4.0, 165.0, 280.0, 18.0, 210.0, mat=M_GLASS)
    b.box(0, -d * 0.5 - 55.0, 280.0, 340.0, 110.0, 16.0, mat=M_METAL)
    b.window_row(-320.0, -d * 0.5, 195.0, 1, 0.0, 130.0, 140.0, "Y-")
    b.window_row( 320.0, -d * 0.5, 195.0, 1, 0.0, 130.0, 140.0, "Y-")

    # 4 stories of recessed framed windows on all 4 facades
    for s in range(1, 4):
        zc = 44.0 + (s + 0.5) * story_h
        b.window_row(0, -d * 0.5 + 8.0, zc, 4, 220.0, 115.0, 140.0, "Y-")
        b.window_row(0,  d * 0.5 - 8.0, zc, 4, 220.0, 115.0, 140.0, "Y+")
    for s in range(4):
        zc = 44.0 + (s + 0.5) * story_h
        b.window_row(-w * 0.5 + (8.0 if s > 0 else 0.0), 0, zc, 3, 210.0, 110.0, 135.0, "X-")
        b.window_row( w * 0.5 - (8.0 if s > 0 else 0.0), 0, zc, 3, 210.0, 110.0, 135.0, "X+")

    # Projecting concrete balconies + steel railings + AC condensers on floors 2..4
    for s in range(1, 4):
        zb = 44.0 + s * story_h + 12.0
        for bx in (-330.0, 330.0):
            for sgn_y, cy in ((-1.0, -d * 0.5 - 58.0), (1.0, d * 0.5 + 58.0)):
                b.box(bx, cy, zb, 240.0, 115.0, 18.0, mat=M_CONCRETE)
                b.box(bx, cy + sgn_y * 52.0, zb + 52.0, 236.0, 10.0, 12.0, mat=M_METAL)
                for px in (-110.0, -35.0, 35.0, 110.0):
                    b.box(bx + px, cy + sgn_y * 52.0, zb + 28.0, 8.0, 8.0, 48.0, mat=M_METAL)
                b.ac_unit(bx + 70.0, cy - sgn_y * 36.0, zb + 40.0, "Y-" if sgn_y < 0 else "Y+")

    # Rooftop parapet, stairwell penthouse, water tank, HVAC & comms mast
    z_roof = 44.0 + story_h * 4.0
    b.parapet_wall(0, 0, z_roof, w, d, h=72.0, mat=M_CONCRETE, cap_mat=M_STONE)
    b.box(-220.0, 90.0, z_roof + 115.0, 260.0, 220.0, 230.0, mat=M_PLASTER)
    b.box(-220.0, 90.0, z_roof + 236.0, 280.0, 240.0, 18.0, mat=M_CONCRETE)
    b.box(210.0, -80.0, z_roof + 42.0, 150.0, 100.0, 84.0, mat=M_METAL)
    b.cyl(240.0, 160.0, z_roof + 85.0, 56.0, 56.0, 110.0, 14, mat=M_METAL)
    b.strut((-220.0, 90.0, z_roof + 240.0), (-220.0, 90.0, z_roof + 440.0), 6.0, mat=M_METAL)


def build_suburb_house(b: ArchBuilder) -> None:
    """2-story pitched-roof suburban home with porch, chimney, garage, yard fence."""
    w, d = 740.0, 580.0
    # Stone foundation plinth
    b.box(0, 0, 25.0, w + 30.0, d + 30.0, 50.0, mat=M_STONE)
    # 1st floor brick, 2nd floor plaster siding
    b.box(0, 0, 50.0 + 135.0, w, d, 270.0, mat=M_BRICK)
    b.box(0, 0, 320.0 + 125.0, w - 12.0, d - 12.0, 250.0, mat=M_PLASTER)
    b.box(0, 0, 320.0, w + 16.0, d + 16.0, 22.0, mat=M_WOOD)

    # Pitched gable roof + brick chimney
    b.pitched_roof_x(0, 0, 570.0, w, d, ridge_h=210.0, overhang=34.0, mat_roof=M_ROOFTILE, mat_gable=M_PLASTER, mat_eave=M_WOOD)
    b.box(-210.0, 140.0, 740.0, 78.0, 78.0, 260.0, mat=M_BRICK)
    b.box(-210.0, 140.0, 876.0, 92.0, 92.0, 18.0, mat=M_STONE)

    # Covered front porch (-Y) with timber columns & steps
    b.box(0, -d * 0.5 - 85.0, 24.0, 420.0, 170.0, 48.0, mat=M_CONCRETE)
    b.box(0, -d * 0.5 - 195.0, 12.0, 170.0, 60.0, 24.0, mat=M_CONCRETE)
    b.box(0, -d * 0.5 - 85.0, 285.0, 440.0, 190.0, 16.0, mat=M_ROOFTILE, rx=14.0)
    for px in (-185.0, -75.0, 75.0, 185.0):
        b.box(px, -d * 0.5 - 155.0, 155.0, 20.0, 20.0, 230.0, mat=M_WOOD)
    # Front timber doorway
    b.box(0, -d * 0.5 - 8.0, 165.0, 105.0, 18.0, 210.0, mat=M_WOOD)

    # Attached side garage (+X)
    b.box(w * 0.5 + 170.0, 30.0, 165.0, 340.0, 420.0, 270.0, mat=M_PLASTER)
    b.pitched_roof_x(w * 0.5 + 170.0, 30.0, 300.0, 340.0, 420.0, ridge_h=120.0, overhang=24.0)
    b.box(w * 0.5 + 170.0, -184.0, 150.0, 230.0, 14.0, 205.0, mat=M_METAL)

    # Shuttered windows on 1st & 2nd floor
    b.window_row(-190.0, -d * 0.5, 190.0, 1, 0.0, 95.0, 115.0, "Y-", shutters=True)
    b.window_row( 190.0, -d * 0.5, 190.0, 1, 0.0, 95.0, 115.0, "Y-", shutters=True)
    b.window_row(0.0, -d * 0.5 + 6.0, 445.0, 3, 210.0, 90.0, 110.0, "Y-", shutters=True)
    b.window_row(0.0,  d * 0.5, 190.0, 3, 210.0, 95.0, 115.0, "Y+", shutters=True)
    b.window_row(0.0,  d * 0.5 - 6.0, 445.0, 3, 210.0, 90.0, 110.0, "Y+", shutters=True)
    b.window_row(-w * 0.5, 0.0, 190.0, 2, 220.0, 90.0, 110.0, "X-", shutters=True)
    b.window_row(-w * 0.5 + 6.0, 0.0, 445.0, 2, 220.0, 90.0, 110.0, "X-", shutters=True)

    # Yard wood picket fence around perimeter
    fw, fd = 1120.0, 920.0
    for fx in (-fw * 0.5, fw * 0.5):
        for py in range(-420, 421, 140):
            b.box(fx + 140.0, py, 52.0, 18.0, 18.0, 104.0, mat=M_WOOD)
        b.box(fx + 140.0, 0.0, 72.0, 10.0, fd, 14.0, mat=M_WOOD)
        b.box(fx + 140.0, 0.0, 34.0, 10.0, fd, 14.0, mat=M_WOOD)
    b.box(140.0, fd * 0.5, 72.0, fw, 10.0, 14.0, mat=M_WOOD)
    b.box(140.0, fd * 0.5, 34.0, fw, 10.0, 14.0, mat=M_WOOD)


def build_village_villa(b: ArchBuilder) -> None:
    """Mediterranean/ME courtyard stucco villa with terracotta tile roof, arches, shutters."""
    # Stone courtyard plinth
    b.box(0, 0, 16.0, 1060.0, 940.0, 32.0, mat=M_STONE)
    # Main rear wing (+Y) 2 stories
    b.box(0, 230.0, 32.0 + 270.0, 960.0, 360.0, 540.0, mat=M_PLASTER)
    b.hipped_roof(0, 230.0, 572.0, 960.0, 360.0, ridge_h=145.0, overhang=34.0, mat_roof=M_ROOFTILE, mat_eave=M_WOOD)
    # Left & Right 1-story wings enclosing courtyard
    b.box(-340.0, -140.0, 32.0 + 165.0, 280.0, 420.0, 330.0, mat=M_PLASTER)
    b.box( 340.0, -140.0, 32.0 + 165.0, 280.0, 420.0, 330.0, mat=M_PLASTER)
    b.hipped_roof(-340.0, -140.0, 362.0, 280.0, 420.0, ridge_h=105.0, overhang=26.0, mat_roof=M_ROOFTILE, mat_eave=M_WOOD)
    b.hipped_roof( 340.0, -140.0, 362.0, 280.0, 420.0, ridge_h=105.0, overhang=26.0, mat_roof=M_ROOFTILE, mat_eave=M_WOOD)

    # Courtyard arched loggia & terrace pergola
    for ax in (-150.0, 0.0, 150.0):
        b.arch(ax, 30.0, 32.0, 40.0, 130.0, 210.0, segs=8, mat=M_STONE, rz=90.0)
    b.box(0, 20.0, 275.0, 480.0, 95.0, 24.0, mat=M_WOOD)
    # Courtyard front wall + arched gate
    b.box(-175.0, -350.0, 32.0 + 115.0, 220.0, 36.0, 230.0, mat=M_STONE)
    b.box( 175.0, -350.0, 32.0 + 115.0, 220.0, 36.0, 230.0, mat=M_STONE)
    b.arch(0, -350.0, 32.0, 42.0, 135.0, 215.0, segs=8, mat=M_STONE, rz=90.0)
    b.box(0, -350.0, 130.0, 120.0, 18.0, 195.0, mat=M_WOOD)

    # Shuttered windows & balcony
    b.window_row(0, 50.0, 435.0, 4, 210.0, 90.0, 115.0, "Y-", shutters=True)
    b.window_row(0, 410.0, 195.0, 4, 210.0, 90.0, 115.0, "Y+", shutters=True)
    b.window_row(0, 410.0, 435.0, 4, 210.0, 90.0, 115.0, "Y+", shutters=True)
    b.window_row(-480.0, 0.0, 195.0, 3, 240.0, 88.0, 110.0, "X-", shutters=True)
    b.window_row( 480.0, 0.0, 195.0, 3, 240.0, 88.0, 110.0, "X+", shutters=True)


def build_industrial_depot(b: ArchBuilder) -> None:
    """Weathered steel warehouse with loading bays, silos, vents."""
    w, d, h = 1320.0, 840.0, 560.0
    # Heavy concrete loading dock platform & ramp
    b.box(0, -40.0, 45.0, w + 100.0, d + 160.0, 90.0, mat=M_CONCRETE)
    b.box(0, 0, 90.0 + h * 0.5, w, d, h, mat=M_METAL)
    # Corrugated/pitched low-slope industrial roof
    b.pitched_roof_x(0, 0, 90.0 + h, w, d, ridge_h=125.0, overhang=26.0, mat_roof=M_METAL, mat_gable=M_METAL, mat_eave=M_CONCRETE)

    # Exterior steel I-beam structural columns along walls
    for ix in range(-3, 4):
        bx = ix * 210.0
        b.box(bx, -d * 0.5 - 10.0, 90.0 + h * 0.5, 28.0, 26.0, h, mat=M_CONCRETE)
        b.box(bx,  d * 0.5 + 10.0, 90.0 + h * 0.5, 28.0, 26.0, h, mat=M_CONCRETE)

    # 3 recessed loading bays on -Y dock with corrugated canopies & dock bumpers
    for bx in (-360.0, 0.0, 360.0):
        b.box(bx, -d * 0.5 - 4.0, 240.0, 210.0, 16.0, 270.0, mat=M_CONCRETE)
        b.box(bx, -d * 0.5 - 12.0, 235.0, 185.0, 12.0, 245.0, mat=M_METAL)
        b.box(bx, -d * 0.5 - 65.0, 395.0, 230.0, 120.0, 14.0, mat=M_METAL, rx=14.0)

    # Clerestory glass strip windows
    b.window_row(0, -d * 0.5, 540.0, 5, 230.0, 150.0, 75.0, "Y-")
    b.window_row(0,  d * 0.5, 540.0, 5, 230.0, 150.0, 75.0, "Y+")

    # Twin cylindrical storage silos on +X with catwalk & pipes
    for sy in (-200.0, 200.0):
        b.cyl(w * 0.5 + 210.0, sy, 90.0 + 340.0, 155.0, 155.0, 680.0, 18, mat=M_METAL)
        b.cyl(w * 0.5 + 210.0, sy, 90.0 + 720.0, 160.0, 22.0, 95.0, 18, mat=M_METAL)
    b.box(w * 0.5 + 210.0, 0.0, 790.0, 65.0, 400.0, 16.0, mat=M_METAL)
    b.strut((w * 0.5, 0.0, 620.0), (w * 0.5 + 210.0, 0.0, 790.0), 14.0, mat=M_METAL)

    # Rooftop turbine vents & exhaust stacks
    for vx in (-360.0, 0.0, 360.0):
        b.cyl(vx, 0.0, 90.0 + h + 145.0, 44.0, 44.0, 65.0, 12, mat=M_METAL)
        b.cyl(vx, 0.0, 90.0 + h + 190.0, 54.0, 24.0, 36.0, 12, mat=M_CONCRETE)


def build_landmark_tower(b: ArchBuilder) -> None:
    """Modern iconic skyscraper/comms tower."""
    # Podium plaza
    b.box(0, 0, 180.0, 1140.0, 1140.0, 360.0, mat=M_STONE)
    b.box(0, -575.0, 120.0, 360.0, 30.0, 220.0, mat=M_GLASS)
    b.box(0, -640.0, 235.0, 420.0, 140.0, 20.0, mat=M_METAL)

    # Tier 1 core + vertical concrete fins + glass curtain wall
    b.box(0, 0, 360.0 + 650.0, 780.0, 780.0, 1300.0, mat=M_GLASS)
    for k in range(-2, 3):
        off = k * 175.0
        b.box(off, -395.0, 360.0 + 650.0, 36.0, 34.0, 1320.0, mat=M_CONCRETE)
        b.box(off,  395.0, 360.0 + 650.0, 36.0, 34.0, 1320.0, mat=M_CONCRETE)
        b.box(-395.0, off, 360.0 + 650.0, 34.0, 36.0, 1320.0, mat=M_CONCRETE)
        b.box( 395.0, off, 360.0 + 650.0, 34.0, 36.0, 1320.0, mat=M_CONCRETE)
    for zf in range(520, 1660, 220):
        b.box(0, 0, zf, 804.0, 804.0, 24.0, mat=M_CONCRETE)

    # Tier 2 setback + crown observation deck
    b.box(0, 0, 1660.0 + 480.0, 560.0, 560.0, 960.0, mat=M_GLASS)
    for zf in range(1820, 2620, 200):
        b.box(0, 0, zf, 584.0, 584.0, 22.0, mat=M_CONCRETE)
    b.box(0, 0, 2620.0 + 90.0, 620.0, 620.0, 180.0, mat=M_METAL)
    b.parapet_wall(0, 0, 2800.0, 580.0, 580.0, h=60.0, mat=M_CONCRETE, cap_mat=M_METAL)

    # Tapered spire mast & beacon ring
    b.frustum(0, 0, 2800.0, 240.0, 240.0, 80.0, 80.0, 240.0, mat=M_METAL)
    b.cyl(0, 0, 3040.0 + 280.0, 34.0, 8.0, 560.0, 12, mat=M_METAL)


def build_landmark_mosque(b: ArchBuilder) -> None:
    """Detailed regional dome + twin minarets + courtyard arcade."""
    # Raised stone plinth
    b.box(0, 0, 40.0, 1520.0, 1320.0, 80.0, mat=M_STONE)
    # Main prayer hall (+Y)
    b.box(0, 240.0, 80.0 + 330.0, 1060.0, 740.0, 660.0, mat=M_PLASTER)
    b.parapet_wall(0, 240.0, 740.0, 1060.0, 740.0, h=64.0, mat=M_STONE, cap_mat=M_STONE)
    # Octagonal drum + ribbed central dome + crescent finial
    b.prism(0, 240.0, 740.0, 12, 340.0, 320.0, 210.0, mat=M_STONE, smooth=False)
    b.dome(0, 240.0, 950.0, 315.0, segs=22, rings=10, mat=M_ROOFTILE, z_scale=1.18)
    b.cyl(0, 240.0, 950.0 + 370.0 + 75.0, 12.0, 4.0, 150.0, 8, mat=M_METAL)

    # Tall pointed-arch iwan portal facing courtyard (-Y)
    b.box(0, -135.0, 80.0 + 360.0, 320.0, 110.0, 720.0, mat=M_STONE)
    b.arch(0, -185.0, 80.0, 90.0, 200.0, 490.0, segs=12, mat=M_BRICK, rz=90.0)

    # Courtyard sahn arcade (left, right, front wings) + central fountain pavilion
    for sx in (-460.0, 460.0):
        b.box(sx, -320.0, 80.0 + 185.0, 130.0, 460.0, 370.0, mat=M_PLASTER)
        for ay in (-460.0, -320.0, -180.0):
            b.arch(sx + (-75.0 if sx > 0 else 75.0), ay, 80.0, 44.0, 110.0, 250.0, segs=8, mat=M_STONE)
    b.box(0, -560.0, 80.0 + 185.0, 1050.0, 130.0, 370.0, mat=M_PLASTER)
    b.prism(0, -340.0, 80.0, 8, 120.0, 120.0, 45.0, mat=M_STONE)
    b.dome(0, -340.0, 255.0, 95.0, segs=14, rings=6, mat=M_ROOFTILE, z_scale=0.9)
    for ang in range(0, 360, 60):
        rad = math.radians(ang)
        b.cyl(math.cos(rad) * 82.0, -340.0 + math.sin(rad) * 82.0, 165.0, 10.0, 10.0, 170.0, 8, mat=M_STONE)

    # Twin slender tiered minarets flanking main hall
    for mx in (-590.0, 590.0):
        b.box(mx, -80.0, 80.0 + 260.0, 170.0, 170.0, 520.0, mat=M_STONE)
        b.cyl(mx, -80.0, 600.0 + 460.0, 72.0, 60.0, 920.0, 14, mat=M_PLASTER)
        b.cyl(mx, -80.0, 1180.0, 95.0, 95.0, 40.0, 14, mat=M_STONE)
        b.cyl(mx, -80.0, 1520.0, 82.0, 82.0, 35.0, 14, mat=M_STONE)
        b.cyl(mx, -80.0, 1520.0 + 170.0, 54.0, 6.0, 340.0, 14, mat=M_METAL)

    b.window_row(0, 610.0, 420.0, 5, 190.0, 80.0, 170.0, "Y+")
    b.window_row(-530.0, 240.0, 420.0, 3, 210.0, 80.0, 170.0, "X-")
    b.window_row( 530.0, 240.0, 420.0, 3, 210.0, 80.0, 170.0, "X+")


def build_landmark_cathedral(b: ArchBuilder) -> None:
    """European gothic twin-spire cathedral/clocktower."""
    # Stone plinth & cruciform nave + transept
    b.box(0, 0, 35.0, 1480.0, 1020.0, 70.0, mat=M_STONE)
    b.box(-60.0, 0, 70.0 + 360.0, 1080.0, 500.0, 720.0, mat=M_STONE)
    b.pitched_roof_x(-60.0, 0, 790.0, 1080.0, 500.0, ridge_h=280.0, overhang=24.0, mat_roof=M_METAL, mat_gable=M_STONE, mat_eave=M_STONE)
    # Crossing transept
    b.box(-220.0, 0, 70.0 + 350.0, 420.0, 880.0, 700.0, mat=M_STONE)
    b.hipped_roof(-220.0, 0, 770.0, 420.0, 880.0, ridge_h=260.0, overhang=20.0, mat_roof=M_METAL, mat_eave=M_STONE)

    # Flying buttresses along N/S nave walls
    for bx in (-500.0, -350.0, 40.0, 190.0, 340.0):
        for sy in (-1.0, 1.0):
            b.box(bx, sy * 330.0, 70.0 + 270.0, 58.0, 110.0, 540.0, mat=M_STONE)
            b.strut((bx, sy * 320.0, 560.0), (bx, sy * 245.0, 710.0), 22.0, mat=M_STONE, segs=4)

    # Twin west bell towers (+X) with belfry louvers, clock faces & octagonal spires
    for ty in (-210.0, 210.0):
        b.box(500.0, ty, 70.0 + 680.0, 270.0, 270.0, 1360.0, mat=M_STONE)
        b.box(500.0, ty, 1430.0, 294.0, 294.0, 44.0, mat=M_CONCRETE)
        b.cyl(640.0, ty, 1140.0, 74.0, 74.0, 16.0, 16, mat=M_GLASS, ry=90.0)
        b.prism(500.0, ty, 1450.0, 8, 128.0, 8.0, 780.0, mat=M_METAL)
    # West facade rose window & triple arched portal (+X)
    b.cyl(520.0, 0.0, 680.0, 110.0, 110.0, 40.0, 18, mat=M_GLASS, ry=90.0)
    b.arch(610.0, 0.0, 70.0, 80.0, 160.0, 280.0, segs=10, mat=M_WOOD)
    b.window_row(-60.0, -250.0, 480.0, 5, 195.0, 70.0, 260.0, "Y-")
    b.window_row(-60.0,  250.0, 480.0, 5, 195.0, 70.0, 260.0, "Y+")


def build_landmark_port_crane(b: ArchBuilder) -> None:
    """Tall gantry container crane & harbor pier."""
    # Heavy concrete quay pier + timber fenders + rail tracks + bollards
    b.box(0, 0, 70.0, 1540.0, 1020.0, 140.0, mat=M_CONCRETE)
    b.box(0, -515.0, 70.0, 1540.0, 26.0, 120.0, mat=M_WOOD)
    for ry in (-320.0, 320.0):
        b.box(0, ry, 146.0, 1480.0, 24.0, 14.0, mat=M_METAL)
    for bx in (-640.0, -320.0, 0.0, 320.0, 640.0):
        b.cyl(bx, -470.0, 165.0, 22.0, 26.0, 50.0, 10, mat=M_METAL)

    # Stacked shipping containers on dock
    for cx, cy, cz, cm in [
        (-460.0, 40.0, 265.0, M_ROOFTILE),
        (-460.0, 40.0, 515.0, M_METAL),
        ( 460.0, 80.0, 265.0, M_BRICK),
    ]:
        b.box(cx, cy, cz, 560.0, 235.0, 245.0, mat=cm)

    # 4-legged A-frame steel gantry portal legs + cross beams
    legs_x = (-220.0, 220.0)
    legs_y = (-320.0, 320.0)
    z_top = 1480.0
    for lx in legs_x:
        for ly in legs_y:
            b.strut((lx, ly, 140.0), (lx * 0.78, ly * 0.78, z_top), 34.0, mat=M_ROOFTILE, segs=8)
        b.strut((lx, -320.0, 680.0), (lx, 320.0, 680.0), 22.0, mat=M_ROOFTILE)
        b.strut((lx * 0.78, -250.0, z_top), (lx * 0.78, 250.0, z_top), 28.0, mat=M_ROOFTILE)
    for ly in legs_y:
        b.strut((-220.0, ly, 680.0), (220.0, ly, 680.0), 22.0, mat=M_ROOFTILE)

    # Upper machinery house + cantilever waterside boom (-Y) & backreach (+Y)
    b.box(0, 140.0, z_top + 110.0, 380.0, 440.0, 210.0, mat=M_METAL)
    b.box(0, -180.0, z_top - 40.0, 210.0, 180.0, 140.0, mat=M_GLASS)
    # Twin main boom girders (-Y to +Y)
    for bx in (-145.0, 145.0):
        b.box(bx, -160.0, z_top + 20.0, 36.0, 1480.0, 68.0, mat=M_ROOFTILE)
    # Apex A-frame tower & diagonal forestay/backstay tension cables
    b.strut((-145.0, 120.0, z_top + 20.0), (0.0, 80.0, z_top + 560.0), 24.0, mat=M_ROOFTILE)
    b.strut(( 145.0, 120.0, z_top + 20.0), (0.0, 80.0, z_top + 560.0), 24.0, mat=M_ROOFTILE)
    for tx in (-145.0, 145.0):
        b.strut((0.0, 80.0, z_top + 560.0), (tx, -840.0, z_top + 40.0), 9.0, mat=M_METAL)
        b.strut((0.0, 80.0, z_top + 560.0), (tx,  540.0, z_top + 40.0), 9.0, mat=M_METAL)
    # Trolley & suspended spreader
    b.box(0, -560.0, z_top - 25.0, 310.0, 150.0, 42.0, mat=M_METAL)
    for sx in (-120.0, 120.0):
        b.strut((sx, -560.0, z_top - 45.0), (sx, -560.0, 920.0), 6.0, mat=M_METAL)
    b.box(0, -560.0, 900.0, 560.0, 230.0, 45.0, mat=M_ROOFTILE)


def build_landmark_fortress(b: ArchBuilder) -> None:
    """Historic weathered stone citadel bastions & ramparts."""
    w, d = 1440.0, 1240.0
    wall_h = 460.0
    # Outer battered stone curtain walls
    b.frustum(0, -d * 0.5, 0.0, w, 170.0, w - 40.0, 125.0, wall_h, mat=M_STONE)
    b.frustum(0,  d * 0.5, 0.0, w, 170.0, w - 40.0, 125.0, wall_h, mat=M_STONE)
    b.frustum(-w * 0.5, 0, 0.0, 170.0, d, 125.0, d - 40.0, wall_h, mat=M_STONE)
    b.frustum( w * 0.5, 0, 0.0, 170.0, d, 125.0, d - 40.0, wall_h, mat=M_STONE)

    # Crenellated merlons around curtain walls
    for mx in range(-580, 581, 145):
        b.box(mx, -d * 0.5 - 35.0, wall_h + 38.0, 72.0, 45.0, 76.0, mat=M_STONE)
        b.box(mx,  d * 0.5 + 35.0, wall_h + 38.0, 72.0, 45.0, 76.0, mat=M_STONE)
    for my in range(-480, 481, 145):
        b.box(-w * 0.5 - 35.0, my, wall_h + 38.0, 45.0, 72.0, 76.0, mat=M_STONE)
        b.box( w * 0.5 + 35.0, my, wall_h + 38.0, 45.0, 72.0, 76.0, mat=M_STONE)

    # 4 corner polygonal bastions with crenellations
    for cx in (-w * 0.5, w * 0.5):
        for cy in (-d * 0.5, d * 0.5):
            b.prism(cx, cy, 0.0, 8, 225.0, 195.0, wall_h + 80.0, mat=M_STONE)
            b.prism(cx, cy, wall_h + 80.0, 8, 210.0, 210.0, 45.0, mat=M_CONCRETE)

    # Arched front gatehouse (-Y) with twin flanking towers & timber gate
    b.box(0, -d * 0.5 - 20.0, 320.0, 320.0, 220.0, 640.0, mat=M_STONE)
    b.arch(0, -d * 0.5 - 120.0, 0.0, 60.0, 165.0, 290.0, segs=10, mat=M_WOOD, rz=90.0)
    b.box(0, -d * 0.5 - 115.0, 140.0, 150.0, 24.0, 270.0, mat=M_WOOD)

    # Raised inner courtyard & central stone keep tower + flagstaff
    b.box(0, 0, 70.0, w - 260.0, d - 260.0, 140.0, mat=M_CONCRETE)
    b.frustum(0, 80.0, 140.0, 560.0, 520.0, 520.0, 480.0, 860.0, mat=M_STONE)
    b.parapet_wall(0, 80.0, 1000.0, 520.0, 480.0, h=70.0, mat=M_STONE, cap_mat=M_STONE)
    b.window_row(0, -165.0, 640.0, 3, 140.0, 52.0, 120.0, "Y-")
    b.window_row(0,  325.0, 640.0, 3, 140.0, 52.0, 120.0, "Y+")
    b.strut((0.0, 80.0, 1000.0), (0.0, 80.0, 1320.0), 8.0, mat=M_METAL)


BUILDERS = {
    "urban_midrise": build_urban_midrise,
    "suburb_house": build_suburb_house,
    "village_villa": build_village_villa,
    "industrial_depot": build_industrial_depot,
    "landmark_tower": build_landmark_tower,
    "landmark_mosque": build_landmark_mosque,
    "landmark_cathedral": build_landmark_cathedral,
    "landmark_port_crane": build_landmark_port_crane,
    "landmark_fortress": build_landmark_fortress,
}


def parse_args() -> argparse.Namespace:
    raw = sys.argv
    if "--" in raw:
        argv = raw[raw.index("--") + 1 :]
    elif raw and "blender" in Path(raw[0]).name.lower():
        argv = []
    else:
        argv = raw[1:]
    p = argparse.ArgumentParser(description="Build 9 hyper-detailed neighborhood architectural GLBs.")
    p.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR))
    return p.parse_args(argv)


def main() -> int:
    args = parse_args()
    out_dir = Path(args.out_dir)
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()
    t0 = time.time()
    report: Dict[str, dict] = {}

    for key, fn in BUILDERS.items():
        _clear_scene(bpy)
        mats = _create_materials(bpy)
        b = ArchBuilder(bmesh, Euler, Matrix, Vector)
        fn(b)
        mesh_name = f"SM_WW3_Arch_{key}"
        out_path = out_dir / f"{mesh_name}.glb"
        sz_bytes = b.finalize_and_export(bpy, mesh_name, mats, out_path)
        obj = bpy.data.objects[mesh_name]
        report[key] = {
            "file": str(out_path),
            "bytes": sz_bytes,
            "verts": len(obj.data.vertices),
            "tris": len(obj.data.polygons),
            "materials": [m.name for m in obj.data.materials],
        }
        print(f"  [Arch] {mesh_name:30s} -> {sz_bytes:7,d} B | verts={report[key]['verts']:5d} | tris={report[key]['tris']:5d}")

    rep_path = out_dir / "neighborhood_kit_report.json"
    rep_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[WW3 ArchKit] Exported {len(report)} architectural GLBs in {time.time() - t0:.2f}s -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
