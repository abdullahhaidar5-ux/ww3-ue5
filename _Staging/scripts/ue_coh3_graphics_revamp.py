import os, json, math
import unreal

ROOT = r"C:\WW3_Build"
MODELS_NEW_DIR = os.path.join(ROOT, "_Staging", "Converted", "Models_UE58")
PBR_DIR = os.path.join(ROOT, "_Staging", "Downloads", "PBRTextures")
REPORT_PATH = os.path.join(ROOT, "_Staging", "Logs", "coh3_revamp_report.json")

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

# 1. Import any missing converted hero GLBs (skip if already imported!)
glb_tasks = []
if os.path.isdir(MODELS_NEW_DIR):
    for fn in sorted(os.listdir(MODELS_NEW_DIR)):
        if not fn.lower().endswith(".glb"):
            continue
        stem = os.path.splitext(fn)[0]
        dest = f"/Game/ImportedFromBrowser/Models/{stem}"
        if eal.does_directory_exist(dest):
            continue
        task = unreal.AssetImportTask()
        task.filename = os.path.join(MODELS_NEW_DIR, fn)
        task.destination_path = dest
        task.destination_name = stem
        task.replace_existing = True
        task.automated = True
        task.save = True
        glb_tasks.append(task)

if glb_tasks:
    unreal.log(f"[CoH3] Importing {len(glb_tasks)} converted hero military GLBs...")
    asset_tools.import_asset_tasks(glb_tasks)

# 2. Import any missing PBR textures
tex_dest = "/Game/Textures/CoH3"
tex_tasks = []
if os.path.isdir(PBR_DIR):
    for fn in sorted(os.listdir(PBR_DIR)):
        if not fn.lower().endswith((".png", ".jpg", ".jpeg")):
            continue
        stem = os.path.splitext(fn)[0]
        if eal.does_asset_exist(f"{tex_dest}/{stem}"):
            continue
        task = unreal.AssetImportTask()
        task.filename = os.path.join(PBR_DIR, fn)
        task.destination_path = tex_dest
        task.destination_name = stem
        task.replace_existing = True
        task.automated = True
        task.save = True
        tex_tasks.append(task)

if tex_tasks:
    unreal.log(f"[CoH3] Importing {len(tex_tasks)} PBR terrain/road/concrete textures...")
    asset_tools.import_asset_tasks(tex_tasks)

# Fix Normal & Roughness texture compression settings
for a in eal.list_assets(tex_dest, recursive=True, include_folder=False):
    pkg = a.split(".")[0]
    tex = eal.load_asset(pkg)
    if isinstance(tex, unreal.Texture2D):
        if pkg.endswith("_N"):
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
            tex.set_editor_property("srgb", False)
            eal.save_asset(pkg)
        elif pkg.endswith("_R"):
            tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
            tex.set_editor_property("srgb", False)
            eal.save_asset(pkg)

def load_tex(name):
    p = f"{tex_dest}/{name}"
    return eal.load_asset(p) if eal.does_asset_exist(p) else None

