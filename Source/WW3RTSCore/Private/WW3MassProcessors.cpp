#include "WW3MassProcessors.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3SimMath.h"
#include "WW3CombatRules.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "MassEntityManager.h"
#include "MassCommandBuffer.h"

namespace
{
    FWW3FixedVec2 ResolveTeamRoutAnchorMm(
        int32 TeamId,
        const FWW3FixedVec2& UnitPos,
        const UWW3TerritorySubsystem* TerritorySys,
        const TArray<FWW3ExternalCombatTarget>* ExtTargets,
        int64 MinXmm,
        int64 MaxXmm,
        int64 MinYmm,
        int64 MaxYmm)
    {
        int64 BestDistSq = TNumericLimits<int64>::Max();
        bool bFound = false;
        FWW3FixedVec2 BestAnchor;

        if (TerritorySys)
        {
            const TArray<FWW3SupplyNode>& Nodes = TerritorySys->GetRoadNodes();
            for (const FWW3SupplyNode& Node : Nodes)
            {
                if (Node.bIsSupplySource && Node.OwnerTeam == TeamId)
                {
                    const FWW3FixedVec2 NodeFixed = FWW3FixedVec2::FromWorld(Node.Location);
                    const int64 D2 = UnitPos.DistSqMm(NodeFixed);
                    if (!bFound || D2 < BestDistSq)
                    {
                        BestDistSq = D2;
                        BestAnchor = NodeFixed;
                        bFound = true;
                    }
                }
            }
        }

        if (!bFound && ExtTargets)
        {
            for (const FWW3ExternalCombatTarget& Ext : *ExtTargets)
            {
                if (Ext.ProxyId != 0 && Ext.TeamId == TeamId && Ext.HP > 0.f)
                {
                    const FWW3FixedVec2 ExtFixed = FWW3FixedVec2::FromWorld(Ext.WorldPos);
                    const int64 D2 = UnitPos.DistSqMm(ExtFixed);
                    if (!bFound || D2 < BestDistSq)
                    {
                        BestDistSq = D2;
                        BestAnchor = ExtFixed;
                        bFound = true;
                    }
                }
            }
        }

        if (!bFound)
        {
            const int64 SpanXmm = FMath::Max<int64>(1000LL, MaxXmm - MinXmm);
            const int64 CenterYmm = (MinYmm + MaxYmm) / 2LL;
            const int64 AnchorXmm = (TeamId == 0) ? (MinXmm + SpanXmm / 6LL) : (MaxXmm - SpanXmm / 6LL);
            const int64 AnchorYmm = CenterYmm + ((UnitPos.Ymm - CenterYmm) * 4LL) / 10LL;
            BestAnchor = FWW3FixedVec2(
                FMath::Clamp<int64>(AnchorXmm, MinXmm, MaxXmm),
                FMath::Clamp<int64>(AnchorYmm, MinYmm, MaxYmm));
        }
        return BestAnchor;
    }

    struct FMassNearGoalProgress
    {
        FWW3FixedVec2 GoalSnapshot;
        int64 BestDistSqMm = TNumericLimits<int64>::Max();
        uint16 LowProgressTicks = 0;
    };

    struct FMassPipelineProgressState
    {
        uint32 LastTickNum = 0;
        TMap<uint32, FMassNearGoalProgress> ByDetId;
    };

    TMap<const FWW3MassProcessorPipeline*, FMassPipelineProgressState>& GetMassProgressStore()
    {
        static TMap<const FWW3MassProcessorPipeline*, FMassPipelineProgressState> Store;
        return Store;
    }

    void ClearMassProgressForPipeline(const FWW3MassProcessorPipeline* Pipe)
    {
        if (Pipe)
        {
            GetMassProgressStore().Remove(Pipe);
        }
    }

    int64 GetFormationSpacingUUForClass(EWW3MassUnitClass UnitClass)
    {
        switch (UnitClass)
        {
        case EWW3MassUnitClass::HeavyArmor:
        case EWW3MassUnitClass::Artillery:
            return 560LL;
        case EWW3MassUnitClass::LightVehicle:
            return 420LL;
        case EWW3MassUnitClass::Aircraft:
            return 380LL;
        case EWW3MassUnitClass::Infantry:
        default:
            return 220LL;
        }
    }

    float GetAgentNavRadiusForClass(EWW3MassUnitClass UnitClass, float FragmentRadiusUU)
    {
        const float ClassDefault = (UnitClass == EWW3MassUnitClass::HeavyArmor || UnitClass == EWW3MassUnitClass::Artillery)
            ? 260.f
            : (UnitClass == EWW3MassUnitClass::LightVehicle ? 190.f : 90.f);
        return FMath::Max(FragmentRadiusUU, ClassDefault);
    }
}

void FWW3MassProcessorPipeline::InitializeQueries(FMassEntityManager& EM)
{
    if (bQueriesInitialized)
    {
        return;
    }
    ClearMassProgressForPipeline(this);

    const TSharedRef<FMassEntityManager> SharedEM = EM.AsShared();

    // Phase 1: Command ingestion
    CommandQuery.Clear();
    CommandQuery.Initialize(SharedEM);
    CommandQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    CommandQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    CommandQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    CommandQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadWrite);
    CommandQuery.AddRequirement<FWW3OrderFragment>(EMassFragmentAccess::ReadWrite);
    CommandQuery.AddRequirement<FWW3OrderQueueFragment>(EMassFragmentAccess::ReadWrite);
    CommandQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    CommandQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 2: Spatial index rebuild
    SpatialIndexQuery.Clear();
    SpatialIndexQuery.Initialize(SharedEM);
    SpatialIndexQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    SpatialIndexQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    SpatialIndexQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    SpatialIndexQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    SpatialIndexQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    SpatialIndexQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 3: Target & Fire (STRICTLY ReadOnly FWW3HealthFragment -> zero in-place HP mutation)
    TargetAndFireQuery.Clear();
    TargetAndFireQuery.Initialize(SharedEM);
    TargetAndFireQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    TargetAndFireQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    TargetAndFireQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    TargetAndFireQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadOnly);
    TargetAndFireQuery.AddRequirement<FWW3OrderFragment>(EMassFragmentAccess::ReadOnly);
    TargetAndFireQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadWrite);
    TargetAndFireQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadWrite);
    TargetAndFireQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    TargetAndFireQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 4a: Damage, morale, supply, and deferred destruction
    DamageMoraleQuery.Clear();
    DamageMoraleQuery.Initialize(SharedEM);
    DamageMoraleQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    DamageMoraleQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    DamageMoraleQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadWrite);
    DamageMoraleQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadWrite);
    DamageMoraleQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadWrite);
    DamageMoraleQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    DamageMoraleQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 4b: Kill credit & veterancy promotion (runs only when kills occurred)
    KillAwardQuery.Clear();
    KillAwardQuery.Initialize(SharedEM);
    KillAwardQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    KillAwardQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadWrite);
    KillAwardQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadWrite);
    KillAwardQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    KillAwardQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 5: Deterministic millimeter movement & steering
    MovementQuery.Clear();
    MovementQuery.Initialize(SharedEM);
    MovementQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    MovementQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    MovementQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadOnly);
    MovementQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    MovementQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadWrite);
    MovementQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadWrite);
    MovementQuery.AddRequirement<FWW3OrderFragment>(EMassFragmentAccess::ReadWrite);
    MovementQuery.AddRequirement<FWW3OrderQueueFragment>(EMassFragmentAccess::ReadWrite);
    MovementQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    MovementQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Phase 6: Visual sync & FoW culling
    VisualSyncQuery.Clear();
    VisualSyncQuery.Initialize(SharedEM);
    VisualSyncQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    VisualSyncQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    VisualSyncQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadOnly);
    VisualSyncQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    VisualSyncQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadWrite);
    VisualSyncQuery.AddRequirement<FWW3RenderLODFragment>(EMassFragmentAccess::ReadWrite);
    VisualSyncQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    VisualSyncQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Selection helper query
    SelectionQuery.Clear();
    SelectionQuery.Initialize(SharedEM);
    SelectionQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    SelectionQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    SelectionQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    SelectionQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadWrite);
    SelectionQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    SelectionQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Checksum query
    ChecksumQuery.Clear();
    ChecksumQuery.Initialize(SharedEM);
    ChecksumQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddRequirement<FWW3OrderFragment>(EMassFragmentAccess::ReadOnly);
    ChecksumQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    ChecksumQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Vision stamping query
    VisionQuery.Clear();
    VisionQuery.Initialize(SharedEM);
    VisionQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    VisionQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    VisionQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    VisionQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    VisionQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    VisionQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    // Render snapshot query
    SnapshotQuery.Clear();
    SnapshotQuery.Initialize(SharedEM);
    SnapshotQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadOnly);
    SnapshotQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
    SnapshotQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

    bQueriesInitialized = true;
}

void FWW3MassProcessorPipeline::ResetQueries()
{
    ClearMassProgressForPipeline(this);
    CommandQuery.Clear();
    SpatialIndexQuery.Clear();
    TargetAndFireQuery.Clear();
    DamageMoraleQuery.Clear();
    KillAwardQuery.Clear();
    MovementQuery.Clear();
    VisualSyncQuery.Clear();
    SelectionQuery.Clear();
    ChecksumQuery.Clear();
    VisionQuery.Clear();
    SnapshotQuery.Clear();
    bQueriesInitialized = false;
}

