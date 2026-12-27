"""Persist MaterialInstance assignments onto SKM_Soldier_US, SKM_Soldier_OPFOR, SM_Weapon_M4, SM_Weapon_AK
and verify by inspecting saved slots directly."""
import unreal

eal = unreal.EditorAssetLibrary

def apply_skel(skm_path, slot_map):
    skm = unreal.load_asset(skm_path)
    if not skm:
        unreal.log_error(f"[FIX_MAT] Missing {skm_path}")
        return
    mats = list(skm.get_editor_property("materials"))
    new_mats = []
    for m in mats:
        sname = str(m.get_editor_property("material_slot_name"))
        mi_path = None
        for key, p in slot_map:
            if key.lower() in sname.lower():
                mi_path = p
                break
        if mi_path:
            mi = unreal.load_asset(mi_path)
            m.set_editor_property("material_interface", mi)
            unreal.log(f"[FIX_MAT] {skm.get_name()} '{sname}' -> {mi.get_name() if mi else 'NULL'}")
        new_mats.append(m)
    skm.set_editor_property("materials", new_mats)
    ok = eal.save_loaded_asset(skm, only_if_is_dirty=False)
    check = [f"{m.get_editor_property('material_slot_name')}->{m.get_editor_property('material_interface').get_name() if m.get_editor_property('material_interface') else 'NONE'}" for m in skm.get_editor_property("materials")]
    unreal.log(f"[FIX_MAT] SAVED {skm.get_name()} ok={ok} slots={check}")

def verify_static(sm_path, slot_map):
    sm = unreal.load_asset(sm_path)
    if not sm:
        return
    for i, sm_mat in enumerate(sm.get_editor_property("static_materials")):
        sname = str(sm_mat.get_editor_property("material_slot_name"))
        for key, p in slot_map:
            if key.lower() in sname.lower():
                mi = unreal.load_asset(p)
                if mi:
                    sm.set_material(i, mi)
                break
    eal.save_loaded_asset(sm, only_if_is_dirty=False)
    check = [f"{i}:{sm.get_material(i).get_name() if sm.get_material(i) else 'NONE'}" for i in range(sm.get_num_sections(0))]
    unreal.log(f"[FIX_MAT] STATIC {sm.get_name()} slots={check}")

apply_skel("/Game/Characters/Soldiers/SKM_Soldier_US", [
    ("Uniform", "/Game/Characters/Soldiers/Materials/MI_Sol_US_OCP"),
    ("BootsGloves", "/Game/Characters/Soldiers/Materials/MI_Sol_BootsGloves"),
    ("Skin", "/Game/Characters/Soldiers/Materials/MI_Sol_Skin"),
    ("Eyes", "/Game/Characters/Soldiers/Materials/MI_Sol_Eyes"),
    ("Gear", "/Game/Characters/Soldiers/Materials/MI_Sol_US_Gear"),
    ("Lens", "/Game/Characters/Soldiers/Materials/MI_Sol_Lens"),
])

apply_skel("/Game/Characters/Soldiers/SKM_Soldier_OPFOR", [
    ("Headgear", "/Game/Characters/Soldiers/Materials/MI_Sol_Keffiyeh_Red"),
    ("Uniform", "/Game/Characters/Soldiers/Materials/MI_Sol_OPFOR_Uniform"),
    ("BootsGloves", "/Game/Characters/Soldiers/Materials/MI_Sol_BootsGloves"),
    ("Skin", "/Game/Characters/Soldiers/Materials/MI_Sol_Skin"),
    ("Eyes", "/Game/Characters/Soldiers/Materials/MI_Sol_Eyes"),
    ("HairBeard", "/Game/Characters/Soldiers/Materials/MI_Sol_HairBeard"),
    ("Gear", "/Game/Characters/Soldiers/Materials/MI_Sol_OPFOR_Gear"),
])

verify_static("/Game/Characters/Weapons/SM_Weapon_M4", [
    ("Metal", "/Game/Characters/Soldiers/Materials/MI_Wep_M4_Metal"),
    ("Polymer", "/Game/Characters/Soldiers/Materials/MI_Wep_M4_Polymer"),
    ("Lens", "/Game/Characters/Soldiers/Materials/MI_Sol_Lens"),
])

verify_static("/Game/Characters/Weapons/SM_Weapon_AK", [
    ("Metal", "/Game/Characters/Soldiers/Materials/MI_Wep_M4_Metal"),
    ("Wood", "/Game/Characters/Soldiers/Materials/MI_Wep_AK_Wood"),
    ("Bakelite", "/Game/Characters/Soldiers/Materials/MI_Wep_AK_Bakelite"),
])

# Also mark SKM_Soldier_US & OPFOR & weapons dirty and explicitly check saved asset
eal.save_directory("/Game/Characters/Soldiers", only_if_is_dirty=False, recursive=True)
eal.save_directory("/Game/Characters/Weapons", only_if_is_dirty=False, recursive=True)
