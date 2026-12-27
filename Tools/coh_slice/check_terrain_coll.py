"""Verify SM_DesertStorm_Terrain collision settings and live line trace hit."""
import unreal

lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
lvl_sub.load_level("/Game/Maps/Slice/L_DesertStorm")
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

for act in eas.get_all_level_actors():
    if act.get_actor_label() == "Terrain_DesertStorm":
        smc = act.get_component_by_class(unreal.StaticMeshComponent)
        sm = smc.get_editor_property("static_mesh")
        body = sm.get_editor_property("body_setup")
        print("Terrain SM:", sm.get_name())
        print("  collision_trace_flag:", body.get_editor_property("collision_trace_flag"))
        print("  smc collision_enabled:", smc.get_collision_enabled())
        print("  smc collision_object_type:", smc.get_collision_object_type())
        print("  smc collision_profile:", smc.get_collision_profile_name())
        print("  bounds:", act.get_actor_bounds(False))
        # Ensure BlockAll + QueryAndPhysics + WorldStatic + CTF_USE_COMPLEX_AS_SIMPLE
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        sm.set_editor_property("body_setup", body)
        unreal.EditorAssetLibrary.save_loaded_asset(sm)
        smc.set_collision_profile_name("BlockAll")
        smc.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
        smc.set_collision_object_type(unreal.CollisionChannel.ECC_WORLD_STATIC)
        print("  After fix -> profile:", smc.get_collision_profile_name(), "enabled:", smc.get_collision_enabled())

# Also test trace!
hit = unreal.SystemLibrary.line_trace_single(
    world,
    unreal.Vector(-15500.0, 1000.0, 5000.0),
    unreal.Vector(-15500.0, 1000.0, -5000.0),
    unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
    True,
    [],
    unreal.DrawDebugTrace.NONE,
    True,
)
print("TRACE(-15500,1000) ->", hit)

# Also fix M_BurntHulk missing Nanite usage flag!
mh = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Desert/Materials/M_BurntHulk")
if isinstance(mh, unreal.Material):
    mh.set_editor_property("used_with_nanite", True)
    unreal.MaterialEditingLibrary.recompile_material(mh)
    unreal.EditorAssetLibrary.save_loaded_asset(mh)
    print("Fixed M_BurntHulk used_with_nanite=True")

# Save level if changed
lvl_sub.save_current_level()
print("DONE")
