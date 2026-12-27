"""Build v2 modern soldiers on UE 5.8 Manny skeleton with:
  - 1 US OCP soldier (beveled curved plate carrier, FAST helmet, natural skin tone)
  - 4 distinct OPFOR variants matching ref8_ground_level.png:
      V0: Red/white draped keffiyeh + khaki field shirt + dark AK chest rig
      V1: Black/white draped keffiyeh + charcoal civilian jacket + tan chest rig
      V2: Tactical patrol cap + bare head/beard + tan neck scarf + olive fatigues
      V3: Black knit balaclava + charcoal/brown jacket + coyote chest rig
  - Exact UE unit scale (global_scale=0.01, apply_unit_scale=False -> ~91-94 cm half-height!)
  - 3 LOD FBXs per soldier: LOD0 (~16-18k), LOD1 (~50%), LOD2 (~20%)
"""
import math
import os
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


def make_pbr_mat(name, base_rgba, tex_prefix=None, metallic=0.0, roughness=0.80, normal_str=0.80):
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
    arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    body = next(o for o in bpy.data.objects if o.type == "MESH")
    empties = [o for o in bpy.data.objects if o.type == "EMPTY"]
    body_mat = body.matrix_world.copy()
    body.parent = None
    body.matrix_world = Matrix.Identity(4)
    body.data.transform(body_mat)
    body.data.update()
    while len(body.data.uv_layers) > 0:
        body.data.uv_layers.remove(body.data.uv_layers[0])
    body.data.uv_layers.new(name="UVMap")
    body.parent = arm
    body.matrix_parent_inverse = Matrix.Identity(4)
    for e in empties:
        bpy.data.objects.remove(e, do_unlink=True)
    body.data.materials.clear()
    return arm, body


def decimate_obj(obj, target_tris):
    cur_tris = sum(len(p.vertices) - 2 for p in obj.data.polygons)
    if cur_tris <= target_tris:
        return cur_tris
    mod = obj.modifiers.new("Decim", "DECIMATE")
    mod.ratio = max(0.05, float(target_tris) / float(cur_tris))
    mod.use_collapse_triangulate = True
    bpy.context.view_layer.objects.active = obj
    bpy.ops.object.modifier_apply(modifier=mod.name)
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def is_hand_bone(bn):
    return bn in ("hand_l", "hand_r") or any(k in bn for k in ("metacarpal", "thumb", "index", "middle", "ring", "pinky"))


