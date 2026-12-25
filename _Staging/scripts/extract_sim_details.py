import json, re
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
SIM = ROOT / "_BrowserSource" / "ww3sim.js"
VENDOR = ROOT / "_Staging" / "Vendor"

txt = SIM.read_text(encoding="utf-8", errors="ignore")

# 1. Inspect TactixSystems headers
ts = VENDOR / "Tactix" / "Source" / "TactixSystems" / "Public"
print("=== TACTIX SYSTEMS HEADERS ===")
for h in sorted(ts.rglob("*.h")):
    print(" ", h.relative_to(ts))

tue = VENDOR / "Tactix" / "Source" / "TactixUE" / "Public"
print("=== TACTIX UE HEADERS ===")
for h in sorted(tue.rglob("*.h")):
    print(" ", h.relative_to(tue))

# 2. Search ww3sim.js for key symbols
print("\n=== WW3SIM SYMBOLS ===")
for sym in [
    r"const\s+MS\s*=\s*\{",
    r"const\s+MAPS\b",
    r"const\s+BMAPS\b",
    r"const\s+BATTLE_MAPS\b",
    r"const\s+TB\s*=",
    r"const\s+GP\s*=",
    r"const\s+LD_AB\b|const\s+LDR\b|const\s+LEADER",
    r"function\s+coverAt\b|cover\w*\s*\(",
    r"dugout",
    r"garrison",
    r"OB:\{",
    r"KR:\{",
]:
    matches = list(re.finditer(sym, txt))
    print(f"  {sym}: {len(matches)} matches")
    if matches:
        s = matches[0].start()
        print("   ->", txt[max(0, s-20):min(len(txt), s+240)].replace("\n", " "))
