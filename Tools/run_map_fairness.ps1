param(
    [string[]]$Maps = @(),
    [int]$Ticks = 600,
    [switch]$CallerHoldsEditorLock
)

$ErrorActionPreference = "Stop"

$ProjectRoot = Split-Path -Parent $PSScriptRoot
$IniPath     = Join-Path $ProjectRoot "Config\DefaultGame.ini"
$ProjectFile = Join-Path $ProjectRoot "WW3.uproject"
$LogDir      = Join-Path $ProjectRoot "Saved\Logs"
$LockPath    = "C:\WW3_Build\.agents\EDITOR.lock"
$EditorExe   = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

if (-not (Test-Path $IniPath)) {
    throw "Missing DefaultGame.ini at $IniPath"
}
if (-not (Test-Path $ProjectFile)) {
    throw "Missing WW3.uproject at $ProjectFile"
}
if (-not (Test-Path $EditorExe)) {
    throw "Missing UnrealEditor.exe at $EditorExe"
}
if (-not (Test-Path $LogDir)) {
    New-Item -ItemType Directory -Path $LogDir -Force | Out-Null
}

function Acquire-EditorLock {
    $LockDir = Split-Path -Parent $LockPath
    if (-not (Test-Path $LockDir)) {
        New-Item -ItemType Directory -Path $LockDir -Force | Out-Null
    }
    while ($true) {
        try {
            New-Item -ItemType File -Path $LockPath -ErrorAction Stop | Out-Null
            Set-Content -Path $LockPath -Value "run_map_fairness.ps1 $(Get-Date -Format o) PID=$PID"
            return
        } catch {
            if (Test-Path $LockPath) {
                $AgeMin = ((Get-Date) - (Get-Item $LockPath).LastWriteTime).TotalMinutes
                if ($AgeMin -gt 90) {
                    Write-Host "Removing stale EDITOR.lock (age $([math]::Round($AgeMin, 1)) min)..." -ForegroundColor Yellow
                    Remove-Item -Force $LockPath -ErrorAction SilentlyContinue
                    continue
                }
            }
            Write-Host "Waiting 60s for EDITOR.lock..." -ForegroundColor Yellow
            Start-Sleep -Seconds 60
        }
    }
}

# Parse CuratedMaps from Config/DefaultGame.ini
$CuratedEntries = New-Object System.Collections.Generic.List[object]
$Section = ""
foreach ($RawLine in (Get-Content $IniPath)) {
    $Line = $RawLine.Trim()
    if ([string]::IsNullOrWhiteSpace($Line) -or $Line.StartsWith(";")) { continue }
    if ($Line -match '^\[(.+)\]$') {
        $Section = $Matches[1].Trim()
        continue
    }
    if ($Section -eq "/Script/WW3RTSCore.WW3CuratedMapConfig" -and $Line -match '^\+CuratedMaps=\((.+)\)$') {
        $Body = $Matches[1]
        $IdMatch = [regex]::Match($Body, 'Id="([^"]+)"')
        $PathMatch = [regex]::Match($Body, 'LevelPath="([^"]+)"')
        if ($IdMatch.Success -and $PathMatch.Success) {
            $CuratedEntries.Add([PSCustomObject]@{
                Id        = $IdMatch.Groups[1].Value
                LevelPath = $PathMatch.Groups[1].Value
            })
        }
    }
}

if ($CuratedEntries.Count -eq 0) {
    throw "No +CuratedMaps entries found in $IniPath"
}

$Targets = New-Object System.Collections.Generic.List[object]
if ($Maps -and $Maps.Count -gt 0) {
    foreach ($RequestedId in $Maps) {
        if ([string]::IsNullOrWhiteSpace($RequestedId)) { continue }
        $Found = $CuratedEntries | Where-Object { $_.Id -ieq $RequestedId } | Select-Object -First 1
        if ($Found) {
            $Targets.Add($Found)
        } else {
            $Targets.Add([PSCustomObject]@{
                Id        = $RequestedId
                LevelPath = "/Game/Maps/WW3_Main"
            })
        }
    }
} else {
    foreach ($Entry in $CuratedEntries) {
        $Targets.Add($Entry)
    }
}

$Results = New-Object System.Collections.Generic.List[object]
$Failures = 0
$AcquiredLock = $false

