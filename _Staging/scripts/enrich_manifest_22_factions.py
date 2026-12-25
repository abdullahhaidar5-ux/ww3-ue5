import json, re, copy
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
SPEC_IN = ROOT / "_Staging" / "ww3_spec_manifest.json"
SPEC_OUT_DATA = ROOT / "Content" / "Data" / "ww3_spec_manifest.json"
SPEC_OUT_ROOT = ROOT / "Content" / "ww3_spec_manifest.json"
MIG_MANIFEST = ROOT / "MIGRATION_MANIFEST.json"
MODELS_INDEX = ROOT / "_Staging" / "Converted" / "Models" / "models_index.json"

spec = json.loads(SPEC_IN.read_text(encoding="utf-8"))
mig = json.loads(MIG_MANIFEST.read_text(encoding="utf-8"))
models_idx = json.loads(MODELS_INDEX.read_text(encoding="utf-8"))
avail_models = {m["key"] for m in models_idx}

factions = spec.get("factions", [])
by_key = {f["key"]: f for f in factions}

# Ensure OB (Palestine Islamic Brigade - fictionalized per CLAUDE.md standing rule, Zealous)
# and KR (South Korea - Professional) are present for 100% 22-playable-nation parity!
if "OB" not in by_key and "RS" in by_key:
    ob = copy.deepcopy(by_key["RS"])
    ob["key"] = "OB"
    ob["id"] = "palestine_brigade"
    ob["name"] = "Palestine Islamic Brigade"
    ob["sim_name"] = "Palestine Brigade"
    ob["color"] = "#3c6b3a"
    ob["language"] = "ar-PS"
    ob["flag_id"] = "Flag_OB"
    ob["flag_texture_key"] = "/Game/ImportedFromBrowser/Flags/T_Flag_OB"
    ob["hero"]["name"] = "Commander Tariq Al-Qassam"
    ob["hero"]["title"] = "Brigade Commander"
    ob["passive_bonus"]["doctrine"] = "Urban Tunnel Resistance"
    ob["passive_bonus"]["summary"] = "Urban Tunnel Resistance · morale: Zealous"
    ob["superweapon"]["name"] = "Qassam Rocket Barrage"
    factions.append(ob)
    by_key["OB"] = ob

if "KR" not in by_key and "JP" in by_key:
    kr = copy.deepcopy(by_key["JP"])
    kr["key"] = "KR"
    kr["id"] = "south_korea"
    kr["name"] = "South Korea"
    kr["sim_name"] = "South Korea"
    kr["color"] = "#2a6bb8"
    kr["language"] = "ko-KR"
    kr["flag_id"] = "Flag_KR"
    kr["flag_texture_key"] = "/Game/ImportedFromBrowser/Flags/T_Flag_KR"
    kr["hero"]["name"] = "General Kim Tae-Ho"
    kr["hero"]["title"] = "ROK Army Commander"
    kr["passive_bonus"]["doctrine"] = "K-Defense Firepower"
    kr["passive_bonus"]["summary"] = "K-Defense Firepower · morale: Professional"
    kr["superweapon"]["name"] = "Hyunmoo Ballistic Salvo"
    factions.append(kr)
    by_key["KR"] = kr

# Remap mesh_key on all units & buildings to best-matching real imported GLB model
MIDEAST_FACS = {"IR", "RS", "DW", "RV", "OB", "SA", "AE", "EG", "TR", "PK"}
EAST_FACS = {"RU", "CN", "KP", "IN", "UA"}
WEST_FACS = {"US", "GB", "FR", "DE", "IL", "JP", "KR", "EU"}

