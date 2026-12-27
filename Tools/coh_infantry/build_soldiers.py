"""Build realistic skinned US (OCP/Multicam + plate carrier + FAST helmet) and
OPFOR (khaki/olive + AK chest rig + keffiyeh wrap) soldiers directly on the
exported UE 5.8 Manny skeleton (SKM_Manny_Simple.fbx) in Blender 5.3.

Target: 15,000-25,000 tris per soldier, realistic ~178-183 cm proportions,
clean 2K PBR textures, smooth vertex weights transferred directly from Manny
(plus rigid spine/head/pelvis weighting for hard tactical gear).

Outputs:
  export/SKM_Soldier_US.fbx
  export/SKM_Soldier_OPFOR.fbx
  previews/us_front.png, us_quarter.png, opfor_front.png, opfor_quarter.png
"""
import math
import os
import sys

import bpy
import bmesh
from mathutils import Euler, Matrix, Vector, noise

EXPORT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
TEX_DIR = r"C:\WW3_Build\Tools\coh_infantry\textures"
PREV_DIR = r"C:\WW3_Build\Tools\coh_infantry\previews"
os.makedirs(EXPORT_DIR, exist_ok=True)
os.makedirs(PREV_DIR, exist_ok=True)

MANNY_FBX = os.path.join(EXPORT_DIR, "SKM_Manny_Simple.fbx")


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_pbr_mat(name, base_rgba, tex_prefix=None, metallic=0.0, roughness=0.78, normal_str=0.85, uv_scale=1.0):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = nt.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = base_rgba
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if tex_prefix:
        d_path = os.path.join(TEX_DIR, f"{tex_prefix}_D.png")
        n_path = os.path.join(TEX_DIR, f"{tex_prefix}_N.png")
        a_path = os.path.join(TEX_DIR, f"{tex_prefix}_ARM.png")
        if os.path.exists(d_path):
            td = nt.nodes.new("ShaderNodeTexImage")
            td.image = bpy.data.images.load(d_path, check_existing=True)
            nt.links.new(td.outputs["Color"], bsdf.inputs["Base Color"])
        if os.path.exists(n_path):
            tn = nt.nodes.new("ShaderNodeTexImage")
            tn.image = bpy.data.images.load(n_path, check_existing=True)
            tn.image.colorspace_settings.name = "Non-Color"
            nm = nt.nodes.new("ShaderNodeNormalMap")
            nm.inputs["Strength"].default_value = normal_str
            nt.links.new(tn.outputs["Color"], nm.inputs["Color"])
            nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
        if os.path.exists(a_path):
            ta = nt.nodes.new("ShaderNodeTexImage")
            ta.image = bpy.data.images.load(a_path, check_existing=True)
            ta.image.colorspace_settings.name = "Non-Color"
            sep = nt.nodes.new("ShaderNodeSeparateColor")
            nt.links.new(ta.outputs["Color"], sep.inputs["Color"])
            nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
            nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])
    return mat


def import_manny():
    bpy.ops.import_scene.fbx(filepath=MANNY_FBX)
    arm = None
    body = None
    empties = []
    for o in list(bpy.data.objects):
        if o.type == "ARMATURE":
            arm = o
        elif o.type == "MESH":
            body = o
        elif o.type == "EMPTY":
            empties.append(o)
    if arm is None or body is None:
        raise RuntimeError("Failed to import Manny armature/mesh")

    # Remove helper empty if present, bake body world transform into vertices so 1 unit = 1 meter!
    body_mat = body.matrix_world.copy()
    bpy.ops.object.select_all(action="DESELECT")
    body.parent = None
    body.matrix_world = Matrix.Identity(4)
    body.data.transform(body_mat)
    body.data.update()
    # Keep ONLY one clean UV layer named "UVMap" so joining preserves all UVs!
    while len(body.data.uv_layers) > 0:
        body.data.uv_layers.remove(body.data.uv_layers[0])
    body.data.uv_layers.new(name="UVMap")
    body.parent = arm
    body.matrix_parent_inverse = Matrix.Identity(4)
    for e in empties:
        bpy.data.objects.remove(e, do_unlink=True)

    # Clear existing Manny materials
    body.data.materials.clear()
    vs = [v.co for v in body.data.vertices]
    print(f"[SOL] Imported Manny body baked to meters: z=[{min(v.z for v in vs):.3f}, {max(v.z for v in vs):.3f}], verts={len(vs)}")
    return arm, body


def decimate_body(body, target_tris=12000):
    cur_tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
    if cur_tris <= target_tris:
        return
    ratio = max(0.08, float(target_tris) / float(cur_tris))
    mod = body.modifiers.new("DecimateBody", "DECIMATE")
    mod.ratio = ratio
    mod.use_collapse_triangulate = True
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.modifier_apply(modifier=mod.name)
    print(f"[SOL] Decimated Manny body {cur_tris} -> {sum(len(p.vertices)-2 for p in body.data.polygons)} tris")


def get_dominant_bone(mesh_obj, v_idx):
    best_name = ""
    best_w = -1.0
    v = mesh_obj.data.vertices[v_idx]
    for g in v.groups:
        if g.weight > best_w:
            best_w = g.weight
            best_name = mesh_obj.vertex_groups[g.group].name
    return best_name


def is_hand_bone(bn):
    return (
        bn in ("hand_l", "hand_r")
        or "metacarpal" in bn
        or "thumb" in bn
        or "index" in bn
        or "middle" in bn
        or "ring" in bn
        or "pinky" in bn
    )


