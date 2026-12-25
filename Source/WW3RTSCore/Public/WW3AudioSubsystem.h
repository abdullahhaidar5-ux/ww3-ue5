#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3AudioSubsystem.generated.h"

class USoundBase;
class UAudioComponent;

/** Dynamic military audio subsystem:
 *  - Calm <-> Combat soundtrack switching (one shared soundtrack, NO national anthems per standing rule)
 *  - Native per-faction VO playback (Select / Move / Attack / Hero) using Content/Audio/Music/<FACTION>[_r/_s/_h]
 *  - Rate-limited punchy weapon & explosion SFX. */
UCLASS()
class WW3RTSCORE_API UWW3AudioSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void TickAudio(float DeltaSeconds);
    void ReportCombatEvent(float Intensity = 0.25f);

    void PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume = 0.72f);
    void PlayWeaponSFX(FName WeaponType, const FVector& WorldLoc, float Volume = 0.55f);
    void PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy = false, float Volume = 0.78f);

    float GetCombatIntensity() const { return CombatIntensity; }

private:
    USoundBase* LoadSoundCached(const FString& AssetPath);

    UPROPERTY() TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    TSet<FString> MissingPaths;
    UPROPERTY() TObjectPtr<UAudioComponent> MusicComponent;

    float CombatIntensity = 0.f;
    float VOCooldown = 0.f;
    float SFXBudget = 0.f;
    bool bPlayingCombatTrack = false;
};
