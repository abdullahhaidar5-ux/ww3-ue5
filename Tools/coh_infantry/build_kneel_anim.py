"""Author a clean one-knee kneeling rifle stance (AS_Rifle_Kneel_Idle.fbx) directly
on the UE 5.8 Manny armature, starting from exported MF_Rifle_Idle_ADS.fbx so the
upper body / hands / weapon grip stay 100% locked to the Mannequin rifle aim!
"""
import math
import os
import bpy
from mathutils import Euler, Matrix, Quaternion, Vector

EXPORT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
MANNY_FBX = os.path.join(EXPORT_DIR, "SKM_Manny_Simple.fbx")
IDLE_FBX = os.path.join(EXPORT_DIR, "MF_Rifle_Idle_ADS.fbx")
OUT_FBX = os.path.join(EXPORT_DIR, "AS_Rifle_Kneel_Idle.fbx")


def set_world_rot_delta(arm, pb, axis_world, angle_deg):
    """Apply a clean world-space rotation delta around pb's head."""
    mat = arm.matrix_world @ pb.matrix
    delta = Matrix.Rotation(math.radians(angle_deg), 4, axis_world)
    new_world = Matrix.Translation(mat.translation) @ delta @ mat.to_3x3().to_4x4()
    pb.matrix = arm.matrix_world.inverted() @ new_world
    bpy.context.view_layer.update()


