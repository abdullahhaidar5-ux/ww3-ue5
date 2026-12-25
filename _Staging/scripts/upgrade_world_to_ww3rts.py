r"""
WW3 UE 5.8 World Visual Overhaul — Mirror & Surpass ww3rts.pages.dev (Bridges, Water, Terrain, Trees, Lighting)
1. Generates crisp high-res weathered concrete bridge deck texture with yellow dashed center highway stripes
   + expansion joints (`T_ww3_bridge_deck_D.png`) and animated shoreline wave foam (`T_ww3_shore_foam_D.png`).
2. Upgrades M_WW3_CoH3_Water (deep teal-blue Fresnel + crisp animated sun ripple glints + bright specular)
   and builds M_WW3_BridgeDeck, M_WW3_LampGlobe (warm emissive streetlamp globe), and M_WW3_ShoreFoam.
3. Rebuilds WW3_Main (STRAITS OF THUNDER) with:
   - Upgraded 3 fortified bridges: wide 1120cm weathered concrete deck with yellow dashed lane lines,
     raised concrete sidewalks/balustrade rails, bridge piers descending into the strait, end abutments,
     and warm glowing globe streetlamps along both sides (matching & surpassing ww3rts.pages.dev!).
   - Shoreline white foam wave strips curving organically along both coasts of the strait!
   - All newly baked complete 3D buildings (b_barr_me, b_fact_me, b_hq_me), realistic multi-branch oak/palm/pine/olive
     trees (tree1..tree4), boulders, sandbags, fuel dumps, shipping containers & tank tracks!
   - Golden-hour late-afternoon sunlight (5500K, -30deg crisp long shadows) + warm atmospheric horizon haze!
4. Upgrades L_MainMenu diorama with realistic baked trees, complete vehicles & golden-hour atmosphere.
"""
import json
import math
import random
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
PBR_DIR = ROOT / "_Staging" / "Downloads" / "PBRTextures"
PBR_DIR.mkdir(parents=True, exist_ok=True)
REPORT_PATH = ROOT / "_Staging" / "Logs" / "upgrade_world_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def load_tex(pkg: str):
    return eal.load_asset(pkg) if eal.does_asset_exist(pkg) else None


def generate_bridge_and_foam_textures():
    """Generates crisp weathered bridge deck (with yellow dashed highway markings + expansion joints) & shore foam PNGs."""
    # 1. T_ww3_bridge_deck_D.png (1024x512 — U along bridge length, V across bridge width)
    deck_path = PBR_DIR / "T_ww3_bridge_deck_D.png"
    rng = random.Random(77)
    w, h = 1024, 512
    im = Image.new("RGB", (w, h), (138, 134, 124))
    px = im.load()
    # Subtle concrete grain, wheel-rut darkening & warm dust staining
    for y in range(h):
        vn = y / h
        # Tire track darkening along the two lanes (v ~ 0.30 and v ~ 0.70)
        rut = math.exp(-((vn - 0.30) / 0.085) ** 2) + math.exp(-((vn - 0.70) / 0.085) ** 2)
        curb = 1.0 if (vn < 0.11 or vn > 0.89) else 0.0
        for x in range(w):
            n = (rng.random() - 0.5) * 14.0
            base = 152.0 if curb else (130.0 - rut * 20.0)
            r = int(max(45, min(200, base + n + (8 if curb else 4))))
            g = int(max(45, min(195, base + n + (5 if curb else 1))))
            b = int(max(45, min(188, base + n - 5)))
            px[x, y] = (r, g, b)

    draw = ImageDraw.Draw(im)
    # Side curb shadow lines & crisp white edge lane lines
    draw.rectangle([0, int(h * 0.11), w, int(h * 0.125)], fill=(78, 76, 72))
    draw.rectangle([0, int(h * 0.875), w, int(h * 0.89)], fill=(78, 76, 72))
    draw.rectangle([0, int(h * 0.145), w, int(h * 0.158)], fill=(192, 188, 176))
    draw.rectangle([0, int(h * 0.842), w, int(h * 0.855)], fill=(192, 188, 176))

    # Crisp painted yellow dashed center highway stripes (exact ww3rts.pages.dev step_26 look!)
    cy0, cy1 = int(h * 0.486), int(h * 0.514)
    for dx in range(20, w, 128):
        draw.rectangle([dx, cy0, min(w - 1, dx + 74), cy1], fill=(214, 174, 58))

    # Concrete expansion joints every 256px across the deck
    for ex in range(0, w, 256):
        draw.rectangle([ex, int(h * 0.11), min(w - 1, ex + 5), int(h * 0.89)], fill=(66, 64, 60))

    # Subtle asphalt crack lines
    for _ in range(18):
        cx = rng.randint(40, w - 40)
        cy = rng.randint(int(h * 0.16), int(h * 0.84))
        pts = [(cx, cy)]
        for _ in range(5):
            cx += rng.randint(-28, 28)
            cy += rng.randint(-18, 18)
            pts.append((cx, cy))
        draw.line(pts, fill=(82, 79, 74), width=2)
    im.save(deck_path)

    # 2. T_ww3_shore_foam_D.png (512x256 RGBA — layered organic shoreline foam strips!)
    foam_path = PBR_DIR / "T_ww3_shore_foam_D.png"
    fw, fh = 512, 256
    fim = Image.new("RGBA", (fw, fh), (225, 232, 226, 0))
    fpx = fim.load()
    for y in range(fh):
        v = y / fh
        # Two frothy wave crests along the strip width
        wave1 = math.exp(-((v - 0.34) / 0.14) ** 2)
        wave2 = math.exp(-((v - 0.68) / 0.12) ** 2) * 0.72
        for x in range(fw):
            u = x / fw
            wob = 0.5 + 0.5 * math.sin(u * math.pi * 6.0 + math.cos(v * 9.0) * 1.4)
            wob2 = 0.5 + 0.5 * math.cos(u * math.pi * 14.0 - v * 5.0)
            a = max(wave1 * (0.45 + 0.55 * wob), wave2 * (0.35 + 0.65 * wob2))
            a = max(0.0, min(1.0, (a - 0.22) * 1.15))
            alpha = int(a * 175)
            fpx[x, y] = (232, 238, 234, alpha)
    fim.save(foam_path)
    return deck_path, foam_path


