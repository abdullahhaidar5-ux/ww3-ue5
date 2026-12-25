#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3AudioSubsystem.generated.h"

class USoundBase;
class UAudioComponent;

UENUM(BlueprintType)
enum class EWW3MusicMood : uint8
{
    None,
    Menu,
    Calm,
    Combat,
    Victory,
    Defeat
};

/** Company of Heroes 3-grade Dynamic Military Audio Subsystem:
 *  - Multi-mood orchestral soundtrack (Menu / Calm / Combat / Victory / Defeat) with hysteresis & smooth crossfades
 *  - Layered ambient soundscape (desert wind, distant combat rumble scaled by battle intensity, weather rain)
 *  - 23 real sliced firearm/cannon/rocket/explosion SFX variations with 3D spatial attenuation
 *  - Exact time-sliced native 23-nation unit VO, battlefield callouts, and commander radio announcements
 *  - Crisp tactical UI/order/capture/alert sound cues & live volume mixer. */
UCLASS()
class WW3RTSCORE_API UWW3AudioSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void TickAudio(float DeltaSeconds, bool bInMainMenu = false, int32 MatchOutcome = 0, bool bIsRaining = false);
    void ReportCombatEvent(float Intensity = 0.25f);

    /** VoiceKind: "select", "move", "attack", "ready", "base_attack", "underfire", "lost", "build_ready",
     *  "hero", "hsel", "hmove", "hatk", "hab", "town_taken", "town_lost", "msl", "contact", "tank", "manDown". */
    void PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume = 0.85f);
    void PlayWeaponSFX(FName WeaponType, const FVector& WorldLoc, float Volume = 0.65f);
    void PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy = false, float Volume = 0.85f);
    void PlayUISFX(FName CueName, float Volume = 0.70f);
    void PlayEnginePulse(FName VehicleKind, const FVector& WorldLoc, float Volume = 0.32f);

    float GetCombatIntensity() const { return CombatIntensity; }
    FString GetDiagnosticSummary() const;

    // Live audio mixer (exposed to CoH3 Settings menu)
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float MasterVolume = 0.88f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float MusicVolume = 0.42f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float SFXVolume = 0.85f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float VOVolume = 0.90f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float AmbienceVolume = 0.36f;

    void ApplyMixVolumes();

private:
    struct FVoiceSpan
    {
        float StartSec = 0.f;
        float DurationSec = 1.5f;
    };

    struct FVoiceSheetData
    {
        TArray<TArray<FVoiceSpan>> LineGroups;      // <FK>.json "l" [0..7]
        TMap<FName, TArray<FVoiceSpan>> NamedSpans; // <FK>_s.json / <FK>_h.json
        bool bLoaded = false;
    };

    USoundBase* LoadSoundCached(const FString& AssetPath);
    const FVoiceSheetData* GetOrLoadVoiceSheet(const FString& SheetKey);
    void StartSlicedVO(const FString& SoundAssetPath, float StartSec, float DurationSec, float Volume);
    void UpdateMusic(float DeltaSeconds, EWW3MusicMood DesiredMood);
    void UpdateAmbience(float DeltaSeconds, bool bInMainMenu, bool bIsRaining);

    UPROPERTY() TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    TSet<FString> MissingPaths;
    TMap<FString, FVoiceSheetData> VoiceSheets;

    UPROPERTY() TObjectPtr<UAudioComponent> MusicComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> WindComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> RumbleComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> RainComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> ActiveVOComponent;

    EWW3MusicMood CurrentMood = EWW3MusicMood::None;
    int32 LastTrackIdx = -1;
    float CombatIntensity = 0.f;
    float VOCooldown = 0.f;
    float ActiveVORemaining = 0.f;
    float RifleSFXCooldown = 0.f;
    float HeavySFXCooldown = 0.f;
    float BoomSFXCooldown = 0.f;
    float EngineCooldown = 0.f;
};
