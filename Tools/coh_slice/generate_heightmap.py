"""Generate heightmap (1009x1009 16-bit PNG), splat/exclusion masks, and layout.json
for /Game/Maps/Slice/L_DesertStorm.

Runs in Blender 5.3's bundled Python (numpy stdlib only, no PIL required).
World coordinate convention (UE5 left-handed Z-up, Landscape at (-50400, -50400, 0) cm):
  Scale = (100, 100, 12) cm/quad -> 1008 m x 1008 m total, ~800 m x 800 m playable center.
  X = East (+X right), Y = South (+Y down in image; -Y is North).
  Vertex (col=ix, row=iy) -> World (x = -504 + ix, y = -504 + iy) meters.
  UE16 height formula: world_z_cm = (h16 - 32768) * (Z_SCALE / 128.0)
  With Z_SCALE = 12.0: world_z_m = (h16 - 32768) * (12.0 / 12800.0)
"""
from __future__ import annotations

import json
import math
import os
import struct
import zlib
import numpy as np

OUT_DIR = r"C:\WW3_Build\Tools\coh_slice\generated"
RES = 1009
HALF_EXTENT_M = 504.0  # (1009 - 1) * 1.0 m / 2
XY_SCALE_CM = 100.0
Z_SCALE = 12.0  # range approx [-30.72 m, +30.72 m], step ~0.9375 mm


def _png_chunk(tag: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)