// ============================================================================
// Phase 1: Command Ingestion
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedCommandPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx)
{
    if (!bQueriesInitialized || !SimCtx.Lockstep || !SimCtx.ScratchCommands || !SimCtx.ScratchCommandLookup)
    {
        return;
    }

    SimCtx.ScratchCommands->Reset();
    SimCtx.Lockstep->PopCommandsForTick(SimCtx.TickNum, *SimCtx.ScratchCommands);
    if (SimCtx.ScratchCommands->IsEmpty())
    {
        return;
    }

    // Gather commanded units' current positions & classes (keyed by DeterministicId -> chunk-layout invariant)
    struct FMassCmdUnitInfo
    {
        FWW3FixedVec2 FixedPos;
        EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
        float RadiusUU = 90.f;
    };
    TSet<uint32> NeededIds;
    for (const FWW3LockstepCommand& Cmd : *SimCtx.ScratchCommands)
    {
        for (uint32 DetId : Cmd.UnitIds)
        {
            NeededIds.Add(DetId);
        }
    }

    TMap<uint32, FMassCmdUnitInfo> UnitInfoById;
    UnitInfoById.Reserve(NeededIds.Num());
    CommandQuery.ForEachEntityChunk(ExecCtx, [&NeededIds, &UnitInfoById](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;
            const uint32 DetId = Ids[i].DeterministicId;
            if (NeededIds.Contains(DetId))
            {
                FMassCmdUnitInfo Info;
                Info.FixedPos = Xfs[i].FixedPos;
                Info.UnitClass = Ids[i].UnitClass;
                Info.RadiusUU = Xfs[i].RadiusUU;
                UnitInfoById.Add(DetId, Info);
            }
        }
    });

    UWW3PathfindingSubsystem* PathSys = (SimCtx.PathSys && SimCtx.PathSys->IsGridBuilt()) ? SimCtx.PathSys : nullptr;
    FMassPipelineProgressState& ProgState = GetMassProgressStore().FindOrAdd(this);

    SimCtx.ScratchCommandLookup->Reset();
    for (const FWW3LockstepCommand& Cmd : *SimCtx.ScratchCommands)
    {
        const int32 N = Cmd.UnitIds.Num();
        if (N <= 0) continue;

        // Deterministic group centroid & class-appropriate formation spacing (Infantry 220, LightVeh 420, Heavy/Arty 560)
        int64 SumXmm = 0;
        int64 SumYmm = 0;
        int32 FoundCount = 0;
        int64 GroupSpacingUU = 220LL;
        for (uint32 DetId : Cmd.UnitIds)
        {
            if (const FMassCmdUnitInfo* Info = UnitInfoById.Find(DetId))
            {
                SumXmm += Info->FixedPos.Xmm;
                SumYmm += Info->FixedPos.Ymm;
                ++FoundCount;
                GroupSpacingUU = FMath::Max(GroupSpacingUU, GetFormationSpacingUUForClass(Info->UnitClass));
            }
        }
        const int64 CentroidXmm = (FoundCount > 0) ? (SumXmm / static_cast<int64>(FoundCount)) : Cmd.TargetFixedPos.Xmm;
        const int64 CentroidYmm = (FoundCount > 0) ? (SumYmm / static_cast<int64>(FoundCount)) : Cmd.TargetFixedPos.Ymm;
        const FWW3FixedVec2 CentroidFixed(CentroidXmm, CentroidYmm);

        // Travel-facing basis in 1000-scaled deterministic integer fixed point
        int64 FwdX1000 = 1000LL;
        int64 FwdY1000 = 0LL;
        const int64 TravelDxMm = Cmd.TargetFixedPos.Xmm - CentroidXmm;
        const int64 TravelDyMm = Cmd.TargetFixedPos.Ymm - CentroidYmm;
        const int64 TravelDistMm = FWW3FixedVec2::ISqrt64(TravelDxMm * TravelDxMm + TravelDyMm * TravelDyMm);
        if (TravelDistMm > 100LL)
        {
            FwdX1000 = (TravelDxMm * 1000LL) / TravelDistMm;
            FwdY1000 = (TravelDyMm * 1000LL) / TravelDistMm;
        }
        const int64 RightX1000 = -FwdY1000;
        const int64 RightY1000 =  FwdX1000;

        // Aspect-balanced tactical columns (deterministic integer ISqrt64)
        const int64 WideTarget = FMath::Max<int64>(1LL, (static_cast<int64>(N) * 16LL) / 10LL);
        const int64 RootFloor = FWW3FixedVec2::ISqrt64(WideTarget);
        const int32 RawCols = static_cast<int32>((RootFloor * RootFloor < WideTarget) ? (RootFloor + 1) : RootFloor);
        const int32 Cols = FMath::Clamp(RawCols, 1, FMath::Min(N, 10));
        const int64 SpacingMm = GroupSpacingUU * FWW3FixedVec2::MmPerUU;

        const bool bUseFormationOffset =
            Cmd.OrderType == EWW3MassOrderType::Move ||
            Cmd.OrderType == EWW3MassOrderType::AttackMove ||
            Cmd.OrderType == EWW3MassOrderType::Guard ||
            Cmd.OrderType == EWW3MassOrderType::Retreat ||
            Cmd.OrderType == EWW3MassOrderType::ReverseMove ||
            Cmd.OrderType == EWW3MassOrderType::Patrol ||
            Cmd.OrderType == EWW3MassOrderType::Scatter;

        for (int32 k = 0; k < N; ++k)
        {
            const uint32 DetId = Cmd.UnitIds[k];
            const FMassCmdUnitInfo* Info = UnitInfoById.Find(DetId);
            int64 OffsetXmm = 0;
            int64 OffsetYmm = 0;
            if (bUseFormationOffset && N > 1)
            {
                const int32 Row = k / Cols;
                const int32 Col = k % Cols;
                const int32 RowWidth = FMath::Min(Cols, N - Row * Cols);
                const int64 LatHalfSteps = static_cast<int64>(2 * Col - (RowWidth - 1));
                const int64 DepthSteps = static_cast<int64>(Row);

                OffsetXmm = (RightX1000 * LatHalfSteps * SpacingMm) / 2000LL - (FwdX1000 * DepthSteps * SpacingMm) / 1000LL;
                OffsetYmm = (RightY1000 * LatHalfSteps * SpacingMm) / 2000LL - (FwdY1000 * DepthSteps * SpacingMm) / 1000LL;
            }

            FWW3FixedVec2 SlotFixed(Cmd.TargetFixedPos.Xmm + OffsetXmm, Cmd.TargetFixedPos.Ymm + OffsetYmm);
            if (SimCtx.MapBounds)
            {
                SlotFixed = SimCtx.MapBounds->ClampFixedPos(SlotFixed);
            }

            // Validate & clamp each formation slot onto the unit's connected reachability island
            if (PathSys && bUseFormationOffset)
            {
                const EWW3MassUnitClass UCls = Info ? Info->UnitClass : EWW3MassUnitClass::LightVehicle;
                const EWW3NavDomain UnitDom = (UCls == EWW3MassUnitClass::Aircraft)
                    ? EWW3NavDomain::Aircraft
                    : (UCls == EWW3MassUnitClass::Infantry ? EWW3NavDomain::Infantry : EWW3NavDomain::GroundVehicle);
                if (UnitDom != EWW3NavDomain::Aircraft)
                {
                    const FVector StartWorld = Info ? Info->FixedPos.ToWorld(0.f) : CentroidFixed.ToWorld(0.f);
                    const float AgentRadUU = Info ? GetAgentNavRadiusForClass(Info->UnitClass, Info->RadiusUU) : 140.f;
                    const FVector SafeSlot = PathSys->ClampToNearestTraversableForStart(StartWorld, SlotFixed.ToWorld(0.f), UnitDom, AgentRadUU);
                    SlotFixed = FWW3FixedVec2::FromWorld(SafeSlot);
                    if (SimCtx.MapBounds)
                    {
                        SlotFixed = SimCtx.MapBounds->ClampFixedPos(SlotFixed);
                    }
                }
            }

            ProgState.ByDetId.Remove(DetId);

            FWW3UnitCommandAssignment Assign;
            Assign.OrderType = Cmd.OrderType;
            Assign.TargetDeterministicId = Cmd.TargetUnitId;
            Assign.GoalFixedPos = SlotFixed;
            Assign.bAppendToQueue = Cmd.bAppendToQueue;
            SimCtx.ScratchCommandLookup->Add(DetId, Assign);
        }
    }

    if (SimCtx.ScratchCommandLookup->IsEmpty())
    {
        return;
    }

    const TMap<uint32, FWW3UnitCommandAssignment>& Lookup = *SimCtx.ScratchCommandLookup;
    CommandQuery.ForEachEntityChunk(ExecCtx, [&Lookup](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3FactionFragment>           Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();
        TArrayView<FWW3OrderFragment>             Orders  = ChunkCtx.GetMutableFragmentView<FWW3OrderFragment>();
        TArrayView<FWW3OrderQueueFragment>        Queues  = ChunkCtx.GetMutableFragmentView<FWW3OrderQueueFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;

            const FWW3UnitCommandAssignment* Assign = Lookup.Find(Ids[i].DeterministicId);
            if (!Assign) continue;

            FWW3FactionFragment& Fac = Facs[i];
            FWW3OrderFragment& Order = Orders[i];
            FWW3OrderQueueFragment& Queue = Queues[i];

            if (Assign->OrderType == EWW3MassOrderType::Dugout)
            {
                Fac.bInDugout = 1;
                Fac.CoverLevel = static_cast<uint8>(EWW3CoverLevel::Dugout);
                Order.OrderType = EWW3MassOrderType::Dugout;
                Order.bGoalReached = 1;
                Queue.Clear();
                continue;
            }

            if (Assign->OrderType == EWW3MassOrderType::VacateDugout)
            {
                Fac.bInDugout = 0;
                if (Fac.CoverLevel == static_cast<uint8>(EWW3CoverLevel::Dugout))
                {
                    Fac.CoverLevel = static_cast<uint8>(EWW3CoverLevel::None);
                }
                Order.OrderType = EWW3MassOrderType::Idle;
                Order.bGoalReached = 1;
                Queue.Clear();
                continue;
            }

            // Fix dugout soft-lock: explicit movement/combat relocation orders vacate the dugout cleanly
            const bool bMovementOrder =
                Assign->OrderType == EWW3MassOrderType::Move ||
                Assign->OrderType == EWW3MassOrderType::AttackMove ||
                Assign->OrderType == EWW3MassOrderType::AttackTarget ||
                Assign->OrderType == EWW3MassOrderType::ReverseMove ||
                Assign->OrderType == EWW3MassOrderType::Retreat ||
                Assign->OrderType == EWW3MassOrderType::Patrol ||
                Assign->OrderType == EWW3MassOrderType::Scatter;

            if (Fac.bInDugout && bMovementOrder)
            {
                Fac.bInDugout = 0;
                if (Fac.CoverLevel == static_cast<uint8>(EWW3CoverLevel::Dugout))
                {
                    Fac.CoverLevel = static_cast<uint8>(EWW3CoverLevel::None);
                }
            }

            if (Assign->bAppendToQueue && Order.OrderType != EWW3MassOrderType::Idle && Order.OrderType != EWW3MassOrderType::Dugout && !Order.bGoalReached)
            {
                FWW3QueuedOrder Q;
                Q.OrderType = Assign->OrderType;
                Q.GoalFixedPos = Assign->GoalFixedPos;
                Q.TargetDeterministicId = Assign->TargetDeterministicId;
                Queue.Push(Q);
                continue;
            }

            Queue.Clear();
            Order.OrderType = Assign->OrderType;
            Order.TargetDeterministicId = Assign->TargetDeterministicId;
            Order.GoalFixedPos = Assign->GoalFixedPos;
            Order.GoalWorldPos = Assign->GoalFixedPos.ToWorld(0.f);
            Order.bGoalReached = (Assign->OrderType == EWW3MassOrderType::Idle) ? 1 : 0;
        }
    });
}

// ============================================================================
// Phase 2: Spatial Index Rebuild (Canonical DeterministicId Order)
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedSpatialIndexPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx)
{
    if (!bQueriesInitialized || !SimCtx.SpatialProxies || !SimCtx.DeterministicIdToIndex || !SimCtx.SpatialGrid)
    {
        return;
    }

    TArray<FWW3MassSpatialProxy>& Proxies = *SimCtx.SpatialProxies;
    TMap<uint32, int32>& IdToIdx = *SimCtx.DeterministicIdToIndex;
    Proxies.Reset();
    IdToIdx.Reset();
    SimCtx.AliveTeam0 = 0;
    SimCtx.AliveTeam1 = 0;

    SpatialIndexQuery.ForEachEntityChunk(ExecCtx, [&Proxies](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FMassEntityHandle>        Entities = ChunkCtx.GetEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids      = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs      = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths  = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs     = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;

            FWW3MassSpatialProxy P;
            P.Handle          = Entities[i];
            P.DeterministicId = Ids[i].DeterministicId;
            P.TeamId          = Facs[i].TeamId;
            P.FixedPos        = Xfs[i].FixedPos;
            P.Yaw4096         = Xfs[i].Yaw4096;
            P.RadiusMm        = FMath::RoundToInt(Xfs[i].RadiusUU * static_cast<float>(FWW3FixedVec2::MmPerUU));
            P.X               = static_cast<float>(Xfs[i].FixedPos.Xmm) * 0.1f;
            P.Y               = static_cast<float>(Xfs[i].FixedPos.Ymm) * 0.1f;
            P.Z               = Xfs[i].WorldPos.Z;
            P.YawDeg          = Xfs[i].YawDeg;
            P.RadiusUU        = Xfs[i].RadiusUU;
            P.bAlive          = 1;
            P.ArmorClass      = Healths[i].ArmorClass;
            P.UnitClass       = Ids[i].UnitClass;
            Proxies.Add(P);
        }
    });

    // Canonical sort by DeterministicId makes SpatialGrid cells & all radius queries 100% invariant to Mass chunk layout
    Proxies.Sort([](const FWW3MassSpatialProxy& A, const FWW3MassSpatialProxy& B)
    {
        return A.DeterministicId < B.DeterministicId;
    });

    if (SimCtx.MapBounds)
    {
        const FVector2D MinU = SimCtx.MapBounds->MinUU();
        const FVector2D MaxU = SimCtx.MapBounds->MaxUU();
        SimCtx.SpatialGrid->ConfigureBounds(MinU.X, MaxU.X, MinU.Y, MaxU.Y);
    }

    const int32 Count = Proxies.Num();
    SimCtx.SpatialGrid->Reset(Count);
    IdToIdx.Reserve(Count);

    for (int32 idx = 0; idx < Count; ++idx)
    {
        const FWW3MassSpatialProxy& P = Proxies[idx];
        IdToIdx.Add(P.DeterministicId, idx);
        SimCtx.SpatialGrid->Insert(idx, P.X, P.Y);
        if (P.TeamId == 0) ++SimCtx.AliveTeam0;
        else ++SimCtx.AliveTeam1;
    }
}

