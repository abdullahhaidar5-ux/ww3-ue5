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
            "MassCore",
            "MassEntity",
            "MassCommon",
            "Json",
            "JsonUtilities",
            "TactixCore",
            "TactixSystems"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "RenderCore",
            "RHI",
            "Niagara"
        });
    }
}