def write_png_gray16(path: str, arr: np.ndarray) -> None:
    """Write a 2D uint16 numpy array as a 16-bit grayscale PNG (big-endian)."""
    assert arr.dtype == np.uint16 and arr.ndim == 2
    h, w = arr.shape
    raw = np.empty((h, w * 2 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.astype(">u2").view(np.uint8).reshape(h, w * 2)
    ihdr = struct.pack(">IIBBBBB", w, h, 16, 0, 0, 0, 0)
    idat = zlib.compress(raw.tobytes(), level=6)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def write_png_rgba8(path: str, arr: np.ndarray) -> None:
    """Write an (H, W, 4) uint8 numpy array as an 8-bit RGBA PNG."""
    assert arr.dtype == np.uint8 and arr.ndim == 3 and arr.shape[2] == 4
    h, w, _ = arr.shape
    raw = np.empty((h, w * 4 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 4)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)
    idat = zlib.compress(raw.tobytes(), level=6)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def write_png_rgb8(path: str, arr: np.ndarray) -> None:
    assert arr.dtype == np.uint8 and arr.ndim == 3 and arr.shape[2] == 3
    h, w, _ = arr.shape
    raw = np.empty((h, w * 3 + 1), dtype=np.uint8)
    raw[:, 0] = 0
    raw[:, 1:] = arr.reshape(h, w * 3)
    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    idat = zlib.compress(raw.tobytes(), level=6)
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(_png_chunk(b"IHDR", ihdr))
        f.write(_png_chunk(b"IDAT", idat))
        f.write(_png_chunk(b"IEND", b""))


def smoothstep(e0: float, e1: float, x: np.ndarray) -> np.ndarray:
    t = np.clip((x - e0) / (e1 - e0), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def value_noise_2d(x: np.ndarray, y: np.ndarray, seed: int) -> np.ndarray:
    """Fast vectorized smooth value noise in [-1, 1]."""
    ix = np.floor(x).astype(np.int64)
    iy = np.floor(y).astype(np.int64)
    fx = x - ix
    fy = y - iy
    ux = fx * fx * (3.0 - 2.0 * fx)
    uy = fy * fy * (3.0 - 2.0 * fy)

    def _hash(gx, gy):
        n = (gx * np.int64(374761393) + gy * np.int64(668265263) + np.int64(seed * 1442695041))
        n = (n ^ (n >> 13)) * np.int64(1274126177)
        n = n ^ (n >> 16)
        return (n & np.int64(0xFFFFFF)).astype(np.float64) / float(0xFFFFFF) * 2.0 - 1.0

    v00 = _hash(ix, iy)
    v10 = _hash(ix + 1, iy)
    v01 = _hash(ix, iy + 1)
    v11 = _hash(ix + 1, iy + 1)
    v0 = v00 + (v10 - v00) * ux
    v1 = v01 + (v11 - v01) * ux
    return v0 + (v1 - v0) * uy


def fbm(x: np.ndarray, y: np.ndarray, octaves: int = 5, lacunarity: float = 2.05, gain: float = 0.5, seed: int = 1) -> np.ndarray:
    total = np.zeros_like(x, dtype=np.float64)
    amp = 0.5
    freq = 1.0
    norm = 0.0
    for i in range(octaves):
        total += amp * value_noise_2d(x * freq, y * freq, seed + i * 31)
        norm += amp
        freq *= lacunarity
        amp *= gain
    return total / max(norm, 1e-6)


def ridged_fbm(x: np.ndarray, y: np.ndarray, octaves: int = 4, seed: int = 101) -> np.ndarray:
    total = np.zeros_like(x, dtype=np.float64)
    amp = 0.5
    freq = 1.0
    norm = 0.0
    for i in range(octaves):
        n = 1.0 - np.abs(value_noise_2d(x * freq, y * freq, seed + i * 19))
        total += amp * (n * n)
        norm += amp
        freq *= 2.1
        amp *= 0.5
    return total / max(norm, 1e-6)


def rounded_box_sdf(px: np.ndarray, py: np.ndarray, cx: float, cy: float, hx: float, hy: float, r: float) -> np.ndarray:
    dx = np.abs(px - cx) - (hx - r)
    dy = np.abs(py - cy) - (hy - r)
    outside = np.hypot(np.maximum(dx, 0.0), np.maximum(dy, 0.0))
    inside = np.minimum(np.maximum(dx, dy), 0.0)
    return outside + inside - r


def catmull_rom_samples(ctrl: list[tuple[float, float]], samples_per_seg: int = 40) -> np.ndarray:
    pts = np.array(ctrl, dtype=np.float64)
    ext = np.vstack([pts[0] + (pts[0] - pts[1]), pts, pts[-1] + (pts[-1] - pts[-2])])
    out = []
    for i in range(1, len(ext) - 2):
        p0, p1, p2, p3 = ext[i - 1], ext[i], ext[i + 1], ext[i + 2]
        for s in range(samples_per_seg):
            t = s / float(samples_per_seg)
            t2, t3 = t * t, t * t * t
            p = 0.5 * (
                (2 * p1)
                + (-p0 + p2) * t
                + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t2
                + (-p0 + 3 * p1 - 3 * p2 + p3) * t3
            )
            out.append(p)
    out.append(pts[-1])
    return np.array(out, dtype=np.float64)


def min_dist_to_polyline(X: np.ndarray, Y: np.ndarray, poly: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Compute exact minimum distance and closest segment t-parameter (0..1 along polyline)."""
    best_d2 = np.full(X.shape, 1e12, dtype=np.float64)
    best_s = np.zeros(X.shape, dtype=np.float64)
    n_seg = len(poly) - 1
    # Evaluate in chunks to keep memory modest and speed high
    for i in range(n_seg):
        ax, ay = poly[i]
        bx, by = poly[i + 1]
        abx, aby = bx - ax, by - ay
        denom = abx * abx + aby * aby
        if denom < 1e-9:
            continue
        t = ((X - ax) * abx + (Y - ay) * aby) / denom
        t = np.clip(t, 0.0, 1.0)
        dx = X - (ax + t * abx)
        dy = Y - (ay + t * aby)
        d2 = dx * dx + dy * dy
        mask = d2 < best_d2
        best_d2 = np.where(mask, d2, best_d2)
        best_s = np.where(mask, (i + t) / float(n_seg), best_s)
    return np.sqrt(best_d2), best_s


def main() -> None:
    os.makedirs(OUT_DIR, exist_ok=True)
    lin = np.linspace(-HALF_EXTENT_M, HALF_EXTENT_M, RES, dtype=np.float64)
    X, Y = np.meshgrid(lin, lin)  # X: East (+), Y: South (+), row 0 = -504 (North)

    # ---- Feature definitions (shared source of truth in meters) ----
    compound = {"cx": -155.0, "cy": 10.0, "hx": 56.0, "hy": 44.0, "r": 14.0, "z": 3.5}
    refinery = {"cx": 180.0, "cy": -15.0, "hx": 60.0, "hy": 48.0, "r": 14.0, "z": 3.8}
    oasis = {"cx": 15.0, "cy": -175.0, "rx": 42.0, "ry": 30.0, "bed_z": -1.6, "water_z": 0.25}

    wadi_ctrl = [
        (-360.0, -300.0),
        (-245.0, -210.0),
        (-130.0, -145.0),
        (-65.0, -60.0),
        (-20.0, 35.0),
        (20.0, 145.0),
        (65.0, 240.0),
        (145.0, 355.0),
        (220.0, 490.0),
    ]
    main_road_ctrl = [
        (-395.0, 55.0),
        (-275.0, 35.0),
        (-195.0, 15.0),
        (-110.0, 8.0),
        (-30.0, 20.0),
        (55.0, 28.0),
        (125.0, 0.0),
        (215.0, -20.0),
        (375.0, -45.0),
    ]
    oasis_road_ctrl = [
        (-85.0, 8.0),
        (-65.0, -52.0),
        (-42.0, -110.0),
        (-18.0, -152.0),
    ]

    wadi_poly = catmull_rom_samples(wadi_ctrl, samples_per_seg=12)
    main_road_poly = catmull_rom_samples(main_road_ctrl, samples_per_seg=12)
    oasis_road_poly = catmull_rom_samples(oasis_road_ctrl, samples_per_seg=10)

    # ---- Base gentle dunes (RTS drivable!) ----
    warp_x = fbm(X / 150.0, Y / 150.0, octaves=3, seed=11) * 42.0
    warp_y = fbm(X / 150.0, Y / 150.0, octaves=3, seed=29) * 42.0
    wx, wy = X + warp_x, Y + warp_y

    # Diagonal wind-swept dunes (wavelength ~145 m) with soft asymmetric crests
    ang = math.radians(24.0)
    du = wx * math.cos(ang) + wy * math.sin(ang)
    dv = -wx * math.sin(ang) + wy * math.cos(ang)
    dune_phase = du / 74.0 * math.pi + 0.55 * fbm(dv / 130.0, du / 210.0, octaves=2, seed=41)
    dune_wave = np.sin(dune_phase)
    dune_crest = 1.0 - np.abs(np.sin(dune_phase * 0.5 + 0.35))
    macro_dunes = 2.4 * (0.55 * dune_wave + 0.45 * (dune_crest * 2.0 - 1.0))

    medium_swells = 1.35 * fbm(X / 68.0, Y / 68.0, octaves=4, seed=7)
    fine_undul = 0.34 * fbm(X / 20.0, Y / 20.0, octaves=3, seed=53)
    h = 3.2 + macro_dunes + medium_swells + fine_undul

    # Small tactical rock outcrop knolls inside playable zone (broad sandy aprons + sandstone crest)
    knolls = [
        (-15.0, -78.0, 34.0, 22.0, 3.8, 25.0),
        (95.0, -95.0, 42.0, 28.0, 4.5, -18.0),
        (-215.0, 165.0, 52.0, 35.0, 5.4, 32.0),
        (115.0, 155.0, 40.0, 28.0, 4.2, -30.0),
        (-270.0, -100.0, 46.0, 32.0, 4.8, 12.0),
    ]
    rock_mask = np.zeros_like(h)
    for kx, ky, rx, ry, kh, deg in knolls:
        ca, sa = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        dx, dy = X - kx, Y - ky
        lx = dx * ca + dy * sa
        ly = -dx * sa + dy * ca
        # Gentle organic warp so outcrops aren't clean ovals
        kw = fbm(X / 18.0, Y / 18.0, octaves=3, seed=int(abs(kx * 7 + ky))) * 0.22
        r2 = (lx / rx) ** 2 + (ly / ry) ** 2 + kw
        profile = np.clip(1.0 - r2, 0.0, 1.0) ** 1.75
        detail = 0.72 + 0.38 * ridged_fbm(X / 28.0, Y / 28.0, octaves=3, seed=int(abs(kx * 3 + ky)))
        add = profile * kh * detail
        h += add
        rock_mask = np.maximum(rock_mask, smoothstep(0.32, 0.72, profile * detail))

    # ---- Rocky ridges on 2 edges (organic meandering North & South/South-East escarpments) ----
    edge_macro = fbm(X / 135.0, Y / 135.0, octaves=4, seed=77) * 95.0
    edge_mid = fbm(X / 58.0, Y / 58.0, octaves=3, seed=91) * 32.0
    edge_noise = edge_macro + edge_mid
    ridge_detail = 0.55 + 0.65 * ridged_fbm(X / 54.0, Y / 54.0, octaves=4, seed=88)

    # North escarpment (meandering spurs reaching toward -280m in places)
    north_t = smoothstep(-255.0, -445.0, Y - edge_noise * 0.85)
    nw_pass = 1.0 - 0.58 * np.exp(-((X + 340.0) / 95.0) ** 2 - ((Y + 340.0) / 115.0) ** 2)
    north_ridge = north_t * nw_pass * (16.5 * ridge_detail + 2.8)

    # South + South-East curving rocky ridge (diagonal sweep instead of square corner)
    se_coord = (Y * 0.88 + X * 0.28)
    south_t = smoothstep(285.0, 485.0, se_coord + edge_noise * 0.85)
    east_wing_t = smoothstep(320.0, 485.0, X + edge_noise * 0.75) * smoothstep(-160.0, 140.0, Y)
    se_pass = 1.0 - 0.50 * np.exp(-((X - 185.0) / 85.0) ** 2 - ((Y - 400.0) / 100.0) ** 2)
    se_ridge = np.maximum(south_t, east_wing_t * 0.82) * se_pass * (15.0 * ridge_detail + 2.5)

    # Gentle outer dune frame on West and Far-East-North so horizon is never flat
    west_berm = smoothstep(-355.0, -504.0, X - edge_noise * 0.6) * (7.5 + 4.5 * ridge_detail)
    ne_berm = smoothstep(365.0, 504.0, X + edge_noise * 0.55) * smoothstep(-40.0, -340.0, Y) * (6.0 + 4.0 * ridge_detail)

    ridge_h = np.maximum(north_ridge, se_ridge)
    h += ridge_h + np.maximum(west_berm, ne_berm)
    strata = np.sin(h * 0.95) * 0.14
    ridge_blend = smoothstep(3.0, 11.0, ridge_h)
    h += strata * ridge_blend
    rock_mask = np.maximum(rock_mask, smoothstep(0.28, 0.68, ridge_h / 12.0))

    # ---- Dry Wadi Channel (stays dry above water_z=0.25m!) ----
    d_wadi, s_wadi = min_dist_to_polyline(X, Y, wadi_poly)
    wadi_half_w = 14.0 + 6.0 * (0.5 + 0.5 * fbm(X / 55.0, Y / 55.0, octaves=3, seed=131))
    wadi_noise_w = d_wadi + fbm(X / 24.0, Y / 24.0, octaves=3, seed=149) * 4.2
    wadi_t = 1.0 - smoothstep(wadi_half_w * 0.42, wadi_half_w * 1.40, wadi_noise_w)
    wadi_floor_t = 1.0 - smoothstep(wadi_half_w * 0.25, wadi_half_w * 0.85, wadi_noise_w)
    wadi_depth = 2.4 + 0.55 * (0.5 + 0.5 * fbm(X / 80.0, Y / 80.0, octaves=2, seed=177))
    h = h - wadi_t * wadi_depth
    wadi_bed_z = 0.95 + 0.22 * fbm(X / 45.0, Y / 45.0, octaves=2, seed=181)
    h = h * (1.0 - wadi_floor_t * 0.55) + wadi_bed_z * (wadi_floor_t * 0.55)

    # ---- Oasis Basin & Pond ----
    odx = (X - oasis["cx"]) / oasis["rx"]
    ody = (Y - oasis["cy"]) / oasis["ry"]
    owarp = fbm(X / 28.0, Y / 28.0, octaves=3, seed=211) * 0.18
    orad = np.sqrt(odx * odx + ody * ody) + owarp
    oasis_basin_t = 1.0 - smoothstep(0.45, 1.55, orad)
    oasis_target = oasis["bed_z"] + smoothstep(0.32, 1.15, orad) * 4.1
    h = h * (1.0 - oasis_basin_t) + oasis_target * oasis_basin_t
    oasis_damp_t = 1.0 - smoothstep(0.50, 1.18, orad)

    # ---- Flat Compound Plateau (West) ----
    c_sdf = rounded_box_sdf(X, Y, compound["cx"], compound["cy"], compound["hx"], compound["hy"], compound["r"])
    c_noise = fbm(X / 26.0, Y / 26.0, octaves=2, seed=307) * 5.0
    c_flat_t = 1.0 - smoothstep(0.0, 28.0, c_sdf + c_noise * 0.5)
    c_core_t = 1.0 - smoothstep(-6.0, 10.0, c_sdf + c_noise * 1.1)
    h = h * (1.0 - c_flat_t) + compound["z"] * c_flat_t

    # ---- Flat Refinery Pad (East) ----
    r_sdf = rounded_box_sdf(X, Y, refinery["cx"], refinery["cy"], refinery["hx"], refinery["hy"], refinery["r"])
    r_noise = fbm(X / 28.0, Y / 28.0, octaves=2, seed=313) * 5.0
    r_flat_t = 1.0 - smoothstep(0.0, 30.0, r_sdf + r_noise * 0.5)
    r_core_t = 1.0 - smoothstep(-6.0, 11.0, r_sdf + r_noise * 1.1)
    h = h * (1.0 - r_flat_t) + refinery["z"] * r_flat_t

    # ---- Dirt Roads (flatten cross-slope + gentle ford across wadi) ----
    d_main, _ = min_dist_to_polyline(X, Y, main_road_poly)
    d_oasis, _ = min_dist_to_polyline(X, Y, oasis_road_poly)
    road_w = 8.0
    road_main_t = 1.0 - smoothstep(road_w * 0.40, road_w * 1.40, d_main)
    road_oasis_t = 1.0 - smoothstep(5.5 * 0.40, 5.5 * 1.40, d_oasis)
    road_mask = np.clip(np.maximum(road_main_t, road_oasis_t), 0.0, 1.0)

    # Smooth the main road gently across the wadi ford so vehicles don't plunge steeply
    ford_t = np.exp(-((X + 24.0) / 36.0) ** 2 - ((Y - 20.0) / 28.0) ** 2)
    h = h * (1.0 - ford_t * 0.72) + 2.05 * (ford_t * 0.72)
    # Keep dunes/wadi floor safely above oasis water_z everywhere outside the oasis basin
    outside_oasis = smoothstep(0.75, 1.20, orad)
    h = np.where(outside_oasis > 0.5, np.maximum(h, oasis["water_z"] + 0.35), h)
    # Subtle wheel-track camber depression along road
    rut_groove = 0.06 * (np.exp(-((d_main - 1.9) / 0.85) ** 2) + np.exp(-((d_main + 1.9) / 0.85) ** 2))
    h -= rut_groove * smoothstep(0.0, 1.0, 1.0 - c_core_t) * smoothstep(0.0, 1.0, 1.0 - r_core_t)

    # Subtle macro micro-relief inside flat yards so they aren't sterile mirrors
    yard_micro = 0.045 * fbm(X / 16.0, Y / 16.0, octaves=2, seed=401)
    h += yard_micro * np.maximum(c_core_t, r_core_t)

    # Clamp safely into Z scale range [-26 m, +28 m]
    h = np.clip(h, -26.0, 28.0)

    # ---- Convert to uint16 PNG ----
    # world_z_m = (h16 - 32768) * (Z_SCALE / 12800.0)
    h16_float = 32768.0 + h * (12800.0 / Z_SCALE)
    h16 = np.clip(np.rint(h16_float), 0, 65535).astype(np.uint16)

    # ---- Slope stats ----
    gy, gx = np.gradient(h, 1.0)
    slope_deg = np.degrees(np.arctan(np.hypot(gx, gy)))
    playable = (np.abs(X) <= 320.0) & (np.abs(Y) <= 320.0)
    print(f"Height range (all): {h.min():.2f} m .. {h.max():.2f} m")
    print(f"Height range (playable +-320m): {h[playable].min():.2f} m .. {h[playable].max():.2f} m")
    print(f"Slope deg (playable): mean={slope_deg[playable].mean():.2f}, p95={np.percentile(slope_deg[playable], 95):.2f}, max={slope_deg[playable].max():.2f}")
    pond_area_m2 = int(np.sum(h < oasis["water_z"]))
    print(f"Oasis pond cells below {oasis['water_z']}m: {pond_area_m2} m^2")

    # ---- Masks RGBA texture (T_DesertMask.png) ----
    # R = packed dirt (compound, refinery, roads, slight edge bleed)
    # G = gravel (wadi bed + shoulders + rocky talus)
    # B = rock override (knolls + ridges)
    # A = oasis dampness / moisture around pond
    dirt_noise = 0.85 + 0.30 * fbm(X / 22.0, Y / 22.0, octaves=3, seed=501)
    packed_dirt = np.clip(np.maximum.reduce([c_core_t, r_core_t, road_mask * 0.92]) * dirt_noise, 0.0, 1.0)
    # Bleed dirt slightly beyond compound/refinery wall edges
    c_apron = (1.0 - smoothstep(0.0, 18.0, c_sdf + fbm(X / 15.0, Y / 15.0, octaves=2, seed=509) * 5.0)) * 0.72
    r_apron = (1.0 - smoothstep(0.0, 18.0, r_sdf + fbm(X / 15.0, Y / 15.0, octaves=2, seed=511) * 5.0)) * 0.68
    packed_dirt = np.clip(np.maximum.reduce([packed_dirt, c_apron, r_apron]), 0.0, 1.0)

    gravel = np.clip(
        np.maximum(
            wadi_t * (0.75 + 0.35 * fbm(X / 18.0, Y / 18.0, octaves=3, seed=521)),
            smoothstep(10.0, 22.0, slope_deg) * 0.55,
        ),
        0.0,
        1.0,
    )
    rock = np.clip(np.maximum(rock_mask, smoothstep(18.0, 32.0, slope_deg)), 0.0, 1.0)
    damp = np.clip(oasis_damp_t, 0.0, 1.0)

    mask_rgba = np.stack([packed_dirt, gravel, rock, damp], axis=-1)
    mask_u8 = np.clip(np.rint(mask_rgba * 255.0), 0, 255).astype(np.uint8)

    # Save heightmap and masks
    hm_path = os.path.join(OUT_DIR, "T_DesertStorm_Heightmap.png")
    mask_path = os.path.join(OUT_DIR, "T_DesertStorm_Mask.png")
    write_png_gray16(hm_path, h16)
    write_png_rgba8(mask_path, mask_u8)

    # Save diagnostic hillshade + feature overlay RGB preview
    sun = np.array([-0.68, 0.42, 0.60], dtype=np.float64)
    sun /= np.linalg.norm(sun)
    nx, ny, nz = -gx, -gy, np.ones_like(h)
    inv_len = 1.0 / np.sqrt(nx * nx + ny * ny + nz * nz)
    ndotl = np.clip((nx * sun[0] + ny * sun[1] + nz * sun[2]) * inv_len, 0.0, 1.0)
    shade = 0.25 + 0.85 * ndotl

    # Base preview palette matching ref frames
    col_sand = np.array([196.0, 165.0, 122.0])
    col_dirt = np.array([108.0, 92.0, 72.0])
    col_gravel = np.array([138.0, 124.0, 102.0])
    col_rock = np.array([112.0, 100.0, 82.0])
    col_damp = np.array([96.0, 84.0, 62.0])
    col_water = np.array([82.0, 98.0, 96.0])

    rgb = col_sand[None, None, :] * (1.0 - gravel[..., None]) + col_gravel[None, None, :] * gravel[..., None]
    rgb = rgb * (1.0 - packed_dirt[..., None]) + col_dirt[None, None, :] * packed_dirt[..., None]
    rgb = rgb * (1.0 - rock[..., None]) + col_rock[None, None, :] * rock[..., None]
    rgb = rgb * (1.0 - (damp * 0.6)[..., None]) + col_damp[None, None, :] * (damp * 0.6)[..., None]
    rgb *= shade[..., None]
    water_m = h < oasis["water_z"]
    rgb[water_m] = col_water
    # Subtle 100m gridlines for inspection
    grid = (np.abs((X % 100.0)) < 1.0) | (np.abs((Y % 100.0)) < 1.0)
    rgb[grid] = rgb[grid] * 0.78 + np.array([40.0, 40.0, 40.0]) * 0.22
    # Draw playable +-400m border
    bdr = ((np.abs(np.abs(X) - 400.0) < 2.0) & (np.abs(Y) <= 402.0)) | ((np.abs(np.abs(Y) - 400.0) < 2.0) & (np.abs(X) <= 402.0))
    rgb[bdr] = np.array([220.0, 90.0, 60.0])
    preview_path = os.path.join(OUT_DIR, "heightmap_preview.png")
    write_png_rgb8(preview_path, np.clip(np.rint(rgb), 0, 255).astype(np.uint8))

    # Helper to sample exact height in meters at (x, y)
    def sample_z(xm: float, ym: float) -> float:
        ix = int(np.clip(round(xm + HALF_EXTENT_M), 0, RES - 1))
        iy = int(np.clip(round(ym + HALF_EXTENT_M), 0, RES - 1))
        return float(h[iy, ix])

    layout = {
        "landscape": {
            "res": RES,
            "half_extent_m": HALF_EXTENT_M,
            "xy_scale_cm": XY_SCALE_CM,
            "z_scale": Z_SCALE,
            "location_cm": [-HALF_EXTENT_M * 100.0, -HALF_EXTENT_M * 100.0, 0.0],
        },
        "compound": {**compound, "surface_z_m": sample_z(compound["cx"], compound["cy"])},
        "refinery": {**refinery, "surface_z_m": sample_z(refinery["cx"], refinery["cy"])},
        "oasis": {**oasis, "bed_center_z_m": sample_z(oasis["cx"], oasis["cy"])},
        "knolls": [{"x": k[0], "y": k[1], "rx": k[2], "ry": k[3], "h": k[4], "z_m": sample_z(k[0], k[1])} for k in knolls],
        "wadi_pts": [[float(x), float(y), sample_z(x, y)] for x, y in wadi_ctrl],
        "main_road_pts": [[float(x), float(y), sample_z(x, y)] for x, y in main_road_ctrl],
        "main_road_dense": [[float(p[0]), float(p[1]), sample_z(float(p[0]), float(p[1]))] for p in main_road_poly[::6]],
        "oasis_road_pts": [[float(x), float(y), sample_z(x, y)] for x, y in oasis_road_ctrl],
        "oasis_road_dense": [[float(p[0]), float(p[1]), sample_z(float(p[0]), float(p[1]))] for p in oasis_road_poly[::6]],
        "heightmap_png": hm_path,
        "mask_png": mask_path,
        "preview_png": preview_path,
    }
    layout_path = os.path.join(OUT_DIR, "layout.json")
    with open(layout_path, "w", encoding="utf-8") as f:
        json.dump(layout, f, indent=2)

    print(f"Wrote {hm_path}")
    print(f"Wrote {mask_path}")
    print(f"Wrote {preview_path}")
    print(f"Wrote {layout_path}")


if __name__ == "__main__":
    main()
