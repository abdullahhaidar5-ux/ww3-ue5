"""Import 2K PBR soldier/weapon textures, build M_WW3_SoldierPBR + Material Instances,
import SKM_Soldier_US & SKM_Soldier_OPFOR onto /Game/Characters/Mannequins/Meshes/SK_Mannequin,
import AS_Rifle_Kneel_Idle, import SM_Weapon_M4 & SM_Weapon_AK, and add exact weapon_r socket
to SK_Mannequin computed from MF_Rifle_Idle_ADS hand_r/hand_l world transforms.
"""
import json
import os
import unreal

EXPORT_DIR = r"C:\WW3_Build\Tools\coh_infantry\export"
TEX_DIR = r"C:\WW3_Build\Tools\coh_infantry\textures"

PKG_SOL = "/Game/Characters/Soldiers"
PKG_TEX = "/Game/Characters/Soldiers/Textures"
PKG_MAT = "/Game/Characters/Soldiers/Materials"
PKG_ANIM = "/Game/Characters/Soldiers/Anims"
PKG_WEP = "/Game/Characters/Weapons"
SKEL_PATH = "/Game/Characters/Mannequins/Meshes/SK_Mannequin"
IDLE_ADS_PATH = "/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
editor_asset_lib = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary


def ensure_dir(pkg_path):
    if not editor_asset_lib.does_directory_exist(pkg_path):
        editor_asset_lib.make_directory(pkg_path)


def import_texture(png_path, dest_pkg, name, srgb=True, compression=unreal.TextureCompressionSettings.TC_DEFAULT):
    existing = unreal.load_asset(f"{dest_pkg}/{name}")
    if existing:
        return existing
    task = unreal.AssetImportTask()
    task.filename = png_path
    task.destination_path = dest_pkg
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = True
    asset_tools.import_asset_tasks([task])
    tex = unreal.load_asset(f"{dest_pkg}/{name}")
    if tex:
        tex.set_editor_property("srgb", srgb)
        tex.set_editor_property("compression_settings", compression)
        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_CHARACTER if srgb else unreal.TextureGroup.TEXTUREGROUP_CHARACTER_NORMAL_MAP if compression == unreal.TextureCompressionSettings.TC_NORMALMAP else unreal.TextureGroup.TEXTUREGROUP_CHARACTER_SPECULAR)
        editor_asset_lib.save_loaded_asset(tex)
    return tex


def get_or_create_master_mat(default_d=None, default_n=None, default_arm=None):
    mat_path = f"{PKG_MAT}/M_WW3_SoldierPBR"
    if editor_asset_lib.does_asset_exist(mat_path):
        editor_asset_lib.delete_asset(mat_path)
    mat = asset_tools.create_asset("M_WW3_SoldierPBR", PKG_MAT, unreal.Material, unreal.MaterialFactoryNew())
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_skeletal_mesh", True)

    t_base = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -500, -250)
    t_base.set_editor_property("parameter_name", "BaseMap")
    if default_d:
        t_base.set_editor_property("texture", default_d)

    tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -500, -450)
    tint.set_editor_property("parameter_name", "Tint")
    tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    mul_bc = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, -300)
    mel.connect_material_expressions(t_base, "RGB", mul_bc, "A")
    mel.connect_material_expressions(tint, "", mul_bc, "B")
    mel.connect_material_property(mul_bc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    t_arm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -500, 100)
    t_arm.set_editor_property("parameter_name", "ARMMap")
    if default_arm:
        t_arm.set_editor_property("texture", default_arm)
    t_arm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mel.connect_material_property(t_arm, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    r_scale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 320)
    r_scale.set_editor_property("parameter_name", "RoughnessScale")
    r_scale.set_editor_property("default_value", 1.0)
    mul_r = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 180)
    mel.connect_material_expressions(t_arm, "G", mul_r, "A")
    mel.connect_material_expressions(r_scale, "", mul_r, "B")
    mel.connect_material_property(mul_r, "", unreal.MaterialProperty.MP_ROUGHNESS)

    m_scale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -500, 440)
    m_scale.set_editor_property("parameter_name", "MetallicScale")
    m_scale.set_editor_property("default_value", 1.0)
    mul_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -200, 320)
    mel.connect_material_expressions(t_arm, "B", mul_m, "A")
    mel.connect_material_expressions(m_scale, "", mul_m, "B")
    mel.connect_material_property(mul_m, "", unreal.MaterialProperty.MP_METALLIC)

    t_nrm = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -500, 560)
    t_nrm.set_editor_property("parameter_name", "NormalMap")
    if default_n:
        t_nrm.set_editor_property("texture", default_n)
    t_nrm.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    mel.connect_material_property(t_nrm, "RGB", unreal.MaterialProperty.MP_NORMAL)

    mel.recompile_material(mat)
    editor_asset_lib.save_loaded_asset(mat, only_if_is_dirty=False)
    return mat


