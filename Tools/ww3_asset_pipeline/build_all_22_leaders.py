#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 5 All 22 Real-World Faction Leaders 3D Builder (Blender 5.3.1)
====================================================================================
Builds and exports 22 authentic, AAA-realistic PBR `.glb` character models into:
  C:\\WW3_Build\\_Staging\\Wave5Assets\\leaders_glb\\SM_WW3_Leader_<NAT>.glb

Writes JSON manifest to:
  C:\\WW3_Build\\_Staging\\Wave5Assets\\wave5_leaders_manifest.json

Renders 4 multi-leader EEVEE studio contact-sheet preview PNGs into:
  C:\\Users\\abdul\\.gemini\\antigravity\\brain\\817a8dad-bbf9-4201-8509-bf594b0b71c8\\scratch\\wave5_previews\\

Coordinate system:
  +X facing forward, +Z up, feet cleanly on Z=0, height ~1.82m (built in cm, scaled 0.01 -> m).
  Target vertex budget: 2,800 - 4,200 vertices per leader.

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python C:\\WW3_Build\\Tools\\ww3_asset_pipeline\\build_all_22_leaders.py
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


DEFAULT_GLB_DIR = Path(r"C:\WW3_Build\_Staging\Wave5Assets\leaders_glb")
DEFAULT_PREVIEW_DIR = Path(
    r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\wave5_previews"
)
DEFAULT_MANIFEST_PATH = Path(r"C:\WW3_Build\_Staging\Wave5Assets\wave5_leaders_manifest.json")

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
    parser = argparse.ArgumentParser(description="Build all 22 real-world WW3 faction leader GLBs and contact sheets.")
    parser.add_argument("--glb-dir", default=str(DEFAULT_GLB_DIR), help="Output directory for leader GLBs.")
    parser.add_argument("--preview-dir", default=str(DEFAULT_PREVIEW_DIR), help="Output directory for preview sheets.")
    parser.add_argument("--manifest", default=str(DEFAULT_MANIFEST_PATH), help="Output JSON manifest path.")
    parser.add_argument("--skip-renders", action="store_true", help="Skip studio contact-sheet PNG renders.")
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


# ==============================================================================
# Leader Specification Data Model
# ==============================================================================
@dataclass
class LeaderSpec:
    code: str
    leader_name: str
    faction_title: str
    build_type: str               # "lean", "standard", "broad", "stocky"
    body_style: str               # "robe_aba", "robe_thobe", "suit", "open_shirt", "tactical_rig", "dress_tunic"
    pose: str                     # specific command stance
    headgear: str                 # bespoke headgear style
    shoulder_drape: str = "none"  # "none", "keffiyeh_bw", "yemeni_shawl"
    beard_style: str = "none"     # "none", "mustache", "trimmed_beard", "full_beard", "gulf_beard"
    hair_style: str = "covered"   # "covered", "short_dark", "short_grey", "cropped_silver", "trapezoid_kp"
    glasses: str = "none"         # "none", "wire_round", "rect_frame", "horn_rimmed"
    collar_style: str = "stand_collar_tabs"  # "clerical", "mandarin_mao", "open_shirt", "lapel_tie", "stand_collar_tabs", "tactical_collar"
    stars_count: int = 0          # 0, 1 (large Army Gen), 3, 4, 5, 99 (crossed batons PK)
    ribbons_rows: int = 0         # 0..4
    chest_emblem: str = "none"    # "none", "wings", "trident", "crest", "swords", "falcon", "eagle"
    cuff_rings: int = 0           # 0..4
    lanyard: bool = False
    belt_style: str = "none"      # "none", "dress_buckle", "combat_holster", "jambiya", "tactical_belt"
    hand_prop: str = "none"       # "none", "binoculars", "swagger_stick", "field_tablet", "radio_handset", "marshal_baton"
    skin_rgb: Tuple[float, float, float] = (0.50, 0.35, 0.26)
    primary_rgb: Tuple[float, float, float] = (0.14, 0.16, 0.13)
    secondary_rgb: Tuple[float, float, float] = (0.12, 0.14, 0.11)
    shirt_rgb: Tuple[float, float, float] = (0.72, 0.74, 0.76)
    trim_rgb: Tuple[float, float, float] = (0.68, 0.10, 0.10)
    metal_rgb: Tuple[float, float, float] = (0.85, 0.68, 0.22)
    hair_rgb: Tuple[float, float, float] = (0.06, 0.05, 0.05)
    leather_rgb: Tuple[float, float, float] = (0.05, 0.05, 0.05)
    headgear_rgb: Tuple[float, float, float] = (0.14, 0.16, 0.13)
    headgear_band_rgb: Tuple[float, float, float] = (0.05, 0.05, 0.05)
    pattern_rgb: Tuple[float, float, float] = (0.86, 0.85, 0.82)


MAT_SKIN = 0
MAT_PRIMARY = 1
MAT_SECONDARY = 2
MAT_SHIRT = 3
MAT_TRIM = 4
MAT_METAL = 5
MAT_HAIR = 6
MAT_LEATHER = 7
MAT_HEADGEAR = 8
MAT_PATTERN = 9
MAT_OPTIC = 10
MAT_ACCENT = 11
MAT_SCLERA = 12
MAT_LIP = 13


def build_leader_materials(bpy, s: LeaderSpec) -> Tuple[List, List[Dict[str, object]]]:
    lip_rgb = (s.skin_rgb[0] * 0.76, s.skin_rgb[1] * 0.64, s.skin_rgb[2] * 0.64)
    defs: Sequence[MatDef] = [
        ("Mat_Skin",        (*s.skin_rgb, 1.0),          0.0,  0.62, 0.34, (0, 0, 0), 0.0),
        ("Mat_Primary",     (*s.primary_rgb, 1.0),       0.0,  0.82, 0.22, (0, 0, 0), 0.0),
        ("Mat_Secondary",   (*s.secondary_rgb, 1.0),     0.0,  0.84, 0.20, (0, 0, 0), 0.0),
        ("Mat_Shirt",       (*s.shirt_rgb, 1.0),         0.0,  0.78, 0.24, (0, 0, 0), 0.0),
        ("Mat_Trim",        (*s.trim_rgb, 1.0),          0.02, 0.72, 0.28, (0, 0, 0), 0.0),
        ("Mat_Metal",       (*s.metal_rgb, 1.0),         0.88, 0.25, 0.75, (0, 0, 0), 0.0),
        ("Mat_Hair",        (*s.hair_rgb, 1.0),          0.0,  0.86, 0.18, (0, 0, 0), 0.0),
        ("Mat_Leather",     (*s.leather_rgb, 1.0),       0.04, 0.30, 0.55, (0, 0, 0), 0.0),
        ("Mat_Headgear",    (*s.headgear_rgb, 1.0),      0.0,  0.80, 0.22, (0, 0, 0), 0.0),
        ("Mat_Pattern",     (*s.pattern_rgb, 1.0),       0.0,  0.84, 0.20, (0, 0, 0), 0.0),
        ("Mat_Optic",       (0.05, 0.04, 0.03, 1.0),     0.06, 0.08, 0.92, (0, 0, 0), 0.0),
        ("Mat_Accent",      (*s.headgear_band_rgb, 1.0), 0.02, 0.72, 0.28, (0, 0, 0), 0.0),
        ("Mat_Sclera",      (0.74, 0.72, 0.70, 1.0),     0.0,  0.18, 0.70, (0, 0, 0), 0.0),
        ("Mat_Lip",         (*lip_rgb, 1.0),             0.0,  0.54, 0.38, (0, 0, 0), 0.0),
    ]
    return _create_materials(bpy, defs)


