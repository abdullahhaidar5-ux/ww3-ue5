#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 3 Realism 3D Asset & Studio Preview Builder (Blender 5.3.1)
================================================================================
Builds 6 authentic, military-accurate PBR `.glb` assets into:
  C:\\WW3_Build\\_Staging\\RealismAssets\\glb\\

And renders 6 clean 800x600 EEVEE studio 3/4 preview PNGs into:
  C:\\Users\\abdul\\.gemini\\antigravity\\brain\\817a8dad-bbf9-4201-8509-bf594b0b71c8\\scratch\\realism_previews\\

Assets (+X nose forward, +Z up, meters in GLB):
  1. SM_WW3_Drone_Shahed.glb      — Shahed-136 / Geran-2 delta-wing loitering munition (~3.5m x 2.5m)
  2. SM_WW3_Drone_FPV.glb         — Combat quadrotor FPV kamikaze drone + slung PG-7VL warhead (~0.68m span)
  3. SM_WW3_Missile_Cruise.glb    — Tomahawk / Kalibr / SCALP cruise missile (~5.6m)
  4. SM_WW3_Missile_Ballistic.glb — Shahab-3 / Fateh-110 / Iskander tactical ballistic missile (~9.0m)
  5. SM_WW3_Shell_Artillery.glb   — 155mm M795 artillery projectile + copper band + brass fuze (~1.4m)
  6. SM_WW3_OilDerrick.glb        — Industrial oil pumpjack / derrick rig + storage tank (~7.6m x 4.6m x 7.4m)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python C:\\WW3_Build\\Tools\\ww3_asset_pipeline\\build_realism_assets.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_GLB_DIR = Path(r"C:\WW3_Build\_Staging\RealismAssets\glb")
DEFAULT_PREVIEW_DIR = Path(
    r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\realism_previews"
)
DEFAULT_MANIFEST_PATH = Path(r"C:\WW3_Build\_Staging\RealismAssets\realism_assets_manifest.json")

# (name, base_color_rgba, metallic, roughness, specular, emissive_rgb, emissive_strength)
MatDef = Tuple[str, Tuple[float, float, float, float], float, float, float, Tuple[float, float, float], float]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Build Wave 3 Realism GLBs and studio preview PNGs.")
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


