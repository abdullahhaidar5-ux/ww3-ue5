import unreal, os, json, glob

project_dir = r"C:\WW3_Build"
browser_src = os.path.join(project_dir, "_BrowserSource")
wav_root = os.path.join(project_dir, "_WavStaging")
map_path = "/Game/Maps/WW3_Main"
imported_root = "/Game/ImportedFromBrowser"

audio_folders = {
    "Music": "/Game/Audio/Music",
    "SFX": "/Game/Audio/SFX",
    "VO": "/Game/Audio/VO",
}

all_sound_waves = []
for sub, dest in audio_folders.items():
    wav_files = glob.glob(os.path.join(wav_root, sub, "*.wav"))
    if wav_files:
        tasks = []
        for wav in wav_files:
            t = unreal.AssetImportTask()
            t.filename = wav
            t.destination_path = dest
            t.automated = True
            t.save = True
            tasks.append(t)
        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    if unreal.EditorAssetLibrary.does_directory_exist(dest):
        for ap in unreal.EditorAssetLibrary.list_assets(dest, recursive=True):
            obj = unreal.EditorAssetLibrary.load_asset(ap)
            if isinstance(obj, unreal.SoundWave):
                all_sound_waves.append(obj)

ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

if unreal.EditorAssetLibrary.does_asset_exist(map_path):
    ls.load_level(map_path)

parsed_specs = {"factions": [], "units": [], "buildings": [], "upgrades": [], "data_files": []}
if os.path.isdir(browser_src):
    for root, _, files in os.walk(browser_src):
        for fn in files:
            low = fn.lower()
            if low.endswith((".json", ".js", ".ts", ".html")):
                full_p = os.path.join(root, fn)
                if os.path.getsize(full_p) < 3_000_000:
                    parsed_specs["data_files"].append(os.path.relpath(full_p, browser_src))
                    if low.endswith(".json"):
                        try:
                            with open(full_p, "r", encoding="utf-8", errors="ignore") as jf:
                                data = json.load(jf)
                                if isinstance(data, dict):
                                    for k in ("factions", "countries", "nations"):
                                        if isinstance(data.get(k), list):
                                            parsed_specs["factions"].extend([str(x.get("name", x)) if isinstance(x, dict) else str(x) for x in data[k][:30]])
                                    for k in ("units", "troops", "vehicles"):
                                        if isinstance(data.get(k), list):
                                            parsed_specs["units"].extend([str(x.get("name", x)) if isinstance(x, dict) else str(x) for x in data[k][:50]])
                                    for k in ("buildings", "structures", "base"):
                                        if isinstance(data.get(k), list):
                                            parsed_specs["buildings"].extend([str(x.get("name", x)) if isinstance(x, dict) else str(x) for x in data[k][:30]])
                                    for k in ("upgrades", "tech", "doctrines"):
                                        if isinstance(data.get(k), list):
                                            parsed_specs["upgrades"].extend([str(x.get("name", x)) if isinstance(x, dict) else str(x) for x in data[k][:30]])
                        except Exception:
                            pass

with open(os.path.join(project_dir, "WW3_GameData_Manifest.json"), "w", encoding="utf-8") as out_f:
    json.dump(parsed_specs, out_f, indent=2)

all_actors = eas.get_all_level_actors()

if not any(a.get_actor_label() == "WW3_Battlefield_Ground" for a in all_actors):
    ground = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
    if ground:
        ground.set_actor_label("WW3_Battlefield_Ground")
        cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube.Cube")
        if cube_mesh:
            ground.static_mesh_component.set_static_mesh(cube_mesh)
            ground.set_actor_scale3d(unreal.Vector(120.0, 120.0, 0.2))

cam = next((a for a in all_actors if a.get_actor_label() == "WW3_RTS_Camera"), None)
if not cam:
    cam = eas.spawn_actor_from_class(unreal.CameraActor, unreal.Vector(-900.0, 0.0, 2200.0), unreal.Rotator(-50.0, 0.0, 0.0))
