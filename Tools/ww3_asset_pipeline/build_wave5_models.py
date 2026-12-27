#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 5 High-Detail Military & Real-World Landmark PBR 3D Assets (Blender 5.3.1)
=================================================================================================
Builds 8 high-detail multi-material PBR `.glb` assets (+X forward, +Z up, meters in GLB) into:
  C:\\WW3_Build\\_Staging\\Wave5Assets\\glb\\

Writes manifest:
  C:\\WW3_Build\\_Staging\\Wave5Assets\\wave5_models_manifest.json

Renders 8 clean 800x600 EEVEE studio 3/4 preview PNGs into:
  C:\\Users\\abdul\\.gemini\\antigravity\\brain\\817a8dad-bbf9-4201-8509-bf594b0b71c8\\scratch\\wave5_previews\\

Assets:
  1. SM_WW3_MissileSilo_Base.glb     (~16m x 16m x 5.5m, octagonal bunker + recessed r=2.6m shaft)
  2. SM_WW3_MissileSilo_DoorL.glb    (2.9m x 5.8m x 0.45m, origin (0,0,0), Z=2.45m, slides -Y 260cm)
  3. SM_WW3_MissileSilo_DoorR.glb    (2.9m x 5.8m x 0.45m, origin (0,0,0), Z=2.45m, slides +Y 260cm)
  4. SM_WW3_Unit_DroneCarrier_HD.glb (~7.8m x 2.6m x 3.2m, 8x8 armored truck + 28 deg 5-bay Shahed rack)
  5. SM_WW3_LM_NabiSalimShrine.glb   (~12m x 10m x 9.5m, Maqam Nabi Salim triple-arch shrine + ribbed dome)
  6. SM_WW3_LM_ArabSalimMosque.glb   (~16m x 14m x 22m, South Lebanese mosque + colonnade + octagonal minaret)
  7. SM_WW3_LM_LebaneseVilla.glb     (~11m x 9m x 8.5m, Levantine stone villa + triple-arch loggia + terracotta roof)
  8. SM_WW3_LM_MleetaLookout.glb     (~15m x 12m x 6.5m, Mleeta terraced limestone lookout + recessed bunker + mast)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python C:\\WW3_Build\\Tools\\ww3_asset_pipeline\\build_wave5_models.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_GLB_DIR = Path(r"C:\WW3_Build\_Staging\Wave5Assets\glb")
DEFAULT_PREVIEW_DIR = Path(
    r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\wave5_previews"
)
DEFAULT_MANIFEST_PATH = Path(r"C:\WW3_Build\_Staging\Wave5Assets\wave5_models_manifest.json")

# (name, base_color_rgba, metallic, roughness, specular, emissive_rgb, emissive_strength)
MatDef = Tuple[str, Tuple[float, float, float, float], float, float, float, Tuple[float, float, float], float]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Build Wave 5 Military & Landmark GLBs and studio previews.")
    parser.add_argument("--glb-dir", default=str(DEFAULT_GLB_DIR), help="Output directory for GLBs.")
    parser.add_argument("--preview-dir", default=str(DEFAULT_PREVIEW_DIR), help="Output directory for preview PNGs.")
    parser.add_argument("--manifest", default=str(DEFAULT_MANIFEST_PATH), help="Output JSON manifest path.")
    parser.add_argument("--skip-renders", action="store_true", help="Skip studio PNG renders.")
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


def apply_metric_box_uvs(bm, tile_cm: float = 100.0, uv_name: str = "UVMap") -> None:
    uv_layer = bm.loops.layers.uv.get(uv_name) or bm.loops.layers.uv.new(uv_name)
    inv = 1.0 / max(tile_cm, 1e-3)
    for f in bm.faces:
        n = f.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            co = loop.vert.co
            if az >= ax and az >= ay:
                loop[uv_layer].uv = (co.x * inv, co.y * inv)
            elif ax >= ay:
                loop[uv_layer].uv = (co.y * inv, co.z * inv)
            else:
                loop[uv_layer].uv = (co.x * inv, co.z * inv)


