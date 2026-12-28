#include "WW3AudioSubsystem.h"
#include "WW3SoundtrackBridge.h"
#include "WW3RTSAudioModule.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundConcurrency.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace WW3SoundtrackConst
{
    // Cohesive AAA film-score intelligent soundtrack constants
    static constexpr float YTHotThreshold    = 0.28f;
    static constexpr float YTUrgentThreshold = 0.56f;
    static constexpr float YTCoolThreshold   = 0.08f;
    static constexpr float YTDwellCalmSec    = 14.0f;
    static constexpr float YTDwellCombatSec  = 45.0f;
    static constexpr float YTDwellLosingSec  = 24.0f;
    static constexpr float YTCrossfadeSec    = 2.2f;
    static constexpr float YTLoadTimeoutSec  = 15.0f;
    static constexpr double YTRetryCooldownSec = 35.0;
    static constexpr int32 MaxConsecutiveYouTubeFailures = 6;
    static constexpr double YouTubeTrackTransitionGraceSec = 3.5;

    static constexpr float STHotThreshold    = 0.35f;
    static constexpr float STCoolThreshold   = 0.10f;
    static constexpr float STDwellCalmSec    = 14.0f;
    static constexpr float STDwellCombatSec  = 45.0f;
    static constexpr float STCrossfadeSec    = 3.0f;

    static constexpr float MinTrackDwellSec             = 75.0f;  // minimum hold time before an automatic tier shift may cut a track
    static constexpr float EmergencyOverrideCooldownSec = 45.0f;  // cooldown between Superweapon / HQ<45% emergency overrides
    static constexpr float IntensityDecayTauSec         = 10.0f;  // 10-second EMA decay time constant
    static constexpr float MaxIntensityGainPerSec       = 0.28f;  // clamps 1-frame MassCombatEvent floods
    static constexpr float IntensityEscalateSec         = 12.0f;  // smooth escalation dwell
    static constexpr float IntensityDowngradeSec        = 20.0f;  // smooth downgrade dwell
    static constexpr float CombatDuckFloor              = 0.82f;  // gentle cinema ducking floor (never 0.55x pumping)
    static constexpr float YouTubeSyncRampSec           = 0.08f;  // ~12 Hz during fades/ducks
    static constexpr float YouTubeSyncSteadySec         = 0.125f; // 8 Hz steady-state smooth riding
    static constexpr float YTFadeOutPauseSec            = 1.0f;   // smooth fade-out before pausing YouTube
    static constexpr float VoiceDuckAttackPerSec        = 8.0f;   // fast smooth voice duck attack
    static constexpr float VoiceDuckReleasePerSec       = 1.8f;   // smooth voice duck release
    static constexpr float SwellReleasePerSec           = 0.65f;  // smooth scene swell release
}

void UWW3AudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);

    CombatIntensity = 0.f;
    ScreenHeat = 0.f;
    EnergyMult = 1.f;
    VoiceDuckMult = 1.f;
    VoiceDuckTarget = 1.f;
    VoiceDuckRemaining = 0.f;
    SwellMult = 1.f;
    SwellRemaining = 0.f;
    LastSceneSwellAtSec = -99.f;

    YouTubeFade = 0.05f;
    YouTubeFadeTarget = 0.05f;
    YouTubeFadeRate = 0.5f;
    bYouTubeFadingToStandby = false;
    bYouTubeFadingOutToPause = false;
    bPendingYouTubeShutdownAfterFade = false;
    bYouTubeCrossfadeInPending = false;
    bYouTubeDualDeckCrossfadePending = false;
    bPendingReloadAfterFadeOut = false;

    ActiveIntensityTier = 0;
    IntensityTierEnteredAtSec = 0.f;
    LastYouTubeIntensitySwapAtSec = -99.f;
    BuiltinPitchCurrent = 1.0f;
    LastYouTubeSyncAccum = 0.f;
    YouTubeWatchdogAccum = 0.f;
    SmoothedWarzoneBedGain = 0.f;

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
    TrackStartedAtSec = 0.f;
    LastEmergencyOverrideAtSec = -99.f;
    bPendingSuperweaponOverride = false;
    MajorStrikeDuckUntilSec = -99.f;
    CinemaDuckHoldUntilSec = -99.f;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();
    SmoothedYouTubeLinearVol = -1.f;
    LastTickDeltaSec = 0.033f;
    CombatIntensityGainThisFrame = 0.f;
    ConsecutiveYouTubeFailures = 0;
    YouTubeTrackTransitionGraceUntil = 0.0;
    SessionBadVideoIds.Empty();

    CurrentMood = EWW3MusicMood::None;
    Phase = EWW3SoundtrackPhase::Menu;
    LiveMood = EWW3SoundtrackMood::Menu;
    BuiltinDecks.Reset();
    BuiltinDecks.SetNum(2);
    ActiveBuiltinDeck = -1;
    bHasInitializedMusic = false;
    bHasSceneSnapshot = false;
    bYouTubeEnabled = true;
    bBattlePaused = false;
    AmbiencePauseFade = 1.f;
    bLastAmbInMainMenu = true;
    LastMatchOutcome = 0;
    LosingTracker.Reset();

    JSBridge = NewObject<UWW3SoundtrackJSBridge>(this);
    if (JSBridge)
    {
        JSBridge->SetOwner(this);
    }

    // Reusable 3D spatial attenuation & concurrency rules to prevent combat audio clipping and voice starvation
    CombatAttenuation = NewObject<USoundAttenuation>(this);
    if (CombatAttenuation)
    {
        CombatAttenuation->Attenuation.bAttenuate = true;
        CombatAttenuation->Attenuation.bSpatialize = true;
        CombatAttenuation->Attenuation.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
        CombatAttenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
        CombatAttenuation->Attenuation.AttenuationShapeExtents = FVector(900.f, 0.f, 0.f);
        CombatAttenuation->Attenuation.FalloffDistance = 9500.f;
        CombatAttenuation->Attenuation.FalloffMode = ENaturalSoundFalloffMode::Silent;
        CombatAttenuation->Attenuation.dBAttenuationAtMax = -48.f;
    }

    CombatConcurrency = NewObject<USoundConcurrency>(this);
    if (CombatConcurrency)
    {
        CombatConcurrency->Concurrency.MaxCount = 14;
        CombatConcurrency->Concurrency.bLimitToOwner = false;
        CombatConcurrency->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
    }

    LoadSoundtrackCatalog();
    LoadSoundtrackPreferences();
    InitCombatAudioPipeline();
    PreloadCoreAudioAssets();
}

