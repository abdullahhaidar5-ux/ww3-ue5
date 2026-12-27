"""Generate crisp 2048x2048 PBR texture sets (Diffuse, Normal, ARM=AO/Roughness/Metallic)
for US/Coalition (OCP/Multicam) and OPFOR/Irregular (Khaki/Olive + Keffiyeh) soldiers
plus M4A1 carbine and AK-74 rifle. Uses numpy + PIL (or Blender bpy.data.images fallback).
Runs via: blender --background --python generate_soldier_textures.py
"""
import math
import os
import sys

import numpy as np

OUT_DIR = r"C:\WW3_Build\Tools\coh_infantry\textures"
os.makedirs(OUT_DIR, exist_ok=True)


def save_png(arr_u8, path, is_srgb=True):
    """Save HxWx3 or HxWx4 uint8 numpy array to PNG using bpy (always available in Blender)."""
    try:
        from PIL import Image
        mode = "RGBA" if arr_u8.shape[2] == 4 else "RGB"
        Image.fromarray(arr_u8, mode=mode).save(path, compress_level=6)
        return
    except ImportError:
        pass
    import bpy
    h, w, c = arr_u8.shape
    if c == 3:
        rgba = np.ones((h, w, 4), dtype=np.float32)
        rgba[:, :, :3] = arr_u8.astype(np.float32) / 255.0
    else:
        rgba = arr_u8.astype(np.float32) / 255.0
    # Blender image buffer is bottom-up
    rgba = np.flipud(rgba)
    img = bpy.data.images.new(os.path.basename(path), width=w, height=h, alpha=(c == 4), float_buffer=False)
    img.colorspace_settings.name = "sRGB" if is_srgb else "Non-Color"
    img.pixels.foreach_set(rgba.ravel())
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()
    bpy.data.images.remove(img)


def tileable_fbm(res, octaves, base_freq, seed):
    """Fast vectorized tileable value noise FBM in [0, 1]."""
    rng = np.random.default_rng(seed)
    acc = np.zeros((res, res), dtype=np.float32)
    amp = 0.5
    norm = 0.0
    yy = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)
    xx = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)
    for o in range(octaves):
        freq = max(2, int(base_freq * (2 ** o)))
        grid = rng.random((freq, freq), dtype=np.float32)
        gy = yy * freq
        gx = xx * freq
        y0 = np.floor(gy).astype(np.int32) % freq
        x0 = np.floor(gx).astype(np.int32) % freq
        y1 = (y0 + 1) % freq
        x1 = (x0 + 1) % freq
        fy = (gy - np.floor(gy))
        fx = (gx - np.floor(gx))
        fy = fy * fy * (3.0 - 2.0 * fy)
        fx = fx * fx * (3.0 - 2.0 * fx)
        # Bilinear
        v00 = grid[np.ix_(y0, x0)]
        v01 = grid[np.ix_(y0, x1)]
        v10 = grid[np.ix_(y1, x0)]
        v11 = grid[np.ix_(y1, x1)]
        top = v00 * (1.0 - fx[None, :]) + v01 * fx[None, :]
        bot = v10 * (1.0 - fx[None, :]) + v11 * fx[None, :]
        val = top * (1.0 - fy[:, None]) + bot * fy[:, None]
        acc += val * amp
        norm += amp
        amp *= 0.52
    acc /= max(norm, 1e-6)
    return acc


def height_to_normal(height, strength=3.0):
    """OpenGL/UE tangent-space normal map (flip Y -> UE uses -Y / DirectX or OpenGL depending on import; we use DirectX convention G down -> set flip_green or compute directly)."""
    dx = np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)
    dy = np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)
    nx = -dx * strength
    ny = dy * strength  # DirectX-style tangent normal for UE5 default import
    nz = np.ones_like(height)
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    n = np.stack([nx * inv_len, ny * inv_len, nz * inv_len], axis=-1)
    return np.clip((n * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)


def pack_arm(ao, rough, metal):
    rgb = np.stack([
        np.clip(ao, 0.0, 1.0),
        np.clip(rough, 0.0, 1.0),
        np.clip(metal, 0.0, 1.0),
    ], axis=-1)
    return np.clip(rgb * 255.0, 0, 255).astype(np.uint8)


def make_twill_weave(res, scale=256):
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]
    # Ripstop grid + diagonal twill micro-texture
    twill = 0.5 + 0.5 * np.sin((x + y) * (2.0 * math.pi * scale / res))
    cross = 0.5 + 0.5 * np.sin((x - y) * (2.0 * math.pi * scale / res))
    weave = 0.65 * twill + 0.35 * cross
    # Ripstop reinforcement squares every ~16px
    rx = ((x % (res / 64.0)) < 2.2).astype(np.float32)
    ry = ((y % (res / 64.0)) < 2.2).astype(np.float32)
    ripstop = np.clip(rx + ry, 0.0, 1.0)
    return 0.72 * weave + 0.28 * ripstop


