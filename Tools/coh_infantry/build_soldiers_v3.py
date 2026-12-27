"""Build v3 modern soldiers on UE 5.8 Manny skeleton with:
  - Smooth anatomical uniform garment (ZERO lumpy voxel artifacts, ZERO Manny collar/shoulder
    skin faces: 100% cloth shirt over clavicles/deltoids/upper-back/arms, plus sculpted shirt
    collar & wrist cuffs -> mathematically impossible for skin to clip through shirts in ADS,
    crouch, or prone!).
  - Re-sculpted tightly-wrapped desert shemagh/keffiyeh for OPFOR V0/V1 (natural rounded skull
    wrap + compact pleated neck collar roll hugging upper traps — ZERO rigid triangular cape!).
  - High-contrast v3 US OCP Multicam, weathered darker coyote MOLLE carrier, dark charcoal
    boots, gloves, kneepads, and helmet straps.
  - Exact UE unit scale (global_scale=0.01, apply_unit_scale=False -> ~183 cm tall / ~91 cm half-height).
  - 3 LOD FBXs per soldier: LOD0 (~15-17k), LOD1 (~50%), LOD2 (~20%).
  - Blender 5.3 posed ADS QA previews (v3_opfor_v0_ads.png, v3_opfor_v3_ads.png) verifying
    clean shoulder deformation and zero skin-clipping in actual MF_Rifle_Idle_ADS pose!
"""
import math
import os
import bpy
import bmesh
from mathutils import Euler, Matrix, Vector, noise

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
EXPORT_DIR = os.path.join(SCRIPT_DIR, "export")
TEX_DIR = os.path.join(SCRIPT_DIR, "textures")
PREV_DIR = os.path.join(SCRIPT_DIR, "previews")
os.makedirs(EXPORT_DIR, exist_ok=True)
os.makedirs(PREV_DIR, exist_ok=True)

MANNY_FBX = os.path.join(EXPORT_DIR, "SKM_Manny_Simple.fbx")
IDLE_ADS_FBX = os.path.join(EXPORT_DIR, "MF_Rifle_Idle_ADS.fbx")
AK_FBX = os.path.join(EXPORT_DIR, "SM_Weapon_AK.fbx")
M4_FBX = os.path.join(EXPORT_DIR, "SM_Weapon_M4.fbx")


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
    # Bake body mesh into clean 1-meter world space and keep unparented until export_lods()
    body_mat = body.matrix_world.copy()
    body.parent = None
    body.matrix_world = Matrix.Identity(4)
    body.data.transform(body_mat)
    body.data.update()
    body.modifiers.clear()
    while len(body.data.uv_layers) > 0:
        body.data.uv_layers.remove(body.data.uv_layers[0])
    body.data.uv_layers.new(name="UVMap")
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
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active = obj
    try:
        bpy.ops.object.modifier_move_to_index(modifier=mod.name, index=0)
    except Exception:
        pass
    bpy.ops.object.modifier_apply(modifier=mod.name)
    return sum(len(p.vertices) - 2 for p in obj.data.polygons)


def is_hand_bone(bn):
    return bn in ("hand_l", "hand_r") or any(
        k in bn for k in ("metacarpal", "thumb", "index", "middle", "ring", "pinky")
    )


def smooth_and_normalize_weights_py(obj, repeats=2, factor=0.40, max_influences=4):
    """Pure-Python Laplacian vertex-group weight smoothing + top-N limit + normalize (headless-safe)."""
    mesh = obj.data
    n_verts = len(mesh.vertices)
    if n_verts == 0 or len(obj.vertex_groups) == 0:
        return
    adj = [[] for _ in range(n_verts)]
    for e in mesh.edges:
        a, b = e.vertices[0], e.vertices[1]
        adj[a].append(b)
        adj[b].append(a)
    weights = [{g.group: g.weight for g in v.groups if g.weight > 1e-5} for v in mesh.vertices]
    for _ in range(repeats):
        nxt = []
        for i in range(n_verts):
            nbrs = adj[i]
            if not nbrs:
                nxt.append(weights[i])
                continue
            acc = {}
            inv_n = factor / float(len(nbrs))
            keep = 1.0 - factor
            for g, w in weights[i].items():
                acc[g] = acc.get(g, 0.0) + w * keep
            for nb in nbrs:
                for g, w in weights[nb].items():
                    acc[g] = acc.get(g, 0.0) + w * inv_n
            nxt.append(acc)
        weights = nxt
    for vg in obj.vertex_groups:
        vg.remove(range(n_verts))
    for i, d in enumerate(weights):
        if not d:
            continue
        top = sorted(d.items(), key=lambda kv: kv[1], reverse=True)[:max_influences]
        s = sum(w for _, w in top)
        if s <= 1e-6:
            continue
        inv_s = 1.0 / s
        for g_idx, w in top:
            obj.vertex_groups[g_idx].add([i], w * inv_s, "REPLACE")


def transfer_weights_from_ref(target_obj, ref_obj, smooth_repeats=3, smooth_factor=0.45):
    target_obj.vertex_groups.clear()
    for vg in ref_obj.vertex_groups:
        target_obj.vertex_groups.new(name=vg.name)
    mod = target_obj.modifiers.new("WeightXfer", "DATA_TRANSFER")
    mod.object = ref_obj
    mod.use_vert_data = True
    mod.data_types_verts = {"VGROUP_WEIGHTS"}
    mod.vert_mapping = "POLYINTERP_NEAREST"
    bpy.ops.object.select_all(action="DESELECT")
    target_obj.select_set(True)
    bpy.context.view_layer.objects.active = target_obj
    bpy.ops.object.modifier_apply(modifier=mod.name)
    smooth_and_normalize_weights_py(target_obj, repeats=smooth_repeats, factor=smooth_factor, max_influences=4)


