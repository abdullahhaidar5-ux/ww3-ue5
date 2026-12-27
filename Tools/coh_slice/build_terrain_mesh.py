"""Build high-resolution Nanite terrain mesh + oasis pond mesh + dirt road spline ribbon
from T_DesertStorm_Heightmap.png using Blender 5.3 headless.

Run with:
  "C:/Program Files/Blender Foundation/Blender 5.3/blender.exe" --background --python "C:/WW3_Build/Tools/coh_slice/build_terrain_mesh.py"

Coordinate mapping note (Blender -> UE5 FBX with axis_forward='Y', axis_up='Z' or default):
  In Blender we author directly in UE-like meter coordinates scaled x100 to cm?
  No: FBX exporter with global_scale=1.0 and apply_scale_options='FBX_SCALE_ALL' in meters
  is converted by UE5 FBX importer (1 BU=1m -> 100cm) when convert_scene_unit=True.
  To be 100% deterministic and zero-surprise:
    - Author vertices in meters: X = East, Y = -North_image_Y (flip Y for Blender/UE FBX Y-flip? Let's verify!).
    Actually: Blender's right-handed Z-up -> UE5 left-handed Z-up FBX import maps:
      UE_X = Blender_X
      UE_Y = -Blender_Y
      UE_Z = Blender_Z
    So if we put our layout coordinates (x_m, y_m, z_m) into Blender as (x_m, -y_m, z_m),
    UE5 imports them as exact (x_m * 100, y_m * 100, z_m * 100) cm!
    We will also assert/verify heights with a Python line trace in UE5 after import.
"""
from __future__ import annotations

import json
import math
import os
import struct
import zlib
import bpy
import numpy as np

GEN_DIR = r"C:\WW3_Build\Tools\coh_slice\generated"
MESH_OUT = os.path.join(GEN_DIR, "meshes")
LAYOUT_PATH = os.path.join(GEN_DIR, "layout.json")
HM_PATH = os.path.join(GEN_DIR, "T_DesertStorm_Heightmap.png")

# Subsample stride from 1009x1009 heightmap:
# stride=2 -> 505x505 (2.0 m/quad, 508,032 tris) — crisp dunes/wadi, fast FBX export & Nanite import
STRIDE = 2


def read_png_gray16(path: str) -> np.ndarray:
    """Minimal stdlib reader for our 16-bit grayscale non-interlaced filter-0 PNG."""
    with open(path, "rb") as f:
        sig = f.read(8)
        assert sig == b"\x89PNG\r\n\x1a\n"
        idat = bytearray()
        w = h = bd = ct = 0
        while True:
            hdr = f.read(8)
            if not hdr:
                break
            length, tag = struct.unpack(">I4s", hdr)
            data = f.read(length)
            f.read(4)  # crc
            if tag == b"IHDR":
                w, h, bd, ct, comp, flt, intl = struct.unpack(">IIBBBBB", data)
                assert bd == 16 and ct == 0 and intl == 0
            elif tag == b"IDAT":
                idat.extend(data)
            elif tag == b"IEND":
                break
    raw = zlib.decompress(bytes(idat))
    arr = np.frombuffer(raw, dtype=np.uint8).reshape(h, w * 2 + 1)
    assert np.all(arr[:, 0] == 0), "Expected filter type 0"
    u16 = arr[:, 1:].copy().view(">u2").astype(np.uint16).reshape(h, w)
    return u16


