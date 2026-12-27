using UnrealBuildTool;
using System.Collections.Generic;

public class WW3EditorTarget : TargetRules
{
    public WW3EditorTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Editor;
        DefaultBuildSettings = BuildSettingsVersion.Latest;
        IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
        ExtraModuleNames.AddRange(new string[] { "WW3RTSCore", "WW3RTSUnits", "WW3RTSUI", "WW3" });

        // Release gate build channel (0=Dev). Use -WW3Channel=Playtest|Release to simulate stricter channels at runtime.
        ProjectDefinitions.Add("WW3_CHANNEL=0");
    }
}
