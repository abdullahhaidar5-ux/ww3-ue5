"""Reusable Blender 5.3 bmesh geometry, UV, material, UCX collision, and FBX export helpers
for the Desert Storm modular RTS kit (Tools/coh_kit).
"""
from __future__ import annotations

import math
import os
import random
import bpy
import bmesh
from mathutils import Euler, Matrix, Vector

OUT_DIR = r"C:\WW3_Build\Tools\coh_kit\out"
TEX_DIR = os.path.join(OUT_DIR, "textures")
os.makedirs(OUT_DIR, exist_ok=True)


# ---------------------------------------------------------------------------
# Material library (exact names match UE5 MI_Kit_* assets)
# ---------------------------------------------------------------------------
MAT_SPECS: dict[str, tuple[str, str | None]] = {
    "MI_Kit_PlasterWhite": ("T_Kit_PlasterWhite", None),
    "MI_Kit_PlasterRuined": ("T_Kit_PlasterRuined", None),
    "MI_Kit_MudPlaster": ("T_Kit_MudPlaster", None),
    "MI_Kit_ConcreteWall": ("T_Kit_ConcreteWall", None),
    "MI_Kit_Hesco": ("T_Kit_Hesco", None),
    "MI_Kit_SandFill": ("T_Kit_SandFill", None),
    "MI_Kit_Sandbag": ("T_Kit_Sandbag", None),
    "MI_Kit_SteelDark": ("T_Kit_SteelDark", None),
    "MI_Kit_Wood": ("T_Kit_Wood", None),
    "MI_Kit_TentCanvas": ("T_Kit_TentCanvas", None),
    "MI_Kit_Corrugated": ("T_Kit_Corrugated", None),
    "MI_Kit_RefineryMetal": ("T_Kit_RefineryMetal", None),
    "MI_Kit_Container_Tan": ("T_Kit_Container", "T_Kit_Container_Tan"),
    "MI_Kit_Container_Green": ("T_Kit_Container", "T_Kit_Container_Green"),
    "MI_Kit_Container_RustRed": ("T_Kit_Container", "T_Kit_Container_RustRed"),
    "MI_Kit_Props": ("T_Kit_Props", None),
}

# Prop 4-quadrant UV sub-boxes (u0, v0, u1, v1) in Blender UV space (v=0 bottom, v=1 top)
QUAD_OLIVE = (0.02, 0.52, 0.48, 0.98)     # TL in top-down PNG
QUAD_OLIVE_CLEAN = (0.04, 0.84, 0.46, 0.97)  # top solid strip (no stencil/stripe)
QUAD_RUST = (0.52, 0.52, 0.98, 0.98)      # TR in top-down PNG
QUAD_RUST_CLEAN = (0.54, 0.82, 0.96, 0.97)   # top solid strip (no stripe)
QUAD_RUBBER = (0.02, 0.02, 0.48, 0.48)    # BL in top-down PNG
QUAD_WHITE = (0.52, 0.02, 0.98, 0.48)     # BR in top-down PNG

_MAT_CACHE: dict[str, bpy.types.Material] = {}