def write_set(prefix, diff_rgb, height, ao, rough, metal, norm_strength=3.5):
    save_png(np.clip(diff_rgb * 255.0, 0, 255).astype(np.uint8), os.path.join(OUT_DIR, f"{prefix}_D.png"), is_srgb=True)
    save_png(height_to_normal(height, norm_strength), os.path.join(OUT_DIR, f"{prefix}_N.png"), is_srgb=False)
    save_png(pack_arm(ao, rough, metal), os.path.join(OUT_DIR, f"{prefix}_ARM.png"), is_srgb=False)
    print(f"[TEX] Wrote {prefix} ({diff_rgb.shape[1]}x{diff_rgb.shape[0]})")


def gen_us_ocp(res=2048):
    # Desaturated desert-leaning OCP/Multicam per Style Rule 1 (no cartoon bright greens)
    n1 = tileable_fbm(res, 5, 5, 101)
    n2 = tileable_fbm(res, 5, 9, 202)
    n3 = tileable_fbm(res, 4, 14, 303)
    n4 = tileable_fbm(res, 4, 22, 404)
    dirt = tileable_fbm(res, 5, 6, 505)
    folds = tileable_fbm(res, 4, 8, 606)
    weave = make_twill_weave(res, scale=384)

    # Stretch slightly horizontally like real Multicam blotches
    base = np.zeros((res, res, 3), dtype=np.float32)
    c_sand = np.array([0.56, 0.49, 0.36], dtype=np.float32)
    c_khaki = np.array([0.46, 0.41, 0.30], dtype=np.float32)
    c_sage = np.array([0.36, 0.37, 0.26], dtype=np.float32)
    c_brown = np.array([0.30, 0.23, 0.16], dtype=np.float32)
    c_dark = np.array([0.17, 0.15, 0.11], dtype=np.float32)
    c_cream = np.array([0.65, 0.59, 0.46], dtype=np.float32)

    base[:] = c_sand
    base = np.where((n1 > 0.44)[..., None], c_khaki, base)
    base = np.where((n2 > 0.53)[..., None], c_sage, base)
    # Soft gradient blend between layers
    m_brown = np.clip((n3 - 0.56) * 8.0, 0.0, 1.0)[..., None]
    base = base * (1.0 - m_brown) + c_brown * m_brown
    m_dark = np.clip((n4 - 0.67) * 14.0, 0.0, 1.0)[..., None]
    base = base * (1.0 - m_dark) + c_dark * m_dark
    m_cream = np.clip((0.31 - n2) * 12.0, 0.0, 1.0)[..., None]
    base = base * (1.0 - m_cream) + c_cream * m_cream

    # Desert dust weathering + fabric fold darkening + micro weave shading
    dust_mask = np.clip((dirt - 0.45) * 0.7, 0.0, 0.32)[..., None]
    base = base * (1.0 - dust_mask) + np.array([0.60, 0.52, 0.38], dtype=np.float32) * dust_mask
    base *= (0.86 + 0.16 * weave[..., None])
    base *= (0.85 + 0.20 * folds[..., None])

    height = 0.55 * folds + 0.30 * weave + 0.15 * n4
    ao = np.clip(0.68 + 0.32 * folds - 0.08 * (1.0 - weave), 0.35, 1.0)
    rough = np.clip(0.84 + 0.10 * dust_mask[..., 0] + 0.06 * (1.0 - weave), 0.72, 0.98)
    metal = np.zeros_like(rough)
    write_set("T_Sol_US_OCP", base, height, ao, rough, metal, norm_strength=4.2)