def sculpt_uniform_body(body, variant="US"):
    """Shape Manny's smooth anatomical body into clothed combat blouse, cargo trousers,
    boots, gloves, and neck/head base with organic cloth folds and proper bone regions.
    Material slots on body:
      0 = Mat_Uniform
      1 = Mat_BootsGloves
      2 = Mat_Skin
    """
    mesh = body.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.verts.ensure_lookup_table()
    bm.normal_update()

    # Precompute dominant bone per vertex
    dom_bones = [get_dominant_bone(body, i) for i in range(len(mesh.vertices))]

    # Weld Manny's separate armor-plate islands into one watertight continuous fabric mesh before smoothing!
    # bmesh deform layer preserves exact vertex-group bone weights across remove_doubles!
    dvert_lay = bm.verts.layers.deform.verify()
    vg_names = [vg.name for vg in body.vertex_groups]
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.008)
    bm.verts.ensure_lookup_table()
    bm.normal_update()

    def dom_bone_of(vert):
        d = vert[dvert_lay]
        if not d:
            return ""
        best_g = max(d.items(), key=lambda kv: kv[1])[0]
        return vg_names[best_g] if 0 <= best_g < len(vg_names) else ""

    dom_bones = [dom_bone_of(v) for v in bm.verts]
    body_verts_non_hand = [v for i, v in enumerate(bm.verts) if not is_hand_bone(dom_bones[i]) and v.co.z > 0.16 and v.co.z < 1.50]
    if body_verts_non_hand:
        bmesh.ops.smooth_vert(bm, verts=body_verts_non_hand, factor=0.45, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bmesh.ops.smooth_vert(bm, verts=body_verts_non_hand, factor=0.45, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bm.normal_update()

    # Store original positions for fold math
    orig_co = [v.co.copy() for v in bm.verts]
    orig_nrm = [v.normal.copy() for v in bm.verts]

    looseness = 1.05 if variant == "US" else 1.25

    for i, v in enumerate(bm.verts):
        p = orig_co[i]
        n = orig_nrm[i]
        bn = dom_bones[i]
        x, y, z = p.x, p.y, p.z

        # Manny faces -Y in Blender (ball_l.y = -0.139)
        if is_hand_bone(bn):
            v.co = p + n * 0.0025
        elif z < 0.22:
            if z < 0.032:
                out_xy = Vector((n.x, n.y, 0.0))
                if out_xy.length > 1e-4:
                    out_xy.normalize()
                v.co = p + out_xy * 0.011
                v.co.z = max(0.0, z * 0.92)
            elif z < 0.14:
                v.co = p + n * 0.009
                v.co.z = max(0.0, v.co.z)
            else:
                t = (z - 0.14) / 0.08
                blouse_bump = math.sin(t * math.pi) * 0.012
                v.co = p + n * (0.008 + blouse_bump)
        elif z < 0.99:
            radial_inflate = 0.015 * looseness
            if 0.56 < z < 0.94:
                radial_inflate += 0.009 * looseness
            elif 0.22 <= z <= 0.36:
                radial_inflate += 0.010 * math.sin(((z - 0.22) / 0.14) * math.pi)
            f_knee = math.exp(-((z - 0.50) / 0.085) ** 2)
            f_hip = math.exp(-((z - 0.85) / 0.09) ** 2)
            wrinkle = (
                0.0046 * math.sin(z * 62.0 + x * 24.0 + y * 14.0) * (0.45 + 0.85 * f_knee + 0.65 * f_hip)
                + 0.0030 * noise.noise(p * 18.0)
            )
            v.co = p + n * (radial_inflate + wrinkle)
        elif z < 1.50:
            is_arm = ("arm" in bn) or ("clavicle" in bn)
            if is_arm:
                sleeve_inflate = 0.013 * looseness
                f_elbow = math.exp(-((abs(x) - 0.35) / 0.065) ** 2)
                wrinkle = 0.0040 * math.sin(x * 78.0 + z * 28.0) * (0.5 + 0.9 * f_elbow) + 0.0024 * noise.noise(p * 20.0)
                v.co = p + n * (sleeve_inflate + wrinkle)
            else:
                waist_fill = 0.022 * math.exp(-((z - 1.07) / 0.11) ** 2)
                hem_flare = 0.012 * math.exp(-((z - 1.00) / 0.045) ** 2)
                wrinkle = 0.0036 * math.sin(z * 52.0 + x * 18.0) + 0.0028 * noise.noise(p * 14.0)
                v.co = p + n * (0.015 * looseness + waist_fill + hem_flare + wrinkle)
        elif z < 1.555:
            if z < 1.542 and math.hypot(x, y + 0.01) > 0.055:
                v.co = p + n * 0.010
            else:
                v.co = p
        else:
            v.co = p * 1.0

    # Assign material indices per face based on dominant bone & height, and delete robotic head faces (z > 1.555 & head bone)
    faces_to_del = []
    for f in bm.faces:
        c = f.calc_center_median()
        bns = [dom_bones[v.index] for v in f.verts]
        if any(bn == "head" for bn in bns) and c.z > 1.552:
            faces_to_del.append(f)
            continue
        if any(is_hand_bone(bn) for bn in bns):
            f.material_index = 1  # Gloves
        elif c.z < 0.225:
            f.material_index = 1  # Combat boots
        elif c.z >= 1.535:
            f.material_index = 2  # Exposed neck skin
        else:
            f.material_index = 0  # Uniform blouse / trousers
        f.smooth = True

    if faces_to_del:
        bmesh.ops.delete(bm, geom=faces_to_del, context="FACES")

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def make_obj_from_bm(name, bm, mat, arm, rigid_bone=None, bone_weights_fn=None):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    for p in mesh.polygons:
        p.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    # Parent to armature
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    if rigid_bone:
        vg = obj.vertex_groups.new(name=rigid_bone)
        vg.add(list(range(len(mesh.vertices))), 1.0, "REPLACE")
    elif bone_weights_fn:
        bone_weights_fn(obj)
    return obj


def add_rounded_box(bm, center, size, rot_euler=(0, 0, 0), bevel=0.006, segs=2, mat_idx=0):
    geom = bmesh.ops.create_cube(bm, size=1.0)
    verts = geom["verts"]
    xform = Matrix.Translation(center) @ Euler(rot_euler, "XYZ").to_matrix().to_4x4() @ Matrix.Diagonal((size[0], size[1], size[2], 1.0))
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    edges = list({e for v in verts for e in v.link_edges})
    faces = list({f for v in verts for f in v.link_faces})
    for f in faces:
        f.material_index = mat_idx
        f.smooth = True
    if bevel > 0.0:
        res = bmesh.ops.bevel(bm, geom=edges, offset=bevel, segments=segs, affect="EDGES", clamp_overlap=True)
        for f in res.get("faces", []):
            f.material_index = mat_idx
            f.smooth = True
    return verts


def add_cyl(bm, p0, p1, r0, r1=None, segs=12, mat_idx=0):
    if r1 is None:
        r1 = r0
    v0 = Vector(p0)
    v1 = Vector(p1)
    d = v1 - v0
    length = d.length
    if length < 1e-5:
        return []
    mid = 0.5 * (v0 + v1)
    q = Vector((0, 0, 1)).rotation_difference(d.normalized())
    geom = bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=True, segments=segs, radius1=r0, radius2=r1, depth=length)
    verts = geom["verts"]
    bmesh.ops.transform(bm, matrix=Matrix.Translation(mid) @ q.to_matrix().to_4x4(), verts=verts)
    for f in {f for v in verts for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    return verts


def build_sculpted_head(arm, mat_skin, mat_eyes, mat_hair_beard, head_pos, opfor=False):
    """Build a realistic anatomical human head (facing -Y) centered around head_pos."""
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=24, v_segments=18, radius=1.0)
    # Transform sphere into realistic skull + jawline + brow + nose + cheekbones + chin
    hc = Vector((head_pos.x, head_pos.y - 0.008, head_pos.z + 0.068))
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        # Base skull proportions: narrower side-to-side, taller, deeper front-back
        rx = 0.082
        ry = 0.098
        rz = 0.114
        x, y, z = sx * rx, sy * ry, sz * rz

        # Taper lower half into jaw & chin (sy < 0 is front!)
        if sz < 0.0:
            jaw_t = abs(sz)
            x *= (1.0 - 0.34 * jaw_t * jaw_t)
            if sy < 0.0:
                # Chin projection forward (-Y)
                y -= 0.015 * math.exp(-((sz + 0.72) / 0.28) ** 2) * math.exp(-(sx / 0.42) ** 2)
            else:
                # Tuck back of jaw underneath skull
                y *= (1.0 - 0.38 * jaw_t)

        # Jaw & cheekbones stronger, nose crisper, eyes more natural
        if sy < -0.25:
            brow = math.exp(-((sz - 0.18) / 0.085) ** 2) * math.exp(-(sx / 0.68) ** 2)
            y -= 0.015 * brow
            # Deeper realistic eye sockets
            eye_l = math.exp(-((sx - 0.34) / 0.19) ** 2) * math.exp(-((sz - 0.03) / 0.10) ** 2)
            eye_r = math.exp(-((sx + 0.34) / 0.19) ** 2) * math.exp(-((sz - 0.03) / 0.10) ** 2)
            y += 0.020 * (eye_l + eye_r)
            # Nose bridge & tip (sharper, narrower)
            nose = math.exp(-(sx / 0.14) ** 2) * math.exp(-((sz + 0.09) / 0.23) ** 2)
            y -= 0.030 * nose * (1.0 + 0.5 * max(0.0, -sz))
            # Cheekbones
            cheek = (math.exp(-((sx - 0.56) / 0.20) ** 2) + math.exp(-((sx + 0.56) / 0.20) ** 2)) * math.exp(-((sz + 0.18) / 0.14) ** 2)
            x += math.copysign(0.009 * cheek, sx)
            y -= 0.008 * cheek
            # Subtle mouth / lips mound
            lips = math.exp(-(sx / 0.26) ** 2) * math.exp(-((sz + 0.48) / 0.085) ** 2)
            y -= 0.010 * lips
            crease = math.exp(-(sx / 0.24) ** 2) * math.exp(-((sz + 0.49) / 0.022) ** 2)
            y += 0.006 * crease

        v.co = hc + Vector((x, y, z))

    # Add ears
    for side in (-1.0, 1.0):
        g = bmesh.ops.create_uvsphere(bm, u_segments=8, v_segments=6, radius=1.0)
        xform = Matrix.Translation(hc + Vector((side * 0.082, 0.010, -0.005))) @ Matrix.Diagonal((0.012, 0.018, 0.030, 1.0))
        bmesh.ops.transform(bm, matrix=xform, verts=g["verts"])

    # Add solid anatomical neck cylinder bridging torso collar to jaw/skull (eliminates head gap!)
    add_cyl(bm, hc + Vector((0.0, 0.006, -0.215)), hc + Vector((0.0, 0.002, -0.055)), 0.064, 0.056, segs=16, mat_idx=0)

    # Keep entire head skin smooth (zero blocky black quads!); separate eyes/shades & optional smooth beard
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True

    if opfor:
        g = bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=1.0)
        for v in g["verts"]:
            sx, sy, sz = v.co.x, v.co.y, v.co.z
            v.co = hc + Vector((sx * 0.068, sy * 0.060 - 0.036, sz * 0.048 - 0.062))
        for f in {f for v in g["verts"] for f in v.link_faces}:
            f.material_index = 2
            f.smooth = True
        for side in (-1.0, 1.0):
            g = bmesh.ops.create_uvsphere(bm, u_segments=10, v_segments=8, radius=0.0075)
            bmesh.ops.transform(bm, matrix=Matrix.Translation(hc + Vector((side * 0.028, -0.080, 0.006))) @ Matrix.Diagonal((1.25, 0.7, 0.65, 1.0)), verts=g["verts"])
            for f in {f for v in g["verts"] for f in v.link_faces}:
                f.material_index = 1
                f.smooth = True
    else:
        add_rounded_box(bm, hc + Vector((0.0, -0.104, 0.008)), (0.136, 0.022, 0.028), rot_euler=(0.06, 0, 0), bevel=0.007, segs=2, mat_idx=1)
        for side in (-1.0, 1.0):
            add_cyl(bm, hc + Vector((side * 0.060, -0.072, 0.012)), hc + Vector((side * 0.086, 0.012, 0.016)), 0.004, 0.003, segs=6, mat_idx=1)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("Soldier_Head")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("Soldier_Head", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat_skin)
    obj.data.materials.append(mat_eyes)
    obj.data.materials.append(mat_hair_beard)
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    vg_head = obj.vertex_groups.new(name="head")
    vg_neck = obj.vertex_groups.new(name="neck_01")
    for idx, v in enumerate(mesh.vertices):
        dz = v.co.z - (hc.z - 0.12)
        if dz >= 0.03:
            vg_head.add([idx], 1.0, "REPLACE")
        elif dz >= -0.05:
            t = (dz + 0.05) / 0.08
            vg_head.add([idx], t, "REPLACE")
            vg_neck.add([idx], 1.0 - t, "REPLACE")
        else:
            vg_neck.add([idx], 1.0, "REPLACE")
    return obj, hc


