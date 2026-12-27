"""Geometry builders for Families 10-12 of the Desert Storm modular RTS kit:
10. Refinery set (vertical tank, horizontal tank, pipe rack 10 m, flare stack)
11. Shipping containers (20 ft and 40 ft, 3 colour variants each, dented!)
12. Props (fuel drum cluster, ammo crate stack, pallet with jerrycans, tire pile, generator, satellite dish)
"""
from __future__ import annotations

import math
import random
import bmesh
from mathutils import Vector

from kit_geometry import (
    QUAD_OLIVE,
    QUAD_OLIVE_CLEAN,
    QUAD_RUBBER,
    QUAD_RUST,
    QUAD_WHITE,
    add_beam,
    add_box,
    add_cyl,
    add_rod,
    build_mesh_obj,
    ucx_box,
    ucx_cyl,
)


# ---------------------------------------------------------------------------
# 10A. Refinery Vertical Storage Tank (6.4 m dia x 7.6 m tall + ladder + rail)
# ---------------------------------------------------------------------------
def build_refinery_tank_vert():
    name = "SM_Refinery_TankVert"
    mats = ["MI_Kit_RefineryMetal", "MI_Kit_SteelDark", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    R = 3.20
    H = 7.40
    # Octagonal/cylindrical concrete ring pad
    add_cyl(bm, (0, 0, 0.20), R + 0.48, R + 0.42, 0.40, segs=24, mat_idx=2, bevel_caps=0.04, uv_z_min=0.0, uv_z_max=0.8)
    # Main tank shell (24 segs for smooth cylindrical read)
    add_cyl(bm, (0, 0, 0.40 + H * 0.5), R, R, H, segs=28, mat_idx=0, cap_ends=True, u_tile=2.0)
    # Stiffener wind-girder rings
    for gz in (2.5, 5.1, 7.62):
        add_cyl(bm, (0, 0, gz), R + 0.14, R + 0.14, 0.18, segs=28, mat_idx=1, cap_ends=True)
    # Shallow conical roof + central vent hatch
    add_cyl(bm, (0, 0, 0.40 + H + 0.46), R + 0.08, 0.22, 0.92, segs=28, mat_idx=0)
    add_cyl(bm, (0, 0, 0.40 + H + 0.96), 0.36, 0.36, 0.34, segs=12, mat_idx=1)
    # Side roof access manway hatch
    add_cyl(bm, (1.45, 0.9, 8.20), 0.42, 0.42, 0.32, segs=12, mat_idx=1)

    # Full perimeter top safety railing (stanchions + top rail + mid rail)
    n_posts = 20
    rail_r = R - 0.10
    z_base = 0.40 + H + 0.04
    for i in range(n_posts):
        a0 = 2.0 * math.pi * i / n_posts
        a1 = 2.0 * math.pi * (i + 1) / n_posts
        p0 = (math.cos(a0) * rail_r, math.sin(a0) * rail_r)
        p1 = (math.cos(a1) * rail_r, math.sin(a1) * rail_r)
        add_rod(bm, (p0[0], p0[1], z_base), (p0[0], p0[1], z_base + 1.08), 0.028, segs=5, mat_idx=1)
        add_rod(bm, (p0[0], p0[1], z_base + 1.06), (p1[0], p1[1], z_base + 1.06), 0.024, segs=5, mat_idx=1)
        add_rod(bm, (p0[0], p0[1], z_base + 0.56), (p1[0], p1[1], z_base + 0.56), 0.020, segs=5, mat_idx=1)

    # Exterior caged vertical access ladder along +X side!
    lx = R + 0.24
    for ly in (-0.24, 0.24):
        add_rod(bm, (lx, ly, 0.40), (lx, ly, z_base + 1.06), 0.030, segs=6, mat_idx=1)
    for k in range(22):
        rz = 0.65 + k * 0.34
        if rz <= z_base + 0.1:
            add_rod(bm, (lx, -0.24, rz), (lx, 0.24, rz), 0.018, segs=5, mat_idx=1)
    # Safety cage hoops around upper ladder
    for kz in (2.8, 3.8, 4.8, 5.8, 6.8, 7.8):
        for k in range(6):
            a0 = -math.pi * 0.65 + k * (math.pi * 1.3 / 6.0)
            a1 = -math.pi * 0.65 + (k + 1) * (math.pi * 1.3 / 6.0)
            add_rod(bm, (lx + 0.24 + math.cos(a0) * 0.42, math.sin(a0) * 0.42, kz), (lx + 0.24 + math.cos(a1) * 0.42, math.sin(a1) * 0.42, kz), 0.020, segs=5, mat_idx=1)

    # Base inlet/outlet pipe manifold (+X/+Y flank)
    for py in (-0.95, -0.45):
        add_cyl(bm, (R + 0.58, py, 1.02), 0.18, 0.18, 1.25, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=1)
        add_cyl(bm, (R + 1.15, py, 1.02), 0.26, 0.26, 0.08, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=1)
    # Valve wheel
    add_cyl(bm, (R + 0.72, -0.95, 1.48), 0.22, 0.22, 0.05, segs=10, mat_idx=1)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=42.0)
    ucx = [ucx_cyl(name, 1, (0, 0, 4.4), R + 0.2, 8.8, segs=12)]
    return obj, ucx