def gen_us_gear(res=2048):
    # Coyote brown / tan Cordura 1000D with horizontal MOLLE PALS webbing stripes & stitching
    weave = make_twill_weave(res, scale=512)
    dirt = tileable_fbm(res, 5, 7, 707)
    wear = tileable_fbm(res, 4, 15, 808)
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]

    band_period = res / 16.0
    band_y = y % band_period
    molle_band = ((band_y > band_period * 0.18) & (band_y < band_period * 0.68)).astype(np.float32)
    # Bar-tack stitch columns every 1/16 width
    col_x = x % (res / 16.0)
    bartack = ((col_x < 6.0) & (molle_band > 0.5)).astype(np.float32)
    stitch_line = (((np.abs(band_y - band_period * 0.21) < 2.2) | (np.abs(band_y - band_period * 0.65) < 2.2))).astype(np.float32)

    c_cordura = np.array([0.46, 0.39, 0.28], dtype=np.float32)
    c_web = np.array([0.51, 0.43, 0.31], dtype=np.float32)
    c_stitch = np.array([0.28, 0.23, 0.17], dtype=np.float32)
    base = c_cordura * (1.0 - molle_band[..., None]) + c_web * molle_band[..., None]
    base = base * (1.0 - 0.55 * bartack[..., None]) + c_stitch * (0.55 * bartack[..., None])
    base = base * (1.0 - 0.35 * stitch_line[..., None]) + c_stitch * (0.35 * stitch_line[..., None])

    dust = np.clip((dirt - 0.42) * 0.75, 0.0, 0.30)[..., None]
    base = base * (1.0 - dust) + np.array([0.56, 0.49, 0.36], dtype=np.float32) * dust
    base *= (0.85 + 0.18 * weave[..., None]) * (0.90 + 0.14 * wear[..., None])

    height = 0.45 * molle_band + 0.25 * weave + 0.20 * stitch_line + 0.10 * bartack
    ao = np.clip(0.72 + 0.20 * molle_band + 0.08 * weave - 0.22 * bartack, 0.35, 1.0)
    rough = np.clip(0.76 + 0.14 * wear + 0.06 * dust[..., 0], 0.62, 0.96)
    metal = np.zeros_like(rough)
    write_set("T_Sol_US_Gear", base, height, ao, rough, metal, norm_strength=5.2)


def gen_opfor_uniform(res=2048):
    # Dusty faded olive-drab / khaki cotton combat shirt & trousers (matches ref8 Irregulars!)
    weave = make_twill_weave(res, scale=320)
    n1 = tileable_fbm(res, 5, 5, 909)
    n2 = tileable_fbm(res, 5, 11, 1010)
    folds = tileable_fbm(res, 4, 7, 1111)

    c_olive = np.array([0.28, 0.27, 0.20], dtype=np.float32)
    c_khaki = np.array([0.42, 0.36, 0.26], dtype=np.float32)
    c_fade = np.array([0.34, 0.30, 0.22], dtype=np.float32)
    m = np.clip((n1 - 0.35) * 2.2, 0.0, 1.0)[..., None]
    base = c_olive * (1.0 - m) + c_fade * m
    dust = np.clip((n2 - 0.48) * 1.1, 0.0, 0.38)[..., None]
    base = base * (1.0 - dust) + c_khaki * dust
    base *= (0.83 + 0.20 * weave[..., None]) * (0.82 + 0.24 * folds[..., None])

    height = 0.58 * folds + 0.30 * weave + 0.12 * n2
    ao = np.clip(0.66 + 0.34 * folds - 0.06 * (1.0 - weave), 0.32, 1.0)
    rough = np.clip(0.88 + 0.08 * dust[..., 0] + 0.04 * (1.0 - weave), 0.78, 0.99)
    metal = np.zeros_like(rough)
    write_set("T_Sol_OPFOR_Uniform", base, height, ao, rough, metal, norm_strength=4.5)


def gen_opfor_gear(res=2048):
    # Worn dark olive-charcoal canvas chest rig & leather straps
    weave = make_twill_weave(res, scale=420)
    wear = tileable_fbm(res, 5, 8, 1212)
    dirt = tileable_fbm(res, 4, 12, 1313)

    c_dark = np.array([0.19, 0.18, 0.14], dtype=np.float32)
    c_tan = np.array([0.35, 0.30, 0.22], dtype=np.float32)
    m = np.clip((wear - 0.46) * 2.0, 0.0, 0.55)[..., None]
    base = c_dark * (1.0 - m) + c_tan * m
    dust = np.clip((dirt - 0.52) * 0.9, 0.0, 0.28)[..., None]
    base = base * (1.0 - dust) + np.array([0.48, 0.42, 0.32], dtype=np.float32) * dust
    base *= (0.84 + 0.20 * weave[..., None])

    height = 0.45 * weave + 0.35 * wear + 0.20 * dirt
    ao = np.clip(0.65 + 0.30 * wear, 0.35, 1.0)
    rough = np.clip(0.82 + 0.14 * dust[..., 0], 0.68, 0.98)
    metal = np.zeros_like(rough)
    write_set("T_Sol_OPFOR_Gear", base, height, ao, rough, metal, norm_strength=4.8)