def sculpt_uniform_body(body, looseness=1.08):
    mesh = body.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    dvert_lay = bm.verts.layers.deform.verify()
    vg_names = [vg.name for vg in body.vertex_groups]
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.008)
    bm.verts.ensure_lookup_table()
    bm.normal_update()

    def dom_bone(vert):
        d = vert[dvert_lay]
        if not d:
            return ""
        best_g = max(d.items(), key=lambda kv: kv[1])[0]
        return vg_names[best_g] if 0 <= best_g < len(vg_names) else ""

    dom_bones = [dom_bone(v) for v in bm.verts]
    smooth_vs = [v for i, v in enumerate(bm.verts) if not is_hand_bone(dom_bones[i]) and 0.16 < v.co.z < 1.50]
    if smooth_vs:
        bmesh.ops.smooth_vert(bm, verts=smooth_vs, factor=0.45, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bmesh.ops.smooth_vert(bm, verts=smooth_vs, factor=0.45, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bm.normal_update()

    orig_co = [v.co.copy() for v in bm.verts]
    orig_nrm = [v.normal.copy() for v in bm.verts]
    for i, v in enumerate(bm.verts):
        p, n, bn = orig_co[i], orig_nrm[i], dom_bones[i]
        x, y, z = p.x, p.y, p.z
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
                v.co = p + n * (0.008 + math.sin(t * math.pi) * 0.012)
        elif z < 0.99:
            inf = 0.015 * looseness + (0.009 * looseness if 0.56 < z < 0.94 else 0.0)
            f_knee = math.exp(-((z - 0.50) / 0.085) ** 2)
            f_hip = math.exp(-((z - 0.85) / 0.09) ** 2)
            wr = 0.0045 * math.sin(z * 58.0 + x * 22.0 + y * 14.0) * (0.45 + 0.85 * f_knee + 0.65 * f_hip) + 0.0028 * noise.noise(p * 16.0)
            v.co = p + n * (inf + wr)
        elif z < 1.50:
            if "arm" in bn or "clavicle" in bn:
                f_elb = math.exp(-((abs(x) - 0.35) / 0.065) ** 2)
                wr = 0.0038 * math.sin(x * 72.0 + z * 26.0) * (0.5 + 0.9 * f_elb) + 0.0022 * noise.noise(p * 18.0)
                v.co = p + n * (0.013 * looseness + wr)
            else:
                waist = 0.022 * math.exp(-((z - 1.07) / 0.11) ** 2)
                hem = 0.012 * math.exp(-((z - 1.00) / 0.045) ** 2)
                wr = 0.0034 * math.sin(z * 50.0 + x * 16.0) + 0.0026 * noise.noise(p * 13.0)
                v.co = p + n * (0.015 * looseness + waist + hem + wr)
        elif z < 1.555 and math.hypot(x, y + 0.01) > 0.055:
            v.co = p + n * 0.010

    # Slot 0 = Top/Blouse, Slot 1 = Trousers, Slot 2 = Boots/Gloves, Slot 3 = Neck skin
    to_del = []
    for f in bm.faces:
        c = f.calc_center_median()
        bns = [dom_bones[v.index] for v in f.verts]
        if any(bn == "head" for bn in bns) and c.z > 1.552:
            to_del.append(f)
            continue
        if any(is_hand_bone(bn) for bn in bns) or c.z < 0.225:
            f.material_index = 2
        elif c.z >= 1.535:
            f.material_index = 3
        elif c.z >= 0.99:
            f.material_index = 0
        else:
            f.material_index = 1
        f.smooth = True
    if to_del:
        bmesh.ops.delete(bm, geom=to_del, context="FACES")

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def add_rounded_box(bm, center, size, rot_euler=(0, 0, 0), bevel=0.010, segs=3, mat_idx=0):
    geom = bmesh.ops.create_cube(bm, size=1.0)
    verts = geom["verts"]
    xform = Matrix.Translation(center) @ Euler(rot_euler, "XYZ").to_matrix().to_4x4() @ Matrix.Diagonal((size[0], size[1], size[2], 1.0))
    bmesh.ops.transform(bm, matrix=xform, verts=verts)
    edges = list({e for v in verts for e in v.link_edges})
    for f in {f for v in verts for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    if bevel > 0.0:
        res = bmesh.ops.bevel(bm, geom=edges, offset=bevel, segments=segs, affect="EDGES", clamp_overlap=True)
        for f in res.get("faces", []):
            f.material_index = mat_idx
            f.smooth = True
    return verts


def add_cyl(bm, p0, p1, r0, r1=None, segs=16, mat_idx=0):
    if r1 is None:
        r1 = r0
    v0, v1 = Vector(p0), Vector(p1)
    d = v1 - v0
    if d.length < 1e-5:
        return []
    q = Vector((0, 0, 1)).rotation_difference(d.normalized())
    g = bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=True, segments=segs, radius1=r0, radius2=r1, depth=d.length)
    bmesh.ops.transform(bm, matrix=Matrix.Translation(0.5 * (v0 + v1)) @ q.to_matrix().to_4x4(), verts=g["verts"])
    for f in {f for v in g["verts"] for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    return g["verts"]


def finish_part(name, bm, mats, arm, weights_fn):
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bmesh.ops.triangulate(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    for p in mesh.polygons:
        p.use_smooth = True
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    for m in mats:
        obj.data.materials.append(m)
    obj.parent = arm
    mod = obj.modifiers.new("Armature", "ARMATURE")
    mod.object = arm
    weights_fn(obj)
    return obj


def build_head(arm, mat_skin, mat_dark, mat_eyes, head_pos, has_beard=False, has_shades=False):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=26, v_segments=20, radius=1.0)
    hc = Vector((head_pos.x, head_pos.y - 0.008, head_pos.z + 0.068))
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        x, y, z = sx * 0.082, sy * 0.098, sz * 0.112
        if sz < 0.0:
            jt = abs(sz)
            x *= (1.0 - 0.34 * jt * jt)
            if sy < 0.0:
                y -= 0.015 * math.exp(-((sz + 0.72) / 0.28) ** 2) * math.exp(-(sx / 0.42) ** 2)
            else:
                y *= (1.0 - 0.38 * jt)
        if sy < -0.25:
            brow = math.exp(-((sz - 0.18) / 0.085) ** 2) * math.exp(-(sx / 0.68) ** 2)
            y -= 0.014 * brow
            eye_l = math.exp(-((sx - 0.34) / 0.18) ** 2) * math.exp(-((sz - 0.03) / 0.10) ** 2)
            eye_r = math.exp(-((sx + 0.34) / 0.18) ** 2) * math.exp(-((sz - 0.03) / 0.10) ** 2)
            y += 0.018 * (eye_l + eye_r)
            nose = math.exp(-(sx / 0.14) ** 2) * math.exp(-((sz + 0.09) / 0.22) ** 2)
            y -= 0.028 * nose * (1.0 + 0.45 * max(0.0, -sz))
            lips = math.exp(-(sx / 0.26) ** 2) * math.exp(-((sz + 0.48) / 0.085) ** 2)
            y -= 0.009 * lips
        v.co = hc + Vector((x, y, z))
    for side in (-1.0, 1.0):
        g = bmesh.ops.create_uvsphere(bm, u_segments=8, v_segments=6, radius=1.0)
        bmesh.ops.transform(bm, matrix=Matrix.Translation(hc + Vector((side * 0.082, 0.010, -0.005))) @ Matrix.Diagonal((0.012, 0.018, 0.030, 1.0)), verts=g["verts"])
    # Solid neck bridge
    add_cyl(bm, hc + Vector((0.0, 0.006, -0.215)), hc + Vector((0.0, 0.002, -0.055)), 0.064, 0.056, segs=18, mat_idx=0)
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True

    if has_beard:
        g = bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=1.0)
        for v in g["verts"]:
            v.co = hc + Vector((v.co.x * 0.068, v.co.y * 0.058 - 0.036, v.co.z * 0.044 - 0.064))
        for f in {f for v in g["verts"] for f in v.link_faces}:
            f.material_index = 1
            f.smooth = True
    if has_shades:
        add_rounded_box(bm, hc + Vector((0.0, -0.104, 0.008)), (0.136, 0.022, 0.028), rot_euler=(0.06, 0, 0), bevel=0.007, segs=3, mat_idx=2)
        for side in (-1.0, 1.0):
            add_cyl(bm, hc + Vector((side * 0.060, -0.072, 0.012)), hc + Vector((side * 0.086, 0.012, 0.016)), 0.004, 0.003, segs=8, mat_idx=2)
    else:
        for side in (-1.0, 1.0):
            g = bmesh.ops.create_uvsphere(bm, u_segments=10, v_segments=8, radius=0.007)
            bmesh.ops.transform(bm, matrix=Matrix.Translation(hc + Vector((side * 0.028, -0.081, 0.006))) @ Matrix.Diagonal((1.2, 0.7, 0.65, 1.0)), verts=g["verts"])
            for f in {f for v in g["verts"] for f in v.link_faces}:
                f.material_index = 2
                f.smooth = True

    def w_head(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        for i, v in enumerate(obj.data.vertices):
            dz = v.co.z - (hc.z - 0.12)
            if dz >= 0.03:
                vh.add([i], 1.0, "REPLACE")
            elif dz >= -0.05:
                t = (dz + 0.05) / 0.08
                vh.add([i], t, "REPLACE")
                vn.add([i], 1.0 - t, "REPLACE")
            else:
                vn.add([i], 1.0, "REPLACE")

    return finish_part("Head", bm, [mat_skin, mat_dark, mat_eyes], arm, w_head), hc


def build_draped_keffiyeh(arm, mat_kef, mat_agal, hc):
    """Natural draped triangular keffiyeh / shemagh covering head, back & shoulders (zero orange cylinder!)."""
    bm = bmesh.new()
    # 1. Soft low-profile draped cloth hood + flared triangular shoulder mantle
    grid_u, grid_v = 28, 22
    verts_grid = []
    for iv in range(grid_v + 1):
        tv = iv / grid_v  # 0 = top crown, 1 = shoulder bottom edge
        row = []
        for iu in range(grid_u):
            tu = iu / grid_u
            ang = tu * 2.0 * math.pi  # 0 = +X, pi/2 = +Y (back), -pi/2 = -Y (front)
            sin_a = math.sin(ang)
            cos_a = math.cos(ang)
            # Open front window over eyes/nose/mouth (front is sin_a < -0.52 and mid height)
            is_back = 0.5 + 0.5 * sin_a  # 0 = front, 1 = back
            # Low cloth crown curving cleanly down into flaring triangular shoulder cape!
            if tv < 0.38:
                t = tv / 0.38
                r_x = 0.015 + 0.098 * math.sin(t * math.pi * 0.5)
                r_y = 0.015 + 0.114 * math.sin(t * math.pi * 0.5)
                z = 0.112 - 0.075 * (1.0 - math.cos(t * math.pi * 0.5))
            else:
                t = (tv - 0.38) / 0.62
                # Front dips gently onto upper chest only if scarf; sides flare onto shoulders; back drops to a triangular V!
                # Softly tuck front edge inward along neck/jaw so it drapes naturally instead of flaring stiffly forward
                front_tuck = 1.0 - 0.18 * max(0.0, 0.45 - is_back)
                cape_flare = (1.0 + t * (0.18 + 0.88 * (abs(cos_a) ** 1.4))) * front_tuck
                r_x = 0.110 * cape_flare
                r_y = 0.124 * (1.0 + t * (0.04 + 0.68 * (is_back ** 1.3))) * front_tuck
                drop = t * (0.15 + 0.25 * (is_back ** 1.4) * (1.0 - 0.40 * (cos_a ** 2)))
                z = 0.037 - drop
            # Organic cloth drape folds (waves along fabric flow)
            fold = 0.008 * math.sin(ang * 7.0 + tv * 4.5) * tv + 0.005 * math.cos(ang * 11.0) * (tv ** 1.2)
            x = cos_a * (r_x + fold)
            y = sin_a * (r_y + fold)
            row.append(bm.verts.new(hc + Vector((x, y, z))))
        verts_grid.append(row)

    for iv in range(grid_v):
        for iu in range(grid_u):
            iun = (iu + 1) % grid_u
            a, b, c, d = verts_grid[iv][iu], verts_grid[iv][iun], verts_grid[iv + 1][iun], verts_grid[iv + 1][iu]
            center = (a.co + b.co + c.co + d.co) * 0.25 - hc
            # Open clean face window on front (-Y)
            if center.y < -0.055 and -0.105 < center.z < 0.048 and abs(center.x) < 0.072:
                continue
            f = bm.faces.new((a, b, c, d))
            f.material_index = 0
            f.smooth = True

    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.007)
    # 2. Classic thin black double Agal cord seated low over the brow
    for z_off in (0.068, 0.082):
        for i in range(28):
            a0 = (i / 28.0) * 2.0 * math.pi
            a1 = ((i + 1) / 28.0) * 2.0 * math.pi
            p0 = hc + Vector((math.cos(a0) * 0.106, math.sin(a0) * 0.120 + 0.002, z_off))
            p1 = hc + Vector((math.cos(a1) * 0.106, math.sin(a1) * 0.120 + 0.002, z_off))
            add_cyl(bm, p0, p1, 0.0075, 0.0075, segs=6, mat_idx=1)

    def w_kef(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        vs = obj.vertex_groups.new(name="spine_05")
        for i, v in enumerate(obj.data.vertices):
            dz = v.co.z - (hc.z - 0.08)
            if dz > 0.05:
                vh.add([i], 1.0, "REPLACE")
            elif dz > -0.06:
                t = (dz + 0.06) / 0.11
                vh.add([i], t, "REPLACE")
                vn.add([i], 1.0 - t, "REPLACE")
            else:
                vs.add([i], 0.85, "REPLACE")
                vn.add([i], 0.15, "REPLACE")

    return finish_part("Keffiyeh", bm, [mat_kef, mat_agal], arm, w_kef)


def build_patrol_cap_and_scarf(arm, mat_cap, mat_scarf, mat_hair, hc):
    """Low-profile tactical baseball/patrol cap + short hair + loose tan neck shemagh wrap."""
    bm = bmesh.new()
    # Hair back/sides beneath cap
    g = bmesh.ops.create_uvsphere(bm, u_segments=18, v_segments=12, radius=1.0)
    bmesh.ops.transform(bm, matrix=Matrix.Translation(hc + Vector((0, 0.015, 0.010))) @ Matrix.Diagonal((0.088, 0.102, 0.095, 1.0)), verts=g["verts"])
    for f in {f for v in g["verts"] for f in v.link_faces}:
        f.material_index = 2
        f.smooth = True
    # Cap dome
    g2 = bmesh.ops.create_uvsphere(bm, u_segments=22, v_segments=12, radius=1.0)
    del_vs = [v for v in g2["verts"] if v.co.z < 0.08]
    for v in g2["verts"]:
        v.co = hc + Vector((v.co.x * 0.094, v.co.y * 0.110, v.co.z * 0.088 + 0.036))
    bmesh.ops.delete(bm, geom=del_vs, context="VERTS")
    for f in {f for v in g2["verts"] if v.is_valid for f in v.link_faces}:
        f.material_index = 0
        f.smooth = True
    # Curved cap brim forward (-Y)
    add_rounded_box(bm, hc + Vector((0.0, -0.122, 0.042)), (0.132, 0.082, 0.012), rot_euler=(0.14, 0, 0), bevel=0.005, segs=3, mat_idx=0)
    # Loose wrapped tan neck scarf resting around collar
    add_cyl(bm, hc + Vector((0, 0.004, -0.185)), hc + Vector((0, 0.004, -0.110)), 0.104, 0.092, segs=22, mat_idx=1)

    def w_cap(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        for i, v in enumerate(obj.data.vertices):
            (vn if v.co.z < hc.z - 0.09 else vh).add([i], 1.0, "REPLACE")

    return finish_part("CapAndScarf", bm, [mat_cap, mat_scarf, mat_hair], arm, w_cap)


def build_balaclava(arm, mat_bala, hc):
    """Form-fitting knit balaclava covering skull/jaw/neck with crisp eye-window opening."""
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=26, v_segments=20, radius=1.0)
    to_del = []
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        # Clean eye-slit opening over upper face
        if sy < -0.50 and -0.05 < sz < 0.24 and abs(sx) < 0.62:
            to_del.append(v)
            continue
        v.co = hc + Vector((sx * 0.094, sy * 0.114, sz * 0.118))  # Slightly deeper over nose bridge so skin doesn't split eye-slit
    bmesh.ops.delete(bm, geom=to_del, context="VERTS")
    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.006)
    add_cyl(bm, hc + Vector((0, 0.006, -0.215)), hc + Vector((0, 0.002, -0.080)), 0.072, 0.068, segs=18, mat_idx=0)

    def w_b(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        for i, v in enumerate(obj.data.vertices):
            (vn if v.co.z < hc.z - 0.09 else vh).add([i], 1.0, "REPLACE")

    return finish_part("Balaclava", bm, [mat_bala], arm, w_b)


def build_us_helmet(arm, mat_cover, mat_gear, mat_lens, hc):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=28, v_segments=18, radius=1.0)
    to_del = []
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        cut_z = -0.10
        if sy < -0.25:
            cut_z = 0.24
        elif abs(sx) > 0.72 and -0.35 < sy < 0.35:
            cut_z = 0.14
        elif sy >= 0.35:
            cut_z = -0.30
        if sz < cut_z:
            to_del.append(v)
            continue
        et = max(0.0, 1.0 - (sz - cut_z) * 5.0)
        v.co = hc + Vector((sx * 0.106 * (1.0 + 0.04 * et), sy * 0.124 * (1.0 + 0.04 * et), sz * 0.116 + 0.020))
    bmesh.ops.delete(bm, geom=to_del, context="VERTS")
    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.011)
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.068)), (0.046, 0.018, 0.046), rot_euler=(-0.22, 0, 0), bevel=0.006, segs=3, mat_idx=1)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, hc + Vector((side * 0.106, -0.010, 0.042)), (0.014, 0.112, 0.022), rot_euler=(0.12, 0, side * 0.12), bevel=0.004, segs=2, mat_idx=1)
        add_rounded_box(bm, hc + Vector((side * 0.098, 0.008, -0.004)), (0.032, 0.056, 0.072), bevel=0.010, segs=3, mat_idx=1)
    add_cyl(bm, hc + Vector((-0.100, -0.018, -0.022)), hc + Vector((-0.038, -0.098, -0.048)), 0.005, 0.004, segs=8, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, 0.122, 0.012)), (0.092, 0.032, 0.058), bevel=0.009, segs=3, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, -0.112, 0.056)), (0.148, 0.038, 0.044), rot_euler=(-0.28, 0, 0), bevel=0.010, segs=3, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.058)), (0.132, 0.018, 0.030), rot_euler=(-0.28, 0, 0), bevel=0.006, segs=3, mat_idx=2)
    for side in (-1.0, 1.0):
        add_cyl(bm, hc + Vector((side * 0.092, 0.004, -0.005)), hc + Vector((side * 0.042, -0.068, -0.096)), 0.006, 0.006, segs=8, mat_idx=1)
    add_cyl(bm, hc + Vector((-0.042, -0.068, -0.096)), hc + Vector((0.042, -0.068, -0.096)), 0.008, 0.008, segs=8, mat_idx=1)

    def w_h(obj):
        vg = obj.vertex_groups.new(name="head")
        vg.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")

    return finish_part("US_Helmet", bm, [mat_cover, mat_gear, mat_lens], arm, w_h)


