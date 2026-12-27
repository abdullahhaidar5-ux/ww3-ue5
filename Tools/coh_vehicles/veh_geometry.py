"""Shared Blender 5.3 BMesh vehicle modeling, UV, material, and FBX export helpers
for Tools/coh_vehicles/.

Coordinate convention:
- Meters in Blender (+X forward, +Y left, +Z up, Z=0 ground plane)
- FBX exported with axis_forward='X', axis_up='Z', global_scale=1.0, bake_space_transform=True
  (UE 5.8 imports 1 m -> 100 cm, +X forward, +Z up — matches coh_kit/kit_geometry.py!)
- Every part mesh is exported with its pivot at its OWN rotation origin (0, 0, 0), and exact
  parent-relative offset in centimeters is recorded in vehicles_manifest.json.
"""
from __future__ import annotations

import math
import os
import bpy
import bmesh
from mathutils import Euler, Matrix, Vector

THIS_DIR = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(THIS_DIR, "out")
TEX_DIR = os.path.join(OUT_DIR, "textures")
os.makedirs(OUT_DIR, exist_ok=True)

# Material slot name -> (tex_stem, is_masked_decal)
VEH_MAT_SPECS: dict[str, tuple[str, bool]] = {
    "MI_Veh_US_CARC_Tan": ("T_Veh_US_CARC_Tan", False),
    "MI_Veh_US_CARC_Trim": ("T_Veh_US_CARC_Trim", False),
    "MI_Veh_OPFOR_OliveSand": ("T_Veh_OPFOR_OliveSand", False),
    "MI_Veh_OPFOR_T55_Worn": ("T_Veh_OPFOR_T55_Worn", False),
    "MI_Veh_Hilux_White": ("T_Veh_Hilux_White", False),
    "MI_Veh_Hilux_RustRed": ("T_Veh_Hilux_RustRed", False),
    "MI_Veh_Gunmetal": ("T_Veh_Gunmetal", False),
    "MI_Veh_TrackRubber": ("T_Veh_TrackRubber", False),
    "MI_Veh_OpticsGlass": ("T_Veh_OpticsGlass", False),
    "MI_Veh_DetailsAtlas": ("T_Veh_DetailsAtlas", False),
    "MI_Veh_Decals_US": ("T_Veh_Decals_US", True),
    "MI_Veh_Decals_OPFOR": ("T_Veh_Decals_OPFOR", True),
    "MI_Veh_Gunner_US": ("T_Veh_Gunner_US", False),
    "MI_Veh_Gunner_OPFOR": ("T_Veh_Gunner_OPFOR", False),
}

# Gunner atlas UV sub-boxes (top half v=0.52..0.98 = helmet/keffiyeh; bottom half v=0.02..0.48 = uniform/vest)
UV_GUNNER_HEAD = (0.04, 0.54, 0.96, 0.96)
UV_GUNNER_TORSO = (0.04, 0.04, 0.48, 0.46)
UV_GUNNER_CLOTH = (0.52, 0.04, 0.96, 0.46)

# UV sub-boxes (u0, v0, u1, v1) in Blender UV space (v=0 bottom, v=1 top!)
UV_TRACK_BAND = (0.0, 0.0, 1.0, 0.50)     # bottom half of T_Veh_TrackRubber
UV_TIRE_TREAD = (0.0, 0.50, 1.0, 1.0)     # top half of T_Veh_TrackRubber
UV_TIRE_SIDE = (0.0, 0.50, 0.25, 0.62)    # clean dark dusty sidewall strip

UV_DET_STOWAGE = (0.02, 0.52, 0.48, 0.98)   # TL: olive jerrycan/ammo/box
UV_DET_GRILLE = (0.52, 0.52, 0.98, 0.98)    # TR: louvered engine deck grille
UV_DET_DRUM = (0.02, 0.02, 0.24, 0.48)      # BL-left: rusted fuel drum
UV_DET_LOG = (0.26, 0.02, 0.48, 0.48)       # BL-right: unditching wood log
UV_DET_HEADLIGHT = (0.54, 0.76, 0.73, 0.96) # BR-TL: clear lens
UV_DET_AMBER = (0.77, 0.76, 0.96, 0.96)     # BR-TR: amber indicator/CIP
UV_DET_TAILLIGHT = (0.54, 0.54, 0.96, 0.72) # BR-B: red taillight (Wait: let's fix row order!)
# Note: in top-down PNG, y=0.5..0.75 is Blender v=0.25..0.50; y=0.75..1.0 is Blender v=0.0..0.25!
UV_DET_HEADLIGHT = (0.54, 0.28, 0.72, 0.46)
UV_DET_AMBER = (0.78, 0.28, 0.96, 0.46)
UV_DET_TAILLIGHT = (0.56, 0.04, 0.94, 0.22)

# Decal atlas cells (4 cols x 2 rows; row 0 = top -> Blender v=0.5..1.0, row 1 = bot -> Blender v=0.0..0.5)
def decal_uv(col: int, row: int) -> tuple[float, float, float, float]:
    u0 = col * 0.25 + 0.004
    u1 = (col + 1) * 0.25 - 0.004
    v1 = 1.0 - row * 0.5 - 0.004
    v0 = 1.0 - (row + 1) * 0.5 + 0.004
    return (u0, v0, u1, v1)


_MAT_CACHE: dict[str, bpy.types.Material] = {}


def reset_mat_cache() -> None:
    _MAT_CACHE.clear()


