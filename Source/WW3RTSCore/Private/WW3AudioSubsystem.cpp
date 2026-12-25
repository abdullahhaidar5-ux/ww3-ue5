#include "WW3AudioSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundAttenuation.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UWW3AudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    CombatIntensity = 0.f;
    VOCooldown = 0.f;
    ActiveVORemaining = 0.f;
    RifleSFXCooldown = 0.f;
    HeavySFXCooldown = 0.f;
    BoomSFXCooldown = 0.f;
    EngineCooldown = 0.f;
    CurrentMood = EWW3MusicMood::None;
    LastTrackIdx = -1;
}

void UWW3AudioSubsystem::Deinitialize()
{
    auto StopComp = [](TObjectPtr<UAudioComponent>& Comp)
    {
        if (Comp)
        {
            Comp->Stop();
            Comp = nullptr;
        }
    };
    StopComp(MusicComponent);
    StopComp(WindComponent);
    StopComp(RumbleComponent);
    StopComp(RainComponent);
    StopComp(ActiveVOComponent);

    SoundCache.Empty();
    MissingPaths.Empty();
    VoiceSheets.Empty();
    Super::Deinitialize();
}

USoundBase* UWW3AudioSubsystem::LoadSoundCached(const FString& AssetPath)
{
    if (AssetPath.IsEmpty() || MissingPaths.Contains(AssetPath)) return nullptr;
    if (TObjectPtr<USoundBase>* Found = SoundCache.Find(AssetPath)) return Found->Get();

    USoundBase* S = LoadObject<USoundBase>(nullptr, *AssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    if (!S)
    {
        int32 Slash = INDEX_NONE;
        if (AssetPath.FindLastChar('/', Slash))
        {
            const FString ObjPath = AssetPath + TEXT(".") + AssetPath.Mid(Slash + 1);
            S = LoadObject<USoundBase>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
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

const UWW3AudioSubsystem::FVoiceSheetData* UWW3AudioSubsystem::GetOrLoadVoiceSheet(const FString& SheetKey)
{
    if (FVoiceSheetData* Existing = VoiceSheets.Find(SheetKey))
    {
        return Existing->bLoaded ? Existing : nullptr;
    }

    FVoiceSheetData Data;
    const FString FilePath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/VoiceMaps"), SheetKey + TEXT(".json"));
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *FilePath))
    {
        VoiceSheets.Add(SheetKey, Data);
        return nullptr;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        VoiceSheets.Add(SheetKey, Data);
        return nullptr;
    }

    auto ParseSpanList = [](const TArray<TSharedPtr<FJsonValue>>& Arr, TArray<FVoiceSpan>& Out)
    {
        for (const TSharedPtr<FJsonValue>& V : Arr)
        {
            if (V->Type == EJson::Array)
            {
                const TArray<TSharedPtr<FJsonValue>>& Pair = V->AsArray();
                if (Pair.Num() >= 2 && Pair[0]->Type == EJson::Number && Pair[1]->Type == EJson::Number)
                {
                    FVoiceSpan Sp;
                    Sp.StartSec = (float)Pair[0]->AsNumber();
                    Sp.DurationSec = FMath::Clamp((float)Pair[1]->AsNumber(), 0.25f, 5.5f);
                    Out.Add(Sp);
                }
            }
        }
    };

    // Format A: <FK>.json has "l": [ [ [start,dur], ... ], ... ] (8 groups)
    const TArray<TSharedPtr<FJsonValue>>* LArr = nullptr;
    if (Root->TryGetArrayField(TEXT("l"), LArr) && LArr)
    {
        Data.LineGroups.SetNum(LArr->Num());
        for (int32 i = 0; i < LArr->Num(); ++i)
        {
            if ((*LArr)[i]->Type == EJson::Array)
            {
                ParseSpanList((*LArr)[i]->AsArray(), Data.LineGroups[i]);
            }
        }
        Data.bLoaded = true;
    }
    else
    {
        // Format B: <FK>_s.json / <FK>_h.json has { "key": [ [spans...], [spans...], [spans...] ] }
        for (const auto& KV : Root->Values)
        {
            if (KV.Value->Type != EJson::Array) continue;
            TArray<FVoiceSpan> Collected;
            for (const TSharedPtr<FJsonValue>& Sub : KV.Value->AsArray())
            {
                if (Sub->Type == EJson::Array)
                {
                    ParseSpanList(Sub->AsArray(), Collected);
                }
            }
            if (Collected.Num() > 0)
            {
                Data.NamedSpans.Add(FName(*KV.Key), MoveTemp(Collected));
            }
        }
        Data.bLoaded = Data.NamedSpans.Num() > 0;
    }

    FVoiceSheetData& Stored = VoiceSheets.Add(SheetKey, MoveTemp(Data));
    return Stored.bLoaded ? &Stored : nullptr;
}

void UWW3AudioSubsystem::ApplyMixVolumes()
{
    const float MusicGain = FMath::Clamp(MasterVolume * MusicVolume, 0.f, 1.f);
    if (MusicComponent && MusicComponent->IsPlaying())
    {
        MusicComponent->SetVolumeMultiplier(FMath::Max(0.001f, MusicGain));
    }
    const float AmbGain = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f);
    if (WindComponent && WindComponent->IsPlaying())
    {
        WindComponent->SetVolumeMultiplier(FMath::Max(0.001f, AmbGain * 0.65f));
    }
}

void UWW3AudioSubsystem::UpdateMusic(float DeltaSeconds, EWW3MusicMood DesiredMood)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const bool bNeedSwitch = (DesiredMood != CurrentMood) || !MusicComponent || !MusicComponent->IsPlaying();
    if (!bNeedSwitch) return;

    TArray<FString> Candidates;
    switch (DesiredMood)
    {
        case EWW3MusicMood::Menu:
            Candidates = { TEXT("/Game/Audio/Music/menu-02"), TEXT("/Game/Audio/Music/menu-04") };
            break;
        case EWW3MusicMood::Combat:
            Candidates = {
                TEXT("/Game/Audio/Music/combat-01"), TEXT("/Game/Audio/Music/combat-02"),
                TEXT("/Game/Audio/Music/combat-05"), TEXT("/Game/Audio/Music/combat-06"),
                TEXT("/Game/Audio/Music/combat-09"), TEXT("/Game/Audio/Music/combat-11")
            };
            break;
        case EWW3MusicMood::Victory:
            Candidates = { TEXT("/Game/Audio/Music/victory-01") };
            break;
        case EWW3MusicMood::Defeat:
            Candidates = { TEXT("/Game/Audio/Music/defeat-02") };
            break;
        case EWW3MusicMood::Calm:
        default:
            Candidates = {
                TEXT("/Game/Audio/Music/calm-01"), TEXT("/Game/Audio/Music/calm-02"),
                TEXT("/Game/Audio/Music/calm-03"), TEXT("/Game/Audio/Music/calm-05")
            };
            break;
    }
    if (Candidates.Num() == 0) return;

    int32 Pick = FMath::RandRange(0, Candidates.Num() - 1);
    if (Candidates.Num() > 1 && Pick == LastTrackIdx)
    {
        Pick = (Pick + 1) % Candidates.Num();
    }

    for (int32 Attempt = 0; Attempt < Candidates.Num(); ++Attempt)
    {
        const int32 Idx = (Pick + Attempt) % Candidates.Num();
        if (USoundBase* Track = LoadSoundCached(Candidates[Idx]))
        {
            if (MusicComponent && MusicComponent->IsPlaying())
            {
                MusicComponent->FadeOut(1.5f, 0.f);
            }
            const float TargetVol = FMath::Max(0.01f, MasterVolume * MusicVolume);
            MusicComponent = UGameplayStatics::SpawnSound2D(W, Track, TargetVol, 1.f, 0.f, nullptr, false, false);
            if (MusicComponent)
            {
                MusicComponent->FadeIn(1.2f, TargetVol);
            }
            CurrentMood = DesiredMood;
            LastTrackIdx = Idx;
            return;
        }
    }
}

