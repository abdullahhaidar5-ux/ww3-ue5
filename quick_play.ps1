param(
    [ValidateSet("L_MainMenu", "WW3_Main")]
    [string]$Map = "L_MainMenu",
    [switch]$SkipBuild,
    [switch]$Editor,
    [switch]$Playtest,
    [switch]$TestRange,
    [int]$ResX = 1600,
    [int]$ResY = 900
)

$ErrorActionPreference = "Stop"
$Project   = Join-Path $PSScriptRoot "WW3.uproject"
$UeRoot    = if ($env:UE58_ROOT) { $env:UE58_ROOT } else { "C:\Program Files\Epic Games\UE_5.8" }
$BuildBat  = Join-Path $UeRoot "Engine\Build\BatchFiles\Build.bat"
$EditorExe = Join-Path $UeRoot "Engine\Binaries\Win64\UnrealEditor.exe"

if (-not $SkipBuild) {
    Write-Host "[1/2] Fast incremental C++ build (WW3Editor Win64 Development)..." -ForegroundColor Cyan
    & $BuildBat WW3Editor Win64 Development -Project="$Project" -WaitMutex -FromMsBuild
    if ($LASTEXITCODE -ne 0) { throw "WW3Editor build failed with exit code $LASTEXITCODE" }
}

if ($Editor) {
    Write-Host "[2/2] Opening WW3 in Unreal Editor (use Alt+P for PIE, Ctrl+Alt+F11 for Live Coding)..." -ForegroundColor Green
    Start-Process -FilePath $EditorExe -ArgumentList "`"$Project`" /Game/Maps/$Map"
    exit 0
}

$MapPath = "/Game/Maps/$Map"
$GameArgs = @("`"$Project`"", $MapPath, "-game", "-ResX=$ResX", "-ResY=$ResY", "-windowed", "-nosplash")
if ($Playtest) {
    $GameArgs = @("`"$Project`"", "/Game/Maps/WW3_Main", "-game", "-WW3Playtest", "-ResX=$ResX", "-ResY=$ResY", "-windowed", "-unattended", "-nop4", "-nosplash", "LOG=WW3_QuickPlaytest.log")
} elseif ($TestRange) {
    $GameArgs = @("`"$Project`"", "/Game/Maps/WW3_Main", "-game", "-WW3Mode=TestRange", "-ResX=$ResX", "-ResY=$ResY", "-windowed", "-nosplash")
}

Write-Host "[2/2] Launching WW3 uncooked standalone DX12 ($MapPath)..." -ForegroundColor Green
Start-Process -FilePath $EditorExe -ArgumentList ($GameArgs -join " ")
