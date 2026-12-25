import unreal, os

project_dir = r"C:\WW3_Build"
map_path = "/Game/Maps/WW3_Main"
music_dir = "/Game/Audio/Music"

ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

if unreal.EditorAssetLibrary.does_asset_exist(map_path):
    ls.load_level(map_path)

all_actors = eas.get_all_level_actors()
if not any(isinstance(a, unreal.CameraActor) for a in all_actors):
    cam = eas.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(0.0, 0.0, 2400.0), unreal.Rotator(-55.0, 0.0, 0.0))
    if cam:
        cam.set_actor_label("WW3_RTS_Camera")

imported_meshes = [
    p for p in unreal.EditorAssetLibrary.list_assets("/Game/ImportedFromBrowser", recursive=True)
    if isinstance(unreal.EditorAssetLibrary.load_asset(p), unreal.StaticMesh)
]

if not any(a.get_actor_label() == "WW3_Starting_Base" for a in all_actors):
    base_actor = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-800.0, 0.0, 50.0), unreal.Rotator(0.0, 0.0, 0.0))
    if base_actor:
        base_actor.set_actor_label("WW3_Starting_Base")
        if imported_meshes:
            base_actor.static_mesh_component.set_static_mesh(unreal.EditorAssetLibrary.load_asset(imported_meshes[0]))

for idx in range(3):
    label = f"WW3_Squad_Unit_{idx+1}"
    if not any(a.get_actor_label() == label for a in all_actors):
        unit = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-400.0 + idx * 220.0, -300.0, 50.0), unreal.Rotator(0.0, 0.0, 0.0))
        if unit:
            unit.set_actor_label(label)
            if imported_meshes:
                unit.static_mesh_component.set_static_mesh(unreal.EditorAssetLibrary.load_asset(imported_meshes[idx % len(imported_meshes)]))

music_assets = []
if unreal.EditorAssetLibrary.does_directory_exist(music_dir):
    for asset_path in unreal.EditorAssetLibrary.list_assets(music_dir, recursive=True):
        obj = unreal.EditorAssetLibrary.load_asset(asset_path)
        if isinstance(obj, unreal.SoundWave):
            music_assets.append(obj)

if music_assets and not any(a.get_actor_label() == "WW3_BGM_Player" for a in all_actors):
    bgm = eas.spawn_actor_from_class(unreal.AmbientSound, unreal.Vector(0.0, 0.0, 300.0), unreal.Rotator(0.0, 0.0, 0.0))
    if bgm and bgm.audio_component:
        bgm.set_actor_label("WW3_BGM_Player")
        bgm.audio_component.set_sound(music_assets[0])
        bgm.audio_component.b_auto_activate = True

with open(os.path.join(project_dir, "WW3_WIRING_SUMMARY.txt"), "w", encoding="utf-8") as f:
    f.write(f"Imported Meshes Found: {len(imported_meshes)}\n")
    f.write(f"Music SoundWaves Found: {len(music_assets)}\n")
    for m in music_assets[:20]:
        f.write(f"  SoundWave: {m.get_name()}\n")

ls.save_current_level()
unreal.log(f"WW3_WIRED: meshes={len(imported_meshes)} music={len(music_assets)}")
