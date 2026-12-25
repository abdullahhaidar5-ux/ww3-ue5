import struct, json, io, math
from pathlib import Path
from PIL import Image

IN_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models")
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_UE58")
OUT_DIR.mkdir(parents=True, exist_ok=True)

TARGETS = [
    "b_barr_me", "b_fact_me", "b_hq_me",
    "m_abrams", "m_ah1", "m_humvee", "m_ka52", "m_kf51", "m_m35",
    "m_merkava", "m_mi28", "m_mi8", "m_msta", "m_oplot", "m_t72",
    "m_uh60", "m_ural", "sol_e", "sol_m", "sol_w", "tree_tex"
]

COMP_INFO = {
    5120: ("b", 1, True),   # BYTE
    5121: ("B", 1, False),  # UNSIGNED_BYTE
    5122: ("h", 2, True),   # SHORT
    5123: ("H", 2, False),  # UNSIGNED_SHORT
    5125: ("I", 4, False),  # UNSIGNED_INT
    5126: ("f", 4, False),  # FLOAT
}
TYPE_NUM = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4, "MAT2": 4, "MAT3": 9, "MAT4": 16}

def pad4(b: bytearray, fill=b"\x00"):
    rem = len(b) % 4
    if rem:
        b.extend(fill * (4 - rem))

def read_glb(path: Path):
    data = path.read_bytes()
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    assert magic == b"glTF"
    jlen, jtype = struct.unpack_from("<II", data, 12)
    j = json.loads(data[20:20+jlen].decode("utf-8"))
    off = 20 + jlen
    bin_data = b""
    if off < len(data):
        blen, btype = struct.unpack_from("<II", data, off)
        bin_data = data[off+8:off+8+blen]
    return j, bin_data

def read_accessor(j, bin_data, acc_idx):
    acc = j["accessors"][acc_idx]
    bv = j["bufferViews"][acc["bufferView"]]
    comp_type = acc["componentType"]
    fmt_char, comp_sz, is_signed = COMP_INFO[comp_type]
    ncomp = TYPE_NUM[acc["type"]]
    count = acc["count"]
    normalized = acc.get("normalized", False)
    base_off = bv.get("byteOffset", 0) + acc.get("byteOffset", 0)
    stride = bv.get("byteStride", ncomp * comp_sz)
    elem_fmt = "<" + fmt_char * ncomp

    denom = 1.0
    if normalized:
        if comp_type == 5120: denom = 127.0
        elif comp_type == 5121: denom = 255.0
        elif comp_type == 5122: denom = 32767.0
        elif comp_type == 5123: denom = 65535.0

    vals = []
    for i in range(count):
        tup = struct.unpack_from(elem_fmt, bin_data, base_off + i * stride)
        if normalized:
            tup = tuple(max(-1.0, v / denom) if is_signed else (v / denom) for v in tup)
        vals.append(tup)
    return vals

