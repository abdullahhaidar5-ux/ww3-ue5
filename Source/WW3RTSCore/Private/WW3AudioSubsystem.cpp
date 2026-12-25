#include "WW3AudioSubsystem.h"
#include "WW3SoundtrackBridge.h"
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
#include "Serialization/JsonWriter.h"

namespace WW3SoundtrackConst
{
    // Exact ww3rts.pages.dev intelligent soundtrack constants
    static constexpr float YTHotThreshold    = 0.28f;
    static constexpr float YTUrgentThreshold = 0.48f;
    static constexpr float YTCoolThreshold   = 0.08f;
    static constexpr float YTDwellCalmSec    = 5.0f;
    static constexpr float YTDwellCombatSec  = 24.0f;
    static constexpr float YTDwellLosingSec  = 22.0f;
    static constexpr float YTCrossfadeSec    = 2.2f;
    static constexpr float YTLoadTimeoutSec  = 18.0f;
    static constexpr double YTRetryCooldownSec = 120.0;

    static constexpr float STHotThreshold    = 0.35f;
    static constexpr float STCoolThreshold   = 0.10f;
    static constexpr float STDwellCalmSec    = 30.0f;
    static constexpr float STDwellCombatSec  = 60.0f;
    static constexpr float STCrossfadeSec    = 3.0f;

    static constexpr float HeatDecayPerSec   = 0.024f; // -0.006 per 250ms tick
}

void UWW3AudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    CombatIntensity = 0.f;
    ScreenHeat = 0.f;
    EnergyMult = 1.f;
    VoiceDuckMult = 1.f;
    VoiceDuckRemaining = 0.f;
    SwellMult = 1.f;
    SwellRemaining = 0.f;
    LastSceneSwellAtSec = -99.f;

    ImpStrike = ImpSiege = ImpPush = ImpLoss = 0.f;
    ImpulseDecayAccum = 0.f;

    VOCooldown = 0.f;
    ActiveVORemaining = 0.f;
    RifleSFXCooldown = 0.f;
    HeavySFXCooldown = 0.f;
    BoomSFXCooldown = 0.f;
    EngineCooldown = 0.f;
    SubsystemTimeSec = 0.f;
    PhaseEnteredAtSec = 0.f;

    CurrentMood = EWW3MusicMood::None;
    Phase = EWW3SoundtrackPhase::Menu;
    LiveMood = EWW3SoundtrackMood::Menu;
    ActiveBuiltinDeck = -1;
    bHasInitializedMusic = false;
    bHasSceneSnapshot = false;
    LastMatchOutcome = 0;
    LosingTracker.Reset();

    JSBridge = NewObject<UWW3SoundtrackJSBridge>(this);
    if (JSBridge)
    {
        JSBridge->SetOwner(this);
    }

    LoadSoundtrackCatalog();
    LoadSoundtrackPreferences();
}

void UWW3AudioSubsystem::Deinitialize()
{
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->Shutdown();
        YouTubeHost.Reset();
    }
    if (JSBridge)
    {
        JSBridge->SetOwner(nullptr);
        JSBridge = nullptr;
    }

    auto StopComp = [](TObjectPtr<UAudioComponent>& Comp)
    {
        if (Comp)
        {
            Comp->Stop();
            Comp = nullptr;
        }
    };
    for (int32 i = 0; i < 2; ++i)
    {
        StopComp(BuiltinDecks[i].Comp);
        BuiltinDecks[i] = FBuiltinDeck();
    }
    StopComp(WindComponent);
    StopComp(RumbleComponent);
    StopComp(RainComponent);
    StopComp(ActiveVOComponent);

    SoundCache.Empty();
    MissingPaths.Empty();
    VoiceSheets.Empty();
    FactionCatalog.Empty();
    BuiltinPools.Empty();
    BuiltinTrackById.Empty();
    Super::Deinitialize();
}

void UWW3AudioSubsystem::LoadSoundtrackCatalog()
{
    FactionCatalog.Empty();
    BuiltinPools.Empty();
    BuiltinTrackById.Empty();
    TotalCuratedTrackCount = 0;

    // Seed built-in fallback tracks first so even if JSON is absent, native score works
    auto AddBuiltin = [this](const TCHAR* Id, const TCHAR* Pool, const TCHAR* Title, const TCHAR* Author, float Dur)
    {
        FBuiltinTrackInfo Info;
        Info.Id = Id;
        Info.Pool = Pool;
        Info.AssetPath = FString::Printf(TEXT("/Game/Audio/Music/%s"), Id);
        Info.Title = Title;
        Info.Author = Author;
        Info.DurationSec = Dur;
        BuiltinPools.FindOrAdd(Info.Pool).Add(Info);
        BuiltinTrackById.Add(Info.Id, Info);
    };

    const FString CatPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_soundtrack_catalog.json"));
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *CatPath))
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_SOUNDTRACK: Catalog not found at %s — using built-in 14-track fallback."), *CatPath);
        AddBuiltin(TEXT("menu-02"), TEXT("menu"), TEXT("The Fall of Arcana"), TEXT("Matthew Pablo"), 147.4f);
        AddBuiltin(TEXT("menu-04"), TEXT("menu"), TEXT("Epic Orchestral Fantasy Theme"), TEXT("Markus Lindner"), 101.4f);
        AddBuiltin(TEXT("calm-01"), TEXT("calm"), TEXT("Conflict"), TEXT("Alexandr Zhelanov"), 220.7f);
        AddBuiltin(TEXT("calm-02"), TEXT("calm"), TEXT("Enemy Spotted"), TEXT("Alexandr Zhelanov"), 168.0f);
        AddBuiltin(TEXT("calm-03"), TEXT("calm"), TEXT("Tabuk"), TEXT("Kevin MacLeod"), 156.5f);
        AddBuiltin(TEXT("calm-05"), TEXT("calm"), TEXT("Impending Boom"), TEXT("Kevin MacLeod"), 153.9f);
        AddBuiltin(TEXT("combat-01"), TEXT("combat"), TEXT("Dream Raid"), TEXT("Matthew Pablo"), 235.4f);
        AddBuiltin(TEXT("combat-02"), TEXT("combat"), TEXT("Tactical Pursuit"), TEXT("Matthew Pablo"), 127.4f);
        AddBuiltin(TEXT("combat-05"), TEXT("combat"), TEXT("Howitzer"), TEXT("joeBaxterWebb"), 144.1f);
        AddBuiltin(TEXT("combat-06"), TEXT("combat"), TEXT("Act of War"), TEXT("Alexandr Zhelanov"), 96.1f);
        AddBuiltin(TEXT("combat-09"), TEXT("combat"), TEXT("Black Vortex"), TEXT("Kevin MacLeod"), 166.9f);
        AddBuiltin(TEXT("combat-11"), TEXT("combat"), TEXT("Curse of the Scarab"), TEXT("Kevin MacLeod"), 325.5f);
        AddBuiltin(TEXT("victory-01"), TEXT("victory"), TEXT("Egmont Overture Finale"), TEXT("Kevin MacLeod"), 100.3f);
        AddBuiltin(TEXT("defeat-02"), TEXT("defeat"), TEXT("Death of Kings"), TEXT("Kevin MacLeod"), 143.7f);
        return;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        UE_LOG(LogTemp, Error, TEXT("WW3_SOUNDTRACK: Failed to parse %s"), *CatPath);
        return;
    }

    auto ReadStrArr = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<FString>& Out)
    {
        const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
        if (Obj.IsValid() && Obj->TryGetArrayField(Field, Arr) && Arr)
        {
            for (const TSharedPtr<FJsonValue>& V : *Arr)
            {
                if (V.IsValid() && V->Type == EJson::String)
                {
                    const FString S = V->AsString();
                    if (!S.IsEmpty()) Out.Add(S);
                }
            }
        }
    };

    const TSharedPtr<FJsonObject>* MenuObj = nullptr;
    if (Root->TryGetObjectField(TEXT("mainMenuPlaylist"), MenuObj) && MenuObj && MenuObj->IsValid())
    {
        (*MenuObj)->TryGetStringField(TEXT("list"), MainMenuPlaylistId);
        (*MenuObj)->TryGetStringField(TEXT("vid"), MainMenuSeedVid);
        (*MenuObj)->TryGetStringField(TEXT("label"), MainMenuPlaylistLabel);
    }

    const TSharedPtr<FJsonObject>* FacsObj = nullptr;
    if (Root->TryGetObjectField(TEXT("factions"), FacsObj) && FacsObj && FacsObj->IsValid())
    {
        TSet<FString> UniqueVids;
        for (const auto& Pair : (*FacsObj)->Values)
        {
            if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object) continue;
            const TSharedPtr<FJsonObject> FObj = Pair.Value->AsObject();
            if (!FObj.IsValid()) continue;

            FFactionSoundtrackConfig Cfg;
            Cfg.Code = FName(*FString(*Pair.Key).ToUpper());
            FObj->TryGetStringField(TEXT("cultName"), Cfg.CultName);
            FObj->TryGetStringField(TEXT("orchLabel"), Cfg.OrchLabel);
            FObj->TryGetStringField(TEXT("cultLabel"), Cfg.CultLabel);
            FObj->TryGetStringField(TEXT("label"), Cfg.Label);
            FObj->TryGetStringField(TEXT("standLabel"), Cfg.StandLabel);
            ReadStrArr(FObj, TEXT("orch"), Cfg.Orch);
            ReadStrArr(FObj, TEXT("cult"), Cfg.Cult);
            ReadStrArr(FObj, TEXT("standOrch"), Cfg.StandOrch);
            ReadStrArr(FObj, TEXT("standCult"), Cfg.StandCult);
            ReadStrArr(FObj, TEXT("epic"), Cfg.Epic);
            ReadStrArr(FObj, TEXT("stand"), Cfg.Stand);
            ReadStrArr(FObj, TEXT("openers"), Cfg.Openers);
            ReadStrArr(FObj, TEXT("standOpeners"), Cfg.StandOpeners);
            for (const FString& Id : Cfg.Orch) Cfg.OrchSet.Add(Id);
            for (const FString& Id : Cfg.Epic) UniqueVids.Add(Id);
            for (const FString& Id : Cfg.Stand) UniqueVids.Add(Id);

            FactionCatalog.Add(Cfg.Code, MoveTemp(Cfg));
        }
        TotalCuratedTrackCount = UniqueVids.Num();
    }

    const TArray<TSharedPtr<FJsonValue>>* BuiltinArr = nullptr;
    if (Root->TryGetArrayField(TEXT("builtinTracks"), BuiltinArr) && BuiltinArr)
    {
        for (const TSharedPtr<FJsonValue>& V : *BuiltinArr)
        {
            if (!V.IsValid() || V->Type != EJson::Object) continue;
            const TSharedPtr<FJsonObject> TObj = V->AsObject();
            FBuiltinTrackInfo Info;
            TObj->TryGetStringField(TEXT("id"), Info.Id);
            TObj->TryGetStringField(TEXT("pool"), Info.Pool);
            TObj->TryGetStringField(TEXT("assetPath"), Info.AssetPath);
            TObj->TryGetStringField(TEXT("title"), Info.Title);
            TObj->TryGetStringField(TEXT("author"), Info.Author);
            double Dur = 140.0;
            if (TObj->TryGetNumberField(TEXT("durationSec"), Dur)) Info.DurationSec = (float)Dur;
            if (!Info.Id.IsEmpty() && !Info.Pool.IsEmpty())
            {
                BuiltinPools.FindOrAdd(Info.Pool).Add(Info);
                BuiltinTrackById.Add(Info.Id, Info);
            }
        }
    }

    UE_LOG(LogTemp, Display, TEXT("WW3_SOUNDTRACK_LOADED: Factions=%d CuratedYouTubeTracks=%d BuiltinTracks=%d MainMenuList=%s"),
        FactionCatalog.Num(), TotalCuratedTrackCount, BuiltinTrackById.Num(), *MainMenuPlaylistId);
}

