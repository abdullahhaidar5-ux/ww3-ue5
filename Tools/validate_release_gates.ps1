param(
    [switch]$SkipRuntime,
    [switch]$CallerHoldsEditorLock
)

$ErrorActionPreference = "Stop"
$ProjectRoot = "C:\WW3_Build"
$SourceRoot  = Join-Path $ProjectRoot "Source"
$IniPath     = Join-Path $ProjectRoot "Config\DefaultGame.ini"
$LockPath    = Join-Path $ProjectRoot ".agents\EDITOR.lock"
$EditorExe   = "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe"
$ProjectFile = Join-Path $ProjectRoot "WW3.uproject"
$TempDir     = Join-Path $ProjectRoot "Saved\ReleaseGateValidation"

$Results = New-Object System.Collections.Generic.List[object]
$Failures = 0

function Add-CheckResult {
    param(
        [string]$Category,
        [string]$Name,
        [bool]$Passed,
        [string]$Details
    )
    $Results.Add([PSCustomObject]@{
        Category = $Category
        Check    = $Name
        Status   = if ($Passed) { "PASS" } else { "FAIL" }
        Details  = $Details
    })
    if (-not $Passed) {
        $script:Failures++
    }
}

# ---------------------------------------------------------------------------
# Parse Config/DefaultGame.ini feature & map registry
# ---------------------------------------------------------------------------
$RegisteredFeatures = @{}
$RegisteredMaps     = @{}

if (-not (Test-Path $IniPath)) {
    throw "Missing DefaultGame.ini at $IniPath"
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
        if ($Line -match '^\+Features=\(Id="([^"]+)",\s*Maturity=([A-Za-z]+)\)') {
            $RegisteredFeatures[$Matches[1]] = $Matches[2]
        } elseif ($Line -match '^\+Maps=\(Id="([^"]+)",\s*Maturity=([A-Za-z]+)\)') {
            $RegisteredMaps[$Matches[1]] = $Matches[2]
        }
    }
}

# ---------------------------------------------------------------------------
# STATIC CHECK (a): No unguarded FParse::Param / FParse::Value for WW3 debug CLI flags
# ---------------------------------------------------------------------------
$SensitiveCliFlags = @(
    "WW3Dev", "WW3LegacyMaps", "WW3Mode", "WW3VerifyWave", "WW3VerifyExit",
    "WW3Playtest", "WW3StressTest", "WW3StressExit", "WW3Audit",
    "WW3Faction", "WW3Enemy", "WW3Mass500", "WW3Menu", "WW3Manifest",
    "WW3DumpVisibleMenu", "WW3SnapMenu", "WW3Channel"
)
$AllowedRawCliFiles = @("WW3BuildChannel.h", "WW3FeatureGate.cpp")
$UnguardedHits = New-Object System.Collections.Generic.List[string]

$SourceFiles = Get-ChildItem $SourceRoot -Recurse -Include *.h,*.cpp
foreach ($File in $SourceFiles) {
    if ($AllowedRawCliFiles -contains $File.Name) { continue }

    $Lines = Get-Content $File.FullName
    # Track preprocessor #if stack: each entry is @{ IsChannelGuard = [bool]; InElse = [bool] }
    $IfStack = New-Object System.Collections.Generic.Stack[object]
    $LineNo = 0
    foreach ($Line in $Lines) {
        $LineNo++
        $Trim = $Line.Trim()

        if ($Trim -match '^#\s*if\b(.*)$') {
            $Expr = $Matches[1]
            $IsGuard = ($Expr -match 'WW3_CHANNEL\s*<\s*2') -or ($Expr -match '\bWW3_ALLOW_DEBUG_CLI\b')
            $IfStack.Push([PSCustomObject]@{ IsChannelGuard = $IsGuard; InElse = $false })
            continue
        }
        if ($Trim -match '^#\s*ifdef\b' -or $Trim -match '^#\s*ifndef\b') {
            $IfStack.Push([PSCustomObject]@{ IsChannelGuard = $false; InElse = $false })
            continue
        }
        if ($Trim -match '^#\s*else\b') {
            if ($IfStack.Count -gt 0) {
                $Top = $IfStack.Pop()
                $Top.InElse = $true
                $IfStack.Push($Top)
            }
            continue
        }
        if ($Trim -match '^#\s*elif\b') {
            if ($IfStack.Count -gt 0) {
                $Top = $IfStack.Pop()
                $Top.IsChannelGuard = $false
                $Top.InElse = $false
                $IfStack.Push($Top)
            }
            continue
        }
        if ($Trim -match '^#\s*endif\b') {
            if ($IfStack.Count -gt 0) { [void]$IfStack.Pop() }
            continue
        }

        if ($Trim.StartsWith("//")) { continue }

        $InsideChannelGuard = $false
        foreach ($Frame in $IfStack.ToArray()) {
            if ($Frame.IsChannelGuard -and -not $Frame.InElse) {
                $InsideChannelGuard = $true
                break
            }
        }

        if ($Line -match 'FParse::(Param|Value)\s*\(') {
            foreach ($Flag in $SensitiveCliFlags) {
                if ($Line -match ('TEXT\(\s*"' + [regex]::Escape($Flag))) {
                    if (-not $InsideChannelGuard) {
                        $Rel = $File.FullName.Substring($SourceRoot.Length + 1)
                        $UnguardedHits.Add("${Rel}:${LineNo}: $Trim")
                    }
                    break
                }
            }
        }
    }
}

