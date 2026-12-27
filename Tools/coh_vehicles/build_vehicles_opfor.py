"""Build all 6 OPFOR / Irregular Desert Storm vehicles at CoH-MW3 quality (12-25k tris each):
  5. T72A         (6.67m hull / 9.53m w/ gun, 3.59m W, 2.19m turret H)
  6. T55A         (6.20m hull / 9.00m w/ gun, 3.27m W, 2.35m H)
  7. BMP1         (6.74m L, 2.94m W, 2.07m H)
  8. BTR80        (7.65m L, 2.90m W, 2.35m H)
  9. Hilux_DShK   (5.15m L, 1.92m W, 2.48m H — sun-bleached dusty white pickup)
 10. Hilux_ZU23   (5.25m L, 1.92m W, 2.78m H — faded oxide-red pickup w/ twin ZU-23-2)
"""
from __future__ import annotations

import math
import bmesh
from veh_geometry import (
    UV_DET_AMBER, UV_DET_DRUM, UV_DET_GRILLE, UV_DET_HEADLIGHT, UV_DET_LOG,
    UV_DET_STOWAGE, UV_DET_TAILLIGHT,
    add_box, add_cast_dome, add_cyl, add_decal_quad, add_extrude_xz, add_headlight, add_loft_rings,
    add_pioneer_tool_rack, add_sandbag_pillow, add_sprocket, add_tube_path, add_turret_gunner_bm,
    build_offroad_tire_bm, build_road_wheel_bm, build_track_loop_bm, finalize_part_obj,
)

OPFOR_MATS = [
    "MI_Veh_OPFOR_OliveSand",  # 0
    "MI_Veh_OPFOR_T55_Worn",   # 1
    "MI_Veh_Hilux_White",      # 2
    "MI_Veh_Hilux_RustRed",    # 3
    "MI_Veh_Gunmetal",         # 4
    "MI_Veh_TrackRubber",      # 5
    "MI_Veh_OpticsGlass",      # 6
    "MI_Veh_DetailsAtlas",     # 7
    "MI_Veh_Decals_OPFOR",     # 8
    "MI_Veh_Gunner_OPFOR",     # 9
]
M_OS, M_T55, M_WH, M_RD, M_GUN, M_TRK, M_GLS, M_DET, M_DEC, M_GNR = range(10)


