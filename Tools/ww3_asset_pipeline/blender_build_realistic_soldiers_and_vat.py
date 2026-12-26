#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Realistic Human Infantry & GPU VAT Builder
=================================================================================
Replaces legacy box-robot infantry with real high-detail UV-textured human soldiers
built from C:\\WW3_Build\\_Staging\\Converted\\ArticulatedSoldiers\\sol_{w,e,m}_{idle,crouch}.glb:

  A. 5 Distinct Real Human Role Silhouettes:
     - SM_WW3_Inf_Rifleman.glb   (sol_m_idle, 180 cm, feet Z=0)
     - SM_WW3_Inf_ATGM.glb       (sol_w_idle + UV-mapped olive-drab shoulder ATGM tube, optics pod, venturi cone)
     - SM_WW3_Inf_Sniper.glb     (sol_e_crouch + extended dark-gunmetal suppressed sniper barrel, scope, shoulder pack)
     - SM_WW3_Inf_Engineer.glb   (sol_w_idle + heavy UV-mapped engineer repair/radio backpack & cylinders)
     - SM_WW3_Inf_Commander.glb  (sol_m_idle + tactical radio field pack + tall slender whip antenna)

  B. Real Human Textured GPU VAT:
     - SM_WW3_MassSoldier_VAT.glb (sol_m_idle decimated to ~1200-1600 verts, UV0 camo preserved, UV1 UVMap_VAT)
     - T_WW3_Soldier_VAT_Pos.png  (lossless linear RGB8, width=num_verts, height=32, +-80 cm range)
     - w5_vat_meta.json

Usage:
  blender --background --python Tools/ww3_asset_pipeline/blender_build_realistic_soldiers_and_vat.py -- ^
      --out-dir C:\\WW3_Build\\_Staging\\Converted\\Wave5\\Infantry
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import time
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple

import numpy as np


DEFAULT_SOLDIER_DIR = Path(r"C:\WW3_Build\_Staging\Converted\ArticulatedSoldiers")
DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Wave5\Infantry")
NUM_FRAMES = 32
MAX_DISP_CM = 80.0
VAT_TARGET_VERTS = 1480
VAT_MAX_VERTS = 2048


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]
    parser = argparse.ArgumentParser(description="Build 5 realistic human infantry GLBs and textured GPU VAT.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for Infantry GLBs & VAT.")
    parser.add_argument("--soldier-dir", default=str(DEFAULT_SOLDIER_DIR), help="Directory containing sol_*.glb.")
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


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_linear_rgb_png(path: Path, width: int, height: int, rgb_u8: np.ndarray) -> None:
    """Write a lossless linear RGB8 PNG directly from uint8 (H, W, 3) array (zero sRGB gamma)."""
    assert rgb_u8.shape == (height, width, 3) and rgb_u8.dtype == np.uint8
    stride = width * 3
    raw = bytearray(height * (1 + stride))
    for y in range(height):
        off = y * (1 + stride)
        raw[off] = 0
        raw[off + 1 : off + 1 + stride] = rgb_u8[y].tobytes()

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    png_bytes = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)


def _sanitize_materials_and_images_for_ue5(bpy) -> None:
    """Remove MAPPING shader nodes and re-encode any packed/WebP images into fresh in-memory PNG datablocks."""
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


def export_glb_ue5_safe(bpy, obj, out_path: Path) -> int:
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


def _create_pbr_mat(
    bpy, name: str, rgba: Tuple[float, float, float, float], metallic: float, roughness: float
):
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
    return mat


