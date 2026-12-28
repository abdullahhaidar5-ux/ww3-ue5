#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3VfxDirector.generated.h"

class AActor;
class UDecalComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USceneComponent;
class UStaticMesh;
struct FWW3MassCombatEvent;

/** Explosion size tier controlling flash light, fireball, shockwave ring, debris count, and smoke column duration. */
UENUM(BlueprintType)
enum class EWW3VfxExplosionSize : uint8
{
    Small   UMETA(DisplayName = "Small (Grenade / 20-30mm)"),
    Medium  UMETA(DisplayName = "Medium (Mortar / RPG / Tank HE)"),
    Large   UMETA(DisplayName = "Large (Howitzer / Bomb / Tank Kill)"),
    Massive UMETA(DisplayName = "Massive (Cruise / Ballistic Strike)")
};

/** Impact surface tinting dust, debris, and shockwave response. */
UENUM(BlueprintType)
enum class EWW3VfxSurface : uint8
{
    Sand     UMETA(DisplayName = "Sand / Desert"),
    Dirt     UMETA(DisplayName = "Dirt / Soil"),
    Concrete UMETA(DisplayName = "Concrete / Urban"),
    Metal    UMETA(DisplayName = "Metal / Armor"),
    Water    UMETA(DisplayName = "Water"),
    Snow     UMETA(DisplayName = "Snow / Arctic")
};

/** Weapon class sizing muzzle flash, cordite smoke, and ground overpressure dust kick-up. */
UENUM(BlueprintType)
enum class EWW3VfxWeaponClass : uint8
{
    SmallArms  UMETA(DisplayName = "Small Arms"),
    MG         UMETA(DisplayName = "Machine Gun"),
    Autocannon UMETA(DisplayName = "Autocannon (20-40mm)"),
    TankCannon UMETA(DisplayName = "Tank Main Gun (105-125mm)"),
    ATGM       UMETA(DisplayName = "ATGM / Backblast"),
    Artillery  UMETA(DisplayName = "Artillery / Howitzer"),
    Rocket     UMETA(DisplayName = "Rocket / MLRS")
};

/** Missile/rocket contrail plume persistence & visual profile. */
UENUM(BlueprintType)
enum class EWW3VfxPlumeKind : uint8
{
    RocketMLRS UMETA(DisplayName = "MLRS / ATGM Rocket (7.5s)"),
    SAM        UMETA(DisplayName = "SAM Interceptor (12.0s)"),
    Cruise     UMETA(DisplayName = "Cruise Missile (12.0s)"),
    Ballistic  UMETA(DisplayName = "Ballistic Reentry (16.0s)")
};

/** Pooled flipbook/billboard material bucket (one UInstancedStaticMeshComponent per kind). */
UENUM()
enum class EWW3VfxBucket : uint8
{
    ExplosionFireball = 0,
    SmokeColumnDark   = 1,
    SmokePuffGrey     = 2,
    DustBurstTan      = 3,
    DustTrailTan      = 4,
    MuzzleSmokeWhite  = 5,
    FireLoop          = 6,
    SmokeScreenWhite  = 7,
    Debris            = 8,
    Tracer            = 9,
    MuzzleFlashStar   = 10,
    Count             UMETA(Hidden)
};

