#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 2 Iconic Global Landmarks & Street Furniture Kit (Blender 5.3.1)
======================================================================================
Builds 13 high-detail architectural hero landmark & street furniture GLBs with
world-metric 2.4m UVs, Z-up orientation (glTF Y-up exported -> UE Z-up cm), bottom
resting cleanly at Z=0, and realistic PBR material slot names into:
  C:\\WW3_Build\\_Staging\\Converted\\Cycle2_Landmarks\\

Material Palette:
  Mat_Concrete, Mat_Plaster, Mat_Brick, Mat_Stone, Mat_RoofTile,
  Mat_MetalRust, Mat_GlassDark, Mat_Wood, Mat_Asphalt

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background --python ^
      Tools\\ww3_asset_pipeline\\blender_build_hero_landmarks_and_streets.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Dict, List, Sequence, Tuple

DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle2_Landmarks")
METRIC_UV_SCALE_CM = 240.0

# (Name, BaseColor RGBA, Metallic, Roughness, Specular)
MAT_SPECS: List[Tuple[str, Tuple[float, float, float, float], float, float, float]] = [
    ("Mat_Concrete",  (0.42, 0.43, 0.44, 1.0), 0.02, 0.84, 0.34),
    ("Mat_Plaster",   (0.66, 0.61, 0.52, 1.0), 0.00, 0.88, 0.25),
    ("Mat_Brick",     (0.46, 0.22, 0.16, 1.0), 0.00, 0.86, 0.30),
    ("Mat_Stone",     (0.49, 0.46, 0.40, 1.0), 0.00, 0.88, 0.28),
    ("Mat_RoofTile",  (0.48, 0.21, 0.14, 1.0), 0.02, 0.72, 0.38),
    ("Mat_MetalRust", (0.22, 0.20, 0.18, 1.0), 0.78, 0.48, 0.56),
    ("Mat_GlassDark", (0.06, 0.12, 0.17, 1.0), 0.38, 0.12, 0.85),
    ("Mat_Wood",      (0.32, 0.21, 0.13, 1.0), 0.00, 0.78, 0.32),
    ("Mat_Asphalt",   (0.11, 0.11, 0.12, 1.0), 0.00, 0.90, 0.22),
]

M_CONCRETE = 0
M_PLASTER  = 1
M_BRICK    = 2
M_STONE    = 3
M_ROOFTILE = 4
M_METAL    = 5
M_GLASS    = 6
M_WOOD     = 7
M_ASPHALT  = 8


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
        hx, hy = depth_x * 0.5, span_y * 0.5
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
                   mat_frame: int = M_METAL, mat_glass: int = M_GLASS, mat_sill: int = M_CONCRETE) -> None:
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

        # Compact material slots to only those used (or explicit forced_slots order)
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
# 1..8: HERO GLOBAL LANDMARKS
# ==============================================================================

def build_hero_taipei_tower(b: KitBuilder) -> None:
    """~16m footprint, ~46m tall stepped pagoda skyscraper with 8 stacked canted glass tiers, corner ruyi medallions, steel spire."""
    # Stepped concrete plaza podium & glass lobby base (~16m x 16m)
    b.box(0, 0, 50.0, 1600.0, 1600.0, 100.0, mat=M_CONCRETE)
    b.box(0, 0, 130.0, 1460.0, 1460.0, 60.0, mat=M_STONE)
    b.frustum(0, 0, 160.0, 1320.0, 1320.0, 1220.0, 1220.0, 480.0, mat=M_GLASS)
    # Corner podium buttresses
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * 630.0, sy * 630.0, 400.0, 180.0, 180.0, 480.0, mat=M_STONE)
    # Entrance canopy (-Y)
    b.box(0, -760.0, 340.0, 440.0, 220.0, 35.0, mat=M_METAL)
    b.box(0, -680.0, 220.0, 340.0, 80.0, 120.0, mat=M_GLASS)

    # 8 stacked outward-flaring canted pagoda tiers
    z_cur = 640.0
    tier_h = 370.0
    for t in range(8):
        w_bot = 1140.0 - t * 42.0
        w_top = w_bot + 95.0  # iconic outward bamboo/pagoda cant
        b.frustum(0, 0, z_cur, w_bot, w_bot, w_top, w_top, tier_h, mat=M_GLASS)
        # Vertical mullion fins on all 4 facades
        for m in (-2, -1, 0, 1, 2):
            off = m * (w_bot * 0.19)
            b.strut((off, -w_bot * 0.5 - 8.0, z_cur), (off * 1.06, -w_top * 0.5 - 8.0, z_cur + tier_h), 12.0, mat=M_METAL)
            b.strut((off,  w_bot * 0.5 + 8.0, z_cur), (off * 1.06,  w_top * 0.5 + 8.0, z_cur + tier_h), 12.0, mat=M_METAL)
            b.strut((-w_bot * 0.5 - 8.0, off, z_cur), (-w_top * 0.5 - 8.0, off * 1.06, z_cur + tier_h), 12.0, mat=M_METAL)
            b.strut(( w_bot * 0.5 + 8.0, off, z_cur), ( w_top * 0.5 + 8.0, off * 1.06, z_cur + tier_h), 12.0, mat=M_METAL)
        # Tier cornice collar
        b.box(0, 0, z_cur + tier_h - 14.0, w_top + 36.0, w_top + 36.0, 28.0, mat=M_METAL)
        # Iconic corner ruyi scroll medallions on all 4 corners
        c_off = w_top * 0.5 + 14.0
        for sx in (-1.0, 1.0):
            for sy in (-1.0, 1.0):
                b.cyl(sx * c_off, sy * c_off, z_cur + tier_h - 36.0, 48.0, 48.0, 32.0, 10, mat=M_STONE, rx=90.0, rz=45.0)
                b.box(sx * (c_off - 14.0), sy * (c_off - 14.0), z_cur + tier_h - 85.0, 56.0, 56.0, 92.0, mat=M_CONCRETE, rz=45.0)
        z_cur += tier_h

    # Upper penthouse observatory crown + telescopic steel spire (~46m total)
    b.frustum(0, 0, z_cur, 760.0, 760.0, 580.0, 580.0, 260.0, mat=M_METAL)
    b.parapet_wall(0, 0, z_cur + 260.0, 580.0, 580.0, h=55.0, t=24.0, mat=M_CONCRETE, cap_mat=M_METAL)
    b.box(0, 0, z_cur + 360.0, 340.0, 340.0, 200.0, mat=M_GLASS)
    b.prism(0, 0, z_cur + 460.0, 8, 125.0, 72.0, 220.0, mat=M_METAL)
    b.cyl(0, 0, z_cur + 840.0, 42.0, 10.0, 540.0, 12, mat=M_METAL)


