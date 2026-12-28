#include "WW3AudioSubsystem.h"
#include "WW3RTSAudioModule.h"
#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundSubmix.h"
#include "SubmixEffects/AudioMixerSubmixEffectDynamicsProcessor.h"
#include "UObject/StrongObjectPtr.h"

namespace WW3CombatAudioConst
{
    static constexpr float UUPerMeter          = 100.0f;
    static constexpr float CloseMechMaxM       = 35.0f;   // mech + crack audible below 35 m
    static constexpr float CloseMechFullM      = 12.0f;
    static constexpr float ShellCasingMaxDistM = 28.0f;   // subtle brass shell casing clink near camera
    static constexpr float TailCrossfadeStartM = 60.0f;   // distant desert slapback tail enters above 60 m
    static constexpr float TailCrossfadeFullM  = 115.0f;
    static constexpr float ExplosionFarStartM  = 55.0f;
    static constexpr float ExplosionFarFullM   = 150.0f;
    static constexpr float SpeedOfSoundDelayM  = 35.0f;   // continuous speed-of-sound delay beyond 35 m
    static constexpr float SpeedOfSoundMps     = 343.0f;
    static constexpr float MaxDelaySec         = 1.8f;
    static constexpr int32 MaxDelayedSounds    = 96;

    // Wave 5/7 Hyper-Realistic Combat Audio limits & budgets
    static constexpr float SiloSubBassMaxUU          = 8500.0f;
    static constexpr float JetFlybyCooldownSec       = 1.2f;
    static constexpr float FootstepMaxDistUU         = 2400.0f;
    static constexpr float FootstepAreaCellUU        = 400.0f;
    static constexpr float FootstepAreaCooldownSec   = 0.08f;
    static constexpr int32 FootstepMaxPerFrame       = 4;
    static constexpr float ReloadMaxDistUU           = 2800.0f;
    static constexpr float ReloadGlobalCooldownSec   = 0.12f;
    static constexpr float MassMaxDistUU             = 11500.0f;
    static constexpr int32 MassMaxWeaponPerFrame     = 10;
    static constexpr int32 MassMaxExplosionsPerFrame = 6;

    struct FWW3Wave7AudioObjects
    {
        TStrongObjectPtr<USoundAttenuation> IncomingWhistleAttenuation;
        TStrongObjectPtr<USoundConcurrency> IncomingWhistleConcurrency;
    };
    static TMap<const UWW3AudioSubsystem*, FWW3Wave7AudioObjects> GWave7AudioObjs;

    static constexpr float PerUnitBarkCdSec    = 6.0f;
    static constexpr float PerUnitUrgentCdSec  = 3.0f;
    static constexpr float GlobalBarkCdSec     = 1.4f;
    static constexpr float GlobalUrgentCdSec   = 0.75f;

    static constexpr float CombatDuckAttackPerSec  = 5.5f;
    static constexpr float CombatDuckReleasePerSec = 0.55f;

    // RTS listener distance projection: screen-centre ground focus + weighted camera height
    static constexpr float ListenerHeightWeight    = 0.35f;
    static constexpr float MaxFocusRayDistUU       = 40000.0f;

    static float ComputeListenerDistanceM(const UWorld* World, const FVector& WorldLoc, const FVector& FallbackCamLoc)
    {
        FVector FocusLoc = FallbackCamLoc;
        float CamHeightUU = FMath::Max(0.0f, static_cast<float>(FMath::Abs(FallbackCamLoc.Z - WorldLoc.Z)));

        if (World)
        {
            if (const APlayerController* PC = World->GetFirstPlayerController())
            {
                FVector ViewLoc = FallbackCamLoc;
                FRotator ViewRot = FRotator::ZeroRotator;
                if (PC->PlayerCameraManager)
                {
                    ViewLoc = PC->PlayerCameraManager->GetCameraLocation();
                    ViewRot = PC->PlayerCameraManager->GetCameraRotation();
                }
                else
                {
                    PC->GetPlayerViewPoint(ViewLoc, ViewRot);
                }

                CamHeightUU = FMath::Max(0.0f, static_cast<float>(FMath::Abs(ViewLoc.Z - WorldLoc.Z)));
                const FVector Fwd = ViewRot.Vector();
                if (Fwd.Z < -0.05 && ViewLoc.Z > WorldLoc.Z)
                {
                    const float RayT = FMath::Clamp(static_cast<float>((WorldLoc.Z - ViewLoc.Z) / Fwd.Z), 0.0f, MaxFocusRayDistUU);
                    FocusLoc = ViewLoc + Fwd * RayT;
                }
                else
                {
                    FocusLoc = FVector(ViewLoc.X, ViewLoc.Y, WorldLoc.Z);
                }
            }
        }

        const float HorizDistUU = static_cast<float>(FVector::Dist2D(WorldLoc, FocusLoc));
        const float HeightTermUU = ListenerHeightWeight * CamHeightUU;
        return FMath::Sqrt(HorizDistUU * HorizDistUU + HeightTermUU * HeightTermUU) * 0.01f;
    }
}

// ============================================================================
// Enum <-> Folder Mapping
// ============================================================================

FString UWW3AudioSubsystem::WeaponClassToFolder(EWW3WeaponAudioClass WeaponClass)
{
    switch (WeaponClass)
    {
        case EWW3WeaponAudioClass::Rifle_US:         return TEXT("Rifle_US");
        case EWW3WeaponAudioClass::Rifle_OPFOR:      return TEXT("Rifle_OPFOR");
        case EWW3WeaponAudioClass::MG:               return TEXT("MG");
        case EWW3WeaponAudioClass::Sniper:           return TEXT("Sniper");
        case EWW3WeaponAudioClass::RPG_ATGM_Launch:  return TEXT("RPG_ATGM_Launch");
        case EWW3WeaponAudioClass::ATGM_Flight:      return TEXT("ATGM_Flight");
        case EWW3WeaponAudioClass::TankCannon:       return TEXT("TankCannon");
        case EWW3WeaponAudioClass::Autocannon:       return TEXT("Autocannon");
        case EWW3WeaponAudioClass::Mortar_Launch:    return TEXT("Mortar_Launch");
        case EWW3WeaponAudioClass::Artillery_Launch: return TEXT("Artillery_Launch");
        case EWW3WeaponAudioClass::SuppressedRifle:  return TEXT("SuppressedRifle");
        case EWW3WeaponAudioClass::HMG:              return TEXT("MG"); // Routes through MG/Body check; Wave7/HMG_* preferred in PlayWeaponShot
        case EWW3WeaponAudioClass::MLRS_Launch:      return TEXT("RPG_ATGM_Launch");
        case EWW3WeaponAudioClass::SAM_Launch:       return TEXT("RPG_ATGM_Launch");
        case EWW3WeaponAudioClass::Torpedo_Launch:   return TEXT("RPG_ATGM_Launch");
        case EWW3WeaponAudioClass::Sonar_Ping:       return TEXT("Wave7/SonarPing");
        default:                                     return TEXT("Rifle_US");
    }
}

FString UWW3AudioSubsystem::ExplosionSizeToFolder(EWW3ExplosionSize Size)
{
    switch (Size)
    {
        case EWW3ExplosionSize::Small:   return TEXT("Explosion_Small");
        case EWW3ExplosionSize::Medium:  return TEXT("Explosion_Medium");
        case EWW3ExplosionSize::Large:   return TEXT("Explosion_Large");
        case EWW3ExplosionSize::Massive: return TEXT("Explosion_Large");
        default:                         return TEXT("Explosion_Medium");
    }
}

FString UWW3AudioSubsystem::ImpactSurfaceToFolder(EWW3ImpactSurface Surface)
{
    switch (Surface)
    {
        case EWW3ImpactSurface::Dirt:     return TEXT("BulletImpact_Dirt");
        case EWW3ImpactSurface::Metal:    return TEXT("BulletImpact_Metal");
        case EWW3ImpactSurface::Concrete: return TEXT("BulletImpact_Concrete");
        default:                          return TEXT("BulletImpact_Dirt");
    }
}

FString UWW3AudioSubsystem::EngineTypeToFolder(EWW3EngineAudioType EngineType)
{
    switch (EngineType)
    {
        case EWW3EngineAudioType::Light: return TEXT("Engine_Light");
        case EWW3EngineAudioType::Heavy: return TEXT("Engine_Heavy");
        case EWW3EngineAudioType::Heli:  return TEXT("Heli_Rotor");
        case EWW3EngineAudioType::ATGM:  return TEXT("ATGM_Flight");
        default:                         return TEXT("Engine_Light");
    }
}

FString UWW3AudioSubsystem::BarkFactionToFolder(EWW3BarkFaction Faction)
{
    return (Faction == EWW3BarkFaction::OPFOR) ? TEXT("OPFOR") : TEXT("US");
}

FString UWW3AudioSubsystem::BarkCategoryToFolder(EWW3BarkCategory Category)
{
    switch (Category)
    {
        case EWW3BarkCategory::Select:          return TEXT("Select");
        case EWW3BarkCategory::Move:            return TEXT("Move");
        case EWW3BarkCategory::Attack:          return TEXT("Attack");
        case EWW3BarkCategory::Ready:           return TEXT("Ready");
        case EWW3BarkCategory::Contact:         return TEXT("Contact");
        case EWW3BarkCategory::Pinned:          return TEXT("Pinned");
        case EWW3BarkCategory::TankSpotted:     return TEXT("TankSpotted");
        case EWW3BarkCategory::ManDown:         return TEXT("ManDown");
        case EWW3BarkCategory::Reload:          return TEXT("Reload");
        case EWW3BarkCategory::Grenade:         return TEXT("Grenade");
        case EWW3BarkCategory::RPG:             return TEXT("RPG");
        case EWW3BarkCategory::BuildingReady:   return TEXT("BuildingReady");
        case EWW3BarkCategory::BaseUnderAttack: return TEXT("BaseUnderAttack");
        case EWW3BarkCategory::UnderFire:       return TEXT("UnderFire");
        case EWW3BarkCategory::Ability:         return TEXT("Ability");
        default:                                return TEXT("Select");
    }
}

EWW3BarkFaction UWW3AudioSubsystem::MapFactionKeyToBarkFaction(FName FactionKey)
{
    const FString FK = FactionKey.ToString().ToUpper();
    if (FK == TEXT("US") || FK == TEXT("GB") || FK == TEXT("FR") || FK == TEXT("DE") || FK == TEXT("IL")
        || FK == TEXT("UA") || FK == TEXT("JP") || FK == TEXT("KR") || FK == TEXT("CA") || FK == TEXT("AU")
        || FK == TEXT("EU") || FK == TEXT("NATO") || FK == TEXT("COALITION"))
    {
        return EWW3BarkFaction::US;
    }
    return EWW3BarkFaction::OPFOR;
}

bool UWW3AudioSubsystem::MapBarkNameToCategory(FName CategoryKey, EWW3BarkCategory& OutCategory)
{
    const FString K = CategoryKey.ToString().ToLower();
    if (K == TEXT("select") || K == TEXT("hsel"))            { OutCategory = EWW3BarkCategory::Select; return true; }
    if (K == TEXT("move") || K == TEXT("reply") || K == TEXT("hmove")) { OutCategory = EWW3BarkCategory::Move; return true; }
    if (K == TEXT("attack") || K == TEXT("hatk"))            { OutCategory = EWW3BarkCategory::Attack; return true; }
    if (K == TEXT("ready"))                                  { OutCategory = EWW3BarkCategory::Ready; return true; }
    if (K == TEXT("contact"))                                { OutCategory = EWW3BarkCategory::Contact; return true; }
    if (K == TEXT("pinned") || K == TEXT("suppressed"))      { OutCategory = EWW3BarkCategory::Pinned; return true; }
    if (K == TEXT("tank") || K == TEXT("tankspotted"))       { OutCategory = EWW3BarkCategory::TankSpotted; return true; }
    if (K == TEXT("mandown") || K == TEXT("lost"))           { OutCategory = EWW3BarkCategory::ManDown; return true; }
    if (K == TEXT("reload"))                                 { OutCategory = EWW3BarkCategory::Reload; return true; }
    if (K == TEXT("grenade"))                                { OutCategory = EWW3BarkCategory::Grenade; return true; }
    if (K == TEXT("rpg") || K == TEXT("at"))                 { OutCategory = EWW3BarkCategory::RPG; return true; }
    if (K == TEXT("build_ready") || K == TEXT("buildingready")) { OutCategory = EWW3BarkCategory::BuildingReady; return true; }
    if (K == TEXT("base_attack") || K == TEXT("baseunderattack")) { OutCategory = EWW3BarkCategory::BaseUnderAttack; return true; }
    if (K == TEXT("underfire") || K == TEXT("under_fire"))   { OutCategory = EWW3BarkCategory::UnderFire; return true; }
    if (K == TEXT("hab") || K == TEXT("ability") || K == TEXT("msl")) { OutCategory = EWW3BarkCategory::Ability; return true; }
    return false;
}

EWW3WeaponAudioClass UWW3AudioSubsystem::MapWeaponNameToAudioClass(FName WeaponType, FName FactionKey)
{
    const FString W = WeaponType.ToString().ToLower();
    if (W.Contains(TEXT("suppress")) || W.Contains(TEXT("silenc")) || W == TEXT("specops") || W == TEXT("spy") || W == TEXT("vss") || W == TEXT("mp5sd"))
    {
        return EWW3WeaponAudioClass::SuppressedRifle;
    }
    if (W == TEXT("arty") || W == TEXT("howitzer") || W == TEXT("artillery") || W == TEXT("spg") || W == TEXT("bomb") || W == TEXT("bb") || W == TEXT("shell") || W == TEXT("super") || W == TEXT("ballistic") || W == TEXT("icbm") || W == TEXT("shahab"))
    {
        return EWW3WeaponAudioClass::Artillery_Launch;
    }
    if (W == TEXT("mortar"))
    {
        return EWW3WeaponAudioClass::Mortar_Launch;
    }
    if (W == TEXT("torp") || W == TEXT("torpedo"))
    {
        return EWW3WeaponAudioClass::Torpedo_Launch;
    }
    if (W == TEXT("sonar"))
    {
        return EWW3WeaponAudioClass::Sonar_Ping;
    }
    if (W == TEXT("mlrs") || W == TEXT("grad") || W == TEXT("himars"))
    {
        return EWW3WeaponAudioClass::MLRS_Launch;
    }
    if (W == TEXT("sam") || W == TEXT("patriot") || W == TEXT("s400") || W == TEXT("tor"))
    {
        return EWW3WeaponAudioClass::SAM_Launch;
    }
    if (W == TEXT("cannon") || W == TEXT("tank") || W == TEXT("ap") || W == TEXT("apfsds") || W == TEXT("120mm") || W == TEXT("125mm"))
    {
        return EWW3WeaponAudioClass::TankCannon;
    }
    if (W == TEXT("rocket") || W == TEXT("rpg") || W == TEXT("atgm") || W == TEXT("at") || W == TEXT("missile") || W == TEXT("javelin") || W == TEXT("tow") || W == TEXT("kornet"))
    {
        return EWW3WeaponAudioClass::RPG_ATGM_Launch;
    }
    if (W == TEXT("auto") || W == TEXT("autocannon") || W == TEXT("aa") || W == TEXT("ifv") || W == TEXT("flak"))
    {
        return EWW3WeaponAudioClass::Autocannon;
    }
    if (W == TEXT("sniper") || W == TEXT("dmr") || W == TEXT("bolt"))
    {
        return EWW3WeaponAudioClass::Sniper;
    }
    if (W == TEXT("hmg") || W == TEXT("50cal") || W == TEXT("dshk") || W == TEXT("m2") || W == TEXT("technical"))
    {
        return EWW3WeaponAudioClass::HMG;
    }
    if (W == TEXT("mg") || W == TEXT("lmg") || W == TEXT("saw") || W == TEXT("gpmg"))
    {
        return EWW3WeaponAudioClass::MG;
    }
    return (MapFactionKeyToBarkFaction(FactionKey) == EWW3BarkFaction::OPFOR)
        ? EWW3WeaponAudioClass::Rifle_OPFOR
        : EWW3WeaponAudioClass::Rifle_US;
}

