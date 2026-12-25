#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TerritorySubsystem.generated.h"

/** Manages WW3 Battle territory control:
 *  - Neutral capturable buildings (Oil Derrick, Quarry, Mine, Power Plant, Field Hospital)
 *  - Road network & Supply Lines (LG_REACH = 15000 UU from HQ/Depot; craters cut roads until repaired)
 *  - Per-team supply area checks for ammo refill and Home Defenders morale. */
UCLASS()
class WW3RTSCORE_API UWW3TerritorySubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float SupplyRoadReachUU = 15000.f; // LG_REACH = 1500 sim px * 10
    static constexpr float BuildingSupplyRadiusUU = 2600.f;
    static constexpr float SupplyTruckRadiusUU = 1800.f;
    static constexpr float RoadHalfWidthUU = 1200.f;    // LG_ROADW = 120 sim px * 10
    static constexpr float FieldHospitalRadiusUU = 2600.f;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetTerritory();

    // --- Road network & supply sources
    int32 AddRoadNode(const FVector& Location, bool bIsSource = false, int32 OwnerTeam = -1);
    void ConnectRoadNodes(int32 NodeA, int32 NodeB);
    void BuildSymmetricSkirmishRoads(const FVector& Team0Base, const FVector& Team1Base);
    void RegisterSupplySource(int32 TeamId, const FVector& Location, float RadiusUU = BuildingSupplyRadiusUU);
    void ClearDynamicSupplySources();
    void RecomputeSupplyNetwork(int32 NumTeams = 2);

    // --- Queries
    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    bool IsInSupplyArea(int32 TeamId, const FVector& WorldLocation) const;

    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    bool IsNearFriendlyHospital(int32 TeamId, const FVector& WorldLocation) const;

    // --- Craters (sever supply lines until Dozer repairs)
    void RegisterCrater(const FVector& Location, float RadiusUU = 340.f);
    bool RepairCraterAt(const FVector& Location, float DeltaProgress);
    const FWW3Crater* FindNearestCraterOnRoad(const FVector& FromLocation, float MaxDistUU = 18000.f) const;

    // --- Capturable structures
    int32 RegisterCapturable(EWW3CapturableKind Kind, const FVector& Location, AActor* SiteActor = nullptr);
    void TickCapturables(float DeltaSeconds, const TArray<TPair<int32, FVector>>& InfantryPositions);
    void ComputeCapturableEconomy(int32 TeamId, float& OutFundsPerSec, int32& OutBonusPower) const;
    int32 CountCapturablesOwned(int32 TeamId) const;
    const FWW3CapturableRecord* FindNearestUncapturedSite(int32 TeamId, const FVector& FromLocation) const;

    const TArray<FWW3SupplyNode>& GetRoadNodes() const { return RoadNodes; }
    const TArray<FWW3CapturableRecord>& GetCapturables() const { return Capturables; }
    const TArray<FWW3Crater>& GetCraters() const { return Craters; }
    bool IsEdgeCutByCrater(int32 NodeA, int32 NodeB) const;
    bool IsNodeSuppliedForTeam(int32 TeamId, int32 NodeId) const;

private:
    struct FSupplyCircle
    {
        int32 TeamId = -1;
        FVector Center = FVector::ZeroVector;
        float RadiusSq = 0.f;
    };

    UPROPERTY() TArray<FWW3SupplyNode> RoadNodes;
    UPROPERTY() TArray<FWW3CapturableRecord> Capturables;
    UPROPERTY() TArray<FWW3Crater> Craters;

    TArray<FSupplyCircle> DynamicSupplyCircles;
    TMap<int32, TSet<int32>> SuppliedNodesByTeam;

    static float PointToSegmentDist2D(const FVector& P, const FVector& A, const FVector& B);
};
