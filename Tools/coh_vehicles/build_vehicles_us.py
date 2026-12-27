"""Build all 4 US/Coalition Desert Storm vehicles at CoH-MW3 quality (12-25k tris each):
  1. M1A2_Abrams   (7.93m hull / 9.77m w/ gun, 3.66m W, 2.44m turret H)
  2. M2A3_Bradley  (6.55m L, 3.60m W, 2.98m H)
  3. LAV25         (6.39m L, 2.50m W, 2.69m H)
  4. M1151_Humvee  (4.93m L, 2.31m W, 2.58m H w/ OGPK + M2HB)

Every vehicle returns dict:
  { "name", "faction", "real_dims_m", "drive_type", "parts": [...],
    "turret_offset_m", "gun_offset_m", "wheel_offsets_L", "wheel_offsets_R", "steer_axles" }
"""
from __future__ import annotations

import math
import bmesh
from veh_geometry import (
    UV_DET_AMBER, UV_DET_HEADLIGHT, UV_DET_GRILLE, UV_DET_LOG, UV_DET_STOWAGE, UV_DET_TAILLIGHT,
    add_box, add_cyl, add_decal_quad, add_extrude_xz, add_headlight, add_loft_rings,
    add_pioneer_tool_rack, add_sandbag_pillow, add_sprocket, add_tube_path, add_turret_gunner_bm,
    build_offroad_tire_bm, build_road_wheel_bm, build_track_loop_bm, finalize_part_obj,
)

# Shared US material palette
US_MATS = [
    "MI_Veh_US_CARC_Tan",    # 0
    "MI_Veh_US_CARC_Trim",   # 1
    "MI_Veh_Gunmetal",       # 2
    "MI_Veh_TrackRubber",    # 3
    "MI_Veh_OpticsGlass",    # 4
    "MI_Veh_DetailsAtlas",   # 5
    "MI_Veh_Decals_US",      # 6
    "MI_Veh_Gunner_US",      # 7
]
M_TAN, M_TRIM, M_GUN, M_TRK, M_GLS, M_DET, M_DEC, M_GNR = 0, 1, 2, 3, 4, 5, 6, 7


