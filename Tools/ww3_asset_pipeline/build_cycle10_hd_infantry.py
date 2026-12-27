#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 10 Hyper-Realistic Modern Infantry Squad Builder (Blender 5.3.1)
======================================================================================
Builds and exports 5 hyper-realistic, Smart-UV-mapped PBR `.glb` squad meshes into
C:\\WW3_Build\\_Staging\\Converted\\Cycle10_Units\\:

  1. SM_WW3_Inf_Rifle_HD.glb (~1.82m standing combat-ready aim stance, -Y Blender fwd, z_min=0.0)
     - Modern Tactical Rifleman: laced combat boots, tactical trousers + molded kneepads,
       Crye MOLLE plate carrier + 3 mag pouches + radio + CamelBak hydration pack,
       sculpted face + Ops-Core FAST helmet + ComTac earpro + flipped-up NVG mount +
       ballistic goggles, aiming M4A1 carbine with optic, foregrip & curved mag forward.
     - 4 Slots: Mat_HumanSkin, Mat_Inf_Uniform, Mat_TacGear, Mat_Metal_Gunmetal

  2. SM_WW3_Inf_ATGM_HD.glb (~1.82m braced firing stance, -Y Blender fwd, z_min=0.0)
     - Heavy Anti-Tank Guided Missile Operator: reinforced combat boots, heavy ballistic vest +
       shoulder ammo sling + spare missile canister strapped diagonally on back, sculpted face +
       tactical helmet with earpro, aiming shoulder-mounted FGM-148 Javelin ATGM launch tube
       with forward/aft foam end-caps & side-mounted Command Launch Unit (CLU) thermal optic.
     - 4 Slots: Mat_HumanSkin, Mat_Inf_Uniform, Mat_TacGear, Mat_Metal_Gunmetal

  3. SM_WW3_Inf_Sniper_HD.glb (~1.46m low tactical kneeling firing stance, -Y Blender fwd, z_min=0.0)
     - Elite Recon Marksman / Sniper: one knee grounded on tactical kneepad at z_min=0.0,
       sculpted shoulder-draped ghillie camouflage cloak/hood framing sculpted face + balaclava,
       chest rangefinder pouches, aiming extra-long suppressed .338 Lapua / Barrett sniper rifle
       with variable scope, deployed bipod legs & long cylindrical suppressor.
     - 4 Slots: Mat_HumanSkin, Mat_Inf_Sniper, Mat_TacGear, Mat_Metal_Gunmetal

  4. SM_WW3_Inf_SpecOps_HD.glb (~1.83m aggressive CQB breaching stance, -Y Blender fwd, z_min=0.0)
     - Tier-1 Special Operations Breacher / Commando: sleek dark tactical combat uniform,
       heavy assault plate carrier with M84 flashbangs & breaching pack + breaching tool,
       sculpted face with half-face tactical respirator mask + FAST helmet with lowered
       quad-tube GPNVG-18 panoramic night-vision goggles, aiming suppressed compact HK416
       tactical carbine with laser PEQ-15 box & holographic sight.
     - 4 Slots: Mat_HumanSkin, Mat_Inf_SpecOps, Mat_TacGear, Mat_Metal_Gunmetal

  5. SM_WW3_Inf_Medic_HD.glb (~1.81m agile crouching-alert support stance, -Y Blender fwd, z_min=0.0)
     - Combat Field Medic / Combat Engineer: tactical uniform + distinctive heavy square medical
       trauma backpack with embossed cross emblem plate & external tourniquet/splint tubes,
       helmet with headlamp & goggles, chest trauma IFAK pouch, holding compact carbine at low-ready.
     - 4 Slots: Mat_HumanSkin, Mat_Inf_Uniform, Mat_TacGear, Mat_Metal_Gunmetal

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle10_hd_infantry.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Callable, Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle10_Units")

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
    parser = argparse.ArgumentParser(description="Build Cycle 10 HD Modern Infantry Squad GLBs.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Cycle10_Units GLBs.")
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
    """Centimeter-space procedural bmesh builder with anatomical lofting, gear, weapons & Smart UVs."""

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

    def add_loft_pts(
        self, rings_xyz: Sequence[Sequence[Tuple[float, float, float]]],
        mat_idx: int, cap_start: bool = True, cap_end: bool = True, smooth: bool = False,
    ) -> None:
        rings = [[self.bm.verts.new(pt) for pt in ring] for ring in rings_xyz]
        self._loft_rings(rings, mat_idx, cap_start=cap_start, cap_end=cap_end, smooth=smooth)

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

    def add_sphere(
        self, cx: float, cy: float, cz: float, radius: float,
        segs: int, rings: int, mat_idx: int, sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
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

    def add_limb_chain(
        self,
        stations: Sequence[Tuple[Tuple[float, float, float], float, float]],
        segs: int,
        mat_idx: int,
        smooth: bool = True,
    ) -> None:
        """Loft an anatomical limb/tube across stations: ((x,y,z), radius_a, radius_b)."""
        rings: List[List[Tuple[float, float, float]]] = []
        n = len(stations)
        pts = [self.Vector(s[0]) for s in stations]
        prev_u = None
        for idx, (_pos, ra, rb) in enumerate(stations):
            p = pts[idx]
            if idx == 0:
                tangent = (pts[1] - pts[0]).normalized()
            elif idx == n - 1:
                tangent = (pts[-1] - pts[-2]).normalized()
            else:
                tangent = (pts[idx + 1] - pts[idx - 1]).normalized()
            if tangent.length < 1e-5:
                tangent = self.Vector((0.0, 0.0, 1.0))
            if prev_u is None:
                ref = self.Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.85 else self.Vector((0.0, 1.0, 0.0))
                u_ax = tangent.cross(ref).normalized()
            else:
                u_ax = prev_u - tangent * prev_u.dot(tangent)
                if u_ax.length < 1e-5:
                    ref = self.Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.85 else self.Vector((0.0, 1.0, 0.0))
                    u_ax = tangent.cross(ref).normalized()
                else:
                    u_ax.normalize()
            v_ax = tangent.cross(u_ax).normalized()
            prev_u = u_ax
            ring = []
            for si in range(segs):
                ang = (2.0 * math.pi * si) / segs
                pt = p + u_ax * (math.cos(ang) * ra) + v_ax * (math.sin(ang) * rb)
                ring.append((pt.x, pt.y, pt.z))
            rings.append(ring)
        self.add_loft_pts(rings, mat_idx, cap_start=True, cap_end=True, smooth=smooth)

    def finalize(
        self, bpy, name: str, mats: Sequence,
        smart_uv_angle_deg: float = 66.0,
        ground_to_zero: bool = True,
        center_xy: bool = True,
        rotate_z_deg: float = 0.0,
        weld_dist: float = 0.02,
    ):
        """Triangulate, compute outward normals, optional Z rotation, cm -> m, ground Z=0, Smart UV [0,1]."""
        self.bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts, dist=weld_dist)
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()

        if abs(rotate_z_deg) > 1e-4:
            rot_m = self.Matrix.Rotation(math.radians(rotate_z_deg), 4, "Z")
            self.bmesh.ops.transform(self.bm, matrix=rot_m, verts=self.bm.verts)

        min_x = min(v.co.x for v in self.bm.verts)
        max_x = max(v.co.x for v in self.bm.verts)
        min_y = min(v.co.y for v in self.bm.verts)
        max_y = max(v.co.y for v in self.bm.verts)
        min_z = min(v.co.z for v in self.bm.verts)
        cx_off = 0.5 * (min_x + max_x) if center_xy else 0.0
        cy_off = 0.5 * (min_y + max_y) if center_xy else 0.0
        cz_off = min_z if ground_to_zero else 0.0

        for v in self.bm.verts:
            v.co.x = (v.co.x - cx_off) * 0.01
            v.co.y = (v.co.y - cy_off) * 0.01
            v.co.z = (v.co.z - cz_off) * 0.01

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
            island_margin=0.010,
            area_weight=0.0,
            correct_aspect=True,
            scale_to_bounds=True,
        )
        bpy.ops.object.mode_set(mode="OBJECT")

        obj.data.update()
        return obj