# ---------------------------------------------------------------------------
# 10B. Refinery Horizontal Pressurized Tank (7.4 m long x 2.4 m dia)
# ---------------------------------------------------------------------------
def build_refinery_tank_horiz():
    name = "SM_Refinery_TankHoriz"
    mats = ["MI_Kit_RefineryMetal", "MI_Kit_SteelDark", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    R = 1.20
    L = 6.20  # cylinder body + 2 dished caps -> ~7.6 m overall
    tz = 2.05

    # 3 concrete saddle cradles
    for cx in (-2.25, 0.0, 2.25):
        add_box(bm, (cx, 0, 0.62), (0.62, 2.22, 1.24), bevel=0.04, mat_idx=2, uv_z_min=0.0, uv_z_max=1.6)
        add_box(bm, (cx, 0, 0.14), (0.86, 2.58, 0.28), bevel=0.03, mat_idx=2, uv_z_min=0.0, uv_z_max=0.6)

    # Horizontal drum
    add_cyl(bm, (0, 0, tz), R, R, L, segs=24, rot=(0, math.pi * 0.5, 0), mat_idx=0, cap_ends=True)
    # Dished hemispherical end caps
    for sx in (-1, 1):
        add_cyl(bm, (sx * (L * 0.5 + 0.22), 0, tz), R if sx == -1 else R * 0.72, R * 0.72 if sx == -1 else R, 0.44, segs=20, rot=(0, math.pi * 0.5, 0), mat_idx=0)
        add_cyl(bm, (sx * (L * 0.5 + 0.52), 0, tz), R * 0.72 if sx == -1 else R * 0.28, R * 0.28 if sx == -1 else R * 0.72, 0.20, segs=18, rot=(0, math.pi * 0.5, 0), mat_idx=0)
    # Clamping steel strap bands over cradles
    for cx in (-2.25, 0.0, 2.25):
        add_cyl(bm, (cx, 0, tz), R + 0.04, R + 0.04, 0.22, segs=24, rot=(0, math.pi * 0.5, 0), mat_idx=1)

    # Top flanged manway + pressure relief valves
    add_cyl(bm, (0.95, 0, tz + R + 0.22), 0.36, 0.36, 0.44, segs=14, mat_idx=1)
    add_cyl(bm, (0.95, 0, tz + R + 0.48), 0.44, 0.44, 0.09, segs=14, mat_idx=1)
    add_cyl(bm, (-1.1, 0, tz + R + 0.28), 0.14, 0.14, 0.56, segs=10, mat_idx=1)

    # Top catwalk grating + handrail + side access ladder
    cw_z = tz + R + 0.10
    add_box(bm, (-0.3, 0.0, cw_z), (4.4, 0.78, 0.07), bevel=0.01, mat_idx=1, local_uv=True)
    for sy in (-0.37, 0.37):
        for px in (-2.4, -0.8, 0.8, 1.8):
            add_rod(bm, (px, sy, cw_z), (px, sy, cw_z + 1.02), 0.024, segs=5, mat_idx=1)
        add_rod(bm, (-2.4, sy, cw_z + 1.00), (1.8, sy, cw_z + 1.00), 0.022, segs=5, mat_idx=1)
        add_rod(bm, (-2.4, sy, cw_z + 0.52), (1.8, sy, cw_z + 0.52), 0.018, segs=5, mat_idx=1)
    # Ladder on +Y side
    for lx in (-0.22, 0.22):
        add_rod(bm, (lx - 1.4, R + 0.26, 0.05), (lx - 1.4, 0.38, cw_z + 0.96), 0.026, segs=5, mat_idx=1)
    for k in range(11):
        t = (k + 0.5) / 11.0
        add_rod(bm, (-1.62, R + 0.26 + (0.38 - (R + 0.26)) * t, 0.05 + (cw_z + 0.8 - 0.05) * t),
                (-1.18, R + 0.26 + (0.38 - (R + 0.26)) * t, 0.05 + (cw_z + 0.8 - 0.05) * t), 0.018, segs=5, mat_idx=1)
    # Front manifold stub
    add_cyl(bm, (L * 0.5 + 0.65, 0.0, 1.35), 0.16, 0.16, 0.85, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=1)
    add_cyl(bm, (L * 0.5 + 0.92, 0.0, 1.65), 0.14, 0.14, 0.68, segs=10, mat_idx=1)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=42.0)
    ucx = [ucx_box(name, 1, (0, 0, 1.75), (7.6, 2.55, 3.5))]
    return obj, ucx


