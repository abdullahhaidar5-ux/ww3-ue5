"""Re-import ONLY T_Decal_TireRuts, T_Decal_Crater, T_Decal_Scorch sets, update
M_Decal_TireRuts (opacity=0.90) & M_Decal_Crater (opacity=0.95) with FadeAlpha=1.0,
and re-save L_DesertStorm.
"""
from __future__ import annotations

import os
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import DESERT_ROOT, LEVEL_PATH, import_texture
from apply_d3 import rebuild_decal_fade_alpha

DECAL_SRC = os.path.join(SCRIPT_DIR, "generated", "decals")
DECAL_DIR = f"{DESERT_ROOT}/Decals"


def main() -> None:
    for stem in ("T_Decal_TireRuts", "T_Decal_Crater", "T_Decal_Scorch"):
        ta = import_texture(os.path.join(DECAL_SRC, f"{stem}_A.png"), DECAL_DIR, f"{stem}_A", is_srgb=True)
        if ta and ("Crater" in stem or "Scorch" in stem):
            ta.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            ta.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
            ta.modify()
            unreal.EditorAssetLibrary.save_loaded_asset(ta)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_N.png"), DECAL_DIR, f"{stem}_N", is_srgb=False, is_normal=True, flip_green=False)
        import_texture(os.path.join(DECAL_SRC, f"{stem}_R.png"), DECAL_DIR, f"{stem}_R", is_srgb=False)
    rebuild_decal_fade_alpha("M_Decal_TireRuts", "T_Decal_TireRuts", opacity_mul=0.90, v_tile=2.4, end_fade=True)
    rebuild_decal_fade_alpha("M_Decal_Crater", "T_Decal_Crater", opacity_mul=0.95)
    rebuild_decal_fade_alpha("M_Decal_Scorch", "T_Decal_Scorch", opacity_mul=0.78)
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    lvl_sub.save_current_level()
    print("=== APPLY D3B DONE ===")


if __name__ == "__main__":
    main()