def build_us_gear(arm, mat_gear, mat_boots):
    bm = bmesh.new()
    # Smooth high-bevel curved plate carrier (segs=3 eliminates blocky voxel edges!)
    add_rounded_box(bm, (0.0, -0.148, 1.245), (0.295, 0.072, 0.340), rot_euler=(0.06, 0, 0), bevel=0.024, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, 0.132, 1.255), (0.295, 0.072, 0.340), rot_euler=(-0.05, 0, 0), bevel=0.024, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, 0.190, 1.265), (0.235, 0.092, 0.295), bevel=0.026, segs=3, mat_idx=0)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.118, -0.010, 1.445), (0.078, 0.238, 0.036), rot_euler=(0.0, side * 0.12, 0), bevel=0.013, segs=3, mat_idx=0)
        add_rounded_box(bm, (side * 0.172, -0.012, 1.155), (0.050, 0.245, 0.145), bevel=0.016, segs=3, mat_idx=0)
    for mx in (-0.092, 0.0, 0.092):
        add_rounded_box(bm, (mx, -0.196, 1.155), (0.078, 0.052, 0.148), bevel=0.014, segs=3, mat_idx=0)
        add_rounded_box(bm, (mx, -0.199, 1.224), (0.080, 0.054, 0.034), bevel=0.010, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.192, 1.325), (0.148, 0.036, 0.086), bevel=0.011, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.132, -0.174, 1.235), (0.058, 0.054, 0.142), bevel=0.012, segs=3, mat_idx=0)
    add_cyl(bm, (0.136, -0.176, 1.305), (0.132, -0.145, 1.545), 0.0045, 0.0025, segs=8, mat_idx=1)
    add_rounded_box(bm, (-0.198, -0.025, 1.148), (0.064, 0.118, 0.118), bevel=0.016, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.022, 0.992), (0.405, 0.285, 0.068), bevel=0.020, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.168, 0.992), (0.068, 0.026, 0.052), bevel=0.008, segs=3, mat_idx=1)
    add_rounded_box(bm, (0.135, 0.115, 0.945), (0.125, 0.068, 0.165), bevel=0.018, segs=3, mat_idx=0)
    add_rounded_box(bm, (-0.212, -0.032, 0.785), (0.052, 0.098, 0.185), bevel=0.014, segs=3, mat_idx=1)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.122, -0.104, 0.508), (0.108, 0.056, 0.136), bevel=0.022, segs=3, mat_idx=1)
        add_rounded_box(bm, (side * 0.122, -0.035, 0.508), (0.138, 0.136, 0.036), bevel=0.010, segs=3, mat_idx=0)

    def w_g(obj):
        vs3 = obj.vertex_groups.new(name="spine_03")
        vp = obj.vertex_groups.new(name="pelvis")
        vtr = obj.vertex_groups.new(name="thigh_r")
        vcl = obj.vertex_groups.new(name="calf_l")
        vcr = obj.vertex_groups.new(name="calf_r")
        for i, v in enumerate(obj.data.vertices):
            p = v.co
            if p.z < 0.62:
                (vcl if p.x > 0 else vcr).add([i], 1.0, "REPLACE")
            elif p.z < 0.89 and p.x < -0.10:
                vtr.add([i], 1.0, "REPLACE")
            elif p.z < 1.05:
                vp.add([i], 1.0, "REPLACE")
            else:
                vs3.add([i], 1.0, "REPLACE")

    return finish_part("US_Gear", bm, [mat_gear, mat_boots], arm, w_g)