Add-CheckResult -Category "Static" -Name "No unguarded WW3 debug CLI parsing" `
    -Passed ($UnguardedHits.Count -eq 0) `
    -Details $(if ($UnguardedHits.Count -eq 0) { "0 unguarded FParse::Param/Value hits across $($SourceFiles.Count) files" } else { ($UnguardedHits -join "; ") })

# ---------------------------------------------------------------------------
# STATIC CHECK (b): Every UWW3FeatureGate::IsVisible / IsMapVisible literal exists in DefaultGame.ini
# ---------------------------------------------------------------------------
$UnknownFeatureLiterals = New-Object System.Collections.Generic.List[string]
$UnknownMapLiterals     = New-Object System.Collections.Generic.List[string]
$CheckedFeatureCalls    = 0
$CheckedMapCalls        = 0

foreach ($File in $SourceFiles) {
    $Lines = Get-Content $File.FullName
    $LineNo = 0
    foreach ($Line in $Lines) {
        $LineNo++
        $CodePart = ($Line -split '//', 2)[0]
        foreach ($M in [regex]::Matches($CodePart, 'UWW3FeatureGate::IsVisible\s*\(\s*(?:FName\s*\(\s*)?TEXT\s*\(\s*"([^"]+)"\s*\)')) {
            $Id = $M.Groups[1].Value
            $CheckedFeatureCalls++
            if (-not $RegisteredFeatures.ContainsKey($Id)) {
                $Rel = $File.FullName.Substring($SourceRoot.Length + 1)
                $UnknownFeatureLiterals.Add("${Rel}:${LineNo}: '$Id'")
            }
        }
        foreach ($M in [regex]::Matches($CodePart, 'UWW3FeatureGate::IsMapVisible\s*\(\s*(?:FName\s*\(\s*)?TEXT\s*\(\s*"([^"]+)"\s*\)')) {
            $Id = $M.Groups[1].Value
            $CheckedMapCalls++
            if (-not $RegisteredMaps.ContainsKey($Id)) {
                $Rel = $File.FullName.Substring($SourceRoot.Length + 1)
                $UnknownMapLiterals.Add("${Rel}:${LineNo}: '$Id'")
            }
        }
    }
}

$AllUnknown = @($UnknownFeatureLiterals) + @($UnknownMapLiterals)
Add-CheckResult -Category "Static" -Name "All FeatureGate literal IDs registered in DefaultGame.ini" `
    -Passed ($AllUnknown.Count -eq 0 -and $CheckedFeatureCalls -gt 0) `
    -Details $(if ($AllUnknown.Count -eq 0) { "Verified $CheckedFeatureCalls IsVisible + $CheckedMapCalls IsMapVisible literal call(s) against $($RegisteredFeatures.Count) features / $($RegisteredMaps.Count) maps" } else { "Unknown IDs: $($AllUnknown -join ', ')" })

