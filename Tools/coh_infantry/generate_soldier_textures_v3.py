"""Generate v3 anti-aliased 2048x2048 PBR texture sets for US & 4 OPFOR soldier variants.
Improvements over v2:
  - Contrast-normalized multi-scale FBM for US OCP/Multicam: clearly readable desaturated
    olive-drab, dark khaki-brown, sage green, and coyote blotches (~22% darker albedo so it
    never washes out to pale beige under bright desert sun).
  - Darker weathered coyote-tan US MOLLE plate carrier (distinct value separation from OCP).
  - Dark charcoal-brown boots, gloves, kneepads, and helmet straps (T_Sol_BootsGloves).
  - Crisp OPFOR fabrics, woven keffiyehs, natural olive-tan skin, and knit balaclava.
"""
import math
import os
import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(SCRIPT_DIR, "textures")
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


def tileable_fbm(res, octaves, base_freq_x, seed, base_freq_y=None):
    """Tileable smooth value noise supporting anisotropic X/Y frequencies (for horizontal Multicam blotches)."""
    if base_freq_y is None:
        base_freq_y = base_freq_x
    rng = np.random.default_rng(seed)
    acc = np.zeros((res, res), dtype=np.float32)
    amp = 0.5
    norm = 0.0
    yy = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)
    xx = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)
    for o in range(octaves):
        fx_i = max(2, int(base_freq_x * (2 ** o)))
        fy_i = max(2, int(base_freq_y * (2 ** o)))
        grid = rng.random((fy_i, fx_i), dtype=np.float32)
        gy = yy * fy_i
        gx = xx * fx_i
        y0 = np.floor(gy).astype(np.int32) % fy_i
        x0 = np.floor(gx).astype(np.int32) % fx_i
        y1 = (y0 + 1) % fy_i
        x1 = (x0 + 1) % fx_i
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
        amp *= 0.50
    return acc / max(norm, 1e-6)


def norm01(field):
    """Stretch FBM distribution to clean [0, 1] using 2nd..98th percentiles so camo masks have real coverage."""
    lo = float(np.percentile(field, 2.0))
    hi = float(np.percentile(field, 98.0))
    return np.clip((field - lo) / max(hi - lo, 1e-5), 0.0, 1.0)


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
    """Smooth anti-aliased ripstop twill (zero voxel aliasing)."""
    y = np.arange(res, dtype=np.float32)[:, None]
    x = np.arange(res, dtype=np.float32)[None, :]
    w1 = 0.5 + 0.5 * np.sin((x + y) * (2.0 * math.pi * freq / res))
    w2 = 0.5 + 0.5 * np.sin((x - y) * (2.0 * math.pi * (freq * 0.85) / res))
    gx = 0.5 + 0.5 * np.cos(x * (2.0 * math.pi * 32.0 / res))
    gy = 0.5 + 0.5 * np.cos(y * (2.0 * math.pi * 32.0 / res))
    rip = np.maximum(smoothstep(0.92, 0.995, gx), smoothstep(0.92, 0.995, gy))
    return 0.55 * w1 + 0.30 * w2 + 0.15 * rip


def write_set(prefix, diff_rgb, height, ao, rough, metal, norm_strength=2.6):
    save_png(np.clip(diff_rgb * 255.0, 0, 255).astype(np.uint8), os.path.join(OUT_DIR, f"{prefix}_D.png"), True)
    save_png(height_to_normal(height, norm_strength), os.path.join(OUT_DIR, f"{prefix}_N.png"), False)
    arm = np.stack([np.clip(ao, 0, 1), np.clip(rough, 0, 1), np.clip(metal, 0, 1)], axis=-1)
    save_png(np.clip(arm * 255.0, 0, 255).astype(np.uint8), os.path.join(OUT_DIR, f"{prefix}_ARM.png"), False)
    print(f"[TEX3] Wrote {prefix} (mean_rgb={tuple(round(float(diff_rgb[..., i].mean()), 3) for i in range(3))})")