// ============================================================================
// Audio Safety Guard & Managed Loop Pause Control
// ============================================================================

bool UWW3AudioSubsystem::CanPlayCombatAudio(bool bAllowWhilePaused) const
{
    if (!bAllowWhilePaused && bBattlePaused) return false;
    if (IsRunningCommandlet() || !FApp::CanEverRender() || !GEngine || !GEngine->UseSound()) return false;
    UWorld* W = GetWorld();
    if (!W || !W->bAllowAudioPlayback || W->IsNetMode(NM_DedicatedServer)) return false;
    return true;
}

void UWW3AudioSubsystem::RegisterManagedLoop(UAudioComponent* Comp)
{
    if (!IsValid(Comp)) return;
    if (bBattlePaused)
    {
        Comp->SetPaused(true);
    }
    ManagedLoopComponents.Add(Comp);
}

void UWW3AudioSubsystem::SetAllCombatLoopsPaused(bool bPaused)
{
    for (auto& Pair : AttachedEngineLoops)
    {
        FWW3AttachedEngineLoop& Loop = Pair.Value;
        const bool bShouldPause = bPaused || !Loop.bVisible;
        if (IsValid(Loop.EngineComp.Get()) && Loop.EngineComp->bIsPaused != bShouldPause)
        {
            Loop.EngineComp->SetPaused(bShouldPause);
        }
        if (IsValid(Loop.TrackComp.Get()) && Loop.TrackComp->bIsPaused != bShouldPause)
        {
            Loop.TrackComp->SetPaused(bShouldPause);
        }
    }

    for (int32 i = ManagedLoopComponents.Num() - 1; i >= 0; --i)
    {
        UAudioComponent* Comp = ManagedLoopComponents[i].Get();
        if (!IsValid(Comp))
        {
            ManagedLoopComponents.RemoveAtSwap(i);
            continue;
        }
        if (Comp->bIsPaused != bPaused)
        {
            Comp->SetPaused(bPaused);
        }
    }
}

// ============================================================================
// Initialization, Submix Chain, Attenuation & Concurrency (Created in Code)
// ============================================================================

void UWW3AudioSubsystem::InitCombatAudioPipeline()
{
    CombatDuckMult = 1.f;
    CombatDuckTarget = 1.f;
    CombatDuckHoldRemaining = 0.f;
    BarkPruneAccum = 0.f;
    EnginePruneAccum = 0.f;
    LastJetFlybySec = -10.f;
    LastReloadSoundSec = -10.f;
    FootstepBudgetFrame = 0;
    FootstepsThisFrame = 0;
    LastFootstepByArea.Empty();
    MassAudioBudgetFrame = 0;
    MassWeaponShotsThisFrame = 0;
    MassExplosionsThisFrame = 0;
    ManagedLoopComponents.Empty();
    LastVariationByBank.Empty();
    ExistingBankCache.Empty();
    LastBarkTimeByUnit.Empty();
    LastBarkTimeByKey.Empty();
    PendingDelayedSounds.Empty();
    AttachedEngineLoops.Empty();

    InitCombatAttenuationAndConcurrency();
    InitCombatSubmixChain();
    InitCombatSoundBanks();
}

void UWW3AudioSubsystem::ShutdownCombatAudioPipeline()
{
    DetachAllEngineLoops();
    for (const TWeakObjectPtr<UAudioComponent>& WeakComp : ManagedLoopComponents)
    {
        if (UAudioComponent* Comp = WeakComp.Get())
        {
            Comp->SetPaused(false);
            Comp->Stop();
        }
    }
    ManagedLoopComponents.Empty();
    PendingDelayedSounds.Empty();
    LastFootstepByArea.Empty();

    // Clear transient submix references from cached SoundWaves so assets never dangle across PIE sessions
    if (CombatSFXSubmix)
    {
        for (auto& Pair : SoundCache)
        {
            if (USoundBase* S = Pair.Value.Get())
            {
                if (S->SoundSubmixObject == CombatSFXSubmix)
                {
                    S->SoundSubmixObject = nullptr;
                    S->bEnableBaseSubmix = false;
                }
            }
        }
    }

    CombatLayerBanks.Empty();
    LastVariationByBank.Empty();
    ExistingBankCache.Empty();
    LastBarkTimeByUnit.Empty();
    LastBarkTimeByKey.Empty();

    SmallArmsAttenuation = nullptr;
    HeavyCannonAttenuation = nullptr;
    ExplosionAttenuation = nullptr;
    ImpactAttenuation = nullptr;
    EngineAttenuation = nullptr;
    BarkAttenuation = nullptr;
    MissileFlightAttenuation = nullptr;
    MassiveExplosionAttenuation = nullptr;
    DroneBuzzAttenuation = nullptr;
    JetEngineAttenuation = nullptr;
    TurretTraverseAttenuation = nullptr;
    FoleyAttenuation = nullptr;

    SmallArmsConcurrency = nullptr;
    ExplosionConcurrency = nullptr;
    CannonConcurrency = nullptr;
    ImpactConcurrency = nullptr;
    VehicleEngineConcurrency = nullptr;
    AircraftEngineConcurrency = nullptr;
    MissileAudioConcurrency = nullptr;
    BarkConcurrency = nullptr;
    FoleyConcurrency = nullptr;
    WW3CombatAudioConst::GWave7AudioObjs.Remove(this);

    if (CombatSFXSubmix)
    {
        CombatSFXSubmix->SubmixEffectChain.Reset();
    }
    CombatSFXSubmix = nullptr;
    SFXCompressorPreset = nullptr;
    SFXLimiterPreset = nullptr;
}

void UWW3AudioSubsystem::InitCombatAttenuationAndConcurrency()
{
    auto MakeAtten = [this](float InnerM, float FalloffM, float MaxAttenDb, float LpfMinM, float LpfMaxM, float LpfMaxHz) -> USoundAttenuation*
    {
        USoundAttenuation* A = NewObject<USoundAttenuation>(this);
        if (!A) return nullptr;
        FSoundAttenuationSettings& S = A->Attenuation;
        S.bAttenuate = true;
        S.bSpatialize = true;
        S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
        S.AttenuationShape = EAttenuationShape::Sphere;
        S.AttenuationShapeExtents = FVector(InnerM * WW3CombatAudioConst::UUPerMeter, 0.f, 0.f);
        S.FalloffDistance = FalloffM * WW3CombatAudioConst::UUPerMeter;
        S.FalloffMode = ENaturalSoundFalloffMode::Silent;
        S.dBAttenuationAtMax = MaxAttenDb;

        // Air absorption low-pass filter with distance
        S.bAttenuateWithLPF = true;
        S.AbsorptionMethod = EAirAbsorptionMethod::Linear;
        S.bEnableLogFrequencyScaling = true;
        S.LPFRadiusMin = LpfMinM * WW3CombatAudioConst::UUPerMeter;
        S.LPFRadiusMax = LpfMaxM * WW3CombatAudioConst::UUPerMeter;
        S.LPFFrequencyAtMin = 20000.f;
        S.LPFFrequencyAtMax = LpfMaxHz;

        // Priority attenuation by distance so close events always win voice steals
        S.bEnablePriorityAttenuation = true;
        S.PriorityAttenuationMethod = EPriorityAttenuationMethod::Linear;
        S.PriorityAttenuationMin = 1.0f;
        S.PriorityAttenuationMax = 0.15f;
        S.PriorityAttenuationDistanceMin = InnerM * WW3CombatAudioConst::UUPerMeter;
        S.PriorityAttenuationDistanceMax = FalloffM * WW3CombatAudioConst::UUPerMeter;
        return A;
    };

    SmallArmsAttenuation   = MakeAtten(8.f,  160.f, -48.f, 18.f, 140.f, 1600.f);
    HeavyCannonAttenuation = MakeAtten(22.f, 420.f, -40.f, 35.f, 370.f, 1100.f);
    ExplosionAttenuation   = MakeAtten(30.f, 550.f, -38.f, 45.f, 490.f, 820.f);
    ImpactAttenuation      = MakeAtten(5.f,  90.f,  -48.f, 12.f, 80.f,  2200.f);
    EngineAttenuation           = MakeAtten(10.f, 140.f, -46.f, 15.f, 120.f, 1800.f);
    BarkAttenuation             = MakeAtten(12.f, 160.f, -42.f, 30.f, 140.f, 2400.f);
    MissileFlightAttenuation    = MakeAtten(8.f,  140.f, -40.f, 18.f, 125.f, 1450.f);
    MassiveExplosionAttenuation = MakeAtten(45.f, 950.f, -30.f, 75.f, 880.f, 620.f);
    DroneBuzzAttenuation        = MakeAtten(4.f,  55.f,  -44.f, 10.f, 50.f,  1800.f);
    JetEngineAttenuation        = MakeAtten(12.f, 180.f, -36.f, 30.f, 160.f, 1300.f);
    TurretTraverseAttenuation   = MakeAtten(6.f,  65.f,  -46.f, 14.f, 58.f,  2200.f);
    FoleyAttenuation            = MakeAtten(4.f,  32.f,  -48.f, 10.f, 28.f,  2600.f);

    auto MakeConc = [this](int32 MaxVoices, EMaxConcurrentResolutionRule::Type Rule, EConcurrencyVolumeScaleMode ScaleMode, float StealReleaseSec) -> USoundConcurrency*
    {
        USoundConcurrency* C = NewObject<USoundConcurrency>(this);
        if (!C) return nullptr;
        FSoundConcurrencySettings& S = C->Concurrency;
        S.MaxCount = MaxVoices;
        S.bLimitToOwner = false;
        S.ResolutionRule = Rule;
        S.VolumeScaleMode = ScaleMode;
        S.VoiceStealReleaseTime = StealReleaseSec;
        return C;
    };

    // Split voice budgets so large artillery/MLRS/armor battles never starve whistles, explosions, or small arms
    SmallArmsConcurrency      = MakeConc(36, EMaxConcurrentResolutionRule::StopLowestPriority,     EConcurrencyVolumeScaleMode::Distance, 0.04f);
    ExplosionConcurrency      = MakeConc(18, EMaxConcurrentResolutionRule::StopLowestPriority,     EConcurrencyVolumeScaleMode::Priority, 0.08f);
    CannonConcurrency         = MakeConc(14, EMaxConcurrentResolutionRule::StopLowestPriority,     EConcurrencyVolumeScaleMode::Priority, 0.06f);
    ImpactConcurrency         = MakeConc(14, EMaxConcurrentResolutionRule::StopQuietest,           EConcurrencyVolumeScaleMode::Distance, 0.03f);
    VehicleEngineConcurrency  = MakeConc(16, EMaxConcurrentResolutionRule::StopFarthestThenOldest, EConcurrencyVolumeScaleMode::Distance, 0.15f);
    AircraftEngineConcurrency = MakeConc(10, EMaxConcurrentResolutionRule::StopFarthestThenOldest, EConcurrencyVolumeScaleMode::Distance, 0.15f);
    MissileAudioConcurrency   = MakeConc(16, EMaxConcurrentResolutionRule::StopFarthestThenOldest, EConcurrencyVolumeScaleMode::Distance, 0.10f);
    BarkConcurrency           = MakeConc(3,  EMaxConcurrentResolutionRule::StopLowestPriority,     EConcurrencyVolumeScaleMode::Priority, 0.05f);
    FoleyConcurrency          = MakeConc(10, EMaxConcurrentResolutionRule::StopFarthestThenOldest, EConcurrencyVolumeScaleMode::Distance, 0.05f);

    // Separate incoming whistle attenuation (380m) & concurrency (Max=12) so whistles are never starved by missile loops!
    WW3CombatAudioConst::FWW3Wave7AudioObjects& W7 = WW3CombatAudioConst::GWave7AudioObjs.FindOrAdd(this);
    W7.IncomingWhistleAttenuation.Reset(MakeAtten(20.f, 380.f, -38.f, 35.f, 340.f, 1600.f));
    W7.IncomingWhistleConcurrency.Reset(MakeConc(12, EMaxConcurrentResolutionRule::StopLowestPriority, EConcurrencyVolumeScaleMode::Priority, 0.05f));
}

