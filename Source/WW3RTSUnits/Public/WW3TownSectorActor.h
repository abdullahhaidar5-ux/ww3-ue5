#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3CoreTypes.h"
#include "WW3TownSectorActor.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Physical non-ticking (bCanEverTick=false) world actor for a 3-Tier Territorial Town Sector.
 * Visibly progresses from Tier 1 Outpost -> Tier 2 Logistics Town -> Tier 3 Regional Hub
 * with faction-colored flag banners, tiered fortification props, and capture ring feedback.
 */
UCLASS()
class WW3RTSUNITS_API AWW3TownSectorActor : public AActor
{
    GENERATED_BODY()

public:
    AWW3TownSectorActor();

    void InitTown(int32 InTownId, const FString& InDisplayName,
                  UStaticMesh* OutpostMesh, UStaticMesh* TownAdditionMesh, UStaticMesh* FortificationMesh,
                  UStaticMesh* RingMesh, UMaterialInterface* FlagBaseMat, UMaterialInterface* RingBaseMat);

    void SyncTownVisuals(int32 NewOwnerTeam, const FLinearColor& OwnerColor, EWW3TownTier NewTier,
                         float CaptureProgress01, bool bUpgrading, bool bRazed);

    void SetOwnerNationCode(const FString& InNationCode);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Town") int32 TownId = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Town") FString DisplayName;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Town") int32 OwnerTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Town") FString OwnerNationCode;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Town") EWW3TownTier CurrentTier = EWW3TownTier::Outpost;

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CoreOutpostMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Tier2WingMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Tier3FortressMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlagPoleMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlagBannerMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CaptureRingMesh;

private:
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FlagMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;
    bool bUsingWave7FlagMesh = false;
    bool bHasBoundFlagTexture = false;
};
