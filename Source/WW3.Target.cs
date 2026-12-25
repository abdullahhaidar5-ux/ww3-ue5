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
    }
}
