#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CombatAudioTypes.h"
#include "WW3AudioSubsystem.generated.h"

class USoundBase;
class USoundAttenuation;
class USoundConcurrency;
class USoundSubmix;
class USubmixEffectDynamicsProcessorPreset;
class UAudioComponent;
class USceneComponent;
class UWW3SoundtrackJSBridge;
class FWW3YouTubeHost;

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

/** High-level soundtrack phase matching ww3rts.pages.dev YT_MUS.phase. */
UENUM(BlueprintType)
enum class EWW3SoundtrackPhase : uint8
{
    Menu,
    Calm,
    Combat,
    Losing,
    Victory,
    Defeat
};

/** 8-mood live screen-aware battlefield mood matching ww3rts.pages.dev YT_MUS.mood. */
UENUM(BlueprintType)
enum class EWW3SoundtrackMood : uint8
{
    Menu,
    Calm,
    Tension,
    Skirmish,
    Battle,
    Push,
    Climax,
    Siege,
    Losing,
    Victory,
    Defeat
};

/** 3-way faction soundtrack style toggle matching ww3rts.pages.dev YT_MODES (mix / orch / cult). */
UENUM(BlueprintType)
enum class EWW3SoundtrackMode : uint8
{
    Mix,
    Orchestral,
    Cultural
};

/** Battlefield impulse events mirroring ww3rts.pages.dev ytOnLogHeat. */
UENUM(BlueprintType)
enum class EWW3SoundtrackEvent : uint8
{
    BaseUnderAttack,
    TroopsUnderFire,
    UnitLost,
    EnemyDestroyed,
    MajorStrike,
    MajorVictoryMoment
};

/** Screen-projected battlefield telemetry fed every 0.5s from AWW3GameMode (1:1 ww3rts.pages.dev ytAnalyzeScreen + ytFactionLosing). */
struct WW3RTSAUDIO_API FWW3BattleSceneSnapshot
{
    float ScrFire = 0.f;       // weighted firing units on screen (1.8x heavy/air/defenses, 1.0x light)
    int32 ScrHit = 0;          // units taking damage on screen
    int32 ScrMyUnits = 0;      // friendly combat units visible on screen
    int32 ScrFoeUnits = 0;     // enemy combat units visible on screen
    int32 ScrHeavy = 0;        // heavy armor/arty/super/AA firing or hit on screen
    int32 ScrAir = 0;          // aircraft firing or hit on screen
    int32 ScrMyBldHit = 0;     // friendly non-civilian buildings hit on screen
    int32 ScrFoeBldHit = 0;    // enemy non-civilian buildings hit on screen
    int32 ScrProj = 0;         // heavy shells/rockets/missiles/bombs flying on screen
    int32 ScrStrike = 0;       // active off-map/superweapon/artillery strikes on screen
    int32 OffMyHit = 0;        // off-screen friendly units hit
    int32 OffMyBldHit = 0;     // off-screen friendly buildings hit

    // Force-balance snapshot for Last Stand (ytFactionLosing)
    float MyTotalHP = 0.f;
    float FoeTotalHP = 0.f;
    int32 MyBuildings = 0;
    int32 MyHQCount = 0;
    bool bHQLow = false;
    float MatchTime = 0.f;
    bool bIsSandbox = false;
};

/** Live soundtrack state snapshot exposed to AWW3HUD and UWW3CommonMenuWidget. */
struct WW3RTSAUDIO_API FWW3SoundtrackUIState
{
    EWW3SoundtrackPhase Phase = EWW3SoundtrackPhase::Menu;
    EWW3SoundtrackMood Mood = EWW3SoundtrackMood::Menu;
    EWW3SoundtrackMode Mode = EWW3SoundtrackMode::Mix;
    FName FactionKey = TEXT("IR");
    FString CultName = TEXT("Cultural");
    FString PlaylistLabel = TEXT("Main soundtrack");
    FString TrackTitle;
    FString TrackAuthor;
    FString MoodTag = TEXT("Menu");
    FString StatusText;
    bool bYouTubeEnabled = true;
    bool bActionMatching = true;
    bool bYouTubePlaying = false;
    bool bYouTubeStandby = false;
    bool bUserPaused = false;
    bool bVideoExpanded = false;
    bool bUsingFallback = false;
    bool bInMainMenu = true;
    float Heat = 0.f;
    float ScreenHeat = 0.f;
    float Energy = 1.f;
};

