import unreal
unreal.EditorLevelLibrary.load_level("/Game/Maps/WW3_Main")
sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 500), unreal.Rotator(-45, 35, 0))
sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 500))
sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
sub.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(0, 0, 200))
floor = sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube")
if mesh:
    floor.static_mesh_component.set_static_mesh(mesh)
    floor.set_actor_scale3d(unreal.Vector(200, 200, 1))
unreal.EditorLevelLibrary.save_current_level()
