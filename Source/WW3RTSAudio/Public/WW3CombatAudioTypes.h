#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"
#include "WW3CombatAudioTypes.generated.h"

class USoundBase;
class USoundAttenuation;
class USoundConcurrency;
class UAudioComponent;
class USceneComponent;

/** Layered weapon classes matching Tools/coh_audio/out/<Class>/. */
UENUM(BlueprintType)
enum class EWW3WeaponAudioClass : uint8
{
    Rifle_US,
    Rifle_OPFOR,
    MG,
    Sniper,
    RPG_ATGM_Launch,
    ATGM_Flight,
    TankCannon,
    Autocannon,
    Mortar_Launch,
    Artillery_Launch,
    SuppressedRifle,
    HMG,
    MLRS_Launch,
    SAM_Launch,
    Torpedo_Launch,
    Sonar_Ping
};

/** Explosion size tiers matching Explosion_Small / Medium / Large / Massive (Near + Sub + Far + Debris). */
UENUM(BlueprintType)
enum class EWW3ExplosionSize : uint8
{
    Small,
    Medium,
    Large,
    Massive
};

/** Bullet / projectile impact surface classes matching BulletImpact_<Surface>. */
UENUM(BlueprintType)
enum class EWW3ImpactSurface : uint8
{
    Dirt,
    Metal,
    Concrete
};

/** Looping vehicle / aircraft / missile engine classes. */
UENUM(BlueprintType)
enum class EWW3EngineAudioType : uint8
{
    Light,
    Heavy,
    Heli,
    ATGM
};

/** Voice bark factions matching Tools/coh_audio/barks.json. */
UENUM(BlueprintType)
enum class EWW3BarkFaction : uint8
{
    US,
    OPFOR
};

/** Voice bark categories matching Tools/coh_audio/barks.json. */
UENUM(BlueprintType)
enum class EWW3BarkCategory : uint8
{
    Select,
    Move,
    Attack,
    Ready,
    Contact,
    Pinned,
    TankSpotted,
    ManDown,
    Reload,
    Grenade,
    RPG,
    BuildingReady,
    BaseUnderAttack,
    UnderFire,
    Ability
};

/** Soft-referenced variation pool for a single <Class>/<Layer> directory. */
USTRUCT()
struct WW3RTSAUDIO_API FWW3CombatLayerBank
{
    GENERATED_BODY()

    UPROPERTY()
    TArray<TSoftObjectPtr<USoundBase>> Variations;

    FString FolderKey;
};

/** GC-rooted attached engine (+ optional armored track) loop state for one entity. */
USTRUCT()
struct WW3RTSAUDIO_API FWW3AttachedEngineLoop
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UAudioComponent> EngineComp = nullptr;

    UPROPERTY()
    TObjectPtr<UAudioComponent> TrackComp = nullptr;

    TWeakObjectPtr<USceneComponent> AttachComp;

    EWW3EngineAudioType EngineType = EWW3EngineAudioType::Light;
    float NormalizedSpeed = 0.f;
    float TargetSpeed = 0.f;
    float LastUpdateSec = 0.f;
    bool bVisible = true;
    bool bWithTracks = false;
};

/** Speed-of-sound delayed sound event (continuous delay beyond 35 m from camera). */
USTRUCT()
struct WW3RTSAUDIO_API FWW3DelayedAudioEvent
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<USoundBase> Sound = nullptr;

    UPROPERTY()
    TObjectPtr<USoundAttenuation> Attenuation = nullptr;

    UPROPERTY()
    TObjectPtr<USoundConcurrency> Concurrency = nullptr;

    FVector Location = FVector::ZeroVector;
    float Volume = 1.f;
    float Pitch = 1.f;
    float Priority = 50.f;
    float TimeRemaining = 0.f;
};
