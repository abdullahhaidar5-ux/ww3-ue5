"""Generate v2 anti-aliased 2048x2048 PBR texture sets for US & 4 OPFOR soldier variants.
Fixes hard-pixel MOLLE stair-stepping (voxel look) and flat orange skin tone.
"""
import math
import os
import numpy as np

OUT_DIR = r"C:\WW3_Build\Tools\coh_infantry\textures"
os.makedirs(OUT_DIR, exist_ok=True)


def save_png(arr_u8, path, is_srgb=True):
    import bpy
    h, w, c = arr_u8.shape
    rgba = np.ones((h, w, 4), dtype=np.float32)
    rgba[:, :, :3] = arr_u8.astype(np.float32) / 255.0
    rgba = np.flipud(rgba)
    img = bpy.data.images.new(os.path.basename(path), width=w, height=h, alpha=False, float_buffer=False)
    img.colorspace_settings.name = "sRGB" if is_srgb else "Non-Color"
    img.pixels.foreach_set(rgba.ravel())
    img.filepath_raw = path
    img.file_format = "PNG"
    img.save()
    bpy.data.images.remove(img)


def smoothstep(edge0, edge1, x):
    t = np.clip((x - edge0) / max(edge1 - edge0, 1e-6), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def tileable_fbm(res, octaves, base_freq, seed):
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
        fy = gy - np.floor(gy)
        fx = gx - np.floor(gx)
        fy = fy * fy * (3.0 - 2.0 * fy)
        fx = fx * fx * (3.0 - 2.0 * fx)
        v00 = grid[np.ix_(y0, x0)]
        v01 = grid[np.ix_(y0, x1)]
        v10 = grid[np.ix_(y1, x0)]
        v11 = grid[np.ix_(y1, x1)]
        top = v00 * (1.0 - fx[None, :]) + v01 * fx[None, :]
        bot = v10 * (1.0 - fx[None, :]) + v11 * fx[None, :]
        acc += (top * (1.0 - fy[:, None]) + bot * fy[:, None]) * amp
        norm += amp
        amp *= 0.52
    return acc / max(norm, 1e-6)


def height_to_normal(height, strength=2.6):
    # DirectX tangent normal (-Y green) for UE 5.8
    dx = np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)
    dy = np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)
    nx = -dx * strength
    ny = dy * strength
    nz = np.ones_like(height)
    inv_l = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz + 1e-8)
    n = np.stack([nx * inv_l, ny * inv_l, nz * inv_l], axis=-1)
    return np.clip((n * 0.5 + 0.5) * 255.0, 0, 255).astype(np.uint8)


def soft_weave(res, freq=220):
    """Smooth anti-aliased ripstop twill (no hard binary grid lines that alias into voxels!)."""
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]
    w1 = 0.5 + 0.5 * np.sin((x + y) * (2.0 * math.pi * freq / res))
    w2 = 0.5 + 0.5 * np.sin((x - y) * (2.0 * math.pi * (freq * 0.85) / res))
    # Subtle soft ripstop grid every 48px
    gx = 0.5 + 0.5 * np.cos(x * (2.0 * math.pi * 32.0 / res))
    gy = 0.5 + 0.5 * np.cos(y * (2.0 * math.pi * 32.0 / res))
    rip = np.maximum(smoothstep(0.92, 0.995, gx), smoothstep(0.92, 0.995, gy))
    return 0.55 * w1 + 0.30 * w2 + 0.15 * rip


def write_set(prefix, diff_rgb, height, ao, rough, metal, norm_strength=2.6):
    save_png(np.clip(diff_rgb * 255.0, 0, 255).astype(np.uint8), os.path.join(OUT_DIR, f"{prefix}_D.png"), True)
    save_png(height_to_normal(height, norm_strength), os.path.join(OUT_DIR, f"{prefix}_N.png"), False)
    arm = np.stack([np.clip(ao, 0, 1), np.clip(rough, 0, 1), np.clip(metal, 0, 1)], axis=-1)
    save_png(np.clip(arm * 255.0, 0, 255).astype(np.uint8), os.path.join(OUT_DIR, f"{prefix}_ARM.png"), False)
    print(f"[TEX2] Wrote {prefix}")


