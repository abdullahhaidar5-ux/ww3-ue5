"""Geometry builders for Families 1-9 of the Desert Storm modular RTS kit:
1. Compound perimeter wall (straight, corner, gate, breached)
2. Precast concrete T-wall / Bremer barrier 3.6 m
3. Hesco bastions (single, 3-in-a-row, corner)
4. Sandbag walls (straight 2.2 m, curved 90 deg, MG nest ring)
5. Czech hedgehog + concertina wire coil 5 m
6. Two-storey ME house (intact, ruined)
7. Single-storey mud-brick house with courtyard + timber roof + sandbag parapet
8. GP Medium tent + Quonset hangar
9. Wooden guard watchtower with sandbag parapet
"""
from __future__ import annotations

import math
import random
import bmesh
from mathutils import Vector

from kit_geometry import (
    QUAD_WHITE,
    add_beam,
    add_box,
    add_cyl,
    add_extruded_poly,
    add_pillow_sandbag,
    add_rod,
    build_mesh_obj,
    ucx_box,
    ucx_cyl,
)


# ---------------------------------------------------------------------------
# 1. Compound Perimeter Walls (whitewashed plaster over block, outer face +X)
# ---------------------------------------------------------------------------
def build_compound_wall_straight():
    name = "SM_CompoundWall_Straight"
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    # Main body 4.0 m long (Y: -2..+2), 0.34 m thick (X), 2.32 m tall
    add_box(bm, (0, 0, 1.16), (0.34, 3.88, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.28)
    # Projecting plinth base
    add_box(bm, (0, 0, 0.14), (0.44, 4.00, 0.28), bevel=0.025, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6, uv_scale_u=0.35)
    # Projecting stone coping cap
    add_box(bm, (0, 0, 2.36), (0.44, 4.02, 0.12), bevel=0.025, mat_idx=1, uv_z_min=1.9, uv_z_max=2.45, uv_scale_u=0.35)
    # Subtle relief molding strip
    add_box(bm, (0, 0, 1.88), (0.39, 3.92, 0.08), bevel=0.012, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.28)
    # End pilasters (Y = -1.78, +1.78) + mid subtle buttress
    for py, pw in [(-1.78, 0.44), (1.78, 0.44), (0.0, 0.36)]:
        add_box(bm, (0, py, 1.22), (0.48 if abs(py) > 0.5 else 0.42, pw, 2.44), bevel=0.025, mat_idx=0, uv_z_min=0.0, uv_z_max=2.55, uv_scale_u=0.35)
        add_box(bm, (0, py, 2.48), (0.54 if abs(py) > 0.5 else 0.48, pw + 0.06, 0.10), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.6, uv_scale_u=0.35)
    # Weep holes / drain spouts near bottom
    for dy in (-0.95, 0.95):
        add_box(bm, (0.18, dy, 0.42), (0.08, 0.14, 0.08), bevel=0.01, mat_idx=1, uv_z_min=0.0, uv_z_max=2.0)

    obj = build_mesh_obj(name, bm, mats)
    ucx = [ucx_box(name, 1, (0, 0, 1.24), (0.46, 4.00, 2.48))]
    return obj, ucx


def build_compound_wall_corner():
    name = "SM_CompoundWall_Corner"
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_ConcreteWall"]
    bm = bmesh.new()
    # L-corner bounding box roughly X:[-1.1..+1.1], Y:[-1.1..+1.1] -> pivot at base centre!
    # Corner pier at (+0.88, +0.88); arm1 runs along -Y at X=+0.88; arm2 runs along -X at Y=+0.88
    cx, cy = 0.88, 0.88
    # Corner pier
    add_box(bm, (cx, cy, 1.24), (0.52, 0.52, 2.48), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=2.58, uv_scale_u=0.35)
    add_box(bm, (cx, cy, 2.52), (0.60, 0.60, 0.11), bevel=0.025, mat_idx=1, uv_z_min=2.0, uv_z_max=2.65)
    add_box(bm, (cx, cy, 0.14), (0.58, 0.58, 0.28), bevel=0.02, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6)

    # Arm along Y (from -1.10 to +0.88 -> len 1.98, center y=-0.11, x=+0.88)
    add_box(bm, (cx, -0.11, 1.16), (0.34, 1.98, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.30)
    add_box(bm, (cx, -0.11, 0.14), (0.44, 2.04, 0.28), bevel=0.02, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6)
    add_box(bm, (cx, -0.11, 2.36), (0.44, 2.04, 0.12), bevel=0.025, mat_idx=1, uv_z_min=1.9, uv_z_max=2.45)
    add_box(bm, (cx, -0.11, 1.88), (0.39, 1.98, 0.08), bevel=0.01, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45)
    add_box(bm, (cx, -0.96, 1.22), (0.46, 0.36, 2.44), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.55)
    add_box(bm, (cx, -0.96, 2.48), (0.52, 0.42, 0.10), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.6)

    # Arm along X (from -1.10 to +0.88 -> len 1.98, center x=-0.11, y=+0.88)
    add_box(bm, (-0.11, cy, 1.16), (1.98, 0.34, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.30)
    add_box(bm, (-0.11, cy, 0.14), (2.04, 0.44, 0.28), bevel=0.02, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6)
    add_box(bm, (-0.11, cy, 2.36), (2.04, 0.44, 0.12), bevel=0.025, mat_idx=1, uv_z_min=1.9, uv_z_max=2.45)
    add_box(bm, (-0.11, cy, 1.88), (1.98, 0.39, 0.08), bevel=0.01, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45)
    add_box(bm, (-0.96, cy, 1.22), (0.36, 0.46, 2.44), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.55)
    add_box(bm, (-0.96, cy, 2.48), (0.42, 0.52, 0.10), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.6)

    obj = build_mesh_obj(name, bm, mats)
    # 2 convex hulls so interior courtyard corner stays walkable!
    ucx = [
        ucx_box(name, 1, (cx, -0.05, 1.24), (0.48, 2.24, 2.48)),
        ucx_box(name, 2, (-0.12, cy, 1.24), (2.00, 0.48, 2.48)),
    ]
    return obj, ucx


def build_compound_wall_gate():
    name = "SM_CompoundWall_Gate"
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_ConcreteWall", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # 4.6 m span (Y: -2.3..+2.3), 2.6 m clear opening (Y: -1.3..+1.3)
    for side in (-1, 1):
        # Outer short wing wall
        add_box(bm, (0, side * 1.98, 1.16), (0.34, 0.64, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.35)
        add_box(bm, (0, side * 1.98, 0.14), (0.44, 0.72, 0.28), bevel=0.02, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6)
        add_box(bm, (0, side * 1.98, 2.36), (0.44, 0.72, 0.12), bevel=0.02, mat_idx=1, uv_z_min=1.9, uv_z_max=2.45)
        # Heavy gate pier
        py = side * 1.48
        add_box(bm, (0, py, 1.40), (0.64, 0.56, 2.80), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=2.9)
        add_box(bm, (0, py, 0.18), (0.72, 0.64, 0.36), bevel=0.025, mat_idx=1, uv_z_min=0.0, uv_z_max=0.6)
        add_box(bm, (0, py, 2.86), (0.76, 0.68, 0.14), bevel=0.03, mat_idx=1, uv_z_min=2.2, uv_z_max=3.0)
        add_box(bm, (0, py, 2.97), (0.58, 0.52, 0.09), bevel=0.025, mat_idx=1, uv_z_min=2.2, uv_z_max=3.0)
        # Steel gate leaf swung open ~108 deg outward (+X)
        ang = side * math.radians(18)  # pointing outward into +X with slight splay
        gx0, gy0 = 0.24, side * 1.24
        dx, dy = math.cos(ang), math.sin(ang)
        leaf_len = 1.22
        cx_l = gx0 + dx * leaf_len * 0.5
        cy_l = gy0 + dy * leaf_len * 0.5
        # Solid lower steel panel + open ribbed upper frame
        add_box(bm, (cx_l, cy_l, 0.58), (leaf_len, 0.06, 1.00), rot=(0, 0, ang), bevel=0.01, mat_idx=2, local_uv=True)
        add_beam(bm, (gx0, gy0, 0.10), (gx0, gy0, 2.08), 0.07, 0.07, mat_idx=2)
        ex, ey = gx0 + dx * leaf_len, gy0 + dy * leaf_len
        add_beam(bm, (ex, ey, 0.10), (ex, ey, 2.08), 0.06, 0.06, mat_idx=2)
        add_beam(bm, (gx0, gy0, 2.04), (ex, ey, 2.04), 0.06, 0.06, mat_idx=2)
        add_beam(bm, (gx0, gy0, 1.10), (ex, ey, 1.10), 0.06, 0.06, mat_idx=2)
        # Vertical bars in upper half
        for k in range(1, 6):
            t = k / 6.0
            bx, by = gx0 + dx * leaf_len * t, gy0 + dy * leaf_len * t
            add_rod(bm, (bx, by, 1.08), (bx, by, 2.04), 0.014, segs=6, mat_idx=2)
        # Diagonal brace on lower panel
        add_beam(bm, (gx0, gy0, 0.14), (ex, ey, 1.06), 0.04, 0.08, mat_idx=2)
        # Hinges
        for hz in (0.45, 1.68):
            add_cyl(bm, (0.20, side * 1.24, hz), 0.032, 0.032, 0.12, segs=8, mat_idx=2)

    # Low concrete threshold strip across opening
    add_box(bm, (0, 0, 0.03), (0.50, 2.46, 0.06), bevel=0.015, mat_idx=1, uv_z_min=0.0, uv_z_max=0.5)

    obj = build_mesh_obj(name, bm, mats)
    # Two separate convex hulls for piers + wing walls -> CLEAR walkable opening in middle!
    ucx = [
        ucx_box(name, 1, (0, -1.78, 1.45), (0.68, 1.12, 2.90)),
        ucx_box(name, 2, (0, 1.78, 1.45), (0.68, 1.12, 2.90)),
    ]
    return obj, ucx


def build_compound_wall_breached():
    name = "SM_CompoundWall_Breached"
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_PlasterRuined", "MI_Kit_ConcreteWall", "MI_Kit_SteelDark", "MI_Kit_SandFill"]
    bm = bmesh.new()
    rng = random.Random(101)
    # Left intact section (Y: -2.0 .. -0.78)
    add_box(bm, (0, -1.42, 1.16), (0.34, 1.20, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.30)
    add_box(bm, (0, -1.42, 0.14), (0.44, 1.28, 0.28), bevel=0.02, mat_idx=2, uv_z_min=0.0, uv_z_max=0.6)
    add_box(bm, (0, -1.42, 2.36), (0.44, 1.26, 0.12), bevel=0.02, mat_idx=2, uv_z_min=1.9, uv_z_max=2.45)
    add_box(bm, (0, -1.78, 1.22), (0.48, 0.44, 2.44), bevel=0.025, mat_idx=0, uv_z_min=0.0, uv_z_max=2.55)
    add_box(bm, (0, -1.78, 2.48), (0.54, 0.50, 0.10), bevel=0.02, mat_idx=2, uv_z_min=2.0, uv_z_max=2.6)

    # Right intact section (Y: +0.92 .. +2.0)
    add_box(bm, (0, 1.48, 1.16), (0.34, 1.06, 2.32), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.45, uv_scale_u=0.30)
    add_box(bm, (0, 1.48, 0.14), (0.44, 1.14, 0.28), bevel=0.02, mat_idx=2, uv_z_min=0.0, uv_z_max=0.6)
    add_box(bm, (0, 1.48, 2.36), (0.44, 1.12, 0.12), bevel=0.02, mat_idx=2, uv_z_min=1.9, uv_z_max=2.45)
    add_box(bm, (0, 1.78, 1.22), (0.48, 0.44, 2.44), bevel=0.025, mat_idx=0, uv_z_min=0.0, uv_z_max=2.55)
    add_box(bm, (0, 1.78, 2.48), (0.54, 0.50, 0.10), bevel=0.02, mat_idx=2, uv_z_min=2.0, uv_z_max=2.6)

    # Stepped ragged broken block teeth along breach edges (scorched/ruined mat)
    left_steps = [(-0.78, 1.95), (-0.64, 1.50), (-0.52, 1.05), (-0.36, 0.65), (-0.22, 0.42)]
    for sy, sh in left_steps:
        add_box(bm, (rng.uniform(-0.02, 0.02), sy, sh * 0.5), (0.35, 0.28, sh), bevel=0.025, mat_idx=1, uv_z_min=0.0, uv_z_max=2.2)
    right_steps = [(0.92, 2.02), (0.76, 1.62), (0.62, 1.18), (0.48, 0.72), (0.34, 0.45)]
    for sy, sh in right_steps:
        add_box(bm, (rng.uniform(-0.02, 0.02), sy, sh * 0.5), (0.35, 0.26, sh), bevel=0.025, mat_idx=1, uv_z_min=0.0, uv_z_max=2.2)

    # Low jagged broken sill remaining in breach center
    add_box(bm, (0, 0.06, 0.16), (0.42, 0.85, 0.32), bevel=0.03, mat_idx=1, uv_z_min=0.0, uv_z_max=1.2)

    # Bent exposed rebar rods poking across breach edges
    for side, y0 in [(-1, -0.76), (1, 0.90)]:
        for rz in (0.68, 1.12, 1.58, 1.92):
            rx = rng.uniform(-0.09, 0.09)
            add_rod(bm, (rx, y0, rz), (rx + rng.uniform(-0.14, 0.14), y0 - side * rng.uniform(0.28, 0.52), rz + rng.uniform(-0.22, 0.06)), 0.014, segs=5, mat_idx=3)

    # Rubble mound spilling on both sides of breach + scattered concrete blocks
    add_cyl(bm, (0.08, 0.08, 0.13), 1.05, 0.42, 0.26, segs=12, rot=(0, 0, 0.3), mat_idx=4, uv_z_min=0.0, uv_z_max=0.4)
    for _ in range(18):
        bx = rng.uniform(-0.88, 0.98)
        by = rng.uniform(-0.82, 0.92)
        s = rng.uniform(0.14, 0.34)
        sz = rng.uniform(0.09, 0.22)
        bz = sz * 0.45 + max(0.0, (0.45 - math.hypot(bx, by) * 0.45) * 0.3)
        add_box(bm, (bx, by, bz), (s, s * rng.uniform(0.65, 1.1), sz), rot=(rng.uniform(-0.4, 0.4), rng.uniform(-0.4, 0.4), rng.uniform(0, 3.14)), bevel=0.02, mat_idx=1 if rng.random() > 0.35 else 2, local_uv=True)

    obj = build_mesh_obj(name, bm, mats)
    # Two hulls leaving breach open for infantry!
    ucx = [
        ucx_box(name, 1, (0, -1.32, 1.24), (0.48, 1.38, 2.48)),
        ucx_box(name, 2, (0, 1.38, 1.24), (0.48, 1.26, 2.48)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 2. Ribbed Precast Concrete T-Wall / Bremer Barrier 3.6 m (~780 tris)
# ---------------------------------------------------------------------------
def build_twall_360():
    name = "SM_TWall_360"
    mats = ["MI_Kit_ConcreteWall", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # Profile extruded along Y (-1.8 .. +1.8), length 3.6 m, foot 1.28 m deep (X), 2.55 m tall
    prof = [
        (-0.64, 0.00), (0.64, 0.00),
        (0.64, 0.24), (0.50, 0.42),
        (0.24, 0.72), (0.18, 2.42),
        (0.13, 2.55), (-0.13, 2.55),
        (-0.18, 2.42), (-0.24, 0.72),
        (-0.50, 0.42), (-0.64, 0.24),
    ]
    # Rotate profile into XY then rotate 90°? Easier: build prism vertices directly
    uv_layer = bm.loops.layers.uv.verify()
    y0, y1 = -1.80, 1.80
    r0 = [bm.verts.new((x, y0, z)) for x, z in prof]
    r1 = [bm.verts.new((x, y1, z)) for x, z in prof]
    faces = [bm.faces.new(list(reversed(r0))), bm.faces.new(r1)]
    n = len(prof)
    for i in range(n):
        j = (i + 1) % n
        faces.append(bm.faces.new((r0[i], r0[j], r1[j], r1[i])))
    for f in faces:
        f.material_index = 0
        for loop in f.loops:
            p = loop.vert.co
            if abs(f.normal.y) > 0.7:
                loop[uv_layer].uv = ((p.x / 1.4 + 0.5) * 0.5, max(0.01, min(0.99, p.z / 2.6)))
            else:
                loop[uv_layer].uv = ((p.y + 1.8) / 3.6, max(0.01, min(0.99, p.z / 2.6)))

    # 5 vertical ribbed buttresses on both front and back (unmistakable Bremer look!)
    for ry in (-1.52, -0.76, 0.0, 0.76, 1.52):
        for sx in (-1, 1):
            add_box(bm, (sx * 0.26, ry, 1.38), (0.18, 0.16, 1.98), rot=(0, -sx * 0.06, 0), bevel=0.018, mat_idx=0, uv_z_min=0.0, uv_z_max=2.6, uv_scale_u=0.45)
            # haunch gusset down to base foot
            add_box(bm, (sx * 0.44, ry, 0.44), (0.34, 0.16, 0.42), rot=(0, sx * 0.55, 0), bevel=0.0, mat_idx=0, uv_z_min=0.0, uv_z_max=2.6)

    # Top recessed steel lifting loops (2)
    for ly in (-0.95, 0.95):
        add_box(bm, (0, ly, 2.57), (0.06, 0.16, 0.06), bevel=0.0, mat_idx=1, local_uv=True)
        add_rod(bm, (0, ly - 0.06, 2.55), (0, ly - 0.06, 2.66), 0.016, segs=4, mat_idx=1)
        add_rod(bm, (0, ly + 0.06, 2.55), (0, ly + 0.06, 2.66), 0.016, segs=4, mat_idx=1)
        add_rod(bm, (0, ly - 0.06, 2.66), (0, ly + 0.06, 2.66), 0.016, segs=4, mat_idx=1)

    # Forklift slot trim accents on bottom foot (recessed dark steel shadow plates)
    for fy in (-0.85, 0.85):
        add_box(bm, (0, fy, 0.10), (1.30, 0.28, 0.11), bevel=0.0, mat_idx=1, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=28.0)
    ucx = [
        ucx_box(name, 1, (0, 0, 0.26), (1.28, 3.60, 0.52)),
        ucx_box(name, 2, (0, 0, 1.48), (0.58, 3.60, 2.12)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 3. Hesco Bastions (wire-grid cage + khaki burlap liner + domed sand top!)
# ---------------------------------------------------------------------------
def _add_hesco_cell(bm: bmesh.types.BMesh, cx: float, cy: float, w: float = 1.20, d: float = 1.20, h: float = 1.44, seed: int = 0) -> None:
    rng = random.Random(seed)
    hh = h * (1.0 + rng.uniform(-0.02, 0.02))
    # Slightly pillowed burlap/wire body box (subdivided lightly for organic bulge!)
    add_box(bm, (cx, cy, hh * 0.5), (w, d, hh), bevel=0.035, bevel_segs=2, mat_idx=0, local_uv=True)
    # Single clean gently mounded sand fill covering cell interior inside galvanized rim (mirrors ref4!)
    add_box(bm, (cx, cy, hh + 0.015), (w * 0.94, d * 0.94, 0.09), bevel=0.04, bevel_segs=2, mat_idx=1, local_uv=True)
    # Crisp galvanized top rim frame & 4 vertical corner rods (catches desert sunlight!)
    r = 0.022
    hx, hy = w * 0.5 + 0.006, d * 0.5 + 0.006
    corners = [
        (cx - hx, cy - hy), (cx + hx, cy - hy),
        (cx + hx, cy + hy), (cx - hx, cy + hy),
    ]
    for i in range(4):
        p0 = corners[i]
        p1 = corners[(i + 1) % 4]
        add_rod(bm, (p0[0], p0[1], 0.01), (p0[0], p0[1], hh + 0.03), r, segs=6, mat_idx=2)
        add_rod(bm, (p0[0], p0[1], hh + 0.02), (p1[0], p1[1], hh + 0.02), r, segs=6, mat_idx=2)
        add_rod(bm, (p0[0], p0[1], 0.03), (p1[0], p1[1], 0.03), r * 0.85, segs=5, mat_idx=2)
        # Middle horizontal reinforcing wire band
        add_rod(bm, (p0[0], p0[1], hh * 0.5), (p1[0], p1[1], hh * 0.5), r * 0.65, segs=5, mat_idx=2)


def build_hesco_single():
    name = "SM_Hesco_Single"
    mats = ["MI_Kit_Hesco", "MI_Kit_SandFill", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    _add_hesco_cell(bm, 0.0, 0.0, 1.20, 1.20, 1.44, seed=1)
    # Tiny sand skirt spilling softly at base
    add_cyl(bm, (0, 0, 0.04), 0.78, 0.62, 0.08, segs=8, rot=(0, 0, 0.4), mat_idx=1)
    obj = build_mesh_obj(name, bm, mats)
    ucx = [ucx_box(name, 1, (0, 0, 0.74), (1.24, 1.24, 1.48))]
    return obj, ucx


def build_hesco_row3():
    name = "SM_Hesco_Row3"
    mats = ["MI_Kit_Hesco", "MI_Kit_SandFill", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    for i, cy in enumerate((-1.22, 0.0, 1.22)):
        _add_hesco_cell(bm, 0.0, cy, 1.20, 1.20, 1.44, seed=10 + i)
    add_box(bm, (0, 0, 0.035), (1.42, 3.82, 0.07), bevel=0.03, mat_idx=1, local_uv=True)
    obj = build_mesh_obj(name, bm, mats)
    ucx = [ucx_box(name, 1, (0, 0, 0.74), (1.24, 3.68, 1.48))]
    return obj, ucx


def build_hesco_corner():
    name = "SM_Hesco_Corner"
    mats = ["MI_Kit_Hesco", "MI_Kit_SandFill", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    # L-shaped 3 cells centered around origin: (0.61, 0.61), (0.61, -0.61), (-0.61, 0.61)
    for i, (cx, cy) in enumerate([(0.61, 0.61), (0.61, -0.61), (-0.61, 0.61)]):
        _add_hesco_cell(bm, cx, cy, 1.20, 1.20, 1.44, seed=20 + i)
    obj = build_mesh_obj(name, bm, mats)
    ucx = [
        ucx_box(name, 1, (0.61, 0.0, 0.74), (1.24, 2.46, 1.48)),
        ucx_box(name, 2, (-0.61, 0.61, 0.74), (1.24, 1.24, 1.48)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 4. Sandbag Walls (individual pillowy burlap bags in running bond!)
# ---------------------------------------------------------------------------
def build_sandbag_straight():
    name = "SM_Sandbag_Straight"
    mats = ["MI_Kit_Sandbag"]
    bm = bmesh.new()
    rng = random.Random(301)
    rows = 6
    bag_l, bag_w, bag_h = 0.56, 0.34, 0.165
    for r in range(rows):
        z = 0.075 + r * (bag_h * 0.88)
        double_thick = r < 2
        stagger = (r % 2) * (bag_l * 0.48)
        n_bags = 4 if (r % 2 == 0) else 3
        span = (n_bags - 1) * (bag_l * 0.94)
        for bi in range(n_bags):
            by = -span * 0.5 + bi * (bag_l * 0.94) + (0.0 if double_thick else rng.uniform(-0.02, 0.02))
            if double_thick:
                for sx in (-1, 1):
                    add_pillow_sandbag(
                        bm, (sx * 0.15 + rng.uniform(-0.015, 0.015), by, z),
                        bag_l, bag_w, bag_h,
                        yaw=math.pi * 0.5 + rng.uniform(-0.06, 0.06),
                        pitch=rng.uniform(-0.04, 0.04),
                        roll=rng.uniform(-0.03, 0.03),
                        seed=r * 100 + bi * 10 + sx,
                        ring_segs=8, slices=3,
                    )
            else:
                add_pillow_sandbag(
                    bm, (rng.uniform(-0.02, 0.02), by, z),
                    bag_l, bag_w * (1.06 if r == 2 else 0.98), bag_h,
                    yaw=math.pi * 0.5 + rng.uniform(-0.08, 0.08),
                    pitch=rng.uniform(-0.05, 0.05),
                    roll=rng.uniform(-0.04, 0.04),
                    seed=r * 100 + bi * 7,
                    ring_segs=8, slices=3,
                )
    obj = build_mesh_obj(name, bm, mats, smooth_deg=55.0)
    ucx = [ucx_box(name, 1, (0, 0, 0.47), (0.64, 2.28, 0.94))]
    return obj, ucx


def build_sandbag_curved():
    name = "SM_Sandbag_Curved"
    mats = ["MI_Kit_Sandbag"]
    bm = bmesh.new()
    rng = random.Random(305)
    # 90 deg arc, R = 1.9 m, centered near (-0.8, -0.8) so arc occupies clean BB around origin!
    R = 1.85
    cx, cy = -0.85, -0.85
    rows = 6
    bag_l, bag_w, bag_h = 0.55, 0.34, 0.165
    for r in range(rows):
        z = 0.075 + r * (bag_h * 0.88)
        ang_start = -math.radians(45) + (r % 2) * math.radians(6.0)
        ang_end = math.radians(45) - (r % 2) * math.radians(6.0)
        cnt = 6 if r % 2 == 0 else 5
        for bi in range(cnt):
            t = bi / max(1, cnt - 1)
            ang = ang_start + t * (ang_end - ang_start)
            radii = (R - 0.14, R + 0.14) if r < 2 else (R,)
            for ri, rr in enumerate(radii):
                px = cx + math.cos(ang) * rr
                py = cy + math.sin(ang) * rr
                add_pillow_sandbag(
                    bm, (px, py, z), bag_l, bag_w, bag_h,
                    yaw=ang + math.pi * 0.5 + rng.uniform(-0.07, 0.07),
                    pitch=rng.uniform(-0.04, 0.04),
                    roll=rng.uniform(-0.04, 0.04),
                    seed=r * 100 + bi * 13 + ri,
                    ring_segs=8, slices=3,
                )
    obj = build_mesh_obj(name, bm, mats, smooth_deg=55.0)
    # 3 convex hull segments approximating curve cleanly
    ucx = []
    for i, a_deg in enumerate((-30, 0, 30)):
        a = math.radians(a_deg)
        ucx.append(ucx_box(name, i + 1, (cx + math.cos(a) * R, cy + math.sin(a) * R, 0.47), (0.64, 1.05, 0.94), rot=(0, 0, a)))
    return obj, ucx


def build_sandbag_mgnest():
    name = "SM_Sandbag_MGNest"
    mats = ["MI_Kit_Sandbag", "MI_Kit_Wood"]
    bm = bmesh.new()
    rng = random.Random(309)
    # 250 deg ring open toward -X (rear entry), front facing +X with lowered gun embrasure dip!
    R = 1.68
    rows = 6
    bag_l, bag_w, bag_h = 0.54, 0.34, 0.165
    for r in range(rows):
        z = 0.075 + r * (bag_h * 0.88)
        arc_span = math.radians(248) - (r % 2) * math.radians(10)
        cnt = 14 if r % 2 == 0 else 13
        for bi in range(cnt):
            t = bi / max(1, cnt - 1)
            ang = -arc_span * 0.5 + t * arc_span  # centered on +X (ang=0)
            # Lowered embrasure window in front center for top row
            if r == rows - 1 and abs(ang) < math.radians(22):
                continue
            px = math.cos(ang) * R
            py = math.sin(ang) * R
            add_pillow_sandbag(
                bm, (px, py, z), bag_l, bag_w * (1.12 if r < 2 else 1.0), bag_h,
                yaw=ang + math.pi * 0.5 + rng.uniform(-0.06, 0.06),
                pitch=rng.uniform(-0.04, 0.04),
                roll=rng.uniform(-0.03, 0.03),
                seed=r * 100 + bi * 11,
                mat_idx=0, ring_segs=6, slices=2,
            )
    # Wooden duckboard firing floor slats inside ring
    for si in range(-3, 4):
        add_box(bm, (0.28 + si * 0.24, 0.0, 0.04), (0.19, 1.50 - abs(si) * 0.16, 0.045), bevel=0.008, mat_idx=1, local_uv=True)
    for sy in (-0.42, 0.42):
        add_box(bm, (0.28, sy, 0.015), (1.45, 0.08, 0.03), mat_idx=1, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=55.0)
    # 5 perimeter convex boxes leaving rear -X & interior OPEN!
    ucx = []
    for i, a_deg in enumerate((-100, -50, 0, 50, 100)):
        a = math.radians(a_deg)
        ucx.append(ucx_box(name, i + 1, (math.cos(a) * R, math.sin(a) * R, 0.48), (0.50, 1.35, 0.96), rot=(0, 0, a)))
    return obj, ucx


# ---------------------------------------------------------------------------
# 5. Czech Hedgehog (~400 tris) & Concertina Wire 5 m (~1k tris)
# ---------------------------------------------------------------------------
def build_czech_hedgehog():
    name = "SM_CzechHedgehog"
    mats = ["MI_Kit_SteelDark"]
    bm = bmesh.new()
    # 3 orthogonal-ish heavy steel I-beams rotated cleanly so 3 feet rest flat on Z=0
    dirs = [
        (math.radians(54.7), 0.0, 0.0),
        (math.radians(54.7), 0.0, math.radians(120)),
        (math.radians(54.7), 0.0, math.radians(240)),
    ]
    # Center raised so foot tips touch Z=0
    cz = 0.62
    for rx, ry, rz in dirs:
        # Build chunky L/I steel beam (web + 2 flanges) for unmistakable RTS silhouette!
        add_box(bm, (0, 0, cz), (0.045, 0.14, 1.88), rot=(rx, ry, rz), bevel=0.008, mat_idx=0, local_uv=True)
        add_box(bm, (0, 0, cz), (0.14, 0.032, 1.88), rot=(rx, ry, rz), bevel=0.006, mat_idx=0, local_uv=True)
    # Central riveted gusset block
    add_box(bm, (0, 0, cz), (0.26, 0.26, 0.26), rot=(0.4, 0.3, 0.5), bevel=0.02, mat_idx=0, local_uv=True)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=25.0)
    ucx = [ucx_cyl(name, 1, (0, 0, 0.64), 0.85, 1.28, segs=6)]
    return obj, ucx


def build_concertina_wire_5m():
    name = "SM_ConcertinaWire_5m"
    mats = ["MI_Kit_SteelDark"]
    bm = bmesh.new()
    rng = random.Random(401)
    # 4 pairs of crossed steel angle-iron pickets spanning 5.0 m along Y (-2.5..+2.5)
    for py in (-2.25, -0.75, 0.75, 2.25):
        add_beam(bm, (-0.48, py, 0.0), (0.44, py, 0.86), 0.032, 0.032, mat_idx=0)
        add_beam(bm, (0.48, py, 0.0), (-0.44, py, 0.86), 0.032, 0.032, mat_idx=0)

    # Real 3D helical razor-wire coil ribbon (24 loops along 4.9 m, triangular cross-section -> ~920 tris!)
    turns = 23
    segs_per_turn = 7
    total_pts = turns * segs_per_turn
    rad_wire = 0.017  # slightly beefed up for RTS readability at 30-60 m!
    pts = []
    for i in range(total_pts + 1):
        t = i / total_pts
        ang = t * turns * 2.0 * math.pi
        y = -2.45 + t * 4.90 + rng.uniform(-0.012, 0.012)
        rx = 0.39 + 0.035 * math.sin(t * 17.0)
        rz = 0.39 + 0.030 * math.cos(t * 13.0)
        x = math.cos(ang) * rx
        z = max(0.03, 0.42 + math.sin(ang) * rz)
        pts.append(Vector((x, y, z)))

    # Extrude crisp 3-sided tube along helical spline
    rings = []
    for i, p in enumerate(pts):
        p_prev = pts[max(0, i - 1)]
        p_next = pts[min(len(pts) - 1, i + 1)]
        tang = (p_next - p_prev).normalized()
        up = Vector((0, 0, 1)) if abs(tang.z) < 0.9 else Vector((1, 0, 0))
        b1 = tang.cross(up).normalized()
        b2 = tang.cross(b1).normalized()
        ring = []
        for k in range(3):
            a = k * (2.0 * math.pi / 3.0)
            v = bm.verts.new(p + (b1 * math.cos(a) + b2 * math.sin(a)) * rad_wire)
            ring.append(v)
        rings.append(ring)

    uv_layer = bm.loops.layers.uv.verify()
    for i in range(len(rings) - 1):
        r0, r1 = rings[i], rings[i + 1]
        for k in range(3):
            kn = (k + 1) % 3
            f = bm.faces.new((r0[k], r1[k], r1[kn], r0[kn]))
            f.material_index = 0
            for loop in f.loops:
                loop[uv_layer].uv = (i * 0.08 % 1.0, k / 3.0)

    # 2 longitudinal tie wires along top flanks for extra silhouette cohesion
    for sx in (-0.28, 0.28):
        add_rod(bm, (sx, -2.42, 0.72), (sx, 2.42, 0.72), 0.011, segs=4, mat_idx=0)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=20.0)
    ucx = [ucx_box(name, 1, (0, 0, 0.44), (0.94, 5.00, 0.88))]
    return obj, ucx


# ---------------------------------------------------------------------------
# Helper: Wall panel with punched recessed windows/door + frames + shutters
# ---------------------------------------------------------------------------
def _add_window_detail(bm: bmesh.types.BMesh, x: float, y: float, z: float, w: float, h: float, normal_axis: str, sign: int, mat_wood: int, mat_conc: int, mat_dark: int, shutters: bool = True) -> None:
    """Recessed lintel, sill, wooden mullion frame, dark interior backing, optional open wooden shutters."""
    # Back dark plane recessed slightly inside opening
    if normal_axis == "X":
        add_box(bm, (x - sign * 0.14, y, z), (0.04, w + 0.04, h + 0.04), mat_idx=mat_dark, local_uv=True)
        # Sill & lintel
        add_box(bm, (x + sign * 0.04, y, z - h * 0.5 - 0.04), (0.28, w + 0.18, 0.09), bevel=0.012, mat_idx=mat_conc, local_uv=True)
        add_box(bm, (x + sign * 0.03, y, z + h * 0.5 + 0.06), (0.26, w + 0.22, 0.12), bevel=0.012, mat_idx=mat_conc, local_uv=True)
        # Frame
        for dy in (-w * 0.5 + 0.04, w * 0.5 - 0.04):
            add_box(bm, (x - sign * 0.07, y + dy, z), (0.10, 0.07, h), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x - sign * 0.07, y, z + h * 0.5 - 0.04), (0.10, w, 0.07), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x - sign * 0.07, y, z - h * 0.5 + 0.04), (0.10, w, 0.07), mat_idx=mat_wood, local_uv=True)
        # Cross mullion
        add_box(bm, (x - sign * 0.09, y, z), (0.05, 0.045, h - 0.08), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x - sign * 0.09, y, z + 0.12), (0.05, w - 0.08, 0.045), mat_idx=mat_wood, local_uv=True)
        if shutters:
            for s in (-1, 1):
                add_box(bm, (x + sign * 0.03, y + s * (w * 0.5 + 0.24), z), (0.04, 0.36, h - 0.02), bevel=0.008, mat_idx=mat_wood, local_uv=True)
    else:  # Y axis wall
        add_box(bm, (x, y - sign * 0.14, z), (w + 0.04, 0.04, h + 0.04), mat_idx=mat_dark, local_uv=True)
        add_box(bm, (x, y + sign * 0.04, z - h * 0.5 - 0.04), (w + 0.18, 0.28, 0.09), bevel=0.012, mat_idx=mat_conc, local_uv=True)
        add_box(bm, (x, y + sign * 0.03, z + h * 0.5 + 0.06), (w + 0.22, 0.26, 0.12), bevel=0.012, mat_idx=mat_conc, local_uv=True)
        for dx in (-w * 0.5 + 0.04, w * 0.5 - 0.04):
            add_box(bm, (x + dx, y - sign * 0.07, z), (0.07, 0.10, h), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x, y - sign * 0.07, z + h * 0.5 - 0.04), (w, 0.10, 0.07), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x, y - sign * 0.07, z - h * 0.5 + 0.04), (w, 0.10, 0.07), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x, y - sign * 0.09, z), (0.045, 0.05, h - 0.08), mat_idx=mat_wood, local_uv=True)
        add_box(bm, (x, y - sign * 0.09, z + 0.12), (w - 0.08, 0.05, 0.045), mat_idx=mat_wood, local_uv=True)
        if shutters:
            for s in (-1, 1):
                add_box(bm, (x + s * (w * 0.5 + 0.24), y + sign * 0.03, z), (0.36, 0.04, h - 0.02), bevel=0.008, mat_idx=mat_wood, local_uv=True)


# ---------------------------------------------------------------------------
# 6A. Two-Storey ME House — Intact (front +X, mirrors ref1 whitewashed house)
# ---------------------------------------------------------------------------
def build_house_2f_intact():
    name = "SM_House2F_Intact"
    # mats: 0=PlasterWhite, 1=ConcreteWall, 2=Wood, 3=SteelDark, 4=Props(water tank/AC)
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_ConcreteWall", "MI_Kit_Wood", "MI_Kit_SteelDark", "MI_Kit_Props"]
    bm = bmesh.new()
    W, D = 8.0, 6.6
    hx, hy = W * 0.5, D * 0.5
    H = 6.0  # 2 floors x 3.0 m

    # Main solid volume (bevelled edges, zero flat boxes!)
    add_box(bm, (0, 0, H * 0.5), (W, D, H), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=6.4, uv_scale_u=0.22)
    # Concrete base plinth
    add_box(bm, (0, 0, 0.22), (W + 0.14, D + 0.14, 0.44), bevel=0.03, mat_idx=1, uv_z_min=0.0, uv_z_max=1.2, uv_scale_u=0.26)
    # Floor belt course cornice + roof overhang cornice
    add_box(bm, (0, 0, 3.05), (W + 0.22, D + 0.22, 0.22), bevel=0.03, mat_idx=1, uv_z_min=2.5, uv_z_max=3.4, uv_scale_u=0.25)
    add_box(bm, (0, 0, 6.02), (W + 0.28, D + 0.28, 0.24), bevel=0.03, mat_idx=1, uv_z_min=5.4, uv_z_max=6.4, uv_scale_u=0.25)
    # Corner pilasters for strong architectural framing
    for sx in (-1, 1):
        for sy in (-1, 1):
            add_box(bm, (sx * (hx - 0.12), sy * (hy - 0.12), 3.0), (0.48, 0.48, 6.0), bevel=0.025, mat_idx=0, uv_z_min=0.0, uv_z_max=6.4)

    # Recessed roof floor + perimeter parapet walls (1.05 m high)
    add_box(bm, (0, 0, 6.10), (W - 0.52, D - 0.52, 0.16), mat_idx=1, uv_z_min=0.0, uv_z_max=2.0, uv_scale_top=0.22)
    par_h, par_t = 0.98, 0.26
    add_box(bm, (hx - par_t * 0.5, 0, 6.10 + par_h * 0.5), (par_t, D, par_h), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (-hx + par_t * 0.5, 0, 6.10 + par_h * 0.5), (par_t, D, par_h), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (0, hy - par_t * 0.5, 6.10 + par_h * 0.5), (W - 2 * par_t, par_t, par_h), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (0, -hy + par_t * 0.5, 6.10 + par_h * 0.5), (W - 2 * par_t, par_t, par_h), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    # Parapet stone coping caps
    add_box(bm, (hx - par_t * 0.5, 0, 7.12), (0.34, D + 0.08, 0.09), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.5)
    add_box(bm, (-hx + par_t * 0.5, 0, 7.12), (0.34, D + 0.08, 0.09), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.5)
    add_box(bm, (0, hy - par_t * 0.5, 7.12), (W + 0.08, 0.34, 0.09), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.5)
    add_box(bm, (0, -hy + par_t * 0.5, 7.12), (W + 0.08, 0.34, 0.09), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.5)
    # Drainage scupper pipes poking through parapet
    for dy in (-1.9, 1.9):
        add_rod(bm, (hx - 0.12, dy, 6.26), (hx + 0.32, dy, 6.22), 0.045, segs=8, mat_idx=3)

    # Front (+X) heavy wooden recessed door + concrete steps + canopy hood
    add_box(bm, (hx + 0.04, 0.0, 1.18), (0.16, 1.38, 2.36), bevel=0.02, mat_idx=1, local_uv=True)
    add_box(bm, (hx - 0.04, 0.0, 1.12), (0.08, 1.14, 2.16), mat_idx=2, local_uv=True)
    add_box(bm, (hx + 0.06, 0.0, 2.42), (0.36, 1.65, 0.16), bevel=0.02, mat_idx=1, local_uv=True)
    add_box(bm, (hx + 0.38, 0.0, 0.14), (0.76, 1.72, 0.28), bevel=0.02, mat_idx=1, uv_z_min=0.0, uv_z_max=1.0)
    add_box(bm, (hx + 0.56, 0.0, 0.06), (0.42, 1.72, 0.12), bevel=0.015, mat_idx=1, uv_z_min=0.0, uv_z_max=1.0)

    # Windows on all 4 facades (front, rear, sides)
    for dy in (-2.05, 2.05):
        _add_window_detail(bm, hx + 0.02, dy, 1.75, 1.05, 1.25, "X", 1, 2, 1, 3, shutters=True)
    for dy in (-2.1, 0.0, 2.1):
        _add_window_detail(bm, hx + 0.02, dy, 4.65, 1.05, 1.25, "X", 1, 2, 1, 3, shutters=True)
    # Upper front small balcony ledge with steel rail
    add_box(bm, (hx + 0.42, 0.0, 3.16), (0.86, 2.25, 0.16), bevel=0.02, mat_idx=1, uv_z_min=2.5, uv_z_max=3.4)
    for py in (-1.05, -0.35, 0.35, 1.05):
        add_rod(bm, (hx + 0.78, py, 3.24), (hx + 0.78, py, 4.18), 0.025, segs=6, mat_idx=3)
    add_rod(bm, (hx + 0.78, -1.06, 4.18), (hx + 0.78, 1.06, 4.18), 0.03, segs=6, mat_idx=3)
    for sx_y in (-1, 1):
        add_rod(bm, (hx, sx_y * 1.05, 4.18), (hx + 0.78, sx_y * 1.05, 4.18), 0.028, segs=6, mat_idx=3)

    # Rear (-X) windows
    for dy in (-1.9, 1.9):
        _add_window_detail(bm, -hx - 0.02, dy, 1.75, 1.05, 1.20, "X", -1, 2, 1, 3)
        _add_window_detail(bm, -hx - 0.02, dy, 4.65, 1.05, 1.20, "X", -1, 2, 1, 3)
    # Side (-Y, +Y) windows
    for dx in (-2.0, 2.0):
        _add_window_detail(bm, dx, hy + 0.02, 1.75, 1.05, 1.20, "Y", 1, 2, 1, 3)
        _add_window_detail(bm, dx, hy + 0.02, 4.65, 1.05, 1.20, "Y", 1, 2, 1, 3)
        _add_window_detail(bm, dx, -hy - 0.02, 4.65, 1.05, 1.20, "Y", -1, 2, 1, 3)

    # Exterior concrete staircase along -Y wall climbing up toward roof landing!
    n_steps = 12
    for i in range(n_steps):
        t = i / n_steps
        sx = -3.2 + t * 4.4
        sz = (i + 1) * (3.08 / n_steps)
        add_box(bm, (sx, -hy - 0.56, sz * 0.5), (0.44, 1.02, sz), bevel=0.015, mat_idx=1, uv_z_min=0.0, uv_z_max=3.2)
    # Landing + parapet railing
    add_box(bm, (1.55, -hy - 0.56, 3.04), (1.15, 1.08, 0.22), bevel=0.02, mat_idx=1, uv_z_min=2.5, uv_z_max=3.4)
    add_rod(bm, (-3.3, -hy - 1.02, 0.92), (1.15, -hy - 1.02, 4.02), 0.028, segs=6, mat_idx=3)
    for k in range(5):
        t = k / 4.0
        add_rod(bm, (-3.3 + t * 4.45, -hy - 1.02, t * 3.1), (-3.3 + t * 4.45, -hy - 1.02, 0.92 + t * 3.1), 0.022, segs=6, mat_idx=3)

    # Rooftop stair bulkhead with wood door
    add_box(bm, (-2.35, -1.55, 7.22), (2.45, 2.25, 2.24), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (-2.35, -1.55, 8.38), (2.65, 2.45, 0.14), bevel=0.02, mat_idx=1, uv_z_min=2.0, uv_z_max=2.6)
    add_box(bm, (-1.10, -1.55, 7.05), (0.08, 0.92, 1.85), mat_idx=2, local_uv=True)

    # Rooftop water tank on angle-iron steel stand (very iconic ME silhouette!)
    tx, ty = 1.65, 1.35
    for lx in (-0.52, 0.52):
        for ly in (-0.52, 0.52):
            add_beam(bm, (tx + lx, ty + ly, 6.18), (tx + lx, ty + ly, 7.36), 0.06, 0.06, mat_idx=3)
    add_box(bm, (tx, ty, 7.38), (1.22, 1.22, 0.07), bevel=0.01, mat_idx=3, local_uv=True)
    add_cyl(bm, (tx, ty, 8.18), 0.62, 0.62, 1.56, segs=16, mat_idx=4, bevel_caps=0.06, uv_box=QUAD_WHITE)
    add_cyl(bm, (tx, ty, 9.02), 0.20, 0.20, 0.14, segs=10, mat_idx=3)
    add_rod(bm, (tx + 0.55, ty, 7.42), (tx + 0.55, ty, 6.18), 0.035, segs=6, mat_idx=3)

    # AC condenser unit + roof antenna mast
    add_box(bm, (2.25, -1.75, 6.52), (0.85, 0.42, 0.62), bevel=0.02, mat_idx=4, uv_box=QUAD_WHITE)
    add_rod(bm, (-3.1, 2.2, 6.18), (-3.1, 2.2, 9.3), 0.026, segs=6, mat_idx=3)
    for dy_a in (-0.55, 0.55):
        add_rod(bm, (-3.1, 2.2 + dy_a, 8.95), (-3.1, 2.2, 8.95), 0.015, segs=4, mat_idx=3)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [
        ucx_box(name, 1, (0, 0, 3.05), (W + 0.1, D + 0.1, 6.1)),
        ucx_box(name, 2, (-2.35, -1.55, 7.25), (2.5, 2.3, 2.3)),
        ucx_box(name, 3, (-0.7, -hy - 0.56, 1.6), (5.5, 1.1, 3.2)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 6B. Two-Storey ME House — Ruined (front-right corner blown out!)
# ---------------------------------------------------------------------------
def build_house_2f_ruined():
    name = "SM_House2F_Ruined"
    mats = ["MI_Kit_PlasterWhite", "MI_Kit_PlasterRuined", "MI_Kit_ConcreteWall", "MI_Kit_Wood", "MI_Kit_SteelDark", "MI_Kit_SandFill", "MI_Kit_Props"]
    bm = bmesh.new()
    rng = random.Random(602)
    W, D = 8.0, 6.6
    hx, hy = W * 0.5, D * 0.5

    # Ground floor solid core walls (bright whitewashed exterior contrasting w/ scorched ruined core like ref1!)
    add_box(bm, (-hx + 0.22, 0.0, 1.55), (0.44, D, 3.10), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    add_box(bm, (-0.55, -hy + 0.22, 1.55), (W - 1.1, 0.44, 3.10), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    add_box(bm, (-1.65, hy - 0.22, 1.55), (4.70, 0.44, 3.10), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    add_box(bm, (hx - 0.22, -1.95, 1.55), (0.44, 2.70, 3.10), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    # Dark interior ground slab & shadowed partition wall
    add_box(bm, (0, 0, 0.14), (W - 0.2, D - 0.2, 0.28), mat_idx=2, uv_z_min=0.0, uv_z_max=1.5)
    add_box(bm, (-1.2, 0.2, 1.55), (0.28, 3.8, 3.10), mat_idx=1, uv_z_min=0.0, uv_z_max=5.5)

    # Upper floor surviving L-section (-X rear & -Y side)
    add_box(bm, (-hx + 0.22, -0.35, 4.55), (0.44, D - 0.7, 3.00), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    add_box(bm, (-1.15, -hy + 0.22, 4.55), (5.70, 0.44, 3.00), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    add_box(bm, (-2.05, hy - 0.22, 4.10), (3.55, 0.44, 2.15), bevel=0.03, mat_idx=0, uv_z_min=0.0, uv_z_max=6.0)
    # Surviving floor slab (-X half) + broken parapet
    add_box(bm, (-1.85, -0.35, 3.08), (4.20, D - 0.9, 0.22), bevel=0.02, mat_idx=2, uv_z_min=2.5, uv_z_max=3.5)
    add_box(bm, (-1.95, -0.65, 6.02), (3.95, D - 1.6, 0.24), bevel=0.02, mat_idx=2, uv_z_min=5.4, uv_z_max=6.4)
    # Remaining parapet segments
    add_box(bm, (-hx + 0.14, -0.65, 6.56), (0.26, D - 1.6, 0.92), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (-1.95, -hy + 0.14, 6.56), (3.95, 0.26, 0.92), bevel=0.02, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)

    # Scorched windows on intact facades
    for dy in (-1.9, 1.9):
        _add_window_detail(bm, -hx - 0.02, dy, 1.75, 1.05, 1.20, "X", -1, 3, 2, 4, shutters=False)
    _add_window_detail(bm, -hx - 0.02, -1.6, 4.55, 1.05, 1.20, "X", -1, 3, 2, 4, shutters=False)
    _add_window_detail(bm, -2.0, -hy - 0.02, 4.55, 1.05, 1.20, "Y", -1, 3, 2, 4, shutters=False)
    _add_window_detail(bm, -1.8, hy + 0.02, 1.75, 1.05, 1.20, "Y", 1, 3, 2, 4, shutters=False)

    # Jagged broken masonry teeth lining blast rim! (ruined scorched plaster)
    jagged = [
        (0.2, -hy + 0.22, 5.2), (1.3, -hy + 0.22, 4.2), (2.4, -hy + 0.22, 3.2), (3.4, -hy + 0.22, 2.2),
        (-0.2, hy - 0.22, 4.2), (0.4, hy - 0.22, 2.9), (0.9, hy - 0.22, 1.8),
        (hx - 0.22, -0.5, 2.4), (hx - 0.22, -0.1, 1.4),
    ]
    for jx, jy, jh in jagged:
        add_box(bm, (jx, jy, jh * 0.5), (rng.uniform(0.45, 0.72), rng.uniform(0.45, 0.62), jh), bevel=0.03, mat_idx=1, uv_z_min=0.0, uv_z_max=5.5)

    # COLLAPSED upper floor slab tilted diagonally down into rubble mound!
    add_box(bm, (1.55, 0.95, 1.85), (3.65, 3.25, 0.22), rot=(math.radians(26), math.radians(-22), math.radians(10)), bevel=0.03, mat_idx=2, local_uv=True)
    # Bent exposed steel rebar poking out from slab edge & broken wall!
    for i in range(12):
        rx = rng.uniform(0.15, 2.45)
        ry = rng.uniform(-0.85, 2.25)
        rz = rng.uniform(2.85, 5.65)
        add_rod(bm, (rx - 0.6, ry, rz), (rx + rng.uniform(0.35, 0.85), ry + rng.uniform(-0.25, 0.35), rz - rng.uniform(0.1, 0.55)), 0.018, segs=5, mat_idx=4)

    # Tipped-over dented water tank resting on surviving roof slab edge!
    add_cyl(bm, (-0.85, -1.65, 6.72), 0.58, 0.55, 1.50, segs=14, rot=(math.radians(78), 0.2, 0.4), mat_idx=6, bevel_caps=0.05, uv_box=QUAD_WHITE)

    # Big rubble mound spilling out of blown corner (+X,+Y) + broken concrete chunks & timber rafters
    add_cyl(bm, (2.35, 1.55, 0.42), 2.55, 0.95, 0.84, segs=12, mat_idx=5)
    for _ in range(38):
        bx = rng.uniform(-0.2, 4.45)
        by = rng.uniform(-0.6, 3.85)
        s = rng.uniform(0.18, 0.58)
        sz = rng.uniform(0.12, 0.36)
        dist = math.hypot(bx - 2.35, by - 1.55)
        bz = max(sz * 0.4, 0.82 - dist * 0.28)
        add_box(bm, (bx, by, bz), (s, s * rng.uniform(0.6, 1.1), sz), rot=(rng.uniform(-0.6, 0.6), rng.uniform(-0.6, 0.6), rng.uniform(0, 3.14)), bevel=0.025, mat_idx=1 if rng.random() > 0.35 else 2, local_uv=True)
    # Broken charred wooden roof rafters sticking out of rubble
    for _ in range(7):
        px, py = rng.uniform(0.5, 3.6), rng.uniform(0.0, 3.0)
        add_beam(bm, (px, py, 0.2), (px + rng.uniform(-1.3, 1.3), py + rng.uniform(-1.3, 1.3), rng.uniform(1.4, 2.8)), 0.11, 0.08, mat_idx=3)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [
        ucx_box(name, 1, (-1.85, 0.0, 3.15), (4.2, D, 6.3)),
        ucx_box(name, 2, (2.0, -2.0, 1.6), (3.8, 2.4, 3.2)),
        ucx_box(name, 3, (2.1, 1.4, 0.6), (3.8, 3.4, 1.2)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 7. Single-Storey Mud-Brick/Plaster House w/ Courtyard + Timber Roof (ref1!)
# ---------------------------------------------------------------------------
def build_house_1f_courtyard():
    name = "SM_House1F_Courtyard"
    mats = ["MI_Kit_MudPlaster", "MI_Kit_Wood", "MI_Kit_Sandbag", "MI_Kit_Corrugated", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    rng = random.Random(701)
    # Plot 10.0 m (X: -5..+5) x 7.8 m (Y: -3.9..+3.9)
    # House on rear -X side: X:[-4.8..+0.6] (5.4 m), Y:[-3.6..+3.6] (7.2 m), height 3.25 m
    add_box(bm, (-2.1, 0.0, 1.62), (5.4, 7.2, 3.24), bevel=0.06, mat_idx=0, uv_z_min=0.0, uv_z_max=3.6, uv_scale_u=0.25)
    # Projecting weathered mud parapet walls around roof
    ph = 0.56
    add_box(bm, (0.46, 0.0, 3.24 + ph * 0.5), (0.30, 7.2, ph), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.0)
    add_box(bm, (-4.66, 0.0, 3.24 + ph * 0.5), (0.30, 7.2, ph), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.0)
    add_box(bm, (-2.1, 3.46, 3.24 + ph * 0.5), (5.1, 0.30, ph), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.0)
    add_box(bm, (-2.1, -3.46, 3.24 + ph * 0.5), (5.1, 0.30, ph), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.0)

    # Signature ref1 timber-pole & plank roof deck!
    add_box(bm, (-2.1, 0.0, 3.28), (4.85, 6.65, 0.08), mat_idx=1, uv_z_min=0.0, uv_z_max=2.0, uv_scale_top=0.4)
    for py in [y * 0.58 for y in range(-5, 6)]:
        add_cyl(bm, (-2.1, py, 3.36), 0.085, 0.075, 5.65, segs=8, rot=(0, math.pi * 0.5, 0), mat_idx=1)
    # Cross slats
    for px in (-3.6, -2.1, -0.6):
        add_box(bm, (px, 0.0, 3.42), (0.16, 6.65, 0.06), bevel=0.01, mat_idx=1, local_uv=True)

    # Sandbags ringing front/side roof parapet (mirrors ref1 right building!)
    for r in range(2):
        rz = 3.86 + r * 0.145
        for bi in range(11):
            by = -2.9 + bi * 0.58 + (r % 2) * 0.25
            if by > 3.1:
                continue
            add_pillow_sandbag(bm, (0.46, by, rz), 0.54, 0.33, 0.16, yaw=math.pi * 0.5 + rng.uniform(-0.06, 0.06), seed=r * 50 + bi, mat_idx=2, ring_segs=6, slices=2)
        for bi in range(7):
            bx = -3.8 + bi * 0.58 + (r % 2) * 0.25
            if bx > 0.2:
                continue
            add_pillow_sandbag(bm, (bx, -3.46, rz), 0.54, 0.33, 0.16, yaw=rng.uniform(-0.06, 0.06), seed=300 + r * 50 + bi, mat_idx=2, ring_segs=6, slices=2)

    # Wooden front door facing courtyard (+X) + shuttered windows
    add_box(bm, (0.62, -0.5, 1.05), (0.14, 1.18, 2.10), mat_idx=1, local_uv=True)
    add_box(bm, (0.66, -0.5, 2.16), (0.28, 1.48, 0.14), bevel=0.02, mat_idx=1, local_uv=True)
    _add_window_detail(bm, 0.62, 1.75, 1.75, 1.0, 1.05, "X", 1, 1, 0, 4, shutters=True)
    _add_window_detail(bm, -2.1, -3.62, 1.85, 1.0, 1.05, "Y", -1, 1, 0, 4, shutters=True)
    _add_window_detail(bm, -2.1, 3.62, 1.85, 1.0, 1.05, "Y", 1, 1, 0, 4, shutters=True)

    # Courtyard enclosure wall (X:+0.6..+4.9, Y:-3.8..+3.8, height 1.98 m) with 2.4 m gate opening on +X!
    add_box(bm, (2.75, 3.68, 0.99), (4.30, 0.32, 1.98), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (2.75, -3.68, 0.99), (4.30, 0.32, 1.98), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    # Front wall split left/right leaving wide gateway Y:[-1.2..+1.2]
    add_box(bm, (4.76, -2.50, 0.99), (0.32, 2.60, 1.98), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    add_box(bm, (4.76, 2.50, 0.99), (0.32, 2.60, 1.98), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.4)
    # Gate piers
    for sy in (-1, 1):
        add_box(bm, (4.76, sy * 1.24, 1.16), (0.48, 0.46, 2.32), bevel=0.04, mat_idx=0, uv_z_min=0.0, uv_z_max=2.5)

    # Lean-to corrugated awning on north courtyard side (poles + corrugated roof!)
    for px in (1.95, 3.85):
        add_cyl(bm, (px, 1.85, 1.22), 0.06, 0.055, 2.44, segs=7, mat_idx=1)
    add_box(bm, (2.55, 2.75, 2.62), (3.85, 2.15, 0.05), rot=(math.radians(10), 0, 0), bevel=0.01, mat_idx=3, local_uv=True, u_tile=2.0)

    # Wooden ladder leaning up side wall to roof
    for dy in (-0.22, 0.22):
        add_beam(bm, (0.95, -2.55 + dy, 0.0), (0.52, -2.55 + dy, 3.85), 0.055, 0.07, mat_idx=1)
    for k in range(11):
        t = (k + 0.5) / 11.0
        lx = 0.95 + (0.52 - 0.95) * t
        lz = 3.85 * t
        add_rod(bm, (lx, -2.77, lz), (lx, -2.33, lz), 0.022, segs=5, mat_idx=1)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=35.0)
    ucx = [
        ucx_box(name, 1, (-2.1, 0.0, 1.85), (5.4, 7.2, 3.7)),
        ucx_box(name, 2, (2.75, 3.68, 1.0), (4.35, 0.38, 2.0)),
        ucx_box(name, 3, (2.75, -3.68, 1.0), (4.35, 0.38, 2.0)),
        ucx_box(name, 4, (4.76, -2.50, 1.0), (0.42, 2.64, 2.0)),
        ucx_box(name, 5, (4.76, 2.50, 1.0), (0.42, 2.64, 2.0)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 8A. Military Tent (GP Medium: 9.6 m x 4.8 m x 3.25 m)
# ---------------------------------------------------------------------------
def build_tent_gp_medium():
    name = "SM_Tent_GPMedium"
    mats = ["MI_Kit_TentCanvas", "MI_Kit_Wood", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()
    L, W = 9.4, 4.8
    eave_h, ridge_h = 1.62, 3.26
    hx, hy = L * 0.5, W * 0.5
    nx_segs = 10
    # Sculpted ridge & eave wall loft with gentle catenary fabric sag between poles!
    rings = []
    for ix in range(nx_segs + 1):
        u = ix / nx_segs
        x = -hx + u * L
        # sag between poles (5 bays -> sin peaks at poles!)
        sag = abs(math.sin(u * math.pi * 4.0)) * 0.075
        prof = [
            (-hy - 0.04, 0.0),
            (-hy, eave_h - sag * 0.5),
            (-hy * 0.48, (eave_h + ridge_h) * 0.5 - sag * 1.1),
            (0.0, ridge_h - sag * 0.65),
            (hy * 0.48, (eave_h + ridge_h) * 0.5 - sag * 1.1),
            (hy, eave_h - sag * 0.5),
            (hy + 0.04, 0.0),
        ]
        rings.append([bm.verts.new((x, py, pz)) for py, pz in prof])

    for i in range(nx_segs):
        r0, r1 = rings[i], rings[i + 1]
        for k in range(len(r0) - 1):
            f = bm.faces.new((r0[k], r1[k], r1[k + 1], r0[k + 1]))
            f.material_index = 0
            u0, u1 = i / nx_segs * 2.0, (i + 1) / nx_segs * 2.0
            v0, v1 = r0[k].co.z / ridge_h, r0[k + 1].co.z / ridge_h
            for loop, uv in zip(f.loops, [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]):
                loop[uv_layer].uv = (uv[0], max(0.01, min(0.99, uv[1])))

    # End walls (rear closed solid; front +X has recessed dark doorway flap tied open!)
    f_rear = bm.faces.new(list(reversed(rings[0])))
    f_rear.material_index = 0
    for loop in f_rear.loops:
        p = loop.vert.co
        loop[uv_layer].uv = ((p.y / W + 0.5), max(0.01, min(0.99, p.z / ridge_h)))

    f_front = bm.faces.new(rings[-1])
    f_front.material_index = 0
    for loop in f_front.loops:
        p = loop.vert.co
        loop[uv_layer].uv = ((p.y / W + 0.5), max(0.01, min(0.99, p.z / ridge_h)))

    # Dark recessed interior door opening panel + rolled/tied-back canvas triangles on +X!
    add_box(bm, (hx + 0.015, 0.0, 1.05), (0.04, 1.24, 2.08), mat_idx=2, local_uv=True)
    for sy in (-1, 1):
        add_box(bm, (hx + 0.08, sy * 0.78, 1.15), (0.14, 0.34, 2.15), rot=(sy * 0.14, 0, sy * 0.15), bevel=0.05, mat_idx=0, local_uv=True)
    # Wood center pole & ridge cap visible at entrance
    add_cyl(bm, (hx + 0.06, 0.0, 1.62), 0.055, 0.055, 3.24, segs=8, mat_idx=1)

    # Side canvas eave windows (2 per side, recessed dark mesh frames)
    for sx in (-2.0, 2.0):
        for sy in (-1, 1):
            add_box(bm, (sx, sy * (hy + 0.02), 1.10), (1.05, 0.06, 0.68), mat_idx=2, local_uv=True)
            add_box(bm, (sx, sy * (hy + 0.05), 1.48), (1.16, 0.08, 0.12), bevel=0.02, mat_idx=0, local_uv=True)

    # Stove-pipe chimney vent poking through roof slope
    add_cyl(bm, (-1.8, 0.95, 2.95), 0.10, 0.10, 0.85, segs=10, mat_idx=2)
    add_cyl(bm, (-1.8, 0.95, 3.40), 0.18, 0.05, 0.10, segs=10, mat_idx=2)

    # 10 perimeter taut guy-ropes & wooden stakes!
    for ix in range(5):
        gx = -hx + 0.3 + ix * ((L - 0.6) / 4.0)
        for sy in (-1, 1):
            add_rod(bm, (gx, sy * hy, eave_h - 0.03), (gx, sy * (hy + 1.02), 0.12), 0.014, segs=4, mat_idx=1)
            add_rod(bm, (gx, sy * (hy + 1.06), 0.0), (gx, sy * (hy + 0.98), 0.34), 0.032, segs=5, mat_idx=1)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=45.0)
    ucx = [ucx_box(name, 1, (0, 0, 1.55), (L, W, 3.1))]
    return obj, ucx


# ---------------------------------------------------------------------------
# 8B. Quonset / Rubb Hangar (13.6 m x 8.4 m x 4.75 m)
# ---------------------------------------------------------------------------
def build_hangar_quonset():
    name = "SM_Hangar_Quonset"
    mats = ["MI_Kit_Corrugated", "MI_Kit_ConcreteWall", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()
    L, W = 13.6, 8.4
    base_h = 0.44
    arch_r = W * 0.5
    hx = L * 0.5
    segs_arch = 16
    bays = 6

    # Bevelled concrete foundation apron / curb
    add_box(bm, (0, 0, base_h * 0.5), (L + 0.40, W + 0.50, base_h), bevel=0.04, mat_idx=1, uv_z_min=0.0, uv_z_max=1.5)

    # Corrugated arched shell loft
    rings = []
    for ib in range(bays + 1):
        x = -hx + ib * (L / bays)
        ring = []
        for k in range(segs_arch + 1):
            ang = math.pi * k / segs_arch  # 0 (+Y) -> pi (-Y)
            py = math.cos(ang) * arch_r
            pz = base_h + math.sin(ang) * (arch_r * 1.02)
            ring.append(bm.verts.new((x, py, pz)))
        rings.append(ring)

    for i in range(bays):
        r0, r1 = rings[i], rings[i + 1]
        for k in range(segs_arch):
            f = bm.faces.new((r0[k], r0[k + 1], r1[k + 1], r1[k]))
            f.material_index = 0
            u0, u1 = k / segs_arch * 4.0, (k + 1) / segs_arch * 4.0
            v0, v1 = i / bays, (i + 1) / bays
            for loop, uv in zip(f.loops, [(u0, v0), (u1, v0), (u1, v1), (u0, v1)]):
                loop[uv_layer].uv = uv

    # End walls closed
    fe0 = bm.faces.new(list(reversed(rings[0])))
    fe1 = bm.faces.new(rings[-1])
    for fe in (fe0, fe1):
        fe.material_index = 0
        for loop in fe.loops:
            p = loop.vert.co
            loop[uv_layer].uv = ((p.y / W + 0.5) * 2.0, max(0.01, min(0.99, p.z / 4.8)))

    # 7 crisp external arched stiffening ribs (massive shadow contrast from 45 deg sun!)
    for ib in range(bays + 1):
        rx = -hx + ib * (L / bays)
        for k in range(segs_arch):
            a0 = math.pi * k / segs_arch
            a1 = math.pi * (k + 1) / segs_arch
            p0 = (rx, math.cos(a0) * (arch_r + 0.08), base_h + math.sin(a0) * (arch_r * 1.02 + 0.08))
            p1 = (rx, math.cos(a1) * (arch_r + 0.08), base_h + math.sin(a1) * (arch_r * 1.02 + 0.08))
            add_beam(bm, p0, p1, 0.22, 0.16, mat_idx=2)

    # Front (+X) heavy framed sliding vehicle doors (4.6 m wide x 3.45 m tall)
    add_box(bm, (hx + 0.10, 0.0, 2.08), (0.24, 5.10, 3.66), bevel=0.02, mat_idx=2, local_uv=True)
    # Recessed dark bay interior backing
    add_box(bm, (hx + 0.03, 0.0, 1.92), (0.06, 4.48, 3.36), mat_idx=2, local_uv=True)
    # Two sliding door leaves slightly ajar revealing black hangar interior!
    for sy in (-1, 1):
        add_box(bm, (hx + 0.22, sy * 1.72, 1.92), (0.10, 1.75, 3.32), bevel=0.02, mat_idx=0, local_uv=True)
    # Personnel door beside main gate
    add_box(bm, (hx + 0.10, -3.12, 1.32), (0.14, 0.96, 2.15), mat_idx=2, local_uv=True)
    # Rear steel vents
    add_box(bm, (-hx - 0.08, 0.0, 2.65), (0.16, 2.40, 0.95), bevel=0.02, mat_idx=2, local_uv=True)

    # 3 roof turbine vents
    for vx in (-3.6, 0.0, 3.6):
        add_cyl(bm, (vx, 0.0, base_h + arch_r * 1.02 + 0.22), 0.24, 0.24, 0.44, segs=10, mat_idx=2)
        add_cyl(bm, (vx, 0.0, base_h + arch_r * 1.02 + 0.56), 0.34, 0.28, 0.28, segs=10, mat_idx=0)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=38.0)
    ucx = [
        ucx_box(name, 1, (0, 0, 1.6), (L, W, 3.2)),
        ucx_box(name, 2, (0, 0, 3.7), (L, W * 0.65, 1.8)),
    ]
    return obj, ucx


# ---------------------------------------------------------------------------
# 9. Wooden Guard Watchtower with Sandbag Top (~3.1k tris)
# ---------------------------------------------------------------------------
def build_watchtower_wood():
    name = "SM_Watchtower_Wood"
    mats = ["MI_Kit_Wood", "MI_Kit_Sandbag", "MI_Kit_Corrugated", "MI_Kit_ConcreteWall", "MI_Kit_SteelDark"]
    bm = bmesh.new()
    rng = random.Random(901)
    b_xy = 1.28  # base half-width 2.56 m
    t_xy = 1.12  # deck half-width 2.24 m
    deck_z = 3.85

    # 4 concrete pier footings + heavy tapered corner timber posts up to roof
    corners_b = [(-b_xy, -b_xy), (b_xy, -b_xy), (b_xy, b_xy), (-b_xy, b_xy)]
    corners_t = [(-t_xy, -t_xy), (t_xy, -t_xy), (t_xy, t_xy), (-t_xy, t_xy)]
    for (bx, by), (tx, ty) in zip(corners_b, corners_t):
        add_box(bm, (bx, by, 0.14), (0.36, 0.36, 0.28), bevel=0.025, mat_idx=3, local_uv=True)
        add_beam(bm, (bx, by, 0.22), (tx, ty, deck_z), 0.17, 0.17, mat_idx=0, bevel=0.015)
        # Upper roof support posts
        add_beam(bm, (tx, ty, deck_z), (tx, ty, 6.20 if tx < 0 else 5.95), 0.14, 0.14, mat_idx=0, bevel=0.012)

    # 2 tiers of horizontal girts + X-bracing on all 4 sides!
    for i in range(4):
        j = (i + 1) % 4
        b0, b1 = corners_b[i], corners_b[j]
        t0, t1 = corners_t[i], corners_t[j]
        m0 = ((b0[0] + t0[0]) * 0.5, (b0[1] + t0[1]) * 0.5, 1.98)
        m1 = ((b1[0] + t1[0]) * 0.5, (b1[1] + t1[1]) * 0.5, 1.98)
        add_beam(bm, m0, m1, 0.11, 0.11, mat_idx=0)
        # lower X-brace
        add_beam(bm, (b0[0], b0[1], 0.30), m1, 0.085, 0.085, mat_idx=0)
        add_beam(bm, (b1[0], b1[1], 0.30), m0, 0.085, 0.085, mat_idx=0)
        # upper X-brace
        add_beam(bm, m0, (t1[0], t1[1], deck_z - 0.10), 0.085, 0.085, mat_idx=0)
        add_beam(bm, m1, (t0[0], t0[1], deck_z - 0.10), 0.085, 0.085, mat_idx=0)

    # Planked floor deck + overhanging frame joists
    add_box(bm, (0, 0, deck_z - 0.06), (2.76, 2.76, 0.16), bevel=0.02, mat_idx=0, local_uv=True, u_tile=2.0)

    # Timber skirt parapet around deck (0.72 m tall)
    skirt_z = deck_z + 0.38
    for sy in (-1, 1):
        add_box(bm, (0, sy * 1.24, skirt_z), (2.60, 0.09, 0.72), bevel=0.015, mat_idx=0, local_uv=True, u_tile=2.0)
    for sx in (-1, 1):
        add_box(bm, (sx * 1.24, 0, skirt_z), (0.09, 2.50, 0.72), bevel=0.015, mat_idx=0, local_uv=True, u_tile=2.0)

    # Individual pillowy burlap sandbags lining ALL 4 sides of watchtower parapet (2 rows high!)
    for r in range(2):
        rz = deck_z + 0.80 + r * 0.14
        for side in (-1, 1):
            for k in range(5):
                pos = -1.04 + k * 0.52 + (r % 2) * 0.10
                if abs(pos) > 1.18:
                    continue
                add_pillow_sandbag(bm, (pos, side * 1.22, rz), 0.50, 0.30, 0.15, yaw=rng.uniform(-0.05, 0.05), seed=r * 100 + side * 30 + k, mat_idx=1, ring_segs=6, slices=2)
                add_pillow_sandbag(bm, (side * 1.22, pos, rz), 0.50, 0.30, 0.15, yaw=math.pi * 0.5 + rng.uniform(-0.05, 0.05), seed=500 + r * 100 + side * 30 + k, mat_idx=1, ring_segs=6, slices=2)

    # Sloped corrugated metal sun-shade roof with timber rafters + overhanging eaves
    add_box(bm, (0, 0, 6.18), (3.40, 3.40, 0.06), rot=(0, math.radians(6), 0), bevel=0.015, mat_idx=2, local_uv=True, u_tile=2.0)
    for ry in (-1.12, 0.0, 1.12):
        add_beam(bm, (-1.62, ry, 6.26), (1.62, ry, 5.92), 0.09, 0.11, mat_idx=0)

    # Angled wooden climbing ladder along -X side!
    for dy in (-0.28, 0.28):
        add_beam(bm, (-2.35, dy, 0.0), (-1.30, dy, deck_z + 0.1), 0.065, 0.09, mat_idx=0)
    for k in range(13):
        t = (k + 0.6) / 13.5
        lx = -2.35 + (-1.30 + 2.35) * t
        lz = (deck_z + 0.1) * t
        add_rod(bm, (lx, -0.28, lz), (lx, 0.28, lz), 0.025, segs=6, mat_idx=4)

    obj = build_mesh_obj(name, bm, mats, smooth_deg=42.0)
    ucx = [
        ucx_box(name, 1, (0, 0, 1.92), (2.45, 2.45, 3.84)),
        ucx_box(name, 2, (0, 0, 4.95), (2.75, 2.75, 2.30)),
    ]
    return obj, ucx