void UWW3AudioSubsystem::PreloadCoreAudioAssets()
{
    if (IsRunningCommandlet() || !FApp::CanEverRender() || !GEngine || !GEngine->UseSound()) return;

    // Preload UI cues so clicks/alerts never hitch
    LoadSoundCached(TEXT("/Game/Audio/SFX/ui_click"));
    LoadSoundCached(TEXT("/Game/Audio/SFX/ui_confirm"));
    LoadSoundCached(TEXT("/Game/Audio/SFX/ui_alert"));
    LoadSoundCached(TEXT("/Game/Audio/SFX/ui_capture"));

    // Preload core combat weapon & explosion SFX so mid-combat shots never trigger FlushAsyncLoading / buffer underruns
    for (int32 i = 1; i <= 6; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_rifle_%d"), i));
    for (int32 i = 1; i <= 4; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_mg_%d"), i));
    for (int32 i = 1; i <= 3; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_cannon_%d"), i));
    for (int32 i = 1; i <= 3; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_rocket_%d"), i));
    for (int32 i = 1; i <= 4; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_boomS_%d"), i));
    for (int32 i = 1; i <= 3; ++i) LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_boomL_%d"), i));

    // Preload ambience, vehicle engines, and immediate main menu orchestral score
    LoadSoundCached(TEXT("/Game/Audio/Music/wind"));
    LoadSoundCached(TEXT("/Game/Audio/Music/rumble"));
    LoadSoundCached(TEXT("/Game/Audio/Music/rain"));
    LoadSoundCached(TEXT("/Game/Audio/Music/tank"));
    LoadSoundCached(TEXT("/Game/Audio/Music/truck"));
    LoadSoundCached(TEXT("/Game/Audio/Music/jet"));
    LoadSoundCached(TEXT("/Game/Audio/Music/heli"));
    LoadSoundCached(TEXT("/Game/Audio/Music/menu-02"));
    LoadSoundCached(TEXT("/Game/Audio/Music/menu-04"));
    LoadSoundCached(TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_01"));
    LoadSoundCached(TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_02"));
    LoadSoundCached(TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_03"));
    LoadSoundCached(TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_04"));

    PreloadRealismAudioAssets();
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

    auto ReleaseComp = [](TObjectPtr<UAudioComponent>& Comp)
    {
        if (IsValid(Comp.Get()))
        {
            Comp->SetPaused(false);
            Comp->Stop();
            if (Comp->IsRegistered())
            {
                Comp->UnregisterComponent();
            }
            Comp->DestroyComponent();
        }
        Comp = nullptr;
    };
    for (FBuiltinDeck& Deck : BuiltinDecks)
    {
        ReleaseComp(Deck.Comp);
        Deck = FBuiltinDeck();
    }
    BuiltinDecks.Empty();
    ActiveBuiltinDeck = -1;
    ReleaseComp(WindComponent);
    ReleaseComp(RumbleComponent);
    ReleaseComp(RainComponent);
    ReleaseComp(WarzoneBedComp);
    ReleaseComp(ActiveVOComponent);

    ShutdownCombatAudioPipeline();
    CombatAttenuation = nullptr;
    CombatConcurrency = nullptr;
    SoundCache.Empty();
    MissingPaths.Empty();
    VoiceSheets.Empty();
    FactionCatalog.Empty();
    BuiltinPools.Empty();
    BuiltinTrackById.Empty();
    CustomYouTubeUrls.Empty();
    Super::Deinitialize();
}

void UWW3AudioSubsystem::LoadSoundtrackCatalog()
{
    FactionCatalog.Empty();
    BuiltinPools.Empty();
    BuiltinTrackById.Empty();
    FactionCultGainDb.Empty();
    TrackGainDbOverrides.Empty();
    TrackLoudnessLufsOverrides.Empty();
    MainMenuPlaylistId.Reset();
    MainMenuSeedVid = TEXT("FXLY_5xaYFo");
    MainMenuPlaylistLabel = TEXT("Strategic Command Orchestral");
    MainMenuPlaylistVids = {
        TEXT("FXLY_5xaYFo"), TEXT("hKRUPYrAQoE"), TEXT("cXOanvv4plU"), TEXT("xeRwBiu4wfQ"),
        TEXT("GXFSK0ogeg4"), TEXT("jIxas0a-KgM"), TEXT("95obkJqXj2c"), TEXT("E53mX2SwsG4"),
        TEXT("ORZqoq1zQAY"), TEXT("_hFR5MFBLH0"), TEXT("7okulqWTP2Q"), TEXT("ek7OE8KJDbw"),
        TEXT("SmAyJvdOBWU"), TEXT("XAEDIbJfSDQ"), TEXT("wgI8A4orFSg"), TEXT("OVnxU0dXztw")
    };
    CatalogTargetLufs = -16.0f;
    CatalogOrchGainDb = 1.5f;
    CatalogCultGainDb = -3.5f;
    TotalCuratedTrackCount = 0;

    // Seed built-in fallback tracks first so even if JSON is absent, native score works
    auto AddBuiltin = [this](const TCHAR* Id, const TCHAR* Pool, const TCHAR* AssetPathOverride, const TCHAR* Title, const TCHAR* Author, float Dur, float LoudnessLufs)
    {
        FBuiltinTrackInfo Info;
        Info.Id = Id;
        Info.Pool = Pool;
        Info.AssetPath = AssetPathOverride ? FString(AssetPathOverride) : FString::Printf(TEXT("/Game/Audio/Music/%s"), Id);
        Info.Title = Title;
        Info.Author = Author;
        Info.DurationSec = Dur;
        Info.LoudnessLufs = LoudnessLufs;
        Info.bHasLoudnessLufs = true;
        BuiltinPools.FindOrAdd(Info.Pool).Add(Info);
        BuiltinTrackById.Add(Info.Id, Info);
    };

    const FString CatPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_soundtrack_catalog.json"));
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *CatPath))
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_SOUNDTRACK: Catalog not found at %s — using built-in fallback."), *CatPath);
        AddBuiltin(TEXT("wave7-calm-01"), TEXT("calm"), TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_01"), TEXT("Tactical Briefing — Sector Alpha"), TEXT("WW3 Tactical Score"), 160.0f, -18.f);
        AddBuiltin(TEXT("wave7-calm-02"), TEXT("calm"), TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_02"), TEXT("Satellite Recon — Night Watch"), TEXT("WW3 Tactical Score"), 160.0f, -18.f);
        AddBuiltin(TEXT("wave7-calm-03"), TEXT("calm"), TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_03"), TEXT("Forward Command — Operations"), TEXT("WW3 Tactical Score"), 160.0f, -18.f);
        AddBuiltin(TEXT("wave7-calm-04"), TEXT("calm"), TEXT("/Game/Audio/Music/Wave7/MUS_WW3_Calm_Briefing_04"), TEXT("Strategic Readiness — Gulf Theater"), TEXT("WW3 Tactical Score"), 160.0f, -18.f);
        AddBuiltin(TEXT("menu-02"), TEXT("menu"), nullptr, TEXT("The Fall of Arcana"), TEXT("Matthew Pablo"), 147.4f, -18.f);
        AddBuiltin(TEXT("menu-04"), TEXT("menu"), nullptr, TEXT("Epic Orchestral Fantasy Theme"), TEXT("Markus Lindner"), 101.4f, -18.f);
        AddBuiltin(TEXT("calm-01"), TEXT("calm"), nullptr, TEXT("Conflict"), TEXT("Alexandr Zhelanov"), 220.7f, -20.f);
        AddBuiltin(TEXT("calm-02"), TEXT("calm"), nullptr, TEXT("Enemy Spotted"), TEXT("Alexandr Zhelanov"), 168.0f, -20.f);
        AddBuiltin(TEXT("calm-03"), TEXT("calm"), nullptr, TEXT("Tabuk"), TEXT("Kevin MacLeod"), 156.5f, -20.f);
        AddBuiltin(TEXT("calm-05"), TEXT("calm"), nullptr, TEXT("Impending Boom"), TEXT("Kevin MacLeod"), 153.9f, -20.f);
        AddBuiltin(TEXT("combat-01"), TEXT("combat"), nullptr, TEXT("Dream Raid"), TEXT("Matthew Pablo"), 235.4f, -18.f);
        AddBuiltin(TEXT("combat-02"), TEXT("combat"), nullptr, TEXT("Tactical Pursuit"), TEXT("Matthew Pablo"), 127.4f, -18.f);
        AddBuiltin(TEXT("combat-05"), TEXT("combat"), nullptr, TEXT("Howitzer"), TEXT("joeBaxterWebb"), 144.1f, -18.f);
        AddBuiltin(TEXT("combat-06"), TEXT("combat"), nullptr, TEXT("Act of War"), TEXT("Alexandr Zhelanov"), 96.1f, -18.f);
        AddBuiltin(TEXT("combat-09"), TEXT("combat"), nullptr, TEXT("Black Vortex"), TEXT("Kevin MacLeod"), 166.9f, -18.f);
        AddBuiltin(TEXT("combat-11"), TEXT("combat"), nullptr, TEXT("Curse of the Scarab"), TEXT("Kevin MacLeod"), 325.5f, -18.f);
        AddBuiltin(TEXT("victory-01"), TEXT("victory"), nullptr, TEXT("Egmont Overture Finale"), TEXT("Kevin MacLeod"), 100.3f, -18.f);
        AddBuiltin(TEXT("defeat-02"), TEXT("defeat"), nullptr, TEXT("Death of Kings"), TEXT("Kevin MacLeod"), 143.7f, -18.f);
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
        FString LoadedList;
        (*MenuObj)->TryGetStringField(TEXT("list"), LoadedList);
        // Never allow algorithmic YouTube RD... radio recommendations
        if (!LoadedList.IsEmpty() && !LoadedList.StartsWith(TEXT("RD")))
        {
            MainMenuPlaylistId = LoadedList;
        }
        else
        {
            MainMenuPlaylistId.Reset();
        }
        (*MenuObj)->TryGetStringField(TEXT("vid"), MainMenuSeedVid);
        (*MenuObj)->TryGetStringField(TEXT("label"), MainMenuPlaylistLabel);
        TArray<FString> ParsedMenuVids;
        ReadStrArr(*MenuObj, TEXT("menuPlaylist"), ParsedMenuVids);
        if (ParsedMenuVids.Num() > 0)
        {
            MainMenuPlaylistVids = MoveTemp(ParsedMenuVids);
        }
    }

    const TSharedPtr<FJsonObject>* NormObj = nullptr;
    if (Root->TryGetObjectField(TEXT("audioNormalization"), NormObj) && NormObj && NormObj->IsValid())
    {
        double NumVal = 0.0;
        if ((*NormObj)->TryGetNumberField(TEXT("targetLufs"), NumVal)) CatalogTargetLufs = (float)NumVal;
        if ((*NormObj)->TryGetNumberField(TEXT("orchGainDb"), NumVal)) CatalogOrchGainDb = (float)NumVal;
        if ((*NormObj)->TryGetNumberField(TEXT("cultGainDb"), NumVal)) CatalogCultGainDb = (float)NumVal;

        const TSharedPtr<FJsonObject>* FacGainObj = nullptr;
        if ((*NormObj)->TryGetObjectField(TEXT("factionCultGainDb"), FacGainObj) && FacGainObj && FacGainObj->IsValid())
        {
            for (const auto& Pair : (*FacGainObj)->Values)
            {
                if (Pair.Value.IsValid() && Pair.Value->Type == EJson::Number)
                {
                    FactionCultGainDb.Add(FName(*FString(*Pair.Key).ToUpper()), (float)Pair.Value->AsNumber());
                }
            }
        }

        const TSharedPtr<FJsonObject>* TracksNormObj = nullptr;
        if ((*NormObj)->TryGetObjectField(TEXT("tracks"), TracksNormObj) && TracksNormObj && TracksNormObj->IsValid())
        {
            for (const auto& Pair : (*TracksNormObj)->Values)
            {
                if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object) continue;
                const TSharedPtr<FJsonObject> TMeta = Pair.Value->AsObject();
                double MetaVal = 0.0;
                if (TMeta->TryGetNumberField(TEXT("gainDb"), MetaVal))
                {
                    TrackGainDbOverrides.Add(FString(Pair.Key), (float)MetaVal);
                }
                if (TMeta->TryGetNumberField(TEXT("loudnessLufs"), MetaVal))
                {
                    TrackLoudnessLufsOverrides.Add(FString(Pair.Key), (float)MetaVal);
                }
            }
        }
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
            double GainDbVal = 0.0;
            if (TObj->TryGetNumberField(TEXT("gainDb"), GainDbVal))
            {
                Info.GainDb = (float)GainDbVal;
                Info.bHasExplicitGainDb = true;
            }
            double LufsVal = -18.0;
            if (TObj->TryGetNumberField(TEXT("loudnessLufs"), LufsVal))
            {
                Info.LoudnessLufs = (float)LufsVal;
                Info.bHasLoudnessLufs = true;
            }
            if (!Info.Id.IsEmpty() && !Info.Pool.IsEmpty())
            {
                BuiltinPools.FindOrAdd(Info.Pool).Add(Info);
                BuiltinTrackById.Add(Info.Id, Info);
            }
        }
    }

    UE_LOG(LogTemp, Display, TEXT("WW3_SOUNDTRACK_LOADED: Factions=%d CuratedYouTubeTracks=%d BuiltinTracks=%d MenuPlaylistVids=%d"),
        FactionCatalog.Num(), TotalCuratedTrackCount, BuiltinTrackById.Num(), MainMenuPlaylistVids.Num());
}

void UWW3AudioSubsystem::LoadSoundtrackPreferences()
{
    CustomYouTubeUrls.Empty();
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

    const TSharedPtr<FJsonObject>* CustomObj = nullptr;
    if (Obj->TryGetObjectField(TEXT("customUrls"), CustomObj) && CustomObj && CustomObj->IsValid())
    {
        for (const auto& Pair : (*CustomObj)->Values)
        {
            if (Pair.Value.IsValid() && Pair.Value->Type == EJson::String)
            {
                const FString NormKey = NormalizeCustomSlotKey(FString(Pair.Key));
                const FString RawVal = Pair.Value->AsString().TrimStartAndEnd();
                FString DummyVid, DummyList;
                if (!NormKey.IsEmpty() && !RawVal.IsEmpty() && ParseYouTubeUrl(RawVal, DummyVid, DummyList))
                {
                    CustomYouTubeUrls.Add(NormKey, RawVal);
                }
            }
        }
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

    if (CustomYouTubeUrls.Num() > 0)
    {
        TSharedRef<FJsonObject> CustomObj = MakeShared<FJsonObject>();
        for (const TPair<FString, FString>& Pair : CustomYouTubeUrls)
        {
            if (!Pair.Key.IsEmpty() && !Pair.Value.IsEmpty())
            {
                CustomObj->SetStringField(Pair.Key, Pair.Value);
            }
        }
        if (CustomObj->Values.Num() > 0)
        {
            Obj->SetObjectField(TEXT("customUrls"), CustomObj);
        }
    }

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
    if (Upper == TEXT("EU"))
    {
        if (const FFactionSoundtrackConfig* US = FactionCatalog.Find(TEXT("US"))) return US;
        if (const FFactionSoundtrackConfig* GB = FactionCatalog.Find(TEXT("GB"))) return GB;
    }
    if (const FFactionSoundtrackConfig* US = FactionCatalog.Find(TEXT("US"))) return US;
    if (const FFactionSoundtrackConfig* GB = FactionCatalog.Find(TEXT("GB"))) return GB;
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
        if (CombatSFXSubmix && AssetPath.StartsWith(TEXT("/Game/Audio/SFX/sfx_")))
        {
            S->bEnableBaseSubmix = true;
            S->SoundSubmixObject = CombatSFXSubmix;
        }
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
                    Sp.DurationSec = FMath::Clamp((float)Pair[1]->AsNumber(), 0.25f, 6.5f);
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

void UWW3AudioSubsystem::PreloadFactionVoiceSheets(FName FactionKey)
{
    const FString FK = FactionKey.ToString().ToUpper();
    if (FK.IsEmpty() || FK == TEXT("NONE"))
    {
        return;
    }

    const FString SheetKeys[3] = { FK, FK + TEXT("_h"), FK + TEXT("_s") };
    for (const FString& SheetKey : SheetKeys)
    {
        if (GetOrLoadVoiceSheet(SheetKey) != nullptr && !IsRunningCommandlet())
        {
            LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *SheetKey));
        }
    }
}

// ============================================================================
// Dynamic Mix, Energy Riding, Scene Swells & Voice Ducking
// ============================================================================

float UWW3AudioSubsystem::DbToLinearGain(float GainDb)
{
    return FMath::Pow(10.0f, FMath::Clamp(GainDb, -9.0f, 6.0f) / 20.0f);
}

float UWW3AudioSubsystem::ComputeCurrentYouTubeGainMultiplier() const
{
    if (!CurrentYouTubeVid.IsEmpty())
    {
        if (const float* ExplicitDb = TrackGainDbOverrides.Find(CurrentYouTubeVid))
        {
            return DbToLinearGain(*ExplicitDb);
        }
        if (const float* Lufs = TrackLoudnessLufsOverrides.Find(CurrentYouTubeVid))
        {
            return DbToLinearGain(CatalogTargetLufs - *Lufs);
        }
    }

    const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction);
    const bool bIsOrchestral = (Phase == EWW3SoundtrackPhase::Menu)
        || (SoundtrackMode == EWW3SoundtrackMode::Orchestral)
        || (Cfg && !CurrentYouTubeVid.IsEmpty() && Cfg->OrchSet.Contains(CurrentYouTubeVid));

    if (bIsOrchestral)
    {
        return DbToLinearGain(CatalogOrchGainDb);
    }

    if (const float* FacCultDb = FactionCultGainDb.Find(ActiveFaction))
    {
        return DbToLinearGain(*FacCultDb);
    }
    return DbToLinearGain(CatalogCultGainDb);
}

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
        case EWW3SoundtrackMood::Push:     return FMath::Min(1.0f, 0.95f + 0.05f * Eff);
        case EWW3SoundtrackMood::Battle:   return FMath::Min(1.0f, 0.92f + 0.06f * Eff);
        case EWW3SoundtrackMood::Losing:   return FMath::Min(1.0f, 0.93f + 0.07f * Eff);
        case EWW3SoundtrackMood::Skirmish: return FMath::Min(1.0f, 0.90f + 0.05f * Eff);
        case EWW3SoundtrackMood::Tension:  return FMath::Min(1.0f, 0.88f + 0.04f * Eff);
        case EWW3SoundtrackMood::Calm:
        default:                           return FMath::Min(1.0f, 0.86f + 0.04f * Eff);
    }
}

int32 UWW3AudioSubsystem::ComputeYouTubeTargetVolume() const
{
    if (MasterVolume <= 0.01f || MusicVolume <= 0.01f || (bYouTubeUserPaused && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby))
    {
        return 0;
    }
    const float PauseDuck = bBattlePaused ? 0.35f : 1.0f;
    const float FadeGain = FMath::Sin(FMath::Clamp(YouTubeFade, 0.f, 1.f) * HALF_PI);
    const float SafeVoiceDuck = FMath::Clamp(VoiceDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
    const float SafeCombatDuck = FMath::Clamp(CombatDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
    const float SafeSwell = FMath::Clamp(SwellMult, 1.0f, 1.10f);
    const float NormGain = ComputeCurrentYouTubeGainMultiplier();
    const float TargetLinear = FMath::Clamp(MasterVolume * MusicVolume * NormGain * SafeVoiceDuck * SafeCombatDuck * SafeSwell * EnergyMult * FadeGain * PauseDuck, 0.f, 1.f);
    const float EffectiveLinear = (SmoothedYouTubeLinearVol >= 0.f && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby)
        ? SmoothedYouTubeLinearVol
        : TargetLinear;
    return FMath::Clamp(FMath::RoundToInt(EffectiveLinear * 100.f), 0, 100);
}

float UWW3AudioSubsystem::ComputeBuiltinMusicGain() const
{
    if (MasterVolume <= 0.01f || MusicVolume <= 0.01f || bYouTubeUserPaused)
    {
        return 0.0001f;
    }
    const float PauseDuck = bBattlePaused ? 0.35f : 1.0f;
    // Cohesive, restrained mood-responsive gain riding for built-in orchestral score
    const float Eff = FMath::Max(ScreenHeat, CombatIntensity * 0.80f);
    float DynRide = 1.0f;
    if (Phase != EWW3SoundtrackPhase::Menu && Phase != EWW3SoundtrackPhase::Victory && Phase != EWW3SoundtrackPhase::Defeat)
    {
        switch (LiveMood)
        {
            case EWW3SoundtrackMood::Climax:
            case EWW3SoundtrackMood::Siege:    DynRide = 1.00f + 0.04f * Eff; break;
            case EWW3SoundtrackMood::Losing:   DynRide = 0.96f + 0.06f * Eff; break;
            case EWW3SoundtrackMood::Battle:
            case EWW3SoundtrackMood::Push:     DynRide = 0.94f + 0.06f * Eff; break;
            case EWW3SoundtrackMood::Skirmish: DynRide = 0.92f + 0.04f * Eff; break;
            case EWW3SoundtrackMood::Tension:  DynRide = 0.90f + 0.04f * Eff; break;
            case EWW3SoundtrackMood::Calm:
            default:                           DynRide = 0.88f + 0.04f * Eff; break;
        }
    }
    const float SafeVoiceDuck = FMath::Clamp(VoiceDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
    const float SafeCombatDuck = FMath::Clamp(CombatDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
    const float SafeSwell = FMath::Clamp(SwellMult, 1.0f, 1.10f);
    return FMath::Clamp(MasterVolume * MusicVolume * SafeVoiceDuck * SafeCombatDuck * SafeSwell * DynRide * PauseDuck, 0.0001f, 1.10f);
}

float UWW3AudioSubsystem::ComputeDesiredBuiltinPitch() const
{
    if (Phase == EWW3SoundtrackPhase::Menu || Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat || !bActionMatching)
    {
        return 1.0f;
    }
    switch (LiveMood)
    {
        case EWW3SoundtrackMood::Climax:
        case EWW3SoundtrackMood::Siege:    return 1.022f;
        case EWW3SoundtrackMood::Push:
        case EWW3SoundtrackMood::Battle:   return 1.010f;
        case EWW3SoundtrackMood::Skirmish: return 1.000f;
        case EWW3SoundtrackMood::Tension:  return 1.000f;
        case EWW3SoundtrackMood::Losing:   return 0.978f;
        case EWW3SoundtrackMood::Calm:
        default:                           return 0.985f;
    }
}

void UWW3AudioSubsystem::TriggerVoiceDuck(float HoldSec)
{
    // Smooth asymmetric envelope (8.0/s down, 1.8/s up in TickIntelligentSoundtrack — NO instant snap!)
    VoiceDuckTarget = 0.84f;
    VoiceDuckRemaining = FMath::Max(VoiceDuckRemaining, FMath::Max(0.55f, HoldSec));
}

void UWW3AudioSubsystem::TriggerSceneSwell(float Mult, float DurationSec)
{
    if (SubsystemTimeSec - LastSceneSwellAtSec < 18.0f) return;
    const float ClampedMult = FMath::Clamp(Mult, 1.0f, 1.08f);
    if (SwellMult >= 1.08f) return;
    LastSceneSwellAtSec = SubsystemTimeSec;
    SwellMult = FMath::Max(SwellMult, ClampedMult);
    SwellRemaining = FMath::Max(SwellRemaining, DurationSec);
    ApplyMixVolumes();
}

void UWW3AudioSubsystem::TriggerMajorSwell(float Mult, float DurationSec)
{
    const float ClampedMult = FMath::Clamp(Mult, 1.0f, 1.10f);
    SwellMult = FMath::Max(SwellMult, ClampedMult);
    SwellRemaining = FMath::Max(SwellRemaining, DurationSec);
    ApplyMixVolumes();
}

void UWW3AudioSubsystem::ApplyAmbienceVolumes(bool bInMainMenu)
{
    const float BaseAmb = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f)
        * (bInMainMenu && !bBattlePaused ? 0.45f : 1.f)
        * FMath::Clamp(AmbiencePauseFade, 0.f, 1.f);

    if (WindComponent && WindComponent->IsPlaying())
    {
        WindComponent->SetVolumeMultiplier(FMath::Max(0.0001f, BaseAmb * 0.55f));
    }

    const float RumbleVol = BaseAmb * FMath::Lerp(0.18f, 0.95f, FMath::Max(CombatIntensity, ScreenHeat));
    if (RumbleComponent && RumbleComponent->IsPlaying())
    {
        RumbleComponent->SetVolumeMultiplier(FMath::Max(0.0001f, RumbleVol));
    }

    if (RainComponent && RainComponent->IsPlaying())
    {
        RainComponent->SetVolumeMultiplier(FMath::Max(0.0001f, BaseAmb * 0.85f));
    }

    if (WarzoneBedComp && WarzoneBedComp->IsPlaying())
    {
        WarzoneBedComp->SetVolumeMultiplier(FMath::Max(0.0001f, SmoothedWarzoneBedGain));
    }
}

void UWW3AudioSubsystem::ApplyMixVolumes()
{
    const float BuiltinMaster = ComputeBuiltinMusicGain();
    for (FBuiltinDeck& Deck : BuiltinDecks)
    {
        if (IsValid(Deck.Comp.Get()) && Deck.Comp->IsPlaying())
        {
            const float EqPower = FMath::Sin(FMath::Clamp(Deck.Gain, 0.f, 1.f) * HALF_PI);
            Deck.Comp->SetVolumeMultiplier(FMath::Max(0.0001f, EqPower * BuiltinMaster * Deck.TrackGainMult));
        }
    }

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized() && bYouTubePlayerReady)
    {
        const int32 YtVol = (bYouTubeWant || bYouTubeFadingOutToPause || bYouTubeFadingToStandby) ? ComputeYouTubeTargetVolume() : 0;
        YouTubeHost->SetVolume(YtVol);
    }

    ApplyAmbienceVolumes(bLastAmbInMainMenu);
}

// ============================================================================
// Dual-Deck Built-In Orchestral Engine (Equal-Power Crossfade & 5-Tier Moods)
// ============================================================================

const UWW3AudioSubsystem::FBuiltinTrackInfo* UWW3AudioSubsystem::PickBuiltinTrackForMood(const FString& PoolName, EWW3SoundtrackMood ForMood)
{
    const TArray<FBuiltinTrackInfo>* Pool = BuiltinPools.Find(PoolName);
    if (!Pool || Pool->Num() == 0) return nullptr;

    auto IsTrackAvailable = [this](const FBuiltinTrackInfo& Info) -> bool
    {
        return LoadSoundCached(Info.AssetPath) != nullptr;
    };

    const FString LastInPool = LastTrackByPool.FindRef(PoolName);

    // Primary Calm/Planning pool: prefer Wave 7 modern military tactical calm beds when cooked!
    if (PoolName == TEXT("calm"))
    {
        TArray<int32> Wave7Ready;
        TArray<int32> Wave7ReadyFresh;
        for (int32 i = 0; i < Pool->Num(); ++i)
        {
            const FBuiltinTrackInfo& Info = (*Pool)[i];
            const bool bIsWave7 = Info.Id.StartsWith(TEXT("wave7-calm-")) || Info.AssetPath.Contains(TEXT("/Wave7/"));
            if (!bIsWave7 || !IsTrackAvailable(Info)) continue;
            if (Info.Id != CurrentBuiltinTrackId)
            {
                Wave7Ready.Add(i);
                if (Info.Id != LastInPool)
                {
                    Wave7ReadyFresh.Add(i);
                }
            }
        }
        if (Wave7ReadyFresh.Num() > 0)
        {
            return &(*Pool)[Wave7ReadyFresh[FMath::RandRange(0, Wave7ReadyFresh.Num() - 1)]];
        }
        if (Wave7Ready.Num() > 0)
        {
            return &(*Pool)[Wave7Ready[FMath::RandRange(0, Wave7Ready.Num() - 1)]];
        }
    }

    TSet<FString> PreferredIds;
    if (PoolName == TEXT("calm"))
    {
        if (ForMood == EWW3SoundtrackMood::Tension)
        {
            PreferredIds.Add(TEXT("calm-02"));
            PreferredIds.Add(TEXT("calm-05"));
        }
        else
        {
            PreferredIds.Add(TEXT("calm-01"));
            PreferredIds.Add(TEXT("calm-02"));
            PreferredIds.Add(TEXT("calm-05"));
        }
    }
    else if (PoolName == TEXT("combat"))
    {
        if (ForMood == EWW3SoundtrackMood::Losing)
        {
            PreferredIds.Add(TEXT("combat-09"));
            PreferredIds.Add(TEXT("combat-11"));
        }
        else if (ForMood == EWW3SoundtrackMood::Climax || ForMood == EWW3SoundtrackMood::Siege)
        {
            PreferredIds.Add(TEXT("combat-06"));
            PreferredIds.Add(TEXT("combat-09"));
            PreferredIds.Add(TEXT("combat-11"));
        }
        else
        {
            PreferredIds.Add(TEXT("combat-01"));
            PreferredIds.Add(TEXT("combat-02"));
            PreferredIds.Add(TEXT("combat-05"));
        }
    }

    auto CollectCandidates = [&](bool bOnlyPreferred, bool bAvoidLast, bool bRequireAvailable) -> TArray<int32>
    {
        TArray<int32> Out;
        for (int32 i = 0; i < Pool->Num(); ++i)
        {
            const FBuiltinTrackInfo& Info = (*Pool)[i];
            if (bRequireAvailable && !IsTrackAvailable(Info)) continue;
            if (bOnlyPreferred && PreferredIds.Num() > 0 && !PreferredIds.Contains(Info.Id)) continue;
            if (Info.Id == CurrentBuiltinTrackId) continue;
            if (bAvoidLast && Info.Id == LastInPool) continue;
            Out.Add(i);
        }
        return Out;
    };

    TArray<int32> Candidates;
    if (PreferredIds.Num() > 0)
    {
        Candidates = CollectCandidates(true, true, true);
        if (Candidates.Num() == 0) Candidates = CollectCandidates(true, false, true);
    }
    if (Candidates.Num() == 0) Candidates = CollectCandidates(false, true, true);
    if (Candidates.Num() == 0) Candidates = CollectCandidates(false, false, true);
    if (Candidates.Num() == 0) Candidates = CollectCandidates(false, false, false);
    if (Candidates.Num() == 0) Candidates.Add(0);

    const int32 PickIdx = Candidates[FMath::RandRange(0, Candidates.Num() - 1)];
    return &(*Pool)[PickIdx];
}

const UWW3AudioSubsystem::FBuiltinTrackInfo* UWW3AudioSubsystem::PickBuiltinTrack(const FString& PoolName)
{
    return PickBuiltinTrackForMood(PoolName, LiveMood);
}

FString UWW3AudioSubsystem::FormatBuiltinTrackTitle(const FString& TrackId, const FBuiltinTrackInfo* Info)
{
    if (TrackId == TEXT("wave7-calm-01")) return TEXT("Tactical Briefing — Sector Alpha");
    if (TrackId == TEXT("wave7-calm-02")) return TEXT("Satellite Recon — Night Watch");
    if (TrackId == TEXT("wave7-calm-03")) return TEXT("Forward Command — Operations");
    if (TrackId == TEXT("wave7-calm-04")) return TEXT("Strategic Readiness — Gulf Theater");
    if (TrackId == TEXT("menu-02"))    return TEXT("Main Theme — Global Flashpoint");
    if (TrackId == TEXT("menu-04"))    return TEXT("War Room — Strategic Command");
    if (TrackId == TEXT("calm-01"))    return TEXT("Tactical Buildup — Persian Gulf");
    if (TrackId == TEXT("calm-02"))    return TEXT("Reconnaissance — Forward Sector");
    if (TrackId == TEXT("calm-03"))    return TEXT("Desert Stormwatch — Tabuk");
    if (TrackId == TEXT("calm-05"))    return TEXT("Escalation — Impending Strike");
    if (TrackId == TEXT("combat-01"))  return TEXT("Combined Arms Assault");
    if (TrackId == TEXT("combat-02"))  return TEXT("Armored Spearhead Pursuit");
    if (TrackId == TEXT("combat-05"))  return TEXT("Artillery Barrage — Howitzer");
    if (TrackId == TEXT("combat-06"))  return TEXT("Act of War — Full Engagement");
    if (TrackId == TEXT("combat-09"))  return TEXT("Iron Curtain — Black Vortex");
    if (TrackId == TEXT("combat-11"))  return TEXT("Total War — Operation Scarab");
    if (TrackId == TEXT("victory-01")) return TEXT("Theater Secured — Victory");
    if (TrackId == TEXT("defeat-02"))  return TEXT("Command Lost — Requiem");
    if (Info && !Info->Title.IsEmpty()) return Info->Title;
    return TEXT("Orchestral Score");
}

FString UWW3AudioSubsystem::GetBuiltinPoolForCurrentPhase() const
{
    if (Phase == EWW3SoundtrackPhase::Menu)    return TEXT("menu");
    if (Phase == EWW3SoundtrackPhase::Victory) return TEXT("victory");
    if (Phase == EWW3SoundtrackPhase::Defeat)  return TEXT("defeat");
    if (Phase == EWW3SoundtrackPhase::Combat || Phase == EWW3SoundtrackPhase::Losing) return TEXT("combat");
    return TEXT("calm");
}

void UWW3AudioSubsystem::StartBuiltinTrack(const FBuiltinTrackInfo& TrackInfo, const FString& PoolName, float FadeSec)
{
    if (IsRunningCommandlet() || !FApp::CanEverRender() || !GEngine || !GEngine->UseSound()) return;
    UWorld* W = GetWorld();
    if (!W || !W->bAllowAudioPlayback || W->IsNetMode(NM_DedicatedServer)) return;

    const FBuiltinTrackInfo* ResolvedInfo = &TrackInfo;
    USoundBase* TrackSound = LoadSoundCached(ResolvedInfo->AssetPath);
    if (!TrackSound)
    {
        if (const TArray<FBuiltinTrackInfo>* Pool = BuiltinPools.Find(PoolName))
        {
            for (const FBuiltinTrackInfo& Cand : *Pool)
            {
                if (Cand.Id == TrackInfo.Id) continue;
                if (USoundBase* AltSound = LoadSoundCached(Cand.AssetPath))
                {
                    ResolvedInfo = &Cand;
                    TrackSound = AltSound;
                    break;
                }
            }
        }
        if (!TrackSound) return;
    }

    if (BuiltinDecks.Num() < 2)
    {
        BuiltinDecks.SetNum(2);
    }

    const float SafeFade = FMath::Max(0.15f, FadeSec);
    const int32 OldIdx = ActiveBuiltinDeck;
    const int32 NewIdx = (OldIdx == 0) ? 1 : 0;
    const bool bHadActiveOld = (BuiltinDecks.IsValidIndex(OldIdx) && BuiltinDecks[OldIdx].bActive);

    // Fade out old deck smoothly using equal-power (cos) curve driven by linear Gain -> 0
    if (bHadActiveOld)
    {
        BuiltinDecks[OldIdx].TargetGain = 0.f;
        BuiltinDecks[OldIdx].FadeRate = FMath::Max(0.05f, BuiltinDecks[OldIdx].Gain) / SafeFade;
    }

    // Stop and release any residual audio component on target deck before reusing
    if (IsValid(BuiltinDecks[NewIdx].Comp.Get()))
    {
        BuiltinDecks[NewIdx].Comp->SetPaused(false);
        BuiltinDecks[NewIdx].Comp->Stop();
        if (BuiltinDecks[NewIdx].Comp->IsRegistered())
        {
            BuiltinDecks[NewIdx].Comp->UnregisterComponent();
        }
        BuiltinDecks[NewIdx].Comp->DestroyComponent();
    }
    BuiltinDecks[NewIdx].Comp = nullptr;

    // Always start at 0.0f (equal-power sin curve) to eliminate 0.35f pop-in clicks
    const float InitialGain = 0.0f;
    BuiltinPitchCurrent = ComputeDesiredBuiltinPitch();
    UAudioComponent* NewComp = UGameplayStatics::SpawnSound2D(W, TrackSound, 0.0001f, BuiltinPitchCurrent, 0.f, nullptr, false, false);
    if (!NewComp) return;

    if (bYouTubeUserPaused)
    {
        NewComp->SetPaused(true);
    }

    FBuiltinDeck& D = BuiltinDecks[NewIdx];
    D.Comp = NewComp;
    D.TrackId = ResolvedInfo->Id;
    D.Pool = PoolName;
    D.ElapsedSec = 0.f;
    D.DurationSec = FMath::Max(15.f, TrackSound->GetDuration() > 1.f ? TrackSound->GetDuration() : ResolvedInfo->DurationSec);
    D.Gain = InitialGain;
    D.TargetGain = 1.0f;
    D.FadeRate = 1.0f / SafeFade;
    const float BuiltinNormDb = ResolvedInfo->bHasExplicitGainDb
        ? ResolvedInfo->GainDb
        : (ResolvedInfo->bHasLoudnessLufs ? FMath::Clamp(-18.0f - ResolvedInfo->LoudnessLufs, -6.0f, 3.0f) : 0.0f);
    D.TrackGainMult = DbToLinearGain(BuiltinNormDb);
    D.bActive = true;

    if (PoolName != CurrentBuiltinPool)
    {
        BuiltinPoolSinceSec = SubsystemTimeSec;
    }
    TrackStartedAtSec = SubsystemTimeSec;
    ActiveBuiltinDeck = NewIdx;
    CurrentBuiltinPool = PoolName;
    CurrentBuiltinTrackId = ResolvedInfo->Id;
    LastTrackByPool.Add(PoolName, ResolvedInfo->Id);

    if (PoolName == TEXT("menu")) CurrentMood = EWW3MusicMood::Menu;
    else if (PoolName == TEXT("combat")) CurrentMood = EWW3MusicMood::Combat;
    else if (PoolName == TEXT("victory")) CurrentMood = EWW3MusicMood::Victory;
    else if (PoolName == TEXT("defeat")) CurrentMood = EWW3MusicMood::Defeat;
    else CurrentMood = EWW3MusicMood::Calm;
}

void UWW3AudioSubsystem::PlayBuiltinPool(const FString& PoolName, float FadeSec)
{
    const FBuiltinTrackInfo* TrackInfo = PickBuiltinTrack(PoolName);
    if (!TrackInfo) return;
    StartBuiltinTrack(*TrackInfo, PoolName, FadeSec);
}

void UWW3AudioSubsystem::PlayBuiltinPoolStep(const FString& PoolName, int32 StepDelta, float FadeSec)
{
    const TArray<FBuiltinTrackInfo>* Pool = BuiltinPools.Find(PoolName);
    if (!Pool || Pool->Num() == 0) return;

    int32 CurIdx = 0;
    for (int32 i = 0; i < Pool->Num(); ++i)
    {
        if ((*Pool)[i].Id == CurrentBuiltinTrackId)
        {
            CurIdx = i;
            break;
        }
    }
    const int32 Count = Pool->Num();
    const int32 NextIdx = ((CurIdx + StepDelta) % Count + Count) % Count;
    StartBuiltinTrack((*Pool)[NextIdx], PoolName, FadeSec);
}

void UWW3AudioSubsystem::FadeOutBuiltinAll(float FadeSec)
{
    const float SafeFade = FMath::Max(0.15f, FadeSec);
    for (FBuiltinDeck& Deck : BuiltinDecks)
    {
        if (Deck.bActive)
        {
            Deck.TargetGain = 0.f;
            Deck.FadeRate = FMath::Max(0.05f, Deck.Gain) / SafeFade;
        }
    }
}

void UWW3AudioSubsystem::TickBuiltinDecks(float DeltaSeconds)
{
    const float BuiltinMaster = ComputeBuiltinMusicGain();
    const float DesiredPitch = ComputeDesiredBuiltinPitch();
    if (!FMath::IsNearlyEqual(BuiltinPitchCurrent, DesiredPitch, 0.001f))
    {
        const float PitchStep = 0.08f * DeltaSeconds;
        BuiltinPitchCurrent = (BuiltinPitchCurrent < DesiredPitch)
            ? FMath::Min(DesiredPitch, BuiltinPitchCurrent + PitchStep)
            : FMath::Max(DesiredPitch, BuiltinPitchCurrent - PitchStep);
    }

    for (int32 i = 0; i < BuiltinDecks.Num(); ++i)
    {
        FBuiltinDeck& D = BuiltinDecks[i];
        if (!D.bActive) continue;

        if (IsValid(D.Comp.Get()) && D.Comp->bIsPaused)
        {
            continue;
        }

        D.ElapsedSec += DeltaSeconds;
        if (!FMath::IsNearlyEqual(D.Gain, D.TargetGain, 0.002f))
        {
            const float Step = D.FadeRate * DeltaSeconds;
            D.Gain = (D.Gain < D.TargetGain) ? FMath::Min(D.TargetGain, D.Gain + Step) : FMath::Max(D.TargetGain, D.Gain - Step);
        }

        if (D.Gain <= 0.001f && D.TargetGain <= 0.001f)
        {
            if (IsValid(D.Comp.Get()))
            {
                D.Comp->SetPaused(false);
                D.Comp->Stop();
                if (D.Comp->IsRegistered())
                {
                    D.Comp->UnregisterComponent();
                }
                D.Comp->DestroyComponent();
            }
            D.Comp = nullptr;
            D.bActive = false;
            if (ActiveBuiltinDeck == i)
            {
                ActiveBuiltinDeck = -1;
            }
            continue;
        }

        if (IsValid(D.Comp.Get()) && D.Comp->IsPlaying())
        {
            const float EqualPowerGain = FMath::Sin(FMath::Clamp(D.Gain, 0.f, 1.f) * HALF_PI);
            D.Comp->SetVolumeMultiplier(FMath::Max(0.0001f, EqualPowerGain * BuiltinMaster * D.TrackGainMult));
            D.Comp->SetPitchMultiplier(BuiltinPitchCurrent);
        }
        else
        {
            if (IsValid(D.Comp.Get()))
            {
                if (D.Comp->IsRegistered())
                {
                    D.Comp->UnregisterComponent();
                }
                D.Comp->DestroyComponent();
            }
            D.Comp = nullptr;
            D.bActive = false;
            if (ActiveBuiltinDeck == i)
            {
                ActiveBuiltinDeck = -1;
                // Natural track end -> advance cleanly.
                // NEVER auto-jump Victory/Defeat music into EnterPhaseMenu while player is on the summary screen!
                if (D.Pool == TEXT("victory") || D.Pool == TEXT("defeat"))
                {
                    if (Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat)
                    {
                        PlayBuiltinPool(D.Pool, WW3SoundtrackConst::STCrossfadeSec);
                    }
                }
                else if (!IsYouTubeAudibleOrTransitioning())
                {
                    PlayBuiltinPool(D.Pool, WW3SoundtrackConst::STCrossfadeSec);
                }
            }
            continue;
        }

        // Seamless pre-end equal-power crossfade 3.25s before current track finishes
        if (i == ActiveBuiltinDeck && D.TargetGain > 0.5f && D.DurationSec > 8.f && D.ElapsedSec >= D.DurationSec - WW3SoundtrackConst::STCrossfadeSec - 0.25f)
        {
            if (D.Pool == TEXT("victory") || D.Pool == TEXT("defeat"))
            {
                if (Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat)
                {
                    PlayBuiltinPool(D.Pool, WW3SoundtrackConst::STCrossfadeSec);
                }
            }
            else if (!IsYouTubeAudibleOrTransitioning())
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
    // Lazily spin up CEF YouTube host ONLY when YouTube mode is actually enabled
    if (!bYouTubeEnabled)
    {
        return false;
    }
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
    const FString NormSlot = NormalizeCustomSlotKey(SlotKey);
    if (!NormSlot.IsEmpty() && NormSlot != SlotKey)
    {
        if (const double* NormFailedAt = FailedSlotAtSec.Find(NormSlot))
        {
            if ((Now - *NormFailedAt) < WW3SoundtrackConst::YTRetryCooldownSec)
            {
                return false;
            }
        }
    }
    return true;
}

FString UWW3AudioSubsystem::NormalizeCustomSlotKey(const FString& SlotKey)
{
    FString Key = SlotKey.TrimStartAndEnd().ToLower();
    if (Key.IsEmpty())
    {
        return FString();
    }
    if (Key == TEXT("shia"))
    {
        return TEXT("ir");
    }
    if (Key.StartsWith(TEXT("shia_")))
    {
        Key = TEXT("ir_") + Key.Mid(5);
    }
    if (Key.EndsWith(TEXT("_sad")))
    {
        Key = Key.Left(Key.Len() - 4) + TEXT("_stand");
    }
    else if (Key.EndsWith(TEXT("_combat")))
    {
        Key = Key.Left(Key.Len() - 7);
    }
    return Key;
}

bool UWW3AudioSubsystem::ParseYouTubeUrl(const FString& RawUrlOrId, FString& OutVideoId, FString& OutPlaylistId)
{
    OutVideoId.Reset();
    OutPlaylistId.Reset();

    const FString Trimmed = RawUrlOrId.TrimStartAndEnd();
    if (Trimmed.IsEmpty())
    {
        return false;
    }

    auto IsIdChar = [](TCHAR C) -> bool
    {
        return (C >= TEXT('A') && C <= TEXT('Z'))
            || (C >= TEXT('a') && C <= TEXT('z'))
            || (C >= TEXT('0') && C <= TEXT('9'))
            || C == TEXT('_')
            || C == TEXT('-');
    };
    auto AllIdChars = [&IsIdChar](const FString& S) -> bool
    {
        for (int32 i = 0; i < S.Len(); ++i)
        {
            if (!IsIdChar(S[i])) return false;
        }
        return !S.IsEmpty();
    };
    auto IsValidVideoId = [&AllIdChars](const FString& S) -> bool
    {
        return S.Len() == 11 && AllIdChars(S);
    };
    auto IsValidPlaylistId = [&AllIdChars](const FString& S) -> bool
    {
        return S.Len() >= 6 && AllIdChars(S);
    };

    // 1. Bare 11-char video ID
    if (IsValidVideoId(Trimmed))
    {
        OutVideoId = Trimmed;
        return true;
    }

    // 2. Bare playlist ID (PL..., RD..., UU..., LL..., FL..., OLAK...)
    const bool bHasPlaylistPrefix =
        ((Trimmed.StartsWith(TEXT("PL")) || Trimmed.StartsWith(TEXT("RD")) ||
          Trimmed.StartsWith(TEXT("UU")) || Trimmed.StartsWith(TEXT("LL")) ||
          Trimmed.StartsWith(TEXT("FL"))) && Trimmed.Len() >= 10)
        || (Trimmed.StartsWith(TEXT("OLAK")) && Trimmed.Len() >= 12);
    if (bHasPlaylistPrefix && AllIdChars(Trimmed))
    {
        OutPlaylistId = Trimmed;
        return true;
    }

    // 3. Full YouTube URL parsing
    FString Work = Trimmed;
    if (Work.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase))
    {
        Work.RightChopInline(8);
    }
    else if (Work.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase))
    {
        Work.RightChopInline(7);
    }
    else if (Work.Contains(TEXT("://")))
    {
        return false;
    }

    int32 HashIdx = INDEX_NONE;
    if (Work.FindChar(TEXT('#'), HashIdx))
    {
        Work.LeftInline(HashIdx);
    }

    FString HostAndPath = Work;
    FString QueryStr;
    int32 QIdx = INDEX_NONE;
    if (Work.FindChar(TEXT('?'), QIdx))
    {
        HostAndPath = Work.Left(QIdx);
        QueryStr = Work.Mid(QIdx + 1);
    }

    FString Host = HostAndPath;
    FString Path;
    int32 SlashIdx = INDEX_NONE;
    if (HostAndPath.FindChar(TEXT('/'), SlashIdx))
    {
        Host = HostAndPath.Left(SlashIdx);
        Path = HostAndPath.Mid(SlashIdx);
    }

    int32 ColonIdx = INDEX_NONE;
    if (Host.FindChar(TEXT(':'), ColonIdx))
    {
        Host.LeftInline(ColonIdx);
    }
    Host = Host.ToLower();

    const bool bValidYouTubeHost =
        Host == TEXT("youtube.com") || Host.EndsWith(TEXT(".youtube.com")) ||
        Host == TEXT("youtube-nocookie.com") || Host.EndsWith(TEXT(".youtube-nocookie.com")) ||
        Host == TEXT("youtu.be");
    if (!bValidYouTubeHost)
    {
        return false;
    }

    FString CandidateList;
    FString CandidateVid;
    if (!QueryStr.IsEmpty())
    {
        TArray<FString> Pairs;
        QueryStr.ParseIntoArray(Pairs, TEXT("&"), true);
        for (const FString& Pair : Pairs)
        {
            int32 EqIdx = INDEX_NONE;
            if (!Pair.FindChar(TEXT('='), EqIdx)) continue;
            const FString ParamKey = Pair.Left(EqIdx).ToLower();
            const FString ParamVal = Pair.Mid(EqIdx + 1);
            if (ParamKey == TEXT("list") && CandidateList.IsEmpty())
            {
                CandidateList = ParamVal;
            }
            else if (ParamKey == TEXT("v") && CandidateVid.IsEmpty())
            {
                CandidateVid = ParamVal;
            }
        }
    }

    if (CandidateVid.IsEmpty())
    {
        if (Host == TEXT("youtu.be"))
        {
            FString Seg = Path;
            if (Seg.StartsWith(TEXT("/"))) Seg.RightChopInline(1);
            int32 NextSlash = INDEX_NONE;
            if (Seg.FindChar(TEXT('/'), NextSlash)) Seg.LeftInline(NextSlash);
            CandidateVid = Seg;
        }
        else
        {
            static const TCHAR* Prefixes[] = { TEXT("/embed/"), TEXT("/shorts/"), TEXT("/live/") };
            for (const TCHAR* Prefix : Prefixes)
            {
                if (Path.StartsWith(Prefix, ESearchCase::IgnoreCase))
                {
                    FString Seg = Path.Mid(FCString::Strlen(Prefix));
                    int32 NextSlash = INDEX_NONE;
                    if (Seg.FindChar(TEXT('/'), NextSlash)) Seg.LeftInline(NextSlash);
                    CandidateVid = Seg;
                    break;
                }
            }
        }
    }

    if (IsValidPlaylistId(CandidateList))
    {
        OutPlaylistId = CandidateList;
    }
    if (IsValidVideoId(CandidateVid))
    {
        OutVideoId = CandidateVid;
    }

    return !OutVideoId.IsEmpty() || !OutPlaylistId.IsEmpty();
}

bool UWW3AudioSubsystem::TryResolveCustomYouTubeSlot(const FString& SlotKey, FString& OutVideoId, FString& OutPlaylistId) const
{
    OutVideoId.Reset();
    OutPlaylistId.Reset();
    const FString NormKey = NormalizeCustomSlotKey(SlotKey);
    if (NormKey.IsEmpty())
    {
        return false;
    }
    if (const FString* RawUrl = CustomYouTubeUrls.Find(NormKey))
    {
        return ParseYouTubeUrl(*RawUrl, OutVideoId, OutPlaylistId);
    }
    return false;
}

void UWW3AudioSubsystem::FilterOutBadVideos(TArray<FString>& InOutVids) const
{
    if (InOutVids.Num() <= 1 || SessionBadVideoIds.Num() == 0) return;
    TArray<FString> Filtered;
    Filtered.Reserve(InOutVids.Num());
    for (const FString& Id : InOutVids)
    {
        if (!SessionBadVideoIds.Contains(Id))
        {
            Filtered.Add(Id);
        }
    }
    if (Filtered.Num() > 0)
    {
        InOutVids = MoveTemp(Filtered);
    }
}

bool UWW3AudioSubsystem::IsYouTubeInTrackTransitionGrace() const
{
    return bYouTubeEnabled
        && bYouTubeWant
        && !bYouTubeStandby
        && !bYouTubeUserPaused
        && !bYouTubeFadingOutToPause
        && !bYouTubeFadingToStandby
        && (FPlatformTime::Seconds() < YouTubeTrackTransitionGraceUntil);
}

bool UWW3AudioSubsystem::IsYouTubeAudibleOrTransitioning() const
{
    return bYouTubeEnabled
        && bYouTubeWant
        && !bYouTubeStandby
        && !bYouTubeUserPaused
        && !bYouTubeFadingOutToPause
        && !bYouTubeFadingToStandby
        && (bYouTubePlaying || FPlatformTime::Seconds() < YouTubeTrackTransitionGraceUntil);
}

bool UWW3AudioSubsystem::HasTrueEmergencyOverride() const
{
    const bool bSuperweaponLaunch = bPendingSuperweaponOverride || (bHasSceneSnapshot && LastScene.ScrStrike > 0 && ImpStrike >= 0.70f);
    const bool bHQLowEmergency = bHasSceneSnapshot && (LastScene.bHQLow || (LosingTracker.bHadHQ && LastScene.MyHQCount == 0 && LastScene.FoeTotalHP > 0.f));
    return bSuperweaponLaunch || bHQLowEmergency;
}

TArray<FString> UWW3AudioSubsystem::BuildOrderedPlaylist(const TArray<FString>& BaseVids, EWW3SoundtrackMood ForMood, const FFactionSoundtrackConfig* FacCfg) const
{
    TArray<FString> CleanVids = BaseVids;
    FilterOutBadVideos(CleanVids);
    if (CleanVids.Num() <= 1) return CleanVids;

    TSet<FString> Avail;
    for (const FString& Id : CleanVids) Avail.Add(Id);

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

    const bool bPreferOrchBuildup = (ForMood == EWW3SoundtrackMood::Menu
        || ForMood == EWW3SoundtrackMood::Calm
        || ForMood == EWW3SoundtrackMood::Tension
        || ForMood == EWW3SoundtrackMood::Skirmish);

    FString Opener;
    if (ForMood == EWW3SoundtrackMood::Climax || ForMood == EWW3SoundtrackMood::Siege || ForMood == EWW3SoundtrackMood::Push)
    {
        Opener = PickOpener(FacCfg && FacCfg->Openers.Num() > 0 ? FacCfg->Openers : CleanVids);
    }
    else if (ForMood == EWW3SoundtrackMood::Losing)
    {
        Opener = PickOpener(FacCfg && FacCfg->StandOpeners.Num() > 0 ? FacCfg->StandOpeners : CleanVids);
    }
    else if (bPreferOrchBuildup && FacCfg && FacCfg->Orch.Num() > 0)
    {
        Opener = PickOpener(FacCfg->Orch);
    }
    else if (FMath::FRand() < 0.65f)
    {
        TArray<FString> FirstSix;
        for (int32 i = 0; i < FMath::Min(6, CleanVids.Num()); ++i) FirstSix.Add(CleanVids[i]);
        Opener = PickOpener(FirstSix);
    }

    TArray<FString> Rest;
    for (const FString& Id : CleanVids)
    {
        if (Id != Opener) Rest.Add(Id);
    }

    TArray<FString> Ordered;
    if (FacCfg && CleanVids.Num() > 6)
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

            // Cohesive 3-to-4 track thematic blocks (no track-to-track genre whiplash):
            // - Buildup/Skirmish opens with Cinematic Orchestral block, then transitions to Faction Authentic blocks.
            // - Full Battle/Climax/Last Stand opens with Faction Authentic block, then alternates in 3-4 track blocks.
            static constexpr int32 BlockSize = 3;
            int32 oi = 0;
            int32 ci = 0;
            bool bEmitOrchBlock = bPreferOrchBuildup;
            while (oi < OrchList.Num() || ci < CultList.Num())
            {
                if (bEmitOrchBlock && oi < OrchList.Num())
                {
                    const int32 Take = FMath::Min(BlockSize + ((oi + BlockSize + 1 == OrchList.Num()) ? 1 : 0), OrchList.Num() - oi);
                    for (int32 k = 0; k < Take; ++k) Ordered.Add(OrchList[oi++]);
                }
                else if (!bEmitOrchBlock && ci < CultList.Num())
                {
                    const int32 Take = FMath::Min(BlockSize + ((ci + BlockSize + 1 == CultList.Num()) ? 1 : 0), CultList.Num() - ci);
                    for (int32 k = 0; k < Take; ++k) Ordered.Add(CultList[ci++]);
                }
                else if (oi < OrchList.Num())
                {
                    Ordered.Add(OrchList[oi++]);
                }
                else if (ci < CultList.Num())
                {
                    Ordered.Add(CultList[ci++]);
                }
                bEmitOrchBlock = !bEmitOrchBlock;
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

void UWW3AudioSubsystem::BeginYouTubeFadeOutToPause(float FadeSec, bool bToStandby, bool bShutdownAfter)
{
    bPendingReloadAfterFadeOut = false;
    bYouTubeCrossfadeInPending = false;
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();
    YouTubeLoadStartedAtSec = 0.0;
    YouTubeTrackTransitionGraceUntil = 0.0;

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }

    if (!YouTubeHost.IsValid() || !YouTubeHost->IsInitialized() || !bYouTubePlaying)
    {
        bYouTubeWant = bToStandby;
        bYouTubeStandby = bToStandby;
        bYouTubePlaying = false;
        bYouTubeFadingToStandby = false;
        bYouTubeFadingOutToPause = false;
        bPendingYouTubeShutdownAfterFade = false;
        YouTubeFade = 0.05f;
        YouTubeFadeTarget = 0.05f;
        if (bToStandby)
        {
            YouTubeStatusStr = TEXT("standby (calm)");
        }
        if (YouTubeHost.IsValid())
        {
            if (bShutdownAfter)
            {
                YouTubeHost->Shutdown();
                YouTubeHost.Reset();
                bYouTubeApiReady = false;
                bYouTubePlayerReady = false;
                LoadedYouTubeSlotKey.Reset();
                LoadedYouTubeSig.Reset();
            }
            else if (YouTubeHost->IsInitialized())
            {
                YouTubeHost->SetMuted(true);
                YouTubeHost->Pause();
            }
        }
        return;
    }

    const float SafeFade = FMath::Max(0.25f, FadeSec);
    bYouTubeWant = bToStandby;
    bYouTubeFadingOutToPause = true;
    bYouTubeFadingToStandby = bToStandby;
    bPendingYouTubeShutdownAfterFade = bShutdownAfter;
    YouTubeFadeTarget = 0.0f;
    YouTubeFadeRate = FMath::Max(0.05f, YouTubeFade) / SafeFade;
}

void UWW3AudioSubsystem::StartYouTubeSlot(const FString& SlotKey, bool bForMenu, bool bWithCrossfade, bool bForceNewTrack)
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
    bool bHasCustomUrl = false;

    const FString LowerSlot = SlotKey.TrimStartAndEnd().ToLower();
    const bool bIsSad = LowerSlot.EndsWith(TEXT("_sad")) || LowerSlot.EndsWith(TEXT("_stand"));
    const bool bIsCalm = LowerSlot.EndsWith(TEXT("_calm"));
    const FString NormSlot = NormalizeCustomSlotKey(LowerSlot);
    const int32 UnderscoreIdx = NormSlot.Find(TEXT("_"));
    const FString BasePart = (UnderscoreIdx != INDEX_NONE) ? NormSlot.Left(UnderscoreIdx) : NormSlot;
    const bool bIsGenSlot = bForMenu || BasePart == TEXT("gen");

    FString CustomVid;
    FString CustomList;
    if (TryResolveCustomYouTubeSlot(LowerSlot, CustomVid, CustomList))
    {
        bHasCustomUrl = true;
        PlaylistId = CustomList;
        SeedVid = CustomVid;
        if (bIsGenSlot)
        {
            Label = bIsCalm ? TEXT("Main calm playlist") : MainMenuPlaylistLabel;
        }
        else
        {
            const FName FacCode(*BasePart.ToUpper());
            const FFactionSoundtrackConfig* Cfg = GetFactionConfig(FacCode);
            if (bIsCalm)
            {
                Label = FString::Printf(TEXT("%s calm playlist"), *FacCode.ToString());
            }
            else if (bIsSad)
            {
                Label = Cfg ? Cfg->StandLabel : (FacCode.ToString() + TEXT(" · Last Stand"));
            }
            else
            {
                Label = Cfg ? Cfg->Label : MainMenuPlaylistLabel;
                bFilterSad = true;
            }
        }
    }
    else if (bIsCalm)
    {
        FallbackToBuiltin(TEXT("no calm url"));
        return;
    }
    else if (bIsGenSlot)
    {
        if (MainMenuPlaylistVids.Num() > 0)
        {
            Vids = BuildOrderedPlaylist(MainMenuPlaylistVids, EWW3SoundtrackMood::Menu, nullptr);
            SeedVid = Vids.Num() > 0 ? Vids[0] : MainMenuSeedVid;
            PlaylistId.Reset();
        }
        else
        {
            PlaylistId = MainMenuPlaylistId;
            SeedVid = MainMenuSeedVid;
        }
        Label = MainMenuPlaylistLabel;
        bFilterSad = true;
    }
    else
    {
        const FName FacCode(*BasePart.ToUpper());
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
            bFilterSad = !bIsSad;
        }
        else
        {
            if (MainMenuPlaylistVids.Num() > 0)
            {
                Vids = BuildOrderedPlaylist(MainMenuPlaylistVids, EWW3SoundtrackMood::Menu, nullptr);
                SeedVid = Vids.Num() > 0 ? Vids[0] : MainMenuSeedVid;
                PlaylistId.Reset();
            }
            else
            {
                PlaylistId = MainMenuPlaylistId;
                SeedVid = MainMenuSeedVid;
            }
        }
    }

    const FString ModeSig = bHasCustomUrl
        ? FString::Printf(TEXT("%s|custom|%s|%s"), *NormSlot, *PlaylistId, *SeedVid)
        : FString::Printf(TEXT("%s|%d|%s"), *NormSlot, (int32)SoundtrackMode, *PlaylistId);
    ActivePlaylistLabel = Label;
    bYouTubeWant = true;
    bYouTubeStandby = false;
    bYouTubeFadingToStandby = false;
    bYouTubeFadingOutToPause = false;
    bPendingYouTubeShutdownAfterFade = false;
    bPendingReloadAfterFadeOut = false;
    bYouTubeUserPaused = false;

    // 1. Same slot already loaded & playing (unless forced to escalate to a fresh climax track)
    if (!bForceNewTrack && LoadedYouTubeSlotKey == SlotKey && LoadedYouTubeSig == ModeSig && bYouTubePlayerReady)
    {
        if (bYouTubePlaying)
        {
            YouTubeFadeTarget = 1.0f;
            YouTubeFadeRate = 1.0f / WW3SoundtrackConst::YTCrossfadeSec;
            SyncYouTubePlaybackAndVolume(true);
            return;
        }
        // Resuming from standby/pause: keep YouTubeFade = 0.05f while buffering until State == 1 (PLAYING)
        bYouTubeCrossfadeInPending = true;
        bYouTubeDualDeckCrossfadePending = false;
        YouTubeFade = 0.05f;
        YouTubeFadeTarget = 1.0f;
        YouTubeFadeRate = (1.0f - 0.05f) / WW3SoundtrackConst::YTCrossfadeSec;
        YouTubeLoadStartedAtSec = FPlatformTime::Seconds();
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume(), true);
        YouTubeHost->Play();
        return;
    }

    // 2. Dual-Deck Zero-Dead-Air Crossfade: when active YouTube deck is already playing,
    // preload on the standby deck (playerA <-> playerB) and execute a 2.2s equal-power sin/cos crossfade!
    if (bYouTubePlaying && bYouTubePlayerReady && YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        if (bForceNewTrack && bHasCustomUrl && PlaylistId.IsEmpty())
        {
            // Single custom video URL — do not restart the same track from 0:00
            return;
        }
        LoadedYouTubeSlotKey = SlotKey;
        LoadedYouTubeSig = ModeSig;
        bYouTubeDualDeckCrossfadePending = true;
        bYouTubeCrossfadeInPending = false;
        YouTubeFadeTarget = 1.0f;
        YouTubeFadeRate = 1.0f / WW3SoundtrackConst::YTCrossfadeSec;
        YouTubeLoadStartedAtSec = FPlatformTime::Seconds();
        YouTubeStatusStr = TEXT("crossfading");

        YouTubeHost->CrossfadeToPlaylist(SlotKey, Vids, ComputeYouTubeTargetVolume(), WW3SoundtrackConst::YTCrossfadeSec, PlaylistId, SeedVid, bFilterSad);
        return;
    }

    // 3. Cold-start / Built-in -> YouTube transition:
    // NEVER silence or fade out built-in orchestral music until YouTube ACTUALLY reaches State == 1 (PLAYING).
    // NEVER spin up built-in music on top of YouTube during a natural track-end transition grace window.
    if (!IsYouTubeInTrackTransitionGrace() && (!BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) || !BuiltinDecks[ActiveBuiltinDeck].bActive))
    {
        PlayBuiltinPool(bForMenu ? TEXT("menu") : GetBuiltinPoolForCurrentPhase(), 0.9f);
    }

    TrackStartedAtSec = SubsystemTimeSec;
    LoadedYouTubeSlotKey = SlotKey;
    LoadedYouTubeSig = ModeSig;
    bYouTubePlayerReady = false;
    bYouTubePlaying = false;
    bYouTubeDualDeckCrossfadePending = false;
    CurrentYouTubeVid.Reset();
    CurrentYouTubeTitle.Reset();
    YouTubeStatusStr = TEXT("loading");
    YouTubeLoadStartedAtSec = FPlatformTime::Seconds();

    // Hold YouTubeFade at 0.05f while buffering (!bYouTubePlaying); ramp begins ONLY once State == 1 arrives
    bYouTubeCrossfadeInPending = true;
    YouTubeFade = 0.05f;
    YouTubeFadeTarget = 1.0f;
    YouTubeFadeRate = (1.0f - 0.05f) / WW3SoundtrackConst::YTCrossfadeSec;

    YouTubeHost->LoadPlaylist(PlaylistId, SeedVid, Vids, ComputeYouTubeTargetVolume(), !bYouTubeUserPaused, bFilterSad);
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
    ActiveIntensityTier = 0;
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;
    bPendingReloadAfterFadeOut = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();
    bPendingSuperweaponOverride = false;
    YouTubeTrackTransitionGraceUntil = 0.0;
    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    EnergyMult = 1.0f;
    ScreenHeat = 0.f;
    ImpStrike = ImpSiege = ImpPush = ImpLoss = 0.f;
    LosingTracker.Reset();

    if (CanUseYouTube(TEXT("gen")) && EnsureYouTubeHost())
    {
        StartYouTubeSlot(TEXT("gen"), true, true);
    }
    else
    {
        BeginYouTubeFadeOutToPause(WW3SoundtrackConst::YTFadeOutPauseSec, false, false);
        PlayBuiltinPool(TEXT("menu"), 1.0f);
    }
}

void UWW3AudioSubsystem::EnterPhaseCalm(bool bFromCombatCrossfade)
{
    const bool bBuiltinWasOn = (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && BuiltinDecks[ActiveBuiltinDeck].bActive);

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();
    YouTubeTrackTransitionGraceUntil = 0.0;

    Phase = EWW3SoundtrackPhase::Calm;
    LiveMood = EWW3SoundtrackMood::Calm;
    CurrentMood = EWW3MusicMood::Calm;
    PhaseEnteredAtSec = SubsystemTimeSec;
    TrackStartedAtSec = SubsystemTimeSec;
    ActiveIntensityTier = 0;
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;
    bPendingReloadAfterFadeOut = false;

    const FString FacKey = ActiveFaction.ToString().ToLower();
    const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction);
    ActivePlaylistLabel = Cfg ? Cfg->Label : MainMenuPlaylistLabel;

    // Prefer custom Calm YouTube URL when configured (uses dual-deck crossfade when YT already playing)
    const FString CalmSlot = FacKey + TEXT("_calm");
    FString CustomCalmVid, CustomCalmList;
    if (TryResolveCustomYouTubeSlot(CalmSlot, CustomCalmVid, CustomCalmList) && CanUseYouTube(CalmSlot) && EnsureYouTubeHost())
    {
        StartYouTubeSlot(CalmSlot, false, bBuiltinWasOn || bFromCombatCrossfade);
        return;
    }

    // Built-in calm score plays during calm base-building while YouTube fades smoothly into standby
    PlayBuiltinPool(TEXT("calm"), bFromCombatCrossfade ? 2.4f : 2.0f);

    const bool bGoStandby = (bYouTubeEnabled && bActionMatching && CanUseYouTube(FacKey));
    const float OutFadeSec = bFromCombatCrossfade ? WW3SoundtrackConst::YTCrossfadeSec : WW3SoundtrackConst::YTFadeOutPauseSec;
    BeginYouTubeFadeOutToPause(OutFadeSec, bGoStandby, false);
}

void UWW3AudioSubsystem::EnterPhaseCombat(bool bManual)
{
    const bool bBuiltinWasOn = (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && BuiltinDecks[ActiveBuiltinDeck].bActive);

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();

    Phase = EWW3SoundtrackPhase::Combat;
    if (LiveMood == EWW3SoundtrackMood::Menu || LiveMood == EWW3SoundtrackMood::Calm || LiveMood == EWW3SoundtrackMood::Losing)
    {
        LiveMood = EWW3SoundtrackMood::Battle;
    }
    CurrentMood = EWW3MusicMood::Combat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    TrackStartedAtSec = SubsystemTimeSec;
    ActiveIntensityTier = ComputeDesiredIntensityTier();
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = bManual;

    const FString SlotKey = ActiveFaction.ToString().ToLower();
    if (CanUseYouTube(SlotKey) && EnsureYouTubeHost())
    {
        // Dual-deck crossfade handles Losing -> Combat seamlessly with zero dip or dead-air gap
        StartYouTubeSlot(SlotKey, false, bBuiltinWasOn || bYouTubePlaying);
    }
    else
    {
        BeginYouTubeFadeOutToPause(WW3SoundtrackConst::YTFadeOutPauseSec, false, false);
        PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::STCrossfadeSec);
    }
}

void UWW3AudioSubsystem::EnterPhaseLosing()
{
    const bool bBuiltinWasOn = (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && BuiltinDecks[ActiveBuiltinDeck].bActive);

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();

    Phase = EWW3SoundtrackPhase::Losing;
    LiveMood = EWW3SoundtrackMood::Losing;
    CurrentMood = EWW3MusicMood::Combat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    TrackStartedAtSec = SubsystemTimeSec;
    ActiveIntensityTier = 4;
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    bManualCombatLock = false;

    const FString SlotKey = ActiveFaction.ToString().ToLower() + TEXT("_sad");
    if (CanUseYouTube(SlotKey) && EnsureYouTubeHost())
    {
        // Dual-deck crossfade handles Combat -> Last Stand seamlessly with zero dip or dead-air gap
        StartYouTubeSlot(SlotKey, false, bBuiltinWasOn || bYouTubePlaying);
    }
    else
    {
        BeginYouTubeFadeOutToPause(WW3SoundtrackConst::YTFadeOutPauseSec, false, false);
        PlayBuiltinPool(TEXT("combat"), 2.2f);
    }
}

void UWW3AudioSubsystem::EnterPhaseEnd(bool bVictory)
{
    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();
    YouTubeTrackTransitionGraceUntil = 0.0;

    Phase = bVictory ? EWW3SoundtrackPhase::Victory : EWW3SoundtrackPhase::Defeat;
    LiveMood = bVictory ? EWW3SoundtrackMood::Victory : EWW3SoundtrackMood::Defeat;
    CurrentMood = bVictory ? EWW3MusicMood::Victory : EWW3MusicMood::Defeat;
    PhaseEnteredAtSec = SubsystemTimeSec;
    TrackStartedAtSec = SubsystemTimeSec;
    ActiveIntensityTier = 0;
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    bPendingReloadAfterFadeOut = false;

    // Smooth 1.0s fade-out before pausing YouTube (NEVER instant mute/cut!)
    BeginYouTubeFadeOutToPause(WW3SoundtrackConst::YTFadeOutPauseSec, false, false);
    PlayBuiltinPool(bVictory ? TEXT("victory") : TEXT("defeat"), 1.5f);
}

void UWW3AudioSubsystem::FallbackToBuiltin(const FString& Reason)
{
    UE_LOG(LogTemp, Display, TEXT("WW3_YT_FALLBACK: Reason=%s Slot=%s"), *Reason, *LoadedYouTubeSlotKey);
    YouTubeStatusStr = FString::Printf(TEXT("fallback (%s)"), *Reason);
    BeginYouTubeFadeOutToPause(WW3SoundtrackConst::YTFadeOutPauseSec, false, false);

    const FString TargetPool = GetBuiltinPoolForCurrentPhase();
    const float FadeSec = (Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat) ? 1.5f
        : (Phase == EWW3SoundtrackPhase::Menu ? 1.2f : 2.2f);

    // If the desired orchestral pool is already playing seamlessly as the bed track, keep it running cleanly!
    if (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && BuiltinDecks[ActiveBuiltinDeck].bActive &&
        BuiltinDecks[ActiveBuiltinDeck].Pool == TargetPool &&
        IsValid(BuiltinDecks[ActiveBuiltinDeck].Comp.Get()) && BuiltinDecks[ActiveBuiltinDeck].Comp->IsPlaying())
    {
        BuiltinDecks[ActiveBuiltinDeck].TargetGain = 1.0f;
        BuiltinDecks[ActiveBuiltinDeck].FadeRate = 1.0f / 0.8f;
        return;
    }

    PlayBuiltinPool(TargetPool, FadeSec);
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
    else if (LastScene.ScrStrike > 0 || ImpStrike >= 0.40f || ScreenHeat >= 0.70f || CombatIntensity >= 0.74f || (LastScene.ScrHeavy >= 4 && LastScene.ScrHit >= 4))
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

uint8 UWW3AudioSubsystem::ComputeDesiredIntensityTier() const
{
    if (Phase == EWW3SoundtrackPhase::Menu || Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat)
    {
        return 0;
    }
    if (Phase == EWW3SoundtrackPhase::Losing || LiveMood == EWW3SoundtrackMood::Losing)
    {
        return 4;
    }
    if (LiveMood == EWW3SoundtrackMood::Siege)
    {
        const bool bCriticalSiege = LastScene.bHQLow
            || (LosingTracker.bHadHQ && LastScene.MyHQCount == 0)
            || (LastScene.ScrMyBldHit >= 2 && CombatIntensity >= 0.65f)
            || ImpSiege >= 0.80f;
        return bCriticalSiege ? 4 : 3;
    }
    if (LiveMood == EWW3SoundtrackMood::Climax)
    {
        return 3;
    }
    if (LiveMood == EWW3SoundtrackMood::Battle || LiveMood == EWW3SoundtrackMood::Push)
    {
        return 2;
    }
    if (LiveMood == EWW3SoundtrackMood::Skirmish)
    {
        return 1;
    }
    return 0;
}

void UWW3AudioSubsystem::EvaluateIntensityTierTransitions()
{
    if (!bActionMatching || Phase == EWW3SoundtrackPhase::Menu || Phase == EWW3SoundtrackPhase::Victory || Phase == EWW3SoundtrackPhase::Defeat)
    {
        return;
    }

    const uint8 DesiredTier = ComputeDesiredIntensityTier();
    if (DesiredTier == ActiveIntensityTier) return;

    const float TierDwell = SubsystemTimeSec - IntensityTierEnteredAtSec;
    const float TrackDwell = SubsystemTimeSec - TrackStartedAtSec;
    const bool bEscalating = (DesiredTier > ActiveIntensityTier);
    const bool bEmergencyReady = HasTrueEmergencyOverride()
        && ((SubsystemTimeSec - LastEmergencyOverrideAtSec) >= WW3SoundtrackConst::EmergencyOverrideCooldownSec);

    const float RequiredDwell = bEscalating
        ? WW3SoundtrackConst::IntensityEscalateSec
        : WW3SoundtrackConst::IntensityDowngradeSec;

    if (TierDwell < RequiredDwell && !(bEmergencyReady && DesiredTier >= 3)) return;

    const uint8 PrevTier = ActiveIntensityTier;
    ActiveIntensityTier = DesiredTier;
    IntensityTierEnteredAtSec = SubsystemTimeSec;

    const FString FacSlot = ActiveFaction.ToString().ToLower();
    const bool bYouTubeAudible = IsYouTubeAudibleOrTransitioning();
    const bool bTrackHeldEnough = (TrackDwell >= WW3SoundtrackConst::MinTrackDwellSec);

    if (bYouTubeAudible)
    {
        // Escalate to genuine Last Stand / Siege (<fac>_sad) ONLY when HQ<45%/Superweapon emergency allows or track held >= 75s
        if (ActiveIntensityTier == 4 && !LoadedYouTubeSlotKey.EndsWith(TEXT("_sad")) && CanUseYouTube(FacSlot + TEXT("_sad")))
        {
            if ((bEmergencyReady || bTrackHeldEnough) && !bYouTubeDualDeckCrossfadePending)
            {
                if (bEmergencyReady)
                {
                    LastEmergencyOverrideAtSec = SubsystemTimeSec;
                    bPendingSuperweaponOverride = false;
                }
                LastYouTubeIntensitySwapAtSec = SubsystemTimeSec;
                StartYouTubeSlot(FacSlot + TEXT("_sad"), false, true, true);
            }
            else
            {
                bQueuedMoodUpdateAtTrackEnd = true;
                QueuedTrackBoundarySlotKey = FacSlot + TEXT("_sad");
            }
            return;
        }

        // Inside the SAME YouTube faction session: subtle musical energy swell (0.90 -> 1.00) and queue mood for next natural track boundary!
        // NEVER kill the active track mid-chorus!
        if (ActiveIntensityTier >= 3 && PrevTier < 3)
        {
            TriggerSceneSwell(1.06f, 4.0f);
            if (bPendingSuperweaponOverride && bEmergencyReady)
            {
                LastEmergencyOverrideAtSec = SubsystemTimeSec;
                bPendingSuperweaponOverride = false;
            }
            if (SoundtrackMode == EWW3SoundtrackMode::Mix)
            {
                bQueuedMoodUpdateAtTrackEnd = true;
                QueuedTrackBoundarySlotKey = FacSlot;
            }
            return;
        }

        // Leaving Tier 4 back to normal combat when pressure subsides: queue at next natural track boundary (or swap after MinTrackDwellSec)
        if (PrevTier == 4 && ActiveIntensityTier < 4 && Phase != EWW3SoundtrackPhase::Losing &&
            LoadedYouTubeSlotKey.EndsWith(TEXT("_sad")) && CanUseYouTube(FacSlot))
        {
            bQueuedMoodUpdateAtTrackEnd = true;
            QueuedTrackBoundarySlotKey = FacSlot;
            return;
        }
    }
    else
    {
        // Built-in orchestral mode: hold track for MinTrackDwellSec (75s) unless genuine Superweapon/HQ<45% emergency override!
        if (ActiveIntensityTier >= 3 && PrevTier < 3 && (bTrackHeldEnough || bEmergencyReady))
        {
            if (bEmergencyReady)
            {
                LastEmergencyOverrideAtSec = SubsystemTimeSec;
                bPendingSuperweaponOverride = false;
            }
            if (Phase == EWW3SoundtrackPhase::Calm)
            {
                Phase = EWW3SoundtrackPhase::Combat;
                PhaseEnteredAtSec = SubsystemTimeSec;
            }
            PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::YTCrossfadeSec);
        }
        else if (PrevTier >= 3 && (ActiveIntensityTier == 1 || ActiveIntensityTier == 2) && CurrentBuiltinPool == TEXT("combat") && bTrackHeldEnough)
        {
            PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::STCrossfadeSec);
        }
    }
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
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.30f, 0.f, 1.f);
            ImpSiege = FMath::Min(1.f, ImpSiege + 0.85f);
            TriggerSceneSwell(1.06f, 4.5f);
            break;
        case EWW3SoundtrackEvent::TroopsUnderFire:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.16f, 0.f, 1.f);
            break;
        case EWW3SoundtrackEvent::UnitLost:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.12f, 0.f, 1.f);
            ImpLoss = FMath::Min(1.f, ImpLoss + 0.35f);
            break;
        case EWW3SoundtrackEvent::EnemyDestroyed:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.14f, 0.f, 1.f);
            ImpPush = FMath::Min(1.f, ImpPush + 0.75f);
            TriggerSceneSwell(1.05f, 4.0f);
            break;
        case EWW3SoundtrackEvent::MajorStrike:
            CombatIntensity = FMath::Clamp(CombatIntensity + 0.25f, 0.f, 1.f);
            ImpStrike = FMath::Min(1.f, ImpStrike + 0.90f);
            bPendingSuperweaponOverride = true;
            MajorStrikeDuckUntilSec = SubsystemTimeSec + 3.0f;
            TriggerSceneSwell(1.08f, 5.0f);
            break;
        case EWW3SoundtrackEvent::MajorVictoryMoment:
            TriggerMajorSwell(1.10f, 6.0f);
            break;
    }
    RecomputeMoodFromScene();
}

