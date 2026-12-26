r"""
WW3 (UE 5.8) — Headless Wave 4 Realism, VFX & Multi-Theater Terrain Pipeline (`W4-004`)
======================================================================================
Run strictly on the main project checkout AFTER UBT exits 0 and all Editor/Game processes are closed:
  UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject ^
      -ExecutePythonScript=Tools/ww3_asset_pipeline/ue5_w4_realism_vfx_terrain.py ^
      -unattended -nop4 -nosplash -NullRHI

Tasks executed:
  1. Creates 7 compiled UNiagaraSystem assets under /Game/VFX/ via Engine template duplication
     with ordered fallback chain + AssetRegistry backup + save/load verification.
  2. Imports SM_WW3_Theater_FuldaGap.glb & SM_WW3_Theater_SalangPass.glb into /Game/Maps/Terrain/
     (Nanite=True, ComplexAsSimple collision, M_WW3_CoH3_Terrain assigned).
  3. Imports T_Minimap_FuldaGap.png & T_Minimap_SalangPass.png into /Game/UI/Minimap/ (UI crisp).
  4. Imports T_ww3_road_hq_{D,N,R}.png & T_ww3_water_hq_N.png into /Game/Textures/CoH3/ and upgrades
     /Game/Materials/M_WW3_BridgeDeck and /Game/Materials/M_WW3_CoH3_Water.
  5. Cleans /Game/Maps/WW3_Main: removes any stray northwest vertical spike/slab prop near Team 0 base,
     enables SkyLight real_time_capture=True, and sets WW3_Master_PostProcessVolume to bounded
     Histogram exposure (AEM_HISTOGRAM, MinEV100=-0.6, MaxEV100=1.4).
  6. Normalizes /Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72 build_scale3d to (0.13,0.13,0.13).
  7. Writes C:\WW3_Build\_Staging\Logs\w4_content_report.json.
"""

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import unreal

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

DEFAULT_STAGING_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Theaters")
DEFAULT_REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\w4_content_report.json")

NIAGARA_FALLBACK_TEMPLATES = [
    "/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion",
    "/Niagara/DefaultAssets/Templates/Systems/RadialBurst",
    "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
    "/Niagara/DefaultAssets/Templates/Systems/FountainLightweight",
    "/Niagara/DefaultAssets/Templates/Systems/MinimalLightweight",
    "/Niagara/DefaultAssets/DefaultSystem",
]

NIAGARA_TARGETS: List[Tuple[str, List[str]]] = [
    ("NS_WW3_ArtilleryBlast", ["/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion"]),
    ("NS_WW3_SmallExplosion", [
        "/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion",
        "/Niagara/DefaultAssets/Templates/Systems/RadialBurst",
    ]),
    ("NS_WW3_RocketTrailRibbon", [
        "/Niagara/DefaultAssets/Templates/Systems/FountainLightweight",
        "/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst",
    ]),
    ("NS_WW3_BallisticTracer", ["/Niagara/DefaultAssets/Templates/Systems/DirectionalBurst"]),
    ("NS_WW3_MuzzleFlash", ["/Niagara/DefaultAssets/Templates/Systems/RadialBurst"]),
    ("NS_WW3_WreckFireSmoke", ["/Niagara/DefaultAssets/Templates/Systems/FountainLightweight"]),
    ("NS_WW3_VehicleDust", ["/Niagara/DefaultAssets/Templates/Systems/FountainLightweight"]),
]


def safe_set_prop(obj: Any, prop_name: str, value: Any) -> bool:
    try:
        obj.set_editor_property(prop_name, value)
        return True
    except Exception as exc:
        unreal.log_warning(f"[W4Pipeline] Property '{prop_name}' on {obj}: {exc}")
        return False


def load_or_create_material(pkg_path: str) -> Optional[unreal.Material]:
    if eal.does_asset_exist(pkg_path):
        asset = eal.load_asset(pkg_path)
        if isinstance(asset, unreal.Material):
            return asset
        unreal.log_error(f"[W4Pipeline] Asset at {pkg_path} is not a Material ({type(asset)})")
        return None
    folder, name = pkg_path.rsplit("/", 1)
    created = asset_tools.create_asset(name, folder, unreal.Material, unreal.MaterialFactoryNew())
    return created if isinstance(created, unreal.Material) else None


def load_tex(pkg_path: str) -> Optional[unreal.Texture2D]:
    if not eal.does_asset_exist(pkg_path):
        return None
    obj = eal.load_asset(pkg_path)
    return obj if isinstance(obj, unreal.Texture2D) else None


