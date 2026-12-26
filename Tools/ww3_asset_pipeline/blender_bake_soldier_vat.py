#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Headless Blender 5.3.1 Mass Infantry GPU VAT Mesh & Position Map Baker
=======================================================================================
Builds a 350-600 vertex tactical rifleman mesh (`SM_WW3_MassSoldier_VAT.glb`, 180 cm tall,
Z=0 feet, UV1 `UVMap_VAT` mapped to exact texel centers `(i + 0.5) / num_verts, 0.0`)
and bakes a lossless linear 8-bit RGB PNG (`T_WW3_Soldier_VAT_Pos.png`, Width=num_verts,
Height=32) across 4 combat states x 8 frames using pure-Python `zlib` (zero sRGB gamma).

States:
  Rows  0..7 : State 0 = Idle (breathing chest rise, subtle weight shift, weapon sway)
  Rows  8..15: State 1 = Sprint (alternating +-26 cm stride, knee lift, counter-arm swing, lean)
  Rows 16..23: State 2 = CrouchFire (-32 cm combat crouch + rhythmic rifle recoil kick)
  Rows 24..31: State 3 = Death (progressive forward collapse bounded cleanly inside +-80 cm)

Usage:
  blender --background --python Tools/ww3_asset_pipeline/blender_bake_soldier_vat.py -- ^
      --out-dir C:\\WW3_Build\\_Staging\\Converted\\Wave5\\Infantry
