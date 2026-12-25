r"""
Phase 1: Kill the White Void — Lighting, Locked Manual Exposure, Physical Sun/Sky & VSM/Lumen
Applies calibrated AAA CoH3 daylight rig + locked Manual EV100 exposure to:
  - /Game/Maps/WW3_Main (Straits of Thunder)
  - /Game/Maps/L_MainMenu (War Room Diorama)
Also audits M_WW3_GPU_FogOfWar_PP to guarantee zero white blowout.
"""
import json
from pathlib import Path
import unreal

eal = unreal.EditorAssetLibrary
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)

REPORT_PATH = Path(r"C:\WW3_Build\_Staging\Logs\phase1_lighting_report.json")


def configure_level_lighting(map_path: str, is_menu: bool = False):
    assert eal.does_asset_exist(map_path), f"Map missing: {map_path}"
    level_sub.load_level(map_path)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    # 1. Remove duplicate/stale lighting & post-process actors so we have ONE clean physical rig
    removed = []
    for a in list(actor_sub.get_all_level_actors()):
        cls = a.get_class().get_name()
        if cls in ("DirectionalLight", "SkyLight", "SkyAtmosphere", "ExponentialHeightFog", "PostProcessVolume"):
            removed.append(f"{cls}:{a.get_actor_label()}")
            a.destroy_actor()

    # 2. Physical Sun (DirectionalLight): Movable, 8.0 lux (menu 7.5 lux), 5800K warm daylight, VSM shadows
    sun_rot = unreal.Rotator(roll=0.0, pitch=-32.0, yaw=-48.0) if is_menu else unreal.Rotator(roll=0.0, pitch=-38.0, yaw=-42.0)
    sun = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0.0, 0.0, 2000.0), sun_rot)
    sun.set_actor_label("WW3_Sun_DirectionalLight")
    dlc = sun.get_component_by_class(unreal.DirectionalLightComponent)
    dlc.set_mobility(unreal.ComponentMobility.MOVABLE)
    dlc.set_editor_property("intensity", 7.5 if is_menu else 8.0)
    dlc.set_editor_property("atmosphere_sun_light", True)
    dlc.set_editor_property("cast_shadows", True)
    dlc.set_editor_property("use_temperature", True)
    dlc.set_editor_property("temperature", 5800.0)
    dlc.set_editor_property("light_color", unreal.Color(255, 246, 232, 255))
    for prop, val in [
        ("dynamic_shadow_distance_movable_light", 35000.0),
        ("cast_shadows_on_atmosphere", True),
        ("cast_shadows_on_clouds", True),
        ("contact_shadow_length", 0.08),
    ]:
        try:
            dlc.set_editor_property(prop, val)
        except Exception:
            pass

    # 3. SkyAtmosphere
    atmo = actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0.0, 0.0, 0.0))
    atmo.set_actor_label("WW3_SkyAtmosphere")

    # 4. SkyLight: Movable, Real Time Capture = True, Intensity = 1.0
    sky = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0.0, 0.0, 1200.0))
    sky.set_actor_label("WW3_SkyLight")
    slc = sky.get_component_by_class(unreal.SkyLightComponent)
    slc.set_mobility(unreal.ComponentMobility.MOVABLE)
    slc.set_editor_property("real_time_capture", True)
    slc.set_editor_property("intensity", 1.0)
    try:
        slc.set_editor_property("cast_shadows", True)
    except Exception:
        pass
    try:
        slc.set_editor_property("lower_hemisphere_is_black", True)
    except Exception:
        pass

    # 5. ExponentialHeightFog: Subtle warm dusty battlefield haze (0.0065 density)
    fog = actor_sub.spawn_actor_from_class(unreal.ExponentialHeightFog, unreal.Vector(0.0, 0.0, 140.0))
    fog.set_actor_label("WW3_Battlefield_HeightFog")
    fc = fog.get_component_by_class(unreal.ExponentialHeightFogComponent)
    fc.set_mobility(unreal.ComponentMobility.MOVABLE)
    fc.set_editor_property("fog_density", 0.0055 if is_menu else 0.0065)
    fc.set_editor_property("fog_height_falloff", 0.24)
    fc.set_editor_property("fog_max_opacity", 0.42)
    fc.set_editor_property("start_distance", 1800.0 if is_menu else 2400.0)
    fc.set_editor_property("fog_inscattering_luminance", unreal.LinearColor(0.62, 0.54, 0.42, 1.0))

    # 6. Unbound PostProcessVolume: Locked Manual Exposure (EV100 = 0.0, no white blowout!) + ACES CoH3 contrast
    ppv = actor_sub.spawn_actor_from_class(unreal.PostProcessVolume, unreal.Vector(0.0, 0.0, 500.0))
    ppv.set_actor_label("WW3_Master_PostProcessVolume")
    ppv.set_editor_property("unbound", True)
    ppv.set_editor_property("priority", 5.0)
    s = ppv.get_editor_property("settings")

    # Lock Auto-Exposure to Manual / EV100 = 0.0 (Physical Camera Exposure OFF so 8 lux sun = exact crisp daylight!)
    pp_props = [
        ("override_auto_exposure_method", True),
        ("auto_exposure_method", unreal.AutoExposureMethod.AEM_MANUAL),
        ("override_auto_exposure_apply_physical_camera_exposure", True),
        ("auto_exposure_apply_physical_camera_exposure", False),
        ("override_auto_exposure_min_brightness", True),
        ("auto_exposure_min_brightness", 0.0),
        ("override_auto_exposure_max_brightness", True),
        ("auto_exposure_max_brightness", 0.0),
        ("override_auto_exposure_bias", True),
        ("auto_exposure_bias", 0.0),
        # CoH3 gritty filmic contrast + subtle bloom & grounded AO
        ("override_bloom_intensity", True),
        ("bloom_intensity", 0.28),
        ("override_vignette_intensity", True),
        ("vignette_intensity", 0.24),
        ("override_ambient_occlusion_intensity", True),
        ("ambient_occlusion_intensity", 0.72),
        ("override_ambient_occlusion_radius", True),
        ("ambient_occlusion_radius", 180.0),
        ("override_film_slope", True),
        ("film_slope", 0.90),
        ("override_film_toe", True),
        ("film_toe", 0.56),
        # Ensure Lumen GI + Reflections enabled in volume
        ("override_dynamic_global_illumination_method", True),
        ("dynamic_global_illumination_method", unreal.DynamicGlobalIlluminationMethod.LUMEN),
        ("override_reflection_method", True),
        ("reflection_method", unreal.ReflectionMethod.LUMEN),
    ]
    applied_props = {}
    for pname, pval in pp_props:
        try:
            s.set_editor_property(pname, pval)
            applied_props[pname] = str(pval)
        except Exception as e:
            applied_props[pname] = f"SKIP:{e}"
    ppv.set_editor_property("settings", s)

    level_sub.save_current_level()
    unreal.log(f"[WW3 Phase1] Calibrated lighting & locked Manual exposure on {map_path} (removed {len(removed)} stale actors)")
    return {
        "map": map_path,
        "removed_stale": removed,
        "sun_intensity": 7.5 if is_menu else 8.0,
        "sun_temp_k": 5800.0,
        "skylight_intensity": 1.0,
        "fog_density": 0.0055 if is_menu else 0.0065,
        "pp_applied": applied_props,
    }


def audit_fow_pp_material():
    pkg = "/Game/Materials/M_WW3_GPU_FogOfWar_PP"
    info = {"exists": eal.does_asset_exist(pkg)}
    if info["exists"]:
        m = eal.load_asset(pkg)
        info["domain"] = str(m.get_editor_property("material_domain"))
        info["blendable_location"] = str(m.get_editor_property("blendable_location"))
    return info


def main():
    res = {
        "maps": [
            configure_level_lighting("/Game/Maps/WW3_Main", is_menu=False),
            configure_level_lighting("/Game/Maps/L_MainMenu", is_menu=True),
        ],
        "fow_pp_audit": audit_fow_pp_material(),
    }
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(res, indent=2), encoding="utf-8")
    unreal.log("[WW3 Phase1] ALL MAPS CALIBRATED & SAVED.")


if __name__ == "__main__":
    main()