void UWW3AudioSubsystem::LoadSoundtrackPreferences()
{
    const FString PrefPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Config/WW3Soundtrack.json"));
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *PrefPath)) return;

    TSharedPtr<FJsonObject> Obj;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
    if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return;

    bool bYt = true, bDyn = true;
    if (Obj->TryGetBoolField(TEXT("youtubeEnabled"), bYt)) bYouTubeEnabled = bYt;
    if (Obj->TryGetBoolField(TEXT("actionMatching"), bDyn)) bActionMatching = bDyn;
    FString ModeStr;
    if (Obj->TryGetStringField(TEXT("mode"), ModeStr))
    {
        if (ModeStr.Equals(TEXT("orch"), ESearchCase::IgnoreCase)) SoundtrackMode = EWW3SoundtrackMode::Orchestral;
        else if (ModeStr.Equals(TEXT("cult"), ESearchCase::IgnoreCase)) SoundtrackMode = EWW3SoundtrackMode::Cultural;
        else SoundtrackMode = EWW3SoundtrackMode::Mix;
    }
}

void UWW3AudioSubsystem::SaveSoundtrackPreferences() const
{
    TSharedRef<FJsonObject> Obj = MakeShared<FJsonObject>();
    Obj->SetBoolField(TEXT("youtubeEnabled"), bYouTubeEnabled);
    Obj->SetBoolField(TEXT("actionMatching"), bActionMatching);
    const FString ModeStr = (SoundtrackMode == EWW3SoundtrackMode::Orchestral) ? TEXT("orch")
        : (SoundtrackMode == EWW3SoundtrackMode::Cultural) ? TEXT("cult") : TEXT("mix");
    Obj->SetStringField(TEXT("mode"), ModeStr);

    FString OutStr;
    const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutStr);
    if (FJsonSerializer::Serialize(Obj, Writer))
    {
        const FString PrefPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Config/WW3Soundtrack.json"));
        FFileHelper::SaveStringToFile(OutStr, *PrefPath);
    }
}

const UWW3AudioSubsystem::FFactionSoundtrackConfig* UWW3AudioSubsystem::GetFactionConfig(FName FacKey) const
{
    const FName Upper(*FacKey.ToString().ToUpper());
    if (const FFactionSoundtrackConfig* Found = FactionCatalog.Find(Upper)) return Found;
    if (const FFactionSoundtrackConfig* IR = FactionCatalog.Find(TEXT("IR"))) return IR;
    return nullptr;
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

// ============================================================================
// Dynamic Mix, Energy Riding, Scene Swells & Voice Ducking
// ============================================================================

float UWW3AudioSubsystem::ComputeDesiredEnergy() const
{
    if (Phase == EWW3SoundtrackPhase::Menu || Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat || !bActionMatching)
    {
        return 1.0f;
    }
    const float Eff = FMath::Max(ScreenHeat, CombatIntensity * 0.85f);
    switch (LiveMood)
    {
        case EWW3SoundtrackMood::Climax:
        case EWW3SoundtrackMood::Siege:    return 1.0f;
        case EWW3SoundtrackMood::Push:     return FMath::Min(1.0f, 0.94f + 0.06f * Eff);
        case EWW3SoundtrackMood::Battle:   return FMath::Min(1.0f, 0.86f + 0.14f * Eff);
        case EWW3SoundtrackMood::Losing:   return FMath::Min(1.0f, 0.88f + 0.12f * Eff);
        case EWW3SoundtrackMood::Skirmish: return FMath::Min(1.0f, 0.78f + 0.12f * Eff);
        case EWW3SoundtrackMood::Tension:  return FMath::Min(1.0f, 0.82f + 0.10f * Eff);
        case EWW3SoundtrackMood::Calm:
        default:                           return FMath::Min(1.0f, 0.74f + 0.08f * Eff);
    }
}

int32 UWW3AudioSubsystem::ComputeYouTubeTargetVolume() const
{
    if (MasterVolume <= 0.01f || MusicVolume <= 0.01f || bBattlePaused || bYouTubeUserPaused)
    {
        return 0;
    }
    const float Linear = FMath::Clamp(MasterVolume * MusicVolume * VoiceDuckMult * SwellMult * EnergyMult * YouTubeFade, 0.f, 1.f);
    return FMath::Clamp(FMath::RoundToInt(Linear * 100.f), 0, 100);
}

float UWW3AudioSubsystem::ComputeBuiltinMusicGain() const
{
    if (MasterVolume <= 0.01f || MusicVolume <= 0.01f || bBattlePaused)
    {
        return 0.0001f;
    }
    // Dynamic gain riding mirroring stTick: combat 0.86 + 0.22 * eff, calm 0.90 + 0.16 * eff
    const float Eff = FMath::Max(ScreenHeat, CombatIntensity * 0.80f);
    float DynRide = 1.0f;
    if (Phase != EWW3SoundtrackPhase::Menu && Phase != EWW3SoundtrackPhase::Victory && Phase != EWW3SoundtrackPhase::Defeat)
    {
        DynRide = (CurrentBuiltinPool == TEXT("combat")) ? (0.86f + 0.22f * Eff) : (0.90f + 0.16f * Eff);
    }
    return FMath::Clamp(MasterVolume * MusicVolume * VoiceDuckMult * SwellMult * DynRide, 0.0001f, 1.25f);
}

void UWW3AudioSubsystem::TriggerVoiceDuck(float HoldSec)
{
    VoiceDuckMult = 0.84f;
    VoiceDuckRemaining = FMath::Max(VoiceDuckRemaining, FMath::Max(0.55f, HoldSec));
    ApplyMixVolumes();
}

void UWW3AudioSubsystem::TriggerSceneSwell(float Mult, float DurationSec)
{
    if (SubsystemTimeSec - LastSceneSwellAtSec < 18.0f) return;
    if (SwellMult >= 1.20f) return;
    LastSceneSwellAtSec = SubsystemTimeSec;
    SwellMult = FMath::Max(SwellMult, Mult);
    SwellRemaining = FMath::Max(SwellRemaining, DurationSec);
    ApplyMixVolumes();
}

void UWW3AudioSubsystem::TriggerMajorSwell(float Mult, float DurationSec)
{
    SwellMult = FMath::Max(SwellMult, Mult);
    SwellRemaining = FMath::Max(SwellRemaining, DurationSec);
    ApplyMixVolumes();
}

void UWW3AudioSubsystem::ApplyMixVolumes()
{
    const float BuiltinMaster = ComputeBuiltinMusicGain();
    for (int32 i = 0; i < 2; ++i)
    {
        if (BuiltinDecks[i].Comp && BuiltinDecks[i].Comp->IsPlaying())
        {
            BuiltinDecks[i].Comp->SetVolumeMultiplier(FMath::Max(0.0001f, BuiltinDecks[i].Gain * BuiltinMaster));
        }
    }

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        const int32 YtVol = ComputeYouTubeTargetVolume();
        YouTubeHost->SetVolume(YtVol);
    }

    const float AmbGain = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f);
    if (WindComponent && WindComponent->IsPlaying())
    {
        WindComponent->SetVolumeMultiplier(FMath::Max(0.001f, AmbGain * 0.65f));
    }
}

// ============================================================================
// Dual-Deck Built-In Orchestral Engine (1:1 ST crossfade & pre-end advance)
// ============================================================================

const UWW3AudioSubsystem::FBuiltinTrackInfo* UWW3AudioSubsystem::PickBuiltinTrack(const FString& PoolName)
{
    const TArray<FBuiltinTrackInfo>* Pool = BuiltinPools.Find(PoolName);
    if (!Pool || Pool->Num() == 0) return nullptr;

    const FString LastInPool = LastTrackByPool.FindRef(PoolName);
    TArray<int32> Candidates;
    for (int32 i = 0; i < Pool->Num(); ++i)
    {
        if ((*Pool)[i].Id != CurrentBuiltinTrackId && (*Pool)[i].Id != LastInPool)
        {
            Candidates.Add(i);
        }
    }
    if (Candidates.Num() == 0)
    {
        for (int32 i = 0; i < Pool->Num(); ++i)
        {
            if ((*Pool)[i].Id != CurrentBuiltinTrackId) Candidates.Add(i);
        }
    }
    if (Candidates.Num() == 0)
    {
        Candidates.Add(0);
    }
    const int32 PickIdx = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
    return &(*Pool)[PickIdx];
}

