"""Author a realistic flat-on-stomach prone pinned rifle animation (AS_Rifle_Prone_Pinned.fbx,
1.5 s / 45 frames @ 30 fps looping) directly on the UE 5.8 Manny skeleton (starting from
MF_Rifle_Idle_ADS.fbx using the exact same bone-export pipeline as build_kneel_anim.py).

Resets torso/pelvis/legs/arms to clean symmetric bind pose before authoring the prone posture
(while preserving exact ADS finger curls and hand_r rifle aim orientation!) so BOTH legs,
elbows, chest, and boots sit symmetrically and cleanly on the sand (zero submerged or floating
limbs!). Renders previews/v3_prone_pinned.png on a z=0 desert sand ground plane with SKM_Soldier_US
+ SM_Weapon_M4 for direct visual verification.
"""
import math
import os
import bpy
from mathutils import Euler, Matrix, Vector

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
EXPORT_DIR = os.path.join(SCRIPT_DIR, "export")
TEX_DIR = os.path.join(SCRIPT_DIR, "textures")
PREV_DIR = os.path.join(SCRIPT_DIR, "previews")
os.makedirs(PREV_DIR, exist_ok=True)

IDLE_FBX = os.path.join(EXPORT_DIR, "MF_Rifle_Idle_ADS.fbx")
OUT_FBX = os.path.join(EXPORT_DIR, "AS_Rifle_Prone_Pinned.fbx")
US_SOLDIER_FBX = os.path.join(EXPORT_DIR, "SKM_Soldier_US.fbx")
M4_FBX = os.path.join(EXPORT_DIR, "SM_Weapon_M4.fbx")


def set_world_rot_delta(arm, pb, axis_world, angle_deg):
    """Apply a clean world-space rotation delta around pb's head."""
    mat = arm.matrix_world @ pb.matrix
    delta = Matrix.Rotation(math.radians(angle_deg), 4, axis_world)
    new_world = Matrix.Translation(mat.translation) @ delta @ mat.to_3x3().to_4x4()
    pb.matrix = arm.matrix_world.inverted() @ new_world
    bpy.context.view_layer.update()


def aim_bone_toward(arm, pb, child_name, target_dir_world, roll_deg=0.0):
    """Aim a bone's ACTUAL limb segment (pb.head -> child.head in world space) along target_dir_world.
    100% immune to mirrored UE5 Manny left/right bone-axis conventions!
    """
    mat = arm.matrix_world @ pb.matrix
    child_pb = arm.pose.bones.get(child_name)
    if child_pb is not None:
        p_child = (arm.matrix_world @ child_pb.matrix).translation
        cur_dir = (p_child - mat.translation)
    else:
        cur_dir = (arm.matrix_world @ pb.tail) - mat.translation
    if cur_dir.length < 1e-5:
        return
    cur_dir.normalize()
    tgt = target_dir_world.normalized()
    q_align = cur_dir.rotation_difference(tgt)
    q_roll = Matrix.Rotation(math.radians(roll_deg), 3, tgt).to_quaternion()
    new_rot = (q_roll @ q_align).to_matrix().to_4x4() @ mat.to_3x3().to_4x4()
    new_world = Matrix.Translation(mat.translation) @ new_rot
    pb.matrix = arm.matrix_world.inverted() @ new_world
    bpy.context.view_layer.update()


def world_pos(arm, bone_name):
    pb = arm.pose.bones.get(bone_name)
    if not pb:
        return Vector((0, 0, 0))
    return (arm.matrix_world @ pb.matrix).translation.copy()


def is_finger_bone(bn):
    return any(k in bn for k in ("metacarpal", "thumb", "index", "middle", "ring", "pinky"))