# ==============================================================================
# Sculpted Human & Apparel Procedural Modeler (Centimeter-space -> Meters)
# ==============================================================================
class LeaderModeler:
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

    def add_cyl(
        self, cx: float, cy: float, cz: float, r1: float, r2: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        smooth: bool = True, cap_ends: bool = True, sx: float = 1.0, sy: float = 1.0,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=cap_ends, cap_tris=False, segments=max(6, segs),
            radius1=max(0.05, r1), radius2=max(0.05, r2), depth=max(0.1, length),
        )
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, 1.0, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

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
        sx: float = 1.0, sy: float = 1.0,
    ) -> None:
        v0, v1 = self.Vector(p0), self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1e-4:
            return
        mid = 0.5 * (v0 + v1)
        rot = diff.normalized().to_track_quat("Z", "Y").to_matrix().to_4x4()
        xform = self.Matrix.Translation(mid) @ rot @ self.Matrix.Diagonal((sx, sy, 1.0, 1.0))
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag_verts(res["verts"], mat_idx, xform, smooth)

    def add_torus(
        self, cx: float, cy: float, cz: float, major_r: float, minor_r: float,
        maj_segs: int, min_segs: int, mat_idx: int,
        rx: float = 0.0, ry: float = 0.0, rz: float = 0.0,
        sx: float = 1.0, sy: float = 1.0, sz: float = 1.0, smooth: bool = True,
    ) -> None:
        xform = self._xform(cx, cy, cz, rx, ry, rz) @ self.Matrix.Diagonal((sx, sy, sz, 1.0))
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
                    f.smooth = smooth
                except ValueError:
                    pass

    def add_loft_z(
        self,
        stations: Sequence[Tuple[float, float, float, float, int]],
        segs: int,
        cap_bottom: bool = True,
        cap_top: bool = True,
        smooth: bool = True,
        fold_amp: float = 0.0,
        fold_freq: int = 8,
        chest_flatten: float = 0.0,
        cy: float = 0.0,
    ) -> None:
        rings: List[List] = []
        for idx, (z, rx, ry, cx, _m) in enumerate(stations):
            ring = []
            u_z = idx / max(1, len(stations) - 1)
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                ca, sa = math.cos(ang), math.sin(ang)
                sq = 1.0 + chest_flatten * (0.14 * math.cos(4.0 * ang))
                fold = 1.0 + fold_amp * (0.25 + 0.75 * (1.0 - u_z)) * math.sin(fold_freq * ang + idx * 0.35)
                x = cx + max(0.2, rx * sq * fold) * ca
                y = cy + max(0.2, ry * sq * fold) * sa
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

        if cap_bottom and rings:
            try:
                f = self.bm.faces.new(tuple(reversed(rings[0])))
                f.material_index = stations[0][4]
                f.smooth = False
            except ValueError:
                pass
        if cap_top and rings:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = stations[-1][4]
                f.smooth = False
            except ValueError:
                pass

    def add_open_cloak_z(
        self,
        stations: Sequence[Tuple[float, float, float, float, float]],
        arc_segs: int,
        mat_idx: int,
        thickness: float = 1.6,
        fold_amp: float = 0.055,
        smooth: bool = True,
    ) -> None:
        outer_rings: List[List] = []
        inner_rings: List[List] = []
        for idx, (z, rx, ry, cx, open_deg) in enumerate(stations):
            a0 = math.radians(open_deg)
            a1 = 2.0 * math.pi - math.radians(open_deg)
            o_ring = []
            i_ring = []
            for s in range(arc_segs + 1):
                u = s / arc_segs
                ang = a0 + (a1 - a0) * u
                ca, sa = math.cos(ang), math.sin(ang)
                fold = 1.0 + fold_amp * math.sin(13.0 * u * math.pi + idx * 0.25)
                ox = cx + rx * fold * ca
                oy = ry * fold * sa
                ix = cx + max(1.0, (rx - thickness)) * fold * ca
                iy = max(1.0, (ry - thickness)) * fold * sa
                o_ring.append(self.bm.verts.new((ox, oy, z)))
                i_ring.append(self.bm.verts.new((ix, iy, z)))
            outer_rings.append(o_ring)
            inner_rings.append(i_ring)

        n_st = len(stations)
        for i in range(n_st - 1):
            for s in range(arc_segs):
                try:
                    f = self.bm.faces.new((outer_rings[i][s], outer_rings[i][s + 1], outer_rings[i + 1][s + 1], outer_rings[i + 1][s]))
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass
                try:
                    f = self.bm.faces.new((inner_rings[i][s + 1], inner_rings[i][s], inner_rings[i + 1][s], inner_rings[i + 1][s + 1]))
                    f.material_index = mat_idx
                    f.smooth = smooth
                except ValueError:
                    pass
        for i in range(n_st - 1):
            for s in (0, arc_segs):
                try:
                    verts = (
                        (inner_rings[i][s], outer_rings[i][s], outer_rings[i + 1][s], inner_rings[i + 1][s])
                        if s == 0 else
                        (outer_rings[i][s], inner_rings[i][s], inner_rings[i + 1][s], outer_rings[i + 1][s])
                    )
                    f = self.bm.faces.new(verts)
                    f.material_index = mat_idx
                    f.smooth = False
                except ValueError:
                    pass
        for s in range(arc_segs):
            try:
                f = self.bm.faces.new((outer_rings[0][s + 1], outer_rings[0][s], inner_rings[0][s], inner_rings[0][s + 1]))
                f.material_index = mat_idx
                f.smooth = False
            except ValueError:
                pass

    def add_spline_limb(
        self,
        points_radii: Sequence[Tuple[Tuple[float, float, float], float, float, int]],
        segs: int = 14,
        cap_start: bool = True,
        cap_end: bool = True,
        smooth: bool = True,
    ) -> None:
        rings: List[List] = []
        n = len(points_radii)
        for i, (pt, rx, ry, _m) in enumerate(points_radii):
            p = self.Vector(pt)
            if i == 0:
                tangent = (self.Vector(points_radii[1][0]) - p).normalized()
            elif i == n - 1:
                tangent = (p - self.Vector(points_radii[-2][0])).normalized()
            else:
                tangent = (self.Vector(points_radii[i + 1][0]) - self.Vector(points_radii[i - 1][0])).normalized()

            ref = self.Vector((1.0, 0.0, 0.0)) if abs(tangent.x) < 0.85 else self.Vector((0.0, 1.0, 0.0))
            u_vec = tangent.cross(ref).normalized()
            v_vec = tangent.cross(u_vec).normalized()
            ring = []
            for s in range(segs):
                ang = (2.0 * math.pi * s) / segs
                offset = u_vec * (rx * math.cos(ang)) + v_vec * (ry * math.sin(ang))
                ring.append(self.bm.verts.new(p + offset))
            rings.append(ring)

        for i in range(n - 1):
            r0, r1 = rings[i], rings[i + 1]
            mat_idx = points_radii[i][3]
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
                f.material_index = points_radii[0][3]
                f.smooth = False
            except ValueError:
                pass
        if cap_end and rings:
            try:
                f = self.bm.faces.new(tuple(rings[-1]))
                f.material_index = points_radii[-1][3]
                f.smooth = False
            except ValueError:
                pass

    def add_sculpted_hand(
        self,
        wrist_pt: Tuple[float, float, float],
        fwd_dir: Tuple[float, float, float],
        palm_out_dir: Tuple[float, float, float],
        side_sign: float,
        style: str = "relaxed",
        mat_idx: int = MAT_SKIN,
    ) -> None:
        w = self.Vector(wrist_pt)
        fwd = self.Vector(fwd_dir).normalized()
        p_out = self.Vector(palm_out_dir).normalized()
        side_v = fwd.cross(p_out).normalized()
        p_out = side_v.cross(fwd).normalized()

        palm_c = w + fwd * 4.2
        rot = self.Matrix((fwd, side_v, p_out)).transposed().to_4x4()
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        xform = self.Matrix.Translation(palm_c) @ rot @ self.Matrix.Diagonal((7.6, 7.2, 2.8, 1.0))
        self._tag_verts(res["verts"], mat_idx, xform, True)
        vset = set(res["verts"])
        edges = [e for e in self.bm.edges if e.verts[0] in vset and e.verts[1] in vset]
        bev = self.bmesh.ops.bevel(self.bm, geom=edges, offset=0.8, segments=1, affect="EDGES", clamp_overlap=True)
        for f in bev.get("faces", []):
            f.material_index = mat_idx
            f.smooth = True

        thumb_base = w + fwd * 3.0 + side_v * (-side_sign * 3.4) + p_out * (-0.4)
        thumb_tip = w + fwd * 7.8 + side_v * (-side_sign * 4.8) + p_out * (-1.2)
        self.add_strut(tuple(thumb_base), tuple(thumb_tip), 1.05, 0.72, 6, mat_idx, smooth=True)

        if style == "point":
            idx_base = palm_c + fwd * 3.6 + side_v * (-side_sign * 2.1)
            idx_tip = idx_base + fwd * 8.2
            self.add_strut(tuple(idx_base), tuple(idx_tip), 0.88, 0.60, 6, mat_idx, smooth=True)
            curl_c = palm_c + fwd * 4.4 + side_v * (side_sign * 1.1) - p_out * 1.6
            self.add_box(curl_c.x, curl_c.y, curl_c.z, 3.6, 4.8, 3.4, mat_idx, smooth=True, bevel_w=0.6)
        elif style == "open_orator":
            for fi, off_s in enumerate((-2.3, -0.7, 0.9, 2.4)):
                flen = 7.4 - abs(fi - 1.2) * 0.8
                fb = palm_c + fwd * 3.5 + side_v * (side_sign * off_s)
                ft = fb + fwd * flen + p_out * (-0.4)
                self.add_strut(tuple(fb), tuple(ft), 0.85, 0.58, 6, mat_idx, smooth=True)
        else:
            for fi, off_s in enumerate((-2.2, -0.7, 0.8, 2.2)):
                flen = 6.2 - abs(fi - 1.2) * 0.6
                fb = palm_c + fwd * 3.4 + side_v * (side_sign * off_s)
                fm = fb + fwd * (flen * 0.55) - p_out * 1.2
                ft = fm + fwd * (flen * 0.45) - p_out * 1.6
                self.add_strut(tuple(fb), tuple(fm), 0.82, 0.70, 6, mat_idx, smooth=True)
                self.add_strut(tuple(fm), tuple(ft), 0.68, 0.52, 6, mat_idx, smooth=True)

    def add_checkered_cloth_grid(
        self,
        grid_pts: List[List[Tuple[float, float, float]]],
        mat_a: int,
        mat_b: int,
        smooth: bool = True,
    ) -> None:
        rows = len(grid_pts)
        cols = len(grid_pts[0])
        vgrid = [[self.bm.verts.new(p) for p in row] for row in grid_pts]
        for r in range(rows - 1):
            for c in range(cols - 1):
                try:
                    f = self.bm.faces.new((vgrid[r][c], vgrid[r][c + 1], vgrid[r + 1][c + 1], vgrid[r + 1][c]))
                    is_border = (r == rows - 2 or r == 0)
                    f.material_index = mat_b if (is_border or ((r + c) % 2 == 0)) else mat_a
                    f.smooth = smooth
                except ValueError:
                    pass

    def finalize(self, bpy, name: str, mats: Sequence, tile_cm: float = 100.0):
        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()
        apply_metric_box_uvs(self.bm, tile_cm=tile_cm)

        for e in self.bm.edges:
            if len(e.link_faces) == 2:
                f0, f1 = e.link_faces[0], e.link_faces[1]
                if f0.material_index != f1.material_index:
                    e.smooth = False
                elif not f0.smooth or not f1.smooth:
                    e.smooth = False
                elif f0.normal.dot(f1.normal) < math.cos(math.radians(42.0)):
                    e.smooth = False
                else:
                    e.smooth = True
            else:
                e.smooth = False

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
# Sculpted Head, Realistic Orbital Eyes, Face, Hair, Conforming Beards & Glasses
# ==============================================================================
def build_sculpted_head_and_face(
    m: LeaderModeler,
    s: LeaderSpec,
    head_cx: float = 1.0,
    head_cz: float = 166.0,
    head_yaw_deg: float = 0.0,
    head_pitch_deg: float = 0.0,
) -> None:
    fullness = 1.20 if s.build_type == "stocky" else (1.07 if s.build_type == "broad" else (0.95 if s.build_type == "lean" else 1.0))
    u_segs = 26
    v_rings = 15

    rot = m.Euler((0.0, math.radians(head_pitch_deg), math.radians(head_yaw_deg)), "XYZ").to_matrix()
    anchor = m.Vector((head_cx, 0.0, head_cz))

    def to_head(lx: float, ly: float, lz: float) -> Tuple[float, float, float]:
        p = anchor + rot @ m.Vector((lx, ly, lz))
        return (p.x, p.y, p.z)

    # Sculpted neck + trapezius flare cleanly into collar (Z=147..159)
    neck_r = 6.3 * fullness
    m.add_loft_z([
        (147.0, neck_r * 1.20, neck_r * 1.26, head_cx - 0.8, MAT_SKIN),
        (151.0, neck_r * 1.02, neck_r * 1.00, head_cx - 0.5, MAT_SKIN),
        (155.0, neck_r * 0.94, neck_r * 0.90, head_cx - 0.3, MAT_SKIN),
        (159.5, neck_r * 0.94, neck_r * 0.88, head_cx - 0.1, MAT_SKIN),
    ], segs=14, cap_bottom=True, cap_top=True, smooth=True)

    # Parametric sculpted head + stored jaw points for conforming beard
    def head_local_pos(phi: float, th: float) -> Tuple[float, float, float]:
        cp, sp = math.cos(phi), math.sin(phi)
        ct, st = math.cos(th), math.sin(th)
        lz = 11.4 * sp
        rx = 10.3 * (1.0 + 0.05 * max(0.0, -ct))
        ry = 8.2 * fullness
        if sp < 0.0:
            jaw_t = min(1.0, -sp / 0.85)
            jaw_narrow = 0.15 if s.build_type == "stocky" else 0.27
            ry *= (1.0 - jaw_narrow * jaw_t * (0.4 + 0.6 * max(0.0, ct)))
            rx *= (1.0 - 0.12 * jaw_t)
        # Zygomatic cheekbones
        if -0.22 < sp < 0.10 and ct > 0.25:
            ry *= 1.08
        # Supraorbital brow ridge
        brow = 0.95 * math.exp(-((sp - 0.17) / 0.10) ** 2) * max(0.0, ct) ** 2.2
        # Deep sculpted orbital eye sockets
        eye_recess = -1.25 * math.exp(-((sp - 0.04) / 0.085) ** 2) * math.exp(-((abs(st) - 0.33) / 0.14) ** 2) if ct > 0.45 else 0.0
        # Hollowed cheeks below cheekbones
        cheek_hollow = -0.45 * math.exp(-((sp + 0.22) / 0.14) ** 2) * math.exp(-((abs(st) - 0.50) / 0.18) ** 2) if ct > 0.3 else 0.0
        # Chin prominence & jawline
        chin = 1.15 * math.exp(-((sp + 0.54) / 0.16) ** 2) * max(0.0, ct) ** 3
        lx = rx * cp * ct + brow + eye_recess + cheek_hollow + chin
        ly = ry * cp * st
        return (lx, ly, lz)

    rings = []
    for vi in range(v_rings):
        v_frac = vi / (v_rings - 1)
        phi = (-0.43 + 0.90 * v_frac) * math.pi
        ring = []
        for ui in range(u_segs):
            th = (2.0 * math.pi * ui) / u_segs
            lx, ly, lz = head_local_pos(phi, th)
            ring.append(m.bm.verts.new(to_head(lx, ly, lz)))
        rings.append(ring)

    for vi in range(v_rings - 1):
        r0, r1 = rings[vi], rings[vi + 1]
        for ui in range(u_segs):
            un = (ui + 1) % u_segs
            try:
                f = m.bm.faces.new((r0[ui], r0[un], r1[un], r1[ui]))
                f.material_index = MAT_SKIN
                f.smooth = True
            except ValueError:
                pass
    for end_ring, rev in ((rings[0], True), (rings[-1], False)):
        try:
            f = m.bm.faces.new(tuple(reversed(end_ring)) if rev else tuple(end_ring))
            f.material_index = MAT_SKIN
            f.smooth = True
        except ValueError:
            pass

    # Realistic recessed Orbital Eyes (sclera + dark iris + sculpted upper/lower eyelid rims!)
    for side in (1.0, -1.0):
        ey_y = side * 2.95
        ey_z = 0.45
        # Sclera recessed cleanly inside orbital socket
        pscl = to_head(8.95, ey_y, ey_z)
        m.add_sphere(*pscl, 1.15, 10, 6, MAT_SCLERA, sx=0.72, sy=1.18, sz=0.75, rz=side * (-10.0), smooth=True)
        # Dark glossy Iris nestled cleanly in eyelid aperture
        piris = to_head(9.52, ey_y, ey_z)
        m.add_sphere(*piris, 0.64, 10, 6, MAT_OPTIC, sx=0.58, sy=0.95, sz=0.95, smooth=True)
        # Upper & lower eyelid skin folds framing the eye cleanly
        plid_u = to_head(9.25, ey_y, ey_z + 0.68)
        m.add_sphere(*plid_u, 1.18, 10, 5, MAT_SKIN, sx=0.70, sy=1.22, sz=0.35, ry=14.0, rz=side * (-10.0), smooth=True)
        plid_l = to_head(9.18, ey_y, ey_z - 0.62)
        m.add_sphere(*plid_l, 1.12, 8, 4, MAT_SKIN, sx=0.66, sy=1.15, sz=0.28, ry=-10.0, rz=side * (-10.0), smooth=True)
        # Curved anatomical eyebrow along brow ridge
        pb_in = to_head(10.05, side * 1.35, 1.75)
        pb_mid = to_head(9.85, side * 3.00, 2.05)
        pb_out = to_head(9.05, side * 4.65, 1.72)
        m.add_strut(pb_in, pb_mid, 0.34, 0.30, 6, MAT_HAIR, smooth=True)
        m.add_strut(pb_mid, pb_out, 0.30, 0.18, 6, MAT_HAIR, smooth=True)

    # Sculpted Nose: continuous nasal bridge + tip + nostril alae
    p_glabella = to_head(9.75, 0.0, 1.65)
    p_bridge = to_head(10.95, 0.0, -0.35)
    p_tip = to_head(12.25, 0.0, -1.75)
    m.add_strut(p_glabella, p_bridge, 0.95, 0.88, 8, MAT_SKIN, smooth=True, sx=1.1, sy=0.82)
    m.add_strut(p_bridge, p_tip, 0.88, 1.05, 8, MAT_SKIN, smooth=True, sx=1.05, sy=0.86)
    for side in (1.0, -1.0):
        pala = to_head(11.1, side * 0.92, -2.05)
        m.add_sphere(*pala, 0.68, 8, 5, MAT_SKIN, sx=0.95, sy=0.82, sz=0.72, smooth=True)

    # Sculpted Upper & Lower Lips
    plip_u = to_head(10.35, 0.0, -4.15)
    plip_l = to_head(10.22, 0.0, -4.75)
    m.add_sphere(*plip_u, 1.15, 8, 4, MAT_LIP, sx=0.65, sy=1.85, sz=0.40, smooth=True)
    m.add_sphere(*plip_l, 1.08, 8, 4, MAT_LIP, sx=0.62, sy=1.60, sz=0.42, smooth=True)

    # Sculpted Ears with outer helix rim
    for side in (1.0, -1.0):
        pe = to_head(-0.8, side * (8.1 * fullness), -0.5)
        m.add_sphere(*pe, 2.05, 8, 6, MAT_SKIN, sx=0.75, sy=0.38, sz=1.38, rx=side * 8.0, rz=-side * 12.0, smooth=True)

    # Hair
    if s.hair_style == "trapezoid_kp":
        # Kim Jong Un's unmistakable high swept-up trapezoidal black hair
        m.add_loft_z([
            (head_cz + 3.8, 9.8, 8.2 * fullness, head_cx - 0.5, MAT_HAIR),
            (head_cz + 7.2, 10.2, 8.4 * fullness, head_cx - 0.3, MAT_HAIR),
            (head_cz + 11.4, 9.8, 8.0 * fullness, head_cx - 0.1, MAT_HAIR),
            (head_cz + 14.8, 8.0, 7.2 * fullness, head_cx + 0.3, MAT_HAIR),
        ], segs=18, smooth=True, chest_flatten=0.45)
        for side in (1.0, -1.0):
            pt = to_head(1.5, side * (7.2 * fullness), 9.4)
            m.add_box(*pt, 11.2, 2.4, 5.2, MAT_HAIR, ry=8.0, smooth=True, bevel_w=0.6)
    elif s.hair_style in ("short_dark", "short_grey", "cropped_silver"):
        m.add_sphere(
            head_cx - 0.4, 0.0, head_cz + 3.0, 9.45, 16, 8, MAT_HAIR,
            sx=1.06, sy=0.88 * fullness, sz=0.92, rx=0.0, ry=head_pitch_deg, rz=head_yaw_deg, smooth=True
        )
        pf = to_head(3.6, 0.0, 8.4)
        m.add_sphere(*pf, 3.6, 10, 5, MAT_HAIR, sx=1.1, sy=1.8 * fullness, sz=0.58, smooth=True)
    elif s.hair_style == "covered":
        pn = to_head(-7.8, 0.0, -3.5)
        m.add_sphere(*pn, 3.4, 10, 5, MAT_HAIR, sx=0.65, sy=1.8 * fullness, sz=1.1, smooth=True)

    # Jawline-Conforming Sculpted Beards & Mustaches (no floating masks!)
    if s.beard_style in ("full_beard", "trimmed_beard", "gulf_beard"):
        b_ext = 2.8 if s.beard_style == "full_beard" else (1.5 if s.beard_style == "gulf_beard" else 0.85)
        b_drop = 3.2 if s.beard_style == "full_beard" else (1.6 if s.beard_style == "gulf_beard" else 0.8)
        b_rings = []
        phi_list = [-0.46 * math.pi, -0.34 * math.pi, -0.22 * math.pi, -0.10 * math.pi]
        th_arc = [math.radians(-82.0 + (164.0 * i) / 14.0) for i in range(15)]
        for r_i, phi in enumerate(phi_list):
            u_v = r_i / (len(phi_list) - 1)
            row_v = []
            for c_i, th in enumerate(th_arc):
                u_c = abs(c_i / 7.0 - 1.0)  # 0 at center chin, 1 at sideburn edge
                lx, ly, lz = head_local_pos(phi, th)
                taper = max(0.25, 1.0 - 0.65 * (u_c ** 1.6)) * (1.0 - 0.55 * (u_v ** 2))
                lx += (0.55 + b_ext * taper) * max(0.2, math.cos(th))
                ly += (0.35 + 0.5 * b_ext * taper) * math.sin(th)
                if r_i == 0:
                    lz -= b_drop * (1.0 - 0.7 * u_c)
                row_v.append(m.bm.verts.new(to_head(lx, ly, lz)))
            b_rings.append(row_v)
        for r_i in range(len(b_rings) - 1):
            for c_i in range(len(th_arc) - 1):
                try:
                    f = m.bm.faces.new((b_rings[r_i][c_i], b_rings[r_i][c_i + 1], b_rings[r_i + 1][c_i + 1], b_rings[r_i + 1][c_i]))
                    f.material_index = MAT_HAIR
                    f.smooth = True
                except ValueError:
                    pass
        # Mustache conformed to upper lip contour
        for side in (1.0, -1.0):
            pm_c = to_head(10.55, side * 0.25, -3.15)
            pm_o = to_head(9.55, side * 2.45, -3.65)
            m.add_strut(pm_c, pm_o, 0.75, 0.48, 8, MAT_HAIR, smooth=True)
    elif s.beard_style == "mustache":
        for side in (1.0, -1.0):
            pm_c = to_head(10.65, side * 0.20, -3.15)
            pm_o = to_head(9.75, side * 2.35, -3.55)
            m.add_strut(pm_c, pm_o, 0.62, 0.36, 8, MAT_HAIR, smooth=True)

    # Glasses (slim refined frames around orbital sockets)
    if s.glasses != "none":
        g_mat = MAT_LEATHER if s.glasses == "horn_rimmed" else MAT_METAL
        rim_r = 1.80 if s.glasses in ("wire_round", "horn_rimmed") else 1.92
        minor_r = 0.24 if s.glasses == "horn_rimmed" else 0.14
        for side in (1.0, -1.0):
            pg = to_head(10.65, side * 3.00, 0.45)
            m.add_torus(
                *pg, rim_r, minor_r, 16, 4, g_mat,
                ry=90.0, rz=head_yaw_deg,
                sx=1.0 if s.glasses != "rect_frame" else 0.74,
                sy=1.04 if s.glasses != "rect_frame" else 1.18,
                smooth=False,
            )
            p_f = to_head(10.5, side * 4.9, 0.60)
            p_b = to_head(-0.4, side * (8.1 * fullness), 0.75)
            m.add_strut(p_f, p_b, minor_r * 0.85, minor_r * 0.85, 5, g_mat, smooth=False)
        p_bl = to_head(10.8, 1.1, 0.70)
        p_br = to_head(10.8, -1.1, 0.70)
        m.add_strut(p_bl, p_br, minor_r * 0.95, minor_r * 0.95, 5, g_mat, smooth=False)


