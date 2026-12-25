import subprocess, time, glob, os
from pathlib import Path
from PIL import Image, ImageGrab

UE_EXE = r"C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
PROJ = r"C:\WW3_Build\WW3.uproject"
OUT_DIR = Path(r"C:\WW3_Build\_Staging\Logs\LiveAudit")
OUT_DIR.mkdir(parents=True, exist_ok=True)
SHOT_DIR = Path(r"C:\WW3_Build\Saved\Screenshots\WindowsEditor")

# Clean old screenshots
if SHOT_DIR.exists():
    for f in SHOT_DIR.glob("*.png"):
        try: f.unlink()
        except Exception: pass

# Launch real -game instance in windowed 1280x720 with Iran vs US battle!
cmd = [
    UE_EXE, PROJ, "/Game/Maps/WW3_Main",
    "-game", "-windowed", "-ResX=1280", "-ResY=720",
    "-WinX=40", "-WinY=40",
    "-WW3Faction=IR", "-WW3Enemy=US",
    "-ExecCmds=shot"
]
print("[LiveAudit] Launching live UE 5.8 -game top-down session...")
p = subprocess.Popen(cmd)

# Wait for live game window to boot, compile shaders, spawn all units/buildings, and render frames
time.sleep(22)
shot1 = OUT_DIR / "live_topdown_1.png"
ImageGrab.grab(bbox=(40, 40, 1320, 760)).save(shot1)
print(f"[LiveAudit] Captured live viewport 1 -> {shot1}")

time.sleep(5)
shot2 = OUT_DIR / "live_topdown_2.png"
ImageGrab.grab(bbox=(40, 40, 1320, 760)).save(shot2)
print(f"[LiveAudit] Captured live viewport 2 -> {shot2}")

# Cleanly terminate the -game audit instance
p.terminate()
try:
    p.wait(timeout=5)
except Exception:
    p.kill()

# Check any UE built-in screenshots saved
ue_shots = sorted(SHOT_DIR.glob("*.png")) if SHOT_DIR.exists() else []
print(f"[LiveAudit] UE built-in shots: {[s.name for s in ue_shots]}")