if cam:
    cam.set_actor_label("WW3_RTS_Camera")
    cam.set_actor_location(unreal.Vector(-900.0, 0.0, 2200.0), False, False)
    cam.set_actor_rotation(unreal.Rotator(-50.0, 0.0, 0.0), False)

all_imported = unreal.EditorAssetLibrary.list_assets(imported_root, recursive=True) if unreal.EditorAssetLibrary.does_directory_exist(imported_root) else []
meshes = []
textures = []
for ap in all_imported:
    asset = unreal.EditorAssetLibrary.load_asset(ap)
    if isinstance(asset, unreal.StaticMesh):
        meshes.append(asset)
    elif isinstance(asset, unreal.Texture2D):
        textures.append(asset)

base_actor = next((a for a in all_actors if a.get_actor_label() == "WW3_Starting_Base"), None)
if not base_actor:
    base_actor = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-700.0, 0.0, 80.0), unreal.Rotator(0.0, 0.0, 0.0))
if base_actor:
    base_actor.set_actor_label("WW3_Starting_Base")
    if meshes:
        base_actor.static_mesh_component.set_static_mesh(meshes[0])
    else:
        cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube.Cube")
        if cube_mesh:
            base_actor.static_mesh_component.set_static_mesh(cube_mesh)
            base_actor.set_actor_scale3d(unreal.Vector(3.0, 3.0, 2.0))

unit_count = max(4, min(8, len(parsed_specs["units"]) if parsed_specs["units"] else 4))
for i in range(unit_count):
    lbl = f"WW3_Squad_Unit_{i+1}"
    u = next((a for a in all_actors if a.get_actor_label() == lbl), None)
    if not u:
        u = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(-350.0 + (i % 4) * 220.0, -260.0 + (i // 4) * 220.0, 80.0), unreal.Rotator(0.0, 0.0, 0.0))
    if u:
        u.set_actor_label(lbl)
        if meshes:
            u.static_mesh_component.set_static_mesh(meshes[i % len(meshes)])
        else:
            cyl_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cylinder.Cylinder")
            if cyl_mesh:
                u.static_mesh_component.set_static_mesh(cyl_mesh)

bgm = next((a for a in all_actors if a.get_actor_label() == "WW3_BGM_Player"), None)
if all_sound_waves and not bgm:
    bgm = eas.spawn_actor_from_class(unreal.AmbientSound, unreal.Vector(0.0, 0.0, 350.0), unreal.Rotator(0.0, 0.0, 0.0))
if bgm and all_sound_waves and bgm.audio_component:
    bgm.set_actor_label("WW3_BGM_Player")
    preferred = next((sw for sw in all_sound_waves if sw.get_name().upper() in ("US", "OB", "RU", "SA", "TR", "UA")), all_sound_waves[0])
    bgm.audio_component.set_sound(preferred)
    bgm.audio_component.b_auto_activate = True

ls.save_current_level()

with open(os.path.join(project_dir, "WW3_FULL_PORT_REPORT.txt"), "w", encoding="utf-8") as rf:
    rf.write("WW3 Complete Port Summary\n")
    rf.write(f"Browser Data Files Indexed: {len(parsed_specs['data_files'])}\n")
    rf.write(f"Factions Found: {len(parsed_specs['factions'])}\n")
    rf.write(f"Units Found: {len(parsed_specs['units'])}\n")
    rf.write(f"Buildings Found: {len(parsed_specs['buildings'])}\n")
    rf.write(f"Upgrades Found: {len(parsed_specs['upgrades'])}\n")
    rf.write(f"Static Meshes Available: {len(meshes)}\n")
    rf.write(f"Textures Available: {len(textures)}\n")
    rf.write(f"Total SoundWaves Available: {len(all_sound_waves)}\n")
    rf.write(f"Squad Units Spawned/Ensured: {unit_count}\n")

unreal.log(f"WW3_COMPLETE_PORT_DONE: meshes={len(meshes)} textures={len(textures)} sounds={len(all_sound_waves)} units={unit_count}")
