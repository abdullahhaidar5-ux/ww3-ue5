using UnrealBuildTool;
using System.Collections.Generic;

public class WW3Target : TargetRules
{
    public WW3Target(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.AddRange(new string[] { "WW3RTSCore", "WW3RTSUnits", "WW3RTSUI", "WW3" });

        // Release gate build channel (0=Dev, 1=Playtest, 2=Release). Shipping exes are Release; every other config is Dev.
        // ProjectDefinitions only applies to project modules, so it works with the installed (launcher) engine.
        ProjectDefinitions.Add(Target.Configuration == UnrealTargetConfiguration.Shipping ? "WW3_CHANNEL=2" : "WW3_CHANNEL=0");
    }
}