# ==============================================================================
# SHARED ANATOMICAL HELPERS (cm, +X fwd prior to -90Z)
# ==============================================================================
def _add_combat_boot(
    m: HDModeler, fx: float, fy: float, yaw_deg: float,
    mat_boot: int, mat_sole: int, sc: float = 1.0,
) -> None:
    """Sculpted laced combat boot grounded cleanly at z=0.0."""
    rad = math.radians(yaw_deg)
    ca, sa = math.cos(rad), math.sin(rad)

    def pt(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        return (fx + (lx * ca - ly * sa) * sc, fy + (lx * sa + ly * ca) * sc, lz * sc)

    # Contoured rounded-toe lugged rubber sole + heel block (Z: 0 .. 2.8 cm)
    sole_rings = []
    for sz_l, s_scale in ((0.0, 0.96), (1.3, 1.03), (2.7, 1.00)):
        ring = []
        for si in range(14):
            ang = (2.0 * math.pi * si) / 14.0
            lx = 4.0 + math.cos(ang) * 13.6 * s_scale
            ly = math.sin(ang) * 5.7 * s_scale
            ring.append(pt(lx, ly, sz_l))
        sole_rings.append(ring)
    m.add_loft_pts(sole_rings, mat_sole, cap_start=True, cap_end=True, smooth=False)
    m.add_cyl(*pt(-5.2, 0.0, 1.6), 5.4 * sc, 5.2 * sc, 2.8 * sc, 12, mat_sole)

    # Rounded leather upper vamp & toe cap + tall laced ankle shaft
    boot_rings = []
    foot_profile = [
        ( 4.0,  2.6, 13.0, 5.4),
        ( 4.2,  5.5, 12.6, 5.2),
        ( 1.5,  8.5, 10.2, 4.9),
        (-2.5, 11.5,  6.8, 4.6),
        (-3.2, 17.5,  5.8, 4.5),
        (-3.4, 23.0,  6.0, 4.7),
    ]
    for lx_c, lz_c, rx_l, ry_l in foot_profile:
        ring = []
        for si in range(14):
            ang = (2.0 * math.pi * si) / 14.0
            lx = lx_c + math.cos(ang) * rx_l
            ly = math.sin(ang) * ry_l
            ring.append(pt(lx, ly, lz_c))
        boot_rings.append(ring)
    m.add_loft_pts(boot_rings, mat_boot, cap_start=True, cap_end=True, smooth=True)

    # Boot tongue & criss-cross laces + eyelets
    for li in range(5):
        lz = 9.0 + li * 2.5
        lx_f = 3.2 - li * 0.45
        p_l = pt(lx_f,  2.3, lz)
        p_r = pt(lx_f, -2.3, lz)
        m.add_strut(p_l, pt(lx_f - 0.5, -2.1, lz + 1.2), 0.42, 0.42, 6, mat_sole)
        m.add_strut(p_r, pt(lx_f - 0.5,  2.1, lz + 1.2), 0.42, 0.42, 6, mat_sole)
        m.add_sphere(*p_l, 0.52, 6, 4, mat_sole)
        m.add_sphere(*p_r, 0.52, 6, 4, mat_sole)


def _add_kneeling_boot(
    m: HDModeler, toe_x: float, fy: float, mat_boot: int, mat_sole: int,
) -> None:
    """Combat boot pitched toe-down for kneeling rear foot: toe cap grounded at z=0.0, heel raised behind."""
    # Toe sole pad resting flat on ground at z=0.0 .. 2.8, angling up toward heel behind
    m.add_limb_chain([
        ((toe_x + 3.0, fy, 1.8), 4.6, 1.8),
        ((toe_x - 2.0, fy, 5.2), 5.2, 4.4),
        ((toe_x - 9.0, fy, 12.5), 5.6, 5.0),
        ((toe_x - 16.0, fy, 20.5), 5.8, 5.2),
    ], 12, mat_boot, smooth=True)
    # Rubber sole & heel lug along underside
    m.add_strut((toe_x + 3.5, fy, 1.5), (toe_x - 17.5, fy, 19.5), 4.2, 4.6, 10, mat_sole)
    m.add_box(toe_x + 1.5, fy, 1.2, 6.0, 9.6, 2.4, mat_sole)
    # Laces along forward-facing vamp
    for li in range(4):
        frac = li / 3.0
        lx = toe_x - 1.5 - frac * 7.0
        lz = 7.0 + frac * 8.0
        m.add_strut((lx + 2.2, fy - 2.0, lz), (lx + 2.2, fy + 2.0, lz + 1.2), 0.4, 0.4, 6, mat_sole)


def _add_sculpted_hand(
    m: HDModeler, wx: float, wy: float, wz: float,
    fwd_dir: Tuple[float, float, float], up_dir: Tuple[float, float, float],
    side_sign: float, mat_skin: int, mat_glove: int, pose: str = "grip",
) -> None:
    """Sculpted tactical gloved palm + exposed/gloved articulated thumb & 4 fingers."""
    f = m.Vector(fwd_dir).normalized()
    u = m.Vector(up_dir).normalized()
    r = f.cross(u).normalized()
    u = r.cross(f).normalized()

    def p(df: float, dr: float, du: float) -> Tuple[float, float, float]:
        v = m.Vector((wx, wy, wz)) + f * df + r * dr + u * du
        return (v.x, v.y, v.z)

    # Tactical knuckle-padded glove palm
    m.add_limb_chain([
        (p(0.0, 0.0, 0.0), 3.1, 1.9),
        (p(4.2, 0.0, 0.0), 3.6, 1.9),
        (p(8.0, 0.0, 0.0), 3.4, 1.5),
    ], 10, mat_glove, smooth=True)
    # Reinforced knuckle pad bar
    m.add_sphere(*p(6.8, 0.0, 1.4), 1.6, 8, 6, mat_glove, sx=1.2, sy=2.1, sz=0.7)

    # Thumb
    thumb_curl = 2.6 if pose == "grip" else 1.4
    m.add_limb_chain([
        (p(2.2, -side_sign * 3.0, 0.4), 1.30, 1.10),
        (p(5.2, -side_sign * 4.0, thumb_curl * 0.5), 1.12, 0.96),
        (p(7.5, -side_sign * 2.8, thumb_curl), 0.90, 0.82),
    ], 8, mat_skin, smooth=True)

    # 4 Articulated Fingers
    finger_offsets = [(-2.4, 8.0, 1.02), (-0.8, 8.6, 0.98), (0.8, 8.2, 0.92), (2.4, 7.0, 0.82)]
    for fi, (dr_o, f_len, rad_f) in enumerate(finger_offsets):
        if pose == "trigger" and fi == 0:
            # Trigger finger resting along receiver / trigger guard
            m.add_limb_chain([
                (p(7.6, dr_o * side_sign, 0.1), rad_f, rad_f * 0.9),
                (p(11.4, dr_o * side_sign, 0.3), rad_f * 0.85, rad_f * 0.8),
                (p(14.2, dr_o * side_sign, -0.3), rad_f * 0.72, rad_f * 0.65),
            ], 8, mat_skin, smooth=True)
        else:
            m.add_limb_chain([
                (p(7.6, dr_o * side_sign, 0.0), rad_f, rad_f * 0.85),
                (p(9.5, dr_o * side_sign, 2.2), rad_f * 0.88, rad_f * 0.80),
                (p(7.4, dr_o * side_sign, 4.0), rad_f * 0.74, rad_f * 0.70),
            ], 8, mat_skin, smooth=True)


def _add_sculpted_head(
    m: HDModeler, hx: float, hy: float, z_neck_top: float,
    mat_skin: int, mat_gear: int, mat_metal: int,
    has_balaclava: bool = False, mat_balaclava: Optional[int] = None,
    has_respirator: bool = False,
    jaw_width: float = 1.0,
) -> float:
    """Sculpted realistic adult human head + optional balaclava or half-face tactical respirator."""
    head_stations = [
        (0.5,  0.0,  6.2,  5.5, 5.2 * jaw_width, 0.90),
        (1.6,  3.0,  8.4,  6.4, 6.2 * jaw_width, 0.78),
        (1.4,  6.8,  9.4,  7.4, 6.9 * jaw_width, 0.84),
        (1.2, 10.6,  9.8,  8.4, 7.4 * jaw_width, 0.94),
        (0.9, 14.2, 10.0,  9.0, 7.5,             0.98),
        (0.2, 18.0,  9.4,  9.2, 7.3,             1.00),
        (-0.5, 21.0, 7.2,  7.5, 5.8,             1.00),
        (-0.8, 22.8, 3.2,  3.4, 2.8,             1.00),
    ]
    n_seg = 22
    rings = []
    for dx, dz_r, rxf, rxb, ry_s, j_pinch in head_stations:
        ring = []
        for si in range(n_seg):
            ang = (2.0 * math.pi * si) / n_seg
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = rxf if ca >= 0.0 else rxb
            if ca > 0.65 and 2.5 <= dz_r <= 5.0:
                rx_u *= 1.06
            py = hy + sa * ry_s * (j_pinch if ca > 0.0 else 1.0)
            px = hx + dx + ca * rx_u
            ring.append((px, py, z_neck_top + dz_r))
        rings.append(ring)
    m.add_loft_pts(rings, mat_skin, cap_start=True, cap_end=True, smooth=True)

    # Brow Ridge + Recessed Eyes
    z_eye = z_neck_top + 13.0
    m.add_limb_chain([
        ((hx + 9.2, hy - 5.2, z_eye + 1.4), 1.4, 1.1),
        ((hx + 10.8, hy - 2.4, z_eye + 1.8), 1.5, 1.2),
        ((hx + 10.9, hy,       z_eye + 1.5), 1.4, 1.1),
        ((hx + 10.8, hy + 2.4, z_eye + 1.8), 1.5, 1.2),
        ((hx + 9.2, hy + 5.2, z_eye + 1.4), 1.4, 1.1),
    ], 8, mat_skin, smooth=True)

    for sy in (-1.0, 1.0):
        m.add_sphere(hx + 9.6, hy + sy * 3.1, z_eye, 1.35, 10, 8, mat_skin, sx=0.9, sy=1.1, sz=0.8)

    # Nose Bridge, Tip & Nostrils
    m.add_limb_chain([
        ((hx + 10.4, hy, z_eye + 1.0), 1.1, 1.1),
        ((hx + 11.8, hy, z_eye - 1.5), 1.1, 1.0),
        ((hx + 12.6, hy, z_eye - 3.2), 1.3, 1.2),
    ], 8, mat_skin, smooth=True)
    for sy in (-1.0, 1.0):
        m.add_sphere(hx + 11.4, hy + sy * 1.15, z_eye - 3.4, 0.95, 8, 6, mat_skin)

    # Upper & Lower Lips + Chin (omit protruding lip ridges under tight balaclava/respirator)
    z_mouth = z_neck_top + 6.8
    if not has_balaclava and not has_respirator:
        m.add_limb_chain([
            ((hx + 9.2, hy - 2.6, z_mouth + 0.5), 0.75, 0.65),
            ((hx + 10.6, hy, z_mouth + 0.6), 0.90, 0.75),
            ((hx + 9.2, hy + 2.6, z_mouth + 0.5), 0.75, 0.65),
        ], 8, mat_skin, smooth=True)
        m.add_limb_chain([
            ((hx + 9.1, hy - 2.3, z_mouth - 0.8), 0.75, 0.65),
            ((hx + 10.5, hy, z_mouth - 0.9), 0.95, 0.80),
            ((hx + 9.1, hy + 2.3, z_mouth - 0.8), 0.75, 0.65),
        ], 8, mat_skin, smooth=True)
        m.add_sphere(hx + 9.7, hy, z_neck_top + 3.2, 2.2, 10, 8, mat_skin, sx=1.0, sy=1.35, sz=0.9)

    # Ears
    for sy in (-1.0, 1.0):
        m.add_sphere(hx - 0.2, hy + sy * 7.6, z_eye - 1.2, 2.4, 10, 8, mat_skin, sx=0.72, sy=0.36, sz=1.38, rz=sy * -12.0)

    # Optional Tactical Balaclava wrapping neck, jaw & lower face (leaves eyes/brow/nose bridge visible)
    if has_balaclava:
        mb = mat_balaclava if mat_balaclava is not None else mat_gear
        bala_rings = []
        for dx, dz_r, rxf, rxb, ry_s in (
            (0.6, -1.8,  7.4, 6.6, 6.5),
            (1.6,  3.0, 10.6, 7.2, 7.2),
            (1.6,  7.0, 11.4, 8.0, 7.6),
            (1.3, 10.2, 11.4, 8.6, 7.8),
        ):
            ring = []
            for si in range(18):
                ang = (2.0 * math.pi * si) / 18.0
                ca, sa = math.cos(ang), math.sin(ang)
                rx_u = rxf if ca >= 0.0 else rxb
                ring.append((hx + dx + ca * rx_u, hy + sa * ry_s, z_neck_top + dz_r))
            bala_rings.append(ring)
        m.add_loft_pts(bala_rings, mb, cap_start=True, cap_end=True, smooth=True)

    # Optional Half-Face Tactical Respirator Mask (SpecOps Breacher)
    if has_respirator:
        # Molded elastomeric nose/mouth cup + front exhalation valve
        m.add_frustum(hx + 10.4, hy, z_neck_top + 4.2, 6.2, 8.6, 4.6, 6.6, 6.4, mat_gear, ry=-12.0)
        m.add_cyl(hx + 13.4, hy, z_neck_top + 7.2, 2.3, 2.0, 2.4, 12, mat_metal, ry=90.0)
        # Dual angled side particulate filter cartridges
        for sy in (-1.0, 1.0):
            m.add_cyl(hx + 9.2, hy + sy * 5.8, z_neck_top + 7.0, 3.3, 3.0, 3.4, 14, mat_metal, rx=sy * -36.0, ry=65.0)
            m.add_cyl(hx + 10.0, hy + sy * 6.5, z_neck_top + 7.0, 2.6, 2.6, 1.2, 12, mat_gear, rx=sy * -36.0, ry=65.0)
            m.add_strut((hx + 8.5, hy + sy * 5.2, z_neck_top + 8.8), (hx - 4.0, hy + sy * 7.8, z_neck_top + 11.2), 0.5, 0.5, 6, mat_gear)

    return z_neck_top + 22.8


def _add_fast_helmet(
    m: HDModeler, hx: float, hy: float, head_top_z: float,
    mat_helmet: int, mat_gear: int, mat_metal: int,
    has_comtac: bool = True,
    nvg_mode: str = "none",   # "none" | "flipped_up" | "quad_down"
    has_goggles: bool = False,
    has_headlamp: bool = False,
    has_counterweight: bool = False,
) -> None:
    """Ops-Core FAST High-Cut Ballistic Helmet + ComTac Earpro + Wilcox NVG + Goggles/Headlamp."""
    hz = head_top_z - 7.8  # Brow rim baseline

    # High-cut helmet shell dome + rear nape drop (leaving high-cut ear arch open for ComTac!)
    helmet_rings = []
    shell_stations = [
        # (dx, dz_rel, rxf, rxb, ry_side, arch_cut)
        (0.0, -1.6, 11.4, 11.8,  9.2, True),
        (0.2,  1.2, 11.6, 11.8,  9.6, True),
        (0.1,  4.4, 11.2, 11.4,  9.4, False),
        (-0.2, 7.6,  9.6, 10.0,  8.2, False),
        (-0.5, 10.0, 6.4,  6.8,  5.6, False),
        (-0.6, 11.4, 2.4,  2.6,  2.2, False),
    ]
    n_seg = 22
    for dx, dz_r, rxf, rxb, ry_s, arch in shell_stations:
        ring = []
        for si in range(n_seg):
            ang = (2.0 * math.pi * si) / n_seg
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = rxf if ca >= 0.0 else rxb
            z_u = hz + dz_r
            # High-cut ear arch cutout on sides (-0.25 < ca < 0.35)
            if arch and -0.28 < ca < 0.35:
                z_u += 2.6 * (1.0 - dz_r / 2.0)
            # Nape drop on rear
            if dz_r < 0.0 and ca < -0.45:
                z_u -= 2.4
            ring.append((hx + dx + ca * rx_u, hy + sa * ry_s, z_u))
        helmet_rings.append(ring)
    m.add_loft_pts(helmet_rings, mat_helmet, cap_start=True, cap_end=True, smooth=True)

    # Side ARC accessory rails + Velcro panels + chinstrap harness
    for sy in (-1.0, 1.0):
        m.add_box(hx + 1.2, hy + sy * 9.3, hz + 2.8, 12.0, 1.4, 2.2, mat_gear, ry=-8.0, rz=sy * 10.0)
        # Chinstrap Y-harness down to jaw
        m.add_strut((hx + 3.2, hy + sy * 8.2, hz + 1.2), (hx + 4.0, hy + sy * 5.8, hz - 10.5), 0.55, 0.55, 6, mat_gear)
        m.add_strut((hx - 3.5, hy + sy * 8.0, hz - 1.2), (hx + 4.0, hy + sy * 5.8, hz - 10.5), 0.55, 0.55, 6, mat_gear)
    m.add_box(hx + 5.6, hy, hz - 11.4, 2.4, 6.2, 2.2, mat_gear)  # Chin cup

    # Wilcox NVG Forehead Shroud
    m.add_box(hx + 11.5, hy, hz + 2.4, 2.0, 4.6, 5.2, mat_metal, ry=-18.0)

    # Peltor ComTac Tactical Earpro + ARC-Rail Arms + Boom Mic
    if has_comtac:
        for sy in (-1.0, 1.0):
            m.add_cyl(hx + 0.2, hy + sy * 8.8, hz - 2.6, 3.6, 3.2, 3.0, 14, mat_gear, rx=90.0)
            m.add_cyl(hx + 0.2, hy + sy * 10.4, hz - 2.6, 2.8, 2.4, 1.2, 12, mat_metal, rx=90.0)
            m.add_strut((hx + 0.2, hy + sy * 9.6, hz + 2.2), (hx + 0.2, hy + sy * 10.4, hz - 1.6), 0.65, 0.55, 6, mat_metal)
        # Boom microphone from left earcup curving to mouth
        m.add_strut((hx + 1.8, hy + 10.2, hz - 3.2), (hx + 11.6, hy + 3.4, hz - 7.4), 0.52, 0.42, 6, mat_metal)
        m.add_sphere(hx + 11.8, hy + 3.2, hz - 7.5, 0.85, 8, 6, mat_gear)

    # Ballistic Goggles strapped onto helmet brow (leaves sculpted face & eyes completely readable)
    if has_goggles:
        for sy in (-1.0, 1.0):
            m.add_box(hx + 10.6, hy + sy * 3.8, hz - 0.1, 2.4, 5.6, 3.6, mat_gear, rz=sy * -18.0, ry=-10.0)
            m.add_box(hx + 11.4, hy + sy * 3.8, hz - 0.1, 1.2, 4.6, 2.6, mat_metal, rz=sy * -18.0, ry=-10.0)
            # Elastic goggle strap wrapping around helmet sides & rear
            m.add_strut((hx + 9.2, hy + sy * 6.8, hz - 0.1), (hx - 4.0, hy + sy * 9.6, hz + 0.2), 0.9, 0.9, 6, mat_gear)
        m.add_box(hx + 11.6, hy, hz + 0.1, 2.0, 2.8, 1.8, mat_gear, ry=-10.0)
        m.add_box(hx - 11.2, hy, hz + 0.2, 1.4, 14.0, 2.0, mat_gear)

    # Tactical LED Headlamp mounted on helmet front rim
    if has_headlamp:
        m.add_box(hx + 12.2, hy, hz + 2.6, 2.6, 5.4, 2.8, mat_metal, ry=-14.0)
        m.add_cyl(hx + 13.4, hy - 1.2, hz + 2.6, 1.0, 1.0, 1.0, 10, mat_gear, ry=90.0)
        m.add_cyl(hx + 13.4, hy + 1.2, hz + 2.6, 0.8, 0.8, 1.0, 10, mat_gear, ry=90.0)

    # Flipped-Up Dual-Tube NVG Mount (Rifleman)
    if nvg_mode == "flipped_up":
        # Articulated Wilcox L4 G24 arm folded upward onto brow
        m.add_strut((hx + 11.8, hy, hz + 3.0), (hx + 13.4, hy, hz + 7.2), 0.9, 0.8, 8, mat_metal)
        m.add_box(hx + 10.6, hy, hz + 8.6, 4.4, 7.6, 2.4, mat_metal, ry=-32.0)
        for sy in (-1.0, 1.0):
            m.add_cyl(hx + 8.4, hy + sy * 3.0, hz + 10.4, 1.8, 1.7, 6.8, 12, mat_metal, ry=-48.0)
            m.add_cyl(hx + 6.4, hy + sy * 3.0, hz + 12.2, 2.1, 2.0, 1.4, 12, mat_gear, ry=-48.0)

    # Lowered Quad-Tube GPNVG-18 Panoramic Night-Vision Goggles (SpecOps Breacher)
    elif nvg_mode == "quad_down":
        # Lowered dovetail arm + horizontal panoramic bridge right in front of eyes
        m.add_strut((hx + 11.8, hy, hz + 2.8), (hx + 15.2, hy, hz - 0.6), 0.9, 0.85, 8, mat_metal)
        m.add_box(hx + 15.4, hy, hz - 1.2, 2.6, 13.6, 2.0, mat_metal)
        # 4 splayed panoramic tubes (inner pair straight, outer pair angled outward ±18 deg)
        for sy_t, yaw_t, dy_t in ((-1.0, -18.0, -5.8), (-0.45, -3.0, -2.2), (0.45, 3.0, 2.2), (1.0, 18.0, 5.8)):
            m.add_cyl(hx + 16.4, hy + dy_t, hz - 2.6, 1.65, 1.55, 8.2, 12, mat_metal, ry=92.0, rz=yaw_t)
            m.add_cyl(hx + 20.4, hy + dy_t * 1.12, hz - 2.7, 1.95, 1.85, 1.8, 12, mat_gear, ry=92.0, rz=yaw_t)

    # Rear Helmet Counterweight Battery Pack & Crown IR Strobe (SpecOps)
    if has_counterweight:
        m.add_box(hx - 11.4, hy, hz + 0.6, 3.2, 8.4, 4.8, mat_gear, ry=10.0)
        m.add_box(hx - 1.0, hy, hz + 11.2, 4.8, 3.6, 1.8, mat_metal)


def _add_plate_carrier(
    m: HDModeler, sc: float, pelvis_z: float, torso_lean_deg: float, torso_yaw_deg: float,
    mat_gear: int, mat_metal: int, mat_uniform: int,
    num_mag_pouches: int = 3, with_radio: bool = True,
    with_ifak: bool = False, with_flashbangs: bool = False,
    with_rangefinder: bool = False,
) -> Tuple:
    """Detailed Crye-style MOLLE tactical plate carrier aligned to leaned/bladed torso."""
    xf_t = m._xform(0.0, 0.0, pelvis_z, ry=torso_lean_deg, rz=torso_yaw_deg)

    def box_t(lx, ly, lz, sx, sy, sz, mat, rx=0.0, ry=0.0, rz=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(
            res["verts"], mat,
            xf_t @ m._xform(lx, ly, lz, rx=rx, ry=ry, rz=rz) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)),
            False,
        )

    def cyl_t(lx, ly, lz, r0, r1, length, mat, rx=0.0, ry=0.0, rz=0.0):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=10, radius1=r0, radius2=r1, depth=length)
        m._tag_verts(res["verts"], mat, xf_t @ m._xform(lx, ly, lz, rx=rx, ry=ry, rz=rz), True)

    def frustum_t(lx, ly, lz_bot, sx0, sy0, sx1, sy1, h, mat, ry=0.0):
        hx0, hy0, hx1, hy1 = sx0 * 0.5, sy0 * 0.5, sx1 * 0.5, sy1 * 0.5
        pts = [
            (-hx0, -hy0, 0.0), (hx0, -hy0, 0.0), (hx0, hy0, 0.0), (-hx0, hy0, 0.0),
            (-hx1, -hy1, h),   (hx1, -hy1, h),   (hx1, hy1, h),   (-hx1, hy1, h),
        ]
        vs = [m.bm.verts.new(p) for p in pts]
        for idxs in ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)):
            f = m.bm.faces.new([vs[i] for i in idxs])
            f.material_index = mat
            f.smooth = False
        m.bmesh.ops.transform(m.bm, matrix=xf_t @ m._xform(lx, ly, lz_bot, ry=ry), verts=vs)

    # Front & back contoured beveled SAPI armor plates (relative to pelvis_z)
    frustum_t(13.2, 0.0, 18.0 * sc, 5.8, 26.5, 4.4, 21.0, 28.0 * sc, mat_gear, ry=-2.0)
    frustum_t(-12.2, 0.0, 18.0 * sc, 5.8, 26.5, 4.4, 21.0, 28.0 * sc, mat_gear, ry=2.0)

    # Side cummerbund wraps + padded shoulder straps + MOLLE PALS strips
    for sy in (-1.0, 1.0):
        box_t(0.5, sy * 18.0, 27.0 * sc, 21.0, 4.0, 16.0 * sc, mat_gear)
        box_t(1.0, sy * 12.0, 52.0 * sc, 21.0, 7.0, 4.2, mat_gear)
        for wi in range(4):
            box_t(15.3, sy * 5.2, (23.0 + wi * 5.0) * sc, 1.2, 9.2, 1.8, mat_metal)

    # Front rifle magazine shingle pouches
    if num_mag_pouches > 0:
        offsets = [-7.8, 0.0, 7.8] if num_mag_pouches >= 3 else [-4.5, 4.5]
        for my in offsets[:num_mag_pouches]:
            box_t(16.6, my, 25.5 * sc, 4.8, 6.6, 13.0 * sc, mat_gear)
            box_t(17.0, my, 32.8 * sc, 4.0, 5.4, 3.0, mat_metal)

    # Admin chest pouch + Velcro patch
    box_t(15.8, 0.0, 41.5 * sc, 3.4, 14.2, 7.2, mat_gear)

    # PRC tactical radio + whip antenna + shoulder PTT handset
    if with_radio:
        box_t(12.0, 14.8, 36.0 * sc, 6.2, 5.8, 13.5, mat_metal, rz=16.0)
        cyl_t(12.0, 15.6, 52.5 * sc, 0.65, 0.32, 24.0, mat_metal)
        box_t(12.6, 11.2, 47.0 * sc, 3.8, 4.4, 6.8, mat_metal, ry=-20.0)

    # Medic chest trauma IFAK pouch + shears
    if with_ifak:
        box_t(17.6, -9.5, 39.0 * sc, 5.4, 8.6, 10.5, mat_gear)
        box_t(20.4, -9.5, 39.0 * sc, 0.9, 4.8, 1.6, mat_metal)
        box_t(20.4, -9.5, 39.0 * sc, 0.9, 1.6, 4.8, mat_metal)
        # Trauma shears handles tucked behind IFAK
        box_t(15.4, -13.2, 45.2 * sc, 1.4, 2.8, 6.2, mat_metal, rz=12.0)

    # SpecOps M84 cylindrical flashbang grenades
    if with_flashbangs:
        for fy_g in (-13.6, -9.2):
            cyl_t(15.4, fy_g, 38.5 * sc, 2.0, 2.0, 11.2, mat_metal)
            cyl_t(15.4, fy_g, 44.5 * sc, 2.2, 2.2, 1.6, mat_gear)
            box_t(17.2, fy_g, 41.0 * sc, 1.2, 1.4, 7.2, mat_metal)  # Spoon lever

    # Sniper chest laser rangefinder & ballistic pouches
    if with_rangefinder:
        box_t(17.2, 8.2, 39.5 * sc, 5.2, 7.8, 10.2, mat_gear)
        box_t(17.2, -8.5, 38.5 * sc, 4.8, 6.8, 9.2, mat_gear)
        cyl_t(19.6, 7.2, 41.0 * sc, 1.4, 1.4, 2.2, mat_metal, ry=90.0)

    return xf_t


