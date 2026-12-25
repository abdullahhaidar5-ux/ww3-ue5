#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3ProjectileActor.generated.h"

class UStaticMeshComponent;
class UPointLightComponent;
class UStaticMesh;
class UMaterialInterface;

/** CoH3 Luminous Ballistic Tracer / Shell / Rocket Actor with arc trajectory & impact cratering. */
UCLASS()
class WW3RTSUNITS_API AWW3ProjectileActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3ProjectileActor();
    virtual void Tick(float DeltaSeconds) override;

    void Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
                float ScaleUU = 26.f, bool bCreatesCraterOnImpact = false);

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> ShellMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> TracerLight;

private:
    FVector StartPos = FVector::ZeroVector;
    FVector EndPos = FVector::ZeroVector;
    float Elapsed = 0.f;
    float Duration = 0.25f;
    float ArcHeight = 0.f;
    bool bSpawnCrater = false;
};