def _import_normalized_soldier(bpy, Matrix, glb_path: Path, target_height_cm: float, name: str):
    """Import articulated soldier GLB, rotate +90Z (+X forward), center spine XY=0, ground Z=0, scale to height."""
    if not glb_path.is_file():
        raise FileNotFoundError(f"Required articulated soldier GLB missing: {glb_path}")

    bpy.ops.import_scene.gltf(filepath=str(glb_path))
    meshes = [o for o in bpy.context.scene.objects if o.type == "MESH"]
    if not meshes:
        raise RuntimeError(f"No MESH object found in {glb_path}")

    # Bake world transforms and join if multi-mesh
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
    obj.name = name
    obj.data.name = f"{name}_Mesh"
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)

    # Rotate +90 deg around Z so -Y facing becomes +X forward (+Y left, -Y right, -X back)
    rot_z = Matrix.Rotation(math.radians(90.0), 4, "Z")
    for v in obj.data.vertices:
        v.co = rot_z @ v.co

    # Identify body vertices (material_index == 0) so rifle barrel length does not skew XY center
    body_verts = {vi for p in obj.data.polygons if p.material_index == 0 for vi in p.vertices}
    if not body_verts:
        body_verts = set(range(len(obj.data.vertices)))

    zs = [v.co.z for v in obj.data.vertices]
    min_z = min(zs)
    raw_h = max(zs) - min_z
    if raw_h < 1e-4:
        raise RuntimeError(f"Degenerate zero-height soldier mesh in {glb_path}")

    scale = (target_height_cm * 0.01) / raw_h
    spine_pts = [
        obj.data.vertices[i].co
        for i in body_verts
        if obj.data.vertices[i].co.z > min_z + 0.84 * raw_h or obj.data.vertices[i].co.z < min_z + 0.16 * raw_h
    ]
    if not spine_pts:
        spine_pts = [obj.data.vertices[i].co for i in body_verts]

    cx = 0.5 * (min(p.x for p in spine_pts) + max(p.x for p in spine_pts))
    cy = 0.5 * (min(p.y for p in spine_pts) + max(p.y for p in spine_pts))
    for v in obj.data.vertices:
        v.co.x = (v.co.x - cx) * scale
        v.co.y = (v.co.y - cy) * scale
        v.co.z = (v.co.z - min_z) * scale

    obj.data.update()
    return obj


def _measure_soldier_anchors_cm(obj) -> Dict[str, Tuple[float, float, float]]:
    """Measure key attachment anchors on the normalized soldier mesh in centimeters."""
    mesh = obj.data
    body_vis = {vi for p in mesh.polygons if p.material_index == 0 for vi in p.vertices}
    rifle_vis = {vi for p in mesh.polygons if p.material_index != 0 for vi in p.vertices}
    pts_cm = [(v.co.x * 100.0, v.co.y * 100.0, v.co.z * 100.0) for v in mesh.vertices]
    max_z = max(p[2] for p in pts_cm)

    torso_back = [
        pts_cm[i]
        for i in body_vis
        if max_z * 0.58 <= pts_cm[i][2] <= max_z * 0.80 and pts_cm[i][0] < 4.0
    ]
    back_x = min(p[0] for p in torso_back) if torso_back else -15.0
    back_y = (sum(p[1] for p in torso_back) / len(torso_back)) if torso_back else -3.0
    back_z = max_z * 0.68

    r_shoulder = [
        pts_cm[i]
        for i in body_vis
        if max_z * 0.72 <= pts_cm[i][2] <= max_z * 0.85 and pts_cm[i][1] < back_y - 6.0
    ]
    if r_shoulder:
        sh_x = sum(p[0] for p in r_shoulder) / len(r_shoulder)
        sh_y = min(p[1] for p in r_shoulder) + 3.0
        sh_z = max(p[2] for p in r_shoulder) + 4.5
    else:
        sh_x, sh_y, sh_z = 5.0, -18.0, max_z * 0.82

    if rifle_vis:
        r_pts = [pts_cm[i] for i in rifle_vis]
        r_front = sorted(r_pts, key=lambda p: p[0], reverse=True)[:12]
        tip_x = sum(p[0] for p in r_front) / len(r_front)
        tip_y = sum(p[1] for p in r_front) / len(r_front)
        tip_z = sum(p[2] for p in r_front) / len(r_front)
        r_mid = [p for p in r_pts if tip_x - 45.0 <= p[0] <= tip_x - 15.0]
        rec_x = tip_x - 36.0
        rec_y = (sum(p[1] for p in r_mid) / len(r_mid)) if r_mid else tip_y
        rec_z = (max(p[2] for p in r_mid) + 1.5) if r_mid else (tip_z + 5.0)
    else:
        tip_x, tip_y, tip_z = 88.0, -3.0, max_z * 0.72
        rec_x, rec_y, rec_z = 52.0, -4.0, max_z * 0.75

    return {
        "back": (back_x, back_y, back_z),
        "r_shoulder": (sh_x, sh_y, sh_z),
        "rifle_tip": (tip_x, tip_y, tip_z),
        "rifle_rec": (rec_x, rec_y, rec_z),
    }


