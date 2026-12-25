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
            "CommonUI",
            "CommonInput",
            "Slate",
            "SlateCore",
            "AIModule",
            "NavigationSystem",
            "MassCore",
            "MassEntity",
            "MassCommon",
            "MassMovement",
            "MassNavigation",
            "MassRepresentation",
            "MassLOD",
            "MassSimulation",
            "MassCrowd",
            "ZoneGraph",
            "Niagara",
            "WW3RTSCore",
            "WW3RTSUnits",
            "WW3RTSUI",
            "TactixCore",
            "TactixSystems"
        });
    }
}