def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def build_terrain_mesh(h_m: np.ndarray, half_ext_m: float, stride: int = 2) -> bpy.types.Object:
    hs = h_m[::stride, ::stride]
    rows, cols = hs.shape
    print(f"Building terrain mesh: {cols}x{rows} verts ({(rows-1)*(cols-1)*2} tris)")

    xs = np.linspace(-half_ext_m, half_ext_m, cols, dtype=np.float32)
    ys = np.linspace(-half_ext_m, half_ext_m, rows, dtype=np.float32)
    X, Y = np.meshgrid(xs, ys)

    # Blender Y = -UE_Y so UE5 FBX importer restores exact (X, Y, Z)
    verts = np.stack([X, -Y, hs.astype(np.float32)], axis=-1).reshape(-1, 3)

    # Quad indices (CCW winding facing +Z in Blender after Y flip! Check carefully:)
    # With X increasing right, -Y DECREASING down:
    #   (r, c) = (x0, -y0), (r, c+1) = (x1, -y0), (r+1, c+1) = (x1, -y1), (r+1, c) = (x0, -y1)
    # Vector e1 = (dx, 0), e2 = (0, -dy) -> e1 x e2 = (0,0,-dx*dy) DOWN!
    # So CCW +Z normal order is: (r,c), (r+1,c), (r+1,c+1), (r,c+1)
    r_idx = np.arange(rows - 1, dtype=np.int32)[:, None]
    c_idx = np.arange(cols - 1, dtype=np.int32)[None, :]
    v00 = (r_idx * cols + c_idx).ravel()
    v01 = v00 + 1
    v10 = v00 + cols
    v11 = v10 + 1

    # Triangles: (v00, v10, v11) and (v00, v11, v01)
    tris1 = np.stack([v00, v10, v11], axis=-1)
    tris2 = np.stack([v00, v11, v01], axis=-1)
    tris = np.concatenate([tris1, tris2], axis=0)
    n_tris = tris.shape[0]

    mesh = bpy.data.meshes.new("SM_DesertStorm_Terrain")
    mesh.vertices.add(verts.shape[0])
    mesh.vertices.foreach_set("co", verts.ravel())

    mesh.loops.add(n_tris * 3)
    mesh.loops.foreach_set("vertex_index", tris.ravel())

    mesh.polygons.add(n_tris)
    mesh.polygons.foreach_set("loop_start", np.arange(n_tris, dtype=np.int32) * 3)
    mesh.polygons.foreach_set("loop_total", np.full(n_tris, 3, dtype=np.int32))
    mesh.polygons.foreach_set("use_smooth", np.ones(n_tris, dtype=bool))

    # UV0 in [0..1] matching T_DesertStorm_Mask.png exactly
    # Note: in UE5/image coords, V=0 is TOP (row 0 = -504m). Blender UV V=0 is BOTTOM,
    # and Blender FBX flips V on export to match image-top=(0,0) in UE5? Let's set V = 1 - r/(rows-1)
    # (standard Blender image convention: image row 0 is UV V=1.0 -> UE5 reads image row 0 at V=0.0!).
    u = np.linspace(0.0, 1.0, cols, dtype=np.float32)
    v = 1.0 - np.linspace(0.0, 1.0, rows, dtype=np.float32)
    U, V = np.meshgrid(u, v)
    vert_uv = np.stack([U, V], axis=-1).reshape(-1, 2)
    loop_uv = vert_uv[tris.ravel()]

    uv_layer = mesh.uv_layers.new(name="UVMap")
    uv_layer.data.foreach_set("uv", loop_uv.ravel())

    mesh.update(calc_edges=True)

    obj = bpy.data.objects.new("SM_DesertStorm_Terrain", mesh)
    bpy.context.collection.objects.link(obj)
    mat = bpy.data.materials.new("MI_DesertGround")
    obj.data.materials.append(mat)
    return obj


def build_oasis_pond(oasis: dict) -> bpy.types.Object:
    cx, cy = oasis["cx"], oasis["cy"]
    rx, ry = oasis["rx"] * 0.92, oasis["ry"] * 0.92
    z = oasis["water_z"]
    segs = 64
    verts = [(cx, -cy, z)]
    uvs = [(0.5, 0.5)]
    for i in range(segs):
        a = 2.0 * math.pi * i / segs
        vx = cx + math.cos(a) * rx
        vy = cy + math.sin(a) * ry
        verts.append((vx, -vy, z))
        uvs.append((0.5 + 0.5 * math.cos(a), 0.5 + 0.5 * math.sin(a)))

    # +Z normal CCW in Blender (X right, -Y down -> reverse theta!)
    faces = []
    for i in range(segs):
        i0 = 1 + i
        i1 = 1 + ((i + 1) % segs)
        faces.append((0, i1, i0))

    mesh = bpy.data.meshes.new("SM_OasisPond")
    mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            uv_layer.data[li].uv = uvs[vi]
    mesh.update()
    obj = bpy.data.objects.new("SM_OasisPond", mesh)
    bpy.context.collection.objects.link(obj)
    mat = bpy.data.materials.new("M_OasisWater")
    obj.data.materials.append(mat)
    return obj