def get_material(mat_name: str) -> bpy.types.Material:
    if mat_name in _MAT_CACHE and _MAT_CACHE[mat_name].name in bpy.data.materials:
        return _MAT_CACHE[mat_name]
    if mat_name in bpy.data.materials:
        _MAT_CACHE[mat_name] = bpy.data.materials[mat_name]
        return _MAT_CACHE[mat_name]

    tex_prefix, bc_override = MAT_SPECS[mat_name]
    bc_name = bc_override or tex_prefix
    mat = bpy.data.materials.new(mat_name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    out.location = (650, 0)
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.location = (320, 0)
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    def _load_tex(fname: str, cs: str):
        p = os.path.join(TEX_DIR, fname)
        img = bpy.data.images.load(p, check_existing=True)
        img.colorspace_settings.name = cs
        return img

    bc_node = nt.nodes.new("ShaderNodeTexImage")
    bc_node.location = (-320, 260)
    bc_node.image = _load_tex(f"{bc_name}_BC.png", "sRGB")

    orm_node = nt.nodes.new("ShaderNodeTexImage")
    orm_node.location = (-320, -20)
    orm_node.image = _load_tex(f"{tex_prefix}_ORM.png", "Non-Color")

    sep = nt.nodes.new("ShaderNodeSeparateColor")
    sep.location = (-30, -20)
    nt.links.new(orm_node.outputs["Color"], sep.inputs["Color"])

    # Multiply BC by AO slightly for accurate EEVEE preview (UE5 uses dedicated AO or baked ORM.R)
    mix_ao = nt.nodes.new("ShaderNodeMix")
    mix_ao.data_type = "RGBA"
    mix_ao.blend_type = "MULTIPLY"
    mix_ao.inputs["Factor"].default_value = 0.65
    mix_ao.location = (80, 260)
    nt.links.new(bc_node.outputs["Color"], mix_ao.inputs["A"])
    nt.links.new(sep.outputs["Red"], mix_ao.inputs["B"])
    nt.links.new(mix_ao.outputs["Result"], bsdf.inputs["Base Color"])
    nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
    nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

    # Normal map (DX -Y -> invert G for Blender OpenGL viewport preview!)
    n_node = nt.nodes.new("ShaderNodeTexImage")
    n_node.location = (-460, -320)
    n_node.image = _load_tex(f"{tex_prefix}_N.png", "Non-Color")
    n_sep = nt.nodes.new("ShaderNodeSeparateColor")
    n_sep.location = (-200, -320)
    n_inv = nt.nodes.new("ShaderNodeMath")
    n_inv.operation = "SUBTRACT"
    n_inv.inputs[0].default_value = 1.0
    n_inv.location = (-40, -350)
    n_comb = nt.nodes.new("ShaderNodeCombineColor")
    n_comb.location = (110, -320)
    n_map = nt.nodes.new("ShaderNodeNormalMap")
    n_map.inputs["Strength"].default_value = 1.0
    n_map.location = (260, -320)
    nt.links.new(n_node.outputs["Color"], n_sep.inputs["Color"])
    nt.links.new(n_sep.outputs["Red"], n_comb.inputs["Red"])
    nt.links.new(n_sep.outputs["Green"], n_inv.inputs[1])
    nt.links.new(n_inv.outputs["Value"], n_comb.inputs["Green"])
    nt.links.new(n_sep.outputs["Blue"], n_comb.inputs["Blue"])
    nt.links.new(n_comb.outputs["Color"], n_map.inputs["Color"])
    nt.links.new(n_map.outputs["Normal"], bsdf.inputs["Normal"])

    _MAT_CACHE[mat_name] = mat
    return mat


def attach_materials(obj: bpy.types.Object, mat_names: list[str]) -> dict[str, int]:
    obj.data.materials.clear()
    mapping = {}
    for i, mn in enumerate(mat_names):
        obj.data.materials.append(get_material(mn))
        mapping[mn] = i
    return mapping


# ---------------------------------------------------------------------------
# UV helpers (ground-aligned V so Z=0 picks up dust gradient automatically!)
# ---------------------------------------------------------------------------
def _apply_uv_to_faces(
    bm: bmesh.types.BMesh,
    faces: list[bmesh.types.BMFace],
    uv_layer,
    uv_z_min: float = 0.0,
    uv_z_max: float = 3.0,
    uv_scale_u: float = 0.35,
    uv_box: tuple[float, float, float, float] | None = None,
    uv_mode: str = "world_z",
    uv_scale_top: float = 0.35,
) -> None:
    zr = max(0.05, uv_z_max - uv_z_min)
    for f in faces:
        n = f.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            co = loop.vert.co
            if uv_mode == "box_fit" and uv_box is not None:
                continue  # handled by caller
            if az > 0.68:
                u = co.x * uv_scale_top
                v = co.y * uv_scale_top
            elif ax >= ay:
                u = co.y * uv_scale_u
                v = (co.z - uv_z_min) / zr
            else:
                u = co.x * uv_scale_u
                v = (co.z - uv_z_min) / zr
            if uv_box is not None:
                u0, v0, u1, v1 = uv_box
                u = u0 + (u % 1.0) * (u1 - u0)
                v = v0 + max(0.0, min(1.0, v)) * (v1 - v0)
            else:
                v = max(0.002, min(0.998, v))
            loop[uv_layer].uv = (u, v)


def project_box_uv_local(
    bm: bmesh.types.BMesh,
    faces: list[bmesh.types.BMFace],
    uv_layer,
    xform: Matrix,
    size: tuple[float, float, float],
    uv_box: tuple[float, float, float, float] | None = None,
    v_full_stretch: bool = True,
    u_tile: float = 1.0,
) -> None:
    inv = xform.inverted_safe()
    sx, sy, sz = max(0.01, size[0]), max(0.01, size[1]), max(0.01, size[2])
    for f in faces:
        ln = (inv.to_3x3() @ f.normal).normalized()
        ax, ay, az = abs(ln.x), abs(ln.y), abs(ln.z)
        for loop in f.loops:
            p = inv @ loop.vert.co
            if az > 0.65:
                u = (p.x / sx + 0.5)
                v = (p.y / sy + 0.5)
            elif ax >= ay:
                u = (p.y / sy + 0.5) * u_tile
                v = (p.z / sz + 0.5) if v_full_stretch else (p.z / 3.0 + 0.5)
            else:
                u = (p.x / sx + 0.5) * u_tile
                v = (p.z / sz + 0.5) if v_full_stretch else (p.z / 3.0 + 0.5)
            if uv_box is not None:
                u0, v0, u1, v1 = uv_box
                u = u0 + max(0.005, min(0.995, u)) * (u1 - u0)
                v = v0 + max(0.005, min(0.995, v)) * (v1 - v0)
            else:
                v = max(0.002, min(0.998, v))
            loop[uv_layer].uv = (u, v)


def _xform(center, rot=(0.0, 0.0, 0.0)) -> Matrix:
    return Matrix.Translation(Vector(center)) @ Euler(rot, "XYZ").to_matrix().to_4x4()


# ---------------------------------------------------------------------------
# BMesh primitive builders (always bevelled, always UV'd)
# ---------------------------------------------------------------------------
def add_box(
    bm: bmesh.types.BMesh,
    center,
    size,
    rot=(0.0, 0.0, 0.0),
    bevel: float = 0.0,
    bevel_segs: int = 1,
    mat_idx: int = 0,
    uv_z_min: float = 0.0,
    uv_z_max: float = 2.6,
    uv_scale_u: float = 0.35,
    uv_scale_top: float = 0.35,
    uv_box: tuple[float, float, float, float] | None = None,
    local_uv: bool = False,
    u_tile: float = 1.0,
) -> list[bmesh.types.BMFace]:
    uv_layer = bm.loops.layers.uv.verify()
    sx, sy, sz = size
    xf = _xform(center, rot)
    res = bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Diagonal((sx, sy, sz, 1.0)))
    verts = list(res["verts"])
    edges = list({e for v in verts for e in v.link_edges})
    faces = list({f for v in verts for f in v.link_faces})
    if bevel > 0.0:
        b_clamped = min(bevel, min(sx, sy, sz) * 0.32)
        if b_clamped > 1e-4:
            bres = bmesh.ops.bevel(
                bm,
                geom=edges,
                offset=b_clamped,
                segments=bevel_segs,
                profile=0.5,
                affect="EDGES",
                clamp_overlap=True,
            )
            verts = [v for v in (set(verts) | set(bres["verts"])) if v.is_valid]
            faces = list({f for v in verts for f in v.link_faces} | {f for f in bres["faces"] if f.is_valid})
    bmesh.ops.transform(bm, matrix=xf, verts=verts)
    for f in faces:
        f.material_index = mat_idx
    if local_uv or uv_box is not None:
        project_box_uv_local(bm, faces, uv_layer, xf, (sx, sy, sz), uv_box=uv_box, u_tile=u_tile)
    else:
        _apply_uv_to_faces(bm, faces, uv_layer, uv_z_min, uv_z_max, uv_scale_u, uv_scale_top=uv_scale_top)
    return faces


