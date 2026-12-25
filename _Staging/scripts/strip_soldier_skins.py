import struct, json
from pathlib import Path

IN_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_UE58")
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Converted\Models_StaticSoldiers")
OUT_DIR.mkdir(parents=True, exist_ok=True)

def pad4(b: bytearray, fill=b"\x00"):
    rem = len(b) % 4
    if rem: b.extend(fill * (4 - rem))

for name in ["sol_m", "sol_e", "sol_w"]:
    src = IN_DIR / f"{name}.glb"
    if not src.exists():
        print("MISSING:", src)
        continue
    data = src.read_bytes()
    jlen, _ = struct.unpack_from("<II", data, 12)
    j = json.loads(data[20:20+jlen].decode("utf-8"))
    off = 20 + jlen
    blen, _ = struct.unpack_from("<II", data, off)
    bin_data = data[off+8:off+8+blen]

    # Strip skins & animations & skinning attributes so UE 5.8 imports the exact combat-posed geometry as a crisp StaticMesh!
    j.pop("skins", None)
    j.pop("animations", None)
    for node in j.get("nodes", []):
        node.pop("skin", None)
    for mesh in j.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            for k in list(attrs.keys()):
                if k.startswith("JOINTS_") or k.startswith("WEIGHTS_"):
                    del attrs[k]

    jbytes = bytearray(json.dumps(j, separators=(",", ":")).encode("utf-8"))
    pad4(jbytes, b" ")
    bin_b = bytearray(bin_data)
    pad4(bin_b)
    total = 12 + 8 + len(jbytes) + 8 + len(bin_b)
    out = bytearray()
    out.extend(struct.pack("<4sII", b"glTF", 2, total))
    out.extend(struct.pack("<II", len(jbytes), 0x4E4F534A))
    out.extend(jbytes)
    out.extend(struct.pack("<II", len(bin_b), 0x004E4942))
    out.extend(bin_b)

    dst = OUT_DIR / f"{name}_pose.glb"
    dst.write_bytes(out)
    print(f"Created static combat-posed soldier GLB: {dst} ({dst.stat().st_size} bytes)")
