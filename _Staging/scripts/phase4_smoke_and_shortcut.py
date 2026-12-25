"""
Phase 4 Automated Launch + Boot-to-Main-Menu Smoke Test + Desktop Shortcut (WW3.lnk)
"""
import ctypes
import ctypes.wintypes
import json
import os
import subprocess
import time
from pathlib import Path
from PIL import ImageGrab

ROOT = Path(r"C:\WW3_Build")
PACKAGED_DIR = ROOT / "Packaged" / "Windows"
EXE_PATH = PACKAGED_DIR / "WW3.exe"
SHOT_PATH = ROOT / "_Staging" / "Logs" / "phase4_mainmenu_live.png"
REPORT_PATH = ROOT / "_Staging" / "Logs" / "phase4_shipping_smoke_report.json"

BOOT_CANDIDATES = [
    PACKAGED_DIR / "WW3" / "Saved" / "Logs" / "WW3_BootVerify.txt",
    Path(os.environ.get("LOCALAPPDATA", "")) / "WW3" / "Saved" / "Logs" / "WW3_BootVerify.txt",
    ROOT / "Saved" / "Logs" / "WW3_BootVerify.txt",
]

def find_ww3_window_rect():
    user32 = ctypes.windll.user32
    hwnd_found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    def enum_cb(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            length = user32.GetWindowTextLengthW(hwnd)
            if length > 0:
                buf = ctypes.create_unicode_buffer(length + 1)
                user32.GetWindowTextW(hwnd, buf, length + 1)
                title = buf.value
                if "WW3" in title and "Antigravity" not in title and "Visual Studio" not in title:
                    hwnd_found.append((hwnd, title))
        return True

    user32.EnumWindows(enum_cb, 0)
    if not hwnd_found:
        return None, None
    hwnd, title = hwnd_found[0]
    rect = ctypes.wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    return (rect.left, rect.top, rect.right, rect.bottom), title

def main():
    assert EXE_PATH.exists(), f"Missing packaged executable: {EXE_PATH}"

    # Remove stale boot markers so we prove THIS Shipping launch wrote it
    for p in BOOT_CANDIDATES:
        if p.exists():
            p.unlink()

    start_ts = time.time()
    print(f"Launching Shipping build: {EXE_PATH}")
    proc = subprocess.Popen(
        [str(EXE_PATH), "-windowed", "-ResX=1600", "-ResY=900", "-nosound"],
        cwd=str(PACKAGED_DIR),
    )

    boot_file_found = None
    boot_content = ""
    crashed_early = False
    for sec in range(20):
        time.sleep(1.0)
        if proc.poll() is not None:
            crashed_early = True
            print(f"ERROR: WW3.exe exited early at {sec}s with code {proc.returncode}")
            break
        for p in BOOT_CANDIDATES:
            if p.exists():
                boot_file_found = p
                boot_content = p.read_text(encoding="utf-8", errors="ignore")
                break
        if boot_file_found and sec >= 6:
            break

    # Capture live screenshot of WW3 Main Menu window if visible
    shot_captured = False
    win_title = None
    if not crashed_early:
        time.sleep(2.0)
        try:
            rect, win_title = find_ww3_window_rect()
            if rect and (rect[2] - rect[0]) > 200 and (rect[3] - rect[1]) > 200:
                img = ImageGrab.grab(bbox=rect)
                img.save(SHOT_PATH)
                shot_captured = True
                print(f"Captured live Shipping Main Menu screenshot: {SHOT_PATH} (window='{win_title}', rect={rect})")
            else:
                img = ImageGrab.grab()
                img.save(SHOT_PATH)
                shot_captured = True
                print(f"Captured full-desktop screenshot: {SHOT_PATH}")
        except Exception as e:
            print(f"Screenshot warning: {e}")

    still_running = (proc.poll() is None)

    # Terminate cleanly (both launcher and child WW3-Win64-Shipping.exe)
    subprocess.run(["taskkill", "/F", "/T", "/PID", str(proc.pid)], capture_output=True)
    subprocess.run(["taskkill", "/F", "/IM", "WW3-Win64-Shipping.exe"], capture_output=True)
    time.sleep(1.0)

    # Check for NEW crash directories created during this launch
    crash_dirs = []
    for base in (PACKAGED_DIR / "WW3" / "Saved" / "Crashes", Path(os.environ.get("LOCALAPPDATA", "")) / "WW3" / "Saved" / "Crashes"):
        if base.exists():
            for d in base.iterdir():
                if d.is_dir() and d.stat().st_mtime >= start_ts:
                    crash_dirs.append(str(d))

    boot_ok = ("WW3_BOOT_TO_MAIN_MENU=PASS" in boot_content and "L_MainMenu" in boot_content and "UWW3CommonMenuWidget" in boot_content)

    report = {
        "exe_path": str(EXE_PATH),
        "exe_size_bytes": EXE_PATH.stat().st_size,
        "crashed_early": crashed_early,
        "still_running_after_boot": still_running,
        "boot_verify_file": str(boot_file_found) if boot_file_found else None,
        "boot_to_main_menu_pass": boot_ok,
        "boot_verify_content": boot_content.strip(),
        "window_title": win_title,
        "live_screenshot": str(SHOT_PATH) if shot_captured else None,
        "crash_dirs_found": len(crash_dirs),
        "overall_pass": (not crashed_early and still_running and boot_ok and len(crash_dirs) == 0),
    }
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))

if __name__ == "__main__":
    main()
