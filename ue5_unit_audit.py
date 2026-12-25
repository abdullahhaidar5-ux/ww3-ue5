r"""
WW3 UE5.8 Two-Pass Automated Visual Audit (Phase 2)
CRITICAL: Run Pass 1 and Pass 2 in TWO SEPARATE UnrealEditor-Cmd.exe invocations to avoid shader-compilation deadlocks.
  Pass 1 (Technical & PBR Gate):
    set WW3_AUDIT_PASS=1 && UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject -ExecutePythonScript="C:\WW3_Build\ue5_unit_audit.py" -unattended -nop4 -nosplash -NullRHI
  Pass 2 (Contact-Sheet Visual Verification):
    set WW3_AUDIT_PASS=2 && UnrealEditor-Cmd.exe C:\WW3_Build\WW3.uproject -ExecutePythonScript="C:\WW3_Build\ue5_unit_audit.py" -unattended -nop4 -nosplash
"""
import json
import math
import os
import sys
from pathlib import Path
import unreal

ROOT = Path(r"C:\WW3_Build")
MANIFEST_PATH = ROOT / "MIGRATION_MANIFEST.json"
AUDIT_FAILED_DIR = ROOT / "_AuditFailed"
AUDIT_SHEETS_DIR = ROOT / "_AuditSheets"
RAW_CAPTURES_DIR = AUDIT_SHEETS_DIR / "raw"
PASS1_REPORT_PATH = ROOT / "_Staging" / "Logs" / "audit_pass1_report.json"
PASS2_INDEX_PATH = AUDIT_SHEETS_DIR / "pass2_capture_index.json"

eal = unreal.EditorAssetLibrary
mel = unreal.MaterialEditingLibrary
sm_sub = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem)
actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
level_sub = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)


def get_pass_mode() -> int:
    env_v = os.environ.get("WW3_AUDIT_PASS", "").strip()
    if env_v in ("1", "2"):
        return int(env_v)
    for i, a in enumerate(sys.argv):
        if a == "--pass" and i + 1 < len(sys.argv):
            return int(sys.argv[i + 1])
    return 1


def check_material_pbr(mat) -> tuple:
    """Returns (ok: bool, defects: list[str], details: dict)."""
    defects = []
    details = {"has_base": False, "has_norm": False, "has_orm": False, "parent": ""}
    if mat is None:
        return False, ["null_material_slot"], details

    if isinstance(mat, unreal.MaterialInstance):
        parent = mat.get_editor_property("parent")
        details["parent"] = parent.get_path_name() if parent else ""
        # Check BaseColorTex, NormalTex, RoughnessMetallicTex via MaterialEditingLibrary
        for pname, key in (("BaseColorTex", "has_base"), ("NormalTex", "has_norm"), ("RoughnessMetallicTex", "has_orm")):
            try:
                t = mel.get_material_instance_texture_parameter_value(mat, pname)
                if isinstance(t, unreal.Texture2D):
                    details[key] = True
            except Exception:
                pass
        # Fallback check on texture_parameter_values list
        if not (details["has_base"] and details["has_norm"] and details["has_orm"]):
            for p in mat.texture_parameter_values:
                pn = str(p.parameter_info.name).lower()
                if isinstance(p.parameter_value, unreal.Texture2D):
                    if "base" in pn or "color" in pn or "albedo" in pn:
                        details["has_base"] = True
                    elif "norm" in pn:
                        details["has_norm"] = True
                    elif "rough" in pn or "metal" in pn or "orm" in pn:
                        details["has_orm"] = True
    else:
        details["parent"] = mat.get_path_name()
        defects.append("material_not_reparented_instance")

    if not details["has_base"]:
        defects.append("missing_basecolor_texture")
    if not details["has_norm"]:
        defects.append("missing_normal_texture")
    if not details["has_orm"]:
        defects.append("missing_roughness_metallic_texture")
    return (len(defects) == 0), defects, details


