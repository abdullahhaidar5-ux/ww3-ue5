"""Build all 10 Desert Storm vehicles, export FBX per part to Tools/coh_vehicles/out/<Vehicle>/,
write out/vehicles_manifest.json, save out/vehicles_scene.blend, and render Blender EEVEE previews:
  - previews/<Vehicle>_rts45.png (45 deg RTS angle)
  - previews/<Vehicle>_low20.png (20 deg low ground angle)
  - previews/lineup_all_vehicles.png (1:1 scale lineup, front 3/4 view)
  - previews/lineup_rts45.png (45 deg RTS angle lineup for ref2/ref6 comparison)

Run:
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P build_all_and_render.py
"""
from __future__ import annotations

import json
import math
import os
import sys
import bpy
from mathutils import Vector

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
if THIS_DIR not in sys.path:
    sys.path.insert(0, THIS_DIR)

from veh_geometry import OUT_DIR, count_tris, export_part_fbx, reset_mat_cache
from build_vehicles_us import build_m1a2_abrams, build_m2a3_bradley, build_lav25, build_m1151_humvee
from build_vehicles_opfor import (
    build_t72a, build_t55a, build_bmp1, build_btr80, build_hilux_dshk, build_hilux_zu23,
)

PREVIEW_DIR = os.path.join(THIS_DIR, "previews")
os.makedirs(PREVIEW_DIR, exist_ok=True)
SAND_TEX_DIR = r"C:\WW3_Build\_Staging\CC0\textures\acg_Ground093C"


def _clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    reset_mat_cache()
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "METERS"
    scene.unit_settings.scale_length = 1.0


def _setup_lighting_and_sand(scene: bpy.types.Scene, plane_size: float = 160.0) -> bpy.types.Object:
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.image_settings.file_format = "PNG"
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.exposure = -0.35
    try:
        scene.eevee.taa_render_samples = 24
        scene.eevee.use_raytracing = False
        scene.eevee.shadow_resolution_scale = 1.0
    except Exception:
        pass

    # Warm desert sky world (desaturated blue-warm horizon matching ref2/ref6!)
    w = bpy.data.worlds.new("DesertWorld")
    scene.world = w
    w.use_nodes = True
    nt = w.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (0.58, 0.56, 0.50, 1.0)
    bg.inputs["Strength"].default_value = 0.78
    out_w = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(bg.outputs["Background"], out_w.inputs["Surface"])

    # Hard warm Desert Storm sun at ~40 deg elevation (long crisp shadows like ref2/ref6/ref4!)
    sun_data = bpy.data.lights.new("Sun", type="SUN")
    sun_data.energy = 4.6
    sun_data.color = (1.0, 0.90, 0.74)
    sun_data.angle = math.radians(1.6)
    sun_obj = bpy.data.objects.new("Sun", sun_data)
    sun_obj.rotation_euler = (math.radians(48), math.radians(10), math.radians(-132))
    scene.collection.objects.link(sun_obj)

    # Soft cool sky fill from opposite side so shadowed flanks stay readable (never pitch black!)
    fill_data = bpy.data.lights.new("Fill", type="SUN")
    fill_data.energy = 0.55
    fill_data.color = (0.72, 0.80, 0.95)
    fill_data.use_shadow = False
    fill_obj = bpy.data.objects.new("Fill", fill_data)
    fill_obj.rotation_euler = (math.radians(62), 0.0, math.radians(48))
    scene.collection.objects.link(fill_obj)

    # Rippled desert sand ground plane (uses CC0 Ground093C if present!)
    bpy.ops.mesh.primitive_plane_add(size=plane_size, location=(0, 0, 0))
    ground = bpy.context.active_object
    ground.name = "PreviewSandPlane"
    gmat = bpy.data.materials.new("PreviewSand")
    gmat.use_nodes = True
    gn = gmat.node_tree
    bsdf = gn.nodes.get("Principled BSDF")
    bc_path = os.path.join(SAND_TEX_DIR, "Ground093C_2K-PNG_Color.png")
    n_path = os.path.join(SAND_TEX_DIR, "Ground093C_2K-PNG_NormalGL.png")
    r_path = os.path.join(SAND_TEX_DIR, "Ground093C_2K-PNG_Roughness.png")
    if os.path.exists(bc_path):
        tc = gn.nodes.new("ShaderNodeTexCoord")
        mp = gn.nodes.new("ShaderNodeMapping")
        scale_t = max(2.0, plane_size / 8.0)
        mp.inputs["Scale"].default_value = (scale_t, scale_t, 1.0)
        gn.links.new(tc.outputs["UV"], mp.inputs["Vector"])

        tb = gn.nodes.new("ShaderNodeTexImage")
        tb.image = bpy.data.images.load(bc_path, check_existing=True)
        tb.image.colorspace_settings.name = "sRGB"
        gn.links.new(mp.outputs["Vector"], tb.inputs["Vector"])
        # Warm ochre tint to match Desert Storm sand palette from ref2/ref6
        mix = gn.nodes.new("ShaderNodeMix")
        mix.data_type = "RGBA"
        mix.blend_type = "MULTIPLY"
        mix.inputs["Factor"].default_value = 0.72
        mix.inputs["B"].default_value = (0.98, 0.85, 0.63, 1.0)
        gn.links.new(tb.outputs["Color"], mix.inputs["A"])
        gn.links.new(mix.outputs["Result"], bsdf.inputs["Base Color"])

        if os.path.exists(r_path):
            tr = gn.nodes.new("ShaderNodeTexImage")
            tr.image = bpy.data.images.load(r_path, check_existing=True)
            tr.image.colorspace_settings.name = "Non-Color"
            gn.links.new(mp.outputs["Vector"], tr.inputs["Vector"])
            gn.links.new(tr.outputs["Color"], bsdf.inputs["Roughness"])
        else:
            bsdf.inputs["Roughness"].default_value = 0.94

        if os.path.exists(n_path):
            tn = gn.nodes.new("ShaderNodeTexImage")
            tn.image = bpy.data.images.load(n_path, check_existing=True)
            tn.image.colorspace_settings.name = "Non-Color"
            gn.links.new(mp.outputs["Vector"], tn.inputs["Vector"])
            nm = gn.nodes.new("ShaderNodeNormalMap")
            nm.inputs["Strength"].default_value = 0.85
            gn.links.new(tn.outputs["Color"], nm.inputs["Color"])
            gn.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
    else:
        bsdf.inputs["Base Color"].default_value = (0.58, 0.46, 0.31, 1.0)
        bsdf.inputs["Roughness"].default_value = 0.95
    ground.data.materials.append(gmat)
    return ground


