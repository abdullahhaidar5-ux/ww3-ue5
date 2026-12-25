import subprocess, sys, re
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
LOG_DIR = ROOT / "_Staging" / "Logs"
LOG_DIR.mkdir(parents=True, exist_ok=True)
LOG_FILE = LOG_DIR / "last_build.log"
BUILD_BAT = r"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat"

target = sys.argv[1] if len(sys.argv) > 1 else "WW3Editor"
config = sys.argv[2] if len(sys.argv) > 2 else "Development"

cmd = [BUILD_BAT, target, "Win64", config, f"-Project={ROOT / 'WW3.uproject'}", "-WaitMutex", "-FromMsBuild"]
with open(LOG_FILE, "w", encoding="utf-8", errors="replace") as lf:
    proc = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT)

lines = LOG_FILE.read_text(encoding="utf-8", errors="replace").splitlines()
err_re = re.compile(r"\berror\b|LNK\d+|Error:", re.IGNORECASE)
seen = []
for ln in lines:
    if err_re.search(ln) and "0 error(s)" not in ln.lower() and "errorlevel" not in ln.lower():
        norm = ln.strip()
        if norm not in seen:
            seen.append(norm)
            if len(seen) >= 5:
                break

print(f"EXIT_CODE: {proc.returncode}")
print(f"TOTAL_LINES: {len(lines)}")
if seen:
    print("=== FIRST 5 UNIQUE ERRORS ===")
    for e in seen:
        print(" ", e)
print("=== LAST 15 LINES ===")
for ln in lines[-15:]:
    print(" ", ln)
sys.exit(proc.returncode)