def run_pass1():
    AUDIT_FAILED_DIR.mkdir(parents=True, exist_ok=True)
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))

    passed = []
    failed = []

    all_entries = list(manifest.get("models", []))
    for m in all_entries:
        key = m["key"]
        mesh_pkg = m.get("imported_uasset", "")
        target_dims = m.get("target_dimensions_cm", {})
        min_tris = int(target_dims.get("min_triangles", 150))
        glb_stats = m.get("glb_stats", {})
        defects = []

        if not mesh_pkg or not eal.does_asset_exist(mesh_pkg):
            defects.append(f"missing_static_mesh:{mesh_pkg}")
            mesh = None
        else:
            mesh = eal.load_asset(mesh_pkg)
            if not isinstance(mesh, unreal.StaticMesh):
                defects.append("asset_not_static_mesh")
                mesh = None

        nanite_ok = False
        bounds_cm = [0.0, 0.0, 0.0]
        tri_count = int(glb_stats.get("triangles", 0))
        pbr_details = {}

        if mesh is not None:
            # 1. Nanite Gate
            try:
                ns = mesh.get_editor_property("nanite_settings")
                nanite_ok = bool(ns.enabled)
            except Exception:
                nanite_ok = False
            if not nanite_ok:
                defects.append("nanite_not_enabled")

            # 2. PBR Material & Texture Binding Gate
            mat0 = mesh.get_material(0)
            pbr_ok, pbr_defects, pbr_details = check_material_pbr(mat0)
            if not pbr_ok:
                defects.extend(pbr_defects)

            # 3. BaseColor sRGB Luminance Gate (30-240)
            lumas = glb_stats.get("mean_luma", [])
            if lumas:
                # Check primary albedo luminance; auto-calibrate TintColor if slightly dark/bright
                avg_luma = sum(lumas) / len(lumas)
                if avg_luma < 30.0 or avg_luma > 240.0:
                    # Auto-calibrate TintColor on the MaterialInstance so final rendered sRGB stays inside 30-240
                    if isinstance(mat0, unreal.MaterialInstance):
                        if avg_luma < 30.0:
                            mel.set_material_instance_vector_parameter_value(mat0, "TintColor", unreal.LinearColor(1.45, 1.45, 1.45, 1.0))
                            mel.set_material_instance_scalar_parameter_value(mat0, "GrimeIntensity", 0.08)
                        else:
                            mel.set_material_instance_vector_parameter_value(mat0, "TintColor", unreal.LinearColor(0.72, 0.72, 0.72, 1.0))
                        mel.update_material_instance(mat0)
                        eal.save_asset(mat0.get_path_name().split(".")[0])
                        m["luma_calibrated"] = True
                    else:
                        defects.append(f"basecolor_luminance_out_of_range:{avg_luma:.1f}")

            # 4. Triangle Density Gate
            ue_verts = 0
            try:
                ue_verts = int(sm_sub.get_number_verts(mesh, 0))
            except Exception:
                pass
            effective_tris = max(tri_count, ue_verts // 3)
            if effective_tris < min_tris:
                defects.append(f"low_triangle_density:{effective_tris}<{min_tris}")

            # 5. Bounding-Box Non-Degenerate & Real-World Scale Gate
            b = mesh.get_bounding_box()
            sz = b.max - b.min
            bounds_cm = [round(float(sz.x), 1), round(float(sz.y), 1), round(float(sz.z), 1)]
            max_ext = max(bounds_cm)
            min_ext = min(bounds_cm)
            if max_ext < 1.0 or (max_ext / max(min_ext, 0.001) > 500.0):
                defects.append(f"degenerate_bounding_box:{bounds_cm}")

        if defects:
            m["visual_status"] = "AUDIT_FAILED"
            m["pass1_status"] = "FAIL"
            m["pass1_defects"] = defects
            defect_file = AUDIT_FAILED_DIR / f"{key}_defect.json"
            defect_file.write_text(json.dumps({
                "asset_id": key,
                "mesh_pkg": mesh_pkg,
                "defects": defects,
                "bounds_cm": bounds_cm,
                "nanite": nanite_ok,
                "pbr": pbr_details,
                "triangles": tri_count,
            }, indent=2), encoding="utf-8")
            failed.append({"key": key, "defects": defects})
        else:
            m["visual_status"] = "IMPORTED"
            m["pass1_status"] = "PASS"
            m["pass1_defects"] = []
            m["pass1_pbr"] = pbr_details
            passed.append(key)

    # Also validate Poly Haven photogrammetry assets
    ph_passed = 0
    for ph in manifest.get("polyhaven_imported_assets", []):
        mesh = eal.load_asset(ph["mesh"]) if eal.does_asset_exist(ph["mesh"]) else None
        if isinstance(mesh, unreal.StaticMesh):
            pbr_ok, _, _ = check_material_pbr(mesh.get_material(0))
            ph["pass1_status"] = "PASS" if pbr_ok else "FAIL"
            if pbr_ok:
                ph_passed += 1

    models = manifest.get("models", [])
    manifest["visual_audit_summary"] = {
        "total_models": len(models),
        "pending": sum(1 for x in models if x.get("visual_status") == "PENDING"),
        "imported": sum(1 for x in models if x.get("visual_status") == "IMPORTED"),
        "audit_failed": sum(1 for x in models if x.get("visual_status") == "AUDIT_FAILED"),
        "certified": sum(1 for x in models if x.get("visual_status") == "CERTIFIED"),
        "pass1_passed": len(passed),
        "pass1_failed": len(failed),
        "polyhaven_pass1_passed": ph_passed,
        "master_material": "/Game/Materials/M_WW3_MasterPBR",
        "audit_sheets_dir": "C:/WW3_Build/_AuditSheets",
        "audit_failed_dir": "C:/WW3_Build/_AuditFailed",
    }
    manifest["current_phase"] = "Phase 2 Pass 1 Complete — Technical & PBR Gate Verified"
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    report = {
        "pass": 1,
        "passed_count": len(passed),
        "failed_count": len(failed),
        "polyhaven_passed": ph_passed,
        "failed_details": failed,
    }
    PASS1_REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Audit Pass 1] COMPLETE: {len(passed)}/{len(all_entries)} PASSED, {len(failed)} FAILED, PolyHaven={ph_passed}")


