#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TerritorySubsystem.generated.h"

/** Manages WW3 Battle territory control:
 *  - Neutral capturable buildings (Oil Derrick, Quarry, Mine, Power Plant, Field Hospital)
 *  - Road network & Supply Lines (LG_REACH = 15000 UU from HQ/Depot; craters & hostile units cut roads until cleared)
 *  - Per-team supply area checks, cut-supply income multiplier, ammo refill rates, and Home Defenders morale. */
UCLASS()
class WW3RTSCORE_API UWW3TerritorySubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float SupplyRoadReachUU = 15000.f;      // LG_REACH = 1500 sim px * 10
    static constexpr float BuildingSupplyRadiusUU = 2600.f;
    static constexpr float SupplyTruckRadiusUU = 1800.f;
    static constexpr float RoadHalfWidthUU = 1200.f;         // LG_ROADW = 120 sim px * 10
    static constexpr float FieldHospitalRadiusUU = 2600.f;
    static constexpr float HostileRoadBlockRadiusUU = 2200.f; // Enemy presence within 2200 UU of edge midpoint blocks road edge

    static constexpr float AmmoRefillHQOrSuppliedDepotPerSec = 0.14f;
    static constexpr float AmmoRefillCutDepotPerSec          = 0.055f;
    static constexpr float AmmoRefillBaseAreaPerSec          = 0.08f;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetTerritory();

    // --- Road network & supply sources
    int32 AddRoadNode(const FVector& Location, bool bIsSource = false, int32 OwnerTeam = -1);
    void ConnectRoadNodes(int32 NodeA, int32 NodeB);
    void BuildSymmetricSkirmishRoads(const FVector& Team0Base, const FVector& Team1Base);
    void RegisterSupplySource(int32 TeamId, const FVector& Location, float RadiusUU = BuildingSupplyRadiusUU);
    void RegisterTownSupplyCircles(const TArray<FWW3TownRecord>& Towns, float RadiusScale = 1.f);
    void ClearDynamicSupplySources();

    // --- Hostile road-corridor blocking (interdiction / encirclement)
    void ClearHostileCorridorPresence();
    void RegisterHostileCorridorPresence(int32 UnitTeamId, const FVector& WorldLocation);
    void UpdateEnemyRoadBlocks(const TArray<TPair<int32, FVector>>& HostileUnits);

    void RecomputeSupplyNetwork(int32 NumTeams = 2);

    static constexpr int32 SupplyGridDim = 64;
    static constexpr int32 SupplyGridCells = SupplyGridDim * SupplyGridDim; // 4096
    static constexpr float SupplyWorldMinUU = -24000.f;
    static constexpr float SupplyWorldMaxUU =  24000.f;
    static constexpr float SupplyCellSizeUU = (SupplyWorldMaxUU - SupplyWorldMinUU) / static_cast<float>(SupplyGridDim); // 750 UU

    // --- Queries
    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    bool IsInSupplyArea(int32 TeamId, const FVector& WorldLocation) const;

    /** Fast O(1) 64x64 bitmask supply cell lookup (up to 8 teams). */
    bool IsInSupplyCellFast(int32 TeamId, const FVector& WorldLocation) const;

    /** True if WorldLocation has an unobstructed road connection back to TeamId's HQ supply source (or if no HQ road graph exists). */
    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    bool IsLocationConnectedToHQ(int32 TeamId, const FVector& WorldLocation) const;

    /** Returns 1.0f if supplied / connected to HQ, or CapturableCutMult (0.6f) if severed from supply lines. */
    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    float GetSupplyCutIncomeMult(int32 TeamId, const FVector& Loc) const;

    /** Returns canonical ammo refill rate/sec: 0.14f HQ/Airfield/SuppliedDepot, 0.055f CutDepot, 0.08f base area, 0.f outside. */
    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    float GetAmmoRefillRatePerSec(int32 TeamId, const FVector& Loc, bool bNearHQOrAirfield, bool bNearDepot) const;

    UFUNCTION(BlueprintPure, Category = "WW3|Territory")
    bool IsNearFriendlyHospital(int32 TeamId, const FVector& WorldLocation) const;

    // --- Craters (sever supply lines until Dozer repairs)
    void RegisterCrater(const FVector& Location, float RadiusUU = 340.f);
    bool RepairCraterAt(const FVector& Location, float DeltaProgress);
    const FWW3Crater* FindNearestCraterOnRoad(const FVector& FromLocation, float MaxDistUU = 18000.f) const;

    // --- Capturable structures
    int32 RegisterCapturable(EWW3CapturableKind Kind, const FVector& Location, AActor* SiteActor = nullptr);
    void TickCapturables(float DeltaSeconds, const TArray<TPair<int32, FVector>>& InfantryPositions);
    void SetCapturableDestroyed(int32 Id, bool bDestroyed);
    void DamageCapturable(int32 Id, float Damage);
    bool RepairCapturable(int32 Id, float DeltaHealth);
    void ComputeCapturableEconomy(int32 TeamId, float& OutFundsPerSec, int32& OutBonusPower) const;
    int32 CountCapturablesOwned(int32 TeamId) const;
    const FWW3CapturableRecord* FindNearestUncapturedSite(int32 TeamId, const FVector& FromLocation) const;

    const TArray<FWW3SupplyNode>& GetRoadNodes() const { return RoadNodes; }
    const TArray<FWW3CapturableRecord>& GetCapturables() const { return Capturables; }
    const TArray<FWW3Crater>& GetCraters() const { return Craters; }
    bool IsEdgeCutByCrater(int32 NodeA, int32 NodeB) const;
    bool IsEdgeBlockedByEnemyForTeam(int32 TeamId, int32 NodeA, int32 NodeB) const;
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
    TArray<FSupplyCircle> TownSupplyCircles;
    TArray<TPair<int32, FVector>> HostileCorridorUnits;
    TMap<int32, TArray<int32>> SuppliedNodesByTeam;     // Sorted ascending node IDs for deterministic iteration
    TMap<int32, TArray<int32>> HQConnectedNodesByTeam;  // Sorted ascending node IDs connected from team HQ without crater/enemy cuts
    int32 LastRecomputeNumTeams = 2;

    mutable uint8 TeamSupplyMask[SupplyGridCells] = { 0 };
    mutable bool bSupplyGridDirty = true;
    mutable uint64 LastSupplyGridSignature = 0ULL;

    bool TeamHasHQRoadSource(int32 TeamId) const;
    int32 FindNearestNonEnemySourceRoadNode(int32 TeamId, const FVector& WorldLocation) const;
    void GatherEffectiveTownSupplyCircles(TArray<FSupplyCircle>& OutCircles) const;
    void RebuildSupplyGridIfDirty() const;
    uint64 ComputeSupplyGridSignature() const;
    static int32 ClampSupplyCell(float WorldCoord);
    static float PointToSegmentDist2D(const FVector& P, const FVector& A, const FVector& B);
};