void UWW3AudioSubsystem::InitCombatSubmixChain()
{
    UObject* SubmixOuter = GetTransientPackage();
    SFXCompressorPreset = NewObject<USubmixEffectDynamicsProcessorPreset>(SubmixOuter);
    if (SFXCompressorPreset)
    {
        FSubmixEffectDynamicsProcessorSettings Comp;
        Comp.DynamicsProcessorType = ESubmixEffectDynamicsProcessorType::Compressor;
        Comp.PeakMode = ESubmixEffectDynamicsPeakMode::RootMeanSquared;
        Comp.LinkMode = ESubmixEffectDynamicsChannelLinkMode::Average;
        Comp.InputGainDb = 0.f;
        Comp.ThresholdDb = -12.f;
        Comp.Ratio = 4.0f;
        Comp.KneeBandwidthDb = 6.0f;
        Comp.LookAheadMsec = 3.0f;
        Comp.AttackTimeMsec = 8.0f;
        Comp.ReleaseTimeMsec = 140.0f;
        Comp.bAnalogMode = true;
        Comp.bBypass = false;
        Comp.OutputGainDb = 1.5f;
        SFXCompressorPreset->Settings = Comp;
    }

    SFXLimiterPreset = NewObject<USubmixEffectDynamicsProcessorPreset>(SubmixOuter);
    if (SFXLimiterPreset)
    {
        FSubmixEffectDynamicsProcessorSettings Lim;
        Lim.DynamicsProcessorType = ESubmixEffectDynamicsProcessorType::Limiter;
        Lim.PeakMode = ESubmixEffectDynamicsPeakMode::Peak;
        Lim.LinkMode = ESubmixEffectDynamicsChannelLinkMode::Peak;
        Lim.InputGainDb = 0.f;
        Lim.ThresholdDb = -1.5f;
        Lim.Ratio = 12.0f;
        Lim.KneeBandwidthDb = 0.5f;
        Lim.LookAheadMsec = 4.0f;
        Lim.AttackTimeMsec = 1.0f;
        Lim.ReleaseTimeMsec = 60.0f;
        Lim.bAnalogMode = false;
        Lim.bBypass = false;
        Lim.OutputGainDb = 0.f;
        SFXLimiterPreset->Settings = Lim;
    }

    CombatSFXSubmix = NewObject<USoundSubmix>(SubmixOuter);
    if (CombatSFXSubmix)
    {
        CombatSFXSubmix->bAutoDisable = true;
        CombatSFXSubmix->bMuteWhenBackgrounded = true;
        // ParentSubmix left null so UE routes automatically to the Main/Master submix.
        if (SFXCompressorPreset) CombatSFXSubmix->SubmixEffectChain.Add(SFXCompressorPreset);
        if (SFXLimiterPreset)    CombatSFXSubmix->SubmixEffectChain.Add(SFXLimiterPreset);
    }
}

void UWW3AudioSubsystem::RegisterCombatLayer(const FString& ClassName, const FString& LayerName, int32 MaxVariations)
{
    const FString BankKey = ClassName + TEXT("/") + LayerName;
    FWW3CombatLayerBank Bank;
    Bank.FolderKey = BankKey;
    for (int32 i = 1; i <= MaxVariations; ++i)
    {
        const FString ObjName = FString::Printf(TEXT("%s_%s_%02d"), *ClassName, *LayerName, i);
        const FString FullPath = FString::Printf(TEXT("/Game/Audio/Combat/%s/%s/%s.%s"), *ClassName, *LayerName, *ObjName, *ObjName);
        Bank.Variations.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FullPath)));
    }
    CombatLayerBanks.Add(BankKey, MoveTemp(Bank));
}

void UWW3AudioSubsystem::RegisterBarkBanksFromJson()
{
    // Prefer Content/Data/barks.json if staged there; otherwise fall back to Tools/coh_audio/barks.json in editor/dev builds.
    const FString Candidates[2] = {
        FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/barks.json")),
        FPaths::Combine(FPaths::ProjectDir(), TEXT("Tools/coh_audio/barks.json"))
    };
    FString JsonStr;
    for (const FString& P : Candidates)
    {
        if (FFileHelper::LoadFileToString(JsonStr, *P))
        {
            break;
        }
    }
    if (JsonStr.IsEmpty())
    {
        return;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return;
    }

    const TSharedPtr<FJsonObject>* FacsObj = nullptr;
    if (!Root->TryGetObjectField(TEXT("factions"), FacsObj) || !FacsObj || !FacsObj->IsValid())
    {
        return;
    }

    for (const auto& FacPair : (*FacsObj)->Values)
    {
        if (!FacPair.Value.IsValid() || FacPair.Value->Type != EJson::Object) continue;
        const TSharedPtr<FJsonObject> FObj = FacPair.Value->AsObject();
        const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
        if (!FObj.IsValid() || !FObj->TryGetArrayField(TEXT("lines"), Lines) || !Lines) continue;

        const FString FacName(*FacPair.Key);
        for (const TSharedPtr<FJsonValue>& LV : *Lines)
        {
            if (!LV.IsValid() || LV->Type != EJson::Object) continue;
            const TSharedPtr<FJsonObject> LObj = LV->AsObject();
            FString Id, Cat;
            if (!LObj->TryGetStringField(TEXT("id"), Id) || !LObj->TryGetStringField(TEXT("category"), Cat)) continue;

            const FString RadioKey = FString::Printf(TEXT("Voice/%s/%s_Radio"), *FacName, *Cat);
            const FString DryKey   = FString::Printf(TEXT("Voice/%s/%s_Dry"), *FacName, *Cat);

            const FString RadioPath = FString::Printf(TEXT("/Game/Audio/Combat/Voice/%s/%s/%s_radio.%s_radio"), *FacName, *Cat, *Id, *Id);
            const FString DryPath   = FString::Printf(TEXT("/Game/Audio/Combat/Voice/%s/%s/%s_dry.%s_dry"), *FacName, *Cat, *Id, *Id);

            FWW3CombatLayerBank& RB = CombatLayerBanks.FindOrAdd(RadioKey);
            RB.FolderKey = RadioKey;
            RB.Variations.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(RadioPath)));

            FWW3CombatLayerBank& DB = CombatLayerBanks.FindOrAdd(DryKey);
            DB.FolderKey = DryKey;
            DB.Variations.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(DryPath)));
        }
    }
}

void UWW3AudioSubsystem::InitCombatSoundBanks()
{
    CombatLayerBanks.Empty();

    // Ballistic weapon classes (up to 6 variations checked per layer)
    for (const TCHAR* Cls : { TEXT("Rifle_US"), TEXT("Rifle_OPFOR"), TEXT("MG"), TEXT("Sniper"), TEXT("Autocannon") })
    {
        RegisterCombatLayer(Cls, TEXT("Body"), 6);
        RegisterCombatLayer(Cls, TEXT("Tail"), 6);
        RegisterCombatLayer(Cls, TEXT("Mech"), 6);
        RegisterCombatLayer(Cls, TEXT("Crack"), 6);
    }

    // Heavy launchers & cannons
    for (const TCHAR* Cls : { TEXT("RPG_ATGM_Launch"), TEXT("TankCannon"), TEXT("Mortar_Launch"), TEXT("Artillery_Launch") })
    {
        RegisterCombatLayer(Cls, TEXT("Body"), 5);
        RegisterCombatLayer(Cls, TEXT("Tail"), 5);
        RegisterCombatLayer(Cls, TEXT("Mech"), 5);
    }

    // Explosions (Near + Far)
    for (const TCHAR* Cls : { TEXT("Explosion_Small"), TEXT("Explosion_Medium"), TEXT("Explosion_Large") })
    {
        RegisterCombatLayer(Cls, TEXT("Near"), 5);
        RegisterCombatLayer(Cls, TEXT("Far"), 5);
    }

    // Bullet impacts
    for (const TCHAR* Cls : { TEXT("BulletImpact_Dirt"), TEXT("BulletImpact_Metal"), TEXT("BulletImpact_Concrete") })
    {
        RegisterCombatLayer(Cls, TEXT("Impact"), 5);
    }

    // Looping beds
    for (const TCHAR* Cls : { TEXT("Engine_Light"), TEXT("Engine_Heavy"), TEXT("Track"), TEXT("Heli_Rotor"), TEXT("ATGM_Flight") })
    {
        RegisterCombatLayer(Cls, TEXT("Loop"), 4);
    }

    // Wave 3 Realism combat cues (/Game/Audio/Combat/Realism/*)
    auto RegisterRealismBank = [this](const FString& BankKey, const TArray<const TCHAR*>& AssetNames)
    {
        FWW3CombatLayerBank Bank;
        Bank.FolderKey = BankKey;
        for (const TCHAR* Name : AssetNames)
        {
            const FString FullPath = FString::Printf(TEXT("/Game/Audio/Combat/Realism/%s.%s"), Name, Name);
            Bank.Variations.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FullPath)));
        }
        CombatLayerBanks.Add(BankKey, MoveTemp(Bank));
    };

    RegisterRealismBank(TEXT("Realism/IncomingWhistle"),    { TEXT("SFX_Incoming_Whistle_01"), TEXT("SFX_Incoming_Whistle_02") });
    RegisterRealismBank(TEXT("Realism/MissileVLSLaunch"),   { TEXT("SFX_Missile_VLS_Launch_01"), TEXT("SFX_Missile_VLS_Launch_02") });
    RegisterRealismBank(TEXT("Realism/ExplosionMassive"),   { TEXT("SFX_Explosion_Massive_01"), TEXT("SFX_Explosion_Massive_02") });
    RegisterRealismBank(TEXT("Realism/ShahedBuzzLoop"),     { TEXT("SFX_Shahed_Buzz_Loop") });
    RegisterRealismBank(TEXT("Realism/ShahedDive"),         { TEXT("SFX_Shahed_Dive") });

    // Wave 5 Hyper-Realistic Combat Audio (/Game/Audio/Combat/Realism/* — 11 new assets)
    RegisterRealismBank(TEXT("Realism/SiloKlaxon"),         { TEXT("SFX_Silo_Klaxon_Warning") });
    RegisterRealismBank(TEXT("Realism/SiloIgnition"),       { TEXT("SFX_Silo_Ignition_Roar") });
    RegisterRealismBank(TEXT("Realism/JetAfterburnerLoop"), { TEXT("SFX_Jet_Afterburner_Loop") });
    RegisterRealismBank(TEXT("Realism/JetFlybySonic"),      { TEXT("SFX_Jet_Flyby_Sonic") });
    RegisterRealismBank(TEXT("Realism/TurretTraverseLoop"), { TEXT("SFX_Turret_Traverse_Loop") });
    RegisterRealismBank(TEXT("Realism/InfantryFootstep"),   { TEXT("SFX_Infantry_Footstep_01"), TEXT("SFX_Infantry_Footstep_02") });
    RegisterRealismBank(TEXT("Realism/InfantryReload"),     { TEXT("SFX_Infantry_Reload_01") });
    RegisterRealismBank(TEXT("Realism/GunSuppressed"),      { TEXT("SFX_Gun_Suppressed_01"), TEXT("SFX_Gun_Suppressed_02") });
    RegisterRealismBank(TEXT("Realism/WarzoneDistantBed"),  { TEXT("SFX_Warzone_Distant_Bed_Loop") });

    // Wave 7 Cinema-Grade Combat Audio (/Game/Audio/Combat/Wave7/* — graceful fallback when absent)
    auto RegisterWave7Bank = [this](const FString& BankKey, const TArray<const TCHAR*>& AssetNames)
    {
        FWW3CombatLayerBank Bank;
        Bank.FolderKey = BankKey;
        for (const TCHAR* Name : AssetNames)
        {
            const FString FullPath = FString::Printf(TEXT("/Game/Audio/Combat/Wave7/%s.%s"), Name, Name);
            Bank.Variations.Add(TSoftObjectPtr<USoundBase>(FSoftObjectPath(FullPath)));
        }
        CombatLayerBanks.Add(BankKey, MoveTemp(Bank));
    };

    RegisterWave7Bank(TEXT("Wave7/ExpMassiveNear"),           { TEXT("SFX_ExpMassive_Near_01"), TEXT("SFX_ExpMassive_Near_02"), TEXT("SFX_ExpMassive_Near_03"), TEXT("SFX_ExpMassive_Near_04"), TEXT("SFX_ExpMassive_Near_05"), TEXT("SFX_ExpMassive_Near_06") });
    RegisterWave7Bank(TEXT("Wave7/ExpMassiveFar"),            { TEXT("SFX_ExpMassive_Far_01"), TEXT("SFX_ExpMassive_Far_02"), TEXT("SFX_ExpMassive_Far_03"), TEXT("SFX_ExpMassive_Far_04"), TEXT("SFX_ExpMassive_Far_05"), TEXT("SFX_ExpMassive_Far_06") });
    RegisterWave7Bank(TEXT("Wave7/ExpMassiveSub"),            { TEXT("SFX_ExpMassive_Sub_01"), TEXT("SFX_ExpMassive_Sub_02"), TEXT("SFX_ExpMassive_Sub_03"), TEXT("SFX_ExpMassive_Sub_04"), TEXT("SFX_ExpMassive_Sub_05"), TEXT("SFX_ExpMassive_Sub_06") });
    RegisterWave7Bank(TEXT("Wave7/ExpDebrisRain"),            { TEXT("SFX_ExpDebris_Rain_01"), TEXT("SFX_ExpDebris_Rain_02"), TEXT("SFX_ExpDebris_Rain_03"), TEXT("SFX_ExpDebris_Rain_04"), TEXT("SFX_ExpDebris_Rain_05"), TEXT("SFX_ExpDebris_Rain_06") });
    RegisterWave7Bank(TEXT("Wave7/HMG_Body"),                 { TEXT("SFX_HMG_Body_01"), TEXT("SFX_HMG_Body_02"), TEXT("SFX_HMG_Body_03"), TEXT("SFX_HMG_Body_04"), TEXT("SFX_HMG_Body_05"), TEXT("SFX_HMG_Body_06") });
    RegisterWave7Bank(TEXT("Wave7/HMG_Crack"),                { TEXT("SFX_HMG_Crack_01"), TEXT("SFX_HMG_Crack_02"), TEXT("SFX_HMG_Crack_03"), TEXT("SFX_HMG_Crack_04"), TEXT("SFX_HMG_Crack_05"), TEXT("SFX_HMG_Crack_06") });
    RegisterWave7Bank(TEXT("Wave7/HMG_Tail"),                 { TEXT("SFX_HMG_Tail_01"), TEXT("SFX_HMG_Tail_02"), TEXT("SFX_HMG_Tail_03"), TEXT("SFX_HMG_Tail_04"), TEXT("SFX_HMG_Tail_05"), TEXT("SFX_HMG_Tail_06") });
    RegisterWave7Bank(TEXT("Wave7/MLRSSalvoLaunch"),          { TEXT("SFX_MLRS_Salvo_Launch_01"), TEXT("SFX_MLRS_Salvo_Launch_02"), TEXT("SFX_MLRS_Salvo_Launch_03"), TEXT("SFX_MLRS_Salvo_Launch_04"), TEXT("SFX_MLRS_Salvo_Launch_05"), TEXT("SFX_MLRS_Salvo_Launch_06") });
    RegisterWave7Bank(TEXT("Wave7/SAMInterceptorLaunch"),     { TEXT("SFX_SAM_Interceptor_Launch_01"), TEXT("SFX_SAM_Interceptor_Launch_02"), TEXT("SFX_SAM_Interceptor_Launch_03"), TEXT("SFX_SAM_Interceptor_Launch_04"), TEXT("SFX_SAM_Interceptor_Launch_05"), TEXT("SFX_SAM_Interceptor_Launch_06") });
    RegisterWave7Bank(TEXT("Wave7/CruiseTurbojetLoop"),       { TEXT("SFX_Cruise_Turbojet_Loop_01"), TEXT("SFX_Cruise_Turbojet_Loop_02") });
    RegisterWave7Bank(TEXT("Wave7/ArtilleryIncomingWhistle"), { TEXT("SFX_Artillery_Incoming_Whistle_01"), TEXT("SFX_Artillery_Incoming_Whistle_02"), TEXT("SFX_Artillery_Incoming_Whistle_03"), TEXT("SFX_Artillery_Incoming_Whistle_04"), TEXT("SFX_Artillery_Incoming_Whistle_05"), TEXT("SFX_Artillery_Incoming_Whistle_06") });
    RegisterWave7Bank(TEXT("Wave7/TorpedoLaunch"),            { TEXT("SFX_Torpedo_Launch_01"), TEXT("SFX_Torpedo_Launch_02"), TEXT("SFX_Torpedo_Launch_03"), TEXT("SFX_Torpedo_Launch_04") });
    RegisterWave7Bank(TEXT("Wave7/SonarPing"),                { TEXT("SFX_Sonar_Ping_01"), TEXT("SFX_Sonar_Ping_02") });
    RegisterWave7Bank(TEXT("Wave7/ShellCasingClink"),         { TEXT("SFX_Shell_Casing_Clink_01"), TEXT("SFX_Shell_Casing_Clink_02"), TEXT("SFX_Shell_Casing_Clink_03"), TEXT("SFX_Shell_Casing_Clink_04"), TEXT("SFX_Shell_Casing_Clink_05"), TEXT("SFX_Shell_Casing_Clink_06") });

    RegisterBarkBanksFromJson();
}

