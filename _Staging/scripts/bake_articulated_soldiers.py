r"""
WW3 UE 5.8 Articulated Multi-Pose Rifle-Carrying Soldier Baker
Bakes 24 crisp, twist-free, rifle-carrying StaticMesh GLBs (sol_m, sol_w, sol_e x 8 poses):
  - {name}_idle.glb       : Natural grounded combat-ready stance holding rifle across chest / alert aim
  - {name}_run0..run5.glb : 6-frame biomechanically accurate cyclic combat sprint stride
  - {name}_crouch.glb     : True one-knee combat kneeling crouch aiming rifle at eye level

Uses pure world-space pivot deformations cascading top-down + exact 2-bone analytic arm IK
(eliminating FBX local-axis/T-pose-vs-A-pose discrepancies across sol_m, sol_w, sol_e) and
attaches a detailed procedural ~220-tri modern assault rifle in dark matte gunmetal PBR.
"""
import json
import math
import struct
from pathlib import Path

SRC_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_UE58")
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\ArticulatedSoldiers")
OUT_DIR.mkdir(parents=True, exist_ok=True)

SOLDIERS = ["sol_m", "sol_w", "sol_e"]
TARGET_STANDING_HEIGHT = 1.82  # meters (real human soldier height in glTF meters)

COMP_INFO = {
    5120: ("b", 1, True),
    5121: ("B", 1, False),
    5122: ("h", 2, True),
    5123: ("H", 2, False),
    5125: ("I", 4, False),
    5126: ("f", 4, False),
}
TYPE_NUM = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}


# ------------------------------------------------------------------------------
# Vector & Column-Major 4x4 Matrix Math (glTF convention)
# ------------------------------------------------------------------------------
def v_add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def v_sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def v_scale(a, s): return (a[0] * s, a[1] * s, a[2] * s)
def v_dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def v_cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def v_len(a): return math.sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2])


def v_norm(a, fallback=(0.0, 1.0, 0.0)):
    l = v_len(a)
    return (a[0] / l, a[1] / l, a[2] / l) if l > 1e-9 else fallback


def pad4(b: bytearray, fill=b"\x00"):
    rem = len(b) % 4
    if rem:
        b.extend(fill * (4 - rem))