# ------------------------------------------------------------------------------
# 1. Create 7 Real Compiled UNiagaraSystem Assets under /Game/VFX/
# ------------------------------------------------------------------------------
def discover_niagara_fallback_pool() -> List[str]:
    pool: List[str] = []
    for tpl in NIAGARA_FALLBACK_TEMPLATES:
        if eal.does_asset_exist(tpl):
            pool.append(tpl)
    try:
        ar = unreal.AssetRegistryHelpers.get_asset_registry()
        filt = unreal.ARFilter(class_names=["NiagaraSystem"], package_paths=["/Niagara", "/Engine"])
        for ad in ar.get_assets(filt):
            p = str(ad.package_name)
            if p not in pool and any(k in p for k in ("Explosion", "Burst", "Fountain", "Minimal", "Default", "Simple")):
                pool.append(p)
    except Exception as exc:
        unreal.log_warning(f"[W4Pipeline] Niagara AssetRegistry scan warning: {exc}")
    return pool


def create_niagara_vfx_assets() -> Dict[str, Any]:
    pool = discover_niagara_fallback_pool()
    results: Dict[str, Any] = {}
    verified_count = 0

    for name, preferred in NIAGARA_TARGETS:
        dest = f"/Game/VFX/{name}"
        candidates = list(dict.fromkeys(preferred + pool))
        used_template = None
        status = "FAILED"

        if eal.does_asset_exist(dest):
            existing = eal.load_asset(dest)
            if isinstance(existing, unreal.NiagaraSystem):
                eal.save_asset(dest, only_if_is_dirty=False)
                used_template = "EXISTING"
            else:
                eal.delete_asset(dest)

        if used_template is None:
            for tpl in candidates:
                if not eal.does_asset_exist(tpl):
                    continue
                try:
                    if eal.duplicate_asset(tpl, dest):
                        eal.save_asset(dest, only_if_is_dirty=False)
                        used_template = tpl
                        break
                except Exception as exc:
                    unreal.log_warning(f"[W4Pipeline] duplicate_asset({tpl} -> {dest}) failed: {exc}")

        loaded = eal.load_asset(dest) if eal.does_asset_exist(dest) else None
        is_niagara = isinstance(loaded, unreal.NiagaraSystem)
        if is_niagara:
            status = "OK"
            verified_count += 1
        results[dest] = {"status": status, "template": used_template, "verified_niagara_system": is_niagara}

    unreal.log(f"[W4Pipeline] Niagara VFX verified: {verified_count}/{len(NIAGARA_TARGETS)}")
    return {"verified_count": verified_count, "expected_count": len(NIAGARA_TARGETS), "assets": results}


# ------------------------------------------------------------------------------
# 2. Import Multi-Theater Terrain GLBs, Minimaps, and HQ Road/Water PBR Textures
# ------------------------------------------------------------------------------
def run_import_tasks(tasks: List[unreal.AssetImportTask]) -> None:
    if tasks:
        asset_tools.import_asset_tasks(tasks)


def make_import_task(src: Path, dest_dir: str, dest_name: str) -> unreal.AssetImportTask:
    t = unreal.AssetImportTask()
    t.filename = str(src)
    t.destination_path = dest_dir
    t.destination_name = dest_name
    t.replace_existing = True
    t.automated = True
    t.save = True
    return t


def resolve_imported_static_mesh(expected_pkg: str, search_dir: str, stem: str) -> Optional[unreal.StaticMesh]:
    if eal.does_asset_exist(expected_pkg):
        obj = eal.load_asset(expected_pkg)
        if isinstance(obj, unreal.StaticMesh):
            return obj

    if eal.does_directory_exist(search_dir):
        candidates: List[Tuple[str, unreal.StaticMesh]] = []
        for ap in sorted(eal.list_assets(search_dir, recursive=True, include_folder=False)):
            pkg = ap.split(".")[0]
            if stem.lower() in pkg.lower():
                obj = eal.load_asset(pkg)
                if isinstance(obj, unreal.StaticMesh):
                    candidates.append((pkg, obj))
        if candidates:
            src_pkg, mesh = candidates[0]
            if src_pkg != expected_pkg:
                if eal.does_asset_exist(expected_pkg):
                    eal.delete_asset(expected_pkg)
                if eal.rename_asset(src_pkg, expected_pkg):
                    return eal.load_asset(expected_pkg)
            return mesh
    return None