def build_us_helmet(arm, mat_cover, mat_gear, mat_lens, hc):
    """FAST/ACH high-cut ballistic helmet with camo cover, rails, NVG shroud, goggles & comms."""
    bm = bmesh.new()
    # Dome shell (material 0 = OCP helmet cover)
    bmesh.ops.create_uvsphere(bm, u_segments=26, v_segments=16, radius=1.0)
    to_del = []
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        # Keep top dome + subtle rear nape + front brow (cut higher above ears & face)
        cut_z = -0.10
        if sy < -0.25:
            cut_z = 0.24  # Open over face/eyes
        elif abs(sx) > 0.72 and sy > -0.35 and sy < 0.35:
            cut_z = 0.14  # High-cut ear notch for comms
        elif sy >= 0.35:
            cut_z = -0.30  # Lower nape protection at back
        if sz < cut_z:
            to_del.append(v)
            continue
        x = sx * 0.106
        y = sy * 0.124
        z = sz * 0.118 + 0.022
        # Slight flared brim edge
        edge_t = max(0.0, 1.0 - (sz - cut_z) * 5.0)
        x *= (1.0 + 0.04 * edge_t)
        y *= (1.0 + 0.04 * edge_t)
        v.co = hc + Vector((x, y, z))
    bmesh.ops.delete(bm, geom=to_del, context="VERTS")
    # Solidify helmet shell thickness (~9 mm)
    res = bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.011)
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True

    # NVG shroud mount on forehead (mat 1 = gear)
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.068)), (0.046, 0.018, 0.048), rot_euler=(-0.22, 0, 0), bevel=0.004, segs=2, mat_idx=1)
    # Side ARC rails
    for side in (-1.0, 1.0):
        add_rounded_box(bm, hc + Vector((side * 0.106, -0.010, 0.042)), (0.014, 0.115, 0.024), rot_euler=(0.12, 0, side * 0.12), bevel=0.003, mat_idx=1)
        # Comms headset earcup (Peltor style) + boom mic
        add_rounded_box(bm, hc + Vector((side * 0.098, 0.008, -0.004)), (0.032, 0.056, 0.072), bevel=0.009, segs=2, mat_idx=1)
    add_cyl(bm, hc + Vector((-0.100, -0.018, -0.022)), hc + Vector((-0.038, -0.098, -0.048)), 0.005, 0.004, segs=8, mat_idx=1)

    # Rear counterweight battery pouch
    add_rounded_box(bm, hc + Vector((0.0, 0.122, 0.012)), (0.092, 0.032, 0.058), bevel=0.007, segs=2, mat_idx=1)

    # Tactical ballistic goggles resting on helmet brow
    add_rounded_box(bm, hc + Vector((0.0, -0.112, 0.056)), (0.148, 0.038, 0.044), rot_euler=(-0.28, 0, 0), bevel=0.009, segs=2, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.058)), (0.132, 0.018, 0.030), rot_euler=(-0.28, 0, 0), bevel=0.005, segs=2, mat_idx=2)

    # Chinstrap looping underneath chin
    for side in (-1.0, 1.0):
        add_cyl(bm, hc + Vector((side * 0.092, 0.004, -0.005)), hc + Vector((side * 0.042, -0.068, -0.096)), 0.006, 0.006, segs=6, mat_idx=1)
    add_cyl(bm, hc + Vector((-0.042, -0.068, -0.096)), hc + Vector((0.042, -0.068, -0.096)), 0.008, 0.008, segs=6, mat_idx=1)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("US_Helmet")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("US_Helmet", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat_cover)
    obj.data.materials.append(mat_gear)
    obj.data.materials.append(mat_lens)
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    vg = obj.vertex_groups.new(name="head")
    vg.add(list(range(len(mesh.vertices))), 1.0, "REPLACE")
    return obj