def add_cyl(
    bm: bmesh.types.BMesh,
    center,
    r_bot: float,
    r_top: float,
    height: float,
    segs: int = 16,
    rot=(0.0, 0.0, 0.0),
    mat_idx: int = 0,
    cap_ends: bool = True,
    bevel_caps: float = 0.0,
    uv_z_min: float = 0.0,
    uv_z_max: float | None = None,
    u_tile: float = 1.0,
    uv_box: tuple[float, float, float, float] | None = None,
) -> list[bmesh.types.BMFace]:
    uv_layer = bm.loops.layers.uv.verify()
    xf = _xform(center, rot)
    res = bmesh.ops.create_cone(
        bm,
        cap_ends=cap_ends,
        cap_tris=False,
        segments=segs,
        radius1=r_bot,
        radius2=r_top,
        depth=height,
    )
    verts = list(res["verts"])
    faces = list({f for v in verts for f in v.link_faces})
    if bevel_caps > 0.0 and cap_ends:
        cap_edges = [
            e for e in {e for v in verts for e in v.link_edges}
            if len(e.link_faces) == 2 and abs(e.link_faces[0].normal.dot(e.link_faces[1].normal)) < 0.7
        ]
        if cap_edges:
            bres = bmesh.ops.bevel(
                bm, geom=cap_edges, offset=min(bevel_caps, min(r_bot, r_top, height) * 0.25),
                segments=1, affect="EDGES", clamp_overlap=True,
            )
            verts = [v for v in (set(verts) | set(bres["verts"])) if v.is_valid]
            faces = list({f for v in verts for f in v.link_faces} | {f for f in bres["faces"] if f.is_valid})
    # Cylindrical UV in local space BEFORE transforming
    if uv_z_max is None:
        uv_z_max = height * 0.5
    inv_z = max(0.05, height)
    for f in faces:
        f.material_index = mat_idx
        if abs(f.normal.z) > 0.75:
            for loop in f.loops:
                p = loop.vert.co
                r_ref = max(0.02, max(r_bot, r_top))
                u = 0.5 + (p.x / (2.4 * r_ref))
                v = 0.5 + (p.y / (2.4 * r_ref))
                if uv_box is not None:
                    # Keep circular caps inside clean upper band of quadrant to avoid side stripes/stencils!
                    u0, v0, u1, v1 = uv_box
                    vh = v1 - v0
                    cv0 = v0 + vh * 0.72 if vh > 0.35 else v0
                    u = u0 + max(0.04, min(0.96, u)) * (u1 - u0)
                    v = cv0 + max(0.04, min(0.96, v)) * (v1 - cv0)
                loop[uv_layer].uv = (u, v)
        else:
            for loop in f.loops:
                p = loop.vert.co
                ang = math.atan2(p.y, p.x) / (2.0 * math.pi) + 0.5
                u = ang * u_tile
                v = (p.z + height * 0.5) / inv_z
                if uv_box is not None:
                    u0, v0, u1, v1 = uv_box
                    u = u0 + (u % 1.0) * (u1 - u0)
                    v = v0 + max(0.01, min(0.99, v)) * (v1 - v0)
                else:
                    v = max(0.002, min(0.998, v))
                loop[uv_layer].uv = (u, v)
    bmesh.ops.transform(bm, matrix=xf, verts=verts)
    return faces