def build_opfor_rig(arm, mat_gear):
    bm = bmesh.new()
    add_rounded_box(bm, (0.0, -0.148, 1.195), (0.285, 0.048, 0.185), rot_euler=(0.06, 0, 0), bevel=0.016, segs=3, mat_idx=0)
    for mx in (-0.105, -0.036, 0.036, 0.105):
        add_rounded_box(bm, (mx, -0.182, 1.185), (0.056, 0.048, 0.175), rot_euler=(0.08, 0, 0), bevel=0.014, segs=3, mat_idx=0)
        add_rounded_box(bm, (mx, -0.186, 1.268), (0.058, 0.050, 0.038), bevel=0.010, segs=3, mat_idx=0)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.165, -0.125, 1.165), (0.056, 0.068, 0.118), bevel=0.016, segs=3, mat_idx=0)
        add_rounded_box(bm, (side * 0.106, -0.015, 1.448), (0.054, 0.268, 0.024), bevel=0.008, segs=3, mat_idx=0)
        add_cyl(bm, (side * 0.106, -0.152, 1.432), (side * 0.102, -0.180, 1.245), 0.018, 0.018, segs=8, mat_idx=0)
        add_cyl(bm, (side * 0.106, 0.125, 1.435), (-side * 0.098, 0.158, 1.015), 0.020, 0.018, segs=8, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.022, 0.992), (0.415, 0.295, 0.060), bevel=0.018, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.165, 0.052, 0.955), (0.078, 0.108, 0.145), bevel=0.020, segs=3, mat_idx=0)
    add_rounded_box(bm, (-0.172, 0.042, 0.958), (0.068, 0.095, 0.128), bevel=0.018, segs=3, mat_idx=0)

    def w_r(obj):
        vs3 = obj.vertex_groups.new(name="spine_03")
        vp = obj.vertex_groups.new(name="pelvis")
        for i, v in enumerate(obj.data.vertices):
            (vp if v.co.z < 1.06 else vs3).add([i], 1.0, "REPLACE")

    return finish_part("OPFOR_Rig", bm, [mat_gear], arm, w_r)