def get_material(mat_name: str) -> bpy.types.Material:
    if mat_name in _MAT_CACHE and _MAT_CACHE[mat_name].name in bpy.data.materials:
        return _MAT_CACHE[mat_name]
    if mat_name in bpy.data.materials:
        _MAT_CACHE[mat_name] = bpy.data.materials[mat_name]
        return _MAT_CACHE[mat_name]

    tex_stem, is_masked = VEH_MAT_SPECS[mat_name]
    mat = bpy.data.materials.new(mat_name)
    mat.use_nodes = True
    nt = mat.node_tree
    nt.nodes.clear()

    out = nt.nodes.new("ShaderNodeOutputMaterial")
    out.location = (680, 0)
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.location = (340, 0)
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    def _load(fname: str, cs: str):
        p = os.path.join(TEX_DIR, fname)
        img = bpy.data.images.load(p, check_existing=True)
        img.colorspace_settings.name = cs
        return img

    bc_node = nt.nodes.new("ShaderNodeTexImage")
    bc_node.location = (-360, 260)
    bc_node.image = _load(f"{tex_stem}_BC.png", "sRGB")

    orm_node = nt.nodes.new("ShaderNodeTexImage")
    orm_node.location = (-360, -20)
    orm_node.image = _load(f"{tex_stem}_ORM.png", "Non-Color")

    sep = nt.nodes.new("ShaderNodeSeparateColor")
    sep.location = (-60, -20)
    nt.links.new(orm_node.outputs["Color"], sep.inputs["Color"])

    if is_masked:
        nt.links.new(bc_node.outputs["Color"], bsdf.inputs["Base Color"])
        nt.links.new(bc_node.outputs["Alpha"], bsdf.inputs["Alpha"])
        mat.blend_method = "CLIP" if hasattr(mat, "blend_method") else "OPAQUE"
        if hasattr(mat, "alpha_threshold"):
            mat.alpha_threshold = 0.35
        bsdf.inputs["Roughness"].default_value = 0.85
        bsdf.inputs["Metallic"].default_value = 0.0
    else:
        mix_ao = nt.nodes.new("ShaderNodeMix")
        mix_ao.data_type = "RGBA"
        mix_ao.blend_type = "MULTIPLY"
        mix_ao.inputs["Factor"].default_value = 0.60
        mix_ao.location = (90, 260)
        nt.links.new(bc_node.outputs["Color"], mix_ao.inputs["A"])
        nt.links.new(sep.outputs["Red"], mix_ao.inputs["B"])
        nt.links.new(mix_ao.outputs["Result"], bsdf.inputs["Base Color"])
        nt.links.new(sep.outputs["Green"], bsdf.inputs["Roughness"])
        nt.links.new(sep.outputs["Blue"], bsdf.inputs["Metallic"])

        n_node = nt.nodes.new("ShaderNodeTexImage")
        n_node.location = (-480, -320)
        n_node.image = _load(f"{tex_stem}_N.png", "Non-Color")
        n_sep = nt.nodes.new("ShaderNodeSeparateColor")
        n_sep.location = (-220, -320)
        n_inv = nt.nodes.new("ShaderNodeMath")
        n_inv.operation = "SUBTRACT"
        n_inv.inputs[0].default_value = 1.0
        n_inv.location = (-50, -350)
        n_comb = nt.nodes.new("ShaderNodeCombineColor")
        n_comb.location = (100, -320)
        n_map = nt.nodes.new("ShaderNodeNormalMap")
        n_map.inputs["Strength"].default_value = 1.0
        n_map.location = (230, -320)
        nt.links.new(n_node.outputs["Color"], n_sep.inputs["Color"])
        nt.links.new(n_sep.outputs["Red"], n_comb.inputs["Red"])
        nt.links.new(n_sep.outputs["Green"], n_inv.inputs[1])
        nt.links.new(n_inv.outputs["Value"], n_comb.inputs["Green"])
        nt.links.new(n_sep.outputs["Blue"], n_comb.inputs["Blue"])
        nt.links.new(n_comb.outputs["Color"], n_map.inputs["Color"])
        nt.links.new(n_map.outputs["Normal"], bsdf.inputs["Normal"])

    _MAT_CACHE[mat_name] = mat
    return mat


def _xform(center, rot=(0.0, 0.0, 0.0)) -> Matrix:
    return Matrix.Translation(Vector(center)) @ Euler(rot, "XYZ").to_matrix().to_4x4()


def _apply_uv_world(
    bm: bmesh.types.BMesh,
    faces: list[bmesh.types.BMFace],
    uv_layer,
    uv_z_min: float = 0.0,
    uv_z_max: float = 2.6,
    u_scale: float = 0.22,
    uv_box: tuple[float, float, float, float] | None = None,
) -> None:
    zr = max(0.10, uv_z_max - uv_z_min)
    for f in faces:
        n = f.normal
        ax, ay, az = abs(n.x), abs(n.y), abs(n.z)
        for loop in f.loops:
            co = loop.vert.co
            if uv_box is not None:
                if az > 0.72:
                    u, v = (co.x * u_scale) % 1.0, (co.y * u_scale) % 1.0
                elif ax >= ay:
                    u, v = (co.y * u_scale) % 1.0, (co.z - uv_z_min) / zr
                else:
                    u, v = (co.x * u_scale) % 1.0, (co.z - uv_z_min) / zr
                u0, v0, u1, v1 = uv_box
                u = u0 + max(0.005, min(0.995, u)) * (u1 - u0)
                v = v0 + max(0.005, min(0.995, v)) * (v1 - v0)
            else:
                # True isotropic tri-planar continuous UV (ZERO anisotropic stretching, ZERO sloped banding!)
                if az > 0.60:
                    # Top / shallow sloped decks use equal X & Y world scale clamped cleanly into upper paint V=[0.52..0.98]
                    # Wrap gently via mirrored triangle wave so there is zero seam jump AND zero 3.7x wood-grain stretch!
                    u = co.x * u_scale
                    wy = (co.y * u_scale) % 2.0
                    wy_m = wy if wy <= 1.0 else (2.0 - wy)
                    v = 0.52 + wy_m * 0.44
                elif ax >= ay:
                    u = co.y * u_scale
                    v = max(0.01, min(0.99, (co.z - uv_z_min) / zr))
                else:
                    u = co.x * u_scale
                    v = max(0.01, min(0.99, (co.z - uv_z_min) / zr))
            loop[uv_layer].uv = (u, v)


def _apply_uv_box_local(
    bm: bmesh.types.BMesh,
    faces: list[bmesh.types.BMFace],
    uv_layer,
    xf: Matrix,
    size: tuple[float, float, float],
    uv_box: tuple[float, float, float, float] | None = None,
) -> None:
    inv = xf.inverted_safe()
    sx, sy, sz = max(0.01, size[0]), max(0.01, size[1]), max(0.01, size[2])
    for f in faces:
        ln = (inv.to_3x3() @ f.normal).normalized()
        ax, ay, az = abs(ln.x), abs(ln.y), abs(ln.z)
        for loop in f.loops:
            p = inv @ loop.vert.co
            if az > 0.65:
                u, v = p.x / sx + 0.5, p.y / sy + 0.5
            elif ax >= ay:
                u, v = p.y / sy + 0.5, p.z / sz + 0.5
            else:
                u, v = p.x / sx + 0.5, p.z / sz + 0.5
            u = max(0.01, min(0.99, u))
            v = max(0.01, min(0.99, v))
            if uv_box is not None:
                u0, v0, u1, v1 = uv_box
                u = u0 + u * (u1 - u0)
                v = v0 + v * (v1 - v0)
            loop[uv_layer].uv = (u, v)


# ---------------------------------------------------------------------------
# High-craft vehicle BMesh builders
# ---------------------------------------------------------------------------
def add_box(
    bm, center, size, rot=(0.0, 0.0, 0.0), bevel: float = 0.012, bevel_segs: int = 1,
    mat_idx: int = 0, uv_z_min: float = 0.0, uv_z_max: float = 2.6, u_scale: float = 0.28,
    uv_box=None, local_uv: bool = False,
):
    uv_layer = bm.loops.layers.uv.verify()
    sx, sy, sz = size
    xf = _xform(center, rot)
    res = bmesh.ops.create_cube(bm, size=1.0, matrix=Matrix.Diagonal((sx, sy, sz, 1.0)))
    verts = list(res["verts"])
    edges = list({e for v in verts for e in v.link_edges})
    faces = list({f for v in verts for f in v.link_faces})
    if bevel > 0.0:
        bc = min(bevel, min(sx, sy, sz) * 0.28)
        if bc > 1e-4:
            bres = bmesh.ops.bevel(bm, geom=edges, offset=bc, segments=bevel_segs, profile=0.5, affect="EDGES", clamp_overlap=True)
            verts = [v for v in (set(verts) | set(bres["verts"])) if v.is_valid]
            faces = list({f for v in verts for f in v.link_faces} | {f for f in bres["faces"] if f.is_valid})
    bmesh.ops.transform(bm, matrix=xf, verts=verts)
    for f in faces:
        f.material_index = mat_idx
    if local_uv or uv_box is not None:
        _apply_uv_box_local(bm, faces, uv_layer, xf, (sx, sy, sz), uv_box=uv_box)
    else:
        _apply_uv_world(bm, faces, uv_layer, uv_z_min, uv_z_max, u_scale)
    return faces


