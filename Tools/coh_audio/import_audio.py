#!/usr/bin/env python3
"""
UE 5.8 headless Python importer for CoH-parity combat audio bank.

Reads Tools/coh_audio/out/INDEX.json and imports every WAV into
/Game/Audio/Combat/<Class>/<Layer>/<Name> as USoundWave assets, flagging
loops with looping=True.

Run by orchestrator (do NOT run from a git worktree):
  UnrealEditor-Cmd.exe "c:/WW3_Build/WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash -abslog="c:/WW3_Build/Saved/Logs/import_audio.log" -ExecutePythonScript="c:/WW3_Build/Tools/coh_audio/import_audio.py"
"""

import json
import os
import sys
from pathlib import Path

import unreal


def get_audio_out_dir() -> Path:
    env_dir = os.environ.get("COH_AUDIO_OUT_DIR")
    if env_dir:
        return Path(env_dir)
    return Path(__file__).resolve().parent / "out"


def import_all() -> int:
    out_dir = get_audio_out_dir()
    index_path = out_dir / "INDEX.json"
    if not index_path.exists():
        unreal.log_error(f"[coh_audio] INDEX.json not found at {index_path}")
        return 1

    with index_path.open("r", encoding="utf-8") as f:
        index = json.load(f)

    assets = index.get("assets", [])
    if not assets:
        unreal.log_warning("[coh_audio] INDEX.json contains zero assets.")
        return 0

    dry_run = os.environ.get("COH_AUDIO_DRY_RUN", "0") == "1"
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    meta_by_ue_path = {}
    missing_files = 0

    for entry in assets:
        rel_path = entry["rel_path"]
        ue_asset_path = entry["ue_asset_path"]
        src_wav = out_dir / rel_path
        if not src_wav.exists():
            unreal.log_warning(f"[coh_audio] Missing WAV on disk: {src_wav}")
            missing_files += 1
            continue

        dest_pkg_path, asset_name = ue_asset_path.rsplit("/", 1)
        task = unreal.AssetImportTask()
        task.filename = str(src_wav)
        task.destination_path = dest_pkg_path
        task.destination_name = asset_name
        task.replace_existing = True
        task.automated = True
        task.save = False
        tasks.append(task)
        meta_by_ue_path[ue_asset_path] = entry

    unreal.log(f"[coh_audio] Importing {len(tasks)} combat WAV assets from {out_dir} (missing={missing_files}, dry_run={dry_run})")
    if dry_run:
        return 0

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    imported_ok = 0
    loops_flagged = 0
    failed = 0

    for ue_asset_path, entry in meta_by_ue_path.items():
        asset = unreal.EditorAssetLibrary.load_asset(ue_asset_path)
        if asset is None:
            unreal.log_warning(f"[coh_audio] Failed to load imported asset: {ue_asset_path}")
            failed += 1
            continue

        is_loop = bool(entry.get("is_loop", False))
        try:
            asset.set_editor_property("looping", is_loop)
            if is_loop:
                loops_flagged += 1
        except Exception as exc:
            unreal.log_warning(f"[coh_audio] Could not set looping={is_loop} on {ue_asset_path}: {exc}")

        # Keep combat one-shots low-latency in memory; loops stream smoothly if long
        try:
            asset.set_editor_property("virtualization_mode", unreal.VirtualizationMode.PLAY_WHEN_SILENT if is_loop else unreal.VirtualizationMode.RESTART)
        except Exception:
            pass

        try:
            # Reasonable SoundGroup tag
            cls_name = entry.get("class", "")
            if is_loop:
                asset.set_editor_property("sound_group", unreal.SoundGroup.SOUNDGROUP_EFFECTS)
            elif cls_name.startswith("Voice"):
                asset.set_editor_property("sound_group", unreal.SoundGroup.SOUNDGROUP_VOICE)
            else:
                asset.set_editor_property("sound_group", unreal.SoundGroup.SOUNDGROUP_EFFECTS)
        except Exception:
            pass

        if unreal.EditorAssetLibrary.save_loaded_asset(asset, only_if_is_dirty=False):
            imported_ok += 1
        else:
            unreal.log_warning(f"[coh_audio] save_loaded_asset returned False for {ue_asset_path}")
            failed += 1

    unreal.EditorAssetLibrary.save_directory("/Game/Audio/Combat", only_if_is_dirty=False, recursive=True)
    unreal.log(
        f"[coh_audio] COMPLETE: imported={imported_ok} loops_flagged={loops_flagged} "
        f"missing_on_disk={missing_files} failed={failed}"
    )
    return 0 if failed == 0 else 2


if __name__ == "__main__":
    rc = import_all()
    if rc != 0:
        sys.exit(rc)