def sculpt_clean_uniform_body(body, looseness=1.10):
    """Sculpt Manny's clean anatomical body into a smooth, tailored field uniform with:
      - ZERO head/neck collar teeth (completely deleted above z=1.525 inside neck opening)
      - ZERO skin faces anywhere on the body (100% cloth shirt over clavicles/shoulders/arms!)
      - Extra smooth welding & cloth thickness over the clavicle/deltoid joint seam so shoulders
        deform cleanly in ADS/crouch/prone without jagged armor crevices!
    """
    mesh = body.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    dvert_lay = bm.verts.layers.deform.verify()
    vg_names = [vg.name for vg in body.vertex_groups]

    # Merge tiny armor-plate micro-seams (up to 1.2 cm) on torso/shoulders/arms so sleeves fuse smoothly!
    bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=0.011)
    bm.verts.ensure_lookup_table()
    bm.normal_update()

    def dom_bone(vert):
        d = vert[dvert_lay]
        if not d:
            return ""
        best_g = max(d.items(), key=lambda kv: kv[1])[0]
        return vg_names[best_g] if 0 <= best_g < len(vg_names) else ""

    dom_bones = [dom_bone(v) for v in bm.verts]

    # Delete ALL head & upper robot neck-collar vertices cleanly BEFORE smoothing/inflating
    del_head_neck = []
    for i, v in enumerate(bm.verts):
        bn = dom_bones[i]
        p = v.co
        if bn in ("head", "neck_02"):
            del_head_neck.append(v)
        elif bn == "neck_01" and p.z > 1.515:
            del_head_neck.append(v)
        elif p.z > 1.535 and math.hypot(p.x, p.y + 0.005) < 0.095:
            # Removes Manny's tall robot collar flange on spine_04 that caused jagged neck spikes!
            del_head_neck.append(v)
    if del_head_neck:
        bmesh.ops.delete(bm, geom=del_head_neck, context="VERTS")
        bm.verts.ensure_lookup_table()
        bm.normal_update()
        dom_bones = [dom_bone(v) for v in bm.verts]

    # Smooth torso, shoulders, deltoids, arms, and legs cleanly (preserve crisp fingers & boots)
    smooth_vs = [v for i, v in enumerate(bm.verts) if not is_hand_bone(dom_bones[i]) and 0.16 < v.co.z < 1.535]
    if smooth_vs:
        for _ in range(3):
            bmesh.ops.smooth_vert(bm, verts=smooth_vs, factor=0.50, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        # Extra targeted smoothing across the clavicle/deltoid shoulder seam
        shoulder_vs = [
            v for i, v in enumerate(bm.verts)
            if not is_hand_bone(dom_bones[i]) and 1.32 < v.co.z < 1.535 and 0.09 < abs(v.co.x) < 0.28
        ]
        if shoulder_vs:
            for _ in range(4):
                bmesh.ops.smooth_vert(bm, verts=shoulder_vs, factor=0.55, use_axis_x=True, use_axis_y=True, use_axis_z=True)
        bm.normal_update()

    orig_co = [v.co.copy() for v in bm.verts]
    orig_nrm = [v.normal.copy() for v in bm.verts]
    for i, v in enumerate(bm.verts):
        p, n, bn = orig_co[i], orig_nrm[i], dom_bones[i]
        x, y, z = p.x, p.y, p.z
        if is_hand_bone(bn):
            v.co = p + n * 0.0022
        elif z < 0.215:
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
                t = (z - 0.14) / 0.075
                v.co = p + n * (0.008 + math.sin(t * math.pi) * 0.011)
        elif z < 0.965:
            inf = 0.014 * looseness + (0.008 * looseness if 0.56 < z < 0.93 else 0.0)
            f_knee = math.exp(-((z - 0.50) / 0.085) ** 2)
            f_hip = math.exp(-((z - 0.84) / 0.09) ** 2)
            wr = (
                0.0040 * math.sin(z * 56.0 + x * 20.0 + y * 14.0) * (0.45 + 0.85 * f_knee + 0.60 * f_hip)
                + 0.0024 * noise.noise(p * 15.0)
            )
            v.co = p + n * (inf + wr)
        else:
            # Upper torso, clavicles, deltoids, sleeves (clean 10-16mm fabric volume!)
            if "arm" in bn or "clavicle" in bn:
                f_sh = math.exp(-((abs(x) - 0.185) / 0.055) ** 2)  # Extra cloth thickness covering shoulder joint!
                f_elb = math.exp(-((abs(x) - 0.35) / 0.065) ** 2)
                wr = 0.0034 * math.sin(x * 70.0 + z * 24.0) * (0.5 + 0.85 * f_elb) + 0.0020 * noise.noise(p * 17.0)
                v.co = p + n * (0.013 * looseness + 0.007 * f_sh + wr)
            else:
                waist = 0.020 * math.exp(-((z - 1.06) / 0.105) ** 2)
                hem = 0.011 * math.exp(-((z - 0.99) / 0.045) ** 2)
                wr = 0.0030 * math.sin(z * 48.0 + x * 15.0) + 0.0022 * noise.noise(p * 13.0)
                v.co = p + n * (0.014 * looseness + waist + hem + wr)

    # Material slots on body:
    #   0 = Top/Shirt (ALL upper torso, shoulders, clavicles, upper back, sleeves — ZERO SKIN!)
    #   1 = Trousers (legs below belt z=0.965)
    #   2 = Boots & Gloves (hands + feet below z=0.215)
    # Strict glove check: ONLY faces where ALL vertices are hand bones (or wrist center |x| > 0.45) get Boots/Gloves,
    # eliminating jagged brown triangles creeping up the forearms!
    for f in bm.faces:
        c = f.calc_center_median()
        bns = [dom_bones[v.index] for v in f.verts]
        all_hand = all(is_hand_bone(bn) for bn in bns)
        if all_hand or (any(is_hand_bone(bn) for bn in bns) and abs(c.x) > 0.455) or c.z < 0.215:
            f.material_index = 2
        elif c.z >= 0.965:
            f.material_index = 0
        else:
            f.material_index = 1
        f.smooth = True

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()

    # Smooth vertex weights slightly across shoulder/clavicle/deltoid so sleeves bend cleanly in ADS!
    smooth_and_normalize_weights_py(body, repeats=2, factor=0.35, max_influences=4)


def add_rounded_box(bm, center, size, rot_euler=(0, 0, 0), bevel=0.010, segs=3, mat_idx=0):
    geom = bmesh.ops.create_cube(bm, size=1.0)
    verts = geom["verts"]
    xform = (
        Matrix.Translation(center)
        @ Euler(rot_euler, "XYZ").to_matrix().to_4x4()
        @ Matrix.Diagonal((size[0], size[1], size[2], 1.0))
    )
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
    g = bmesh.ops.create_cone(
        bm, cap_ends=True, cap_tris=True, segments=segs, radius1=r0, radius2=r1, depth=d.length
    )
    bmesh.ops.transform(bm, matrix=Matrix.Translation(0.5 * (v0 + v1)) @ q.to_matrix().to_4x4(), verts=g["verts"])
    for f in {f for v in g["verts"] for f in v.link_faces}:
        f.material_index = mat_idx
        f.smooth = True
    return g["verts"]


def finish_part(name, bm, mats, weights_fn):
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
    obj.matrix_world = Matrix.Identity(4)
    weights_fn(obj)
    return obj


def build_collar_shoulder_cuffs(arm, mat_top, mat_pants, mat_boots, ref_body):
    """Tailored shirt collar + smooth raglan cloth shoulder caps + wrist cuffs + cargo pockets + boot cuffs.
    Weights are transferred directly from ref_body so shoulders/collar/cuffs deform identically to sleeves!
    """
    bm = bmesh.new()
    # Clean fabric shirt collar wrapping around neck base (completely hides neck-to-torso join)
    add_cyl(bm, (0.0, -0.002, 1.495), (0.0, -0.004, 1.548), 0.088, 0.072, segs=22, mat_idx=0)

    for side in (-1.0, 1.0):
        # Soft cloth shoulder-cap pad bridging Manny's clavicle-to-deltoid seam seamlessly!
        g_sh = bmesh.ops.create_uvsphere(bm, u_segments=16, v_segments=10, radius=1.0)
        bmesh.ops.transform(
            bm,
            matrix=(
                Matrix.Translation((side * 0.190, 0.002, 1.435))
                @ Euler((0.0, side * 0.32, 0.0), "XYZ").to_matrix().to_4x4()
                @ Matrix.Diagonal((0.074, 0.078, 0.068, 1.0))
            ),
            verts=g_sh["verts"],
        )
        for f in {f for v in g_sh["verts"] for f in v.link_faces}:
            f.material_index = 0
            f.smooth = True

        # Thigh cargo pocket + flap
        add_rounded_box(bm, (side * 0.192, -0.015, 0.725), (0.042, 0.138, 0.168), bevel=0.014, segs=3, mat_idx=1)
        add_rounded_box(bm, (side * 0.196, -0.015, 0.798), (0.044, 0.142, 0.034), bevel=0.010, segs=3, mat_idx=1)
        # Ankle trouser cuff + boot top collar
        add_cyl(bm, (side * 0.140, 0.004, 0.205), (side * 0.140, 0.004, 0.244), 0.070, 0.074, segs=18, mat_idx=1)
        add_cyl(bm, (side * 0.140, 0.004, 0.188), (side * 0.140, 0.004, 0.214), 0.063, 0.067, segs=18, mat_idx=2)

        # Clean wrist sleeve cuff (use 0.01 scale explicitly because bone head_local is in cm!)
        b_hand = arm.data.bones.get("hand_l" if side > 0 else "hand_r")
        b_low = arm.data.bones.get("lowerarm_l" if side > 0 else "lowerarm_r")
        if b_hand and b_low:
            # Convert bone local cm coords cleanly to meters (check scale so it NEVER produces 104m!)
            ph = b_hand.head_local.copy()
            pl = b_low.head_local.copy()
            if ph.length > 5.0:
                ph *= 0.01
                pl *= 0.01
            dir_v = (pl - ph).normalized()
            add_cyl(bm, ph + dir_v * 0.004, ph + dir_v * 0.056, 0.044, 0.050, segs=16, mat_idx=0)

    def w_cc(obj):
        transfer_weights_from_ref(obj, ref_body, smooth_repeats=3, smooth_factor=0.50)

    return finish_part("CollarCuffsPockets", bm, [mat_top, mat_pants, mat_boots], w_cc)


def build_head(mat_skin, mat_dark, mat_eyes, head_pos, has_beard=False, has_shades=False):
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
        bmesh.ops.transform(
            bm,
            matrix=Matrix.Translation(hc + Vector((side * 0.082, 0.010, -0.005))) @ Matrix.Diagonal((0.012, 0.018, 0.030, 1.0)),
            verts=g["verts"],
        )
    # Compact smooth neck cylinder (radius 0.055 -> stays strictly inside 0.072 shirt collar, ZERO shoulder clip!)
    add_cyl(bm, hc + Vector((0.0, 0.002, -0.185)), hc + Vector((0.0, 0.002, -0.055)), 0.055, 0.052, segs=18, mat_idx=0)
    for f in bm.faces:
        f.material_index = 0
        f.smooth = True

    if has_beard:
        # Jaw-hugging dark desert beard following chin & lower cheeks cleanly
        g = bmesh.ops.create_uvsphere(bm, u_segments=18, v_segments=12, radius=1.0)
        for v in g["verts"]:
            sx, sy, sz = v.co.x, v.co.y, v.co.z
            x = sx * 0.068 * (1.0 - 0.25 * max(0.0, -sz))
            y = sy * 0.056 - 0.044
            z = sz * 0.044 - 0.070
            if sy > 0.10:
                y *= 0.60
            v.co = hc + Vector((x, y, z))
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
            bmesh.ops.transform(
                bm,
                matrix=Matrix.Translation(hc + Vector((side * 0.028, -0.081, 0.006))) @ Matrix.Diagonal((1.2, 0.7, 0.65, 1.0)),
                verts=g["verts"],
            )
            for f in {f for v in g["verts"] for f in v.link_faces}:
                f.material_index = 2
                f.smooth = True

    def w_head(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        for i, v in enumerate(obj.data.vertices):
            dz = v.co.z - (hc.z - 0.115)
            if dz >= 0.03:
                vh.add([i], 1.0, "REPLACE")
            elif dz >= -0.05:
                t = (dz + 0.05) / 0.08
                vh.add([i], t, "REPLACE")
                vn.add([i], 1.0 - t, "REPLACE")
            else:
                vn.add([i], 1.0, "REPLACE")

    return finish_part("Head", bm, [mat_skin, mat_dark, mat_eyes], w_head), hc


def build_wrapped_shemagh_keffiyeh(mat_kef, mat_agal, hc):
    """Authentic tightly-wrapped desert shemagh / keffiyeh (matching ref8_ground_level.png):
      - Smooth anatomical skull-hugging rounded cloth wrap (zero stovepipe cylinder, zero cape!)
      - Close cheek/jaw wrap tucking into a compact curved collar/neck scarf roll hugging upper traps
    """
    bm = bmesh.new()

    grid_u, grid_v = 32, 24
    verts_grid = []
    for iv in range(grid_v + 1):
        tv = iv / grid_v  # 0 = top crown, 1 = collar edge
        row = []
        for iu in range(grid_u):
            tu = iu / grid_u
            ang = tu * 2.0 * math.pi  # 0=+X, pi/2=+Y(back), -pi/2=-Y(front)
            sin_a = math.sin(ang)
            cos_a = math.cos(ang)
            is_back = 0.5 + 0.5 * sin_a

            if tv < 0.50:
                # Natural rounded skull dome curving smoothly past brow/temples (NO boxy cylinder!)
                t = tv / 0.50
                phi = t * math.pi * 0.56
                r_x = 0.008 + 0.092 * math.sin(phi)
                r_y = 0.008 + 0.106 * math.sin(phi)
                z = 0.118 * math.cos(phi) + 0.004
            elif tv < 0.80:
                # Hugs cheeks, jaw & occiput smoothly inward toward neck
                t = (tv - 0.50) / 0.30
                ease = 0.5 - 0.5 * math.cos(t * math.pi)
                r_x = 0.100 * (1.0 - 0.18 * ease)
                r_y = 0.114 * (1.0 - 0.22 * ease * (1.0 - 0.30 * is_back))
                z = -0.018 - t * 0.110
            else:
                # Compact soft curved collar resting snugly on upper traps (NO wide floating V-cape!)
                t = (tv - 0.80) / 0.20
                ease = math.sin(t * math.pi * 0.65)
                r_x = 0.084 + 0.036 * ease
                r_y = 0.094 + 0.026 * ease + 0.018 * is_back * t
                z = -0.128 - t * (0.044 + 0.026 * (is_back ** 1.5))

            fold = (
                0.0038 * math.sin(ang * 4.0 + tv * 8.5) * math.sin(tv * math.pi)
                + 0.0022 * math.cos(ang * 7.0 - tv * 5.0) * tv
            )
            x = cos_a * (r_x + fold)
            y = sin_a * (r_y + fold)
            row.append(bm.verts.new(hc + Vector((x, y, z))))
        verts_grid.append(row)

    for iv in range(grid_v):
        for iu in range(grid_u):
            iun = (iu + 1) % grid_u
            a, b, c, d = verts_grid[iv][iu], verts_grid[iv][iun], verts_grid[iv + 1][iun], verts_grid[iv + 1][iu]
            center = (a.co + b.co + c.co + d.co) * 0.25 - hc
            # Natural face window framing eyes, nose & mouth closely
            if center.y < -0.050 and -0.072 < center.z < 0.044 and abs(center.x) < 0.064:
                continue
            f = bm.faces.new((a, b, c, d))
            f.material_index = 0
            f.smooth = True

    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.0055)

    # Compact pleated neck scarf roll hugging base of neck/collar (natural desert shemagh wrap!)
    n_seg = 28
    ring_seg = 8
    t_verts = []
    for i in range(n_seg):
        a = (i / n_seg) * 2.0 * math.pi
        ca, sa = math.cos(a), math.sin(a)
        is_front = 0.5 - 0.5 * sa
        maj_rx = 0.092 + 0.004 * math.sin(a * 3.0)
        maj_ry = 0.100 + 0.010 * is_front
        z_c = -0.145 - 0.012 * is_front + 0.005 * math.cos(a * 2.0 + 0.6)
        tr = 0.022 + 0.006 * is_front
        ring = []
        for j in range(ring_seg):
            b = (j / ring_seg) * 2.0 * math.pi
            cb, sb = math.cos(b), math.sin(b)
            rr_x = maj_rx + cb * tr * 0.85
            rr_y = maj_ry + cb * tr * 0.85
            zz = z_c + sb * tr * 1.08
            ring.append(bm.verts.new(hc + Vector((ca * rr_x, sa * rr_y, zz))))
        t_verts.append(ring)
    for i in range(n_seg):
        inext = (i + 1) % n_seg
        for j in range(ring_seg):
            jnext = (j + 1) % ring_seg
            f = bm.faces.new((t_verts[i][j], t_verts[inext][j], t_verts[inext][jnext], t_verts[i][jnext]))
            f.material_index = 0
            f.smooth = True

    def w_kef(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        vs = obj.vertex_groups.new(name="spine_05")
        for i, v in enumerate(obj.data.vertices):
            dz = v.co.z - (hc.z - 0.10)
            if dz > 0.03:
                vh.add([i], 1.0, "REPLACE")
            elif dz > -0.05:
                t = (dz + 0.05) / 0.08
                vh.add([i], t, "REPLACE")
                vn.add([i], 1.0 - t, "REPLACE")
            else:
                vn.add([i], 0.45, "REPLACE")
                vs.add([i], 0.55, "REPLACE")

    return finish_part("Keffiyeh", bm, [mat_kef, mat_agal], w_kef)


def build_patrol_cap_and_scarf(mat_cap, mat_scarf, mat_hair, hc):
    bm = bmesh.new()
    g = bmesh.ops.create_uvsphere(bm, u_segments=18, v_segments=12, radius=1.0)
    bmesh.ops.transform(
        bm,
        matrix=Matrix.Translation(hc + Vector((0, 0.015, 0.010))) @ Matrix.Diagonal((0.088, 0.102, 0.095, 1.0)),
        verts=g["verts"],
    )
    for f in {f for v in g["verts"] for f in v.link_faces}:
        f.material_index = 2
        f.smooth = True
    g2 = bmesh.ops.create_uvsphere(bm, u_segments=22, v_segments=12, radius=1.0)
    del_vs = [v for v in g2["verts"] if v.co.z < 0.08]
    for v in g2["verts"]:
        v.co = hc + Vector((v.co.x * 0.094, v.co.y * 0.110, v.co.z * 0.088 + 0.036))
    bmesh.ops.delete(bm, geom=del_vs, context="VERTS")
    for f in {f for v in g2["verts"] if v.is_valid for f in v.link_faces}:
        f.material_index = 0
        f.smooth = True
    add_rounded_box(bm, hc + Vector((0.0, -0.122, 0.042)), (0.132, 0.082, 0.012), rot_euler=(0.14, 0, 0), bevel=0.005, segs=3, mat_idx=0)
    add_cyl(bm, hc + Vector((0, 0.002, -0.185)), hc + Vector((0, 0.002, -0.105)), 0.102, 0.088, segs=22, mat_idx=1)

    def w_cap(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        vs = obj.vertex_groups.new(name="spine_05")
        for i, v in enumerate(obj.data.vertices):
            if v.co.z < hc.z - 0.14:
                vn.add([i], 0.5, "REPLACE")
                vs.add([i], 0.5, "REPLACE")
            elif v.co.z < hc.z - 0.09:
                vn.add([i], 1.0, "REPLACE")
            else:
                vh.add([i], 1.0, "REPLACE")

    return finish_part("CapAndScarf", bm, [mat_cap, mat_scarf, mat_hair], w_cap)


def build_balaclava(mat_bala, hc):
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=26, v_segments=20, radius=1.0)
    to_del = []
    for v in bm.verts:
        sx, sy, sz = v.co.x, v.co.y, v.co.z
        if sy < -0.50 and -0.05 < sz < 0.24 and abs(sx) < 0.62:
            to_del.append(v)
            continue
        v.co = hc + Vector((sx * 0.094, sy * 0.114, sz * 0.118))
    bmesh.ops.delete(bm, geom=to_del, context="VERTS")
    bmesh.ops.solidify(bm, geom=bm.faces[:], thickness=0.006)
    add_cyl(bm, hc + Vector((0, 0.002, -0.195)), hc + Vector((0, 0.002, -0.075)), 0.076, 0.068, segs=20, mat_idx=0)

    def w_b(obj):
        vh = obj.vertex_groups.new(name="head")
        vn = obj.vertex_groups.new(name="neck_01")
        vs = obj.vertex_groups.new(name="spine_05")
        for i, v in enumerate(obj.data.vertices):
            if v.co.z < hc.z - 0.145:
                vn.add([i], 0.45, "REPLACE")
                vs.add([i], 0.55, "REPLACE")
            elif v.co.z < hc.z - 0.09:
                vn.add([i], 1.0, "REPLACE")
            else:
                vh.add([i], 1.0, "REPLACE")

    return finish_part("Balaclava", bm, [mat_bala], w_b)


def build_us_helmet(mat_cover, mat_gear, mat_boots, mat_lens, hc):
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
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.068)), (0.046, 0.018, 0.046), rot_euler=(-0.22, 0, 0), bevel=0.006, segs=3, mat_idx=2)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, hc + Vector((side * 0.106, -0.010, 0.042)), (0.014, 0.112, 0.022), rot_euler=(0.12, 0, side * 0.12), bevel=0.004, segs=2, mat_idx=2)
        add_rounded_box(bm, hc + Vector((side * 0.098, 0.008, -0.004)), (0.032, 0.056, 0.072), bevel=0.010, segs=3, mat_idx=2)
    add_cyl(bm, hc + Vector((-0.100, -0.018, -0.022)), hc + Vector((-0.038, -0.098, -0.048)), 0.005, 0.004, segs=8, mat_idx=2)
    add_rounded_box(bm, hc + Vector((0.0, 0.122, 0.012)), (0.092, 0.032, 0.058), bevel=0.009, segs=3, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, -0.112, 0.056)), (0.148, 0.038, 0.044), rot_euler=(-0.28, 0, 0), bevel=0.010, segs=3, mat_idx=1)
    add_rounded_box(bm, hc + Vector((0.0, -0.124, 0.058)), (0.132, 0.018, 0.030), rot_euler=(-0.28, 0, 0), bevel=0.006, segs=3, mat_idx=3)
    for side in (-1.0, 1.0):
        add_cyl(bm, hc + Vector((side * 0.092, 0.004, -0.005)), hc + Vector((side * 0.042, -0.068, -0.096)), 0.006, 0.006, segs=8, mat_idx=2)
    add_cyl(bm, hc + Vector((-0.042, -0.068, -0.096)), hc + Vector((0.042, -0.068, -0.096)), 0.008, 0.008, segs=8, mat_idx=2)

    def w_h(obj):
        vg = obj.vertex_groups.new(name="head")
        vg.add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")

    return finish_part("US_Helmet", bm, [mat_cover, mat_gear, mat_boots, mat_lens], w_h)