def _build_soldier_anatomy(
    m: HDModeler,
    mat_skin: int, mat_uniform: int, mat_gear: int, mat_metal: int,
    height_cm: float,
    pelvis_z_cm: float,
    torso_lean_deg: float,
    torso_yaw_deg: float,
    l_foot: Tuple[float, float, float],
    r_foot: Optional[Tuple[float, float, float]],
    l_knee_xy: Tuple[float, float, float],
    r_knee_xy: Tuple[float, float, float],
    l_arm: Tuple[Tuple[float, float, float], Tuple[float, float, float], str],
    r_arm: Tuple[Tuple[float, float, float], Tuple[float, float, float], str],
    kneeling_right: bool = False,
    has_balaclava: bool = False,
    has_respirator: bool = False,
    shoulder_scale: float = 1.0,
) -> Dict[str, object]:
    """Build hyper-realistic anatomical soldier body in cm (+X fwd) with parametric stance."""
    sc = height_cm / 192.0

    # 1. Left & Right Legs + Boots
    _add_combat_boot(m, l_foot[0], l_foot[1], l_foot[2], mat_metal, mat_gear, sc=sc)
    l_hip = (0.5 * math.cos(math.radians(torso_yaw_deg)), 9.6 * sc, pelvis_z_cm + 3.5)
    l_ankle = (l_foot[0] - 2.5 * sc, l_foot[1], 21.0 * sc)
    l_thigh = (0.5 * (l_hip[0] + l_knee_xy[0]), 0.5 * (l_hip[1] + l_knee_xy[1]), 0.5 * (l_hip[2] + l_knee_xy[2]))
    l_calf = (0.5 * (l_knee_xy[0] + l_ankle[0]) - 1.5, 0.5 * (l_knee_xy[1] + l_ankle[1]), 0.5 * (l_knee_xy[2] + l_ankle[2]))
    m.add_limb_chain([
        (l_hip,   10.2 * sc, 9.6 * sc),
        (l_thigh,  9.2 * sc, 8.8 * sc),
        (l_knee_xy, 7.5 * sc, 7.2 * sc),
        (l_calf,   7.5 * sc, 7.0 * sc),
        (l_ankle,  6.1 * sc, 5.7 * sc),
    ], 14, mat_uniform, smooth=True)
    # Cargo pocket & molded kneepad on left leg
    m.add_box(l_thigh[0] - 0.5, l_thigh[1] + 8.0 * sc, l_thigh[2] - 1.5, 11.5, 3.8, 15.0, mat_uniform, rz=4.0)
    m.add_box(l_knee_xy[0] + 6.2 * sc, l_knee_xy[1], l_knee_xy[2], 4.2, 10.2, 13.0, mat_gear, ry=8.0)
    m.add_box(l_knee_xy[0] + 7.4 * sc, l_knee_xy[1], l_knee_xy[2], 2.2, 7.4, 9.2, mat_metal, ry=8.0)

    if kneeling_right:
        # Grounded kneeling right leg: hard-shell kneepad bottom sits flush at z = 0.0!
        r_hip = (-1.5, -9.8 * sc, pelvis_z_cm + 2.5)
        r_knee = (r_knee_xy[0], r_knee_xy[1], 7.0)
        r_ankle = (r_knee_xy[0] - 33.0, r_knee_xy[1], 10.8)
        r_thigh = (0.5 * (r_hip[0] + r_knee[0]) + 1.0, 0.5 * (r_hip[1] + r_knee[1]), 0.5 * (r_hip[2] + r_knee[2]))
        r_calf = (0.5 * (r_knee[0] + r_ankle[0]), 0.5 * (r_knee[1] + r_ankle[1]), 8.5)
        m.add_limb_chain([
            (r_hip,   10.0 * sc, 9.4 * sc),
            (r_thigh,  9.0 * sc, 8.6 * sc),
            (r_knee,   7.4 * sc, 6.8 * sc),
            (r_calf,   7.2 * sc, 6.8 * sc),
            (r_ankle,  5.8 * sc, 5.4 * sc),
        ], 14, mat_uniform, smooth=True)
        # Grounded kneepad at z_min = 0.0 (center z=3.5, height=7.0 -> bottom at z=0.0!)
        m.add_box(r_knee[0] + 1.5, r_knee[1], 3.6, 12.5, 10.5, 7.2, mat_gear)
        m.add_box(r_knee[0] + 2.0, r_knee[1], 2.2, 9.5, 8.0, 4.4, mat_metal)
        _add_kneeling_boot(m, r_ankle[0] - 4.0, r_ankle[1], mat_metal, mat_gear)
    else:
        assert r_foot is not None
        _add_combat_boot(m, r_foot[0], r_foot[1], r_foot[2], mat_metal, mat_gear, sc=sc)
        r_hip = (-0.5 * math.cos(math.radians(torso_yaw_deg)), -9.6 * sc, pelvis_z_cm + 3.5)
        r_ankle = (r_foot[0] - 2.5 * sc, r_foot[1], 21.0 * sc)
        r_thigh = (0.5 * (r_hip[0] + r_knee_xy[0]), 0.5 * (r_hip[1] + r_knee_xy[1]), 0.5 * (r_hip[2] + r_knee_xy[2]))
        r_calf = (0.5 * (r_knee_xy[0] + r_ankle[0]) - 1.5, 0.5 * (r_knee_xy[1] + r_ankle[1]), 0.5 * (r_knee_xy[2] + r_ankle[2]))
        m.add_limb_chain([
            (r_hip,   10.2 * sc, 9.6 * sc),
            (r_thigh,  9.2 * sc, 8.8 * sc),
            (r_knee_xy, 7.5 * sc, 7.2 * sc),
            (r_calf,   7.5 * sc, 7.0 * sc),
            (r_ankle,  6.1 * sc, 5.7 * sc),
        ], 14, mat_uniform, smooth=True)
        m.add_box(r_thigh[0] - 0.5, r_thigh[1] - 8.0 * sc, r_thigh[2] - 1.5, 11.5, 3.8, 15.0, mat_uniform, rz=-4.0)
        m.add_box(r_knee_xy[0] + 6.2 * sc, r_knee_xy[1], r_knee_xy[2], 4.2, 10.2, 13.0, mat_gear, ry=8.0)
        m.add_box(r_knee_xy[0] + 7.4 * sc, r_knee_xy[1], r_knee_xy[2], 2.2, 7.4, 9.2, mat_metal, ry=8.0)

    # 2. Articulated Torso (transformed from pelvis_z by lean & yaw)
    xf_t = m._xform(0.0, 0.0, pelvis_z_cm, ry=torso_lean_deg, rz=torso_yaw_deg)
    torso_stations = [
        (-1.2,  -9.0 * sc,  8.8,  9.6, 13.8),
        (-1.0,  -3.0 * sc, 11.4, 12.2, 17.8),
        ( 0.0,   7.0 * sc, 11.6, 11.8, 17.8),
        ( 0.5,  19.0 * sc, 10.8, 10.6, 15.6),
        ( 1.2,  33.0 * sc, 13.0, 12.0, 18.6),
        ( 1.8,  45.0 * sc, 13.8, 12.4, 19.8 * shoulder_scale),
        ( 1.0,  55.0 * sc, 11.6, 11.2, 20.6 * shoulder_scale),
        ( 0.5,  62.5 * sc,  7.6,  8.0,  8.8),
    ]
    t_rings = []
    for dx, dz_r, rxf, rxb, ry_s in torso_stations:
        ring = []
        for si in range(18):
            ang = (2.0 * math.pi * si) / 18.0
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = rxf if ca >= 0.0 else rxb
            v_world = xf_t @ m.Vector((dx + ca * rx_u, sa * ry_s, dz_r))
            ring.append((v_world.x, v_world.y, v_world.z))
        t_rings.append(ring)
    m.add_loft_pts(t_rings, mat_uniform, cap_start=True, cap_end=True, smooth=True)

    # Tactical belt + buckle + drop-leg holster (right thigh)
    belt_v = xf_t @ m.Vector((0.2, 0.0, 9.0 * sc))
    m.add_cyl(belt_v.x, belt_v.y, belt_v.z, 17.4, 17.2, 5.4, 18, mat_gear, ry=torso_lean_deg, rz=torso_yaw_deg)
    buck_v = xf_t @ m.Vector((12.4, 0.0, 9.0 * sc))
    m.add_box(buck_v.x, buck_v.y, buck_v.z, 2.8, 7.6, 5.2, mat_metal, ry=torso_lean_deg, rz=torso_yaw_deg)
    if not kneeling_right:
        m.add_box(r_thigh[0] + 0.5, r_thigh[1] - 9.2 * sc, r_thigh[2], 11.0, 4.8, 16.5, mat_gear)
        m.add_box(r_thigh[0] + 1.8, r_thigh[1] - 10.2 * sc, r_thigh[2] + 5.5, 12.2, 3.0, 4.5, mat_metal)

    # 3. Neck & Sculpted Head (head faces straight +X so operator aims down sights!)
    neck_base = xf_t @ m.Vector((0.6, 0.0, 62.5 * sc))
    neck_top = xf_t @ m.Vector((1.4, 0.0, 69.5 * sc))
    m.add_cyl(neck_base.x, neck_base.y, neck_base.z, 8.2, 7.6, 4.6, 16, mat_uniform, ry=torso_lean_deg)
    m.add_limb_chain([
        ((neck_base.x, neck_base.y, neck_base.z), 6.4, 6.5),
        ((0.5 * (neck_base.x + neck_top.x), 0.5 * (neck_base.y + neck_top.y), 0.5 * (neck_base.z + neck_top.z)), 5.9, 5.9),
        ((neck_top.x, neck_top.y, neck_top.z), 5.7, 5.6),
    ], 14, mat_skin if not has_balaclava else mat_gear, smooth=True)

    head_top_z = _add_sculpted_head(
        m, hx=neck_top.x, hy=neck_top.y, z_neck_top=neck_top.z - 2.0,
        mat_skin=mat_skin, mat_gear=mat_gear, mat_metal=mat_metal,
        has_balaclava=has_balaclava, mat_balaclava=mat_gear,
        has_respirator=has_respirator,
    )

    # 4. Left & Right Articulated Arms (originating cleanly from leaned/bladed shoulders!)
    sh_l_v = xf_t @ m.Vector((0.5, +19.5 * sc * shoulder_scale, 53.5 * sc))
    sh_r_v = xf_t @ m.Vector((0.5, -19.5 * sc * shoulder_scale, 53.5 * sc))

    for sy_s, sh_v, arm_spec in ((+1.0, sh_l_v, l_arm), (-1.0, sh_r_v, r_arm)):
        el, wr, hand_pose = arm_spec
        sh = (sh_v.x, sh_v.y, sh_v.z)
        mid_bicep = (0.5 * (sh[0] + el[0]), 0.5 * (sh[1] + el[1]), 0.5 * (sh[2] + el[2]))
        m.add_limb_chain([
            (sh,        6.4 * sc, 6.0 * sc),
            (mid_bicep, 5.8 * sc, 5.4 * sc),
            (el,        5.3 * sc, 5.0 * sc),
            (wr,        4.2 * sc, 4.0 * sc),
        ], 12, mat_uniform, smooth=True)
        m.add_sphere(sh[0], sh[1], sh[2], 6.0 * sc, 12, 8, mat_uniform)
        m.add_sphere(wr[0], wr[1], wr[2], 3.7 * sc, 10, 6, mat_gear)
        fore_vec = m.Vector(wr) - m.Vector(el)
        if fore_vec.length < 1e-3:
            fore_vec = m.Vector((1.0, 0.0, 0.0))
        _add_sculpted_hand(
            m, wr[0], wr[1], wr[2],
            fwd_dir=(fore_vec.x, fore_vec.y, fore_vec.z),
            up_dir=(0.0, 0.0, 1.0),
            side_sign=sy_s,
            mat_skin=mat_skin,
            mat_glove=mat_gear,
            pose=hand_pose,
        )

    return {
        "sc": sc,
        "xf_t": xf_t,
        "hx": neck_top.x,
        "hy": neck_top.y,
        "head_top_z": head_top_z,
        "sh_l": (sh_l_v.x, sh_l_v.y, sh_l_v.z),
        "sh_r": (sh_r_v.x, sh_r_v.y, sh_r_v.z),
    }