def add_cyl(
    bm, center, r1: float, r2: float, length: float, segs: int = 18,
    rot=(0.0, 0.0, 0.0), mat_idx: int = 0, cap_ends: bool = True, bevel_caps: float = 0.008,
    uv_z_min: float = 0.0, uv_z_max: float = 2.6, u_scale: float = 0.30, uv_box=None,
    cyl_uv: bool = False,
):
    uv_layer = bm.loops.layers.uv.verify()
    xf = _xform(center, rot)
    res = bmesh.ops.create_cone(bm, cap_ends=cap_ends, cap_tris=False, segments=segs, radius1=r1, radius2=r2, depth=length)
    verts = list(res["verts"])
    faces = list({f for v in verts for f in v.link_faces})
    if bevel_caps > 0.0 and cap_ends:
        ce = [e for e in {e for v in verts for e in v.link_edges} if len(e.link_faces) == 2 and abs(e.link_faces[0].normal.dot(e.link_faces[1].normal)) < 0.7]
        if ce:
            bres = bmesh.ops.bevel(bm, geom=ce, offset=min(bevel_caps, min(r1, r2, length) * 0.22), segments=1, profile=0.5, affect="EDGES", clamp_overlap=True)
            verts = [v for v in (set(verts) | set(bres["verts"])) if v.is_valid]
            faces = list({f for v in verts for f in v.link_faces} | {f for f in bres["faces"] if f.is_valid})
    # Assign cylinder UV in local coords before transforming
    if cyl_uv or uv_box is not None:
        u0, v0, u1, v1 = uv_box if uv_box else (0.0, 0.0, 1.0, 1.0)
        hl = max(0.01, length * 0.5)
        for f in faces:
            ln = f.normal
            is_cap = abs(ln.z) > 0.85
            for loop in f.loops:
                p = loop.vert.co
                if is_cap:
                    rm = max(0.01, max(r1, r2))
                    u = 0.5 + 0.45 * (p.x / rm)
                    v = 0.5 + 0.45 * (p.y / rm)
                else:
                    ang = (math.atan2(p.y, p.x) + math.pi) / (2.0 * math.pi)
                    u = ang
                    v = (p.z + hl) / (2.0 * hl)
                loop[uv_layer].uv = (u0 + max(0.005, min(0.995, u)) * (u1 - u0), v0 + max(0.005, min(0.995, v)) * (v1 - v0))
    bmesh.ops.transform(bm, matrix=xf, verts=verts)
    for f in faces:
        f.material_index = mat_idx
    if not cyl_uv and uv_box is None:
        _apply_uv_world(bm, faces, uv_layer, uv_z_min, uv_z_max, u_scale)
    return faces


def add_extrude_xz(
    bm, profile_xz: list[tuple[float, float]], y_center: float, width_y: float,
    mat_idx: int = 0, bevel: float = 0.012, uv_z_min: float = 0.0, uv_z_max: float = 2.6,
    u_scale: float = 0.28, uv_box=None,
):
    """Extrude a 2D (x, z) profile polygon symmetrically across Y of total width width_y."""
    uv_layer = bm.loops.layers.uv.verify()
    hy = width_y * 0.5
    v_pos = [bm.verts.new((px, y_center + hy, pz)) for px, pz in profile_xz]
    v_neg = [bm.verts.new((px, y_center - hy, pz)) for px, pz in profile_xz]
    n = len(profile_xz)
    faces = []
    faces.append(bm.faces.new(list(reversed(v_pos))))
    faces.append(bm.faces.new(v_neg))
    for i in range(n):
        j = (i + 1) % n
        faces.append(bm.faces.new((v_pos[i], v_pos[j], v_neg[j], v_neg[i])))
    verts = v_pos + v_neg
    if bevel > 0.0:
        edges = list({e for v in verts for e in v.link_edges})
        bres = bmesh.ops.bevel(bm, geom=edges, offset=bevel, segments=1, profile=0.5, affect="EDGES", clamp_overlap=True)
        verts = [v for v in (set(verts) | set(bres["verts"])) if v.is_valid]
        faces = list({f for v in verts for f in v.link_faces} | {f for f in bres["faces"] if f.is_valid})
    for f in faces:
        f.material_index = mat_idx
    _apply_uv_world(bm, faces, uv_layer, uv_z_min, uv_z_max, u_scale, uv_box=uv_box)
    return faces


def add_loft_rings(
    bm, rings: list[list[tuple[float, float, float]]], mat_idx: int = 0,
    cap_start: bool = True, cap_end: bool = True, closed_ring: bool = True,
    uv_z_min: float = 0.0, uv_z_max: float = 2.6, u_scale: float = 0.28, uv_box=None,
    scroll_u: bool = False,
):
    """Loft a sequence of equal-length 3D vertex rings (smooth cast turrets, sloped noses, wheel wells)."""
    uv_layer = bm.loops.layers.uv.verify()
    vr = [[bm.verts.new(p) for p in ring] for ring in rings]
    n_rings = len(vr)
    m = len(vr[0])
    faces = []
    for i in range(n_rings - 1):
        r0, r1 = vr[i], vr[i + 1]
        kmax = m if closed_ring else m - 1
        for k in range(kmax):
            kn = (k + 1) % m
            f = bm.faces.new((r0[k], r1[k], r1[kn], r0[kn]))
            f.material_index = mat_idx
            faces.append(f)
            if scroll_u:
                u0, v0, u1, v1 = uv_box if uv_box else (0.0, 0.0, 1.0, 1.0)
                ua = u0 + (i / max(1, n_rings - 1)) * (u1 - u0)
                ub = u0 + ((i + 1) / max(1, n_rings - 1)) * (u1 - u0)
                va = v0 + (k / max(1, m)) * (v1 - v0)
                vb = v0 + ((k + 1) / max(1, m)) * (v1 - v0)
                f.loops[0][uv_layer].uv = (ua, va)
                f.loops[1][uv_layer].uv = (ub, va)
                f.loops[2][uv_layer].uv = (ub, vb)
                f.loops[3][uv_layer].uv = (ua, vb)
    if cap_start and closed_ring and m >= 3:
        fc = bm.faces.new(list(reversed(vr[0])))
        fc.material_index = mat_idx
        faces.append(fc)
    if cap_end and closed_ring and m >= 3:
        fc = bm.faces.new(vr[-1])
        fc.material_index = mat_idx
        faces.append(fc)
    if not scroll_u:
        _apply_uv_world(bm, faces, uv_layer, uv_z_min, uv_z_max, u_scale, uv_box=uv_box)
    return faces