class GearBuilder:
    """Assembles clean UV-mapped tactical role equipment in cm and appends it to an existing soldier mesh."""

    def __init__(self, bmesh, Euler, Matrix):
        self.bmesh = bmesh
        self.Euler = Euler
        self.Matrix = Matrix
        self.bm = bmesh.new()

    def _xform(self, cx: float, cy: float, cz: float, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0):
        rot = self.Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
        return self.Matrix.Translation((cx, cy, cz)) @ rot

    def _tag(self, verts, mat_idx: int, xform, smooth: bool) -> None:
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
        self._tag(res["verts"], mat_idx, xform, smooth)

    def add_cyl(
        self, cx: float, cy: float, cz: float, r1: float, r2: float, length: float,
        segs: int, mat_idx: int, rx: float = 0.0, ry: float = 0.0, rz: float = 0.0, smooth: bool = True,
    ) -> None:
        res = self.bmesh.ops.create_cone(
            self.bm, cap_ends=True, cap_tris=False, segments=max(6, segs),
            radius1=r1, radius2=r2, depth=length,
        )
        self._tag(res["verts"], mat_idx, self._xform(cx, cy, cz, rx, ry, rz), smooth)

    def append_to_soldier(self, bpy, soldier_obj, gear_mats: Sequence) -> None:
        """Append gear geometry into soldier_obj with valid UV0 metric box projection."""
        if not self.bm.verts:
            self.bm.free()
            return

        self.bmesh.ops.triangulate(self.bm, faces=self.bm.faces)
        self.bmesh.ops.recalc_face_normals(self.bm, faces=self.bm.faces)
        self.bm.normal_update()
        target_uv_name = (
            soldier_obj.data.uv_layers[0].name
            if getattr(soldier_obj.data, "uv_layers", None) and len(soldier_obj.data.uv_layers) > 0
            else "UVMap"
        )
        uv_layer = self.bm.loops.layers.uv.get(target_uv_name) or self.bm.loops.layers.uv.new(target_uv_name)

        # Project clean metric box UVs (60 cm tile scale for crisp gear detail) before converting cm -> m
        uv_scale = 60.0
        for f in self.bm.faces:
            n = f.normal
            ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
            for loop in f.loops:
                co = loop.vert.co
                if az >= ax and az >= ay:
                    loop[uv_layer].uv = (co.x / uv_scale, co.y / uv_scale)
                elif ax >= ay:
                    loop[uv_layer].uv = (co.y / uv_scale, co.z / uv_scale)
                else:
                    loop[uv_layer].uv = (co.x / uv_scale, co.z / uv_scale)

        for v in self.bm.verts:
            v.co *= 0.01

        gear_mesh = bpy.data.meshes.new("TempGearMesh")
        self.bm.to_mesh(gear_mesh)
        self.bm.free()
        for gm in gear_mats:
            gear_mesh.materials.append(gm)

        gear_obj = bpy.data.objects.new("TempGearObj", gear_mesh)
        bpy.context.collection.objects.link(gear_obj)

        bpy.ops.object.select_all(action="DESELECT")
        soldier_obj.select_set(True)
        gear_obj.select_set(True)
        bpy.context.view_layer.objects.active = soldier_obj
        bpy.ops.object.join()


def _build_role_gear_mats(bpy) -> List:
    return [
        _create_pbr_mat(bpy, "WW3_Gear_OliveDrab", (0.21, 0.25, 0.16, 1.0), 0.12, 0.62),  # 0
        _create_pbr_mat(bpy, "WW3_Gear_Gunmetal",  (0.10, 0.11, 0.12, 1.0), 0.84, 0.36),  # 1
        _create_pbr_mat(bpy, "WW3_Gear_FieldPack", (0.29, 0.26, 0.19, 1.0), 0.02, 0.84),  # 2
        _create_pbr_mat(bpy, "WW3_Gear_OpticLens", (0.08, 0.28, 0.38, 1.0), 0.45, 0.14),  # 3
        _create_pbr_mat(bpy, "WW3_Gear_Accent",    (0.42, 0.34, 0.16, 1.0), 0.35, 0.48),  # 4
    ]


