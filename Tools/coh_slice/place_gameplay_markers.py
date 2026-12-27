"""Place authored WW3 gameplay markers into /Game/Maps/Slice/L_DesertStorm
(requires UBT build containing merge f992bd4 / WW3MapAuthoring.h).

Idempotent: removes any previously placed markers labeled with our prefixes before spawning.
"""
from __future__ import annotations

import math
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import LEVEL_PATH, TerrainSampler, load_layout


def _remove_existing(labels_prefix: tuple[str, ...]) -> None:
    ell = unreal.EditorLevelLibrary
    for act in list(ell.get_all_level_actors()):
        if act.get_actor_label().startswith(labels_prefix):
            ell.destroy_actor(act)


def main() -> None:
    print("=== PLACE GAMEPLAY MARKERS START ===")
    for cls_name in ["WW3PlayerStartMarker", "WW3SectorVolume", "WW3NoBuildVolume"]:
        if not hasattr(unreal, cls_name):
            print(f"ERROR: unreal.{cls_name} not available yet — compile WW3Editor containing WW3MapAuthoring.h first.")
            sys.exit(2)

    layout = load_layout()
    sampler = TerrainSampler(layout)
    lvl_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    lvl_sub.load_level(LEVEL_PATH)
    ell = unreal.EditorLevelLibrary

    _remove_existing(("Start_Team", "Sector_", "NoBuild_"))

    # 1. Two PlayerStart markers (Team 0 = Compound West, Team 1 = Refinery East)
    starts = [
        ("Start_Team0_Compound", 0, layout["compound"]["cx"], layout["compound"]["cy"]),
        ("Start_Team1_Refinery", 1, layout["refinery"]["cx"], layout["refinery"]["cy"]),
    ]
    for label, team, xm, ym in starts:
        zm = sampler.height_m(xm, ym)
        yaw = math.degrees(math.atan2(-ym, -xm))  # face toward map center (0, 0)
        act = ell.spawn_actor_from_class(
            unreal.WW3PlayerStartMarker,
            unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0 + 40.0),
            unreal.Rotator(pitch=0.0, yaw=yaw, roll=0.0),
        )
        act.set_actor_label(label)
        act.set_folder_path("Gameplay")
        act.set_editor_property("team_index", team)
        for p, v in [("override_hq_facing", True), ("hq_facing_yaw_deg", yaw)]:
            try:
                act.set_editor_property(p, v)
            except Exception as e:
                print(f"WARN: {label}.{p}: {e}")
        print(f"  Placed {label}: team={team} pos=({xm},{ym},{zm:.2f})m yaw={yaw:.1f}")

    # 2. Seven Sector Volumes (3 Victory Points)
    res_enum = unreal.WW3SectorResourceType
    shape_box = unreal.WW3SectorShape.BOX
    sectors = [
        ("Sector_Compound", "West Compound", -155.0, 10.0, (5800.0, 4600.0, 1200.0), res_enum.MANPOWER, 24.0, False, 0, ["Sector_WadiCrossing", "Sector_SWDunes", "Sector_Oasis"]),
        ("Sector_Refinery", "East Refinery", 180.0, -15.0, (6200.0, 5000.0, 1200.0), res_enum.FUEL, 24.0, False, 1, ["Sector_WadiCrossing", "Sector_NERidge", "Sector_SouthDunes"]),
        ("Sector_WadiCrossing", "Wadi Crossing", -18.0, 18.0, (4400.0, 4200.0, 1200.0), res_enum.MIXED, 20.0, True, -1, ["Sector_Compound", "Sector_Refinery", "Sector_Oasis", "Sector_SouthDunes"]),
        ("Sector_Oasis", "North Oasis", 15.0, -175.0, (5600.0, 4600.0, 1200.0), res_enum.MANPOWER, 22.0, True, -1, ["Sector_WadiCrossing", "Sector_NERidge", "Sector_Compound"]),
        ("Sector_SouthDunes", "South Dunes", 18.0, 165.0, (4800.0, 4200.0, 1200.0), res_enum.MUNITIONS, 20.0, True, -1, ["Sector_WadiCrossing", "Sector_SWDunes", "Sector_Refinery"]),
        ("Sector_NERidge", "NE Ridge", 108.0, -98.0, (4200.0, 3600.0, 1200.0), res_enum.FUEL, 18.0, False, -1, ["Sector_Oasis", "Sector_Refinery"]),
        ("Sector_SWDunes", "SW Knoll", -155.0, 160.0, (4600.0, 4000.0, 1200.0), res_enum.MUNITIONS, 18.0, False, -1, ["Sector_Compound", "Sector_SouthDunes"]),
    ]
    for sid, dname, xm, ym, ext, rtype, rval, is_vp, owner, nbrs in sectors:
        zm = sampler.height_m(xm, ym)
        sv = ell.spawn_actor_from_class(
            unreal.WW3SectorVolume,
            unreal.Vector(xm * 100.0, ym * 100.0, zm * 100.0),
        )
        sv.set_actor_label(sid)
        sv.set_folder_path("Gameplay/Sectors")
        sv.set_editor_property("sector_id", unreal.Name(sid))
        sv.set_editor_property("display_name", dname)
        sv.set_editor_property("shape", shape_box)
        sv.set_editor_property("box_extent", unreal.Vector(*ext))
        sv.set_editor_property("resource_type", rtype)
        sv.set_editor_property("resource_value", rval)
        sv.set_editor_property("neighbor_sector_ids", [unreal.Name(n) for n in nbrs])
        sv.set_editor_property("victory_point", is_vp) if hasattr(sv, "victory_point") else sv.set_editor_property("b_victory_point", is_vp)
        sv.set_editor_property("initial_owner_team", owner)
        sv.set_editor_property("supply_radius_uu", 3000.0)
        # Ensure construction script runs so BoundsBox updates
        try:
            sv.modify()
        except Exception:
            pass
        print(f"  Placed {sid} (VP={is_vp}, owner={owner}) at ({xm},{ym},{zm:.2f})m")

    # 3. No-build volume on the oasis pond
    o = layout["oasis"]
    nb = ell.spawn_actor_from_class(
        unreal.WW3NoBuildVolume,
        unreal.Vector(o["cx"] * 100.0, o["cy"] * 100.0, o["water_z"] * 100.0),
    )
    nb.set_actor_label("NoBuild_OasisPond")
    nb.set_folder_path("Gameplay")
    nb.set_editor_property("shape", shape_box)
    nb.set_editor_property("box_extent", unreal.Vector(o["rx"] * 78.0, o["ry"] * 78.0, 800.0))
    nb.set_editor_property("reason", "Oasis pond water")
    print("  Placed NoBuild_OasisPond")

    saved = lvl_sub.save_current_level()
    print(f"save_current_level() -> {saved}")
    print("=== PLACE GAMEPLAY MARKERS END ===")


if __name__ == "__main__":
    main()
