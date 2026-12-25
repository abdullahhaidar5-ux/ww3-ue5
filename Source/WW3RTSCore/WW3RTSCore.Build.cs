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
            "StructUtils",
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
            "RHI",
            "Slate",
            "SlateCore",
            "WebBrowser",
            "HTTPServer"
        });
    }
}