def build_prone_pose():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.fbx(filepath=IDLE_FBX)
    arm = next((o for o in bpy.data.objects if o.type == "ARMATURE"), None)
    if arm is None:
        raise RuntimeError("No armature in MF_Rifle_Idle_ADS.fbx")

    scene = bpy.context.scene
    scene.frame_set(1)
    bpy.context.view_layer.update()

    # Capture exact ADS rifle-holding hand_r world orientation & finger curls before resetting body to symmetric pose
    pb_hand_r = arm.pose.bones["hand_r"]
    pb_hand_l = arm.pose.bones["hand_l"]
    base_hand_r_rot = (arm.matrix_world @ pb_hand_r.matrix).to_3x3().copy()
    base_hand_l_rot = (arm.matrix_world @ pb_hand_l.matrix).to_3x3().copy()
    finger_mats = {pb.name: pb.matrix_basis.copy() for pb in arm.pose.bones if is_finger_bone(pb.name)}

    # Clear source ADS action so we author a crisp 1.5s looping prone animation
    if arm.animation_data:
        arm.animation_data.action = None
    new_act = bpy.data.actions.new("AS_Rifle_Prone_Pinned")
    if not arm.animation_data:
        arm.animation_data_create()
    arm.animation_data.action = new_act

    # Reset all body bones to symmetric bind pose, restoring exact ADS finger grips
    for pb in arm.pose.bones:
        if pb.name in finger_mats:
            pb.matrix_basis = finger_mats[pb.name].copy()
        else:
            pb.matrix_basis = Matrix.Identity(4)
    bpy.context.view_layer.update()

    # Manny faces -Y in Blender (+X = character left, +Z = up).
    # Rotating +angle around world +X pitches upright torso FORWARD (-Y) flat onto stomach!
    pb_pelvis = arm.pose.bones["pelvis"]
    set_world_rot_delta(arm, pb_pelvis, Vector((1, 0, 0)), 84.0)
    pm = arm.matrix_world @ pb_pelvis.matrix
    pm.translation.x = 0.0
    pm.translation.y = 0.18   # Shift pelvis slightly back so torso/chest stay centered over squad pivot
    pm.translation.z = 0.165  # Pelvis center at 16.5 cm -> belly/hips rest flush on z=0 sand!
    pb_pelvis.matrix = arm.matrix_world.inverted() @ pm
    bpy.context.view_layer.update()

    # 2. Gentle chest arch so upper ribs/shoulders clear the sand cleanly (~22 cm Z) while belly stays flat
    for bname, deg in (("spine_01", -3.0), ("spine_02", -4.5), ("spine_03", -4.5), ("spine_04", -4.0)):
        pb = arm.pose.bones.get(bname)
        if pb:
            set_world_rot_delta(arm, pb, Vector((1, 0, 0)), deg)

    # 3. Tuck head low looking forward downrange (-Y) along rifle sights (chin ~20 cm above sand)
    for bname, deg in (("neck_01", -28.0), ("head", -34.0)):
        pb = arm.pose.bones.get(bname)
        if pb:
            set_world_rot_delta(arm, pb, Vector((1, 0, 0)), deg)

    # 4. Legs stretched straight back (+Y), symmetrically splayed (+/-12 deg), knees relaxed, boots flat/toes out!
    pb_tl = arm.pose.bones["thigh_l"]
    pb_tr = arm.pose.bones["thigh_r"]
    pb_cl = arm.pose.bones["calf_l"]
    pb_cr = arm.pose.bones["calf_r"]
    pb_fl = arm.pose.bones["foot_l"]
    pb_fr = arm.pose.bones["foot_r"]

    # Aim thighs cleanly backward (+Y), slightly splayed outward (+/-12 deg), gently sloping down to knees at Z~0.10 m
    aim_bone_toward(arm, pb_tl, "calf_l", Vector((+0.20, 0.98, -0.10)), roll_deg=14.0)
    aim_bone_toward(arm, pb_tr, "calf_r", Vector((-0.20, 0.98, -0.10)), roll_deg=-14.0)

    # Shins horizontal along sand (Z ~ 0.09 -> 0.075 m), continuing outward splay cleanly
    aim_bone_toward(arm, pb_cl, "foot_l", Vector((+0.14, 0.99, -0.02)), roll_deg=8.0)
    aim_bone_toward(arm, pb_cr, "foot_r", Vector((-0.14, 0.99, -0.02)), roll_deg=-8.0)

    # Boots lying flat with toes splayed outward (real prone firing posture, zero toes stabbing into ground!)
    aim_bone_toward(arm, pb_fl, "ball_l", Vector((+0.70, 0.70, -0.05)), roll_deg=0.0)
    aim_bone_toward(arm, pb_fr, "ball_r", Vector((-0.70, 0.70, -0.05)), roll_deg=0.0)

    # 5. Arms: elbows planted firmly in the sand (~9-11 cm Z), forearms angled forward & up holding rifle downrange!
    pb_clav_l = arm.pose.bones.get("clavicle_l")
    pb_clav_r = arm.pose.bones.get("clavicle_r")
    pb_ual = arm.pose.bones["upperarm_l"]
    pb_uar = arm.pose.bones["upperarm_r"]
    pb_lal = arm.pose.bones["lowerarm_l"]
    pb_lar = arm.pose.bones["lowerarm_r"]

    # Bring clavicles slightly forward into prone firing brace
    if pb_clav_l:
        set_world_rot_delta(arm, pb_clav_l, Vector((0, 0, 1)), -12.0)
    if pb_clav_r:
        set_world_rot_delta(arm, pb_clav_r, Vector((0, 0, 1)), 12.0)

    # Point upper arms forward (-Y), slightly outward (+/-X), and DOWN (-Z) so elbows plant on sand (Z ~ 0.09-0.11 m!)
    aim_bone_toward(arm, pb_ual, "lowerarm_l", Vector((+0.24, -0.84, -0.48)), roll_deg=0.0)
    aim_bone_toward(arm, pb_uar, "lowerarm_r", Vector((-0.24, -0.80, -0.54)), roll_deg=0.0)

    # Point forearms forward (-Y), inward toward centerline, and UP (+Z) to hold rifle grip & handguard at Z ~ 0.25-0.29 m
    aim_bone_toward(arm, pb_lal, "hand_l", Vector((-0.52, -0.68, +0.52)), roll_deg=0.0)
    aim_bone_toward(arm, pb_lar, "hand_r", Vector((+0.44, -0.66, +0.61)), roll_deg=0.0)

    # Lock hand_r to exact ADS rifle-aim orientation (level barrel pointing straight downrange -Y!)
    hr_mat = arm.matrix_world @ pb_hand_r.matrix
    pb_hand_r.matrix = arm.matrix_world.inverted() @ (Matrix.Translation(hr_mat.translation) @ base_hand_r_rot.to_4x4())
    hl_mat = arm.matrix_world @ pb_hand_l.matrix
    pb_hand_l.matrix = arm.matrix_world.inverted() @ (Matrix.Translation(hl_mat.translation) @ base_hand_l_rot.to_4x4())
    bpy.context.view_layer.update()

    # Ground-contact calibration: align lowest elbow/knee bone center to Z = 0.088 m (outer sleeve/knee rests flush on z=0!)
    check_bones = ("pelvis", "spine_04", "head", "lowerarm_l", "lowerarm_r", "hand_r", "hand_l", "calf_l", "calf_r", "foot_l", "foot_r")
    zs = {bn: world_pos(arm, bn).z for bn in check_bones}
    min_contact = min(zs["lowerarm_l"], zs["lowerarm_r"], zs["calf_l"], zs["calf_r"], zs["foot_l"], zs["foot_r"])
    dz = 0.085 - min_contact
    pm = arm.matrix_world @ pb_pelvis.matrix
    pm.translation.z += dz
    pb_pelvis.matrix = arm.matrix_world.inverted() @ pm
    bpy.context.view_layer.update()

    print("[PRONE] Final world bone coordinates (m, Z=0 is ground):")
    for bn in check_bones:
        p = world_pos(arm, bn)
        print(f"  {bn:12s}: ({p.x:+.3f}, {p.y:+.3f}, {p.z:+.3f})")

    # Keyframe smooth 1.5s (45 frames @ 30fps, frames 1..46) looping prone breathing & subtle head tension
    scene.render.fps = 30
    scene.frame_start = 1
    scene.frame_end = 46
    base_mats = {pb.name: pb.matrix_basis.copy() for pb in arm.pose.bones}

    for f in (1, 10, 19, 28, 37, 46):
        scene.frame_set(f)
        phase = 2.0 * math.pi * ((f - 1) / 45.0)
        breath = math.sin(phase)
        flinch = math.sin(phase * 2.0)
        for pb in arm.pose.bones:
            pb.matrix_basis = base_mats[pb.name].copy()
            if pb.name == "spine_02":
                pb.rotation_quaternion = pb.rotation_quaternion @ Euler((math.radians(1.5 * breath), 0.0, 0.0), "XYZ").to_quaternion()
            elif pb.name == "spine_03":
                pb.rotation_quaternion = pb.rotation_quaternion @ Euler((math.radians(1.1 * breath), 0.0, 0.0), "XYZ").to_quaternion()
            elif pb.name == "head":
                pb.rotation_quaternion = pb.rotation_quaternion @ Euler(
                    (math.radians(-1.4 * breath + 0.7 * flinch), 0.0, math.radians(2.6 * breath)), "XYZ"
                ).to_quaternion()
            pb.keyframe_insert(data_path="location", frame=f)
            pb.keyframe_insert(data_path="rotation_quaternion", frame=f)
            pb.keyframe_insert(data_path="scale", frame=f)

    # Export animation-only FBX cleanly onto Manny bone names (exact match to build_kneel_anim.py!)
    bpy.ops.object.select_all(action="DESELECT")
    arm.select_set(True)
    bpy.context.view_layer.objects.active = arm
    bpy.ops.export_scene.fbx(
        filepath=OUT_FBX,
        use_selection=True,
        object_types={"ARMATURE"},
        add_leaf_bones=False,
        bake_anim=True,
        bake_anim_use_all_actions=False,
        bake_anim_use_nla_strips=False,
        axis_forward="-Y",
        axis_up="Z",
        apply_scale_options="FBX_SCALE_NONE",
    )
    print(f"[PRONE] Exported {OUT_FBX} ({os.path.getsize(OUT_FBX)} bytes)")
    return OUT_FBX