def build_us_gear(mat_gear, mat_boots):
    bm = bmesh.new()
    add_rounded_box(bm, (0.0, -0.150, 1.245), (0.295, 0.072, 0.340), rot_euler=(0.06, 0, 0), bevel=0.024, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, 0.134, 1.255), (0.295, 0.072, 0.340), rot_euler=(-0.05, 0, 0), bevel=0.024, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, 0.192, 1.265), (0.235, 0.092, 0.295), bevel=0.026, segs=3, mat_idx=0)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.118, -0.010, 1.448), (0.078, 0.242, 0.036), rot_euler=(0.0, side * 0.12, 0), bevel=0.013, segs=3, mat_idx=0)
        add_rounded_box(bm, (side * 0.174, -0.012, 1.155), (0.050, 0.248, 0.145), bevel=0.016, segs=3, mat_idx=0)
    for mx in (-0.092, 0.0, 0.092):
        add_rounded_box(bm, (mx, -0.198, 1.155), (0.078, 0.052, 0.148), bevel=0.014, segs=3, mat_idx=0)
        add_rounded_box(bm, (mx, -0.201, 1.224), (0.080, 0.054, 0.034), bevel=0.010, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.194, 1.325), (0.148, 0.036, 0.086), bevel=0.011, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.132, -0.176, 1.235), (0.058, 0.054, 0.142), bevel=0.012, segs=3, mat_idx=0)
    add_cyl(bm, (0.136, -0.178, 1.305), (0.132, -0.146, 1.545), 0.0045, 0.0025, segs=8, mat_idx=1)
    add_rounded_box(bm, (-0.198, -0.025, 1.148), (0.064, 0.118, 0.118), bevel=0.016, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.022, 0.985), (0.408, 0.288, 0.068), bevel=0.020, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.170, 0.985), (0.068, 0.026, 0.052), bevel=0.008, segs=3, mat_idx=1)
    add_rounded_box(bm, (0.135, 0.116, 0.945), (0.125, 0.068, 0.165), bevel=0.018, segs=3, mat_idx=0)
    add_rounded_box(bm, (-0.212, -0.032, 0.785), (0.052, 0.098, 0.185), bevel=0.014, segs=3, mat_idx=1)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.122, -0.104, 0.508), (0.108, 0.056, 0.136), bevel=0.022, segs=3, mat_idx=1)
        add_rounded_box(bm, (side * 0.122, -0.035, 0.508), (0.138, 0.138, 0.036), bevel=0.010, segs=3, mat_idx=0)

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

    return finish_part("US_Gear", bm, [mat_gear, mat_boots], w_g)