void UWW3AudioSubsystem::UpdateAmbience(float DeltaSeconds, bool bInMainMenu, bool bIsRaining)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const float BaseAmb = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f) * (bInMainMenu ? 0.45f : 1.f);

    // 1. Desert battlefield wind loop
    if (!WindComponent || !WindComponent->IsPlaying())
    {
        if (USoundBase* Wind = LoadSoundCached(TEXT("/Game/Audio/Music/wind")))
        {
            WindComponent = UGameplayStatics::SpawnSound2D(W, Wind, FMath::Max(0.01f, BaseAmb * 0.55f), 1.f, 0.f, nullptr, false, false);
        }
    }
    else
    {
        WindComponent->SetVolumeMultiplier(FMath::Max(0.005f, BaseAmb * 0.55f));
    }

    // 2. Distant war rumble (scales up smoothly with battle intensity!)
    const float RumbleVol = BaseAmb * FMath::Lerp(0.18f, 0.95f, CombatIntensity);
    if (!RumbleComponent || !RumbleComponent->IsPlaying())
    {
        if (USoundBase* Rmb = LoadSoundCached(TEXT("/Game/Audio/Music/rumble")))
        {
            RumbleComponent = UGameplayStatics::SpawnSound2D(W, Rmb, FMath::Max(0.005f, RumbleVol), 1.f, 0.f, nullptr, false, false);
        }
    }
    else
    {
        RumbleComponent->SetVolumeMultiplier(FMath::Max(0.005f, RumbleVol));
    }

    // 3. Weather rain ambience
    if (bIsRaining && !bInMainMenu)
    {
        if (!RainComponent || !RainComponent->IsPlaying())
        {
            if (USoundBase* Rain = LoadSoundCached(TEXT("/Game/Audio/Music/rain")))
            {
                RainComponent = UGameplayStatics::SpawnSound2D(W, Rain, FMath::Max(0.01f, BaseAmb * 0.85f), 1.f, 0.f, nullptr, false, false);
            }
        }
    }
    else if (RainComponent && RainComponent->IsPlaying())
    {
        RainComponent->FadeOut(1.5f, 0.f);
        RainComponent = nullptr;
    }
}