void UWW3AudioSubsystem::PlayBuiltinPool(const FString& PoolName, float FadeSec)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const FBuiltinTrackInfo* TrackInfo = PickBuiltinTrack(PoolName);
    if (!TrackInfo) return;

    USoundBase* TrackSound = LoadSoundCached(TrackInfo->AssetPath);
    if (!TrackSound) return;

    const float SafeFade = FMath::Max(0.15f, FadeSec);
    const int32 OldIdx = ActiveBuiltinDeck;
    const int32 NewIdx = (OldIdx == 0) ? 1 : 0;

    // Fade out old deck smoothly
    if (OldIdx >= 0 && BuiltinDecks[OldIdx].bActive)
    {
        BuiltinDecks[OldIdx].TargetGain = 0.f;
        BuiltinDecks[OldIdx].FadeRate = FMath::Max(0.05f, BuiltinDecks[OldIdx].Gain) / SafeFade;
    }

    // Stop any residual audio on target deck before reusing
    if (BuiltinDecks[NewIdx].Comp)
    {
        BuiltinDecks[NewIdx].Comp->Stop();
        BuiltinDecks[NewIdx].Comp = nullptr;
    }

    const float BuiltinMaster = ComputeBuiltinMusicGain();
    UAudioComponent* NewComp = UGameplayStatics::SpawnSound2D(W, TrackSound, FMath::Max(0.001f, 0.02f * BuiltinMaster), 1.f, 0.f, nullptr, false, false);
    if (!NewComp) return;

    FBuiltinDeck& D = BuiltinDecks[NewIdx];
    D.Comp = NewComp;
    D.TrackId = TrackInfo->Id;
    D.Pool = PoolName;
    D.ElapsedSec = 0.f;
    D.DurationSec = FMath::Max(15.f, TrackSound->GetDuration() > 1.f ? TrackSound->GetDuration() : TrackInfo->DurationSec);
    D.Gain = 0.02f;
    D.TargetGain = 1.0f;
    D.FadeRate = 1.0f / SafeFade;
    D.bActive = true;

    if (PoolName != CurrentBuiltinPool)
    {
        BuiltinPoolSinceSec = SubsystemTimeSec;
    }
    ActiveBuiltinDeck = NewIdx;
    CurrentBuiltinPool = PoolName;
    CurrentBuiltinTrackId = TrackInfo->Id;
    LastTrackByPool.Add(PoolName, TrackInfo->Id);

    if (PoolName == TEXT("menu")) CurrentMood = EWW3MusicMood::Menu;
    else if (PoolName == TEXT("combat")) CurrentMood = EWW3MusicMood::Combat;
    else if (PoolName == TEXT("victory")) CurrentMood = EWW3MusicMood::Victory;
    else if (PoolName == TEXT("defeat")) CurrentMood = EWW3MusicMood::Defeat;
    else CurrentMood = EWW3MusicMood::Calm;
}

void UWW3AudioSubsystem::FadeOutBuiltinAll(float FadeSec)
{
    const float SafeFade = FMath::Max(0.15f, FadeSec);
    for (int32 i = 0; i < 2; ++i)
    {
        if (BuiltinDecks[i].bActive)
        {
            BuiltinDecks[i].TargetGain = 0.f;
            BuiltinDecks[i].FadeRate = FMath::Max(0.05f, BuiltinDecks[i].Gain) / SafeFade;
        }
    }
}

void UWW3AudioSubsystem::TickBuiltinDecks(float DeltaSeconds)
{
    const float BuiltinMaster = ComputeBuiltinMusicGain();

    for (int32 i = 0; i < 2; ++i)
    {
        FBuiltinDeck& D = BuiltinDecks[i];
        if (!D.bActive) continue;

        D.ElapsedSec += DeltaSeconds;
        if (!FMath::IsNearlyEqual(D.Gain, D.TargetGain, 0.002f))
        {
            const float Step = D.FadeRate * DeltaSeconds;
            D.Gain = (D.Gain < D.TargetGain) ? FMath::Min(D.TargetGain, D.Gain + Step) : FMath::Max(D.TargetGain, D.Gain - Step);
        }

        if (D.Gain <= 0.001f && D.TargetGain <= 0.001f)
        {
            if (D.Comp)
            {
                D.Comp->Stop();
                D.Comp = nullptr;
            }
            D.bActive = false;
            if (ActiveBuiltinDeck == i)
            {
                ActiveBuiltinDeck = -1;
            }
            continue;
        }

        if (D.Comp && D.Comp->IsPlaying())
        {
            D.Comp->SetVolumeMultiplier(FMath::Max(0.0001f, D.Gain * BuiltinMaster));
        }
        else
        {
            D.bActive = false;
            if (ActiveBuiltinDeck == i)
            {
                ActiveBuiltinDeck = -1;
                // Natural track end -> advance
                if (D.Pool == TEXT("victory") || D.Pool == TEXT("defeat"))
                {
                    EnterPhaseMenu(true);
                }
                else if (bYouTubeStandby || !bYouTubeWant || !bYouTubePlaying)
                {
                    PlayBuiltinPool(D.Pool, WW3SoundtrackConst::STCrossfadeSec);
                }
            }
            continue;
        }

        // Seamless pre-end crossfade 3.25s before current track finishes (matches stTick line 38661)
        if (i == ActiveBuiltinDeck && D.TargetGain > 0.5f && D.DurationSec > 8.f && D.ElapsedSec >= D.DurationSec - WW3SoundtrackConst::STCrossfadeSec - 0.25f)
        {
            if (D.Pool == TEXT("victory") || D.Pool == TEXT("defeat"))
            {
                D.TargetGain = 0.f;
                D.FadeRate = 1.f / 2.2f;
                EnterPhaseMenu(true);
            }
            else if (bYouTubeStandby || !bYouTubeWant || !bYouTubePlaying)
            {
                PlayBuiltinPool(D.Pool, WW3SoundtrackConst::STCrossfadeSec);
            }
        }
    }
}

// ============================================================================
// Intelligent Faction YouTube Soundtrack & Action-Matching State Machine
// ============================================================================

bool UWW3AudioSubsystem::EnsureYouTubeHost()
{
    if (!YouTubeHost.IsValid())
    {
        YouTubeHost = MakeUnique<FWW3YouTubeHost>();
    }
    if (!YouTubeHost->IsInitialized())
    {
        if (!YouTubeHost->Initialize(this, JSBridge))
        {
            return false;
        }
    }
    return true;
}

bool UWW3AudioSubsystem::CanUseYouTube(const FString& SlotKey) const
{
    if (!bYouTubeEnabled) return false;
    const double Now = FPlatformTime::Seconds();
    if (bYouTubeApiFailed && (Now - YouTubeApiFailedAtSec) < WW3SoundtrackConst::YTRetryCooldownSec)
    {
        return false;
    }
    if (const double* FailedAt = FailedSlotAtSec.Find(SlotKey))
    {
        if ((Now - *FailedAt) < WW3SoundtrackConst::YTRetryCooldownSec)
        {
            return false;
        }
    }
    return true;
}

TArray<FString> UWW3AudioSubsystem::BuildOrderedPlaylist(const TArray<FString>& BaseVids, EWW3SoundtrackMood ForMood, const FFactionSoundtrackConfig* FacCfg) const
{
    if (BaseVids.Num() <= 1) return BaseVids;

    TSet<FString> Avail;
    for (const FString& Id : BaseVids) Avail.Add(Id);

    TSet<FString> Recent3;
    for (int32 i = 0; i < FMath::Min(3, RecentVideoIds.Num()); ++i) Recent3.Add(RecentVideoIds[i]);
    TSet<FString> RecentAll;
    for (const FString& Id : RecentVideoIds) RecentAll.Add(Id);

    auto PickOpener = [&](const TArray<FString>& Cands) -> FString
    {
        for (const FString& Id : Cands)
        {
            if (Avail.Contains(Id) && !Recent3.Contains(Id)) return Id;
        }
        for (const FString& Id : Cands)
        {
            if (Avail.Contains(Id)) return Id;
        }
        return FString();
    };

    FString Opener;
    if (ForMood == EWW3SoundtrackMood::Climax || ForMood == EWW3SoundtrackMood::Siege || ForMood == EWW3SoundtrackMood::Push)
    {
        Opener = PickOpener(FacCfg && FacCfg->Openers.Num() > 0 ? FacCfg->Openers : BaseVids);
    }
    else if (ForMood == EWW3SoundtrackMood::Losing)
    {
        Opener = PickOpener(FacCfg && FacCfg->StandOpeners.Num() > 0 ? FacCfg->StandOpeners : BaseVids);
    }
    else if (FMath::FRand() < 0.65f)
    {
        TArray<FString> FirstSix;
        for (int32 i = 0; i < FMath::Min(6, BaseVids.Num()); ++i) FirstSix.Add(BaseVids[i]);
        Opener = PickOpener(FirstSix);
    }

    auto ShuffleFresh = [&](const TArray<FString>& Arr) -> TArray<FString>
    {
        TArray<FString> Fresh, Old;
        for (const FString& Id : Arr)
        {
            if (RecentAll.Contains(Id)) Old.Add(Id);
            else Fresh.Add(Id);
        }
        auto FisherYates = [](TArray<FString>& A)
        {
            for (int32 i = A.Num() - 1; i > 0; --i)
            {
                const int32 j = FMath::RandRange(0, i);
                A.Swap(i, j);
            }
        };
        FisherYates(Fresh);
        FisherYates(Old);
        Fresh.Append(Old);
        return Fresh;
    };

    TArray<FString> Rest;
    for (const FString& Id : BaseVids)
    {
        if (Id != Opener) Rest.Add(Id);
    }

    TArray<FString> Ordered;
    if (FacCfg && BaseVids.Num() > 6)
    {
        TArray<FString> OrchList, CultList;
        for (const FString& Id : Rest)
        {
            if (FacCfg->OrchSet.Contains(Id)) OrchList.Add(Id);
            else CultList.Add(Id);
        }
        if (OrchList.Num() > 0 && CultList.Num() > 0)
        {
            OrchList = ShuffleFresh(OrchList);
            CultList = ShuffleFresh(CultList);
            int32 oi = 0, ci = 0, Step = 0;
            const int32 Gap = FMath::Clamp(CultList.Num() / FMath::Max(1, OrchList.Num() + 1), 2, 5);
            while (ci < CultList.Num() || oi < OrchList.Num())
            {
                if (oi < OrchList.Num() && ((Step > 0 && (Step % Gap) == 0) || ci >= CultList.Num()))
                {
                    Ordered.Add(OrchList[oi++]);
                }
                else if (ci < CultList.Num())
                {
                    Ordered.Add(CultList[ci++]);
                }
                ++Step;
            }
        }
        else
        {
            Ordered = ShuffleFresh(Rest);
        }
    }
    else
    {
        Ordered = ShuffleFresh(Rest);
    }

    if (!Opener.IsEmpty())
    {
        Ordered.Insert(Opener, 0);
    }
    return Ordered;
}

