r"""
Phase 3 Level Builder:
1. Creates /Game/Maps/L_MainMenu with WorldSettings.default_game_mode = AWW3MainMenuGameMode
   and a calm, sunlit CoH3 war-room battlefield staging diorama (zero live combat) using certified Nanite assets.
2. Configures /Game/Maps/WW3_Main with WorldSettings.default_game_mode = AWW3GameMode
   and guarantees a NavMeshBoundsVolume covers the full 520m x 420m battlefield.
"""
import unreal

eal = unreal.EditorAssetLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def spawn_diorama_prop(mesh_pkg, loc, rot, target_dim_cm):
    if not eal.does_asset_exist(mesh_pkg):
        return None
    mesh = eal.load_asset(mesh_pkg)
    if not isinstance(mesh, unreal.StaticMesh):
        return None
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, rot)
    smc = a.static_mesh_component
    smc.set_mobility(unreal.ComponentMobility.MOVABLE)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounding_box()
    sz = b.max - b.min
    max_d = max(float(sz.x), float(sz.y), float(sz.z), 1.0)
    sc = target_dim_cm / max_d
    a.set_actor_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = float(b.min.z) * sc
    a.set_actor_location(unreal.Vector(loc.x, loc.y, loc.z - bottom_z), False, False)
    return a


def build_main_menu_level():
    map_path = "/Game/Maps/L_MainMenu"
    level_sub.new_level(map_path)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    # Bind dedicated GM_MainMenu (AWW3MainMenuGameMode) directly on L_MainMenu WorldSettings
    gm_cls = unreal.load_class(None, "/Script/WW3.WW3MainMenuGameMode")
    ws = world.get_world_settings()
    if ws and gm_cls:
        ws.set_editor_property("default_game_mode", gm_cls)
        unreal.log(f"[WW3 Phase3] Set L_MainMenu DefaultGameMode = {gm_cls.get_name()}")

    # Sunlit CoH3 golden-hour war-room diorama lighting & sky
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 1200))
    if sun:
        sun.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=-32.0, yaw=-48.0), False)
        sun.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        sun.light_component.set_intensity(10.5)
        sun.light_component.set_light_color(unreal.LinearColor(1.0, 0.93, 0.80, 1.0))
        sun.light_component.set_editor_property("atmosphere_sun_light", True)

    actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))

    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 800))
    if sky:
        sky.light_component.set_mobility(unreal.ComponentMobility.MOVABLE)
        sky.light_component.set_editor_property("real_time_capture", True)
        sky.light_component.set_intensity(1.5)

    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0, 0, 120))
    if fog:
        fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
        if fc:
            fc.set_editor_property("fog_density", 0.0045)
            fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.74, 0.66, 0.52, 1.0))

    # PostProcessVolume (CoH3 warm cinematic ACES tone + balanced exposure)
    ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0, 0, 0))
    if ppv:
        ppv.set_editor_property("unbound", True)
        pps = ppv.get_editor_property("settings")
        pps.set_editor_property("override_auto_exposure_bias", True)
        pps.set_editor_property("auto_exposure_bias", 0.35)
        ppv.set_editor_property("settings", pps)

    # Terrain ground plane using CoH3 Poly Haven PBR terrain material
    plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")
    terr_mat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain") or eal.load_asset("/Game/Materials/M_WW3_DesertGround")
    ground = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
    if ground and plane_mesh:
        ground.set_actor_label("WW3_MenuDiorama_Ground")
        ground.static_mesh_component.set_static_mesh(plane_mesh)
        ground.set_actor_scale3d(unreal.Vector(400.0, 400.0, 1.0))
        if terr_mat:
            ground.static_mesh_component.set_material(0, terr_mat)

    # Asphalt road strip across diorama
    road_mat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Road")
    road = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(650.0, 0.0, 2.0))
    if road and plane_mesh and road_mat:
        road.set_actor_label("WW3_MenuDiorama_Road")
        road.static_mesh_component.set_static_mesh(plane_mesh)
        road.set_actor_scale3d(unreal.Vector(140.0, 9.5, 1.0))
        road.static_mesh_component.set_material(0, road_mat)

    # Tasteful military staging diorama (offset to right of screen so left CommonUI hub stays crystal-clear)
    diorama_items = [
        ("/Game/ImportedFromBrowser/Models/m_abrams/m_abrams/StaticMeshes/m_abrams", unreal.Vector(520, 280, 0), unreal.Rotator(roll=0, pitch=0, yaw=-25), 820.0),
        ("/Game/ImportedFromBrowser/Models/m_leo2/m_leo2/StaticMeshes/m_leo2", unreal.Vector(1150, -340, 0), unreal.Rotator(roll=0, pitch=0, yaw=18), 820.0),
        ("/Game/ImportedFromBrowser/Models/m_t72/m_t72/StaticMeshes/m_t72", unreal.Vector(1850, 420, 0), unreal.Rotator(roll=0, pitch=0, yaw=155), 800.0),
        ("/Game/ImportedFromBrowser/Models/b_fact_me/b_fact_me/StaticMeshes/b_fact_me", unreal.Vector(1650, -980, 0), unreal.Rotator(roll=0, pitch=0, yaw=-15), 1450.0),
        ("/Game/ImportedFromBrowser/Models/m_ural/m_ural/StaticMeshes/m_ural", unreal.Vector(920, -780, 0), unreal.Rotator(roll=0, pitch=0, yaw=40), 660.0),
        ("/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose", unreal.Vector(420, -140, 0), unreal.Rotator(roll=0, pitch=0, yaw=-35), 180.0),
        ("/Game/ImportedFromBrowser/Models/sol_m_pose/sol_m_pose/StaticMeshes/sol_m_pose", unreal.Vector(510, -210, 0), unreal.Rotator(roll=0, pitch=0, yaw=-20), 180.0),
        ("/Game/ImportedFromBrowser/Models/sandbag/StaticMeshes/sandbag", unreal.Vector(640, -190, 0), unreal.Rotator(roll=0, pitch=0, yaw=65), 320.0),
        ("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier", unreal.Vector(340, 480, 0), unreal.Rotator(roll=0, pitch=0, yaw=12), 220.0),
        ("/Game/Assets/Photogrammetry/ph_concrete_road_barrier_02/concrete_road_barrier_02_1k/StaticMeshes/ph_concrete_road_barrier_02", unreal.Vector(580, 510, 0), unreal.Rotator(roll=0, pitch=0, yaw=8), 220.0),
        ("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01", unreal.Vector(820, -560, 0), unreal.Rotator(roll=0, pitch=0, yaw=0), 115.0),
        ("/Game/Assets/Photogrammetry/ph_ammo_box/ammo_box_1k/StaticMeshes/ammo_box", unreal.Vector(590, -140, 0), unreal.Rotator(roll=0, pitch=0, yaw=22), 55.0),
        ("/Game/Assets/Photogrammetry/ph_metal_jerrycan_green/metal_jerrycan_green_1k/StaticMeshes/metal_jerrycan_green_body", unreal.Vector(760, -520, 0), unreal.Rotator(roll=0, pitch=0, yaw=-30), 65.0),
        ("/Game/ImportedFromBrowser/Models/m_apache/StaticMeshes/m_apache_node_1", unreal.Vector(1350, 720, 680), unreal.Rotator(roll=6, pitch=-4, yaw=-135), 1100.0),
    ]
    placed = 0
    for mp, loc, rot, dim in diorama_items:
        a = spawn_diorama_prop(mp, loc, rot, dim)
        if a:
            if loc.z > 100.0:
                a.set_actor_location(loc, False, False)
            placed += 1

    # PlayerStart for camera pawn
    actor_sub.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, 100))

    level_sub.save_current_level()
    unreal.log(f"[WW3 Phase3] Built & saved /Game/Maps/L_MainMenu with {placed} certified diorama assets + GM_MainMenu!")