def mat4_ident():
    return [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def mat4_mul(a, b):
    c = [0.0] * 16
    for col in range(4):
        b0, b1, b2, b3 = b[col * 4], b[col * 4 + 1], b[col * 4 + 2], b[col * 4 + 3]
        for row in range(4):
            c[col * 4 + row] = a[row] * b0 + a[4 + row] * b1 + a[8 + row] * b2 + a[12 + row] * b3
    return c


def mat4_translate(tx, ty, tz):
    return [
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        tx,  ty,  tz,  1.0,
    ]


def mat4_scale(sx, sy, sz):
    return [
        sx,  0.0, 0.0, 0.0,
        0.0, sy,  0.0, 0.0,
        0.0, 0.0, sz,  0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def mat4_rot_x(deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return [
        1.0, 0.0, 0.0, 0.0,
        0.0, c,   s,   0.0,
        0.0, -s,  c,   0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def mat4_rot_y(deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return [
        c,   0.0, -s,  0.0,
        0.0, 1.0, 0.0, 0.0,
        s,   0.0, c,   0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def mat4_rot_z(deg):
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    return [
        c,   s,   0.0, 0.0,
        -s,  c,   0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0,
    ]


def mat4_rot_axis(axis, deg):
    ax = v_norm(axis, (1.0, 0.0, 0.0))
    a = math.radians(deg)
    c, s = math.cos(a), math.sin(a)
    t = 1.0 - c
    x, y, z = ax
    # Column-major Rodrigues matrix
    return [
        t*x*x + c,     t*x*y + s*z, t*x*z - s*y, 0.0,
        t*x*y - s*z,   t*y*y + c,   t*y*z + s*x, 0.0,
        t*x*z + s*y,   t*y*z - s*x, t*z*z + c,   0.0,
        0.0,           0.0,         0.0,         1.0,
    ]


def mat4_from_basis(bx, by, bz):
    """Column-major 4x4 rotation whose columns are orthonormal basis vectors bx, by, bz."""
    return [
        bx[0], bx[1], bx[2], 0.0,
        by[0], by[1], by[2], 0.0,
        bz[0], bz[1], bz[2], 0.0,
        0.0,   0.0,   0.0,   1.0,
    ]


def mat4_transpose3(m):
    return [
        m[0], m[4], m[8],  0.0,
        m[1], m[5], m[9],  0.0,
        m[2], m[6], m[10], 0.0,
        0.0,  0.0,  0.0,   1.0,
    ]


def mat4_transform_pt(m, p):
    x, y, z = p
    return (
        m[0] * x + m[4] * y + m[8] * z + m[12],
        m[1] * x + m[5] * y + m[9] * z + m[13],
        m[2] * x + m[6] * y + m[10] * z + m[14],
    )


def mat4_transform_dir(m, d):
    x, y, z = d
    return (
        m[0] * x + m[4] * y + m[8] * z,
        m[1] * x + m[5] * y + m[9] * z,
        m[2] * x + m[6] * y + m[10] * z,
    )


def mat3_inv_transpose(m):
    a00, a10, a20 = m[0], m[1], m[2]
    a01, a11, a21 = m[4], m[5], m[6]
    a02, a12, a22 = m[8], m[9], m[10]
    c00 = a11 * a22 - a12 * a21
    c01 = -(a10 * a22 - a12 * a20)
    c02 = a10 * a21 - a11 * a20
    c10 = -(a01 * a22 - a02 * a21)
    c11 = a00 * a22 - a02 * a20
    c12 = -(a00 * a21 - a01 * a20)
    c20 = a01 * a12 - a02 * a11
    c21 = -(a00 * a12 - a02 * a10)
    c22 = a00 * a11 - a01 * a10
    det = a00 * c00 + a01 * c01 + a02 * c02
    if abs(det) < 1e-12:
        return (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    inv_d = 1.0 / det
    # Row-major 3x3 inverse-transpose
    return (
        c00 * inv_d, c01 * inv_d, c02 * inv_d,
        c10 * inv_d, c11 * inv_d, c12 * inv_d,
        c20 * inv_d, c21 * inv_d, c22 * inv_d,
    )


def trs_to_mat4(t, q, s):
    tx, ty, tz = t
    qx, qy, qz, qw = q
    sx, sy, sz = s
    x2, y2, z2 = qx + qx, qy + qy, qz + qz
    xx, xy, xz = qx * x2, qx * y2, qx * z2
    yy, yz, zz = qy * y2, qy * z2, qz * z2
    wx, wy, wz = qw * x2, qw * y2, qw * z2
    return [
        (1.0 - (yy + zz)) * sx, (xy + wz) * sx,         (xz - wy) * sx,         0.0,
        (xy - wz) * sy,         (1.0 - (xx + zz)) * sy, (yz + wx) * sy,         0.0,
        (xz + wy) * sz,         (yz - wx) * sz,         (1.0 - (xx + yy)) * sz, 0.0,
        tx,                     ty,                     tz,                     1.0,
    ]


def node_local_mat4(node):
    if "matrix" in node:
        return [float(x) for x in node["matrix"]]
    return trs_to_mat4(
        node.get("translation", [0.0, 0.0, 0.0]),
        node.get("rotation", [0.0, 0.0, 0.0, 1.0]),
        node.get("scale", [1.0, 1.0, 1.0]),
    )


# ------------------------------------------------------------------------------
# GLB Reader & Accessor Unpacker
# ------------------------------------------------------------------------------
def read_glb(path: Path):
    data = path.read_bytes()
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF", f"Bad glTF magic in {path}"
    jlen, jtype = struct.unpack_from("<II", data, 12)
    j = json.loads(data[20:20 + jlen].decode("utf-8"))
    off = 20 + jlen
    bin_data = b""
    if off < len(data):
        blen, btype = struct.unpack_from("<II", data, off)
        bin_data = data[off + 8:off + 8 + blen]
    return j, bin_data


def read_accessor(j, bin_data, acc_idx):
    acc = j["accessors"][acc_idx]
    comp_type = acc["componentType"]
    fmt_char, comp_sz, is_signed = COMP_INFO[comp_type]
    ncomp = TYPE_NUM[acc["type"]]
    count = acc["count"]
    normalized = acc.get("normalized", False)
    denom = {5120: 127.0, 5121: 255.0, 5122: 32767.0, 5123: 65535.0}.get(comp_type, 1.0)
    bv = j["bufferViews"][acc["bufferView"]]
    base_off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride", ncomp * comp_sz)
    unpack = struct.Struct("<" + fmt_char * ncomp).unpack_from
    vals = []
    if normalized:
        for i in range(count):
            tup = unpack(bin_data, base_off + i * stride)
            if is_signed:
                vals.append(tuple(max(-1.0, v / denom) for v in tup))
            else:
                vals.append(tuple(v / denom for v in tup))
    else:
        for i in range(count):
            vals.append(unpack(bin_data, base_off + i * stride))
    return vals


# ------------------------------------------------------------------------------
# Procedural Detailed Modern Assault Rifle Geometry (~220 tris, M4A1/AK Carbine)
# Local space: (0,0,0) = pistol grip center, +Z = barrel forward, +Y = up, +X = left
# ------------------------------------------------------------------------------
def _append_box_local(pos, nrm, uv, idx, cx, cy, cz, sx, sy, sz, pitch_x_deg=0.0):
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    rx_m = mat4_rot_x(pitch_x_deg) if abs(pitch_x_deg) > 1e-5 else None

    def xform(x, y, z):
        if rx_m:
            x, y, z = mat4_transform_dir(rx_m, (x, y, z))
        return (cx + x, cy + y, cz + z)

    def nform(x, y, z):
        if rx_m:
            return mat4_transform_dir(rx_m, (x, y, z))
        return (x, y, z)

    faces = [
        ((0, 1, 0),  [(-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz)]),
        ((0, -1, 0), [(-hx, -hy, hz), (-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz)]),
        ((1, 0, 0),  [(hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)]),
        ((-1, 0, 0), [(-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz), (-hx, -hy, -hz)]),
        ((0, 0, 1),  [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
        ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)]),
    ]
    for fn, verts in faces:
        base = len(pos)
        tn = nform(*fn)
        for vi, v in enumerate(verts):
            pos.append(xform(*v))
            nrm.append(tn)
            uv.append((0.0 if vi in (0, 3) else 1.0, 0.0 if vi in (0, 1) else 1.0))
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])


def _append_cyl_z(pos, nrm, uv, idx, cx, cy, z0, z1, radius, segs=8):
    """Cylinder aligned along +Z from z0 to z1 with end caps."""
    ring0 = []
    ring1 = []
    for k in range(segs):
        a = (2.0 * math.pi * k) / segs
        ca, sa = math.cos(a), math.sin(a)
        ring0.append((cx + ca * radius, cy + sa * radius, z0, ca, sa))
        ring1.append((cx + ca * radius, cy + sa * radius, z1, ca, sa))

    # Side quads
    for k in range(segs):
        kn = (k + 1) % segs
        a0, b0 = ring0[k], ring0[kn]
        a1, b1 = ring1[k], ring1[kn]
        base = len(pos)
        pos.extend([(a0[0], a0[1], a0[2]), (b0[0], b0[1], b0[2]), (b1[0], b1[1], b1[2]), (a1[0], a1[1], a1[2])])
        nrm.extend([(a0[3], a0[4], 0.0), (b0[3], b0[4], 0.0), (b1[3], b1[4], 0.0), (a1[3], a1[4], 0.0)])
        uv.extend([(k / segs, 0.0), ((k + 1) / segs, 0.0), ((k + 1) / segs, 1.0), (k / segs, 1.0)])
        # Outward normal for (a0 -> b0 -> b1) where k increases counter-clockwise in XY:
        # (b0 - a0) is tangent (-sin, cos, 0); (a1 - a0) is (0, 0, +1).
        # tangent x (+Z) = (+cos, +sin, 0) = OUTWARD! So winding is (a0, b0, b1), (a0, b1, a1) -> wait:
        # (b0-a0) x (b1-a0) = (-s, c, 0) x (-s, c, 1) = (+c, +s, 0) = OUTWARD!
        idx.extend([base, base + 1, base + 2, base, base + 2, base + 3])

    # Front cap (+Z)
    c_idx = len(pos)
    pos.append((cx, cy, z1)); nrm.append((0.0, 0.0, 1.0)); uv.append((0.5, 0.5))
    for k in range(segs):
        pos.append((ring1[k][0], ring1[k][1], z1)); nrm.append((0.0, 0.0, 1.0)); uv.append((0.5, 0.5))
    for k in range(segs):
        kn = (k + 1) % segs
        idx.extend([c_idx, c_idx + 1 + k, c_idx + 1 + kn])

    # Rear cap (-Z)
    c_idx = len(pos)
    pos.append((cx, cy, z0)); nrm.append((0.0, 0.0, -1.0)); uv.append((0.5, 0.5))
    for k in range(segs):
        pos.append((ring0[k][0], ring0[k][1], z0)); nrm.append((0.0, 0.0, -1.0)); uv.append((0.5, 0.5))
    for k in range(segs):
        kn = (k + 1) % segs
        idx.extend([c_idx, c_idx + 1 + kn, c_idx + 1 + k])


def build_assault_rifle_local():
    """Builds a crisp ~280-tri modern tactical assault rifle in local space (length ~0.94m)."""
    pos, nrm, uv, idx = [], [], [], []

    # 1. Lower + Upper Receiver (main central body)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.042, 0.115, 0.044, 0.056, 0.250)
    # Beveled upper receiver spine / Picatinny rail
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.074, 0.115, 0.030, 0.014, 0.255)
    # Ejection port / charging handle detail on right (-X)
    _append_box_local(pos, nrm, uv, idx, -0.028, 0.052, 0.130, 0.014, 0.012, 0.036)

    # 2. Tactical Red-Dot / Holographic Sight on top rail
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.095, 0.095, 0.034, 0.032, 0.088)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.112, 0.095, 0.038, 0.010, 0.064)

    # 3. Pistol Grip (centered at origin (0,0,0) where handR wraps!)
    _append_box_local(pos, nrm, uv, idx, 0.0, -0.022, -0.005, 0.032, 0.105, 0.042, pitch_x_deg=20.0)
    # Trigger guard loop
    _append_box_local(pos, nrm, uv, idx, 0.0, -0.005, 0.055, 0.018, 0.010, 0.068)

    # 4. Curved 30-Round Magazine (iconic two-segment assault rifle silhouette!)
    _append_box_local(pos, nrm, uv, idx, 0.0, -0.030, 0.145, 0.030, 0.100, 0.056, pitch_x_deg=-8.0)
    _append_box_local(pos, nrm, uv, idx, 0.0, -0.115, 0.165, 0.029, 0.095, 0.054, pitch_x_deg=-22.0)

    # 5. Buffer Tube & Tactical Collapsible Buttstock (tucks cleanly into right shoulder!)
    _append_cyl_z(pos, nrm, uv, idx, 0.0, 0.048, -0.220, -0.010, 0.016, segs=6)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.020, -0.215, 0.036, 0.112, 0.095)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.032, -0.150, 0.032, 0.062, 0.068, pitch_x_deg=-18.0)

    # 6. Ribbed Tactical Handguard / Quad Rail (where handL grips around z=+0.30..+0.36!)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.046, 0.345, 0.046, 0.050, 0.215)
    # Vertical foregrip / rail ridges
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.072, 0.345, 0.028, 0.010, 0.210)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.018, 0.345, 0.028, 0.010, 0.200)

    # 7. Barrel + Front Sight Post + Gas Block + Flared Muzzle Brake (extends crisply to +0.66m!)
    _append_cyl_z(pos, nrm, uv, idx, 0.0, 0.050, 0.450, 0.635, 0.0115, segs=8)
    _append_box_local(pos, nrm, uv, idx, 0.0, 0.078, 0.495, 0.014, 0.048, 0.022)  # front sight triangle post
    _append_cyl_z(pos, nrm, uv, idx, 0.0, 0.050, 0.625, 0.675, 0.0155, segs=8)   # tactical muzzle brake / flash hider

    return pos, nrm, uv, idx


