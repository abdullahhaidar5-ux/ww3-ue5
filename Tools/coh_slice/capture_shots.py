"""Capture 1600x900 live DX12 screenshots from RefCam_1, RefCam_2, RefCam_Oasis, RefCam_Overview
in /Game/Maps/Slice/L_DesertStorm and save to C:/WW3_Build/Saved/Screenshots/CohSlice/.

Runs in live DX12 UnrealEditor.exe (NO -NullRHI):
  UnrealEditor.exe "c:/WW3_Build/WW3.uproject" -Unattended -NoSplash -NoSound -ResX=1600 -ResY=900 -Windowed -ExecutePythonScript="c:/WW3_Build/Tools/coh_slice/capture_shots.py"
"""
from __future__ import annotations

import os
import unreal

LEVEL_PATH = "/Game/Maps/Slice/L_DesertStorm"
OUT_DIR = r"C:\WW3_Build\Saved\Screenshots\CohSlice"
SHOT_TAG = os.environ.get("COH_SHOT_TAG", "iter1")
CAMERAS = ["RefCam_1", "RefCam_2", "RefCam_Oasis", "RefCam_Refinery", "RefCam_Overview"]

state = {"idx": 0, "warmup": 0, "task": None, "done": False, "cam_map": {}, "handle": None}


def _find_cameras() -> dict:
    found = {}
    for act in unreal.EditorLevelLibrary.get_all_level_actors():
        lbl = act.get_actor_label()
        if lbl in CAMERAS and isinstance(act, unreal.CameraActor):
            found[lbl] = act
    return found


def _on_tick(delta_time: float) -> None:
    if state["done"]:
        return

    if state["warmup"] < 60:
        if state["warmup"] % 20 == 0:
            print(f"Warmup tick {state['warmup']}")
        state["warmup"] += 1
        return

    if state["task"] is not None:
        if state["task"].is_task_done():
            print(f"Finished shot {CAMERAS[state['idx']]}")
            state["task"] = None
            state["idx"] += 1
            state["warmup"] = 40  # shorter settle between camera cuts
        return

    if state["idx"] >= len(CAMERAS):
        state["done"] = True
        print("=== COH SLICE CAPTURE DONE ===")
        if state["handle"] is not None:
            unreal.unregister_slate_post_tick_callback(state["handle"])
        unreal.SystemLibrary.quit_editor()
        return

    cam_name = CAMERAS[state["idx"]]
    cam = state["cam_map"].get(cam_name)
    if not cam:
        print(f"WARN: Missing camera {cam_name}")
        state["idx"] += 1
        return

    out_path = os.path.join(OUT_DIR, f"{SHOT_TAG}_{cam_name}.png")
    print(f"Capturing {cam_name} -> {out_path}")
    # Use UnrealEditorSubsystem (non-deprecated) to aim editor viewport at camera
    try:
        ue_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
        ue_sub.set_level_viewport_camera_info(cam.get_actor_location(), cam.get_actor_rotation())
    except Exception:
        pass

    # Save using HighResShot console command or AutomationLibrary; AutomationLibrary writes directly to out_path!
    task = unreal.AutomationLibrary.take_high_res_screenshot(
        1600,
        900,
        out_path,
        camera=cam,
        mask_enabled=False,
        capture_hdr=False,
        comparison_tolerance=unreal.ComparisonTolerance.LOW,
        comparison_notes="",
        delay=0.6,
    )
    state["task"] = task


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    state["cam_map"] = _find_cameras()
    print(f"Loaded {LEVEL_PATH}; cameras={list(state['cam_map'].keys())}")
    # Wait a bit for assets / shaders and aim viewport via UnrealEditorSubsystem
    if "RefCam_1" in state["cam_map"]:
        c0 = state["cam_map"]["RefCam_1"]
        try:
            ue_sub = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
            ue_sub.set_level_viewport_camera_info(c0.get_actor_location(), c0.get_actor_rotation())
        except Exception:
            pass
    state["handle"] = unreal.register_slate_post_tick_callback(_on_tick)


if __name__ == "__main__":
    main()
