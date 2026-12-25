#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3DebrisActor.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

/** Real Chaos Rigid-Body Wreck & Explosive Flying Debris Actor:
 *  - Simulates physical gravity, explosive blast launch impulse, angular tumble, ground bounce & friction
 *  - Used when vehicles/tanks/buildings are destroyed (charred smoking hulks + ammo-rack fragments). */
UCLASS()
class WW3RTSUNITS_API AWW3DebrisActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3DebrisActor();
    virtual void Tick(float DeltaSeconds) override;

    void InitDebris(
        UStaticMesh* Mesh,
        UMaterialInterface* WreckMat,
        const FVector& Scale,
        const FVector& LaunchVelocityUU,
        const FVector& AngularVelDeg,
        float MassKg = 450.f,
        float LifetimeSec = 18.f,
        bool bIsHeavyHulk = false);

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> DebrisMesh;

private:
    float Age = 0.f;
    float MaxLife = 18.f;
    bool bHeavyHulk = false;
    bool bSettled = false;
};
