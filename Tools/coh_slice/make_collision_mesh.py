"""Export a lightweight non-Nanite 127x127 exact heightfield collision mesh
SM_DesertStorm_Collision.fbx so Chaos ECC_WorldStatic line traces ALWAYS hit
the terrain (fixes underground unit/building spawns and VfxTest floating).
"""
from __future__ import annotations

import json
import os
import sys
import bpy
import numpy as np

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import build_terrain_mesh as btm


def main() -> None:
    os.makedirs(btm.MESH_OUT, exist_ok=True)
    with open(btm.LAYOUT_PATH, "r", encoding="utf-8") as f:
        layout = json.load(f)
    ls = layout["landscape"]
    half_ext_m = float(ls["half_extent_m"])
    z_scale = float(ls["z_scale"])

    h16 = btm.read_png_gray16(btm.HM_PATH)
    h_m = (h16.astype(np.float64) - 32768.0) * (z_scale / 12800.0)

    btm.clear_scene()
    # stride=8 -> 127x127 verts (~31,752 tris) — fast Chaos trimesh, ~8 m quads, exact flat pads!
    # Actually stride=4 -> 253x253 (127K tris) gives 4 m precision on the wadi banks & knolls!
    obj = btm.build_terrain_mesh(h_m, half_ext_m, stride=4)
    obj.name = "SM_DesertStorm_Collision"
    obj.data.name = "SM_DesertStorm_Collision"
    out_path = os.path.join(btm.MESH_OUT, "SM_DesertStorm_Collision.fbx")
    btm.export_obj(obj, out_path)


if __name__ == "__main__":
    main()
