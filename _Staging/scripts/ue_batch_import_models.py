import os, json
import unreal

MODELS_DIR = r"C:\WW3_Build\_Staging\Converted\Models"
DEST_PATH = "/Game/ImportedFromBrowser/Models"
REPORT_PATH = r"C:\WW3_Build\_Staging\Logs\model_import_report.json"

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
editor_asset_lib = unreal.EditorAssetLibrary

glb_files = sorted([f for f in os.listdir(MODELS_DIR) if f.lower().endswith(".glb")])
tasks = []
skipped = []

for fname in glb_files:
    stem = os.path.splitext(fname)[0]
    target_asset = f"{DEST_PATH}/{stem}"
    if editor_asset_lib.does_asset_exist(target_asset):
        skipped.append(stem)
        continue
    task = unreal.AssetImportTask()
    task.filename = os.path.join(MODELS_DIR, fname)
    task.destination_path = DEST_PATH
    task.destination_name = stem
    task.replace_existing = True
    task.automated = True
    task.save = True
    tasks.append(task)

unreal.log(f"[WW3] Batch importing {len(tasks)} GLB models ({len(skipped)} already exist)...")
if tasks:
    asset_tools.import_asset_tasks(tasks)

# Verify imported StaticMeshes (and flatten sub-meshes or record actual paths)
imported_meshes = {}
all_assets = editor_asset_lib.list_assets(DEST_PATH, recursive=True, include_folder=False)
for a in all_assets:
    data = editor_asset_lib.find_asset_data(a)
    cls_name = str(data.asset_class_path.asset_name) if hasattr(data, "asset_class_path") else str(data.asset_class)
    if cls_name == "StaticMesh":
        pkg = a.split(".")[0]
        base = pkg.split("/")[-1]
        imported_meshes[base] = pkg

report = {
    "glb_total": len(glb_files),
    "tasks_run": len(tasks),
    "skipped": len(skipped),
    "static_meshes_found": len(imported_meshes),
    "mesh_map": imported_meshes,
}
with open(REPORT_PATH, "w", encoding="utf-8") as f:
    json.dump(report, f, indent=2)

unreal.EditorAssetLibrary.save_directory(DEST_PATH, only_if_is_dirty=True, recursive=True)
unreal.log(f"[WW3] Model import complete: {len(imported_meshes)} StaticMeshes verified.")
