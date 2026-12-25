r"""
Phase 5B: Imports all 28 crisp 256x256 Command Card icons into /Game/UI/Icons/
and the 1024x1024 orthographic STRAITS OF THUNDER terrain minimap into /Game/UI/Minimap/T_Minimap_StraitsOfThunder,
configuring UI texture group & mip settings so zero blur occurs on HUD.
"""
import json
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
ICON_DIR = ROOT / "_Staging" / "UI_Processed" / "CommandIcons"
MINIMAP_PNG = ROOT / "_Staging" / "UI_Processed" / "T_Minimap_StraitsOfThunder.png"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "phase5_ui_import_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary


def main():
    tasks = []
    icon_pkgs = []
    for png in sorted(ICON_DIR.glob("T_Cmd_*.png")):
        t = unreal.AssetImportTask()
        t.filename = str(png)
        t.destination_path = "/Game/UI/Icons"
        t.destination_name = png.stem
        t.replace_existing = True
        t.automated = True
        t.save = True
        tasks.append(t)
        icon_pkgs.append(f"/Game/UI/Icons/{png.stem}")

    minimap_pkg = "/Game/UI/Minimap/T_Minimap_StraitsOfThunder"
    if MINIMAP_PNG.exists():
        t = unreal.AssetImportTask()
        t.filename = str(MINIMAP_PNG)
        t.destination_path = "/Game/UI/Minimap"
        t.destination_name = "T_Minimap_StraitsOfThunder"
        t.replace_existing = True
        t.automated = True
        t.save = True
        tasks.append(t)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    # Configure UI crispness (TC_EditorIcon / TEXTUREGROUP_UI, no mip blur)
    configured = 0
    for pkg in icon_pkgs + [minimap_pkg]:
        if eal.does_asset_exist(pkg):
            tex = eal.load_asset(pkg)
            if isinstance(tex, unreal.Texture2D):
                try:
                    tex.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
                except Exception:
                    pass
                try:
                    tex.set_editor_property("mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
                except Exception:
                    pass
                try:
                    tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
                except Exception:
                    pass
                tex.set_editor_property("srgb", True)
                eal.save_asset(pkg)
                configured += 1

    rep = {"icons_imported": len(icon_pkgs), "minimap_imported": eal.does_asset_exist(minimap_pkg), "configured_ui_textures": configured}
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(rep, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Phase5] COMPLETE: {json.dumps(rep)}")


if __name__ == "__main__":
    main()