def gen_us_ocp(res=2048):
    # Balanced modern OCP/Multicam: rich sage/olive, khaki/sand, warm brown, dark accents & small cream flecks
    n1 = tileable_fbm(res, 5, 6, 1101)
    n2 = tileable_fbm(res, 5, 10, 1202)
    n3 = tileable_fbm(res, 4, 15, 1303)
    n4 = tileable_fbm(res, 4, 24, 1404)
    dirt = tileable_fbm(res, 5, 6, 1505)
    folds = tileable_fbm(res, 4, 7, 1606)
    weave = soft_weave(res, 240)

    c_sand = np.array([0.46, 0.41, 0.30], dtype=np.float32)
    c_khaki = np.array([0.36, 0.33, 0.23], dtype=np.float32)
    c_sage = np.array([0.27, 0.29, 0.20], dtype=np.float32)
    c_brown = np.array([0.23, 0.18, 0.12], dtype=np.float32)
    c_dark = np.array([0.13, 0.11, 0.08], dtype=np.float32)
    c_cream = np.array([0.56, 0.50, 0.39], dtype=np.float32)

    base = c_sand * (1.0 - smoothstep(0.40, 0.48, n1)[..., None]) + c_khaki * smoothstep(0.40, 0.48, n1)[..., None]
    m_sage = smoothstep(0.46, 0.54, n2)[..., None]
    base = base * (1.0 - m_sage) + c_sage * m_sage
    m_brown = smoothstep(0.48, 0.56, n3)[..., None]
    base = base * (1.0 - m_brown) + c_brown * m_brown
    m_dark = smoothstep(0.60, 0.67, n4)[..., None]
    base = base * (1.0 - m_dark) + c_dark * m_dark
    m_cream = smoothstep(0.28, 0.21, n2)[..., None]
    base = base * (1.0 - m_cream) + c_cream * m_cream

    dust = np.clip((dirt - 0.50) * 0.50, 0.0, 0.20)[..., None]
    base = base * (1.0 - dust) + np.array([0.50, 0.44, 0.33], dtype=np.float32) * dust
    base *= (0.90 + 0.12 * weave[..., None]) * (0.85 + 0.22 * folds[..., None])

    height = 0.55 * folds + 0.28 * weave + 0.17 * n4
    ao = np.clip(0.70 + 0.30 * folds, 0.38, 1.0)
    rough = np.clip(0.86 + 0.09 * dust[..., 0], 0.76, 0.98)
    write_set("T_Sol_US_OCP", base, height, ao, rough, np.zeros_like(rough), norm_strength=2.8)


def gen_aa_cordura_gear(prefix, base_col, web_col, stitch_col, seed, res=2048):
    """Anti-aliased Cordura 1000D with soft smoothstep MOLLE bands — ZERO voxel stair-stepping!"""
    weave = soft_weave(res, 220)
    dirt = tileable_fbm(res, 5, 6, seed)
    wear = tileable_fbm(res, 4, 11, seed + 17)
    folds = tileable_fbm(res, 4, 5, seed + 33)

    y = np.linspace(0.0, 8.0, res, endpoint=False, dtype=np.float32)[:, None]
    x = np.linspace(0.0, 6.0, res, endpoint=False, dtype=np.float32)[None, :]
    fy = y % 1.0
    fx = x % 1.0

    # Wide, soft-edged PALS webbing strips (clean at ALL mip levels!)
    molle = smoothstep(0.14, 0.24, fy) * (1.0 - smoothstep(0.64, 0.74, fy))
    # Subtle soft bartack shadows every 1/6 width
    bartack = molle * (smoothstep(0.04, 0.08, fx) * (1.0 - smoothstep(0.10, 0.14, fx)))
    # Gentle edge piping bevel
    bevel_h = molle * (0.5 + 0.5 * np.sin(np.clip((fy - 0.18) / 0.52, 0, 1) * math.pi))

    base = base_col * (1.0 - molle[..., None]) + web_col * molle[..., None]
    base = base * (1.0 - 0.42 * bartack[..., None]) + stitch_col * (0.42 * bartack[..., None])
    dust = np.clip((dirt - 0.45) * 0.65, 0.0, 0.25)[..., None]
    base = base * (1.0 - dust) + np.array([0.52, 0.45, 0.35], dtype=np.float32) * dust
    base *= (0.90 + 0.12 * weave[..., None]) * (0.86 + 0.20 * folds[..., None]) * (0.92 + 0.10 * wear[..., None])

    height = 0.42 * bevel_h + 0.30 * folds + 0.20 * weave - 0.12 * bartack
    ao = np.clip(0.72 + 0.22 * folds + 0.08 * molle - 0.20 * bartack, 0.36, 1.0)
    rough = np.clip(0.80 + 0.12 * wear + 0.06 * dust[..., 0], 0.68, 0.98)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=2.4)