# ---------------------------------------------------------------------------
# STATIC CHECK (c): No "coming soon" UI strings & Multiplayer stub unreachable in Release
# ---------------------------------------------------------------------------
$ComingSoonHits = New-Object System.Collections.Generic.List[string]
foreach ($File in $SourceFiles) {
    $Lines = Get-Content $File.FullName
    $LineNo = 0
    foreach ($Line in $Lines) {
        $LineNo++
        $CodePart = ($Line -split '//', 2)[0]
        if ($CodePart -match 'TEXT\s*\([^)]*coming\s+soon[^)]*\)') {
            $Rel = $File.FullName.Substring($SourceRoot.Length + 1)
            $ComingSoonHits.Add("${Rel}:${LineNo}: $($Line.Trim())")
        }
    }
}

$MpMaturity = if ($RegisteredFeatures.ContainsKey("Multiplayer")) { $RegisteredFeatures["Multiplayer"] } else { "Missing" }
$MenuCpp = Get-Content (Join-Path $SourceRoot "WW3RTSUI\Private\WW3CommonMenuWidget.cpp") -Raw
$MpGuarded = ($MenuCpp -match 'case\s+EWW3MenuScreen::Multiplayer:\s*return\s+UWW3FeatureGate::IsVisible\(TEXT\("Multiplayer"\)\);') `
    -and ($MenuCpp -match 'if\s*\(\s*!IsScreenAllowed\(CurrentScreen\)\s*\)') `
    -and ($MpMaturity -ne "Released")

Add-CheckResult -Category "Static" -Name "No 'coming soon' UI strings" `
    -Passed ($ComingSoonHits.Count -eq 0) `
    -Details $(if ($ComingSoonHits.Count -eq 0) { "0 'coming soon' TEXT() literals found" } else { ($ComingSoonHits -join "; ") })

Add-CheckResult -Category "Static" -Name "Multiplayer stub screen gated & non-Released" `
    -Passed $MpGuarded `
    -Details "DefaultGame.ini Multiplayer=$MpMaturity; IsScreenAllowed guard present=$MpGuarded"

# ---------------------------------------------------------------------------
# RUNTIME CHECKS: Boot L_MainMenu under Release / Playtest / Dev (and Release + -WW3Dev)
# ---------------------------------------------------------------------------
function Acquire-EditorLock {
    $LockDir = Split-Path -Parent $LockPath
    if (-not (Test-Path $LockDir)) { New-Item -ItemType Directory -Path $LockDir -Force | Out-Null }
    while ($true) {
        try {
            New-Item -ItemType File -Path $LockPath -ErrorAction Stop | Out-Null
            Set-Content -Path $LockPath -Value "validate_release_gates.ps1 $(Get-Date -Format o) PID=$PID"
            return
        } catch {
            if (Test-Path $LockPath) {
                $AgeMin = ((Get-Date) - (Get-Item $LockPath).LastWriteTime).TotalMinutes
                if ($AgeMin -gt 90) {
                    Write-Host "Removing stale EDITOR.lock (age $([math]::Round($AgeMin,1)) min)..." -ForegroundColor Yellow
                    Remove-Item -Force $LockPath -ErrorAction SilentlyContinue
                    continue
                }
            }
            Write-Host "Waiting 60s for EDITOR.lock..." -ForegroundColor Yellow
            Start-Sleep -Seconds 60
        }
    }
}

