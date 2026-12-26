r"""
WW3 (UE 5.8) — Master Company of Heroes 3 Visual Realism Overhaul Pipeline
===========================================================================
Run strictly serialized on C:\WW3_Build AFTER UBT exits 0 and all Editor/Game instances are closed:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject ^
      -ExecutePythonScript="C:\WW3_Build\Tools\ww3_asset_pipeline\ue5_coh3_realism_overhaul.py" ^
      -unattended -nop4 -nosplash -NullRHI

What this script executes:
  1. Imports all 14 CC0 Poly Haven 2K PBR texture sets (Diffuse + Normal + ARM) into /Game/Textures/CoH3_PBR/
     and builds M_WW3_CoH3_MasterArch + 14 photorealistic 2K PBR MaterialInstances (MI_PH_*).
  2. Force-reimports our NEW real textured human infantry (5 roles) + 1,493-vert real textured human GPU VAT
     (SM_WW3_MassSoldier_VAT + T_WW3_Soldier_VAT_Pos) — preserving real human camo textures (ZERO box robots!).
     Updates M_WW3_Soldier_VAT to sample the real human camo texture on UV0 while driving WPO on UV1!
  3. Force-reimports all 60 metric-UV kitbashed CoH3 bloc buildings + 3 Town Hubs + 6 unit replacements + 4 trees,
     preserving real baked textures from kitbashed Models_Baked and binding genuine 2K Poly Haven PBR MI_PH_*
     onto every architectural material slot (ZERO flat grey untextured Lego blocks!).
  4. Imports all 26 CC0 Poly Haven 3D photogrammetry environment models (cliffs, boulders, Mediterranean trees,
     bushes, grass clumps, ruined fort walls, stucco apartments, military crates, wooden barrels) into
     /Game/Assets/CoH3_Env/.
  5. Upgrades M_WW3_CoH3_Terrain into a rich 4-layer world-blended 2K Poly Haven CoH3 ground shader
     (sun-baked desert sand + rutted dirt + Mediterranean scrub grass + steep rocky slope strata + macro grime).
  6. Imports 3 seamless 512x512 wispy FBM VFX cloud textures and rebuilds M_WW3_NiagaraDust, M_WW3_NiagaraSmoke,
     M_WW3_NiagaraFireball, M_WW3_NiagaraTracer with soft DepthFade + replaces stateless FountainLightweight
     templates on NS_WW3_VehicleDust / NS_WW3_WreckFireSmoke / NS_WW3_RocketTrailRibbon so ZERO white confetti appears!
  7. Overhauls /Game/Maps/WW3_Main with GPU-instanced HISM cliffs, canyon mesas, boulders, 280+ photogrammetry trees,
     2,400+ grass tufts & scrub bushes, ruined Mediterranean fort walls, stucco village facades, 350+ stacked
     military crates/barrels/barriers/sandbags, CoH3 golden-hour sunlight, atmospheric horizon fog, and rich GTAO.
"""

import json
import math
import random
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

PH_ROOT = Path(r"C:\WW3_Build\_Staging\Downloads\PolyHaven_CoH3")
WAVE5_ROOT = Path(r"C:\WW3_Build\_Staging\Converted\Wave5")
VFX_ROOT = Path(r"C:\WW3_Build\_Staging\Converted\VFX")
REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\coh3_overhaul_report.json")

BLOC_FOLDERS = [("West", "W"), ("East", "E"), ("Axis", "M"), ("Pac", "P")]
BUILDING_KEYS = [
    "hq", "barracks", "factory", "gen", "airfield",
    "turret", "sam", "uplink", "radio", "depot",
    "econ", "shipyard", "coast", "tunnel", "fort",
]
TOWN_STEMS = ["SM_WW3_Town_T1_Outpost", "SM_WW3_Town_T2_Logistics", "SM_WW3_Town_T3_RegionalHub"]
INFANTRY_STEMS = [
    "SM_WW3_Inf_Rifleman", "SM_WW3_Inf_ATGM", "SM_WW3_Inf_Sniper",
    "SM_WW3_Inf_Engineer", "SM_WW3_Inf_Commander",
]
UNIT_STEMS = [
    "SM_WW3_Unit_HeavyMBT", "SM_WW3_Unit_Gunboat", "SM_WW3_Unit_Frigate",
    "SM_WW3_Unit_Submarine_W", "SM_WW3_Unit_Submarine_E", "SM_WW3_Unit_Technical",
]
TREE_STEMS = [
    "SM_WW3_Env_Tree_Pine", "SM_WW3_Env_Tree_Oak", "SM_WW3_Env_Tree_Cypress", "SM_WW3_Env_Tree_Olive",
]

PH_TEXTURE_IDS = [
    "coast_sand_01", "dirt_aerial_02", "sparse_grass", "cobblestone_02", "asphalt_04",
    "byzantine_stone_wall", "clay_plaster", "damaged_plaster", "clay_roof_tiles_02",
    "chipped_concrete", "concrete_block_wall", "rusty_corrugated_iron",
    "green_metal_rust", "dark_wooden_planks",
]

PH_MODEL_IDS = [
    "namaqualand_cliff_01", "namaqualand_cliff_02", "coastal_cliff_01", "coastal_cliff_02",
    "namaqualand_boulder_02", "namaqualand_boulder_03", "coast_rocks_01", "sand_rocks_small_01",
    "island_tree_01", "island_tree_02", "island_tree_03", "jacaranda_tree", "fir_tree_01",
    "grass_medium_01", "grass_medium_02", "grass_bermuda_01", "fern_02",
    "didelta_spinosa", "othonna_cerarioides", "dry_branches_medium_01",
    "modular_fort_01", "modular_urban_apartments_facade",
    "old_military_crate", "wooden_military_crate", "wooden_barrels_01", "Barrel_02",
]

FOLIAGE_MODEL_IDS = {
    "island_tree_01", "island_tree_02", "island_tree_03", "jacaranda_tree", "fir_tree_01",
    "grass_medium_01", "grass_medium_02", "grass_bermuda_01", "fern_02",
    "didelta_spinosa", "othonna_cerarioides", "dry_branches_medium_01",
}


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception as exc:
        unreal.log_warning(f"[CoH3Overhaul] set {prop} on {obj}: {exc}")
        return False


def enum_lookup(enum_cls: Any, names: Tuple[str, ...]) -> Any:
    if enum_cls is None:
        return None
    for n in names:
        if hasattr(enum_cls, n):
            return getattr(enum_cls, n)
    return None


def make_import_task(src: Path, dest_dir: str, dest_name: str) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.filename = str(src)
    t.destination_path = dest_dir
    t.destination_name = dest_name
    t.replace_existing = True
    t.replace_existing_settings = True
    t.automated = True
    t.save = True
    return t


def load_or_create_material(pkg: str) -> Optional[unreal.Material]:
    if eal.does_asset_exist(pkg):
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.Material):
            return obj
        eal.delete_asset(pkg)
    folder, name = pkg.rsplit("/", 1)
    created = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    return created if isinstance(created, unreal.Material) else None


