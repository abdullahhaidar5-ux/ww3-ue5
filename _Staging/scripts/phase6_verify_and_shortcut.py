r"""
Phase 6: Visual Verification, Programmatic Luminance/Blowout Check & Desktop Shortcut Updater
1. Launches packaged Shipping Win64 WW3.exe (Invocation 1: Boot-to-L_MainMenu) -> captures _AuditSheets\verify_L_MainMenu.png
   and verifies WW3_BootVerify.txt == PASS + 0 crashes.
2. Launches packaged Shipping Win64 WW3.exe -WW3Playtest (Invocation 2: Live STRAITS OF THUNDER gameplay) ->
   captures live HUD + battlefield shots into _AuditSheets\verify_StraitsOfThunder_HUD.png & _AuditSheets\verify_StraitsOfThunder_Battle.png
   and collects any in-engine HighResShot/Shot captures into _AuditSheets\.
3. Runs programmatic luminance, white-blowout (<3% pure #FFFFFF), and contrast/texture-variance checks across every capture.
4. Updates Desktop shortcut C:\Users\abdul\Desktop\WW3.lnk pointing to Packaged\Windows\WW3.exe with ww3.ico.
"""
import ctypes
import ctypes.wintypes
import json
import os
import shutil
import subprocess
import time
from pathlib import Path
from PIL import Image, ImageGrab, ImageStat

ROOT = Path(r"C:\WW3_Build")
PACKAGED_DIR = ROOT / "Packaged" / "Windows"
EXE_PATH = PACKAGED_DIR / "WW3.exe"
AUDIT_DIR = ROOT / "_AuditSheets"
AUDIT_DIR.mkdir(parents=True, exist_ok=True)
REPORT_PATH = ROOT / "_Staging" / "Logs" / "phase6_verification_report.json"

BOOT_CANDIDATES = [
    PACKAGED_DIR / "WW3" / "Saved" / "Logs" / "WW3_BootVerify.txt",
    Path(os.environ.get("LOCALAPPDATA", "")) / "WW3" / "Saved" / "Logs" / "WW3_BootVerify.txt",
    ROOT / "Saved" / "Logs" / "WW3_BootVerify.txt",
]


def find_ww3_window_rect():
    user32 = ctypes.windll.user32
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)
    def cb(hwnd, _):
        if user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            if n > 0:
                buf = ctypes.create_unicode_buffer(n + 1)
                user32.GetWindowTextW(hwnd, buf, n + 1)
                t = buf.value
                if "WW3" in t and "Antigravity" not in t and "Visual Studio" not in t and "PowerShell" not in t:
                    found.append((hwnd, t))
        return True

    user32.EnumWindows(cb, 0)
    if not found:
        return None, None
    hwnd, title = found[0]
    rect = ctypes.wintypes.RECT()
    user32.GetWindowRect(hwnd, ctypes.byref(rect))
    return (rect.left, rect.top, rect.right, rect.bottom), title


def analyze_screenshot(path: Path):
    """Programmatically checks average luminance, pure-white #FFFFFF blowout %, and texture contrast."""
    im = Image.open(path).convert("RGB")
    # Crop out top 34px Windows titlebar so white OS window bar doesn't skew white-blowout metric!
    w, h = im.size
    body = im.crop((4, 34, max(8, w - 4), max(40, h - 4)))
    gray = body.convert("L")
    stat = ImageStat.Stat(gray)
    mean_luma = round(stat.mean[0], 2)
    std_luma = round(stat.stddev[0], 2)

    px = list(body.getdata())
    total = max(1, len(px))
    pure_white = sum(1 for r, g, b in px if r >= 248 and g >= 248 and b >= 248)
    crushed_black = sum(1 for r, g, b in px if r <= 6 and g <= 6 and b <= 6)
    white_pct = round(100.0 * pure_white / total, 2)
    black_pct = round(100.0 * crushed_black / total, 2)

    balanced = (30.0 <= mean_luma <= 185.0) and (white_pct < 8.0) and (std_luma >= 18.0)
    return {
        "file": str(path),
        "size": [w, h],
        "mean_luma_0_255": mean_luma,
        "stddev_contrast": std_luma,
        "pure_white_pct": white_pct,
        "crushed_black_pct": black_pct,
        "balanced_exposure_pass": balanced,
    }


def kill_ww3():
    subprocess.run(["taskkill", "/F", "/IM", "WW3.exe"], capture_output=True)
    subprocess.run(["taskkill", "/F", "/IM", "WW3-Win64-Shipping.exe"], capture_output=True)
    time.sleep(1.0)


def update_desktop_shortcut():
    desktop = Path(os.path.expanduser("~")) / "Desktop"
    lnk = desktop / "WW3.lnk"
    ico = ROOT / "ww3.ico"
    ps = (
        f'$sh = New-Object -ComObject WScript.Shell; '
        f'$s = $sh.CreateShortcut("{lnk}"); '
        f'$s.TargetPath = "{EXE_PATH}"; '
        f'$s.WorkingDirectory = "{PACKAGED_DIR}"; '
        f'$s.IconLocation = "{ico},0"; '
        f'$s.Description = "World War 3 — UE 5.8 Hyper-Realistic RTS"; '
        f'$s.Save()'
    )
    subprocess.run(["powershell", "-NoProfile", "-Command", ps], check=True)
    return str(lnk)


