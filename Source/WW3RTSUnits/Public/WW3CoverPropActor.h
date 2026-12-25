#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3CoreTypes.h"
#include "WW3CoverPropActor.generated.h"

class UStaticMeshComponent;

/** Destructible CoH3 cover prop (sandbag wall, barrier, dugout, ruins) that registers cover slots with Tactix::FTactixCoverSystem. */
UCLASS()
class WW3RTSUNITS_API AWW3CoverPropActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3CoverPropActor();

    void InitCoverProp(EWW3CoverLevel InCoverLevel, UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& Scale, float MaxHP = 350.f);
    void ApplyExplosiveDamage(float Damage);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Cover") EWW3CoverLevel CoverLevel = EWW3CoverLevel::Heavy;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Cover") float Health = 350.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Cover") int32 OwnerTeam = -1; // >=0 for player dugouts

    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> PropMesh;

protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    TArray<int32> RegisteredCoverHandles;
};