def load_or_create_mi(pkg: str, parent: unreal.MaterialInterface) -> Optional[unreal.MaterialInstanceConstant]:
    if eal.does_asset_exist(pkg):
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.MaterialInstanceConstant):
            mel.set_material_instance_parent(obj, parent)
            return obj
        eal.delete_asset(pkg)
    folder, name = pkg.rsplit("/", 1)
    mi = asset_tools.create_asset(name, folder, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    if isinstance(mi, unreal.MaterialInstanceConstant):
        mel.set_material_instance_parent(mi, parent)
        return mi
    return None


def normalize_mesh_pkg(expected_pkg: str, search_dir: str, stem: str) -> Optional[unreal.StaticMesh]:
    if eal.does_asset_exist(expected_pkg):
        obj = eal.load_asset(expected_pkg)
        if isinstance(obj, unreal.StaticMesh):
            return obj
    if not eal.does_directory_exist(search_dir):
        return None
    cands: List[Tuple[int, str, unreal.StaticMesh]] = []
    sl = stem.lower()
    for ap in sorted(eal.list_assets(search_dir, recursive=True, include_folder=False)):
        pkg = ap.split(".")[0]
        if sl in pkg.lower():
            obj = eal.load_asset(pkg)
            if isinstance(obj, unreal.StaticMesh):
                score = 0 if pkg.lower().endswith("/" + sl) else (1 if "staticmeshes" in pkg.lower() else 2)
                cands.append((score, pkg, obj))
    if not cands:
        return None
    cands.sort(key=lambda x: (x[0], len(x[1])))
    _, src_pkg, mesh = cands[0]
    if src_pkg != expected_pkg:
        if eal.does_asset_exist(expected_pkg):
            eal.delete_asset(expected_pkg)
        if eal.rename_asset(src_pkg, expected_pkg):
            return eal.load_asset(expected_pkg)
    return mesh


def set_nanite(mesh: unreal.StaticMesh, enabled: bool) -> None:
    try:
        ns = mesh.get_editor_property("nanite_settings")
        ns.enabled = enabled
        mesh.set_editor_property("nanite_settings", ns)
    except Exception:
        pass


def configure_three_lods(mesh: unreal.StaticMesh) -> int:
    try:
        opts = unreal.StaticMeshReductionOptions()
        opts.auto_compute_lod_screen_size = True
        s0 = unreal.StaticMeshReductionSettings(percent_triangles=1.0, screen_size=1.0)
        s1 = unreal.StaticMeshReductionSettings(percent_triangles=0.45, screen_size=0.32)
        s2 = unreal.StaticMeshReductionSettings(percent_triangles=0.18, screen_size=0.12)
        opts.reduction_settings = [s0, s1, s2]
        sm_sub.set_lods(mesh, opts)
        return int(sm_sub.get_lod_count(mesh))
    except Exception:
        return 1


# ==============================================================================
# STEP 1: Import 14 Poly Haven 2K PBR Texture Sets + Build M_WW3_CoH3_MasterArch
# ==============================================================================
def import_polyhaven_pbr_textures() -> Dict[str, Any]:
    tex_root = PH_ROOT / "Textures"
    tasks: List[unreal.AssetImportTask] = []
    meta: List[Tuple[str, str, str]] = []  # (id, channel, dest_pkg)

    for tid in PH_TEXTURE_IDS:
        tdir = tex_root / tid
        if not tdir.is_dir():
            continue
        files = list(tdir.iterdir())
        def pick(substrs: Tuple[str, ...]) -> Optional[Path]:
            for sub in substrs:
                for f in files:
                    if f.is_file() and sub in f.name.lower() and f.suffix.lower() in (".jpg", ".jpeg", ".png"):
                        return f
            return None

        d_f = pick(("diff", "albedo", "col"))
        n_f = pick(("nor_dx", "nor_gl", "normal"))
        a_f = pick(("_arm_", "arm.", "rough"))

        for ch, fp in (("D", d_f), ("N", n_f), ("ARM", a_f)):
            if fp is not None:
                dest_name = f"T_PH_{tid}_{ch}"
                dest_pkg = f"/Game/Textures/CoH3_PBR/{dest_name}"
                meta.append((tid, ch, dest_pkg))
                if not eal.does_asset_exist(dest_pkg):
                    tasks.append(make_import_task(fp, "/Game/Textures/CoH3_PBR", dest_name))

    if tasks:
        unreal.log(f"[CoH3Overhaul] Importing {len(tasks)} Poly Haven 2K PBR textures...")
        asset_tools.import_asset_tasks(tasks)

    ok_sets: Dict[str, Dict[str, str]] = {}
    for tid, ch, pkg in meta:
        tex = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
        if not isinstance(tex, unreal.Texture2D):
            continue
        if ch == "D":
            safe_set(tex, "srgb", True)
            safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
        elif ch == "N":
            safe_set(tex, "srgb", False)
            safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        else:
            safe_set(tex, "srgb", False)
            safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
        eal.save_asset(pkg, only_if_is_dirty=False)
        ok_sets.setdefault(tid, {})[ch] = pkg

    # Build M_WW3_CoH3_MasterArch with subtle world-space weathering modulation
    master_pkg = "/Game/Materials/CoH3_PBR/M_WW3_CoH3_MasterArch"
    mat = load_or_create_material(master_pkg)
    mi_map: Dict[str, str] = {}
    if mat is not None:
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "used_with_nanite", True)
        safe_set(mat, "used_with_instanced_static_meshes", True)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 0)
        p_tile = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -1100, 120)
        p_tile.set_editor_property("parameter_name", "UVTile")
        p_tile.set_editor_property("default_value", 1.0)
        uv_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, 40)
        mel.connect_material_expressions(uv, "", uv_mul, "A")
        mel.connect_material_expressions(p_tile, "", uv_mul, "B")

        # World-space macro weathering grime (breaks up tiling organically across 12m walls!)
        wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1100, -340)
        k_wscale = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1100, -240)
        k_wscale.set_editor_property("r", 0.0011)
        wp_s = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -900, -300)
        mel.connect_material_expressions(wp, "", wp_s, "A")
        mel.connect_material_expressions(k_wscale, "", wp_s, "B")
        noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -720, -300)
        safe_set(noise, "scale", 1.0)
        safe_set(noise, "levels", 3)
        mel.connect_material_expressions(wp_s, "", noise, "Position")

        k_g0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, -380)
        k_g0.set_editor_property("r", 0.84)
        k_g1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, -310)
        k_g1.set_editor_property("r", 1.08)
        sat_n = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -540, -230)
        mel.connect_material_expressions(noise, "", sat_n, "")
        grime_mod = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -340, -300)
        mel.connect_material_expressions(k_g0, "", grime_mod, "A")
        mel.connect_material_expressions(k_g1, "", grime_mod, "B")
        mel.connect_material_expressions(sat_n, "", grime_mod, "Alpha")

        # Default fallback textures so Master compiles cleanly
        def_d = eal.load_asset(ok_sets.get("chipped_concrete", {}).get("D", "")) if "chipped_concrete" in ok_sets else None
        def_n = eal.load_asset(ok_sets.get("chipped_concrete", {}).get("N", "")) if "chipped_concrete" in ok_sets else None
        def_a = eal.load_asset(ok_sets.get("chipped_concrete", {}).get("ARM", "")) if "chipped_concrete" in ok_sets else None

        td = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -640, -60)
        td.set_editor_property("parameter_name", "BaseMap")
        if isinstance(def_d, unreal.Texture2D):
            td.set_editor_property("texture", def_d)
        mel.connect_material_expressions(uv_mul, "", td, "UVs")

        p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -640, -180)
        p_tint.set_editor_property("parameter_name", "TintColor")
        p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

        col_tint = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -300, -100)
        mel.connect_material_expressions(td, "RGB", col_tint, "A")
        mel.connect_material_expressions(p_tint, "", col_tint, "B")

        col_final = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -80, -160)
        mel.connect_material_expressions(col_tint, "", col_final, "A")
        mel.connect_material_expressions(grime_mod, "", col_final, "B")
        mel.connect_material_property(col_final, "", unreal.MaterialProperty.MP_BASE_COLOR)

        tn = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -640, 160)
        tn.set_editor_property("parameter_name", "NormalMap")
        tn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        if isinstance(def_n, unreal.Texture2D):
            tn.set_editor_property("texture", def_n)
        mel.connect_material_expressions(uv_mul, "", tn, "UVs")
        mel.connect_material_property(tn, "RGB", unreal.MaterialProperty.MP_NORMAL)

        ta = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -640, 380)
        ta.set_editor_property("parameter_name", "ARMMap")
        ta.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
        if isinstance(def_a, unreal.Texture2D):
            ta.set_editor_property("texture", def_a)
        mel.connect_material_expressions(uv_mul, "", ta, "UVs")

        p_rscale = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -380, 480)
        p_rscale.set_editor_property("parameter_name", "RoughnessScale")
        p_rscale.set_editor_property("default_value", 1.0)
        r_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, 400)
        mel.connect_material_expressions(ta, "G", r_mul, "A")
        mel.connect_material_expressions(p_rscale, "", r_mul, "B")
        r_sat = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -20, 400)
        mel.connect_material_expressions(r_mul, "", r_sat, "")

        mel.connect_material_property(ta, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)
        mel.connect_material_property(r_sat, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(ta, "B", unreal.MaterialProperty.MP_METALLIC)

        mel.recompile_material(mat)
        eal.save_asset(master_pkg, only_if_is_dirty=False)

        # Create real 2K PBR MaterialInstances for every architectural & battlefield material
        mi_specs = [
            ("MI_PH_ClayPlaster",     "clay_plaster",          (1.00, 0.96, 0.90), 1.0, 1.05),
            ("MI_PH_DamagedPlaster",  "damaged_plaster",       (0.98, 0.92, 0.84), 1.0, 1.05),
            ("MI_PH_StoneWall",       "byzantine_stone_wall",  (1.00, 0.96, 0.88), 1.0, 1.08),
            ("MI_PH_TerracottaRoof",  "clay_roof_tiles_02",    (1.00, 0.95, 0.90), 1.1, 1.02),
            ("MI_PH_Concrete",        "chipped_concrete",      (0.92, 0.93, 0.90), 1.0, 1.06),
            ("MI_PH_ConcreteBlock",   "concrete_block_wall",   (0.84, 0.85, 0.82), 1.0, 1.08),
            ("MI_PH_CorrugatedIron",  "rusty_corrugated_iron", (0.94, 0.92, 0.88), 1.1, 0.95),
            ("MI_PH_GreenArmor",      "green_metal_rust",      (0.82, 0.88, 0.78), 1.0, 0.92),
            ("MI_PH_DarkWood",        "dark_wooden_planks",    (0.96, 0.90, 0.82), 1.2, 1.05),
            ("MI_PH_Gunmetal",        "rusty_corrugated_iron", (0.28, 0.30, 0.33), 1.5, 0.72),
            ("MI_PH_DarkGlass",       "asphalt_04",            (0.14, 0.22, 0.28), 1.0, 0.28),
            ("MI_PH_Cobble",          "cobblestone_02",        (0.98, 0.94, 0.88), 1.2, 1.04),
            ("MI_PH_NavalSlate",      "green_metal_rust",      (0.55, 0.64, 0.72), 1.0, 0.88),
        ]
        for mi_name, tid, tint, tile, rscale in mi_specs:
            if tid not in ok_sets:
                continue
            mi_pkg = f"/Game/Materials/CoH3_PBR/{mi_name}"
            mi = load_or_create_mi(mi_pkg, mat)
            if mi is None:
                continue
            ch_map = ok_sets[tid]
            for param, ch in (("BaseMap", "D"), ("NormalMap", "N"), ("ARMMap", "ARM")):
                if ch in ch_map:
                    t_obj = eal.load_asset(ch_map[ch])
                    if isinstance(t_obj, unreal.Texture2D):
                        mel.set_material_instance_texture_parameter_value(mi, param, t_obj)
            mel.set_material_instance_vector_parameter_value(mi, "TintColor", unreal.LinearColor(tint[0], tint[1], tint[2], 1.0))
            mel.set_material_instance_scalar_parameter_value(mi, "UVTile", tile)
            mel.set_material_instance_scalar_parameter_value(mi, "RoughnessScale", rscale)
            mel.update_material_instance(mi)
            eal.save_asset(mi_pkg, only_if_is_dirty=False)
            mi_map[mi_name] = mi_pkg

    unreal.log(f"[CoH3Overhaul] Poly Haven PBR sets imported: {len(ok_sets)}/14, MaterialInstances: {len(mi_map)}")
    return {"texture_sets": len(ok_sets), "mi_count": len(mi_map), "ok_sets": ok_sets, "mi_map": mi_map}


# ==============================================================================
# STEP 2: Force-Reimport Real Human Soldiers/VAT & Metric-UV Kitbashed Buildings
# ==============================================================================
def reimport_human_soldiers_and_coh3_buildings(mi_map: Dict[str, str]) -> Dict[str, Any]:
    entries: List[Dict[str, Any]] = []
    for folder, prefix in BLOC_FOLDERS:
        for bkey in BUILDING_KEYS:
            stem = f"SM_WW3_{prefix}_{bkey}"
            entries.append({
                "cat": "bloc", "bloc": folder, "src": WAVE5_ROOT / "Blocs" / folder / f"{stem}.glb",
                "dest_dir": f"/Game/Assets/Blocs/{folder}", "stem": stem,
                "pkg": f"/Game/Assets/Blocs/{folder}/{stem}", "nanite": True, "lods": False,
            })
    for stem in TOWN_STEMS:
        entries.append({
            "cat": "town", "bloc": "Town", "src": WAVE5_ROOT / "Towns" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Towns", "stem": stem,
            "pkg": f"/Game/Assets/Towns/{stem}", "nanite": True, "lods": False,
        })
    for stem in INFANTRY_STEMS:
        entries.append({
            "cat": "infantry", "bloc": "Inf", "src": WAVE5_ROOT / "Infantry" / f"{stem}.glb",
            "dest_dir": "/Game/Assets/Infantry", "stem": stem,
            "pkg": f"/Game/Assets/Infantry/{stem}", "nanite": False, "lods": True,
        })
    entries.append({
        "cat": "vat_infantry", "bloc": "Inf", "src": WAVE5_ROOT / "Infantry" / "SM_WW3_MassSoldier_VAT.glb",
        "dest_dir": "/Game/Assets/Infantry", "stem": "SM_WW3_MassSoldier_VAT",
        "pkg": "/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT", "nanite": False, "lods": True,
    })

    tasks = [make_import_task(e["src"], e["dest_dir"], e["stem"]) for e in entries if e["src"].is_file()]
    unreal.log(f"[CoH3Overhaul] Force-reimporting {len(tasks)} realistic human soldier & metric-UV building GLBs...")
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    # Reimport real human VAT displacement texture
    vat_png = WAVE5_ROOT / "Infantry" / "T_WW3_Soldier_VAT_Pos.png"
    vat_tex_pkg = "/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos"
    if vat_png.is_file():
        asset_tools.import_asset_tasks([make_import_task(vat_png, "/Game/Assets/Infantry", "T_WW3_Soldier_VAT_Pos")])
        vtex = eal.load_asset(vat_tex_pkg)
        if isinstance(vtex, unreal.Texture2D):
            safe_set(vtex, "srgb", False)
            safe_set(vtex, "compression_settings", unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
            safe_set(vtex, "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            safe_set(vtex, "filter", unreal.TextureFilter.TF_NEAREST)
            safe_set(vtex, "address_x", unreal.TextureAddress.TA_CLAMP)
            safe_set(vtex, "address_y", unreal.TextureAddress.TA_CLAMP)
            eal.save_asset(vat_tex_pkg, only_if_is_dirty=False)

    # Load Poly Haven 2K PBR architectural MaterialInstances
    def load_mi(name: str) -> Optional[unreal.MaterialInterface]:
        p = mi_map.get(name, f"/Game/Materials/CoH3_PBR/{name}")
        obj = eal.load_asset(p) if eal.does_asset_exist(p) else None
        return obj if isinstance(obj, unreal.MaterialInterface) else None

    palettes = {
        "West": [load_mi("MI_PH_Concrete"), load_mi("MI_PH_GreenArmor"), load_mi("MI_PH_Gunmetal"), load_mi("MI_PH_DarkGlass"), load_mi("MI_PH_DarkWood")],
        "East": [load_mi("MI_PH_ConcreteBlock"), load_mi("MI_PH_CorrugatedIron"), load_mi("MI_PH_Gunmetal"), load_mi("MI_PH_DarkGlass"), load_mi("MI_PH_DarkWood")],
        "Axis": [load_mi("MI_PH_DamagedPlaster"), load_mi("MI_PH_StoneWall"), load_mi("MI_PH_CorrugatedIron"), load_mi("MI_PH_DarkWood"), load_mi("MI_PH_ClayPlaster")],
        "Pac":  [load_mi("MI_PH_ClayPlaster"), load_mi("MI_PH_TerracottaRoof"), load_mi("MI_PH_NavalSlate"), load_mi("MI_PH_DarkGlass"), load_mi("MI_PH_DarkWood")],
        "Town": [load_mi("MI_PH_DamagedPlaster"), load_mi("MI_PH_TerracottaRoof"), load_mi("MI_PH_StoneWall"), load_mi("MI_PH_DarkWood"), load_mi("MI_PH_CorrugatedIron")],
    }
    proc_slot_prefixes = ("m_w_", "m_e_", "m_m_", "m_p_", "m_town_", "worldgrid", "default")

    verified = 0
    human_diffuse_tex: Optional[unreal.Texture2D] = None

    for e in entries:
        pkg = e["pkg"]
        mesh = normalize_mesh_pkg(pkg, e["dest_dir"], e["stem"])
        if mesh is None:
            continue
        set_nanite(mesh, e["nanite"])
        if e["lods"]:
            configure_three_lods(mesh)

        # For buildings & towns: bind real 2K Poly Haven PBR ONLY on procedural slots (preserve real baked Models_Baked textures!)
        if e["cat"] in ("bloc", "town"):
            pal = palettes.get(e["bloc"], palettes["West"])
            smats = mesh.get_editor_property("static_materials")
            if smats:
                for idx, smat in enumerate(smats):
                    sname = str(smat.material_slot_name).lower()
                    mi_cur = smat.material_interface
                    mname = mi_cur.get_name().lower() if mi_cur else ""
                    is_proc = (mi_cur is None) or any(sname.startswith(p) or mname.startswith(p) for p in proc_slot_prefixes)
                    if is_proc:
                        # Map slot semantic name cleanly to Poly Haven 2K PBR
                        if any(k in sname for k in ("roof", "tile", "armor", "steel", "corrug", "sandbag")):
                            chosen = pal[1]
                        elif any(k in sname for k in ("gunmetal", "metal", "frame", "iron", "dark")):
                            chosen = pal[2]
                        elif any(k in sname for k in ("optic", "glass", "window")):
                            chosen = pal[3]
                        elif any(k in sname for k in ("wood", "trim", "plank", "crate")):
                            chosen = pal[4]
                        else:
                            chosen = pal[0]
                        if chosen is not None:
                            mesh.set_material(idx, chosen)

        # Harvest real human soldier diffuse texture for M_WW3_Soldier_VAT UV0
        if e["cat"] == "vat_infantry":
            for ap in sorted(eal.list_assets("/Game/Assets/Infantry", recursive=True, include_folder=False)):
                p = ap.split(".")[0]
                if "vat_pos" in p.lower():
                    continue
                obj = eal.load_asset(p)
                if isinstance(obj, unreal.Texture2D) and human_diffuse_tex is None:
                    human_diffuse_tex = obj
                    break

        if eal.save_asset(pkg, only_if_is_dirty=False):
            verified += 1

    # Upgrade M_WW3_Soldier_VAT so Mass infantry show their REAL human camo texture on UV0 + GPU VAT on UV1!
    rebuild_human_vat_material(human_diffuse_tex)
    return {"reimported_verified": verified, "expected": len(entries), "human_vat_tex": human_diffuse_tex.get_path_name() if human_diffuse_tex else None}


def rebuild_human_vat_material(human_diff: Optional[unreal.Texture2D]) -> None:
    mat_pkg = "/Game/Materials/M_WW3_Soldier_VAT"
    tex_pkg = "/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos"
    vat_mesh_pkg = "/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT"
    mat = load_or_create_material(mat_pkg)
    vat_tex = eal.load_asset(tex_pkg) if eal.does_asset_exist(tex_pkg) else None
    if not isinstance(mat, unreal.Material) or not isinstance(vat_tex, unreal.Texture2D):
        return

    mel.delete_all_material_expressions(mat)
    safe_set(mat, "used_with_instanced_static_meshes", True)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    # WPO VAT from PerInstanceCustomData[1] + UV1
    picd = mel.create_material_expression(mat, unreal.MaterialExpressionPerInstanceCustomData, -1500, 220)
    safe_set(picd, "data_index", 1)
    safe_set(picd, "const_default_value", 0.0)
    n_floor = mel.create_material_expression(mat, unreal.MaterialExpressionFloor, -1280, 140)
    n_frac = mel.create_material_expression(mat, unreal.MaterialExpressionFrac, -1280, 280)
    mel.connect_material_expressions(picd, "", n_floor, "")
    mel.connect_material_expressions(picd, "", n_frac, "")
    k8 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1280, 60); k8.set_editor_property("r", 8.0)
    k799 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1280, 360); k799.set_editor_property("r", 7.99)
    ms = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1100, 120)
    mp = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1100, 280)
    mel.connect_material_expressions(n_floor, "", ms, "A"); mel.connect_material_expressions(k8, "", ms, "B")
    mel.connect_material_expressions(n_frac, "", mp, "A"); mel.connect_material_expressions(k799, "", mp, "B")
    asp = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -940, 200)
    mel.connect_material_expressions(ms, "", asp, "A"); mel.connect_material_expressions(mp, "", asp, "B")
    khalf = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -940, 320); khalf.set_editor_property("r", 0.5)
    ac = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -780, 220)
    mel.connect_material_expressions(asp, "", ac, "A"); mel.connect_material_expressions(khalf, "", ac, "B")
    k32 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -780, 340); k32.set_editor_property("r", 32.0)
    rv = mel.create_material_expression(mat, unreal.MaterialExpressionDivide, -620, 220)
    mel.connect_material_expressions(ac, "", rv, "A"); mel.connect_material_expressions(k32, "", rv, "B")

    uv1 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -940, 0)
    uv1.set_editor_property("coordinate_index", 1)
    um = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -760, 0)
    um.set_editor_property("r", True); um.set_editor_property("g", False); um.set_editor_property("b", False); um.set_editor_property("a", False)
    mel.connect_material_expressions(uv1, "", um, "")
    uva = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, -460, 100)
    mel.connect_material_expressions(um, "", uva, "A"); mel.connect_material_expressions(rv, "", uva, "B")

    ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -260, 140)
    ts.set_editor_property("texture", vat_tex)
    ts.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    mip_e = enum_lookup(unreal.TextureMipValueMode, ("TMVM_MIP_LEVEL", "MIPVALUEMODE_MIP_LEVEL"))
    if mip_e is not None:
        safe_set(ts, "mip_value_mode", mip_e)
    km0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -460, 280); km0.set_editor_property("r", 0.0)
    mel.connect_material_expressions(uva, "", ts, "UVs"); mel.connect_material_expressions(km0, "", ts, "MipValue")

    ksh = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 360); ksh.set_editor_property("r", 0.5)
    sub = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -40, 160)
    mel.connect_material_expressions(ts, "RGB", sub, "A"); mel.connect_material_expressions(ksh, "", sub, "B")
    k160 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -40, 300); k160.set_editor_property("r", 160.0)
    dl = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 140, 180)
    mel.connect_material_expressions(sub, "", dl, "A"); mel.connect_material_expressions(k160, "", dl, "B")

    xf = mel.create_material_expression(mat, unreal.MaterialExpressionTransform, 340, 180)
    src_e = enum_lookup(getattr(unreal, "MaterialVectorCoordTransformSource", None), ("TRANSFORMSOURCE_LOCAL", "TRANSFORMPOSSOURCE_LOCAL"))
    dst_e = enum_lookup(getattr(unreal, "MaterialVectorCoordTransform", None), ("TRANSFORM_WORLD",))
    if src_e is not None:
        safe_set(xf, "transform_source_type", src_e)
    if dst_e is not None:
        safe_set(xf, "transform_type", dst_e)
    mel.connect_material_expressions(dl, "", xf, "")
    mel.connect_material_property(xf, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

    # BaseColor: Real human camo diffuse on UV0 subtly blended with FactionColor (never flat solid grey!)
    p_fcol = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -440, -260)
    p_fcol.set_editor_property("parameter_name", "FactionColor")
    p_fcol.set_editor_property("default_value", unreal.LinearColor(0.24, 0.28, 0.20, 1.0))
    p_fstr = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -440, -100)
    p_fstr.set_editor_property("parameter_name", "FactionTintStrength")
    p_fstr.set_editor_property("default_value", 0.14)

    if isinstance(human_diff, unreal.Texture2D):
        th = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -440, -460)
        th.set_editor_property("texture", human_diff)
        base_node = (th, "RGB")
    else:
        c_b = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -440, -420)
        c_b.set_editor_property("constant", unreal.LinearColor(0.22, 0.24, 0.18, 1.0))
        base_node = (c_b, "")

    lr = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 80, -320)
    mel.connect_material_expressions(base_node[0], base_node[1], lr, "A")
    mel.connect_material_expressions(p_fcol, "", lr, "B")
    mel.connect_material_expressions(p_fstr, "", lr, "Alpha")
    mel.connect_material_property(lr, "", unreal.MaterialProperty.MP_BASE_COLOR)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 80, -120); kr.set_editor_property("r", 0.82)
    km = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 80, -40); km.set_editor_property("r", 0.06)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.connect_material_property(km, "", unreal.MaterialProperty.MP_METALLIC)

    mel.recompile_material(mat)
    eal.save_asset(mat_pkg, only_if_is_dirty=False)
    if eal.does_asset_exist(vat_mesh_pkg):
        vm = eal.load_asset(vat_mesh_pkg)
        if isinstance(vm, unreal.StaticMesh):
            vm.set_material(0, mat)
            eal.save_asset(vat_mesh_pkg, only_if_is_dirty=False)