def build_headgear(
    m: LeaderModeler,
    s: LeaderSpec,
    head_cx: float = 1.0,
    head_cz: float = 166.0,
) -> None:
    hg = s.headgear
    if hg == "none_hair":
        return

    if hg in ("turban_black", "turban_white"):
        m.add_sphere(head_cx - 0.2, 0.0, head_cz + 5.8, 10.2, 16, 8, MAT_HEADGEAR, sx=1.10, sy=0.98, sz=0.72, smooth=True)
        for dz, tilt_x, tilt_y, maj_r, min_r in [
            (4.8, 10.0, -8.0, 10.4, 2.3),
            (6.4, -11.0, 7.0, 10.6, 2.2),
            (8.0, 8.0, 9.0, 10.1, 2.1),
            (9.6, -7.0, -8.0, 9.3, 1.9),
            (11.1, 5.0, 5.0, 8.0, 1.7),
        ]:
            m.add_torus(
                head_cx - 0.2, 0.0, head_cz + dz, maj_r, min_r, 20, 6, MAT_HEADGEAR,
                rx=tilt_x, ry=tilt_y, sx=1.08, sy=0.96, smooth=True
            )
        return

    if hg == "yemeni_wrap":
        m.add_sphere(head_cx - 0.2, 0.0, head_cz + 5.2, 9.8, 16, 8, MAT_HEADGEAR, sx=1.08, sy=0.94, sz=0.68, smooth=True)
        for dz, tilt, mat_i in [(4.2, 9.0, MAT_HEADGEAR), (6.1, -8.0, MAT_PATTERN), (7.8, 6.0, MAT_HEADGEAR)]:
            m.add_torus(head_cx - 0.2, 0.0, head_cz + dz, 9.7, 1.8, 18, 6, mat_i, rx=tilt, ry=-4.0, sx=1.08, sy=0.94, smooth=True)
        m.add_strut((head_cx - 3.0, 8.2, head_cz + 2.5), (head_cx - 1.5, 11.8, 148.5), 2.3, 1.7, 8, MAT_PATTERN, smooth=True)
        return

    if hg in ("shumagh_iqal", "ghutra_iqal"):
        is_checkered = (hg == "shumagh_iqal")
        rows, cols = 14, 28
        grid: List[List[Tuple[float, float, float]]] = []
        for r in range(rows):
            u_z = r / (rows - 1)
            z = (head_cz + 10.5) * (1.0 - u_z) + 144.5 * u_z
            rad_x = 10.4 + 3.6 * u_z
            rad_y = 9.0 + 7.8 * u_z
            row_pts = []
            for c in range(cols):
                v_a = c / (cols - 1)
                ang = math.radians(38.0 + 284.0 * v_a)
                flare = 1.0 + 0.06 * math.sin(v_a * math.pi * 6.0) * u_z
                x = head_cx + rad_x * flare * math.cos(ang) - 1.2 * u_z
                y = rad_y * flare * math.sin(ang)
                row_pts.append((x, y, z))
            grid.append(row_pts)
        m.add_sphere(head_cx - 0.3, 0.0, head_cz + 5.8, 9.8, 14, 6, MAT_HEADGEAR, sx=1.08, sy=0.92, sz=0.58, smooth=True)
        m.add_checkered_cloth_grid(grid, MAT_HEADGEAR, MAT_PATTERN if is_checkered else MAT_HEADGEAR, smooth=True)
        for dz in (5.8, 7.3):
            m.add_torus(head_cx - 0.2, 0.0, head_cz + dz, 9.9, 0.95, 20, 6, MAT_LEATHER, ry=-6.0, sx=1.10, sy=0.94, smooth=True)
        return

    if hg == "garrison_cap":
        m.add_loft_z([
            (head_cz + 4.8, 10.8, 5.4, head_cx + 0.8, MAT_HEADGEAR),
            (head_cz + 8.6, 11.4, 3.2, head_cx + 0.6, MAT_HEADGEAR),
            (head_cz + 11.0, 10.6, 0.9, head_cx + 0.4, MAT_HEADGEAR),
        ], segs=20, smooth=True)
        m.add_box(head_cx + 6.5, 4.4, head_cz + 7.4, 2.2, 0.5, 2.0, MAT_METAL, smooth=False)
        return

    if hg == "beret_head":
        m.add_torus(head_cx - 0.2, 0.0, head_cz + 5.2, 9.3, 0.75, 18, 5, MAT_LEATHER, rx=8.0, ry=-5.0, sx=1.06, sy=0.90, smooth=True)
        m.add_loft_z([
            (head_cz + 5.6, 9.8, 8.6, head_cx - 0.2, MAT_HEADGEAR),
            (head_cz + 8.4, 11.2, 10.4, head_cx - 0.6, MAT_HEADGEAR),
            (head_cz + 10.4, 9.4, 8.8, head_cx - 0.8, MAT_HEADGEAR),
        ], segs=18, smooth=True, cy=1.4)
        m.add_box(head_cx + 9.4, -2.6, head_cz + 7.0, 0.8, 2.2, 2.4, MAT_METAL, smooth=False)
        return

    if hg == "beret_epaulet":
        m.add_box(0.5, 16.0, 149.2, 12.6, 7.8, 3.4, MAT_HEADGEAR, rx=22.0, ry=6.0, rz=-8.0, smooth=True, bevel_w=1.2)
        return

    if hg == "watch_cap_headset":
        m.add_sphere(head_cx - 0.3, 0.0, head_cz + 4.4, 9.9, 16, 8, MAT_HEADGEAR, sx=1.07, sy=0.91, sz=0.82, smooth=True)
        m.add_torus(head_cx - 0.2, 0.0, head_cz + 4.8, 9.6, 1.4, 18, 6, MAT_HEADGEAR, ry=-5.0, sx=1.08, sy=0.92, smooth=True)
        for side in (1.0, -1.0):
            m.add_cyl(head_cx - 0.6, side * 9.3, head_cz - 0.4, 2.8, 2.4, 2.6, 12, MAT_LEATHER, rx=90.0, smooth=True)
        m.add_torus(head_cx - 0.6, 0.0, head_cz + 3.0, 9.8, 0.6, 16, 5, MAT_LEATHER, ry=90.0, sx=0.9, sy=0.95, smooth=True)
        m.add_strut((head_cx + 0.5, 9.4, head_cz - 1.2), (head_cx + 10.6, 3.2, head_cz - 4.0), 0.35, 0.35, 6, MAT_LEATHER, smooth=False)
        m.add_sphere(head_cx + 10.8, 2.8, head_cz - 4.2, 0.85, 6, 4, MAT_LEATHER, smooth=True)
        return

    if hg in ("peaked_cap_white", "kepi_tall", "furazhka_tall", "peaked_wide", "peaked_tall", "peaked_std"):
        crown_mat = MAT_SHIRT if hg == "peaked_cap_white" else MAT_HEADGEAR
        band_mat = MAT_ACCENT if hg != "furazhka_tall" else MAT_TRIM
        is_kepi = (hg == "kepi_tall")
        is_furazhka = (hg == "furazhka_tall")
        is_wide = (hg == "peaked_wide")
        is_tall = (hg == "peaked_tall" or is_furazhka)

        flare = 1.02 if is_kepi else (1.34 if is_wide else (1.26 if is_furazhka else 1.18))
        crown_h = 8.4 if is_kepi else (8.2 if is_tall else 6.6)
        z0 = head_cz + 4.4

        m.add_loft_z([
            (z0, 10.2, 8.9, head_cx - 0.2, band_mat),
            (z0 + 3.4, 10.4, 9.1, head_cx - 0.2, band_mat),
        ], segs=20, cap_bottom=True, cap_top=False, smooth=True)

        m.add_loft_z([
            (z0 + 3.4, 10.4, 9.1, head_cx - 0.2, crown_mat),
            (z0 + 3.4 + crown_h * 0.6, 10.8 * flare, 9.6 * flare, head_cx + (0.6 if not is_kepi else 0.0), crown_mat),
            (z0 + 3.4 + crown_h, 10.5 * flare * 0.96, 9.4 * flare * 0.96, head_cx + (0.8 if not is_kepi else -0.2), crown_mat),
        ], segs=20, cap_bottom=False, cap_top=True, smooth=True)

        visor_len = 6.2 if is_wide else 5.6
        m.add_cyl(head_cx + 9.2, 0.0, z0 + 0.4, visor_len, visor_len * 0.92, 0.85, 16, MAT_LEATHER, ry=24.0, sx=0.85, sy=1.45, smooth=False)
        m.add_torus(head_cx + 0.2, 0.0, z0 + 0.6, 10.4, 0.35, 16, 4, MAT_METAL, sx=1.02, sy=0.90, smooth=False)
        m.add_box(head_cx + 10.5, 0.0, z0 + 3.2, 1.0, 2.8, 3.0, MAT_METAL, ry=-12.0, smooth=False, bevel_w=0.2)
        for side in (1.0, -1.0):
            m.add_box(head_cx + 10.2, side * 2.4, z0 + 2.4, 0.7, 2.0, 1.2, MAT_METAL, rx=side * 15.0, rz=side * (-15.0), smooth=False)


