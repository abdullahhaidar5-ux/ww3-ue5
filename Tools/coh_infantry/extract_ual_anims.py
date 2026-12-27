"""Extract & retarget CC0 Quaternius UAL clips (Crouch_Idle_Loop, Crouch_Fwd_Loop, OverhandThrow)
directly onto the UE 5.8 Manny skeleton (SKM_Manny_Simple.fbx) using world-space rotation deltas
and pelvis height ratio scaling so they play cleanly on SK_Mannequin!
Outputs:
  export/AS_UAL_Crouch_Idle.fbx
  export/AS_UAL_Crouch_Fwd.fbx
  export/AS_UAL_OverhandThrow.fbx
"""
import math
import os
import bpy
from mathutils import Matrix, Vector

STAGING_UAL = r"C:\WW3_Build\_Staging\CC0\anims\quaternius_ual"
EXPORT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
MANNY_FBX = os.path.join(EXPORT_DIR, "SKM_Manny_Simple.fbx")

# Quaternius bone -> Manny bone name map
BONE_MAP = {
    "Head": "head",
}

CORE_BONES = [
    "pelvis", "spine_01", "spine_02", "spine_03", "neck_01", "head",
    "clavicle_l", "upperarm_l", "lowerarm_l", "hand_l",
    "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
    "thigh_l", "calf_l", "foot_l", "ball_l",
    "thigh_r", "calf_r", "foot_r", "ball_r",
]


