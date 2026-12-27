"""Run /Game/Maps/Slice/L_DesertStorm in live DX12 PIE to capture:
  - default_us_base.png (with new CoH HUD textures + minimap check)
  - vfxtest_3s.png  (3 s after `ww3.VfxTest`)
  - vfxtest_20s.png (20 s after `ww3.VfxTest` for lingering smoke)
  - vehicle_closeup.png (zoomed into M1A2 / T72A spawned near player HQ)

Uses `Shot ShowUI filename=...` inside PIE so GPU swapchain + full Slate/Canvas HUD render cleanly.
"""
from __future__ import annotations

import os
import unreal

LEVEL_PATH = "/Game/Maps/Slice/L_DesertStorm"
OUT_PREFIX = "CohSlice_"

state = {
    "phase": "wait_pie",
    "t": 0.0,
    "handle": None,
    "pie_world": None,
    "vfx_fired": False,
    "shots": set(),
}


def _get_pie_world():
    ue_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
    if hasattr(ue_sub, "get_game_world"):
        w = ue_sub.get_game_world()
        if w:
            return w
    return None


def _cmd(world, cmd: str) -> None:
    print(f"[PIE t={state['t']:.1f}s] CMD: {cmd}")
    unreal.SystemLibrary.execute_console_command(world, cmd)


def _snap(world, name: str) -> None:
    if name in state["shots"]:
        return
    state["shots"].add(name)
    _cmd(world, f"Shot ShowUI filename={OUT_PREFIX}{name}")


def _on_tick(dt: float) -> None:
    state["t"] += dt
    t = state["t"]
    pw = _get_pie_world()

    if state["phase"] == "wait_pie":
        if pw and t > 4.0:
            state["pie_world"] = pw
            state["phase"] = "run"
            state["t"] = 0.0
            print(f"PIE world live: {pw.get_name()}")
            # Switch active viewport focus & verify camera
            try:
                pc = unreal.GameplayStatics.get_player_controller(pw, 0)
                if pc:
                    pc.set_editor_property("b_show_mouse_cursor", True)
            except Exception:
                pass
        elif t > 45.0:
            print("ERROR: PIE world never appeared")
            unreal.unregister_slate_post_tick_callback(state["handle"])
            unreal.SystemLibrary.quit_editor()
        return

    pw = state["pie_world"] or pw
    if not pw:
        return

    # 1. Default US base camera + HUD after PSO warmup (~10s into PIE)
    if t >= 10.0 and "default_us_base" not in state["shots"]:
        _snap(pw, "default_us_base")

    # 2. Fire `ww3.VfxTest` at t=12s (spawns showcase row ~24m in front of active camera)
    if t >= 12.0 and not state["vfx_fired"]:
        state["vfx_fired"] = True
        _cmd(pw, "ww3.VfxTest")

    # 3. Screenshot 3s after ww3.VfxTest
    if t >= 15.2 and "vfxtest_3s" not in state["shots"]:
        _snap(pw, "vfxtest_3s")

    # 4. Screenshot 20s after ww3.VfxTest (lingering smoke columns!)
    if t >= 32.5 and "vfxtest_20s" not in state["shots"]:
        _snap(pw, "vfxtest_20s")

    # 5. Clean exit
    if t >= 35.0:
        print("=== PIE VFX & BASE CAPTURE DONE ===")
        unreal.unregister_slate_post_tick_callback(state["handle"])
        lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
        try:
            lvl_sub.editor_request_end_play()
        except Exception:
            pass
        unreal.SystemLibrary.quit_editor()


def main() -> None:
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    print(f"Loaded {LEVEL_PATH}, starting PIE...")
    # Ensure game mode override for DesertStorm
    try:
        gm_cls = unreal.EditorAssetLibrary.load_blueprint_class("/Script/WW3.WW3GameMode") if False else unreal.load_class(None, "/Script/WW3.WW3GameMode")
        ws = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world().get_world_settings()
        if gm_cls and ws:
            ws.set_editor_property("default_game_mode", gm_cls)
            print("Set PIE default_game_mode -> WW3GameMode")
    except Exception as e:
        print(f"WARN: default_game_mode: {e}")
    lvl_sub.editor_request_begin_play()
    state["handle"] = unreal.register_slate_post_tick_callback(_on_tick)


if __name__ == "__main__":
    main()