def build_hero_azovstal_works(b: KitBuilder) -> None:
    """~26m x 18m x 22m Soviet heavy industrial steelworks with 3 tall blast-furnace silos, twin corrugated smelter halls, steel catwalk pipes, twin red-banded smokestacks."""
    # Heavy concrete industrial pad (26m x 18m)
    b.box(0, 0, 30.0, 2600.0, 1800.0, 60.0, mat=M_CONCRETE)

    # Twin corrugated smelter halls (south-west & south-east)
    for hx, hy, hw, hd, hh in [
        (-520.0, -340.0, 1180.0, 780.0, 680.0),
        ( 640.0, -360.0,  960.0, 720.0, 590.0),
    ]:
        b.box(hx, hy, 60.0 + 95.0, hw, hd, 190.0, mat=M_BRICK)
        b.box(hx, hy, 60.0 + 190.0 + (hh - 190.0) * 0.5, hw - 12.0, hd - 12.0, hh - 190.0, mat=M_METAL)
        b.pitched_roof_x(hx, hy, 60.0 + hh, hw, hd, 175.0, overhang=25.0, mat_roof=M_METAL, mat_gable=M_METAL, mat_eave=M_METAL)
        # Clerestory roof monitor with dark glass louvers
        b.box(hx, hy, 60.0 + hh + 175.0, hw * 0.72, 160.0, 95.0, mat=M_GLASS)
        b.box(hx, hy, 60.0 + hh + 230.0, hw * 0.76, 190.0, 24.0, mat=M_METAL)
        # Industrial roll-up bay door & high bay windows
        b.box(hx - hw * 0.5 - 8.0, hy, 220.0, 18.0, 260.0, 320.0, mat=M_CONCRETE)
        b.window_row(hx, hy - hd * 0.5, 420.0, 4, 210.0, 120.0, 110.0, "Y-", mat_sill=M_METAL)

    # 3 Tall Blast-Furnace Silos along the north yard
    silo_xs = (-760.0, -140.0, 460.0)
    for idx, sx in enumerate(silo_xs):
        sy = 420.0
        sh = 1180.0 if idx == 1 else 1040.0
        r = 215.0 if idx == 1 else 185.0
        b.cyl(sx, sy, 60.0 + 110.0, r + 25.0, r + 15.0, 220.0, 16, mat=M_CONCRETE)
        b.cyl(sx, sy, 60.0 + 220.0 + (sh - 220.0) * 0.5, r, r * 0.94, sh - 220.0, 16, mat=M_METAL)
        # External structural ring collars & service platform
        for rz in (420.0, 740.0, sh + 40.0):
            b.cyl(sx, sy, rz, r + 32.0, r + 32.0, 26.0, 16, mat=M_CONCRETE)
        # Conical top hopper & bleeder stack
        b.cyl(sx, sy, 60.0 + sh + 110.0, r * 0.95, 65.0, 220.0, 16, mat=M_METAL)
        b.cyl(sx, sy, 60.0 + sh + 280.0, 34.0, 30.0, 160.0, 10, mat=M_METAL)

    # Overhead steel catwalk truss & big-bore industrial ductwork pipes
    b.box(-140.0, 40.0, 820.0, 1480.0, 140.0, 95.0, mat=M_METAL)
    b.strut((-760.0, 420.0, 920.0), (-520.0, -340.0, 740.0), 46.0, mat=M_METAL, segs=10)
    b.strut((-140.0, 420.0, 1020.0), (640.0, -360.0, 680.0), 42.0, mat=M_METAL, segs=10)
    b.strut((-760.0, 420.0, 760.0), (460.0, 420.0, 760.0), 38.0, mat=M_METAL, segs=10)
    # Pipe support trestle columns
    for px in (-640.0, -140.0, 360.0):
        b.strut((px, 40.0, 60.0), (px, 40.0, 780.0), 22.0, mat=M_METAL)

    # Twin tall red-banded smokestacks (~22m tall)
    for stx, sty in ((980.0, 520.0), (-1060.0, 500.0)):
        b.box(stx, sty, 60.0 + 130.0, 260.0, 260.0, 260.0, mat=M_BRICK)
        # Main concrete/brick stack shaft up to 1760 cm
        b.cyl(stx, sty, 320.0 + 720.0, 118.0, 84.0, 1440.0, 14, mat=M_CONCRETE)
        # Alternating red-banded aviation warning stripes at top (1760..2200 cm)
        b.cyl(stx, sty, 1760.0 + 75.0, 84.0, 78.0, 150.0, 14, mat=M_ROOFTILE)
        b.cyl(stx, sty, 1910.0 + 70.0, 78.0, 72.0, 140.0, 14, mat=M_PLASTER)
        b.cyl(stx, sty, 2050.0 + 75.0, 72.0, 66.0, 150.0, 14, mat=M_ROOFTILE)
        b.cyl(stx, sty, 2195.0, 74.0, 74.0, 24.0, 14, mat=M_METAL)


