"""Inspect imported soldier/weapon bounds, kneel anim duration, and compute exact hand_r -> weapon_r relative transform."""
import json
import os
import unreal

OUT = r"C:\WW3_Build\Tools\coh_infantry\export\ue_import_report.json"

us = unreal.load_asset("/Game/Characters/Soldiers/SKM_Soldier_US")
op = unreal.load_asset("/Game/Characters/Soldiers/SKM_Soldier_OPFOR")
m4 = unreal.load_asset("/Game/Characters/Weapons/SM_Weapon_M4")
ak = unreal.load_asset("/Game/Characters/Weapons/SM_Weapon_AK")
kn = unreal.load_asset("/Game/Characters/Soldiers/Anims/AS_Rifle_Kneel_Idle")
idle = unreal.load_asset("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS")
skel = unreal.load_asset("/Game/Characters/Mannequins/Meshes/SK_Mannequin")

def bdict(o):
    if not o:
        return None
    b = o.get_bounds()
    return {
        "origin": [round(float(b.origin.x), 2), round(float(b.origin.y), 2), round(float(b.origin.z), 2)],
        "extent": [round(float(b.box_extent.x), 2), round(float(b.box_extent.y), 2), round(float(b.box_extent.z), 2)],
    }

rep = {
    "SKM_Soldier_US": bdict(us),
    "SKM_Soldier_OPFOR": bdict(op),
    "SM_Weapon_M4": bdict(m4),
    "SM_Weapon_AK": bdict(ak),
    "AS_Rifle_Kneel_Idle": {"length": round(float(kn.get_play_length()), 3), "skeleton": kn.get_skeleton().get_path_name() if kn.get_skeleton() else None} if kn else None,
}

if idle:
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_frame(idle, 0, unreal.AnimPoseEvaluationOptions())
    hr = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_r", unreal.AnimPoseSpaces.WORLD)
    hl = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_l", unreal.AnimPoseSpaces.WORLD)
    p_r = hr.translation
    p_l = hl.translation
    fwd = unreal.Vector(p_l.x - p_r.x, p_l.y - p_r.y, p_l.z - p_r.z).normal()
    world_up = unreal.Vector(0.0, 0.0, 1.0)
    right = unreal.MathLibrary.cross_vector_vector(world_up, fwd).normal()
    up_orth = unreal.MathLibrary.cross_vector_vector(fwd, right).normal()
    rot_w = unreal.MathLibrary.make_rot_from_xz(fwd, up_orth)
    sock_w_pos = unreal.Vector(
        p_r.x + fwd.x * 2.5 - up_orth.x * 1.5,
        p_r.y + fwd.y * 2.5 - up_orth.y * 1.5,
        p_r.z + fwd.z * 2.5 - up_orth.z * 1.5,
    )
    sock_w_xf = unreal.Transform(location=sock_w_pos, rotation=rot_w, scale=unreal.Vector(1, 1, 1))
    rel_xf = unreal.MathLibrary.make_relative_transform(sock_w_xf, hr)
    rr = rel_xf.rotation.rotator()
    rep["weapon_r_rel"] = {
        "loc": [round(float(rel_xf.translation.x), 3), round(float(rel_xf.translation.y), 3), round(float(rel_xf.translation.z), 3)],
        "rot_pyr": [round(float(rr.pitch), 3), round(float(rr.yaw), 3), round(float(rr.roll), 3)],
        "hand_r_world": [round(float(p_r.x), 2), round(float(p_r.y), 2), round(float(p_r.z), 2)],
        "hand_l_world": [round(float(p_l.x), 2), round(float(p_l.y), 2), round(float(p_l.z), 2)],
    }

# Also check if we can inspect SKM_Soldier_US material slots & bone match
if us:
    rep["US_mat_slots"] = [str(m.material_slot_name) + "->" + (m.material_interface.get_name() if m.material_interface else "NONE") for m in us.get_editor_property("materials")]
    rep["US_skel"] = us.get_editor_property("skeleton").get_path_name() if us.get_editor_property("skeleton") else None
if op:
    rep["OP_mat_slots"] = [str(m.material_slot_name) + "->" + (m.material_interface.get_name() if m.material_interface else "NONE") for m in op.get_editor_property("materials")]
    rep["OP_skel"] = op.get_editor_property("skeleton").get_path_name() if op.get_editor_property("skeleton") else None

with open(OUT, "w") as f:
    json.dump(rep, f, indent=2)
unreal.log(f"[COH_CHK] {json.dumps(rep)}")