def convert_glb(in_path: Path, out_path: Path):
    j, bin_data = read_glb(in_path)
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

    # 1. Convert all images (WebP -> PNG; keep PNG/JPEG as-is)
    new_images = []
    for img in j.get("images", []):
        bv_idx = img.get("bufferView")
        mime = img.get("mimeType", "")
        if bv_idx is not None:
            bv = j["bufferViews"][bv_idx]
            off = bv.get("byteOffset", 0)
            raw = bin_data[off:off+bv["byteLength"]]
            if "webp" in mime.lower() or raw[:4] == b"RIFF":
                im = Image.open(io.BytesIO(raw)).convert("RGBA")
                buf = io.BytesIO()
                im.save(buf, format="PNG")
                raw = buf.getvalue()
                mime = "image/png"
            nbv = add_bv(raw)
            new_images.append({"bufferView": nbv, "mimeType": mime})
        else:
            new_images.append(img)

    # Fix textures referencing EXT_texture_webp -> standard source
    for tex in j.get("textures", []):
        exts = tex.get("extensions", {})
        if "EXT_texture_webp" in exts:
            tex["source"] = exts["EXT_texture_webp"]["source"]
            del exts["EXT_texture_webp"]
        if not exts and "extensions" in tex:
            del tex["extensions"]

    # 2. Rebuild all accessors: dequantize vertex attributes to FLOAT32, keep indices UINT32/UINT16
    index_accs = set()
    for mesh in j.get("meshes", []):
        for prim in mesh.get("primitives", []):
            if "indices" in prim:
                index_accs.add(prim["indices"])

    for idx, acc in enumerate(j.get("accessors", [])):
        if "bufferView" not in acc:
            new_accs.append(acc)
            continue
        vals = read_accessor(j, bin_data, idx)
        ncomp = TYPE_NUM[acc["type"]]
        if idx in index_accs:
            max_i = max((v[0] for v in vals), default=0)
            if max_i < 65535:
                raw = struct.pack("<" + "H" * len(vals), *(v[0] for v in vals))
                ctype = 5123
            else:
                raw = struct.pack("<" + "I" * len(vals), *(v[0] for v in vals))
                ctype = 5125
            nbv = add_bv(raw, target=34963)
            new_accs.append({
                "bufferView": nbv,
                "componentType": ctype,
                "count": len(vals),
                "type": "SCALAR",
            })
        else:
            # Always emit standard IEEE Float32 for POSITION/NORMAL/TEXCOORD/COLOR/TANGENT
            flat = [float(c) for v in vals for c in v]
            raw = struct.pack("<" + "f" * len(flat), *flat)
            nbv = add_bv(raw, target=34962)
            na = {
                "bufferView": nbv,
                "componentType": 5126,
                "count": len(vals),
                "type": acc["type"],
            }
            if acc["type"] == "VEC3" and len(vals) > 0:
                na["min"] = [min(v[k] for v in vals) for k in range(3)]
                na["max"] = [max(v[k] for v in vals) for k in range(3)]
            new_accs.append(na)

    # Strip KHR_materials_unlit so all military assets receive UE5 Lumen lighting & shadows!
    for mat in j.get("materials", []):
        exts = mat.get("extensions", {})
        if "KHR_materials_unlit" in exts:
            del exts["KHR_materials_unlit"]
        if not exts and "extensions" in mat:
            del mat["extensions"]
        # Ensure matte military roughness (never shiny plastic!)
        pbr = mat.setdefault("pbrMetallicRoughness", {})
        if "roughnessFactor" not in pbr or pbr["roughnessFactor"] < 0.65:
            pbr["roughnessFactor"] = 0.78
        if "metallicFactor" not in pbr:
            pbr["metallicFactor"] = 0.12

    j["images"] = new_images
    j["bufferViews"] = new_bvs
    j["accessors"] = new_accs
    pad4(new_bin)
    j["buffers"] = [{"byteLength": len(new_bin)}]

    # Strip unsupported extensions
    drop = {"EXT_texture_webp", "KHR_mesh_quantization", "KHR_materials_unlit"}
    for ek in ("extensionsUsed", "extensionsRequired"):
        if ek in j:
            j[ek] = [e for e in j[ek] if e not in drop]
            if not j[ek]:
                del j[ek]

    jbytes = bytearray(json.dumps(j, separators=(",", ":")).encode("utf-8"))
    pad4(jbytes, b" ")
    total_len = 12 + 8 + len(jbytes) + 8 + len(new_bin)
    out = bytearray()
    out.extend(struct.pack("<4sII", b"glTF", 2, total_len))
    out.extend(struct.pack("<II", len(jbytes), 0x4E4F534A))
    out.extend(jbytes)
    out.extend(struct.pack("<II", len(new_bin), 0x004E4942))
    out.extend(new_bin)
    out_path.write_bytes(out)

ok = 0
for name in TARGETS:
    src = IN_DIR / f"{name}.glb"
    dst = OUT_DIR / f"{name}.glb"
    if not src.exists():
        print(f"MISSING: {src}")
        continue
    try:
        convert_glb(src, dst)
        ok += 1
        print(f"OK: {name}.glb -> {dst.stat().st_size} bytes")
    except Exception as e:
        print(f"FAIL {name}: {e}")
print(f"Converted {ok}/{len(TARGETS)} GLB models to clean UE 5.8 glTF 2.0 (PNG + Float32).")