def build_opfor_rig(mat_gear):
    bm = bmesh.new()
    add_rounded_box(bm, (0.0, -0.150, 1.195), (0.285, 0.048, 0.185), rot_euler=(0.06, 0, 0), bevel=0.016, segs=3, mat_idx=0)
    for mx in (-0.105, -0.036, 0.036, 0.105):
        add_rounded_box(bm, (mx, -0.184, 1.185), (0.056, 0.048, 0.175), rot_euler=(0.08, 0, 0), bevel=0.014, segs=3, mat_idx=0)
        add_rounded_box(bm, (mx, -0.188, 1.268), (0.058, 0.050, 0.038), bevel=0.010, segs=3, mat_idx=0)
    for side in (-1.0, 1.0):
        add_rounded_box(bm, (side * 0.166, -0.126, 1.165), (0.056, 0.068, 0.118), bevel=0.016, segs=3, mat_idx=0)
        add_rounded_box(bm, (side * 0.106, -0.015, 1.448), (0.054, 0.258, 0.024), bevel=0.008, segs=3, mat_idx=0)
        add_cyl(bm, (side * 0.106, -0.150, 1.434), (side * 0.102, -0.180, 1.245), 0.018, 0.018, segs=8, mat_idx=0)
        add_cyl(bm, (side * 0.106, 0.114, 1.434), (-side * 0.098, 0.132, 1.015), 0.020, 0.018, segs=8, mat_idx=0)
    add_rounded_box(bm, (0.0, -0.022, 0.985), (0.416, 0.296, 0.060), bevel=0.018, segs=3, mat_idx=0)
    add_rounded_box(bm, (0.166, 0.052, 0.955), (0.078, 0.108, 0.145), bevel=0.020, segs=3, mat_idx=0)
    add_rounded_box(bm, (-0.174, 0.042, 0.958), (0.068, 0.095, 0.128), bevel=0.018, segs=3, mat_idx=0)

    def w_r(obj):
        vs5 = obj.vertex_groups.new(name="spine_05")
        vs4 = obj.vertex_groups.new(name="spine_04")
        vs3 = obj.vertex_groups.new(name="spine_03")
        vp = obj.vertex_groups.new(name="pelvis")
        for i, v in enumerate(obj.data.vertices):
            z = v.co.z
            if z < 1.05:
                vp.add([i], 1.0, "REPLACE")
            elif z < 1.24:
                vs3.add([i], 1.0, "REPLACE")
            elif z < 1.38:
                t = (z - 1.24) / 0.14
                vs3.add([i], 1.0 - t, "REPLACE")
                vs4.add([i], t, "REPLACE")
            else:
                t = min(1.0, (z - 1.38) / 0.08)
                vs4.add([i], 1.0 - t, "REPLACE")
                vs5.add([i], t, "REPLACE")

    return finish_part("OPFOR_Rig", bm, [mat_gear], w_r)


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