def add_cast_dome(
    bm, center, rx: float, ry: float, hz: float, segs: int = 24, stacks: int = 7,
    rear_stretch: float = 1.25, mat_idx: int = 0, uv_z_min: float = 0.0, uv_z_max: float = 2.6,
    u_scale: float = 0.28, front_cheek_flatten: float = 0.0,
):
    """Build authentic Soviet cast hemispherical turret (T-55A egg / T-72A frying pan)."""
    cx, cy, cz = center
    rings = []
    for s in range(stacks):
        t = s / (stacks - 1)  # 0=base, 1=roof rim
        ang_z = t * (math.pi * 0.44)
        cr = math.cos(ang_z)
        z = cz + math.sin(ang_z) * hz
        # Slight inward undercut at very bottom, flatter broad dome toward top
        if s == 0:
            cr = 0.94
        ring = []
        for k in range(segs):
            a = 2.0 * math.pi * k / segs
            ca, sa = math.cos(a), math.sin(a)
            x_rad = rx * (rear_stretch if ca < 0 else 1.0)
            # Optional cheek flattening / forward turret swell for T-72A
            if front_cheek_flatten > 0 and ca > 0.3:
                ca_eff = ca * (1.0 - front_cheek_flatten * (ca - 0.3))
            else:
                ca_eff = ca
            x = cx + ca_eff * x_rad * cr
            y = cy + sa * ry * cr
            ring.append((x, y, z))
        rings.append(ring)
    # Add recessed flat roof center ring
    top_r = rings[-1]
    roof_ring = [(cx + (p[0] - cx) * 0.55, cy + (p[1] - cy) * 0.55, cz + hz * 1.02) for p in top_r]
    rings.append(roof_ring)
    return add_loft_rings(bm, rings, mat_idx=mat_idx, cap_start=True, cap_end=True, uv_z_min=uv_z_min, uv_z_max=uv_z_max, u_scale=u_scale)


def add_tube_path(
    bm, pts: list[tuple[float, float, float]], radius: float, segs: int = 8,
    mat_idx: int = 0, closed: bool = False, uv_z_min: float = 0.0, uv_z_max: float = 2.6, uv_box=None,
):
    """Sweep a circular cross-section along a polyline (roll cages, tow cables, exhausts, bullbars)."""
    vecs = [Vector(p) for p in pts]
    n = len(vecs)
    rings = []
    up_ref = Vector((0, 0, 1))
    for i in range(n):
        if i == 0:
            t = (vecs[1] - vecs[0]).normalized() if not closed else (vecs[1] - vecs[-1]).normalized()
        elif i == n - 1:
            t = (vecs[-1] - vecs[-2]).normalized() if not closed else (vecs[0] - vecs[-2]).normalized()
        else:
            t = (vecs[i + 1] - vecs[i - 1]).normalized()
        if t.length < 1e-6:
            t = Vector((1, 0, 0))
        ref = Vector((0, 1, 0)) if abs(t.dot(up_ref)) > 0.92 else up_ref
        b1 = t.cross(ref).normalized()
        b2 = t.cross(b1).normalized()
        ring = []
        for k in range(segs):
            a = 2.0 * math.pi * k / segs
            p = vecs[i] + (b1 * math.cos(a) + b2 * math.sin(a)) * radius
            ring.append((p.x, p.y, p.z))
        rings.append(ring)
    if closed:
        rings.append(rings[0][:])
    return add_loft_rings(bm, rings, mat_idx=mat_idx, cap_start=not closed, cap_end=not closed, uv_z_min=uv_z_min, uv_z_max=uv_z_max, uv_box=uv_box)


def add_headlight(bm, center, housing_mat: int, lens_mat: int, gun_mat: int, size=(0.14, 0.20, 0.14), lens_uv=UV_DET_HEADLIGHT):
    """Armored headlight housing with recessed front lens (avoids bright solid-white cube look!)."""
    cx, cy, cz = center
    sx, sy, sz = size
    add_box(bm, (cx, cy, cz), (sx, sy, sz), bevel=0.010, mat_idx=housing_mat)
    add_box(bm, (cx + sx * 0.48, cy, cz), (0.025, sy * 0.72, sz * 0.64), bevel=0.004, mat_idx=lens_mat, uv_box=lens_uv, local_uv=True)
    # Protective brush bar framing the top/front edge
    add_box(bm, (cx + sx * 0.50, cy, cz + sz * 0.44), (0.04, sy * 1.05, 0.022), bevel=0.003, mat_idx=gun_mat)


def add_decal_quad(bm, center, normal_dir, up_dir, width: float, height: float, mat_idx: int, col: int, row: int, offset: float = 0.008):
    """Place a clean alpha-masked decal quad offset slightly from armor surface (zero z-fighting!)."""
    uv_layer = bm.loops.layers.uv.verify()
    n = Vector(normal_dir).normalized()
    u_vec = Vector(up_dir).cross(n).normalized()
    # Wait: ensure outward normal matches cross(right, up) = normal
    r_vec = Vector(up_dir).cross(n).normalized()
    up_v = n.cross(r_vec).normalized()
    c = Vector(center) + n * offset
    hw, hh = width * 0.5, height * 0.5
    p0 = c - r_vec * hw - up_v * hh
    p1 = c + r_vec * hw - up_v * hh
    p2 = c + r_vec * hw + up_v * hh
    p3 = c - r_vec * hw + up_v * hh
    vs = [bm.verts.new(p) for p in (p0, p1, p2, p3)]
    f = bm.faces.new(vs)
    f.material_index = mat_idx
    u0, v0, u1, v1 = decal_uv(col, row)
    f.loops[0][uv_layer].uv = (u0, v0)
    f.loops[1][uv_layer].uv = (u1, v0)
    f.loops[2][uv_layer].uv = (u1, v1)
    f.loops[3][uv_layer].uv = (u0, v1)
    return f


# ---------------------------------------------------------------------------
# Wheels, sprockets & articulated track loops (huge visual fidelity boost!)
# ---------------------------------------------------------------------------
def build_road_wheel_bm(radius: float, width: float, rubber_mat_idx: int, armor_mat_idx: int, metal_mat_idx: int, side_sign: int = 1, segs: int = 18, spoke_style: str = "dished") -> bmesh.types.BMesh:
    """Build dual tank road wheel centered at (0,0,0), axle along Y. side_sign=+1 left (+Y outward), -1 right (-Y outward)."""
    bm = bmesh.new()
    segs = max(16, min(segs, 20))
    half_w = width * 0.34
    gap = width * 0.14
    for dy in (-gap * 0.5 - half_w * 0.5, gap * 0.5 + half_w * 0.5):
        add_cyl(bm, (0, dy, 0), radius, radius, half_w, segs=segs, rot=(math.pi * 0.5, 0, 0),
                mat_idx=rubber_mat_idx, bevel_caps=0.010, uv_box=UV_TIRE_SIDE, cyl_uv=True)
        add_cyl(bm, (0, dy, 0), radius * 0.80, radius * 0.80, half_w + 0.018, segs=segs, rot=(math.pi * 0.5, 0, 0),
                mat_idx=armor_mat_idx, bevel_caps=0.008, uv_z_min=-radius, uv_z_max=radius)
        add_cyl(bm, (0, dy + side_sign * (half_w * 0.42), 0), radius * 0.78, radius * 0.68, 0.032, segs=segs,
                rot=(math.pi * 0.5, 0, 0), mat_idx=armor_mat_idx, bevel_caps=0.0, uv_z_min=-radius, uv_z_max=radius)
    add_cyl(bm, (0, 0, 0), radius * 0.24, radius * 0.24, width * 0.82, segs=12, rot=(math.pi * 0.5, 0, 0),
            mat_idx=metal_mat_idx, bevel_caps=0.0)
    add_cyl(bm, (0, side_sign * width * 0.46, 0), radius * 0.21, radius * 0.16, 0.09, segs=10, rot=(math.pi * 0.5, 0, 0),
            mat_idx=armor_mat_idx, bevel_caps=0.0)
    n_bolts = 8 if spoke_style == "dished" else 6
    bolt_r = radius * (0.54 if spoke_style == "star" else 0.48)
    for bi in range(n_bolts):
        ang = 2.0 * math.pi * bi / n_bolts
        bx, bz = math.cos(ang) * bolt_r, math.sin(ang) * bolt_r
        add_cyl(bm, (bx, side_sign * width * 0.43, bz), radius * 0.055, radius * 0.055, 0.05, segs=6,
                rot=(math.pi * 0.5, 0, 0), mat_idx=metal_mat_idx, bevel_caps=0.0)
    return bm