# ------------------------------------------------------------------------------
# 3. Build CoH3 PBR Materials (Terrain, Road, Concrete, Crater, TacticalRing)
# ------------------------------------------------------------------------------
def get_or_reset_mat(name):
    pkg = f"/Game/Materials/{name}"
    if eal.does_asset_exist(pkg):
        m = eal.load_asset(pkg)
        mel.delete_all_material_expressions(m)
        return m, pkg
    m = asset_tools.create_asset(name, "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())
    return m, pkg

def make_tex_node(mat, tex, x, y, is_normal=False):
    n = mel.create_material_expression(mat, unreal.MaterialExpressionTextureSample, x, y)
    n.set_editor_property("texture", tex)
    if is_normal:
        n.set_editor_property("sampler_type", unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    return n

# 3A. M_WW3_CoH3_Terrain — Dual-scale world-aligned sand + dry earth + real Normal + Roughness
mat_terr, pkg_terr = get_or_reset_mat("M_WW3_CoH3_Terrain")
t_sand_d = load_tex("T_desert_sand_D")
t_sand_n = load_tex("T_desert_sand_N")
t_sand_r = load_tex("T_desert_sand_R")
t_earth_d = load_tex("T_dry_earth_D")
t_earth_n = load_tex("T_dry_earth_N")

if mat_terr and t_sand_d and t_earth_d:
    # UV tiling: micro detail (90x90 across 560m map -> ~6m tile) + macro breakup (14x14 -> ~40m tile)
    uv_micro = mel.create_material_expression(mat_terr, unreal.MaterialExpressionTextureCoordinate, -1050, -260)
    uv_micro.set_editor_property("u_tiling", 88.0)
    uv_micro.set_editor_property("v_tiling", 72.0)

    uv_macro = mel.create_material_expression(mat_terr, unreal.MaterialExpressionTextureCoordinate, -1050, 120)
    uv_macro.set_editor_property("u_tiling", 16.0)
    uv_macro.set_editor_property("v_tiling", 13.0)

    s_sand = make_tex_node(mat_terr, t_sand_d, -720, -340)
    s_earth = make_tex_node(mat_terr, t_earth_d, -720, -100)
    s_macro = make_tex_node(mat_terr, t_earth_d, -720, 140)
    mel.connect_material_expressions(uv_micro, "", s_sand, "UVs")
    mel.connect_material_expressions(uv_micro, "", s_earth, "UVs")
    mel.connect_material_expressions(uv_macro, "", s_macro, "UVs")

    # Macro noise mask to break up tiling cleanly like CoH3 North Africa / Levant terrain
    noise = mel.create_material_expression(mat_terr, unreal.MaterialExpressionNoise, -720, 380)
    noise.set_editor_property("scale", 0.00035)
    noise.set_editor_property("levels", 4)
    noise.set_editor_property("output_min", 0.0)
    noise.set_editor_property("output_max", 1.0)

    lerp_base = mel.create_material_expression(mat_terr, unreal.MaterialExpressionLinearInterpolate, -400, -220)
    mel.connect_material_expressions(s_sand, "RGB", lerp_base, "A")
    mel.connect_material_expressions(s_earth, "RGB", lerp_base, "B")
    mel.connect_material_expressions(noise, "", lerp_base, "Alpha")

    # Blend subtle macro color variation (25%) so high-altitude camera sees realistic earth patches
    lerp_final = mel.create_material_expression(mat_terr, unreal.MaterialExpressionLinearInterpolate, -180, -160)
    k_mac = mel.create_material_expression(mat_terr, unreal.MaterialExpressionConstant, -380, 40)
    k_mac.set_editor_property("r", 0.28)
    mel.connect_material_expressions(lerp_base, "", lerp_final, "A")
    mel.connect_material_expressions(s_macro, "RGB", lerp_final, "B")
    mel.connect_material_expressions(k_mac, "", lerp_final, "Alpha")
    mel.connect_material_property(lerp_final, "", unreal.MaterialProperty.MP_BASE_COLOR)

    # Normal map blend
    if t_sand_n and t_earth_n:
        n_sand = make_tex_node(mat_terr, t_sand_n, -720, 560, is_normal=True)
        n_earth = make_tex_node(mat_terr, t_earth_n, -720, 760, is_normal=True)
        mel.connect_material_expressions(uv_micro, "", n_sand, "UVs")
        mel.connect_material_expressions(uv_micro, "", n_earth, "UVs")
        lerp_n = mel.create_material_expression(mat_terr, unreal.MaterialExpressionLinearInterpolate, -380, 620)
        mel.connect_material_expressions(n_sand, "RGB", lerp_n, "A")
        mel.connect_material_expressions(n_earth, "RGB", lerp_n, "B")
        mel.connect_material_expressions(noise, "", lerp_n, "Alpha")
        mel.connect_material_property(lerp_n, "", unreal.MaterialProperty.MP_NORMAL)

    # High realistic dry-earth roughness (0.86..0.94)
    k_r = mel.create_material_expression(mat_terr, unreal.MaterialExpressionConstant, -180, 120)
    k_r.set_editor_property("r", 0.90)
    mel.connect_material_property(k_r, "", unreal.MaterialProperty.MP_ROUGHNESS)
    k_s = mel.create_material_expression(mat_terr, unreal.MaterialExpressionConstant, -180, 200)
    k_s.set_editor_property("r", 0.18)
    mel.connect_material_property(k_s, "", unreal.MaterialProperty.MP_SPECULAR)

    mel.recompile_material(mat_terr)
    eal.save_asset(pkg_terr)

# 3B. M_WW3_CoH3_Road — Cracked desert highway with faded dashed yellow line & dusty edges
mat_road, pkg_road = get_or_reset_mat("M_WW3_CoH3_Road")
t_rd_d = load_tex("T_ww3_highway_D") or load_tex("T_asphalt_road_D")
t_rd_n = load_tex("T_ww3_highway_N") or load_tex("T_asphalt_road_N")
if mat_road and t_rd_d:
    uv_r = mel.create_material_expression(mat_road, unreal.MaterialExpressionTextureCoordinate, -750, -100)
    uv_r.set_editor_property("u_tiling", 1.0)
    uv_r.set_editor_property("v_tiling", 10.0)
    sd = make_tex_node(mat_road, t_rd_d, -460, -160)
    mel.connect_material_expressions(uv_r, "", sd, "UVs")
    mel.connect_material_property(sd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_rd_n:
        sn = make_tex_node(mat_road, t_rd_n, -460, 100, is_normal=True)
        mel.connect_material_expressions(uv_r, "", sn, "UVs")
        mel.connect_material_property(sn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    kr = mel.create_material_expression(mat_road, unreal.MaterialExpressionConstant, -220, 200)
    kr.set_editor_property("r", 0.85)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_road)
    eal.save_asset(pkg_road)

# 3C. M_WW3_CoH3_Concrete — Weathered compound concrete walls & base aprons
mat_conc, pkg_conc = get_or_reset_mat("M_WW3_CoH3_Concrete")
t_cc_d = load_tex("T_concrete_wall_D")
t_cc_n = load_tex("T_concrete_wall_N")
if mat_conc and t_cc_d:
    uv_c = mel.create_material_expression(mat_conc, unreal.MaterialExpressionTextureCoordinate, -750, -100)
    uv_c.set_editor_property("u_tiling", 3.0)
    uv_c.set_editor_property("v_tiling", 3.0)
    cd = make_tex_node(mat_conc, t_cc_d, -460, -160)
    mel.connect_material_expressions(uv_c, "", cd, "UVs")
    mel.connect_material_property(cd, "RGB", unreal.MaterialProperty.MP_BASE_COLOR)
    if t_cc_n:
        cn = make_tex_node(mat_conc, t_cc_n, -460, 100, is_normal=True)
        mel.connect_material_expressions(uv_c, "", cn, "UVs")
        mel.connect_material_property(cn, "RGB", unreal.MaterialProperty.MP_NORMAL)
    kr = mel.create_material_expression(mat_conc, unreal.MaterialExpressionConstant, -220, 200)
    kr.set_editor_property("r", 0.88)
    mel.connect_material_property(kr, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat_conc)
    eal.save_asset(pkg_conc)

# 3D. M_WW3_CoH3_TacticalRing — Crisp thin emissive ground ring (for subtle CoH3 unit selection/team ID)
mat_ring, pkg_ring = get_or_reset_mat("M_WW3_CoH3_TacticalRing")
if mat_ring:
    mat_ring.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat_ring.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    # Parameter "Color" -> Emissive, radial ring mask from UV
    uv = mel.create_material_expression(mat_ring, unreal.MaterialExpressionTextureCoordinate, -900, 0)
    half = mel.create_material_expression(mat_ring, unreal.MaterialExpressionConstant2Vector, -900, 140)
    half.set_editor_property("r", 0.5)
    half.set_editor_property("g", 0.5)
    dist = mel.create_material_expression(mat_ring, unreal.MaterialExpressionDistance, -560, 40)
    mel.connect_material_expressions(uv, "", dist, "A")
    mel.connect_material_expressions(half, "", dist, "B")
    # Ring thickness around r = 0.44 (0.38..0.49)
    r_mid = mel.create_material_expression(mat_ring, unreal.MaterialExpressionConstant, -520, 160)
    r_mid.set_editor_property("r", 0.44)
    d_ring = mel.create_material_expression(mat_ring, unreal.MaterialExpressionSubtract, -360, 80)
    mel.connect_material_expressions(dist, "", d_ring, "A")
    mel.connect_material_expressions(r_mid, "", d_ring, "B")
    abs_d = mel.create_material_expression(mat_ring, unreal.MaterialExpressionAbs, -220, 80)
    mel.connect_material_expressions(d_ring, "", abs_d, "")
    # Smooth opacity = clamp(1 - abs_d / 0.055, 0, 1) * Alpha
    inv_w = mel.create_material_expression(mat_ring, unreal.MaterialExpressionConstant, -360, 220)
    inv_w.set_editor_property("r", 18.0)
    mul_d = mel.create_material_expression(mat_ring, unreal.MaterialExpressionMultiply, -100, 120)
    mel.connect_material_expressions(abs_d, "", mul_d, "A")
    mel.connect_material_expressions(inv_w, "", mul_d, "B")
    one = mel.create_material_expression(mat_ring, unreal.MaterialExpressionConstant, -100, 240)
    one.set_editor_property("r", 1.0)
    inv_ring = mel.create_material_expression(mat_ring, unreal.MaterialExpressionSubtract, 40, 140)
    mel.connect_material_expressions(one, "", inv_ring, "A")
    mel.connect_material_expressions(mul_d, "", inv_ring, "B")
    clamp_a = mel.create_material_expression(mat_ring, unreal.MaterialExpressionClamp, 180, 140)
    mel.connect_material_expressions(inv_ring, "", clamp_a, "")

    col_param = mel.create_material_expression(mat_ring, unreal.MaterialExpressionVectorParameter, -220, -180)
    col_param.set_editor_property("parameter_name", "Color")
    col_param.set_editor_property("default_value", unreal.LinearColor(0.22, 0.95, 0.38, 0.85))

    mul_op = mel.create_material_expression(mat_ring, unreal.MaterialExpressionMultiply, 320, 100)
    mel.connect_material_expressions(clamp_a, "", mul_op, "A")
    mel.connect_material_expressions(col_param, "A", mul_op, "B")

    em_boost = mel.create_material_expression(mat_ring, unreal.MaterialExpressionConstant, -20, -80)
    em_boost.set_editor_property("r", 1.8)
    mul_em = mel.create_material_expression(mat_ring, unreal.MaterialExpressionMultiply, 140, -140)
    mel.connect_material_expressions(col_param, "RGB", mul_em, "A")
    mel.connect_material_expressions(em_boost, "", mul_em, "B")

    mel.connect_material_property(mul_em, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(mul_op, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat_ring)
    eal.save_asset(pkg_ring)

# 3E. M_WW3_CoH3_FX — Unlit soft radial explosion/muzzle/smoke material (no more solid plastic spheres!)
mat_fx, pkg_fx = get_or_reset_mat("M_WW3_CoH3_FX")
if mat_fx:
    mat_fx.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    mat_fx.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    col_p = mel.create_material_expression(mat_fx, unreal.MaterialExpressionVectorParameter, -320, -120)
    col_p.set_editor_property("parameter_name", "Color")
    col_p.set_editor_property("default_value", unreal.LinearColor(1.0, 0.55, 0.14, 0.85))
    em_p = mel.create_material_expression(mat_fx, unreal.MaterialExpressionScalarParameter, -320, 40)
    em_p.set_editor_property("parameter_name", "EmissiveBoost")
    em_p.set_editor_property("default_value", 3.5)
    mul_c = mel.create_material_expression(mat_fx, unreal.MaterialExpressionMultiply, -80, -80)
    mel.connect_material_expressions(col_p, "RGB", mul_c, "A")
    mel.connect_material_expressions(em_p, "", mul_c, "B")
    fres = mel.create_material_expression(mat_fx, unreal.MaterialExpressionFresnel, -320, 180)
    fres.set_editor_property("exponent", 1.8)
    one_m = mel.create_material_expression(mat_fx, unreal.MaterialExpressionOneMinus, -140, 180)
    mel.connect_material_expressions(fres, "", one_m, "")
    op_mul = mel.create_material_expression(mat_fx, unreal.MaterialExpressionMultiply, 40, 140)
    mel.connect_material_expressions(one_m, "", op_mul, "A")
    mel.connect_material_expressions(col_p, "A", op_mul, "B")
    mel.connect_material_property(mul_c, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.connect_material_property(op_mul, "", unreal.MaterialProperty.MP_OPACITY)
    mel.recompile_material(mat_fx)
    eal.save_asset(pkg_fx)

# ------------------------------------------------------------------------------
# 4. Rebuild WW3_Main.umap into a Rich CoH3 Top-Down Battlefield
# ------------------------------------------------------------------------------
level_sub.load_level("/Game/Maps/WW3_Main")
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

# Clean previous ground/dressing/PPV actors while keeping Sun, SkyLight, SkyAtmosphere, Fog, PlayerStart
for a in list(actor_sub.get_all_level_actors()):
    cls = a.get_class().get_name()
    lbl = a.get_actor_label()
    if cls in ("StaticMeshActor", "PostProcessVolume") or lbl.startswith("WW3_Env_"):
        a.destroy_actor()

# Calibrate Sun, SkyLight, Fog for crisp CoH3 Mediterranean/Levant daylight
for a in actor_sub.get_all_level_actors():
    cls = a.get_class().get_name()
    if cls == "DirectionalLight":
        a.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=-34.0, yaw=-42.0), False)
        lc = a.get_component_by_class(unreal.DirectionalLightComponent)
        if lc:
            lc.set_editor_property("intensity", 11.0)
            lc.set_editor_property("light_color", unreal.Color(255, 240, 212, 255))
            lc.set_editor_property("cast_shadows", True)
            lc.set_editor_property("atmosphere_sun_light", True)
            try: lc.set_editor_property("dynamic_shadow_distance_movable_light", 30000.0)
            except Exception: pass
    elif cls == "SkyLight":
        sc = a.get_component_by_class(unreal.SkyLightComponent)
        if sc:
            try: sc.set_editor_property("real_time_capture", True)
            except Exception: pass
            try: sc.set_editor_property("intensity", 1.25)
            except Exception: pass
    elif cls == "ExponentialHeightFog":
        fc = a.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if fc:
            try: fc.set_editor_property("fog_density", 0.0028)
            except Exception: pass
            try: fc.set_editor_property("fog_height_falloff", 0.25)
            except Exception: pass
            try: fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.76, 0.70, 0.58, 1.0))
            except Exception: pass

# Spawn CoH3 PostProcessVolume (Unbound: gritty filmic contrast + strong contact AO + subtle bloom/vignette)
ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 500), unreal.Rotator(0, 0, 0))
if ppv:
    ppv.set_actor_label("WW3_CoH3_PostProcess")
    ppv.set_editor_property("unbound", True)
    s = ppv.get_editor_property("settings")
    s.set_editor_property("override_bloom_intensity", True)
    s.set_editor_property("bloom_intensity", 0.42)
    s.set_editor_property("override_vignette_intensity", True)
    s.set_editor_property("vignette_intensity", 0.26)
    s.set_editor_property("override_ambient_occlusion_intensity", True)
    s.set_editor_property("ambient_occlusion_intensity", 0.75)
    s.set_editor_property("override_ambient_occlusion_radius", True)
    s.set_editor_property("ambient_occlusion_radius", 190.0)
    s.set_editor_property("override_film_slope", True)
    s.set_editor_property("film_slope", 0.90)
    s.set_editor_property("override_film_toe", True)
    s.set_editor_property("film_toe", 0.56)
    s.set_editor_property("override_auto_exposure_bias", True)
    s.set_editor_property("auto_exposure_bias", 0.15)
    ppv.set_editor_property("settings", s)

plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")
cube_mesh = eal.load_asset("/Engine/BasicShapes/Cube")

# Spawn high-detail PBR Battlefield Ground at Z = 0
ground = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(0, 0, 0))
ground.set_actor_label("WW3_Battlefield_Ground")
g_smc = ground.get_component_by_class(unreal.StaticMeshComponent)
g_smc.set_static_mesh(plane_mesh)
g_smc.set_world_scale3d(unreal.Vector(640.0, 520.0, 1.0))
if mat_terr:
    g_smc.set_material(0, mat_terr)

# Lay physical paved CoH3 supply roads matching UWW3TerritorySubsystem 3-lane symmetric graph!
def spawn_road_seg(label, p0, p1, width_uu=760.0):
    mid = (p0 + p1) * 0.5
    d = p1 - p0
    length = math.hypot(d.x, d.y)
    if length < 10.0:
        return
    yaw = math.degrees(math.atan2(d.y, d.x))
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(mid.x, mid.y, 4.0), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw + 90.0))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_static_mesh(plane_mesh)
    smc.set_world_scale3d(unreal.Vector(width_uu / 100.0, length / 100.0, 1.0))
    smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    smc.set_cast_shadow(False)
    if mat_road:
        smc.set_material(0, mat_road)

b0 = unreal.Vector(-11000.0, 0.0, 0.0)
b1 = unreal.Vector(11000.0, 0.0, 0.0)
# Center main highway
spawn_road_seg("WW3_Env_Road_Center", b0, b1, 820.0)
# North flanking highway
nf0 = unreal.Vector(-5000.0, 5200.0, 0.0)
nf1 = unreal.Vector(5000.0, 5200.0, 0.0)
spawn_road_seg("WW3_Env_Road_N_W", b0, nf0, 620.0)
spawn_road_seg("WW3_Env_Road_N_M", nf0, nf1, 620.0)
spawn_road_seg("WW3_Env_Road_N_E", nf1, b1, 620.0)
# South flanking highway
sf0 = unreal.Vector(-5000.0, -5200.0, 0.0)
sf1 = unreal.Vector(5000.0, -5200.0, 0.0)
spawn_road_seg("WW3_Env_Road_S_W", b0, sf0, 620.0)
spawn_road_seg("WW3_Env_Road_S_M", sf0, sf1, 620.0)
spawn_road_seg("WW3_Env_Road_S_E", sf1, b1, 620.0)
# Cross tactical roads through center oil derrick
spawn_road_seg("WW3_Env_Road_Cross_C", unreal.Vector(0.0, -5200.0, 0.0), unreal.Vector(0.0, 5200.0, 0.0), 580.0)
spawn_road_seg("WW3_Env_Road_Cross_W", unreal.Vector(-5000.0, -5200.0, 0.0), unreal.Vector(-5000.0, 5200.0, 0.0), 480.0)
spawn_road_seg("WW3_Env_Road_Cross_E", unreal.Vector(5000.0, -5200.0, 0.0), unreal.Vector(5000.0, 5200.0, 0.0), 480.0)