RIFLE_LOCAL = build_assault_rifle_local()


def transform_rifle_to_hands(p_hand_r, p_hand_l, roll_deg=0.0):
    """Places the rifle cleanly along the handR -> handL aim axis with zero twist."""
    fwd = v_norm(v_sub(p_hand_l, p_hand_r), (0.0, 0.0, 1.0))
    world_up = (0.0, 1.0, 0.0)
    # Project world_up perpendicular to fwd
    up = v_norm(v_sub(world_up, v_scale(fwd, v_dot(world_up, fwd))), (0.0, 1.0, 0.0))
    left = v_norm(v_cross(up, fwd), (1.0, 0.0, 0.0))
    if abs(roll_deg) > 1e-4:
        r = math.radians(roll_deg)
        c, s = math.cos(r), math.sin(r)
        left_r = v_add(v_scale(left, c), v_scale(up, s))
        up_r = v_add(v_scale(left, -s), v_scale(up, c))
        left, up = left_r, up_r

    # Offset slightly so pistol grip sits inside palm of handR and handguard rests on palm of handL
    origin = v_add(p_hand_r, v_scale(up, 0.015))

    lpos, lnrm, luv, lidx = RIFLE_LOCAL
    wpos = []
    wnrm = []
    for p in lpos:
        wx = origin[0] + left[0] * p[0] + up[0] * p[1] + fwd[0] * p[2]
        wy = origin[1] + left[1] * p[0] + up[1] * p[1] + fwd[1] * p[2]
        wz = origin[2] + left[2] * p[0] + up[2] * p[1] + fwd[2] * p[2]
        wpos.append((wx, wy, wz))
    for n in lnrm:
        nx = left[0] * n[0] + up[0] * n[1] + fwd[0] * n[2]
        ny = left[1] * n[0] + up[1] * n[1] + fwd[1] * n[2]
        nz = left[2] * n[0] + up[2] * n[1] + fwd[2] * n[2]
        wnrm.append(v_norm((nx, ny, nz)))
    return wpos, wnrm, list(luv), list(lidx)