def import_theaters_textures_minimaps(staging_dir: Path) -> Dict[str, Any]:
    tasks: List[unreal.AssetImportTask] = []

    theater_names = ["SM_WW3_Theater_FuldaGap", "SM_WW3_Theater_SalangPass"]
    for tname in theater_names:
        glb = staging_dir / f"{tname}.glb"
        if glb.is_file():
            tasks.append(make_import_task(glb, "/Game/Maps/Terrain", tname))

    minimap_names = ["T_Minimap_FuldaGap", "T_Minimap_SalangPass"]
    for mname in minimap_names:
        png = staging_dir / f"{mname}.png"
        if png.is_file():
            tasks.append(make_import_task(png, "/Game/UI/Minimap", mname))

    pbr_names = ["T_ww3_road_hq_D", "T_ww3_road_hq_N", "T_ww3_road_hq_R", "T_ww3_water_hq_N"]
    for pname in pbr_names:
        png = staging_dir / f"{pname}.png"
        if png.is_file():
            tasks.append(make_import_task(png, "/Game/Textures/CoH3", pname))

    run_import_tasks(tasks)

    # Configure PBR textures (normal maps -> TC_NORMALMAP, roughness -> linear TC_MASKS)
    tex_report: Dict[str, Any] = {}
    tex_configs = {
        "T_ww3_road_hq_D": (unreal.TextureCompressionSettings.TC_DEFAULT, True),
        "T_ww3_road_hq_N": (unreal.TextureCompressionSettings.TC_NORMALMAP, False),
        "T_ww3_road_hq_R": (unreal.TextureCompressionSettings.TC_MASKS, False),
        "T_ww3_water_hq_N": (unreal.TextureCompressionSettings.TC_NORMALMAP, False),
    }
    for pname, (comp, is_srgb) in tex_configs.items():
        pkg = f"/Game/Textures/CoH3/{pname}"
        tex = load_tex(pkg)
        if tex is not None:
            safe_set_prop(tex, "compression_settings", comp)
            safe_set_prop(tex, "srgb", is_srgb)
            saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
            tex_report[pkg] = {"status": "OK" if saved else "SAVE_FAILED", "srgb": is_srgb, "compression": str(comp)}
        else:
            tex_report[pkg] = {"status": "MISSING"}

    # Configure Minimap UI textures (zero mip blur)
    minimap_report: Dict[str, Any] = {}
    for mname in minimap_names:
        pkg = f"/Game/UI/Minimap/{mname}"
        tex = load_tex(pkg)
        if tex is not None:
            safe_set_prop(tex, "lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
            safe_set_prop(tex, "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            safe_set_prop(tex, "compression_settings", unreal.TextureCompressionSettings.TC_EDITOR_ICON)
            safe_set_prop(tex, "srgb", True)
            saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
            minimap_report[pkg] = {"status": "OK" if saved else "SAVE_FAILED"}
        else:
            minimap_report[pkg] = {"status": "MISSING"}

    # Configure Theater StaticMeshes (Nanite=True, ComplexAsSimple collision, M_WW3_CoH3_Terrain)
    mat_terr = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain") if eal.does_asset_exist("/Game/Materials/M_WW3_CoH3_Terrain") else None
    theater_report: Dict[str, Any] = {}
    for tname in theater_names:
        expected_pkg = f"/Game/Maps/Terrain/{tname}"
        mesh = resolve_imported_static_mesh(expected_pkg, "/Game/Maps/Terrain", tname)
        if mesh is None:
            theater_report[expected_pkg] = {"status": "MISSING"}
            continue
        nanite_ok = False
        try:
            ns = mesh.get_editor_property("nanite_settings")
            ns.enabled = True
            mesh.set_editor_property("nanite_settings", ns)
            nanite_ok = bool(mesh.get_editor_property("nanite_settings").enabled)
        except Exception as exc:
            unreal.log_warning(f"[W4Pipeline] Nanite warning on {expected_pkg}: {exc}")

        collision_ok = False
        try:
            bs = mesh.get_editor_property("body_setup")
            if bs:
                bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
                collision_ok = True
        except Exception as exc:
            unreal.log_warning(f"[W4Pipeline] Collision warning on {expected_pkg}: {exc}")

        if isinstance(mat_terr, unreal.MaterialInterface):
            try:
                mesh.set_material(0, mat_terr)
            except Exception as exc:
                unreal.log_warning(f"[W4Pipeline] Material assign warning on {expected_pkg}: {exc}")

        saved = bool(eal.save_asset(expected_pkg, only_if_is_dirty=False))
        bbox = mesh.get_bounding_box()
        theater_report[expected_pkg] = {
            "status": "OK" if saved else "SAVE_FAILED",
            "nanite": nanite_ok,
            "complex_collision": collision_ok,
            "material": mat_terr.get_path_name() if mat_terr else None,
            "bounds_min": [round(float(bbox.min.x), 1), round(float(bbox.min.y), 1), round(float(bbox.min.z), 1)],
            "bounds_max": [round(float(bbox.max.x), 1), round(float(bbox.max.y), 1), round(float(bbox.max.z), 1)],
        }

    return {"theaters": theater_report, "minimaps": minimap_report, "pbr_textures": tex_report}


# ------------------------------------------------------------------------------
# 3. Upgrade M_WW3_BridgeDeck & M_WW3_CoH3_Water
# ------------------------------------------------------------------------------
def upgrade_bridge_and_water_materials() -> Dict[str, Any]:
    # A. /Game/Materials/M_WW3_BridgeDeck
    bd_pkg = "/Game/Materials/M_WW3_BridgeDeck"
    mat_bd = load_or_create_material(bd_pkg)
    bd_info: Dict[str, Any] = {"asset": bd_pkg, "status": "ERROR"}
    if mat_bd is not None:
        mel.delete_all_material_expressions(mat_bd)
        safe_set_prop(mat_bd, "used_with_nanite", True)

        t_d = load_tex("/Game/Textures/CoH3/T_ww3_road_hq_D") or load_tex("/Game/Textures/CoH3/T_asphalt_road_D")
        t_n = load_tex("/Game/Textures/CoH3/T_ww3_road_hq_N") or load_tex("/Game/Textures/CoH3/T_asphalt_road_N")
        t_r = load_tex("/Game/Textures/CoH3/T_ww3_road_hq_R") or load_tex("/Game/Textures/CoH3/T_asphalt_road_R")

        uv = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureCoordinate, -820, 0)
        uv.set_editor_property("u_tiling", 6.0)
        uv.set_editor_property("v_tiling", 1.5)

        if t_d:
            sd = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -480, -180)
            sd.set_editor_property("texture", t_d)
            mel.connect_material_expressions(uv, "", sd, "UVs")
            mel.connect_material_property(sd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        if t_n:
            sn = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -480, 100)
            sn.set_editor_property("texture", t_n)
            sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(uv, "", sn, "UVs")
            mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
        if t_r:
            sr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -480, 360)
            sr.set_editor_property("texture", t_r)
            comp = t_r.get_editor_property("compression_settings")
            sr.set_editor_property(
                "sampler_type",
                unreal.MaterialSamplerType.SAMPLERTYPE_MASKS
                if comp == unreal.TextureCompressionSettings.TC_MASKS
                else unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
            )
            mel.connect_material_expressions(uv, "", sr, "UVs")
            k_r0 = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -460, 560)
            k_r0.set_editor_property("r", 0.50)
            k_r1 = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -460, 640)
            k_r1.set_editor_property("r", 0.92)
            lr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionLinearInterpolate, -180, 400)
            mel.connect_material_expressions(k_r0, "", lr, "A")
            mel.connect_material_expressions(k_r1, "", lr, "B")
            mel.connect_material_expressions(sr, "G", lr, "Alpha")
            mel.connect_material_property(lr, "", unreal.MaterialProperty.MP_ROUGHNESS)
        else:
            kr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -180, 400)
            kr.set_editor_property("r", 0.78)
            mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

        k_sp = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -180, 540)
        k_sp.set_editor_property("r", 0.25)
        mel.connect_material_property(k_sp, "", unreal.MaterialProperty.MP_SPECULAR)

        mel.recompile_material(mat_bd)
        saved = bool(eal.save_asset(bd_pkg, only_if_is_dirty=False))
        bd_info = {"asset": bd_pkg, "status": "OK" if saved else "SAVE_FAILED", "road_diffuse": t_d.get_path_name() if t_d else None}

    # B. /Game/Materials/M_WW3_CoH3_Water
    w_pkg = "/Game/Materials/M_WW3_CoH3_Water"
    mat_w = load_or_create_material(w_pkg)
    w_info: Dict[str, Any] = {"asset": w_pkg, "status": "ERROR"}
    if mat_w is not None:
        mel.delete_all_material_expressions(mat_w)
        t_wn = load_tex("/Game/Textures/CoH3/T_ww3_water_hq_N") or load_tex("/Game/Textures/CoH3/T_ww3_water_normal")

        p_shallow = mel.create_material_expression(mat_w, unreal.MaterialExpressionVectorParameter, -720, -340)
        p_shallow.set_editor_property("parameter_name", "ShallowColor")
        p_shallow.set_editor_property("default_value", unreal.LinearColor(0.035, 0.175, 0.205, 1.0))

        p_deep = mel.create_material_expression(mat_w, unreal.MaterialExpressionVectorParameter, -720, -140)
        p_deep.set_editor_property("parameter_name", "DeepColor")
        p_deep.set_editor_property("default_value", unreal.LinearColor(0.009, 0.038, 0.072, 1.0))

        fres = mel.create_material_expression(mat_w, unreal.MaterialExpressionFresnel, -720, 40)
        fres.set_editor_property("exponent", 3.4)

        lerp_wc = mel.create_material_expression(mat_w, unreal.MaterialExpressionLinearInterpolate, -380, -220)
        mel.connect_material_expressions(p_deep, "", lerp_wc, "A")
        mel.connect_material_expressions(p_shallow, "", lerp_wc, "B")
        mel.connect_material_expressions(fres, "", lerp_wc, "Alpha")
        mel.connect_material_property(lerp_wc, "", unreal.MaterialProperty.MP_BASE_COLOR)

        # Dual scrolling multi-octave wave normal panners
        uv1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureCoordinate, -1120, 260)
        uv1.set_editor_property("u_tiling", 46.0)
        uv1.set_editor_property("v_tiling", 46.0)
        pan1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionPanner, -920, 260)
        pan1.set_editor_property("speed_x", 0.016)
        pan1.set_editor_property("speed_y", 0.011)
        mel.connect_material_expressions(uv1, "", pan1, "Coordinate")

        uv2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureCoordinate, -1120, 460)
        uv2.set_editor_property("u_tiling", 28.0)
        uv2.set_editor_property("v_tiling", 28.0)
        pan2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionPanner, -920, 460)
        pan2.set_editor_property("speed_x", -0.012)
        pan2.set_editor_property("speed_y", 0.014)
        mel.connect_material_expressions(uv2, "", pan2, "Coordinate")

        if t_wn:
            n1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureSample, -680, 240)
            n1.set_editor_property("texture", t_wn)
            n1.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(pan1, "", n1, "UVs")

            n2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureSample, -680, 460)
            n2.set_editor_property("texture", t_wn)
            n2.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            mel.connect_material_expressions(pan2, "", n2, "UVs")

            k5 = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -500, 620)
            k5.set_editor_property("r", 0.5)
            lerp_wn = mel.create_material_expression(mat_w, unreal.MaterialExpressionLinearInterpolate, -320, 340)
            mel.connect_material_expressions(n1, "RGB", lerp_wn, "A")
            mel.connect_material_expressions(n2, "RGB", lerp_wn, "B")
            mel.connect_material_expressions(k5, "", lerp_wn, "Alpha")
            mel.connect_material_property(lerp_wn, "", unreal.MaterialProperty.MP_NORMAL)

        # Grazing Fresnel specular boost [0.42 .. 0.92]
        k_s0 = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -500, 120)
        k_s0.set_editor_property("r", 0.42)
        k_s1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -500, 190)
        k_s1.set_editor_property("r", 0.92)
        lerp_sp = mel.create_material_expression(mat_w, unreal.MaterialExpressionLinearInterpolate, -260, 120)
        mel.connect_material_expressions(k_s0, "", lerp_sp, "A")
        mel.connect_material_expressions(k_s1, "", lerp_sp, "B")
        mel.connect_material_expressions(fres, "", lerp_sp, "Alpha")
        mel.connect_material_property(lerp_sp, "", unreal.MaterialProperty.MP_SPECULAR)

        kr = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -260, 240)
        kr.set_editor_property("r", 0.09)
        mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

        mel.recompile_material(mat_w)
        saved = bool(eal.save_asset(w_pkg, only_if_is_dirty=False))
        w_info = {"asset": w_pkg, "status": "OK" if saved else "SAVE_FAILED", "water_normal": t_wn.get_path_name() if t_wn else None}

    return {"M_WW3_BridgeDeck": bd_info, "M_WW3_CoH3_Water": w_info}


