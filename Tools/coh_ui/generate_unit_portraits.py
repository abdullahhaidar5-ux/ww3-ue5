"""Render 14 gritty Company of Heroes MW3 style 256x256 military unit portrait cards
from the project's real 3D FBX assets (infantry, 10 Desert Storm vehicles, 2 structures)
using Blender 5.3 EEVEE + numpy tactical grading (zero PIL dependency, zero text).

Run with Blender 5.3:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" -b -P Tools/coh_ui/generate_unit_portraits.py

Outputs:
  Tools/coh_ui/portraits/T_UnitPort_Inf_US.png
  Tools/coh_ui/portraits/T_UnitPort_Inf_OPFOR.png
  Tools/coh_ui/portraits/T_UnitPort_M1A2_Abrams.png
  Tools/coh_ui/portraits/T_UnitPort_M2A3_Bradley.png
  Tools/coh_ui/portraits/T_UnitPort_LAV25.png
  Tools/coh_ui/portraits/T_UnitPort_M1151_Humvee.png
  Tools/coh_ui/portraits/T_UnitPort_T72A.png
  Tools/coh_ui/portraits/T_UnitPort_T55A.png
  Tools/coh_ui/portraits/T_UnitPort_BMP1.png
  Tools/coh_ui/portraits/T_UnitPort_BTR80.png
  Tools/coh_ui/portraits/T_UnitPort_Hilux_DShK.png
  Tools/coh_ui/portraits/T_UnitPort_Hilux_ZU23.png
  Tools/coh_ui/portraits/T_UnitPort_Bld_FOB.png
  Tools/coh_ui/portraits/T_UnitPort_Bld_Compound.png
  Tools/coh_ui/contact_sheet_portraits.png  (4x4 visual QA contact sheet)
"""

from __future__ import annotations

import json
import math
import os
import struct
import tempfile
import zlib
import numpy as np

import bpy
from mathutils import Euler, Vector


SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
REPO_ROOT = os.path.abspath(os.path.join(SCRIPT_DIR, "..", ".."))
OUT_DIR = os.path.join(SCRIPT_DIR, "portraits")
CONTACT_SHEET_PATH = os.path.join(SCRIPT_DIR, "contact_sheet_portraits.png")

INF_EXPORT_DIR = os.path.join(REPO_ROOT, "Tools", "coh_infantry", "export")
INF_TEX_DIR = os.path.join(REPO_ROOT, "Tools", "coh_infantry", "textures")
VEH_OUT_DIR = os.path.join(REPO_ROOT, "Tools", "coh_vehicles", "out")
VEH_TEX_DIR = os.path.join(VEH_OUT_DIR, "textures")
VEH_MANIFEST_PATH = os.path.join(VEH_OUT_DIR, "vehicles_manifest.json")
KIT_OUT_DIR = os.path.join(REPO_ROOT, "Tools", "coh_kit", "out")
KIT_TEX_DIR = os.path.join(KIT_OUT_DIR, "textures")

PORTRAIT_SIZE = 256
RENDER_SIZE = 512  # 2x supersampled then box-downsampled for ultra-crisp 256x256 edges


# ---------------------------------------------------------------------------
# Pure-stdlib + numpy PNG writer (matches generate_coh_ui.py, zero PIL needed)
# ---------------------------------------------------------------------------
def _png_chunk(tag: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(tag + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)


def save_rgba_png(path: str, rgba: np.ndarray) -> None:
    h, w, c = rgba.shape
    assert c == 4 and rgba.dtype == np.uint8
    raw = np.concatenate(
        [np.zeros((h, 1), dtype=np.uint8), rgba.reshape(h, w * 4)], axis=1
    ).tobytes()
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    data = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(raw, level=9))
        + _png_chunk(b"IEND", b"")
    )
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def load_blender_image_rgba_f32(path: str) -> np.ndarray:
    """Load an image via bpy.data.images into (H, W, 4) float32 top-to-bottom [0..1]."""
    img = bpy.data.images.load(path, check_existing=False)
    w, h = img.size
    buf = np.empty(w * h * 4, dtype=np.float32)
    img.pixels.foreach_get(buf)
    bpy.data.images.remove(img)
    arr = buf.reshape((h, w, 4))
    return np.flipud(arr).copy()


