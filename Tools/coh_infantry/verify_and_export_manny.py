"""Verify /Game/Characters/Mannequins assets load cleanly and export Manny SKM + ref anims to FBX."""
import json
import os
import unreal

OUT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
os.makedirs(OUT_DIR, exist_ok=True)

ANIM_PATHS = [
    "/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS",
    "/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Fire",
    "/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Reload",
    "/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_DryFire",
    "/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Equip",
    "/Game/Characters/Mannequins/Anims/Rifle/AIM/AO_Rifle",
    "/Game/Characters/Mannequins/Anims/Rifle/AIM/MM_Rifle_Idle_ADS_AO_CC",
    "/Game/Characters/Mannequins/Anims/Rifle/AIM/MM_Rifle_Idle_ADS_AO_CD",
    "/Game/Characters/Mannequins/Anims/Rifle/AIM/MM_Rifle_Idle_ADS_AO_CU",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Right",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd_Right",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd_Right",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Right",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd_Right",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd_Left",
    "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd_Right",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Back_01",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_02",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_03",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Left_01",
    "/Game/Characters/Mannequins/Anims/Death/MM_Death_Right_01",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Back_Med_01",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Hvy_01",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_01",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_02",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_03",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_04",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Med_01",
    "/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Med_02",
]

report = {"loaded_meshes": {}, "loaded_anims": {}, "missing": [], "sockets": [], "exports": {}}

skm = unreal.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")
skel = unreal.load_asset("/Game/Characters/Mannequins/Meshes/SK_Mannequin")

if skm:
    b = skm.get_bounds()
    report["loaded_meshes"]["SKM_Manny_Simple"] = {
        "class": skm.get_class().get_name(),
        "skeleton": skm.get_editor_property("skeleton").get_path_name() if skm.get_editor_property("skeleton") else None,
        "origin": [float(b.origin.x), float(b.origin.y), float(b.origin.z)],
        "extent": [float(b.box_extent.x), float(b.box_extent.y), float(b.box_extent.z)],
    }
    unreal.log(f"[COH_INF] SKM_Manny_Simple loaded bounds origin={b.origin} extent={b.box_extent}")
else:
    report["missing"].append("SKM_Manny_Simple")

if skel:
    report["loaded_meshes"]["SK_Mannequin"] = {"class": skel.get_class().get_name()}
    try:
        num_sockets = skel.num_sockets() if hasattr(skel, "num_sockets") else 0
        for i in range(num_sockets):
            s = skel.get_socket_by_index(i)
            if s:
                report["sockets"].append({"name": str(s.socket_name), "bone": str(s.bone_name)})
    except Exception as e:
        report["sockets_error"] = str(e)
    # Try reference pose bone names/transforms via SkeletalMesh/AnimPose if available
    try:
        ref_pose = unreal.AnimPoseExtensions.get_reference_pose(skel)
        if ref_pose:
            bnames = unreal.AnimPoseExtensions.get_bone_names(ref_pose)
            bones_info = {}
            for bn in bnames:
                t = unreal.AnimPoseExtensions.get_bone_pose(ref_pose, bn, unreal.AnimPoseSpaces.WORLD)
                bones_info[str(bn)] = {
                    "loc": [round(float(t.translation.x), 3), round(float(t.translation.y), 3), round(float(t.translation.z), 3)],
                    "rot": [round(float(t.rotation.x), 4), round(float(t.rotation.y), 4), round(float(t.rotation.z), 4), round(float(t.rotation.w), 4)],
                }
            with open(os.path.join(OUT_DIR, "manny_skeleton_info.json"), "w") as f:
                json.dump({"bone_count": len(bnames), "bones": bones_info}, f, indent=2)
            unreal.log(f"[COH_INF] Wrote {len(bnames)} bone transforms to manny_skeleton_info.json")
    except Exception as e:
        unreal.log_warning(f"[COH_INF] ref_pose export skipped: {e}")
