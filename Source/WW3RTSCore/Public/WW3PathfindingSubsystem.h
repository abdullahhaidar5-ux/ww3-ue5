#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3PathfindingSubsystem.generated.h"

UENUM(BlueprintType)
enum class EWW3NavDomain : uint8
{
    GroundVehicle = 0,
    Infantry      = 1,
    Naval         = 2,
    Aircraft      = 3
};

struct FWW3BridgeCorridor
{
    FVector2D StartXY = FVector2D::ZeroVector;
    FVector2D EndXY   = FVector2D::ZeroVector;
    float HalfWidthUU = 540.f;
    float DeckZ       = 12.f;
};

struct FWW3NavAgentState
{
    FVector2D Pos      = FVector2D::ZeroVector;
    FVector2D Vel      = FVector2D::ZeroVector;
    float RadiusUU     = 140.f;
    float MassTons     = 10.f;
    int32 TeamId       = 0;
    bool bIsBuilding   = false;
    bool bIsMoving     = false;
};

/** Super-Intelligent Hierarchical RTS Pathfinding Subsystem:
 *  - 256x200 terrain/water/bridge/slope/road/building/crater Navigation Grid
 *  - Domain-aware A* (GroundVehicle, Infantry, Naval, Aircraft) with corner-cutting prevention
 *  - Supercover LOS string-pulling & bridge-entry alignment
 *  - Cached O(1) shared Dijkstra Flow Fields for large formations & 500v500 Mass Battles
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

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Builds / rebuilds the terrain, water, slope, bridge & road navgrid by tracing world geometry. */
    void BuildNavigationGridFromWorld(bool bMapHasWater = true);

    /** Registers a bridge corridor so vehicles align cleanly onto the deck and stay inside guardrails. */
    void RegisterBridgeCorridor(const FVector2D& StartXY, const FVector2D& EndXY, float HalfWidthUU, float DeckZ);

    /** Dynamically stamps or removes a solid building obstacle on the navgrid (invalidates cached flow fields). */
    void SetBuildingObstacle(const FVector& WorldLoc, float RadiusUU, bool bBlocked);

    /** Dynamically stamps rough-terrain artillery crater penalty. */
    void StampCraterPenalty(const FVector& WorldLoc, float RadiusUU);

    /** Clears all dynamic obstacles & cached flow fields (called on match reset). */
    void ResetNavigation();

    /** Computes a smooth, string-pulled, bridge-aware path from Start to Goal. Returns true if reachable. */
    bool FindPath(const FVector& StartWorld, const FVector& GoalWorld, EWW3NavDomain Domain,
                  TArray<FVector>& OutWaypoints, int32 FriendlyTeamForThreat = -1, bool bAvoidThreat = false) const;

    /** Samples the shared cached Dijkstra Flow Field toward GoalWorld in O(1) (builds & caches on first query). */
    FVector2D SampleFlowFieldDirection(const FVector& FromWorld, const FVector& GoalWorld, EWW3NavDomain Domain);

    /** Predictive RVO2 velocity-obstacle + mass-weighted non-penetration + bridge guardrail containment. */
    FVector2D ComputeIntelligentSteering(
        const FWW3NavAgentState& Self,
        const FVector2D& PreferredVel,
        float MaxSpeedUU,
        EWW3NavDomain Domain,
        const TArray<FWW3NavAgentState>& Neighbors,
        FVector2D& OutHardPush) const;

    /** Returns true if a world point is safely traversable for the given domain. */
    bool IsTraversable(const FVector& WorldLoc, EWW3NavDomain Domain) const;

    /** Finds the nearest traversable point to TargetWorld for the given domain (prevents impossible water/cliff orders). */
    FVector ClampToNearestTraversable(const FVector& TargetWorld, EWW3NavDomain Domain, int32 MaxSearchRadiusCells = 18) const;

    /** Checks if world XY lies on a bridge deck and returns lateral guardrail clamp if needed. */
    bool ClampPositionToBridgeOrLand(FVector& InOutWorldPos, float AgentRadiusUU, EWW3NavDomain Domain, bool& bOutOnBridge) const;

    /** Returns road speed multiplier (1.18 on paved roads/bridges, 0.78 in craters/steep slopes, 1.0 normal). */
    float GetTerrainSpeedMultiplier(const FVector& WorldLoc, EWW3NavDomain Domain) const;

    /** Returns true if world XY is on a paved road or bridge deck. */
    bool IsOnRoadOrBridge(const FVector& WorldLoc) const;

    /** Fast O(1) bilinear terrain height lookup from the cached NavGrid (zero raycasts per frame). */
    float SampleTerrainHeightZ(const FVector& WorldLoc, bool bIncludeBridge = true) const;

    bool IsGridBuilt() const { return bGridBuilt; }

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
        int32 GoalCellIdx = INDEX_NONE;
        EWW3NavDomain Domain = EWW3NavDomain::GroundVehicle;
        uint32 Generation = 0;
        double LastUsedTime = 0.0;
        TArray<FVector2f> DirGrid; // GridW * GridH unit flow vectors
    };

    struct FAStarHeapNode
    {
        int32 Cell = 0;
        float FScore = 0.f;
        bool operator<(const FAStarHeapNode& Other) const { return FScore < Other.FScore; }
    };

    TArray<FNavCell> Cells;
    TArray<FWW3BridgeCorridor> Bridges;
    TArray<FCachedFlowField> FlowCache;
    bool bGridBuilt = false;
    uint32 NavGeneration = 1;

    // Preallocated zero-churn scratch buffers for A* & Dijkstra Flow Fields
    mutable TArray<float> ScratchGScore;
    mutable TArray<int32> ScratchCameFrom;
    mutable TArray<uint32> ScratchVisitStamp;
    mutable TArray<uint32> ScratchClosedStamp;
    mutable uint32 AStarSearchStamp = 1;
    mutable TArray<FAStarHeapNode> ScratchOpenHeap;
    mutable TArray<float> ScratchFlowDist;

    FORCEINLINE int32 CellIdx(int32 GX, int32 GY) const { return GY * GridW + GX; }
    FORCEINLINE bool InBounds(int32 GX, int32 GY) const { return GX >= 0 && GX < GridW && GY >= 0 && GY < GridH; }
    void WorldToCell(const FVector& W, int32& OutGX, int32& OutGY) const;
    FVector CellToWorld(int32 GX, int32 GY) const;
    bool FindBridgeCorridorAt(const FVector2D& Pos, FVector2D& OutAxisDir, float& OutHalfWidth) const;

    bool IsCellPassable(int32 GX, int32 GY, EWW3NavDomain Domain) const;
    float GetCellTraversalCost(int32 GX, int32 GY, EWW3NavDomain Domain, int32 ThreatTeam, bool bAvoidThreat) const;
    bool HasClearGridLineOfSight(int32 X0, int32 Y0, int32 X1, int32 Y1, EWW3NavDomain Domain) const;
    void BuildFlowField(int32 GoalGX, int32 GoalGY, EWW3NavDomain Domain, FCachedFlowField& OutField) const;
};
