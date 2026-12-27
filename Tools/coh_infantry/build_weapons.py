"""Build detailed M4A1 carbine and AK-74 rifle static meshes (2.2k-3.8k tris each)
in Blender 5.3. Origin = pistol grip center (hand_r attachment).
+X = muzzle forward, +Z = up.
Outputs:
  C:\\WW3_Build\\Tools\\coh_infantry\\export\\SM_Weapon_M4.fbx
  C:\\WW3_Build\\Tools\\coh_infantry\\export\\SM_Weapon_AK.fbx
"""
import math
import os
import bpy
import bmesh
from mathutils import Matrix, Vector

OUT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
TEX_DIR = r"C:\WW3_Build\Tools\coh_infantry\textures"
os.makedirs(OUT_DIR, exist_ok=True)


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_mat(name, base_color=(0.12, 0.12, 0.12, 1.0), metallic=0.8, roughness=0.42, tex_prefix=None):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = base_color
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if tex_prefix:
        d_path = os.path.join(TEX_DIR, f"{tex_prefix}_D.png")
        n_path = os.path.join(TEX_DIR, f"{tex_prefix}_N.png")
        if os.path.exists(d_path):
            tex_d = nt.nodes.new("ShaderNodeTexImage")
            tex_d.image = bpy.data.images.load(d_path, check_existing=True)
            nt.links.new(tex_d.outputs["Color"], bsdf.inputs["Base Color"])
        if os.path.exists(n_path):
            tex_n = nt.nodes.new("ShaderNodeTexImage")
            tex_n.image = bpy.data.images.load(n_path, check_existing=True)
            tex_n.image.colorspace_settings.name = "Non-Color"
            nmap = nt.nodes.new("ShaderNodeNormalMap")
            nmap.inputs["Strength"].default_value = 0.65
            nt.links.new(tex_n.outputs["Color"], nmap.inputs["Color"])
            nt.links.new(nmap.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def add_box(bm, center, size, rot_y=0.0, bevel=0.0, bevel_segs=1, mat_idx=0):
    geom = bmesh.ops.create_cube(bm, size=1.0)
    verts = geom["verts"]
    mat_s = Matrix.Diagonal((size[0], size[1], size[2], 1.0))
    mat_r = Matrix.Rotation(rot_y, 4, "Y")
    mat_t = Matrix.Translation(center)
    xform = mat_t @ mat_r @ mat_s
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    edges = list({e for v in verts for e in v.link_edges})
    faces = list({f for v in verts for f in v.link_faces})
    for f in faces:
        f.material_index = mat_idx
    if bevel > 0.0:
        res = bmesh.ops.bevel(bm, geom=edges, offset=bevel, segments=bevel_segs, affect="EDGES", clamp_overlap=True)
        for f in res.get("faces", []):
            f.material_index = mat_idx
    return verts


def add_cyl_x(bm, x0, x1, y, z, r0, r1=None, segs=12, mat_idx=0, cap=True):
    if r1 is None:
        r1 = r0
    length = abs(x1 - x0)
    cx = 0.5 * (x0 + x1)
    geom = bmesh.ops.create_cone(
        bm,
        cap_ends=cap,
        cap_tris=True,
        segments=segs,
        radius1=r0,
        radius2=r1,
        depth=length,
    )
    verts = geom["verts"]
    # Cone axis is Z; rotate +90 around Y so cone goes along +X from r0 (at x0) to r1 (at x1)
    xform = Matrix.Translation((cx, y, z)) @ Matrix.Rotation(math.pi * 0.5, 4, "Y")
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    for f in {f for v in verts for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    return verts


def add_cyl_z(bm, x, y, z0, z1, r0, r1=None, segs=10, mat_idx=0):
    if r1 is None:
        r1 = r0
    length = abs(z1 - z0)
    cz = 0.5 * (z0 + z1)
    geom = bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=True, segments=segs, radius1=r0, radius2=r1, depth=length)
    verts = geom["verts"]
    bmesh.ops.transform(bm, matrix=Matrix.Translation((x, y, cz)), verts=verts)
    for f in {f for v in verts for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    return verts


def add_curved_mag(bm, x_top, z_top, width_y, depth_x, total_len, curve_fwd, segs=6, mat_idx=1):
    """Build a realistic curved 30-rd magazine (box extruded along parabolic arc)."""
    rings = []
    for i in range(segs + 1):
        t = i / segs
        cx = x_top + curve_fwd * (t * t)
        cz = z_top - total_len * t
        tilt = math.atan2(2.0 * curve_fwd * t, total_len)
        dx = depth_x * 0.5
        dy = width_y * 0.5
        pts = [
            Vector((-dx, -dy, 0)),
            Vector((dx, -dy, 0)),
            Vector((dx, dy, 0)),
            Vector((-dx, dy, 0)),
        ]
        rot = Matrix.Rotation(-tilt, 3, "Y")
        ring = [bm.verts.new(Vector((cx, 0, cz)) + rot @ p) for p in pts]
        rings.append(ring)
    for i in range(segs):
        a, b = rings[i], rings[i + 1]
        for j in range(4):
            jn = (j + 1) % 4
            f = bm.faces.new((a[j], a[jn], b[jn], b[j]))
            f.material_index = mat_idx
    f_bot = bm.faces.new(rings[-1][::-1])
    f_bot.material_index = mat_idx
    f_top = bm.faces.new(rings[0])
    f_top.material_index = mat_idx


def auto_box_uv(obj, scale=2.0):
    mesh = obj.data
    if not mesh.uv_layers:
        mesh.uv_layers.new(name="UVMap")
    uv_layer = mesh.uv_layers.active.data
    for poly in mesh.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            v = mesh.vertices[mesh.loops[li].vertex_index].co
            if ax >= ay and ax >= az:
                uv_layer[li].uv = (v.y * scale + 0.5, v.z * scale + 0.5)
            elif ay >= ax and ay >= az:
                uv_layer[li].uv = (v.x * scale + 0.5, v.z * scale + 0.5)
            else:
                uv_layer[li].uv = (v.x * scale + 0.5, v.y * scale + 0.5)


def finalize_and_export(name, bm, mats, filename):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    for m in mats:
        obj.data.materials.append(m)
    auto_box_uv(obj, scale=2.8)
    tris = len(mesh.polygons)
    print(f"[WEP] {name}: {tris} tris, bounds x=[{min(v.co.x for v in mesh.vertices):.3f}, {max(v.co.x for v in mesh.vertices):.3f}]")
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    out_path = os.path.join(OUT_DIR, filename)
    bpy.ops.export_scene.fbx(
        filepath=out_path,
        use_selection=True,
        object_types={"MESH"},
        axis_forward="X",
        axis_up="Z",
        apply_scale_options="FBX_SCALE_ALL",
        mesh_smooth_type="FACE",
        add_leaf_bones=False,
    )
    return out_path, tris


def build_m4():
    clear_scene()
    m_metal = make_mat("Mat_Wep_M4_Metal", (0.12, 0.12, 0.13, 1.0), metallic=0.88, roughness=0.38, tex_prefix="T_Wep_M4_Metal")
    m_poly = make_mat("Mat_Wep_M4_Polymer", (0.14, 0.13, 0.11, 1.0), metallic=0.05, roughness=0.68, tex_prefix="T_Sol_OPFOR_Gear")
    m_lens = make_mat("Mat_Wep_Optic_Lens", (0.04, 0.08, 0.10, 1.0), metallic=0.6, roughness=0.08)

    bm = bmesh.new()
    # Origin (0,0,0) = center of pistol grip where hand_r wraps
    # Pistol grip (angled back 22 deg)
    add_box(bm, (-0.008, 0.0, -0.025), (0.036, 0.028, 0.112), rot_y=0.36, bevel=0.005, bevel_segs=2, mat_idx=1)
    # Trigger guard + trigger
    add_box(bm, (0.042, 0.0, 0.004), (0.068, 0.012, 0.008), bevel=0.002, mat_idx=0)
    add_box(bm, (0.038, 0.0, 0.022), (0.008, 0.006, 0.026), rot_y=-0.25, mat_idx=0)
    # Lower receiver
    add_box(bm, (0.055, 0.0, 0.046), (0.195, 0.034, 0.052), bevel=0.004, bevel_segs=1, mat_idx=0)
    # Flared magwell
    add_box(bm, (0.112, 0.0, 0.030), (0.066, 0.038, 0.046), bevel=0.003, mat_idx=0)
    # Upper receiver
    add_box(bm, (0.058, 0.0, 0.084), (0.205, 0.036, 0.042), bevel=0.005, bevel_segs=2, mat_idx=0)
    # Forward assist & brass deflector
    add_cyl_x(bm, -0.028, 0.002, -0.022, 0.080, 0.007, 0.009, segs=10, mat_idx=0)
    add_box(bm, (0.022, -0.021, 0.082), (0.022, 0.012, 0.018), bevel=0.002, mat_idx=0)
    # Charging handle T-latch
    add_box(bm, (-0.048, 0.0, 0.104), (0.016, 0.044, 0.010), bevel=0.002, mat_idx=0)
    # Dust cover
    add_box(bm, (0.095, -0.019, 0.082), (0.072, 0.004, 0.016), mat_idx=0)
    # Top Picatinny rail teeth along upper + handguard
    for i in range(28):
        rx = -0.032 + i * 0.0145
        add_box(bm, (rx, 0.0, 0.109), (0.0085, 0.022, 0.008), mat_idx=0)

    # Free-float M-LOK / Quad rail handguard (22 cm) with picatinny rails on all sides
    add_box(bm, (0.268, 0.0, 0.084), (0.228, 0.044, 0.048), bevel=0.006, bevel_segs=2, mat_idx=0)
    # Bottom rail teeth + vertical foregrip with ribbed grip rings
    for i in range(11):
        add_box(bm, (0.184 + i * 0.0155, 0.0, 0.056), (0.009, 0.020, 0.006), mat_idx=0)
    for side in (-1.0, 1.0):
        for i in range(10):
            add_box(bm, (0.190 + i * 0.017, side * 0.024, 0.084), (0.010, 0.006, 0.018), mat_idx=0)
    add_cyl_z(bm, 0.285, 0.0, -0.028, 0.055, 0.014, 0.016, segs=16, mat_idx=1)
    for rz in (-0.018, -0.004, 0.010, 0.024, 0.038):
        add_cyl_z(bm, 0.285, 0.0, rz, rz + 0.005, 0.0162, 0.0162, segs=14, mat_idx=1)
    # Side rail laser box (PEQ-15) & tac light + pressure pad
    add_box(bm, (0.318, 0.0, 0.120), (0.092, 0.048, 0.024), bevel=0.004, bevel_segs=2, mat_idx=1)
    add_cyl_x(bm, 0.295, 0.372, -0.032, 0.084, 0.013, 0.013, segs=14, mat_idx=0)
    add_cyl_x(bm, 0.368, 0.382, -0.032, 0.084, 0.0145, 0.0145, segs=14, mat_idx=0)
    add_cyl_x(bm, 0.348, 0.368, -0.014, 0.120, 0.006, 0.006, segs=10, mat_idx=0)
    add_cyl_x(bm, 0.348, 0.368, 0.014, 0.120, 0.006, 0.006, segs=10, mat_idx=0)

    # Barrel (gas block, step profile, birdcage flash hider)
    add_cyl_x(bm, 0.155, 0.440, 0.0, 0.084, 0.010, 0.0095, segs=18, mat_idx=0)
    add_cyl_x(bm, 0.440, 0.525, 0.0, 0.084, 0.0085, 0.0085, segs=18, mat_idx=0)
    # Low-pro gas block & front flip-up sight
    add_box(bm, (0.415, 0.0, 0.092), (0.026, 0.018, 0.032), bevel=0.003, bevel_segs=2, mat_idx=0)
    add_box(bm, (0.422, 0.0, 0.120), (0.016, 0.018, 0.024), bevel=0.003, bevel_segs=2, mat_idx=0)
    # Birdcage A2 flash hider with collar
    add_cyl_x(bm, 0.520, 0.526, 0.0, 0.084, 0.0125, 0.0125, segs=14, mat_idx=0)
    add_cyl_x(bm, 0.526, 0.568, 0.0, 0.084, 0.0115, 0.0115, segs=16, mat_idx=0)

    # EOTech holographic sight (boxy protective hood + lens)
    add_box(bm, (0.082, 0.0, 0.122), (0.088, 0.042, 0.020), bevel=0.003, bevel_segs=2, mat_idx=0)
    add_box(bm, (0.092, 0.0, 0.146), (0.068, 0.044, 0.034), bevel=0.004, bevel_segs=2, mat_idx=1)
    add_box(bm, (0.092, 0.0, 0.145), (0.064, 0.030, 0.026), mat_idx=2)
    # Rear flip sight
    add_box(bm, (-0.018, 0.0, 0.121), (0.026, 0.026, 0.020), bevel=0.003, bevel_segs=2, mat_idx=0)

    # Buffer tube & Crane/SOPMOD collapsible buttstock
    add_cyl_x(bm, -0.255, -0.040, 0.0, 0.076, 0.0155, 0.0155, segs=18, mat_idx=0)
    add_box(bm, (-0.195, 0.0, 0.046), (0.165, 0.034, 0.088), rot_y=-0.08, bevel=0.006, bevel_segs=2, mat_idx=1)
    add_cyl_x(bm, -0.268, -0.130, -0.018, 0.072, 0.014, 0.014, segs=14, mat_idx=1)
    add_cyl_x(bm, -0.268, -0.130, 0.018, 0.072, 0.014, 0.014, segs=14, mat_idx=1)
    # Rubber buttpad + QD sling swivel
    add_box(bm, (-0.278, 0.0, 0.040), (0.016, 0.044, 0.116), bevel=0.004, bevel_segs=2, mat_idx=1)
    add_cyl_z(bm, -0.245, -0.022, 0.012, 0.026, 0.007, 0.007, segs=10, mat_idx=0)

    # 30-rd curved PMAG magazine + baseplate + grip ribs
    add_curved_mag(bm, 0.114, 0.022, 0.024, 0.060, 0.155, 0.034, segs=12, mat_idx=1)
    for r in range(5):
        t = 0.18 + r * 0.16
        add_box(bm, (0.114 + 0.034 * t * t, 0.0, 0.022 - 0.155 * t), (0.064, 0.027, 0.006), bevel=0.001, mat_idx=1)

    return finalize_and_export("SM_Weapon_M4", bm, [m_metal, m_poly, m_lens], "SM_Weapon_M4.fbx")


def build_ak():
    clear_scene()
    m_metal = make_mat("Mat_Wep_AK_Metal", (0.12, 0.12, 0.125, 1.0), metallic=0.88, roughness=0.40, tex_prefix="T_Wep_M4_Metal")
    m_wood = make_mat("Mat_Wep_AK_Wood", (0.36, 0.16, 0.07, 1.0), metallic=0.0, roughness=0.52, tex_prefix="T_Wep_AK_Wood")
    m_bakelite = make_mat("Mat_Wep_AK_Bakelite", (0.38, 0.15, 0.06, 1.0), metallic=0.04, roughness=0.46, tex_prefix="T_Wep_AK_Wood")

    bm = bmesh.new()
    # Pistol grip at origin (angled back)
    add_box(bm, (-0.010, 0.0, -0.024), (0.032, 0.026, 0.106), rot_y=0.32, bevel=0.005, bevel_segs=2, mat_idx=1)
    # Trigger guard + trigger
    add_box(bm, (0.040, 0.0, 0.008), (0.064, 0.012, 0.006), mat_idx=0)
    add_box(bm, (0.032, 0.0, 0.024), (0.007, 0.005, 0.026), rot_y=-0.22, mat_idx=0)

    # Stamped steel receiver + dust cover with stamped ribs
    add_box(bm, (0.072, 0.0, 0.056), (0.242, 0.036, 0.052), bevel=0.005, bevel_segs=2, mat_idx=0)
    # Dust cover arched top + stiffening ribs
    add_box(bm, (0.060, 0.0, 0.088), (0.214, 0.033, 0.024), bevel=0.010, bevel_segs=3, mat_idx=0)
    for rx in (-0.018, 0.016, 0.050, 0.084, 0.118):
        add_box(bm, (rx, 0.0, 0.098), (0.010, 0.035, 0.008), bevel=0.002, mat_idx=0)
    # Selector lever & rivets
    add_box(bm, (0.065, -0.020, 0.062), (0.105, 0.004, 0.011), rot_y=0.14, bevel=0.001, mat_idx=0)
    for rx in (-0.020, 0.010, 0.150, 0.172):
        add_cyl_x(bm, rx - 0.004, rx + 0.004, -0.019, 0.062, 0.0035, 0.0035, segs=10, mat_idx=0)
        add_cyl_x(bm, rx - 0.004, rx + 0.004, 0.019, 0.062, 0.0035, 0.0035, segs=10, mat_idx=0)
    # Charging handle knob
    add_cyl_z(bm, 0.130, -0.028, 0.076, 0.086, 0.007, 0.005, segs=12, mat_idx=0)
    # Rear tangent sight block & leaf
    add_box(bm, (0.188, 0.0, 0.098), (0.056, 0.026, 0.026), bevel=0.004, bevel_segs=2, mat_idx=0)

    # Sloped laminate wood buttstock + sling loop
    add_box(bm, (-0.165, 0.0, 0.038), (0.242, 0.034, 0.066), rot_y=0.15, bevel=0.007, bevel_segs=3, mat_idx=1)
    add_box(bm, (-0.285, 0.0, 0.018), (0.014, 0.036, 0.108), rot_y=0.08, bevel=0.003, bevel_segs=2, mat_idx=0)
    add_cyl_z(bm, -0.235, 0.019, 0.012, 0.030, 0.007, 0.007, segs=10, mat_idx=0)

    # Wood lower handguard (ribbed palm swell) + upper gas tube guard
    add_box(bm, (0.278, 0.0, 0.058), (0.172, 0.040, 0.038), bevel=0.008, bevel_segs=3, mat_idx=1)
    add_box(bm, (0.276, 0.0, 0.092), (0.138, 0.030, 0.026), bevel=0.009, bevel_segs=3, mat_idx=1)
    for side in (-1.0, 1.0):
        for gx in (0.225, 0.258, 0.292, 0.326):
            add_box(bm, (gx, side * 0.021, 0.060), (0.014, 0.004, 0.020), bevel=0.001, mat_idx=1)
    # Steel retainer caps
    add_box(bm, (0.365, 0.0, 0.074), (0.014, 0.034, 0.058), bevel=0.003, bevel_segs=2, mat_idx=0)

    # Barrel + gas tube + cleaning rod + gas block
    add_cyl_x(bm, 0.190, 0.568, 0.0, 0.068, 0.0095, 0.0085, segs=20, mat_idx=0)
    add_cyl_x(bm, 0.195, 0.435, 0.0, 0.096, 0.009, 0.009, segs=18, mat_idx=0)
    add_cyl_x(bm, 0.215, 0.525, 0.0, 0.054, 0.0032, 0.0032, segs=12, mat_idx=0)
    # Slanted gas block
    add_box(bm, (0.438, 0.0, 0.084), (0.032, 0.018, 0.046), rot_y=-0.22, bevel=0.003, bevel_segs=2, mat_idx=0)
    # Hooded front sight tower + post
    add_box(bm, (0.535, 0.0, 0.094), (0.024, 0.018, 0.062), bevel=0.003, bevel_segs=2, mat_idx=0)
    add_cyl_x(bm, 0.525, 0.545, 0.0, 0.120, 0.012, 0.012, segs=18, mat_idx=0, cap=False)
    add_cyl_z(bm, 0.535, 0.0, 0.110, 0.126, 0.0022, 0.0018, segs=8, mat_idx=0)
    # AK-74 muzzle brake with expansion slots
    add_cyl_x(bm, 0.566, 0.625, 0.0, 0.068, 0.012, 0.013, segs=20, mat_idx=0)
    add_cyl_x(bm, 0.588, 0.600, 0.0, 0.068, 0.0145, 0.0145, segs=18, mat_idx=0)

    # Iconic deeply-curved 30-rd Bakelite/steel magazine with stiffening ribs
    add_curved_mag(bm, 0.132, 0.032, 0.024, 0.062, 0.192, 0.078, segs=14, mat_idx=2)
    for r in range(5):
        t = 0.16 + r * 0.16
        mx = 0.132 + 0.078 * (t * t)
        mz = 0.032 - 0.192 * t
        add_box(bm, (mx, 0.0, mz), (0.066, 0.027, 0.007), bevel=0.001, mat_idx=2)

    return finalize_and_export("SM_Weapon_AK", bm, [m_metal, m_wood, m_bakelite], "SM_Weapon_AK.fbx")


if __name__ == "__main__":
    build_m4()
    build_ak()
    print("[WEP] DONE")