/** GC-rooted built-in orchestral soundtrack deck (eliminates untracked UAudioComponent GC crash hazard). */
USTRUCT()
struct WW3RTSAUDIO_API FBuiltinDeck
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UAudioComponent> Comp = nullptr;

    FString TrackId;
    FString Pool;
    float ElapsedSec = 0.f;
    float DurationSec = 0.f;
    float Gain = 0.f;
    float TargetGain = 0.f;
    float FadeRate = 1.f;
    float TrackGainMult = 1.0f;
    bool bActive = false;
};

/** ww3rts.pages.dev Intelligent Soundtrack & Military Audio Subsystem:
 *  - Full 22-faction curated YouTube soundtrack catalog (309 tracks + Main Menu Mix RDGUDgc5_MJj0)
 *    with Mix / Orchestral / Cultural 3-way toggle, Last Stand pool, smart mood-aware opener selection,
 *    and 8-track anti-repeat history
 *  - Screen-aware 8-mood battlefield analyzer (Menu/Calm/Tension/Skirmish/Battle/Push/Climax/Siege/Losing),
 *    impulse accumulators, 5-condition Last Stand detector, hysteresis + dwell timers, dynamic energy volume
 *    riding, scene swells, and VO ducking
 *  - Seamless 2.2s/3.0s dual-deck crossfading between the built-in 14-track orchestral score (/Game/Audio/Music/*)
 *    and the embedded YouTube IFrame Player (with instant automatic offline fallback)
 *  - Layered battlefield ambience, 23 real combat SFX, and time-sliced 23-nation VO/radio callouts. */