def build_hero_miraflores_locks(b: KitBuilder) -> None:
    """~28m x 16m x 11m Panama Canal lock control pavilion, heavy concrete lock wall quays, angled steel miter gate leaves, gantry control bridge."""
    # Stepped concrete lock floor & twin heavy concrete lock wall quays (28m long along X)
    b.box(0, 0, 40.0, 2800.0, 1600.0, 80.0, mat=M_CONCRETE)
    # Lock water basin floor recessed visually using dark slate/concrete sump
    b.box(0, 0, 82.0, 2760.0, 680.0, 10.0, mat=M_ASPHALT)
    # Left (-Y) & Right (+Y) heavy stepped concrete quay walls
    for sy in (-1.0, 1.0):
        b.box(0, sy * 570.0, 240.0, 2800.0, 460.0, 320.0, mat=M_CONCRETE)
        # Upper coping edge & timber dock bumper fenders
        b.box(0, sy * 345.0, 395.0, 2800.0, 42.0, 28.0, mat=M_STONE)
        b.box(0, sy * 332.0, 260.0, 2780.0, 24.0, 90.0, mat=M_WOOD)
        # Towing locomotive ("mule") steel rail tracks along quay top
        for ry in (410.0, 485.0):
            b.box(0, sy * ry, 408.0, 2760.0, 18.0, 16.0, mat=M_METAL)
        # Cast-iron mooring bollards
        for bx in (-1100.0, -550.0, 0.0, 550.0, 1100.0):
            b.cyl(bx, sy * 375.0, 430.0, 18.0, 22.0, 55.0, 10, mat=M_METAL)

    # Twin pairs of angled steel miter gate leaves spanning the central lock chamber
    for gx in (-680.0, 680.0):
        for sy in (-1.0, 1.0):
            # Each leaf angles inward to meet at X = gx + 120
            b.box(gx + 65.0, sy * 175.0, 245.0, 36.0, 390.0, 310.0, mat=M_METAL, rz=sy * -21.0)
            # Horizontal structural girder ribs + top walkway grating
            for rz in (160.0, 260.0, 360.0):
                b.box(gx + 65.0, sy * 175.0, rz, 54.0, 395.0, 20.0, mat=M_CONCRETE, rz=sy * -21.0)
            b.box(gx + 65.0, sy * 175.0, 408.0, 68.0, 396.0, 14.0, mat=M_METAL, rz=sy * -21.0)

    # Miraflores 3-story Lock Control Pavilion on the North quay (+Y)
    px, py = 0.0, 595.0
    b.box(px, py, 400.0 + 185.0, 740.0, 380.0, 370.0, mat=M_PLASTER)
    # Shaded ground arcade columns facing lock
    for cx in (-280.0, -140.0, 0.0, 140.0, 280.0):
        b.box(px + cx, py - 210.0, 400.0 + 135.0, 36.0, 36.0, 270.0, mat=M_STONE)
    b.box(px, py - 140.0, 400.0 + 280.0, 760.0, 160.0, 34.0, mat=M_CONCRETE)
    # Upper wraparound glass observation gallery & terracotta hipped pavilion roof
    b.box(px, py, 770.0 + 105.0, 640.0, 310.0, 210.0, mat=M_GLASS)
    b.box(px, py, 770.0 + 215.0, 680.0, 340.0, 28.0, mat=M_CONCRETE)
    b.frustum(px, py, 1000.0, 760.0, 410.0, 220.0, 110.0, 130.0, mat=M_ROOFTILE)

    # Steel gantry control & signal bridge spanning across the lock chamber
    bx = -160.0
    for sy in (-1.0, 1.0):
        b.strut((bx - 60.0, sy * 390.0, 400.0), (bx - 30.0, sy * 390.0, 860.0), 20.0, mat=M_METAL)
        b.strut((bx + 60.0, sy * 390.0, 400.0), (bx + 30.0, sy * 390.0, 860.0), 20.0, mat=M_METAL)
    b.box(bx, 0.0, 860.0, 140.0, 840.0, 95.0, mat=M_METAL)
    b.box(bx, 0.0, 935.0, 160.0, 240.0, 65.0, mat=M_GLASS)


def build_hero_gibraltar_bastion(b: KitBuilder) -> None:
    """~20m x 16m x 18m weathered Moorish limestone keep tower, crenellated battlements, coastal gun casemate arches, radar mast."""
    # Coastal rock & limestone sea-escarpment plinth (20m x 16m)
    b.frustum(0, 0, 0.0, 2000.0, 1600.0, 1860.0, 1460.0, 220.0, mat=M_STONE)
    b.box(0, 0, 250.0, 1780.0, 1380.0, 60.0, mat=M_CONCRETE)

    # Battered limestone curtain walls & 4 corner artillery bastions
    wall_h = 460.0
    b.frustum(0, -610.0, 280.0, 1700.0, 180.0, 1640.0, 135.0, wall_h, mat=M_STONE)
    b.frustum(0,  610.0, 280.0, 1700.0, 180.0, 1640.0, 135.0, wall_h, mat=M_STONE)
    b.frustum(-780.0, 0, 280.0, 180.0, 1260.0, 135.0, 1200.0, wall_h, mat=M_STONE)
    b.frustum( 780.0, 0, 280.0, 180.0, 1260.0, 135.0, 1200.0, wall_h, mat=M_STONE)
    for sx in (-780.0, 780.0):
        for sy in (-610.0, 610.0):
            b.prism(sx, sy, 280.0, 8, 220.0, 195.0, wall_h + 70.0, mat=M_STONE)
            b.prism(sx, sy, 280.0 + wall_h + 70.0, 8, 205.0, 205.0, 38.0, mat=M_CONCRETE)

    # Row of 5 coastal gun casemate arches on the seaward (-Y) facade with heavy gun barrels
    for gx in (-520.0, -260.0, 0.0, 260.0, 520.0):
        b.arch(gx, -695.0, 310.0, 75.0, 155.0, 220.0, segs=10, mat=M_STONE, rz=90.0)
        b.box(gx, -685.0, 405.0, 110.0, 32.0, 150.0, mat=M_WOOD)
        b.cyl(gx, -755.0, 430.0, 16.0, 12.0, 145.0, 10, mat=M_METAL, rx=90.0)

    # Crenellated battlements around ramparts
    for mx in range(-660, 661, 165):
        b.box(mx, -650.0, 740.0 + 40.0, 80.0, 52.0, 80.0, mat=M_STONE)
        b.box(mx,  650.0, 740.0 + 40.0, 80.0, 52.0, 80.0, mat=M_STONE)
    for my in range(-450, 451, 150):
        b.box(-815.0, my, 740.0 + 40.0, 52.0, 80.0, 80.0, mat=M_STONE)
        b.box( 815.0, my, 740.0 + 40.0, 52.0, 80.0, 80.0, mat=M_STONE)

    # Inner terrace & Moorish Square Keep Tower (rising to ~14.5m + radar mast to 18m)
    b.box(0, 60.0, 440.0, 1340.0, 960.0, 320.0, mat=M_CONCRETE)
    b.frustum(0, 120.0, 600.0, 640.0, 580.0, 590.0, 530.0, 840.0, mat=M_STONE)
    b.parapet_wall(0, 120.0, 1440.0, 590.0, 530.0, h=75.0, t=32.0, mat=M_STONE, cap_mat=M_STONE)
    for mx in (-220.0, -75.0, 75.0, 220.0):
        b.box(mx, 120.0 - 250.0, 1545.0, 66.0, 44.0, 65.0, mat=M_STONE)
        b.box(mx, 120.0 + 250.0, 1545.0, 66.0, 44.0, 65.0, mat=M_STONE)
    b.window_row(0, -165.0, 1080.0, 3, 150.0, 58.0, 135.0, "Y-", mat_frame=M_STONE, mat_sill=M_STONE)
    b.window_row(0,  405.0, 1080.0, 3, 150.0, 58.0, 135.0, "Y+", mat_frame=M_STONE, mat_sill=M_STONE)

    # Modern coastal surveillance radar lattice mast & radome atop the keep (~18m)
    b.box(0, 120.0, 1480.0, 220.0, 220.0, 80.0, mat=M_CONCRETE)
    for lx in (-70.0, 70.0):
        for ly in (-70.0, 70.0):
            b.strut((lx, 120.0 + ly, 1520.0), (lx * 0.4, 120.0 + ly * 0.4, 1740.0), 10.0, mat=M_METAL)
    b.box(0, 120.0, 1755.0, 110.0, 110.0, 32.0, mat=M_METAL)
    b.cyl(0, 120.0, 1795.0, 34.0, 34.0, 48.0, 12, mat=M_PLASTER)
    b.box(0, 120.0, 1795.0, 165.0, 26.0, 38.0, mat=M_METAL)