def build_offroad_tire_bm(radius: float, width: float, rubber_mat_idx: int, rim_mat_idx: int, metal_mat_idx: int, side_sign: int = 1, segs: int = 24, lugs: int = 18) -> bmesh.types.BMesh:
    """Build crisp black off-road military/pickup tire with deeply recessed metallic wheel dish,
    beadlock flange, dark inner shadow recess, raised center hubcap & bold 8 lug nuts!"""
    bm = bmesh.new()
    segs = max(20, segs)
    # 1. Sculpted annular rubber tire carcass (hollow center so the wheel rim sits in a REAL deep recess!)
    # Cross-section profile (r_frac, y_frac) around the tire tube in (radial, lateral) plane:
    prof = [
        (0.56, -0.34),  # inner bead lip
        (0.76, -0.45),  # inner sidewall shoulder
        (0.92, -0.46),  # inner tread corner
        (0.96, -0.38),  # inner tread crown
        (0.97,  0.00),  # center tread crown
        (0.96,  0.38),  # outer tread crown
        (0.92,  0.46),  # outer tread corner
        (0.76,  0.47),  # outer sidewall bulge (proud!)
        (0.57,  0.37),  # outer bead lip stepping INWARD to create deep rim dish recess!
        (0.54,  0.22),  # inner wall of recessed rim cavity
        (0.54, -0.22),  # back to inner side
    ]
    rings = []
    for k in range(segs):
        a = 2.0 * math.pi * k / segs
        ca, sa = math.cos(a), math.sin(a)
        ring = [(ca * radius * rf, yf * width, sa * radius * rf) for rf, yf in prof]
        rings.append(ring)
    rings.append(rings[0][:])
    add_loft_rings(
        bm, rings, mat_idx=rubber_mat_idx, cap_start=False, cap_end=False, closed_ring=True,
        uv_box=UV_TIRE_TREAD, scroll_u=True,
    )

    # 2. Crisp beveled black knobby outer tread blocks + alternating sidewall shoulder cleats
    lug_w = (2.0 * math.pi * radius / lugs) * 0.48
    for i in range(lugs):
        a = 2.0 * math.pi * i / lugs
        ca, sa = math.cos(a), math.sin(a)
        # Main circumferential knobby tread block
        add_box(bm, (ca * radius * 0.97, 0.0, sa * radius * 0.97), (radius * 0.072, width * 0.84, lug_w),
                rot=(0, -a, 0), bevel=0.007, mat_idx=rubber_mat_idx, uv_box=UV_TIRE_SIDE, local_uv=True)
        # Alternating outer sidewall shoulder lug for unmistakable rugged off-road silhouette
        if i % 2 == 0:
            add_box(bm, (ca * radius * 0.89, side_sign * width * 0.43, sa * radius * 0.89),
                    (radius * 0.10, width * 0.11, lug_w * 0.72), rot=(0, -a, 0),
                    bevel=0.006, mat_idx=rubber_mat_idx, uv_box=UV_TIRE_SIDE, local_uv=True)

    # 3. Deeply recessed metallic wheel dish & dark inner shadow backing!
    # Dark inner drum/shadow backing plate deep inside the tire cavity
    add_cyl(bm, (0, side_sign * width * 0.14, 0), radius * 0.56, radius * 0.56, width * 0.14, segs=20,
            rot=(math.pi * 0.5, 0, 0), mat_idx=metal_mat_idx, bevel_caps=0.006)
    # Stepped metallic outer rim barrel / beadlock ring framing the deep dish (sits at y=0.35*w)
    rim_rings = []
    rim_prof = [
        (0.57, side_sign * 0.38),
        (0.50, side_sign * 0.39),
        (0.46, side_sign * 0.24),
        (0.55, side_sign * 0.22),
    ]
    for k in range(20):
        a = 2.0 * math.pi * k / 20
        ca, sa = math.cos(a), math.sin(a)
        rim_rings.append([(ca * radius * rf, yf * width, sa * radius * rf) for rf, yf in rim_prof])
    rim_rings.append(rim_rings[0][:])
    add_loft_rings(bm, rim_rings, mat_idx=rim_mat_idx, cap_start=False, cap_end=False, closed_ring=True,
                   uv_z_min=-radius, uv_z_max=radius)

    # Recessed metallic wheel face disc (deep inside at y = 0.25 * width)
    add_cyl(bm, (0, side_sign * width * 0.25, 0), radius * 0.47, radius * 0.47, width * 0.08, segs=18,
            rot=(math.pi * 0.5, 0, 0), mat_idx=rim_mat_idx, bevel_caps=0.006, uv_z_min=-radius, uv_z_max=radius)

    # 6 bold radial wheel spokes / stiffening ribs bridging hub to recessed rim lip
    for si in range(6):
        a = 2.0 * math.pi * si / 6.0
        ca, sa = math.cos(a), math.sin(a)
        add_box(bm, (ca * radius * 0.34, side_sign * width * 0.31, sa * radius * 0.34),
                (radius * 0.24, width * 0.06, radius * 0.065), rot=(0, -a, 0),
                bevel=0.005, mat_idx=metal_mat_idx)

    # Raised center metallic axle hubcap protruding cleanly out of the deep dish!
    add_cyl(bm, (0, side_sign * width * 0.37, 0), radius * 0.21, radius * 0.16, width * 0.18, segs=12,
            rot=(math.pi * 0.5, 0, 0), mat_idx=metal_mat_idx, bevel_caps=0.008)
    add_cyl(bm, (0, side_sign * width * 0.45, 0), radius * 0.11, radius * 0.09, 0.045, segs=10,
            rot=(math.pi * 0.5, 0, 0), mat_idx=rim_mat_idx, bevel_caps=0.005)

    # 8 bold metallic lug nuts around bolt circle + 12 perimeter beadlock rivets
    for bi in range(8):
        a = 2.0 * math.pi * bi / 8.0 + (math.pi / 8.0)
        add_cyl(bm, (math.cos(a) * radius * 0.30, side_sign * width * 0.33, math.sin(a) * radius * 0.30),
                radius * 0.048, radius * 0.042, width * 0.13, segs=6, rot=(math.pi * 0.5, 0, 0),
                mat_idx=metal_mat_idx, bevel_caps=0.003)
    for ri in range(12):
        a = 2.0 * math.pi * ri / 12.0
        add_cyl(bm, (math.cos(a) * radius * 0.535, side_sign * width * 0.395, math.sin(a) * radius * 0.535),
                radius * 0.022, radius * 0.022, 0.028, segs=6, rot=(math.pi * 0.5, 0, 0),
                mat_idx=metal_mat_idx, bevel_caps=0.0)

    # Inner brake drum & backing plate on inboard side (-side_sign)
    add_cyl(bm, (0, -side_sign * width * 0.24, 0), radius * 0.46, radius * 0.44, width * 0.18, segs=14,
            rot=(math.pi * 0.5, 0, 0), mat_idx=metal_mat_idx, bevel_caps=0.006)
    return bm


