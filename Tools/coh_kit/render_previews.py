"""Render Blender 5.3 EEVEE previews for every Desert Storm kit piece (45 deg RTS angle,
warm desert sun, wind-rippled sand ground plane), plus two family contact sheets and
combined dioramas mirroring ref1_compound_cover.png and ref4_artillery_hesco.png.

Run:
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P render_previews.py
"""
from __future__ import annotations

import json
import math
import os
import struct
import zlib
import numpy as np
import bpy
from mathutils import Euler, Vector

OUT_DIR = r"C:\WW3_Build\Tools\coh_kit\out"
BLEND_PATH = os.path.join(OUT_DIR, "coh_kit_master.blend")
PREV_DIR = r"C:\WW3_Build\Tools\coh_kit\previews"
CC0_TEX = r"C:\WW3_Build\_Staging\CC0\textures"
os.makedirs(PREV_DIR, exist_ok=True)


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def save_png_rgb_u8(path: str, arr_hwc: np.ndarray) -> None:
    h, w, c = arr_hwc.shape
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr_hwc.reshape(h, w * 3)
    idat = zlib.compress(raw.tobytes(), level=6)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def make_sand_ground_mat() -> bpy.types.Material:
    mat = bpy.data.materials.new("Preview_DesertSand")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.92
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (42.0, 42.0, 1.0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    diff = nt.nodes.new("ShaderNodeTexImage")
    diff.image = bpy.data.images.load(os.path.join(CC0_TEX, r"acg_Ground098\Ground098_2K-PNG_Color.png"), check_existing=True)
    diff.image.colorspace_settings.name = "sRGB"
    nt.links.new(mp.outputs["Vector"], diff.inputs["Vector"])

    # Pale warm sunlit desert sand matching ref4_artillery_hesco.png!
    hsv = nt.nodes.new("ShaderNodeHueSaturation")
    hsv.inputs["Saturation"].default_value = 0.92
    hsv.inputs["Value"].default_value = 0.94
    nt.links.new(diff.outputs["Color"], hsv.inputs["Color"])
    nt.links.new(hsv.outputs["Color"], bsdf.inputs["Base Color"])

    nor = nt.nodes.new("ShaderNodeTexImage")
    nor.image = bpy.data.images.load(os.path.join(CC0_TEX, r"acg_Ground098\Ground098_2K-PNG_NormalGL.png"), check_existing=True)
    nor.image.colorspace_settings.name = "Non-Color"
    nt.links.new(mp.outputs["Vector"], nor.inputs["Vector"])
    nm = nt.nodes.new("ShaderNodeNormalMap")
    nm.inputs["Strength"].default_value = 0.42
    nt.links.new(nor.outputs["Color"], nm.inputs["Color"])
    nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def make_packed_dirt_mat() -> bpy.types.Material:
    """Darker packed compound dirt courtyard (matches ref1_compound_cover.png!)."""
    mat = bpy.data.materials.new("Preview_CompoundDirt")
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Roughness"].default_value = 0.94
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (6.0, 6.0, 1.0)
    nt.links.new(tc.outputs["UV"], mp.inputs["Vector"])

    diff = nt.nodes.new("ShaderNodeTexImage")
    diff.image = bpy.data.images.load(os.path.join(CC0_TEX, r"ph_brushed_concrete\brushed_concrete_diff_2k.png"), check_existing=True)
    diff.image.colorspace_settings.name = "sRGB"
    nt.links.new(mp.outputs["Vector"], diff.inputs["Vector"])

    hsv = nt.nodes.new("ShaderNodeHueSaturation")
    hsv.inputs["Saturation"].default_value = 0.85
    hsv.inputs["Value"].default_value = 0.92
    nt.links.new(diff.outputs["Color"], hsv.inputs["Color"])
    nt.links.new(hsv.outputs["Color"], bsdf.inputs["Base Color"])

    nor = nt.nodes.new("ShaderNodeTexImage")
    nor.image = bpy.data.images.load(os.path.join(CC0_TEX, r"ph_brushed_concrete\brushed_concrete_nor_gl_2k.png"), check_existing=True)
    nor.image.colorspace_settings.name = "Non-Color"
    nt.links.new(mp.outputs["Vector"], nor.inputs["Vector"])
    nm = nt.nodes.new("ShaderNodeNormalMap")
    nm.inputs["Strength"].default_value = 0.55
    nt.links.new(nor.outputs["Color"], nm.inputs["Color"])
    nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])
    return mat