# ==============================================================================
# Torso, Coat/Robe, Athletic Stance Legs, Tailored Sleeves & Props
# ==============================================================================
def _build_params_for_build(build_type: str) -> Tuple[float, float, float]:
    if build_type == "stocky":
        return 23.0, 15.4, 1.20
    if build_type == "broad":
        return 22.4, 14.0, 1.05
    if build_type == "lean":
        return 19.6, 12.2, 0.90
    return 20.8, 13.0, 0.98


def build_torso_and_lower(m: LeaderModeler, s: LeaderSpec) -> Tuple[float, float]:
    sh_y, ch_rx, w_sc = _build_params_for_build(s.build_type)
    sh_z = 146.0

    if s.body_style in ("robe_aba", "robe_thobe"):
        inner_mat = MAT_PRIMARY if s.body_style == "robe_thobe" else MAT_SECONDARY
        m.add_loft_z([
            (11.0, 17.2 * w_sc, 21.8 * w_sc, 0.5, inner_mat),
            (28.0, 16.0 * w_sc, 20.6 * w_sc, 0.4, inner_mat),
            (50.0, 14.8 * w_sc, 19.4 * w_sc, 0.3, inner_mat),
            (74.0, 13.6 * w_sc, 18.0 * w_sc, 0.2, inner_mat),
            (96.0, 12.4 * w_sc, 16.4 * w_sc, 0.1, inner_mat),
            (116.0, 12.0 * w_sc, 15.6 * w_sc, 0.2, inner_mat),
            (132.0, ch_rx, sh_y * 0.86, 0.5, inner_mat),
            (144.0, 11.6, sh_y * 0.95, 0.6, inner_mat),
            (148.5, 9.4, sh_y * 0.62, 0.6, inner_mat),
            (151.0, 7.6, 7.8, 0.6, inner_mat),
        ], segs=28, smooth=True, fold_amp=0.06, fold_freq=14, chest_flatten=0.35)

        # Natural angled dress shoes peeking under robe hem
        for side in (1.0, -1.0):
            ly = side * 11.5
            toe_yaw = side * 8.0
            m.add_cyl(0.0, ly, 4.5, 4.2, 3.8, 8.8, 12, MAT_LEATHER, smooth=True)
            m.add_box(4.6, ly, 2.5, 16.5, 7.6, 5.0, MAT_LEATHER, rz=toe_yaw, smooth=True, bevel_w=1.2)
            m.add_box(3.8, ly, 0.55, 17.8, 8.0, 1.1, MAT_LEATHER, rz=toe_yaw, smooth=False)

        if s.body_style == "robe_aba":
            m.add_open_cloak_z([
                (14.0, 19.2 * w_sc, 24.0 * w_sc, 0.2, 28.0),
                (38.0, 18.2 * w_sc, 22.8 * w_sc, 0.0, 26.0),
                (66.0, 17.0 * w_sc, 21.6 * w_sc, -0.1, 25.0),
                (96.0, 15.8 * w_sc, 20.6 * w_sc, -0.2, 24.0),
                (122.0, ch_rx + 2.6, sh_y * 0.94, -0.1, 25.0),
                (140.0, ch_rx + 2.0, sh_y * 0.98, 0.0, 28.0),
                (147.0, 12.2, sh_y * 1.02, 0.0, 34.0),
            ], arc_segs=22, mat_idx=MAT_PRIMARY, thickness=1.5, fold_amp=0.055, smooth=True)
            m.add_torus(0.6, 0.0, 150.2, 7.8, 1.35, 16, 4, MAT_PRIMARY, ry=10.0, smooth=True)
        else:
            m.add_loft_z([
                (97.0, 12.7 * w_sc, 16.6 * w_sc, 0.2, MAT_TRIM),
                (106.5, 12.5 * w_sc, 16.4 * w_sc, 0.2, MAT_TRIM),
            ], segs=20, smooth=False)
            m.add_box(13.2 * w_sc, 0.0, 102.5, 2.8, 4.6, 8.8, MAT_METAL, rx=-12.0, smooth=False, bevel_w=0.4)
            m.add_box(13.5 * w_sc, 0.0, 107.2, 2.4, 6.2, 2.0, MAT_TRIM, smooth=False, bevel_w=0.3)
            m.add_strut((13.4 * w_sc, 0.5, 98.5), (13.2 * w_sc, 6.8, 93.5), 1.7, 1.1, 8, MAT_METAL, smooth=True)
            m.add_strut((13.2 * w_sc, 6.8, 93.5), (12.6 * w_sc, 11.4, 96.5), 1.1, 0.45, 6, MAT_METAL, smooth=True)
            m.add_torus(0.2, 0.0, 143.0, 15.8, 3.6, 20, 6, MAT_PATTERN, ry=22.0, sx=0.92, sy=1.18, smooth=True)
            m.add_strut((12.0, 8.5, 141.0), (10.5, 7.5, 112.0), 3.6, 2.8, 8, MAT_PATTERN, smooth=True, sx=0.55)
            m.add_strut((12.0, -8.5, 141.0), (10.5, -7.5, 112.0), 3.6, 2.8, 8, MAT_PATTERN, smooth=True, sx=0.55)

        return sh_y, sh_z

    # --- Trousered Leaders (19 leaders): Athletic Command Stance ---
    # Pelvis bridge
    m.add_loft_z([
        (82.0, 10.4 * w_sc, 14.2 * w_sc, 0.0, MAT_SECONDARY),
        (95.0, 10.6 * w_sc, 14.8 * w_sc, 0.2, MAT_SECONDARY),
    ], segs=18, smooth=True)

    # Athletic stance: 25-27 cm stance width, subtle knee bend, +/- 8 deg toe-out, slight stride asymmetry
    for side in (1.0, -1.0):
        hip_y = side * (9.0 * w_sc)
        foot_y = side * 12.8
        toe_yaw = side * 8.0
        if s.pose in ("frontline_radio", "kp_inspect_binoc", "pointing_address", "orator_right_up"):
            stride_x = 2.6 if side > 0 else -1.8
        else:
            stride_x = 1.4 if side > 0 else -1.0
        knee_x = stride_x * 0.65 + 2.0  # natural knee bend
        m.add_spline_limb([
            ((0.0, hip_y, 92.0), 7.4 * w_sc, 7.7 * w_sc, MAT_SECONDARY),
            ((stride_x * 0.35 + 0.8, hip_y * 1.08, 70.0), 7.0 * w_sc, 7.2 * w_sc, MAT_SECONDARY),
            ((knee_x * 0.8, (hip_y + foot_y) * 0.48, 56.0), 6.5 * w_sc, 6.7 * w_sc, MAT_SECONDARY),
            ((knee_x, (hip_y + foot_y) * 0.52, 47.0), 6.2 * w_sc, 6.4 * w_sc, MAT_SECONDARY),
            ((stride_x * 0.85 + 0.6, foot_y * 0.96, 26.0), 5.6 * w_sc, 5.8 * w_sc, MAT_SECONDARY),
            ((stride_x, foot_y, 9.5), 4.8, 4.8, MAT_SECONDARY),
        ], segs=20, smooth=True)
        # Sculpted Boot / Dress Shoe angled +/- 8 deg outward at Z=0
        m.add_cyl(stride_x - 1.4, foot_y, 5.5, 4.6, 4.5, 10.8, 14, MAT_LEATHER, smooth=True)
        m.add_box(stride_x + 4.4, foot_y, 2.8, 17.5, 7.8, 5.4, MAT_LEATHER, rz=toe_yaw, smooth=True, bevel_w=1.3)
        m.add_box(stride_x + 3.6, foot_y, 0.55, 18.8, 8.2, 1.1, MAT_LEATHER, rz=toe_yaw, smooth=False)

    # Tailored Jacket / Shirt Torso Loft (28 radial segs, 11 vertical stations)
    skirt_z = 92.0 if s.body_style == "open_shirt" else 76.0
    stations = [
        (skirt_z, 13.0 * w_sc, 18.6 * w_sc, 0.2, MAT_PRIMARY),
        (84.0,    12.6 * w_sc, 17.8 * w_sc, 0.2, MAT_PRIMARY),
        (94.0,    11.8 * w_sc, 16.4 * w_sc, 0.2, MAT_PRIMARY),
        (106.0,   10.8 * w_sc, 14.8 * w_sc, 0.2, MAT_PRIMARY),
        (120.0,   ch_rx * 0.93, sh_y * 0.80, 0.5, MAT_PRIMARY),
        (134.0,   ch_rx,        sh_y * 0.90, 0.7, MAT_PRIMARY),
        (140.0,   ch_rx * 0.96, sh_y * 0.94, 0.7, MAT_PRIMARY),
        (144.0,   11.6,         sh_y * 0.96, 0.6, MAT_PRIMARY),
        (147.5,   10.2,         sh_y * 0.80, 0.6, MAT_PRIMARY),
        (150.0,   8.8,          sh_y * 0.54, 0.6, MAT_PRIMARY),
        (151.5,   7.4,          7.8,         0.6, MAT_PRIMARY),
    ]
    m.add_loft_z(stations, segs=28, smooth=True, chest_flatten=0.45)

    if s.body_style in ("dress_tunic", "open_shirt"):
        for side in (1.0, -1.0):
            m.add_box(ch_rx * 0.96, side * 7.2, 127.0, 1.2, 5.2, 6.2, MAT_PRIMARY, ry=-4.0, smooth=False, bevel_w=0.2)
            m.add_box(ch_rx * 1.00, side * 7.2, 129.6, 1.3, 5.4, 1.6, MAT_PRIMARY, ry=-4.0, smooth=False, bevel_w=0.2)
            if s.body_style == "dress_tunic":
                m.add_box(12.2 * w_sc, side * 8.6, 86.0, 1.2, 6.2, 6.5, MAT_PRIMARY, smooth=False, bevel_w=0.2)

    if s.collar_style == "lapel_tie":
        m.add_loft_z([
            (130.0, 0.8, 0.9, ch_rx * 0.97, MAT_SHIRT),
            (139.0, 1.2, 2.4, ch_rx * 0.99, MAT_SHIRT),
            (148.5, 1.4, 3.8, ch_rx * 0.90, MAT_SHIRT),
        ], segs=10, smooth=False)
        m.add_loft_z([
            (129.0, 0.6, 1.1, ch_rx * 1.00, MAT_TRIM),
            (139.0, 0.6, 0.9, ch_rx * 1.03, MAT_TRIM),
            (148.5, 0.7, 0.8, ch_rx * 0.95, MAT_TRIM),
        ], segs=10, smooth=False)
        for side in (1.0, -1.0):
            m.add_strut((ch_rx * 0.98, side * 0.9, 130.0), (ch_rx * 0.92, side * 4.4, 148.5), 1.3, 1.7, 8, MAT_PRIMARY, smooth=False, sx=0.5, sy=1.3)
        m.add_torus(0.6, 0.0, 151.0, 7.6, 1.25, 16, 4, MAT_PRIMARY, ry=10.0, smooth=False)
    elif s.collar_style == "open_shirt":
        m.add_loft_z([
            (137.0, 0.9, 1.0, ch_rx * 0.92, MAT_SKIN if s.code == "IL" else MAT_SHIRT),
            (148.5, 1.4, 3.4, ch_rx * 0.85, MAT_SKIN if s.code == "IL" else MAT_SHIRT),
        ], segs=10, smooth=True)
        for side in (1.0, -1.0):
            m.add_strut((ch_rx * 0.96, side * 1.0, 137.5), (ch_rx * 0.89, side * 4.0, 148.5), 1.1, 1.5, 8, MAT_SHIRT if s.code == "OB" else MAT_PRIMARY, smooth=False, sx=0.5, sy=1.2)
    elif s.collar_style == "mandarin_mao":
        m.add_cyl(0.6, 0.0, 152.4, 8.1, 7.7, 4.8, 16, MAT_PRIMARY, smooth=False)
        for bz in (110.0, 122.0, 134.0, 144.0):
            m.add_cyl(ch_rx * 0.98, 0.0, bz, 0.9, 0.9, 1.0, 8, MAT_LEATHER, ry=90.0, smooth=False)
    else:
        m.add_torus(0.6, 0.0, 151.2, 7.7, 1.4, 16, 4, MAT_PRIMARY, ry=10.0, smooth=False)
        if s.collar_style == "stand_collar_tabs":
            for side in (1.0, -1.0):
                m.add_box(8.8, side * 4.5, 149.2, 2.2, 3.0, 2.0, MAT_TRIM, rx=side * 18.0, rz=side * 22.0, smooth=False)
                m.add_box(9.5, side * 4.6, 149.2, 0.6, 1.8, 0.7, MAT_METAL, rx=side * 18.0, rz=side * 22.0, smooth=False)
        for bz in (106.0, 118.0, 130.0, 141.0):
            m.add_cyl(ch_rx * 0.98, 0.0, bz, 0.75, 0.75, 0.8, 8, MAT_METAL, ry=90.0, smooth=False)

    # Finer Draped Checkered Keffiyeh around shoulders (RV Iraqi, OB Palestinian)
    if s.shoulder_drape == "keffiyeh_bw":
        rows, cols = 12, 24
        grid: List[List[Tuple[float, float, float]]] = []
        for r in range(rows):
            u = r / (rows - 1)
            z = 151.8 * (1.0 - u) + 129.0 * u
            rx_k = 11.0 + 4.8 * u
            ry_k = 11.4 + 7.6 * u
            row_pts = []
            for c in range(cols):
                v = c / (cols - 1)
                ang = math.radians(42.0 + 276.0 * v)
                x = 1.0 + rx_k * math.cos(ang)
                y = ry_k * math.sin(ang)
                row_pts.append((x, y, z))
            grid.append(row_pts)
        m.add_checkered_cloth_grid(grid, MAT_SHIRT, MAT_LEATHER, smooth=True)
        tail_x = ch_rx * 1.15 + (2.5 if s.body_style == "tactical_rig" else 0.4)
        for side in (1.0, -1.0):
            t_grid = []
            for r in range(12):
                u = r / 11.0
                tz = 144.5 * (1.0 - u) + 116.5 * u
                tx = tail_x - 0.5 * u + 0.5 * math.sin(u * math.pi)
                row_t = []
                for c in range(8):
                    vc = (c / 7.0 - 0.5) * 4.8
                    row_t.append((tx, side * 5.2 + vc, tz))
                t_grid.append(row_t)
            m.add_checkered_cloth_grid(t_grid, MAT_SHIRT, MAT_LEATHER, smooth=True)

    if s.body_style == "tactical_rig":
        rig_mat = MAT_SECONDARY
        m.add_box(1.5, 0.0, 125.0, ch_rx * 2.10, sh_y * 1.38, 28.0, rig_mat, smooth=False, bevel_w=1.4)
        for py in (-7.0, 0.0, 7.0):
            m.add_box(ch_rx * 1.12, py, 115.5, 3.8, 5.0, 9.2, MAT_ACCENT, smooth=False, bevel_w=0.5)
        m.add_box(5.5, 13.5, 143.5, 3.8, 3.2, 6.5, MAT_LEATHER, smooth=False, bevel_w=0.3)
        m.add_strut((4.5, 14.5, 146.5), (3.5, 15.2, 163.0), 0.35, 0.18, 6, MAT_LEATHER, smooth=False)

    if s.stars_count > 0:
        for side in (1.0, -1.0):
            ey = side * (sh_y * 0.72)
            m.add_box(0.5, ey, sh_z + 1.6, 5.2, 10.6, 1.4, MAT_PRIMARY if s.code != "RU" else MAT_METAL, rx=-side * 12.0, smooth=False, bevel_w=0.25)
            if s.stars_count == 99:
                m.add_strut((1.5, ey - side * 2.2, sh_z + 2.6), (-0.5, ey + side * 2.2, sh_z + 2.2), 0.45, 0.45, 5, MAT_METAL, smooth=False)
                m.add_strut((-0.5, ey - side * 2.2, sh_z + 2.6), (1.5, ey + side * 2.2, sh_z + 2.2), 0.45, 0.45, 5, MAT_METAL, smooth=False)
            elif s.stars_count == 1:
                m.add_cyl(0.5, ey, sh_z + 2.6, 1.7, 1.2, 0.8, 5, MAT_TRIM, rx=-side * 12.0, smooth=False)
            else:
                for k in range(s.stars_count):
                    frac = (k + 0.5) / s.stars_count - 0.5
                    py_s = ey + side * (frac * 7.6)
                    m.add_cyl(0.5, py_s, sh_z + 2.6 - frac * 1.3, 0.85, 0.65, 0.65, 5, MAT_METAL, smooth=False)

    if s.lanyard:
        m.add_torus(ch_rx * 0.65, -sh_y * 0.65, 136.0, 7.5, 0.75, 14, 4, MAT_TRIM, ry=75.0, smooth=True)

    if s.ribbons_rows > 0:
        rz_base = 127.0
        for row in range(s.ribbons_rows):
            mat_r = MAT_TRIM if row % 2 == 0 else MAT_ACCENT
            m.add_box(ch_rx * 1.03, 6.4, rz_base + row * 1.5, 1.2, 8.2, 1.2, mat_r, ry=-6.0, smooth=False)
    if s.chest_emblem != "none":
        ez = 134.0 if s.ribbons_rows > 0 else 131.0
        ey = -6.0 if s.chest_emblem in ("swords", "falcon", "eagle") else 6.4
        m.add_box(ch_rx * 1.04, ey, ez, 1.2, 5.4 if s.chest_emblem == "wings" else 3.4, 2.2, MAT_METAL, ry=-6.0, smooth=False)

    if s.belt_style != "none":
        m.add_loft_z([
            (94.5, 12.2 * w_sc, 16.8 * w_sc, 0.3, MAT_LEATHER),
            (99.2, 12.0 * w_sc, 16.4 * w_sc, 0.3, MAT_LEATHER),
        ], segs=20, smooth=False)
        m.add_box(12.6 * w_sc, 0.0, 96.8, 1.6, 5.4, 4.6, MAT_METAL, smooth=False, bevel_w=0.2)
        if s.belt_style == "combat_holster":
            m.add_box(1.5, -17.5 * w_sc, 86.0, 8.2, 4.2, 15.0, MAT_LEATHER, smooth=False, bevel_w=0.6)

    return sh_y, sh_z


