#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3MapBounds.h"
#include "WW3PathfindingSubsystem.generated.h"

class UWW3AISubsystem;

UENUM(BlueprintType)
enum class EWW3NavDomain : uint8
{
    GroundVehicle = 0,
    Infantry      = 1,
    Naval         = 2,
    Aircraft      = 3
};

struct WW3RTSCORE_API FWW3NavAgentState
{
    FVector2D Pos      = FVector2D::ZeroVector;
    FVector2D Vel      = FVector2D::ZeroVector;
    float RadiusUU     = 140.f;
    float MassTons     = 10.f;
    int32 TeamId       = 0;
    bool bIsBuilding   = false;
    bool bIsMoving     = false;
};

struct WW3RTSCORE_API FWW3FlowFieldQueryResult
{
    FVector2D Direction = FVector2D::ZeroVector;
    bool bFromCachedField = false; // false = direct fallback while macro field is deferred by per-tick budget
};

/** Super-Intelligent Hierarchical RTS Pathfinding Subsystem:
 *  - 256x200 terrain/water/bridge/slope/road/building/crater Navigation Grid
 *  - Domain-aware A* (GroundVehicle, Infantry, Naval, Aircraft) with corner-cutting prevention
 *  - Supercover LOS string-pulling & bridge-entry alignment
 *  - 64-slot 8x8 macro-sector Dijkstra Flow Fields with deterministic tick LRU & per-tick rebuild budget
 *  - Predictive RVO velocity-obstacle avoidance, mass-weighted non-penetration & bridge guardrail clamping. */
