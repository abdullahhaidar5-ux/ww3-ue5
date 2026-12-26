#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Procedural Bloc, Town, Infantry, Unit & Tree GLB Generator
==================================================================================================
Generates 78 distinct, multi-material hard-surface military & organic 3D PBR `.glb` assets:
  - 60 Bloc Buildings: <out_dir>/Blocs/{West,East,Axis,Pac}/SM_WW3_{W,E,M,P}_{bkey}.glb
  -  3 Town Hubs:      <out_dir>/Towns/SM_WW3_Town_{T1_Outpost,T2_Logistics,T3_RegionalHub}.glb
  -  5 Infantry Roles: <out_dir>/Infantry/SM_WW3_Inf_{Rifleman,ATGM,Sniper,Engineer,Commander}.glb
  -  6 Unit Models:    <out_dir>/Units/SM_WW3_Unit_{HeavyMBT,Gunboat,Frigate,Submarine_W,Submarine_E,Technical}.glb
  -  4 Theater Trees:  <out_dir>/Environment/SM_WW3_Env_Tree_{Pine,Oak,Cypress,Olive}.glb
  - Summary JSON:      <out_dir>/w5_blender_assets_report.json

Usage:
  blender --background --python Tools/ww3_asset_pipeline/blender_build_bloc_assets.py -- ^
      --out-dir C:\\WW3_Build\\_Staging\\Converted\\Wave5
