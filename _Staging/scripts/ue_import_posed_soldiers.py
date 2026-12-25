import os, json
import unreal

IN_DIR = r"C:\WW3_Build\_Staging\Converted\Models_StaticSoldiers"
asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
eal = unreal.EditorAssetLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

tasks = []
for fn in sorted(os.listdir(IN_DIR)):
    if not fn.endswith(".glb"): continue
    stem = os.path.splitext(fn)[0]
    dest = f"/Game/ImportedFromBrowser/Models/{stem}"
    t = unreal.AssetImportTask()
    t.filename = os.path.join(IN_DIR, fn)
    t.destination_path = dest
    t.destination_name = stem
    t.replace_existing = True
    t.automated = True
    t.save = True
    tasks.append(t)

if tasks:
    asset_tools.import_asset_tasks(tasks)

posed_meshes = {}
for stem in ["sol_m_pose", "sol_e_pose", "sol_w_pose"]:
    dest = f"/Game/ImportedFromBrowser/Models/{stem}"
    found = []
    if eal.does_directory_exist(dest):
        for a in eal.list_assets(dest, recursive=True, include_folder=False):
            d = eal.find_asset_data(a)
            cn = str(d.asset_class_path.asset_name) if hasattr(d, "asset_class_path") else str(d.asset_class)
            if cn == "StaticMesh":
                pkg = a.split(".")[0]
                m = eal.load_asset(pkg)
                b = m.get_bounds() if m else None
                unreal.log(f"[POSED_SOL] {stem} -> {pkg} ext=({b.box_extent.x:.1f},{b.box_extent.y:.1f},{b.box_extent.z:.1f})" if b else f"[POSED_SOL] {stem} -> {pkg}")
                found.append(pkg)
    posed_meshes[stem] = found

with open(r"C:\WW3_Build\_Staging\Logs\posed_soldiers.json", "w", encoding="utf-8") as f:
    json.dump(posed_meshes, f, indent=2)

# Remove cartoonish smooth green balloon trees (tree1/tree2) from WW3_Main.umap and replace with realistic sandbag/barrel/concrete fortifications!
level_sub.load_level("/Game/Maps/WW3_Main")
removed_trees = 0
for a in list(actor_sub.get_all_level_actors()):
    if "BaseTree" in a.get_actor_label():
        a.destroy_actor()
        removed_trees += 1

barrel_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/barrel/StaticMeshes/barrel")
cont_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/container/StaticMeshes/container")
fence_mesh = eal.load_asset("/Game/ImportedFromBrowser/Models/fence/StaticMeshes/fence")

def place_static(label, mesh, loc, yaw, target_dim):
    if not mesh: return
    a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, loc, unreal.Rotator(roll=0, pitch=0, yaw=yaw))
    a.set_actor_label(label)
    smc = a.get_component_by_class(unreal.StaticMeshComponent)
    smc.set_mobility(unreal.ComponentMobility.STATIC)
    smc.set_static_mesh(mesh)
    b = mesh.get_bounds()
    max_d = max(b.box_extent.x * 2.0, b.box_extent.y * 2.0, b.box_extent.z * 2.0, 1.0)
    sc = target_dim / max_d
    smc.set_world_scale3d(unreal.Vector(sc, sc, sc))
    bottom_z = (b.origin.z - b.box_extent.z) * sc
    a.set_actor_location(unreal.Vector(loc.x, loc.y, -bottom_z), False, False)

for side, bx in [("W", -11000.0), ("E", 11000.0)]:
    fwd = 1.0 if side == "W" else -1.0
    place_static(f"WW3_Env_DepotCont_{side}", cont_mesh, unreal.Vector(bx + 1700.0 * fwd, -1450.0, 0), 15.0, 560.0)
    place_static(f"WW3_Env_FuelBarrels1_{side}", barrel_mesh, unreal.Vector(bx + 1950.0 * fwd, -1100.0, 0), 40.0, 140.0)
    place_static(f"WW3_Env_FuelBarrels2_{side}", barrel_mesh, unreal.Vector(bx + 2050.0 * fwd, -1040.0, 0), 120.0, 140.0)
    place_static(f"WW3_Env_Fence_{side}", fence_mesh, unreal.Vector(bx + 1600.0 * fwd, 1450.0, 0), 0.0, 480.0)

level_sub.save_current_level()
unreal.log(f"[POSED_SOL] Replaced {removed_trees} cartoon trees with military supply containers, fuel barrels & fences.")