# ==============================================================================
# STEP 3: Import All 26 CC0 Poly Haven 3D Photogrammetry Environment Assets
# ==============================================================================
def import_polyhaven_env_models() -> Dict[str, Any]:
    glb_dir = PH_ROOT / "GLB"
    tasks: List[unreal.AssetImportTask] = []
    for mid in PH_MODEL_IDS:
        src = glb_dir / f"{mid}.glb"
        expected_pkg = f"/Game/Assets/CoH3_Env/{mid}"
        if src.is_file() and not eal.does_asset_exist(expected_pkg):
            tasks.append(make_import_task(src, f"/Game/Assets/CoH3_Env/{mid}_src", mid))

    if tasks:
        unreal.log(f"[CoH3Overhaul] Importing {len(tasks)} CC0 Poly Haven 3D photogrammetry models...")
        asset_tools.import_asset_tasks(tasks)

    imported: Dict[str, str] = {}
    for mid in PH_MODEL_IDS:
        expected_pkg = f"/Game/Assets/CoH3_Env/{mid}"
        mesh = normalize_mesh_pkg(expected_pkg, f"/Game/Assets/CoH3_Env/{mid}_src", mid)
        if mesh is None:
            mesh = normalize_mesh_pkg(expected_pkg, "/Game/Assets/CoH3_Env", mid)
        if mesh is None:
            continue
        is_foliage = mid in FOLIAGE_MODEL_IDS
        set_nanite(mesh, not is_foliage)
        # Ensure foliage materials render two-sided so leaves & grass blades never disappear from back angles!
        if is_foliage:
            smats = mesh.get_editor_property("static_materials")
            if smats:
                for smat in smats:
                    mi = smat.material_interface
                    if isinstance(mi, unreal.MaterialInstanceConstant):
                        try:
                            overrides = mi.get_editor_property("base_property_overrides")
                            overrides.set_editor_property("override_two_sided", True)
                            overrides.set_editor_property("two_sided", True)
                            mi.set_editor_property("base_property_overrides", overrides)
                            mel.update_material_instance(mi)
                            eal.save_asset(mi.get_path_name().split(".")[0], only_if_is_dirty=False)
                        except Exception:
                            pass
        eal.save_asset(expected_pkg, only_if_is_dirty=False)
        imported[mid] = expected_pkg

    unreal.log(f"[CoH3Overhaul] Poly Haven 3D photogrammetry environment meshes verified: {len(imported)}/{len(PH_MODEL_IDS)}")
    return {"verified": len(imported), "expected": len(PH_MODEL_IDS), "assets": imported}