void UWW3AudioSubsystem::PreloadRealismAudioAssets()
{
    if (IsRunningCommandlet() || !FApp::CanEverRender() || !GEngine || !GEngine->UseSound()) return;

    static const TCHAR* RealismBanks[] = {
        TEXT("ATGM_Flight/Loop"),
        TEXT("Realism/IncomingWhistle"),
        TEXT("Realism/MissileVLSLaunch"),
        TEXT("Realism/ExplosionMassive"),
        TEXT("Realism/ShahedBuzzLoop"),
        TEXT("Realism/ShahedDive"),
        TEXT("Realism/SiloKlaxon"),
        TEXT("Realism/SiloIgnition"),
        TEXT("Realism/JetAfterburnerLoop"),
        TEXT("Realism/JetFlybySonic"),
        TEXT("Realism/TurretTraverseLoop"),
        TEXT("Realism/InfantryFootstep"),
        TEXT("Realism/InfantryReload"),
        TEXT("Realism/GunSuppressed"),
        TEXT("Realism/WarzoneDistantBed"),
        TEXT("Wave7/ExpMassiveSub"),
        TEXT("Wave7/ExpDebrisRain"),
        TEXT("Wave7/HMG_Body"),
        TEXT("Wave7/HMG_Crack"),
        TEXT("Wave7/HMG_Tail"),
        TEXT("Wave7/MLRSSalvoLaunch"),
        TEXT("Wave7/SAMInterceptorLaunch"),
        TEXT("Wave7/CruiseTurbojetLoop"),
        TEXT("Wave7/ArtilleryIncomingWhistle"),
        TEXT("Wave7/TorpedoLaunch"),
        TEXT("Wave7/SonarPing"),
        TEXT("Wave7/ShellCasingClink")
    };
    for (const TCHAR* BankKey : RealismBanks)
    {
        if (const FWW3CombatLayerBank* Bank = CombatLayerBanks.Find(BankKey))
        {
            const bool bRouteSubmix = (FCString::Strcmp(BankKey, TEXT("Realism/WarzoneDistantBed")) != 0);
            for (const TSoftObjectPtr<USoundBase>& Soft : Bank->Variations)
            {
                LoadSoftSoundSafe(Soft, bRouteSubmix);
            }
        }
    }
}

// ============================================================================
// Soft-Reference Safe Loading, Anti-Repeat & Randomization Helpers
// ============================================================================

USoundBase* UWW3AudioSubsystem::LoadSoftSoundSafe(const TSoftObjectPtr<USoundBase>& SoftPtr, bool bRouteToCombatSubmix)
{
    if (SoftPtr.IsNull()) return nullptr;
    const FString LongObjPath = SoftPtr.ToSoftObjectPath().ToString();
    if (MissingPaths.Contains(LongObjPath)) return nullptr;

    if (TObjectPtr<USoundBase>* Cached = SoundCache.Find(LongObjPath))
    {
        return Cached->Get();
    }

    const FString PkgName = SoftPtr.ToSoftObjectPath().GetLongPackageName();
    if (PkgName.IsEmpty() || !FPackageName::DoesPackageExist(PkgName))
    {
        MissingPaths.Add(LongObjPath);
        return nullptr;
    }

    USoundBase* Loaded = SoftPtr.LoadSynchronous();
    if (!Loaded)
    {
        MissingPaths.Add(LongObjPath);
        return nullptr;
    }

    if (bRouteToCombatSubmix && CombatSFXSubmix)
    {
        Loaded->bEnableBaseSubmix = true;
        Loaded->SoundSubmixObject = CombatSFXSubmix;
    }

    SoundCache.Add(LongObjPath, Loaded);
    return Loaded;
}

bool UWW3AudioSubsystem::HasAnyCombatVariation(const FString& BankKey)
{
    if (const bool* Cached = ExistingBankCache.Find(BankKey))
    {
        return *Cached;
    }
    const FWW3CombatLayerBank* Bank = CombatLayerBanks.Find(BankKey);
    if (!Bank)
    {
        ExistingBankCache.Add(BankKey, false);
        return false;
    }
    for (const TSoftObjectPtr<USoundBase>& Soft : Bank->Variations)
    {
        const FString PkgName = Soft.ToSoftObjectPath().GetLongPackageName();
        if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
        {
            ExistingBankCache.Add(BankKey, true);
            return true;
        }
    }
    ExistingBankCache.Add(BankKey, false);
    return false;
}

USoundBase* UWW3AudioSubsystem::PickNoRepeatSound(const FString& BankKey, int32& OutPickedIdx)
{
    OutPickedIdx = INDEX_NONE;
    const FWW3CombatLayerBank* Bank = CombatLayerBanks.Find(BankKey);
    if (!Bank || Bank->Variations.Num() == 0) return nullptr;

    // Collect indices that exist on disk (or already cached)
    TArray<int32, TInlineAllocator<8>> ValidIndices;
    for (int32 i = 0; i < Bank->Variations.Num(); ++i)
    {
        const FString LongObjPath = Bank->Variations[i].ToSoftObjectPath().ToString();
        if (MissingPaths.Contains(LongObjPath)) continue;
        if (SoundCache.Contains(LongObjPath))
        {
            ValidIndices.Add(i);
            continue;
        }
        const FString PkgName = Bank->Variations[i].ToSoftObjectPath().GetLongPackageName();
        if (!PkgName.IsEmpty() && FPackageName::DoesPackageExist(PkgName))
        {
            ValidIndices.Add(i);
        }
        else
        {
            MissingPaths.Add(LongObjPath);
        }
    }

    if (ValidIndices.Num() == 0)
    {
        ExistingBankCache.Add(BankKey, false);
        return nullptr;
    }
    ExistingBankCache.Add(BankKey, true);

    const int32* LastPtr = LastVariationByBank.Find(BankKey);
    const int32 LastIdx = LastPtr ? *LastPtr : INDEX_NONE;

    int32 Chosen = ValidIndices[0];
    if (ValidIndices.Num() > 1)
    {
        TArray<int32, TInlineAllocator<8>> Candidates;
        for (int32 Idx : ValidIndices)
        {
            if (Idx != LastIdx) Candidates.Add(Idx);
        }
        Chosen = Candidates.Num() > 0
            ? Candidates[FMath::RandRange(0, Candidates.Num() - 1)]
            : ValidIndices[FMath::RandRange(0, ValidIndices.Num() - 1)];
    }

    const bool bRouteToSubmix = !BankKey.StartsWith(TEXT("Voice/")) && BankKey != TEXT("Realism/WarzoneDistantBed");
    USoundBase* Sound = LoadSoftSoundSafe(Bank->Variations[Chosen], bRouteToSubmix);
    if (Sound)
    {
        LastVariationByBank.Add(BankKey, Chosen);
        OutPickedIdx = Chosen;
    }
    return Sound;
}

FVector UWW3AudioSubsystem::GetListenerLocation() const
{
    UWorld* W = GetWorld();
    if (!W) return FVector::ZeroVector;

    if (APlayerController* PC = W->GetFirstPlayerController())
    {
        if (PC->PlayerCameraManager)
        {
            return PC->PlayerCameraManager->GetCameraLocation();
        }
        FVector ViewLoc;
        FRotator ViewRot;
        PC->GetPlayerViewPoint(ViewLoc, ViewRot);
        return ViewLoc;
    }

    if (W->ViewLocationsRenderedLastFrame.Num() > 0)
    {
        return W->ViewLocationsRenderedLastFrame[0];
    }
    return FVector::ZeroVector;
}

float UWW3AudioSubsystem::ComputeDistancePriority(float BasePriority, float DistM)
{
    const float DistScale = FMath::GetMappedRangeValueClamped(FVector2D(15.f, 260.f), FVector2D(1.0f, 0.22f), DistM);
    return FMath::Clamp(BasePriority * DistScale, 0.1f, 100.f);
}

float UWW3AudioSubsystem::SampleRandomVolumeDb(float HalfRangeDb)
{
    const float Db = FMath::FRandRange(-HalfRangeDb, HalfRangeDb);
    return FMath::Pow(10.f, Db * 0.05f);
}

float UWW3AudioSubsystem::SampleRandomPitch(float HalfRangeFrac)
{
    return FMath::FRandRange(1.0f - HalfRangeFrac, 1.0f + HalfRangeFrac);
}

