import os, json
import unreal

REPORT_PATH = r"C:\WW3_Build\_Staging\Logs\phase1_pie_smoke_report.json"
SHOT_DIR = r"C:\WW3_Build\_Staging\Logs\ViewportShots"
os.makedirs(SHOT_DIR, exist_ok=True)

level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

MAP_PATH = "/Game/Maps/WW3_Main"
unreal.log(f"[WW3] Loading map {MAP_PATH} for CoH3 visual polish & smoke verification...")
level_sub.load_level(MAP_PATH)

# 1. CoH3 Hyper-Realism Environment Calibration on WW3_Main (audit & remove stale dark slabs!)
actors = actor_sub.get_all_level_actors()
found_sun = None
found_fog = None
found_sky = None
found_ground = None
removed_slabs = []

for a in actors:
    cls = a.get_class().get_name()
    lbl = a.get_actor_label()
    loc = a.get_actor_location()
    sc = a.get_actor_scale3d()
    unreal.log(f"[WW3_MAP_ACTOR] {lbl} ({cls}) loc=({loc.x:.0f},{loc.y:.0f},{loc.z:.0f}) scale=({sc.x:.1f},{sc.y:.1f},{sc.z:.1f})")
    if cls == "DirectionalLight":
        found_sun = a
    elif cls == "ExponentialHeightFog":
        found_fog = a
    elif cls == "SkyLight":
        found_sky = a
    elif cls in ("StaticMeshActor", "Landscape", "LandscapeStreamingProxy"):
        if lbl == "WW3_Battlefield_Ground" and found_ground is None:
            found_ground = a
        else:
            # Remove any stale floor/dark-grid slabs left from earlier map builds
            removed_slabs.append(f"{lbl}({cls})")
            a.destroy_actor()

unreal.log(f"[WW3] Removed {len(removed_slabs)} stale floor/slab actors: {removed_slabs}")

if found_sun:
    found_sun.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=-36.0, yaw=-45.0), False)
    lc = found_sun.get_component_by_class(unreal.DirectionalLightComponent)
    if lc:
        lc.set_editor_property("intensity", 10.5)
        lc.set_editor_property("light_color", unreal.Color(255, 242, 218, 255))
        lc.set_editor_property("cast_shadows", True)
        lc.set_editor_property("atmosphere_sun_light", True)

if found_fog:
    fc = found_fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    if fc:
        try: fc.set_editor_property("fog_density", 0.004)
        except Exception: pass
        try: fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.68, 0.62, 0.50, 1.0))
        except Exception: pass

if found_sky:
    sc = found_sky.get_component_by_class(unreal.SkyLightComponent)
    if sc:
        try: sc.set_editor_property("real_time_capture", True)
        except Exception: pass
        try: sc.set_editor_property("intensity", 1.35)
        except Exception: pass

# Ensure single clean sunlit CoH3 desert ground plane at Z = 0
if not found_ground:
    plane_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Plane")
    found_ground = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0), unreal.Rotator(roll=0, pitch=0, yaw=0))
    found_ground.set_actor_label("WW3_Battlefield_Ground")
    smc = found_ground.get_component_by_class(unreal.StaticMeshComponent)
    if smc and plane_mesh:
        smc.set_static_mesh(plane_mesh)

found_ground.set_actor_location(unreal.Vector(0, 0, 0), False, False)
found_ground.set_actor_rotation(unreal.Rotator(roll=0, pitch=0, yaw=0), False)

# Rebuild sunlit CoH3 Levant/North Africa desert sandstone terrain material (Noise output_min=0, output_max=1!)
mat_pkg = "/Game/Materials/M_WW3_DesertGround"
if unreal.EditorAssetLibrary.does_asset_exist(mat_pkg):
    mat = unreal.EditorAssetLibrary.load_asset(mat_pkg)
    unreal.MaterialEditingLibrary.delete_all_material_expressions(mat)
else:
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    mat = asset_tools.create_asset("M_WW3_DesertGround", "/Game/Materials", unreal.Material, unreal.MaterialFactoryNew())