# Concrete military base aprons under Team 0 & Team 1 HQs + contested center plaza
def spawn_pad(label, loc, sx, sy):
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(loc.x, loc.y, 5.0), unreal.Rotator(0, 0, 0))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_static_mesh(plane_mesh)
    smc.set_world_scale3d(unreal.Vector(sx / 100.0, sy / 100.0, 1.0))
    smc.set_collision_enabled(unreal.CollisionEnabled.NO_COLLISION)
    smc.set_cast_shadow(False)
    if mat_conc:
        smc.set_material(0, mat_conc)

spawn_pad("WW3_Env_BaseApron_W", b0, 4400.0, 4800.0)
spawn_pad("WW3_Env_BaseApron_E", b1, 4400.0, 4800.0)
spawn_pad("WW3_Env_CenterPlaza", unreal.Vector(0.0, 0.0, 0.0), 2200.0, 2200.0)

# Concrete compound perimeter walls (CoH3 Levant/North Africa tactical compounds)
def spawn_wall(label, loc, yaw, length_uu=900.0, height_uu=240.0):
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(loc.x, loc.y, height_uu * 0.5), unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_static_mesh(cube_mesh)
    smc.set_world_scale3d(unreal.Vector(length_uu / 100.0, 0.7, height_uu / 100.0))
    if mat_conc:
        smc.set_material(0, mat_conc)