# ------------------------------------------------------------------------------
# Rig Loader & Exact World-Space Pivot / 2-Bone Arm IK Poser
# ------------------------------------------------------------------------------
class SoldierRig:
    def __init__(self, name: str, glb_path: Path):
        self.name = name
        j, b = read_glb(glb_path)
        self.j = j
        self.nodes = j["nodes"]

        # Parent/child links
        self.parent = {}
        self.children = {i: list(nd.get("children", [])) for i, nd in enumerate(self.nodes)}
        for i, chs in self.children.items():
            for ch in chs:
                self.parent[ch] = i

        # Rest world transforms
        world_raw = [None] * len(self.nodes)

        def calc_w(i):
            if world_raw[i] is not None:
                return world_raw[i]
            lm = node_local_mat4(self.nodes[i])
            world_raw[i] = mat4_mul(calc_w(self.parent[i]), lm) if i in self.parent else lm
            return world_raw[i]

        for i in range(len(self.nodes)):
            calc_w(i)

        # Extract mesh & active skin
        mesh_node_idx = next(i for i, nd in enumerate(self.nodes) if "mesh" in nd)
        sk_idx = self.nodes[mesh_node_idx]["skin"]
        sk = j["skins"][sk_idx]
        self.skin_joints = list(sk["joints"])
        self.ibms = [list(m) for m in read_accessor(j, b, sk["inverseBindMatrices"])]

        # Joint name -> node index
        self.name_to_node = {}
        for ni in self.skin_joints:
            nm = self.nodes[ni].get("name", f"node_{ni}")
            self.name_to_node[nm] = ni

        pr = j["meshes"][0]["primitives"][0]
        attrs = pr["attributes"]
        self.raw_pos = read_accessor(j, b, attrs["POSITION"])
        self.raw_nrm = read_accessor(j, b, attrs["NORMAL"])
        self.raw_uv = read_accessor(j, b, attrs["TEXCOORD_0"])
        self.raw_jnts = [tuple(int(round(x)) for x in jj) for jj in read_accessor(j, b, attrs["JOINTS_0"])]
        self.raw_wgts = [tuple(float(x) for x in ww) for ww in read_accessor(j, b, attrs["WEIGHTS_0"])]
        self.indices = [int(v[0]) for v in read_accessor(j, b, pr["indices"])]

        # Embedded PNG texture bytes
        im = j["images"][0]
        bv = j["bufferViews"][im["bufferView"]]
        self.png_bytes = b[bv.get("byteOffset", 0):bv.get("byteOffset", 0) + bv["byteLength"]]

        # Compute unnormalized rest-skinned bounds so we can normalize ALL 3 rigs to 1.82m human scale!
        skin_rest_raw = [mat4_mul(world_raw[ni], self.ibms[ji]) for ji, ni in enumerate(self.skin_joints)]
        ys = []
        for vi, v in enumerate(self.raw_pos):
            jj, ww = self.raw_jnts[vi], self.raw_wgts[vi]
            sy = 0.0
            for k in range(4):
                w = ww[k]
                if w <= 0.0:
                    continue
                m = skin_rest_raw[jj[k]]
                sy += w * (m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13])
            ys.append(sy)
        min_y_raw, max_y_raw = min(ys), max(ys)
        h_raw = max(max_y_raw - min_y_raw, 0.1)
        self.norm_scale = TARGET_STANDING_HEIGHT / h_raw
        self.norm_y_shift = -min_y_raw * self.norm_scale

        # Normalization transform U: scales into 1.82m meters with soles resting at Y = 0.0!
        u_mat = mat4_mul(mat4_translate(0.0, self.norm_y_shift, 0.0), mat4_scale(self.norm_scale, self.norm_scale, self.norm_scale))

        # Precompute normalized rest joint positions & normalized rest skin matrices
        self.p_rest = {}
        for ni in range(len(self.nodes)):
            w = world_raw[ni]
            self.p_rest[ni] = mat4_transform_pt(u_mat, (w[12], w[13], w[14]))

        # Precompute rest vertex world positions & normals (so posing is just rigid D[n] LBS!)
        self.skin_norm_rest = [mat4_mul(u_mat, m) for m in skin_rest_raw]
        self.skin_norm_rest_n = [mat3_inv_transpose(m) for m in self.skin_norm_rest]

        # Precompute exact per-vertex rest positions & rest normals per joint contribution
        # Wait: since D[n] * (SkinMat_norm_rest[j] * v_raw) is linear in w_k, we can apply D[n] directly!
        self.v_rest_world = []
        self.n_rest_world = []
        for vi in range(len(self.raw_pos)):
            v = self.raw_pos[vi]
            nr = self.raw_nrm[vi]
            jj, ww = self.raw_jnts[vi], self.raw_wgts[vi]
            px = py = pz = 0.0
            nx = ny = nz = 0.0
            for k in range(4):
                w = ww[k]
                if w <= 0.0:
                    continue
                m = self.skin_norm_rest[jj[k]]
                px += w * (m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12])
                py += w * (m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13])
                pz += w * (m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14])
                nm = self.skin_norm_rest_n[jj[k]]
                nx += w * (nm[0] * nr[0] + nm[1] * nr[1] + nm[2] * nr[2])
                ny += w * (nm[3] * nr[0] + nm[4] * nr[1] + nm[5] * nr[2])
                nz += w * (nm[6] * nr[0] + nm[7] * nr[1] + nm[8] * nr[2])
            self.v_rest_world.append((px, py, pz))
            self.n_rest_world.append(v_norm((nx, ny, nz)))

        # Measure each rig's natural rest leg outward splay angle (sol_m is A-pose ~4 deg; sol_w/e ~0 deg)
        ul = self.joint_pos("uplegL"); fl = self.joint_pos("footL")
        ur = self.joint_pos("uplegR"); fr = self.joint_pos("footR")
        self.rest_leg_splay_l = math.degrees(math.atan2(fl[0] - ul[0], max(0.1, ul[1] - fl[1])))
        self.rest_leg_splay_r = math.degrees(math.atan2(ur[0] - fr[0], max(0.1, ur[1] - fr[1])))

        # Skeleton traversal order (top-down starting from _rootJoint)
        self.root_joint = self.name_to_node["_rootJoint"]
        self.skel_order = []
        stack = [self.root_joint]
        while stack:
            cur = stack.pop(0)
            self.skel_order.append(cur)
            for ch in self.children.get(cur, []):
                stack.append(ch)

    def joint_pos(self, jname: str):
        return self.p_rest[self.name_to_node[jname]]

    def build_pose_deformations(self, bone_rot_map: dict, root_offset=(0.0, 0.0, 0.0), rifle_spec=None):
        """
        Computes rigid world-space deformation matrices D[node_idx] for every skeleton node:
          - bone_rot_map: dict[bone_name -> 4x4 rotation matrix in world-aligned parent axes]
          - Applies exact 2-bone analytic arm IK if rifle_spec is provided, guaranteeing
            twist-free rifle grip across both A-pose (sol_m) and T-pose (sol_w, sol_e)!
        Returns (D_map, posed_hand_r, posed_hand_l)
        """
        D = {ni: mat4_ident() for ni in range(len(self.nodes))}
        D[self.root_joint] = mat4_translate(*root_offset)

        def propagate_subtree(start_node, skip_arms=False):
            q = [start_node]
            while q:
                ni = q.pop(0)
                nm = self.nodes[ni].get("name", "")
                if skip_arms and nm in ("armL", "armR"):
                    continue
                if ni != self.root_joint:
                    p_ni = self.parent.get(ni)
                    dp = D[p_ni] if p_ni is not None else mat4_ident()
                    rot = bone_rot_map.get(nm)
                    if rot is not None:
                        pr = self.p_rest[ni]
                        # D[n] = D[parent] * T(p_rest[n]) * R_n * T(-p_rest[n])
                        local_piv = mat4_mul(mat4_translate(pr[0], pr[1], pr[2]), mat4_mul(rot, mat4_translate(-pr[0], -pr[1], -pr[2])))
                        D[ni] = mat4_mul(dp, local_piv)
                    else:
                        D[ni] = dp
                for ch in self.children.get(ni, []):
                    q.append(ch)

        # Pass 1: Pose legs, hips, spine, chest, neck, head, clavicles (shoulderL/R)
        propagate_subtree(self.root_joint, skip_arms=True)

        # Pass 2: Solve exact 2-bone analytic IK for left & right arms onto the rifle!
        chest_ni = self.name_to_node["chest"]
        chest_pos = mat4_transform_pt(D[chest_ni], self.p_rest[chest_ni])
        arm_r_ni = self.name_to_node["armR"]
        arm_l_ni = self.name_to_node["armL"]
        sh_r_pos = mat4_transform_pt(D[self.parent[arm_r_ni]], self.p_rest[arm_r_ni])
        sh_l_pos = mat4_transform_pt(D[self.parent[arm_l_ni]], self.p_rest[arm_l_ni])

        # Compute exact target handR (pistol grip) and handL (forward handguard) in world space!
        # rifle_spec defines handR offset from right-chest/shoulder & aim direction in world space
        hr_off = rifle_spec["hand_r_from_chest"]   # (dx, dy, dz) relative to posed chest
        aim_yaw = math.radians(rifle_spec["aim_yaw_deg"])     # + = left (+X), - = right (-X)
        aim_pitch = math.radians(rifle_spec["aim_pitch_deg"]) # + = up (+Y), - = down (-Y)
        grip_dist = rifle_spec.get("grip_dist", 0.30)

        aim_dir = v_norm((
            math.sin(aim_yaw) * math.cos(aim_pitch),
            math.sin(aim_pitch),
            math.cos(aim_yaw) * math.cos(aim_pitch),
        ))

        target_hand_r = v_add(chest_pos, hr_off)
        target_hand_l = v_add(target_hand_r, v_scale(aim_dir, grip_dist))

        def solve_arm_ik(side: str, target_hand, pole_vec):
            arm_ni = self.name_to_node[f"arm{side}"]
            fa_ni = self.name_to_node[f"forearm{side}"]
            hd_ni = self.name_to_node[f"hand{side}"]

            p_arm_r = self.p_rest[arm_ni]
            p_fa_r = self.p_rest[fa_ni]
            p_hd_r = self.p_rest[hd_ni]

            u_rest = v_sub(p_fa_r, p_arm_r)
            f_rest = v_sub(p_hd_r, p_fa_r)
            L1 = v_len(u_rest)
            L2 = v_len(f_rest)

            S = mat4_transform_pt(D[self.parent[arm_ni]], p_arm_r)
            d_vec = v_sub(target_hand, S)
            dist = v_len(d_vec)
            min_d = abs(L1 - L2) + 0.04
            max_d = (L1 + L2) * 0.975
            dist_c = max(min_d, min(max_d, dist))
            dir_st = v_norm(d_vec, (0.0, 0.0, 1.0))
            T_c = v_add(S, v_scale(dir_st, dist_c))

            cos_a = max(-1.0, min(1.0, (L1 * L1 + dist_c * dist_c - L2 * L2) / (2.0 * L1 * dist_c)))
            sin_a = math.sqrt(max(0.0, 1.0 - cos_a * cos_a))

            # Project pole vector perpendicular to S -> T
            pole_n = v_norm(pole_vec)
            bend_dir = v_norm(v_sub(pole_n, v_scale(dir_st, v_dot(pole_n, dir_st))), (0.0, -1.0, 0.0))
            E = v_add(S, v_add(v_scale(dir_st, L1 * cos_a), v_scale(bend_dir, L1 * sin_a)))

            # Helper: twist-free orthonormal basis rotation mapping rest bone (elbow tip = -Z) to posed bend_dir
            def bone_rot_from_hinge(rest_bone_vec, posed_bone_vec, rest_hinge_out, posed_hinge_out):
                b1r = v_norm(rest_bone_vec)
                b2r = v_norm(v_sub(rest_hinge_out, v_scale(b1r, v_dot(rest_hinge_out, b1r))), (0.0, 0.0, -1.0))
                b3r = v_cross(b1r, b2r)
                B_rest = mat4_from_basis(b1r, b2r, b3r)

                b1p = v_norm(posed_bone_vec)
                b2p = v_norm(v_sub(posed_hinge_out, v_scale(b1p, v_dot(posed_hinge_out, b1p))), (0.0, -1.0, 0.0))
                b3p = v_cross(b1p, b2p)
                B_posed = mat4_from_basis(b1p, b2p, b3p)
                return mat4_mul(B_posed, mat4_transpose3(B_rest))

            # In all 3 rigs (sol_m A-pose, sol_w/sol_e T-pose), outside of elbow points -Z!
            R_upper = bone_rot_from_hinge(u_rest, v_sub(E, S), (0.0, 0.0, -1.0), bend_dir)
            D[arm_ni] = mat4_mul(mat4_translate(*S), mat4_mul(R_upper, mat4_translate(-p_arm_r[0], -p_arm_r[1], -p_arm_r[2])))

            R_lower = bone_rot_from_hinge(f_rest, v_sub(T_c, E), (0.0, 0.0, -1.0), bend_dir)
            D[fa_ni] = mat4_mul(mat4_translate(*E), mat4_mul(R_lower, mat4_translate(-p_fa_r[0], -p_fa_r[1], -p_fa_r[2])))

            # Hand inherits forearm transform + slight natural curl of fingers toward grip!
            D[hd_ni] = D[fa_ni]

            # Curl all finger descendants smoothly around rifle axis (aim_dir) so hands grip rifle cleanly
            grip_curl_deg = 24.0 if side == "R" else -22.0
            q_f = list(self.children.get(hd_ni, []))
            while q_f:
                fi = q_f.pop(0)
                p_fi = self.parent[fi]
                fnm = self.nodes[fi].get("name", "")
                if "Thumb" in fnm:
                    D[fi] = D[p_fi]
                else:
                    pf = self.p_rest[fi]
                    R_curl = mat4_rot_axis(aim_dir, grip_curl_deg * 0.45)
                    loc_c = mat4_mul(mat4_translate(pf[0], pf[1], pf[2]), mat4_mul(R_curl, mat4_translate(-pf[0], -pf[1], -pf[2])))
                    # Apply curl in posed world space around posed finger pivot
                    pf_posed = mat4_transform_pt(D[p_fi], pf)
                    D[fi] = mat4_mul(mat4_translate(*pf_posed), mat4_mul(R_curl, mat4_mul(mat4_translate(-pf_posed[0], -pf_posed[1], -pf_posed[2]), D[p_fi])))
                for ch in self.children.get(fi, []):
                    q_f.append(ch)

            return mat4_transform_pt(D[hd_ni], p_hd_r)

        pole_r = rifle_spec.get("pole_r", (-0.52, -0.78, -0.35))
        pole_l = rifle_spec.get("pole_l", (0.48, -0.82, -0.25))
        posed_hand_r = solve_arm_ik("R", target_hand_r, pole_r)
        posed_hand_l = solve_arm_ik("L", target_hand_l, pole_l)

        return D, posed_hand_r, posed_hand_l

    def skin_mesh(self, D_map: dict):
        """Applies Linear Blend Skinning using rigid world-space deformation matrices D[n]."""
        skin_mats = [mat4_mul(D_map[ni], self.skin_norm_rest[ji]) for ji, ni in enumerate(self.skin_joints)]
        # Since D_map[ni] is pure rigid rotation+translation, normal matrix is rot(D) * invT(skin_norm_rest)
        skin_n_mats = []
        for ji, ni in enumerate(self.skin_joints):
            skin_n_mats.append(mat3_inv_transpose(skin_mats[ji]))

        out_pos = []
        out_nrm = []
        for vi in range(len(self.raw_pos)):
            v = self.raw_pos[vi]
            nr = self.raw_nrm[vi]
            jj, ww = self.raw_jnts[vi], self.raw_wgts[vi]
            px = py = pz = 0.0
            nx = ny = nz = 0.0
            for k in range(4):
                w = ww[k]
                if w <= 0.0:
                    continue
                j_i = jj[k]
                m = skin_mats[j_i]
                px += w * (m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12])
                py += w * (m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13])
                pz += w * (m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14])
                nm = skin_n_mats[j_i]
                nx += w * (nm[0] * nr[0] + nm[1] * nr[1] + nm[2] * nr[2])
                ny += w * (nm[3] * nr[0] + nm[4] * nr[1] + nm[5] * nr[2])
                nz += w * (nm[6] * nr[0] + nm[7] * nr[1] + nm[8] * nr[2])
            out_pos.append((px, py, pz))
            out_nrm.append(v_norm((nx, ny, nz)))
        return out_pos, out_nrm