// ============================================================================
// Phase 3: Target & Fire (Read-Only HP, Full Range Scan, Staged Damage Events)
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedTargetAndFirePhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx)
{
    if (!bQueriesInitialized || !SimCtx.SpatialProxies || !SimCtx.DeterministicIdToIndex || !SimCtx.SpatialGrid || !SimCtx.ScratchPendingDamage)
    {
        return;
    }

    SimCtx.ScratchPendingDamage->Reset();

    const TArray<FWW3MassSpatialProxy>& Proxies = *SimCtx.SpatialProxies;
    const TMap<uint32, int32>& IdToIdx = *SimCtx.DeterministicIdToIndex;
    const FWW3SpatialHashGrid& Grid = *SimCtx.SpatialGrid;
    TArray<FWW3PendingDamageEvent>& PendingDamage = *SimCtx.ScratchPendingDamage;
    TArray<FWW3MassCombatEvent>* CombatEvents = SimCtx.CombatEvents;
    const uint32 TickNum = SimCtx.TickNum;
    const float FixedDt = SimCtx.FixedDt;
    const uint32 MovingWindowTicks = static_cast<uint32>(FMath::Max(1, FMath::RoundToInt((WW3CombatRules::MovingTargetWindowSec * 1000.f) / static_cast<float>(FMath::Max(1, SimCtx.FixedDtMs)))));
    const uint32 CurrentTick1Based = TickNum + 1u;
    const bool bHeadless = SimCtx.bHeadlessBenchmarkMode;
    UWW3MassBattleSubsystem* MassBattle = SimCtx.World ? SimCtx.World->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    const TArray<FWW3ExternalCombatTarget>* ExtTargets = MassBattle ? &MassBattle->GetExternalStructureTargets() : nullptr;

    TargetAndFireQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();
        TConstArrayView<FWW3MoraleFragment>       Morales = ChunkCtx.GetFragmentView<FWW3MoraleFragment>();
        TConstArrayView<FWW3OrderFragment>        Orders  = ChunkCtx.GetFragmentView<FWW3OrderFragment>();
        TArrayView<FWW3TransformFragment>         Xfs     = ChunkCtx.GetMutableFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3CombatFragment>            Combats = ChunkCtx.GetMutableFragmentView<FWW3CombatFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Healths[i].bAbandoned) continue;

            const FWW3UnitIdentityFragment& IdFrag = Ids[i];
            const FWW3FactionFragment& Fac = Facs[i];
            const FWW3MoraleFragment& Morale = Morales[i];
            const FWW3OrderFragment& Order = Orders[i];
            FWW3TransformFragment& Xf = Xfs[i];
            FWW3CombatFragment& Combat = Combats[i];

            const float CritCdMult = ((Healths[i].CritFlags & static_cast<uint8>(EWW3VehicleCritFlag::TurretJammed)) != 0)
                ? WW3CombatRules::TurretJammedCooldownMult
                : 1.0f;
            const float EffCooldownSec = Combat.FireCooldownSec * WW3CombatRules::GetSuppressionCooldownMultiplier(Morale.Suppression01) * CritCdMult;

            // Cooldown & muzzle flash tick
            if (Combat.CooldownRemaining > 0.f) Combat.CooldownRemaining = FMath::Max(0.f, Combat.CooldownRemaining - FixedDt);
            if (Combat.MuzzleFlashTimer > 0.f)  Combat.MuzzleFlashTimer  = FMath::Max(0.f, Combat.MuzzleFlashTimer - FixedDt);

            // Periodic supply ammo refill (staggered every 16 ticks)
            if (((TickNum + IdFrag.DeterministicId) & 15u) == 0u && Combat.Ammo < Combat.MaxAmmo)
            {
                if (bHeadless)
                {
                    Combat.Ammo = Combat.MaxAmmo;
                }
                else if (Fac.bInSupplyArea)
                {
                    Combat.Ammo = FMath::Min(Combat.MaxAmmo, Combat.Ammo + 2);
                }
            }

            const int64 RangeMm = FMath::Max<int64>(100, FMath::RoundToInt64(static_cast<double>(Combat.RangeUU) * 10.0));
            const int64 RangeMmSq = RangeMm * RangeMm;

            // Retreating units prioritize escape and do not stop to fire
            if (Order.OrderType == EWW3MassOrderType::Retreat)
            {
                continue;
            }

            // ForceFireGround: direct ground bombardment without requiring a unit target
            if (Order.OrderType == EWW3MassOrderType::ForceFireGround)
            {
                const int64 DxMm = Order.GoalFixedPos.Xmm - Xf.FixedPos.Xmm;
                const int64 DyMm = Order.GoalFixedPos.Ymm - Xf.FixedPos.Ymm;
                const int64 DistSqMm = DxMm * DxMm + DyMm * DyMm;
                Xf.TurretYaw4096 = WW3SimMath::Atan2_4096(DyMm, DxMm);
                Xf.TurretYawDeg = WW3SimMath::Angle4096ToDegrees(Xf.TurretYaw4096);

                if (DistSqMm <= RangeMmSq && Combat.Ammo > 0 && !Morale.bRouting && Combat.CooldownRemaining <= 0.f)
                {
                    const float EffSplashUU = FMath::Max(Combat.SplashRadiusUU, 240.f);
                    const int64 SplashMm = FMath::RoundToInt64(static_cast<double>(EffSplashUU) * 10.0);
                    const int64 SplashMmSq = SplashMm * SplashMm;
                    const float GoalX = static_cast<float>(Order.GoalFixedPos.Xmm) * 0.1f;
                    const float GoalY = static_cast<float>(Order.GoalFixedPos.Ymm) * 0.1f;
                    uint16 SubSeq = 0;

                    Grid.QueryRadius(GoalX, GoalY, EffSplashUU, [&](int32 CandIdx) -> bool
                    {
                        const FWW3MassSpatialProxy& Cand = Proxies[CandIdx];
                        if (!Cand.bAlive || Cand.DeterministicId == IdFrag.DeterministicId) return true;
                        if (Order.GoalFixedPos.DistSqMm(Cand.FixedPos) <= SplashMmSq)
                        {
                            const float FriendlyMult = (Cand.TeamId == Fac.TeamId) ? WW3CombatRules::SplashFriendlyFireMult : 1.0f;
                            FWW3PendingDamageEvent Ev;
                            Ev.AttackerDeterministicId = IdFrag.DeterministicId;
                            Ev.VictimDeterministicId   = Cand.DeterministicId;
                            Ev.ShotDxMm                = Cand.FixedPos.Xmm - Xf.FixedPos.Xmm;
                            Ev.ShotDyMm                = Cand.FixedPos.Ymm - Xf.FixedPos.Ymm;
                            Ev.BaseDamage              = Combat.Damage * 0.65f * FriendlyMult;
                            Ev.SuppressionImpulse      = ((Combat.WeaponClass == 0) ? 0.10f : 0.22f) * FriendlyMult;
                            Ev.AttackerFervorBonus     = Morale.FervorDamageBonus;
                            Ev.WeaponClass             = Combat.WeaponClass;
                            Ev.AttackerVeterancy       = Morale.VeterancyRank;
                            Ev.AttackerTeamId          = Fac.TeamId;
                            Ev.bIsSplash               = 1;
                            Ev.SubOrder                = ++SubSeq;
                            PendingDamage.Add(Ev);
                        }
                        return true;
                    });

                    // Also splash enemy external structures caught inside the ForceFireGround zone
                    if (MassBattle && ExtTargets && !ExtTargets->IsEmpty())
                    {
                        for (const FWW3ExternalCombatTarget& Ext : *ExtTargets)
                        {
                            if (Ext.ProxyId == 0 || Ext.TeamId == Fac.TeamId || Ext.HP <= 0.f) continue;
                            const FWW3FixedVec2 ExtFixed = FWW3FixedVec2::FromWorld(Ext.WorldPos);
                            const int64 ExtSplashMm = SplashMm + FMath::RoundToInt64(static_cast<double>(Ext.RadiusUU) * 10.0);
                            if (Order.GoalFixedPos.DistSqMm(ExtFixed) <= ExtSplashMm * ExtSplashMm)
                            {
                                const float ExtDmg = WW3CombatRules::EvaluateDamage(
                                    Combat.Damage * 0.65f,
                                    Combat.WeaponClass,
                                    1,
                                    EWW3ArmorArc::Front,
                                    EWW3CoverLevel::None,
                                    Morale.VeterancyRank,
                                    Morale.FervorDamageBonus,
                                    1.0f);
                                MassBattle->AccumulateExternalStructureDamage(Ext.ProxyId, ExtDmg);
                            }
                        }
                    }

                    Combat.Ammo = FMath::Max(0, Combat.Ammo - 1);
                    Combat.CooldownRemaining = EffCooldownSec;
                    Combat.MuzzleFlashTimer = 0.12f;

                    if (!bHeadless && CombatEvents && CombatEvents->Num() < 96)
                    {
                        FWW3MassCombatEvent Ev;
                        Ev.Kind = (Combat.WeaponClass == 3)
                            ? FWW3MassCombatEvent::EKind::ArtilleryCrater
                            : ((Combat.WeaponClass >= 2) ? FWW3MassCombatEvent::EKind::Explosion : FWW3MassCombatEvent::EKind::Tracer);
                        Ev.StartWorld = Xf.WorldPos + FVector(0.f, 0.f, 75.f);
                        Ev.EndWorld = FVector(GoalX, GoalY, 45.f);
                        Ev.WeaponClass = Combat.WeaponClass;
                        Ev.TeamId = Fac.TeamId;
                        Ev.Scale = (Combat.WeaponClass == 3) ? 2.2f : 1.2f;
                        CombatEvents->Add(Ev);
                    }
                }
                continue;
            }

            // Explicit AttackTarget priority
            if (Order.OrderType == EWW3MassOrderType::AttackTarget && Order.TargetDeterministicId != 0)
            {
                Combat.TargetDeterministicId = Order.TargetDeterministicId;
            }

            // Validate existing target in exact integer millimeters
            int32 TargetIdx = INDEX_NONE;
            if (Combat.TargetDeterministicId != 0)
            {
                if (const int32* Found = IdToIdx.Find(Combat.TargetDeterministicId))
                {
                    if (Proxies.IsValidIndex(*Found) && Proxies[*Found].bAlive)
                    {
                        const int64 MaxTrackMm = (RangeMm * 135LL) / 100LL;
                        if (Xf.FixedPos.DistSqMm(Proxies[*Found].FixedPos) <= MaxTrackMm * MaxTrackMm)
                        {
                            TargetIdx = *Found;
                        }
                    }
                }
                if (TargetIdx == INDEX_NONE)
                {
                    Combat.TargetDeterministicId = 0;
                }
            }

            // Staggered O(N) full-range target scan (NO 4500 UU MLRS cap!)
            if (TargetIdx == INDEX_NONE && TickNum >= Combat.NextTargetScanTick)
            {
                Combat.NextTargetScanTick = TickNum + 4u;
                const float ScanRadiusUU = Combat.RangeUU * 1.15f;
                const int64 ScanRadiusMm = FMath::Max<int64>(100, FMath::RoundToInt64(static_cast<double>(ScanRadiusUU) * 10.0));
                int64 BestDistSqMm = ScanRadiusMm * ScanRadiusMm;
                uint32 BestDetId = 0;
                int32 BestIdx = INDEX_NONE;

                const float CurX = static_cast<float>(Xf.FixedPos.Xmm) * 0.1f;
                const float CurY = static_cast<float>(Xf.FixedPos.Ymm) * 0.1f;

                Grid.QueryRadius(CurX, CurY, ScanRadiusUU, [&](int32 CandIdx) -> bool
                {
                    const FWW3MassSpatialProxy& Cand = Proxies[CandIdx];
                    if (!Cand.bAlive || Cand.TeamId == Fac.TeamId) return true;
                    const int64 D2Mm = Xf.FixedPos.DistSqMm(Cand.FixedPos);
                    if (D2Mm < BestDistSqMm || (D2Mm == BestDistSqMm && (BestDetId == 0 || Cand.DeterministicId < BestDetId)))
                    {
                        BestDistSqMm = D2Mm;
                        BestDetId = Cand.DeterministicId;
                        BestIdx = CandIdx;
                    }
                    return true;
                });

                if (BestIdx != INDEX_NONE)
                {
                    TargetIdx = BestIdx;
                    Combat.TargetDeterministicId = BestDetId;
                }
            }

            const bool bMassTargetInRange = (TargetIdx != INDEX_NONE) && (Xf.FixedPos.DistSqMm(Proxies[TargetIdx].FixedPos) <= RangeMmSq);

            // Cross-Universe Mass -> Structure Combat: if no nearer enemy Mass unit is in range, engage enemy structures within RangeUU + RadiusUU
            if (!bMassTargetInRange && MassBattle && ExtTargets && !ExtTargets->IsEmpty())
            {
                const FWW3ExternalCombatTarget* BestExt = nullptr;
                int64 BestExtDistSqMm = TNumericLimits<int64>::Max();
                FWW3FixedVec2 BestExtFixed;

                const bool bPreferExplicitStruct = (Order.OrderType == EWW3MassOrderType::AttackTarget && Order.TargetDeterministicId != 0);
                for (const FWW3ExternalCombatTarget& Ext : *ExtTargets)
                {
                    if (Ext.ProxyId == 0 || Ext.TeamId == Fac.TeamId || Ext.HP <= 0.f) continue;
                    const FWW3FixedVec2 ExtFixed = FWW3FixedVec2::FromWorld(Ext.WorldPos);
                    const int64 EffRangeMm = RangeMm + FMath::Max<int64>(0, FMath::RoundToInt64(static_cast<double>(Ext.RadiusUU) * 10.0));
                    const int64 D2Mm = Xf.FixedPos.DistSqMm(ExtFixed);
                    if (D2Mm > EffRangeMm * EffRangeMm) continue;

                    if (bPreferExplicitStruct && Ext.ProxyId == Order.TargetDeterministicId)
                    {
                        BestExt = &Ext;
                        BestExtDistSqMm = D2Mm;
                        BestExtFixed = ExtFixed;
                        break;
                    }
                    if (D2Mm < BestExtDistSqMm || (D2Mm == BestExtDistSqMm && (!BestExt || Ext.ProxyId < BestExt->ProxyId)))
                    {
                        BestExt = &Ext;
                        BestExtDistSqMm = D2Mm;
                        BestExtFixed = ExtFixed;
                    }
                }

                if (BestExt)
                {
                    const int64 DxMm = BestExtFixed.Xmm - Xf.FixedPos.Xmm;
                    const int64 DyMm = BestExtFixed.Ymm - Xf.FixedPos.Ymm;
                    Xf.TurretYaw4096 = WW3SimMath::Atan2_4096(DyMm, DxMm);
                    Xf.TurretYawDeg = WW3SimMath::Angle4096ToDegrees(Xf.TurretYaw4096);

                    if (Combat.Ammo > 0 && !Morale.bRouting && Combat.CooldownRemaining <= 0.f)
                    {
                        const float FinalDmg = WW3CombatRules::EvaluateDamage(
                            Combat.Damage,
                            Combat.WeaponClass,
                            1,
                            EWW3ArmorArc::Front,
                            EWW3CoverLevel::None,
                            Morale.VeterancyRank,
                            Morale.FervorDamageBonus,
                            1.0f);
                        MassBattle->AccumulateExternalStructureDamage(BestExt->ProxyId, FinalDmg);

                        if (!bHeadless && CombatEvents && CombatEvents->Num() < 96)
                        {
                            FWW3MassCombatEvent Ev;
                            Ev.Kind = (Combat.WeaponClass >= 2) ? FWW3MassCombatEvent::EKind::Explosion : FWW3MassCombatEvent::EKind::Tracer;
                            Ev.StartWorld = Xf.WorldPos + FVector(0.f, 0.f, 75.f);
                            Ev.EndWorld = BestExt->WorldPos + FVector(0.f, 0.f, 80.f);
                            Ev.WeaponClass = Combat.WeaponClass;
                            Ev.TeamId = Fac.TeamId;
                            Ev.Scale = (Combat.WeaponClass == 3) ? 2.2f : (Combat.WeaponClass == 2 ? 1.4f : 0.8f);
                            CombatEvents->Add(Ev);
                        }

                        Combat.Ammo = FMath::Max(0, Combat.Ammo - 1);
                        Combat.CooldownRemaining = EffCooldownSec;
                        Combat.MuzzleFlashTimer = 0.12f;
                    }
                    continue;
                }
            }

            if (TargetIdx == INDEX_NONE) continue;

            const FWW3MassSpatialProxy& TargetProxy = Proxies[TargetIdx];
            const int64 DxMm = TargetProxy.FixedPos.Xmm - Xf.FixedPos.Xmm;
            const int64 DyMm = TargetProxy.FixedPos.Ymm - Xf.FixedPos.Ymm;
            const int64 DistSqMm = DxMm * DxMm + DyMm * DyMm;

            // Deterministic integer turret aim (zero FMath::Atan2)
            Xf.TurretYaw4096 = WW3SimMath::Atan2_4096(DyMm, DxMm);
            Xf.TurretYawDeg = WW3SimMath::Angle4096ToDegrees(Xf.TurretYaw4096);

            if (DistSqMm <= RangeMmSq && Combat.Ammo > 0 && !Morale.bRouting && Combat.CooldownRemaining <= 0.f)
            {
                const float SupImp = (Combat.WeaponClass == 0) ? 0.10f : 0.22f;

                // Stage primary hit (no HP mutation here — eliminates Team 0 first-mover bias!)
                FWW3PendingDamageEvent PrimaryEv;
                PrimaryEv.AttackerDeterministicId = IdFrag.DeterministicId;
                PrimaryEv.VictimDeterministicId   = TargetProxy.DeterministicId;
                PrimaryEv.ShotDxMm                = DxMm;
                PrimaryEv.ShotDyMm                = DyMm;
                PrimaryEv.BaseDamage              = Combat.Damage;
                PrimaryEv.SuppressionImpulse      = SupImp;
                PrimaryEv.AttackerFervorBonus     = Morale.FervorDamageBonus;
                PrimaryEv.WeaponClass             = Combat.WeaponClass;
                PrimaryEv.AttackerVeterancy       = Morale.VeterancyRank;
                PrimaryEv.AttackerTeamId          = Fac.TeamId;
                PrimaryEv.bIsSplash               = 0;
                PrimaryEv.SubOrder                = 0;
                PendingDamage.Add(PrimaryEv);

                // Stage splash hits for artillery / tank HE
                if (Combat.SplashRadiusUU > 10.f)
                {
                    const int64 SplashMm = FMath::RoundToInt64(static_cast<double>(Combat.SplashRadiusUU) * 10.0);
                    const int64 SplashMmSq = SplashMm * SplashMm;
                    uint16 SplashSeq = 0;

                    Grid.QueryRadius(TargetProxy.X, TargetProxy.Y, Combat.SplashRadiusUU, [&](int32 SplashIdx) -> bool
                    {
                        if (SplashIdx == TargetIdx) return true;
                        const FWW3MassSpatialProxy& SP = Proxies[SplashIdx];
                        if (!SP.bAlive || SP.DeterministicId == IdFrag.DeterministicId) return true;
                        if (TargetProxy.FixedPos.DistSqMm(SP.FixedPos) <= SplashMmSq)
                        {
                            const float FriendlyMult = (SP.TeamId == Fac.TeamId) ? WW3CombatRules::SplashFriendlyFireMult : 1.0f;
                            FWW3PendingDamageEvent SplashEv;
                            SplashEv.AttackerDeterministicId = IdFrag.DeterministicId;
                            SplashEv.VictimDeterministicId   = SP.DeterministicId;
                            SplashEv.ShotDxMm                = SP.FixedPos.Xmm - TargetProxy.FixedPos.Xmm;
                            SplashEv.ShotDyMm                = SP.FixedPos.Ymm - TargetProxy.FixedPos.Ymm;
                            SplashEv.BaseDamage              = Combat.Damage * 0.45f * FriendlyMult;
                            SplashEv.SuppressionImpulse      = SupImp * 0.5f * FriendlyMult;
                            SplashEv.AttackerFervorBonus     = Morale.FervorDamageBonus;
                            SplashEv.WeaponClass             = Combat.WeaponClass;
                            SplashEv.AttackerVeterancy       = Morale.VeterancyRank;
                            SplashEv.AttackerTeamId          = Fac.TeamId;
                            SplashEv.bIsSplash               = 1;
                            SplashEv.SubOrder                = ++SplashSeq;
                            PendingDamage.Add(SplashEv);
                        }
                        return true;
                    });
                }

                // Emit client VFX event (capped to keep render thread lightweight during 500v500)
                if (!bHeadless && CombatEvents && CombatEvents->Num() < 96)
                {
                    FWW3MassCombatEvent Ev;
                    Ev.Kind = (Combat.WeaponClass >= 2) ? FWW3MassCombatEvent::EKind::Explosion : FWW3MassCombatEvent::EKind::Tracer;
                    Ev.StartWorld = Xf.WorldPos + FVector(0.f, 0.f, 75.f);
                    Ev.EndWorld = FVector(TargetProxy.X, TargetProxy.Y, TargetProxy.Z + 55.f);
                    Ev.WeaponClass = Combat.WeaponClass;
                    Ev.TeamId = Fac.TeamId;
                    Ev.Scale = (Combat.WeaponClass == 3) ? 2.2f : (Combat.WeaponClass == 2 ? 1.4f : 0.8f);
                    CombatEvents->Add(Ev);
                }

                Combat.Ammo = FMath::Max(0, Combat.Ammo - 1);
                Combat.CooldownRemaining = EffCooldownSec;
                Combat.MuzzleFlashTimer = 0.12f;
            }
        }
    });
}

