"""Print exact bounding-box extents and material info for imported CC0 props and Kit meshes."""
from __future__ import annotations

import json
import os
import unreal

OUT_PATH = r"C:\WW3_Build\Tools\coh_slice\generated\mesh_bounds.json"
MANIFEST_PATH = r"C:\WW3_Build\Tools\coh_slice\generated\imported_manifest.json"
KIT_DIR = "/Game/Environment/Desert/Kit/Meshes"


def _info(asset_path: str) -> dict | None:
    sm = unreal.EditorAssetLibrary.load_asset(asset_path)
    if not isinstance(sm, unreal.StaticMesh):
        return None
    b = sm.get_bounding_box()
    ext = b.max - b.min
    return {
        "path": asset_path,
        "name": sm.get_name(),
        "size_cm": [round(float(ext.x), 2), round(float(ext.y), 2), round(float(ext.z), 2)],
        "min_z_cm": round(float(b.min.z), 2),
        "max_z_cm": round(float(b.max.z), 2),
        "center_cm": [round(float((b.min.x + b.max.x) * 0.5), 2), round(float((b.min.y + b.max.y) * 0.5), 2), round(float((b.min.z + b.max.z) * 0.5), 2)],
    }


def main() -> None:
    data = {"props": {}, "kit": {}}
    if os.path.isfile(MANIFEST_PATH):
        with open(MANIFEST_PATH, "r", encoding="utf-8") as f:
            man = json.load(f)
        for grp, paths in man.get("props", {}).items():
            lst = []
            for p in paths:
                inf = _info(p)
                if inf:
                    lst.append(inf)
            data["props"][grp] = lst
            if lst:
                zs = [x["size_cm"][2] for x in lst]
                print(f"PROP {grp}: {len(lst)} meshes, height_cm [{min(zs):.1f} .. {max(zs):.1f}]")
                for x in lst[:5]:
                    print(f"   {x['name']}: size={x['size_cm']} min_z={x['min_z_cm']}")

    if unreal.EditorAssetLibrary.does_directory_exist(KIT_DIR):
        for ap in sorted(unreal.EditorAssetLibrary.list_assets(KIT_DIR, recursive=True, include_folder=False)):
            inf = _info(ap)
            if inf:
                data["kit"][inf["name"]] = inf
                print(f"KIT {inf['name']}: size={inf['size_cm']} min_z={inf['min_z_cm']}")

    with open(OUT_PATH, "w", encoding="utf-8") as f:
        json.dump(data, f, indent=2)
    print(f"Wrote {OUT_PATH}")


if __name__ == "__main__":
    main()
