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
            "MassCore",
            "MassEntity",
            "MassCommon",
            "WW3RTSCore",
            "WW3RTSAudio",
            "WW3RTSUnits",
            "WW3RTSUI",
            "TactixCore",
            "TactixSystems"
        });
    }
}