def gen_us_ocp_v3(res=2048):
    """High-contrast US OCP/Multicam (~22% darker than v2) designed to read unmistakably
    patterned even under harsh desert sun at RTS camera distance.
    """
    # Horizontal-stretched organic camo blotches (classic Multicam horizontal flow)
    n_bg    = norm01(tileable_fbm(res, 4, 4, 3101, base_freq_y=7))
    n_olive = norm01(tileable_fbm(res, 4, 6, 3202, base_freq_y=11))
    n_sage  = norm01(tileable_fbm(res, 4, 8, 3303, base_freq_y=14))
    n_brown = norm01(tileable_fbm(res, 4, 9, 3404, base_freq_y=16))
    n_dark  = norm01(tileable_fbm(res, 3, 14, 3505, base_freq_y=22))
    n_cream = norm01(tileable_fbm(res, 3, 13, 3606, base_freq_y=20))
    dirt    = norm01(tileable_fbm(res, 5, 6, 3707))
    folds   = norm01(tileable_fbm(res, 4, 7, 3808))
    weave   = soft_weave(res, 240)

    # Brightened sun-baked Multicam palette (+20% highlights, crisp olive/brown/sage contrast so US troops read cleanly even in shadows!)
    c_tan   = np.array([0.46, 0.41, 0.29], dtype=np.float32)  # Sunlit arid tan base
    c_khaki = np.array([0.37, 0.34, 0.23], dtype=np.float32)  # Mid khaki-olive
    c_olive = np.array([0.23, 0.28, 0.18], dtype=np.float32)  # Distinct desaturated olive-drab
    c_sage  = np.array([0.30, 0.34, 0.24], dtype=np.float32)  # Sage green mid-blotch
    c_brown = np.array([0.20, 0.145, 0.095], dtype=np.float32)  # Dark khaki-brown organic blobs
    c_dark  = np.array([0.11, 0.095, 0.072], dtype=np.float32)  # Crisp dark earth twig shapes
    c_cream = np.array([0.56, 0.51, 0.39], dtype=np.float32)  # Crisp arid highlight flecks

    # Layer broad gradient base -> medium olive/sage -> bold brown blotches -> dark earth accents -> small cream flecks
    m_bg = smoothstep(0.35, 0.65, n_bg)[..., None]
    base = c_tan * (1.0 - m_bg) + c_khaki * m_bg

    m_olive = smoothstep(0.46, 0.56, n_olive)[..., None]
    base = base * (1.0 - m_olive) + c_olive * m_olive

    m_sage = smoothstep(0.54, 0.63, n_sage)[..., None]
    base = base * (1.0 - m_sage) + c_sage * m_sage

    m_brown = smoothstep(0.56, 0.64, n_brown)[..., None]
    base = base * (1.0 - m_brown) + c_brown * m_brown

    m_dark = smoothstep(0.70, 0.77, n_dark)[..., None]
    base = base * (1.0 - m_dark) + c_dark * m_dark

    m_cream = smoothstep(0.76, 0.83, n_cream)[..., None]
    base = base * (1.0 - m_cream) + c_cream * m_cream

    # Light desert dust patina (kept subtle so it never washes out camo contrast!)
    dust = np.clip((dirt - 0.62) * 0.32, 0.0, 0.12)[..., None]
    base = base * (1.0 - dust) + np.array([0.42, 0.36, 0.26], dtype=np.float32) * dust
    base *= (0.91 + 0.11 * weave[..., None]) * (0.86 + 0.20 * folds[..., None])

    height = 0.55 * folds + 0.28 * weave + 0.17 * n_dark
    ao = np.clip(0.68 + 0.32 * folds, 0.36, 1.0)
    rough = np.clip(0.87 + 0.08 * dust[..., 0], 0.78, 0.98)
    write_set("T_Sol_US_OCP", base, height, ao, rough, np.zeros_like(rough), norm_strength=2.9)