"""

from __future__ import annotations

import argparse
import json
import math
import sys
import time
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Wave5")

BUILDING_KEYS: Tuple[str, ...] = (
    "hq", "barracks", "factory", "gen", "airfield",
    "turret", "sam", "uplink", "radio", "depot",
    "econ", "shipyard", "coast", "tunnel", "fort",
)

BLOCS: Tuple[Tuple[str, str], ...] = (
    ("West", "W"),
    ("East", "E"),
    ("Axis", "M"),
    ("Pac", "P"),
)

# Material slot definitions: (name, rgba, metallic, roughness, specular)
MatSpec = Tuple[str, Tuple[float, float, float, float], float, float, float]

BLOC_PALETTES: Dict[str, List[MatSpec]] = {
    "W": [
        ("M_W_Concrete",  (0.37, 0.39, 0.40, 1.0), 0.02, 0.84, 0.35),  # 0: Slate NATO concrete
        ("M_W_Armor",     (0.24, 0.29, 0.21, 1.0), 0.14, 0.64, 0.45),  # 1: Olive-drab composite armor
        ("M_W_Gunmetal",  (0.12, 0.13, 0.15, 1.0), 0.82, 0.40, 0.55),  # 2: Dark gunmetal steel
        ("M_W_Optic",     (0.72, 0.76, 0.80, 1.0), 0.20, 0.24, 0.65),  # 3: Geodesic radome / glass
        ("M_W_Trim",      (0.68, 0.48, 0.13, 1.0), 0.18, 0.48, 0.50),  # 4: NATO hazard amber
    ],
    "E": [
        ("M_E_Concrete",  (0.34, 0.35, 0.33, 1.0), 0.02, 0.88, 0.30),  # 0: Brutalist Soviet concrete
        ("M_E_Armor",     (0.20, 0.25, 0.20, 1.0), 0.22, 0.62, 0.45),  # 1: Dark forest-grey armor
        ("M_E_Gunmetal",  (0.14, 0.15, 0.17, 1.0), 0.85, 0.38, 0.58),  # 2: Heavy forged steel
        ("M_E_Optic",     (0.10, 0.16, 0.20, 1.0), 0.30, 0.18, 0.75),  # 3: Deep optics / dark glass
        ("M_E_Trim",      (0.49, 0.15, 0.13, 1.0), 0.15, 0.56, 0.45),  # 4: Rust / crimson star trim
    ],
    "M": [
        ("M_M_Sandstone", (0.58, 0.49, 0.36, 1.0), 0.00, 0.88, 0.25),  # 0: Fortified sandstone / adobe
        ("M_M_Concrete",  (0.47, 0.43, 0.37, 1.0), 0.02, 0.84, 0.32),  # 1: Desert concrete
        ("M_M_Gunmetal",  (0.14, 0.13, 0.12, 1.0), 0.76, 0.44, 0.52),  # 2: Dark forged iron
        ("M_M_Sandbag",   (0.44, 0.39, 0.30, 1.0), 0.00, 0.94, 0.20),  # 3: Sandbag / hessian cloth
        ("M_M_Trim",      (0.34, 0.33, 0.20, 1.0), 0.25, 0.52, 0.45),  # 4: Brass / olive accent
    ],
    "P": [
        ("M_P_Composite", (0.50, 0.54, 0.58, 1.0), 0.16, 0.52, 0.50),  # 0: Light maritime composite
        ("M_P_Naval",     (0.24, 0.29, 0.34, 1.0), 0.38, 0.48, 0.52),  # 1: Naval slate-steel
        ("M_P_Gunmetal",  (0.11, 0.13, 0.16, 1.0), 0.86, 0.34, 0.60),  # 2: Deep gunmetal
        ("M_P_Array",     (0.12, 0.28, 0.40, 1.0), 0.48, 0.18, 0.80),  # 3: Phased-array / solar blue
        ("M_P_Trim",      (0.76, 0.38, 0.12, 1.0), 0.18, 0.44, 0.50),  # 4: Maritime safety orange
    ],
}

SHARED_INFANTRY_MATS: List[MatSpec] = [
    ("M_Inf_Uniform", (0.22, 0.25, 0.18, 1.0), 0.02, 0.82, 0.30),  # 0: Combat fatigues
    ("M_Inf_Armor",   (0.17, 0.19, 0.15, 1.0), 0.10, 0.68, 0.40),  # 1: Plate carrier / helmet
    ("M_Inf_Gear",    (0.10, 0.10, 0.11, 1.0), 0.72, 0.42, 0.55),  # 2: Weapon / boots / optics
    ("M_Inf_Skin",    (0.56, 0.42, 0.33, 1.0), 0.00, 0.72, 0.30),  # 3: Face / hands
    ("M_Inf_Accent",  (0.52, 0.45, 0.24, 1.0), 0.20, 0.52, 0.45),  # 4: Unit insignia / goggles
]

SHARED_UNIT_MATS: List[MatSpec] = [
    ("M_Unit_Hull",    (0.24, 0.27, 0.21, 1.0), 0.28, 0.58, 0.45),  # 0: Olive / tactical hull
    ("M_Unit_Naval",   (0.30, 0.34, 0.38, 1.0), 0.36, 0.48, 0.52),  # 1: Naval haze grey
    ("M_Unit_Steel",   (0.11, 0.12, 0.13, 1.0), 0.86, 0.38, 0.58),  # 2: Tracks / barrels / gunmetal
    ("M_Unit_Rubber",  (0.08, 0.08, 0.09, 1.0), 0.02, 0.88, 0.25),  # 3: Tires / pads / dark hull
    ("M_Unit_Optic",   (0.14, 0.32, 0.44, 1.0), 0.40, 0.16, 0.80),  # 4: Periscope / bridge glass
]

TREE_MATS: List[MatSpec] = [
    ("M_Tree_Bark",     (0.24, 0.17, 0.12, 1.0), 0.00, 0.92, 0.20),  # 0: Trunk bark
    ("M_Tree_FoliageA", (0.14, 0.27, 0.11, 1.0), 0.00, 0.84, 0.22),  # 1: Deep foliage
    ("M_Tree_FoliageB", (0.20, 0.34, 0.15, 1.0), 0.00, 0.80, 0.25),  # 2: Sunlit crown
    ("M_Tree_Olive",    (0.28, 0.34, 0.22, 1.0), 0.00, 0.82, 0.24),  # 3: Silvery olive leaf
]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]
    parser = argparse.ArgumentParser(description="Build 78 Wave 5 GLB assets in Blender 5.3.1.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Root staging output directory.")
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


def _create_pbr_materials(bpy, specs: Sequence[MatSpec]) -> List:
    mats = []
    for name, rgba, metallic, roughness, specular in specs:
        mat = bpy.data.materials.new(name=name)
        mat.use_nodes = True
        nt = mat.node_tree
        bsdf = None
        for node in nt.nodes:
            if node.type == "BSDF_PRINCIPLED":
                bsdf = node
                break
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


class BMeshBuilder:
    """Fast procedural bmesh assembler authoring in centimeters, exported in meters (0.01x)."""

    def __init__(self, bmesh, Euler, Matrix, Vector):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.Vector = Vector
        self.bm = bmesh.new()

    def _transform_and_tag(self, geom_verts, mat_idx: int, mat_xform, smooth: bool) -> None:
        if mat_xform is not None:
            self.bmesh.ops.transform(self.bm, matrix=mat_xform, verts=geom_verts)
        vset = set(geom_verts)
        for f in self.bm.faces:
            if all(v in vset for v in f.verts):
                f.material_index = mat_idx
                f.smooth = smooth

    def _xform(self, cx: float, cy: float, cz: float, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0):
        rot = self.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
        return self.Matrix.Translation((cx, cy, cz)) @ rot

    def add_box(
        self, cx: float, cy: float, cz: float, sx: float, sy: float, sz: float,
        mat_idx: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        verts = res["verts"]
        scale = self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._transform_and_tag(verts, mat_idx, self._xform(cx, cy, cz, rx, ry, rz) @ scale, smooth)

    def add_frustum(
        self, cx: float, cy: float, z_bot: float,
        sx_bot: float, sy_bot: float, sx_top: float, sy_top: float, height: float,
        mat_idx: int = 0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        hx0, hy0 = sx_bot * 0.5, sy_bot * 0.5
        hx1, hy1 = sx_top * 0.5, sy_top * 0.5
        coords = [
            (-hx0, -hy0, 0.0), (hx0, -hy0, 0.0), (hx0, hy0, 0.0), (-hx0, hy0, 0.0),
            (-hx1, -hy1, height), (hx1, -hy1, height), (hx1, hy1, height), (-hx1, hy1, height),
        ]
        verts = [self.bm.verts.new(c) for c in coords]
        faces = [
            (0, 3, 2, 1), (4, 5, 6, 7),
            (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7),
        ]
        for idxs in faces:
            f = self.bm.faces.new([verts[i] for i in idxs])
            f.material_index = mat_idx
            f.smooth = smooth
        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_bot, rz=rz), verts=verts)

    def add_prism(
        self, cx: float, cy: float, z_bot: float,
        sides: int, r_bot: float, r_top: float, height: float,
        mat_idx: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(3, sides),
            radius1=r_bot, radius2=r_top, depth=height,
        )
        verts = res["verts"]
        xform = self._xform(cx, cy, z_bot + height * 0.5, rx, ry, rz)
        self._transform_and_tag(verts, mat_idx, xform, smooth)

    def add_cylinder(
        self, cx: float, cy: float, cz: float,
        r_bot: float, r_top: float, length: float, segs: int = 12,
        mat_idx: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
            radius1=r_bot, radius2=r_top, depth=length,
        )
        verts = res["verts"]
        self._transform_and_tag(verts, mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def add_arch(
        self, cx: float, cy: float, z_base: float,
        length_x: float, width_y: float, height_z: float, segs: int = 10,
        mat_idx: int = 0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        hx = length_x * 0.5
        hy = width_y * 0.5
        profile = [(-hy, 0.0)]
        for i in range(segs + 1):
            a = math.pi * (1.0 - i / segs)
            profile.append((math.cos(a) * hy, math.sin(a) * height_z))
        profile.append((hy, 0.0))

        front_verts = [self.bm.verts.new((hx, py, pz)) for py, pz in profile]
        back_verts = [self.bm.verts.new((-hx, py, pz)) for py, pz in profile]
        all_v = front_verts + back_verts

        f_front = self.bm.faces.new(front_verts)
        f_front.material_index = mat_idx
        f_front.smooth = False
        f_back = self.bm.faces.new(list(reversed(back_verts)))
        f_back.material_index = mat_idx
        f_back.smooth = False

        n = len(profile)
        for i in range(n):
            j = (i + 1) % n
            f = self.bm.faces.new([front_verts[i], back_verts[i], back_verts[j], front_verts[j]])
            f.material_index = mat_idx
            f.smooth = smooth and (1 <= i < n - 2)

        self.bmesh.ops.transform(self.bm, matrix=self._xform(cx, cy, z_base, rz=rz), verts=all_v)

    def add_dome(
        self, cx: float, cy: float, z_base: float,
        radius: float, segs: int = 14, rings: int = 6,
        mat_idx: int = 0, z_scale: float = 1.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_uvsphere(
            self.bm, u_segments=segs, v_segments=rings * 2, radius=radius,
        )
        verts = res["verts"]
        # Flatten bottom half into hemisphere at z=0
        for v in verts:
            if v.co.z < 0.0:
                v.co.z = 0.0
            else:
                v.co.z *= z_scale
        self._transform_and_tag(verts, mat_idx, self.Matrix.Translation((cx, cy, z_base)), smooth)
        self.bmesh.ops.remove_doubles(self.bm, verts=verts, dist=0.2)

    def add_icosphere(
        self, cx: float, cy: float, cz: float,
        radius: float, subdiv: int = 2, mat_idx: int = 0,
        sx: float = 1.0, sy: float = 1.0, sz: float = 1.0,
        jitter: float = 0.0, seed: int = 0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_icosphere(self.bm, subdivisions=subdiv, radius=radius)
        verts = res["verts"]
        for idx, v in enumerate(verts):
            if jitter > 0.0:
                h = math.sin((idx + 1) * 12.9898 + seed * 78.233) * 43758.5453
                f = (h - math.floor(h)) * 2.0 - 1.0
                v.co *= (1.0 + jitter * f)
            v.co.x *= sx
            v.co.y *= sy
            v.co.z *= sz
        self._transform_and_tag(verts, mat_idx, self.Matrix.Translation((cx, cy, cz)), smooth)

    def add_strut(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float],
        radius: float, mat_idx: int = 2, segs: int = 6,
    ) -> None:
        v0 = self.Vector(p0)
        v1 = self.Vector(p1)
        diff = v1 - v0
        length = diff.length
        if length < 1.0:
            return
        mid = (v0 + v1) * 0.5
        quat = self.Vector((0.0, 0.0, 1.0)).rotation_difference(diff.normalized())
        xform = self.Matrix.Translation(mid) @ quat.to_matrix().to_4x4()
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=segs,
            radius1=radius, radius2=radius, depth=length,
        )
        self._transform_and_tag(res["verts"], mat_idx, xform, False)

    def add_lattice_tower(
        self, cx: float, cy: float, z0: float, z1: float,
        r_bot: float, r_top: float, tiers: int = 4, strut_r: float = 10.0, mat_idx: int = 2,
    ) -> None:
        corners = [(-1.0, -1.0), (1.0, -1.0), (1.0, 1.0), (-1.0, 1.0)]
        for sx, sy in corners:
            self.add_strut((cx + sx * r_bot, cy + sy * r_bot, z0), (cx + sx * r_top, cy + sy * r_top, z1), strut_r, mat_idx)
        for t in range(tiers + 1):
            frac = t / tiers
            z = z0 + (z1 - z0) * frac
            r = r_bot + (r_top - r_bot) * frac
            pts = [(cx + sx * r, cy + sy * r, z) for sx, sy in corners]
            for i in range(4):
                self.add_strut(pts[i], pts[(i + 1) % 4], strut_r * 0.72, mat_idx)
            if t < tiers:
                frac2 = (t + 1) / tiers
                z2 = z0 + (z1 - z0) * frac2
                r2 = r_bot + (r_top - r_bot) * frac2
                pts2 = [(cx + sx * r2, cy + sy * r2, z2) for sx, sy in corners]
                for i in range(4):
                    self.add_strut(pts[i], pts2[(i + 1) % 4], strut_r * 0.55, mat_idx)

    def add_boat_hull(
        self, length: float, beam: float, height: float, tumblehome: float = 0.78, mat_idx: int = 1,
    ) -> None:
        # 5 cross-sections along +X from stern (-0.5L) to pointed bow (+0.5L)
        stations = [
            (-0.50 * length, beam * 0.44, beam * 0.44 * tumblehome, 0.14 * height, height),
            (-0.22 * length, beam * 0.50, beam * 0.50 * tumblehome, 0.00 * height, height),
            ( 0.12 * length, beam * 0.46, beam * 0.46 * tumblehome, 0.00 * height, height * 1.03),
            ( 0.36 * length, beam * 0.22, beam * 0.26 * tumblehome, 0.08 * height, height * 1.12),
            ( 0.50 * length, 4.0,         4.0,                      0.45 * height, height * 1.24),
        ]
        rings = []
        for x, wb, wt, zb, zt in stations:
            pts = [
                (x, -wb, zb + 16.0),
                (x, 0.0, zb),
                (x,  wb, zb + 16.0),
                (x,  wt, zt),
                (x, -wt, zt),
            ]
            rings.append([self.bm.verts.new(p) for p in pts])

        for s in range(len(rings) - 1):
            r0, r1 = rings[s], rings[s + 1]
            for i in range(5):
                j = (i + 1) % 5
                f = self.bm.faces.new([r0[i], r0[j], r1[j], r1[i]])
                f.material_index = mat_idx
                f.smooth = False
        f_stern = self.bm.faces.new(list(reversed(rings[0])))
        f_stern.material_index = mat_idx
        f_bow = self.bm.faces.new(rings[-1])
        f_bow.material_index = mat_idx

    def add_sub_hull(self, length: float, radius: float, mat_idx: int = 3) -> None:
        stations = [
            (-0.50, 0.10), (-0.42, 0.42), (-0.30, 0.78), (-0.15, 0.98),
            ( 0.15, 1.00), ( 0.32, 0.95), ( 0.43, 0.72), ( 0.50, 0.25),
        ]
        segs = 14
        rings = []
        for fx, fr in stations:
            x = fx * length
            r = max(3.0, fr * radius)
            ring = []
            for i in range(segs):
                a = 2.0 * math.pi * i / segs
                ring.append(self.bm.verts.new((x, math.cos(a) * r, radius + math.sin(a) * r * 0.92)))
            rings.append(ring)
        for s in range(len(rings) - 1):
            r0, r1 = rings[s], rings[s + 1]
            for i in range(segs):
                j = (i + 1) % segs
                f = self.bm.faces.new([r0[i], r0[j], r1[j], r1[i]])
                f.material_index = mat_idx
                f.smooth = True
        self.bm.faces.new(list(reversed(rings[0]))).material_index = mat_idx
        self.bm.faces.new(rings[-1]).material_index = mat_idx

    def finalize_object(self, bpy, name: str, mats: List, center_xy: bool = True):
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        uv_layer = self.bm.loops.layers.uv.verify()

        xs = [v.co.x for v in self.bm.verts]
        ys = [v.co.y for v in self.bm.verts]
        zs = [v.co.z for v in self.bm.verts]
        cx = 0.5 * (min(xs) + max(xs)) if center_xy else 0.0
        cy = 0.5 * (min(ys) + max(ys)) if center_xy else 0.0
        min_z = min(zs)

        for v in self.bm.verts:
            v.co.x = (v.co.x - cx) * 0.01
            v.co.y = (v.co.y - cy) * 0.01
            v.co.z = (v.co.z - min_z) * 0.01

        # Simple triplanar-like UV projection for clean UE5 lightmap/material compatibility
        for f in self.bm.faces:
            n = f.normal
            ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
            for loop in f.loops:
                co = loop.vert.co
                if az >= ax and az >= ay:
                    loop[uv_layer].uv = (co.x * 0.25, co.y * 0.25)
                elif ax >= ay:
                    loop[uv_layer].uv = (co.y * 0.25, co.z * 0.25)
                else:
                    loop[uv_layer].uv = (co.x * 0.25, co.z * 0.25)

        mesh = bpy.data.meshes.new(f"{name}_Mesh")
        self.bm.to_mesh(mesh)
        self.bm.free()

        for m in mats:
            mesh.materials.append(m)

        obj = bpy.data.objects.new(name, mesh)
        bpy.context.collection.objects.link(obj)
        return obj


# ------------------------------------------------------------------------------
# Bloc-Specific Building Geometry Generators (60 distinct architectural meshes)
# ------------------------------------------------------------------------------
def _add_bloc_plinth(b: BMeshBuilder, bloc: str, w: float, d: float, h: float = 55.0) -> None:
    if bloc == "W":
        b.add_frustum(0, 0, 0, w, d, w * 0.94, d * 0.94, h, mat_idx=0)
        b.add_box(0, d * 0.45, h + 18, w * 0.85, 22, 36, mat_idx=1)
        b.add_box(0, -d * 0.45, h + 18, w * 0.85, 22, 36, mat_idx=1)
    elif bloc == "E":
        b.add_box(0, 0, h * 0.5, w, d, h, mat_idx=0)
        b.add_box(0, 0, h + 14, w * 0.90, d * 0.90, 28, mat_idx=1)
    elif bloc == "M":
        b.add_frustum(0, 0, 0, w, d, w * 0.92, d * 0.92, h * 1.1, mat_idx=0)
        # Crenellated merlons along perimeter
        step = max(120.0, w / 5.0)
        for ix in range(-2, 3):
            b.add_box(ix * step,  d * 0.43, h * 1.1 + 26, 65, 38, 52, mat_idx=3)
            b.add_box(ix * step, -d * 0.43, h * 1.1 + 26, 65, 38, 52, mat_idx=3)
    else:  # "P"
        b.add_prism(0, 0, 0, 8, max(w, d) * 0.56, max(w, d) * 0.52, h * 1.05, mat_idx=1, rz=22.5)
        b.add_prism(0, 0, h * 1.05, 8, max(w, d) * 0.53, max(w, d) * 0.53, 20, mat_idx=4, rz=22.5)


def build_bloc_building(b: BMeshBuilder, bloc: str, bkey: str) -> None:
    if bkey == "hq":
        _add_bloc_plinth(b, bloc, 1650, 1300, 65)
        if bloc == "W":
            b.add_frustum(-220, 0, 65, 920, 860, 780, 720, 340, mat_idx=1)
            b.add_box(240, -240, 210, 540, 420, 290, mat_idx=0)
            b.add_box(360, 260, 75, 480, 480, 22, mat_idx=0)
            b.add_cylinder(360, 260, 90, 200, 200, 10, 16, mat_idx=4)  # Helipad ring
            b.add_dome(-220, 120, 405, 135, mat_idx=3)
            b.add_lattice_tower(-420, -260, 405, 920, 75, 22, tiers=4, strut_r=10, mat_idx=2)
            b.add_cylinder(-420, -260, 980, 12, 6, 160, 8, mat_idx=4)
        elif bloc == "E":
            b.add_box(-150, 0, 260, 980, 900, 390, mat_idx=0)
            b.add_box(-150, 0, 495, 680, 640, 120, mat_idx=1)
            b.add_box(420, 0, 110, 460, 560, 90, mat_idx=0)
            b.add_cylinder(420, 0, 162, 185, 185, 14, 14, mat_idx=4)  # Red-trimmed helipad
            b.add_lattice_tower(-350, 0, 555, 1080, 95, 26, tiers=4, strut_r=12, mat_idx=2)
            b.add_box(-350, 0, 1020, 130, 36, 55, mat_idx=3, rz=25)
        elif bloc == "M":
            b.add_frustum(-120, 0, 65, 1050, 940, 900, 800, 340, mat_idx=0)
            b.add_dome(-260, 180, 405, 190, mat_idx=1, z_scale=0.82)
            b.add_dome(-260, -180, 405, 160, mat_idx=1, z_scale=0.82)
            b.add_box(380, 0, 95, 420, 420, 45, mat_idx=1)
            b.add_cylinder(380, 0, 124, 150, 150, 12, 12, mat_idx=4)
            b.add_cylinder(120, 0, 540, 26, 14, 340, 8, mat_idx=2)
            b.add_cylinder(120, 0, 760, 75, 12, 45, 12, mat_idx=2, ry=65)
        else:  # "P"
            b.add_prism(-140, 0, 65, 8, 560, 460, 320, mat_idx=0, rz=22.5)
            b.add_prism(-140, 0, 385, 8, 520, 520, 48, mat_idx=1, rz=22.5)  # Cantilevered deck
            b.add_prism(-140, 0, 433, 6, 300, 240, 210, mat_idx=1)
            b.add_box(-140, 0, 560, 240, 240, 140, mat_idx=3)  # Phased array bridge
            b.add_cylinder(430, 0, 120, 230, 230, 45, 16, mat_idx=0)
            b.add_cylinder(430, 0, 148, 190, 190, 10, 16, mat_idx=4)
            b.add_cylinder(-140, 0, 820, 22, 8, 360, 8, mat_idx=2)

    elif bkey == "barracks":
        _add_bloc_plinth(b, bloc, 1320, 980, 45)
        if bloc == "W":
            b.add_box(-220, -180, 185, 620, 320, 280, mat_idx=1)
            b.add_box(-220, 200, 185, 620, 320, 280, mat_idx=1)
            b.add_box(280, 0, 160, 360, 680, 230, mat_idx=0)
            b.add_box(280, 0, 290, 220, 520, 40, mat_idx=2)  # HVAC roof array
            b.add_box(470, 0, 55, 120, 520, 16, mat_idx=4)    # Parade apron stripe
        elif bloc == "E":
            b.add_arch(-160, -210, 45, 760, 360, 270, mat_idx=1)
            b.add_arch(-160, 210, 45, 760, 360, 270, mat_idx=1)
            b.add_box(340, 0, 175, 280, 740, 260, mat_idx=0)
            b.add_box(340, 0, 320, 290, 750, 28, mat_idx=4)
        elif bloc == "M":
            b.add_box(-180, 0, 195, 720, 720, 300, mat_idx=0)
            b.add_dome(-180, -170, 345, 145, mat_idx=1, z_scale=0.75)
            b.add_dome(-180, 170, 345, 145, mat_idx=1, z_scale=0.75)
            b.add_box(300, 0, 110, 280, 560, 130, mat_idx=3)
            b.add_box(300, 0, 195, 300, 580, 24, mat_idx=4)
        else:  # "P"
            b.add_box(-140, 0, 185, 760, 680, 280, mat_idx=0)
            b.add_frustum(-140, 0, 325, 860, 780, 640, 560, 75, mat_idx=1)  # Stepped pagoda roof
            b.add_box(360, 0, 130, 260, 580, 170, mat_idx=1)
            b.add_box(360, 0, 230, 180, 460, 40, mat_idx=3)

    elif bkey == "factory":
        _add_bloc_plinth(b, bloc, 1620, 1160, 50)
        if bloc == "W":
            b.add_frustum(-120, 0, 50, 1080, 860, 960, 760, 380, mat_idx=1)
            b.add_box(425, 0, 190, 90, 460, 280, mat_idx=2)  # Wide vehicle bay door
            b.add_box(520, 0, 220, 340, 560, 35, mat_idx=2)  # Overhead gantry beam
            b.add_box(580, -250, 135, 45, 45, 170, mat_idx=4)
            b.add_box(580, 250, 135, 45, 45, 170, mat_idx=4)
            b.add_cylinder(-440, 290, 360, 55, 42, 340, 12, mat_idx=2)
        elif bloc == "E":
            b.add_arch(-100, 0, 50, 1120, 840, 410, mat_idx=0)
            b.add_box(465, 0, 185, 60, 480, 270, mat_idx=2)
            b.add_cylinder(-460, -280, 380, 68, 52, 420, 12, mat_idx=2)
            b.add_cylinder(-460, 280, 380, 68, 52, 420, 12, mat_idx=4)
            b.add_box(490, 0, 355, 180, 620, 40, mat_idx=4)
        elif bloc == "M":
            b.add_box(-140, 0, 230, 1040, 840, 360, mat_idx=0)
            b.add_box(385, 0, 180, 60, 440, 260, mat_idx=2)
            b.add_frustum(-380, 260, 410, 180, 180, 110, 110, 240, mat_idx=1)
            b.add_box(520, -240, 140, 120, 120, 180, mat_idx=3)
            b.add_box(520, 240, 140, 120, 120, 180, mat_idx=3)
        else:  # "P"
            b.add_box(-100, 0, 220, 1060, 840, 340, mat_idx=0)
            b.add_frustum(-100, 0, 390, 1140, 920, 940, 740, 90, mat_idx=1)
            b.add_box(435, 0, 180, 60, 460, 260, mat_idx=2)
            b.add_box(100, 0, 505, 680, 420, 50, mat_idx=3)  # Solar skylight
            b.add_cylinder(-450, 280, 390, 48, 38, 340, 10, mat_idx=2)

    elif bkey == "gen":
        _add_bloc_plinth(b, bloc, 1060, 880, 45)
        if bloc == "W":
            b.add_box(-180, 0, 165, 520, 640, 240, mat_idx=0)
            b.add_cylinder(220, -180, 200, 125, 110, 280, 14, mat_idx=2)
            b.add_cylinder(220, 180, 200, 125, 110, 280, 14, mat_idx=2)
            b.add_box(-180, 0, 300, 440, 520, 28, mat_idx=4, ry=-12)
        elif bloc == "E":
            b.add_cylinder(-180, -180, 270, 155, 105, 450, 14, mat_idx=0)
            b.add_cylinder(-180, 180, 270, 155, 105, 450, 14, mat_idx=0)
            b.add_cylinder(-180, -180, 470, 112, 112, 30, 14, mat_idx=4)
            b.add_cylinder(-180, 180, 470, 112, 112, 30, 14, mat_idx=4)
            b.add_box(220, 0, 175, 360, 560, 260, mat_idx=1)
        elif bloc == "M":
            b.add_frustum(-160, 0, 45, 560, 680, 480, 600, 240, mat_idx=0)
            b.add_cylinder(210, -180, 210, 110, 90, 320, 10, mat_idx=2)
            b.add_cylinder(210, 180, 210, 110, 90, 320, 10, mat_idx=2)
            b.add_dome(-160, 0, 285, 170, mat_idx=1, z_scale=0.8)
        else:  # "P"
            b.add_box(-180, 0, 165, 480, 640, 240, mat_idx=1)
            # Angled solar-ribbed power arrays + turbine drum
            for iy in (-210, 0, 210):
                b.add_box(190, iy, 230, 420, 160, 26, mat_idx=3, ry=-24)
            b.add_cylinder(-180, 0, 340, 110, 90, 160, 8, mat_idx=0)

    elif bkey == "airfield":
        # Long runway slab + control tower + hangar
        b.add_box(0, -180, 14, 2360, 760, 28, mat_idx=0 if bloc != "M" else 1)  # Runway slab
        for ix in range(-900, 1000, 300):
            b.add_box(ix, -180, 30, 150, 28, 6, mat_idx=4)  # Centerline stripes
        if bloc == "W":
            b.add_frustum(-540, 440, 0, 860, 560, 760, 480, 320, mat_idx=1)
            b.add_box(-140, 440, 140, 60, 360, 240, mat_idx=2)
            b.add_frustum(560, 440, 0, 320, 320, 240, 240, 540, mat_idx=0)  # Control tower
            b.add_frustum(560, 440, 540, 240, 240, 330, 330, 130, mat_idx=3)
            b.add_box(560, 440, 690, 340, 340, 30, mat_idx=2)
        elif bloc == "E":
            b.add_arch(-520, 450, 0, 880, 560, 320, mat_idx=0)
            b.add_cylinder(560, 440, 300, 135, 115, 600, 12, mat_idx=0)
            b.add_cylinder(560, 440, 630, 175, 195, 110, 12, mat_idx=3)
            b.add_cylinder(560, 440, 740, 24, 10, 140, 8, mat_idx=4)
        elif bloc == "M":
            b.add_box(-520, 440, 150, 840, 540, 300, mat_idx=0)
            b.add_arch(-520, 440, 300, 820, 440, 110, mat_idx=1)
            b.add_frustum(560, 440, 0, 360, 360, 260, 260, 520, mat_idx=0)
            b.add_box(560, 440, 560, 300, 300, 90, mat_idx=2)
        else:  # "P"
            b.add_box(-520, 450, 150, 860, 560, 300, mat_idx=0)
            b.add_frustum(-520, 450, 300, 920, 620, 720, 460, 85, mat_idx=1)
            b.add_prism(560, 440, 0, 8, 175, 135, 560, mat_idx=1)
            b.add_prism(560, 440, 560, 8, 140, 210, 130, mat_idx=3)

    elif bkey == "turret":
        _add_bloc_plinth(b, bloc, 520, 520, 55)
        b.add_prism(0, 0, 55, 8 if bloc != "M" else 6, 220, 185, 135, mat_idx=1)
        if bloc == "W":
            b.add_frustum(0, 0, 190, 260, 220, 190, 160, 120, mat_idx=1)
            b.add_dome(-40, 40, 310, 55, mat_idx=3)
        elif bloc == "E":
            b.add_dome(0, 0, 190, 155, mat_idx=1, z_scale=0.68)
            b.add_box(0, 0, 265, 140, 210, 35, mat_idx=4)  # ERA brow
        elif bloc == "M":
            b.add_box(0, 0, 245, 250, 230, 115, mat_idx=0)
            b.add_box(0, 0, 195, 310, 310, 45, mat_idx=3)
        else:  # "P"
            b.add_prism(0, 0, 190, 8, 155, 125, 120, mat_idx=0)
            b.add_box(0, 0, 315, 120, 120, 45, mat_idx=3)
        # Twin gun barrels pointing +X
        b.add_cylinder(210, -34, 245, 16, 12, 260, 10, mat_idx=2, ry=90)
        b.add_cylinder(210,  34, 245, 16, 12, 260, 10, mat_idx=2, ry=90)

    elif bkey == "sam":
        _add_bloc_plinth(b, bloc, 620, 620, 55)
        b.add_prism(0, 0, 55, 8, 220, 190, 135, mat_idx=1)
        b.add_box(-20, 0, 235, 180, 240, 90, mat_idx=2)
        # Quad/hex missile canister bank pitched up at 38 deg
        cols = (-70, 0, 70) if bloc in ("E", "P") else (-55, 55)
        for cy in cols:
            for cz_off in (0, 65):
                b.add_cylinder(35, cy, 310 + cz_off, 26, 26, 260, 8 if bloc == "P" else 12,
                               mat_idx=4 if bloc == "W" else 2, ry=52)
        # Tracking radar dish
        b.add_cylinder(-130, 0, 310, 18, 14, 160, 8, mat_idx=2)
        b.add_dome(-130, 0, 390, 62, mat_idx=3)

    elif bkey == "uplink":
        _add_bloc_plinth(b, bloc, 1360, 1360, 60)
        if bloc == "W":
            b.add_frustum(0, 0, 60, 1080, 1080, 860, 860, 220, mat_idx=0)
            b.add_box(-260, 0, 295, 340, 580, 36, mat_idx=2)  # Silo blast doors
            b.add_box(260, 0, 295, 340, 580, 36, mat_idx=2)
            b.add_lattice_tower(-380, -340, 280, 880, 110, 45, tiers=4, strut_r=14, mat_idx=4)
            b.add_dome(340, 340, 280, 140, mat_idx=3)
        elif bloc == "E":
            b.add_prism(0, 0, 60, 8, 560, 460, 240, mat_idx=0)
            b.add_cylinder(0, 0, 310, 260, 260, 35, 16, mat_idx=2)
            b.add_cylinder(0, 0, 540, 55, 42, 460, 12, mat_idx=4)  # ICBM nose standing ready
            b.add_lattice_tower(-320, 0, 300, 860, 95, 45, tiers=4, strut_r=12, mat_idx=2)
        elif bloc == "M":
            b.add_frustum(0, 0, 60, 1120, 1120, 900, 900, 260, mat_idx=0)
            b.add_box(0, 0, 330, 560, 560, 40, mat_idx=2)  # Recessed launch silo hatch
            b.add_cylinder(0, 0, 500, 45, 32, 340, 10, mat_idx=2, ry=25)  # Angled ballistic TEL
            b.add_dome(-340, 340, 320, 130, mat_idx=1)
        else:  # "P"
            b.add_prism(0, 0, 60, 8, 580, 480, 240, mat_idx=1)
            b.add_box(0, 0, 325, 620, 620, 50, mat_idx=0)
            # VLS grid cells
            for vx in (-160, 0, 160):
                for vy in (-160, 0, 160):
                    b.add_box(vx, vy, 360, 110, 110, 24, mat_idx=4 if (vx == 0 and vy == 0) else 2)
            b.add_prism(0, -400, 300, 8, 120, 80, 520, mat_idx=3)

    elif bkey == "radio":
        _add_bloc_plinth(b, bloc, 760, 760, 45)
        b.add_box(0, 0, 135, 460, 460, 180, mat_idx=0 if bloc != "P" else 1)
        b.add_lattice_tower(0, 0, 225, 1180, 175, 42, tiers=5, strut_r=12, mat_idx=2)
        if bloc == "W":
            b.add_dome(0, 0, 1210, 125, mat_idx=3)
            b.add_cylinder(0, 0, 1380, 10, 4, 160, 8, mat_idx=4)
        elif bloc == "E":
            b.add_box(0, 0, 1240, 50, 340, 130, mat_idx=3, rz=20)
            b.add_cylinder(0, 0, 1380, 14, 5, 180, 8, mat_idx=4)
        elif bloc == "M":
            b.add_cylinder(80, 0, 1220, 140, 15, 65, 12, mat_idx=3, ry=60)
            b.add_cylinder(0, 0, 1340, 14, 5, 160, 8, mat_idx=2)
        else:  # "P"
            b.add_prism(0, 0, 1180, 8, 130, 95, 140, mat_idx=3)
            b.add_cylinder(0, 0, 1380, 12, 4, 160, 8, mat_idx=4)

    elif bkey == "depot":
        _add_bloc_plinth(b, bloc, 1260, 960, 45)
        b.add_box(-260, 0, 165, 520, 680, 240, mat_idx=0)  # Loading dock
        b.add_box(40, 0, 115, 140, 620, 140, mat_idx=1)   # Dock platform
        # Twin horizontal fuel tanks
        for ty in (-210, 210):
            b.add_cylinder(260, ty, 175, 105, 105, 420, 14, mat_idx=4 if bloc == "W" else 2, ry=90)
        # Stacked supply crates
        for cx, cy, cz in [(220, 0, 85), (340, 0, 85), (280, 0, 165)]:
            b.add_box(cx, cy, cz, 105, 120, 80, mat_idx=3)

    elif bkey == "econ":
        _add_bloc_plinth(b, bloc, 1280, 980, 40)
        b.add_box(-220, 0, 195, 620, 740, 310, mat_idx=0)  # Logistics pavilion
        b.add_frustum(-220, 0, 350, 680, 800, 560, 660, 70, mat_idx=1)
        # Intermodal cargo containers
        for idx, (cx, cy, cz, m) in enumerate([
            (280, -220, 120, 4), (280, 20, 120, 1), (280, 260, 120, 2), (280, -100, 280, 3),
        ]):
            b.add_box(cx, cy, cz, 420, 190, 160, mat_idx=m)

    elif bkey == "shipyard":
        # Drydock slipway + tall jib crane
        b.add_box(0, -280, 40, 2100, 340, 80, mat_idx=0)   # North quay
        b.add_box(0, 280, 40, 2100, 340, 80, mat_idx=0)    # South quay
        b.add_box(-860, 0, 55, 360, 900, 110, mat_idx=1)   # Headwall workshop
        b.add_box(0, 0, 16, 1760, 260, 32, mat_idx=2)      # Slipway keel blocks
        # Tall dockyard jib crane
        b.add_lattice_tower(-240, -300, 80, 820, 130, 65, tiers=4, strut_r=14, mat_idx=4 if bloc == "P" else 2)
        b.add_box(160, -300, 845, 920, 95, 75, mat_idx=4)  # Jib boom
        b.add_box(-480, -300, 855, 220, 120, 110, mat_idx=1)  # Counterweight

    elif bkey == "coast":
        _add_bloc_plinth(b, bloc, 1080, 960, 60)
        b.add_frustum(-80, 0, 60, 860, 780, 660, 580, 260, mat_idx=0)
        b.add_frustum(0, 0, 320, 460, 420, 320, 300, 150, mat_idx=1)
        # Twin heavy naval gun barrels
        b.add_cylinder(360, -68, 395, 28, 22, 480, 12, mat_idx=2, ry=90)
        b.add_cylinder(360,  68, 395, 28, 22, 480, 12, mat_idx=2, ry=90)
        b.add_dome(-220, 0, 470, 85, mat_idx=3)

    elif bkey == "tunnel":
        # Reinforced hillside vault portal + rock/concrete buttress + sandbag apron
        b.add_frustum(-120, 0, 0, 1280, 1140, 960, 820, 560, mat_idx=0 if bloc != "P" else 1)
        b.add_arch(240, 0, 0, 420, 540, 380, mat_idx=1)
        b.add_box(430, 0, 175, 45, 360, 270, mat_idx=2)  # Recessed blast door
        # Sandbag/berm wing walls
        b.add_frustum(480, -360, 0, 380, 220, 320, 140, 150, mat_idx=3)
        b.add_frustum(480,  360, 0, 380, 220, 320, 140, 150, mat_idx=3)

    elif bkey == "fort":
        _add_bloc_plinth(b, bloc, 1460, 1460, 80)
        b.add_frustum(0, 0, 80, 1180, 1180, 940, 940, 280, mat_idx=0)
        b.add_frustum(0, 0, 360, 760, 760, 620, 620, 220, mat_idx=1)
        # 4 corner bastions + twin defense turrets
        for sx in (-480, 480):
            for sy in (-480, 480):
                b.add_prism(sx, sy, 80, 6 if bloc == "M" else 8, 185, 160, 320, mat_idx=1)
        for ty in (-200, 200):
            b.add_dome(0, ty, 580, 110, mat_idx=2, z_scale=0.72)
            b.add_cylinder(160, ty, 620, 16, 12, 220, 10, mat_idx=2, ry=90)
        b.add_lattice_tower(-120, 0, 580, 900, 65, 22, tiers=3, strut_r=9, mat_idx=4)


# ------------------------------------------------------------------------------
# 3 Town Hub Tiers
# ------------------------------------------------------------------------------
def build_town_tier(b: BMeshBuilder, tier: str) -> None:
    if tier == "T1":
        _add_bloc_plinth(b, "M", 1040, 880, 35)
        b.add_box(-120, 0, 175, 520, 460, 280, mat_idx=0)  # Checkpoint house
        b.add_box(-120, 0, 330, 560, 500, 32, mat_idx=1)
        b.add_lattice_tower(260, -220, 35, 520, 85, 45, tiers=3, strut_r=10, mat_idx=2)
        b.add_box(260, -220, 545, 130, 130, 60, mat_idx=3)
        b.add_cylinder(260, 220, 350, 12, 5, 320, 8, mat_idx=4)
    elif tier == "T2":
        _add_bloc_plinth(b, "W", 1380, 1100, 45)
        b.add_box(-260, 0, 205, 620, 740, 320, mat_idx=0)  # Supply depot annex
        b.add_cylinder(240, -220, 185, 115, 115, 420, 14, mat_idx=4, ry=90)
        b.add_cylinder(240,  220, 185, 115, 115, 420, 14, mat_idx=4, ry=90)
        b.add_box(240, 0, 380, 420, 560, 36, mat_idx=2)  # Gantry frame
        b.add_box(240, 0, 95, 160, 160, 100, mat_idx=3)
    else:  # "T3"
        _add_bloc_plinth(b, "P", 1640, 1400, 60)
        b.add_prism(0, 0, 60, 8, 660, 560, 420, mat_idx=0, rz=22.5)
        b.add_prism(0, 0, 480, 8, 500, 420, 260, mat_idx=1, rz=22.5)
        for sx in (-520, 520):
            for sy in (-460, 460):
                b.add_frustum(sx, sy, 60, 260, 260, 210, 210, 320, mat_idx=1)
        b.add_lattice_tower(0, 0, 740, 1120, 95, 32, tiers=3, strut_r=11, mat_idx=2)
        b.add_dome(0, 0, 1120, 95, mat_idx=3)


# ------------------------------------------------------------------------------
# 5 Distinct Infantry Role Silhouettes (~180 cm tall)
# ------------------------------------------------------------------------------
def build_infantry_role(b: BMeshBuilder, role: str) -> None:
    # Boots & legs (0 .. 88 cm)
    for sy in (-13.0, 13.0):
        b.add_box(4, sy, 7, 24, 12, 14, mat_idx=2)
        b.add_cylinder(0, sy, 50, 8.5, 10.5, 76, 8, mat_idx=0)
    # Torso & plate carrier (88 .. 145 cm)
    b.add_frustum(0, 0, 86, 26, 36, 30, 42, 58, mat_idx=1)
    # Rucksack / technical pack
    pack_sx, pack_sy, pack_sz = (24, 34, 46) if role == "Engineer" else (18, 28, 38)
    b.add_box(-20, 0, 120, pack_sx, pack_sy, pack_sz, mat_idx=1 if role != "Engineer" else 4)
    # Head & role headgear (146 .. 180 cm)
    b.add_icosphere(0, 0, 160, 11.5, subdiv=1, mat_idx=3, smooth=True)

    if role == "Commander":
        b.add_cylinder(0, 0, 170, 13, 15, 10, 10, mat_idx=4)  # Officer cap / beret
        b.add_box(8, 0, 168, 16, 18, 3, mat_idx=2)           # Cap visor
        b.add_frustum(0, 0, 56, 32, 42, 28, 38, 42, mat_idx=0)  # Trench coat skirt
        b.add_cylinder(-22, -14, 165, 2.0, 1.0, 80, 6, mat_idx=2)  # Radio whip antenna
    elif role == "Sniper":
        b.add_dome(0, 0, 156, 16, segs=10, rings=4, mat_idx=0, z_scale=1.25)  # Ghillie hood
        b.add_frustum(-8, 0, 92, 34, 46, 24, 36, 56, mat_idx=0)               # Ghillie cape
    else:
        b.add_dome(0, 0, 160, 14.5, segs=10, rings=4, mat_idx=1, z_scale=0.95)  # Combat helmet
        if role == "Engineer":
            b.add_box(11, 0, 160, 8, 22, 8, mat_idx=4)  # Ballistic visor
            b.add_cylinder(-26, -10, 122, 6.5, 6.5, 42, 8, mat_idx=2)
            b.add_cylinder(-26,  10, 122, 6.5, 6.5, 42, 8, mat_idx=2)

    # Arms + Held Weapon
    if role == "ATGM":
        b.add_cylinder(10, -24, 126, 5.5, 5.0, 36, 8, mat_idx=0, ry=60)
        b.add_cylinder(16,  24, 134, 5.5, 5.0, 38, 8, mat_idx=0, ry=75)
        b.add_cylinder(18,  22, 152, 9.0, 9.5, 118, 10, mat_idx=4, ry=90)   # ATGM tube
        b.add_cylinder(-42, 22, 152, 10.0, 13.0, 22, 10, mat_idx=2, ry=90)  # Exhaust cone
        b.add_box(34, 10, 154, 22, 14, 16, mat_idx=2)                       # Optics pod
    elif role == "Sniper":
        b.add_cylinder(18, -19, 124, 5.5, 4.5, 40, 8, mat_idx=0, ry=75)
        b.add_cylinder(22,  19, 124, 5.5, 4.5, 40, 8, mat_idx=0, ry=75)
        b.add_box(42, 0, 125, 128, 7, 10, mat_idx=2)                        # Long sniper rifle
        b.add_cylinder(98, 0, 126, 3.2, 3.2, 34, 8, mat_idx=2, ry=90)       # Suppressor
        b.add_box(32, 0, 136, 28, 6, 7, mat_idx=4)                          # Scope
    elif role == "Commander":
        b.add_cylinder(16, -22, 124, 5.5, 4.5, 36, 8, mat_idx=0, ry=55)
        b.add_cylinder(20,  22, 134, 5.5, 4.5, 36, 8, mat_idx=0, ry=82)
        b.add_box(40, 22, 136, 24, 6, 14, mat_idx=2)                        # Sidearm
    else:  # Rifleman / Engineer
        b.add_cylinder(18, -20, 124, 5.5, 4.5, 38, 8, mat_idx=0, ry=72)
        b.add_cylinder(20,  20, 124, 5.5, 4.5, 38, 8, mat_idx=0, ry=72)
        b.add_box(38, 0, 124, 78, 7, 12, mat_idx=2)                         # Assault rifle / carbine
        b.add_box(42, 0, 113, 8, 5, 16, mat_idx=2, ry=15)                   # Magazine


# ------------------------------------------------------------------------------
# 6 Unit Replacement Meshes
# ------------------------------------------------------------------------------
def build_unit_mesh(b: BMeshBuilder, ukey: str) -> None:
    if ukey == "HeavyMBT":
        # 740 cm modern MBT (+X forward)
        b.add_box(-30, -142, 52, 540, 68, 95, mat_idx=3)   # Left track
        b.add_box(-30,  142, 52, 540, 68, 95, mat_idx=3)   # Right track
        b.add_box(-30, -172, 68, 550, 14, 74, mat_idx=0)   # ERA skirt L
        b.add_box(-30,  172, 68, 550, 14, 74, mat_idx=0)   # ERA skirt R
        b.add_frustum(-30, 0, 48, 560, 240, 490, 220, 105, mat_idx=0)  # Hull + sloped glacis
        b.add_frustum(-20, 0, 153, 310, 230, 250, 185, 84, mat_idx=0)  # Wedge turret
        b.add_box(-195, 0, 195, 120, 180, 58, mat_idx=2)               # Bustle rack
        b.add_cylinder(265, 0, 196, 13, 10, 390, 12, mat_idx=2, ry=90) # 120mm gun
        b.add_cylinder(200, 0, 196, 18, 18, 75, 12, mat_idx=2, ry=90)  # Bore evacuator
        b.add_box(-40, 70, 248, 54, 54, 34, mat_idx=4)                 # Commander optic

    elif ukey == "Gunboat":
        # 1100 cm stealth fast attack patrol boat
        b.add_boat_hull(1100, 290, 145, tumblehome=0.82, mat_idx=1)
        b.add_frustum(-60, 0, 145, 420, 190, 320, 145, 125, mat_idx=1)
        b.add_box(80, 0, 225, 110, 130, 45, mat_idx=4)                 # Bridge windows
        b.add_cylinder(320, 0, 168, 58, 42, 46, 10, mat_idx=2)           # Bow autocannon mount
        b.add_cylinder(395, 0, 182, 7, 5, 140, 8, mat_idx=2, ry=90)
        for sy in (-70, 70):
            b.add_cylinder(-340, sy, 185, 22, 22, 210, 10, mat_idx=2, ry=74)  # Twin missile tubes

    elif ukey == "Frigate":
        # 2200 cm stealth guided-missile frigate
        b.add_boat_hull(2200, 360, 210, tumblehome=0.76, mat_idx=1)
        b.add_frustum(-120, 0, 210, 960, 260, 780, 210, 175, mat_idx=1)  # Superstructure
        b.add_box(180, 0, 345, 180, 180, 55, mat_idx=4)                  # Bridge glass
        b.add_frustum(60, 0, 385, 220, 180, 110, 100, 235, mat_idx=1)    # Integrated phased-array mast
        b.add_cylinder(60, 0, 665, 10, 4, 120, 8, mat_idx=2)
        b.add_box(540, 0, 225, 240, 190, 24, mat_idx=2)                  # VLS cell deck
        b.add_cylinder(800, 0, 245, 65, 48, 55, 10, mat_idx=2)           # Bow naval turret
        b.add_cylinder(910, 0, 260, 9, 7, 190, 8, mat_idx=2, ry=90)
        b.add_box(-860, 0, 218, 420, 260, 16, mat_idx=3)                 # Aft helipad

    elif ukey in ("Submarine_W", "Submarine_E"):
        # 1800 cm attack sub (Western sleek sail vs Eastern stepped double-hull sail)
        b.add_sub_hull(1800, 118, mat_idx=3)
        if ukey == "Submarine_W":
            b.add_frustum(180, 0, 210, 270, 68, 220, 46, 190, mat_idx=3)
            b.add_box(180, 0, 330, 60, 210, 18, mat_idx=2)               # Fairwater planes
        else:
            b.add_frustum(140, 0, 210, 380, 86, 300, 62, 175, mat_idx=3) # Longer stepped Eastern sail
            b.add_box(60, 0, 395, 140, 52, 42, mat_idx=2)
            b.add_box(420, 0, 215, 70, 230, 16, mat_idx=2)               # Bow planes
        b.add_cylinder(190, 0, 440, 6, 4, 95, 8, mat_idx=4)              # Periscope mast
        b.add_box(-820, 0, 118, 95, 220, 18, mat_idx=2)                  # Stern stabilizers
        b.add_box(-820, 0, 128, 95, 18, 210, mat_idx=2)
        b.add_cylinder(-905, 0, 118, 28, 8, 28, 10, mat_idx=2, ry=90)    # Screw cone

    elif ukey == "Technical":
        # 480 cm rugged 4x4 tactical pickup truck with bed autocannon
        for wx in (-155, 145):
            for wy in (-94, 94):
                b.add_cylinder(wx, wy, 44, 44, 44, 34, 14, mat_idx=3, rx=90)  # 4 wheels
        b.add_box(0, 0, 74, 465, 185, 42, mat_idx=0)                     # Chassis
        b.add_box(85, 0, 130, 190, 176, 84, mat_idx=0)                   # Cab
        b.add_box(165, 0, 145, 34, 156, 48, mat_idx=4)                   # Windshield
        b.add_box(-115, 0, 114, 215, 176, 52, mat_idx=0)                 # Cargo bed
        b.add_cylinder(-115, 0, 165, 14, 10, 85, 8, mat_idx=2)           # Pedestal mount
        b.add_box(-105, 0, 208, 70, 36, 26, mat_idx=2)
        b.add_cylinder(-25, 0, 212, 7, 5, 145, 8, mat_idx=2, ry=90)      # Heavy autocannon


# ------------------------------------------------------------------------------
# 4 Realistic 3D Multi-Branch Theater Trees
# ------------------------------------------------------------------------------
def build_tree_mesh(b: BMeshBuilder, tkey: str) -> None:
    if tkey == "Pine":
        b.add_cylinder(0, 0, 340, 28, 9, 680, 10, mat_idx=0)
        for i in range(6):
            z = 240 + i * 98
            r = 210 - i * 28
            b.add_prism(0, 0, z, 9, r, 12, 165, mat_idx=1 if i % 2 == 0 else 2, rz=i * 19)
    elif tkey == "Oak":
        b.add_cylinder(0, 0, 175, 42, 24, 350, 10, mat_idx=0)
        for ox, oy, oz, rad in [(0, 0, 440, 175), (-110, -70, 390, 130), (115, 65, 410, 135), (15, 110, 425, 125)]:
            b.add_icosphere(ox, oy, oz, rad, subdiv=2, mat_idx=1 if ox <= 0 else 2, sx=1.15, sy=1.1, sz=0.82, jitter=0.16, seed=int(abs(ox) + 7))
    elif tkey == "Cypress":
        b.add_cylinder(0, 0, 180, 24, 10, 360, 10, mat_idx=0)
        for i, (oz, r, sz) in enumerate([(310, 95, 1.8), (470, 105, 1.9), (640, 92, 2.0), (800, 68, 2.1)]):
            b.add_icosphere(0, 0, oz, r, subdiv=2, mat_idx=1 if i < 2 else 2, sx=0.92, sy=0.92, sz=sz, jitter=0.12, seed=i + 11)
    else:  # "Olive"
        b.add_cylinder(0, 0, 125, 36, 22, 250, 10, mat_idx=0)
        b.add_strut((0, 0, 210), (-90, -55, 340), 16, mat_idx=0)
        b.add_strut((0, 0, 210), (95, 50, 355), 16, mat_idx=0)
        for ox, oy, oz, rad in [(-95, -60, 380, 130), (95, 60, 395, 125), (0, 10, 435, 145)]:
            b.add_icosphere(ox, oy, oz, rad, subdiv=2, mat_idx=3, sx=1.25, sy=1.15, sz=0.68, jitter=0.18, seed=int(abs(ox) + 31))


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
        export_materials="EXPORT",
    )
    return out_path.stat().st_size if out_path.is_file() else 0


def build_all_assets(out_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()
    _clear_scene(bpy)

    bloc_mats = {prefix: _create_pbr_materials(bpy, specs) for prefix, specs in BLOC_PALETTES.items()}
    inf_mats = _create_pbr_materials(bpy, SHARED_INFANTRY_MATS)
    unit_mats = _create_pbr_materials(bpy, SHARED_UNIT_MATS)
    tree_mats = _create_pbr_materials(bpy, TREE_MATS)

    generated: List[Dict[str, object]] = []

    def _emit(rel_path: str, asset_name: str, mats: List, build_fn) -> None:
        b = BMeshBuilder(bmesh, Euler, Matrix, Vector)
        build_fn(b)
        obj = b.finalize_object(bpy, asset_name, mats)
        out_path = out_dir / rel_path
        size_bytes = export_glb(bpy, obj, out_path)
        mesh_data = obj.data
        bpy.data.objects.remove(obj, do_unlink=True)
        bpy.data.meshes.remove(mesh_data, do_unlink=True)
        generated.append({"name": asset_name, "path": str(out_path), "bytes": size_bytes})

    # 1. 60 Distinct Bloc Buildings
    for folder, prefix in BLOCS:
        mats = bloc_mats[prefix]
        for bkey in BUILDING_KEYS:
            stem = f"SM_WW3_{prefix}_{bkey}"
            _emit(f"Blocs/{folder}/{stem}.glb", stem, mats, lambda b, p=prefix, k=bkey: build_bloc_building(b, p, k))

    # 2. 3 Town Tiers
    for tier_name, tier_code in [("T1_Outpost", "T1"), ("T2_Logistics", "T2"), ("T3_RegionalHub", "T3")]:
        stem = f"SM_WW3_Town_{tier_name}"
        t_mats = bloc_mats["M"] if tier_code == "T1" else (bloc_mats["W"] if tier_code == "T2" else bloc_mats["P"])
        _emit(f"Towns/{stem}.glb", stem, t_mats, lambda b, tc=tier_code: build_town_tier(b, tc))

    # 3. 5 Distinct Infantry Role Silhouettes
    for role in ("Rifleman", "ATGM", "Sniper", "Engineer", "Commander"):
        stem = f"SM_WW3_Inf_{role}"
        _emit(f"Infantry/{stem}.glb", stem, inf_mats, lambda b, r=role: build_infantry_role(b, r))

    # 4. 6 Unit Replacements
    for ukey in ("HeavyMBT", "Gunboat", "Frigate", "Submarine_W", "Submarine_E", "Technical"):
        stem = f"SM_WW3_Unit_{ukey}"
        _emit(f"Units/{stem}.glb", stem, unit_mats, lambda b, u=ukey: build_unit_mesh(b, u))

    # 5. 4 Multi-Branch 3D Theater Trees
    for tkey in ("Pine", "Oak", "Cypress", "Olive"):
        stem = f"SM_WW3_Env_Tree_{tkey}"
        _emit(f"Environment/{stem}.glb", stem, tree_mats, lambda b, t=tkey: build_tree_mesh(b, t))

    too_small = [g for g in generated if int(g["bytes"]) <= 2048]
    elapsed_sec = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(generated) == 78 and not too_small else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(generated),
        "expected_glbs": 78,
        "all_above_2kb": len(too_small) == 0,
        "too_small": too_small,
        "elapsed_sec": elapsed_sec,
        "assets": generated,
    }
    report_path = out_dir / "w5_blender_assets_report.json"
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[W5BlenderAssets] Built {len(generated)}/78 GLBs in {elapsed_sec}s -> {report_path}")
    if report["status"] != "OK":
        raise RuntimeError(f"Asset generation failed validation: {too_small}")
    return report


def main() -> int:
    args = parse_args()
    build_all_assets(Path(args.out_dir).resolve())
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
