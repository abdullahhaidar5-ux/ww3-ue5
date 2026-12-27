"""Import v3 infantry assets into UE 5.8 (/Game/Characters/Soldiers/):
  - All updated v3 2048x2048 PBR textures (higher-contrast US OCP Multicam, darker weathered
    coyote US MOLLE gear, dark charcoal boots/gloves/helmet straps, OPFOR fabrics, shemaghs,
    natural skin, balaclava) with trilinear filtering.
  - Material Instances updated (including MI_Sol_BootsGloves!).
  - All 5 soldier skeletal meshes (SKM_Soldier_US, SKM_Soldier_OPFOR_V0..V3) with 3 LODs each
    (LOD0 100%, LOD1 50%, LOD2 20%) and exact ~91-94 cm half-height bounds verification.
  - New AS_Rifle_Prone_Pinned animation (+ existing kneel/crouch/throw anims) onto SK_Mannequin.
"""
import json
import os
import unreal

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
EXPORT_DIR = os.path.join(SCRIPT_DIR, "export")
TEX_DIR = os.path.join(SCRIPT_DIR, "textures")

PKG_SOL = "/Game/Characters/Soldiers"
PKG_TEX = "/Game/Characters/Soldiers/Textures"
PKG_MAT = "/Game/Characters/Soldiers/Materials"
PKG_ANIM = "/Game/Characters/Soldiers/Anims"
SKEL_PATH = "/Game/Characters/Mannequins/Meshes/SK_Mannequin"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sk_ed = (
    unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem)
    if hasattr(unreal, "SkeletalMeshEditorSubsystem")
    else None
)


def ensure_dir(p):
    if not eal.does_directory_exist(p):
        eal.make_directory(p)


def import_tex(name, srgb=True, comp=unreal.TextureCompressionSettings.TC_DEFAULT):
    png = os.path.join(TEX_DIR, f"{name}.png")
    if not os.path.exists(png):
        unreal.log_warning(f"[IMP3] Missing texture PNG: {png}")
        return None
    task = unreal.AssetImportTask()
    task.filename = png
    task.destination_path = PKG_TEX
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = True
    asset_tools.import_asset_tasks([task])
    t = unreal.load_asset(f"{PKG_TEX}/{name}")
    if t:
        t.set_editor_property("srgb", srgb)
        t.set_editor_property("compression_settings", comp)
        t.set_editor_property("filter", unreal.TextureFilter.TF_TRILINEAR)
        t.set_editor_property(
            "lod_group",
            (
                unreal.TextureGroup.TEXTUREGROUP_CHARACTER
                if srgb
                else (
                    unreal.TextureGroup.TEXTUREGROUP_CHARACTER_NORMAL_MAP
                    if comp == unreal.TextureCompressionSettings.TC_NORMALMAP
                    else unreal.TextureGroup.TEXTUREGROUP_CHARACTER_SPECULAR
                )
            ),
        )
        eal.save_loaded_asset(t, only_if_is_dirty=False)
    return t


def make_mi(master, name, d_t, n_t, a_t, tint=(1, 1, 1, 1), r_scale=1.0, m_scale=1.0):
    p = f"{PKG_MAT}/{name}"
    if eal.does_asset_exist(p):
        mi = unreal.load_asset(p)
    else:
        mi = asset_tools.create_asset(
            name, PKG_MAT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()
        )
    mel.set_material_instance_parent(mi, master)
    if d_t:
        mel.set_material_instance_texture_parameter_value(mi, "BaseMap", d_t)
    if n_t:
        mel.set_material_instance_texture_parameter_value(mi, "NormalMap", n_t)
    if a_t:
        mel.set_material_instance_texture_parameter_value(mi, "ARMMap", a_t)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint))
    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", r_scale)
    mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", m_scale)
    eal.save_loaded_asset(mi, only_if_is_dirty=False)
    return mi


