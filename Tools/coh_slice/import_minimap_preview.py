"""Import T_Minimap_desertstorm (1024x1024) and T_Preview_desertstorm (1280x720)
into /Game/UI/Minimap/ with exact UI settings (TEXTUREGROUP_UI, TC_DEFAULT, SRGB=True,
TMGS_NO_MIPMAPS, NeverStream=True).
"""
from __future__ import annotations

import os
import unreal

DEST_DIR = "/Game/UI/Minimap"
GEN_DIR = r"C:\WW3_Build\Tools\coh_slice\generated"


def _import_ui_tex(src_file: str, asset_name: str) -> None:
    if not os.path.isfile(src_file):
        print(f"ERROR: missing {src_file}")
        return
    if not unreal.EditorAssetLibrary.does_directory_exist(DEST_DIR):
        unreal.EditorAssetLibrary.make_directory(DEST_DIR)
    task = unreal.AssetImportTask()
    task.filename = src_file
    task.destination_path = DEST_DIR
    task.destination_name = asset_name
    task.automated = True
    task.replace_existing = True
    task.replace_existing_settings = True
    task.save = False
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    pkg = f"{DEST_DIR}/{asset_name}"
    tex = unreal.EditorAssetLibrary.load_asset(pkg)
    if not tex:
        print(f"ERROR: failed to load {pkg}")
        return
    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
    tex.set_editor_property("srgb", True)
    tex.set_editor_property("never_stream", True)
    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
    tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
    unreal.EditorAssetLibrary.save_loaded_asset(tex, only_if_is_dirty=False)
    print(f"Imported UI texture {pkg} ({tex.blueprint_get_size_x()}x{tex.blueprint_get_size_y()})")


def main() -> None:
    _import_ui_tex(os.path.join(GEN_DIR, "T_Minimap_desertstorm.png"), "T_Minimap_desertstorm")
    _import_ui_tex(os.path.join(GEN_DIR, "T_Preview_desertstorm.png"), "T_Preview_desertstorm")


if __name__ == "__main__":
    main()