void UWW3AudioSubsystem::SpawnCombatSoundAtLocation(
    USoundBase* Sound,
    const FVector& WorldLoc,
    float Volume,
    float Pitch,
    float Priority,
    USoundAttenuation* Atten,
    USoundConcurrency* Conc,
    AActor* OptionalActor)
{
    if (!Sound || Volume <= 0.004f || !CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    FAudioDevice::FCreateComponentParams Params(W, OptionalActor);
    Params.SetLocation(WorldLoc);
    Params.AttenuationSettings = Atten;
    if (Conc)
    {
        Params.ConcurrencySet.Add(Conc);
    }
    Params.bAutoDestroy = true;
    Params.bPlay = false;
    Params.bStopWhenOwnerDestroyed = false;

    if (UAudioComponent* Comp = FAudioDevice::CreateComponent(Sound, Params))
    {
        Comp->bOverridePriority = true;
        Comp->Priority = Priority;
        Comp->SetVolumeMultiplier(FMath::Clamp(Volume, 0.f, 2.0f));
        Comp->SetPitchMultiplier(FMath::Clamp(Pitch, 0.4f, 2.0f));
        Comp->Play(0.f);
    }
}

void UWW3AudioSubsystem::TriggerCombatMusicDuck(float TargetMult, float HoldSec)
{
    CombatDuckTarget = FMath::Min(CombatDuckTarget, FMath::Clamp(TargetMult, 0.55f, 1.0f));
    CombatDuckHoldRemaining = FMath::Max(CombatDuckHoldRemaining, FMath::Max(0.4f, HoldSec));
}

// ============================================================================
// Tick (Delayed Speed-of-Sound Events, Combat Ducking, Engine Smoothing/Prune)
// ============================================================================

void UWW3AudioSubsystem::TickCombatAudio(float DeltaSeconds)
{
    // 1. Speed-of-sound delayed queue (pauses when battle pauses)
    if (!bBattlePaused && PendingDelayedSounds.Num() > 0)
    {
        for (int32 i = PendingDelayedSounds.Num() - 1; i >= 0; --i)
        {
            FWW3DelayedAudioEvent& Ev = PendingDelayedSounds[i];
            Ev.TimeRemaining -= DeltaSeconds;
            if (Ev.TimeRemaining <= 0.f)
            {
                if (Ev.Sound)
                {
                    SpawnCombatSoundAtLocation(Ev.Sound, Ev.Location, Ev.Volume, Ev.Pitch, Ev.Priority, Ev.Attenuation, Ev.Concurrency, nullptr);
                }
                PendingDelayedSounds.RemoveAtSwap(i);
            }
        }
    }

    // 2. Combat music ducking envelope (transient blasts/VLS/klaxon only — NO permanent CombatIntensity squash so climax soars!)
    if (CombatDuckHoldRemaining > 0.f && !bBattlePaused)
    {
        CombatDuckHoldRemaining -= DeltaSeconds;
        if (CombatDuckHoldRemaining <= 0.f)
        {
            CombatDuckTarget = 1.0f;
        }
    }
    const float DesiredDuck = bBattlePaused ? 1.0f : CombatDuckTarget;
    if (!FMath::IsNearlyEqual(CombatDuckMult, DesiredDuck, 0.004f))
    {
        const float Rate = (DesiredDuck < CombatDuckMult)
            ? WW3CombatAudioConst::CombatDuckAttackPerSec
            : WW3CombatAudioConst::CombatDuckReleasePerSec;
        CombatDuckMult = (CombatDuckMult < DesiredDuck)
            ? FMath::Min(DesiredDuck, CombatDuckMult + Rate * DeltaSeconds)
            : FMath::Max(DesiredDuck, CombatDuckMult - Rate * DeltaSeconds);
        ApplyMixVolumes();
    }

    // 3. Smooth engine & track loop speed/volume/pitch modulation + clean SetPaused(bBattlePaused) + stale loop cleanup
    const float BaseBus = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    for (auto It = AttachedEngineLoops.CreateIterator(); It; ++It)
    {
        FWW3AttachedEngineLoop& Loop = It.Value();
        const bool bCompAlive = IsValid(Loop.EngineComp.Get()) || IsValid(Loop.TrackComp.Get());
        const bool bSceneDead = Loop.AttachComp.IsStale();
        if (!bCompAlive || bSceneDead)
        {
            if (IsValid(Loop.EngineComp.Get())) { Loop.EngineComp->SetPaused(false); Loop.EngineComp->Stop(); Loop.EngineComp->DestroyComponent(); }
            if (IsValid(Loop.TrackComp.Get()))  { Loop.TrackComp->SetPaused(false);  Loop.TrackComp->Stop();  Loop.TrackComp->DestroyComponent(); }
            It.RemoveCurrent();
            continue;
        }

        const bool bShouldPause = bBattlePaused || !Loop.bVisible || (BaseBus <= 0.005f);
        if (IsValid(Loop.EngineComp.Get()) && Loop.EngineComp->bIsPaused != bShouldPause)
        {
            Loop.EngineComp->SetPaused(bShouldPause);
        }
        if (IsValid(Loop.TrackComp.Get()) && Loop.TrackComp->bIsPaused != bShouldPause)
        {
            Loop.TrackComp->SetPaused(bShouldPause);
        }
        if (bShouldPause)
        {
            continue;
        }

        Loop.NormalizedSpeed = FMath::FInterpTo(Loop.NormalizedSpeed, Loop.TargetSpeed, DeltaSeconds, 4.0f);
        const float Spd = FMath::Clamp(Loop.NormalizedSpeed, 0.f, 1.f);

        if (IsValid(Loop.EngineComp.Get()))
        {
            const float EngVol = BaseBus * FMath::Lerp(0.28f, 0.65f, Spd);
            const float EngPitch = (Loop.EngineType == EWW3EngineAudioType::Heli)
                ? FMath::Lerp(0.90f, 1.10f, Spd)
                : FMath::Lerp(0.76f, 1.28f, Spd);
            Loop.EngineComp->SetVolumeMultiplier(FMath::Max(0.0001f, EngVol));
            Loop.EngineComp->SetPitchMultiplier(EngPitch);
        }
        if (IsValid(Loop.TrackComp.Get()))
        {
            const float TrkVol = BaseBus * ((Spd > 0.05f) ? FMath::Lerp(0.05f, 0.58f, Spd) : 0.0f);
            const float TrkPitch = FMath::Lerp(0.72f, 1.25f, Spd);
            Loop.TrackComp->SetVolumeMultiplier(FMath::Max(0.0001f, TrkVol));
            Loop.TrackComp->SetPitchMultiplier(TrkPitch);
        }
    }

    // 4. Periodic bark, footstep area, and managed-loop table pruning
    BarkPruneAccum += DeltaSeconds;
    if (BarkPruneAccum >= 20.0f)
    {
        BarkPruneAccum = 0.f;
        for (auto It = LastBarkTimeByUnit.CreateIterator(); It; ++It)
        {
            if (SubsystemTimeSec - It.Value() > 30.0f) It.RemoveCurrent();
        }
        for (auto It = LastFootstepByArea.CreateIterator(); It; ++It)
        {
            if (SubsystemTimeSec - It.Value() > 2.0f) It.RemoveCurrent();
        }
        for (int32 i = ManagedLoopComponents.Num() - 1; i >= 0; --i)
        {
            if (!ManagedLoopComponents[i].IsValid())
            {
                ManagedLoopComponents.RemoveAtSwap(i);
            }
        }
    }

    // 5. Auto-prune loops that stopped receiving updates (e.g., unit destroyed without DetachEngineLoop)
    EnginePruneAccum += DeltaSeconds;
    if (EnginePruneAccum >= 2.0f)
    {
        EnginePruneAccum = 0.f;
        for (auto It = AttachedEngineLoops.CreateIterator(); It; ++It)
        {
            if (SubsystemTimeSec - It.Value().LastUpdateSec > 10.0f && !It.Value().AttachComp.IsValid())
            {
                if (IsValid(It.Value().EngineComp.Get())) { It.Value().EngineComp->Stop(); It.Value().EngineComp->DestroyComponent(); }
                if (IsValid(It.Value().TrackComp.Get()))  { It.Value().TrackComp->Stop();  It.Value().TrackComp->DestroyComponent(); }
                It.RemoveCurrent();
            }
        }
    }
}

// ============================================================================
// Public Layered Combat API
// ============================================================================

void UWW3AudioSubsystem::PlayWeaponShot(EWW3WeaponAudioClass WeaponClass, const FVector& WorldLoc, AActor* OptionalActor, float VolumeScale)
{
    if (!CanPlayCombatAudio(false)) return;
    const float BusGain = FMath::Clamp(VolumeScale * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    // Dedicated suppressed rifle/spec-ops/spy kit audio (SFX_Gun_Suppressed_01/02, no loud desert slapback tail)
    if (WeaponClass == EWW3WeaponAudioClass::SuppressedRifle)
    {
        const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
        const float Priority = ComputeDistancePriority(48.f, DistM);
        const float VarVol = SampleRandomVolumeDb(1.5f);
        const float VarPitch = SampleRandomPitch(0.04f);

        int32 DummyIdx = INDEX_NONE;
        USoundBase* SuppSound = PickNoRepeatSound(TEXT("Realism/GunSuppressed"), DummyIdx);
        float FallbackVolScale = 0.85f;
        float FallbackPitchScale = 1.0f;
        if (!SuppSound)
        {
            SuppSound = PickNoRepeatSound(TEXT("Rifle_US/Mech"), DummyIdx);
            FallbackVolScale = 0.65f;
            FallbackPitchScale = 1.08f;
        }
        if (!SuppSound)
        {
            SuppSound = PickNoRepeatSound(TEXT("Rifle_US/Body"), DummyIdx);
            FallbackVolScale = 0.45f;
            FallbackPitchScale = 1.15f;
        }
        if (SuppSound)
        {
            SpawnCombatSoundAtLocation(
                SuppSound,
                WorldLoc,
                BusGain * VarVol * FallbackVolScale,
                VarPitch * FallbackPitchScale,
                Priority,
                SmallArmsAttenuation.Get(),
                SmallArmsConcurrency.Get(),
                OptionalActor);
        }
        return;
    }

    // Dedicated Sonar Ping & Torpedo Launch cues (Wave 7 cinema audio)
    if (WeaponClass == EWW3WeaponAudioClass::Sonar_Ping)
    {
        int32 DummyIdx = INDEX_NONE;
        if (USoundBase* PingSound = PickNoRepeatSound(TEXT("Wave7/SonarPing"), DummyIdx))
        {
            const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
            const float Priority = ComputeDistancePriority(78.f, DistM);
            SpawnCombatSoundAtLocation(PingSound, WorldLoc, BusGain * 0.92f, SampleRandomPitch(0.02f), Priority, HeavyCannonAttenuation.Get(), CannonConcurrency.Get(), OptionalActor);
        }
        return;
    }
    if (WeaponClass == EWW3WeaponAudioClass::Torpedo_Launch)
    {
        int32 DummyIdx = INDEX_NONE;
        USoundBase* TorpSound = PickNoRepeatSound(TEXT("Wave7/TorpedoLaunch"), DummyIdx);
        if (!TorpSound) TorpSound = PickNoRepeatSound(TEXT("RPG_ATGM_Launch/Body"), DummyIdx);
        if (TorpSound)
        {
            const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
            const float Priority = ComputeDistancePriority(76.f, DistM);
            SpawnCombatSoundAtLocation(TorpSound, WorldLoc, BusGain * 0.95f * SampleRandomVolumeDb(1.5f), SampleRandomPitch(0.04f), Priority, HeavyCannonAttenuation.Get(), CannonConcurrency.Get(), OptionalActor);
        }
        return;
    }
    if (WeaponClass == EWW3WeaponAudioClass::MLRS_Launch || WeaponClass == EWW3WeaponAudioClass::SAM_Launch)
    {
        int32 DummyIdx = INDEX_NONE;
        const FString W7Key = (WeaponClass == EWW3WeaponAudioClass::MLRS_Launch) ? TEXT("Wave7/MLRSSalvoLaunch") : TEXT("Wave7/SAMInterceptorLaunch");
        USoundBase* LaunchSound = PickNoRepeatSound(W7Key, DummyIdx);
        if (!LaunchSound) LaunchSound = PickNoRepeatSound(TEXT("Realism/MissileVLSLaunch"), DummyIdx);
        if (!LaunchSound) LaunchSound = PickNoRepeatSound(TEXT("RPG_ATGM_Launch/Body"), DummyIdx);
        if (LaunchSound)
        {
            const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
            const float Priority = ComputeDistancePriority(WeaponClass == EWW3WeaponAudioClass::SAM_Launch ? 88.f : 84.f, DistM);
            const bool bDelayLaunch = (DistM > WW3CombatAudioConst::SpeedOfSoundDelayM);
            const float DelaySec = bDelayLaunch ? FMath::Clamp(DistM / WW3CombatAudioConst::SpeedOfSoundMps, 0.f, WW3CombatAudioConst::MaxDelaySec) : 0.f;
            const float Vol = BusGain * 1.05f * SampleRandomVolumeDb(1.5f);
            const float Pitch = SampleRandomPitch(0.04f);
            if (bDelayLaunch && PendingDelayedSounds.Num() < WW3CombatAudioConst::MaxDelayedSounds)
            {
                FWW3DelayedAudioEvent Ev;
                Ev.Sound = LaunchSound;
                Ev.Attenuation = HeavyCannonAttenuation.Get();
                Ev.Concurrency = CannonConcurrency.Get();
                Ev.Location = WorldLoc;
                Ev.Volume = Vol;
                Ev.Pitch = Pitch;
                Ev.Priority = Priority;
                Ev.TimeRemaining = DelaySec;
                PendingDelayedSounds.Add(MoveTemp(Ev));
            }
            else
            {
                SpawnCombatSoundAtLocation(LaunchSound, WorldLoc, Vol, Pitch, Priority, HeavyCannonAttenuation.Get(), CannonConcurrency.Get(), OptionalActor);
            }
            TriggerCombatMusicDuck(0.76f, 1.3f);
        }
        return;
    }

    const bool bIsCannonTier = (WeaponClass == EWW3WeaponAudioClass::TankCannon
        || WeaponClass == EWW3WeaponAudioClass::Artillery_Launch
        || WeaponClass == EWW3WeaponAudioClass::Mortar_Launch
        || WeaponClass == EWW3WeaponAudioClass::RPG_ATGM_Launch);

    const bool bIsHMG = (WeaponClass == EWW3WeaponAudioClass::HMG);
    const bool bHasCrack = (WeaponClass == EWW3WeaponAudioClass::Rifle_US
        || WeaponClass == EWW3WeaponAudioClass::Rifle_OPFOR
        || WeaponClass == EWW3WeaponAudioClass::MG
        || bIsHMG
        || WeaponClass == EWW3WeaponAudioClass::Sniper
        || WeaponClass == EWW3WeaponAudioClass::Autocannon);

    const float BasePriority =
        (WeaponClass == EWW3WeaponAudioClass::Artillery_Launch) ? 92.f :
        (WeaponClass == EWW3WeaponAudioClass::TankCannon)       ? 84.f :
        (WeaponClass == EWW3WeaponAudioClass::RPG_ATGM_Launch)  ? 76.f :
        (WeaponClass == EWW3WeaponAudioClass::Mortar_Launch)    ? 70.f :
        (WeaponClass == EWW3WeaponAudioClass::Autocannon)       ? 64.f :
        (WeaponClass == EWW3WeaponAudioClass::Sniper)           ? 62.f :
        bIsHMG                                                  ? 58.f :
        (WeaponClass == EWW3WeaponAudioClass::MG)               ? 52.f : 44.f;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(BasePriority, DistM);
    USoundAttenuation* Atten = bIsCannonTier ? HeavyCannonAttenuation.Get() : SmallArmsAttenuation.Get();
    USoundConcurrency* Conc  = bIsCannonTier ? CannonConcurrency.Get()      : SmallArmsConcurrency.Get();

    const bool bDelayCannon = bIsCannonTier && (DistM > WW3CombatAudioConst::SpeedOfSoundDelayM);
    const float CannonDelaySec = bDelayCannon
        ? FMath::Clamp(DistM / WW3CombatAudioConst::SpeedOfSoundMps, 0.f, WW3CombatAudioConst::MaxDelaySec)
        : 0.f;

    auto EmitWeaponLayer = [this, &WorldLoc, bDelayCannon, CannonDelaySec, Atten, Conc, OptionalActor](USoundBase* Sound, float Vol, float Pitch, float LayerPri)
    {
        if (!Sound || Vol <= 0.005f) return;
        if (bDelayCannon && PendingDelayedSounds.Num() < WW3CombatAudioConst::MaxDelayedSounds)
        {
            FWW3DelayedAudioEvent Ev;
            Ev.Sound = Sound;
            Ev.Attenuation = Atten;
            Ev.Concurrency = Conc;
            Ev.Location = WorldLoc;
            Ev.Volume = Vol;
            Ev.Pitch = Pitch;
            Ev.Priority = LayerPri;
            Ev.TimeRemaining = CannonDelaySec;
            PendingDelayedSounds.Add(MoveTemp(Ev));
        }
        else
        {
            SpawnCombatSoundAtLocation(Sound, WorldLoc, Vol, Pitch, LayerPri, Atten, Conc, OptionalActor);
        }
    };

    const FString Folder = WeaponClassToFolder(WeaponClass);
    const float VarVol   = SampleRandomVolumeDb(2.0f);   // ±2 dB
    const float VarPitch = SampleRandomPitch(0.04f);     // ±4 %

    // 1. Body layer (HMG prefers Wave7/HMG_Body, falls back to MG/Body)
    int32 DummyIdx = INDEX_NONE;
    USoundBase* BodySound = bIsHMG ? PickNoRepeatSound(TEXT("Wave7/HMG_Body"), DummyIdx) : nullptr;
    if (!BodySound) BodySound = PickNoRepeatSound(Folder + TEXT("/Body"), DummyIdx);
    if (BodySound)
    {
        const float BodyDistScale = FMath::GetMappedRangeValueClamped(FVector2D(120.f, 260.f), FVector2D(1.0f, 0.55f), DistM);
        EmitWeaponLayer(BodySound, BusGain * VarVol * BodyDistScale, VarPitch, Priority);
    }

    // 2. Mech + close supersonic crack + subtle brass shell casing clink (< 35 m / < 28 m)
    if (DistM < WW3CombatAudioConst::CloseMechMaxM)
    {
        const float CloseWeight = FMath::GetMappedRangeValueClamped(
            FVector2D(WW3CombatAudioConst::CloseMechFullM, WW3CombatAudioConst::CloseMechMaxM),
            FVector2D(1.0f, 0.0f), DistM);
        if (CloseWeight > 0.03f)
        {
            if (USoundBase* MechSound = PickNoRepeatSound(Folder + TEXT("/Mech"), DummyIdx))
            {
                EmitWeaponLayer(MechSound, BusGain * VarVol * CloseWeight * 0.72f, SampleRandomPitch(0.04f), Priority * 0.9f);
            }
            if (bHasCrack)
            {
                USoundBase* CrackSound = bIsHMG ? PickNoRepeatSound(TEXT("Wave7/HMG_Crack"), DummyIdx) : nullptr;
                if (!CrackSound) CrackSound = PickNoRepeatSound(Folder + TEXT("/Crack"), DummyIdx);
                if (CrackSound)
                {
                    EmitWeaponLayer(CrackSound, BusGain * VarVol * CloseWeight * 0.85f, SampleRandomPitch(0.04f), Priority * 0.95f);
                }
            }
        }
        if (bHasCrack && DistM < WW3CombatAudioConst::ShellCasingMaxDistM && PendingDelayedSounds.Num() < WW3CombatAudioConst::MaxDelayedSounds)
        {
            if (USoundBase* CasingSound = PickNoRepeatSound(TEXT("Wave7/ShellCasingClink"), DummyIdx))
            {
                const float ClinkW = FMath::GetMappedRangeValueClamped(
                    FVector2D(10.f, WW3CombatAudioConst::ShellCasingMaxDistM), FVector2D(1.0f, 0.0f), DistM);
                FWW3DelayedAudioEvent Ev;
                Ev.Sound = CasingSound;
                Ev.Attenuation = FoleyAttenuation.Get();
                Ev.Concurrency = FoleyConcurrency.Get();
                Ev.Location = WorldLoc;
                Ev.Volume = BusGain * ClinkW * 0.28f;
                Ev.Pitch = SampleRandomPitch(0.08f);
                Ev.Priority = Priority * 0.5f;
                Ev.TimeRemaining = FMath::FRandRange(0.18f, 0.34f);
                PendingDelayedSounds.Add(MoveTemp(Ev));
            }
        }
    }

    // 3. Distant desert slapback tail (> 60 m, crossfaded in; HMG prefers Wave7/HMG_Tail)
    if (DistM > WW3CombatAudioConst::TailCrossfadeStartM)
    {
        const float TailWeight = FMath::GetMappedRangeValueClamped(
            FVector2D(WW3CombatAudioConst::TailCrossfadeStartM, WW3CombatAudioConst::TailCrossfadeFullM),
            FVector2D(0.0f, 1.0f), DistM);
        if (TailWeight > 0.03f)
        {
            USoundBase* TailSound = bIsHMG ? PickNoRepeatSound(TEXT("Wave7/HMG_Tail"), DummyIdx) : nullptr;
            if (!TailSound) TailSound = PickNoRepeatSound(Folder + TEXT("/Tail"), DummyIdx);
            if (TailSound)
            {
                EmitWeaponLayer(TailSound, BusGain * VarVol * TailWeight * 0.90f, SampleRandomPitch(0.04f), Priority * 0.85f);
            }
        }
    }

    if (bIsCannonTier)
    {
        TriggerCombatMusicDuck(WeaponClass == EWW3WeaponAudioClass::Artillery_Launch ? 0.62f : 0.74f, 1.2f);
    }
}

void UWW3AudioSubsystem::PlayImpact(EWW3WeaponAudioClass WeaponClass, EWW3ImpactSurface Surface, const FVector& WorldLoc, float VolumeScale)
{
    if (!CanPlayCombatAudio(false)) return;
    const float BusGain = FMath::Clamp(VolumeScale * MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    const FString BankKey = ImpactSurfaceToFolder(Surface) + TEXT("/Impact");
    int32 DummyIdx = INDEX_NONE;
    USoundBase* ImpactSound = PickNoRepeatSound(BankKey, DummyIdx);
    if (!ImpactSound) return;

    const float HeavyMult = (WeaponClass == EWW3WeaponAudioClass::Autocannon || WeaponClass == EWW3WeaponAudioClass::Sniper || WeaponClass == EWW3WeaponAudioClass::MG) ? 1.15f : 0.90f;
    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(30.f * HeavyMult, DistM);
    SpawnCombatSoundAtLocation(ImpactSound, WorldLoc, BusGain * HeavyMult * SampleRandomVolumeDb(2.0f), SampleRandomPitch(0.04f), Priority, ImpactAttenuation.Get(), ImpactConcurrency.Get(), nullptr);
}

void UWW3AudioSubsystem::PlayExplosion(EWW3ExplosionSize Size, const FVector& WorldLoc, float VolumeScale)
{
    if (Size == EWW3ExplosionSize::Massive)
    {
        PlayMassiveExplosionSound(WorldLoc);
        return;
    }
    if (!CanPlayCombatAudio(false)) return;
    const float BusGain = FMath::Clamp(VolumeScale * MasterVolume * SFXVolume, 0.f, 1.6f);
    if (BusGain <= 0.005f) return;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
    const float BasePriority =
        (Size == EWW3ExplosionSize::Large)  ? 100.f :
        (Size == EWW3ExplosionSize::Medium) ? 86.f  : 68.f;
    const float Priority = ComputeDistancePriority(BasePriority, DistM);
    const FString Folder = ExplosionSizeToFolder(Size);
    const float VarVol   = SampleRandomVolumeDb(2.0f);
    const float VarPitch = SampleRandomPitch(0.04f);

    const float FarBlend = static_cast<float>(FMath::GetMappedRangeValueClamped(
        FVector2D(WW3CombatAudioConst::ExplosionFarStartM, WW3CombatAudioConst::ExplosionFarFullM),
        FVector2D(0.0f, 1.0f), DistM));
    const float NearWeight = 1.0f - FarBlend * 0.70f;
    const float FarWeight  = FarBlend;
    const bool bDelay = (DistM > WW3CombatAudioConst::SpeedOfSoundDelayM);
    const float DelaySec = bDelay
        ? FMath::Clamp(DistM / WW3CombatAudioConst::SpeedOfSoundMps, 0.f, WW3CombatAudioConst::MaxDelaySec)
        : 0.f;
    USoundAttenuation* EffAtten = (Size == EWW3ExplosionSize::Large) ? MassiveExplosionAttenuation.Get() : ExplosionAttenuation.Get();

    auto EmitOrQueue = [this, &WorldLoc, bDelay, DelaySec, Priority, EffAtten](USoundBase* Sound, float Vol, float Pitch, float ExtraDelay = 0.f)
    {
        if (!Sound || Vol <= 0.01f) return;
        const float TotalDelay = (bDelay ? DelaySec : 0.f) + ExtraDelay;
        if (TotalDelay > 0.01f && PendingDelayedSounds.Num() < WW3CombatAudioConst::MaxDelayedSounds)
        {
            FWW3DelayedAudioEvent Ev;
            Ev.Sound = Sound;
            Ev.Attenuation = EffAtten;
            Ev.Concurrency = ExplosionConcurrency.Get();
            Ev.Location = WorldLoc;
            Ev.Volume = Vol;
            Ev.Pitch = Pitch;
            Ev.Priority = Priority;
            Ev.TimeRemaining = TotalDelay;
            PendingDelayedSounds.Add(MoveTemp(Ev));
        }
        else
        {
            SpawnCombatSoundAtLocation(Sound, WorldLoc, Vol, Pitch, Priority, EffAtten, ExplosionConcurrency.Get(), nullptr);
        }
    };

    int32 DummyIdx = INDEX_NONE;
    if (USoundBase* NearSound = PickNoRepeatSound(Folder + TEXT("/Near"), DummyIdx))
    {
        EmitOrQueue(NearSound, BusGain * VarVol * NearWeight, VarPitch);
    }
    if (FarWeight > 0.03f)
    {
        if (USoundBase* FarSound = PickNoRepeatSound(Folder + TEXT("/Far"), DummyIdx))
        {
            EmitOrQueue(FarSound, BusGain * VarVol * FarWeight, SampleRandomPitch(0.04f));
        }
    }
    // Layer seismic sub-bass & falling debris rain on Large explosions when Wave 7 cinema banks are present
    if (Size == EWW3ExplosionSize::Large)
    {
        if (USoundBase* SubSound = PickNoRepeatSound(TEXT("Wave7/ExpMassiveSub"), DummyIdx))
        {
            EmitOrQueue(SubSound, BusGain * VarVol * 0.78f, SampleRandomPitch(0.03f));
        }
        if (USoundBase* DebrisSound = PickNoRepeatSound(TEXT("Wave7/ExpDebrisRain"), DummyIdx))
        {
            EmitOrQueue(DebrisSound, BusGain * VarVol * 0.65f, SampleRandomPitch(0.06f), 0.38f);
        }
    }

    const float DuckTarget = (Size == EWW3ExplosionSize::Large) ? 0.60f : (Size == EWW3ExplosionSize::Medium ? 0.72f : 0.85f);
    TriggerCombatMusicDuck(DuckTarget, Size == EWW3ExplosionSize::Large ? 2.2f : 1.1f);
}

void UWW3AudioSubsystem::AttachEngineLoop(int32 EntityId, USceneComponent* AttachComponent, EWW3EngineAudioType EngineType, float NormalizedSpeed, bool bWithTracks)
{
    if (!AttachComponent || !CanPlayCombatAudio(false)) return;

    const float BaseBus = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BaseBus <= 0.005f) return;

    // Replace any existing loop for this entity ID cleanly
    DetachEngineLoop(EntityId);

    const FString EngBank = EngineTypeToFolder(EngineType) + TEXT("/Loop");
    int32 DummyIdx = INDEX_NONE;
    USoundBase* EngSound = PickNoRepeatSound(EngBank, DummyIdx);
    if (!EngSound) return; // Graceful silence if loops not imported yet

    const float Spd = FMath::Clamp(NormalizedSpeed, 0.f, 1.f);
    USoundConcurrency* EngConc = (EngineType == EWW3EngineAudioType::Heli)
        ? AircraftEngineConcurrency.Get()
        : ((EngineType == EWW3EngineAudioType::ATGM) ? MissileAudioConcurrency.Get() : VehicleEngineConcurrency.Get());

    FWW3AttachedEngineLoop Entry;
    Entry.AttachComp = AttachComponent;
    Entry.EngineType = EngineType;
    Entry.NormalizedSpeed = Spd;
    Entry.TargetSpeed = Spd;
    Entry.LastUpdateSec = SubsystemTimeSec;
    Entry.bVisible = true;
    Entry.bWithTracks = bWithTracks;

    Entry.EngineComp = UGameplayStatics::SpawnSoundAttached(
        EngSound, AttachComponent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset, true,
        FMath::Max(0.0001f, BaseBus * FMath::Lerp(0.28f, 0.65f, Spd)),
        FMath::Lerp(0.76f, 1.28f, Spd),
        FMath::FRandRange(0.f, 1.5f),
        EngineAttenuation.Get(), EngConc, false);

    if (bWithTracks)
    {
        if (USoundBase* TrackSound = PickNoRepeatSound(TEXT("Track/Loop"), DummyIdx))
        {
            Entry.TrackComp = UGameplayStatics::SpawnSoundAttached(
                TrackSound, AttachComponent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator,
                EAttachLocation::KeepRelativeOffset, true,
                FMath::Max(0.0001f, BaseBus * ((Spd > 0.05f) ? FMath::Lerp(0.05f, 0.58f, Spd) : 0.f)),
                FMath::Lerp(0.72f, 1.25f, Spd),
                FMath::FRandRange(0.f, 1.5f),
                EngineAttenuation.Get(), VehicleEngineConcurrency.Get(), false);
        }
    }

    if (Entry.EngineComp || Entry.TrackComp)
    {
        AttachedEngineLoops.Add(EntityId, MoveTemp(Entry));
    }
}

void UWW3AudioSubsystem::UpdateEngineLoop(int32 EntityId, const FVector& WorldLoc, float NormalizedSpeed, bool bVisible)
{
    if (FWW3AttachedEngineLoop* Entry = AttachedEngineLoops.Find(EntityId))
    {
        Entry->TargetSpeed = FMath::Clamp(NormalizedSpeed, 0.f, 1.f);
        Entry->bVisible = bVisible;
        Entry->LastUpdateSec = SubsystemTimeSec;
        if (!Entry->AttachComp.IsValid())
        {
            if (IsValid(Entry->EngineComp.Get())) Entry->EngineComp->SetWorldLocation(WorldLoc);
            if (IsValid(Entry->TrackComp.Get()))  Entry->TrackComp->SetWorldLocation(WorldLoc);
        }
    }
}

void UWW3AudioSubsystem::DetachEngineLoop(int32 EntityId)
{
    FWW3AttachedEngineLoop Removed;
    if (!AttachedEngineLoops.RemoveAndCopyValue(EntityId, Removed)) return;

    auto StopAndKill = [](TObjectPtr<UAudioComponent>& Comp)
    {
        if (IsValid(Comp.Get()))
        {
            Comp->Stop();
            if (Comp->IsRegistered()) Comp->UnregisterComponent();
            Comp->DestroyComponent();
        }
        Comp = nullptr;
    };
    StopAndKill(Removed.EngineComp);
    StopAndKill(Removed.TrackComp);
}

void UWW3AudioSubsystem::DetachAllEngineLoops()
{
    TArray<int32> Ids;
    AttachedEngineLoops.GetKeys(Ids);
    for (int32 Id : Ids)
    {
        DetachEngineLoop(Id);
    }
}

// ============================================================================
// Voice Barks (per-unit + global cooldown, soft refs, graceful silence)
// ============================================================================

void UWW3AudioSubsystem::PlayBark(EWW3BarkFaction Faction, EWW3BarkCategory Category, const FVector& WorldLoc, int32 UnitId, float VolumeScale)
{
    if (!CanPlayCombatAudio(false) || bLastInMainMenu || Phase == EWW3SoundtrackPhase::Menu) return;

    const bool bUrgent = (Category == EWW3BarkCategory::Contact
        || Category == EWW3BarkCategory::Pinned
        || Category == EWW3BarkCategory::TankSpotted
        || Category == EWW3BarkCategory::ManDown
        || Category == EWW3BarkCategory::BaseUnderAttack);

    // Per-unit cooldown
    if (UnitId >= 0)
    {
        if (const float* LastUnitTime = LastBarkTimeByUnit.Find(UnitId))
        {
            const float MinGap = bUrgent ? WW3CombatAudioConst::PerUnitUrgentCdSec : WW3CombatAudioConst::PerUnitBarkCdSec;
            if (SubsystemTimeSec - *LastUnitTime < MinGap) return;
        }
    }

    // Global faction/category throttle so 20 units never overlap into noise
    const FString FacFolder = BarkFactionToFolder(Faction);
    const FString CatFolder = BarkCategoryToFolder(Category);
    const FString ThrottleKey = FacFolder + TEXT("/") + CatFolder;
    if (const float* LastKeyTime = LastBarkTimeByKey.Find(ThrottleKey))
    {
        const float MinGlobal = bUrgent ? WW3CombatAudioConst::GlobalUrgentCdSec : WW3CombatAudioConst::GlobalBarkCdSec;
        if (SubsystemTimeSec - *LastKeyTime < MinGlobal) return;
    }

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(GetWorld(), WorldLoc, GetListenerLocation());
    // Prefer radio filter for order acknowledgements or distant callouts; dry shout when close
    const bool bUseRadio = (DistM > 32.f)
        || Category == EWW3BarkCategory::Select
        || Category == EWW3BarkCategory::Move
        || Category == EWW3BarkCategory::Ready
        || Category == EWW3BarkCategory::BuildingReady
        || Category == EWW3BarkCategory::BaseUnderAttack;

    const FString PrimaryBank  = FString::Printf(TEXT("Voice/%s/%s_%s"), *FacFolder, *CatFolder, bUseRadio ? TEXT("Radio") : TEXT("Dry"));
    const FString FallbackBank = FString::Printf(TEXT("Voice/%s/%s_%s"), *FacFolder, *CatFolder, bUseRadio ? TEXT("Dry") : TEXT("Radio"));

    int32 DummyIdx = INDEX_NONE;
    USoundBase* BarkSound = PickNoRepeatSound(PrimaryBank, DummyIdx);
    if (!BarkSound)
    {
        BarkSound = PickNoRepeatSound(FallbackBank, DummyIdx);
    }
    if (!BarkSound) return; // Graceful silence until TTS WAVs are generated & imported

    const float FinalVol = FMath::Clamp(VolumeScale * MasterVolume * VOVolume * SampleRandomVolumeDb(1.0f), 0.f, 1.5f);
    if (FinalVol <= 0.005f) return;

    const float Priority = ComputeDistancePriority(bUrgent ? 88.f : 66.f, DistM);
    if (bUseRadio)
    {
        if (UWorld* W = GetWorld())
        {
            UGameplayStatics::PlaySound2D(W, BarkSound, FinalVol, SampleRandomPitch(0.02f), 0.f, BarkConcurrency.Get(), nullptr, false);
        }
    }
    else
    {
        SpawnCombatSoundAtLocation(BarkSound, WorldLoc, FinalVol, SampleRandomPitch(0.02f), Priority, BarkAttenuation.Get(), BarkConcurrency.Get(), nullptr);
    }

    if (UnitId >= 0) LastBarkTimeByUnit.Add(UnitId, SubsystemTimeSec);
    LastBarkTimeByKey.Add(ThrottleKey, SubsystemTimeSec);
    TriggerVoiceDuck(1.8f);
}

void UWW3AudioSubsystem::PlayBarkByName(FName FactionKey, FName CategoryKey, const FVector& WorldLoc, int32 UnitId, float VolumeScale)
{
    EWW3BarkCategory Cat = EWW3BarkCategory::Select;
    if (!MapBarkNameToCategory(CategoryKey, Cat))
    {
        PlayFactionVO(FactionKey, CategoryKey, VolumeScale);
        return;
    }
    const EWW3BarkFaction Fac = MapFactionKeyToBarkFaction(FactionKey);
    const FString RadioBank = FString::Printf(TEXT("Voice/%s/%s_Radio"), *BarkFactionToFolder(Fac), *BarkCategoryToFolder(Cat));
    const FString DryBank   = FString::Printf(TEXT("Voice/%s/%s_Dry"),   *BarkFactionToFolder(Fac), *BarkCategoryToFolder(Cat));
    if (HasAnyCombatVariation(RadioBank) || HasAnyCombatVariation(DryBank))
    {
        PlayBark(Fac, Cat, WorldLoc, UnitId, VolumeScale);
        return;
    }
    PlayFactionVO(FactionKey, CategoryKey, VolumeScale);
}

// ============================================================================
// Wave 3 Combat Audio Realism (Missiles, Shells, Superweapons & Drones)
// ============================================================================

UAudioComponent* UWW3AudioSubsystem::SpawnMissileFlightLoop(USceneComponent* AttachTo, bool bHeavyMissile)
{
    if (!AttachTo || !CanPlayCombatAudio(false)) return nullptr;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return nullptr;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* LoopSound = bHeavyMissile ? PickNoRepeatSound(TEXT("Wave7/CruiseTurbojetLoop"), DummyIdx) : nullptr;
    if (!LoopSound)
    {
        LoopSound = PickNoRepeatSound(TEXT("ATGM_Flight/Loop"), DummyIdx);
    }
    if (!LoopSound)
    {
        LoopSound = LoadSoundCached(TEXT("/Game/Audio/SFX/sfx_rocket_1"));
    }
    if (!LoopSound) return nullptr;

    const float Pitch = bHeavyMissile ? 0.78f : 1.05f;
    const float Vol = FMath::Clamp(BusGain * (bHeavyMissile ? 0.90f : 0.78f), 0.01f, 1.5f);

    UAudioComponent* Comp = UGameplayStatics::SpawnSoundAttached(
        LoopSound,
        AttachTo,
        NAME_None,
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset,
        true,
        Vol,
        Pitch,
        FMath::FRandRange(0.f, 0.5f),
        MissileFlightAttenuation.Get(),
        MissileAudioConcurrency.Get(),
        true);
    RegisterManagedLoop(Comp);
    return Comp;
}

void UWW3AudioSubsystem::PlayIncomingWhistle(const FVector& WorldLoc, float PitchScale)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* WhistleSound = PickNoRepeatSound(TEXT("Wave7/ArtilleryIncomingWhistle"), DummyIdx);
    if (!WhistleSound)
    {
        WhistleSound = PickNoRepeatSound(TEXT("Realism/IncomingWhistle"), DummyIdx);
    }
    if (!WhistleSound)
    {
        WhistleSound = PickNoRepeatSound(TEXT("Mortar_Launch/Tail"), DummyIdx);
    }
    if (!WhistleSound)
    {
        WhistleSound = LoadSoundCached(TEXT("/Game/Audio/SFX/sfx_rocket_1"));
    }
    if (!WhistleSound) return;

    const WW3CombatAudioConst::FWW3Wave7AudioObjects* W7 = WW3CombatAudioConst::GWave7AudioObjs.Find(this);
    USoundAttenuation* WhistleAtten = (W7 && W7->IncomingWhistleAttenuation.IsValid())
        ? W7->IncomingWhistleAttenuation.Get()
        : MissileFlightAttenuation.Get();
    USoundConcurrency* WhistleConc = (W7 && W7->IncomingWhistleConcurrency.IsValid())
        ? W7->IncomingWhistleConcurrency.Get()
        : MissileAudioConcurrency.Get();

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(96.f, DistM);
    const float Pitch = FMath::Clamp(PitchScale * SampleRandomPitch(0.03f), 0.4f, 2.0f);
    const float Vol = BusGain * 0.95f * SampleRandomVolumeDb(1.0f);

    SpawnCombatSoundAtLocation(
        WhistleSound,
        WorldLoc,
        Vol,
        Pitch,
        Priority,
        WhistleAtten,
        WhistleConc,
        nullptr);
}

void UWW3AudioSubsystem::PlayMissileVLSLaunch(const FVector& WorldLoc, bool bIsHeavy)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    bool bUsedFallbackBank = false;
    USoundBase* LaunchSound = !bIsHeavy ? PickNoRepeatSound(TEXT("Wave7/SAMInterceptorLaunch"), DummyIdx) : nullptr;
    if (!LaunchSound)
    {
        LaunchSound = PickNoRepeatSound(TEXT("Realism/MissileVLSLaunch"), DummyIdx);
    }
    if (!LaunchSound)
    {
        LaunchSound = PickNoRepeatSound(TEXT("RPG_ATGM_Launch/Body"), DummyIdx);
        bUsedFallbackBank = (LaunchSound != nullptr);
    }
    if (!LaunchSound)
    {
        LaunchSound = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_rocket_%d"), FMath::RandRange(1, 3)));
    }
    if (!LaunchSound) return;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(bIsHeavy ? 94.f : 82.f, DistM);
    const float Pitch = FMath::Clamp((bIsHeavy ? 0.85f : 1.0f) * SampleRandomPitch(0.03f), 0.4f, 2.0f);
    const float Vol = BusGain * (bIsHeavy ? 1.15f : 0.95f) * SampleRandomVolumeDb(1.5f);

    SpawnCombatSoundAtLocation(
        LaunchSound,
        WorldLoc,
        Vol,
        Pitch,
        Priority,
        HeavyCannonAttenuation.Get(),
        CannonConcurrency.Get(),
        nullptr);

    if (bUsedFallbackBank && DistM > WW3CombatAudioConst::TailCrossfadeStartM)
    {
        if (USoundBase* TailSound = PickNoRepeatSound(TEXT("RPG_ATGM_Launch/Tail"), DummyIdx))
        {
            SpawnCombatSoundAtLocation(
                TailSound,
                WorldLoc,
                Vol * 0.85f,
                Pitch,
                Priority * 0.85f,
                HeavyCannonAttenuation.Get(),
                CannonConcurrency.Get(),
                nullptr);
        }
    }

    TriggerCombatMusicDuck(bIsHeavy ? 0.68f : 0.80f, 1.3f);
}