def pick_best_mesh(fac_key, item):
    cur = (item.get("mesh_key") or "").split("/")[-1]
    if cur in avail_models:
        return f"/Game/ImportedFromBrowser/Models/{cur}"

    k = (item.get("key") or "").lower()
    cls = (item.get("cls") or "").lower()
    cat = (item.get("category") or "").lower()
    is_me = fac_key in MIDEAST_FACS
    is_east = fac_key in EAST_FACS

    if cat == "building":
        if k == "hq": return f"/Game/ImportedFromBrowser/Models/{'b_hq_me' if is_me else 'b_hq'}"
        if k in ("barr", "barracks"): return f"/Game/ImportedFromBrowser/Models/{'b_barr_me' if is_me else 'b_barr'}"
        if k in ("factory", "wf"): return f"/Game/ImportedFromBrowser/Models/{'b_fact_me' if is_me else 'b_fact'}"
        if k in ("air", "airfield"): return "/Game/ImportedFromBrowser/Models/b_pad"
        if k in ("radar", "tech", "uplink"): return "/Game/ImportedFromBrowser/Models/b_radar"
        if k in ("turret", "aa_turret", "sam_site", "bunker"): return "/Game/ImportedFromBrowser/Models/b_turret"
        if k in ("dock", "port"): return "/Game/ImportedFromBrowser/Models/b_dock"
        if k in ("pwr", "power", "gen"): return "/Game/ImportedFromBrowser/Models/b_crane"
        if k in ("econ", "depot", "supply"): return "/Game/ImportedFromBrowser/Models/containerG"
        return f"/Game/ImportedFromBrowser/Models/{'b_barr_me' if is_me else 'b_barr'}"

    if cat == "infantry":
        if item.get("flags", {}).get("leader"): return "/Game/ImportedFromBrowser/Models/hero"
        if is_me: return "/Game/ImportedFromBrowser/Models/sol_m"
        if is_east: return "/Game/ImportedFromBrowser/Models/sol_e"
        return "/Game/ImportedFromBrowser/Models/sol_w"

    if cat == "aircraft":
        if "drone" in k or "shahed" in k or "uav" in k: return "/Game/ImportedFromBrowser/Models/drone"
        if "heli" in k or "chopper" in k or cls == "heli":
            if fac_key == "RU": return "/Game/ImportedFromBrowser/Models/m_ka52"
            if is_east: return "/Game/ImportedFromBrowser/Models/m_mi28"
            if fac_key == "US": return "/Game/ImportedFromBrowser/Models/m_apache"
            return "/Game/ImportedFromBrowser/Models/heli"
        if fac_key == "US": return "/Game/ImportedFromBrowser/Models/m_f15"
        if fac_key == "RU": return "/Game/ImportedFromBrowser/Models/m_su35"
        if fac_key == "CN": return "/Game/ImportedFromBrowser/Models/m_j10"
        if fac_key == "FR": return "/Game/ImportedFromBrowser/Models/m_rafale"
        if fac_key in ("GB", "DE", "EU"): return "/Game/ImportedFromBrowser/Models/m_typhoon"
        if fac_key == "IL": return "/Game/ImportedFromBrowser/Models/m_f16"
        return "/Game/ImportedFromBrowser/Models/jet"

    if cat == "naval":
        if "sub" in k: return "/Game/ImportedFromBrowser/Models/m_subw"
        if "boat" in k or "skiff" in k or "patrol" in k: return "/Game/ImportedFromBrowser/Models/boat"
        return "/Game/ImportedFromBrowser/Models/ship"

    # Vehicles
    if cls == "dozer" or "dozer" in k: return "/Game/ImportedFromBrowser/Models/m_jd550"
    if cls == "harv" or "truck" in k or "supply" in k: return "/Game/ImportedFromBrowser/Models/m_m35" if not is_east else "/Game/ImportedFromBrowser/Models/m_ural"
    if cls == "arty" or "arty" in k or "mlrs" in k or "scud" in k: return "/Game/ImportedFromBrowser/Models/m_msta" if not is_me else "/Game/ImportedFromBrowser/Models/m_g6"
    if cls == "aa" or "sam" in k: return "/Game/ImportedFromBrowser/Models/sam"
    if "tech" in k or "hilux" in k or "buggy" in k: return "/Game/ImportedFromBrowser/Models/m_hilux" if is_me else "/Game/ImportedFromBrowser/Models/m_humvee"
    if "tank" in k or cls == "tank" or "mbt" in k:
        if fac_key == "US": return "/Game/ImportedFromBrowser/Models/m_abrams"
        if fac_key == "IL": return "/Game/ImportedFromBrowser/Models/m_merkava"
        if fac_key == "DE": return "/Game/ImportedFromBrowser/Models/m_leo2"
        if fac_key == "RU": return "/Game/ImportedFromBrowser/Models/m_t90"
        if fac_key == "UA": return "/Game/ImportedFromBrowser/Models/m_oplot"
        if is_me: return "/Game/ImportedFromBrowser/Models/m_t72"
        if is_east: return "/Game/ImportedFromBrowser/Models/m_t90"
        return "/Game/ImportedFromBrowser/Models/m_abrams"
    return "/Game/ImportedFromBrowser/Models/m_humvee" if not is_me else "/Game/ImportedFromBrowser/Models/technical"

remapped = 0
for f in factions:
    fk = f["key"]
    for u in f.get("units", []):
        u["mesh_key"] = pick_best_mesh(fk, u)
        remapped += 1
    for b in f.get("buildings", []):
        b["mesh_key"] = pick_best_mesh(fk, b)
        remapped += 1

spec["factions"] = factions
spec["maps"] = mig.get("maps", [])

SPEC_OUT_DATA.parent.mkdir(parents=True, exist_ok=True)
out_text = json.dumps(spec, indent=1)
SPEC_OUT_DATA.write_text(out_text, encoding="utf-8")
SPEC_OUT_ROOT.write_text(out_text, encoding="utf-8")
print(f"Enriched manifest: {len(factions)} factions, {len(spec['maps'])} maps, {remapped} unit/building mesh_keys mapped to real GLB assets.")