class Wave5Modeler:
    """Centimeter-space procedural bmesh builder with architectural & mechanical primitives."""

    def __init__(self, bmesh, Euler, Matrix, Vector):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.Vector = Vector
        self.bm = bmesh.new()

    def _xform(self, cx: float, cy: float, cz: float, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0):
        rot = self.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
        return self.Matrix.Translation((cx, cy, cz)) @ rot

    def _tag_verts(self, verts, mat_idx: int, xform, smooth: bool) -> None:
        if xform is not None:
            self.bmesh.ops.transform(self.bm, matrix=xform, verts=verts)
        vset = set(verts)
        for f in self.bm.faces:
            if all(v in vset for v in f.verts):
                f.material_index = mat_idx
                f.smooth = smooth

    def add_box(
        self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
        mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = False, bevel_w: float = 0.0,
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)
        if bevel_w > 0.0:
            vset = set(res["verts"])
            edges = [e for e in self.bm.edges if e.verts[0] in vset and e.verts[1] in vset]
            bev = self.bmesh.ops.bevel(
                self.bm, geom=edges, offset=bevel_w, segments=1, affect="EDGES", clamp_overlap=True
            )
            for f in bev.get("faces", []):
                f.material_index = mat_idx
                f.smooth = smooth

    def add_tapered_box(
        self, cx: float, cy: float, z0: float, z1: float,
        sx0: float, sy0: float, sx1: float, sy1: float,
        mat_idx: int, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        hx0, hy0 = 0.5 * sx0, 0.5 * sy0
        hx1, hy1 = 0.5 * sx1, 0.5 * sy1
        rot = self.Euler((0.0, 0.0, math.radians(rz)), "XYZ").to_matrix().to_4x4()
        xf = self.Matrix.Translation((cx, cy, 0.0)) @ rot
        pts_bot = [(-hx0, -hy0, z0), (hx0, -hy0, z0), (hx0, hy0, z0), (-hx0, hy0, z0)]
        pts_top = [(-hx1, -hy1, z1), (hx1, -hy1, z1), (hx1, hy1, z1), (-hx1, hy1, z1)]
        vb = [self.bm.verts.new(xf @ self.Vector(p)) for p in pts_bot]
        vt = [self.bm.verts.new(xf @ self.Vector(p)) for p in pts_top]
        faces = [
            (vb[3], vb[2], vb[1], vb[0]),
            (vt[0], vt[1], vt[2], vt[3]),
        ]
        for i in range(4):
            inext = (i + 1) % 4
            faces.append((vb[i], vb[inext], vt[inext], vt[i]))
        for fv in faces:
            try:
                f = self.bm.faces.new(fv)
                f.material_index = mat_idx
                f.smooth = smooth
            except ValueError:
                pass

    def add_cyl_z(
        self, cx: float, cy: float, cz: float, r1: float, r2: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=cap_ends, cap_tris=False, segments=max(4, segs),
            radius1=max(0.0, r1), radius2=max(0.0, r2), depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def add_cyl_x(
        self, x0: float, x1: float, cy: float, cz: float, r_back: float, r_front: float,
        segs: int, mat_idx: int, smooth: bool = True, cap_ends: bool = True,
    ) -> None:
        cx = 0.5 * (x0 + x1)
        length = abs(x1 - x0)
        if length < 1e-4:
            return
        self.add_cyl_z(
            cx, cy, cz, r_back, r_front, length, segs, mat_idx,
            ry=90.0 if x1 >= x0 else -90.0, smooth=smooth, cap_ends=cap_ends,
        )

    def add_sphere(
        self, cx: float, cy: float, cz: float, radius: float, segs: int, rings: int,
        mat_idx: int, sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings, radius=radius)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_strut(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        r0: float, r1: float, segs: int, mat_idx: int, smooth: bool = True,
    ) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1e-4:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_beam_between(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        width: float, depth: float, mat_idx: int, smooth: bool = False,
    ) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1e-4:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot @ self.Matrix.Diagonal((width, depth, length, 1.0))
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_torus_ring(
        self, cx: float, cy: float, cz: float, major_r: float, minor_r: float,
        maj_segs: int, min_segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
    ) -> None:
        xform = self._xform(cx, cy, cz, rx, ry, rz)
        rings = []
        for i in range(maj_segs):
            th = (2.0 * math.pi * i) / maj_segs
            ct, st = math.cos(th), math.sin(th)
            ring = []
            for j in range(min_segs):
                ph = (2.0 * math.pi * j) / min_segs
                r = major_r + minor_r * math.cos(ph)
                p = xform @ self.Vector((r * ct, r * st, minor_r * math.sin(ph)))
                ring.append(self.bm.verts.new(p))
            rings.append(ring)
        for i in range(maj_segs):
            inext = (i + 1) % maj_segs
            for j in range(min_segs):
                jnext = (j + 1) % min_segs
                try:
                    f = self.bm.faces.new((rings[i][j], rings[inext][j], rings[inext][jnext], rings[i][jnext]))
                    f.material_index = mat_idx
                    f.smooth = True
                except ValueError:
                    pass

    def add_i_beam(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        flange_w: float, height: float, web_t: float, flange_t: float,
        mat_idx: int, up_axis: str = "Z",
    ) -> None:
        """Structural I-beam between p0 and p1 with distinct top/bottom flanges + center web."""
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1e-4:
            return
        z_dir = diff.normalized()
        ref = self.Vector((0.0, 0.0, 1.0)) if up_axis == "Z" else self.Vector((1.0, 0.0, 0.0))
        if abs(z_dir.dot(ref)) > 0.98:
            ref = self.Vector((0.0, 1.0, 0.0))
        x_dir = ref.cross(z_dir).normalized()
        y_dir = z_dir.cross(x_dir).normalized()
        rot = self.Matrix((
            (x_dir.x, y_dir.x, z_dir.x, 0.0),
            (x_dir.y, y_dir.y, z_dir.y, 0.0),
            (x_dir.z, y_dir.z, z_dir.z, 0.0),
            (0.0, 0.0, 0.0, 1.0),
        ))
        mid = 0.5 * (v0 + v1)
        web_h = max(1.0, height - 2.0 * flange_t)
        parts = [
            (0.0, 0.0, web_t, web_h),
            (0.0, 0.5 * (height - flange_t), flange_w, flange_t),
            (0.0, -0.5 * (height - flange_t), flange_w, flange_t),
        ]
        for ox, oy, sx, sy in parts:
            res = self.bmesh.ops.create_cube(self.bm, size=1.0)
            xf = self.Matrix.Translation(mid) @ rot @ self.Matrix.Translation((ox, oy, 0.0)) @ self.Matrix.Diagonal((sx, sy, length, 1.0))
            self._tag_verts(res["verts"], mat_idx, xf, False)

    def add_arch_bay(
        self, cx: float, cy: float, z0: float, span: float, depth: float,
        pier_w: float, spring_z: float, top_z: float, arch_rise: float,
        mat_wall: int, mat_trim: int, axis: str = "X", segs: int = 10,
        pointed: float = 0.14, add_keystone: bool = True,
    ) -> None:
        """
        Manifold Levantine arched wall bay.
        axis='X' -> bay faces +X/-X (span runs along Y, thickness along X).
        axis='Y' -> bay faces +Y/-Y (span runs along X, thickness along Y).
        """
        half_s = 0.5 * span
        half_d = 0.5 * depth
        arch_r = max(10.0, half_s - pier_w)
        rot_z = 0.0 if axis == "X" else 90.0
        xf = self._xform(cx, cy, 0.0, rz=rot_z)

        # Left and right piers (from z0 to spring_z)
        pier_h = max(5.0, spring_z - z0)
        for sign in (-1.0, 1.0):
            py_c = sign * (arch_r + 0.5 * pier_w)
            res = self.bmesh.ops.create_cube(self.bm, size=1.0)
            pxf = xf @ self.Matrix.Translation((0.0, py_c, z0 + 0.5 * pier_h)) @ self.Matrix.Diagonal((depth, pier_w, pier_h, 1.0))
            self._tag_verts(res["verts"], mat_wall, pxf, False)
            # Impost capital molding at spring_z
            res_c = self.bmesh.ops.create_cube(self.bm, size=1.0)
            cxf = xf @ self.Matrix.Translation((0.0, py_c, spring_z - 3.5)) @ self.Matrix.Diagonal((depth + 5.0, pier_w + 5.0, 7.0, 1.0))
            self._tag_verts(res_c["verts"], mat_trim, cxf, False)

        # Spandrel arch ring above spring_z
        in_pts: List[Tuple[float, float]] = []
        out_pts: List[Tuple[float, float]] = []
        for i in range(segs + 1):
            u = i / segs
            th = math.pi * u
            # Slight Levantine pointed ogive squeeze near crown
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

        front_in = [self.bm.verts.new(xf @ self.Vector((half_d, y, z))) for y, z in in_pts]
        front_out = [self.bm.verts.new(xf @ self.Vector((half_d, y, z))) for y, z in out_pts]
        back_in = [self.bm.verts.new(xf @ self.Vector((-half_d, y, z))) for y, z in in_pts]
        back_out = [self.bm.verts.new(xf @ self.Vector((-half_d, y, z))) for y, z in out_pts]

        for i in range(segs):
            quads = [
                ((front_in[i], front_in[i + 1], front_out[i + 1], front_out[i]), mat_wall, False),
                ((back_out[i], back_out[i + 1], back_in[i + 1], back_in[i]), mat_wall, False),
                ((front_in[i + 1], front_in[i], back_in[i], back_in[i + 1]), mat_trim, True),
                ((front_out[i], front_out[i + 1], back_out[i + 1], back_out[i]), mat_wall, False),
            ]
            for qv, mi, sm in quads:
                try:
                    f = self.bm.faces.new(qv)
                    f.material_index = mi
                    f.smooth = sm
                except ValueError:
                    pass

        # Cap spandrel base ends at z = spring_z
        for f_in, f_out, b_in, b_out, flip in (
            (front_in[0], front_out[0], back_in[0], back_out[0], False),
            (front_in[-1], front_out[-1], back_in[-1], back_out[-1], True),
        ):
            try:
                verts = (f_out, f_in, b_in, b_out) if not flip else (f_in, f_out, b_out, b_in)
                f = self.bm.faces.new(verts)
                f.material_index = mat_trim
            except ValueError:
                pass

        if add_keystone:
            ky = 0.0
            kz = spring_z + arch_rise + 4.0
            res_k = self.bmesh.ops.create_cube(self.bm, size=1.0)
            kxf = xf @ self.Matrix.Translation((0.0, ky, kz)) @ self.Matrix.Diagonal((depth + 6.0, 14.0, 18.0, 1.0))
            self._tag_verts(res_k["verts"], mat_trim, kxf, False)

    def add_dome(
        self, cx: float, cy: float, z0: float, radius: float, height: float,
        u_segs: int, v_rings: int, mat_dome: int, mat_rib: Optional[int] = None,
        n_ribs: int = 0,
    ) -> None:
        """Smooth hemispherical/pointed stone dome with optional vertical meridian ribs."""
        rings = []
        for r in range(v_rings):
            phi = (0.5 * math.pi * r) / v_rings
            rad = max(1.0, radius * math.cos(phi))
            zz = z0 + height * math.sin(phi)
            ring = []
            for s in range(u_segs):
                th = (2.0 * math.pi * s) / u_segs
                ring.append(self.bm.verts.new((cx + rad * math.cos(th), cy + rad * math.sin(th), zz)))
            rings.append(ring)
        apex = self.bm.verts.new((cx, cy, z0 + height))

        for r in range(len(rings) - 1):
            r0, r1 = rings[r], rings[r + 1]
            for s in range(u_segs):
                sn = (s + 1) % u_segs
                try:
                    f = self.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mat_dome
                    f.smooth = True
                except ValueError:
                    pass
        top_r = rings[-1]
        for s in range(u_segs):
            sn = (s + 1) % u_segs
            try:
                f = self.bm.faces.new((top_r[s], top_r[sn], apex))
                f.material_index = mat_dome
                f.smooth = True
            except ValueError:
                pass

        if n_ribs > 0 and mat_rib is not None:
            for k in range(n_ribs):
                th = (2.0 * math.pi * k) / n_ribs
                ct, st = math.cos(th), math.sin(th)
                pts = []
                for j in range(6):
                    phi = (0.48 * math.pi * j) / 5.0
                    rr = (radius + 2.5) * math.cos(phi)
                    zz = z0 + (height + 2.5) * math.sin(phi)
                    pts.append((cx + rr * ct, cy + rr * st, zz))
                for j in range(len(pts) - 1):
                    self.add_beam_between(pts[j], pts[j + 1], 5.5, 5.5, mat_rib)

    def add_crescent_finial(self, cx: float, cy: float, z0: float, total_h: float, mat_brass: int) -> None:
        """Spire rod, orb collars, and open crescent finial pointing up."""
        self.add_cyl_z(cx, cy, z0 + 0.45 * total_h, 4.5, 2.0, total_h * 0.90, 8, mat_brass)
        self.add_sphere(cx, cy, z0 + total_h * 0.30, 8.0, 10, 6, mat_brass)
        self.add_sphere(cx, cy, z0 + total_h * 0.56, 6.0, 10, 6, mat_brass)
        # Open crescent built from arc segments
        cr_z = z0 + total_h * 0.85
        cr_r = total_h * 0.16
        pts = []
        for i in range(9):
            ang = math.radians(-130.0 + 260.0 * (i / 8.0))
            pts.append((cx, cy + cr_r * math.sin(ang), cr_z - cr_r * math.cos(ang)))
        for i in range(len(pts) - 1):
            t_mid = 1.0 - abs((i + 0.5) / 4.0 - 1.0)
            r_seg = 1.2 + 2.2 * t_mid
            self.add_strut(pts[i], pts[i + 1], r_seg, r_seg, 6, mat_brass)

    def add_hipped_terracotta_roof(
        self, cx: float, cy: float, z_eave: float, z_ridge: float,
        eave_sx: float, eave_sy: float, ridge_len_x: float,
        mat_tile: int, mat_trim: int, rib_pitch: float = 48.0,
    ) -> None:
        """Pitched hipped clay-tile roof with soffit thickness, barrel-tile ribs & ridge/hip caps."""
        hx = 0.5 * eave_sx
        hy = 0.5 * eave_sy
        hr = 0.5 * ridge_len_x
        thick = 12.0

        top_eave = [
            (cx - hx, cy - hy, z_eave + thick),
            (cx + hx, cy - hy, z_eave + thick),
            (cx + hx, cy + hy, z_eave + thick),
            (cx - hx, cy + hy, z_eave + thick),
        ]
        bot_eave = [
            (cx - hx, cy - hy, z_eave),
            (cx + hx, cy - hy, z_eave),
            (cx + hx, cy + hy, z_eave),
            (cx - hx, cy + hy, z_eave),
        ]
        ridge_top = [(cx - hr, cy, z_ridge + thick), (cx + hr, cy, z_ridge + thick)]
        ridge_bot = [(cx - hr, cy, z_ridge), (cx + hr, cy, z_ridge)]

        vt = [self.bm.verts.new(p) for p in top_eave]
        vb = [self.bm.verts.new(p) for p in bot_eave]
        vrt = [self.bm.verts.new(p) for p in ridge_top]
        vrb = [self.bm.verts.new(p) for p in ridge_bot]

        # Top tile slopes (4 slopes: -Y, +Y, -X, +X)
        top_faces = [
            (vt[0], vt[1], vrt[1], vrt[0]),
            (vt[2], vt[3], vrt[0], vrt[1]),
            (vt[3], vt[0], vrt[0]),
            (vt[1], vt[2], vrt[1]),
        ]
        for fv in top_faces:
            try:
                f = self.bm.faces.new(fv)
                f.material_index = mat_tile
                f.smooth = False
            except ValueError:
                pass

        # Soffit underside + fascia edge
        bot_faces = [
            (vb[1], vb[0], vrb[0], vrb[1]),
            (vb[3], vb[2], vrb[1], vrb[0]),
            (vb[0], vb[3], vrb[0]),
            (vb[2], vb[1], vrb[1]),
        ]
        for fv in bot_faces:
            try:
                f = self.bm.faces.new(fv)
                f.material_index = mat_trim
            except ValueError:
                pass
        for i in range(4):
            inext = (i + 1) % 4
            try:
                f = self.bm.faces.new((vb[i], vb[inext], vt[inext], vt[i]))
                f.material_index = mat_trim
            except ValueError:
                pass

        # Ridge cap tiles + 4 hip cap ridges
        self.add_cyl_x(cx - hr - 4.0, cx + hr + 4.0, cy, z_ridge + thick + 3.0, 6.5, 6.5, 8, mat_tile)
        for corner, r_end in (
            (top_eave[0], ridge_top[0]),
            (top_eave[3], ridge_top[0]),
            (top_eave[1], ridge_top[1]),
            (top_eave[2], ridge_top[1]),
        ):
            self.add_strut((corner[0], corner[1], corner[2] + 2.0), (r_end[0], r_end[1], r_end[2] + 3.0), 5.5, 5.5, 6, mat_tile)

        # Barrel-tile ribs along -Y and +Y slopes (x in [-hr, +hr])
        n_ribs = max(4, int((2.0 * hr) / rib_pitch))
        for i in range(n_ribs + 1):
            rx_pos = cx - hr + (2.0 * hr) * (i / n_ribs)
            for side in (-1.0, 1.0):
                p_eave = (rx_pos, cy + side * (hy - 4.0), z_eave + thick + 2.5)
                p_top = (rx_pos, cy + side * 6.0, z_ridge + thick + 1.5)
                self.add_strut(p_eave, p_top, 3.8, 3.8, 5, mat_tile)
        # Barrel-tile ribs along -X and +X hipped triangular slopes
        n_hip_ribs = max(3, int((2.0 * hy) / rib_pitch))
        for i in range(1, n_hip_ribs):
            u = i / n_hip_ribs
            ry_pos = cy - hy + (2.0 * hy) * u
            t_slope = 1.0 - abs(2.0 * u - 1.0)
            for side in (-1.0, 1.0):
                px_eave = cx + side * (hx - 4.0)
                px_hip = cx + side * (hr + (hx - hr) * (1.0 - t_slope))
                pz_hip = z_eave + thick + 2.0 + (z_ridge - z_eave) * t_slope
                self.add_strut((px_eave, ry_pos, z_eave + thick + 2.5), (px_hip, ry_pos, pz_hip), 3.6, 3.6, 5, mat_tile)

    def finalize(self, bpy, name: str, mats: Sequence, tile_cm: float = 120.0):
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()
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
# Shared Material Palettes
# ==============================================================================
SILO_MATS: Sequence[MatDef] = [
    ("Mat_Silo_ConcreteDark",    (0.21, 0.22, 0.23, 1.0), 0.00, 0.90, 0.35, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_ConcreteRim",     (0.30, 0.31, 0.32, 1.0), 0.00, 0.84, 0.38, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_SootSteel",       (0.055, 0.058, 0.062, 1.0), 0.72, 0.62, 0.45, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_ArmorSteel",      (0.17, 0.185, 0.20, 1.0), 0.84, 0.42, 0.55, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_HydraulicChrome", (0.58, 0.60, 0.63, 1.0), 0.96, 0.18, 0.70, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_HazardYellow",    (0.58, 0.43, 0.06, 1.0), 0.04, 0.52, 0.42, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_HazardBlack",     (0.05, 0.052, 0.055, 1.0), 0.06, 0.58, 0.38, (0.0, 0.0, 0.0), 0.0),
    ("Mat_Silo_BeaconRed",       (0.62, 0.09, 0.06, 1.0), 0.05, 0.25, 0.60, (0.85, 0.16, 0.05), 2.2),
]

LANDMARK_MATS: Sequence[MatDef] = [
    ("Mat_LM_LimestoneWarm",  (0.76, 0.72, 0.63, 1.0), 0.00, 0.82, 0.35, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_LimestoneLight", (0.82, 0.79, 0.72, 1.0), 0.00, 0.78, 0.38, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_LimestoneDark",  (0.52, 0.48, 0.41, 1.0), 0.00, 0.88, 0.32, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_DomeWhite",      (0.85, 0.84, 0.80, 1.0), 0.00, 0.68, 0.40, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_Terracotta",     (0.56, 0.22, 0.12, 1.0), 0.00, 0.74, 0.38, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_DarkWood",       (0.16, 0.10, 0.065, 1.0), 0.00, 0.68, 0.42, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_WindowGlass",    (0.07, 0.09, 0.11, 1.0), 0.05, 0.16, 0.75, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_Brass",          (0.66, 0.50, 0.20, 1.0), 0.90, 0.28, 0.68, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_Concrete",       (0.34, 0.35, 0.36, 1.0), 0.00, 0.88, 0.34, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_SteelDark",      (0.18, 0.19, 0.21, 1.0), 0.82, 0.44, 0.55, (0.0, 0.0, 0.0), 0.0),
    ("Mat_LM_LeadDome",       (0.36, 0.38, 0.40, 1.0), 0.55, 0.50, 0.50, (0.0, 0.0, 0.0), 0.0),
]


def _oct_radius(theta: float, apothem: float) -> float:
    rel = ((theta + math.pi / 8.0) % (math.pi / 4.0)) - math.pi / 8.0
    return apothem / max(0.5, math.cos(rel))


# ==============================================================================
# 1. SM_WW3_MissileSilo_Base (~16m x 16m x 5.5m, octagonal bunker + r=2.6m pit)
# ==============================================================================
def build_missile_silo_base(bpy, bmesh, Euler, Matrix, Vector):
    mats, mat_meta = _create_materials(bpy, SILO_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Core octagonal concrete bunker with recessed circular launch shaft (radius 260 cm)
    segs = 32
    pit_r = 260.0
    # Cross-section stations: (is_oct, rad_or_apothem, z, mat_to_next)
    profile = [
        (False, pit_r,  12.0, 2),   # 0: Pit bottom perimeter -> wall to Z=242 (soot steel)
        (False, pit_r, 242.0, 1),   # 1: Pit rim -> collar lip
        (False, 268.0, 245.0, 1),   # 2: Inner collar top
        (False, 322.0, 245.0, 0),   # 3: Outer collar top -> step down to Z=215
        (False, 328.0, 215.0, 0),   # 4: Bunker top deck inner ring
        (True,  615.0, 215.0, 0),   # 5: Bunker top octagonal rim
        (True,  720.0,   0.0, 0),   # 6: Sloped glacis base octagon (Z=0)
        (False, pit_r,   0.0, 2),   # 7: Underside floor
    ]
    rings: List[List] = []
    for is_oct, rval, zz, _mat in profile:
        ring = []
        for i in range(segs):
            th = (2.0 * math.pi * i) / segs
            rr = _oct_radius(th, rval) if is_oct else rval
            ring.append(m.bm.verts.new((rr * math.cos(th), rr * math.sin(th), zz)))
        rings.append(ring)

    # Close circular pit floor at Z=12 with center vertex
    pit_center = m.bm.verts.new((0.0, 0.0, 12.0))
    for i in range(segs):
        inext = (i + 1) % segs
        try:
            f = m.bm.faces.new((pit_center, rings[0][i], rings[0][inext]))
            f.material_index = 2
        except ValueError:
            pass

    for idx in range(len(rings)):
        r0 = rings[idx]
        r1 = rings[(idx + 1) % len(rings)]
        mat_idx = profile[idx][3]
        smooth_band = not profile[idx][0] and not profile[(idx + 1) % len(rings)][0]
        for i in range(segs):
            inext = (i + 1) % segs
            try:
                f = m.bm.faces.new((r0[i], r0[inext], r1[inext], r1[i]))
                f.material_index = mat_idx
                f.smooth = smooth_band and idx in (0,)
            except ValueError:
                pass

    # 2. Launch shaft interior details: blast cone ring, horizontal steel ribs, 4 vertical guide rails
    m.add_cyl_z(0.0, 0.0, 24.0, 145.0, 32.0, 24.0, 16, mat_idx=2)  # Flame-deflector cone at pit floor
    for rz in (55.0, 105.0, 155.0, 205.0):
        m.add_torus_ring(0.0, 0.0, rz, pit_r - 2.0, 3.5, 24, 5, mat_idx=3)
    for ang_deg in (35.0, 145.0, 215.0, 325.0):
        ang = math.radians(ang_deg)
        gx, gy = (pit_r - 12.0) * math.cos(ang), (pit_r - 12.0) * math.sin(ang)
        m.add_box(gx, gy, 124.0, 16.0, 16.0, 212.0, mat_idx=3, rz=ang_deg)
        # Bracket pads
        bx, by = (pit_r - 4.0) * math.cos(ang), (pit_r - 4.0) * math.sin(ang)
        for bz in (45.0, 115.0, 185.0):
            m.add_box(bx, by, bz, 10.0, 24.0, 10.0, mat_idx=2, rz=ang_deg)

    # 3. Collar rim safety yellow/black hazard chevrons (around collar Z=245.5, r=274..314)
    n_haz = 24
    for i in range(n_haz):
        ang = (2.0 * math.pi * (i + 0.5)) / n_haz
        hx = 294.0 * math.cos(ang)
        hy = 294.0 * math.sin(ang)
        m.add_box(hx, hy, 245.2, 34.0, 22.0, 2.0, mat_idx=5 if i % 2 == 0 else 6, rz=math.degrees(ang))

    # 4. Slide-rail door tracks along X = +-295 cm, Y = -580..+580 cm (top at Z=245 so doors sit/slide flush)
    for side in (-1.0, 1.0):
        tx = side * 296.0
        m.add_box(tx, 0.0, 229.0, 28.0, 1160.0, 28.0, mat_idx=1)
        m.add_box(tx, 0.0, 244.0, 16.0, 1150.0, 4.0, mat_idx=3)
        # Door travel end-stops at Y = +-568
        for sy in (-1.0, 1.0):
            m.add_box(tx, sy * 568.0, 256.0, 32.0, 24.0, 26.0, mat_idx=5 if sy > 0 else 3)

    # 5. Twin angled exhaust flame-trench ducts on +-X sides (extending to ~+-790 cm -> ~15.8m span!)
    for side in (-1.0, 1.0):
        # Sloped concrete exhaust hood housing
        m.add_tapered_box(side * 585.0, 0.0, 0.0, 195.0, 410.0, 290.0, 320.0, 240.0, mat_idx=0)
        # Dark recessed exhaust throat frame
        m.add_box(side * 755.0, 0.0, 95.0, 70.0, 200.0, 130.0, mat_idx=2)
        # Concrete hood lintel & cheek walls
        m.add_box(side * 775.0, 0.0, 172.0, 50.0, 236.0, 28.0, mat_idx=1)
        for y_cheek in (-110.0, 110.0):
            m.add_box(side * 775.0, y_cheek, 90.0, 48.0, 24.0, 156.0, mat_idx=1)
        # 5 angled dark scorched steel blast louver blades (proud of recessed dark throat)
        for k in range(5):
            lz = 40.0 + k * 26.0
            m.add_box(side * 786.0, 0.0, lz, 26.0, 192.0, 6.5, mat_idx=3, ry=side * -30.0)

    # 6. Steel blast deflector panels along +-X flanks of collar (outside door-slide corridor!)
    for side in (-1.0, 1.0):
        for y_off in (-160.0, 0.0, 160.0):
            m.add_box(side * 375.0, y_off, 246.0, 12.0, 135.0, 68.0, mat_idx=3, ry=side * 24.0)
            m.add_strut((side * 405.0, y_off, 215.0), (side * 378.0, y_off, 258.0), 4.5, 4.5, 6, mat_idx=3)

    # 7. Armored control blockhouse on (-435, +435) diagonal bastion + satellite comms mast
    bh_x, bh_y = -425.0, 425.0
    m.add_tapered_box(bh_x, bh_y, 215.0, 355.0, 230.0, 200.0, 205.0, 175.0, mat_idx=0, rz=45.0)
    m.add_box(bh_x, bh_y, 360.0, 215.0, 185.0, 12.0, mat_idx=1, rz=45.0)
    # Armored blast door & recessed observation viewport slit
    m.add_box(bh_x + 76.0, bh_y - 68.0, 278.0, 14.0, 72.0, 118.0, mat_idx=3, rz=45.0)
    m.add_box(bh_x + 40.0, bh_y - 102.0, 320.0, 16.0, 90.0, 18.0, mat_idx=2, rz=45.0)
    # Satellite comms mast & dish on blockhouse roof (reaches Z = 550 cm!)
    m.add_cyl_z(bh_x - 30.0, bh_y + 20.0, 455.0, 8.0, 5.5, 190.0, 8, mat_idx=3)
    m.add_cyl_z(bh_x - 30.0, bh_y + 20.0, 515.0, 42.0, 10.0, 16.0, 14, mat_idx=1, rx=52.0, rz=35.0)
    m.add_cyl_z(bh_x - 30.0, bh_y + 20.0, 548.0, 2.5, 1.5, 22.0, 6, mat_idx=4)

    # 8. Red/amber warning strobe beacon mast on opposite diagonal (+430, -430)
    st_x, st_y = 430.0, -430.0
    m.add_box(st_x, st_y, 232.0, 64.0, 64.0, 34.0, mat_idx=1, rz=45.0)
    m.add_cyl_z(st_x, st_y, 385.0, 7.0, 4.5, 278.0, 8, mat_idx=3)
    m.add_box(st_x, st_y, 505.0, 26.0, 26.0, 10.0, mat_idx=5)
    m.add_cyl_z(st_x, st_y, 524.0, 10.0, 9.0, 22.0, 10, mat_idx=7)
    m.add_cyl_z(st_x, st_y, 538.0, 11.0, 2.0, 8.0, 10, mat_idx=3)

    # 9. Perimeter concrete bollards around outer octagonal deck (avoiding +-Y door corridor)
    for ang_deg in (22.5, 45.0, 135.0, 157.5, 202.5, 225.0, 315.0, 337.5):
        ang = math.radians(ang_deg)
        rr = _oct_radius(ang, 575.0)
        bx, by = rr * math.cos(ang), rr * math.sin(ang)
        m.add_cyl_z(bx, by, 248.0, 13.0, 11.0, 66.0, 8, mat_idx=1)
        m.add_cyl_z(bx, by, 275.0, 13.5, 13.5, 10.0, 8, mat_idx=5)

    obj = m.finalize(bpy, "SM_WW3_MissileSilo_Base", mats, tile_cm=200.0)
    return obj, mat_meta


# ==============================================================================
# 2 & 3. SM_WW3_MissileSilo_DoorL & DoorR (2.9m x 5.8m x 0.45m at Z=2.45m)
# ==============================================================================
def _build_silo_door_half(bpy, bmesh, Euler, Matrix, Vector, side_sign: float, name: str):
    """
    side_sign = -1.0 for DoorL (Y in [-290, 0], slides -Y by 260cm)
    side_sign = +1.0 for DoorR (Y in [0, +290], slides +Y by 260cm)
    Origin at (0, 0, 0); seated flush at Z = 245..290 cm.
    """
    mats, mat_meta = _create_materials(bpy, SILO_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    y_mid = side_sign * 145.0
    z_bot = 245.0

    # Main reinforced concrete core + armored top plate (580 x 290 x 36 cm slab, bottom at Z=245)
    m.add_box(0.0, y_mid, z_bot + 16.0, 578.0, 288.0, 32.0, mat_idx=0, bevel_w=1.8)
    m.add_box(0.0, y_mid, z_bot + 34.0, 574.0, 284.0, 6.0, mat_idx=3, bevel_w=1.0)

    # Interlocking stepped seal lip along Y=0 seam edge
    m.add_box(0.0, side_sign * 6.0, z_bot + 12.0, 578.0, 12.0, 16.0, mat_idx=3)

    # Alternating safety yellow / black hazard warning stripes along Y=0 seam edge (14 blocks)
    n_stripes = 14
    stripe_w = 560.0 / n_stripes
    for i in range(n_stripes):
        sx = -280.0 + (i + 0.5) * stripe_w
        sy = side_sign * 11.0
        m.add_box(sx, sy, z_bot + 37.5, stripe_w - 1.5, 20.0, 3.0, mat_idx=5 if i % 2 == 0 else 6)

    # Outer perimeter C-channel steel frame + roller bogie housings along X = +-285 cm
    for x_edge in (-286.0, 286.0):
        m.add_box(x_edge, y_mid, z_bot + 20.0, 12.0, 290.0, 40.0, mat_idx=3)
        for y_bog in (side_sign * 60.0, side_sign * 230.0):
            m.add_box(x_edge + (6.0 if x_edge > 0 else -6.0), y_bog, z_bot + 12.0, 14.0, 42.0, 22.0, mat_idx=2)
            m.add_cyl_z(x_edge + (8.0 if x_edge > 0 else -8.0), y_bog, z_bot + 10.0, 8.0, 8.0, 10.0, 10, mat_idx=4, ry=90.0)

    # Outer longitudinal edge beam at Y = side_sign * 284 cm
    m.add_box(0.0, side_sign * 284.0, z_bot + 22.0, 580.0, 14.0, 42.0, mat_idx=3)

    # 5 structural steel I-beam ribs running along Y (from seam to outer edge) -> tops at Z = 290 cm!
    for rx in (-220.0, -110.0, 0.0, 110.0, 220.0):
        m.add_i_beam(
            (rx, side_sign * 24.0, z_bot + 40.5),
            (rx, side_sign * 278.0, z_bot + 40.5),
            flange_w=20.0, height=9.0, web_t=4.0, flange_t=2.5, mat_idx=3, up_axis="Z",
        )
        # Gusset brackets & hex structural bolt bosses along each rib
        for gy in (side_sign * 48.0, side_sign * 96.0, side_sign * 145.0, side_sign * 194.0, side_sign * 242.0):
            m.add_box(rx, gy, z_bot + 43.0, 24.0, 10.0, 4.0, mat_idx=2)
            for bx_off in (-7.5, 7.5):
                m.add_cyl_z(rx + bx_off, gy, z_bot + 45.8, 1.8, 1.8, 2.2, 6, mat_idx=4, smooth=False)

    # 2 transverse heavy tie-beams across X + bolted splice plates
    for ty in (side_sign * 95.0, side_sign * 205.0):
        m.add_box(0.0, ty, z_bot + 39.0, 558.0, 12.0, 6.0, mat_idx=3)
        for bx in (-255.0, -165.0, -55.0, 55.0, 165.0, 255.0):
            m.add_cyl_z(bx, ty, z_bot + 42.8, 2.0, 2.0, 2.2, 6, mat_idx=4, smooth=False)

    # Armored hydraulic lock-pin latches & blast-seal retainer lugs along seam & perimeter
    for lx in (-245.0, -145.0, -45.0, 45.0, 145.0, 245.0):
        m.add_box(lx, side_sign * 24.0, z_bot + 38.0, 14.0, 12.0, 6.0, mat_idx=2)
        m.add_cyl_z(lx, side_sign * 276.0, z_bot + 45.5, 2.4, 2.4, 4.0, 6, mat_idx=4, smooth=False)

    # Twin hydraulic actuator clevis mounts + chrome piston rods on outer edge
    for hx in (-155.0, 155.0):
        m.add_box(hx, side_sign * 272.0, z_bot + 42.0, 32.0, 26.0, 14.0, mat_idx=3)
        m.add_cyl_z(hx, side_sign * 240.0, z_bot + 44.0, 6.0, 6.0, 52.0, 10, mat_idx=2, rx=90.0)
        m.add_cyl_z(hx, side_sign * 202.0, z_bot + 44.0, 3.8, 3.8, 42.0, 10, mat_idx=4, rx=90.0)
        m.add_box(hx, side_sign * 180.0, z_bot + 41.0, 18.0, 16.0, 10.0, mat_idx=3)

    # 4 recessed heavy lifting lug pockets + armored steel rings
    for lx in (-250.0, 250.0):
        for ly in (side_sign * 55.0, side_sign * 235.0):
            m.add_box(lx, ly, z_bot + 38.0, 20.0, 20.0, 5.0, mat_idx=2)
            m.add_torus_ring(lx, ly, z_bot + 42.0, 6.0, 1.8, 12, 6, mat_idx=4, ry=90.0)

    obj = m.finalize(bpy, name, mats, tile_cm=150.0)
    return obj, mat_meta


def build_missile_silo_door_l(bpy, bmesh, Euler, Matrix, Vector):
    return _build_silo_door_half(bpy, bmesh, Euler, Matrix, Vector, -1.0, "SM_WW3_MissileSilo_DoorL")


def build_missile_silo_door_r(bpy, bmesh, Euler, Matrix, Vector):
    return _build_silo_door_half(bpy, bmesh, Euler, Matrix, Vector, 1.0, "SM_WW3_MissileSilo_DoorR")


# ==============================================================================
# 4. SM_WW3_Unit_DroneCarrier_HD (~7.8m x 2.6m x 3.2m, 8x8 + 28 deg 5-bay Shahed)
# ==============================================================================
def _add_docked_shahed(m: Wave5Modeler, xf_rack, lx: float, ly: float, lz: float, mat_body: int, mat_dark: int) -> None:
    """Builds a compact docked Shahed-136 delta-wing silhouette inside the tilted launch rack."""
    # Central fuselage spine along local X (length ~155 cm, span ~72 cm)
    pts = [
        (-75.0, 4.5, 4.0, mat_dark),
        (-45.0, 7.5, 6.0, mat_body),
        ( 15.0, 8.0, 6.5, mat_body),
        ( 52.0, 6.0, 5.0, mat_body),
        ( 76.0, 2.0, 2.0, mat_dark),
    ]
    segs = 8
    rings = []
    for x, ry, rz, _mat in pts:
        ring = []
        for s in range(segs):
            ang = (2.0 * math.pi * s) / segs
            p = xf_rack @ m.Vector((lx + x, ly + ry * math.cos(ang), lz + rz * math.sin(ang)))
            ring.append(m.bm.verts.new(p))
        rings.append(ring)
    for i in range(len(rings) - 1):
        r0, r1 = rings[i], rings[i + 1]
        mi = pts[i][3]
        for s in range(segs):
            sn = (s + 1) % segs
            try:
                f = m.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                f.material_index = mi
                f.smooth = True
            except ValueError:
                pass
    for er, rev, mi in ((rings[0], True, mat_dark), (rings[-1], False, mat_dark)):
        try:
            f = m.bm.faces.new(tuple(reversed(er)) if rev else tuple(er))
            f.material_index = mi
        except ValueError:
            pass

    # Cropped delta wings (left & right swept slabs)
    for side in (-1.0, 1.0):
        w_pts = [
            (-68.0, side * 6.0,  1.5),
            ( 18.0, side * 6.0,  1.5),
            (-36.0, side * 36.0, 0.5),
            (-68.0, side * 36.0, 0.5),
            (-68.0, side * 6.0, -1.5),
            ( 18.0, side * 6.0, -1.5),
            (-36.0, side * 36.0,-1.5),
            (-68.0, side * 36.0,-1.5),
        ]
        wv = [m.bm.verts.new(xf_rack @ m.Vector((lx + px, ly + py, lz + pz))) for px, py, pz in w_pts]
        if side < 0:
            w_faces = [
                (wv[3], wv[2], wv[1], wv[0]),
                (wv[4], wv[5], wv[6], wv[7]),
                (wv[0], wv[1], wv[5], wv[4]),
                (wv[1], wv[2], wv[6], wv[5]),
                (wv[2], wv[3], wv[7], wv[6]),
                (wv[3], wv[0], wv[4], wv[7]),
            ]
        else:
            w_faces = [
                (wv[0], wv[1], wv[2], wv[3]),
                (wv[7], wv[6], wv[5], wv[4]),
                (wv[4], wv[5], wv[1], wv[0]),
                (wv[5], wv[6], wv[2], wv[1]),
                (wv[6], wv[7], wv[3], wv[2]),
                (wv[7], wv[4], wv[0], wv[3]),
            ]
        for fv in w_faces:
            try:
                f = m.bm.faces.new(fv)
                f.material_index = mat_body
            except ValueError:
                pass
        # Wingtip vertical stabilizer fin
        p_fin = xf_rack @ m.Vector((lx - 54.0, ly + side * 35.5, lz + 4.0))
        res_f = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(
            res_f["verts"], mat_body,
            m.Matrix.Translation(p_fin) @ xf_rack.to_3x3().to_4x4() @ m.Matrix.Diagonal((26.0, 2.0, 14.0, 1.0)),
            False,
        )

    # Rear pusher prop hub + 2 blades
    p_prop = xf_rack @ m.Vector((lx - 78.0, ly, lz))
    res_p = m.bmesh.ops.create_cube(m.bm, size=1.0)
    m._tag_verts(
        res_p["verts"], mat_dark,
        m.Matrix.Translation(p_prop) @ xf_rack.to_3x3().to_4x4() @ m.Matrix.Diagonal((2.5, 4.0, 22.0, 1.0)),
        False,
    )


def build_unit_drone_carrier(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Carrier_OliveArmor",   (0.18, 0.21, 0.15, 1.0), 0.18, 0.62, 0.45, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_ChassisSteel", (0.10, 0.105, 0.11, 1.0), 0.82, 0.48, 0.52, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_RubberTire",   (0.05, 0.052, 0.055, 1.0), 0.00, 0.86, 0.30, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_Gunmetal",     (0.26, 0.27, 0.29, 1.0), 0.88, 0.34, 0.60, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_ArmoredGlass", (0.06, 0.08, 0.10, 1.0), 0.10, 0.12, 0.80, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_ShahedGrey",   (0.36, 0.37, 0.35, 1.0), 0.08, 0.54, 0.46, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_ShahedDark",   (0.14, 0.145, 0.15, 1.0), 0.15, 0.45, 0.50, (0.0, 0.0, 0.0), 0.0),
        ("Mat_Carrier_Headlight",    (0.78, 0.72, 0.56, 1.0), 0.00, 0.18, 0.75, (0.90, 0.80, 0.55), 1.1),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Twin heavy steel ladder-frame chassis rails + crossmembers (X = -385..+385 cm -> 7.7m chassis)
    for sy in (-44.0, 44.0):
        m.add_box(0.0, sy, 84.0, 765.0, 14.0, 22.0, mat_idx=1)
    for cx in (-350.0, -210.0, -60.0, 110.0, 240.0, 355.0):
        m.add_box(cx, 0.0, 84.0, 16.0, 96.0, 16.0, mat_idx=1)

    # Heavy front steel bumper + brush guard + headlights + tow shackles (X = +382 cm)
    m.add_box(384.0, 0.0, 76.0, 24.0, 246.0, 34.0, mat_idx=1, bevel_w=2.0)
    m.add_box(396.0, 0.0, 92.0, 6.0, 210.0, 8.0, mat_idx=3)
    for sy in (-88.0, 88.0):
        m.add_box(397.0, sy, 76.0, 4.0, 24.0, 14.0, mat_idx=7)
        m.add_box(396.0, sy * 0.55, 68.0, 10.0, 10.0, 12.0, mat_idx=3)
    # Rear bumper + mudflaps
    m.add_box(-385.0, 0.0, 76.0, 18.0, 244.0, 26.0, mat_idx=1)
    for sy in (-104.0, 104.0):
        m.add_box(-366.0, sy, 48.0, 5.0, 40.0, 44.0, mat_idx=2)

    # 2. 8x8 off-road tires (radius = 56 cm, Z = 56 cm -> ground contact Z = 0!)
    axles_x = (245.0, 115.0, -145.0, -285.0)
    for ax in axles_x:
        # Solid axle beam & differential pumpkin
        m.add_cyl_z(ax, 0.0, 56.0, 9.0, 9.0, 200.0, 8, mat_idx=1, rx=90.0)
        m.add_sphere(ax, 0.0, 56.0, 17.0, 8, 6, mat_idx=1)
        for side in (-1.0, 1.0):
            wy = side * 108.0
            # Main tire carcass
            m.add_cyl_z(ax, wy, 56.0, 55.0, 55.0, 36.0, 16, mat_idx=2, rx=90.0)
            # 12 off-road tread lug blocks around perimeter
            for t in range(12):
                th = (2.0 * math.pi * t) / 12.0
                tx = ax + 55.0 * math.cos(th)
                tz = 56.0 + 55.0 * math.sin(th)
                m.add_box(tx, wy, tz, 7.0, 34.0, 5.0, mat_idx=2, ry=-math.degrees(th))
            # Deep-dish steel rim + planetary hub cap
            m.add_cyl_z(ax, wy + side * 6.0, 56.0, 29.0, 29.0, 26.0, 12, mat_idx=0, rx=90.0)
            m.add_cyl_z(ax, wy + side * 15.0, 56.0, 12.0, 10.0, 12.0, 10, mat_idx=3, rx=90.0)

    # 3. Side fuel tanks, battery box & mudguard wheel arches (between axles 2 & 3)
    for side in (-1.0, 1.0):
        m.add_box(-15.0, side * 98.0, 82.0, 132.0, 44.0, 44.0, mat_idx=1, bevel_w=2.0)
        # Side wheel arch fenders over front 2 axles
        for ax in (245.0, 115.0):
            m.add_box(ax, side * 108.0, 118.0, 112.0, 42.0, 6.0, mat_idx=0)

    # 4. Kamaz/MAZ-style flat-nose armored cab (X = +168..+378 cm, Y = +-124 cm, Z = 104..280 cm)
    m.add_box(272.0, 0.0, 160.0, 210.0, 246.0, 112.0, mat_idx=0, bevel_w=2.5)
    # Sloped upper armored cabin & windshield brow
    m.add_tapered_box(262.0, 0.0, 215.0, 278.0, 195.0, 242.0, 176.0, 234.0, mat_idx=0)
    # Sloped lower front glacis armor nose
    m.add_box(376.0, 0.0, 146.0, 18.0, 236.0, 74.0, mat_idx=0, ry=-12.0)
    # Armored grille louver panel
    m.add_box(382.0, 0.0, 138.0, 6.0, 142.0, 46.0, mat_idx=1)
    # Split ballistic windshield panes + armored center mullion + sun visor brow
    for sy in (-56.0, 56.0):
        m.add_box(361.0, sy, 244.0, 8.0, 96.0, 46.0, mat_idx=4, ry=-14.0)
    m.add_box(363.0, 0.0, 244.0, 12.0, 14.0, 50.0, mat_idx=0, ry=-14.0)
    m.add_box(366.0, 0.0, 272.0, 22.0, 234.0, 8.0, mat_idx=0, ry=10.0)
    # Side cab windows, door hinges, boarding steps & wing mirrors
    for side in (-1.0, 1.0):
        m.add_box(265.0, side * 123.5, 244.0, 110.0, 4.0, 42.0, mat_idx=4)
        m.add_box(326.0, side * 136.0, 242.0, 10.0, 10.0, 34.0, mat_idx=1)  # Mirror
        m.add_strut((336.0, side * 122.0, 258.0), (326.0, side * 136.0, 255.0), 1.8, 1.8, 6, mat_idx=1)
        m.add_box(180.0, side * 124.0, 72.0, 36.0, 14.0, 8.0, mat_idx=3)    # Step rung behind front tire
    # Roof cupola hatch + vertical exhaust & whip antenna
    m.add_cyl_z(245.0, -45.0, 282.0, 32.0, 30.0, 8.0, 10, mat_idx=0)
    m.add_cyl_z(162.0, 92.0, 195.0, 6.0, 5.5, 160.0, 8, mat_idx=3)
    m.add_cyl_z(210.0, 102.0, 305.0, 1.8, 1.0, 65.0, 6, mat_idx=3)

    # 5. Rear flatbed deck + hydraulic elevation struts + 28-deg tilted 5-bay Shahed launcher rack (~3.25m top!)
    m.add_box(-120.0, 0.0, 104.0, 515.0, 248.0, 16.0, mat_idx=1)
    # Rear hinge pivot trunnion at X = -335, Z = 114
    piv = m.Vector((-335.0, 0.0, 114.0))
    m.add_cyl_z(-335.0, 0.0, 114.0, 11.0, 11.0, 220.0, 8, mat_idx=3, rx=90.0)

    # Twin hydraulic elevation cylinders pushing up the tilted rack
    tilt_deg = -28.0  # -Y rotation lifts +X up toward +Z!
    xf_rack = m.Matrix.Translation(piv) @ m.Euler((0.0, math.radians(tilt_deg), 0.0), "XYZ").to_matrix().to_4x4()
    for side in (-1.0, 1.0):
        base_pt = (-150.0, side * 68.0, 110.0)
        rack_attach = xf_rack @ m.Vector((190.0, side * 68.0, 0.0))
        mid_pt = (
            0.5 * (base_pt[0] + rack_attach.x),
            side * 68.0,
            0.5 * (base_pt[2] + rack_attach.z),
        )
        m.add_strut(base_pt, mid_pt, 7.5, 7.5, 8, mat_idx=1)
        m.add_strut(mid_pt, (rack_attach.x, rack_attach.y, rack_attach.z), 4.8, 4.8, 8, mat_idx=3)

    # Build open-truss 5-bay canister launcher frame in local rack coords (length 315 cm -> max Z ~ 328 cm!)
    def rack_box(lx: float, ly: float, lz: float, sx: float, sy: float, sz: float, mat_idx: int):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        xf = xf_rack @ m.Matrix.Translation((lx, ly, lz)) @ m.Matrix.Diagonal((sx, sy, sz, 1.0))
        m._tag_verts(res["verts"], mat_idx, xf, False)

    # Main rack subframe rails, low cutaway side blast shields & open-frame truss posts
    for side in (-1.0, 1.0):
        rack_box(155.0, side * 116.0, 8.0, 315.0, 12.0, 14.0, mat_idx=1)
        # Cutaway lower blast shields so docked Shahed delta wings remain clearly visible!
        rack_box(140.0, side * 123.0, 30.0, 275.0, 5.0, 36.0, mat_idx=0)
        for px in (8.0, 155.0, 298.0):
            rack_box(px, side * 120.0, 48.0, 10.0, 8.0, 84.0, mat_idx=1)
        rack_box(155.0, side * 120.0, 88.0, 300.0, 8.0, 8.0, mat_idx=1)
    for cx in (8.0, 105.0, 205.0, 298.0):
        rack_box(cx, 0.0, 6.0, 12.0, 240.0, 10.0, mat_idx=1)
    # Rear exhaust baffle plate & top cross-ties
    rack_box(-2.0, 0.0, 48.0, 8.0, 244.0, 84.0, mat_idx=1)
    for cx in (105.0, 298.0):
        rack_box(cx, 0.0, 88.0, 10.0, 244.0, 8.0, mat_idx=1)

    # 5 staggered Shahed-136 bays (3 lower bays + 2 upper bays) with visible angled launch rails & docked drones!
    bay_coords = [
        (158.0, -76.0, 26.0),
        (158.0,   0.0, 26.0),
        (158.0,  76.0, 26.0),
        (166.0, -39.0, 66.0),
        (166.0,  39.0, 66.0),
    ]
    for bx, by, bz in bay_coords:
        # Twin angled steel launch rail channels per bay
        for ry_off in (-15.0, 15.0):
            rack_box(bx, by + ry_off, bz - 8.0, 278.0, 4.0, 5.5, mat_idx=3)
        if bz > 50.0:
            rack_box(bx, by, bz - 13.0, 268.0, 56.0, 3.0, mat_idx=1)
        # Docked Shahed-136 silhouette inside the bay
        _add_docked_shahed(m, xf_rack, bx + 8.0, by, bz + 4.0, mat_body=5, mat_dark=6)

    obj = m.finalize(bpy, "SM_WW3_Unit_DroneCarrier_HD", mats, tile_cm=120.0)
    return obj, mat_meta


# ==============================================================================
# 5. SM_WW3_LM_NabiSalimShrine (~12m x 10m x 9.5m, Maqam Nabi Salim, Arab Salim)
# ==============================================================================
def build_nabi_salim_shrine(bpy, bmesh, Euler, Matrix, Vector):
    mats, mat_meta = _create_materials(bpy, LANDMARK_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Stepped pale South Lebanese limestone courtyard plinth (12m x 10m, Z=0..55 cm)
    m.add_box(0.0, 0.0, 14.0, 1200.0, 1000.0, 28.0, mat_idx=2)
    m.add_box(-20.0, 0.0, 41.0, 1080.0, 900.0, 26.0, mat_idx=1)
    # Front stone entry steps on +X
    for s in range(3):
        m.add_box(555.0 - s * 28.0, 0.0, 9.0 + s * 16.0, 45.0, 340.0, 18.0, mat_idx=1)

    # 2. Main limestone sanctuary hall (X = -470..+180, Y = -380..+380, Z = 54..535 cm)
    m.add_box(-145.0, 0.0, 294.5, 650.0, 760.0, 481.0, mat_idx=0)
    # Corner dressed stone quoins & horizontal string-course moldings
    for qx in (-470.0, 180.0):
        for qy in (-380.0, 380.0):
            m.add_box(qx, qy, 295.0, 34.0, 34.0, 482.0, mat_idx=1)
    m.add_box(-145.0, 0.0, 535.0, 678.0, 788.0, 22.0, mat_idx=1)  # Cornice

    # Recessed arched windows on +-Y side walls & -X rear wall
    for side in (-1.0, 1.0):
        for wx in (-300.0, -145.0, 10.0):
            m.add_box(wx, side * 381.0, 305.0, 92.0, 10.0, 155.0, mat_idx=1)
            m.add_box(wx, side * 382.0, 300.0, 68.0, 10.0, 132.0, mat_idx=6)
            m.add_cyl_z(wx, side * 382.0, 366.0, 34.0, 34.0, 12.0, 10, mat_idx=6, rx=90.0)
            m.add_cyl_z(wx, side * 381.0, 366.0, 46.0, 46.0, 10.0, 10, mat_idx=1, rx=90.0)
    for wy in (-170.0, 170.0):
        m.add_box(-471.0, wy, 305.0, 10.0, 92.0, 155.0, mat_idx=1)
        m.add_box(-472.0, wy, 300.0, 10.0, 68.0, 132.0, mat_idx=6)

    # Central sanctuary doorway inside portico
    m.add_box(181.0, 0.0, 195.0, 12.0, 158.0, 280.0, mat_idx=1)
    m.add_box(183.0, 0.0, 190.0, 10.0, 130.0, 260.0, mat_idx=5)

    # 3. Triple-arched stone veranda portico on front (+X: X = +180..+450, Y = -380..+380)
    for py in (-240.0, 0.0, 240.0):
        m.add_arch_bay(
            cx=415.0, cy=py, z0=54.0, span=240.0, depth=62.0, pier_w=34.0,
            spring_z=305.0, top_z=485.0, arch_rise=118.0,
            mat_wall=0, mat_trim=1, axis="X", segs=10, pointed=0.18,
        )
    # Side portico return arches (+-Y at X = +315)
    for side in (-1.0, 1.0):
        m.add_arch_bay(
            cx=315.0, cy=side * 349.0, z0=54.0, span=260.0, depth=62.0, pier_w=34.0,
            spring_z=305.0, top_z=485.0, arch_rise=118.0,
            mat_wall=0, mat_trim=1, axis="Y", segs=10, pointed=0.18,
        )
    # Portico roof slab & cornice
    m.add_box(315.0, 0.0, 500.0, 278.0, 770.0, 32.0, mat_idx=0)
    m.add_box(315.0, 0.0, 518.0, 294.0, 786.0, 14.0, mat_idx=1)

    # 4. Carved stone parapet wall around sanctuary roof (Z = 545..605 cm)
    for py in (-368.0, 368.0):
        m.add_box(-145.0, py, 575.0, 660.0, 26.0, 62.0, mat_idx=1)
    m.add_box(-462.0, 0.0, 575.0, 26.0, 760.0, 62.0, mat_idx=1)
    m.add_box(172.0, 0.0, 575.0, 26.0, 760.0, 62.0, mat_idx=1)
    # Parapet merlon blocks along roof rim
    for mx in range(-440, 170, 76):
        for py in (-368.0, 368.0):
            m.add_box(float(mx), py, 616.0, 38.0, 30.0, 22.0, mat_idx=1)
    for my in range(-320, 340, 76):
        m.add_box(-462.0, float(my), 616.0, 30.0, 38.0, 22.0, mat_idx=1)

    # 5. Octagonal drum + ribbed white/pale-stone hemispherical dome + brass crescent finial (Z=950 cm!)
    dx, dy = -145.0, 0.0
    m.add_cyl_z(dx, dy, 588.0, 222.0, 222.0, 92.0, 8, mat_idx=0, smooth=False)
    m.add_cyl_z(dx, dy, 636.0, 232.0, 232.0, 14.0, 8, mat_idx=1, smooth=False)
    # Ribbed hemispherical dome (Z = 642..855 cm)
    m.add_dome(dx, dy, 642.0, radius=208.0, height=212.0, u_segs=24, v_rings=7, mat_dome=3, mat_rib=1, n_ribs=12)
    m.add_cyl_z(dx, dy, 858.0, 36.0, 24.0, 22.0, 12, mat_idx=1)
    m.add_crescent_finial(dx, dy, 868.0, total_h=82.0, mat_brass=7)

    obj = m.finalize(bpy, "SM_WW3_LM_NabiSalimShrine", mats, tile_cm=150.0)
    return obj, mat_meta


# ==============================================================================
# 6. SM_WW3_LM_ArabSalimMosque (~16m x 14m x 22m minaret, South Lebanon)
# ==============================================================================
def build_arab_salim_mosque(bpy, bmesh, Euler, Matrix, Vector):
    mats, mat_meta = _create_materials(bpy, LANDMARK_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Stepped limestone terrace podium (16m x 14m, Z = 0..60 cm)
    m.add_box(0.0, 0.0, 15.0, 1600.0, 1400.0, 30.0, mat_idx=2)
    m.add_box(-25.0, 0.0, 45.0, 1480.0, 1280.0, 30.0, mat_idx=1)
    for s in range(4):
        m.add_box(760.0 - s * 28.0, 0.0, 8.0 + s * 14.0, 42.0, 420.0, 16.0, mat_idx=1)

    # 2. Cream/beige limestone prayer hall (X = -680..+240, Y = -560..+560, Z = 60..710 cm)
    m.add_box(-220.0, 0.0, 385.0, 920.0, 1120.0, 650.0, mat_idx=0)
    m.add_box(-220.0, 0.0, 718.0, 956.0, 1156.0, 26.0, mat_idx=1)
    # Stone parapet around prayer hall roof
    for py in (-562.0, 562.0):
        m.add_box(-220.0, py, 760.0, 930.0, 28.0, 60.0, mat_idx=1)
    for px in (-670.0, 230.0):
        m.add_box(px, 0.0, 760.0, 28.0, 1130.0, 60.0, mat_idx=1)

    # Pilaster buttresses & tall arched clerestory windows along +-Y & -X walls
    for side in (-1.0, 1.0):
        for wx in (-520.0, -320.0, -120.0, 80.0):
            # Lower & tall clerestory arched windows
            m.add_box(wx, side * 561.0, 430.0, 96.0, 10.0, 230.0, mat_idx=1)
            m.add_box(wx, side * 562.0, 420.0, 72.0, 10.0, 200.0, mat_idx=6)
            m.add_cyl_z(wx, side * 562.0, 520.0, 36.0, 36.0, 12.0, 10, mat_idx=6, rx=90.0)
            m.add_cyl_z(wx, side * 561.0, 520.0, 48.0, 48.0, 10.0, 10, mat_idx=1, rx=90.0)
        for px in (-620.0, -420.0, -220.0, -20.0, 180.0):
            m.add_box(px, side * 564.0, 385.0, 34.0, 20.0, 650.0, mat_idx=1)
    for wy in (-340.0, -110.0, 110.0, 340.0):
        m.add_box(-681.0, wy, 430.0, 10.0, 96.0, 230.0, mat_idx=1)
        m.add_box(-682.0, wy, 420.0, 10.0, 72.0, 200.0, mat_idx=6)

    # Grand main portal doorway inside colonnade
    m.add_box(242.0, 0.0, 225.0, 18.0, 210.0, 330.0, mat_idx=1)
    m.add_box(245.0, 0.0, 215.0, 12.0, 165.0, 300.0, mat_idx=5)

    # 3. Front arched courtyard colonnade (riwaq: X = +240..+590, Y = -560..+560, Z = 60..530 cm)
    for py in (-440.0, -220.0, 0.0, 220.0, 440.0):
        m.add_arch_bay(
            cx=558.0, cy=py, z0=60.0, span=220.0, depth=60.0, pier_w=32.0,
            spring_z=310.0, top_z=490.0, arch_rise=110.0,
            mat_wall=0, mat_trim=1, axis="X", segs=8, pointed=0.16,
        )
    for side in (-1.0, 1.0):
        m.add_arch_bay(
            cx=415.0, cy=side * 528.0, z0=60.0, span=290.0, depth=60.0, pier_w=34.0,
            spring_z=310.0, top_z=490.0, arch_rise=115.0,
            mat_wall=0, mat_trim=1, axis="Y", segs=8, pointed=0.16,
        )
    m.add_box(415.0, 0.0, 508.0, 355.0, 1130.0, 36.0, mat_idx=0)
    m.add_box(415.0, 0.0, 534.0, 370.0, 1146.0, 18.0, mat_idx=1)

    # 4. Central octagonal drum + large dome + brass crescent (X = -220, Y = 0)
    dx, dy = -220.0, 0.0
    m.add_cyl_z(dx, dy, 810.0, 330.0, 330.0, 160.0, 8, mat_idx=0, smooth=False)
    m.add_cyl_z(dx, dy, 892.0, 344.0, 344.0, 18.0, 8, mat_idx=1, smooth=False)
    # Small drum windows on 8 faces
    for k in range(8):
        ang = (2.0 * math.pi * k) / 8.0
        wx = dx + 312.0 * math.cos(ang)
        wy = dy + 312.0 * math.sin(ang)
        m.add_box(wx, wy, 815.0, 18.0, 62.0, 86.0, mat_idx=6, rz=math.degrees(ang))
    m.add_dome(dx, dy, 900.0, radius=312.0, height=325.0, u_segs=24, v_rings=7, mat_dome=3, mat_rib=1, n_ribs=12)
    m.add_cyl_z(dx, dy, 1228.0, 46.0, 32.0, 26.0, 10, mat_idx=1)
    m.add_crescent_finial(dx, dy, 1240.0, total_h=115.0, mat_brass=7)

    # 5. Tall slender octagonal minaret at corner (X = +420, Y = -475, Z = 60..2200 cm!)
    mx, my = 420.0, -475.0
    # Square stone base (Z = 60..605, proudly clears riwaq roof)
    m.add_box(mx, my, 332.5, 210.0, 210.0, 545.0, mat_idx=0)
    m.add_tapered_box(mx, my, 605.0, 680.0, 210.0, 210.0, 165.0, 165.0, mat_idx=1)
    # Tall slender octagonal minaret shaft (Z = 680..1500)
    m.add_cyl_z(mx, my, 1090.0, 96.0, 84.0, 820.0, 8, mat_idx=0, smooth=False)
    for rz in (940.0, 1220.0):
        m.add_cyl_z(mx, my, rz, 98.0, 98.0, 14.0, 8, mat_idx=1, smooth=False)
    # Carved cantilevered stone balcony (shurfa) at Z = 1500..1605
    m.add_cyl_z(mx, my, 1522.0, 86.0, 134.0, 44.0, 8, mat_idx=1, smooth=False)
    m.add_cyl_z(mx, my, 1575.0, 134.0, 134.0, 62.0, 8, mat_idx=1, smooth=False)
    # Upper octagonal lantern pavilion (Z = 1605..1860): 8 slender corner columns around central core
    m.add_cyl_z(mx, my, 1732.0, 48.0, 48.0, 255.0, 8, mat_idx=6, smooth=False)
    for k in range(8):
        ang = (2.0 * math.pi * k) / 8.0
        cx_c = mx + 72.0 * math.cos(ang)
        cy_c = my + 72.0 * math.sin(ang)
        m.add_cyl_z(cx_c, cy_c, 1732.0, 9.0, 9.0, 255.0, 6, mat_idx=1)
    m.add_cyl_z(mx, my, 1872.0, 94.0, 94.0, 26.0, 8, mat_idx=1, smooth=False)
    # Conical lead/zinc spire (Z = 1885..2105) + brass crescent finial (to Z = 2200 cm!)
    m.add_cyl_z(mx, my, 1995.0, 76.0, 8.0, 220.0, 8, mat_idx=10, smooth=False)
    m.add_crescent_finial(mx, my, 2102.0, total_h=98.0, mat_brass=7)

    obj = m.finalize(bpy, "SM_WW3_LM_ArabSalimMosque", mats, tile_cm=160.0)
    return obj, mat_meta


# ==============================================================================
# 7. SM_WW3_LM_LebaneseVilla (~11m x 9m x 8.5m, triple-arch loggia + terracotta)
# ==============================================================================
def build_lebanese_villa(bpy, bmesh, Euler, Matrix, Vector):
    mats, mat_meta = _create_materials(bpy, LANDMARK_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Stone terrace retaining wall base (11m x 9m, Z = 0..75 cm)
    m.add_box(0.0, 0.0, 37.5, 1100.0, 900.0, 75.0, mat_idx=2)
    m.add_box(0.0, 0.0, 77.0, 1116.0, 916.0, 10.0, mat_idx=1)
    # Terrace low stone parapet along front & sides + front stairs
    for side in (-1.0, 1.0):
        m.add_box(0.0, side * 435.0, 105.0, 1080.0, 24.0, 50.0, mat_idx=0)
        m.add_box(535.0, side * 290.0, 105.0, 24.0, 280.0, 50.0, mat_idx=0)
    for s in range(4):
        m.add_box(565.0 - s * 28.0, 0.0, 10.0 + s * 18.0, 40.0, 240.0, 20.0, mat_idx=1)

    # 2. Warm dressed-limestone two-story villa core (X = -460..+360, Y = -370..+370)
    # Ground story (Z = 75..375 cm)
    m.add_box(-50.0, 0.0, 225.0, 820.0, 740.0, 300.0, mat_idx=0)
    # Projecting carved stone belt course between floors (Z = 375..392)
    m.add_box(-50.0, 0.0, 383.5, 848.0, 768.0, 17.0, mat_idx=1)
    # Upper story main volume behind front loggia (X = -460..+245, Z = 392..665)
    m.add_box(-107.5, 0.0, 528.5, 705.0, 740.0, 273.0, mat_idx=0)
    # Upper stone cornice under eaves
    m.add_box(-50.0, 0.0, 668.0, 852.0, 772.0, 18.0, mat_idx=1)

    # Corner stone quoins
    for qx in (-460.0, 360.0):
        for qy in (-370.0, 370.0):
            m.add_box(qx, qy, 225.0, 28.0, 28.0, 300.0, mat_idx=1)
    for qx in (-460.0, 245.0):
        for qy in (-370.0, 370.0):
            m.add_box(qx, qy, 528.0, 28.0, 28.0, 273.0, mat_idx=1)

    # 3. Iconic triple-arched stone balcony loggia on front (+X, upper story Z = 392..665)
    # Projecting balcony floor slab supported on 5 carved stone corbels
    m.add_box(365.0, 0.0, 386.0, 240.0, 590.0, 18.0, mat_idx=1)
    for cy in (-260.0, -130.0, 0.0, 130.0, 260.0):
        m.add_box(415.0, cy, 362.0, 90.0, 22.0, 30.0, mat_idx=1, ry=22.0)
    # Triple Levantine arches across front of loggia (X = +360, Y = -210, 0, +210)
    for ay in (-190.0, 0.0, 190.0):
        m.add_arch_bay(
            cx=360.0, cy=ay, z0=395.0, span=190.0, depth=44.0, pier_w=26.0,
            spring_z=525.0, top_z=662.0, arch_rise=96.0,
            mat_wall=0, mat_trim=1, axis="X", segs=8, pointed=0.22,
        )
    # Loggia side return arches (+-Y at X = +302)
    for side in (-1.0, 1.0):
        m.add_arch_bay(
            cx=302.0, cy=side * 268.0, z0=395.0, span=115.0, depth=44.0, pier_w=22.0,
            spring_z=525.0, top_z=662.0, arch_rise=88.0,
            mat_wall=0, mat_trim=1, axis="Y", segs=8, pointed=0.22,
        )
    # Loggia front wrought-iron / stone balustrade rail
    m.add_box(476.0, 0.0, 442.0, 12.0, 580.0, 8.0, mat_idx=9)
    for by in range(-280, 290, 40):
        m.add_box(476.0, float(by), 418.0, 6.0, 6.0, 46.0, mat_idx=9)
    # Recessed French balcony doors inside loggia wall (X = +246)
    for dy in (-190.0, 0.0, 190.0):
        m.add_box(247.0, dy, 510.0, 8.0, 96.0, 200.0, mat_idx=5)
        m.add_box(249.0, dy, 515.0, 6.0, 68.0, 175.0, mat_idx=6)

    # 4. Ground-floor arched front entrance + shuttered dark-wood windows on all facades
    # Ground front doorway
    m.add_box(362.0, 0.0, 192.0, 14.0, 138.0, 226.0, mat_idx=1)
    m.add_box(364.0, 0.0, 188.0, 10.0, 112.0, 210.0, mat_idx=5)

    def add_shuttered_window(wx: float, wy: float, wz: float, facing_axis: str, sign: float):
        # Stone sill & frame, dark reflective glass, + twin dark-wood louvered shutters!
        if facing_axis == "X":
            m.add_box(wx + sign * 4.0, wy, wz - 68.0, 16.0, 104.0, 10.0, mat_idx=1)
            m.add_box(wx + sign * 2.0, wy, wz, 8.0, 86.0, 128.0, mat_idx=1)
            m.add_box(wx + sign * 3.0, wy, wz, 6.0, 68.0, 112.0, mat_idx=6)
            for s_off in (-52.0, 52.0):
                m.add_box(wx + sign * 6.0, wy + s_off, wz, 5.0, 32.0, 114.0, mat_idx=5, rz=sign * (15.0 if s_off > 0 else -15.0))
        else:
            m.add_box(wx, wy + sign * 4.0, wz - 68.0, 104.0, 16.0, 10.0, mat_idx=1)
            m.add_box(wx, wy + sign * 2.0, wz, 86.0, 8.0, 128.0, mat_idx=1)
            m.add_box(wx, wy + sign * 3.0, wz, 68.0, 6.0, 112.0, mat_idx=6)
            for s_off in (-52.0, 52.0):
                m.add_box(wx + s_off, wy + sign * 6.0, wz, 32.0, 5.0, 114.0, mat_idx=5, rz=sign * (-15.0 if s_off > 0 else 15.0))

    # Front ground windows flanking doorway (proud of X=360 wall)
    for wy in (-220.0, 220.0):
        add_shuttered_window(362.0, wy, 222.0, "X", 1.0)
    # Side facade windows (2 stories x 2 windows)
    for side in (-1.0, 1.0):
        for wx in (-260.0, 30.0):
            add_shuttered_window(wx, side * 370.0, 222.0, "Y", side)
            add_shuttered_window(wx, side * 370.0, 528.0, "Y", side)
    # Rear facade windows
    for wy in (-195.0, 195.0):
        add_shuttered_window(-460.0, wy, 222.0, "X", -1.0)
        add_shuttered_window(-460.0, wy, 528.0, "X", -1.0)

    # 5. Classic pitched red-orange terracotta clay tile roof (Z = 675..850 cm!)
    m.add_hipped_terracotta_roof(
        cx=-50.0, cy=0.0, z_eave=676.0, z_ridge=838.0,
        eave_sx=930.0, eave_sy=840.0, ridge_len_x=380.0,
        mat_tile=4, mat_trim=5, rib_pitch=46.0,
    )

    obj = m.finalize(bpy, "SM_WW3_LM_LebaneseVilla", mats, tile_cm=130.0)
    return obj, mat_meta


# ==============================================================================
# 8. SM_WW3_LM_MleetaLookout (~15m x 12m x 6.5m, Mleeta ridge bunker & lookout)
# ==============================================================================
def build_mleeta_lookout(bpy, bmesh, Euler, Matrix, Vector):
    mats, mat_meta = _create_materials(bpy, LANDMARK_MATS)
    m = Wave5Modeler(bmesh, Euler, Matrix, Vector)

    # 1. Terraced pale South Lebanese limestone retaining walls (2 tiers, 15m x 12m)
    # Lower highland ridge terrace (Z = 0..145 cm, battered limestone walls)
    m.add_tapered_box(0.0, 0.0, 0.0, 145.0, 1500.0, 1200.0, 1430.0, 1130.0, mat_idx=2)
    m.add_box(0.0, 0.0, 149.0, 1450.0, 1150.0, 12.0, mat_idx=1)  # Stone coping cap
    # Limestone ashlar bastion coping blocks & stone revetment bolsters around tier 1
    for bx in range(-640, 650, 160):
        for side in (-1.0, 1.0):
            m.add_box(float(bx), side * 568.0, 162.0, 96.0, 26.0, 18.0, mat_idx=1)
    for by in range(-440, 450, 175):
        for side in (-1.0, 1.0):
            m.add_box(side * 718.0, float(by), 162.0, 26.0, 96.0, 18.0, mat_idx=1)

    # Stone stepped access ramp & side cheek walls along -Y flank up to tier 2 (flush against wall!)
    m.add_box(-330.0, -475.0, 215.0, 285.0, 130.0, 140.0, mat_idx=2)
    for s in range(7):
        m.add_box(-458.0 + s * 36.0, -475.0, 155.0 + s * 19.0, 38.0, 118.0, 20.0, mat_idx=1)
    for cy_w in (-538.0, -412.0):
        m.add_beam_between((-470.0, cy_w, 168.0), (-210.0, cy_w, 298.0), 16.0, 28.0, mat_idx=1)

    # Upper bastion terrace & forward cantilevered observation platform (Z = 145..285 cm)
    m.add_tapered_box(20.0, 0.0, 145.0, 285.0, 1160.0, 840.0, 1100.0, 790.0, mat_idx=0)
    m.add_box(60.0, 0.0, 289.0, 1160.0, 810.0, 14.0, mat_idx=1)
    # Stone pilaster buttresses along terrace retaining walls
    for bx in (-580.0, -240.0, 100.0, 440.0):
        for side in (-1.0, 1.0):
            m.add_box(bx, side * 575.0, 72.0, 42.0, 44.0, 144.0, mat_idx=1)
    for bx in (-420.0, -140.0, 140.0, 420.0):
        for side in (-1.0, 1.0):
            m.add_box(bx, side * 405.0, 215.0, 34.0, 34.0, 140.0, mat_idx=1)

    # 2. Recessed reinforced-concrete command bunker integrated on upper terrace (X = -500..+240, Z = 285..405)
    m.add_box(-210.0, 0.0, 342.0, 560.0, 740.0, 114.0, mat_idx=8)
    for side in (-1.0, 1.0):
        m.add_tapered_box(145.0, side * 265.0, 285.0, 400.0, 220.0, 200.0, 190.0, 180.0, mat_idx=8)
    # Heavy cantilevered concrete bunker roof canopy extending to X = +255
    m.add_box(-130.0, 0.0, 406.0, 780.0, 770.0, 26.0, mat_idx=8, bevel_w=2.0)

    # Recessed dark armored embrasure aperture (horizontal firing/observation slit) + center steel mullion & shutters
    m.add_box(75.0, 0.0, 336.0, 24.0, 340.0, 88.0, mat_idx=9)       # Recessed armored frame
    m.add_box(68.0, 0.0, 346.0, 12.0, 310.0, 38.0, mat_idx=6)       # Dark slit opening
    for my in (-92.0, 0.0, 92.0):
        m.add_box(78.0, my, 346.0, 18.0, 14.0, 42.0, mat_idx=9)     # Vertical armored aperture mullions
    for sy in (-162.0, 162.0):
        m.add_box(92.0, sy, 344.0, 10.0, 28.0, 74.0, mat_idx=9)     # Steel shutter plates
    # Concrete blast-wall ribs along bunker sides
    for rx in (-420.0, -280.0, -140.0, 0.0):
        for side in (-1.0, 1.0):
            m.add_box(rx, side * 374.0, 342.0, 26.0, 16.0, 114.0, mat_idx=8)
    # Armored bunker blast door on -Y flank
    m.add_box(-210.0, -372.0, 336.0, 96.0, 12.0, 102.0, mat_idx=9)

    # 3. Observation deck steel parapet railings (around forward deck & bunker roof deck!)
    def add_railing_seg(p0: Tuple[float, float, float], p1: Tuple[float, float, float], h: float = 95.0):
        v0, v1 = m.Vector(p0), m.Vector(p1)
        seg_len = (v1 - v0).length
        n_posts = max(2, int(seg_len / 110.0) + 1)
        for i in range(n_posts):
            u = i / (n_posts - 1)
            pt = v0.lerp(v1, u)
            m.add_cyl_z(pt.x, pt.y, pt.z + 0.5 * h, 3.2, 3.2, h, 6, mat_idx=9)
            m.add_box(pt.x, pt.y, pt.z + 2.0, 12.0, 12.0, 4.0, mat_idx=9)
        m.add_strut((p0[0], p0[1], p0[2] + h), (p1[0], p1[1], p1[2] + h), 3.6, 3.6, 6, mat_idx=9)
        m.add_strut((p0[0], p0[1], p0[2] + 0.52 * h), (p1[0], p1[1], p1[2] + 0.52 * h), 2.4, 2.4, 6, mat_idx=9)

    # Forward observation deck railing (Z = 296)
    add_railing_seg((255.0, -385.0, 296.0), (620.0, -385.0, 296.0))
    add_railing_seg((620.0, -385.0, 296.0), (620.0,  385.0, 296.0))
    add_railing_seg((620.0,  385.0, 296.0), (255.0,  385.0, 296.0))
    # Upper bunker roof lookout deck railing (Z = 419)
    add_railing_seg((-495.0, -365.0, 419.0), (240.0, -365.0, 419.0))
    add_railing_seg(( 240.0, -365.0, 419.0), (240.0,  365.0, 419.0))
    add_railing_seg(( 240.0,  365.0, 419.0), (-495.0,  365.0, 419.0))
    add_railing_seg((-495.0,  365.0, 419.0), (-495.0, -365.0, 419.0))

    # Twin military observation binoculars / optical rangefinder pedestals on forward lookout deck
    for oy in (-150.0, 150.0):
        m.add_cyl_z(535.0, oy, 342.0, 10.0, 7.5, 96.0, 8, mat_idx=9)
        m.add_cyl_z(535.0, oy, 298.0, 18.0, 16.0, 8.0, 8, mat_idx=9)
        m.add_box(540.0, oy, 396.0, 34.0, 22.0, 14.0, mat_idx=9, ry=-12.0)
        for lo in (-6.0, 6.0):
            m.add_cyl_x(550.0, 564.0, oy + lo, 398.0, 4.2, 4.8, 8, mat_idx=6)

    # 4. 4-legged lattice steel communication mast + comms shelter cabinet reaching Z = 650 cm (6.5m tall!)
    cx_m, cy_m = -365.0, -245.0
    m.add_box(cx_m, cy_m, 434.0, 84.0, 84.0, 30.0, mat_idx=8)
    m.add_box(cx_m + 78.0, cy_m, 452.0, 52.0, 64.0, 66.0, mat_idx=9)  # Weatherproof comms box
    leg_b = 26.0
    leg_t = 13.0
    z_m0, z_m1 = 448.0, 610.0
    corners_b = [(cx_m + sx * leg_b, cy_m + sy * leg_b, z_m0) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    corners_t = [(cx_m + sx * leg_t, cy_m + sy * leg_t, z_m1) for sx, sy in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    for i in range(4):
        m.add_strut(corners_b[i], corners_t[i], 3.2, 2.5, 6, mat_idx=9)
        inext = (i + 1) % 4
        for frac in (0.33, 0.66, 1.0):
            p_a = tuple(corners_b[i][k] + (corners_t[i][k] - corners_b[i][k]) * frac for k in range(3))
            p_b = tuple(corners_b[inext][k] + (corners_t[inext][k] - corners_b[inext][k]) * frac for k in range(3))
            m.add_strut(p_a, p_b, 2.0, 2.0, 5, mat_idx=9)
    # Cross-arms, microwave dish, solar panel & top whip antenna (Z = 650 cm)
    m.add_box(cx_m, cy_m, 598.0, 10.0, 105.0, 6.0, mat_idx=9)
    m.add_cyl_z(cx_m + 20.0, cy_m, 560.0, 32.0, 8.0, 14.0, 12, mat_idx=1, ry=90.0)
    m.add_box(cx_m - 26.0, cy_m, 522.0, 48.0, 60.0, 4.0, mat_idx=6, ry=35.0)
    m.add_cyl_z(cx_m, cy_m + 42.0, 622.0, 2.4, 1.4, 56.0, 6, mat_idx=9)
    m.add_cyl_z(cx_m, cy_m - 42.0, 620.0, 2.4, 1.4, 52.0, 6, mat_idx=9)

    obj = m.finalize(bpy, "SM_WW3_LM_MleetaLookout", mats, tile_cm=180.0)
    return obj, mat_meta


# ==============================================================================
# Studio EEVEE 3/4 Preview Renderer
# ==============================================================================
def render_studio_preview(bpy, Matrix, Vector, obj, png_path: Path, show_floor: bool = True) -> None:
    png_path.parent.mkdir(parents=True, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 800
    scene.render.resolution_y = 600
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(png_path)
    scene.view_settings.view_transform = (
        "AgX" if "AgX" in [i.identifier for i in scene.view_settings.bl_rna.properties["view_transform"].enum_items]
        else "Standard"
    )
    scene.view_settings.exposure = -0.35

    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.045, 0.052, 0.065, 1.0)
        bg.inputs["Strength"].default_value = 0.45

    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    min_v = Vector((min(c.x for c in corners), min(c.y for c in corners), min(c.z for c in corners)))
    max_v = Vector((max(c.x for c in corners), max(c.y for c in corners), max(c.z for c in corners)))
    center = 0.5 * (min_v + max_v)
    ext = max_v - min_v
    radius = max(0.25, ext.length * 0.5)

    if show_floor:
        bpy.ops.mesh.primitive_plane_add(size=radius * 8.0, location=(center.x, center.y, min_v.z - 0.005))
        floor = bpy.context.active_object
        fmat = bpy.data.materials.new("StudioFloor")
        fmat.use_nodes = True
        fbsdf = fmat.node_tree.nodes.get("Principled BSDF")
        if fbsdf:
            fbsdf.inputs["Base Color"].default_value = (0.07, 0.08, 0.095, 1.0)
            fbsdf.inputs["Roughness"].default_value = 0.88
        floor.data.materials.append(fmat)

    def add_area(name: str, loc: Vector, energy: float, color: Tuple[float, float, float], size: float):
        ldata = bpy.data.lights.new(name=name, type="AREA")
        ldata.energy = energy
        ldata.color = color
        ldata.size = size
        lobj = bpy.data.objects.new(name, ldata)
        bpy.context.collection.objects.link(lobj)
        lobj.location = loc
        direction = (center - loc).normalized()
        lobj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()

    d = radius * 3.0
    add_area("KeyLight",  center + Vector(( 0.8 * d, -0.9 * d,  1.1 * d)), energy=12.0 * d * d, color=(1.0, 0.97, 0.92), size=radius * 1.4)
    add_area("FillLight", center + Vector((-0.7 * d,  1.0 * d,  0.5 * d)), energy=5.0 * d * d,  color=(0.75, 0.86, 1.0), size=radius * 1.8)
    add_area("RimLight",  center + Vector((-1.0 * d, -0.4 * d,  0.9 * d)), energy=9.0 * d * d,  color=(0.95, 0.98, 1.0), size=radius * 1.2)

    az = math.radians(-42.0)
    el = math.radians(24.0)
    cam_dir = Vector((math.cos(el) * math.cos(az), math.cos(el) * math.sin(az), math.sin(el)))
    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = 50.0
    cam_data.clip_start = 0.01
    cam_data.clip_end = 500.0
    cam_obj = bpy.data.objects.new("PreviewCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    cam_dist = radius * 2.85
    cam_obj.location = center + cam_dir * cam_dist
    look_quat = (center - cam_obj.location).normalized().to_track_quat("-Z", "Y")
    cam_obj.rotation_euler = look_quat.to_euler()

    cam_inv = cam_obj.matrix_world.inverted()
    cam_pts = [cam_inv @ c for c in corners]
    max_x = max(abs(p.x) for p in cam_pts)
    max_y = max(abs(p.y) for p in cam_pts)
    req_dist_x = max_x / (0.36 * 0.68)
    req_dist_y = max_y / (0.27 * 0.68)
    best_dist = max(req_dist_x, req_dist_y) + 0.5 * ext.length * 0.40
    cam_obj.location = center + cam_dir * best_dist

    bpy.ops.render.render(write_still=True)


def build_all(glb_dir: Path, preview_dir: Path, manifest_path: Path, skip_renders: bool = False) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    builders: List[Tuple[str, Callable, bool]] = [
        ("SM_WW3_MissileSilo_Base",    lambda: build_missile_silo_base(bpy, bmesh, Euler, Matrix, Vector), True),
        ("SM_WW3_MissileSilo_DoorL",   lambda: build_missile_silo_door_l(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_MissileSilo_DoorR",   lambda: build_missile_silo_door_r(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_Unit_DroneCarrier_HD",lambda: build_unit_drone_carrier(bpy, bmesh, Euler, Matrix, Vector), True),
        ("SM_WW3_LM_NabiSalimShrine",  lambda: build_nabi_salim_shrine(bpy, bmesh, Euler, Matrix, Vector), True),
        ("SM_WW3_LM_ArabSalimMosque",  lambda: build_arab_salim_mosque(bpy, bmesh, Euler, Matrix, Vector), True),
        ("SM_WW3_LM_LebaneseVilla",    lambda: build_lebanese_villa(bpy, bmesh, Euler, Matrix, Vector), True),
        ("SM_WW3_LM_MleetaLookout",    lambda: build_mleeta_lookout(bpy, bmesh, Euler, Matrix, Vector), True),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, show_floor in builders:
        _clear_scene(bpy)
        obj, mat_meta = fn()
        out_path = glb_dir / f"{stem}.glb"
        size_bytes = export_glb(bpy, obj, out_path)

        corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
        bmin = [round(min(c[i] for c in corners), 3) for i in range(3)]
        bmax = [round(max(c[i] for c in corners), 3) for i in range(3)]
        dims = [round(bmax[i] - bmin[i], 3) for i in range(3)]

        preview_path = preview_dir / f"{stem}.png"
        if not skip_renders:
            render_studio_preview(bpy, Matrix, Vector, obj, preview_path, show_floor=show_floor)

        info = {
            "name": stem,
            "glb_path": str(out_path),
            "preview_path": str(preview_path),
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
            f"  [OK] {stem}.glb ({size_bytes} B, {info['verts']}v/{info['faces']}f, "
            f"dims={dims}m, mats={len(mat_meta)})"
        )

    too_small = [r for r in results if int(r["bytes"]) <= 2048]
    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 8 and not too_small else "ERROR",
        "glb_dir": str(glb_dir),
        "preview_dir": str(preview_dir),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Wave5Models] Built {len(results)}/8 GLBs + previews in {elapsed}s -> {manifest_path}")
    if report["status"] != "OK":
        raise RuntimeError(f"Wave 5 asset validation failed: {too_small}")
    return report


def main() -> int:
    args = parse_args()
    build_all(
        Path(args.glb_dir).resolve(),
        Path(args.preview_dir).resolve(),
        Path(args.manifest).resolve(),
        skip_renders=args.skip_renders,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