def render_prone_qa_preview():
    """Load SKM_Soldier_US.fbx + AS_Rifle_Prone_Pinned.fbx + SM_Weapon_M4.fbx on a desert sand
    ground plane (z=0), copy frame-1 pose bones bone-by-bone (Blender 5.3 safe!), and render
    previews/v3_prone_pinned.png so full prone posture and ground contact are crystal clear!
    """
    if not os.path.exists(US_SOLDIER_FBX) or not os.path.exists(OUT_FBX):
        print("[PRONE] Skipping preview: missing US soldier or prone FBX")
        return

    bpy.ops.wm.read_factory_settings(use_empty=True)

    # Import US soldier mesh + armature
    bpy.ops.import_scene.fbx(filepath=US_SOLDIER_FBX)
    sol_arm = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    sol_mesh = next(o for o in bpy.data.objects if o.type == "MESH")

    # Import prone animation FBX and copy frame-1 pose bones directly onto sol_arm (Blender 5.3 safe!)
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=OUT_FBX)
    added = [o for o in bpy.data.objects if o not in before]
    anim_arm = next((o for o in added if o.type == "ARMATURE"), None)

    scene = bpy.context.scene
    scene.frame_set(1)
    bpy.context.view_layer.update()

    if anim_arm:
        # Walk bone hierarchy top-down (root -> pelvis -> limbs) copying exact world-space bone transforms
        # from the re-imported AS_Rifle_Prone_Pinned.fbx (verifies the actual exported FBX round-trip!).
        ordered = []
        def visit(bone):
            ordered.append(bone.name)
            for ch in bone.children:
                visit(ch)
        for root_b in sol_arm.data.bones:
            if root_b.parent is None:
                visit(root_b)
        sol_inv = sol_arm.matrix_world.inverted()
        for bname in ordered:
            src_pb = anim_arm.pose.bones.get(bname)
            dst_pb = sol_arm.pose.bones.get(bname)
            if src_pb and dst_pb:
                dst_pb.matrix = sol_inv @ (anim_arm.matrix_world @ src_pb.matrix)
                bpy.context.view_layer.update()
    for o in added:
        bpy.data.objects.remove(o, do_unlink=True)

    # Re-link v3 US textures for crisp preview
    tex_map = {
        "Top": "T_Sol_US_OCP_D.png",
        "Pants": "T_Sol_US_OCP_D.png",
        "Gear": "T_Sol_US_Gear_D.png",
        "Boots": "T_Sol_BootsGloves_D.png",
        "Skin": "T_Sol_Skin_D.png",
    }
    for mat in sol_mesh.data.materials:
        if not mat or not mat.use_nodes:
            continue
        bsdf = mat.node_tree.nodes.get("Principled BSDF")
        if not bsdf:
            continue
        for key, fn in tex_map.items():
            if key.lower() in mat.name.lower():
                p = os.path.join(TEX_DIR, fn)
                if os.path.exists(p):
                    td = mat.node_tree.nodes.new("ShaderNodeTexImage")
                    td.image = bpy.data.images.load(p, check_existing=True)
                    mat.node_tree.links.new(td.outputs["Color"], bsdf.inputs["Base Color"])
                break

    # Attach M4 rifle onto hand_r pointing downrange along -Y
    if os.path.exists(M4_FBX):
        before_w = set(bpy.data.objects)
        bpy.ops.import_scene.fbx(filepath=M4_FBX)
        wep_objs = [o for o in bpy.data.objects if o not in before_w and o.type == "MESH"]
        if wep_objs:
            wep = wep_objs[0]
            pb_hr = sol_arm.pose.bones.get("hand_r")
            if pb_hr:
                hr_world = sol_arm.matrix_world @ pb_hr.matrix
                wep.location = hr_world.translation + Vector((0.02, -0.04, 0.02))
                wep.rotation_euler = Euler((0.0, 0.0, math.radians(-90.0)), "XYZ")

    # Add desert sand ground plane at z = 0.0
    bpy.ops.mesh.primitive_plane_add(size=6.0, location=(0.0, 0.0, 0.0))
    ground = bpy.context.active_object
    gmat = bpy.data.materials.new("SandGround")
    gmat.use_nodes = True
    gbsdf = gmat.node_tree.nodes.get("Principled BSDF")
    gbsdf.inputs["Base Color"].default_value = (0.58, 0.46, 0.30, 1.0)
    gbsdf.inputs["Roughness"].default_value = 0.94
    ground.data.materials.append(gmat)

    # Render setup
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = 960
    scene.render.resolution_y = 600
    world = bpy.data.worlds.new("ProneW")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes.get("Background")
    if bg:
        bg.inputs["Color"].default_value = (0.55, 0.50, 0.42, 1.0)

    sd = bpy.data.lights.new("Sun", "SUN")
    sd.energy = 3.5
    sun = bpy.data.objects.new("Sun", sd)
    sun.rotation_euler = Euler((math.radians(48), math.radians(-20), math.radians(35)), "XYZ")
    bpy.context.collection.objects.link(sun)

    cd = bpy.data.cameras.new("Cam")
    cd.lens = 42.0
    cam = bpy.data.objects.new("Cam", cd)
    bpy.context.collection.objects.link(cam)
    scene.camera = cam

    # 3/4 side-front elevated camera framing the ENTIRE prone soldier (boots -> torso -> elbows -> head -> M4!)
    cam.location = Vector((-1.95, -1.25, 0.92))
    cam.rotation_euler = (Vector((0.0, 0.15, 0.16)) - cam.location).to_track_quat("-Z", "Y").to_euler()
    out_png = os.path.join(PREV_DIR, "v3_prone_pinned.png")
    scene.render.filepath = out_png
    bpy.ops.render.render(write_still=True)
    print(f"[PRONE] Rendered preview {out_png}")


if __name__ == "__main__":
    build_prone_pose()
    render_prone_qa_preview()