def gen_keffiyeh(res=2048):
    # Iconic dusty red-and-off-white Middle Eastern keffiyeh / shemagh pattern (seen clearly in ref8!)
    weave = make_twill_weave(res, scale=480)
    folds = tileable_fbm(res, 4, 6, 1414)
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]

    freq = res / 24.0
    gx = np.abs(np.sin(x * math.pi / freq))
    gy = np.abs(np.sin(y * math.pi / freq))
    # Classic interlocking diamond/houndstooth net
    d1 = np.abs(np.sin((x + y) * math.pi / (freq * 1.0)))
    d2 = np.abs(np.sin((x - y) * math.pi / (freq * 1.0)))
    red_net = ((d1 > 0.72) | (d2 > 0.72)).astype(np.float32)
    check = ((gx > 0.68) & (gy > 0.68)).astype(np.float32)
    pattern = np.clip(red_net * 0.75 + check * 0.65, 0.0, 1.0)

    # Border bands
    border_y = ((y > res * 0.10) & (y < res * 0.14)) | ((y > res * 0.86) & (y < res * 0.90))
    pattern = np.where(border_y, 0.92, pattern)

    c_cream = np.array([0.74, 0.69, 0.60], dtype=np.float32)  # dusty off-white
    c_red = np.array([0.48, 0.14, 0.12], dtype=np.float32)    # muted weathered crimson
    base = c_cream * (1.0 - pattern[..., None]) + c_red * pattern[..., None]
    dust = np.clip((folds - 0.50) * 0.55, 0.0, 0.25)[..., None]
    base = base * (1.0 - dust) + np.array([0.58, 0.50, 0.39], dtype=np.float32) * dust
    base *= (0.86 + 0.18 * weave[..., None]) * (0.85 + 0.18 * folds[..., None])

    height = 0.50 * weave + 0.35 * folds + 0.15 * pattern
    ao = np.clip(0.72 + 0.28 * folds, 0.40, 1.0)
    rough = np.clip(0.90 + 0.06 * weave, 0.82, 0.99)
    metal = np.zeros_like(rough)
    write_set("T_Sol_Keffiyeh_Red", base, height, ao, rough, metal, norm_strength=3.8)


def gen_boots_gloves(res=2048):
    # Weathered desert suede boots & charcoal-tan tactical gloves
    grain = tileable_fbm(res, 6, 18, 1515)
    dirt = tileable_fbm(res, 5, 6, 1616)
    scuff = tileable_fbm(res, 4, 24, 1717)

    c_suede = np.array([0.36, 0.28, 0.19], dtype=np.float32)
    c_dark = np.array([0.16, 0.13, 0.10], dtype=np.float32)
    m = np.clip((scuff - 0.55) * 2.5, 0.0, 0.65)[..., None]
    base = c_suede * (1.0 - m) + c_dark * m
    dust = np.clip((dirt - 0.38) * 0.85, 0.0, 0.35)[..., None]
    base = base * (1.0 - dust) + np.array([0.52, 0.45, 0.34], dtype=np.float32) * dust
    base *= (0.88 + 0.16 * grain[..., None])

    height = 0.55 * grain + 0.25 * scuff + 0.20 * dirt
    ao = np.clip(0.68 + 0.32 * dirt, 0.35, 1.0)
    rough = np.clip(0.78 + 0.16 * dust[..., 0] - 0.10 * (1.0 - grain), 0.58, 0.98)
    metal = np.zeros_like(rough)
    write_set("T_Sol_BootsGloves", base, height, ao, rough, metal, norm_strength=4.5)


