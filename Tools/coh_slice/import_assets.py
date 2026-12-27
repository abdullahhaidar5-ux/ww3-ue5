"""Import CC0 desert textures, masks, decals, generated meshes, and CC0 rocks/scrub/palms
into /Game/Environment/Desert/**.

Idempotent: safe to re-run as _Staging/CC0 finishes downloading.
Writes /Tools/coh_slice/generated/imported_manifest.json for build_level.py.
"""
from __future__ import annotations

import json
import os
import sys

SCRIPT_DIR = r"C:\WW3_Build\Tools\coh_slice"
if SCRIPT_DIR not in sys.path:
    sys.path.insert(0, SCRIPT_DIR)

import unreal
from coh_helpers import (
    DESERT_ROOT,
    MASK_PATH,
    STAGING_CC0,
    ensure_dir,
    import_static_mesh,
    import_texture,
)

GEN_DIR = os.path.join(SCRIPT_DIR, "generated")
TEX_DIR = f"{DESERT_ROOT}/Textures"
DECAL_DIR = f"{DESERT_ROOT}/Decals"
MESH_DIR = f"{DESERT_ROOT}/Meshes"
PROP_DIR = f"{DESERT_ROOT}/Meshes/Props"


def find_tex_set(folder: str, kind: str) -> dict[str, str]:
    """Locate Color, Normal, Roughness maps in either ambientCG or Poly Haven folder."""
    res = {}
    if not os.path.isdir(folder):
        return res
    files = sorted(os.listdir(folder))
    for fn in files:
        fl = fn.lower()
        fp = os.path.join(folder, fn)
        if not (fl.endswith(".png") or fl.endswith(".jpg")):
            continue
        if kind == "acg":
            if "_color." in fl:
                res["color"] = fp
            elif "_normaldx." in fl:
                res["normal"] = fp
            elif "_roughness." in fl:
                res["rough"] = fp
            elif "_ambientocclusion." in fl:
                res["ao"] = fp
        else:  # poly haven
            if "_diff_" in fl:
                res["color"] = fp
            elif "_nor_dx_" in fl:
                res["normal_dx"] = fp
            elif "_nor_gl_" in fl:
                res["normal_gl"] = fp
            elif "_rough_" in fl:
                res["rough"] = fp
            elif "_ao_" in fl:
                res["ao"] = fp
    if "normal_dx" in res:
        res["normal"] = res["normal_dx"]
        res["flip_green"] = False
    elif "normal_gl" in res:
        res["normal"] = res["normal_gl"]
        res["flip_green"] = True
    else:
        res["flip_green"] = False
    return res


def import_ground_set(asset_tag: str, folder: str, kind: str) -> dict[str, str]:
    src = find_tex_set(folder, kind)
    out = {}
    if "color" in src:
        t = import_texture(src["color"], TEX_DIR, f"T_{asset_tag}_Color", is_srgb=True)
        if t:
            out["color"] = t.get_path_name()
    if "normal" in src:
        t = import_texture(src["normal"], TEX_DIR, f"T_{asset_tag}_Normal", is_srgb=False, is_normal=True, flip_green=bool(src.get("flip_green", False)))
        if t:
            out["normal"] = t.get_path_name()
    if "rough" in src:
        t = import_texture(src["rough"], TEX_DIR, f"T_{asset_tag}_Rough", is_srgb=False)
        if t:
            out["rough"] = t.get_path_name()
    print(f"Ground set {asset_tag}: {list(out.keys())}")
    return out


def import_model_folder(folder_name: str, sub_pkg: str, nanite: bool = True) -> list[str]:
    folder = os.path.join(STAGING_CC0, "models", folder_name)
    if not os.path.isdir(folder):
        print(f"SKIP missing model folder: {folder}")
        return []
    # Pick .gltf or .glb files (ignore .bin/.blend)
    model_files = []
    for fn in sorted(os.listdir(folder)):
        fl = fn.lower()
        if fl.endswith(".glb") or fl.endswith(".gltf"):
            model_files.append(os.path.join(folder, fn))
    if not model_files:
        print(f"SKIP no gltf/glb in {folder}")
        return []

    dest = f"{PROP_DIR}/{sub_pkg}"
    ensure_dir(dest)
    imported_meshes = []
    for mf in model_files:
        stem = os.path.splitext(os.path.basename(mf))[0]
        # Import glTF/GLB via AssetImportTask so Interchange brings embedded/linked PBR materials & textures
        task = unreal.AssetImportTask()
        task.filename = mf
        task.destination_path = f"{dest}/{stem}"
        task.automated = True
        task.replace_existing = False
        task.save = True
        ensure_dir(task.destination_path)

        # Skip re-import if static meshes already exist in destination
        existing = [
            p for p in unreal.EditorAssetLibrary.list_assets(task.destination_path, recursive=True, include_folder=False)
            if isinstance(unreal.EditorAssetLibrary.load_asset(p), unreal.StaticMesh)
        ]
        if existing:
            imported_meshes.extend(existing)
            continue

        unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
        found = unreal.EditorAssetLibrary.list_assets(task.destination_path, recursive=True, include_folder=False)
        for ap in found:
            asset = unreal.EditorAssetLibrary.load_asset(ap)
            if isinstance(asset, unreal.StaticMesh):
                try:
                    ns = asset.get_editor_property("nanite_settings")
                    ns.enabled = nanite
                    asset.set_editor_property("nanite_settings", ns)
                    unreal.EditorAssetLibrary.save_loaded_asset(asset)
                except Exception as e:
                    print(f"WARN: nanite flag on {ap}: {e}")
                imported_meshes.append(ap)
    print(f"Model {folder_name} -> {len(imported_meshes)} static meshes")
    return imported_meshes