# ------------------------------------------------------------------------------
# 3B. Build Grounded Military Niagara Sprite Materials (Zero White Template Dots!)
# ------------------------------------------------------------------------------
def _build_radial_sprite_graph(
    mat: unreal.Material,
    blend_mode: unreal.BlendMode,
    outer_rgb: Tuple[float, float, float],
    core_rgb: Optional[Tuple[float, float, float]],
    falloff_exp: float,
    opacity_scale: float,
    core_radius_mul: float = 1.85,
) -> bool:
    mel.delete_all_material_expressions(mat)
    safe_set_prop(mat, "blend_mode", blend_mode)
    safe_set_prop(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    safe_set_prop(mat, "used_with_niagara_sprites", True)
    safe_set_prop(mat, "two_sided", True)

    # Radial distance from UV center (0.5, 0.5) -> SoftDisc = Clamp(1 - 2*Dist, 0, 1)^falloff_exp
    uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1200, 0)
    c_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant2Vector, -1200, 120)
    c_half.set_editor_property("r", 0.5)
    c_half.set_editor_property("g", 0.5)

    sub_uv = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -980, 40)
    mel.connect_material_expressions(uv, "", sub_uv, "A")
    mel.connect_material_expressions(c_half, "", sub_uv, "B")

    # Dot(d, d) = r^2 in [0 .. 0.5]; scale by 4.0 -> r_norm^2 in [0 .. 1]
    dot_r2 = mel.create_material_expression(mat, unreal.MaterialExpressionDotProduct, -800, 40)
    mel.connect_material_expressions(sub_uv, "", dot_r2, "A")
    mel.connect_material_expressions(sub_uv, "", dot_r2, "B")

    k4 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -800, 160)
    k4.set_editor_property("r", 4.0)
    r2_norm = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -620, 60)
    mel.connect_material_expressions(dot_r2, "", r2_norm, "A")
    mel.connect_material_expressions(k4, "", r2_norm, "B")

    # SoftDisc = Saturate(1 - r2_norm)^falloff_exp
    one_m = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -460, 60)
    mel.connect_material_expressions(r2_norm, "", one_m, "")
    sat_disc = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -320, 60)
    mel.connect_material_expressions(one_m, "", sat_disc, "")
    k_exp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -320, 160)
    k_exp.set_editor_property("r", falloff_exp)
    soft_disc = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -160, 60)
    mel.connect_material_expressions(sat_disc, "", soft_disc, "Base")
    mel.connect_material_expressions(k_exp, "", soft_disc, "Exp")

    pcol = mel.create_material_expression(mat, unreal.MaterialExpressionParticleColor, -480, -260)

    c_outer = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -480, -420)
    c_outer.set_editor_property("constant", unreal.LinearColor(outer_rgb[0], outer_rgb[1], outer_rgb[2], 1.0))

    if core_rgb is not None:
        # CoreHot = Saturate(1 - r2_norm * core_radius_mul)^2.2 * ParticleColor.A
        k_cm = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -620, -100)
        k_cm.set_editor_property("r", core_radius_mul)
        r2_core = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, -100)
        mel.connect_material_expressions(r2_norm, "", r2_core, "A")
        mel.connect_material_expressions(k_cm, "", r2_core, "B")
        om_core = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -320, -100)
        mel.connect_material_expressions(r2_core, "", om_core, "")
        sat_core = mel.create_material_expression(mat, unreal.MaterialExpressionSaturate, -180, -100)
        mel.connect_material_expressions(om_core, "", sat_core, "")
        k_cexp = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -180, -20)
        k_cexp.set_editor_property("r", 2.2)
        pow_core = mel.create_material_expression(mat, unreal.MaterialExpressionPower, -40, -100)
        mel.connect_material_expressions(sat_core, "", pow_core, "Base")
        mel.connect_material_expressions(k_cexp, "", pow_core, "Exp")

        heat = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 100, -140)
        mel.connect_material_expressions(pow_core, "", heat, "A")
        mel.connect_material_expressions(pcol, "A", heat, "B")

        c_core = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -180, -420)
        c_core.set_editor_property("constant", unreal.LinearColor(core_rgb[0], core_rgb[1], core_rgb[2], 1.0))

        lerp_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 260, -280)
        mel.connect_material_expressions(c_outer, "", lerp_col, "A")
        mel.connect_material_expressions(c_core, "", lerp_col, "B")
        mel.connect_material_expressions(heat, "", lerp_col, "Alpha")

        if blend_mode == unreal.BlendMode.BLEND_ADDITIVE:
            em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 420, -200)
            mel.connect_material_expressions(lerp_col, "", em_mul, "A")
            mel.connect_material_expressions(soft_disc, "", em_mul, "B")
            em_alpha = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 560, -200)
            mel.connect_material_expressions(em_mul, "", em_alpha, "A")
            mel.connect_material_expressions(pcol, "A", em_alpha, "B")
            mel.connect_material_property(em_alpha, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        else:
            mel.connect_material_property(lerp_col, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    else:
        if blend_mode == unreal.BlendMode.BLEND_ADDITIVE:
            em_mul = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 160, -200)
            mel.connect_material_expressions(c_outer, "", em_mul, "A")
            mel.connect_material_expressions(soft_disc, "", em_mul, "B")
            em_alpha = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 320, -200)
            mel.connect_material_expressions(em_mul, "", em_alpha, "A")
            mel.connect_material_expressions(pcol, "A", em_alpha, "B")
            mel.connect_material_property(em_alpha, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
        else:
            mel.connect_material_property(c_outer, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

    if blend_mode == unreal.BlendMode.BLEND_TRANSLUCENT:
        op_pa = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 80, 120)
        mel.connect_material_expressions(soft_disc, "", op_pa, "A")
        mel.connect_material_expressions(pcol, "A", op_pa, "B")
        k_op = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 80, 220)
        k_op.set_editor_property("r", opacity_scale)
        op_final = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, 240, 140)
        mel.connect_material_expressions(op_pa, "", op_final, "A")
        mel.connect_material_expressions(k_op, "", op_final, "B")
        mel.connect_material_property(op_final, "", unreal.MaterialProperty.MP_OPACITY)

    mel.recompile_material(mat)
    return True