void UWW3AudioSubsystem::StartYouTubeSlot(const FString& SlotKey, bool bForMenu, bool bWithCrossfade)
{
    if (!CanUseYouTube(SlotKey) || !EnsureYouTubeHost())
    {
        FallbackToBuiltin(TEXT("offline or unavailable"));
        return;
    }

    FString PlaylistId;
    FString SeedVid;
    TArray<FString> Vids;
    FString Label = MainMenuPlaylistLabel;
    bool bFilterSad = false;

    if (bForMenu || SlotKey == TEXT("gen"))
    {
        PlaylistId = MainMenuPlaylistId;
        SeedVid = MainMenuSeedVid;
        Label = MainMenuPlaylistLabel;
    }
    else
    {
        const bool bIsSad = SlotKey.EndsWith(TEXT("_sad"));
        const FName FacCode(*SlotKey.Left(2).ToUpper());
        const FFactionSoundtrackConfig* Cfg = GetFactionConfig(FacCode);
        if (Cfg)
        {
            if (bIsSad)
            {
                if (SoundtrackMode == EWW3SoundtrackMode::Orchestral)
                {
                    Vids = BuildOrderedPlaylist(Cfg->StandOrch, EWW3SoundtrackMood::Losing, Cfg);
                    Label = Cfg->OrchLabel + TEXT(" · Last Stand");
                }
                else if (SoundtrackMode == EWW3SoundtrackMode::Cultural)
                {
                    Vids = BuildOrderedPlaylist(Cfg->StandCult, EWW3SoundtrackMood::Losing, Cfg);
                    Label = Cfg->CultLabel + TEXT(" · Last Stand");
                }
                else
                {
                    Vids = BuildOrderedPlaylist(Cfg->Stand, EWW3SoundtrackMood::Losing, Cfg);
                    Label = Cfg->StandLabel;
                }
            }
            else
            {
                if (SoundtrackMode == EWW3SoundtrackMode::Orchestral)
                {
                    Vids = BuildOrderedPlaylist(Cfg->Orch, LiveMood, Cfg);
                    Label = Cfg->OrchLabel;
                }
                else if (SoundtrackMode == EWW3SoundtrackMode::Cultural)
                {
                    Vids = BuildOrderedPlaylist(Cfg->Cult, LiveMood, Cfg);
                    Label = Cfg->CultLabel;
                }
                else
                {
                    Vids = BuildOrderedPlaylist(Cfg->Epic, LiveMood, Cfg);
                    Label = Cfg->Label;
                }
            }
            SeedVid = Vids.Num() > 0 ? Vids[0] : FString();
            bFilterSad = false; // Curated catalog is already embed-verified & vetted
        }
        else
        {
            PlaylistId = MainMenuPlaylistId;
            SeedVid = MainMenuSeedVid;
        }
    }

    const FString ModeSig = FString::Printf(TEXT("%s|%d|%s"), *SlotKey, (int32)SoundtrackMode, *PlaylistId);
    ActivePlaylistLabel = Label;
    bYouTubeWant = true;
    bYouTubeStandby = false;
    bYouTubeFadingToStandby = false;
    bYouTubeUserPaused = false;

    if (LoadedYouTubeSlotKey == SlotKey && LoadedYouTubeSig == ModeSig && bYouTubePlayerReady)
    {
        if (bWithCrossfade)
        {
            bYouTubeCrossfadeInPending = true;
            YouTubeFade = 0.05f;
            YouTubeFadeTarget = 1.0f;
            YouTubeFadeRate = 1.0f / WW3SoundtrackConst::YTCrossfadeSec;
        }
        else
        {
            YouTubeFade = 1.0f;
            YouTubeFadeTarget = 1.0f;
        }
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->Play();
        return;
    }

    LoadedYouTubeSlotKey = SlotKey;
    LoadedYouTubeSig = ModeSig;
    bYouTubePlayerReady = false;
    bYouTubePlaying = false;
    CurrentYouTubeVid.Reset();
    CurrentYouTubeTitle.Reset();
    YouTubeStatusStr = TEXT("loading");
    YouTubeLoadStartedAtSec = FPlatformTime::Seconds();

    bYouTubeCrossfadeInPending = bWithCrossfade;
    YouTubeFade = bWithCrossfade ? 0.05f : 1.0f;
    YouTubeFadeTarget = 1.0f;
    YouTubeFadeRate = 1.0f / WW3SoundtrackConst::YTCrossfadeSec;

    if (!bWithCrossfade)
    {
        FadeOutBuiltinAll(0.8f);
    }

    YouTubeHost->LoadPlaylist(PlaylistId, SeedVid, Vids, ComputeYouTubeTargetVolume(), !bBattlePaused, bFilterSad);
}

void UWW3AudioSubsystem::EnterPhaseMenu(bool bForceReload)
{
    if (!bForceReload && Phase == EWW3SoundtrackPhase::Menu && (bYouTubePlaying || ActiveBuiltinDeck >= 0))
    {
        return;
    }
    Phase = EWW3SoundtrackPhase::Menu;
    LiveMood = EWW3SoundtrackMood::Menu;
    CurrentMood = EWW3MusicMood::Menu;
    PhaseEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;
    bPendingReloadAfterFadeOut = false;
    EnergyMult = 1.0f;
    ScreenHeat = 0.f;
    ImpStrike = ImpSiege = ImpPush = ImpLoss = 0.f;
    LosingTracker.Reset();

    if (CanUseYouTube(TEXT("gen")) && EnsureYouTubeHost())
    {
        StartYouTubeSlot(TEXT("gen"), true, false);
    }
    else
    {
        bYouTubeWant = false;
        bYouTubeStandby = false;
        if (YouTubeHost.IsValid()) YouTubeHost->Pause();
        PlayBuiltinPool(TEXT("menu"), 1.6f);
    }
}

void UWW3AudioSubsystem::EnterPhaseCalm(bool bFromCombatCrossfade)
{
    Phase = EWW3SoundtrackPhase::Calm;
    LiveMood = EWW3SoundtrackMood::Calm;
    CurrentMood = EWW3MusicMood::Calm;
    PhaseEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;
    bPendingReloadAfterFadeOut = false;

    const FString FacKey = ActiveFaction.ToString().ToLower();
    const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction);
    ActivePlaylistLabel = Cfg ? Cfg->Label : MainMenuPlaylistLabel;

    // Built-in calm score plays during calm base-building while YouTube rests in standby (1:1 ww3rts.pages.dev!)
    PlayBuiltinPool(TEXT("calm"), bFromCombatCrossfade ? 2.4f : 2.0f);

    if (bYouTubeEnabled && bActionMatching && CanUseYouTube(FacKey))
    {
        bYouTubeWant = true;
        if (bFromCombatCrossfade && bYouTubePlaying && YouTubeHost.IsValid())
        {
            bYouTubeFadingToStandby = true;
            YouTubeFadeTarget = 0.0f;
            YouTubeFadeRate = FMath::Max(0.05f, YouTubeFade) / WW3SoundtrackConst::YTCrossfadeSec;
        }
        else
        {
            bYouTubeStandby = true;
            bYouTubePlaying = false;
            bYouTubeFadingToStandby = false;
            YouTubeFade = 1.0f;
            YouTubeFadeTarget = 1.0f;
            YouTubeStatusStr = TEXT("standby (calm)");
            if (YouTubeHost.IsValid())
            {
                YouTubeHost->SetMuted(true);
                YouTubeHost->Pause();
            }
        }
    }
    else
    {
        bYouTubeWant = false;
        bYouTubeStandby = false;
        if (YouTubeHost.IsValid()) YouTubeHost->Pause();
    }
}

void UWW3AudioSubsystem::EnterPhaseCombat(bool bManual)
{
    const bool bBuiltinWasOn = (ActiveBuiltinDeck >= 0 && BuiltinDecks[ActiveBuiltinDeck].bActive);
    const bool bWasLosingYT = (Phase == EWW3SoundtrackPhase::Losing && bYouTubePlaying && !bYouTubeStandby);

    Phase = EWW3SoundtrackPhase::Combat;
    if (LiveMood == EWW3SoundtrackMood::Menu || LiveMood == EWW3SoundtrackMood::Calm || LiveMood == EWW3SoundtrackMood::Losing)
    {
        LiveMood = EWW3SoundtrackMood::Battle;
    }
    CurrentMood = EWW3MusicMood::Combat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = bManual;

    const FString SlotKey = ActiveFaction.ToString().ToLower();
    if (CanUseYouTube(SlotKey) && EnsureYouTubeHost())
    {
        if (bWasLosingYT)
        {
            // Smooth 0.6s dip before swapping from Last Stand to Combat playlist (1:1 ytEnterCombat)
            bPendingReloadAfterFadeOut = true;
            PendingSlotAfterFadeOut = SlotKey;
            bPendingSlotForMenu = false;
            YouTubeFadeTarget = 0.05f;
            YouTubeFadeRate = FMath::Max(0.1f, YouTubeFade) / 0.6f;
        }
        else
        {
            StartYouTubeSlot(SlotKey, false, bBuiltinWasOn);
        }
    }
    else
    {
        bYouTubeWant = false;
        bYouTubeStandby = false;
        PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::STCrossfadeSec);
    }
}

void UWW3AudioSubsystem::EnterPhaseLosing()
{
    const bool bBuiltinWasOn = (ActiveBuiltinDeck >= 0 && BuiltinDecks[ActiveBuiltinDeck].bActive);
    const bool bWasCombatYT = (Phase == EWW3SoundtrackPhase::Combat && bYouTubePlaying && !bYouTubeStandby);

    Phase = EWW3SoundtrackPhase::Losing;
    LiveMood = EWW3SoundtrackMood::Losing;
    CurrentMood = EWW3MusicMood::Combat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;

    const FString SlotKey = ActiveFaction.ToString().ToLower() + TEXT("_sad");
    if (CanUseYouTube(SlotKey) && EnsureYouTubeHost())
    {
        if (bWasCombatYT)
        {
            // Smooth 0.8s dip before swapping to Last Stand pool (1:1 ytEnterLosing)
            bPendingReloadAfterFadeOut = true;
            PendingSlotAfterFadeOut = SlotKey;
            bPendingSlotForMenu = false;
            YouTubeFadeTarget = 0.05f;
            YouTubeFadeRate = FMath::Max(0.1f, YouTubeFade) / 0.8f;
        }
        else
        {
            StartYouTubeSlot(SlotKey, false, bBuiltinWasOn);
        }
    }
    else
    {
        bYouTubeWant = false;
        bYouTubeStandby = false;
        PlayBuiltinPool(TEXT("combat"), 2.2f);
    }
}

