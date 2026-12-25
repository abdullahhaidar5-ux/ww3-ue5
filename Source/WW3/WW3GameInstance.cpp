#include "WW3GameInstance.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/Engine.h"

void UWW3GameInstance::ResetMatchConfig()
{
    PendingMatch = FWW3PendingMatchConfig();
}

void UWW3GameInstance::ApplyGraphicsSettings(int32 Quality, bool bShadows, bool bWeather, bool bVSync)
{
    QualityPreset = FMath::Clamp(Quality, 0, 3);
    bShadowsEnabled = bShadows;
    bWeatherFxEnabled = bWeather;
    bVSyncEnabled = bVSync;

    if (UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
    {
        Settings->SetOverallScalabilityLevel(QualityPreset);
        Settings->SetShadowQuality(bShadowsEnabled ? QualityPreset : 0);
        Settings->SetVisualEffectQuality(bWeatherFxEnabled ? QualityPreset : 0);
        Settings->SetVSyncEnabled(bVSyncEnabled);
        Settings->ApplySettings(false);
    }
}
