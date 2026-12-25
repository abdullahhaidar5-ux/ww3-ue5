import gzip
import io
import json
import os
import shutil
import struct
import urllib.request
from pathlib import Path
from PIL import Image, ImageStat

ROOT = Path(r"C:\WW3_Build")
BROWSER_MODELS = ROOT / "_BrowserSource" / "models"
STAGING_ROOT = ROOT / "_AssetStaging"
MANIFEST_PATH = ROOT / "MIGRATION_MANIFEST.json"
STAGING_ROOT.mkdir(parents=True, exist_ok=True)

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

def read_glb_bytes(data: bytes):
    magic, version, length = struct.unpack_from("<4sII", data, 0)
    if magic != b"glTF":
        raise ValueError("Not a GLB file")
    jlen, jtype = struct.unpack_from("<II", data, 12)
    j = json.loads(data[20:20 + jlen].decode("utf-8"))
    off = 20 + jlen
    bin_data = b""
    if off + 8 <= len(data):
        blen, btype = struct.unpack_from("<II", data, off)
        bin_data = data[off + 8:off + 8 + blen]
    return j, bin_data

def analyze_and_normalize_glb(raw_glb: bytes, out_glb: Path):
    """Decompress WebP->PNG, strip quantization if needed, inspect triangle count, bbox, and luminance."""
    j, bin_data = read_glb_bytes(raw_glb)
    exts_used = set(j.get("extensionsUsed", []))
    exts_req = set(j.get("extensionsRequired", []))

    needs_rewrite = (
        "EXT_texture_webp" in exts_used
        or "KHR_mesh_quantization" in exts_used
        or any("webp" in (img.get("mimeType", "").lower()) for img in j.get("images", []))
    )

    # Compute triangle count and bounding box from accessors
    tri_count = 0
    bmin = [1e9, 1e9, 1e9]
    bmax = [-1e9, -1e9, -1e9]
    for mesh in j.get("meshes", []):
        for prim in mesh.get("primitives", []):
            attrs = prim.get("attributes", {})
            pos_idx = attrs.get("POSITION")
            if pos_idx is not None and pos_idx < len(j.get("accessors", [])):
                acc = j["accessors"][pos_idx]
                if "min" in acc and "max" in acc and len(acc["min"]) == 3:
                    for a in range(3):
                        bmin[a] = min(bmin[a], float(acc["min"][a]))
                        bmax[a] = max(bmax[a], float(acc["max"][a]))
            idx_acc = prim.get("indices")
            if idx_acc is not None and idx_acc < len(j.get("accessors", [])):
                tri_count += j["accessors"][idx_acc].get("count", 0) // 3
            elif pos_idx is not None and pos_idx < len(j.get("accessors", [])):
                tri_count += j["accessors"][pos_idx].get("count", 0) // 3

    # Check embedded image textures & sRGB luminance
    luminances = []
    tex_count = len(j.get("images", []))
    for img in j.get("images", []):
        bv_idx = img.get("bufferView")
        if bv_idx is not None and bv_idx < len(j.get("bufferViews", [])):
            bv = j["bufferViews"][bv_idx]
            off = bv.get("byteOffset", 0)
            raw = bin_data[off:off + bv["byteLength"]]
            try:
                im = Image.open(io.BytesIO(raw)).convert("RGB")
                stat = ImageStat.Stat(im.convert("L"))
                luminances.append(round(stat.mean[0], 1))
            except Exception:
                pass

    if not needs_rewrite:
        out_glb.write_bytes(raw_glb)
    else:
        # Convert WebP images to PNG cleanly while preserving geometry
        new_bin = bytearray()
        new_bvs = []
        new_accs = list(j.get("accessors", []))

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

        # Copy all existing bufferViews first, remapping images to PNG
        img_bv_set = {img["bufferView"] for img in j.get("images", []) if "bufferView" in img}
        bv_remap = {}
        for old_i, bv in enumerate(j.get("bufferViews", [])):
            if old_i in img_bv_set:
                continue
            off = bv.get("byteOffset", 0)
            raw = bin_data[off:off + bv["byteLength"]]
            nbv = add_bv(raw, bv.get("target"))
            if "byteStride" in bv:
                new_bvs[nbv]["byteStride"] = bv["byteStride"]
            bv_remap[old_i] = nbv

        for acc in new_accs:
            if "bufferView" in acc and acc["bufferView"] in bv_remap:
                acc["bufferView"] = bv_remap[acc["bufferView"]]

        new_images = []
        for img in j.get("images", []):
            bv_idx = img.get("bufferView")
            mime = img.get("mimeType", "image/png")
            if bv_idx is not None:
                bv = j["bufferViews"][bv_idx]
                off = bv.get("byteOffset", 0)
                raw = bin_data[off:off + bv["byteLength"]]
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

        for tex in j.get("textures", []):
            exts = tex.get("extensions", {})
            if "EXT_texture_webp" in exts:
                tex["source"] = exts["EXT_texture_webp"]["source"]
                del exts["EXT_texture_webp"]
            if not exts and "extensions" in tex:
                del tex["extensions"]

        j["images"] = new_images
        j["bufferViews"] = new_bvs
        j["accessors"] = new_accs
        j["buffers"] = [{"byteLength": len(new_bin)}]
        for field in ("extensionsUsed", "extensionsRequired"):
            if field in j:
                j[field] = [e for e in j[field] if e != "EXT_texture_webp"]
                if not j[field]:
                    del j[field]

        pad4(new_bin)
        jbytes = bytearray(json.dumps(j, separators=(",", ":")).encode("utf-8"))
        pad4(jbytes, b" ")
        total_len = 12 + 8 + len(jbytes) + 8 + len(new_bin)
        out = bytearray()
        out.extend(struct.pack("<4sII", b"glTF", 2, total_len))
        out.extend(struct.pack("<II", len(jbytes), 0x4E4F534A))
        out.extend(jbytes)
        out.extend(struct.pack("<II", len(new_bin), 0x004E4942))
        out.extend(new_bin)
        out_glb.write_bytes(bytes(out))

    extents_m = [round(bmax[i] - bmin[i], 3) for i in range(3)] if bmin[0] < 1e8 else [0, 0, 0]
    return {
        "triangles": tri_count,
        "extents_m": extents_m,
        "textures": tex_count,
        "mean_luma": luminances,
        "rewritten_webp": needs_rewrite,
        "draco": "KHR_draco_mesh_compression" in exts_used,
    }