def build_hero_alcatraz_cellhouse(b: KitBuilder) -> None:
    """~24m x 14m x 16m weathered concrete island cellhouse block with barred window bays, guard watchtower, octagonal white lighthouse tower."""
    # Rock island seawall plinth (24m x 14m)
    b.frustum(0, 0, 0.0, 2400.0, 1400.0, 2300.0, 1320.0, 180.0, mat=M_STONE)
    b.box(0, 0, 200.0, 2240.0, 1260.0, 40.0, mat=M_CONCRETE)

    # Main 3-story weathered concrete cellhouse block
    cw, cd, ch = 1640.0, 820.0, 740.0
    cx = -220.0
    b.box(cx, 0, 220.0 + ch * 0.5, cw, cd, ch, mat=M_CONCRETE)
    # Plaster frieze & overhanging cornice parapet
    b.box(cx, 0, 220.0 + ch - 45.0, cw + 24.0, cd + 24.0, 70.0, mat=M_PLASTER)
    b.parapet_wall(cx, 0, 220.0 + ch, cw, cd, h=55.0, t=26.0, mat=M_CONCRETE, cap_mat=M_STONE)

    # Long rhythmic barred cellhouse window bays (2 rows of 7 bays on both front/back)
    for wz in (440.0, 720.0):
        for side in ("Y-", "Y+"):
            sy = -cd * 0.5 if side == "Y-" else cd * 0.5
            sgn = -1.0 if side == "Y-" else 1.0
            b.window_row(cx, sy, wz, 7, 205.0, 95.0, 170.0, side, mat_frame=M_CONCRETE, mat_sill=M_STONE)
            # Vertical steel window bars across each bay
            for bi in range(7):
                bx_off = cx + (bi - 3.0) * 205.0
                for bar in (-28.0, 0.0, 28.0):
                    b.strut((bx_off + bar, sy + sgn * 14.0, wz - 80.0), (bx_off + bar, sy + sgn * 14.0, wz + 80.0), 4.0, mat=M_METAL)

    # Rooftop ventilators & elevated steel water tower
    for vx in (-680.0, -360.0, -40.0, 280.0):
        b.cyl(vx, 0, 220.0 + ch + 45.0, 26.0, 26.0, 90.0, 10, mat=M_METAL)
    # Guard Watchtower on West corner (-1020, -410)
    wx, wy = -980.0, -400.0
    b.box(wx, wy, 220.0 + 430.0, 240.0, 240.0, 860.0, mat=M_CONCRETE)
    b.box(wx, wy, 220.0 + 890.0, 310.0, 310.0, 60.0, mat=M_CONCRETE)
    b.box(wx, wy, 220.0 + 990.0, 260.0, 260.0, 140.0, mat=M_GLASS)
    b.frustum(wx, wy, 220.0 + 1060.0, 330.0, 330.0, 45.0, 45.0, 120.0, mat=M_METAL)

    # Iconic Octagonal White Lighthouse Tower on East end (+840, 0) rising to ~16m
    lx, ly = 840.0, 80.0
    b.prism(lx, ly, 220.0, 8, 220.0, 200.0, 180.0, mat=M_CONCRETE)
    b.prism(lx, ly, 400.0, 8, 175.0, 125.0, 860.0, mat=M_PLASTER)
    # Corbelled watch gallery + metal railing ring
    b.prism(lx, ly, 1260.0, 8, 165.0, 175.0, 55.0, mat=M_METAL)
    # Lantern room glass & copper/red dome cap (total ~16m = 1600 cm)
    b.cyl(lx, ly, 1315.0 + 85.0, 110.0, 110.0, 170.0, 12, mat=M_GLASS)
    b.dome(lx, ly, 1485.0, 118.0, segs=16, rings=6, mat=M_ROOFTILE, z_scale=0.85)
    b.cyl(lx, ly, 1590.0, 10.0, 4.0, 60.0, 8, mat=M_METAL)


