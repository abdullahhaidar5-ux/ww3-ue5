"""Generate Wave G4 desert decals:
  1. T_Decal_OasisWetRim.png (1024x1024 RGBA):
     Narrow, heavily noise-warped, irregular organic shoreline mud/wet-sand ring
     (multi-octave angular + radial fBm breakup, patchy wet lobes hugging tightly
     against the pond edge, dark damp desert silt/clay (0.26, 0.22, 0.16), ZERO smooth oval halo).
  2. T_Decal_Crater_{A,N,R}.png & T_Decal_Scorch_{A,N,R}.png (1024x1024):
     Razor-sharp high-contrast jagged charred blast craters & radial shrapnel soot
     starbursts (deep charcoal-black blast pit, crisp jagged irregular radial soot streaks,
     gritty broken dark soil & ash clods, strongly broken noisy outer alpha — ZERO smooth disc).
  3. T_Decal_FrontlineDash.png (512x128 RGBA):
     Crisp CoH military dashed border stripe: 2 bold solid dashes along U (~68% duty cycle)
     with sharp dark-rimmed edge contrast + slight sand-grit micro-breakup across V.

Run offline with Blender's Python (has numpy):
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" Tools/coh_slice/generate_g4_assets.py
"""
from __future__ import annotations

import math
import os
import struct
import zlib
import numpy as np

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
DECAL_DIR = os.path.join(SCRIPT_DIR, "generated", "decals")
os.makedirs(DECAL_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Pure-stdlib PNG writers (RGBA8, RGB8, Gray8)
# ---------------------------------------------------------------------------
def _chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def write_png_rgba8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 4 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 4)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_rgb8(path: str, arr: np.ndarray) -> None:
    h, w, _ = arr.shape
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 3)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


def write_png_gray8(path: str, arr: np.ndarray) -> None:
    h, w = arr.shape
    raw = np.empty((h, w + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_chunk(b"IHDR", ihdr))
        f.write(_chunk(b"IDAT", zlib.compress(raw.tobytes(), 6)))
        f.write(_chunk(b"IEND", b""))


# ---------------------------------------------------------------------------
# Procedural noise helpers (deterministic vectorized numpy)
# ---------------------------------------------------------------------------
def smoothstep(e0: float | np.ndarray, e1: float | np.ndarray, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0 + 1e-9), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def vnoise(x: np.ndarray, y: np.ndarray, seed: int, period_x: int = 0, period_y: int = 0) -> np.ndarray:
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = x - ix
    fy = y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)
    ix1, iy1 = ix + 1, iy + 1
    if period_x > 0:
        ix = np.mod(ix, period_x)
        ix1 = np.mod(ix1, period_x)
    if period_y > 0:
        iy = np.mod(iy, period_y)
        iy1 = np.mod(iy1, period_y)

    def _h(gx, gy):
        n = gx * np.int64(374761393) + gy * np.int64(668265263) + np.int64(seed * 1442695041)
        n = (n ^ (n >> 13)) * np.int64(1274126177)
        n = n ^ (n >> 16)
        return (n & np.int64(0xFFFFFF)).astype(np.float64) / float(0xFFFFFF) * 2.0 - 1.0

    v00, v10 = _h(ix, iy), _h(ix1, iy)
    v01, v11 = _h(ix, iy1), _h(ix1, iy1)
    v0 = v00 + (v10 - v00) * ux
    v1 = v01 + (v11 - v01) * ux
    return v0 + (v1 - v0) * uy


def fbm(x: np.ndarray, y: np.ndarray, octaves: int = 5, seed: int = 1, tile_px: int = 0, tile_py: int = 0) -> np.ndarray:
    acc = np.zeros_like(x, dtype=np.float64)
    amp, freq, norm = 0.5, 1.0, 0.0
    for i in range(octaves):
        px = int(round(tile_px * freq)) if tile_px > 0 else 0
        py = int(round(tile_py * freq)) if tile_py > 0 else 0
        acc += amp * vnoise(x * freq, y * freq, seed + i * 31, px, py)
        norm += amp
        amp *= 0.5
        freq *= 2.0
    return acc / max(norm, 1e-6)