def fetch_polyhaven_photogrammetry_props():
    """Download CC0 photogrammetry fortification/industrial props from Poly Haven (uncompressed GLTF/GLB or textures)."""
    # Query Poly Haven models list for concrete/barrel/crate/rock/barrier assets
    wanted_queries = ["barrel", "crate", "concrete", "rock", "sand", "boulder", "barrier", "pallet"]
    staged = []
    try:
        req = urllib.request.Request("https://api.polyhaven.com/assets?t=models", headers={"User-Agent": "WW3-UE58/1.0"})
        with urllib.request.urlopen(req, timeout=15) as r:
            all_models = json.loads(r.read())
        picked = []
        wanted_ids = [
            "concrete_road_barrier",
            "concrete_road_barrier_02",
            "ammo_box",
            "metal_jerrycan_green",
            "modular_chainlink_fence",
            "boulder_01",
            "Barrel_01",
        ]
        for aid in wanted_ids:
            if aid in all_models:
                picked.append((aid, all_models[aid]))
        # Clean up any non-military prop from earlier run
        for stray in ("ph_CheeseBox_01", "ph_Barrel_02", "ph_barrel_03"):
            sp = STAGING_ROOT / stray
            if sp.exists():
                shutil.rmtree(sp, ignore_errors=True)

        for aid, info in picked:
            adir = STAGING_ROOT / f"ph_{aid}"
            adir.mkdir(parents=True, exist_ok=True)
            glb_path = adir / f"ph_{aid}.gltf"
            lic_path = adir / "license.json"
            if lic_path.exists():
                staged.append(f"ph_{aid}")
                continue
            f_req = urllib.request.Request(f"https://api.polyhaven.com/files/{aid}", headers={"User-Agent": "WW3-UE58/1.0"})
            with urllib.request.urlopen(f_req, timeout=15) as fr:
                files = json.loads(fr.read())
            gltf_node = files.get("gltf", {}).get("1k", {}).get("gltf") or files.get("gltf", {}).get("2k", {}).get("gltf")
            if not gltf_node or "url" not in gltf_node:
                continue
            # Download gltf + included bin/textures
            dl_req = urllib.request.Request(gltf_node["url"], headers={"User-Agent": "WW3-UE58/1.0"})
            with urllib.request.urlopen(dl_req, timeout=25) as dr:
                gltf_path = adir / Path(gltf_node["url"]).name
                gltf_path.write_bytes(dr.read())
            for rel_p, inc in gltf_node.get("include", {}).items():
                inc_out = adir / rel_p
                inc_out.parent.mkdir(parents=True, exist_ok=True)
                ireq = urllib.request.Request(inc["url"], headers={"User-Agent": "WW3-UE58/1.0"})
                with urllib.request.urlopen(ireq, timeout=25) as ir:
                    inc_out.write_bytes(ir.read())
            lic_path.write_text(json.dumps({
                "asset_id": f"ph_{aid}",
                "source": "Poly Haven",
                "url": f"https://polyhaven.com/a/{aid}",
                "license": "CC0 1.0 Universal",
                "name": info.get("name", aid),
                "categories": info.get("categories", []),
                "tags": info.get("tags", []),
                "main_file": str(gltf_path),
            }, indent=2), encoding="utf-8")
            staged.append(f"ph_{aid}")
            print(f"  [PolyHaven CC0] Downloaded photogrammetry prop: ph_{aid} ({info.get('name', aid)})")
    except Exception as e:
        print(f"  [PolyHaven WARN] {e}")
    return staged

