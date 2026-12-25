using UnrealBuildTool;

public class WW3 : ModuleRules
{
    public WW3(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "EnhancedInput",
            "Json",
            "JsonUtilities",
            "UMG",
            "Slate",
            "SlateCore",
            "AIModule",
            "Niagara",
            "WW3RTSCore",
            "WW3RTSUnits",
            "WW3RTSUI",
            "TactixCore",
            "TactixSystems"
        });
    }
}