void UWW3AudioSubsystem::EnterPhaseEnd(bool bVictory)
{
    Phase = bVictory ? EWW3SoundtrackPhase::Victory : EWW3SoundtrackPhase::Defeat;
    LiveMood = bVictory ? EWW3SoundtrackMood::Victory : EWW3SoundtrackMood::Defeat;
    CurrentMood = bVictory ? EWW3MusicMood::Victory : EWW3MusicMood::Defeat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    bPendingReloadAfterFadeOut = false;

    bYouTubeWant = false;
    bYouTubeStandby = false;
    bYouTubePlaying = false;
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->SetMuted(true);
        YouTubeHost->Pause();
    }

    PlayBuiltinPool(bVictory ? TEXT("victory") : TEXT("defeat"), 1.5f);
}

void UWW3AudioSubsystem::FallbackToBuiltin(const FString& Reason)
{
    bYouTubeWant = false;
    bYouTubeStandby = false;
    bYouTubePlaying = false;
    bYouTubeFadingToStandby = false;
    bYouTubeCrossfadeInPending = false;
    bPendingReloadAfterFadeOut = false;
    YouTubeStatusStr = FString::Printf(TEXT("fallback (%s)"), *Reason);
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->SetMuted(true);
        YouTubeHost->Pause();
    }

    if (Phase == EWW3SoundtrackPhase::Menu)
    {
        PlayBuiltinPool(TEXT("menu"), 1.8f);
    }
    else if (Phase == EWW3SoundtrackPhase::Victory)
    {
        PlayBuiltinPool(TEXT("victory"), 1.5f);
    }
    else if (Phase == EWW3SoundtrackPhase::Defeat)
    {
        PlayBuiltinPool(TEXT("defeat"), 1.5f);
    }
    else if (Phase == EWW3SoundtrackPhase::Combat || Phase == EWW3SoundtrackPhase::Losing)
    {
        PlayBuiltinPool(TEXT("combat"), 2.2f);
    }
    else
    {
        PlayBuiltinPool(TEXT("calm"), 2.2f);
    }
}

// ============================================================================
// Screen-Aware Scene Analyzer, Impulse System & Last Stand Detector
// ============================================================================

bool UWW3AudioSubsystem::EvaluateFactionLosing(float DeltaSeconds)
{
    if (!bHasSceneSnapshot || LastScene.bIsSandbox || LastScene.MatchTime < 12.0f)
    {
        return false;
    }

    LosingTracker.DropFlashRemaining = FMath::Max(0.f, LosingTracker.DropFlashRemaining - DeltaSeconds);
    LosingTracker.EvalAccum += DeltaSeconds;
    if (LosingTracker.EvalAccum < 1.25f)
    {
        return LosingTracker.bLastResult;
    }
    LosingTracker.EvalAccum = 0.f;

    const float MyHP = FMath::Max(0.f, LastScene.MyTotalHP);
    const float FoeHP = FMath::Max(0.f, LastScene.FoeTotalHP);

    if (LastScene.MyHQCount > 0) LosingTracker.bHadHQ = true;
    if (MyHP > LosingTracker.PeakTotalHP) LosingTracker.PeakTotalHP = MyHP;

    if (LosingTracker.LastSampleTime <= 0.f)
    {
        LosingTracker.LastSampleTime = SubsystemTimeSec;
        LosingTracker.PrevSampleHP = MyHP;
    }
    else if (SubsystemTimeSec - LosingTracker.LastSampleTime >= 5.0f)
    {
        if (LosingTracker.PrevSampleHP > 0.f && MyHP < LosingTracker.PrevSampleHP * 0.68f && FoeHP > MyHP * 1.1f)
        {
            LosingTracker.DropFlashRemaining = WW3SoundtrackConst::YTDwellLosingSec;
        }
        LosingTracker.PrevSampleHP = MyHP;
        LosingTracker.LastSampleTime = SubsystemTimeSec;
    }

    const bool bUnderHeat = (CombatIntensity >= 0.22f);
    const bool bLostHQ = (LosingTracker.bHadHQ && LastScene.MyHQCount == 0 && FoeHP > 0.f);
    const bool bDropCollapse = (LosingTracker.DropFlashRemaining > 0.f);
    const bool bDecimated = (LosingTracker.PeakTotalHP > 400.f && MyHP < LosingTracker.PeakTotalHP * 0.45f && FoeHP > MyHP * 1.25f);
    const bool bOutnumbered = (FoeHP > FMath::Max(800.f, MyHP * 2.1f));
    const bool bBaseCornered = ((LastScene.bHQLow || LastScene.MyBuildings <= 1) && MyHP < FoeHP * 0.9f && bUnderHeat);

    LosingTracker.bLastResult = bLostHQ || bDropCollapse || bDecimated || bOutnumbered || bBaseCornered;
    return LosingTracker.bLastResult;
}

void UWW3AudioSubsystem::RecomputeMoodFromScene()
{
    if (Phase == EWW3SoundtrackPhase::Menu) { LiveMood = EWW3SoundtrackMood::Menu; return; }
    if (Phase == EWW3SoundtrackPhase::Victory) { LiveMood = EWW3SoundtrackMood::Victory; return; }
    if (Phase == EWW3SoundtrackPhase::Defeat) { LiveMood = EWW3SoundtrackMood::Defeat; return; }
    if (Phase == EWW3SoundtrackPhase::Losing) { LiveMood = EWW3SoundtrackMood::Losing; return; }

    EWW3SoundtrackMood NewMood = EWW3SoundtrackMood::Calm;
    if (LastScene.ScrMyBldHit > 0 || LastScene.OffMyBldHit > 0 || ImpSiege >= 0.35f)
    {
        NewMood = EWW3SoundtrackMood::Siege;
    }
    else if (LastScene.ScrStrike > 0 || ImpStrike >= 0.40f || ScreenHeat >= 0.70f || (LastScene.ScrHeavy >= 4 && LastScene.ScrHit >= 4))
    {
        NewMood = EWW3SoundtrackMood::Climax;
    }
    else if (LastScene.ScrFoeBldHit > 0 || ImpPush >= 0.45f)
    {
        NewMood = EWW3SoundtrackMood::Push;
    }
    else if (Phase == EWW3SoundtrackPhase::Combat && (ScreenHeat >= 0.25f || CombatIntensity >= WW3SoundtrackConst::YTHotThreshold))
    {
        NewMood = EWW3SoundtrackMood::Battle;
    }
    else if (Phase == EWW3SoundtrackPhase::Combat && (ScreenHeat >= 0.05f || CombatIntensity >= WW3SoundtrackConst::YTCoolThreshold))
    {
        NewMood = EWW3SoundtrackMood::Skirmish;
    }
    else if (Phase == EWW3SoundtrackPhase::Calm && ((LastScene.ScrMyUnits >= 2 && LastScene.ScrFoeUnits >= 2) || LastScene.ScrStrike > 0 || ScreenHeat >= 0.12f || CombatIntensity >= 0.15f))
    {
        NewMood = EWW3SoundtrackMood::Tension;
    }
    LiveMood = NewMood;
}

void UWW3AudioSubsystem::UpdateBattleScene(const FWW3BattleSceneSnapshot& Snapshot)
{
    const int32 PrevStrikes = bHasSceneSnapshot ? LastScene.ScrStrike : 0;
    LastScene = Snapshot;
    bHasSceneSnapshot = true;

    if (Snapshot.ScrStrike > 0 && PrevStrikes == 0)
    {
        TriggerSceneSwell(1.16f, 5.5f);
    }

    // Exact rawScrHeat formula from ww3rts.pages.dev line 40122
    const float RawScrHeat = FMath::Clamp(
        Snapshot.ScrFire * 0.08f +
        Snapshot.ScrHit * 0.09f +
        Snapshot.ScrHeavy * 0.06f +
        Snapshot.ScrAir * 0.05f +
        Snapshot.ScrProj * 0.06f +
        Snapshot.ScrStrike * 0.45f +
        Snapshot.ScrMyBldHit * 0.35f +
        Snapshot.ScrFoeBldHit * 0.25f +
        ImpStrike * 0.45f +
        ImpSiege * 0.35f +
        ImpPush * 0.20f,
        0.f, 1.f);

    ScreenHeat = FMath::Clamp(
        RawScrHeat > ScreenHeat
            ? ScreenHeat + (RawScrHeat - ScreenHeat) * 0.35f
            : ScreenHeat + (RawScrHeat - ScreenHeat) * 0.14f,
        0.f, 1.f);
    if (RawScrHeat <= 0.f && ScreenHeat < 0.015f) ScreenHeat = 0.f;

    // Exact ytHeatTick accumulation from ww3rts.pages.dev line 40132
    float HeatInc = 0.f;
    if (Snapshot.ScrMyBldHit > 0 || Snapshot.OffMyBldHit > 0)
    {
        HeatInc = 0.16f;
    }
    else if (Snapshot.ScrStrike > 0)
    {
        HeatInc = 0.18f;
    }
    else if (Snapshot.ScrFire > 0.f || Snapshot.ScrHit > 0 || Snapshot.ScrProj > 0)
    {
        HeatInc = FMath::Min(0.14f, 0.03f + Snapshot.ScrFire * 0.016f + Snapshot.ScrHit * 0.018f + Snapshot.ScrProj * 0.012f);
    }
    else if (Snapshot.ScrFoeBldHit > 0)
    {
        HeatInc = 0.10f;
    }
    else if (Snapshot.OffMyHit > 0)
    {
        HeatInc = FMath::Min(0.045f, 0.012f + Snapshot.OffMyHit * 0.008f);
    }
    if (HeatInc > 0.f)
    {
        CombatIntensity = FMath::Clamp(CombatIntensity + HeatInc, 0.f, 1.f);
    }

    RecomputeMoodFromScene();
}