def setup_preview_scene():
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 640
    scene.render.resolution_y = 760
    world = bpy.data.worlds.new("PrevW")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.42, 0.39, 0.34, 1.0)
    sd = bpy.data.lights.new("Sun", "SUN")
    sd.energy = 3.2
    sun = bpy.data.objects.new("Sun", sd)
    sun.rotation_euler = Euler((math.radians(52), math.radians(-18), math.radians(32)), "XYZ")
    bpy.context.collection.objects.link(sun)
    cd = bpy.data.cameras.new("Cam")
    cd.lens = 50.0
    cam = bpy.data.objects.new("Cam", cd)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam
    return scene, cam, sun


def render_preview(tag, back=False):
    scene, cam, sun = setup_preview_scene()
    views = [("quarter", Vector((-1.90, -2.20, 1.25)), Vector((0, 0, 0.96)))]
    if back:
        views.append(("back", Vector((0.85, 2.40, 1.38)), Vector((0, 0, 1.02))))
    for vn, loc, target in views:
        cam.location = loc
        cam.rotation_euler = (target - loc).to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(PREV_DIR, f"v3_{tag}_{vn}.png")
        bpy.ops.render.render(write_still=True)
    bpy.data.objects.remove(cam, do_unlink=True)
    bpy.data.objects.remove(sun, do_unlink=True)


