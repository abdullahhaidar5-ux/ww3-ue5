#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 7 High-Detail PBR 3D Models Builder (Blender 5.3)
====================================================================
Builds and exports 25 realistic, UV-mapped multi-material PBR `.glb` assets
(meters in GLB, Z-up, +X forward for vehicles/aircraft/missiles/weapons) into:
  C:\\WW3_Build\\_Staging\\Wave7\\Models\\

Also renders studio 3/4 EEVEE previews, composes two labeled contact sheets:
  - wave7_models_preview_1.png (Items 1-13: Regional Architecture & Street Props)
  - wave7_models_preview_2.png (Items 14-25: Units, Missiles, Weapons & Flag)
and writes:
  - wave7_models_manifest.json

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python C:\\WW3_Build\\Tools\\ww3_asset_pipeline\\build_wave7_models.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Wave7\Models")

# (name, base_color_rgba, metallic, roughness, specular, emissive_rgb, emissive_strength)
MatDef = Tuple[str, Tuple[float, float, float, float], float, float, float, Tuple[float, float, float], float]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Wave 7 Blender 3D GLBs, previews, and manifest.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Wave 7 GLBs & sheets.")
    parser.add_argument("--skip-renders", action="store_true", help="Skip studio PNG renders and contact sheets.")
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


def _create_materials(bpy, defs: Sequence[MatDef]) -> Tuple[List, List[Dict[str, object]]]:
    mats = []
    meta = []
    for name, rgba, metallic, roughness, specular, em_rgb, em_str in defs:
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
        if em_str > 0.0 and "Emission Color" in bsdf.inputs:
            bsdf.inputs["Emission Color"].default_value = (*em_rgb, 1.0)
            bsdf.inputs["Emission Strength"].default_value = em_str
        mats.append(mat)
        meta.append({
            "name": name,
            "base_color": list(rgba),
            "metallic": metallic,
            "roughness": roughness,
            "specular": specular,
            "emissive_color": list(em_rgb),
            "emissive_strength": em_str,
        })
    return mats, meta


def apply_metric_box_uvs(bm, tile_cm: float = 120.0, uv_name: str = "UVMap") -> None:
    uv_layer = bm.loops.layers.uv.get(uv_name) or bm.loops.layers.uv.new(uv_name)
    inv = 1.0 / max(tile_cm, 1e-3)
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


def export_glb(bpy, obj, out_path: Path) -> int:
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
    return out_path.stat().st_size if out_path.is_file() else 0


