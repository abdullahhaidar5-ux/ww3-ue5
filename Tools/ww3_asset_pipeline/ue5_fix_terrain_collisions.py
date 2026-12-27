#!/usr/bin/env python3
"""Fix Chaos TriMesh Complex-As-Simple collision on all 13 /Game/Maps/Terrain/SM_WW3_Terrain_* assets (UE 5.8)."""
import json
from pathlib import Path
import unreal

eal = unreal.EditorAssetLibrary
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
TERRAIN_DIR = "/Game/Maps/Terrain"
REPORT = Path(r"C:\WW3_Build\_Staging\Logs\terrain_collision_fix_report.json")

fixed = []
errors = []
for ap in sorted(eal.list_assets(TERRAIN_DIR, recursive=False)):
    pkg = ap.split(".")[0]
    if "SM_WW3_Terrain_" not in pkg:
        continue
    sm = eal.load_asset(pkg)
    if not isinstance(sm, unreal.StaticMesh):
        continue
    try:
        sm.modify()
        try:
            sm_sub.remove_collisions(sm)
        except Exception:
            pass
        try:
            sm.set_editor_property("allow_cpu_access", True)
        except Exception:
            pass
        bs = sm.get_editor_property("body_setup")
        if bs is not None:
            bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
            sm.set_editor_property("body_setup", bs)
        eal.save_asset(pkg, only_if_is_dirty=False)
        fixed.append(pkg.rsplit("/", 1)[-1])
    except Exception as exc:
        errors.append(f"{pkg}: {exc}")

REPORT.parent.mkdir(parents=True, exist_ok=True)
REPORT.write_text(json.dumps({"fixed_count": len(fixed), "fixed": fixed, "errors": errors}, indent=2), encoding="utf-8")
unreal.log(f"[TerrainColFix] fixed={len(fixed)} errors={len(errors)}")