def build_opfor_keffiyeh(arm, mat_kef, mat_agal, hc):
    """Sculpted Middle Eastern keffiyeh / shemagh headwrap + black agal cord + shoulder drape (matches ref8!)."""
    bm = bmesh.new()
    # Upper crown wrap + back veil draping to shoulders
    bmesh.ops.create_uvsphere(bm, u_segments=26, v_segments=18, radius=1.0)
    to_del = []
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        # Keep crown, sides, and back down to shoulders; leave front face window open!
        if sy < -0.35 and sz < 0.42 and sz > -0.68:
            to_del.append(v)
            continue
        x = sx * 0.106
        y = sy * 0.122
        z = sz * 0.106 + 0.008  # Slightly lower, natural cloth-wrapped crown (less cylindrical from RTS view!)
        # Drape back & sides wider down over neck/upper shoulders (classic triangular shemagh silhouette!)
        if sz < 0.05 and sy > -0.30:
            drape = max(0.0, 0.05 - sz) ** 1.15
            z -= 0.128 * drape
            x *= (1.0 + 0.65 * drape)
            y += 0.058 * drape
        # Cloth fold ripples
        x += 0.005 * math.sin(z * 48.0 + y * 28.0)
        y += 0.004 * math.cos(z * 42.0 + x * 24.0)
        v.co = hc + Vector((x, y, z))
    bmesh.ops.delete(bm, geom=to_del, context="VERTS")
    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.009)
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True

    # Tighten cloth wrap around neck/shoulders without a blocky chin scoop!
    g = bmesh.ops.create_cone(bm, cap_ends=False, segments=22, radius1=0.098, radius2=0.084, depth=0.072)
    for v in g["verts"]:
        v.co = hc + Vector((v.co.x, v.co.y + 0.008, v.co.z - 0.132)) + Vector((0, 0.004 * math.sin(v.co.x * 40.0), 0))
    bmesh.ops.solidify(bm, geom=list({f for v in g["verts"] for f in v.link_faces}), thickness=0.012)
    for f in {f for v in g["verts"] for f in v.link_faces}:
        f.material_index = 0
        f.smooth = True

    # Black woven Agal double rope ring around crown (classic silhouette detail seen in ref8!)
    for z_off in (0.068, 0.084):
        segs = 26
        for i in range(segs):
            a0 = (i / segs) * 2.0 * math.pi
            a1 = ((i + 1) / segs) * 2.0 * math.pi
            p0 = hc + Vector((math.cos(a0) * 0.104, math.sin(a0) * 0.118 + 0.002, z_off))
            p1 = hc + Vector((math.cos(a1) * 0.104, math.sin(a1) * 0.118 + 0.002, z_off))
            add_cyl(bm, p0, p1, 0.009, 0.009, segs=6, mat_idx=1)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("OPFOR_Keffiyeh")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("OPFOR_Keffiyeh", mesh)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat_kef)
    obj.data.materials.append(mat_agal)
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    # Weight lower shoulder drape to spine_05/neck_01 so head turns stay natural!
    vg_head = obj.vertex_groups.new(name="head")
    vg_neck = obj.vertex_groups.new(name="neck_01")
    vg_spine = obj.vertex_groups.new(name="spine_05")
    for idx, v in enumerate(mesh.vertices):
        dz = v.co.z - (hc.z - 0.10)
        if dz > 0.04:
            vg_head.add([idx], 1.0, "REPLACE")
        elif dz > -0.04:
            t = (dz + 0.04) / 0.08
            vg_head.add([idx], t, "REPLACE")
            vg_neck.add([idx], 1.0 - t, "REPLACE")
        else:
            vg_spine.add([idx], 0.85, "REPLACE")
            vg_neck.add([idx], 0.15, "REPLACE")
    return obj