def gen_skin(res=2048):
    # Sun-tanned realistic human skin with subtle pores, warmth variation, and stubble noise
    macro = tileable_fbm(res, 4, 4, 1818)
    pores = tileable_fbm(res, 5, 48, 1919)
    redness = tileable_fbm(res, 4, 7, 2020)

    c_base = np.array([0.62, 0.44, 0.33], dtype=np.float32)
    c_tan = np.array([0.50, 0.34, 0.24], dtype=np.float32)
    c_warm = np.array([0.66, 0.42, 0.33], dtype=np.float32)
    base = c_base * (1.0 - macro[..., None] * 0.45) + c_tan * (macro[..., None] * 0.45)
    r_mask = np.clip((redness - 0.52) * 1.4, 0.0, 0.30)[..., None]
    base = base * (1.0 - r_mask) + c_warm * r_mask
    base *= (0.95 + 0.07 * pores[..., None])

    height = 0.65 * pores + 0.35 * macro
    ao = np.clip(0.84 + 0.16 * pores, 0.65, 1.0)
    rough = np.clip(0.56 + 0.14 * macro + 0.06 * pores, 0.42, 0.78)
    metal = np.zeros_like(rough)
    write_set("T_Sol_Skin", base, height, ao, rough, metal, norm_strength=1.8)


def gen_weapon_m4(res=2048):
    # Anodized matte gunmetal / parkerized receiver with brushed directional streaks & subtle FDE dust
    brushed = tileable_fbm(res, 4, 10, 2121)
    edge = tileable_fbm(res, 5, 22, 2222)
    dust = tileable_fbm(res, 4, 6, 2323)
    # Horizontal brushed streaks
    streak = tileable_fbm(res, 4, 6, 2424)
    streak = np.repeat(streak[:, ::8], 8, axis=1)

    c_gun = np.array([0.11, 0.115, 0.12], dtype=np.float32)
    c_wear = np.array([0.28, 0.28, 0.27], dtype=np.float32)
    c_dust = np.array([0.36, 0.31, 0.24], dtype=np.float32)
    m_wear = np.clip((edge - 0.66) * 4.0, 0.0, 0.65)[..., None]
    base = c_gun * (1.0 - m_wear) + c_wear * m_wear
    m_dust = np.clip((dust - 0.56) * 0.85, 0.0, 0.22)[..., None]
    base = base * (1.0 - m_dust) + c_dust * m_dust
    base *= (0.88 + 0.18 * streak[..., None])

    height = 0.50 * streak + 0.30 * brushed + 0.20 * edge
    ao = np.clip(0.75 + 0.25 * brushed, 0.45, 1.0)
    rough = np.clip(0.38 + 0.22 * m_dust[..., 0] + 0.10 * (1.0 - m_wear[..., 0]), 0.24, 0.72)
    metal = np.clip(0.84 - 0.50 * m_dust[..., 0], 0.25, 0.96)
    write_set("T_Wep_M4_Metal", base, height, ao, rough, metal, norm_strength=2.2)


def gen_weapon_ak_wood(res=2048):
    # Warm varnished Russian/Eastern laminate wood grain for AK handguard/stock
    y = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)[:, None]
    n = tileable_fbm(res, 5, 6, 2525)
    fine = tileable_fbm(res, 4, 24, 2626)
    rings = 0.5 + 0.5 * np.sin((y * 28.0 + n * 4.2) * 2.0 * math.pi)
    c_light = np.array([0.42, 0.20, 0.09], dtype=np.float32)
    c_dark = np.array([0.20, 0.09, 0.04], dtype=np.float32)
    base = c_dark * (1.0 - rings[..., None]) + c_light * rings[..., None]
    base *= (0.86 + 0.22 * fine[..., None])

    height = 0.55 * rings + 0.45 * fine
    ao = np.clip(0.78 + 0.22 * rings, 0.50, 1.0)
    rough = np.clip(0.46 + 0.18 * (1.0 - rings) + 0.08 * fine, 0.34, 0.78)
    metal = np.zeros_like(rough)
    write_set("T_Wep_AK_Wood", base, height, ao, rough, metal, norm_strength=2.8)


if __name__ == "__main__":
    gen_us_ocp(2048)
    gen_us_gear(2048)
    gen_opfor_uniform(2048)
    gen_opfor_gear(2048)
    gen_keffiyeh(2048)
    gen_boots_gloves(2048)
    gen_skin(2048)
    gen_weapon_m4(2048)
    gen_weapon_ak_wood(2048)
    print("[TEX] ALL 9 2K PBR TEXTURE SETS GENERATED!")