def gen_aa_cordura_gear(prefix, base_col, web_col, stitch_col, seed, res=2048):
    """Anti-aliased Cordura 1000D with soft smoothstep MOLLE bands — ZERO voxel stair-stepping!"""
    weave = soft_weave(res, 220)
    dirt = norm01(tileable_fbm(res, 5, 6, seed))
    wear = norm01(tileable_fbm(res, 4, 11, seed + 17))
    folds = norm01(tileable_fbm(res, 4, 5, seed + 33))

    y = np.linspace(0.0, 8.0, res, endpoint=False, dtype=np.float32)[:, None]
    x = np.linspace(0.0, 6.0, res, endpoint=False, dtype=np.float32)[None, :]
    fy = y % 1.0
    fx = x % 1.0

    molle = smoothstep(0.14, 0.22, fy) * (1.0 - smoothstep(0.66, 0.74, fy))
    # Crisp dark drop-shadow groove directly under each MOLLE strap for bold pouch/strap contrast
    groove = smoothstep(0.72, 0.80, fy) * (1.0 - smoothstep(0.86, 0.94, fy))
    bartack = molle * (smoothstep(0.04, 0.08, fx) * (1.0 - smoothstep(0.10, 0.14, fx)))
    bevel_h = molle * (0.5 + 0.5 * np.sin(np.clip((fy - 0.16) / 0.54, 0, 1) * math.pi))

    base = base_col * (1.0 - molle[..., None]) + web_col * molle[..., None]
    base = base * (1.0 - 0.42 * groove[..., None]) + stitch_col * (0.42 * groove[..., None])
    base = base * (1.0 - 0.52 * bartack[..., None]) + stitch_col * (0.52 * bartack[..., None])
    dust = np.clip((dirt - 0.60) * 0.36, 0.0, 0.14)[..., None]
    base = base * (1.0 - dust) + np.array([0.48, 0.41, 0.30], dtype=np.float32) * dust
    base *= (0.90 + 0.12 * weave[..., None]) * (0.87 + 0.20 * folds[..., None]) * (0.93 + 0.10 * wear[..., None])

    height = 0.48 * bevel_h + 0.26 * folds + 0.18 * weave - 0.18 * groove - 0.14 * bartack
    ao = np.clip(0.70 + 0.22 * folds + 0.08 * molle - 0.28 * groove - 0.24 * bartack, 0.30, 1.0)
    rough = np.clip(0.80 + 0.11 * wear + 0.06 * dust[..., 0], 0.68, 0.98)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=2.9)


def gen_boots_gloves_v3(res=2048):
    """Dark tactical charcoal-brown leather, rubber, and polymer for boots, gloves, kneepads, and helmet straps."""
    grain = norm01(tileable_fbm(res, 5, 24, 4101))
    scuff = norm01(tileable_fbm(res, 4, 8, 4202))
    dust  = norm01(tileable_fbm(res, 4, 5, 4303))

    c_dark = np.array([0.115, 0.105, 0.095], dtype=np.float32)  # Dark charcoal-brown tactical leather
    c_mid  = np.array([0.165, 0.145, 0.125], dtype=np.float32)  # Scuffed charcoal-coyote wear
    m = smoothstep(0.38, 0.72, scuff)[..., None]
    base = c_dark * (1.0 - m) + c_mid * m
    # Light desert dust in recesses
    d = np.clip((dust - 0.65) * 0.35, 0.0, 0.13)[..., None]
    base = base * (1.0 - d) + np.array([0.38, 0.32, 0.24], dtype=np.float32) * d
    base *= (0.90 + 0.16 * grain[..., None])

    height = 0.55 * grain + 0.45 * scuff
    ao = np.clip(0.72 + 0.28 * grain - 0.12 * scuff, 0.42, 1.0)
    rough = np.clip(0.72 + 0.18 * dust + 0.08 * scuff, 0.56, 0.96)
    write_set("T_Sol_BootsGloves", base, height, ao, rough, np.zeros_like(rough), norm_strength=2.2)


def gen_cloth_uniform(prefix, col_a, col_b, seed, res=2048):
    weave = soft_weave(res, 210)
    n1 = norm01(tileable_fbm(res, 5, 5, seed))
    n2 = norm01(tileable_fbm(res, 4, 9, seed + 29))
    folds = norm01(tileable_fbm(res, 4, 6, seed + 51))
    m = smoothstep(0.28, 0.74, n1)[..., None]
    base = col_a * (1.0 - m) + col_b * m
    dust = np.clip((n2 - 0.58) * 0.45, 0.0, 0.18)[..., None]
    base = base * (1.0 - dust) + np.array([0.46, 0.40, 0.30], dtype=np.float32) * dust
    base *= (0.89 + 0.13 * weave[..., None]) * (0.84 + 0.22 * folds[..., None])
    height = 0.62 * folds + 0.26 * weave + 0.12 * n2
    ao = np.clip(0.66 + 0.34 * folds, 0.32, 1.0)
    rough = np.clip(0.89 + 0.07 * dust[..., 0], 0.80, 0.99)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=2.8)


