param(
    [ValidateSet("Shipping", "Development")]
    [string]$Config = "Shipping",
    [switch]$FullCook,
    [switch]$ReimportBrowserAssets,
    [switch]$SkipSmokeTest
)

$ErrorActionPreference = "Stop"
$Project   = "C:\WW3_Build\WW3.uproject"
$EditorCmd = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$RunUAT    = "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat"
$PyScript  = "C:\WW3_Build\import_browser_assets.py"
$PackDir   = "C:\WW3_Build\Packaged"

# Ensure no running packaged WW3 binary locks files in Packaged/
$Running = Get-Process | Where-Object { $_.ProcessName -match "^WW3($|-Win64-)" } -ErrorAction SilentlyContinue
if ($Running) {
    Write-Host "Closing running WW3 instance(s) before packaging..." -ForegroundColor Yellow
    $Running | Stop-Process -Force
    Start-Sleep -Seconds 1
}

if ($ReimportBrowserAssets) {
    Write-Host "[1/4] Re-importing browser assets into Unreal (opt-in)..." -ForegroundColor Cyan
    & $EditorCmd $Project -ExecutePythonScript="$PyScript" -unattended -nop4 -nosplash -NullRHI
    if ($LASTEXITCODE -ne 0) { throw "Asset import failed ($LASTEXITCODE)" }
} else {
    Write-Host "[1/4] Skipping legacy browser re-import (assets already upgraded; pass -ReimportBrowserAssets to force)." -ForegroundColor DarkGray
}

$UatArgs = @(
    "BuildCookRun",
    "-project=$Project",
    "-noP4",
    "-platform=Win64",
    "-clientconfig=$Config",
    "-serverconfig=$Config",
    "-cook",
    "-map=/Game/Maps/L_MainMenu+/Game/Maps/WW3_Main+/Game/Maps/Slice/L_DesertStorm",
    "-build",
    "-stage",
    "-pak",
    "-compressed",
    "-archive",
    "-archivedirectory=$PackDir",
    "-utf8output"
)
if (-not $FullCook) {
    $UatArgs += "-iterate"
    $UatArgs += "-skipbuildeditor"
    Write-Host "[2/4] Iterative cooking and packaging $Config build (fast mode; pass -FullCook for clean recook)..." -ForegroundColor Cyan
} else {
    Write-Host "[2/4] Full clean cook and packaging $Config build..." -ForegroundColor Cyan
}

& $RunUAT @UatArgs
if ($LASTEXITCODE -ne 0) { throw "RunUAT BuildCookRun failed with exit code $LASTEXITCODE" }

Write-Host "[3/4] Updating Desktop shortcut..." -ForegroundColor Cyan
$Desktop = [Environment]::GetFolderPath("Desktop")
$Exe = (Get-ChildItem $PackDir -Filter "*.exe" -Recurse | Where-Object { $_.Name -notmatch "CrashReportClient|UnrealCEFSubProcess|UEPrereqSetup" } | Select-Object -First 1).FullName
if (-not $Exe) { throw "No packaged .exe found in $PackDir" }

$Shell = New-Object -ComObject WScript.Shell
$Lnk   = $Shell.CreateShortcut("$Desktop\WW3.lnk")
$Lnk.TargetPath = $Exe
$Lnk.WorkingDirectory = [System.IO.Path]::GetDirectoryName($Exe)
$Lnk.Save()
Write-Host "Shortcut updated: $Desktop\WW3.lnk -> $Exe" -ForegroundColor Green

if (-not $SkipSmokeTest) {
    Write-Host "[4/4] Running 15-second launch smoke test..." -ForegroundColor Cyan
    Start-Process "$Desktop\WW3.lnk"
    Start-Sleep -Seconds 15
    $Proc = Get-Process | Where-Object { $_.Path -like "$PackDir*" }
    if ($Proc) {
        Write-Host "PASS: WW3 is running (PID: $($Proc.Id))" -ForegroundColor Green
    } else {
        Write-Host "FAIL: WW3 closed within 15 seconds." -ForegroundColor Red
        exit 1
    }
}