def build_arms_and_props(m: LeaderModeler, s: LeaderSpec, sh_y: float, sh_z: float) -> None:
    """Seamlessly blended tailored sleeves (NO protruding shoulder balls!) + natural elbows + hands."""
    arm_mat = MAT_PRIMARY
    l_elbow = (-1.8, sh_y + 4.4, 120.0)
    l_wrist = (3.8, sh_y + 3.2, 96.0)
    l_fwd = (0.28, -0.15, -0.95)
    l_palm = (0.0, -1.0, 0.0)
    l_hstyle = "relaxed"

    r_elbow = (-1.8, -(sh_y + 4.4), 120.0)
    r_wrist = (3.8, -(sh_y + 3.2), 96.0)
    r_fwd = (0.28, 0.15, -0.95)
    r_palm = (0.0, 1.0, 0.0)
    r_hstyle = "relaxed"

    p = s.pose
    if p == "orator_right_up":
        r_elbow = (4.0, -(sh_y + 3.2), 120.0)
        r_wrist = (19.5, -(sh_y - 2.0), 135.0)
        r_fwd = (0.85, 0.15, 0.50)
        r_palm = (-0.3, 0.9, 0.2)
        r_hstyle = "open_orator"
    elif p == "pointing_address":
        r_elbow = (8.0, -(sh_y + 1.5), 125.0)
        r_wrist = (28.0, -(sh_y - 5.0), 136.0)
        r_fwd = (0.94, 0.15, 0.30)
        r_palm = (0.0, 1.0, 0.0)
        r_hstyle = "point"
        l_elbow = (-1.0, sh_y + 3.8, 120.0)
        l_wrist = (11.5, 11.5, 101.0)
        l_fwd = (0.65, -0.65, -0.38)
        l_palm = (0.4, -0.8, 0.4)
    elif p in ("binoculars_command", "kp_inspect_binoc"):
        l_elbow = (4.0, sh_y + 4.0, 120.0)
        l_wrist = (18.5, 6.5, 139.0)
        l_fwd = (0.45, -0.65, 0.60)
        l_palm = (-0.5, -0.5, 0.7)
        l_hstyle = "grip"
        if p == "kp_inspect_binoc":
            r_elbow = (6.5, -(sh_y + 2.2), 126.0)
            r_wrist = (26.0, -(sh_y - 4.0), 137.0)
            r_fwd = (0.92, 0.18, 0.34)
            r_palm = (0.0, 1.0, 0.0)
            r_hstyle = "point"
        else:
            r_elbow = (2.0, -(sh_y + 3.5), 120.0)
            r_wrist = (13.0, -(sh_y - 4.5), 114.0)
            r_fwd = (0.85, 0.35, -0.35)
            r_palm = (0.2, 0.9, 0.3)
    elif p == "swagger_stick":
        if s.code == "IN":
            l_elbow = (-2.0, sh_y + 3.5, 119.0)
            l_wrist = (12.0, sh_y + 0.5, 118.0)
            l_fwd = (0.92, -0.25, -0.25)
            l_palm = (0.0, -1.0, 0.0)
            l_hstyle = "grip"
        else:
            r_elbow = (1.5, -(sh_y + 3.8), 119.0)
            r_wrist = (13.5, -(sh_y - 2.0), 109.0)
            r_fwd = (0.88, 0.25, -0.40)
            r_palm = (0.0, 1.0, 0.0)
            r_hstyle = "grip"
    elif p == "baton_marshal":
        r_elbow = (2.0, -(sh_y + 3.6), 120.0)
        r_wrist = (15.5, -(sh_y - 4.5), 114.0)
        r_fwd = (0.86, 0.35, -0.35)
        r_palm = (0.1, 0.95, 0.2)
        r_hstyle = "grip"
    elif p in ("tablet_staff", "frontline_radio"):
        l_elbow = (2.5, sh_y + 3.8, 120.0)
        l_wrist = (17.0, 7.5, 119.0)
        l_fwd = (0.75, -0.65, 0.12)
        l_palm = (-0.3, -0.3, 0.9)
        l_hstyle = "grip"
        if p == "frontline_radio":
            r_elbow = (4.5, -(sh_y + 3.2), 121.0)
            r_wrist = (16.5, -(sh_y - 5.5), 132.0)
            r_fwd = (0.75, 0.45, 0.45)
            r_palm = (-0.2, 0.9, 0.3)
            r_hstyle = "grip"
    elif p in ("field_briefing", "field_commander"):
        r_elbow = (1.0, -(sh_y + 3.8), 120.0)
        r_wrist = (12.5, -(sh_y - 1.5), 109.0)
        r_fwd = (0.80, 0.20, -0.55)
        r_palm = (0.0, 1.0, 0.0)

    r_arm = 5.8 if s.build_type != "lean" else 5.0
    for side, elbow, wrist, h_fwd, h_palm, h_style in (
        (1.0, l_elbow, l_wrist, l_fwd, l_palm, l_hstyle),
        (-1.0, r_elbow, r_wrist, r_fwd, r_palm, r_hstyle),
    ):
        # Seamless tailored shoulder sleeve buried cleanly inside chest/collarbone slope (NO protruding sphere!)
        sh_in = (0.4, side * (sh_y - 5.2), sh_z - 1.8)
        sh_cap = (0.4, side * (sh_y - 1.2), sh_z - 3.6)
        sh_deltoid = (0.2, side * (sh_y + 1.4), sh_z - 6.8)
        mid_up = tuple(0.5 * (sh_deltoid[i] + elbow[i]) for i in range(3))
        mid_lo = tuple(0.5 * (elbow[i] + wrist[i]) for i in range(3))
        m.add_spline_limb([
            (sh_in,      r_arm * 0.88, r_arm * 0.78, arm_mat),
            (sh_cap,     r_arm * 1.02, r_arm * 0.94, arm_mat),
            (sh_deltoid, r_arm * 1.00, r_arm * 0.96, arm_mat),
            (mid_up,     r_arm * 0.92, r_arm * 0.88, arm_mat),
            (elbow,      r_arm * 0.84, r_arm * 0.82, arm_mat),
            (mid_lo,     r_arm * 0.76, r_arm * 0.74, arm_mat),
            (wrist,      r_arm * 0.64, r_arm * 0.62, arm_mat),
        ], segs=20, smooth=True)

        if s.cuff_rings > 0:
            v_w = m.Vector(wrist)
            v_e = m.Vector(elbow)
            dir_u = (v_e - v_w).normalized()
            for r_i in range(s.cuff_rings):
                p0 = v_w + dir_u * (2.5 + r_i * 2.0)
                p1 = p0 + dir_u * 1.0
                m.add_strut(tuple(p0), tuple(p1), r_arm * 0.71, r_arm * 0.71, 12, MAT_METAL, smooth=False)

        m.add_sculpted_hand(wrist, h_fwd, h_palm, side, style=h_style, mat_idx=MAT_SKIN)

    if s.hand_prop == "binoculars":
        bx, by, bz = l_wrist[0] + 4.5, l_wrist[1] - 3.2, l_wrist[2] + 3.5
        for oy in (-2.6, 2.6):
            m.add_cyl(bx, by + oy, bz, 2.0, 2.4, 11.5, 12, MAT_LEATHER, ry=82.0, smooth=False)
            m.add_cyl(bx + 5.8, by + oy, bz + 0.8, 2.1, 2.1, 0.8, 12, MAT_OPTIC, ry=82.0, smooth=False)
        m.add_box(bx, by, bz, 5.0, 5.5, 2.2, MAT_LEATHER, smooth=False)
    elif s.hand_prop == "swagger_stick":
        if s.code == "IN":
            p0 = (l_wrist[0] - 24.0, l_wrist[1] + 1.5, l_wrist[2] + 6.0)
            p1 = (l_wrist[0] + 24.0, l_wrist[1] - 2.0, l_wrist[2] - 4.0)
            m.add_strut(p0, p1, 0.90, 0.60, 8, MAT_ACCENT, smooth=False)
            m.add_strut(p0, (p0[0] + 4.0, p0[1] - 0.3, p0[2] - 0.8), 1.0, 1.0, 8, MAT_METAL, smooth=False)
            m.add_strut((p1[0] - 4.0, p1[1] + 0.3, p1[2] + 0.8), p1, 0.72, 0.60, 8, MAT_METAL, smooth=False)
        else:
            p0 = (r_wrist[0] - 16.0, r_wrist[1], r_wrist[2] + 4.5)
            p1 = (r_wrist[0] + 30.0, r_wrist[1], r_wrist[2] - 7.5)
            m.add_strut(p0, p1, 0.85, 0.55, 8, MAT_ACCENT, smooth=False)
            m.add_strut(p0, (p0[0] + 3.5, p0[1], p0[2] - 0.8), 0.95, 0.95, 8, MAT_METAL, smooth=False)
    elif s.hand_prop == "marshal_baton":
        p0 = (r_wrist[0] - 10.0, r_wrist[1], r_wrist[2] + 3.0)
        p1 = (r_wrist[0] + 24.0, r_wrist[1] + 5.0, r_wrist[2] - 4.0)
        m.add_strut(p0, p1, 1.3, 1.15, 10, MAT_TRIM, smooth=False)
        m.add_strut(p0, (p0[0] + 3.8, p0[1] + 0.5, p0[2] - 0.8), 1.45, 1.45, 10, MAT_METAL, smooth=False)
        m.add_strut((p1[0] - 3.8, p1[1] - 0.5, p1[2] + 0.8), p1, 1.40, 1.40, 10, MAT_METAL, smooth=False)
    elif s.hand_prop == "field_tablet":
        tx, ty, tz = l_wrist[0] + 6.0, l_wrist[1] - 4.0, l_wrist[2] + 2.5
        m.add_box(tx, ty, tz, 13.0, 18.0, 1.4, MAT_LEATHER, ry=-32.0, rz=-15.0, smooth=False, bevel_w=0.3)
        m.add_box(tx + 0.4, ty, tz + 0.5, 11.2, 16.0, 0.6, MAT_OPTIC, ry=-32.0, rz=-15.0, smooth=False)
    elif s.hand_prop == "radio_handset":
        rx, ry, rz = r_wrist[0] + 3.5, r_wrist[1] + 1.5, r_wrist[2] + 3.5
        m.add_box(rx, ry, rz, 4.2, 3.2, 10.5, MAT_LEATHER, ry=-12.0, smooth=False, bevel_w=0.4)
        m.add_strut((rx, ry, rz + 5.0), (rx - 1.5, ry, rz + 17.0), 0.35, 0.18, 6, MAT_LEATHER, smooth=False)