# Flanking compound clusters & crossroads strongpoints
compound_centers = [
    unreal.Vector(-3200.0, 2400.0, 0.0), unreal.Vector(3200.0, -2400.0, 0.0),
    unreal.Vector(-3200.0, -2400.0, 0.0), unreal.Vector(3200.0, 2400.0, 0.0),
    unreal.Vector(0.0, 2400.0, 0.0), unreal.Vector(0.0, -2400.0, 0.0),
]
for idx, cc in enumerate(compound_centers):
    spawn_pad(f"WW3_Env_CompPad_{idx}", cc, 1500.0, 1200.0)
    spawn_wall(f"WW3_Env_CompW1_{idx}", cc + unreal.Vector(0.0, 620.0, 0.0), 0.0, 1300.0, 230.0)
    spawn_wall(f"WW3_Env_CompW2_{idx}", cc + unreal.Vector(0.0, -620.0, 0.0), 0.0, 900.0, 210.0)
    spawn_wall(f"WW3_Env_CompW3_{idx}", cc + unreal.Vector(-720.0, 120.0, 0.0), 90.0, 820.0, 230.0)
    spawn_wall(f"WW3_Env_CompW4_{idx}", cc + unreal.Vector(720.0, -120.0, 0.0), 90.0, 820.0, 220.0)

