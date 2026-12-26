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

        // W6-003: Native audio only — WebBrowser/CEF, HTTPServer, and Slate dependencies retired
        PrivateDependencyModuleNames.AddRange(new string[]
        {
        });
    }
}