# ==============================================================================
# HYPER-REALISTIC MODERN WEAPONS (cm)
# ==============================================================================
def _add_weapon_m4a1_hd(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
    suppressed: bool = False, has_peq: bool = False, has_foregrip: bool = True,
) -> None:
    """Detailed M4A1 / HK416 tactical carbine with rail optic, PEQ box, foregrip, PMAG & optional suppressor."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lry=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, ry=lry) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=12, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(0.0, 0.0, 0.0, 22.0, 4.2, 7.2, mat_metal)               # Upper/lower receiver
    box(-18.5, 0.0, -0.5, 15.5, 3.8, 10.6, mat_gear)           # SOPMOD buttstock
    cyl_x(-22.0, -10.5, 0.0, 1.4, 1.8, 1.8, mat_metal)         # Buffer tube
    box(-4.5, 0.0, -7.2, 4.4, 3.0, 9.6, mat_gear, lry=22.0)    # Pistol grip
    box(6.5, 0.0, -9.8, 6.2, 2.8, 15.6, mat_gear, lry=-12.0)   # 30-rd curved PMAG
    box(20.5, 0.0, 0.8, 22.0, 4.6, 5.2, mat_metal)             # Quad-rail / M-LOK handguard
    if has_foregrip:
        box(19.5, 0.0, -4.8, 3.2, 3.0, 7.4, mat_gear)          # Vertical foregrip
    # EOTech holographic sight + optional flip magnifier
    box(3.5, 0.0, 5.2, 9.5, 3.8, 4.2, mat_metal)
    box(-2.8, 0.0, 5.2, 5.5, 3.2, 3.4, mat_metal)
    if has_peq:
        # Top-rail AN/PEQ-15 IR laser aiming box + side weapon light
        box(25.0, 0.0, 4.6, 8.8, 5.4, 2.6, mat_gear)
        cyl_x(21.0, 28.5, -3.2, 0.8, 1.3, 1.3, mat_metal)
    cyl_x(31.5, 45.0, 0.0, 0.8, 1.25, 1.15, mat_metal)         # Barrel
    if suppressed:
        cyl_x(42.0, 59.0, 0.0, 0.8, 2.25, 2.25, mat_metal)     # Tactical suppressor
        for sx_r in (45.0, 50.0, 55.0):
            cyl_x(sx_r, sx_r + 1.2, 0.0, 0.8, 2.42, 2.42, mat_gear)
    else:
        cyl_x(45.0, 50.5, 0.0, 0.8, 1.6, 1.5, mat_metal)       # Flash hider
        box(34.5, 0.0, 3.6, 3.0, 1.4, 4.4, mat_metal)          # Front sight post


def _add_weapon_javelin_atgm(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int, mat_uni: int,
) -> None:
    """Shoulder-mounted FGM-148 Javelin ATGM launch tube + foam end-caps + Command Launch Unit (CLU)."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lrx=0.0, lry=0.0, lrz=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, lrx, lry, lrz) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, segs, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=segs, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    # Main composite launch tube (118 cm total: -54 .. +64 cm)
    cyl_x(-44.0, 54.0, 0.0, 0.0, 7.2, 7.2, 18, mat_uni)
    # Reinforcement barrel bands
    for bx in (-22.0, 4.0, 30.0):
        cyl_x(bx, bx + 4.5, 0.0, 0.0, 7.8, 7.8, 18, mat_metal)
    # Forward & Aft Thick Molded Foam Shock-Absorber End-Caps (8-sided beveled bumpers)
    cyl_x(53.0, 65.0, 0.0, 0.0, 9.6, 8.8, 12, mat_gear)
    cyl_x(55.0, 63.0, 0.0, 0.0, 10.2, 10.2, 8, mat_gear)
    cyl_x(64.5, 65.6, 0.0, 0.0, 6.2, 6.2, 16, mat_metal)        # Forward seeker aperture cover
    cyl_x(-56.0, -43.0, 0.0, 0.0, 8.8, 9.8, 12, mat_gear)
    cyl_x(-54.0, -45.0, 0.0, 0.0, 10.2, 10.2, 8, mat_gear)
    cyl_x(-57.5, -55.5, 0.0, 0.0, 6.4, 5.4, 14, mat_metal)      # Aft venturi exhaust ring
    # Top carry handle & nylon sling mounts
    box(8.0, 0.0, 9.4, 18.0, 3.2, 3.0, mat_metal)
    box(0.0, 0.0, 8.0, 22.0, 3.6, 1.8, mat_gear)

    # Side-Mounted Command Launch Unit (CLU) Thermal Optic on +Y (left) side of tube!
    box(16.0, 11.2, 1.5, 24.0, 11.5, 13.5, mat_gear)            # Main CLU armored housing
    cyl_x(27.0, 35.0, 12.2, 2.5, 4.6, 5.2, 14, mat_metal)       # Forward thermal objective lens hood
    cyl_x(27.0, 33.0, 10.5, -3.2, 2.8, 3.0, 12, mat_metal)      # Day-sight lens aperture
    # Angled rubber eyepiece extending back & inward toward operator's eye!
    box(2.5, 12.5, 4.5, 9.0, 4.8, 4.8, mat_metal, lrz=-24.0)
    cyl_x(-2.5, 3.5, 14.0, 5.2, 2.4, 2.8, 12, mat_gear)         # Rubber eye-cup
    # Twin CLU sculpted handgrips (left & right underside/sides of CLU)
    box(18.0, 17.8, -8.0, 4.6, 3.8, 11.5, mat_metal, lrx=18.0, lry=10.0)
    box(14.0, 5.2, -9.2, 4.6, 3.8, 11.5, mat_metal, lrx=-16.0, lry=10.0)


