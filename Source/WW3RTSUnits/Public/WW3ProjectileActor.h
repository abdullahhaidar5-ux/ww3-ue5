#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3ProjectileActor.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UNiagaraComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EWW3OrdnanceKind : uint8
{
    BulletTracer,
    TankAPFSDS,
    RocketUnguided,
    ATGMTopAttack,
    SAMGuided,
    CruiseMissile,
    BallisticStrike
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

    /** Classifies a WW3 weapon type into an authoritative EWW3OrdnanceKind. */
    static EWW3OrdnanceKind ClassifyWeaponOrdnance(FName WeaponType, bool bHeavySplash, bool bIsOffMapStrike = false, bool bAntiAir = false);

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

    FVector GetVelocityUU() const { return Velocity; }
    EWW3OrdnanceKind GetOrdnanceKind() const { return OrdnanceKind; }
    bool IsPoweredOrdnance() const;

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
    bool bHasPrevHomingPos        = false;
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
    bool bSpawnCrater             = false;
    bool bOffMapStrike            = false;
    bool bRicocheted              = false;
    bool bImpactFired             = false;
    bool bTopAttackDiving         = false;
    FWW3OnProjectileImpact OnImpact;
    FWW3OnProjectileContrailPuff OnContrailPuff;
    FWW3OnProjectileShockwave OnShockwave;
    FWW3OnProjectileGroundCrater OnGroundCrater;

    void SetupOrdnanceVisuals(UStaticMesh* FallbackMesh, UMaterialInterface* TracerMat, const FLinearColor& Color, float ScaleUU);
    void UpdateExhaustVisuals(const FVector& Pos, const FVector& DirNorm);
    void TriggerImpact(const FVector& HitPos, bool bHitTerrain);
};