def add_beam(
    bm: bmesh.types.BMesh,
    p0,
    p1,
    width: float,
    depth: float | None = None,
    mat_idx: int = 0,
    bevel: float = 0.0,
    uv_box: tuple[float, float, float, float] | None = None,
) -> None:
    v0 = Vector(p0)
    v1 = Vector(p1)
    dv = v1 - v0
    length = dv.length
    if length < 1e-4:
        return
    if depth is None:
        depth = width
    mid = (v0 + v1) * 0.5
    q = Vector((0.0, 0.0, 1.0)).rotation_difference(dv.normalized())
    rot = q.to_euler("XYZ")
    add_box(bm, mid, (width, depth, length), rot=rot, bevel=bevel, mat_idx=mat_idx, uv_box=uv_box, local_uv=True)


def add_rod(
    bm: bmesh.types.BMesh,
    p0,
    p1,
    radius: float,
    segs: int = 6,
    mat_idx: int = 0,
    cap_ends: bool = True,
    uv_box: tuple[float, float, float, float] | None = None,
) -> None:
    v0 = Vector(p0)
    v1 = Vector(p1)
    dv = v1 - v0
    length = dv.length
    if length < 1e-4:
        return
    mid = (v0 + v1) * 0.5
    q = Vector((0.0, 0.0, 1.0)).rotation_difference(dv.normalized())
    add_cyl(bm, mid, radius, radius, length, segs=segs, rot=q.to_euler("XYZ"), mat_idx=mat_idx, cap_ends=cap_ends, uv_box=uv_box)