def _make_camera(scene: bpy.types.Scene, name: str, loc, target, lens: float = 42.0) -> bpy.types.Object:
    cd = bpy.data.cameras.new(name)
    cd.lens = lens
    cd.clip_start = 0.1
    cd.clip_end = 500.0
    co = bpy.data.objects.new(name, cd)
    scene.collection.objects.link(co)
    co.location = Vector(loc)
    direction = Vector(target) - co.location
    co.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    return co


def _assemble_vehicle_root(spec: dict, scene: bpy.types.Scene) -> tuple[bpy.types.Object, int, list[dict]]:
    """Parent Turret -> Hull, Gun -> Turret, Track_L/R -> Hull, and spawn linked wheel instances
    at exact wheel_offsets_L/R for accurate assembly & preview rendering!
    Also exports each unique part FBX (at its own pivot 0,0,0) into out/<Vehicle>/."""
    vname = spec["name"]
    vdir = os.path.join(OUT_DIR, vname)
    os.makedirs(vdir, exist_ok=True)

    root = bpy.data.objects.new(f"ROOT_{vname}", None)
    scene.collection.objects.link(root)

    part_objs = {}
    manifest_parts = []
    unique_tris = 0
    assembled_tris = 0

    for label, obj, piv_m, role in spec["parts"]:
        fbx_path = os.path.join(vdir, f"{obj.name}.fbx")
        info = export_part_fbx(obj, fbx_path)
        info["role"] = role
        info["part_label"] = label
        info["fbx_rel"] = f"{vname}/{info['fbx']}"
        info["pivot_world_cm"] = [round(p * 100.0, 2) for p in piv_m]
        if role == "gun":
            info["pivot_rel_parent_cm"] = [round(p * 100.0, 2) for p in spec["gun_offset_m"]]
            info["parent"] = "Turret"
        elif role == "turret":
            info["pivot_rel_parent_cm"] = [round(p * 100.0, 2) for p in spec["turret_offset_m"]]
            info["parent"] = "Hull"
        elif role in ("track_l", "track_r"):
            info["pivot_rel_parent_cm"] = [round(p * 100.0, 2) for p in piv_m]
            info["parent"] = "Hull"
        else:
            info["pivot_rel_parent_cm"] = [0.0, 0.0, 0.0]
            info["parent"] = "Hull" if role != "hull" else None
        manifest_parts.append(info)
        part_objs[role] = obj
        unique_tris += info["tris"]
        if role not in ("wheel_l", "wheel_r", "roadwheel_l", "roadwheel_r"):
            assembled_tris += info["tris"]

    # Hierarchy for preview rendering (world coords already set by finalize_part_obj)
    hull = part_objs["hull"]
    hull.parent = root
    turret = part_objs["turret"]
    turret.parent = root
    gun = part_objs["gun"]
    # Keep gun child of turret so rotating turret rotates gun!
    gun_world = gun.location.copy()
    gun_rot = gun.rotation_euler.copy()
    gun.parent = turret
    gun.matrix_parent_inverse = turret.matrix_world.inverted()
    gun.location = gun_world
    gun.rotation_euler = gun_rot

    for tk in ("track_l", "track_r"):
        if tk in part_objs:
            part_objs[tk].parent = root

    # Spawn visual instances of wheels at exact offsets (hide prototype mesh itself so no wheel sits at origin!)
    wheel_l_proto = part_objs.get("wheel_l") or part_objs.get("roadwheel_l")
    wheel_r_proto = part_objs.get("wheel_r") or part_objs.get("roadwheel_r")
    w_l_tris = count_tris(wheel_l_proto) if wheel_l_proto else 0
    w_r_tris = count_tris(wheel_r_proto) if wheel_r_proto else 0

    for side_label, proto, offsets, wt in [
        ("L", wheel_l_proto, spec["wheel_offsets_L"], w_l_tris),
        ("R", wheel_r_proto, spec["wheel_offsets_R"], w_r_tris),
    ]:
        if not proto:
            continue
        for idx, (wx, wy, wz) in enumerate(offsets):
            inst = bpy.data.objects.new(f"{proto.name}_inst_{idx}", proto.data)
            inst.location = (wx, wy, wz)
            inst.parent = root
            scene.collection.objects.link(inst)
            assembled_tris += wt
        # Hide source prototype at (0,0,0) from render (it was already exported as FBX!)
        proto.hide_render = True
        proto.hide_viewport = True

    return root, assembled_tris, manifest_parts