# ------------------------------------------------------------------------------
# Pose Recipes (All 8 Combat Poses: idle, run0..run5, crouch)
# ------------------------------------------------------------------------------
def compose_rots(*mats):
    res = mat4_ident()
    for m in mats:
        res = mat4_mul(res, m)
    return res


def get_pose_recipe(rig: SoldierRig, pose_name: str):
    """Returns (bone_rot_map, root_offset, rifle_spec) in clean world-aligned character axes."""
    # Compensate sol_m's ~4 deg A-pose outward leg splay so legs track cleanly across all 3 rigs
    comp_l = -rig.rest_leg_splay_l
    comp_r = -rig.rest_leg_splay_r

    if pose_name == "idle":
        # Grounded, athletic combat-ready rifle stance:
        #   - Hips pitch-neutral so both left & right boots plant flat at Y=0 simultaneously
        #   - Torso angled ~12 deg ready, athletic ~10 deg knee flex, rifle held cleanly across chest/alert aim!
        rots = {
            "hips":      mat4_rot_y(-8.0),
            "spine":     compose_rots(mat4_rot_y(-2.0), mat4_rot_x(5.0)),
            "Spine1":    compose_rots(mat4_rot_y(-2.0), mat4_rot_x(4.0)),
            "chest":     compose_rots(mat4_rot_y(-2.0), mat4_rot_x(3.0)),
            "neck":      compose_rots(mat4_rot_y(6.0),  mat4_rot_x(-5.0)),
            "head":      compose_rots(mat4_rot_y(8.0),  mat4_rot_x(-6.0)),
            "shoulderL": mat4_rot_y(-8.0),
            "shoulderR": mat4_rot_y(6.0),
            # Left leg slightly forward (+14 deg thigh, 12 deg knee flex, flat foot)
            "uplegL":    compose_rots(mat4_rot_z(comp_l + 3.5), mat4_rot_x(-14.0)),
            "legL":      mat4_rot_x(12.0),
            "footL":     compose_rots(mat4_rot_x(2.0), mat4_rot_y(6.0)),
            # Right leg slightly back (-8 deg thigh, 8 deg knee flex, flat planted foot at same Y!)
            "uplegR":    compose_rots(mat4_rot_z(-(comp_r + 4.0)), mat4_rot_x(8.0)),
            "legR":      mat4_rot_x(8.0),
            "footR":     compose_rots(mat4_rot_x(-16.0), mat4_rot_y(-14.0)),
        }
        rifle = {
            "hand_r_from_chest": (-0.115, -0.095, 0.215),
            "aim_yaw_deg": 10.0,     # natural combat ready angle pointing crisply forward (+Z)
            "aim_pitch_deg": -4.0,   # alert combat-ready barrel pitch
            "grip_dist": 0.295,
            "roll_deg": 4.0,
            "pole_r": (-0.52, -0.78, -0.35),
            "pole_l": (0.48, -0.82, -0.22),
        }
        return rots, (0.0, 0.0, 0.0), rifle

    elif pose_name.startswith("run"):
        k = int(pose_name[3:])  # 0..5
        # 6-frame biomechanically verified cyclic running stride (left & right 180 deg out of phase!)
        # Each tuple: (thigh_fwd_deg, knee_bend_deg, foot_toe_up_deg)
        stride_frames = [
            (+38.0, 18.0, +10.0),  # 0: front reach / landing strike
            (+18.0, 24.0,  +2.0),  # 1: mid-stance weight absorption
            (-18.0, 16.0, -20.0),  # 2: powerful rear push-off
            (-30.0, 48.0, -16.0),  # 3: rear toe-off / lift into swing
            ( -2.0, 62.0,  -8.0),  # 4: high-knee passing swing
            (+28.0, 38.0,  +6.0),  # 5: late forward swing extension
        ]
        l_thigh, l_knee, l_toe = stride_frames[k % 6]
        r_thigh, r_knee, r_toe = stride_frames[(k + 3) % 6]

        phase = (2.0 * math.pi * k) / 6.0
        c_ph = math.cos(phase)
        s_ph = math.sin(phase)
        torso_twist = -9.0 * c_ph   # natural upper-body counter-twist opposite leg swing!
        pelvis_yaw = 5.0 * c_ph
        pelvis_roll = 3.5 * c_ph
        bob_y = 0.025 * math.cos(2.0 * phase)

        # Keep hips X-pitch at 0 so legs swing symmetrically forward/back; carry 14 deg forward sprint lean in spine!
        rots = {
            "hips":      compose_rots(mat4_rot_y(pelvis_yaw), mat4_rot_z(pelvis_roll)),
            "spine":     compose_rots(mat4_rot_y(-3.0 + torso_twist * 0.35), mat4_rot_x(6.0)),
            "Spine1":    compose_rots(mat4_rot_y(-3.0 + torso_twist * 0.35), mat4_rot_x(5.0)),
            "chest":     compose_rots(mat4_rot_y(-4.0 + torso_twist * 0.30), mat4_rot_x(3.0)),
            "neck":      compose_rots(mat4_rot_y(5.0 - torso_twist * 0.50),  mat4_rot_x(-6.0)),
            "head":      compose_rots(mat4_rot_y(5.0 - torso_twist * 0.50),  mat4_rot_x(-7.0)),
            "shoulderL": mat4_rot_y(-9.0),
            "shoulderR": mat4_rot_y(7.0),
            # Left leg (neutralize rest splay so legs pump straight in parallel sagittal planes!)
            "uplegL":    compose_rots(mat4_rot_z(comp_l + 1.0), mat4_rot_x(-l_thigh)),
            "legL":      mat4_rot_x(l_knee),
            "footL":     mat4_rot_x(-l_toe),
            # Right leg
            "uplegR":    compose_rots(mat4_rot_z(-(comp_r + 1.0)), mat4_rot_x(-r_thigh)),
            "legR":      mat4_rot_x(r_knee),
            "footR":     mat4_rot_x(-r_toe),
        }
        rifle = {
            "hand_r_from_chest": (-0.115 + 0.015 * s_ph, -0.105 + 0.015 * math.cos(2.0 * phase), 0.215),
            "aim_yaw_deg": 18.0 + 4.0 * c_ph,   # cradled slightly across chest while sprinting forward!
            "aim_pitch_deg": -8.0 + 2.0 * s_ph, # combat low-ready sprint carry
            "grip_dist": 0.295,
            "roll_deg": 8.0,
            "pole_r": (-0.54, -0.76, -0.36),
            "pole_l": (0.50, -0.80, -0.24),
        }
        return rots, (0.0, bob_y, 0.0), rifle

    elif pose_name == "crouch":
        # True low one-knee combat kneeling crouch (left boot sole, right knee & right boot toe all touch Y=0!):
        #   - Left thigh forward +98 deg, left knee bent +104 deg -> vertical shin, flat planted left boot at Y=0!
        #   - Right thigh -24 deg back, right knee bent +78 deg -> right knee rests at Y=0, shin trails back!
        #   - Right foot pitched gently (-22 deg) so right toe supports heel cleanly at Y=0 without dipping below knee!
        #   - Torso hunched ~28 deg forward aiming rifle squarely at shoulder eye-level -> total height ~1.23-1.27m!
        rots = {
            "hips":      mat4_rot_y(-10.0),
            "spine":     compose_rots(mat4_rot_y(-2.0),  mat4_rot_x(11.0)),
            "Spine1":    compose_rots(mat4_rot_y(-2.0),  mat4_rot_x(10.0)),
            "chest":     compose_rots(mat4_rot_y(-2.0),  mat4_rot_x(7.0)),
            "neck":      compose_rots(mat4_rot_y(7.0),   mat4_rot_x(-12.0)),
            "head":      compose_rots(mat4_rot_y(9.0),   mat4_rot_x(-14.0), mat4_rot_z(4.0)),
            "shoulderL": mat4_rot_y(-10.0),
            "shoulderR": mat4_rot_y(8.0),
            # Left leg planted forward: thigh +108 deg fwd, knee +112 deg -> vertical shin, flat planted boot at Y=0!
            "uplegL":    compose_rots(mat4_rot_z(comp_l + 8.0), mat4_rot_x(-108.0)),
            "legL":      mat4_rot_x(112.0),
            "footL":     mat4_rot_x(-4.0),
            # Right leg kneeling on ground: thigh -22 deg back, knee +76 deg (shin +98 deg horizontal behind knee),
            # footR -94 deg (net +4 deg -> upright tactical kneeling boot resting on balls of toes at Y=0!)
            "uplegR":    compose_rots(mat4_rot_z(-(comp_r + 6.0)), mat4_rot_x(22.0)),
            "legR":      mat4_rot_x(76.0),
            "footR":     mat4_rot_x(-94.0),
        }
        rifle = {
            "hand_r_from_chest": (-0.105, 0.035, 0.215),  # raised to shoulder/cheek-weld aiming level!
            "aim_yaw_deg": 4.0,     # dead-ahead combat sight picture (+Z)
            "aim_pitch_deg": 0.0,   # level aim!
            "grip_dist": 0.295,
            "roll_deg": 2.0,
            "pole_r": (-0.48, -0.80, -0.35),
            "pole_l": (0.32, -0.92, -0.18),  # left elbow tucked down toward left thigh/knee support!
        }
        return rots, (0.0, -0.52, 0.0), rifle

    raise ValueError(f"Unknown pose: {pose_name}")


