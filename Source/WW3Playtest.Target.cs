using UnrealBuildTool;
using System.Collections.Generic;

/// Friends-and-testers build: same modules as WW3, but compiled on the Playtest release-gate channel.
/// Build: Build.bat WW3Playtest Win64 Shipping -Project=...   Package: build_ww3.ps1 -Channel Playtest
public class WW3PlaytestTarget : TargetRules
{
    public WW3PlaytestTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.AddRange(new string[] { "WW3RTSCore", "WW3RTSUnits", "WW3RTSUI", "WW3" });

        // Release gate build channel (0=Dev, 1=Playtest, 2=Release).
        ProjectDefinitions.Add("WW3_CHANNEL=1");
    }
}
