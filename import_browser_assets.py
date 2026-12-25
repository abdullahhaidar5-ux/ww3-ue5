import os
import unreal

base_dir = r"C:\WW3_Build\Content\ImportedFromBrowser"
mapping = {
    "Models": "/Game/ImportedFromBrowser/Models",
    r"UI\Portraits": "/Game/ImportedFromBrowser/UI/Portraits",
    r"Audio\Music": "/Game/ImportedFromBrowser/Audio/Music",
}
exts = {".fbx", ".glb", ".gltf", ".obj", ".png", ".jpg", ".jpeg", ".webp", ".wav", ".ogg", ".mp3"}

tasks = []
for sub, dest in mapping.items():
    src_dir = os.path.join(base_dir, sub)
    if not os.path.isdir(src_dir):
        continue
    for root, _, files in os.walk(src_dir):
        for f in files:
            if os.path.splitext(f)[1].lower() in exts:
                t = unreal.AssetImportTask()
                t.filename = os.path.join(root, f)
                t.destination_path = dest
                t.automated = True
                t.replace_existing = True
                t.save = True
                tasks.append(t)

if tasks:
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    unreal.EditorAssetLibrary.save_directory("/Game/ImportedFromBrowser", only_if_is_dirty=False, recursive=True)
    unreal.log(f"Imported {len(tasks)} browser assets.")
else:
    unreal.log("No supported browser assets found to import.")