def gen_cloth_uniform(prefix, col_a, col_b, seed, res=2048):
    weave = soft_weave(res, 210)
    n1 = tileable_fbm(res, 5, 5, seed)
    n2 = tileable_fbm(res, 4, 9, seed + 29)
    folds = tileable_fbm(res, 4, 6, seed + 51)
    m = smoothstep(0.32, 0.72, n1)[..., None]
    base = col_a * (1.0 - m) + col_b * m
    dust = np.clip((n2 - 0.50) * 0.65, 0.0, 0.26)[..., None]
    base = base * (1.0 - dust) + np.array([0.50, 0.44, 0.34], dtype=np.float32) * dust
    base *= (0.89 + 0.13 * weave[..., None]) * (0.82 + 0.26 * folds[..., None])
    height = 0.62 * folds + 0.26 * weave + 0.12 * n2
    ao = np.clip(0.66 + 0.34 * folds, 0.32, 1.0)
    rough = np.clip(0.89 + 0.07 * dust[..., 0], 0.80, 0.99)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=2.8)


def gen_keffiyeh(prefix, col_bg, col_pat, seed, res=2048):
    weave = soft_weave(res, 260)
    folds = tileable_fbm(res, 4, 6, seed)
    y = np.linspace(0.0, 14.0, res, endpoint=False, dtype=np.float32)[:, None]
    x = np.linspace(0.0, 14.0, res, endpoint=False, dtype=np.float32)[None, :]
    d1 = np.abs(np.sin((x + y) * math.pi))
    d2 = np.abs(np.sin((x - y) * math.pi))
    net = np.maximum(smoothstep(0.66, 0.80, d1), smoothstep(0.66, 0.80, d2))
    # Anti-aliased woven diamond intersections
    gx = np.abs(np.sin(x * math.pi))
    gy = np.abs(np.sin(y * math.pi))
    check = smoothstep(0.64, 0.78, gx) * smoothstep(0.64, 0.78, gy)
    pat = np.clip(net * 0.68 + check * 0.52, 0.0, 1.0)
    # Soft border stripe
    border = (smoothstep(0.08, 0.095, y / 14.0) * (1.0 - smoothstep(0.115, 0.13, y / 14.0)))
    border += (smoothstep(0.87, 0.885, y / 14.0) * (1.0 - smoothstep(0.905, 0.92, y / 14.0)))
    pat = np.clip(np.maximum(pat, border * 0.92), 0.0, 1.0)

    base = col_bg * (1.0 - pat[..., None]) + col_pat * pat[..., None]
    dust = np.clip((folds - 0.50) * 0.45, 0.0, 0.22)[..., None]
    base = base * (1.0 - dust) + np.array([0.55, 0.48, 0.39], dtype=np.float32) * dust
    base *= (0.90 + 0.12 * weave[..., None]) * (0.84 + 0.22 * folds[..., None])

    height = 0.52 * folds + 0.34 * weave + 0.14 * pat
    ao = np.clip(0.68 + 0.32 * folds, 0.36, 1.0)
    rough = np.clip(0.91 + 0.05 * weave, 0.84, 0.99)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=2.6)