void UWW3AudioSubsystem::NotifySoundtrackEvent(EWW3SoundtrackEvent EventKind)
{
    switch (EventKind)
    {
        case EWW3SoundtrackEvent::BaseUnderAttack:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.65f, 0.f, 1.f);
            ImpSiege = FMath::Min(1.f, ImpSiege + 0.85f);
            TriggerSceneSwell(1.14f, 4.5f);
            break;
        case EWW3SoundtrackEvent::TroopsUnderFire:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.24f, 0.f, 1.f);
            break;
        case EWW3SoundtrackEvent::UnitLost:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.14f, 0.f, 1.f);
            ImpLoss = FMath::Min(1.f, ImpLoss + 0.35f);
            break;
        case EWW3SoundtrackEvent::EnemyDestroyed:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.18f, 0.f, 1.f);
            ImpPush = FMath::Min(1.f, ImpPush + 0.75f);
            TriggerSceneSwell(1.12f, 4.0f);
            break;
        case EWW3SoundtrackEvent::MajorStrike:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.25f, 0.f, 1.f);
            ImpStrike = FMath::Min(1.f, ImpStrike + 0.90f);
            TriggerSceneSwell(1.16f, 5.5f);
            break;
        case EWW3SoundtrackEvent::MajorVictoryMoment:
            TriggerMajorSwell(1.25f, 6.0f);
            break;
    }
    RecomputeMoodFromScene();
}

void UWW3AudioSubsystem::SetActiveFaction(FName InFactionKey)
{
    const FName Upper(*InFactionKey.ToString().ToUpper());
    if (Upper.IsNone() || Upper == ActiveFaction) return;
    ActiveFaction = Upper;

    // If currently in an active battle combat/losing YouTube track, switch smoothly to the new faction's soundtrack
    if (Phase == EWW3SoundtrackPhase::Combat && bYouTubeWant && !bYouTubeStandby)
    {
        EnterPhaseCombat(bManualCombatLock);
    }
    else if (Phase == EWW3SoundtrackPhase::Losing && bYouTubeWant && !bYouTubeStandby)
    {
        EnterPhaseLosing();
    }
    else if (const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction))
    {
        if (Phase != EWW3SoundtrackPhase::Menu)
        {
            ActivePlaylistLabel = Cfg->Label;
        }
    }
}

void UWW3AudioSubsystem::NotifyMatchStarted(FName PlayerFactionKey, bool bIsSandbox)
{
    ActiveFaction = FName(*PlayerFactionKey.ToString().ToUpper());
    CombatIntensity = 0.f;
    ScreenHeat = 0.f;
    ImpStrike = ImpSiege = ImpPush = ImpLoss = 0.f;
    bHasSceneSnapshot = false;
    LastScene = FWW3BattleSceneSnapshot();
    LastScene.bIsSandbox = bIsSandbox;
    LosingTracker.Reset();
    bManualCombatLock = false;
    LastMatchOutcome = 0;
    bHasInitializedMusic = true;
    bLastInMainMenu = false;

    if (!bActionMatching && bYouTubeEnabled && CanUseYouTube(ActiveFaction.ToString().ToLower()))
    {
        EnterPhaseCombat(false);
    }
    else
    {
        EnterPhaseCalm(false);
    }
}

void UWW3AudioSubsystem::NotifyBattlePaused(bool bPaused)
{
    if (bBattlePaused == bPaused) return;
    bBattlePaused = bPaused;
    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        if (bBattlePaused)
        {
            YouTubeHost->Pause();
        }
        else if (bYouTubeWant && !bYouTubeStandby && !bYouTubeUserPaused)
        {
            YouTubeHost->SetMuted(false);
            YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
            YouTubeHost->Play();
        }
    }
    ApplyMixVolumes();
}

// ============================================================================
// TickIntelligentSoundtrack
// ============================================================================

void UWW3AudioSubsystem::TickIntelligentSoundtrack(float DeltaSeconds, bool bInMainMenu, int32 MatchOutcome)
{
    SubsystemTimeSec += DeltaSeconds;

    // 1. Decay voice duck & swells cleanly
    if (VoiceDuckRemaining > 0.f)
    {
        VoiceDuckRemaining -= DeltaSeconds;
        if (VoiceDuckRemaining <= 0.f)
        {
            VoiceDuckMult = 1.0f;
            ApplyMixVolumes();
        }
    }
    if (SwellRemaining > 0.f)
    {
        SwellRemaining -= DeltaSeconds;
        if (SwellRemaining <= 0.f)
        {
            SwellMult = 1.0f;
            ApplyMixVolumes();
        }
    }

    // 2. Decay impulse accumulators (*= 0.88 every 0.5s, 1:1 ytAnalyzeScreen)
    ImpulseDecayAccum += DeltaSeconds;
    if (ImpulseDecayAccum >= 0.5f)
    {
        ImpulseDecayAccum -= 0.5f;
        auto DecayImp = [](float& V)
        {
            V *= 0.88f;
            if (V < 0.02f) V = 0.f;
        };
        DecayImp(ImpStrike);
        DecayImp(ImpSiege);
        DecayImp(ImpPush);
        DecayImp(ImpLoss);
    }

    // 3. Smooth YouTube fade ramp (2.2s crossfade or 0.6-0.8s track swap dip)
    if (!FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.005f))
    {
        const float Step = YouTubeFadeRate * DeltaSeconds;
        YouTubeFade = (YouTubeFade < YouTubeFadeTarget)
            ? FMath::Min(YouTubeFadeTarget, YouTubeFade + Step)
            : FMath::Max(YouTubeFadeTarget, YouTubeFade - Step);

        if (FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.005f))
        {
            YouTubeFade = YouTubeFadeTarget;
            if (bYouTubeFadingToStandby)
            {
                bYouTubeFadingToStandby = false;
                bYouTubeStandby = true;
                bYouTubePlaying = false;
                YouTubeFade = 1.0f;
                YouTubeFadeTarget = 1.0f;
                YouTubeStatusStr = TEXT("standby (calm)");
                if (YouTubeHost.IsValid())
                {
                    YouTubeHost->SetMuted(true);
                    YouTubeHost->Pause();
                }
            }
            else if (bPendingReloadAfterFadeOut)
            {
                bPendingReloadAfterFadeOut = false;
                const FString NextSlot = PendingSlotAfterFadeOut;
                const bool bForM = bPendingSlotForMenu;
                PendingSlotAfterFadeOut.Reset();
                StartYouTubeSlot(NextSlot, bForM, true);
            }
        }
    }

    // 4. Smooth asymmetric energy volume riding (matches ytTick lines 40199-40205)
    const float DesiredEnergy = ComputeDesiredEnergy();
    if (FMath::Abs(DesiredEnergy - EnergyMult) > 0.005f)
    {
        const float MaxStep = (DesiredEnergy > EnergyMult) ? (0.32f * DeltaSeconds) : (0.08f * DeltaSeconds);
        EnergyMult += FMath::Clamp(DesiredEnergy - EnergyMult, -MaxStep, MaxStep);
    }

    // 5. Periodic volume sync to YouTube player (~4 Hz) & load timeout watchdog
    LastYouTubeSyncAccum += DeltaSeconds;
    if (LastYouTubeSyncAccum >= 0.25f)
    {
        LastYouTubeSyncAccum = 0.f;
        SyncYouTubePlaybackAndVolume();

        // Watchdog: if YouTube player fails to become ready within 18s, fall back seamlessly to built-in score
        if (bYouTubeWant && !bYouTubeStandby && !bYouTubePlayerReady && YouTubeLoadStartedAtSec > 0.0)
        {
            if (FPlatformTime::Seconds() - YouTubeLoadStartedAtSec > WW3SoundtrackConst::YTLoadTimeoutSec)
            {
                FailedSlotAtSec.Add(LoadedYouTubeSlotKey, FPlatformTime::Seconds());
                YouTubeLoadStartedAtSec = 0.0;
                FallbackToBuiltin(TEXT("load timeout"));
            }
        }
    }

    // 6. Outcome / Main Menu / Battle Phase Transitions
    if (MatchOutcome != 0)
    {
        if (MatchOutcome != LastMatchOutcome)
        {
            LastMatchOutcome = MatchOutcome;
            EnterPhaseEnd(MatchOutcome > 0);
        }
        TickBuiltinDecks(DeltaSeconds);
        return;
    }
    LastMatchOutcome = 0;

    if (bInMainMenu)
    {
        if (!bHasInitializedMusic || !bLastInMainMenu || Phase != EWW3SoundtrackPhase::Menu)
        {
            bHasInitializedMusic = true;
            bLastInMainMenu = true;
            EnterPhaseMenu(false);
        }
        TickBuiltinDecks(DeltaSeconds);
        return;
    }

    // Transitioned from Menu -> Active Battle
    if (!bHasInitializedMusic || bLastInMainMenu || Phase == EWW3SoundtrackPhase::Menu)
    {
        bHasInitializedMusic = true;
        bLastInMainMenu = false;
        if (!bActionMatching && bYouTubeEnabled && CanUseYouTube(ActiveFaction.ToString().ToLower()))
        {
            EnterPhaseCombat(false);
        }
        else
        {
            EnterPhaseCalm(false);
        }
        TickBuiltinDecks(DeltaSeconds);
        return;
    }

    // 7. Live Battle Adaptive Transitions (Last Stand / Combat / Calm with hysteresis & dwell!)
    if (!bBattlePaused)
    {
        const FString FacSlot = ActiveFaction.ToString().ToLower();
        const bool bCanYTCombat = bYouTubeEnabled && CanUseYouTube(FacSlot);
        const bool bCanYTLosing = bYouTubeEnabled && CanUseYouTube(FacSlot + TEXT("_sad"));
        const float DwellSec = SubsystemTimeSec - PhaseEnteredAtSec;
        const bool bLosing = EvaluateFactionLosing(DeltaSeconds);

        if (bLosing && (bCanYTLosing || Phase != EWW3SoundtrackPhase::Losing))
        {
            if (Phase != EWW3SoundtrackPhase::Losing && !bYouTubeFadingToStandby && !(bManualCombatLock && DwellSec < 8.0f))
            {
                EnterPhaseLosing();
            }
        }
        else if (Phase == EWW3SoundtrackPhase::Losing && !bYouTubeFadingToStandby && DwellSec >= WW3SoundtrackConst::YTDwellLosingSec)
        {
            if (!bActionMatching || CombatIntensity >= WW3SoundtrackConst::YTHotThreshold)
            {
                EnterPhaseCombat(false);
            }
            else
            {
                EnterPhaseCalm(true);
            }
        }
        else if (bActionMatching && bCanYTCombat)
        {
            if (Phase == EWW3SoundtrackPhase::Calm && !bYouTubeFadingToStandby &&
                CombatIntensity >= WW3SoundtrackConst::YTHotThreshold &&
                (CombatIntensity >= WW3SoundtrackConst::YTUrgentThreshold || DwellSec >= WW3SoundtrackConst::YTDwellCalmSec))
            {
                EnterPhaseCombat(false);
            }
            else if (Phase == EWW3SoundtrackPhase::Combat && !bManualCombatLock && !bYouTubeFadingToStandby &&
                     CombatIntensity < WW3SoundtrackConst::YTCoolThreshold &&
                     DwellSec >= WW3SoundtrackConst::YTDwellCombatSec)
            {
                EnterPhaseCalm(true);
            }
        }
        else if (!bCanYTCombat)
        {
            // Pure built-in orchestral soundtrack adaptive state machine (ST thresholds: hot=0.35, cool=0.10, dwell=30s/60s)
            const float BuiltinDwell = SubsystemTimeSec - BuiltinPoolSinceSec;
            if (CurrentBuiltinPool == TEXT("calm") && CombatIntensity >= WW3SoundtrackConst::STHotThreshold && BuiltinDwell >= WW3SoundtrackConst::STDwellCalmSec)
            {
                Phase = EWW3SoundtrackPhase::Combat;
                PhaseEnteredAtSec = SubsystemTimeSec;
                PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::STCrossfadeSec);
            }
            else if (CurrentBuiltinPool == TEXT("combat") && CombatIntensity < WW3SoundtrackConst::STCoolThreshold && BuiltinDwell >= WW3SoundtrackConst::STDwellCombatSec)
            {
                Phase = EWW3SoundtrackPhase::Calm;
                PhaseEnteredAtSec = SubsystemTimeSec;
                PlayBuiltinPool(TEXT("calm"), WW3SoundtrackConst::STCrossfadeSec);
            }
            else if (ActiveBuiltinDeck < 0)
            {
                PlayBuiltinPool(CombatIntensity >= WW3SoundtrackConst::STHotThreshold ? TEXT("combat") : TEXT("calm"), 2.0f);
            }
        }

        RecomputeMoodFromScene();
    }

    TickBuiltinDecks(DeltaSeconds);
}