def build_realistic_infantry_role(
    bpy, bmesh, Euler, Matrix, soldier_dir: Path, role: str
):
    """Build one of the 5 realistic human infantry role StaticMeshes."""
    role_sources = {
        "Rifleman":  ("sol_m_idle.glb", 180.0),
        "ATGM":      ("sol_w_idle.glb", 180.0),
        "Sniper":    ("sol_e_crouch.glb", 132.0),
        "Engineer":  ("sol_w_idle.glb", 180.0),
        "Commander": ("sol_m_idle.glb", 180.0),
    }
    src_name, target_h = role_sources[role]
    stem = f"SM_WW3_Inf_{role}"
    soldier = _import_normalized_soldier(bpy, Matrix, soldier_dir / src_name, target_h, stem)
    anchors = _measure_soldier_anchors_cm(soldier)

    if role == "Rifleman":
        return soldier

    gear_mats = _build_role_gear_mats(bpy)
    gb = GearBuilder(bmesh, Euler, Matrix)
    bx, by, bz = anchors["back"]
    sx, sy, sz = anchors["r_shoulder"]
    tx, ty, tz = anchors["rifle_tip"]
    rx, ry, rz = anchors["rifle_rec"]

    if role == "ATGM":
        # Shoulder-mounted olive-drab ATGM launcher tube + CLU optics pod + flared rear venturi
        tx_l = sx + 8.0
        ty_l = sy - 3.5
        tz_l = sz + 4.5
        pitch = 86.0  # slight +4 deg upward elevation
        gb.add_cyl(tx_l, ty_l, tz_l, 8.2, 8.2, 122.0, 14, mat_idx=0, ry=pitch)               # Main launch tube
        gb.add_cyl(tx_l + 60.0, ty_l, tz_l + 4.2, 9.6, 9.4, 9.0, 14, mat_idx=4, ry=pitch)    # Front shock bumper
        gb.add_cyl(tx_l + 30.0, ty_l, tz_l + 2.1, 8.8, 8.8, 12.0, 14, mat_idx=1, ry=pitch)   # Barrel clamp band
        gb.add_cyl(tx_l - 66.0, ty_l, tz_l - 4.6, 8.4, 11.8, 18.0, 14, mat_idx=1, ry=pitch)  # Rear venturi cone
        # Side CLU optics housing + glass lens
        gb.add_box(tx_l + 24.0, ty_l + 11.0, tz_l + 2.0, 24.0, 12.0, 15.0, mat_idx=1, ry=-4.0)
        gb.add_cyl(tx_l + 36.2, ty_l + 11.0, tz_l + 2.8, 4.8, 4.8, 2.5, 12, mat_idx=3, ry=90.0)
        # Shoulder saddle pad + front handgrip
        gb.add_box(tx_l - 4.0, ty_l, tz_l - 9.0, 22.0, 14.0, 5.0, mat_idx=2, ry=-4.0)
        gb.add_cyl(tx_l + 28.0, ty_l, tz_l - 10.0, 2.2, 2.0, 14.0, 8, mat_idx=1)

    elif role == "Sniper":
        # Extended dark-gunmetal fluted sniper barrel + suppressor + scope + shoulder field pack
        gb.add_cyl(tx + 14.0, ty, tz + 0.4, 2.1, 1.9, 32.0, 10, mat_idx=1, ry=88.5)           # Extended barrel
        gb.add_cyl(tx + 40.0, ty, tz + 1.0, 3.2, 3.2, 26.0, 12, mat_idx=1, ry=88.5)           # Suppressor
        gb.add_cyl(tx - 6.0, ty - 2.0, tz - 5.0, 1.2, 1.0, 22.0, 6, mat_idx=1, rx=18, ry=78)  # Folded bipod L
        gb.add_cyl(tx - 6.0, ty + 2.0, tz - 5.0, 1.2, 1.0, 22.0, 6, mat_idx=1, rx=-18, ry=78) # Folded bipod R
        # Scope body, mount rings, objective & ocular bells, optic glass
        sc_z = rz + 2.5
        gb.add_cyl(rx + 2.0, ry, sc_z, 2.4, 2.4, 30.0, 12, mat_idx=1, ry=88.5)
        gb.add_cyl(rx + 18.0, ry, sc_z + 0.4, 3.8, 3.2, 8.0, 12, mat_idx=1, ry=88.5)          # Front bell
        gb.add_cyl(rx - 14.0, ry, sc_z - 0.4, 3.2, 2.6, 6.0, 12, mat_idx=1, ry=88.5)          # Rear ocular
        gb.add_cyl(rx + 22.0, ry, sc_z + 0.5, 3.3, 3.3, 1.2, 12, mat_idx=3, ry=88.5)          # Lens glass
        gb.add_box(rx - 5.0, ry, sc_z - 2.5, 3.0, 3.5, 4.5, mat_idx=1)
        gb.add_box(rx + 9.0, ry, sc_z - 2.2, 3.0, 3.5, 4.5, mat_idx=1)
        # Subtle sniper shoulder field pack
        gb.add_box(bx - 7.0, by, bz - 4.0, 14.0, 24.0, 26.0, mat_idx=2, ry=-12.0)
        gb.add_cyl(bx - 4.0, by, bz + 12.0, 5.5, 5.5, 26.0, 10, mat_idx=0, rx=90.0)          # Rolled tarp

    elif role == "Engineer":
        # Heavy detailed UV-mapped field engineer repair/radio backpack
        px, py, pz = bx - 10.0, by, bz - 2.0
        gb.add_box(px, py, pz, 20.0, 32.0, 42.0, mat_idx=2, ry=-5.0)                         # Main rucksack
        gb.add_box(px - 1.5, py, pz + 19.0, 21.0, 33.0, 8.0, mat_idx=0, ry=-5.0)              # Top flap
        gb.add_box(px - 11.0, py - 8.0, pz - 4.0, 7.0, 12.0, 18.0, mat_idx=0)                 # Tool pouch L
        gb.add_box(px - 11.0, py + 8.0, pz - 4.0, 7.0, 12.0, 18.0, mat_idx=0)                 # Tool pouch R
        # Twin vertical pressurized repair cylinders + brass valves
        gb.add_cyl(px - 11.5, py - 9.0, pz + 6.0, 4.8, 4.8, 32.0, 12, mat_idx=1)
        gb.add_cyl(px - 11.5, py + 9.0, pz + 6.0, 4.8, 4.8, 32.0, 12, mat_idx=1)
        gb.add_cyl(px - 11.5, py - 9.0, pz + 24.0, 2.2, 2.2, 5.0, 8, mat_idx=4)
        gb.add_cyl(px - 11.5, py + 9.0, pz + 24.0, 2.2, 2.2, 5.0, 8, mat_idx=4)
        # Rolled tarp + short tactical comms stub
        gb.add_cyl(px - 1.0, py, pz + 27.0, 6.0, 6.0, 34.0, 10, mat_idx=0, rx=90.0)
        gb.add_cyl(px - 4.0, py + 13.0, pz + 32.0, 1.4, 0.8, 28.0, 6, mat_idx=1)

    elif role == "Commander":
        # Tactical PRC field radio pack + tall slender whip antenna rising cleanly above shoulder
        px, py, pz = bx - 8.5, by, bz + 2.0
        gb.add_box(px, py, pz, 16.0, 27.0, 34.0, mat_idx=0, ry=-4.0)                          # Radio field pack
        gb.add_box(px - 9.0, py, pz + 2.0, 6.0, 21.0, 22.0, mat_idx=1)                        # Transceiver chassis
        gb.add_box(px - 9.5, py - 6.0, pz + 14.0, 4.5, 7.0, 4.0, mat_idx=4)                   # Gold/brass dial bezel
        # Tall slender whip antenna on left side (+Y) with helical spring base
        ax, ay = px - 7.0, py + 10.0
        gb.add_cyl(ax, ay, pz + 21.0, 2.6, 2.2, 9.0, 10, mat_idx=4)                           # Base spring coil
        gb.add_cyl(ax, ay, pz + 66.0, 1.4, 0.55, 84.0, 8, mat_idx=1)                          # Tall whip antenna
        gb.add_cyl(ax, ay, pz + 109.0, 1.1, 1.1, 2.5, 8, mat_idx=4)                           # Safety tip bead

    gb.append_to_soldier(bpy, soldier, gear_mats)
    return soldier