UCLASS()
class WW3RTSCORE_API UWW3PathfindingSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 GridW = 256;
    static constexpr int32 GridH = 200;
    static constexpr float MinX = -22400.f;
    static constexpr float MaxX =  22400.f;
    static constexpr float MinY = -16000.f;
    static constexpr float MaxY =  16000.f;
    static constexpr float CellSizeX = (MaxX - MinX) / GridW; // 175 UU
    static constexpr float CellSizeY = (MaxY - MinY) / GridH; // 160 UU
    static constexpr int32 MaxFlowCacheEntries = 64;
    static constexpr int32 MaxFlowFieldRebuildsPerTick = 2;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Configures dynamic map bounds & canonical bridge corridors from FWW3MapBounds. */
    void ConfigureBounds(const FWW3MapBounds& InBounds);

    /** Loads a pre-baked binary navgrid from Content/NavGrids/<MapId>.ww3nav if present (avoids startup traces). */
    bool LoadBakedNavGrid(const FString& MapId);

    /** Builds / rebuilds the terrain, water, slope, bridge & road navgrid by tracing world geometry. */
    void BuildNavigationGridFromWorld(bool bMapHasWater = true);

    /** Registers a bridge corridor so vehicles align cleanly onto the deck and stay inside guardrails. */
    void RegisterBridgeCorridor(const FVector2D& StartXY, const FVector2D& EndXY, float HalfWidthUU, float DeckZ);

    /** Dynamically stamps or removes a solid building obstacle on the navgrid (invalidates cached flow fields). */
    void SetBuildingObstacle(const FVector& WorldLoc, float RadiusUU, bool bBlocked);

    /** Dynamically stamps or removes an oriented box (OBB) building obstacle on the navgrid. */
    void SetBuildingObstacleOBB(const FVector& CenterWorld, const FVector& HalfExtentsUU, float YawDeg, bool bBlocked);

    /** Registers a static oriented 2D building obstacle box to be stamped cleanly into the NavGrid during StampWorldStaticObstaclesPass (preserves streets/alleys). */
    void RegisterStaticObstacleBox(const FVector& CenterWorld, const FVector2D& HalfExtentsXY, float YawDeg);

    /** Clears all explicitly registered static obstacle boxes (and removes their stamps if currently applied). */
    void ClearRegisteredStaticObstacles();

    /** Scans world static/movable town, capturable, cover, and large prop actors and stamps their obstacles onto the navgrid. */
    void StampWorldStaticObstaclesPass();

    /** Returns the monotonic navigation grid generation counter (bumped on obstacle/crater/grid mutations). */
    uint32 GetNavGeneration() const { return NavGeneration; }

    /** Dynamically stamps rough-terrain artillery crater penalty. */
    void StampCraterPenalty(const FVector& WorldLoc, float RadiusUU);

    /** Clears crater penalty when repaired by a Construction Vehicle / Dozer. */
    void ClearCraterPenalty(const FVector& WorldPos, float RadiusUU);

    /** Temporarily inflates cell traversal penalty around a congested choke/bridge (decayed smoothly over time). */
    void StampTemporaryCongestion(const FVector& WorldPos, float RadiusUU, float PenaltyCost = 3.5f);

    /** Smoothly decays temporary congestion cell penalties (invoked automatically per deterministic tick). */
    void DecayTemporaryCongestion(float DeltaSeconds);

    /** Returns the active bridge corridor descriptors (dynamically scanned from world actors or map config). */
    const TArray<FWW3BridgeCorridor>& GetBridgeCorridors() const { return Bridges; }

    /** Clears all dynamic obstacles & cached flow fields (called on match reset). */
    void ResetNavigation();

    /** Clears only the flow-field cache and telemetry counters (preserves baked/built NavGrid). */
    void ResetFlowFieldCache();

    /** Computes a smooth, clearance-aware, string-pulled, bridge-aware path from Start to Goal. Returns true if reachable. */
    bool FindPath(const FVector& StartWorld, const FVector& GoalWorld, EWW3NavDomain Domain,
                  TArray<FVector>& OutWaypoints, int32 FriendlyTeamForThreat = -1, bool bAvoidThreat = false,
                  float AgentRadiusUU = 0.f) const;

    /** Finds the nearest traversable point to TargetWorld on StartWorld's connected reachability island with adequate clearance. */
    FVector ClampToNearestTraversableForStart(const FVector& StartWorld, const FVector& TargetWorld, EWW3NavDomain Domain, float AgentRadiusUU = 0.f) const;

    /** Samples radial perimeter points around a building and picks the closest reachable point on FromWorld's island. */
    FVector FindNearestBuildingPerimeterPoint(const FVector& FromWorld, const FVector& BuildingCenter, float BuildingRadiusUU, EWW3NavDomain Domain, float AgentRadiusUU = 140.f) const;

    /** Clearance-aware supercover segment traversability test (prevents diagonal corner clipping). */
    bool IsSegmentTraversable(const FVector& StartWorld, const FVector& EndWorld, EWW3NavDomain Domain, float AgentRadiusUU = 0.f) const;

    /** Samples smooth static obstacle repulsion vector pointing away from adjacent blocked or tight-clearance cells. */
    FVector2D SampleObstacleRepulsion(const FVector2D& PosXY, EWW3NavDomain Domain, float AgentRadiusUU = 140.f) const;

    /** Resets per-tick flow-field rebuild budget for CurrentSimTick. */
    void AdvanceFlowFieldBudget(uint32 CurrentSimTick, int32 MaxRebuildsThisTick = MaxFlowFieldRebuildsPerTick);

    /** Samples the 64-slot 8x8 macro-sector Dijkstra Flow Field with deterministic tick LRU & rebuild budget. */
    FWW3FlowFieldQueryResult SampleMacroFlowField(const FWW3FixedVec2& UnitPos, const FWW3FixedVec2& GoalPos, uint8 Domain, uint32 CurrentSimTick);

    /** Samples the shared cached Dijkstra Flow Field toward GoalWorld in O(1) (delegates to budgeted macro cache). */
    FVector2D SampleFlowFieldDirection(const FVector& FromWorld, const FVector& GoalWorld, EWW3NavDomain Domain);

    /** Predictive RVO2 velocity-obstacle + mass-weighted non-penetration + bridge guardrail containment. */
    FVector2D ComputeIntelligentSteering(
        const FWW3NavAgentState& Self,
        const FVector2D& PreferredVel,
        float MaxSpeedUU,
        EWW3NavDomain Domain,
        const TArray<FWW3NavAgentState>& Neighbors,
        FVector2D& OutHardPush) const;

    /** Zero-allocation TArrayView steering variant (CONTRACTS.md 4.3). */
    FVector2D ComputeSteeringZeroAlloc(
        const FWW3NavAgentState& Self,
        TArrayView<const FWW3NavAgentState> Neighbors,
        const FVector2D& DesiredDir) const;

    /** Returns true if a world point is safely traversable for the given domain. */
    bool IsTraversable(const FVector& WorldLoc, EWW3NavDomain Domain) const;

    /** Finds the nearest traversable point to TargetWorld for the given domain (prevents impossible water/cliff orders). */
    FVector ClampToNearestTraversable(const FVector& TargetWorld, EWW3NavDomain Domain, int32 MaxSearchRadiusCells = 18) const;

    /** Checks if world XY lies on a bridge deck and returns lateral guardrail clamp if needed. */
    bool ClampPositionToBridgeOrLand(FVector& InOutWorldPos, float AgentRadiusUU, EWW3NavDomain Domain, bool& bOutOnBridge) const;

    /** Returns road speed multiplier (1.18 on paved roads/bridges, 0.68 in craters, 1.0 normal). */
    float GetTerrainSpeedMultiplier(const FVector& WorldLoc, EWW3NavDomain Domain) const;

    /** Returns true if world XY is on a paved road or bridge deck. */
    bool IsOnRoadOrBridge(const FVector& WorldLoc) const;

    /** Fast O(1) bilinear terrain height lookup from the cached NavGrid (zero raycasts per frame). */
    float SampleTerrainHeightZ(const FVector& WorldLoc, bool bIncludeBridge = true) const;

    /** Fast O(1) bilinear terrain height + finite-difference surface normal (zero raycasts). */
    bool SampleTerrainHeightAndNormal(float WorldX, float WorldY, float& OutZ, FVector& OutNormal) const;

    bool IsGridBuilt() const { return bGridBuilt; }

    /** Flow-field cache telemetry for stress benchmarks & profiling. */
    float GetFlowCacheHitRate() const
    {
        const uint64 Total = FlowCacheHits + FlowCacheMisses;
        return (Total > 0ULL) ? static_cast<float>(static_cast<double>(FlowCacheHits) / static_cast<double>(Total)) : 1.0f;
    }
    uint64 GetFlowCacheHits() const { return FlowCacheHits; }
    uint64 GetFlowCacheMisses() const { return FlowCacheMisses; }
    uint64 GetFlowCacheBudgetDeferrals() const { return FlowCacheBudgetDeferrals; }
    int32 GetCachedFlowFieldCount() const { return FlowCache.Num(); }