def build_hero_manhattan_skyscraper(b: KitBuilder) -> None:
    """~18m x 18m x 42m stepped Art-Deco limestone & dark-glass metropolitan skyscraper with setbacks, rooftop water tower, and spire."""
    # Street podium base (18m x 18m)
    b.box(0, 0, 30.0, 1800.0, 1800.0, 60.0, mat=M_CONCRETE)
    b.box(0, 0, 60.0 + 260.0, 1740.0, 1740.0, 520.0, mat=M_STONE)
    # Grand Art-Deco arched lobby portal & storefront glass
    b.arch(0, -875.0, 60.0, 75.0, 340.0, 410.0, segs=12, mat=M_METAL, rz=90.0)
    b.box(0, -875.0, 220.0, 280.0, 25.0, 310.0, mat=M_GLASS)
    b.window_row(0, -870.0, 240.0, 4, 380.0, 180.0, 260.0, "Y-", mat_frame=M_METAL, mat_sill=M_STONE)
    b.window_row(0,  870.0, 240.0, 4, 380.0, 180.0, 260.0, "Y+", mat_frame=M_METAL, mat_sill=M_STONE)

    # 3 Progressive Art-Deco Setbacks with vertical limestone pilasters & dark-glass ribbons
    tiers = [
        (580.0, 1540.0, 1340.0),
        (1920.0, 1180.0, 1020.0),
        (2940.0, 820.0,  640.0),
    ]
    for z_bot, w, h in tiers:
        # Recessed dark-glass curtain core
        b.box(0, 0, z_bot + h * 0.5, w - 40.0, w - 40.0, h, mat=M_GLASS)
        # Vertical limestone pilasters along all 4 sides
        pil_count = max(3, int(w // 230.0))
        for i in range(pil_count):
            off = (i - 0.5 * (pil_count - 1)) * ((w - 110.0) / max(1, pil_count - 1))
            for sgn in (-1.0, 1.0):
                b.box(off, sgn * (w * 0.5 - 18.0), z_bot + h * 0.5, 68.0, 48.0, h, mat=M_STONE)
                b.box(sgn * (w * 0.5 - 18.0), off, z_bot + h * 0.5, 48.0, 68.0, h, mat=M_STONE)
        # Corner limestone piers & horizontal spandrel collar
        for sx in (-1.0, 1.0):
            for sy in (-1.0, 1.0):
                b.box(sx * (w * 0.5 - 38.0), sy * (w * 0.5 - 38.0), z_bot + h * 0.5, 110.0, 110.0, h, mat=M_STONE)
        b.box(0, 0, z_bot + h - 22.0, w + 32.0, w + 32.0, 44.0, mat=M_CONCRETE)
        b.parapet_wall(0, 0, z_bot + h, w, w, h=55.0, t=28.0, mat=M_STONE, cap_mat=M_CONCRETE)

    # Classic NYC Wooden-Stave Rooftop Water Tower on Setback 1 terrace
    wtx, wty, wtz = 520.0, 480.0, 1920.0
    for lx in (-75.0, 75.0):
        for ly in (-75.0, 75.0):
            b.strut((wtx + lx, wty + ly, wtz), (wtx + lx * 0.72, wty + ly * 0.72, wtz + 145.0), 10.0, mat=M_METAL)
    b.cyl(wtx, wty, wtz + 145.0 + 105.0, 88.0, 86.0, 210.0, 14, mat=M_WOOD)
    b.cyl(wtx, wty, wtz + 145.0 + 210.0 + 55.0, 96.0, 8.0, 110.0, 14, mat=M_ROOFTILE)

    # Crown Lantern & Tall Art-Deco Spire (~42m = 4200 cm)
    b.frustum(0, 0, 3580.0, 560.0, 560.0, 340.0, 340.0, 210.0, mat=M_METAL)
    b.box(0, 0, 3790.0 + 60.0, 240.0, 240.0, 120.0, mat=M_GLASS)
    b.cyl(0, 0, 3910.0 + 145.0, 44.0, 8.0, 290.0, 12, mat=M_METAL)


def build_hero_fulda_cathedral(b: KitBuilder) -> None:
    """~24m x 15m x 28m European Baroque twin-spire cathedral with central pediment, stone nave, arched stained-glass recesses, copper-clad domes/spires."""
    # Stepped limestone parvis plinth (24m x 15m)
    b.box(0, 0, 35.0, 2400.0, 1500.0, 70.0, mat=M_STONE)
    b.box(0, 0, 90.0, 2240.0, 1360.0, 40.0, mat=M_CONCRETE)

    # Central Baroque stone nave + pitched tile roof + side aisles
    b.box(120.0, 0, 110.0 + 490.0, 1780.0, 760.0, 980.0, mat=M_PLASTER)
    b.box(120.0, 0, 110.0 + 280.0, 1720.0, 1160.0, 560.0, mat=M_STONE)
    b.pitched_roof_x(120.0, 0, 1090.0, 1780.0, 760.0, 290.0, overhang=45.0, mat_roof=M_ROOFTILE, mat_gable=M_STONE)

    # Side aisle arched stained-glass window recesses + buttress piers
    for bx in (-460.0, -140.0, 180.0, 500.0, 820.0):
        for sy in (-1.0, 1.0):
            b.box(bx, sy * 585.0, 400.0, 85.0, 45.0, 580.0, mat=M_STONE)
            b.arch(bx + 160.0 if bx < 800.0 else bx - 160.0, sy * 585.0, 220.0, 40.0, 120.0, 220.0, segs=10, mat=M_GLASS, rz=90.0)

    # Apse semicircular sanctuary (+X end)
    b.cyl(1010.0, 0, 110.0 + 430.0, 340.0, 340.0, 860.0, 14, mat=M_STONE)
    b.dome(1010.0, 0, 970.0, 345.0, segs=14, rings=6, mat=M_ROOFTILE, z_scale=0.65)

    # Western Baroque Pediment Facade (-X end) with Portico Columns & Rose Window
    fx = -820.0
    b.box(fx, 0, 110.0 + 540.0, 160.0, 820.0, 1080.0, mat=M_STONE)
    # 4 Classical portico pilasters & triangular Baroque pediment
    for py in (-270.0, -110.0, 110.0, 270.0):
        b.cyl(fx - 85.0, py, 110.0 + 380.0, 34.0, 28.0, 760.0, 12, mat=M_STONE)
    b.extrude_profile_x(fx - 60.0, 0, 1190.0, 160.0, [(-420.0, 0.0), (420.0, 0.0), (0.0, 250.0)], mat=M_STONE)
    # Main wooden portal + arched stained-glass rose window
    b.arch(fx - 85.0, 0, 110.0, 45.0, 170.0, 280.0, segs=10, mat=M_WOOD, rz=90.0)
    b.cyl(fx - 85.0, 0, 780.0, 115.0, 115.0, 35.0, 16, mat=M_GLASS, ry=90.0)

    # Twin Symmetrical Western Bell Towers with bulbous copper domes & spires (~28m = 2800 cm)
    for sy in (-1.0, 1.0):
        tx, ty = -780.0, sy * 510.0
        b.box(tx, ty, 110.0 + 580.0, 420.0, 420.0, 1160.0, mat=M_STONE)
        b.box(tx, ty, 1270.0 + 260.0, 360.0, 360.0, 520.0, mat=M_PLASTER)
        # Belfry arched openings
        b.arch(tx - 185.0, ty, 1340.0, 36.0, 130.0, 240.0, segs=8, mat=M_GLASS, rz=90.0)
        b.box(tx, ty, 1790.0 + 25.0, 395.0, 395.0, 50.0, mat=M_STONE)
        # Octagonal lantern drum + Baroque copper-clad onion dome + slender spire
        b.prism(tx, ty, 1840.0, 8, 170.0, 155.0, 220.0, mat=M_PLASTER)
        b.dome(tx, ty, 2060.0, 175.0, segs=14, rings=7, mat=M_METAL, z_scale=1.35)
        b.cyl(tx, ty, 2530.0, 34.0, 8.0, 540.0, 10, mat=M_METAL)

    # Central Crossing Lantern Cupola
    b.prism(140.0, 0, 1360.0, 8, 140.0, 130.0, 210.0, mat=M_STONE)
    b.dome(140.0, 0, 1570.0, 135.0, segs=14, rings=6, mat=M_METAL, z_scale=1.2)


def build_hero_minaret_dome(b: KitBuilder) -> None:
    """~20m x 18m x 24m Middle Eastern grand courtyard mosque with central ribbed dome, twin slender tiered minarets, stone arcade colonnade, arched portal."""
    # Raised stone terrace plinth (20m x 18m)
    b.box(0, 0, 45.0, 2000.0, 1800.0, 90.0, mat=M_STONE)
    b.box(0, 0, 110.0, 1880.0, 1680.0, 40.0, mat=M_CONCRETE)

    # Front courtyard (sahn) stone arcade colonnade (-Y half)
    for ay in (-580.0, -320.0, -60.0):
        for sx in (-1.0, 1.0):
            b.box(sx * 760.0, ay, 130.0 + 220.0, 160.0, 220.0, 440.0, mat=M_STONE)
            b.arch(sx * 675.0, ay, 130.0, 45.0, 140.0, 260.0, segs=8, mat=M_PLASTER)
    # South entrance portal screen & monumental iwan arch (-Y)
    b.box(0, -730.0, 130.0 + 240.0, 1580.0, 160.0, 480.0, mat=M_STONE)
    b.box(0, -740.0, 130.0 + 340.0, 420.0, 210.0, 680.0, mat=M_PLASTER)
    b.arch(0, -850.0, 130.0, 65.0, 230.0, 420.0, segs=10, mat=M_WOOD, rz=90.0)
    # Central courtyard fountain basin
    b.prism(0, -340.0, 130.0, 8, 175.0, 175.0, 65.0, mat=M_STONE)
    b.cyl(0, -340.0, 220.0, 45.0, 22.0, 75.0, 10, mat=M_PLASTER)

    # Main Sanctuary Prayer Hall (+Y half)
    b.box(0, 340.0, 130.0 + 390.0, 1480.0, 860.0, 780.0, mat=M_PLASTER)
    b.parapet_wall(0, 340.0, 910.0, 1480.0, 860.0, h=70.0, t=30.0, mat=M_STONE, cap_mat=M_STONE)
    b.window_row(0, -90.0, 520.0, 5, 250.0, 85.0, 200.0, "Y-", mat_frame=M_STONE, mat_sill=M_STONE)
    b.window_row(0, 770.0, 520.0, 5, 250.0, 85.0, 200.0, "Y+", mat_frame=M_STONE, mat_sill=M_STONE)

    # Grand Central Clerestory Drum & Ribbed Dome
    b.cyl(0, 340.0, 910.0 + 135.0, 430.0, 420.0, 270.0, 20, mat=M_STONE)
    b.dome(0, 340.0, 1180.0, 415.0, segs=24, rings=10, mat=M_ROOFTILE, z_scale=1.12, ribbed=True)
    b.cyl(0, 340.0, 1740.0, 16.0, 6.0, 210.0, 8, mat=M_METAL)

    # Twin Slender Tiered Minarets flanking the sanctuary (~24m = 2400 cm)
    for sx in (-810.0, 810.0):
        my = 640.0
        b.box(sx, my, 130.0 + 340.0, 250.0, 250.0, 680.0, mat=M_STONE)
        b.prism(sx, my, 810.0, 8, 122.0, 102.0, 640.0, mat=M_PLASTER)
        # First corbelled balcony
        b.prism(sx, my, 1450.0, 8, 155.0, 165.0, 55.0, mat=M_STONE)
        # Upper cylindrical shaft + second balcony + conical spire cap + finial
        b.cyl(sx, my, 1505.0 + 240.0, 86.0, 74.0, 480.0, 14, mat=M_PLASTER)
        b.cyl(sx, my, 2010.0, 120.0, 128.0, 48.0, 14, mat=M_STONE)
        b.cyl(sx, my, 2034.0 + 130.0, 74.0, 5.0, 260.0, 14, mat=M_METAL)
        b.cyl(sx, my, 2345.0, 10.0, 4.0, 110.0, 8, mat=M_METAL)


# ==============================================================================
# 9..13: LIVING STREET FURNITURE & ROAD PROPS
# ==============================================================================

def build_prop_streetlamp(b: KitBuilder) -> None:
    """~0.5m x 1.6m x 7.2m modern galvanized steel streetlamp pole with curved cantilever arm & LED luminaire head."""
    # Anchor flange & tapered steel pole (total height 720 cm)
    b.box(0, 0, 10.0, 38.0, 38.0, 20.0, mat=M_CONCRETE)
    b.cyl(0, 0, 60.0, 14.0, 11.0, 80.0, 10, mat=M_METAL)
    b.cyl(0, 0, 360.0, 10.0, 6.5, 520.0, 10, mat=M_METAL)

    # Multi-segment smooth curved cantilever arm extending along +Y (~1.5m)
    arm_pts = [
        (0.0,   0.0, 615.0),
        (0.0,  25.0, 665.0),
        (0.0,  62.0, 696.0),
        (0.0, 105.0, 712.0),
        (0.0, 142.0, 714.0),
    ]
    for i in range(len(arm_pts) - 1):
        b.strut(arm_pts[i], arm_pts[i + 1], 5.5 - i * 0.4, mat=M_METAL, segs=8)

    # Sleek LED luminaire housing + optical underside lens
    b.box(0.0, 152.0, 710.0, 26.0, 52.0, 12.0, mat=M_METAL)
    b.box(0.0, 154.0, 703.0, 20.0, 42.0, 4.0, mat=M_GLASS)


def build_prop_parked_sedan(b: KitBuilder) -> None:
    """~4.5m x 1.85m x 1.45m realistic weathered modern civilian sedan silhouette (strictly Mat_MetalRust, Mat_GlassDark, Mat_Asphalt)."""
    # Lower chassis floor & bumpers (raised at wheel clearance z=22..56)
    b.box(0, 0, 42.0, 435.0, 174.0, 34.0, mat=M_METAL)
    b.box( 218.0, 0, 46.0, 24.0, 170.0, 32.0, mat=M_METAL)  # front bumper
    b.box(-218.0, 0, 46.0, 24.0, 170.0, 34.0, mat=M_METAL)  # rear bumper

    # Sculpted mid-body beltline, tapered hood (+X), and trunk (-X)
    b.frustum(115.0, 0, 56.0, 185.0, 176.0, 165.0, 164.0, 36.0, mat=M_METAL)   # hood
    b.frustum(-135.0, 0, 56.0, 145.0, 176.0, 130.0, 164.0, 42.0, mat=M_METAL)  # trunk
    b.box(0, 0, 76.0, 210.0, 178.0, 42.0, mat=M_METAL)                         # doors & cabin belt

    # Cabin greenhouse (windshield rake, roof, side windows, rear window)
    b.frustum(-18.0, 0, 96.0, 225.0, 154.0, 145.0, 136.0, 48.0, mat=M_GLASS)
    # Roof cap & A/B/C pillars
    b.box(-22.0, 0, 142.0, 146.0, 138.0, 10.0, mat=M_METAL)
    for sy in (-1.0, 1.0):
        b.strut(( 82.0, sy * 72.0, 96.0), ( 45.0, sy * 64.0, 142.0), 5.5, mat=M_METAL, segs=6)  # A-pillar
        b.strut((-10.0, sy * 74.0, 96.0), (-12.0, sy * 66.0, 142.0), 6.0, mat=M_METAL, segs=6)  # B-pillar
        b.strut((-115.0, sy * 72.0, 96.0), (-88.0, sy * 64.0, 142.0), 7.5, mat=M_METAL, segs=6) # C-pillar
        # Side mirrors
        b.box(58.0, sy * 92.0, 98.0, 16.0, 14.0, 10.0, mat=M_METAL)

    # Headlights (+X), taillights (-X), and radiator grille
    for sy in (-62.0, 62.0):
        b.box(224.0, sy, 66.0, 10.0, 32.0, 14.0, mat=M_GLASS)
        b.box(-224.0, sy, 74.0, 10.0, 34.0, 14.0, mat=M_GLASS)
    b.box(226.0, 0, 60.0, 8.0, 84.0, 18.0, mat=M_ASPHALT)

    # 4 Wheels (radius 32 cm -> center at z=32 so bottom rests cleanly at z=0) & flared wheel-arch brows
    for wx in (-138.0, 138.0):
        for sy in (-1.0, 1.0):
            wy = sy * 82.0
            b.cyl(wx, wy, 32.0, 32.0, 32.0, 22.0, 16, mat=M_ASPHALT, rx=90.0)
            b.cyl(wx, wy + sy * 2.0, 32.0, 19.0, 19.0, 20.0, 12, mat=M_METAL, rx=90.0)
            # Wheel-arch fender flare
            b.box(wx, sy * 86.0, 64.0, 76.0, 16.0, 12.0, mat=M_METAL)


def build_prop_concrete_jersey(b: KitBuilder) -> None:
    """~3.2m x 0.65m x 0.95m sloped New Jersey highway barrier with drainage notch & lifting holes."""
    # Authentic NJ barrier cross-section in (Y, Z) extruded 320 cm along X
    prof = [
        (-32.5,  0.0),
        (-32.5,  9.0),
        (-22.0, 26.0),
        ( -9.5, 95.0),
        (  9.5, 95.0),
        ( 22.0, 26.0),
        ( 32.5,  9.0),
        ( 32.5,  0.0),
        ( 12.0,  0.0),
        (  9.0,  9.0),  # central underside drainage notch
        ( -9.0,  9.0),
        (-12.0,  0.0),
    ]
    b.extrude_profile_x(0.0, 0.0, 0.0, 320.0, prof, mat=M_CONCRETE)
    # Recessed lifting pockets & steel lifting pins near top
    for lx in (-90.0, 90.0):
        b.box(lx, 0.0, 82.0, 24.0, 22.0, 14.0, mat=M_METAL)
    # End tongue-and-groove interlock key blocks
    b.box(-162.0, 0.0, 42.0, 8.0, 18.0, 54.0, mat=M_STONE)
    b.box( 162.0, 0.0, 42.0, 8.0, 18.0, 54.0, mat=M_STONE)


def build_prop_power_pylon(b: KitBuilder) -> None:
    """~4.8m x 4.8m x 16.5m steel lattice high-voltage transmission pylon with 3 cross-arms & ceramic insulators."""
    # 4 concrete footing pads (4.8m x 4.8m)
    bw = 230.0
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.box(sx * bw, sy * bw, 25.0, 65.0, 65.0, 50.0, mat=M_CONCRETE)

    # Tapered 4-sided steel lattice tower (heights in cm)
    bays = [
        (  50.0, 230.0,  340.0, 175.0),
        ( 340.0, 175.0,  660.0, 128.0),
        ( 660.0, 128.0,  980.0,  96.0),
        ( 980.0,  96.0, 1280.0,  72.0),
        (1280.0,  72.0, 1500.0,  46.0),
    ]
    for z0, h0, z1, h1 in bays:
        corners0 = [(-h0, -h0), (h0, -h0), (h0, h0), (-h0, h0)]
        corners1 = [(-h1, -h1), (h1, -h1), (h1, h1), (-h1, h1)]
        for i in range(4):
            j = (i + 1) % 4
            p0 = (corners0[i][0], corners0[i][1], z0)
            p1 = (corners1[i][0], corners1[i][1], z1)
            q0 = (corners0[j][0], corners0[j][1], z0)
            q1 = (corners1[j][0], corners1[j][1], z1)
            b.strut(p0, p1, 8.5, mat=M_METAL, segs=6)   # corner leg
            b.strut(p1, q1, 6.0, mat=M_METAL, segs=6)   # horizontal collar
            b.strut(p0, q1, 5.0, mat=M_METAL, segs=6)   # X-brace 1
            b.strut(q0, p1, 5.0, mat=M_METAL, segs=6)   # X-brace 2

    # Ground-wire peak spire to 1650 cm
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.strut((sx * 46.0, sy * 46.0, 1500.0), (0.0, 0.0, 1650.0), 6.0, mat=M_METAL, segs=6)

    # 3 Horizontal Steel Lattice Cross-Arms (along X) + hanging ceramic insulator strings
    arms = [
        ( 980.0, 290.0, 96.0),
        (1230.0, 340.0, 78.0),
        (1460.0, 250.0, 52.0),
    ]
    for az, span, root_w in arms:
        for sx in (-1.0, 1.0):
            tip = (sx * span, 0.0, az)
            for sy in (-1.0, 1.0):
                b.strut((sx * root_w, sy * root_w, az - 32.0), tip, 6.5, mat=M_METAL)
                b.strut((sx * root_w, sy * root_w, az + 32.0), tip, 5.5, mat=M_METAL)
            # Hanging ribbed ceramic insulator string
            for d_idx in range(4):
                iz = az - 18.0 - d_idx * 18.0
                b.cyl(sx * (span - 8.0), 0.0, iz, 13.0, 13.0, 8.0, 10, mat=M_PLASTER)
            b.strut((sx * (span - 8.0), 0.0, az), (sx * (span - 8.0), 0.0, az - 82.0), 3.0, mat=M_METAL)


def build_prop_asphalt_road_seg(b: KitBuilder) -> None:
    """~4.4m x 5.2m x 0.14m slightly beveled asphalt street segment with raised concrete side curbs and center dashed stripe (Mat_Asphalt + Mat_Concrete)."""
    # Slightly beveled asphalt road carriageway (376 -> 368 cm wide x 520 cm long x 8 cm thick)
    b.frustum(0, 0, 0.0, 376.0, 520.0, 368.0, 520.0, 8.0, mat=M_ASPHALT)
    for sx in (-1.0, 1.0):
        # Raised concrete side curb & shoulder block (outer X = ±220 cm -> total width 440 cm, height 14 cm)
        b.frustum(sx * 202.0, 0.0, 0.0, 36.0, 520.0, 30.0, 520.0, 14.0, mat=M_CONCRETE)
    # Center dashed road stripe segments (2 crisp dashes along Y)
    for dy in (-130.0, 130.0):
        b.box(0.0, dy, 8.5, 14.0, 150.0, 1.2, mat=M_CONCRETE)


# ==============================================================================
# BUILDER REGISTRY
# ==============================================================================

ASSETS: List[Tuple[str, object, Sequence[int] | None]] = [
    ("SM_WW3_Hero_TaipeiTower",         build_hero_taipei_tower,         None),
    ("SM_WW3_Hero_AzovstalWorks",       build_hero_azovstal_works,       None),
    ("SM_WW3_Hero_MirafloresLocks",     build_hero_miraflores_locks,     None),
    ("SM_WW3_Hero_GibraltarBastion",    build_hero_gibraltar_bastion,    None),
    ("SM_WW3_Hero_AlcatrazCellhouse",   build_hero_alcatraz_cellhouse,   None),
    ("SM_WW3_Hero_ManhattanSkyscraper", build_hero_manhattan_skyscraper, None),
    ("SM_WW3_Hero_FuldaCathedral",      build_hero_fulda_cathedral,      None),
    ("SM_WW3_Hero_MinaretDome",         build_hero_minaret_dome,         None),
    ("SM_WW3_Prop_Streetlamp",          build_prop_streetlamp,           None),
    ("SM_WW3_Prop_ParkedSedan",         build_prop_parked_sedan,         (M_METAL, M_GLASS, M_ASPHALT)),
    ("SM_WW3_Prop_ConcreteJersey",      build_prop_concrete_jersey,      None),
    ("SM_WW3_Prop_PowerPylon",          build_prop_power_pylon,          None),
    ("SM_WW3_Prop_AsphaltRoadSeg",      build_prop_asphalt_road_seg,     (M_ASPHALT, M_CONCRETE)),
]


def parse_args() -> argparse.Namespace:
    raw = sys.argv
    if "--" in raw:
        argv = raw[raw.index("--") + 1:]
    elif raw and "blender" in Path(raw[0]).name.lower():
        argv = []
    else:
        argv = raw[1:]
    p = argparse.ArgumentParser(description="Build 13 Cycle-2 Hero Landmark & Street Furniture GLBs.")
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
        report[mesh_name] = {
            "file": str(out_path),
            "bytes": sz_bytes,
            "verts": len(obj.data.vertices),
            "tris": len(obj.data.polygons),
            "dims_m": [round(dims.x, 2), round(dims.y, 2), round(dims.z, 2)],
            "materials": mat_names,
        }
        print(
            f"  [C2] {mesh_name:32s} -> {sz_bytes:7,d} B | "
            f"dims={report[mesh_name]['dims_m']}m | verts={report[mesh_name]['verts']:5d} | "
            f"tris={report[mesh_name]['tris']:5d} | mats={mat_names}"
        )

    rep_path = out_dir / "cycle2_landmarks_report.json"
    rep_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[WW3 Cycle2] Exported {len(report)} GLBs in {time.time() - t0:.2f}s -> {out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