def configure_battle_level():
    map_path = "/Game/Maps/WW3_Main"
    level_sub.load_level(map_path)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    # Explicitly bind AWW3GameMode on WW3_Main so traveling from L_MainMenu launches the RTS match!
    gm_cls = unreal.load_class(None, "/Script/WW3.WW3GameMode")
    ws = world.get_world_settings()
    if ws and gm_cls:
        ws.set_editor_property("default_game_mode", gm_cls)
        unreal.log(f"[WW3 Phase3] Set WW3_Main DefaultGameMode = {gm_cls.get_name()}")

    # Ensure NavMeshBoundsVolume exists covering the full battlefield
    has_nav = False
    for a in actor_sub.get_all_level_actors():
        if a.get_class().get_name() == "NavMeshBoundsVolume":
            has_nav = True
            a.set_actor_scale3d(unreal.Vector(280.0, 220.0, 30.0))
            break
    if not has_nav:
        nav = actor_sub.spawn_actor_from_class(unreal.NavMeshBoundsVolume, unreal.Vector(0, 0, 200))
        if nav:
            nav.set_actor_label("WW3_Battlefield_NavMesh")
            nav.set_actor_scale3d(unreal.Vector(280.0, 220.0, 30.0))
            unreal.log("[WW3 Phase3] Spawned WW3_Battlefield_NavMesh (NavMeshBoundsVolume) on WW3_Main!")

    level_sub.save_current_level()
    unreal.log("[WW3 Phase3] Saved /Game/Maps/WW3_Main cleanly.")


def main():
    build_main_menu_level()
    configure_battle_level()


if __name__ == "__main__":
    main()