def build_road_ribbon(name: str, ctrl_pts: list[list[float]], width_m: float, h_m: np.ndarray, half_ext_m: float, z_lift: float = 0.04) -> bpy.types.Object:
    """Build a terrain-conforming quad ribbon strip along Catmull-Rom road spline."""
    pts = np.array([[p[0], p[1]] for p in ctrl_pts], dtype=np.float64)
    ext = np.vstack([pts[0] + (pts[0] - pts[1]), pts, pts[-1] + (pts[-1] - pts[-2])])
    samples = []
    per_seg = 24
    for i in range(1, len(ext) - 2):
        p0, p1, p2, p3 = ext[i - 1], ext[i], ext[i + 1], ext[i + 2]
        for s in range(per_seg):
            t = s / float(per_seg)
            t2, t3 = t * t, t * t * t
            p = 0.5 * (2 * p1 + (-p0 + p2) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2 + (-p0 + 3 * p1 - 3 * p2 + p3) * t3)
            samples.append(p)
    samples.append(pts[-1])
    samples = np.array(samples, dtype=np.float64)

    res = h_m.shape[0]
    def sample_h(x: float, y: float) -> float:
        fx = np.clip((x + half_ext_m) / (2.0 * half_ext_m) * (res - 1), 0.0, res - 1.001)
        fy = np.clip((y + half_ext_m) / (2.0 * half_ext_m) * (res - 1), 0.0, res - 1.001)
        ix, iy = int(fx), int(fy)
        tx, ty = fx - ix, fy - iy
        v0 = h_m[iy, ix] * (1 - tx) + h_m[iy, ix + 1] * tx
        v1 = h_m[iy + 1, ix] * (1 - tx) + h_m[iy + 1, ix + 1] * tx
        return float(v0 * (1 - ty) + v1 * ty)

    n_cols = 5  # across width so ribbon drapes cleanly over cross-slopes
    half_w = width_m * 0.5
    verts = []
    uvs = []
    arc = 0.0
    for i in range(len(samples)):
        if i > 0:
            arc += float(np.linalg.norm(samples[i] - samples[i - 1]))
        p = samples[i]
        p_prev = samples[max(0, i - 1)]
        p_next = samples[min(len(samples) - 1, i + 1)]
        tang = p_next - p_prev
        tl = max(np.linalg.norm(tang), 1e-6)
        tang /= tl
        perp = np.array([-tang[1], tang[0]])
        for c in range(n_cols):
            u = c / float(n_cols - 1)
            off = (u - 0.5) * width_m
            wx = float(p[0] + perp[0] * off)
            wy = float(p[1] + perp[1] * off)
            wz = sample_h(wx, wy) + z_lift
            verts.append((wx, -wy, wz))
            uvs.append((u, arc / (width_m * 1.15)))

    faces = []
    for i in range(len(samples) - 1):
        for c in range(n_cols - 1):
            v00 = i * n_cols + c
            v01 = v00 + 1
            v10 = v00 + n_cols
            v11 = v10 + 1
            faces.append((v00, v10, v11, v01))

    # Ensure normals point +Z
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    # Check average normal Z; flip if inverted
    if sum(p.normal.z for p in mesh.polygons) < 0:
        faces = [(f[0], f[3], f[2], f[1]) for f in faces]
        bpy.data.meshes.remove(mesh)
        mesh = bpy.data.meshes.new(name)
        mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            uv_layer.data[li].uv = uvs[vi]
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    mat = bpy.data.materials.new("M_DirtRoadRibbon")
    obj.data.materials.append(mat)
    return obj