/** Lightweight CPU-simulated flipbook particle rendered via per-bucket InstancedStaticMeshComponent. */
struct FWW3VfxParticle
{
    FVector Position = FVector::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    FVector ForwardDir = FVector::ForwardVector; // Used for stretched tracers / directional plumes
    FLinearColor Tint = FLinearColor::White;
    float Age = 0.f;
    float Lifetime = 1.f;
    float StartSizeCm = 100.f;
    float EndSizeCm = 200.f;
    float AspectX = 1.f;           // Non-uniform width scale multiplier
    float AspectY = 1.f;           // Non-uniform height scale multiplier (taller > 1 for smoke columns)
    float Drag = 0.f;
    float GravityZ = 0.f;
    float BuoyancyZ = 0.f;
    float WindScale = 1.f;
    float WindShearPer1000Cm = 0.f; // Extra wind multiplier per 10 m rise above OriginZ
    float OriginZ = 0.f;
    float RollDeg = 0.f;
    float RollSpeedDeg = 0.f;
    float PeakAlpha = 1.f;
    float FadeInFrac = 0.08f;
    float FadeOutStart = 0.65f;
    float EmissiveBoost = 0.f;
    float FrameOffset = 0.f;
    float FrameRate = 24.f;
    int32 NumFrames = 64;
    float StretchLengthCm = 0.f; // >0 for stretched tracer quads
    float FlipX = 1.f;           // +1 or -1 for visual variety
    bool bLoop = false;
    bool bGroundAligned = false; // Horizontal shockwave ring facing GroundNormal
    FVector GroundNormal = FVector::UpVector;
    bool bUseGravityBounce = false;
    float GroundZ = 0.f;
};

/** Persistent continuous emitter (smoke column, wreck fire, dust trail, missile plume, smoke screen). */
struct FWW3VfxEmitter
{
    int32 Handle = 0;
    enum class EKind : uint8
    {
        SmokeColumn,
        WreckFire,
        DustTrail,
        MissilePlume,
        SmokeScreen,
        RocketDemo
    };
    EKind Kind = EKind::SmokeColumn;
    FVector WorldLoc = FVector::ZeroVector;
    FVector StartWorld = FVector::ZeroVector;
    FVector TargetWorld = FVector::ZeroVector;
    float ArcHeightCm = 0.f;
    TWeakObjectPtr<USceneComponent> AttachComp;
    TWeakObjectPtr<UNiagaraComponent> NiagaraComp;
    float Age = 0.f;
    float Duration = 60.f;
    float SpawnAccum = 0.f;
    float Scale = 1.f;
    float VisualLengthCm = 0.f;
    float RadiusCm = 800.f;
    float TrackedSpeedCmPerSec = 0.f;
    FVector LastAttachLoc = FVector::ZeroVector;
    EWW3VfxPlumeKind PlumeKind = EWW3VfxPlumeKind::RocketMLRS;
    bool bHasLastAttachLoc = false;
    bool bActive = true;
};

/** Pooled brief point light for explosion detonation flashes (hard cap: 16). */
USTRUCT()
struct FWW3VfxFlashLight
{
    GENERATED_BODY()

    UPROPERTY(Transient)
    TObjectPtr<UPointLightComponent> Light = nullptr;
    float Age = 0.f;
    float Duration = 0.18f;
    float PeakIntensity = 0.f;
    bool bActive = false;
};

/** Pooled persistent battle-scar decal slot (ring buffer, hard cap: MaxBattleScars = 256). */
USTRUCT()
struct FWW3VfxDecalSlot
{
    GENERATED_BODY()

    UPROPERTY(Transient)
    TObjectPtr<UDecalComponent> Decal = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> DecalMID = nullptr;
    FVector BaseSize = FVector(220.f, 150.f, 150.f);
    float Age = 0.f;
    float FadeTimer = -1.f; // >= 0 while fading out ahead of ring-buffer recycle
    bool bActive = false;
};

/**
 * CoH-MW3-parity combat VFX director (UWW3VfxDirector).
 *
 * Uses Niagara systems under /Game/VFX/Coh/NS_Coh_* when imported and available,
 * and seamlessly uses a self-contained pooled UInstancedStaticMeshComponent flipbook
 * renderer (one ISM per material bucket, 8 custom data floats/instance, C++ physics)
 * as the primary guaranteed fallback so grounded explosions, drifting smoke columns,
 * dust rings, tracers, missile plumes, wreck fires, and smoke screens work reliably.
 *
 * Hard caps:
 *   - MaxLiveParticles = 6000 quads across all buckets
 *   - MaxSmokeColumns  = 64 concurrent smoke/wreck columns
 *   - MaxFlashLights   = 16 pooled point lights
 *
 * Console command: `ww3.VfxTest` spawns one of each effect arrayed in front of the camera.
 */
