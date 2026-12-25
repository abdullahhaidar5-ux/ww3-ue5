#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3ProjectileActor.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/** Visible ballistic projectile (tank shell, ATGM, rocket, artillery shell, tracer streak)
 *  adapted from VehiclePrototyping/TankShell + MassSample patterns. */
UCLASS()
class WW3RTSUNITS_API AWW3ProjectileActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3ProjectileActor();
    virtual void Tick(float DeltaSeconds) override;

    void Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                UStaticMesh* Mesh, UMaterialInterface* BaseMat, const FLinearColor& Color, float ScaleUU, bool bCreatesCraterOnImpact);

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShellMesh;

private:
    FVector StartPos = FVector::ZeroVector;
    FVector EndPos = FVector::ZeroVector;
    float Duration = 0.25f;
    float Elapsed = 0.f;
    float ArcHeight = 0.f;
    bool bSpawnCrater = false;
};