def build_pockets_cuffs(arm, mat_top, mat_pants, mat_boots):
    bm = bmesh.new()
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.190, -0.015, 0.725), (0.044, 0.142, 0.172), bevel=0.014, segs=3, mat_idx=1)
        add_rounded_box(bm, (side * 0.194, -0.015, 0.800), (0.046, 0.146, 0.036), bevel=0.010, segs=3, mat_idx=1)
        add_rounded_box(bm, (side * 0.258, 0.012, 1.330), (0.034, 0.086, 0.104), rot_euler=(0, side * 0.62, 0), bevel=0.011, segs=3, mat_idx=0)
        add_cyl(bm, (side * 0.140, 0.004, 0.212), (side * 0.140, 0.004, 0.246), 0.068, 0.072, segs=18, mat_idx=1)
        add_cyl(bm, (side * 0.140, 0.004, 0.196), (side * 0.140, 0.004, 0.218), 0.062, 0.066, segs=18, mat_idx=2)

    def w_p(obj):
        vtl = obj.vertex_groups.new(name="thigh_l")
        vtr = obj.vertex_groups.new(name="thigh_r")
        vul = obj.vertex_groups.new(name="upperarm_l")
        vur = obj.vertex_groups.new(name="upperarm_r")
        vcl = obj.vertex_groups.new(name="calf_l")
        vcr = obj.vertex_groups.new(name="calf_r")
        for i, v in enumerate(obj.data.vertices):
            p = v.co
            if p.z > 1.1:
                (vul if p.x > 0 else vur).add([i], 1.0, "REPLACE")
            elif p.z < 0.35:
                (vcl if p.x > 0 else vcr).add([i], 1.0, "REPLACE")
            else:
                (vtl if p.x > 0 else vtr).add([i], 1.0, "REPLACE")

    return finish_part("Pockets", bm, [mat_top, mat_pants, mat_boots], arm, w_p)