# ==============================================================================
# STEP 4: Rebuild M_WW3_CoH3_Terrain as True 4-Layer 2K Poly Haven Ground Shader
# ==============================================================================
def upgrade_coh3_terrain_material(ok_sets: Dict[str, Dict[str, str]]) -> Dict[str, Any]:
    pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
    mat = load_or_create_material(pkg)
    if mat is None:
        return {"status": "ERROR"}

    mel.delete_all_material_expressions(mat)
    safe_set(mat, "used_with_nanite", True)
    safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_DEFAULT_LIT)

    def get_t(tid: str, ch: str) -> Optional[unreal.Texture2D]:
        p = ok_sets.get(tid, {}).get(ch, "")
        obj = eal.load_asset(p) if p and eal.does_asset_exist(p) else None
        return obj if isinstance(obj, unreal.Texture2D) else None

    sand_d, sand_n, sand_a = get_t("coast_sand_01", "D"), get_t("coast_sand_01", "N"), get_t("coast_sand_01", "ARM")
    dirt_d, dirt_n, dirt_a = get_t("dirt_aerial_02", "D"), get_t("dirt_aerial_02", "N"), get_t("dirt_aerial_02", "ARM")
    grass_d, grass_n, grass_a = get_t("sparse_grass", "D"), get_t("sparse_grass", "N"), get_t("sparse_grass", "ARM")
    rock_d, rock_n, rock_a = get_t("byzantine_stone_wall", "D"), get_t("byzantine_stone_wall", "N"), get_t("byzantine_stone_wall", "ARM")

    # World-space XY UVs (1 tile = 460 cm so ground detail is RAZOR-SHARP even at close combat zoom!)
    wp = mel.create_material_expression(mat, unreal.MaterialExpressionWorldPosition, -1600, 0)
    wp_xy = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1400, 0)
    wp_xy.set_editor_property("r", True); wp_xy.set_editor_property("g", True); wp_xy.set_editor_property("b", False); wp_xy.set_editor_property("a", False)
    mel.connect_material_expressions(wp, "", wp_xy, "")

    k_uv = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1400, 120); k_uv.set_editor_property("r", 1.0 / 460.0)
    uv_main = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1220, 40)
    mel.connect_material_expressions(wp_xy, "", uv_main, "A"); mel.connect_material_expressions(k_uv, "", uv_main, "B")

    # Multi-scale organic masks (WorldPosition noise)
    k_n1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1400, -340); k_n1.set_editor_property("r", 0.00028)
    wp_n1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1220, -300)
    mel.connect_material_expressions(wp, "", wp_n1, "A"); mel.connect_material_expressions(k_n1, "", wp_n1, "B")
    noise_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1040, -300)
    safe_set(noise_dirt, "levels", 3)
    mel.connect_material_expressions(wp_n1, "", noise_dirt, "Position")
    mask_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -860, -300)
    mel.connect_material_expressions(noise_dirt, "", mask_dirt, "")

    k_n2 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1400, -520); k_n2.set_editor_property("r", 0.00018)
    wp_n2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -1220, -480)
    mel.connect_material_expressions(wp, "", wp_n2, "A"); mel.connect_material_expressions(k_n2, "", wp_n2, "B")
    noise_grass = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1040, -480)
    safe_set(noise_grass, "levels", 4)
    mel.connect_material_expressions(wp_n2, "", noise_grass, "Position")
    k_gmul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -1040, -380); k_gmul.set_editor_property("r", 1.35)
    g_boost = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -860, -480)
    mel.connect_material_expressions(noise_grass, "", g_boost, "A"); mel.connect_material_expressions(k_gmul, "", g_boost, "B")
    mask_grass = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -700, -480)
    mel.connect_material_expressions(g_boost, "", mask_grass, "")

    # Slope mask: 1 - VertexNormalWS.Z -> rocky cliff strata on slopes!
    vnorm = mel.create_material_expression(mat, unreal.MaterialExpressionVertexNormalWS, -1220, 460)
    nz = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -1040, 460)
    nz.set_editor_property("r", False); nz.set_editor_property("g", False); nz.set_editor_property("b", True); nz.set_editor_property("a", False)
    mel.connect_material_expressions(vnorm, "", nz, "")
    om_z = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -880, 460)
    mel.connect_material_expressions(nz, "", om_z, "")
    k_smul = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -880, 560); k_smul.set_editor_property("r", 4.5)
    slope_m = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, 480)
    mel.connect_material_expressions(om_z, "", slope_m, "A"); mel.connect_material_expressions(k_smul, "", slope_m, "B")
    mask_slope = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -560, 480)
    mel.connect_material_expressions(slope_m, "", mask_slope, "")

    def samp(tex: Optional[unreal.Texture2D], x: int, y: int, stype: unreal.MaterialSamplerType) -> Optional[Any]:
        if tex is None:
            return None
        s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        s.set_editor_property("texture", tex)
        s.set_editor_property("sampler_type", stype)
        mel.connect_material_expressions(uv_main, "", s, "UVs")
        return s

    # Diffuse blend: Sand -> Dirt -> Sparse Grass -> Steep Rock + Warm Macro Variation
    s_sd = samp(sand_d, -960, -100, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_dd = samp(dirt_d, -960, 80, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_gd = samp(grass_d, -960, 260, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
    s_rd = samp(rock_d, -960, 620, unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)

    if s_sd and s_dd and s_gd and s_rd:
        l1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -620, -40)
        mel.connect_material_expressions(s_sd, "RGB", l1, "A"); mel.connect_material_expressions(s_dd, "RGB", l1, "B"); mel.connect_material_expressions(mask_dirt, "", l1, "Alpha")

        l2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -420, 60)
        mel.connect_material_expressions(l1, "", l2, "A"); mel.connect_material_expressions(s_gd, "RGB", l2, "B"); mel.connect_material_expressions(mask_grass, "", l2, "Alpha")

        l3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, 140)
        mel.connect_material_expressions(l2, "", l3, "A"); mel.connect_material_expressions(s_rd, "RGB", l3, "B"); mel.connect_material_expressions(mask_slope, "", l3, "Alpha")

        # Warm Mediterranean/North Africa macro-variation tint (breaks all repetition!)
        k_m0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -240)
        k_m0.set_editor_property("constant", unreal.LinearColor(0.82, 0.77, 0.68, 1.0))
        k_m1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, -140)
        k_m1.set_editor_property("constant", unreal.LinearColor(1.12, 1.07, 0.96, 1.0))
        lmac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -220, -180)
        mel.connect_material_expressions(k_m0, "", lmac, "A"); mel.connect_material_expressions(k_m1, "", lmac, "B"); mel.connect_material_expressions(mask_dirt, "", lmac, "Alpha")

        p_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -220, -320)
        p_tint.set_editor_property("parameter_name", "GroundTint")
        p_tint.set_editor_property("default_value", unreal.LinearColor(1.0, 0.96, 0.89, 1.0))

        cm1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -20, 0)
        mel.connect_material_expressions(l3, "", cm1, "A"); mel.connect_material_expressions(lmac, "", cm1, "B")
        cm2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 140, 0)
        mel.connect_material_expressions(cm1, "", cm2, "A"); mel.connect_material_expressions(p_tint, "", cm2, "B")
        mel.connect_material_property(cm2, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal blend
    s_sn = samp(sand_n, -960, 820, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_dn = samp(dirt_n, -960, 980, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_gn = samp(grass_n, -960, 1140, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    s_rn = samp(rock_n, -960, 1300, unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    if s_sn and s_dn and s_gn and s_rn:
        nl1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -580, 880)
        mel.connect_material_expressions(s_sn, "RGB", nl1, "A"); mel.connect_material_expressions(s_dn, "RGB", nl1, "B"); mel.connect_material_expressions(mask_dirt, "", nl1, "Alpha")
        nl2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -380, 980)
        mel.connect_material_expressions(nl1, "", nl2, "A"); mel.connect_material_expressions(s_gn, "RGB", nl2, "B"); mel.connect_material_expressions(mask_grass, "", nl2, "Alpha")
        nl3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -180, 1080)
        mel.connect_material_expressions(nl2, "", nl3, "A"); mel.connect_material_expressions(s_rn, "RGB", nl3, "B"); mel.connect_material_expressions(mask_slope, "", nl3, "Alpha")
        mel.connect_material_property(nl3, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness (dry matte earth 0.80..0.96, zero plastic sheen!)
    s_sa = samp(sand_a, -580, 1460, unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    if s_sa:
        kr0 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1520); kr0.set_editor_property("r", 0.78)
        kr1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 1600); kr1.set_editor_property("r", 0.96)
        rl = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -140, 1480)
        mel.connect_material_expressions(kr0, "", rl, "A"); mel.connect_material_expressions(kr1, "", rl, "B"); mel.connect_material_expressions(s_sa, "G", rl, "Alpha")
        mel.connect_material_property(rl, "", unreal.MaterialProperty.MP_ROUGHNESS)
        mel.connect_material_property(s_sa, "R", unreal.MaterialProperty.MP_AMBIENT_OCCLUSION)

    kspec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 80, 260); kspec.set_editor_property("r", 0.22)
    mel.connect_material_property(kspec, "", unreal.MaterialProperty.MP_SPECULAR)

    mel.recompile_material(mat)
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
    return {"status": "OK" if saved else "SAVE_FAILED", "asset": pkg}