def retarget_clip(ual_fbx, action_substr, out_name):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = 30

    # 1. Import Manny target armature (keep exact rest pose!)
    bpy.ops.import_scene.fbx(filepath=MANNY_FBX)
    tgt_arm = None
    for o in list(bpy.data.objects):
        if o.type == "ARMATURE":
            tgt_arm = o
        else:
            bpy.data.objects.remove(o, do_unlink=True)
    tgt_arm.name = "MannyArm"
    tgt_arm.scale = (1.0, 1.0, 1.0)
    tgt_arm.rotation_euler = (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()

    # Record Manny rest world orientation & head positions (in cm!)
    tgt_pelvis_rest_z = tgt_arm.data.bones["pelvis"].head_local.z
    tgt_rest_rot = {bn: (tgt_arm.matrix_world @ tgt_arm.data.bones[bn].matrix_local).to_3x3().copy() for bn in CORE_BONES if bn in tgt_arm.data.bones}

    # 2. Import Quaternius UAL FBX
    before_objs = set(bpy.data.objects)
    before_acts = set(bpy.data.actions)
    bpy.ops.import_scene.fbx(filepath=ual_fbx, use_anim=True)
    new_objs = set(bpy.data.objects) - before_objs
    src_arm = next((o for o in new_objs if o.type == "ARMATURE"), None)
    if not src_arm:
        raise RuntimeError(f"No armature in {ual_fbx}")

    # Find matching action
    act = next((a for a in bpy.data.actions if action_substr.lower() in a.name.lower()), None)
    if not act:
        raise RuntimeError(f"Action containing '{action_substr}' not found in {ual_fbx}")
    if not src_arm.animation_data:
        src_arm.animation_data_create()
    src_arm.animation_data.action = act
    f_start = int(round(act.frame_range[0]))
    f_end = int(round(act.frame_range[1]))
    bpy.context.view_layer.update()

    # Measure source rest pelvis height (use scene frame at rest/matrix_local)
    src_pelvis_rest_w = (src_arm.matrix_world @ src_arm.data.bones["pelvis"].head_local)
    src_pelvis_rest_z = max(src_pelvis_rest_w.z, 0.001)
    # Ratio mapping source meters/cm -> Manny cm!
    pos_ratio = tgt_pelvis_rest_z / src_pelvis_rest_z

    src_rest_rot = {}
    for bn in CORE_BONES:
        sbn = "Head" if (bn == "head" and "Head" in src_arm.data.bones) else bn
        if sbn in src_arm.data.bones:
            src_rest_rot[bn] = (src_arm.matrix_world @ src_arm.data.bones[sbn].matrix_local).to_3x3().copy()

    # Align source facing axis to Manny if needed (Quaternius usually faces +Y or -Y; check ball_l.y!)
    s_ball = (src_arm.matrix_world @ src_arm.data.bones["ball_l"].head_local) if "ball_l" in src_arm.data.bones else Vector((0, -1, 0))
    t_ball = (tgt_arm.matrix_world @ tgt_arm.data.bones["ball_l"].head_local)
    flip_yaw = (s_ball.y * t_ball.y < 0.0)
    align_mat = Matrix.Rotation(math.pi, 3, "Z") if flip_yaw else Matrix.Identity(3)
    print(f"[UAL] {out_name}: frames=[{f_start},{f_end}], src_pelv_z={src_pelvis_rest_z:.3f}, ratio={pos_ratio:.2f}, flip_yaw={flip_yaw}")

    # Create fresh action on Manny
    if not tgt_arm.animation_data:
        tgt_arm.animation_data_create()
    tgt_act = bpy.data.actions.new(out_name)
    tgt_arm.animation_data.action = tgt_act
    scene.frame_start = f_start
    scene.frame_end = f_end

    # Retarget frame-by-frame using world-space rotational delta:
    # R_tgt_pose = align @ (R_src_pose @ R_src_rest^T) @ align^T @ R_tgt_rest
    for f in range(f_start, f_end + 1):
        scene.frame_set(f)
        bpy.context.view_layer.update()
        # Handle pelvis translation (height drop + bob!)
        pb_sp = src_arm.pose.bones.get("pelvis")
        pb_tp = tgt_arm.pose.bones.get("pelvis")
        if pb_sp and pb_tp:
            sp_w = (src_arm.matrix_world @ pb_sp.matrix).translation
            delta_w = (sp_w - src_pelvis_rest_w) * pos_ratio
            delta_aligned = align_mat @ delta_w
            tgt_p_rest = tgt_arm.data.bones["pelvis"].head_local
            new_pos = tgt_p_rest + delta_aligned
            # Apply rotation first then translation
            sr = (src_arm.matrix_world @ pb_sp.matrix).to_3x3()
            d_rot = align_mat @ (sr @ src_rest_rot["pelvis"].inverted()) @ align_mat.transposed()
            new_r = d_rot @ tgt_rest_rot["pelvis"]
            pb_tp.matrix = Matrix.Translation(new_pos) @ new_r.to_4x4()
            bpy.context.view_layer.update()
            pb_tp.keyframe_insert(data_path="location", frame=f)
            pb_tp.keyframe_insert(data_path="rotation_quaternion", frame=f)

        # Now apply hierarchical parent->child world rotation deltas
        for bn in CORE_BONES:
            if bn == "pelvis":
                continue
            sbn = "Head" if (bn == "head" and "Head" in src_arm.pose.bones) else bn
            pb_s = src_arm.pose.bones.get(sbn)
            pb_t = tgt_arm.pose.bones.get(bn)
            if not pb_s or not pb_t or bn not in src_rest_rot or bn not in tgt_rest_rot:
                continue
            sr = (src_arm.matrix_world @ pb_s.matrix).to_3x3()
            d_rot = align_mat @ (sr @ src_rest_rot[bn].inverted()) @ align_mat.transposed()
            new_r = d_rot @ tgt_rest_rot[bn]
            cur_pos = pb_t.matrix.translation.copy()
            pb_t.matrix = Matrix.Translation(cur_pos) @ new_r.to_4x4()
            bpy.context.view_layer.update()
            pb_t.keyframe_insert(data_path="rotation_quaternion", frame=f)

    # Export animation-only FBX scaled consistently for UE (global_scale=0.01, apply_unit_scale=False)
    out_fbx = os.path.join(EXPORT_DIR, f"{out_name}.fbx")
    bpy.ops.object.select_all(action="DESELECT")
    tgt_arm.select_set(True)
    bpy.context.view_layer.objects.active = tgt_arm
    bpy.ops.export_scene.fbx(
        filepath=out_fbx,
        use_selection=True,
        object_types={"ARMATURE"},
        add_leaf_bones=False,
        bake_anim=True,
        bake_anim_use_all_actions=False,
        bake_anim_use_nla_strips=False,
        axis_forward="-Y",
        axis_up="Z",
        global_scale=0.01,
        apply_unit_scale=False,
        apply_scale_options="FBX_SCALE_NONE",
    )
    print(f"[UAL] Exported {out_fbx} ({os.path.getsize(out_fbx)} bytes)")


if __name__ == "__main__":
    retarget_clip(os.path.join(STAGING_UAL, "UAL1_Standard.fbx"), "Crouch_Idle_Loop", "AS_UAL_Crouch_Idle")
    retarget_clip(os.path.join(STAGING_UAL, "UAL1_Standard.fbx"), "Crouch_Fwd_Loop", "AS_UAL_Crouch_Fwd")
    retarget_clip(os.path.join(STAGING_UAL, "UAL2_Standard.fbx"), "OverhandThrow", "AS_UAL_OverhandThrow")
    print("[UAL] ALL 3 RETARGETED ANIMS EXPORTED!")