def auto_box_uv(obj, scale=1.35):
    mesh = obj.data
    while len(mesh.uv_layers) > 1:
        mesh.uv_layers.remove(mesh.uv_layers[-1])
    if not mesh.uv_layers:
        mesh.uv_layers.new(name="UVMap")
    else:
        mesh.uv_layers[0].name = "UVMap"
    uv_lay = mesh.uv_layers[0].data
    for poly in mesh.polygons:
        n = poly.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for li in poly.loop_indices:
            v = mesh.vertices[mesh.loops[li].vertex_index].co
            if ax >= ay and ax >= az:
                uv_lay[li].uv = (v.y * scale + 0.5, v.z * scale + 0.5)
            elif ay >= ax and ay >= az:
                uv_lay[li].uv = (v.x * scale + 0.5, v.z * scale + 0.5)
            else:
                uv_lay[li].uv = (v.x * scale + 0.5, v.y * scale + 0.5)


def render_preview(tag, back=False):
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 560
    scene.render.resolution_y = 700
    world = bpy.data.worlds.new("PrevW")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.40, 0.37, 0.32, 1.0)
    sd = bpy.data.lights.new("Sun", "SUN")
    sd.energy = 3.0
    sun = bpy.data.objects.new("Sun", sd)
    sun.rotation_euler = Euler((math.radians(52), math.radians(-18), math.radians(32)), "XYZ")
    bpy.context.collection.objects.link(sun)
    cd = bpy.data.cameras.new("Cam")
    cd.lens = 50.0
    cam = bpy.data.objects.new("Cam", cd)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    views = [("quarter", Vector((-1.95, -2.25, 1.25)))]
    if back:
        views.append(("back", Vector((0.85, 2.55, 1.32))))
    for vn, loc in views:
        cam.location = loc
        cam.rotation_euler = (Vector((0, 0, 0.96)) - loc).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(PREV_DIR, f"v2_{tag}_{vn}.png")
        bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam, do_unlink=True)
    bpy.data.objects.remove(sun, do_unlink=True)


