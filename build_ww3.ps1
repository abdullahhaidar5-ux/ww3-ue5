$ErrorActionPreference = "Stop"
$Project   = "C:\WW3_Build\WW3.uproject"
$EditorCmd = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$RunUAT    = "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat"
$PyScript  = "C:\WW3_Build\import_browser_assets.py"
$PackDir   = "C:\WW3_Build\Packaged"

Write-Host "[1/4] Importing mirrored browser assets into Unreal..." -ForegroundColor Cyan
& $EditorCmd $Project -ExecutePythonScript="$PyScript" -unattended -nop4 -nosplash -NullRHI

Write-Host "[2/4] Cooking and packaging Shipping build..." -ForegroundColor Cyan
& $RunUAT BuildCookRun -project="$Project" -noP4 -platform=Win64 -clientconfig=Shipping -serverconfig=Shipping -cook -allmaps -build -stage -pak -compressed -archive -archivedirectory="$PackDir" -utf8output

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

Write-Host "[4/4] Running 15-second launch smoke test..." -ForegroundColor Cyan
Start-Process "$Desktop\WW3.lnk"
Start-Sleep -Seconds 15
$Proc = Get-Process | Where-Object { $_.Path -like "$PackDir*" }
if ($Proc) {
    Write-Host "PASS: WW3 is running (PID: $($Proc.Id))" -ForegroundColor Green
} else {
    Write-Host "FAIL: WW3 closed within 15 seconds." -ForegroundColor Red
}
