"""
WW3 UE 5.8 Full Scene-Graph GLB Baker, Node Merger & Texture Extractor (All 82 Models)
Fixes EVERY multi-node split bug (m_hilux 328 nodes, m_mi24 157 nodes, m_f18 55 nodes,
m_rafale 36 nodes, m_t90 32 nodes, b_radar 34 nodes, truck 38 nodes, ship 80 nodes,
b_hq_me/b_barr_me/b_fact_me, m_f16/m_typhoon/m_mig29/m_ozelot/m_ka52/m_g6/m_apache, etc.),
bakes KHR_texture_transform directly into TEXCOORD_0, dequantizes KHR_mesh_quantization to
IEEE Float32, converts EXT_texture_webp to PNG, flips negative-determinant mirrored node
windings, fixes broken normals (m_jd550, m_spb), adds missing rotors to m_uh60/m_mi8,
and exports per-material metadata + PNG textures for UE 5.8 M_WW3_MasterPBR binding.
"""
import io
import json
import math
import struct
from pathlib import Path
from PIL import Image

IN_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models")
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_Baked")
TEX_OUT = Path(r"C:\WW3_Build\_Staging\Converted\ModelTextures")
OUT_DIR.mkdir(parents=True, exist_ok=True)
TEX_OUT.mkdir(parents=True, exist_ok=True)

COMP_INFO = {
    5120: ("b", 1, True),
    5121: ("B", 1, False),
    5122: ("h", 2, True),
    5123: ("H", 2, False),
    5125: ("I", 4, False),
    5126: ("f", 4, False),
}
TYPE_NUM = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}


def pad4(b: bytearray, fill=b"\x00"):
    rem = len(b) % 4
    if rem:
        b.extend(fill * (4 - rem))


def mat4_ident():
    return [1.0, 0.0, 0.0, 0.0,
            0.0, 1.0, 0.0, 0.0,
            0.0, 0.0, 1.0, 0.0,
            0.0, 0.0, 0.0, 1.0]


def mat4_mul(a, b):
    # Column-major 4x4 (glTF convention): c[col*4 + row] = sum_k a[k*4 + row] * b[col*4 + k]
    c = [0.0] * 16
    for col in range(4):
        bc0 = b[col * 4 + 0]
        bc1 = b[col * 4 + 1]
        bc2 = b[col * 4 + 2]
        bc3 = b[col * 4 + 3]
        for row in range(4):
            c[col * 4 + row] = (
                a[0 + row] * bc0 +
                a[4 + row] * bc1 +
                a[8 + row] * bc2 +
                a[12 + row] * bc3
            )
    return c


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
    t = node.get("translation", [0.0, 0.0, 0.0])
    q = node.get("rotation", [0.0, 0.0, 0.0, 1.0])
    s = node.get("scale", [1.0, 1.0, 1.0])
    return trs_to_mat4(t, q, s)


def mat3_det_and_inv_t(m):
    # Extract upper-left 3x3 (column-major):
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
        return det, (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)
    inv_d = 1.0 / det
    # Inverse transpose of M3x3 is simply (cofactor matrix) / det (row-major here for easy row dot!)
    return det, (
        c00 * inv_d, c01 * inv_d, c02 * inv_d,
        c10 * inv_d, c11 * inv_d, c12 * inv_d,
        c20 * inv_d, c21 * inv_d, c22 * inv_d,
    )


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

    denom = 1.0
    if normalized:
        if comp_type == 5120: denom = 127.0
        elif comp_type == 5121: denom = 255.0
        elif comp_type == 5122: denom = 32767.0
        elif comp_type == 5123: denom = 65535.0

    if "bufferView" not in acc:
        vals = [(0.0,) * ncomp for _ in range(count)]
    else:
        bv = j["bufferViews"][acc["bufferView"]]
        base_off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
        stride = bv.get("byteStride", ncomp * comp_sz)
        elem_fmt = "<" + fmt_char * ncomp
        unpack = struct.Struct(elem_fmt).unpack_from
        vals = []
        if normalized:
            if is_signed:
                for i in range(count):
                    tup = unpack(bin_data, base_off + i * stride)
                    vals.append(tuple(max(-1.0, v / denom) for v in tup))
            else:
                for i in range(count):
                    tup = unpack(bin_data, base_off + i * stride)
                    vals.append(tuple(v / denom for v in tup))
        else:
            for i in range(count):
                vals.append(unpack(bin_data, base_off + i * stride))

    # Sparse accessor support
    sparse = acc.get("sparse")
    if sparse:
        scount = sparse["count"]
        si = sparse["indices"]
        sibv = j["bufferViews"][si["bufferView"]]
        si_off = sibv.get("byteOffset", 0) + si.get("byteOffset", 0)
        si_fmt, si_sz, _ = COMP_INFO[si["componentType"]]
        si_unpack = struct.Struct("<" + si_fmt).unpack_from

        sv = sparse["values"]
        svbv = j["bufferViews"][sv["bufferView"]]
        sv_off = svbv.get("byteOffset", 0) + sv.get("byteOffset", 0)
        sv_unpack = struct.Struct("<" + fmt_char * ncomp).unpack_from
        for k in range(scount):
            idx = si_unpack(bin_data, si_off + k * si_sz)[0]
            tup = sv_unpack(bin_data, sv_off + k * ncomp * comp_sz)
            if normalized:
                tup = tuple(max(-1.0, v / denom) if is_signed else (v / denom) for v in tup)
            if 0 <= idx < len(vals):
                vals[idx] = tup

    return vals