def export_lods(arm, body, name):
    # Scale mesh 100x to match Manny armature cm space, then export with global_scale=0.01, apply_unit_scale=False
    # so UE receives EXACT 1.83 m (extent.z ~= 91-94 cm) with 1:1 bone bind pose!
    body.parent = None
    body.matrix_world = Matrix.Identity(4)
    body.data.transform(Matrix.Scale(100.0, 4))
    body.data.update()
    body.parent = arm
    body.matrix_parent_inverse = Matrix.Identity(4)
    arm.scale = (1.0, 1.0, 1.0)

    lod0_tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
    print(f"[SOL2] {name} LOD0={lod0_tris} tris z=[{min(v.co.z for v in body.data.vertices):.1f},{max(v.co.z for v in body.data.vertices):.1f}] pelv={arm.data.bones['pelvis'].head_local.z:.1f}")

    def do_export(obj, out_name):
        bpy.ops.object.select_all(action="DESELECT")
        arm.select_set(True)
        obj.select_set(True)
        bpy.context.view_layer.objects.active = arm
        path = os.path.join(EXPORT_DIR, out_name)
        bpy.ops.export_scene.fbx(
            filepath=path,
            use_selection=True,
            object_types={"ARMATURE", "MESH"},
            add_leaf_bones=False,
            use_armature_deform_only=False,
            bake_anim=False,
            mesh_smooth_type="FACE",
            axis_forward="-Y",
            axis_up="Z",
            global_scale=0.01,
            apply_unit_scale=False,
            apply_scale_options="FBX_SCALE_NONE",
        )
        print(f"[SOL2] Exported {out_name} ({os.path.getsize(path)} bytes)")

    do_export(body, f"{name}.fbx")

    # LOD1 (~50%) and LOD2 (~20%) copies
    for lod_idx, ratio in ((1, 0.50), (2, 0.20)):
        dup = body.copy()
        dup.data = body.data.copy()
        bpy.context.collection.objects.link(dup)
        dup.parent = arm
        target = max(2000, int(lod0_tris * ratio))
        got = decimate_obj(dup, target)
        print(f"[SOL2] {name} LOD{lod_idx}={got} tris")
        do_export(dup, f"{name}_LOD{lod_idx}.fbx")
        bpy.data.objects.remove(dup, do_unlink=True)


