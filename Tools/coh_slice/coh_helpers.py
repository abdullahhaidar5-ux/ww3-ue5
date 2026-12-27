"""Shared utilities for /Game/Maps/Slice/L_DesertStorm headless Unreal Python scripts."""
from __future__ import annotations

import json
import os
import struct
import zlib
import unreal

LAYOUT_PATH = r"C:\WW3_Build\Tools\coh_slice\generated\layout.json"
HM_PATH = r"C:\WW3_Build\Tools\coh_slice\generated\T_DesertStorm_Heightmap.png"
MASK_PATH = r"C:\WW3_Build\Tools\coh_slice\generated\T_DesertStorm_Mask.png"
STAGING_CC0 = r"C:\WW3_Build\_Staging\CC0"
DESERT_ROOT = "/Game/Environment/Desert"
LEVEL_PATH = "/Game/Maps/Slice/L_DesertStorm"


def load_layout() -> dict:
    with open(LAYOUT_PATH, "r", encoding="utf-8") as f:
        return json.load(f)


def _read_png_raw(path: str):
    """Pure-stdlib reader for non-interlaced filter-0 PNGs (8-bit RGB/RGBA or 16-bit Gray)."""
    with open(path, "rb") as f:
        sig = f.read(8)
        assert sig == b"\x89PNG\r\n\x1a\n", f"Not PNG: {path}"
        idat = bytearray()
        w = h = bd = ct = 0
        while True:
            hdr = f.read(8)
            if not hdr:
                break
            length, tag = struct.unpack(">I4s", hdr)
            data = f.read(length)
            f.read(4)
            if tag == b"IHDR":
                w, h, bd, ct, comp, flt, intl = struct.unpack(">IIBBBBB", data)
            elif tag == b"IDAT":
                idat.extend(data)
            elif tag == b"IEND":
                break
    raw = zlib.decompress(bytes(idat))
    return w, h, bd, ct, raw


class TerrainSampler:
    """Fast exact height & mask lookup from generated PNGs without numpy."""

    def __init__(self, layout: dict | None = None):
        self.layout = layout or load_layout()
        ls = self.layout["landscape"]
        self.half_ext_m = float(ls["half_extent_m"])
        self.z_scale = float(ls["z_scale"])

        w, h, bd, ct, raw = _read_png_raw(HM_PATH)
        assert bd == 16 and ct == 0 and w == h
        self.res = w
        self.hm_raw = raw
        self.hm_stride = w * 2 + 1

        mw, mh, mbd, mct, mraw = _read_png_raw(MASK_PATH)
        assert mbd == 8 and mct == 6 and mw == mh
        self.mres = mw
        self.mask_raw = mraw
        self.mask_stride = mw * 4 + 1

    def _hm_cell(self, ix: int, iy: int) -> float:
        off = iy * self.hm_stride + 1 + ix * 2
        u16 = (self.hm_raw[off] << 8) | self.hm_raw[off + 1]
        return (u16 - 32768.0) * (self.z_scale / 12800.0)

    def height_m(self, x_m: float, y_m: float) -> float:
        fx = max(0.0, min(self.res - 1.001, (x_m + self.half_ext_m) / (2.0 * self.half_ext_m) * (self.res - 1)))
        fy = max(0.0, min(self.res - 1.001, (y_m + self.half_ext_m) / (2.0 * self.half_ext_m) * (self.res - 1)))
        ix, iy = int(fx), int(fy)
        tx, ty = fx - ix, fy - iy
        v00 = self._hm_cell(ix, iy)
        v10 = self._hm_cell(ix + 1, iy)
        v01 = self._hm_cell(ix, iy + 1)
        v11 = self._hm_cell(ix + 1, iy + 1)
        v0 = v00 * (1.0 - tx) + v10 * tx
        v1 = v01 * (1.0 - tx) + v11 * tx
        return v0 * (1.0 - ty) + v1 * ty

    def height_cm(self, x_cm: float, y_cm: float) -> float:
        return self.height_m(x_cm * 0.01, y_cm * 0.01) * 100.0

    def slope_deg(self, x_m: float, y_m: float) -> float:
        dx = (self.height_m(x_m + 1.5, y_m) - self.height_m(x_m - 1.5, y_m)) / 3.0
        dy = (self.height_m(x_m, y_m + 1.5) - self.height_m(x_m, y_m - 1.5)) / 3.0
        import math
        return math.degrees(math.atan(math.hypot(dx, dy)))

    def mask_rgba(self, x_m: float, y_m: float) -> tuple[float, float, float, float]:
        ix = max(0, min(self.mres - 1, int(round((x_m + self.half_ext_m) / (2.0 * self.half_ext_m) * (self.mres - 1)))))
        iy = max(0, min(self.mres - 1, int(round((y_m + self.half_ext_m) / (2.0 * self.half_ext_m) * (self.mres - 1)))))
        off = iy * self.mask_stride + 1 + ix * 4
        return (
            self.mask_raw[off] / 255.0,
            self.mask_raw[off + 1] / 255.0,
            self.mask_raw[off + 2] / 255.0,
            self.mask_raw[off + 3] / 255.0,
        )