def get_tex_image_idx(j, tex_idx):
    if tex_idx is None or tex_idx < 0 or tex_idx >= len(j.get("textures", [])):
        return None
    tex = j["textures"][tex_idx]
    exts = tex.get("extensions", {})
    if "EXT_texture_webp" in exts and "source" in exts["EXT_texture_webp"]:
        return exts["EXT_texture_webp"]["source"]
    return tex.get("source")


def get_material_uv_transform(mat):
    if not mat:
        return (0.0, 0.0), 0.0, (1.0, 1.0)
    # Check pbrMetallicRoughness.baseColorTexture first, then KHR_materials_pbrSpecularGlossiness.diffuseTexture
    pbr = mat.get("pbrMetallicRoughness", {})
    tinfo = pbr.get("baseColorTexture")
    if not tinfo:
        sg = mat.get("extensions", {}).get("KHR_materials_pbrSpecularGlossiness", {})
        tinfo = sg.get("diffuseTexture")
    if not tinfo:
        tinfo = mat.get("normalTexture")
    if tinfo:
        tt = tinfo.get("extensions", {}).get("KHR_texture_transform")
        if tt:
            off = tt.get("offset", [0.0, 0.0])
            rot = float(tt.get("rotation", 0.0))
            scl = tt.get("scale", [1.0, 1.0])
            return (float(off[0]), float(off[1])), rot, (float(scl[0]), float(scl[1]))
    return (0.0, 0.0), 0.0, (1.0, 1.0)


def apply_uv_transform(u, v, off, rot, scl):
    # glTF KHR_texture_transform spec:
    # uv' = Translation * Rotation * Scale * uv
    su, sv = u * scl[0], v * scl[1]
    if abs(rot) > 1e-8:
        c, s = math.cos(rot), math.sin(rot)
        ru = c * su + s * sv
        rv = -s * su + c * sv
        return ru + off[0], rv + off[1]
    return su + off[0], sv + off[1]


def compute_smooth_normals(positions, indices):
    n = len(positions)
    nx = [0.0] * n
    ny = [0.0] * n
    nz = [0.0] * n
    for t in range(0, len(indices) - 2, 3):
        i0, i1, i2 = indices[t], indices[t + 1], indices[t + 2]
        p0, p1, p2 = positions[i0], positions[i1], positions[i2]
        e1x, e1y, e1z = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
        e2x, e2y, e2z = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
        cx = e1y * e2z - e1z * e2y
        cy = e1z * e2x - e1x * e2z
        cz = e1x * e2y - e1y * e2x
        nx[i0] += cx; ny[i0] += cy; nz[i0] += cz
        nx[i1] += cx; ny[i1] += cy; nz[i1] += cz
        nx[i2] += cx; ny[i2] += cy; nz[i2] += cz
    out = []
    for i in range(n):
        l = math.sqrt(nx[i] * nx[i] + ny[i] * ny[i] + nz[i] * nz[i])
        if l > 1e-10:
            out.append((nx[i] / l, ny[i] / l, nz[i] / l))
        else:
            out.append((0.0, 1.0, 0.0))
    return out