def add_turret_gunner_bm(
    bm: bmesh.types.BMesh,
    hip_pos: tuple[float, float, float],
    grip_l: tuple[float, float, float],
    grip_r: tuple[float, float, float],
    style: str,
    gunner_mat_idx: int,
    gear_mat_idx: int,
    dark_mat_idx: int,
    glass_mat_idx: int,
    standing_z_floor: float | None = None,
    seated_foot_x: float | None = None,
    seated_foot_z: float | None = None,
    lean_fwd_deg: float = 10.0,
) -> None:
    """Build a crisp, combat-ready turret gunner (US ACH helmet + goggles + plate carrier,
    or OPFOR checkered keffiyeh headwrap + draped scarf + rugged vest) gripping weapon controls!
    Coordinates are in vehicle world space before finalize_part_obj shifts to turret_piv."""
    hx, hy, hz = hip_pos
    lean_rad = math.radians(lean_fwd_deg)
    sin_l, cos_l = math.sin(lean_rad), math.cos(lean_rad)

    def _torso_pt(dz: float, dx: float = 0.0, dy: float = 0.0) -> tuple[float, float, float]:
        return (hx + dz * sin_l + dx * cos_l, hy + dy, hz + dz * cos_l - dx * sin_l)

    # --- Optional lower body (standing in Hilux bed OR seated on ZU-23 carriage) ---
    if standing_z_floor is not None:
        pelvis_z = hz
        for s in (-1, 1):
            hip_j = (hx - 0.02, hy + s * 0.12, pelvis_z)
            knee_j = (hx + 0.06, hy + s * 0.15, (pelvis_z + standing_z_floor) * 0.52)
            ankle_j = (hx - 0.02, hy + s * 0.17, standing_z_floor + 0.08)
            add_tube_path(bm, [hip_j, knee_j, ankle_j], 0.082, 8, gunner_mat_idx, uv_box=UV_GUNNER_CLOTH)
            # Combat boot planted on bed floor
            add_box(bm, (ankle_j[0] + 0.05, ankle_j[1], standing_z_floor + 0.055), (0.24, 0.11, 0.11),
                    bevel=0.015, mat_idx=dark_mat_idx)
    elif seated_foot_x is not None and seated_foot_z is not None:
        for s in (-1, 1):
            hip_j = (hx + 0.04, hy + s * 0.13, hz + 0.02)
            knee_j = (hx + 0.34, hy + s * 0.18, hz - 0.02)
            ankle_j = (seated_foot_x, hy + s * 0.17, seated_foot_z + 0.07)
            add_tube_path(bm, [hip_j, knee_j, ankle_j], 0.078, 8, gunner_mat_idx, uv_box=UV_GUNNER_CLOTH)
            add_box(bm, (ankle_j[0] + 0.05, ankle_j[1], seated_foot_z + 0.05), (0.24, 0.11, 0.10),
                    bevel=0.014, mat_idx=dark_mat_idx)

    # --- Pelvis / belt ---
    add_box(bm, (hx, hy, hz + 0.04), (0.22, 0.34, 0.14), rot=(0, lean_rad, 0),
            bevel=0.025, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_CLOTH, local_uv=True)

    # --- Torso + tactical plate carrier / chest rig ---
    t_mid = _torso_pt(0.28)
    add_box(bm, t_mid, (0.25, 0.40, 0.42), rot=(0, lean_rad, 0),
            bevel=0.036, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_TORSO, local_uv=True)
    # Broad shoulders / collar yoke
    sh_c = _torso_pt(0.45)
    add_box(bm, sh_c, (0.22, 0.48, 0.13), rot=(0, lean_rad, 0),
            bevel=0.032, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_CLOTH, local_uv=True)

    if style == "us":
        # US Plate Carrier front & rear SAPI armor panels + 3 front magazine pouches + shoulder straps
        add_box(bm, _torso_pt(0.30, dx=0.12), (0.06, 0.31, 0.34), rot=(0, lean_rad, 0),
                bevel=0.012, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_TORSO, local_uv=True)
        add_box(bm, _torso_pt(0.30, dx=-0.12), (0.07, 0.32, 0.35), rot=(0, lean_rad, 0),
                bevel=0.012, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_TORSO, local_uv=True)
        for py in (-0.10, 0.0, 0.10):
            add_box(bm, _torso_pt(0.22, dx=0.16, dy=py), (0.055, 0.075, 0.13), rot=(0, lean_rad, 0),
                    bevel=0.008, mat_idx=gear_mat_idx)
        # Neck + head + ACH desert combat helmet + dark ballistic ESS goggles!
        head_c = _torso_pt(0.61, dx=0.02)
        add_cyl(bm, _torso_pt(0.51), 0.065, 0.060, 0.10, segs=10, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_CLOTH, cyl_uv=True)
        # Face / jaw core
        add_cyl(bm, head_c, 0.095, 0.092, 0.17, segs=12, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_CLOTH, cyl_uv=True)
        # Iconic domed ACH / MICH tactical helmet + flared ear guards + NVG shroud
        add_cast_dome(bm, (head_c[0] - 0.01, head_c[1], head_c[2] + 0.01), 0.132, 0.126, 0.145,
                      segs=16, stacks=5, rear_stretch=1.08, mat_idx=gunner_mat_idx, uv_z_min=head_c[2] - 0.2, uv_z_max=head_c[2] + 0.2)
        add_box(bm, (head_c[0] - 0.015, head_c[1], head_c[2] + 0.015), (0.24, 0.25, 0.07),
                bevel=0.022, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_HEAD, local_uv=True)
        add_box(bm, (head_c[0] + 0.125, head_c[1], head_c[2] + 0.065), (0.032, 0.055, 0.055),
                bevel=0.005, mat_idx=dark_mat_idx)  # NVG mount
        # Dark ballistic goggles across eyes/helmet brow
        add_box(bm, (head_c[0] + 0.095, head_c[1], head_c[2] + 0.012), (0.045, 0.165, 0.062),
                bevel=0.010, mat_idx=glass_mat_idx, local_uv=True)
        add_box(bm, (head_c[0] + 0.00, head_c[1], head_c[2] + 0.015), (0.23, 0.255, 0.034),
                bevel=0.006, mat_idx=dark_mat_idx)  # goggle retention strap
    else:
        # OPFOR Tactical Chest Rig / AK ammo pouches + Keffiyeh Headwrap & Draped Scarf!
        add_box(bm, _torso_pt(0.24, dx=0.13), (0.06, 0.34, 0.20), rot=(0, lean_rad, 0),
                bevel=0.010, mat_idx=gear_mat_idx)
        for py in (-0.11, -0.035, 0.035, 0.11):
            add_box(bm, _torso_pt(0.22, dx=0.16, dy=py), (0.05, 0.062, 0.14), rot=(0, lean_rad, 0),
                    bevel=0.006, mat_idx=gear_mat_idx)
        # Draped checkered keffiyeh neck scarf wrapping shoulders/collar
        add_cyl(bm, _torso_pt(0.50, dx=0.01), 0.145, 0.125, 0.11, segs=14, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_HEAD, cyl_uv=True, bevel_caps=0.018)
        # Draped trailing keffiyeh tail over back shoulder
        add_box(bm, _torso_pt(0.38, dx=-0.12, dy=0.08), (0.07, 0.15, 0.24), rot=(0.1, lean_rad + 0.15, 0.0),
                bevel=0.025, mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_HEAD, local_uv=True)
        # Smooth rounded wrapped checkered keffiyeh head + turban dome + black agal headband cord!
        head_c = _torso_pt(0.61, dx=0.02)
        # Lower rounded cheek/face wrap
        add_cyl(bm, (head_c[0], head_c[1], head_c[2] - 0.02), 0.112, 0.118, 0.14, segs=14,
                mat_idx=gunner_mat_idx, uv_box=UV_GUNNER_HEAD, cyl_uv=True, bevel_caps=0.022)
        # Rounded wrapped keffiyeh crown dome (organic draped turban, NOT a blocky cube!)
        add_cast_dome(bm, (head_c[0] - 0.008, head_c[1], head_c[2] + 0.02), 0.132, 0.126, 0.140,
                      segs=16, stacks=5, rear_stretch=1.10, mat_idx=gunner_mat_idx,
                      uv_z_min=head_c[2] - 0.20, uv_z_max=head_c[2] + 0.20)
        # Subtle recessed eye opening + dark agal headband ring
        add_box(bm, (head_c[0] + 0.098, head_c[1], head_c[2] + 0.006), (0.032, 0.125, 0.034),
                bevel=0.008, mat_idx=dark_mat_idx)
        add_cyl(bm, (head_c[0] - 0.005, head_c[1], head_c[2] + 0.068), 0.130, 0.128, 0.022, segs=16,
                mat_idx=dark_mat_idx, bevel_caps=0.006)

    # --- Bent upper arms & forearms reaching cleanly to grip_l & grip_r ---
    for s, grip in ((1, grip_l), (-1, grip_r)):
        sh_p = Vector(_torso_pt(0.43, dx=0.0, dy=s * 0.23))
        gr_p = Vector(grip)
        mid = (sh_p + gr_p) * 0.5
        # Natural elbow drop & slight outward flare
        elbow_p = Vector((mid.x - 0.04, mid.y + s * 0.09, min(sh_p.z, gr_p.z) - 0.14))
        add_tube_path(bm, [tuple(sh_p), tuple(elbow_p)], 0.060, 8, gunner_mat_idx, uv_box=UV_GUNNER_CLOTH)
        add_tube_path(bm, [tuple(elbow_p), tuple(gr_p)], 0.048, 8, gunner_mat_idx, uv_box=UV_GUNNER_CLOTH)
        # Gloved hand gripping spade grip / handwheel
        add_box(bm, tuple(gr_p), (0.085, 0.075, 0.075), bevel=0.018, mat_idx=dark_mat_idx)