def ensure_dir(pkg_dir: str) -> None:
    if not unreal.EditorAssetLibrary.does_directory_exist(pkg_dir):
        unreal.EditorAssetLibrary.make_directory(pkg_dir)


def import_texture(src_file: str, dest_dir: str, dest_name: str, is_srgb: bool = True, is_normal: bool = False, flip_green: bool = False) -> unreal.Texture2D | None:
    ensure_dir(dest_dir)
    dest_path = f"{dest_dir}/{dest_name}"
    task = unreal.AssetImportTask()
    task.filename = src_file
    task.destination_path = dest_dir
    task.destination_name = dest_name
    task.automated = True
    task.replace_existing = True
    task.save = True
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = unreal.EditorAssetLibrary.load_asset(dest_path)
    if not tex:
        print(f"ERROR: Failed to import texture {src_file} -> {dest_path}")
        return None
    tex.set_editor_property("srgb", is_srgb and not is_normal)
    if is_normal:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        tex.set_editor_property("flip_green_channel", flip_green)
    elif not is_srgb:
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_MASKS)
    tex.modify()
    unreal.EditorAssetLibrary.save_loaded_asset(tex)
    return tex


def import_static_mesh(
    src_file: str,
    dest_dir: str,
    dest_name: str,
    nanite: bool = True,
    import_materials: bool = False,
    import_textures: bool = False,
    combine_meshes: bool = True,
    uniform_scale: float = 1.0,
    build_complex_collision: bool = False,
) -> unreal.StaticMesh | None:
    ensure_dir(dest_dir)
    ext = os.path.splitext(src_file)[1].lower()
    task = unreal.AssetImportTask()
    task.filename = src_file
    task.destination_path = dest_dir
    task.destination_name = dest_name
    task.automated = True
    task.replace_existing = True
    task.save = True

    if ext == ".fbx":
        opts = unreal.FbxImportUI()
        opts.import_mesh = True
        opts.import_as_skeletal = False
        opts.import_materials = import_materials
        opts.import_textures = import_textures
        opts.mesh_type_to_import = unreal.FBXImportType.FBXIT_STATIC_MESH
        sm_opts = opts.static_mesh_import_data
        sm_opts.combine_meshes = combine_meshes
        sm_opts.auto_generate_collision = False
        sm_opts.convert_scene = True
        sm_opts.convert_scene_unit = True
        sm_opts.force_front_x_axis = False
        sm_opts.import_uniform_scale = uniform_scale
        sm_opts.normal_import_method = unreal.FBXNormalImportMethod.FBXNIM_COMPUTE_NORMALS
        task.options = opts

    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

    # Handle Interchange / FBX importing into sub-asset name or dest_name
    dest_path = f"{dest_dir}/{dest_name}"
    asset = unreal.EditorAssetLibrary.load_asset(dest_path)
    if not asset and task.imported_object_paths:
        for p in task.imported_object_paths:
            cand = unreal.EditorAssetLibrary.load_asset(p)
            if isinstance(cand, unreal.StaticMesh):
                asset = cand
                break
    if not isinstance(asset, unreal.StaticMesh):
        print(f"ERROR: Could not resolve StaticMesh from {src_file} (paths={list(task.imported_object_paths)})")
        return None

    try:
        ns = asset.get_editor_property("nanite_settings")
        ns.enabled = nanite
        asset.set_editor_property("nanite_settings", ns)
    except Exception as e:
        print(f"WARN: nanite_settings on {dest_name}: {e}")

    if build_complex_collision:
        try:
            body = asset.get_editor_property("body_setup")
            if body:
                body.set_editor_property("collision_trace_flag", unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE)
        except Exception as e:
            print(f"WARN: collision flag on {dest_name}: {e}")

    unreal.EditorAssetLibrary.save_loaded_asset(asset)
    return asset