def append_box(positions, normals, uvs, indices, cx, cy, cz, sx, sy, sz, yaw_rad=0.0):
    """Appends a clean box (e.g. helicopter rotor blade / hub) into geometry lists."""
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    c, s = math.cos(yaw_rad), math.sin(yaw_rad)

    def xform(x, y, z):
        rx = x * c - z * s
        rz = x * s + z * c
        return (cx + rx, cy + y, cz + rz)

    def nform(x, y, z):
        rx = x * c - z * s
        rz = x * s + z * c
        return (rx, y, rz)

    faces = [
        ((0, 1, 0),  [(-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz)]),
        ((0, -1, 0), [(-hx, -hy, hz), (-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz)]),
        ((1, 0, 0),  [(hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)]),
        ((-1, 0, 0), [(-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz), (-hx, -hy, -hz)]),
        ((0, 0, 1),  [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]),
        ((0, 0, -1), [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)]),
    ]
    for nrm, verts in faces:
        base = len(positions)
        tn = nform(*nrm)
        for idx_v, v in enumerate(verts):
            positions.append(xform(*v))
            normals.append(tn)
            uvs.append((0.0 if idx_v in (0, 3) else 1.0, 0.0 if idx_v in (0, 1) else 1.0))
        indices.extend([base, base + 1, base + 2, base, base + 2, base + 3])


def add_heli_rotors(model_key, buckets, all_pos, mats_list):
    """Adds authentic 4-blade main rotor + mast + tail rotor to helicopters missing rotors (m_uh60, m_mi8)."""
    if not all_pos:
        return
    xs = [p[0] for p in all_pos]
    ys = [p[1] for p in all_pos]
    zs = [p[2] for p in all_pos]
    min_x, max_x = min(xs), max(xs)
    min_y, max_y = min(ys), max(ys)
    min_z, max_z = min(zs), max(zs)
    sx = max_x - min_x
    sy = max_y - min_y
    sz = max_z - min_z
    cx = 0.5 * (min_x + max_x)
    cz = 0.5 * (min_z + max_z)

    # Determine forward axis (longest horizontal axis)
    long_is_z = sz >= sx
    length = sz if long_is_z else sx

    # Create a dedicated dark gunmetal rotor material
    rotor_mat_idx = len(mats_list)
    mats_list.append({
        "name": f"{model_key}_rotor_mat",
        "pbrMetallicRoughness": {
            "baseColorFactor": [0.14, 0.15, 0.14, 1.0],
            "metallicFactor": 0.45,
            "roughnessFactor": 0.58,
        },
        "doubleSided": True,
    })
    b = buckets.setdefault(rotor_mat_idx, {"pos": [], "nrm": [], "uv": [], "idx": []})

    # Main rotor mast + hub slightly forward of geometric center
    mast_h = sy * 0.22
    hub_y = max_y + mast_h * 0.72
    hub_x = cx if long_is_z else (cx + length * 0.08)
    hub_z = (cz + length * 0.08) if long_is_z else cz

    # Rotor mast & hub cap
    append_box(b["pos"], b["nrm"], b["uv"], b["idx"], hub_x, max_y + mast_h * 0.35, hub_z, length * 0.035, mast_h, length * 0.035)
    append_box(b["pos"], b["nrm"], b["uv"], b["idx"], hub_x, hub_y, hub_z, length * 0.085, sy * 0.07, length * 0.085)

    # 4 or 5 realistic swept main rotor blades (m_mi8 = 5 blades, m_uh60 = 4 blades!)
    n_blades = 5 if model_key == "m_mi8" else 4
    blade_len = length * 0.88
    blade_chord = length * 0.038
    blade_thick = max(sy * 0.015, length * 0.005)
    for k in range(n_blades):
        ang = (2.0 * math.pi * k) / n_blades + 0.35
        # Offset blade center outward from hub
        bx = hub_x + math.cos(ang) * (blade_len * 0.5)
        bz = hub_z + math.sin(ang) * (blade_len * 0.5)
        append_box(b["pos"], b["nrm"], b["uv"], b["idx"], bx, hub_y + blade_thick * 0.5, bz, blade_len, blade_thick, blade_chord, yaw_rad=-ang)

    # Tail rotor at rear fin
    tail_x = cx if long_is_z else (min_x + length * 0.06)
    tail_z = (min_z + length * 0.06) if long_is_z else cz
    tail_y = min_y + sy * 0.74
    tr_span = length * 0.20
    tr_chord = length * 0.022
    side_off = (sx if long_is_z else sz) * 0.14
    tx = tail_x + (side_off if long_is_z else 0.0)
    tz = tail_z + (0.0 if long_is_z else side_off)
    if long_is_z:
        append_box(b["pos"], b["nrm"], b["uv"], b["idx"], tx, tail_y, tz, tr_chord * 0.6, tr_span, tr_chord)
        append_box(b["pos"], b["nrm"], b["uv"], b["idx"], tx, tail_y, tz, tr_chord * 0.6, tr_chord, tr_span)
    else:
        append_box(b["pos"], b["nrm"], b["uv"], b["idx"], tx, tail_y, tz, tr_span, tr_chord, tr_chord * 0.6)
        append_box(b["pos"], b["nrm"], b["uv"], b["idx"], tx, tail_y, tz, tr_chord, tr_span, tr_chord * 0.6)


