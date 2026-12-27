"""UE 5.8 headless Python import script for CoH MW3 HUD textures & HD Tactical Command Icons.

In a single headless UE 5.8 Python pass, imports BOTH:
  1. Tools/coh_ui/textures/*.png         -> /Game/UI/CohHud/
  2. Tools/coh_ui/cmd_icons/T_Cmd_*.png  -> /Game/UI/Icons/

All imported textures are configured with crisp UI settings:
  - lod_group            = TEXTUREGROUP_UI
  - compression_settings = TC_DEFAULT
  - srgb                 = True
  - never_stream         = True
  - mip_gen_settings     = TMGS_NO_MIPMAPS (prevents UE5 mipmap blurring of HUD icons!)
  - address_x/y          = TA_WRAP for T_Coh_BrushedGunmetal, TA_CLAMP for all other UI art

Run via:
  UnrealEditor-Cmd.exe <uproject> -NullRHI -NoSound -Unattended -NoSplash ^
      -ExecutePythonScript="c:/WW3_Build/Tools/coh_ui/import_coh_ui.py"
"""

from __future__ import annotations

import os
from typing import Callable, List, Tuple

import unreal


HUD_DEST_PATH = "/Game/UI/CohHud"
CMD_ICONS_DEST_PATH = "/Game/UI/Icons"
WRAP_TEXTURES = {"T_Coh_BrushedGunmetal"}


def _import_batch(
    src_dir: str,
    dest_path: str,
    file_filter: Callable[[str], bool],
    label: str,
) -> Tuple[int, int]:
    """Import matching PNG files from src_dir into dest_path with crisp no-mip UI settings."""
    if not os.path.isdir(src_dir):
        unreal.log_error(f"[{label}] Texture folder not found: {src_dir}")
        return (0, 0)

    png_files = sorted(f for f in os.listdir(src_dir) if file_filter(f))
    if not png_files:
        unreal.log_warning(f"[{label}] No matching PNG textures found in: {src_dir}")
        return (0, 0)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks: List[unreal.AssetImportTask] = []
    for filename in png_files:
        asset_name = os.path.splitext(filename)[0]
        src_path = os.path.join(src_dir, filename)
        task = unreal.AssetImportTask()
        task.filename = src_path
        task.destination_path = dest_path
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
        pkg_path = f"{dest_path}/{asset_name}"
        tex = unreal.EditorAssetLibrary.load_asset(pkg_path)
        if not tex:
            unreal.log_warning(f"[{label}] Failed to load imported texture: {pkg_path}")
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
        unreal.log(
            f"[{label}] Imported & configured {pkg_path} "
            f"(NoMipmaps, {'WRAP' if asset_name in WRAP_TEXTURES else 'CLAMP'})"
        )

    unreal.log(f"[{label}] Complete: {imported}/{len(png_files)} textures saved to {dest_path}")
    return (imported, len(png_files))


def main() -> None:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    hud_dir = os.path.join(script_dir, "textures")
    cmd_dir = os.path.join(script_dir, "cmd_icons")

    hud_ok, hud_total = _import_batch(
        src_dir=hud_dir,
        dest_path=HUD_DEST_PATH,
        file_filter=lambda f: f.lower().endswith(".png") and not f.startswith("_"),
        label="CoH_HUD",
    )
    cmd_ok, cmd_total = _import_batch(
        src_dir=cmd_dir,
        dest_path=CMD_ICONS_DEST_PATH,
        file_filter=lambda f: f.startswith("T_Cmd_") and f.lower().endswith(".png"),
        label="Cmd_Icons",
    )

    unreal.log(
        f"CoH UI + Tactical Command Icons import complete: "
        f"HUD={hud_ok}/{hud_total} ({HUD_DEST_PATH}), "
        f"CmdIcons={cmd_ok}/{cmd_total} ({CMD_ICONS_DEST_PATH})"
    )


if __name__ == "__main__":
    main()
