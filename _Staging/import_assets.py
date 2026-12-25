import json
import os
import posixpath
import unreal

MANIFEST_PATH = r"C:\WW3_Build\_Staging\asset_manifest.json"
REPORT_PATH = r"C:\WW3_Build\_Staging\import_report.json"
MAP_PATH = "/Game/Maps/WW3_Main"


def import_manifest_assets():
    with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
        manifest = json.load(f)

    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tex_tasks = []
    aud_tasks = []

    for entry in manifest.get("textures", []):
        src = os.path.normpath(entry["file"])
        if not os.path.isfile(src):
            continue
        ue_path = entry["ue_path"]
        dest_dir = posixpath.dirname(ue_path)
        dest_name = posixpath.basename(ue_path)
        t = unreal.AssetImportTask()
        t.filename = src
        t.destination_path = dest_dir
        t.destination_name = dest_name
        t.replace_existing = True
        t.automated = True
        t.save = True
        tex_tasks.append((t, ue_path))

    for entry in manifest.get("audio", []):
        src = os.path.normpath(entry["file"])
        if not os.path.isfile(src):
            continue
        ue_path = entry["ue_path"]
        dest_dir = posixpath.dirname(ue_path)
        dest_name = posixpath.basename(ue_path)
        t = unreal.AssetImportTask()
        t.filename = src
        t.destination_path = dest_dir
        t.destination_name = dest_name
        t.replace_existing = True
        t.automated = True
        t.save = True
        aud_tasks.append((t, ue_path))

    if tex_tasks:
        asset_tools.import_asset_tasks([t for t, _ in tex_tasks])
    if aud_tasks:
        asset_tools.import_asset_tasks([t for t, _ in aud_tasks])

    tex_ok = sum(1 for _, p in tex_tasks if unreal.EditorAssetLibrary.does_asset_exist(p))
    aud_ok = sum(1 for _, p in aud_tasks if unreal.EditorAssetLibrary.does_asset_exist(p))
    unreal.log(f"WW3_IMPORT: textures={tex_ok}/{len(tex_tasks)} audio={aud_ok}/{len(aud_tasks)}")
    return {
        "textures_requested": len(tex_tasks),
        "textures_imported": tex_ok,
        "audio_requested": len(aud_tasks),
        "audio_imported": aud_ok,
        "existing_audio_preserved": len(manifest.get("skipped_audio_existing", [])),
    }


def setup_main_map():
    ls = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    eas = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        ls.load_level(MAP_PATH)
    else:
        ls.new_level(MAP_PATH)

    actors = eas.get_all_level_actors()

    # Clean out old static placeholder boxes/camera from earlier scripts so AWW3GameMode spawns live units & camera
    stale_prefixes = ("WW3_Starting_Base", "WW3_Squad_Unit_", "WW3_RTS_Camera")
    removed = 0
    for a in list(actors):
        lbl = a.get_actor_label()
        if any(lbl.startswith(p) for p in stale_prefixes):
            eas.destroy_actor(a)
            removed += 1

    actors = eas.get_all_level_actors()

    # 1. DirectionalLight
    sun = next((a for a in actors if isinstance(a, unreal.DirectionalLight)), None)
    if not sun:
        sun = eas.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 3000.0), unreal.Rotator(-50.0, 30.0, 0.0))
    if sun:
        sun.set_actor_label("WW3_Sun")
        lc = sun.light_component
        if lc:
            lc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
            lc.set_editor_property("intensity", 8.0)
            try:
                lc.set_editor_property("atmosphere_sun_light", True)
            except Exception:
                pass

    # 2. SkyAtmosphere
    sky = next((a for a in actors if isinstance(a, unreal.SkyAtmosphere)), None)
    if not sky:
        sky = eas.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
    if sky:
        sky.set_actor_label("WW3_Sky")

    # 3. SkyLight
    skylight = next((a for a in actors if isinstance(a, unreal.SkyLight)), None)
    if not skylight:
        skylight = eas.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0.0, 0.0, 500.0), unreal.Rotator(0.0, 0.0, 0.0))
    if skylight:
        skylight.set_actor_label("WW3_SkyLight")
        slc = skylight.light_component
        if slc:
            slc.set_editor_property("mobility", unreal.ComponentMobility.MOVABLE)
            try:
                slc.set_editor_property("real_time_capture", True)
            except Exception:
                pass

    # 4. ExponentialHeightFog
    fog = next((a for a in actors if isinstance(a, unreal.ExponentialHeightFog)), None)
    if not fog:
        fog = eas.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 0.0), unreal.Rotator(0.0, 0.0, 0.0))
    if fog:
        fog.set_actor_label("WW3_Fog")

    # 5. Battlefield ground plane (top surface at Z = 0, covers 60000 x 44000 UU)
    cube_mesh = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/Cube.Cube")
    ground_mat = unreal.EditorAssetLibrary.load_asset("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")
    ground = next((a for a in actors if a.get_actor_label() == "WW3_Battlefield_Ground"), None)
    if not ground:
        ground = eas.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0.0, 0.0, -50.0), unreal.Rotator(0.0, 0.0, 0.0))
    if ground:
        ground.set_actor_label("WW3_Battlefield_Ground")
        ground.set_actor_location(unreal.Vector(0.0, 0.0, -50.0), False, False)
        ground.set_actor_rotation(unreal.Rotator(0.0, 0.0, 0.0), False)
        ground.set_actor_scale3d(unreal.Vector(600.0, 440.0, 1.0))
        smc = ground.static_mesh_component
        if smc:
            if cube_mesh:
                smc.set_static_mesh(cube_mesh)
            if ground_mat:
                smc.set_material(0, ground_mat)

    # 6. Configure AWW3GameMode on WorldSettings
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    gm_set = False
    if world:
        ws = world.get_world_settings()
        gm_cls = unreal.load_class(None, "/Script/WW3.WW3GameMode")
        if ws and gm_cls:
            ws.set_editor_property("default_game_mode", gm_cls)
            gm_set = True

    saved = ls.save_current_level()
    unreal.log(f"WW3_MAP_READY saved={saved} gm_set={gm_set} removed_stale={removed}")
    return {
        "map_path": MAP_PATH,
        "saved": bool(saved),
        "has_directional_light": sun is not None,
        "has_sky_atmosphere": sky is not None,
        "has_ground": ground is not None,
        "game_mode_set": gm_set,
        "removed_stale_actors": removed,
    }


def main():
    imp = import_manifest_assets()
    mp = setup_main_map()
    report = {"import": imp, "map": mp}
    with open(REPORT_PATH, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    unreal.log("WW3_IMPORT_SCRIPT_COMPLETE " + json.dumps(report))


if __name__ == "__main__":
    main()
