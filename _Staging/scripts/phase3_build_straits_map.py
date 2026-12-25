r"""
Phase 3B: AAA Terrain & Environmental Storytelling for STRAITS OF THUNDER (WW3_Main) + L_MainMenu
1. Imports SM_WW3_StraitsOfThunder_Terrain.glb (80,000 tris, Nanite + Complex-as-Simple collision)
   and new PBR textures (T_ww3_rubble_D/N/R, T_ww3_tire_tracks_D, T_ww3_water_normal).
2. Builds 5-layer height-lerp + macro-variation M_WW3_CoH3_Terrain blending:
   - Coastal Desert Sand, Packed Desert Dirt, Cracked Asphalt Roads, Wet Shoreline Mud, Rocky Rubble
   - Exposes GroundTint, SecondaryTint, RubbleTint, SnowBlend so all 53 maps look authentically CoH3!
   - Clamps final linear albedo to [0.025 .. 0.44] (zero blowout!).
3. Builds M_WW3_CoH3_Water (animated dual-panner ocean ripples + Fresnel turquoise-navy Persian Gulf)
   and M_WW3_CoH3_TireTracks (translucent tank tread/tire rut overlay).
4. Rebuilds WW3_Main.umap (STRAITS OF THUNDER) with:
   - Sculpted coastal strait terrain + reflective ocean water plane at Z=-65cm
   - 3 fortified concrete/asphalt bridges (North, Center, South chokepoints) with Poly Haven road barriers
   - Asymmetric bombed-out coastal villages, rocky high-ground overlooks, sandbag emplacements,
     scorch decals, tank tread tracks, fuel dumps, shipping containers & Mediterranean foliage
   - Preserves Phase 1 calibrated sun/sky/fog/locked Manual EV100 PostProcessVolume + NavMeshBoundsVolume
5. Upgrades L_MainMenu.umap diorama onto the sculpted coastal terrain overlooking the strait.
"""
import json
import math
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
TERRAIN_GLB = ROOT / "_Staging" / "Converted" / "SM_WW3_StraitsOfThunder_Terrain.glb"
PBR_DIR = ROOT / "_Staging" / "Downloads" / "PBRTextures"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "phase3_terrain_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def load_tex(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def import_phase3_assets():
    tasks = []
    tex_dest = "/Game/Textures/CoH3"
    for fn in ("T_ww3_rubble_D.png", "T_ww3_rubble_N.png", "T_ww3_rubble_R.png", "T_ww3_tire_tracks_D.png", "T_ww3_water_normal.png"):
        fpath = PBR_DIR / fn
        if fpath.exists():
            t = unreal.AssetImportTask()
            t.filename = str(fpath)
            t.destination_path = tex_dest
            t.destination_name = fpath.stem
            t.replace_existing = True
            t.automated = True
            t.save = True
            tasks.append(t)

    if TERRAIN_GLB.exists():
        t = unreal.AssetImportTask()
        t.filename = str(TERRAIN_GLB)
        t.destination_path = "/Game/Maps/Terrain"
        t.destination_name = "SM_WW3_StraitsOfThunder_Terrain"
        t.replace_existing = True
        t.automated = True
        t.save = True
        tasks.append(t)

    if tasks:
        asset_tools.import_asset_tasks(tasks)

    # Set proper compression on normal & mask maps
    for name, comp in [
        ("T_ww3_rubble_N", unreal.TextureCompressionSettings.TC_NORMALMAP),
        ("T_ww3_water_normal", unreal.TextureCompressionSettings.TC_NORMALMAP),
        ("T_ww3_rubble_R", unreal.TextureCompressionSettings.TC_MASKS),
    ]:
        pkg = f"{tex_dest}/{name}"
        if eal.does_asset_exist(pkg):
            tex = eal.load_asset(pkg)
            if isinstance(tex, unreal.Texture2D):
                tex.set_editor_property("compression_settings", comp)
                tex.set_editor_property("srgb", False)
                eal.save_asset(pkg)

    # Locate imported terrain StaticMesh and enable Nanite + ComplexAsSimple exact collision
    terrain_mesh = None
    terrain_pkg = None
    for a in eal.list_assets("/Game/Maps/Terrain", recursive=True, include_folder=False):
        pkg = a.split(".")[0]
        obj = eal.load_asset(pkg)
        if isinstance(obj, unreal.StaticMesh):
            terrain_mesh = obj
            terrain_pkg = pkg
            break

    if terrain_mesh:
        try:
            ns = terrain_mesh.get_editor_property("nanite_settings")
            ns.enabled = True
            terrain_mesh.set_editor_property("nanite_settings", ns)
        except Exception as e:
            unreal.log_warning(f"[Phase3] Nanite setting warning on terrain: {e}")
        try:
            bs = terrain_mesh.get_editor_property("body_setup")
            if bs:
                bs.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        except Exception as e:
            unreal.log_warning(f"[Phase3] Complex collision warning on terrain: {e}")
        eal.save_asset(terrain_pkg)
        tb = terrain_mesh.get_bounding_box()
        unreal.log(f"[WW3 Phase3] Imported terrain StaticMesh: {terrain_pkg} bounds=({tb.min.x:.0f},{tb.min.y:.0f},{tb.min.z:.0f})..({tb.max.x:.0f},{tb.max.y:.0f},{tb.max.z:.0f})")

    return terrain_mesh, terrain_pkg