def add_pillow_sandbag(
    bm: bmesh.types.BMesh,
    center,
    length: float = 0.56,
    width: float = 0.34,
    height: float = 0.165,
    yaw: float = 0.0,
    pitch: float = 0.0,
    roll: float = 0.0,
    seed: int = 0,
    mat_idx: int = 0,
    ring_segs: int = 8,
    slices: int = 3,
) -> None:
    """Sculpted pillowy burlap sandbag with pinched ends (~52 tris per bag when slices=3, ring_segs=8)."""
    rng = random.Random(seed)
    uv_layer = bm.loops.layers.uv.verify()
    # Profile slices along X from -0.5..+0.5
    xs = [-0.50, -0.34, 0.0, 0.34, 0.50] if slices == 3 else [-0.50, -0.30, 0.30, 0.50]
    rings = []
    for xi, t in enumerate(xs):
        end_fade = math.sqrt(max(0.18, 1.0 - (t / 0.54) ** 2))
        if abs(t) >= 0.49:
            sx = 0.72  # blunt rectangular sewn seam ear (not pointy cone!)
            sz = 0.44
        else:
            sx = end_fade * (1.0 + rng.uniform(-0.04, 0.04))
            sz = end_fade * (1.0 + rng.uniform(-0.05, 0.05))
        ring = []
        for k in range(ring_segs):
            ang = 2.0 * math.pi * k / ring_segs
            cy = math.cos(ang)
            cz = math.sin(ang)
            # slightly flattened bottom & pillowed top
            y = cy * (width * 0.5) * sx * (1.0 + rng.uniform(-0.03, 0.03))
            z = cz * (height * 0.5) * sz
            if cz < 0.0:
                z *= 0.80  # flatten resting bottom slightly
            else:
                z *= 1.08
            x = t * length
            ring.append(bm.verts.new((x, y, z)))
        rings.append(ring)

    new_faces = []
    for i in range(len(rings) - 1):
        r0, r1 = rings[i], rings[i + 1]
        for k in range(ring_segs):
            kn = (k + 1) % ring_segs
            f = bm.faces.new((r0[k], r1[k], r1[kn], r0[kn]))
            f.material_index = mat_idx
            new_faces.append(f)
    # end caps
    f0 = bm.faces.new(list(reversed(rings[0])))
    f1 = bm.faces.new(rings[-1])
    f0.material_index = mat_idx
    f1.material_index = mat_idx
    new_faces.extend([f0, f1])

    # UV per bag so stitched seams sit at X ends and subtle offset gives bag-to-bag color variance
    u_off = rng.uniform(0.0, 0.6)
    v_off = rng.uniform(0.05, 0.45)
    for f in new_faces:
        for loop in f.loops:
            p = loop.vert.co
            u = (p.x / length + 0.5) * 0.96 + 0.02
            v = ((p.y / width + 0.5) * 0.45 + (p.z / height + 0.5) * 0.45) * 0.55 + v_off * 0.45
            loop[uv_layer].uv = (max(0.005, min(0.995, u)), max(0.05, min(0.95, v)))

    # Subtle overall sag/warp + transform
    all_verts = [v for r in rings for v in r]
    xf = _xform(center, (roll, pitch, yaw))
    bmesh.ops.transform(bm, matrix=xf, verts=all_verts)


def add_extruded_poly(
    bm: bmesh.types.BMesh,
    pts_2d: list[tuple[float, float]],
    z0: float,
    z1: float,
    mat_idx: int = 0,
    uv_z_min: float = 0.0,
    uv_z_max: float = 3.0,
    uv_scale_u: float = 0.35,
) -> list[bmesh.types.BMFace]:
    uv_layer = bm.loops.layers.uv.verify()
    bot = [bm.verts.new((x, y, z0)) for x, y in pts_2d]
    top = [bm.verts.new((x, y, z1)) for x, y in pts_2d]
    n = len(pts_2d)
    faces = []
    f_bot = bm.faces.new(list(reversed(bot)))
    f_top = bm.faces.new(top)
    faces.extend([f_bot, f_top])
    for i in range(n):
        j = (i + 1) % n
        faces.append(bm.faces.new((bot[i], bot[j], top[j], top[i])))
    for f in faces:
        f.material_index = mat_idx
    _apply_uv_to_faces(bm, faces, uv_layer, uv_z_min, uv_z_max, uv_scale_u)
    return faces