UCLASS()
class WW3RTSAUDIO_API UWW3AudioSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void TickAudio(float DeltaSeconds, bool bInMainMenu = false, int32 MatchOutcome = 0, bool bIsRaining = false);
    void ReportCombatEvent(float Intensity = 0.25f);

    // ---- Intelligent Soundtrack Telemetry & Lifecycle API (ww3rts.pages.dev 1:1) ----
    void SetActiveFaction(FName InFactionKey);
    void NotifyMatchStarted(FName PlayerFactionKey, bool bIsSandbox = false);
    void NotifyBattlePaused(bool bPaused);
    void UpdateBattleScene(const FWW3BattleSceneSnapshot& Snapshot);
    void NotifySoundtrackEvent(EWW3SoundtrackEvent EventKind);

    // ---- Player Soundtrack Controls (HUD bar + Settings menu) ----
    void SoundtrackNextTrack();
    void SoundtrackPrevTrack();
    void SoundtrackTogglePlayPause();
    void CycleSoundtrackMode();
    void SetSoundtrackMode(EWW3SoundtrackMode NewMode);
    void SetYouTubeSoundtrackEnabled(bool bEnabled);
    void SetActionMatchingEnabled(bool bEnabled);
    void ToggleYouTubeVideoOverlay();
    void SetYouTubeVideoOverlayVisible(bool bVisible);

    // ---- Per-slot Custom YouTube URL overrides (09e-shia-yt.js ytParseUrl parity) ----
    bool SetCustomYouTubeUrl(const FString& SlotKey, const FString& RawUrlOrId);
    FString GetCustomYouTubeUrl(const FString& SlotKey) const;
    void ClearCustomYouTubeUrl(const FString& SlotKey);
    static bool ParseYouTubeUrl(const FString& RawUrlOrId, FString& OutVideoId, FString& OutPlaylistId);

    FWW3SoundtrackUIState GetSoundtrackUIState() const;
    FString GetModeDisplayLabel() const;
    FString GetCurrentFactionCultName() const;
    int32 GetLoadedFactionCatalogCount() const { return FactionCatalog.Num(); }
    int32 GetTotalCatalogTrackCount() const { return TotalCuratedTrackCount; }

    void LoadSoundtrackPreferences();
    void SaveSoundtrackPreferences() const;

    // ---- Callbacks invoked from UWW3SoundtrackJSBridge (GameThread) ----
    void HandleYouTubeApiReady();
    void HandleYouTubePlayerReady();
    void HandleYouTubeStateChange(int32 State, const FString& VideoId, const FString& Title);
    void HandleYouTubeError(int32 ErrorCode, const FString& VideoId);
    void HandleYouTubeApiError(const FString& Reason);
    void MarkYouTubeVideoBad(const FString& VideoId);

    /** VoiceKind: "select", "move", "attack", "ready", "base_attack", "underfire", "lost", "build_ready",
     *  "hero", "hsel", "hmove", "hatk", "hab", "town_taken", "town_lost", "msl", "contact", "tank", "manDown". */
    void PreloadFactionVoiceSheets(FName FactionKey);
    void PlayFactionVO(FName FactionKey, FName VoiceKind, float Volume = 0.85f);
    void PlayWeaponSFX(FName WeaponType, const FVector& WorldLoc, float Volume = 0.65f);
    void PlayExplosionSFX(const FVector& WorldLoc, bool bHeavy = false, float Volume = 0.85f);
    void PlayUISFX(FName CueName, float Volume = 0.70f);
    void PlayEnginePulse(FName VehicleKind, const FVector& WorldLoc, float Volume = 0.32f);
    void PlayVehicleEngineLoop(FName VehicleKind, const FVector& WorldLoc, float Volume = 0.32f) { PlayEnginePulse(VehicleKind, WorldLoc, Volume); }

    // ---- CoH / MW3 Layered Combat Audio API (/Game/Audio/Combat/*, graceful silence if missing) ----
    /** Play layered weapon shot (mech + crack < 35 m, body always, distant desert slapback tail > 60 m crossfaded). */
    UFUNCTION(BlueprintCallable, Category = "WW3|Audio|Combat")
    void PlayWeaponShot(EWW3WeaponAudioClass WeaponClass, const FVector& WorldLoc, AActor* OptionalActor = nullptr, float VolumeScale = 1.0f);

    /** Play bullet / projectile impact sound by surface (Dirt, Metal, Concrete). */
    UFUNCTION(BlueprintCallable, Category = "WW3|Audio|Combat")
    void PlayImpact(EWW3WeaponAudioClass WeaponClass, EWW3ImpactSurface Surface, const FVector& WorldLoc, float VolumeScale = 1.0f);

    /** Play tiered explosion (Near/Far crossfade + continuous speed-of-sound delay beyond 35 m). */
    UFUNCTION(BlueprintCallable, Category = "WW3|Audio|Combat")
    void PlayExplosion(EWW3ExplosionSize Size, const FVector& WorldLoc, float VolumeScale = 1.0f);

    /** Attach a looping engine (+ optional armored track clank) sound component to an entity. */
    void AttachEngineLoop(int32 EntityId, USceneComponent* AttachComponent, EWW3EngineAudioType EngineType, float NormalizedSpeed = 0.0f, bool bWithTracks = false);

    /** Update position/speed/visibility of an attached engine loop (spawns loop lazily if needed and AttachComponent is null). */
    void UpdateEngineLoop(int32 EntityId, const FVector& WorldLoc, float NormalizedSpeed, bool bVisible = true);

    /** Stop and release a single entity's engine/track loop. */
    void DetachEngineLoop(int32 EntityId);

    /** Stop and release all attached engine/track loops. */
    void DetachAllEngineLoops();

    /** Play faction voice bark with per-unit and global cooldowns (silent until TTS WAVs are imported). */
    UFUNCTION(BlueprintCallable, Category = "WW3|Audio|Voice")
    void PlayBark(EWW3BarkFaction Faction, EWW3BarkCategory Category, const FVector& WorldLoc, int32 UnitId = -1, float VolumeScale = 1.0f);

    /** Convenience wrapper mapping string FName faction/category to PlayBark (falls back to PlayFactionVO when bark WAVs absent). */
    void PlayBarkByName(FName FactionKey, FName CategoryKey, const FVector& WorldLoc, int32 UnitId = -1, float VolumeScale = 1.0f);

    static EWW3WeaponAudioClass MapWeaponNameToAudioClass(FName WeaponType, FName FactionKey = NAME_None);
    static EWW3BarkFaction MapFactionKeyToBarkFaction(FName FactionKey);
    static bool MapBarkNameToCategory(FName CategoryKey, EWW3BarkCategory& OutCategory);

    // ---- Wave 3 Combat Audio Realism (Missiles, Shells, Superweapons & Drones) ----
    UAudioComponent* SpawnMissileFlightLoop(USceneComponent* AttachTo, bool bHeavyMissile = false);
    void PlayIncomingWhistle(const FVector& WorldLoc, float PitchScale = 1.0f);
    void PlayMissileVLSLaunch(const FVector& WorldLoc, bool bIsHeavy = false);
    void PlayMassiveExplosionSound(const FVector& WorldLoc);
    UAudioComponent* SpawnDroneBuzzLoop(USceneComponent* AttachTo, bool bIsFPV = false);
    void PlayDroneDiveSound(const FVector& WorldLoc, bool bIsFPV = false);

    // ---- Wave 5 Hyper-Realistic Combat Audio & Mass Battle Integration ----
    void PlaySuperweaponLaunchKlaxon(const FVector& SiloLoc, bool bIsPlayer = true);
    void PlaySiloIgnitionRoar(const FVector& SiloLoc);
    UAudioComponent* SpawnJetEngineLoop(USceneComponent* AttachTo);
    void PlayJetFlybySonic(const FVector& WorldLoc);
    UAudioComponent* SpawnTurretTraverseLoop(USceneComponent* AttachTo);
    void PlayInfantryFootstep(const FVector& WorldLoc, float VolumeScale = 0.45f);
    void PlayInfantryReload(const FVector& WorldLoc);
    void IngestMassCombatEvent(const FVector& WorldLoc, const FVector& ListenerLoc, bool bIsExplosion, uint8 WeaponClass);

    float GetCombatIntensity() const { return CombatIntensity; }
    FString GetDiagnosticSummary() const;

    // Live audio mixer (exposed to CoH3 Settings menu)
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float MasterVolume = 0.88f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Audio") float MusicVolume = 0.55f;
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

    struct FBuiltinTrackInfo
    {
        FString Id;
        FString Pool;
        FString AssetPath;
        FString Title;
        FString Author;
        float DurationSec = 140.f;
        float GainDb = 0.f;
        float LoudnessLufs = -18.f;
        bool bHasExplicitGainDb = false;
        bool bHasLoudnessLufs = false;
    };

    struct FFactionSoundtrackConfig
    {
        FName Code;
        FString CultName;
        FString OrchLabel;
        FString CultLabel;
        FString Label;
        FString StandLabel;
        TArray<FString> Orch;
        TArray<FString> Cult;
        TArray<FString> StandOrch;
        TArray<FString> StandCult;
        TArray<FString> Epic;
        TArray<FString> Stand;
        TArray<FString> Openers;
        TArray<FString> StandOpeners;
        TSet<FString> OrchSet;
    };

    struct FLosingTracker
    {
        float PeakTotalHP = 0.f;
        bool bHadHQ = false;
        float LastSampleTime = 0.f;
        float PrevSampleHP = 0.f;
        float DropFlashRemaining = 0.f;
        float EvalAccum = 0.f;
        bool bLastResult = false;
        void Reset()
        {
            PeakTotalHP = 0.f;
            bHadHQ = false;
            LastSampleTime = 0.f;
            PrevSampleHP = 0.f;
            DropFlashRemaining = 0.f;
            EvalAccum = 0.f;
            bLastResult = false;
        }
    };

    // Catalog & Sound loading
    void LoadSoundtrackCatalog();
    void PreloadCoreAudioAssets();
    USoundBase* LoadSoundCached(const FString& AssetPath);
    const FVoiceSheetData* GetOrLoadVoiceSheet(const FString& SheetKey);
    void StartSlicedVO(const FString& SoundAssetPath, float StartSec, float DurationSec, float Volume);

    // Built-in dual-deck orchestral soundtrack (ST parity)
    void PlayBuiltinPool(const FString& PoolName, float FadeSec = 3.0f);
    void PlayBuiltinPoolStep(const FString& PoolName, int32 StepDelta, float FadeSec = 0.9f);
    void StartBuiltinTrack(const FBuiltinTrackInfo& TrackInfo, const FString& PoolName, float FadeSec);
    void FadeOutBuiltinAll(float FadeSec = 2.2f);
    void TickBuiltinDecks(float DeltaSeconds);
    const FBuiltinTrackInfo* PickBuiltinTrack(const FString& PoolName);
    const FBuiltinTrackInfo* PickBuiltinTrackForMood(const FString& PoolName, EWW3SoundtrackMood ForMood);
    float ComputeDesiredBuiltinPitch() const;
    static FString FormatBuiltinTrackTitle(const FString& TrackId, const FBuiltinTrackInfo* Info);
    FString GetBuiltinPoolForCurrentPhase() const;

    // Intelligent YouTube + Action-Matching state machine (YT_MUS parity)
    void TickIntelligentSoundtrack(float DeltaSeconds, bool bInMainMenu, int32 MatchOutcome);
    bool EnsureYouTubeHost();
    bool CanUseYouTube(const FString& SlotKey) const;
    void StartYouTubeSlot(const FString& SlotKey, bool bForMenu, bool bWithCrossfade, bool bForceNewTrack = false);
    void BeginYouTubeFadeOutToPause(float FadeSec, bool bToStandby, bool bShutdownAfter = false);
    void EnterPhaseMenu(bool bForceReload = false);
    void EnterPhaseCalm(bool bFromCombatCrossfade);
    void EnterPhaseCombat(bool bManual);
    void EnterPhaseLosing();
    void EnterPhaseEnd(bool bVictory);
    TArray<FString> BuildOrderedPlaylist(const TArray<FString>& BaseVids, EWW3SoundtrackMood ForMood, const FFactionSoundtrackConfig* FacCfg) const;
    bool EvaluateFactionLosing(float DeltaSeconds);
    void RecomputeMoodFromScene();
    uint8 ComputeDesiredIntensityTier() const;
    void EvaluateIntensityTierTransitions();
    float ComputeDesiredEnergy() const;
    float ComputeCurrentYouTubeGainMultiplier() const;
    static float DbToLinearGain(float GainDb);
    int32 ComputeYouTubeTargetVolume() const;
    float ComputeBuiltinMusicGain() const;
    bool IsYouTubeInTrackTransitionGrace() const;
    bool IsYouTubeAudibleOrTransitioning() const;
    bool HasTrueEmergencyOverride() const;
    void FilterOutBadVideos(TArray<FString>& InOutVids) const;
    void TriggerVoiceDuck(float HoldSec);
    void TriggerSceneSwell(float Mult, float DurationSec);
    void TriggerMajorSwell(float Mult, float DurationSec);
    void SyncYouTubePlaybackAndVolume(bool bForceVolume = false);
    void FallbackToBuiltin(const FString& Reason);
    void UpdateAmbience(float DeltaSeconds, bool bInMainMenu, bool bIsRaining);
    void ApplyAmbienceVolumes(bool bInMainMenu);
    const FFactionSoundtrackConfig* GetFactionConfig(FName FacKey) const;
    static FString MoodToDisplayTag(EWW3SoundtrackMood M);
    static FString NormalizeCustomSlotKey(const FString& SlotKey);
    bool TryResolveCustomYouTubeSlot(const FString& SlotKey, FString& OutVideoId, FString& OutPlaylistId) const;
    void ReloadActiveSlotIfMatching(const FString& NormalizedSlotKey);

    // ---- Layered Combat Audio internals (WW3CombatAudio.cpp) ----
    bool CanPlayCombatAudio(bool bAllowWhilePaused = false) const;
    void RegisterManagedLoop(UAudioComponent* Comp);
    void SetAllCombatLoopsPaused(bool bPaused);
    void InitCombatAudioPipeline();
    void ShutdownCombatAudioPipeline();
    void TickCombatAudio(float DeltaSeconds);
    void InitCombatAttenuationAndConcurrency();
    void InitCombatSubmixChain();
    void InitCombatSoundBanks();
    void PreloadRealismAudioAssets();
    void RegisterCombatLayer(const FString& ClassName, const FString& LayerName, int32 MaxVariations);
    void RegisterBarkBanksFromJson();
    bool HasAnyCombatVariation(const FString& BankKey);
    USoundBase* LoadSoftSoundSafe(const TSoftObjectPtr<USoundBase>& SoftPtr, bool bRouteToCombatSubmix);
    USoundBase* PickNoRepeatSound(const FString& BankKey, int32& OutPickedIdx);
    FVector GetListenerLocation() const;
    void SpawnCombatSoundAtLocation(USoundBase* Sound, const FVector& WorldLoc, float Volume, float Pitch, float Priority, USoundAttenuation* Atten, USoundConcurrency* Conc, AActor* OptionalActor = nullptr);
    void TriggerCombatMusicDuck(float TargetMult, float HoldSec);
    float GetCombatDuckGain() const { return CombatDuckMult; }
    static float ComputeDistancePriority(float BasePriority, float DistM);
    static float SampleRandomVolumeDb(float HalfRangeDb = 2.0f);
    static float SampleRandomPitch(float HalfRangeFrac = 0.04f);
    static FString WeaponClassToFolder(EWW3WeaponAudioClass WeaponClass);
    static FString ExplosionSizeToFolder(EWW3ExplosionSize Size);
    static FString ImpactSurfaceToFolder(EWW3ImpactSurface Surface);
    static FString EngineTypeToFolder(EWW3EngineAudioType EngineType);
    static FString BarkFactionToFolder(EWW3BarkFaction Faction);
    static FString BarkCategoryToFolder(EWW3BarkCategory Category);

    // Asset caches
    UPROPERTY() TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    UPROPERTY() TObjectPtr<USoundAttenuation> CombatAttenuation;
    UPROPERTY() TObjectPtr<USoundConcurrency> CombatConcurrency;
    TSet<FString> MissingPaths;
    TMap<FString, FVoiceSheetData> VoiceSheets;

    // Soundtrack Catalog (loaded from Content/Data/ww3_soundtrack_catalog.json)
    FString MainMenuPlaylistId;
    FString MainMenuSeedVid = TEXT("FXLY_5xaYFo");
    FString MainMenuPlaylistLabel = TEXT("Strategic Command Orchestral");
    TArray<FString> MainMenuPlaylistVids;
    float CatalogTargetLufs = -16.0f;
    float CatalogOrchGainDb = 1.5f;
    float CatalogCultGainDb = -3.5f;
    TMap<FName, float> FactionCultGainDb;
    TMap<FString, float> TrackGainDbOverrides;
    TMap<FString, float> TrackLoudnessLufsOverrides;
    TMap<FName, FFactionSoundtrackConfig> FactionCatalog;
    TMap<FString, TArray<FBuiltinTrackInfo>> BuiltinPools;
    TMap<FString, FBuiltinTrackInfo> BuiltinTrackById;
    int32 TotalCuratedTrackCount = 0;

    // Dual-deck built-in orchestral soundtrack + ambience + VO components
    UPROPERTY() TArray<FBuiltinDeck> BuiltinDecks;
    int32 ActiveBuiltinDeck = -1;
    FString CurrentBuiltinPool;
    FString CurrentBuiltinTrackId;
    TMap<FString, FString> LastTrackByPool;
    float BuiltinPoolSinceSec = 0.f;

    UPROPERTY() TObjectPtr<UAudioComponent> WindComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> RumbleComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> RainComponent;
    UPROPERTY() TObjectPtr<UAudioComponent> WarzoneBedComp;
    UPROPERTY() TObjectPtr<UAudioComponent> ActiveVOComponent;

    // Embedded YouTube bridge
    UPROPERTY() TObjectPtr<UWW3SoundtrackJSBridge> JSBridge;
    TUniquePtr<FWW3YouTubeHost> YouTubeHost;

    // Intelligent Soundtrack State (YT_MUS + ST)
    EWW3MusicMood CurrentMood = EWW3MusicMood::None;
    EWW3SoundtrackPhase Phase = EWW3SoundtrackPhase::Menu;
    EWW3SoundtrackMood LiveMood = EWW3SoundtrackMood::Menu;
    EWW3SoundtrackMode SoundtrackMode = EWW3SoundtrackMode::Mix;
    FName ActiveFaction = TEXT("IR");

    bool bYouTubeEnabled = true;
    bool bActionMatching = true;
    bool bYouTubeApiReady = false;
    bool bYouTubePlayerReady = false;
    bool bYouTubePlaying = false;
    bool bYouTubeStandby = false;
    bool bYouTubeWant = false;
    bool bYouTubeUserPaused = false;
    bool bYouTubeApiFailed = false;
    bool bBattlePaused = false;
    bool bManualCombatLock = false;
    bool bLastInMainMenu = false;
    bool bHasInitializedMusic = false;
    int32 LastMatchOutcome = 0;

    FString LoadedYouTubeSlotKey;
    FString LoadedYouTubeSig;
    FString ActivePlaylistLabel = TEXT("Main soundtrack");
    FString CurrentYouTubeVid;
    FString CurrentYouTubeTitle;
    FString YouTubeStatusStr = TEXT("idle");
    TArray<FString> RecentVideoIds;
    TSet<FString> SessionBadVideoIds;
    TMap<FString, double> FailedSlotAtSec;
    TMap<FString, FString> CustomYouTubeUrls;
    double YouTubeApiFailedAtSec = 0.0;
    double YouTubeLoadStartedAtSec = 0.0;
    double YouTubeTrackTransitionGraceUntil = 0.0;
    int32 ConsecutiveYouTubeFailures = 0;

    // Timing, fade, energy, ducking & swells
    float SubsystemTimeSec = 0.f;
    float PhaseEnteredAtSec = 0.f;
    float TrackStartedAtSec = 0.f;
    float LastEmergencyOverrideAtSec = -99.f;
    bool bPendingSuperweaponOverride = false;
    float MajorStrikeDuckUntilSec = -99.f;
    float CinemaDuckHoldUntilSec = -99.f;
    bool bQueuedMoodUpdateAtTrackEnd = false;
    FString QueuedTrackBoundarySlotKey;
    float SmoothedYouTubeLinearVol = -1.f;
    float LastTickDeltaSec = 0.033f;
    float CombatIntensityGainThisFrame = 0.f;
    float YouTubeFade = 0.05f;
    float YouTubeFadeTarget = 0.05f;
    float YouTubeFadeRate = 0.5f;
    bool bYouTubeFadingToStandby = false;
    bool bYouTubeFadingOutToPause = false;
    bool bPendingYouTubeShutdownAfterFade = false;
    bool bYouTubeCrossfadeInPending = false;
    bool bYouTubeDualDeckCrossfadePending = false;
    bool bPendingReloadAfterFadeOut = false;
    FString PendingSlotAfterFadeOut;
    bool bPendingSlotForMenu = false;

    uint8 ActiveIntensityTier = 0;
    float IntensityTierEnteredAtSec = 0.f;
    float LastYouTubeIntensitySwapAtSec = -99.f;
    float BuiltinPitchCurrent = 1.0f;

    float CombatIntensity = 0.f;      // AU.heat (0..1)
    float ScreenHeat = 0.f;           // YT_MUS.scrHeat (0..1)
    float EnergyMult = 1.f;           // YT_MUS.energy (0.74..1.0)
    float VoiceDuckMult = 1.f;        // YT_MUS.duck (0.84..1.0)
    float VoiceDuckTarget = 1.f;
    float VoiceDuckRemaining = 0.f;
    float SwellMult = 1.f;            // YT_MUS.swell (1.0..1.25)
    float SwellRemaining = 0.f;
    float LastSceneSwellAtSec = -99.f;

    // Impulses (decay *= 0.88 per 0.5s)
    float ImpStrike = 0.f;
    float ImpSiege = 0.f;
    float ImpPush = 0.f;
    float ImpLoss = 0.f;
    float ImpulseDecayAccum = 0.f;

    FWW3BattleSceneSnapshot LastScene;
    bool bHasSceneSnapshot = false;
    FLosingTracker LosingTracker;

    // VO & SFX cooldowns
    float VOCooldown = 0.f;
    float ActiveVORemaining = 0.f;
    float RifleSFXCooldown = 0.f;
    float HeavySFXCooldown = 0.f;
    float BoomSFXCooldown = 0.f;
    float EngineCooldown = 0.f;
    float LastYouTubeSyncAccum = 0.f;
    float YouTubeWatchdogAccum = 0.f;
    float AmbiencePauseFade = 1.f;
    float SmoothedWarzoneBedGain = 0.f;
    bool bLastAmbInMainMenu = true;

    // ---- Layered Combat Audio State (WW3CombatAudio.cpp) ----
    UPROPERTY() TObjectPtr<USoundSubmix> CombatSFXSubmix;
    UPROPERTY() TObjectPtr<USubmixEffectDynamicsProcessorPreset> SFXCompressorPreset;
    UPROPERTY() TObjectPtr<USubmixEffectDynamicsProcessorPreset> SFXLimiterPreset;

    UPROPERTY() TObjectPtr<USoundAttenuation> SmallArmsAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> HeavyCannonAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> ExplosionAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> ImpactAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> EngineAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> BarkAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> MissileFlightAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> MassiveExplosionAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> DroneBuzzAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> JetEngineAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> TurretTraverseAttenuation;
    UPROPERTY() TObjectPtr<USoundAttenuation> FoleyAttenuation;

    UPROPERTY() TObjectPtr<USoundConcurrency> SmallArmsConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> ExplosionConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> CannonConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> ImpactConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> VehicleEngineConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> AircraftEngineConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> MissileAudioConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> BarkConcurrency;
    UPROPERTY() TObjectPtr<USoundConcurrency> FoleyConcurrency;

    UPROPERTY() TMap<FString, FWW3CombatLayerBank> CombatLayerBanks;
    UPROPERTY() TMap<int32, FWW3AttachedEngineLoop> AttachedEngineLoops;
    UPROPERTY() TArray<FWW3DelayedAudioEvent> PendingDelayedSounds;

    TArray<TWeakObjectPtr<UAudioComponent>> ManagedLoopComponents;
    TMap<FString, int32> LastVariationByBank;
    TMap<FString, bool> ExistingBankCache;
    TMap<int32, float> LastBarkTimeByUnit;
    TMap<FString, float> LastBarkTimeByKey;

    float LastJetFlybySec = -10.f;
    float LastReloadSoundSec = -10.f;
    uint64 FootstepBudgetFrame = 0;
    int32 FootstepsThisFrame = 0;
    TMap<FIntPoint, float> LastFootstepByArea;
    uint64 MassAudioBudgetFrame = 0;
    int32 MassWeaponShotsThisFrame = 0;
    int32 MassExplosionsThisFrame = 0;

    float CombatDuckMult = 1.f;
    float CombatDuckTarget = 1.f;
    float CombatDuckHoldRemaining = 0.f;
    float BarkPruneAccum = 0.f;
    float EnginePruneAccum = 0.f;
};