def build_military_niagara_materials() -> Dict[str, Any]:
    specs = [
        # Fiery grounded orange-amber core fading into dark charcoal artillery blast smoke
        ("/Game/Materials/M_WW3_NiagaraFireball", unreal.BlendMode.BLEND_TRANSLUCENT, (0.055, 0.050, 0.048), (4.6, 1.25, 0.16), 1.45, 0.88, 1.55),
        # Dark diesel/cordite battlefield smoke for wrecks & rocket exhaust plumes
        ("/Game/Materials/M_WW3_NiagaraSmoke",    unreal.BlendMode.BLEND_TRANSLUCENT, (0.085, 0.080, 0.075), (0.28, 0.24, 0.20), 1.65, 0.62, 2.2),
        # Warm khaki earth/dust kickup for armored vehicle treads
        ("/Game/Materials/M_WW3_NiagaraDust",     unreal.BlendMode.BLEND_TRANSLUCENT, (0.32, 0.27, 0.21), None, 1.75, 0.42, 1.8),
        # Incandescent amber-gold muzzle flash & ballistic tracer glow (additive, zero white snow!)
        ("/Game/Materials/M_WW3_NiagaraTracer",   unreal.BlendMode.BLEND_ADDITIVE,    (1.8, 0.55, 0.08), (7.5, 3.1, 0.55), 2.1, 1.0, 1.6),
    ]
    out: Dict[str, Any] = {}
    for pkg, bm, outer_rgb, core_rgb, exp, op_s, cmul in specs:
        mat = load_or_create_material(pkg)
        if mat is None:
            out[pkg] = {"status": "ERROR"}
            continue
        _build_radial_sprite_graph(mat, bm, outer_rgb, core_rgb, exp, op_s, cmul)
        saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))
        out[pkg] = {"status": "OK" if saved else "SAVE_FAILED", "blend_mode": str(bm)}
    unreal.log(f"[W4Pipeline] Military Niagara sprite materials built: {len(out)}")
    return out