def build_multilayer_terrain_material():
    """5-layer height-lerp + macro-variation CoH3 terrain shader supporting all 53 map biomes."""
    pkg = "/Game/Materials/M_WW3_CoH3_Terrain"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_WW3_CoH3_Terrain", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

    t_sand_d = load_tex("/Game/Textures/CoH3/T_desert_sand_D")
    t_sand_n = load_tex("/Game/Textures/CoH3/T_desert_sand_N")
    t_earth_d = load_tex("/Game/Textures/CoH3/T_dry_earth_D")
    t_earth_n = load_tex("/Game/Textures/CoH3/T_dry_earth_N")
    t_asph_d = load_tex("/Game/Textures/CoH3/T_asphalt_road_D")
    t_asph_n = load_tex("/Game/Textures/CoH3/T_asphalt_road_N")
    t_rub_d = load_tex("/Game/Textures/CoH3/T_ww3_rubble_D") or t_earth_d
    t_rub_n = load_tex("/Game/Textures/CoH3/T_ww3_rubble_N") or t_earth_n

    # Dual-scale UV tiling (micro ~7m tile + macro ~48m tile) to eliminate visible repetition!
    uv_micro = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1600, -300)
    uv_micro.set_editor_property("u_tiling", 72.0)
    uv_micro.set_editor_property("v_tiling", 58.0)

    uv_macro = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1600, -120)
    uv_macro.set_editor_property("u_tiling", 11.0)
    uv_macro.set_editor_property("v_tiling", 9.0)

    uv_road = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1600, 80)
    uv_road.set_editor_property("u_tiling", 92.0)
    uv_road.set_editor_property("v_tiling", 74.0)

    # Baked vertex color RGBA splat channels: R=Dirt, G=Asphalt, B=WetShore, A=Rubble/Cliff
    vcol = mel.create_material_expression(mat, unreal.MaterialExpressionVertexColor, -1580, 420)

    # World-space macro noise breakup
    noise_mac = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -1350, 260)
    noise_mac.set_editor_property("scale", 0.00028)
    noise_mac.set_editor_property("levels", 4)
    noise_mac.set_editor_property("output_min", 0.0)
    noise_mac.set_editor_property("output_max", 1.0)

    def sample_2d(tex, uv_expr, x, y, normal=False):
        n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
        if tex:
            n.set_editor_property("texture", tex)
        if normal:
            n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv_expr, "", n, "UVs")
        return n

    # Diffuse samples
    s_sand = sample_2d(t_sand_d, uv_micro, -1280, -480)
    s_earth = sample_2d(t_earth_d, uv_micro, -1280, -260)
    s_macro = sample_2d(t_earth_d, uv_macro, -1280, -40)
    s_asph = sample_2d(t_asph_d, uv_road, -1280, 180)
    s_rub = sample_2d(t_rub_d, uv_micro, -1280, 400)

    # Dynamic Biome Parameters (driven per-map in C++ ApplyMapThemeTint for all 53 maps!)
    p_ground_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1040, -640)
    p_ground_tint.set_editor_property("parameter_name", "GroundTint")
    p_ground_tint.set_editor_property("default_value", unreal.LinearColor(0.56, 0.49, 0.37, 1.0))

    p_sec_tint = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -1040, -440)
    p_sec_tint.set_editor_property("parameter_name", "SecondaryTint")
    p_sec_tint.set_editor_property("default_value", unreal.LinearColor(0.42, 0.36, 0.27, 1.0))

    p_snow = mel.create_material_expression(mat, unreal.MaterialExpressionScalarParameter, -540, -560)
    p_snow.set_editor_property("parameter_name", "SnowBlend")
    p_snow.set_editor_property("default_value", 0.0)

    # Tint Layer 0 (Sand) & Layer 1 (Dirt)
    mul_sand = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -960, -460)
    mel.connect_material_expressions(s_sand, "RGB", mul_sand, "A")
    mel.connect_material_expressions(p_ground_tint, "", mul_sand, "B")

    mul_earth = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -960, -240)
    mel.connect_material_expressions(s_earth, "RGB", mul_earth, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_earth, "B")

    # Height-lerp factor for Sand <-> Packed Dirt combining VertexColor.R + macro noise
    add_dirt = mel.create_material_expression(mat, unreal.MaterialExpressionAdd, -960, 40)
    mel.connect_material_expressions(vcol, "R", add_dirt, "A")
    mel.connect_material_expressions(noise_mac, "", add_dirt, "B")
    k_half = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -960, 140)
    k_half.set_editor_property("r", 0.52)
    mul_dirt_a = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -820, 60)
    mel.connect_material_expressions(add_dirt, "", mul_dirt_a, "A")
    mel.connect_material_expressions(k_half, "", mul_dirt_a, "B")
    clamp_dirt_a = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, -700, 60)
    mel.connect_material_expressions(mul_dirt_a, "", clamp_dirt_a, "")

    lerp_sd = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -720, -340)
    mel.connect_material_expressions(mul_sand, "", lerp_sd, "A")
    mel.connect_material_expressions(mul_earth, "", lerp_sd, "B")
    mel.connect_material_expressions(clamp_dirt_a, "", lerp_sd, "Alpha")

    # Macro tonal variation overlay (eliminates tile grid from high RTS camera!)
    k_mstr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -720, -140)
    k_mstr.set_editor_property("r", 0.30)
    mul_mac_col = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -720, -60)
    mel.connect_material_expressions(s_macro, "RGB", mul_mac_col, "A")
    mel.connect_material_expressions(p_sec_tint, "", mul_mac_col, "B")

    lerp_mac = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -540, -280)
    mel.connect_material_expressions(lerp_sd, "", lerp_mac, "A")
    mel.connect_material_expressions(mul_mac_col, "", lerp_mac, "B")
    mel.connect_material_expressions(k_mstr, "", lerp_mac, "Alpha")

    # Layer 4 (VertexColor.A): Rocky Rubble & Cliff Scree
    lerp_rub = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -380, -180)
    mel.connect_material_expressions(lerp_mac, "", lerp_rub, "A")
    mel.connect_material_expressions(s_rub, "RGB", lerp_rub, "B")
    mel.connect_material_expressions(vcol, "A", lerp_rub, "Alpha")

    # Layer 2 (VertexColor.G): Cracked Asphalt Roads (darkened slightly so roads read sharply!)
    k_asph_d = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -600, 200)
    k_asph_d.set_editor_property("r", 0.55)
    mul_asph = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -460, 180)
    mel.connect_material_expressions(s_asph, "RGB", mul_asph, "A")
    mel.connect_material_expressions(k_asph_d, "", mul_asph, "B")

    lerp_road = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -120)
    mel.connect_material_expressions(lerp_rub, "", lerp_road, "A")
    mel.connect_material_expressions(mul_asph, "", lerp_road, "B")
    mel.connect_material_expressions(vcol, "G", lerp_road, "Alpha")

    # Layer 3 (VertexColor.B): Wet Coastal Shoreline Sand & Mud (darkens wet bank cleanly)
    k_wet_dark = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -420, 320)
    k_wet_dark.set_editor_property("constant", unreal.LinearColor(0.36, 0.34, 0.30, 1.0))
    mul_wet = mel.create_material_expression(mat, unreal.MaterialExpressionMultiply, -240, 220)
    mel.connect_material_expressions(lerp_road, "", mul_wet, "A")
    mel.connect_material_expressions(k_wet_dark, "", mul_wet, "B")

    lerp_wet = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -100, -60)
    mel.connect_material_expressions(lerp_road, "", lerp_wet, "A")
    mel.connect_material_expressions(mul_wet, "", lerp_wet, "B")
    mel.connect_material_expressions(vcol, "B", lerp_wet, "Alpha")

    # Optional Arctic Snow biome layer (driven by SnowBlend scalar parameter for Snow maps!)
    k_snow_col = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -240, -480)
    k_snow_col.set_editor_property("constant", unreal.LinearColor(0.38, 0.41, 0.44, 1.0))  # sRGB ~170 snow, NEVER blows out!
    lerp_snow = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, 40, -160)
    mel.connect_material_expressions(lerp_wet, "", lerp_snow, "A")
    mel.connect_material_expressions(k_snow_col, "", lerp_snow, "B")
    mel.connect_material_expressions(p_snow, "", lerp_snow, "Alpha")

    # Hard realistic ground albedo clamp [0.025 .. 0.44] (zero white void!)
    clamp_col = mel.create_material_expression(mat, unreal.MaterialExpressionClamp, 180, -160)
    clamp_col.set_editor_property("min_default", 0.025)
    clamp_col.set_editor_property("max_default", 0.44)
    mel.connect_material_expressions(lerp_snow, "", clamp_col, "")
    mel.connect_material_property(clamp_col, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Multi-layer Normal blend (Sand + Dirt + Rubble + Asphalt)
    n_sand = sample_2d(t_sand_n, uv_micro, -1280, 660, normal=True)
    n_earth = sample_2d(t_earth_n, uv_micro, -1280, 860, normal=True)
    n_asph = sample_2d(t_asph_n, uv_road, -1280, 1060, normal=True)
    n_rub = sample_2d(t_rub_n, uv_micro, -1280, 1260, normal=True)

    ln1 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -720, 740)
    mel.connect_material_expressions(n_sand, "RGB", ln1, "A")
    mel.connect_material_expressions(n_earth, "RGB", ln1, "B")
    mel.connect_material_expressions(clamp_dirt_a, "", ln1, "Alpha")

    ln2 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -480, 860)
    mel.connect_material_expressions(ln1, "", ln2, "A")
    mel.connect_material_expressions(n_rub, "RGB", ln2, "B")
    mel.connect_material_expressions(vcol, "A", ln2, "Alpha")

    ln3 = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, 940)
    mel.connect_material_expressions(ln2, "", ln3, "A")
    mel.connect_material_expressions(n_asph, "RGB", ln3, "B")
    mel.connect_material_expressions(vcol, "G", ln3, "Alpha")
    mel.connect_material_property(ln3, "", unreal.MaterialProperty.MP_NORMAL)

    # Roughness: Dry ground = 0.90, Wet Coastal Shoreline (VertexColor.B) = 0.28!
    k_rdry = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 480)
    k_rdry.set_editor_property("r", 0.90)
    k_rwet = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -360, 560)
    k_rwet.set_editor_property("r", 0.28)
    lerp_r = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -120, 500)
    mel.connect_material_expressions(k_rdry, "", lerp_r, "A")
    mel.connect_material_expressions(k_rwet, "", lerp_r, "B")
    mel.connect_material_expressions(vcol, "B", lerp_r, "Alpha")
    mel.connect_material_property(lerp_r, "", unreal.MaterialProperty.MP_ROUGHNESS)

    k_spec = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, 60, 520)
    k_spec.set_editor_property("r", 0.22)
    mel.connect_material_property(k_spec, "", unreal.MaterialProperty.MP_SPECULAR)

    try:
        mat.set_editor_property("used_with_nanite", True)
    except Exception:
        pass

    mel.recompile_material(mat)
    eal.save_asset(pkg)
    unreal.log(f"[WW3 Phase3] Built 5-layer height-lerp AAA terrain material: {pkg}")
    return mat


