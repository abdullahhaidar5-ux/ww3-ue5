#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3InfantryAnimInstance.h"
#include "WW3AmbientCivilianSubsystem.generated.h"

class AActor;
class USkeletalMesh;
class USkeletalMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

USTRUCT(BlueprintType)
struct WW3RTSUNITS_API FWW3CivilianDistrictSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") FString DistrictName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") FVector CenterWorld = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") float RadiusUU = 1800.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") FString SettlementTier; // "city", "suburb", "town", "hamlet"
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") float CivilianDensity = 0.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") FString RegionBiome; // "levant", "europe", "easteuro", "eastasia", "desert", "tropical"
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Civilians") TArray<FVector> BuildingCenters;
};

UENUM()
enum class EWW3CivilianState : uint8
{
    Strolling        = 0,
    Pausing          = 1,
    Fleeing          = 2,
    HiddenInBuilding = 3
};

/**
 * Lightweight ambient regional civilian crowd subsystem (60-140 pooled unarmed skeletal actors).
 * - Strolls sidewalks/plazas between district buildings (110-155 cm/s) with market/chat pauses (1.5-4.0s).
 * - Zero weapons, zero combat collision, non-selectable, zero friendly-fire penalty, zero military NavGrid impact.
 * - Realistic combat panic: flees into nearest building door (340-420 cm/s) when NotifyCombatDanger fires,
 *   sheltering until area is quiet for 25s before cautiously emerging again.
 * - Distance-LOD ticked (< 0.3 ms/frame total CPU cost).
 */
UCLASS()
class WW3RTSUNITS_API UWW3AmbientCivilianSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UWW3AmbientCivilianSubsystem, STATGROUP_Tickables); }

    void ClearCivilians();
    void RegisterDistrictsAndSpawn(const TArray<FWW3CivilianDistrictSpec>& Districts);
    void NotifyCombatDanger(const FVector& DangerWorldLoc, float PanicRadiusUU = 2600.f);

    int32 GetTotalCivilianCount() const { return Civilians.Num(); }
    int32 GetVisibleCivilianCount() const;

private:
    struct FWW3AmbientCivilian
    {
        TObjectPtr<USkeletalMeshComponent> SkelComp = nullptr;
        TObjectPtr<UWW3InfantryAnimInstance> AnimInst = nullptr;
        int32 DistrictIdx = 0;
        EWW3CivilianState State = EWW3CivilianState::Strolling;
        FVector WorldPos = FVector::ZeroVector;
        FVector TargetPos = FVector::ZeroVector;
        float CurrentYawDeg = 0.f;
        float StrollSpeedCmS = 132.f;
        float FleeSpeedCmS = 380.f;
        float StateTimer = 0.f;
        float LastDangerTimeSec = -100.f;
        float GroundSampleTimer = 0.f;
        float GroundZ = 0.f;
        float LodCheckAccum = 0.f;
        uint32 Seed = 1;
    };

    bool EnsureAssetsLoaded();
    void EnsureHostActor();
    FVector PickDistrictStrollPoint(const FWW3CivilianDistrictSpec& Dist, FRandomStream& Rng) const;
    FVector PickNearestShelterDoor(const FWW3CivilianDistrictSpec& Dist, const FVector& FromPos) const;
    FLinearColor PickRegionalClothingColor(const FString& RegionBiome, FRandomStream& Rng) const;
    void RefreshLODs();

    UPROPERTY(Transient) TObjectPtr<AActor> CivilianHost = nullptr;
    UPROPERTY(Transient) TObjectPtr<USkeletalMesh> CivilianMeshPrimary = nullptr;
    UPROPERTY(Transient) TObjectPtr<USkeletalMesh> CivilianMeshFallback = nullptr;
    UPROPERTY(Transient) FWW3InfantryAnimSet CivilianAnimSet;
    UPROPERTY(Transient) TArray<TObjectPtr<USkeletalMeshComponent>> OwnedMeshComps;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> OwnedMIDs;

    TArray<FWW3CivilianDistrictSpec> CachedDistricts;
    TArray<FWW3AmbientCivilian> Civilians;

    bool bAssetsAttempted = false;
    bool bAssetsReady = false;
    float LodRefreshTimer = 0.f;
    float WorldClockSec = 0.f;
};
