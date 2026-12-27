"""Build a shallow sculpted 3D desert crater rim + concave pit mesh (SM_DesertCraterRim.fbx)
in Blender 5.3 so low-angle cameras (RefCam_2) show real concave blast relief like ref7.

Dimensions: diameter 11.6 m (radius 5.8 m), pit center -0.36 m, raised rim +0.34 m at r~3.0 m,
outer skirt feathering smoothly down to -0.14 m at r=5.8 m so edges tuck cleanly under dunes.
"""
from __future__ import annotations

import math
import os
import bpy

OUT_DIR = r"C:\WW3_Build\Tools\coh_slice\generated\meshes"


def _hash(ix: int, iy: int) -> float:
    n = (ix * 374761393 + iy * 668265263) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    n = n ^ (n >> 16)
    return (n & 0xFFFF) / 65535.0 * 2.0 - 1.0


def _vnoise(x: float, y: float) -> float:
    ix, iy = math.floor(x), math.floor(y)
    fx, fy = x - ix, y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    v00, v10 = _hash(ix, iy), _hash(ix + 1, iy)
    v01, v11 = _hash(ix, iy + 1), _hash(ix + 1, iy + 1)
    return (v00 + (v10 - v00) * ux) * (1.0 - uy) + (v01 + (v11 - v01) * ux) * uy


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)

    max_r = 5.8
    rings = 18
    segs = 48

    verts = []
    uvs = []
    # Center vertex
    verts.append((0.0, 0.0, -0.34))
    uvs.append((0.5, 0.5))

    for ri in range(1, rings + 1):
        t = ri / float(rings)  # 0..1
        r = t * max_r
        for si in range(segs):
            a = 2.0 * math.pi * si / float(segs)
            ca, sa = math.cos(a), math.sin(a)
            # Subtle organic blast lobe warping
            n1 = _vnoise(ca * 2.4 + 3.1, sa * 2.4 - 1.7)
            n2 = _vnoise(ca * 5.2 - 0.8, sa * 5.2 + 4.3)
            rw = r * (1.0 + 0.10 * n1 * math.sin(t * math.pi) + 0.04 * n2)
            vx = ca * rw
            vy = sa * rw

            # Concave pit inside t < 0.42, raised ejecta rim ~0.52, feathered skirt sinking below 0 at t=1.0
            pit = -0.34 * max(0.0, 1.0 - (t / 0.46) ** 2)
            rim = 0.36 * math.exp(-((t - 0.50) / 0.16) ** 2) * (0.85 + 0.30 * n1)
            skirt = -0.14 * (t ** 2.4)
            grit = 0.03 * n2 * (1.0 - 0.5 * t)
            vz = pit + rim + skirt + grit
            if ri == rings:
                vz = -0.16  # guarantee outer ring stays tucked cleanly below dunes

            verts.append((vx, vy, vz))
            uvs.append((0.5 + 0.5 * (vx / (max_r * 1.15)), 0.5 + 0.5 * (vy / (max_r * 1.15))))

    faces = []
    # Center fan (+Z CCW)
    for si in range(segs):
        s0 = 1 + si
        s1 = 1 + ((si + 1) % segs)
        faces.append((0, s0, s1))
    # Concentric quads
    for ri in range(rings - 1):
        b0 = 1 + ri * segs
        b1 = b0 + segs
        for si in range(segs):
            s1 = (si + 1) % segs
            faces.append((b0 + si, b1 + si, b1 + s1, b0 + s1))

    mesh = bpy.data.meshes.new("SM_DesertCraterRim")
    mesh.from_pydata(verts, [], faces)
    mesh.polygons.foreach_set("use_smooth", [True] * len(faces))
    uv_layer = mesh.uv_layers.new(name="UVMap")
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            vi = mesh.loops[li].vertex_index
            uv_layer.data[li].uv = uvs[vi]
    mesh.update()

    obj = bpy.data.objects.new("SM_DesertCraterRim", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(bpy.data.materials.new("M_DesertCraterRim"))

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    out_path = os.path.join(OUT_DIR, "SM_DesertCraterRim.fbx")
    bpy.ops.export_scene.fbx(
        filepath=out_path,
        use_selection=True,
        apply_unit_scale=True,
        global_scale=1.0,
        axis_forward="-Y",
        axis_up="Z",
        mesh_smooth_type="FACE",
        bake_anim=False,
    )
    print(f"Exported {out_path} ({len(verts)} verts, {len(faces)} faces, {os.path.getsize(out_path)/1024:.1f} KB)")


if __name__ == "__main__":
    main()