def setup_scene_lighting() -> tuple[bpy.types.Object, bpy.types.Object]:
    scn = bpy.context.scene
    scn.render.engine = "BLENDER_EEVEE"
    scn.eevee.taa_render_samples = 16
    scn.eevee.use_shadows = True
    try:
        scn.eevee.shadow_ray_count = 2
        scn.eevee.shadow_step_count = 8
    except Exception:
        pass
    scn.view_settings.view_transform = "AgX"
    try:
        scn.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        pass
    scn.view_settings.exposure = -0.35

    # Warm dusty sky world
    world = bpy.data.worlds.new("DesertWorld")
    scn.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputWorld")
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (0.58, 0.54, 0.47, 1.0)
    bg.inputs["Strength"].default_value = 0.72
    nt.links.new(bg.outputs["Background"], out.inputs["Surface"])

    # Hard warm directional desert sun from upper-left front (~38 deg elevation, matching ref1!)
    sun_data = bpy.data.lights.new("DesertSun", type="SUN")
    sun_data.energy = 5.2
    sun_data.color = (1.0, 0.90, 0.74)
    sun_data.angle = math.radians(1.6)
    sun = bpy.data.objects.new("DesertSun", sun_data)
    scn.collection.objects.link(sun)
    sun.rotation_euler = Euler((math.radians(52), math.radians(12), math.radians(-128)), "XYZ")

    # Camera
    cam_data = bpy.data.cameras.new("RTSCam")
    cam_data.lens = 42.0
    cam_data.clip_end = 500.0
    cam = bpy.data.objects.new("RTSCam", cam_data)
    scn.collection.objects.link(cam)
    scn.camera = cam
    return sun, cam


def aim_camera(cam: bpy.types.Object, target: Vector, dist: float, elev_deg: float = 44.0, azim_deg: float = -38.0) -> None:
    el = math.radians(elev_deg)
    az = math.radians(azim_deg)
    pos = target + Vector((
        math.cos(el) * math.cos(az) * dist,
        math.cos(el) * math.sin(az) * dist,
        math.sin(el) * dist,
    ))
    cam.location = pos
    direction = (target - pos).normalized()
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()


def build_ground_plane(size: float, mat: bpy.types.Material, name: str = "GroundSand", z: float = 0.0) -> bpy.types.Object:
    bpy.ops.mesh.primitive_plane_add(size=size, location=(0, 0, z))
    g = bpy.context.active_object
    g.name = name
    g.data.materials.append(mat)
    return g


def dup_piece(src_map: dict[str, bpy.types.Object], name: str, loc=(0, 0, 0), rot_z_deg: float = 0.0, col: bpy.types.Collection | None = None) -> bpy.types.Object:
    src = src_map[name]
    obj = src.copy()
    obj.data = src.data
    obj.location = Vector(loc)
    obj.rotation_euler = Euler((0.0, 0.0, math.radians(rot_z_deg)), "XYZ")
    obj.hide_render = False
    obj.hide_viewport = False
    if col is not None:
        col.objects.link(obj)
    else:
        bpy.context.scene.collection.objects.link(obj)
    return obj


def make_contact_sheet(paths: list[str], out_path: str, cols: int = 5, cw: int = 384, ch: int = 288) -> None:
    rows = math.ceil(len(paths) / cols)
    canvas = np.full((rows * ch, cols * cw, 3), 28, dtype=np.uint8)
    for i, p in enumerate(paths):
        if not os.path.exists(p):
            continue
        img = bpy.data.images.load(p, check_existing=False)
        img.colorspace_settings.name = "Non-Color"
        w, h = img.size
        buf = np.empty(w * h * 4, dtype=np.float32)
        img.pixels.foreach_get(buf)
        bpy.data.images.remove(img)
        arr = buf.reshape(h, w, 4)[::-1, :, :3]
        ys = np.linspace(0, h - 1, ch).astype(np.int32)
        xs = np.linspace(0, w - 1, cw).astype(np.int32)
        thumb = np.clip(arr[ys[:, None], xs[None, :], :] * 255.0 + 0.5, 0, 255).astype(np.uint8)
        r, c = divmod(i, cols)
        canvas[r * ch:(r + 1) * ch, c * cw:(c + 1) * cw] = thumb
    save_png_rgb_u8(out_path, canvas)