def _rot_y(pts: np.ndarray, pivot: np.ndarray, deg: float) -> np.ndarray:
    rad = math.radians(deg)
    c, s = math.cos(rad), math.sin(rad)
    rel = pts - pivot
    out = rel.copy()
    out[:, 0] = rel[:, 0] * c + rel[:, 2] * s
    out[:, 2] = -rel[:, 0] * s + rel[:, 2] * c
    return out + pivot


def _rot_z(pts: np.ndarray, pivot: np.ndarray, deg: float) -> np.ndarray:
    rad = math.radians(deg)
    c, s = math.cos(rad), math.sin(rad)
    rel = pts - pivot
    out = rel.copy()
    out[:, 0] = rel[:, 0] * c - rel[:, 1] * s
    out[:, 1] = rel[:, 0] * s + rel[:, 1] * c
    return out + pivot


def _decimate_soldier_for_vat(bpy, obj, target_verts: int = VAT_TARGET_VERTS) -> None:
    """Decimate soldier mesh if > VAT_MAX_VERTS (targeting ~1200-1600 verts) while preserving UV0 & materials."""
    cur_verts = len(obj.data.vertices)
    if cur_verts <= 1600:
        return
    # Note: Collapse ratio operates on faces/edges; on UV-seamed glTF meshes 0.27 maps ~3618 verts -> ~1470 verts
    ratio = max(0.20, min(0.95, 0.27 if cur_verts > 3000 else float(target_verts) / float(cur_verts)))
    for attempt in range(3):
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        mod = obj.modifiers.new("VATDecimate", "DECIMATE")
        mod.decimate_type = "COLLAPSE"
        mod.ratio = ratio
        bpy.ops.object.modifier_apply(modifier="VATDecimate")
        new_verts = len(obj.data.vertices)
        if new_verts <= 1650:
            break
        ratio = max(0.35, min(0.90, float(target_verts) / float(new_verts)))


