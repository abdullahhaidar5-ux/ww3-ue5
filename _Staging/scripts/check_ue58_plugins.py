import os, json, re
from pathlib import Path

UE = Path(r"C:\Program Files\Epic Games\UE_5.8\Engine\Plugins")
ROOT = Path(r"C:\WW3_Build")
VENDOR = ROOT / "_Staging" / "Vendor"

print("=== CHECK UE 5.8 PLUGINS ===")
want = ["EnhancedInput", "Niagara", "Metasound", "CommonUI", "PCG", "Interchange", "MassGameplay", "MassAI", "MassCrowd", "ChaosVehiclesPlugin"]
for w in want:
    found = list(UE.rglob(f"{w}.uplugin"))
    print(f"  {w}: {[str(f.relative_to(UE)) for f in found[:2]]}")

print("\n=== TACTIX.uplugin & Build.cs ===")
print((VENDOR / "Tactix" / "Tactix.uplugin").read_text(encoding="utf-8", errors="ignore"))
for b in sorted((VENDOR / "Tactix" / "Source").rglob("*.Build.cs")):
    print(f"--- {b.name} ---")
    print(b.read_text(encoding="utf-8", errors="ignore")[:600])

print("\n=== SimpleFoW.uplugin & Build.cs ===")
sf = VENDOR / "IsvulfesFogOfWarUE5" / "Plugins" / "SimpleFoW"
print((sf / "SimpleFoW.uplugin").read_text(encoding="utf-8", errors="ignore"))
for b in sorted(sf.rglob("*.Build.cs")):
    print(f"--- {b.name} ---")
    print(b.read_text(encoding="utf-8", errors="ignore")[:600])

print("\n=== CHECK BuildBatchFiles ===")
bf = Path(r"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles")
print([p.name for p in bf.iterdir() if p.suffix in (".bat", ".exe")])
