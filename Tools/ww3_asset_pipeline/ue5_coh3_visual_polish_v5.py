#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Final Visual Micro-Polish V5.

1. Switches the 5 tree canopy leaf slots (island_tree_01:1, island_tree_02:1,
   island_tree_03:1, jacaranda_tree:2, fir_tree_01:2) onto M_WW3_CoH3_FoliageMasked
   (MSM_TwoSidedFoliage + alpha cutout + sunlit backlit transmission!).
2. Replaces brick-textured awning material on SM_WW3_M_hq / SM_WW3_Town_T1_Outpost
   canopy slots with weathered olive-sand canvas tarp (MI_PH_CanvasTarp).
"""

from __future__ import annotations

import json
from pathlib import Path
import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\coh3_polish_v5_report.json")


def ensure_color(tex):
    if isinstance(tex, unreal.Texture2D):
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        tex.set_editor_property("srgb", True)
        return tex
    return None


def ensure_normal(tex):
    if isinstance(tex, unreal.Texture2D):
        if tex.get_editor_property("compression_settings") != unreal.TextureCompressionSettings.TC_NORMALMAP:
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property("srgb", False)
            eal.save_asset(tex.get_path_name().split(".")[0], only_if_is_dirty=False)
        return tex
    return None


def load_or_create_mi(pkg_path: str, parent_mat: unreal.MaterialInterface) -> unreal.MaterialInstanceConstant:
    if eal.does_asset_exist(pkg_path):
        obj = eal.load_asset(pkg_path)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.set_material_instance_parent(obj, parent_mat)
            return obj
        eal.delete_asset(pkg_path)
    parent, name = pkg_path.rsplit("/", 1)
    mi = asset_tools.create_asset(name, parent, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    mel.set_material_instance_parent(mi, parent_mat)
    return mi


def main() -> None:
    m_fmask = eal.load_asset("/Game/Materials/M_WW3_CoH3_FoliageMasked")
    m_prop  = eal.load_asset("/Game/Materials/M_WW3_CoH3_PropInstanced")
    assert isinstance(m_fmask, unreal.Material) and isinstance(m_prop, unreal.Material)

    # 1. Exact 5 tree leaf/twig slots -> sunlit MSM_TwoSidedFoliage alpha-masked canopies!
    tree_leaf_slots = [
        ("island_tree_01", 1,
         "/Game/Assets/CoH3_Env/island_tree_01_src/island_tree_01/Textures/04_island_tree_01_leaves_diff-island_tree_01_leaves_alpha",
         "/Game/Assets/CoH3_Env/island_tree_01_src/island_tree_01/Textures/05_island_tree_01_leaves_nor_gl",
         (0.86, 1.28, 0.50), (0.04, 0.09, 0.02)),
        ("island_tree_02", 1,
         "/Game/Assets/CoH3_Env/island_tree_02_src/island_tree_02/Textures/04_island_tree_02_leaves_diff-island_tree_02_leaves_alpha",
         "/Game/Assets/CoH3_Env/island_tree_02_src/island_tree_02/Textures/05_island_tree_02_leaves_nor_gl",
         (0.90, 1.32, 0.52), (0.05, 0.10, 0.02)),
        ("island_tree_03", 1,
         "/Game/Assets/CoH3_Env/island_tree_03_src/island_tree_03/Textures/04_island_tree_03_leaves_diff-island_tree_03_leaves_alpha",
         "/Game/Assets/CoH3_Env/island_tree_03_src/island_tree_03/Textures/05_island_tree_03_leaves_nor_gl",
         (0.84, 1.24, 0.48), (0.04, 0.09, 0.02)),
        ("jacaranda_tree", 2,
         "/Game/Assets/CoH3_Env/jacaranda_tree_src/jacaranda_tree/Textures/03_jacaranda_tree_leaves_diff-jacaranda_tree_leaves_alpha",
         "/Game/Assets/CoH3_Env/jacaranda_tree_src/jacaranda_tree/Textures/04_jacaranda_tree_leaves_nor_gl",
         (0.88, 1.30, 0.52), (0.05, 0.10, 0.02)),
        ("fir_tree_01", 2,
         "/Game/Assets/CoH3_Env/fir_tree_01_src/fir_tree_01/Textures/09_fir_tree_01_twig_diff-fir_tree_01_twig_alpha",
         "/Game/Assets/CoH3_Env/fir_tree_01_src/fir_tree_01/Textures/10_fir_tree_01_twig_nor_gl",
         (0.68, 1.18, 0.52), (0.03, 0.08, 0.02)),
    ]

    fol_out = {}
    for mname, sidx, dp, np_, tint, lift in tree_leaf_slots:
        sm_pkg = f"/Game/Assets/CoH3_Env/{mname}"
        sm = eal.load_asset(sm_pkg)
        if not isinstance(sm, unreal.StaticMesh):
            continue
        mi_pkg = f"/Game/Materials/CoH3_Foliage/MI_Foliage_{mname}_{sidx}"
        mi = load_or_create_mi(mi_pkg, m_fmask)
        dt = ensure_color(eal.load_asset(dp))
        nt = ensure_normal(eal.load_asset(np_))
        if dt: mel.set_material_instance_texture_parameter_value(mi, "DiffuseTex", dt)
        if nt: mel.set_material_instance_texture_parameter_value(mi, "NormalTex", nt)
        mel.set_material_instance_vector_parameter_value(mi, "LeafTint", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
        mel.set_material_instance_vector_parameter_value(mi, "OliveLift", unreal.LinearColor(lift[0], lift[1], lift[2], 1.0))
        mel.update_material_instance(mi)
        eal.save_asset(mi_pkg, only_if_is_dirty=False)
        sm.set_material(sidx, mi)
        eal.save_asset(sm_pkg, only_if_is_dirty=False)
        fol_out[f"{mname}:{sidx}"] = "OK"

    # 2. Build realistic weathered olive-tan canvas tarp MI for HQ/Barracks cloth awnings (replaces brick plaster on cloth!)
    tarp_pkg = "/Game/Materials/CoH3_PBR/MI_PH_CanvasTarp"
    tarp_mi = load_or_create_mi(tarp_pkg, m_prop)
    sand_d = ensure_color(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_clay_plaster_D"))
    sand_n = ensure_normal(eal.load_asset("/Game/Textures/CoH3_PBR/T_PH_clay_plaster_N"))
    if sand_d: mel.set_material_instance_texture_parameter_value(tarp_mi, "DiffuseTex", sand_d)
    if sand_n: mel.set_material_instance_texture_parameter_value(tarp_mi, "NormalTex", sand_n)
    mel.set_material_instance_vector_parameter_value(tarp_mi, "ColorTint", unreal.LinearColor(0.58, 0.56, 0.44, 1.0))
    mel.set_material_instance_scalar_parameter_value(tarp_mi, "RoughnessVal", 0.92)
    mel.set_material_instance_scalar_parameter_value(tarp_mi, "MetallicVal", 0.0)
    mel.update_material_instance(tarp_mi)
    eal.save_asset(tarp_pkg, only_if_is_dirty=False)

    # Check SM_WW3_M_hq & SM_WW3_M_barracks slot names so cloth awning uses MI_PH_CanvasTarp
    hq_slots = {}
    for bpkg in ["/Game/Assets/Blocs/Axis/SM_WW3_M_hq", "/Game/Assets/Blocs/Axis/SM_WW3_M_barracks"]:
        sm = eal.load_asset(bpkg) if eal.does_asset_exist(bpkg) else None
        if not isinstance(sm, unreal.StaticMesh):
            continue
        mats = []
        changed = False
        for i in range(16):
            m = sm.get_material(i)
            if not m:
                break
            mn = m.get_name()
            mats.append(f"{i}:{mn}")
            # On b_hq_me kitbashed into SM_WW3_M_hq, check static mesh slot name for cloth/tarp/awning
        try:
            sm_mats = sm.get_editor_property("static_materials")
            for idx, entry in enumerate(sm_mats):
                sname = str(entry.material_slot_name).lower()
                if any(k in sname for k in ("tarp", "cloth", "canopy", "awning", "tent", "fabric")):
                    sm.set_material(idx, tarp_mi)
                    changed = True
                    mats[idx] += "->TARP"
        except Exception:
            pass
        if changed:
            eal.save_asset(bpkg, only_if_is_dirty=False)
        hq_slots[bpkg] = mats

    REPORT_PATH.write_text(json.dumps({"tree_leaves": fol_out, "hq_slots": hq_slots}, indent=2), encoding="utf-8")
    unreal.log("[CoH3PolishV5] DONE")


if __name__ == "__main__":
    main()