// ============================================================================
// Phase 4: Damage, Morale & Deferred Destruction (Canonical WW3CombatRules)
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedDamageMoraleAndDestroyPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx)
{
    if (!bQueriesInitialized || !SimCtx.ScratchPendingDamage || !SimCtx.ScratchVictimDamageRanges ||
        !SimCtx.ScratchAttackerKills || !SimCtx.ScratchDeadHandles || !SimCtx.ScratchDeadDetIds ||
        !SimCtx.ScratchKillNotifications || !SimCtx.Lockstep)
    {
        return;
    }

    TArray<FWW3PendingDamageEvent>& PendingDamage = *SimCtx.ScratchPendingDamage;
    TMap<uint32, FIntPoint>& VictimRanges = *SimCtx.ScratchVictimDamageRanges;
    TMap<uint32, uint16>& AttackerKills = *SimCtx.ScratchAttackerKills;
    TArray<FMassEntityHandle>& DeadHandles = *SimCtx.ScratchDeadHandles;
    TArray<uint32>& DeadDetIds = *SimCtx.ScratchDeadDetIds;
    TArray<FWW3KillNotification>& KillNotifs = *SimCtx.ScratchKillNotifications;

    VictimRanges.Reset();
    AttackerKills.Reset();
    DeadHandles.Reset();
    DeadDetIds.Reset();
    KillNotifs.Reset();

    // 4A. Canonical RNG assignment order (independent of Mass chunk memory layout!)
    if (!PendingDamage.IsEmpty())
    {
        PendingDamage.Sort([](const FWW3PendingDamageEvent& A, const FWW3PendingDamageEvent& B)
        {
            if (A.AttackerDeterministicId != B.AttackerDeterministicId) return A.AttackerDeterministicId < B.AttackerDeterministicId;
            if (A.bIsSplash != B.bIsSplash) return A.bIsSplash < B.bIsSplash;
            if (A.VictimDeterministicId != B.VictimDeterministicId) return A.VictimDeterministicId < B.VictimDeterministicId;
            return A.SubOrder < B.SubOrder;
        });

        for (FWW3PendingDamageEvent& Ev : PendingDamage)
        {
            Ev.DeterministicRoll = SimCtx.Lockstep->NextRandFloatRange(0.90f, 1.10f);
        }

        // Regroup by VictimDeterministicId for O(1) contiguous lookup during chunk iteration
        PendingDamage.Sort([](const FWW3PendingDamageEvent& A, const FWW3PendingDamageEvent& B)
        {
            if (A.VictimDeterministicId != B.VictimDeterministicId) return A.VictimDeterministicId < B.VictimDeterministicId;
            if (A.AttackerDeterministicId != B.AttackerDeterministicId) return A.AttackerDeterministicId < B.AttackerDeterministicId;
            if (A.bIsSplash != B.bIsSplash) return A.bIsSplash < B.bIsSplash;
            return A.SubOrder < B.SubOrder;
        });

        int32 Start = 0;
        const int32 TotalEv = PendingDamage.Num();
        while (Start < TotalEv)
        {
            const uint32 VicId = PendingDamage[Start].VictimDeterministicId;
            int32 End = Start + 1;
            while (End < TotalEv && PendingDamage[End].VictimDeterministicId == VicId)
            {
                ++End;
            }
            VictimRanges.Add(VicId, FIntPoint(Start, End - Start));
            Start = End;
        }
    }

    const uint32 TickNum = SimCtx.TickNum;
    const float FixedDt = SimCtx.FixedDt;
    const uint32 MovingWindowTicks = static_cast<uint32>(FMath::Max(1, FMath::RoundToInt((WW3CombatRules::MovingTargetWindowSec * 1000.f) / static_cast<float>(FMath::Max(1, SimCtx.FixedDtMs)))));
    const uint32 CurrentTick1Based = TickNum + 1u;
    const bool bHeadless = SimCtx.bHeadlessBenchmarkMode;
    UWW3MoraleSubsystem* MoraleSys = SimCtx.MoraleSys;
    UWW3TerritorySubsystem* TerritorySys = SimCtx.TerritorySys;
    TArray<FWW3MassCombatEvent>* CombatEvents = SimCtx.CombatEvents;
    TArray<FWW3MassSpatialProxy>* Proxies = SimCtx.SpatialProxies;
    const TMap<uint32, int32>* IdToIdx = SimCtx.DeterministicIdToIndex;

    // 4B. Chunked damage, suppression, morale, supply, and death collection
    DamageMoraleQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FMassEntityHandle>        Entities = ChunkCtx.GetEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids      = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs      = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3HealthFragment>            Healths  = ChunkCtx.GetMutableFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3MoraleFragment>            Morales  = ChunkCtx.GetMutableFragmentView<FWW3MoraleFragment>();
        TArrayView<FWW3FactionFragment>           Facs     = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            FWW3HealthFragment& Health = Healths[i];
            if (!Health.bAlive) continue;

            const FWW3UnitIdentityFragment& IdFrag = Ids[i];
            const FWW3TransformFragment& Xf = Xfs[i];
            FWW3MoraleFragment& Morale = Morales[i];
            FWW3FactionFragment& Fac = Facs[i];

            // WW3 Standing Rule: Zealous factions NEVER rout
            if (Fac.MoraleDoctrine == EWW3MoraleDoctrine::Zealous)
            {
                Morale.bRouting = 0;
            }

            // Suppression decay (canonical WW3CombatRules rate)
            if (Morale.Suppression01 > 0.f)
            {
                Morale.Suppression01 = FMath::Max(0.f, Morale.Suppression01 - WW3CombatRules::SuppressionDecayPerSec * FixedDt);
            }

            // Heroic Rank 3 passive regeneration
            if (Morale.VeterancyRank >= 3 && Health.HP < Health.MaxHP)
            {
                Health.HP = FMath::Min(Health.MaxHP, Health.HP + WW3CombatRules::VetRank3RegenPerSec * FixedDt);
            }

            // Engine fire DoT down to 5% MaxHP
            if ((Health.CritFlags & static_cast<uint8>(EWW3VehicleCritFlag::EngineFire)) != 0)
            {
                const float MinFireHP = Health.MaxHP * WW3CombatRules::EngineFireMinHPFrac;
                if (Health.HP > MinFireHP)
                {
                    Health.HP = FMath::Max(MinFireHP, Health.HP - (Health.MaxHP * WW3CombatRules::EngineFireDpsFrac) * FixedDt);
                }
            }

            // Periodic supply area & hospital healing (every 16 ticks staggered)
            if (((TickNum + IdFrag.DeterministicId) & 15u) == 0u && TerritorySys && !bHeadless)
            {
                Fac.bInSupplyArea = TerritorySys->IsInSupplyArea(Fac.TeamId, Xf.WorldPos) ? 1 : 0;
                if (IdFrag.UnitClass == EWW3MassUnitClass::Infantry && Health.HP < Health.MaxHP && TerritorySys->IsNearFriendlyHospital(Fac.TeamId, Xf.WorldPos))
                {
                    Health.HP = FMath::Min(Health.MaxHP, Health.HP + Health.MaxHP * 0.015f);
                }
            }

            // Apply all staged damage targeting this entity
            const FIntPoint* Range = VictimRanges.Find(IdFrag.DeterministicId);
            if (!Range) continue;

            const EWW3CoverLevel Cover = Fac.bInDugout
                ? EWW3CoverLevel::Dugout
                : static_cast<EWW3CoverLevel>(FMath::Clamp<uint8>(Fac.CoverLevel, 0, static_cast<uint8>(EWW3CoverLevel::Garrison)));

            const bool bRecentlyMoved = (Xf.LastMoveTick > 0u)
                && (CurrentTick1Based >= Xf.LastMoveTick)
                && ((CurrentTick1Based - Xf.LastMoveTick) <= MovingWindowTicks);
            const FWW3MoraleDoctrineProfile DocProfile = UWW3MoraleSubsystem::GetDoctrineProfile(Fac.MoraleDoctrine);

            for (int32 k = Range->X; k < Range->X + Range->Y; ++k)
            {
                const FWW3PendingDamageEvent& Ev = PendingDamage[k];
                const EWW3ArmorArc Arc = WW3CombatRules::ClassifyArmorArcFixed(Ev.ShotDxMm, Ev.ShotDyMm, Xf.Yaw4096);
                float FinalDamage = WW3CombatRules::EvaluateDamage(
                    Ev.BaseDamage,
                    Ev.WeaponClass,
                    Health.ArmorClass,
                    Arc,
                    Cover,
                    Ev.AttackerVeterancy,
                    Ev.AttackerFervorBonus,
                    Ev.DeterministicRoll);

                if (bRecentlyMoved && WW3CombatRules::IsWeaponClassSubjectToMovingTargetPenalty(Ev.WeaponClass))
                {
                    FinalDamage *= WW3CombatRules::MovingTargetDmgMult;
                }
                FinalDamage *= WW3CombatRules::GetSuppressionDamageTakenMultiplier(Morale.Suppression01);
                if (Morale.bRouting != 0)
                {
                    FinalDamage *= WW3CombatRules::MoraleRoutDmgInMult;
                }

                Health.HP -= FinalDamage;

                const bool bSmallArmsOrTower = (Ev.WeaponClass <= 1u);
                const bool bBarrage = (Ev.WeaponClass == 3u && Ev.bIsSplash != 0);
                const bool bRubble = (Cover == EWW3CoverLevel::Garrison);
                const float ArtMult = (Ev.WeaponClass == 3u) ? DocProfile.ArtillerySuppMult : 1.0f;
                const float SupGain = (Ev.SuppressionImpulse > 0.f)
                    ? WW3CombatRules::ComputeSuppressionGain(FinalDamage, Health.MaxHP, bSmallArmsOrTower, bBarrage, bRubble, ArtMult)
                    : 0.f;
                Morale.Suppression01 = FMath::Clamp(Morale.Suppression01 + SupGain, 0.f, 1.f);

                const float EffCourage = FMath::Max(0.25f, DocProfile.Courage * (1.0f + WW3CombatRules::VetCouragePerRank * static_cast<float>(Morale.VeterancyRank)));
                const float MoraleDrop = (FinalDamage / FMath::Max(1.f, Health.MaxHP)) * 0.35f * DocProfile.LossMult / EffCourage;
                Morale.Morale01 = FMath::Clamp(Morale.Morale01 - MoraleDrop, 0.f, 1.f);

                // WW3 Standing Rule: Zealous factions NEVER rout!
                if (Fac.MoraleDoctrine != EWW3MoraleDoctrine::Zealous)
                {
                    const bool bShouldRout = MoraleSys
                        ? MoraleSys->ShouldUnitRout(Fac.MoraleDoctrine, Morale.Morale01, Fac.bInSupplyArea != 0, false, false)
                        : (Morale.Morale01 <= ((Fac.MoraleDoctrine == EWW3MoraleDoctrine::HomeDefenders && Fac.bInSupplyArea != 0)
                            ? DocProfile.RoutThresholdInSupply
                            : DocProfile.RoutThreshold));
                    if (bShouldRout)
                    {
                        Morale.bRouting = 1;
                    }
                }
                else
                {
                    Morale.bRouting = 0;
                }

                if (Health.HP <= 0.f)
                {
                    Health.HP = 0.f;
                    Health.bAlive = 0;

                    DeadHandles.Add(Entities[i]);
                    DeadDetIds.Add(IdFrag.DeterministicId);
                    if (Ev.AttackerTeamId != Fac.TeamId)
                    {
                        AttackerKills.FindOrAdd(Ev.AttackerDeterministicId) += 1;
                    }

                    FWW3KillNotification KN;
                    KN.VictimId   = IdFrag.DeterministicId;
                    KN.KillerId   = Ev.AttackerDeterministicId;
                    KN.VictimTeam = Fac.TeamId;
                    KillNotifs.Add(KN);

                    if (Proxies && IdToIdx)
                    {
                        if (const int32* ProxyIdx = IdToIdx->Find(IdFrag.DeterministicId))
                        {
                            if (Proxies->IsValidIndex(*ProxyIdx))
                            {
                                (*Proxies)[*ProxyIdx].bAlive = 0;
                            }
                        }
                    }

                    if (Fac.TeamId == 0) SimCtx.AliveTeam0 = FMath::Max(0, SimCtx.AliveTeam0 - 1);
                    else                 SimCtx.AliveTeam1 = FMath::Max(0, SimCtx.AliveTeam1 - 1);

                    if (MoraleSys && !bHeadless)
                    {
                        MoraleSys->RecordFriendlyCasualty(Fac.TeamId, Xf.WorldPos);
                    }

                    if (!bHeadless && CombatEvents && CombatEvents->Num() < 96)
                    {
                        FWW3MassCombatEvent DieEv;
                        DieEv.Kind = (Ev.WeaponClass == 3) ? FWW3MassCombatEvent::EKind::ArtilleryCrater : FWW3MassCombatEvent::EKind::UnitDestroyed;
                        DieEv.StartWorld = FVector(Xf.WorldPos.X, Xf.WorldPos.Y, Xf.WorldPos.Z + 40.f);
                        DieEv.EndWorld = DieEv.StartWorld;
                        DieEv.Scale = (Health.ArmorClass >= 2) ? 2.0f : 1.0f;
                        DieEv.TeamId = Fac.TeamId;
                        CombatEvents->Add(DieEv);
                    }
                    break;
                }
            }
        }
    });

    // 4C. Credit kills & veterancy to surviving attackers (chunked pass, runs only when kills occurred)
    if (!AttackerKills.IsEmpty())
    {
        KillAwardQuery.ForEachEntityChunk(ExecCtx, [&AttackerKills, &DeadDetIds](FMassExecutionContext& ChunkCtx)
        {
            const int32 Num = ChunkCtx.GetNumEntities();
            TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
            TArrayView<FWW3CombatFragment>            Combats = ChunkCtx.GetMutableFragmentView<FWW3CombatFragment>();
            TArrayView<FWW3MoraleFragment>            Morales = ChunkCtx.GetMutableFragmentView<FWW3MoraleFragment>();

            for (int32 i = 0; i < Num; ++i)
            {
                if (const uint16* NewKills = AttackerKills.Find(Ids[i].DeterministicId))
                {
                    Morales[i].Kills = static_cast<uint16>(FMath::Min<int32>(65535, Morales[i].Kills + *NewKills));
                    Morales[i].VeterancyRank = static_cast<uint8>(FMath::Min<uint16>(3, Morales[i].Kills / 3));
                }
                if (Combats[i].TargetDeterministicId != 0 && DeadDetIds.Contains(Combats[i].TargetDeterministicId))
                {
                    Combats[i].TargetDeterministicId = 0;
                }
            }
        });
    }

    // 4D. Defer-destroy dead entities cleanly (zero dead entity leak in Mass chunks!)
    if (!DeadDetIds.IsEmpty())
    {
        if (FMassPipelineProgressState* ProgState = GetMassProgressStore().Find(this))
        {
            for (uint32 DeadId : DeadDetIds)
            {
                ProgState->ByDetId.Remove(DeadId);
            }
        }
    }
    if (!DeadHandles.IsEmpty())
    {
        ExecCtx.Defer().DestroyEntities(TConstArrayView<FMassEntityHandle>(DeadHandles));
        ExecCtx.FlushDeferred();
    }
}