def gen_keffiyeh(prefix, col_bg, col_pat, seed, res=2048):
    """Crisp high-contrast traditional woven houndstooth checkered keffiyeh + deep cloth drape folds."""
    weave = soft_weave(res, 280)
    # Multi-scale directional cloth drape creases so headwraps never look like smooth blobs!
    drape_lg = norm01(tileable_fbm(res, 4, 3, seed, base_freq_y=8))
    drape_md = norm01(tileable_fbm(res, 4, 8, seed + 19, base_freq_y=16))
    folds = np.clip(0.58 * drape_lg + 0.42 * drape_md, 0.0, 1.0)
    # Subtle cloth warp on UV coordinates so the woven checks follow the folded drape!
    warp_u = (drape_lg - 0.5) * 0.55
    warp_v = (drape_md - 0.5) * 0.45

    freq = 28.0
    y = np.linspace(0.0, freq, res, endpoint=False, dtype=np.float32)[:, None] + warp_v
    x = np.linspace(0.0, freq, res, endpoint=False, dtype=np.float32)[None, :] + warp_u
    fx = x % 1.0
    fy = y % 1.0

    # Authentic houndstooth / stepped woven check: alternating filled checks + diagonal tooth bridges!
    q00 = (1.0 - smoothstep(0.46, 0.52, fx)) * (1.0 - smoothstep(0.46, 0.52, fy))
    q11 = smoothstep(0.48, 0.54, fx) * smoothstep(0.48, 0.54, fy)
    # Diagonal twill houndstooth teeth connecting adjacent checks
    diag_a = ((fx + fy) % 1.0)
    diag_b = ((fx - fy + 2.0) % 1.0)
    teeth = (1.0 - smoothstep(0.18, 0.25, np.abs(diag_a - 0.5))) * (smoothstep(0.46, 0.52, fx) * (1.0 - smoothstep(0.46, 0.52, fy)) + (1.0 - smoothstep(0.46, 0.52, fx)) * smoothstep(0.46, 0.52, fy))
    # Traditional fine fishnet diamond over-lattice
    net1 = 1.0 - smoothstep(0.08, 0.14, np.abs(diag_a - 0.25))
    net2 = 1.0 - smoothstep(0.08, 0.14, np.abs(diag_b - 0.25))
    houndstooth = np.clip(np.maximum(q00, q11) * 0.96 + teeth * 0.82 + np.maximum(net1, net2) * 0.34, 0.0, 1.0)

    # Traditional woven double-stripe border bands near hem
    vn = np.linspace(0.0, 1.0, res, endpoint=False, dtype=np.float32)[:, None]
    border = (
        smoothstep(0.06, 0.07, vn) * (1.0 - smoothstep(0.095, 0.105, vn))
        + smoothstep(0.12, 0.128, vn) * (1.0 - smoothstep(0.142, 0.15, vn))
        + smoothstep(0.85, 0.858, vn) * (1.0 - smoothstep(0.872, 0.88, vn))
        + smoothstep(0.895, 0.905, vn) * (1.0 - smoothstep(0.93, 0.94, vn))
    )
    pat = np.clip(np.maximum(houndstooth, border * 0.98), 0.0, 1.0)

    # High-contrast weave & deep fold crease shading (zero flat salmon wash!)
    base = col_bg * (1.0 - pat[..., None]) + col_pat * pat[..., None]
    # Keep dust very subtle so red/white & black/white checks stay razor-crisp!
    dust = np.clip((drape_md - 0.68) * 0.22, 0.0, 0.08)[..., None]
    base = base * (1.0 - dust) + np.array([0.52, 0.45, 0.35], dtype=np.float32) * dust
    fold_shade = 0.72 + 0.34 * folds[..., None]
    base = np.clip(base * (0.91 + 0.11 * weave[..., None]) * fold_shade, 0.0, 1.0)

    height = 0.62 * folds + 0.22 * weave + 0.16 * pat
    ao = np.clip(0.46 + 0.54 * folds - 0.06 * pat, 0.32, 1.0)
    rough = np.clip(0.92 + 0.05 * weave, 0.86, 0.99)
    write_set(prefix, base, height, ao, rough, np.zeros_like(rough), norm_strength=3.8)