# ==============================================================================
# All 22 Real-World Faction Leader Specifications (Authentic Regional Skin Tones)
# ==============================================================================
LEADER_SPECS: List[LeaderSpec] = [
    LeaderSpec(
        code="IR", leader_name="Mojtaba Khamenei", faction_title="Iran (Sayyid Clerical Command)",
        build_type="standard", body_style="robe_aba", pose="orator_right_up",
        headgear="turban_black", beard_style="full_beard", hair_style="covered", glasses="wire_round",
        collar_style="clerical",
        skin_rgb=(0.48, 0.33, 0.24), primary_rgb=(0.14, 0.11, 0.09), secondary_rgb=(0.10, 0.10, 0.11),
        hair_rgb=(0.14, 0.14, 0.15), headgear_rgb=(0.04, 0.04, 0.05), metal_rgb=(0.76, 0.78, 0.80),
    ),
    LeaderSpec(
        code="RS", leader_name="Sheikh Naim Qassem", faction_title="Hezbollah (Clerical Leadership)",
        build_type="standard", body_style="robe_aba", pose="calm_command",
        headgear="turban_white", beard_style="full_beard", hair_style="covered", glasses="rect_frame",
        collar_style="clerical",
        skin_rgb=(0.50, 0.35, 0.26), primary_rgb=(0.04, 0.04, 0.05), secondary_rgb=(0.40, 0.41, 0.43),
        hair_rgb=(0.82, 0.82, 0.84), headgear_rgb=(0.88, 0.88, 0.87), metal_rgb=(0.76, 0.78, 0.80),
    ),
    LeaderSpec(
        code="DW", leader_name="Abdul-Malik al-Houthi", faction_title="Ansarallah (Zaydi Command)",
        build_type="lean", body_style="robe_thobe", pose="pointing_address",
        headgear="yemeni_wrap", beard_style="trimmed_beard", hair_style="covered",
        collar_style="clerical", belt_style="jambiya",
        skin_rgb=(0.44, 0.30, 0.21), primary_rgb=(0.78, 0.72, 0.58), secondary_rgb=(0.76, 0.70, 0.56),
        trim_rgb=(0.35, 0.26, 0.14), metal_rgb=(0.82, 0.84, 0.86), hair_rgb=(0.06, 0.05, 0.05),
        headgear_rgb=(0.14, 0.36, 0.16), pattern_rgb=(0.52, 0.48, 0.24),
    ),
    LeaderSpec(
        code="RV", leader_name="Ahmad al-Hamidawi", faction_title="Kata'ib Hezbollah (PMF Field Cmd)",
        build_type="standard", body_style="tactical_rig", pose="field_briefing",
        headgear="none_hair", shoulder_drape="keffiyeh_bw", beard_style="trimmed_beard", hair_style="short_dark",
        collar_style="tactical_collar", belt_style="tactical_belt", hand_prop="radio_handset",
        skin_rgb=(0.46, 0.32, 0.23), primary_rgb=(0.24, 0.27, 0.18), secondary_rgb=(0.14, 0.15, 0.12),
        shirt_rgb=(0.86, 0.86, 0.85), headgear_band_rgb=(0.20, 0.21, 0.16), hair_rgb=(0.06, 0.05, 0.05),
    ),
    LeaderSpec(
        code="OB", leader_name="Khalil al-Hayya", faction_title="Hamas (Political-Military Command)",
        build_type="standard", body_style="suit", pose="diplomatic_stance",
        headgear="none_hair", shoulder_drape="keffiyeh_bw", beard_style="trimmed_beard", hair_style="short_grey",
        glasses="wire_round", collar_style="open_shirt",
        skin_rgb=(0.49, 0.34, 0.25), primary_rgb=(0.11, 0.12, 0.14), secondary_rgb=(0.11, 0.12, 0.14),
        shirt_rgb=(0.88, 0.88, 0.89), hair_rgb=(0.48, 0.48, 0.50), metal_rgb=(0.76, 0.78, 0.80),
    ),
    LeaderSpec(
        code="US", leader_name="Gen. Dan Caine", faction_title="USA (USAF 4-Star CJCS)",
        build_type="lean", body_style="dress_tunic", pose="binoculars_command",
        headgear="garrison_cap", hair_style="cropped_silver", collar_style="lapel_tie",
        stars_count=4, ribbons_rows=4, chest_emblem="wings", belt_style="dress_buckle", hand_prop="binoculars",
        skin_rgb=(0.56, 0.39, 0.30), primary_rgb=(0.08, 0.12, 0.24), secondary_rgb=(0.08, 0.12, 0.24),
        shirt_rgb=(0.62, 0.74, 0.88), trim_rgb=(0.06, 0.10, 0.22), metal_rgb=(0.84, 0.86, 0.88),
        hair_rgb=(0.56, 0.56, 0.58), headgear_rgb=(0.08, 0.12, 0.24), headgear_band_rgb=(0.14, 0.35, 0.65),
    ),
    LeaderSpec(
        code="GB", leader_name="ACM Sir Richard Knighton", faction_title="UK (RAF Air Chief Marshal)",
        build_type="standard", body_style="dress_tunic", pose="swagger_stick",
        headgear="peaked_cap_white", hair_style="covered", collar_style="lapel_tie",
        stars_count=0, ribbons_rows=3, chest_emblem="wings", cuff_rings=4, belt_style="dress_buckle",
        hand_prop="swagger_stick",
        skin_rgb=(0.57, 0.40, 0.31), primary_rgb=(0.21, 0.28, 0.38), secondary_rgb=(0.21, 0.28, 0.38),
        shirt_rgb=(0.76, 0.82, 0.88), trim_rgb=(0.05, 0.06, 0.09), metal_rgb=(0.88, 0.72, 0.24),
        headgear_rgb=(0.90, 0.90, 0.91), headgear_band_rgb=(0.08, 0.10, 0.16),
    ),
    LeaderSpec(
        code="FR", leader_name="Gen. Fabien Mandon", faction_title="France (Armee de l'Air 5-Star)",
        build_type="standard", body_style="dress_tunic", pose="tablet_staff",
        headgear="kepi_tall", hair_style="covered", collar_style="lapel_tie",
        stars_count=5, ribbons_rows=3, chest_emblem="wings", belt_style="dress_buckle", hand_prop="field_tablet",
        skin_rgb=(0.56, 0.39, 0.30), primary_rgb=(0.07, 0.10, 0.20), secondary_rgb=(0.07, 0.10, 0.20),
        shirt_rgb=(0.84, 0.86, 0.89), trim_rgb=(0.05, 0.07, 0.14), metal_rgb=(0.88, 0.72, 0.24),
        headgear_rgb=(0.07, 0.10, 0.20), headgear_band_rgb=(0.82, 0.66, 0.22),
    ),
    LeaderSpec(
        code="DE", leader_name="Gen. Carsten Breuer", faction_title="Germany (Bundeswehr 4-Star)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="beret_head", hair_style="cropped_silver", collar_style="stand_collar_tabs",
        stars_count=4, ribbons_rows=3, belt_style="dress_buckle",
        skin_rgb=(0.57, 0.40, 0.31), primary_rgb=(0.48, 0.47, 0.44), secondary_rgb=(0.14, 0.15, 0.17),
        trim_rgb=(0.74, 0.10, 0.10), metal_rgb=(0.86, 0.72, 0.26), hair_rgb=(0.60, 0.60, 0.62),
        headgear_rgb=(0.10, 0.12, 0.16), headgear_band_rgb=(0.16, 0.28, 0.56),
    ),
    LeaderSpec(
        code="IL", leader_name="Lt. Gen. Eyal Zamir", faction_title="Israel (IDF Rav-Aluf Field Dress)",
        build_type="broad", body_style="open_shirt", pose="field_commander",
        headgear="beret_epaulet", hair_style="cropped_silver", collar_style="open_shirt",
        stars_count=3, ribbons_rows=2, belt_style="combat_holster",
        skin_rgb=(0.52, 0.36, 0.27), primary_rgb=(0.24, 0.27, 0.18), secondary_rgb=(0.22, 0.25, 0.17),
        shirt_rgb=(0.24, 0.27, 0.18), hair_rgb=(0.56, 0.56, 0.58), metal_rgb=(0.84, 0.86, 0.88),
        headgear_rgb=(0.04, 0.04, 0.05), headgear_band_rgb=(0.14, 0.32, 0.58),
    ),
    LeaderSpec(
        code="UA", leader_name="Gen. Mykhailo Drapatyi", faction_title="Ukraine (ZSU Frontline Cmd)",
        build_type="standard", body_style="tactical_rig", pose="frontline_radio",
        headgear="watch_cap_headset", beard_style="trimmed_beard", hair_style="covered",
        collar_style="tactical_collar", chest_emblem="trident", belt_style="tactical_belt", hand_prop="field_tablet",
        skin_rgb=(0.55, 0.39, 0.30), primary_rgb=(0.24, 0.26, 0.17), secondary_rgb=(0.12, 0.13, 0.11),
        metal_rgb=(0.88, 0.72, 0.20), hair_rgb=(0.12, 0.10, 0.09),
        headgear_rgb=(0.08, 0.09, 0.09), headgear_band_rgb=(0.22, 0.24, 0.16),
    ),
    LeaderSpec(
        code="RU", leader_name="Gen. Valery Gerasimov", faction_title="Russia (Army General)",
        build_type="broad", body_style="dress_tunic", pose="calm_command",
        headgear="furazhka_tall", hair_style="covered", collar_style="stand_collar_tabs",
        stars_count=1, ribbons_rows=4, belt_style="dress_buckle",
        skin_rgb=(0.56, 0.40, 0.31), primary_rgb=(0.15, 0.24, 0.21), secondary_rgb=(0.13, 0.21, 0.19),
        trim_rgb=(0.74, 0.10, 0.10), metal_rgb=(0.88, 0.72, 0.22),
        headgear_rgb=(0.15, 0.24, 0.21), headgear_band_rgb=(0.14, 0.26, 0.56),
    ),
    LeaderSpec(
        code="CN", leader_name="Gen. Zhang Shengmin", faction_title="China (PLA 3-Star General)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="peaked_wide", hair_style="covered", collar_style="lapel_tie",
        stars_count=3, ribbons_rows=4, belt_style="dress_buckle",
        skin_rgb=(0.56, 0.41, 0.29), primary_rgb=(0.11, 0.18, 0.13), secondary_rgb=(0.11, 0.18, 0.13),
        shirt_rgb=(0.78, 0.80, 0.78), trim_rgb=(0.72, 0.10, 0.10), metal_rgb=(0.88, 0.72, 0.22),
        headgear_rgb=(0.11, 0.18, 0.13), headgear_band_rgb=(0.12, 0.34, 0.56),
    ),
    LeaderSpec(
        code="KP", leader_name="Kim Jong Un", faction_title="DPRK (Supreme Leader)",
        build_type="stocky", body_style="dress_tunic", pose="kp_inspect_binoc",
        headgear="none_hair", hair_style="trapezoid_kp", glasses="horn_rimmed",
        collar_style="mandarin_mao", hand_prop="binoculars",
        skin_rgb=(0.57, 0.42, 0.30), primary_rgb=(0.06, 0.06, 0.07), secondary_rgb=(0.06, 0.06, 0.07),
        hair_rgb=(0.03, 0.03, 0.04), leather_rgb=(0.04, 0.04, 0.05),
    ),
    LeaderSpec(
        code="IN", leader_name="Gen. N. S. Raja Subramani", faction_title="India (Army 4-Star General)",
        build_type="standard", body_style="dress_tunic", pose="swagger_stick",
        headgear="peaked_std", beard_style="mustache", hair_style="covered",
        collar_style="stand_collar_tabs", stars_count=4, ribbons_rows=3, lanyard=True,
        belt_style="dress_buckle", hand_prop="swagger_stick",
        skin_rgb=(0.40, 0.26, 0.18), primary_rgb=(0.19, 0.24, 0.15), secondary_rgb=(0.19, 0.24, 0.15),
        trim_rgb=(0.76, 0.10, 0.10), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.06, 0.05, 0.05),
        headgear_rgb=(0.13, 0.19, 0.11), headgear_band_rgb=(0.24, 0.14, 0.08),
    ),
    LeaderSpec(
        code="JP", leader_name="Gen. Hiroaki Uchikura", faction_title="Japan (JASDF Joint Staff Chief)",
        build_type="lean", body_style="dress_tunic", pose="calm_command",
        headgear="peaked_std", hair_style="covered", collar_style="lapel_tie",
        ribbons_rows=3, chest_emblem="wings", cuff_rings=4, belt_style="dress_buckle",
        skin_rgb=(0.56, 0.41, 0.29), primary_rgb=(0.06, 0.09, 0.18), secondary_rgb=(0.06, 0.09, 0.18),
        shirt_rgb=(0.88, 0.89, 0.90), trim_rgb=(0.06, 0.09, 0.18), metal_rgb=(0.88, 0.72, 0.22),
        headgear_rgb=(0.06, 0.09, 0.18), headgear_band_rgb=(0.14, 0.28, 0.56),
    ),
    LeaderSpec(
        code="KR", leader_name="Gen. Jin Yong-seung", faction_title="ROK (JCS 4-Star Chairman)",
        build_type="standard", body_style="dress_tunic", pose="binoculars_command",
        headgear="peaked_std", hair_style="covered", collar_style="lapel_tie",
        stars_count=4, ribbons_rows=3, chest_emblem="wings", belt_style="dress_buckle", hand_prop="binoculars",
        skin_rgb=(0.56, 0.41, 0.29), primary_rgb=(0.09, 0.14, 0.25), secondary_rgb=(0.09, 0.14, 0.25),
        shirt_rgb=(0.76, 0.82, 0.88), trim_rgb=(0.07, 0.11, 0.20), metal_rgb=(0.88, 0.72, 0.22),
        headgear_rgb=(0.09, 0.14, 0.25), headgear_band_rgb=(0.12, 0.36, 0.62),
    ),
    LeaderSpec(
        code="PK", leader_name="Field Marshal Asim Munir", faction_title="Pakistan (Army Field Marshal)",
        build_type="standard", body_style="dress_tunic", pose="baton_marshal",
        headgear="peaked_std", beard_style="trimmed_beard", hair_style="covered",
        collar_style="stand_collar_tabs", stars_count=99, ribbons_rows=4, belt_style="dress_buckle",
        hand_prop="marshal_baton",
        skin_rgb=(0.43, 0.29, 0.20), primary_rgb=(0.30, 0.29, 0.20), secondary_rgb=(0.28, 0.27, 0.19),
        trim_rgb=(0.72, 0.10, 0.12), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.09, 0.08, 0.08),
        headgear_rgb=(0.13, 0.22, 0.14), headgear_band_rgb=(0.16, 0.38, 0.22),
    ),
    LeaderSpec(
        code="SA", leader_name="Gen. Fayyad al-Ruwaili", faction_title="Saudi Arabia (Armed Forces Chief)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="shumagh_iqal", beard_style="gulf_beard", hair_style="covered",
        collar_style="stand_collar_tabs", stars_count=4, ribbons_rows=3, chest_emblem="swords",
        belt_style="dress_buckle",
        skin_rgb=(0.47, 0.33, 0.24), primary_rgb=(0.48, 0.42, 0.30), secondary_rgb=(0.45, 0.39, 0.28),
        trim_rgb=(0.14, 0.32, 0.16), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.12, 0.11, 0.11),
        headgear_rgb=(0.88, 0.88, 0.87), pattern_rgb=(0.68, 0.08, 0.09), headgear_band_rgb=(0.14, 0.38, 0.20),
    ),
    LeaderSpec(
        code="AE", leader_name="Lt. Gen. Issa Saif Al Mazrouei", faction_title="UAE (Armed Forces Chief)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="ghutra_iqal", beard_style="gulf_beard", hair_style="covered",
        collar_style="stand_collar_tabs", stars_count=3, ribbons_rows=3, chest_emblem="falcon",
        belt_style="dress_buckle",
        skin_rgb=(0.46, 0.32, 0.23), primary_rgb=(0.44, 0.40, 0.30), secondary_rgb=(0.42, 0.38, 0.28),
        trim_rgb=(0.58, 0.12, 0.12), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.07, 0.06, 0.06),
        headgear_rgb=(0.90, 0.90, 0.90), pattern_rgb=(0.90, 0.90, 0.90), headgear_band_rgb=(0.14, 0.35, 0.56),
    ),
    LeaderSpec(
        code="TR", leader_name="Gen. Selcuk Bayraktaroglu", faction_title="Turkey (TSK Orgeneral)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="peaked_tall", hair_style="cropped_silver", collar_style="stand_collar_tabs",
        stars_count=4, ribbons_rows=3, belt_style="dress_buckle",
        skin_rgb=(0.52, 0.36, 0.27), primary_rgb=(0.24, 0.26, 0.21), secondary_rgb=(0.24, 0.26, 0.21),
        trim_rgb=(0.82, 0.66, 0.22), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.56, 0.56, 0.58),
        headgear_rgb=(0.24, 0.26, 0.21), headgear_band_rgb=(0.16, 0.36, 0.24),
    ),
    LeaderSpec(
        code="EG", leader_name="Lt. Gen. Ahmed Khalifa", faction_title="Egypt (Armed Forces Chief)",
        build_type="standard", body_style="dress_tunic", pose="calm_command",
        headgear="peaked_tall", beard_style="mustache", hair_style="covered",
        collar_style="stand_collar_tabs", stars_count=3, ribbons_rows=3, chest_emblem="eagle",
        belt_style="dress_buckle",
        skin_rgb=(0.46, 0.32, 0.23), primary_rgb=(0.52, 0.47, 0.35), secondary_rgb=(0.48, 0.44, 0.33),
        trim_rgb=(0.74, 0.10, 0.10), metal_rgb=(0.88, 0.72, 0.22), hair_rgb=(0.08, 0.07, 0.07),
        headgear_rgb=(0.26, 0.27, 0.19), headgear_band_rgb=(0.18, 0.32, 0.52),
    ),
]