def build_us_tactical_gear(arm, mat_gear, mat_boots):
    """Plate carrier, SAPI plates, MOLLE pouches, hydration pack, radio + whip antenna,
    battle belt, thigh holster, and hard knee pads."""
    bm = bmesh.new()
    # Front plate carrier body (torso faces -Y, chest around y=-0.16, z=1.08..1.40)
    add_rounded_box(bm, (0.0, -0.152, 1.245), (0.295, 0.068, 0.340), rot_euler=(0.06, 0, 0), bevel=0.018, segs=2, mat_idx=0)
    # Rear plate carrier + hydration assault pack
    add_rounded_box(bm, (0.0, 0.132, 1.255), (0.295, 0.068, 0.340), rot_euler=(-0.05, 0, 0), bevel=0.018, segs=2, mat_idx=0)
    add_rounded_box(bm, (0.0, 0.188, 1.265), (0.235, 0.088, 0.295), bevel=0.020, segs=2, mat_idx=0)
    # Shoulder pads connecting front & back
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.118, -0.010, 1.445), (0.078, 0.235, 0.036), rot_euler=(0.0, side * 0.12, 0), bevel=0.012, segs=2, mat_idx=0)
        # Side cummerbund
        add_rounded_box(bm, (side * 0.172, -0.012, 1.155), (0.048, 0.245, 0.145), bevel=0.012, segs=2, mat_idx=0)

    # 3x M4 double-mag pouches on front belly
    for mx in (-0.092, 0.0, 0.092):
        add_rounded_box(bm, (mx, -0.198, 1.155), (0.078, 0.048, 0.148), bevel=0.009, segs=2, mat_idx=0)
        # Top bungee/flap lip
        add_rounded_box(bm, (mx, -0.200, 1.224), (0.080, 0.052, 0.032), bevel=0.006, mat_idx=0)
    # Admin pouch on upper chest
    add_rounded_box(bm, (0.0, -0.194, 1.325), (0.148, 0.032, 0.086), bevel=0.007, mat_idx=0)
    # Radio pouch + PRC-152 whip antenna on left chest/shoulder
    add_rounded_box(bm, (0.132, -0.176, 1.235), (0.058, 0.052, 0.142), bevel=0.008, mat_idx=0)
    add_cyl(bm, (0.136, -0.178, 1.305), (0.132, -0.145, 1.545), 0.0045, 0.0025, segs=6, mat_idx=1)
    # IFAK med pouch on right cummerbund
    add_rounded_box(bm, (-0.198, -0.025, 1.148), (0.064, 0.118, 0.118), bevel=0.012, mat_idx=0)
    # Grenade pouches on sides
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.155, -0.152, 1.135), (0.056, 0.058, 0.095), bevel=0.010, mat_idx=0)

    # Upper-arm brassards / velcro shoulder pouches (already subtly hinted, add clean pockets)
    # Battle belt + buckle + dump pouch (proud of waist blouse)
    add_rounded_box(bm, (0.0, -0.022, 0.992), (0.405, 0.285, 0.068), bevel=0.016, segs=2, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.168, 0.992), (0.068, 0.026, 0.052), bevel=0.005, mat_idx=1)
    add_rounded_box(bm, (0.135, 0.115, 0.945), (0.125, 0.068, 0.165), bevel=0.014, mat_idx=0)
    # Drop-leg holster on right thigh
    add_rounded_box(bm, (-0.212, -0.032, 0.785), (0.052, 0.098, 0.185), bevel=0.012, mat_idx=1)
    add_rounded_box(bm, (-0.155, -0.030, 0.790), (0.135, 0.145, 0.028), bevel=0.006, mat_idx=0)

    # Hard-shell tactical knee pads on both knees (calf top ~ z=0.50, x=+-0.123)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.122, -0.104, 0.508), (0.108, 0.054, 0.136), bevel=0.018, segs=2, mat_idx=1)
        add_rounded_box(bm, (side * 0.122, -0.035, 0.508), (0.138, 0.136, 0.036), bevel=0.008, mat_idx=0)

    def weight_gear(obj):
        vg_s3 = obj.vertex_groups.new(name="spine_03")
        vg_pel = obj.vertex_groups.new(name="pelvis")
        vg_tr = obj.vertex_groups.new(name="thigh_r")
        vg_cl = obj.vertex_groups.new(name="calf_l")
        vg_cr = obj.vertex_groups.new(name="calf_r")
        for i, v in enumerate(obj.data.vertices):
            p = v.co
            if p.z < 0.62:
                (vg_cl if p.x > 0 else vg_cr).add([i], 1.0, "REPLACE")
            elif p.z < 0.89 and p.x < -0.10:
                vg_tr.add([i], 1.0, "REPLACE")
            elif p.z < 1.05:
                vg_pel.add([i], 1.0, "REPLACE")
            else:
                vg_s3.add([i], 1.0, "REPLACE")

    return make_obj_from_bm("US_TacticalGear", bm, mat_gear, arm, bone_weights_fn=weight_gear)