def downsample_2x(arr: np.ndarray) -> np.ndarray:
    h, w, c = arr.shape
    assert h % 2 == 0 and w % 2 == 0
    return arr.reshape(h // 2, 2, w // 2, 2, c).mean(axis=(1, 3))


# ---------------------------------------------------------------------------
# Gritty CoH MW3 Military Portrait Backdrop & Filmic Grade
# ---------------------------------------------------------------------------
def make_coh_backdrop(size: int, style: str, seed: int) -> np.ndarray:
    """Desaturated gritty desert/olive studio backdrop with subtle atmospheric glow & texture."""
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    nx = (x + 0.5) / size  # 0..1
    ny = (y + 0.5) / size  # 0..1 (0=top, 1=bottom)

    # Style palettes (muted, gritty military tones matching CoH MW3 ref1/ref2/ref6)
    if style == "us":
        # Warm dusty desert-tan horizon haze fading to dark olive-charcoal
        top_col = np.array([0.075, 0.088, 0.095], dtype=np.float32)
        mid_col = np.array([0.245, 0.215, 0.165], dtype=np.float32)
        bot_col = np.array([0.055, 0.052, 0.044], dtype=np.float32)
        glow_col = np.array([0.34, 0.27, 0.17], dtype=np.float32)
    elif style == "opfor":
        # Gritty burnt-ochre / gunmetal smoke haze
        top_col = np.array([0.082, 0.072, 0.068], dtype=np.float32)
        mid_col = np.array([0.255, 0.185, 0.135], dtype=np.float32)
        bot_col = np.array([0.048, 0.042, 0.038], dtype=np.float32)
        glow_col = np.array([0.36, 0.22, 0.12], dtype=np.float32)
    else:  # building / structure
        # Desaturated khaki-olive dusk sky + dusty horizon
        top_col = np.array([0.068, 0.082, 0.092], dtype=np.float32)
        mid_col = np.array([0.235, 0.215, 0.172], dtype=np.float32)
        bot_col = np.array([0.058, 0.054, 0.045], dtype=np.float32)
        glow_col = np.array([0.30, 0.26, 0.18], dtype=np.float32)

    # Vertical sky-to-ground tactical gradient
    horizon_y = 0.58
    t_top = np.clip(ny / horizon_y, 0.0, 1.0)[..., None]
    t_bot = np.clip((ny - horizon_y) / (1.0 - horizon_y), 0.0, 1.0)[..., None]
    bg = np.where(
        ny[..., None] < horizon_y,
        top_col * (1.0 - t_top * t_top) + mid_col * (t_top * t_top),
        mid_col * (1.0 - t_bot * 0.85) + bot_col * (t_bot * 0.85),
    )

    # Subtle radial backlight halo behind subject center
    dx = (nx - 0.50) * 1.15
    dy = (ny - 0.46) * 1.30
    rad = np.sqrt(dx * dx + dy * dy)
    halo = np.exp(-(rad * rad) * 3.8)[..., None]
    bg = bg + glow_col * halo * 0.42

    # Soft drifting desert smoke / cloud texture via multi-frequency trig + smooth noise
    cloud = (
        0.50 * np.sin(nx * 5.2 + ny * 2.1 + seed * 0.7)
        + 0.30 * np.cos(nx * 11.4 - ny * 4.8 + seed * 1.3)
        + 0.20 * np.sin((nx + ny) * 18.0 + seed * 2.1)
    )
    bg = bg * (1.0 + 0.075 * cloud[..., None])

    # Subtle diagonal tactical grit grain
    grain = rng.normal(0.0, 0.011, (size, size, 1)).astype(np.float32)
    bg = np.clip(bg + grain, 0.0, 1.0)
    return bg


def composite_and_grade(fg_rgba: np.ndarray, style: str, seed: int) -> np.ndarray:
    """Composite supersampled render onto CoH backdrop, apply moody vignette,
    desaturation/contrast curve, subtle scanline/grain polish, and thin steel inner rim."""
    # Downsample 512 -> 256 cleanly
    if fg_rgba.shape[0] == PORTRAIT_SIZE * 2:
        fg = downsample_2x(fg_rgba)
    else:
        fg = fg_rgba

    h, w, _ = fg.shape
    bg_rgb = make_coh_backdrop(w, style, seed)

    alpha = np.clip(fg[..., 3:4], 0.0, 1.0)
    # Blender PNG output is straight alpha; boost alpha slightly at solid core to prevent haloing
    fg_rgb = np.clip(fg[..., :3], 0.0, 1.0)

    # Slight contrast + gritty desaturation pass on subject so it reads like CoH MW3 unit cards
    lum = fg_rgb[..., 0:1] * 0.299 + fg_rgb[..., 1:2] * 0.587 + fg_rgb[..., 2:3] * 0.114
    fg_rgb = fg_rgb * 0.84 + lum * 0.16  # 16% tactical desaturation
    # Filmic S-curve contrast boost
    fg_rgb = np.clip((fg_rgb - 0.5) * 1.14 + 0.51, 0.0, 1.0)
    # Warm desert key / cool shadow split-toning
    shadow_w = np.clip(1.0 - lum * 1.6, 0.0, 1.0)
    hi_w = np.clip((lum - 0.45) * 1.8, 0.0, 1.0)
    fg_rgb = fg_rgb + shadow_w * np.array([-0.012, -0.004, 0.012], dtype=np.float32)
    fg_rgb = fg_rgb + hi_w * np.array([0.022, 0.014, -0.008], dtype=np.float32)
    fg_rgb = np.clip(fg_rgb, 0.0, 1.0)

    # Subtle dark contact/separation shadow directly behind subject alpha
    comp = fg_rgb * alpha + bg_rgb * (1.0 - alpha)

    # Moody corner vignette
    y, x = np.mgrid[0:h, 0:w].astype(np.float32)
    nx = (x + 0.5) / w - 0.5
    ny = (y + 0.5) / h - 0.5
    dist = np.sqrt(nx * nx * 2.1 + ny * ny * 2.1)
    vig = np.clip(1.0 - np.maximum(0.0, dist - 0.34) * 1.22, 0.28, 1.0)[..., None]
    comp = comp * vig

    # Lower-edge dark grounding gradient (helps veterancy stars & flag badge pop cleanly!)
    bot_fade = np.clip((y / h - 0.72) / 0.28, 0.0, 1.0)[..., None]
    comp = comp * (1.0 - bot_fade * 0.48)

    # Very subtle CRT/recon scanlines + micro film grain (CoH tactical grit, never noisy)
    scan = (1.0 - 0.032 * ((y % 2) == 0).astype(np.float32))[..., None]
    rng = np.random.default_rng(seed + 77)
    micro = rng.normal(0.0, 0.007, (h, w, 1)).astype(np.float32)
    comp = np.clip(comp * scan + micro, 0.0, 1.0)

    # Thin dark inner 2px vignette frame border (subtle gunmetal edge, zero text)
    edge = np.minimum(np.minimum(x, w - 1 - x), np.minimum(y, h - 1 - y))
    comp = np.where((edge < 2.0)[..., None], comp * 0.35 + 0.03, comp)
    comp = np.where(((edge >= 2.0) & (edge < 3.0))[..., None], comp * 0.72 + 0.07, comp)

    rgba_out = np.ones((h, w, 4), dtype=np.float32)
    rgba_out[..., :3] = comp
    return np.clip(np.round(rgba_out * 255.0), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------
# Blender Scene & Material Helpers
# ---------------------------------------------------------------------------
def clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.length_unit = "METERS"
    scene.unit_settings.scale_length = 1.0


def setup_portrait_renderer(scene: bpy.types.Scene) -> None:
    scene.render.engine = "BLENDER_EEVEE"
    scene.render.resolution_x = RENDER_SIZE
    scene.render.resolution_y = RENDER_SIZE
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = True
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"
    scene.view_settings.view_transform = "AgX"
    try:
        scene.view_settings.look = "AgX - Medium High Contrast"
    except Exception:
        pass
    scene.view_settings.exposure = -0.15
    try:
        scene.eevee.taa_render_samples = 24
        scene.eevee.use_shadows = True
        scene.eevee.use_raytracing = False
    except Exception:
        pass

    # Neutral-warm studio world (weak so directional key + dramatic rim sculpt silhouette!)
    world = bpy.data.worlds.new("PortraitWorld")
    scene.world = world
    world.use_nodes = True
    nt = world.node_tree
    nt.nodes.clear()
    bg = nt.nodes.new("ShaderNodeBackground")
    bg.inputs["Color"].default_value = (0.36, 0.35, 0.33, 1.0)
    bg.inputs["Strength"].default_value = 0.55
    out_w = nt.nodes.new("ShaderNodeOutputWorld")
    nt.links.new(bg.outputs["Background"], out_w.inputs["Surface"])


def add_three_point_lights(scene: bpy.types.Scene, center: Vector, radius: float, key_dir: Vector, rim_dir: Vector) -> None:
    """Dramatic military portrait lighting: warm desert key + cool steel fill + sharp rim."""
    def _make_area(name: str, pos: Vector, target: Vector, energy: float, color, size: float) -> None:
        ld = bpy.data.lights.new(name, type="AREA")
        ld.energy = energy
        ld.color = color
        ld.size = size
        lo = bpy.data.objects.new(name, ld)
        scene.collection.objects.link(lo)
        lo.location = pos
        lo.rotation_euler = (target - pos).to_track_quat("-Z", "Y").to_euler()

    # Scale area light power quadratically with distance (Blender physical area light falloff)
    dist = max(1.2, radius * 2.8)
    scale_e = (dist / 2.5) ** 2

    # Warm desert-sun key light (front-left high 3/4, balanced so desert tan/white hulls keep crisp detail)
    _make_area(
        "KeyLight",
        center + key_dir.normalized() * dist,
        center,
        energy=165.0 * scale_e,
        color=(1.0, 0.88, 0.70),
        size=max(0.7, radius * 1.25),
    )

    # Cool steel-olive fill (opposite side, low intensity so shadows stay moody & crisp)
    fill_dir = Vector((-key_dir.x, -key_dir.y, 0.35))
    _make_area(
        "FillLight",
        center + fill_dir.normalized() * (dist * 1.15),
        center,
        energy=54.0 * scale_e,
        color=(0.66, 0.78, 0.92),
        size=max(1.0, radius * 1.8),
    )

    # Crisp amber rim backlight to carve unit silhouette out of the dark vignette!
    _make_area(
        "RimLight",
        center + rim_dir.normalized() * (dist * 0.95),
        center,
        energy=270.0 * scale_e,
        color=(1.0, 0.84, 0.56),
        size=max(0.5, radius * 0.85),
    )


def make_pbr_mat(
    name: str,
    bc_path: str | None = None,
    n_path: str | None = None,
    orm_path: str | None = None,
    base_color=(0.45, 0.42, 0.36, 1.0),
    roughness: float = 0.78,
    metallic: float = 0.05,
    orm_is_arm: bool = False,
    alpha_clip: bool = False,
) -> bpy.types.Material:
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = base_color
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    if bc_path and os.path.isfile(bc_path):
        tb = nt.nodes.new("ShaderNodeTexImage")
        tb.image = bpy.data.images.load(bc_path, check_existing=True)
        tb.image.colorspace_settings.name = "sRGB"
        nt.links.new(tb.outputs["Color"], bsdf.inputs["Base Color"])
        if alpha_clip:
            nt.links.new(tb.outputs["Alpha"], bsdf.inputs["Alpha"])

    if orm_path and os.path.isfile(orm_path):
        to = nt.nodes.new("ShaderNodeTexImage")
        to.image = bpy.data.images.load(orm_path, check_existing=True)
        to.image.colorspace_settings.name = "Non-Color"
        sep = nt.nodes.new("ShaderNodeSeparateColor")
        nt.links.new(to.outputs["Color"], sep.inputs["Color"])
        # Both ORM (AO, Rough, Metal) and ARM (AO, Rough, Metal) put Roughness in G, Metallic in B!
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    if n_path and os.path.isfile(n_path):
        tn = nt.nodes.new("ShaderNodeTexImage")
        tn.image = bpy.data.images.load(n_path, check_existing=True)
        tn.image.colorspace_settings.name = "Non-Color"
        nm = nt.nodes.new("ShaderNodeNormalMap")
        nm.inputs["Strength"].default_value = 0.85
        nt.links.new(tn.outputs["Color"], nm.inputs["Color"])
        nt.links.new(nm.outputs["Normal"], bsdf.inputs["Normal"])

    return mat


def compute_world_bbox(objs: list[bpy.types.Object]) -> tuple[Vector, Vector]:
    bpy.context.view_layer.update()
    mins = Vector((1e9, 1e9, 1e9))
    maxs = Vector((-1e9, -1e9, -1e9))
    found = False
    for o in objs:
        if o.type != "MESH" or o.hide_render:
            continue
        for corner in o.bound_box:
            wc = o.matrix_world @ Vector(corner)
            mins.x = min(mins.x, wc.x)
            mins.y = min(mins.y, wc.y)
            mins.z = min(mins.z, wc.z)
            maxs.x = max(maxs.x, wc.x)
            maxs.y = max(maxs.y, wc.y)
            maxs.z = max(maxs.z, wc.z)
            found = True
    if not found:
        return Vector((-1, -1, 0)), Vector((1, 1, 2))
    return mins, maxs


def import_fbx_objects(fbx_path: str) -> list[bpy.types.Object]:
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=fbx_path, use_anim=False)
    return [o for o in bpy.data.objects if o not in before]


def render_camera_to_rgba(scene: bpy.types.Scene, cam_loc: Vector, cam_target: Vector, lens_mm: float = 55.0) -> np.ndarray:
    cd = bpy.data.cameras.new("PortraitCam")
    cd.lens = lens_mm
    cd.clip_start = 0.05
    cd.clip_end = 500.0
    co = bpy.data.objects.new("PortraitCam", cd)
    scene.collection.objects.link(co)
    co.location = cam_loc
    co.rotation_euler = (cam_target - cam_loc).to_track_quat("-Z", "Y").to_euler()
    scene.camera = co

    with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tf:
        tmp_path = tf.name
    try:
        scene.render.filepath = tmp_path
        bpy.ops.render.render(write_still=True)
        return load_blender_image_rgba_f32(tmp_path)
    finally:
        if os.path.exists(tmp_path):
            os.remove(tmp_path)


# ---------------------------------------------------------------------------
# 1. Infantry Portraits (US Marine & OPFOR Fighter — heroic chest-up bust!)
# ---------------------------------------------------------------------------
def _apply_infantry_materials(mesh_objs: list[bpy.types.Object], is_us: bool) -> None:
    def _t(stem: str) -> tuple[str, str, str]:
        return (
            os.path.join(INF_TEX_DIR, f"{stem}_D.png"),
            os.path.join(INF_TEX_DIR, f"{stem}_N.png"),
            os.path.join(INF_TEX_DIR, f"{stem}_ARM.png"),
        )

    mat_cache: dict[str, bpy.types.Material] = {}

    def _get(key: str) -> bpy.types.Material:
        if key in mat_cache:
            return mat_cache[key]
        if key == "us_ocp":
            m = make_pbr_mat("M_US_OCP", *_t("T_Sol_US_OCP"), orm_is_arm=True)
        elif key == "us_gear":
            m = make_pbr_mat("M_US_Gear", *_t("T_Sol_US_Gear"), orm_is_arm=True)
        elif key == "op_khaki":
            m = make_pbr_mat("M_OP_Khaki", *_t("T_Sol_OPFOR_Khaki"), orm_is_arm=True)
        elif key == "op_olive":
            m = make_pbr_mat("M_OP_Olive", *_t("T_Sol_OPFOR_Uniform"), orm_is_arm=True)
        elif key == "op_gear":
            m = make_pbr_mat("M_OP_Gear", *_t("T_Sol_OPFOR_Gear"), orm_is_arm=True)
        elif key == "kef_red":
            m = make_pbr_mat("M_Kef_Red", *_t("T_Sol_Keffiyeh_Red"), orm_is_arm=True)
        elif key == "skin":
            m = make_pbr_mat("M_Skin", *_t("T_Sol_Skin"), roughness=0.88, metallic=0.0, orm_is_arm=True)
        elif key == "boots":
            m = make_pbr_mat("M_Boots", *_t("T_Sol_BootsGloves"), orm_is_arm=True)
        elif key == "lens":
            m = make_pbr_mat("M_Lens", base_color=(0.04, 0.06, 0.05, 1.0), roughness=0.14, metallic=0.25)
        elif key == "eyes":
            m = make_pbr_mat("M_Eyes", base_color=(0.08, 0.06, 0.05, 1.0), roughness=0.20, metallic=0.0)
        elif key == "dark":
            m = make_pbr_mat("M_Hair", base_color=(0.05, 0.04, 0.035, 1.0), roughness=0.88, metallic=0.0)
        elif key == "m4":
            m = make_pbr_mat("M_M4", *_t("T_Wep_M4_Metal"), roughness=0.45, metallic=0.72, orm_is_arm=True)
        elif key == "ak":
            m = make_pbr_mat("M_AK", *_t("T_Wep_AK_Wood"), roughness=0.58, metallic=0.35, orm_is_arm=True)
        else:
            m = make_pbr_mat(f"M_{key}", base_color=(0.24, 0.22, 0.19, 1.0), roughness=0.80, metallic=0.10)
        mat_cache[key] = m
        return m

    for o in mesh_objs:
        if o.type != "MESH":
            continue
        for idx, slot in enumerate(o.material_slots):
            sname = (slot.material.name if slot.material else slot.name).lower()
            if "lens" in sname or "goggle" in sname or "visor" in sname:
                target = _get("lens")
            elif "eye" in sname:
                target = _get("eyes")
            elif "skin" in sname:
                target = _get("skin")
            elif "hair" in sname or "beard" in sname:
                target = _get("dark")
            elif "boot" in sname or "glove" in sname:
                target = _get("boots")
            elif "headgear" in sname or "keffiyeh" in sname or "shemagh" in sname:
                target = _get("us_gear" if is_us else "kef_red")
            elif "gear" in sname or "vest" in sname or "helmet" in sname or "pouch" in sname:
                target = _get("us_gear" if is_us else "op_gear")
            elif "pant" in sname:
                target = _get("us_ocp" if is_us else "op_olive")
            elif "top" in sname or "uniform" in sname or "shirt" in sname:
                target = _get("us_ocp" if is_us else "op_khaki")
            elif "ak" in sname or "wood" in sname:
                target = _get("ak")
            elif "m4" in sname or "wep" in sname or "rifle" in sname:
                target = _get("m4")
            else:
                target = _get("us_ocp" if is_us else "op_khaki")
            o.data.materials[idx] = target


def render_infantry_portrait(portrait_name: str, fbx_name: str, wep_fbx: str, is_us: bool, seed: int) -> np.ndarray:
    clear_scene()
    scene = bpy.context.scene
    setup_portrait_renderer(scene)

    sol_path = os.path.join(INF_EXPORT_DIR, fbx_name)
    objs = import_fbx_objects(sol_path)
    meshes = [o for o in objs if o.type == "MESH"]
    _apply_infantry_materials(meshes, is_us=is_us)

    # Relax A-pose arms downward cleanly if armature exists so the bust looks natural in a portrait!
    arms = [o for o in objs if o.type == "ARMATURE"]
    for arm in arms:
        bpy.context.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode="POSE")
        for pb in arm.pose.bones:
            bn = pb.name.lower()
            pb.rotation_mode = "XYZ"
            if bn in ("upperarm_l", "upper_arm_l"):
                pb.rotation_euler = Euler((math.radians(18), math.radians(10), math.radians(-26)), "XYZ")
            elif bn in ("upperarm_r", "upper_arm_r"):
                pb.rotation_euler = Euler((math.radians(24), math.radians(-12), math.radians(28)), "XYZ")
            elif bn in ("lowerarm_l", "forearm_l"):
                pb.rotation_euler = Euler((math.radians(0), math.radians(0), math.radians(58)), "XYZ")
            elif bn in ("lowerarm_r", "forearm_r"):
                pb.rotation_euler = Euler((math.radians(0), math.radians(0), math.radians(-62)), "XYZ")
            elif bn == "head":
                pb.rotation_euler = Euler((math.radians(-4), math.radians(0), math.radians(12 if is_us else -10)), "XYZ")
        bpy.ops.object.mode_set(mode="OBJECT")

    bpy.context.view_layer.update()
    mins, maxs = compute_world_bbox(meshes)
    size = maxs - mins
    h_tot = max(0.5, size.z)

    # Place rifle slung diagonally across chest/shoulder for unmistakable combat silhouette
    wep_path = os.path.join(INF_EXPORT_DIR, wep_fbx)
    if os.path.isfile(wep_path):
        wep_objs = import_fbx_objects(wep_path)
        wep_meshes = [o for o in wep_objs if o.type == "MESH"]
        _apply_infantry_materials(wep_meshes, is_us=is_us)
        wmin, wmax = compute_world_bbox(wep_meshes)
        wsize = wmax - wmin
        w_len = max(wsize.x, wsize.y, wsize.z, 0.01)
        # Normalize weapon length to ~0.48 * soldier height
        target_wlen = h_tot * 0.48
        wscale = target_wlen / w_len
        wcenter = (wmin + wmax) * 0.5
        chest_pt = Vector((
            (mins.x + maxs.x) * 0.5,
            mins.y - size.y * 0.06,  # slightly in front of chest (-Y is front in UE FBX import)
            mins.z + h_tot * 0.72,
        ))
        for wm in wep_meshes:
            wm.scale = (wscale, wscale, wscale)
            wm.location = chest_pt - wcenter * wscale
            wm.rotation_euler = Euler((math.radians(12), math.radians(-32), math.radians(18)), "XYZ")

    # Frame tight chest-up hero portrait with breathing headroom above helmet/shemagh
    cx = (mins.x + maxs.x) * 0.5
    cy = (mins.y + maxs.y) * 0.5
    target = Vector((cx, cy, mins.z + h_tot * 0.785))
    bust_r = h_tot * 0.27

    yaw = math.radians(24.0 if is_us else -22.0)
    cam_dist = bust_r * 3.30
    cam_loc = Vector((
        target.x + math.sin(yaw) * cam_dist,
        target.y - math.cos(yaw) * cam_dist,
        target.z + bust_r * 0.10,
    ))

    add_three_point_lights(
        scene,
        target,
        bust_r * 1.4,
        key_dir=Vector((0.85 if is_us else -0.85, -0.75, 0.65)),
        rim_dir=Vector((-0.90 if is_us else 0.90, 0.85, 0.55)),
    )

    fg = render_camera_to_rgba(scene, cam_loc, target, lens_mm=68.0)
    rgba = composite_and_grade(fg, style=("us" if is_us else "opfor"), seed=seed)
    out_path = os.path.join(OUT_DIR, f"T_UnitPort_{portrait_name}.png")
    save_rgba_png(out_path, rgba)
    print(f"[PORTRAIT] Rendered {out_path} (bbox_h={h_tot:.2f}m)")
    return rgba


