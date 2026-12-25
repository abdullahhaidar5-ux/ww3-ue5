using UnrealBuildTool;

public class WW3RTSCore : ModuleRules
{
    public WW3RTSCore(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore",
            "EnhancedInput",
            "AIModule",
            "Json",
            "JsonUtilities",
            "Niagara",
            "TactixCore",
            "TactixSystems",
            "TactixUE"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "RenderCore",
            "RHI"
        });
    }
}