def ridged_fbm(x: np.ndarray, y: np.ndarray, octaves: int = 4, seed: int = 1) -> np.ndarray:
    acc = np.zeros_like(x, dtype=np.float64)
    amp, freq, norm = 0.5, 1.0, 0.0
    for i in range(octaves):
        n = 1.0 - np.abs(vnoise(x * freq, y * freq, seed + i * 47))
        acc += amp * (n * n)
        norm += amp
        amp *= 0.5
        freq *= 2.0
    return acc / max(norm, 1e-6)


def height_to_normal_dx(h: np.ndarray, strength: float = 4.0, wrap: bool = False) -> np.ndarray:
    """DirectX tangent-space normal (-Y green channel) for UE 5.8 (flip_green=False)."""
    if wrap:
        dx = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * strength
        dy = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * strength
    else:
        dy, dx = np.gradient(h)
        dx *= strength
        dy *= strength
    nx = -dx
    ny = dy
    nz = np.ones_like(h)
    inv = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    rgb = np.stack([nx * inv * 0.5 + 0.5, ny * inv * 0.5 + 0.5, nz * inv * 0.5 + 0.5], axis=-1)
    return np.clip(np.rint(rgb * 255.0), 0, 255).astype(np.uint8)


# ---------------------------------------------------------------------------
# 1. Irregular Organic Narrow Oasis Wet Shoreline Ring (T_Decal_OasisWetRim.png)
# ---------------------------------------------------------------------------
def gen_oasis_wet_rim(size: int = 1024) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r_raw = np.hypot(X, Y)
    ang = np.arctan2(Y, X)
    ca, sa = np.cos(ang), np.sin(ang)

    # Strong multi-octave 2D spatial + angular domain warp so shoreline is NEVER a smooth oval!
    wx = fbm(X * 3.8 + 1.3, Y * 3.8 - 2.1, 4, seed=701) * 0.085 + fbm(X * 10.5 - 1.7, Y * 10.5 + 2.9, 3, seed=719) * 0.032
    wy = fbm(X * 3.8 - 2.4, Y * 3.8 + 1.6, 4, seed=733) * 0.085 + fbm(X * 10.5 + 2.2, Y * 10.5 - 1.1, 3, seed=751) * 0.032
    Xw, Yw = X + wx, Y + wy
    r_w = np.hypot(Xw, Yw)
    ang_w = np.arctan2(Yw, Xw)
    caw, saw = np.cos(ang_w), np.sin(ang_w)

    # Angular centerline meander + multi-lobe seepage fingers (tight narrow wet bank!)
    ang_meander = (
        0.048 * fbm(caw * 2.6 + 1.1, saw * 2.6 - 0.7, 4, seed=769)
        + 0.034 * fbm(caw * 6.8 - 2.3, saw * 6.8 + 1.9, 4, seed=787)
        + 0.018 * fbm(caw * 16.0 + 0.5, saw * 16.0 - 3.1, 3, seed=809)
    )
    # Tight shoreline radius around r ~ 0.70 (hugging pond edge closely, no huge outer halo!)
    r_shore = 0.695 + ang_meander

    # Variable band width: pinches very thin (~0.028) on dry sandy ridges, swells (~0.105) in muddy coves/lobes!
    lobe_field = 0.5 + 0.5 * fbm(caw * 3.6 - 1.4, saw * 3.6 + 2.2, 4, seed=823)
    fine_lobes = 0.5 + 0.5 * fbm(caw * 11.5 + 3.1, saw * 11.5 - 1.8, 3, seed=839)
    seep_fingers = np.clip(0.62 * (lobe_field ** 1.35) + 0.52 * (fine_lobes ** 1.6), 0.0, 1.0)

    inner_width = 0.048 + 0.032 * lobe_field
    outer_width = 0.022 + 0.098 * seep_fingers  # narrow on dry parts, patchy lobes extending outward

    # Signed radial distance from warped waterline
    dr = r_w - r_shore

    # Bumpy irregular edges via high-frequency mud/sand grain noise
    edge_noise_lg = fbm(X * 14.0 + 2.7, Y * 14.0 - 1.9, 4, seed=857)
    edge_noise_sm = fbm(X * 36.0 - 3.3, Y * 36.0 + 4.1, 4, seed=877)
    grit = 0.5 + 0.5 * fbm(X * 48.0 + 1.1, Y * 48.0 - 2.4, 4, seed=887)
    silt_mottle = 0.5 + 0.5 * fbm(X * 11.0 - 1.5, Y * 11.0 + 3.2, 4, seed=907)

    # Inner taper (fades cleanly under pond water) and outer patchy seepage taper (irregularly hits 0.0!)
    dr_bumpy = dr + edge_noise_lg * 0.030 + edge_noise_sm * 0.014
    in_mask = smoothstep(-inner_width, -0.005, dr_bumpy)
    out_mask = 1.0 - smoothstep(0.002, outer_width, dr_bumpy)
    ring_base = in_mask * out_mask

    # Patchy angular break-up so moisture varies naturally from wet dark mud coves to barely damp sand stretches
    patch_mod = 0.24 + 0.76 * smoothstep(0.22, 0.80, 0.56 * lobe_field + 0.44 * silt_mottle)
    # High-freq shoreline pebble/sand-tongue erosion at outer rim for soft irregular feathering
    outer_zone = smoothstep(-0.01, outer_width * 0.85, dr)
    erode = (edge_noise_sm * 0.5 + 0.5) * 0.62 * outer_zone
    alpha_raw = smoothstep(0.05, 0.82, ring_base * patch_mod - erode * 0.42)

    # Secondary isolated damp seepage puddles hugging outer edge of main wet coves
    puddle_band = np.exp(-((dr - outer_width * 0.72) / 0.045) ** 2)
    puddle_n = 0.5 + 0.5 * fbm(X * 15.0 - 4.0, Y * 15.0 + 2.0, 4, seed=929)
    puddles = smoothstep(0.56, 0.82, puddle_n) * puddle_band * (0.40 + 0.60 * lobe_field) * 0.45

    alpha = np.clip(np.maximum(alpha_raw * 0.86, puddles), 0.0, 0.88)
    # Guarantee clean 0.0 well before texture border (no box edge)
    alpha *= (1.0 - smoothstep(0.86, 0.96, r_raw))

    # Authentic dark damp desert silt/clay palette anchored around (0.26, 0.22, 0.16)
    col_silt_mid = np.array([0.26, 0.22, 0.16])      # Primary damp desert silt/clay
    col_wet_edge = np.array([0.19, 0.16, 0.115])     # Saturated waterline mud edge
    col_damp_sand = np.array([0.35, 0.30, 0.22])     # Outer damp sand transition
    col_olive_silt = np.array([0.23, 0.205, 0.145])  # Subtle organic algae/silt patches

    # Core waterline wetness band
    waterline_wet = np.exp(-((dr_bumpy + 0.005) / 0.030) ** 2) * (0.60 + 0.40 * silt_mottle)

    rgb = col_damp_sand[None, None, :] * (1.0 - in_mask[..., None] * 0.48) + col_silt_mid[None, None, :] * (in_mask[..., None] * 0.48)
    rgb = rgb * (1.0 - silt_mottle[..., None] * 0.32) + col_olive_silt[None, None, :] * (silt_mottle[..., None] * 0.32)
    rgb = rgb * (1.0 - waterline_wet[..., None] * 0.58) + col_wet_edge[None, None, :] * (waterline_wet[..., None] * 0.58)
    # Fine sand-grain and pebble texture variation
    rgb *= (0.85 + 0.30 * grit[..., None])

    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), np.clip(alpha, 0.0, 1.0)[..., None]], axis=-1)
    out = os.path.join(DECAL_DIR, "T_Decal_OasisWetRim.png")
    write_png_rgba8(out, np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote T_Decal_OasisWetRim.png ({size}x{size}, max_a={alpha.max():.3f}, cov>0.15={(alpha>0.15).mean()*100:.1f}%)")


# ---------------------------------------------------------------------------
# 2. Razor-Sharp Jagged Blast Crater & Radial Shrapnel Soot Starburst Decals
# ---------------------------------------------------------------------------
def gen_jagged_crater(name: str, size: int = 1024, seed: int = 1401, is_crater: bool = True) -> None:
    lin = np.linspace(-1.0, 1.0, size)
    X, Y = np.meshgrid(lin, lin)
    r_raw = np.hypot(X, Y)

    # Asymmetric off-center impact origin + subtle directional blast elongation
    if is_crater:
        xs = (X + 0.025) * 1.04 + Y * 0.06
        ys = (Y - 0.020) * 0.96 - X * 0.05
    else:
        # Scorch burst slightly more directional for mortar/shell/road scorch variety
        xs = (X - 0.035) * 1.10 - Y * 0.10
        ys = (Y + 0.025) * 0.92 + X * 0.08

    # Subtle local warp (keeps blast rays STRAIGHT & ballistic, NOT curly tendrils!)
    wx = fbm(X * 3.2 + 1.8, Y * 3.2 - 2.3, 3, seed=seed) * 0.055 + fbm(X * 12.0 - 1.4, Y * 12.0 + 2.6, 3, seed=seed + 13) * 0.018
    wy = fbm(X * 3.2 - 2.6, Y * 3.2 + 1.2, 3, seed=seed + 29) * 0.055 + fbm(X * 12.0 + 2.1, Y * 12.0 - 1.8, 3, seed=seed + 41) * 0.018
    xw = xs + wx
    yw = ys + wy
    r_w = np.hypot(xw, yw)
    # Use clean ballistic polar angle from impact center (barely perturbed so rays shoot straight!)
    ang = np.arctan2(ys + wy * 0.25, xs + wx * 0.25)
    ca, sa = np.cos(ang), np.sin(ang)

    # Ballistic radial ejecta fans + jagged shrapnel soot starburst streaks!
    # 1) Broad asymmetric blast plumes (5-7 main blast directions)
    plume_broad = 0.5 + 0.5 * fbm(ca * 2.3 + 1.5, sa * 2.3 - 2.1, 3, seed=seed + 67)
    # 2) Sharp directional shrapnel wedges (10-16 ballistic wedges, wider at base & tapered to sharp dusty tips!)
    wedge_med = 0.5 + 0.5 * fbm(ca * 5.6 - 2.2, sa * 5.6 + 1.7, 3, seed=seed + 83)
    wedge_med = np.clip(wedge_med, 0.0, 1.0) ** 1.45
    # 3) Crisp radial soot streaks / blast grooves (22-30 straight ballistic streaks)
    streak_sharp = 0.5 + 0.5 * fbm(ca * 11.5 + 3.4, sa * 11.5 - 2.9, 2, seed=seed + 97)
    streak_sharp = np.clip(streak_sharp, 0.0, 1.0) ** 1.75
    # 4) Fine radial blast scoring texture inside plumes
    striations = 0.5 + 0.5 * vnoise(ca * 26.0 - 1.1, sa * 26.0 + 4.3, seed=seed + 113)

    # Strong angular starburst reach: clean sand bays (~0.34..0.44) vs long ballistic soot wedges (~0.80..0.94)!
    star_fan = np.clip(0.36 * (plume_broad ** 1.15) + 0.42 * wedge_med + 0.38 * streak_sharp, 0.0, 1.0)
    if is_crater:
        ray_reach = 0.36 + 0.56 * star_fan
    else:
        ray_reach = 0.28 + 0.64 * star_fan

    # Gritty broken desert soil, ash clods & crater fracture noise
    grit = 0.5 + 0.5 * fbm(X * 22.0, Y * 22.0, 5, seed=seed + 131)
    micro_grit = 0.5 + 0.5 * fbm(X * 58.0 + 2.0, Y * 58.0 - 3.0, 3, seed=seed + 149)
    cracks = ridged_fbm(xw * 7.0 + 1.1, yw * 7.0 - 1.9, 4, seed=seed + 163)
    clod_n = fbm(X * 28.0 + wx * 3.0, Y * 28.0 + wy * 3.0, 4, seed=seed + 179) * 0.5 + 0.5

    # Core blast pit (deep fractured charcoal center)
    pit_rad = (0.28 if is_crater else 0.19) + 0.065 * (plume_broad - 0.5) + 0.045 * (wedge_med - 0.4)
    pit_edge_noise = (grit - 0.5) * 0.055 + (cracks - 0.5) * 0.035
    pit_core = 1.0 - smoothstep(pit_rad * 0.45, pit_rad + pit_edge_noise, r_w)

    # Upturned broken dark desert earth rim right around the pit (gives authentic earthen crater lip!)
    rim_r = pit_rad + (0.105 if is_crater else 0.075)
    rim_band = np.exp(-((r_w - rim_r) / (0.125 if is_crater else 0.10)) ** 2)
    rim_broken = rim_band * smoothstep(0.18, 0.72, 0.50 * grit + 0.40 * clod_n + 0.35 * star_fan)

    # Ballistic radial shrapnel soot fans: crisp dusty-gritty breakup at outer tips, NEVER smooth circular halo!
    ray_t = r_w / np.maximum(ray_reach, 0.08)
    # Tapered fan silhouette with gritty dusty breakup along radial spray
    ray_falloff = 1.0 - smoothstep(0.28, 1.02, ray_t + (grit - 0.5) * 0.28 + (micro_grit - 0.5) * 0.20)
    # Keep outer tips jagged & grainy (broken sand-dust spray, zero soft grey fog!)
    fan_gate = smoothstep(0.18, 0.62, star_fan + (1.0 - smoothstep(0.22, 0.50, r_w)) * 0.68)
    soot_fans = ray_falloff * fan_gate * (0.68 + 0.42 * striations)

    # Displaced dark earth & ash clods sprayed along blast rim & ejecta wedges
    clod_zone = np.maximum(rim_band * 1.20, soot_fans * smoothstep(0.20, 0.36, r_w) * (1.0 - smoothstep(0.68, 0.90, r_raw)))
    clod_mask = smoothstep(0.58, 0.78, clod_n) * smoothstep(0.20, 0.55, clod_zone)

    # High-contrast charred charcoal + scorched dark desert earth & warm ash palette
    col_pit = np.array([0.024, 0.020, 0.017]) if is_crater else np.array([0.032, 0.027, 0.022])
    col_char_soot = np.array([0.062, 0.052, 0.042])
    col_ash_earth = np.array([0.165, 0.132, 0.095])   # Blasted upturned dark desert soil
    col_burnt_soil = np.array([0.245, 0.198, 0.142])  # Outer scorched khaki-umber earth
    col_clod_dark = np.array([0.085, 0.068, 0.052])

    # Layer color: outer scorched earth -> upturned blasted soil rim -> ballistic soot fans -> deep charcoal pit
    rgb = col_burnt_soil[None, None, :] * (0.80 + 0.38 * grit[..., None])
    rim_m = np.clip(rim_broken * (0.94 if is_crater else 0.72), 0.0, 1.0)
    rgb = rgb * (1.0 - rim_m[..., None]) + (col_ash_earth[None, None, :] * (0.80 + 0.40 * micro_grit[..., None])) * rim_m[..., None]

    # Soot fans darken strongly near core and transition to smoky dark ash-earth along outer ballistic streaks
    soot_intensity = np.clip(soot_fans * (0.95 - 0.35 * smoothstep(0.35, 0.85, ray_t)), 0.0, 1.0)
    rgb = rgb * (1.0 - soot_intensity[..., None]) + (col_char_soot[None, None, :] * (0.78 + 0.42 * striations[..., None])) * soot_intensity[..., None]

    pit_m = np.clip(pit_core * 1.15 + cracks * 0.22 * (1.0 - smoothstep(0.18, 0.42, r_w)), 0.0, 1.0)
    rgb = rgb * (1.0 - pit_m[..., None]) + (col_pit[None, None, :] * (0.76 + 0.46 * grit[..., None])) * pit_m[..., None]

    # Sharp dark displaced soil clods & shrapnel chunks
    rgb = rgb * (1.0 - (clod_mask * 0.70)[..., None]) + col_clod_dark[None, None, :] * (clod_mask * 0.70)[..., None]

    # Crisp gritty outer alpha: jagged ballistic starburst silhouette with dusty grain breakup (ZERO smooth disc!)
    a_core = pit_core * 1.35
    a_rim = rim_broken * (0.96 if is_crater else 0.76)
    a_rays = smoothstep(0.08, 0.56, soot_fans - (1.0 - grit) * 0.14 - (1.0 - micro_grit) * 0.12) * (0.95 if is_crater else 0.92)
    a_raw = np.maximum(a_core, np.maximum(a_rim, a_rays)) + clod_mask * 0.48

    # Guarantee clean 0.0 before square texture edges
    border_clip = 1.0 - smoothstep(0.86, 0.975, r_raw)
    alpha = np.clip(a_raw, 0.0, 0.99) * border_clip

    # Strong physical relief normal map: deep concave pit + broken raised earthen lip + ballistic radial furrows + clods
    pit_depth = -1.15 * pit_core * (0.85 + 0.28 * cracks)
    rim_height = (0.62 if is_crater else 0.28) * rim_broken
    radial_furrow = -0.18 * soot_fans * (striations - 0.35) * (1.0 - pit_core)
    height = pit_depth + rim_height + radial_furrow + 0.30 * clod_mask + 0.11 * grit + 0.05 * micro_grit

    rough = np.clip(0.92 + 0.06 * grit - 0.04 * rim_broken + 0.03 * pit_core, 0.84, 0.99)

    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), np.clip(alpha, 0.0, 1.0)[..., None]], axis=-1)
    write_png_rgba8(os.path.join(DECAL_DIR, f"{name}_A.png"), np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    write_png_rgb8(os.path.join(DECAL_DIR, f"{name}_N.png"), height_to_normal_dx(height, 34.0 if is_crater else 22.0, wrap=False))
    write_png_gray8(os.path.join(DECAL_DIR, f"{name}_R.png"), np.clip(np.rint(rough * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote {name}_{{A,N,R}}.png (max_a={alpha.max():.3f}, cov>0.2={(alpha>0.2).mean()*100:.1f}%)")


# ---------------------------------------------------------------------------
# 3. Crisp Dark-Rimmed CoH Military Frontline Dash (T_Decal_FrontlineDash.png, 512x128)
# ---------------------------------------------------------------------------
def gen_frontline_dash(w: int = 512, h: int = 128) -> None:
    u = np.linspace(0.0, 1.0, w, endpoint=False)
    v = np.linspace(0.0, 1.0, h, endpoint=False)
    U, V = np.meshgrid(u, v)

    # 2 bold solid dashes along U (tileable seamlessly across U!), ~68% duty cycle!
    n_dashes = 2.0
    du = (U * n_dashes) % 1.0  # [0..1) per dash period (256 px per period)
    period_px = w / n_dashes

    # Crisp tactical military dash SDF in pixel space
    # Dash half-length along U: bx+rad = 87.0 px -> total length 174 px = 68.0% duty cycle!
    # Dash half-height along V: by+rad = 29.0 px -> bold crisp stripe with clean V margins!
    cx_px = (du - 0.5) * period_px
    cy_px = (V - 0.5) * h
    bx, by = 82.0, 24.0   # inner rect half-extents
    rad = 5.0             # tight crisp military stencil corner radius
    qx = np.abs(cx_px) - bx
    qy = np.abs(cy_px) - by
    sdf = np.hypot(np.maximum(qx, 0.0), np.maximum(qy, 0.0)) + np.minimum(np.maximum(qx, qy), 0.0) - rad

    # Subtle sand-grit micro-breakup across V & edges (tileable in U!)
    grit_lg = 0.5 + 0.5 * fbm(U * 14.0, V * 4.0, 4, seed=1511, tile_px=14, tile_py=0)
    grit_sm = 0.5 + 0.5 * fbm(U * 44.0, V * 12.0, 3, seed=1523, tile_px=44, tile_py=0)
    grit_micro = 0.5 + 0.5 * fbm(U * 108.0, V * 28.0, 2, seed=1543, tile_px=108, tile_py=0)

    # Subtle fine sandy edge tooth (~1.2 px) so dashes stay razor-crisp & tactical (not wiggly!)
    sdf_w = sdf + (grit_sm - 0.5) * 1.5 + (grit_micro - 0.5) * 1.1

    # Tight crisp dark-rimmed border (~3.5 px) + bright solid inner core for instant contrast on sunlit sand
    outer_alpha = 1.0 - smoothstep(0.0, 2.2, sdf_w)
    inner_core = 1.0 - smoothstep(-4.4, -2.0, sdf_w)

    # Subtle sand-grit micro-breakup across V so stripe feels projected onto rippled desert sand
    v_margin = smoothstep(0.06, 0.16, V) * (1.0 - smoothstep(0.84, 0.94, V))
    v_grit_breakup = 0.85 + 0.15 * smoothstep(0.18, 0.78, 0.55 * grit_sm + 0.45 * grit_micro)
    alpha = np.clip(outer_alpha * v_margin * v_grit_breakup, 0.0, 1.0)

    # RGB: bright crisp white core (0.94..1.00) with sharp dark-rimmed edge (0.24..0.30)
    # Multiplied by vivid LineColor (Blue #3888FF / Red #F23C34), rim gives clean dark tactical border contrast!
    rim_val = 0.24 + 0.06 * grit_lg
    core_val = 0.94 + 0.06 * (0.6 * grit_lg + 0.4 * grit_sm)
    tone = rim_val * (1.0 - inner_core) + core_val * inner_core
    rgb = np.stack([tone, tone, tone], axis=-1)

    rgba = np.concatenate([np.clip(rgb, 0.0, 1.0), alpha[..., None]], axis=-1)
    out = os.path.join(DECAL_DIR, "T_Decal_FrontlineDash.png")
    write_png_rgba8(out, np.clip(np.rint(rgba * 255.0), 0, 255).astype(np.uint8))
    print(f"  Wrote T_Decal_FrontlineDash.png ({w}x{h}, cov>0.2={(alpha>0.2).mean()*100:.1f}%)")


def main() -> None:
    print("=== GENERATE G4 DESERT DECALS START ===")
    gen_oasis_wet_rim(1024)
    gen_jagged_crater("T_Decal_Crater", 1024, seed=1401, is_crater=True)
    gen_jagged_crater("T_Decal_Scorch", 1024, seed=1471, is_crater=False)
    gen_frontline_dash(512, 128)
    print("=== GENERATE G4 DESERT DECALS COMPLETE ===")


if __name__ == "__main__":
    main()