def main() -> None:
    print("=== COH SLICE IMPORT ASSETS START ===")
    manifest: dict = {"ground_textures": {}, "decals": {}, "meshes": {}, "props": {}}

    # 1. Ground PBR texture sets from _Staging/CC0/textures
    tex_root = os.path.join(STAGING_CC0, "textures")
    candidates = [
        ("SandRipples", "acg_Ground098", "acg"),
        ("SandFine", "acg_Ground093C", "acg"),
        ("PackedDirt", "ph_brown_mud_dry", "ph"),
        ("DryMud", "ph_dry_ground_01", "ph"),
        ("Gravel", "acg_Gravel040", "acg"),
        ("RockGray", "acg_Rock062", "acg"),
        ("RockSandstone", "acg_Rock029", "acg"),
    ]
    for tag, folder_name, kind in candidates:
        manifest["ground_textures"][tag] = import_ground_set(tag, os.path.join(tex_root, folder_name), kind)

    # Terrain splat mask (R=dirt, G=gravel, B=rock, A=damp oasis bank)
    mask_tex = import_texture(MASK_PATH, TEX_DIR, "T_DesertStorm_Mask", is_srgb=False)
    if mask_tex:
        try:
            mask_tex.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
            mask_tex.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
            mask_tex.modify()
            unreal.EditorAssetLibrary.save_loaded_asset(mask_tex)
        except Exception as e:
            print(f"WARN: mask clamp: {e}")
        manifest["mask_texture"] = mask_tex.get_path_name()

    # 2. Decal texture sets
    decal_src = os.path.join(GEN_DIR, "decals")
    for name in ["T_Decal_Crater", "T_Decal_Scorch", "T_Decal_TireRuts", "T_Decal_DirtRoadStrip", "T_Decal_OilStain"]:
        d = {}
        pa = os.path.join(decal_src, f"{name}_A.png")
        pn = os.path.join(decal_src, f"{name}_N.png")
        pr = os.path.join(decal_src, f"{name}_R.png")
        if os.path.isfile(pa):
            t = import_texture(pa, DECAL_DIR, f"{name}_A", is_srgb=True)
            if t:
                if "Crater" in name or "Scorch" in name or "Oil" in name:
                    t.set_editor_property("address_x", unreal.TextureAddress.TA_CLAMP)
                    t.set_editor_property("address_y", unreal.TextureAddress.TA_CLAMP)
                    t.modify()
                    unreal.EditorAssetLibrary.save_loaded_asset(t)
                d["albedo"] = t.get_path_name()
        if os.path.isfile(pn):
            t = import_texture(pn, DECAL_DIR, f"{name}_N", is_srgb=False, is_normal=True, flip_green=False)
            if t:
                d["normal"] = t.get_path_name()
        if os.path.isfile(pr):
            t = import_texture(pr, DECAL_DIR, f"{name}_R", is_srgb=False)
            if t:
                d["rough"] = t.get_path_name()
        manifest["decals"][name] = d

    # 3. Generated high-res Nanite terrain mesh + oasis pond + road ribbons
    mesh_src = os.path.join(GEN_DIR, "meshes")
    sm_terrain = import_static_mesh(
        os.path.join(mesh_src, "SM_DesertStorm_Terrain.fbx"),
        MESH_DIR,
        "SM_DesertStorm_Terrain",
        nanite=True,
        build_complex_collision=True,
    )
    if sm_terrain:
        manifest["meshes"]["terrain"] = sm_terrain.get_path_name()

    for key, fn in [
        ("oasis_pond", "SM_OasisPond.fbx"),
        ("road_main", "SM_DesertRoad_Main.fbx"),
        ("road_oasis", "SM_DesertRoad_Oasis.fbx"),
        ("palm_fallback", "SM_DesertPalm_Fallback.fbx"),
    ]:
        fp = os.path.join(mesh_src, fn)
        if os.path.isfile(fp):
            sm = import_static_mesh(fp, MESH_DIR, os.path.splitext(fn)[0], nanite=False)
            if sm:
                manifest["meshes"][key] = sm.get_path_name()

    # 4. CC0 Desert Props (boulders, cliffs, dry scrub bushes, palms)
    prop_groups = {
        "boulders": [
            ("ph_namaqualand_boulders_01", True),
            ("ph_namaqualand_boulder_02", True),
            ("ph_namaqualand_boulder_03", True),
            ("ph_namaqualand_boulder_04", True),
            ("ph_namaqualand_boulder_05", True),
            ("ph_namaqualand_boulder_06", True),
        ],
        "cliffs": [
            ("ph_namaqualand_cliff_01", True),
        ],
        "rocks": [
            ("ph_namaqualand_rocks_01", True),
        ],
        "scrub": [
            ("ph_wild_rooibos_bush", False),
            ("ph_searsia_burchellii", False),
            ("ph_searsia_lucida", False),
            ("ph_grass_medium_01", False),
            ("ph_dry_branches_medium_01", False),
        ],
        "palms": [
            ("quaternius_palm_trees", False),
        ],
    }
    for group, items in prop_groups.items():
        all_paths = []
        for folder_name, use_nanite in items:
            all_paths.extend(import_model_folder(folder_name, group, nanite=use_nanite))
        manifest["props"][group] = all_paths

    # Save imported manifest
    out_path = os.path.join(GEN_DIR, "imported_manifest.json")
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2)
    print(f"Wrote {out_path}")
    print("=== COH SLICE IMPORT ASSETS END ===")


if __name__ == "__main__":
    main()