// ============================================================================
// Phase 5: Deterministic Millimeter Movement & Steering
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedMovementPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx)
{
    if (!bQueriesInitialized || !SimCtx.SpatialProxies || !SimCtx.DeterministicIdToIndex || !SimCtx.SpatialGrid)
    {
        return;
    }

    UWW3PathfindingSubsystem* PathSys = (SimCtx.PathSys && SimCtx.PathSys->IsGridBuilt()) ? SimCtx.PathSys : nullptr;
    if (PathSys)
    {
        PathSys->AdvanceFlowFieldBudget(SimCtx.TickNum, UWW3PathfindingSubsystem::MaxFlowFieldRebuildsPerTick);
    }

    const TArray<FWW3MassSpatialProxy>& Proxies = *SimCtx.SpatialProxies;
    const TMap<uint32, int32>& IdToIdx = *SimCtx.DeterministicIdToIndex;
    const FWW3SpatialHashGrid& Grid = *SimCtx.SpatialGrid;
    const FWW3MapBounds* MapBounds = SimCtx.MapBounds;
    const uint32 TickNum = SimCtx.TickNum;
    const int32 FixedDtMs = FMath::Max(1, SimCtx.FixedDtMs);
    const float FixedDt = SimCtx.FixedDt;

    const int64 MinXmm = MapBounds ? MapBounds->MinXmm : -210000LL;
    const int64 MaxXmm = MapBounds ? MapBounds->MaxXmm :  210000LL;
    const int64 MinYmm = MapBounds ? MapBounds->MinYmm : -210000LL;
    const int64 MaxYmm = MapBounds ? MapBounds->MaxYmm :  210000LL;
    const UWW3TerritorySubsystem* TerritorySys = SimCtx.TerritorySys;
    const UWW3MassBattleSubsystem* MassBattle = SimCtx.World ? SimCtx.World->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    const TArray<FWW3ExternalCombatTarget>* ExtTargets = MassBattle ? &MassBattle->GetExternalStructureTargets() : nullptr;

    FMassPipelineProgressState& ProgState = GetMassProgressStore().FindOrAdd(this);
    if (TickNum == 0u || TickNum < ProgState.LastTickNum)
    {
        ProgState.ByDetId.Reset();
    }
    ProgState.LastTickNum = TickNum;

    MovementQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3CombatFragment>       Combats = ChunkCtx.GetFragmentView<FWW3CombatFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();
        TArrayView<FWW3TransformFragment>         Xfs     = ChunkCtx.GetMutableFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3MoraleFragment>            Morales = ChunkCtx.GetMutableFragmentView<FWW3MoraleFragment>();
        TArrayView<FWW3OrderFragment>             Orders  = ChunkCtx.GetMutableFragmentView<FWW3OrderFragment>();
        TArrayView<FWW3OrderQueueFragment>        Queues  = ChunkCtx.GetMutableFragmentView<FWW3OrderQueueFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;

            const FWW3UnitIdentityFragment& IdFrag = Ids[i];
            const FWW3CombatFragment& Combat = Combats[i];
            const FWW3FactionFragment& Fac = Facs[i];
            FWW3TransformFragment& Xf = Xfs[i];
            FWW3MoraleFragment& Morale = Morales[i];
            FWW3OrderFragment& Order = Orders[i];
            FWW3OrderQueueFragment& Queue = Queues[i];

            if (Fac.bInDugout || Healths[i].bAbandoned ||
                (Healths[i].CritFlags & static_cast<uint8>(EWW3VehicleCritFlag::TracksOut)) != 0)
            {
                Xf.VelocityMmPerSec = FWW3FixedVec2(0, 0);
                Xf.Velocity = FVector2D::ZeroVector;
                continue;
            }

            const EWW3NavDomain NavDom = (IdFrag.UnitClass == EWW3MassUnitClass::Aircraft)
                ? EWW3NavDomain::Aircraft
                : (IdFrag.UnitClass == EWW3MassUnitClass::Infantry ? EWW3NavDomain::Infantry : EWW3NavDomain::GroundVehicle);

            // Auto-pop next queued waypoint whenever current non-persistent order is already marked reached
            if (Order.bGoalReached && !Queue.IsEmpty() &&
                Order.OrderType != EWW3MassOrderType::ForceFireGround &&
                Order.OrderType != EWW3MassOrderType::Dugout)
            {
                FWW3QueuedOrder NextQueued;
                if (Queue.Pop(NextQueued))
                {
                    Order.OrderType = NextQueued.OrderType;
                    Order.GoalFixedPos = NextQueued.GoalFixedPos;
                    Order.GoalWorldPos = NextQueued.GoalFixedPos.ToWorld(0.f);
                    Order.TargetDeterministicId = NextQueued.TargetDeterministicId;
                    Order.bGoalReached = 0;
                }
            }

            // Check if currently in weapon range of a live Mass or external structure target
            const int64 RangeMm = FMath::Max<int64>(100, FMath::RoundToInt64(static_cast<double>(Combat.RangeUU) * 10.0));
            const int64 RangeMmSq = RangeMm * RangeMm;
            bool bInRangeToFire = false;
            int32 TargetIdx = INDEX_NONE;
            if (Combat.TargetDeterministicId != 0)
            {
                if (const int32* Found = IdToIdx.Find(Combat.TargetDeterministicId))
                {
                    if (Proxies.IsValidIndex(*Found) && Proxies[*Found].bAlive)
                    {
                        TargetIdx = *Found;
                        if (Xf.FixedPos.DistSqMm(Proxies[TargetIdx].FixedPos) <= RangeMmSq && Combat.Ammo > 0 && !Morale.bRouting)
                        {
                            bInRangeToFire = true;
                        }
                    }
                }
            }

            const FWW3ExternalCombatTarget* ExplicitExtTarget = nullptr;
            if (TargetIdx == INDEX_NONE && ExtTargets && !ExtTargets->IsEmpty() && Combat.Ammo > 0 && !Morale.bRouting)
            {
                if (Order.OrderType == EWW3MassOrderType::AttackTarget && Order.TargetDeterministicId != 0)
                {
                    for (const FWW3ExternalCombatTarget& Ext : *ExtTargets)
                    {
                        if (Ext.ProxyId == Order.TargetDeterministicId && Ext.TeamId != Fac.TeamId && Ext.HP > 0.f)
                        {
                            ExplicitExtTarget = &Ext;
                            const FWW3FixedVec2 ExtFixed = FWW3FixedVec2::FromWorld(Ext.WorldPos);
                            const int64 EffRangeMm = RangeMm + FMath::Max<int64>(0, FMath::RoundToInt64(static_cast<double>(Ext.RadiusUU) * 10.0));
                            if (Xf.FixedPos.DistSqMm(ExtFixed) <= EffRangeMm * EffRangeMm)
                            {
                                bInRangeToFire = true;
                            }
                            break;
                        }
                    }
                }
                else if (Order.OrderType == EWW3MassOrderType::AttackMove || Order.OrderType == EWW3MassOrderType::Guard)
                {
                    for (const FWW3ExternalCombatTarget& Ext : *ExtTargets)
                    {
                        if (Ext.ProxyId == 0 || Ext.TeamId == Fac.TeamId || Ext.HP <= 0.f) continue;
                        const FWW3FixedVec2 ExtFixed = FWW3FixedVec2::FromWorld(Ext.WorldPos);
                        const int64 EffRangeMm = RangeMm + FMath::Max<int64>(0, FMath::RoundToInt64(static_cast<double>(Ext.RadiusUU) * 10.0));
                        if (Xf.FixedPos.DistSqMm(ExtFixed) <= EffRangeMm * EffRangeMm)
                        {
                            bInRangeToFire = true;
                            break;
                        }
                    }
                }
            }

            FWW3FixedVec2 ActiveGoalFixed = Order.GoalFixedPos;
            bool bWantsMove = false;
            const bool bReverseMove = (Order.OrderType == EWW3MassOrderType::ReverseMove);
            const int64 ArrivalDistUU = FMath::Max<int64>(200LL, FMath::RoundToInt64(static_cast<double>(Xf.RadiusUU) * 1.4));
            const int64 ArrivalDistMm = ArrivalDistUU * FWW3FixedVec2::MmPerUU;
            const int64 ArrivalDistSqMm = ArrivalDistMm * ArrivalDistMm;
            constexpr int64 NearGoalBlockedDistSqMm = 4800LL * 4800LL; // 480 UU
            int64 ActiveDistToGoalSqMm = Xf.FixedPos.DistSqMm(ActiveGoalFixed);

            auto CheckNearGoalStallArrival = [&](const FWW3FixedVec2& GoalPt, int64 DistSqToPtMm) -> bool
            {
                if (DistSqToPtMm > NearGoalBlockedDistSqMm)
                {
                    ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                    return false;
                }
                FMassNearGoalProgress& P = ProgState.ByDetId.FindOrAdd(IdFrag.DeterministicId);
                if (P.GoalSnapshot != GoalPt)
                {
                    P.GoalSnapshot = GoalPt;
                    P.BestDistSqMm = DistSqToPtMm;
                    P.LowProgressTicks = 0;
                    return false;
                }
                const int64 CurDistMm = FWW3FixedVec2::ISqrt64(DistSqToPtMm);
                const int64 BestDistMm = FWW3FixedVec2::ISqrt64(P.BestDistSqMm);
                if (CurDistMm + 45LL < BestDistMm)
                {
                    P.BestDistSqMm = DistSqToPtMm;
                    P.LowProgressTicks = 0;
                    return false;
                }
                ++P.LowProgressTicks;
                if (P.LowProgressTicks > 12u)
                {
                    ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                    return true;
                }
                return false;
            };

            if (Morale.bRouting && Fac.MoraleDoctrine == EWW3MoraleDoctrine::Zealous)
            {
                Morale.bRouting = 0;
            }

            if (Morale.bRouting)
            {
                ActiveGoalFixed = ResolveTeamRoutAnchorMm(
                    Fac.TeamId,
                    Xf.FixedPos,
                    TerritorySys,
                    ExtTargets,
                    MinXmm,
                    MaxXmm,
                    MinYmm,
                    MaxYmm);
                ActiveDistToGoalSqMm = Xf.FixedPos.DistSqMm(ActiveGoalFixed);
                ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                bWantsMove = true;
                if (Morale.Morale01 > 0.45f)
                {
                    Morale.bRouting = 0;
                }
            }
            else if (Order.OrderType == EWW3MassOrderType::ForceFireGround)
            {
                const int64 StopRangeMm = FMath::Max<int64>(100, (RangeMm * 92LL) / 100LL);
                ActiveDistToGoalSqMm = Xf.FixedPos.DistSqMm(Order.GoalFixedPos);
                if (ActiveDistToGoalSqMm > StopRangeMm * StopRangeMm)
                {
                    ActiveGoalFixed = Order.GoalFixedPos;
                    bWantsMove = true;
                    Order.bGoalReached = 0;
                }
                else
                {
                    bWantsMove = false;
                    Order.bGoalReached = 1;
                }
                ProgState.ByDetId.Remove(IdFrag.DeterministicId);
            }
            else if (Order.OrderType == EWW3MassOrderType::Guard)
            {
                const int64 LeashMm = FMath::Max<int64>((RangeMm * 140LL) / 100LL, 18000LL);
                const int64 LeashMmSq = LeashMm * LeashMm;
                const int64 DistToAnchorSqMm = Xf.FixedPos.DistSqMm(Order.GoalFixedPos);
                if (TargetIdx != INDEX_NONE && !bInRangeToFire && Order.GoalFixedPos.DistSqMm(Proxies[TargetIdx].FixedPos) <= LeashMmSq)
                {
                    ActiveGoalFixed = Proxies[TargetIdx].FixedPos;
                    ActiveDistToGoalSqMm = Xf.FixedPos.DistSqMm(ActiveGoalFixed);
                    ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                    bWantsMove = true;
                }
                else if (!bInRangeToFire && DistToAnchorSqMm > ArrivalDistSqMm && !CheckNearGoalStallArrival(Order.GoalFixedPos, DistToAnchorSqMm))
                {
                    ActiveGoalFixed = Order.GoalFixedPos;
                    ActiveDistToGoalSqMm = DistToAnchorSqMm;
                    bWantsMove = true;
                    Order.bGoalReached = 0;
                }
                else
                {
                    Order.bGoalReached = 1;
                    ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                }
            }
            else if (Order.OrderType == EWW3MassOrderType::Move ||
                     Order.OrderType == EWW3MassOrderType::ReverseMove ||
                     Order.OrderType == EWW3MassOrderType::Retreat ||
                     Order.OrderType == EWW3MassOrderType::Patrol ||
                     Order.OrderType == EWW3MassOrderType::Scatter ||
                     (!bInRangeToFire && (Order.OrderType == EWW3MassOrderType::AttackMove || Order.OrderType == EWW3MassOrderType::AttackTarget)))
            {
                bool bTargetDeadOrMissing = false;
                bool bChasingLiveTarget = false;
                if (Order.OrderType == EWW3MassOrderType::AttackTarget)
                {
                    if (TargetIdx != INDEX_NONE)
                    {
                        ActiveGoalFixed = Proxies[TargetIdx].FixedPos;
                        bChasingLiveTarget = true;
                    }
                    else if (ExplicitExtTarget)
                    {
                        ActiveGoalFixed = FWW3FixedVec2::FromWorld(ExplicitExtTarget->WorldPos);
                        bChasingLiveTarget = true;
                    }
                    else if (Order.TargetDeterministicId != 0)
                    {
                        bTargetDeadOrMissing = true;
                    }
                }
                else if (TargetIdx != INDEX_NONE && Order.OrderType == EWW3MassOrderType::AttackMove)
                {
                    ActiveGoalFixed = Proxies[TargetIdx].FixedPos;
                    bChasingLiveTarget = true;
                }

                const int64 DistToGoalSqMm = Xf.FixedPos.DistSqMm(ActiveGoalFixed);
                ActiveDistToGoalSqMm = DistToGoalSqMm;

                const bool bBlockedNearGoalArrived = !bChasingLiveTarget && !bTargetDeadOrMissing &&
                    (Order.OrderType != EWW3MassOrderType::Patrol) &&
                    (DistToGoalSqMm > ArrivalDistSqMm) &&
                    CheckNearGoalStallArrival(ActiveGoalFixed, DistToGoalSqMm);

                if (!bTargetDeadOrMissing && !bBlockedNearGoalArrived && DistToGoalSqMm > ArrivalDistSqMm)
                {
                    bWantsMove = true;
                }
                else
                {
                    ProgState.ByDetId.Remove(IdFrag.DeterministicId);
                    FWW3QueuedOrder NextQueued;
                    if (Queue.Pop(NextQueued))
                    {
                        Order.OrderType = NextQueued.OrderType;
                        Order.GoalFixedPos = NextQueued.GoalFixedPos;
                        Order.GoalWorldPos = NextQueued.GoalFixedPos.ToWorld(0.f);
                        Order.TargetDeterministicId = NextQueued.TargetDeterministicId;
                        Order.bGoalReached = 0;
                        ActiveGoalFixed = Order.GoalFixedPos;
                        ActiveDistToGoalSqMm = Xf.FixedPos.DistSqMm(ActiveGoalFixed);
                        bWantsMove = (ActiveDistToGoalSqMm > ArrivalDistSqMm);
                    }
                    else
                    {
                        Order.bGoalReached = 1;
                        if (Order.OrderType == EWW3MassOrderType::Move ||
                            Order.OrderType == EWW3MassOrderType::ReverseMove ||
                            Order.OrderType == EWW3MassOrderType::Retreat ||
                            Order.OrderType == EWW3MassOrderType::Scatter ||
                            bTargetDeadOrMissing)
                        {
                            Order.OrderType = EWW3MassOrderType::Idle;
                        }
                    }
                }
            }
            else
            {
                ProgState.ByDetId.Remove(IdFrag.DeterministicId);
            }

            const float AgentNavRadiusUU = GetAgentNavRadiusForClass(IdFrag.UnitClass, Xf.RadiusUU);

            // Desired steering direction in 1000-scaled integer fixed point
            int64 DirX1000 = 0;
            int64 DirY1000 = 0;
            if (bWantsMove)
            {
                const int64 GoalDxMm = ActiveGoalFixed.Xmm - Xf.FixedPos.Xmm;
                const int64 GoalDyMm = ActiveGoalFixed.Ymm - Xf.FixedPos.Ymm;
                const int64 DistSqMm = GoalDxMm * GoalDxMm + GoalDyMm * GoalDyMm;

                // Zero blind-LOS driving: < 2500 UU ONLY goes straight if segment is verified traversable!
                bool bUseFlowField = false;
                if (NavDom != EWW3NavDomain::Aircraft && PathSys)
                {
                    bUseFlowField = (DistSqMm >= MacroFlowThresholdMmSq);
                    if (!bUseFlowField)
                    {
                        const FVector CurW = Xf.FixedPos.ToWorld(Xf.WorldPos.Z);
                        const FVector GoalW = ActiveGoalFixed.ToWorld(Xf.WorldPos.Z);
                        if (!PathSys->IsSegmentTraversable(CurW, GoalW, NavDom, AgentNavRadiusUU))
                        {
                            bUseFlowField = true;
                        }
                    }
                }

                if (bUseFlowField && PathSys)
                {
                    const FWW3FlowFieldQueryResult FF = PathSys->SampleMacroFlowField(Xf.FixedPos, ActiveGoalFixed, static_cast<uint8>(NavDom), TickNum);
                    if (!FF.Direction.IsNearlyZero())
                    {
                        DirX1000 = FMath::RoundToInt64(static_cast<double>(FF.Direction.X) * 1000.0);
                        DirY1000 = FMath::RoundToInt64(static_cast<double>(FF.Direction.Y) * 1000.0);
                    }
                    else
                    {
                        const int64 DistMm = FWW3FixedVec2::ISqrt64(DistSqMm);
                        if (DistMm > 0)
                        {
                            DirX1000 = (GoalDxMm * 1000LL) / DistMm;
                            DirY1000 = (GoalDyMm * 1000LL) / DistMm;
                        }
                    }
                }
                else
                {
                    const int64 DistMm = FWW3FixedVec2::ISqrt64(DistSqMm);
                    if (DistMm > 0)
                    {
                        DirX1000 = (GoalDxMm * 1000LL) / DistMm;
                        DirY1000 = (GoalDyMm * 1000LL) / DistMm;
                    }
                }
            }

            // Integer millimeter separation + hard non-penetration push against spatial neighbors + static obstacle repulsion
            int64 SepX1000 = 0;
            int64 SepY1000 = 0;
            int64 HardPushXmm = 0;
            int64 HardPushYmm = 0;

            if (IdFrag.UnitClass != EWW3MassUnitClass::Aircraft)
            {
                const int64 DefaultRadMm = (IdFrag.UnitClass == EWW3MassUnitClass::HeavyArmor || IdFrag.UnitClass == EWW3MassUnitClass::Artillery)
                    ? 3100LL : (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle ? 2400LL : 1150LL);
                const int64 MyRadMm = FMath::Max<int64>(FMath::RoundToInt64(static_cast<double>(Xf.RadiusUU) * 10.0), DefaultRadMm);
                const int64 QueryRMm = (MyRadMm * 31LL) / 10LL;
                const int64 QueryRMmSq = QueryRMm * QueryRMm;
                const float QueryRUU = static_cast<float>(QueryRMm) * 0.1f;
                const float CurXUU = static_cast<float>(Xf.FixedPos.Xmm) * 0.1f;
                const float CurYUU = static_cast<float>(Xf.FixedPos.Ymm) * 0.1f;
                int32 NeighborBudget = 24;

                Grid.QueryRadius(CurXUU, CurYUU, QueryRUU, [&](int32 OtherIdx) -> bool
                {
                    const FWW3MassSpatialProxy& Other = Proxies[OtherIdx];
                    if (Other.DeterministicId == IdFrag.DeterministicId || !Other.bAlive || Other.ArmorClass == 3) return true;

                    const int64 DxMm = Xf.FixedPos.Xmm - Other.FixedPos.Xmm;
                    const int64 DyMm = Xf.FixedPos.Ymm - Other.FixedPos.Ymm;
                    const int64 D2Mm = DxMm * DxMm + DyMm * DyMm;
                    if (D2Mm >= QueryRMmSq) return true;

                    const int64 OtherDefRadMm = (Other.ArmorClass == 2) ? 3100LL : (Other.ArmorClass == 1 ? 2400LL : 1150LL);
                    const int64 OtherRadMm = FMath::Max<int64>(Other.RadiusMm, OtherDefRadMm);
                    const int64 HardRMm = ((MyRadMm + OtherRadMm) * 105LL) / 100LL;
                    const int64 HardRMmSq = HardRMm * HardRMm;

                    if (D2Mm > 25LL && D2Mm < HardRMmSq)
                    {
                        const int64 DMm = FWW3FixedVec2::ISqrt64(D2Mm);
                        if (DMm > 0)
                        {
                            const int64 PenMm = HardRMm - DMm;
                            const int64 PushX1000 = (DxMm * 1000LL) / DMm;
                            const int64 PushY1000 = (DyMm * 1000LL) / DMm;
                            HardPushXmm += (PushX1000 * PenMm * 52LL) / 100000LL;
                            HardPushYmm += (PushY1000 * PenMm * 52LL) / 100000LL;
                            // Consistent right-hand tangential passing impulse prevents bridge head-on deadlocks
                            SepX1000 += (PushX1000 * 145LL - PushY1000 * 65LL) / 100LL;
                            SepY1000 += (PushY1000 * 145LL + PushX1000 * 65LL) / 100LL;
                            if (--NeighborBudget <= 0) return false;
                        }
                    }
                    else if (D2Mm > 25LL)
                    {
                        const int64 DMm = FWW3FixedVec2::ISqrt64(D2Mm);
                        if (DMm > 0 && QueryRMm > 0)
                        {
                            const int64 Weight1000 = ((QueryRMm - DMm) * 850LL) / QueryRMm;
                            SepX1000 += (DxMm * Weight1000) / DMm;
                            SepY1000 += (DyMm * Weight1000) / DMm;
                            if (--NeighborBudget <= 0) return false;
                        }
                    }
                    return true;
                });

                // Smooth static obstacle repulsion so Mass units glide cleanly around buildings/cliffs/banks before guardrail clamp
                if (PathSys)
                {
                    const FVector2D ObsRep = PathSys->SampleObstacleRepulsion(FVector2D(CurXUU, CurYUU), NavDom, AgentNavRadiusUU);
                    if (!ObsRep.IsNearlyZero())
                    {
                        SepX1000 += FMath::RoundToInt64(static_cast<double>(ObsRep.X) * 950.0);
                        SepY1000 += FMath::RoundToInt64(static_cast<double>(ObsRep.Y) * 950.0);
                    }
                }
            }

            // Canonical suppression + terrain + critical + retreat speed multipliers
            const float SupSpeedMult = WW3CombatRules::GetSuppressionSpeedMultiplier(Morale.Suppression01);
            const float TerrMult = PathSys ? PathSys->GetTerrainSpeedMultiplier(Xf.WorldPos, NavDom) : 1.0f;
            const float CritSpeedMult = ((Healths[i].CritFlags & static_cast<uint8>(EWW3VehicleCritFlag::EngineFire)) != 0)
                ? WW3CombatRules::EngineFireSpeedMult
                : 1.0f;
            const float RetreatSpeedMult = (Order.OrderType == EWW3MassOrderType::Retreat)
                ? WW3CombatRules::PlayerRetreatSpeedMult
                : 1.0f;
            int64 MaxSpeedMmPerSec = FMath::Max<int64>(100, FMath::RoundToInt64(
                static_cast<double>(Xf.MoveSpeedUU) * 10.0 * static_cast<double>(SupSpeedMult) *
                static_cast<double>(TerrMult) * static_cast<double>(CritSpeedMult) * static_cast<double>(RetreatSpeedMult)));
            if (bReverseMove)
            {
                MaxSpeedMmPerSec = (MaxSpeedMmPerSec * 65LL) / 100LL;
            }
            const int64 MaxStepMm = FMath::Max<int64>(1, (MaxSpeedMmPerSec * static_cast<int64>(FixedDtMs)) / 1000LL);

            // Combine desired direction + separation into target velocity (vehicles constrained to Yaw4096 heading!)
            const int64 CombX1000 = (bWantsMove ? DirX1000 : 0LL) + (SepX1000 * 72LL) / 100LL;
            const int64 CombY1000 = (bWantsMove ? DirY1000 : 0LL) + (SepY1000 * 72LL) / 100LL;
            const bool bIsGroundVehicle =
                (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle) ||
                (IdFrag.UnitClass == EWW3MassUnitClass::HeavyArmor) ||
                (IdFrag.UnitClass == EWW3MassUnitClass::Artillery);

            FWW3FixedVec2 TargetVelMmPerSec(0, 0);
            if (CombX1000 != 0 || CombY1000 != 0)
            {
                const int64 CombMag = FWW3FixedVec2::ISqrt64(CombX1000 * CombX1000 + CombY1000 * CombY1000);
                if (CombMag > 0)
                {
                    const int64 ClampedMag = FMath::Min<int64>(CombMag, 1000LL);
                    if (bIsGroundVehicle)
                    {
                        // Non-holonomic ground vehicle kinematics: smooth turn rate + short reverse gear (eliminates sideways hovercraft sliding!)
                        const int32 WantMoveYaw4096 = WW3SimMath::Atan2_4096(CombY1000, CombX1000);
                        const int32 FwdErr4096 = FMath::Abs(WW3SimMath::DeltaAngle4096(Xf.Yaw4096, WantMoveYaw4096));
                        const bool bShortAutoReverse = (!bReverseMove && bWantsMove && FwdErr4096 > 1365 && ActiveDistToGoalSqMm <= 6500LL * 6500LL);
                        const bool bUseReverseGear = bReverseMove || bShortAutoReverse;
                        const int32 HullTargetYaw4096 = bUseReverseGear
                            ? WW3SimMath::WrapAngle4096(WantMoveYaw4096 + 2048)
                            : WantMoveYaw4096;

                        const int32 TurnRate4096PerSec = (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle) ? 2450 : 1950;
                        const int32 MaxTurn4096 = FMath::Max(1, (TurnRate4096PerSec * FixedDtMs) / 1000);
                        Xf.Yaw4096 = WW3SimMath::MoveAngleToward4096(Xf.Yaw4096, HullTargetYaw4096, MaxTurn4096);
                        Xf.YawDeg = WW3SimMath::Angle4096ToDegrees(Xf.Yaw4096);

                        const int32 AlignErr4096 = FMath::Abs(WW3SimMath::DeltaAngle4096(Xf.Yaw4096, HullTargetYaw4096));
                        int64 Throttle1000 = 1000LL;
                        if (AlignErr4096 >= 680)
                        {
                            Throttle1000 = (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle) ? 220LL : 120LL;
                        }
                        else if (AlignErr4096 > 170)
                        {
                            Throttle1000 = 1000LL - ((static_cast<int64>(AlignErr4096 - 170) * 650LL) / 510LL);
                        }

                        const int64 EffMaxSpeedMm = bShortAutoReverse ? ((MaxSpeedMmPerSec * 65LL) / 100LL) : MaxSpeedMmPerSec;
                        const int64 DriveSign = bUseReverseGear ? -1LL : 1LL;
                        const int64 HullDirX1000 = DriveSign * static_cast<int64>(WW3SimMath::Cos1000(Xf.Yaw4096));
                        const int64 HullDirY1000 = DriveSign * static_cast<int64>(WW3SimMath::Sin1000(Xf.Yaw4096));
                        const int64 DriveSpeedMm = (EffMaxSpeedMm * ClampedMag * Throttle1000) / 1000000LL;
                        TargetVelMmPerSec.Xmm = (HullDirX1000 * DriveSpeedMm) / 1000LL;
                        TargetVelMmPerSec.Ymm = (HullDirY1000 * DriveSpeedMm) / 1000LL;
                    }
                    else
                    {
                        // Nimble/holonomic steering preserved for Infantry & Aircraft
                        TargetVelMmPerSec.Xmm = (CombX1000 * MaxSpeedMmPerSec * ClampedMag) / (CombMag * 1000LL);
                        TargetVelMmPerSec.Ymm = (CombY1000 * MaxSpeedMmPerSec * ClampedMag) / (CombMag * 1000LL);
                    }
                }
            }

            // Deterministic integer acceleration smoothing with exact snap-to-target (zero integer truncation creep)
            const int64 BlendNum = (IdFrag.UnitClass == EWW3MassUnitClass::Infantry) ? 55LL : 26LL;
            const int64 DeltaVx = TargetVelMmPerSec.Xmm - Xf.VelocityMmPerSec.Xmm;
            const int64 DeltaVy = TargetVelMmPerSec.Ymm - Xf.VelocityMmPerSec.Ymm;
            const int64 StepVx = (DeltaVx * BlendNum) / 100LL;
            const int64 StepVy = (DeltaVy * BlendNum) / 100LL;
            Xf.VelocityMmPerSec.Xmm = (StepVx != 0) ? (Xf.VelocityMmPerSec.Xmm + StepVx) : TargetVelMmPerSec.Xmm;
            Xf.VelocityMmPerSec.Ymm = (StepVy != 0) ? (Xf.VelocityMmPerSec.Ymm + StepVy) : TargetVelMmPerSec.Ymm;

            const FWW3FixedVec2 OldFixedPos = Xf.FixedPos;
            const FWW3FixedVec2 ProjectedGoal(
                OldFixedPos.Xmm + (Xf.VelocityMmPerSec.Xmm * static_cast<int64>(FixedDtMs)) / 1000LL,
                OldFixedPos.Ymm + (Xf.VelocityMmPerSec.Ymm * static_cast<int64>(FixedDtMs)) / 1000LL);

            FWW3FixedVec2 NextFixed = WW3SimMath::StepTowardMm(OldFixedPos, ProjectedGoal, MaxStepMm);
            NextFixed.Xmm = FMath::Clamp<int64>(NextFixed.Xmm + HardPushXmm, MinXmm, MaxXmm);
            NextFixed.Ymm = FMath::Clamp<int64>(NextFixed.Ymm + HardPushYmm, MinYmm, MaxYmm);

            bool bOnBridge = false;
            float FinalZ = 1040.f;
            if (NavDom != EWW3NavDomain::Aircraft)
            {
                FVector CandidateWorld = NextFixed.ToWorld(Xf.WorldPos.Z);
                if (PathSys)
                {
                    const float ClampR = (IdFrag.UnitClass == EWW3MassUnitClass::HeavyArmor) ? 260.f : (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle ? 200.f : 90.f);
                    PathSys->ClampPositionToBridgeOrLand(CandidateWorld, ClampR, NavDom, bOnBridge);
                    NextFixed = FWW3FixedVec2::FromWorld(CandidateWorld);
                    NextFixed.Xmm = FMath::Clamp<int64>(NextFixed.Xmm, MinXmm, MaxXmm);
                    NextFixed.Ymm = FMath::Clamp<int64>(NextFixed.Ymm, MinYmm, MaxYmm);
                    const float TerrainZ = PathSys->SampleTerrainHeightZ(CandidateWorld, true);
                    FinalZ = bOnBridge ? FMath::Max(TerrainZ, static_cast<float>(CandidateWorld.Z)) : TerrainZ;
                }
                else
                {
                    FinalZ = 0.f;
                }
            }

            Xf.FixedPos = NextFixed;
            if (NextFixed.DistSqMm(OldFixedPos) > 25LL)
            {
                Xf.LastMoveTick = TickNum + 1u;
            }
            Xf.WorldPos = NextFixed.ToWorld(FinalZ);
            Xf.Velocity = FVector2D(static_cast<float>(Xf.VelocityMmPerSec.Xmm) * 0.1f, static_cast<float>(Xf.VelocityMmPerSec.Ymm) * 0.1f);

            const int64 SpeedSqMm = Xf.VelocityMmPerSec.Xmm * Xf.VelocityMmPerSec.Xmm + Xf.VelocityMmPerSec.Ymm * Xf.VelocityMmPerSec.Ymm;
            if (SpeedSqMm > 2500LL) // > 50 mm/s = 5 UU/s
            {
                if (!bIsGroundVehicle)
                {
                    int32 WantYaw4096 = WW3SimMath::Atan2_4096(Xf.VelocityMmPerSec.Ymm, Xf.VelocityMmPerSec.Xmm);
                    if (bReverseMove)
                    {
                        WantYaw4096 = WW3SimMath::WrapAngle4096(WantYaw4096 + 2048);
                    }
                    const int32 TurnRate4096PerSec = (IdFrag.UnitClass == EWW3MassUnitClass::Infantry) ? 4800 : 1850;
                    const int32 MaxTurn4096 = FMath::Max(1, (TurnRate4096PerSec * FixedDtMs) / 1000);
                    Xf.Yaw4096 = WW3SimMath::MoveAngleToward4096(Xf.Yaw4096, WantYaw4096, MaxTurn4096);
                    Xf.YawDeg = WW3SimMath::Angle4096ToDegrees(Xf.Yaw4096);
                }
                Xf.AnimPhase += FixedDt * 5.0f;
            }

            // Slew idle turrets back toward hull heading when not engaging a target or force-firing
            if (TargetIdx == INDEX_NONE && !bInRangeToFire && Order.OrderType != EWW3MassOrderType::ForceFireGround)
            {
                const int32 MaxTurretReturn = FMath::Max(1, (2200 * FixedDtMs) / 1000);
                Xf.TurretYaw4096 = WW3SimMath::MoveAngleToward4096(Xf.TurretYaw4096, Xf.Yaw4096, MaxTurretReturn);
                Xf.TurretYawDeg = WW3SimMath::Angle4096ToDegrees(Xf.TurretYaw4096);
            }

            // Congestion stuck recovery: stamp temporary penalty if ground unit is blocked in a choke/bridge
            if (PathSys && NavDom != EWW3NavDomain::Aircraft && bWantsMove && !bInRangeToFire &&
                Morale.Suppression01 < 0.75f && MaxStepMm >= 40LL && ((TickNum + IdFrag.DeterministicId) & 15u) == 0u)
            {
                if (NextFixed.DistSqMm(OldFixedPos) < 16LL)
                {
                    PathSys->StampTemporaryCongestion(Xf.WorldPos, 420.f, 3.5f);
                }
            }
        }
    });
}