# Set GameMode & save pristine CoH3 WW3_Main.umap
ws = world.get_world_settings()
gm_cls = unreal.load_class(None, "/Script/WW3.WW3GameMode")
if ws and gm_cls:
    ws.set_editor_property("default_game_mode", gm_cls)

level_sub.save_current_level()

# ------------------------------------------------------------------------------
# 5. Index ALL imported StaticMeshes across Content/ImportedFromBrowser/Models
# ------------------------------------------------------------------------------
all_meshes = {}
for a in eal.list_assets("/Game/ImportedFromBrowser/Models", recursive=True, include_folder=False):
    data = eal.find_asset_data(a)
    cls_name = str(data.asset_class_path.asset_name) if hasattr(data, "asset_class_path") else str(data.asset_class)
    if cls_name == "StaticMesh":
        pkg = a.split(".")[0]
        parts = pkg.split("/")
        folder = parts[4] if len(parts) > 4 else parts[-1]
        all_meshes.setdefault(folder, []).append(pkg)

report = {
    "hero_glbs_imported": len(glb_tasks),
    "pbr_textures_imported": len(tex_tasks),
    "materials_built": [pkg_terr, pkg_road, pkg_conc, pkg_ring, pkg_fx],
    "model_folders_with_static_meshes": len(all_meshes),
    "meshes_by_folder": all_meshes,
}
with open(REPORT_PATH, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=2)
unreal.log(f"[CoH3] Graphics revamp complete! {len(all_meshes)} model folders with StaticMeshes, 5 CoH3 PBR materials, roads & compounds baked into WW3_Main.umap.")