void UWW3AudioSubsystem::PlayMassiveExplosionSound(const FVector& WorldLoc)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* BoomSound = PickNoRepeatSound(TEXT("Realism/ExplosionMassive"), DummyIdx);
    if (!BoomSound)
    {
        BoomSound = PickNoRepeatSound(TEXT("Explosion_Large/Far"), DummyIdx);
    }
    if (!BoomSound)
    {
        BoomSound = PickNoRepeatSound(TEXT("Explosion_Large/Near"), DummyIdx);
    }
    if (!BoomSound)
    {
        BoomSound = LoadSoundCached(FString::Printf(TEXT("/Game/Audio/SFX/sfx_boomL_%d"), FMath::RandRange(1, 3)));
    }
    if (!BoomSound) return;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(100.f, DistM);
    const float Vol = FMath::Clamp(BusGain * 1.25f * SampleRandomVolumeDb(1.5f), 0.01f, 1.8f);
    const float Pitch = SampleRandomPitch(0.04f);

    const bool bDelay = (DistM > WW3CombatAudioConst::SpeedOfSoundDelayM);
    const float DelaySec = bDelay
        ? FMath::Clamp(DistM / WW3CombatAudioConst::SpeedOfSoundMps, 0.f, WW3CombatAudioConst::MaxDelaySec)
        : 0.f;

    auto EmitMassiveLayer = [this, &WorldLoc, bDelay, DelaySec, Priority](USoundBase* Sound, float LayerVol, float LayerPitch, float ExtraDelay = 0.f)
    {
        if (!Sound || LayerVol <= 0.01f) return;
        const float TotalDelay = (bDelay ? DelaySec : 0.f) + ExtraDelay;
        if (TotalDelay > 0.01f && PendingDelayedSounds.Num() < WW3CombatAudioConst::MaxDelayedSounds)
        {
            FWW3DelayedAudioEvent Ev;
            Ev.Sound = Sound;
            Ev.Attenuation = MassiveExplosionAttenuation.Get();
            Ev.Concurrency = ExplosionConcurrency.Get();
            Ev.Location = WorldLoc;
            Ev.Volume = LayerVol;
            Ev.Pitch = LayerPitch;
            Ev.Priority = Priority;
            Ev.TimeRemaining = TotalDelay;
            PendingDelayedSounds.Add(MoveTemp(Ev));
        }
        else
        {
            SpawnCombatSoundAtLocation(
                Sound,
                WorldLoc,
                LayerVol,
                LayerPitch,
                Priority,
                MassiveExplosionAttenuation.Get(),
                ExplosionConcurrency.Get(),
                nullptr);
        }
    };

    // Layer Near/Massive core + seismic Sub + distance-delayed Far thunder + falling Debris rain!
    EmitMassiveLayer(BoomSound, Vol, Pitch);
    if (USoundBase* SubSound = PickNoRepeatSound(TEXT("Wave7/ExpMassiveSub"), DummyIdx))
    {
        EmitMassiveLayer(SubSound, FMath::Clamp(BusGain * 1.15f, 0.01f, 1.8f), SampleRandomPitch(0.025f));
    }
    if (DistM > WW3CombatAudioConst::ExplosionFarStartM)
    {
        if (USoundBase* FarSound = PickNoRepeatSound(TEXT("Explosion_Large/Far"), DummyIdx))
        {
            if (FarSound != BoomSound)
            {
                EmitMassiveLayer(FarSound, Vol * 0.90f, SampleRandomPitch(0.04f), 0.14f);
            }
        }
    }
    if (USoundBase* DebrisSound = PickNoRepeatSound(TEXT("Wave7/ExpDebrisRain"), DummyIdx))
    {
        EmitMassiveLayer(DebrisSound, FMath::Clamp(BusGain * 0.85f, 0.01f, 1.5f), SampleRandomPitch(0.06f), 0.45f);
    }

    TriggerCombatMusicDuck(0.55f, 2.8f);
}

