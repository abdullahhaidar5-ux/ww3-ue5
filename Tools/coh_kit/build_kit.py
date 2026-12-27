"""Build all 35 Desert Storm modular RTS kit pieces in Blender 5.3, export FBX files
(with UCX_* convex collision hulls, pivot at base centre, +X forward, m->cm UE unit scale),
write kit_manifest.json, and save out/coh_kit_master.blend.

Run:
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P build_kit.py
"""
from __future__ import annotations

import json
import os
import sys
import bpy

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

from kit_geometry import OUT_DIR, export_fbx
from build_kit_structures import (
    build_compound_wall_breached,
    build_compound_wall_corner,
    build_compound_wall_gate,
    build_compound_wall_straight,
    build_concertina_wire_5m,
    build_czech_hedgehog,
    build_hangar_quonset,
    build_hesco_corner,
    build_hesco_row3,
    build_hesco_single,
    build_house_1f_courtyard,
    build_house_2f_intact,
    build_house_2f_ruined,
    build_sandbag_curved,
    build_sandbag_mgnest,
    build_sandbag_straight,
    build_tent_gp_medium,
    build_twall_360,
    build_watchtower_wood,
)
from build_kit_industrial_props import (
    build_container,
    build_prop_ammo_crates,
    build_prop_drum_cluster,
    build_prop_generator,
    build_prop_pallet_jerrycans,
    build_prop_sat_dish,
    build_prop_tire_pile,
    build_refinery_flarestack,
    build_refinery_piperack_10m,
    build_refinery_tank_horiz,
    build_refinery_tank_vert,
)


def reset_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scn = bpy.context.scene
    scn.unit_settings.system = "METRIC"
    scn.unit_settings.scale_length = 1.0


def main() -> None:
    print("=== BUILD COH DESERT KIT START ===")
    reset_scene()

    builders = [
        # 1. Compound walls
        build_compound_wall_straight,
        build_compound_wall_corner,
        build_compound_wall_gate,
        build_compound_wall_breached,
        # 2. T-wall
        build_twall_360,
        # 3. Hesco bastions
        build_hesco_single,
        build_hesco_row3,
        build_hesco_corner,
        # 4. Sandbag walls
        build_sandbag_straight,
        build_sandbag_curved,
        build_sandbag_mgnest,
        # 5. Obstacles
        build_czech_hedgehog,
        build_concertina_wire_5m,
        # 6. 2F Middle-Eastern house
        build_house_2f_intact,
        build_house_2f_ruined,
        # 7. 1F mud-brick house + courtyard
        build_house_1f_courtyard,
        # 8. Tent & Hangar
        build_tent_gp_medium,
        build_hangar_quonset,
        # 9. Watchtower
        build_watchtower_wood,
        # 10. Refinery set
        build_refinery_tank_vert,
        build_refinery_tank_horiz,
        build_refinery_piperack_10m,
        build_refinery_flarestack,
        # 11. Containers (20 ft & 40 ft x 3 colours)
        lambda: build_container(20, "Tan"),
        lambda: build_container(20, "Green"),
        lambda: build_container(20, "RustRed"),
        lambda: build_container(40, "Tan"),
        lambda: build_container(40, "Green"),
        lambda: build_container(40, "RustRed"),
        # 12. Props
        build_prop_drum_cluster,
        build_prop_ammo_crates,
        build_prop_pallet_jerrycans,
        build_prop_tire_pile,
        build_prop_generator,
        build_prop_sat_dish,
    ]

    entries = []
    # Keep all visual meshes at origin in exported FBX, then arrange in master blend grid!
    for fn in builders:
        obj, ucx_objs = fn()
        fbx_path = os.path.join(OUT_DIR, f"{obj.name}.fbx")
        info = export_fbx(obj, ucx_objs, fbx_path)
        used = sorted({p.material_index for p in obj.data.polygons})
        info["material_indices_used"] = used
        entries.append(info)
        print(f"EXPORTED {info['name']:28s} tris={info['tris']:6d} ucx={info['ucx_count']} used_mats={used}/{len(info['materials'])} size={info['size_m']}")

    # Save master blend with all meshes cleanly laid out in rows? Better: keep at origin hidden/organized
    # in per-piece collections so render_previews.py can instance or solo each cleanly!
    manifest = {
        "scale_convention": "FBX global_scale=1.0, apply_unit_scale=True, apply_scale_options=FBX_SCALE_ALL, axis_forward=X, axis_up=Z (1 Blender metre -> 100 UE cm)",
        "normal_convention": "DirectX (-Y green channel); set flip_green_channel=False in UE5",
        "orm_convention": "R=AmbientOcclusion, G=Roughness, B=Metallic (linear)",
        "pivot_convention": "Base centre (min Z = 0), +X forward",
        "piece_count": len(entries),
        "pieces": entries,
    }
    manifest_path = os.path.join(OUT_DIR, "kit_manifest.json")
    with open(manifest_path, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)

    blend_path = os.path.join(OUT_DIR, "coh_kit_master.blend")
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print(f"Saved manifest ({len(entries)} pieces) -> {manifest_path}")
    print(f"Saved master blend -> {blend_path}")
    print("=== BUILD COH DESERT KIT DONE ===")


if __name__ == "__main__":
    main()