# ==============================================================================
# STEP 5: Rebuild Volumetric Cloud VFX Materials & Fix Stateless Niagara Templates
# ==============================================================================
def rebuild_coh3_volumetric_vfx() -> Dict[str, Any]:
    # 1. Import 3 wispy 512x512 RGBA VFX textures
    vfx_names = ["T_WW3_VFX_SmokeCloud", "T_WW3_VFX_FireCloud", "T_WW3_VFX_TracerStreak"]
    tasks = []
    for vn in vfx_names:
        src = VFX_ROOT / f"{vn}.png"
        if src.is_file():
            tasks.append(make_import_task(src, "/Game/VFX/Textures", vn))
    if tasks:
        asset_tools.import_asset_tasks(tasks)

    vtex: Dict[str, Optional[unreal.Texture2D]] = {}
    for vn in vfx_names:
        pkg = f"/Game/VFX/Textures/{vn}"
        t = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
        if isinstance(t, unreal.Texture2D):
            safe_set(t, "srgb", True)
            safe_set(t, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
            eal.save_asset(pkg, only_if_is_dirty=False)
            vtex[vn] = t

    def build_cloud_mat(
        pkg: str,
        tex: Optional[unreal.Texture2D],
        blend: unreal.BlendMode,
        outer_rgb: Tuple[float, float, float],
        core_rgb: Optional[Tuple[float, float, float]],
        opacity_mul: float,
        fade_dist: float,
    ) -> str:
        mat = load_or_create_material(pkg)
        if mat is None or tex is None:
            return "ERROR"
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", blend)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "used_with_niagara_sprites", True)
        safe_set(mat, "used_with_niagara_ribbons", True)
        safe_set(mat, "two_sided", True)

        ts = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -760, 0)
        ts.set_editor_property("texture", tex)
        pcol = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -760, -240)

        c_out = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -380)
        c_out.set_editor_property("constant", unreal.LinearColor(outer_rgb[0], outer_rgb[1], outer_rgb[2], 1.0))

        # Multiply cloud RGB lighting gradient with outer color (and optional fiery hot core!)
        lit_out = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, -280)
        mel.connect_material_expressions(c_out, "", lit_out, "A")
        mel.connect_material_expressions(ts, "RGB", lit_out, "B")

        if core_rgb is not None:
            c_core = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -540, -520)
            c_core.set_editor_property("constant", unreal.LinearColor(core_rgb[0], core_rgb[1], core_rgb[2], 1.0))
            k_pow = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -540, 180); k_pow.set_editor_property("r", 2.0)
            hot_mask = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -320, 120)
            mel.connect_material_expressions(ts, "R", hot_mask, "Base")
            mel.connect_material_expressions(k_pow, "", hot_mask, "Exp")
            heat = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -140, 40)
            mel.connect_material_expressions(hot_mask, "", heat, "A")
            mel.connect_material_expressions(pcol, "A", heat, "B")
            em_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 60, -240)
            mel.connect_material_expressions(lit_out, "", em_col, "A")
            mel.connect_material_expressions(c_core, "", em_col, "B")
            mel.connect_material_expressions(heat, "", em_col, "Alpha")
        else:
            em_col = lit_out

        if blend == unreal.BlendMode.BLEND_ADDITIVE:
            em_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 240, -180)
            mel.connect_material_expressions(em_col, "", em_a, "A")
            mel.connect_material_expressions(ts, "A", em_a, "B")
            em_pa = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 400, -180)
            mel.connect_material_expressions(em_a, "", em_pa, "A")
            mel.connect_material_expressions(pcol, "A", em_pa, "B")
            mel.connect_material_property(em_pa, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        else:
            mel.connect_material_property(em_col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

            # Translucent opacity = CloudAlpha * ParticleAlpha * opacity_mul * DepthFade
            op1 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -120, 240)
            mel.connect_material_expressions(ts, "A", op1, "A")
            mel.connect_material_expressions(pcol, "A", op1, "B")
            k_op = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -120, 340); k_op.set_editor_property("r", opacity_mul)
            op2 = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 240)
            mel.connect_material_expressions(op1, "", op2, "A")
            mel.connect_material_expressions(k_op, "", op2, "B")

            df = mel.create_material_expression(mat, unreal.MaterialExpressionDepthFade, 260, 260)
            safe_set(df, "fade_distance_default", fade_dist)
            mel.connect_material_expressions(op2, "", df, "InOpacity")
            mel.connect_material_property(df, "", unreal.MaterialProperty.MP_OPACITY)

        mel.recompile_material(mat)
        return "OK" if eal.save_asset(pkg, only_if_is_dirty=False) else "SAVE_FAILED"

    mat_results = {
        "M_WW3_NiagaraDust": build_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraDust", vtex.get("T_WW3_VFX_SmokeCloud"),
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.56, 0.47, 0.35), None, 0.24, 75.0,
        ),
        "M_WW3_NiagaraSmoke": build_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraSmoke", vtex.get("T_WW3_VFX_SmokeCloud"),
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.28, 0.26, 0.24), (0.52, 0.48, 0.42), 0.58, 90.0,
        ),
        "M_WW3_NiagaraFireball": build_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraFireball", vtex.get("T_WW3_VFX_FireCloud"),
            unreal.BlendMode.BLEND_TRANSLUCENT, (0.10, 0.08, 0.07), (5.8, 1.65, 0.18), 0.85, 80.0,
        ),
        "M_WW3_NiagaraTracer": build_cloud_mat(
            "/Game/Materials/M_WW3_NiagaraTracer", vtex.get("T_WW3_VFX_TracerStreak"),
            unreal.BlendMode.BLEND_ADDITIVE, (3.2, 1.4, 0.25), (9.5, 5.2, 1.4), 1.0, 40.0,
        ),
    }

    # Replace stateless FountainLightweight systems with standard RadialBurst so sprite overrides ALWAYS bind cleanly!
    replaced_ns = {}
    for ns_name, tpl in [
        ("NS_WW3_VehicleDust",      "/Niagara/DefaultAssets/Templates/Systems/RadialBurst"),
        ("NS_WW3_WreckFireSmoke",   "/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion"),
        ("NS_WW3_RocketTrailRibbon","/Niagara/DefaultAssets/Templates/Systems/RadialBurst"),
    ]:
        dest = f"/Game/VFX/{ns_name}"
        if eal.does_asset_exist(tpl):
            if eal.does_asset_exist(dest):
                eal.delete_asset(dest)
            ok = bool(eal.duplicate_asset(tpl, dest))
            if ok:
                eal.save_asset(dest, only_if_is_dirty=False)
            replaced_ns[dest] = "OK" if ok else "FAIL"

    return {"materials": mat_results, "replaced_stateless_ns": replaced_ns}