def build_variant(name, top_tex, pants_tex, gear_tex, headgear_kind, preview_back=False):
    clear_scene()
    arm, body = import_manny()
    hb = arm.data.bones.get("head")
    head_pos = arm.matrix_world @ hb.head_local if hb else Vector((0, -0.007, 1.626))

    m_top = make_pbr_mat("Mat_Inf_Top", (0.4, 0.36, 0.28, 1), top_tex, roughness=0.89)
    m_pants = make_pbr_mat("Mat_Inf_Pants", (0.35, 0.32, 0.24, 1), pants_tex, roughness=0.90)
    m_gear = make_pbr_mat("Mat_Inf_Gear", (0.32, 0.28, 0.22, 1), gear_tex, roughness=0.82)
    m_boots = make_pbr_mat("Mat_Inf_BootsGloves", (0.28, 0.22, 0.16, 1), "T_Sol_BootsGloves", roughness=0.83)
    m_skin = make_pbr_mat("Mat_Inf_Skin", (0.48, 0.38, 0.31, 1), "T_Sol_Skin", roughness=0.64)
    m_dark = make_pbr_mat("Mat_Inf_HairBeard", (0.08, 0.07, 0.06, 1), roughness=0.88)
    m_eyes = make_pbr_mat("Mat_Inf_Eyes", (0.05, 0.04, 0.03, 1), roughness=0.18)
    m_lens = make_pbr_mat("Mat_Inf_Lens", (0.05, 0.07, 0.06, 1), metallic=0.65, roughness=0.14)

    decimate_obj(body, 14500)
    sculpt_uniform_body(body, looseness=1.06 if headgear_kind == "us_helmet" else 1.20)
    body.data.materials.append(m_top)
    body.data.materials.append(m_pants)
    body.data.materials.append(m_boots)
    body.data.materials.append(m_skin)

    head_obj, hc = build_head(
        arm, m_skin, m_dark, m_eyes, head_pos,
        has_beard=(headgear_kind in ("kef_red", "kef_black", "cap_tan")),
        has_shades=(headgear_kind == "us_helmet"),
    )
    pockets = build_pockets_cuffs(arm, m_top, m_pants, m_boots)
    parts = [body, head_obj, pockets]

    if headgear_kind == "us_helmet":
        parts.append(build_us_helmet(arm, m_top, m_gear, m_lens, hc))
        parts.append(build_us_gear(arm, m_gear, m_boots))
    else:
        if headgear_kind == "kef_red":
            m_kef = make_pbr_mat("Mat_Inf_Headgear", (0.6, 0.3, 0.25, 1), "T_Sol_Keffiyeh_Red", roughness=0.92)
            parts.append(build_draped_keffiyeh(arm, m_kef, m_dark, hc))
        elif headgear_kind == "kef_black":
            m_kef = make_pbr_mat("Mat_Inf_Headgear", (0.4, 0.4, 0.38, 1), "T_Sol_Keffiyeh_Black", roughness=0.92)
            parts.append(build_draped_keffiyeh(arm, m_kef, m_dark, hc))
        elif headgear_kind == "cap_tan":
            m_scarf = make_pbr_mat("Mat_Inf_Headgear", (0.5, 0.44, 0.34, 1), "T_Sol_Keffiyeh_Tan", roughness=0.92)
            parts.append(build_patrol_cap_and_scarf(arm, m_gear, m_scarf, m_dark, hc))
        elif headgear_kind == "balaclava":
            m_bala = make_pbr_mat("Mat_Inf_Headgear", (0.12, 0.12, 0.11, 1), "T_Sol_Balaclava", roughness=0.93)
            parts.append(build_balaclava(arm, m_bala, hc))
        parts.append(build_opfor_rig(arm, m_gear))

    for p in parts:
        auto_box_uv(p, scale=1.35 if p is not body else 1.55)
        if p.name == "Keffiyeh":
            uv = p.data.uv_layers[0].data
            for poly in p.data.polygons:
                for li in poly.loop_indices:
                    uv[li].uv = (uv[li].uv[0] * 0.9, uv[li].uv[1] * 0.9)

    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = name

    render_preview(name.replace("SKM_Soldier_", "").lower(), back=preview_back)
    export_lods(arm, body, name)


if __name__ == "__main__":
    build_variant("SKM_Soldier_US",       "T_Sol_US_OCP",         "T_Sol_US_OCP",         "T_Sol_US_Gear",    "us_helmet", preview_back=False)
    build_variant("SKM_Soldier_OPFOR_V0", "T_Sol_OPFOR_Khaki",    "T_Sol_OPFOR_Uniform",  "T_Sol_OPFOR_Gear", "kef_red",   preview_back=True)
    build_variant("SKM_Soldier_OPFOR_V1", "T_Sol_OPFOR_Charcoal", "T_Sol_OPFOR_Uniform",  "T_Sol_US_Gear",    "kef_black", preview_back=False)
    build_variant("SKM_Soldier_OPFOR_V2", "T_Sol_OPFOR_Uniform",  "T_Sol_OPFOR_Khaki",    "T_Sol_OPFOR_Gear", "cap_tan",   preview_back=False)
    build_variant("SKM_Soldier_OPFOR_V3", "T_Sol_OPFOR_Charcoal", "T_Sol_OPFOR_Khaki",    "T_Sol_US_Gear",    "balaclava", preview_back=False)
    print("[SOL2] ALL 5 VARIANTS x 3 LODs COMPLETE!")