def render_compound_diorama_ref1(src_map: dict[str, bpy.types.Object], sand_mat: bpy.types.Material, dirt_mat: bpy.types.Material, cam: bpy.types.Object, sun: bpy.types.Object) -> str:
    """Mirror ref1_compound_cover.png:
    - Compound perimeter concrete/plaster walls enclosing packed-dirt yard
    - Whitewashed 2F ruined house on left-front corner (bright plaster + deep dark rubble shadow)
    - Mud-brick 1F timber-roof house with sandbagged parapet on right
    - Sandbag cover line + fuel drums + ammo crates + pallet/jerrycans inside yard
    - Czech hedgehogs + concertina wire outside wall in wind-rippled ochre sand
    - Flanking watchtower, container, GP tent & refinery tanks in rear backdrop
    """
    col = bpy.data.collections.new("Diorama_Ref1")
    bpy.context.scene.collection.children.link(col)

    # Packed-dirt courtyard pad slightly raised 0.015 m over sand (with soft bevelled dirt border)
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=(0.0, 0.0, 0.012))
    yard = bpy.context.active_object
    yard.name = "CompoundDirtYard"
    yard.scale = (26.0, 22.0, 1.0)
    bpy.ops.object.transform_apply(scale=True)
    yard.data.materials.append(dirt_mat)
    # Move yard into col
    for c in list(yard.users_collection):
        c.objects.unlink(yard)
    col.objects.link(yard)

    # Rear compound perimeter wall (X=-10.5, running along Y) + Right wall (Y=+9.5) + Front-left breach
    for y in (-8.0, -4.0, 0.0, 4.0, 8.0):
        dup_piece(src_map, "SM_CompoundWall_Straight", (-10.5, y, 0.0), 0.0, col)
    dup_piece(src_map, "SM_CompoundWall_Corner", (-9.4, 9.6, 0.0), 90.0, col)
    for x in (-6.0, -2.0, 2.0, 6.0):
        if x == 2.0:
            dup_piece(src_map, "SM_CompoundWall_Breached", (x, 9.6, 0.0), 90.0, col)
        else:
            dup_piece(src_map, "SM_CompoundWall_Straight", (x, 9.6, 0.0), 90.0, col)
    # Front-left wall wing with gate
    dup_piece(src_map, "SM_CompoundWall_Straight", (-10.5, -11.5, 0.0), 0.0, col)
    dup_piece(src_map, "SM_CompoundWall_Gate", (-5.5, -9.8, 0.0), -90.0, col)
    dup_piece(src_map, "SM_TWall_360", (0.5, -9.8, 0.0), 90.0, col)
    dup_piece(src_map, "SM_TWall_360", (4.2, -9.8, 0.0), 90.0, col)

    # Left hero building: whitewashed 2F house (ruined variant next to intact wing, mirrors ref1!)
    dup_piece(src_map, "SM_House2F_Ruined", (-4.8, -3.5, 0.0), -18.0, col)
    # Right hero building: mud-brick timber-roof house with sandbagged parapet (mirrors ref1 right!)
    dup_piece(src_map, "SM_House1F_Courtyard", (7.4, -2.2, 0.0), 180.0, col)

    # Interior compound cover & props (mirrors ref1 cluster!)
    dup_piece(src_map, "SM_Sandbag_Straight", (-1.5, 5.2, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Sandbag_Straight", (0.7, 5.2, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Sandbag_MGNest", (5.2, 4.8, 0.0), -35.0, col)
    dup_piece(src_map, "SM_Prop_DrumCluster", (2.6, 7.2, 0.0), 22.0, col)
    dup_piece(src_map, "SM_Prop_AmmoCrates", (-6.2, 6.8, 0.0), 12.0, col)
    dup_piece(src_map, "SM_Prop_PalletJerrycans", (-4.1, 7.1, 0.0), -15.0, col)
    dup_piece(src_map, "SM_Prop_TirePile", (8.8, 6.5, 0.0), 40.0, col)
    dup_piece(src_map, "SM_Prop_Generator", (-7.6, 2.2, 0.0), 0.0, col)
    dup_piece(src_map, "SM_Prop_SatDish", (-8.1, -6.5, 0.0), 25.0, col)

    # Outside perimeter fortifications (hedgehogs & razor wire on sunlit ochre sand!)
    for hx, hy in [(-12.6, 4.2), (-12.8, 0.8), (-12.4, -3.5), (4.5, 11.8), (8.2, 11.6), (12.0, 9.8)]:
        dup_piece(src_map, "SM_CzechHedgehog", (hx, hy, 0.0), hx * 17.0, col)
    dup_piece(src_map, "SM_ConcertinaWire_5m", (-13.8, 6.5, 0.0), 0.0, col)
    dup_piece(src_map, "SM_ConcertinaWire_5m", (0.0, 12.6, 0.0), 90.0, col)

    # Background desert base context: watchtower, shipping containers, Hesco corner, tent, refinery edge
    dup_piece(src_map, "SM_Watchtower_Wood", (10.5, 7.6, 0.0), 135.0, col)
    dup_piece(src_map, "SM_Container20_Tan", (-14.5, -6.0, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Container20_RustRed", (-14.5, -8.7, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Container40_Green", (-17.5, -4.0, 0.0), 0.0, col)
    dup_piece(src_map, "SM_Hesco_Row3", (12.2, 1.5, 0.0), 0.0, col)
    dup_piece(src_map, "SM_Hesco_Corner", (12.2, -4.5, 0.0), 0.0, col)
    dup_piece(src_map, "SM_Tent_GPMedium", (-18.0, 8.5, 0.0), 25.0, col)
    dup_piece(src_map, "SM_House2F_Intact", (-16.8, -15.0, 0.0), 15.0, col)
    dup_piece(src_map, "SM_Refinery_TankVert", (18.5, 13.0, 0.0), 0.0, col)
    dup_piece(src_map, "SM_Refinery_TankHoriz", (19.5, 3.0, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Refinery_PipeRack_10m", (14.5, 13.5, 0.0), 90.0, col)
    dup_piece(src_map, "SM_Refinery_FlareStack", (24.5, 16.0, 0.0), 0.0, col)

    # Low sun from upper-left casting long crisp shadows toward right/rear (mirrors ref1!)
    sun.rotation_euler = Euler((math.radians(56), math.radians(8), math.radians(-135)), "XYZ")
    bpy.context.scene.render.resolution_x = 1600
    bpy.context.scene.render.resolution_y = 900
    cam.data.lens = 36.0
    aim_camera(cam, Vector((-0.2, 1.2, 1.4)), dist=31.0, elev_deg=41.0, azim_deg=-68.0)

    out_path = os.path.join(PREV_DIR, "diorama_compound_ref1.png")
    bpy.context.scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)

    # Also render a tighter Hesco + sandbags + artillery-angle shot mirroring ref4!
    for o in list(col.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    bpy.data.collections.remove(col)

    col4 = bpy.data.collections.new("Diorama_Ref4")
    bpy.context.scene.collection.children.link(col4)
    dup_piece(src_map, "SM_Hesco_Row3", (0.0, -3.6, 0.0), 0.0, col4)
    dup_piece(src_map, "SM_Hesco_Row3", (0.0, 0.0, 0.0), 0.0, col4)
    dup_piece(src_map, "SM_Hesco_Corner", (-0.6, 3.1, 0.0), 0.0, col4)
    dup_piece(src_map, "SM_Hesco_Row3", (-3.1, 3.7, 0.0), 90.0, col4)
    dup_piece(src_map, "SM_Hesco_Row3", (-6.7, 3.7, 0.0), 90.0, col4)
    dup_piece(src_map, "SM_Sandbag_MGNest", (-4.8, -4.5, 0.0), 25.0, col4)
    dup_piece(src_map, "SM_Sandbag_Curved", (3.8, -6.5, 0.0), -35.0, col4)
    dup_piece(src_map, "SM_Prop_AmmoCrates", (-2.6, -1.8, 0.0), 15.0, col4)
    dup_piece(src_map, "SM_Prop_PalletJerrycans", (-1.8, 1.4, 0.0), -12.0, col4)
    dup_piece(src_map, "SM_Prop_DrumCluster", (-5.5, 1.2, 0.0), 50.0, col4)
    dup_piece(src_map, "SM_ConcertinaWire_5m", (3.4, -0.5, 0.0), 0.0, col4)
    dup_piece(src_map, "SM_CzechHedgehog", (4.8, 2.2, 0.0), 30.0, col4)
    dup_piece(src_map, "SM_CzechHedgehog", (4.8, 4.4, 0.0), 70.0, col4)
    dup_piece(src_map, "SM_Hangar_Quonset", (-22.0, 20.0, 0.0), -15.0, col4)
    dup_piece(src_map, "SM_Tent_GPMedium", (-15.0, -8.5, 0.0), 0.0, col4)

    sun.rotation_euler = Euler((math.radians(60), math.radians(10), math.radians(-115)), "XYZ")
    bpy.context.scene.render.resolution_x = 1280
    bpy.context.scene.render.resolution_y = 720
    cam.data.lens = 38.0
    aim_camera(cam, Vector((-1.4, 0.6, 0.8)), dist=19.5, elev_deg=38.0, azim_deg=-132.0)

    out4 = os.path.join(PREV_DIR, "diorama_hesco_ref4.png")
    bpy.context.scene.render.filepath = out4
    bpy.ops.render.render(write_still=True)

    for o in list(col4.objects):
        bpy.data.objects.remove(o, do_unlink=True)
    bpy.data.collections.remove(col4)
    return out_path


def main() -> None:
    print("=== RENDERING COH DESERT KIT PREVIEWS (EEVEE) ===")
    bpy.ops.wm.open_mainfile(filepath=BLEND_PATH)
    with open(os.path.join(OUT_DIR, "kit_manifest.json"), "r", encoding="utf-8") as f:
        manifest = json.load(f)

    # Hide all original kit pieces & UCX collision meshes
    src_map: dict[str, bpy.types.Object] = {}
    for o in list(bpy.data.objects):
        if o.type == "MESH":
            o.hide_render = True
            if not o.name.startswith("UCX_"):
                src_map[o.name] = o

    sand_mat = make_sand_ground_mat()
    dirt_mat = make_packed_dirt_mat()
    sun, cam = setup_scene_lighting()
    ground = build_ground_plane(160.0, sand_mat)

    scn = bpy.context.scene
    scn.render.image_settings.file_format = "PNG"
    scn.render.resolution_x = 640
    scn.render.resolution_y = 480

    # 1. Per-piece 45 deg RTS renders
    piece_pngs = []
    for pinfo in manifest["pieces"]:
        nm = pinfo["name"]
        obj = src_map[nm]
        sz = pinfo["size_m"]
        diag = math.sqrt(sz[0] ** 2 + sz[1] ** 2 + sz[2] ** 2)
        obj.hide_render = False
        aim_camera(cam, Vector((0, 0, sz[2] * 0.42)), dist=max(2.6, diag * 1.48), elev_deg=38.0, azim_deg=-42.0)
        out_p = os.path.join(PREV_DIR, f"{nm}.png")
        scn.render.filepath = out_p
        bpy.ops.render.render(write_still=True)
        obj.hide_render = True
        piece_pngs.append(out_p)
        print(f"Rendered {nm}.png")

    # 2. Contact sheets (18 pieces + 17 pieces = clean readable grids!)
    make_contact_sheet(piece_pngs[:18], os.path.join(PREV_DIR, "sheet_structures_a.png"), cols=6)
    make_contact_sheet(piece_pngs[18:], os.path.join(PREV_DIR, "sheet_industrial_props.png"), cols=6)
    print("Saved contact sheets.")

    # 3. Hero Compound Diorama (ref1) + Hesco Emplacement Diorama (ref4)
    d1 = render_compound_diorama_ref1(src_map, sand_mat, dirt_mat, cam, sun)
    print(f"Rendered diorama: {d1}")
    print("=== DONE RENDERING PREVIEWS ===")


if __name__ == "__main__":
    main()