def _add_weapon_sniper_338(
    m: HDModeler, cx: float, cy: float, cz: float,
    rx: float, ry: float, rz: float, mat_metal: int, mat_gear: int,
) -> None:
    """Extra-long suppressed .338 Lapua / Barrett anti-materiel sniper rifle with variable scope & bipod."""
    xf = m._xform(cx, cy, cz, rx, ry, rz)

    def box(lx, ly, lz, sx, sy, sz, mat, lrx=0.0, lry=0.0, lrz=0.0):
        res = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res["verts"], mat, xf @ m._xform(lx, ly, lz, lrx, lry, lrz) @ m.Matrix.Diagonal((sx, sy, sz, 1.0)), False)

    def cyl_x(x0, x1, ly, lz, r0, r1, mat):
        res = m.bmesh.ops.create_cone(m.bm, cap_ends=True, cap_tris=False, segments=12, radius1=r0, radius2=r1, depth=abs(x1 - x0))
        m._tag_verts(res["verts"], mat, xf @ m._xform(0.5 * (x0 + x1), ly, lz, ry=90.0), True)

    box(0.0, 0.0, 0.0, 26.0, 4.4, 7.6, mat_metal)               # Heavy precision receiver
    # Skeletonized precision buttstock + adjustable cheek riser + rear buttpad
    box(-21.0, 0.0, 1.5, 18.0, 3.2, 2.8, mat_metal)
    box(-21.0, 0.0, -3.5, 16.0, 2.8, 2.4, mat_metal, lry=14.0)
    box(-29.0, 0.0, -1.2, 3.2, 3.8, 12.2, mat_gear)
    box(-19.5, 0.0, 4.2, 11.0, 4.2, 3.0, mat_gear)             # Cheek riser
    box(-5.5, 0.0, -7.2, 4.6, 3.2, 9.8, mat_gear, lry=20.0)    # Pistol grip
    box(6.5, 0.0, -9.2, 9.6, 3.4, 13.5, mat_gear, lry=-6.0)    # 10-rd .338 Lapua box mag
    # Bolt handle sticking out right side
    box(1.5, -4.5, 1.0, 2.2, 5.2, 1.8, mat_metal)
    # Long M-LOK handguard + full-length picatinny top rail
    box(28.0, 0.0, 0.8, 34.0, 4.8, 5.6, mat_gear)
    box(14.0, 0.0, 4.4, 48.0, 2.6, 1.8, mat_metal)

    # Large Variable Sniper Scope (dual rings, main tube, turrets, objective bell & sunshade)
    cyl_x(-3.0, 22.0, 0.0, 8.6, 1.9, 1.9, mat_metal)
    cyl_x(21.5, 34.0, 0.0, 8.6, 2.2, 3.4, mat_metal)           # Objective bell + sunshade
    cyl_x(-8.0, -2.5, 0.0, 8.6, 2.6, 2.0, mat_metal)           # Ocular bell
    box(7.5, 0.0, 10.6, 3.0, 3.0, 2.6, mat_metal)              # Elevation turret
    box(7.5, 2.4, 8.6, 2.6, 2.4, 2.6, mat_metal)               # Windage turret
    for rx_r in (1.0, 14.0):
        box(rx_r, 0.0, 6.4, 2.8, 3.8, 4.2, mat_metal)          # Scope rings

    # Deployed Twin Front Bipod Legs connected cleanly to handguard mount & foot pads
    for sy in (-1.0, 1.0):
        mount_p = xf @ m.Vector((39.5, sy * 2.2, -2.0))
        foot_p = xf @ m.Vector((47.5, sy * 9.5, -18.0))
        m.add_strut((mount_p.x, mount_p.y, mount_p.z), (foot_p.x, foot_p.y, foot_p.z), 1.25, 1.05, 8, mat_metal)
        res_f = m.bmesh.ops.create_cube(m.bm, size=1.0)
        m._tag_verts(res_f["verts"], mat_gear, m._xform(foot_p.x, foot_p.y, foot_p.z) @ m.Matrix.Diagonal((3.6, 3.2, 2.2, 1.0)), False)

    # Heavy Fluted Barrel + Extra-Long Cylindrical Tactical Suppressor
    cyl_x(45.0, 74.0, 0.0, 0.8, 1.55, 1.40, mat_metal)
    cyl_x(71.0, 102.0, 0.0, 0.8, 2.45, 2.45, mat_metal)        # Long .338 suppressor