UAudioComponent* UWW3AudioSubsystem::SpawnDroneBuzzLoop(USceneComponent* AttachTo, bool bIsFPV)
{
    if (!AttachTo || !CanPlayCombatAudio(false)) return nullptr;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return nullptr;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* BuzzSound = PickNoRepeatSound(TEXT("Realism/ShahedBuzzLoop"), DummyIdx);
    if (!BuzzSound)
    {
        BuzzSound = PickNoRepeatSound(TEXT("Engine_Light/Loop"), DummyIdx);
    }
    if (!BuzzSound)
    {
        BuzzSound = PickNoRepeatSound(TEXT("Heli_Rotor/Loop"), DummyIdx);
    }
    if (!BuzzSound) return nullptr;

    const float Pitch = bIsFPV ? 1.85f : 1.0f;
    const float Vol = FMath::Clamp(BusGain * (bIsFPV ? 0.55f : 0.72f), 0.01f, 1.5f);

    UAudioComponent* Comp = UGameplayStatics::SpawnSoundAttached(
        BuzzSound,
        AttachTo,
        NAME_None,
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset,
        true,
        Vol,
        Pitch,
        FMath::FRandRange(0.f, 0.8f),
        DroneBuzzAttenuation.Get(),
        AircraftEngineConcurrency.Get(),
        true);
    RegisterManagedLoop(Comp);
    return Comp;
}

void UWW3AudioSubsystem::PlayDroneDiveSound(const FVector& WorldLoc, bool bIsFPV)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* DiveSound = PickNoRepeatSound(TEXT("Realism/ShahedDive"), DummyIdx);
    if (!DiveSound)
    {
        DiveSound = PickNoRepeatSound(TEXT("RPG_ATGM_Launch/Tail"), DummyIdx);
    }
    if (!DiveSound)
    {
        DiveSound = LoadSoundCached(TEXT("/Game/Audio/SFX/sfx_rocket_1"));
    }
    if (!DiveSound) return;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(86.f, DistM);
    const float Pitch = bIsFPV ? 1.55f : 1.0f;
    const float Vol = BusGain * 0.90f * SampleRandomVolumeDb(1.2f);

    SpawnCombatSoundAtLocation(
        DiveSound,
        WorldLoc,
        Vol,
        Pitch,
        Priority,
        MissileFlightAttenuation.Get(),
        AircraftEngineConcurrency.Get(),
        nullptr);
}