def gen_natural_skin(res=2048):
    """Desaturated olive-tan human desert skin with pore normal & AO."""
    macro = norm01(tileable_fbm(res, 4, 4, 2818))
    pores = norm01(tileable_fbm(res, 5, 42, 2919))
    sub = norm01(tileable_fbm(res, 4, 8, 3020))
    c_mid = np.array([0.46, 0.36, 0.29], dtype=np.float32)
    c_dark = np.array([0.34, 0.26, 0.20], dtype=np.float32)
    c_warm = np.array([0.48, 0.35, 0.28], dtype=np.float32)
    m = smoothstep(0.30, 0.72, macro)[..., None]
    base = c_mid * (1.0 - 0.48 * m) + c_dark * (0.48 * m)
    w = np.clip((sub - 0.55) * 0.75, 0.0, 0.20)[..., None]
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
    folds = norm01(tileable_fbm(res, 4, 6, 3333))
    base = np.array([0.105, 0.105, 0.10], dtype=np.float32) * (0.85 + 0.18 * rib[..., None]) * (0.90 + 0.12 * knit[..., None]) * (0.85 + 0.22 * folds[..., None])
    height = 0.45 * rib + 0.30 * folds + 0.25 * knit
    ao = np.clip(0.65 + 0.35 * folds, 0.35, 1.0)
    rough = np.clip(0.92 + 0.05 * rib, 0.85, 0.99)
    write_set("T_Sol_Balaclava", base, height, ao, rough, np.zeros_like(rough), norm_strength=2.8)


if __name__ == "__main__":
    gen_us_ocp_v3(2048)
    # Brightened weathered coyote-tan US MOLLE carrier (+20% highlights + crisp strap/pouch contrast!)
    gen_aa_cordura_gear(
        "T_Sol_US_Gear",
        np.array([0.40, 0.335, 0.235], np.float32),
        np.array([0.49, 0.415, 0.295], np.float32),
        np.array([0.16, 0.130, 0.090], np.float32),
        seed=2101,
    )
    gen_aa_cordura_gear(
        "T_Sol_OPFOR_Gear",
        np.array([0.22, 0.205, 0.160], np.float32),
        np.array([0.28, 0.255, 0.195], np.float32),
        np.array([0.10, 0.095, 0.080], np.float32),
        seed=2202,
    )
    gen_boots_gloves_v3(2048)
    gen_cloth_uniform("T_Sol_OPFOR_Uniform", np.array([0.30, 0.285, 0.205], np.float32), np.array([0.38, 0.345, 0.245], np.float32), 2303)
    gen_cloth_uniform("T_Sol_OPFOR_Khaki",   np.array([0.46, 0.395, 0.285], np.float32), np.array([0.39, 0.335, 0.240], np.float32), 2404)
    gen_cloth_uniform("T_Sol_OPFOR_Charcoal",np.array([0.18, 0.19, 0.20], np.float32), np.array([0.25, 0.25, 0.24], np.float32), 2505)
    # High-contrast traditional woven checkered houndstooth keffiyehs (NO flat smooth salmon blob!)
    gen_keffiyeh("T_Sol_Keffiyeh_Red",   np.array([0.84, 0.80, 0.72], np.float32), np.array([0.46, 0.060, 0.055], np.float32), 2606)
    gen_keffiyeh("T_Sol_Keffiyeh_Black", np.array([0.82, 0.79, 0.72], np.float32), np.array([0.065, 0.065, 0.070], np.float32), 2707)
    gen_keffiyeh("T_Sol_Keffiyeh_Tan",   np.array([0.70, 0.62, 0.49], np.float32), np.array([0.20, 0.145, 0.095], np.float32), 2808)
    gen_natural_skin(2048)
    gen_balaclava(2048)
    print("[TEX3] ALL V3 TEXTURES COMPLETE!")
