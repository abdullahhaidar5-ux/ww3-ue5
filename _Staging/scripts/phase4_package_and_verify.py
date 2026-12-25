import subprocess, sys, re, os, time, json
from pathlib import Path

ROOT = Path(r"C:\WW3_Build")
LOG_FILE = ROOT / "_Staging" / "Logs" / "last_build.log"
PACK_DIR = ROOT / "Packaged"
RUN_UAT = r"C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat"
ICON_PATH = r"C:\WW3_Build\_Staging\ww3.ico"

config = sys.argv[1] if len(sys.argv) > 1 else "Development"

cmd = [
    RUN_UAT, "BuildCookRun",
    f"-project={ROOT / 'WW3.uproject'}",
    "-noP4",
    "-platform=Win64",
    f"-clientconfig={config}",
    f"-serverconfig={config}",
    "-cook", "-allmaps", "-build", "-stage", "-pak", "-compressed",
    "-archive", f"-archivedirectory={PACK_DIR}",
    "-utf8output",
]

print(f"[Phase4] Running RunUAT BuildCookRun ({config})...")
with open(LOG_FILE, "w", encoding="utf-8", errors="replace") as lf:
    proc = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT)

lines = LOG_FILE.read_text(encoding="utf-8", errors="replace").splitlines()
err_re = re.compile(r"\berror\b|LNK\d+|Error:|Fatal", re.IGNORECASE)
seen = []
for ln in lines:
    if err_re.search(ln) and "0 error(s)" not in ln.lower() and "warning/error summary" not in ln.lower() and "errorlevel" not in ln.lower():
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

if proc.returncode != 0:
    sys.exit(proc.returncode)

# Locate packaged WW3.exe
exe_candidates = [
    p for p in PACK_DIR.rglob("WW3.exe")
    if "CrashReportClient" not in p.name and "UnrealCEF" not in p.name
]
if not exe_candidates:
    exe_candidates = [
        p for p in PACK_DIR.rglob("*.exe")
        if all(x not in p.name for x in ("CrashReportClient", "UnrealCEF", "UEPrereq", "UnrealGame"))
    ]
if not exe_candidates:
    print("ERROR: No packaged WW3.exe found in Packaged/")
    sys.exit(2)

# Prefer root launcher WW3.exe (or Win64 binary)
exe_candidates.sort(key=lambda p: len(p.parts))
exe_path = exe_candidates[0]
work_dir = exe_path.parent
print(f"[Phase4] Packaged EXE: {exe_path} ({exe_path.stat().st_size} bytes)")

# Ensure ww3_spec_manifest.json is staged inside packaged Content/Data/
staged_data = PACK_DIR / "Windows" / "WW3" / "Content" / "Data"
staged_data.mkdir(parents=True, exist_ok=True)
import shutil
shutil.copy2(ROOT / "Content" / "Data" / "ww3_spec_manifest.json", staged_data / "ww3_spec_manifest.json")

# Create %USERPROFILE%\Desktop\WW3.lnk via PowerShell WScript.Shell
desktop = Path(os.environ["USERPROFILE"]) / "Desktop"
lnk_path = desktop / "WW3.lnk"
ps = (
    f'$s = New-Object -ComObject WScript.Shell; '
    f'$l = $s.CreateShortcut("{lnk_path}"); '
    f'$l.TargetPath = "{exe_path}"; '
    f'$l.WorkingDirectory = "{work_dir}"; '
    f'$l.IconLocation = "{ICON_PATH},0"; '
    f'$l.Description = "WW3 Tactical RTS (UE 5.8)"; '
    f'$l.Save()'
)
subprocess.run(["powershell", "-NoProfile", "-Command", ps], check=True)
print(f"[Phase4] Created Desktop shortcut: {lnk_path} -> {exe_path} (Icon: {ICON_PATH},0)")

# 10-second launch smoke test against packaged .exe
print("[Phase4] Running 10-second launch smoke test...")
p = subprocess.Popen([str(exe_path), "-windowed", "-ResX=1280", "-ResY=720"], cwd=str(work_dir))
time.sleep(10)
alive = (p.poll() is None)
# Check child Win64 shipping/dev process too (since bootstrapper WW3.exe spawns WW3-Win64-*.exe)
chk = subprocess.run(
    ["powershell", "-NoProfile", "-Command", "Get-Process | Where-Object { $_.Name -like 'WW3*' } | Select-Object -ExpandProperty Name"],
    capture_output=True, text=True
)
running_procs = [x.strip() for x in chk.stdout.splitlines() if x.strip()]
print(f"[Phase4] Smoke test running WW3 processes after 10s: {running_procs}")

# Check for any CrashReportClient
crash_chk = subprocess.run(
    ["powershell", "-NoProfile", "-Command", "Get-Process | Where-Object { $_.Name -like '*CrashReport*' } | Select-Object -ExpandProperty Name"],
    capture_output=True, text=True
)
crashes = [x.strip() for x in crash_chk.stdout.splitlines() if x.strip()]

# Cleanly stop smoke test processes
subprocess.run(["powershell", "-NoProfile", "-Command", "Get-Process | Where-Object { $_.Name -like 'WW3*' } | Stop-Process -Force -ErrorAction SilentlyContinue"])

smoke_pass = (len(running_procs) > 0 and len(crashes) == 0)
report = {
    "config": config,
    "exe_path": str(exe_path),
    "shortcut_path": str(lnk_path),
    "icon_path": ICON_PATH,
    "running_procs_at_10s": running_procs,
    "crash_dialogs": crashes,
    "smoke_pass": smoke_pass,
}
(ROOT / "_Staging" / "Logs" / "phase4_package_report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
print(f"[Phase4] SMOKE TEST: {'PASS' if smoke_pass else 'FAIL'}")
sys.exit(0 if smoke_pass else 3)