def _cm_list(pts):
    return [[round(p[0] * 100.0, 2), round(p[1] * 100.0, 2), round(p[2] * 100.0, 2)] for p in pts]


def main() -> None:
    only_preview_skip = os.environ.get("COH_VEH_NO_RENDER", "0") == "1"
    render_filter = {s.strip() for s in os.environ.get("COH_VEH_RENDER_ONLY", "").split(",") if s.strip()}
    _clear_scene()
    scene = bpy.context.scene
    ground = _setup_lighting_and_sand(scene, plane_size=120.0)

    builders = [
        build_m1a2_abrams,
        build_m2a3_bradley,
        build_lav25,
        build_m1151_humvee,
        build_t72a,
        build_t55a,
        build_bmp1,
        build_btr80,
        build_hilux_dshk,
        build_hilux_zu23,
    ]

    entries = []
    roots = []
    print("=== BUILDING ALL 10 VEHICLES ===")
    for fn in builders:
        spec = fn()
        root, asm_tris, mparts = _assemble_vehicle_root(spec, scene)
        # Ensure min Z of non-hidden meshes sits right on Z=0
        entry = {
            "name": spec["name"],
            "faction": spec["faction"],
            "drive_type": spec["drive_type"],
            "real_dims_m": spec["real_dims_m"],
            "real_dims_cm": {k: round(v * 100.0, 1) for k, v in spec["real_dims_m"].items()},
            "assembled_tris": asm_tris,
            "turret_offset_cm": [round(p * 100.0, 2) for p in spec["turret_offset_m"]],
            "gun_offset_cm": [round(p * 100.0, 2) for p in spec["gun_offset_m"]],
            "wheel_offsets_L_cm": _cm_list(spec["wheel_offsets_L"]),
            "wheel_offsets_R_cm": _cm_list(spec["wheel_offsets_R"]),
            "steer_axles": spec["steer_axles"],
            "track_scroll_axis": spec["track_scroll_axis"],
            "parts": mparts,
        }
        entries.append(entry)
        roots.append((spec, root))
        print(f"  {spec['name']:15s} ({spec['faction']:5s}) assembled_tris={asm_tris:6d} parts={len(mparts)} dims={spec['real_dims_m']}")

    manifest = {
        "coordinate_system": "UE5_+X_forward_+Y_left_or_right_handed_+Z_up_cm",
        "export_axes": "FBX axis_forward=X, axis_up=Z, global_scale=1.0, bake_space_transform=True",
        "textures_dir": "textures",
        "vehicles": entries,
    }
    mpath = os.path.join(OUT_DIR, "vehicles_manifest.json")
    with open(mpath, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    print(f"Saved manifest -> {mpath}")

    # Hide all vehicles first, then render individual 45 deg RTS and 20 deg low ground views
    if not only_preview_skip:
        scene.render.resolution_x = 1280
        scene.render.resolution_y = 720
        for _, r in roots:
            r.hide_render = True
            for ch in r.children_recursive:
                ch.hide_render = True

        for spec, root in roots:
            vn = spec["name"]
            if render_filter and vn not in render_filter:
                continue
            # Unhide just this vehicle (keep wheel prototypes hidden!)
            root.hide_render = False
            for ch in root.children_recursive:
                if not ch.hide_viewport:
                    ch.hide_render = False
            dims = spec["real_dims_m"]
            span = max(dims["overall_length"], dims["width"] * 1.8)
            dist = max(7.2, span * 1.48)
            # Slight tactical yaw/turret offset for hero silhouette readability
            cz = dims["height_turret"] * 0.42

            # 1) 45 deg RTS view (front-right 3/4 matching CoH camera!)
            az45 = math.radians(-42)
            el45 = math.radians(42)
            c45 = (math.cos(el45) * math.cos(az45) * dist, math.cos(el45) * math.sin(az45) * dist, cz + math.sin(el45) * dist)
            cam = _make_camera(scene, "CamTmp", c45, (0.0, 0.0, cz), lens=44.0)
            scene.camera = cam
            out45 = os.path.join(PREVIEW_DIR, f"{vn}_rts45.png")
            scene.render.filepath = out45
            bpy.ops.render.render(write_still=True)

            # 2) Low 20 deg angle (matches ref8_ground_level.png!)
            dist_lo = max(6.4, span * 1.32)
            az20 = math.radians(-30)
            el20 = math.radians(18)
            c20 = (math.cos(el20) * math.cos(az20) * dist_lo, math.cos(el20) * math.sin(az20) * dist_lo, cz + math.sin(el20) * dist_lo)
            cam.location = Vector(c20)
            cam.rotation_euler = (Vector((0.1, 0.0, cz)) - cam.location).to_track_quat("-Z", "Y").to_euler()
            out20 = os.path.join(PREVIEW_DIR, f"{vn}_low20.png")
            scene.render.filepath = out20
            bpy.ops.render.render(write_still=True)

            bpy.data.objects.remove(cam, do_unlink=True)
            root.hide_render = True
            for ch in root.children_recursive:
                ch.hide_render = True
            print(f"  Rendered {vn}_rts45.png & {vn}_low20.png")

    # Arrange ALL 10 vehicles in a clean 2-row 1:1 scale lineup:
    # Front row (US, 4 vehicles) facing +X, Y spread nicely; Back row (OPFOR, 6 vehicles)!
    us_pos = [(-4.0, -9.5), (-4.0, -3.2), (-4.0, 2.8), (-4.0, 8.2)]
    op_pos = [(6.5, -13.5), (6.5, -7.8), (6.5, -2.4), (6.5, 2.8), (6.5, 7.6), (6.5, 11.8)]
    us_idx = op_idx = 0
    for spec, root in roots:
        if spec["faction"] == "US":
            px, py = us_pos[us_idx]
            us_idx += 1
            root.rotation_euler = (0.0, 0.0, 0.0)
        else:
            px, py = op_pos[op_idx]
            op_idx += 1
            root.rotation_euler = (0.0, 0.0, math.radians(180.0))
        root.location = (px, py, 0.0)
        root.hide_render = False
        for ch in root.children_recursive:
            if not ch.hide_viewport:
                ch.hide_render = False

    blend_path = os.path.join(OUT_DIR, "vehicles_scene.blend")
    bpy.ops.wm.save_as_mainfile(filepath=blend_path)
    print(f"Saved scene -> {blend_path}")

    if not only_preview_skip:
        scene.render.resolution_x = 1920
        scene.render.resolution_y = 1080
        # 1) Hero low-3/4 lineup (shows US vs OPFOR scale side-by-side with zero barrel clipping!)
        cam_l = _make_camera(scene, "CamLineup", (1.2, -35.5, 11.8), (1.4, -0.8, 1.1), lens=34.0)
        scene.camera = cam_l
        p_lineup = os.path.join(PREVIEW_DIR, "lineup_all_vehicles.png")
        scene.render.filepath = p_lineup
        bpy.ops.render.render(write_still=True)

        # 2) RTS 45 deg angle lineup (compare directly against ref2/ref6, full margin!)
        cam_l.location = Vector((-13.5, -29.5, 29.0))
        cam_l.rotation_euler = (Vector((1.2, -0.6, 0.8)) - cam_l.location).to_track_quat("-Z", "Y").to_euler()
        p_rts = os.path.join(PREVIEW_DIR, "lineup_rts45.png")
        scene.render.filepath = p_rts
        bpy.ops.render.render(write_still=True)
        print(f"Saved {p_lineup} & {p_rts}")

    print("=== BUILD ALL VEHICLES COMPLETE ===")


if __name__ == "__main__":
    main()