void UWW3AudioSubsystem::SyncYouTubePlaybackAndVolume()
{
    if (!YouTubeHost.IsValid() || !YouTubeHost->IsInitialized() || !bYouTubePlayerReady) return;
    if (!bYouTubeWant || bYouTubeStandby || bBattlePaused || bYouTubeUserPaused)
    {
        YouTubeHost->SetVolume(0);
        return;
    }
    const int32 TargetVol = ComputeYouTubeTargetVolume();
    YouTubeHost->SetMuted(TargetVol <= 0);
    YouTubeHost->SetVolume(TargetVol);
}

// ============================================================================
// YouTube JS Bridge Callbacks (GameThread)
// ============================================================================

void UWW3AudioSubsystem::HandleYouTubeApiReady()
{
    bYouTubeApiReady = true;
    bYouTubeApiFailed = false;
    UE_LOG(LogTemp, Display, TEXT("WW3_YT: YouTube IFrame API ready."));
}

void UWW3AudioSubsystem::HandleYouTubePlayerReady()
{
    bYouTubePlayerReady = true;
    YouTubeLoadStartedAtSec = 0.0;
    YouTubeStatusStr = TEXT("ready");
    if (!bYouTubeWant || bYouTubeStandby || bBattlePaused || bYouTubeUserPaused)
    {
        if (YouTubeHost.IsValid())
        {
            YouTubeHost->SetMuted(true);
            YouTubeHost->Pause();
        }
        return;
    }
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->Play();
    }
}

void UWW3AudioSubsystem::HandleYouTubeStateChange(int32 State, const FString& VideoId, const FString& Title)
{
    // YT.PlayerState: -1 UNSTARTED, 0 ENDED, 1 PLAYING, 2 PAUSED, 3 BUFFERING, 5 CUED
    if (!VideoId.IsEmpty())
    {
        if (VideoId != CurrentYouTubeVid)
        {
            CurrentYouTubeVid = VideoId;
            RecentVideoIds.Remove(VideoId);
            RecentVideoIds.Insert(VideoId, 0);
            if (RecentVideoIds.Num() > 8) RecentVideoIds.SetNum(8);
        }
    }
    if (!Title.IsEmpty())
    {
        CurrentYouTubeTitle = Title;
    }

    if (State == 1) // PLAYING
    {
        if (!bYouTubeWant || bYouTubeStandby || bBattlePaused || bYouTubeUserPaused)
        {
            if (YouTubeHost.IsValid()) YouTubeHost->Pause();
            bYouTubePlaying = false;
            return;
        }
        bYouTubePlaying = true;
        YouTubeStatusStr = TEXT("playing");
        if (bYouTubeCrossfadeInPending)
        {
            bYouTubeCrossfadeInPending = false;
            YouTubeFadeTarget = 1.0f;
            YouTubeFadeRate = 1.0f / WW3SoundtrackConst::YTCrossfadeSec;
            FadeOutBuiltinAll(WW3SoundtrackConst::YTCrossfadeSec);
        }
        else if (!bYouTubeFadingToStandby)
        {
            FadeOutBuiltinAll(0.8f);
        }
        SyncYouTubePlaybackAndVolume();
        UE_LOG(LogTemp, Display, TEXT("WW3_YT_PLAYING: [%s] %s (%s)"), *LoadedYouTubeSlotKey, *CurrentYouTubeTitle, *CurrentYouTubeVid);
    }
    else if (State == 2) // PAUSED
    {
        bYouTubePlaying = false;
        YouTubeStatusStr = bYouTubeStandby ? TEXT("standby (calm)") : (bBattlePaused ? TEXT("paused (battle)") : TEXT("paused"));
    }
    else if (State == 3) // BUFFERING
    {
        if (!bYouTubeStandby) YouTubeStatusStr = TEXT("loading");
    }
    else if (State == 0) // ENDED
    {
        bYouTubePlaying = false;
    }
}

void UWW3AudioSubsystem::HandleYouTubeError(int32 ErrorCode, const FString& VideoId)
{
    UE_LOG(LogTemp, Warning, TEXT("WW3_YT_ERROR: Code=%d Slot=%s Vid=%s — falling back cleanly to built-in orchestral soundtrack."),
        ErrorCode, *LoadedYouTubeSlotKey, *VideoId);
    FailedSlotAtSec.Add(LoadedYouTubeSlotKey, FPlatformTime::Seconds());
    FallbackToBuiltin(FString::Printf(TEXT("error %d"), ErrorCode));
}

void UWW3AudioSubsystem::HandleYouTubeApiError(const FString& Reason)
{
    UE_LOG(LogTemp, Warning, TEXT("WW3_YT_API_ERROR: %s — falling back to built-in orchestral soundtrack."), *Reason);
    bYouTubeApiFailed = true;
    YouTubeApiFailedAtSec = FPlatformTime::Seconds();
    FallbackToBuiltin(Reason);
}

// ============================================================================
// Player Soundtrack Controls & UI State
// ============================================================================

void UWW3AudioSubsystem::SoundtrackNextTrack()
{
    if (bYouTubeWant && bYouTubeStandby)
    {
        EnterPhaseCombat(true);
        return;
    }
    if (bYouTubeWant && bYouTubePlayerReady && YouTubeHost.IsValid())
    {
        bYouTubeUserPaused = false;
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->NextVideo();
        return;
    }
    const FString Pool = CurrentBuiltinPool.IsEmpty() ? (bLastInMainMenu ? TEXT("menu") : TEXT("calm")) : CurrentBuiltinPool;
    PlayBuiltinPool(Pool, 1.5f);
}

void UWW3AudioSubsystem::SoundtrackPrevTrack()
{
    if (bYouTubeWant && !bYouTubeStandby && bYouTubePlayerReady && YouTubeHost.IsValid())
    {
        bYouTubeUserPaused = false;
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->PrevVideo();
        return;
    }
    const FString Pool = CurrentBuiltinPool.IsEmpty() ? (bLastInMainMenu ? TEXT("menu") : TEXT("calm")) : CurrentBuiltinPool;
    PlayBuiltinPool(Pool, 1.5f);
}

void UWW3AudioSubsystem::SoundtrackTogglePlayPause()
{
    if (bYouTubeWant && bYouTubeStandby)
    {
        EnterPhaseCombat(true);
        return;
    }
    if (bYouTubeWant && YouTubeHost.IsValid() && bYouTubePlayerReady)
    {
        if (bYouTubePlaying)
        {
            bYouTubeUserPaused = true;
            bYouTubePlaying = false;
            YouTubeHost->Pause();
            YouTubeStatusStr = TEXT("paused");
        }
        else
        {
            bYouTubeUserPaused = false;
            YouTubeHost->SetMuted(false);
            YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
            YouTubeHost->Play();
        }
        return;
    }

    // Built-in deck play/pause toggle
    if (ActiveBuiltinDeck >= 0 && BuiltinDecks[ActiveBuiltinDeck].Comp)
    {
        const bool bPausedNow = BuiltinDecks[ActiveBuiltinDeck].Comp->bIsPaused;
        BuiltinDecks[ActiveBuiltinDeck].Comp->SetPaused(!bPausedNow);
        bYouTubeUserPaused = !bPausedNow;
    }
}

void UWW3AudioSubsystem::CycleSoundtrackMode()
{
    const EWW3SoundtrackMode Next = (SoundtrackMode == EWW3SoundtrackMode::Mix)
        ? EWW3SoundtrackMode::Orchestral
        : (SoundtrackMode == EWW3SoundtrackMode::Orchestral ? EWW3SoundtrackMode::Cultural : EWW3SoundtrackMode::Mix);
    SetSoundtrackMode(Next);
}

