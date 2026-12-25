import unreal, os, glob, json

project_dir = r"C:\WW3_Build"
browser_src = os.path.join(project_dir, "_BrowserSource")
wav_root = os.path.join(project_dir, "_WavStaging")
map_path = "/Game/Maps/WW3_Main"
imported_root = "/Game/ImportedFromBrowser"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()

# 1. Import audio WAVs into /Game/Audio/Music, SFX, VO
audio_map = {
    "Music": "/Game/Audio/Music",
    "SFX": "/Game/Audio/SFX",
    "VO": "/Game/Audio/VO",
}
imported_sounds = []
for sub, dest in audio_map.items():
    wavs = glob.glob(os.path.join(wav_root, sub, "*.wav"))
    if wavs:
        tasks = []
        for w in wavs:
            t = unreal.AssetImportTask()
            t.filename = w
            t.destination_path = dest
            t.automated = True
            t.save = True
            tasks.append(t)
        asset_tools.import_asset_tasks(tasks)
    if unreal.EditorAssetLibrary.does_directory_exist(dest):
        for ap in unreal.EditorAssetLibrary.list_assets(dest, recursive=True):
            obj = unreal.EditorAssetLibrary.load_asset(ap)
            if isinstance(obj, unreal.SoundWave):
                imported_sounds.append(obj)

# 2. Import image/mesh/3D files from _BrowserSource into /Game/ImportedFromBrowser
media_exts = (".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tga", ".fbx", ".obj", ".gltf", ".glb")
media_tasks = []
if os.path.isdir(browser_src):
    for root, _, files in os.walk(browser_src):
        for fn in files:
            if fn.lower().endswith(media_exts):
                full_p = os.path.join(root, fn)
                rel_dir = os.path.relpath(root, browser_src)
                sub_pkg = "" if rel_dir == "." else "/" + rel_dir.replace("\\", "/").replace(" ", "_")
                dest_pkg = (imported_root + sub_pkg).strip("/")
                dest_pkg = "/" + dest_pkg
                t = unreal.AssetImportTask()
                t.filename = full_p
                t.destination_path = dest_pkg
                t.automated = True
                t.save = True
                media_tasks.append(t)

if media_tasks:
    for i in range(0, len(media_tasks), 100):
        asset_tools.import_asset_tasks(media_tasks[i:i+100])

# 3. Collect imported StaticMeshes & Texture2Ds
meshes = []
textures = []
if unreal.EditorAssetLibrary.does_directory_exist(imported_root):
    for ap in unreal.EditorAssetLibrary.list_assets(imported_root, recursive=True):
        obj = unreal.EditorAssetLibrary.load_asset(ap)
        if isinstance(obj, unreal.StaticMesh):
            meshes.append(obj)
        elif isinstance(obj, unreal.Texture2D):
            textures.append(obj)

# 4. Wire into /Game/Maps/WW3_Main
ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(map_path):
    ls.load_level(map_path)

all_actors = eas.get_all_level_actors()
base_actor = next((a for a in all_actors if a.get_actor_label() == "WW3_Starting_Base"), None)
if base_actor and meshes:
    base_actor.static_mesh_component.set_static_mesh(meshes[0])

squad = sorted([a for a in all_actors if a.get_actor_label().startswith("WW3_Squad_Unit_")], key=lambda x: x.get_actor_label())
for idx, u in enumerate(squad):
    if meshes:
        u.static_mesh_component.set_static_mesh(meshes[idx % len(meshes)])

if imported_sounds:
    bgm = next((a for a in all_actors if a.get_actor_label() == "WW3_BGM_Player"), None)
    if not bgm:
        bgm = eas.spawn_actor_from_class(unreal.AmbientSound, unreal.Vector(0.0, 0.0, 350.0), unreal.Rotator(0.0, 0.0, 0.0))
    if bgm and bgm.audio_component:
        bgm.set_actor_label("WW3_BGM_Player")
        bgm.audio_component.set_sound(imported_sounds[0])
        bgm.audio_component.b_auto_activate = True

ls.save_current_level()

report_path = os.path.join(project_dir, "WW3_IMPORT_EVERYTHING_REPORT.txt")
with open(report_path, "w", encoding="utf-8") as rf:
    rf.write("WW3 Import Everything Summary\n")
    rf.write(f"Media Import Tasks Attempted: {len(media_tasks)}\n")
    rf.write(f"StaticMeshes Imported/Found: {len(meshes)}\n")
    rf.write(f"Texture2Ds Imported/Found: {len(textures)}\n")
    rf.write(f"SoundWaves Imported/Found: {len(imported_sounds)}\n")

unreal.log(f"WW3_IMPORT_EVERYTHING_DONE: tasks={len(media_tasks)} meshes={len(meshes)} textures={len(textures)} sounds={len(imported_sounds)}")