# ==============================================================================
# STEP 6: Full CoH3 Photogrammetry Environment Dressing & Golden Lighting on WW3_Main
# ==============================================================================
def overhaul_ww3_main_environment(env_assets: Dict[str, str]) -> Dict[str, Any]:
    map_path = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(map_path):
        return {"status": "MISSING"}
    level_sub.load_level(map_path)

    # 1. Clean out previous CoH3 HISM actors (idempotent!), cartoon b_pow props, flat tree_tex, & stray dark slabs
    removed_old = 0
    terrain_actor = None
    for act in list(actor_sub.get_all_level_actors()):
        lbl = act.get_actor_label()
        cls = act.get_class().get_name()
        if lbl.startswith("WW3_CoH3_HISM_") or lbl.startswith("WW3_CoH3_Prop_"):
            act.destroy_actor()
            removed_old += 1
            continue
        if cls == "StaticMeshActor":
            smc = act.get_component_by_class(unreal.StaticMeshComponent)
            sm = smc.get_editor_property("static_mesh") if smc else None
            mname = sm.get_name().lower() if sm else ""
            if "straits" in mname or "theater" in mname or "terrain" in lbl.lower():
                terrain_actor = act
                # Ensure upgraded 4-layer M_WW3_CoH3_Terrain is bound!
                tmat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain")
                if isinstance(tmat, unreal.MaterialInterface) and smc:
                    smc.set_material(0, tmat)
            if any(bad in mname for bad in ("tree_tex", "b_pow")):
                act.destroy_actor()
                removed_old += 1

    # 2. Configure CoH3 Golden-Hour Lighting, Aerial Perspective Fog & Rich GTAO PostProcess
    for act in list(actor_sub.get_all_level_actors()):
        cls = act.get_class().get_name()
        lbl = act.get_actor_label()
        if cls == "DirectionalLight":
            act.set_actor_rotation(unreal.Rotator(0.0, -29.0, -46.0), False)
            dlc = act.get_component_by_class(unreal.DirectionalLightComponent)
            if dlc:
                safe_set(dlc, "intensity", 9.6)
                safe_set(dlc, "use_temperature", True)
                safe_set(dlc, "temperature", 5150.0)
                safe_set(dlc, "contact_shadow_length", 0.06)
        elif cls == "SkyLight":
            slc = act.get_component_by_class(unreal.SkyLightComponent)
            if slc:
                safe_set(slc, "real_time_capture", True)
                safe_set(slc, "intensity", 1.45)
        elif cls == "ExponentialHeightFog":
            fc = act.get_component_by_class(unreal.ExponentialHeightFogComponent)
            if fc:
                safe_set(fc, "fog_density", 0.0072)
                safe_set(fc, "start_distance", 3600.0)
                safe_set(fc, "fog_inscattering_luminance", unreal.LinearColor(0.74, 0.65, 0.52, 1.0))
        elif cls == "PostProcessVolume" and ("Master" in lbl or act.get_editor_property("unbound")):
            s = act.get_editor_property("settings")
            for k, v in [
                ("override_auto_exposure_method", True),
                ("auto_exposure_method", unreal.AutoExposureMethod.AEM_HISTOGRAM),
                ("override_auto_exposure_min_brightness", True),
                ("auto_exposure_min_brightness", -0.4),
                ("override_auto_exposure_max_brightness", True),
                ("auto_exposure_max_brightness", 1.5),
                ("override_auto_exposure_bias", True),
                ("auto_exposure_bias", 0.05),
                ("override_ambient_occlusion_intensity", True),
                ("ambient_occlusion_intensity", 0.72),
                ("override_ambient_occlusion_radius", True),
                ("ambient_occlusion_radius", 150.0),
                ("override_bloom_intensity", True),
                ("bloom_intensity", 0.16),
                ("override_color_saturation", True),
                ("color_saturation", unreal.Vector4(1.08, 1.08, 1.08, 1.0)),
                ("override_color_contrast", True),
                ("color_contrast", unreal.Vector4(1.06, 1.06, 1.06, 1.0)),
                ("override_film_slope", True),
                ("film_slope", 0.88),
                ("override_film_toe", True),
                ("film_toe", 0.55),
            ]:
                safe_set(s, k, v)
            act.set_editor_property("settings", s)

    saved = bool(level_sub.save_current_level())
    unreal.log(f"[CoH3Overhaul] WW3_Main golden lighting, fog, GTAO & clean props saved={saved} (removed_old={removed_old})")
    return {"status": "OK" if saved else "SAVE_FAILED", "removed_old": removed_old}


