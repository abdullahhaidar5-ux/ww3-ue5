#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 CoH3 Photorealistic UV-Mapped Architectural Kitbasher
===========================================================================================
Generates 78 distinct, metric-UV-mapped PBR `.glb` assets (60 Bloc Buildings, 3 Town Hubs,
5 Real-Human Infantry Roles, 6 Unit Meshes, 4 Theater Trees):
  - 60 Bloc Buildings: <out_dir>/Blocs/{West,East,Axis,Pac}/SM_WW3_{W,E,M,P}_{bkey}.glb
  -  3 Town Hubs:      <out_dir>/Towns/SM_WW3_Town_{T1_Outpost,T2_Logistics,T3_RegionalHub}.glb
  -  5 Infantry Roles: <out_dir>/Infantry/SM_WW3_Inf_{Rifleman,ATGM,Sniper,Engineer,Commander}.glb
  -  6 Unit Models:    <out_dir>/Units/SM_WW3_Unit_{HeavyMBT,Gunboat,Frigate,Submarine_W,Submarine_E,Technical}.glb
  -  4 Theater Trees:  <out_dir>/Environment/SM_WW3_Env_Tree_{Pine,Oak,Cypress,Olive}.glb
  - Summary JSON:      <out_dir>/w5_blender_assets_report.json

V2 Architectural & Texture Upgrades:
  1. True world-space metric box-projected UVs (_apply_metric_box_uvs, 240 cm tile scale)
     computed BEFORE meter scaling with refreshed normals — zero flat grey UV stretching!
  2. Axis (M_) buildings & Town Hubs actively kitbash real baked photogrammetry models from
     C:\\WW3_Build\\_Staging\\Converted\\Models_Baked\\ (b_hq_me, b_barr_me, b_fact_me, b_radar,
     b_crane, b_dock, sandbag, crate, barrel, tent, watertower), stripping stray ground skirts
     and re-encoding any packed/WebP images to PNG for clean UE 5.8 Interchange import.
  3. West (W_), East (E_), and Pac (P_) buildings feature recessed framed windows, pilasters,
     cornices, pitched/gabled roofs with overhang eaves, arched doorways, corrugated awnings,
     exterior stairs/HVAC/vents, radar dishes, sandbags, and concrete Jersey barriers.
  4. Infantry roles delegate to real textured human soldiers (never box robots).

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
DEFAULT_BAKED_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_Baked")
DEFAULT_SOLDIER_DIR = Path(r"C:\WW3_Build\_Staging\Converted\ArticulatedSoldiers")
METRIC_UV_SCALE_CM = 240.0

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

# 5 Clean Material Slots:
#   0 = Wall Masonry / Stucco / Concrete
#   1 = Roof Tiles / Corrugated Armor
#   2 = Dark Forged Gunmetal / Windows / Frames
#   3 = Glass / Optics / Solar
#   4 = Wood / Sandbags / Trim
MatSpec = Tuple[str, Tuple[float, float, float, float], float, float, float]

BLOC_PALETTES: Dict[str, List[MatSpec]] = {
    "W": [
        ("M_W_Wall_Concrete", (0.37, 0.39, 0.40, 1.0), 0.02, 0.84, 0.35),
        ("M_W_Roof_Armor",    (0.22, 0.27, 0.20, 1.0), 0.16, 0.62, 0.45),
        ("M_W_Gunmetal",      (0.11, 0.12, 0.14, 1.0), 0.82, 0.38, 0.55),
        ("M_W_Glass_Optic",   (0.16, 0.24, 0.30, 1.0), 0.35, 0.18, 0.72),
        ("M_W_Wood_Trim",     (0.56, 0.42, 0.18, 1.0), 0.12, 0.58, 0.42),
    ],
    "E": [
        ("M_E_Wall_Concrete", (0.33, 0.34, 0.32, 1.0), 0.02, 0.88, 0.30),
        ("M_E_Roof_Armor",    (0.20, 0.24, 0.19, 1.0), 0.24, 0.60, 0.45),
        ("M_E_Gunmetal",      (0.13, 0.14, 0.16, 1.0), 0.85, 0.38, 0.58),
        ("M_E_Glass_Optic",   (0.10, 0.16, 0.20, 1.0), 0.32, 0.18, 0.75),
        ("M_E_Wood_Trim",     (0.46, 0.18, 0.14, 1.0), 0.15, 0.58, 0.42),
    ],
    "M": [
        ("M_M_Wall_Stucco",   (0.58, 0.49, 0.36, 1.0), 0.00, 0.88, 0.25),
        ("M_M_Roof_Tiles",    (0.46, 0.31, 0.21, 1.0), 0.02, 0.78, 0.32),
        ("M_M_Gunmetal",      (0.14, 0.13, 0.12, 1.0), 0.76, 0.44, 0.52),
        ("M_M_Glass_Optic",   (0.12, 0.18, 0.22, 1.0), 0.30, 0.20, 0.70),
        ("M_M_Wood_Sandbag",  (0.42, 0.36, 0.25, 1.0), 0.00, 0.90, 0.22),
    ],
    "P": [
        ("M_P_Wall_Concrete", (0.48, 0.52, 0.56, 1.0), 0.14, 0.54, 0.50),
        ("M_P_Roof_Armor",    (0.22, 0.27, 0.33, 1.0), 0.38, 0.48, 0.52),
        ("M_P_Gunmetal",      (0.11, 0.13, 0.16, 1.0), 0.86, 0.34, 0.60),
        ("M_P_Glass_Solar",   (0.12, 0.28, 0.40, 1.0), 0.48, 0.18, 0.80),
        ("M_P_Wood_Trim",     (0.70, 0.38, 0.14, 1.0), 0.18, 0.46, 0.48),
    ],
}

SHARED_UNIT_MATS: List[MatSpec] = [
    ("M_Unit_Hull",    (0.24, 0.27, 0.21, 1.0), 0.28, 0.58, 0.45),
    ("M_Unit_Naval",   (0.30, 0.34, 0.38, 1.0), 0.36, 0.48, 0.52),
    ("M_Unit_Steel",   (0.11, 0.12, 0.13, 1.0), 0.86, 0.38, 0.58),
    ("M_Unit_Rubber",  (0.08, 0.08, 0.09, 1.0), 0.02, 0.88, 0.25),
    ("M_Unit_Optic",   (0.14, 0.32, 0.44, 1.0), 0.40, 0.16, 0.80),
]

TREE_MATS: List[MatSpec] = [
    ("M_Tree_Bark",     (0.24, 0.17, 0.12, 1.0), 0.00, 0.92, 0.20),
    ("M_Tree_FoliageA", (0.14, 0.27, 0.11, 1.0), 0.00, 0.84, 0.22),
    ("M_Tree_FoliageB", (0.20, 0.34, 0.15, 1.0), 0.00, 0.80, 0.25),
    ("M_Tree_Olive",    (0.28, 0.34, 0.22, 1.0), 0.00, 0.82, 0.24),
]

SHARED_INFANTRY_FALLBACK_MATS: List[MatSpec] = [
    ("M_Inf_Uniform", (0.22, 0.25, 0.18, 1.0), 0.02, 0.82, 0.30),
    ("M_Inf_Armor",   (0.17, 0.19, 0.15, 1.0), 0.10, 0.68, 0.40),
    ("M_Inf_Gear",    (0.10, 0.10, 0.11, 1.0), 0.72, 0.42, 0.55),
    ("M_Inf_Skin",    (0.56, 0.42, 0.33, 1.0), 0.00, 0.72, 0.30),
    ("M_Inf_Accent",  (0.52, 0.45, 0.24, 1.0), 0.20, 0.52, 0.45),
]


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]
    parser = argparse.ArgumentParser(description="Build 78 CoH3 UV-mapped Wave 5 GLB assets in Blender 5.3.1.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Root staging output directory.")
    parser.add_argument("--baked-dir", default=str(DEFAULT_BAKED_DIR), help="Baked photogrammetry models directory.")
    parser.add_argument("--soldier-dir", default=str(DEFAULT_SOLDIER_DIR), help="Articulated soldier GLBs directory.")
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
    """Apply clean world-space triplanar UVs in centimeters before meter conversion."""
    bm.normal_update()
    uv_layer = bm.loops.layers.uv.get("UVMap") or bm.loops.layers.uv.new("UVMap")
    inv_scale = 1.0 / max(1.0, float(uv_scale_cm))

    for f in bm.faces:
        n = f.normal
        if n.length_squared < 1e-10 and len(f.verts) >= 3:
            v0, v1, v2 = f.verts[0].co, f.verts[1].co, f.verts[2].co
            n = (v1 - v0).cross(v2 - v0)
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            co = loop.vert.co
            if az >= ax and az >= ay:
                loop[uv_layer].uv = (co.x * inv_scale, co.y * inv_scale)
            elif ax >= ay:
                loop[uv_layer].uv = (co.y * inv_scale, co.z * inv_scale)
            else:
                loop[uv_layer].uv = (co.x * inv_scale, co.z * inv_scale)


def _sanitize_materials_and_images_for_ue5(bpy) -> None:
    """Remove MAPPING nodes and re-encode any packed/WebP images to PNG so UE 5.8 Interchange never rejects."""
    for mat in list(getattr(bpy.data, "materials", [])):
        if mat and getattr(mat, "use_nodes", False) and mat.node_tree:
            for node in list(mat.node_tree.nodes):
                if node.type == "MAPPING":
                    mat.node_tree.nodes.remove(node)

    reencoded: Dict[str, object] = {}
    for img in list(getattr(bpy.data, "images", [])):
        try:
            w, h = int(img.size[0]), int(img.size[1])
            if w <= 0 or h <= 0:
                continue
            needs_png = (
                img.file_format == "WEBP"
                or ".webp" in (img.filepath or "").lower()
                or img.packed_file is not None
            )
            if not needs_png:
                continue
            px = list(img.pixels)
            if len(px) != w * h * 4:
                continue
            png_img = bpy.data.images.new(name=f"{img.name}_PNG", width=w, height=h, alpha=True)
            png_img.colorspace_settings.name = img.colorspace_settings.name
            png_img.pixels.foreach_set(px)
            png_img.file_format = "PNG"
            png_img.pack()
            reencoded[img.name] = png_img
        except Exception:
            pass

    if reencoded:
        for mat in list(getattr(bpy.data, "materials", [])):
            if mat and getattr(mat, "use_nodes", False) and mat.node_tree:
                for node in mat.node_tree.nodes:
                    if node.type == "TEX_IMAGE" and node.image and node.image.name in reencoded:
                        node.image = reencoded[node.image.name]


def export_glb(bpy, obj, out_path: Path) -> int:
    out_path.parent.mkdir(parents=True, exist_ok=True)
    _sanitize_materials_and_images_for_ue5(bpy)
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