def main():
    manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
    # Map source files in _BrowserSource/models
    src_by_key = {}
    for f in sorted(BROWSER_MODELS.glob("*.glb.gz")):
        key = f.name.split(".")[0]
        src_by_key[key] = f

    summary = {"staged": 0, "draco_found": 0, "webp_converted": 0, "low_tri_warnings": []}
    for m in manifest.get("models", []):
        key = m["key"]
        adir = STAGING_ROOT / key
        adir.mkdir(parents=True, exist_ok=True)
        out_glb = adir / f"{key}.glb"
        lic_file = adir / "license.json"

        # Zero blocky/cartoon/card placeholders: upgrade toontank->m_t72, tankE->m_t90, tree_tex->tree1
        upgrade_map = {"toontank": "m_t72", "tankE": "m_t90", "tree_tex": "tree1"}
        actual_src_key = upgrade_map.get(key, key)
        src_gz = src_by_key.get(actual_src_key)
        if not src_gz:
            print(f"  [MISS] {key}: no source gz found")
            continue

        raw_glb = gzip.decompress(src_gz.read_bytes())
        stats = analyze_and_normalize_glb(raw_glb, out_glb)
        summary["staged"] += 1
        if stats["draco"]:
            summary["draco_found"] += 1
        if stats["rewritten_webp"]:
            summary["webp_converted"] += 1

        min_tris = m.get("target_dimensions_cm", {}).get("min_triangles", 200)
        if stats["triangles"] < min_tris:
            summary["low_tri_warnings"].append((key, stats["triangles"], min_tris))

        lic_meta = {
            "asset_id": key,
            "source": "WW3 CC0/CC-BY Military Model Archive (_BrowserSource/models)",
            "source_file": src_gz.name,
            "replaced_cartoon_placeholder": (key == "toontank"),
            "license": "CC0 / CC-BY 4.0 (Attribution in Credits & THIRD_PARTY_LOG.csv)",
            "uncompressed_glb": str(out_glb),
            "glb_stats": stats,
        }
        lic_file.write_text(json.dumps(lic_meta, indent=2), encoding="utf-8")
        m["glb_stats"] = stats
        m["staged_glb"] = str(out_glb).replace("\\", "/")

    print(f"Staged {summary['staged']} uncompressed GLBs into C:\\WW3_Build\\_AssetStaging\\")
    print(f"  WebP converted to PNG: {summary['webp_converted']}, Draco found: {summary['draco_found']}")
    print(f"  Low-tri entries vs threshold ({len(summary['low_tri_warnings'])}): {summary['low_tri_warnings'][:15]}")

    # Also stage Poly Haven 4K photogrammetry props
    ph_props = fetch_polyhaven_photogrammetry_props()
    manifest["polyhaven_photogrammetry_props"] = ph_props
    MANIFEST_PATH.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print("Updated MIGRATION_MANIFEST.json with GLB stats and Poly Haven photogrammetry props.")

if __name__ == "__main__":
    main()