void UWW3AudioSubsystem::TickAudio(float DeltaSeconds, bool bInMainMenu, int32 MatchOutcome, bool bIsRaining)
{
    CombatIntensity = FMath::Max(0.f, CombatIntensity - DeltaSeconds * 0.055f);
    VOCooldown = FMath::Max(0.f, VOCooldown - DeltaSeconds);
    RifleSFXCooldown = FMath::Max(0.f, RifleSFXCooldown - DeltaSeconds);
    HeavySFXCooldown = FMath::Max(0.f, HeavySFXCooldown - DeltaSeconds);
    BoomSFXCooldown = FMath::Max(0.f, BoomSFXCooldown - DeltaSeconds);
    EngineCooldown = FMath::Max(0.f, EngineCooldown - DeltaSeconds);

    // Precision cut-off for time-sliced voice sheet playback (prevents bleed into next line!)
    if (ActiveVORemaining > 0.f)
    {
        ActiveVORemaining -= DeltaSeconds;
        if (ActiveVORemaining <= 0.f && ActiveVOComponent)
        {
            ActiveVOComponent->FadeOut(0.04f, 0.f);
            ActiveVOComponent = nullptr;
        }
    }

    // Determine desired music mood with hysteresis so combat music sustains nicely
    EWW3MusicMood Desired = CurrentMood;
    if (MatchOutcome > 0)       Desired = EWW3MusicMood::Victory;
    else if (MatchOutcome < 0)  Desired = EWW3MusicMood::Defeat;
    else if (bInMainMenu)       Desired = EWW3MusicMood::Menu;
    else
    {
        if (CurrentMood == EWW3MusicMood::Combat)
            Desired = (CombatIntensity < 0.12f) ? EWW3MusicMood::Calm : EWW3MusicMood::Combat;
        else
            Desired = (CombatIntensity >= 0.30f) ? EWW3MusicMood::Combat : EWW3MusicMood::Calm;
    }

    UpdateMusic(DeltaSeconds, Desired);
    UpdateAmbience(DeltaSeconds, bInMainMenu, bIsRaining);
}

void UWW3AudioSubsystem::ReportCombatEvent(float Intensity)
{
    CombatIntensity = FMath::Clamp(CombatIntensity + Intensity, 0.f, 1.f);
}

void UWW3AudioSubsystem::StartSlicedVO(const FString& SoundAssetPath, float StartSec, float DurationSec, float Volume)
{
    UWorld* W = GetWorld();
    if (!W) return;
    USoundBase* Cue = LoadSoundCached(SoundAssetPath);
    if (!Cue) return;

    if (ActiveVOComponent && ActiveVOComponent->IsPlaying())
    {
        ActiveVOComponent->Stop();
    }
    const float FinalVol = FMath::Clamp(Volume * MasterVolume * VOVolume, 0.f, 1.5f);
    if (FinalVol <= 0.005f) return;

    ActiveVOComponent = UGameplayStatics::SpawnSound2D(W, Cue, FinalVol, 1.f, StartSec, nullptr, false, false);
    if (ActiveVOComponent)
    {
        ActiveVORemaining = FMath::Clamp(DurationSec, 0.3f, 4.5f);
    }
}