function Invoke-MenuDump {
    param(
        [string]$ChannelName,
        [string]$ExtraFlags = ""
    )
    if (-not (Test-Path $TempDir)) { New-Item -ItemType Directory -Path $TempDir -Force | Out-Null }
    $Tag = if ([string]::IsNullOrWhiteSpace($ExtraFlags)) { $ChannelName } else { "${ChannelName}_extra" }
    $OutJson = Join-Path $TempDir "visible_menu_${Tag}.json"
    $LogFile = Join-Path $TempDir "dump_${Tag}.log"
    if (Test-Path $OutJson) { Remove-Item -Force $OutJson }

    $ArgList = @(
        "`"$ProjectFile`"",
        "/Game/Maps/L_MainMenu",
        "-game",
        "-NullRHI",
        "-NoSound",
        "-Unattended",
        "-NoSplash",
        "-nop4",
        "-WW3Channel=$ChannelName",
        "-WW3DumpVisibleMenu=`"$OutJson`"",
        "-abslog=`"$LogFile`""
    )
    if (-not [string]::IsNullOrWhiteSpace($ExtraFlags)) {
        $ArgList += $ExtraFlags
    }

    $Proc = Start-Process -FilePath $EditorExe -ArgumentList ($ArgList -join " ") -PassThru -NoNewWindow
    $Exited = $Proc.WaitForExit(180000)
    if (-not $Exited) {
        try { $Proc.Kill() } catch {}
        throw "UnrealEditor timed out (180s) dumping visible menu for channel=$ChannelName (log: $LogFile)"
    }
    if (-not (Test-Path $OutJson)) {
        throw "Dump JSON was not written for channel=$ChannelName (exit=$($Proc.ExitCode), log: $LogFile)"
    }
    return (Get-Content $OutJson -Raw | ConvertFrom-Json)
}

function Get-AllEntryIds {
    param($Dump)
    $Set = New-Object System.Collections.Generic.HashSet[string] ([System.StringComparer]::OrdinalIgnoreCase)
    foreach ($ArrName in @("top", "play", "battleSetup", "extras", "pause", "hotkeys")) {
        $Val = $Dump.$ArrName
        if ($Val) {
            foreach ($Item in $Val) { [void]$Set.Add([string]$Item) }
        }
    }
    return $Set
}

if (-not $SkipRuntime) {
    $AcquiredLock = $false
    try {
        if (-not $CallerHoldsEditorLock) {
            Acquire-EditorLock
            $AcquiredLock = $true
        }

        $DumpRelease     = Invoke-MenuDump -ChannelName "Release"
        $DumpReleaseDev  = Invoke-MenuDump -ChannelName "Release" -ExtraFlags "-WW3Dev"
        $DumpPlaytest    = Invoke-MenuDump -ChannelName "Playtest"
        $DumpDev         = Invoke-MenuDump -ChannelName "Dev"

        # --- Release assertions ---
        $RelIds = Get-AllEntryIds $DumpRelease
        $RelMaps = @($DumpRelease.maps)
        $RelForbidden = @("Multiplayer", "Missions", "Replays", "MapEditor", "TeamSizes")
        $RelRequired  = @("Battle", "Tutorial", "TestRange", "Continue", "LoadGame", "SaveMatch", "Settings", "Extras", "Credits")
        $RelLeaked    = @($RelForbidden | Where-Object { $RelIds.Contains($_) })
        $RelMissing   = @($RelRequired  | Where-Object { -not $RelIds.Contains($_) })
        $RelExpectedMaps = @("DesertStorm", "strait", "taiwan", "dmziron", "donbas", "suwalki_gap", "khyber", "arctic", "sinai_suez_south", "dnipro", "crimea", "panama_canal", "gibraltar", "arab_salim")
        $RelForbiddenMaps = @($RegisteredMaps.Keys | Where-Object { $RegisteredMaps[$_] -ne "Released" })
        $RelMissingMaps = @($RelExpectedMaps | Where-Object { $RelMaps -notcontains $_ })
        $RelLeakedMaps  = @($RelForbiddenMaps | Where-Object { $RelMaps -contains $_ })
        $RelHasDS     = ($RelMissingMaps.Count -eq 0 -and $RelLeakedMaps.Count -eq 0)
        $RelChOk      = ($DumpRelease.effectiveChannel -eq "Release")

        Add-CheckResult -Category "Runtime" -Name "Release channel hides unfinished features" `
            -Passed ($RelChOk -and $RelLeaked.Count -eq 0) `
            -Details $(if ($RelLeaked.Count -eq 0) { "effective=$($DumpRelease.effectiveChannel); top=[$($DumpRelease.top -join ', ')]; play=[$($DumpRelease.play -join ', ')]" } else { "LEAKED: $($RelLeaked -join ', ')" })

        Add-CheckResult -Category "Runtime" -Name "Release channel exposes finished features & all 14 Released maps" `
            -Passed ($RelMissing.Count -eq 0 -and $RelHasDS) `
            -Details $(if ($RelMissing.Count -eq 0 -and $RelHasDS) { "All required features present; $($RelMaps.Count) maps=[$($RelMaps -join ', ')]" } else { "Missing=[$($RelMissing -join ', ')], MissingMaps=[$($RelMissingMaps -join ', ')], LeakedMaps=[$($RelLeakedMaps -join ', ')]" })

        # Verify -WW3Dev cannot unlock anything under Release
        $RelDevIds = Get-AllEntryIds $DumpReleaseDev
        $RelDevLeaked = @($RelForbidden + @("DevTools") | Where-Object { $RelDevIds.Contains($_) })
        Add-CheckResult -Category "Runtime" -Name "Release + -WW3Dev leaks nothing" `
            -Passed ($DumpReleaseDev.effectiveChannel -eq "Release" -and $RelDevLeaked.Count -eq 0) `
            -Details $(if ($RelDevLeaked.Count -eq 0) { "-WW3Dev ignored under Release channel" } else { "LEAKED WITH -WW3Dev: $($RelDevLeaked -join ', ')" })

        # --- Playtest assertions ---
        $PtIds = Get-AllEntryIds $DumpPlaytest
        $PtForbidden = @("Multiplayer", "Missions", "Replays", "MapEditor")
        $PtRequired  = @("TestRange", "Continue", "LoadGame", "SaveMatch")
        $PtLeaked    = @($PtForbidden | Where-Object { $PtIds.Contains($_) })
        $PtMissing   = @($PtRequired  | Where-Object { -not $PtIds.Contains($_) })
        $PtChOk      = ($DumpPlaytest.effectiveChannel -eq "Playtest")

        Add-CheckResult -Category "Runtime" -Name "Playtest channel shows TestRange & hides Dev/Hidden" `
            -Passed ($PtChOk -and $PtLeaked.Count -eq 0 -and $PtMissing.Count -eq 0) `
            -Details $(if ($PtLeaked.Count -eq 0 -and $PtMissing.Count -eq 0) { "effective=$($DumpPlaytest.effectiveChannel); top=[$($DumpPlaytest.top -join ', ')]" } else { "Leaked=[$($PtLeaked -join ', ')], Missing=[$($PtMissing -join ', ')]" })

        # --- Dev assertions ---
        $DevIds = Get-AllEntryIds $DumpDev
        $DevRequired  = @("TestRange", "Missions", "Continue", "LoadGame", "SaveMatch", "Replays", "MapEditor")
        $DevForbidden = @("Multiplayer")
        $DevMissing   = @($DevRequired  | Where-Object { -not $DevIds.Contains($_) })
        $DevLeaked    = @($DevForbidden | Where-Object { $DevIds.Contains($_) })
        $DevChOk      = ($DumpDev.effectiveChannel -eq "Dev")

        Add-CheckResult -Category "Runtime" -Name "Dev channel exposes Dev features & still hides Hidden (Multiplayer)" `
            -Passed ($DevChOk -and $DevMissing.Count -eq 0 -and $DevLeaked.Count -eq 0) `
            -Details $(if ($DevMissing.Count -eq 0 -and $DevLeaked.Count -eq 0) { "effective=$($DumpDev.effectiveChannel); top=[$($DumpDev.top -join ', ')]; play=[$($DumpDev.play -join ', ')]" } else { "Missing=[$($DevMissing -join ', ')], Leaked=[$($DevLeaked -join ', ')]" })
    } finally {
        if ($AcquiredLock -and (Test-Path $LockPath)) {
            Remove-Item -Force $LockPath -ErrorAction SilentlyContinue
        }
    }
}

Write-Host ""
Write-Host "================ WW3 RELEASE GATES VALIDATION SUMMARY ================" -ForegroundColor Cyan
$Results | Format-Table -Property Category, Status, Check, Details -AutoSize -Wrap | Out-String -Width 220 | Write-Host
Write-Host "======================================================================" -ForegroundColor Cyan

if ($Failures -gt 0) {
    Write-Host "RELEASE GATE VALIDATION FAILED ($Failures failure(s))." -ForegroundColor Red
    exit 1
} else {
    Write-Host "ALL RELEASE GATE CHECKS PASSED ($($Results.Count) / $($Results.Count))." -ForegroundColor Green
    exit 0
}
