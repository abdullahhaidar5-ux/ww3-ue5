param(
    [ValidateSet("Release", "Playtest", "Dev")]
    [string]$Channel = "Release",
    [ValidateSet("Shipping", "Development")]
    [string]$Config = "Shipping",
    [switch]$FullCook,
    [switch]$ReimportBrowserAssets,
    [switch]$SkipSmokeTest
)

$ErrorActionPreference = "Stop"
$Project   = "C:\WW3_Build\WW3.uproject"
$IniPath   = "C:\WW3_Build\Config\DefaultGame.ini"
$EditorCmd = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$RunUAT    = "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\RunUAT.bat"
$PyScript  = "C:\WW3_Build\import_browser_assets.py"
$PackDir   = "C:\WW3_Build\Packaged"

# Map Channel -> Target & default Config (unless caller explicitly passed -Config)
$TargetName = "WW3"
switch ($Channel) {
    "Release" {
        $TargetName = "WW3"
        if (-not $PSBoundParameters.ContainsKey("Config")) { $Config = "Shipping" }
    }
    "Playtest" {
        $TargetName = "WW3Playtest"
        if (-not $PSBoundParameters.ContainsKey("Config")) { $Config = "Shipping" }
    }
    "Dev" {
        $TargetName = "WW3"
        if (-not $PSBoundParameters.ContainsKey("Config")) { $Config = "Development" }
    }
}

# Parse DefaultGame.ini to build the -map= cook list from the release gate registry
$MaturityRank = @{ "Hidden" = 0; "Dev" = 1; "Playtest" = 2; "Released" = 3 }
$ChannelThreshold = @{ "Dev" = 1; "Playtest" = 2; "Release" = 3 }[$Channel]

$MapMaturities = @{}
$CuratedMaps = New-Object System.Collections.Generic.List[object]

if (-not (Test-Path $IniPath)) {
    throw "DefaultGame.ini not found at $IniPath"
}

$Section = ""
foreach ($RawLine in (Get-Content $IniPath)) {
    $Line = $RawLine.Trim()
    if ([string]::IsNullOrWhiteSpace($Line) -or $Line.StartsWith(";")) { continue }
    if ($Line -match '^\[(.+)\]$') {
        $Section = $Matches[1].Trim()
        continue
    }
    if ($Section -eq "/Script/WW3RTSCore.WW3FeatureSettings") {
        if ($Line -match '^\+Maps=\(Id="([^"]+)",\s*Maturity=([A-Za-z]+)\)') {
            $MapMaturities[$Matches[1]] = $Matches[2]
        }
    } elseif ($Section -eq "/Script/WW3RTSCore.WW3CuratedMapConfig") {
        if ($Line -match '^\+CuratedMaps=\(.*Id="([^"]+)".*LevelPath="([^"]+)"') {
            $CuratedMaps.Add([PSCustomObject]@{ Id = $Matches[1]; LevelPath = $Matches[2] })
        }
    }
}

$MapsToCook = New-Object System.Collections.Generic.List[string]
$MapsToCook.Add("/Game/Maps/L_MainMenu")
$MapsToCook.Add("/Game/Maps/WW3_Main")
$SkippedMaps = New-Object System.Collections.Generic.List[string]

foreach ($Map in $CuratedMaps) {
    $MatName = if ($MapMaturities.ContainsKey($Map.Id)) { $MapMaturities[$Map.Id] } else { "Hidden" }
    $Rank = if ($MaturityRank.ContainsKey($MatName)) { $MaturityRank[$MatName] } else { 0 }
    if ($Rank -gt 0 -and $Rank -ge $ChannelThreshold) {
        if (-not $MapsToCook.Contains($Map.LevelPath)) {
            $MapsToCook.Add($Map.LevelPath)
        }
    } else {
        $SkippedMaps.Add("$($Map.Id) ($MatName -> $($Map.LevelPath))")
    }
}

$MapArg = ($MapsToCook -join "+")
Write-Host "Channel=$Channel | Target=$TargetName | Config=$Config" -ForegroundColor Green
Write-Host "Cook maps: $MapArg" -ForegroundColor Cyan
if ($SkippedMaps.Count -gt 0) {
    Write-Host "Excluded by release gate: $($SkippedMaps -join ', ')" -ForegroundColor DarkYellow
}

# Ensure no running packaged WW3 binary locks files in Packaged/
$Running = Get-Process | Where-Object { $_.ProcessName -match "^WW3(Playtest)?($|-Win64-)" } -ErrorAction SilentlyContinue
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
    "-map=$MapArg",
    "-build",
    "-stage",
    "-pak",
    "-compressed",
    "-archive",
    "-archivedirectory=$PackDir",
    "-utf8output"
)
if ($TargetName -ne "WW3") {
    $UatArgs += "-target=$TargetName"
}
if (-not $FullCook) {
    $UatArgs += "-iterate"
    $UatArgs += "-skipbuildeditor"
    Write-Host "[2/4] Iterative cooking and packaging $Channel ($TargetName / $Config) build (fast mode; pass -FullCook for clean recook)..." -ForegroundColor Cyan
} else {
    Write-Host "[2/4] Full clean cook and packaging $Channel ($TargetName / $Config) build..." -ForegroundColor Cyan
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