# ------------------------------------------------------------------------------
# GLB Writer (Clean 2-primitive standard glTF 2.0: Slot 0 = Soldier Camo, Slot 1 = Rifle Gunmetal)
# ------------------------------------------------------------------------------
def write_baked_soldier_glb(
    out_path: Path,
    mesh_name: str,
    sol_pos, sol_nrm, sol_uv, sol_idx, png_bytes: bytes,
    rif_pos, rif_nrm, rif_uv, rif_idx,
):
    new_bin = bytearray()
    new_bvs = []
    new_accs = []

    def add_bv(raw_bytes, target=None):
        pad4(new_bin)
        off = len(new_bin)
        new_bin.extend(raw_bytes)
        bv = {"buffer": 0, "byteOffset": off, "byteLength": len(raw_bytes)}
        if target is not None:
            bv["target"] = target
        idx = len(new_bvs)
        new_bvs.append(bv)
        return idx

    def pack_prim(pos, nrm, uv, idx, mat_idx):
        flat_p = [c for v in pos for c in v]
        pbv = add_bv(struct.pack("<" + "f" * len(flat_p), *flat_p), target=34962)
        p_min = [min(v[k] for v in pos) for k in range(3)]
        p_max = [max(v[k] for v in pos) for k in range(3)]
        p_acc = len(new_accs)
        new_accs.append({"bufferView": pbv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": p_min, "max": p_max})

        flat_n = [c for v in nrm for c in v]
        nbv = add_bv(struct.pack("<" + "f" * len(flat_n), *flat_n), target=34962)
        n_acc = len(new_accs)
        new_accs.append({"bufferView": nbv, "componentType": 5126, "count": len(nrm), "type": "VEC3"})

        flat_u = [c for v in uv for c in v]
        ubv = add_bv(struct.pack("<" + "f" * len(flat_u), *flat_u), target=34962)
        u_acc = len(new_accs)
        new_accs.append({"bufferView": ubv, "componentType": 5126, "count": len(uv), "type": "VEC2"})

        max_i = max(idx)
        if max_i < 65535:
            ibv = add_bv(struct.pack("<" + "H" * len(idx), *idx), target=34963)
            ict = 5123
        else:
            ibv = add_bv(struct.pack("<" + "I" * len(idx), *idx), target=34963)
            ict = 5125
        i_acc = len(new_accs)
        new_accs.append({"bufferView": ibv, "componentType": ict, "count": len(idx), "type": "SCALAR"})

        return {
            "attributes": {"POSITION": p_acc, "NORMAL": n_acc, "TEXCOORD_0": u_acc},
            "indices": i_acc,
            "material": mat_idx,
            "mode": 4,
        }

    # Pack embedded PNG image
    img_bv = add_bv(png_bytes)

    prims = [
        pack_prim(sol_pos, sol_nrm, sol_uv, sol_idx, 0),
        pack_prim(rif_pos, rif_nrm, rif_uv, rif_idx, 1),
    ]

    mats = [
        {
            "name": f"{mesh_name}_camo",
            "pbrMetallicRoughness": {
                "baseColorTexture": {"index": 0},
                "baseColorFactor": [1.0, 1.0, 1.0, 1.0],
                "roughnessFactor": 0.84,
                "metallicFactor": 0.04,
            },
            "doubleSided": True,
        },
        {
            "name": "WW3_AssaultRifle_Gunmetal",
            "pbrMetallicRoughness": {
                "baseColorFactor": [0.09, 0.095, 0.10, 1.0],
                "metallicFactor": 0.65,
                "roughnessFactor": 0.42,
            },
            "doubleSided": False,
        },
    ]

    pad4(new_bin)
    out_j = {
        "asset": {"version": "2.0", "generator": "WW3_ArticulatedSoldierBaker_v1"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": mesh_name, "mesh": 0}],
        "meshes": [{"name": mesh_name, "primitives": prims}],
        "materials": mats,
        "images": [{"bufferView": img_bv, "mimeType": "image/png"}],
        "textures": [{"source": 0}],
        "accessors": new_accs,
        "bufferViews": new_bvs,
        "buffers": [{"byteLength": len(new_bin)}],
    }

    jbytes = bytearray(json.dumps(out_j, separators=(",", ":")).encode("utf-8"))
    pad4(jbytes, b" ")
    total_len = 12 + 8 + len(jbytes) + 8 + len(new_bin)
    out = bytearray()
    out.extend(struct.pack("<4sII", b"glTF", 2, total_len))
    out.extend(struct.pack("<II", len(jbytes), 0x4E4F534A))
    out.extend(jbytes)
    out.extend(struct.pack("<II", len(new_bin), 0x004E4942))
    out.extend(new_bin)
    out_path.write_bytes(out)


# ------------------------------------------------------------------------------
# Main Bake & Strict Self-Verification
# ------------------------------------------------------------------------------
def main():
    poses = ["idle", "run0", "run1", "run2", "run3", "run4", "run5", "crouch"]
    all_ok = True
    summary = {}

    for sname in SOLDIERS:
        src = SRC_DIR / f"{sname}.glb"
        assert src.exists(), f"Missing rigged source GLB: {src}"
        rig = SoldierRig(sname, src)
        print(f"\n=== Baking {sname} (norm_scale={rig.norm_scale:.4f}, rest_splay L={rig.rest_leg_splay_l:+.1f} deg R={rig.rest_leg_splay_r:+.1f} deg) ===")

        foot_z_tracker = {}
        summary[sname] = {}

        for pose in poses:
            rots, root_off, rifle_spec = get_pose_recipe(rig, pose)
            D_map, posed_hand_r, posed_hand_l = rig.build_pose_deformations(rots, root_off, rifle_spec)
            sol_pos, sol_nrm = rig.skin_mesh(D_map)

            # Build posed assault rifle in handR -> handL grip axis
            rif_pos, rif_nrm, rif_uv, rif_idx = transform_rifle_to_hands(
                posed_hand_r, posed_hand_l, roll_deg=rifle_spec.get("roll_deg", 0.0)
            )

            # Ground entire combined soldier+rifle cleanly so min_y == 0.0000 and horizontal center X ~= 0
            all_y = [p[1] for p in sol_pos]
            min_y = min(all_y)
            # Also recenter pelvis X/Z gently for run/crouch? Keep pelvis horizontally near (0,0) so mesh pivot is clean!
            hips_p = mat4_transform_pt(D_map[rig.name_to_node["hips"]], rig.p_rest[rig.name_to_node["hips"]])
            dx_center = -hips_p[0]
            dz_center = -hips_p[2]

            sol_pos = [(p[0] + dx_center, p[1] - min_y, p[2] + dz_center) for p in sol_pos]
            rif_pos = [(p[0] + dx_center, p[1] - min_y, p[2] + dz_center) for p in rif_pos]

            # Track foot positions for stride verification
            fl_p = mat4_transform_pt(D_map[rig.name_to_node["footL"]], rig.p_rest[rig.name_to_node["footL"]])
            fr_p = mat4_transform_pt(D_map[rig.name_to_node["footR"]], rig.p_rest[rig.name_to_node["footR"]])
            foot_z_tracker[pose] = (fl_p[2] + dz_center, fr_p[2] + dz_center)

            # STRICT SELF-VERIFICATION
            comb = sol_pos + rif_pos
            bad_vals = sum(1 for p in comb for c in p if (math.isnan(c) or math.isinf(c)))
            bad_nrm = sum(1 for n in (sol_nrm + rif_nrm) for c in n if (math.isnan(c) or math.isinf(c)))
            xs = [p[0] for p in comb]; ys = [p[1] for p in comb]; zs = [p[2] for p in comb]
            r_ys = [p[1] for p in rif_pos]
            w_x = max(xs) - min(xs)
            h_y = max(ys) - min(ys)
            d_z = max(zs) - min(zs)
            c_min_y = min(ys)
            rif_mid_y = 0.5 * (min(r_ys) + max(r_ys))

            ok_pose = True
            errs = []
            if bad_vals or bad_nrm:
                ok_pose = False; errs.append(f"NaN/Inf verts={bad_vals} nrm={bad_nrm}")
            if abs(c_min_y) > 0.015:
                ok_pose = False; errs.append(f"min_y={c_min_y:.3f} != 0")
            if pose == "crouch":
                if not (1.12 <= h_y <= 1.38):
                    ok_pose = False; errs.append(f"crouch height={h_y:.3f} out of [1.12, 1.38]")
            else:
                if not (1.66 <= h_y <= 1.95):
                    ok_pose = False; errs.append(f"stand/run height={h_y:.3f} out of [1.66, 1.95]")
            if w_x > 1.10:
                ok_pose = False; errs.append(f"width={w_x:.3f} > 1.10")
            if not (0.55 <= rif_mid_y <= 1.50):
                ok_pose = False; errs.append(f"rifle_mid_y={rif_mid_y:.3f} out of range")

            mesh_name = f"{sname}_{pose}"
            out_path = OUT_DIR / f"{mesh_name}.glb"
            write_baked_soldier_glb(
                out_path, mesh_name,
                sol_pos, sol_nrm, rig.raw_uv, rig.indices, rig.png_bytes,
                rif_pos, rif_nrm, rif_uv, rif_idx,
            )

            status = "PASS" if ok_pose else f"FAIL({'; '.join(errs)})"
            if not ok_pose:
                all_ok = False
            print(
                f"  {mesh_name:14s}: {status:6s} | H={h_y:.3f}m W={w_x:.3f}m D={d_z:.3f}m minY={c_min_y:+.4f} "
                f"| rifY=[{min(r_ys):.2f},{max(r_ys):.2f}] | footL_Z={foot_z_tracker[pose][0]:+.3f} footR_Z={foot_z_tracker[pose][1]:+.3f} "
                f"| tris={len(rig.indices)//3}+{len(rif_idx)//3}"
            )
            summary[sname][pose] = {
                "glb": str(out_path),
                "height_m": round(h_y, 3),
                "width_m": round(w_x, 3),
                "depth_m": round(d_z, 3),
                "min_y": round(c_min_y, 4),
                "rifle_y_range": [round(min(r_ys), 3), round(max(r_ys), 3)],
                "foot_z": [round(foot_z_tracker[pose][0], 3), round(foot_z_tracker[pose][1], 3)],
                "tris_soldier": len(rig.indices) // 3,
                "tris_rifle": len(rif_idx) // 3,
                "ok": ok_pose,
            }

        # Verify run0 vs run3 genuine wide leg stride (>= 0.45 m foot Z separation!)
        sep_l = abs(foot_z_tracker["run0"][0] - foot_z_tracker["run3"][0])
        sep_r = abs(foot_z_tracker["run0"][1] - foot_z_tracker["run3"][1])
        stride_ok = (sep_l >= 0.45 and sep_r >= 0.45)
        if not stride_ok:
            all_ok = False
        print(f"  STRIDE CHECK ({sname} run0 vs run3): footL_dZ={sep_l:.3f}m, footR_dZ={sep_r:.3f}m -> {'PASS' if stride_ok else 'FAIL'}")

    meta_out = OUT_DIR / "articulated_soldiers_bake_meta.json"
    meta_out.write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(f"\nALL 24 ARTICULATED SOLDIER GLBs BAKED -> {OUT_DIR} | VERIFICATION: {'ALL PASS' if all_ok else 'FAILED'}")
    if not all_ok:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
