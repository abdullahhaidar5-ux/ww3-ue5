"""Capture tight close-up & RTS-height verification screenshots of SKM_Soldier_US + M4,
SKM_Soldier_OPFOR + AK in Idle ADS, Walk, Jog, Fire, Kneel-in-cover, and Death poses
on transient preview actors in /Game/Maps/WW3_Main (NO map changes saved!).
Outputs to Saved/Screenshots/WindowsEditor/inf_*.png
"""
import os
import time
import unreal

OUT_DIR = r"C:\WW3_Build\Saved\Screenshots\WindowsEditor"
os.makedirs(OUT_DIR, exist_ok=True)

us_skm = unreal.load_asset("/Game/Characters/Soldiers/SKM_Soldier_US")
op_skm = unreal.load_asset("/Game/Characters/Soldiers/SKM_Soldier_OPFOR")
m4_sm = unreal.load_asset("/Game/Characters/Weapons/SM_Weapon_M4")
ak_sm = unreal.load_asset("/Game/Characters/Weapons/SM_Weapon_AK")

a_idle = unreal.load_asset("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS")
a_walk = unreal.load_asset("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd")
a_jog = unreal.load_asset("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd")
a_fire = unreal.load_asset("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Fire")
a_kneel = unreal.load_asset("/Game/Characters/Soldiers/Anims/AS_Rifle_Kneel_Idle")
a_death = unreal.load_asset("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01")

world = unreal.EditorLevelLibrary.get_editor_world()
spawn_origin = unreal.Vector(0.0, 0.0, 600.0)

# Spawn a clean sand-tinted ground disc below soldiers so shadows & kneel contact are clearly readable
floor_actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, spawn_origin - unreal.Vector(0, 0, 5.0))
floor_sm = unreal.load_asset("/Engine/BasicShapes/Cube")
floor_actor.static_mesh_component.set_static_mesh(floor_sm)
floor_actor.set_actor_scale3d(unreal.Vector(20.0, 20.0, 0.1))

# Dedicated directional sun light for clear inspection
sun = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.DirectionalLight, spawn_origin + unreal.Vector(0, 0, 500))
sun.set_actor_rotation(unreal.Rotator(-42.0, -35.0, 0.0), False)
sun.light_component.set_intensity(4.5)

created = [floor_actor, sun]

manny_skm = unreal.load_asset("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple")

# Lineup: Manny ref + US Idle/Walk/Fire/Kneel + OPFOR Idle/Jog/Kneel/Death
specs = [
    ("Manny_Ref",  manny_skm, m4_sm, a_idle,  0.0,  unreal.Vector(-460, -120, 0), -90.0),
    ("US_Idle",    us_skm, m4_sm, a_idle,  0.0,  unreal.Vector(-320, -120, 0), -90.0),
    ("US_Walk",    us_skm, m4_sm, a_walk,  0.35, unreal.Vector(-180, -120, 0), -90.0),
    ("US_Fire",    us_skm, m4_sm, a_fire,  0.12, unreal.Vector( -40, -120, 0), -90.0),
    ("US_Kneel",   us_skm, m4_sm, a_kneel, 0.20, unreal.Vector( 100, -120, 0), -90.0),
    ("OP_Idle",    op_skm, ak_sm, a_idle,  0.0,  unreal.Vector(-250,  110, 0), -90.0),
    ("OP_Jog",     op_skm, ak_sm, a_jog,   0.30, unreal.Vector(-110,  110, 0), -90.0),
    ("OP_Kneel",   op_skm, ak_sm, a_kneel, 0.20, unreal.Vector(  30,  110, 0), -90.0),
    ("OP_Death",   op_skm, ak_sm, a_death, 1.20, unreal.Vector( 170,  110, 0), -90.0),
]

for label, skm, wep_sm, anim, pos_t, off, yaw in specs:
    if not skm:
        continue
    a = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SkeletalMeshActor, spawn_origin + off, unreal.Rotator(0, yaw, 0))
    sc = a.skeletal_mesh_component
    sc.set_skeletal_mesh_asset(skm)
    sc.set_editor_property("bounds_scale", 3.0)
    sc.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
    if anim:
        sc.override_animation_data(anim, False, False, pos_t, 0.0)
        sc.set_position(pos_t, False)
    if wep_sm:
        wa = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.StaticMeshActor, spawn_origin + off)
        wcomp = wa.static_mesh_component
        wcomp.set_static_mesh(wep_sm)
        wa.attach_to_component(sc, "hand_r", unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.KEEP_RELATIVE, False)
        wa.set_actor_relative_location(unreal.Vector(-2.033, 1.456, -1.498), False, False)
        wa.set_actor_relative_rotation(unreal.Rotator(-1.946, 155.923, 19.465), False, False)
        created.append(wa)
    created.append(a)
    org, ext = a.get_actor_bounds(False)
    unreal.log(f"[SHOWCASE] Spawned {label} loc={a.get_actor_location()} bounds_org={org} bounds_ext={ext}")

# Force a viewport/world tick so ALL skeletal meshes finish posing before capture
unreal.EditorLevelLibrary.editor_invalidate_viewports()
try:
    for _ in range(3):
        unreal.EditorLevelLibrary.editor_invalidate_viewports()
except Exception:
    pass

# Capture via SceneCapture2D + TextureRenderTarget2D so it works cleanly in unattended mode!
rt = unreal.RenderingLibrary.create_render_target2d(world, 1280, 720, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
cap_actor = unreal.EditorLevelLibrary.spawn_actor_from_class(unreal.SceneCapture2D, spawn_origin)
cap = cap_actor.capture_component2d
cap.texture_target = rt
cap.capture_source = unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR
cap.capture_every_frame = False
cap.capture_on_movement = False
created.append(cap_actor)

views = [
    ("inf_lineup_front.png",    spawn_origin + unreal.Vector(-70, -560, 155),  unreal.Vector(-70, 0, 90)),
    ("inf_us_closeup.png",      spawn_origin + unreal.Vector(-110, -340, 130), unreal.Vector(-110, -120, 100)),
    ("inf_opfor_closeup.png",   spawn_origin + unreal.Vector(-40, -130, 130),  unreal.Vector(-40, 110, 95)),
    ("inf_kneel_detail.png",    spawn_origin + unreal.Vector(220, -290, 95),   unreal.Vector(65, -20, 62)),
    ("inf_rts_overview.png",    spawn_origin + unreal.Vector(-60, -760, 640),  unreal.Vector(-60, 0, 60)),
]

for fname, eye, target in views:
    cap_actor.set_actor_location(eye, False, False)
    rot = unreal.MathLibrary.find_look_at_rotation(eye, target)
    cap_actor.set_actor_rotation(rot, False)
    cap.capture_scene()
    unreal.RenderingLibrary.export_render_target(world, rt, OUT_DIR, fname)
    unreal.log(f"[SHOWCASE] Saved {os.path.join(OUT_DIR, fname)}")

for a in created:
    unreal.EditorLevelLibrary.destroy_actor(a)
unreal.log("[SHOWCASE] DONE (zero map modifications!)")