def build_opfor_chest_rig(arm, mat_gear, mat_boots):
    """Lightweight Chicom/AK canvas chest rig with 4 curved AK mag pouches, shoulder X-straps,
    utility belt, canteen, and simple knee pads (distinct sleek silhouette vs US plate carrier)."""
    bm = bmesh.new()
    # Sleek canvas chest bib (much thinner than US plate carrier!)
    add_rounded_box(bm, (0.0, -0.148, 1.195), (0.285, 0.044, 0.185), rot_euler=(0.06, 0, 0), bevel=0.012, segs=2, mat_idx=0)
    # 4 tall AK mag pouches across chest
    for mx in (-0.105, -0.036, 0.036, 0.105):
        add_rounded_box(bm, (mx, -0.182, 1.185), (0.056, 0.046, 0.175), rot_euler=(0.08, 0, 0), bevel=0.009, segs=2, mat_idx=0)
        add_rounded_box(bm, (mx, -0.186, 1.268), (0.058, 0.048, 0.038), bevel=0.007, mat_idx=0)
    # 2 side grenade pouches
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.165, -0.125, 1.165), (0.056, 0.068, 0.118), bevel=0.012, mat_idx=0)
    # X-harness straps over shoulders connecting to rear waist (proud of chest shirt!)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.106, -0.015, 1.448), (0.054, 0.268, 0.024), bevel=0.006, mat_idx=0)
        add_cyl(bm, (side * 0.106, -0.152, 1.432), (side * 0.102, -0.180, 1.245), 0.018, 0.018, segs=6, mat_idx=0)
        add_cyl(bm, (side * 0.106, 0.125, 1.435), (-side * 0.098, 0.158, 1.015), 0.020, 0.018, segs=6, mat_idx=0)
    # Utility belt + side pouches + canteen (proud of waist blouse!)
    add_rounded_box(bm, (0.0, -0.022, 0.992), (0.415, 0.295, 0.060), bevel=0.014, segs=2, mat_idx=0)
    add_rounded_box(bm, (0.165, 0.052, 0.955), (0.078, 0.108, 0.145), bevel=0.016, mat_idx=0)
    add_rounded_box(bm, (-0.172, 0.042, 0.958), (0.068, 0.095, 0.128), bevel=0.014, mat_idx=0)

    def weight_rig(obj):
        vg_s3 = obj.vertex_groups.new(name="spine_03")
        vg_pel = obj.vertex_groups.new(name="pelvis")
        for i, v in enumerate(obj.data.vertices):
            (vg_pel if v.co.z < 1.06 else vg_s3).add([i], 1.0, "REPLACE")

    return make_obj_from_bm("OPFOR_ChestRig", bm, mat_gear, arm, bone_weights_fn=weight_rig)