# ---------------------------------------------------------------------------
# 10C. Refinery Pipe Rack 10 m (modular pipe-bridge running along Y!)
# ---------------------------------------------------------------------------
def build_refinery_piperack_10m():
    name = "SM_Refinery_PipeRack_10m"
    mats = ["MI_Kit_SteelDark", "MI_Kit_RefineryMetal", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    # 4 steel H-beam portal bents across 10.0 m (Y: -4.8..+4.8)
    bents_y = (-4.6, -1.53, 1.53, 4.6)
    hw = 1.45  # total width ~3.1 m
    h_low, h_high = 2.85, 3.95
    for by in bents_y:
        for sx in (-1, 1):
            add_box(bm, (sx * hw, by, 0.24), (0.58, 0.58, 0.48), bevel=0.03, mat_idx=2, local_uv=True)
            add_beam(bm, (sx * hw, by, 0.44), (sx * hw, by, 4.45), 0.22, 0.22, mat_idx=0, bevel=0.01)
        add_beam(bm, (-hw, by, h_low), (hw, by, h_low), 0.20, 0.20, mat_idx=0)
        add_beam(bm, (-hw, by, h_high), (hw, by, h_high), 0.20, 0.20, mat_idx=0)
        # Knee braces
        for sx in (-1, 1):
            add_beam(bm, (sx * hw, by, h_low - 0.85), (sx * (hw - 0.72), by, h_low), 0.11, 0.11, mat_idx=0)
    # Longitudinal side stringers + diagonal bracing between first & last bay
    for sx in (-1, 1):
        add_beam(bm, (sx * hw, -4.85, h_low), (sx * hw, 4.85, h_low), 0.14, 0.14, mat_idx=0)
        add_beam(bm, (sx * hw, -4.85, h_high), (sx * hw, 4.85, h_high), 0.14, 0.14, mat_idx=0)
        for y0, y1 in [(-4.6, -1.53), (1.53, 4.6)]:
            add_beam(bm, (sx * hw, y0, 0.55), (sx * hw, y1, h_low), 0.09, 0.09, mat_idx=0)
            add_beam(bm, (sx * hw, y1, 0.55), (sx * hw, y0, h_low), 0.09, 0.09, mat_idx=0)

    # 5 parallel industrial pipes of varied diameters + flanged joints!
    pipes = [
        (-1.02, h_low + 0.34, 0.23, 1),
        (-0.36, h_low + 0.30, 0.19, 0),
        (0.32, h_low + 0.38, 0.27, 1),
        (1.00, h_low + 0.28, 0.16, 1),
        (-0.45, h_high + 0.30, 0.21, 1),
        (0.48, h_high + 0.28, 0.17, 0),
    ]
    for px, pz, pr, mi in pipes:
        add_cyl(bm, (0, 0, pz), pr, pr, 10.0, segs=12, rot=(math.pi * 0.5, 0, 0), mat_idx=mi)
        for fy in (-3.2, 0.0, 3.2):
            add_cyl(bm, (px, fy, pz), pr + 0.075, pr + 0.075, 0.10, segs=12, rot=(math.pi * 0.5, 0, 0), mat_idx=0)

    # Overhead perforated cable tray on right upper tier
    add_box(bm, (1.05, 0.0, h_high + 0.14), (0.48, 10.0, 0.09), mat_idx=0, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=40.0)
    # 3 hulls: 2 side stanchion rows + overhead pipe bridge deck -> units can drive/walk UNDER!
    ucx = [
        ucx_box(name, 1, (-hw, 0, 2.2), (0.48, 9.8, 4.4)),
        ucx_box(name, 2, (hw, 0, 2.2), (0.48, 9.8, 4.4)),
        ucx_box(name, 3, (0, 0, 3.6), (3.1, 10.0, 1.5)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 10D. Refinery Small Flare Stack (13.4 m tall lattice tower + burner tip)
# ---------------------------------------------------------------------------
def build_refinery_flarestack():
    name = "SM_Refinery_FlareStack"
    mats = ["MI_Kit_SteelDark", "MI_Kit_RefineryMetal", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    # Concrete base pad
    add_cyl(bm, (0, 0, 0.25), 1.55, 1.42, 0.50, segs=8, mat_idx=2)
    # Central vertical flare riser pipe (13.0 m)
    add_cyl(bm, (0, 0, 6.70), 0.26, 0.22, 12.60, segs=16, mat_idx=1)
    # Flared refractory burner tip + wind shroud!
    add_cyl(bm, (0, 0, 13.05), 0.30, 0.44, 0.85, segs=16, mat_idx=0)
    add_cyl(bm, (0, 0, 13.48), 0.48, 0.48, 0.24, segs=14, mat_idx=0)
    # Lower knock-out drum stub beside stack
    add_cyl(bm, (0.95, 0.0, 1.25), 0.46, 0.46, 1.75, segs=12, mat_idx=1)
    add_rod(bm, (0.95, 0.0, 2.15), (0.0, 0.0, 2.55), 0.14, segs=8, mat_idx=0)

    # 3-leg tapered steel lattice truss tower surrounding riser up to 11.4 m
    tiers = 7
    h_top = 11.4
    for leg in range(3):
        a = leg * (2.0 * math.pi / 3.0)
        p0 = (math.cos(a) * 1.15, math.sin(a) * 1.15, 0.45)
        p1 = (math.cos(a) * 0.52, math.sin(a) * 0.52, h_top)
        add_rod(bm, p0, p1, 0.055, segs=6, mat_idx=0)

    for ti in range(tiers):
        z0 = 0.45 + ti * (h_top - 0.45) / tiers
        z1 = 0.45 + (ti + 1) * (h_top - 0.45) / tiers
        r0 = 1.15 + (0.52 - 1.15) * (ti / tiers)
        r1 = 1.15 + (0.52 - 1.15) * ((ti + 1) / tiers)
        for leg in range(3):
            a0 = leg * (2.0 * math.pi / 3.0)
            a1 = ((leg + 1) % 3) * (2.0 * math.pi / 3.0)
            pa0 = (math.cos(a0) * r0, math.sin(a0) * r0, z0)
            pb0 = (math.cos(a1) * r0, math.sin(a1) * r0, z0)
            pa1 = (math.cos(a0) * r1, math.sin(a0) * r1, z1)
            pb1 = (math.cos(a1) * r1, math.sin(a1) * r1, z1)
            add_rod(bm, pa1, pb1, 0.032, segs=5, mat_idx=0)
            add_rod(bm, pa0, pb1, 0.025, segs=4, mat_idx=0)
            add_rod(bm, pb0, pa1, 0.025, segs=4, mat_idx=0)

    # Small pilot platform at Z=11.4 + safety rails
    add_cyl(bm, (0, 0, h_top), 0.92, 0.92, 0.08, segs=12, mat_idx=0)
    for k in range(8):
        a0 = 2.0 * math.pi * k / 8
        a1 = 2.0 * math.pi * (k + 1) / 8
        add_rod(bm, (math.cos(a0) * 0.88, math.sin(a0) * 0.88, h_top), (math.cos(a0) * 0.88, math.sin(a0) * 0.88, h_top + 0.95), 0.022, segs=4, mat_idx=0)
        add_rod(bm, (math.cos(a0) * 0.88, math.sin(a0) * 0.88, h_top + 0.95), (math.cos(a1) * 0.88, math.sin(a1) * 0.88, h_top + 0.95), 0.020, segs=4, mat_idx=0)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=38.0)
    ucx = [
        ucx_cyl(name, 1, (0, 0, 1.5), 1.45, 3.0, segs=8),
        ucx_cyl(name, 2, (0, 0, 8.2), 0.72, 10.6, segs=8),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 11. Shipping Containers (20 ft & 40 ft, 3 colors, REAL dents & door bars!)
# ---------------------------------------------------------------------------
def build_container(length_ft: int, color_tag: str):
    name = f"SM_Container{length_ft}_{color_tag}"
    mat_map = {
        "Tan": "MI_Kit_Container_Tan",
        "Green": "MI_Kit_Container_Green",
        "RustRed": "MI_Kit_Container_RustRed",
    }
    mats = [mat_map[color_tag], "MI_Kit_SteelDark"]
    bm = bmesh.new()
    L = 6.06 if length_ft == 20 else 12.19
    W, H = 2.44, 2.59
    hx, hy = L * 0.5, W * 0.5
    rng = random.Random(length_ft * 100 + hash(color_tag) % 97)

    # Subdivided corrugated main shell so we can dent vertices authentically!
    nx = 12 if length_ft == 20 else 20
    ny = 4
    nz = 6
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.scale(bm, vec=(L - 0.14, W - 0.10, H - 0.14), verts=bm.verts)
    bmesh.ops.translate(bm, vec=(0, 0, H * 0.5), verts=bm.verts)
    bmesh.ops.subdivide_edges(bm, edges=list(bm.edges), cuts=6 if length_ft == 20 else 7, use_grid_fill=True)

    # Apply subtle realistic shipping dents/creases on side walls and roof!
    dents = [(rng.uniform(-hx * 0.7, hx * 0.7), rng.choice([-1, 1]) * hy, rng.uniform(0.6, 2.1), rng.uniform(0.06, 0.11), rng.uniform(0.7, 1.3)) for _ in range(4 if length_ft == 20 else 7)]
    dents.append((rng.uniform(-hx * 0.5, hx * 0.5), rng.uniform(-0.4, 0.4), H, 0.08, 1.2))
    uv_layer = bm.loops.layers.uv.verify()
    for v in bm.verts:
        p = v.co
        for dx, dy, dz, amp, rad in dents:
            dist = math.sqrt((p.x - dx) ** 2 + (p.y - dy) ** 2 + (p.z - dz) ** 2)
            if dist < rad:
                fall = (1.0 - dist / rad) ** 2
                if abs(dy) > 0.8:
                    p.y -= math.copysign(amp * fall, dy)
                elif dz > H - 0.2:
                    p.z -= amp * fall

    for f in bm.faces:
        f.material_index = 0
        n = f.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            p = loop.vert.co
            if az > 0.65:
                loop[uv_layer].uv = ((p.x + hx) / L * (1.0 if length_ft == 20 else 2.0), (p.y + hy) / W)
            elif ay >= ax:
                loop[uv_layer].uv = ((p.x + hx) / L * (1.0 if length_ft == 20 else 2.0), max(0.01, min(0.99, p.z / H)))
            else:
                loop[uv_layer].uv = ((p.y + hy) / W, max(0.01, min(0.99, p.z / H)))

    # Heavy corner posts, top/bottom structural rails, ISO corner castings
    for sx in (-1, 1):
        for sy in (-1, 1):
            add_box(bm, (sx * (hx - 0.08), sy * (hy - 0.08), H * 0.5), (0.16, 0.16, H), bevel=0.012, mat_idx=0, local_uv=True)
            for sz in (0.10, H - 0.10):
                add_box(bm, (sx * (hx - 0.08), sy * (hy - 0.08), sz), (0.20, 0.20, 0.18), bevel=0.015, mat_idx=1, local_uv=True)
    for sy in (-1, 1):
        add_box(bm, (0, sy * (hy - 0.06), 0.08), (L, 0.14, 0.16), bevel=0.01, mat_idx=0, local_uv=True)
        add_box(bm, (0, sy * (hy - 0.06), H - 0.08), (L, 0.14, 0.16), bevel=0.01, mat_idx=0, local_uv=True)

    # Front (+X) cargo double-doors with 4 vertical locking bars & handles!
    for sy in (-1, 1):
        add_box(bm, (hx - 0.02, sy * 0.54, H * 0.5), (0.08, 1.04, H - 0.30), bevel=0.01, mat_idx=0, local_uv=True)
    for ly in (-0.82, -0.28, 0.28, 0.82):
        add_rod(bm, (hx + 0.04, ly, 0.20), (hx + 0.04, ly, H - 0.20), 0.022, segs=6, mat_idx=1)
        add_box(bm, (hx + 0.06, ly, 1.05), (0.05, 0.16, 0.05), mat_idx=1, local_uv=True)

    # Rear slight recessed stiffener framing
    add_box(bm, (-hx + 0.02, 0, H * 0.5), (0.06, W - 0.30, H - 0.30), bevel=0.01, mat_idx=0, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=32.0)
    ucx = [ucx_box(name, 1, (0, 0, H * 0.5), (L, W, H))]
    return obj, ucx


# ---------------------------------------------------------------------------
# 12. Props (Fuel drums, Ammo crates, Pallet + Jerrycans, Tire pile, Generator, Sat dish)
# ---------------------------------------------------------------------------
def _add_drum(bm: bmesh.types.BMesh, center, rot=(0, 0, 0), uv_box=QUAD_RUST):
    # Classic 55-gallon ribbed steel drum: 0.58 m dia x 0.89 m tall (12 segs keeps 5-drum cluster <=1.5k!)
    add_cyl(bm, center, 0.29, 0.29, 0.88, segs=12, rot=rot, mat_idx=0, bevel_caps=0.015, uv_box=uv_box)
    from mathutils import Euler, Matrix
    xf = Matrix.Translation(Vector(center)) @ Euler(rot, "XYZ").to_matrix().to_4x4()
    for rz in (-0.42, -0.15, 0.15, 0.42):
        p = xf @ Vector((0, 0, rz))
        add_cyl(bm, p, 0.306, 0.306, 0.042, segs=12, rot=rot, mat_idx=0, uv_box=uv_box)
    # 2 top bung plugs
    for bx in (-0.13, 0.13):
        p = xf @ Vector((bx, 0.04, 0.455))
        add_cyl(bm, p, 0.032, 0.032, 0.03, segs=6, rot=rot, mat_idx=1)


def build_prop_drum_cluster():
    name = "SM_Prop_DrumCluster"
    mats = ["MI_Kit_Props", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # 4 upright drums + 1 knocked on its side (classic ref6 frontline silhouette!)
    _add_drum(bm, (-0.34, -0.32, 0.44), (0.02, -0.01, 0.3), QUAD_RUST)
    _add_drum(bm, (0.28, -0.26, 0.44), (0.0, 0.02, 1.4), QUAD_OLIVE)
    _add_drum(bm, (-0.18, 0.30, 0.44), (-0.02, 0.01, 2.2), QUAD_RUST)
    _add_drum(bm, (0.44, 0.32, 0.44), (0.0, 0.0, 0.8), QUAD_OLIVE)
    _add_drum(bm, (-0.86, 0.16, 0.305), (math.pi * 0.5, 0.15, 0.65), QUAD_RUST)
    obj = build_mesh_obj(name, bm, mats, smooth_deg=42.0)
    ucx = [
        ucx_box(name, 1, (0.06, 0.0, 0.45), (1.35, 1.25, 0.90)),
        ucx_box(name, 2, (-0.86, 0.16, 0.31), (0.68, 0.92, 0.62)),
    ]
    return obj, ucx


def build_prop_ammo_crates():
    name = "SM_Prop_AmmoCrates"
    mats = ["MI_Kit_Wood", "MI_Kit_Props", "MI_Kit_SteelDark"]
    bm = bmesh.new()

    def _crate(pos, sz, yaw):
        cx, cy, cz = pos
        sx, sy, sz_ = sz
        add_box(bm, (cx, cy, cz), (sx, sy, sz_), rot=(0, 0, yaw), bevel=0.012, mat_idx=0, local_uv=True)
        # Raised end battens & metal corner latches
        from mathutils import Euler, Matrix
        xf = Matrix.Translation(Vector(pos)) @ Euler((0, 0, yaw), "XYZ").to_matrix().to_4x4()
        for side in (-1, 1):
            p = xf @ Vector((side * (sx * 0.5 - 0.045), 0, 0))
            add_box(bm, p, (0.07, sy + 0.03, sz_ + 0.02), rot=(0, 0, yaw), bevel=0.006, mat_idx=0, local_uv=True)
            pl = xf @ Vector((0, side * (sy * 0.5 + 0.01), sz_ * 0.25))
            add_box(bm, pl, (0.09, 0.025, 0.11), rot=(0, 0, yaw), mat_idx=2, local_uv=True)

    _crate((-0.32, -0.18, 0.20), (0.94, 0.48, 0.40), 0.08)
    _crate((0.30, 0.12, 0.20), (0.86, 0.46, 0.40), -0.18)
    _crate((-0.26, -0.14, 0.56), (0.82, 0.42, 0.32), 0.22)
    _crate((0.34, 0.14, 0.54), (0.52, 0.38, 0.28), -0.35)
    # Small olive steel .50-cal ammo tin on top!
    add_box(bm, (-0.18, -0.06, 0.81), (0.31, 0.16, 0.19), rot=(0, 0, 0.45), bevel=0.008, mat_idx=1, uv_box=QUAD_OLIVE)
    add_box(bm, (-0.18, -0.06, 0.915), (0.20, 0.04, 0.03), rot=(0, 0, 0.45), mat_idx=2, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [ucx_box(name, 1, (0.0, 0.0, 0.44), (1.52, 1.05, 0.88))]
    return obj, ucx


def build_prop_pallet_jerrycans():
    name = "SM_Prop_PalletJerrycans"
    mats = ["MI_Kit_Wood", "MI_Kit_Props", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # EUR pallet 1.24 x 0.90 x 0.14 m
    for sx in (-0.54, 0.0, 0.54):
        for sy in (-0.36, 0.0, 0.36):
            add_box(bm, (sx, sy, 0.055), (0.12, 0.12, 0.11), bevel=0.006, mat_idx=0, local_uv=True)
    for sy in (-0.34, -0.17, 0.0, 0.17, 0.34):
        add_box(bm, (0, sy, 0.125), (1.24, 0.13, 0.028), bevel=0.005, mat_idx=0, local_uv=True)
    for sx in (-0.54, 0.0, 0.54):
        add_box(bm, (sx, 0, 0.012), (0.12, 0.86, 0.024), mat_idx=0, local_uv=True)

    # 6 military jerrycans (0.34 x 0.17 x 0.47 m) on pallet
    cans = [
        (-0.34, -0.18, 0.08, QUAD_OLIVE),
        (-0.04, -0.16, -0.05, QUAD_OLIVE),
        (0.28, -0.20, 0.12, QUAD_RUST),
        (-0.32, 0.18, -0.10, QUAD_OLIVE),
        (0.02, 0.18, 0.04, QUAD_RUST),
        (0.32, 0.16, -0.18, QUAD_OLIVE),
    ]
    for cx, cy, yaw, uvb in cans:
        add_box(bm, (cx, cy, 0.14 + 0.22), (0.34, 0.17, 0.44), rot=(0, 0, yaw), bevel=0.022, mat_idx=1, uv_box=uvb)
        # Embossed X grip panel feel + triple-handle top bar + angled spout cap
        add_box(bm, (cx, cy, 0.14 + 0.46), (0.28, 0.10, 0.045), rot=(0, 0, yaw), bevel=0.008, mat_idx=1, uv_box=uvb)
        add_cyl(bm, (cx + math.cos(yaw) * 0.12, cy + math.sin(yaw) * 0.12, 0.14 + 0.465), 0.028, 0.028, 0.05, segs=6, mat_idx=2)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [ucx_box(name, 1, (0, 0, 0.31), (1.28, 0.92, 0.62))]
    return obj, ucx


def build_prop_tire_pile():
    name = "SM_Prop_TirePile"
    mats = ["MI_Kit_Props"]
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()

    def _torus_tire(center, rot=(0, 0, 0), R_maj=0.33, R_min=0.145, seg_maj=14, seg_min=8):
        from mathutils import Euler, Matrix
        xf = Matrix.Translation(Vector(center)) @ Euler(rot, "XYZ").to_matrix().to_4x4()
        rings = []
        for i in range(seg_maj):
            theta = 2.0 * math.pi * i / seg_maj
            ct, st = math.cos(theta), math.sin(theta)
            ring = []
            for j in range(seg_min):
                phi = 2.0 * math.pi * j / seg_min
                cp, sp = math.cos(phi), math.sin(phi)
                # Slightly boxy heavy off-road tire cross-section
                rr = R_maj + R_min * (0.95 * cp)
                zz = R_min * 0.85 * sp
                p = xf @ Vector((ct * rr, st * rr, zz))
                ring.append(bm.verts.new(p))
            rings.append(ring)
        u0, v0, u1, v1 = QUAD_RUBBER
        for i in range(seg_maj):
            inext = (i + 1) % seg_maj
            for j in range(seg_min):
                jnext = (j + 1) % seg_min
                f = bm.faces.new((rings[i][j], rings[inext][j], rings[inext][jnext], rings[i][jnext]))
                f.material_index = 0
                for loop, (uu, vv) in zip(f.loops, [(i / seg_maj, j / seg_min), ((i + 1) / seg_maj, j / seg_min), ((i + 1) / seg_maj, (j + 1) / seg_min), (i / seg_maj, (j + 1) / seg_min)]):
                    loop[uv_layer].uv = (u0 + (uu % 1.0) * (u1 - u0), v0 + (vv % 1.0) * (v1 - v0))

    # Messy stacked combat pile of 6 off-road tires
    _torus_tire((-0.36, -0.22, 0.125), (0.02, 0.0, 0.2))
    _torus_tire((0.40, -0.18, 0.125), (0.0, -0.02, 0.8))
    _torus_tire((0.02, 0.44, 0.125), (0.0, 0.0, 1.5))
    _torus_tire((-0.18, 0.02, 0.365), (0.06, 0.04, 0.5))
    _torus_tire((0.28, 0.12, 0.42), (0.35, -0.28, 1.1))
    _torus_tire((-0.44, 0.32, 0.40), (math.radians(68), 0.2, 0.55))

    obj = build_mesh_obj(name, bm, mats, smooth_deg=55.0)
    ucx = [ucx_cyl(name, 1, (0.0, 0.06, 0.36), 0.88, 0.72, segs=8)]
    return obj, ucx


def build_prop_generator():
    name = "SM_Prop_Generator"
    mats = ["MI_Kit_Props", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # Skid base frame 2.15 m x 1.08 m
    for sy in (-0.44, 0.44):
        add_box(bm, (0, sy, 0.09), (2.22, 0.12, 0.18), bevel=0.015, mat_idx=1, local_uv=True)
    add_box(bm, (0, 0, 0.16), (2.06, 1.04, 0.08), bevel=0.015, mat_idx=1, local_uv=True)
    # Main bevelled olive tactical diesel canopy
    add_box(bm, (0, 0, 0.76), (1.96, 0.98, 1.12), bevel=0.04, mat_idx=0, uv_box=QUAD_OLIVE)
    # Sloped rain roof cap (clean olive band so no yellow stripe cuts across roof!)
    add_box(bm, (0, 0, 1.34), (2.04, 1.06, 0.08), bevel=0.02, mat_idx=0, uv_box=QUAD_OLIVE_CLEAN)
    # Side ventilation louvers (crisp dark recessed bars!)
    for sy in (-1, 1):
        for lx in (-0.52, -0.30, -0.08, 0.14):
            add_box(bm, (lx, sy * 0.50, 0.76), (0.12, 0.04, 0.56), mat_idx=1, local_uv=True)
    # Front (+X) control panel door (off-white recessed gauge board)
    add_box(bm, (0.99, 0.0, 0.78), (0.04, 0.72, 0.78), bevel=0.01, mat_idx=0, uv_box=QUAD_WHITE)
    for gy in (-0.18, 0.18):
        add_cyl(bm, (1.02, gy, 0.95), 0.075, 0.075, 0.03, segs=10, rot=(0, math.pi * 0.5, 0), mat_idx=1)
    # Overhead exhaust muffler & angled rain-cap pipe
    add_cyl(bm, (-0.36, 0.0, 1.48), 0.11, 0.11, 0.68, segs=12, rot=(0, math.pi * 0.5, 0), mat_idx=1)
    add_cyl(bm, (-0.64, 0.0, 1.72), 0.045, 0.045, 0.44, segs=8, mat_idx=1)
    # Fuel tank filler cap + center lifting eye
    add_cyl(bm, (0.58, 0.28, 1.41), 0.055, 0.055, 0.08, segs=8, mat_idx=1)
    add_box(bm, (0.0, 0.0, 1.46), (0.18, 0.05, 0.16), bevel=0.01, mat_idx=1, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [ucx_box(name, 1, (0, 0, 0.72), (2.22, 1.08, 1.44))]
    return obj, ucx


def build_prop_sat_dish():
    name = "SM_Prop_SatDish"
    mats = ["MI_Kit_Props", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # Heavy tripod / ballast pad mast base
    add_cyl(bm, (0, 0, 0.08), 0.56, 0.52, 0.16, segs=10, mat_idx=1)
    for k in range(3):
        a = k * (2.0 * math.pi / 3.0)
        add_beam(bm, (math.cos(a) * 0.58, math.sin(a) * 0.58, 0.06), (math.cos(a) * 0.12, math.sin(a) * 0.12, 0.92), 0.05, 0.05, mat_idx=1)
        add_box(bm, (math.cos(a) * 0.62, math.sin(a) * 0.62, 0.04), (0.16, 0.16, 0.08), mat_idx=1, local_uv=True)
    # Vertical azimuth mast + elevation yoke
    add_cyl(bm, (0, 0, 0.68), 0.075, 0.065, 1.24, segs=10, mat_idx=1)
    add_box(bm, (0, 0, 1.32), (0.24, 0.28, 0.22), bevel=0.02, mat_idx=1, local_uv=True)

    # Concave parabolic dish pointing upward & forward (+X, 34° elevation)
    dish_c = Vector((0.06, 0.0, 1.54))
    tilt = math.radians(56)  # face normal tilts toward +X,+Z
    from mathutils import Euler, Matrix
    xf = Matrix.Translation(dish_c) @ Euler((0, tilt, 0), "XYZ").to_matrix().to_4x4()
    segs_a = 18
    rings_r = [(0.0, -0.22), (0.28, -0.18), (0.56, -0.06), (0.82, 0.14)]
    # Front concave + thin rear shell for solid silhouette from any RTS angle
    uv_layer = bm.loops.layers.uv.verify()
    u0, v0, u1, v1 = QUAD_WHITE
    for side_off, rev in [(0.0, False), (-0.045, True)]:
        ring_verts = []
        for rr, zz in rings_r:
            rv = []
            for i in range(segs_a):
                a = 2.0 * math.pi * i / segs_a
                rv.append(bm.verts.new(xf @ Vector((math.cos(a) * rr, math.sin(a) * rr, zz + side_off))))
            ring_verts.append(rv)
        for ri in range(len(rings_r) - 1):
            r0, r1 = ring_verts[ri], ring_verts[ri + 1]
            for i in range(segs_a):
                inext = (i + 1) % segs_a
                quad = (r0[i], r0[inext], r1[inext], r1[i]) if rev else (r0[i], r1[i], r1[inext], r0[inext])
                f = bm.faces.new(quad)
                f.material_index = 0
                for loop in f.loops:
                    loop[uv_layer].uv = (u0 + (i / segs_a) * (u1 - u0), v0 + (ri / 3.0) * (v1 - v0))
    # Rim ring connecting front & back
    # 3 feed-horn struts converging on LNB head!
    lnb = xf @ Vector((0.0, 0.0, 0.68))
    for k in range(3):
        a = k * (2.0 * math.pi / 3.0) + 0.5
        base_p = xf @ Vector((math.cos(a) * 0.78, math.sin(a) * 0.78, 0.12))
        add_rod(bm, base_p, lnb, 0.018, segs=5, mat_idx=1)
    add_cyl(bm, lnb, 0.065, 0.045, 0.18, segs=8, rot=(0, tilt, 0), mat_idx=1)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=48.0)
    ucx = [ucx_cyl(name, 1, (0.04, 0.0, 1.15), 0.78, 2.30, segs=8)]
    return obj, ucx
