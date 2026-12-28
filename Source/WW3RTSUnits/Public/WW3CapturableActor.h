#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3CoreTypes.h"
#include "WW3CapturableActor.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/** Physical world actor for neutral capturable Battle structures (Oil Derrick, Quarry, Mine, Power Plant, Field Hospital). */
UCLASS()
class WW3RTSUNITS_API AWW3CapturableActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3CapturableActor();

    void InitSite(EWW3CapturableKind InKind, int32 InSiteId, UStaticMesh* StructureMesh, UStaticMesh* RingMesh, UMaterialInterface* BaseMat);
    void UpdateVisualOwner(int32 NewOwnerTeam, const FLinearColor& OwnerColor, float CaptureProgress01);
    void SetOwnerNationCode(const FString& InNationCode);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Capturable") EWW3CapturableKind Kind = EWW3CapturableKind::OilDerrick;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Capturable") int32 SiteId = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Capturable") int32 OwnerTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Capturable") FString OwnerNationCode;

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> StructureMeshComp;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlagBannerComp;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CaptureRingComp;

private:
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlagMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> BodyMID;
    bool bUsingWave7FlagMesh = false;
    bool bHasBoundFlagTexture = false;
};
