#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Cycle 6 Global Hero Landmarks, 6 New World Maps & 2K PBR Skins
==============================================================================
Unified, idempotent builder for Cycle 6 deliverables:
  1. 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1, box-UV, z_min=0.0,
     verified via fresh GLB re-import) -> C:\\WW3_Build\\_Staging\\Converted\\Cycle6_Landmarks\\:
       - SM_WW3_Hero_EiffelTower.glb     (~48m tall | Mat_Hero_Steel, Mat_Hero_Concrete, Mat_Hero_Glass)
       - SM_WW3_Hero_BosphorusBridge.glb (~42m tall | Mat_Hero_Steel, Mat_Hero_Concrete, Mat_Hero_Asphalt)
       - SM_WW3_Hero_GizaPyramid.glb     (~34m tall, ~48m wide | Mat_Hero_Limestone, Mat_Hero_Concrete, Mat_Hero_Steel)
       - SM_WW3_Hero_BurjSpire.glb       (~54m tall | Mat_Hero_Glass, Mat_Hero_Steel, Mat_Hero_Concrete)
  2. 6 New Real-World Global Conflict & Urban Maps:
       - Content/Data/ww3_spec_manifest.json (70 -> 76 canonical maps, preserving all 70 maps & 22 factions)
       - Content/Data/Maps/<map_id>_osm.json (108 -> 114 OSM maps, full Cycle-3/5-enriched schema)
       - C:\\WW3_Build\\_Staging\\Converted\\Minimaps\\T_Minimap_<map_id>.png (6 x 512x512 RGB8 PNGs)
  3. 5 Weathered 2048x2048 PBR Skin Sets (15 lossless RGB8 PNGs: _D, _N, _ARM)
     -> C:\\WW3_Build\\_Staging\\Converted\\Cycle6_Skins2K\\:
       - MBT_NATO_Tan_ERA
       - MBT_East_Relikt_Olive
       - JLTV_Desert_CARC
       - HEMTT_Logistics_Drab
       - Bridge_Weathered_Steel

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\build_cycle6_landmarks_maps_skins.py -- --only all
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import random
import struct
import sys
import time
from collections import Counter
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Sequence, Tuple

import numpy as np

SCRIPT_DIR = Path(__file__).resolve().parent
REPO_ROOT = SCRIPT_DIR.parents[1]
if str(SCRIPT_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPT_DIR))

import build_realworld_osm_dem_maps as dem_pipe  # noqa: E402
import enrich_c3_osm_streetview as c3_enrich  # noqa: E402
import enrich_osm_streets_and_landmarks as c2_enrich  # noqa: E402
import generate_c2_2k_vehicle_skins as c2_skins  # noqa: E402

DEFAULT_LANDMARKS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle6_Landmarks")
DEFAULT_SKINS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Cycle6_Skins2K")
DEFAULT_MINIMAPS_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Minimaps")
MANIFEST_PATH = REPO_ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
MAPS_DIR = REPO_ROOT / "Content" / "Data" / "Maps"

METRIC_UV_SCALE_CM = 240.0
SKIN_SIZE = 2048

# Material specifications: (name, rgba, metallic, roughness, specular)
MatSpec = Tuple[str, Tuple[float, float, float, float], float, float, float]

HERO_MAT_PALETTE: Dict[str, Tuple[Tuple[float, float, float, float], float, float, float]] = {
    "Mat_Hero_Steel":     ((0.30, 0.31, 0.33, 1.0), 0.82, 0.38, 0.60),
    "Mat_Hero_BridgeRed": ((0.54, 0.14, 0.11, 1.0), 0.62, 0.42, 0.56),
    "Mat_Hero_Concrete":  ((0.52, 0.51, 0.49, 1.0), 0.02, 0.82, 0.34),
    "Mat_Hero_Glass":     ((0.10, 0.22, 0.30, 1.0), 0.42, 0.10, 0.88),
    "Mat_Hero_Asphalt":   ((0.12, 0.12, 0.13, 1.0), 0.00, 0.90, 0.22),
    "Mat_Hero_Limestone": ((0.68, 0.58, 0.41, 1.0), 0.00, 0.87, 0.28),
}


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        if "--" in raw:
            argv = raw[raw.index("--") + 1 :]
        elif raw and "blender" in Path(raw[0]).name.lower():
            argv = []
        else:
            argv = raw[1:]
    parser = argparse.ArgumentParser(description="Build Cycle 6 Hero Landmarks, 6 Global Maps & 5 2K PBR Skins.")
    parser.add_argument("--only", choices=("all", "landmarks", "maps", "skins"), default="all")
    parser.add_argument("--landmarks-dir", default=str(DEFAULT_LANDMARKS_DIR))
    parser.add_argument("--skins-dir", default=str(DEFAULT_SKINS_DIR))
    parser.add_argument("--minimaps-dir", default=str(DEFAULT_MINIMAPS_DIR))
    parser.add_argument("--skin-size", type=int, default=SKIN_SIZE)
    return parser.parse_args(argv)


# ==============================================================================
# PART 1: 4 Bespoke Iconic Global Hero Landmark GLBs (Blender 5.3.1)
# ==============================================================================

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


def _create_slot_materials(bpy, slot_names: Sequence[str], steel_override: Optional[str] = None) -> List:
    mats = []
    for slot in slot_names:
        palette_key = steel_override if (slot == "Mat_Hero_Steel" and steel_override) else slot
        rgba, metallic, roughness, specular = HERO_MAT_PALETTE[palette_key]
        mat = bpy.data.materials.new(name=slot)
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


