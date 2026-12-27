#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 6 Headless Content Upgrade:
  1. Import all 20 split HD Hull/Turret GLBs into /Game/Assets/Wave6_Turrets/
     and copy each slot's existing 2K PBR material from the original Cycle4-9 HD StaticMesh.
  2. Upgrade /Game/Materials/M_WW3_CoH3_Terrain to blend baked DEM VertexColor splats
     (G=asphalt roads, B=wet shoreline/riverbed, A=mountain rock scree) gated by
     scalar parameter `UseVertexSplat` (default 0.0; set to 1.0 on DEM terrains at runtime).
"""

import json
from pathlib import Path
from typing import Any, Dict, Optional

import unreal

MANIFEST_PATH = Path(r"C:\WW3_Build\_Staging\Converted\Wave6_Turrets\hd_turret_manifest.json")
OUT_REPORT = Path(r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\wave6_ue5_import_report.json")

SOURCE_UE_PATHS: Dict[str, str] = {
    "SM_WW3_Unit_MLRS_HD": "/Game/Assets/Cycle4/SM_WW3_Unit_MLRS_HD",
    "SM_WW3_Unit_SAMLauncher_HD": "/Game/Assets/Cycle4/SM_WW3_Unit_SAMLauncher_HD",
    "SM_WW3_Unit_RadarSite_HD": "/Game/Assets/Cycle4/SM_WW3_Unit_RadarSite_HD",
    "SM_WW3_Unit_IFV_HD": "/Game/Assets/Cycle5/SM_WW3_Unit_IFV_HD",
    "SM_WW3_Unit_MBT_West_HD": "/Game/Assets/Cycle6/SM_WW3_Unit_MBT_West_HD",
    "SM_WW3_Unit_MBT_East_HD": "/Game/Assets/Cycle6/SM_WW3_Unit_MBT_East_HD",
    "SM_WW3_Unit_SPG_Howitzer_HD": "/Game/Assets/Cycle7/SM_WW3_Unit_SPG_Howitzer_HD",
    "SM_WW3_Unit_SuperTank_HD": "/Game/Assets/Cycle8/SM_WW3_Unit_SuperTank_HD",
    "SM_WW3_Def_AutocannonBunker_HD": "/Game/Assets/Cycle9/SM_WW3_Def_AutocannonBunker_HD",
    "SM_WW3_Def_MissileBattery_HD": "/Game/Assets/Cycle9/SM_WW3_Def_MissileBattery_HD",
}

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()


def safe_set(obj: Any, prop: str, val: Any) -> None:
    try:
        obj.set_editor_property(prop, val)
    except Exception:
        pass


def must_connect(src: Any, src_pin: str, dst: Any, dst_pin: str, tag: str) -> None:
    ok = mel.connect_material_expressions(src, src_pin, dst, dst_pin)
    if not ok:
        raise RuntimeError(f"Material connect failed [{tag}]: {src_pin} -> {dst_pin}")


def must_connect_prop(src: Any, src_pin: str, prop: Any, tag: str) -> None:
    ok = mel.connect_material_property(src, src_pin, prop)
    if not ok:
        raise RuntimeError(f"Material property connect failed [{tag}]: {prop}")


def import_split_turrets() -> Dict[str, Any]:
    report: Dict[str, Any] = {"imported": [], "errors": []}
    if not MANIFEST_PATH.is_file():
        report["errors"].append(f"Missing manifest: {MANIFEST_PATH}")
        return report

    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    dest_dir = "/Game/Assets/Wave6_Turrets"
    gunmetal = eal.load_asset("/Game/Materials/Blocs/MI_WW3_Gunmetal") if eal.does_asset_exist("/Game/Materials/Blocs/MI_WW3_Gunmetal") else None

    for stem, entry in manifest.items():
        src_pkg = SOURCE_UE_PATHS.get(stem, "")
        src_sm = eal.load_asset(src_pkg) if (src_pkg and eal.does_asset_exist(src_pkg)) else None
        src_mat_by_name: Dict[str, unreal.MaterialInterface] = {}
        src_mat_list = []
        if isinstance(src_sm, unreal.StaticMesh):
            try:
                for smat in src_sm.get_editor_property("static_materials"):
                    m_iface = smat.material_interface
                    s_name = str(smat.material_slot_name).lower()
                    if m_iface:
                        src_mat_list.append(m_iface)
                        if s_name:
                            src_mat_by_name[s_name] = m_iface
            except Exception as exc:
                report["errors"].append(f"Read source mats failed for {stem}: {exc}")

        for suffix, glb_key in (("Hull", "hull_glb"), ("Turret", "turret_glb")):
            glb_path = str(entry.get(glb_key, ""))
            asset_name = f"{stem}_{suffix}"
            pkg_path = f"{dest_dir}/{asset_name}"
            if not Path(glb_path).is_file():
                report["errors"].append(f"Missing GLB: {glb_path}")
                continue

            try:
                sm = eal.load_asset(pkg_path) if eal.does_asset_exist(pkg_path) else None
                if not isinstance(sm, unreal.StaticMesh):
                    src_subdir = f"{dest_dir}/{asset_name}_w6src"
                    if eal.does_directory_exist(src_subdir):
                        eal.delete_directory(src_subdir)

                    task = unreal.AssetImportTask()
                    task.set_editor_property("filename", glb_path)
                    task.set_editor_property("destination_path", src_subdir)
                    task.set_editor_property("destination_name", asset_name)
                    task.set_editor_property("replace_existing", True)
                    task.set_editor_property("automated", True)
                    task.set_editor_property("save", True)
                    asset_tools.import_asset_tasks([task])

                    candidates = []
                    if eal.does_directory_exist(src_subdir):
                        for ap in eal.list_assets(src_subdir, recursive=True):
                            p0 = ap.split(".")[0]
                            obj = eal.load_asset(p0)
                            if isinstance(obj, unreal.StaticMesh):
                                b = obj.get_bounds().box_extent
                                vol = float(max(b.x, 1.0) * max(b.y, 1.0) * max(b.z, 1.0))
                                candidates.append((vol, p0))
                    if not candidates:
                        if eal.does_directory_exist(src_subdir):
                            eal.delete_directory(src_subdir)
                        report["errors"].append(f"StaticMesh not found after import: {pkg_path}")
                        continue

                    candidates.sort(key=lambda x: -x[0])
                    best_pkg = candidates[0][1]
                    if eal.does_asset_exist(pkg_path):
                        eal.delete_asset(pkg_path)
                    if not eal.duplicate_asset(best_pkg, pkg_path):
                        if eal.does_directory_exist(src_subdir):
                            eal.delete_directory(src_subdir)
                        report["errors"].append(f"Duplicate failed: {best_pkg} -> {pkg_path}")
                        continue
                    if eal.does_directory_exist(src_subdir):
                        eal.delete_directory(src_subdir)

                    sm = eal.load_asset(pkg_path)
                    if not isinstance(sm, unreal.StaticMesh):
                        report["errors"].append(f"Reload failed: {pkg_path}")
                        continue

                sm.modify()
                mat_slots = sm.get_editor_property("static_materials")
                bound = 0
                for idx, slot in enumerate(mat_slots):
                    sname = str(slot.material_slot_name).lower()
                    chosen = src_mat_by_name.get(sname)
                    if chosen is None:
                        for k, v in src_mat_by_name.items():
                            if sname and (sname in k or k in sname):
                                chosen = v
                                break
                    if chosen is None and src_mat_list:
                        if "darkmetal" in sname or "gunmetal" in sname:
                            chosen = gunmetal or src_mat_list[min(idx, len(src_mat_list) - 1)]
                        else:
                            chosen = src_mat_list[min(idx, len(src_mat_list) - 1)]
                    if chosen is not None:
                        sm.set_material(idx, chosen)
                        bound += 1
                saved = bool(eal.save_asset(pkg_path, only_if_is_dirty=False))
                report["imported"].append({
                    "asset": pkg_path,
                    "slots": len(mat_slots),
                    "bound": bound,
                    "saved": saved,
                })
            except Exception as exc:
                report["errors"].append(f"Import failed for {asset_name}: {exc}")

    return report


def upgrade_terrain_with_vertex_splat() -> Dict[str, Any]:
    pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
    mat = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
    if not isinstance(mat, unreal.Material):
        return {"status": "MISSING"}

    def get_t(name: str) -> Optional[unreal.Texture2D]:
        p = f"/Game/Textures/CoH3_PBR/T_PH_{name}"
        o = eal.load_asset(p) if eal.does_asset_exist(p) else None
        return o if isinstance(o, unreal.Texture2D) else None

    sand_d, sand_n, sand_a = get_t("coast_sand_01_D"), get_t("coast_sand_01_N"), get_t("coast_sand_01_ARM")
    dirt_d, dirt_n, dirt_a = get_t("dirt_aerial_02_D"), get_t("dirt_aerial_02_N"), get_t("dirt_aerial_02_ARM")
    grass_d, grass_n, grass_a = get_t("sparse_grass_D"), get_t("sparse_grass_N"), get_t("sparse_grass_ARM")
    rock_d, rock_n = get_t("byzantine_stone_wall_D"), get_t("byzantine_stone_wall_N")
    if not (sand_d and dirt_d and grass_d and rock_d and sand_n and dirt_n and grass_n and rock_n and sand_a):
        return {"status": "MISSING_TEXTURES"}

    mel.delete_all_material_expressions(mat)
    safe_set(mat, "used_with_nanite", True)
    safe_set(mat, "used_with_instanced_static_meshes", True)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # World-space XY UVs (1 tile = 460 cm)
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1800, 0)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1600, 0)
    wp_xy.set_editor_property("r", True); wp_xy.set_editor_property("g", True)
    wp_xy.set_editor_property("b", False); wp_xy.set_editor_property("a", False)
    must_connect(wp, "", wp_xy, "", "t.xy")
    k_uv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1600, 120)
    k_uv.set_editor_property("r", 1.0 / 460.0)
    uv_main = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1420, 40)
    must_connect(wp_xy, "", uv_main, "A", "t.uvA"); must_connect(k_uv, "", uv_main, "B", "t.uvB")

    # Baked DEM VertexColor splat (R=dirt, G=asphalt road, B=wet shore, A=mountain rock scree)
    # Gated by UseVertexSplat (default 0.0 so legacy DesertStorm flat plane stays unaffected!)
    vcol = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1500, -780)
    p_vs = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1500, -600)
    p_vs.set_editor_property("parameter_name", "UseVertexSplat")
    p_vs.set_editor_property("default_value", 0.0)

    m_road = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -820)
    must_connect(vcol, "G", m_road, "A", "vc.g"); must_connect(p_vs, "", m_road, "B", "vc.gvs")
    mask_road = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1080, -820)
    must_connect(m_road, "", mask_road, "", "vc.road")

    m_wet = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -700)
    must_connect(vcol, "B", m_wet, "A", "vc.b"); must_connect(p_vs, "", m_wet, "B", "vc.bvs")
    mask_wet = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -1080, -700)
    must_connect(m_wet, "", mask_wet, "", "vc.wet")

    m_vrock = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1260, -580)
    must_connect(vcol, "A", m_vrock, "A", "vc.a"); must_connect(p_vs, "", m_vrock, "B", "vc.avs")
    k_vr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1260, -500)
    k_vr.set_editor_property("r", 0.72)
    m_vrock2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1080, -580)
    must_connect(m_vrock, "", m_vrock2, "A", "vc.ra"); must_connect(k_vr, "", m_vrock2, "B", "vc.rb")

    # Organic WorldPosition noise masks
    noise_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -300)
    safe_set(noise_dirt, "scale", 0.00028); safe_set(noise_dirt, "levels", 3)
    mel.connect_material_expressions(wp, "", noise_dirt, "")
    mask_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -960, -300)
    must_connect(noise_dirt, "", mask_dirt, "", "t.md")

    noise_grass = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1140, -480)
    safe_set(noise_grass, "scale", 0.00018); safe_set(noise_grass, "levels", 4)
    mel.connect_material_expressions(wp, "", noise_grass, "")
    k_gmul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1140, -380)
    k_gmul.set_editor_property("r", 1.35)
    g_boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -960, -480)
    must_connect(noise_grass, "", g_boost, "A", "t.gbA"); must_connect(k_gmul, "", g_boost, "B", "t.gbB")
    mask_grass_raw = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -800, -480)
    must_connect(g_boost, "", mask_grass_raw, "", "t.mg")

    # Aridity suppresses grass cleanly on desert/arid maps
    p_arid = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -960, -640)
    p_arid.set_editor_property("parameter_name", "AridityAmount"); p_arid.set_editor_property("default_value", 0.25)
    om_arid = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -800, -640)
    must_connect(p_arid, "", om_arid, "", "t.oma")
    mask_grass = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -640, -520)
    must_connect(mask_grass_raw, "", mask_grass, "A", "t.mga"); must_connect(om_arid, "", mask_grass, "B", "t.mgb")

    # Slope mask from VertexNormalWS.Z + DEM VertexColor.A rocky ridge boost
    vnorm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1320, 460)
    nz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1140, 460)
    nz.set_editor_property("r", False); nz.set_editor_property("g", False)
    nz.set_editor_property("b", True); nz.set_editor_property("a", False)
    must_connect(vnorm, "", nz, "", "t.nz")
    om_z = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -960, 460)
    must_connect(nz, "", om_z, "", "t.omz")
    k_smul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 560)
    k_smul.set_editor_property("r", 4.5)
    slope_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -800, 480)
    must_connect(om_z, "", slope_m, "A", "t.smA"); must_connect(k_smul, "", slope_m, "B", "t.smB")
    slope_add = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -700, 480)
    must_connect(slope_m, "", slope_add, "A", "t.saA"); must_connect(m_vrock2, "", slope_add, "B", "t.saB")
    mask_slope = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -580, 480)
    must_connect(slope_add, "", mask_slope, "", "t.msl")

    def samp(tex: unreal.Texture2D, x: int, y: int, stype: unreal.MaterialSamplerType) -> Any:
        s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        s.set_editor_property("texture", tex)
        s.set_editor_property("sampler_type", stype)
        must_connect(uv_main, "", s, "UVs", "t.samp")
        return s

    s_sd = samp(sand_d, -1040, -100, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_dd = samp(dirt_d, -1040, 80, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_gd = samp(grass_d, -1040, 260, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_rd = samp(rock_d, -1040, 620, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    l1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -700, -40)
    must_connect(s_sd, "RGB", l1, "A", "t.l1A"); must_connect(s_dd, "RGB", l1, "B", "t.l1B"); must_connect(mask_dirt, "", l1, "Alpha", "t.l1Al")
    l2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -500, 60)
    must_connect(l1, "", l2, "A", "t.l2A"); must_connect(s_gd, "RGB", l2, "B", "t.l2B"); must_connect(mask_grass, "", l2, "Alpha", "t.l2Al")
    l3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, 140)
    must_connect(l2, "", l3, "A", "t.l3A"); must_connect(s_rd, "RGB", l3, "B", "t.l3B"); must_connect(mask_slope, "", l3, "Alpha", "t.l3Al")

    # Macro warmth variation
    k_m0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -240)
    k_m0.set_editor_property("constant", unreal.LinearColor(0.84, 0.79, 0.72, 1.0))
    k_m1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -140)
    k_m1.set_editor_property("constant", unreal.LinearColor(1.12, 1.08, 0.98, 1.0))
    lmac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -300, -180)
    must_connect(k_m0, "", lmac, "A", "t.mA"); must_connect(k_m1, "", lmac, "B", "t.mB"); must_connect(mask_dirt, "", lmac, "Alpha", "t.mAl")

    cm1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -120, 0)
    must_connect(l3, "", cm1, "A", "t.c1A"); must_connect(lmac, "", cm1, "B", "t.c1B")

    # Dynamic Urban Asphalt/Concrete blend (UrbanAmount 0..1)
    p_urb = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, -240)
    p_urb.set_editor_property("parameter_name", "UrbanAmount"); p_urb.set_editor_property("default_value", 0.0)
    c_urb = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -120, -140)
    c_urb.set_editor_property("constant", unreal.LinearColor(0.24, 0.24, 0.25, 1.0))
    l_urb = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, -40)
    must_connect(cm1, "", l_urb, "A", "t.uA"); must_connect(c_urb, "", l_urb, "B", "t.uB"); must_connect(p_urb, "", l_urb, "Alpha", "t.uAl")

    # Dynamic Winter Snow blend (SnowAmount 0..1, modulated by upward normal so rocky cliffs peek through)
    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -120, 260)
    p_snow.set_editor_property("parameter_name", "SnowAmount"); p_snow.set_editor_property("default_value", 0.0)
    om_sl = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -120, 360)
    must_connect(mask_slope, "", om_sl, "", "t.omsl")
    sn_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 60, 280)
    must_connect(p_snow, "", sn_m, "A", "t.snA"); must_connect(om_sl, "", sn_m, "B", "t.snB")
    c_snow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 60, 160)
    c_snow.set_editor_property("constant", unreal.LinearColor(0.82, 0.86, 0.92, 1.0))
    l_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 220, 60)
    must_connect(l_urb, "", l_snow, "A", "t.lsA"); must_connect(c_snow, "", l_snow, "B", "t.lsB"); must_connect(sn_m, "", l_snow, "Alpha", "t.lsAl")

    # Dynamic BiomeTint multiplier
    p_btint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, 220, -160)
    p_btint.set_editor_property("parameter_name", "BiomeTint")
    p_btint.set_editor_property("default_value", unreal.LinearColor(1.0, 0.96, 0.89, 1.0))
    cm_biome = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 380, 0)
    must_connect(l_snow, "", cm_biome, "A", "t.fA"); must_connect(p_btint, "RGB", cm_biome, "B", "t.fB")

    # Wet shoreline darkening from VertexColor.B (damp coastal mud/sand)
    k_wet_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 380, -180)
    k_wet_col.set_editor_property("constant", unreal.LinearColor(0.56, 0.54, 0.50, 1.0))
    cm_wet_dark = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 520, -140)
    must_connect(cm_biome, "", cm_wet_dark, "A", "t.wdA"); must_connect(k_wet_col, "", cm_wet_dark, "B", "t.wdB")
    l_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 660, -20)
    must_connect(cm_biome, "", l_wet, "A", "t.lwA"); must_connect(cm_wet_dark, "", l_wet, "B", "t.lwB"); must_connect(mask_wet, "", l_wet, "Alpha", "t.lwAl")

    # Weathered asphalt road corridors from VertexColor.G (modulated with dirt noise so roads look worn & real!)
    c_asph0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 520, -340)
    c_asph0.set_editor_property("constant", unreal.LinearColor(0.11, 0.11, 0.12, 1.0))
    c_asph1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, 520, -240)
    c_asph1.set_editor_property("constant", unreal.LinearColor(0.19, 0.18, 0.17, 1.0))
    l_asph_var = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 680, -280)
    must_connect(c_asph0, "", l_asph_var, "A", "t.asA"); must_connect(c_asph1, "", l_asph_var, "B", "t.asB"); must_connect(mask_dirt, "", l_asph_var, "Alpha", "t.asAl")
    l_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 840, 0)
    must_connect(l_wet, "", l_road, "A", "t.lrA"); must_connect(l_asph_var, "", l_road, "B", "t.lrB"); must_connect(mask_road, "", l_road, "Alpha", "t.lrAl")
    must_connect_prop(l_road, "", unreal.MaterialProperty.MP_BASE_COLOR, "t.bc")

    # Normal blend
    s_sn = samp(sand_n, -1040, 820, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_dn = samp(dirt_n, -1040, 980, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_gn = samp(grass_n, -1040, 1140, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_rn = samp(rock_n, -1040, 1300, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    nl1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, 880)
    must_connect(s_sn, "RGB", nl1, "A", "t.nl1A"); must_connect(s_dn, "RGB", nl1, "B", "t.nl1B"); must_connect(mask_dirt, "", nl1, "Alpha", "t.nl1Al")
    nl2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -420, 980)
    must_connect(nl1, "", nl2, "A", "t.nl2A"); must_connect(s_gn, "RGB", nl2, "B", "t.nl2B"); must_connect(mask_grass, "", nl2, "Alpha", "t.nl2Al")
    nl3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, 1080)
    must_connect(nl2, "", nl3, "A", "t.nl3A"); must_connect(s_rn, "RGB", nl3, "B", "t.nl3B"); must_connect(mask_slope, "", nl3, "Alpha", "t.nl3Al")
    # Smooth asphalt roads slightly in normal map
    k_flat_n = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -220, 1240)
    k_flat_n.set_editor_property("constant", unreal.LinearColor(0.5, 0.5, 1.0, 1.0))
    nl_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 0, 1120)
    must_connect(nl3, "", nl_road, "A", "t.nlrA"); must_connect(k_flat_n, "", nl_road, "B", "t.nlrB"); must_connect(mask_road, "", nl_road, "Alpha", "t.nlrAl")
    must_connect_prop(nl_road, "", unreal.MaterialProperty.MP_NORMAL, "t.nor")

    # Roughness (matte ground 0.78..0.96, weathered asphalt 0.64, wet shoreline 0.28) & AO
    s_sa = samp(sand_a, -580, 1460, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    kr0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1520); kr0.set_editor_property("r", 0.78)
    kr1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1600); kr1.set_editor_property("r", 0.96)
    rl = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 1480)
    must_connect(kr0, "", rl, "A", "t.rA"); must_connect(kr1, "", rl, "B", "t.rB"); must_connect(s_sa, "G", rl, "Alpha", "t.rAl")
    kr_asph = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -140, 1620); kr_asph.set_editor_property("r", 0.64)
    rl_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, 1500)
    must_connect(rl, "", rl_road, "A", "t.rrA"); must_connect(kr_asph, "", rl_road, "B", "t.rrB"); must_connect(mask_road, "", rl_road, "Alpha", "t.rrAl")
    kr_wet = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 60, 1640); kr_wet.set_editor_property("r", 0.28)
    rl_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 260, 1520)
    must_connect(rl_road, "", rl_wet, "A", "t.rwA"); must_connect(kr_wet, "", rl_wet, "B", "t.rwB"); must_connect(mask_wet, "", rl_wet, "Alpha", "t.rwAl")
    must_connect_prop(rl_wet, "", unreal.MaterialProperty.MP_ROUGHNESS, "t.rough")
    must_connect_prop(s_sa, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION, "t.ao")

    kspec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 260, 260); kspec.set_editor_property("r", 0.24)
    must_connect_prop(kspec, "", unreal.MaterialProperty.MP_SPECULAR, "t.spec")

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {"status": "OK" if saved else "SAVE_FAILED"}


def main() -> None:
    res = {
        "turrets": import_split_turrets(),
        "terrain_shader": upgrade_terrain_with_vertex_splat(),
    }
    OUT_REPORT.parent.mkdir(parents=True, exist_ok=True)
    OUT_REPORT.write_text(json.dumps(res, indent=2), encoding="utf-8")
    unreal.log("WAVE6_IMPORT_REPORT: " + json.dumps(res))


if __name__ == "__main__":
    main()