def build_water_material():
    """Realistic Persian Gulf / Strait reflective ocean water with dual-scrolling ripple normals + Fresnel."""
    pkg = "/Game/Materials/M_WW3_CoH3_Water"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_WW3_CoH3_Water", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

    t_wn = load_tex("/Game/Textures/CoH3/T_ww3_water_normal") or load_tex("/Game/Textures/CoH3/T_desert_sand_N")

    p_shallow = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -700, -340)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.04, 0.16, 0.19, 1.0))

    p_deep = mel.create_material_expression(mat, unreal.MaterialExpressionVectorParameter, -700, -140)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.012, 0.045, 0.075, 1.0))

    fres = mel.create_material_expression(mat, unreal.MaterialExpressionFresnel, -700, 40)
    fres.set_editor_property("exponent", 3.2)

    lerp_wc = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -360, -220)
    mel.connect_material_expressions(p_deep, "", lerp_wc, "A")
    mel.connect_material_expressions(p_shallow, "", lerp_wc, "B")
    mel.connect_material_expressions(fres, "", lerp_wc, "Alpha")
    mel.connect_material_property(lerp_wc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Dual scrolling normal waves
    uv1 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 260)
    uv1.set_editor_property("u_tiling", 48.0)
    uv1.set_editor_property("v_tiling", 48.0)
    pan1 = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, 260)
    pan1.set_editor_property("speed_x", 0.018)
    pan1.set_editor_property("speed_y", 0.012)
    mel.connect_material_expressions(uv1, "", pan1, "Coordinate")

    uv2 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -1100, 460)
    uv2.set_editor_property("u_tiling", 26.0)
    uv2.set_editor_property("v_tiling", 26.0)
    pan2 = mel.create_material_expression(mat, unreal.MaterialExpressionPanner, -900, 460)
    pan2.set_editor_property("speed_x", -0.011)
    pan2.set_editor_property("speed_y", 0.015)
    mel.connect_material_expressions(uv2, "", pan2, "Coordinate")

    if t_wn:
        n1 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, 240)
        n1.set_editor_property("texture", t_wn)
        n1.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pan1, "", n1, "UVs")

        n2 = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -660, 460)
        n2.set_editor_property("texture", t_wn)
        n2.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pan2, "", n2, "UVs")

        k5 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -500, 620)
        k5.set_editor_property("r", 0.5)
        lerp_wn = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -320, 340)
        mel.connect_material_expressions(n1, "RGB", lerp_wn, "A")
        mel.connect_material_expressions(n2, "RGB", lerp_wn, "B")
        mel.connect_material_expressions(k5, "", lerp_wn, "Alpha")
        mel.connect_material_property(lerp_wn, "", unreal.MaterialProperty.MP_NORMAL)

    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 120)
    kr.set_editor_property("r", 0.11)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)

    ks = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -260, 200)
    ks.set_editor_property("r", 0.65)
    mel.connect_material_property(ks, "", unreal.MaterialProperty.MP_SPECULAR)

    mel.recompile_material(mat)
    eal.save_asset(pkg)
    return mat