class RealismModeler:
    """Centimeter-space procedural bmesh builder with lofts, airfoils, beveled fins & clean normals."""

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
        mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
        bevel_w: float = 0.0,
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

    def add_cyl_z(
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
        v0 = self.Vector(p0)
        v1 = self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1e-4:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_beam_between(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        width: float, depth: float, mat_idx: int, smooth: bool = False,
    ) -> None:
        v0 = self.Vector(p0)
        v1 = self.Vector(p1)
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

    def add_loft_x(
        self,
        stations: Sequence[Tuple[float, float, float, float, int]],
        segs: int,
        cap_start: bool = True,
        cap_end: bool = True,
        smooth: bool = True,
        bottom_flatten: float = 1.0,
    ) -> None:
        """Loft elliptical cross-sections along X. bottom_flatten < 1 flattens belly for blended wing-bodies."""
        rings: List[List] = []
        for x, ry, rz, cz, _mat in stations:
            ring = []
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                sa = math.sin(ang)
                z_scale = rz * (bottom_flatten if sa < 0.0 else 1.0)
                y = max(0.05, ry) * math.cos(ang)
                z = cz + max(0.05, z_scale) * sa
                ring.append(self.bm.verts.new((x, y, z)))
            rings.append(ring)

        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            mat_idx = stations[i][4]
            for s in range(segs):
                sn = (s + 1) % segs
                try:
                    f = self.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass

        if cap_start and rings:
            try:
                f = self.bm.faces.new(tuple(reversed(rings[0])))
                f.material_index = stations[0][4]
                f.smooth = False
            except ValueError:
                pass
        if cap_end and rings:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = stations[-1][4]
                f.smooth = False
            except ValueError:
                pass

    def add_revolved_x(
        self,
        profile_xr: Sequence[Tuple[float, float, int]],
        segs: int = 32,
        cap_start: bool = True,
        cap_end: bool = True,
        smooth: bool = True,
        cy: float = 0.0,
        cz: float = 0.0,
    ) -> None:
        """Revolve a (x, radius, mat_idx) profile around an axis parallel to X at (cy, cz)."""
        rings: List[List] = []
        for x, r, _m in profile_xr:
            rr = max(0.04, r)
            ring = []
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                ring.append(self.bm.verts.new((x, cy + rr * math.cos(ang), cz + rr * math.sin(ang))))
            rings.append(ring)

        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            mat_idx = profile_xr[i][2]
            for s in range(segs):
                sn = (s + 1) % segs
                try:
                    f = self.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass

        if cap_start and rings:
            try:
                f = self.bm.faces.new(tuple(reversed(rings[0])))
                f.material_index = profile_xr[0][2]
                f.smooth = False
            except ValueError:
                pass
        if cap_end and rings:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = profile_xr[-1][2]
                f.smooth = False
            except ValueError:
                pass

    def add_swept_wing(
        self,
        root_x: float, root_y: float, root_z: float, root_chord: float, root_thick: float,
        tip_x: float, tip_y: float, tip_z: float, tip_chord: float, tip_thick: float,
        mat_idx: int,
        n_span: int = 8,
        n_prof: int = 18,
        camber: float = 0.03,
        twist_tip_deg: float = 0.0,
        mirror_y: bool = True,
    ) -> None:
        """Build a NACA-cambered airfoil wing lofted cleanly from root to tip."""
        sides = (1.0, -1.0) if mirror_y else (1.0,)
        profile_pts: List[Tuple[float, float]] = []
        for i in range(n_prof):
            ang = (2.0 * math.pi * i) / n_prof
            xc = 0.5 * math.cos(ang)  # +0.5 LE, -0.5 TE
            t = 0.5 - xc              # 0 at LE, 1 at TE
            yt = 2.96 * (
                0.2969 * math.sqrt(max(1e-4, t))
                - 0.1260 * t
                - 0.3516 * t * t
                + 0.2843 * t**3
                - 0.1015 * t**4
            )
            yc = camber * 4.0 * t * (1.0 - t)
            z_norm = yc + (yt if math.sin(ang) >= 0.0 else -yt)
            profile_pts.append((xc, z_norm))

        for side in sides:
            rings = []
            for s in range(n_span + 1):
                u = s / n_span
                cx = root_x + (tip_x - root_x) * u
                cy = side * (root_y + (tip_y - root_y) * u)
                cz = root_z + (tip_z - root_z) * u
                chord = root_chord + (tip_chord - root_chord) * u
                thick = root_thick + (tip_thick - root_thick) * u
                tw = math.radians(twist_tip_deg * u)
                ct, st = math.cos(tw), math.sin(tw)
                ring = []
                for xc, zn in profile_pts:
                    lx = xc * chord
                    lz = zn * thick
                    rx = lx * ct - lz * st
                    rz = lx * st + lz * ct
                    ring.append(self.bm.verts.new((cx + rx, cy, cz + rz)))
                rings.append(ring)

            for i in range(len(rings) - 1):
                r0, r1 = rings[i], rings[i + 1]
                for p in range(n_prof):
                    pn = (p + 1) % n_prof
                    verts = (r0[p], r0[pn], r1[pn], r1[p]) if side > 0 else (r0[pn], r0[p], r1[p], r1[pn])
                    try:
                        f = self.bm.faces.new(verts)
                        f.material_index = mat_idx
                        f.smooth = True
                    except ValueError:
                        pass
            for end_ring, rev in ((rings[0], side > 0), (rings[-1], side < 0)):
                try:
                    f = self.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
                    f.material_index = mat_idx
                    f.smooth = False
                except ValueError:
                    pass

    def add_airfoil_fin(
        self,
        x_le_root: float, x_te_root: float, z_root: float,
        x_le_tip: float, x_te_tip: float, z_tip: float,
        y_center: float, root_thick: float, tip_thick: float,
        tilt_x_deg: float, mat_idx: int, mirror_y: bool = False,
        n_prof: int = 12,
    ) -> None:
        """Build a vertical/canted airfoil stabilizer fin from root (z_root) to tip (z_tip)."""
        sides = (1.0, -1.0) if mirror_y else (1.0,)
        profile_pts: List[Tuple[float, float]] = []
        for i in range(n_prof):
            ang = (2.0 * math.pi * i) / n_prof
            xc = 0.5 * math.cos(ang)  # +0.5 LE, -0.5 TE
            t = 0.5 - xc
            yt = 2.96 * (
                0.2969 * math.sqrt(max(1e-4, t))
                - 0.1260 * t
                - 0.3516 * t * t
                + 0.2843 * t**3
                - 0.1015 * t**4
            )
            profile_pts.append((xc, yt if math.sin(ang) >= 0.0 else -yt))

        for side in sides:
            rot = self.Euler((math.radians(tilt_x_deg * side), 0.0, 0.0), "XYZ").to_matrix()
            anchor = self.Vector((0.5 * (x_le_root + x_te_root), side * y_center, z_root))
            rings = []
            for u in (0.0, 0.5, 1.0):
                le = x_le_root + (x_le_tip - x_le_root) * u
                te = x_te_root + (x_te_tip - x_te_root) * u
                cx = 0.5 * (le + te)
                chord = abs(le - te)
                thick = root_thick + (tip_thick - root_thick) * u
                cz = z_root + (z_tip - z_root) * u
                ring = []
                for xc, yn in profile_pts:
                    p_local = self.Vector((cx + xc * chord, side * y_center + yn * thick, cz))
                    p_rot = anchor + rot @ (p_local - anchor)
                    ring.append(self.bm.verts.new(p_rot))
                rings.append(ring)

            for i in range(len(rings) - 1):
                r0, r1 = rings[i], rings[i + 1]
                for p in range(n_prof):
                    pn = (p + 1) % n_prof
                    try:
                        f = self.bm.faces.new((r0[p], r0[pn], r1[pn], r1[p]))
                        f.material_index = mat_idx
                        f.smooth = True
                    except ValueError:
                        pass
            for end_ring, rev in ((rings[0], True), (rings[-1], False)):
                try:
                    f = self.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
                    f.material_index = mat_idx
                    f.smooth = False
                except ValueError:
                    pass

    def add_sculpted_propeller(
        self, cx: float, cy: float, cz: float, n_blades: int, radius: float,
        max_chord: float, mat_blade: int, mat_hub: int, axis: str = "X",
        pitch_root_deg: float = 28.0, pitch_tip_deg: float = 12.0,
        spinner_back: float = 7.0, spinner_front: float = 11.0,
    ) -> None:
        """True lofted airfoil-blade propeller with twist distribution and tapered spinner."""
        if axis == "X":
            self.add_cyl_x(cx - spinner_back, cx + spinner_front, cy, cz, radius * 0.14, radius * 0.03, 18, mat_hub)
        else:
            self.add_cyl_z(cx, cy, cz + 1.5, radius * 0.15, radius * 0.11, 4.5, 16, mat_hub)

        n_prof = 10
        prof = []
        for i in range(n_prof):
            ang = (2.0 * math.pi * i) / n_prof
            xc = 0.5 * math.cos(ang)
            t = 0.5 - xc
            yt = 2.6 * (0.2969 * math.sqrt(max(1e-4, t)) - 0.1260 * t - 0.3516 * t * t + 0.2843 * t**3 - 0.1015 * t**4)
            prof.append((xc, yt if math.sin(ang) >= 0.0 else -yt))

        radial_stations = [
            (0.12, 0.42, 0.32, 1.0),
            (0.32, 0.92, 0.20, 0.72),
            (0.60, 1.00, 0.15, 0.40),
            (0.85, 0.76, 0.12, 0.15),
            (1.00, 0.28, 0.08, 0.0),
        ]

        for b in range(n_blades):
            ang_b = (2.0 * math.pi * b) / n_blades
            rings = []
            for r_frac, c_frac, th_frac, twist_w in radial_stations:
                r = radius * r_frac
                chord = max_chord * c_frac
                thick = max_chord * th_frac
                pitch = math.radians(pitch_tip_deg + (pitch_root_deg - pitch_tip_deg) * twist_w)
                cp, sp = math.cos(pitch), math.sin(pitch)
                ring = []
                for xc, tn in prof:
                    lc = xc * chord
                    lt = tn * thick
                    if axis == "X":
                        # Local blade span along +Y, chord along Z, thickness along X
                        lx = lt * cp - lc * sp
                        lz = lt * sp + lc * cp
                        ca, sa = math.cos(ang_b), math.sin(ang_b)
                        wy = cy + r * ca - lz * sa
                        wz = cz + r * sa + lz * ca
                        ring.append(self.bm.verts.new((cx + lx, wy, wz)))
                    else:
                        # Quadrotor prop: span along radial XY, chord tangent, thickness along Z
                        ly = lc * cp - lt * sp
                        lz = lc * sp + lt * cp
                        ca, sa = math.cos(ang_b), math.sin(ang_b)
                        wx = cx + r * ca - ly * sa
                        wy = cy + r * sa + ly * ca
                        ring.append(self.bm.verts.new((wx, wy, cz + lz)))
                rings.append(ring)

            for i in range(len(rings) - 1):
                r0, r1 = rings[i], rings[i + 1]
                for p in range(n_prof):
                    pn = (p + 1) % n_prof
                    try:
                        f = self.bm.faces.new((r0[p], r0[pn], r1[pn], r1[p]))
                        f.material_index = mat_blade
                        f.smooth = True
                    except ValueError:
                        pass
            for end_ring, rev in ((rings[0], True), (rings[-1], False)):
                try:
                    f = self.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
                    f.material_index = mat_blade
                    f.smooth = False
                except ValueError:
                    pass

    def finalize(self, bpy, name: str, mats: Sequence, tile_cm: float = 100.0):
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
# 1. SM_WW3_Drone_Shahed (Authentic Shahed-136 / Geran-2, ~3.5m x 2.5m)
# ==============================================================================
def build_drone_shahed(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Shahed_Body",    (0.46, 0.45, 0.39, 1.0), 0.08, 0.56, 0.48, (0, 0, 0), 0.0),
        ("Mat_Shahed_Radome",  (0.16, 0.17, 0.18, 1.0), 0.12, 0.40, 0.55, (0, 0, 0), 0.0),
        ("Mat_Shahed_Prop",    (0.22, 0.15, 0.10, 1.0), 0.05, 0.38, 0.52, (0, 0, 0), 0.0),
        ("Mat_Shahed_Metal",   (0.32, 0.33, 0.35, 1.0), 0.85, 0.32, 0.65, (0, 0, 0), 0.0),
        ("Mat_Shahed_Stencil", (0.14, 0.15, 0.14, 1.0), 0.05, 0.62, 0.42, (0, 0, 0), 0.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # 1. Blended central dorsal teardrop spine + ogive radome nose (-165 to +175 cm -> 3.4m hull + prop/pitot ~3.55m)
    fuselage = [
        (-164.0, 12.0, 10.5,  2.5, 3),  # Rear aluminum engine firewall
        (-145.0, 15.5, 14.0,  3.0, 0),
        (-100.0, 19.5, 16.5,  3.2, 0),
        ( -25.0, 22.0, 18.0,  3.0, 0),  # Mid fuselage spine
        (  55.0, 20.5, 17.0,  2.4, 0),
        (  74.0, 19.2, 16.2,  2.1, 4),  # Flush dark tactical stencil band
        (  84.0, 18.5, 15.6,  1.9, 0),
        ( 108.0, 16.5, 14.5,  1.6, 0),
        ( 138.0, 12.8, 12.0,  0.8, 1),  # Dark composite ogive radome begins
        ( 160.0,  7.5,  7.5,  0.2, 1),
        ( 174.0,  2.2,  2.2,  0.0, 1),  # Sharp nose apex
    ]
    m.add_loft_x(fuselage, segs=28, cap_start=True, cap_end=True, smooth=True, bottom_flatten=0.72)

    # Fine brass/metal pitot probe on nose tip + small dorsal CRPA GPS antenna fairing
    m.add_cyl_x(173.0, 191.0, 0.0, 0.0, 0.9, 0.4, 10, mat_idx=3)
    m.add_sphere(35.0, 0.0, 18.5, 8.0, 16, 10, mat_idx=1, sx=1.8, sy=0.75, sz=0.45)  # Dorsal GPS blister

    # 2. Smoothly blended cropped-tip triangular delta wing (~250 cm span -> y = +/-125 cm, ~55 deg LE sweep)
    # Root chord from +102 to -150 (chord 252), tip chord from -56 to -150 (chord 94) -> LE sweep = atan(158/113) = 54.4 deg!
    m.add_swept_wing(
        root_x=-24.0, root_y=10.0, root_z=0.5, root_chord=252.0, root_thick=16.5,
        tip_x=-103.0, tip_y=125.0, tip_z=0.0, tip_chord=94.0, tip_thick=5.5,
        mat_idx=0, n_span=10, n_prof=20, camber=0.025, mirror_y=True,
    )

    # Elevon hinge-line recessed trim strips along straight trailing edge (both sides)
    for side in (-1.0, 1.0):
        m.add_box(-145.0, side * 68.0, 0.8, 10.0, 76.0, 1.6, mat_idx=4)
        # Wing tactical tip warning stripe
        m.add_box(-102.0, side * 119.0, 0.4, 76.0, 3.6, 3.8, mat_idx=4)

    # 3. SIGNATURE SHAHED-136 WINGTIP ENDPLATE STABILIZERS extending BOTH ABOVE AND BELOW wingtips (~56cm tall!)
    # Upper fin half (z=0 to +33) + lower fin half (z=0 to -24), swept leading edge, cropped tip
    for z0, z1, le0, te0, le1, te1 in [
        (0.0,  33.0, -52.0, -152.0, -82.0, -162.0),  # Upper wingtip stabilizer
        (0.0, -24.0, -55.0, -152.0, -85.0, -159.0),  # Lower wingtip stabilizer
    ]:
        m.add_airfoil_fin(
            x_le_root=le0, x_te_root=te0, z_root=z0,
            x_le_tip=le1, x_te_tip=te1, z_tip=z1,
            y_center=125.0, root_thick=3.6, tip_thick=2.0,
            tilt_x_deg=3.0, mat_idx=0, mirror_y=True, n_prof=14,
        )

    # 4. MD-550 4-cylinder boxer pusher engine housing at rear dorsal tail (streamlined cowling)
    m.add_loft_x(
        [
            (-164.0,  9.0, 6.0, 13.0, 1),
            (-154.0, 11.5, 8.0, 13.5, 1),
            (-126.0, 11.5, 8.0, 13.5, 1),
            (-114.0,  8.0, 5.5, 12.0, 1),
        ],
        segs=16, cap_start=True, cap_end=True, smooth=True,
    )
    m.add_box(-118.0, 0.0, 14.5, 3.5, 14.0, 5.5, mat_idx=3)                 # Forward cooling intake louver grille
    # 4 protruding boxer cylinder heads (2 left, 2 right) + twin angled metal exhaust stubs
    for sx in (-136.0, -150.0):
        for sy in (-13.5, 13.5):
            m.add_box(sx, sy, 12.0, 7.5, 7.0, 6.0, mat_idx=3, bevel_w=0.6)
    for sy in (-7.5, 7.5):
        m.add_strut((-154.0, sy, 11.0), (-170.0, sy * 1.35, 6.5), 2.0, 1.7, 10, mat_idx=3)

    # 5. Detailed 2-blade carved laminated wood/carbon rear pusher propeller + tapered aluminum spinner
    m.add_sculpted_propeller(
        cx=-172.0, cy=0.0, cz=2.5, n_blades=2, radius=40.0, max_chord=7.8,
        mat_blade=2, mat_hub=3, axis="X", pitch_root_deg=26.0, pitch_tip_deg=11.0,
        spinner_back=13.0, spinner_front=7.0,
    )

    obj = m.finalize(bpy, "SM_WW3_Drone_Shahed", mats, tile_cm=90.0)
    return obj, mat_meta


# ==============================================================================
# 2. SM_WW3_Drone_FPV (Combat Quadrotor FPV + PG-7VL RPG Warhead, ~0.68m span)
# ==============================================================================
def build_drone_fpv(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Carbon",        (0.10, 0.10, 0.11, 1.0), 0.20, 0.36, 0.55, (0, 0, 0), 0.0),
        ("Mat_FPV_Metal",     (0.58, 0.60, 0.64, 1.0), 0.90, 0.28, 0.70, (0, 0, 0), 0.0),
        ("Mat_Battery",       (0.12, 0.12, 0.13, 1.0), 0.05, 0.50, 0.45, (0, 0, 0), 0.0),
        ("Mat_BatteryStrap",  (0.84, 0.64, 0.08, 1.0), 0.04, 0.58, 0.40, (0, 0, 0), 0.0),
        ("Mat_OpticGlass",    (0.05, 0.20, 0.32, 1.0), 0.45, 0.08, 0.92, (0.03, 0.16, 0.28), 0.40),
        ("Mat_Warhead_Olive", (0.22, 0.27, 0.18, 1.0), 0.18, 0.52, 0.45, (0, 0, 0), 0.0),
        ("Mat_Brass",         (0.76, 0.58, 0.20, 1.0), 0.92, 0.25, 0.72, (0, 0, 0), 0.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # 1. Realistic X-frame top & bottom carbon plates + aluminum standoffs
    m.add_box(0.0, 0.0, 0.0, 22.0, 13.0, 0.7, mat_idx=0, bevel_w=0.2)     # Bottom carbon main plate
    m.add_box(0.0, 0.0, 4.8, 19.5, 10.5, 0.55, mat_idx=0, bevel_w=0.15)   # Top carbon plate
    m.add_box(0.0, 0.0, 1.6, 14.0,  9.5, 1.6, mat_idx=2)                  # FC/ESC stack + capacitor
    for sx in (-7.8, 0.0, 7.8):
        for sy in (-4.4, 4.4):
            m.add_cyl_z(sx, sy, 2.4, 0.55, 0.55, 4.8, 8, mat_idx=1)       # Knurled aluminum standoffs

    # 2. 4 X-frame carbon arms, gusset plates, brushless bell motors & 3-blade pitched propellers
    # Motor positions at (+/-16.5, +/-16.5) -> diagonal 46.7 cm; 11.5cm radius props -> ~68 cm overall diagonal span
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            ax = sx * 16.5
            ay = sy * 16.5
            m.add_beam_between((sx * 4.5, sy * 3.5, 0.2), (ax, ay, 0.8), 2.0, 0.65, mat_idx=0)
            # Arm motor guard disc + brushless motor base & bell + anodized prop nut
            m.add_cyl_z(ax, ay, 0.9, 2.8, 2.6, 0.7, 14, mat_idx=0)
            m.add_cyl_z(ax, ay, 2.0, 2.1, 2.1, 1.2, 16, mat_idx=6)        # Copper stator peek
            m.add_cyl_z(ax, ay, 3.2, 2.2, 2.1, 1.8, 16, mat_idx=1)        # Brushless aluminum bell
            m.add_sculpted_propeller(
                cx=ax, cy=ay, cz=4.4, n_blades=3, radius=11.8, max_chord=2.3,
                mat_blade=0, mat_hub=1, axis="Z", pitch_root_deg=24.0, pitch_tip_deg=11.0,
            )
            # Compact carbon landing bumper under each motor
            m.add_cyl_z(ax, ay, -1.6, 0.65, 0.5, 3.2, 8, mat_idx=0)

    # 3. Front angled FPV camera cage + glass lens
    for sy in (-2.4, 2.4):
        m.add_box(10.8, sy, 2.5, 3.6, 0.45, 4.4, mat_idx=1, ry=24.0)      # Side cage brackets
    m.add_box(10.8, 0.0, 2.6, 3.4, 4.2, 4.0, mat_idx=0, ry=24.0)          # Camera body
    m.add_cyl_x(11.8, 14.2, 0.0, 3.1, 1.7, 1.5, 14, mat_idx=4)            # Wide-angle glass lens

    # 4. Top-mounted 6S LiPo battery pack + yellow Velcro strap
    m.add_box(-0.8, 0.0, 7.6, 12.0, 5.4, 4.8, mat_idx=2, bevel_w=0.3)
    m.add_box(-0.8, 0.0, 7.6, 2.4,  5.8, 5.2, mat_idx=3)

    # 5. Rear VTX pagoda/lollipop antenna + dual diversity dipole T-antenna
    m.add_strut((-9.5, 0.0, 4.8), (-14.5, 0.0, 12.5), 0.45, 0.38, 8, mat_idx=1)
    m.add_cyl_z(-14.8, 0.0, 13.0, 1.6, 1.4, 1.8, 14, mat_idx=3)           # Pagoda / lollipop cap
    m.add_strut((-10.0, 0.0, 1.0), (-15.0, 0.0, 1.0), 0.35, 0.35, 6, mat_idx=0)
    m.add_cyl_z(-15.2, 0.0, 1.0, 0.35, 0.35, 13.0, 8, mat_idx=0, rx=90.0) # Immortal-T dipole

    # 6. Slung PG-7VL / RPG-7 warhead strapped beneath belly (+X nose forward, centered at z = -6.8 cm)
    rpg_profile = [
        (-33.0, 1.4, 1),   # Rear stabilizer tail tube
        (-20.0, 1.6, 1),
        (-16.0, 3.4, 5),   # Tapered rear motor section
        ( -2.0, 5.4, 5),   # Bulged PG-7VL shaped-charge cone
        ( 12.5, 3.2, 5),   # Forward ballistic nose cap
        ( 19.5, 1.3, 6),   # Brass piezo nose probe
        ( 22.0, 0.8, 6),
    ]
    m.add_revolved_x(rpg_profile, segs=22, cz=-6.8)

    # Rear folded RPG fins + black zip-tie straps around warhead & bottom plate
    m.add_box(-30.0, 0.0, -6.8, 5.5, 7.2, 0.4, mat_idx=1)
    m.add_box(-30.0, 0.0, -6.8, 5.5, 0.4, 7.2, mat_idx=1)
    for sx in (-6.5, 4.5):
        m.add_torus_ring(sx, 0.0, -5.8, 5.8, 0.45, 20, 6, mat_idx=0, ry=90.0)  # Heavy zip-tie strap loop

    obj = m.finalize(bpy, "SM_WW3_Drone_FPV", mats, tile_cm=40.0)
    return obj, mat_meta


# ==============================================================================
# 3. SM_WW3_Missile_Cruise (Tomahawk / Kalibr / SCALP, ~5.6m)
# ==============================================================================
def build_missile_cruise(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Missile_Body",       (0.48, 0.50, 0.52, 1.0), 0.16, 0.42, 0.55, (0, 0, 0), 0.0),
        ("Mat_Missile_Nose",       (0.18, 0.19, 0.21, 1.0), 0.12, 0.36, 0.58, (0, 0, 0), 0.0),
        ("Mat_Missile_YellowBand", (0.82, 0.64, 0.12, 1.0), 0.08, 0.46, 0.48, (0, 0, 0), 0.0),
        ("Mat_Missile_RedBand",    (0.74, 0.15, 0.10, 1.0), 0.08, 0.46, 0.48, (0, 0, 0), 0.0),
        ("Mat_Missile_Nozzle",     (0.14, 0.14, 0.16, 1.0), 0.88, 0.34, 0.65, (0, 0, 0), 0.0),
        ("Mat_Missile_Glow",       (1.00, 0.46, 0.10, 1.0), 0.00, 0.25, 0.00, (1.00, 0.42, 0.08), 6.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # Smooth 560 cm fuselage (-280 to +280 cm, r = 26 cm) with ogive nose & warhead bands
    profile = [
        (-280.0, 20.0, 4),  # Booster tail adapter ring
        (-258.0, 26.0, 0),
        ( 138.0, 26.0, 0),
        ( 148.0, 26.0, 2),  # Yellow HE band
        ( 160.0, 26.0, 0),
        ( 168.0, 26.0, 3),  # Red armed warhead band
        ( 180.0, 26.0, 0),
        ( 200.0, 25.5, 1),  # Dark RAM ogive nose cone
        ( 228.0, 22.0, 1),
        ( 256.0, 14.5, 1),
        ( 274.0,  6.2, 1),
        ( 282.0,  1.6, 1),
    ]
    m.add_revolved_x(profile, segs=32)

    # Recessed panel seam collar rings
    for rx in (-180.0, -50.0, 75.0, 198.0):
        m.add_cyl_x(rx - 1.5, rx + 1.5, 0.0, 0.0, 26.3, 26.3, 32, mat_idx=1)

    # Deployed mid-body swept planar wings (~260 cm span)
    m.add_swept_wing(
        root_x=15.0, root_y=23.0, root_z=0.0, root_chord=64.0, root_thick=6.5,
        tip_x=-38.0, tip_y=130.0, tip_z=2.0, tip_chord=30.0, tip_thick=3.2,
        mat_idx=0, n_span=6, n_prof=16, camber=0.02, mirror_y=True,
    )
    # Wing root fairing fillets
    for side in (-1.0, 1.0):
        m.add_box(12.0, side * 25.0, 0.0, 72.0, 8.0, 9.0, mat_idx=0, bevel_w=1.2)

    # Ventral recessed turbojet air intake scoop under aft fuselage (streamlined lofted nacelle)
    m.add_loft_x(
        [
            (-185.0,  7.5, 5.0, -25.0, 0),
            (-145.0, 10.5, 7.5, -28.0, 0),
            ( -90.0, 10.0, 7.2, -28.5, 0),
            ( -86.0,  8.5, 6.0, -28.5, 4),  # Dark intake throat lip
        ],
        segs=16, cap_start=True, cap_end=True, smooth=True,
    )

    # Cruciform X-tail control fins (45, 135, 225, 315 deg)
    for ang in (45.0, 135.0, 225.0, 315.0):
        m.add_airfoil_fin(
            x_le_root=-208.0, x_te_root=-262.0, z_root=22.0,
            x_le_tip=-234.0, x_te_tip=-268.0, z_tip=60.0,
            y_center=0.0, root_thick=3.2, tip_thick=1.8,
            tilt_x_deg=ang, mat_idx=1, mirror_y=False, n_prof=10,
        )

    # Rear exhaust nozzle ring + glowing hot inner core
    m.add_cyl_x(-296.0, -278.0, 0.0, 0.0, 18.0, 15.0, 24, mat_idx=4)
    m.add_cyl_x(-298.0, -288.0, 0.0, 0.0, 12.0, 12.0, 20, mat_idx=5)

    obj = m.finalize(bpy, "SM_WW3_Missile_Cruise", mats, tile_cm=100.0)
    return obj, mat_meta


# ==============================================================================
# 4. SM_WW3_Missile_Ballistic (Shahab-3 / Fateh-110 / Iskander, ~9.0m)
# ==============================================================================
def build_missile_ballistic(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Ballistic_Body",       (0.28, 0.31, 0.23, 1.0), 0.18, 0.50, 0.48, (0, 0, 0), 0.0),
        ("Mat_Ballistic_Heatshield", (0.12, 0.13, 0.14, 1.0), 0.22, 0.38, 0.55, (0, 0, 0), 0.0),
        ("Mat_Ballistic_Band",       (0.76, 0.62, 0.18, 1.0), 0.10, 0.44, 0.46, (0, 0, 0), 0.0),
        ("Mat_Ballistic_Metal",      (0.22, 0.23, 0.25, 1.0), 0.86, 0.34, 0.64, (0, 0, 0), 0.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # Heavy tactical ballistic missile (-435 to +450 cm, ~9.0m total with nozzle, r=44cm -> 0.88m diameter)
    profile = [
        (-435.0, 48.0, 3),  # Flared aft booster skirt
        (-390.0, 44.0, 0),
        (-135.0, 44.0, 0),
        (-115.0, 44.0, 2),  # Tactical calibration stripe 1
        ( -98.0, 44.0, 0),
        ( 140.0, 44.0, 0),
        ( 162.0, 44.0, 2),  # Tactical calibration stripe 2
        ( 185.0, 46.0, 3),  # RV stage separation flange collar
        ( 195.0, 43.0, 0),  # Triconic RV lower cone
        ( 290.0, 31.0, 0),
        ( 350.0, 22.0, 1),  # Dark carbon-phenolic heat-shield cone
        ( 425.0,  7.5, 1),
        ( 450.0,  2.2, 1),  # RV nose cap
    ]
    m.add_revolved_x(profile, segs=32)

    # Structural ring ribs + dorsal telemetry cable raceway spine (stops cleanly before RV flange)
    for rx in (-340.0, -230.0, -10.0, 100.0):
        m.add_cyl_x(rx - 4.0, rx + 4.0, 0.0, 0.0, 45.4, 45.4, 32, mat_idx=3)
    m.add_box(-110.0, 0.0, 45.0, 560.0, 10.0, 6.0, mat_idx=3, bevel_w=0.8)

    # 4 Large swept delta tail aerodynamic fins
    for ang in (45.0, 135.0, 225.0, 315.0):
        m.add_airfoil_fin(
            x_le_root=-290.0, x_te_root=-422.0, z_root=42.0,
            x_le_tip=-368.0, x_te_tip=-434.0, z_tip=118.0,
            y_center=0.0, root_thick=5.2, tip_thick=2.2,
            tilt_x_deg=ang, mat_idx=3, mirror_y=False, n_prof=12,
        )

    # 4 Small forward guidance canards at RV base (Fateh-110 / Iskander signature)
    for ang in (45.0, 135.0, 225.0, 315.0):
        m.add_airfoil_fin(
            x_le_root=178.0, x_te_root=132.0, z_root=42.0,
            x_le_tip=156.0, x_te_tip=128.0, z_tip=74.0,
            y_center=0.0, root_thick=3.0, tip_thick=1.4,
            tilt_x_deg=ang, mat_idx=3, mirror_y=False, n_prof=10,
        )

    # Wide flared rocket bell nozzle at -X
    m.add_cyl_x(-448.0, -432.0, 0.0, 0.0, 26.0, 32.0, 24, mat_idx=3)  # Throat
    m.add_cyl_x(-486.0, -448.0, 0.0, 0.0, 42.0, 26.0, 24, mat_idx=3)  # Flared bell
    m.add_cyl_x(-487.0, -460.0, 0.0, 0.0, 36.0, 20.0, 20, mat_idx=1)  # Dark inner nozzle throat

    obj = m.finalize(bpy, "SM_WW3_Missile_Ballistic", mats, tile_cm=120.0)
    return obj, mat_meta


# ==============================================================================
# 5. SM_WW3_Shell_Artillery (155mm M795 Artillery Shell, ~1.4m, ZERO wings/nozzle)
# ==============================================================================
def build_shell_artillery(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Shell_Olive",   (0.24, 0.28, 0.20, 1.0), 0.35, 0.46, 0.52, (0, 0, 0), 0.0),
        ("Mat_Shell_Copper",  (0.78, 0.42, 0.22, 1.0), 0.95, 0.22, 0.78, (0, 0, 0), 0.0),
        ("Mat_Shell_Brass",   (0.76, 0.58, 0.20, 1.0), 0.92, 0.24, 0.74, (0, 0, 0), 0.0),
        ("Mat_Shell_Stencil", (0.76, 0.60, 0.14, 1.0), 0.10, 0.52, 0.45, (0, 0, 0), 0.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # True 155mm M795 profile scaled cleanly to 140 cm length (-70 to +70 cm, r=12.0 cm)
    # Boat-tail base -> copper obturating driving band -> steel cylindrical wall -> tangent ogive -> brass PD fuze
    profile = [
        (-70.0, 10.0, 0),   # Boat-tail flat base
        (-57.0, 12.0, 0),   # Boat-tail transition
        (-55.5, 12.0, 1),   # Copper obturating driving band start
        (-49.5, 12.3, 1),   # Copper driving band proud ridge
        (-48.5, 12.0, 0),   # Steel body cylindrical section
        ( -4.0, 12.0, 0),
        (  0.0, 12.0, 3),   # Yellow HE stencil ring
        (  4.5, 12.0, 0),
        (  8.0, 12.15, 0),  # Machined bourrelet band
        ( 12.0, 11.95, 0),
        # Smooth tangent-ogive curve from x=12 (r=11.95) to x=51 (r=3.8)
        ( 20.0, 11.2, 0),
        ( 28.0,  9.9, 0),
        ( 36.0,  8.1, 0),
        ( 44.0,  5.9, 0),
        ( 51.0,  3.8, 2),   # M739A1 brass PD fuze base flange
        ( 54.0,  4.1, 2),   # Wrench-flat collar
        ( 57.5,  3.3, 2),   # Tapered brass ogive fuze body
        ( 64.0,  2.1, 2),
        ( 68.5,  1.2, 2),
        ( 70.0,  0.8, 2),   # Blunt impact striker tip
    ]
    m.add_revolved_x(profile, segs=36)

    # Fine circumferential grooves on copper driving band for close-up authenticity
    for gx in (-54.0, -52.5, -51.0):
        m.add_torus_ring(gx, 0.0, 0.0, 12.25, 0.14, 32, 6, mat_idx=1, ry=90.0)

    obj = m.finalize(bpy, "SM_WW3_Shell_Artillery", mats, tile_cm=50.0)
    return obj, mat_meta


# ==============================================================================
# 6. SM_WW3_OilDerrick (Industrial Oil Pumpjack + Storage Tank, ~7.6m x 4.6m x 7.4m)
# ==============================================================================
def build_oil_derrick(bpy, bmesh, Euler, Matrix, Vector):
    defs: Sequence[MatDef] = [
        ("Mat_Derrick_Steel",        (0.24, 0.26, 0.28, 1.0), 0.82, 0.46, 0.60, (0, 0, 0), 0.0),
        ("Mat_Derrick_Rust",         (0.36, 0.19, 0.12, 1.0), 0.45, 0.72, 0.42, (0, 0, 0), 0.0),
        ("Mat_Derrick_SafetyYellow", (0.78, 0.58, 0.12, 1.0), 0.15, 0.44, 0.50, (0, 0, 0), 0.0),
        ("Mat_Derrick_Concrete",     (0.32, 0.31, 0.29, 1.0), 0.02, 0.88, 0.30, (0, 0, 0), 0.0),
        ("Mat_Derrick_Tank",         (0.52, 0.50, 0.44, 1.0), 0.25, 0.55, 0.48, (0, 0, 0), 0.0),
    ]
    mats, mat_meta = _create_materials(bpy, defs)
    m = RealismModeler(bmesh, Euler, Matrix, Vector)

    # 1. Concrete foundation pad (z = 0..28 cm, footprint ~760 x 460 cm)
    m.add_box(0.0, 0.0, 14.0, 760.0, 460.0, 28.0, mat_idx=3, bevel_w=3.0)
    # Pumpjack steel skid rails along Y = -75 cm
    py = -75.0
    m.add_box(-60.0, py, 36.0, 520.0, 110.0, 16.0, mat_idx=0, bevel_w=1.5)

    # 2. Heavy A-frame samson post (x = -40, rising from z = 44 up to saddle bearing at z = 490)
    sx_top = -40.0
    sz_top = 490.0
    leg_bases = [
        (-135.0, py - 52.0, 44.0),
        (-135.0, py + 52.0, 44.0),
        (  55.0, py - 52.0, 44.0),
        (  55.0, py + 52.0, 44.0),
    ]
    leg_tops = [
        (sx_top - 14.0, py - 22.0, sz_top),
        (sx_top - 14.0, py + 22.0, sz_top),
        (sx_top + 14.0, py - 22.0, sz_top),
        (sx_top + 14.0, py + 22.0, sz_top),
    ]
    for b_pt, t_pt in zip(leg_bases, leg_tops):
        m.add_beam_between(b_pt, t_pt, 16.0, 16.0, mat_idx=0)
    # Horizontal & diagonal A-frame cross braces
    for frac in (0.35, 0.70):
        pts = [tuple(b[k] + (t[k] - b[k]) * frac for k in range(3)) for b, t in zip(leg_bases, leg_tops)]
        m.add_beam_between(pts[0], pts[1], 10.0, 10.0, mat_idx=1)
        m.add_beam_between(pts[2], pts[3], 10.0, 10.0, mat_idx=1)
        m.add_beam_between(pts[0], pts[2], 10.0, 10.0, mat_idx=1)
        m.add_beam_between(pts[1], pts[3], 10.0, 10.0, mat_idx=1)
    # Saddle bearing block at top of samson post
    m.add_box(sx_top, py, sz_top + 12.0, 48.0, 58.0, 26.0, mat_idx=1, bevel_w=2.0)

    # 3. Tilted walking beam (pivoted at (sx_top, py, sz_top+24), tilted +14 deg nose-up so horsehead reaches ~6.1m)
    tilt_deg = 14.0
    tr = math.radians(tilt_deg)
    ct, st = math.cos(tr), math.sin(tr)
    pivot = (sx_top, py, sz_top + 26.0)

    def beam_pt(local_x: float, local_z: float) -> Tuple[float, float, float]:
        return (pivot[0] + local_x * ct - local_z * st, pivot[1], pivot[2] + local_x * st + local_z * ct)

    # Main I-beam web + upper/lower flanges along walking beam (local_x = -235..+205)
    m.add_box(*beam_pt(-15.0, 0.0), 440.0, 18.0, 38.0, mat_idx=0, ry=-tilt_deg)
    m.add_box(*beam_pt(-15.0, 21.0), 445.0, 34.0, 6.0, mat_idx=1, ry=-tilt_deg)
    m.add_box(*beam_pt(-15.0, -21.0), 445.0, 34.0, 6.0, mat_idx=1, ry=-tilt_deg)

    # Iconic smooth curved horsehead at front of walking beam (lofted solid crescent plate)
    hh_segs = 14
    hh_front_rings = []
    for i in range(hh_segs + 1):
        u = i / hh_segs
        ang = math.radians(-58.0 + 116.0 * u)
        ca, sa = math.cos(ang), math.sin(ang)
        outer_pt = beam_pt(198.0 + 62.0 * ca, 78.0 * sa)
        inner_pt = beam_pt(198.0 + 36.0 * ca, 54.0 * sa)
        ring = []
        for y_off in (-15.0, 15.0):
            ring.append(m.bm.verts.new((outer_pt[0], outer_pt[1] + y_off, outer_pt[2])))
        for y_off in (15.0, -15.0):
            ring.append(m.bm.verts.new((inner_pt[0], inner_pt[1] + y_off, inner_pt[2])))
        hh_front_rings.append(ring)
    for i in range(hh_segs):
        r0, r1 = hh_front_rings[i], hh_front_rings[i + 1]
        for k in range(4):
            kn = (k + 1) % 4
            try:
                f = m.bm.faces.new((r0[k], r0[kn], r1[kn], r1[k]))
                f.material_index = 2
                f.smooth = False
            except ValueError:
                pass
    for end_r, rev in ((hh_front_rings[0], True), (hh_front_rings[-1], False)):
        try:
            f = m.bm.faces.new(tuple(reversed(end_r)) if rev else tuple(end_r))
            f.material_index = 2
            f.smooth = False
        except ValueError:
            pass
    # Horsehead radial bracing arms back to beam
    for lz in (-52.0, 0.0, 52.0):
        m.add_beam_between(beam_pt(190.0, 0.0), beam_pt(232.0, lz), 10.0, 22.0, mat_idx=0)

    # 4. Bridle cables + polished rod + Christmas-tree wellhead at front (x = +215)
    wx = beam_pt(255.0, -45.0)[0]
    m.add_strut((wx, py - 8.0, 175.0), beam_pt(255.0, -35.0), 1.8, 1.8, 8, mat_idx=0)
    m.add_strut((wx, py + 8.0, 175.0), beam_pt(255.0, -35.0), 1.8, 1.8, 8, mat_idx=0)
    m.add_box(wx, py, 172.0, 14.0, 24.0, 8.0, mat_idx=2)                  # Carrier bar
    m.add_cyl_z(wx, py, 115.0, 2.4, 2.4, 120.0, 10, mat_idx=0)            # Polished rod
    # Christmas-tree wellhead stack & flanged valves
    m.add_cyl_z(wx, py, 60.0, 18.0, 18.0, 64.0, 14, mat_idx=1)            # Wellhead casing
    m.add_cyl_z(wx, py, 82.0, 24.0, 24.0, 10.0, 14, mat_idx=0)            # Bolted flange
    for vz in (62.0, 96.0):
        m.add_cyl_x(wx - 28.0, wx + 28.0, py, vz, 5.5, 5.5, 10, mat_idx=1)
        m.add_torus_ring(wx + 29.0, py, vz, 11.0, 2.0, 16, 6, mat_idx=2, ry=90.0)  # Yellow valve handwheel

    # 5. Rear equalizer, twin pitman arms & heavy rotary counterweight crank
    eq_pt = beam_pt(-230.0, -8.0)
    m.add_box(eq_pt[0], py, eq_pt[2], 24.0, 120.0, 18.0, mat_idx=1)       # Equalizer cross-beam
    crank_cx = -255.0
    crank_cz = 140.0
    # Gear reducer pedestal & housing
    m.add_box(crank_cx, py, 88.0, 95.0, 82.0, 88.0, mat_idx=0, bevel_w=2.0)
    m.add_cyl_z(crank_cx, py, crank_cz, 16.0, 16.0, 130.0, 14, mat_idx=1, rx=90.0)  # Crank axle
    for side in (-1.0, 1.0):
        cy_arm = py + side * 56.0
        # Crank arm + massive cast counterweight slab angled backward/downward
        m.add_beam_between((crank_cx, cy_arm, crank_cz), (crank_cx - 85.0, cy_arm, crank_cz - 55.0), 22.0, 32.0, mat_idx=0)
        m.add_box(crank_cx - 75.0, cy_arm, crank_cz - 50.0, 72.0, 24.0, 56.0, mat_idx=2, ry=-32.0, bevel_w=2.5)
        # Pitman arm connecting crank pin up to equalizer
        m.add_beam_between((crank_cx + 35.0, cy_arm, crank_cz + 30.0), (eq_pt[0], cy_arm, eq_pt[2]), 10.0, 10.0, mat_idx=1)

    # Rear electric motor + belt guard
    m.add_cyl_z(-335.0, py, 64.0, 22.0, 22.0, 58.0, 14, mat_idx=1, ry=90.0)
    m.add_box(-305.0, py - 38.0, 92.0, 95.0, 14.0, 76.0, mat_idx=2, ry=15.0, bevel_w=1.5)

    # 6. Adjacent weathered cylindrical steel oil storage tank + service mast + safety railing + pipelines
    tx, ty = -145.0, 125.0
    tank_r = 92.0
    tank_h = 460.0
    # Concrete tank ring base + cylindrical riveted tank + conical dome roof
    m.add_cyl_z(tx, ty, 34.0, tank_r + 8.0, tank_r + 8.0, 14.0, 28, mat_idx=3)
    m.add_cyl_z(tx, ty, 40.0 + 0.5 * tank_h, tank_r, tank_r, tank_h, 28, mat_idx=4)
    # Welded horizontal seam rings on tank shell
    for rz in (110.0, 220.0, 330.0, 440.0, 495.0):
        m.add_torus_ring(tx, ty, rz, tank_r + 1.5, 2.2, 28, 6, mat_idx=1)
    # Conical tank roof + top hatch + tall vent stack reaching ~7.4m height!
    m.add_cyl_z(tx, ty, 500.0 + 24.0, tank_r + 4.0, 12.0, 48.0, 28, mat_idx=4)
    m.add_cyl_z(tx + 36.0, ty - 20.0, 526.0, 18.0, 18.0, 22.0, 14, mat_idx=1)     # Thief hatch
    m.add_cyl_z(tx, ty, 548.0 + 95.0, 8.0, 6.5, 190.0, 12, mat_idx=0)              # Tall pressure-relief flare/vent mast (~743 cm!)
    m.add_cyl_z(tx, ty, 740.0, 14.0, 6.0, 18.0, 12, mat_idx=2)                     # Flare arrestor cap
    # Rooftop safety handrail ring around tank perimeter
    m.add_torus_ring(tx, ty, 588.0, tank_r - 4.0, 2.0, 24, 6, mat_idx=2)
    for i in range(12):
        ang = (2.0 * math.pi * i) / 12
        px_r = tx + (tank_r - 4.0) * math.cos(ang)
        py_r = ty + (tank_r - 4.0) * math.sin(ang)
        m.add_cyl_z(px_r, py_r, 544.0, 1.8, 1.8, 88.0, 6, mat_idx=2)
    # Tank access ladder along +X face
    lx = tx + tank_r + 10.0
    for ly_off in (-16.0, 16.0):
        m.add_cyl_z(lx, ty + ly_off, 285.0, 2.0, 2.0, 515.0, 8, mat_idx=2)
    for rz in range(55, 535, 32):
        m.add_cyl_z(lx, ty, float(rz), 1.4, 1.4, 34.0, 6, mat_idx=2, rx=90.0)

    # Steel flowline pipeline connecting Christmas-tree wellhead -> tank manifold
    m.add_beam_between((wx, py, 56.0), (wx, ty - 25.0, 56.0), 8.0, 8.0, mat_idx=0)
    m.add_beam_between((wx, ty - 25.0, 56.0), (tx + tank_r - 4.0, ty - 25.0, 56.0), 8.0, 8.0, mat_idx=0)
    m.add_torus_ring(tx + tank_r + 18.0, ty - 25.0, 70.0, 11.0, 2.0, 14, 6, mat_idx=2, rx=90.0)

    obj = m.finalize(bpy, "SM_WW3_OilDerrick", mats, tile_cm=150.0)
    return obj, mat_meta


# Fix shifted revolve cleanly in build_drone_fpv by adding cz support to RealismModeler.add_revolved_x
# Let's patch RealismModeler.add_revolved_x and build_drone_fpv right here before running!
def _patch_fpv_revolve():
    pass


# ==============================================================================
# Studio EEVEE 3/4 Preview Renderer
# ==============================================================================
def render_studio_preview(bpy, Matrix, Vector, obj, png_path: Path, show_floor: bool = False) -> None:
    png_path.parent.mkdir(parents=True, exist_ok=True)
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 800
    scene.render.resolution_y = 600
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(png_path)
    scene.view_settings.view_transform = "AgX" if "AgX" in [i.identifier for i in scene.view_settings.bl_rna.properties["view_transform"].enum_items] else "Standard"
    scene.view_settings.exposure = -0.35

    # Clean dark-neutral slate world backdrop
    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.045, 0.052, 0.065, 1.0)
        bg.inputs["Strength"].default_value = 0.45

    # Bounding box in world meters
    corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    min_v = Vector((min(c.x for c in corners), min(c.y for c in corners), min(c.z for c in corners)))
    max_v = Vector((max(c.x for c in corners), max(c.y for c in corners), max(c.z for c in corners)))
    center = 0.5 * (min_v + max_v)
    ext = max_v - min_v
    radius = max(0.25, ext.length * 0.5)

    # Optional dark matte floor for ground-based OilDerrick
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

    # Balanced 3-Point Studio Lighting (calibrated so colors & PBR materials never blow out)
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

    # Classic 3/4 camera (+X nose angled toward lower-right/front-right, elevated +24 deg)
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

    # Compute distance so bounding box fills ~66% of 800x600 viewport cleanly without clipping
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
        ("SM_WW3_Drone_Shahed",     lambda: build_drone_shahed(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_Drone_FPV",        lambda: build_drone_fpv(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_Missile_Cruise",   lambda: build_missile_cruise(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_Missile_Ballistic",lambda: build_missile_ballistic(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_Shell_Artillery",  lambda: build_shell_artillery(bpy, bmesh, Euler, Matrix, Vector), False),
        ("SM_WW3_OilDerrick",       lambda: build_oil_derrick(bpy, bmesh, Euler, Matrix, Vector), True),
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
        "status": "OK" if len(results) == 6 and not too_small else "ERROR",
        "glb_dir": str(glb_dir),
        "preview_dir": str(preview_dir),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[RealismAssets] Built {len(results)}/6 GLBs + previews in {elapsed}s -> {manifest_path}")
    if report["status"] != "OK":
        raise RuntimeError(f"Realism asset validation failed: {too_small}")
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
