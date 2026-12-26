#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Cycle 1 3D Asset Builder
==============================================================
Builds 12 hyper-realistic CoD MW + CoH3 PBR `.glb` assets into
C:\\WW3_Build\\_Staging\\Converted\\Cycle1_Assets\\:

  Drones & Rotor:
    - SM_WW3_Drone_Reaper.glb      (MQ-9 Reaper / Bayraktar TB2 MALE UCAV, +X fwd)
    - SM_WW3_Drone_Shahed.glb      (Shahed-136 / Lancet delta-wing loitering munition, +X fwd)
    - SM_WW3_Drone_FPV.glb         (Tactical X-frame quadrotor FPV + thermal & RPG warhead)
    - SM_WW3_HeliRotorBlades.glb   (4-blade tapered airfoil composite rotor + swashplate hub)

  Missiles & Exhaust (+X nose forward, -X exhaust):
    - SM_WW3_Missile_Cruise.glb    (Tomahawk / Kalibr cruise missile)
    - SM_WW3_Missile_ATGM.glb      (Javelin / Kornet ATGM)
    - SM_WW3_Missile_Ballistic.glb (ATACMS / Iskander / Fateh tactical ballistic missile)
    - SM_WW3_RocketExhaustCone.glb (Multi-layered mach-diamond plume along -X, axial V UV)

  4 Bloc Hyper-Realistic 3D Leaders (real human anatomy from ArticulatedSoldiers):
    - SM_WW3_Leader_West.glb       (NATO Joint Commander)
    - SM_WW3_Leader_East.glb       (Eastern General)
    - SM_WW3_Leader_Axis.glb       (Regional Supreme Commander)
    - SM_WW3_Leader_Pac.glb        (Indo-Pacific Marshal)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\blender_build_drones_and_missiles.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle1_Assets")
DEFAULT_SOLDIER_DIR = Path(r"C:\WW3_Build\_Staging\Converted\ArticulatedSoldiers")

# (name, base_color_rgba, metallic, roughness, specular, emissive_rgb, emissive_strength)
MatDef = Tuple[str, Tuple[float, float, float, float], float, float, float, Tuple[float, float, float], float]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else []
    parser = argparse.ArgumentParser(description="Build Cycle 1 drones, missiles, rotor, and 4 bloc leaders.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle1_Assets GLBs.")
    parser.add_argument("--soldier-dir", default=str(DEFAULT_SOLDIER_DIR), help="Directory containing sol_*_idle.glb.")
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


def _create_materials(bpy, defs: Sequence[MatDef]) -> List:
    mats = []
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
    return mats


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
    """Project clean world-space metric box UVs onto every face loop (run before cm -> m scaling)."""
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