# ---------------------------------------------------------------------------
# Mesh finalization & UCX collision builders
# ---------------------------------------------------------------------------
def build_mesh_obj(name: str, bm: bmesh.types.BMesh, mat_names: list[str], smooth_deg: float = 40.0, center_pivot: bool = True) -> bpy.types.Object:
    # Ensure zero n-gons so Blender FBX computes clean tangent space for UE5 normal maps!
    ngons = [f for f in bm.faces if len(f.verts) > 4]
    if ngons:
        bmesh.ops.triangulate(bm, faces=ngons)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    if center_pivot and bm.verts:
        xs = [v.co.x for v in bm.verts]
        ys = [v.co.y for v in bm.verts]
        zs = [v.co.z for v in bm.verts]
        # Shift so min Z = 0 (keep X/Y centered only if requested; actually caller places carefully)
        dz = -min(zs)
        if abs(dz) > 1e-4:
            bmesh.ops.translate(bm, vec=(0.0, 0.0, dz), verts=bm.verts)

    mesh = bpy.data.meshes.new(name)
    # CRITICAL: populate mesh.materials BEFORE bm.to_mesh(mesh), otherwise Blender 5.3
    # clamps every polygon.material_index to 0!
    for mn in mat_names:
        mesh.materials.append(get_material(mn))
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)

    # Smart angle-based smooth shading (Blender 5.3 compatible — no use_auto_smooth!)
    cos_thr = math.cos(math.radians(smooth_deg))
    bm2 = bmesh.new()
    bm2.from_mesh(mesh)
    bm2.normal_update()
    for e in bm2.edges:
        if len(e.link_faces) == 2:
            e.smooth = e.link_faces[0].normal.dot(e.link_faces[1].normal) >= cos_thr
        else:
            e.smooth = False
    for f in bm2.faces:
        f.smooth = any(e.smooth for e in f.edges)
    bm2.to_mesh(mesh)
    bm2.free()
    mesh.update()
    return obj


def _make_ucx_obj(name: str, bm: bmesh.types.BMesh) -> bpy.types.Object:
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    obj.display_type = "WIRE"
    obj.hide_render = True
    bpy.context.scene.collection.objects.link(obj)
    return obj


def ucx_box(parent_name: str, idx: int, center, size, rot=(0.0, 0.0, 0.0)) -> bpy.types.Object:
    bm = bmesh.new()
    xf = _xform(center, rot) @ Matrix.Diagonal((size[0], size[1], size[2], 1.0))
    bmesh.ops.create_cube(bm, size=1.0, matrix=xf)
    return _make_ucx_obj(f"UCX_{parent_name}_{idx:02d}", bm)


def ucx_cyl(parent_name: str, idx: int, center, radius: float, height: float, segs: int = 10, rot=(0.0, 0.0, 0.0)) -> bpy.types.Object:
    bm = bmesh.new()
    res = bmesh.ops.create_cone(bm, cap_ends=True, cap_tris=False, segments=segs, radius1=radius, radius2=radius, depth=height)
    bmesh.ops.transform(bm, matrix=_xform(center, rot), verts=res["verts"])
    return _make_ucx_obj(f"UCX_{parent_name}_{idx:02d}", bm)


def count_tris(obj: bpy.types.Object) -> int:
    return sum(max(1, len(p.vertices) - 2) for p in obj.data.polygons)


def mesh_bounds(obj: bpy.types.Object) -> tuple[list[float], list[float]]:
    pts = [obj.matrix_world @ Vector(c) for c in obj.bound_box]
    mn = [round(min(p[i] for p in pts), 3) for i in range(3)]
    mx = [round(max(p[i] for p in pts), 3) for i in range(3)]
    return mn, mx


def export_fbx(obj: bpy.types.Object, ucx_objs: list[bpy.types.Object], out_path: str) -> dict:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    for u in ucx_objs:
        u.hide_viewport = False
        u.select_set(True)
    bpy.context.view_layer.objects.active = obj

    bpy.ops.export_scene.fbx(
        filepath=out_path,
        use_selection=True,
        global_scale=1.0,
        apply_unit_scale=True,
        apply_scale_options="FBX_SCALE_ALL",
        axis_forward="X",
        axis_up="Z",
        object_types={"MESH"},
        mesh_smooth_type="FACE",
        use_tspace=True,
        bake_space_transform=True,
        add_leaf_bones=False,
    )
    mn, mx = mesh_bounds(obj)
    return {
        "name": obj.name,
        "fbx": os.path.basename(out_path),
        "tris": count_tris(obj),
        "materials": [m.name for m in obj.data.materials if m],
        "ucx_count": len(ucx_objs),
        "bounds_min_m": mn,
        "bounds_max_m": mx,
        "size_m": [round(mx[i] - mn[i], 3) for i in range(3)],
    }