# ---------------------------------------------------------------------------
# 2. Vehicle Portraits (10 Desert Storm Vehicles from FBX + vehicles_manifest.json)
# ---------------------------------------------------------------------------
VEH_MAT_TEX_MAP = {
    "mi_veh_us_carc_tan": ("T_Veh_US_CARC_Tan", False),
    "mi_veh_us_carc_trim": ("T_Veh_US_CARC_Trim", False),
    "mi_veh_opfor_olivesand": ("T_Veh_OPFOR_OliveSand", False),
    "mi_veh_opfor_t55_worn": ("T_Veh_OPFOR_T55_Worn", False),
    "mi_veh_hilux_white": ("T_Veh_Hilux_White", False),
    "mi_veh_hilux_rustred": ("T_Veh_Hilux_RustRed", False),
    "mi_veh_gunmetal": ("T_Veh_Gunmetal", False),
    "mi_veh_trackrubber": ("T_Veh_TrackRubber", False),
    "mi_veh_opticsglass": ("T_Veh_OpticsGlass", False),
    "mi_veh_detailsatlas": ("T_Veh_DetailsAtlas", False),
    "mi_veh_decals_us": ("T_Veh_Decals_US", True),
    "mi_veh_decals_opfor": ("T_Veh_Decals_OPFOR", True),
}