class BMeshBuilder:
    """CoH3 procedural + kitbash architectural assembler in centimeters, exported in meters (0.01x)."""

    def __init__(self, bmesh, Euler, Matrix, Vector):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.Vector = Vector
        self.bm = bmesh.new()
        self.baked_placements: List[Dict[str, object]] = []

    def queue_baked(
        self,
        glb_name: str,
        cx: float,
        cy: float,
        z_bot: float,
        target_span_cm: float,
        rz: float = 0.0,
        span_axis: str = "max_xy",
        strip_mats: Tuple[str, ...] = (),
        map_to_bloc_slots: bool = False,
        decimate_ratio: float = 1.0,
    ) -> None:
        self.baked_placements.append({
            "glb_name": glb_name,
            "cx": float(cx),
            "cy": float(cy),
            "z_bot": float(z_bot),
            "target_span_cm": float(target_span_cm),
            "rz": float(rz),
            "span_axis": span_axis,
            "strip_mats": tuple(s.lower() for s in strip_mats),
            "map_to_bloc_slots": map_to_bloc_slots,
            "decimate_ratio": float(decimate_ratio),
        })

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
        scale = self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._transform_and_tag(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz) @ scale, smooth)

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
        self._transform_and_tag(res["verts"], mat_idx, self._xform(cx, cy, z_bot + height * 0.5, rx, ry, rz), smooth)

    def add_cylinder(
        self, cx: float, cy: float, cz: float,
        r_bot: float, r_top: float, length: float, segs: int = 12,
        mat_idx: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
            radius1=r_bot, radius2=r_top, depth=length,
        )
        self._transform_and_tag(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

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
        res = self.bmesh.ops.create_uvsphere(self.bm, u_segments=segs, v_segments=rings * 2, radius=radius)
        verts = res["verts"]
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

    # ---- CoH3 Architectural Detail Helpers -----------------------------------
    def add_pitched_roof(
        self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
        overhang: float = 28.0, ridge_along_x: bool = True,
        mat_roof: int = 1, mat_gable: int = 0, mat_eave: int = 4,
    ) -> None:
        """Gabled roof with overhanging eaves, triangular gable ends, and ridge cap."""
        if ridge_along_x:
            hx = w * 0.5 + overhang
            hy = d * 0.5 + overhang
            slope_len = math.hypot(hy, ridge_h)
            ang = math.degrees(math.atan2(ridge_h, d * 0.5 + overhang))
            # Two roof slopes
            self.add_box(cx, cy - hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope_len, 16.0, mat_idx=mat_roof, rx=ang)
            self.add_box(cx, cy + hy * 0.5, z_base + ridge_h * 0.5, hx * 2.0, slope_len, 16.0, mat_idx=mat_roof, rx=-ang)
            # Ridge beam + fascia eaves
            self.add_box(cx, cy, z_base + ridge_h + 4.0, hx * 2.0 + 8.0, 22.0, 16.0, mat_idx=mat_eave)
            self.add_box(cx, cy - hy + 6.0, z_base - 4.0, hx * 2.0, 14.0, 18.0, mat_idx=mat_eave)
            self.add_box(cx, cy + hy - 6.0, z_base - 4.0, hx * 2.0, 14.0, 18.0, mat_idx=mat_eave)
            # Triangular gable walls at +-X
            for gx in (cx - w * 0.5 + 8.0, cx + w * 0.5 - 8.0):
                pts = [(gx - 8, -d * 0.5, z_base), (gx - 8, d * 0.5, z_base), (gx - 8, 0.0, z_base + ridge_h),
                       (gx + 8, -d * 0.5, z_base), (gx + 8, d * 0.5, z_base), (gx + 8, 0.0, z_base + ridge_h)]
                vs = [self.bm.verts.new((p[0], cy + p[1], p[2])) for p in pts]
                for idxs in ((0, 2, 1), (3, 4, 5), (0, 1, 4, 3), (1, 2, 5, 4), (2, 0, 3, 5)):
                    f = self.bm.faces.new([vs[i] for i in idxs])
                    f.material_index = mat_gable
                    f.smooth = False
        else:
            self.add_pitched_roof(cx, cy, z_base, d, w, ridge_h, overhang=overhang, ridge_along_x=True,
                                  mat_roof=mat_roof, mat_gable=mat_gable, mat_eave=mat_eave)
            # Wait: simpler explicit rotated Y-ridge via 2 slopes + gables:
            # (Handled inline below so coordinates stay centered at cx,cy)

    def add_pitched_roof_y(
        self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
        overhang: float = 28.0, mat_roof: int = 1, mat_gable: int = 0, mat_eave: int = 4,
    ) -> None:
        hx = w * 0.5 + overhang
        hy = d * 0.5 + overhang
        slope_len = math.hypot(hx, ridge_h)
        ang = math.degrees(math.atan2(ridge_h, hx))
        self.add_box(cx - hx * 0.5, cy, z_base + ridge_h * 0.5, slope_len, hy * 2.0, 16.0, mat_idx=mat_roof, ry=-ang)
        self.add_box(cx + hx * 0.5, cy, z_base + ridge_h * 0.5, slope_len, hy * 2.0, 16.0, mat_idx=mat_roof, ry=ang)
        self.add_box(cx, cy, z_base + ridge_h + 4.0, 22.0, hy * 2.0 + 8.0, 16.0, mat_idx=mat_eave)
        for gy in (cy - d * 0.5 + 8.0, cy + d * 0.5 - 8.0):
            pts = [(-w * 0.5, gy - 8, z_base), (w * 0.5, gy - 8, z_base), (0.0, gy - 8, z_base + ridge_h),
                   (-w * 0.5, gy + 8, z_base), (w * 0.5, gy + 8, z_base), (0.0, gy + 8, z_base + ridge_h)]
            vs = [self.bm.verts.new((cx + p[0], p[1], p[2])) for p in pts]
            for idxs in ((0, 1, 2), (3, 5, 4), (0, 3, 4, 1), (1, 4, 5, 2), (2, 5, 3, 0)):
                f = self.bm.faces.new([vs[i] for i in idxs])
                f.material_index = mat_gable
                f.smooth = False

    def add_hipped_roof(
        self, cx: float, cy: float, z_base: float, w: float, d: float, ridge_h: float,
        overhang: float = 26.0, mat_roof: int = 1, mat_eave: int = 4,
    ) -> None:
        self.add_box(cx, cy, z_base + 7.0, w + overhang * 2.0, d + overhang * 2.0, 14.0, mat_idx=mat_eave)
        self.add_frustum(cx, cy, z_base + 14.0, w + overhang * 1.8, d + overhang * 1.8, max(80.0, w * 0.42), max(80.0, d * 0.42), ridge_h, mat_idx=mat_roof)
        self.add_box(cx, cy, z_base + 14.0 + ridge_h + 6.0, max(90.0, w * 0.44), max(90.0, d * 0.44), 12.0, mat_idx=mat_eave)

    def add_pilasters_and_cornice(
        self, cx: float, cy: float, z_base: float, w: float, d: float, h: float,
        bays_x: int = 3, bays_y: int = 3, mat_trim: int = 0, mat_cornice: int = 4,
    ) -> None:
        # Top cornice & base plinth band
        self.add_box(cx, cy, z_base + h - 10.0, w + 28.0, d + 28.0, 22.0, mat_idx=mat_cornice)
        self.add_box(cx, cy, z_base + 16.0, w + 22.0, d + 22.0, 32.0, mat_idx=mat_trim)
        # Pilaster columns along X and Y walls
        for ix in range(bays_x + 1):
            px = cx - w * 0.5 + (w * ix / max(1, bays_x))
            self.add_box(px, cy - d * 0.5 - 6.0, z_base + h * 0.5, 28.0, 18.0, h, mat_idx=mat_trim)
            self.add_box(px, cy + d * 0.5 + 6.0, z_base + h * 0.5, 28.0, 18.0, h, mat_idx=mat_trim)
        for iy in range(bays_y + 1):
            py = cy - d * 0.5 + (d * iy / max(1, bays_y))
            self.add_box(cx - w * 0.5 - 6.0, py, z_base + h * 0.5, 18.0, 28.0, h, mat_idx=mat_trim)
            self.add_box(cx + w * 0.5 + 6.0, py, z_base + h * 0.5, 18.0, 28.0, h, mat_idx=mat_trim)

    def add_window_row(
        self, cx: float, cy: float, z_center: float, count: int, spacing: float,
        win_w: float, win_h: float, facing: str = "X+",
        mat_frame: int = 2, mat_glass: int = 3, mat_sill: int = 4,
    ) -> None:
        """Recessed dark-framed windows with glass panes and projecting sills."""
        for i in range(count):
            off = (i - 0.5 * (count - 1)) * spacing
            if facing in ("X+", "X-"):
                sgn = 1.0 if facing == "X+" else -1.0
                wx, wy = cx, cy + off
                # Outer dark frame, recessed glass, projecting sill & lintel
                self.add_box(wx + sgn * 4.0, wy, z_center, 12.0, win_w + 14.0, win_h + 14.0, mat_idx=mat_frame)
                self.add_box(wx + sgn * 8.0, wy, z_center, 6.0, win_w, win_h, mat_idx=mat_glass)
                self.add_box(wx + sgn * 10.0, wy, z_center - win_h * 0.5 - 7.0, 18.0, win_w + 22.0, 10.0, mat_idx=mat_sill)
                self.add_box(wx + sgn * 8.0, wy, z_center + win_h * 0.5 + 8.0, 16.0, win_w + 20.0, 10.0, mat_idx=mat_frame)
            else:
                sgn = 1.0 if facing == "Y+" else -1.0
                wx, wy = cx + off, cy
                self.add_box(wx, wy + sgn * 4.0, z_center, win_w + 14.0, 12.0, win_h + 14.0, mat_idx=mat_frame)
                self.add_box(wx, wy + sgn * 8.0, z_center, win_w, 6.0, win_h, mat_idx=mat_glass)
                self.add_box(wx, wy + sgn * 10.0, z_center - win_h * 0.5 - 7.0, win_w + 22.0, 18.0, 10.0, mat_idx=mat_sill)
                self.add_box(wx, wy + sgn * 8.0, z_center + win_h * 0.5 + 8.0, win_w + 20.0, 16.0, 10.0, mat_idx=mat_frame)

    def add_arched_doorway(
        self, cx: float, cy: float, z_base: float, width: float, height: float,
        facing: str = "X+", mat_frame: int = 2, mat_door: int = 4, mat_arch: int = 0,
    ) -> None:
        if facing in ("X+", "X-"):
            sgn = 1.0 if facing == "X+" else -1.0
            self.add_box(cx + sgn * 6.0, cy, z_base + height * 0.5, 16.0, width + 32.0, height + 16.0, mat_idx=mat_arch)
            self.add_box(cx + sgn * 10.0, cy, z_base + height * 0.48, 12.0, width, height * 0.92, mat_idx=mat_door)
            self.add_box(cx + sgn * 12.0, cy - width * 0.5 - 10.0, z_base + height * 0.5, 22.0, 18.0, height + 20.0, mat_idx=mat_frame)
            self.add_box(cx + sgn * 12.0, cy + width * 0.5 + 10.0, z_base + height * 0.5, 22.0, 18.0, height + 20.0, mat_idx=mat_frame)
            self.add_arch(cx + sgn * 10.0, cy, z_base + height * 0.9, 24.0, width + 34.0, width * 0.35, segs=8, mat_idx=mat_arch)
        else:
            sgn = 1.0 if facing == "Y+" else -1.0
            self.add_box(cx, cy + sgn * 6.0, z_base + height * 0.5, width + 32.0, 16.0, height + 16.0, mat_idx=mat_arch)
            self.add_box(cx, cy + sgn * 10.0, z_base + height * 0.48, width, 12.0, height * 0.92, mat_idx=mat_door)
            self.add_arch(cx, cy + sgn * 10.0, z_base + height * 0.9, 24.0, width + 34.0, width * 0.35, segs=8, mat_idx=mat_arch, rz=90.0)

    def add_corrugated_awning(
        self, cx: float, cy: float, z_attach: float, span: float, depth: float,
        facing: str = "X+", mat_roof: int = 1, mat_post: int = 2,
    ) -> None:
        if facing in ("X+", "X-"):
            sgn = 1.0 if facing == "X+" else -1.0
            self.add_box(cx + sgn * depth * 0.5, cy, z_attach - 16.0, depth, span, 12.0, mat_idx=mat_roof, ry=sgn * 16.0)
            for py in (cy - span * 0.42, cy + span * 0.42):
                self.add_strut((cx, py, z_attach - 65.0), (cx + sgn * depth * 0.85, py, z_attach - 26.0), 6.0, mat_idx=mat_post)
        else:
            sgn = 1.0 if facing == "Y+" else -1.0
            self.add_box(cx, cy + sgn * depth * 0.5, z_attach - 16.0, span, depth, 12.0, mat_idx=mat_roof, rx=-sgn * 16.0)
            for px in (cx - span * 0.42, cx + span * 0.42):
                self.add_strut((px, cy, z_attach - 65.0), (px, cy + sgn * depth * 0.85, z_attach - 26.0), 6.0, mat_idx=mat_post)

    def add_exterior_stairs(
        self, cx: float, cy: float, z0: float, z1: float, width: float = 95.0,
        run_len: float = 240.0, mat_metal: int = 2,
    ) -> None:
        dz = max(20.0, z1 - z0)
        diag = math.hypot(run_len, dz)
        ang = math.degrees(math.atan2(dz, run_len))
        # Twin stringer beams + top landing + steps + handrails
        for sy in (cy - width * 0.46, cy + width * 0.46):
            self.add_box(cx, sy, z0 + dz * 0.5, diag, 10.0, 18.0, mat_idx=mat_metal, ry=-ang)
            self.add_strut((cx - run_len * 0.5, sy, z0 + 95.0), (cx + run_len * 0.5, sy, z1 + 95.0), 4.0, mat_idx=mat_metal)
            self.add_strut((cx - run_len * 0.5, sy, z0), (cx - run_len * 0.5, sy, z0 + 95.0), 4.0, mat_idx=mat_metal)
            self.add_strut((cx + run_len * 0.5, sy, z1), (cx + run_len * 0.5, sy, z1 + 95.0), 4.0, mat_idx=mat_metal)
        steps = max(4, int(dz / 28.0))
        for i in range(steps):
            frac = (i + 0.5) / steps
            self.add_box(cx - run_len * 0.5 + run_len * frac, cy, z0 + dz * frac, 34.0, width - 8.0, 8.0, mat_idx=mat_metal)
        self.add_box(cx + run_len * 0.5 + 45.0, cy, z1 - 6.0, 95.0, width + 10.0, 12.0, mat_idx=mat_metal)

    def add_rooftop_hvac(self, cx: float, cy: float, z_roof: float, scale: float = 1.0, mat_metal: int = 2, mat_trim: int = 4) -> None:
        s = scale
        self.add_box(cx, cy, z_roof + 26.0 * s, 110.0 * s, 78.0 * s, 52.0 * s, mat_idx=mat_metal)
        self.add_cylinder(cx - 22.0 * s, cy, z_roof + 56.0 * s, 22.0 * s, 22.0 * s, 12.0 * s, 10, mat_idx=mat_trim)
        self.add_cylinder(cx + 24.0 * s, cy, z_roof + 56.0 * s, 22.0 * s, 22.0 * s, 12.0 * s, 10, mat_idx=mat_trim)
        self.add_box(cx + 75.0 * s, cy, z_roof + 14.0 * s, 55.0 * s, 22.0 * s, 22.0 * s, mat_idx=mat_metal)

    def add_radar_dish(
        self, cx: float, cy: float, z_base: float, radius: float = 75.0, yaw_deg: float = 0.0,
        mat_ped: int = 2, mat_dish: int = 3,
    ) -> None:
        self.add_cylinder(cx, cy, z_base + 45.0, radius * 0.34, radius * 0.24, 90.0, 10, mat_idx=mat_ped)
        self.add_box(cx, cy, z_base + 98.0, radius * 0.55, radius * 0.42, 34.0, mat_idx=mat_ped, rz=yaw_deg)
        rad = math.radians(yaw_deg)
        dx, dy = math.cos(rad) * radius * 0.28, math.sin(rad) * radius * 0.28
        self.add_cylinder(cx + dx, cy + dy, z_base + 118.0, radius, radius * 0.18, radius * 0.36, 14,
                          mat_idx=mat_dish, ry=58.0, rz=yaw_deg)
        self.add_cylinder(cx + dx * 2.2, cy + dy * 2.2, z_base + 142.0, 5.0, 3.0, radius * 0.72, 8,
                          mat_idx=mat_ped, ry=58.0, rz=yaw_deg)

    def add_parapet_crenellations(
        self, cx: float, cy: float, z_top: float, w: float, d: float,
        merlon_h: float = 48.0, mat_wall: int = 0, mat_cap: int = 4,
    ) -> None:
        # Continuous low parapet curb + rhythmic merlons
        self.add_box(cx, cy - d * 0.47, z_top + 14.0, w, 30.0, 28.0, mat_idx=mat_wall)
        self.add_box(cx, cy + d * 0.47, z_top + 14.0, w, 30.0, 28.0, mat_idx=mat_wall)
        self.add_box(cx - w * 0.47, cy, z_top + 14.0, 30.0, d, 28.0, mat_idx=mat_wall)
        self.add_box(cx + w * 0.47, cy, z_top + 14.0, 30.0, d, 28.0, mat_idx=mat_wall)
        nx = max(3, int(w / 180.0))
        ny = max(3, int(d / 180.0))
        for i in range(nx):
            mx = cx - w * 0.44 + (w * 0.88 * i / max(1, nx - 1))
            self.add_box(mx, cy - d * 0.47, z_top + 28.0 + merlon_h * 0.5, 62.0, 34.0, merlon_h, mat_idx=mat_cap)
            self.add_box(mx, cy + d * 0.47, z_top + 28.0 + merlon_h * 0.5, 62.0, 34.0, merlon_h, mat_idx=mat_cap)
        for j in range(1, ny - 1):
            my = cy - d * 0.44 + (d * 0.88 * j / max(1, ny - 1))
            self.add_box(cx - w * 0.47, my, z_top + 28.0 + merlon_h * 0.5, 34.0, 62.0, merlon_h, mat_idx=mat_cap)
            self.add_box(cx + w * 0.47, my, z_top + 28.0 + merlon_h * 0.5, 34.0, 62.0, merlon_h, mat_idx=mat_cap)

    def add_sandbag_wall(
        self, x0: float, y0: float, x1: float, y1: float, z_base: float, courses: int = 3, mat_bag: int = 4,
    ) -> None:
        dx, dy = x1 - x0, y1 - y0
        length = math.hypot(dx, dy)
        if length < 30.0:
            return
        ang = math.degrees(math.atan2(dy, dx))
        bag_len = 56.0
        n = max(1, int(length / bag_len))
        for c in range(courses):
            cz = z_base + 11.0 + c * 21.0
            off = 0.5 * (c % 2)
            for i in range(n):
                frac = min(0.96, (i + 0.5 + off * 0.5) / n)
                bx = x0 + dx * frac
                by = y0 + dy * frac
                self.add_box(bx, by, cz, bag_len * 0.92, 34.0, 20.0, mat_idx=mat_bag, rz=ang)

    def add_jersey_barrier(self, cx: float, cy: float, z_base: float, length: float = 220.0, rz: float = 0.0, mat_conc: int = 0) -> None:
        self.add_frustum(cx, cy, z_base, length, 58.0, length - 12.0, 24.0, 88.0, mat_idx=mat_conc, rz=rz)

    def add_boat_hull(
        self, length: float, beam: float, height: float, tumblehome: float = 0.78, mat_idx: int = 1,
    ) -> None:
        stations = [
            (-0.50 * length, beam * 0.44, beam * 0.44 * tumblehome, 0.14 * height, height),
            (-0.22 * length, beam * 0.50, beam * 0.50 * tumblehome, 0.00 * height, height),
            ( 0.12 * length, beam * 0.46, beam * 0.46 * tumblehome, 0.00 * height, height * 1.03),
            ( 0.36 * length, beam * 0.22, beam * 0.26 * tumblehome, 0.08 * height, height * 1.12),
            ( 0.50 * length, 4.0,         4.0,                      0.45 * height, height * 1.24),
        ]
        rings = []
        for x, wb, wt, zb, zt in stations:
            pts = [(x, -wb, zb + 16.0), (x, 0.0, zb), (x, wb, zb + 16.0), (x, wt, zt), (x, -wt, zt)]
            rings.append([self.bm.verts.new(p) for p in pts])
        for s in range(len(rings) - 1):
            r0, r1 = rings[s], rings[s + 1]
            for i in range(5):
                j = (i + 1) % 5
                f = self.bm.faces.new([r0[i], r0[j], r1[j], r1[i]])
                f.material_index = mat_idx
                f.smooth = False
        self.bm.faces.new(list(reversed(rings[0]))).material_index = mat_idx
        self.bm.faces.new(rings[-1]).material_index = mat_idx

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
            ring = [
                self.bm.verts.new((x, math.cos(2.0 * math.pi * i / segs) * r, radius + math.sin(2.0 * math.pi * i / segs) * r * 0.92))
                for i in range(segs)
            ]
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

    def _map_untextured_mat_to_bloc_slot(self, mat_name: str) -> int:
        low = mat_name.lower()
        if any(k in low for k in ("window", "glass", "optic", "solar", "dish", "drive")):
            return 3
        if any(k in low for k in ("metal", "black", "steel", "flange", "iron", "pipe", "grey_trim")):
            return 2
        if any(k in low for k in ("wood", "sack", "sandbag", "fabric", "yellow", "barracks_a", "trim")):
            return 4
        if any(k in low for k in ("roof", "dach", "main_color", "main", "armor", "material.001")):
            return 1
        return 0

    def _import_and_join_baked(self, bpy, main_obj, baked_dir: Path, mats: List, shift_cx: float, shift_cy: float, shift_min_z: float) -> None:
        if not self.baked_placements:
            return
        for spec in self.baked_placements:
            glb_path = baked_dir / str(spec["glb_name"])
            if not glb_path.is_file():
                continue
            before_objs = set(bpy.data.objects)
            bpy.ops.import_scene.gltf(filepath=str(glb_path))
            imported = [o for o in bpy.data.objects if o not in before_objs and o.type == "MESH"]
            non_mesh = [o for o in bpy.data.objects if o not in before_objs and o.type != "MESH"]
            for o in imported:
                wm = o.matrix_world.copy()
                o.parent = None
                o.matrix_world = wm
            for o in non_mesh:
                bpy.data.objects.remove(o, do_unlink=True)
            if not imported:
                continue

            bpy.ops.object.select_all(action="DESELECT")
            for o in imported:
                o.select_set(True)
            bpy.context.view_layer.objects.active = imported[0]
            if len(imported) > 1:
                bpy.ops.object.join()
            part = bpy.context.view_layer.objects.active
            bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

            # Strip stray ground skirts / terrain slabs if specified
            strip_mats = spec["strip_mats"]
            if strip_mats:
                strip_indices = {
                    idx
                    for idx, m in enumerate(part.data.materials)
                    if m and any(sm in m.name.lower() for sm in strip_mats)
                }
                if strip_indices:
                    bm_p = self.bmesh.new()
                    bm_p.from_mesh(part.data)
                    del_faces = [f for f in bm_p.faces if f.material_index in strip_indices]
                    if del_faces and len(del_faces) < len(bm_p.faces):
                        self.bmesh.ops.delete(bm_p, geom=del_faces, context="FACES")
                        loose = [v for v in bm_p.verts if not v.link_faces]
                        if loose:
                            self.bmesh.ops.delete(bm_p, geom=loose, context="VERTS")
                        bm_p.to_mesh(part.data)
                    bm_p.free()

            # Optional clean decimation for heavy props (e.g., 16k-vert crate)
            dec_ratio = float(spec["decimate_ratio"])
            if dec_ratio < 0.99 and len(part.data.vertices) > 2500:
                mod = part.modifiers.new("PropDecimate", "DECIMATE")
                mod.ratio = dec_ratio
                bpy.ops.object.modifier_apply(modifier="PropDecimate")

            # Rotate Z, normalize pivot (XY center, min_z=0), scale to target_span_cm * 0.01 (meters)
            rz = float(spec["rz"])
            if abs(rz) > 1e-3:
                rot = self.Matrix.Rotation(math.radians(rz), 4, "Z")
                for v in part.data.vertices:
                    v.co = rot @ v.co

            xs = [v.co.x for v in part.data.vertices]
            ys = [v.co.y for v in part.data.vertices]
            zs = [v.co.z for v in part.data.vertices]
            if not xs:
                bpy.data.objects.remove(part, do_unlink=True)
                continue
            sx_raw = max(xs) - min(xs)
            sy_raw = max(ys) - min(ys)
            sz_raw = max(zs) - min(zs)
            span_axis = spec["span_axis"]
            if span_axis == "x":
                ref_raw = max(sx_raw, 1e-4)
            elif span_axis == "y":
                ref_raw = max(sy_raw, 1e-4)
            elif span_axis == "z":
                ref_raw = max(sz_raw, 1e-4)
            else:
                ref_raw = max(sx_raw, sy_raw, 1e-4)

            target_m = float(spec["target_span_cm"]) * 0.01
            scale = target_m / ref_raw
            px_c = 0.5 * (min(xs) + max(xs))
            py_c = 0.5 * (min(ys) + max(ys))
            pz_min = min(zs)

            tx_m = (float(spec["cx"]) - shift_cx) * 0.01
            ty_m = (float(spec["cy"]) - shift_cy) * 0.01
            tz_m = (float(spec["z_bot"]) - shift_min_z) * 0.01

            for v in part.data.vertices:
                v.co.x = (v.co.x - px_c) * scale + tx_m
                v.co.y = (v.co.y - py_c) * scale + ty_m
                v.co.z = (v.co.z - pz_min) * scale + tz_m

            # Map untextured props into the 5 clean bloc material slots + metric box UVs
            if spec["map_to_bloc_slots"]:
                old_mats = list(part.data.materials)
                slot_map = {
                    i: self._map_untextured_mat_to_bloc_slot(m.name if m else "")
                    for i, m in enumerate(old_mats)
                }
                bm_p = self.bmesh.new()
                bm_p.from_mesh(part.data)
                for f in bm_p.faces:
                    f.material_index = slot_map.get(f.material_index, 0)
                for v in bm_p.verts:
                    v.co *= 100.0
                _apply_metric_box_uvs(bm_p, METRIC_UV_SCALE_CM)
                for v in bm_p.verts:
                    v.co *= 0.01
                bm_p.to_mesh(part.data)
                bm_p.free()
                part.data.materials.clear()
                for m in mats:
                    part.data.materials.append(m)

            part.data.update()
            bpy.ops.object.select_all(action="DESELECT")
            main_obj.select_set(True)
            part.select_set(True)
            bpy.context.view_layer.objects.active = main_obj
            bpy.ops.object.join()

    def finalize_object(self, bpy, baked_dir: Path, name: str, mats: List, center_xy: bool = True):
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)

        xs = [v.co.x for v in self.bm.verts]
        ys = [v.co.y for v in self.bm.verts]
        zs = [v.co.z for v in self.bm.verts]
        cx = 0.5 * (min(xs) + max(xs)) if (center_xy and xs) else 0.0
        cy = 0.5 * (min(ys) + max(ys)) if (center_xy and ys) else 0.0
        min_z = min(zs) if zs else 0.0

        # Shift in centimeters first, apply true world-space metric box UVs (240 cm scale), THEN convert cm -> m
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

        self._import_and_join_baked(bpy, obj, baked_dir, mats, cx, cy, min_z)
        obj.data.update()
        return obj