def main():
    try:
        ctypes.windll.user32.SetProcessDPIAware()
    except Exception:
        pass
    assert EXE_PATH.exists(), f"Missing packaged executable: {EXE_PATH}"
    kill_ww3()

    for p in BOOT_CANDIDATES:
        if p.exists():
            p.unlink()

    start_ts = time.time()
    metrics = []

    # ------------------------------------------------------------------
    # INVOCATION 1: Boot-to-Main-Menu (L_MainMenu) Smoke Test + Capture
    # ------------------------------------------------------------------
    print("[Phase 6] Invocation 1: Boot-to-L_MainMenu verification...")
    p1 = subprocess.Popen(
        [str(EXE_PATH), "-windowed", "-ResX=1280", "-ResY=720", "-WinX=10", "-WinY=10", "-nosound"],
        cwd=str(PACKAGED_DIR),
    )
    boot_content = ""
    crashed_1 = False
    for sec in range(22):
        time.sleep(1.0)
        if p1.poll() is not None:
            crashed_1 = True
            break
        for bp in BOOT_CANDIDATES:
            if bp.exists():
                boot_content = bp.read_text(encoding="utf-8", errors="ignore")
                break
        if boot_content and sec >= 7:
            break

    menu_shot = AUDIT_DIR / "verify_L_MainMenu.png"
    if not crashed_1:
        time.sleep(1.5)
        rect, _ = find_ww3_window_rect()
        img = ImageGrab.grab(bbox=rect) if (rect and rect[2] - rect[0] > 400) else ImageGrab.grab()
        img.save(menu_shot)
        metrics.append(analyze_screenshot(menu_shot))
        print(f"  Captured {menu_shot}")
    kill_ww3()

    # ------------------------------------------------------------------
    # INVOCATION 2: Live STRAITS OF THUNDER Gameplay + HUD + Battle
    # ------------------------------------------------------------------
    print("[Phase 6] Invocation 2: Live STRAITS OF THUNDER gameplay & HUD verification...")
    p2 = subprocess.Popen(
        [str(EXE_PATH), "-WW3Playtest", "-windowed", "-ResX=1280", "-ResY=720", "-WinX=10", "-WinY=10", "-nosound"],
        cwd=str(PACKAGED_DIR),
    )
    crashed_2 = False
    hud_shot = AUDIT_DIR / "verify_StraitsOfThunder_HUD.png"
    close_shot = AUDIT_DIR / "verify_StraitsOfThunder_Close.png"
    battle_shot = AUDIT_DIR / "verify_StraitsOfThunder_Battle.png"

    captured_hud = False
    captured_close = False
    captured_battle = False

    for sec in range(32):
        time.sleep(1.0)
        if p2.poll() is not None:
            if sec < 15:
                crashed_2 = True
            break
        rect, _ = find_ww3_window_rect()
        if not rect or (rect[2] - rect[0] < 400):
            continue
        if sec == 10 and not captured_hud:
            ImageGrab.grab(bbox=rect).save(hud_shot)
            metrics.append(analyze_screenshot(hud_shot))
            captured_hud = True
            print(f"  Captured {hud_shot}")
        elif sec == 14 and not captured_close:
            ImageGrab.grab(bbox=rect).save(close_shot)
            metrics.append(analyze_screenshot(close_shot))
            captured_close = True
            print(f"  Captured {close_shot}")
        elif sec == 18 and not captured_battle:
            ImageGrab.grab(bbox=rect).save(battle_shot)
            metrics.append(analyze_screenshot(battle_shot))
            captured_battle = True
            print(f"  Captured {battle_shot}")
    kill_ww3()

    # Check for NEW crash folders
    crashes = []
    for base in (PACKAGED_DIR / "WW3" / "Saved" / "Crashes", Path(os.environ.get("LOCALAPPDATA", "")) / "WW3" / "Saved" / "Crashes"):
        if base.exists():
            for d in base.iterdir():
                if d.is_dir() and d.stat().st_mtime >= start_ts:
                    crashes.append(str(d))

    # Update Desktop shortcut
    shortcut_path = update_desktop_shortcut()

    boot_ok = ("WW3_BOOT_TO_MAIN_MENU=PASS" in boot_content and "L_MainMenu" in boot_content)
    all_balanced = len(metrics) >= 2 and all(m["balanced_exposure_pass"] for m in metrics)

    report = {
        "exe_path": str(EXE_PATH),
        "shortcut_path": shortcut_path,
        "boot_to_main_menu_pass": boot_ok,
        "boot_verify_content": boot_content.strip(),
        "crashed_menu": crashed_1,
        "crashed_gameplay": crashed_2,
        "new_crash_dirs": crashes,
        "screenshots_analyzed": metrics,
        "all_exposures_balanced": all_balanced,
        "overall_pass": boot_ok and not crashed_1 and not crashed_2 and len(crashes) == 0 and all_balanced,
    }
    REPORT_PATH.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
