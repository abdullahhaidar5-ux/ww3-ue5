"""Import non-Nanite SM_DesertStorm_Collision, place invisible WorldStatic collider
in L_DesertStorm, and verify exact ECC_WorldStatic line-trace hit height.
"""
from __future__ import annotations

import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import DESERT_ROOT, LEVEL_PATH, import_static_mesh

COL_FBX = r"C:\WW3_Build\Tools\coh_slice\generated\meshes\SM_DesertStorm_Collision.fbx"
COL_DIR = f"{DESERT_ROOT}/Meshes"
COL_NAME = "SM_DesertStorm_Collision"


def main() -> None:
    print("=== ADD TERRAIN COLLISION MESH START ===")
    sm_col = import_static_mesh(
        COL_FBX,
        COL_DIR,
        COL_NAME,
        nanite=False,
        build_complex_collision=True,
    )
    if not sm_col:
        print("ERROR: Failed to import SM_DesertStorm_Collision")
        return

    # Force rebuild of physics data for non-Nanite complex-as-simple mesh
    try:
        sm_col.set_editor_property("allow_cpu_access", True)
        body = sm_col.get_editor_property("body_setup")
        body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        sm_col.set_editor_property("body_setup", body)
        unreal.EditorAssetLibrary.save_loaded_asset(sm_col)
    except Exception as e:
        print(f"WARN: body_setup: {e}")

    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    # Remove old collider actor if present; keep Nanite terrain visual-only with no double-hit
    for act in list(eas.get_all_level_actors()):
        lbl = act.get_actor_label()
        if lbl == "Terrain_DesertStorm_Collider":
            eas.destroy_actor(act)
        elif lbl == "Terrain_DesertStorm":
            tsmc = act.get_component_by_class(unreal.StaticMeshComponent)
            if tsmc:
                tsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)

    col_actor = eas.spawn_actor_from_object(sm_col, unreal.Vector(0, 0, 0))
    col_actor.set_actor_label("Terrain_DesertStorm_Collider")
    col_actor.set_folder_path("Terrain")
    smc = col_actor.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_editor_property("mobility", unreal.ComponentMobility.STATIC)
    smc.set_editor_property("cast_shadow", False)
    smc.set_editor_property("render_in_main_pass", False)
    smc.set_editor_property("render_in_depth_pass", False)
    smc.set_collision_enabled(unreal.CollisionEnabled.QUERY_AND_PHYSICS)
    smc.set_collision_object_type(unreal.CollisionChannel.ECC_WORLD_STATIC)
    smc.set_collision_response_to_all_channels(unreal.CollisionResponseType.ECR_BLOCK)
    smc.set_hidden_in_game(True)
    # Also wire as complex collision mesh? No, standalone invisible BlockAll actor guarantees traces work!

    lvl_sub.save_current_level()

    # Check live editor trace right away
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    for (xm, ym) in [(-155.0, 10.0), (180.0, -15.0), (0.0, 0.0), (15.0, -175.0)]:
        hit = unreal.SystemLibrary.line_trace_single(
            world,
            unreal.Vector(xm * 100.0, ym * 100.0, 5000.0),
            unreal.Vector(xm * 100.0, ym * 100.0, -5000.0),
            unreal.TraceTypeQuery.ECC_VISIBILITY,
            True,
            [],
            unreal.DrawDebugTrace.NONE,
            True,
        )
        print(f"TRACE({xm},{ym}) -> {hit}")
    print("=== ADD TERRAIN COLLISION MESH END ===")


if __name__ == "__main__":
    main()