# ------------------------------------------------------------------------------
# Bloc-Specific Architectural Building Generators (60 Distinct CoH3 Meshes)
# ------------------------------------------------------------------------------
def _add_bloc_plinth(b: BMeshBuilder, bloc: str, w: float, d: float, h: float = 55.0) -> None:
    if bloc == "W":
        b.add_frustum(0, 0, 0, w, d, w * 0.95, d * 0.95, h, mat_idx=0)
        b.add_jersey_barrier(-w * 0.44, -d * 0.30, h, length=180.0, rz=90.0, mat_conc=0)
        b.add_jersey_barrier(-w * 0.44,  d * 0.30, h, length=180.0, rz=90.0, mat_conc=0)
        b.add_box(0,  d * 0.46, h + 16, w * 0.78, 22, 32, mat_idx=4)
        b.add_box(0, -d * 0.46, h + 16, w * 0.78, 22, 32, mat_idx=4)
    elif bloc == "E":
        b.add_box(0, 0, h * 0.5, w, d, h, mat_idx=0)
        b.add_box(0, 0, h + 12, w * 0.92, d * 0.92, 24, mat_idx=1)
        b.add_box(0, d * 0.46, h + 32, w * 0.72, 26, 36, mat_idx=0)
    elif bloc == "M":
        b.add_frustum(0, 0, 0, w, d, w * 0.93, d * 0.93, h * 1.1, mat_idx=0)
        b.add_parapet_crenellations(0, 0, h * 1.1, w * 0.91, d * 0.91, merlon_h=44.0, mat_wall=0, mat_cap=4)
    else:  # "P"
        b.add_prism(0, 0, 0, 8, max(w, d) * 0.56, max(w, d) * 0.52, h * 1.05, mat_idx=1, rz=22.5)
        b.add_prism(0, 0, h * 1.05, 8, max(w, d) * 0.53, max(w, d) * 0.53, 20, mat_idx=4, rz=22.5)