def _apply_vehicle_materials(mesh_objs: list[bpy.types.Object]) -> None:
    mat_cache: dict[str, bpy.types.Material] = {}
    for o in mesh_objs:
        if o.type != "MESH":
            continue
        for idx, slot in enumerate(o.material_slots):
            raw_name = (slot.material.name if slot.material else slot.name).lower()
            # Strip Blender .001 suffixes
            base_key = raw_name.split(".")[0]
            if base_key in mat_cache:
                o.data.materials[idx] = mat_cache[base_key]
                continue
            matched = None
            for k, (stem, is_decal) in VEH_MAT_TEX_MAP.items():
                if k in base_key or stem.lower() in base_key:
                    matched = (stem, is_decal)
                    break
            if matched:
                stem, is_decal = matched
                m = make_pbr_mat(
                    f"M_{stem}",
                    os.path.join(VEH_TEX_DIR, f"{stem}_BC.png"),
                    os.path.join(VEH_TEX_DIR, f"{stem}_N.png"),
                    os.path.join(VEH_TEX_DIR, f"{stem}_ORM.png"),
                    alpha_clip=is_decal,
                )
            else:
                m = make_pbr_mat(f"M_{base_key}", base_color=(0.35, 0.32, 0.25, 1.0), roughness=0.75, metallic=0.15)
            mat_cache[base_key] = m
            o.data.materials[idx] = m


