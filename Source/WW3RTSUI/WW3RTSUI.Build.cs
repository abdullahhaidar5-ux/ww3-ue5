using UnrealBuildTool;

public class WW3RTSUI : ModuleRules
{
    public WW3RTSUI(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "UMG",
            "Slate",
            "SlateCore",
            "WW3RTSCore",
            "WW3RTSUnits"
        });
    }
}