// ============================================================================
// Phase 6: Visual Sync, PerInstanceCustomData[4] & FoW Enemy Culling
// ============================================================================
void FWW3MassProcessorPipeline::ExecuteChunkedVisualSyncPhase(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx, const FVector& CameraWorldPos)
{
    if (!bQueriesInitialized || !SimCtx.ScratchVisualCandidates || !SimCtx.VisualArchetypes)
    {
        return;
    }

    TArray<FWW3MassVisualCandidate>& Candidates = *SimCtx.ScratchVisualCandidates;
    const TArray<FWW3MassArchetypeVisual>& VisualArchetypes = *SimCtx.VisualArchetypes;
    const UWW3FogOfWarSubsystem* FoW = SimCtx.FoW;
    const int32 LocalTeam = SimCtx.LocalPlayerTeam;
    const bool bFoWActive = (FoW != nullptr && !FoW->bFogDisabled);
    UWW3MassBattleSubsystem* MassBattle = SimCtx.World ? SimCtx.World->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;

    Candidates.Reset();

    VisualSyncQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3HealthFragment>    Healths    = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3TransformFragment> Xfs        = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3CombatFragment>    Combats    = ChunkCtx.GetFragmentView<FWW3CombatFragment>();
        TConstArrayView<FWW3FactionFragment>   Facs       = ChunkCtx.GetFragmentView<FWW3FactionFragment>();
        TArrayView<FWW3UnitIdentityFragment>   Ids        = ChunkCtx.GetMutableFragmentView<FWW3UnitIdentityFragment>();
        TArrayView<FWW3RenderLODFragment>      RenderLODs = ChunkCtx.GetMutableFragmentView<FWW3RenderLODFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;

            FWW3UnitIdentityFragment& IdFrag = Ids[i];
            if (!VisualArchetypes.IsValidIndex(IdFrag.MeshArchetypeIdx)) continue;

            const FWW3TransformFragment& Xf = Xfs[i];
            const FWW3CombatFragment& Combat = Combats[i];
            const FWW3FactionFragment& Fac = Facs[i];
            FWW3RenderLODFragment& RenderLOD = RenderLODs[i];

            // Friendly Team (LocalPlayerTeam) always visible; enemy Mass instances culled when hidden by FoW
            const bool bVisible = (Fac.TeamId == LocalTeam) || !bFoWActive || FoW->IsLocationVisible(Xf.WorldPos);
            RenderLOD.bVisibleToLocalTeam = bVisible ? 1 : 0;
            if (!bVisible)
            {
                continue;
            }

            const FWW3MassArchetypeVisual& Vis = VisualArchetypes[IdFrag.MeshArchetypeIdx];
            const float DistSq = FVector::DistSquared2D(Xf.WorldPos, CameraWorldPos);
            const uint8 InitialLOD = (DistSq <= UWW3MassBattleSubsystem::LOD0DistSqUU)
                ? 0u : ((DistSq <= UWW3MassBattleSubsystem::LOD1DistSqUU) ? 1u : 2u);
            IdFrag.CurrentLOD = InitialLOD;
            RenderLOD.ResolvedLOD = InitialLOD;

            // Populate all 4 PerInstanceCustomData floats: [0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash, [3]=HP01
            RenderLOD.CustomData[0] = static_cast<float>(Fac.TeamId);
            RenderLOD.CustomData[1] = Xf.AnimPhase;
            RenderLOD.CustomData[2] = FMath::Clamp(Combat.MuzzleFlashTimer / 0.12f, 0.f, 1.f);
            RenderLOD.CustomData[3] = FMath::Clamp(Healths[i].HP / FMath::Max(1.f, Healths[i].MaxHP), 0.f, 1.f);

            // Client-only presentation bob/lean (outside deterministic simulation)
            float SubtleBob = 0.f;
            float ForwardLeanPitch = 0.f;
            if (IdFrag.UnitClass == EWW3MassUnitClass::Infantry && Xf.Velocity.SizeSquared() > 100.f)
            {
                SubtleBob = FMath::Abs(FMath::Sin(Xf.AnimPhase)) * 5.8f;
                ForwardLeanPitch = -9.f;
            }
            else if (IdFrag.UnitClass == EWW3MassUnitClass::Aircraft)
            {
                SubtleBob = FMath::Sin(Xf.AnimPhase * 0.45f + static_cast<float>(IdFrag.DeterministicId) * 1.37f) * 16.f;
                ForwardLeanPitch = -6.f;
            }

            const FQuat WorldOrient =
                FRotator(ForwardLeanPitch, Xf.YawDeg, 0.f).Quaternion() *
                FRotator(0.f, Vis.MeshYawOffsetDeg, 0.f).Quaternion();

            FWW3MassVisualCandidate Cand;
            Cand.Transform = FTransform(
                WorldOrient,
                Xf.WorldPos + FVector(0.f, 0.f, Vis.ZOffset + SubtleBob),
                FVector(Xf.VisualScale));
            Cand.CustomData[0] = RenderLOD.CustomData[0];
            Cand.CustomData[1] = RenderLOD.CustomData[1];
            Cand.CustomData[2] = RenderLOD.CustomData[2];
            Cand.CustomData[3] = RenderLOD.CustomData[3];
            Cand.DistSqToCamera   = DistSq;
            Cand.DeterministicId  = IdFrag.DeterministicId;
            Cand.MeshArchetypeIdx = IdFrag.MeshArchetypeIdx;
            Cand.bSelected        = Fac.bSelected;
            Cand.bInDugout        = Fac.bInDugout;
            Cand.RadiusUU         = Xf.RadiusUU;
            Cand.WorldPos         = Xf.WorldPos;
            Cand.YawDeg           = Xf.YawDeg;
            Candidates.Add(Cand);

            if (MassBattle && Vis.TurretISM != nullptr)
            {
                MassBattle->RecordVisualTurretYaw(IdFrag.DeterministicId, Xf.TurretYawDeg);
            }
        }
    });
}