private:
    struct FNavCell
    {
        float HeightZ     = 0.f;
        float SlopeDeg    = 0.f;
        uint8 Flags       = 0; // bit0=Water, bit1=Bridge, bit2=Road, bit3=BuildingBlocked, bit4=Crater
        uint8 ObstacleRef = 0; // reference count for overlapping building footprints
    };

    static constexpr uint8 FLAG_WATER    = 1 << 0;
    static constexpr uint8 FLAG_BRIDGE   = 1 << 1;
    static constexpr uint8 FLAG_ROAD     = 1 << 2;
    static constexpr uint8 FLAG_BLOCKED  = 1 << 3;
    static constexpr uint8 FLAG_CRATER   = 1 << 4;

    struct FCachedFlowField
    {
        int32 GoalMacroKey = INDEX_NONE; // (GoalIsland << 16) | (QuantGY << 8) | QuantGX (2-cell / ~350 UU resolution)
        int32 SeedGX = -1;
        int32 SeedGY = -1;
        EWW3NavDomain Domain = EWW3NavDomain::GroundVehicle;
        uint32 Generation = 0;
        uint32 LastUsedSimTick = 0;
        TArray<FVector2f> DirGrid; // GridW * GridH smooth gradient flow vectors
    };

    struct FAStarHeapNode
    {
        int32 Cell = 0;
        float FScore = 0.f;
        bool operator<(const FAStarHeapNode& Other) const { return FScore < Other.FScore; }
    };

    TArray<FNavCell> Cells;
    TArray<float> CongestionPenalty; // Parallel to Cells (preserves FNavCell binary size for baked .ww3nav files)
    TArray<int32> ActiveCongestionCells;
    TArray<uint8> GroundClearance;   // Parallel 2-pass Chebyshev clearance field (cell units)
    TArray<uint8> InfantryClearance;
    TArray<uint8> NavalClearance;
    TArray<uint16> GroundIslandId;   // Parallel connected-component reachability island IDs (0 = impassable)
    TArray<uint16> InfantryIslandId;
    TArray<uint16> NavalIslandId;
    struct FRegisteredStaticObstacleBox
    {
        FVector CenterWorld = FVector::ZeroVector;
        FVector2D HalfExtentsXY = FVector2D::ZeroVector;
        float YawDeg = 0.f;
        bool bStamped = false;
    };

    TSet<TWeakObjectPtr<AActor>> StampedStaticObstacleActors;
    TArray<FRegisteredStaticObstacleBox> RegisteredStaticObstacles;
    TArray<FWW3BridgeCorridor> Bridges;
    TArray<FCachedFlowField> FlowCache;
    bool bGridBuilt = false;
    uint32 NavGeneration = 1;
    uint32 LastCongestionInvalidateTick = 0;
    bool bCongestionDirty = false;
    bool bHadActiveCongestion = false;

    // Dynamic world bounds (defaulting to legacy static extents for full backward compatibility)
    float BoundsMinX = MinX;
    float BoundsMaxX = MaxX;
    float BoundsMinY = MinY;
    float BoundsMaxY = MaxY;
    float DynCellSizeX = CellSizeX;
    float DynCellSizeY = CellSizeY;

    // Deterministic flow-field budget & telemetry state
    uint32 LastBudgetTick = TNumericLimits<uint32>::Max();
    int32 RebuildsUsedThisTick = 0;
    int32 ActiveMaxRebuildsPerTick = MaxFlowFieldRebuildsPerTick;
    uint32 FallbackMonotonicTick = 0;
    uint64 FlowCacheHits = 0;
    uint64 FlowCacheMisses = 0;
    uint64 FlowCacheBudgetDeferrals = 0;

    // Preallocated zero-churn scratch buffers for A* & Dijkstra Flow Fields
    mutable TArray<float> ScratchGScore;
    mutable TArray<int32> ScratchCameFrom;
    mutable TArray<uint32> ScratchVisitStamp;
    mutable TArray<uint32> ScratchClosedStamp;
    mutable uint32 AStarSearchStamp = 1;
    mutable TArray<FAStarHeapNode> ScratchOpenHeap;
    mutable TArray<float> ScratchFlowDist;
    mutable TArray<int32> ScratchIslandQueue;

    FORCEINLINE int32 CellIdx(int32 GX, int32 GY) const { return GY * GridW + GX; }
    FORCEINLINE bool InBounds(int32 GX, int32 GY) const { return GX >= 0 && GX < GridW && GY >= 0 && GY < GridH; }
    void WorldToCell(const FVector& W, int32& OutGX, int32& OutGY) const;
    FVector CellToWorld(int32 GX, int32 GY) const;
    bool FindBridgeCorridorAt(const FVector2D& Pos, FVector2D& OutAxisDir, float& OutHalfWidth) const;

    void RebuildClearanceAndIslands();
    void BuildDomainClearanceAndIslands(EWW3NavDomain Domain, TArray<uint8>& OutClearance, TArray<uint16>& OutIslands);
    uint8 GetCellClearance(int32 GX, int32 GY, EWW3NavDomain Domain) const;
    uint16 GetCellIslandId(int32 GX, int32 GY, EWW3NavDomain Domain) const;
    bool FindNearestPassableCell(int32 CenterGX, int32 CenterGY, EWW3NavDomain Domain, int32 MaxRadiusCells, int32& OutGX, int32& OutGY) const;
    void SetBuildingObstacleOBBInternal(const FVector& CenterWorld, const FVector& HalfExtentsUU, float YawDeg, bool bBlocked, bool bSkipBridgeCells, bool bRefreshDerived, float PaddingUU = 45.f);

    bool IsCellPassable(int32 GX, int32 GY, EWW3NavDomain Domain) const;
    float GetCellTraversalCost(int32 GX, int32 GY, EWW3NavDomain Domain, int32 ThreatTeam, bool bAvoidThreat, const UWW3AISubsystem* CachedAI = nullptr, float AgentRadiusUU = 0.f) const;
    bool HasClearGridLineOfSight(int32 X0, int32 Y0, int32 X1, int32 Y1, EWW3NavDomain Domain, float AgentRadiusUU = 0.f, bool bRejectCostlyTerrain = false) const;
    bool CanTakeDirectCostFreeShortcut(int32 SX, int32 SY, int32 GX, int32 GY, EWW3NavDomain Domain, float AgentRadiusUU) const;
    void BuildFlowField(int32 GoalGX, int32 GoalGY, int32 GoalMacroKey, EWW3NavDomain Domain, uint32 CurrentSimTick, FCachedFlowField& OutField) const;
    FVector2D ComputeSteeringInternal(
        const FWW3NavAgentState& Self,
        const FVector2D& PreferredVel,
        float MaxSpeedUU,
        EWW3NavDomain Domain,
        TArrayView<const FWW3NavAgentState> Neighbors,
        FVector2D& OutHardPush) const;
};