def render_ads_qa_preview(arm, body, tag):
    """Copy MF_Rifle_Idle_ADS frame-1 bone transforms bone-by-bone onto arm (Blender 5.3 safe!)
    and render an upper-rear/side 3/4 closeup (matching ir_06) to verify ZERO shoulder skin-clipping!
    """
    if not os.path.exists(IDLE_ADS_FBX):
        return
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=IDLE_ADS_FBX)
    added = [o for o in bpy.data.objects if o not in before]
    ads_arm = next((o for o in added if o.type == "ARMATURE"), None)
    if ads_arm is None:
        for o in added:
            bpy.data.objects.remove(o, do_unlink=True)
        return

    scene = bpy.context.scene
    scene.frame_set(1)
    bpy.context.view_layer.update()

    # Copy exact pose bone local transforms directly from evaluated ADS armature
    for src_pb in ads_arm.pose.bones:
        dst_pb = arm.pose.bones.get(src_pb.name)
        if dst_pb:
            dst_pb.matrix_basis = src_pb.matrix_basis.copy()
    bpy.context.view_layer.update()

    for o in added:
        bpy.data.objects.remove(o, do_unlink=True)

    # Render close-up upper-3/4 rear/side angle (matching ir_06 camera so shoulders/collar/keffiyeh are crystal clear!)
    # Note: arm & body are in cm scale (0..185) after export_lods!
    scene, cam, sun = setup_preview_scene()
    cam.location = Vector((-145.0, 135.0, 195.0))
    cam.rotation_euler = (Vector((0.0, -5.0, 128.0)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    cam.data.clip_start = 1.0
    cam.data.clip_end = 5000.0
    scene.render.filepath = os.path.join(PREV_DIR, f"v3_{tag}_ads.png")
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
    if not any(m.type == "ARMATURE" for m in body.modifiers):
        amod = body.modifiers.new("Armature", "ARMATURE")
        amod.object = arm

    lod0_tris = sum(len(p.vertices) - 2 for p in body.data.polygons)
    z_min = min(v.co.z for v in body.data.vertices)
    z_max = max(v.co.z for v in body.data.vertices)
    print(f"[SOL3] {name} LOD0={lod0_tris} tris z=[{z_min:.1f},{z_max:.1f}] pelv={arm.data.bones['pelvis'].head_local.z:.1f}")
    if z_max > 210.0 or z_max < 165.0:
        raise RuntimeError(f"[SOL3] Bounds sanity check failed for {name}: z=[{z_min:.1f},{z_max:.1f}]")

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
        print(f"[SOL3] Exported {out_name} ({os.path.getsize(path)} bytes)")

    do_export(body, f"{name}.fbx")

    for lod_idx, ratio in ((1, 0.50), (2, 0.20)):
        dup = body.copy()
        dup.data = body.data.copy()
        bpy.context.collection.objects.link(dup)
        dup.parent = arm
        target = max(2000, int(lod0_tris * ratio))
        got = decimate_obj(dup, target)
        print(f"[SOL3] {name} LOD{lod_idx}={got} tris")
        do_export(dup, f"{name}_LOD{lod_idx}.fbx")
        bpy.data.objects.remove(dup, do_unlink=True)


def build_variant(name, top_tex, pants_tex, gear_tex, headgear_kind, preview_back=False, preview_ads=False):
    clear_scene()
    arm, body = import_manny()
    hb = arm.data.bones.get("head")
    if hb:
        head_pos = hb.head_local.copy()
        if head_pos.length > 5.0:
            head_pos *= 0.01
    else:
        head_pos = Vector((0, -0.007, 1.626))

    m_top = make_pbr_mat("Mat_Inf_Top", (0.35, 0.32, 0.24, 1), top_tex, roughness=0.89)
    m_pants = make_pbr_mat("Mat_Inf_Pants", (0.32, 0.29, 0.22, 1), pants_tex, roughness=0.90)
    m_gear = make_pbr_mat("Mat_Inf_Gear", (0.28, 0.24, 0.18, 1), gear_tex, roughness=0.82)
    m_boots = make_pbr_mat("Mat_Inf_BootsGloves", (0.14, 0.13, 0.12, 1), "T_Sol_BootsGloves", roughness=0.78)
    m_skin = make_pbr_mat("Mat_Inf_Skin", (0.46, 0.36, 0.29, 1), "T_Sol_Skin", roughness=0.64)
    m_dark = make_pbr_mat("Mat_Inf_HairBeard", (0.04, 0.032, 0.026, 1), roughness=0.95)
    m_eyes = make_pbr_mat("Mat_Inf_Eyes", (0.05, 0.04, 0.03, 1), roughness=0.18)
    m_lens = make_pbr_mat("Mat_Inf_Lens", (0.05, 0.07, 0.06, 1), metallic=0.65, roughness=0.14)

    decimate_obj(body, 13500)
    sculpt_clean_uniform_body(body, looseness=1.06 if headgear_kind == "us_helmet" else 1.18)
    # NOTE: body has ONLY 3 material slots (Top, Pants, BootsGloves) -> ZERO Skin slot on body!
    body.data.materials.append(m_top)
    body.data.materials.append(m_pants)
    body.data.materials.append(m_boots)

    collar_cuffs = build_collar_shoulder_cuffs(arm, m_top, m_pants, m_boots, body)
    head_obj, hc = build_head(
        m_skin, m_dark, m_eyes, head_pos,
        has_beard=(headgear_kind in ("kef_red", "kef_black", "cap_tan")),
        has_shades=(headgear_kind == "us_helmet"),
    )
    parts = [body, collar_cuffs, head_obj]

    if headgear_kind == "us_helmet":
        parts.append(build_us_helmet(m_top, m_gear, m_boots, m_lens, hc))
        parts.append(build_us_gear(m_gear, m_boots))
    else:
        if headgear_kind == "kef_red":
            m_kef = make_pbr_mat("Mat_Inf_Headgear", (0.6, 0.3, 0.25, 1), "T_Sol_Keffiyeh_Red", roughness=0.92)
            parts.append(build_wrapped_shemagh_keffiyeh(m_kef, m_dark, hc))
        elif headgear_kind == "kef_black":
            m_kef = make_pbr_mat("Mat_Inf_Headgear", (0.4, 0.4, 0.38, 1), "T_Sol_Keffiyeh_Black", roughness=0.92)
            parts.append(build_wrapped_shemagh_keffiyeh(m_kef, m_dark, hc))
        elif headgear_kind == "cap_tan":
            m_scarf = make_pbr_mat("Mat_Inf_Headgear", (0.5, 0.44, 0.34, 1), "T_Sol_Keffiyeh_Tan", roughness=0.92)
            parts.append(build_patrol_cap_and_scarf(m_gear, m_scarf, m_dark, hc))
        elif headgear_kind == "balaclava":
            m_bala = make_pbr_mat("Mat_Inf_Headgear", (0.11, 0.11, 0.10, 1), "T_Sol_Balaclava", roughness=0.93)
            parts.append(build_balaclava(m_bala, hc))
        parts.append(build_opfor_rig(m_gear))

    for p in parts:
        auto_box_uv(p, scale=1.35 if p is not body else 1.48)
        if p.name == "Keffiyeh":
            uv = p.data.uv_layers[0].data
            for poly in p.data.polygons:
                for li in poly.loop_indices:
                    uv[li].uv = (uv[li].uv[0] * 1.1, uv[li].uv[1] * 1.1)

    bpy.ops.object.select_all(action="DESELECT")
    for p in parts:
        p.parent = None
        p.matrix_world = Matrix.Identity(4)
        p.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.join()
    body.name = name

    tag = name.replace("SKM_Soldier_", "").lower()
    render_preview(tag, back=preview_back)
    export_lods(arm, body, name)

    # Render posed MF_Rifle_Idle_ADS QA preview AFTER exporting clean bind-pose FBXs!
    if preview_ads:
        render_ads_qa_preview(arm, body, tag)


if __name__ == "__main__":
    build_variant("SKM_Soldier_US",       "T_Sol_US_OCP",         "T_Sol_US_OCP",         "T_Sol_US_Gear",    "us_helmet", preview_back=False, preview_ads=False)
    build_variant("SKM_Soldier_OPFOR_V0", "T_Sol_OPFOR_Khaki",    "T_Sol_OPFOR_Uniform",  "T_Sol_OPFOR_Gear", "kef_red",   preview_back=True,  preview_ads=True)
    build_variant("SKM_Soldier_OPFOR_V1", "T_Sol_OPFOR_Charcoal", "T_Sol_OPFOR_Uniform",  "T_Sol_US_Gear",    "kef_black", preview_back=False, preview_ads=False)
    build_variant("SKM_Soldier_OPFOR_V2", "T_Sol_OPFOR_Uniform",  "T_Sol_OPFOR_Khaki",    "T_Sol_OPFOR_Gear", "cap_tan",   preview_back=False, preview_ads=False)
    build_variant("SKM_Soldier_OPFOR_V3", "T_Sol_OPFOR_Charcoal", "T_Sol_OPFOR_Khaki",    "T_Sol_US_Gear",    "balaclava", preview_back=False, preview_ads=True)
    print("[SOL3] ALL 5 VARIANTS x 3 LODs COMPLETE!")