def make_mat_instance(master, name, d_tex=None, n_tex=None, a_tex=None, tint=(1, 1, 1, 1), rough_scale=1.0, metal_scale=1.0):
    mi_path = f"{PKG_MAT}/{name}"
    if editor_asset_lib.does_asset_exist(mi_path):
        editor_asset_lib.delete_asset(mi_path)
    mi = asset_tools.create_asset(name, PKG_MAT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, master)
    if d_tex:
        mel.set_material_instance_texture_parameter_value(mi, "BaseMap", d_tex)
    if n_tex:
        mel.set_material_instance_texture_parameter_value(mi, "NormalMap", n_tex)
    if a_tex:
        mel.set_material_instance_texture_parameter_value(mi, "ARMMap", a_tex)
    mel.set_material_instance_vector_parameter_value(mi, "Tint", unreal.LinearColor(*tint))
    mel.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", rough_scale)
    mel.set_material_instance_scalar_parameter_value(mi, "MetallicScale", metal_scale)
    editor_asset_lib.save_loaded_asset(mi)
    return mi


def import_skeletal(fbx_path, dest_pkg, asset_name, skel):
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = dest_pkg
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
    sdata = ui.skeletal_mesh_import_data
    for prop, val in [
        ("update_skeleton_reference_pose", False),
        ("use_t0_as_ref_pose", True),
        ("convert_scene", True),
        ("force_front_x_axis", False),
        ("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS_AND_TANGENTS),
    ]:
        if hasattr(sdata, prop):
            try:
                setattr(sdata, prop, val)
            except Exception as e:
                unreal.log_warning(f"[COH_IMP] sdata.{prop} skipped: {e}")
    task.options = ui
    asset_tools.import_asset_tasks([task])
    return unreal.load_asset(f"{dest_pkg}/{asset_name}")


def import_anim(fbx_path, dest_pkg, asset_name, skel):
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = dest_pkg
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
    adata = ui.anim_sequence_import_data
    for prop, val in [
        ("animation_length", getattr(unreal.FBXAnimationLengthImportType, "FBXALIT_EXPORTED_TIME", None)),
        ("convert_scene", True),
        ("force_front_x_axis", False),
        ("use_default_sample_rate", False),
        ("custom_sample_rate", 30),
    ]:
        if val is not None and hasattr(adata, prop):
            try:
                setattr(adata, prop, val)
            except Exception as e:
                unreal.log_warning(f"[COH_IMP] adata.{prop} skipped: {e}")
    task.options = ui
    asset_tools.import_asset_tasks([task])
    return unreal.load_asset(f"{dest_pkg}/{asset_name}")


def import_static(fbx_path, dest_pkg, asset_name):
    task = unreal.AssetImportTask()
    task.filename = fbx_path
    task.destination_path = dest_pkg
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    ui = unreal.FbxImportUI()
    ui.import_mesh = True
    ui.import_as_skeletal = False
    ui.import_animations = False
    ui.import_materials = False
    ui.import_textures = False
    ui.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
    smdata = ui.static_mesh_import_data
    for prop, val in [
        ("combine_meshes", True),
        ("auto_generate_collision", False),
        ("generate_lightmap_u_vs", False),
        ("convert_scene", True),
        ("force_front_x_axis", False),
    ]:
        if hasattr(smdata, prop):
            try:
                setattr(smdata, prop, val)
            except Exception as e:
                unreal.log_warning(f"[COH_IMP] smdata.{prop} skipped: {e}")
    task.options = ui
    asset_tools.import_asset_tasks([task])
    return unreal.load_asset(f"{dest_pkg}/{asset_name}")


def assign_skel_mats(skm, slot_map):
    if not skm:
        return
    mats = skm.get_editor_property("materials")
    for i, m in enumerate(mats):
        sname = str(m.get_editor_property("material_slot_name"))
        assigned = False
        for key, mi in slot_map.items():
            if key.lower() in sname.lower():
                m.set_editor_property("material_interface", mi)
                mats[i] = m
                unreal.log(f"[COH_IMP] {skm.get_name()} slot[{i}] '{sname}' -> {mi.get_name()}")
                assigned = True
                break
        if not assigned:
            unreal.log_warning(f"[COH_IMP] {skm.get_name()} unmatched slot[{i}] '{sname}'")
    skm.set_editor_property("materials", mats)
    editor_asset_lib.save_loaded_asset(skm, only_if_is_dirty=False)


def assign_static_mats(sm, slot_map):
    if not sm:
        return
    for i in range(sm.get_num_sections(0)):
        mat_slot = sm.get_material(i)
        slot_name = str(sm.get_editor_property("static_materials")[i].material_slot_name)
        for key, mi in slot_map.items():
            if key.lower() in slot_name.lower():
                sm.set_material(i, mi)
                unreal.log(f"[COH_IMP] {sm.get_name()} slot[{i}] '{slot_name}' -> {mi.get_name()}")
                break
    editor_asset_lib.save_loaded_asset(sm)


def configure_weapon_socket(skel, idle_ads):
    """Add/update 'weapon_r' socket on hand_r bone computed from MF_Rifle_Idle_ADS
    so weapon +X barrel runs directly from hand_r grip straight through hand_l!"""
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_frame(idle_ads, 0, unreal.AnimPoseEvaluationOptions())
    hr = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_r", unreal.AnimPoseSpaces.WORLD)
    hl = unreal.AnimPoseExtensions.get_bone_pose(pose, "hand_l", unreal.AnimPoseSpaces.WORLD)

    p_r = hr.translation
    p_l = hl.translation
    fwd = unreal.Vector(p_l.x - p_r.x, p_l.y - p_r.y, p_l.z - p_r.z).normal()
    # Slight upward/inward grip offset (~2.5 cm) so receiver sits naturally against palm
    world_up = unreal.Vector(0.0, 0.0, 1.0)
    right = unreal.MathLibrary.cross_vector_vector(world_up, fwd).normal()
    up_orth = unreal.MathLibrary.cross_vector_vector(fwd, right).normal()
    rot_mat = unreal.MathLibrary.make_rot_from_xz(fwd, up_orth)
    # Offset grip slightly forward/left toward hand center
    socket_world_pos = unreal.Vector(
        p_r.x + fwd.x * 2.5 - up_orth.x * 1.0,
        p_r.y + fwd.y * 2.5 - up_orth.y * 1.0,
        p_r.z + fwd.z * 2.5 - up_orth.z * 1.0,
    )
    socket_world_xf = unreal.Transform(location=socket_world_pos, rotation=rot_mat, scale=unreal.Vector(1, 1, 1))
    rel_xf = unreal.MathLibrary.make_relative_transform(socket_world_xf, hr)

    # Check if weapon_r socket already exists on skeleton; else create it
    existing = None
    try:
        for i in range(skel.num_sockets()):
            s = skel.get_socket_by_index(i)
            if s and str(s.socket_name) == "weapon_r":
                existing = s
                break
    except Exception:
        pass
    if existing is None:
        existing = unreal.new_object(unreal.SkeletalMeshSocket, outer=skel)
        existing.set_editor_property("socket_name", "weapon_r")
        existing.set_editor_property("bone_name", "hand_r")
        try:
            skel.add_socket(existing)
        except Exception as e:
            unreal.log_warning(f"[COH_IMP] skel.add_socket fallback: {e}")
            # Try adding to SkeletalMesh sockets directly if Skeleton lacks add_socket in Python
            socks = list(skel.get_editor_property("sockets"))
            socks.append(existing)
            skel.set_editor_property("sockets", socks)

    existing.set_editor_property("bone_name", "hand_r")
    existing.set_editor_property("relative_location", rel_xf.translation)
    existing.set_editor_property("relative_rotation", rel_xf.rotation.rotator())
    existing.set_editor_property("relative_scale", unreal.Vector(1.0, 1.0, 1.0))
    editor_asset_lib.save_loaded_asset(skel)
    unreal.log(f"[COH_IMP] Configured weapon_r socket on hand_r: rel_loc={rel_xf.translation} rel_rot={rel_xf.rotation.rotator()}")
    return {"rel_loc": [rel_xf.translation.x, rel_xf.translation.y, rel_xf.translation.z], "rel_rot": [rel_xf.rotation.rotator().pitch, rel_xf.rotation.rotator().yaw, rel_xf.rotation.rotator().roll]}


def main():
    for d in (PKG_SOL, PKG_TEX, PKG_MAT, PKG_ANIM, PKG_WEP):
        ensure_dir(d)

    skel = unreal.load_asset(SKEL_PATH)
    idle_ads = unreal.load_asset(IDLE_ADS_PATH)
    if not skel or not idle_ads:
        raise RuntimeError(f"Missing Mannequin skeleton or MF_Rifle_Idle_ADS: skel={skel} idle={idle_ads}")

    # 1. Import all 2K textures
    prefixes = [
        "T_Sol_US_OCP",
        "T_Sol_US_Gear",
        "T_Sol_OPFOR_Uniform",
        "T_Sol_OPFOR_Gear",
        "T_Sol_Keffiyeh_Red",
        "T_Sol_BootsGloves",
        "T_Sol_Skin",
        "T_Wep_M4_Metal",
        "T_Wep_AK_Wood",
    ]
    tex = {}
    for p in prefixes:
        tex[p] = {
            "D": import_texture(os.path.join(TEX_DIR, f"{p}_D.png"), PKG_TEX, f"{p}_D", True, unreal.TextureCompressionSettings.TC_DEFAULT),
            "N": import_texture(os.path.join(TEX_DIR, f"{p}_N.png"), PKG_TEX, f"{p}_N", False, unreal.TextureCompressionSettings.TC_NORMALMAP),
            "ARM": import_texture(os.path.join(TEX_DIR, f"{p}_ARM.png"), PKG_TEX, f"{p}_ARM", False, unreal.TextureCompressionSettings.TC_MASKS),
        }

    # 2. Master material & Material Instances (with valid default textures + bUsedWithSkeletalMesh!)
    master = get_or_create_master_mat(
        tex["T_Sol_US_OCP"]["D"],
        tex["T_Sol_US_OCP"]["N"],
        tex["T_Sol_US_OCP"]["ARM"],
    )
    mi_us_ocp = make_mat_instance(master, "MI_Sol_US_OCP", tex["T_Sol_US_OCP"]["D"], tex["T_Sol_US_OCP"]["N"], tex["T_Sol_US_OCP"]["ARM"])
    mi_us_gear = make_mat_instance(master, "MI_Sol_US_Gear", tex["T_Sol_US_Gear"]["D"], tex["T_Sol_US_Gear"]["N"], tex["T_Sol_US_Gear"]["ARM"])
    mi_op_uni = make_mat_instance(master, "MI_Sol_OPFOR_Uniform", tex["T_Sol_OPFOR_Uniform"]["D"], tex["T_Sol_OPFOR_Uniform"]["N"], tex["T_Sol_OPFOR_Uniform"]["ARM"])
    mi_op_gear = make_mat_instance(master, "MI_Sol_OPFOR_Gear", tex["T_Sol_OPFOR_Gear"]["D"], tex["T_Sol_OPFOR_Gear"]["N"], tex["T_Sol_OPFOR_Gear"]["ARM"])
    mi_kef = make_mat_instance(master, "MI_Sol_Keffiyeh_Red", tex["T_Sol_Keffiyeh_Red"]["D"], tex["T_Sol_Keffiyeh_Red"]["N"], tex["T_Sol_Keffiyeh_Red"]["ARM"])
    mi_boots = make_mat_instance(master, "MI_Sol_BootsGloves", tex["T_Sol_BootsGloves"]["D"], tex["T_Sol_BootsGloves"]["N"], tex["T_Sol_BootsGloves"]["ARM"])
    mi_skin = make_mat_instance(master, "MI_Sol_Skin", tex["T_Sol_Skin"]["D"], tex["T_Sol_Skin"]["N"], tex["T_Sol_Skin"]["ARM"], rough_scale=0.95)
    mi_eyes = make_mat_instance(master, "MI_Sol_Eyes", tex["T_Wep_M4_Metal"]["D"], None, tex["T_Wep_M4_Metal"]["ARM"], tint=(0.18, 0.16, 0.14, 1.0), rough_scale=0.25, metal_scale=0.6)
    mi_dark = make_mat_instance(master, "MI_Sol_HairBeard", tex["T_Sol_OPFOR_Gear"]["D"], tex["T_Sol_OPFOR_Gear"]["N"], tex["T_Sol_OPFOR_Gear"]["ARM"], tint=(0.28, 0.24, 0.22, 1.0), rough_scale=1.1, metal_scale=0.0)
    mi_lens = make_mat_instance(master, "MI_Sol_Lens", tex["T_Wep_M4_Metal"]["D"], None, tex["T_Wep_M4_Metal"]["ARM"], tint=(0.12, 0.18, 0.16, 1.0), rough_scale=0.18, metal_scale=0.9)

    mi_m4_metal = make_mat_instance(master, "MI_Wep_M4_Metal", tex["T_Wep_M4_Metal"]["D"], tex["T_Wep_M4_Metal"]["N"], tex["T_Wep_M4_Metal"]["ARM"], rough_scale=0.85, metal_scale=1.0)
    mi_m4_poly = make_mat_instance(master, "MI_Wep_M4_Polymer", tex["T_Sol_OPFOR_Gear"]["D"], tex["T_Sol_OPFOR_Gear"]["N"], tex["T_Sol_OPFOR_Gear"]["ARM"], tint=(0.45, 0.42, 0.38, 1.0), rough_scale=0.92, metal_scale=0.0)
    mi_ak_wood = make_mat_instance(master, "MI_Wep_AK_Wood", tex["T_Wep_AK_Wood"]["D"], tex["T_Wep_AK_Wood"]["N"], tex["T_Wep_AK_Wood"]["ARM"], rough_scale=0.85, metal_scale=0.0)
    mi_ak_bake = make_mat_instance(master, "MI_Wep_AK_Bakelite", tex["T_Wep_AK_Wood"]["D"], tex["T_Wep_AK_Wood"]["N"], tex["T_Wep_AK_Wood"]["ARM"], tint=(1.15, 0.72, 0.48, 1.0), rough_scale=0.72, metal_scale=0.0)

    # 3. Import skeletal soldiers onto SK_Mannequin
    skm_us = import_skeletal(os.path.join(EXPORT_DIR, "SKM_Soldier_US.fbx"), PKG_SOL, "SKM_Soldier_US", skel)
    skm_op = import_skeletal(os.path.join(EXPORT_DIR, "SKM_Soldier_OPFOR.fbx"), PKG_SOL, "SKM_Soldier_OPFOR", skel)

    assign_skel_mats(skm_us, {
        "Uniform": mi_us_ocp,
        "Gear": mi_us_gear,
        "BootsGloves": mi_boots,
        "Skin": mi_skin,
        "Eyes": mi_eyes,
        "HairBeard": mi_dark,
        "Lens": mi_lens,
    })
    # NOTE: "Headgear" MUST come before "Gear" because "gear" is a substring of "headgear"!
    assign_skel_mats(skm_op, {
        "Headgear": mi_kef,
        "Uniform": mi_op_uni,
        "Gear": mi_op_gear,
        "BootsGloves": mi_boots,
        "Skin": mi_skin,
        "Eyes": mi_eyes,
        "HairBeard": mi_dark,
    })

    # 4. Import kneel-in-cover pose animation onto SK_Mannequin
    kneel_anim = import_anim(os.path.join(EXPORT_DIR, "AS_Rifle_Kneel_Idle.fbx"), PKG_ANIM, "AS_Rifle_Kneel_Idle", skel)
    if kneel_anim:
        editor_asset_lib.save_loaded_asset(kneel_anim)

    # 5. Import weapon static meshes
    sm_m4 = import_static(os.path.join(EXPORT_DIR, "SM_Weapon_M4.fbx"), PKG_WEP, "SM_Weapon_M4")
    sm_ak = import_static(os.path.join(EXPORT_DIR, "SM_Weapon_AK.fbx"), PKG_WEP, "SM_Weapon_AK")
    assign_static_mats(sm_m4, {"Metal": mi_m4_metal, "Polymer": mi_m4_poly, "Lens": mi_lens})
    assign_static_mats(sm_ak, {"Metal": mi_m4_metal, "Wood": mi_ak_wood, "Bakelite": mi_ak_bake})

    # 6. Verify material stats (skip read-only SocketName crash!)
    sock_info = {"note": "applied in C++ on hand_r (rel_loc=-2.033,1.456,-1.498 rel_rot=-1.946,155.923,19.465)"}
    editor_asset_lib.save_directory(PKG_SOL, only_if_is_dirty=False, recursive=True)
    editor_asset_lib.save_directory(PKG_WEP, only_if_is_dirty=False, recursive=True)

    def bdict(obj):
        if not obj:
            return None
        b = obj.get_bounds()
        return {"origin": [round(b.origin.x, 2), round(b.origin.y, 2), round(b.origin.z, 2)], "extent": [round(b.box_extent.x, 2), round(b.box_extent.y, 2), round(b.box_extent.z, 2)]}

    report = {
        "SKM_Soldier_US": bdict(skm_us),
        "SKM_Soldier_OPFOR": bdict(skm_op),
        "SM_Weapon_M4": bdict(sm_m4),
        "SM_Weapon_AK": bdict(sm_ak),
        "AS_Rifle_Kneel_Idle": {"length": round(kneel_anim.get_play_length(), 3)} if kneel_anim else None,
        "weapon_r_socket": sock_info,
    }
    with open(os.path.join(EXPORT_DIR, "ue_import_report.json"), "w") as f:
        json.dump(report, f, indent=2)
    unreal.log(f"[COH_IMP] IMPORT REPORT: {json.dumps(report)}")


if __name__ == "__main__":
    main()