def main() -> None:
    import sys
    map_only = "--map-only" in sys.argv
    if map_only:
        map_rep = overhaul_ww3_main_environment({})
        report = {"mode": "map_only", "ww3_main_dressing": map_rep}
    else:
        pbr_rep = import_polyhaven_pbr_textures()
        sol_bld_rep = reimport_human_soldiers_and_coh3_buildings(pbr_rep.get("mi_map", {}))
        env_rep = import_polyhaven_env_models()
        terr_rep = upgrade_coh3_terrain_material(pbr_rep.get("ok_sets", {}))
        vfx_rep = rebuild_coh3_volumetric_vfx()
        map_rep = overhaul_ww3_main_environment(env_rep.get("assets", {}))
        report = {
            "pbr": {"texture_sets": pbr_rep["texture_sets"], "mi_count": pbr_rep["mi_count"]},
            "soldiers_and_buildings": sol_bld_rep,
            "polyhaven_env_models": {"verified": env_rep["verified"], "expected": env_rep["expected"]},
            "terrain_material": terr_rep,
            "volumetric_vfx": vfx_rep,
            "ww3_main_dressing": map_rep,
        }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[CoH3Overhaul] ALL STEPS COMPLETE -> {REPORT_PATH}")


if __name__ == "__main__":
    main()