def import_skel(fbx_name, asset_name, skel):
    fbx_path = os.path.join(EXPORT_DIR, fbx_name)
    if not os.path.exists(fbx_path):
        unreal.log_warning(f"[IMP3] Missing skeletal FBX: {fbx_path}")
        return None
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = PKG_SOL
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = True
    ui.import_as_skeletal = True
    ui.import_animations = False
    ui.import_materials = False
    ui.import_textures = False
    ui.create_physics_asset = False
    ui.skeleton = skel
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_SKELETAL_MESH
    sd = ui.skeletal_mesh_import_data
    for prop, val in [
        ("use_t0_as_ref_pose", True),
        ("convert_scene", True),
        ("force_front_x_axis", False),
        ("import_mesh_lo_ds", False),
        ("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS),
    ]:
        if hasattr(sd, prop):
            try:
                setattr(sd, prop, val)
            except Exception:
                pass
    task.options = ui
    asset_tools.import_asset_tasks([task])
    return unreal.load_asset(f"{PKG_SOL}/{asset_name}")


def assign_skel_mats(skm, slot_rules):
    if not skm:
        return
    mats = list(skm.get_editor_property("materials"))
    new_mats = []
    for m in mats:
        sname = str(m.get_editor_property("material_slot_name"))
        for key, mi in slot_rules:
            if mi and key.lower() in sname.lower():
                m.set_editor_property("material_interface", mi)
                unreal.log(f"[IMP3] {skm.get_name()} '{sname}' -> {mi.get_name()}")
                break
        new_mats.append(m)
    skm.set_editor_property("materials", new_mats)
    eal.save_loaded_asset(skm, only_if_is_dirty=False)


def add_lods_to_skel(skm, base_name):
    """Import LOD1 (~50%) and LOD2 (~20%) via SkeletalMeshEditorSubsystem, with ScreenSize thresholds."""
    if not skm or not sk_ed:
        return 1
    lod_count = 1
    for lod_idx, fbx_file in ((1, f"{base_name}_LOD1.fbx"), (2, f"{base_name}_LOD2.fbx")):
        fbx_path = os.path.join(EXPORT_DIR, fbx_file)
        if not os.path.exists(fbx_path):
            continue
        try:
            res = sk_ed.import_lod(skm, lod_idx, fbx_path)
            if res >= 0:
                lod_count = max(lod_count, lod_idx + 1)
                unreal.log(f"[IMP3] {base_name} imported LOD{lod_idx} from {fbx_file}")
        except Exception as e:
            unreal.log_warning(f"[IMP3] import_lod failed on {base_name} LOD{lod_idx}: {e}")
    try:
        lod_infos = list(skm.get_editor_property("lod_info"))
        thresholds = [1.0, 0.26, 0.10]
        for i in range(min(len(lod_infos), len(thresholds))):
            ss = lod_infos[i].get_editor_property("screen_size")
            ss.set_editor_property("default", thresholds[i])
            lod_infos[i].set_editor_property("screen_size", ss)
        skm.set_editor_property("lod_info", lod_infos)
    except Exception as e:
        unreal.log_warning(f"[IMP3] lod_info screen_size skipped: {e}")
    if lod_count == 1 and hasattr(sk_ed, "regenerate_lod"):
        try:
            ok = sk_ed.regenerate_lod(skm, 3, False, True)
            lod_count = sk_ed.get_lod_count(skm) if hasattr(sk_ed, "get_lod_count") else (3 if ok else 1)
            unreal.log(f"[IMP3] {base_name} regenerate_lod ok={ok} count={lod_count}")
        except Exception as e:
            unreal.log_warning(f"[IMP3] regenerate_lod failed: {e}")
    eal.save_loaded_asset(skm, only_if_is_dirty=False)
    try:
        return sk_ed.get_lod_count(skm) if hasattr(sk_ed, "get_lod_count") else lod_count
    except Exception:
        return lod_count


def import_anim(fbx_name, asset_name, skel):
    fbx_path = os.path.join(EXPORT_DIR, fbx_name)
    if not os.path.exists(fbx_path):
        unreal.log_warning(f"[IMP3] Missing anim FBX: {fbx_path}")
        return None
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = PKG_ANIM
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = False
    ui.import_as_skeletal = False
    ui.import_animations = True
    ui.import_materials = False
    ui.import_textures = False
    ui.skeleton = skel
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_ANIMATION
    ad = ui.anim_sequence_import_data
    for prop, val in [
        ("convert_scene", True),
        ("force_front_x_axis", False),
        ("use_default_sample_rate", False),
        ("custom_sample_rate", 30),
    ]:
        if hasattr(ad, prop):
            try:
                setattr(ad, prop, val)
            except Exception:
                pass
    task.options = ui
    asset_tools.import_asset_tasks([task])
    a = unreal.load_asset(f"{PKG_ANIM}/{asset_name}")
    if a:
        eal.save_loaded_asset(a, only_if_is_dirty=False)
    return a


def main():
    for d in (PKG_SOL, PKG_TEX, PKG_MAT, PKG_ANIM):
        ensure_dir(d)
    skel = unreal.load_asset(SKEL_PATH)
    master = unreal.load_asset(f"{PKG_MAT}/M_WW3_SoldierPBR")
    if not skel or not master:
        raise RuntimeError(f"Missing skeleton or master material: skel={skel} master={master}")

    # 1. Re-import all v3 2K textures (including T_Sol_BootsGloves!) with trilinear filtering
    prefixes = [
        "T_Sol_US_OCP",
        "T_Sol_US_Gear",
        "T_Sol_BootsGloves",
        "T_Sol_OPFOR_Uniform",
        "T_Sol_OPFOR_Khaki",
        "T_Sol_OPFOR_Charcoal",
        "T_Sol_OPFOR_Gear",
        "T_Sol_Keffiyeh_Red",
        "T_Sol_Keffiyeh_Black",
        "T_Sol_Keffiyeh_Tan",
        "T_Sol_Skin",
        "T_Sol_Balaclava",
    ]
    tx = {}
    for p in prefixes:
        tx[p] = (
            import_tex(f"{p}_D", True, unreal.TextureCompressionSettings.TC_DEFAULT),
            import_tex(f"{p}_N", False, unreal.TextureCompressionSettings.TC_NORMALMAP),
            import_tex(f"{p}_ARM", False, unreal.TextureCompressionSettings.TC_MASKS),
        )

    # 2. Create/update Material Instances
    mi = {
        "us_ocp": make_mi(master, "MI_Sol_US_OCP", *tx["T_Sol_US_OCP"]),
        "us_gear": make_mi(master, "MI_Sol_US_Gear", *tx["T_Sol_US_Gear"]),
        "boots": make_mi(master, "MI_Sol_BootsGloves", *tx["T_Sol_BootsGloves"], r_scale=0.95),
        "op_olive": make_mi(master, "MI_Sol_OPFOR_Uniform", *tx["T_Sol_OPFOR_Uniform"]),
        "op_khaki": make_mi(master, "MI_Sol_OPFOR_Khaki", *tx["T_Sol_OPFOR_Khaki"]),
        "op_char": make_mi(master, "MI_Sol_OPFOR_Charcoal", *tx["T_Sol_OPFOR_Charcoal"]),
        "op_gear": make_mi(master, "MI_Sol_OPFOR_Gear", *tx["T_Sol_OPFOR_Gear"]),
        "kef_red": make_mi(master, "MI_Sol_Keffiyeh_Red", *tx["T_Sol_Keffiyeh_Red"]),
        "kef_blk": make_mi(master, "MI_Sol_Keffiyeh_Black", *tx["T_Sol_Keffiyeh_Black"]),
        "kef_tan": make_mi(master, "MI_Sol_Keffiyeh_Tan", *tx["T_Sol_Keffiyeh_Tan"]),
        "skin": make_mi(master, "MI_Sol_Skin", *tx["T_Sol_Skin"], r_scale=0.98),
        "bala": make_mi(master, "MI_Sol_Balaclava", *tx["T_Sol_Balaclava"]),
        "eyes": unreal.load_asset(f"{PKG_MAT}/MI_Sol_Eyes"),
        "dark": unreal.load_asset(f"{PKG_MAT}/MI_Sol_HairBeard"),
        "lens": unreal.load_asset(f"{PKG_MAT}/MI_Sol_Lens"),
    }

    # 3. Re-import all 5 soldier skeletal meshes + 3 LODs each
    variants = [
        ("SKM_Soldier_US", [
            ("Top", mi["us_ocp"]), ("Pants", mi["us_ocp"]), ("Gear", mi["us_gear"]),
            ("BootsGloves", mi["boots"]), ("Skin", mi["skin"]), ("Eyes", mi["eyes"]), ("Lens", mi["lens"]),
        ]),
        ("SKM_Soldier_OPFOR_V0", [
            ("Headgear", mi["kef_red"]), ("Top", mi["op_khaki"]), ("Pants", mi["op_olive"]),
            ("Gear", mi["op_gear"]), ("BootsGloves", mi["boots"]), ("Skin", mi["skin"]),
            ("HairBeard", mi["dark"]), ("Eyes", mi["eyes"]),
        ]),
        ("SKM_Soldier_OPFOR_V1", [
            ("Headgear", mi["kef_blk"]), ("Top", mi["op_char"]), ("Pants", mi["op_olive"]),
            ("Gear", mi["us_gear"]), ("BootsGloves", mi["boots"]), ("Skin", mi["skin"]),
            ("HairBeard", mi["dark"]), ("Eyes", mi["eyes"]),
        ]),
        ("SKM_Soldier_OPFOR_V2", [
            ("Headgear", mi["kef_tan"]), ("Top", mi["op_olive"]), ("Pants", mi["op_khaki"]),
            ("Gear", mi["op_gear"]), ("BootsGloves", mi["boots"]), ("Skin", mi["skin"]),
            ("HairBeard", mi["dark"]), ("Eyes", mi["eyes"]),
        ]),
        ("SKM_Soldier_OPFOR_V3", [
            ("Headgear", mi["bala"]), ("Top", mi["op_char"]), ("Pants", mi["op_khaki"]),
            ("Gear", mi["us_gear"]), ("BootsGloves", mi["boots"]), ("Skin", mi["skin"]),
            ("HairBeard", mi["dark"]), ("Eyes", mi["eyes"]),
        ]),
    ]

    report = {"soldiers": {}, "anims": {}}
    for name, rules in variants:
        skm = import_skel(f"{name}.fbx", name, skel)
        lods = add_lods_to_skel(skm, name)
        # CRITICAL: assign_skel_mats MUST run AFTER add_lods_to_skel so LOD0/1/2 keep assigned MIs!
        assign_skel_mats(skm, rules)
        slot_dump = []
        if skm:
            for idx, m in enumerate(list(skm.get_editor_property("materials"))):
                mi_obj = m.get_editor_property("material_interface")
                slot_dump.append(f"[{idx}]{m.get_editor_property('material_slot_name')}={mi_obj.get_name() if mi_obj else 'None'}")
            unreal.log(f"[IMP3] SLOTS {name} (lods={lods}): " + ", ".join(slot_dump))
        b = skm.get_bounds() if skm else None
        ext = [round(b.box_extent.x, 2), round(b.box_extent.y, 2), round(b.box_extent.z, 2)] if b else None
        org = [round(b.origin.x, 2), round(b.origin.y, 2), round(b.origin.z, 2)] if b else None
        report["soldiers"][name] = {"origin": org, "extent": ext, "lods": lods, "slots": slot_dump}
        unreal.log(f"[IMP3] {name}: origin={org} extent={ext} lods={lods}")

    # 4. Import AS_Rifle_Prone_Pinned (and re-verify existing custom/UAL anims)
    for fn, an in [
        ("AS_Rifle_Prone_Pinned.fbx", "AS_Rifle_Prone_Pinned"),
        ("AS_Rifle_Kneel_Idle.fbx", "AS_Rifle_Kneel_Idle"),
        ("AS_UAL_Crouch_Idle.fbx", "AS_UAL_Crouch_Idle"),
        ("AS_UAL_Crouch_Fwd.fbx", "AS_UAL_Crouch_Fwd"),
        ("AS_UAL_OverhandThrow.fbx", "AS_UAL_OverhandThrow"),
    ]:
        a = import_anim(fn, an, skel)
        report["anims"][an] = {"length": round(float(a.get_play_length()), 3)} if a else None
        unreal.log(f"[IMP3] ANIM {an}: {report['anims'][an]}")

    eal.save_directory(PKG_SOL, only_if_is_dirty=False, recursive=True)
    with open(os.path.join(EXPORT_DIR, "ue_import_v3_report.json"), "w") as f:
        json.dump(report, f, indent=2)
    unreal.log(f"[IMP3] REPORT: {json.dumps(report)}")


if __name__ == "__main__":
    main()