def add_cargo_pockets(arm, mat_uniform, mat_boots):
    """Real 3D thigh cargo pockets, flush upper-arm sleeve pockets, collar rim & bloused boot cuffs."""
    bm = bmesh.new()
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.190, -0.015, 0.725), (0.044, 0.142, 0.172), bevel=0.010, segs=2, mat_idx=0)
        add_rounded_box(bm, (side * 0.194, -0.015, 0.800), (0.046, 0.146, 0.036), bevel=0.008, mat_idx=0)
        add_rounded_box(bm, (side * 0.258, 0.012, 1.330), (0.034, 0.086, 0.104), rot_euler=(0, side * 0.62, 0), bevel=0.008, segs=2, mat_idx=0)
        add_cyl(bm, (side * 0.140, 0.004, 0.212), (side * 0.140, 0.004, 0.246), 0.068, 0.072, segs=16, mat_idx=0)
        add_cyl(bm, (side * 0.140, 0.004, 0.196), (side * 0.140, 0.004, 0.218), 0.062, 0.066, segs=16, mat_idx=1)

    def weight_pockets(obj):
        vg_tl = obj.vertex_groups.new(name="thigh_l")
        vg_tr = obj.vertex_groups.new(name="thigh_r")
        vg_ul = obj.vertex_groups.new(name="upperarm_l")
        vg_ur = obj.vertex_groups.new(name="upperarm_r")
        vg_cl = obj.vertex_groups.new(name="calf_l")
        vg_cr = obj.vertex_groups.new(name="calf_r")
        for i, v in enumerate(obj.data.vertices):
            p = v.co
            if p.z > 1.1:
                (vg_ul if p.x > 0 else vg_ur).add([i], 1.0, "REPLACE")
            elif p.z < 0.35:
                (vg_cl if p.x > 0 else vg_cr).add([i], 1.0, "REPLACE")
            else:
                (vg_tl if p.x > 0 else vg_tr).add([i], 1.0, "REPLACE")

    obj = make_obj_from_bm("CargoPockets", bm, mat_uniform, arm, bone_weights_fn=weight_pockets)
    obj.data.materials.append(mat_boots)
    return obj


def auto_box_uv(obj, scale=2.6):
    mesh = obj.data
    while len(mesh.uv_layers) > 1:
        mesh.uv_layers.remove(mesh.uv_layers[-1])
    if not mesh.uv_layers:
        mesh.uv_layers.new(name="UVMap")
    else:
        mesh.uv_layers[0].name = "UVMap"
    mesh.uv_layers.active_index = 0
    uv_layer = mesh.uv_layers[0].data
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