void UWW3AudioSubsystem::SetActiveFaction(FName InFactionKey)
{
    const FName Upper(*InFactionKey.ToString().ToUpper());
    if (Upper.IsNone() || Upper == ActiveFaction) return;
    ActiveFaction = Upper;
    PreloadFactionVoiceSheets(ActiveFaction);

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();

    // If currently in an active battle combat/losing/custom-calm YouTube track, switch smoothly to the new faction's soundtrack
    if (Phase == EWW3SoundtrackPhase::Combat && bYouTubeWant && !bYouTubeStandby)
    {
        EnterPhaseCombat(bManualCombatLock);
    }
    else if (Phase == EWW3SoundtrackPhase::Losing && bYouTubeWant && !bYouTubeStandby)
    {
        EnterPhaseLosing();
    }
    else if (Phase == EWW3SoundtrackPhase::Calm && bYouTubeEnabled)
    {
        FString DummyVid, DummyList;
        if (TryResolveCustomYouTubeSlot(Upper.ToString().ToLower() + TEXT("_calm"), DummyVid, DummyList) || (bYouTubeWant && !bYouTubeStandby))
        {
            EnterPhaseCalm(false);
        }
        else if (const FFactionSoundtrackConfig* Cfg = GetFactionConfig(ActiveFaction))
        {
            ActivePlaylistLabel = Cfg->Label;
        }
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
    // Preload active faction voice JSON sheets (and audio banks) at match start so combat never blocks GameThread on disk I/O
    PreloadFactionVoiceSheets(ActiveFaction);
    CombatIntensity = 0.f;
    ScreenHeat = 0.f;
    ImpStrike = ImpSiege = ImpPush = ImpLoss = 0.f;
    bHasSceneSnapshot = false;
    LastScene = FWW3BattleSceneSnapshot();
    LastScene.bIsSandbox = bIsSandbox;
    LosingTracker.Reset();
    ActiveIntensityTier = 0;
    IntensityTierEnteredAtSec = SubsystemTimeSec;
    LastYouTubeIntensitySwapAtSec = -99.f;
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

    // Fade out active combat VO immediately on pause so lines don't play over the pause menu
    if (bBattlePaused && ActiveVOComponent)
    {
        ActiveVOComponent->bAutoDestroy = true;
        ActiveVOComponent->FadeOut(0.15f, 0.f);
        ActiveVOComponent = nullptr;
        ActiveVORemaining = 0.f;
    }

    // Pause/resume all looping combat UAudioComponents cleanly via SetPaused(bBattlePaused)
    SetAllCombatLoopsPaused(bBattlePaused);

    // Keep battle music alive cleanly ducked to 35% (or paused only if user manually paused)
    for (FBuiltinDeck& Deck : BuiltinDecks)
    {
        if (IsValid(Deck.Comp.Get()))
        {
            Deck.Comp->SetPaused(bYouTubeUserPaused);
        }
    }

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        if (bBattlePaused)
        {
            YouTubeHost->CancelPendingCrossfade();
            bYouTubeDualDeckCrossfadePending = false;
        }
        if (bYouTubeUserPaused)
        {
            YouTubeHost->CancelPendingCrossfade();
            YouTubeHost->Pause();
        }
        else if ((bYouTubeWant && !bYouTubeStandby) || bYouTubeFadingOutToPause || bYouTubeFadingToStandby)
        {
            const int32 TargetVol = ComputeYouTubeTargetVolume();
            YouTubeHost->SetMuted(TargetVol <= 0);
            YouTubeHost->SetVolume(TargetVol, true);
            if (!bBattlePaused && !bYouTubePlaying && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby)
            {
                YouTubeHost->Play();
            }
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

    // 1. Smooth asymmetric voice duck envelope (8.0/s down, 1.8/s up — NO instant snaps!) & smooth swell release
    if (VoiceDuckRemaining > 0.f)
    {
        VoiceDuckRemaining -= DeltaSeconds;
        if (VoiceDuckRemaining <= 0.f)
        {
            VoiceDuckRemaining = 0.f;
            VoiceDuckTarget = 1.0f;
        }
    }
    const float DesiredVoiceDuck = (VoiceDuckRemaining > 0.f) ? VoiceDuckTarget : 1.0f;
    if (!FMath::IsNearlyEqual(VoiceDuckMult, DesiredVoiceDuck, 0.002f))
    {
        const float DuckRate = (DesiredVoiceDuck < VoiceDuckMult)
            ? WW3SoundtrackConst::VoiceDuckAttackPerSec
            : WW3SoundtrackConst::VoiceDuckReleasePerSec;
        VoiceDuckMult = (VoiceDuckMult < DesiredVoiceDuck)
            ? FMath::Min(DesiredVoiceDuck, VoiceDuckMult + DuckRate * DeltaSeconds)
            : FMath::Max(DesiredVoiceDuck, VoiceDuckMult - DuckRate * DeltaSeconds);
        ApplyMixVolumes();
    }
    else if (VoiceDuckMult != DesiredVoiceDuck)
    {
        VoiceDuckMult = DesiredVoiceDuck;
        ApplyMixVolumes();
    }

    if (SwellRemaining > 0.f)
    {
        SwellRemaining -= DeltaSeconds;
        if (SwellRemaining < 0.f) SwellRemaining = 0.f;
    }
    else if (SwellMult > 1.001f)
    {
        SwellMult = FMath::Max(1.0f, SwellMult - WW3SoundtrackConst::SwellReleasePerSec * DeltaSeconds);
        ApplyMixVolumes();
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

    // 3. Smooth YouTube fade ramp:
    //    - Fade-IN ONLY ramps once bYouTubePlaying == true (stays held at 0.05f while buffering!)
    //    - Fade-OUT always ramps smoothly down to 0.0f before pausing/muting/shutting down
    bool bHitFadeTargetThisTick = false;
    if (YouTubeFadeTarget > YouTubeFade)
    {
        if (!bYouTubePlaying)
        {
            YouTubeFade = 0.05f;
        }
        else if (!FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.004f))
        {
            YouTubeFade = FMath::Min(YouTubeFadeTarget, YouTubeFade + YouTubeFadeRate * DeltaSeconds);
            if (FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.004f))
            {
                YouTubeFade = YouTubeFadeTarget;
                bHitFadeTargetThisTick = true;
            }
        }
    }
    else if (YouTubeFadeTarget < YouTubeFade)
    {
        if (!FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.004f))
        {
            YouTubeFade = FMath::Max(YouTubeFadeTarget, YouTubeFade - YouTubeFadeRate * DeltaSeconds);
        }
        if (FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.004f))
        {
            YouTubeFade = YouTubeFadeTarget;
            bHitFadeTargetThisTick = true;
            if (bYouTubeFadingToStandby || bYouTubeFadingOutToPause)
            {
                const bool bGoStandby = bYouTubeFadingToStandby;
                const bool bShutdown = bPendingYouTubeShutdownAfterFade;
                bYouTubeFadingToStandby = false;
                bYouTubeFadingOutToPause = false;
                bPendingYouTubeShutdownAfterFade = false;
                bYouTubeStandby = bGoStandby;
                bYouTubePlaying = false;
                YouTubeFade = 0.05f;
                YouTubeFadeTarget = 0.05f;
                if (bGoStandby)
                {
                    YouTubeStatusStr = TEXT("standby (calm)");
                }
                if (YouTubeHost.IsValid())
                {
                    if (bShutdown)
                    {
                        YouTubeHost->Shutdown();
                        YouTubeHost.Reset();
                        bYouTubeApiReady = false;
                        bYouTubePlayerReady = false;
                        LoadedYouTubeSlotKey.Reset();
                        LoadedYouTubeSig.Reset();
                    }
                    else
                    {
                        YouTubeHost->SetVolume(0, true);
                        YouTubeHost->SetMuted(true);
                        YouTubeHost->Pause();
                    }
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

    // 4. Smooth asymmetric energy volume riding
    const float DesiredEnergy = ComputeDesiredEnergy();
    if (FMath::Abs(DesiredEnergy - EnergyMult) > 0.005f)
    {
        const float MaxStep = (DesiredEnergy > EnergyMult) ? (0.32f * DeltaSeconds) : (0.08f * DeltaSeconds);
        EnergyMult += FMath::Clamp(DesiredEnergy - EnergyMult, -MaxStep, MaxStep);
    }

    // 5. Smooth YouTube linear volume interpolation + 8 Hz steady-state / ~12 Hz active-ramp sync
    {
        const float PauseDuck = bBattlePaused ? 0.35f : 1.0f;
        const float FadeGain = FMath::Sin(FMath::Clamp(YouTubeFade, 0.f, 1.f) * HALF_PI);
        const float SafeVoiceDuck = FMath::Clamp(VoiceDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
        const float SafeCombatDuck = FMath::Clamp(CombatDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
        const float SafeSwell = FMath::Clamp(SwellMult, 1.0f, 1.10f);
        const float NormGain = ComputeCurrentYouTubeGainMultiplier();
        const float TargetLinear = (MasterVolume <= 0.01f || MusicVolume <= 0.01f || (bYouTubeUserPaused && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby))
            ? 0.f
            : FMath::Clamp(MasterVolume * MusicVolume * NormGain * SafeVoiceDuck * SafeCombatDuck * SafeSwell * EnergyMult * FadeGain * PauseDuck, 0.f, 1.f);
        if (SmoothedYouTubeLinearVol < 0.f || bYouTubeFadingOutToPause || bYouTubeFadingToStandby)
        {
            SmoothedYouTubeLinearVol = TargetLinear;
        }
        else
        {
            SmoothedYouTubeLinearVol = FMath::FInterpTo(SmoothedYouTubeLinearVol, TargetLinear, DeltaSeconds, 7.0f);
        }
    }

    const bool bActiveVolumeRamp =
        !FMath::IsNearlyEqual(YouTubeFade, YouTubeFadeTarget, 0.004f) ||
        !FMath::IsNearlyEqual(VoiceDuckMult, DesiredVoiceDuck, 0.003f) ||
        !FMath::IsNearlyEqual(CombatDuckMult, CombatDuckTarget, 0.004f) ||
        FMath::Abs(DesiredEnergy - EnergyMult) > 0.006f ||
        bYouTubeFadingToStandby || bYouTubeFadingOutToPause;
    const float SyncCadence = bActiveVolumeRamp ? WW3SoundtrackConst::YouTubeSyncRampSec : WW3SoundtrackConst::YouTubeSyncSteadySec;

    LastYouTubeSyncAccum += DeltaSeconds;
    if (bHitFadeTargetThisTick || LastYouTubeSyncAccum >= SyncCadence)
    {
        LastYouTubeSyncAccum = 0.f;
        SyncYouTubePlaybackAndVolume(bHitFadeTargetThisTick);
    }

    // Independent 4 Hz load timeout watchdog (handles both cold-start and dual-deck preload timeouts)
    YouTubeWatchdogAccum += DeltaSeconds;
    if (YouTubeWatchdogAccum >= 0.25f)
    {
        YouTubeWatchdogAccum = 0.f;
        if (bYouTubeWant && !bYouTubeStandby && !bYouTubeUserPaused && !bBattlePaused && YouTubeLoadStartedAtSec > 0.0)
        {
            if (FPlatformTime::Seconds() - YouTubeLoadStartedAtSec > WW3SoundtrackConst::YTLoadTimeoutSec)
            {
                if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
                {
                    YouTubeHost->CancelPendingCrossfade();
                }
                if (bYouTubeDualDeckCrossfadePending && bYouTubePlaying)
                {
                    // Standby deck failed to buffer in time — keep active deck playing uninterrupted!
                    bYouTubeDualDeckCrossfadePending = false;
                    YouTubeLoadStartedAtSec = 0.0;
                    YouTubeStatusStr = TEXT("playing");
                    UE_LOG(LogTemp, Warning, TEXT("WW3_YT: Standby deck crossfade timed out for slot=%s; keeping active deck playing."), *LoadedYouTubeSlotKey);
                }
                else if (!bYouTubePlaying)
                {
                    if (!CurrentYouTubeVid.IsEmpty())
                    {
                        SessionBadVideoIds.Add(CurrentYouTubeVid);
                    }
                    ++ConsecutiveYouTubeFailures;
                    YouTubeLoadStartedAtSec = 0.0;
                    if (ConsecutiveYouTubeFailures >= WW3SoundtrackConst::MaxConsecutiveYouTubeFailures || LoadedYouTubeSlotKey == TEXT("gen"))
                    {
                        FailedSlotAtSec.Add(LoadedYouTubeSlotKey, FPlatformTime::Seconds());
                        FallbackToBuiltin(TEXT("autoplay or load timeout"));
                    }
                    else
                    {
                        UE_LOG(LogTemp, Warning, TEXT("WW3_YT: Load timeout (%d/%d) for slot=%s vid=%s — skipping to next playable track."),
                            ConsecutiveYouTubeFailures, WW3SoundtrackConst::MaxConsecutiveYouTubeFailures, *LoadedYouTubeSlotKey, *CurrentYouTubeVid);
                        YouTubeTrackTransitionGraceUntil = FPlatformTime::Seconds() + WW3SoundtrackConst::YouTubeTrackTransitionGraceSec;
                        StartYouTubeSlot(LoadedYouTubeSlotKey, LoadedYouTubeSlotKey == TEXT("gen"), false, true);
                    }
                }
            }
        }
    }

    // 6. Battle Pause Guard — CHECK FIRST before bInMainMenu so Pause Menu NEVER hijacks or destroys battle music!
    if (bBattlePaused)
    {
        TickBuiltinDecks(DeltaSeconds);
        return;
    }

    // 7. Outcome / Main Menu / Battle Phase Transitions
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

    // 8. Live Battle Adaptive Transitions (Last Stand / Combat / Calm with hysteresis, MinTrackDwellSec & emergency overrides!)
    {
        const FString FacSlot = ActiveFaction.ToString().ToLower();
        const bool bCanYTCombat = bYouTubeEnabled && CanUseYouTube(FacSlot);
        const bool bCanYTLosing = bYouTubeEnabled && CanUseYouTube(FacSlot + TEXT("_sad"));
        const float DwellSec = SubsystemTimeSec - PhaseEnteredAtSec;
        const float TrackDwell = SubsystemTimeSec - TrackStartedAtSec;
        const bool bTrackHeldEnough = (TrackDwell >= WW3SoundtrackConst::MinTrackDwellSec);
        const bool bEmergencyReady = HasTrueEmergencyOverride()
            && ((SubsystemTimeSec - LastEmergencyOverrideAtSec) >= WW3SoundtrackConst::EmergencyOverrideCooldownSec);
        const bool bLosing = EvaluateFactionLosing(DeltaSeconds);

        if (bLosing && (bCanYTLosing || Phase != EWW3SoundtrackPhase::Losing))
        {
            if (Phase != EWW3SoundtrackPhase::Losing && !bYouTubeFadingToStandby && !(bManualCombatLock && DwellSec < 8.0f) && (bEmergencyReady || bTrackHeldEnough))
            {
                if (bEmergencyReady)
                {
                    LastEmergencyOverrideAtSec = SubsystemTimeSec;
                    bPendingSuperweaponOverride = false;
                }
                EnterPhaseLosing();
            }
        }
        else if (Phase == EWW3SoundtrackPhase::Losing && !bYouTubeFadingToStandby && DwellSec >= WW3SoundtrackConst::YTDwellLosingSec && bTrackHeldEnough)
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
                (bEmergencyReady || DwellSec >= WW3SoundtrackConst::YTDwellCalmSec))
            {
                if (bEmergencyReady)
                {
                    LastEmergencyOverrideAtSec = SubsystemTimeSec;
                    bPendingSuperweaponOverride = false;
                }
                EnterPhaseCombat(false);
            }
            else if (Phase == EWW3SoundtrackPhase::Combat && !bManualCombatLock && !bYouTubeFadingToStandby &&
                     CombatIntensity < WW3SoundtrackConst::YTCoolThreshold &&
                     DwellSec >= WW3SoundtrackConst::YTDwellCombatSec &&
                     bTrackHeldEnough)
            {
                EnterPhaseCalm(true);
            }
        }
        else if (!bCanYTCombat && !IsYouTubeAudibleOrTransitioning())
        {
            // Pure built-in orchestral soundtrack adaptive state machine (hot=0.35, cool=0.10, dwell=14s/45s)
            const float BuiltinDwell = SubsystemTimeSec - BuiltinPoolSinceSec;
            if (CurrentBuiltinPool == TEXT("calm") && CombatIntensity >= WW3SoundtrackConst::STHotThreshold &&
                (bEmergencyReady || BuiltinDwell >= WW3SoundtrackConst::STDwellCalmSec))
            {
                if (bEmergencyReady)
                {
                    LastEmergencyOverrideAtSec = SubsystemTimeSec;
                    bPendingSuperweaponOverride = false;
                }
                Phase = EWW3SoundtrackPhase::Combat;
                PhaseEnteredAtSec = SubsystemTimeSec;
                PlayBuiltinPool(TEXT("combat"), WW3SoundtrackConst::STCrossfadeSec);
            }
            else if (CurrentBuiltinPool == TEXT("combat") && CombatIntensity < WW3SoundtrackConst::STCoolThreshold && BuiltinDwell >= WW3SoundtrackConst::STDwellCombatSec && bTrackHeldEnough)
            {
                Phase = EWW3SoundtrackPhase::Calm;
                PhaseEnteredAtSec = SubsystemTimeSec;
                PlayBuiltinPool(TEXT("calm"), WW3SoundtrackConst::STCrossfadeSec);
            }
            else if (ActiveBuiltinDeck < 0)
            {
                PlayBuiltinPool(CombatIntensity >= WW3SoundtrackConst::STHotThreshold ? TEXT("combat") : TEXT("calm"), 1.6f);
            }
        }

        RecomputeMoodFromScene();
        EvaluateIntensityTierTransitions();
    }

    TickBuiltinDecks(DeltaSeconds);
}

void UWW3AudioSubsystem::SyncYouTubePlaybackAndVolume(bool bForceVolume)
{
    if (!YouTubeHost.IsValid() || !YouTubeHost->IsInitialized() || !bYouTubePlayerReady) return;
    const bool bAllowFadeAudio = bYouTubeFadingOutToPause || bYouTubeFadingToStandby;
    if ((!bYouTubeWant && !bAllowFadeAudio) || (bYouTubeStandby && !bAllowFadeAudio) || (bYouTubeUserPaused && !bAllowFadeAudio))
    {
        YouTubeHost->SetVolume(0, true);
        return;
    }
    const int32 TargetVol = ComputeYouTubeTargetVolume();
    YouTubeHost->SetMuted(TargetVol <= 0);
    YouTubeHost->SetVolume(TargetVol, bForceVolume || TargetVol == 0);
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
    UE_LOG(LogTemp, Display, TEXT("WW3_YT: Player ready (Slot=%s Want=%d Paused=%d Xfade=%d)"),
        *LoadedYouTubeSlotKey, bYouTubeWant ? 1 : 0, bYouTubeUserPaused ? 1 : 0, bYouTubeDualDeckCrossfadePending ? 1 : 0);
    bYouTubePlayerReady = true;
    if (bYouTubeDualDeckCrossfadePending && bYouTubePlaying)
    {
        // Standby deck initialized while active deck is playing; JS handles silent preload + 2.2s sin/cos crossfade
        return;
    }
    // NOTE: Do NOT clear YouTubeLoadStartedAtSec here! Keep watchdog armed until State == 1 (PLAYING),
    // so if Chromium autoplay blocks playback (stuck in UNSTARTED -1 or CUED 5), we fall back cleanly!
    YouTubeStatusStr = TEXT("ready");
    if (!bYouTubeWant || bYouTubeStandby || bYouTubeUserPaused || bYouTubeFadingOutToPause || bYouTubeFadingToStandby)
    {
        if (YouTubeHost.IsValid() && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby)
        {
            YouTubeHost->SetMuted(true);
            YouTubeHost->Pause();
        }
        return;
    }
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume(), true);
        YouTubeHost->TriggerAutoplayGesture();
        YouTubeHost->Play();
    }
}

void UWW3AudioSubsystem::HandleYouTubeStateChange(int32 State, const FString& VideoId, const FString& Title)
{
    UE_LOG(LogTemp, Display, TEXT("WW3_YT_STATE: State=%d Slot=%s Vid=%s Title=%s"), State, *LoadedYouTubeSlotKey, *VideoId, *Title);
    if ((State == -1 || State == 5) && bYouTubeWant && !bYouTubeStandby && !bYouTubeUserPaused && !bYouTubePlaying && YouTubeHost.IsValid())
    {
        YouTubeHost->TriggerAutoplayGesture();
        YouTubeHost->Play();
    }
    // YT.PlayerState: -1 UNSTARTED, 0 ENDED, 1 PLAYING, 2 PAUSED, 3 BUFFERING, 5 CUED
    const bool bVideoChanged = (!VideoId.IsEmpty() && VideoId != CurrentYouTubeVid);
    if (!VideoId.IsEmpty())
    {
        if (bVideoChanged)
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
        if (!bYouTubeWant || bYouTubeStandby || bYouTubeUserPaused || bYouTubeFadingOutToPause || bYouTubeFadingToStandby)
        {
            if (YouTubeHost.IsValid())
            {
                YouTubeHost->CancelPendingCrossfade();
                // During fade-out-to-pause (or if an unexpected standby deck starts), DO pause/mute immediately!
                if (bYouTubeFadingOutToPause || !bYouTubeFadingToStandby || bYouTubeDualDeckCrossfadePending || !bYouTubePlaying)
                {
                    YouTubeHost->SetMuted(true);
                    YouTubeHost->Pause();
                    bYouTubePlaying = false;
                    bYouTubeFadingOutToPause = false;
                    bYouTubeDualDeckCrossfadePending = false;
                }
            }
            else
            {
                bYouTubePlaying = false;
            }
            return;
        }
        bYouTubePlaying = true;
        ConsecutiveYouTubeFailures = 0;
        YouTubeTrackTransitionGraceUntil = 0.0;
        YouTubeLoadStartedAtSec = 0.0;
        YouTubeStatusStr = TEXT("playing");
        if (bVideoChanged || bYouTubeDualDeckCrossfadePending || bYouTubeCrossfadeInPending)
        {
            TrackStartedAtSec = SubsystemTimeSec;
        }
        if (bYouTubeDualDeckCrossfadePending)
        {
            // Standby deck just began its 2.2s equal-power sin/cos JS crossfade from active deck
            bYouTubeDualDeckCrossfadePending = false;
            YouTubeFadeTarget = 1.0f;
            FadeOutBuiltinAll(0.8f);
        }
        else if (bYouTubeCrossfadeInPending)
        {
            // Built-in -> YouTube transition: reset YouTubeFade to 0.05f right as PLAYING begins and ramp up smoothly
            bYouTubeCrossfadeInPending = false;
            YouTubeFade = 0.05f;
            YouTubeFadeTarget = 1.0f;
            YouTubeFadeRate = (1.0f - 0.05f) / WW3SoundtrackConst::YTCrossfadeSec;
            FadeOutBuiltinAll(WW3SoundtrackConst::YTCrossfadeSec);
        }
        else if (!bYouTubeFadingToStandby && !bYouTubeFadingOutToPause)
        {
            FadeOutBuiltinAll(0.8f);
        }
        SyncYouTubePlaybackAndVolume(true);
        UE_LOG(LogTemp, Display, TEXT("WW3_YT_PLAYING: [%s] %s (%s)"), *LoadedYouTubeSlotKey, *CurrentYouTubeTitle, *CurrentYouTubeVid);
    }
    else if (State == 2) // PAUSED
    {
        bYouTubePlaying = false;
        if (bYouTubeStandby || bYouTubeUserPaused || bBattlePaused)
        {
            YouTubeTrackTransitionGraceUntil = 0.0;
        }
        YouTubeStatusStr = bYouTubeStandby ? TEXT("standby (calm)") : (bBattlePaused ? TEXT("paused (battle)") : TEXT("paused"));
    }
    else if (State == 3) // BUFFERING
    {
        if (!bYouTubeStandby) YouTubeStatusStr = TEXT("loading");
    }
    else if (State == 0) // ENDED
    {
        bYouTubePlaying = false;
        if (bYouTubeWant && !bYouTubeStandby && !bYouTubeUserPaused && !bYouTubeFadingOutToPause && !bYouTubeFadingToStandby)
        {
            // Hold a 3.5s grace window while YouTube transitions to nextVideo() so Built-in combat WAVs never start on top!
            YouTubeTrackTransitionGraceUntil = FPlatformTime::Seconds() + WW3SoundtrackConst::YouTubeTrackTransitionGraceSec;
            TrackStartedAtSec = SubsystemTimeSec;

            if (bQueuedMoodUpdateAtTrackEnd && !QueuedTrackBoundarySlotKey.IsEmpty())
            {
                const FString NextBoundarySlot = QueuedTrackBoundarySlotKey;
                bQueuedMoodUpdateAtTrackEnd = false;
                QueuedTrackBoundarySlotKey.Reset();
                StartYouTubeSlot(NextBoundarySlot, false, false, true);
            }
        }
    }
}

void UWW3AudioSubsystem::MarkYouTubeVideoBad(const FString& VideoId)
{
    if (!VideoId.IsEmpty())
    {
        SessionBadVideoIds.Add(VideoId);
    }
}

void UWW3AudioSubsystem::HandleYouTubeError(int32 ErrorCode, const FString& VideoId)
{
    if (!VideoId.IsEmpty())
    {
        SessionBadVideoIds.Add(VideoId);
    }
    ++ConsecutiveYouTubeFailures;

    if (ErrorCode != 153 && ConsecutiveYouTubeFailures < WW3SoundtrackConst::MaxConsecutiveYouTubeFailures &&
        bYouTubeWant && !bYouTubeStandby && !bYouTubeUserPaused && YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_YT_ERROR: Code=%d Slot=%s Vid=%s (%d/%d) — skipping broken track without blacking out faction."),
            ErrorCode, *LoadedYouTubeSlotKey, *VideoId, ConsecutiveYouTubeFailures, WW3SoundtrackConst::MaxConsecutiveYouTubeFailures);
        YouTubeTrackTransitionGraceUntil = FPlatformTime::Seconds() + WW3SoundtrackConst::YouTubeTrackTransitionGraceSec;
        StartYouTubeSlot(LoadedYouTubeSlotKey, LoadedYouTubeSlotKey == TEXT("gen"), false, true);
        return;
    }

    UE_LOG(LogTemp, Warning, TEXT("WW3_YT_ERROR: Code=%d Slot=%s Vid=%s (%d/%d) — falling back to built-in orchestral soundtrack (cooldown %.0fs)."),
        ErrorCode, *LoadedYouTubeSlotKey, *VideoId, ConsecutiveYouTubeFailures, WW3SoundtrackConst::MaxConsecutiveYouTubeFailures, WW3SoundtrackConst::YTRetryCooldownSec);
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
    if (bYouTubeEnabled && bYouTubeWant && bYouTubeStandby)
    {
        EnterPhaseCombat(true);
        return;
    }
    if (bYouTubeEnabled && bYouTubeWant && bYouTubePlaying && bYouTubePlayerReady && YouTubeHost.IsValid())
    {
        bYouTubeUserPaused = false;
        TrackStartedAtSec = SubsystemTimeSec;
        YouTubeTrackTransitionGraceUntil = FPlatformTime::Seconds() + WW3SoundtrackConst::YouTubeTrackTransitionGraceSec;
        FadeOutBuiltinAll(0.4f);
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->NextVideo();
        return;
    }

    // Built-in orchestral mode or YouTube fallback: guarantee YouTube is muted/paused so tracks NEVER overlap
    if (YouTubeHost.IsValid())
    {
        YouTubeHost->CancelPendingCrossfade();
        YouTubeHost->SetMuted(true);
        YouTubeHost->Pause();
    }
    bYouTubeUserPaused = false;
    const FString Pool = CurrentBuiltinPool.IsEmpty() ? GetBuiltinPoolForCurrentPhase() : CurrentBuiltinPool;
    PlayBuiltinPoolStep(Pool, +1, 0.9f);
}