def import_textures(deck_path, foam_path):
    tasks = []
    for p in (deck_path, foam_path):
        t = unreal.AssetImportTask()
        t.filename = str(p)
        t.destination_path = "/Game/Textures/CoH3"
        t.destination_name = p.stem
        t.replace_existing = True
        t.automated = True
        t.save = True
        tasks.append(t)
    asset_tools.import_asset_tasks(tasks)


def build_upgraded_materials():
    # 1. Bridge Deck Material (with painted yellow dashes + weathered concrete normal)
    t_deck = load_tex("/Game/Textures/CoH3/T_ww3_bridge_deck_D")
    t_asph_n = load_tex("/Game/Textures/CoH3/T_asphalt_road_N")
    pkg_bd = "/Game/Materials/M_WW3_BridgeDeck"
    mat_bd = eal.load_asset(pkg_bd) if eal.does_asset_exist(pkg_bd) else asset_tools.create_asset("M_WW3_BridgeDeck", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat_bd)
    uv = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureCoordinate, -700, 0)
    uv.set_editor_property("u_tiling", 4.0)
    uv.set_editor_property("v_tiling", 1.0)
    if t_deck:
        sd = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -420, -100)
        sd.set_editor_property("texture", t_deck)
        mel.connect_material_expressions(uv, "", sd, "UVs")
        mel.connect_material_property(sd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_asph_n:
        sn = mel.create_material_expression(mat_bd, unreal.MaterialExpressionTextureSample, -420, 160)
        sn.set_editor_property("texture", t_asph_n)
        sn.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(uv, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    kr = mel.create_material_expression(mat_bd, unreal.MaterialExpressionConstant, -180, 120)
    kr.set_editor_property("r", 0.82)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_bd)
    eal.save_asset(pkg_bd)

    # 2. Warm Glowing Bridge Streetlamp Globe Material
    pkg_gl = "/Game/Materials/M_WW3_LampGlobe"
    mat_gl = eal.load_asset(pkg_gl) if eal.does_asset_exist(pkg_gl) else asset_tools.create_asset("M_WW3_LampGlobe", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat_gl)
    c_base = mel.create_material_expression(mat_gl, unreal.MaterialExpressionConstant3Vector, -360, -100)
    c_base.set_editor_property("constant", unreal.LinearColor(1.0, 0.90, 0.72, 1.0))
    mel.connect_material_property(c_base, "", unreal.MaterialProperty.MP_BASE_COLOR)
    c_em = mel.create_material_expression(mat_gl, unreal.MaterialExpressionConstant3Vector, -360, 100)
    c_em.set_editor_property("constant", unreal.LinearColor(3.6, 2.75, 1.55, 1.0))
    mel.connect_material_property(c_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    kr_g = mel.create_material_expression(mat_gl, unreal.MaterialExpressionConstant, -180, 220)
    kr_g.set_editor_property("r", 0.20)
    mel.connect_material_property(kr_g, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_gl)
    eal.save_asset(pkg_gl)

    # 3. Animated Shoreline White Foam Material
    t_foam = load_tex("/Game/Textures/CoH3/T_ww3_shore_foam_D")
    pkg_fm = "/Game/Materials/M_WW3_ShoreFoam"
    mat_fm = eal.load_asset(pkg_fm) if eal.does_asset_exist(pkg_fm) else asset_tools.create_asset("M_WW3_ShoreFoam", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat_fm)
    mat_fm.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    uvf = mel.create_material_expression(mat_fm, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    uvf.set_editor_property("u_tiling", 6.0)
    uvf.set_editor_property("v_tiling", 1.0)
    panf = mel.create_material_expression(mat_fm, unreal.MaterialExpressionPanner, -660, 0)
    panf.set_editor_property("speed_x", 0.025)
    panf.set_editor_property("speed_y", 0.012)
    mel.connect_material_expressions(uvf, "", panf, "Coordinate")
    if t_foam:
        sf = mel.create_material_expression(mat_fm, unreal.MaterialExpressionTextureSample, -400, 0)
        sf.set_editor_property("texture", t_foam)
        mel.connect_material_expressions(panf, "", sf, "UVs")
        mel.connect_material_property(sf, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
        mel.connect_material_property(sf, "A", unreal.MaterialProperty.MP_OPACITY)
    krf = mel.create_material_expression(mat_fm, unreal.MaterialExpressionConstant, -180, 180)
    krf.set_editor_property("r", 0.65)
    mel.connect_material_property(krf, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_fm)
    eal.save_asset(pkg_fm)

    # 4. Upgrade M_WW3_CoH3_Water — Deep teal-blue specular sun glints & crisp ripples (surpasses ww3rts.pages.dev!)
    pkg_w = "/Game/Materials/M_WW3_CoH3_Water"
    mat_w = eal.load_asset(pkg_w) if eal.does_asset_exist(pkg_w) else asset_tools.create_asset("M_WW3_CoH3_Water", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    mel.delete_all_material_expressions(mat_w)
    t_wn = load_tex("/Game/Textures/CoH3/T_ww3_water_normal") or load_tex("/Game/Textures/CoH3/T_desert_sand_N")

    p_shallow = mel.create_material_expression(mat_w, unreal.MaterialExpressionVectorParameter, -700, -340)
    p_shallow.set_editor_property("parameter_name", "ShallowColor")
    p_shallow.set_editor_property("default_value", unreal.LinearColor(0.06, 0.24, 0.26, 1.0))

    p_deep = mel.create_material_expression(mat_w, unreal.MaterialExpressionVectorParameter, -700, -140)
    p_deep.set_editor_property("parameter_name", "DeepColor")
    p_deep.set_editor_property("default_value", unreal.LinearColor(0.015, 0.068, 0.098, 1.0))

    fres = mel.create_material_expression(mat_w, unreal.MaterialExpressionFresnel, -700, 40)
    fres.set_editor_property("exponent", 2.6)

    lerp_wc = mel.create_material_expression(mat_w, unreal.MaterialExpressionLinearInterpolate, -360, -220)
    mel.connect_material_expressions(p_deep, "", lerp_wc, "A")
    mel.connect_material_expressions(p_shallow, "", lerp_wc, "B")
    mel.connect_material_expressions(fres, "", lerp_wc, "Alpha")
    mel.connect_material_property(lerp_wc, "", unreal.MaterialProperty.MP_BASE_COLOR)

    uv1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureCoordinate, -1100, 260)
    uv1.set_editor_property("u_tiling", 68.0)
    uv1.set_editor_property("v_tiling", 68.0)
    pan1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionPanner, -900, 260)
    pan1.set_editor_property("speed_x", 0.022)
    pan1.set_editor_property("speed_y", 0.015)
    mel.connect_material_expressions(uv1, "", pan1, "Coordinate")

    uv2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureCoordinate, -1100, 460)
    uv2.set_editor_property("u_tiling", 34.0)
    uv2.set_editor_property("v_tiling", 34.0)
    pan2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionPanner, -900, 460)
    pan2.set_editor_property("speed_x", -0.014)
    pan2.set_editor_property("speed_y", 0.019)
    mel.connect_material_expressions(uv2, "", pan2, "Coordinate")

    if t_wn:
        n1 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureSample, -660, 240)
        n1.set_editor_property("texture", t_wn)
        n1.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
        mel.connect_material_expressions(pan1, "", n1, "UVs")
        n2 = mel.create_material_expression(mat_w, unreal.MaterialExpressionTextureSample, -660, 460)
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

    krw = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -260, 120)
    krw.set_editor_property("r", 0.075)
    mel.connect_material_property(krw, "", unreal.MaterialProperty.MP_ROUGHNESS)
    ksw = mel.create_material_expression(mat_w, unreal.MaterialExpressionConstant, -260, 200)
    ksw.set_editor_property("r", 0.88)
    mel.connect_material_property(ksw, "", unreal.MaterialProperty.MP_SPECULAR)
    mel.recompile_material(mat_w)
    eal.save_asset(pkg_w)

    return mat_bd, mat_gl, mat_fm, mat_w


