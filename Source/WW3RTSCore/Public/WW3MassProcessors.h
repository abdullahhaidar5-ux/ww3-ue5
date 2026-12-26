#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "MassEntityQuery.h"
#include "MassExecutionContext.h"
#include "WW3MassFragments.h"
#include "WW3MapBounds.h"
#include "WW3SpatialHashGrid.h"
#include "WW3LockstepSubsystem.h"

class UWorld;
class UWW3PathfindingSubsystem;
class UWW3MoraleSubsystem;
class UWW3TerritorySubsystem;
class UWW3FogOfWarSubsystem;
struct FWW3MassCombatEvent;
struct FWW3MassArchetypeVisual;

/** Contiguous spatial proxy rebuilt each tick in canonical ascending DeterministicId order. */
struct WW3RTSCORE_API FWW3MassSpatialProxy
{
    FMassEntityHandle Handle;
    uint32 DeterministicId = 0;
    int32 TeamId = 0;
    FWW3FixedVec2 FixedPos;
    int32 Yaw4096 = 0;
    int32 RadiusMm = 550;
    float X = 0.f;
    float Y = 0.f;
    float Z = 0.f;
    float YawDeg = 0.f;
    float RadiusUU = 55.f;
    uint8 bAlive = 1;
    uint8 ArmorClass = 0;
    EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
};

/** Staged combat impact event emitted during Read-Only Phase 3 and resolved deterministically in Phase 4. */
struct WW3RTSCORE_API FWW3PendingDamageEvent
{
    uint32 AttackerDeterministicId = 0;
    uint32 VictimDeterministicId = 0;
    int64 ShotDxMm = 0;
    int64 ShotDyMm = 0;
    float BaseDamage = 0.f;
    float SuppressionImpulse = 0.f;
    float DeterministicRoll = 1.f;
    float AttackerFervorBonus = 0.f;
    uint8 WeaponClass = 0;
    uint8 AttackerVeterancy = 0;
    int32 AttackerTeamId = 0;
    uint8 bIsSplash = 0;
    uint16 SubOrder = 0;
};

/** Per-unit flattened lockstep command applied during Phase 1 chunk iteration. */
struct WW3RTSCORE_API FWW3UnitCommandAssignment
{
    EWW3MassOrderType OrderType = EWW3MassOrderType::Idle;
    FWW3FixedVec2 GoalFixedPos;
    uint32 TargetDeterministicId = 0;
    bool bAppendToQueue = false;
};

/** Kill notification buffered during Phase 4 chunk execution and broadcast after flush. */
struct WW3RTSCORE_API FWW3KillNotification
{
    uint32 VictimId = 0;
    uint32 KillerId = 0;
    int32 VictimTeam = 0;
};

/** Visible alive unit candidate collected during Phase 6 VisualSync for closest-first LOD0 sorting. */
struct WW3RTSCORE_API FWW3MassVisualCandidate
{
    FTransform Transform;
    float CustomData[4] = { 0.f, 0.f, 0.f, 1.f }; // [0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash01, [3]=HP01
    float DistSqToCamera = 0.f;
    uint32 DeterministicId = 0;
    uint8 MeshArchetypeIdx = 0;
    uint8 bSelected = 0;
    uint8 bInDugout = 0;
    float RadiusUU = 55.f;
    FVector WorldPos = FVector::ZeroVector;
    float YawDeg = 0.f;
};

/** Zero-allocation execution context passed to all chunked Mass ECS deterministic simulation phases. */
struct WW3RTSCORE_API FWW3MassSimContext
{
    UWorld* World = nullptr;
    FMassEntityManager* EntityManager = nullptr;
    UWW3LockstepSubsystem* Lockstep = nullptr;
    UWW3PathfindingSubsystem* PathSys = nullptr;
    UWW3MoraleSubsystem* MoraleSys = nullptr;
    UWW3TerritorySubsystem* TerritorySys = nullptr;
    UWW3FogOfWarSubsystem* FoW = nullptr;
    FWW3SpatialHashGrid* SpatialGrid = nullptr;
    const FWW3MapBounds* MapBounds = nullptr;
    const TArray<FWW3MassArchetypeVisual>* VisualArchetypes = nullptr;