void UWW3AudioSubsystem::SoundtrackPrevTrack()
{
    if (bYouTubeEnabled && bYouTubeWant && !bYouTubeStandby && bYouTubePlaying && bYouTubePlayerReady && YouTubeHost.IsValid())
    {
        bYouTubeUserPaused = false;
        TrackStartedAtSec = SubsystemTimeSec;
        YouTubeTrackTransitionGraceUntil = FPlatformTime::Seconds() + WW3SoundtrackConst::YouTubeTrackTransitionGraceSec;
        FadeOutBuiltinAll(0.4f);
        YouTubeHost->SetMuted(false);
        YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
        YouTubeHost->PrevVideo();
        return;
    }

    if (YouTubeHost.IsValid())
    {
        YouTubeHost->CancelPendingCrossfade();
        YouTubeHost->SetMuted(true);
        YouTubeHost->Pause();
    }
    bYouTubeUserPaused = false;
    const FString Pool = CurrentBuiltinPool.IsEmpty() ? GetBuiltinPoolForCurrentPhase() : CurrentBuiltinPool;
    PlayBuiltinPoolStep(Pool, -1, 0.9f);
}

void UWW3AudioSubsystem::SoundtrackTogglePlayPause()
{
    if (bYouTubeEnabled && bYouTubeWant && bYouTubeStandby)
    {
        EnterPhaseCombat(true);
        return;
    }
    if (bYouTubeEnabled && bYouTubeWant && YouTubeHost.IsValid() && bYouTubePlayerReady && (bYouTubePlaying || (bYouTubeUserPaused && ActiveBuiltinDeck < 0)))
    {
        if (bYouTubePlaying)
        {
            bYouTubeUserPaused = true;
            bYouTubePlaying = false;
            YouTubeTrackTransitionGraceUntil = 0.0;
            YouTubeHost->CancelPendingCrossfade();
            YouTubeHost->Pause();
            YouTubeStatusStr = TEXT("paused");
        }
        else
        {
            bYouTubeUserPaused = false;
            FadeOutBuiltinAll(0.4f);
            YouTubeHost->SetMuted(false);
            YouTubeHost->SetVolume(ComputeYouTubeTargetVolume());
            YouTubeHost->Play();
        }
        return;
    }

    // Built-in deck play/pause toggle
    if (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && IsValid(BuiltinDecks[ActiveBuiltinDeck].Comp.Get()))
    {
        const bool bNewPaused = !BuiltinDecks[ActiveBuiltinDeck].Comp->bIsPaused;
        for (FBuiltinDeck& Deck : BuiltinDecks)
        {
            if (IsValid(Deck.Comp.Get()))
            {
                Deck.Comp->SetPaused(bNewPaused);
            }
        }
        bYouTubeUserPaused = bNewPaused;
        ApplyMixVolumes();
    }
    else
    {
        bYouTubeUserPaused = false;
        PlayBuiltinPool(GetBuiltinPoolForCurrentPhase(), 0.9f);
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

    if (YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
    {
        YouTubeHost->CancelPendingCrossfade();
    }
    bYouTubeDualDeckCrossfadePending = false;
    bQueuedMoodUpdateAtTrackEnd = false;
    QueuedTrackBoundarySlotKey.Reset();

    const FString FacSlot = ActiveFaction.ToString().ToLower();
    FailedSlotAtSec.Remove(FacSlot);
    FailedSlotAtSec.Remove(FacSlot + TEXT("_sad"));

    if (bYouTubeWant && !bYouTubeStandby && Phase != EWW3SoundtrackPhase::Menu && Phase != EWW3SoundtrackPhase::Calm)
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
        // Smooth 1.0s fade-out before shutting down CEF host if YouTube was audible
        const bool bWasAudible = bYouTubePlaying && YouTubeHost.IsValid() && YouTubeHost->IsInitialized();
        FallbackToBuiltin(TEXT("disabled"));
        if (bWasAudible)
        {
            bPendingYouTubeShutdownAfterFade = true;
        }
        else if (YouTubeHost.IsValid())
        {
            YouTubeHost->Shutdown();
            YouTubeHost.Reset();
            bYouTubeApiReady = false;
            bYouTubePlayerReady = false;
            LoadedYouTubeSlotKey.Reset();
            LoadedYouTubeSig.Reset();
        }
    }
    else
    {
        if (Phase == EWW3SoundtrackPhase::Menu) EnterPhaseMenu(true);
        else if (Phase == EWW3SoundtrackPhase::Losing) EnterPhaseLosing();
        else if (Phase == EWW3SoundtrackPhase::Combat || !bActionMatching) EnterPhaseCombat(false);
        else EnterPhaseCalm(false);
    }
}

void UWW3AudioSubsystem::ReloadActiveSlotIfMatching(const FString& NormalizedSlotKey)
{
    if (!bYouTubeEnabled || (!bHasInitializedMusic && !bYouTubeWant && ActiveBuiltinDeck < 0))
    {
        return;
    }

    const FString FacKey = ActiveFaction.ToString().ToLower();
    if (Phase == EWW3SoundtrackPhase::Menu && NormalizedSlotKey == TEXT("gen"))
    {
        EnterPhaseMenu(true);
    }
    else if (Phase == EWW3SoundtrackPhase::Calm && (NormalizedSlotKey == (FacKey + TEXT("_calm")) || NormalizedSlotKey == TEXT("gen_calm")))
    {
        EnterPhaseCalm(false);
    }
    else if (Phase == EWW3SoundtrackPhase::Combat && NormalizedSlotKey == FacKey)
    {
        StartYouTubeSlot(FacKey, false, false);
    }
    else if (Phase == EWW3SoundtrackPhase::Losing && NormalizedSlotKey == (FacKey + TEXT("_stand")))
    {
        StartYouTubeSlot(FacKey + TEXT("_sad"), false, false);
    }
}

bool UWW3AudioSubsystem::SetCustomYouTubeUrl(const FString& SlotKey, const FString& RawUrlOrId)
{
    const FString NormKey = NormalizeCustomSlotKey(SlotKey);
    if (NormKey.IsEmpty())
    {
        return false;
    }

    const FString Trimmed = RawUrlOrId.TrimStartAndEnd();
    if (Trimmed.IsEmpty())
    {
        ClearCustomYouTubeUrl(NormKey);
        return false;
    }

    FString VidId, PlaylistId;
    if (!ParseYouTubeUrl(Trimmed, VidId, PlaylistId))
    {
        return false;
    }

    CustomYouTubeUrls.Add(NormKey, Trimmed);
    FailedSlotAtSec.Remove(NormKey);
    FailedSlotAtSec.Remove(SlotKey.TrimStartAndEnd().ToLower());
    if (NormKey.EndsWith(TEXT("_stand")))
    {
        FailedSlotAtSec.Remove(NormKey.Left(NormKey.Len() - 6) + TEXT("_sad"));
    }
    SaveSoundtrackPreferences();
    ReloadActiveSlotIfMatching(NormKey);
    return true;
}

FString UWW3AudioSubsystem::GetCustomYouTubeUrl(const FString& SlotKey) const
{
    const FString NormKey = NormalizeCustomSlotKey(SlotKey);
    if (NormKey.IsEmpty())
    {
        return FString();
    }
    if (const FString* Found = CustomYouTubeUrls.Find(NormKey))
    {
        return *Found;
    }
    return FString();
}

void UWW3AudioSubsystem::ClearCustomYouTubeUrl(const FString& SlotKey)
{
    const FString NormKey = NormalizeCustomSlotKey(SlotKey);
    if (NormKey.IsEmpty())
    {
        return;
    }
    if (CustomYouTubeUrls.Remove(NormKey) > 0)
    {
        FailedSlotAtSec.Remove(NormKey);
        FailedSlotAtSec.Remove(SlotKey.TrimStartAndEnd().ToLower());
        if (NormKey.EndsWith(TEXT("_stand")))
        {
            FailedSlotAtSec.Remove(NormKey.Left(NormKey.Len() - 6) + TEXT("_sad"));
        }
        SaveSoundtrackPreferences();
        ReloadActiveSlotIfMatching(NormKey);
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
    // Clicking the YT button while YouTube mode is OFF opts the user into YouTube mode and shows the mini-player
    if (!bYouTubeEnabled)
    {
        SetYouTubeSoundtrackEnabled(true);
        if (EnsureYouTubeHost() && YouTubeHost.IsValid())
        {
            YouTubeHost->SetVideoExpanded(true);
        }
        return;
    }
    if (EnsureYouTubeHost() && YouTubeHost.IsValid() && YouTubeHost->IsInitialized())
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
    const bool bYtLive = IsYouTubeAudibleOrTransitioning();
    const bool bBuiltinActive = (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && IsValid(BuiltinDecks[ActiveBuiltinDeck].Comp.Get()) &&
        BuiltinDecks[ActiveBuiltinDeck].Comp->IsPlaying() && !BuiltinDecks[ActiveBuiltinDeck].Comp->bIsPaused);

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
    // Reflect active playback accurately for both YouTube and built-in orchestral (default or fallback)
    Out.bYouTubePlaying = bYtLive || (bBuiltinActive && !bYouTubeUserPaused && !bYouTubeStandby);
    Out.bYouTubeStandby = bYouTubeStandby;
    Out.bUserPaused = bYouTubeUserPaused;
    Out.bVideoExpanded = YouTubeHost.IsValid() && YouTubeHost->IsVideoExpanded();
    Out.bUsingFallback = bYouTubeEnabled && !bYtLive && !bYouTubeStandby && bBuiltinActive;
    Out.bInMainMenu = (Phase == EWW3SoundtrackPhase::Menu);
    Out.Heat = CombatIntensity;
    Out.ScreenHeat = ScreenHeat;
    Out.Energy = EnergyMult;

    if (bYtLive)
    {
        Out.TrackTitle = CurrentYouTubeTitle.IsEmpty() ? ActivePlaylistLabel : CurrentYouTubeTitle;
        Out.StatusText = FString::Printf(TEXT("%s (%s): %s"), *Out.MoodTag, *ActivePlaylistLabel, *Out.TrackTitle);
    }
    else
    {
        const FBuiltinTrackInfo* BInfo = BuiltinTrackById.Find(CurrentBuiltinTrackId);
        Out.TrackTitle = FormatBuiltinTrackTitle(CurrentBuiltinTrackId, BInfo);
        Out.TrackAuthor = BInfo ? BInfo->Author : TEXT("WW3 Orchestral Score");

        if (bYouTubeStandby)
        {
            Out.StatusText = FString::Printf(TEXT("%s (%s) · %s ready"), *Out.MoodTag, *Out.TrackTitle, *ActivePlaylistLabel);
        }
        else if (bYouTubeWant)
        {
            Out.StatusText = FString::Printf(TEXT("%s · %s (connecting %s...)"), *Out.MoodTag, *Out.TrackTitle, *ActivePlaylistLabel);
        }
        else if (Out.bUsingFallback)
        {
            Out.StatusText = FString::Printf(TEXT("%s · %s — %s (Orchestral)"), *Out.MoodTag, *Out.TrackTitle, *Out.TrackAuthor);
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
    if (IsRunningCommandlet() || !FApp::CanEverRender() || !GEngine || !GEngine->UseSound()) return;
    UWorld* W = GetWorld();
    if (!W || !W->bAllowAudioPlayback || W->IsNetMode(NM_DedicatedServer)) return;

    bLastAmbInMainMenu = bInMainMenu;

    // Smoothly fade all ambience (Wind, Rumble, Rain, WarzoneBed) to 0.0 when battle is paused, and restore smoothly on resume
    const float TargetPauseFade = bBattlePaused ? 0.0f : 1.0f;
    if (!FMath::IsNearlyEqual(AmbiencePauseFade, TargetPauseFade, 0.002f))
    {
        const float FadeStep = 3.0f * DeltaSeconds;
        AmbiencePauseFade = (AmbiencePauseFade < TargetPauseFade)
            ? FMath::Min(TargetPauseFade, AmbiencePauseFade + FadeStep)
            : FMath::Max(TargetPauseFade, AmbiencePauseFade - FadeStep);
    }
    else
    {
        AmbiencePauseFade = TargetPauseFade;
    }

    // Dynamic Distant Warzone Ambience Bed target gain
    const float WarzoneTarget = bInMainMenu
        ? 0.f
        : (FMath::Clamp((CombatIntensity - 0.12f) / 0.70f, 0.f, 0.55f)
           * FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f)
           * FMath::Clamp(AmbiencePauseFade, 0.f, 1.f));
    const float BedInterpSpeed = (WarzoneTarget > SmoothedWarzoneBedGain) ? 1.8f : 0.7f;
    SmoothedWarzoneBedGain = FMath::FInterpTo(SmoothedWarzoneBedGain, WarzoneTarget, DeltaSeconds, BedInterpSpeed);
    if (WarzoneTarget <= 0.f && SmoothedWarzoneBedGain < 0.001f)
    {
        SmoothedWarzoneBedGain = 0.f;
    }

    auto SetAmbPaused = [](UAudioComponent* Comp, bool bPause)
    {
        if (Comp && Comp->bIsPaused != bPause)
        {
            Comp->SetPaused(bPause);
        }
    };

    if (bBattlePaused)
    {
        ApplyAmbienceVolumes(bInMainMenu);
        if (AmbiencePauseFade <= 0.001f)
        {
            SetAmbPaused(WindComponent, true);
            SetAmbPaused(RumbleComponent, true);
            SetAmbPaused(RainComponent, true);
            SetAmbPaused(WarzoneBedComp, true);
        }
        return;
    }

    // Resume any paused ambience components cleanly
    SetAmbPaused(WindComponent, false);
    SetAmbPaused(RumbleComponent, false);
    SetAmbPaused(RainComponent, false);
    SetAmbPaused(WarzoneBedComp, false);

    const float BaseAmb = FMath::Clamp(MasterVolume * AmbienceVolume, 0.f, 1.f)
        * (bInMainMenu ? 0.45f : 1.f)
        * FMath::Clamp(AmbiencePauseFade, 0.f, 1.f);

    if (BaseAmb > 0.002f)
    {
        if (!WindComponent || !WindComponent->IsPlaying())
        {
            if (USoundBase* Wind = LoadSoundCached(TEXT("/Game/Audio/Music/wind")))
            {
                WindComponent = UGameplayStatics::SpawnSound2D(W, Wind, FMath::Max(0.0001f, BaseAmb * 0.55f), 1.f, 0.f, nullptr, false, false);
            }
        }

        const float RumbleVol = BaseAmb * FMath::Lerp(0.18f, 0.95f, FMath::Max(CombatIntensity, ScreenHeat));
        if (!RumbleComponent || !RumbleComponent->IsPlaying())
        {
            if (USoundBase* Rmb = LoadSoundCached(TEXT("/Game/Audio/Music/rumble")))
            {
                RumbleComponent = UGameplayStatics::SpawnSound2D(W, Rmb, FMath::Max(0.0001f, RumbleVol), 1.f, 0.f, nullptr, false, false);
            }
        }
    }

    if (!bInMainMenu && WarzoneTarget > 0.002f)
    {
        if (!WarzoneBedComp || !WarzoneBedComp->IsPlaying())
        {
            int32 DummyIdx = INDEX_NONE;
            if (USoundBase* BedSound = PickNoRepeatSound(TEXT("Realism/WarzoneDistantBed"), DummyIdx))
            {
                WarzoneBedComp = UGameplayStatics::SpawnSound2D(W, BedSound, FMath::Max(0.0001f, SmoothedWarzoneBedGain), 1.f, 0.f, nullptr, false, false);
            }
        }
    }
    else if (bInMainMenu && WarzoneBedComp && WarzoneBedComp->IsPlaying() && SmoothedWarzoneBedGain <= 0.001f)
    {
        WarzoneBedComp->bAutoDestroy = true;
        WarzoneBedComp->FadeOut(1.0f, 0.f);
        WarzoneBedComp = nullptr;
    }

    if (bIsRaining && !bInMainMenu && BaseAmb > 0.002f)
    {
        if (!RainComponent || !RainComponent->IsPlaying())
        {
            if (USoundBase* Rain = LoadSoundCached(TEXT("/Game/Audio/Music/rain")))
            {
                RainComponent = UGameplayStatics::SpawnSound2D(W, Rain, FMath::Max(0.0001f, BaseAmb * 0.85f), 1.f, 0.f, nullptr, false, false);
            }
        }
    }
    else if (RainComponent && RainComponent->IsPlaying())
    {
        RainComponent->bAutoDestroy = true;
        RainComponent->FadeOut(1.5f, 0.f);
        RainComponent = nullptr;
    }

    // Consistently update all four ambience components (Wind, Rumble, Rain, WarzoneBed) every frame
    ApplyAmbienceVolumes(bInMainMenu);
}

void UWW3AudioSubsystem::TickAudio(float DeltaSeconds, bool bInMainMenu, int32 MatchOutcome, bool bIsRaining)
{
    const float SafeDt = FMath::Clamp(DeltaSeconds, 0.001f, 0.25f);
    LastTickDeltaSec = SafeDt;
    CombatIntensityGainThisFrame = 0.f;

    if (!bBattlePaused && CombatIntensity > 0.f)
    {
        // 10-second rolling EMA decay
        const float DecayAlpha = 1.0f - FMath::Exp(-SafeDt / WW3SoundtrackConst::IntensityDecayTauSec);
        CombatIntensity = FMath::Max(0.f, CombatIntensity * (1.0f - DecayAlpha));
        if (CombatIntensity < 0.002f) CombatIntensity = 0.f;
    }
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
            ActiveVOComponent->bAutoDestroy = true;
            ActiveVOComponent->FadeOut(0.04f, 0.f);
            ActiveVOComponent = nullptr;
        }
    }

    TickIntelligentSoundtrack(SafeDt, bInMainMenu, MatchOutcome);

    // Restrained cinema ducking: ignore routine tank cannons / regular shots, duck ONLY on Massive/Superweapon blasts (floor 0.82f)
    if (CombatDuckTarget <= 0.56f || CombatDuckHoldRemaining >= 2.35f || SubsystemTimeSec <= MajorStrikeDuckUntilSec)
    {
        CinemaDuckHoldUntilSec = FMath::Max(CinemaDuckHoldUntilSec, SubsystemTimeSec + FMath::Clamp(CombatDuckHoldRemaining, 0.5f, 3.0f));
    }
    const bool bCinemaDuckAllowed = (SubsystemTimeSec <= CinemaDuckHoldUntilSec) || (SubsystemTimeSec <= MajorStrikeDuckUntilSec);
    if (bCinemaDuckAllowed)
    {
        CombatDuckTarget = FMath::Clamp(CombatDuckTarget, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
        CombatDuckMult = FMath::Clamp(CombatDuckMult, WW3SoundtrackConst::CombatDuckFloor, 1.0f);
    }
    else
    {
        CombatDuckTarget = 1.0f;
        CombatDuckHoldRemaining = 0.f;
    }

    TickCombatAudio(SafeDt);

    if (CombatDuckMult < WW3SoundtrackConst::CombatDuckFloor)
    {
        CombatDuckMult = WW3SoundtrackConst::CombatDuckFloor;
        ApplyMixVolumes();
    }

    UpdateAmbience(SafeDt, bInMainMenu, bIsRaining);
}

void UWW3AudioSubsystem::ReportCombatEvent(float Intensity)
{
    if (Intensity <= 0.f) return;
    const float MaxFrameGain = WW3SoundtrackConst::MaxIntensityGainPerSec * FMath::Clamp(LastTickDeltaSec, 0.005f, 0.10f);
    const float RemainingBudget = FMath::Max(0.f, MaxFrameGain - CombatIntensityGainThisFrame);
    const float Applied = FMath::Min(Intensity, RemainingBudget);
    if (Applied > 0.f)
    {
        CombatIntensity = FMath::Clamp(CombatIntensity + Applied, 0.f, 1.f);
        CombatIntensityGainThisFrame += Applied;
    }
}

void UWW3AudioSubsystem::StartSlicedVO(const FString& SoundAssetPath, float StartSec, float DurationSec, float Volume)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;
    USoundBase* Cue = LoadSoundCached(SoundAssetPath);
    if (!Cue) return;

    if (ActiveVOComponent)
    {
        ActiveVOComponent->Stop();
        if (ActiveVOComponent->IsRegistered())
        {
            ActiveVOComponent->UnregisterComponent();
        }
        ActiveVOComponent->DestroyComponent();
        ActiveVOComponent = nullptr;
    }
    const float FinalVol = FMath::Clamp(Volume * MasterVolume * VOVolume, 0.f, 1.5f);
    if (FinalVol <= 0.005f) return;

    ActiveVOComponent = UGameplayStatics::SpawnSound2D(W, Cue, FinalVol, 1.f, StartSec, nullptr, false, false);
    if (ActiveVOComponent)
    {
        ActiveVORemaining = FMath::Clamp(DurationSec, 0.3f, 6.5f);
        // Voice ducking: smoothly duck music to 0.84x while unit/commander speaks (1:1 ytDuck)
        TriggerVoiceDuck(ActiveVORemaining + 0.35f);
    }
}

void UWW3AudioSubsystem::PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume)
{
    if (bBattlePaused || bLastInMainMenu || Phase == EWW3SoundtrackPhase::Menu) return;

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
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    // Route through the CoH/MW3 layered combat audio engine when /Game/Audio/Combat assets are present.
    const EWW3WeaponAudioClass AudioClass = MapWeaponNameToAudioClass(WeaponType, ActiveFaction);
    const FString BodyBankKey = (AudioClass == EWW3WeaponAudioClass::SuppressedRifle)
        ? TEXT("Realism/GunSuppressed")
        : (WeaponClassToFolder(AudioClass) + TEXT("/Body"));
    if (HasAnyCombatVariation(BodyBankKey))
    {
        PlayWeaponShot(AudioClass, WorldLoc, nullptr, Volume);
        return;
    }

    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (Gain <= 0.005f) return;

    FString Prefix = TEXT("sfx_rifle_");
    int32 MaxVar = 6;
    bool bIsHeavy = false;

    if (WeaponType == TEXT("shell") || WeaponType == TEXT("cannon") || WeaponType == TEXT("tank")
        || WeaponType == TEXT("ap") || WeaponType == TEXT("apfsds") || WeaponType == TEXT("120mm") || WeaponType == TEXT("125mm"))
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
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, FMath::FRandRange(0.96f, 1.04f), 0.f, CombatAttenuation.Get(), CombatConcurrency.Get());
    }
}

