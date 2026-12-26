import json
import unreal

eal = unreal.EditorAssetLibrary
out = {}
for key in ("sol_m", "sol_w", "sol_e"):
    pkg = f"/Game/ImportedFromBrowser/Models/{key}/{key}/SkeletalMeshes/{key}"
    if eal.does_asset_exist(pkg):
        sk = eal.load_asset(pkg)
        skel = sk.get_editor_property("skeleton")
        ref_bones = []
        try:
            # Query reference skeleton bone names via SkeletalMesh/Skeleton API
            for i in range(120):
                bn = skel.get_bone_name(i) if hasattr(skel, "get_bone_name") else None
                if bn is None:
                    break
                ref_bones.append(str(bn))
        except Exception:
            pass
        # Fallback via PhysicsAsset / PoseableMeshComponent inspection or EditorSkeletalMeshLibrary
        if not ref_bones:
            try:
                num_bones = unreal.SkeletalMeshEditorSubsystem().get_skeleton_bone_count(sk) if hasattr(unreal, "SkeletalMeshEditorSubsystem") else 0
                out[key + "_bone_count"] = num_bones
            except Exception as e:
                out[key + "_err"] = str(e)
        # Try spawning a transient PoseableMeshComponent in editor world or reading via get_num_bones
        try:
            pa_pkg = f"/Game/ImportedFromBrowser/Models/{key}/{key}/SkeletalMeshes/{key}_PhysicsAsset"
            pa = eal.load_asset(pa_pkg) if eal.does_asset_exist(pa_pkg) else None
            if pa:
                bodies = pa.get_editor_property("skeletal_body_setups")
                out[key + "_phys_bones"] = [str(b.get_editor_property("bone_name")) for b in bodies]
        except Exception as e:
            out[key + "_phys_err"] = str(e)
        try:
            b = sk.get_bounds()
            out[key + "_bounds"] = [round(b.box_extent.x*2, 2), round(b.box_extent.y*2, 2), round(b.box_extent.z*2, 2)]
            out[key + "_mats"] = [str(m.material_slot_name) for m in sk.get_editor_property("materials")]
        except Exception as e:
            out[key + "_b_err"] = str(e)
        out[key + "_bones"] = ref_bones

# Also check if any AnimSequence assets exist in Content/ImportedFromBrowser/Models
ar = unreal.AssetRegistryHelpers.get_asset_registry()
anims = []
for ad in ar.get_assets(unreal.ARFilter(class_names=["AnimSequence"], package_paths=["/Game"])):
    anims.append(str(ad.package_name))
out["anim_sequences"] = anims

with open(r"C:\WW3_Build\_Staging\Logs\skel_inspect.json", "w") as f:
    json.dump(out, f, indent=2)
unreal.log("[SkelInspect] " + json.dumps(out))
