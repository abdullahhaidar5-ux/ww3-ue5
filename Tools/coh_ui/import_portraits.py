"""UE 5.8 headless Python import script for CoH MW3 Unit Portrait Cards.

Imports all T_UnitPort_*.png files from Tools/coh_ui/portraits/ into
/Game/UI/CohHud/Portraits/ with UI texture settings:
  TEXTUREGROUP_UI, TC_DEFAULT, SRGB=True, TMGS_NO_MIPMAPS, NeverStream=True, TA_CLAMP.

Run via:
  UnrealEditor-Cmd.exe <uproject> -NullRHI -NoSound -Unattended -NoPause -NoSplash \
      -ExecutePythonScript="c:/WW3_Build/Tools/coh_ui/import_portraits.py"
"""

from __future__ import annotations

import os
import unreal


DEST_PATH = "/Game/UI/CohHud/Portraits"


def main() -> None:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    portraits_dir = os.path.join(script_dir, "portraits")
    if not os.path.isdir(portraits_dir):
        unreal.log_error(f"CoH unit portraits folder not found: {portraits_dir}")
        return

    png_files = sorted(
        f for f in os.listdir(portraits_dir)
        if f.startswith("T_UnitPort_") and f.lower().endswith(".png")
    )
    if not png_files:
        unreal.log_error(f"No T_UnitPort_*.png portraits found in: {portraits_dir}")
        return

    if not unreal.EditorAssetLibrary.does_directory_exist(DEST_PATH):
        unreal.EditorAssetLibrary.make_directory(DEST_PATH)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    for filename in png_files:
        asset_name = os.path.splitext(filename)[0]
        src_path = os.path.join(portraits_dir, filename)
        task = unreal.AssetImportTask()
        task.filename = src_path
        task.destination_path = DEST_PATH
        task.destination_name = asset_name
        task.automated = True
        task.replace_existing = True
        task.replace_existing_settings = True
        task.save = False
        tasks.append(task)

    asset_tools.import_asset_tasks(tasks)

    imported = 0
    for filename in png_files:
        asset_name = os.path.splitext(filename)[0]
        pkg_path = f"{DEST_PATH}/{asset_name}"
        tex = unreal.EditorAssetLibrary.load_asset(pkg_path)
        if not tex:
            unreal.log_warning(f"Failed to load imported portrait texture: {pkg_path}")
            continue

        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("never_stream", True)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
        tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
        unreal.EditorAssetLibrary.save_loaded_asset(tex, only_if_is_dirty=False)
        imported += 1
        unreal.log(f"Imported & configured portrait {pkg_path}")

    unreal.log(f"CoH unit portrait import complete: {imported}/{len(png_files)} textures saved to {DEST_PATH}")


if __name__ == "__main__":
    main()