// ============================================================================
// Wave 5 Hyper-Realistic Combat Audio & Mass Battle Integration
// ============================================================================

void UWW3AudioSubsystem::PlaySuperweaponLaunchKlaxon(const FVector& SiloLoc, bool bIsPlayer)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    (void)SiloLoc;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* KlaxonSound = PickNoRepeatSound(TEXT("Realism/SiloKlaxon"), DummyIdx);
    if (!KlaxonSound)
    {
        KlaxonSound = LoadSoundCached(TEXT("/Game/Audio/SFX/ui_alert"));
    }
    if (!KlaxonSound) return;

    const float Vol = FMath::Clamp(BusGain * (bIsPlayer ? 0.85f : 0.60f), 0.01f, 1.5f);
    const float Pitch = bIsPlayer ? 1.0f : 0.92f;
    UGameplayStatics::PlaySound2D(W, KlaxonSound, Vol, Pitch, 0.f, nullptr, nullptr, false);
    TriggerCombatMusicDuck(0.72f, 2.0f);
}

void UWW3AudioSubsystem::PlaySiloIgnitionRoar(const FVector& SiloLoc)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* RoarSound = PickNoRepeatSound(TEXT("Realism/SiloIgnition"), DummyIdx);
    if (!RoarSound)
    {
        RoarSound = PickNoRepeatSound(TEXT("Realism/MissileVLSLaunch"), DummyIdx);
    }
    if (!RoarSound)
    {
        RoarSound = PickNoRepeatSound(TEXT("Explosion_Large/Far"), DummyIdx);
    }
    if (!RoarSound)
    {
        RoarSound = LoadSoundCached(TEXT("/Game/Audio/SFX/sfx_rocket_1"));
    }
    if (!RoarSound) return;

    const FVector CamLoc = GetListenerLocation();
    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, SiloLoc, CamLoc);
    const float Priority = ComputeDistancePriority(98.f, DistM);
    const float Vol = FMath::Clamp(BusGain * 1.20f * SampleRandomVolumeDb(1.0f), 0.01f, 1.8f);

    SpawnCombatSoundAtLocation(
        RoarSound,
        SiloLoc,
        Vol,
        SampleRandomPitch(0.03f),
        Priority,
        MassiveExplosionAttenuation.Get(),
        ExplosionConcurrency.Get(),
        nullptr);

    // 2D low-passed sub-bass punch when camera is within 8500 UU of the launching silo
    const float CamDistUU = static_cast<float>(FVector::Distance(SiloLoc, CamLoc));
    if (CamDistUU <= WW3CombatAudioConst::SiloSubBassMaxUU)
    {
        const float Prox = FMath::Clamp(1.0f - (CamDistUU / WW3CombatAudioConst::SiloSubBassMaxUU), 0.15f, 1.0f);
        const float SubVol = FMath::Clamp(BusGain * 0.55f * Prox, 0.01f, 1.0f);
        if (UAudioComponent* SubComp = UGameplayStatics::SpawnSound2D(W, RoarSound, SubVol, 0.58f, 0.f, nullptr, false, true))
        {
            SubComp->SetLowPassFilterEnabled(true);
            SubComp->SetLowPassFilterFrequency(240.f);
        }
    }

    TriggerCombatMusicDuck(0.62f, 2.4f);
    ReportCombatEvent(0.28f);
}

UAudioComponent* UWW3AudioSubsystem::SpawnJetEngineLoop(USceneComponent* AttachTo)
{
    if (!AttachTo || !CanPlayCombatAudio(false)) return nullptr;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return nullptr;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* JetSound = PickNoRepeatSound(TEXT("Realism/JetAfterburnerLoop"), DummyIdx);
    if (!JetSound)
    {
        JetSound = LoadSoundCached(TEXT("/Game/Audio/Music/jet"));
    }
    if (!JetSound) return nullptr;

    const float Vol = FMath::Clamp(BusGain * 0.68f, 0.01f, 1.5f);
    UAudioComponent* Comp = UGameplayStatics::SpawnSoundAttached(
        JetSound,
        AttachTo,
        NAME_None,
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset,
        true,
        Vol,
        FMath::FRandRange(0.96f, 1.04f),
        FMath::FRandRange(0.f, 1.0f),
        JetEngineAttenuation.Get(),
        AircraftEngineConcurrency.Get(),
        true);
    RegisterManagedLoop(Comp);
    return Comp;
}

void UWW3AudioSubsystem::PlayJetFlybySonic(const FVector& WorldLoc)
{
    if (!CanPlayCombatAudio(false)) return;
    if (SubsystemTimeSec - LastJetFlybySec < WW3CombatAudioConst::JetFlybyCooldownSec) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* FlybySound = PickNoRepeatSound(TEXT("Realism/JetFlybySonic"), DummyIdx);
    if (!FlybySound)
    {
        FlybySound = LoadSoundCached(TEXT("/Game/Audio/Music/jet"));
    }
    if (!FlybySound) return;

    const float DistM = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation());
    const float Priority = ComputeDistancePriority(88.f, DistM);
    const float Vol = FMath::Clamp(BusGain * 1.05f * SampleRandomVolumeDb(1.2f), 0.01f, 1.6f);

    SpawnCombatSoundAtLocation(
        FlybySound,
        WorldLoc,
        Vol,
        SampleRandomPitch(0.05f),
        Priority,
        JetEngineAttenuation.Get(),
        AircraftEngineConcurrency.Get(),
        nullptr);
    LastJetFlybySec = SubsystemTimeSec;
}

UAudioComponent* UWW3AudioSubsystem::SpawnTurretTraverseLoop(USceneComponent* AttachTo)
{
    if (!AttachTo || !CanPlayCombatAudio(false)) return nullptr;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return nullptr;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* TurretSound = PickNoRepeatSound(TEXT("Realism/TurretTraverseLoop"), DummyIdx);
    if (!TurretSound) return nullptr;

    // Start at near-zero volume (0.001f) so WW3Entity modulates volume/pitch proportionally to |DeltaTurretYaw|
    UAudioComponent* Comp = UGameplayStatics::SpawnSoundAttached(
        TurretSound,
        AttachTo,
        NAME_None,
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset,
        true,
        0.001f,
        1.0f,
        FMath::FRandRange(0.f, 0.5f),
        TurretTraverseAttenuation.Get(),
        VehicleEngineConcurrency.Get(),
        true);
    RegisterManagedLoop(Comp);
    return Comp;
}

void UWW3AudioSubsystem::PlayInfantryFootstep(const FVector& WorldLoc, float VolumeScale)
{
    if (!CanPlayCombatAudio(false)) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(VolumeScale * MasterVolume * SFXVolume, 0.f, 1.2f);
    if (BusGain <= 0.005f) return;

    if (FootstepBudgetFrame != GFrameCounter)
    {
        FootstepBudgetFrame = GFrameCounter;
        FootstepsThisFrame = 0;
    }
    if (FootstepsThisFrame >= WW3CombatAudioConst::FootstepMaxPerFrame) return;

    const float DistUU = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation()) * WW3CombatAudioConst::UUPerMeter;
    if (DistUU >= WW3CombatAudioConst::FootstepMaxDistUU) return;

    const FIntPoint AreaCell(
        FMath::FloorToInt(static_cast<float>(WorldLoc.X) / WW3CombatAudioConst::FootstepAreaCellUU),
        FMath::FloorToInt(static_cast<float>(WorldLoc.Y) / WW3CombatAudioConst::FootstepAreaCellUU));
    if (const float* LastSec = LastFootstepByArea.Find(AreaCell))
    {
        if (SubsystemTimeSec - *LastSec < WW3CombatAudioConst::FootstepAreaCooldownSec) return;
    }

    int32 DummyIdx = INDEX_NONE;
    USoundBase* StepSound = PickNoRepeatSound(TEXT("Realism/InfantryFootstep"), DummyIdx);
    if (!StepSound) return;

    const float Priority = ComputeDistancePriority(22.f, DistUU * 0.01f);
    SpawnCombatSoundAtLocation(
        StepSound,
        WorldLoc,
        BusGain * SampleRandomVolumeDb(2.0f),
        SampleRandomPitch(0.08f),
        Priority,
        FoleyAttenuation.Get(),
        FoleyConcurrency.Get(),
        nullptr);

    ++FootstepsThisFrame;
    LastFootstepByArea.Add(AreaCell, SubsystemTimeSec);
}

void UWW3AudioSubsystem::PlayInfantryReload(const FVector& WorldLoc)
{
    if (!CanPlayCombatAudio(false)) return;
    if (SubsystemTimeSec - LastReloadSoundSec < WW3CombatAudioConst::ReloadGlobalCooldownSec) return;
    UWorld* W = GetWorld();
    if (!W) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    const float DistUU = WW3CombatAudioConst::ComputeListenerDistanceM(W, WorldLoc, GetListenerLocation()) * WW3CombatAudioConst::UUPerMeter;
    if (DistUU >= WW3CombatAudioConst::ReloadMaxDistUU) return;

    int32 DummyIdx = INDEX_NONE;
    USoundBase* ReloadSound = PickNoRepeatSound(TEXT("Realism/InfantryReload"), DummyIdx);
    if (!ReloadSound)
    {
        ReloadSound = PickNoRepeatSound(TEXT("Rifle_US/Mech"), DummyIdx);
    }
    if (!ReloadSound) return;

    const float Priority = ComputeDistancePriority(34.f, DistUU * 0.01f);
    SpawnCombatSoundAtLocation(
        ReloadSound,
        WorldLoc,
        BusGain * 0.62f * SampleRandomVolumeDb(1.5f),
        SampleRandomPitch(0.05f),
        Priority,
        FoleyAttenuation.Get(),
        FoleyConcurrency.Get(),
        nullptr);
    LastReloadSoundSec = SubsystemTimeSec;
}

void UWW3AudioSubsystem::IngestMassCombatEvent(const FVector& WorldLoc, const FVector& ListenerLoc, bool bIsExplosion, uint8 WeaponClass)
{
    if (!CanPlayCombatAudio(false)) return;

    const float BusGain = FMath::Clamp(MasterVolume * SFXVolume, 0.f, 1.5f);
    if (BusGain <= 0.005f) return;

    if (MassAudioBudgetFrame != GFrameCounter)
    {
        MassAudioBudgetFrame = GFrameCounter;
        MassWeaponShotsThisFrame = 0;
        MassExplosionsThisFrame = 0;
    }

    const FVector EffListener = ListenerLoc.IsNearlyZero() ? GetListenerLocation() : ListenerLoc;
    const float DistUU = static_cast<float>(FVector::Distance(WorldLoc, EffListener));
    if (DistUU >= WW3CombatAudioConst::MassMaxDistUU) return;

    if (bIsExplosion)
    {
        if (MassExplosionsThisFrame >= WW3CombatAudioConst::MassMaxExplosionsPerFrame) return;
        ++MassExplosionsThisFrame;
        ReportCombatEvent(0.14f);

        EWW3ExplosionSize ExpSize = EWW3ExplosionSize::Small;
        if (WeaponClass == static_cast<uint8>(EWW3ExplosionSize::Massive))
        {
            ExpSize = EWW3ExplosionSize::Massive;
        }
        else if (WeaponClass == static_cast<uint8>(EWW3WeaponAudioClass::TankCannon) ||
                 WeaponClass == static_cast<uint8>(EWW3WeaponAudioClass::Artillery_Launch) ||
                 WeaponClass == static_cast<uint8>(EWW3ExplosionSize::Large))
        {
            ExpSize = EWW3ExplosionSize::Large;
        }
        else if (WeaponClass == static_cast<uint8>(EWW3WeaponAudioClass::RPG_ATGM_Launch) ||
                 WeaponClass == static_cast<uint8>(EWW3WeaponAudioClass::ATGM_Flight) ||
                 WeaponClass == static_cast<uint8>(EWW3WeaponAudioClass::Mortar_Launch) ||
                 WeaponClass == static_cast<uint8>(EWW3ExplosionSize::Medium))
        {
            ExpSize = EWW3ExplosionSize::Medium;
        }

        const FString NearBankKey = ExplosionSizeToFolder(ExpSize) + TEXT("/Near");
        if (ExpSize == EWW3ExplosionSize::Massive || HasAnyCombatVariation(NearBankKey))
        {
            PlayExplosion(ExpSize, WorldLoc, 0.85f);
        }
        else
        {
            PlayExplosionSFX(WorldLoc, ExpSize == EWW3ExplosionSize::Large, 0.85f);
        }
    }
    else
    {
        if (MassWeaponShotsThisFrame >= WW3CombatAudioConst::MassMaxWeaponPerFrame) return;
        ++MassWeaponShotsThisFrame;
        ReportCombatEvent(0.035f);

        const EWW3WeaponAudioClass AudioCls = (WeaponClass <= static_cast<uint8>(EWW3WeaponAudioClass::Sonar_Ping))
            ? static_cast<EWW3WeaponAudioClass>(WeaponClass)
            : EWW3WeaponAudioClass::Rifle_US;
        const FString BankKey = (AudioCls == EWW3WeaponAudioClass::SuppressedRifle)
            ? TEXT("Realism/GunSuppressed")
            : (AudioCls == EWW3WeaponAudioClass::HMG
                ? TEXT("MG/Body")
                : (WeaponClassToFolder(AudioCls) + TEXT("/Body")));
        if (HasAnyCombatVariation(BankKey))
        {
            PlayWeaponShot(AudioCls, WorldLoc, nullptr, 0.72f);
        }
        else
        {
            FName FallbackWeapon = TEXT("rifle");
            if (AudioCls == EWW3WeaponAudioClass::TankCannon) FallbackWeapon = TEXT("cannon");
            else if (AudioCls == EWW3WeaponAudioClass::Artillery_Launch || AudioCls == EWW3WeaponAudioClass::Mortar_Launch || AudioCls == EWW3WeaponAudioClass::RPG_ATGM_Launch || AudioCls == EWW3WeaponAudioClass::MLRS_Launch || AudioCls == EWW3WeaponAudioClass::SAM_Launch) FallbackWeapon = TEXT("rocket");
            else if (AudioCls == EWW3WeaponAudioClass::MG || AudioCls == EWW3WeaponAudioClass::HMG || AudioCls == EWW3WeaponAudioClass::Autocannon) FallbackWeapon = TEXT("mg");
            PlayWeaponSFX(FallbackWeapon, WorldLoc, 0.72f);
        }
    }
}