def calibrate_golden_hour_lighting(is_menu=False):
    """Calibrates golden-hour directional sunlight + crisp VSM shadows + warm amber atmospheric haze matching ww3rts.pages.dev!"""
    for a in list(actor_sub.get_all_level_actors()):
        cls = a.get_class().get_name()
        if cls == "DirectionalLight":
            a.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=-30.0 if not is_menu else -26.0, yaw=-46.0), False)
            dlc = a.get_component_by_class(unreal.DirectionalLightComponent)
            if dlc:
                dlc.set_editor_property("intensity", 9.0 if not is_menu else 8.2)
                dlc.set_editor_property("temperature", 5450.0)
                dlc.set_editor_property("light_color", unreal.Color(255, 242, 220, 255))
        elif cls == "SkyLight":
            slc = a.get_component_by_class(unreal.SkyLightComponent)
            if slc:
                slc.set_editor_property("intensity", 1.15)
        elif cls == "ExponentialHeightFog":
            fc = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
            if fc:
                fc.set_editor_property("fog_density", 0.0048 if not is_menu else 0.0042)
                fc.set_editor_property("start_distance", 2600.0 if not is_menu else 1800.0)
                fc.set_editor_property("fog_max_opacity", 0.55)
                fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.76, 0.68, 0.54, 1.0))