// ============================================================================
// Chunked Deterministic Checksum (Chunk-Layout Invariant)
// ============================================================================
uint64 FWW3MassProcessorPipeline::ExecuteChunkedChecksum(FMassExecutionContext& ExecCtx, FWW3MassSimContext& SimCtx) const
{
    if (!bQueriesInitialized || !SimCtx.ScratchChecksumEntries)
    {
        return 0ULL;
    }

    TArray<TPair<uint32, uint64>>& Entries = *SimCtx.ScratchChecksumEntries;
    Entries.Reset();

    ChecksumQuery.ForEachEntityChunk(ExecCtx, [&Entries](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3CombatFragment>       Combats = ChunkCtx.GetFragmentView<FWW3CombatFragment>();
        TConstArrayView<FWW3MoraleFragment>       Morales = ChunkCtx.GetFragmentView<FWW3MoraleFragment>();
        TConstArrayView<FWW3OrderFragment>        Orders  = ChunkCtx.GetFragmentView<FWW3OrderFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            uint64 H = UWW3LockstepSubsystem::FnvOffsetBasis;
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Ids[i].DeterministicId));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].FixedPos.Xmm));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].FixedPos.Ymm));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].VelocityMmPerSec.Xmm));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].VelocityMmPerSec.Ymm));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].Yaw4096));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Xfs[i].LastMoveTick));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(Healths[i].HP * 100.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Healths[i].bAlive));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Healths[i].bAbandoned));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Healths[i].CritFlags));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Combats[i].Ammo));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(Combats[i].CooldownRemaining * 1000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(Morales[i].Morale01 * 1000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(FMath::RoundToInt(Morales[i].Suppression01 * 1000.f)));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Morales[i].bRouting));
            H = UWW3LockstepSubsystem::HashMix64(H, static_cast<uint64>(Orders[i].OrderType));
            Entries.Emplace(Ids[i].DeterministicId, H);
        }
    });

    Entries.Sort([](const TPair<uint32, uint64>& A, const TPair<uint32, uint64>& B)
    {
        return A.Key < B.Key;
    });

    uint64 Hash = UWW3LockstepSubsystem::FnvOffsetBasis;
    for (const TPair<uint32, uint64>& Pair : Entries)
    {
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, Pair.Value);
    }
    if (SimCtx.Lockstep)
    {
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, SimCtx.Lockstep->GetRngState());
    }
    return Hash;
}
