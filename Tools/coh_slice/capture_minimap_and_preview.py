"""Capture crisp 1024x1024 orthographic top-down minimap render aligned 1:1 with
WW3CohHud.cpp ScreenOffsetToUV (U = World.X [-180..+180]m, V = World.Y [-180..+180]m).
"""
from __future__ import annotations

import os
import unreal

LEVEL_PATH = "/Game/Maps/Slice/L_DesertStorm"
GEN_DIR = r"C:\WW3_Build\Tools\coh_slice\generated"

state = {"step": 0, "t": 0.0, "handle": None, "rt": None, "cap": None}


def _on_tick(dt: float) -> None:
    state["t"] += dt
    t = state["t"]
    if state["step"] == 0 and t >= 3.0:
        state["step"] = 1
        os.makedirs(GEN_DIR, exist_ok=True)
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        rt = unreal.RenderingLibrary.create_render_target2d(
            world, 1024, 1024, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB
        )
        state["rt"] = rt
        eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
        cap = eas.spawn_actor_from_class(
            unreal.SceneCapture2D,
            unreal.Vector(0.0, 0.0, 35000.0),
            unreal.Rotator(pitch=-90.0, yaw=-90.0, roll=0.0),
        )
        cap.set_actor_label("Temp_MinimapOrthoCap")
        cc = cap.get_component_by_class(unreal.SceneCaptureComponent2D)
        cc.set_editor_property("projection_type", unreal.CameraProjectionMode.ORTHOGRAPHIC)
        cc.set_editor_property("ortho_width", 36734.7)
        cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_TONE_CURVE_HDR)
        cc.set_editor_property("texture_target", rt)
        cc.set_editor_property("capture_every_frame", False)
        cc.set_editor_property("capture_on_movement", False)
        cc.capture_scene()
        state["cap"] = cap
        print("Triggered ortho minimap capture...")
    elif state["step"] == 1 and t >= 5.2:
        state["step"] = 2
        world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
        cc = state["cap"].get_component_by_class(unreal.SceneCaptureComponent2D)
        cc.capture_scene()
        unreal.RenderingLibrary.export_render_target(world, state["rt"], GEN_DIR, "T_Minimap_desertstorm.png")
        print(f"Exported {GEN_DIR}\\T_Minimap_desertstorm.png")
        unreal.get_editor_subsystem(unreal.EditorActorSubsystem).destroy_actor(state["cap"])
        state["cap"] = None
    elif state["step"] == 2 and t >= 6.0:
        state["step"] = 3
        print("=== MINIMAP CAPTURE DONE ===")
        unreal.unregister_slate_post_tick_callback(state["handle"])
        unreal.SystemLibrary.quit_editor()


def main() -> None:
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    state["handle"] = unreal.register_slate_post_tick_callback(_on_tick)


if __name__ == "__main__":
    main()