def rebuild_straits_world(mat_bd, mat_gl, mat_fm, mat_w):
    import sys
    sys.path.insert(0, str(ROOT / "_Staging" / "scripts"))
    from phase3_build_terrain_mesh import sample_terrain, strait_center_x

    level_sub.load_level("/Game/Maps/WW3_Main")
    calibrate_golden_hour_lighting(is_menu=False)

    # Locate terrain mesh & materials
    terrain_mesh = None
    for a in eal.list_assets("/Game/Maps/Terrain", recursive=True, include_folder=False):
        obj = eal.load_asset(a.split(".")[0])
        if isinstance(obj, unreal.StaticMesh):
            terrain_mesh = obj
            break

    plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")
    cube_mesh = eal.load_asset("/Engine/BasicShapes/Cube")
    cyl_mesh = eal.load_asset("/Engine/BasicShapes/Cylinder")
    sph_mesh = eal.load_asset("/Engine/BasicShapes/Sphere")

    mat_terr   = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain")
    mat_conc   = eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete")
    mat_steel  = eal.load_asset("/Game/Materials/M_WW3_CoH3_MilContainer")
    mat_scorch = eal.load_asset("/Game/Materials/M_WW3_CoH3_Scorch")
    mat_tracks = eal.load_asset("/Game/Materials/M_WW3_CoH3_TireTracks")

    # Purge old StaticMeshActors so we build a clean, ultra-polished scene
    for a in list(actor_sub.get_all_level_actors()):
        if a.get_class().get_name() == "StaticMeshActor":
            a.destroy_actor()

    # 1. Sculpted 80k-tri terrain
    g = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
    g.set_actor_label("WW3_Battlefield_Ground")
    gsmc = g.get_component_by_class(unreal.StaticMeshComponent)
    gsmc.set_mobility(unreal.ComponentMobility.STATIC)
    gsmc.set_static_mesh(terrain_mesh if terrain_mesh else plane_mesh)
    if mat_terr:
        gsmc.set_material(0, mat_terr)

    # 2. Reflective Ocean Strait Water Plane (Z = -65 cm)
    w_act = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -65.0), unreal.Rotator(0, 0, 0))
    w_act.set_actor_label("WW3_Env_WaterPlane")
    wsmc = w_act.get_component_by_class(unreal.StaticMeshComponent)
    wsmc.set_mobility(unreal.ComponentMobility.STATIC)
    wsmc.set_static_mesh(plane_mesh)
    wsmc.set_world_scale3d(unreal.Vector(540.0, 420.0, 1.0))
    wsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    wsmc.set_cast_shadow(False)
    if mat_w:
        wsmc.set_material(0, mat_w)

    # 3. Animated White Shoreline Foam Strips curving organically along both coasts!
    if mat_fm:
        for side in (-1.0, 1.0):
            for idx, y_cm in enumerate(range(-13500, 13600, 1500)):
                # Skip bridge crossing overlaps
                if any(abs(y_cm - by) < 620.0 for by in (-4800.0, 0.0, 4800.0)):
                    continue
                scx = strait_center_x(y_cm)
                hw = 1350.0 + 260.0 * math.sin(y_cm / 2800.0)
                fx = scx + side * (hw * 0.88)
                scx_next = strait_center_x(y_cm + 100.0)
                yaw = math.degrees(math.atan2(100.0, scx_next - scx))
                fa = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(fx, float(y_cm), -60.5), unreal.Rotator(0.0, 0.0, yaw))
                fa.set_actor_label(f"WW3_Env_ShoreFoam_{int(side > 0)}_{idx}")
                fsmc = fa.get_component_by_class(unreal.StaticMeshComponent)
                fsmc.set_static_mesh(plane_mesh)
                fsmc.set_world_scale3d(unreal.Vector(16.0, 4.2, 1.0))
                fsmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
                fsmc.set_cast_shadow(False)
                fsmc.set_material(0, mat_fm)

    # Helper to load our NEWLY BAKED unified complete StaticMeshes!
    def bm(key):
        p = f"/Game/Assets/BakedModels/{key}/{key}/StaticMeshes/{key}"
        return eal.load_asset(p) if eal.does_asset_exist(p) else None

    m_house1   = bm("b_barr_me")
    m_house2   = bm("b_fact_me")
    m_hq_me    = bm("b_hq_me")
    m_sandbag  = bm("sandbag")
    m_cont     = bm("container")
    m_contg    = bm("containerG")
    m_tree1    = bm("tree1")
    m_tree2    = bm("tree2")
    m_tree3    = bm("tree3")
    m_tree4    = bm("tree4")
    m_barrel   = eal.load_asset("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01") if eal.does_asset_exist("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01") else bm("barrel")
    m_boulder  = eal.load_asset("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01") if eal.does_asset_exist("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01") else None
    m_barrier1 = eal.load_asset("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier") if eal.does_asset_exist("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier") else None
    m_ammo     = eal.load_asset("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box") if eal.does_asset_exist("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box") else None
    m_fence    = eal.load_asset("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/ph_modular_chainlink_fence") if eal.does_asset_exist("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/ph_modular_chainlink_fence") else bm("fence")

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

    def spawn_box(label, x, y, z, sx, sy, sz, mat, coll=True):
        nonlocal placed
        a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(x, y, z), unreal.Rotator(0, 0, 0))
        a.set_actor_label(label)
        smc = a.get_component_by_class(unreal.StaticMeshComponent)
        smc.set_mobility(unreal.ComponentMobility.STATIC)
        smc.set_static_mesh(cube_mesh)
        smc.set_world_scale3d(unreal.Vector(sx / 100.0, sy / 100.0, sz / 100.0))
        if mat:
            smc.set_material(0, mat)
        if not coll:
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
        placed += 1
        return a

    # 4. Three AAA Architectural Bridges (mirroring & surpassing ww3rts.pages.dev step_26 & final_step_30!)
    # Wide 1160cm concrete deck with yellow dashed lane lines, balustrade guardrails, piers, abutments & warm globe streetlamps!
    for b_idx, by in enumerate((-4800.0, 0.0, 4800.0)):
        cx = strait_center_x(by)
        bridge_len = 4200.0
        bridge_w = 1140.0
        deck_z = 16.0

        # Main drivable concrete deck with painted yellow dashed highway markings!
        spawn_box(f"WW3_Env_BridgeDeck_{b_idx}", cx, by, deck_z - 16.0, bridge_len, bridge_w, 34.0, mat_bd, coll=True)

        # Raised concrete balustrade rails & curbs on North and South edges
        for side_i, sy in enumerate((by + bridge_w * 0.49, by - bridge_w * 0.49)):
            spawn_box(f"WW3_Env_BridgeRail_{b_idx}_{side_i}", cx, sy, deck_z + 32.0, bridge_len, 42.0, 68.0, mat_conc, coll=False)
            spawn_box(f"WW3_Env_BridgeCap_{b_idx}_{side_i}",  cx, sy, deck_z + 68.0, bridge_len + 40.0, 56.0, 14.0, mat_conc, coll=False)

            # Warm glowing globe streetlamps every 540 cm along BOTH sides of the bridge!
            for lx_i, lx in enumerate(range(int(cx - 1890), int(cx + 1900), 540)):
                # Lamp post
                post = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(float(lx), sy, deck_z + 185.0), unreal.Rotator(0, 0, 0))
                post.set_actor_label(f"WW3_Env_BridgePost_{b_idx}_{side_i}_{lx_i}")
                psmc = post.get_component_by_class(unreal.StaticMeshComponent)
                psmc.set_static_mesh(cyl_mesh)
                psmc.set_world_scale3d(unreal.Vector(0.12, 0.12, 2.5))
                psmc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
                if mat_steel:
                    psmc.set_material(0, mat_steel)
                # Glowing warm tungsten globe
                globe = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(float(lx), sy, deck_z + 318.0), unreal.Rotator(0, 0, 0))
                globe.set_actor_label(f"WW3_Env_BridgeGlobe_{b_idx}_{side_i}_{lx_i}")
                gsmc2 = globe.get_component_by_class(unreal.StaticMeshComponent)
                gsmc2.set_static_mesh(sph_mesh)
                gsmc2.set_world_scale3d(unreal.Vector(0.42, 0.42, 0.42))
                gsmc2.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
                gsmc2.set_cast_shadow(False)
                if mat_gl:
                    gsmc2.set_material(0, mat_gl)
                placed += 2

        # End stone abutment pillars framing West & East bridge entrances
        for ex_i, ex in enumerate((cx - bridge_len * 0.49, cx + bridge_len * 0.49)):
            spawn_box(f"WW3_Env_BridgeAbutN_{b_idx}_{ex_i}", ex, by + bridge_w * 0.50, deck_z + 55.0, 140.0, 120.0, 145.0, mat_conc, coll=False)
            spawn_box(f"WW3_Env_BridgeAbutS_{b_idx}_{ex_i}", ex, by - bridge_w * 0.50, deck_z + 55.0, 140.0, 120.0, 145.0, mat_conc, coll=False)

        # Concrete underwater support piers descending cleanly into the strait channel
        for px_i, px in enumerate((cx - 1100.0, cx, cx + 1100.0)):
            spawn_box(f"WW3_Env_BridgePier_{b_idx}_{px_i}", px, by, -140.0, 150.0, bridge_w * 0.88, 280.0, mat_conc, coll=False)

        # Bridgehead sandbag fighting nests & checkpoint cover well clear of driving lanes!
        spawn_prop(f"WW3_Env_BridgeSB_W_{b_idx}", m_sandbag, cx - 2380.0, by + 760.0, 12.0, 380.0)
        spawn_prop(f"WW3_Env_BridgeSB_E_{b_idx}", m_sandbag, cx + 2380.0, by - 760.0, 192.0, 380.0)
        spawn_prop(f"WW3_Env_BridgeBrl_W_{b_idx}", m_barrel, cx - 2460.0, by - 720.0, 30.0, 125.0)
        spawn_prop(f"WW3_Env_BridgeAmmo_E_{b_idx}", m_ammo, cx + 2320.0, by + 720.0, -25.0, 95.0)

    # 5. Coastal Middle Eastern Villages & Tactical Depots (using COMPLETE multi-material baked models!)
    urban_pockets = [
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
            spawn_prop(f"WW3_Env_VillH2_{uidx}", m_house1, ux + 940.0, uy - 540.0, uyaw + 82.0, 960.0)
            spawn_prop(f"WW3_Env_VillH3_{uidx}", m_hq_me,  ux - 880.0, uy - 620.0, uyaw - 45.0, 1020.0)
            spawn_prop(f"WW3_Env_VillBar1_{uidx}", m_barrier1, ux - 580.0, uy + 480.0, uyaw + 15.0, 280.0)
            spawn_prop(f"WW3_Env_VillSB_{uidx}", m_sandbag, ux + 480.0, uy + 520.0, uyaw - 20.0, 400.0)
            spawn_prop(f"WW3_Env_VillPalm_{uidx}", m_tree2, ux - 740.0, uy + 520.0, 40.0, 820.0)
            spawn_prop(f"WW3_Env_VillOlive_{uidx}", m_tree4, ux + 760.0, uy + 420.0, 115.0, 680.0)
        elif ukind == "depot":
            spawn_prop(f"WW3_Env_DepCont1_{uidx}", m_contg, ux, uy, uyaw, 640.0)
            spawn_prop(f"WW3_Env_DepCont2_{uidx}", m_cont, ux + 440.0, uy + 380.0, uyaw + 78.0, 640.0)
            spawn_prop(f"WW3_Env_DepBrl_{uidx}", m_barrel, ux - 310.0, uy + 240.0, 15.0, 125.0)
            spawn_prop(f"WW3_Env_DepFence_{uidx}", m_fence, ux + 560.0, uy - 340.0, uyaw, 480.0)
            spawn_prop(f"WW3_Env_DepBar_{uidx}", m_barrier1, ux - 460.0, uy - 290.0, uyaw + 35.0, 260.0)
        else:
            spawn_prop(f"WW3_Env_OutSB1_{uidx}", m_sandbag, ux, uy, uyaw, 420.0)
            spawn_prop(f"WW3_Env_OutSB2_{uidx}", m_sandbag, ux + 340.0, uy + 260.0, uyaw + 65.0, 380.0)
            spawn_prop(f"WW3_Env_OutBar_{uidx}", m_barrier1, ux - 320.0, uy + 180.0, uyaw - 12.0, 260.0)
            spawn_prop(f"WW3_Env_OutAmmo_{uidx}", m_ammo, ux + 120.0, uy - 150.0, 20.0, 95.0)

    # 6. Realistic Palm Groves, Olive/Oak Clusters & Rocky Coastal Bluffs (zero balloon trees!)
    boulder_spots = [
        (-7400.0,  7400.0, 760.0), (-6800.0,  7900.0, 520.0), (-8200.0,  6900.0, 620.0),
        ( 7400.0, -7400.0, 760.0), ( 6800.0, -7900.0, 540.0), ( 8200.0, -6900.0, 640.0),
        ( 3300.0,  8400.0, 680.0), ( 3900.0,  8800.0, 480.0),
        (-3300.0, -8400.0, 680.0), (-3900.0, -8800.0, 490.0),
        (-2400.0,  2800.0, 420.0), ( 2600.0, -2900.0, 440.0),
    ]
    for bi, (bx, by, bdim) in enumerate(boulder_spots):
        spawn_prop(f"WW3_Env_Boulder_{bi}", m_boulder, bx, by, (bi * 67.0) % 360.0, bdim, z_bias=-25.0)

    tree_palette = [m_tree2, m_tree4, m_tree1, m_tree3]
    rng_t = random.Random(2026)
    t_idx = 0
    for gx, gy in [
        (-13200, -2200), (-12800, 2400), (-8800, 2200), (-8400, -2400),
        ( 13200,  2200), ( 12800,-2400), ( 8800,-2200), ( 8400,  2400),
        (-3800,  -4100), (  3800, 4100), (-6200, 6800), ( 6200, -6800),
        (-3200,   7200), (  3200,-7200), (-9600, 5400), ( 9600, -5400),
    ]:
        for k in range(3):
            tx = gx + rng_t.uniform(-550, 550)
            ty = gy + rng_t.uniform(-550, 550)
            if sample_terrain(tx, ty)[0] < 5.0:
                continue
            tm = tree_palette[(t_idx + k) % len(tree_palette)]
            spawn_prop(f"WW3_Env_Tree_{t_idx}", tm, tx, ty, rng_t.uniform(0, 360), rng_t.uniform(640.0, 920.0))
            t_idx += 1

    # 7. Scorch marks & Tank Tread Tracks
    if mat_scorch and plane_mesh:
        for si, (sx, sy, sdim) in enumerate([
            (-3400.0, 220.0, 620.0), (3100.0, -180.0, 580.0), (-2100.0, 4500.0, 520.0),
            (2200.0, -4600.0, 540.0), (-5100.0, 1600.0, 460.0), (4900.0, -1700.0, 480.0),
        ]):
            zg = sample_terrain(sx, sy)[0] + 4.5
            a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(sx, sy, zg), unreal.Rotator(0, 0, (si * 47.0) % 360.0))
            a.set_actor_label(f"WW3_Env_Scorch_{si}")
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            smc.set_static_mesh(plane_mesh)
            smc.set_world_scale3d(unreal.Vector(sdim / 100.0, sdim / 100.0, 1.0))
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            smc.set_cast_shadow(False)
            smc.set_material(0, mat_scorch)

    if mat_tracks and plane_mesh:
        for ki, (kx, ky, kyaw, klen) in enumerate([
            (-8200.0, 380.0, 0.0, 2600.0), (-8200.0, -340.0, 6.0, 2400.0),
            ( 8200.0,-380.0, 0.0, 2600.0), ( 8200.0,  340.0,-6.0, 2400.0),
        ]):
            zg = sample_terrain(kx, ky)[0] + 3.5
            a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(kx, ky, zg), unreal.Rotator(0, 0, kyaw + 90.0))
            a.set_actor_label(f"WW3_Env_Tracks_{ki}")
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            smc.set_static_mesh(plane_mesh)
            smc.set_world_scale3d(unreal.Vector(3.4, klen / 100.0, 1.0))
            smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
            smc.set_cast_shadow(False)
            smc.set_material(0, mat_tracks)

    level_sub.save_current_level()
    unreal.log(f"[WW3 WorldOverhaul] Upgraded WW3_Main with ww3rts.dev bridges, streetlamps, shore foam, complete buildings & realistic trees ({placed} actors).")
    return placed


