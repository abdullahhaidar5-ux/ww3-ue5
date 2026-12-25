import os
import unreal

src_root = os.path.join(unreal.Paths.project_content_dir(), "ImportedFromBrowser")
valid_ext = {".png", ".jpg", ".jpeg", ".wav", ".ogg", ".mp3", ".fbx", ".glb", ".gltf"}
mesh_ext  = {".fbx", ".glb", ".gltf"}
tasks = []

if os.path.isdir(src_root):
    for root, _, files in os.walk(src_root):
        for f in files:
            ext = os.path.splitext(f)[1].lower()
            if ext in valid_ext:
                full_path = os.path.join(root, f)
                rel_dir = os.path.relpath(root, src_root).replace("\\", "/")
                dest_path = "/Game/ImportedFromBrowser" if rel_dir == "." else f"/Game/ImportedFromBrowser/{rel_dir}"

                task = unreal.AssetImportTask()
                task.filename = full_path
                task.destination_path = dest_path
                task.automated = True
                task.replace_existing = True
                task.save = True

                if ext in mesh_ext:
                    opts = unreal.FbxImportUI()
                    opts.import_mesh = True
                    opts.import_materials = True
                    opts.import_textures = True
                    opts.static_mesh_import_data.build_nanite = True
                    opts.static_mesh_import_data.combine_meshes = True
                    task.options = opts

                tasks.append(task)

if tasks:
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks(tasks)
    unreal.log(f"Auto-imported {len(tasks)} browser assets (Nanite enabled for 3D meshes).")