def bake_real_human_vat(bpy, bmesh, Matrix, soldier_dir: Path, out_dir: Path) -> Dict[str, object]:
    """Build SM_WW3_MassSoldier_VAT.glb (textured real human) + T_WW3_Soldier_VAT_Pos.png."""
    obj = _import_normalized_soldier(
        bpy, Matrix, soldier_dir / "sol_m_idle.glb", 180.0, "SM_WW3_MassSoldier_VAT"
    )
    _decimate_soldier_for_vat(bpy, obj, target_verts=VAT_TARGET_VERTS)

    mesh = obj.data
    num_verts = len(mesh.vertices)
    if num_verts > VAT_MAX_VERTS:
        raise RuntimeError(f"VAT vertex count {num_verts} exceeds limit {VAT_MAX_VERTS}")

    # Ensure UV0 exists and add UV1 'UVMap_VAT' pointing to exact texel center (vIdx + 0.5) / num_verts
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.verts.ensure_lookup_table()
    if len(bm.loops.layers.uv) == 0:
        bm.loops.layers.uv.new("UVMap")
    uv1 = bm.loops.layers.uv.get("UVMap_VAT") or bm.loops.layers.uv.new("UVMap_VAT")

    for f in bm.faces:
        for loop in f.loops:
            vi = loop.vert.index
            loop[uv1].uv = ((vi + 0.5) / float(num_verts), 0.0)

    bm.to_mesh(mesh)
    bm.free()
    mesh.update()

    # Gather coordinates in cm and classify anatomically from real human mesh geometry
    coords_cm = np.array([(v.co.x * 100.0, v.co.y * 100.0, v.co.z * 100.0) for v in mesh.vertices], dtype=np.float64)
    weapon_set = {vi for p in mesh.polygons if p.material_index != 0 for vi in p.vertices}
    is_weapon = np.array([i in weapon_set for i in range(num_verts)], dtype=bool)

    zs = coords_cm[:, 2]
    ys = coords_cm[:, 1]
    xs = coords_cm[:, 0]

    # Leg mid-plane Y computed directly from lower legs (z < 55 cm)
    lower_leg_mask = (~is_weapon) & (zs < 55.0)
    leg_mid_y = float(np.median(ys[lower_leg_mask])) if np.any(lower_leg_mask) else 0.0

    # Smooth hip & waist anatomical weights (prevents tearing across pelvis/waist)
    w_leg = np.clip((90.0 - zs) / 16.0, 0.0, 1.0) * (~is_weapon).astype(np.float64)
    is_left_leg = (ys > leg_mid_y) & (zs < 90.0) & (~is_weapon)
    is_right_leg = (~is_left_leg) & (zs < 90.0) & (~is_weapon)

    w_upper = np.clip((zs - 86.0) / 18.0, 0.0, 1.0)
    w_head = np.clip((zs - 146.0) / 12.0, 0.0, 1.0) * (~is_weapon).astype(np.float64)
    w_weapon_arms = np.where(is_weapon | ((zs > 96.0) & (xs > 10.0)), 1.0, 0.0)

    hip_l = np.array([0.0, leg_mid_y + 11.0, 88.0])
    hip_r = np.array([0.0, leg_mid_y - 11.0, 88.0])
    waist = np.array([0.0, 0.0, 92.0])
    neck = np.array([0.0, 0.0, 152.0])
    chest = np.array([18.0, -3.0, 124.0])
    ankle = np.array([0.0, 0.0, 6.0])

    disp = np.zeros((NUM_FRAMES, num_verts, 3), dtype=np.float64)

    for row in range(NUM_FRAMES):
        state = row // 8
        f = row % 8
        t = f / 8.0
        ang = 2.0 * math.pi * t
        posed = coords_cm.copy()

        if state == 0:
            # State 0: Idle breathing, subtle weight shift, head scan, gentle rifle aim sway
            breath = 1.3 * math.sin(ang)
            sway_y = 1.4 * math.sin(ang * 0.5)
            posed[:, 2] += breath * w_upper
            posed[:, 1] += sway_y * w_upper

            head_rot = _rot_z(posed, neck, 4.5 * math.sin(ang))
            posed = posed * (1.0 - w_head[:, None]) + head_rot * w_head[:, None]

            aim_rot = _rot_y(posed, chest, 1.8 * math.cos(ang))
            posed = posed * (1.0 - w_weapon_arms[:, None]) + aim_rot * w_weapon_arms[:, None]

        elif state == 1:
            # State 1: Sprint alternating stride + knee lift + forward combat lean + torso twist
            stride_deg = 25.0 * math.sin(ang)
            lift_l = max(0.0, math.cos(ang)) * 9.5
            lift_r = max(0.0, -math.cos(ang)) * 9.5
            bounce_z = -2.5 + 3.5 * abs(math.sin(ang))

            # Rotate legs around hips smoothly using w_leg so pelvis never tears
            leg_l_rot = _rot_y(posed, hip_l, -stride_deg)
            leg_l_rot[:, 2] += lift_l * np.clip((90.0 - zs) / 45.0, 0.0, 1.0)
            leg_r_rot = _rot_y(posed, hip_r, stride_deg)
            leg_r_rot[:, 2] += lift_r * np.clip((90.0 - zs) / 45.0, 0.0, 1.0)

            posed[is_left_leg] = (
                posed[is_left_leg] * (1.0 - w_leg[is_left_leg, None])
                + leg_l_rot[is_left_leg] * w_leg[is_left_leg, None]
            )
            posed[is_right_leg] = (
                posed[is_right_leg] * (1.0 - w_leg[is_right_leg, None])
                + leg_r_rot[is_right_leg] * w_leg[is_right_leg, None]
            )

            # Upper body forward combat lean, torso counter-twist, and stride bounce
            leaned = _rot_y(posed, waist, 13.0)
            twisted = _rot_z(leaned, waist, -4.5 * math.sin(ang))
            twisted[:, 2] += bounce_z
            posed = posed * (1.0 - w_upper[:, None]) + twisted * w_upper[:, None]

            bob_rot = _rot_y(posed, chest + np.array([0.0, 0.0, bounce_z]), 3.5 * math.sin(ang * 2.0))
            posed = posed * (1.0 - w_weapon_arms[:, None]) + bob_rot * w_weapon_arms[:, None]

        elif state == 2:
            # State 2: CrouchFire lowered stance + rhythmic rifle recoil kick
            kick = max(0.0, math.sin(4.0 * math.pi * t))
            leaned = _rot_y(posed, waist, 8.0)
            leaned[:, 2] -= 34.0
            posed = posed * (1.0 - w_upper[:, None]) + leaned * w_upper[:, None]

            # Squat legs smoothly toward knees (+X knee bend, -Z drop)
            knee_w = np.clip((zs - 38.0) / 48.0, 0.0, 1.0) * w_leg
            posed[:, 2] -= 32.0 * knee_w
            posed[:, 0] += 13.0 * (1.0 - np.abs(knee_w - 0.5) * 2.0) * w_leg

            # Recoil impulse on weapon & forward arms
            recoil_rot = _rot_y(posed, chest + np.array([0.0, 0.0, -34.0]), -4.5 * kick)
            recoil_rot[:, 0] -= 4.8 * kick
            recoil_rot[:, 2] += 1.8 * kick
            posed = posed * (1.0 - w_weapon_arms[:, None]) + recoil_rot * w_weapon_arms[:, None]

        else:
            # State 3: Death progressive forward collapse bounded inside +-80 cm
            p = f / 7.0
            p = p * p * (3.0 - 2.0 * p)
            collapsed = _rot_y(posed, waist, 54.0 * p)
            collapsed[:, 2] -= 44.0 * p
            collapsed[:, 0] += 15.0 * p
            posed = posed * (1.0 - w_upper[:, None]) + collapsed * w_upper[:, None]

            leg_col = _rot_y(posed, ankle, 36.0 * p)
            leg_col[:, 2] = np.maximum(1.5, leg_col[:, 2] - 18.0 * p)
            posed = posed * (1.0 - w_leg[:, None]) + leg_col * w_leg[:, None]
            posed[:, 2] = np.maximum(1.5, posed[:, 2])

        disp[row] = np.clip(posed - coords_cm, -MAX_DISP_CM, MAX_DISP_CM)

    glb_path = out_dir / "SM_WW3_MassSoldier_VAT.glb"
    glb_bytes = export_glb_ue5_safe(bpy, obj, glb_path)

    packed = np.clip((disp / MAX_DISP_CM) * 0.5 + 0.5, 0.0, 1.0)
    rgb_u8 = np.rint(packed * 255.0).astype(np.uint8)
    png_path = out_dir / "T_WW3_Soldier_VAT_Pos.png"
    write_linear_rgb_png(png_path, num_verts, NUM_FRAMES, rgb_u8)

    meta = {
        "status": "OK",
        "source_mesh": str(soldier_dir / "sol_m_idle.glb"),
        "num_verts": int(num_verts),
        "num_frames": NUM_FRAMES,
        "states": {"0": "Idle", "1": "Sprint", "2": "CrouchFire", "3": "Death"},
        "frames_per_state": 8,
        "max_disp_cm": MAX_DISP_CM,
        "glb_path": str(glb_path),
        "glb_bytes": int(glb_bytes),
        "vat_png_path": str(png_path),
        "vat_png_bytes": int(png_path.stat().st_size),
        "uv_channels": [uv.name for uv in mesh.uv_layers],
        "materials": [m.name for m in mesh.materials if m],
    }
    meta_path = out_dir / "w5_vat_meta.json"
    meta_path.write_text(json.dumps(meta, indent=2), encoding="utf-8")
    return meta