def build_leader_object(bpy, bmesh, Euler, Matrix, Vector, s: LeaderSpec, name_override: Optional[str] = None):
    mats, mat_meta = build_leader_materials(bpy, s)
    m = LeaderModeler(bmesh, Euler, Matrix, Vector)

    sh_y, sh_z = build_torso_and_lower(m, s)
    build_arms_and_props(m, s, sh_y, sh_z)

    head_yaw = 4.0 if s.pose in ("orator_right_up", "pointing_address", "kp_inspect_binoc") else 0.0
    head_pitch = -3.0 if s.pose == "frontline_radio" else 0.0
    build_sculpted_head_and_face(m, s, head_cx=1.0, head_cz=166.0, head_yaw_deg=head_yaw, head_pitch_deg=head_pitch)
    build_headgear(m, s, head_cx=1.0, head_cz=166.0)

    min_z = min(v.co.z for v in m.bm.verts)
    if abs(min_z) > 1e-4:
        for v in m.bm.verts:
            v.co.z -= min_z

    obj_name = name_override or f"SM_WW3_Leader_{s.code}"
    obj = m.finalize(bpy, obj_name, mats, tile_cm=100.0)
    return obj, mat_meta


# ==============================================================================
# Multi-Leader Studio Contact Sheet Renderer (4 Sheets covering all 22 Leaders)
# ==============================================================================
def render_contact_sheet(
    bpy, bmesh, Euler, Matrix, Vector,
    specs_batch: Sequence[LeaderSpec],
    png_path: Path,
    sheet_title: str,
) -> None:
    _clear_scene(bpy)
    png_path.parent.mkdir(parents=True, exist_ok=True)

    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 1920
    scene.render.resolution_y = 840
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.filepath = str(png_path)
    scene.view_settings.view_transform = (
        "AgX" if "AgX" in [i.identifier for i in scene.view_settings.bl_rna.properties["view_transform"].enum_items]
        else "Standard"
    )
    scene.view_settings.exposure = -0.25

    world = bpy.data.worlds.new("ContactSheetWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.055, 0.062, 0.078, 1.0)
        bg.inputs["Strength"].default_value = 0.55

    n = len(specs_batch)
    spacing = 0.92
    y_start = -0.5 * (n - 1) * spacing

    bpy.ops.mesh.primitive_plane_add(size=14.0, location=(0.0, 0.0, 0.0))
    floor = bpy.context.active_object
    fmat = bpy.data.materials.new("StageFloor")
    fmat.use_nodes = True
    fbsdf = fmat.node_tree.nodes.get("Principled BSDF")
    if fbsdf:
        fbsdf.inputs["Base Color"].default_value = (0.08, 0.09, 0.11, 1.0)
        fbsdf.inputs["Roughness"].default_value = 0.85
    floor.data.materials.append(fmat)

    label_mat = bpy.data.materials.new("LabelMat")
    label_mat.use_nodes = True
    lbsdf = label_mat.node_tree.nodes.get("Principled BSDF")
    if lbsdf:
        lbsdf.inputs["Base Color"].default_value = (0.92, 0.94, 0.96, 1.0)
        lbsdf.inputs["Emission Color"].default_value = (0.92, 0.94, 0.96, 1.0)
        lbsdf.inputs["Emission Strength"].default_value = 0.85

    for idx, s in enumerate(specs_batch):
        py = y_start + idx * spacing
        obj, _ = build_leader_object(bpy, bmesh, Euler, Matrix, Vector, s, name_override=f"Preview_{s.code}")
        obj.location = (0.0, py, 0.0)
        obj.rotation_euler = (0.0, 0.0, math.radians(-20.0))

        txt_data = bpy.data.curves.new(name=f"Lbl_{s.code}", type="FONT")
        txt_data.body = f"{s.code}"
        txt_data.align_x = "CENTER"
        txt_data.size = 0.14
        txt_data.extrude = 0.005
        txt_obj = bpy.data.objects.new(f"Lbl_{s.code}", txt_data)
        bpy.context.collection.objects.link(txt_obj)
        txt_obj.location = (0.48, py, 0.015)
        txt_obj.rotation_euler = (math.radians(75.0), 0.0, math.radians(90.0))
        txt_obj.data.materials.append(label_mat)

    center = Vector((0.0, 0.0, 0.95))

    def add_area(name: str, loc: Vector, energy: float, color: Tuple[float, float, float], size: float):
        ldata = bpy.data.lights.new(name=name, type="AREA")
        ldata.energy = energy
        ldata.color = color
        ldata.size = size
        lobj = bpy.data.objects.new(name, ldata)
        bpy.context.collection.objects.link(lobj)
        lobj.location = loc
        lobj.rotation_euler = (center - loc).normalized().to_track_quat("-Z", "Y").to_euler()

    add_area("KeyLight",  Vector((4.8, -2.6, 3.6)), energy=520.0, color=(1.0, 0.97, 0.93), size=3.5)
    add_area("FillLight", Vector((4.2,  3.2, 2.2)), energy=240.0, color=(0.80, 0.88, 1.0), size=4.0)
    add_area("RimLight",  Vector((-3.8, 0.0, 3.4)), energy=380.0, color=(0.95, 0.98, 1.0), size=4.5)

    cam_data = bpy.data.cameras.new("SheetCam")
    cam_data.lens = 42.0
    cam_data.clip_start = 0.05
    cam_data.clip_end = 200.0
    cam_obj = bpy.data.objects.new("SheetCam", cam_data)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj

    span_y = max(3.8, n * spacing + 0.5)
    cam_dist = span_y * 1.12
    cam_obj.location = Vector((cam_dist, 0.0, 1.38))
    cam_obj.rotation_euler = (Vector((0.0, 0.0, 0.93)) - cam_obj.location).normalized().to_track_quat("-Z", "Y").to_euler()

    bpy.ops.render.render(write_still=True)


# ==============================================================================
# Main Pipeline Execution
# ==============================================================================
def build_all(glb_dir: Path, preview_dir: Path, manifest_path: Path, skip_renders: bool = False) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    results: List[Dict[str, object]] = []
    for s in LEADER_SPECS:
        _clear_scene(bpy)
        obj, mat_meta = build_leader_object(bpy, bmesh, Euler, Matrix, Vector, s)
        stem = f"SM_WW3_Leader_{s.code}"
        out_path = glb_dir / f"{stem}.glb"
        size_bytes = export_glb(bpy, obj, out_path)

        corners = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
        bmin = [round(min(c[i] for c in corners), 3) for i in range(3)]
        bmax = [round(max(c[i] for c in corners), 3) for i in range(3)]
        dims = [round(bmax[i] - bmin[i], 3) for i in range(3)]
        verts = len(obj.data.vertices)
        faces = len(obj.data.polygons)

        info = {
            "name": stem,
            "nation_code": s.code,
            "leader_name": s.leader_name,
            "faction_title": s.faction_title,
            "glb_path": str(out_path),
            "bytes": size_bytes,
            "verts": verts,
            "faces": faces,
            "bounds_min_m": bmin,
            "bounds_max_m": bmax,
            "dims_m": dims,
            "materials": mat_meta,
            "uv_layers": [u.name for u in obj.data.uv_layers],
        }
        results.append(info)
        print(
            f"  [OK] {stem}.glb ({size_bytes} B, {verts}v/{faces}f, "
            f"dims={dims}m, z=[{bmin[2]}, {bmax[2]}]) — {s.leader_name}"
        )

    sheets_meta: List[Dict[str, object]] = []
    if not skip_renders:
        batches = [
            ("leaders_sheet_1.png", LEADER_SPECS[0:6],  "Sheet 1: IR, RS, DW, RV, OB, US"),
            ("leaders_sheet_2.png", LEADER_SPECS[6:12], "Sheet 2: GB, FR, DE, IL, UA, RU"),
            ("leaders_sheet_3.png", LEADER_SPECS[12:17],"Sheet 3: CN, KP, IN, JP, KR"),
            ("leaders_sheet_4.png", LEADER_SPECS[17:22],"Sheet 4: PK, SA, AE, TR, EG"),
        ]
        for fname, batch, title in batches:
            spng = preview_dir / fname
            render_contact_sheet(bpy, bmesh, Euler, Matrix, Vector, batch, spng, title)
            sheets_meta.append({
                "file": str(spng),
                "title": title,
                "leaders": [x.code for x in batch],
                "bytes": spng.stat().st_size if spng.is_file() else 0,
            })
            print(f"  [SHEET] {spng} ({sheets_meta[-1]['bytes']} B)")

    too_small = [r for r in results if int(r["bytes"]) <= 2048]
    out_of_vrange = [r for r in results if not (2800 <= int(r["verts"]) <= 4200)]
    elapsed = round(time.perf_counter() - t0, 2)
    v_counts = [int(r["verts"]) for r in results]

    report = {
        "status": "OK" if len(results) == 22 and not too_small and not out_of_vrange else "WARN",
        "count": len(results),
        "glb_dir": str(glb_dir),
        "preview_dir": str(preview_dir),
        "preview_sheets": sheets_meta,
        "vert_min": min(v_counts),
        "vert_max": max(v_counts),
        "out_of_vert_budget": [{"name": r["name"], "verts": r["verts"]} for r in out_of_vrange],
        "elapsed_sec": elapsed,
        "assets": results,
    }
    manifest_path.parent.mkdir(parents=True, exist_ok=True)
    manifest_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"[Wave5Leaders] Built {len(results)}/22 GLBs + {len(sheets_meta)} sheets in {elapsed}s "
        f"(verts {report['vert_min']}..{report['vert_max']}) -> {manifest_path}"
    )
    if len(results) != 22 or too_small:
        raise RuntimeError(f"Wave5 leader export failed: too_small={too_small}")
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