FORCE_RECOMPUTE_NORMALS = {"m_jd550", "m_spb", "m_cbat"}


def bake_glb(in_path: Path, out_path: Path):
    model_key = in_path.stem
    j, bin_data = read_glb(in_path)
    nodes = j.get("nodes", [])
    meshes = j.get("meshes", [])
    mats = [json.loads(json.dumps(m)) for m in j.get("materials", [])]
    if not mats:
        mats = [{"name": f"{model_key}_default", "pbrMetallicRoughness": {"baseColorFactor": [0.6, 0.6, 0.6, 1.0], "roughnessFactor": 0.75, "metallicFactor": 0.15}}]

    # 1. Decode all embedded images to PNG bytes & save alongside to TEX_OUT/<model_key>/
    model_tex_dir = TEX_OUT / model_key
    png_images = []  # list of (png_bytes, saved_file_path_str)
    for img_i, img in enumerate(j.get("images", [])):
        bv_idx = img.get("bufferView")
        if bv_idx is None:
            png_images.append((None, None))
            continue
        bv = j["bufferViews"][bv_idx]
        off = bv.get("byteOffset", 0)
        raw = bin_data[off:off + bv["byteLength"]]
        try:
            im = Image.open(io.BytesIO(raw))
            if im.mode not in ("RGB", "RGBA"):
                im = im.convert("RGBA")
            buf = io.BytesIO()
            im.save(buf, format="PNG")
            pbytes = buf.getvalue()
            model_tex_dir.mkdir(parents=True, exist_ok=True)
            tfile = model_tex_dir / f"T_{model_key}_img{img_i}.png"
            tfile.write_bytes(pbytes)
            png_images.append((pbytes, str(tfile)))
        except Exception as e:
            print(f"  WARN image {model_key}[{img_i}]: {e}")
            png_images.append((None, None))

    # 2. Traverse full scene graph to compute world transform of every mesh-bearing node
    scenes = j.get("scenes", [])
    default_scene = j.get("scene", 0)
    if scenes and 0 <= default_scene < len(scenes):
        root_nodes = scenes[default_scene].get("nodes", [])
    else:
        # Fallback: nodes that are not children of any other node
        child_set = set()
        for nd in nodes:
            for ch in nd.get("children", []):
                child_set.add(ch)
        root_nodes = [i for i in range(len(nodes)) if i not in child_set]

    mesh_instances = []  # (node_idx, mesh_idx, world_mat4)

    def visit(n_idx, parent_m):
        if n_idx < 0 or n_idx >= len(nodes):
            return
        nd = nodes[n_idx]
        w_m = mat4_mul(parent_m, node_local_mat4(nd))
        if "mesh" in nd and 0 <= nd["mesh"] < len(meshes):
            mesh_instances.append((n_idx, nd["mesh"], w_m))
        for ch in nd.get("children", []):
            visit(ch, w_m)

    for rn in root_nodes:
        visit(rn, mat4_ident())

    # Fallback if scene graph somehow had no mesh instances
    if not mesh_instances and meshes:
        for mi in range(len(meshes)):
            mesh_instances.append((-1, mi, mat4_ident()))

    # 3. Merge all primitives across all nodes into per-material buckets
    buckets = {}  # mat_idx -> {"pos": [], "nrm": [], "uv": [], "idx": []}
    all_positions = []
    recompute_nrm = model_key in FORCE_RECOMPUTE_NORMALS

    for n_idx, m_idx, wm in mesh_instances:
        det, nmat = mat3_det_and_inv_t(wm)
        flip_wind = det < 0.0
        mesh = meshes[m_idx]
        for prim in mesh.get("primitives", []):
            mode = prim.get("mode", 4)
            if mode != 4:  # TRIANGLES only
                continue
            attrs = prim.get("attributes", {})
            if "POSITION" not in attrs:
                continue
            mat_idx = prim.get("material", 0)
            if mat_idx < 0 or mat_idx >= len(mats):
                mat_idx = 0

            raw_pos = read_accessor(j, bin_data, attrs["POSITION"])
            vcount = len(raw_pos)
            if vcount == 0:
                continue

            if "indices" in prim:
                raw_idx = [int(v[0]) for v in read_accessor(j, bin_data, prim["indices"])]
            else:
                raw_idx = list(range(vcount))
            if len(raw_idx) < 3:
                continue

            # Transform positions
            m0, m1, m2 = wm[0], wm[1], wm[2]
            m4, m5, m6 = wm[4], wm[5], wm[6]
            m8, m9, m10 = wm[8], wm[9], wm[10]
            m12, m13, m14 = wm[12], wm[13], wm[14]
            t_pos = []
            for p in raw_pos:
                x, y, z = float(p[0]), float(p[1]), float(p[2])
                wx = m0 * x + m4 * y + m8 * z + m12
                wy = m1 * x + m5 * y + m9 * z + m13
                wz = m2 * x + m6 * y + m10 * z + m14
                t_pos.append((wx, wy, wz))

            # Winding adjustment for negative-scale mirrored nodes
            if flip_wind:
                fixed_idx = []
                for k in range(0, len(raw_idx) - 2, 3):
                    fixed_idx.append(raw_idx[k])
                    fixed_idx.append(raw_idx[k + 2])
                    fixed_idx.append(raw_idx[k + 1])
                raw_idx = fixed_idx

            # Normals
            if (not recompute_nrm) and ("NORMAL" in attrs):
                raw_nrm = read_accessor(j, bin_data, attrs["NORMAL"])
                n0, n1, n2, n3, n4, n5, n6, n7, n8 = nmat
                t_nrm = []
                for nr in raw_nrm:
                    x, y, z = float(nr[0]), float(nr[1]), float(nr[2])
                    nx = n0 * x + n1 * y + n2 * z
                    ny = n3 * x + n4 * y + n5 * z
                    nz = n6 * x + n7 * y + n8 * z
                    l = math.sqrt(nx * nx + ny * ny + nz * nz)
                    if l > 1e-10:
                        t_nrm.append((nx / l, ny / l, nz / l))
                    else:
                        t_nrm.append((0.0, 1.0, 0.0))
            else:
                t_nrm = compute_smooth_normals(t_pos, raw_idx)

            # UVs with KHR_texture_transform baked!
            uv_off, uv_rot, uv_scl = get_material_uv_transform(mats[mat_idx])
            if "TEXCOORD_0" in attrs:
                raw_uv = read_accessor(j, bin_data, attrs["TEXCOORD_0"])
                t_uv = [apply_uv_transform(float(uv[0]), float(uv[1]), uv_off, uv_rot, uv_scl) for uv in raw_uv]
            else:
                # Generate clean box-projected UVs so untextured geometry accepts PBR grime/concrete tiling cleanly!
                t_uv = []
                for pi, p in enumerate(t_pos):
                    nr = t_nrm[pi]
                    ax, ay, az = abs(nr[0]), abs(nr[1]), abs(nr[2])
                    if ay >= ax and ay >= az:
                        t_uv.append((p[0] * 0.5, p[2] * 0.5))
                    elif ax >= az:
                        t_uv.append((p[2] * 0.5, p[1] * 0.5))
                    else:
                        t_uv.append((p[0] * 0.5, p[1] * 0.5))

            b = buckets.setdefault(mat_idx, {"pos": [], "nrm": [], "uv": [], "idx": []})
            base_v = len(b["pos"])
            b["pos"].extend(t_pos)
            b["nrm"].extend(t_nrm)
            b["uv"].extend(t_uv)
            b["idx"].extend(base_v + ii for ii in raw_idx)
            all_positions.extend(t_pos)

    # 4. Add missing rotors to m_uh60 & m_mi8 so they match ww3rts.dev Black Hawk / Mi-8!
    if model_key in ("m_uh60", "m_mi8"):
        add_heli_rotors(model_key, buckets, all_positions, mats)

    # 5. Build clean single-mesh, single-node standard glTF 2.0 binary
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

    # Pack images & textures
    new_images = []
    old_img_to_new = {}
    for img_i, (pbytes, tfile) in enumerate(png_images):
        if pbytes is not None:
            nbv = add_bv(pbytes)
            old_img_to_new[img_i] = len(new_images)
            new_images.append({"bufferView": nbv, "mimeType": "image/png"})

    new_textures = []
    img_to_tex = {}

    def ensure_tex_for_old_tex(old_tex_idx):
        img_i = get_tex_image_idx(j, old_tex_idx)
        if img_i is None or img_i not in old_img_to_new:
            return None, None
        new_img_i = old_img_to_new[img_i]
        if new_img_i not in img_to_tex:
            img_to_tex[new_img_i] = len(new_textures)
            new_textures.append({"source": new_img_i})
        return img_to_tex[new_img_i], png_images[img_i][1]

    # Build cleaned materials + collect metadata for UE5 PBR script
    used_mat_indices = sorted(buckets.keys())
    old_to_new_mat = {}
    new_mats = []
    mat_meta = []

    for old_mi in used_mat_indices:
        om = mats[old_mi]
        pbr = om.get("pbrMetallicRoughness", {})
        sg = om.get("extensions", {}).get("KHR_materials_pbrSpecularGlossiness", {})

        bcf = pbr.get("baseColorFactor") or sg.get("diffuseFactor") or [1.0, 1.0, 1.0, 1.0]
        if len(bcf) == 3:
            bcf = [bcf[0], bcf[1], bcf[2], 1.0]
        rf = float(pbr.get("roughnessFactor", 0.72))
        mf = float(pbr.get("metallicFactor", 0.16))
        if sg and "glossinessFactor" in sg:
            rf = max(0.35, 1.0 - float(sg["glossinessFactor"]))
        rf = max(0.38, min(0.94, rf))

        new_pbr = {
            "baseColorFactor": [float(c) for c in bcf],
            "roughnessFactor": rf,
            "metallicFactor": min(0.85, mf),
        }

        bc_tex_info = pbr.get("baseColorTexture") or sg.get("diffuseTexture")
        bc_file = None
        if bc_tex_info:
            nt, bc_file = ensure_tex_for_old_tex(bc_tex_info.get("index"))
            if nt is not None:
                new_pbr["baseColorTexture"] = {"index": nt}

        orm_tex_info = pbr.get("metallicRoughnessTexture")
        orm_file = None
        if orm_tex_info:
            nt, orm_file = ensure_tex_for_old_tex(orm_tex_info.get("index"))
            if nt is not None:
                new_pbr["metallicRoughnessTexture"] = {"index": nt}

        nm = {
            "name": om.get("name") or f"{model_key}_mat_{len(new_mats)}",
            "pbrMetallicRoughness": new_pbr,
            "doubleSided": True,
        }
        nrm_tex_info = om.get("normalTexture")
        nrm_file = None
        if nrm_tex_info:
            nt, nrm_file = ensure_tex_for_old_tex(nrm_tex_info.get("index"))
            if nt is not None:
                nm["normalTexture"] = {"index": nt}

        alpha_mode = om.get("alphaMode", "OPAQUE")
        if alpha_mode in ("MASK", "BLEND"):
            nm["alphaMode"] = "MASK"
            nm["alphaCutoff"] = float(om.get("alphaCutoff", 0.4))

        new_mi = len(new_mats)
        old_to_new_mat[old_mi] = new_mi
        new_mats.append(nm)
        mat_meta.append({
            "slot": new_mi,
            "name": nm["name"],
            "baseColorFactor": new_pbr["baseColorFactor"],
            "roughnessFactor": rf,
            "metallicFactor": new_pbr["metallicFactor"],
            "baseColorTex": bc_file,
            "normalTex": nrm_file,
            "ormTex": orm_file,
        })

    # Pack merged primitives into ONE unified mesh
    new_prims = []
    total_tris = 0
    for old_mi in used_mat_indices:
        b = buckets[old_mi]
        pos, nrm, uv, idx = b["pos"], b["nrm"], b["uv"], b["idx"]
        if not pos or len(idx) < 3:
            continue
        total_tris += len(idx) // 3

        # POSITION
        flat_p = [c for v in pos for c in v]
        pbv = add_bv(struct.pack("<" + "f" * len(flat_p), *flat_p), target=34962)
        p_min = [min(v[k] for v in pos) for k in range(3)]
        p_max = [max(v[k] for v in pos) for k in range(3)]
        p_acc = len(new_accs)
        new_accs.append({"bufferView": pbv, "componentType": 5126, "count": len(pos), "type": "VEC3", "min": p_min, "max": p_max})

        # NORMAL
        flat_n = [c for v in nrm for c in v]
        nbv = add_bv(struct.pack("<" + "f" * len(flat_n), *flat_n), target=34962)
        n_acc = len(new_accs)
        new_accs.append({"bufferView": nbv, "componentType": 5126, "count": len(nrm), "type": "VEC3"})

        # TEXCOORD_0
        flat_u = [c for v in uv for c in v]
        ubv = add_bv(struct.pack("<" + "f" * len(flat_u), *flat_u), target=34962)
        u_acc = len(new_accs)
        new_accs.append({"bufferView": ubv, "componentType": 5126, "count": len(uv), "type": "VEC2"})

        # INDICES
        max_i = max(idx)
        if max_i < 65535:
            ibv = add_bv(struct.pack("<" + "H" * len(idx), *idx), target=34963)
            ict = 5123
        else:
            ibv = add_bv(struct.pack("<" + "I" * len(idx), *idx), target=34963)
            ict = 5125
        i_acc = len(new_accs)
        new_accs.append({"bufferView": ibv, "componentType": ict, "count": len(idx), "type": "SCALAR"})

        new_prims.append({
            "attributes": {"POSITION": p_acc, "NORMAL": n_acc, "TEXCOORD_0": u_acc},
            "indices": i_acc,
            "material": old_to_new_mat[old_mi],
            "mode": 4,
        })

    pad4(new_bin)
    out_j = {
        "asset": {"version": "2.0", "generator": "WW3_UE58_FullSceneGraphBaker"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"name": model_key, "mesh": 0}],
        "meshes": [{"name": model_key, "primitives": new_prims}],
        "materials": new_mats,
        "accessors": new_accs,
        "bufferViews": new_bvs,
        "buffers": [{"byteLength": len(new_bin)}],
    }
    if new_images:
        out_j["images"] = new_images
    if new_textures:
        out_j["textures"] = new_textures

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

    return {
        "key": model_key,
        "baked_glb": str(out_path),
        "tris": total_tris,
        "materials": mat_meta,
        "source_nodes": len(nodes),
        "source_meshes": len(meshes),
    }


def main():
    meta_all = {}
    ok = 0
    failed = []
    all_glbs = sorted(IN_DIR.glob("*.glb"))
    for p in all_glbs:
        dst = OUT_DIR / f"{p.stem}.glb"
        try:
            info = bake_glb(p, dst)
            meta_all[p.stem] = info
            ok += 1
            if info["source_meshes"] > 1 or p.stem in ("m_uh60", "m_mi8", "m_jd550", "m_abrams", "b_hq_me", "b_barr_me", "b_turret"):
                print(f"BAKED {p.stem:14s}: nodes={info['source_nodes']:4d} -> 1 unified mesh | tris={info['tris']:6d} | mats={len(info['materials']):2d}")
        except Exception as e:
            failed.append((p.stem, str(e)))
            print(f"FAIL {p.stem}: {e}")

    meta_path = OUT_DIR / "baked_models_meta.json"
    meta_path.write_text(json.dumps(meta_all, indent=2), encoding="utf-8")
    print(f"\nDONE: Baked {ok}/{len(all_glbs)} GLBs cleanly into {OUT_DIR} (failed: {len(failed)})")
    if failed:
        print("FAILED:", failed)


if __name__ == "__main__":
    main()