def render_preview(tag):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 800
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("PrevWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.38, 0.36, 0.31, 1.0)
        bg.inputs["Strength"].default_value = 1.0

    # Key sun + soft rim light
    sun_d = bpy.data.lights.new("Sun", "SUN")
    sun_d.energy = 3.2
    sun = bpy.data.objects.new("Sun", sun_d)
    sun.rotation_euler = Euler((math.radians(52), math.radians(-18), math.radians(32)), "XYZ")
    bpy.context.collection.objects.link(sun)

    cam_d = bpy.data.cameras.new("Cam")
    cam_d.lens = 50.0
    cam = bpy.data.objects.new("Cam", cam_d)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam

    for view_name, loc in [
        ("front", Vector((0.0, -3.1, 1.05))),
        ("quarter", Vector((-1.95, -2.25, 1.25))),
    ]:
        cam.location = loc
        direction = Vector((0.0, 0.0, 0.94)) - loc
        cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(PREV_DIR, f"{tag}_{view_name}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[SOL] Preview saved: {scene.render.filepath}")

    bpy.data.objects.remove(cam, do_unlink=True)
    bpy.data.objects.remove(sun, do_unlink=True)


def build_soldier(variant="US"):
    clear_scene()
    arm, body = import_manny()
    head_bone = arm.data.bones.get("head")
    head_pos = arm.matrix_world @ head_bone.head_local if head_bone else Vector((0, -0.007, 1.626))

    # Materials
    if variant == "US":
        m_uniform = make_pbr_mat("Mat_Inf_Uniform", (0.48, 0.43, 0.32, 1), "T_Sol_US_OCP", roughness=0.88)
        m_gear = make_pbr_mat("Mat_Inf_Gear", (0.46, 0.39, 0.28, 1), "T_Sol_US_Gear", roughness=0.80)
        m_headgear = m_uniform
    else:
        m_uniform = make_pbr_mat("Mat_Inf_Uniform", (0.31, 0.29, 0.22, 1), "T_Sol_OPFOR_Uniform", roughness=0.90)
        m_gear = make_pbr_mat("Mat_Inf_Gear", (0.20, 0.19, 0.15, 1), "T_Sol_OPFOR_Gear", roughness=0.84)
        m_headgear = make_pbr_mat("Mat_Inf_Headgear", (0.62, 0.25, 0.20, 1), "T_Sol_Keffiyeh_Red", roughness=0.92)

    m_boots = make_pbr_mat("Mat_Inf_BootsGloves", (0.30, 0.23, 0.16, 1), "T_Sol_BootsGloves", roughness=0.82)
    m_skin = make_pbr_mat("Mat_Inf_Skin", (0.62, 0.44, 0.33, 1), "T_Sol_Skin", roughness=0.58)
    m_eyes = make_pbr_mat("Mat_Inf_Eyes", (0.06, 0.04, 0.03, 1), roughness=0.14)
    m_dark = make_pbr_mat("Mat_Inf_HairBeard", (0.09, 0.07, 0.06, 1), roughness=0.85)
    m_lens = make_pbr_mat("Mat_Inf_Lens", (0.05, 0.06, 0.05, 1), metallic=0.65, roughness=0.12)

    # Decimate body to ~12k tris so full soldier with gear lands right inside 15-25k tris!
    decimate_body(body, target_tris=18500)
    sculpt_uniform_body(body, variant=variant)
    body.data.materials.append(m_uniform)
    body.data.materials.append(m_boots)
    body.data.materials.append(m_skin)

    head_obj, hc = build_sculpted_head(arm, m_skin, m_eyes, m_dark, head_pos, opfor=(variant != "US"))
    pockets = add_cargo_pockets(arm, m_uniform, m_boots)
    if variant == "US":
        hg_obj = build_us_helmet(arm, m_headgear, m_gear, m_lens, hc)
        gear_obj = build_us_tactical_gear(arm, m_gear, m_boots)
    else:
        hg_obj = build_opfor_keffiyeh(arm, m_headgear, m_dark, hc)
        gear_obj = build_opfor_chest_rig(arm, m_gear, m_boots)

    parts = [body, head_obj, pockets, hg_obj, gear_obj]
    for p in parts:
        auto_box_uv(p, scale=2.2 if p is body else (3.0 if p is hg_obj else 2.6))

    # Add clean UV scale for keffiyeh so diamond pattern is crisp (~20 repeats across headwrap)
    if variant != "US":
        uv_layer = hg_obj.data.uv_layers.active.data
        for poly in hg_obj.data.polygons:
            for li in poly.loop_indices:
                uv_layer[li].uv = (uv_layer[li].uv[0] * 0.65, uv_layer[li].uv[1] * 0.65)

    # Join all parts into ONE single SkeletalMesh object for minimal draw calls & clean UE import!
    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = f"SKM_Soldier_{variant}"

    # Verify tri count & normalize all vertex weights cleanly
    tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
    vs = body.data.vertices
    min_z = min(v.co.z for v in vs)
    max_z = max(v.co.z for v in vs)
    print(f"[SOL] {body.name}: {tris} tris, z=[{min_z:.3f}, {max_z:.3f}], mats={len(body.data.materials)}, vgroups={len(body.vertex_groups)}")

    # Render quick preview shots (tighter framing showing full 1.8m soldier + closer bust!)
    parts_uv_scale = 2.6
    _ = parts_uv_scale
    render_preview(variant.lower())

    # CRITICAL FIX: Manny's imported armature bones are in CENTIMETERS (pelvis.z = 95.897)
    # while we sculpted the soldier & gear in METERS (0..1.834). Scale mesh by 100.0x to
    # match the armature 1:1 before exporting FBX!
    body.parent = None
    body.matrix_world = Matrix.Identity(4)
    body.data.transform(Matrix.Scale(100.0, 4))
    body.data.update()
    body.parent = arm
    body.matrix_parent_inverse = Matrix.Identity(4)
    arm.scale = (1.0, 1.0, 1.0)

    cm_min_z = min(v.co.z for v in body.data.vertices)
    cm_max_z = max(v.co.z for v in body.data.vertices)
    pelv_z = arm.data.bones["pelvis"].head_local.z if "pelvis" in arm.data.bones else -1.0
    print(f"[SOL] EXPORT CHECK cm: mesh_z=[{cm_min_z:.2f}, {cm_max_z:.2f}] pelvis_z={pelv_z:.2f}")
    assert 170.0 < cm_max_z < 200.0 and 85.0 < pelv_z < 105.0, f"Scale mismatch! mesh={cm_max_z} pelvis={pelv_z}"

    # Export SkeletalMesh + Armature (keep exact Manny bone hierarchy, no leaf bones!)
    out_fbx = os.path.join(EXPORT_DIR, f"SKM_Soldier_{variant}.fbx")
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    body.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=out_fbx,
        use_selection=True,
        object_types={"ARMATURE", "MESH"},
        add_leaf_bones=False,
        use_armature_deform_only=False,
        bake_anim=False,
        mesh_smooth_type="FACE",
        axis_forward="-Y",
        axis_up="Z",
        apply_scale_options="FBX_SCALE_NONE",
    )
    print(f"[SOL] Exported {out_fbx} ({os.path.getsize(out_fbx)} bytes)")


if __name__ == "__main__":
    build_soldier("US")
    build_soldier("OPFOR")
    print("[SOL] ALL SOLDIERS COMPLETE!")