def build_kneel_pose():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    # Import MF_Rifle_Idle_ADS.fbx (contains the exact Manny armature + ADS animation!)
    bpy.ops.import_scene.fbx(filepath=IDLE_FBX)
    arm = None
    for o in bpy.data.objects:
        if o.type == "ARMATURE":
            arm = o
            break
    if arm is None:
        raise RuntimeError("No armature in MF_Rifle_Idle_ADS.fbx")

    # Print sample pose bone positions at frame 1 so we confirm facing axis
    scene = bpy.context.scene
    scene.frame_set(1)
    bpy.context.view_layer.update()

    # Keep only frame 1 -> build a clean 1.0s (30 frame) breathing kneel idle loop
    action = arm.animation_data.action if arm.animation_data else None
    pb_pelvis = arm.pose.bones.get("pelvis")
    pb_thigh_l = arm.pose.bones.get("thigh_l")
    pb_calf_l = arm.pose.bones.get("calf_l")
    pb_foot_l = arm.pose.bones.get("foot_l")
    pb_thigh_r = arm.pose.bones.get("thigh_r")
    pb_calf_r = arm.pose.bones.get("calf_r")
    pb_foot_r = arm.pose.bones.get("foot_r")
    pb_spine_01 = arm.pose.bones.get("spine_01")

    if not all([pb_pelvis, pb_thigh_l, pb_calf_l, pb_foot_l, pb_thigh_r, pb_calf_r, pb_foot_r]):
        raise RuntimeError(f"Missing leg bones in {list(arm.pose.bones.keys())[:25]}")

    # Record initial world positions of legs/pelvis + upper body rotation
    base_pelvis_world = (arm.matrix_world @ pb_pelvis.matrix).translation.copy()
    base_spine_rot = (arm.matrix_world @ pb_spine_01.matrix).to_3x3().copy() if pb_spine_01 else None
    print(f"[KNEEL] Frame 1 pelvis world={tuple(round(x,3) for x in base_pelvis_world)}, facing -Y in Blender")
    for bn in ("hand_r", "hand_l", "foot_l", "foot_r", "calf_l", "calf_r"):
        pb = arm.pose.bones.get(bn)
        if pb:
            p = (arm.matrix_world @ pb.matrix).translation
            print(f"  {bn}: ({p.x:.3f}, {p.y:.3f}, {p.z:.3f})")

    # Clear existing action keyframes so we author a crisp static-plus-breathing kneel loop
    if arm.animation_data:
        arm.animation_data.action = None
    new_act = bpy.data.actions.new("AS_Rifle_Kneel_Idle")
    if not arm.animation_data:
        arm.animation_data_create()
    arm.animation_data.action = new_act

    # Helper to copy base pose, then apply world-space kneel deltas
    # Manny faces -Y in Blender (X = character's left, +Z = up).
    # Rotating a forward-hanging limb FORWARD (knee raised toward -Y) = negative rotation around +X?
    # Check right-hand rule around +X: +Y -> +Z -> -Y -> -Z. So to swing -Z toward -Y = +X rotation!
    # Wait: (0, 0, -1) rotated +90 deg around +X: y' = -(-1) = +1 (+Y, backward).
    # Rotating -90 deg around +X: y' = -1 (-Y, FORWARD)!
    # Let's double check! Rotation by theta around +X: (x, y cos - z sin, y sin + z cos).
    # For (0, 0, -1): y' = sin(theta), z' = -cos(theta).
    # So theta = -90 deg -> y' = -1 (FORWARD toward -Y!), theta = +90 deg -> y' = +1 (BACKWARD toward +Y!).

    # 1. Drop pelvis straight down 0.42 m (keep subtle forward brace!)
    pelvis_mat = arm.matrix_world @ pb_pelvis.matrix
    pelvis_new = pelvis_mat.copy()
    pelvis_new.translation.z -= 0.42
    pb_pelvis.matrix = arm.matrix_world.inverted() @ pelvis_new
    bpy.context.view_layer.update()

    # Keep upper spine upright & level (undo any pelvis tilt, keep exact ADS rifle aim!)
    if pb_spine_01 and base_spine_rot is not None:
        sm = arm.matrix_world @ pb_spine_01.matrix
        sm_new = Matrix.Translation(sm.translation) @ base_spine_rot.to_4x4()
        pb_spine_01.matrix = arm.matrix_world.inverted() @ sm_new
        bpy.context.view_layer.update()

    # 2. Left leg planted FORWARD (thigh raised forward -86 deg around +X, calf bent straight down +86 deg, foot flat)
    set_world_rot_delta(arm, pb_thigh_l, Vector((1, 0, 0)), -86.0)
    set_world_rot_delta(arm, pb_calf_l, Vector((1, 0, 0)), 86.0)
    # 3. Right leg KNEELING (thigh slightly down/back +12 deg around +X, calf tucked back +82 deg -> shin nearly horizontal!)
    set_world_rot_delta(arm, pb_thigh_r, Vector((1, 0, 0)), 14.0)
    set_world_rot_delta(arm, pb_calf_r, Vector((1, 0, 0)), 78.0)

    # Fine-tune pelvis Z so lowest leg joint (calf_r knee or foot_l sole) sits right on ground (z ~ 0.05-0.08)
    bpy.context.view_layer.update()
    fl = (arm.matrix_world @ pb_foot_l.matrix).translation
    cr_tail = arm.matrix_world @ pb_calf_r.matrix @ Vector((0, 0, 0))
    fr = (arm.matrix_world @ pb_foot_r.matrix).translation
    # Foot bone sits ~8 cm above sole; knee sits ~5 cm above ground pad
    cur_knee_z = cr_tail.z
    print(f"[KNEEL] After bend: foot_l.z={fl.z:.3f}, calf_r.z={cur_knee_z:.3f}, foot_r.z={fr.z:.3f}")
    # Adjust pelvis Z so foot_l sits at z~0.085 (sole on ground!)
    dz = 0.085 - fl.z
    pm = arm.matrix_world @ pb_pelvis.matrix
    pm.translation.z += dz
    pb_pelvis.matrix = arm.matrix_world.inverted() @ pm
    bpy.context.view_layer.update()

    fl2 = (arm.matrix_world @ pb_foot_l.matrix).translation
    fr2 = (arm.matrix_world @ pb_foot_r.matrix).translation
    cr2 = (arm.matrix_world @ pb_calf_r.matrix).translation
    print(f"[KNEEL] Final: pelvis.z={(arm.matrix_world @ pb_pelvis.matrix).translation.z:.3f}, foot_l.z={fl2.z:.3f}, calf_r.z={cr2.z:.3f}, foot_r.z={fr2.z:.3f}")

    # Keyframe subtle breathing across 30 frames (1.0s @ 30fps)
    scene.render.fps = 30
    scene.frame_start = 1
    scene.frame_end = 31
    # Save base matrices of all pose bones
    base_mats = {pb.name: pb.matrix_basis.copy() for pb in arm.pose.bones}
    for f in (1, 16, 31):
        scene.frame_set(f)
        for pb in arm.pose.bones:
            pb.matrix_basis = base_mats[pb.name].copy()
            if pb.name == "spine_02" and f == 16:
                pb.rotation_quaternion = pb.rotation_quaternion @ Euler((math.radians(1.4), 0, 0), "XYZ").to_quaternion()
            pb.keyframe_insert(data_path="location", frame=f)
            pb.keyframe_insert(data_path="rotation_quaternion", frame=f)
            pb.keyframe_insert(data_path="scale", frame=f)

    # Export animation-only FBX cleanly onto Manny bone names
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
    print(f"[KNEEL] Exported {OUT_FBX} ({os.path.getsize(OUT_FBX)} bytes)")


if __name__ == "__main__":
    build_kneel_pose()