# ==============================================================================
# Procedural Centimeter-Space Modeler
# ==============================================================================
class Wave7Modeler:
    """Centimeter-space procedural bmesh builder with architectural, vehicle & weapon primitives."""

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

    def box(
        self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
        mat: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = False, bevel_w: float = 0.0,
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        xf = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag(res["verts"], mat, xf, smooth)
        if bevel_w > 0.0:
            vset = set(res["verts"])
            edges = [e for e in self.bm.edges if e.verts[0] in vset and e.verts[1] in vset]
            bev = self.bmesh.ops.bevel(
                self.bm, geom=edges, offset=bevel_w, segments=1, affect="EDGES", clamp_overlap=True
            )
            for f in bev.get("faces", []):
                f.material_index = mat
                f.smooth = smooth

    def frustum(
        self, cx: float, cy: float, z0: float, z1: float,
        sx0: float, sy0: float, sx1: float, sy1: float,
        mat: int, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        hx0, hy0 = 0.5 * sx0, 0.5 * sy0
        hx1, hy1 = 0.5 * sx1, 0.5 * sy1
        xf = self._xform(cx, cy, 0.0, rz=rz)
        pts_b = [(-hx0, -hy0, z0), (hx0, -hy0, z0), (hx0, hy0, z0), (-hx0, hy0, z0)]
        pts_t = [(-hx1, -hy1, z1), (hx1, -hy1, z1), (hx1, hy1, z1), (-hx1, hy1, z1)]
        vb = [self.bm.verts.new(xf @ self.Vector(p)) for p in pts_b]
        vt = [self.bm.verts.new(xf @ self.Vector(p)) for p in pts_t]
        faces = [(vb[3], vb[2], vb[1], vb[0]), (vt[0], vt[1], vt[2], vt[3])]
        for i in range(4):
            inext = (i + 1) % 4
            faces.append((vb[i], vb[inext], vt[inext], vt[i]))
        for fv in faces:
            try:
                f = self.bm.faces.new(fv)
                f.material_index = mat
                f.smooth = smooth
            except ValueError:
                pass

    def cyl_z(
        self, cx: float, cy: float, cz: float, r0: float, r1: float, length: float,
        segs: int, mat: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=cap_ends, cap_tris=False, segments=max(3, segs),
            radius1=max(0.0, r0), radius2=max(0.0, r1), depth=max(0.1, length),
        )
        self._tag(res["verts"], mat, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def cyl_x(
        self, x0: float, x1: float, cy: float, cz: float, r_back: float, r_front: float,
        segs: int, mat: int, smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        cx = 0.5 * (x0 + x1)
        length = abs(x1 - x0)
        if length < 0.05:
            return
        self.cyl_z(
            cx, cy, cz, r_back, r_front, length, segs, mat,
            ry=90.0 if x1 >= x0 else -90.0, smooth=smooth, cap_ends=cap_ends,
        )

    def cyl_y(
        self, cx: float, y0: float, y1: float, cz: float, r0: float, r1: float,
        segs: int, mat: int, smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        cy = 0.5 * (y0 + y1)
        length = abs(y1 - y0)
        if length < 0.05:
            return
        self.cyl_z(
            cx, cy, cz, r0, r1, length, segs, mat,
            rx=-90.0 if y1 >= y0 else 90.0, smooth=smooth, cap_ends=cap_ends,
        )

    def prism(
        self, cx: float, cy: float, z0: float, h: float, sides: int, r0: float, r1: float,
        mat: int, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        self.cyl_z(cx, cy, z0 + 0.5 * h, r0, r1, h, sides, mat, rz=rz, smooth=smooth)

    def sphere(
        self, cx: float, cy: float, cz: float, radius: float, segs: int, rings: int,
        mat: int, sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        xf = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag(res["verts"], mat, xf, smooth)

    def strut(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        r0: float, r1: float, segs: int, mat: int, smooth: bool = True,
    ) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 0.05:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xf = self.Matrix.Translation(mid) @ rot
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag(res["verts"], mat, xf, smooth)

    def beam(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        w: float, d: float, mat: int, smooth: bool = False,
    ) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 0.05:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xf = self.Matrix.Translation(mid) @ rot @ self.Matrix.Diagonal((w, d, length, 1.0))
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        self._tag(res["verts"], mat, xf, smooth)

    def loft_x(
        self, stations: Sequence[Tuple[float, float, float, float, int]],
        segs: int = 18, cap_start: bool = True, cap_end: bool = True, smooth: bool = True,
    ) -> None:
        """Loft elliptical rings along X: (x, ry, rz, cz, mat_to_next)."""
        rings: List[List] = []
        for x, ry, rz, cz, _m in stations:
            ring = []
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                y = max(0.05, ry) * math.cos(ang)
                z = cz + max(0.05, rz) * math.sin(ang)
                ring.append(self.bm.verts.new((x, y, z)))
            rings.append(ring)
        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            mi = stations[i][4]
            for s in range(segs):
                sn = (s + 1) % segs
                try:
                    f = self.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mi
                    f.smooth = smooth
                except ValueError:
                    pass
        if cap_start:
            try:
                f = self.bm.faces.new(tuple(reversed(rings[0])))
                f.material_index = stations[0][4]
            except ValueError:
                pass
        if cap_end:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = stations[-1][4]
            except ValueError:
                pass

    def loft_pts_x(
        self, stations: Sequence[Tuple[float, Sequence[Tuple[float, float]]]],
        mat: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = True,
    ) -> None:
        """Loft arbitrary closed (y, z) polygon profiles along X."""
        rings: List[List] = []
        for x, pts in stations:
            rings.append([self.bm.verts.new((x, y, z)) for y, z in pts])
        n = len(stations[0][1])
        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            for s in range(n):
                sn = (s + 1) % n
                try:
                    f = self.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mat
                    f.smooth = smooth
                except ValueError:
                    pass
        if cap_start:
            try:
                f = self.bm.faces.new(tuple(reversed(rings[0])))
                f.material_index = mat
            except ValueError:
                pass
        if cap_end:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = mat
            except ValueError:
                pass

    def airfoil_wing(
        self, stations: Sequence[Tuple[float, float, float, float, float]],
        mat: int, n_prof: int = 12,
    ) -> None:
        """Loft NACA-style airfoil wing across stations: (x_le, x_te, y, z, half_thick)."""
        profile: List[Tuple[float, float]] = []
        for i in range(n_prof):
            ang = (2.0 * math.pi * i) / n_prof
            xc = 0.5 * math.cos(ang)  # +0.5 LE, -0.5 TE
            t = 0.5 - xc
            yt = 2.96 * (0.2969 * math.sqrt(max(1e-4, t)) - 0.1260 * t - 0.3516 * t * t + 0.2843 * t**3 - 0.1015 * t**4)
            profile.append((xc, yt if math.sin(ang) >= 0.0 else -yt))

        rings: List[List] = []
        for x_le, x_te, y, z, ht in stations:
            chord = max(2.0, x_le - x_te)
            x_mid = 0.5 * (x_le + x_te)
            ring = []
            for xc, zn in profile:
                ring.append(self.bm.verts.new((x_mid + xc * chord, y, z + zn * ht * 2.0)))
            rings.append(ring)

        flip = stations[-1][2] < stations[0][2]
        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            for p in range(n_prof):
                pn = (p + 1) % n_prof
                verts = (r0[p], r0[pn], r1[pn], r1[p]) if not flip else (r0[pn], r0[p], r1[p], r1[pn])
                try:
                    f = self.bm.faces.new(verts)
                    f.material_index = mat
                    f.smooth = True
                except ValueError:
                    pass
        for end_ring, rev in ((rings[0], not flip), (rings[-1], flip)):
            try:
                f = self.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
                f.material_index = mat
            except ValueError:
                pass

    def fin_plate(
        self, corners_xz: Sequence[Tuple[float, float]], y_center: float, thickness: float,
        mat: int, mirror_y: bool = False,
    ) -> None:
        sides = (1.0, -1.0) if mirror_y else (1.0,)
        for side in sides:
            ht = 0.5 * thickness
            yc = side * y_center
            v_pos = [self.bm.verts.new((x, yc + ht, z)) for x, z in corners_xz]
            v_neg = [self.bm.verts.new((x, yc - ht, z)) for x, z in corners_xz]
            try:
                f1 = self.bm.faces.new(v_pos)
                f1.material_index = mat
                f2 = self.bm.faces.new(list(reversed(v_neg)))
                f2.material_index = mat
            except ValueError:
                pass
            n = len(corners_xz)
            for i in range(n):
                j = (i + 1) % n
                try:
                    f = self.bm.faces.new((v_pos[i], v_neg[i], v_neg[j], v_pos[j]))
                    f.material_index = mat
                except ValueError:
                    pass

    def propeller(
        self, cx: float, cy: float, cz: float, n_blades: int, radius: float,
        chord: float, mat_blade: int, mat_hub: int, axis: str = "X", pitch_deg: float = 20.0,
    ) -> None:
        if axis == "X":
            self.cyl_x(cx - 12.0, cx + 16.0, cy, cz, 12.0, 4.0, 12, mat_hub)
        else:
            self.cyl_z(cx, cy, cz, 10.0, 8.0, 16.0, 12, mat_hub)
        for i in range(n_blades):
            ang = (2.0 * math.pi * i) / n_blades
            res = self.bmesh.ops.create_cube(self.bm, size=1.0)
            if axis == "X":
                rot_a = self.Euler((ang, 0.0, 0.0), "XYZ").to_matrix().to_4x4()
                rot_p = self.Euler((0.0, 0.0, math.radians(pitch_deg)), "XYZ").to_matrix().to_4x4()
                xf = self.Matrix.Translation((cx, cy, cz)) @ rot_a @ self.Matrix.Translation((0.0, 0.0, 0.55 * radius)) @ rot_p @ self.Matrix.Diagonal((3.5, chord, radius * 0.85, 1.0))
            else:
                rot_a = self.Euler((0.0, 0.0, ang), "XYZ").to_matrix().to_4x4()
                rot_p = self.Euler((math.radians(pitch_deg), 0.0, 0.0), "XYZ").to_matrix().to_4x4()
                xf = self.Matrix.Translation((cx, cy, cz)) @ rot_a @ self.Matrix.Translation((0.55 * radius, 0.0, 0.0)) @ rot_p @ self.Matrix.Diagonal((radius * 0.85, chord, 3.5, 1.0))
            self._tag(res["verts"], mat_blade, xf, smooth=True)

    # ---- Architectural Helpers ----
    def arch_bay(
        self, cx: float, cy: float, z0: float, span: float, depth: float,
        pier_w: float, spring_z: float, top_z: float, arch_rise: float,
        mat_wall: int, mat_trim: int, axis: str = "Y", segs: int = 10, pointed: float = 0.12,
    ) -> None:
        half_s = 0.5 * span
        half_d = 0.5 * depth
        arch_r = max(12.0, half_s - pier_w)
        rot_z = 0.0 if axis == "X" else 90.0
        xf = self._xform(cx, cy, 0.0, rz=rot_z)

        pier_h = max(8.0, spring_z - z0)
        for sign in (-1.0, 1.0):
            py_c = sign * (arch_r + 0.5 * pier_w)
            res = self.bmesh.ops.create_cube(self.bm, size=1.0)
            pxf = xf @ self.Matrix.Translation((0.0, py_c, z0 + 0.5 * pier_h)) @ self.Matrix.Diagonal((depth, pier_w, pier_h, 1.0))
            self._tag(res["verts"], mat_wall, pxf, False)
            res_c = self.bmesh.ops.create_cube(self.bm, size=1.0)
            cxf = xf @ self.Matrix.Translation((0.0, py_c, spring_z - 4.0)) @ self.Matrix.Diagonal((depth + 6.0, pier_w + 6.0, 8.0, 1.0))
            self._tag(res_c["verts"], mat_trim, cxf, False)

        in_pts, out_pts = [], []
        for i in range(segs + 1):
            u = i / segs
            th = math.pi * u
            pinch = 1.0 - pointed * math.sin(th) ** 2
            yi = -arch_r * math.cos(th) * pinch
            zi = spring_z + arch_rise * (math.sin(th) ** 0.90)
            in_pts.append((yi, zi))
            if u <= 0.25:
                t = u / 0.25
                yo, zo = -half_s, spring_z + (top_z - spring_z) * t
            elif u <= 0.75:
                t = (u - 0.25) / 0.50
                yo, zo = -half_s + span * t, top_z
            else:
                t = (u - 0.75) / 0.25
                yo, zo = half_s, top_z - (top_z - spring_z) * t
            out_pts.append((yo, zo))

        fi = [self.bm.verts.new(xf @ self.Vector((half_d, y, z))) for y, z in in_pts]
        fo = [self.bm.verts.new(xf @ self.Vector((half_d, y, z))) for y, z in out_pts]
        bi = [self.bm.verts.new(xf @ self.Vector((-half_d, y, z))) for y, z in in_pts]
        bo = [self.bm.verts.new(xf @ self.Vector((-half_d, y, z))) for y, z in out_pts]
        for i in range(segs):
            for qv, mi, sm in (
                ((fi[i], fi[i + 1], fo[i + 1], fo[i]), mat_wall, False),
                ((bo[i], bo[i + 1], bi[i + 1], bi[i]), mat_wall, False),
                ((fi[i + 1], fi[i], bi[i], bi[i + 1]), mat_trim, True),
                ((fo[i], fo[i + 1], bo[i + 1], bo[i]), mat_wall, False),
            ):
                try:
                    f = self.bm.faces.new(qv)
                    f.material_index = mi
                    f.smooth = sm
                except ValueError:
                    pass
        for f_in, f_out, b_in, b_out, flip in (
            (fi[0], fo[0], bi[0], bo[0], False),
            (fi[-1], fo[-1], bi[-1], bo[-1], True),
        ):
            try:
                verts = (f_out, f_in, b_in, b_out) if not flip else (f_in, f_out, b_out, b_in)
                f = self.bm.faces.new(verts)
                f.material_index = mat_trim
            except ValueError:
                pass
        res_k = self.bmesh.ops.create_cube(self.bm, size=1.0)
        kxf = xf @ self.Matrix.Translation((0.0, 0.0, spring_z + arch_rise + 4.0)) @ self.Matrix.Diagonal((depth + 6.0, 14.0, 18.0, 1.0))
        self._tag(res_k["verts"], mat_trim, kxf, False)

    def hipped_roof(
        self, cx: float, cy: float, z_eave: float, z_ridge: float,
        eave_sx: float, eave_sy: float, ridge_len_x: float,
        mat_tile: int, mat_trim: int, rib_pitch: float = 48.0,
    ) -> None:
        hx, hy, hr = 0.5 * eave_sx, 0.5 * eave_sy, 0.5 * ridge_len_x
        thick = 12.0
        vt = [self.bm.verts.new(p) for p in [
            (cx - hx, cy - hy, z_eave + thick), (cx + hx, cy - hy, z_eave + thick),
            (cx + hx, cy + hy, z_eave + thick), (cx - hx, cy + hy, z_eave + thick),
        ]]
        vb = [self.bm.verts.new(p) for p in [
            (cx - hx, cy - hy, z_eave), (cx + hx, cy - hy, z_eave),
            (cx + hx, cy + hy, z_eave), (cx - hx, cy + hy, z_eave),
        ]]
        vrt = [self.bm.verts.new((cx - hr, cy, z_ridge + thick)), self.bm.verts.new((cx + hr, cy, z_ridge + thick))]
        vrb = [self.bm.verts.new((cx - hr, cy, z_ridge)), self.bm.verts.new((cx + hr, cy, z_ridge))]

        for fv in ((vt[0], vt[1], vrt[1], vrt[0]), (vt[2], vt[3], vrt[0], vrt[1]),
                   (vt[3], vt[0], vrt[0]), (vt[1], vt[2], vrt[1])):
            f = self.bm.faces.new(fv); f.material_index = mat_tile
        for fv in ((vb[1], vb[0], vrb[0], vrb[1]), (vb[3], vb[2], vrb[1], vrb[0]),
                   (vb[0], vb[3], vrb[0]), (vb[2], vb[1], vrb[1])):
            f = self.bm.faces.new(fv); f.material_index = mat_trim
        for i in range(4):
            inext = (i + 1) % 4
            f = self.bm.faces.new((vb[i], vb[inext], vt[inext], vt[i])); f.material_index = mat_trim

        self.cyl_x(cx - hr - 4.0, cx + hr + 4.0, cy, z_ridge + thick + 3.0, 6.5, 6.5, 8, mat_tile)
        n_ribs = max(4, int((2.0 * hr) / rib_pitch))
        for i in range(n_ribs + 1):
            rx_pos = cx - hr + (2.0 * hr) * (i / n_ribs)
            for side in (-1.0, 1.0):
                self.strut((rx_pos, cy + side * (hy - 4.0), z_eave + thick + 2.5),
                           (rx_pos, cy + side * 6.0, z_ridge + thick + 1.5), 3.6, 3.6, 5, mat_tile)

    def pitched_gable_roof(
        self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
        overhang: float, mat_roof: int, mat_gable: int, mat_eave: int,
    ) -> None:
        hx = 0.5 * w + overhang
        hy = 0.5 * d + overhang
        slope = math.hypot(hy, ridge_h)
        ang = math.degrees(math.atan2(ridge_h, hy))
        self.box(cx, cy - hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 14.0, mat_roof, rx=ang)
        self.box(cx, cy + hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope, 14.0, mat_roof, rx=-ang)
        self.box(cx, cy, z_base + ridge_h + 3.0, hx * 2.0 + 8.0, 20.0, 14.0, mat_eave)
        for gx in (cx - w * 0.5 + 8.0, cx + w * 0.5 - 8.0):
            pts = [(gx - 8, -d * 0.5, z_base), (gx - 8, d * 0.5, z_base), (gx - 8, 0.0, z_base + ridge_h),
                   (gx + 8, -d * 0.5, z_base), (gx + 8, d * 0.5, z_base), (gx + 8, 0.0, z_base + ridge_h)]
            vs = [self.bm.verts.new((p[0], cy + p[1], p[2])) for p in pts]
            for idxs in ((0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (1, 2, 5, 4), (2, 0, 3, 5)):
                f = self.bm.faces.new([vs[i] for i in idxs]); f.material_index = mat_gable

    def parapet_wall(
        self, cx: float, cy: float, z_top: float, w: float, d: float, h: float,
        mat: int, cap_mat: int, thick: float = 26.0,
    ) -> None:
        self.box(cx, cy - d * 0.5 + thick * 0.5, z_top + h * 0.5, w, thick, h, mat)
        self.box(cx, cy + d * 0.5 - thick * 0.5, z_top + h * 0.5, w, thick, h, mat)
        self.box(cx - w * 0.5 + thick * 0.5, cy, z_top + h * 0.5, thick, d - 2 * thick, h, mat)
        self.box(cx + w * 0.5 - thick * 0.5, cy, z_top + h * 0.5, thick, d - 2 * thick, h, mat)
        self.box(cx, cy - d * 0.5 + thick * 0.5, z_top + h + 5.0, w + 10.0, thick + 8.0, 10.0, cap_mat)
        self.box(cx, cy + d * 0.5 - thick * 0.5, z_top + h + 5.0, w + 10.0, thick + 8.0, 10.0, cap_mat)
        self.box(cx - w * 0.5 + thick * 0.5, cy, z_top + h + 5.0, thick + 8.0, d - 2 * thick, 10.0, cap_mat)
        self.box(cx + w * 0.5 - thick * 0.5, cy, z_top + h + 5.0, thick + 8.0, d - 2 * thick, 10.0, cap_mat)

    def window_row(
        self, cx: float, cy: float, z_center: float, count: int, spacing: float,
        win_w: float, win_h: float, facing: str,
        mat_frame: int, mat_glass: int, mat_sill: int,
        shutters: bool = False, mat_shutter: int = 0,
    ) -> None:
        for i in range(count):
            off = (i - 0.5 * (count - 1)) * spacing
            if facing in ("X+", "X-"):
                sgn = 1.0 if facing == "X+" else -1.0
                wx, wy = cx, cy + off
                self.box(wx + sgn * 4.0, wy, z_center, 14.0, win_w + 16.0, win_h + 16.0, mat_frame)
                self.box(wx + sgn * 9.0, wy, z_center, 6.0, win_w, win_h, mat_glass)
                self.box(wx + sgn * 11.0, wy, z_center - win_h * 0.5 - 8.0, 20.0, win_w + 22.0, 12.0, mat_sill)
                self.box(wx + sgn * 9.0, wy, z_center + win_h * 0.5 + 8.0, 18.0, win_w + 20.0, 12.0, mat_sill)
                if shutters:
                    sw = win_w * 0.38
                    self.box(wx + sgn * 10.0, wy - win_w * 0.5 - sw * 0.5 - 9.0, z_center, 8.0, sw, win_h + 6.0, mat_shutter)
                    self.box(wx + sgn * 10.0, wy + win_w * 0.5 + sw * 0.5 + 9.0, z_center, 8.0, sw, win_h + 6.0, mat_shutter)
            else:
                sgn = 1.0 if facing == "Y+" else -1.0
                wx, wy = cx + off, cy
                self.box(wx, wy + sgn * 4.0, z_center, win_w + 16.0, 14.0, win_h + 16.0, mat_frame)
                self.box(wx, wy + sgn * 9.0, z_center, win_w, 6.0, win_h, mat_glass)
                self.box(wx, wy + sgn * 11.0, z_center - win_h * 0.5 - 8.0, win_w + 22.0, 20.0, 12.0, mat_sill)
                self.box(wx, wy + sgn * 9.0, z_center + win_h * 0.5 + 8.0, win_w + 20.0, 18.0, 12.0, mat_sill)
                if shutters:
                    sw = win_w * 0.38
                    self.box(wx - win_w * 0.5 - sw * 0.5 - 9.0, wy + sgn * 10.0, z_center, sw, 8.0, win_h + 6.0, mat_shutter)
                    self.box(wx + win_w * 0.5 + sw * 0.5 + 9.0, wy + sgn * 10.0, z_center, sw, 8.0, win_h + 6.0, mat_shutter)

    def balcony(
        self, cx: float, cy: float, z_floor: float, w: float, depth: float, facing: str,
        mat_slab: int, mat_rail: int, rail_h: float = 92.0,
    ) -> None:
        if facing in ("Y-", "Y+"):
            sgn = -1.0 if facing == "Y-" else 1.0
            self.box(cx, cy + sgn * 0.5 * depth, z_floor, w, depth, 16.0, mat_slab)
            fy = cy + sgn * (depth - 6.0)
            self.box(cx, fy, z_floor + rail_h, w, 8.0, 8.0, mat_rail)
            self.box(cx - 0.5 * w + 4.0, cy + sgn * 0.5 * depth, z_floor + rail_h, 8.0, depth, 8.0, mat_rail)
            self.box(cx + 0.5 * w - 4.0, cy + sgn * 0.5 * depth, z_floor + rail_h, 8.0, depth, 8.0, mat_rail)
            n_bars = max(4, int(w / 24.0))
            for i in range(n_bars + 1):
                bx = cx - 0.5 * w + 6.0 + (w - 12.0) * (i / n_bars)
                self.box(bx, fy, z_floor + 0.5 * rail_h, 4.0, 4.0, rail_h, mat_rail)
        else:
            sgn = -1.0 if facing == "X-" else 1.0
            self.box(cx + sgn * 0.5 * depth, cy, z_floor, depth, w, 16.0, mat_slab)
            fx = cx + sgn * (depth - 6.0)
            self.box(fx, cy, z_floor + rail_h, 8.0, w, 8.0, mat_rail)
            n_bars = max(4, int(w / 24.0))
            for i in range(n_bars + 1):
                by = cy - 0.5 * w + 6.0 + (w - 12.0) * (i / n_bars)
                self.box(fx, by, z_floor + 0.5 * rail_h, 4.0, 4.0, rail_h, mat_rail)

    def ac_unit(self, cx: float, cy: float, cz: float, facing: str, mat_box: int, mat_fan: int) -> None:
        if facing in ("X+", "X-"):
            sgn = 1.0 if facing == "X+" else -1.0
            self.box(cx + sgn * 18.0, cy, cz, 36.0, 68.0, 48.0, mat_box)
            self.cyl_z(cx + sgn * 37.0, cy - 12.0, cz, 16.0, 16.0, 6.0, 12, mat_fan, ry=90.0)
        else:
            sgn = 1.0 if facing == "Y+" else -1.0
            self.box(cx, cy + sgn * 18.0, cz, 68.0, 36.0, 48.0, mat_box)
            self.cyl_z(cx - 12.0, cy + sgn * 37.0, cz, 16.0, 16.0, 6.0, 12, mat_fan, rx=90.0)

    def water_tank(self, cx: float, cy: float, z_base: float, mat_tank: int, mat_frame: int) -> None:
        for dx in (-35.0, 35.0):
            for dy in (-35.0, 35.0):
                self.box(cx + dx, cy + dy, z_base + 22.0, 8.0, 8.0, 44.0, mat_frame)
        self.box(cx, cy, z_base + 46.0, 86.0, 86.0, 8.0, mat_frame)
        self.cyl_z(cx, cy, z_base + 115.0, 52.0, 52.0, 130.0, 16, mat_tank)
        self.cyl_z(cx, cy, z_base + 185.0, 52.0, 22.0, 14.0, 16, mat_tank)
        self.cyl_z(cx, cy, z_base + 196.0, 22.0, 22.0, 10.0, 12, mat_frame)

    def solar_panel(self, cx: float, cy: float, z_base: float, mat_panel: int, mat_frame: int, rz: float = 0.0) -> None:
        self.box(cx, cy - 35.0, z_base + 20.0, 135.0, 8.0, 40.0, mat_frame, rz=rz)
        self.box(cx, cy + 35.0, z_base + 42.0, 135.0, 8.0, 84.0, mat_frame, rz=rz)
        self.box(cx, cy, z_base + 62.0, 150.0, 96.0, 7.0, mat_frame, rx=28.0, rz=rz)
        self.box(cx, cy, z_base + 64.5, 140.0, 86.0, 4.0, mat_panel, rx=28.0, rz=rz)

    def railing_seg(self, p0: Tuple[float, float, float], p1: Tuple[float, float, float], h: float, mat: int) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        seg_len = (v1 - v0).length
        n_posts = max(2, int(seg_len / 95.0) + 1)
        for i in range(n_posts):
            pt = v0.lerp(v1, i / (n_posts - 1))
            self.cyl_z(pt.x, pt.y, pt.z + 0.5 * h, 2.8, 2.8, h, 6, mat)
        self.strut((p0[0], p0[1], p0[2] + h), (p1[0], p1[1], p1[2] + h), 3.2, 3.2, 6, mat)
        self.strut((p0[0], p0[1], p0[2] + 0.5 * h), (p1[0], p1[1], p1[2] + 0.5 * h), 2.2, 2.2, 6, mat)

    def finalize(
        self, bpy, name: str, mats: Sequence, tile_cm: float = 140.0,
        center_xy: bool = True, ground_z: bool = True,
        custom_uv_fn: Optional[Callable] = None,
    ):
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        if center_xy or ground_z:
            xs = [v.co.x for v in self.bm.verts]
            ys = [v.co.y for v in self.bm.verts]
            zs = [v.co.z for v in self.bm.verts]
            dx = 0.5 * (min(xs) + max(xs)) if center_xy else 0.0
            dy = 0.5 * (min(ys) + max(ys)) if center_xy else 0.0
            dz = min(zs) if ground_z else 0.0
            for v in self.bm.verts:
                v.co.x -= dx
                v.co.y -= dy
                v.co.z -= dz

        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        if custom_uv_fn is not None:
            custom_uv_fn(self.bm)
        else:
            apply_metric_box_uvs(self.bm, tile_cm=tile_cm)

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
        return obj


# ==============================================================================
# Shared Material Palettes (M_WW3_RealismPBR compatible)
# ==============================================================================
ARCH_LEVANT_MATS: Sequence[MatDef] = [
    ("Mat_Arch_LimestoneWarm",  (0.74, 0.68, 0.56, 1.0), 0.00, 0.84, 0.34, (0.0, 0.0, 0.0), 0.0),  # 0
    ("Mat_Arch_LimestoneLight", (0.83, 0.80, 0.72, 1.0), 0.00, 0.78, 0.36, (0.0, 0.0, 0.0), 0.0),  # 1
    ("Mat_Arch_LimestoneDark",  (0.48, 0.44, 0.38, 1.0), 0.00, 0.88, 0.30, (0.0, 0.0, 0.0), 0.0),  # 2
    ("Mat_Arch_PlasterCream",   (0.78, 0.73, 0.64, 1.0), 0.00, 0.86, 0.28, (0.0, 0.0, 0.0), 0.0),  # 3
    ("Mat_Arch_Terracotta",     (0.58, 0.21, 0.12, 1.0), 0.00, 0.72, 0.38, (0.0, 0.0, 0.0), 0.0),  # 4
    ("Mat_Arch_Concrete",       (0.40, 0.41, 0.42, 1.0), 0.00, 0.86, 0.32, (0.0, 0.0, 0.0), 0.0),  # 5
    ("Mat_Arch_IronDark",       (0.14, 0.15, 0.16, 1.0), 0.82, 0.46, 0.55, (0.0, 0.0, 0.0), 0.0),  # 6
    ("Mat_Arch_Wood",           (0.26, 0.16, 0.09, 1.0), 0.00, 0.74, 0.34, (0.0, 0.0, 0.0), 0.0),  # 7
    ("Mat_Arch_GlassDark",      (0.07, 0.11, 0.15, 1.0), 0.22, 0.14, 0.85, (0.0, 0.0, 0.0), 0.0),  # 8
    ("Mat_Arch_AwningRed",      (0.58, 0.13, 0.11, 1.0), 0.00, 0.82, 0.26, (0.0, 0.0, 0.0), 0.0),  # 9
    ("Mat_Arch_AwningGreen",    (0.13, 0.36, 0.19, 1.0), 0.00, 0.82, 0.26, (0.0, 0.0, 0.0), 0.0),  # 10
    ("Mat_Arch_PlasticWhite",   (0.88, 0.89, 0.90, 1.0), 0.00, 0.38, 0.52, (0.0, 0.0, 0.0), 0.0),  # 11
    ("Mat_Arch_SolarBlue",      (0.07, 0.12, 0.26, 1.0), 0.35, 0.18, 0.80, (0.0, 0.0, 0.0), 0.0),  # 12
    ("Mat_Arch_LanternGlow",    (0.95, 0.72, 0.35, 1.0), 0.00, 0.25, 0.50, (0.95, 0.65, 0.25), 1.8), # 13
]

ARCH_GLOBAL_MATS: Sequence[MatDef] = [
    ("Mat_Arch_BrickRed",       (0.46, 0.19, 0.14, 1.0), 0.00, 0.86, 0.30, (0.0, 0.0, 0.0), 0.0),  # 0
    ("Mat_Arch_PlasterEuro",    (0.75, 0.71, 0.65, 1.0), 0.00, 0.85, 0.28, (0.0, 0.0, 0.0), 0.0),  # 1
    ("Mat_Arch_SlateRoof",      (0.18, 0.20, 0.24, 1.0), 0.04, 0.68, 0.40, (0.0, 0.0, 0.0), 0.0),  # 2
    ("Mat_Arch_Terracotta",     (0.56, 0.22, 0.13, 1.0), 0.00, 0.72, 0.38, (0.0, 0.0, 0.0), 0.0),  # 3
    ("Mat_Arch_ConcretePanel",  (0.50, 0.51, 0.49, 1.0), 0.00, 0.88, 0.30, (0.0, 0.0, 0.0), 0.0),  # 4
    ("Mat_Arch_PanelSeam",      (0.24, 0.25, 0.24, 1.0), 0.00, 0.90, 0.25, (0.0, 0.0, 0.0), 0.0),  # 5
    ("Mat_Arch_IronDark",       (0.15, 0.16, 0.17, 1.0), 0.82, 0.46, 0.55, (0.0, 0.0, 0.0), 0.0),  # 6
    ("Mat_Arch_Wood",           (0.28, 0.18, 0.10, 1.0), 0.00, 0.76, 0.32, (0.0, 0.0, 0.0), 0.0),  # 7
    ("Mat_Arch_GlassDark",      (0.07, 0.11, 0.15, 1.0), 0.24, 0.14, 0.84, (0.0, 0.0, 0.0), 0.0),  # 8
    ("Mat_Arch_HedgeGreen",     (0.14, 0.29, 0.12, 1.0), 0.00, 0.88, 0.22, (0.0, 0.0, 0.0), 0.0),  # 9
    ("Mat_Arch_EastAsiaTile",   (0.68, 0.66, 0.62, 1.0), 0.02, 0.52, 0.48, (0.0, 0.0, 0.0), 0.0),  # 10
    ("Mat_Arch_SignNeonCyan",   (0.08, 0.55, 0.72, 1.0), 0.05, 0.30, 0.55, (0.10, 0.62, 0.80), 0.85), # 11
    ("Mat_Arch_SignNeonRed",    (0.72, 0.14, 0.12, 1.0), 0.05, 0.30, 0.55, (0.82, 0.16, 0.12), 0.85), # 12
    ("Mat_Arch_CorrugatedTin",  (0.36, 0.38, 0.40, 1.0), 0.72, 0.52, 0.50, (0.0, 0.0, 0.0), 0.0),  # 13
    ("Mat_Arch_StoneTrim",      (0.62, 0.60, 0.55, 1.0), 0.00, 0.82, 0.34, (0.0, 0.0, 0.0), 0.0),  # 14
]

PROP_MATS: Sequence[MatDef] = [
    ("Mat_Prop_GraniteCurb",    (0.46, 0.47, 0.49, 1.0), 0.00, 0.78, 0.36, (0.0, 0.0, 0.0), 0.0),  # 0
    ("Mat_Prop_PaverStone",     (0.64, 0.60, 0.53, 1.0), 0.00, 0.84, 0.32, (0.0, 0.0, 0.0), 0.0),  # 1
    ("Mat_Prop_Limestone",      (0.76, 0.71, 0.61, 1.0), 0.00, 0.82, 0.34, (0.0, 0.0, 0.0), 0.0),  # 2
    ("Mat_Prop_Concrete",       (0.42, 0.43, 0.44, 1.0), 0.00, 0.86, 0.30, (0.0, 0.0, 0.0), 0.0),  # 3
    ("Mat_Prop_Wood",           (0.31, 0.19, 0.10, 1.0), 0.00, 0.72, 0.36, (0.0, 0.0, 0.0), 0.0),  # 4
    ("Mat_Prop_IronDark",       (0.14, 0.15, 0.16, 1.0), 0.84, 0.44, 0.55, (0.0, 0.0, 0.0), 0.0),  # 5
    ("Mat_Prop_ClothRed",       (0.62, 0.14, 0.12, 1.0), 0.00, 0.84, 0.24, (0.0, 0.0, 0.0), 0.0),  # 6
    ("Mat_Prop_ClothCream",     (0.86, 0.82, 0.72, 1.0), 0.00, 0.84, 0.24, (0.0, 0.0, 0.0), 0.0),  # 7
    ("Mat_Prop_WaterBasin",     (0.10, 0.36, 0.44, 1.0), 0.12, 0.10, 0.88, (0.0, 0.0, 0.0), 0.0),  # 8
    ("Mat_Prop_Foliage",        (0.16, 0.34, 0.13, 1.0), 0.00, 0.84, 0.22, (0.0, 0.0, 0.0), 0.0),  # 9
    ("Mat_Prop_ProduceOrange",  (0.84, 0.42, 0.08, 1.0), 0.00, 0.58, 0.38, (0.0, 0.0, 0.0), 0.0),  # 10
    ("Mat_Prop_ProduceGreen",   (0.24, 0.48, 0.14, 1.0), 0.00, 0.58, 0.38, (0.0, 0.0, 0.0), 0.0),  # 11
    ("Mat_Prop_ProduceRed",     (0.68, 0.12, 0.10, 1.0), 0.00, 0.54, 0.40, (0.0, 0.0, 0.0), 0.0),  # 12
    ("Mat_Prop_Soil",           (0.20, 0.15, 0.10, 1.0), 0.00, 0.94, 0.18, (0.0, 0.0, 0.0), 0.0),  # 13
]

UNIT_MATS: Sequence[MatDef] = [
    ("Mat_Unit_HeliOlive",      (0.17, 0.20, 0.15, 1.0), 0.18, 0.56, 0.46, (0.0, 0.0, 0.0), 0.0),  # 0
    ("Mat_Unit_GunshipGrey",    (0.30, 0.32, 0.35, 1.0), 0.24, 0.48, 0.50, (0.0, 0.0, 0.0), 0.0),  # 1
    ("Mat_Unit_DarkMetal",      (0.11, 0.12, 0.13, 1.0), 0.86, 0.38, 0.58, (0.0, 0.0, 0.0), 0.0),  # 2
    ("Mat_Unit_Gunmetal",       (0.22, 0.23, 0.25, 1.0), 0.90, 0.32, 0.64, (0.0, 0.0, 0.0), 0.0),  # 3
    ("Mat_Unit_GlassCanopy",    (0.06, 0.09, 0.13, 1.0), 0.18, 0.10, 0.88, (0.0, 0.0, 0.0), 0.0),  # 4
    ("Mat_Unit_TireRubber",     (0.05, 0.052, 0.055, 1.0), 0.00, 0.86, 0.30, (0.0, 0.0, 0.0), 0.0), # 5
    ("Mat_Unit_ShahedGrey",     (0.58, 0.59, 0.56, 1.0), 0.08, 0.50, 0.46, (0.0, 0.0, 0.0), 0.0),  # 6
    ("Mat_Unit_WarningStripe",  (0.78, 0.56, 0.08, 1.0), 0.08, 0.46, 0.45, (0.0, 0.0, 0.0), 0.0),  # 7
    ("Mat_Unit_Headlight",      (0.78, 0.72, 0.56, 1.0), 0.00, 0.18, 0.75, (0.90, 0.80, 0.55), 1.2), # 8
]

MISSILE_WEAPON_MATS: Sequence[MatDef] = [
    ("Mat_Ord_OliveBody",       (0.20, 0.24, 0.16, 1.0), 0.22, 0.46, 0.48, (0.0, 0.0, 0.0), 0.0),  # 0
    ("Mat_Ord_WhiteBody",       (0.78, 0.79, 0.80, 1.0), 0.18, 0.38, 0.52, (0.0, 0.0, 0.0), 0.0),  # 1
    ("Mat_Ord_BronzeBody",      (0.28, 0.20, 0.10, 1.0), 0.78, 0.34, 0.62, (0.0, 0.0, 0.0), 0.0),  # 2
    ("Mat_Ord_DarkMetal",       (0.11, 0.12, 0.13, 1.0), 0.88, 0.34, 0.64, (0.0, 0.0, 0.0), 0.0),  # 3
    ("Mat_Ord_BandRed",         (0.68, 0.10, 0.08, 1.0), 0.10, 0.42, 0.45, (0.0, 0.0, 0.0), 0.0),  # 4
    ("Mat_Ord_BandYellow",      (0.76, 0.58, 0.08, 1.0), 0.10, 0.42, 0.45, (0.0, 0.0, 0.0), 0.0),  # 5
    ("Mat_Ord_SeekerDark",      (0.05, 0.06, 0.08, 1.0), 0.35, 0.14, 0.86, (0.0, 0.0, 0.0), 0.0),  # 6
    ("Mat_Ord_WoodStock",       (0.32, 0.18, 0.09, 1.0), 0.00, 0.66, 0.38, (0.0, 0.0, 0.0), 0.0),  # 7
    ("Mat_Ord_Polymer",         (0.10, 0.105, 0.11, 1.0), 0.05, 0.62, 0.36, (0.0, 0.0, 0.0), 0.0), # 8
]

FLAG_MATS: Sequence[MatDef] = [
    ("Mat_Flag_Cloth",          (0.92, 0.92, 0.92, 1.0), 0.00, 0.82, 0.25, (0.0, 0.0, 0.0), 0.0),  # 0
]


# ==============================================================================
# A. REGIONAL MULTI-TIER SETTLEMENT ARCHITECTURE & STREET LIFE (1 - 13)
# ==============================================================================
def build_arch_nabatieh_midrise(bpy, bmesh, Euler, Matrix, Vector):
    """1. SM_WW3_Arch_NabatiehMidrise (12m x 10m x 16.5m 5-story Levantine limestone apt/shop)."""
    mats, meta = _create_materials(bpy, ARCH_LEVANT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d = 1200.0, 1000.0
    gf_h = 340.0
    uf_h = 280.0
    z_roof = gf_h + 4.0 * uf_h  # 1460 cm

    # Ground plinth & main 5-story limestone massing
    m.box(0.0, 0.0, 15.0, w + 24.0, d + 24.0, 30.0, 2)
    m.box(0.0, 0.0, 0.5 * gf_h, w, d, gf_h, 1)
    m.box(0.0, 0.0, gf_h + 2.0 * uf_h, w - 12.0, d - 12.0, 4.0 * uf_h, 0)

    # Dressed corner pilasters & horizontal stone floor stringcourses
    for qx in (-w * 0.5 + 14.0, w * 0.5 - 14.0):
        for qy in (-d * 0.5 + 14.0, d * 0.5 - 14.0):
            m.box(qx, qy, 0.5 * z_roof, 44.0, 44.0, z_roof, 1)
    for s in range(1, 6):
        zf = gf_h + (s - 1) * uf_h
        m.box(0.0, 0.0, zf, w + 16.0, d + 16.0, 20.0, 1)

    # Ground-floor recessed shopfronts on -Y and +Y with rolled shutters & colored awnings
    for side_y in (-1.0, 1.0):
        wy = side_y * (0.5 * d)
        for idx, bx in enumerate((-360.0, 0.0, 360.0)):
            # Recessed dark shop window + stone jamb piers
            m.box(bx, wy + side_y * 2.0, 145.0, 240.0, 16.0, 230.0, 8)
            for px in (-132.0, 132.0):
                m.box(bx + px, wy + side_y * 8.0, 155.0, 28.0, 22.0, 280.0, 1)
            # Rolled metal security shutter box & partially lowered shutter slats
            m.cyl_x(bx - 122.0, bx + 122.0, wy + side_y * 12.0, 268.0, 14.0, 14.0, 10, 6)
            m.box(bx, wy + side_y * 7.0, 232.0, 238.0, 8.0, 56.0, 6)
            # Sloped striped shop awning
            m.box(bx, wy + side_y * 58.0, 248.0, 260.0, 108.0, 10.0, 9 if idx % 2 == 0 else 10, rx=side_y * 24.0)
            m.box(bx, wy + side_y * 106.0, 220.0, 260.0, 8.0, 18.0, 10 if idx % 2 == 0 else 9)

    # Upper 4 stories: recessed windows + shaded recessed balconies with iron railings & AC units
    for s in range(4):
        zc = gf_h + (s + 0.5) * uf_h
        zf = gf_h + s * uf_h + 8.0
        for side_y, fn in ((-1.0, "Y-"), (1.0, "Y+")):
            wy = side_y * (0.5 * d - 6.0)
            m.window_row(0.0, wy, zc, 4, 250.0, 118.0, 145.0, fn, 6, 8, 1, shutters=True, mat_shutter=7)
            for bx in (-365.0, 365.0):
                m.balcony(bx, side_y * (0.5 * d - 6.0), zf, 250.0, 92.0, fn, 1, 6, rail_h=88.0)
                m.ac_unit(bx + 75.0, side_y * (0.5 * d - 10.0), zf + 165.0, fn, 11, 6)
        m.window_row(-0.5 * w + 6.0, 0.0, zc, 3, 250.0, 110.0, 140.0, "X-", 6, 8, 1)
        m.window_row( 0.5 * w - 6.0, 0.0, zc, 3, 250.0, 110.0, 140.0, "X+", 6, 8, 1)

    # Rooftop parapet, stairwell penthouse, 3 white water tanks, solar panels & AC units (to 16.5m!)
    m.parapet_wall(0.0, 0.0, z_roof, w, d, 74.0, 0, 1)
    m.box(-280.0, 160.0, z_roof + 95.0, 260.0, 230.0, 190.0, 0)
    m.box(-280.0, 160.0, z_roof + 190.0, 280.0, 250.0, 16.0, 5)
    m.box(-148.0, 160.0, z_roof + 95.0, 10.0, 92.0, 178.0, 6)
    for tx, ty in ((220.0, 210.0), (350.0, 210.0), (285.0, 60.0)):
        m.water_tank(tx, ty, z_roof, 11, 6)
    m.solar_panel(190.0, -210.0, z_roof, 12, 6)
    m.solar_panel(380.0, -210.0, z_roof, 12, 6)
    m.ac_unit(-40.0, -220.0, z_roof + 26.0, "Y-", 11, 6)
    m.ac_unit(-40.0,  220.0, z_roof + 26.0, "Y+", 11, 6)

    return m.finalize(bpy, "SM_WW3_Arch_NabatiehMidrise", mats, tile_cm=160.0), meta


def build_arch_nabatieh_souq(bpy, bmesh, Euler, Matrix, Vector):
    """2. SM_WW3_Arch_NabatiehSouq (14m x 9m x 7.5m 2-story Middle Eastern arched souq)."""
    mats, meta = _create_materials(bpy, ARCH_LEVANT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d = 1400.0, 900.0
    # Stepped limestone sidewalk plinth
    m.box(0.0, 0.0, 12.0, w, d, 24.0, 2)
    # Recessed ground shop core behind arcade (Y = -220..+430)
    m.box(0.0, 105.0, 195.0, w - 30.0, 640.0, 345.0, 0)

    # 5 stone arches along front -Y arcade (Y = -395)
    bay_w = (w - 40.0) / 5.0  # 272 cm
    for i in range(5):
        ax = -0.5 * (w - 40.0) + (i + 0.5) * bay_w
        m.arch_bay(ax, -395.0, 24.0, bay_w, 56.0, 28.0, 215.0, 368.0, 98.0, 0, 1, axis="Y")
        # Shopfront interior bay & wood door
        m.box(ax, -216.0, 150.0, 180.0, 16.0, 220.0, 8)
        m.box(ax - 55.0, -214.0, 130.0, 82.0, 18.0, 210.0, 7)
        # Striped awning between/over arches + projecting signboard + hanging souq lantern
        m.box(ax, -462.0, 265.0, 210.0, 92.0, 10.0, 9 if i % 2 == 0 else 10, rx=-22.0)
        m.box(ax + 110.0, -455.0, 295.0, 8.0, 70.0, 42.0, 7)
        m.strut((ax, -395.0, 310.0), (ax, -395.0, 255.0), 1.8, 1.8, 6, 6)
        m.cyl_z(ax, -395.0, 244.0, 10.0, 7.0, 24.0, 8, 13)
        m.cyl_z(ax, -395.0, 258.0, 14.0, 4.0, 8.0, 8, 6)

    # Side end arches closing arcade ends (-X, +X)
    for sx in (-1.0, 1.0):
        m.arch_bay(sx * (0.5 * w - 35.0), -308.0, 24.0, 175.0, 46.0, 24.0, 215.0, 368.0, 90.0, 0, 1, axis="X")

    # 2nd floor residential limestone block (Z = 368..680) + cornice + stepped parapet (to 750 cm!)
    m.box(0.0, 0.0, 376.0, w + 18.0, d - 10.0, 20.0, 1)
    m.box(0.0, 10.0, 526.0, w - 20.0, d - 50.0, 285.0, 0)
    m.window_row(0.0, -0.5 * d + 40.0, 535.0, 5, 255.0, 108.0, 135.0, "Y-", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(0.0,  0.5 * d - 20.0, 535.0, 5, 255.0, 108.0, 135.0, "Y+", 6, 8, 1)
    m.window_row(-0.5 * w + 15.0, 10.0, 535.0, 2, 260.0, 100.0, 130.0, "X-", 6, 8, 1)
    m.window_row( 0.5 * w - 15.0, 10.0, 535.0, 2, 260.0, 100.0, 130.0, "X+", 6, 8, 1)
    # Small Juliet balconies on 2nd floor front
    for bx in (-255.0, 255.0):
        m.balcony(bx, -0.5 * d + 35.0, 405.0, 165.0, 62.0, "Y-", 1, 6, rail_h=82.0)

    m.parapet_wall(0.0, 10.0, 668.0, w - 20.0, d - 50.0, 72.0, 0, 1)
    # Ornamental corner merlons hitting 7.5m
    for mx in (-660.0, 0.0, 660.0):
        m.box(mx, -415.0, 745.0, 56.0, 32.0, 20.0, 1)

    return m.finalize(bpy, "SM_WW3_Arch_NabatiehSouq", mats, tile_cm=150.0), meta


def build_arch_levant_suburb_home(bpy, bmesh, Euler, Matrix, Vector):
    """3. SM_WW3_Arch_LevantSuburbHome (10.5m x 9m x 7.5m Lebanese villa + yard wall & gate)."""
    mats, meta = _create_materials(bpy, ARCH_LEVANT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Perimeter stone yard wall (10.5m x 9m) + iron driveway gate on -Y front
    pw, pd = 1050.0, 900.0
    wh = 125.0
    m.box(0.0, 0.5 * pd - 16.0, 0.5 * wh, pw, 32.0, wh, 0)
    m.box(-0.5 * pw + 16.0, 0.0, 0.5 * wh, 32.0, pd, wh, 0)
    m.box( 0.5 * pw - 16.0, 0.0, 0.5 * wh, 32.0, pd, wh, 0)
    # Front wall segments leaving 280cm driveway opening on right
    m.box(-265.0, -0.5 * pd + 16.0, 0.5 * wh, 520.0, 32.0, wh, 0)
    m.box( 425.0, -0.5 * pd + 16.0, 0.5 * wh, 200.0, 32.0, wh, 0)
    # Stone gate pillars + wrought-iron gate
    for gx in (10.0, 310.0):
        m.box(gx, -0.5 * pd + 16.0, 82.0, 44.0, 44.0, 164.0, 1)
        m.box(gx, -0.5 * pd + 16.0, 168.0, 52.0, 52.0, 12.0, 1)
    m.box(160.0, -0.5 * pd + 16.0, 108.0, 260.0, 8.0, 10.0, 6)
    m.box(160.0, -0.5 * pd + 16.0, 34.0, 260.0, 8.0, 10.0, 6)
    for ix in range(36, 286, 25):
        m.box(float(ix), -0.5 * pd + 16.0, 72.0, 5.0, 5.0, 120.0, 6)

    # Raised villa plinth & entry stairs
    vw, vd = 700.0, 580.0
    m.box(-40.0, 40.0, 24.0, vw + 30.0, vd + 30.0, 48.0, 2)
    for s in range(3):
        m.box(-40.0, -260.0 - s * 28.0, 38.0 - s * 14.0, 190.0, 32.0, 16.0, 1)

    # 2-story limestone house body (Z = 48..578)
    m.box(-40.0, 40.0, 313.0, vw, vd, 530.0, 0)
    m.box(-40.0, 40.0, 315.0, vw + 16.0, vd + 16.0, 18.0, 1)
    m.box(-40.0, 40.0, 578.0, vw + 22.0, vd + 22.0, 20.0, 1)

    # Arched 2nd-floor balcony porch / loggia on -Y facade
    m.box(-40.0, -285.0, 305.0, 360.0, 110.0, 18.0, 1)
    for px in (-185.0, 105.0):
        m.cyl_z(px, -320.0, 178.0, 16.0, 14.0, 256.0, 10, 1)
    m.arch_bay(-40.0, -320.0, 314.0, 350.0, 32.0, 26.0, 480.0, 578.0, 78.0, 0, 1, axis="Y")
    m.balcony(-40.0, -248.0, 314.0, 350.0, 88.0, "Y-", 1, 6, rail_h=86.0)

    # Front wood doorway + recessed shuttered windows
    m.box(-40.0, -252.0, 154.0, 110.0, 16.0, 210.0, 7)
    m.window_row(-255.0, -250.0, 185.0, 1, 0.0, 92.0, 125.0, "Y-", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row( 175.0, -250.0, 185.0, 1, 0.0, 92.0, 125.0, "Y-", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(-40.0,  330.0, 185.0, 3, 210.0, 92.0, 120.0, "Y+", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(-40.0,  330.0, 445.0, 3, 210.0, 92.0, 120.0, "Y+", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(-390.0,  40.0, 445.0, 2, 230.0, 92.0, 120.0, "X-", 6, 8, 1, shutters=True, mat_shutter=7)
    m.window_row( 310.0,  40.0, 445.0, 2, 230.0, 92.0, 120.0, "X+", 6, 8, 1, shutters=True, mat_shutter=7)

    # Pitched hipped terracotta tile roof (Z = 588..750 cm -> 7.5m!)
    m.hipped_roof(-40.0, 40.0, 588.0, 738.0, vw + 80.0, vd + 100.0, 340.0, 4, 1, rib_pitch=46.0)

    return m.finalize(bpy, "SM_WW3_Arch_LevantSuburbHome", mats, tile_cm=140.0), meta


def build_arch_levant_hamlet_cottage(bpy, bmesh, Euler, Matrix, Vector):
    """4. SM_WW3_Arch_LevantHamletCottage (7.5m x 6.5m x 4.2m 1-story rural Levantine stone cottage)."""
    mats, meta = _create_materials(bpy, ARCH_LEVANT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Low stone terrace plinth & courtyard enclosure (7.5m x 6.5m)
    m.box(0.0, 0.0, 18.0, 750.0, 650.0, 36.0, 2)
    # Stone courtyard walls along front/sides + arched courtyard gateway on -Y
    m.box(-355.0, -40.0, 75.0, 40.0, 560.0, 110.0, 2)
    m.box( 355.0, -40.0, 75.0, 40.0, 560.0, 110.0, 2)
    m.box(-200.0, -305.0, 75.0, 310.0, 40.0, 110.0, 2)
    m.box( 235.0, -305.0, 75.0, 240.0, 40.0, 110.0, 2)
    m.arch_bay(35.0, -305.0, 36.0, 175.0, 48.0, 24.0, 185.0, 285.0, 65.0, 0, 1, axis="Y")

    # Main 1-story stone cottage body (shifted slightly +Y so front courtyard is open!)
    cw, cd, ch = 540.0, 410.0, 325.0
    m.frustum(0.0, 95.0, 36.0, 36.0 + ch, cw, cd, cw - 18.0, cd - 18.0, 0)
    # Stone roof slab + low parapet + drain spouts + small water tank reaching 4.2m
    z_top = 36.0 + ch
    m.box(0.0, 95.0, z_top + 9.0, cw + 12.0, cd + 12.0, 18.0, 1)
    m.parapet_wall(0.0, 95.0, z_top + 18.0, cw - 10.0, cd - 10.0, 42.0, 0, 1, thick=22.0)
    for sx in (-170.0, 170.0):
        m.box(sx, -118.0, z_top + 4.0, 14.0, 38.0, 10.0, 7)

    # Recessed arched front doorway + wooden shuttered windows
    m.box(0.0, -110.0, 132.0, 96.0, 18.0, 190.0, 7)
    m.window_row(-165.0, -108.0, 185.0, 1, 0.0, 78.0, 95.0, "Y-", 7, 8, 1, shutters=True, mat_shutter=7)
    m.window_row( 165.0, -108.0, 185.0, 1, 0.0, 78.0, 95.0, "Y-", 7, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(0.0, 298.0, 185.0, 2, 210.0, 78.0, 95.0, "Y+", 7, 8, 1, shutters=True, mat_shutter=7)
    m.window_row(-265.0, 95.0, 185.0, 1, 0.0, 78.0, 95.0, "X-", 7, 8, 1, shutters=True, mat_shutter=7)
    m.window_row( 265.0, 95.0, 185.0, 1, 0.0, 78.0, 95.0, "X+", 7, 8, 1, shutters=True, mat_shutter=7)

    return m.finalize(bpy, "SM_WW3_Arch_LevantHamletCottage", mats, tile_cm=120.0), meta


def build_arch_euro_city_block(bpy, bmesh, Euler, Matrix, Vector):
    """5. SM_WW3_Arch_EuroCityBlock (13m x 10m x 15m 4-story European brick/plaster + mansard roof)."""
    mats, meta = _create_materials(bpy, ARCH_GLOBAL_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d = 1300.0, 1000.0
    gf_h = 340.0
    uf_h = 275.0
    z_eave = gf_h + 3.0 * uf_h  # 1165 cm

    # Ground stone rusticated plinth & retail arcade + upper 3 brick/plaster floors
    m.box(0.0, 0.0, 0.5 * gf_h, w, d, gf_h, 14)
    m.box(0.0, 0.0, gf_h + 1.5 * uf_h, w - 16.0, d - 16.0, 3.0 * uf_h, 0)
    # Plaster quoin pilasters & stone cornices
    for px in (-w * 0.48, -w * 0.16, w * 0.16, w * 0.48):
        m.box(px, -d * 0.5 + 4.0, gf_h + 1.5 * uf_h, 38.0, 22.0, 3.0 * uf_h, 1)
        m.box(px,  d * 0.5 - 4.0, gf_h + 1.5 * uf_h, 38.0, 22.0, 3.0 * uf_h, 1)
    m.box(0.0, 0.0, gf_h, w + 24.0, d + 24.0, 26.0, 14)
    m.box(0.0, 0.0, z_eave, w + 36.0, d + 36.0, 34.0, 14)

    # Ground-floor European cafe/retail shopfront windows & double timber entrance
    for bx in (-410.0, -140.0, 140.0, 410.0):
        m.box(bx, -0.5 * d - 2.0, 155.0, 185.0, 16.0, 235.0, 8)
        m.box(bx, -0.5 * d - 8.0, 278.0, 198.0, 20.0, 16.0, 14)
    m.box(0.0, -0.5 * d - 4.0, 130.0, 120.0, 18.0, 240.0, 7)

    # Upper 3 floors windows + Juliet balconies
    for s in range(3):
        zc = gf_h + (s + 0.5) * uf_h
        m.window_row(0.0, -0.5 * d + 8.0, zc, 5, 235.0, 102.0, 148.0, "Y-", 7, 8, 14)
        m.window_row(0.0,  0.5 * d - 8.0, zc, 5, 235.0, 102.0, 148.0, "Y+", 7, 8, 14)
        m.window_row(-0.5 * w + 8.0, 0.0, zc, 3, 250.0, 100.0, 142.0, "X-", 7, 8, 14)
        m.window_row( 0.5 * w - 8.0, 0.0, zc, 3, 250.0, 100.0, 142.0, "X+", 7, 8, 14)
        for bx in (-235.0, 235.0):
            m.balcony(bx, -0.5 * d + 8.0, gf_h + s * uf_h + 10.0, 145.0, 48.0, "Y-", 14, 6, rail_h=85.0)

    # Steep European mansard slate roof (Z = 1182..1490 cm) + dormer windows + brick chimneys
    m.frustum(0.0, 0.0, z_eave + 16.0, z_eave + 260.0, w + 28.0, d + 28.0, w - 210.0, d - 210.0, 2)
    m.box(0.0, 0.0, z_eave + 266.0, w - 196.0, d - 196.0, 16.0, 2)
    for dx in (-380.0, -130.0, 130.0, 380.0):
        for sy in (-1.0, 1.0):
            dy = sy * (0.5 * d - 65.0)
            m.box(dx, dy, z_eave + 115.0, 96.0, 110.0, 130.0, 1)
            m.box(dx, dy + sy * 56.0, z_eave + 115.0, 62.0, 10.0, 88.0, 8)
            m.box(dx, dy, z_eave + 190.0, 110.0, 125.0, 24.0, 2)
    for cx, cy in ((-320.0, 140.0), (320.0, -140.0)):
        m.box(cx, cy, z_eave + 290.0, 84.0, 84.0, 150.0, 0)
        m.box(cx, cy, z_eave + 370.0, 96.0, 96.0, 14.0, 14)

    return m.finalize(bpy, "SM_WW3_Arch_EuroCityBlock", mats, tile_cm=150.0), meta


def build_arch_euro_suburb_home(bpy, bmesh, Euler, Matrix, Vector):
    """6. SM_WW3_Arch_EuroSuburbHome (9m x 7.5m x 6.8m 2-story European home + garage + hedge)."""
    mats, meta = _create_materials(bpy, ARCH_GLOBAL_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Lawn pad + concrete driveway + trimmed garden hedge around rear/sides (9m x 7.5m)
    m.box(0.0, 0.0, 6.0, 900.0, 750.0, 12.0, 14)
    m.box(270.0, -220.0, 13.0, 250.0, 290.0, 4.0, 4)
    # Garden hedge around perimeter
    m.box(0.0, 355.0, 48.0, 880.0, 40.0, 72.0, 9)
    m.box(-430.0, 0.0, 48.0, 40.0, 730.0, 72.0, 9)
    m.box(-220.0, -355.0, 48.0, 440.0, 40.0, 72.0, 9)

    # Main 2-story brick & stucco house (-85, +40)
    hw, hd = 580.0, 470.0
    m.box(-85.0, 40.0, 138.0, hw, hd, 252.0, 0)
    m.box(-85.0, 40.0, 378.0, hw - 10.0, hd - 10.0, 228.0, 1)
    m.box(-85.0, 40.0, 264.0, hw + 14.0, hd + 14.0, 16.0, 7)

    # Pitched clay-tile gable roof (Z = 492..680 cm -> 6.8m!) + brick chimney
    m.pitched_gable_roof(-85.0, 40.0, 492.0, hw, hd, 185.0, 32.0, 3, 1, 7)
    m.box(-250.0, 140.0, 620.0, 68.0, 68.0, 130.0, 0)
    m.box(-250.0, 140.0, 688.0, 78.0, 78.0, 12.0, 14)

    # Attached side garage (+X)
    m.box(295.0, 60.0, 140.0, 220.0, 350.0, 256.0, 1)
    m.pitched_gable_roof(295.0, 60.0, 268.0, 220.0, 350.0, 98.0, 22.0, 3, 1, 7)
    m.box(295.0, -118.0, 118.0, 180.0, 12.0, 195.0, 6)

    # Front porch, door & shuttered windows
    m.box(-85.0, -238.0, 18.0, 210.0, 95.0, 24.0, 4)
    m.box(-85.0, -238.0, 248.0, 225.0, 105.0, 14.0, 3, rx=14.0)
    m.box(-85.0, -196.0, 125.0, 96.0, 14.0, 195.0, 7)
    m.window_row(-250.0, -195.0, 155.0, 1, 0.0, 88.0, 105.0, "Y-", 7, 8, 14, shutters=True, mat_shutter=7)
    m.window_row(  80.0, -195.0, 155.0, 1, 0.0, 88.0, 105.0, "Y-", 7, 8, 14, shutters=True, mat_shutter=7)
    m.window_row(-85.0, -190.0, 380.0, 3, 175.0, 84.0, 100.0, "Y-", 7, 8, 14, shutters=True, mat_shutter=7)
    m.window_row(-85.0,  275.0, 155.0, 3, 175.0, 88.0, 105.0, "Y+", 7, 8, 14)
    m.window_row(-85.0,  270.0, 380.0, 3, 175.0, 84.0, 100.0, "Y+", 7, 8, 14)

    return m.finalize(bpy, "SM_WW3_Arch_EuroSuburbHome", mats, tile_cm=130.0), meta


def build_arch_east_euro_panel_block(bpy, bmesh, Euler, Matrix, Vector):
    """7. SM_WW3_Arch_EastEuroPanelBlock (16m x 10m x 18m 6-story Soviet precast panel block)."""
    mats, meta = _create_materials(bpy, ARCH_GLOBAL_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d = 1600.0, 1000.0
    n_floors = 6
    fl_h = 275.0  # 6 * 275 = 1650 cm + roof elevator = 1800 cm
    z_roof = n_floors * fl_h

    # Concrete plinth + recessed dark seam core + modular precast facade panels
    m.box(0.0, 0.0, 20.0, w + 16.0, d + 16.0, 40.0, 5)
    m.box(0.0, 0.0, 0.5 * z_roof + 20.0, w - 12.0, d - 12.0, z_roof, 5)

    # Precast concrete panel grid (each floor & bay slightly proud so horizontal/vertical panel seams read!)
    bays_x = 5
    bay_w = w / bays_x
    for s in range(n_floors):
        zc = 40.0 + (s + 0.5) * fl_h
        for bx_i in range(bays_x):
            px = -0.5 * w + (bx_i + 0.5) * bay_w
            for sy in (-1.0, 1.0):
                m.box(px, sy * (0.5 * d - 4.0), zc, bay_w - 8.0, 12.0, fl_h - 8.0, 4)
        for by_i in range(3):
            py = -0.5 * d + (by_i + 0.5) * (d / 3.0)
            for sx in (-1.0, 1.0):
                m.box(sx * (0.5 * w - 4.0), py, zc, 12.0, (d / 3.0) - 8.0, fl_h - 8.0, 4)

    # Two stairwell entrance canopies + vertical stairwell glass strips on -Y
    for ex in (-320.0, 320.0):
        m.box(ex, -0.5 * d - 55.0, 125.0, 210.0, 110.0, 16.0, 4)
        m.box(ex - 92.0, -0.5 * d - 95.0, 65.0, 16.0, 16.0, 120.0, 6)
        m.box(ex + 92.0, -0.5 * d - 95.0, 65.0, 16.0, 16.0, 120.0, 6)
        m.box(ex, -0.5 * d - 2.0, 105.0, 120.0, 14.0, 190.0, 6)
        m.box(ex, -0.5 * d - 4.0, 920.0, 74.0, 12.0, 1280.0, 8)

    # Windows & rhythmic Soviet recessed/projecting concrete panel balconies
    for s in range(n_floors):
        zc = 40.0 + (s + 0.5) * fl_h
        zf = 40.0 + s * fl_h + 10.0
        for wx in (-640.0, 0.0, 640.0):
            m.window_row(wx, -0.5 * d, zc, 1, 0.0, 155.0, 130.0, "Y-", 6, 8, 5)
            if s >= 1:
                m.box(wx, -0.5 * d - 42.0, zf, 220.0, 84.0, 14.0, 4)
                m.box(wx, -0.5 * d - 80.0, zf + 46.0, 220.0, 10.0, 86.0, 4)
        m.window_row(0.0, 0.5 * d, zc, 5, 310.0, 145.0, 125.0, "Y+", 6, 8, 5)

    # Roof parapet + central elevator machine house & TV antennas (reaching 18.0m!)
    m.parapet_wall(0.0, 0.0, z_roof + 20.0, w, d, 68.0, 4, 5)
    m.box(0.0, 0.0, z_roof + 100.0, 420.0, 340.0, 160.0, 4)
    m.box(0.0, 0.0, z_roof + 185.0, 440.0, 360.0, 16.0, 5)
    for ax in (-120.0, 120.0):
        m.cyl_z(ax, 0.0, z_roof + 235.0, 3.0, 1.5, 95.0, 6, 6)

    return m.finalize(bpy, "SM_WW3_Arch_EastEuroPanelBlock", mats, tile_cm=180.0), meta


def build_arch_east_asia_shophouse(bpy, bmesh, Euler, Matrix, Vector):
    """8. SM_WW3_Arch_EastAsiaShophouse (11m x 9m x 15m 5-story East Asian urban shophouse)."""
    mats, meta = _create_materials(bpy, ARCH_GLOBAL_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d = 1100.0, 900.0
    gf_h = 330.0
    uf_h = 250.0
    z_roof = gf_h + 4.0 * uf_h  # 1330 cm

    # Ground-floor pedestrian arcade (qilou) with square tiled piers + recessed shopfronts
    m.box(0.0, 0.0, 14.0, w + 20.0, d + 20.0, 28.0, 4)
    m.box(0.0, 85.0, 0.5 * gf_h, w - 10.0, d - 180.0, gf_h, 10)
    for px in (-480.0, -160.0, 160.0, 480.0):
        m.box(px, -0.5 * d + 35.0, 0.5 * gf_h, 58.0, 58.0, gf_h, 10)
    m.box(0.0, -0.5 * d + 120.0, gf_h - 14.0, w, 240.0, 28.0, 10)
    # Recessed ground roll-up shutters & framed glowing fascia sign
    for sx in (-320.0, 0.0, 320.0):
        m.box(sx, -0.5 * d + 180.0, 140.0, 260.0, 14.0, 220.0, 13)
    m.box(0.0, -0.5 * d - 2.0, gf_h - 10.0, w - 50.0, 14.0, 64.0, 6)
    m.box(0.0, -0.5 * d - 6.0, gf_h - 10.0, w - 66.0, 14.0, 50.0, 11)

    # Upper 4 ceramic-tiled floors (Z = 330..1330)
    m.box(0.0, 0.0, gf_h + 2.0 * uf_h, w, d, 4.0 * uf_h, 10)
    for s in range(4):
        zc = gf_h + (s + 0.5) * uf_h
        m.box(0.0, 0.0, gf_h + s * uf_h, w + 12.0, d + 12.0, 14.0, 5)
        m.window_row(0.0, -0.5 * d, zc, 4, 240.0, 145.0, 125.0, "Y-", 6, 8, 5)
        m.window_row(0.0,  0.5 * d, zc, 4, 240.0, 145.0, 125.0, "Y+", 6, 8, 5)
        m.window_row(-0.5 * w, 0.0, zc, 3, 240.0, 130.0, 120.0, "X-", 6, 8, 5)
        m.window_row( 0.5 * w, 0.0, zc, 3, 240.0, 130.0, 120.0, "X+", 6, 8, 5)
        # External wall-mounted AC boxes stacked along facade
        for ax in (-430.0, 430.0):
            m.box(ax, -0.5 * d - 24.0, zc - 40.0, 68.0, 38.0, 48.0, 4)

    # Prominent framed vertical projecting neon shop signs along -Y facade!
    for sx, h_s, mat_s in ((-390.0, 500.0, 11), (390.0, 440.0, 12), (0.0, 360.0, 12)):
        m.box(sx, -0.5 * d - 58.0, 740.0, 26.0, 102.0, h_s + 14.0, 6)
        m.box(sx, -0.5 * d - 58.0, 740.0, 30.0, 90.0, h_s, mat_s)
        m.box(sx, -0.5 * d - 16.0, 740.0 - 0.35 * h_s, 10.0, 32.0, 12.0, 6)
        m.box(sx, -0.5 * d - 16.0, 740.0 + 0.35 * h_s, 10.0, 32.0, 12.0, 6)

    # Rooftop corrugated shelter & stainless water tank (reaching 15.0m!)
    m.parapet_wall(0.0, 0.0, z_roof, w, d, 64.0, 10, 5)
    m.box(-180.0, 120.0, z_roof + 85.0, 460.0, 360.0, 155.0, 13)
    m.box(-180.0, 120.0, z_roof + 168.0, 490.0, 390.0, 14.0, 13)
    m.cyl_z(280.0, 140.0, z_roof + 98.0, 52.0, 52.0, 120.0, 14, 13)

    return m.finalize(bpy, "SM_WW3_Arch_EastAsiaShophouse", mats, tile_cm=140.0), meta


def build_arch_rural_barn_hamlet(bpy, bmesh, Euler, Matrix, Vector):
    """9. SM_WW3_Arch_RuralBarnHamlet (9m x 7m x 5.5m rural timber/stone village barn & cottage)."""
    mats, meta = _create_materials(bpy, ARCH_GLOBAL_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Stone foundation plinth + lower stone barn walls (X = -430..+150, Y = -280..+280)
    m.box(-140.0, 0.0, 45.0, 580.0, 560.0, 90.0, 14)
    # Upper timber barn walls (Z = 90..350)
    m.box(-140.0, 0.0, 220.0, 568.0, 548.0, 260.0, 7)
    # Steep pitched corrugated tin roof (Z = 350..550 cm -> 5.5m!)
    m.pitched_gable_roof(-140.0, 0.0, 350.0, 568.0, 548.0, 200.0, 36.0, 13, 7, 7)

    # Large cross-braced double barn doors + hayloft door & hoist beam on -Y
    m.box(-140.0, -278.0, 125.0, 210.0, 16.0, 235.0, 0)
    m.box(-140.0, -284.0, 125.0, 8.0, 12.0, 235.0, 6)
    m.box(-140.0, -278.0, 325.0, 105.0, 16.0, 110.0, 7)
    m.box(-140.0, -305.0, 415.0, 18.0, 68.0, 18.0, 7)

    # Attached stone farmhouse wing (+X side, X = +150..+440)
    m.box(290.0, 40.0, 125.0, 290.0, 400.0, 250.0, 14)
    m.pitched_gable_roof(290.0, 40.0, 250.0, 290.0, 400.0, 115.0, 24.0, 2, 14, 7)
    m.box(350.0, 120.0, 345.0, 52.0, 52.0, 135.0, 0)
    m.window_row(290.0, -160.0, 140.0, 1, 0.0, 76.0, 92.0, "Y-", 7, 8, 14)
    m.box(205.0, -162.0, 105.0, 76.0, 14.0, 185.0, 7)

    # Timber post-and-rail paddock fence along +Y/+X yard
    for fx in range(-420, 421, 140):
        m.box(float(fx), -330.0, 48.0, 14.0, 14.0, 96.0, 7)
    m.box(0.0, -330.0, 78.0, 860.0, 8.0, 12.0, 7)
    m.box(0.0, -330.0, 42.0, 860.0, 8.0, 12.0, 7)

    return m.finalize(bpy, "SM_WW3_Arch_RuralBarnHamlet", mats, tile_cm=120.0), meta


def build_prop_sidewalk_plaza_tile(bpy, bmesh, Euler, Matrix, Vector):
    """10. SM_WW3_Prop_SidewalkPlazaTile (12m x 12m x 0.16m raised sidewalk & plaza w/ granite curbs)."""
    mats, meta = _create_materials(bpy, PROP_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Core concrete sub-base + beveled granite perimeter curb + 6x6 stone paver tiles
    m.box(0.0, 0.0, 6.0, 1188.0, 1188.0, 12.0, 3)
    # 4 beveled granite curb rails around outer 12m x 12m perimeter (top at Z=16 cm)
    curb_w = 24.0
    m.box(0.0, -600.0 + 0.5 * curb_w, 8.0, 1200.0, curb_w, 16.0, 0, bevel_w=3.0)
    m.box(0.0,  600.0 - 0.5 * curb_w, 8.0, 1200.0, curb_w, 16.0, 0, bevel_w=3.0)
    m.box(-600.0 + 0.5 * curb_w, 0.0, 8.0, curb_w, 1200.0 - 2.0 * curb_w, 16.0, 0, bevel_w=3.0)
    m.box( 600.0 - 0.5 * curb_w, 0.0, 8.0, curb_w, 1200.0 - 2.0 * curb_w, 16.0, 0, bevel_w=3.0)

    # 6x6 raised paver stone slabs inside curb with crisp 4cm expansion joint gaps
    inner = 1200.0 - 2.0 * curb_w - 8.0
    n = 6
    step = inner / n
    tile_sz = step - 4.0
    for ix in range(n):
        for iy in range(n):
            tx = -0.5 * inner + (ix + 0.5) * step
            ty = -0.5 * inner + (iy + 0.5) * step
            m.box(tx, ty, 13.8, tile_sz, tile_sz, 4.4, 1 if (ix + iy) % 2 == 0 else 2)

    return m.finalize(bpy, "SM_WW3_Prop_SidewalkPlazaTile", mats, tile_cm=200.0), meta


def build_prop_market_stall(bpy, bmesh, Euler, Matrix, Vector):
    """11. SM_WW3_Prop_MarketStall (3.2m x 2.0m x 2.6m bazaar stall w/ striped canopy & produce)."""
    mats, meta = _create_materials(bpy, PROP_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    w, d, h = 320.0, 200.0, 260.0
    # 4 corner timber posts + cross rails
    for px in (-150.0, 150.0):
        for py in (-90.0, 90.0):
            pz_top = 212.0 if py < 0 else 248.0
            m.box(px, py, 0.5 * pz_top, 10.0, 10.0, pz_top, 4)
        m.beam((px, -90.0, 210.0), (px, 90.0, 246.0), 8.0, 8.0, 4)
    m.box(0.0, -90.0, 212.0, w, 8.0, 10.0, 4)
    m.box(0.0,  90.0, 248.0, w, 8.0, 10.0, 4)

    # Pitched alternating red/cream striped awning canopy (to Z=260 cm)
    n_stripes = 8
    sw = w / n_stripes
    for i in range(n_stripes):
        sx = -0.5 * w + (i + 0.5) * sw
        mat_c = 6 if i % 2 == 0 else 7
        m.box(sx, 0.0, 234.0, sw - 0.5, d, 5.0, mat_c, rx=-11.0)
        m.box(sx, -100.0, 212.0, sw - 0.5, 4.0, 24.0, mat_c)

    # Wooden display counter table + 4 angled produce crates with oranges/greens/apples
    m.box(0.0, -25.0, 78.0, 286.0, 96.0, 8.0, 4)
    for lx in (-132.0, 132.0):
        for ly in (-65.0, 15.0):
            m.box(lx, ly, 38.0, 8.0, 8.0, 76.0, 4)

    produce_mats = (10, 11, 12, 10)
    for idx, cx in enumerate((-105.0, -35.0, 35.0, 105.0)):
        # Wooden crate
        m.box(cx, -25.0, 94.0, 62.0, 68.0, 22.0, 4, rx=-12.0)
        pm = produce_mats[idx]
        for ix in (-16.0, 0.0, 16.0):
            for iy in (-18.0, 0.0, 18.0):
                m.sphere(cx + ix, -25.0 + iy, 107.0 - 0.2 * iy, 6.8, 8, 6, pm)

    return m.finalize(bpy, "SM_WW3_Prop_MarketStall", mats, tile_cm=100.0), meta


def build_prop_town_fountain_plaza(bpy, bmesh, Euler, Matrix, Vector):
    """12. SM_WW3_Prop_TownFountainPlaza (10m x 10m x 2.2m octagonal stone town square & fountain)."""
    mats, meta = _create_materials(bpy, PROP_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Octagonal stepped stone pavement plaza (10m x 10m outer)
    m.prism(0.0, 0.0, 0.0, 18.0, 8, 500.0, 495.0, 1, rz=22.5)
    m.prism(0.0, 0.0, 18.0, 10.0, 8, 430.0, 425.0, 2, rz=22.5)

    # Low octagonal limestone perimeter coping wall segments (with 4 cardinal entry openings)
    for i in range(8):
        if i % 2 == 0:
            continue
        ang = math.radians(i * 45.0)
        wx, wy = 445.0 * math.cos(ang), 445.0 * math.sin(ang)
        m.box(wx, wy, 48.0, 32.0, 260.0, 56.0, 2, rz=i * 45.0)
        m.box(wx, wy, 80.0, 40.0, 270.0, 10.0, 0, rz=i * 45.0)

    # 4 corner stone planter beds with clipped shrubs
    for i in range(4):
        ang = math.radians(45.0 + i * 90.0)
        px, py = 335.0 * math.cos(ang), 335.0 * math.sin(ang)
        m.box(px, py, 44.0, 115.0, 115.0, 36.0, 2, rz=45.0 + i * 90.0)
        m.box(px, py, 60.0, 96.0, 96.0, 8.0, 13, rz=45.0 + i * 90.0)
        m.sphere(px, py, 92.0, 46.0, 10, 8, 9, sz=1.1)

    # Central octagonal stone fountain basin + water + fluted pedestal + upper bowl + finial (Z=2.2m!)
    m.prism(0.0, 0.0, 28.0, 52.0, 8, 210.0, 216.0, 2, rz=22.5)
    m.prism(0.0, 0.0, 72.0, 12.0, 8, 178.0, 178.0, 8, rz=22.5)
    m.cyl_z(0.0, 0.0, 112.0, 44.0, 32.0, 130.0, 12, 2)
    m.cyl_z(0.0, 0.0, 165.0, 98.0, 114.0, 28.0, 14, 2)
    m.cyl_z(0.0, 0.0, 177.0, 92.0, 92.0, 6.0, 14, 8)
    m.cyl_z(0.0, 0.0, 198.0, 22.0, 10.0, 44.0, 10, 2)
    m.sphere(0.0, 0.0, 216.0, 12.0, 10, 8, 2)

    return m.finalize(bpy, "SM_WW3_Prop_TownFountainPlaza", mats, tile_cm=160.0), meta


def build_prop_bench_street_tree(bpy, bmesh, Euler, Matrix, Vector):
    """13. SM_WW3_Prop_BenchStreetTree (2.8m x 1.6m x 1.0m sidewalk bench beside stone planter curb)."""
    mats, meta = _create_materials(bpy, PROP_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Sidewalk paver pad (280 x 160 x 8 cm)
    m.box(0.0, 0.0, 4.0, 280.0, 160.0, 8.0, 1)

    # Wooden park bench on -X side (X = -125..+15 -> 140 cm wide)
    bx = -58.0
    for lx in (bx - 58.0, bx, bx + 58.0):
        m.box(lx, 0.0, 24.0, 6.0, 52.0, 40.0, 5)
        m.box(lx, 24.0, 62.0, 6.0, 8.0, 46.0, 5, rx=12.0)
    for ax in (bx - 60.0, bx + 60.0):
        m.box(ax, -2.0, 56.0, 6.0, 50.0, 6.0, 5)
    # 4 seat slats + 3 backrest slats
    for sy in (-18.0, -7.0, 4.0, 15.0):
        m.box(bx, sy, 45.0, 134.0, 9.0, 4.0, 4)
    for bz in (62.0, 74.0, 86.0):
        m.box(bx, 22.0 + (bz - 62.0) * 0.22, bz, 134.0, 4.0, 9.0, 4, rx=12.0)

    # Beveled granite planter curb beside bench (+X side, X = +35..+135) with soil bed & multi-cluster organic shrub (overall height ~1.0m)
    px = 82.0
    m.box(px, 0.0, 22.0, 108.0, 108.0, 28.0, 0, bevel_w=3.0)
    m.box(px, 0.0, 32.0, 84.0, 84.0, 10.0, 13)
    m.cyl_z(px, 0.0, 46.0, 6.0, 5.0, 22.0, 8, 4)
    for ox, oy, oz, rr in (
        (0.0, 0.0, 72.0, 26.0), (-16.0, -12.0, 60.0, 20.0), (16.0, -12.0, 62.0, 19.0),
        (-14.0, 14.0, 62.0, 20.0), (14.0, 14.0, 58.0, 21.0), (0.0, 0.0, 86.0, 14.0),
    ):
        m.sphere(px + ox, oy, oz, rr, 10, 7, 9)
    for cx in (px - 44.0, px + 44.0):
        m.cyl_z(cx, -44.0, 46.0, 4.5, 4.0, 84.0, 8, 5)

    return m.finalize(bpy, "SM_WW3_Prop_BenchStreetTree", mats, tile_cm=100.0), meta


# ==============================================================================
# B. MISSING DISTINCT UNIT MODELS, MISSILES, WEAPONS & FLAG (14 - 25)
# ==============================================================================
def build_unit_transport_heli(bpy, bmesh, Euler, Matrix, Vector):
    """14. SM_WW3_Unit_TransportHeli_HD (~15m UH-60 Black Hawk / Mi-8 tactical transport heli, +X fwd)."""
    mats, meta = _create_materials(bpy, UNIT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Lofted fuselage: nose (+540 cm) -> wide troop cabin -> tapered tail boom (-950 cm) => ~14.9m!
    def ring(yw: float, z_bot: float, z_mid: float, z_top: float):
        return [
            (0.0, z_top), (yw * 0.72, z_top * 0.85 + z_mid * 0.15), (yw, z_mid),
            (yw * 0.85, z_bot + 16.0), (yw * 0.45, z_bot), (-yw * 0.45, z_bot),
            (-yw * 0.85, z_bot + 16.0), (-yw, z_mid), (-yw * 0.72, z_top * 0.85 + z_mid * 0.15),
        ]

    fuse_stations = [
        (540.0, ring( 22.0, 118.0, 132.0, 146.0)),
        (465.0, ring( 68.0,  86.0, 136.0, 178.0)),
        (345.0, ring(108.0,  72.0, 152.0, 232.0)),
        (165.0, ring(118.0,  68.0, 156.0, 242.0)),
        (-135.0, ring(114.0, 68.0, 156.0, 240.0)),
        (-285.0, ring( 72.0, 96.0, 158.0, 224.0)),
        (-480.0, ring( 32.0, 136.0, 162.0, 192.0)),
        (-860.0, ring( 18.0, 152.0, 170.0, 190.0)),
    ]
    m.loft_pts_x(fuse_stations, mat=0)

    # Glazed armored cockpit windshield panes + pilot side windows + chin FLIR ball
    for sy in (-38.0, 38.0):
        m.box(418.0, sy, 186.0, 92.0, 56.0, 6.0, 4, ry=32.0, rz=sy * 0.25)
        m.box(335.0, sy * 2.55, 178.0, 88.0, 6.0, 54.0, 4)
    m.box(418.0, 0.0, 186.0, 92.0, 12.0, 8.0, 0, ry=32.0)
    m.sphere(505.0, 0.0, 88.0, 19.0, 12, 8, 2)
    m.cyl_x(516.0, 526.0, 0.0, 86.0, 7.0, 6.0, 10, 4)

    # Wide troop cabin sliding side doors (recessed dark interior opening + upper/lower guide rails)
    for sy in (-1.0, 1.0):
        m.box(15.0, sy * 116.0, 155.0, 185.0, 10.0, 122.0, 2)
        m.box(-95.0, sy * 121.0, 155.0, 52.0, 8.0, 126.0, 0)
        m.box(-95.0, sy * 124.0, 176.0, 38.0, 4.0, 52.0, 4)
        m.box(15.0, sy * 121.0, 222.0, 210.0, 6.0, 8.0, 3)
        m.box(15.0, sy * 121.0, 88.0, 210.0, 6.0, 8.0, 3)

    # Twin upper turbine engine nacelles + IR exhausts + dorsal fairing
    m.box(10.0, 0.0, 266.0, 260.0, 92.0, 54.0, 0)
    for sy in (-56.0, 56.0):
        m.cyl_x(-135.0, 130.0, sy, 264.0, 24.0, 26.0, 14, 0)
        m.cyl_x(130.0, 148.0, sy, 264.0, 26.0, 22.0, 14, 2)
        m.cyl_x(-165.0, -135.0, sy, 264.0, 22.0, 24.0, 14, 3)

    # Main rotor mast hub ONLY (clear for spinning SM_WW3_HeliRotorBlades!)
    m.cyl_z(25.0, 0.0, 305.0, 28.0, 22.0, 42.0, 14, 2)
    m.cyl_z(25.0, 0.0, 336.0, 14.0, 14.0, 28.0, 14, 3)

    # Swept tail vertical pylon + horizontal stabilator + tail rotor gearbox boss
    m.fin_plate([(-820.0, 180.0), (-925.0, 180.0), (-965.0, 335.0), (-895.0, 335.0)], 0.0, 18.0, 0)
    m.airfoil_wing([(-835.0, -905.0, 0.0, 188.0, 5.0), (-855.0, -915.0, 135.0, 188.0, 3.5)], 0)
    m.airfoil_wing([(-835.0, -905.0, 0.0, 188.0, 5.0), (-855.0, -915.0, -135.0, 188.0, 3.5)], 0)
    m.cyl_y(-930.0, 8.0, 28.0, 305.0, 14.0, 11.0, 12, 2)

    # Wheeled Black Hawk landing gear resting at Z=0
    for sy in (-1.0, 1.0):
        m.strut((195.0, sy * 92.0, 88.0), (205.0, sy * 145.0, 34.0), 6.5, 5.5, 8, 3)
        m.strut((115.0, sy * 92.0, 88.0), (205.0, sy * 145.0, 34.0), 4.5, 4.5, 8, 3)
        m.cyl_y(205.0, sy * 130.0, sy * 162.0, 34.0, 34.0, 34.0, 16, 5)
        m.cyl_y(205.0, sy * 126.0, sy * 166.0, 34.0, 16.0, 16.0, 12, 3)
    # Tail wheel at -840
    m.strut((-835.0, 0.0, 152.0), (-845.0, 0.0, 22.0), 4.5, 4.0, 8, 3)
    m.cyl_y(-845.0, -10.0, 10.0, 22.0, 22.0, 22.0, 14, 5)

    return m.finalize(bpy, "SM_WW3_Unit_TransportHeli_HD", mats, tile_cm=150.0), meta


def build_unit_heavy_lift_heli(bpy, bmesh, Euler, Matrix, Vector):
    """15. SM_WW3_Unit_HeavyLiftHeli_HD (~16m CH-47 Chinook tandem-rotor heavy transport, +X fwd)."""
    mats, meta = _create_materials(bpy, UNIT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Iconic Chinook banana fuselage (X = -800..+800 -> 16.0m!)
    def c_ring(yw: float, z_bot: float, z_top: float):
        zm = 0.5 * (z_bot + z_top)
        return [
            (0.0, z_top), (yw * 0.72, z_top - 14.0), (yw, zm + 12.0),
            (yw * 0.96, z_bot + 24.0), (yw * 0.65, z_bot), (-yw * 0.65, z_bot),
            (-yw * 0.96, z_bot + 24.0), (-yw, zm + 12.0), (-yw * 0.72, z_top - 14.0),
        ]

    stations = [
        ( 795.0, c_ring( 36.0, 130.0, 210.0)),
        ( 705.0, c_ring(105.0,  86.0, 265.0)),
        ( 520.0, c_ring(135.0,  78.0, 315.0)),
        ( 220.0, c_ring(142.0,  78.0, 322.0)),
        (-240.0, c_ring(142.0,  78.0, 322.0)),
        (-520.0, c_ring(126.0,  94.0, 336.0)),
        (-745.0, c_ring( 82.0, 134.0, 378.0)),
        (-805.0, c_ring( 42.0, 175.0, 415.0)),
    ]
    m.loft_pts_x(stations, mat=0)

    # Glazed Chinook cockpit windshield + lower chin windows + side windows (sitting cleanly proud of nose!)
    for sy in (-48.0, 48.0):
        m.box(742.0, sy, 234.0, 66.0, 64.0, 14.0, 4, ry=42.0, rz=sy * 0.22)
        m.box(764.0, sy, 152.0, 44.0, 50.0, 12.0, 4, ry=-26.0, rz=sy * 0.20)
    m.box(746.0, 0.0, 236.0, 68.0, 14.0, 16.0, 0, ry=42.0)
    for wx in (410.0, 260.0, 110.0, -40.0, -190.0, -340.0):
        for sy in (-1.0, 1.0):
            m.cyl_y(wx, sy * 138.0, sy * 145.0, 215.0, 18.0, 18.0, 10, 4)

    # Long side fuel sponsons running along lower cabin flanks
    for sy in (-1.0, 1.0):
        m.loft_x([
            (-480.0, 22.0, 24.0, 112.0, 0),
            (-360.0, 38.0, 36.0, 112.0, 0),
            ( 320.0, 38.0, 36.0, 112.0, 0),
            ( 440.0, 20.0, 22.0, 112.0, 0),
        ], segs=12)

    # Open/partially lowered rear loading ramp with hydraulic arms
    m.box(-705.0, 0.0, 102.0, 165.0, 155.0, 14.0, 2, ry=18.0)
    for sy in (-65.0, 65.0):
        m.strut((-620.0, sy, 185.0), (-755.0, sy, 88.0), 4.0, 4.0, 6, 3)

    # Front rotor pylon + Rear swept tall pylon + twin side-mounted T55 turboshaft engine pods
    m.box(485.0, 0.0, 345.0, 135.0, 96.0, 74.0, 0)
    m.cyl_z(485.0, 0.0, 405.0, 28.0, 20.0, 48.0, 14, 2)
    m.cyl_z(485.0, 0.0, 438.0, 14.0, 14.0, 24.0, 14, 3)

    m.fin_plate([(-580.0, 330.0), (-790.0, 340.0), (-770.0, 520.0), (-630.0, 520.0)], 0.0, 88.0, 0)
    m.cyl_z(-690.0, 0.0, 535.0, 28.0, 20.0, 38.0, 14, 2)
    m.cyl_z(-690.0, 0.0, 565.0, 14.0, 14.0, 24.0, 14, 3)
    for sy in (-84.0, 84.0):
        m.cyl_x(-740.0, -510.0, sy, 335.0, 28.0, 26.0, 14, 0)
        m.cyl_x(-768.0, -740.0, sy, 335.0, 24.0, 28.0, 14, 2)

    # Quad-wheel landing gear (2 front twin-wheel struts + 2 aft wheel struts) resting at Z=0
    for sy in (-1.0, 1.0):
        m.strut((440.0, sy * 155.0, 108.0), (440.0, sy * 172.0, 34.0), 6.5, 5.5, 8, 3)
        m.cyl_y(440.0, sy * 150.0, sy * 195.0, 34.0, 34.0, 34.0, 16, 5)
        m.cyl_y(440.0, sy * 148.0, sy * 198.0, 34.0, 16.0, 16.0, 12, 3)
        m.strut((-430.0, sy * 155.0, 112.0), (-430.0, sy * 170.0, 32.0), 6.0, 5.0, 8, 3)
        m.cyl_y(-430.0, sy * 154.0, sy * 186.0, 32.0, 32.0, 32.0, 16, 5)

    return m.finalize(bpy, "SM_WW3_Unit_HeavyLiftHeli_HD", mats, tile_cm=160.0), meta


def build_unit_ac130_gunship(bpy, bmesh, Euler, Matrix, Vector):
    """16. SM_WW3_Unit_AC130_Gunship_HD (~22m wingspan, 4-turboprop high-wing + port 105mm & 30mm guns)."""
    mats, meta = _create_materials(bpy, UNIT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Pressurized cargo fuselage (~18.5m along +X) with swept-up rear cargo tail
    fuse = [
        (-920.0,  16.0,  16.0, 355.0, 1),
        (-740.0,  72.0,  62.0, 290.0, 1),
        (-460.0, 118.0, 108.0, 232.0, 1),
        (-220.0, 128.0, 128.0, 224.0, 1),
        ( 420.0, 128.0, 128.0, 224.0, 1),
        ( 640.0, 108.0, 108.0, 212.0, 1),
        ( 810.0,  64.0,  62.0, 194.0, 1),
        ( 915.0,  22.0,  22.0, 182.0, 2),
    ]
    m.loft_x(fuse, segs=20)

    # Cockpit windshield wrap & chin EO/IR sensor turrets
    for sy in (-46.0, 0.0, 46.0):
        m.box(712.0, sy, 268.0, 54.0, 44.0, 6.0, 4, ry=44.0, rz=sy * 0.35)
    m.sphere(740.0, 0.0, 102.0, 22.0, 12, 8, 2)
    m.sphere(560.0, 48.0, 108.0, 18.0, 10, 8, 2)

    # High-mounted main wings (wingspan = -1100..+1100 cm = 22.0m!)
    for sy in (-1.0, 1.0):
        m.airfoil_wing([
            ( 185.0, -145.0, sy *   80.0, 336.0, 16.0),
            ( 155.0, -125.0, sy *  520.0, 330.0, 13.0),
            (  80.0, -105.0, sy * 1095.0, 322.0,  6.5),
        ], mat=1)
        # Wingtip ECM / fuel pod
        m.cyl_x(-95.0, 95.0, sy * 1098.0, 322.0, 11.0, 9.0, 10, 2)

    # 4 underwing turboprop nacelles + 4-blade propellers (at Y = +-315, +-635)
    for py in (-635.0, -315.0, 315.0, 635.0):
        m.cyl_x(-55.0, 245.0, py, 304.0, 24.0, 30.0, 14, 1)
        m.cyl_x(245.0, 275.0, py, 304.0, 26.0, 18.0, 12, 2)
        m.propeller(278.0, py, 304.0, 4, 132.0, 18.0, 2, 3, axis="X", pitch_deg=24.0)

    # Tailplanes + tall vertical stabilizer
    for sy in (-1.0, 1.0):
        m.airfoil_wing([
            (-680.0, -860.0, sy *  30.0, 330.0, 8.0),
            (-760.0, -875.0, sy * 425.0, 330.0, 4.5),
        ], mat=1)
    m.fin_plate([(-540.0, 330.0), (-880.0, 330.0), (-915.0, 685.0), (-765.0, 685.0)], 0.0, 18.0, 1)

    # Tricycle landing gear sponsons & wheels resting at Z=0
    for sy in (-1.0, 1.0):
        m.loft_x([(-140.0, 24.0, 28.0, 132.0, 1), (180.0, 32.0, 32.0, 132.0, 1), (260.0, 16.0, 18.0, 132.0, 1)], segs=12)
        for ax in (-25.0, 85.0):
            m.strut((ax, sy * 135.0, 125.0), (ax, sy * 145.0, 42.0), 7.0, 6.0, 8, 3)
            m.cyl_y(ax, sy * 128.0, sy * 162.0, 42.0, 42.0, 42.0, 16, 5)
    m.strut((685.0, 0.0, 155.0), (685.0, 0.0, 32.0), 6.0, 5.5, 8, 3)
    m.cyl_y(685.0, -14.0, 14.0, 32.0, 32.0, 32.0, 14, 5)

    # Port-side (+Y) unmistakable AC-130J Gunship armament: 105mm M102 howitzer & 30mm autocannon!
    m.box(-95.0, 125.0, 185.0, 130.0, 38.0, 54.0, 2)
    m.cyl_y(-95.0, 132.0, 295.0, 185.0, 14.0, 10.5, 14, 3)
    m.cyl_y(-95.0, 295.0, 315.0, 185.0, 13.0, 13.0, 14, 2)  # 105mm muzzle brake
    m.box(210.0, 125.0, 188.0, 110.0, 34.0, 46.0, 2)
    m.cyl_y(210.0, 132.0, 265.0, 188.0, 6.5, 5.0, 10, 3)    # 30mm autocannon barrel

    return m.finalize(bpy, "SM_WW3_Unit_AC130_Gunship_HD", mats, tile_cm=180.0), meta


def build_unit_drone_carrier_loaded(bpy, bmesh, Euler, Matrix, Vector):
    """17. SM_WW3_Unit_DroneCarrier_Loaded_HD (~7.8m 8x8 armored truck + 28-deg 5-Shahed open launch rack)."""
    mats, meta = _create_materials(bpy, UNIT_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Twin chassis rails + crossmembers + bumpers
    for sy in (-44.0, 44.0):
        m.box(0.0, sy, 84.0, 765.0, 14.0, 22.0, 2)
    for cx in (-350.0, -200.0, -50.0, 110.0, 250.0, 355.0):
        m.box(cx, 0.0, 84.0, 16.0, 96.0, 16.0, 2)
    m.box(384.0, 0.0, 76.0, 24.0, 246.0, 34.0, 2, bevel_w=2.0)
    for sy in (-88.0, 88.0):
        m.box(397.0, sy, 76.0, 4.0, 24.0, 14.0, 8)
    m.box(-385.0, 0.0, 76.0, 18.0, 244.0, 26.0, 2)

    # 8x8 heavy off-road wheels touching Z=0 (radius 56 cm)
    for ax in (245.0, 115.0, -145.0, -285.0):
        m.cyl_y(ax, -100.0, 100.0, 56.0, 9.0, 9.0, 8, 2)
        for side in (-1.0, 1.0):
            wy = side * 108.0
            m.cyl_y(ax, wy - 18.0, wy + 18.0, 56.0, 56.0, 56.0, 18, 5)
            m.cyl_y(ax, wy - 19.0, wy + 19.0, 56.0, 29.0, 29.0, 12, 0)
            m.cyl_y(ax, wy - 20.0, wy + 20.0, 56.0, 12.0, 12.0, 10, 3)

    # Kamaz/MAZ flat-nose armored cab
    m.box(272.0, 0.0, 160.0, 210.0, 246.0, 112.0, 0, bevel_w=2.0)
    m.frustum(262.0, 0.0, 215.0, 278.0, 195.0, 242.0, 176.0, 234.0, 0)
    m.box(382.0, 0.0, 138.0, 6.0, 142.0, 46.0, 2)
    for sy in (-56.0, 56.0):
        m.box(361.0, sy, 244.0, 8.0, 96.0, 46.0, 4, ry=-14.0)
    for side in (-1.0, 1.0):
        m.box(265.0, side * 123.5, 244.0, 110.0, 4.0, 42.0, 4)

    # Rear flatbed + 28-degree elevated open launcher rack + 5 docked Shahed-136 delta-wing drones!
    m.box(-120.0, 0.0, 104.0, 515.0, 248.0, 16.0, 2)
    piv = m.Vector((-335.0, 0.0, 114.0))
    m.cyl_y(-335.0, -110.0, 110.0, 114.0, 11.0, 11.0, 8, 3)
    xf_rack = m.Matrix.Translation(piv) @ m.Euler((0.0, math.radians(-28.0), 0.0), "XYZ").to_matrix().to_4x4()
    for side in (-1.0, 1.0):
        p_attach = xf_rack @ m.Vector((190.0, side * 68.0, 0.0))
        m.strut((-150.0, side * 68.0, 110.0), (p_attach.x, p_attach.y, p_attach.z), 6.0, 4.5, 8, 3)

    def rack_box(lx: float, ly: float, lz: float, sx: float, sy: float, sz: float, mat: int):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        xf = xf_rack @ m.Matrix.Translation((lx, ly, lz)) @ m.Matrix.Diagonal((sx, sy, sz, 1.0))
        m._tag(res["verts"], mat, xf, False)

    for side in (-1.0, 1.0):
        rack_box(155.0, side * 116.0, 8.0, 315.0, 12.0, 14.0, 2)
        rack_box(140.0, side * 123.0, 18.0, 275.0, 4.0, 16.0, 0)
        for px in (8.0, 155.0, 298.0):
            rack_box(px, side * 120.0, 48.0, 8.0, 7.0, 84.0, 2)
        rack_box(155.0, side * 120.0, 88.0, 300.0, 7.0, 7.0, 2)
    for cx in (8.0, 105.0, 205.0, 298.0):
        rack_box(cx, 0.0, 6.0, 12.0, 240.0, 10.0, 2)
    rack_box(-2.0, 0.0, 48.0, 8.0, 244.0, 84.0, 2)

    bays = [(158.0, -76.0, 26.0), (158.0, 0.0, 26.0), (158.0, 76.0, 26.0), (166.0, -39.0, 66.0), (166.0, 39.0, 66.0)]
    for bx, by, bz in bays:
        for ry_off in (-15.0, 15.0):
            rack_box(bx, by + ry_off, bz - 8.0, 278.0, 4.0, 5.5, 3)
        # Docked Shahed-136 delta-wing drone
        for x0, x1, r0, r1, dm in ((-72.0, 25.0, 7.5, 8.0, 6), (25.0, 76.0, 8.0, 1.8, 2)):
            p0 = xf_rack @ m.Vector((bx + x0, by, bz + 5.0))
            p1 = xf_rack @ m.Vector((bx + x1, by, bz + 5.0))
            m.strut((p0.x, p0.y, p0.z), (p1.x, p1.y, p1.z), r0, r1, 10, dm)
        for side in (-1.0, 1.0):
            w_pts = [
                (-66.0, side * 5.0, 1.5), (22.0, side * 5.0, 1.5), (-34.0, side * 36.0, 0.5), (-66.0, side * 36.0, 0.5),
                (-66.0, side * 5.0, -1.5), (22.0, side * 5.0, -1.5), (-34.0, side * 36.0, -1.5), (-66.0, side * 36.0, -1.5),
            ]
            wv = [m.bm.verts.new(xf_rack @ m.Vector((bx + px, by + py, bz + 5.0 + pz))) for px, py, pz in w_pts]
            faces = [(wv[3], wv[2], wv[1], wv[0]), (wv[4], wv[5], wv[6], wv[7])] if side < 0 else [(wv[0], wv[1], wv[2], wv[3]), (wv[7], wv[6], wv[5], wv[4])]
            for i in range(4):
                j = (i + 1) % 4
                faces.append((wv[i], wv[j], wv[j + 4], wv[i + 4]) if side < 0 else (wv[j + 4], wv[i + 4], wv[i], wv[j]))
            for fv in faces:
                try:
                    f = m.bm.faces.new(fv); f.material_index = 6
                except ValueError:
                    pass
            p_fin = xf_rack @ m.Vector((bx - 52.0, by + side * 35.5, bz + 10.0))
            res_f = m.bmesh.ops.create_cube(m.bm, size=1.0)
            m._tag(res_f["verts"], 6, m.Matrix.Translation(p_fin) @ xf_rack.to_3x3().to_4x4() @ m.Matrix.Diagonal((24.0, 2.0, 14.0, 1.0)), False)

    return m.finalize(bpy, "SM_WW3_Unit_DroneCarrier_Loaded_HD", mats, tile_cm=120.0), meta


def build_missile_mlrs_rocket(bpy, bmesh, Euler, Matrix, Vector):
    """18. SM_WW3_Missile_MLRS_Rocket (3.2m slim olive/white artillery rocket, +X fwd, centerline Z=0)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Length 320 cm (-160..+160), radius 11 cm
    m.loft_x([
        (-160.0,  8.0,  8.0, 0.0, 3),
        (-148.0, 11.0, 11.0, 0.0, 0),
        (  55.0, 11.0, 11.0, 0.0, 0),
        (  65.0, 11.0, 11.0, 0.0, 5),  # Yellow band
        (  77.0, 11.0, 11.0, 0.0, 4),  # Red warhead band
        (  90.0, 11.0, 11.0, 0.0, 1),  # White nose cone shoulder
        ( 125.0,  8.5,  8.5, 0.0, 1),
        ( 152.0,  3.5,  3.5, 0.0, 3),
        ( 160.0,  1.2,  1.2, 0.0, 3),
    ], segs=20)
    # 4 folding tail fins
    for ang in (45.0, 135.0, 225.0, 315.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        xf = m.Matrix.Rotation(math.radians(ang), 4, "X") @ m.Matrix.Translation((-134.0, 0.0, 17.5)) @ m.Matrix.Diagonal((38.0, 1.8, 16.0, 1.0))
        m._tag(res["verts"], 3, xf, False)
    m.cyl_x(-168.0, -158.0, 0.0, 0.0, 9.5, 7.0, 16, 3)

    return m.finalize(bpy, "SM_WW3_Missile_MLRS_Rocket", mats, tile_cm=80.0, center_xy=False, ground_z=False), meta


def build_missile_sam_interceptor(bpy, bmesh, Euler, Matrix, Vector):
    """19. SM_WW3_Missile_SAM_Interceptor (3.6m sleek white/grey supersonic SAM/Tamir, +X fwd)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Length 360 cm (-180..+180), radius 10 cm
    m.loft_x([
        (-180.0,  8.5,  8.5, 0.0, 3),
        (-168.0, 10.5, 10.5, 0.0, 1),
        (  90.0, 10.5, 10.5, 0.0, 1),
        ( 104.0, 10.5, 10.5, 0.0, 5),
        ( 118.0, 10.5, 10.5, 0.0, 1),
        ( 146.0,  8.5,  8.5, 0.0, 6),  # Dark seeker dome
        ( 170.0,  4.8,  4.8, 0.0, 6),
        ( 180.0,  1.2,  1.2, 0.0, 6),
    ], segs=20)
    # 4 mid-body dorsal/lateral aerodynamic strakes + 4 cruciform tail fins + 4 forward canards
    for ang in (45.0, 135.0, 225.0, 315.0):
        rot = m.Matrix.Rotation(math.radians(ang), 4, "X")
        for lx, sx, sz, z_off, mat_f in ((0.0, 118.0, 9.0, 13.5, 1), (-152.0, 42.0, 22.0, 19.5, 3), (118.0, 20.0, 12.0, 14.5, 3)):
            res = m.bmesh.ops.create_cube(m.bm, size=1.0)
            m._tag(res["verts"], mat_f, rot @ m.Matrix.Translation((lx, 0.0, z_off)) @ m.Matrix.Diagonal((sx, 1.8, sz, 1.0)), False)
    m.cyl_x(-188.0, -178.0, 0.0, 0.0, 9.5, 7.5, 16, 3)

    return m.finalize(bpy, "SM_WW3_Missile_SAM_Interceptor", mats, tile_cm=80.0, center_xy=False, ground_z=False), meta


def build_missile_torpedo(bpy, bmesh, Euler, Matrix, Vector):
    """20. SM_WW3_Missile_Torpedo (4.5m heavy naval torpedo w/ acoustic dome, shroud & twin props, +X fwd)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Length 450 cm (-225..+225), radius 24 cm (533mm heavyweight torpedo!)
    m.loft_x([
        (-218.0,  9.0,  9.0, 0.0, 3),
        (-182.0, 23.0, 23.0, 0.0, 2),
        (-155.0, 26.5, 26.5, 0.0, 2),
        ( 115.0, 26.5, 26.5, 0.0, 2),
        ( 135.0, 26.5, 26.5, 0.0, 4),  # Red warhead band
        ( 155.0, 26.5, 26.5, 0.0, 2),
        ( 185.0, 24.0, 24.0, 0.0, 6),  # Acoustic dome nose
        ( 212.0, 14.5, 14.5, 0.0, 6),
        ( 225.0,  3.5,  3.5, 0.0, 6),
    ], segs=24)

    # Tail stabilizer shroud ring + 4 cruciform fins + contra-rotating twin propellers
    for ang in (0.0, 90.0, 180.0, 270.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        xf = m.Matrix.Rotation(math.radians(ang), 4, "X") @ m.Matrix.Translation((-196.0, 0.0, 19.0)) @ m.Matrix.Diagonal((26.0, 2.5, 20.0, 1.0))
        m._tag(res["verts"], 3, xf, False)
    # Shroud ring segments
    for i in range(16):
        a = (2.0 * math.pi * i) / 16.0
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        xf = m.Matrix.Rotation(a, 4, "X") @ m.Matrix.Translation((-196.0, 0.0, 25.0)) @ m.Matrix.Diagonal((24.0, 11.0, 2.5, 1.0))
        m._tag(res["verts"], 3, xf, False)
    m.propeller(-220.0, 0.0, 0.0, 5, 21.0, 5.5, 3, 2, axis="X", pitch_deg=26.0)
    m.propeller(-230.0, 0.0, 0.0, 5, 19.0, 5.0, 3, 2, axis="X", pitch_deg=-26.0)

    return m.finalize(bpy, "SM_WW3_Missile_Torpedo", mats, tile_cm=90.0, center_xy=False, ground_z=False), meta


def build_missile_aerial_bomb(bpy, bmesh, Euler, Matrix, Vector):
    """21. SM_WW3_Missile_AerialBomb (2.6m JDAM/Mk-82 guided bomb, +X fwd)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Length 260 cm (-130..+130), max radius 18 cm
    m.loft_x([
        (-130.0, 11.0, 11.0, 0.0, 3),  # JDAM tail actuator cone
        (- 95.0, 14.5, 14.5, 0.0, 0),
        (- 40.0, 18.0, 18.0, 0.0, 0),
        (  55.0, 18.0, 18.0, 0.0, 0),
        (  68.0, 18.0, 18.0, 0.0, 5),  # Yellow explosive band
        (  80.0, 18.0, 18.0, 0.0, 0),
        ( 108.0, 12.5, 12.5, 0.0, 6),  # Guided nose seeker / fuze
        ( 130.0,  3.5,  3.5, 0.0, 3),
    ], segs=20)
    # JDAM mid-body strake kit & 4 guided tail fins
    for ang in (45.0, 135.0, 225.0, 315.0):
        rot = m.Matrix.Rotation(math.radians(ang), 4, "X")
        for lx, sx, sz, z_off, mat_f in ((-5.0, 96.0, 9.0, 20.5, 0), (-112.0, 34.0, 18.0, 20.0, 3)):
            res = m.bmesh.ops.create_cube(m.bm, size=1.0)
            m._tag(res["verts"], mat_f, rot @ m.Matrix.Translation((lx, 0.0, z_off)) @ m.Matrix.Diagonal((sx, 2.0, sz, 1.0)), False)
    # Top suspension lugs
    for lx in (-22.0, 18.0):
        m.box(lx, 0.0, 20.0, 6.0, 4.0, 6.0, 3)

    return m.finalize(bpy, "SM_WW3_Missile_AerialBomb", mats, tile_cm=70.0, center_xy=False, ground_z=False), meta


def build_weapon_rpg(bpy, bmesh, Euler, Matrix, Vector):
    """22. SM_WW3_Weapon_RPG (1.15m RPG-7 launcher w/ PG-7V warhead, pivot at grip (0,0,0), +X fwd)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Trigger pistol grip centered at (0, 0, 0), barrel tube along Z = +11 cm, X = -58..+35 cm
    m.box(0.0, 0.0, 2.0, 4.2, 3.2, 13.0, 7, ry=-12.0)  # Pistol grip at origin!
    m.box(3.5, 0.0, 5.5, 4.5, 1.2, 4.0, 3)              # Trigger guard
    m.box(16.0, 0.0, 3.5, 3.6, 2.8, 9.0, 7, ry=-8.0)    # Foregrip

    # Steel launch tube + wooden heatshield + flared venturi exhaust cone at -X
    m.cyl_x(-38.0, 34.0, 0.0, 11.5, 2.4, 2.4, 14, 3)
    m.cyl_x(-26.0, 10.0, 0.0, 11.5, 3.3, 3.3, 14, 7)    # Wooden heatshield
    m.cyl_x(-58.0, -38.0, 0.0, 11.5, 4.6, 2.5, 14, 3)   # Flared exhaust cone
    m.cyl_x(34.0, 42.0, 0.0, 11.5, 2.7, 2.7, 14, 3)

    # PG-7V olive-green HEAT warhead protruding from +X muzzle (overall X = -58..+57 => 1.15m!)
    m.loft_x([
        (34.0, 1.6, 1.6, 11.5, 3),
        (39.0, 4.8, 4.8, 11.5, 0),
        (47.0, 4.8, 4.8, 11.5, 0),
        (54.0, 2.0, 2.0, 11.5, 3),
        (58.0, 0.7, 0.7, 11.5, 3),
    ], segs=14)
    # Iron sight post & optical PGO-7 scope mount on left side
    m.box(32.0, 0.0, 16.0, 2.5, 1.4, 5.5, 3)
    m.box(6.0, 4.2, 15.5, 10.0, 3.0, 6.0, 3)
    m.cyl_x(-4.0, 14.0, 5.0, 17.5, 2.2, 2.4, 10, 3)

    return m.finalize(bpy, "SM_WW3_Weapon_RPG", mats, tile_cm=40.0, center_xy=False, ground_z=False), meta


def build_weapon_sniper_rifle(bpy, bmesh, Euler, Matrix, Vector):
    """23. SM_WW3_Weapon_SniperRifle (1.35m bolt-action sniper w/ scope & bipod, pivot at grip (0,0,0), +X fwd)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Pistol grip at (0, 0, 0), buttstock to -34 cm, barrel + muzzle brake to +101 cm => 1.35m!
    m.box(0.0, 0.0, 1.5, 4.0, 3.0, 11.5, 8, ry=-15.0)  # Pistol grip at origin!
    m.box(4.5, 0.0, 5.0, 4.5, 1.4, 3.5, 3)              # Trigger guard
    # Tactical receiver & stock
    m.box(12.0, 0.0, 10.5, 34.0, 4.0, 6.5, 3)
    m.box(-17.0, 0.0, 10.0, 34.0, 3.4, 8.5, 8)          # Buttstock + cheek riser
    m.box(-34.0, 0.0, 9.5, 3.0, 3.6, 12.0, 8)           # Buttpad
    m.box(13.0, 0.0, 4.5, 8.5, 2.8, 7.5, 3)             # Box magazine
    m.box(38.0, 0.0, 10.0, 36.0, 3.8, 5.2, 8)           # Handguard chassis

    # Long free-floating heavy barrel + fluted muzzle brake (X = +28..+101 cm)
    m.cyl_x(28.0, 93.0, 0.0, 11.8, 1.4, 1.2, 12, 3)
    m.box(97.0, 0.0, 11.8, 8.5, 3.2, 3.2, 3)

    # Magnified tactical scope + rings on Picatinny rail
    m.box(14.0, 0.0, 14.5, 26.0, 2.4, 1.8, 3)
    for rx in (5.0, 21.0):
        m.box(rx, 0.0, 17.5, 2.6, 3.4, 5.0, 3)
    m.cyl_x(-3.0, 27.0, 0.0, 19.5, 2.5, 2.2, 12, 3)
    m.cyl_x(27.0, 34.0, 0.0, 19.5, 2.2, 3.2, 12, 3)     # Objective bell
    m.cyl_x(-9.0, -3.0, 0.0, 19.5, 2.8, 2.4, 12, 3)     # Eyepiece

    # Deployed front bipod legs
    for sy in (-1.0, 1.0):
        m.strut((54.0, sy * 1.5, 7.5), (56.0, sy * 12.0, -10.0), 1.0, 0.9, 6, 3)

    return m.finalize(bpy, "SM_WW3_Weapon_SniperRifle", mats, tile_cm=40.0, center_xy=False, ground_z=False), meta


def build_weapon_mortar_tube(bpy, bmesh, Euler, Matrix, Vector):
    """24. SM_WW3_Weapon_MortarTube (1.1m 81mm mortar tube + bipod + circular baseplate, Z=0 at baseplate)."""
    mats, meta = _create_materials(bpy, MISSILE_WEAPON_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    # Heavy circular ribbed baseplate resting at Z=0
    m.cyl_z(-22.0, 0.0, 4.0, 28.0, 26.0, 8.0, 18, 3)
    for ang in (0.0, 60.0, 120.0):
        m.box(-22.0, 0.0, 8.0, 48.0, 4.0, 4.0, 3, rz=ang)
    m.sphere(-22.0, 0.0, 9.0, 7.0, 10, 8, 3)  # Ball socket

    # Angled 81mm mortar barrel (~60 deg elevation toward +X, ~1.1m long!)
    p0 = (-22.0, 0.0, 10.0)
    p1 = (32.0, 0.0, 106.0)
    m.strut(p0, p1, 4.8, 4.6, 16, 0)
    m.strut((30.0, 0.0, 102.0), (33.5, 0.0, 109.0), 5.6, 5.4, 16, 3)  # Muzzle collar

    # Elevation/traverse screw collar & splayed bipod legs touching Z=0
    mid = (7.0, 0.0, 62.0)
    m.cyl_z(mid[0], 0.0, mid[2], 6.2, 6.2, 10.0, 12, 3, ry=30.0)
    for sy in (-1.0, 1.0):
        m.strut((14.0, 0.0, 56.0), (36.0, sy * 34.0, 3.0), 2.2, 1.8, 8, 3)
        m.box(36.0, sy * 34.0, 2.0, 8.0, 8.0, 4.0, 3)
    # Cross-stay rod + elevation crank wheel + optical sight unit
    m.strut((26.0, -18.0, 28.0), (26.0, 18.0, 28.0), 1.4, 1.4, 8, 3)
    m.box(12.0, 8.0, 68.0, 8.0, 6.0, 10.0, 3)

    return m.finalize(bpy, "SM_WW3_Weapon_MortarTube", mats, tile_cm=50.0, center_xy=True, ground_z=True), meta


def build_prop_waving_flag_banner(bpy, bmesh, Euler, Matrix, Vector):
    """
    25. SM_WW3_Prop_WavingFlagBanner (1.8m wide x 1.1m tall cloth flag mesh).
    Pivot at hoist edge X=0, Z in [0..1.1m], clean planar UVs spanning U=[0..1], V=[0..1]
    on both front (-Y) and back (+Y) faces so any T_Flag_<CODE> displays crisp & unmirrored.
    """
    mats, meta = _create_materials(bpy, FLAG_MATS)
    m = Wave7Modeler(bmesh, Euler, Matrix, Vector)

    W, H = 180.0, 110.0  # 1.8m wide x 1.1m tall
    nx, nz = 24, 14
    half_t = 0.45

    def wave_y(x: float, z: float) -> float:
        u = x / W
        v = z / H
        env = math.pow(u, 1.25)
        return env * (6.2 * math.sin(u * 2.4 * math.pi - v * 0.55) + 2.2 * math.sin(u * 4.5 * math.pi + v * 1.1))

    front_grid: List[List] = []
    back_grid: List[List] = []
    for ix in range(nx + 1):
        x = W * (ix / nx)
        col_f, col_b = [], []
        for iz in range(nz + 1):
            z = H * (iz / nz)
            wy = wave_y(x, z)
            col_f.append(m.bm.verts.new((x, wy - half_t, z)))
            col_b.append(m.bm.verts.new((x, wy + half_t, z)))
        front_grid.append(col_f)
        back_grid.append(col_b)

    # Front (-Y) and Back (+Y) faces
    for ix in range(nx):
        for iz in range(nz):
            f1 = m.bm.faces.new((front_grid[ix][iz], front_grid[ix + 1][iz], front_grid[ix + 1][iz + 1], front_grid[ix][iz + 1]))
            f1.material_index = 0
            f1.smooth = True
            f2 = m.bm.faces.new((back_grid[ix][iz + 1], back_grid[ix + 1][iz + 1], back_grid[ix + 1][iz], back_grid[ix][iz]))
            f2.material_index = 0
            f2.smooth = True

    # Thin stitched perimeter hem edges
    for ix in range(nx):
        # Bottom (iz=0) and Top (iz=nz)
        fb = m.bm.faces.new((back_grid[ix][0], back_grid[ix + 1][0], front_grid[ix + 1][0], front_grid[ix][0]))
        fb.material_index = 0
        ft = m.bm.faces.new((front_grid[ix][nz], front_grid[ix + 1][nz], back_grid[ix + 1][nz], back_grid[ix][nz]))
        ft.material_index = 0
    for iz in range(nz):
        # Hoist (ix=0) and Fly (ix=nx)
        fh = m.bm.faces.new((front_grid[0][iz], front_grid[0][iz + 1], back_grid[0][iz + 1], back_grid[0][iz]))
        fh.material_index = 0
        ff = m.bm.faces.new((back_grid[nx][iz], back_grid[nx][iz + 1], front_grid[nx][iz + 1], front_grid[nx][iz]))
        ff.material_index = 0

    def flag_planar_uvs(bm) -> None:
        uv_layer = bm.loops.layers.uv.get("UVMap") or bm.loops.layers.uv.new("UVMap")
        for f in bm.faces:
            for loop in f.loops:
                co = loop.vert.co
                u = min(1.0, max(0.0, co.x / W))
                v = min(1.0, max(0.0, co.z / H))
                loop[uv_layer].uv = (u, v)

    obj = m.finalize(
        bpy, "SM_WW3_Prop_WavingFlagBanner", mats,
        center_xy=False, ground_z=False, custom_uv_fn=flag_planar_uvs,
    )
    return obj, meta


# ==============================================================================
# Studio EEVEE Renderer & Contact Sheet Compositor (No external PIL needed)
# ==============================================================================
def render_studio_preview(bpy, Matrix, Vector, obj, png_path: Path, show_floor: bool = True, az_deg: float = -42.0) -> None:
    png_path.parent.mkdir(parents=True, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 480
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(png_path)
    scene.view_settings.view_transform = (
        "AgX" if "AgX" in [i.identifier for i in scene.view_settings.bl_rna.properties["view_transform"].enum_items]
        else "Standard"
    )
    scene.view_settings.exposure = -0.25

    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.055, 0.065, 0.082, 1.0)
        bg.inputs["Strength"].default_value = 0.55

    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    min_v = Vector((min(c.x for c in corners), min(c.y for c in corners), min(c.z for c in corners)))
    max_v = Vector((max(c.x for c in corners), max(c.y for c in corners), max(c.z for c in corners)))
    center = 0.5 * (min_v + max_v)
    ext = max_v - min_v
    radius = max(0.18, ext.length * 0.5)

    if show_floor:
        bpy.ops.mesh.primitive_plane_add(size=radius * 8.0, location=(center.x, center.y, min_v.z - 0.004))
        floor = bpy.context.active_object
        fmat = bpy.data.materials.new("StudioFloor")
        fmat.use_nodes = True
        fbsdf = fmat.node_tree.nodes.get("Principled BSDF")
        if fbsdf:
            fbsdf.inputs["Base Color"].default_value = (0.085, 0.095, 0.112, 1.0)
            fbsdf.inputs["Roughness"].default_value = 0.85
        floor.data.materials.append(fmat)

    def add_area(name: str, loc: Vector, energy: float, color: Tuple[float, float, float], size: float):
        ldata = bpy.data.lights.new(name=name, type="AREA")
        ldata.energy = energy
        ldata.color = color
        ldata.size = size
        lobj = bpy.data.objects.new(name, ldata)
        bpy.context.collection.objects.link(lobj)
        lobj.location = loc
        lobj.rotation_euler = (center - loc).normalized().to_track_quat("-Z", "Y").to_euler()

    d = radius * 3.0
    add_area("KeyLight",  center + Vector(( 0.85 * d, -0.95 * d,  1.15 * d)), energy=14.0 * d * d, color=(1.0, 0.97, 0.92), size=radius * 1.4)
    add_area("FillLight", center + Vector((-0.75 * d,  1.00 * d,  0.55 * d)), energy=6.0 * d * d,  color=(0.76, 0.87, 1.0), size=radius * 1.8)
    add_area("RimLight",  center + Vector((-1.05 * d, -0.45 * d,  0.90 * d)), energy=9.5 * d * d,  color=(0.95, 0.98, 1.0), size=radius * 1.2)

    az = math.radians(az_deg)
    el = math.radians(24.0)
    cam_dir = Vector((math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)))
    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 50.0
    cam_data.clip_start = 0.01
    cam_data.clip_end = 500.0
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    # Iteratively fit exact perspective frustum (50mm lens, 36x27mm sensor) to bounding box corners
    look_quat = (-cam_dir).to_track_quat("-Z", "Y")
    rot_m4 = look_quat.to_matrix().to_4x4()
    dist = max(0.35, radius * 3.0)
    for _ in range(4):
        loc = center + cam_dir * dist
        cam_inv = (Matrix.Translation(loc) @ rot_m4).inverted()
        cam_pts = [cam_inv @ c for c in corners]
        max_rx = max(abs(p.x) / max(0.05, -p.z) for p in cam_pts)
        max_ry = max(abs(p.y) / max(0.05, -p.z) for p in cam_pts)
        scale_f = max(max_rx / (0.36 * 0.80), max_ry / (0.27 * 0.80))
        dist = max(0.25, dist * scale_f)
    cam_obj.location = center + cam_dir * dist
    cam_obj.rotation_euler = look_quat.to_euler()

    bpy.ops.render.render(write_still=True)


# Compact 3x5 bitmap font for contact-sheet labels
_FONT_3X5: Dict[str, Tuple[str, ...]] = {
    "A": ("010", "101", "111", "101", "101"), "B": ("110", "101", "110", "101", "110"),
    "C": ("011", "100", "100", "100", "011"), "D": ("110", "101", "101", "101", "110"),
    "E": ("111", "100", "110", "100", "111"), "F": ("111", "100", "110", "100", "100"),
    "G": ("011", "100", "101", "101", "011"), "H": ("101", "101", "111", "101", "101"),
    "I": ("111", "010", "010", "010", "111"), "J": ("001", "001", "001", "101", "010"),
    "K": ("101", "101", "110", "101", "101"), "L": ("100", "100", "100", "100", "111"),
    "M": ("101", "111", "111", "101", "101"), "N": ("101", "111", "111", "111", "101"),
    "O": ("010", "101", "101", "101", "010"), "P": ("110", "101", "110", "100", "100"),
    "Q": ("010", "101", "101", "111", "011"), "R": ("110", "101", "110", "101", "101"),
    "S": ("011", "100", "010", "001", "110"), "T": ("111", "010", "010", "010", "010"),
    "U": ("101", "101", "101", "101", "111"), "V": ("101", "101", "101", "101", "010"),
    "W": ("101", "101", "111", "111", "101"), "X": ("101", "101", "010", "101", "101"),
    "Y": ("101", "101", "010", "010", "010"), "Z": ("111", "001", "010", "100", "111"),
    "0": ("111", "101", "101", "101", "111"), "1": ("010", "110", "010", "010", "111"),
    "2": ("110", "001", "010", "100", "111"), "3": ("110", "001", "010", "001", "110"),
    "4": ("101", "101", "111", "001", "001"), "5": ("111", "100", "110", "001", "110"),
    "6": ("011", "100", "111", "101", "111"), "7": ("111", "001", "010", "010", "010"),
    "8": ("111", "101", "111", "101", "111"), "9": ("111", "101", "111", "001", "110"),
    "_": ("000", "000", "000", "000", "111"), "-": ("000", "000", "111", "000", "000"),
    ".": ("000", "000", "000", "000", "010"), " ": ("000", "000", "000", "000", "000"),
}


def _draw_label_np(canvas, text: str, x0: int, y_top: int, scale: int = 3) -> None:
    """Draw crisp white text onto a bottom-up RGBA float32 numpy array."""
    ch_h = canvas.shape[0]
    x = x0
    for ch in text.upper():
        glyph = _FONT_3X5.get(ch, _FONT_3X5[" "])
        for row_idx, row_str in enumerate(glyph):
            for col_idx, bit in enumerate(row_str):
                if bit == "1":
                    py = ch_h - 1 - (y_top + row_idx * scale)
                    px = x + col_idx * scale
                    y1 = max(0, py - scale + 1)
                    y2 = min(ch_h, py + 1)
                    x1 = max(0, px)
                    x2 = min(canvas.shape[1], px + scale)
                    canvas[y1:y2, x1:x2, :] = (0.94, 0.96, 0.98, 1.0)
        x += 4 * scale


def compose_contact_sheet(bpy, tiles: Sequence[Tuple[str, Path]], out_png: Path, cols: int = 4, start_num: int = 1) -> None:
    import numpy as np

    if not tiles:
        return
    tw, th = 640, 480
    rows = (len(tiles) + cols - 1) // cols
    sheet_w, sheet_h = cols * tw, rows * th
    canvas = np.zeros((sheet_h, sheet_w, 4), dtype=np.float32)
    canvas[:, :, :] = (0.04, 0.048, 0.06, 1.0)

    for idx, (label, p_path) in enumerate(tiles):
        if not p_path.is_file():
            continue
        img = bpy.data.images.load(str(p_path), check_existing=False)
        img.colorspace_settings.name = "sRGB"
        arr = np.array(img.pixels[:], dtype=np.float32).reshape((th, tw, 4))
        bpy.data.images.remove(img)

        r = idx // cols
        c = idx % cols
        # Bottom-up row index in Blender image space
        by0 = (rows - 1 - r) * th
        bx0 = c * tw
        canvas[by0 : by0 + th, bx0 : bx0 + tw, :] = arr

        # Dark label bar along top of tile + crisp text
        bar_h = 30
        canvas[by0 + th - bar_h : by0 + th, bx0 : bx0 + tw, :] = (0.03, 0.035, 0.045, 0.92)
        y_top_global = r * th + 8
        _draw_label_np(canvas, f"{start_num + idx:02d} {label}", bx0 + 12, y_top_global, scale=3)

    _clear_scene(bpy)
    out_img = bpy.data.images.new(out_png.stem, width=sheet_w, height=sheet_h, alpha=True, float_buffer=False)
    out_img.colorspace_settings.name = "sRGB"
    out_img.pixels.foreach_set(canvas.ravel())
    out_img.filepath_raw = str(out_png)
    out_img.file_format = "PNG"
    out_img.save()
    bpy.data.images.remove(out_img)


# ==============================================================================
# Asset Registry & Main Entrypoint
# ==============================================================================
ASSET_SPECS: List[Tuple[str, str, Callable, bool]] = [
    # A. Regional Multi-Tier Settlement Architecture & Street Life (1 - 13)
    ("SM_WW3_Arch_NabatiehMidrise",       "/Game/Assets/Neighborhoods/SM_WW3_Arch_NabatiehMidrise",       build_arch_nabatieh_midrise,      True),
    ("SM_WW3_Arch_NabatiehSouq",          "/Game/Assets/Neighborhoods/SM_WW3_Arch_NabatiehSouq",          build_arch_nabatieh_souq,         True),
    ("SM_WW3_Arch_LevantSuburbHome",      "/Game/Assets/Neighborhoods/SM_WW3_Arch_LevantSuburbHome",      build_arch_levant_suburb_home,    True),
    ("SM_WW3_Arch_LevantHamletCottage",   "/Game/Assets/Neighborhoods/SM_WW3_Arch_LevantHamletCottage",   build_arch_levant_hamlet_cottage, True),
    ("SM_WW3_Arch_EuroCityBlock",         "/Game/Assets/Neighborhoods/SM_WW3_Arch_EuroCityBlock",         build_arch_euro_city_block,       True),
    ("SM_WW3_Arch_EuroSuburbHome",        "/Game/Assets/Neighborhoods/SM_WW3_Arch_EuroSuburbHome",        build_arch_euro_suburb_home,      True),
    ("SM_WW3_Arch_EastEuroPanelBlock",    "/Game/Assets/Neighborhoods/SM_WW3_Arch_EastEuroPanelBlock",    build_arch_east_euro_panel_block, True),
    ("SM_WW3_Arch_EastAsiaShophouse",     "/Game/Assets/Neighborhoods/SM_WW3_Arch_EastAsiaShophouse",     build_arch_east_asia_shophouse,   True),
    ("SM_WW3_Arch_RuralBarnHamlet",       "/Game/Assets/Neighborhoods/SM_WW3_Arch_RuralBarnHamlet",       build_arch_rural_barn_hamlet,     True),
    ("SM_WW3_Prop_SidewalkPlazaTile",     "/Game/Assets/StreetProps/SM_WW3_Prop_SidewalkPlazaTile",       build_prop_sidewalk_plaza_tile,   True),
    ("SM_WW3_Prop_MarketStall",           "/Game/Assets/StreetProps/SM_WW3_Prop_MarketStall",             build_prop_market_stall,          True),
    ("SM_WW3_Prop_TownFountainPlaza",     "/Game/Assets/StreetProps/SM_WW3_Prop_TownFountainPlaza",       build_prop_town_fountain_plaza,   True),
    ("SM_WW3_Prop_BenchStreetTree",       "/Game/Assets/StreetProps/SM_WW3_Prop_BenchStreetTree",         build_prop_bench_street_tree,     True),
    # B. Missing Distinct Units, Missiles, Infantry Role Weapons & Flag (14 - 25)
    ("SM_WW3_Unit_TransportHeli_HD",      "/Game/Assets/Wave7/SM_WW3_Unit_TransportHeli_HD",              build_unit_transport_heli,        True),
    ("SM_WW3_Unit_HeavyLiftHeli_HD",      "/Game/Assets/Wave7/SM_WW3_Unit_HeavyLiftHeli_HD",              build_unit_heavy_lift_heli,       True),
    ("SM_WW3_Unit_AC130_Gunship_HD",      "/Game/Assets/Wave7/SM_WW3_Unit_AC130_Gunship_HD",              build_unit_ac130_gunship,         True),
    ("SM_WW3_Unit_DroneCarrier_Loaded_HD","/Game/Assets/Wave7/SM_WW3_Unit_DroneCarrier_Loaded_HD",        build_unit_drone_carrier_loaded,  True),
    ("SM_WW3_Missile_MLRS_Rocket",        "/Game/Assets/Wave7/SM_WW3_Missile_MLRS_Rocket",                build_missile_mlrs_rocket,        False),
    ("SM_WW3_Missile_SAM_Interceptor",    "/Game/Assets/Wave7/SM_WW3_Missile_SAM_Interceptor",            build_missile_sam_interceptor,    False),
    ("SM_WW3_Missile_Torpedo",            "/Game/Assets/Wave7/SM_WW3_Missile_Torpedo",                    build_missile_torpedo,            False),
    ("SM_WW3_Missile_AerialBomb",         "/Game/Assets/Wave7/SM_WW3_Missile_AerialBomb",                build_missile_aerial_bomb,        False),
    ("SM_WW3_Weapon_RPG",                 "/Game/Assets/Weapons/SM_WW3_Weapon_RPG",                       build_weapon_rpg,                 False),
    ("SM_WW3_Weapon_SniperRifle",         "/Game/Assets/Weapons/SM_WW3_Weapon_SniperRifle",               build_weapon_sniper_rifle,        False),
    ("SM_WW3_Weapon_MortarTube",          "/Game/Assets/Weapons/SM_WW3_Weapon_MortarTube",                build_weapon_mortar_tube,         True),
    ("SM_WW3_Prop_WavingFlagBanner",      "/Game/Assets/StreetProps/SM_WW3_Prop_WavingFlagBanner",        build_prop_waving_flag_banner,    False),
]


def build_all(out_dir: Path, skip_renders: bool = False) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    renders_dir = out_dir / "_renders"

    results: List[Dict[str, object]] = []
    sheet1_tiles: List[Tuple[str, Path]] = []
    sheet2_tiles: List[Tuple[str, Path]] = []

    for idx, (stem, ue5_path, fn, show_floor) in enumerate(ASSET_SPECS):
        _clear_scene(bpy)
        obj, mat_meta = fn(bpy, bmesh, Euler, Matrix, Vector)
        glb_path = out_dir / f"{stem}.glb"
        size_bytes = export_glb(bpy, obj, glb_path)

        corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
        bmin = [round(min(c[i] for c in corners), 3) for i in range(3)]
        bmax = [round(max(c[i] for c in corners), 3) for i in range(3)]
        dims = [round(bmax[i] - bmin[i], 3) for i in range(3)]

        render_path = renders_dir / f"{stem}.png"
        if not skip_renders:
            az_deg = 48.0 if stem == "SM_WW3_Unit_AC130_Gunship_HD" else -42.0
            render_studio_preview(bpy, Matrix, Vector, obj, render_path, show_floor=show_floor, az_deg=az_deg)
            short_label = stem.replace("SM_WW3_", "")
            if idx < 13:
                sheet1_tiles.append((short_label, render_path))
            else:
                sheet2_tiles.append((short_label, render_path))

        info = {
            "name": stem,
            "glb_path": str(glb_path),
            "ue5_target_path": ue5_path,
            "bytes": size_bytes,
            "verts": len(obj.data.vertices),
            "faces": len(obj.data.polygons),
            "bounds_min_m": bmin,
            "bounds_max_m": bmax,
            "dims_m": dims,
            "materials": mat_meta,
            "uv_layers": [u.name for u in obj.data.uv_layers],
        }
        results.append(info)
        print(
            f"  [{idx + 1:02d}/25] {stem:36s} -> {size_bytes:7,d} B | "
            f"{info['verts']:5d}v/{info['faces']:5d}f | dims={dims}m"
        )

    sheet1_path = out_dir / "wave7_models_preview_1.png"
    sheet2_path = out_dir / "wave7_models_preview_2.png"
    if not skip_renders:
        compose_contact_sheet(bpy, sheet1_tiles, sheet1_path, cols=4, start_num=1)
        compose_contact_sheet(bpy, sheet2_tiles, sheet2_path, cols=4, start_num=14)

    too_small = [r for r in results if int(r["bytes"]) <= 2048]
    elapsed = round(time.perf_counter() - t0, 2)
    manifest = {
        "status": "OK" if len(results) == 25 and not too_small else "ERROR",
        "out_dir": str(out_dir),
        "preview_sheets": [str(sheet1_path), str(sheet2_path)] if not skip_renders else [],
        "elapsed_sec": elapsed,
        "count": len(results),
        "assets": results,
    }
    manifest_path = out_dir / "wave7_models_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[Wave7Models] Built {len(results)}/25 GLBs in {elapsed}s -> {manifest_path}")
    if manifest["status"] != "OK":
        raise RuntimeError(f"Wave 7 validation failed (too small: {too_small})")
    return manifest


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), skip_renders=args.skip_renders)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