def build_track_loop_bm(
    wheel_xz_r: list[tuple[float, float, float]], y_center: float, width: float, thickness: float,
    track_mat_idx: int, metal_mat_idx: int, pad_step: float = 0.17, add_guide_horns: bool = True,
    add_sprocket_idler_pts: list[tuple[float, float, float]] | None = None,
) -> bmesh.types.BMesh:
    """Build a closed continuous track belt + raised 3D grouser shoes wrapping smoothly around
    the wheel/sprocket/idler envelope [(x, z, r), ...] ordered clockwise around the side profile!
    Continuous perimeter UVs go in U=[0..4] (tiles T_Veh_TrackRubber bottom band cleanly for scrolling!).
    """
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.verify()

    # Sample smooth closed perimeter points along convex wrap of wheel circles
    pts_outer: list[tuple[float, float, float, float]] = []  # (x, z, nx, nz)
    n_w = len(wheel_xz_r)
    for i in range(n_w):
        x0, z0, r0 = wheel_xz_r[i]
        x1, z1, r1 = wheel_xz_r[(i + 1) % n_w]
        dx, dz = x1 - x0, z1 - z0
        dist = max(1e-4, math.hypot(dx, dz))
        # Outward normal for clockwise loop in (X right, Z up)
        nx, nz = -dz / dist, dx / dist
        # Angle of outward normal for circle i end and start
        a_out = math.atan2(nz, nx)
        xp, zp, rp = wheel_xz_r[(i - 1) % n_w]
        dxp, dzp = x0 - xp, z0 - zp
        dp = max(1e-4, math.hypot(dxp, dzp))
        nxp, nzp = -dzp / dp, dxp / dp
        a_in = math.atan2(nzp, nxp)
        # Sweep clockwise from a_in to a_out
        da = a_out - a_in
        while da > 0:
            da -= 2.0 * math.pi
        while da < -2.0 * math.pi:
            da += 2.0 * math.pi
        arc_steps = max(2, int(abs(da) * r0 / 0.14))
        for s in range(arc_steps):
            a = a_in + da * (s / arc_steps)
            cn, sn = math.cos(a), math.sin(a)
            pts_outer.append((x0 + cn * r0, z0 + sn * r0, cn, sn))
        # Straight span samples
        span_steps = max(1, int(dist / 0.45))
        for s in range(1, span_steps):
            t = s / span_steps
            pts_outer.append((x0 + dx * t + nx * (r0 * (1 - t) + r1 * t), z0 + dz * t + nz * (r0 * (1 - t) + r1 * t), nx, nz))

    m = len(pts_outer)
    # Build inner/outer cross-section loop with perimeter arc-length U
    cum_len = [0.0]
    for i in range(1, m + 1):
        p0, p1 = pts_outer[i - 1], pts_outer[i % m]
        cum_len.append(cum_len[-1] + math.hypot(p1[0] - p0[0], p1[1] - p0[1]))
    perim = max(1.0, cum_len[-1])
    u_repeats = max(2.0, round(perim / 1.4))

    hw = width * 0.5
    rings_bm = []
    for i in range(m):
        x, z, nx, nz = pts_outer[i]
        xi, zi = x - nx * thickness, z - nz * thickness
        xo, zo = x, z
        # 4-corner section (counter-clockwise around tube)
        v0 = bm.verts.new((xo, y_center - hw, zo))
        v1 = bm.verts.new((xo, y_center + hw, zo))
        v2 = bm.verts.new((xi, y_center + hw, zi))
        v3 = bm.verts.new((xi, y_center - hw, zi))
        rings_bm.append((v0, v1, v2, v3))

    for i in range(m):
        inext = (i + 1) % m
        r0, r1 = rings_bm[i], rings_bm[inext]
        ua = (cum_len[i] / perim) * u_repeats
        ub = (cum_len[i + 1] / perim) * u_repeats
        # Map into bottom half of T_Veh_TrackRubber (v=0.02..0.48)
        for k in range(4):
            kn = (k + 1) % 4
            f = bm.faces.new((r0[k], r1[k], r1[kn], r0[kn]))
            f.material_index = track_mat_idx
            va = 0.04 if k in (0, 3) else 0.46
            vb = 0.46 if k in (0, 1) else 0.04
            if k == 0:   # outer face
                va, vb = 0.03, 0.47
            elif k == 2: # inner face
                va, vb = 0.47, 0.03
            else:        # edge walls
                va, vb = 0.08, 0.16
            f.loops[0][uv_layer].uv = (ua, va)
            f.loops[1][uv_layer].uv = (ub, va)
            f.loops[2][uv_layer].uv = (ub, vb)
            f.loops[3][uv_layer].uv = (ua, vb)

    # Raised 3D grouser track pads + end connectors evenly along perimeter (silhouette crispness!)
    pad_step = max(pad_step, 0.21)
    n_pads = int(perim / pad_step)
    for pi in range(n_pads):
        target_s = (pi / n_pads) * perim
        # Find segment
        seg_i = 0
        for j in range(m):
            if cum_len[j] <= target_s <= cum_len[j + 1]:
                seg_i = j
                break
        seg_len = max(1e-5, cum_len[seg_i + 1] - cum_len[seg_i])
        t = (target_s - cum_len[seg_i]) / seg_len
        p0, p1 = pts_outer[seg_i], pts_outer[(seg_i + 1) % m]
        px = p0[0] + (p1[0] - p0[0]) * t
        pz = p0[1] + (p1[1] - p0[1]) * t
        nx = p0[2] + (p1[2] - p0[2]) * t
        nz = p0[3] + (p1[3] - p0[3]) * t
        nl = max(1e-5, math.hypot(nx, nz))
        nx, nz = nx / nl, nz / nl
        pitch = math.atan2(nx, nz)
        # Dual grouser pads (unbeveled clean 12-tri blocks keep 6-tank budget right inside 12-25k!)
        add_box(bm, (px + nx * 0.015, y_center, pz + nz * 0.015), (pad_step * 0.62, width * 0.96, 0.028),
                rot=(0, pitch, 0), bevel=0.0, mat_idx=track_mat_idx, uv_box=(0.05, 0.05, 0.45, 0.45), local_uv=True)
        # Center steel guide horn pointing inward (every second link keeps tris smart)
        if add_guide_horns and (pi % 3 == 0):
            add_box(bm, (px - nx * (thickness + 0.032), y_center, pz - nz * (thickness + 0.032)),
                    (0.055, 0.038, 0.065), rot=(0, pitch, 0), bevel=0.0, mat_idx=metal_mat_idx, uv_z_min=0, uv_z_max=2)

    # Also build toothed sprocket / idler wheels directly in place if caller passes them?
    # Note: keeping sprockets/idlers separate in Hull or Track gives clean spinning or solid view.
    return bm


