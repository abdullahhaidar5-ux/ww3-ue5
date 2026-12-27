"""Capture close-up PIE shots of spawned T-72A and M1A2 Abrams on L_DesertStorm
and verify exact scale/parts/turret/tracks.
"""
import unreal

state = {"t": 0.0, "step": 0, "handle": None, "t72": None, "m1": None, "cam": None}


def _find_vehicles(pw):
    ents = unreal.GameplayStatics.get_all_actors_of_class(pw, unreal.load_class(None, "/Script/WW3.WW3Entity"))
    t72 = m1 = None
    for e in ents:
        smc = e.get_component_by_class(unreal.StaticMeshComponent)
        sm = smc.get_editor_property("static_mesh") if smc else None
        if not sm:
            continue
        n = sm.get_name()
        if "T72A" in n and not t72:
            t72 = e
        elif "M1A2" in n and not m1:
            m1 = e
        if "T72A" in n or "M1A2" in n:
            b = sm.get_bounding_box()
            sz = b.max - b.min
            loc = e.get_actor_location()
            sc = e.get_actor_scale3d()
            comps = [c.get_name() for c in e.get_components_by_class(unreal.StaticMeshComponent) if c.get_editor_property("static_mesh")]
            print(f"  VEH {n}: loc=({loc.x:.0f},{loc.y:.0f},{loc.z:.0f}) scale=({sc.x:.2f},{sc.y:.2f},{sc.z:.2f}) mesh_cm=({sz.x:.0f},{sz.y:.0f},{sz.z:.0f}) parts={len(comps)} {comps[:8]}")
    return t72, m1


def _place_cam(pw, target_loc, label, offset):
    cam = state["cam"]
    if not cam:
        cams = unreal.GameplayStatics.get_all_actors_of_class(pw, unreal.CameraActor)
        for c in cams:
            if c.get_actor_label() == "RefCam_1" or cam is None:
                cam = c
                if c.get_actor_label() == "RefCam_1":
                    break
        state["cam"] = cam
    if not cam:
        print("WARN: no CameraActor in PIE world")
        return
    pos = target_loc + offset
    d = target_loc + unreal.Vector(0, 0, 110) - pos
    import math
    yaw = math.degrees(math.atan2(d.y, d.x))
    pitch = math.degrees(math.atan2(d.z, math.hypot(d.x, d.y)))
    cam.set_actor_location_and_rotation(pos, unreal.Rotator(pitch=pitch, yaw=yaw, roll=0.0), False, True)
    pc = unreal.GameplayStatics.get_player_controller(pw, 0)
    if pc:
        pc.set_view_target_with_blend(cam, 0.0)


def _tick(dt):
    state["t"] += dt
    pw = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
    if not pw:
        return
    t = state["t"]
    if state["step"] == 0 and t >= 8.0:
        state["step"] = 1
        state["t72"], state["m1"] = _find_vehicles(pw)
        if state["t72"]:
            print("Found T72A:", state["t72"].get_name())
            _place_cam(pw, state["t72"].get_actor_location(), "T72", unreal.Vector(640, 620, 290))
    elif state["step"] == 1 and t >= 9.5:
        state["step"] = 2
        if state["t72"]:
            unreal.SystemLibrary.execute_console_command(pw, "Shot ShowUI filename=CohSlice_veh_t72_closeup")
    elif state["step"] == 2 and t >= 10.5:
        state["step"] = 3
        if state["m1"]:
            print("Found M1A2:", state["m1"].get_name())
            _place_cam(pw, state["m1"].get_actor_location(), "M1A2", unreal.Vector(-680, 620, 290))
        else:
            print("No M1A2 spawned on map")
    elif state["step"] == 3 and t >= 12.0:
        state["step"] = 4
        if state["m1"]:
            unreal.SystemLibrary.execute_console_command(pw, "Shot ShowUI filename=CohSlice_veh_m1a2_closeup")
    elif state["step"] == 4 and t >= 13.5:
        state["step"] = 5
        print("=== VEHICLE CLOSEUP DONE ===")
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