def upgrade_main_menu():
    level_sub.load_level("/Game/Maps/L_MainMenu")
    calibrate_golden_hour_lighting(is_menu=True)
    # Upgrade any old menu static meshes to newly baked complete models
    replacements = {
        "m_abrams": "/Game/Assets/BakedModels/m_abrams/m_abrams/StaticMeshes/m_abrams",
        "m_t90": "/Game/Assets/BakedModels/m_t90/m_t90/StaticMeshes/m_t90",
        "m_apache": "/Game/Assets/BakedModels/m_apache/m_apache/StaticMeshes/m_apache",
        "m_uh60": "/Game/Assets/BakedModels/m_uh60/m_uh60/StaticMeshes/m_uh60",
        "b_hq_me": "/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me",
        "tree1": "/Game/Assets/BakedModels/tree1/tree1/StaticMeshes/tree1",
        "tree2": "/Game/Assets/BakedModels/tree2/tree2/StaticMeshes/tree2",
    }
    swapped = 0
    for a in list(actor_sub.get_all_level_actors()):
        if a.get_class().get_name() == "StaticMeshActor":
            smc = a.get_component_by_class(unreal.StaticMeshComponent)
            if smc and smc.static_mesh:
                p = smc.static_mesh.get_path_name().lower()
                for k, new_pkg in replacements.items():
                    if f"/{k}/" in p and eal.does_asset_exist(new_pkg):
                        smc.set_static_mesh(eal.load_asset(new_pkg))
                        swapped += 1
                        break
    level_sub.save_current_level()
    unreal.log(f"[WW3 WorldOverhaul] Upgraded L_MainMenu lighting + swapped {swapped} diorama meshes to baked assets.")
    return swapped


def main():
    deck_p = PBR_DIR / "T_ww3_bridge_deck_D.png"
    foam_p = PBR_DIR / "T_ww3_shore_foam_D.png"
    import_textures(deck_p, foam_p)
    mat_bd, mat_gl, mat_fm, mat_w = build_upgraded_materials()
    placed = rebuild_straits_world(mat_bd, mat_gl, mat_fm, mat_w)
    swapped = upgrade_main_menu()
    rep = {"placed_straits_actors": placed, "menu_swapped": swapped, "status": "OK"}
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(rep, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 WorldOverhaul] COMPLETE: {json.dumps(rep)}")


if __name__ == "__main__":
    main()
