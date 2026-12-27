"""Print exact AWW3Entity locations/meshes/visibility and terrain trace impact point in PIE."""
import unreal

state = {"t": 0.0, "done": False, "handle": None}

def _tick(dt):
    state["t"] += dt
    if state["done"] or state["t"] < 6.0:
        return
    ue_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    pw = ue_sub.get_game_world()
    if not pw:
        return
    state["done"] = True
    print("=== DIAG SPAWNS IN PIE ===")
    for xm, ym in [(-155.0, 10.0), (180.0, -15.0), (0.0, 0.0)]:
        hit = unreal.SystemLibrary.line_trace_single(
            pw,
            unreal.Vector(xm * 100.0, ym * 100.0, 6000.0),
            unreal.Vector(xm * 100.0, ym * 100.0, -6000.0),
            unreal.TraceTypeQuery.ECC_VISIBILITY,
            True, [], unreal.DrawDebugTrace.NONE, True,
        )
        print(f"PIE TRACE({xm},{ym}): {hit.to_tuple() if hit else None}")

    # List AWW3Entity actors
    ents = unreal.GameplayStatics.get_all_actors_of_class(pw, unreal.load_class(None, "/Script/WW3.WW3Entity"))
    print(f"TOTAL AWW3Entity actors: {len(ents)}")
    for e in ents[:20]:
        loc = e.get_actor_location()
        sc = e.get_actor_scale3d()
        smc = e.get_component_by_class(unreal.StaticMeshComponent)
        sm_name = smc.get_editor_property("static_mesh").get_name() if (smc and smc.get_editor_property("static_mesh")) else "None"
        print(f"  ENT {e.get_name()} loc=({loc.x:.0f},{loc.y:.0f},{loc.z:.0f}) scale=({sc.x:.2f},{sc.y:.2f},{sc.z:.2f}) hidden={e.is_hidden()} sm={sm_name}")

    # Check player camera too
    pc = unreal.GameplayStatics.get_player_controller(pw, 0)
    if pc:
        cm = pc.player_camera_manager
        if cm:
            cl = cm.get_camera_location()
            cr = cm.get_camera_rotation()
            print(f"CAM loc=({cl.x:.0f},{cl.y:.0f},{cl.z:.0f}) rot=({cr.pitch:.1f},{cr.yaw:.1f},{cr.roll:.1f})")

    # Check Terrain_DesertStorm_Collider
    for a in unreal.GameplayStatics.get_all_actors_of_class(pw, unreal.StaticMeshActor):
        if "Collider" in a.get_actor_label() or "Terrain_DesertStorm" in a.get_actor_label():
            c = a.get_component_by_class(unreal.StaticMeshComponent)
            print(f"TERRAIN {a.get_actor_label()} hidden={a.is_hidden()} coll_en={c.get_collision_enabled()} obj={c.get_collision_object_type()}")

    unreal.unregister_slate_post_tick_callback(state["handle"])
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_end_play()
    unreal.SystemLibrary.quit_editor()

def main():
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level("/Game/Maps/Slice/L_DesertStorm")
    ws = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_world_settings()
    ws.set_editor_property("default_game_mode", unreal.load_class(None, "/Script/WW3.WW3GameMode"))
    lvl_sub.editor_request_begin_play()
    state["handle"] = unreal.register_slate_post_tick_callback(_tick)

main()