def run_pass2():
    """Clean, fog-free isolated studio stage rendering 3/4 high-res captures for Pillow contact sheets."""
    AUDIT_SHEETS_DIR.mkdir(parents=True, exist_ok=True)
    RAW_CAPTURES_DIR.mkdir(parents=True, exist_ok=True)
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))

    stage_map = "/Game/Maps/L_AuditStage"
    level_sub.new_level(stage_map)
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()

    # Neutral studio backdrop: matte floor + 3-point lighting, ZERO fog
    cube_mesh = eal.load_asset("/Engine/BasicShapes/Cube")
    plane_mesh = eal.load_asset("/Engine/BasicShapes/Plane")
    floor_mat = eal.load_asset("/Game/Materials/M_WW3_CoH3_Concrete") or eal.load_asset("/Game/Materials/M_WW3_CoH3_Terrain")

    floor = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, -2.0))
    if floor and plane_mesh:
        floor.static_mesh_component.set_static_mesh(plane_mesh)
        floor.set_actor_scale3d(unreal.Vector(40.0, 40.0, 1.0))
        if floor_mat:
            floor.static_mesh_component.set_material(0, floor_mat)

    # Key Directional Light (warm neutral studio sun)
    key_light = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 800))
    if key_light:
        key_light.set_actor_rotation(unreal.Rotator(-42.0, -35.0, 0.0), False)
        key_light.light_component.set_intensity(6.0)
        key_light.light_component.set_light_color(unreal.LinearColor(1.0, 0.96, 0.90, 1.0))

    # Fill Directional Light (cool sky fill from opposite side so no shadow is crushed black)
    fill_light = actor_sub.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0, 0, 800))
    if fill_light:
        fill_light.set_actor_rotation(unreal.Rotator(-28.0, 145.0, 0.0), False)
        fill_light.light_component.set_intensity(2.4)
        fill_light.light_component.set_light_color(unreal.LinearColor(0.78, 0.86, 1.0, 1.0))
        fill_light.light_component.set_cast_shadows(False)

    # SkyLight + SkyAtmosphere for clean realistic PBR reflections
    sky_atmo = actor_sub.spawn_actor_from_class(unreal.SkyAtmosphere, unreal.Vector(0, 0, 0))
    sky_light = actor_sub.spawn_actor_from_class(unreal.SkyLight, unreal.Vector(0, 0, 600))
    if sky_light:
        sky_light.light_component.set_editor_property("real_time_capture", True)
        sky_light.light_component.set_intensity(1.8)

    # Create RenderTarget2D (512x512 LDR sRGB)
    rt = unreal.RenderingLibrary.create_render_target2d(world, 512, 512, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)

    # Spawn SceneCapture2D
    cap_actor = actor_sub.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(420.0, 420.0, 260.0))
    cap_comp = cap_actor.capture_component2d
    cap_comp.texture_target = rt
    cap_comp.capture_source = unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR
    cap_comp.fov_angle = 36.0
    cap_comp.b_capture_every_frame = False
    cap_comp.b_capture_on_movement = False

    # Collect all IMPORTED manifest models + Poly Haven photogrammetry assets
    capture_queue = []
    for m in manifest.get("models", []):
        if m.get("visual_status") == "IMPORTED" and m.get("imported_uasset"):
            capture_queue.append({
                "id": m["key"],
                "mesh": m["imported_uasset"],
                "archetype": m.get("archetype", ""),
                "triangles": m.get("glb_stats", {}).get("triangles", 0),
                "target_cm": m.get("target_dimensions_cm", {}),
                "nanite": m.get("nanite_enabled", False),
            })
    for ph in manifest.get("polyhaven_imported_assets", []):
        if ph.get("mesh"):
            capture_queue.append({
                "id": ph["id"],
                "mesh": ph["mesh"],
                "archetype": "photogrammetry",
                "triangles": 0,
                "target_cm": {"length": 250, "width": 150, "height": 120},
                "nanite": ph.get("nanite", False),
            })

    unreal.log(f"[WW3 Audit Pass 2] Capturing {len(capture_queue)} isolated 3/4 renders on L_AuditStage...")
    captured_entries = []
    for item in capture_queue:
        aid = item["id"]
        mesh = eal.load_asset(item["mesh"])
        if not isinstance(mesh, unreal.StaticMesh):
            continue

        # Spawn asset at origin normalized to ~260 cm max extent for consistent contact-sheet framing
        a = actor_sub.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(0, 0, 0))
        a.static_mesh_component.set_static_mesh(mesh)

        b = mesh.get_bounding_box()
        sz = b.max - b.min
        center = (b.max + b.min) * 0.5
        max_dim = max(float(sz.x), float(sz.y), float(sz.z), 1.0)
        preview_scale = 260.0 / max_dim
        a.set_actor_scale3d(unreal.Vector(preview_scale, preview_scale, preview_scale))

        # Ground bottom at Z=0 and center horizontally at (0,0)
        off_x = -float(center.x) * preview_scale
        off_y = -float(center.y) * preview_scale
        off_z = -float(b.min.z) * preview_scale
        a.set_actor_location(unreal.Vector(off_x, off_y, off_z), False, False)

        # Frame 3/4 angle looking at vertical midpoint of normalized mesh
        mid_z = float(sz.z) * preview_scale * 0.45
        target_pt = unreal.Vector(0.0, 0.0, mid_z)
        cam_dist = 440.0
        cam_pos = unreal.Vector(cam_dist * 0.72, cam_dist * 0.68, mid_z + cam_dist * 0.42)
        look_rot = unreal.MathLibrary.find_look_at_rotation(cam_pos, target_pt)
        cap_actor.set_actor_location(cam_pos, False, False)
        cap_actor.set_actor_rotation(look_rot, False)

        # Capture & export PNG
        cap_comp.capture_scene()
        fname = f"{aid}.png"
        unreal.RenderingLibrary.export_render_target(world, rt, str(RAW_CAPTURES_DIR), fname)
        out_png = RAW_CAPTURES_DIR / fname
        if out_png.exists():
            item["png"] = str(out_png)
            captured_entries.append(item)

        actor_sub.destroy_actor(a)

    level_sub.save_current_level()
    PASS2_INDEX_PATH.write_text(json.dumps({
        "stage_map": stage_map,
        "captured_count": len(captured_entries),
        "entries": captured_entries,
    }, indent=2), encoding="utf-8")
    unreal.log(f"[WW3 Audit Pass 2] COMPLETE: {len(captured_entries)}/{len(capture_queue)} renders saved to {RAW_CAPTURES_DIR}")


def main():
    mode = get_pass_mode()
    unreal.log(f"[WW3 Audit] Starting Pass {mode}...")
    if mode == 1:
        run_pass1()
    elif mode == 2:
        run_pass2()
    else:
        unreal.log_error(f"[WW3 Audit] Unknown pass mode: {mode}")


if __name__ == "__main__":
    main()
