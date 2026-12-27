"""Check what actor is at Z=3500 in L_DesertStorm, disable collision on volumes,
and check AWW3Entity Z height in PIE after fix.
"""
import unreal

state = {"t": 0.0, "done": False, "handle": None}

def _fix_volumes():
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    for a in eas.get_all_level_actors():
        lbl = a.get_actor_label()
        if any(k in lbl for k in ("PCG_Volume", "RVT_Volume", "Sector_", "NoBuild_", "Cover_", "PPV_")):
            for c in a.get_components_by_class(unreal.PrimitiveComponent):
                if c.get_collision_enabled() != unreal.CollisionEnabled.NO_COLLISION:
                    print(f"DISABLING COLLISION on {lbl}.{c.get_name()} (was {c.get_collision_enabled()}, obj={c.get_collision_object_type()})")
                    c.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).save_current_level()

def _tick(dt):
    state["t"] += dt
    if state["done"] or state["t"] < 6.0:
        return
    pw = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    if not pw:
        return
    state["done"] = True
    print("=== POST-FIX DIAG IN PIE ===")
    for xm, ym in [(-155.0, 10.0), (180.0, -15.0), (0.0, 0.0)]:
        hit = unreal.SystemLibrary.line_trace_single(
            pw,
            unreal.Vector(xm * 100.0, ym * 100.0, 6000.0),
            unreal.Vector(xm * 100.0, ym * 100.0, -6000.0),
            unreal.TraceTypeQuery.ECC_VISIBILITY,
            True, [], unreal.DrawDebugTrace.NONE, True,
        )
        if hit:
            tup = hit.to_tuple()
            print(f"PIE TRACE({xm},{ym}): pt={tup[4]} actor={tup[9].get_name() if tup[9] else None} comp={tup[10].get_name() if tup[10] else None}")

    ents = unreal.GameplayStatics.get_all_actors_of_class(pw, unreal.load_class(None, "/Script/WW3.WW3Entity"))
    print(f"TOTAL AWW3Entity actors: {len(ents)}")
    for e in ents[:12]:
        loc = e.get_actor_location()
        smc = e.get_component_by_class(unreal.StaticMeshComponent)
        sm_name = smc.get_editor_property("static_mesh").get_name() if (smc and smc.get_editor_property("static_mesh")) else "None"
        print(f"  ENT {e.get_name()} loc=({loc.x:.0f},{loc.y:.0f},{loc.z:.0f}) hidden={e.get_editor_property('hidden')} sm={sm_name}")

    unreal.unregister_slate_post_tick_callback(state["handle"])
    unreal.get_editor_subsystem(unreal.LevelEditorSubsystem).editor_request_end_play()
    unreal.SystemLibrary.quit_editor()

def main():
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level("/Game/Maps/Slice/L_DesertStorm")
    _fix_volumes()
    ws = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_world_settings()
    ws.set_editor_property("default_game_mode", unreal.load_class(None, "/Script/WW3.WW3GameMode"))
    lvl_sub.editor_request_begin_play()
    state["handle"] = unreal.register_slate_post_tick_callback(_tick)

main()