def render_vehicle_portrait(veh_entry: dict, seed: int) -> np.ndarray:
    vname = veh_entry["name"]
    is_us = veh_entry.get("faction", "US").upper() == "US"
    clear_scene()
    scene = bpy.context.scene
    setup_portrait_renderer(scene)

    # Assemble vehicle from its individual exported FBX parts using exact manifest cm offsets -> meters!
    turret_off = Vector(veh_entry.get("turret_offset_cm", [0.0, 0.0, 0.0])) * 0.01
    gun_off = Vector(veh_entry.get("gun_offset_cm", [0.0, 0.0, 0.0])) * 0.01
    turret_yaw = math.radians(16.0 if is_us else -16.0)

    turret_root = bpy.data.objects.new("TurretPivot", None)
    turret_root.location = turret_off
    turret_root.rotation_euler = Euler((0.0, 0.0, turret_yaw), "XYZ")
    scene.collection.objects.link(turret_root)

    gun_root = bpy.data.objects.new("GunPivot", None)
    gun_root.parent = turret_root
    gun_root.location = gun_off
    gun_root.rotation_euler = Euler((0.0, math.radians(-4.0), 0.0), "XYZ")
    scene.collection.objects.link(gun_root)

    all_meshes: list[bpy.types.Object] = []
    wheel_l_objs: list[bpy.types.Object] = []
    wheel_r_objs: list[bpy.types.Object] = []

    for part in veh_entry.get("parts", []):
        role = part.get("role", "")
        fbx_rel = part.get("fbx_rel", "")
        fbx_path = os.path.join(VEH_OUT_DIR, fbx_rel)
        if not os.path.isfile(fbx_path):
            continue
        imported = import_fbx_objects(fbx_path)
        meshes = [o for o in imported if o.type == "MESH"]
        piv_m = Vector(part.get("pivot_world_cm", [0.0, 0.0, 0.0])) * 0.01

        if role == "turret":
            for m in meshes:
                m.parent = turret_root
                m.location = Vector((0.0, 0.0, 0.0))
                all_meshes.append(m)
        elif role == "gun":
            for m in meshes:
                m.parent = gun_root
                m.location = Vector((0.0, 0.0, 0.0))
                all_meshes.append(m)
        elif role in ("wheel_l", "roadwheel_l"):
            wheel_l_objs.extend(meshes)
        elif role in ("wheel_r", "roadwheel_r"):
            wheel_r_objs.extend(meshes)
        elif role in ("track_l", "track_r"):
            for m in meshes:
                m.location = piv_m
                all_meshes.append(m)
        else:  # hull
            for m in meshes:
                m.location = piv_m
                all_meshes.append(m)

    # Instance wheels at exact left/right offsets and hide source prototypes
    for protos, offsets_cm in [
        (wheel_l_objs, veh_entry.get("wheel_offsets_L_cm", [])),
        (wheel_r_objs, veh_entry.get("wheel_offsets_R_cm", [])),
    ]:
        for proto in protos:
            for idx, off_cm in enumerate(offsets_cm):
                inst = bpy.data.objects.new(f"{proto.name}_inst_{idx}", proto.data)
                inst.location = Vector(off_cm) * 0.01
                inst.rotation_euler = proto.rotation_euler.copy()
                inst.scale = proto.scale.copy()
                scene.collection.objects.link(inst)
                all_meshes.append(inst)
            proto.hide_render = True
            proto.hide_viewport = True

    _apply_vehicle_materials(all_meshes)

    mins, maxs = compute_world_bbox(all_meshes)
    center = (mins + maxs) * 0.5
    ext = (maxs - mins) * 0.5
    # Heroic low 3/4 front-quarter view (vehicles face +X in UE/manifest!)
    # Center on full bounds including gun barrel so barrel tips never touch frame edges
    is_mbt = vname in ("M1A2_Abrams", "T72A", "T55A")
    target = Vector((center.x + ext.x * (0.02 if is_mbt else 0.05), center.y, center.z + ext.z * 0.02))
    diag = math.sqrt(ext.x * ext.x + ext.y * ext.y + ext.z * ext.z)

    # Low heroic commander-level 3/4 camera angle (13 deg elevation, 34 deg off nose)
    az = math.radians(-34.0 if is_us else 34.0)
    el = math.radians(13.0 if is_mbt else 15.0)
    cam_dist = diag * (2.78 if is_mbt else 2.58)
    cam_loc = target + Vector((
        math.cos(el) * math.cos(az) * cam_dist,
        math.cos(el) * math.sin(az) * cam_dist,
        math.sin(el) * cam_dist,
    ))

    add_three_point_lights(
        scene,
        center,
        diag,
        key_dir=Vector((0.75, -0.80 if is_us else 0.80, 0.85)),
        rim_dir=Vector((-0.85, 0.70 if is_us else -0.70, 0.55)),
    )

    fg = render_camera_to_rgba(scene, cam_loc, target, lens_mm=54.0)
    rgba = composite_and_grade(fg, style=("us" if is_us else "opfor"), seed=seed)
    out_path = os.path.join(OUT_DIR, f"T_UnitPort_{vname}.png")
    save_rgba_png(out_path, rgba)
    print(f"[PORTRAIT] Rendered {out_path} (diag={diag:.2f}m)")
    return rgba


