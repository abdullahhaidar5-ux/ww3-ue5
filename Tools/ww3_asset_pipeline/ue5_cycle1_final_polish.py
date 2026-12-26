#!/usr/bin/env python3
"""WW3 (UE 5.8) — Cycle 1 Final Micro-Polish:
  1. Fix white/clay materials on ALL SM_WW3_Inf_* & sol_{w,e,m}_* infantry StaticMeshes.
  2. Disable Nanite on additive SM_WW3_RocketExhaustCone (0 shader/usage warnings total!).
  3. Fix SM_WW3_M_hq roof canopy slot to MI_PH_CanvasTarp.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List

import unreal

eal = unreal.EditorAssetLibrary
REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\cycle1_final_micro_polish.json")


def main() -> None:
    report: Dict[str, Any] = {"infantry_fixed": [], "soldiers_fixed": [], "exhaust_nanite_off": False, "hq_slots": []}

    mi_w = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_West")
    mi_e = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_East")
    mi_m = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_Camo_Axis")
    mi_gear = eal.load_asset("/Game/Materials/UnitSkins/MI_Skin_Inf_TacGear")
    m_skin = eal.load_asset("/Game/Materials/M_WW3_CoH3_HumanSkin")
    m_metal = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal") or mi_gear

    # 1. Fix ALL /Game/Assets/Infantry/SM_WW3_Inf_* meshes (eliminates white clay ATGM/Sniper/Engineer/Rifleman!)
    if eal.does_directory_exist("/Game/Assets/Infantry"):
        for ap in sorted(eal.list_assets("/Game/Assets/Infantry", recursive=True)):
            pkg = ap.split(".")[0]
            sm = eal.load_asset(pkg)
            if not isinstance(sm, unreal.StaticMesh):
                continue
            slots_info: List[str] = []
            for idx, entry in enumerate(sm.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                cur_m = entry.material_interface.get_name().lower() if entry.material_interface else ""
                if "skin" in sn or "face" in sn or "head" in sn or "skin" in cur_m:
                    mat = m_skin
                elif "gear" in sn or "vest" in sn or "pack" in sn or "helmet" in sn or "boot" in sn or "gear" in cur_m:
                    mat = mi_gear
                elif "gun" in sn or "weapon" in sn or "metal" in sn or "rifle" in sn or "tube" in sn or "launcher" in sn:
                    mat = m_metal
                else:
                    mat = mi_w
                if mat:
                    sm.set_material(idx, mat)
                    slots_info.append(f"{idx}:{sn}->{mat.get_name()}")
            eal.save_asset(pkg, only_if_is_dirty=False)
            report["infantry_fixed"].append({pkg: slots_info})

    # 2. Fix ALL /Game/Assets/Soldiers/sol_{w,e,m}/*.uasset StaticMeshes directly so they NEVER show grey clay!
    for key, mi_camo in [("sol_w", mi_w), ("sol_e", mi_e), ("sol_m", mi_m)]:
        sdir = f"/Game/Assets/Soldiers/{key}"
        if not eal.does_directory_exist(sdir) or not mi_camo:
            continue
        fixed_cnt = 0
        for ap in sorted(eal.list_assets(sdir, recursive=True)):
            pkg = ap.split(".")[0]
            sm = eal.load_asset(pkg)
            if not isinstance(sm, unreal.StaticMesh):
                continue
            for idx, entry in enumerate(sm.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name).lower()
                mat = m_skin if ("skin" in sn or "face" in sn) else (mi_gear if "gear" in sn else mi_camo)
                sm.set_material(idx, mat)
            eal.save_asset(pkg, only_if_is_dirty=False)
            fixed_cnt += 1
        report["soldiers_fixed"].append({key: fixed_cnt})

    # 3. Disable Nanite on additive translucent SM_WW3_RocketExhaustCone -> 0 Nanite warnings total!
    exh_pkg = "/Game/Assets/Cycle1/SM_WW3_RocketExhaustCone"
    if eal.does_asset_exist(exh_pkg):
        sm = eal.load_asset(exh_pkg)
        if isinstance(sm, unreal.StaticMesh):
            ns = sm.get_editor_property("nanite_settings")
            ns.enabled = False
            sm.set_editor_property("nanite_settings", ns)
            eal.save_asset(exh_pkg, only_if_is_dirty=False)
            report["exhaust_nanite_off"] = True

    # 4. Inspect & fix SM_WW3_M_hq canopy/sunshade tarp slot -> MI_PH_CanvasTarp!
    mi_tarp = eal.load_asset("/Game/Materials/CoH3_PBR/MI_PH_CanvasTarp")
    hq_pkg = "/Game/Assets/Blocs/Axis/SM_WW3_M_hq"
    if eal.does_asset_exist(hq_pkg):
        hq = eal.load_asset(hq_pkg)
        if isinstance(hq, unreal.StaticMesh):
            changed = False
            for idx, entry in enumerate(hq.get_editor_property("static_materials")):
                sn = str(entry.material_slot_name)
                mname = entry.material_interface.get_name() if entry.material_interface else "None"
                report["hq_slots"].append(f"{idx}:{sn}={mname}")
                low = sn.lower()
                if mi_tarp and any(tok in low for tok in ("accent", "trim", "tarp", "canopy", "cloth", "shade", "awning", "canvas", "roof")):
                    hq.set_material(idx, mi_tarp)
                    changed = True
            if changed:
                eal.save_asset(hq_pkg, only_if_is_dirty=False)

    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[Cycle1FinalMicroPolish] DONE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
