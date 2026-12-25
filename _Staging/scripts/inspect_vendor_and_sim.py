import os, json, re
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
VENDOR = ROOT / "_Staging" / "Vendor"
SIM = ROOT / "_BrowserSource" / "ww3sim.js"

print("=== VENDOR PLUGINS & KEY HEADERS ===")
for name in ["OpenRTSCamera", "UE5_PerspectiveMinimap", "Tactix", "IsvulfesFogOfWarUE5", "dll-mass-units", "VehiclePrototyping"]:
    p = VENDOR / name
    uplugins = list(p.rglob("*.uplugin"))
    buildcs = list(p.rglob("*.Build.cs"))
    print(f"\n[{name}]")
    for u in uplugins:
        print("  uplugin:", u.relative_to(p))
        try:
            d = json.loads(u.read_text(encoding="utf-8", errors="ignore"))
            print("   EngineVersion:", d.get("EngineVersion"), "Modules:", [(m.get("Name"), m.get("Type")) for m in d.get("Modules", [])])
        except Exception as e:
            print("   parse err:", e)
    for b in buildcs[:5]:
        print("  Build.cs:", b.relative_to(p))
    hdrs = [str(h.relative_to(p)) for h in sorted(p.rglob("*.h"))[:18]]
    print("  Headers:", hdrs)

print("\n=== WW3SIM.JS SYSTEMS EXTRACTION ===")
txt = SIM.read_text(encoding="utf-8", errors="ignore")
for pat, label in [
    (r"const\s+PLAYABLE\s*=\s*\[[^\]]+\]", "PLAYABLE"),
    (r"const\s+TB\s*=\s*\{[^;]{0,1200}\}", "TB_capturables"),
    (r"const\s+LG_REACH\s*=[^;\n]+", "LG_REACH"),
    (r"const\s+MAPS\s*=\s*\[.{0,1200}", "MAPS_head"),
    (r"const\s+MORALE_STYLES\s*=\s*\{.{0,800}", "MORALE_STYLES"),
    (r"const\s+COVER\w*\s*=\s*.{0,400}", "COVER"),
    (r"function\s+lgCover\b.{0,400}", "lgCover"),
    (r"const\s+LEADERS\b.{0,400}|const\s+LDR\b.{0,400}", "LEADERS"),
]:
    m = re.search(pat, txt, re.DOTALL)
    if m:
        print(f"\n--- {label} ---")
        print(m.group(0)[:500])
    else:
        print(f"\n--- {label}: NOT FOUND ---")

# Check Content/Audio layout
print("\n=== CONTENT/AUDIO SAMPLE ===")
audio_dir = ROOT / "Content" / "Audio"
if audio_dir.exists():
    subs = {}
    for f in audio_dir.rglob("*.uasset"):
        rel = f.relative_to(audio_dir)
        top = rel.parts[0] if len(rel.parts) > 1 else "."
        subs.setdefault(top, []).append(rel.stem)
    for k, v in subs.items():
        print(f"  Audio/{k}: {len(v)} assets, sample={v[:8]}")