# ---------------------------------------------------------------------------
# 3. Structure Portraits (FOB Quonset Hangar & Desert 2F Compound)
# ---------------------------------------------------------------------------
KIT_MAT_TEX_MAP = {
    "mi_kit_plasterwhite": ("T_Kit_PlasterWhite", "T_Kit_PlasterWhite"),
    "mi_kit_plasterruined": ("T_Kit_PlasterRuined", "T_Kit_PlasterRuined"),
    "mi_kit_mudplaster": ("T_Kit_MudPlaster", "T_Kit_MudPlaster"),
    "mi_kit_concretewall": ("T_Kit_ConcreteWall", "T_Kit_ConcreteWall"),
    "mi_kit_hesco": ("T_Kit_Hesco", "T_Kit_Hesco"),
    "mi_kit_sandfill": ("T_Kit_SandFill", "T_Kit_SandFill"),
    "mi_kit_sandbag": ("T_Kit_Sandbag", "T_Kit_Sandbag"),
    "mi_kit_steeldark": ("T_Kit_SteelDark", "T_Kit_SteelDark"),
    "mi_kit_wood": ("T_Kit_Wood", "T_Kit_Wood"),
    "mi_kit_tentcanvas": ("T_Kit_TentCanvas", "T_Kit_TentCanvas"),
    "mi_kit_corrugated": ("T_Kit_Corrugated", "T_Kit_Corrugated"),
    "mi_kit_refinerymetal": ("T_Kit_RefineryMetal", "T_Kit_RefineryMetal"),
    "mi_kit_container_tan": ("T_Kit_Container_Tan", "T_Kit_Container"),
    "mi_kit_container_green": ("T_Kit_Container_Green", "T_Kit_Container"),
    "mi_kit_container_rustred": ("T_Kit_Container_RustRed", "T_Kit_Container"),
    "mi_kit_props": ("T_Kit_Props", "T_Kit_Props"),
}


