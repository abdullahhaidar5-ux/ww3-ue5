#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3ProjectileActor.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UNiagaraComponent;
class UStaticMesh;
class UMaterialInterface;

DECLARE_DELEGATE_ThreeParams(FWW3OnProjectileImpact, const FVector& /*ImpactPos*/, const FVector& /*ImpactDirNorm*/, bool /*bHitTerrain*/);

/** Hyper-Realistic Newtonian Ballistic Projectile Actor:
 *  - Integrates true velocity under gravity (-980 cm/s^2), quadratic aerodynamic drag & weather wind
 *  - Executes real physical impact callback on arrival/collision (no instant fake hitscan!)
 *  - Supports real glancing armor ricochet deflection trajectories with spark flares. */
UCLASS()
class WW3RTSUNITS_API AWW3ProjectileActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3ProjectileActor();
    virtual void Tick(float DeltaSeconds) override;

    /** Legacy compatible launch wrapper (solves real ballistic velocity automatically). */
    void Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
                float ScaleUU = 26.f, bool bCreatesCraterOnImpact = false);

    /** Full Newtonian ballistic launch with gravity, drag, wind & impact callback. */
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
        FWW3OnProjectileImpact InImpactDelegate);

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
        FWW3OnProjectileImpact InImpactDelegate);

    /** Triggers a physical glancing ricochet deflection off sloped armor! */
    void DeflectRicochet(const FVector& HitPos, const FVector& ReflectedDirNorm);

    FVector GetVelocityUU() const { return Velocity; }

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShellMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> TracerLight;
    UPROPERTY(Transient) TObjectPtr<UNiagaraComponent> TrailNiagaraComp;

private:
    FVector Velocity      = FVector::ZeroVector;
    FVector AimTargetPos  = FVector::ZeroVector;
    float Elapsed         = 0.f;
    float MaxDuration     = 0.5f;
    float DragCoefficient = 0.00001f;
    float GravScale       = 1.0f;
    bool bSpawnCrater     = false;
    bool bOffMapStrike    = false;
    bool bRicocheted      = false;
    bool bImpactFired     = false;
    FWW3OnProjectileImpact OnImpact;

    void TriggerImpact(const FVector& HitPos, bool bHitTerrain);
};
