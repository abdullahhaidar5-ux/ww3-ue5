import unreal, os

project_dir = r"C:\WW3_Build"
map_path = "/Game/Maps/WW3_Main"
map_disk = os.path.join(project_dir, "Content", "Maps", "WW3_Main.umap")

ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

if unreal.EditorAssetLibrary.does_asset_exist(map_path):
    ls.load_level(map_path)
else:
    os.makedirs(os.path.dirname(map_disk), exist_ok=True)
    ls.new_level(map_path)

all_actors = eas.get_all_level_actors()

if not any(isinstance(a, unreal.DirectionalLight) for a in all_actors):
    sun = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 2000.0), unreal.Rotator(-45.0, 25.0, 0.0))
    if sun:
        sun.set_actor_label("WW3_Sun")

if not any(isinstance(a, unreal.SkyAtmosphere) for a in all_actors):
    sky = eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
    if sky:
        sky.set_actor_label("WW3_Sky")

cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube.Cube")
cyl_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cylinder.Cylinder")

ground = next((a for a in all_actors if a.get_actor_label() == "WW3_Battlefield_Ground"), None)
if not ground:
    ground = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
if ground:
    ground.set_actor_label("WW3_Battlefield_Ground")
    if cube_mesh:
        ground.static_mesh_component.set_static_mesh(cube_mesh)
    ground.set_actor_scale3d(unreal.Vector(140.0, 140.0, 0.2))

base_actor = next((a for a in all_actors if a.get_actor_label() == "WW3_Starting_Base"), None)
if not base_actor:
    base_actor = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-700.0, 0.0, 80.0), unreal.Rotator(0.0, 0.0, 0.0))
if base_actor:
    base_actor.set_actor_label("WW3_Starting_Base")
    if cube_mesh:
        base_actor.static_mesh_component.set_static_mesh(cube_mesh)
    base_actor.set_actor_scale3d(unreal.Vector(3.0, 3.0, 2.0))

for i in range(4):
    lbl = f"WW3_Squad_Unit_{i+1}"
    u = next((a for a in all_actors if a.get_actor_label() == lbl), None)
    if not u:
        u = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-350.0 + i * 220.0, -260.0, 80.0), unreal.Rotator(0.0, 0.0, 0.0))
    if u:
        u.set_actor_label(lbl)
        if cyl_mesh:
            u.static_mesh_component.set_static_mesh(cyl_mesh)

cam = next((a for a in all_actors if a.get_actor_label() == "WW3_RTS_Camera"), None)
if not cam:
    cam = eas.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(-1100.0, -200.0, 1800.0), unreal.Rotator(-42.0, 8.0, 0.0))
if cam:
    cam.set_actor_label("WW3_RTS_Camera")
    cam.set_actor_location(unreal.Vector(-1100.0, -200.0, 1800.0), False, False)
    cam.set_actor_rotation(unreal.Rotator(-42.0, 8.0, 0.0), False)

ls.save_current_level()
unreal.log("WW3_MAIN_MAP_SAVED")
