#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3ProjectileActor.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UAudioComponent;
class UNiagaraComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EWW3OrdnanceKind : uint8
{
    BulletTracer,
    TankAPFSDS,
    ArtilleryShell,
    MortarShell,
    RocketUnguided,
    ATGMTopAttack,
    SAMGuided,
    CruiseMissile,
    BallisticStrike,
    ATGMDirect,
    Torpedo,
    AerialBomb
};

DECLARE_DELEGATE_ThreeParams(FWW3OnProjectileImpact, const FVector& /*ImpactPos*/, const FVector& /*ImpactDirNorm*/, bool /*bHitTerrain*/);
DECLARE_DELEGATE_ThreeParams(FWW3OnProjectileContrailPuff, const FVector& /*PuffPos*/, float /*SizeUU*/, float /*LifeSec*/);
DECLARE_DELEGATE_TwoParams(FWW3OnProjectileShockwave, const FVector& /*ImpactPos*/, EWW3OrdnanceKind /*Kind*/);
DECLARE_DELEGATE_TwoParams(FWW3OnProjectileGroundCrater, const FVector& /*ImpactPos*/, float /*CraterRadiusUU*/);

/** Hyper-Realistic CoD MW + CoH3 + Zero Hour Newtonian Ballistic & Guided Ordnance Actor:
 *  - Integrates true velocity under gravity (-980 cm/s^2), quadratic aerodynamic drag & weather wind
 *  - Renders unmistakable Cycle-1 Cruise/ATGM/Ballistic missile meshes with flickering RocketExhaustComp & bright orange TracerLight
 *  - Spawns continuous soft CoH3 volumetric contrail smoke puffs every 0.045s in flight
 *  - Implements booster acceleration ramp, Javelin-style ATGMTopAttack loft & roof dive,
 *    proportional-navigation terminal homing toward moving target actors, RocketUnguided corkscrew weave,
 *    and golden tungsten TankAPFSDS darts with glancing sloped-armor ricochets. */
UCLASS()
class WW3RTSUNITS_API AWW3ProjectileActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3ProjectileActor();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    /** Classifies a WW3 weapon type into an authoritative EWW3OrdnanceKind. */
    static EWW3OrdnanceKind ClassifyWeaponOrdnance(FName WeaponType, bool bHeavySplash, bool bIsOffMapStrike = false, bool bAntiAir = false, float DistUU = 0.f);

    /** Legacy compatible launch wrapper (solves real ballistic velocity automatically). */
    void Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
                float ScaleUU = 26.f, bool bCreatesCraterOnImpact = false,
                EWW3OrdnanceKind InKind = EWW3OrdnanceKind::BulletTracer,
                bool bExplicitOrdnanceKind = false,
                AActor* InHomingTarget = nullptr);

    /** Full Newtonian ballistic launch with gravity, drag, wind, guided ordnance physics & impact callback. */
    void LaunchBallistic(
        const FVector& Start,
        const FVector& TargetPos,
        const FVector& InitialVelocityUU,
        float EstFlightSec,
        float DragCoeff,
        float GravityScale,
        UStaticMesh* Mesh,
        UMaterialInterface* TracerMat,
        const FLinearColor& Color,
        float ScaleUU,
        bool bCreatesCraterOnImpact,
        FWW3OnProjectileImpact InImpactDelegate,
        EWW3OrdnanceKind InKind = EWW3OrdnanceKind::BulletTracer,
        bool bExplicitOrdnanceKind = false,
        AActor* InHomingTarget = nullptr);

    /** High-arc off-map ballistic strike trajectory (exact apex + deferred physical impact). */
    void LaunchOffMapStrike(
        const FVector& Start,
        const FVector& TargetPos,
        float FlightTimeSec,
        float ApexHeightUU,
        UStaticMesh* Mesh,
        UMaterialInterface* TracerMat,
        const FLinearColor& Color,
        float ScaleUU,
        bool bCreatesCraterOnImpact,
        FWW3OnProjectileImpact InImpactDelegate,
        EWW3OrdnanceKind InKind = EWW3OrdnanceKind::BallisticStrike,
        AActor* InHomingTarget = nullptr);

    /** Triggers a physical glancing ricochet deflection off sloped armor! */
    void DeflectRicochet(const FVector& HitPos, const FVector& ReflectedDirNorm);

    /** Binds continuous volumetric smoke contrail puff spawner (invoked every 0.045s by powered ordnance). */
    void SetContrailCallback(FWW3OnProjectileContrailPuff InCallback) { OnContrailPuff = InCallback; }

    /** Binds supersonic Mach condensation shockwave callback on CruiseMissile & BallisticStrike detonation. */
    void SetShockwaveCallback(FWW3OnProjectileShockwave InCallback) { OnShockwave = InCallback; }

    /** Binds persistent ground impact crater callback on Tank / Artillery / Cruise / Ballistic detonation. */
    void SetCraterCallback(FWW3OnProjectileGroundCrater InCallback) { OnGroundCrater = InCallback; }

    /** Assigns an optional moving target actor for proportional-navigation terminal homing. */
    void SetHomingTarget(AActor* TargetActor);

    /** Sets original weapon type key (auto-enables Bunker Buster subterranean penetration delay for "bb"). */
    void SetSourceWeaponType(FName InWeaponType);

    /** Explicitly enables or disables vertical VLS cold-launch + pitch-over for CruiseMissile & BallisticStrike launches. */
    void SetVlsColdLaunch(bool bEnable, float InColdLaunchSec = 1.20f)
    {
        bUseVlsColdLaunch = bEnable;
        bExplicitVlsSetting = true;
        ColdLaunchSec = FMath::Clamp(InColdLaunchSec, 0.25f, 2.0f);
    }

    /** Registers a looping flight audio component so it stops cleanly on detonation/EndPlay. */
    void SetFlightLoopAudio(UAudioComponent* InAudioComp);

    /** Audio callbacks bound by AWW3GameMode (keeps WW3RTSUnits decoupled from WW3RTSAudio). */
    TFunction<void(AWW3ProjectileActor*)> OnPoweredLaunchAudio;
    TFunction<void(const FVector&, float)> OnIncomingWhistleAudio;
    TFunction<void(const FVector&, bool)> OnMassiveImpactAudio;

    FVector GetVelocityUU() const { return Velocity; }
    EWW3OrdnanceKind GetOrdnanceKind() const { return OrdnanceKind; }
    bool IsPoweredOrdnance() const;
    bool IsArtilleryOrdnance() const;
    bool IsBunkerBuster() const { return bIsBunkerBuster; }

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShellMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> RocketExhaustComp;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> TracerLight;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> TrailNiagaraComp;
    int32 TrailVfxHandle = 0;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ExhaustMID;