def build_all_realistic_infantry_and_vat(out_dir: Path, soldier_dir: Path) -> Dict[str, object]:
    t0 = time.perf_counter()
    bpy, bmesh, Euler, Matrix, _ = _require_bpy()
    out_dir.mkdir(parents=True, exist_ok=True)

    role_reports: List[Dict[str, object]] = []
    for role in ("Rifleman", "ATGM", "Sniper", "Engineer", "Commander"):
        _clear_scene(bpy)
        obj = build_realistic_infantry_role(bpy, bmesh, Euler, Matrix, soldier_dir, role)
        out_path = out_dir / f"SM_WW3_Inf_{role}.glb"
        size_bytes = export_glb_ue5_safe(bpy, obj, out_path)
        role_reports.append({
            "role": role,
            "path": str(out_path),
            "bytes": int(size_bytes),
            "verts": len(obj.data.vertices),
            "uvs": [u.name for u in obj.data.uv_layers],
            "materials": [m.name for m in obj.data.materials if m],
        })

    _clear_scene(bpy)
    vat_meta = bake_real_human_vat(bpy, bmesh, Matrix, soldier_dir, out_dir)

    elapsed = round(time.perf_counter() - t0, 2)
    summary = {
        "status": "OK",
        "elapsed_sec": elapsed,
        "roles": role_reports,
        "vat": vat_meta,
    }
    print(
        f"[RealisticInfantryVAT] Built 5 human roles + VAT ({vat_meta['num_verts']} verts, "
        f"{vat_meta['vat_png_bytes']}B PNG) in {elapsed}s -> {out_dir}"
    )
    return summary


def main() -> int:
    args = parse_args()
    build_all_realistic_infantry_and_vat(
        Path(args.out_dir).resolve(),
        Path(args.soldier_dir).resolve(),
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