# ------------------------------------------------------------------------------
# 4. Clean WW3_Main.umap Lighting & Stray NW Spike Prop
# ------------------------------------------------------------------------------
def clean_ww3_main_map() -> Dict[str, Any]:
    map_path = "/Game/Maps/WW3_Main"
    if not eal.does_asset_exist(map_path):
        return {"status": "MISSING", "map": map_path}

    level_sub.load_level(map_path)

    removed_spikes: List[Dict[str, Any]] = []
    skylights_updated: List[str] = []
    ppv_updated: List[Dict[str, Any]] = []
    exclude_keywords = ("tree", "hq", "barr", "fact", "house", "building", "terrain", "ground", "bridge", "water")

    for actor in list(actor_sub.get_all_level_actors()):
        cls = actor.get_class().get_name()
        lbl = actor.get_actor_label()

        if cls == "SkyLight":
            slc = actor.get_component_by_class(unreal.SkyLightComponent)
            if slc and safe_set_prop(slc, "real_time_capture", True):
                skylights_updated.append(lbl)
            continue

        if cls == "PostProcessVolume" and (lbl == "WW3_Master_PostProcessVolume" or "Master" in lbl):
            s = actor.get_editor_property("settings")
            applied: Dict[str, Any] = {}
            for pname, pval in [
                ("override_auto_exposure_method", True),
                ("auto_exposure_method", unreal.AutoExposureMethod.AEM_HISTOGRAM),
                ("override_auto_exposure_min_brightness", True),
                ("auto_exposure_min_brightness", -0.6),
                ("override_auto_exposure_max_brightness", True),
                ("auto_exposure_max_brightness", 1.4),
            ]:
                applied[pname] = str(pval) if safe_set_prop(s, pname, pval) else "FAILED"
            actor.set_editor_property("settings", s)
            ppv_updated.append({"label": lbl, "settings": applied})
            continue

        if cls == "StaticMeshActor":
            loc = actor.get_actor_location()
            if -9000.0 <= float(loc.x) <= -5000.0 and -3500.0 <= float(loc.y) <= -500.0:
                smc = actor.get_component_by_class(unreal.StaticMeshComponent)
                mesh_name = ""
                if smc:
                    sm = smc.get_editor_property("static_mesh")
                    if sm:
                        mesh_name = sm.get_name()
                combined_id = f"{lbl} {mesh_name}".lower()
                if any(kw in combined_id for kw in exclude_keywords):
                    continue

                try:
                    _, extent = actor.get_actor_bounds(False)
                    ex, ey, ez = float(extent.x), float(extent.y), float(extent.z)
                except Exception:
                    continue

                if ez > 350.0 and min(ex, ey) < 40.0:
                    removed_spikes.append({
                        "label": lbl,
                        "mesh": mesh_name,
                        "location": [round(float(loc.x), 1), round(float(loc.y), 1), round(float(loc.z), 1)],
                        "extent": [round(ex, 1), round(ey, 1), round(ez, 1)],
                    })
                    unreal.log_warning(f"[W4Pipeline] Removing stray NW spike prop '{lbl}' ({mesh_name}) extent=({ex:.1f},{ey:.1f},{ez:.1f})")
                    actor.destroy_actor()

    saved = bool(level_sub.save_current_level())
    return {
        "status": "OK" if saved else "SAVE_FAILED",
        "map": map_path,
        "removed_spikes": removed_spikes,
        "skylights_updated": skylights_updated,
        "ppv_updated": ppv_updated,
    }


