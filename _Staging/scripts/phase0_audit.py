import os, json, glob, re
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
STAGING = ROOT / "_Staging"
VENDOR = STAGING / "Vendor"
BROWSER = ROOT / "_BrowserSource"

def check_env():
    pkgs = {}
    for p in ["PIL", "numpy", "requests", "scipy"]:
        try:
            __import__(p)
            pkgs[p] = True
        except Exception:
            pkgs[p] = False
    return pkgs

def audit_content():
    res = {}
    for sub in ["Audio", "ImportedFromBrowser/Models", "ImportedFromBrowser/Textures", "ImportedFromBrowser/Flags", "Maps", "Materials", "Data", "FX", "UI"]:
        p = ROOT / "Content" / sub
        if not p.exists():
            res[sub] = {"exists": False, "count": 0, "exts": {}}
            continue
        exts = {}
        cnt = 0
        for f in p.rglob("*"):
            if f.is_file():
                cnt += 1
                e = f.suffix.lower()
                exts[e] = exts.get(e, 0) + 1
        res[sub] = {"exists": True, "count": cnt, "exts": exts}
    return res

def index_vendor():
    index = {}
    if not VENDOR.exists():
        return index
    uclass_re = re.compile(r"(?:class|struct)\s+(?:\w+_API\s+)?([AFUSE][A-Za-z0-9_]+)\s*[:{]")
    for repo in sorted(VENDOR.iterdir()):
        if not repo.is_dir():
            continue
        uplugins = [str(p.relative_to(repo)) for p in repo.rglob("*.uplugin")]
        uprojects = [str(p.relative_to(repo)) for p in repo.rglob("*.uproject")]
        headers = list(repo.rglob("*.h"))
        cpps = list(repo.rglob("*.cpp"))
        classes = []
        for h in headers[:300]:
            try:
                txt = h.read_text(encoding="utf-8", errors="ignore")
                for m in uclass_re.finditer(txt):
                    cls = m.group(1)
                    if len(cls) > 3 and cls not in classes:
                        classes.append(cls)
            except Exception:
                pass
        index[repo.name] = {
            "uplugins": uplugins,
            "uprojects": uprojects,
            "header_count": len(headers),
            "cpp_count": len(cpps),
            "sample_classes": classes[:40],
        }
    (VENDOR / "VENDOR_INDEX.json").write_text(json.dumps(index, indent=2), encoding="utf-8")
    return index

def audit_spec():
    spec_path = STAGING / "ww3_spec_manifest.json"
    spec = json.loads(spec_path.read_text(encoding="utf-8"))
    summary = {
        "top_keys": list(spec.keys()),
        "faction_count": len(spec.get("factions", [])),
        "faction_keys": [f["key"] for f in spec.get("factions", [])],
        "browser_playable": spec.get("source", {}).get("browser_playable_nations", []),
    }
    for k, v in spec.items():
        if k not in ("factions", "source"):
            if isinstance(v, list):
                summary[f"key:{k}"] = f"list[{len(v)}]"
            elif isinstance(v, dict):
                summary[f"key:{k}"] = f"dict[{len(v)}] sample={list(v.keys())[:8]}"
            else:
                summary[f"key:{k}"] = str(v)[:80]

    # Sample faction structure
    if spec.get("factions"):
        f0 = spec["factions"][0]
        summary["faction_0_keys"] = list(f0.keys())
        summary["faction_0_counts"] = {
            "units": len(f0.get("units", {})),
            "buildings": len(f0.get("buildings", {})),
            "upgrades": len(f0.get("upgrades", [])),
            "general_powers": len(f0.get("general_powers", [])),
        }
        units = f0.get("units", {})
        if isinstance(units, dict):
            u0_k = next(iter(units))
            summary["sample_unit"] = {u0_k: units[u0_k]}
        elif isinstance(units, list) and units:
            summary["sample_unit"] = units[0]

    # Quick grep of ww3sim.js for maps, cover, supply, capturables, leaders, morale
    sim_path = BROWSER / "ww3sim.js"
    sim_txt = sim_path.read_text(encoding="utf-8", errors="ignore")
    sim_stats = {
        "size_bytes": len(sim_txt),
        "modules": re.findall(r"//\s*===\s*(.+?)\s*===", sim_txt)[:30],
        "has_MAPS": "MAPS" in sim_txt,
        "has_TB_capturables": "const TB=" in sim_txt or "const TB =" in sim_txt or "TB={" in sim_txt,
        "has_lgCover": "lgCover" in sim_txt,
        "has_cover": "cover" in sim_txt.lower(),
        "has_suppress": "supp" in sim_txt.lower(),
        "has_dugout": "dugout" in sim_txt.lower(),
        "has_morale": "morale" in sim_txt.lower(),
        "has_leaders": "03i-leaders" in sim_txt or "ldr" in sim_txt,
    }
    # Find map names in ww3sim.js
    map_defs = re.findall(r"\{id:'([a-zA-Z0-9_-]+)',\s*n:'([^']+)'", sim_txt)
    sim_stats["map_ids_sample"] = map_defs[:35]
    return summary, sim_stats

if __name__ == "__main__":
    out = {
        "python_pkgs": check_env(),
        "content": audit_content(),
        "vendor": index_vendor(),
    }
    spec_summary, sim_stats = audit_spec()
    out["spec_summary"] = spec_summary
    out["sim_stats"] = sim_stats
    print(json.dumps(out, indent=2))