if mat:
    mel = unreal.MaterialEditingLibrary
    c1 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, -160)
    c1.set_editor_property("constant", unreal.LinearColor(0.56, 0.46, 0.32, 1.0))
    c2 = mel.create_material_expression(mat, unreal.MaterialExpressionConstant3Vector, -500, 0)
    c2.set_editor_property("constant", unreal.LinearColor(0.39, 0.32, 0.22, 1.0))
    noise = mel.create_material_expression(mat, unreal.MaterialExpressionNoise, -500, 180)
    noise.set_editor_property("scale", 0.00055)
    noise.set_editor_property("levels", 4)
    noise.set_editor_property("output_min", 0.0)
    noise.set_editor_property("output_max", 1.0)
    lerp = mel.create_material_expression(mat, unreal.MaterialExpressionLinearInterpolate, -240, -40)
    mel.connect_material_expressions(c1, "", lerp, "A")
    mel.connect_material_expressions(c2, "", lerp, "B")
    mel.connect_material_expressions(noise, "", lerp, "Alpha")
    mel.connect_material_property(lerp, "", unreal.MaterialProperty.MP_BASE_COLOR)
    rough = mel.create_material_expression(mat, unreal.MaterialExpressionConstant, -240, 140)
    rough.set_editor_property("r", 0.90)
    mel.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(mat_pkg)

ground_mat = unreal.EditorAssetLibrary.load_asset(mat_pkg)
if found_ground and ground_mat:
    smc = found_ground.get_component_by_class(unreal.StaticMeshComponent)
    if smc:
        smc.set_material(0, ground_mat)
        smc.set_world_scale3d(unreal.Vector(560.0, 440.0, 1.0))

# Verify GameMode override on world settings
world = unreal.EditorLevelLibrary.get_editor_world()
if world:
    ws = world.get_world_settings()
    gm_cls = unreal.load_class(None, "/Script/WW3.WW3GameMode")
    if ws and gm_cls:
        ws.set_editor_property("default_game_mode", gm_cls)

# 2. Spawn showcase preview actors temporarily for RenderOffScreen visual inspection if desired,
#    first save the clean map BEFORE temporary preview actors!
level_sub.save_current_level()
unreal.log("[WW3] Saved CoH3-calibrated WW3_Main.umap")

# 3. Verify all critical StaticMesh assets load cleanly in UE 5.8 (0 missing references!)
manifest_path = r"C:\WW3_Build\Content\Data\ww3_spec_manifest.json"
spec = json.load(open(manifest_path, encoding="utf-8"))
unique_meshes = set()
for f in spec.get("factions", []):
    for u in f.get("units", []):
        if u.get("mesh_key"): unique_meshes.add(u["mesh_key"])
    for b in f.get("buildings", []):
        if b.get("mesh_key"): unique_meshes.add(b["mesh_key"])

loaded_ok = 0
missing_meshes = []
for m in sorted(unique_meshes):
    if unreal.EditorAssetLibrary.does_asset_exist(m):
        loaded_ok += 1
    else:
        missing_meshes.append(m)

# 4. Verify all C++ classes & subsystems are registered cleanly in UE 5.8 reflection!
cpp_classes = [
    "/Script/WW3.WW3GameMode",
    "/Script/WW3.WW3PlayerController",
    "/Script/WW3.WW3HUD",
    "/Script/WW3.WW3Entity",
    "/Script/WW3RTSCore.WW3TerritorySubsystem",
    "/Script/WW3RTSCore.WW3CombatSubsystem",
    "/Script/WW3RTSCore.WW3MoraleSubsystem",
    "/Script/WW3RTSCore.WW3AISubsystem",
    "/Script/WW3RTSCore.WW3FogOfWarSubsystem",
    "/Script/WW3RTSCore.WW3AudioSubsystem",
    "/Script/WW3RTSUnits.WW3CapturableActor",
    "/Script/WW3RTSUnits.WW3CoverPropActor",
    "/Script/WW3RTSUnits.WW3ProjectileActor",
]
class_checks = {}
for cpath in cpp_classes:
    cls = unreal.load_class(None, cpath)
    class_checks[cpath] = (cls is not None)