def create_or_reset_material(pkg_dir: str, name: str) -> unreal.Material:
    ensure_dir(pkg_dir)
    path = f"{pkg_dir}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    factory = unreal.MaterialFactoryNew()
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, pkg_dir, unreal.Material, factory)
    assert isinstance(mat, unreal.Material)
    return mat


def mat_expr(mat: unreal.Material, cls, x: int, y: int):
    return unreal.MaterialEditingLibrary.create_material_expression(mat, cls, x, y)


def mat_connect(src_expr, src_out: str, dst_expr, dst_in: str) -> None:
    ok = unreal.MaterialEditingLibrary.connect_material_expressions(src_expr, src_out, dst_expr, dst_in)
    if not ok:
        print(f"WARN: connect failed {src_expr.get_class().get_name()}.{src_out} -> {dst_expr.get_class().get_name()}.{dst_in}")


def mat_prop(src_expr, src_out: str, prop: unreal.MaterialProperty) -> None:
    ok = unreal.MaterialEditingLibrary.connect_material_property(src_expr, src_out, prop)
    if not ok:
        print(f"WARN: connect_property failed {src_expr.get_class().get_name()}.{src_out} -> {prop}")


def tex_sample(mat: unreal.Material, tex: unreal.Texture2D, x: int, y: int, sampler_type=None, uv_expr=None):
    e = mat_expr(mat, unreal.MaterialExpressionTextureSample, x, y)
    e.set_editor_property("texture", tex)
    if sampler_type is not None:
        e.set_editor_property("sampler_type", sampler_type)
    if uv_expr is not None:
        mat_connect(uv_expr, "", e, "UVs")
    return e


def const1(mat: unreal.Material, val: float, x: int, y: int):
    e = mat_expr(mat, unreal.MaterialExpressionConstant, x, y)
    e.set_editor_property("r", float(val))
    return e


def const3(mat: unreal.Material, r: float, g: float, b: float, x: int, y: int):
    e = mat_expr(mat, unreal.MaterialExpressionConstant3Vector, x, y)
    e.set_editor_property("constant", unreal.LinearColor(r, g, b, 1.0))
    return e


def scalar_param(mat: unreal.Material, name: str, val: float, x: int, y: int):
    e = mat_expr(mat, unreal.MaterialExpressionScalarParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", float(val))
    return e


def vec_param(mat: unreal.Material, name: str, r: float, g: float, b: float, x: int, y: int):
    e = mat_expr(mat, unreal.MaterialExpressionVectorParameter, x, y)
    e.set_editor_property("parameter_name", name)
    e.set_editor_property("default_value", unreal.LinearColor(r, g, b, 1.0))
    return e