def build_bloc_building(b: BMeshBuilder, bloc: str, bkey: str) -> None:
    if bkey == "hq":
        _add_bloc_plinth(b, bloc, 1680, 1340, 65)
        if bloc == "W":
            b.add_frustum(-210, 0, 65, 920, 860, 840, 780, 320, mat_idx=0)
            b.add_pilasters_and_cornice(-210, 0, 65, 860, 800, 320, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_pitched_roof(-210, 0, 385, 880, 820, 135, overhang=32, mat_roof=1, mat_gable=0, mat_eave=4)
            b.add_window_row(215, 0, 250, 3, 200, 95, 78, facing="X+", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_window_row(-210, -405, 250, 3, 210, 105, 78, facing="Y-", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_arched_doorway(215, -180, 65, 130, 190, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)
            b.add_box(390, 250, 82, 480, 480, 28, mat_idx=0)
            b.add_cylinder(390, 250, 98, 195, 195, 10, 16, mat_idx=4)
            b.add_rooftop_hvac(-240, 160, 490, scale=1.1, mat_metal=2, mat_trim=4)
            b.add_radar_dish(-340, -180, 470, radius=75, yaw_deg=30, mat_ped=2, mat_dish=3)
            b.add_lattice_tower(-470, 240, 385, 920, 72, 22, tiers=4, strut_r=10, mat_idx=2)
        elif bloc == "E":
            b.add_box(-160, 0, 255, 980, 900, 380, mat_idx=0)
            b.add_pilasters_and_cornice(-160, 0, 65, 980, 900, 380, bays_x=4, bays_y=3, mat_trim=0, mat_cornice=1)
            b.add_hipped_roof(-160, 0, 445, 960, 880, 115, overhang=26, mat_roof=1, mat_eave=2)
            b.add_window_row(330, 0, 275, 4, 175, 80, 65, facing="X+", mat_frame=2, mat_glass=3, mat_sill=1)
            b.add_arched_doorway(330, 0, 65, 160, 200, facing="X+", mat_frame=2, mat_door=1, mat_arch=0)
            b.add_corrugated_awning(330, 0, 280, 260, 120, facing="X+", mat_roof=1, mat_post=2)
            b.add_box(460, -180, 110, 440, 480, 90, mat_idx=0)
            b.add_cylinder(460, -180, 162, 175, 175, 12, 14, mat_idx=4)
            b.add_exterior_stairs(-160, -495, 65, 320, width=90, run_len=260, mat_metal=2)
            b.add_lattice_tower(-350, 0, 565, 1090, 92, 26, tiers=4, strut_r=12, mat_idx=2)
            b.add_radar_dish(-350, 0, 1050, radius=70, yaw_deg=15, mat_ped=2, mat_dish=3)
        elif bloc == "M":
            # Kitbashed real ME baked HQ compound + stone bastion & sandbags & comms mast
            b.queue_baked("b_hq_me.glb", -140, 0, 65, target_span_cm=1180, rz=0.0)
            b.queue_baked("sandbag.glb", 490, -280, 65, target_span_cm=280, rz=82.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 490,  280, 65, target_span_cm=280, rz=-82.0, map_to_bloc_slots=True)
            b.queue_baked("crate.glb", 440, -450, 65, target_span_cm=190, rz=14.0, decimate_ratio=0.25)
            b.queue_baked("barrel.glb", 540, -430, 65, target_span_cm=65, rz=0.0)
            b.add_box(420, 0, 90, 380, 380, 40, mat_idx=1)
            b.add_cylinder(420, 0, 114, 145, 145, 10, 14, mat_idx=4)
            b.add_lattice_tower(-540, -420, 65, 920, 82, 24, tiers=4, strut_r=10, mat_idx=2)
            b.add_radar_dish(-540, -420, 890, radius=65, yaw_deg=35, mat_ped=2, mat_dish=3)
        else:  # "P"
            b.add_prism(-140, 0, 65, 8, 560, 490, 320, mat_idx=0, rz=22.5)
            b.add_prism(-140, 0, 385, 8, 540, 540, 42, mat_idx=1, rz=22.5)
            b.add_prism(-140, 0, 427, 6, 320, 250, 210, mat_idx=1)
            b.add_box(-140, 0, 550, 250, 250, 130, mat_idx=3)
            b.add_window_row(305, 0, 235, 3, 155, 85, 68, facing="X+", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_corrugated_awning(-140, -455, 380, 440, 110, facing="Y-", mat_roof=1, mat_post=2)
            b.add_cylinder(440, 0, 118, 225, 225, 45, 16, mat_idx=0)
            b.add_cylinder(440, 0, 146, 185, 185, 10, 16, mat_idx=4)
            b.add_lattice_tower(-140, 0, 640, 1060, 75, 20, tiers=4, strut_r=9, mat_idx=2)

    elif bkey == "barracks":
        _add_bloc_plinth(b, bloc, 1340, 1000, 45)
        if bloc == "W":
            for sy in (-195, 195):
                b.add_box(-180, sy, 175, 660, 310, 260, mat_idx=0)
                b.add_pilasters_and_cornice(-180, sy, 45, 660, 310, 260, bays_x=3, bays_y=2, mat_trim=0, mat_cornice=4)
                b.add_pitched_roof(-180, sy, 305, 660, 310, 88, overhang=26, mat_roof=1, mat_gable=0, mat_eave=4)
                b.add_window_row(-180, sy - 158 if sy < 0 else sy + 158, 195, 3, 180, 84, 68,
                                 facing="Y-" if sy < 0 else "Y+", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_box(270, 0, 160, 360, 700, 230, mat_idx=0)
            b.add_arched_doorway(450, 0, 45, 140, 180, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)
            b.add_corrugated_awning(450, 0, 250, 340, 120, facing="X+", mat_roof=1, mat_post=2)
            b.add_rooftop_hvac(270, 0, 275, scale=1.0, mat_metal=2, mat_trim=4)
        elif bloc == "E":
            for sy in (-210, 210):
                b.add_arch(-160, sy, 45, 760, 360, 265, mat_idx=1)
                b.add_window_row(-160, sy - 180 if sy < 0 else sy + 180, 145, 3, 190, 72, 54,
                                 facing="Y-" if sy < 0 else "Y+", mat_frame=2, mat_glass=3, mat_sill=0)
            b.add_box(340, 0, 175, 280, 740, 260, mat_idx=0)
            b.add_pilasters_and_cornice(340, 0, 45, 280, 740, 260, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_arched_doorway(480, 0, 45, 150, 185, facing="X+", mat_frame=2, mat_door=1, mat_arch=0)
            b.add_sandbag_wall(540, -340, 540, -140, 45, courses=3, mat_bag=4)
            b.add_sandbag_wall(540,  140, 540,  340, 45, courses=3, mat_bag=4)
        elif bloc == "M":
            # Kitbashed real ME baked barracks (strip huge SAND_02 ground skirt!) + tent + sandbags + crates
            b.queue_baked("b_barr_me.glb", -140, -40, 45, target_span_cm=960, rz=0.0, strip_mats=("sand_02",))
            b.queue_baked("tent.glb", 350, 210, 45, target_span_cm=420, rz=90.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 490, -210, 45, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
            b.queue_baked("crate.glb", 420, -350, 45, target_span_cm=180, rz=22.0, decimate_ratio=0.25)
            b.queue_baked("barrel.glb", 510, -340, 45, target_span_cm=64, rz=0.0)
            b.add_parapet_crenellations(-140, -40, 45, 980, 820, merlon_h=40.0, mat_wall=0, mat_cap=4)
        else:  # "P"
            b.add_box(-140, 0, 185, 760, 680, 280, mat_idx=0)
            b.add_pilasters_and_cornice(-140, 0, 45, 760, 680, 280, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_hipped_roof(-140, 0, 325, 760, 680, 125, overhang=48, mat_roof=1, mat_eave=4)
            b.add_window_row(-140, -344, 195, 3, 200, 110, 72, facing="Y-", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_window_row(-140,  344, 195, 3, 200, 110, 72, facing="Y+", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_box(360, 0, 130, 260, 580, 170, mat_idx=1)
            b.add_arched_doorway(490, 0, 45, 145, 165, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)

    elif bkey == "factory":
        _add_bloc_plinth(b, bloc, 1640, 1180, 50)
        if bloc == "W":
            b.add_frustum(-120, 0, 50, 1080, 860, 1020, 800, 360, mat_idx=0)
            b.add_pilasters_and_cornice(-120, 0, 50, 1040, 820, 360, bays_x=4, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_pitched_roof(-120, 0, 410, 1040, 820, 140, overhang=34, mat_roof=1, mat_gable=0, mat_eave=4)
            b.add_window_row(-120, -415, 290, 4, 210, 120, 68, facing="Y-", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_window_row(-120,  415, 290, 4, 210, 120, 68, facing="Y+", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_box(405, 0, 195, 80, 460, 280, mat_idx=2)
            b.add_corrugated_awning(405, 0, 365, 520, 180, facing="X+", mat_roof=1, mat_post=2)
            b.add_box(550, 0, 230, 340, 580, 34, mat_idx=2)
            b.add_box(610, -260, 140, 45, 45, 180, mat_idx=4)
            b.add_box(610,  260, 140, 45, 45, 180, mat_idx=4)
            b.add_cylinder(-440, 290, 390, 55, 42, 340, 12, mat_idx=2)
            b.add_exterior_stairs(-120, -460, 50, 380, width=90, run_len=280, mat_metal=2)
        elif bloc == "E":
            b.add_arch(-100, 0, 50, 1120, 840, 410, mat_idx=0)
            b.add_box(465, 0, 185, 60, 480, 270, mat_idx=2)
            b.add_corrugated_awning(465, 0, 355, 520, 150, facing="X+", mat_roof=1, mat_post=2)
            b.add_cylinder(-460, -280, 380, 68, 52, 420, 12, mat_idx=2)
            b.add_cylinder(-460,  280, 380, 68, 52, 420, 12, mat_idx=4)
            b.add_rooftop_hvac(-80, 0, 445, scale=1.2, mat_metal=2, mat_trim=4)
            b.add_exterior_stairs(-360, -455, 50, 310, width=85, run_len=240, mat_metal=2)
        elif bloc == "M":
            # Kitbashed real ME baked factory (strip flat lambert6 quad!) + crane gantry + barrels/crates
            b.queue_baked("b_fact_me.glb", -140, 0, 50, target_span_cm=1180, rz=0.0, strip_mats=("lambert6",))
            b.queue_baked("b_crane.glb", 420, -320, 50, target_span_cm=760, rz=-90.0, span_axis="z", map_to_bloc_slots=True)
            b.queue_baked("crate.glb", 540, 220, 50, target_span_cm=190, rz=12.0, decimate_ratio=0.25)
            b.queue_baked("barrel.glb", 520, 340, 50, target_span_cm=66, rz=0.0)
            b.queue_baked("barrel.glb", 590, 340, 50, target_span_cm=66, rz=0.0)
            b.add_jersey_barrier(660, -180, 50, length=210, rz=90.0, mat_conc=0)
            b.add_jersey_barrier(660,  180, 50, length=210, rz=90.0, mat_conc=0)
        else:  # "P"
            b.add_box(-100, 0, 220, 1060, 840, 340, mat_idx=0)
            b.add_pilasters_and_cornice(-100, 0, 50, 1060, 840, 340, bays_x=4, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_hipped_roof(-100, 0, 390, 1060, 840, 120, overhang=42, mat_roof=1, mat_eave=4)
            b.add_box(100, 0, 515, 640, 380, 36, mat_idx=3)
            b.add_box(435, 0, 180, 60, 460, 260, mat_idx=2)
            b.add_corrugated_awning(435, 0, 345, 500, 140, facing="X+", mat_roof=1, mat_post=2)
            b.add_cylinder(-450, 280, 390, 48, 38, 340, 10, mat_idx=2)

    elif bkey == "gen":
        _add_bloc_plinth(b, bloc, 1080, 900, 45)
        if bloc == "W":
            b.add_box(-180, 0, 165, 520, 640, 240, mat_idx=0)
            b.add_pilasters_and_cornice(-180, 0, 45, 520, 640, 240, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_pitched_roof(-180, 0, 285, 520, 640, 80, overhang=24, mat_roof=1, mat_gable=0, mat_eave=4)
            b.add_window_row(-442, 0, 175, 3, 170, 82, 58, facing="X-", mat_frame=2, mat_glass=3, mat_sill=4)
            b.add_cylinder(220, -180, 200, 125, 110, 280, 14, mat_idx=2)
            b.add_cylinder(220,  180, 200, 125, 110, 280, 14, mat_idx=2)
            b.add_box(120, 0, 220, 220, 420, 32, mat_idx=4)
        elif bloc == "E":
            b.add_cylinder(-180, -180, 270, 155, 105, 450, 14, mat_idx=0)
            b.add_cylinder(-180,  180, 270, 155, 105, 450, 14, mat_idx=0)
            b.add_cylinder(-180, -180, 470, 112, 112, 30, 14, mat_idx=4)
            b.add_cylinder(-180,  180, 470, 112, 112, 30, 14, mat_idx=4)
            b.add_box(220, 0, 175, 360, 560, 260, mat_idx=0)
            b.add_pilasters_and_cornice(220, 0, 45, 360, 560, 260, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=1)
            b.add_window_row(402, 0, 195, 3, 150, 74, 58, facing="X+", mat_frame=2, mat_glass=3, mat_sill=4)
        elif bloc == "M":
            b.add_box(-180, 0, 165, 520, 660, 240, mat_idx=0)
            b.add_pilasters_and_cornice(-180, 0, 45, 520, 660, 240, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_pitched_roof(-180, 0, 285, 520, 660, 82, overhang=26, mat_roof=1, mat_gable=0, mat_eave=4)
            b.add_arched_doorway(-442, 0, 45, 130, 175, facing="X-", mat_frame=2, mat_door=4, mat_arch=0)
            b.queue_baked("watertower.glb", 260, -210, 45, target_span_cm=540, rz=0.0, span_axis="z")
            b.queue_baked("barrel.glb", 260, 180, 45, target_span_cm=70, rz=0.0)
            b.queue_baked("barrel.glb", 335, 180, 45, target_span_cm=70, rz=0.0)
            b.add_cylinder(200, 190, 190, 95, 82, 260, 12, mat_idx=2)
        else:  # "P"
            b.add_box(-180, 0, 165, 480, 640, 240, mat_idx=0)
            b.add_pilasters_and_cornice(-180, 0, 45, 480, 640, 240, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_hipped_roof(-180, 0, 285, 480, 640, 80, overhang=32, mat_roof=1, mat_eave=4)
            for iy in (-210, 0, 210):
                b.add_box(190, iy, 230, 420, 160, 26, mat_idx=3, ry=-24)
            b.add_cylinder(-180, 0, 420, 95, 80, 120, 8, mat_idx=2)

    elif bkey == "airfield":
        b.add_box(0, -180, 14, 2360, 760, 28, mat_idx=0 if bloc != "M" else 1)
        for ix in range(-900, 1000, 300):
            b.add_box(ix, -180, 30, 150, 28, 6, mat_idx=4)
        if bloc == "W":
            b.add_frustum(-540, 440, 0, 860, 560, 790, 500, 300, mat_idx=0)
            b.add_pitched_roof(-540, 440, 300, 800, 520, 95, overhang=26, mat_roof=1, mat_gable=0, mat_eave=4)
            b.add_box(-130, 440, 140, 55, 360, 240, mat_idx=2)
            b.add_corrugated_awning(-130, 440, 290, 400, 110, facing="X+", mat_roof=1, mat_post=2)
            b.add_frustum(560, 440, 0, 320, 320, 240, 240, 540, mat_idx=0)
            b.add_frustum(560, 440, 540, 240, 240, 330, 330, 130, mat_idx=3)
            b.add_box(560, 440, 690, 360, 360, 28, mat_idx=1)
            b.add_radar_dish(560, 440, 704, radius=62, yaw_deg=45, mat_ped=2, mat_dish=3)
        elif bloc == "E":
            b.add_arch(-520, 450, 0, 880, 560, 320, mat_idx=0)
            b.add_corrugated_awning(-80, 450, 260, 380, 110, facing="X+", mat_roof=1, mat_post=2)
            b.add_cylinder(560, 440, 300, 135, 115, 600, 12, mat_idx=0)
            b.add_cylinder(560, 440, 630, 175, 195, 110, 12, mat_idx=3)
            b.add_radar_dish(560, 440, 685, radius=60, yaw_deg=20, mat_ped=2, mat_dish=3)
        elif bloc == "M":
            b.add_box(-520, 440, 150, 840, 540, 300, mat_idx=0)
            b.add_pilasters_and_cornice(-520, 440, 0, 840, 540, 300, bays_x=3, bays_y=2, mat_trim=0, mat_cornice=4)
            b.add_arch(-520, 440, 300, 820, 460, 110, mat_idx=1)
            b.add_frustum(560, 440, 0, 360, 360, 260, 260, 520, mat_idx=0)
            b.add_box(560, 440, 560, 300, 300, 90, mat_idx=3)
            b.add_box(560, 440, 620, 340, 340, 24, mat_idx=1)
            b.queue_baked("b_radar.glb", 560, 440, 632, target_span_cm=175, rz=30.0, map_to_bloc_slots=True)
            b.queue_baked("barrel.glb", 260, 420, 0, target_span_cm=70, rz=0.0)
            b.queue_baked("sandbag.glb", 320, 280, 0, target_span_cm=240, rz=0.0, map_to_bloc_slots=True)
        else:  # "P"
            b.add_box(-520, 450, 150, 860, 560, 300, mat_idx=0)
            b.add_hipped_roof(-520, 450, 300, 860, 560, 105, overhang=38, mat_roof=1, mat_eave=4)
            b.add_prism(560, 440, 0, 8, 175, 135, 560, mat_idx=1)
            b.add_prism(560, 440, 560, 8, 140, 210, 130, mat_idx=3)
            b.add_radar_dish(560, 440, 690, radius=62, yaw_deg=-25, mat_ped=2, mat_dish=3)

    elif bkey == "turret":
        _add_bloc_plinth(b, bloc, 540, 540, 55)
        b.add_prism(0, 0, 55, 8 if bloc != "M" else 6, 225, 185, 135, mat_idx=0)
        if bloc == "W":
            b.add_frustum(0, 0, 190, 265, 225, 195, 165, 120, mat_idx=1)
            b.add_dome(-40, 40, 310, 52, mat_idx=3)
            b.add_sandbag_wall(220, -210, 220, 210, 55, courses=2, mat_bag=4)
        elif bloc == "E":
            b.add_dome(0, 0, 190, 155, mat_idx=1, z_scale=0.68)
            b.add_box(0, 0, 265, 140, 210, 35, mat_idx=4)
        elif bloc == "M":
            b.add_box(0, 0, 245, 250, 230, 115, mat_idx=1)
            b.queue_baked("sandbag.glb", 210, -140, 55, target_span_cm=220, rz=65.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 210,  140, 55, target_span_cm=220, rz=-65.0, map_to_bloc_slots=True)
        else:  # "P"
            b.add_prism(0, 0, 190, 8, 155, 125, 120, mat_idx=0)
            b.add_box(0, 0, 315, 120, 120, 45, mat_idx=3)
        b.add_cylinder(210, -34, 245, 16, 12, 260, 10, mat_idx=2, ry=90)
        b.add_cylinder(210,  34, 245, 16, 12, 260, 10, mat_idx=2, ry=90)

    elif bkey == "sam":
        _add_bloc_plinth(b, bloc, 640, 640, 55)
        b.add_prism(0, 0, 55, 8, 225, 190, 135, mat_idx=0)
        b.add_box(-20, 0, 235, 185, 245, 90, mat_idx=2)
        cols = (-70, 0, 70) if bloc in ("E", "P") else (-55, 55)
        for cy in cols:
            for cz_off in (0, 65):
                b.add_cylinder(35, cy, 310 + cz_off, 26, 26, 260, 10, mat_idx=4 if bloc == "W" else 1, ry=52)
        if bloc == "M":
            b.queue_baked("b_radar.glb", -140, 0, 235, target_span_cm=160, rz=0.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 260, 0, 55, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
        else:
            b.add_radar_dish(-140, 0, 235, radius=62, yaw_deg=0, mat_ped=2, mat_dish=3)

    elif bkey == "uplink":
        _add_bloc_plinth(b, bloc, 1380, 1380, 60)
        if bloc == "W":
            b.add_frustum(0, 0, 60, 1080, 1080, 880, 880, 220, mat_idx=0)
            b.add_pilasters_and_cornice(0, 0, 60, 960, 960, 220, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
            b.add_box(-260, 0, 295, 340, 580, 36, mat_idx=2)
            b.add_box( 260, 0, 295, 340, 580, 36, mat_idx=2)
            b.add_lattice_tower(-380, -340, 280, 880, 110, 45, tiers=4, strut_r=14, mat_idx=4)
            b.add_dome(340, 340, 280, 140, mat_idx=3)
        elif bloc == "E":
            b.add_prism(0, 0, 60, 8, 560, 460, 240, mat_idx=0)
            b.add_cylinder(0, 0, 310, 260, 260, 35, 16, mat_idx=2)
            b.add_cylinder(0, 0, 540, 55, 42, 460, 12, mat_idx=4)
            b.add_lattice_tower(-320, 0, 300, 860, 95, 45, tiers=4, strut_r=12, mat_idx=2)
        elif bloc == "M":
            b.add_frustum(0, 0, 60, 1120, 1120, 920, 920, 260, mat_idx=0)
            b.add_parapet_crenellations(0, 0, 320, 900, 900, merlon_h=44.0, mat_wall=0, mat_cap=4)
            b.add_box(0, 0, 330, 540, 540, 36, mat_idx=2)
            b.add_cylinder(0, 0, 500, 45, 32, 340, 10, mat_idx=2, ry=25)
            b.queue_baked("b_radar.glb", -340, 340, 320, target_span_cm=220, rz=45.0, map_to_bloc_slots=True)
            b.add_lattice_tower(360, -340, 320, 860, 88, 30, tiers=4, strut_r=10, mat_idx=2)
        else:  # "P"
            b.add_prism(0, 0, 60, 8, 580, 480, 240, mat_idx=1)
            b.add_box(0, 0, 325, 620, 620, 50, mat_idx=0)
            for vx in (-160, 0, 160):
                for vy in (-160, 0, 160):
                    b.add_box(vx, vy, 360, 110, 110, 24, mat_idx=4 if (vx == 0 and vy == 0) else 2)
            b.add_prism(0, -400, 300, 8, 120, 80, 520, mat_idx=3)

    elif bkey == "radio":
        _add_bloc_plinth(b, bloc, 780, 780, 45)
        b.add_box(0, 0, 145, 480, 480, 200, mat_idx=0)
        b.add_pilasters_and_cornice(0, 0, 45, 480, 480, 200, bays_x=2, bays_y=2, mat_trim=0, mat_cornice=4)
        b.add_arched_doorway(242, 0, 45, 110, 155, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)
        b.add_window_row(0, -242, 165, 2, 190, 75, 58, facing="Y-", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_lattice_tower(0, 0, 245, 1180, 175, 42, tiers=5, strut_r=12, mat_idx=2)
        if bloc == "W":
            b.add_dome(0, 0, 1210, 125, mat_idx=3)
            b.add_cylinder(0, 0, 1380, 10, 4, 160, 8, mat_idx=4)
        elif bloc == "E":
            b.add_box(0, 0, 1240, 50, 340, 130, mat_idx=3, rz=20)
            b.add_cylinder(0, 0, 1380, 14, 5, 180, 8, mat_idx=4)
        elif bloc == "M":
            b.queue_baked("b_radar.glb", 0, 0, 1180, target_span_cm=190, rz=0.0, map_to_bloc_slots=True)
            b.queue_baked("crate.glb", 260, -220, 45, target_span_cm=160, rz=10.0, decimate_ratio=0.25)
        else:  # "P"
            b.add_prism(0, 0, 1180, 8, 130, 95, 140, mat_idx=3)
            b.add_cylinder(0, 0, 1380, 12, 4, 160, 8, mat_idx=4)

    elif bkey == "depot":
        _add_bloc_plinth(b, bloc, 1280, 980, 45)
        b.add_box(-260, 0, 165, 520, 680, 240, mat_idx=0)
        b.add_pilasters_and_cornice(-260, 0, 45, 520, 680, 240, bays_x=2, bays_y=3, mat_trim=0, mat_cornice=4)
        b.add_pitched_roof(-260, 0, 285, 520, 680, 85, overhang=26, mat_roof=1, mat_gable=0, mat_eave=4)
        b.add_corrugated_awning(0, 0, 250, 560, 135, facing="X+", mat_roof=1, mat_post=2)
        b.add_box(40, 0, 105, 140, 620, 120, mat_idx=1)
        for ty in (-220, 220):
            b.add_cylinder(260, ty, 170, 100, 100, 410, 14, mat_idx=4 if bloc == "W" else 2, ry=90)
        if bloc == "M":
            b.queue_baked("crate.glb", 260, 0, 45, target_span_cm=190, rz=0.0, decimate_ratio=0.25)
            b.queue_baked("barrel.glb", 380, -35, 45, target_span_cm=66, rz=0.0)
            b.queue_baked("barrel.glb", 380,  35, 45, target_span_cm=66, rz=0.0)
            b.queue_baked("sandbag.glb", 540, 0, 45, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
        else:
            for cx, cy, cz in [(220, 0, 85), (340, 0, 85), (280, 0, 165)]:
                b.add_box(cx, cy, cz, 105, 120, 80, mat_idx=4)

    elif bkey == "econ":
        _add_bloc_plinth(b, bloc, 1300, 1000, 40)
        b.add_box(-220, 0, 195, 620, 740, 310, mat_idx=0)
        b.add_pilasters_and_cornice(-220, 0, 40, 620, 740, 310, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
        b.add_hipped_roof(-220, 0, 350, 620, 740, 95, overhang=32, mat_roof=1, mat_eave=4)
        b.add_window_row(-532, 0, 210, 3, 210, 110, 82, facing="X-", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_arched_doorway(92, 0, 40, 160, 200, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)
        for cx, cy, cz, m in [(290, -220, 120, 4), (290, 20, 120, 1), (290, 260, 120, 2), (290, -100, 280, 3)]:
            b.add_box(cx, cy, cz, 420, 190, 160, mat_idx=m)
        if bloc == "M":
            b.queue_baked("tent.glb", 290, 20, 200, target_span_cm=340, rz=0.0, map_to_bloc_slots=True)
            b.queue_baked("crate.glb", 540, -220, 40, target_span_cm=180, rz=15.0, decimate_ratio=0.25)

    elif bkey == "shipyard":
        b.add_box(0, -280, 40, 2100, 340, 80, mat_idx=0)
        b.add_box(0,  280, 40, 2100, 340, 80, mat_idx=0)
        b.add_box(-860, 0, 145, 360, 900, 210, mat_idx=0)
        b.add_pitched_roof_y(-860, 0, 250, 360, 900, 85, overhang=26, mat_roof=1, mat_gable=0, mat_eave=4)
        b.add_box(0, 0, 16, 1760, 260, 32, mat_idx=2)
        if bloc == "M":
            b.queue_baked("b_crane.glb", -240, -300, 80, target_span_cm=860, rz=0.0, span_axis="z", map_to_bloc_slots=True)
            b.queue_baked("b_dock.glb", 420, 280, 80, target_span_cm=420, rz=90.0, map_to_bloc_slots=True)
            b.queue_baked("crate.glb", -580, 280, 80, target_span_cm=180, rz=0.0, decimate_ratio=0.25)
        else:
            b.add_lattice_tower(-240, -300, 80, 820, 130, 65, tiers=4, strut_r=14, mat_idx=4 if bloc == "P" else 2)
            b.add_box(160, -300, 845, 920, 95, 75, mat_idx=4)
            b.add_box(-480, -300, 855, 220, 120, 110, mat_idx=1)

    elif bkey == "coast":
        _add_bloc_plinth(b, bloc, 1100, 980, 60)
        b.add_frustum(-80, 0, 60, 860, 780, 680, 600, 260, mat_idx=0)
        b.add_pilasters_and_cornice(-80, 0, 60, 760, 680, 240, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
        b.add_frustum(0, 0, 320, 460, 420, 330, 300, 150, mat_idx=1)
        b.add_cylinder(360, -68, 395, 28, 22, 480, 12, mat_idx=2, ry=90)
        b.add_cylinder(360,  68, 395, 28, 22, 480, 12, mat_idx=2, ry=90)
        b.add_dome(-220, 0, 470, 85, mat_idx=3)
        if bloc == "M":
            b.queue_baked("sandbag.glb", 380, -260, 60, target_span_cm=260, rz=80.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 380,  260, 60, target_span_cm=260, rz=-80.0, map_to_bloc_slots=True)

    elif bkey == "tunnel":
        b.add_frustum(-120, 0, 0, 1280, 1140, 960, 820, 560, mat_idx=0 if bloc != "P" else 1)
        b.add_arch(240, 0, 0, 420, 540, 380, mat_idx=1)
        b.add_box(430, 0, 175, 45, 360, 270, mat_idx=2)
        b.add_corrugated_awning(430, 0, 345, 420, 110, facing="X+", mat_roof=1, mat_post=2)
        b.add_frustum(480, -360, 0, 380, 220, 320, 140, 150, mat_idx=4)
        b.add_frustum(480,  360, 0, 380, 220, 320, 140, 150, mat_idx=4)
        b.add_rooftop_hvac(-140, 0, 560, scale=1.2, mat_metal=2, mat_trim=4)
        if bloc == "M":
            b.queue_baked("sandbag.glb", 540, -250, 0, target_span_cm=240, rz=45.0, map_to_bloc_slots=True)
            b.queue_baked("barrel.glb", 520, 250, 0, target_span_cm=70, rz=0.0)

    elif bkey == "fort":
        _add_bloc_plinth(b, bloc, 1480, 1480, 80)
        b.add_frustum(0, 0, 80, 1180, 1180, 980, 980, 280, mat_idx=0)
        b.add_parapet_crenellations(0, 0, 360, 960, 960, merlon_h=48.0, mat_wall=0, mat_cap=4)
        b.add_frustum(0, 0, 360, 720, 720, 620, 620, 210, mat_idx=1)
        b.add_window_row(495, 0, 235, 3, 210, 75, 58, facing="X+", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_arched_doorway(585, 0, 80, 165, 200, facing="X+", mat_frame=2, mat_door=4, mat_arch=0)
        for sx in (-480, 480):
            for sy in (-480, 480):
                b.add_prism(sx, sy, 80, 6 if bloc == "M" else 8, 185, 160, 340, mat_idx=0)
                b.add_parapet_crenellations(sx, sy, 420, 220, 220, merlon_h=34.0, mat_wall=0, mat_cap=4)
        for ty in (-185, 185):
            b.add_dome(0, ty, 570, 105, mat_idx=2, z_scale=0.72)
            b.add_cylinder(155, ty, 610, 16, 12, 210, 10, mat_idx=2, ry=90)
        b.add_lattice_tower(-120, 0, 570, 920, 65, 22, tiers=3, strut_r=9, mat_idx=4)
        if bloc == "M":
            b.queue_baked("sandbag.glb", 660, -240, 80, target_span_cm=260, rz=85.0, map_to_bloc_slots=True)
            b.queue_baked("sandbag.glb", 660,  240, 80, target_span_cm=260, rz=-85.0, map_to_bloc_slots=True)


# ------------------------------------------------------------------------------
# 3 CoH3 Town Hub Tiers (Kitbashed Photogrammetry + Architectural Detail)
# ------------------------------------------------------------------------------
def build_town_tier(b: BMeshBuilder, tier: str) -> None:
    if tier == "T1":
        # CoH3 Screenshot 5 Outpost: Desert stucco house + pitched tile roof + corner stone wall +
        # sandbags + crates/barrels + watchtower + flag mast
        _add_bloc_plinth(b, "M", 1120, 940, 35)
        b.add_box(-160, 0, 180, 540, 480, 290, mat_idx=0)
        b.add_pilasters_and_cornice(-160, 0, 35, 540, 480, 290, bays_x=2, bays_y=2, mat_trim=0, mat_cornice=4)
        b.add_pitched_roof(-160, 0, 325, 540, 480, 115, overhang=34, mat_roof=1, mat_gable=0, mat_eave=4)
        b.add_window_row(112, 0, 195, 2, 195, 76, 86, facing="X+", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_window_row(-160, -242, 195, 2, 200, 76, 86, facing="Y-", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_arched_doorway(-160, 242, 35, 110, 165, facing="Y+", mat_frame=2, mat_door=4, mat_arch=0)
        b.add_corrugated_awning(112, 0, 245, 280, 95, facing="X+", mat_roof=1, mat_post=2)
        # Corner fortified stone wall
        b.add_box(240, -340, 125, 420, 45, 180, mat_idx=0)
        b.add_box(430, -140, 125, 45, 420, 180, mat_idx=0)
        # Wooden/steel watchtower + flag mast
        b.add_lattice_tower(290, 220, 35, 540, 92, 46, tiers=3, strut_r=10, mat_idx=4)
        b.add_box(290, 220, 565, 145, 145, 65, mat_idx=4)
        b.add_pitched_roof(290, 220, 598, 160, 160, 52, overhang=18, mat_roof=1, mat_gable=4, mat_eave=4)
        b.add_cylinder(290, -200, 360, 12, 5, 650, 8, mat_idx=2)
        b.add_box(345, -200, 620, 110, 6, 72, mat_idx=1)
        b.queue_baked("sandbag.glb", 420, 140, 35, target_span_cm=250, rz=82.0, map_to_bloc_slots=True)
        b.queue_baked("crate.glb", 260, -160, 35, target_span_cm=175, rz=18.0, decimate_ratio=0.25)
        b.queue_baked("barrel.glb", 350, -150, 35, target_span_cm=64, rz=0.0)
    elif tier == "T2":
        _add_bloc_plinth(b, "W", 1420, 1140, 45)
        b.add_box(-260, 0, 205, 620, 740, 320, mat_idx=0)
        b.add_pilasters_and_cornice(-260, 0, 45, 620, 740, 320, bays_x=3, bays_y=3, mat_trim=0, mat_cornice=4)
        b.add_pitched_roof(-260, 0, 365, 620, 740, 110, overhang=30, mat_roof=1, mat_gable=0, mat_eave=4)
        b.add_window_row(-572, 0, 215, 3, 200, 92, 68, facing="X-", mat_frame=2, mat_glass=3, mat_sill=4)
        b.add_corrugated_awning(52, 0, 270, 560, 130, facing="X+", mat_roof=1, mat_post=2)
        b.add_cylinder(260, -230, 185, 115, 115, 420, 14, mat_idx=4, ry=90)
        b.add_cylinder(260,  230, 185, 115, 115, 420, 14, mat_idx=4, ry=90)
        b.queue_baked("tent.glb", 260, 0, 45, target_span_cm=420, rz=0.0, map_to_bloc_slots=True)
        b.queue_baked("crate.glb", 540, -140, 45, target_span_cm=190, rz=8.0, decimate_ratio=0.25)
        b.queue_baked("barrel.glb", 550, 120, 45, target_span_cm=68, rz=0.0)
        b.queue_baked("sandbag.glb", 620, 0, 45, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
    else:  # "T3"
        _add_bloc_plinth(b, "P", 1680, 1440, 60)
        b.queue_baked("b_hq_me.glb", -80, 0, 60, target_span_cm=1100, rz=0.0)
        for sx in (-540, 540):
            for sy in (-480, 480):
                b.add_frustum(sx, sy, 60, 260, 260, 210, 210, 320, mat_idx=0)
                b.add_parapet_crenellations(sx, sy, 380, 220, 220, merlon_h=34.0, mat_wall=0, mat_cap=4)
        b.queue_baked("b_radar.glb", 480, 0, 60, target_span_cm=220, rz=0.0, map_to_bloc_slots=True)
        b.queue_baked("sandbag.glb", 680, -180, 60, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
        b.queue_baked("sandbag.glb", 680,  180, 60, target_span_cm=260, rz=90.0, map_to_bloc_slots=True)
        b.add_lattice_tower(-540, 0, 60, 1080, 95, 32, tiers=4, strut_r=11, mat_idx=2)


# ------------------------------------------------------------------------------
# 6 Unit Replacement Meshes (Metric Box UV Mapped)
# ------------------------------------------------------------------------------
def build_unit_mesh(b: BMeshBuilder, ukey: str) -> None:
    if ukey == "HeavyMBT":
        b.add_box(-30, -142, 52, 540, 68, 95, mat_idx=3)
        b.add_box(-30,  142, 52, 540, 68, 95, mat_idx=3)
        b.add_box(-30, -172, 68, 550, 14, 74, mat_idx=0)
        b.add_box(-30,  172, 68, 550, 14, 74, mat_idx=0)
        b.add_frustum(-30, 0, 48, 560, 240, 490, 220, 105, mat_idx=0)
        b.add_frustum(-20, 0, 153, 310, 230, 250, 185, 84, mat_idx=0)
        b.add_box(-195, 0, 195, 120, 180, 58, mat_idx=2)
        b.add_cylinder(265, 0, 196, 13, 10, 390, 12, mat_idx=2, ry=90)
        b.add_cylinder(200, 0, 196, 18, 18, 75, 12, mat_idx=2, ry=90)
        b.add_box(-40, 70, 248, 54, 54, 34, mat_idx=4)
    elif ukey == "Gunboat":
        b.add_boat_hull(1100, 290, 145, tumblehome=0.82, mat_idx=1)
        b.add_frustum(-60, 0, 145, 420, 190, 320, 145, 125, mat_idx=1)
        b.add_box(80, 0, 225, 110, 130, 45, mat_idx=4)
        b.add_cylinder(320, 0, 168, 58, 42, 46, 10, mat_idx=2)
        b.add_cylinder(395, 0, 182, 7, 5, 140, 8, mat_idx=2, ry=90)
        for sy in (-70, 70):
            b.add_cylinder(-340, sy, 185, 22, 22, 210, 10, mat_idx=2, ry=74)
    elif ukey == "Frigate":
        b.add_boat_hull(2200, 360, 210, tumblehome=0.76, mat_idx=1)
        b.add_frustum(-120, 0, 210, 960, 260, 780, 210, 175, mat_idx=1)
        b.add_box(180, 0, 345, 180, 180, 55, mat_idx=4)
        b.add_frustum(60, 0, 385, 220, 180, 110, 100, 235, mat_idx=1)
        b.add_cylinder(60, 0, 665, 10, 4, 120, 8, mat_idx=2)
        b.add_box(540, 0, 225, 240, 190, 24, mat_idx=2)
        b.add_cylinder(800, 0, 245, 65, 48, 55, 10, mat_idx=2)
        b.add_cylinder(910, 0, 260, 9, 7, 190, 8, mat_idx=2, ry=90)
        b.add_box(-860, 0, 218, 420, 260, 16, mat_idx=3)
    elif ukey in ("Submarine_W", "Submarine_E"):
        b.add_sub_hull(1800, 118, mat_idx=3)
        if ukey == "Submarine_W":
            b.add_frustum(180, 0, 210, 270, 68, 220, 46, 190, mat_idx=3)
            b.add_box(180, 0, 330, 60, 210, 18, mat_idx=2)
        else:
            b.add_frustum(140, 0, 210, 380, 86, 300, 62, 175, mat_idx=3)
            b.add_box(60, 0, 395, 140, 52, 42, mat_idx=2)
            b.add_box(420, 0, 215, 70, 230, 16, mat_idx=2)
        b.add_cylinder(190, 0, 440, 6, 4, 95, 8, mat_idx=4)
        b.add_box(-820, 0, 118, 95, 220, 18, mat_idx=2)
        b.add_box(-820, 0, 128, 95, 18, 210, mat_idx=2)
        b.add_cylinder(-905, 0, 118, 28, 8, 28, 10, mat_idx=2, ry=90)
    elif ukey == "Technical":
        for wx in (-155, 145):
            for wy in (-94, 94):
                b.add_cylinder(wx, wy, 44, 44, 44, 34, 14, mat_idx=3, rx=90)
        b.add_box(0, 0, 74, 465, 185, 42, mat_idx=0)
        b.add_box(85, 0, 130, 190, 176, 84, mat_idx=0)
        b.add_box(165, 0, 145, 34, 156, 48, mat_idx=4)
        b.add_box(-115, 0, 114, 215, 176, 52, mat_idx=0)
        b.add_cylinder(-115, 0, 165, 14, 10, 85, 8, mat_idx=2)
        b.add_box(-105, 0, 208, 70, 36, 26, mat_idx=2)
        b.add_cylinder(-25, 0, 212, 7, 5, 145, 8, mat_idx=2, ry=90)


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


def build_all_assets(out_dir: Path, baked_dir: Path, soldier_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()

    generated: List[Dict[str, object]] = []

    def _emit_clean_scene(rel_path: str, asset_name: str, mat_specs: Sequence[MatSpec], build_fn) -> None:
        _clear_scene(bpy)
        mats = _create_pbr_materials(bpy, mat_specs)
        b = BMeshBuilder(bmesh, Euler, Matrix, Vector)
        build_fn(b)
        obj = b.finalize_object(bpy, baked_dir, asset_name, mats)
        out_path = out_dir / rel_path
        size_bytes = export_glb(bpy, obj, out_path)
        generated.append({"name": asset_name, "path": str(out_path), "bytes": size_bytes})

    # 1. 60 Distinct Bloc Buildings (metric UV-mapped + Axis photogrammetry kitbashing)
    for folder, prefix in BLOCS:
        specs = BLOC_PALETTES[prefix]
        for bkey in BUILDING_KEYS:
            stem = f"SM_WW3_{prefix}_{bkey}"
            _emit_clean_scene(
                f"Blocs/{folder}/{stem}.glb", stem, specs,
                lambda b, p=prefix, k=bkey: build_bloc_building(b, p, k),
            )

    # 2. 3 Town Tiers
    for tier_name, tier_code in [("T1_Outpost", "T1"), ("T2_Logistics", "T2"), ("T3_RegionalHub", "T3")]:
        stem = f"SM_WW3_Town_{tier_name}"
        t_specs = BLOC_PALETTES["M"] if tier_code == "T1" else (BLOC_PALETTES["W"] if tier_code == "T2" else BLOC_PALETTES["P"])
        _emit_clean_scene(
            f"Towns/{stem}.glb", stem, t_specs,
            lambda b, tc=tier_code: build_town_tier(b, tc),
        )

    # 3. 5 Real Human Infantry Role Silhouettes (delegated to realistic human builder)
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from blender_build_realistic_soldiers_and_vat import build_realistic_infantry_role
    for role in ("Rifleman", "ATGM", "Sniper", "Engineer", "Commander"):
        stem = f"SM_WW3_Inf_{role}"
        _clear_scene(bpy)
        obj = build_realistic_infantry_role(bpy, bmesh, Euler, Matrix, soldier_dir, role)
        out_path = out_dir / f"Infantry/{stem}.glb"
        size_bytes = export_glb(bpy, obj, out_path)
        generated.append({"name": stem, "path": str(out_path), "bytes": size_bytes})

    # 4. 6 Unit Replacements
    for ukey in ("HeavyMBT", "Gunboat", "Frigate", "Submarine_W", "Submarine_E", "Technical"):
        stem = f"SM_WW3_Unit_{ukey}"
        _emit_clean_scene(
            f"Units/{stem}.glb", stem, SHARED_UNIT_MATS,
            lambda b, u=ukey: build_unit_mesh(b, u),
        )

    # 5. 4 Multi-Branch 3D Theater Trees
    for tkey in ("Pine", "Oak", "Cypress", "Olive"):
        stem = f"SM_WW3_Env_Tree_{tkey}"
        _emit_clean_scene(
            f"Environment/{stem}.glb", stem, TREE_MATS,
            lambda b, t=tkey: build_tree_mesh(b, t),
        )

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
    print(f"[W5BlenderAssetsV2] Built {len(generated)}/78 GLBs in {elapsed_sec}s -> {report_path}")
    if report["status"] != "OK":
        raise RuntimeError(f"Asset generation failed validation: {too_small}")
    return report


def main() -> int:
    args = parse_args()
    build_all_assets(
        Path(args.out_dir).resolve(),
        Path(args.baked_dir).resolve(),
        Path(args.soldier_dir).resolve(),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