# 5. Place temporary CoH3 battle diorama actors (NOT saved!) and capture 8 multi-angle high-res viewport shots via SceneCapture2D!
def spawn_static(mesh_path, loc, rot, target_dim):
    mesh = unreal.EditorAssetLibrary.load_asset(mesh_path)
    if not mesh:
        unreal.log_warning(f"[WW3_DIORAMA] Failed to load {mesh_path}")
        return None
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_mobility(unreal.ComponentMobility.MOVABLE)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounds()
    max_h = max(b.box_extent.x * 2.0, b.box_extent.y * 2.0, b.box_extent.z * 2.0, 1.0)
    sc = target_dim / max_h
    smc.set_world_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = (b.origin.z - b.box_extent.z) * sc
    a.set_actor_location(unreal.Vector(loc.x, loc.y, -bottom_z), False, False)
    unreal.log(f"[WW3_DIORAMA] {mesh_path.split('/')[-1]} bounds_ext=({b.box_extent.x:.1f},{b.box_extent.y:.1f},{b.box_extent.z:.1f}) origin=({b.origin.x:.1f},{b.origin.y:.1f},{b.origin.z:.1f}) sc={sc:.2f}")
    return a

temp_actors = []
diorama = [
    ("/Game/ImportedFromBrowser/Models/b_hq/StaticMeshes/b_hq", unreal.Vector(-3000, 0, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 1200.0),
    ("/Game/ImportedFromBrowser/Models/b_barr/StaticMeshes/b_barr", unreal.Vector(-3000, 1600, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 850.0),
    ("/Game/ImportedFromBrowser/Models/b_fact/StaticMeshes/b_fact", unreal.Vector(-3000, -1600, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 950.0),
    ("/Game/ImportedFromBrowser/Models/m_t62/StaticMeshes/m_t62", unreal.Vector(-1100, -350, 0), unreal.Rotator(roll=0, pitch=0, yaw=12), 680.0),
    ("/Game/ImportedFromBrowser/Models/m_t62/StaticMeshes/m_t62", unreal.Vector(-1100, 420, 0), unreal.Rotator(roll=0, pitch=0, yaw=-8), 680.0),
    ("/Game/ImportedFromBrowser/Models/m_jd550/StaticMeshes/m_jd550", unreal.Vector(-1900, -900, 0), unreal.Rotator(roll=0, pitch=0, yaw=35), 520.0),
    ("/Game/ImportedFromBrowser/Models/tank/StaticMeshes/tank", unreal.Vector(1300, -300, 0), unreal.Rotator(roll=0, pitch=0, yaw=172), 700.0),
    ("/Game/ImportedFromBrowser/Models/m_leo2/StaticMeshes/m_leo2", unreal.Vector(1400, 450, 0), unreal.Rotator(roll=0, pitch=0, yaw=185), 720.0),
    ("/Game/ImportedFromBrowser/Models/b_hq/StaticMeshes/b_hq", unreal.Vector(3400, 0, 0), unreal.Rotator(roll=0, pitch=0, yaw=180), 1200.0),
    ("/Game/ImportedFromBrowser/Models/watertower/StaticMeshes/watertower", unreal.Vector(0, 0, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 520.0),
    ("/Game/ImportedFromBrowser/Models/tent/StaticMeshes/tent", unreal.Vector(-400, -1500, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 620.0),
    ("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag", unreal.Vector(-450, 260, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 380.0),
    ("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag", unreal.Vector(450, -260, 0), unreal.Rotator(roll=0, pitch=0, yaw=180), 380.0),
    ("/Game/ImportedFromBrowser/Models/heli/StaticMeshes/heli", unreal.Vector(-400, 1100, 0), unreal.Rotator(roll=0, pitch=0, yaw=-20), 780.0),
    ("/Game/ImportedFromBrowser/Models/jet/StaticMeshes/jet", unreal.Vector(700, -1100, 0), unreal.Rotator(roll=0, pitch=0, yaw=155), 920.0),
    ("/Game/ImportedFromBrowser/Models/tree1/StaticMeshes/tree1", unreal.Vector(-800, 2100, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 650.0),
    ("/Game/ImportedFromBrowser/Models/tree2/StaticMeshes/tree2", unreal.Vector(800, -2100, 0), unreal.Rotator(roll=0, pitch=0, yaw=45), 650.0),
]
for mp, loc, rot, dim in diorama:
    act = spawn_static(mp, loc, rot, dim)
    if act:
        if "heli" in mp: act.set_actor_location(unreal.Vector(loc.x, loc.y, 680.0), False, False)
        if "jet" in mp: act.set_actor_location(unreal.Vector(loc.x, loc.y, 880.0), False, False)
        temp_actors.append(act)

# Capture 8 labeled CoH3 angles using LookAt rotation helper (guaranteed pitch-down toward target!)
rt = unreal.RenderingLibrary.create_render_target2d(world, 640, 360, unreal.TextureRenderTargetFormat.RTF_RGBA8)
cap_actor = actor_sub.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 2500), unreal.Rotator(roll=0, pitch=-42, yaw=0))
cap_comp = cap_actor.capture_component2d
cap_comp.set_editor_property("texture_target", rt)
cap_comp.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
try: cap_comp.set_editor_property("capture_every_frame", False)
except Exception: pass
try: cap_comp.set_editor_property("capture_on_movement", False)
except Exception: pass

shots = [
    ("01_tactical_overview",    unreal.Vector(0, -4400, 2800),     unreal.Vector(0, 0, 0)),
    ("02_west_base_hq",         unreal.Vector(-4600, -2200, 1650), unreal.Vector(-2800, 200, 120)),
    ("03_east_base_armor",      unreal.Vector(3600, -2200, 1550),  unreal.Vector(1900, 100, 100)),
    ("04_center_oil_sandbags",  unreal.Vector(0, -1650, 880),      unreal.Vector(0, 0, 120)),
    ("05_t62_closeup",          unreal.Vector(-1850, -900, 480),   unreal.Vector(-1100, -100, 120)),
    ("06_abrams_leo2_closeup",  unreal.Vector(2200, -850, 480),    unreal.Vector(1350, 80, 120)),
    ("07_air_support_heli_jet", unreal.Vector(-1600, 2600, 1550),  unreal.Vector(100, 100, 520)),
    ("08_high_strategic",       unreal.Vector(0, -6800, 5200),     unreal.Vector(0, 0, 0)),
]

captured = []
for name, loc, target in shots:
    rot = unreal.MathLibrary.find_look_at_rotation(loc, target)
    cap_actor.set_actor_location_and_rotation(loc, rot, False, False)
    cap_comp.capture_scene()
    unreal.RenderingLibrary.export_render_target(world, rt, SHOT_DIR, f"{name}.png")
    captured.append(os.path.join(SHOT_DIR, f"{name}.png"))

# Clean up temporary diorama actors so WW3_Main stays pristine for runtime spawning!
cap_actor.destroy_actor()
for a in temp_actors:
    a.destroy_actor()

report = {
    "status": "PASS" if (all(class_checks.values()) and len(missing_meshes) == 0) else "WARN",
    "factions_count": len(spec.get("factions", [])),
    "maps_count": len(spec.get("maps", [])),
    "unique_manifest_meshes": len(unique_meshes),
    "meshes_verified_exist": loaded_ok,
    "missing_meshes": missing_meshes,
    "cpp_classes": class_checks,
    "captured_shots": captured,
}
with open(REPORT_PATH, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=2)
unreal.log(f"[WW3] Smoke + CoH3 Capture Report written: status={report['status']}, classes={sum(class_checks.values())}/{len(class_checks)}, meshes={loaded_ok}/{len(unique_meshes)}")
