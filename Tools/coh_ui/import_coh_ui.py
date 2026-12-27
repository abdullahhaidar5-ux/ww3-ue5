"""UE 5.8 headless Python import script for CoH MW3 HUD textures.

Imports all PNGs from Tools/coh_ui/textures/ into /Game/UI/CohHud/ with UI
texture settings (TEXTUREGROUP_UI, TC_Default, SRGB=True, NeverStream=True).
Run via:
  UnrealEditor-Cmd.exe <uproject> -NullRHI -NoSound -Unattended -NoSplash \
      -ExecutePythonScript="c:/WW3_Build/Tools/coh_ui/import_coh_ui.py"
"""

from __future__ import annotations

import os
import unreal


DEST_PATH = "/Game/UI/CohHud"
WRAP_TEXTURES = {"T_Coh_BrushedGunmetal"}


def main() -> None:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    tex_dir = os.path.join(script_dir, "textures")
    if not os.path.isdir(tex_dir):
        unreal.log_error(f"CoH UI texture folder not found: {tex_dir}")
        return

    png_files = sorted(f for f in os.listdir(tex_dir) if f.lower().endswith(".png"))
    if not png_files:
        unreal.log_error(f"No PNG textures found in: {tex_dir}")
        return

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []
    for filename in png_files:
        asset_name = os.path.splitext(filename)[0]
        src_path = os.path.join(tex_dir, filename)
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
            unreal.log_warning(f"Failed to load imported texture: {pkg_path}")
            continue

        tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("srgb", True)
        tex.set_editor_property("never_stream", True)
        tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
        addr = (
            unreal.TextureAddress.TA_WRAP
            if asset_name in WRAP_TEXTURES
            else unreal.TextureAddress.TA_CLAMP
        )
        tex.set_editor_property("address_x", addr)
        tex.set_editor_property("address_y", addr)
        unreal.EditorAssetLibrary.save_loaded_asset(tex, only_if_is_dirty=False)
        imported += 1
        unreal.log(f"Imported & configured {pkg_path} ({'WRAP' if asset_name in WRAP_TEXTURES else 'CLAMP'})")

    unreal.log(f"CoH UI import complete: {imported}/{len(png_files)} textures saved to {DEST_PATH}")


if __name__ == "__main__":
    main()