    TArray<FWW3MassSpatialProxy>* SpatialProxies = nullptr;
    TMap<uint32, int32>* DeterministicIdToIndex = nullptr;
    TArray<FWW3LockstepCommand>* ScratchCommands = nullptr;
    TMap<uint32, FWW3UnitCommandAssignment>* ScratchCommandLookup = nullptr;
    TArray<FWW3PendingDamageEvent>* ScratchPendingDamage = nullptr;
    TMap<uint32, FIntPoint>* ScratchVictimDamageRanges = nullptr;
    TMap<uint32, uint16>* ScratchAttackerKills = nullptr;
    TArray<FMassEntityHandle>* ScratchDeadHandles = nullptr;
    TArray<uint32>* ScratchDeadDetIds = nullptr;
    TArray<FWW3KillNotification>* ScratchKillNotifications = nullptr;
    TArray<FWW3MassCombatEvent>* CombatEvents = nullptr;
    TArray<FWW3MassVisualCandidate>* ScratchVisualCandidates = nullptr;
    TArray<TPair<uint32, uint64>>* ScratchChecksumEntries = nullptr;

    uint32 TickNum = 0;
    int32 FixedDtMs = 50;
    float FixedDt = 0.05f;
    int32 LocalPlayerTeam = 0;
    bool bHeadlessBenchmarkMode = false;
    int32 AliveTeam0 = 0;
    int32 AliveTeam1 = 0;
};

/** Chunked UE 5.8 Mass ECS deterministic simulation pipeline.
 *  Replaces dead UWW3MassSimProcessor and random-access GetFragmentDataChecked loops with
 *  contiguous FMassEntityQuery::ForEachEntityChunk passes and double-buffered combat resolution. */
class WW3RTSCORE_API FWW3MassProcessorPipeline
{
public:
    static constexpr int64 MacroFlowThresholdMmSq = 25000LL * 25000LL; // 2500 UU: direct LOS < 2500 UU, macro flow >= 2500 UU

    void InitializeQueries(FMassEntityManager& EM);
    void ResetQueries();
    bool IsInitialized() const { return bQueriesInitialized; }

    /** Phase 1: Pop lockstep commands and apply to orders / 8-slot order queues (fixes dugout soft-lock). */
    void ExecuteChunkedCommandPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx);

    /** Phase 2: Chunk-iterate alive entities, sort by DeterministicId, and populate SpatialHashGrid. */
    void ExecuteChunkedSpatialIndexPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx);

    /** Phase 3: Staggered targeting & weapon firing (STRICTLY read-only HP; removes 4500 UU MLRS cap; stages damage). */
    void ExecuteChunkedTargetAndFirePhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx);

    /** Phase 4: Apply staged damage via canonical WW3CombatRules, update morale/kills, defer-destroy dead entities. */
    void ExecuteChunkedDamageMoraleAndDestroyPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx);

    /** Phase 5: Integer millimeter movement (StepTowardMm / ISqrt64), <2500 UU LOS vs >=2500 UU macro flow field, separation & bridges. */
    void ExecuteChunkedMovementPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx);

    /** Phase 6: FoW-culling enemy instances, populating PerInstanceCustomData[4], collecting candidates for closest-first LOD0 sort. */
    void ExecuteChunkedVisualSyncPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx, const FVector& CameraWorldPos);

    /** Chunked deterministic FNV-1a checksum (sorted by DeterministicId for chunk-layout invariance). */
    uint64 ExecuteChunkedChecksum(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx) const;

    // Accessors for chunked selection / FoW vision / snapshot queries used by UWW3MassBattleSubsystem
    FMassEntityQuery& GetSelectionQuery() { return SelectionQuery; }
    FMassEntityQuery& GetVisionQuery() const { return VisionQuery; }
    FMassEntityQuery& GetSnapshotQuery() const { return SnapshotQuery; }

private:
    bool bQueriesInitialized = false;

    FMassEntityQuery CommandQuery;
    FMassEntityQuery SpatialIndexQuery;
    FMassEntityQuery TargetAndFireQuery;
    FMassEntityQuery DamageMoraleQuery;
    FMassEntityQuery KillAwardQuery;
    FMassEntityQuery MovementQuery;
    FMassEntityQuery VisualSyncQuery;
    FMassEntityQuery SelectionQuery;
    mutable FMassEntityQuery ChecksumQuery;
    mutable FMassEntityQuery VisionQuery;
    mutable FMassEntityQuery SnapshotQuery;
};