# ------------------------------------------------------------------------------
# 5. Normalize m_t72 Raw Scale (build_scale3d -> (0.13, 0.13, 0.13))
# ------------------------------------------------------------------------------
def normalize_m_t72_scale() -> Dict[str, Any]:
    pkg = "/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72"
    if not eal.does_asset_exist(pkg):
        return {"status": "MISSING", "asset": pkg}

    mesh = eal.load_asset(pkg)
    if not isinstance(mesh, unreal.StaticMesh):
        return {"status": "INVALID_TYPE", "asset": pkg, "type": str(type(mesh))}

    b_before = mesh.get_bounding_box()
    size_before = [
        round(float(b_before.max.x - b_before.min.x), 2),
        round(float(b_before.max.y - b_before.min.y), 2),
        round(float(b_before.max.z - b_before.min.z), 2),
    ]

    lod_count = max(1, int(sm_sub.get_lod_count(mesh)) if hasattr(sm_sub, "get_lod_count") else 1)
    updated_lods = 0
    for lod_idx in range(lod_count):
        try:
            bs = sm_sub.get_lod_build_settings(mesh, lod_idx)
            bs.set_editor_property("build_scale3d", unreal.Vector(0.13, 0.13, 0.13))
            sm_sub.set_lod_build_settings(mesh, lod_idx, bs)
            updated_lods += 1
        except Exception as exc:
            unreal.log_warning(f"[W4Pipeline] m_t72 LOD {lod_idx} build_scale3d warn: {exc}")

    try:
        mesh.post_edit_change()
    except Exception:
        pass
    saved = bool(eal.save_asset(pkg, only_if_is_dirty=False))

    b_after = mesh.get_bounding_box()
    size_after = [
        round(float(b_after.max.x - b_after.min.x), 2),
        round(float(b_after.max.y - b_after.min.y), 2),
        round(float(b_after.max.z - b_after.min.z), 2),
    ]
    unreal.log(f"[W4Pipeline] m_t72 scale normalized: before={size_before} after={size_after} saved={saved}")
    return {
        "status": "OK" if saved and updated_lods > 0 else "PARTIAL",
        "asset": pkg,
        "updated_lods": updated_lods,
        "size_before_cm": size_before,
        "size_after_cm": size_after,
        "saved": saved,
    }


def main() -> None:
    report = {
        "niagara_vfx": create_niagara_vfx_assets(),
        "niagara_materials": build_military_niagara_materials(),
        "imports": import_theaters_textures_minimaps(DEFAULT_STAGING_DIR),
        "materials": upgrade_bridge_and_water_materials(),
        "ww3_main_cleanup": clean_ww3_main_map(),
        "m_t72_scale": normalize_m_t72_scale(),
    }
    DEFAULT_REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    DEFAULT_REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[W4Pipeline] COMPLETE — report written to {DEFAULT_REPORT_PATH}")


if __name__ == "__main__":
    main()