else:
    report["missing"].append("SK_Mannequin")

for p in ANIM_PATHS:
    a = unreal.load_asset(p)
    name = p.split("/")[-1]
    if a:
        entry = {"class": a.get_class().get_name(), "path": a.get_path_name()}
        if isinstance(a, unreal.AnimSequenceBase):
            entry["length"] = round(float(a.get_play_length()), 3)
            sk = a.get_skeleton()
            entry["skeleton"] = sk.get_path_name() if sk else None
            # Also sample hand_r transform in idle pose so we know weapon socket alignment!
            if name == "MF_Rifle_Idle_ADS":
                try:
                    pose = unreal.AnimPoseExtensions.get_anim_pose_at_frame(a, 0, unreal.AnimPoseEvaluationOptions())
                    hr = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_r", unreal.AnimPoseSpaces.WORLD)
                    hl = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_l", unreal.AnimPoseSpaces.WORLD)
                    entry["hand_r_world"] = {
                        "loc": [round(float(hr.translation.x), 3), round(float(hr.translation.y), 3), round(float(hr.translation.z), 3)],
                        "rot": [round(float(hr.rotation.x), 4), round(float(hr.rotation.y), 4), round(float(hr.rotation.z), 4), round(float(hr.rotation.w), 4)],
                    }
                    entry["hand_l_world"] = {
                        "loc": [round(float(hl.translation.x), 3), round(float(hl.translation.y), 3), round(float(hl.translation.z), 3)],
                        "rot": [round(float(hl.rotation.x), 4), round(float(hl.rotation.y), 4), round(float(hl.rotation.z), 4), round(float(hl.rotation.w), 4)],
                    }
                except Exception as e:
                    entry["pose_sample_err"] = str(e)
        report["loaded_anims"][name] = entry
    else:
        report["missing"].append(p)
        unreal.log_error(f"[COH_INF] MISSING asset: {p}")


def export_fbx(asset_obj, out_file):
    if not asset_obj:
        return False
    task = unreal.AssetExportTask()
    task.object = asset_obj
    task.filename = out_file
    task.automated = True
    task.prompt = False
    task.replace_identical = True
    opts = unreal.FbxExportOption()
    opts.ascii = False
    opts.export_preview_mesh = False
    opts.collision = False
    opts.level_of_detail = False
    opts.export_local_time = True
    opts.force_front_x_axis = False
    opts.map_skeletal_motion_to_root = False
    opts.vertex_color = False
    opts.export_morph_targets = False
    opts.fbx_export_compatibility = unreal.FbxExportCompatibility.FBX_2020
    task.options = opts
    ok = unreal.Exporter.run_asset_export_task(task)
    unreal.log(f"[COH_INF] Export {out_file}: ok={ok} exists={os.path.exists(out_file)}")
    return bool(ok and os.path.exists(out_file))


with open(os.path.join(OUT_DIR, "manny_verify_report.json"), "w") as f:
    json.dump(report, f, indent=2)

if skm:
    report["exports"]["SKM_Manny_Simple.fbx"] = export_fbx(skm, os.path.join(OUT_DIR, "SKM_Manny_Simple.fbx"))

for anim_name, anim_path in [
    ("MF_Rifle_Idle_ADS", "/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS"),
    ("MF_Rifle_Walk_Fwd", "/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd"),
    ("MF_Rifle_Jog_Fwd", "/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd"),
]:
    a = unreal.load_asset(anim_path)
    if a:
        report["exports"][f"{anim_name}.fbx"] = export_fbx(a, os.path.join(OUT_DIR, f"{anim_name}.fbx"))

with open(os.path.join(OUT_DIR, "manny_verify_report.json"), "w") as f:
    json.dump(report, f, indent=2)

unreal.log(f"[COH_INF] Verification complete: {len(report['loaded_anims'])}/{len(ANIM_PATHS)} anims loaded, {len(report['missing'])} missing.")