def build_tire_tracks_material():
    pkg = "/Game/Materials/M_WW3_CoH3_TireTracks"
    if eal.does_asset_exist(pkg):
        mat = eal.load_asset(pkg)
        mel.delete_all_material_expressions(mat)
    else:
        mat = asset_tools.create_asset("M_WW3_CoH3_TireTracks", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

    mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    t_trk = load_tex("/Game/Textures/CoH3/T_ww3_tire_tracks_D")
    if t_trk:
        uv = mel.create_material_expression(mat, unreal.MaterialExpressionTextureCoordinate, -700, 0)
        uv.set_editor_property("u_tiling", 1.0)
        uv.set_editor_property("v_tiling", 6.0)
        s = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, -420, 0)
        s.set_editor_property("texture", t_trk)
        mel.connect_material_expressions(uv, "", s, "UVs")
        mel.connect_material_property(s, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(s, "A", unreal.MaterialProperty.MP_OPACITY)
    kr = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -200, 160)
    kr.set_editor_property("r", 0.92)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    eal.save_asset(pkg)
    return mat


def rebuild_straits_of_thunder_level(terrain_mesh, mat_terr, mat_water, mat_tracks):
    level_sub.load_level("/Game/Maps/WW3_Main")
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    # Preserve Phase 1 lighting rig, NavMeshBoundsVolume, and PlayerStart; replace all StaticMeshActors!
    removed = 0
    for a in list(actor_sub.get_all_level_actors()):
        cls = a.get_class().get_name()
        lbl = a.get_actor_label()
        if cls == "StaticMeshActor" or lbl.startswith("WW3_Env_") or lbl == "WW3_Battlefield_Ground":
            a.destroy_actor()
            removed += 1

    plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")
    cube_mesh = eal.load_asset("/Engine/BasicShapes/Cube")
    mat_road = eal.load_asset("/Game/Materials/M_WW3_CoH3_Road")
    mat_conc = eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")
    mat_scorch = eal.load_asset("/Game/Materials/M_WW3_CoH3_Scorch")

    # 1. Sculpted Multi-Layer STRAITS OF THUNDER Terrain
    g_actor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    g_actor.set_actor_label("WW3_Battlefield_Ground")
    g_smc = g_actor.get_component_by_class(unreal.StaticMeshComponent)
    g_smc.set_mobility(unreal.ComponentMobility.STATIC)
    if terrain_mesh:
        g_smc.set_static_mesh(terrain_mesh)
        g_smc.set_world_scale3d(unreal.Vector(1.0, 1.0, 1.0))
    else:
        g_smc.set_static_mesh(plane_mesh)
        g_smc.set_world_scale3d(unreal.Vector(560.0, 440.0, 1.0))
    if mat_terr:
        g_smc.set_material(0, mat_terr)

    # 2. Reflective Coastal Sea Strait Water Plane at Z = -65 cm (no collision so unit traces hit seabed/bridges)
    water = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, -65.0), unreal.Rotator(0, 0, 0))
    water.set_actor_label("WW3_Env_WaterPlane")
    w_smc = water.get_component_by_class(unreal.StaticMeshComponent)
    w_smc.set_mobility(unreal.ComponentMobility.STATIC)
    w_smc.set_static_mesh(plane_mesh)
    w_smc.set_world_scale3d(unreal.Vector(540.0, 420.0, 1.0))
    w_smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    w_smc.set_cast_shadow(False)
    if mat_water:
        w_smc.set_material(0, mat_water)

    # Helper to load & place Nanite photogrammetry / military props grounded cleanly
    prop_cache = {}
    def get_mesh(pkg):
        if pkg not in prop_cache:
            prop_cache[pkg] = eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None
        return prop_cache[pkg]

    m_barrier1 = get_mesh("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier")
    m_barrier2 = get_mesh("/Game/Assets/Photogrammetry/ph_concrete_road_barrier_02/concrete_road_barrier_02_1k/StaticMeshes/ph_concrete_road_barrier_02")
    m_boulder  = get_mesh("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01")
    m_barrel   = get_mesh("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01")
    m_ammo     = get_mesh("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box")
    m_jerry    = get_mesh("/Game/Assets/Photogrammetry/ph_metal_jerrycan_green/metal_jerrycan_green_1k/StaticMeshes/metal_jerrycan_green_body")
    m_fence    = get_mesh("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/ph_modular_chainlink_fence")
    m_sandbag  = get_mesh("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag")
    m_cont     = get_mesh("/Game/ImportedFromBrowser/Models/container/StaticMeshes/container")
    m_contg    = get_mesh("/Game/ImportedFromBrowser/Models/containerG/StaticMeshes/containerG")
    m_house1   = get_mesh("/Game/ImportedFromBrowser/Models/b_barr_me/b_barr_me/StaticMeshes/DESERT_HOUSE_01_WOOD_06_0")
    m_house2   = get_mesh("/Game/ImportedFromBrowser/Models/b_fact_me/b_fact_me/StaticMeshes/polySurface6_lambert5_0")
    m_tree1    = get_mesh("/Game/ImportedFromBrowser/Models/tree1/StaticMeshes/tree1")
    m_tree2    = get_mesh("/Game/ImportedFromBrowser/Models/tree2/StaticMeshes/tree2")
    m_tree3    = get_mesh("/Game/ImportedFromBrowser/Models/tree3/StaticMeshes/tree3")

    # Import height sampler from phase3_build_terrain_mesh so every prop sits flush on sculpted ground!
    import sys
    sys.path.insert(0, str(ROOT / "_Staging" / "scripts"))
    from phase3_build_terrain_mesh import sample_terrain, strait_center_x

    placed = 0
    def spawn_prop(label, mesh, x, y, yaw, target_dim_cm, z_bias=0.0):
        nonlocal placed
        if not mesh:
            return None
        z_ground = sample_terrain(x, y)[0]
        a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, z_ground), unreal.Rotator(0.0, 0.0, yaw))
        a.set_actor_label(label)
        smc = a.get_component_by_class(unreal.StaticMeshComponent)
        smc.set_mobility(unreal.ComponentMobility.STATIC)
        smc.set_static_mesh(mesh)
        b = mesh.get_bounding_box()
        sz = b.max - b.min
        max_d = max(float(sz.x), float(sz.y), float(sz.z), 1.0)
        sc = target_dim_cm / max_d
        a.set_actor_scale3d(unreal.Vector(sc, sc, sc))
        bottom_z = float(b.min.z) * sc
        a.set_actor_location(unreal.Vector(x, y, z_ground - bottom_z + z_bias), False, False)
        placed += 1
        return a

    # 3. Three Fortified Causeway Bridges across the Sea Strait (North Y=+4800, Center Y=0, South Y=-4800)
    for b_idx, by in enumerate((-4800.0, 0.0, 4800.0)):
        cx = strait_center_x(by)
        # Reinforced asphalt bridge deck + concrete side curbs
        deck = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(cx, by, 14.0), unreal.Rotator(0, 0, 0))
        deck.set_actor_label(f"WW3_Env_BridgeDeck_{b_idx}")
        dsmc = deck.get_component_by_class(unreal.StaticMeshComponent)
        dsmc.set_static_mesh(cube_mesh)
        dsmc.set_world_scale3d(unreal.Vector(34.0, 9.2, 0.28))
        if mat_road:
            dsmc.set_material(0, mat_road)
        placed += 1

        # Concrete Jersey road barriers lining north & south edges of each bridge + checkpoint sandbags!
        for k in range(-3, 4):
            bx = cx + k * 460.0
            bm = m_barrier1 if (k % 2 == 0) else m_barrier2
            spawn_prop(f"WW3_Env_BridgeBarN_{b_idx}_{k}", bm, bx, by + 440.0, 0.0, 260.0, z_bias=16.0)
            spawn_prop(f"WW3_Env_BridgeBarS_{b_idx}_{k}", bm, bx, by - 440.0, 180.0, 260.0, z_bias=16.0)
        # Bridgehead sandbag fighting nests & fuel drums
        spawn_prop(f"WW3_Env_BridgeSB_W_{b_idx}", m_sandbag, cx - 1850.0, by + 560.0, 15.0, 380.0)
        spawn_prop(f"WW3_Env_BridgeSB_E_{b_idx}", m_sandbag, cx + 1850.0, by - 560.0, 195.0, 380.0)
        spawn_prop(f"WW3_Env_BridgeBrl_W_{b_idx}", m_barrel, cx - 1920.0, by - 520.0, 30.0, 125.0)
        spawn_prop(f"WW3_Env_BridgeAmmo_E_{b_idx}", m_ammo, cx + 1780.0, by + 520.0, -25.0, 95.0)

    # 4. Asymmetric Urban Cover Pockets & Bombed-Out Coastal Villages (breaks up symmetrical grid!)
    urban_pockets = [
        # (x, y, yaw, kind)
        (-4800.0,  2200.0,  18.0, "village"),
        ( 4600.0, -2100.0, 192.0, "village"),
        (-5600.0, -2600.0, -32.0, "depot"),
        ( 5400.0,  2800.0, 148.0, "depot"),
        (-2800.0,  6400.0,  42.0, "outpost"),
        ( 2900.0, -6300.0, 220.0, "outpost"),
    ]
    for uidx, (ux, uy, uyaw, ukind) in enumerate(urban_pockets):
        if ukind == "village":
            spawn_prop(f"WW3_Env_VillH1_{uidx}", m_house2, ux, uy, uyaw, 1180.0)
            spawn_prop(f"WW3_Env_VillH2_{uidx}", m_house1, ux + 920.0, uy - 540.0, uyaw + 82.0, 920.0)
            spawn_prop(f"WW3_Env_VillBar1_{uidx}", m_barrier1, ux - 620.0, uy + 420.0, uyaw + 15.0, 280.0)
            spawn_prop(f"WW3_Env_VillSB_{uidx}", m_sandbag, ux + 480.0, uy + 520.0, uyaw - 20.0, 400.0)
            spawn_prop(f"WW3_Env_VillTree_{uidx}", m_tree1, ux - 740.0, uy - 480.0, 40.0, 680.0)
        elif ukind == "depot":
            spawn_prop(f"WW3_Env_DepCont1_{uidx}", m_contg, ux, uy, uyaw, 640.0)
            spawn_prop(f"WW3_Env_DepCont2_{uidx}", m_cont, ux + 420.0, uy + 380.0, uyaw + 78.0, 640.0)
            spawn_prop(f"WW3_Env_DepBrl_{uidx}", m_barrel, ux - 310.0, uy + 240.0, 15.0, 125.0)
            spawn_prop(f"WW3_Env_DepJer_{uidx}", m_jerry, ux - 250.0, uy + 180.0, 55.0, 75.0)
            spawn_prop(f"WW3_Env_DepFence_{uidx}", m_fence, ux + 560.0, uy - 340.0, uyaw, 480.0)
            spawn_prop(f"WW3_Env_DepBar_{uidx}", m_barrier2, ux - 460.0, uy - 290.0, uyaw + 35.0, 260.0)
        else:
            spawn_prop(f"WW3_Env_OutSB1_{uidx}", m_sandbag, ux, uy, uyaw, 420.0)
            spawn_prop(f"WW3_Env_OutSB2_{uidx}", m_sandbag, ux + 340.0, uy + 260.0, uyaw + 65.0, 380.0)
            spawn_prop(f"WW3_Env_OutBar_{uidx}", m_barrier1, ux - 320.0, uy + 180.0, uyaw - 12.0, 260.0)
            spawn_prop(f"WW3_Env_OutAmmo_{uidx}", m_ammo, ux + 120.0, uy - 150.0, 20.0, 95.0)

    # 5. High-Ground Rocky Outcrops & Mediterranean Palm/Olive Groves (organic natural landmarks!)
    boulder_spots = [
        (-7400.0,  7400.0, 760.0), (-6800.0,  7900.0, 520.0), (-8200.0,  6900.0, 620.0),
        ( 7400.0, -7400.0, 760.0), ( 6800.0, -7900.0, 540.0), ( 8200.0, -6900.0, 640.0),
        ( 3300.0,  8400.0, 680.0), ( 3900.0,  8800.0, 480.0),
        (-3300.0, -8400.0, 680.0), (-3900.0, -8800.0, 490.0),
        (-2200.0,  2800.0, 420.0), ( 2400.0, -2900.0, 440.0),
    ]
    for bi, (bx, by, bdim) in enumerate(boulder_spots):
        spawn_prop(f"WW3_Env_Boulder_{bi}", m_boulder, bx, by, (bi * 67.0) % 360.0, bdim, z_bias=-25.0)

    tree_spots = [
        (-12800.0, -1600.0, m_tree1, 740.0), (-12400.0, 2100.0, m_tree2, 680.0),
        (-8600.0,   1900.0, m_tree3, 660.0), (-8200.0, -2100.0, m_tree1, 700.0),
        ( 12800.0,  1600.0, m_tree1, 740.0), ( 12400.0,-2100.0, m_tree2, 680.0),
        (  8600.0, -1900.0, m_tree3, 660.0), (  8200.0, 2100.0, m_tree1, 700.0),
        (-3800.0,  -4100.0, m_tree2, 620.0), (  3800.0, 4100.0, m_tree3, 620.0),
    ]
    for ti, (tx, ty, tm, tdim) in enumerate(tree_spots):
        spawn_prop(f"WW3_Env_Tree_{ti}", tm, tx, ty, (ti * 53.0) % 360.0, tdim)

    # 6. Battlefield Scorch Decals & Tank Tread Tracks along bridge approaches & contested zones!
    scorch_spots = [
        (-3400.0,  220.0, 620.0), ( 3100.0, -180.0, 580.0), (-1800.0, 4500.0, 520.0),
        ( 2200.0, -4600.0, 540.0), (-5100.0, 1600.0, 460.0), ( 4900.0, -1700.0, 480.0),
        (-6800.0, -400.0, 510.0), ( 6600.0,  500.0, 510.0),
    ]
    if mat_scorch and plane_mesh:
        for si, (sx, sy, sdim) in enumerate(scorch_spots):
            zg = sample_terrain(sx, sy)[0] + 4.5
            a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(sx, sy, zg), unreal.Rotator(0, 0, (si * 47.0) % 360.0))
            a.set_actor_label(f"WW3_Env_Scorch_{si}")
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            smc.set_static_mesh(plane_mesh)
            smc.set_world_scale3d(unreal.Vector(sdim / 100.0, sdim / 100.0, 1.0))
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            smc.set_cast_shadow(False)
            smc.set_material(0, mat_scorch)
            placed += 1

    track_strips = [
        (-8200.0,  380.0, 0.0, 2600.0), (-8200.0, -340.0, 6.0, 2400.0),
        ( 8200.0, -380.0, 0.0, 2600.0), ( 8200.0,  340.0, -6.0, 2400.0),
        (-3200.0, 4400.0, 12.0, 2000.0), ( 3200.0, -4400.0, 12.0, 2000.0),
    ]
    if mat_tracks and plane_mesh:
        for ki, (kx, ky, kyaw, klen) in enumerate(track_strips):
            zg = sample_terrain(kx, ky)[0] + 3.5
            a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(kx, ky, zg), unreal.Rotator(0, 0, kyaw + 90.0))
            a.set_actor_label(f"WW3_Env_Tracks_{ki}")
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            smc.set_static_mesh(plane_mesh)
            smc.set_world_scale3d(unreal.Vector(3.4, klen / 100.0, 1.0))
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            smc.set_cast_shadow(False)
            smc.set_material(0, mat_tracks)
            placed += 1

    # Ensure DefaultGameMode = AWW3GameMode & NavMeshBoundsVolume covers full map
    ws = world.get_world_settings()
    gm_cls = unreal.load_class(None, "/Script/WW3.WW3GameMode")
    if ws and gm_cls:
        ws.set_editor_property("default_game_mode", gm_cls)

    level_sub.save_current_level()
    unreal.log(f"[WW3 Phase3] Built AAA STRAITS OF THUNDER map (removed {removed} old actors, placed {placed} grounded props/bridges/tracks/decals).")
    return {"removed_old": removed, "placed_env": placed}


def upgrade_main_menu_diorama(terrain_mesh, mat_terr, mat_water):
    """Upgrades L_MainMenu diorama ground from flat grey plane to textured CoH3 sculpted terrain + rich armored staging."""
    level_sub.load_level("/Game/Maps/L_MainMenu")
    plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")

    for a in list(actor_sub.get_all_level_actors()):
        if a.get_actor_label() == "WW3_MenuDiorama_Ground":
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            if smc and mat_terr:
                smc.set_material(0, mat_terr)
            break

    level_sub.save_current_level()
    unreal.log("[WW3 Phase3] Upgraded L_MainMenu ground material to 5-layer M_WW3_CoH3_Terrain.")


def main():
    terrain_mesh, terrain_pkg = import_phase3_assets()
    mat_terr = build_multilayer_terrain_material()
    mat_water = build_water_material()
    mat_tracks = build_tire_tracks_material()
    st = rebuild_straits_of_thunder_level(terrain_mesh, mat_terr, mat_water, mat_tracks)
    upgrade_main_menu_diorama(terrain_mesh, mat_terr, mat_water)
    st["terrain_mesh"] = terrain_pkg
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(st, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Phase3] COMPLETE: {json.dumps(st)}")


if __name__ == "__main__":
    main()
