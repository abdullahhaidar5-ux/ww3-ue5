#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 7 Grand Asset Import & Material Authoring:
  1. 22 Official Real-World Flags (512x320) -> /Game/UI/Flags/T_Flag_<CODE>
  2. 22 Authentic Chiefs of Staff Portraits (512x512) -> /Game/UI/Portraits/<CODE>_leader0
     (+ legacy alias slots GB_minister0, FR_minister2, UA_minister1, KR_minister1, PK_minister3)
  3. 25 Blender Wave 7 Models (regional architecture, props, Black Hawk, Chinook, AC-130,
     loaded Drone Carrier, MLRS/SAM/Torpedo/Bomb, RPG/Sniper/Mortar, waving flag)
     -> /Game/Assets/Wave7/SM_WW3_* with exact PBR MIs parented to M_WW3_RealismPBR
  4. 74 Cinema Combat WAVs -> /Game/Audio/Combat/Wave7/SFX_*
     4 Modern Military Calm Music Beds -> /Game/Audio/Music/Wave7/MUS_WW3_Calm_*
  5. 4 Rebuilt River/Nabatieh DEM Terrains -> /Game/Maps/Terrain/SM_WW3_Terrain_*
     (ArabSalim, FuldaGap+Donbas, KoreanDMZ+DMZIron, AlpineMountain+Arctic) w/ Complex Collision
     + 4 Minimaps -> /Game/Maps/Terrain/T_WW3_Minimap_*
  6. Author /Game/Materials/M_WW3_FlagBanner (2-sided wind-rippling FlagTexture material)
     & upgrade /Game/Materials/M_WW3_RocketExhaust (real dynamic FlameColor/EmissiveBoost params!)
