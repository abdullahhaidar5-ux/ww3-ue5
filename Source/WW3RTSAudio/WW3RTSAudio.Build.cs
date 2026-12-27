using UnrealBuildTool;

public class WW3RTSAudio : ModuleRules
{
    public WW3RTSAudio(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicDependencyModuleNames.AddRange(new string[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "AudioMixer",
            "Json",
            "JsonUtilities",
            "WW3RTSCore"
        });

        PrivateDependencyModuleNames.AddRange(new string[]
        {
            "Slate",
            "SlateCore",
            "InputCore",
            "WebBrowser",
            "HTTPServer"
        });
    }
}