private:
    EWW3OrdnanceKind OrdnanceKind = EWW3OrdnanceKind::BulletTracer;
    TWeakObjectPtr<AActor> HomingTarget;
    FVector LaunchStartPos        = FVector::ZeroVector;
    FVector Velocity              = FVector::ZeroVector;
    FVector AimTargetPos          = FVector::ZeroVector;
    FVector PrevHomingTargetPos   = FVector::ZeroVector;
    FVector SmoothedTargetVel     = FVector::ZeroVector;
    bool bHasPrevHomingPos        = false;
    bool bHasSmoothedTargetVel    = false;
    FQuat ActiveMeshAlignQuat     = FQuat::Identity;
    FQuat ExhaustAlignQuat        = FQuat::Identity;
    float VisualLengthUU          = 180.f;
    float CruiseSpeedUU           = 4600.f;
    float PeakApexZUU             = 1200.f;
    float BaseLightIntensity      = 0.f;
    float Elapsed                 = 0.f;
    float MaxDuration             = 0.5f;
    float ContrailTimer           = 0.f;
    float CorkscrewPhase          = 0.f;
    float DragCoefficient         = 0.00001f;
    float GravScale               = 1.0f;
    float ColdLaunchSec           = 1.20f;
    float PitchOverSec            = 0.75f;
    float SamVerticalBoostSec     = 0.20f;
    float BaseBallisticSpeedUU    = 4600.f;
    float ReentryPlasmaAlpha      = 0.f;
    float VaporTrailTimer         = 0.f;
    float WakeTrailTimer          = 0.f;
    float SiloPlumePulseTimer     = 0.f;
    float TerrainSampleTimer      = 0.f;
    float TargetCruiseZUU         = 0.f;
    float BallisticBlendElapsed   = 0.f;
    float TorpedoWaterZ           = -30.f;
    FVector BallisticBlendStartVel  = FVector::ZeroVector;
    FVector BallisticBlendTargetVel = FVector::ZeroVector;
    float SubterraneanDelayRemaining = 0.f;
    FVector PendingSubterraneanPos   = FVector::ZeroVector;
    FVector PendingSubterraneanDir   = FVector::DownVector;
    FName SourceWeaponType        = NAME_None;
    TWeakObjectPtr<UAudioComponent> FlightLoopAudioComp;
    bool bSpawnCrater             = false;
    bool bOffMapStrike            = false;
    bool bRicocheted              = false;
    bool bImpactFired             = false;
    bool bTopAttackDiving         = false;
    bool bUseVlsColdLaunch        = false;
    bool bExplicitVlsSetting      = false;
    bool bVlsPlumeSpawned         = false;
    bool bBallisticBoostArcSolved = false;
    bool bBallisticArcBlending    = false;
    bool bHasTerrainSample        = false;
    bool bCruiseTerminalDive      = false;
    bool bWhistleTriggered        = false;
    bool bPoweredAudioTriggered   = false;
    bool bIsBunkerBuster          = false;
    bool bPendingSubterraneanDetonation = false;
    bool bPendingSubterraneanTerrain    = true;
    FWW3OnProjectileImpact OnImpact;
    FWW3OnProjectileContrailPuff OnContrailPuff;
    FWW3OnProjectileShockwave OnShockwave;
    FWW3OnProjectileGroundCrater OnGroundCrater;

    void SetupOrdnanceVisuals(UStaticMesh* FallbackMesh, UMaterialInterface* TracerMat, const FLinearColor& Color, float ScaleUU);
    void UpdateExhaustVisuals(const FVector& Pos, const FVector& DirNorm);
    void StopFlightLoopAudio();
    void StopTrailEffects();
    void FinalizeImpact(const FVector& HitPos, const FVector& HitDir, bool bHitTerrain, bool bFromSubterranean);
    void TriggerImpact(const FVector& HitPos, bool bHitTerrain);
};
