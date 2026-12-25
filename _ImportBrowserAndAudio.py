import os
import unreal

project_dir = os.environ.get("WW3_PROJECT_DIR", r"C:\WW3_Build")
wav_root = os.path.join(project_dir, "_WavStaging")
imported_dir = os.path.join(project_dir, "Content", "ImportedFromBrowser")

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
tasks = []

def queue_import(src_file, dest_path):
    task = unreal.AssetImportTask()
    task.filename = src_file
    task.destination_path = dest_path
    task.automated = True
    task.save = True
    task.replace_existing = True
    tasks.append(task)

for sub in ("Music", "SFX", "VO"):
    sub_dir = os.path.join(wav_root, sub)
    if not os.path.isdir(sub_dir):
        continue
    for root, _, files in os.walk(sub_dir):
        for name in files:
            if name.lower().endswith(".wav"):
                full_path = os.path.join(root, name)
                rel_dir = os.path.relpath(root, sub_dir)
                ue_dest = f"/Game/Audio/{sub}"
                if rel_dir and rel_dir != ".":
                    ue_dest += "/" + rel_dir.replace("\\", "/")
                queue_import(full_path, ue_dest)

if os.path.isdir(imported_dir):
    for root, _, files in os.walk(imported_dir):
        for name in files:
            if name.lower().endswith(".png"):
                full_path = os.path.join(root, name)
                rel_dir = os.path.relpath(root, imported_dir)
                ue_dest = "/Game/ImportedFromBrowser"
                if rel_dir and rel_dir != ".":
                    ue_dest += "/" + rel_dir.replace("\\", "/")
                queue_import(full_path, ue_dest)

if tasks:
    unreal.log(f"Importing {len(tasks)} assets into Unreal...")
    asset_tools.import_assets_automated(tasks)
else:
    unreal.log("No WAV or PNG files found to import.")