def gen_natural_skin(res=2048):
    """Desaturated olive-tan human desert skin (NO flat peach/orange!) with pore normal & AO."""
    macro = tileable_fbm(res, 4, 4, 2818)
    pores = tileable_fbm(res, 5, 42, 2919)
    sub = tileable_fbm(res, 4, 8, 3020)
    c_mid = np.array([0.48, 0.38, 0.31], dtype=np.float32)   # Natural olive-tan
    c_dark = np.array([0.36, 0.28, 0.22], dtype=np.float32)  # Sun-weathered shadow tone
    c_warm = np.array([0.50, 0.37, 0.30], dtype=np.float32)  # Subtle cheek warmth
    m = smoothstep(0.30, 0.72, macro)[..., None]
    base = c_mid * (1.0 - 0.48 * m) + c_dark * (0.48 * m)
    w = np.clip((sub - 0.52) * 0.9, 0.0, 0.22)[..., None]
    base = base * (1.0 - w) + c_warm * w
    base *= (0.94 + 0.09 * pores[..., None])
    height = 0.65 * pores + 0.35 * macro
    ao = np.clip(0.76 + 0.24 * pores - 0.12 * macro, 0.52, 1.0)
    rough = np.clip(0.62 + 0.14 * macro, 0.48, 0.82)
    write_set("T_Sol_Skin", base, height, ao, rough, np.zeros_like(rough), norm_strength=1.5)


def gen_balaclava(res=2048):
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]
    rib = np.broadcast_to(0.5 + 0.5 * np.sin(x * (2.0 * math.pi * 64.0 / res)), (res, res))
    knit = np.broadcast_to(0.5 + 0.5 * np.sin(y * (2.0 * math.pi * 128.0 / res)), (res, res))
    folds = tileable_fbm(res, 4, 6, 3333)
    base = np.array([0.11, 0.11, 0.105], dtype=np.float32) * (0.85 + 0.18 * rib[..., None]) * (0.90 + 0.12 * knit[..., None]) * (0.84 + 0.24 * folds[..., None])
    height = 0.45 * rib + 0.30 * folds + 0.25 * knit
    ao = np.clip(0.65 + 0.35 * folds, 0.35, 1.0)
    rough = np.clip(0.92 + 0.05 * rib, 0.85, 0.99)
    write_set("T_Sol_Balaclava", base, height, ao, rough, np.zeros_like(rough), norm_strength=2.8)


if __name__ == "__main__":
    gen_us_ocp(2048)
    gen_aa_cordura_gear(
        "T_Sol_US_Gear",
        np.array([0.44, 0.38, 0.28], np.float32),
        np.array([0.49, 0.42, 0.31], np.float32),
        np.array([0.27, 0.22, 0.16], np.float32),
        seed=2101,
    )
    gen_aa_cordura_gear(
        "T_Sol_OPFOR_Gear",
        np.array([0.20, 0.19, 0.15], np.float32),
        np.array([0.25, 0.23, 0.18], np.float32),
        np.array([0.12, 0.11, 0.09], np.float32),
        seed=2202,
    )
    gen_cloth_uniform("T_Sol_OPFOR_Uniform", np.array([0.29, 0.28, 0.20], np.float32), np.array([0.36, 0.33, 0.24], np.float32), 2303)
    gen_cloth_uniform("T_Sol_OPFOR_Khaki",   np.array([0.46, 0.40, 0.29], np.float32), np.array([0.38, 0.33, 0.24], np.float32), 2404)
    gen_cloth_uniform("T_Sol_OPFOR_Charcoal",np.array([0.16, 0.17, 0.18], np.float32), np.array([0.23, 0.23, 0.22], np.float32), 2505)
    gen_keffiyeh("T_Sol_Keffiyeh_Red",   np.array([0.74, 0.70, 0.62], np.float32), np.array([0.42, 0.13, 0.11], np.float32), 2606)
    gen_keffiyeh("T_Sol_Keffiyeh_Black", np.array([0.72, 0.69, 0.62], np.float32), np.array([0.13, 0.13, 0.12], np.float32), 2707)
    gen_keffiyeh("T_Sol_Keffiyeh_Tan",   np.array([0.62, 0.55, 0.44], np.float32), np.array([0.32, 0.26, 0.18], np.float32), 2808)
    gen_natural_skin(2048)
    gen_balaclava(2048)
    print("[TEX2] ALL V2 TEXTURES COMPLETE!")