def _apply_kit_materials(mesh_objs: list[bpy.types.Object]) -> None:
    mat_cache: dict[str, bpy.types.Material] = {}
    for o in mesh_objs:
        if o.type != "MESH":
            continue
        for idx, slot in enumerate(o.material_slots):
            raw = (slot.material.name if slot.material else slot.name).lower()
            base_key = raw.split(".")[0]
            if base_key in mat_cache:
                o.data.materials[idx] = mat_cache[base_key]
                continue
            matched = None
            for k, pair in KIT_MAT_TEX_MAP.items():
                if k in base_key or pair[0].lower() in base_key:
                    matched = pair
                    break
            if matched:
                bc_stem, no_stem = matched
                m = make_pbr_mat(
                    f"M_{bc_stem}",
                    os.path.join(KIT_TEX_DIR, f"{bc_stem}_BC.png"),
                    os.path.join(KIT_TEX_DIR, f"{no_stem}_N.png"),
                    os.path.join(KIT_TEX_DIR, f"{no_stem}_ORM.png"),
                )
            else:
                m = make_pbr_mat(f"M_{base_key}", base_color=(0.48, 0.42, 0.34, 1.0), roughness=0.86, metallic=0.05)
            mat_cache[base_key] = m
            o.data.materials[idx] = m