UCLASS()
class WW3RTSCORE_API UWW3VfxDirector : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxLiveParticles = 6000;
    static constexpr int32 MaxSmokeColumns  = 64;
    static constexpr int32 MaxFlashLights   = 16;
    static constexpr int32 MaxBattleScars   = 384;
    static constexpr int32 NumCustomDataFloats = 8;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override;
    virtual bool IsTickable() const override;
    virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

    // -----------------------------------------------------------------------
    // Public Combat VFX API
    // -----------------------------------------------------------------------

    /** Layered explosion: flash light + fireball + ground dust shockwave + gravity debris + lingering smoke column. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void PlayExplosion(EWW3VfxExplosionSize Size, const FVector& WorldLoc, EWW3VfxSurface Surface = EWW3VfxSurface::Sand);

    /** Convenience helper when callers have a raw float scale (e.g. legacy 0.4..2.5 scale). */
    void PlayExplosionScaled(float Scale, const FVector& WorldLoc, EWW3VfxSurface Surface = EWW3VfxSurface::Sand);

    /** Spawns a lingering desaturated dark smoke column drifting with wind over DurationSec (typically 30-90s). Returns handle. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 SpawnSmokeColumn(const FVector& WorldLoc, float DurationSec = 60.f, float Scale = 1.f);

    /** Attaches a soft speed-driven tread/wheel dust trail to a vehicle component. Returns handle. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 AttachDustTrail(USceneComponent* TargetComp, float SpeedCmPerSec = 0.f, float Scale = 1.f);

    /** Updates tracked speed for an active dust trail handle (if caller computes velocity externally). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void UpdateDustTrailSpeed(int32 Handle, float SpeedCmPerSec);

    /** Directional muzzle flash + crisp white cordite smoke puff + optional overpressure dust kick-up. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void PlayMuzzle(const FVector& WorldLoc, const FVector& ForwardDir, EWW3VfxWeaponClass WeaponClass = EWW3VfxWeaponClass::SmallArms);

    /** Stretched emissive tracer traveling at ~900 m/s (90,000 cm/s) visual default, kept readable on RTS cameras. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnTracer(const FVector& FromWorld, const FVector& ToWorld, float SpeedCmPerSec = 90000.f,
                     float WidthCm = 14.f, const FLinearColor& Color = FLinearColor(1.0f, 0.72f, 0.22f, 1.0f));

    /** Attaches rocket/missile motor glow + dense long billowing white-grey smoke trail (7.5-16s). Returns handle. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 AttachMissilePlume(USceneComponent* TargetComp, float Scale = 1.f, EWW3VfxPlumeKind PlumeKind = EWW3VfxPlumeKind::RocketMLRS, float VisualLengthCm = 0.f);

    /** White surface foam wake puff trailing a surface-skimming torpedo. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnWaterWakePuff(const FVector& WorldLoc, float SizeCm = 78.f, float DurationSec = 2.4f);

    /** Dense expanding white cold-launch VLS smoke cloud + orange booster ignition ground scorch flash at launcher. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnVlsLaunchPlume(const FVector& Loc);

    /** Sharp white-black expanding airburst flak puff cloud + hot metal shrapnel sparks for SAM intercepts. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnAirburstFlak(const FVector& Loc);

    /** Subtle translucent white aerodynamic condensation vapor trail for unpowered artillery & mortar shells. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnAerodynamicVaporPuff(const FVector& Loc, float SizeCm = 24.f, float DurationSec = 0.72f);

    /** Initial concrete/earth entry dust puff for deep-penetrating Bunker Buster subterranean delay. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnBunkerEntryPuff(const FVector& Loc);

    /** Colossal delayed Bunker Buster subterranean eruption: shockwave + towering black/orange debris geyser + crater. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void PlayBunkerBusterEruption(const FVector& Loc);

    /** Spawns a live arcing barrage rocket/ATGM with blazing white-gold exhaust flare & continuous curving white-grey contrail (ref5). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 SpawnIncomingRocketDemo(const FVector& StartWorld, const FVector& TargetWorld, float FlightSec = 1.2f, float Scale = 1.25f);

    /** Persistent burning wreck: flickering low flame loops + drifting dark oily smoke column. Returns handle. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 SpawnWreckFire(const FVector& WorldLoc, float DurationSec = 75.f, float Scale = 1.f);

    /** Tactical white smoke screen grenade cloud covering RadiusCm. Returns handle. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    int32 SpawnSmokeScreen(const FVector& WorldLoc, float RadiusCm = 900.f, float DurationSec = 32.f);

    /** Lightweight single drifting smoke puff (exhaust wisps, damaged units, missile contrails). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnSmokePuff(const FVector& WorldLoc, float SizeCm = 140.f, float DurationSec = 2.0f,
                        const FLinearColor& Tint = FLinearColor(0.55f, 0.53f, 0.50f, 1.0f));

    /** Lightweight single dust puff (infantry falls, construction dust, rotor wash, backblast). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void SpawnDustPuff(const FVector& WorldLoc, float SizeCm = 110.f, float DurationSec = 1.4f,
                       const FLinearColor& Tint = FLinearColor(0.92f, 0.82f, 0.65f, 1.0f));

    /** Stamps a persistent crater or scorch decal into the pooled 384-slot ring buffer (256 craters + 128 ruts). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void StampCraterDecal(const FVector& WorldLoc, float RadiusCm = 180.f, bool bScorchOnly = false);

    /** Stamps a persistent tank/vehicle track-rut decal oriented along YawDeg into the pooled 256-slot ring buffer. Returns true if stamped. */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    bool StampTrackRut(const FVector& WorldLoc, float YawDeg, float WidthCm, float LengthCm = 320.f);

    /** Returns true if M_Decal_TireRuts is loaded (loads assets lazily if needed). */
    bool HasTrackRutDecal() const { return DecalTireRutsMat != nullptr; }

    /** Stops and releases a continuous emitter handle (safe on invalid/expired handles). */
    UFUNCTION(BlueprintCallable, Category = "WW3|VFX")
    void StopEmitter(int32 Handle);

    /** Batch-consumes Mass ECS combat events directly into pooled VFX with zero actor churn. */
    void ConsumeMassCombatEvents(const TArray<FWW3MassCombatEvent>& Events);

    /** Spawns one of every effect arrayed clearly in front of the active camera (used by `ww3.VfxTest`). */
    void SpawnVfxTestShowcase();

    /** Sets global battlefield wind vector (cm/s). */
    void SetWindVelocity(const FVector& WindCmPerSec) { WindVelocity = WindCmPerSec; }

    /** Clears all live particles, emitters, and lights (useful on map reset / repeated tests). */
    void ClearAll();

    // -----------------------------------------------------------------------
    // Telemetry & diagnostics
    // -----------------------------------------------------------------------
    int32 GetActiveParticleCount() const { return TotalLiveParticles; }
    int32 GetActiveEmitterCount() const { return Emitters.Num(); }
    int32 GetActiveSmokeColumnCount() const;
    int32 GetLoadedNiagaraCount() const { return LoadedNiagaraCount; }
    bool IsUsingNiagara() const { return LoadedNiagaraCount > 0; }

