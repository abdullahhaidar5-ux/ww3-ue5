using UnrealBuildTool;

public class WW3RTSUnits : ModuleRules
{
    public WW3RTSUnits(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "AnimationCore",
            "Niagara",
            "WW3RTSCore",
            "TactixCore",
            "TactixSystems"
        });
    }
}