# ===========================================================================
# 5. T-72A (Soviet/Iraqi Main Battle Tank — matches ref6_frontline_t72.png!)
# ===========================================================================
def build_t72a() -> dict:
    turret_piv = (0.18, 0.0, 1.32)
    gun_piv = (1.36, 0.0, 1.72)

    bm_h = bmesh.new()
    # Low sleek glacis Soviet MBT hull
    hull_xz = [
        (-3.26, 0.62), (-3.32, 1.05), (-3.15, 1.34), (1.72, 1.34),
        (3.26, 0.94), (3.30, 0.80), (2.56, 0.45), (-2.88, 0.44),
    ]
    add_extrude_xz(bm_h, hull_xz, 0.0, 2.08, mat_idx=M_OS, bevel=0.025, uv_z_max=1.5)
    # V-shaped splash guard on upper glacis
    add_box(bm_h, (2.36, 0.42, 1.24), (0.06, 0.96, 0.14), rot=(0, 0, math.radians(-24)), bevel=0.008, mat_idx=M_OS)
    add_box(bm_h, (2.36, -0.42, 1.24), (0.06, 0.96, 0.14), rot=(0, 0, math.radians(24)), bevel=0.008, mat_idx=M_OS)
    # Track fenders + ribbed rubber side skirts (one rear skirt slightly battered/missing for authenticity!)
    for s in (-1, 1):
        add_box(bm_h, (0.0, s * 1.41, 1.18), (6.50, 0.72, 0.12), bevel=0.014, mat_idx=M_OS)
        # Fuel cells & stowage boxes along fenders
        add_box(bm_h, (0.85, s * 1.46, 1.34), (1.92, 0.42, 0.24), bevel=0.015, mat_idx=M_OS)
        add_box(bm_h, (-1.15, s * 1.46, 1.34), (1.42, 0.44, 0.24), bevel=0.015, mat_idx=M_OS)
        n_sk = 4 if s == 1 else 3  # missing rear right skirt panel = battle-worn desert tank!
        for k in range(n_sk):
            xk = 2.05 - k * 1.28
            add_box(bm_h, (xk, s * 1.77, 0.88), (1.22, 0.06, 0.54), bevel=0.008, mat_idx=M_TRK, uv_box=(0.04, 0.52, 0.24, 0.62))
            add_box(bm_h, (xk, s * 1.79, 1.14), (1.22, 0.04, 0.08), bevel=0.006, mat_idx=M_OS)
        # Armored headlight housing + recessed lens
        add_headlight(bm_h, (3.02, s * 1.30, 1.24), M_OS, M_DET, M_GUN, size=(0.18, 0.18, 0.14))
        add_box(bm_h, (-3.28, s * 1.34, 1.18), (0.06, 0.14, 0.09), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Drive sprocket rear & idler front
        add_sprocket(bm_h, (-2.80, s * 1.40, 0.78), 0.34, 0.54, M_GUN, M_OS, teeth=14, side_sign=s)
        add_cyl(bm_h, (2.78, s * 1.40, 0.80), 0.32, 0.32, 0.52, segs=18, rot=(math.pi * 0.5, 0, 0), mat_idx=M_OS, bevel_caps=0.012)
        # Side skirt tactical number 412 + white Iraqi triangle
        add_decal_quad(bm_h, (2.05, s * 1.815, 0.90), (0, s, 0), (0, 0, 1), 0.52, 0.28, M_DEC, 0, 0)
        # Twin 200L external rear fuel drums (iconic Soviet tank silhouette!)
        add_cyl(bm_h, (-3.56, s * 0.62, 1.24), 0.27, 0.27, 0.84, segs=16, rot=(math.pi * 0.5, 0, 0),
                mat_idx=M_DET, uv_box=UV_DET_DRUM, cyl_uv=True)
        add_box(bm_h, (-3.32, s * 0.62, 1.06), (0.40, 0.68, 0.08), bevel=0.006, mat_idx=M_GUN)
    # Engine deck radiator grilles + left rear exhaust louver
    add_box(bm_h, (-1.95, 0.0, 1.36), (1.36, 1.68, 0.06), bevel=0.008, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_box(bm_h, (-2.38, 1.48, 1.26), (0.64, 0.28, 0.16), bevel=0.01, mat_idx=M_GUN)  # exhaust outlet
    # Unditching timber log strapped across rear deck + pioneer kit + twin glacis tow cables
    add_cyl(bm_h, (-3.14, 0.0, 0.92), 0.13, 0.13, 2.95, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_DET, uv_box=UV_DET_LOG, cyl_uv=True)
    add_pioneer_tool_rack(bm_h, 0.60, -1.48, 1.49, 0.0, M_GUN, M_DET, UV_DET_LOG)
    for s in (-1, 1):
        add_tube_path(bm_h, [(3.06, s * 0.78, 1.00), (2.25, s * 1.02, 1.24), (1.42, s * 1.26, 1.38)], 0.022, 6, M_GUN)
    # Driver hatch + center periscope
    add_cyl(bm_h, (1.68, 0.0, 1.34), 0.28, 0.28, 0.08, segs=12, mat_idx=M_OS)
    add_box(bm_h, (1.94, 0.0, 1.38), (0.10, 0.24, 0.07), bevel=0.004, mat_idx=M_GLS, local_uv=True)

    # --- TURRET (iconic T-72A low cast hemispherical "frying pan"!) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cast_dome(bm_t, (tx - 0.10, ty, tz), rx=1.36, ry=1.42, hz=0.80, segs=28, stacks=8,
                  rear_stretch=1.18, mat_idx=M_OS, uv_z_min=0.5, uv_z_max=2.3, front_cheek_flatten=0.14)
    # Turret ring collar
    add_cyl(bm_t, (tx, ty, tz + 0.02), 1.06, 1.06, 0.12, segs=22, mat_idx=M_GUN)
    # Tucha 8-tube smoke grenade launchers (iconic asymmetric arc on left turret cheek!)
    for i in range(8):
        col = i % 4
        row = i // 4
        ang = math.radians(18 + col * 10)
        add_cyl(bm_t, (tx + 0.94 - col * 0.14, ty + 1.05 + col * 0.08, tz + 0.42 + row * 0.09),
                0.042, 0.042, 0.28, segs=8, rot=(0, math.radians(60), ang), mat_idx=M_GUN)
    # Luna L-2 IR searchlight box on RIGHT cheek of mantlet!
    add_cyl(bm_t, (tx + 1.24, ty - 0.56, tz + 0.44), 0.17, 0.15, 0.22, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_t, (tx + 1.36, ty - 0.56, tz + 0.44), 0.13, 0.13, 0.03, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GLS)
    # Snorkel tube strapped across rear turret + rear stowage bin
    add_cyl(bm_t, (tx - 1.56, ty + 0.20, tz + 0.48), 0.08, 0.08, 1.55, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_OS)
    add_box(bm_t, (tx - 1.48, ty, tz + 0.26), (0.36, 1.45, 0.30), bevel=0.015, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    # Commander cupola (-Y) + NSVT 12.7mm AA MG + gunner hatch (+Y)
    add_cyl(bm_t, (tx - 0.28, ty - 0.54, tz + 0.84), 0.34, 0.32, 0.14, segs=16, mat_idx=M_OS, bevel_caps=0.012)
    add_cyl(bm_t, (tx - 0.24, ty + 0.52, tz + 0.82), 0.30, 0.30, 0.10, segs=14, mat_idx=M_OS, bevel_caps=0.01)
    add_box(bm_t, (tx - 0.10, ty - 0.54, tz + 1.06), (0.48, 0.09, 0.10), bevel=0.006, mat_idx=M_GUN)
    add_cyl(bm_t, (tx + 0.42, ty - 0.54, tz + 1.07), 0.020, 0.016, 0.68, segs=8, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    # Iraqi white triangle decals tucked flush on cast turret cheeks (no floating!)
    for s in (-1, 1):
        add_decal_quad(bm_t, (tx - 0.15, ty + s * 1.20, tz + 0.42), (0.05, s * 0.88, 0.46), (0, 0, 1), 0.34, 0.28, M_DEC, 0, 1, offset=0.025)
    # Whip antenna
    add_cyl(bm_t, (tx - 1.12, ty + 0.82, tz + 1.38), 0.015, 0.006, 1.30, segs=6, mat_idx=M_GUN)

    # --- GUN (125mm 2A46 smoothbore w/ thermal sleeve + fume extractor) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx - 0.02, gy, gz), (0.46, 0.58, 0.38), bevel=0.02, mat_idx=M_OS)
    add_cyl(bm_g, (gx + 1.56, gy, gz), 0.105, 0.092, 2.75, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_OS, bevel_caps=0.008)
    # Bore evacuator (1/3 back from muzzle)
    add_cyl(bm_g, (gx + 3.22, gy, gz), 0.142, 0.142, 0.60, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN, bevel_caps=0.022)
    add_cyl(bm_g, (gx + 4.10, gy, gz), 0.088, 0.078, 1.24, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_OS, bevel_caps=0.006)
    add_cyl(bm_g, (gx + 4.74, gy, gz), 0.084, 0.080, 0.16, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 4.82, gy, gz), 0.058, 0.058, 0.04, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)

    # --- TRACKS (6 large stamped road wheels) ---
    wheel_xs = [2.02, 1.22, 0.42, -0.38, -1.18, -1.96]
    env = [(-2.80, 0.78, 0.35), (2.78, 0.80, 0.34), (2.02, 0.40, 0.40), (-1.96, 0.40, 0.40)]
    bm_tl = build_track_loop_bm(env, 1.40, 0.58, 0.05, M_TRK, M_GUN, pad_step=0.18)
    bm_tr = build_track_loop_bm(env, -1.40, 0.58, 0.05, M_TRK, M_GUN, pad_step=0.18)
    bm_wl = build_road_wheel_bm(0.375, 0.50, M_TRK, M_OS, M_GUN, side_sign=1, segs=22)
    bm_wr = build_road_wheel_bm(0.375, 0.50, M_TRK, M_OS, M_GUN, side_sign=-1, segs=22)

    parts = [
        ("Hull", finalize_part_obj("SM_T72A_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_T72A_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_T72A_Gun", bm_g, OPFOR_MATS, gun_piv), gun_piv, "gun"),
        ("Track_L", finalize_part_obj("SM_T72A_Track_L", bm_tl, OPFOR_MATS, (0, 1.40, 0.62)), (0, 1.40, 0.62), "track_l"),
        ("Track_R", finalize_part_obj("SM_T72A_Track_R", bm_tr, OPFOR_MATS, (0, -1.40, 0.62)), (0, -1.40, 0.62), "track_r"),
        ("Wheel_L", finalize_part_obj("SM_T72A_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_l"),
        ("Wheel_R", finalize_part_obj("SM_T72A_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_r"),
    ]
    return {
        "name": "T72A",
        "faction": "OPFOR",
        "drive_type": "tracked",
        "real_dims_m": {"hull_length": 6.67, "overall_length": 9.53, "width": 3.59, "height_turret": 2.19},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.40, 0.405) for x in wheel_xs],
        "wheel_offsets_R": [(x, -1.40, 0.405) for x in wheel_xs],
        "steer_axles": [],
        "track_scroll_axis": "U",
        "parts": parts,
    }


# ===========================================================================
# 6. T-55A (Cold War MBT — 5 large road wheels w/ iconic front gap!)
# ===========================================================================
def build_t55a() -> dict:
    turret_piv = (0.12, 0.0, 1.38)
    gun_piv = (1.16, 0.0, 1.76)

    bm_h = bmesh.new()
    hull_xz = [
        (-3.04, 0.65), (-3.10, 1.12), (-2.94, 1.38), (1.72, 1.38),
        (3.04, 0.96), (3.08, 0.80), (2.36, 0.46), (-2.68, 0.45),
    ]
    add_extrude_xz(bm_h, hull_xz, 0.0, 1.98, mat_idx=M_T55, bevel=0.025, uv_z_max=1.5)
    for s in (-1, 1):
        # Curved sheet-metal fenders (no side skirts — classic exposed T-55 suspension!)
        add_box(bm_h, (0.0, s * 1.32, 1.24), (6.08, 0.64, 0.10), bevel=0.012, mat_idx=M_T55)
        add_box(bm_h, (3.00, s * 1.32, 1.12), (0.34, 0.64, 0.16), rot=(0, math.radians(38), 0), bevel=0.01, mat_idx=M_T55)
        # External fender fuel tanks + stowage boxes on right
        add_box(bm_h, (0.35, s * 1.36, 1.40), (1.60, 0.40, 0.24), bevel=0.012, mat_idx=M_T55)
        add_box(bm_h, (-1.15, s * 1.36, 1.40), (1.10, 0.40, 0.24), bevel=0.012, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        # Twin rear 200L fuel drums
        add_cyl(bm_h, (-3.32, s * 0.56, 1.26), 0.25, 0.25, 0.80, segs=16, rot=(math.pi * 0.5, 0, 0),
                mat_idx=M_DET, uv_box=UV_DET_DRUM, cyl_uv=True)
        # Armored headlight housing + recessed lens
        add_headlight(bm_h, (2.82, s * 1.14, 1.30), M_T55, M_DET, M_GUN, size=(0.16, 0.16, 0.13))
        # Rear drive sprocket + front idler
        add_sprocket(bm_h, (-2.66, s * 1.32, 0.80), 0.34, 0.54, M_GUN, M_T55, teeth=13, side_sign=s)
        add_cyl(bm_h, (2.64, s * 1.32, 0.82), 0.32, 0.32, 0.52, segs=18, rot=(math.pi * 0.5, 0, 0), mat_idx=M_T55, bevel_caps=0.012)
        add_decal_quad(bm_h, (0.35, s * 1.585, 1.40), (0, s, 0), (0, 0, 1), 0.44, 0.22, M_DEC, 1, 0)  # 107
    # Unditching log + exhaust pipe + engine louvers + pioneer kit + glacis tow cable
    add_cyl(bm_h, (-2.94, 0.0, 0.94), 0.13, 0.13, 2.75, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_DET, uv_box=UV_DET_LOG, cyl_uv=True)
    add_pioneer_tool_rack(bm_h, -0.35, -1.38, 1.54, 0.0, M_GUN, M_DET, UV_DET_LOG)
    add_tube_path(bm_h, [(2.88, 0.80, 1.04), (1.98, 1.04, 1.34), (1.02, 1.26, 1.42)], 0.022, 6, M_GUN)
    add_box(bm_h, (-1.82, 0.0, 1.40), (1.30, 1.56, 0.06), bevel=0.008, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_box(bm_h, (-1.88, 1.46, 1.36), (0.72, 0.24, 0.14), bevel=0.01, mat_idx=M_GUN)

    # --- TURRET (classic rounded egg-shaped cast T-55A dome!) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cast_dome(bm_t, (tx - 0.10, ty, tz), rx=1.24, ry=1.22, hz=0.82, segs=28, stacks=8,
                  rear_stretch=1.28, mat_idx=M_T55, uv_z_min=0.5, uv_z_max=2.4)
    add_cyl(bm_t, (tx, ty, tz + 0.02), 0.96, 0.96, 0.10, segs=20, mat_idx=M_GUN)
    # Grab handrails along sides (classic T-55 detail!)
    for s in (-1, 1):
        add_tube_path(bm_t, [(tx + 0.55, s * 1.24, tz + 0.36), (tx - 0.25, s * 1.36, tz + 0.36), (tx - 1.15, s * 1.20, tz + 0.36)], 0.018, 6, M_GUN)
        add_decal_quad(bm_t, (tx - 0.28, ty + s * 1.24, tz + 0.44), (0, s, 0), (0, 0, 1), 0.44, 0.26, M_DEC, 1, 0)
    # Commander cupola + loader hatch + DShK 12.7mm
    add_cyl(bm_t, (tx - 0.20, ty - 0.44, tz + 0.86), 0.36, 0.34, 0.16, segs=16, mat_idx=M_T55, bevel_caps=0.012)
    add_cyl(bm_t, (tx - 0.28, ty + 0.48, tz + 0.84), 0.30, 0.30, 0.12, segs=14, mat_idx=M_T55, bevel_caps=0.01)
    add_box(bm_t, (tx - 0.08, ty + 0.48, tz + 1.08), (0.46, 0.09, 0.10), bevel=0.006, mat_idx=M_GUN)
    add_cyl(bm_t, (tx + 0.40, ty + 0.48, tz + 1.09), 0.020, 0.016, 0.68, segs=8, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_t, (tx - 1.16, ty + 0.56, tz + 1.36), 0.014, 0.006, 1.28, segs=6, mat_idx=M_GUN)

    # --- GUN (100mm D-10T2S with bore evacuator RIGHT NEAR MUZZLE — instant ID!) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx - 0.02, gy, gz), (0.44, 0.54, 0.36), bevel=0.02, mat_idx=M_T55)
    add_cyl(bm_g, (gx + 1.72, gy, gz), 0.095, 0.080, 3.12, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_T55, bevel_caps=0.008)
    add_cyl(bm_g, (gx + 3.48, gy, gz), 0.132, 0.132, 0.54, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN, bevel_caps=0.022)
    add_cyl(bm_g, (gx + 3.92, gy, gz), 0.082, 0.078, 0.42, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 4.14, gy, gz), 0.052, 0.052, 0.04, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)

    # --- TRACKS (5 LARGE road wheels w/ iconic gap between wheel 1 and wheel 2!) ---
    wheel_xs = [1.98, 0.72, -0.22, -1.16, -2.06]
    env = [(-2.66, 0.80, 0.35), (2.64, 0.82, 0.34), (1.98, 0.44, 0.44), (-2.06, 0.44, 0.44)]
    bm_tl = build_track_loop_bm(env, 1.32, 0.58, 0.05, M_TRK, M_GUN, pad_step=0.18)
    bm_tr = build_track_loop_bm(env, -1.32, 0.58, 0.05, M_TRK, M_GUN, pad_step=0.18)
    bm_wl = build_road_wheel_bm(0.415, 0.50, M_TRK, M_T55, M_GUN, side_sign=1, segs=22, spoke_style="star")
    bm_wr = build_road_wheel_bm(0.415, 0.50, M_TRK, M_T55, M_GUN, side_sign=-1, segs=22, spoke_style="star")

    parts = [
        ("Hull", finalize_part_obj("SM_T55A_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_T55A_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_T55A_Gun", bm_g, OPFOR_MATS, gun_piv), gun_piv, "gun"),
        ("Track_L", finalize_part_obj("SM_T55A_Track_L", bm_tl, OPFOR_MATS, (0, 1.32, 0.65)), (0, 1.32, 0.65), "track_l"),
        ("Track_R", finalize_part_obj("SM_T55A_Track_R", bm_tr, OPFOR_MATS, (0, -1.32, 0.65)), (0, -1.32, 0.65), "track_r"),
        ("Wheel_L", finalize_part_obj("SM_T55A_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_l"),
        ("Wheel_R", finalize_part_obj("SM_T55A_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_r"),
    ]
    return {
        "name": "T55A",
        "faction": "OPFOR",
        "drive_type": "tracked",
        "real_dims_m": {"hull_length": 6.20, "overall_length": 9.00, "width": 3.27, "height_turret": 2.35},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.32, 0.445) for x in wheel_xs],
        "wheel_offsets_R": [(x, -1.32, 0.445) for x in wheel_xs],
        "steer_axles": [],
        "track_scroll_axis": "U",
        "parts": parts,
    }


# ===========================================================================
# 7. BMP-1 (Low Amphibious IFV w/ 73mm Grom + Malyutka ATGM rail)
# ===========================================================================
def build_bmp1() -> dict:
    # Real dims: L 6.74m, W 2.94m, H 2.07m
    turret_piv = (-0.55, 0.0, 1.48)
    gun_piv = (0.34, 0.0, 1.72)

    bm_h = bmesh.new()
    # Very low, sharp amphibious wedge silhouette!
    hull_xz = [
        (-3.32, 0.56), (-3.36, 1.46), (1.05, 1.46), (3.32, 0.94),
        (3.36, 0.78), (2.52, 0.42), (-2.96, 0.42),
    ]
    add_extrude_xz(bm_h, hull_xz, 0.0, 2.08, mat_idx=M_OS, bevel=0.025, uv_z_max=1.7)
    for s in (-1, 1):
        # Sloped sponson flanks & track skirts (taper down smoothly into sharp amphibious prow wedge!)
        sp_xz = [(-3.26, 0.86), (-3.22, 1.42), (1.12, 1.42), (3.18, 0.94), (3.18, 0.78), (2.40, 0.78)]
        add_extrude_xz(bm_h, sp_xz, s * 1.24, 0.46, mat_idx=M_OS, bevel=0.015, uv_z_max=1.7)
        add_box(bm_h, (-0.15, s * 1.46, 0.92), (5.50, 0.06, 0.42), bevel=0.008, mat_idx=M_OS)
        # Troop compartment firing ports along rear sides
        for fx in (-1.20, -1.85, -2.50):
            add_box(bm_h, (fx, s * 1.49, 1.24), (0.20, 0.04, 0.12), bevel=0.004, mat_idx=M_GUN)
        # Front drive sprocket & rear idler
        add_sprocket(bm_h, (2.78, s * 1.26, 0.68), 0.27, 0.30, M_GUN, M_OS, teeth=11, side_sign=s)
        add_cyl(bm_h, (-2.80, s * 1.26, 0.70), 0.25, 0.25, 0.28, segs=16, rot=(math.pi * 0.5, 0, 0), mat_idx=M_OS, bevel_caps=0.01)
        # Armored headlight housing + recessed lens
        add_headlight(bm_h, (3.08, s * 1.10, 1.04), M_OS, M_DET, M_GUN, size=(0.14, 0.16, 0.11))
        add_box(bm_h, (-3.34, s * 1.16, 1.20), (0.05, 0.14, 0.08), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Rear troop doors (twin fuel-tank doors!)
        add_box(bm_h, (-3.34, s * 0.46, 1.06), (0.08, 0.80, 0.78), bevel=0.012, mat_idx=M_T55)
        add_decal_quad(bm_h, (-1.85, s * 1.505, 0.94), (0, s, 0), (0, 0, 1), 0.48, 0.24, M_DEC, 2, 0)  # 234
    # Iconic ribbed engine deck + forward-right louver exhaust + tow cable + pioneer shovel + vision blocks
    add_box(bm_h, (1.88, -0.25, 1.32), (1.35, 1.30, 0.05), rot=(0, math.radians(12), 0), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_cyl(bm_h, (1.18, 0.58, 1.47), 0.24, 0.24, 0.08, segs=12, mat_idx=M_OS)  # driver hatch
    add_pioneer_tool_rack(bm_h, -1.15, -1.28, 1.47, 0.0, M_GUN, M_DET, UV_DET_LOG)
    add_tube_path(bm_h, [(3.06, 0.82, 1.02), (2.25, 1.02, 1.22), (1.35, 1.22, 1.42)], 0.020, 6, M_GUN)
    for vi in range(3):
        add_box(bm_h, (1.44, 0.44 + vi * 0.14, 1.50), (0.08, 0.10, 0.06), bevel=0.004, mat_idx=M_GLS, local_uv=True)

    # --- TURRET (low rounded conical rear-center turret) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cast_dome(bm_t, (tx, ty, tz), rx=0.88, ry=0.86, hz=0.52, segs=24, stacks=6,
                  rear_stretch=1.18, mat_idx=M_OS, uv_z_min=0.5, uv_z_max=2.1)
    add_cyl(bm_t, (tx, ty, tz + 0.02), 0.76, 0.76, 0.08, segs=18, mat_idx=M_GUN)
    add_cyl(bm_t, (tx - 0.16, ty + 0.24, tz + 0.54), 0.24, 0.24, 0.08, segs=12, mat_idx=M_OS)
    add_box(bm_t, (tx + 0.40, ty + 0.46, tz + 0.36), (0.20, 0.20, 0.16), bevel=0.008, mat_idx=M_GLS, local_uv=True)
    add_cyl(bm_t, (tx - 0.68, ty - 0.48, tz + 1.02), 0.013, 0.005, 1.06, segs=6, mat_idx=M_GUN)
    for s in (-1, 1):
        add_decal_quad(bm_t, (tx - 0.15, ty + s * 0.88, tz + 0.26), (0, s, 0), (0, 0, 1), 0.30, 0.24, M_DEC, 0, 1)

    # --- GUN (short stubby 73mm 2A28 Grom + Malyutka ATGM rail above!) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx, gy, gz), (0.36, 0.40, 0.28), bevel=0.015, mat_idx=M_OS)
    add_cyl(bm_g, (gx + 0.72, gy, gz), 0.068, 0.055, 1.24, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 1.38, gy, gz), 0.072, 0.078, 0.14, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    # 9M14 Malyutka (Sagger) missile + launch rail right on top of the 73mm gun!
    add_box(bm_g, (gx + 0.36, gy, gz + 0.16), (0.68, 0.06, 0.04), bevel=0.004, mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 0.46, gy, gz + 0.24), 0.058, 0.058, 0.58, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_T55)
    add_cyl(bm_g, (gx + 0.82, gy, gz + 0.24), 0.058, 0.008, 0.20, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_DET, uv_box=UV_DET_STOWAGE)

    # --- TRACKS (6 road wheels) ---
    wheel_xs = [1.98, 1.18, 0.38, -0.42, -1.22, -2.00]
    env = [(-2.80, 0.70, 0.27), (2.78, 0.68, 0.29), (1.98, 0.30, 0.30), (-2.00, 0.30, 0.30)]
    bm_tl = build_track_loop_bm(env, 1.26, 0.30, 0.045, M_TRK, M_GUN, pad_step=0.16)
    bm_tr = build_track_loop_bm(env, -1.26, 0.30, 0.045, M_TRK, M_GUN, pad_step=0.16)
    bm_wl = build_road_wheel_bm(0.275, 0.26, M_TRK, M_OS, M_GUN, side_sign=1, segs=18)
    bm_wr = build_road_wheel_bm(0.275, 0.26, M_TRK, M_OS, M_GUN, side_sign=-1, segs=18)

    parts = [
        ("Hull", finalize_part_obj("SM_BMP1_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_BMP1_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_BMP1_Gun", bm_g, OPFOR_MATS, gun_piv), gun_piv, "gun"),
        ("Track_L", finalize_part_obj("SM_BMP1_Track_L", bm_tl, OPFOR_MATS, (0, 1.26, 0.50)), (0, 1.26, 0.50), "track_l"),
        ("Track_R", finalize_part_obj("SM_BMP1_Track_R", bm_tr, OPFOR_MATS, (0, -1.26, 0.50)), (0, -1.26, 0.50), "track_r"),
        ("Wheel_L", finalize_part_obj("SM_BMP1_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_l"),
        ("Wheel_R", finalize_part_obj("SM_BMP1_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_r"),
    ]
    return {
        "name": "BMP1",
        "faction": "OPFOR",
        "drive_type": "tracked",
        "real_dims_m": {"hull_length": 6.74, "overall_length": 6.74, "width": 2.94, "height_turret": 2.07},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.26, 0.305) for x in wheel_xs],
        "wheel_offsets_R": [(x, -1.26, 0.305) for x in wheel_xs],
        "steer_axles": [],
        "track_scroll_axis": "U",
        "parts": parts,
    }


# ===========================================================================
# 8. BTR-80 (8x8 Soviet APC — wide gap between axles 2 & 3!)
# ===========================================================================
def build_btr80() -> dict:
    # Real dims: L 7.65m (+3.82..-3.82), W 2.90m (+1.45..-1.45), H 2.35m (turret top)
    turret_piv = (1.18, 0.0, 1.82)
    gun_piv = (1.68, 0.0, 2.08)
    axles_x = [2.28, 0.88, -0.82, -2.18]
    wheel_r = 0.52

    bm_h = bmesh.new()
    # Boat-shaped iconic BTR-80 faceted hull (sharp sloped prow + side clam-shell troop doors!)
    r_bot = [
        (3.74, -0.85, 0.96), (3.74, 0.85, 0.96), (2.78, 1.05, 0.50), (-3.15, 1.05, 0.50),
        (-3.68, 0.92, 0.82), (-3.68, -0.92, 0.82), (-3.15, -1.05, 0.50), (2.78, -1.05, 0.50),
    ]
    r_mid = [
        (3.80, -1.16, 1.24), (3.80, 1.16, 1.24), (2.82, 1.44, 1.22), (-3.32, 1.44, 1.22),
        (-3.76, 1.24, 1.22), (-3.76, -1.24, 1.22), (-3.32, -1.44, 1.22), (2.82, -1.44, 1.22),
    ]
    r_top = [
        (2.42, -1.02, 1.82), (2.42, 1.02, 1.82), (1.32, 1.14, 1.84), (-3.22, 1.14, 1.82),
        (-3.60, 1.00, 1.72), (-3.60, -1.00, 1.72), (-3.22, -1.14, 1.82), (1.32, -1.14, 1.84),
    ]
    add_loft_rings(bm_h, [r_bot, r_mid, r_top], mat_idx=M_OS, cap_start=True, cap_end=True, uv_z_max=2.1)
    # Trim vane + armored front windshield shutters + headlights
    for s in (-1, 1):
        add_box(bm_h, (2.72, s * 0.44, 1.62), (0.08, 0.54, 0.34), rot=(0, math.radians(-42), 0), bevel=0.008, mat_idx=M_OS)
        add_box(bm_h, (2.62, s * 0.44, 1.56), (0.04, 0.40, 0.16), rot=(0, math.radians(-42), 0), bevel=0.004, mat_idx=M_GLS, local_uv=True)
        add_headlight(bm_h, (3.58, s * 1.12, 1.32), M_OS, M_DET, M_GUN, size=(0.16, 0.18, 0.12))
        add_box(bm_h, (-3.68, s * 1.12, 1.34), (0.05, 0.16, 0.10), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Signature split side troop doors between axles 2 and 3!
        add_box(bm_h, (0.03, s * 1.34, 1.44), (0.86, 0.08, 0.56), rot=(s * math.radians(-22), 0, 0), bevel=0.01, mat_idx=M_T55)
        add_box(bm_h, (0.03, s * 1.36, 0.96), (0.86, 0.08, 0.40), bevel=0.008, mat_idx=M_T55)
        # Twin angled rear engine exhaust pipes (distinctive BTR-80 silhouette!)
        add_tube_path(bm_h, [(-1.95, s * 1.36, 1.40), (-3.15, s * 1.38, 1.42), (-3.45, s * 1.42, 1.52)], 0.055, 8, M_GUN)
        # Axle struts
        for ax in axles_x:
            add_cyl(bm_h, (ax, s * 1.05, wheel_r), 0.11, 0.11, 0.46, segs=8, rot=(math.pi * 0.5, 0, 0), mat_idx=M_GUN)
        # Side decals 318 + white chevron
        add_decal_quad(bm_h, (0.04, s * 1.40, 1.46), (0, s, 0), (0, 0, 1), 0.54, 0.28, M_DEC, 3, 0)
        add_decal_quad(bm_h, (-1.45, s * 1.36, 1.48), (0, s, 0), (0, 0, 1), 0.38, 0.28, M_DEC, 0, 1)
    # Rear engine deck louvers + waterjet hatch + pioneer shovel + upper roof grab rails + commander hatch
    add_box(bm_h, (-2.28, 0.0, 1.84), (1.72, 1.65, 0.06), bevel=0.008, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_box(bm_h, (-3.68, 0.0, 1.12), (0.14, 0.90, 0.40), bevel=0.01, mat_idx=M_GUN)
    add_pioneer_tool_rack(bm_h, -0.82, 1.22, 1.68, 0.0, M_GUN, M_DET, UV_DET_LOG)
    for s in (-1, 1):
        add_tube_path(bm_h, [(0.35, s * 1.02, 1.90), (-1.20, s * 1.02, 1.90)], 0.016, 6, M_GUN)
        add_cyl(bm_h, (2.25, s * 0.42, 1.83), 0.24, 0.24, 0.08, segs=12, mat_idx=M_OS)

    # --- TURRET (small forward conical BPU-1 turret) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cyl(bm_t, (tx, ty, tz + 0.26), 0.68, 0.48, 0.50, segs=18, mat_idx=M_OS, bevel_caps=0.015)
    add_cyl(bm_t, (tx, ty, tz + 0.02), 0.72, 0.72, 0.08, segs=18, mat_idx=M_GUN)
    # Rear 6 smoke dischargers
    for k in range(3):
        for s in (-1, 1):
            add_cyl(bm_t, (tx - 0.56, ty + s * (0.14 + k * 0.12), tz + 0.34),
                    0.036, 0.036, 0.22, segs=8, rot=(0, math.radians(-58), 0), mat_idx=M_GUN)
    add_cyl(bm_t, (tx - 0.50, ty - 0.36, tz + 0.96), 0.013, 0.005, 1.02, segs=6, mat_idx=M_GUN)

    # --- GUN (14.5mm KPVT long heavy MG + coax 7.62mm) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx - 0.08, gy, gz), (0.34, 0.32, 0.24), bevel=0.012, mat_idx=M_OS)
    add_cyl(bm_g, (gx + 0.32, gy, gz), 0.042, 0.036, 0.56, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 0.88, gy, gz), 0.022, 0.018, 0.64, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 0.36, gy - 0.14, gz), 0.014, 0.012, 0.50, segs=6, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)

    # --- WHEELS (8x8 huge black tires w/ deeply recessed steel rims, front 2 axles steer) ---
    bm_wl = build_offroad_tire_bm(wheel_r, 0.34, M_TRK, M_GUN, M_GUN, side_sign=1, segs=22, lugs=16)
    bm_wr = build_offroad_tire_bm(wheel_r, 0.34, M_TRK, M_GUN, M_GUN, side_sign=-1, segs=22, lugs=16)

    parts = [
        ("Hull", finalize_part_obj("SM_BTR80_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_BTR80_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_BTR80_Gun", bm_g, OPFOR_MATS, gun_piv), gun_piv, "gun"),
        ("Wheel_L", finalize_part_obj("SM_BTR80_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_l"),
        ("Wheel_R", finalize_part_obj("SM_BTR80_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_r"),
    ]
    return {
        "name": "BTR80",
        "faction": "OPFOR",
        "drive_type": "wheeled_8x8",
        "real_dims_m": {"hull_length": 7.65, "overall_length": 7.65, "width": 2.90, "height_turret": 2.35},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.24, wheel_r) for x in axles_x],
        "wheel_offsets_R": [(x, -1.24, wheel_r) for x in axles_x],
        "steer_axles": [0, 1],
        "track_scroll_axis": None,
        "parts": parts,
    }


# ===========================================================================
# Shared Toyota Hilux 90s Pickup Hull Builder (double-cab for DShK & single/double for ZU-23)
# ===========================================================================
def _build_hilux_hull_bm(body_mat: int, single_cab: bool = False) -> bmesh.types.BMesh:
    bm = bmesh.new()
    wheel_r = 0.39
    axles_x = [1.56, -1.48]

    # Ladder chassis rails & diffs underneath (real 4x4 clearance!)
    for s in (-1, 1):
        add_box(bm, (0.0, s * 0.44, 0.50), (4.86, 0.14, 0.16), bevel=0.008, mat_idx=M_GUN)
    for ax in axles_x:
        add_cyl(bm, (ax, 0.0, wheel_r), 0.065, 0.065, 1.56, segs=8, rot=(math.pi * 0.5, 0, 0), mat_idx=M_GUN)
        add_cyl(bm, (ax, 0.0, wheel_r), 0.14, 0.14, 0.24, segs=10, mat_idx=M_GUN)

    # Hood + front fenders (boxy iconic 1990s Toyota Hilux!)
    add_box(bm, (1.76, 0.0, 0.94), (1.42, 1.72, 0.46), rot=(0, math.radians(2.8), 0), bevel=0.032, mat_idx=body_mat, uv_z_max=1.85)
    # Cab (double cab for DShK, single cab for ZU-23-2 to fit big gun in bed!)
    if single_cab:
        cab_x0, cab_x1 = 0.08, 1.12
    else:
        cab_x0, cab_x1 = -0.68, 1.12
    cx = (cab_x0 + cab_x1) * 0.5
    cl = cab_x1 - cab_x0
    add_box(bm, (cx, 0.0, 0.92), (cl, 1.74, 0.54), bevel=0.025, mat_idx=body_mat, uv_z_max=1.85)
    # Upper greenhouse (pillars + roof + recessed glass!)
    add_box(bm, (cx - 0.10, 0.0, 1.72), (cl - 0.26, 1.56, 0.10), bevel=0.025, mat_idx=body_mat, uv_z_max=1.85)
    # Sloped windshield + glass
    add_box(bm, (1.02, 0.0, 1.44), (0.06, 1.50, 0.52), rot=(0, math.radians(-28), 0), bevel=0.008, mat_idx=M_GLS, local_uv=True)
    # Rear cab window
    add_box(bm, (cab_x0 + 0.03, 0.0, 1.44), (0.06, 1.46, 0.42), bevel=0.008, mat_idx=M_GLS, local_uv=True)
    # A/B/C pillars & side windows
    for s in (-1, 1):
        add_box(bm, (cx - 0.04, s * 0.78, 1.44), (cl - 0.34, 0.06, 0.44), bevel=0.006, mat_idx=M_GLS, local_uv=True)
        add_tube_path(bm, [(1.12, s * 0.82, 1.18), (0.86, s * 0.76, 1.72)], 0.038, 6, body_mat)
        add_tube_path(bm, [(cab_x0 + 0.04, s * 0.82, 1.18), (cab_x0 + 0.08, s * 0.76, 1.72)], 0.045, 6, body_mat)
        if not single_cab:
            add_tube_path(bm, [(0.22, s * 0.82, 1.18), (0.20, s * 0.76, 1.72)], 0.036, 6, body_mat)
        # Side mirrors
        add_box(bm, (0.98, s * 0.96, 1.32), (0.07, 0.16, 0.18), bevel=0.008, mat_idx=M_GUN)
        # Flared wheel arch fenders (front & rear, tucked close over tires)
        for ax in axles_x:
            add_box(bm, (ax, s * 0.85, 0.84), (0.86, 0.12, 0.14), bevel=0.018, mat_idx=M_GUN)
        # Door handles
        add_box(bm, (0.38, s * 0.89, 1.04), (0.12, 0.03, 0.04), bevel=0.003, mat_idx=M_GUN)
        if not single_cab:
            add_box(bm, (-0.36, s * 0.89, 1.04), (0.12, 0.03, 0.04), bevel=0.003, mat_idx=M_GUN)
        # Square headlights + amber corner lights + rear taillights
        add_box(bm, (2.48, s * 0.62, 0.96), (0.05, 0.26, 0.16), bevel=0.005, mat_idx=M_DET, uv_box=UV_DET_HEADLIGHT)
        add_box(bm, (2.47, s * 0.80, 0.96), (0.05, 0.10, 0.16), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_AMBER)
        add_box(bm, (-2.50, s * 0.82, 0.96), (0.05, 0.12, 0.22), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
    # Slatted black radiator grille + welded bullbar + front bumper
    add_box(bm, (2.46, 0.0, 0.96), (0.06, 0.98, 0.26), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_box(bm, (2.52, 0.0, 0.68), (0.16, 1.82, 0.20), bevel=0.014, mat_idx=M_GUN)
    add_tube_path(bm, [(2.58, -0.78, 0.72), (2.62, -0.72, 1.14), (2.62, 0.72, 1.14), (2.58, 0.78, 0.72)], 0.028, 8, M_GUN)
    add_box(bm, (-2.52, 0.0, 0.66), (0.14, 1.78, 0.18), bevel=0.012, mat_idx=M_GUN)

    # Rear cargo bed
    bed_x0 = -2.48
    bed_x1 = cab_x0 - 0.04
    bx = (bed_x0 + bed_x1) * 0.5
    bl = bed_x1 - bed_x0
    add_box(bm, (bx, 0.0, 0.72), (bl, 1.76, 0.10), bevel=0.01, mat_idx=M_GUN)  # steel bed floor
    if single_cab:
        # Flatbed drop-side steel rails for ZU-23-2 clearance + ammo storage
        for s in (-1, 1):
            add_box(bm, (bx, s * 0.85, 0.92), (bl, 0.08, 0.30), bevel=0.008, mat_idx=body_mat, uv_z_max=1.85)
        add_box(bm, (bed_x0 + 0.04, 0.0, 0.88), (0.07, 1.74, 0.24), bevel=0.008, mat_idx=body_mat)
        # Heavy steel mounting plate & outrigger X-frame bolted to flatbed + sandbags + ammo cans + rolled tarp!
        add_cyl(bm, (-1.28, 0.0, 0.80), 0.78, 0.78, 0.08, segs=16, mat_idx=M_GUN)
        add_box(bm, (-0.36, 0.58, 0.94), (0.42, 0.38, 0.34), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        add_box(bm, (-0.36, -0.58, 0.94), (0.42, 0.38, 0.34), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        add_sandbag_pillow(bm, (-0.28, 0.0, 0.86), (0.42, 0.62, 0.17), mat_idx=M_T55)
        add_sandbag_pillow(bm, (-2.12, 0.44, 0.86), (0.42, 0.56, 0.16), rot=(0, 0, 0.12), mat_idx=M_T55)
        add_sandbag_pillow(bm, (-2.12, -0.42, 0.86), (0.42, 0.56, 0.16), rot=(0, 0, -0.10), mat_idx=M_T55)
        add_cyl(bm, (-0.32, 0.0, 1.06), 0.14, 0.14, 0.98, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_OS, bevel_caps=0.01)  # rolled canvas tarp!
        add_box(bm, (-2.14, 0.0, 1.06), (0.34, 0.44, 0.24), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    else:
        # Double-cab cargo bed walls + tubular rollbar + spare wheel + jerry cans!
        for s in (-1, 1):
            add_box(bm, (bx, s * 0.84, 1.00), (bl, 0.10, 0.46), bevel=0.012, mat_idx=body_mat, uv_z_max=1.85)
        add_box(bm, (bed_x0 + 0.05, 0.0, 1.00), (0.08, 1.72, 0.44), bevel=0.01, mat_idx=body_mat)
        # Tubular roll bar behind cab
        add_tube_path(bm, [(bed_x1 - 0.10, -0.76, 1.22), (bed_x1 - 0.10, -0.72, 1.78), (bed_x1 - 0.10, 0.72, 1.78), (bed_x1 - 0.10, 0.76, 1.22)], 0.032, 8, M_GUN)
        # Tripod pedestal inside bed
        add_cyl(bm, (-1.56, 0.0, 1.22), 0.065, 0.055, 0.94, segs=10, mat_idx=M_GUN)
        for a_deg in (0, 120, 240):
            a = math.radians(a_deg)
            add_tube_path(bm, [(-1.56, 0.0, 1.48), (-1.56 + math.cos(a) * 0.56, math.sin(a) * 0.56, 0.76)], 0.024, 6, M_GUN)
        # Spare tire, jerry cans, plump sandbags, extra ammo cans & rolled canvas tarp in bed!
        add_cyl(bm, (-2.22, -0.44, 0.96), 0.34, 0.34, 0.22, segs=14, mat_idx=M_TRK, uv_box=(0.0, 0.50, 0.25, 0.62), cyl_uv=True)
        add_box(bm, (-1.10, 0.58, 0.96), (0.34, 0.20, 0.42), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        add_box(bm, (-1.10, -0.58, 0.96), (0.38, 0.24, 0.34), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        add_sandbag_pillow(bm, (-2.12, 0.38, 0.88), (0.48, 0.58, 0.16), rot=(0, 0, -0.08), mat_idx=M_T55)
        add_sandbag_pillow(bm, (-2.12, 0.38, 1.04), (0.46, 0.54, 0.15), rot=(0, 0, 0.14), mat_idx=M_T55)
        add_sandbag_pillow(bm, (-1.12, 0.0, 0.87), (0.48, 0.64, 0.15), mat_idx=M_T55)
        add_box(bm, (-1.70, 0.58, 0.92), (0.36, 0.28, 0.26), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        add_cyl(bm, (-0.98, 0.0, 1.07), 0.14, 0.14, 1.08, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_OS, bevel_caps=0.01)  # rolled tarp!
    return bm


# ===========================================================================
# 9. HILUX TECHNICAL — DShK 12.7mm HMG (dusty white pickup)
# ===========================================================================
def build_hilux_dshk() -> dict:
    turret_piv = (-1.56, 0.0, 1.72)
    gun_piv = (-1.42, 0.0, 1.98)
    axles_x = [1.56, -1.48]
    wheel_r = 0.39

    bm_h = _build_hilux_hull_bm(M_WH, single_cab=False)
    for s in (-1, 1):
        add_decal_quad(bm_h, (0.20, s * 0.885, 0.94), (0, s, 0), (0, 0, 1), 0.36, 0.26, M_DEC, 1, 1)  # Brigade stripe

    # --- TURRET (swivel yoke + curved DShK gun shield) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cyl(bm_t, (tx, ty, tz + 0.04), 0.08, 0.08, 0.14, segs=10, mat_idx=M_GUN)
    add_box(bm_t, (tx, ty, tz + 0.16), (0.14, 0.24, 0.20), bevel=0.008, mat_idx=M_GUN)
    # Angled V-shaped curved gun shield protecting gunner from front
    add_box(bm_t, (tx + 0.22, ty - 0.16, tz + 0.30), (0.03, 0.30, 0.42), rot=(0, math.radians(-10), math.radians(-16)), bevel=0.005, mat_idx=M_OS)
    add_box(bm_t, (tx + 0.22, ty + 0.16, tz + 0.30), (0.03, 0.30, 0.42), rot=(0, math.radians(-10), math.radians(16)), bevel=0.005, mat_idx=M_OS)
    # Standing OPFOR Technical Gunner in the pickup bed behind DShK (wrapped checkered keffiyeh + chest rig!)
    # Rotates cleanly with DShK turret! (bed floor top is Z=0.77, DShK spade grips at gun_piv + (-0.34, +-0.11, -0.02))
    add_turret_gunner_bm(
        bm_t,
        hip_pos=(tx - 0.46, ty, 1.54),
        grip_l=(gun_piv[0] - 0.34, gun_piv[1] + 0.11, gun_piv[2] - 0.02),
        grip_r=(gun_piv[0] - 0.34, gun_piv[1] - 0.11, gun_piv[2] - 0.02),
        style="opfor",
        gunner_mat_idx=M_GNR,
        gear_mat_idx=M_DET,
        dark_mat_idx=M_GUN,
        glass_mat_idx=M_GLS,
        standing_z_floor=0.77,
        lean_fwd_deg=12.0,
    )

    # --- GUN (DShK 12.7mm HMG w/ finned barrel, boxy muzzle brake & ammo drum!) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx, gy, gz), (0.52, 0.13, 0.15), bevel=0.008, mat_idx=M_GUN)
    # Finned heavy barrel + cooling ribs
    add_cyl(bm_g, (gx + 0.72, gy, gz + 0.02), 0.028, 0.024, 1.08, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    for fi in range(8):
        add_cyl(bm_g, (gx + 0.30 + fi * 0.06, gy, gz + 0.02), 0.040, 0.040, 0.022, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    # Iconic boxy DShK muzzle brake!
    add_box(bm_g, (gx + 1.28, gy, gz + 0.02), (0.14, 0.08, 0.09), bevel=0.006, mat_idx=M_GUN)
    # Side ammo box + butterfly spade grips
    add_box(bm_g, (gx + 0.02, gy + 0.22, gz - 0.02), (0.28, 0.16, 0.20), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    add_box(bm_g, (gx - 0.34, gy, gz - 0.02), (0.08, 0.22, 0.14), bevel=0.005, mat_idx=M_GUN)

    bm_wl = build_offroad_tire_bm(wheel_r, 0.26, M_TRK, M_GUN, M_GUN, side_sign=1, segs=26, lugs=22)
    bm_wr = build_offroad_tire_bm(wheel_r, 0.26, M_TRK, M_GUN, M_GUN, side_sign=-1, segs=26, lugs=22)

    parts = [
        ("Hull", finalize_part_obj("SM_Hilux_DShK_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_Hilux_DShK_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_Hilux_DShK_Gun", bm_g, OPFOR_MATS, gun_piv), gun_piv, "gun"),
        ("Wheel_L", finalize_part_obj("SM_Hilux_DShK_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_l"),
        ("Wheel_R", finalize_part_obj("SM_Hilux_DShK_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_r"),
    ]
    return {
        "name": "Hilux_DShK",
        "faction": "OPFOR",
        "drive_type": "wheeled_4x4",
        "real_dims_m": {"hull_length": 5.15, "overall_length": 5.15, "width": 1.92, "height_turret": 2.48},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 0.78, wheel_r) for x in axles_x],
        "wheel_offsets_R": [(x, -0.78, wheel_r) for x in axles_x],
        "steer_axles": [0],
        "track_scroll_axis": None,
        "parts": parts,
    }


# ===========================================================================
# 10. HILUX TECHNICAL — ZU-23-2 Twin 23mm AA (faded oxide-red pickup!)
# ===========================================================================
def build_hilux_zu23() -> dict:
    turret_piv = (-1.28, 0.0, 0.86)
    gun_piv = (-1.20, 0.0, 1.74)
    axles_x = [1.56, -1.48]
    wheel_r = 0.39

    bm_h = _build_hilux_hull_bm(M_RD, single_cab=True)
    for s in (-1, 1):
        add_decal_quad(bm_h, (0.60, s * 0.885, 0.94), (0, s, 0), (0, 0, 1), 0.34, 0.24, M_DEC, 3, 1)  # OPFOR star badge

    # --- TURRET (ZU-23-2 traversing carriage, gunner seat, handwheels, sight pedestal) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cyl(bm_t, (tx, ty, tz + 0.08), 0.62, 0.56, 0.16, segs=16, mat_idx=M_OS)
    # Twin cast cheek trunnion arms sweeping up to gun pivot!
    for s in (-1, 1):
        add_box(bm_t, (tx + 0.08, ty + s * 0.36, tz + 0.48), (0.34, 0.12, 0.84), rot=(0, math.radians(-8), 0), bevel=0.012, mat_idx=M_OS)
        # Handwheels
        add_cyl(bm_t, (tx - 0.12, ty + s * 0.48, tz + 0.58), 0.12, 0.12, 0.04, segs=12, rot=(math.pi * 0.5, 0, 0), mat_idx=M_GUN)
    # Gunner seat behind carriage + back rail + footplate
    add_box(bm_t, (tx - 0.60, ty, tz + 0.40), (0.38, 0.40, 0.08), bevel=0.01, mat_idx=M_TRK, uv_box=(0.04, 0.52, 0.22, 0.62))
    add_box(bm_t, (tx - 0.78, ty, tz + 0.60), (0.08, 0.36, 0.34), bevel=0.01, mat_idx=M_TRK, uv_box=(0.04, 0.52, 0.22, 0.62))
    add_tube_path(bm_t, [(tx - 0.12, ty, tz + 0.16), (tx - 0.58, ty, tz + 0.16), (tx - 0.60, ty, tz + 0.38)], 0.032, 6, M_GUN)
    # Seated OPFOR ZU-23-2 Gunner gripping twin traverse/elevation handwheels!
    add_turret_gunner_bm(
        bm_t,
        hip_pos=(tx - 0.58, ty, tz + 0.48),
        grip_l=(tx - 0.14, ty + 0.46, tz + 0.58),
        grip_r=(tx - 0.14, ty - 0.46, tz + 0.58),
        style="opfor",
        gunner_mat_idx=M_GNR,
        gear_mat_idx=M_DET,
        dark_mat_idx=M_GUN,
        glass_mat_idx=M_GLS,
        seated_foot_x=tx - 0.22,
        seated_foot_z=tz + 0.15,
        lean_fwd_deg=14.0,
    )

    # --- GUN (Twin 23mm 2A14 barrels w/ conical flash hiders, twin ammo cans & AA ring sight!) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    # Center cradle
    add_box(bm_g, (gx, gy, gz), (0.58, 0.56, 0.24), bevel=0.012, mat_idx=M_OS)
    for s in (-1, 1):
        # Twin 23mm receiver + long slender barrel + conical flash hider!
        add_box(bm_g, (gx + 0.08, ty + s * 0.18, gz + 0.04), (0.76, 0.14, 0.18), bevel=0.008, mat_idx=M_GUN)
        add_cyl(bm_g, (gx + 1.08, ty + s * 0.18, gz + 0.04), 0.036, 0.025, 1.48, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
        add_cyl(bm_g, (gx + 1.88, ty + s * 0.18, gz + 0.04), 0.026, 0.048, 0.22, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # conical flash suppressor!
        # Iconic twin side ammo drum/box cans flanking the cradle
        add_box(bm_g, (gx + 0.02, ty + s * 0.50, gz + 0.06), (0.44, 0.28, 0.32), bevel=0.012, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    # Hollow iron AA ring sight on left bracket (closed circular tube — NOT a solid disc!)
    add_tube_path(bm_g, [(gx + 0.10, ty + 0.32, gz + 0.14), (gx + 0.10, ty + 0.36, gz + 0.42)], 0.015, 6, M_GUN)
    ring_pts = [(gx + 0.10, ty + 0.36 + math.cos(2.0 * math.pi * k / 16) * 0.11, gz + 0.53 + math.sin(2.0 * math.pi * k / 16) * 0.11) for k in range(16)]
    add_tube_path(bm_g, ring_pts, 0.011, 6, M_GUN, closed=True)

    bm_wl = build_offroad_tire_bm(wheel_r, 0.26, M_TRK, M_GUN, M_GUN, side_sign=1, segs=26, lugs=22)
    bm_wr = build_offroad_tire_bm(wheel_r, 0.26, M_TRK, M_GUN, M_GUN, side_sign=-1, segs=26, lugs=22)

    # Slight default AA elevation (-16 deg pitch around Y tilts barrels UP in +X fwd!)
    gun_obj = finalize_part_obj("SM_Hilux_ZU23_Gun", bm_g, OPFOR_MATS, gun_piv)
    gun_obj.rotation_euler = (0.0, math.radians(-16.0), 0.0)

    parts = [
        ("Hull", finalize_part_obj("SM_Hilux_ZU23_Hull", bm_h, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_Hilux_ZU23_Turret", bm_t, OPFOR_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", gun_obj, gun_piv, "gun"),
        ("Wheel_L", finalize_part_obj("SM_Hilux_ZU23_Wheel_L", bm_wl, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_l"),
        ("Wheel_R", finalize_part_obj("SM_Hilux_ZU23_Wheel_R", bm_wr, OPFOR_MATS, (0, 0, 0)), (0, 0, 0), "wheel_r"),
    ]
    return {
        "name": "Hilux_ZU23",
        "faction": "OPFOR",
        "drive_type": "wheeled_4x4",
        "real_dims_m": {"hull_length": 5.25, "overall_length": 5.25, "width": 1.92, "height_turret": 2.78},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 0.78, wheel_r) for x in axles_x],
        "wheel_offsets_R": [(x, -0.78, wheel_r) for x in axles_x],
        "steer_axles": [0],
        "track_scroll_axis": None,
        "parts": parts,
    }