private:
    static constexpr int32 BucketCount = static_cast<int32>(EWW3VfxBucket::Count);

    /** Transient host actor owning pooled ISMs and flash lights. */
    UPROPERTY(Transient)
    TObjectPtr<AActor> PoolActor;

    UPROPERTY(Transient)
    TObjectPtr<UStaticMesh> QuadMesh;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UInstancedStaticMeshComponent>> BucketISMs;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInterface>> BucketMaterials;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UNiagaraSystem>> NiagaraSystems;

    // Additional WW3 GPU Niagara systems under /Game/VFX/NS_WW3_* (12 total GPU systems with NS_Coh_*)
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_ArtilleryBlast;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_SmallExplosion;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_RocketTrailRibbon;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_BallisticTracer;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_MuzzleFlash;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_WreckFireSmoke;
    UPROPERTY(Transient) TObjectPtr<UNiagaraSystem> NS_WW3_VehicleDust;

    UPROPERTY(Transient)
    TArray<FWW3VfxFlashLight> FlashLights;

    UPROPERTY(Transient)
    TArray<FWW3VfxDecalSlot> BattleScars;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> DecalCraterMat;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> DecalScorchMat;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInterface> DecalTireRutsMat;

    int32 BattleScarWriteIdx = 0;

    TArray<FWW3VfxParticle> Buckets[BucketCount];
    TArray<FWW3VfxEmitter> Emitters;

    // Reusable per-frame upload scratch buffers (zero per-frame heap churn)
    TArray<FTransform> ScratchTransforms;
    TArray<FTransform> ScratchExtraTransforms;
    TArray<float> ScratchCustomData;

    struct FRecentExplosionStamp
    {
        FVector WorldLoc = FVector::ZeroVector;
        double TimeSec = -10.0;
        EWW3VfxExplosionSize Size = EWW3VfxExplosionSize::Small;
    };
    TArray<FRecentExplosionStamp> RecentExplosions;

    FVector WindVelocity = FVector(95.f, 32.f, 12.f); // Gentle desert cross-breeze
    FVector CachedSunDir = FVector(0.55f, -0.45f, 0.70f);
    float SunRefreshAccum = 0.f;
    float ActiveShowcaseDemoTimer = 0.f;
    FVector ShowcaseBaseLoc = FVector::ZeroVector;
    FVector ShowcaseRight = FVector::RightVector;
    int32 NextEmitterHandle = 1;
    int32 TotalLiveParticles = 0;
    int32 LoadedNiagaraCount = 0;
    uint64 LastNiagaraFrame = 0;
    int32 NiagaraSpawnsThisFrame = 0;
    static constexpr int32 MaxNiagaraSpawnsPerFrame = 24;
    bool bAssetsLoaded = false;
    bool bPoolInitialized = false;

    void LoadAssetsOnce();
    bool EnsurePoolActor();
    bool TryConsumeNiagaraBudget();
    void RefreshSunDirection();
    void PushParticle(EWW3VfxBucket Bucket, const FWW3VfxParticle& Particle, bool bEvictOldestIfFull = false);
    void SpawnFlashLight(const FVector& WorldLoc, const FLinearColor& Color, float Intensity, float RadiusCm, float DurationSec);
    int32 RegisterEmitter(const FWW3VfxEmitter& Emitter);
    void TickEmitters(float Dt);
    void TickParticlesAndUpload(float Dt);
    void TickFlashLights(float Dt);
    void TickBattleScars(float Dt);
    void StampDecalInternal(UMaterialInterface* Mat, const FVector& WorldLoc, float YawDeg, const FVector& DecalSize, int32 SortOrder);
    FLinearColor GetSurfaceDustColor(EWW3VfxSurface Surface) const;
    FLinearColor GetSurfaceDebrisTint(EWW3VfxSurface Surface) const;
    UNiagaraComponent* TrySpawnNiagaraSystemAt(UNiagaraSystem* System, const FVector& Loc, const FRotator& Rot, const FVector& Scale);
    UNiagaraComponent* TryAttachNiagaraSystem(UNiagaraSystem* System, USceneComponent* Parent, const FVector& Scale);
    UNiagaraComponent* TrySpawnNiagaraAt(EWW3VfxBucket Bucket, const FVector& Loc, const FRotator& Rot, const FVector& Scale);
    UNiagaraComponent* TryAttachNiagara(EWW3VfxBucket Bucket, USceneComponent* Parent, const FVector& Scale);
    void EnforceSmokeColumnCap();
};
