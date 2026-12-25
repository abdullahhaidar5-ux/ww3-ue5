#include "WW3AudioSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Sound/SoundBase.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"

void UWW3AudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    CombatIntensity = 0.f;
    VOCooldown = 0.f;
    SFXBudget = 0.f;
}

void UWW3AudioSubsystem::Deinitialize()
{
    if (MusicComponent)
    {
        MusicComponent->Stop();
        MusicComponent = nullptr;
    }
    SoundCache.Empty();
    MissingPaths.Empty();
    Super::Deinitialize();
}

USoundBase* UWW3AudioSubsystem::LoadSoundCached(const FString& AssetPath)
{
    if (AssetPath.IsEmpty() || MissingPaths.Contains(AssetPath)) return nullptr;
    if (TObjectPtr<USoundBase>* Found = SoundCache.Find(AssetPath)) return Found->Get();

    USoundBase* S = LoadObject<USoundBase>(nullptr, *AssetPath);
    if (!S)
    {
        // Try appending .AssetName
        int32 Slash = INDEX_NONE;
        if (AssetPath.FindLastChar('/', Slash))
        {
            const FString ObjPath = AssetPath + TEXT(".") + AssetPath.Mid(Slash + 1);
            S = LoadObject<USoundBase>(nullptr, *ObjPath);
        }
    }
    if (S)
    {
        SoundCache.Add(AssetPath, S);
        return S;
    }
    MissingPaths.Add(AssetPath);
    return nullptr;
}

void UWW3AudioSubsystem::TickAudio(float DeltaSeconds)
{
    CombatIntensity = FMath::Max(0.f, CombatIntensity - DeltaSeconds * 0.08f);
    VOCooldown = FMath::Max(0.f, VOCooldown - DeltaSeconds);
    SFXBudget = FMath::Max(0.f, SFXBudget - DeltaSeconds);

    // Calm <-> Combat shared soundtrack switching (no anthems)
    const bool bWantCombat = (CombatIntensity >= 0.35f);
    if (!MusicComponent || !MusicComponent->IsPlaying() || bWantCombat != bPlayingCombatTrack)
    {
        if (UWorld* W = GetWorld())
        {
            const TArray<FString> CombatCandidates = {
                TEXT("/Game/Audio/Music/battle_1"), TEXT("/Game/Audio/Music/combat_1"),
                TEXT("/Game/Audio/Music/mideast"), TEXT("/Game/Audio/Music/theme_combat")
            };
            const TArray<FString> CalmCandidates = {
                TEXT("/Game/Audio/Music/calm_1"), TEXT("/Game/Audio/Music/ambient_1"),
                TEXT("/Game/Audio/Music/menu")
            };
            const TArray<FString>& List = bWantCombat ? CombatCandidates : CalmCandidates;
            for (const FString& P : List)
            {
                if (USoundBase* Track = LoadSoundCached(P))
                {
                    if (MusicComponent) MusicComponent->FadeOut(1.2f, 0.f);
                    MusicComponent = UGameplayStatics::SpawnSound2D(W, Track, 0.24f, 1.f, 0.f);
                    bPlayingCombatTrack = bWantCombat;
                    break;
                }
            }
        }
    }
}

void UWW3AudioSubsystem::ReportCombatEvent(float Intensity)
{
    CombatIntensity = FMath::Clamp(CombatIntensity + Intensity, 0.f, 1.f);
}

void UWW3AudioSubsystem::PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume)
{
    if (VOCooldown > 0.f) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const FString FK = FactionKey.ToString().ToUpper();
    FString Suffix;
    if (VoiceKind == TEXT("hero"))       Suffix = TEXT("_h");
    else if (VoiceKind == TEXT("reply")) Suffix = TEXT("_r");
    else if (VoiceKind == TEXT("select")) Suffix = TEXT("_s");

    const FString Primary = FString::Printf(TEXT("/Game/Audio/Music/%s%s"), *FK, *Suffix);
    USoundBase* Cue = LoadSoundCached(Primary);
    if (!Cue && !Suffix.IsEmpty())
    {
        Cue = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *FK));
    }
    if (Cue)
    {
        UGameplayStatics::PlaySound2D(W, Cue, Volume);
        VOCooldown = 2.4f;
    }
}

void UWW3AudioSubsystem::PlayWeaponSFX(FName WeaponType, const FVector& WorldLoc, float Volume)
{
    if (SFXBudget > 0.f) return;
    UWorld* W = GetWorld();
    if (!W) return;

    FString Key = TEXT("rifle");
    if (WeaponType == TEXT("shell") || WeaponType == TEXT("cannon")) Key = TEXT("tank");
    else if (WeaponType == TEXT("rocket") || WeaponType == TEXT("atgm")) Key = TEXT("missile");
    else if (WeaponType == TEXT("arty")) Key = TEXT("arty");
    else if (WeaponType == TEXT("mg") || WeaponType == TEXT("autocannon")) Key = TEXT("mg");

    if (USoundBase* Cue = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *Key)))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Volume, FMath::FRandRange(0.92f, 1.08f));
        SFXBudget = 0.08f;
    }
}

void UWW3AudioSubsystem::PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy, float Volume)
{
    if (SFXBudget > 0.04f) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const FString Key = bHeavy ? TEXT("boom_heavy") : TEXT("boom");
    USoundBase* Cue = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *Key));
    if (!Cue) Cue = LoadSoundCached(TEXT("/Game/Audio/Music/arty"));
    if (Cue)
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Volume, FMath::FRandRange(0.88f, 1.08f));
        SFXBudget = 0.12f;
    }
}