void UWW3AudioSubsystem::PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume)
{
    const bool bUrgent = (VoiceKind == TEXT("base_attack") || VoiceKind == TEXT("msl") || VoiceKind == TEXT("town_taken") || VoiceKind == TEXT("town_lost") || VoiceKind == TEXT("hab"));
    if (!bUrgent && VOCooldown > 0.f) return;

    const FString FK = FactionKey.ToString().ToUpper();

    // 1. Check radio/hero sheet (<FK>_h.json) for tactical alerts & hero lines
    static const TSet<FName> HeroSheetKeys = {
        TEXT("base"), TEXT("air"), TEXT("armL"), TEXT("armR"), TEXT("town_taken"), TEXT("town_lost"),
        TEXT("msl"), TEXT("lost"), TEXT("hero"), TEXT("hsel"), TEXT("hmove"), TEXT("hatk"), TEXT("hab")
    };
    if (HeroSheetKeys.Contains(VoiceKind))
    {
        if (const FVoiceSheetData* Sheet = GetOrLoadVoiceSheet(FK + TEXT("_h")))
        {
            if (const TArray<FVoiceSpan>* Spans = Sheet->NamedSpans.Find(VoiceKind); Spans && Spans->Num() > 0)
            {
                const FVoiceSpan& Sp = (*Spans)[FMath::RandRange(0, Spans->Num() - 1)];
                StartSlicedVO(FString::Printf(TEXT("/Game/Audio/Music/%s_h"), *FK), Sp.StartSec, Sp.DurationSec, Volume);
                VOCooldown = bUrgent ? 1.0f : 1.6f;
                return;
            }
        }
    }

    // 2. Check battlefield callout sheet (<FK>_s.json)
    static const TSet<FName> ShoutKeys = {
        TEXT("rpg"), TEXT("manDown"), TEXT("reload"), TEXT("grenade"), TEXT("contact"), TEXT("tank"), TEXT("medic")
    };
    if (ShoutKeys.Contains(VoiceKind))
    {
        if (const FVoiceSheetData* Sheet = GetOrLoadVoiceSheet(FK + TEXT("_s")))
        {
            if (const TArray<FVoiceSpan>* Spans = Sheet->NamedSpans.Find(VoiceKind); Spans && Spans->Num() > 0)
            {
                const FVoiceSpan& Sp = (*Spans)[FMath::RandRange(0, Spans->Num() - 1)];
                StartSlicedVO(FString::Printf(TEXT("/Game/Audio/Music/%s_s"), *FK), Sp.StartSec, Sp.DurationSec, Volume);
                VOCooldown = 2.0f;
                return;
            }
        }
    }

    // 3. Main unit response sheet (<FK>.json):
    //    0=select, 1=move/reply, 2=attack, 3=ready, 4=base_attack, 5=underfire, 6=lost, 7=build_ready
    int32 GroupIdx = 0;
    if (VoiceKind == TEXT("move") || VoiceKind == TEXT("reply")) GroupIdx = 1;
    else if (VoiceKind == TEXT("attack"))      GroupIdx = 2;
    else if (VoiceKind == TEXT("ready"))       GroupIdx = 3;
    else if (VoiceKind == TEXT("base_attack")) GroupIdx = 4;
    else if (VoiceKind == TEXT("underfire"))   GroupIdx = 5;
    else if (VoiceKind == TEXT("lost"))        GroupIdx = 6;
    else if (VoiceKind == TEXT("build_ready")) GroupIdx = 7;

    if (const FVoiceSheetData* Sheet = GetOrLoadVoiceSheet(FK))
    {
        if (Sheet->LineGroups.IsValidIndex(GroupIdx) && Sheet->LineGroups[GroupIdx].Num() > 0)
        {
            const TArray<FVoiceSpan>& Spans = Sheet->LineGroups[GroupIdx];
            const FVoiceSpan& Sp = Spans[FMath::RandRange(0, Spans.Num() - 1)];
            StartSlicedVO(FString::Printf(TEXT("/Game/Audio/Music/%s"), *FK), Sp.StartSec, Sp.DurationSec, Volume);
            VOCooldown = bUrgent ? 1.1f : 1.75f;
            return;
        }
    }
}