class HeroBuilder:
    """Centimeter-space procedural bmesh builder with box-UV & verified GLB export."""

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
        mat: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_cube(self.bm, size=1.0)
        sc = self.Matrix.Diagonal((sx, sy, sz, 1.0))
        self._tag(res["verts"], mat, self._xform(cx, cy, cz, rx, ry, rz) @ sc, smooth)

    def frustum(
        self, cx: float, cy: float, z_bot: float,
        sx0: float, sy0: float, sx1: float, sy1: float, h: float,
        mat: int = 0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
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

    def cyl(
        self, cx: float, cy: float, cz: float, r0: float, r1: float, length: float,
        segs: int = 16, mat: int = 0, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(4, segs),
            radius1=r0, radius2=r1, depth=length,
        )
        self._tag(res["verts"], mat, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def prism(
        self, cx: float, cy: float, z_bot: float, sides: int, r0: float, r1: float, h: float,
        mat: int = 0, rz: float = 0.0, smooth: bool = False,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(3, sides),
            radius1=r0, radius2=r1, depth=h,
        )
        self._tag(res["verts"], mat, self._xform(cx, cy, z_bot + h * 0.5, rz=rz), smooth)

    def strut(
        self, p0: Tuple[float, float, float], p1: Tuple[float, float, float], r: float,
        mat: int = 0, segs: int = 6,
    ) -> None:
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

    def truss_bay(
        self,
        c0: Sequence[Tuple[float, float]],
        z0: float,
        c1: Sequence[Tuple[float, float]],
        z1: float,
        chord_r: float,
        brace_r: float,
        mat: int = 0,
    ) -> None:
        """Build a 4-corner tapered steel truss bay with chords, horizontal girts & X-diagonals."""
        n = len(c0)
        for i in range(n):
            j = (i + 1) % n
            p0 = (c0[i][0], c0[i][1], z0)
            p1 = (c1[i][0], c1[i][1], z1)
            q0 = (c0[j][0], c0[j][1], z0)
            q1 = (c1[j][0], c1[j][1], z1)
            self.strut(p0, p1, chord_r, mat=mat, segs=6)
            self.strut(p1, q1, brace_r * 1.15, mat=mat, segs=6)
            self.strut(p0, q1, brace_r, mat=mat, segs=4)
            self.strut(q0, p1, brace_r, mat=mat, segs=4)

    def export_glb(self, bpy, name: str, mats: List, out_path: Path) -> None:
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
            v.co *= 0.01  # cm -> meters for glTF standard (UE imports back as cm)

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


def build_hero_eiffel_tower(b: HeroBuilder) -> None:
    """~19m x 19m x 48m Eiffel Tower: 4 curved lattice legs, filigree arches, 3 observation decks & spire."""
    M_STEEL, M_CONCRETE, M_GLASS = 0, 1, 2

    # Landscaped Champ de Mars concrete plinth & 4 corner masonry pier pedestals
    b.box(0.0, 0.0, 35.0, 1900.0, 1900.0, 70.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 82.0, 1740.0, 1740.0, 24.0, mat=M_CONCRETE)
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            b.frustum(sx * 680.0, sy * 680.0, 94.0, 380.0, 380.0, 280.0, 280.0, 170.0, mat=M_CONCRETE)

    # 4 Curved Parabolic Lattice Iron Legs (z = 264 -> 2760 cm)
    leg_levels = [
        ( 264.0, 680.0, 130.0),
        ( 640.0, 565.0, 114.0),
        (1040.0, 455.0,  98.0),
        (1490.0, 345.0,  86.0),
        (1940.0, 255.0,  76.0),
        (2350.0, 185.0,  68.0),
        (2760.0, 135.0,  60.0),
    ]
    for sx in (-1.0, 1.0):
        for sy in (-1.0, 1.0):
            for idx in range(len(leg_levels) - 1):
                z0, off0, hr0 = leg_levels[idx]
                z1, off1, hr1 = leg_levels[idx + 1]
                cx0, cy0 = sx * off0, sy * off0
                cx1, cy1 = sx * off1, sy * off1
                c0 = [(cx0 - hr0, cy0 - hr0), (cx0 + hr0, cy0 - hr0), (cx0 + hr0, cy0 + hr0), (cx0 - hr0, cy0 + hr0)]
                c1 = [(cx1 - hr1, cy1 - hr1), (cx1 + hr1, cy1 - hr1), (cx1 + hr1, cy1 + hr1), (cx1 - hr1, cy1 + hr1)]
                b.truss_bay(c0, z0, c1, z1, chord_r=15.0, brace_r=8.5, mat=M_STEEL)

    # 4 Decorative Semi-Circular Wrought-Iron Filigree Arches under Deck 1
    for axis, sgn in (("Y", -1.0), ("Y", 1.0), ("X", -1.0), ("X", 1.0)):
        arch_segs = 12
        span = 455.0
        z_spring = 560.0
        arch_h = 440.0
        pts = []
        for k in range(arch_segs + 1):
            ang = math.pi * (k / arch_segs)
            u = -math.cos(ang) * span
            z = z_spring + math.sin(ang) * arch_h
            if axis == "Y":
                pts.append((u, sgn * 480.0, z))
            else:
                pts.append((sgn * 480.0, u, z))
        for k in range(arch_segs):
            b.strut(pts[k], pts[k + 1], 14.0, mat=M_STEEL, segs=6)
            # Radial spandrel struts tying arch ring up into Deck 1 apron
            px, py, pz = pts[k]
            if 0 < k < arch_segs:
                b.strut((px, py, pz), (px, py, 1040.0), 7.0, mat=M_STEEL, segs=4)

    # 3 Cantilevered Observation Decks (with glazed observation galleries & steel railings)
    decks = [
        (1040.0, 1060.0, 145.0, True),   # Deck 1: restaurant & panorama gallery
        (1940.0,  640.0, 125.0, True),   # Deck 2: mid-level observatory
        (3880.0,  340.0, 140.0, False),  # Deck 3: summit observation pod
    ]
    for dz, dw, dh, is_wide in decks:
        b.frustum(0.0, 0.0, dz - 55.0, dw * 0.84, dw * 0.84, dw, dw, 55.0, mat=M_STEEL)
        b.box(0.0, 0.0, dz + 16.0, dw + 40.0, dw + 40.0, 32.0, mat=M_STEEL)
        b.box(0.0, 0.0, dz + 32.0 + dh * 0.5, dw - 70.0, dw - 70.0, dh, mat=M_GLASS)
        # Perimeter mullions & cantilevered gallery overhang cap
        half_w = (dw - 56.0) * 0.5
        steps = 4 if is_wide else 2
        for k in range(-steps, steps + 1):
            off = k * (half_w / steps)
            b.box(off, -half_w, dz + 32.0 + dh * 0.5, 14.0, 18.0, dh, mat=M_STEEL)
            b.box(off,  half_w, dz + 32.0 + dh * 0.5, 14.0, 18.0, dh, mat=M_STEEL)
            b.box(-half_w, off, dz + 32.0 + dh * 0.5, 18.0, 14.0, dh, mat=M_STEEL)
            b.box( half_w, off, dz + 32.0 + dh * 0.5, 18.0, 14.0, dh, mat=M_STEEL)
        b.box(0.0, 0.0, dz + 32.0 + dh + 16.0, dw + 20.0, dw + 20.0, 32.0, mat=M_STEEL)

    # Tapering Upper Iron Lattice Shaft (z = 2110 -> 3880 cm) & Central Elevator Core
    b.frustum(0.0, 0.0, 1040.0, 130.0, 130.0, 62.0, 62.0, 2840.0, mat=M_STEEL)
    upper_bays = [
        (2110.0, 210.0),
        (2460.0, 178.0),
        (2810.0, 150.0),
        (3160.0, 126.0),
        (3520.0, 104.0),
        (3880.0,  88.0),
    ]
    for idx in range(len(upper_bays) - 1):
        z0, r0 = upper_bays[idx]
        z1, r1 = upper_bays[idx + 1]
        c0 = [(-r0, -r0), (r0, -r0), (r0, r0), (-r0, r0)]
        c1 = [(-r1, -r1), (r1, -r1), (r1, r1), (-r1, r1)]
        b.truss_bay(c0, z0, c1, z1, chord_r=12.0, brace_r=6.5, mat=M_STEEL)

    # Summit Cupola Dome & Broadcast Antenna Spire peaking at z = 4800 cm (48.0m)
    b.frustum(0.0, 0.0, 4052.0, 250.0, 250.0, 120.0, 120.0, 150.0, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4340.0, 44.0, 28.0, 280.0, 12, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4560.0, 22.0, 12.0, 200.0, 10, mat=M_STEEL)
    b.cyl(0.0, 0.0, 4725.0, 9.0, 4.0, 150.0, 8, mat=M_STEEL)


def build_hero_bosphorus_bridge(b: HeroBuilder) -> None:
    """~46m x 12m x 42m Bosphorus Suspension Bridge: twin red-and-white pylons, 3 cross-beams, catenary cables, hangers, highway deck & toll abutments."""
    M_STEEL, M_CONCRETE, M_ASPHALT = 0, 1, 2

    # East & West Toll Plaza Concrete Abutments & Asphalt Approaches (X = ±1950..±2300)
    for sx in (-1.0, 1.0):
        ax = sx * 2120.0
        b.frustum(ax, 0.0, 0.0, 380.0, 1080.0, 340.0, 980.0, 800.0, mat=M_CONCRETE)
        b.box(ax, 0.0, 815.0, 360.0, 920.0, 24.0, mat=M_ASPHALT)
        # Toll plaza booth islands & overhead steel canopy
        for ty in (-260.0, 0.0, 260.0):
            b.box(ax, ty, 895.0, 160.0, 56.0, 140.0, mat=M_CONCRETE)
        b.box(ax, 0.0, 1045.0, 220.0, 920.0, 44.0, mat=M_STEEL)

    # Multi-Lane Aerodynamic Highway Deck & Under-Deck Stiffening Trusses (X = -2300..+2300, z = 800)
    b.box(0.0, 0.0, 790.0, 4560.0, 840.0, 76.0, mat=M_STEEL)
    b.box(0.0, 0.0, 834.0, 4580.0, 720.0, 16.0, mat=M_ASPHALT)
    # Center Jersey median barrier + side concrete parapets + dashed white highway markings
    b.box(0.0, 0.0, 862.0, 4560.0, 42.0, 44.0, mat=M_CONCRETE)
    for sy in (-385.0, 385.0):
        b.box(0.0, sy, 868.0, 4560.0, 38.0, 58.0, mat=M_CONCRETE)
    for dx in range(-2100, 2150, 260):
        for ly in (-195.0, 195.0):
            b.box(dx, ly, 843.0, 130.0, 16.0, 3.0, mat=M_CONCRETE)

    # Twin Marine Caisson Piers + Twin Red-and-White Suspension Pylons (X = ±960, height 42m = 4200 cm)
    pylon_xs = (-960.0, 960.0)
    for px in pylon_xs:
        for sy in (-1.0, 1.0):
            py = sy * 435.0
            # Marine concrete cutwater fender pier
            b.box(px, py, 160.0, 540.0, 320.0, 320.0, mat=M_CONCRETE)
            b.cyl(px - 270.0, py, 160.0, 160.0, 150.0, 320.0, 12, mat=M_CONCRETE)
            b.cyl(px + 270.0, py, 160.0, 160.0, 150.0, 320.0, 12, mat=M_CONCRETE)
            b.frustum(px, py, 320.0, 420.0, 270.0, 320.0, 220.0, 180.0, mat=M_CONCRETE)

            # Tapered Steel Pylon Leg rising to z = 4140 cm with red steel shaft + white concrete collar bands
            tiers = [
                ( 500.0, 270.0, 195.0, 1140.0, M_STEEL),
                (1640.0, 235.0, 175.0,  120.0, M_CONCRETE),
                (1760.0, 225.0, 168.0, 1080.0, M_STEEL),
                (2840.0, 195.0, 150.0,  110.0, M_CONCRETE),
                (2950.0, 185.0, 145.0, 1020.0, M_STEEL),
                (3970.0, 165.0, 135.0,  150.0, M_CONCRETE),
            ]
            for z0, sx_w, sy_d, th, tmat in tiers:
                b.box(px, py, z0 + th * 0.5, sx_w, sy_d, th, mat=tmat)
            # Cast-steel cable saddle at z = 4200 cm (42.0m)
            b.box(px, py, 4160.0, 210.0, 165.0, 80.0, mat=M_STEEL)

        # 3 Iconic Horizontal Cross-Beams connecting twin pylon legs (plus sway struts)
        for bz, bh, bmat in ((1700.0, 155.0, M_STEEL), (2895.0, 145.0, M_CONCRETE), (4025.0, 150.0, M_STEEL)):
            b.box(px, 0.0, bz, 145.0, 870.0, bh, mat=bmat)
            b.box(px, 0.0, bz + bh * 0.5 + 14.0, 165.0, 870.0, 24.0, mat=M_CONCRETE)

    # Sweeping Catenary Main Suspension Cables & Vertical Cable Hangers (both Y = ±435)
    for sy in (-1.0, 1.0):
        py = sy * 435.0
        # 3 span curves: West anchor (-2280.. -960), Main center span (-960..+960), East anchor (+960..+2280)
        main_pts = []
        for i in range(17):
            u = -1.0 + 2.0 * (i / 16.0)
            cx = u * 960.0
            cz = 1860.0 + 2340.0 * (u * u)
            main_pts.append((cx, py, cz))
        west_pts = []
        for i in range(9):
            t = i / 8.0
            cx = -2280.0 + t * 1320.0
            cz = 960.0 + 3240.0 * (t ** 1.35)
            west_pts.append((cx, py, cz))
        east_pts = []
        for i in range(9):
            t = i / 8.0
            cx = 960.0 + t * 1320.0
            cz = 960.0 + 3240.0 * ((1.0 - t) ** 1.35)
            east_pts.append((cx, py, cz))

        for curve in (west_pts, main_pts, east_pts):
            for i in range(len(curve) - 1):
                b.strut(curve[i], curve[i + 1], 24.0, mat=M_STEEL, segs=8)
                hx, hy, hz = curve[i]
                if abs(abs(hx) - 960.0) > 120.0 and abs(hx) < 2100.0:
                    b.strut((hx, hy * 0.94, hz), (hx, hy * 0.94, 830.0), 8.0, mat=M_STEEL, segs=5)


def build_hero_giza_pyramid(b: HeroBuilder) -> None:
    """~48m x 48m x 34m Stepped Great Pyramid of Giza: terraced limestone courses, entrance portico, flanking obelisks & desert plaza."""
    M_LIME, M_CONCRETE, M_STEEL = 0, 1, 2

    # Broad Desert Limestone/Concrete Plaza Base (~48m x 48m, z = 0..85)
    b.box(0.0, 0.0, 35.0, 4800.0, 4800.0, 70.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 78.0, 4460.0, 4460.0, 16.0, mat=M_LIME)

    # Ceremonial Approach Causeway & Stepped Stairs (-Y side)
    b.box(0.0, -2060.0, 92.0, 960.0, 680.0, 28.0, mat=M_CONCRETE)
    for st in range(5):
        b.box(0.0, -1780.0 + st * 48.0, 108.0 + st * 18.0, 820.0, 70.0, 18.0, mat=M_LIME)

    # 28 Terraced Stepped Weathered Limestone Courses (base 3840x3840 -> apex at z = 3400 cm = 34m)
    num_courses = 28
    z_start = 86.0
    z_top = 3320.0
    dh = (z_top - z_start) / num_courses
    base_w = 3840.0
    for k in range(num_courses):
        t0 = k / num_courses
        t1 = (k + 0.88) / num_courses
        w0 = base_w * (1.0 - t0) + 120.0 * t0
        w1 = base_w * (1.0 - t1) + 120.0 * t1
        cz = z_start + k * dh
        b.frustum(0.0, 0.0, cz, w0, w0, w1, w1, dh + 2.0, mat=M_LIME)
        # Protruding weathered limestone ashlar block relief on lower 10 courses
        if k < 10:
            half_b = w0 * 0.49
            step_b = 340.0
            n_blocks = max(2, int((w0 * 0.72) / step_b))
            for i in range(n_blocks):
                off = (i - 0.5 * (n_blocks - 1)) * step_b + ((k % 2) * 85.0)
                if abs(off) < half_b - 220.0:
                    b.box(off, -half_b, cz + dh * 0.45, 220.0, 48.0, dh * 0.82, mat=M_LIME)
                    b.box(off,  half_b, cz + dh * 0.45, 220.0, 48.0, dh * 0.82, mat=M_LIME)

    # Polished Apex Pyramidion Cap peaking at z = 3400 cm (34.0m)
    b.frustum(0.0, 0.0, z_top, 145.0, 145.0, 8.0, 8.0, 80.0, mat=M_STEEL)

    # Grand Monumental Entrance Portico on -Y Face
    b.box(0.0, -1840.0, 310.0, 740.0, 340.0, 440.0, mat=M_LIME)
    b.frustum(0.0, -1840.0, 530.0, 780.0, 380.0, 620.0, 300.0, 160.0, mat=M_LIME)
    # Recessed stone portal columns & dark steel security gate grille
    for cx in (-260.0, -140.0, 140.0, 260.0):
        b.cyl(cx, -1985.0, 300.0, 42.0, 36.0, 420.0, 10, mat=M_CONCRETE)
    b.box(0.0, -1975.0, 270.0, 210.0, 24.0, 340.0, mat=M_STEEL)

    # Twin Flanking Sandstone/Limestone Obelisks & Plaza Floodlight Masts
    for sx in (-1.0, 1.0):
        ox = sx * 1580.0
        oy = -2050.0
        b.box(ox, oy, 140.0, 340.0, 340.0, 140.0, mat=M_CONCRETE)
        b.frustum(ox, oy, 210.0, 200.0, 200.0, 130.0, 130.0, 1040.0, mat=M_LIME)
        b.frustum(ox, oy, 1250.0, 135.0, 135.0, 8.0, 8.0, 140.0, mat=M_STEEL)
        # Corner perimeter steel security stanchions & floodlights
        for sy in (-1.0, 1.0):
            b.cyl(sx * 2260.0, sy * 2260.0, 340.0, 18.0, 12.0, 540.0, 8, mat=M_STEEL)
            b.box(sx * 2260.0, sy * 2260.0, 610.0, 75.0, 42.0, 32.0, mat=M_STEEL)


def build_hero_burj_spire(b: HeroBuilder) -> None:
    """~24m x 24m x 54m Burj-style Y-shaped stepped-setback supertall glass-and-aluminum skyscraper with waterfront promenade."""
    M_GLASS, M_STEEL, M_CONCRETE = 0, 1, 2

    # Waterfront Promenade Concrete Podium & Amphitheater Steps (~24m x 24m)
    b.box(0.0, 0.0, 45.0, 2400.0, 2400.0, 90.0, mat=M_CONCRETE)
    b.box(0.0, 0.0, 115.0, 2080.0, 2080.0, 50.0, mat=M_CONCRETE)
    b.prism(0.0, 0.0, 140.0, 6, 860.0, 820.0, 220.0, mat=M_CONCRETE)
    # Waterfront Glass Atrium Pavilion at base (-Y side)
    b.prism(0.0, -540.0, 140.0, 12, 420.0, 390.0, 260.0, mat=M_GLASS)
    b.prism(0.0, -540.0, 400.0, 12, 440.0, 440.0, 24.0, mat=M_STEEL)

    # Central Hexagonal Skyscraper Core rising to z = 4380 cm
    b.prism(0.0, 0.0, 140.0, 6, 360.0, 175.0, 4240.0, mat=M_GLASS)

    # Iconic Y-Shaped (3-Wing 120-degree radial) Spiral Stepped-Setback Curtain-Wall Wings
    # Each wing steps back across 12 tiers in staggered spiral heights
    wing_angles = (90.0, 210.0, 330.0)
    wing_tiers = [
        # (z_top_base, reach_cm, width_cm)
        (1100.0, 760.0, 380.0),
        (1620.0, 650.0, 340.0),
        (2140.0, 540.0, 300.0),
        (2680.0, 440.0, 265.0),
        (3220.0, 350.0, 230.0),
        (3760.0, 265.0, 195.0),
        (4220.0, 195.0, 160.0),
    ]
    for w_idx, deg in enumerate(wing_angles):
        rad = math.radians(deg)
        ux, uy = math.cos(rad), math.sin(rad)
        nx, ny = -uy, ux
        prev_z = 140.0
        for t_idx, (z_top_base, reach, w_thick) in enumerate(wing_tiers):
            # Spiral height offset per wing for signature Burj stepped silhouette
            z_top = z_top_base + w_idx * 140.0
            h_seg = z_top - prev_z
            if h_seg <= 20.0:
                continue
            cz = prev_z + h_seg * 0.5
            cx, cy = ux * (reach * 0.5), uy * (reach * 0.5)
            # Glazed curtain-wall wing body
            b.box(cx, cy, cz, reach, w_thick, h_seg, mat=M_GLASS, rz=deg)
            # Rounded nose glass cylinder + aluminum vertical mullions
            b.cyl(ux * reach, uy * reach, cz, w_thick * 0.48, w_thick * 0.48, h_seg, 12, mat=M_GLASS)
            # Horizontal aluminum mechanical setback terrace band
            b.box(cx, cy, z_top, reach + 28.0, w_thick + 28.0, 26.0, mat=M_STEEL, rz=deg)
            # Exterior vertical aluminum fin ribs along both wing flanks
            for f_off in (-w_thick * 0.48, w_thick * 0.48):
                b.box(cx + nx * f_off, cy + ny * f_off, cz, reach * 0.94, 16.0, h_seg, mat=M_STEEL, rz=deg)
            prev_z = z_top

    # Summit Crown Observation Lantern & Slender Tapering Aluminum Spire (z = 4380 -> 5400 cm = 54.0m)
    b.prism(0.0, 0.0, 4220.0, 6, 175.0, 125.0, 320.0, mat=M_STEEL)
    b.prism(0.0, 0.0, 4540.0, 8, 120.0, 95.0, 210.0, mat=M_GLASS)
    b.cyl(0.0, 0.0, 4880.0, 68.0, 40.0, 360.0, 12, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5140.0, 34.0, 16.0, 240.0, 10, mat=M_STEEL)
    b.cyl(0.0, 0.0, 5330.0, 14.0, 4.0, 140.0, 8, mat=M_STEEL)


HERO_SPECS: List[Tuple[str, Callable[[HeroBuilder], None], Tuple[str, str, str], Optional[str]]] = [
    ("SM_WW3_Hero_EiffelTower",     build_hero_eiffel_tower,     ("Mat_Hero_Steel",     "Mat_Hero_Concrete", "Mat_Hero_Glass"), None),
    ("SM_WW3_Hero_BosphorusBridge", build_hero_bosphorus_bridge, ("Mat_Hero_Steel",     "Mat_Hero_Concrete", "Mat_Hero_Asphalt"), "Mat_Hero_BridgeRed"),
    ("SM_WW3_Hero_GizaPyramid",     build_hero_giza_pyramid,     ("Mat_Hero_Limestone", "Mat_Hero_Concrete", "Mat_Hero_Steel"), None),
    ("SM_WW3_Hero_BurjSpire",       build_hero_burj_spire,       ("Mat_Hero_Glass",     "Mat_Hero_Steel",    "Mat_Hero_Concrete"), None),
]


def _fresh_reimport_verify_landmark(bpy, out_path: Path, expected_slots: Sequence[str]) -> Dict[str, Any]:
    """Freshly re-import exported GLB into an empty Blender scene to verify slots, z_min=0, UVs & bounds."""
    _clear_scene(bpy)
    bpy.ops.import_scene.gltf(filepath=str(out_path))

    mesh_objs = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not mesh_objs:
        raise RuntimeError(f"Fresh GLB re-import produced 0 mesh objects: {out_path}")

    xs: List[float] = []
    ys: List[float] = []
    zs: List[float] = []
    uv_us: List[float] = []
    uv_vs: List[float] = []
    total_verts = 0
    total_tris = 0
    all_slot_names: List[str] = []
    used_mat_names: set[str] = set()
    uv_layers_found: List[str] = []

    for obj in mesh_objs:
        me = obj.data
        mw = obj.matrix_world
        total_verts += len(me.vertices)
        total_tris += len(me.polygons)
        for v in me.vertices:
            wp = mw @ v.co
            xs.append(wp.x)
            ys.append(wp.y)
            zs.append(wp.z)
        for slot in obj.material_slots:
            if slot.material and slot.material.name not in all_slot_names:
                all_slot_names.append(slot.material.name)
        for poly in me.polygons:
            if poly.material_index < len(obj.material_slots):
                mat = obj.material_slots[poly.material_index].material
                if mat:
                    used_mat_names.add(mat.name)
        uv_layers_found.extend([uv.name for uv in me.uv_layers])
        if me.uv_layers.active:
            for d in me.uv_layers.active.data:
                uv_us.append(d.uv.x)
                uv_vs.append(d.uv.y)

    z_min = round(min(zs), 4)
    dims_m = [round(max(xs) - min(xs), 2), round(max(ys) - min(ys), 2), round(max(zs) - min(zs), 2)]
    uv_span = [round(max(uv_us) - min(uv_us), 2), round(max(uv_vs) - min(uv_vs), 2)] if uv_us else [0.0, 0.0]
    size_bytes = out_path.stat().st_size if out_path.is_file() else 0

    missing_mats = [m for m in expected_slots if m not in used_mat_names]
    empty_slots = [m for m in all_slot_names if m not in used_mat_names]
    if (
        list(all_slot_names) != list(expected_slots)
        or missing_mats
        or empty_slots
        or not uv_layers_found
        or uv_span[0] < 1.0
        or abs(z_min) > 0.002
        or total_tris < 100
        or size_bytes <= 4096
    ):
        raise RuntimeError(
            f"Re-import verification failed for {out_path.name}: slots={all_slot_names} expected={list(expected_slots)}, "
            f"missing={missing_mats}, empty={empty_slots}, z_min={z_min}, dims={dims_m}, uv_span={uv_span}, tris={total_tris}"
        )

    return {
        "name": out_path.stem,
        "file": str(out_path),
        "bytes": size_bytes,
        "verts": total_verts,
        "tris": total_tris,
        "dims_m": dims_m,
        "z_min_m": z_min,
        "materials": all_slot_names,
        "uv_layers": sorted(set(uv_layers_found)),
        "uv_span": uv_span,
    }


def build_landmarks(out_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, Vector = _require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)
    records: List[Dict[str, Any]] = []

    for stem, fn, slots, steel_override in HERO_SPECS:
        _clear_scene(bpy)
        mats = _create_slot_materials(bpy, slots, steel_override=steel_override)
        hb = HeroBuilder(bmesh, Euler, Matrix, Vector)
        fn(hb)
        out_path = out_dir / f"{stem}.glb"
        hb.export_glb(bpy, stem, mats, out_path)
        info = _fresh_reimport_verify_landmark(bpy, out_path, slots)
        records.append(info)
        print(
            f"  [C6 Landmark] {stem:30s} -> {info['bytes']:7,d} B | dims={info['dims_m']}m | "
            f"z_min={info['z_min_m']:.4f} | tris={info['tris']:5d} | mats={info['materials']}",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == 4 else "ERROR",
        "out_dir": str(out_dir),
        "total_glbs": len(records),
        "elapsed_sec": elapsed,
        "assets": records,
    }
    report_path = out_dir / "cycle6_landmarks_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle6_Landmarks] Built & re-import verified {len(records)}/4 GLBs in {elapsed}s -> {report_path}")
    return report


# ==============================================================================
# PART 2: 6 New Real-World Global Conflict & Urban Maps + Minimaps
# ==============================================================================

C6_MAPS: List[Dict[str, Any]] = [
    {
        "id": "paris_seine",
        "name": "Paris: Seine Bridges",
        "theme": "urban",
        "tag": "paris · seine · bridges",
        "desc": "Haussmann grand boulevards, Champ de Mars parkland, and fortified Seine river bridges linking Trocadero and central Paris.",
        "status": "pending",
        "has_water": True,
        "lat": 48.8584,
        "lon": 2.2945,
        "terrain_archetype": "DniproUrban",
        "biome": "urban_river",
        "hero_landmark": "eiffel_tower",
        "town_names": ["Champ de Mars", "Trocadero", "Invalides", "Grenelle", "Passy", "Alma"],
        "roads": [
            "Pont d'Iena Causeway",
            "Avenue Gustave Eiffel",
            "Quai Branly",
            "Avenue de Suffren",
            "Pont de l'Alma",
        ],
        "landmarks": ["Eiffel Tower Esplanade", "Palais de Chaillot", "Ecole Militaire"],
        "landmark_meshes": ["landmark_tower", "landmark_cathedral", "landmark_fortress"],
        "civil_meshes": ["urban_midrise", "suburb_house", "industrial_depot"],
    },
    {
        "id": "istanbul_bosphorus",
        "name": "Istanbul: Bosphorus Strait",
        "theme": "coastal",
        "tag": "istanbul · bosphorus · strait",
        "desc": "Intercontinental Bosphorus naval choke point spanning Ortakoy and Beylerbeyi hillside neighborhoods beneath twin suspension spans.",
        "status": "pending",
        "has_water": True,
        "lat": 41.0453,
        "lon": 29.0342,
        "terrain_archetype": "GibraltarRock",
        "biome": "mediterranean_strait",
        "hero_landmark": "bosphorus_bridge",
        "town_names": ["Ortakoy", "Beylerbeyi", "Besiktas", "Uskudar", "Kuzguncuk", "Arnavutkoy"],
        "roads": [
            "Bosphorus Bridge Expressway",
            "Ciragan Coastal Ave",
            "Beylerbeyi Shore Rd",
            "Barbaros Boulevard",
            "Nakkastepe Ridge",
        ],
        "landmarks": ["Ortakoy Quay", "Beylerbeyi Bastion", "Dolmabahce Pier"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_port_crane"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    {
        "id": "cairo_nile",
        "name": "Cairo: Giza & Nile",
        "theme": "desert",
        "tag": "cairo · giza · nile bridges",
        "desc": "Nile river island crossings, Zamalek embankments, and dense Giza avenues opening onto the limestone pyramid plateau and desert ring road.",
        "status": "pending",
        "has_water": True,
        "lat": 30.0444,
        "lon": 31.2357,
        "terrain_archetype": "SuezCanal",
        "biome": "desert_river",
        "hero_landmark": "giza_pyramid",
        "town_names": ["Giza Plateau", "Zamalek", "Dokki", "Maadi", "Mohandessin", "Al-Haram"],
        "roads": [
            "6th October Bridge",
            "Al-Haram Boulevard",
            "Nile Corniche",
            "Cairo Ring Highway",
            "Zamalek Causeway",
        ],
        "landmarks": ["Giza Plateau Complex", "Cairo Citadel", "Zamalek River Pier"],
        "landmark_meshes": ["landmark_mosque", "landmark_fortress", "landmark_tower"],
        "civil_meshes": ["urban_midrise", "village_villa", "industrial_depot"],
    },
    {
        "id": "dubai_marina",
        "name": "Dubai: Marina & Palm",
        "theme": "urban",
        "tag": "dubai · marina · palm",
        "desc": "Supertall waterfront glass towers, Marina canal piers, and the multi-lane Sheikh Zayed desert expressway corridor.",
        "status": "pending",
        "has_water": True,
        "lat": 25.0805,
        "lon": 55.1403,
        "terrain_archetype": "TaiwanStrait",
        "biome": "coastal_desert",
        "hero_landmark": "burj_spire",
        "town_names": ["Dubai Marina", "JBR Waterfront", "Palm Crescent", "JLT Towers", "Media City", "Al Sufouh"],
        "roads": [
            "Sheikh Zayed Expressway",
            "King Salman Marina Blvd",
            "Palm Crescent Causeway",
            "JBR Waterfront Walk",
            "Al Naseem Spine",
        ],
        "landmarks": ["Burj Marina Spire", "Jebel Ali Pier", "Palm Gateway Tower"],
        "landmark_meshes": ["landmark_tower", "landmark_port_crane", "landmark_mosque"],
        "civil_meshes": ["urban_midrise", "industrial_depot", "village_villa"],
    },
    {
        "id": "baltic_suwalki",
        "name": "Suwalki Gap Corridor",
        "theme": "temperate",
        "tag": "suwalki · baltic · forest corridor",
        "desc": "Wooded Polish-Lithuanian border ridges flanking the E67 Via Baltica armored highway, fortified bunkers, and frontier tank villages.",
        "status": "pending",
        "has_water": False,
        "lat": 54.1510,
        "lon": 23.1820,
        "terrain_archetype": "SuwalkiGap",
        "biome": "baltic_corridor",
        "hero_landmark": "alpine_bunker_fort",
        "town_names": ["Suwalki", "Szypliszki", "Kalvarija", "Sejny", "Lazdijai", "Budzisko"],
        "roads": [
            "Via Baltica E67",
            "Budzisko Border Hwy",
            "Sejny Forest Ridge Rd",
            "Szypliszki Tank Track",
            "Kalvarija Bypass",
        ],
        "landmarks": ["Border Command Bunker", "Suwalki Logistics Hub", "Sejny Abbey"],
        "landmark_meshes": ["landmark_fortress", "landmark_cathedral"],
        "civil_meshes": ["suburb_house", "village_villa", "industrial_depot"],
    },
    {
        "id": "hormuz_island",
        "name": "Qeshm & Hormuz Battery",
        "theme": "coastal",
        "tag": "hormuz · qeshm · anti-ship",
        "desc": "Arid Strait of Hormuz island fortress lined with coastal anti-ship missile ridges, oil loading terminals, and narrow tanker channels.",
        "status": "pending",
        "has_water": True,
        "lat": 26.9581,
        "lon": 56.2719,
        "terrain_archetype": "HormuzStrait",
        "biome": "coastal_desert",
        "hero_landmark": "oil_refinery_rig",
        "town_names": ["Qeshm City", "Laft Port", "Dargahan", "Hormoz Island", "Suza", "Kaveh Terminal"],
        "roads": [
            "Qeshm Coastal Hwy",
            "Laft Ferry Causeway",
            "Kaveh Oil Terminal Rd",
            "Hormoz Ridge Battery Track",
            "Suza Corniche",
        ],
        "landmarks": ["Kaveh Oil Rig", "Qeshm Coastal Battery", "Laft Container Quay"],
        "landmark_meshes": ["landmark_port_crane", "landmark_fortress", "landmark_mosque"],
        "civil_meshes": ["industrial_depot", "village_villa", "urban_midrise"],
    },
]


def _seed_rng(tag: str) -> random.Random:
    h = int(hashlib.sha256(tag.encode("utf-8")).hexdigest()[:16], 16)
    return random.Random(h)


def verify_png_ihdr(path: Path, expected_w: int, expected_h: int) -> Tuple[int, int, int, int]:
    raw = path.read_bytes()
    if not raw.startswith(b"\x89PNG\r\n\x1a\n") or raw[12:16] != b"IHDR":
        raise RuntimeError(f"Invalid PNG signature/IHDR: {path}")
    w, h, bit_depth, color_type = struct.unpack(">IIBB", raw[16:26])
    if (w, h, bit_depth, color_type) != (expected_w, expected_h, 8, 2):
        raise RuntimeError(f"Unexpected PNG IHDR in {path}: {(w, h, bit_depth, color_type)}")
    return w, h, bit_depth, color_type


def update_manifest_c6(manifest_path: Path) -> Tuple[int, int]:
    """Idempotently upsert the 6 Cycle 6 maps into Content/Data/ww3_spec_manifest.json."""
    data = json.loads(manifest_path.read_text(encoding="utf-8"))
    existing_maps: List[Dict[str, Any]] = list(data.get("maps", []))
    by_id: Dict[str, int] = {str(m["id"]): idx for idx, m in enumerate(existing_maps)}

    added = 0
    for spec in C6_MAPS:
        entry = {
            "id": spec["id"],
            "name": spec["name"],
            "theme": spec["theme"],
            "tag": spec["tag"],
            "desc": spec["desc"],
            "status": spec["status"],
            "has_water": bool(spec["has_water"]),
        }
        if spec["id"] in by_id:
            existing_maps[by_id[spec["id"]]] = entry
        else:
            existing_maps.append(entry)
            by_id[spec["id"]] = len(existing_maps) - 1
            added += 1

    data["maps"] = existing_maps
    manifest_path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    return len(existing_maps), added


def _build_base_osm_spec(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    reg_key = f"c6_{mid}"
    dem_pipe.MAP_GEO_SPECS[mid] = (
        float(spec["lat"]),
        float(spec["lon"]),
        spec["terrain_archetype"],
        spec["biome"],
        reg_key,
    )
    dem_pipe.REGIONS[reg_key] = {
        "lat": float(spec["lat"]),
        "lon": float(spec["lon"]),
        "query_osm": False,
        "places": list(spec["town_names"]),
        "roads": list(spec["roads"]),
        "landmarks": list(spec["landmarks"]),
        "landmark_meshes": list(spec["landmark_meshes"]),
        "civil_meshes": list(spec["civil_meshes"]),
    }
    osm_cache = {
        reg_key: {
            "places": list(spec["town_names"]),
            "roads": list(spec["roads"]),
            "landmarks": list(spec["landmarks"]),
        }
    }
    map_info = {
        "map_id": mid,
        "display_name": spec["name"],
        "theme": spec["theme"],
        "has_water": bool(spec["has_water"]),
    }
    return dem_pipe.build_map_osm_json(map_info, osm_cache)


def _guarantee_overpass(
    osm_spec: Dict[str, Any],
    c3_props: List[Dict[str, Any]],
    buildings: Sequence[Tuple[float, float, float]],
    existing_props: Sequence[Tuple[float, float]],
) -> None:
    if any(p["prop"] == "highway_overpass" for p in c3_props):
        return
    has_water = bool(osm_spec.get("has_water", False))
    hero_pos = osm_spec["hero_landmark_pos"]
    polylines = osm_spec["road_polylines"]
    c3_coords = [(float(p["x"]), float(p["y"])) for p in c3_props]
    arterials = [pl for pl in polylines if pl.get("class") == "arterial"] or polylines[:2]
    for pl in arterials:
        for ox, oy, oyaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=3800.0):
            if has_water and abs(ox) < 3500.0:
                continue
            if not c3_enrich._is_clear_c3(
                ox, oy, has_water, buildings, hero_pos, existing_props,
                min_bld_dist=1050.0, min_hero_dist=1400.0, min_prop_dist=380.0, min_water_x=3400.0,
            ):
                continue
            if any(math.hypot(ox - cx, oy - cy) < 2200.0 for cx, cy in c3_coords):
                continue
            c3_props.append({
                "prop": "highway_overpass",
                "mesh": c3_enrich.C3_PROP_MESH_MAP["highway_overpass"],
                "x": round(ox, 1),
                "y": round(oy, 1),
                "yaw": round(oyaw % 360.0, 1),
                "scale": 1.0,
            })
            return


def build_c6_enriched_osm(spec: Dict[str, Any]) -> Dict[str, Any]:
    mid = spec["id"]
    osm_spec = _build_base_osm_spec(spec)

    hero_pos, _ = c2_enrich.choose_hero_landmark_pos(osm_spec, _seed_rng(f"c6::{mid}::hero"))
    polylines = c2_enrich.build_road_polylines(osm_spec, hero_pos, _seed_rng(f"c6::{mid}::roads"))
    if len(polylines) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(polylines)}")

    osm_spec["hero_landmark"] = spec["hero_landmark"]
    osm_spec["hero_landmark_pos"] = hero_pos
    osm_spec["road_polylines"] = polylines

    c2_enrich.enrich_district_density(osm_spec, hero_pos, polylines, _seed_rng(f"c6::{mid}::dense"))
    base_props = c2_enrich.build_street_props(osm_spec, hero_pos, polylines, _seed_rng(f"c6::{mid}::props"))

    osm_spec["street_props"] = base_props
    c3_props = c3_enrich.build_c3_street_props(osm_spec, _seed_rng(f"c6_c3::{mid}"))

    buildings: List[Tuple[float, float, float]] = [
        (float(b["x"]), float(b["y"]), float(b.get("scale_cm", 920.0)))
        for d in osm_spec["districts"]
        for b in d.get("buildings", [])
    ]
    existing_coords = [(float(p["x"]), float(p["y"])) for p in base_props]
    _guarantee_overpass(osm_spec, c3_props, buildings, existing_coords)

    target_total = 40 + _seed_rng(f"c6::cnt::{mid}").randint(0, 4)
    target_base = max(24, min(len(base_props), target_total - len(c3_props)))
    if len(base_props) > target_base:
        keep: List[Dict[str, Any]] = []
        counts: Counter[str] = Counter()
        remainder: List[Dict[str, Any]] = []
        for p in base_props:
            kind = p["prop"]
            if counts[kind] < 3:
                keep.append(p)
                counts[kind] += 1
            else:
                remainder.append(p)
        base_props = keep + remainder[: max(0, target_base - len(keep))]

    combined_props = base_props + c3_props
    while len(combined_props) > 44:
        c = Counter(p["prop"] for p in combined_props)
        removable = [i for i, p in enumerate(combined_props) if c[p["prop"]] > 3]
        if not removable:
            break
        combined_props.pop(removable[-1])

    if len(combined_props) < 40:
        lamp_mesh = c2_enrich.PROP_MESH_MAP["streetlamp"]
        used_xy = [(float(p["x"]), float(p["y"])) for p in combined_props]
        has_water = bool(osm_spec["has_water"])
        for pl in polylines:
            for sx, sy, yaw in c3_enrich._sample_polyline_with_tangents(pl.get("points", []), step_cm=1550.0):
                if len(combined_props) >= 40:
                    break
                nx = -math.sin(math.radians(yaw)) * 280.0
                ny = math.cos(math.radians(yaw)) * 280.0
                px, py = sx + nx, sy + ny
                if c3_enrich._is_clear_c3(
                    px, py, has_water, buildings, hero_pos, used_xy,
                    min_bld_dist=520.0, min_hero_dist=1000.0, min_prop_dist=420.0, min_water_x=2600.0,
                ):
                    combined_props.append({
                        "prop": "streetlamp",
                        "mesh": lamp_mesh,
                        "x": round(px, 1),
                        "y": round(py, 1),
                        "yaw": round((yaw + 90.0) % 360.0, 1),
                        "scale": 1.0,
                    })
                    used_xy.append((px, py))
            if len(combined_props) >= 40:
                break

    osm_spec["street_props"] = combined_props
    return osm_spec


def validate_c6_osm(osm_spec: Dict[str, Any]) -> None:
    mid = osm_spec["map_id"]
    b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
    if not (35 <= b_cnt <= 68):
        raise RuntimeError(f"{mid}: building_count={b_cnt} outside [35, 68]")
    hx, hy = float(osm_spec["hero_landmark_pos"][0]), float(osm_spec["hero_landmark_pos"][1])
    if math.hypot(hx + 11000.0, hy) < 3000.0 or math.hypot(hx - 11000.0, hy) < 3000.0:
        raise RuntimeError(f"{mid}: hero_landmark_pos inside Base0/Base1 ({hx}, {hy})")
    for d in osm_spec["districts"]:
        if d.get("building_count") != len(d["buildings"]):
            raise RuntimeError(f"{mid}: district {d['name']} building_count mismatch")
        for b in d["buildings"]:
            bx, by = float(b["x"]), float(b["y"])
            if math.hypot(bx + 11000.0, by) < 2400.0 or math.hypot(bx - 11000.0, by) < 2400.0:
                raise RuntimeError(f"{mid}: building in HQ base ({bx}, {by})")
            if abs(by) < 750.0:
                raise RuntimeError(f"{mid}: building in main road ({bx}, {by})")
            if osm_spec["has_water"] and abs(bx) < 2450.0:
                raise RuntimeError(f"{mid}: building in water channel ({bx}, {by})")

    if len(osm_spec["road_polylines"]) != 6:
        raise RuntimeError(f"{mid}: expected 6 road_polylines, got {len(osm_spec['road_polylines'])}")
    sp = osm_spec["street_props"]
    if not (40 <= len(sp) <= 44):
        raise RuntimeError(f"{mid}: street_props={len(sp)} outside [40, 44]")

    kinds = {p["prop"] for p in sp}
    required_c3 = {"suburb_fence_yard", "civilian_bus", "highway_overpass"}
    if osm_spec["has_water"]:
        required_c3.add("harbor_pier")
    missing_c3 = required_c3 - kinds
    if missing_c3:
        raise RuntimeError(f"{mid}: missing Cycle 3 props: {sorted(missing_c3)}")


def build_maps_and_minimaps(minimaps_dir: Path) -> Dict[str, Any]:
    t0 = time.perf_counter()
    total_manifest_maps, added = update_manifest_c6(MANIFEST_PATH)
    print(f"[C6 Maps] Updated manifest: {total_manifest_maps} canonical maps (+{added} new)")

    MAPS_DIR.mkdir(parents=True, exist_ok=True)
    minimaps_dir.mkdir(parents=True, exist_ok=True)

    needed_arches = sorted({m["terrain_archetype"] for m in C6_MAPS})
    fields = {arch: dem_pipe.sculpt_archetype_terrain(arch) for arch in needed_arches}

    records: List[Dict[str, Any]] = []
    for spec in C6_MAPS:
        mid = spec["id"]
        osm_spec = build_c6_enriched_osm(spec)
        validate_c6_osm(osm_spec)

        json_path = MAPS_DIR / f"{mid}_osm.json"
        json_path.write_text(json.dumps(osm_spec, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")

        mm_path = minimaps_dir / f"T_Minimap_{mid}.png"
        mm_info = dem_pipe.render_minimap_512(osm_spec, fields[osm_spec["terrain_archetype"]], mm_path)
        verify_png_ihdr(mm_path, 512, 512)

        b_cnt = sum(len(d["buildings"]) for d in osm_spec["districts"])
        sp_cnt = len(osm_spec["street_props"])
        records.append({
            "map_id": mid,
            "hero_landmark": osm_spec["hero_landmark"],
            "hero_landmark_pos": osm_spec["hero_landmark_pos"],
            "terrain_archetype": osm_spec["terrain_archetype"],
            "buildings": b_cnt,
            "polylines": len(osm_spec["road_polylines"]),
            "street_props": sp_cnt,
            "minimap_bytes": mm_info["bytes"],
        })
        print(
            f"  [OK] {mid:20s} | hero={osm_spec['hero_landmark']:20s} pos={osm_spec['hero_landmark_pos']} "
            f"| blds={b_cnt} | props={sp_cnt} | minimap={mm_info['bytes']:,d}B",
            flush=True,
        )

    total_osm = len(list(MAPS_DIR.glob("*_osm.json")))
    total_mm = len(list(minimaps_dir.glob("T_Minimap_*.png")))
    elapsed = round(time.perf_counter() - t0, 2)
    print(f"[C6 Maps] Complete in {elapsed}s: manifest={total_manifest_maps}, OSM JSONs={total_osm}, Minimaps={total_mm}")
    return {"manifest_maps": total_manifest_maps, "total_osm": total_osm, "total_minimaps": total_mm, "maps": records}


# ==============================================================================
# PART 3: 5 Weathered 2048x2048 PBR Skin Sets (15 Lossless RGB8 PNGs)
# ==============================================================================

def _broadcast_rgb(rgb: Tuple[float, float, float], h: int, w: int) -> np.ndarray:
    return np.broadcast_to(np.array(rgb, dtype=np.float32), (h, w, 3)).copy()


def _rect_hatch(
    u1: np.ndarray, v1: np.ndarray, u0: float, u1_b: float, v0: float, v1_b: float, seam_w: float = 0.0045
) -> Tuple[np.ndarray, np.ndarray]:
    inside = (u1 >= u0) & (u1 <= u1_b) & (v1 >= v0) & (v1 <= v1_b)
    du = np.minimum(np.abs(u1 - u0), np.abs(u1 - u1_b))
    dv = np.minimum(np.abs(v1 - v0), np.abs(v1 - v1_b))
    in_u = (u1 >= u0 - seam_w) & (u1 <= u1_b + seam_w)
    in_v = (v1 >= v0 - seam_w) & (v1 <= v1_b + seam_w)
    edge_h = np.exp(-((dv / seam_w) ** 2)) * in_u
    edge_v = np.exp(-((du / seam_w) ** 2)) * in_v
    groove = np.clip(np.maximum(edge_h, edge_v), 0.0, 1.0)
    return inside.astype(np.float32), groove.astype(np.float32)


def gen_mbt_nato_tan_era(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """1. Matte desert CARC tan composite panels, reactive armor brick seams, rivets, weld lines, soot & dust."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.010, bolt_freq=10, weld_strength=0.72)
    era = c2_skins.era_brick_layer(u1, v1, 12, 5, band_v_min=0.22, band_v_max=0.60, seed=6101)

    col = _broadcast_rgb((0.52, 0.44, 0.33), h_sz, w_sz)
    col *= era["var"][..., None]
    col *= (1.0 - 0.46 * era["gap"][..., None])
    col = col * (1.0 - 0.14 * era["bolts"][..., None]) + era["bolts"][..., None] * np.array([0.48, 0.47, 0.43], dtype=np.float32) * 0.14

    extra_h = 0.34 * era["bevel"] - 0.80 * era["gap"] + 0.56 * era["bolts"]
    extra_ao = 0.42 * era["gap"]
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=6110, base_rough=0.72,
        steel_rgb=(0.50, 0.51, 0.52),
        mud_rgb=(0.58, 0.50, 0.36), mud_strength=0.45,
        chip_strength=0.58, streak_strength=0.42, soot_strength=0.48,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.8,
    )


def gen_mbt_east_relikt_olive(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """2. Russian/Eastern protective olive-green painted steel, Relikt ERA wedge seams, chipped edges & lower mud."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 6, 6, stagger=True, seam_w=0.011, bolt_freq=8, weld_strength=0.78)
    era = c2_skins.era_brick_layer(u1, v1, 10, 6, band_v_min=0.20, band_v_max=0.64, seed=6201)

    c_olive = np.array([0.34, 0.38, 0.26], dtype=np.float32)
    c_dark = np.array([0.27, 0.31, 0.22], dtype=np.float32)
    patch = c2_skins.fbm(u1, v1, 4, 3, seed=6202)
    col = _broadcast_rgb(tuple(c_olive), h_sz, w_sz)
    m_d = np.clip((patch - 0.50) * 7.0, 0.0, 1.0)[..., None]
    col = col * (1.0 - 0.45 * m_d) + c_dark * (0.45 * m_d)

    # Relikt ERA angled wedge rib accent along brick centers
    wedge_rib = np.clip(1.0 - np.abs(((v1 * 6.0) % 1.0) - 0.5) / 0.08, 0.0, 1.0) * era["mask"]
    col *= era["var"][..., None]
    col *= (1.0 - 0.52 * era["gap"][..., None])
    col = col * (1.0 - 0.14 * era["bolts"][..., None]) + era["bolts"][..., None] * np.array([0.48, 0.50, 0.46], dtype=np.float32) * 0.14

    extra_h = 0.34 * era["bevel"] + 0.28 * wedge_rib - 0.84 * era["gap"] + 0.58 * era["bolts"]
    extra_ao = 0.46 * era["gap"] + 0.12 * wedge_rib
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=6210, base_rough=0.69,
        steel_rgb=(0.52, 0.54, 0.55),
        mud_rgb=(0.30, 0.25, 0.18), mud_strength=0.72,
        chip_strength=0.76, streak_strength=0.46, soot_strength=0.32,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.9,
    )


def gen_jltv_desert_carc(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """3. Modern US/NATO desert tan ballistic armor panels, louvered vents, door hinges, bolt arrays & sand abrasion."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 8, stagger=False, seam_w=0.0085, bolt_freq=12, weld_strength=0.35)

    col = _broadcast_rgb((0.54, 0.46, 0.35), h_sz, w_sz)

    # Recessed crew ballistic doors & external hinge knuckles
    d1_in, d1_gr = _rect_hatch(u1, v1, 0.14, 0.44, 0.28, 0.72)
    d2_in, d2_gr = _rect_hatch(u1, v1, 0.56, 0.86, 0.28, 0.72)
    door_gr = np.clip(d1_gr + d2_gr, 0.0, 1.0)
    hinges = np.zeros((h_sz, w_sz), dtype=np.float32)
    for hx in (0.145, 0.565):
        for hy in (0.36, 0.62):
            dist_h = np.sqrt(((u1 - hx) / 0.012) ** 2 + ((v1 - hy) / 0.022) ** 2)
            hinges = np.maximum(hinges, np.clip(1.0 - dist_h, 0.0, 1.0))

    # Louvered engine cooling vents (upper hood zones)
    l1_m, l1_h = c2_skins.louver_vents(u1, v1, 0.16, 0.42, 0.08, 0.21, slats=12)
    l2_m, l2_h = c2_skins.louver_vents(u1, v1, 0.58, 0.84, 0.08, 0.21, slats=12)
    louver_m = np.clip(l1_m + l2_m, 0.0, 1.0)
    louver_h = l1_h + l2_h

    col *= (1.0 - 0.44 * door_gr[..., None])
    col = col * (1.0 - 0.22 * louver_m[..., None]) + louver_m[..., None] * np.array([0.38, 0.33, 0.25], dtype=np.float32) * 0.22
    col = col * (1.0 - 0.18 * hinges[..., None]) + hinges[..., None] * np.array([0.34, 0.32, 0.28], dtype=np.float32) * 0.18

    extra_h = 0.22 * np.clip(d1_in + d2_in, 0.0, 1.0) - 0.82 * door_gr + 0.55 * hinges + 0.60 * louver_h
    extra_ao = 0.42 * door_gr + 0.28 * louver_m
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=6310, base_rough=0.71,
        steel_rgb=(0.50, 0.51, 0.52),
        mud_rgb=(0.58, 0.50, 0.37), mud_strength=0.40,
        chip_strength=0.52, streak_strength=0.36,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.6,
    )


def gen_hemtt_logistics_drab(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """4. Weathered NATO olive-drab heavy chassis & ribbed canvas tarp weave, warning stencils & road grime."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 6, stagger=False, seam_w=0.0095, bolt_freq=10, weld_strength=0.55)

    micro = c2_skins.fbm(u1, v1, 24, 4, seed=6401)
    fine = c2_skins.fbm(u1, v1, 72, 3, seed=6402)
    mud_n = c2_skins.fbm(u1, v1, 8, 4, seed=6403)
    chip_n = c2_skins.fbm(u1, v1, 24, 3, seed=6404)

    # Split UV: v in [0.0, 0.48] ribbed canvas cargo tarp; v in [0.48, 1.0] heavy CARC olive-drab chassis
    tarp_mask = (v1 < 0.48).astype(np.float32)
    chassis_mask = 1.0 - tarp_mask

    # Heavy chassis olive-drab
    col = _broadcast_rgb((0.36, 0.39, 0.27), h_sz, w_sz)
    col *= (0.91 + 0.11 * p["pvar"][..., None] + 0.08 * micro[..., None])

    # Canvas tarp weave + rhythmic arched bow ribs + tie-down straps
    warp = 0.5 + 0.5 * np.sin(u1 * np.float32(2.0 * np.pi * 240.0))
    weft = 0.5 + 0.5 * np.sin(v1 * np.float32(2.0 * np.pi * 240.0))
    weave = 0.5 * (warp + weft)
    tarp_ribs = np.exp(-(((np.abs(((u1 * 8.0) % 1.0) - 0.5)) / 0.09) ** 2)) * tarp_mask
    tarp_col = np.array([0.44, 0.42, 0.31], dtype=np.float32) * (0.90 + 0.12 * weave[..., None] + 0.08 * micro[..., None])
    tarp_col *= (1.0 - 0.14 * tarp_ribs[..., None])
    col = col * chassis_mask[..., None] + tarp_col * tarp_mask[..., None]

    # Tie-down webbing straps & grommets along tarp hem v ~ 0.46
    hem = ((v1 >= 0.445) & (v1 <= 0.478)).astype(np.float32)
    col = col * (1.0 - 0.42 * hem[..., None]) + hem[..., None] * np.array([0.24, 0.25, 0.20], dtype=np.float32) * 0.42

    # Warning caution chevron stencil along upper chassis rail (v in [0.51, 0.545])
    band = (v1 >= 0.51) & (v1 <= 0.545) & (u1 >= 0.14) & (u1 <= 0.86)
    chev = (((u1 * 28.0 + v1 * 28.0) % 1.0) > 0.50) & band
    col[band] = [0.22, 0.23, 0.19]
    col[chev] = [0.64, 0.52, 0.17]

    # Chassis seams, rivets & road grime
    col *= (1.0 - 0.46 * p["seam"][..., None] * chassis_mask[..., None])
    skirt_bias = np.clip((v1 - 0.62) * 2.4, 0.0, 1.0)
    mud_m = np.clip((mud_n - 0.42) * 2.2 * skirt_bias, 0.0, 0.64)
    col = col * (1.0 - mud_m[..., None]) + np.array([0.33, 0.28, 0.21], dtype=np.float32) * mud_m[..., None]
    chips = np.clip(p["edge_band"] * (chip_n - 0.40) * 2.6 * chassis_mask, 0.0, 1.0)
    col = col * (1.0 - chips[..., None]) + np.array([0.50, 0.52, 0.54], dtype=np.float32) * chips[..., None]

    h_map = (
        (0.24 * micro + 0.14 * fine - 0.80 * p["seam"] + 0.55 * p["bolts"] + 0.42 * p["welds"]) * chassis_mask
        + (0.28 * weave + 0.45 * tarp_ribs + 0.20 * micro) * tarp_mask
        + 0.18 * mud_m
    )
    ao = np.clip(0.94 - 0.42 * p["seam"] * chassis_mask - 0.20 * hem - 0.16 * mud_m, 0.25, 1.0)
    rough = np.clip(
        (0.68 + 0.12 * (micro - 0.5) + 0.16 * mud_m) * chassis_mask + (0.86 + 0.08 * weave) * tarp_mask,
        0.30, 0.94,
    )
    metal = np.clip((0.10 + 0.68 * chips + 0.40 * np.clip(p["bolts"], 0.0, 1.0)) * chassis_mask, 0.02, 0.84)
    return c2_skins.to_u8(col), c2_skins.height_to_normal(h_map, strength=3.6), c2_skins.pack_arm(ao, rough, metal)


def gen_bridge_weathered_steel(u1: np.ndarray, v1: np.ndarray) -> Tuple[np.ndarray, np.ndarray, np.ndarray]:
    """5. Riveted industrial blue-grey bridge steel plates, rust streaks at gusset joints & expansion bolts."""
    h_sz, w_sz = v1.shape[0], u1.shape[1]
    p = c2_skins.panel_grid_details(u1, v1, 8, 8, stagger=True, seam_w=0.009, bolt_freq=12, weld_strength=0.60)

    # Heavy riveted girder gusset splice plates at vertical & horizontal intersections
    gusset_u = np.exp(-(((np.abs(((u1 * 4.0) % 1.0) - 0.5)) / 0.065) ** 4))
    gusset_v = np.exp(-(((np.abs(((v1 * 4.0) % 1.0) - 0.5)) / 0.065) ** 4))
    gusset = np.clip(np.maximum(gusset_u, gusset_v), 0.0, 1.0)
    # Double-row hex rivets along gusset flange lines
    grx = ((u1 * 32.0) % 1.0) - 0.5
    gry = ((v1 * 32.0) % 1.0) - 0.5
    d_riv = np.sqrt((grx / 32.0) ** 2 + (gry / 32.0) ** 2)
    gusset_rivets = np.clip(1.0 - d_riv / 0.0068, 0.0, 1.0) * (gusset > 0.25).astype(np.float32)

    col = _broadcast_rgb((0.37, 0.41, 0.45), h_sz, w_sz)
    col = col * (1.0 - 0.12 * gusset[..., None]) + gusset[..., None] * np.array([0.33, 0.37, 0.41], dtype=np.float32) * 0.12
    col = col * (1.0 - 0.18 * gusset_rivets[..., None]) + gusset_rivets[..., None] * np.array([0.48, 0.50, 0.53], dtype=np.float32) * 0.18

    extra_h = 0.28 * gusset + 0.62 * gusset_rivets
    extra_ao = 0.18 * gusset * (1.0 - gusset_rivets)
    return c2_skins._assemble_pbr_armor(
        u1, v1, col, p, seed=6510, base_rough=0.64,
        steel_rgb=(0.54, 0.56, 0.58),
        mud_rgb=None, mud_strength=0.0,
        chip_strength=0.62, streak_strength=0.55, rust_strength=0.68,
        extra_height=extra_h, extra_ao=extra_ao, normal_strength=3.8,
    )


C6_SKIN_GENERATORS = {
    "MBT_NATO_Tan_ERA":       gen_mbt_nato_tan_era,
    "MBT_East_Relikt_Olive":  gen_mbt_east_relikt_olive,
    "JLTV_Desert_CARC":       gen_jltv_desert_carc,
    "HEMTT_Logistics_Drab":   gen_hemtt_logistics_drab,
    "Bridge_Weathered_Steel": gen_bridge_weathered_steel,
}


def build_skins_2k(out_dir: Path, size: int = SKIN_SIZE) -> Dict[str, Any]:
    t0 = time.perf_counter()
    u1, v1 = c2_skins.make_uv_1d(size)
    out_dir.mkdir(parents=True, exist_ok=True)

    records: List[Dict[str, Any]] = []
    for name, fn in C6_SKIN_GENERATORS.items():
        ts = time.perf_counter()
        d_u8, n_u8, arm_u8 = fn(u1, v1)
        lum = c2_skins.mean_luminance(d_u8)
        if not (0.28 <= lum <= 0.52):
            raise RuntimeError(f"{name}: mean_luminance={lum:.4f} outside [0.28, 0.52]")

        mean_rough = float(np.mean(arm_u8[..., 1].astype(np.float32) / 255.0))
        mean_metal = float(np.mean(arm_u8[..., 2].astype(np.float32) / 255.0))

        d_path = out_dir / f"{name}_D.png"
        n_path = out_dir / f"{name}_N.png"
        arm_path = out_dir / f"{name}_ARM.png"

        b_d = c2_skins.write_rgb_png(d_path, d_u8)
        b_n = c2_skins.write_rgb_png(n_path, n_u8)
        b_arm = c2_skins.write_rgb_png(arm_path, arm_u8)
        for p in (d_path, n_path, arm_path):
            verify_png_ihdr(p, size, size)

        dt = round(time.perf_counter() - ts, 2)
        records.append({
            "name": name,
            "size": size,
            "mean_luminance": round(lum, 4),
            "mean_roughness": round(mean_rough, 4),
            "mean_metallic": round(mean_metal, 4),
            "D_bytes": b_d,
            "N_bytes": b_n,
            "ARM_bytes": b_arm,
            "sec": dt,
        })
        print(
            f"  [OK] {name:24s} ({size}x{size} | lum={lum:.3f} rough={mean_rough:.2f} metal={mean_metal:.2f} | "
            f"D={b_d:,d}B, N={b_n:,d}B, ARM={b_arm:,d}B) in {dt}s",
            flush=True,
        )

    elapsed = round(time.perf_counter() - t0, 2)
    report = {
        "status": "OK" if len(records) == len(C6_SKIN_GENERATORS) else "ERROR",
        "out_dir": str(out_dir),
        "total_sets": len(records),
        "total_pngs": len(records) * 3,
        "resolution": f"{size}x{size}",
        "elapsed_sec": elapsed,
        "sets": records,
    }
    report_path = out_dir / "cycle6_skins2k_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Cycle6_Skins2K] Built {len(records)} sets ({len(records)*3} PNGs) at {size}x{size} in {elapsed}s -> {report_path}")
    return report


def main() -> int:
    args = parse_args()
    if args.only in ("all", "landmarks"):
        build_landmarks(Path(args.landmarks_dir).resolve())
    if args.only in ("all", "maps"):
        build_maps_and_minimaps(Path(args.minimaps_dir).resolve())
    if args.only in ("all", "skins"):
        build_skins_2k(Path(args.skins_dir).resolve(), size=args.skin_size)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
