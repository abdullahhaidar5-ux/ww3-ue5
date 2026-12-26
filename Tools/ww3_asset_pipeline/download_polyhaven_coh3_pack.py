#!/usr/bin/env python3
"""WW3 (UE 5.8) — CoH3 Visual Realism Poly Haven CC0 Asset Downloader & GLB Repacker.

Downloads 14 2K PBR texture sets and 26 CC0 3D photogrammetry models from the
Poly Haven API into C:\\WW3_Build\\_Staging\\Downloads\\PolyHaven_CoH3\\ using
ThreadPoolExecutor(max_workers=8) with idempotent size>0 skipping and full
sub-directory preservation for glTF dependencies.

Then runs Blender 5.3.1 (--repack-glb) to import each downloaded .gltf, strip
MAPPING shader nodes, re-encode packed images as PNG, and export self-contained
.glb files into C:\\WW3_Build\\_Staging\\Downloads\\PolyHaven_CoH3\\GLB\\<id>.glb.

Usage:
  UE 5.8 Python (download + repack):
    "C:\\Program Files\\Epic Games\\UE_5.8\\Engine\\Binaries\\ThirdParty\\Python3\\Win64\\python.exe" ^
      Tools\\ww3_asset_pipeline\\download_polyhaven_coh3_pack.py

  Blender 5.3.1 standalone repack only:
    "C:\\Program Files\\Blender Foundation\\Blender 5.3\\blender.exe" --background ^
      --python Tools\\ww3_asset_pipeline\\download_polyhaven_coh3_pack.py -- --repack-glb
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path, PurePosixPath
from typing import Any, Dict, List, Optional, Tuple


POLYHAVEN_API_BASE = "https://api.polyhaven.com/files"
USER_AGENT = "WW3CoH3Revamp/1.0"
MAX_WORKERS = 8
REQUEST_TIMEOUT_SEC = 45
DOWNLOAD_RETRIES = 3

STAGING_ROOT = Path(r"C:\WW3_Build\_Staging\Downloads\PolyHaven_CoH3")
TEXTURES_DIR = STAGING_ROOT / "Textures"
MODELS_DIR = STAGING_ROOT / "Models"
GLB_DIR = STAGING_ROOT / "GLB"
REPORT_PATH = STAGING_ROOT / "download_report.json"
BLENDER_EXE = Path(r"C:\Program Files\Blender Foundation\Blender 5.3\blender.exe")

# A. 14 2K PBR Texture Sets
PBR_TEXTURE_IDS: List[str] = [
    "coast_sand_01",
    "dirt_aerial_02",
    "sparse_grass",
    "cobblestone_02",
    "asphalt_04",
    "byzantine_stone_wall",
    "clay_plaster",
    "damaged_plaster",
    "clay_roof_tiles_02",
    "chipped_concrete",
    "concrete_block_wall",
    "rusty_corrugated_iron",
    "green_metal_rust",
    "dark_wooden_planks",
]

# B. 26 CC0 3D Photogrammetry Models (Cliffs/Boulders, Foliage/Trees, Architecture/Clutter)
MODEL_IDS: List[str] = [
    # Cliffs & Boulders
    "namaqualand_cliff_01",
    "namaqualand_cliff_02",
    "coastal_cliff_01",
    "coastal_cliff_02",
    "namaqualand_boulder_02",
    "namaqualand_boulder_03",
    "coast_rocks_01",
    "sand_rocks_small_01",
    # Lush 3D Trees, Bushes & Grass
    "island_tree_01",
    "island_tree_02",
    "island_tree_03",
    "jacaranda_tree",
    "fir_tree_01",
    "grass_medium_01",
    "grass_medium_02",
    "grass_bermuda_01",
    "fern_02",
    "didelta_spinosa",
    "othonna_cerarioides",
    "dry_branches_medium_01",
    # Architecture & Military Battlefield Clutter
    "modular_fort_01",
    "modular_urban_apartments_facade",
    "old_military_crate",
    "wooden_military_crate",
    "wooden_barrels_01",
    "Barrel_02",
]


def _fetch_json(url: str) -> Dict[str, Any]:
    last_err: Optional[Exception] = None
    for attempt in range(DOWNLOAD_RETRIES):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=REQUEST_TIMEOUT_SEC) as resp:
                return json.loads(resp.read().decode("utf-8"))
        except Exception as exc:
            last_err = exc
            if attempt + 1 < DOWNLOAD_RETRIES:
                time.sleep(0.8 * (attempt + 1))
    raise RuntimeError(f"Failed JSON fetch for {url}: {last_err}")


def _download_file(url: str, dest: Path) -> Dict[str, Any]:
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists() and dest.stat().st_size > 0:
        return {
            "url": url,
            "path": str(dest),
            "status": "SKIPPED_EXISTS",
            "bytes": dest.stat().st_size,
        }

    tmp_path = dest.with_name(dest.name + f".part.{os.getpid()}")
    last_err: Optional[Exception] = None
    for attempt in range(DOWNLOAD_RETRIES):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
            with urllib.request.urlopen(req, timeout=REQUEST_TIMEOUT_SEC) as resp:
                with open(tmp_path, "wb") as fh:
                    while True:
                        chunk = resp.read(65536)
                        if not chunk:
                            break
                        fh.write(chunk)
            if not tmp_path.exists() or tmp_path.stat().st_size == 0:
                raise RuntimeError("Downloaded 0 bytes")
            os.replace(tmp_path, dest)
            return {
                "url": url,
                "path": str(dest),
                "status": "DOWNLOADED",
                "bytes": dest.stat().st_size,
            }
        except Exception as exc:
            last_err = exc
            if tmp_path.exists():
                try:
                    tmp_path.unlink()
                except OSError:
                    pass
            if attempt + 1 < DOWNLOAD_RETRIES:
                time.sleep(0.8 * (attempt + 1))
    raise RuntimeError(f"Failed download {url} -> {dest}: {last_err}")


def _pick_texture_map_entry(
    files_json: Dict[str, Any], candidates: Tuple[str, ...]
) -> Optional[Tuple[str, str, str]]:
    """Select (map_key, format_ext, url) for 2k (fallback 1k/4k) jpg or png."""
    for map_key in candidates:
        map_block = files_json.get(map_key)
        if not isinstance(map_block, dict):
            continue
        for res in ("2k", "1k", "4k"):
            res_block = map_block.get(res)
            if not isinstance(res_block, dict):
                continue
            for fmt in ("jpg", "png"):
                fmt_block = res_block.get(fmt)
                if isinstance(fmt_block, dict) and fmt_block.get("url"):
                    return (map_key, fmt, str(fmt_block["url"]))
    return None


def _safe_rel_path(rel_str: str) -> Path:
    parts = [p for p in PurePosixPath(rel_str).parts if p not in ("", ".", "..")]
    if not parts:
        raise ValueError(f"Unsafe empty relative path: {rel_str!r}")
    return Path(*parts)


def download_texture_set(asset_id: str) -> Dict[str, Any]:
    """Download Diffuse, nor_dx/nor_gl, and arm/Rough 2K maps for one texture ID."""
    result: Dict[str, Any] = {
        "id": asset_id,
        "kind": "texture",
        "status": "OK",
        "files": [],
        "errors": [],
    }
    try:
        meta = _fetch_json(f"{POLYHAVEN_API_BASE}/{asset_id}")
        slot_specs = [
            ("diffuse", ("Diffuse",)),
            ("normal", ("nor_dx", "nor_gl")),
            ("arm_or_rough", ("arm", "Rough")),
        ]
        asset_dir = TEXTURES_DIR / asset_id
        for slot_name, key_candidates in slot_specs:
            picked = _pick_texture_map_entry(meta, key_candidates)
            if picked is None:
                result["errors"].append(f"Missing {slot_name} ({key_candidates}) at 2k/1k/4k jpg/png")
                continue
            map_key, fmt, url = picked
            filename = PurePosixPath(urllib.request.urlparse(url).path).name
            dl = _download_file(url, asset_dir / filename)
            dl["slot"] = slot_name
            dl["map_key"] = map_key
            dl["format"] = fmt
            result["files"].append(dl)

        if result["errors"] and not result["files"]:
            result["status"] = "ERROR"
        elif result["errors"]:
            result["status"] = "PARTIAL"
    except Exception as exc:
        result["status"] = "ERROR"
        result["errors"].append(str(exc))
    return result


def download_model_asset(asset_id: str) -> Dict[str, Any]:
    """Download gltf (1k fallback 2k) primary .gltf plus all include files."""
    result: Dict[str, Any] = {
        "id": asset_id,
        "kind": "model",
        "status": "OK",
        "resolution": None,
        "gltf_path": None,
        "files": [],
        "errors": [],
    }
    try:
        meta = _fetch_json(f"{POLYHAVEN_API_BASE}/{asset_id}")
        gltf_root = meta.get("gltf")
        if not isinstance(gltf_root, dict) or not gltf_root:
            raise RuntimeError("No 'gltf' entry in Poly Haven files JSON")

        chosen_res: Optional[str] = None
        for res in ("1k", "2k", "4k"):
            if isinstance(gltf_root.get(res), dict) and isinstance(gltf_root[res].get("gltf"), dict):
                chosen_res = res
                break
        if chosen_res is None:
            for res, block in gltf_root.items():
                if isinstance(block, dict) and isinstance(block.get("gltf"), dict):
                    chosen_res = res
                    break
        if chosen_res is None:
            raise RuntimeError(f"No valid gltf resolution found in keys={list(gltf_root.keys())}")

        result["resolution"] = chosen_res
        gltf_entry = gltf_root[chosen_res]["gltf"]
        primary_url = gltf_entry.get("url")
        if not primary_url:
            raise RuntimeError("Primary gltf URL missing")

        asset_dir = MODELS_DIR / asset_id
        primary_name = PurePosixPath(urllib.request.urlparse(primary_url).path).name
        primary_dest = asset_dir / primary_name
        result["gltf_path"] = str(primary_dest)
        result["files"].append(_download_file(primary_url, primary_dest))

        include_map = gltf_entry.get("include") or {}
        if isinstance(include_map, dict):
            for rel_key, inc_meta in include_map.items():
                if not isinstance(inc_meta, dict) or not inc_meta.get("url"):
                    continue
                try:
                    rel_path = _safe_rel_path(rel_key)
                    inc_dest = asset_dir / rel_path
                    result["files"].append(_download_file(str(inc_meta["url"]), inc_dest))
                except Exception as exc:
                    result["errors"].append(f"include {rel_key}: {exc}")

        if result["errors"]:
            result["status"] = "PARTIAL"
    except Exception as exc:
        result["status"] = "ERROR"
        result["errors"].append(str(exc))
    return result


def _strip_mapping_nodes_in_blender(bpy) -> int:
    """Bypass and remove MAPPING shader nodes so UE 5.8 Interchange imports cleanly."""
    removed = 0
    for mat in list(getattr(bpy.data, "materials", [])):
        nt = getattr(mat, "node_tree", None) if mat else None
        if not nt:
            continue
        for node in list(nt.nodes):
            if node.type != "MAPPING":
                continue
            src_socket = None
            vec_in = node.inputs.get("Vector")
            if vec_in and vec_in.is_linked:
                src_socket = vec_in.links[0].from_socket
            vec_out = node.outputs.get("Vector")
            if src_socket is not None and vec_out and vec_out.is_linked:
                dst_sockets = [lnk.to_socket for lnk in list(vec_out.links)]
                for dst in dst_sockets:
                    nt.links.new(src_socket, dst)
            nt.nodes.remove(node)
            removed += 1
    return removed


def _reencode_images_as_png_in_blender(bpy) -> int:
    """Re-encode loaded/packed images into fresh in-memory PNG datablocks."""
    import numpy as np  # Available in Blender's embedded Python

    reencoded = 0
    with tempfile.TemporaryDirectory() as tmp_dir:
        tmp_root = Path(tmp_dir)
        for idx, img in enumerate(list(getattr(bpy.data, "images", []))):
            if img is None or img.name in ("Render Result", "Viewer Node"):
                continue
            try:
                w, h = img.size[0], img.size[1]
                if w <= 0 or h <= 0:
                    continue
                cs = img.colorspace_settings.name
                buf = np.empty(w * h * 4, dtype=np.float32)
                img.pixels.foreach_get(buf)

                if img.packed_file is not None:
                    img.unpack(method="REMOVE")

                safe_stem = "".join(c if c.isalnum() or c in ("_", "-") else "_" for c in img.name)
                tmp_png = tmp_root / f"{idx:02d}_{safe_stem}.png"

                gen = bpy.data.images.new(
                    "__tmp_png_reencode__", width=w, height=h, alpha=True, float_buffer=False
                )
                gen.colorspace_settings.name = cs
                gen.pixels.foreach_set(buf)
                gen.filepath_raw = str(tmp_png)
                gen.file_format = "PNG"
                gen.save()
                bpy.data.images.remove(gen)

                img.filepath = str(tmp_png)
                img.filepath_raw = str(tmp_png)
                img.file_format = "PNG"
                img.reload()
                img.pack()
                reencoded += 1
            except Exception as exc:
                print(f"[repack-glb] Warning: could not PNG-reencode image {img.name}: {exc}")
    return reencoded


def run_blender_repack(force: bool = False) -> Dict[str, Any]:
    """Inside Blender 5.3.1: import each Models/<id>/*.gltf and export self-contained GLB."""
    import bpy  # type: ignore

    GLB_DIR.mkdir(parents=True, exist_ok=True)
    repack_results: List[Dict[str, Any]] = []

    for asset_id in MODEL_IDS:
        model_dir = MODELS_DIR / asset_id
        out_glb = GLB_DIR / f"{asset_id}.glb"
        entry: Dict[str, Any] = {
            "id": asset_id,
            "glb_path": str(out_glb),
            "status": "OK",
            "bytes": 0,
            "mapping_nodes_stripped": 0,
            "images_reencoded_png": 0,
            "error": None,
        }

        if not force and out_glb.exists() and out_glb.stat().st_size > 0:
            entry["status"] = "SKIPPED_EXISTS"
            entry["bytes"] = out_glb.stat().st_size
            repack_results.append(entry)
            continue

        gltfs = sorted(model_dir.glob("*.gltf")) if model_dir.exists() else []
        if not gltfs:
            entry["status"] = "ERROR"
            entry["error"] = f"No .gltf found in {model_dir}"
            repack_results.append(entry)
            continue

        try:
            bpy.ops.wm.read_factory_settings(use_empty=True)
            bpy.ops.import_scene.gltf(filepath=str(gltfs[0]))
            entry["mapping_nodes_stripped"] = _strip_mapping_nodes_in_blender(bpy)
            entry["images_reencoded_png"] = _reencode_images_as_png_in_blender(bpy)

            tmp_glb = out_glb.with_name(out_glb.name + ".tmp.glb")
            if tmp_glb.exists():
                tmp_glb.unlink()
            bpy.ops.export_scene.gltf(
                filepath=str(tmp_glb),
                export_format="GLB",
                use_selection=False,
                export_yup=True,
                export_apply=True,
                export_normals=True,
                export_tangents=True,
                export_materials="EXPORT",
                export_image_format="AUTO",
            )
            if not tmp_glb.exists() or tmp_glb.stat().st_size == 0:
                raise RuntimeError("Blender exported empty GLB")
            os.replace(tmp_glb, out_glb)
            entry["bytes"] = out_glb.stat().st_size
        except Exception as exc:
            entry["status"] = "ERROR"
            entry["error"] = str(exc)
        repack_results.append(entry)

    repack_summary = {
        "total": len(repack_results),
        "ok_or_skipped": sum(1 for r in repack_results if r["status"] in ("OK", "SKIPPED_EXISTS")),
        "errors": sum(1 for r in repack_results if r["status"] == "ERROR"),
        "results": repack_results,
    }

    if REPORT_PATH.exists():
        try:
            report = json.loads(REPORT_PATH.read_text(encoding="utf-8"))
        except Exception:
            report = {}
    else:
        report = {}
    report["glb_repack"] = repack_summary
    REPORT_PATH.parent.mkdir(parents=True, exist_ok=True)
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(
        f"[repack-glb] Complete: {repack_summary['ok_or_skipped']}/{repack_summary['total']} "
        f"GLBs ready ({repack_summary['errors']} errors)."
    )
    return repack_summary


def run_downloads() -> Dict[str, Any]:
    STAGING_ROOT.mkdir(parents=True, exist_ok=True)
    TEXTURES_DIR.mkdir(parents=True, exist_ok=True)
    MODELS_DIR.mkdir(parents=True, exist_ok=True)

    t0 = time.time()
    tex_results: List[Dict[str, Any]] = []
    mod_results: List[Dict[str, Any]] = []

    with concurrent.futures.ThreadPoolExecutor(max_workers=MAX_WORKERS) as pool:
        tex_futs = {pool.submit(download_texture_set, tid): tid for tid in PBR_TEXTURE_IDS}
        mod_futs = {pool.submit(download_model_asset, mid): mid for mid in MODEL_IDS}

        for fut in concurrent.futures.as_completed(tex_futs):
            res = fut.result()
            tex_results.append(res)
            print(f"[TEX] {res['id']}: {res['status']} ({len(res['files'])} files)")

        for fut in concurrent.futures.as_completed(mod_futs):
            res = fut.result()
            mod_results.append(res)
            print(f"[MOD] {res['id']}: {res['status']} ({res['resolution']}, {len(res['files'])} files)")

    tex_results.sort(key=lambda r: PBR_TEXTURE_IDS.index(r["id"]))
    mod_results.sort(key=lambda r: MODEL_IDS.index(r["id"]))

    all_files = [f for r in (tex_results + mod_results) for f in r.get("files", [])]
    report: Dict[str, Any] = {
        "generated_at_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "elapsed_sec": round(time.time() - t0, 2),
        "staging_root": str(STAGING_ROOT),
        "summary": {
            "textures_requested": len(PBR_TEXTURE_IDS),
            "textures_ok": sum(1 for r in tex_results if r["status"] == "OK"),
            "textures_partial": sum(1 for r in tex_results if r["status"] == "PARTIAL"),
            "textures_error": sum(1 for r in tex_results if r["status"] == "ERROR"),
            "models_requested": len(MODEL_IDS),
            "models_ok": sum(1 for r in mod_results if r["status"] == "OK"),
            "models_partial": sum(1 for r in mod_results if r["status"] == "PARTIAL"),
            "models_error": sum(1 for r in mod_results if r["status"] == "ERROR"),
            "files_downloaded": sum(1 for f in all_files if f["status"] == "DOWNLOADED"),
            "files_skipped_existing": sum(1 for f in all_files if f["status"] == "SKIPPED_EXISTS"),
            "total_bytes": sum(int(f.get("bytes", 0)) for f in all_files),
        },
        "textures": tex_results,
        "models": mod_results,
    }
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(f"[Report] Saved {REPORT_PATH}")
    return report


def _parse_args() -> argparse.Namespace:
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = argv[1:]
    parser = argparse.ArgumentParser(description="Poly Haven CoH3 downloader & Blender GLB repacker")
    parser.add_argument("--repack-glb", action="store_true", help="Run Blender GLB repack stage")
    parser.add_argument("--force-repack", action="store_true", help="Overwrite existing GLB files")
    parser.add_argument("--skip-repack", action="store_true", help="Skip automatic Blender GLB repack")
    return parser.parse_args(argv)


def main() -> int:
    args = _parse_args()

    if args.repack_glb:
        try:
            import bpy  # noqa: F401
        except ImportError:
            if not BLENDER_EXE.exists():
                print(f"ERROR: Blender not found at {BLENDER_EXE}", file=sys.stderr)
                return 1
            cmd = [
                str(BLENDER_EXE),
                "--background",
                "--python",
                str(Path(__file__).resolve()),
                "--",
                "--repack-glb",
            ]
            if args.force_repack:
                cmd.append("--force-repack")
            proc = subprocess.run(cmd, check=False)
            return proc.returncode

        repack_summary = run_blender_repack(force=args.force_repack)
        return 0 if repack_summary["errors"] == 0 else 1

    report = run_downloads()
    if not args.skip_repack:
        if not BLENDER_EXE.exists():
            print(f"ERROR: Blender not found at {BLENDER_EXE}", file=sys.stderr)
            return 1
        cmd = [
            str(BLENDER_EXE),
            "--background",
            "--python",
            str(Path(__file__).resolve()),
            "--",
            "--repack-glb",
        ]
        if args.force_repack:
            cmd.append("--force-repack")
        proc = subprocess.run(cmd, check=False)
        if proc.returncode != 0:
            return proc.returncode

    s = report["summary"]
    return 0 if (s["textures_error"] == 0 and s["models_error"] == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