# ==============================================================================
# UNIT 1: SM_WW3_Inf_Rifle_HD (~1.82m standing combat-ready aim stance)
# ==============================================================================
def build_inf_rifle_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Modern Tactical Rifleman (~1.82m standing combat-ready aim stance, -Y Blender fwd)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.64, 0.48, 0.39, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Inf_Uniform",    (0.26, 0.29, 0.21, 1.0), 0.02, 0.80, 0.28),
        ("Mat_TacGear",        (0.22, 0.20, 0.15, 1.0), 0.06, 0.68, 0.36),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.13, 1.0), 0.88, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    anc = _build_soldier_anatomy(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=183.0,
        pelvis_z_cm=89.5,
        torso_lean_deg=7.0,
        torso_yaw_deg=-12.0,
        l_foot=(11.0, 12.5, 12.0),
        r_foot=(-9.0, -13.5, -18.0),
        l_knee_xy=(15.5, 12.5, 49.0),
        r_knee_xy=(3.5, -13.5, 48.0),
        l_arm=((18.0, 14.0, 121.5), (35.5, -4.5, 130.0), "grip"),
        r_arm=((3.5, -24.5, 121.5), (14.5, -11.5, 128.0), "trigger"),
    )
    sc = anc["sc"]

    # Crye MOLLE Plate Carrier + 3 Mag Pouches + Radio + CamelBak Hydration Pack
    xf_t = _add_plate_carrier(
        m, sc, pelvis_z=89.5, torso_lean_deg=7.0, torso_yaw_deg=-12.0,
        mat_gear=MAT_GEAR, mat_metal=MAT_METAL, mat_uniform=MAT_UNI,
        num_mag_pouches=3, with_radio=True,
    )
    # CamelBak hydration pack mounted on upper back + fill cap + drink hose over right shoulder
    cb_v = xf_t @ m.Vector((-17.5, 0.0, 35.0 * sc))
    m.add_box(cb_v.x, cb_v.y, cb_v.z, 9.5, 20.5, 31.0 * sc, MAT_GEAR, ry=7.0, rz=-12.0)
    cap_v = xf_t @ m.Vector((-22.4, 0.0, 38.0 * sc))
    m.add_cyl(cap_v.x, cap_v.y, cap_v.z, 2.8, 2.8, 2.2, 12, MAT_METAL, ry=97.0, rz=-12.0)
    hose_p0 = xf_t @ m.Vector((-17.0, -8.0, 49.0 * sc))
    hose_p1 = xf_t @ m.Vector((2.0, -12.0, 54.0 * sc))
    hose_p2 = xf_t @ m.Vector((14.5, -11.0, 42.0 * sc))
    m.add_strut((hose_p0.x, hose_p0.y, hose_p0.z), (hose_p1.x, hose_p1.y, hose_p1.z), 0.75, 0.75, 8, MAT_METAL)
    m.add_strut((hose_p1.x, hose_p1.y, hose_p1.z), (hose_p2.x, hose_p2.y, hose_p2.z), 0.75, 0.75, 8, MAT_METAL)

    # Ops-Core FAST Helmet + Peltor ComTac + Flipped-Up NVG Mount + Ballistic Goggles
    _add_fast_helmet(
        m, anc["hx"], anc["hy"], anc["head_top_z"],
        mat_helmet=MAT_UNI, mat_gear=MAT_GEAR, mat_metal=MAT_METAL,
        has_comtac=True, nvg_mode="flipped_up", has_goggles=True,
    )

    # Aimed M4A1 Carbine forward (+X pre-rotation)
    _add_weapon_m4a1_hd(
        m, cx=20.0, cy=-9.0, cz=137.0,
        rx=0.0, ry=2.0, rz=4.0,
        mat_metal=MAT_METAL, mat_gear=MAT_GEAR,
        suppressed=False, has_peq=True, has_foregrip=True,
    )

    return m.finalize(bpy, "SM_WW3_Inf_Rifle_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# UNIT 2: SM_WW3_Inf_ATGM_HD (~1.82m braced firing stance)
# ==============================================================================
def build_inf_atgm_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Heavy Anti-Tank Guided Missile Operator (~1.82m braced firing stance, -Y Blender fwd)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.61, 0.46, 0.37, 1.0), 0.00, 0.57, 0.33),
        ("Mat_Inf_Uniform",    (0.24, 0.27, 0.20, 1.0), 0.02, 0.80, 0.28),
        ("Mat_TacGear",        (0.20, 0.19, 0.14, 1.0), 0.06, 0.68, 0.36),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.13, 1.0), 0.88, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    anc = _build_soldier_anatomy(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=183.0,
        pelvis_z_cm=91.5,
        torso_lean_deg=4.0,
        torso_yaw_deg=-10.0,
        l_foot=(11.0, 15.0, 14.0),
        r_foot=(-11.0, -15.5, -22.0),
        l_knee_xy=(15.0, 15.0, 50.0),
        r_knee_xy=(-1.0, -15.5, 49.0),
        l_arm=((18.0, 12.0, 135.0), (31.0, 0.5, 147.0), "grip"),
        r_arm=((10.0, -25.0, 134.0), (26.0, -11.5, 146.0), "grip"),
        shoulder_scale=1.05,
    )
    sc = anc["sc"]

    # Heavy Ballistic Vest + Shoulder Ammo Sling + Spare Missile Canister Strapped Diagonally on Back
    xf_t = _add_plate_carrier(
        m, sc, pelvis_z=91.5, torso_lean_deg=4.0, torso_yaw_deg=-10.0,
        mat_gear=MAT_GEAR, mat_metal=MAT_METAL, mat_uniform=MAT_UNI,
        num_mag_pouches=2, with_radio=True,
    )
    # Heavy shoulder sling strap across chest
    s_top = xf_t @ m.Vector((11.0, 13.0, 52.0 * sc))
    s_bot = xf_t @ m.Vector((14.0, -13.0, 16.0 * sc))
    m.add_strut((s_top.x, s_top.y, s_top.z), (s_bot.x, s_bot.y, s_bot.z), 2.1, 2.1, 8, MAT_GEAR)

    # Spare ATGM Missile Canister strapped diagonally on back (top-left -> bottom-right, clear of tube!)
    can_p0 = xf_t @ m.Vector((-19.5, 14.5, 58.0 * sc))
    can_p1 = xf_t @ m.Vector((-18.5, -14.5, 2.0 * sc))
    m.add_strut((can_p0.x, can_p0.y, can_p0.z), (can_p1.x, can_p1.y, can_p1.z), 6.2, 6.2, 14, MAT_UNI)
    # Molded end-caps & retaining collars on spare canister
    can_dir = (can_p0 - can_p1).normalized()
    cap_top = can_p0 + can_dir * 4.0
    cap_bot = can_p1 - can_dir * 4.0
    m.add_strut((can_p0.x, can_p0.y, can_p0.z), (cap_top.x, cap_top.y, cap_top.z), 7.4, 7.2, 10, MAT_GEAR)
    m.add_strut((can_p1.x, can_p1.y, can_p1.z), (cap_bot.x, cap_bot.y, cap_bot.z), 7.4, 7.2, 10, MAT_GEAR)

    # Tactical Helmet + ComTac Earpro (clean crown -> ~1.82m)
    _add_fast_helmet(
        m, anc["hx"], anc["hy"], anc["head_top_z"],
        mat_helmet=MAT_UNI, mat_gear=MAT_GEAR, mat_metal=MAT_METAL,
        has_comtac=True, nvg_mode="none", has_goggles=False,
    )

    # Shoulder-Mounted FGM-148 Javelin ATGM Launch Tube + Foam End-Caps + CLU Thermal Optic
    _add_weapon_javelin_atgm(
        m, cx=12.0, cy=-16.0, cz=154.5,
        rx=0.0, ry=-3.5, rz=2.0,
        mat_metal=MAT_METAL, mat_gear=MAT_GEAR, mat_uni=MAT_UNI,
    )

    return m.finalize(bpy, "SM_WW3_Inf_ATGM_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# UNIT 3: SM_WW3_Inf_Sniper_HD (~1.46m low tactical kneeling firing stance)
# ==============================================================================
def build_inf_sniper_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Elite Recon Marksman / Sniper (~1.46m low kneeling firing stance, -Y Blender fwd)."""
    MAT_SKIN, MAT_SNIPER, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.63, 0.48, 0.38, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Inf_Sniper",     (0.22, 0.27, 0.17, 1.0), 0.02, 0.86, 0.24),
        ("Mat_TacGear",        (0.20, 0.18, 0.13, 1.0), 0.06, 0.72, 0.34),
        ("Mat_Metal_Gunmetal", (0.09, 0.10, 0.12, 1.0), 0.88, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Low tactical kneeling stance: right knee grounded at z_min=0.0, pelvis=55cm, crown=~146cm!
    anc = _build_soldier_anatomy(
        m, MAT_SKIN, MAT_SNIPER, MAT_GEAR, MAT_METAL,
        height_cm=182.0,
        pelvis_z_cm=55.0,
        torso_lean_deg=15.0,
        torso_yaw_deg=-12.0,
        l_foot=(24.0, 13.0, 8.0),
        r_foot=None,
        l_knee_xy=(26.0, 13.0, 47.0),
        r_knee_xy=(6.0, -14.0, 7.0),
        l_arm=((26.0, 11.0, 91.0), (45.0, -6.0, 110.0), "grip"),
        r_arm=((12.0, -23.0, 97.0), (23.0, -10.0, 106.0), "trigger"),
        kneeling_right=True,
        has_balaclava=True,
    )
    sc = anc["sc"]

    # Chest Rig with Rangefinder & Ballistic Pouches
    xf_t = _add_plate_carrier(
        m, sc, pelvis_z=55.0, torso_lean_deg=15.0, torso_yaw_deg=-12.0,
        mat_gear=MAT_GEAR, mat_metal=MAT_METAL, mat_uniform=MAT_SNIPER,
        num_mag_pouches=2, with_radio=True, with_rangefinder=True,
    )

    # Sculpted Shoulder-Draped Ghillie Camouflage Cloak & Hood (framing sculpted face + balaclava)
    hx, hy, htz = anc["hx"], anc["hy"], anc["head_top_z"]
    hz = htz - 7.0
    # Draped sniper hood shell over cranium (open in front around face!)
    hood_rings = []
    for dx, dz_r, rx_b, ry_s in (
        (-1.0, -3.5, 13.2, 11.2),
        (-0.8,  1.0, 13.4, 11.4),
        (-0.6,  5.5, 12.6, 10.6),
        (-0.8,  9.2,  9.8,  8.6),
        (-1.0, 11.2,  4.4,  4.2),
    ):
        ring = []
        for si in range(18):
            ang = (2.0 * math.pi * si) / 18.0
            ca, sa = math.cos(ang), math.sin(ang)
            rx_u = 10.8 if ca >= 0.0 else rx_b
            # Pull front hood edge slightly forward to frame face
            if ca > 0.72 and dz_r < 4.5:
                rx_u = 7.4
            ring.append((hx + dx + ca * rx_u, hy + sa * ry_s, hz + dz_r))
        hood_rings.append(ring)
    m.add_loft_pts(hood_rings, MAT_SNIPER, cap_start=True, cap_end=True, smooth=True)

    # Draped ghillie shoulder mantle & back cloak cape
    cape_p_l = xf_t @ m.Vector((-3.0,  24.0, 52.0 * sc))
    cape_p_r = xf_t @ m.Vector((-3.0, -24.0, 52.0 * sc))
    cape_b_m = xf_t @ m.Vector((-16.5,  0.0, 48.0 * sc))
    m.add_limb_chain([
        ((cape_p_l.x, cape_p_l.y, cape_p_l.z), 7.8, 4.2),
        ((cape_b_m.x, cape_b_m.y, cape_b_m.z), 9.6, 5.2),
        ((cape_p_r.x, cape_p_r.y, cape_p_r.z), 7.8, 4.2),
    ], 12, MAT_SNIPER, smooth=True)
    # Sculpted curved ghillie back cape panels draping cleanly from shoulders to hips
    cape_rings = []
    for dz_c, x_off, half_w in ((52.0 * sc, -13.5, 19.0), (34.0 * sc, -16.5, 22.5), (14.0 * sc, -19.5, 25.0)):
        ring = []
        for si in range(12):
            ang = (2.0 * math.pi * si) / 12.0
            v_w = xf_t @ m.Vector((x_off + math.cos(ang) * 3.2, math.sin(ang) * half_w, dz_c))
            ring.append((v_w.x, v_w.y, v_w.z))
        cape_rings.append(ring)
    m.add_loft_pts(cape_rings, MAT_SNIPER, cap_start=True, cap_end=True, smooth=True)

    # 3D Sculpted Burlap / Foliage Ghillie Tufts across hood, shoulders & back
    tuft_coords = [
        (hx - 4.0, hy + 8.5, hz + 6.5), (hx - 4.0, hy - 8.5, hz + 6.5),
        (hx - 9.5, hy + 4.5, hz + 4.0), (hx - 9.5, hy - 4.5, hz + 4.0),
        (hx - 2.0, hy, hz + 10.6), (hx + 3.5, hy + 6.8, hz + 7.2), (hx + 3.5, hy - 6.8, hz + 7.2),
    ]
    for ti, (tx, ty, tz) in enumerate(tuft_coords):
        m.add_sphere(tx, ty, tz, 3.2, 8, 6, MAT_GEAR if ti % 2 == 1 else MAT_SNIPER, sx=1.25, sy=1.1, sz=0.75)
    for sy_t in (-1.0, 1.0):
        for idx_t, (dx_t, dz_t) in enumerate(((-2.0, 57.0), (-8.0, 52.0), (-14.0, 44.0), (-15.0, 32.0), (-17.0, 20.0))):
            tv = xf_t @ m.Vector((dx_t, sy_t * 17.5, dz_t * sc))
            m.add_sphere(tv.x, tv.y, tv.z, 4.2, 8, 6, MAT_GEAR if idx_t % 2 == 0 else MAT_SNIPER, sx=1.35, sy=1.15, sz=0.85)
    # Ghillie shoulder & upper-arm foliage strips
    for sy_a, arm_sh in ((+1.0, anc["sh_l"]), (-1.0, anc["sh_r"])):
        for off_x, off_z in ((-3.5, 4.5), (2.0, 5.2), (5.5, 2.5)):
            m.add_sphere(arm_sh[0] + off_x, arm_sh[1] + sy_a * 2.5, arm_sh[2] + off_z, 3.4, 8, 6, MAT_SNIPER, sx=1.2, sy=1.0, sz=0.7)

    # Extra-long suppressed .338 Lapua / Barrett anti-materiel sniper rifle
    _add_weapon_sniper_338(
        m, cx=28.0, cy=-8.5, cz=113.0,
        rx=0.0, ry=1.5, rz=4.0,
        mat_metal=MAT_METAL, mat_gear=MAT_GEAR,
    )
    # Ghillie burlap wrap around sniper handguard/scope
    m.add_cyl_x(46.0, 68.0, -7.2, 113.8, 3.6, 3.4, 10, MAT_SNIPER)

    return m.finalize(bpy, "SM_WW3_Inf_Sniper_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# UNIT 4: SM_WW3_Inf_SpecOps_HD (~1.83m aggressive CQB breaching stance)
# ==============================================================================
def build_inf_specops_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Tier-1 Special Operations Breacher / Commando (~1.83m CQB breaching stance, -Y Blender fwd)."""
    MAT_SKIN, MAT_SPEC, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.62, 0.47, 0.37, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Inf_SpecOps",    (0.11, 0.12, 0.15, 1.0), 0.04, 0.72, 0.34),
        ("Mat_TacGear",        (0.08, 0.09, 0.11, 1.0), 0.10, 0.62, 0.40),
        ("Mat_Metal_Gunmetal", (0.12, 0.13, 0.16, 1.0), 0.90, 0.30, 0.68),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    anc = _build_soldier_anatomy(
        m, MAT_SKIN, MAT_SPEC, MAT_GEAR, MAT_METAL,
        height_cm=185.0,
        pelvis_z_cm=92.0,
        torso_lean_deg=10.5,
        torso_yaw_deg=-14.0,
        l_foot=(14.0, 13.0, 10.0),
        r_foot=(-11.0, -14.0, -16.0),
        l_knee_xy=(19.0, 13.0, 50.0),
        r_knee_xy=(2.0, -14.0, 49.0),
        l_arm=((21.0, 12.0, 123.5), (38.0, -4.5, 132.5), "grip"),
        r_arm=((6.0, -24.0, 124.5), (17.0, -11.5, 130.5), "trigger"),
        has_respirator=True,
        shoulder_scale=1.04,
    )
    sc = anc["sc"]

    # Heavy Assault Plate Carrier + 3 Mag Pouches + M84 Flashbangs + Breaching Pack with Breaching Tool
    xf_t = _add_plate_carrier(
        m, sc, pelvis_z=92.0, torso_lean_deg=10.5, torso_yaw_deg=-14.0,
        mat_gear=MAT_GEAR, mat_metal=MAT_METAL, mat_uniform=MAT_SPEC,
        num_mag_pouches=3, with_radio=True, with_flashbangs=True,
    )
    # CQB Breaching Backpack + Strapped Halligan Pry-Bar / Bolt Cutter Tool on Back
    bp_v = xf_t @ m.Vector((-18.5, 0.0, 32.0 * sc))
    m.add_box(bp_v.x, bp_v.y, bp_v.z, 12.0, 24.0, 34.0 * sc, MAT_GEAR, ry=10.5, rz=-14.0)
    bar_p0 = xf_t @ m.Vector((-25.5, -8.5, 6.0 * sc))
    bar_p1 = xf_t @ m.Vector((-24.5,  8.5, 58.0 * sc))
    m.add_strut((bar_p0.x, bar_p0.y, bar_p0.z), (bar_p1.x, bar_p1.y, bar_p1.z), 1.6, 1.6, 8, MAT_METAL)
    m.add_box(bar_p1.x, bar_p1.y, bar_p1.z, 4.5, 9.5, 3.2, MAT_METAL, ry=10.5, rz=-14.0)  # Halligan pry fork head
    m.add_box(bar_p0.x, bar_p0.y, bar_p0.z, 5.2, 3.4, 7.2, MAT_METAL, ry=10.5, rz=-14.0)  # Adze wedge

    # FAST Helmet + ComTac + Lowered Quad-Tube GPNVG-18 Panoramic NVG + Counterweight & Strobe
    _add_fast_helmet(
        m, anc["hx"], anc["hy"], anc["head_top_z"],
        mat_helmet=MAT_SPEC, mat_gear=MAT_GEAR, mat_metal=MAT_METAL,
        has_comtac=True, nvg_mode="quad_down", has_goggles=False, has_counterweight=True,
    )

    # Suppressed Compact HK416 Tactical Carbine with Laser PEQ-15 & Holographic Sight
    _add_weapon_m4a1_hd(
        m, cx=22.5, cy=-9.0, cz=139.5,
        rx=0.0, ry=2.0, rz=4.0,
        mat_metal=MAT_METAL, mat_gear=MAT_GEAR,
        suppressed=True, has_peq=True, has_foregrip=True,
    )

    return m.finalize(bpy, "SM_WW3_Inf_SpecOps_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


# ==============================================================================
# UNIT 5: SM_WW3_Inf_Medic_HD (~1.81m agile crouching-alert support stance)
# ==============================================================================
def build_inf_medic_hd(bpy, bmesh, Euler, Matrix, Vector):
    """Combat Field Medic / Combat Engineer (~1.81m agile crouching-alert stance, -Y Blender fwd)."""
    MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL = 0, 1, 2, 3
    mats = _create_materials(bpy, [
        ("Mat_HumanSkin",      (0.63, 0.48, 0.39, 1.0), 0.00, 0.56, 0.34),
        ("Mat_Inf_Uniform",    (0.25, 0.28, 0.21, 1.0), 0.02, 0.80, 0.28),
        ("Mat_TacGear",        (0.21, 0.20, 0.16, 1.0), 0.06, 0.68, 0.36),
        ("Mat_Metal_Gunmetal", (0.10, 0.11, 0.13, 1.0), 0.88, 0.34, 0.64),
    ])
    m = HDModeler(bmesh, Euler, Matrix, Vector)

    # Agile crouching-alert support stance: flexed knees, forward-ready torso, height ~1.81m
    anc = _build_soldier_anatomy(
        m, MAT_SKIN, MAT_UNI, MAT_GEAR, MAT_METAL,
        height_cm=185.0,
        pelvis_z_cm=90.5,
        torso_lean_deg=9.0,
        torso_yaw_deg=-10.0,
        l_foot=(12.0, 13.0, 12.0),
        r_foot=(-10.0, -13.0, -15.0),
        l_knee_xy=(17.5, 13.0, 49.0),
        r_knee_xy=(2.5, -13.0, 48.0),
        l_arm=((18.0, 15.0, 117.0), (31.5, 6.5, 111.0), "grip"),
        r_arm=((4.0, -22.5, 119.0), (16.5, -8.5, 118.0), "trigger"),
    )
    sc = anc["sc"]

    # Tactical Plate Carrier + Prominent Chest Trauma IFAK Pouch
    xf_t = _add_plate_carrier(
        m, sc, pelvis_z=90.5, torso_lean_deg=9.0, torso_yaw_deg=-10.0,
        mat_gear=MAT_GEAR, mat_metal=MAT_METAL, mat_uniform=MAT_UNI,
        num_mag_pouches=2, with_radio=True, with_ifak=True,
    )

    # Distinctive Heavy Square Medical Trauma Backpack + Embossed Cross Emblem Plate + Tourniquet/Splint Tubes
    mp_v = xf_t @ m.Vector((-21.5, 0.0, 32.0 * sc))
    m.add_box(mp_v.x, mp_v.y, mp_v.z, 17.5, 29.0, 38.0 * sc, MAT_GEAR, ry=9.0, rz=-10.0)
    # Top lid flap + buckle straps
    lid_v = xf_t @ m.Vector((-21.5, 0.0, 50.0 * sc))
    m.add_box(lid_v.x, lid_v.y, lid_v.z, 18.2, 29.8, 4.5, MAT_UNI, ry=9.0, rz=-10.0)
    # Embossed Cross Emblem Plate on rear face of trauma backpack!
    plate_v = xf_t @ m.Vector((-30.6, 0.0, 32.0 * sc))
    m.add_box(plate_v.x, plate_v.y, plate_v.z, 1.4, 15.0, 15.0, MAT_UNI, ry=9.0, rz=-10.0)
    cross_v = xf_t @ m.Vector((-31.6, 0.0, 32.0 * sc))
    m.add_box(cross_v.x, cross_v.y, cross_v.z, 1.6, 11.2, 3.6, MAT_METAL, ry=9.0, rz=-10.0)
    m.add_box(cross_v.x, cross_v.y, cross_v.z, 1.6, 3.6, 11.2, MAT_METAL, ry=9.0, rz=-10.0)
    # External Rolled Splint & CAT Tourniquet Tubes strapped to sides & bottom of trauma pack!
    for sy in (-1.0, 1.0):
        t_top = xf_t @ m.Vector((-21.5, sy * 16.8, 48.0 * sc))
        t_bot = xf_t @ m.Vector((-21.5, sy * 16.8, 16.0 * sc))
        m.add_strut((t_top.x, t_top.y, t_top.z), (t_bot.x, t_bot.y, t_bot.z), 3.0, 3.0, 12, MAT_UNI)
        c_top = xf_t @ m.Vector((-21.5, sy * 16.8, 40.0 * sc))
        c_bot = xf_t @ m.Vector((-21.5, sy * 16.8, 24.0 * sc))
        m.add_strut((c_top.x, c_top.y, c_top.z), (c_bot.x, c_bot.y, c_bot.z), 3.25, 3.25, 12, MAT_METAL)
    sp_l = xf_t @ m.Vector((-21.5,  13.0, 11.0 * sc))
    sp_r = xf_t @ m.Vector((-21.5, -13.0, 11.0 * sc))
    m.add_strut((sp_l.x, sp_l.y, sp_l.z), (sp_r.x, sp_r.y, sp_r.z), 3.6, 3.6, 12, MAT_UNI)

    # Helmet with LED Headlamp + Ballistic Goggles + ComTac Earpro
    _add_fast_helmet(
        m, anc["hx"], anc["hy"], anc["head_top_z"],
        mat_helmet=MAT_UNI, mat_gear=MAT_GEAR, mat_metal=MAT_METAL,
        has_comtac=True, nvg_mode="none", has_goggles=True, has_headlamp=True,
    )

    # Compact Carbine held cleanly at Low-Ready across front torso
    _add_weapon_m4a1_hd(
        m, cx=21.5, cy=-3.0, cz=118.5,
        rx=8.0, ry=26.0, rz=28.0,
        mat_metal=MAT_METAL, mat_gear=MAT_GEAR,
        suppressed=False, has_peq=False, has_foregrip=True,
    )

    return m.finalize(bpy, "SM_WW3_Inf_Medic_HD", mats, rotate_z_deg=-90.0, weld_dist=0.02)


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


def _fresh_reimport_verify(
    bpy, out_path: Path, expected_mats: Sequence[str],
    expected_z_min: float = 0.0, min_tris: int = 4001,
) -> Dict[str, object]:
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
        world_pts = [mw @ v.co for v in me.vertices]
        for wp in world_pts:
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
        len(all_slot_names) != len(expected_mats)
        or missing_mats
        or empty_slots
        or not uv_ok
        or abs(z_min - expected_z_min) > 0.001
        or total_tris < min_tris
        or size_bytes <= 4096
    ):
        raise RuntimeError(
            f"Re-import validation failed for {out_path.name}: "
            f"slots={all_slot_names}, missing={missing_mats}, empty={empty_slots}, "
            f"z_min={z_min} (exp {expected_z_min}), tris={total_tris}, "
            f"uv_bounds={uv_bounds}, bytes={size_bytes}"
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

    specs: List[Tuple[str, Callable, List[str], float, str]] = [
        (
            "SM_WW3_Inf_Rifle_HD",
            lambda: build_inf_rifle_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Inf_Uniform", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Inf_ATGM_HD",
            lambda: build_inf_atgm_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Inf_Uniform", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Inf_Sniper_HD",
            lambda: build_inf_sniper_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Inf_Sniper", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Inf_SpecOps_HD",
            lambda: build_inf_specops_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Inf_SpecOps", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
        (
            "SM_WW3_Inf_Medic_HD",
            lambda: build_inf_medic_hd(bpy, bmesh, Euler, Matrix, Vector),
            ["Mat_HumanSkin", "Mat_Inf_Uniform", "Mat_TacGear", "Mat_Metal_Gunmetal"],
            0.0,
            "-Y_blender/+Z_gltf/+Y_ue (bAlignYaw90=true -> +X_ue)",
        ),
    ]

    results: List[Dict[str, object]] = []
    for stem, fn, expected_mats, exp_z_min, fwd_axis in specs:
        _clear_scene(bpy)
        obj = fn()
        out_path = out_dir / f"{stem}.glb"
        _export_glb(bpy, obj, out_path)
        info = _fresh_reimport_verify(
            bpy, out_path, expected_mats,
            expected_z_min=exp_z_min, min_tris=4001,
        )
        info["forward_axis"] = fwd_axis
        results.append(info)
        print(
            f"  [OK] {stem}.glb | {info['bytes']:,d} B | {info['verts']:,d}v / {info['tris']:,d} tris | "
            f"dims={info['dims_m']}m | z_min={info['z_min_m']}m | uvs={info['uv_bounds']} | mats={info['materials']}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(results) == 5 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(results),
        "elapsed_sec": elapsed,
        "assets": results,
    }
    report_path = out_dir / "cycle10_units_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle10Units] Built & re-import verified {len(results)}/5 HD GLBs in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    build_all(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