def build_placeholder_palm(name: str = "SM_DesertPalm_Fallback") -> bpy.types.Object:
    """Clean simple curved date palm mesh (trunk + drooping fronds) as fallback if CC0 has no palm."""
    verts = []
    faces = []
    # Trunk segments (8.5m tall, slight organic curve)
    rings = 14
    sides = 8
    height = 8.8
    for r in range(rings + 1):
        t = r / float(rings)
        z = t * height
        cx = math.sin(t * 2.1) * 0.55
        cy = math.cos(t * 1.4) * 0.22 - 0.22
        rad = (0.34 * (1.0 - 0.52 * t)) * (1.0 + 0.08 * math.sin(r * 2.6))
        for s in range(sides):
            a = 2.0 * math.pi * s / sides
            verts.append((cx + math.cos(a) * rad, cy + math.sin(a) * rad, z))
    for r in range(rings):
        for s in range(sides):
            s1 = (s + 1) % sides
            a = r * sides + s
            b = r * sides + s1
            c = (r + 1) * sides + s1
            d = (r + 1) * sides + s
            faces.append((a, b, c, d))
    trunk_face_count = len(faces)

    # Crown center
    top_x = math.sin(2.1) * 0.55
    top_y = math.cos(1.4) * 0.22 - 0.22
    top_z = height

    # 13 curved palm fronds in 2 tiers
    for tier, (n_fronds, pitch0, droop, length, width) in enumerate([
        (7, 0.42, 0.95, 3.6, 0.58),
        (6, 0.85, 0.72, 2.9, 0.48),
    ]):
        for f in range(n_fronds):
            yaw = 2.0 * math.pi * (f / float(n_fronds)) + tier * 0.48
            dx, dy = math.cos(yaw), math.sin(yaw)
            px, py = -dy, dx
            segs = 6
            base_vi = len(verts)
            for s in range(segs + 1):
                u = s / float(segs)
                r_out = u * length
                zf = math.sin(pitch0) * r_out - droop * (u * u) * length * 0.62
                rf = math.cos(pitch0) * r_out
                w = width * math.sin(max(u, 0.05) * math.pi) * (1.0 - 0.15 * u)
                w = max(w, 0.04)
                mx = top_x + dx * rf
                my = top_y + dy * rf
                mz = top_z + zf
                verts.append((mx + px * w, my + py * w, mz - 0.08 * w))
                verts.append((mx, my, mz + 0.06 * w))
                verts.append((mx - px * w, my - py * w, mz - 0.08 * w))
            for s in range(segs):
                i0 = base_vi + s * 3
                i1 = i0 + 3
                faces.append((i0, i0 + 1, i1 + 1, i1))
                faces.append((i0 + 1, i0 + 2, i1 + 2, i1 + 1))

    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    mat_trunk = bpy.data.materials.new("M_PalmTrunk")
    mat_frond = bpy.data.materials.new("M_PalmFrond")
    mesh.materials.append(mat_trunk)
    mesh.materials.append(mat_frond)
    for i, poly in enumerate(mesh.polygons):
        poly.material_index = 0 if i < trunk_face_count else 1
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    return obj


def export_obj(obj: bpy.types.Object, out_path: str) -> None:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    bpy.ops.export_scene.fbx(
        filepath=out_path,
        use_selection=True,
        apply_unit_scale=True,
        global_scale=1.0,
        axis_forward="-Y",
        axis_up="Z",
        mesh_smooth_type="FACE",
        use_mesh_modifiers=True,
        bake_anim=False,
        path_mode="AUTO",
    )
    print(f"Exported {out_path} ({os.path.getsize(out_path) / (1024*1024):.2f} MB)")


def main() -> None:
    os.makedirs(MESH_OUT, exist_ok=True)
    with open(LAYOUT_PATH, "r", encoding="utf-8") as f:
        layout = json.load(f)
    ls = layout["landscape"]
    half_ext_m = float(ls["half_extent_m"])
    z_scale = float(ls["z_scale"])

    h16 = read_png_gray16(HM_PATH)
    h_m = (h16.astype(np.float64) - 32768.0) * (z_scale / 12800.0)
    print(f"Read heightmap {h16.shape}: z_m [{h_m.min():.2f}, {h_m.max():.2f}]")

    clear_scene()
    terrain = build_terrain_mesh(h_m, half_ext_m, stride=STRIDE)
    export_obj(terrain, os.path.join(MESH_OUT, "SM_DesertStorm_Terrain.fbx"))

    clear_scene()
    pond = build_oasis_pond(layout["oasis"])
    export_obj(pond, os.path.join(MESH_OUT, "SM_OasisPond.fbx"))

    clear_scene()
    road = build_road_ribbon("SM_DesertRoad_Main", layout["main_road_pts"], width_m=10.5, h_m=h_m, half_ext_m=half_ext_m, z_lift=0.04)
    export_obj(road, os.path.join(MESH_OUT, "SM_DesertRoad_Main.fbx"))

    clear_scene()
    road_oasis = build_road_ribbon("SM_DesertRoad_Oasis", layout["oasis_road_pts"], width_m=7.5, h_m=h_m, half_ext_m=half_ext_m, z_lift=0.04)
    export_obj(road_oasis, os.path.join(MESH_OUT, "SM_DesertRoad_Oasis.fbx"))

    clear_scene()
    palm = build_placeholder_palm()
    export_obj(palm, os.path.join(MESH_OUT, "SM_DesertPalm_Fallback.fbx"))


if __name__ == "__main__":
    main()