void UWW3AudioSubsystem::PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy, float Volume)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const EWW3ExplosionSize Size = bHeavy ? EWW3ExplosionSize::Large : EWW3ExplosionSize::Small;
    const FString NearBankKey = ExplosionSizeToFolder(Size) + TEXT("/Near");
    if (HasAnyCombatVariation(NearBankKey))
    {
        PlayExplosion(Size, WorldLoc, Volume);
        return;
    }

    if (BoomSFXCooldown > 0.f) return;
    const float Gain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (Gain <= 0.005f) return;

    const int32 VarIdx = FMath::RandRange(1, bHeavy ? 3 : 4);
    const FString Path = FString::Printf(TEXT("/Game/Audio/SFX/%s%d"), bHeavy ? TEXT("sfx_boomL_") : TEXT("sfx_boomS_"), VarIdx);
    if (USoundBase* Cue = LoadSoundCached(Path))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, FMath::FRandRange(0.96f, 1.04f), 0.f, CombatAttenuation.Get(), CombatConcurrency.Get());
        BoomSFXCooldown = bHeavy ? 0.14f : 0.08f;
    }
}

void UWW3AudioSubsystem::PlayUISFX(FName CueName, float Volume)
{
    if (!CanPlayCombatAudio(true)) return;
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
    if (!CanPlayCombatAudio(false) || EngineCooldown > 0.f) return;
    UWorld* W = GetWorld();
    if (!W) return;
    const float BaseGain = FMath::Clamp(Volume * MasterVolume * SFXVolume, 0.f, 0.6f);
    if (BaseGain <= 0.005f) return;

    const FString KindLower = VehicleKind.ToString().ToLower();

    if (KindLower == TEXT("drone") || KindLower == TEXT("shahed") || KindLower == TEXT("fpv") || KindLower == TEXT("uav") || KindLower == TEXT("quadrotor"))
    {
        // Drones use dedicated SpawnDroneBuzzLoop / PlayDroneDiveSound — never overwrite with pitched-down jet audio.
        return;
    }

    // Route through new combat engine loops (short one-shot pulse fallback when caller hasn't switched to AttachEngineLoop yet).
    EWW3EngineAudioType EngType = EWW3EngineAudioType::Heavy;
    bool bSupportsNewEngine = true;
    if (KindLower == TEXT("heli") || KindLower == TEXT("helicopter") || KindLower == TEXT("chopper") || KindLower == TEXT("gunship"))
    {
        EngType = EWW3EngineAudioType::Heli;
    }
    else if (KindLower == TEXT("truck") || KindLower == TEXT("harv") || KindLower == TEXT("dozer") || KindLower == TEXT("apc") || KindLower == TEXT("ifv"))
    {
        EngType = EWW3EngineAudioType::Light;
    }
    else if (KindLower == TEXT("jet") || KindLower == TEXT("aircraft") || KindLower == TEXT("fighter") || KindLower == TEXT("bomber") || KindLower == TEXT("air"))
    {
        bSupportsNewEngine = false;
    }
    if (bSupportsNewEngine)
    {
        const FString EngBank = EngineTypeToFolder(EngType) + TEXT("/Loop");
        int32 PickedIdx = INDEX_NONE;
        if (USoundBase* NewEng = PickNoRepeatSound(EngBank, PickedIdx))
        {
            const float DistM = static_cast<float>(FVector::Distance(WorldLoc, GetListenerLocation())) * 0.01f;
            USoundConcurrency* EngConc = (EngType == EWW3EngineAudioType::Heli)
                ? AircraftEngineConcurrency.Get()
                : VehicleEngineConcurrency.Get();
            SpawnCombatSoundAtLocation(NewEng, WorldLoc, BaseGain * SampleRandomVolumeDb(1.5f), SampleRandomPitch(0.04f),
                ComputeDistancePriority(38.f, DistM), EngineAttenuation.Get(), EngConc, nullptr);
            EngineCooldown = 2.4f;
            return;
        }
    }

    FString Key = TEXT("tank");
    float Gain = BaseGain;
    float Pitch = FMath::FRandRange(0.94f, 1.06f);

    if (KindLower == TEXT("jet") || KindLower == TEXT("aircraft") || KindLower == TEXT("fighter") || KindLower == TEXT("bomber") || KindLower == TEXT("air"))
    {
        Key = TEXT("jet");
        // Lower pitch & moderated gain tuned for RTS camera altitude so jet turbines sound crisp, never shrill
        Gain = BaseGain * 0.72f;
        Pitch = FMath::FRandRange(0.78f, 0.88f);
    }
    else if (KindLower == TEXT("heli") || KindLower == TEXT("helicopter") || KindLower == TEXT("chopper") || KindLower == TEXT("gunship"))
    {
        Key = TEXT("heli");
        // Lower pitch & moderated gain for realistic rotor thump from RTS altitude
        Gain = BaseGain * 0.78f;
        Pitch = FMath::FRandRange(0.84f, 0.94f);
    }
    else if (KindLower == TEXT("truck") || KindLower == TEXT("harv") || KindLower == TEXT("dozer") || KindLower == TEXT("apc") || KindLower == TEXT("ifv"))
    {
        Key = TEXT("truck");
    }

    if (USoundBase* Cue = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/Music/%s"), *Key)))
    {
        UGameplayStatics::PlaySoundAtLocation(W, Cue, WorldLoc, Gain, Pitch, 0.f, CombatAttenuation.Get(), CombatConcurrency.Get());
        EngineCooldown = 2.8f;
    }
}

FString UWW3AudioSubsystem::GetDiagnosticSummary() const
{
    const bool bBuiltinPlaying = (BuiltinDecks.IsValidIndex(ActiveBuiltinDeck) && IsValid(BuiltinDecks[ActiveBuiltinDeck].Comp.Get()) && BuiltinDecks[ActiveBuiltinDeck].Comp->IsPlaying());
    return FString::Printf(
        TEXT("Phase=%d Mood=%s Mode=%s Fac=%s YTOn=%d YTPlay=%d YTStandby=%d BuiltinPlay=%d CatalogFac=%d CatalogTrk=%d Heat=%.2f ScrHeat=%.2f Energy=%.2f Duck=%.2f CombatDuck=%.2f Swell=%.2f Cached=%d Missing=%d Loops=%d Delayed=%d"),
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
        CombatDuckMult,
        SwellMult,
        SoundCache.Num(),
        MissingPaths.Num(),
        AttachedEngineLoops.Num(),
        PendingDelayedSounds.Num());
}