try {
    if (-not $CallerHoldsEditorLock) {
        Acquire-EditorLock
        $AcquiredLock = $true
    }

    foreach ($Entry in $Targets) {
        $MapId = $Entry.Id
        $MapArg = $Entry.LevelPath
        if ($MapArg -ne "/Game/Maps/WW3_Main") {
            $MapArg = "${MapArg}?game=/Script/WW3.WW3GameMode"
        }

        $SafeId = ($MapId -replace '[^A-Za-z0-9_\-]', '_')
        $LogFile = Join-Path $LogDir "WW3_Fairness_${SafeId}.log"
        if (Test-Path $LogFile) {
            Remove-Item -Force $LogFile -ErrorAction SilentlyContinue
        }

        $ArgList = @(
            "`"$ProjectFile`"",
            "`"$MapArg`"",
            "-game",
            "-NullRHI",
            "-NoSound",
            "-Unattended",
            "-NoSplash",
            "-nop4",
            "-WW3Channel=Playtest",
            "-WW3FairnessMap=$MapId",
            "-WW3FairnessTicks=$Ticks",
            "-WW3VerifyExit",
            "-abslog=`"$LogFile`""
        )

        Write-Host "Running fairness check for '$MapId' ($($Entry.LevelPath), ticks=$Ticks)..." -ForegroundColor Cyan
        $Proc = Start-Process -FilePath $EditorExe -ArgumentList ($ArgList -join " ") -PassThru -NoNewWindow
        $Exited = $Proc.WaitForExit(180000)
        if (-not $Exited) {
            try { $Proc.Kill() } catch {}
            $Failures++
            $Results.Add([PSCustomObject]@{
                MapId  = $MapId
                Status = "TIMEOUT"
                HQs    = "-"
                Path   = "-"
                Towns  = "-"
                SymPct = "-"
                Inc0   = "-"
                Inc1   = "-"
            })
            continue
        }

        $Status = "FAIL"
        $HQs    = "-"
        $Path   = "-"
        $Towns  = "-"
        $SymPct = "-"
        $Inc0   = "-"
        $Inc1   = "-"

        if (Test-Path $LogFile) {
            $MatchLine = Select-String -Path $LogFile -Pattern 'WW3_MAP_FAIRNESS=' | Select-Object -Last 1
            if ($MatchLine) {
                $M = [regex]::Match(
                    $MatchLine.Line,
                    'WW3_MAP_FAIRNESS=(PASS|FAIL)\s+Map=\S+\s+HQs=(\d+)\s+Path=(\d+)\s+Towns=(\d+)\s+SymPct=([0-9.\-]+)\s+Inc0=([0-9.\-]+)\s+Inc1=([0-9.\-]+)'
                )
                if ($M.Success) {
                    $Status = $M.Groups[1].Value
                    $HQs    = $M.Groups[2].Value
                    $Path   = $M.Groups[3].Value
                    $Towns  = $M.Groups[4].Value
                    $SymPct = $M.Groups[5].Value
                    $Inc0   = $M.Groups[6].Value
                    $Inc1   = $M.Groups[7].Value
                }
            }
        }

        if ($Status -ne "PASS") {
            $Failures++
        }

        $Results.Add([PSCustomObject]@{
            MapId  = $MapId
            Status = $Status
            HQs    = $HQs
            Path   = $Path
            Towns  = $Towns
            SymPct = $SymPct
            Inc0   = $Inc0
            Inc1   = $Inc1
        })
    }
} finally {
    if ($AcquiredLock -and (Test-Path $LockPath)) {
        Remove-Item -Force $LockPath -ErrorAction SilentlyContinue
    }
}

Write-Host ""
Write-Host "======================= WW3 MAP FAIRNESS SUMMARY =======================" -ForegroundColor Cyan
$Results | Format-Table -Property MapId, Status, HQs, Path, Towns, SymPct, Inc0, Inc1 -AutoSize | Out-String -Width 160 | Write-Host
Write-Host "========================================================================" -ForegroundColor Cyan

if ($Failures -gt 0) {
    Write-Host "MAP FAIRNESS GATE FAILED ($Failures failure(s) out of $($Results.Count))." -ForegroundColor Red
    exit 1
} else {
    Write-Host "ALL MAP FAIRNESS CHECKS PASSED ($($Results.Count) / $($Results.Count))." -ForegroundColor Green
    exit 0
}
