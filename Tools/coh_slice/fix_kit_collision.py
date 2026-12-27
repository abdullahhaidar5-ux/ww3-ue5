"""Fix missing collision hulls on /Game/Environment/Desert/Kit/Meshes/*
(ue_import_report.json showed convex_hulls=0), enable used_with_nanite on
M_VehicleMaster/M_VehicleDecal (if imported), and report Track_L/R material slots.
"""
from __future__ import annotations

import unreal

KIT_DIR = "/Game/Environment/Desert/Kit/Meshes"
DECOMP_MESHES = {
    "SM_CompoundWall_Gate",
    "SM_CompoundWall_Breached",
    "SM_House1F_Courtyard",
    "SM_House2F_Ruined",
    "SM_Sandbag_MGNest",
    "SM_Sandbag_Curved",
    "SM_Hesco_Corner",
    "SM_Watchtower_Wood",
    "SM_Refinery_PipeRack_10m",
}


def fix_kit_collisions() -> None:
    smes = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
    paths = sorted(unreal.EditorAssetLibrary.list_assets(KIT_DIR, recursive=False, include_folder=False))
    fixed = 0
    for ap in paths:
        sm = unreal.EditorAssetLibrary.load_asset(ap)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        name = sm.get_name()
        body = sm.get_editor_property("body_setup")
        if not body:
            continue
        agg = body.get_editor_property("agg_geom")
        n_cvx = len(agg.get_editor_property("convex_elems"))
        n_box = len(agg.get_editor_property("box_elems"))
        if n_cvx + n_box > 0:
            continue

        # Remove any empty collision state first, then generate appropriate hull(s)
        try:
            smes.remove_collisions(sm)
            if name in DECOMP_MESHES:
                # Convex decomposition keeps gate arches, doorways, and breaches open!
                ok = smes.set_convex_decomposition_collisions(sm, 6, 16, 40000)
                if not ok:
                    smes.add_simple_collisions(sm, unreal.ScriptingCollisionShapeType.BOX)
            else:
                smes.add_simple_collisions(sm, unreal.ScriptingCollisionShapeType.BOX)
            body2 = sm.get_editor_property("body_setup")
            agg2 = body2.get_editor_property("agg_geom")
            c2 = len(agg2.get_editor_property("convex_elems"))
            b2 = len(agg2.get_editor_property("box_elems"))
            body2.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_DEFAULT)
            unreal.EditorAssetLibrary.save_loaded_asset(sm)
            print(f"  Collision {name}: convex={c2} box={b2} (mode={'decomp' if name in DECOMP_MESHES else 'box'})")
            fixed += 1
        except Exception as e:
            print(f"WARN: collision on {name}: {e}")
    print(f"Fixed collision hulls on {fixed} kit meshes.")


def fix_vehicle_materials_and_check_tracks() -> None:
    mat_dir = "/Game/Vehicles/Coh/Materials"
    if not unreal.EditorAssetLibrary.does_directory_exist(mat_dir):
        print("Vehicles not imported yet; skipping M_VehicleMaster check.")
        return
    for mname in ("M_VehicleMaster", "M_VehicleDecal"):
        p = f"{mat_dir}/{mname}"
        m = unreal.EditorAssetLibrary.load_asset(p)
        if isinstance(m, unreal.Material):
            changed = False
            for flag in ("used_with_nanite", "used_with_instanced_static_meshes"):
                try:
                    if not m.get_editor_property(flag):
                        m.set_editor_property(flag, True)
                        changed = True
                except Exception:
                    pass
            if changed:
                unreal.MaterialEditingLibrary.recompile_material(m)
                unreal.EditorAssetLibrary.save_loaded_asset(m)
                print(f"Enabled Nanite/ISM flags on {p}")
            else:
                print(f"{p} already has Nanite/ISM flags.")
    for ap in unreal.EditorAssetLibrary.list_assets(mat_dir, recursive=False, include_folder=False):
        a = unreal.EditorAssetLibrary.load_asset(ap)
        if isinstance(a, unreal.MaterialInstanceConstant):
            unreal.EditorAssetLibrary.save_loaded_asset(a)

    # Check Track_L/R material slot 0 vs TrackRubber!
    for veh in ("M1A2_Abrams", "T72A", "T55A", "M2A3_Bradley"):
        for side in ("Track_L", "Track_R"):
            tp = f"/Game/Vehicles/Coh/{veh}/SM_{veh}_{side}"
            sm = unreal.EditorAssetLibrary.load_asset(tp)
            if isinstance(sm, unreal.StaticMesh):
                slots = []
                for i, smat in enumerate(sm.get_editor_property("static_materials")):
                    mi = smat.get_editor_property("material_interface")
                    slots.append(f"[{i}] slot={smat.get_editor_property('material_slot_name')} mat={mi.get_name() if mi else 'None'}")
                print(f"  TRACK {veh}_{side}: " + ", ".join(slots))


def main() -> None:
    print("=== FIX KIT COLLISION & VEHICLE NANITE START ===")
    fix_kit_collisions()
    fix_vehicle_materials_and_check_tracks()
    print("=== FIX KIT COLLISION & VEHICLE NANITE END ===")


if __name__ == "__main__":
    main()