"""

import json
import struct
from pathlib import Path
from typing import Any, Dict, List, Optional

import unreal

STAGING = Path(r"C:\WW3_Build\_Staging\Wave7")
FLAGS_DIR = STAGING / "Flags"
PORTRAITS_DIR = STAGING / "Portraits"
MODELS_DIR = STAGING / "Models"
AUDIO_DIR = STAGING / "Audio"
MAPS_DIR = STAGING / "Maps"
OUT_REPORT = Path(
    r"C:\Users\abdul\.gemini\antigravity\brain\817a8dad-bbf9-4201-8509-bf594b0b71c8\scratch\wave7_grand_import_report.json"
)

MAT_REALISM_MASTER = "/Game/Materials/M_WW3_RealismPBR"
MAT_TERRAIN_MASTER = "/Game/Materials/M_WW3_CoH3_Terrain"
MAT_FLAG_BANNER = "/Game/Materials/M_WW3_FlagBanner"
MAT_ROCKET_EXHAUST = "/Game/Materials/M_WW3_RocketExhaust"

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

REPORT: Dict[str, Any] = {
    "flags": [],
    "portraits": [],
    "models": [],
    "audio_combat": [],
    "audio_music": [],
    "terrains": [],
    "minimaps": [],
    "materials": {},
    "errors": [],
}


def safe_set(obj: Any, prop: str, val: Any) -> bool:
    try:
        obj.set_editor_property(prop, val)
        return True
    except Exception:
        return False


def parse_glb_materials(glb_path: Path) -> Dict[str, Dict[str, Any]]:
    """Read glTF 2.0 JSON chunk from .glb to get exact PBR factors per material name."""
    out: Dict[str, Dict[str, Any]] = {}
    try:
        raw = glb_path.read_bytes()
        if len(raw) < 20 or raw[:4] != b"glTF":
            return out
        chunk_len, chunk_type = struct.unpack_from("<II", raw, 12)
        if chunk_type != 0x4E4F534A:  # 'JSON'
            return out
        gltf = json.loads(raw[20 : 20 + chunk_len].decode("utf-8"))
        for m in gltf.get("materials", []):
            name = m.get("name", "")
            if not name:
                continue
            pbr = m.get("pbrMetallicRoughness", {})
            bc = pbr.get("baseColorFactor", [0.45, 0.45, 0.45, 1.0])
            met = float(pbr.get("metallicFactor", 0.08))
            rough = float(pbr.get("roughnessFactor", 0.68))
            em = m.get("emissiveFactor", [0.0, 0.0, 0.0])
            em_str = 0.0
            ext = m.get("extensions", {})
            if isinstance(ext, dict) and "KHR_materials_emissive_strength" in ext:
                em_str = float(ext["KHR_materials_emissive_strength"].get("emissiveStrength", 1.0))
            elif any(float(v) > 0.01 for v in em):
                em_str = 1.5
            out[name] = {
                "base_color": bc,
                "metallic": met,
                "roughness": rough,
                "emissive": em,
                "emissive_strength": em_str,
            }
    except Exception as exc:
        REPORT["errors"].append(f"parse_glb_materials({glb_path.name}): {exc}")
    return out


def import_texture_png(src_png: Path, dest_dir: str, asset_name: str, is_ui: bool = True) -> bool:
    try:
        task = unreal.AssetImportTask()
        task.filename = str(src_png)
        task.destination_path = dest_dir
        task.destination_name = asset_name
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = True
        asset_tools.import_asset_tasks([task])
        pkg = f"{dest_dir}/{asset_name}"
        tex = eal.load_asset(pkg)
        if isinstance(tex, unreal.Texture2D):
            tex.modify()
            safe_set(tex, "srgb", True)
            safe_set(tex, "compression_settings", unreal.TextureCompressionSettings.TC_DEFAULT)
            if is_ui:
                safe_set(tex, "lod_group", unreal.TextureGroup.TEXTUREGROUP_UI)
                safe_set(tex, "mip_gen_settings", unreal.TextureMipGenSettings.TMGS_NO_MIPMAPS)
            eal.save_asset(pkg, only_if_is_dirty=False)
            return True
        REPORT["errors"].append(f"Texture load failed after import: {pkg}")
        return False
    except Exception as exc:
        REPORT["errors"].append(f"import_texture_png({asset_name}): {exc}")
        return False


def import_wav_audio(src_wav: Path, dest_dir: str, asset_name: str, looping: bool = False) -> bool:
    try:
        task = unreal.AssetImportTask()
        task.filename = str(src_wav)
        task.destination_path = dest_dir
        task.destination_name = asset_name
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = True
        asset_tools.import_asset_tasks([task])
        pkg = f"{dest_dir}/{asset_name}"
        sw = eal.load_asset(pkg)
        if isinstance(sw, unreal.SoundWave):
            if looping:
                sw.modify()
                safe_set(sw, "looping", True)
            eal.save_asset(pkg, only_if_is_dirty=False)
            return True
        REPORT["errors"].append(f"SoundWave load failed after import: {pkg}")
        return False
    except Exception as exc:
        REPORT["errors"].append(f"import_wav_audio({asset_name}): {exc}")
        return False


def get_or_create_pbr_mi(mi_dir: str, mi_name: str, pbr: Dict[str, Any], master: unreal.Material) -> Optional[unreal.MaterialInstanceConstant]:
    mi_pkg = f"{mi_dir}/{mi_name}"
    mi = eal.load_asset(mi_pkg) if eal.does_asset_exist(mi_pkg) else None
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        if mi is not None:
            eal.delete_asset(mi_pkg)
        mi = asset_tools.create_asset(
            mi_name, mi_dir,
            unreal.MaterialInstanceConstant,
            unreal.MaterialInstanceConstantFactoryNew(),
        )
    if not isinstance(mi, unreal.MaterialInstanceConstant):
        return None
    mel.set_material_instance_parent(mi, master)
    bc = pbr.get("base_color", [0.45, 0.45, 0.45, 1.0])
    em = pbr.get("emissive", [0.0, 0.0, 0.0])
    mel.set_material_instance_vector_parameter_value(
        mi, "BaseColor", unreal.LinearColor(float(bc[0]), float(bc[1]), float(bc[2]), 1.0)
    )
    mel.set_material_instance_scalar_parameter_value(mi, "Metallic", float(pbr.get("metallic", 0.08)))
    mel.set_material_instance_scalar_parameter_value(mi, "Specular", 0.42)
    mel.set_material_instance_scalar_parameter_value(mi, "Roughness", float(pbr.get("roughness", 0.68)))
    mel.set_material_instance_vector_parameter_value(
        mi, "EmissiveColor", unreal.LinearColor(float(em[0]), float(em[1]), float(em[2]), 1.0)
    )
    mel.set_material_instance_scalar_parameter_value(mi, "EmissiveStrength", float(pbr.get("emissive_strength", 0.0)))
    mel.update_material_instance(mi)
    eal.save_asset(mi_pkg, only_if_is_dirty=False)
    return mi


def import_glb_to_static_mesh(
    glb_path: Path,
    dest_dir: str,
    asset_name: str,
    master_mat: Optional[unreal.Material],
    mi_dir: Optional[str] = None,
    override_mat: Optional[unreal.MaterialInterface] = None,
    complex_collision: bool = False,
) -> Optional[unreal.StaticMesh]:
    temp_dir = f"{dest_dir}/_w7src/{asset_name}"
    final_pkg = f"{dest_dir}/{asset_name}"
    try:
        if eal.does_directory_exist(temp_dir):
            eal.delete_directory(temp_dir)
        task = unreal.AssetImportTask()
        task.filename = str(glb_path)
        task.destination_path = temp_dir
        task.replace_existing = True
        task.replace_existing_settings = True
        task.automated = True
        task.save = False
        asset_tools.import_asset_tasks([task])

        found_sm_pkg: Optional[str] = None
        for ap in eal.list_assets(temp_dir, recursive=True):
            pkg = ap.split(".")[0]
            obj = eal.load_asset(pkg)
            if isinstance(obj, unreal.StaticMesh):
                found_sm_pkg = pkg
                break
        if not found_sm_pkg:
            REPORT["errors"].append(f"No StaticMesh produced from {glb_path.name}")
            if eal.does_directory_exist(temp_dir):
                eal.delete_directory(temp_dir)
            return None

        if eal.does_asset_exist(final_pkg):
            eal.delete_asset(final_pkg)
        if not eal.duplicate_asset(found_sm_pkg, final_pkg):
            REPORT["errors"].append(f"duplicate_asset failed for {final_pkg}")
            if eal.does_directory_exist(temp_dir):
                eal.delete_directory(temp_dir)
            return None

        sm = eal.load_asset(final_pkg)
        if not isinstance(sm, unreal.StaticMesh):
            REPORT["errors"].append(f"Failed loading duplicated StaticMesh {final_pkg}")
            return None

        sm.modify()
        if override_mat is not None:
            mats = sm.get_editor_property("static_materials")
            for idx in range(len(mats)):
                sm.set_material(idx, override_mat)
        elif master_mat is not None and mi_dir is not None:
            glb_mats = parse_glb_materials(glb_path)
            mats = sm.get_editor_property("static_materials")
            for idx, slot in enumerate(mats):
                sname = str(slot.material_slot_name) if hasattr(slot, "material_slot_name") else f"Slot_{idx}"
                pbr = glb_mats.get(sname)
                if pbr is None:
                    # Fuzzy match ignoring Blender suffixes
                    for k, v in glb_mats.items():
                        if k.lower() == sname.lower() or sname.lower().startswith(k.lower()):
                            pbr = v
                            break
                if pbr is None:
                    pbr = {"base_color": [0.48, 0.48, 0.48, 1.0], "metallic": 0.08, "roughness": 0.68, "emissive": [0, 0, 0], "emissive_strength": 0.0}
                safe_s = "".join(c if (c.isalnum() or c == "_") else "_" for c in sname)
                mi = get_or_create_pbr_mi(mi_dir, f"MI_W7_{asset_name}_{safe_s}", pbr, master_mat)
                if mi is not None:
                    sm.set_material(idx, mi)

        if complex_collision:
            bs = sm.get_editor_property("body_setup")
            if bs is not None:
                safe_set(bs, "collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
            safe_set(sm, "customized_collision", True)

        eal.save_asset(final_pkg, only_if_is_dirty=False)

        if eal.does_directory_exist(temp_dir):
            eal.delete_directory(temp_dir)
        return sm
    except Exception as exc:
        REPORT["errors"].append(f"import_glb_to_static_mesh({glb_path.name}): {exc}")
        if eal.does_directory_exist(temp_dir):
            eal.delete_directory(temp_dir)
        return None


def author_flag_banner_material() -> str:
    """Create /Game/Materials/M_WW3_FlagBanner with FlagTexture param + subtle UV.x wind ripple."""
    try:
        mat = eal.load_asset(MAT_FLAG_BANNER) if eal.does_asset_exist(MAT_FLAG_BANNER) else None
        if not isinstance(mat, unreal.Material):
            mat = asset_tools.create_asset(
                "M_WW3_FlagBanner", "/Game/Materials",
                unreal.Material,
                unreal.MaterialFactoryNew(),
            )
        mat.modify()
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "two_sided", True)
        safe_set(mat, "used_with_nanite", True)
        safe_set(mat, "used_with_instanced_static_meshes", True)
        safe_set(mat, "used_with_skeletal_mesh", False)

        # BaseColor: FlagTexture * TintColor
        tex_param = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSampleParameter2D, -520, -140)
        tex_param.set_editor_property("parameter_name", "FlagTexture")
        us_flag = eal.load_asset("/Game/UI/Flags/T_Flag_US")
        if isinstance(us_flag, unreal.Texture):
            tex_param.set_editor_property("texture", us_flag)

        tint_param = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -520, 80)
        tint_param.set_editor_property("parameter_name", "TintColor")
        tint_param.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))

        mul_col = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -240, -60)
        mel.connect_material_expressions(tex_param, "RGB", mul_col, "A")
        mel.connect_material_expressions(tint_param, "", mul_col, "B")
        mel.connect_material_property(mul_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

        c_rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 120)
        c_rough.set_editor_property("r", 0.78)
        mel.connect_material_property(c_rough, "", unreal.MaterialProperty.MP_ROUGHNESS)

        c_met = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 200)
        c_met.set_editor_property("r", 0.02)
        mel.connect_material_property(c_met, "", unreal.MaterialProperty.MP_METALLIC)

        # Gentle wind ripple on Y axis weighted by UV.x (hoist at U=0 stays fixed to flagpole!)
        tc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -920, 320)
        mask_u = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -760, 320)
        mask_u.set_editor_property("r", True)
        mask_u.set_editor_property("g", False)
        mask_u.set_editor_property("b", False)
        mask_u.set_editor_property("a", False)
        mel.connect_material_expressions(tc, "", mask_u, "")

        t_node = mel.create_material_expression(mat, unreal.MaterialExpressionTime, -920, 440)
        w_speed = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -920, 520)
        w_speed.set_editor_property("parameter_name", "WindSpeed")
        w_speed.set_editor_property("default_value", 3.6)

        mul_t = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, 460)
        mel.connect_material_expressions(t_node, "", mul_t, "A")
        mel.connect_material_expressions(w_speed, "", mul_t, "B")

        c_freq = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -760, 240)
        c_freq.set_editor_property("r", 1.35)
        mul_u = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -580, 280)
        mel.connect_material_expressions(mask_u, "", mul_u, "A")
        mel.connect_material_expressions(c_freq, "", mul_u, "B")

        sub_phase = mel.create_material_expression(mat, unreal.MaterialExpressionSubtract, -440, 380)
        mel.connect_material_expressions(mul_t, "", sub_phase, "A")
        mel.connect_material_expressions(mul_u, "", sub_phase, "B")

        sin_node = mel.create_material_expression(mat, unreal.MaterialExpressionSine, -300, 380)
        mel.connect_material_expressions(sub_phase, "", sin_node, "")

        w_amp = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -440, 520)
        w_amp.set_editor_property("parameter_name", "WindStrength")
        w_amp.set_editor_property("default_value", 5.5)

        mul_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -180, 400)
        mel.connect_material_expressions(sin_node, "", mul_a, "A")
        mel.connect_material_expressions(w_amp, "", mul_a, "B")

        mul_pin = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -60, 360)
        mel.connect_material_expressions(mul_a, "", mul_pin, "A")
        mel.connect_material_expressions(mask_u, "", mul_pin, "B")

        c_zero = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 520)
        c_zero.set_editor_property("r", 0.0)
        app_xy = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, 80, 380)
        mel.connect_material_expressions(c_zero, "", app_xy, "A")
        mel.connect_material_expressions(mul_pin, "", app_xy, "B")
        app_xyz = mel.create_material_expression(mat, unreal.MaterialExpressionAppendVector, 220, 420)
        mel.connect_material_expressions(app_xy, "", app_xyz, "A")
        mel.connect_material_expressions(c_zero, "", app_xyz, "B")
        mel.connect_material_property(app_xyz, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)

        mel.recompile_material(mat)
        eal.save_asset(MAT_FLAG_BANNER, only_if_is_dirty=False)
        return "OK"
    except Exception as exc:
        REPORT["errors"].append(f"author_flag_banner_material: {exc}")
        return f"FAIL: {exc}"


def upgrade_rocket_exhaust_material() -> str:
    """Rebuild /Game/Materials/M_WW3_RocketExhaust with real dynamic FlameColor, EmissiveColor, EmissiveBoost, PulseIntensity."""
    try:
        mat = eal.load_asset(MAT_ROCKET_EXHAUST) if eal.does_asset_exist(MAT_ROCKET_EXHAUST) else None
        if not isinstance(mat, unreal.Material):
            mat = asset_tools.create_asset(
                "M_WW3_RocketExhaust", "/Game/Materials",
                unreal.Material,
                unreal.MaterialFactoryNew(),
            )
        mat.modify()
        mel.delete_all_material_expressions(mat)
        safe_set(mat, "blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
        safe_set(mat, "shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
        safe_set(mat, "two_sided", True)

        tc = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -760, 0)
        mask_v = mel.create_material_expression(mat, unreal.MaterialExpressionComponentMask, -580, 0)
        mask_v.set_editor_property("r", False)
        mask_v.set_editor_property("g", True)
        mask_v.set_editor_property("b", False)
        mask_v.set_editor_property("a", False)
        mel.connect_material_expressions(tc, "", mask_v, "")

        p_flame = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -240)
        p_flame.set_editor_property("parameter_name", "FlameColor")
        p_flame.set_editor_property("default_value", unreal.LinearColor(1.0, 0.72, 0.28, 1.0))

        p_tail = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -600, -100)
        p_tail.set_editor_property("parameter_name", "EmissiveColor")
        p_tail.set_editor_property("default_value", unreal.LinearColor(1.0, 0.36, 0.06, 1.0))

        lerp_col = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -340, -160)
        mel.connect_material_expressions(p_flame, "", lerp_col, "A")
        mel.connect_material_expressions(p_tail, "", lerp_col, "B")
        mel.connect_material_expressions(mask_v, "", lerp_col, "Alpha")

        p_boost = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -540, 140)
        p_boost.set_editor_property("parameter_name", "EmissiveBoost")
        p_boost.set_editor_property("default_value", 18.0)

        p_pulse = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -540, 240)
        p_pulse.set_editor_property("parameter_name", "PulseIntensity")
        p_pulse.set_editor_property("default_value", 1.0)

        mul_gain = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -320, 180)
        mel.connect_material_expressions(p_boost, "", mul_gain, "A")
        mel.connect_material_expressions(p_pulse, "", mul_gain, "B")

        mul_em = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -120, -40)
        mel.connect_material_expressions(lerp_col, "", mul_em, "A")
        mel.connect_material_expressions(mul_gain, "", mul_em, "B")
        mel.connect_material_property(mul_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)

        one_minus = mel.create_material_expression(mat, unreal.MaterialExpressionOneMinus, -320, 40)
        mel.connect_material_expressions(mask_v, "", one_minus, "")
        mel.connect_material_property(one_minus, "", unreal.MaterialProperty.MP_OPACITY)

        mel.recompile_material(mat)
        eal.save_asset(MAT_ROCKET_EXHAUST, only_if_is_dirty=False)
        return "OK"
    except Exception as exc:
        REPORT["errors"].append(f"upgrade_rocket_exhaust_material: {exc}")
        return f"FAIL: {exc}"


def main() -> None:
    # 1. Import all 22 official flags
    for png in sorted(FLAGS_DIR.glob("T_Flag_*.png")):
        if import_texture_png(png, "/Game/UI/Flags", png.stem, is_ui=True):
            REPORT["flags"].append(png.stem)

    # 2. Import all 22 Chiefs of Staff portraits (+ legacy alias keys so zero broken refs)
    legacy_aliases = {
        "GB": "GB_minister0",
        "FR": "FR_minister2",
        "UA": "UA_minister1",
        "KR": "KR_minister1",
        "PK": "PK_minister3",
    }
    for png in sorted(PORTRAITS_DIR.glob("*_leader0.png")):
        if import_texture_png(png, "/Game/UI/Portraits", png.stem, is_ui=True):
            REPORT["portraits"].append(png.stem)
        code = png.stem.split("_")[0].upper()
        if code in legacy_aliases:
            alias_name = legacy_aliases[code]
            if import_texture_png(png, "/Game/UI/Portraits", alias_name, is_ui=True):
                REPORT["portraits"].append(alias_name)

    # 3. Author/fix materials BEFORE importing flag mesh & models
    REPORT["materials"]["M_WW3_FlagBanner"] = author_flag_banner_material()
    REPORT["materials"]["M_WW3_RocketExhaust"] = upgrade_rocket_exhaust_material()

    master_realism = eal.load_asset(MAT_REALISM_MASTER)
    master_terrain = eal.load_asset(MAT_TERRAIN_MASTER)
    flag_banner_mat = eal.load_asset(MAT_FLAG_BANNER)

    # 4. Import all 25 Wave 7 Blender models into /Game/Assets/Wave7/
    for glb in sorted(MODELS_DIR.glob("SM_WW3_*.glb")):
        stem = glb.stem
        ov_mat = flag_banner_mat if stem == "SM_WW3_Prop_WavingFlagBanner" else None
        sm = import_glb_to_static_mesh(
            glb,
            "/Game/Assets/Wave7",
            stem,
            master_mat=master_realism if isinstance(master_realism, unreal.Material) else None,
            mi_dir="/Game/Materials/Realism/Wave7",
            override_mat=ov_mat,
            complex_collision=False,
        )
        if sm is not None:
            REPORT["models"].append(stem)

    # Clean leftover _w7src dir under /Game/Assets/Wave7
    if eal.does_directory_exist("/Game/Assets/Wave7/_w7src"):
        eal.delete_directory("/Game/Assets/Wave7/_w7src")

    # 5. Import 74 Combat WAVs -> /Game/Audio/Combat/Wave7 & 4 Calm Music WAVs -> /Game/Audio/Music/Wave7
    for wav in sorted(AUDIO_DIR.glob("*.wav")):
        stem = wav.stem
        if stem.startswith("MUS_WW3_"):
            if import_wav_audio(wav, "/Game/Audio/Music/Wave7", stem, looping=True):
                REPORT["audio_music"].append(stem)
        else:
            is_loop = "Loop" in stem
            if import_wav_audio(wav, "/Game/Audio/Combat/Wave7", stem, looping=is_loop):
                REPORT["audio_combat"].append(stem)

    # 6. Import 4 Rebuilt DEM Terrains & Minimaps (+ Donbas/DMZIron/Arctic terrain aliases)
    terrain_aliases = {
        "SM_WW3_Terrain_FuldaGap": ["SM_WW3_Terrain_Donbas"],
        "SM_WW3_Terrain_KoreanDMZ": ["SM_WW3_Terrain_DMZIron"],
        "SM_WW3_Terrain_AlpineMountain": ["SM_WW3_Terrain_Arctic"],
    }
    for glb in sorted(MAPS_DIR.glob("SM_WW3_Terrain_*.glb")):
        stem = glb.stem
        sm = import_glb_to_static_mesh(
            glb,
            "/Game/Maps/Terrain",
            stem,
            master_mat=None,
            override_mat=master_terrain if isinstance(master_terrain, unreal.MaterialInterface) else None,
            complex_collision=True,
        )
        if sm is not None:
            REPORT["terrains"].append(stem)
            for alias in terrain_aliases.get(stem, []):
                alias_pkg = f"/Game/Maps/Terrain/{alias}"
                if eal.does_asset_exist(alias_pkg):
                    eal.delete_asset(alias_pkg)
                if eal.duplicate_asset(f"/Game/Maps/Terrain/{stem}", alias_pkg):
                    eal.save_asset(alias_pkg, only_if_is_dirty=False)
                    REPORT["terrains"].append(alias)

    if eal.does_directory_exist("/Game/Maps/Terrain/_w7src"):
        eal.delete_directory("/Game/Maps/Terrain/_w7src")

    minimap_aliases = {
        "T_WW3_Minimap_FuldaGap": ["T_WW3_Minimap_Donbas"],
        "T_WW3_Minimap_KoreanDMZ": ["T_WW3_Minimap_DMZIron"],
        "T_WW3_Minimap_AlpineMountain": ["T_WW3_Minimap_Arctic"],
    }
    for png in sorted(MAPS_DIR.glob("T_WW3_Minimap_*.png")):
        stem = png.stem
        if import_texture_png(png, "/Game/Maps/Terrain", stem, is_ui=True):
            REPORT["minimaps"].append(stem)
            for alias in minimap_aliases.get(stem, []):
                if import_texture_png(png, "/Game/Maps/Terrain", alias, is_ui=True):
                    REPORT["minimaps"].append(alias)

    OUT_REPORT.parent.mkdir(parents=True, exist_ok=True)
    OUT_REPORT.write_text(json.dumps(REPORT, indent=2), encoding="utf-8")
    unreal.log(
        f"[Wave7Import] COMPLETE: flags={len(REPORT['flags'])} portraits={len(REPORT['portraits'])} "
        f"models={len(REPORT['models'])} audio_combat={len(REPORT['audio_combat'])} "
        f"audio_music={len(REPORT['audio_music'])} terrains={len(REPORT['terrains'])} "
        f"minimaps={len(REPORT['minimaps'])} errors={len(REPORT['errors'])}"
    )


if __name__ == "__main__":
    main()