class BModeler:
    """Centimeter-space procedural bmesh builder with lofting, airfoils, propellers, and metric UVs."""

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
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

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
        """Cylinder/frustum aligned along +X from x0 (r_back) to x1 (r_front)."""
        cx = 0.5 * (x0 + x1)
        length = abs(x1 - x0)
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

    def add_loft_x(
        self,
        stations: Sequence[Tuple[float, float, float, float, int]],
        segs: int,
        cap_start: bool = True,
        cap_end: bool = True,
        smooth: bool = True,
        cz_offset: Sequence[float] = (),
        cy_offset: Sequence[float] = (),
    ) -> List[List]:
        """
        Loft elliptical cross-sections along X.
        stations: list of (x, ry, rz, z_shift_unused_or_cz, mat_idx) -> wait:
        stations: list of (x, ry, rz, cz, mat_idx) where ry=half-width, rz=half-height.
        """
        rings: List[List] = []
        created_verts: List = []
        for idx, (x, ry, rz, cz, _mat) in enumerate(stations):
            ring = []
            cy = cy_offset[idx] if idx < len(cy_offset) else 0.0
            cz_tot = cz + (cz_offset[idx] if idx < len(cz_offset) else 0.0)
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                y = cy + max(0.05, ry) * math.cos(ang)
                z = cz_tot + max(0.05, rz) * math.sin(ang)
                v = self.bm.verts.new((x, y, z))
                ring.append(v)
                created_verts.append(v)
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
        return rings

    def add_swept_wing(
        self,
        root_x: float, root_y: float, root_z: float, root_chord: float, root_thick: float,
        tip_x: float, tip_y: float, tip_z: float, tip_chord: float, tip_thick: float,
        mat_idx: int,
        n_span: int = 4,
        n_prof: int = 12,
        twist_tip_deg: float = 0.0,
        mirror_y: bool = True,
    ) -> None:
        """Build a true cambered/symmetric airfoil wing lofted from root to tip."""
        sides = (1.0, -1.0) if mirror_y else (1.0,)
        # Symmetric NACA-like thickness distribution along normalized chord t in [0..1] (0=LE, 1=TE)
        half = n_prof // 2
        profile_pts: List[Tuple[float, float]] = []
        for i in range(n_prof):
            ang = (2.0 * math.pi * i) / n_prof
            # Cosine spacing from leading edge (+0.5) to trailing edge (-0.5)
            xc = 0.5 * math.cos(ang)  # +0.5 LE, -0.5 TE
            t = 0.5 - xc              # 0 at LE, 1 at TE
            yt = 2.96 * (0.2969 * math.sqrt(max(1e-4, t)) - 0.1260 * t - 0.3516 * t * t + 0.2843 * t**3 - 0.1015 * t**4)
            z_norm = yt if math.sin(ang) >= 0.0 else -yt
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

    def add_fin_plate(
        self,
        corners_xz: Sequence[Tuple[float, float]],
        y_center: float,
        thickness: float,
        tilt_x_deg: float,
        mat_idx: int,
        mirror_y: bool = False,
    ) -> None:
        """Create a beveled 3D stabilizer fin or control surface from an XZ polygon."""
        sides = (1.0, -1.0) if mirror_y else (1.0,)
        for side in sides:
            half_t = 0.5 * thickness
            front_verts = []
            back_verts = []
            rot = self.Euler((math.radians(tilt_x_deg * side), 0.0, 0.0), "XYZ").to_matrix()
            anchor = self.Vector((corners_xz[0][0], side * y_center, corners_xz[0][1]))
            for x, z in corners_xz:
                p_base = self.Vector((x, side * y_center, z))
                p_pos = anchor + rot @ (p_base - anchor + self.Vector((0.0, half_t, 0.0)))
                p_neg = anchor + rot @ (p_base - anchor - self.Vector((0.0, half_t, 0.0)))
                front_verts.append(self.bm.verts.new(p_pos))
                back_verts.append(self.bm.verts.new(p_neg))
            n = len(corners_xz)
            try:
                f1 = self.bm.faces.new(tuple(front_verts))
                f1.material_index = mat_idx
                f1.smooth = False
            except ValueError:
                pass
            try:
                f2 = self.bm.faces.new(tuple(reversed(back_verts)))
                f2.material_index = mat_idx
                f2.smooth = False
            except ValueError:
                pass
            for i in range(n):
                j = (i + 1) % n
                try:
                    fe = self.bm.faces.new((front_verts[j], front_verts[i], back_verts[i], back_verts[j]))
                    fe.material_index = mat_idx
                    fe.smooth = False
                except ValueError:
                    pass

    def add_propeller(
        self, cx: float, cy: float, cz: float, n_blades: int, radius: float,
        chord: float, mat_blade: int, mat_hub: int, axis: str = "X", pitch_deg: float = 24.0,
    ) -> None:
        """Detailed multi-blade propeller + tapered spinner hub along axis ('X' or 'Z')."""
        if axis == "X":
            self.add_cyl_x(cx - 8.0, cx + 12.0, cy, cz, radius * 0.14, radius * 0.04, 14, mat_hub)
        else:
            self.add_cyl_z(cx, cy, cz, radius * 0.18, radius * 0.12, 8.0, 14, mat_hub)

        for b in range(n_blades):
            ang = (2.0 * math.pi * b) / n_blades
            ca, sa = math.cos(ang), math.sin(ang)
            r_in = radius * 0.12
            r_mid = radius * 0.58
            r_out = radius
            if axis == "X":
                # Blade extends radially in YZ plane
                for seg_r0, seg_r1, c0, c1 in [(r_in, r_mid, chord * 0.75, chord), (r_mid, r_out, chord, chord * 0.42)]:
                    rc = 0.5 * (seg_r0 + seg_r1)
                    bl = seg_r1 - seg_r0
                    bx = cx
                    by = cy + ca * rc
                    bz = cz + sa * rc
                    # Orient box along radial direction
                    res = self.bmesh.ops.create_cube(self.bm, size=1.0)
                    scale_m = self.Matrix.Diagonal((0.9, bl, 0.5 * (c0 + c1), 1.0))
                    rot_p = self.Euler((0.0, math.radians(pitch_deg), 0.0), "XYZ").to_matrix().to_4x4()
                    rot_a = self.Euler((math.degrees(ang) * math.pi / 180.0 - math.pi * 0.5, 0.0, 0.0), "XYZ").to_matrix().to_4x4()
                    xform = self.Matrix.Translation((bx, by, bz)) @ rot_a @ rot_p @ scale_m
                    self._tag_verts(res["verts"], mat_blade, xform, smooth=True)
            else:
                # Blade extends radially in XY plane (quadrotor prop)
                for seg_r0, seg_r1, cw in [(r_in, r_mid, chord * 0.8), (r_mid, r_out, chord * 0.7)]:
                    rc = 0.5 * (seg_r0 + seg_r1)
                    bl = seg_r1 - seg_r0
                    bx = cx + ca * rc
                    by = cy + sa * rc
                    bz = cz
                    res = self.bmesh.ops.create_cube(self.bm, size=1.0)
                    scale_m = self.Matrix.Diagonal((bl, cw, 0.45, 1.0))
                    rot_p = self.Euler((math.radians(pitch_deg), 0.0, 0.0), "XYZ").to_matrix().to_4x4()
                    rot_a = self.Euler((0.0, 0.0, ang), "XYZ").to_matrix().to_4x4()
                    xform = self.Matrix.Translation((bx, by, bz)) @ rot_a @ rot_p @ scale_m
                    self._tag_verts(res["verts"], mat_blade, xform, smooth=True)

    def finalize(self, bpy, name: str, mats: Sequence, tile_cm: float = 100.0, custom_uv_fn: Optional[Callable] = None):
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
# 1. Drones & Helicopter Rotor
# ==============================================================================
def build_drone_reaper(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Drone_Reaper: MQ-9 Reaper / Bayraktar TB2 MALE UCAV (+X forward)."""
    mats = _create_materials(bpy, [
        ("Mat_DroneComposite", (0.28, 0.30, 0.32, 1.0), 0.18, 0.48, 0.55, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",      (0.08, 0.09, 0.10, 1.0), 0.85, 0.35, 0.60, (0, 0, 0), 0.0),
        ("Mat_OpticGlass",     (0.06, 0.18, 0.28, 1.0), 0.45, 0.10, 0.85, (0.04, 0.15, 0.25), 0.35),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Streamlined Reaper fuselage with bulbous upper satcom radome along +X (-420 to +430 cm)
    fuselage = [
        (-420.0,  6.0,  6.0,  8.0, 1),
        (-395.0, 14.0, 14.0,  8.0, 0),
        (-240.0, 24.0, 22.0,  8.0, 0),
        ( -60.0, 32.0, 28.0, 10.0, 0),
        ( 120.0, 35.0, 34.0, 14.0, 0),
        ( 260.0, 42.0, 48.0, 24.0, 0),  # Bulbous satcom radome hump
        ( 350.0, 34.0, 38.0, 18.0, 0),
        ( 405.0, 18.0, 20.0, 10.0, 0),
        ( 430.0,  3.5,  3.5,  5.0, 1),
    ]
    m.add_loft_x(fuselage, segs=20, cap_start=True, cap_end=True)

    # Dorsal turboprop air intake scoop & fuselage chin fairing
    m.add_box(-145.0, 0.0, 38.0, 125.0, 26.0, 18.0, mat_idx=0, ry=-6.0)
    m.add_box(-82.0, 0.0, 41.0, 12.0, 22.0, 14.0, mat_idx=1)  # Intake lip
    m.add_box(160.0, 0.0, -14.0, 220.0, 36.0, 16.0, mat_idx=0)  # Lower avionics keel

    # Nose pitot probes
    m.add_cyl_x(425.0, 458.0, 0.0, 5.0, 1.4, 0.6, 8, mat_idx=1)

    # High-aspect tapered main wings (~1480 cm span, slight dihedral & winglet tips)
    m.add_swept_wing(
        root_x=45.0, root_y=28.0, root_z=6.0, root_chord=128.0, root_thick=14.0,
        tip_x=-48.0, tip_y=720.0, tip_z=34.0, tip_chord=44.0, tip_thick=5.5,
        mat_idx=0, n_span=5, n_prof=14, twist_tip_deg=-1.5, mirror_y=True,
    )
    # Winglet tips
    m.add_fin_plate([(-30.0, 32.0), (-68.0, 34.0), (-78.0, 68.0), (-50.0, 66.0)], 722.0, 3.5, 16.0, 0, mirror_y=True)

    # Reaper V-tail upward stabilizers + ventral fin
    m.add_fin_plate([(-325.0, 14.0), (-395.0, 14.0), (-455.0, 118.0), (-405.0, 118.0)], 14.0, 4.5, 42.0, 0, mirror_y=True)
    m.add_fin_plate([(-335.0, 4.0), (-405.0, 4.0), (-425.0, -56.0), (-385.0, -56.0)], 0.0, 4.5, 0.0, 0, mirror_y=False)

    # Underslung multi-spectral EO/IR gimbal turret ball under nose
    m.add_cyl_z(240.0, 0.0, -24.0, 12.0, 14.0, 16.0, 12, mat_idx=1)  # Neck turret mount
    m.add_sphere(242.0, 0.0, -40.0, 21.0, 18, 12, mat_idx=1)          # Turret housing
    m.add_cyl_x(257.0, 265.0, -5.0, -40.0, 8.5, 7.5, 14, mat_idx=2)   # Main EO aperture lens
    m.add_cyl_x(256.0, 264.0,  7.5, -42.0, 5.5, 5.0, 12, mat_idx=2)   # IR laser designator lens

    # 4 Underwing hardpoint pylons + AGM-114 Hellfire rails & missiles
    for side in (-1.0, 1.0):
        for py, px, chord_off in ((145.0, 18.0, 0.0), (265.0, 0.0, -10.0)):
            yy = side * py
            pz = 8.0 + (py / 720.0) * 26.0
            # Pylon
            m.add_box(px + chord_off, yy, pz - 16.0, 84.0, 6.5, 26.0, mat_idx=0)
            # Launch rail
            m.add_box(px + chord_off + 6.0, yy, pz - 31.0, 118.0, 9.0, 7.0, mat_idx=1)
            # Hellfire missile slung on rail
            mz = pz - 41.0
            mx0, mx1 = px + chord_off - 65.0, px + chord_off + 78.0
            m.add_cyl_x(mx0, mx1 - 16.0, yy, mz, 7.8, 7.8, 12, mat_idx=1)
            m.add_cyl_x(mx1 - 16.0, mx1, yy, mz, 7.8, 1.5, 12, mat_idx=2)  # Seeker glass nose
            # Cruciform aft fins
            m.add_box(mx0 + 12.0, yy, mz, 18.0, 24.0, 1.8, mat_idx=1)
            m.add_box(mx0 + 12.0, yy, mz, 18.0, 1.8, 24.0, mat_idx=1)

    # Rear 4-blade pusher propeller & turbine exhaust ring
    m.add_cyl_x(-425.0, -408.0, 0.0, 8.0, 11.0, 14.0, 14, mat_idx=1)
    m.add_propeller(-432.0, 0.0, 8.0, n_blades=4, radius=82.0, chord=12.0, mat_blade=1, mat_hub=1, axis="X", pitch_deg=26.0)

    return m.finalize(bpy, "SM_WW3_Drone_Reaper", mats, tile_cm=120.0)


def build_drone_shahed(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Drone_Shahed: Shahed-136 / Lancet delta-wing loitering munition (+X forward)."""
    mats = _create_materials(bpy, [
        ("Mat_DroneTan",  (0.54, 0.48, 0.36, 1.0), 0.12, 0.54, 0.48, (0, 0, 0), 0.0),
        ("Mat_DarkMetal", (0.09, 0.10, 0.11, 1.0), 0.85, 0.36, 0.58, (0, 0, 0), 0.0),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Blended central cylindrical fuselage (-175 to +195 cm)
    fuselage = [
        (-175.0, 13.0, 11.0, 0.0, 1),
        (-145.0, 18.0, 15.0, 0.0, 0),
        ( -40.0, 22.0, 18.0, 0.0, 0),
        (  85.0, 20.0, 17.0, 0.0, 0),
        ( 150.0, 14.0, 13.0, 0.0, 0),
        ( 182.0,  7.5,  7.5, 0.0, 1),  # Nose warhead sensor collar
        ( 196.0,  2.0,  2.0, 0.0, 1),  # Ogive tip
    ]
    m.add_loft_x(fuselage, segs=18, cap_start=True, cap_end=True)
    m.add_cyl_x(194.0, 212.0, 0.0, 0.0, 1.2, 0.5, 8, mat_idx=1)  # Nose pitot / contact probe

    # Swept blended delta wing (~270 cm span)
    m.add_swept_wing(
        root_x=-35.0, root_y=16.0, root_z=0.0, root_chord=255.0, root_thick=14.0,
        tip_x=-140.0, tip_y=135.0, tip_z=0.0, tip_chord=58.0, tip_thick=4.5,
        mat_idx=0, n_span=4, n_prof=12, mirror_y=True,
    )

    # Vertical wingtip stabilizer plates (upper + lower Shahed signature endplates)
    m.add_fin_plate(
        [(-108.0, -26.0), (-168.0, -26.0), (-176.0, 44.0), (-126.0, 44.0)],
        y_center=136.0, thickness=4.0, tilt_x_deg=0.0, mat_idx=0, mirror_y=True,
    )

    # Dorsal engine cooling fairing & twin exhaust stubs
    m.add_box(-132.0, 0.0, 14.0, 48.0, 20.0, 12.0, mat_idx=1)
    for sy in (-7.0, 7.0):
        m.add_cyl_x(-178.0, -148.0, sy, 10.0, 2.8, 3.2, 10, mat_idx=1)

    # Rear 2-blade pusher propeller & hub spinner
    m.add_propeller(-182.0, 0.0, 0.0, n_blades=2, radius=42.0, chord=7.5, mat_blade=1, mat_hub=1, axis="X", pitch_deg=22.0)

    return m.finalize(bpy, "SM_WW3_Drone_Shahed", mats, tile_cm=90.0)


def build_drone_fpv(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Drone_FPV: Tactical X-frame quadrotor FPV / recon drone with slung RPG warhead."""
    mats = _create_materials(bpy, [
        ("Mat_DroneCarbon", (0.12, 0.13, 0.15, 1.0), 0.25, 0.42, 0.55, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",   (0.08, 0.09, 0.10, 1.0), 0.85, 0.34, 0.62, (0, 0, 0), 0.0),
        ("Mat_OpticGlass",  (0.06, 0.22, 0.32, 1.0), 0.45, 0.08, 0.88, (0.04, 0.18, 0.28), 0.35),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Main central carbon-fiber frame (~110 cm rotor-to-rotor span for crisp RTS readability)
    m.add_box(0.0, 0.0, 0.0, 38.0, 24.0, 2.2, mat_idx=0)    # Bottom carbon plate
    m.add_box(0.0, 0.0, 11.0, 34.0, 20.0, 2.0, mat_idx=0)   # Top carbon plate
    for sx in (-13.0, 13.0):
        for sy in (-8.5, 8.5):
            m.add_cyl_z(sx, sy, 5.5, 1.2, 1.2, 11.0, 8, mat_idx=1)  # Knurled aluminum standoffs

    # Top LiPo battery pack + strap + VTX mushroom antenna + dual rear whip antennas
    m.add_box(-3.0, 0.0, 19.5, 24.0, 13.0, 14.0, mat_idx=0)
    m.add_box(-3.0, 0.0, 20.0, 5.0, 14.2, 14.8, mat_idx=1)  # Strap
    m.add_cyl_z(-18.0, 0.0, 24.0, 1.1, 0.9, 24.0, 8, mat_idx=1, ry=-18.0)  # VTX stalk
    m.add_sphere(-22.0, 0.0, 36.0, 3.6, 12, 8, mat_idx=0, sz=0.75)           # Mushroom cap
    for sy in (-6.0, 6.0):
        m.add_cyl_z(-20.0, sy, 18.0, 0.6, 0.35, 18.0, 6, mat_idx=1, ry=-25.0, rx=15.0 if sy > 0 else -15.0)

    # 4 X-frame carbon arms, motor bells & dual-blade rotors
    arm_len = 46.0
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            ax = sx * arm_len * 0.707
            ay = sy * arm_len * 0.707
            m.add_strut((sx * 11.0, sy * 8.0, 2.5), (ax, ay, 4.0), 2.8, 2.4, 8, mat_idx=0)
            # Motor mount pad + brushless motor bell
            m.add_cyl_z(ax, ay, 3.5, 6.2, 5.8, 3.0, 12, mat_idx=0)
            m.add_cyl_z(ax, ay, 7.5, 4.8, 4.8, 6.0, 14, mat_idx=1)
            # Dual-blade prop
            m.add_propeller(ax, ay, 11.8, n_blades=2, radius=24.0, chord=4.4, mat_blade=0, mat_hub=1, axis="Z", pitch_deg=18.0)
            # Landing skid leg under motor
            m.add_cyl_z(ax, ay, -5.0, 1.4, 1.0, 15.0, 8, mat_idx=0)

    # Front FPV camera cage & lens
    m.add_box(19.0, 0.0, 6.5, 8.0, 9.0, 9.0, mat_idx=1, ry=15.0)
    m.add_cyl_x(21.0, 25.5, 0.0, 7.0, 3.4, 3.0, 12, mat_idx=2)

    # Underslung thermal IR gimbal pod
    m.add_cyl_z(10.0, 0.0, -5.5, 3.2, 3.2, 8.0, 10, mat_idx=1)
    m.add_sphere(10.5, 0.0, -11.0, 6.2, 14, 10, mat_idx=1)
    m.add_cyl_x(14.5, 18.0, 0.0, -11.0, 3.6, 3.2, 12, mat_idx=2)

    # Slung PG-7V / RPG HEAT warhead underneath belly (+X nose forward)
    m.add_cyl_z(-6.0, 0.0, -5.0, 2.2, 2.2, 9.0, 8, mat_idx=1)  # Mounting clamp
    rpg = [
        (-46.0,  2.5,  2.5, -13.5, 1),  # Tail boom
        (-28.0,  2.8,  2.8, -13.5, 1),
        (-22.0,  6.2,  6.2, -13.5, 0),  # Tapered rear cone
        ( -4.0,  9.5,  9.5, -13.5, 0),  # Warhead belly
        ( 16.0,  5.2,  5.2, -13.5, 1),  # Nose cone
        ( 27.0,  1.8,  1.8, -13.5, 1),  # Impact piezo fuze tip
    ]
    m.add_loft_x(rpg, segs=14, cap_start=True, cap_end=True)
    # RPG rear stabilizer fins
    m.add_box(-42.0, 0.0, -13.5, 9.0, 14.0, 1.2, mat_idx=1)
    m.add_box(-42.0, 0.0, -13.5, 9.0, 1.2, 14.0, mat_idx=1)

    return m.finalize(bpy, "SM_WW3_Drone_FPV", mats, tile_cm=60.0)


def build_heli_rotor_blades(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_HeliRotorBlades: Detailed 4-blade tapered airfoil composite rotor + swashplate hub."""
    mats = _create_materials(bpy, [
        ("Mat_RotorComposite", (0.13, 0.14, 0.14, 1.0), 0.18, 0.45, 0.55, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",      (0.08, 0.09, 0.10, 1.0), 0.88, 0.34, 0.65, (0, 0, 0), 0.0),
        ("Mat_WarningTip",     (0.86, 0.62, 0.08, 1.0), 0.10, 0.42, 0.50, (0, 0, 0), 0.0),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Central rotor mast & swashplate assembly (centered at Z=0)
    m.add_cyl_z(0.0, 0.0, -16.0, 13.0, 13.0, 56.0, 18, mat_idx=1)  # Main rotor shaft
    m.add_cyl_z(0.0, 0.0, -24.0, 26.0, 24.0, 8.0, 18, mat_idx=1)   # Lower stationary swashplate
    m.add_cyl_z(0.0, 0.0, -15.0, 25.0, 25.0, 7.0, 18, mat_idx=1)   # Upper rotating swashplate
    m.add_cyl_z(0.0, 0.0,   2.0, 24.0, 24.0, 16.0, 16, mat_idx=1)  # Main hub block
    m.add_sphere(0.0, 0.0, 14.0, 22.0, 18, 10, mat_idx=0, sz=0.55) # Aerodynamic rotor dome cap

    # 4 Blades at 0, 90, 180, 270 deg (~1080 cm total diameter, 540 cm radius)
    n_prof = 12
    profile_pts: List[Tuple[float, float]] = []
    for i in range(n_prof):
        ang = (2.0 * math.pi * i) / n_prof
        xc = 0.5 * math.cos(ang)  # +0.5 LE, -0.5 TE
        t = 0.5 - xc
        yt = 2.96 * (0.2969 * math.sqrt(max(1e-4, t)) - 0.1260 * t - 0.3516 * t * t + 0.2843 * t**3 - 0.1015 * t**4)
        profile_pts.append((xc, yt if math.sin(ang) >= 0.0 else -yt))

    for idx in range(4):
        yaw = math.radians(idx * 90.0)
        rot_z = Matrix.Rotation(yaw, 4, "Z")

        # Root grip yoke + elastomeric damper + pitch link rod
        grip = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(grip["verts"], 1, rot_z @ Matrix.Translation((36.0, 0.0, 2.0)) @ Matrix.Diagonal((42.0, 14.0, 10.0, 1.0)), False)
        horn = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(horn["verts"], 1, rot_z @ Matrix.Translation((28.0, 11.0, 0.0)) @ Matrix.Diagonal((8.0, 14.0, 5.0, 1.0)), False)
        link = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=8, radius1=1.8, radius2=1.8, depth=18.0)
        m._tag_verts(link["verts"], 1, rot_z @ Matrix.Translation((26.0, 16.0, -8.0)), True)

        # Airfoil blade stations from r=54 cm out to r=540 cm
        stations = [
            ( 54.0, 22.0, 4.5,  8.0, 0),
            (110.0, 34.0, 6.2,  7.0, 0),
            (360.0, 34.0, 5.8,  5.0, 0),
            (490.0, 30.0, 5.0,  3.5, 2),  # Warning stripe begins
            (534.0, 21.0, 3.6,  2.5, 2),  # Swept tapered tip
            (544.0, 12.0, 2.2,  2.0, 2),
        ]
        rings = []
        for r_pos, chord, thick, pitch_d, _mat in stations:
            pr = math.radians(pitch_d)
            cp, sp = math.cos(pr), math.sin(pr)
            ring = []
            for xc, zn in profile_pts:
                # Chord sits along Y (leading edge +Y, trailing edge -Y), span along +X
                yc = xc * chord
                zc = zn * thick
                ly = yc * cp - zc * sp
                lz = yc * sp + zc * cp
                p = rot_z @ Vector((r_pos, ly, 2.0 + lz))
                ring.append(m.bm.verts.new(p))
            rings.append(ring)

        for i in range(len(rings) - 1):
            r0, r1 = rings[i], rings[i + 1]
            mat_i = stations[i][4]
            for p in range(n_prof):
                pn = (p + 1) % n_prof
                try:
                    f = m.bm.faces.new((r0[p], r0[pn], r1[pn], r1[p]))
                    f.material_index = mat_i
                    f.smooth = True
                except ValueError:
                    pass
        for end_ring, rev in ((rings[0], True), (rings[-1], False)):
            try:
                f = m.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
                f.material_index = stations[-1][4] if not rev else stations[0][4]
                f.smooth = False
            except ValueError:
                pass

    return m.finalize(bpy, "SM_WW3_HeliRotorBlades", mats, tile_cm=120.0)


# ==============================================================================
# 2. Missiles & Rocket Exhaust Cone (+X nose forward, -X plume)
# ==============================================================================
def build_missile_cruise(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Missile_Cruise: Tomahawk/Kalibr cruise missile oriented strictly along +X nose forward."""
    mats = _create_materials(bpy, [
        ("Mat_MissileBody",  (0.76, 0.77, 0.78, 1.0), 0.16, 0.42, 0.55, (0, 0, 0), 0.0),
        ("Mat_WarheadBand",  (0.78, 0.16, 0.10, 1.0), 0.10, 0.44, 0.45, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",    (0.08, 0.09, 0.10, 1.0), 0.85, 0.34, 0.62, (0, 0, 0), 0.0),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Smooth lofted cylindrical airframe (-280 to +280 cm, 560 cm length, 24 cm radius)
    body = [
        (-280.0, 18.0, 18.0, 0.0, 2),  # Booster tail ring
        (-255.0, 24.0, 24.0, 0.0, 0),
        ( 130.0, 24.0, 24.0, 0.0, 0),
        ( 155.0, 24.0, 24.0, 0.0, 1),  # HE warhead band
        ( 182.0, 24.0, 24.0, 0.0, 0),
        ( 220.0, 22.0, 22.0, 0.0, 2),  # Black radar seeker cone
        ( 258.0, 13.0, 13.0, 0.0, 2),
        ( 280.0,  2.5,  2.5, 0.0, 2),
    ]
    m.add_loft_x(body, segs=24, cap_start=True, cap_end=True)

    # Yellow secondary warhead stripe collar
    m.add_cyl_x(122.0, 134.0, 0.0, 0.0, 24.4, 24.4, 24, mat_idx=1)

    # Deployed swept mid-body wings (~240 cm span)
    m.add_swept_wing(
        root_x=22.0, root_y=21.0, root_z=0.0, root_chord=62.0, root_thick=6.5,
        tip_x=-24.0, tip_y=122.0, tip_z=2.0, tip_chord=30.0, tip_thick=3.2,
        mat_idx=0, n_span=3, n_prof=12, mirror_y=True,
    )

    # Ventral turbojet air intake scoop under aft fuselage
    m.add_box(-135.0, 0.0, -25.0, 95.0, 22.0, 16.0, mat_idx=0)
    m.add_box(-86.0, 0.0, -25.0, 8.0, 19.0, 13.0, mat_idx=2)

    # Cruciform tail control fins (X and + configuration)
    for ang in (45.0, 135.0, 225.0, 315.0):
        rad = math.radians(ang)
        fin = m.bmesh.ops.create_cube(m.bm, size=1.0)
        rot = Matrix.Rotation(rad, 4, "X")
        xform = rot @ Matrix.Translation((-232.0, 0.0, 34.0)) @ Matrix.Diagonal((52.0, 2.8, 36.0, 1.0))
        m._tag_verts(fin["verts"], 2, xform, False)

    # Recessed rocket nozzle at -X
    m.add_cyl_x(-296.0, -276.0, 0.0, 0.0, 16.5, 13.0, 18, mat_idx=2)
    m.add_cyl_x(-298.0, -286.0, 0.0, 0.0, 11.5, 11.5, 16, mat_idx=2)

    return m.finalize(bpy, "SM_WW3_Missile_Cruise", mats, tile_cm=100.0)


def build_missile_atgm(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Missile_ATGM: Javelin/Kornet ATGM oriented along +X nose forward."""
    mats = _create_materials(bpy, [
        ("Mat_MissileBody",  (0.28, 0.32, 0.24, 1.0), 0.18, 0.46, 0.50, (0, 0, 0), 0.0),
        ("Mat_WarheadBand",  (0.84, 0.64, 0.10, 1.0), 0.10, 0.42, 0.48, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",    (0.08, 0.09, 0.10, 1.0), 0.86, 0.34, 0.62, (0, 0, 0), 0.0),
        ("Mat_OpticGlass",   (0.08, 0.20, 0.30, 1.0), 0.45, 0.08, 0.90, (0.04, 0.14, 0.22), 0.30),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Cylindrical tactical olive/grey airframe (-80 to +80 cm, 160 cm length)
    body = [
        (-80.0,  7.5,  7.5, 0.0, 2),
        (-70.0,  9.5,  9.5, 0.0, 0),
        ( 42.0,  9.5,  9.5, 0.0, 0),
        ( 52.0,  9.5,  9.5, 0.0, 1),  # Yellow warhead band
        ( 64.0,  9.2,  9.2, 0.0, 0),
        ( 70.0,  8.5,  8.5, 0.0, 2),  # Seeker bezel
        ( 78.0,  5.5,  5.5, 0.0, 3),  # Optical seeker dome
        ( 83.0,  1.5,  1.5, 0.0, 3),
    ]
    m.add_loft_x(body, segs=18, cap_start=True, cap_end=True)

    # Cruciform mid-body wings & rear control fins
    for ang in (0.0, 90.0, 180.0, 270.0):
        rot = Matrix.Rotation(math.radians(ang + 45.0), 4, "X")
        mid_f = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(mid_f["verts"], 0, rot @ Matrix.Translation((-4.0, 0.0, 16.0)) @ Matrix.Diagonal((26.0, 1.6, 16.0, 1.0)), False)
        rear_f = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(rear_f["verts"], 2, rot @ Matrix.Translation((-64.0, 0.0, 15.0)) @ Matrix.Diagonal((18.0, 1.4, 14.0, 1.0)), False)

    # Tail rocket nozzle
    m.add_cyl_x(-88.0, -78.0, 0.0, 0.0, 7.2, 5.4, 14, mat_idx=2)

    return m.finalize(bpy, "SM_WW3_Missile_ATGM", mats, tile_cm=60.0)


def build_missile_ballistic(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_Missile_Ballistic: ATACMS/Iskander/Fateh heavy tactical ballistic missile (+X forward)."""
    mats = _create_materials(bpy, [
        ("Mat_MissileBody",  (0.32, 0.34, 0.31, 1.0), 0.22, 0.48, 0.50, (0, 0, 0), 0.0),
        ("Mat_WarheadBand",  (0.82, 0.20, 0.12, 1.0), 0.10, 0.42, 0.48, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",    (0.08, 0.09, 0.10, 1.0), 0.86, 0.34, 0.62, (0, 0, 0), 0.0),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Heavy tactical ballistic missile (-360 to +360 cm, 720 cm long, 42 cm radius)
    body = [
        (-360.0, 46.0, 46.0, 0.0, 2),  # Flared booster skirt
        (-315.0, 42.0, 42.0, 0.0, 0),
        (-110.0, 42.0, 42.0, 0.0, 0),
        ( -92.0, 42.0, 42.0, 0.0, 1),  # Calibration stripe 1
        ( -78.0, 42.0, 42.0, 0.0, 0),
        ( 125.0, 42.0, 42.0, 0.0, 0),
        ( 145.0, 42.0, 42.0, 0.0, 1),  # Calibration stripe 2
        ( 165.0, 40.0, 40.0, 0.0, 2),  # Dark-carbon reentry vehicle cone
        ( 265.0, 24.0, 24.0, 0.0, 2),
        ( 345.0,  6.5,  6.5, 0.0, 2),
        ( 362.0,  2.5,  2.5, 0.0, 2),  # Nose cap
    ]
    m.add_loft_x(body, segs=24, cap_start=True, cap_end=True)

    # Raised longitudinal cable raceway spine + segmented ring collars
    m.add_box(-75.0, 0.0, 43.0, 390.0, 9.0, 6.0, mat_idx=2)
    for rx in (-260.0, -140.0, 10.0, 158.0):
        m.add_cyl_x(rx - 4.0, rx + 4.0, 0.0, 0.0, 43.2, 43.2, 24, mat_idx=2)

    # 4 Large swept delta tail control fins
    for ang in (45.0, 135.0, 225.0, 315.0):
        rot = Matrix.Rotation(math.radians(ang), 4, "X")
        # Build swept trapezoid fin
        pts = [(-245.0, 40.0), (-348.0, 42.0), (-356.0, 98.0), (-310.0, 98.0)]
        hv = []
        bv = []
        for x, z in pts:
            hv.append(m.bm.verts.new(rot @ Vector((x,  3.5, z))))
            bv.append(m.bm.verts.new(rot @ Vector((x, -3.5, z))))
        for verts in (tuple(hv), tuple(reversed(bv))):
            try:
                f = m.bm.faces.new(verts)
                f.material_index = 2
            except ValueError:
                pass
        for i in range(4):
            j = (i + 1) % 4
            try:
                f = m.bm.faces.new((hv[j], hv[i], bv[i], bv[j]))
                f.material_index = 2
            except ValueError:
                pass

    # Heavy recessed exhaust nozzle
    m.add_cyl_x(-384.0, -354.0, 0.0, 0.0, 34.0, 25.0, 20, mat_idx=2)

    return m.finalize(bpy, "SM_WW3_Missile_Ballistic", mats, tile_cm=120.0)


def build_rocket_exhaust_cone(bpy, bmesh, Euler, Matrix, Vector):
    """SM_WW3_RocketExhaustCone: Multi-layered mach-diamond plume along -X, UV mapped along length."""
    mats = _create_materials(bpy, [
        ("Mat_ExhaustCore",  (1.00, 0.92, 0.68, 1.0), 0.0, 0.25, 0.0, (1.00, 0.85, 0.42), 12.0),
        ("Mat_ExhaustPlume", (1.00, 0.48, 0.10, 1.0), 0.0, 0.35, 0.0, (1.00, 0.42, 0.08),  6.5),
    ])
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Axial UV mapping: U wraps [0..1] around circumference, V maps 1.0 (hot core at X=0) -> 0.0 (plume tip at X=-420)
    def build_axial_layer(stations: Sequence[Tuple[float, float]], segs: int, mat_idx: int, x_min: float, x_max: float):
        rings = []
        for x, r in stations:
            ring = []
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                v = m.bm.verts.new((x, r * math.cos(ang), r * math.sin(ang)))
                ring.append(v)
            rings.append((x, ring))

        uv_layer = m.bm.loops.layers.uv.get("UVMap") or m.bm.loops.layers.uv.new("UVMap")
        span = max(1.0, x_max - x_min)
        for i in range(len(rings) - 1):
            x0, r0 = rings[i]
            x1, r1 = rings[i + 1]
            v0 = (x0 - x_min) / span
            v1 = (x1 - x_min) / span
            for s in range(segs):
                sn = (s + 1) % segs
                u0 = s / segs
                u1 = (s + 1) / segs
                try:
                    f = m.bm.faces.new((r0[s], r0[sn], r1[sn], r1[s]))
                    f.material_index = mat_idx
                    f.smooth = True
                    uvs = [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]
                    for loop, uv in zip(f.loops, uvs):
                        loop[uv_layer].uv = uv
                except ValueError:
                    pass

    # Outer tapered plume with 4 subtle mach-diamond shock oscillations (-420 cm to 0 cm)
    outer_stations = [
        (   0.0, 22.0),
        ( -35.0, 29.0),
        ( -75.0, 20.0),
        (-115.0, 26.5),
        (-160.0, 17.5),
        (-205.0, 22.5),
        (-255.0, 14.0),
        (-310.0, 16.5),
        (-375.0,  8.5),
        (-420.0,  1.2),
    ]
    build_axial_layer(outer_stations, segs=20, mat_idx=1, x_min=-420.0, x_max=0.0)

    # Inner bright hot core + mach diamond cones (-220 cm to 0 cm)
    inner_stations = [
        (   0.0, 13.5),
        ( -35.0, 17.5),
        ( -75.0,  9.5),
        (-115.0, 14.0),
        (-160.0,  7.0),
        (-220.0,  1.0),
    ]
    build_axial_layer(inner_stations, segs=16, mat_idx=0, x_min=-420.0, x_max=0.0)

    # Keep custom axial UVs intact!
    return m.finalize(bpy, "SM_WW3_RocketExhaustCone", mats, custom_uv_fn=lambda _bm: None)


# ==============================================================================
# 3. 4 Bloc Hyper-Realistic 3D Leaders (Real Human Anatomy + Metric UVs)
# ==============================================================================
def _import_normalized_soldier_cm(bpy, Matrix, glb_path: Path, target_height_cm: float):
    """Import articulated soldier GLB, orient +X forward, feet Z=0, return obj in cm & metadata."""
    if not glb_path.is_file():
        raise FileNotFoundError(f"Required soldier GLB missing: {glb_path}")
    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    bpy.ops.object.select_all(action="DESELECT")
    for o in meshes:
        wm = o.matrix_world.copy()
        o.parent = None
        o.matrix_world = wm
        o.select_set(True)
    for o in list(bpy.context.scene.objects):
        if o.type != "MESH":
            bpy.data.objects.remove(o, do_unlink=True)
    bpy.context.view_layer.objects.active = meshes[0]
    if len(meshes) > 1:
        bpy.ops.object.join()
    obj = bpy.context.view_layer.objects.active
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    rot_z = Matrix.Rotation(math.radians(90.0), 4, "Z")
    for v in obj.data.vertices:
        v.co = rot_z @ v.co

    body_verts = {vi for p in obj.data.polygons if p.material_index == 0 for vi in p.vertices}
    if not body_verts:
        body_verts = set(range(len(obj.data.vertices)))

    zs = [v.co.z for v in obj.data.vertices]
    min_z = min(zs)
    raw_h = max(zs) - min_z
    scale_cm = target_height_cm / raw_h

    spine_pts = [
        obj.data.vertices[i].co
        for i in body_verts
        if obj.data.vertices[i].co.z > min_z + 0.84 * raw_h or obj.data.vertices[i].co.z < min_z + 0.16 * raw_h
    ]
    cx = 0.5 * (min(p.x for p in spine_pts) + max(p.x for p in spine_pts))
    cy = 0.5 * (min(p.y for p in spine_pts) + max(p.y for p in spine_pts))

    for v in obj.data.vertices:
        v.co.x = (v.co.x - cx) * scale_cm
        v.co.y = (v.co.y - cy) * scale_cm
        v.co.z = (v.co.z - min_z) * scale_cm
    obj.data.update()
    return obj


def build_bloc_leader(bpy, bmesh, Euler, Matrix, Vector, soldier_dir: Path, bloc: str):
    """
    Build one of the 4 hyper-realistic Bloc Leaders with exact slot layout:
      0: Mat_HumanSkin
      1: Mat_LeaderUniform
      2: Mat_TacGear
      3: Mat_DarkMetal
    And clean metric UVs on EVERY face.
    """
    cfg = {
        "West": {
            "src": "sol_w_idle.glb",
            "h": 186.0,
            "skin": (0.62, 0.46, 0.37, 1.0),
            "uniform": (0.25, 0.27, 0.20, 1.0),  # MultiCam olive-tan
            "gear": (0.19, 0.18, 0.14, 1.0),     # Coyote/OD Cordura
            "beret": (0.45, 0.08, 0.08, 1.0),
        },
        "East": {
            "src": "sol_e_idle.glb",
            "h": 186.0,
            "skin": (0.60, 0.45, 0.36, 1.0),
            "uniform": (0.18, 0.23, 0.16, 1.0),  # EMR dark green
            "gear": (0.14, 0.16, 0.13, 1.0),     # Dark olive rig
        },
        "Axis": {
            "src": "sol_m_idle.glb",
            "h": 185.0,
            "skin": (0.50, 0.35, 0.25, 1.0),
            "uniform": (0.46, 0.40, 0.29, 1.0),  # Desert khaki/olive
            "gear": (0.24, 0.21, 0.16, 1.0),     # Tactical chest rig
        },
        "Pac": {
            "src": "sol_w_idle.glb",
            "h": 184.0,
            "skin": (0.58, 0.44, 0.33, 1.0),
            "uniform": (0.20, 0.24, 0.21, 1.0),  # Type-07 / MARPAT woodland
            "gear": (0.14, 0.16, 0.17, 1.0),     # Slate/dark digital vest
        },
    }[bloc]

    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",     cfg["skin"],    0.00, 0.58, 0.32, (0, 0, 0), 0.0),
        ("Mat_LeaderUniform", cfg["uniform"], 0.02, 0.80, 0.30, (0, 0, 0), 0.0),
        ("Mat_TacGear",       cfg["gear"],    0.08, 0.68, 0.38, (0, 0, 0), 0.0),
        ("Mat_DarkMetal",     (0.08, 0.09, 0.10, 1.0), 0.86, 0.35, 0.62, (0, 0, 0), 0.0),
    ])

    obj = _import_normalized_soldier_cm(bpy, Matrix, soldier_dir / cfg["src"], cfg["h"])
    mesh = obj.data
    H = cfg["h"]

    # Measure head, torso, and hand anchors on the real human mesh (still in cm)
    pts = [v.co for v in mesh.vertices]
    body_vis = {vi for p in mesh.polygons if p.material_index == 0 for vi in p.vertices}
    head_pts = [pts[i] for i in body_vis if pts[i].z > H * 0.855]
    hx = sum(p.x for p in head_pts) / len(head_pts)
    hy = sum(p.y for p in head_pts) / len(head_pts)
    head_top_z = max(p.z for p in head_pts)

    torso_pts = [pts[i] for i in body_vis if H * 0.56 <= pts[i].z <= H * 0.80]
    tx_max = max(p.x for p in torso_pts) if torso_pts else 14.0
    tx_min = min(p.x for p in torso_pts) if torso_pts else -14.0
    tx_mid = 0.5 * (tx_max + tx_min)
    ty_mid = sum(p.y for p in torso_pts) / len(torso_pts) if torso_pts else 0.0

    # Capture original rifle polys BEFORE mesh.materials.clear() (clear() resets indices to 0)
    orig_rifle_polys = {poly.index for poly in mesh.polygons if poly.material_index != 0}
    mesh.materials.clear()
    for mat in mats:
        mesh.materials.append(mat)

    # Re-assign soldier polygon material indices cleanly to our 4 Leader slots:
    #   original mat 1 (rifle) -> 3 (Mat_DarkMetal)
    #   face/neck/hand front -> 0 (Mat_HumanSkin), vest torso -> 2 (Mat_TacGear), rest -> 1 (Mat_LeaderUniform)
    for poly in mesh.polygons:
        if poly.index in orig_rifle_polys:
            poly.material_index = 3
            continue
        c = poly.center
        # Face & jaw region (forward +X side of head below headgear crown)
        is_face = (H * 0.835 <= c.z <= H * 0.922) and (c.x > hx + 0.5) and (abs(c.y - hy) < 9.5)
        # Exposed hands gripping weapon
        is_hand = (H * 0.58 <= c.z <= H * 0.76) and (c.x > tx_max + 2.0) and (abs(c.y - ty_mid) < 16.0)
        # Upper torso vest / plate carrier zone
        is_vest = (H * 0.57 <= c.z <= H * 0.80) and (abs(c.y - ty_mid) < 17.5) and (tx_min - 1.5 <= c.x <= tx_max + 1.5)
        if is_face or is_hand:
            poly.material_index = 0
        elif is_vest:
            poly.material_index = 2
        else:
            poly.material_index = 1

    # Build authentic bloc-specific commander headgear, armor, gear & weapons in BModeler (cm)
    m = BModeler(bmesh, Euler, Matrix, Vector)

    # Common tactical plate carrier + shoulder pads + hip holster
    m.add_box(tx_mid + 1.0, ty_mid, H * 0.70, 22.0, 29.0, 29.0, mat_idx=2)              # Plate carrier core
    m.add_box(tx_max + 1.5, ty_mid, H * 0.67, 6.0, 25.0, 14.0, mat_idx=2)               # Front MOLLE triple mag shingle
    for sy in (-7.5, 0.0, 7.5):
        m.add_box(tx_max + 3.0, ty_mid + sy, H * 0.66, 4.5, 5.8, 12.0, mat_idx=2)
    # Shoulder pauldrons
    for sy in (-18.5, 18.5):
        m.add_box(tx_mid, ty_mid + sy, H * 0.79, 14.0, 6.0, 12.0, mat_idx=2, rx=12.0 if sy < 0 else -12.0)
    # Drop-leg tactical pistol holster on right thigh (-Y)
    m.add_box(tx_mid + 1.0, ty_mid - 16.5, H * 0.44, 11.0, 5.5, 18.0, mat_idx=2)
    m.add_box(tx_mid + 3.0, ty_mid - 17.5, H * 0.49, 12.0, 3.5, 5.0, mat_idx=3)

    if bloc == "West":
        # NATO Joint Commander: tilted tactical beret + boom comms headset + binoculars + PRC radio antenna
        hz = head_top_z - 5.0
        # Sculpted beret crown tilted slightly right (-Y)
        m.add_sphere(hx - 0.5, hy - 1.5, hz + 3.0, 13.5, 18, 10, mat_idx=1, sx=1.10, sy=1.18, sz=0.52, rx=-14.0)
        m.add_cyl_z(hx, hy, hz - 1.5, 11.8, 11.8, 3.5, 18, mat_idx=3)                  # Beret leather band
        m.add_box(hx + 9.5, hy + 4.5, hz + 1.5, 2.0, 4.2, 4.5, mat_idx=3)               # Cap flash badge
        # Tactical comms headset (left earcup + headband + boom mic)
        m.add_cyl_z(hx, hy + 11.0, hz - 6.5, 4.4, 4.4, 3.5, 12, mat_idx=3, rx=90.0)
        m.add_strut((hx + 1.0, hy + 12.5, hz - 7.5), (hx + 11.0, hy + 4.0, hz - 12.5), 0.7, 0.5, 6, mat_idx=3)
        # Chest-slung tactical binoculars
        bx = tx_max + 4.0
        bz = H * 0.75
        for sy in (-3.2, 3.2):
            m.add_cyl_z(bx, ty_mid + sy, bz, 3.0, 2.4, 13.0, 12, mat_idx=3, ry=25.0)
        m.add_box(bx, ty_mid, bz + 1.0, 5.0, 7.0, 3.5, mat_idx=2, ry=25.0)
        # Back PRC command radio + tall whip antenna
        rx_b = tx_min - 7.0
        m.add_box(rx_b, ty_mid, H * 0.69, 12.0, 21.0, 27.0, mat_idx=2)
        m.add_cyl_z(rx_b - 3.0, ty_mid + 7.5, H * 0.94, 1.3, 0.5, 68.0, 8, mat_idx=3)

    elif bloc == "East":
        # Eastern General: officer peaked cap + armored chest rig + tactical greatcoat skirt + back pack
        hz = head_top_z - 5.5
        # Broad flared peaked officer cap crown + band + glossy dark visor
        m.add_cyl_z(hx - 1.0, hy, hz + 4.0, 12.0, 15.2, 8.5, 20, mat_idx=1)            # Flared crown
        m.add_cyl_z(hx, hy, hz - 1.0, 12.0, 12.0, 4.0, 20, mat_idx=2)                  # Cap band
        m.add_box(hx + 10.0, hy, hz - 2.5, 11.0, 16.0, 1.8, mat_idx=3, ry=18.0)         # Peaked visor
        m.add_box(hx + 12.0, hy, hz + 4.5, 1.8, 3.5, 3.8, mat_idx=3)                   # Cap cockade
        # Tactical officer long-coat armored skirt flaps below waist
        m.add_cyl_z(tx_mid - 1.0, ty_mid, H * 0.45, 21.0, 18.0, 34.0, 14, mat_idx=1)
        # Back field pack + comms handset
        m.add_box(tx_min - 7.5, ty_mid, H * 0.68, 13.0, 24.0, 30.0, mat_idx=2)
        m.add_cyl_z(tx_min - 11.0, ty_mid - 8.0, H * 0.89, 1.1, 0.6, 44.0, 8, mat_idx=3)

    elif bloc == "Axis":
        # Regional Supreme Commander: authentic keffiyeh/turban-shawl silhouette + armored vest + command radio
        hz = head_top_z - 5.0
        # Draped keffiyeh / agal crown & cheek/neck wrap folds
        m.add_sphere(hx - 0.5, hy, hz + 2.5, 14.2, 18, 12, mat_idx=1, sx=1.12, sy=1.12, sz=0.82)
        m.add_cyl_z(hx, hy, hz + 4.5, 13.8, 13.8, 2.8, 18, mat_idx=3)                  # Black agal cord ring
        # Draped keffiyeh shoulder shawl folds falling onto upper chest/shoulders
        m.add_box(hx - 5.5, hy, H * 0.83, 16.0, 29.0, 14.0, mat_idx=1, ry=-10.0)
        for sy in (-13.0, 13.0):
            m.add_box(hx + 4.0, hy + sy, H * 0.78, 10.0, 7.5, 24.0, mat_idx=1, ry=8.0)
        # Heavy commander bandolier + chest radio
        m.add_box(tx_max + 3.5, ty_mid - 8.0, H * 0.73, 5.5, 6.5, 13.0, mat_idx=3)
        m.add_cyl_z(tx_max + 3.5, ty_mid - 9.5, H * 0.85, 0.8, 0.4, 24.0, 6, mat_idx=3)
        # Back commander pack + tall antenna
        m.add_box(tx_min - 7.0, ty_mid, H * 0.68, 12.5, 22.0, 28.0, mat_idx=2)
        m.add_cyl_z(tx_min - 9.0, ty_mid + 8.0, H * 0.92, 1.2, 0.5, 58.0, 8, mat_idx=3)

    else:  # "Pac"
        # Indo-Pacific Marshal: modern high-cut ballistic helmet + NVG mount + digital plate carrier + carbine optic
        hz = head_top_z - 5.0
        # High-cut FAST ballistic helmet shell + side ARC rails
        m.add_sphere(hx - 0.5, hy, hz + 1.5, 13.8, 18, 12, mat_idx=2, sx=1.10, sy=1.06, sz=0.88)
        for sy in (-13.5, 13.5):
            m.add_box(hx, hy + sy, hz - 2.0, 15.0, 2.2, 4.0, mat_idx=3)
        # Front NVG shroud + articulated dual-tube NVG goggles flipped forward/up
        m.add_box(hx + 13.5, hy, hz + 1.0, 3.5, 5.5, 6.0, mat_idx=3)
        m.add_box(hx + 16.5, hy, hz + 3.0, 5.5, 10.0, 4.0, mat_idx=3)
        for sy in (-3.2, 3.2):
            m.add_cyl_x(hx + 15.0, hx + 25.0, hy + sy, hz + 3.2, 2.1, 2.3, 10, mat_idx=3)
        # Collar armor yoke + comms backpack + antenna
        m.add_cyl_z(tx_mid, ty_mid, H * 0.80, 14.5, 13.5, 7.5, 16, mat_idx=2)
        m.add_box(tx_min - 7.0, ty_mid, H * 0.69, 12.0, 22.0, 28.0, mat_idx=2)
        m.add_cyl_z(tx_min - 9.0, ty_mid + 8.0, H * 0.92, 1.2, 0.5, 54.0, 8, mat_idx=3)

    # Convert gear bmesh into temp object (still in cm!) and join onto soldier
    m.bmesh.ops.triangulate(m.bm, faces=m.bm.faces)
    m.bmesh.ops.recalc_face_normals(m.bm, faces=m.bm.faces)
    m.bm.normal_update()
    gear_mesh = bpy.data.meshes.new("TempLeaderGear")
    m.bm.to_mesh(gear_mesh)
    m.bm.free()

    for mat in mats:
        gear_mesh.materials.append(mat)

    gear_obj = bpy.data.objects.new("TempLeaderGearObj", gear_mesh)
    bpy.context.collection.objects.link(gear_obj)

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    gear_obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.join()

    # Apply clean metric UVs (60 cm tile scale) on EVERY face of the joined mesh, then convert cm -> m
    bm_full = bmesh.new()
    bm_full.from_mesh(obj.data)
    bmesh.ops.triangulate(bm_full, faces=bm_full.faces)
    bmesh.ops.recalc_face_normals(bm_full, faces=bm_full.faces)
    bm_full.normal_update()
    apply_metric_box_uvs(bm_full, tile_cm=60.0, uv_name="UVMap")
    for v in bm_full.verts:
        v.co *= 0.01
    bm_full.to_mesh(obj.data)
    bm_full.free()

    stem = f"SM_WW3_Leader_{bloc}"
    obj.name = stem
    obj.data.name = f"{stem}_Mesh"
    obj.data.update()
    return obj


# ==============================================================================
# Runner
# ==============================================================================
def build_all(out_dir: Path, soldier_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    builders: List[Tuple[str, Callable]] = [
        ("SM_WW3_Drone_Reaper",     lambda: build_drone_reaper(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Drone_Shahed",     lambda: build_drone_shahed(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Drone_FPV",        lambda: build_drone_fpv(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Missile_Cruise",   lambda: build_missile_cruise(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Missile_ATGM",     lambda: build_missile_atgm(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Missile_Ballistic",lambda: build_missile_ballistic(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_RocketExhaustCone",lambda: build_rocket_exhaust_cone(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_HeliRotorBlades",  lambda: build_heli_rotor_blades(bpy, bmesh, Euler, Matrix, Vector)),
        ("SM_WW3_Leader_West",      lambda: build_bloc_leader(bpy, bmesh, Euler, Matrix, Vector, soldier_dir, "West")),
        ("SM_WW3_Leader_East",      lambda: build_bloc_leader(bpy, bmesh, Euler, Matrix, Vector, soldier_dir, "East")),
        ("SM_WW3_Leader_Axis",      lambda: build_bloc_leader(bpy, bmesh, Euler, Matrix, Vector, soldier_dir, "Axis")),
        ("SM_WW3_Leader_Pac",       lambda: build_bloc_leader(bpy, bmesh, Euler, Matrix, Vector, soldier_dir, "Pac")),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn in builders:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        size_bytes = export_glb(bpy, obj, out_path)
        info = {
            "name": stem,
            "path": str(out_path),
            "bytes": size_bytes,
            "verts": len(obj.data.vertices),
            "faces": len(obj.data.polygons),
            "materials": [m.name for m in obj.data.materials],
            "uv_layers": [u.name for u in obj.data.uv_layers],
        }
        results.append(info)
        print(f"  [OK] {stem}.glb ({size_bytes} B, {info['verts']}v/{info['faces']}f, mats={info['materials']})")

    too_small = [r for r in results if int(r["bytes"]) <= 2048]
    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 12 and not too_small else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle1_assets_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle1Assets] Built {len(results)}/12 GLBs in {elapsed}s -> {report_path}")
    if report["status"] != "OK":
        raise RuntimeError(f"Cycle 1 GLB validation failed: {too_small}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve(), Path(args.soldier_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