# ===========================================================================
# 1. M1A2 ABRAMS (Main Battle Tank)
# ===========================================================================
def build_m1a2_abrams() -> dict:
    # Real dims: hull 7.93m (+3.96..-3.96), width 3.66m (+1.83..-1.83), deck 1.48m, turret roof 2.40m
    turret_piv = (0.28, 0.0, 1.48)
    gun_piv = (1.62, 0.0, 1.92)  # relative to world (relative to turret: 1.34, 0, 0.44)

    # --- HULL ---
    bm_h = bmesh.new()
    # Lower hull tub (between tracks, ground clearance 0.43m)
    hull_xz = [
        (-3.88, 0.56), (-3.96, 1.05), (-3.85, 1.50), (2.75, 1.50),
        (3.92, 1.12), (3.96, 0.96), (3.18, 0.45), (-3.45, 0.43),
    ]
    add_extrude_xz(bm_h, hull_xz, 0.0, 2.22, mat_idx=M_TAN, bevel=0.025, uv_z_max=1.6)
    # Upper glacis armor wedge & driver brow
    add_box(bm_h, (2.60, 0.0, 1.35), (2.40, 3.52, 0.24), rot=(0, math.radians(11.5), 0), bevel=0.025, mat_idx=M_TAN, uv_z_max=1.6)
    # Sponson overhangs left & right over track tops
    for s in (-1, 1):
        sp_xz = [(-3.90, 1.08), (-3.82, 1.48), (3.15, 1.48), (3.92, 1.14), (3.85, 1.02)]
        add_extrude_xz(bm_h, sp_xz, s * 1.44, 0.78, mat_idx=M_TAN, bevel=0.018, uv_z_max=1.6)
        # Heavy 7-panel composite ballistic side skirts (signature Abrams silhouette!)
        for k in range(7):
            xk = 2.65 - k * 0.96
            sk_h = 0.62 if k < 6 else 0.54
            sk_z = 1.02 if k < 6 else 1.06
            add_box(bm_h, (xk, s * 1.80, sk_z), (0.91, 0.09, sk_h), bevel=0.012, mat_idx=M_TAN, uv_z_max=1.6)
            # Skirt hinge brackets + lower bolt line
            add_box(bm_h, (xk, s * 1.835, sk_z + sk_h * 0.44), (0.28, 0.04, 0.05), bevel=0.005, mat_idx=M_TRIM)
        # Front rubber/steel fender flap + angled headlight brush guard
        add_box(bm_h, (3.58, s * 1.48, 1.12), (0.72, 0.68, 0.06), rot=(0, math.radians(26), 0), bevel=0.01, mat_idx=M_TRIM)
        add_box(bm_h, (3.62, s * 1.79, 0.96), (0.58, 0.07, 0.34), rot=(0, math.radians(12), 0), bevel=0.008, mat_idx=M_TAN)
        # Armored headlight housing + recessed glass lens
        add_headlight(bm_h, (3.44, s * 1.24, 1.38), M_TAN, M_DET, M_GUN, size=(0.22, 0.24, 0.16))
        # Taillight
        add_box(bm_h, (-3.92, s * 1.26, 1.26), (0.06, 0.18, 0.10), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Tow hook + front clevis
        add_box(bm_h, (3.94, s * 0.78, 0.90), (0.20, 0.10, 0.14), bevel=0.01, mat_idx=M_GUN)
        add_box(bm_h, (-3.96, s * 0.76, 0.92), (0.18, 0.10, 0.14), bevel=0.01, mat_idx=M_GUN)
        # Side deck stowage rails & mud-flap
        add_box(bm_h, (-3.85, s * 1.48, 0.88), (0.07, 0.64, 0.36), rot=(0, math.radians(-12), 0), bevel=0.008, mat_idx=M_TRK, uv_box=(0.05, 0.52, 0.22, 0.62))
        # Drive sprocket (rear) & idler (front) mounted to hull axles
        add_sprocket(bm_h, (-3.28, s * 1.43, 0.78), 0.34, 0.60, M_GUN, M_TRIM, teeth=11, side_sign=s)
        add_cyl(bm_h, (3.26, s * 1.43, 0.80), 0.32, 0.32, 0.56, segs=18, rot=(math.pi * 0.5, 0, 0), mat_idx=M_TRIM, bevel_caps=0.015)

    # Rear turbine exhaust grille louver bank + armored deflector doors
    for ky in (-0.82, 0.0, 0.82):
        add_box(bm_h, (-3.90, ky, 1.15), (0.12, 0.72, 0.44), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
        for sl in range(4):
            add_box(bm_h, (-3.96, ky, 1.00 + sl * 0.10), (0.07, 0.68, 0.03), rot=(0, math.radians(-22), 0), bevel=0.004, mat_idx=M_GUN)
    # Engine deck top raised louver screens
    for kx in (-1.95, -2.95):
        for ky in (-0.75, 0.0, 0.75):
            add_box(bm_h, (kx, ky, 1.52), (0.86, 0.66, 0.06), bevel=0.008, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    # Driver hatch + 3 armored periscopes
    add_cyl(bm_h, (2.30, 0.0, 1.49), 0.36, 0.36, 0.09, segs=16, mat_idx=M_TAN, bevel_caps=0.012)
    for py in (-0.22, 0.0, 0.22):
        add_box(bm_h, (2.56, py, 1.53), (0.11, 0.14, 0.07), bevel=0.005, mat_idx=M_GLS, local_uv=True)
    # Front glacis spare track blocks & tow cable looping on upper deck
    for s in (-1, 1):
        # Front glacis spare track blocks & tow cable looping neatly on upper deck
        add_tube_path(bm_h, [(3.48, s * 0.90, 1.16), (2.70, s * 1.14, 1.52), (1.70, s * 1.26, 1.53)], radius=0.025, segs=6, mat_idx=M_GUN)
        # Tactical CIP / fender decal
        add_decal_quad(bm_h, (3.62, s * 1.84, 0.98), (0, s, 0), (0, 0, 1), 0.42, 0.24, M_DEC, 0, 1)  # Chevron
    # Pioneer kit & vision blocks & spare track blocks on Abrams upper hull
    add_pioneer_tool_rack(bm_h, 0.85, 1.56, 1.54, 0.0, M_GUN, M_DET, UV_DET_LOG)
    add_pioneer_tool_rack(bm_h, 0.85, -1.56, 1.54, 0.0, M_GUN, M_DET, UV_DET_LOG)
    for px in (-0.85, -0.35):
        add_box(bm_h, (px, 1.58, 1.54), (0.36, 0.26, 0.08), bevel=0.008, mat_idx=M_TRK, uv_box=(0.05, 0.05, 0.45, 0.45), local_uv=True)
    # Spare cupola vision blocks around commander ring
    for vi in range(4):
        va = vi * math.pi * 0.5
        add_box(bm_h, (2.30 + math.cos(va) * 0.28, math.sin(va) * 0.28, 1.56), (0.07, 0.12, 0.06), rot=(0, 0, va), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    # Bumper stencil A-12 on front skirt
    add_decal_quad(bm_h, (2.65, 1.845, 1.02), (0, 1, 0), (0, 0, 1), 0.52, 0.28, M_DEC, 0, 0)
    add_decal_quad(bm_h, (2.65, -1.845, 1.02), (0, -1, 0), (0, 0, 1), 0.52, 0.28, M_DEC, 0, 0)

    # --- TURRET (pivot at turret ring center (0.28, 0.0, 1.48)) ---
    bm_t = bmesh.new()
    # Signature broad low wedge composite turret (lofted lower skirt + angled cheeks + long rear bustle)
    bot_ring = [
        (1.62, -0.58, 1.54), (1.62, 0.58, 1.54), (1.12, 1.42, 1.54), (-0.42, 1.56, 1.54),
        (-2.38, 1.44, 1.54), (-2.55, 0.90, 1.54), (-2.55, -0.90, 1.54), (-2.38, -1.44, 1.54),
        (-0.42, -1.56, 1.54), (1.12, -1.42, 1.54),
    ]
    mid_ring = [
        (1.88, -0.54, 1.94), (1.88, 0.54, 1.94), (1.28, 1.58, 1.92), (-0.40, 1.62, 1.96),
        (-2.52, 1.46, 1.96), (-2.68, 0.92, 1.96), (-2.68, -0.92, 1.96), (-2.52, -1.46, 1.96),
        (-0.40, -1.62, 1.96), (1.28, -1.58, 1.92),
    ]
    top_ring = [
        (1.48, -0.48, 2.38), (1.48, 0.48, 2.38), (0.98, 1.38, 2.38), (-0.38, 1.46, 2.40),
        (-2.46, 1.38, 2.42), (-2.58, 0.85, 2.42), (-2.58, -0.85, 2.42), (-2.46, -1.38, 2.42),
        (-0.38, -1.46, 2.40), (0.98, -1.38, 2.38),
    ]
    add_loft_rings(bm_t, [bot_ring, mid_ring, top_ring], mat_idx=M_TAN, cap_start=True, cap_end=True, uv_z_min=0.4, uv_z_max=2.6)
    # Recessed ammo blowout panels on rear turret roof
    for ky in (-0.72, 0.0, 0.72):
        add_box(bm_t, (-1.65, ky, 2.44), (1.18, 0.62, 0.05), bevel=0.008, mat_idx=M_TRIM)
    # Turret ring race collar
    add_cyl(bm_t, (0.28, 0.0, 1.50), 1.18, 1.18, 0.14, segs=24, mat_idx=M_TRIM, bevel_caps=0.01)
    # Huge rear bustle stowage rack (iconic Abrams silhouette!)
    rack_pts = [
        (-2.55, -1.28, 2.02), (-3.22, -1.16, 2.02), (-3.22, 1.16, 2.02), (-2.55, 1.28, 2.02),
    ]
    add_tube_path(bm_t, rack_pts, 0.025, 6, M_GUN)
    add_tube_path(bm_t, [(p[0], p[1], p[2] + 0.36) for p in rack_pts], 0.025, 6, M_GUN)
    for ry in (-1.18, -0.60, 0.0, 0.60, 1.18):
        add_tube_path(bm_t, [(-2.55, ry, 2.02), (-3.22, ry, 2.02), (-3.22, ry, 2.38), (-2.55, ry, 2.38)], 0.020, 6, M_GUN)
    # Stowage packs / jerry cans / tarp inside bustle rack
    add_box(bm_t, (-2.88, -0.65, 2.20), (0.48, 0.56, 0.32), bevel=0.03, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    add_box(bm_t, (-2.86, 0.05, 2.18), (0.42, 0.48, 0.28), bevel=0.03, mat_idx=M_TRIM)
    add_box(bm_t, (-2.88, 0.72, 2.22), (0.46, 0.52, 0.34), bevel=0.02, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    # Side turret armored stowage boxes + smoke dischargers (6-tube M250 each side)
    for s in (-1, 1):
        add_box(bm_t, (-0.95, s * 1.66, 2.15), (1.85, 0.28, 0.36), bevel=0.014, mat_idx=M_TRIM)
        add_box(bm_t, (0.48, s * 1.56, 2.10), (0.40, 0.24, 0.24), bevel=0.010, mat_idx=M_TAN)
        # 6-tube smoke grenade launcher cluster
        for row in range(2):
            for col in range(3):
                add_cyl(bm_t, (0.64 + row * 0.06, s * (1.60 + col * 0.07), 2.14 + row * 0.07),
                        0.036, 0.036, 0.24, segs=8, rot=(0, math.radians(62), s * math.radians(16)), mat_idx=M_GUN)
        # Orange CIP identification panel on turret side!
        add_box(bm_t, (-0.85, s * 1.81, 2.15), (0.68, 0.03, 0.34), bevel=0.005, mat_idx=M_DEC, uv_box=(0.754, 0.004, 0.996, 0.496), local_uv=True)
        # Turret side decal chevron & US star
        add_decal_quad(bm_t, (-1.65, s * 1.81, 2.16), (0, s, 0), (0, 0, 1), 0.36, 0.28, M_DEC, 0, 1)
        # Whip antennas
        add_cyl(bm_t, (-2.30, s * 1.18, 2.95), 0.016, 0.007, 1.15, segs=6, mat_idx=M_GUN)
        # Spare track / grab rails along roof
        add_tube_path(bm_t, [(-0.2, s * 1.38, 2.48), (-1.9, s * 1.38, 2.48)], 0.016, 6, M_GUN)
    # Gunner's primary sight doghouse (front right) + CITV commander thermal sight (front left)
    add_box(bm_t, (1.05, -0.78, 2.52), (0.58, 0.46, 0.28), bevel=0.012, mat_idx=M_TAN)
    add_box(bm_t, (1.34, -0.78, 2.52), (0.04, 0.34, 0.20), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    # Commander cupola + armored .50 cal M2HB + CITV
    add_cyl(bm_t, (-0.05, -0.62, 2.50), 0.38, 0.36, 0.22, segs=16, mat_idx=M_TAN, bevel_caps=0.012)
    add_cyl(bm_t, (0.48, 0.68, 2.60), 0.22, 0.20, 0.36, segs=14, mat_idx=M_TAN, bevel_caps=0.012)
    add_box(bm_t, (0.68, 0.68, 2.63), (0.08, 0.22, 0.14), bevel=0.005, mat_idx=M_GLS, local_uv=True)
    # Commander M2HB .50 cal
    add_box(bm_t, (0.18, -0.62, 2.74), (0.58, 0.11, 0.12), bevel=0.008, mat_idx=M_GUN)
    add_cyl(bm_t, (0.78, -0.62, 2.75), 0.022, 0.018, 0.78, segs=8, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_box(bm_t, (0.16, -0.78, 2.70), (0.28, 0.14, 0.18), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    # Loader hatch + M240 pintle MG
    add_cyl(bm_t, (-0.28, 0.68, 2.47), 0.32, 0.32, 0.12, segs=14, mat_idx=M_TAN, bevel_caps=0.01)
    add_box(bm_t, (0.05, 0.68, 2.64), (0.38, 0.07, 0.08), bevel=0.006, mat_idx=M_GUN)
    add_cyl(bm_t, (0.42, 0.68, 2.65), 0.014, 0.012, 0.52, segs=6, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)

    # --- GUN (mantlet + 120mm M256 smoothbore barrel, pivot at trunnion gun_piv) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    # Heavy flat-angled mantlet armor block
    add_box(bm_g, (gx + 0.08, gy, gz), (0.78, 0.96, 0.54), bevel=0.025, mat_idx=M_TAN, uv_z_max=2.5)
    # Coaxial M240 barrel port beside mantlet
    add_cyl(bm_g, (gx + 0.54, gy - 0.30, gz + 0.04), 0.018, 0.018, 0.24, segs=8, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    # Thermal sleeve barrel section 1 (base)
    add_cyl(bm_g, (gx + 1.38, gy, gz), 0.118, 0.106, 1.95, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_TAN, bevel_caps=0.008)
    # Iconic offset bore evacuator (fume extractor)
    add_cyl(bm_g, (gx + 2.58, gy, gz), 0.155, 0.155, 0.66, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_TRIM, bevel_caps=0.025)
    # Forward barrel tube
    add_cyl(bm_g, (gx + 3.55, gy, gz), 0.095, 0.082, 1.48, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_TAN, bevel_caps=0.006)
    # Dark gunmetal muzzle band + MRS (muzzle reference sensor)
    add_cyl(bm_g, (gx + 4.30, gy, gz), 0.088, 0.084, 0.18, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN, bevel_caps=0.006)
    add_cyl(bm_g, (gx + 4.38, gy, gz), 0.058, 0.058, 0.06, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # recessed bore illusion
    add_box(bm_g, (gx + 4.26, gy, gz + 0.11), (0.05, 0.04, 0.11), bevel=0.004, mat_idx=M_GUN)

    # --- TRACKS (L & R continuous articulated loops wrapping 7 road wheels + front idler + rear sprocket!) ---
    wheel_xs = [2.42, 1.66, 0.88, 0.10, -0.68, -1.46, -2.24]
    w_r = 0.32
    env = [(-3.28, 0.78, 0.36), (3.26, 0.80, 0.34), (2.42, 0.35, 0.35), (-2.24, 0.35, 0.35)]
    bm_tl = build_track_loop_bm(env, 1.43, 0.635, 0.055, M_TRK, M_GUN, pad_step=0.19)
    bm_tr = build_track_loop_bm(env, -1.43, 0.635, 0.055, M_TRK, M_GUN, pad_step=0.19)

    # --- ROAD WHEELS (shared left/right prototype centered at (0,0,0)) ---
    bm_wl = build_road_wheel_bm(w_r, 0.56, M_TRK, M_TAN, M_GUN, side_sign=1, segs=20, spoke_style="dished")
    bm_wr = build_road_wheel_bm(w_r, 0.56, M_TRK, M_TAN, M_GUN, side_sign=-1, segs=20, spoke_style="dished")

    parts = [
        ("Hull", finalize_part_obj("SM_M1A2_Abrams_Hull", bm_h, US_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_M1A2_Abrams_Turret", bm_t, US_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_M1A2_Abrams_Gun", bm_g, US_MATS, gun_piv), gun_piv, "gun"),
        ("Track_L", finalize_part_obj("SM_M1A2_Abrams_Track_L", bm_tl, US_MATS, (0, 1.43, 0.60)), (0, 1.43, 0.60), "track_l"),
        ("Track_R", finalize_part_obj("SM_M1A2_Abrams_Track_R", bm_tr, US_MATS, (0, -1.43, 0.60)), (0, -1.43, 0.60), "track_r"),
        ("Wheel_L", finalize_part_obj("SM_M1A2_Abrams_Wheel_L", bm_wl, US_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_l"),
        ("Wheel_R", finalize_part_obj("SM_M1A2_Abrams_Wheel_R", bm_wr, US_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_r"),
    ]
    return {
        "name": "M1A2_Abrams",
        "faction": "US",
        "drive_type": "tracked",
        "real_dims_m": {"hull_length": 7.93, "overall_length": 9.77, "width": 3.66, "height_turret": 2.44},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.43, 0.355) for x in wheel_xs],
        "wheel_offsets_R": [(x, -1.43, 0.355) for x in wheel_xs],
        "steer_axles": [],
        "track_scroll_axis": "U",
        "parts": parts,
    }


# ===========================================================================
# 2. M2A3 BRADLEY (Infantry Fighting Vehicle)
# ===========================================================================
def build_m2a3_bradley() -> dict:
    # Real dims: L 6.55m (+3.27..-3.27), W 3.60m (w/ skirt/armor), turret roof 2.55m, CIV sight 2.98m
    turret_piv = (-0.18, 0.0, 1.72)
    gun_piv = (0.72, 0.06, 2.08)

    bm_h = bmesh.new()
    # Tall boxy aluminum-armor hull with sloped glacis & rear troop ramp
    hull_xz = [
        (-3.26, 0.62), (-3.22, 1.74), (1.35, 1.74), (2.82, 1.38),
        (3.26, 1.06), (3.16, 0.56), (2.40, 0.42), (-2.90, 0.42),
    ]
    add_extrude_xz(bm_h, hull_xz, 0.0, 2.08, mat_idx=M_TAN, bevel=0.025, uv_z_max=2.0)
    # Upper hull sloped side sponsons (Bradley's iconic high slab sides + applique armor!)
    for s in (-1, 1):
        add_box(bm_h, (-0.55, s * 1.40, 1.42), (5.42, 0.72, 0.68), bevel=0.02, mat_idx=M_TAN, uv_z_max=2.0)
        # Sloped front sponson cheek
        add_box(bm_h, (2.56, s * 1.38, 1.24), (1.28, 0.70, 0.42), rot=(0, math.radians(22), 0), bevel=0.015, mat_idx=M_TAN)
        # Armored skirts over top of track run + BRAT reactive tile texture blocks
        for k in range(6):
            xk = 2.05 - k * 0.88
            add_box(bm_h, (xk, s * 1.74, 1.06), (0.84, 0.09, 0.58), bevel=0.012, mat_idx=M_TAN)
            add_box(bm_h, (xk, s * 1.78, 1.12), (0.74, 0.04, 0.24), bevel=0.006, mat_idx=M_TRIM)
        # Firing port vision blocks & lower trim on troop compartment sides
        for fx in (-1.40, -2.25):
            add_box(bm_h, (fx, s * 1.77, 1.56), (0.28, 0.05, 0.14), bevel=0.006, mat_idx=M_GUN)
        # Armored headlight housing + recessed lens
        add_headlight(bm_h, (3.08, s * 1.34, 1.26), M_TAN, M_DET, M_GUN, size=(0.18, 0.20, 0.14))
        add_box(bm_h, (-3.28, s * 1.28, 1.46), (0.05, 0.16, 0.10), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Front drive sprocket (Bradley is front-drive!) & rear idler
        add_sprocket(bm_h, (2.68, s * 1.29, 0.74), 0.30, 0.50, M_GUN, M_TRIM, teeth=11, side_sign=s)
        add_cyl(bm_h, (-2.68, s * 1.29, 0.76), 0.28, 0.28, 0.48, segs=16, rot=(math.pi * 0.5, 0, 0), mat_idx=M_TRIM, bevel_caps=0.012)
        # Coalition chevron decal on skirt
        add_decal_quad(bm_h, (0.29, s * 1.805, 1.12), (0, s, 0), (0, 0, 1), 0.38, 0.24, M_DEC, 0, 1)
    # Front engine deck louvers + right-side exhaust grille
    add_box(bm_h, (1.85, -0.45, 1.62), (1.10, 1.10, 0.06), rot=(0, math.radians(15), 0), bevel=0.008, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    # Driver hatch (front left) + 4 periscopes
    add_cyl(bm_h, (1.55, 0.62, 1.72), 0.32, 0.32, 0.10, segs=14, mat_idx=M_TAN, bevel_caps=0.01)
    for pi in range(3):
        add_box(bm_h, (1.86, 0.46 + pi * 0.16, 1.76), (0.09, 0.12, 0.07), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    # Rear troop ramp hinge door + vision blocks
    add_box(bm_h, (-3.26, 0.0, 1.16), (0.10, 1.62, 1.12), bevel=0.015, mat_idx=M_TRIM)
    for ry in (-0.42, 0.42):
        add_box(bm_h, (-3.32, ry, 1.48), (0.04, 0.22, 0.12), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    # Roof stowage + front tow cable (flush along sloped armor!) + pioneer kit + spare track shoes + decals B-24
    add_tube_path(bm_h, [(2.82, 0.88, 1.38), (1.72, 1.36, 1.76), (0.20, 1.50, 1.77)], 0.022, 6, M_GUN)
    add_pioneer_tool_rack(bm_h, 0.35, -1.54, 1.79, 0.0, M_GUN, M_DET, UV_DET_LOG)
    for s in (-1, 1):
        add_box(bm_h, (2.42, s * 0.82, 1.48), (0.28, 0.44, 0.06), rot=(0, math.radians(15), 0), bevel=0.006, mat_idx=M_TRK, uv_box=(0.05, 0.05, 0.45, 0.45), local_uv=True)
    for vx in (-1.40, -2.05):
        add_box(bm_h, (vx, 0.65, 1.78), (0.14, 0.16, 0.07), bevel=0.005, mat_idx=M_GLS, local_uv=True)
        add_box(bm_h, (vx, -0.65, 1.78), (0.14, 0.16, 0.07), bevel=0.005, mat_idx=M_GLS, local_uv=True)
    add_decal_quad(bm_h, (2.05, 1.805, 1.12), (0, 1, 0), (0, 0, 1), 0.50, 0.26, M_DEC, 1, 0)
    add_decal_quad(bm_h, (2.05, -1.805, 1.12), (0, -1, 0), (0, 0, 1), 0.50, 0.26, M_DEC, 1, 0)
    # Deployable trim vane on glacis
    add_box(bm_h, (2.98, 0.0, 1.36), (0.14, 1.98, 0.34), rot=(0, math.radians(-22), 0), bevel=0.008, mat_idx=M_TRIM)

    # --- TURRET (pivot at turret_piv) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    tb = [(0.92, -0.78, tz + 0.04), (0.92, 0.78, tz + 0.04), (-1.12, 0.96, tz + 0.04), (-1.22, 0.62, tz + 0.04), (-1.22, -0.62, tz + 0.04), (-1.12, -0.96, tz + 0.04)]
    tt = [(0.72, -0.66, 2.52), (0.72, 0.66, 2.52), (-1.02, 0.82, 2.54), (-1.12, 0.52, 2.54), (-1.12, -0.52, 2.54), (-1.02, -0.82, 2.54)]
    add_loft_rings(bm_t, [tb, tt], mat_idx=M_TAN, cap_start=True, cap_end=True, uv_z_min=0.4, uv_z_max=2.7)
    # Turret ring collar
    add_cyl(bm_t, (tx, ty, tz + 0.02), 0.82, 0.82, 0.12, segs=20, mat_idx=M_TRIM)
    # Twin TOW ATGM launcher armored box on LEFT (+Y) side of turret (iconic Bradley silhouette!)
    add_box(bm_t, (tx + 0.05, ty + 1.12, 2.24), (1.28, 0.44, 0.62), bevel=0.018, mat_idx=M_TAN)
    add_box(bm_t, (tx + 0.70, ty + 1.12, 2.24), (0.04, 0.36, 0.50), bevel=0.006, mat_idx=M_TRIM)
    add_box(bm_t, (tx + 0.02, ty + 0.88, 2.12), (0.28, 0.14, 0.22), bevel=0.008, mat_idx=M_GUN)
    # Rear turret stowage basket + packs
    add_box(bm_t, (tx - 1.38, ty, 2.22), (0.44, 1.32, 0.42), bevel=0.012, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    # Smoke launchers (4 tubes each front cheek)
    for s in (-1, 1):
        for col in range(2):
            for rw in range(2):
                add_cyl(bm_t, (tx + 0.88 + rw * 0.04, ty + s * (0.76 + col * 0.08), 2.18 + rw * 0.08),
                        0.036, 0.036, 0.22, segs=8, rot=(0, math.radians(58), s * math.radians(14)), mat_idx=M_GUN)
        # CIP orange panel
        add_box(bm_t, (tx - 0.52, ty + s * 0.90, 2.18), (0.50, 0.03, 0.30), bevel=0.005, mat_idx=M_DEC, uv_box=(0.754, 0.004, 0.996, 0.496), local_uv=True)
        add_cyl(bm_t, (tx - 0.95, ty + s * 0.70, 3.02), 0.014, 0.006, 1.05, segs=6, mat_idx=M_GUN)
    # IBAS gunner thermal sight + tall CIV commander independent thermal viewer (hits 2.98m real height!)
    add_box(bm_t, (tx + 0.52, ty - 0.48, 2.66), (0.42, 0.32, 0.26), bevel=0.01, mat_idx=M_TAN)
    add_box(bm_t, (tx + 0.73, ty - 0.48, 2.66), (0.04, 0.22, 0.16), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    add_cyl(bm_t, (tx - 0.15, ty + 0.42, 2.74), 0.18, 0.16, 0.44, segs=12, mat_idx=M_TAN, bevel_caps=0.01)
    add_box(bm_t, (tx + 0.02, ty + 0.42, 2.84), (0.06, 0.20, 0.14), bevel=0.005, mat_idx=M_GLS, local_uv=True)
    add_cyl(bm_t, (tx - 0.22, ty - 0.42, 2.57), 0.30, 0.30, 0.10, segs=14, mat_idx=M_TAN, bevel_caps=0.01)

    # --- GUN (25mm M242 Bushmaster fluted barrel + mantlet) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx + 0.05, gy, gz), (0.48, 0.62, 0.42), bevel=0.02, mat_idx=M_TAN)
    # Barrel jacket + fluted 25mm cannon + flash hider
    add_cyl(bm_g, (gx + 0.44, gy, gz), 0.072, 0.055, 0.56, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 1.38, gy, gz), 0.036, 0.026, 1.48, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 2.15, gy, gz), 0.038, 0.044, 0.18, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # flash suppressor
    add_cyl(bm_g, (gx + 0.58, gy - 0.22, gz + 0.04), 0.016, 0.016, 0.36, segs=6, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # coax

    # --- TRACKS (6 dual road wheels + front sprocket + rear idler) ---
    wheel_xs = [1.84, 1.04, 0.24, -0.56, -1.36, -2.08]
    env = [(-2.68, 0.76, 0.30), (2.68, 0.74, 0.32), (1.84, 0.33, 0.33), (-2.08, 0.33, 0.33)]
    bm_tl = build_track_loop_bm(env, 1.29, 0.53, 0.05, M_TRK, M_GUN, pad_step=0.17)
    bm_tr = build_track_loop_bm(env, -1.29, 0.53, 0.05, M_TRK, M_GUN, pad_step=0.17)
    bm_wl = build_road_wheel_bm(0.305, 0.46, M_TRK, M_TAN, M_GUN, side_sign=1, segs=18)
    bm_wr = build_road_wheel_bm(0.305, 0.46, M_TRK, M_TAN, M_GUN, side_sign=-1, segs=18)

    parts = [
        ("Hull", finalize_part_obj("SM_M2A3_Bradley_Hull", bm_h, US_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_M2A3_Bradley_Turret", bm_t, US_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_M2A3_Bradley_Gun", bm_g, US_MATS, gun_piv), gun_piv, "gun"),
        ("Track_L", finalize_part_obj("SM_M2A3_Bradley_Track_L", bm_tl, US_MATS, (0, 1.29, 0.55)), (0, 1.29, 0.55), "track_l"),
        ("Track_R", finalize_part_obj("SM_M2A3_Bradley_Track_R", bm_tr, US_MATS, (0, -1.29, 0.55)), (0, -1.29, 0.55), "track_r"),
        ("Wheel_L", finalize_part_obj("SM_M2A3_Bradley_Wheel_L", bm_wl, US_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_l"),
        ("Wheel_R", finalize_part_obj("SM_M2A3_Bradley_Wheel_R", bm_wr, US_MATS, (0, 0, 0)), (0, 0, 0), "roadwheel_r"),
    ]
    return {
        "name": "M2A3_Bradley",
        "faction": "US",
        "drive_type": "tracked",
        "real_dims_m": {"hull_length": 6.55, "overall_length": 6.95, "width": 3.60, "height_turret": 2.98},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.29, 0.335) for x in wheel_xs],
        "wheel_offsets_R": [(x, -1.29, 0.335) for x in wheel_xs],
        "steer_axles": [],
        "track_scroll_axis": "U",
        "parts": parts,
    }


# ===========================================================================
# 3. LAV-25 (8x8 Wheeled Amphibious IFV)
# ===========================================================================
def build_lav25() -> dict:
    # Real dims: L 6.39m (+3.19..-3.19), W 2.50m (+1.25..-1.25), hull deck 1.88m, turret top 2.69m
    turret_piv = (0.35, 0.0, 1.88)
    gun_piv = (1.18, 0.0, 2.24)
    axles_x = [2.15, 0.92, -0.78, -2.02]
    wheel_r = 0.48

    bm_h = bmesh.new()
    # Boat-shaped faceted amphibious hull (sharp prow, angled tumblehome flanks!)
    r_bot = [
        (3.16, -0.88, 0.96), (3.16, 0.88, 0.96), (2.40, 1.00, 0.56), (-2.82, 1.00, 0.56),
        (-3.16, 0.92, 0.78), (-3.16, -0.92, 0.78), (-2.82, -1.00, 0.56), (2.40, -1.00, 0.56),
    ]
    r_mid = [
        (3.18, -1.08, 1.28), (3.18, 1.08, 1.28), (2.45, 1.24, 1.24), (-2.95, 1.24, 1.24),
        (-3.18, 1.12, 1.24), (-3.18, -1.12, 1.24), (-2.95, -1.24, 1.24), (2.45, -1.24, 1.24),
    ]
    r_top = [
        (2.42, -0.94, 1.72), (2.42, 0.94, 1.72), (1.35, 1.08, 1.88), (-2.90, 1.06, 1.88),
        (-3.08, 0.94, 1.84), (-3.08, -0.94, 1.84), (-2.90, -1.06, 1.88), (1.35, -1.08, 1.88),
    ]
    add_loft_rings(bm_h, [r_bot, r_mid, r_top], mat_idx=M_TAN, cap_start=True, cap_end=True, uv_z_max=2.1)
    # Trim vane folded on prow
    add_box(bm_h, (2.94, 0.0, 1.48), (0.08, 1.82, 0.34), rot=(0, math.radians(-26), 0), bevel=0.008, mat_idx=M_TRIM)
    # Engine hood louvers + side exhaust muffler shroud (right side)
    add_box(bm_h, (1.82, -0.45, 1.81), (0.98, 0.86, 0.06), rot=(0, math.radians(10), 0), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    add_box(bm_h, (-0.15, -1.26, 1.56), (1.92, 0.16, 0.24), bevel=0.015, mat_idx=M_GUN)
    # Wheel-well splash fenders + suspension strut blocks behind wheels
    for s in (-1, 1):
        add_box(bm_h, (0.06, s * 1.15, 1.18), (5.55, 0.20, 0.12), bevel=0.01, mat_idx=M_TRIM)
        for ax in axles_x:
            add_cyl(bm_h, (ax, s * 0.95, wheel_r), 0.11, 0.11, 0.42, segs=8, rot=(math.pi * 0.5, 0, 0), mat_idx=M_GUN)
        # Armored headlight housing + rear taillights
        add_headlight(bm_h, (3.08, s * 0.96, 1.36), M_TAN, M_DET, M_GUN, size=(0.16, 0.18, 0.12))
        add_box(bm_h, (-3.14, s * 0.96, 1.36), (0.06, 0.18, 0.10), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Twin rear marine propellers + shrouds (iconic LAV amphibious stern!)
        add_cyl(bm_h, (-3.18, s * 0.52, 0.96), 0.20, 0.22, 0.22, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
        # Jerry cans on rear flank rack
        add_box(bm_h, (-2.65, s * 1.24, 1.52), (0.36, 0.16, 0.42), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
        # Side decal V-07 + US chevron
        add_decal_quad(bm_h, (-1.15, s * 1.205, 1.52), (0, s, 0), (0, 0, 1), 0.48, 0.26, M_DEC, 2, 0)
        add_decal_quad(bm_h, (-1.85, s * 1.205, 1.52), (0, s, 0), (0, 0, 1), 0.34, 0.24, M_DEC, 0, 1)
    # Driver hatch (front left) + periscopes
    add_cyl(bm_h, (1.58, 0.55, 1.88), 0.28, 0.28, 0.08, segs=14, mat_idx=M_TAN)
    for k in range(3):
        add_box(bm_h, (1.84, 0.40 + k * 0.14, 1.92), (0.08, 0.11, 0.06), bevel=0.004, mat_idx=M_GLS, local_uv=True)
    # Rear double troop doors
    for s in (-1, 1):
        add_box(bm_h, (-3.14, s * 0.36, 1.44), (0.08, 0.64, 0.80), bevel=0.01, mat_idx=M_TRIM)
    # LAV-25 greebles: pioneer shovel, tow cable on prow, roof grab rails & rolled tarp
    add_pioneer_tool_rack(bm_h, -0.82, 1.18, 1.66, 0.0, M_GUN, M_DET, UV_DET_LOG)
    add_tube_path(bm_h, [(2.72, -0.78, 1.60), (2.25, -0.94, 1.80), (1.42, -1.04, 1.90)], 0.020, 6, M_GUN)
    for s in (-1, 1):
        add_tube_path(bm_h, [(-0.85, s * 0.94, 1.94), (-2.35, s * 0.94, 1.94)], 0.016, 6, M_GUN)
    add_cyl(bm_h, (-2.35, 0.0, 1.98), 0.14, 0.14, 0.92, segs=10, rot=(math.pi * 0.5, 0, 0), mat_idx=M_TRIM, bevel_caps=0.01)
    # Roof cargo rails & spare wheel rack? No, LAV-25 keeps spare on rear left flank!
    add_cyl(bm_h, (-3.16, 0.66, 1.54), 0.42, 0.42, 0.24, segs=16, rot=(0, math.pi * 0.5, 0), mat_idx=M_TRK, uv_box=(0.0, 0.50, 0.25, 0.62), cyl_uv=True)

    # --- TURRET (compact 2-man wedge Delco turret) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    tb = [(0.86, -0.58, tz + 0.02), (0.86, 0.58, tz + 0.02), (-0.42, 0.86, tz + 0.02), (-1.18, 0.68, tz + 0.02), (-1.18, -0.68, tz + 0.02), (-0.42, -0.86, tz + 0.02)]
    tt = [(0.62, -0.46, 2.58), (0.62, 0.46, 2.58), (-0.36, 0.72, 2.60), (-1.02, 0.58, 2.60), (-1.02, -0.58, 2.60), (-0.36, -0.72, 2.60)]
    add_loft_rings(bm_t, [tb, tt], mat_idx=M_TAN, cap_start=True, cap_end=True, uv_z_min=0.5, uv_z_max=2.7)
    add_cyl(bm_t, (tx, ty, tz + 0.02), 0.72, 0.72, 0.10, segs=20, mat_idx=M_TRIM)
    # Smoke dischargers (bolted flush onto turret front cheeks — no floating gaps!)
    for s in (-1, 1):
        add_box(bm_t, (tx + 0.44, ty + s * 0.56, 2.34), (0.22, 0.14, 0.16), bevel=0.008, mat_idx=M_GUN)
        for col in range(2):
            add_cyl(bm_t, (tx + 0.54, ty + s * (0.58 + col * 0.08), 2.34),
                    0.036, 0.036, 0.22, segs=8, rot=(0, math.radians(56), s * math.radians(18)), mat_idx=M_GUN)
            add_cyl(bm_t, (tx + 0.48, ty + s * (0.58 + col * 0.08), 2.43),
                    0.036, 0.036, 0.22, segs=8, rot=(0, math.radians(48), s * math.radians(18)), mat_idx=M_GUN)
        add_cyl(bm_t, (tx - 0.92, ty + s * 0.52, 3.06), 0.013, 0.005, 0.96, segs=6, mat_idx=M_GUN)
    # Hatches + sight + rear bustle pack
    add_cyl(bm_t, (tx - 0.24, ty - 0.34, 2.63), 0.26, 0.26, 0.09, segs=12, mat_idx=M_TAN)
    add_cyl(bm_t, (tx - 0.24, ty + 0.34, 2.63), 0.26, 0.26, 0.09, segs=12, mat_idx=M_TAN)
    add_box(bm_t, (tx + 0.32, ty - 0.36, 2.69), (0.34, 0.24, 0.18), bevel=0.008, mat_idx=M_GLS, local_uv=True)
    add_box(bm_t, (tx - 1.24, ty, 2.36), (0.38, 1.05, 0.34), bevel=0.015, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)

    # --- GUN (25mm M242 Bushmaster) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx, gy, gz), (0.42, 0.44, 0.34), bevel=0.015, mat_idx=M_TAN)
    add_cyl(bm_g, (gx + 0.36, gy, gz), 0.064, 0.050, 0.50, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 1.26, gy, gz), 0.032, 0.025, 1.42, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 1.98, gy, gz), 0.036, 0.042, 0.16, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)

    # --- WHEELS (8x8 off-road tires, front 2 axles steer; deeply recessed metallic rim!) ---
    bm_wl = build_offroad_tire_bm(wheel_r, 0.30, M_TRK, M_TRIM, M_GUN, side_sign=1, segs=22, lugs=16)
    bm_wr = build_offroad_tire_bm(wheel_r, 0.30, M_TRK, M_TRIM, M_GUN, side_sign=-1, segs=22, lugs=16)

    parts = [
        ("Hull", finalize_part_obj("SM_LAV25_Hull", bm_h, US_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_LAV25_Turret", bm_t, US_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_LAV25_Gun", bm_g, US_MATS, gun_piv), gun_piv, "gun"),
        ("Wheel_L", finalize_part_obj("SM_LAV25_Wheel_L", bm_wl, US_MATS, (0, 0, 0)), (0, 0, 0), "wheel_l"),
        ("Wheel_R", finalize_part_obj("SM_LAV25_Wheel_R", bm_wr, US_MATS, (0, 0, 0)), (0, 0, 0), "wheel_r"),
    ]
    return {
        "name": "LAV25",
        "faction": "US",
        "drive_type": "wheeled_8x8",
        "real_dims_m": {"hull_length": 6.39, "overall_length": 6.65, "width": 2.50, "height_turret": 2.69},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 1.09, wheel_r) for x in axles_x],
        "wheel_offsets_R": [(x, -1.09, wheel_r) for x in axles_x],
        "steer_axles": [0, 1],
        "track_scroll_axis": None,
        "parts": parts,
    }


# ===========================================================================
# 4. M1151 HUMVEE (Up-Armored w/ OGPK Turret & M2HB .50 cal)
# ===========================================================================
def build_m1151_humvee() -> dict:
    # Real dims: L 4.93m (+2.46..-2.46), W 2.31m (+1.15..-1.15), roof 1.93m, OGPK/M2H 2.58m
    turret_piv = (-0.28, 0.0, 1.93)
    gun_piv = (0.04, 0.0, 2.36)
    axles_x = [1.65, -1.65]
    wheel_r = 0.45

    bm_h = bmesh.new()
    # Wide low-slung chassis frame / rocker armor tub
    add_box(bm_h, (0.0, 0.0, 0.66), (4.62, 1.56, 0.30), bevel=0.015, mat_idx=M_GUN)
    # Iconic wide flat louvered hood (slopes down gently toward nose)
    add_box(bm_h, (1.58, 0.0, 1.15), (1.42, 2.08, 0.42), rot=(0, math.radians(4.5), 0), bevel=0.035, mat_idx=M_TAN, uv_z_max=2.0)
    # Hood vent grille
    add_box(bm_h, (1.62, 0.0, 1.37), (0.64, 0.92, 0.04), rot=(0, math.radians(4.5), 0), bevel=0.005, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    # Front 7-slot radiator grille + recessed round headlights + heavy brush guard
    add_box(bm_h, (2.28, 0.0, 1.06), (0.08, 1.08, 0.44), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_GRILLE, local_uv=True)
    for s in (-1, 1):
        add_cyl(bm_h, (2.29, s * 0.72, 1.08), 0.10, 0.10, 0.06, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=M_DET, uv_box=UV_DET_HEADLIGHT)
        add_box(bm_h, (2.29, s * 0.90, 1.18), (0.04, 0.10, 0.06), bevel=0.003, mat_idx=M_DET, uv_box=UV_DET_AMBER)
        add_box(bm_h, (-2.30, s * 0.88, 1.06), (0.06, 0.16, 0.10), bevel=0.004, mat_idx=M_DET, uv_box=UV_DET_TAILLIGHT)
        # Flared rectangular wheel arch fenders
        add_box(bm_h, (1.65, s * 0.96, 1.08), (1.16, 0.34, 0.18), bevel=0.018, mat_idx=M_TAN)
        add_box(bm_h, (-1.65, s * 0.96, 1.12), (1.28, 0.34, 0.22), bevel=0.018, mat_idx=M_TAN)
        # Suspension A-arms & portal hubs
        for ax in axles_x:
            add_cyl(bm_h, (ax, s * 0.68, wheel_r), 0.09, 0.09, 0.68, segs=8, rot=(math.pi * 0.5, 0, 0), mat_idx=M_GUN)
        # Side mirrors
        add_tube_path(bm_h, [(0.86, s * 1.06, 1.38), (0.86, s * 1.24, 1.48), (0.86, s * 1.24, 1.66)], 0.014, 6, M_GUN)
        add_box(bm_h, (0.86, s * 1.25, 1.56), (0.05, 0.14, 0.24), bevel=0.006, mat_idx=M_GUN)
        # Armored side doors + flush-recessed ballistic windows + door handles
        add_box(bm_h, (-0.12, s * 1.03, 1.14), (2.10, 0.12, 0.72), bevel=0.014, mat_idx=M_TAN, uv_z_max=2.0)
        add_box(bm_h, (0.28, s * 1.02, 1.63), (0.76, 0.07, 0.34), bevel=0.008, mat_idx=M_GLS, local_uv=True)
        add_box(bm_h, (-0.64, s * 1.02, 1.63), (0.78, 0.07, 0.34), bevel=0.008, mat_idx=M_GLS, local_uv=True)
        add_box(bm_h, (0.04, s * 1.10, 1.24), (0.14, 0.03, 0.05), bevel=0.004, mat_idx=M_GUN)
        add_box(bm_h, (-0.86, s * 1.10, 1.24), (0.14, 0.03, 0.05), bevel=0.004, mat_idx=M_GUN)
        # Decal HQ-1 + chevron on rear flank
        add_decal_quad(bm_h, (-1.62, s * 1.125, 1.28), (0, s, 0), (0, 0, 1), 0.44, 0.24, M_DEC, 3, 0)
        add_decal_quad(bm_h, (-0.12, s * 1.115, 1.18), (0, s, 0), (0, 0, 1), 0.34, 0.26, M_DEC, 0, 1)
    # Main armored cab body + fastback / slanted rear wagon roof (up-armored M1151 silhouette)
    cab_xz = [
        (-2.28, 0.78), (-2.28, 1.48), (-1.45, 1.92), (0.72, 1.92),
        (0.95, 1.38), (0.95, 0.78),
    ]
    add_extrude_xz(bm_h, cab_xz, 0.0, 2.08, mat_idx=M_TAN, bevel=0.025, uv_z_max=2.0)
    # Split armored windshield panes flush with sloped front pillar + wiper blades
    for s in (-1, 1):
        add_box(bm_h, (0.85, s * 0.44, 1.61), (0.05, 0.72, 0.40), rot=(0, math.radians(-22), 0), bevel=0.006, mat_idx=M_GLS, local_uv=True)
        add_box(bm_h, (0.90, s * 0.42, 1.48), (0.02, 0.32, 0.02), rot=(math.radians(12), math.radians(-22), 0), bevel=0.002, mat_idx=M_GUN)
    # Heavy front steel bumper + brush guard bullbar + tow shackles
    add_box(bm_h, (2.36, 0.0, 0.80), (0.20, 2.18, 0.24), bevel=0.014, mat_idx=M_GUN)
    bg_pts = [(2.44, -0.96, 0.84), (2.48, -0.96, 1.30), (2.48, 0.96, 1.30), (2.44, 0.96, 0.84)]
    add_tube_path(bm_h, bg_pts, 0.028, 8, M_GUN)
    for by in (-0.50, 0.0, 0.50):
        add_tube_path(bm_h, [(2.44, by, 0.84), (2.48, by, 1.30)], 0.024, 6, M_GUN)
    # Rear bumper + swing-arm spare tire (with recessed steel hub) + whip antenna
    add_box(bm_h, (-2.34, 0.0, 0.82), (0.18, 2.14, 0.22), bevel=0.014, mat_idx=M_GUN)
    add_cyl(bm_h, (-2.48, 0.28, 1.24), 0.41, 0.41, 0.26, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=M_TRK, uv_box=(0.0, 0.50, 0.25, 0.62), cyl_uv=True)
    add_cyl(bm_h, (-2.60, 0.28, 1.24), 0.22, 0.20, 0.06, segs=14, rot=(0, math.pi * 0.5, 0), mat_idx=M_TRIM, bevel_caps=0.006)
    add_cyl(bm_h, (-2.63, 0.28, 1.24), 0.09, 0.07, 0.05, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN, bevel_caps=0.004)
    add_cyl(bm_h, (-2.38, -0.82, 2.15), 0.015, 0.006, 1.65, segs=6, mat_idx=M_GUN)
    # Roof AC box + stowage jerry can + pioneer shovel + rolled tarp + side grab rail
    add_box(bm_h, (-1.18, -0.58, 1.98), (0.58, 0.42, 0.16), bevel=0.012, mat_idx=M_TRIM)
    add_box(bm_h, (-2.36, -0.56, 1.18), (0.20, 0.36, 0.44), bevel=0.01, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    add_pioneer_tool_rack(bm_h, -1.42, 1.12, 1.24, 0.0, M_GUN, M_DET, UV_DET_LOG)
    add_cyl(bm_h, (-1.22, 0.58, 2.02), 0.13, 0.13, 0.72, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_DET, uv_box=UV_DET_STOWAGE)
    add_box(bm_h, (-1.82, 0.0, 1.66), (0.34, 0.68, 0.24), bevel=0.02, mat_idx=M_TRIM)

    # --- TURRET (OGPK 360-degree armored cupola shield) ---
    bm_t = bmesh.new()
    tx, ty, tz = turret_piv
    add_cyl(bm_t, (tx, ty, tz + 0.05), 0.56, 0.56, 0.10, segs=18, mat_idx=M_TRIM)
    # Angled 6-panel armored gunner shield (wide overlapping welded plates — zero gaps!)
    for i in range(6):
        a = i * (math.pi / 3.0)
        sx = tx + math.cos(a) * 0.48
        sy = ty + math.sin(a) * 0.48
        panel_h = 0.56 if i in (0, 1, 5) else 0.48
        add_box(bm_t, (sx, sy, tz + 0.10 + panel_h * 0.5), (0.06, 0.62, panel_h), rot=(0, 0, a), bevel=0.008, mat_idx=M_TAN)
        if i in (0, 1, 5):
            add_box(bm_t, (tx + math.cos(a) * 0.515, ty + math.sin(a) * 0.515, tz + 0.48), (0.025, 0.24, 0.11), rot=(0, 0, a), bevel=0.003, mat_idx=M_GLS, local_uv=True)
    # Pintle fork mount
    add_box(bm_t, (tx + 0.30, ty, tz + 0.36), (0.10, 0.14, 0.24), bevel=0.006, mat_idx=M_GUN)
    # Crouched US Turret Gunner inside OGPK armored cupola gripping M2HB .50 cal spade grips!
    # Rotates smoothly with turret! (gun spade grips sit at gun_piv + (-0.34, +-0.09, -0.02))
    add_turret_gunner_bm(
        bm_t,
        hip_pos=(tx - 0.16, ty, tz + 0.02),
        grip_l=(gun_piv[0] - 0.34, gun_piv[1] + 0.09, gun_piv[2] - 0.02),
        grip_r=(gun_piv[0] - 0.34, gun_piv[1] - 0.09, gun_piv[2] - 0.02),
        style="us",
        gunner_mat_idx=M_GNR,
        gear_mat_idx=M_TRIM,
        dark_mat_idx=M_GUN,
        glass_mat_idx=M_GLS,
        lean_fwd_deg=11.0,
    )

    # --- GUN (M2HB .50 cal HMG + ammo can) ---
    bm_g = bmesh.new()
    gx, gy, gz = gun_piv
    add_box(bm_g, (gx, gy, gz), (0.58, 0.12, 0.14), bevel=0.008, mat_idx=M_GUN)
    add_cyl(bm_g, (gx + 0.44, gy, gz + 0.02), 0.036, 0.032, 0.36, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # barrel jacket
    add_cyl(bm_g, (gx + 0.88, gy, gz + 0.02), 0.020, 0.017, 0.62, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=M_GUN)  # heavy barrel
    add_box(bm_g, (gx - 0.04, gy + 0.18, gz - 0.02), (0.30, 0.16, 0.20), bevel=0.006, mat_idx=M_DET, uv_box=UV_DET_STOWAGE, local_uv=True)
    add_box(bm_g, (gx - 0.34, gy, gz - 0.02), (0.06, 0.18, 0.12), bevel=0.005, mat_idx=M_GUN)  # butterfly spade grips

    # --- WHEELS (4x4 wide black off-road tires w/ deeply recessed metallic rims!) ---
    bm_wl = build_offroad_tire_bm(wheel_r, 0.31, M_TRK, M_TRIM, M_GUN, side_sign=1, segs=24, lugs=20)
    bm_wr = build_offroad_tire_bm(wheel_r, 0.31, M_TRK, M_TRIM, M_GUN, side_sign=-1, segs=24, lugs=20)

    parts = [
        ("Hull", finalize_part_obj("SM_M1151_Humvee_Hull", bm_h, US_MATS, (0, 0, 0)), (0, 0, 0), "hull"),
        ("Turret", finalize_part_obj("SM_M1151_Humvee_Turret", bm_t, US_MATS, turret_piv), turret_piv, "turret"),
        ("Gun", finalize_part_obj("SM_M1151_Humvee_Gun", bm_g, US_MATS, gun_piv), gun_piv, "gun"),
        ("Wheel_L", finalize_part_obj("SM_M1151_Humvee_Wheel_L", bm_wl, US_MATS, (0, 0, 0)), (0, 0, 0), "wheel_l"),
        ("Wheel_R", finalize_part_obj("SM_M1151_Humvee_Wheel_R", bm_wr, US_MATS, (0, 0, 0)), (0, 0, 0), "wheel_r"),
    ]
    return {
        "name": "M1151_Humvee",
        "faction": "US",
        "drive_type": "wheeled_4x4",
        "real_dims_m": {"hull_length": 4.93, "overall_length": 4.93, "width": 2.31, "height_turret": 2.58},
        "turret_offset_m": turret_piv,
        "gun_offset_m": tuple(round(gun_piv[i] - turret_piv[i], 4) for i in range(3)),
        "wheel_offsets_L": [(x, 0.96, wheel_r) for x in axles_x],
        "wheel_offsets_R": [(x, -0.96, wheel_r) for x in axles_x],
        "steer_axles": [0],
        "track_scroll_axis": None,
        "parts": parts,
    }