"""

from __future__ import annotations

import argparse
import json
import math
import struct
import sys
import zlib
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np


DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Wave5\Infantry")
NUM_FRAMES = 32
MAX_DISP_CM = 80.0
VERTEX_GROUPS = ("leg_l", "leg_r", "arm_l", "arm_r", "torso", "head", "weapon")


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    if argv is None:
        raw = sys.argv
        argv = raw[raw.index("--") + 1 :] if "--" in raw else raw[1:]
    parser = argparse.ArgumentParser(description="Bake SM_WW3_MassSoldier_VAT.glb and T_WW3_Soldier_VAT_Pos.png.")
    parser.add_argument("--out-dir", default=str(DEFAULT_OUT_DIR), help="Output directory for VAT mesh, PNG, and meta JSON.")
    return parser.parse_args(argv)


def _require_bpy():
    import bpy
    import bmesh
    from mathutils import Euler, Matrix, Vector
    return bpy, bmesh, Euler, Matrix, Vector


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def write_linear_rgb_png(path: Path, width: int, height: int, rgb_u8: np.ndarray) -> None:
    """Write an uncompressed-gamma lossless RGB8 PNG directly from uint8 (H, W, 3) array."""
    assert rgb_u8.shape == (height, width, 3) and rgb_u8.dtype == np.uint8
    stride = width * 3
    raw = bytearray(height * (1 + stride))
    for y in range(height):
        off = y * (1 + stride)
        raw[off] = 0  # Filter type None
        raw[off + 1 : off + 1 + stride] = rgb_u8[y].tobytes()

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    idat = zlib.compress(bytes(raw), level=6)
    png_bytes = b"\x89PNG\r\n\x1a\n" + _png_chunk(b"IHDR", ihdr) + _png_chunk(b"IDAT", idat) + _png_chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png_bytes)


def _add_part_box(bm, bmesh, Matrix, Euler, cx, cy, cz, sx, sy, sz, mat_idx, part_verts, group_name, rx=0.0, ry=0.0, rz=0.0):
    res = bmesh.ops.create_cube(bm, size=1.0)
    verts = res["verts"]
    rot = Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
    xform = Matrix.Translation((cx, cy, cz)) @ rot @ Matrix.Diagonal((sx, sy, sz, 1.0))
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    vset = set(verts)
    for f in bm.faces:
        if all(v in vset for v in f.verts):
            f.material_index = mat_idx
            f.smooth = False
    part_verts[group_name].extend(verts)


def _add_part_cyl(bm, bmesh, Matrix, Euler, cx, cy, cz, r1, r2, depth, segs, mat_idx, part_verts, group_name, rx=0.0, ry=0.0, rz=0.0, smooth=True):
    res = bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=False, segments=segs, radius1=r1, radius2=r2, depth=depth
    )
    verts = res["verts"]
    rot = Euler((math.radians(rx), math.radians(ry), math.radians(rz)), "XYZ").to_matrix().to_4x4()
    xform = Matrix.Translation((cx, cy, cz)) @ rot
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    vset = set(verts)
    for f in bm.faces:
        if all(v in vset for v in f.verts):
            f.material_index = mat_idx
            f.smooth = smooth
    part_verts[group_name].extend(verts)


def _add_part_sphere(bm, bmesh, Matrix, cx, cy, cz, radius, u_segs, v_segs, mat_idx, part_verts, group_name, hemi=False, z_scale=1.0):
    res = bmesh.ops.create_uvsphere(bm, u_segments=u_segs, v_segments=v_segs, radius=radius)
    verts = res["verts"]
    for v in verts:
        if hemi and v.co.z < 0.0:
            v.co.z = 0.0
        else:
            v.co.z *= z_scale
    bmesh.ops.transform(bm, matrix=Matrix.Translation((cx, cy, cz)), verts=verts)
    bmesh.ops.remove_doubles(bm, verts=verts, dist=0.1)
    # Re-collect surviving verts in this component
    surviving = [v for v in verts if v.is_valid]
    vset = set(surviving)
    for f in bm.faces:
        if all(v in vset for v in f.verts):
            f.material_index = mat_idx
            f.smooth = True
    part_verts[group_name].extend(surviving)


def build_soldier_mesh_cm(bpy, bmesh, Euler, Matrix) -> Tuple[object, Dict[str, List[int]], np.ndarray]:
    """Build tactical rifleman (~420-500 verts) in cm, returning (obj, group_indices, coords_cm)."""
    bm = bmesh.new()
    part_verts: Dict[str, List] = {g: [] for g in VERTEX_GROUPS}

    # Legs + Boots + Kneepads (Z: 0..88 cm)
    for side_name, sy in (("leg_l", 12.0), ("leg_r", -12.0)):
        _add_part_box(bm, bmesh, Matrix, Euler, 4.0, sy, 6.5, 22.0, 11.5, 13.0, 0, part_verts, side_name)   # Boot
        _add_part_cyl(bm, bmesh, Matrix, Euler, 0.0, sy, 31.0, 7.5, 8.5, 36.0, 12, 0, part_verts, side_name)  # Calf
        _add_part_box(bm, bmesh, Matrix, Euler, 8.5, sy, 48.0, 6.0, 10.0, 10.0, 0, part_verts, side_name)   # Kneepad
        _add_part_cyl(bm, bmesh, Matrix, Euler, 0.0, sy, 68.5, 8.5, 10.5, 39.0, 12, 0, part_verts, side_name) # Thigh

    # Torso + Plate Carrier + Rucksack + Pouches + Shoulder Pads (Z: 88..146 cm)
    _add_part_cyl(bm, bmesh, Matrix, Euler, 0.0, 0.0, 116.0, 14.0, 17.5, 56.0, 14, 0, part_verts, "torso")    # Core torso
    _add_part_box(bm, bmesh, Matrix, Euler, 2.0, 0.0, 121.0, 24.0, 32.0, 42.0, 0, part_verts, "torso")        # Plate carrier
    _add_part_box(bm, bmesh, Matrix, Euler, 15.0, 0.0, 108.0, 6.0, 24.0, 12.0, 0, part_verts, "torso")        # Mag pouches
    _add_part_box(bm, bmesh, Matrix, Euler, -18.0, 0.0, 122.0, 16.0, 26.0, 36.0, 0, part_verts, "torso")      # Rucksack
    _add_part_box(bm, bmesh, Matrix, Euler, 0.0,  21.0, 139.0, 14.0, 10.0, 12.0, 0, part_verts, "torso")      # Shoulder pad L
    _add_part_box(bm, bmesh, Matrix, Euler, 0.0, -21.0, 139.0, 14.0, 10.0, 12.0, 0, part_verts, "torso")      # Shoulder pad R

    # Head + Combat Helmet + Goggles (Z: 146..180 cm)
    _add_part_sphere(bm, bmesh, Matrix, 0.0, 0.0, 159.0, 10.5, 10, 6, 0, part_verts, "head", hemi=False, z_scale=1.15)
    _add_part_sphere(bm, bmesh, Matrix, -1.0, 0.0, 162.0, 14.5, 12, 6, 0, part_verts, "head", hemi=True, z_scale=1.22)
    _add_part_box(bm, bmesh, Matrix, Euler, 12.0, 0.0, 165.0, 6.0, 18.0, 6.0, 0, part_verts, "head")          # Helmet goggles

    # Arms (Z: ~115..144 cm)
    _add_part_cyl(bm, bmesh, Matrix, Euler, 10.0,  21.0, 130.0, 5.2, 4.6, 28.0, 10, 0, part_verts, "arm_l", ry=55.0)
    _add_part_cyl(bm, bmesh, Matrix, Euler, 26.0,  11.0, 121.0, 4.5, 4.0, 26.0, 10, 0, part_verts, "arm_l", ry=82.0, rz=-24.0)
    _add_part_cyl(bm, bmesh, Matrix, Euler,  9.0, -21.0, 130.0, 5.2, 4.6, 28.0, 10, 0, part_verts, "arm_r", ry=52.0)
    _add_part_cyl(bm, bmesh, Matrix, Euler, 22.0, -14.0, 121.0, 4.5, 4.0, 24.0, 10, 0, part_verts, "arm_r", ry=84.0, rz=20.0)

    # Held Assault Rifle ("weapon")
    _add_part_box(bm, bmesh, Matrix, Euler, 34.0, -4.0, 123.0, 56.0, 6.0, 10.5, 0, part_verts, "weapon")   # Receiver + handguard
    _add_part_cyl(bm, bmesh, Matrix, Euler, 68.0, -4.0, 124.5, 2.2, 1.8, 28.0, 6, 0, part_verts, "weapon", ry=90.0)  # Barrel
    _add_part_box(bm, bmesh, Matrix, Euler, 12.0, -4.0, 121.0, 18.0, 5.0, 11.0, 0, part_verts, "weapon")   # Buttstock
    _add_part_box(bm, bmesh, Matrix, Euler, 38.0, -4.0, 112.0, 7.5, 4.5, 16.0, 0, part_verts, "weapon", ry=14.0)  # Mag
    _add_part_box(bm, bmesh, Matrix, Euler, 32.0, -4.0, 131.5, 14.0, 5.0, 6.0, 0, part_verts, "weapon")    # Optic

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.verts.ensure_lookup_table()

    # Ground Z=0 and center XY around 0
    zs = [v.co.z for v in bm.verts]
    xs = [v.co.x for v in bm.verts]
    ys = [v.co.y for v in bm.verts]
    cx = 0.5 * (min(xs) + max(xs))
    cy = 0.5 * (min(ys) + max(ys))
    min_z = min(zs)
    for v in bm.verts:
        v.co.x -= cx
        v.co.y -= cy
        v.co.z -= min_z

    num_verts = len(bm.verts)
    if not (350 <= num_verts <= 600):
        raise RuntimeError(f"Expected 350..600 vertices for Mass VAT soldier, got {num_verts}")

    coords_cm = np.array([(v.co.x, v.co.y, v.co.z) for v in bm.verts], dtype=np.float64)

    # Map vertex groups by index BEFORE scaling to meters for glTF export
    group_indices: Dict[str, List[int]] = {}
    for gname, vlist in part_verts.items():
        group_indices[gname] = sorted({v.index for v in vlist if v.is_valid})

    # Convert to glTF meters (0.01x -> 180 cm tall in UE5)
    for v in bm.verts:
        v.co *= 0.01

    # UV0: clean standard UVMap; UV1: UVMap_VAT with exact texel center u=(i+0.5)/num_verts, v=0.0
    uv0 = bm.loops.layers.uv.new("UVMap")
    uv1 = bm.loops.layers.uv.new("UVMap_VAT")
    for f in bm.faces:
        n = f.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            vi = loop.vert.index
            co = loop.vert.co
            if az >= ax and az >= ay:
                loop[uv0].uv = (co.x * 0.5 + 0.5, co.y * 0.5 + 0.5)
            elif ax >= ay:
                loop[uv0].uv = (co.y * 0.5 + 0.5, co.z * 0.5)
            else:
                loop[uv0].uv = (co.x * 0.5 + 0.5, co.z * 0.5)
            loop[uv1].uv = ((vi + 0.5) / float(num_verts), 0.0)

    # Material (UE5 will assign M_WW3_Soldier_VAT on import, keep Principled BSDF clean)
    mat = bpy.data.materials.new(name="M_WW3_Soldier_VAT_Base")
    mat.use_nodes = True
    bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
    if bsdf:
        bsdf.inputs["Base Color"].default_value = (0.18, 0.21, 0.15, 1.0)
        bsdf.inputs["Metallic"].default_value = 0.08
        bsdf.inputs["Roughness"].default_value = 0.78

    mesh = bpy.data.meshes.new("SM_WW3_MassSoldier_VAT_Mesh")
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(mat)

    obj = bpy.data.objects.new("SM_WW3_MassSoldier_VAT", mesh)
    bpy.context.collection.objects.link(obj)

    for gname in VERTEX_GROUPS:
        vg = obj.vertex_groups.new(name=gname)
        if group_indices[gname]:
            vg.add(group_indices[gname], 1.0, "REPLACE")

    return obj, group_indices, coords_cm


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


def bake_vat_displacements(coords_cm: np.ndarray, groups: Dict[str, List[int]]) -> np.ndarray:
    """Compute (32, N, 3) displacements in cm across 4 states x 8 frames."""
    n = coords_cm.shape[0]
    disp = np.zeros((NUM_FRAMES, n, 3), dtype=np.float64)

    hip_l = np.array([0.0,  12.0, 88.0])
    hip_r = np.array([0.0, -12.0, 88.0])
    sh_l  = np.array([0.0,  21.0, 140.0])
    sh_r  = np.array([0.0, -21.0, 140.0])
    waist = np.array([0.0,   0.0, 92.0])
    neck  = np.array([0.0,   0.0, 150.0])
    chest = np.array([14.0,  0.0, 125.0])
    ankle = np.array([0.0,   0.0, 8.0])

    upper_groups = ("torso", "head", "arm_l", "arm_r", "weapon")

    for row in range(NUM_FRAMES):
        state = row // 8
        f = row % 8
        t = f / 8.0
        ang = 2.0 * math.pi * t
        posed = coords_cm.copy()

        if state == 0:
            # State 0 = Idle: breathing chest rise + subtle weight shift + weapon sway
            breath = 1.6 * math.sin(ang)
            sway_y = 1.8 * math.sin(ang * 0.5)
            for g in upper_groups:
                idx = groups[g]
                posed[idx, 2] += breath
                posed[idx, 1] += sway_y
            posed[groups["head"]] = _rot_z(posed[groups["head"]], neck, 5.0 * math.sin(ang))
            for g in ("arm_l", "arm_r", "weapon"):
                posed[groups[g]] = _rot_y(posed[groups[g]], chest, 2.2 * math.cos(ang))

        elif state == 1:
            # State 1 = Sprint: +-26 cm stride swing, knee lift, counter-arms, forward combat lean
            stride_deg = 28.0 * math.sin(ang)
            lift_l = max(0.0, math.cos(ang)) * 10.0
            lift_r = max(0.0, -math.cos(ang)) * 10.0
            bounce_z = -3.0 + 4.0 * abs(math.sin(ang))

            posed[groups["leg_l"]] = _rot_y(posed[groups["leg_l"]], hip_l, -stride_deg)
            posed[groups["leg_l"], 2] += lift_l
            posed[groups["leg_r"]] = _rot_y(posed[groups["leg_r"]], hip_r, stride_deg)
            posed[groups["leg_r"], 2] += lift_r

            # Forward lean for upper body + weapon carry bob
            for g in upper_groups:
                idx = groups[g]
                posed[idx] = _rot_y(posed[idx], waist, 14.0)
                posed[idx, 2] += bounce_z
            posed[groups["arm_l"]] = _rot_y(posed[groups["arm_l"]], sh_l, 16.0 * math.sin(ang))
            posed[groups["arm_r"]] = _rot_y(posed[groups["arm_r"]], sh_r, -14.0 * math.sin(ang))
            posed[groups["weapon"]] = _rot_y(posed[groups["weapon"]], chest, 4.0 * math.sin(ang * 2.0))

        elif state == 2:
            # State 2 = CrouchFire: -32 cm lowered combat stance + rhythmic rifle recoil kick
            kick = max(0.0, math.sin(4.0 * math.pi * t))
            for g in upper_groups:
                idx = groups[g]
                posed[idx] = _rot_y(posed[idx], waist, 8.0)
                posed[idx, 2] -= 32.0
            # Squat bend on legs
            for g in ("leg_l", "leg_r"):
                idx = groups[g]
                knee_mask = coords_cm[idx, 2] > 42.0
                thigh_idx = np.array(idx)[knee_mask]
                if thigh_idx.size > 0:
                    w = np.clip((coords_cm[thigh_idx, 2] - 42.0) / 46.0, 0.0, 1.0)
                    posed[thigh_idx, 2] -= 30.0 * w
                    posed[thigh_idx, 0] += 12.0 * (1.0 - np.abs(w - 0.5) * 2.0)

            # Rifle recoil kick
            for g in ("arm_l", "arm_r", "weapon"):
                idx = groups[g]
                posed[idx, 0] -= 5.5 * kick
                posed[idx, 2] += 2.2 * kick
            posed[groups["weapon"]] = _rot_y(posed[groups["weapon"]], chest + np.array([0, 0, -32.0]), -5.0 * kick)

        else:
            # State 3 = Death: progressive forward crumple/collapse bounded inside +-80 cm
            p = f / 7.0
            p = p * p * (3.0 - 2.0 * p)
            # Crumple knees & lower hips (-44 cm Z), while pitching upper body forward
            for g in upper_groups:
                idx = groups[g]
                posed[idx] = _rot_y(posed[idx], waist, 52.0 * p)
                posed[idx, 2] -= 42.0 * p
                posed[idx, 0] += 14.0 * p
            for g in ("leg_l", "leg_r"):
                idx = groups[g]
                posed[idx] = _rot_y(posed[idx], ankle, 36.0 * p)
                posed[idx, 2] = np.maximum(2.0, posed[idx, 2] - 18.0 * p)

        delta = posed - coords_cm
        # Keep every vertex inside [-MAX_DISP_CM, +MAX_DISP_CM]
        disp[row] = np.clip(delta, -MAX_DISP_CM, MAX_DISP_CM)

    return disp


def main() -> int:
    args = parse_args()
    out_dir = Path(args.out_dir).resolve()
    out_dir.mkdir(parents=True, exist_ok=True)

    bpy, bmesh, Euler, Matrix, _ = _require_bpy()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "CENTIMETERS"
    scene.unit_settings.scale_length = 1.0

    obj, groups, coords_cm = build_soldier_mesh_cm(bpy, bmesh, Euler, Matrix)
    num_verts = coords_cm.shape[0]

    glb_path = out_dir / "SM_WW3_MassSoldier_VAT.glb"
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.gltf(
        filepath=str(glb_path),
        export_format="GLB",
        use_selection=True,
        export_apply=True,
        export_yup=True,
        export_materials="EXPORT",
    )

    disp = bake_vat_displacements(coords_cm, groups)
    packed = np.clip((disp / MAX_DISP_CM) * 0.5 + 0.5, 0.0, 1.0)
    rgb_u8 = np.rint(packed * 255.0).astype(np.uint8)

    png_path = out_dir / "T_WW3_Soldier_VAT_Pos.png"
    write_linear_rgb_png(png_path, num_verts, NUM_FRAMES, rgb_u8)

    meta = {
        "status": "OK",
        "num_verts": int(num_verts),
        "num_frames": NUM_FRAMES,
        "states": {"0": "Idle", "1": "Sprint", "2": "CrouchFire", "3": "Death"},
        "frames_per_state": 8,
        "max_disp_cm": MAX_DISP_CM,
        "glb_path": str(glb_path),
        "glb_bytes": glb_path.stat().st_size,
        "vat_png_path": str(png_path),
        "vat_png_bytes": png_path.stat().st_size,
        "uv_channel_vat": "UVMap_VAT (UV1)",
        "vertex_groups": {k: len(v) for k, v in groups.items()},
    }
    meta_path = out_dir / "w5_vat_meta.json"
    meta_path.write_text(json.dumps(meta, indent=2), encoding="utf-8")
    print(f"[W5VATBaker] Baked {num_verts} verts x {NUM_FRAMES} frames -> {glb_path.name}, {png_path.name}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