def add_sprocket(bm, center, radius: float, width: float, metal_mat_idx: int, armor_mat_idx: int, teeth: int = 12, side_sign: int = 1):
    cx, cy, cz = center
    add_cyl(bm, (cx, cy, cz), radius * 0.84, radius * 0.84, width * 0.72, segs=14,
            rot=(math.pi * 0.5, 0, 0), mat_idx=armor_mat_idx, bevel_caps=0.0)
    add_cyl(bm, (cx, cy + side_sign * width * 0.36, cz), radius * 0.36, radius * 0.30, 0.10, segs=10,
            rot=(math.pi * 0.5, 0, 0), mat_idx=metal_mat_idx, bevel_caps=0.0)
    for ti in range(teeth):
        a = 2.0 * math.pi * ti / teeth
        tx = cx + math.cos(a) * radius * 0.96
        tz = cz + math.sin(a) * radius * 0.96
        for dy in (-width * 0.36, width * 0.36):
            add_box(bm, (tx, cy + dy, tz), (0.075, 0.055, 0.052), rot=(0, -a, 0), bevel=0.0, mat_idx=metal_mat_idx)


def add_sandbag_pillow(bm, center, size=(0.56, 0.28, 0.14), rot=(0.0, 0.0, 0.0), mat_idx: int = 0, uv_box=None):
    """Compact plump beveled sandbag pillow for pickup beds / turret armor."""
    add_box(bm, center, size, rot=rot, bevel=min(size) * 0.36, bevel_segs=2, mat_idx=mat_idx, uv_box=uv_box, local_uv=True)


def add_pioneer_tool_rack(bm, x: float, y: float, z: float, yaw: float, metal_mat: int, wood_mat: int, wood_uv):
    """Compact pioneer kit: shovel/pickaxe wood handle + steel blade bracket."""
    cy, sy = math.cos(yaw), math.sin(yaw)
    add_cyl(bm, (x, y, z), 0.018, 0.018, 0.88, segs=6, rot=(0, math.pi * 0.5, yaw), mat_idx=wood_mat, uv_box=wood_uv, cyl_uv=True)
    add_box(bm, (x + cy * 0.44, y + sy * 0.44, z), (0.20, 0.16, 0.024), rot=(0, 0, yaw), bevel=0.004, mat_idx=metal_mat)
    add_box(bm, (x - cy * 0.24, y - sy * 0.24, z), (0.04, 0.06, 0.05), rot=(0, 0, yaw), bevel=0.003, mat_idx=metal_mat)


# ---------------------------------------------------------------------------
# Finalization & FBX export
# ---------------------------------------------------------------------------
def count_tris(obj: bpy.types.Object) -> int:
    return sum(max(1, len(p.vertices) - 2) for p in obj.data.polygons)


def finalize_part_obj(
    name: str,
    bm: bmesh.types.BMesh,
    mat_names: list[str],
    pivot_world: tuple[float, float, float] = (0.0, 0.0, 0.0),
    smooth_deg: float = 38.0,
) -> bpy.types.Object:
    """Triangulate any n-gons, recalculate normals, shift mesh vertices so pivot_world becomes (0,0,0) local origin,
    set object.location = pivot_world, and apply Blender 5.3 edge-angle smooth shading."""
    ngons = [f for f in bm.faces if len(f.verts) > 4]
    if ngons:
        bmesh.ops.triangulate(bm, faces=ngons)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)

    px, py, pz = pivot_world
    if abs(px) > 1e-6 or abs(py) > 1e-6 or abs(pz) > 1e-6:
        bmesh.ops.translate(bm, vec=(-px, -py, -pz), verts=bm.verts)

    mesh = bpy.data.meshes.new(name)
    # CRITICAL: append materials BEFORE bm.to_mesh(mesh) so material indices aren't clamped to 0!
    for mn in mat_names:
        mesh.materials.append(get_material(mn))
    bm.to_mesh(mesh)
    bm.free()

    obj = bpy.data.objects.new(name, mesh)
    obj.location = (px, py, pz)
    bpy.context.scene.collection.objects.link(obj)

    # Smart angle-based smooth shading (no deprecated use_auto_smooth)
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


def export_part_fbx(obj: bpy.types.Object, out_path: str) -> dict:
    """Export single part centered at ITS own pivot (temporarily zeroing object.location so FBX origin = pivot!)."""
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    orig_loc = obj.location.copy()
    orig_rot = obj.rotation_euler.copy()
    obj.location = (0.0, 0.0, 0.0)
    obj.rotation_euler = (0.0, 0.0, 0.0)
    bpy.context.view_layer.update()

    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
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

    obj.location = orig_loc
    obj.rotation_euler = orig_rot
    bpy.context.view_layer.update()

    mn = [round(min(c[i] for c in obj.bound_box), 3) for i in range(3)]
    mx = [round(max(c[i] for c in obj.bound_box), 3) for i in range(3)]
    return {
        "name": obj.name,
        "fbx": os.path.basename(out_path),
        "tris": count_tris(obj),
        "materials": [m.name for m in obj.data.materials if m],
        "local_bounds_min_m": mn,
        "local_bounds_max_m": mx,
    }