void UWW3AudioSubsystem::PlayWeaponSFX(FName WeaponType, const FVector& WorldLoc, float Volume)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (Gain <= 0.005f) return;

    FString Prefix = TEXT("sfx_rifle_");
    int32 MaxVar = 6;
    bool bIsHeavy = false;

    if (WeaponType == TEXT("shell") || WeaponType == TEXT("cannon") || WeaponType == TEXT("tank") || WeaponType == TEXT("gun"))
    {
        Prefix = TEXT("sfx_cannon_"); MaxVar = 3; bIsHeavy = true;
    }
    else if (WeaponType == TEXT("rocket") || WeaponType == TEXT("atgm") || WeaponType == TEXT("missile") || WeaponType == TEXT("arty") || WeaponType == TEXT("mortar"))
    {
        Prefix = TEXT("sfx_rocket_"); MaxVar = 3; bIsHeavy = true;
    }
    else if (WeaponType == TEXT("mg") || WeaponType == TEXT("autocannon") || WeaponType == TEXT("aa"))
    {
        Prefix = TEXT("sfx_mg_"); MaxVar = 4;
    }

    if (bIsHeavy)
    {
        if (HeavySFXCooldown > 0.f) return;
        HeavySFXCooldown = 0.09f;
    }
    else
    {
        if (RifleSFXCooldown > 0.f) return;
        RifleSFXCooldown = 0.06f;
    }

    const int32 VarIdx = FMath::RandRange(1, MaxVar);
    const FString Path = FString::Printf(TEXT("/Game/Audio/SFX/%s%d"), *Prefix, VarIdx);
    if (USoundBase* Cue = LoadSoundCached(Path))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, FMath::FRandRange(0.91f, 1.09f));
    }
}

void UWW3AudioSubsystem::PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy, float Volume)
{
    if (BoomSFXCooldown > 0.f) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (Gain <= 0.005f) return;

    const int32 VarIdx = FMath::RandRange(1, bHeavy ? 3 : 4);
    const FString Path = FString::Printf(TEXT("/Game/Audio/SFX/%s%d"), bHeavy ? TEXT("sfx_boomL_") : TEXT("sfx_boomS_"), VarIdx);
    if (USoundBase* Cue = LoadSoundCached(Path))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, FMath::FRandRange(0.86f, 1.08f));
        BoomSFXCooldown = bHeavy ? 0.14f : 0.08f;
    }
}

void UWW3AudioSubsystem::PlayUISFX(FName CueName, float Volume)
{
    UWorld* W = GetWorld();
    if (!W) return;
    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 1.2f);
    if (Gain <= 0.005f) return;

    const FString Path = FString::Printf(TEXT("/Game/Audio/SFX/ui_%s"), *CueName.ToString().ToLower());
    if (USoundBase* Cue = LoadSoundCached(Path))
    {
        UGameplayStatics::PlaySound2D(W, Cue, Gain, FMath::FRandRange(0.97f, 1.03f));
    }
}

void UWW3AudioSubsystem::PlayEnginePulse(FName VehicleKind, const FVector& WorldLoc, float Volume)
{
    if (EngineCooldown > 0.f) return;
    UWorld* W = GetWorld();
    if (!W) return;
    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 0.6f);
    if (Gain <= 0.005f) return;

    FString Key = TEXT("tank");
    if (VehicleKind == TEXT("aircraft")) Key = TEXT("jet");
    else if (VehicleKind == TEXT("heli")) Key = TEXT("heli");
    else if (VehicleKind == TEXT("truck")) Key = TEXT("truck");

    if (USoundBase* Cue = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *Key)))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, FMath::FRandRange(0.94f, 1.06f));
        EngineCooldown = 2.8f;
    }
}

FString UWW3AudioSubsystem::GetDiagnosticSummary() const
{
    return FString::Printf(TEXT("Mood=%d MusicPlaying=%d Wind=%d Rumble=%d CachedSounds=%d MissingSounds=%d VoiceSheets=%d Intensity=%.2f"),
        (int32)CurrentMood,
        (MusicComponent && MusicComponent->IsPlaying()) ? 1 : 0,
        (WindComponent && WindComponent->IsPlaying()) ? 1 : 0,
        (RumbleComponent && RumbleComponent->IsPlaying()) ? 1 : 0,
        SoundCache.Num(),
        MissingPaths.Num(),
        VoiceSheets.Num(),
        CombatIntensity);
}