def render_building_portrait(portrait_name: str, fbx_name: str, az_deg: float, el_deg: float, seed: int) -> np.ndarray:
    clear_scene()
    scene = bpy.context.scene
    setup_portrait_renderer(scene)

    fbx_path = os.path.join(KIT_OUT_DIR, fbx_name)
    imported = import_fbx_objects(fbx_path)
    meshes = [o for o in imported if o.type == "MESH" and not o.name.startswith("UCX_")]
    for o in imported:
        if o.name.startswith("UCX_"):
            o.hide_render = True
            o.hide_viewport = True

    _apply_kit_materials(meshes)
    mins, maxs = compute_world_bbox(meshes)
    center = (mins + maxs) * 0.5
    ext = (maxs - mins) * 0.5
    target = Vector((center.x, center.y, center.z + ext.z * 0.04))
    diag = math.sqrt(ext.x * ext.x + ext.y * ext.y + ext.z * ext.z)

    az = math.radians(az_deg)
    el = math.radians(el_deg)
    cam_dist = diag * 2.55
    cam_loc = target + Vector((
        math.cos(el) * math.cos(az) * cam_dist,
        math.cos(el) * math.sin(az) * cam_dist,
        math.sin(el) * cam_dist,
    ))

    add_three_point_lights(
        scene,
        center,
        diag,
        key_dir=Vector((0.80, -0.75, 0.90)),
        rim_dir=Vector((-0.85, 0.80, 0.50)),
    )

    fg = render_camera_to_rgba(scene, cam_loc, target, lens_mm=50.0)
    rgba = composite_and_grade(fg, style="building", seed=seed)
    out_path = os.path.join(OUT_DIR, f"T_UnitPort_{portrait_name}.png")
    save_rgba_png(out_path, rgba)
    print(f"[PORTRAIT] Rendered {out_path} (diag={diag:.2f}m)")
    return rgba


# ---------------------------------------------------------------------------
# Contact Sheet Builder (4x4 grid with dark gunmetal gutters for QA inspection)
# ---------------------------------------------------------------------------
def build_contact_sheet(tiles: list[tuple[str, np.ndarray]], out_path: str) -> None:
    cols = 4
    rows = (len(tiles) + cols - 1) // cols
    gutter = 8
    w = cols * PORTRAIT_SIZE + (cols + 1) * gutter
    h = rows * PORTRAIT_SIZE + (rows + 1) * gutter
    sheet = np.zeros((h, w, 4), dtype=np.uint8)
    sheet[..., 0] = 22
    sheet[..., 1] = 24
    sheet[..., 2] = 28
    sheet[..., 3] = 255

    for idx, (_name, tile) in enumerate(tiles):
        r = idx // cols
        c = idx % cols
        y0 = gutter + r * (PORTRAIT_SIZE + gutter)
        x0 = gutter + c * (PORTRAIT_SIZE + gutter)
        sheet[y0 : y0 + PORTRAIT_SIZE, x0 : x0 + PORTRAIT_SIZE] = tile

    save_rgba_png(out_path, sheet)
    print(f"[PORTRAIT] Contact sheet saved: {out_path} ({len(tiles)} portraits, {w}x{h})")


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    rendered: list[tuple[str, np.ndarray]] = []

    # 1. Infantry (2)
    rendered.append((
        "Inf_US",
        render_infantry_portrait("Inf_US", "SKM_Soldier_US.fbx", "SM_Weapon_M4.fbx", is_us=True, seed=101),
    ))
    opfor_fbx = "SKM_Soldier_OPFOR_V0.fbx" if os.path.isfile(os.path.join(INF_EXPORT_DIR, "SKM_Soldier_OPFOR_V0.fbx")) else "SKM_Soldier_OPFOR.fbx"
    rendered.append((
        "Inf_OPFOR",
        render_infantry_portrait("Inf_OPFOR", opfor_fbx, "SM_Weapon_AK.fbx", is_us=False, seed=102),
    ))

    # 2. All 10 Vehicles from vehicles_manifest.json
    with open(VEH_MANIFEST_PATH, "r", encoding="utf-8") as f:
        veh_manifest = json.load(f)
    veh_order = [
        "M1A2_Abrams", "M2A3_Bradley", "LAV25", "M1151_Humvee",
        "T72A", "T55A", "BMP1", "BTR80", "Hilux_DShK", "Hilux_ZU23",
    ]
    by_name = {v["name"]: v for v in veh_manifest.get("vehicles", [])}
    for i, vname in enumerate(veh_order):
        if vname not in by_name:
            raise RuntimeError(f"Vehicle '{vname}' missing from {VEH_MANIFEST_PATH}")
        rendered.append((vname, render_vehicle_portrait(by_name[vname], seed=200 + i)))

    # 3. Structures (2)
    rendered.append((
        "Bld_FOB",
        render_building_portrait("Bld_FOB", "SM_Hangar_Quonset.fbx", az_deg=-38.0, el_deg=22.0, seed=301),
    ))
    rendered.append((
        "Bld_Compound",
        render_building_portrait("Bld_Compound", "SM_House2F_Intact.fbx", az_deg=-42.0, el_deg=24.0, seed=302),
    ))

    build_contact_sheet(rendered, CONTACT_SHEET_PATH)
    print(f"[PORTRAIT] DONE: generated {len(rendered)} portraits into {OUT_DIR}")


if __name__ == "__main__":
    main()