void UWW3AudioSubsystem::SetSoundtrackMode(EWW3SoundtrackMode NewMode)
{
    if (SoundtrackMode == NewMode) return;
    SoundtrackMode = NewMode;
    SaveSoundtrackPreferences();

    const FString FacSlot = ActiveFaction.ToString().ToLower();
    FailedSlotAtSec.Remove(FacSlot);
    FailedSlotAtSec.Remove(FacSlot + TEXT("_sad"));

    if (bYouTubeWant && !bYouTubeStandby && Phase != EWW3SoundtrackPhase::Menu)
    {
        const FString TargetSlot = (Phase == EWW3SoundtrackPhase::Losing) ? (FacSlot + TEXT("_sad")) : FacSlot;
        StartYouTubeSlot(TargetSlot, false, false);
    }
}

void UWW3AudioSubsystem::SetYouTubeSoundtrackEnabled(bool bEnabled)
{
    if (bYouTubeEnabled == bEnabled) return;
    bYouTubeEnabled = bEnabled;
    SaveSoundtrackPreferences();

    bYouTubeApiFailed = false;
    FailedSlotAtSec.Empty();

    if (!bYouTubeEnabled)
    {
        FallbackToBuiltin(TEXT("disabled"));
    }
    else
    {
        if (Phase == EWW3SoundtrackPhase::Menu) EnterPhaseMenu(true);
        else if (Phase == EWW3SoundtrackPhase::Losing) EnterPhaseLosing();
        else if (Phase == EWW3SoundtrackPhase::Combat || !bActionMatching) EnterPhaseCombat(false);
        else EnterPhaseCalm(false);
    }
}

void UWW3AudioSubsystem::SetActionMatchingEnabled(bool bEnabled)
{
    if (bActionMatching == bEnabled) return;
    bActionMatching = bEnabled;
    SaveSoundtrackPreferences();

    bManualCombatLock = false;
    if (Phase != EWW3SoundtrackPhase::Menu && Phase != EWW3SoundtrackPhase::Victory && Phase != EWW3SoundtrackPhase::Defeat)
    {
        if (!bActionMatching && bYouTubeEnabled)
        {
            EnterPhaseCombat(false);
        }
        else if (bActionMatching && CombatIntensity < WW3SoundtrackConst::YTHotThreshold && Phase == EWW3SoundtrackPhase::Combat)
        {
            EnterPhaseCalm(true);
        }
    }
}

void UWW3AudioSubsystem::ToggleYouTubeVideoOverlay()
{
    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->SetVideoExpanded(!YouTubeHost->IsVideoExpanded());
    }
}

void UWW3AudioSubsystem::SetYouTubeVideoOverlayVisible(bool bVisible)
{
    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->SetVisibleInViewport(bVisible);
    }
}

FString UWW3AudioSubsystem::GetCurrentFactionCultName() const
{
    if (const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction))
    {
        if (!Cfg->CultName.IsEmpty()) return Cfg->CultName;
    }
    return TEXT("Cultural");
}

FString UWW3AudioSubsystem::GetModeDisplayLabel() const
{
    if (SoundtrackMode == EWW3SoundtrackMode::Orchestral) return TEXT("Orchestral");
    if (SoundtrackMode == EWW3SoundtrackMode::Cultural) return GetCurrentFactionCultName();
    return TEXT("Mix");
}

FString UWW3AudioSubsystem::MoodToDisplayTag(EWW3SoundtrackMood M)
{
    switch (M)
    {
        case EWW3SoundtrackMood::Menu:     return TEXT("Menu");
        case EWW3SoundtrackMood::Calm:     return TEXT("Calm");
        case EWW3SoundtrackMood::Tension:  return TEXT("Tension");
        case EWW3SoundtrackMood::Skirmish: return TEXT("Skirmish");
        case EWW3SoundtrackMood::Battle:   return TEXT("Combat");
        case EWW3SoundtrackMood::Push:     return TEXT("Assault");
        case EWW3SoundtrackMood::Climax:   return TEXT("Climax");
        case EWW3SoundtrackMood::Siege:    return TEXT("Base Siege");
        case EWW3SoundtrackMood::Losing:   return TEXT("Last Stand");
        case EWW3SoundtrackMood::Victory:  return TEXT("Victory");
        case EWW3SoundtrackMood::Defeat:   return TEXT("Defeat");
        default:                           return TEXT("Score");
    }
}

FWW3SoundtrackUIState UWW3AudioSubsystem::GetSoundtrackUIState() const
{
    FWW3SoundtrackUIState Out;
    Out.Phase = Phase;
    Out.Mood = LiveMood;
    Out.Mode = SoundtrackMode;
    Out.FactionKey = ActiveFaction;
    Out.CultName = GetCurrentFactionCultName();
    Out.PlaylistLabel = ActivePlaylistLabel;
    Out.MoodTag = MoodToDisplayTag(LiveMood);
    Out.bYouTubeEnabled = bYouTubeEnabled;
    Out.bActionMatching = bActionMatching;
    Out.bYouTubePlaying = bYouTubePlaying && !bYouTubeStandby;
    Out.bYouTubeStandby = bYouTubeStandby;
    Out.bUserPaused = bYouTubeUserPaused;
    Out.bVideoExpanded = YouTubeHost.IsValid() && YouTubeHost->IsVideoExpanded();
    Out.bUsingFallback = !bYouTubeWant && bYouTubeEnabled;
    Out.bInMainMenu = (Phase == EWW3SoundtrackPhase::Menu);
    Out.Heat = CombatIntensity;
    Out.ScreenHeat = ScreenHeat;
    Out.Energy = EnergyMult;

    if (Out.bYouTubePlaying)
    {
        Out.TrackTitle = CurrentYouTubeTitle.IsEmpty() ? ActivePlaylistLabel : CurrentYouTubeTitle;
        Out.StatusText = FString::Printf(TEXT("%s (%s): %s"), *Out.MoodTag, *ActivePlaylistLabel, *Out.TrackTitle);
    }
    else if (bYouTubeWant && !bYouTubeStandby)
    {
        Out.TrackTitle = CurrentYouTubeTitle.IsEmpty() ? FString::Printf(TEXT("Loading %s..."), *ActivePlaylistLabel) : CurrentYouTubeTitle;
        Out.StatusText = FString::Printf(TEXT("%s (%s)"), *ActivePlaylistLabel, *YouTubeStatusStr);
    }
    else
    {
        if (const FBuiltinTrackInfo* BInfo = BuiltinTrackById.Find(CurrentBuiltinTrackId))
        {
            Out.TrackTitle = BInfo->Title;
            Out.TrackAuthor = BInfo->Author;
        }
        else
        {
            Out.TrackTitle = TEXT("Orchestral Score");
        }
        if (bYouTubeStandby)
        {
            Out.StatusText = FString::Printf(TEXT("%s (%s) · %s ready"), *Out.MoodTag, *Out.TrackTitle, *ActivePlaylistLabel);
        }
        else
        {
            Out.StatusText = FString::Printf(TEXT("%s · %s — %s"), *Out.MoodTag, *Out.TrackTitle, *Out.TrackAuthor);
        }
    }
    return Out;
}

// ============================================================================
// Ambience, TickAudio, VO & SFX
// ============================================================================

void UWW3AudioSubsystem::UpdateAmbience(float DeltaSeconds, bool bInMainMenu, bool bIsRaining)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const float BaseAmb = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f) * (bInMainMenu ? 0.45f : 1.f);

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

    const float RumbleVol = BaseAmb * FMath::Lerp(0.18f, 0.95f, FMath::Max(CombatIntensity, ScreenHeat));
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
    const float SafeDt = FMath::Clamp(DeltaSeconds, 0.001f, 0.25f);
    CombatIntensity = FMath::Max(0.f, CombatIntensity - SafeDt * WW3SoundtrackConst::HeatDecayPerSec);
    VOCooldown = FMath::Max(0.f, VOCooldown - SafeDt);
    RifleSFXCooldown = FMath::Max(0.f, RifleSFXCooldown - SafeDt);
    HeavySFXCooldown = FMath::Max(0.f, HeavySFXCooldown - SafeDt);
    BoomSFXCooldown = FMath::Max(0.f, BoomSFXCooldown - SafeDt);
    EngineCooldown = FMath::Max(0.f, EngineCooldown - SafeDt);

    if (ActiveVORemaining > 0.f)
    {
        ActiveVORemaining -= SafeDt;
        if (ActiveVORemaining <= 0.f && ActiveVOComponent)
        {
            ActiveVOComponent->FadeOut(0.04f, 0.f);
            ActiveVOComponent = nullptr;
        }
    }

    TickIntelligentSoundtrack(SafeDt, bInMainMenu, MatchOutcome);
    UpdateAmbience(SafeDt, bInMainMenu, bIsRaining);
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
        // Voice ducking: smoothly duck music to 0.84x while unit/commander speaks (1:1 ytDuck)
        TriggerVoiceDuck(ActiveVORemaining + 0.35f);
    }
}

void UWW3AudioSubsystem::PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume)
{
    const bool bUrgent = (VoiceKind == TEXT("base_attack") || VoiceKind == TEXT("msl") || VoiceKind == TEXT("town_taken") || VoiceKind == TEXT("town_lost") || VoiceKind == TEXT("hab"));
    if (!bUrgent && VOCooldown > 0.f) return;

    const FString FK = FactionKey.ToString().ToUpper();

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
    const bool bBuiltinPlaying = (ActiveBuiltinDeck >= 0 && BuiltinDecks[ActiveBuiltinDeck].Comp && BuiltinDecks[ActiveBuiltinDeck].Comp->IsPlaying());
    return FString::Printf(
        TEXT("Phase=%d Mood=%s Mode=%s Fac=%s YTOn=%d YTPlay=%d YTStandby=%d BuiltinPlay=%d CatalogFac=%d CatalogTrk=%d Heat=%.2f ScrHeat=%.2f Energy=%.2f Duck=%.2f Swell=%.2f Cached=%d Missing=%d"),
        (int32)Phase,
        *MoodToDisplayTag(LiveMood),
        *GetModeDisplayLabel(),
        *ActiveFaction.ToString(),
        bYouTubeEnabled ? 1 : 0,
        bYouTubePlaying ? 1 : 0,
        bYouTubeStandby ? 1 : 0,
        bBuiltinPlaying ? 1 : 0,
        FactionCatalog.Num(),
        TotalCuratedTrackCount,
        CombatIntensity,
        ScreenHeat,
        EnergyMult,
        VoiceDuckMult,
        SwellMult,
        SoundCache.Num(),
        MissingPaths.Num());
}
