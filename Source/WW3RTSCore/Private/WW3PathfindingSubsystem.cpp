#include "WW3PathfindingSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Algo/Reverse.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    float PointToSegDist2D(const FVector2D& P, const FVector2D& A, const FVector2D& B, float* OutT = nullptr)
    {
        const FVector2D AB = B - A;
        const float L2 = AB.SizeSquared();
        if (L2 < 1e-4f) { if (OutT) *OutT = 0.f; return FVector2D::Distance(P, A); }
        const float T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / L2, 0.f, 1.f);
        if (OutT) *OutT = T;
        return FVector2D::Distance(P, A + AB * T);
    }

    static constexpr uint32 WW3BakedNavMagic = 0x57334E56u; // 'W3NV'
    static constexpr uint32 WW3BakedNavVersion = 1u;

    struct FWW3BakedNavHeader
    {
        uint32 Magic = WW3BakedNavMagic;
        uint32 Version = WW3BakedNavVersion;
        int32 GridW = 0;
        int32 GridH = 0;
        float MinX = 0.f;
        float MaxX = 0.f;
        float MinY = 0.f;
        float MaxY = 0.f;
    };
}

void UWW3PathfindingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    const int32 TotalCells = GridW * GridH;
    Cells.SetNumZeroed(TotalCells);
    CongestionPenalty.SetNumZeroed(TotalCells);
    GroundClearance.SetNumZeroed(TotalCells);
    InfantryClearance.SetNumZeroed(TotalCells);
    NavalClearance.SetNumZeroed(TotalCells);
    GroundIslandId.SetNumZeroed(TotalCells);
    InfantryIslandId.SetNumZeroed(TotalCells);
    NavalIslandId.SetNumZeroed(TotalCells);
    StampedStaticObstacleActors.Reset();
    RegisteredStaticObstacles.Reset();
    ActiveCongestionCells.Reset();
    bCongestionDirty = false;
    bHadActiveCongestion = false;
    LastCongestionInvalidateTick = 0;
    ScratchGScore.SetNumUninitialized(TotalCells);
    ScratchCameFrom.SetNumUninitialized(TotalCells);
    ScratchVisitStamp.SetNumZeroed(TotalCells);
    ScratchClosedStamp.SetNumZeroed(TotalCells);
    ScratchFlowDist.SetNumUninitialized(TotalCells);
    ScratchIslandQueue.Reserve(TotalCells);
    ScratchOpenHeap.Reserve(1024);
    FlowCache.Reserve(MaxFlowCacheEntries);
    AStarSearchStamp = 1;
    bGridBuilt = false;
    NavGeneration = 1;
    BoundsMinX = MinX;
    BoundsMaxX = MaxX;
    BoundsMinY = MinY;
    BoundsMaxY = MaxY;
    DynCellSizeX = CellSizeX;
    DynCellSizeY = CellSizeY;
    ResetFlowFieldCache();
}

void UWW3PathfindingSubsystem::Deinitialize()
{
    ResetNavigation();
    Super::Deinitialize();
}

void UWW3PathfindingSubsystem::ConfigureBounds(const FWW3MapBounds& InBounds)
{
    const FVector2D MinU = InBounds.MinUU();
    const FVector2D MaxU = InBounds.MaxUU();
    BoundsMinX = FMath::Min(MinU.X, MaxU.X - 100.f);
    BoundsMaxX = FMath::Max(MaxU.X, BoundsMinX + 100.f);
    BoundsMinY = FMath::Min(MinU.Y, MaxU.Y - 100.f);
    BoundsMaxY = FMath::Max(MaxU.Y, BoundsMinY + 100.f);
    DynCellSizeX = (BoundsMaxX - BoundsMinX) / static_cast<float>(GridW);
    DynCellSizeY = (BoundsMaxY - BoundsMinY) / static_cast<float>(GridH);

    if (!InBounds.Bridges.IsEmpty())
    {
        Bridges = InBounds.Bridges;
    }
    ++NavGeneration;
    ResetFlowFieldCache();
}

bool UWW3PathfindingSubsystem::LoadBakedNavGrid(const FString& MapId)
{
    if (MapId.IsEmpty())
    {
        return false;
    }

    const FString FilePath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("NavGrids"), MapId + TEXT(".ww3nav"));
    TArray<uint8> Bytes;
    if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
    {
        return false;
    }

    const int32 TotalCells = GridW * GridH;
    const int64 ExpectedSize = static_cast<int64>(sizeof(FWW3BakedNavHeader)) + static_cast<int64>(TotalCells) * static_cast<int64>(sizeof(FNavCell));
    if (Bytes.Num() != ExpectedSize)
    {
        UE_LOG(LogWW3Core, Warning, TEXT("Pathfinding: Baked navgrid '%s' size mismatch (%d vs %lld). Falling back to live trace."), *FilePath, Bytes.Num(), ExpectedSize);
        return false;
    }

    FWW3BakedNavHeader Header;
    FMemory::Memcpy(&Header, Bytes.GetData(), sizeof(FWW3BakedNavHeader));
    if (Header.Magic != WW3BakedNavMagic || Header.Version != WW3BakedNavVersion || Header.GridW != GridW || Header.GridH != GridH)
    {
        UE_LOG(LogWW3Core, Warning, TEXT("Pathfinding: Baked navgrid '%s' header invalid. Falling back to live trace."), *FilePath);
        return false;
    }

    BoundsMinX = Header.MinX;
    BoundsMaxX = Header.MaxX;
    BoundsMinY = Header.MinY;
    BoundsMaxY = Header.MaxY;
    DynCellSizeX = FMath::Max(1.f, (BoundsMaxX - BoundsMinX) / static_cast<float>(GridW));
    DynCellSizeY = FMath::Max(1.f, (BoundsMaxY - BoundsMinY) / static_cast<float>(GridH));

    Cells.SetNumUninitialized(TotalCells);
    FMemory::Memcpy(Cells.GetData(), Bytes.GetData() + sizeof(FWW3BakedNavHeader), TotalCells * sizeof(FNavCell));
    StampedStaticObstacleActors.Reset();
    bGridBuilt = true;
    RebuildClearanceAndIslands();
    ++NavGeneration;
    ResetFlowFieldCache();

    UE_LOG(LogWW3Core, Log, TEXT("Pathfinding: Loaded baked %dx%d NavGrid '%s' (0 startup raycasts)."), GridW, GridH, *MapId);
    return true;
}

void UWW3PathfindingSubsystem::ResetNavigation()
{
    const int32 TotalCells = GridW * GridH;
    Cells.SetNumZeroed(TotalCells);
    CongestionPenalty.SetNumZeroed(TotalCells);
    GroundClearance.SetNumZeroed(TotalCells);
    InfantryClearance.SetNumZeroed(TotalCells);
    NavalClearance.SetNumZeroed(TotalCells);
    GroundIslandId.SetNumZeroed(TotalCells);
    InfantryIslandId.SetNumZeroed(TotalCells);
    NavalIslandId.SetNumZeroed(TotalCells);
    StampedStaticObstacleActors.Reset();
    RegisteredStaticObstacles.Reset();
    ActiveCongestionCells.Reset();
    bCongestionDirty = false;
    bHadActiveCongestion = false;
    LastCongestionInvalidateTick = 0;
    Bridges.Reset();
    bGridBuilt = false;
    ++NavGeneration;
    ResetFlowFieldCache();
}

void UWW3PathfindingSubsystem::ResetFlowFieldCache()
{
    FlowCache.Reset();
    if (!ActiveCongestionCells.IsEmpty())
    {
        for (int32 Idx : ActiveCongestionCells)
        {
            if (CongestionPenalty.IsValidIndex(Idx))
            {
                CongestionPenalty[Idx] = 0.f;
            }
        }
        ActiveCongestionCells.Reset();
    }
    bCongestionDirty = false;
    bHadActiveCongestion = false;
    LastCongestionInvalidateTick = 0;
    LastBudgetTick = TNumericLimits<uint32>::Max();
    RebuildsUsedThisTick = 0;
    ActiveMaxRebuildsPerTick = MaxFlowFieldRebuildsPerTick;
    FallbackMonotonicTick = 0;
    FlowCacheHits = 0;
    FlowCacheMisses = 0;
    FlowCacheBudgetDeferrals = 0;
}

void UWW3PathfindingSubsystem::WorldToCell(const FVector& W, int32& OutGX, int32& OutGY) const
{
    OutGX = FMath::Clamp(FMath::FloorToInt((W.X - BoundsMinX) / DynCellSizeX), 0, GridW - 1);
    OutGY = FMath::Clamp(FMath::FloorToInt((W.Y - BoundsMinY) / DynCellSizeY), 0, GridH - 1);
}

FVector UWW3PathfindingSubsystem::CellToWorld(int32 GX, int32 GY) const
{
    const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
    const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
    const float Z = (InBounds(GX, GY) && Cells.Num() == GridW * GridH) ? Cells[CellIdx(GX, GY)].HeightZ : 0.f;
    return FVector(X, Y, Z);
}

void UWW3PathfindingSubsystem::RegisterBridgeCorridor(const FVector2D& StartXY, const FVector2D& EndXY, float HalfWidthUU, float DeckZ)
{
    FWW3BridgeCorridor B;
    B.CorridorId = FName(*FString::Printf(TEXT("Bridge_%d"), Bridges.Num()));
    B.StartMm = FWW3FixedVec2::FromWorld(FVector(StartXY.X, StartXY.Y, 0.f));
    B.EndMm = FWW3FixedVec2::FromWorld(FVector(EndXY.X, EndXY.Y, 0.f));
    B.HalfWidthMm = FMath::RoundToInt(FMath::Max(260.f, HalfWidthUU) * static_cast<float>(FWW3FixedVec2::MmPerUU));
    B.DeckHeightMm = FMath::RoundToInt(DeckZ * static_cast<float>(FWW3FixedVec2::MmPerUU));
    Bridges.Add(B);

    const float EffHalfW = B.HalfWidthUU();
    if (Cells.Num() == GridW * GridH)
    {
        for (int32 GY = 0; GY < GridH; ++GY)
        {
            const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
            for (int32 GX = 0; GX < GridW; ++GX)
            {
                const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
                const float D = PointToSegDist2D(FVector2D(X, Y), StartXY, EndXY);
                if (D <= EffHalfW)
                {
                    FNavCell& C = Cells[CellIdx(GX, GY)];
                    // Preserve FLAG_WATER underneath bridges so Naval units can sail cleanly under bridge spans
                    C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                    C.HeightZ = FMath::Max(C.HeightZ, DeckZ);
                    C.SlopeDeg = 0.f;
                }
            }
        }
        if (bGridBuilt)
        {
            RebuildClearanceAndIslands();
        }
        ++NavGeneration;
        FlowCache.Reset();
    }
}

void UWW3PathfindingSubsystem::BuildNavigationGridFromWorld(bool bMapHasWater)
{
    UWorld* World = GetWorld();
    if (!World) return;

    const double StartSec = FPlatformTime::Seconds();
    Cells.SetNumZeroed(GridW * GridH);
    StampedStaticObstacleActors.Reset();
    ResetFlowFieldCache();
    ++NavGeneration;

    // 1. Multi-sample geometry capture (center + 4 shared cell-corner sub-samples) across the 256x200 grid
    //    so narrow walls, cliffs, and water channels never slip between cell centers.
    //    Use bTraceComplex=true so sculpted Chaos TriMesh DEM terrains (CTF_UseComplexAsSimple) ALWAYS hit accurately,
    //    and explicitly ignore any WaterPlane actors so coastal maps never falsely mark dry land as water.
    FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3NavGridBuild), true);
    for (TActorIterator<AActor> WIt(World); WIt; ++WIt)
    {
        if (AActor* A = *WIt)
        {
            const FString N = A->GetName();
            if (N.Contains(TEXT("WaterPlane"), ESearchCase::IgnoreCase) || N.Contains(TEXT("ShoreFoam"), ESearchCase::IgnoreCase))
            {
                QP.AddIgnoredActor(A);
            }
        }
    }
    const FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);

    auto IsBridgeActor = [](const AActor* Act) -> bool
    {
        if (!Act) return false;
        const FString Name = Act->GetName();
        if (Name.Contains(TEXT("WW3_Env_Bridge"), ESearchCase::IgnoreCase) ||
            Name.Contains(TEXT("Bridge"), ESearchCase::IgnoreCase))
        {
            return true;
        }
        for (const FName& Tag : Act->Tags)
        {
            const FString TagStr = Tag.ToString();
            if (TagStr.Contains(TEXT("WW3_Env_Bridge"), ESearchCase::IgnoreCase) ||
                TagStr.Contains(TEXT("Bridge"), ESearchCase::IgnoreCase))
            {
                return true;
            }
        }
        return false;
    };

    for (int32 GY = 0; GY < GridH; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            FNavCell& C = Cells[CellIdx(GX, GY)];
            FHitResult Hit;
            if (World->LineTraceSingleByObjectType(Hit, FVector(X, Y, 4500.f), FVector(X, Y, -1800.f), ObjParams, QP))
            {
                C.HeightZ = static_cast<float>(Hit.ImpactPoint.Z);
                const float CosA = FMath::Clamp(static_cast<float>(Hit.ImpactNormal.Z), -1.f, 1.f);
                C.SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(CosA));
                if (IsBridgeActor(Hit.GetActor()))
                {
                    C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                    C.SlopeDeg = 0.f;
                    if (bMapHasWater)
                    {
                        FHitResult UnderHit;
                        FCollisionQueryParams UnderQP = QP;
                        UnderQP.AddIgnoredActor(Hit.GetActor());
                        if (World->LineTraceSingleByObjectType(UnderHit, FVector(X, Y, static_cast<float>(Hit.ImpactPoint.Z) - 30.f), FVector(X, Y, -1800.f), ObjParams, UnderQP))
                        {
                            if (static_cast<float>(UnderHit.ImpactPoint.Z) < -26.f)
                            {
                                C.Flags |= FLAG_WATER;
                            }
                        }
                    }
                }
                else if (bMapHasWater && C.HeightZ < -26.f)
                {
                    C.Flags |= FLAG_WATER;
                }
            }
            else
            {
                C.HeightZ = 0.f;
                C.SlopeDeg = 0.f;
            }
        }
    }

    // 1b. Shared cell-corner sub-sample traces ((GridW+1)x(GridH+1)) to catch thin walls, cliff edges & narrow canals
    {
        struct FCornerSample
        {
            float Z = 0.f;
            float SlopeDeg = 0.f;
            uint8 bHit = 0;
            uint8 bWater = 0;
            uint8 bBridge = 0;
        };
        const int32 CornerW = GridW + 1;
        const int32 CornerH = GridH + 1;
        TArray<FCornerSample> Corners;
        Corners.SetNumZeroed(CornerW * CornerH);

        for (int32 CY = 0; CY < CornerH; ++CY)
        {
            const float Y = BoundsMinY + static_cast<float>(CY) * DynCellSizeY;
            for (int32 CX = 0; CX < CornerW; ++CX)
            {
                const float X = BoundsMinX + static_cast<float>(CX) * DynCellSizeX;
                FHitResult Hit;
                if (World->LineTraceSingleByObjectType(Hit, FVector(X, Y, 4500.f), FVector(X, Y, -1800.f), ObjParams, QP))
                {
                    FCornerSample& S = Corners[CY * CornerW + CX];
                    S.Z = static_cast<float>(Hit.ImpactPoint.Z);
                    const float CosA = FMath::Clamp(static_cast<float>(Hit.ImpactNormal.Z), -1.f, 1.f);
                    S.SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(CosA));
                    S.bHit = 1;
                    if (IsBridgeActor(Hit.GetActor()))
                    {
                        S.bBridge = 1;
                        S.SlopeDeg = 0.f;
                    }
                    else if (bMapHasWater && S.Z < -26.f)
                    {
                        S.bWater = 1;
                    }
                }
            }
        }

        const float DiagHalfUU = FMath::Max(25.f, 0.5f * FMath::Sqrt(DynCellSizeX * DynCellSizeX + DynCellSizeY * DynCellSizeY));
        for (int32 GY = 0; GY < GridH; ++GY)
        {
            for (int32 GX = 0; GX < GridW; ++GX)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (C.Flags & FLAG_BRIDGE) continue;

                const FCornerSample* CS[4] = {
                    &Corners[GY * CornerW + GX],
                    &Corners[GY * CornerW + (GX + 1)],
                    &Corners[(GY + 1) * CornerW + GX],
                    &Corners[(GY + 1) * CornerW + (GX + 1)]
                };

                int32 WaterCorners = 0;
                int32 SteepCorners = 0;
                float MaxCornerDeltaZ = 0.f;
                float MaxCornerSlope = 0.f;
                for (int32 k = 0; k < 4; ++k)
                {
                    const FCornerSample& S = *CS[k];
                    if (!S.bHit || S.bBridge) continue;
                    if (S.bWater)
                    {
                        ++WaterCorners;
                        continue;
                    }
                    const float DZ = FMath::Abs(S.Z - C.HeightZ);
                    MaxCornerDeltaZ = FMath::Max(MaxCornerDeltaZ, DZ);
                    if (S.SlopeDeg > 36.f)
                    {
                        ++SteepCorners;
                        MaxCornerSlope = FMath::Max(MaxCornerSlope, S.SlopeDeg);
                    }
                }

                if (bMapHasWater && !(C.Flags & FLAG_WATER))
                {
                    if (WaterCorners >= 2)
                    {
                        C.Flags |= FLAG_WATER;
                        continue;
                    }
                    if (WaterCorners == 1 && C.HeightZ < 15.f)
                    {
                        C.SlopeDeg = FMath::Max(C.SlopeDeg, 24.f);
                    }
                }

                if (!(C.Flags & FLAG_WATER))
                {
                    if (MaxCornerDeltaZ > 94.f)
                    {
                        const float StepSlope = FMath::RadiansToDegrees(FMath::Atan2(MaxCornerDeltaZ, DiagHalfUU));
                        C.SlopeDeg = FMath::Max(C.SlopeDeg, StepSlope);
                    }
                    if (SteepCorners >= 2)
                    {
                        C.SlopeDeg = FMath::Max(C.SlopeDeg, MaxCornerSlope);
                    }
                }
            }
        }
    }

    // 2. Dynamic World-Actor Bridge Detection (P2-GPY-02): scan world actors matching WW3_Env_Bridge or Bridge
    if (Bridges.IsEmpty())
    {
        TArray<FWW3BridgeCorridor> DiscoveredBridges;
        // 1. Stamp explicitly registered building footprint OBBs (minimal padding so city streets & alleys remain cleanly passable)
    for (FRegisteredStaticObstacleBox& Box : RegisteredStaticObstacles)
    {
        if (Box.bStamped) continue;
        if (IsOnRoadOrBridge(Box.CenterWorld)) continue;
        const FVector Half3(
            FMath::Clamp(static_cast<float>(Box.HalfExtentsXY.X), 25.f, 2400.f),
            FMath::Clamp(static_cast<float>(Box.HalfExtentsXY.Y), 25.f, 2400.f),
            240.f);
        SetBuildingObstacleOBBInternal(Box.CenterWorld, Half3, Box.YawDeg, true, true, false, 6.f);
        Box.bStamped = true;
        ++StampedCount;
    }

    for (TActorIterator<AActor> It(World); It; ++It)
        {
            AActor* Actor = *It;
            if (!IsValid(Actor)) continue;

            const FString ActorName = Actor->GetName();
            bool bMatchesBridge =
                ActorName.Contains(TEXT("WW3_Env_Bridge"), ESearchCase::IgnoreCase) ||
                ActorName.Contains(TEXT("Bridge"), ESearchCase::IgnoreCase);
            if (!bMatchesBridge)
            {
                for (const FName& Tag : Actor->Tags)
                {
                    const FString TagStr = Tag.ToString();
                    if (TagStr.Contains(TEXT("WW3_Env_Bridge"), ESearchCase::IgnoreCase) ||
                        TagStr.Contains(TEXT("Bridge"), ESearchCase::IgnoreCase))
                    {
                        bMatchesBridge = true;
                        break;
                    }
                }
            }
            if (!bMatchesBridge) continue;

            const FBox Bounds = Actor->GetComponentsBoundingBox(false);
            if (!Bounds.IsValid) continue;

            const FVector Size = Bounds.GetSize();
            const float MaxHoriz = static_cast<float>(FMath::Max(Size.X, Size.Y));
            const float MinHoriz = static_cast<float>(FMath::Min(Size.X, Size.Y));
            if (MaxHoriz < 250.f || MinHoriz < 100.f) continue;

            const FVector Center = Bounds.GetCenter();
            int32 CGX = 0, CGY = 0;
            WorldToCell(Center, CGX, CGY);
            const float CellZ = InBounds(CGX, CGY) ? Cells[CellIdx(CGX, CGY)].HeightZ : static_cast<float>(Center.Z);
            const float DeckZ = FMath::Clamp(CellZ, static_cast<float>(Bounds.Min.Z), static_cast<float>(Bounds.Max.Z));

            FVector2D StartXY, EndXY;
            float HalfWidthUU = 580.f;
            if (Size.X >= Size.Y)
            {
                StartXY = FVector2D(static_cast<float>(Bounds.Min.X), static_cast<float>(Center.Y));
                EndXY   = FVector2D(static_cast<float>(Bounds.Max.X), static_cast<float>(Center.Y));
                HalfWidthUU = FMath::Max(260.f, static_cast<float>(Size.Y) * 0.5f);
            }
            else
            {
                StartXY = FVector2D(static_cast<float>(Center.X), static_cast<float>(Bounds.Min.Y));
                EndXY   = FVector2D(static_cast<float>(Center.X), static_cast<float>(Bounds.Max.Y));
                HalfWidthUU = FMath::Max(260.f, static_cast<float>(Size.X) * 0.5f);
            }

            // Skip near-duplicate overlapping bridge entries
            const FVector2D MidXY = (StartXY + EndXY) * 0.5f;
            bool bDuplicate = false;
            for (const FWW3BridgeCorridor& Existing : DiscoveredBridges)
            {
                const FVector2D ExistingMid = (Existing.StartUU() + Existing.EndUU()) * 0.5f;
                if (FVector2D::DistSquared(MidXY, ExistingMid) < FMath::Square(300.f))
                {
                    bDuplicate = true;
                    break;
                }
            }
            if (bDuplicate) continue;

            FWW3BridgeCorridor B;
            B.CorridorId = FName(*ActorName);
            B.StartMm = FWW3FixedVec2::FromWorld(FVector(StartXY.X, StartXY.Y, 0.f));
            B.EndMm = FWW3FixedVec2::FromWorld(FVector(EndXY.X, EndXY.Y, 0.f));
            B.HalfWidthMm = FMath::RoundToInt(HalfWidthUU * static_cast<float>(FWW3FixedVec2::MmPerUU));
            B.DeckHeightMm = FMath::RoundToInt(DeckZ * static_cast<float>(FWW3FixedVec2::MmPerUU));
            DiscoveredBridges.Add(B);
        }

        // Canonical sort for lockstep determinism
        DiscoveredBridges.Sort([](const FWW3BridgeCorridor& A, const FWW3BridgeCorridor& B)
        {
            if (A.StartMm.Xmm != B.StartMm.Xmm) return A.StartMm.Xmm < B.StartMm.Xmm;
            return A.StartMm.Ymm < B.StartMm.Ymm;
        });

        for (const FWW3BridgeCorridor& B : DiscoveredBridges)
        {
            Bridges.Add(B);
        }
    }

    // Fallback to default 3 Straits of Thunder bridges ONLY if zero bridge actors were found on a water map
    if (bMapHasWater && Bridges.IsEmpty())
    {
        const float BridgeYs[3] = { -4800.f, 0.f, 4800.f };
        for (float BY : BridgeYs)
        {
            const float CX = 1150.f * FMath::Sin(BY / 4600.f) + 520.f * FMath::Cos(BY / 9500.f) - 0.14f * BY;
            RegisterBridgeCorridor(FVector2D(CX - 2350.f, BY), FVector2D(CX + 2350.f, BY), 580.f, 16.f);
        }
    }
    else
    {
        for (FWW3BridgeCorridor& B : Bridges)
        {
            FVector2D StartXY = B.StartUU();
            FVector2D EndXY   = B.EndUU();
            const float HalfW = FMath::Max(320.f, B.HalfWidthUU());
            const float DeckZ = B.DeckZUU();

            // On wider real-world DEM sea straits/canals (e.g. Hormuz/Taiwan/Suez/Gibraltar), extend bridge causeway
            // endpoints automatically until they connect cleanly to dry passable land on both banks!
            if (bMapHasWater)
            {
                FVector2D Dir = (EndXY - StartXY);
                const float Len = Dir.Size();
                if (Len > 100.f)
                {
                    Dir /= Len;
                    auto ExtendToDryBank = [&](FVector2D& EndPt, const FVector2D& StepDir)
                    {
                        for (int32 s = 0; s < 22; ++s)
                        {
                            int32 CGX, CGY;
                            WorldToCell(FVector(EndPt.X, EndPt.Y, 0.f), CGX, CGY);
                            const FNavCell& Cell = Cells[CellIdx(CGX, CGY)];
                            if (!(Cell.Flags & FLAG_WATER) && Cell.HeightZ >= 12.f && Cell.SlopeDeg <= 28.f)
                            {
                                EndPt += StepDir * 280.f; // Smooth dry-bank approach ramp overlap
                                break;
                            }
                            EndPt += StepDir * 180.f;
                        }
                    };
                    ExtendToDryBank(StartXY, -Dir);
                    ExtendToDryBank(EndXY, Dir);
                    B.StartMm = FWW3FixedVec2::FromWorld(FVector(StartXY.X, StartXY.Y, 0.f));
                    B.EndMm   = FWW3FixedVec2::FromWorld(FVector(EndXY.X, EndXY.Y, 0.f));
                }
            }

            for (int32 GY = 0; GY < GridH; ++GY)
            {
                const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
                for (int32 GX = 0; GX < GridW; ++GX)
                {
                    const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
                    if (PointToSegDist2D(FVector2D(X, Y), StartXY, EndXY) <= HalfW)
                    {
                        FNavCell& C = Cells[CellIdx(GX, GY)];
                        C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                        C.HeightZ = FMath::Max(C.HeightZ, DeckZ);
                        C.SlopeDeg = 0.f;
                    }
                }
            }
        }
    }

    // Ensure deep water channel continuity under bridge spans so Naval vessels can sail cleanly under bridges
    if (bMapHasWater)
    {
        TArray<int32> UnderBridgeWaterCells;
        for (int32 GY = 5; GY < GridH - 5; ++GY)
        {
            for (int32 GX = 1; GX < GridW - 1; ++GX)
            {
                const FNavCell& C = Cells[CellIdx(GX, GY)];
                if ((C.Flags & FLAG_BRIDGE) && !(C.Flags & FLAG_WATER))
                {
                    const bool bWaterNorth = (Cells[CellIdx(GX, GY + 5)].Flags & FLAG_WATER) != 0;
                    const bool bWaterSouth = (Cells[CellIdx(GX, GY - 5)].Flags & FLAG_WATER) != 0;
                    if (bWaterNorth && bWaterSouth)
                    {
                        UnderBridgeWaterCells.Add(CellIdx(GX, GY));
                    }
                }
            }
        }
        for (int32 Idx : UnderBridgeWaterCells)
        {
            Cells[Idx].Flags |= FLAG_WATER;
        }
    }

    // 3. Stamp paved road network from UWW3TerritorySubsystem so vehicles prefer roads naturally
    if (UWW3TerritorySubsystem* Terr = World->GetSubsystem<UWW3TerritorySubsystem>())
    {
        const TArray<FWW3SupplyNode>& Nodes = Terr->GetRoadNodes();
        for (int32 i = 0; i < Nodes.Num(); ++i)
        {
            for (int32 Nb : Nodes[i].Neighbors)
            {
                if (Nb <= i || !Nodes.IsValidIndex(Nb)) continue;
                const FVector2D A(Nodes[i].Location.X, Nodes[i].Location.Y);
                const FVector2D B(Nodes[Nb].Location.X, Nodes[Nb].Location.Y);
                const float MinRX = FMath::Min(A.X, B.X) - 520.f;
                const float MaxRX = FMath::Max(A.X, B.X) + 520.f;
                const float MinRY = FMath::Min(A.Y, B.Y) - 520.f;
                const float MaxRY = FMath::Max(A.Y, B.Y) + 520.f;
                int32 X0, Y0, X1, Y1;
                WorldToCell(FVector(MinRX, MinRY, 0.f), X0, Y0);
                WorldToCell(FVector(MaxRX, MaxRY, 0.f), X1, Y1);
                for (int32 GY = Y0; GY <= Y1; ++GY)
                {
                    const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
                    for (int32 GX = X0; GX <= X1; ++GX)
                    {
                        const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
                        if (PointToSegDist2D(FVector2D(X, Y), A, B) <= 460.f)
                        {
                            FNavCell& C = Cells[CellIdx(GX, GY)];
                            if (!(C.Flags & FLAG_WATER))
                            {
                                C.Flags |= FLAG_ROAD;
                                // Graded strategic highways remain vehicle-passable even across mountain passes
                                C.SlopeDeg = FMath::Min(C.SlopeDeg, 22.f);
                            }
                        }
                    }
                }
            }
        }
    }

    // 4. Add a 1-cell shoreline safety margin around deep water so wide tanks never dangle off riverbanks
    if (bMapHasWater)
    {
        TArray<int32> ShoreCells;
        for (int32 GY = 1; GY < GridH - 1; ++GY)
        {
            for (int32 GX = 1; GX < GridW - 1; ++GX)
            {
                const FNavCell& C = Cells[CellIdx(GX, GY)];
                if ((C.Flags & FLAG_WATER) || (C.Flags & FLAG_BRIDGE)) continue;
                bool bNearWater = false;
                for (int32 dy = -1; dy <= 1 && !bNearWater; ++dy)
                {
                    for (int32 dx = -1; dx <= 1; ++dx)
                    {
                        if (Cells[CellIdx(GX + dx, GY + dy)].Flags & FLAG_WATER)
                        {
                            bNearWater = true;
                            break;
                        }
                    }
                }
                if (bNearWater && C.HeightZ < 10.f)
                {
                    ShoreCells.Add(CellIdx(GX, GY));
                }
            }
        }
        for (int32 Idx : ShoreCells)
        {
            Cells[Idx].SlopeDeg = FMath::Max(Cells[Idx].SlopeDeg, 24.f);
        }
    }

    // 4b. Detect abrupt cliff drops between adjacent cell centers (catches vertical cliff faces running between centers)
    {
        TArray<float> DerivedSlopes;
        DerivedSlopes.SetNumZeroed(GridW * GridH);
        for (int32 GY = 1; GY < GridH - 1; ++GY)
        {
            for (int32 GX = 1; GX < GridW - 1; ++GX)
            {
                const int32 Idx = CellIdx(GX, GY);
                const FNavCell& C = Cells[Idx];
                if ((C.Flags & FLAG_BRIDGE) || (C.Flags & FLAG_WATER)) continue;

                float MaxNbrSlope = 0.f;
                auto CheckNbr = [&](int32 NX, int32 NY, float StepDist)
                {
                    const FNavCell& NB = Cells[CellIdx(NX, NY)];
                    if ((NB.Flags & FLAG_BRIDGE) || (NB.Flags & FLAG_WATER)) return;
                    const float DZ = FMath::Abs(NB.HeightZ - C.HeightZ);
                    if (DZ > 115.f)
                    {
                        MaxNbrSlope = FMath::Max(MaxNbrSlope, FMath::RadiansToDegrees(FMath::Atan2(DZ, StepDist)));
                    }
                };
                CheckNbr(GX - 1, GY, DynCellSizeX);
                CheckNbr(GX + 1, GY, DynCellSizeX);
                CheckNbr(GX, GY - 1, DynCellSizeY);
                CheckNbr(GX, GY + 1, DynCellSizeY);
                DerivedSlopes[Idx] = MaxNbrSlope;
            }
        }
        for (int32 i = 0; i < GridW * GridH; ++i)
        {
            if (DerivedSlopes[i] > Cells[i].SlopeDeg)
            {
                Cells[i].SlopeDeg = DerivedSlopes[i];
            }
        }
    }

    bGridBuilt = true;
    RebuildClearanceAndIslands();
    const double Ms = (FPlatformTime::Seconds() - StartSec) * 1000.0;
    UE_LOG(LogWW3Core, Log, TEXT("Pathfinding: Built %dx%d multi-layer NavGrid (%d bridges) + clearance/islands in %.2f ms"),
        GridW, GridH, Bridges.Num(), Ms);
}

void UWW3PathfindingSubsystem::BuildDomainClearanceAndIslands(EWW3NavDomain Domain, TArray<uint8>& OutClearance, TArray<uint16>& OutIslands)
{
    const int32 TotalCells = GridW * GridH;
    OutClearance.SetNumUninitialized(TotalCells);
    OutIslands.SetNumZeroed(TotalCells);

    // Pass 0: seed impassable cells = 0, border passable cells = 1, interior passable = 255
    for (int32 GY = 0; GY < GridH; ++GY)
    {
        const bool bBorderY = (GY == 0 || GY == GridH - 1);
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const int32 Idx = GY * GridW + GX;
            if (!IsCellPassable(GX, GY, Domain))
            {
                OutClearance[Idx] = 0;
            }
            else if (bBorderY || GX == 0 || GX == GridW - 1)
            {
                OutClearance[Idx] = 1;
            }
            else
            {
                OutClearance[Idx] = 255;
            }
        }
    }

    // Pass 1 (top-to-bottom): exact row-local Chebyshev (L_inf) forward + reverse horizontal sweep
    for (int32 GY = 0; GY < GridH; ++GY)
    {
        const int32 RowOff = GY * GridW;
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const int32 Idx = RowOff + GX;
            int32 Best = OutClearance[Idx];
            if (Best == 0) continue;
            if (GX > 0) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Idx - 1]) + 1);
            if (GY > 0)
            {
                const int32 Up = Idx - GridW;
                Best = FMath::Min(Best, static_cast<int32>(OutClearance[Up]) + 1);
                if (GX > 0) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Up - 1]) + 1);
                if (GX + 1 < GridW) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Up + 1]) + 1);
            }
            OutClearance[Idx] = static_cast<uint8>(FMath::Min(Best, 255));
        }
        for (int32 GX = GridW - 2; GX >= 0; --GX)
        {
            const int32 Idx = RowOff + GX;
            if (OutClearance[Idx] == 0) continue;
            const int32 Cand = static_cast<int32>(OutClearance[Idx + 1]) + 1;
            if (Cand < static_cast<int32>(OutClearance[Idx]))
            {
                OutClearance[Idx] = static_cast<uint8>(FMath::Min(Cand, 255));
            }
        }
    }

    // Pass 2 (bottom-to-top): exact row-local Chebyshev reverse + forward horizontal sweep
    for (int32 GY = GridH - 1; GY >= 0; --GY)
    {
        const int32 RowOff = GY * GridW;
        for (int32 GX = GridW - 1; GX >= 0; --GX)
        {
            const int32 Idx = RowOff + GX;
            int32 Best = OutClearance[Idx];
            if (Best == 0) continue;
            if (GX + 1 < GridW) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Idx + 1]) + 1);
            if (GY + 1 < GridH)
            {
                const int32 Dn = Idx + GridW;
                Best = FMath::Min(Best, static_cast<int32>(OutClearance[Dn]) + 1);
                if (GX + 1 < GridW) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Dn + 1]) + 1);
                if (GX > 0) Best = FMath::Min(Best, static_cast<int32>(OutClearance[Dn - 1]) + 1);
            }
            OutClearance[Idx] = static_cast<uint8>(FMath::Min(Best, 255));
        }
        for (int32 GX = 1; GX < GridW; ++GX)
        {
            const int32 Idx = RowOff + GX;
            if (OutClearance[Idx] == 0) continue;
            const int32 Cand = static_cast<int32>(OutClearance[Idx - 1]) + 1;
            if (Cand < static_cast<int32>(OutClearance[Idx]))
            {
                OutClearance[Idx] = static_cast<uint8>(FMath::Min(Cand, 255));
            }
        }
    }

    // Connected-component reachability islands (4-connected == exact corner-safe 8-connected components)
    if (ScratchIslandQueue.Max() < TotalCells)
    {
        ScratchIslandQueue.Reserve(TotalCells);
    }

    uint16 NextIsland = 1;
    for (int32 StartIdx = 0; StartIdx < TotalCells; ++StartIdx)
    {
        if (OutClearance[StartIdx] == 0 || OutIslands[StartIdx] != 0) continue;

        const uint16 CurIsland = NextIsland;
        if (NextIsland < 65535u) ++NextIsland;

        ScratchIslandQueue.Reset();
        OutIslands[StartIdx] = CurIsland;
        ScratchIslandQueue.Add(StartIdx);

        int32 Head = 0;
        while (Head < ScratchIslandQueue.Num())
        {
            const int32 Cur = ScratchIslandQueue[Head++];
            const int32 CX = Cur % GridW;
            const int32 CY = Cur / GridW;

            auto TryPush = [&](int32 NIdx)
            {
                if (OutClearance[NIdx] > 0 && OutIslands[NIdx] == 0)
                {
                    OutIslands[NIdx] = CurIsland;
                    ScratchIslandQueue.Add(NIdx);
                }
            };

            if (CX > 0)          TryPush(Cur - 1);
            if (CX + 1 < GridW)  TryPush(Cur + 1);
            if (CY > 0)          TryPush(Cur - GridW);
            if (CY + 1 < GridH)  TryPush(Cur + GridW);
        }
    }
}

void UWW3PathfindingSubsystem::RebuildClearanceAndIslands()
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;
    BuildDomainClearanceAndIslands(EWW3NavDomain::GroundVehicle, GroundClearance, GroundIslandId);
    BuildDomainClearanceAndIslands(EWW3NavDomain::Infantry, InfantryClearance, InfantryIslandId);
    BuildDomainClearanceAndIslands(EWW3NavDomain::Naval, NavalClearance, NavalIslandId);
}

uint8 UWW3PathfindingSubsystem::GetCellClearance(int32 GX, int32 GY, EWW3NavDomain Domain) const
{
    if (!InBounds(GX, GY)) return 0;
    if (Domain == EWW3NavDomain::Aircraft) return 255;
    if (!bGridBuilt) return 255;

    const int32 Idx = CellIdx(GX, GY);
    if (Domain == EWW3NavDomain::GroundVehicle && GroundClearance.IsValidIndex(Idx)) return GroundClearance[Idx];
    if (Domain == EWW3NavDomain::Infantry && InfantryClearance.IsValidIndex(Idx)) return InfantryClearance[Idx];
    if (Domain == EWW3NavDomain::Naval && NavalClearance.IsValidIndex(Idx)) return NavalClearance[Idx];
    return IsCellPassable(GX, GY, Domain) ? 1 : 0;
}

uint16 UWW3PathfindingSubsystem::GetCellIslandId(int32 GX, int32 GY, EWW3NavDomain Domain) const
{
    if (!InBounds(GX, GY)) return 0;
    if (Domain == EWW3NavDomain::Aircraft) return 1;
    if (!bGridBuilt) return 1;

    const int32 Idx = CellIdx(GX, GY);
    if (Domain == EWW3NavDomain::GroundVehicle && GroundIslandId.IsValidIndex(Idx)) return GroundIslandId[Idx];
    if (Domain == EWW3NavDomain::Infantry && InfantryIslandId.IsValidIndex(Idx)) return InfantryIslandId[Idx];
    if (Domain == EWW3NavDomain::Naval && NavalIslandId.IsValidIndex(Idx)) return NavalIslandId[Idx];
    return IsCellPassable(GX, GY, Domain) ? 1 : 0;
}

void UWW3PathfindingSubsystem::SetBuildingObstacle(const FVector& WorldLoc, float RadiusUU, bool bBlocked)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;
    const float PadR = RadiusUU + 85.f;
    int32 X0, Y0, X1, Y1;
    WorldToCell(WorldLoc - FVector(PadR, PadR, 0.f), X0, Y0);
    WorldToCell(WorldLoc + FVector(PadR, PadR, 0.f), X1, Y1);
    const float R2 = PadR * PadR;

    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            const float DX = X - static_cast<float>(WorldLoc.X);
            const float DY = Y - static_cast<float>(WorldLoc.Y);
            if (DX * DX + DY * DY <= R2)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (bBlocked)
                {
                    C.ObstacleRef = FMath::Min<uint8>(250, static_cast<uint8>(C.ObstacleRef + 1));
                    C.Flags |= FLAG_BLOCKED;
                }
                else
                {
                    if (C.ObstacleRef > 0) --C.ObstacleRef;
                    if (C.ObstacleRef == 0) C.Flags &= ~FLAG_BLOCKED;
                }
            }
        }
    }
    ++NavGeneration;
    FlowCache.Reset();
    RebuildClearanceAndIslands();
}

void UWW3PathfindingSubsystem::SetBuildingObstacleOBBInternal(
    const FVector& CenterWorld, const FVector& HalfExtentsUU, float YawDeg, bool bBlocked, bool bSkipBridgeCells, bool bRefreshDerived, float PaddingUU)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;

    const float EffPad = FMath::Max(0.f, PaddingUU);
    const float PadX = FMath::Max(20.f, static_cast<float>(HalfExtentsUU.X)) + EffPad;
    const float PadY = FMath::Max(20.f, static_cast<float>(HalfExtentsUU.Y)) + EffPad;
    const float Rad = FMath::DegreesToRadians(YawDeg);
    const float CosY = FMath::Cos(Rad);
    const float SinY = FMath::Sin(Rad);

    const float AabbHalfX = FMath::Abs(CosY) * PadX + FMath::Abs(SinY) * PadY;
    const float AabbHalfY = FMath::Abs(SinY) * PadX + FMath::Abs(CosY) * PadY;

    int32 X0, Y0, X1, Y1;
    WorldToCell(CenterWorld - FVector(AabbHalfX, AabbHalfY, 0.f), X0, Y0);
    WorldToCell(CenterWorld + FVector(AabbHalfX, AabbHalfY, 0.f), X1, Y1);

    const float CX = static_cast<float>(CenterWorld.X);
    const float CY = static_cast<float>(CenterWorld.Y);

    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        const float DY = Y - CY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            const float DX = X - CX;
            const float LocalX =  DX * CosY + DY * SinY;
            const float LocalY = -DX * SinY + DY * CosY;
            if (FMath::Abs(LocalX) <= PadX && FMath::Abs(LocalY) <= PadY)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (bSkipBridgeCells && (C.Flags & FLAG_BRIDGE)) continue;
                if (bBlocked)
                {
                    C.ObstacleRef = FMath::Min<uint8>(250, static_cast<uint8>(C.ObstacleRef + 1));
                    C.Flags |= FLAG_BLOCKED;
                }
                else
                {
                    if (C.ObstacleRef > 0) --C.ObstacleRef;
                    if (C.ObstacleRef == 0) C.Flags &= ~FLAG_BLOCKED;
                }
            }
        }
    }

    if (bRefreshDerived)
    {
        ++NavGeneration;
        FlowCache.Reset();
        RebuildClearanceAndIslands();
    }
}

void UWW3PathfindingSubsystem::SetBuildingObstacleOBB(const FVector& CenterWorld, const FVector& HalfExtentsUU, float YawDeg, bool bBlocked)
{
    SetBuildingObstacleOBBInternal(CenterWorld, HalfExtentsUU, YawDeg, bBlocked, false, true);
}

void UWW3PathfindingSubsystem::RegisterStaticObstacleBox(const FVector& CenterWorld, const FVector2D& HalfExtentsXY, float YawDeg)
{
    const float HX = FMath::Max(15.f, static_cast<float>(HalfExtentsXY.X));
    const float HY = FMath::Max(15.f, static_cast<float>(HalfExtentsXY.Y));
    FRegisteredStaticObstacleBox Box;
    Box.CenterWorld = CenterWorld;
    Box.HalfExtentsXY = FVector2D(HX, HY);
    Box.YawDeg = YawDeg;
    Box.bStamped = false;
    RegisteredStaticObstacles.Add(Box);
}

void UWW3PathfindingSubsystem::ClearRegisteredStaticObstacles()
{
    bool bRemovedAnyStamped = false;
    if (bGridBuilt && Cells.Num() == GridW * GridH)
    {
        for (const FRegisteredStaticObstacleBox& Box : RegisteredStaticObstacles)
        {
            if (Box.bStamped)
            {
                const FVector Half3(static_cast<float>(Box.HalfExtentsXY.X), static_cast<float>(Box.HalfExtentsXY.Y), 220.f);
                SetBuildingObstacleOBBInternal(Box.CenterWorld, Half3, Box.YawDeg, false, true, false, 6.f);
                bRemovedAnyStamped = true;
            }
        }
    }
    RegisteredStaticObstacles.Reset();
    if (bRemovedAnyStamped)
    {
        ++NavGeneration;
        FlowCache.Reset();
        RebuildClearanceAndIslands();
    }
}

void UWW3PathfindingSubsystem::StampWorldStaticObstaclesPass()
{
    UWorld* World = GetWorld();
    if (!World || !bGridBuilt || Cells.Num() != GridW * GridH) return;

    const double StartSec = FPlatformTime::Seconds();
    int32 StampedCount = 0;

    auto ContainsAnyIgnoreToken = [](const FString& Str) -> bool
    {
        static const TCHAR* IgnoreTokens[] = {
            TEXT("WW3Entity"), TEXT("Bridge"), TEXT("WW3_Env_Bridge"),
            TEXT("Terrain"), TEXT("Ground"), TEXT("Landscape"),
            TEXT("Water"), TEXT("Sea"), TEXT("River"), TEXT("Ocean"), TEXT("Shore"), TEXT("Foam"),
            TEXT("Road"), TEXT("Sky"), TEXT("Fog"), TEXT("Light"), TEXT("Atmosphere"), TEXT("Cloud"),
            TEXT("Camera"), TEXT("Volume"), TEXT("CoH3Dressing"), TEXT("Projectile"), TEXT("WW3FX"),
            TEXT("HUD"), TEXT("Controller"), TEXT("GameMode"), TEXT("GameState"), TEXT("PlayerState"),
            TEXT("WorldSettings"), TEXT("LevelBounds"), TEXT("Decal"), TEXT("Brush"), TEXT("Marker"),
            TEXT("SectorVolume"), TEXT("CoverHint"), TEXT("NoBuildVolume")
        };
        for (const TCHAR* Tok : IgnoreTokens)
        {
            if (Str.Contains(Tok, ESearchCase::IgnoreCase)) return true;
        }
        return false;
    };

    auto HasBridgeTag = [](const AActor* Act) -> bool
    {
        for (const FName& Tag : Act->Tags)
        {
            const FString S = Tag.ToString();
            if (S.Contains(TEXT("Bridge"), ESearchCase::IgnoreCase)) return true;
        }
        return false;
    };

    auto ComputeVisibleCollidingMeshBounds = [](const AActor* Act, FVector& OutCenter, FVector& OutHalfExtents, float& OutYawDeg) -> bool
    {
        TArray<UStaticMeshComponent*> MeshComps;
        Act->GetComponents<UStaticMeshComponent>(MeshComps);
        FBox CombinedBox(ForceInit);
        float PrimaryYaw = static_cast<float>(Act->GetActorRotation().Yaw);
        bool bFoundAny = false;

        for (const UStaticMeshComponent* SMC : MeshComps)
        {
            if (!SMC || !SMC->GetStaticMesh() || !SMC->IsVisible()) continue;
            if (SMC->IsA<UInstancedStaticMeshComponent>()) return false; // Never stamp whole HISM/ISM dressing hosts
            if (SMC->GetCollisionEnabled() == ECollisionEnabled::NoCollision) continue;

            const FString CompName = SMC->GetName();
            if (CompName.Contains(TEXT("Ring"), ESearchCase::IgnoreCase) ||
                CompName.Contains(TEXT("Flag"), ESearchCase::IgnoreCase) ||
                CompName.Contains(TEXT("Banner"), ESearchCase::IgnoreCase) ||
                CompName.Contains(TEXT("Aura"), ESearchCase::IgnoreCase))
            {
                continue;
            }

            const FBoxSphereBounds B = SMC->CalcBounds(SMC->GetComponentTransform());
            CombinedBox += B.GetBox();
            if (!bFoundAny)
            {
                PrimaryYaw = static_cast<float>(SMC->GetComponentRotation().Yaw);
                bFoundAny = true;
            }
        }
        if (!bFoundAny || !CombinedBox.IsValid) return false;
        OutCenter = CombinedBox.GetCenter();
        OutHalfExtents = CombinedBox.GetExtent();
        OutYawDeg = PrimaryYaw;
        return true;
    };

    // 1. Stamp explicitly registered building footprint OBBs (minimal padding so city streets & alleys remain cleanly passable)
    for (FRegisteredStaticObstacleBox& Box : RegisteredStaticObstacles)
    {
        if (Box.bStamped) continue;
        if (IsOnRoadOrBridge(Box.CenterWorld)) continue;
        const FVector Half3(
            FMath::Clamp(static_cast<float>(Box.HalfExtentsXY.X), 25.f, 2400.f),
            FMath::Clamp(static_cast<float>(Box.HalfExtentsXY.Y), 25.f, 2400.f),
            240.f);
        SetBuildingObstacleOBBInternal(Box.CenterWorld, Half3, Box.YawDeg, true, true, false, 6.f);
        Box.bStamped = true;
        ++StampedCount;
    }

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (!IsValid(Actor) || Actor->IsHidden()) continue;
        if (StampedStaticObstacleActors.Contains(Actor)) continue;

        const FString ClassName = Actor->GetClass()->GetName();
        const FString ActorName = Actor->GetName();
        if (ContainsAnyIgnoreToken(ClassName) || ContainsAnyIgnoreToken(ActorName) || HasBridgeTag(Actor))
        {
            continue;
        }

        const bool bIsTown = ClassName.Contains(TEXT("WW3TownSectorActor"), ESearchCase::IgnoreCase);
        const bool bIsCapturable = ClassName.Contains(TEXT("WW3CapturableActor"), ESearchCase::IgnoreCase);
        const bool bIsCoverProp = ClassName.Contains(TEXT("WW3CoverPropActor"), ESearchCase::IgnoreCase);
        const AStaticMeshActor* StaticMeshActor = Cast<AStaticMeshActor>(Actor);

        if (bIsTown || bIsCapturable)
        {
            FVector Center = Actor->GetActorLocation();
            FVector HalfExt = bIsTown ? FVector(340.f, 340.f, 240.f) : FVector(210.f, 210.f, 200.f);
            float YawDeg = static_cast<float>(Actor->GetActorRotation().Yaw);
            if (ComputeVisibleCollidingMeshBounds(Actor, Center, HalfExt, YawDeg))
            {
                const float MinH = bIsTown ? 160.f : 110.f;
                const float MaxH = bIsTown ? 520.f : 340.f;
                HalfExt.X = FMath::Clamp(static_cast<float>(HalfExt.X) * 0.82f, MinH, MaxH);
                HalfExt.Y = FMath::Clamp(static_cast<float>(HalfExt.Y) * 0.82f, MinH, MaxH);
            }
            SetBuildingObstacleOBBInternal(Center, HalfExt, YawDeg, true, true, false);
            StampedStaticObstacleActors.Add(Actor);
            ++StampedCount;
            continue;
        }

        if (bIsCoverProp)
        {
            FVector Center, HalfExt;
            float YawDeg = 0.f;
            if (!ComputeVisibleCollidingMeshBounds(Actor, Center, HalfExt, YawDeg)) continue;
            const float MaxSpan = FMath::Max(static_cast<float>(HalfExt.X), static_cast<float>(HalfExt.Y)) * 2.f;
            const float HeightZ = static_cast<float>(HalfExt.Z) * 2.f;
            if (MaxSpan < 220.f || MaxSpan > 1200.f || HeightZ < 60.f) continue;

            // Keep paved roads & bridges completely clear of cover-prop nav blocks
            if (IsOnRoadOrBridge(Center)) continue;

            // Use tight core footprint so infantry cover snap slots outside the wall stay passable
            const FVector TightHalf(
                FMath::Clamp(static_cast<float>(HalfExt.X) * 0.65f, 35.f, 220.f),
                FMath::Clamp(static_cast<float>(HalfExt.Y) * 0.65f, 35.f, 220.f),
                static_cast<float>(HalfExt.Z));
            SetBuildingObstacleOBBInternal(Center, TightHalf, YawDeg, true, true, false);
            StampedStaticObstacleActors.Add(Actor);
            ++StampedCount;
            continue;
        }

        if (StaticMeshActor)
        {
            const UStaticMeshComponent* SMC = StaticMeshActor->GetStaticMeshComponent();
            if (!SMC || !SMC->GetStaticMesh() || !SMC->IsVisible() || SMC->IsA<UInstancedStaticMeshComponent>()) continue;
            if (SMC->GetCollisionEnabled() == ECollisionEnabled::NoCollision) continue;

            const FString MeshName = SMC->GetStaticMesh()->GetName();
            if (ContainsAnyIgnoreToken(MeshName) ||
                MeshName.Contains(TEXT("Plane"), ESearchCase::IgnoreCase) ||
                MeshName.Contains(TEXT("Floor"), ESearchCase::IgnoreCase) ||
                MeshName.Contains(TEXT("Grass"), ESearchCase::IgnoreCase) ||
                MeshName.Contains(TEXT("Bush"), ESearchCase::IgnoreCase) ||
                MeshName.Contains(TEXT("Foliage"), ESearchCase::IgnoreCase) ||
                MeshName.Contains(TEXT("Ring"), ESearchCase::IgnoreCase))
            {
                continue;
            }

            const FBoxSphereBounds LocalB = SMC->GetStaticMesh()->GetBounds();
            const FVector CompScale = SMC->GetComponentScale().GetAbs();
            const float HalfX = static_cast<float>(LocalB.BoxExtent.X * CompScale.X);
            const float HalfY = static_cast<float>(LocalB.BoxExtent.Y * CompScale.Y);
            const float HeightZ = static_cast<float>(LocalB.BoxExtent.Z * CompScale.Z) * 2.f;
            const float MaxHoriz = FMath::Max(HalfX, HalfY) * 2.f;
            if (MaxHoriz < 220.f || MaxHoriz > 2800.f || HeightZ < 85.f) continue;

            const FBoxSphereBounds WorldB = SMC->CalcBounds(SMC->GetComponentTransform());
            const FVector Center = WorldB.Origin;
            const float TerrainZ = SampleTerrainHeightZ(Center, true);
            const float TopZ = static_cast<float>(Center.Z + WorldB.BoxExtent.Z);
            if (static_cast<float>(Center.Z) > TerrainZ + 650.f || TopZ < TerrainZ + 35.f) continue;

            // Never seal a bridge corridor or main paved road
            if (IsOnRoadOrBridge(Center)) continue;

            const FVector CoreHalf(FMath::Max(35.f, HalfX * 0.85f), FMath::Max(35.f, HalfY * 0.85f), HeightZ * 0.5f);
            SetBuildingObstacleOBBInternal(Center, CoreHalf, static_cast<float>(SMC->GetComponentRotation().Yaw), true, true, false);
            StampedStaticObstacleActors.Add(Actor);
            ++StampedCount;
        }
    }

    if (StampedCount > 0)
    {
        ++NavGeneration;
        FlowCache.Reset();
        RebuildClearanceAndIslands();
    }

    const double Ms = (FPlatformTime::Seconds() - StartSec) * 1000.0;
    UE_LOG(LogWW3Core, Log, TEXT("Pathfinding: StampWorldStaticObstaclesPass stamped %d static obstacles in %.2f ms (NavGen=%u)"),
        StampedCount, Ms, NavGeneration);
}

void UWW3PathfindingSubsystem::StampCraterPenalty(const FVector& WorldLoc, float RadiusUU)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;
    int32 X0, Y0, X1, Y1;
    WorldToCell(WorldLoc - FVector(RadiusUU, RadiusUU, 0.f), X0, Y0);
    WorldToCell(WorldLoc + FVector(RadiusUU, RadiusUU, 0.f), X1, Y1);
    const float R2 = RadiusUU * RadiusUU;
    bool bChanged = false;
    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            if (FMath::Square(X - static_cast<float>(WorldLoc.X)) + FMath::Square(Y - static_cast<float>(WorldLoc.Y)) <= R2)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (!(C.Flags & FLAG_CRATER))
                {
                    C.Flags |= FLAG_CRATER;
                    bChanged = true;
                }
            }
        }
    }
    if (bChanged)
    {
        ++NavGeneration;
        FlowCache.Reset();
    }
}

void UWW3PathfindingSubsystem::ClearCraterPenalty(const FVector& WorldPos, float RadiusUU)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;
    int32 X0, Y0, X1, Y1;
    WorldToCell(WorldPos - FVector(RadiusUU, RadiusUU, 0.f), X0, Y0);
    WorldToCell(WorldPos + FVector(RadiusUU, RadiusUU, 0.f), X1, Y1);
    const float R2 = RadiusUU * RadiusUU;
    bool bChanged = false;
    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            if (FMath::Square(X - WorldPos.X) + FMath::Square(Y - WorldPos.Y) <= R2)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (C.Flags & FLAG_CRATER)
                {
                    C.Flags &= ~FLAG_CRATER;
                    bChanged = true;
                }
            }
        }
    }
    if (bChanged)
    {
        ++NavGeneration;
        FlowCache.Reset();
    }
}

void UWW3PathfindingSubsystem::StampTemporaryCongestion(const FVector& WorldPos, float RadiusUU, float PenaltyCost)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH || RadiusUU <= 0.f || PenaltyCost <= 0.f) return;

    const int32 TotalCells = GridW * GridH;
    if (CongestionPenalty.Num() != TotalCells)
    {
        CongestionPenalty.SetNumZeroed(TotalCells);
    }

    int32 X0, Y0, X1, Y1;
    WorldToCell(WorldPos - FVector(RadiusUU, RadiusUU, 0.f), X0, Y0);
    WorldToCell(WorldPos + FVector(RadiusUU, RadiusUU, 0.f), X1, Y1);
    const float R2 = RadiusUU * RadiusUU;
    bool bModified = false;
    bool bHeavyCongestion = false;

    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            const float D2 = FMath::Square(X - static_cast<float>(WorldPos.X)) + FMath::Square(Y - static_cast<float>(WorldPos.Y));
            if (D2 <= R2)
            {
                const float Falloff = 1.0f - 0.5f * FMath::Clamp(FMath::Sqrt(D2) / FMath::Max(1.f, RadiusUU), 0.f, 1.f);
                const float TargetPenalty = FMath::Clamp(PenaltyCost * Falloff, 0.f, 12.f);
                const int32 Idx = CellIdx(GX, GY);
                if (TargetPenalty > CongestionPenalty[Idx])
                {
                    if (CongestionPenalty[Idx] <= 0.f)
                    {
                        ActiveCongestionCells.Add(Idx);
                    }
                    // Order-independent Max update guarantees bit-identical lockstep parity across chunk layouts
                    CongestionPenalty[Idx] = TargetPenalty;
                    bModified = true;
                    if (TargetPenalty >= 2.5f)
                    {
                        bHeavyCongestion = true;
                    }
                }
            }
        }
    }

    if (bModified)
    {
        if (bHeavyCongestion)
        {
            bCongestionDirty = true;
        }
        bHadActiveCongestion = true;
    }
}

void UWW3PathfindingSubsystem::DecayTemporaryCongestion(float DeltaSeconds)
{
    if (ActiveCongestionCells.IsEmpty() || DeltaSeconds <= 0.f) return;

    constexpr float DecayRatePerSec = 0.75f; // ~4.6s smooth decay for default 3.5 penalty
    const float DecayDelta = DecayRatePerSec * DeltaSeconds;

    for (int32 i = ActiveCongestionCells.Num() - 1; i >= 0; --i)
    {
        const int32 Idx = ActiveCongestionCells[i];
        if (!CongestionPenalty.IsValidIndex(Idx))
        {
            ActiveCongestionCells.RemoveAtSwap(i, EAllowShrinking::No);
            continue;
        }
        const float NewVal = CongestionPenalty[Idx] - DecayDelta;
        if (NewVal <= 0.01f)
        {
            CongestionPenalty[Idx] = 0.f;
            ActiveCongestionCells.RemoveAtSwap(i, EAllowShrinking::No);
        }
        else
        {
            CongestionPenalty[Idx] = NewVal;
        }
    }

    if (ActiveCongestionCells.IsEmpty() && bHadActiveCongestion)
    {
        bHadActiveCongestion = false;
        bCongestionDirty = false;
        ++NavGeneration;
    }
}

bool UWW3PathfindingSubsystem::IsCellPassable(int32 GX, int32 GY, EWW3NavDomain Domain) const
{
    if (!InBounds(GX, GY)) return false;
    if (Domain == EWW3NavDomain::Aircraft) return true;
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return true;

    const FNavCell& C = Cells[CellIdx(GX, GY)];
    if (Domain == EWW3NavDomain::Naval)
    {
        return (C.Flags & FLAG_WATER) != 0 && (C.Flags & FLAG_BLOCKED) == 0;
    }

    if (C.Flags & FLAG_BLOCKED) return false;
    if ((C.Flags & FLAG_WATER) && !(C.Flags & FLAG_BRIDGE)) return false;
    if (Domain == EWW3NavDomain::GroundVehicle && C.SlopeDeg > 33.f && !(C.Flags & FLAG_BRIDGE)) return false;
    if (Domain == EWW3NavDomain::Infantry && C.SlopeDeg > 48.f && !(C.Flags & FLAG_BRIDGE)) return false;
    return true;
}

float UWW3PathfindingSubsystem::GetCellTraversalCost(int32 GX, int32 GY, EWW3NavDomain Domain, int32 ThreatTeam, bool bAvoidThreat, const UWW3AISubsystem* CachedAI, float AgentRadiusUU) const
{
    if (Domain == EWW3NavDomain::Aircraft) return 1.0f;
    const int32 Idx = CellIdx(GX, GY);
    const FNavCell& C = Cells[Idx];
    const uint8 Clr = GetCellClearance(GX, GY, Domain);
    float Cost = 1.0f;

    if (Domain == EWW3NavDomain::GroundVehicle)
    {
        if (C.Flags & FLAG_BRIDGE)
        {
            Cost = 0.58f;
            if (Clr <= 1) Cost += 0.55f; // Gently prefer bridge centerline over guardrail edges
        }
        else if (C.Flags & FLAG_ROAD)
        {
            Cost = 0.65f;
        }
        else
        {
            Cost = 1.0f + FMath::Max(0.f, (C.SlopeDeg - 8.f) * 0.08f);
        }

        // Smooth clearance-weighted soft wall/cliff avoidance for wide vehicles
        if (!(C.Flags & FLAG_BRIDGE))
        {
            if (AgentRadiusUU >= 160.f)
            {
                if (Clr <= 1)      Cost += 2.2f;
                else if (Clr == 2) Cost += 0.6f;
            }
            else if (AgentRadiusUU >= 95.f)
            {
                if (Clr <= 1)      Cost += 0.85f;
            }
        }

        if (C.Flags & FLAG_CRATER) Cost += 1.25f;
        if (CongestionPenalty.IsValidIndex(Idx) && CongestionPenalty[Idx] > 0.f)
        {
            Cost += CongestionPenalty[Idx];
        }
    }
    else if (Domain == EWW3NavDomain::Infantry)
    {
        if (C.Flags & FLAG_BRIDGE) Cost = 0.70f;
        else if (C.Flags & FLAG_ROAD) Cost = 0.85f;
        else Cost = 1.0f + FMath::Max(0.f, (C.SlopeDeg - 16.f) * 0.04f);
        if (Clr <= 1 && !(C.Flags & FLAG_BRIDGE)) Cost += 0.30f;
        if (C.Flags & FLAG_CRATER) Cost += 0.20f;
        if (CongestionPenalty.IsValidIndex(Idx) && CongestionPenalty[Idx] > 0.f)
        {
            Cost += CongestionPenalty[Idx] * 0.65f;
        }
    }
    else if (Domain == EWW3NavDomain::Naval)
    {
        Cost = (C.HeightZ < -90.f) ? 0.85f : 1.35f;
        // Large vessels (carriers/destroyers) strongly avoid 1-cell coastal shoals so hulls never clip shorelines
        if (AgentRadiusUU >= 350.f)
        {
            if (Clr <= 1)      Cost += 8.0f;
            else if (Clr == 2) Cost += 2.2f;
            else if (Clr == 3) Cost += 0.65f;
        }
        else if (AgentRadiusUU >= 180.f)
        {
            if (Clr <= 1)      Cost += 3.0f;
            else if (Clr == 2) Cost += 0.75f;
        }
        else if (Clr <= 1)
        {
            Cost += 1.15f;
        }
    }

    if (bAvoidThreat && ThreatTeam >= 0 && CachedAI)
    {
        const float Threat = CachedAI->SampleEnemyThreat(ThreatTeam, CellToWorld(GX, GY));
        Cost += FMath::Clamp(Threat * 0.65f, 0.f, 4.5f);
    }
    return Cost;
}

bool UWW3PathfindingSubsystem::FindNearestPassableCell(int32 CenterGX, int32 CenterGY, EWW3NavDomain Domain, int32 MaxRadiusCells, int32& OutGX, int32& OutGY) const
{
    if (IsCellPassable(CenterGX, CenterGY, Domain))
    {
        OutGX = CenterGX;
        OutGY = CenterGY;
        return true;
    }

    for (int32 r = 1; r <= MaxRadiusCells; ++r)
    {
        int32 BestD2 = TNumericLimits<int32>::Max();
        int32 BestX = -1, BestY = -1;
        for (int32 dy = -r; dy <= r; ++dy)
        {
            for (int32 dx = -r; dx <= r; ++dx)
            {
                if (FMath::Abs(dx) != r && FMath::Abs(dy) != r) continue;
                const int32 NX = CenterGX + dx;
                const int32 NY = CenterGY + dy;
                if (IsCellPassable(NX, NY, Domain))
                {
                    const int32 D2 = dx * dx + dy * dy;
                    if (D2 < BestD2)
                    {
                        BestD2 = D2;
                        BestX = NX;
                        BestY = NY;
                    }
                }
            }
        }
        if (BestX >= 0)
        {
            OutGX = BestX;
            OutGY = BestY;
            return true;
        }
    }
    return false;
}

bool UWW3PathfindingSubsystem::IsTraversable(const FVector& WorldLoc, EWW3NavDomain Domain) const
{
    if (Domain == EWW3NavDomain::Aircraft) return true;
    int32 GX, GY;
    WorldToCell(WorldLoc, GX, GY);
    return IsCellPassable(GX, GY, Domain);
}

FVector UWW3PathfindingSubsystem::ClampToNearestTraversable(const FVector& TargetWorld, EWW3NavDomain Domain, int32 MaxSearchRadiusCells) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt) return TargetWorld;
    int32 SX, SY;
    WorldToCell(TargetWorld, SX, SY);
    if (IsCellPassable(SX, SY, Domain)) return TargetWorld;

    for (int32 r = 1; r <= MaxSearchRadiusCells; ++r)
    {
        float BestD2 = TNumericLimits<float>::Max();
        int32 BestX = -1, BestY = -1;
        for (int32 dy = -r; dy <= r; ++dy)
        {
            for (int32 dx = -r; dx <= r; ++dx)
            {
                if (FMath::Abs(dx) != r && FMath::Abs(dy) != r) continue;
                const int32 NX = SX + dx;
                const int32 NY = SY + dy;
                if (IsCellPassable(NX, NY, Domain))
                {
                    const FVector W = CellToWorld(NX, NY);
                    const float D2 = static_cast<float>(FVector::DistSquared2D(W, TargetWorld));
                    if (D2 < BestD2)
                    {
                        BestD2 = D2;
                        BestX = NX;
                        BestY = NY;
                    }
                }
            }
        }
        if (BestX >= 0)
        {
            return CellToWorld(BestX, BestY);
        }
    }
    return TargetWorld;
}

FVector UWW3PathfindingSubsystem::ClampToNearestTraversableForStart(const FVector& StartWorld, const FVector& TargetWorld, EWW3NavDomain Domain, float AgentRadiusUU) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt || Cells.Num() != GridW * GridH)
    {
        return TargetWorld;
    }

    int32 SGX, SGY;
    WorldToCell(StartWorld, SGX, SGY);
    uint16 StartIsland = GetCellIslandId(SGX, SGY, Domain);
    if (StartIsland == 0)
    {
        int32 NSX = SGX, NSY = SGY;
        if (FindNearestPassableCell(SGX, SGY, Domain, 16, NSX, NSY))
        {
            StartIsland = GetCellIslandId(NSX, NSY, Domain);
        }
        else
        {
            // Full-grid fallback to locate Start's nearest passable island
            float BestSD2 = TNumericLimits<float>::Max();
            for (int32 GY = 0; GY < GridH; ++GY)
            {
                for (int32 GX = 0; GX < GridW; ++GX)
                {
                    const uint16 Isl = GetCellIslandId(GX, GY, Domain);
                    if (Isl == 0) continue;
                    const float D2 = static_cast<float>(FVector::DistSquared2D(CellToWorld(GX, GY), StartWorld));
                    if (D2 < BestSD2)
                    {
                        BestSD2 = D2;
                        StartIsland = Isl;
                    }
                }
            }
        }
    }
    if (StartIsland == 0) return TargetWorld;

    const uint8 DesiredClr = (Domain == EWW3NavDomain::Naval && AgentRadiusUU >= 350.f)
        ? 2u
        : ((Domain == EWW3NavDomain::GroundVehicle && AgentRadiusUU >= 200.f) ? 2u : 1u);

    int32 TGX, TGY;
    WorldToCell(TargetWorld, TGX, TGY);
    if (GetCellIslandId(TGX, TGY, Domain) == StartIsland && GetCellClearance(TGX, TGY, Domain) >= DesiredClr)
    {
        return TargetWorld;
    }

    // Ring expansion up to 18 cells around TargetWorld, preferring DesiredClr on StartIsland
    int32 FallbackX = -1, FallbackY = -1;
    int32 FallbackRing = -1;
    float FallbackD2 = TNumericLimits<float>::Max();

    if (GetCellIslandId(TGX, TGY, Domain) == StartIsland)
    {
        FallbackX = TGX;
        FallbackY = TGY;
        FallbackRing = 0;
        FallbackD2 = 0.f;
    }

    constexpr int32 LocalSearchMaxR = 18;
    for (int32 r = 1; r <= LocalSearchMaxR; ++r)
    {
        float BestPrefD2 = TNumericLimits<float>::Max();
        int32 BestPrefX = -1, BestPrefY = -1;
        for (int32 dy = -r; dy <= r; ++dy)
        {
            for (int32 dx = -r; dx <= r; ++dx)
            {
                if (FMath::Abs(dx) != r && FMath::Abs(dy) != r) continue;
                const int32 NX = TGX + dx;
                const int32 NY = TGY + dy;
                if (!InBounds(NX, NY)) continue;
                if (GetCellIslandId(NX, NY, Domain) != StartIsland) continue;

                const FVector W = CellToWorld(NX, NY);
                const float D2 = static_cast<float>(FVector::DistSquared2D(W, TargetWorld));
                const uint8 Clr = GetCellClearance(NX, NY, Domain);
                if (Clr >= DesiredClr)
                {
                    if (D2 < BestPrefD2)
                    {
                        BestPrefD2 = D2;
                        BestPrefX = NX;
                        BestPrefY = NY;
                    }
                }
                else if (FallbackX < 0 || D2 < FallbackD2)
                {
                    FallbackD2 = D2;
                    FallbackX = NX;
                    FallbackY = NY;
                    if (FallbackRing < 0) FallbackRing = r;
                }
            }
        }
        if (BestPrefX >= 0)
        {
            return CellToWorld(BestPrefX, BestPrefY);
        }
        // Avoid snapping far away just for extra clearance if a tight passable corridor cell was right beside TargetWorld
        if (FallbackX >= 0 && r >= FallbackRing + 3)
        {
            return (FallbackRing == 0) ? TargetWorld : CellToWorld(FallbackX, FallbackY);
        }
    }

    if (FallbackX >= 0)
    {
        return (FallbackRing == 0) ? TargetWorld : CellToWorld(FallbackX, FallbackY);
    }

    // Full-grid fallback scan: guarantees 100% reachable goal on Start's island even across unbridged rivers/cliffs
    float BestFullPrefD2 = TNumericLimits<float>::Max();
    int32 BestFullPrefX = -1, BestFullPrefY = -1;
    float BestFullAnyD2 = TNumericLimits<float>::Max();
    int32 BestFullAnyX = -1, BestFullAnyY = -1;

    for (int32 GY = 0; GY < GridH; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        const float DY = Y - static_cast<float>(TargetWorld.Y);
        const float DY2 = DY * DY;
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            if (GetCellIslandId(GX, GY, Domain) != StartIsland) continue;
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            const float DX = X - static_cast<float>(TargetWorld.X);
            const float D2 = DX * DX + DY2;
            if (D2 < BestFullAnyD2)
            {
                BestFullAnyD2 = D2;
                BestFullAnyX = GX;
                BestFullAnyY = GY;
            }
            if (GetCellClearance(GX, GY, Domain) >= DesiredClr && D2 < BestFullPrefD2)
            {
                BestFullPrefD2 = D2;
                BestFullPrefX = GX;
                BestFullPrefY = GY;
            }
        }
    }

    if (BestFullPrefX >= 0 && BestFullPrefD2 <= BestFullAnyD2 + FMath::Square(DynCellSizeX * 3.f))
    {
        return CellToWorld(BestFullPrefX, BestFullPrefY);
    }
    if (BestFullAnyX >= 0)
    {
        return CellToWorld(BestFullAnyX, BestFullAnyY);
    }
    return ClampToNearestTraversable(TargetWorld, Domain, 24);
}

FVector UWW3PathfindingSubsystem::FindNearestBuildingPerimeterPoint(
    const FVector& FromWorld, const FVector& BuildingCenter, float BuildingRadiusUU, EWW3NavDomain Domain, float AgentRadiusUU) const
{
    const float SampleR = FMath::Max(120.f, BuildingRadiusUU + AgentRadiusUU + 95.f);
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt || Cells.Num() != GridW * GridH)
    {
        FVector Dir = (FromWorld - BuildingCenter).GetSafeNormal2D();
        if (Dir.IsNearlyZero()) Dir = FVector::ForwardVector;
        return BuildingCenter + Dir * SampleR;
    }

    int32 FGX, FGY;
    WorldToCell(FromWorld, FGX, FGY);
    uint16 FromIsland = GetCellIslandId(FGX, FGY, Domain);
    if (FromIsland == 0)
    {
        int32 NSX = FGX, NSY = FGY;
        if (FindNearestPassableCell(FGX, FGY, Domain, 14, NSX, NSY))
        {
            FromIsland = GetCellIslandId(NSX, NSY, Domain);
        }
    }

    const uint8 DesiredClr = (Domain == EWW3NavDomain::Naval && AgentRadiusUU >= 350.f)
        ? 2u
        : ((Domain == EWW3NavDomain::GroundVehicle && AgentRadiusUU >= 200.f) ? 2u : 1u);

    const float BaseAng = FMath::Atan2(
        static_cast<float>(FromWorld.Y - BuildingCenter.Y),
        static_cast<float>(FromWorld.X - BuildingCenter.X));

    const float RingRadii[2] = { SampleR, SampleR + FMath::Max(DynCellSizeX, DynCellSizeY) * 1.25f };
    for (int32 Ring = 0; Ring < 2; ++Ring)
    {
        const float R = RingRadii[Ring];
        float BestScore = TNumericLimits<float>::Max();
        FVector BestPt = FVector::ZeroVector;
        bool bFound = false;

        for (int32 k = 0; k < 16; ++k)
        {
            const float Ang = BaseAng + (2.f * PI * static_cast<float>(k)) / 16.f;
            FVector Cand(
                static_cast<float>(BuildingCenter.X) + FMath::Cos(Ang) * R,
                static_cast<float>(BuildingCenter.Y) + FMath::Sin(Ang) * R,
                static_cast<float>(BuildingCenter.Z));

            int32 CGX, CGY;
            WorldToCell(Cand, CGX, CGY);
            if (!IsCellPassable(CGX, CGY, Domain)) continue;
            if (FromIsland != 0 && GetCellIslandId(CGX, CGY, Domain) != FromIsland) continue;

            float Score = static_cast<float>(FVector::Dist2D(Cand, FromWorld));
            if (GetCellClearance(CGX, CGY, Domain) < DesiredClr)
            {
                Score += 220.f;
            }
            if (Score < BestScore)
            {
                BestScore = Score;
                Cand.Z = SampleTerrainHeightZ(Cand, true);
                BestPt = Cand;
                bFound = true;
            }
        }
        if (bFound)
        {
            return BestPt;
        }
    }

    return ClampToNearestTraversableForStart(FromWorld, BuildingCenter, Domain, AgentRadiusUU);
}

bool UWW3PathfindingSubsystem::HasClearGridLineOfSight(
    int32 X0, int32 Y0, int32 X1, int32 Y1, EWW3NavDomain Domain, float AgentRadiusUU, bool bRejectCostlyTerrain) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt) return true;

    const uint8 MinClr = (Domain == EWW3NavDomain::Naval && AgentRadiusUU >= 350.f)
        ? 2u
        : ((Domain == EWW3NavDomain::GroundVehicle && AgentRadiusUU >= 160.f) ? 2u : 1u);

    auto CheckCell = [&](int32 CX, int32 CY, bool bInterior) -> bool
    {
        if (!IsCellPassable(CX, CY, Domain)) return false;
        const int32 Idx = CellIdx(CX, CY);
        const FNavCell& C = Cells[Idx];
        if (bInterior && MinClr > 1u && !(C.Flags & FLAG_BRIDGE))
        {
            if (GetCellClearance(CX, CY, Domain) < MinClr) return false;
        }
        if (bInterior && bRejectCostlyTerrain)
        {
            if (C.Flags & FLAG_CRATER) return false;
            if (CongestionPenalty.IsValidIndex(Idx) && CongestionPenalty[Idx] > 0.35f) return false;
            if (Domain == EWW3NavDomain::GroundVehicle && !(C.Flags & FLAG_BRIDGE) && C.SlopeDeg > 17.f) return false;
            if (Domain == EWW3NavDomain::Infantry && !(C.Flags & FLAG_BRIDGE) && C.SlopeDeg > 28.f) return false;
        }
        return true;
    };

    const int32 DX = FMath::Abs(X1 - X0);
    const int32 DY = FMath::Abs(Y1 - Y0);
    const int32 SX = (X0 < X1) ? 1 : -1;
    const int32 SY = (Y0 < Y1) ? 1 : -1;
    int32 Err = DX - DY;
    int32 X = X0, Y = Y0;

    if (!CheckCell(X, Y, false)) return false;
    while (X != X1 || Y != Y1)
    {
        const int32 E2 = 2 * Err;
        const int32 PrevX = X, PrevY = Y;
        if (E2 > -DY) { Err -= DY; X += SX; }
        if (E2 <  DX) { Err += DX; Y += SY; }
        if (X != PrevX && Y != PrevY)
        {
            // Strict supercover orthogonal corner guards prevent diagonal corner clipping
            if (!CheckCell(PrevX, Y, true) || !CheckCell(X, PrevY, true))
            {
                return false;
            }
        }
        const bool bIsEnd = (X == X1 && Y == Y1);
        if (!CheckCell(X, Y, !bIsEnd)) return false;
    }
    return true;
}

bool UWW3PathfindingSubsystem::IsSegmentTraversable(const FVector& StartWorld, const FVector& EndWorld, EWW3NavDomain Domain, float AgentRadiusUU) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt || Cells.Num() != GridW * GridH) return true;

    const float StartFX = FMath::Clamp((static_cast<float>(StartWorld.X) - BoundsMinX) / DynCellSizeX, 0.f, static_cast<float>(GridW) - 0.001f);
    const float StartFY = FMath::Clamp((static_cast<float>(StartWorld.Y) - BoundsMinY) / DynCellSizeY, 0.f, static_cast<float>(GridH) - 0.001f);
    const float EndFX   = FMath::Clamp((static_cast<float>(EndWorld.X) - BoundsMinX) / DynCellSizeX, 0.f, static_cast<float>(GridW) - 0.001f);
    const float EndFY   = FMath::Clamp((static_cast<float>(EndWorld.Y) - BoundsMinY) / DynCellSizeY, 0.f, static_cast<float>(GridH) - 0.001f);

    int32 X = FMath::Clamp(FMath::FloorToInt(StartFX), 0, GridW - 1);
    int32 Y = FMath::Clamp(FMath::FloorToInt(StartFY), 0, GridH - 1);
    const int32 EndX = FMath::Clamp(FMath::FloorToInt(EndFX), 0, GridW - 1);
    const int32 EndY = FMath::Clamp(FMath::FloorToInt(EndFY), 0, GridH - 1);

    const uint8 MinClr = (Domain == EWW3NavDomain::Naval && AgentRadiusUU >= 350.f)
        ? 2u
        : ((Domain == EWW3NavDomain::GroundVehicle && AgentRadiusUU >= 160.f) ? 2u : 1u);

    auto CheckCell = [&](int32 CX, int32 CY, bool bInterior) -> bool
    {
        if (!IsCellPassable(CX, CY, Domain)) return false;
        if (bInterior && MinClr > 1u && !(Cells[CellIdx(CX, CY)].Flags & FLAG_BRIDGE))
        {
            if (GetCellClearance(CX, CY, Domain) < MinClr) return false;
        }
        return true;
    };

    if (!CheckCell(X, Y, false)) return false;
    if (X == EndX && Y == EndY) return true;

    const float DX = EndFX - StartFX;
    const float DY = EndFY - StartFY;
    const int32 StepX = (DX > 1e-5f) ? 1 : ((DX < -1e-5f) ? -1 : 0);
    const int32 StepY = (DY > 1e-5f) ? 1 : ((DY < -1e-5f) ? -1 : 0);

    const float TDeltaX = (StepX != 0) ? FMath::Abs(1.f / DX) : TNumericLimits<float>::Max();
    const float TDeltaY = (StepY != 0) ? FMath::Abs(1.f / DY) : TNumericLimits<float>::Max();
    const float NextGridX = (StepX > 0) ? static_cast<float>(X + 1) : static_cast<float>(X);
    const float NextGridY = (StepY > 0) ? static_cast<float>(Y + 1) : static_cast<float>(Y);
    float TMaxX = (StepX != 0) ? FMath::Abs((NextGridX - StartFX) / DX) : TNumericLimits<float>::Max();
    float TMaxY = (StepY != 0) ? FMath::Abs((NextGridY - StartFY) / DY) : TNumericLimits<float>::Max();

    const int32 MaxSteps = GridW + GridH + 4;
    int32 Steps = 0;
    while ((X != EndX || Y != EndY) && Steps++ < MaxSteps)
    {
        if (StepX != 0 && StepY != 0 && FMath::Abs(TMaxX - TMaxY) < 1e-4f)
        {
            // Exact grid-vertex crossing: guard BOTH orthogonal corners!
            if (!CheckCell(X + StepX, Y, true) || !CheckCell(X, Y + StepY, true))
            {
                return false;
            }
            X += StepX;
            Y += StepY;
            TMaxX += TDeltaX;
            TMaxY += TDeltaY;
        }
        else if (TMaxX < TMaxY)
        {
            X += StepX;
            TMaxX += TDeltaX;
        }
        else
        {
            Y += StepY;
            TMaxY += TDeltaY;
        }
        const bool bIsEnd = (X == EndX && Y == EndY);
        if (!CheckCell(X, Y, !bIsEnd)) return false;
    }
    return true;
}

FVector2D UWW3PathfindingSubsystem::SampleObstacleRepulsion(const FVector2D& PosXY, EWW3NavDomain Domain, float AgentRadiusUU) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt || Cells.Num() != GridW * GridH)
    {
        return FVector2D::ZeroVector;
    }

    int32 GX, GY;
    WorldToCell(FVector(PosXY.X, PosXY.Y, 0.f), GX, GY);
    const uint8 ThresholdClr = (Domain == EWW3NavDomain::Naval && AgentRadiusUU >= 350.f)
        ? 2u
        : ((Domain == EWW3NavDomain::GroundVehicle && AgentRadiusUU >= 160.f) ? 2u : 1u);

    const uint8 CurClr = GetCellClearance(GX, GY, Domain);
    if (CurClr > ThresholdClr)
    {
        return FVector2D::ZeroVector;
    }

    FVector2D Grad = FVector2D::ZeroVector;
    const float CellMax = FMath::Max(DynCellSizeX, DynCellSizeY);
    for (int32 dy = -1; dy <= 1; ++dy)
    {
        for (int32 dx = -1; dx <= 1; ++dx)
        {
            if (dx == 0 && dy == 0) continue;
            const int32 NX = GX + dx;
            const int32 NY = GY + dy;
            const float W = (dx == 0 || dy == 0) ? 1.0f : 0.70710678f;
            const float NClr = InBounds(NX, NY) ? static_cast<float>(GetCellClearance(NX, NY, Domain)) : 0.f;
            Grad.X += static_cast<float>(dx) * W * NClr;
            Grad.Y += static_cast<float>(dy) * W * NClr;

            // Sub-cell smooth repulsion from directly adjacent impassable walls/shorelines
            if (!IsCellPassable(NX, NY, Domain))
            {
                const float WallCX = BoundsMinX + (static_cast<float>(NX) + 0.5f) * DynCellSizeX;
                const float WallCY = BoundsMinY + (static_cast<float>(NY) + 0.5f) * DynCellSizeY;
                const FVector2D Away(static_cast<float>(PosXY.X) - WallCX, static_cast<float>(PosXY.Y) - WallCY);
                const float Dist = FMath::Max(1.f, static_cast<float>(Away.Size()));
                const float Prox = FMath::Clamp(1.35f - Dist / (CellMax * 1.45f), 0.1f, 1.f);
                Grad += (Away / Dist) * (Prox * W * 2.2f);
            }
        }
    }

    if (Grad.IsNearlyZero())
    {
        return FVector2D::ZeroVector;
    }

    float Strength = 0.f;
    if (CurClr == 0)
    {
        Strength = 1.0f;
    }
    else if (CurClr == 1)
    {
        Strength = (ThresholdClr >= 2u) ? 0.88f : 0.62f;
    }
    else if (CurClr == 2 && ThresholdClr >= 2u)
    {
        Strength = 0.34f;
    }
    return Grad.GetSafeNormal() * Strength;
}

bool UWW3PathfindingSubsystem::CanTakeDirectCostFreeShortcut(
    int32 SX, int32 SY, int32 GX, int32 GY, EWW3NavDomain Domain, float AgentRadiusUU) const
{
    if (!HasClearGridLineOfSight(SX, SY, GX, GY, Domain, AgentRadiusUU, true))
    {
        return false;
    }

    // For longer GroundVehicle moves (> ~900 UU), check if a nearby paved road or bridge could offer a faster route
    if (Domain == EWW3NavDomain::GroundVehicle)
    {
        const int32 DistCells = FMath::Max(FMath::Abs(GX - SX), FMath::Abs(GY - SY));
        if (DistCells >= 6)
        {
            const bool bStartOnRoad = (Cells[CellIdx(SX, SY)].Flags & (FLAG_ROAD | FLAG_BRIDGE)) != 0;
            const bool bGoalOnRoad  = (Cells[CellIdx(GX, GY)].Flags & (FLAG_ROAD | FLAG_BRIDGE)) != 0;
            if (!bStartOnRoad || !bGoalOnRoad)
            {
                const int32 MidX = (SX + GX) / 2;
                const int32 MidY = (SY + GY) / 2;
                const bool bMidOnRoad = (Cells[CellIdx(MidX, MidY)].Flags & (FLAG_ROAD | FLAG_BRIDGE)) != 0;
                if (!bMidOnRoad)
                {
                    for (int32 dy = -3; dy <= 3; ++dy)
                    {
                        for (int32 dx = -3; dx <= 3; ++dx)
                        {
                            const int32 PX = MidX + dx;
                            const int32 PY = MidY + dy;
                            if (InBounds(PX, PY) && (Cells[CellIdx(PX, PY)].Flags & (FLAG_ROAD | FLAG_BRIDGE)))
                            {
                                return false; // Let A* evaluate the nearby road/bridge speed bonus
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}

bool UWW3PathfindingSubsystem::FindPath(
    const FVector& StartWorld, const FVector& GoalWorld, EWW3NavDomain Domain,
    TArray<FVector>& OutWaypoints, int32 FriendlyTeamForThreat, bool bAvoidThreat, float AgentRadiusUU) const
{
    OutWaypoints.Reset();
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt)
    {
        OutWaypoints.Add(GoalWorld);
        return true;
    }

    const FVector SafeStart = ClampToNearestTraversable(StartWorld, Domain, 12);
    const FVector SafeGoal  = ClampToNearestTraversableForStart(SafeStart, GoalWorld, Domain, AgentRadiusUU);

    int32 SX, SY, GX, GY;
    WorldToCell(SafeStart, SX, SY);
    WorldToCell(SafeGoal, GX, GY);

    // O(1) connected-component island reachability check — NEVER output unwalkable raw GoalWorld
    const uint16 StartIsland = GetCellIslandId(SX, SY, Domain);
    const uint16 GoalIsland  = GetCellIslandId(GX, GY, Domain);
    if (StartIsland == 0 || GoalIsland == 0 || StartIsland != GoalIsland)
    {
        return false;
    }

    if (SX == GX && SY == GY)
    {
        OutWaypoints.Add(SafeGoal);
        return true;
    }

    // Cost-preserving direct LOS shortcut: only bypass A* when segment is clearance-safe,
    // free of craters/congestion/steep slopes, and not skipping a faster nearby road/bridge
    if (!bAvoidThreat && static_cast<float>(FVector::DistSquared2D(SafeStart, SafeGoal)) < FMath::Square(3200.f))
    {
        if (IsSegmentTraversable(SafeStart, SafeGoal, Domain, AgentRadiusUU) &&
            CanTakeDirectCostFreeShortcut(SX, SY, GX, GY, Domain, AgentRadiusUU))
        {
            OutWaypoints.Add(SafeGoal);
            return true;
        }
    }

    const int32 TotalCells = GridW * GridH;
    const int32 StartIdx = CellIdx(SX, SY);
    const int32 GoalIdx  = CellIdx(GX, GY);

    if (ScratchGScore.Num() != TotalCells)
    {
        ScratchGScore.SetNumUninitialized(TotalCells);
        ScratchCameFrom.SetNumUninitialized(TotalCells);
        ScratchVisitStamp.SetNumZeroed(TotalCells);
        ScratchClosedStamp.SetNumZeroed(TotalCells);
        AStarSearchStamp = 1;
    }
    ++AStarSearchStamp;
    if (AStarSearchStamp == 0u)
    {
        FMemory::Memzero(ScratchVisitStamp.GetData(), TotalCells * sizeof(uint32));
        FMemory::Memzero(ScratchClosedStamp.GetData(), TotalCells * sizeof(uint32));
        AStarSearchStamp = 1u;
    }
    const uint32 Stamp = AStarSearchStamp;

    // Cache UWW3AISubsystem* ONCE before A* expansion loop (eliminates up to 96,000 GetSubsystem calls!)
    const UWW3AISubsystem* CachedAI = (bAvoidThreat && FriendlyTeamForThreat >= 0 && GetWorld())
        ? GetWorld()->GetSubsystem<UWW3AISubsystem>()
        : nullptr;

    auto Heuristic = [GX, GY](int32 X, int32 Y) -> float
    {
        const float DX = static_cast<float>(FMath::Abs(X - GX));
        const float DY = static_cast<float>(FMath::Abs(Y - GY));
        return ((DX + DY) + (1.41421356f - 2.f) * FMath::Min(DX, DY)) * 1.08f;
    };

    ScratchOpenHeap.Reset();
    ScratchGScore[StartIdx] = 0.f;
    ScratchCameFrom[StartIdx] = INDEX_NONE;
    ScratchVisitStamp[StartIdx] = Stamp;
    ScratchOpenHeap.HeapPush(FAStarHeapNode{ StartIdx, Heuristic(SX, SY) });

    static constexpr int32 Dirs[8][2] = {
        { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
        { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 }
    };
    static constexpr float DirCost[8] = {
        1.f, 1.f, 1.f, 1.f,
        1.41421356f, 1.41421356f, 1.41421356f, 1.41421356f
    };

    int32 BestClosestIdx = StartIdx;
    float BestClosestH = Heuristic(SX, SY);
    int32 Expansions = 0;
    const int32 MaxExpansions = TotalCells;
    bool bReached = false;

    while (!ScratchOpenHeap.IsEmpty() && Expansions < MaxExpansions)
    {
        FAStarHeapNode Cur;
        ScratchOpenHeap.HeapPop(Cur, EAllowShrinking::No);
        if (ScratchClosedStamp[Cur.Cell] == Stamp) continue;
        ScratchClosedStamp[Cur.Cell] = Stamp;
        ++Expansions;

        if (Cur.Cell == GoalIdx)
        {
            bReached = true;
            break;
        }

        const int32 CX = Cur.Cell % GridW;
        const int32 CY = Cur.Cell / GridW;
        const float CurH = Heuristic(CX, CY);
        if (CurH < BestClosestH)
        {
            BestClosestH = CurH;
            BestClosestIdx = Cur.Cell;
        }

        const float CurG = ScratchGScore[Cur.Cell];
        for (int32 d = 0; d < 8; ++d)
        {
            const int32 NX = CX + Dirs[d][0];
            const int32 NY = CY + Dirs[d][1];
            if (!IsCellPassable(NX, NY, Domain)) continue;
            if (d >= 4)
            {
                if (!IsCellPassable(CX + Dirs[d][0], CY, Domain) || !IsCellPassable(CX, CY + Dirs[d][1], Domain))
                {
                    continue;
                }
            }
            const int32 NIdx = CellIdx(NX, NY);
            if (ScratchClosedStamp[NIdx] == Stamp) continue;

            const float StepCost = DirCost[d] * GetCellTraversalCost(NX, NY, Domain, FriendlyTeamForThreat, bAvoidThreat, CachedAI, AgentRadiusUU);
            const float TentG = CurG + StepCost;
            const bool bVisited = (ScratchVisitStamp[NIdx] == Stamp);
            if (!bVisited || TentG < ScratchGScore[NIdx])
            {
                ScratchVisitStamp[NIdx] = Stamp;
                ScratchGScore[NIdx] = TentG;
                ScratchCameFrom[NIdx] = Cur.Cell;
                ScratchOpenHeap.HeapPush(FAStarHeapNode{ NIdx, TentG + Heuristic(NX, NY) });
            }
        }
    }

    const int32 EndIdx = bReached ? GoalIdx : BestClosestIdx;
    if (EndIdx == StartIdx)
    {
        return false;
    }

    TArray<FIntPoint> RawCells;
    for (int32 C = EndIdx; C != INDEX_NONE && C != StartIdx && ScratchVisitStamp[C] == Stamp; C = ScratchCameFrom[C])
    {
        RawCells.Add(FIntPoint(C % GridW, C / GridW));
        if (RawCells.Num() > 1536) break;
    }
    RawCells.Add(FIntPoint(SX, SY));
    Algo::Reverse(RawCells);

    // Clearance-aware & cost-preserving string-pulling (never pulls across craters/congestion/tight corners)
    TArray<FIntPoint> SmoothCells;
    int32 Anchor = 0;
    SmoothCells.Add(RawCells[0]);
    const int32 MaxPullLookahead = bAvoidThreat ? 8 : 28;
    while (Anchor < RawCells.Num() - 1)
    {
        int32 Furthest = Anchor + 1;
        for (int32 Probe = FMath::Min(RawCells.Num() - 1, Anchor + MaxPullLookahead); Probe > Anchor + 1; --Probe)
        {
            const FVector AnchorW = CellToWorld(RawCells[Anchor].X, RawCells[Anchor].Y);
            const FVector ProbeW  = CellToWorld(RawCells[Probe].X, RawCells[Probe].Y);
            if (IsSegmentTraversable(AnchorW, ProbeW, Domain, AgentRadiusUU) &&
                HasClearGridLineOfSight(RawCells[Anchor].X, RawCells[Anchor].Y, RawCells[Probe].X, RawCells[Probe].Y, Domain, AgentRadiusUU, true))
            {
                Furthest = Probe;
                break;
            }
        }
        SmoothCells.Add(RawCells[Furthest]);
        Anchor = Furthest;
    }

    const float CornerRepRadius = FMath::Max(AgentRadiusUU, 120.f);
    const float CornerNudgeUU = FMath::Clamp(FMath::Max(AgentRadiusUU * 0.42f, 42.f), 32.f, 105.f);
    for (int32 i = 1; i < SmoothCells.Num(); ++i)
    {
        FVector WP = CellToWorld(SmoothCells[i].X, SmoothCells[i].Y);
        const bool bIsFinal = (i == SmoothCells.Num() - 1);
        if (bIsFinal && bReached)
        {
            WP = SafeGoal;
        }
        else if (!bIsFinal)
        {
            // Gently push interior turn corners outward along clearance gradient so vehicles swing wide without snagging
            const FNavCell& CornerCell = Cells[CellIdx(SmoothCells[i].X, SmoothCells[i].Y)];
            if (!(CornerCell.Flags & FLAG_BRIDGE))
            {
                const FVector2D Rep = SampleObstacleRepulsion(FVector2D(WP.X, WP.Y), Domain, CornerRepRadius);
                if (!Rep.IsNearlyZero())
                {
                    FVector Nudged(static_cast<float>(WP.X) + static_cast<float>(Rep.X) * CornerNudgeUU,
                                   static_cast<float>(WP.Y) + static_cast<float>(Rep.Y) * CornerNudgeUU,
                                   static_cast<float>(WP.Z));
                    int32 NGX, NGY;
                    WorldToCell(Nudged, NGX, NGY);
                    if (IsCellPassable(NGX, NGY, Domain) && GetCellIslandId(NGX, NGY, Domain) == StartIsland)
                    {
                        Nudged.Z = SampleTerrainHeightZ(Nudged, true);
                        WP = Nudged;
                    }
                }
            }
        }
        OutWaypoints.Add(WP);
    }
    return bReached;
}

void UWW3PathfindingSubsystem::BuildFlowField(int32 GoalGX, int32 GoalGY, int32 GoalMacroKey, EWW3NavDomain Domain, uint32 CurrentSimTick, FCachedFlowField& OutField) const
{
    const int32 Total = GridW * GridH;
    if (ScratchFlowDist.Num() != Total)
    {
        ScratchFlowDist.SetNumUninitialized(Total);
    }
    const float InfDist = TNumericLimits<float>::Max();
    for (int32 i = 0; i < Total; ++i)
    {
        ScratchFlowDist[i] = InfDist;
    }

    const int32 GoalIdx = CellIdx(GoalGX, GoalGY);
    OutField.GoalMacroKey = GoalMacroKey;
    OutField.SeedGX = GoalGX;
    OutField.SeedGY = GoalGY;
    OutField.Domain = Domain;
    OutField.Generation = NavGeneration;
    OutField.LastUsedSimTick = CurrentSimTick;
    OutField.DirGrid.SetNumZeroed(Total);

    ScratchOpenHeap.Reset();
    ScratchFlowDist[GoalIdx] = 0.f;
    ScratchOpenHeap.HeapPush(FAStarHeapNode{ GoalIdx, 0.f });

    static constexpr int32 Dirs8[8][2] = {
        { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
        { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 }
    };
    static constexpr float DirCost8[8] = {
        1.f, 1.f, 1.f, 1.f,
        1.41421356f, 1.41421356f, 1.41421356f, 1.41421356f
    };

    const float DefaultFlowRadiusUU = (Domain == EWW3NavDomain::GroundVehicle)
        ? 160.f
        : ((Domain == EWW3NavDomain::Naval) ? 350.f : 65.f);

    // 8-neighbor octile Dijkstra with diagonal corner-cutting guards + clearance + congestion costs
    while (!ScratchOpenHeap.IsEmpty())
    {
        FAStarHeapNode Cur;
        ScratchOpenHeap.HeapPop(Cur, EAllowShrinking::No);
        if (Cur.FScore > ScratchFlowDist[Cur.Cell] + 1e-3f) continue;

        const int32 CX = Cur.Cell % GridW;
        const int32 CY = Cur.Cell / GridW;

        for (int32 d = 0; d < 8; ++d)
        {
            const int32 NX = CX + Dirs8[d][0];
            const int32 NY = CY + Dirs8[d][1];
            if (!IsCellPassable(NX, NY, Domain)) continue;
            if (d >= 4)
            {
                if (!IsCellPassable(CX + Dirs8[d][0], CY, Domain) || !IsCellPassable(CX, CY + Dirs8[d][1], Domain))
                {
                    continue;
                }
            }
            const int32 NIdx = CellIdx(NX, NY);
            const float Cost = DirCost8[d] * GetCellTraversalCost(NX, NY, Domain, -1, false, nullptr, DefaultFlowRadiusUU);
            const float ND = Cur.FScore + Cost;
            if (ND < ScratchFlowDist[NIdx])
            {
                ScratchFlowDist[NIdx] = ND;
                ScratchOpenHeap.HeapPush(FAStarHeapNode{ NIdx, ND });
            }
        }
    }

    // Smooth continuous integration-field gradient per cell (wall-safe & corner-safe)
    for (int32 GY = 0; GY < GridH; ++GY)
    {
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const int32 Idx = CellIdx(GX, GY);
            const float CurD = ScratchFlowDist[Idx];
            if (Idx == GoalIdx || CurD >= 1e20f) continue;

            const bool bL = (GX > 0)         && (ScratchFlowDist[Idx - 1] < 1e20f);
            const bool bR = (GX + 1 < GridW) && (ScratchFlowDist[Idx + 1] < 1e20f);
            const bool bD = (GY > 0)         && (ScratchFlowDist[Idx - GridW] < 1e20f);
            const bool bU = (GY + 1 < GridH) && (ScratchFlowDist[Idx + GridW] < 1e20f);

            const float DL = bL ? ScratchFlowDist[Idx - 1]     : (bR ? FMath::Max(CurD, ScratchFlowDist[Idx + 1]) + 0.35f : CurD + 1.f);
            const float DR = bR ? ScratchFlowDist[Idx + 1]     : (bL ? FMath::Max(CurD, ScratchFlowDist[Idx - 1]) + 0.35f : CurD + 1.f);
            const float DD = bD ? ScratchFlowDist[Idx - GridW] : (bU ? FMath::Max(CurD, ScratchFlowDist[Idx + GridW]) + 0.35f : CurD + 1.f);
            const float DU = bU ? ScratchFlowDist[Idx + GridW] : (bD ? FMath::Max(CurD, ScratchFlowDist[Idx - GridW]) + 0.35f : CurD + 1.f);

            FVector2f Grad(DL - DR, DD - DU);

            // Prevent gradient from pointing into adjacent blocked walls or clipping diagonal corners
            if (Grad.X > 0.f && !bR) Grad.X = 0.f;
            if (Grad.X < 0.f && !bL) Grad.X = 0.f;
            if (Grad.Y > 0.f && !bU) Grad.Y = 0.f;
            if (Grad.Y < 0.f && !bD) Grad.Y = 0.f;

            if (FMath::Abs(Grad.X) > 0.05f && FMath::Abs(Grad.Y) > 0.05f)
            {
                const int32 DXS = (Grad.X > 0.f) ? 1 : -1;
                const int32 DYS = (Grad.Y > 0.f) ? 1 : -1;
                if (!IsCellPassable(GX + DXS, GY + DYS, Domain))
                {
                    const float DistX = ScratchFlowDist[CellIdx(GX + DXS, GY)];
                    const float DistY = ScratchFlowDist[CellIdx(GX, GY + DYS)];
                    if (DistX <= DistY) Grad.Y = 0.f;
                    else                Grad.X = 0.f;
                }
            }

            if (Grad.SizeSquared() > 1e-4f)
            {
                OutField.DirGrid[Idx] = Grad.GetSafeNormal();
            }
            else
            {
                // Fallback to best corner-safe 8-neighbor downhill direction at saddle points
                float BestD = CurD;
                FVector2f BestDir(0.f, 0.f);
                for (int32 d = 0; d < 8; ++d)
                {
                    const int32 NX = GX + Dirs8[d][0];
                    const int32 NY = GY + Dirs8[d][1];
                    if (!InBounds(NX, NY)) continue;
                    if (d >= 4 && (!IsCellPassable(GX + Dirs8[d][0], GY, Domain) || !IsCellPassable(GX, GY + Dirs8[d][1], Domain)))
                    {
                        continue;
                    }
                    const float ND = ScratchFlowDist[CellIdx(NX, NY)];
                    if (ND < BestD)
                    {
                        BestD = ND;
                        BestDir = FVector2f(static_cast<float>(Dirs8[d][0]), static_cast<float>(Dirs8[d][1])).GetSafeNormal();
                    }
                }
                OutField.DirGrid[Idx] = BestDir;
            }
        }
    }
}

void UWW3PathfindingSubsystem::AdvanceFlowFieldBudget(uint32 CurrentSimTick, int32 MaxRebuildsThisTick)
{
    if (CurrentSimTick != LastBudgetTick)
    {
        DecayTemporaryCongestion(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
        // Throttled flow-field invalidation when heavy choke congestion is stamped (preserves <4ms tick budget & lockstep parity)
        if (bCongestionDirty && (LastCongestionInvalidateTick == 0u || CurrentSimTick >= LastCongestionInvalidateTick + 40u))
        {
            ++NavGeneration;
            LastCongestionInvalidateTick = CurrentSimTick;
            bCongestionDirty = false;
        }
    }
    LastBudgetTick = CurrentSimTick;
    RebuildsUsedThisTick = 0;
    ActiveMaxRebuildsPerTick = FMath::Max(1, MaxRebuildsThisTick);
}

FWW3FlowFieldQueryResult UWW3PathfindingSubsystem::SampleMacroFlowField(
    const FWW3FixedVec2& UnitPos,
    const FWW3FixedVec2& GoalPos,
    uint8 DomainRaw,
    uint32 CurrentSimTick)
{
    FWW3FlowFieldQueryResult Result;
    const EWW3NavDomain Domain = static_cast<EWW3NavDomain>(FMath::Clamp<uint8>(DomainRaw, 0, static_cast<uint8>(EWW3NavDomain::Aircraft)));
    const FVector FromWorld = UnitPos.ToWorld(0.f);
    const FVector GoalWorld = GoalPos.ToWorld(0.f);

    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt)
    {
        Result.Direction = FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
        Result.bFromCachedField = false;
        return Result;
    }

    if (CurrentSimTick != LastBudgetTick)
    {
        LastBudgetTick = CurrentSimTick;
        RebuildsUsedThisTick = 0;
    }

    int32 FromGX, FromGY;
    WorldToCell(FromWorld, FromGX, FromGY);
    int32 RawGGX, RawGGY;
    WorldToCell(GoalWorld, RawGGX, RawGGY);

    // 2-cell (~350 UU) sub-sector quantization + reachability island key so goals on opposite sides of a wall get separate flow fields
    const uint16 GoalIsland = GetCellIslandId(RawGGX, RawGGY, Domain);
    const uint16 EffectiveIsland = (GoalIsland != 0) ? GoalIsland : GetCellIslandId(FromGX, FromGY, Domain);
    const int32 QuantGX = RawGGX >> 1;
    const int32 QuantGY = RawGGY >> 1;
    const int32 MacroKey = (static_cast<int32>(EffectiveIsland & 0x3FFu) << 16) | (QuantGY << 8) | QuantGX;

    FCachedFlowField* Found = nullptr;
    for (FCachedFlowField& CF : FlowCache)
    {
        if (CF.GoalMacroKey == MacroKey && CF.Domain == Domain && CF.Generation == NavGeneration)
        {
            CF.LastUsedSimTick = CurrentSimTick;
            Found = &CF;
            ++FlowCacheHits;
            break;
        }
    }

    if (!Found)
    {
        ++FlowCacheMisses;
        if (RebuildsUsedThisTick >= ActiveMaxRebuildsPerTick)
        {
            ++FlowCacheBudgetDeferrals;
            Result.Direction = FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
            Result.bFromCachedField = false;
            return Result;
        }

        // Seed at actual resolved passable goal cell on FromWorld's reachability island (never arbitrary macro-sector center!)
        const FVector SafeGoal = (GoalIsland != 0 && (EffectiveIsland == 0 || GoalIsland == EffectiveIsland))
            ? GoalWorld
            : ClampToNearestTraversableForStart(FromWorld, GoalWorld, Domain, 0.f);
        int32 SeedGX = RawGGX, SeedGY = RawGGY;
        WorldToCell(SafeGoal, SeedGX, SeedGY);

        ++RebuildsUsedThisTick;
        if (FlowCache.Num() >= MaxFlowCacheEntries)
        {
            // Deterministic tick-based LRU eviction (lowest LastUsedSimTick, tie-break lowest slot index)
            int32 OldestIdx = 0;
            uint32 OldestTick = FlowCache[0].LastUsedSimTick;
            for (int32 i = 1; i < FlowCache.Num(); ++i)
            {
                if (FlowCache[i].LastUsedSimTick < OldestTick)
                {
                    OldestTick = FlowCache[i].LastUsedSimTick;
                    OldestIdx = i;
                }
            }
            Found = &FlowCache[OldestIdx];
        }
        else
        {
            Found = &FlowCache.AddDefaulted_GetRef();
        }

        BuildFlowField(SeedGX, SeedGY, MacroKey, Domain, CurrentSimTick, *Found);
    }

    // If already inside the seed goal cell, steer smoothly to exact GoalWorld
    if (FromGX == Found->SeedGX && FromGY == Found->SeedGY)
    {
        Result.Direction = FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
        Result.bFromCachedField = true;
        return Result;
    }

    // Bilinear 2x2 continuous flow vector sampling (skipping impassable cells so walls never bleed into the blend)
    const float ContX = (static_cast<float>(FromWorld.X) - BoundsMinX) / DynCellSizeX - 0.5f;
    const float ContY = (static_cast<float>(FromWorld.Y) - BoundsMinY) / DynCellSizeY - 0.5f;
    const int32 X0 = FMath::Clamp(FMath::FloorToInt(ContX), 0, GridW - 1);
    const int32 Y0 = FMath::Clamp(FMath::FloorToInt(ContY), 0, GridH - 1);
    const int32 X1 = FMath::Clamp(X0 + 1, 0, GridW - 1);
    const int32 Y1 = FMath::Clamp(Y0 + 1, 0, GridH - 1);
    const float Tx = FMath::Clamp(ContX - static_cast<float>(X0), 0.f, 1.f);
    const float Ty = FMath::Clamp(ContY - static_cast<float>(Y0), 0.f, 1.f);

    const uint16 CurIsland = GetCellIslandId(FromGX, FromGY, Domain);
    FVector2D Blended(0.0, 0.0);
    auto AccumCorner = [&](int32 CX, int32 CY, float Weight)
    {
        if (Weight <= 1e-4f || !IsCellPassable(CX, CY, Domain)) return;
        if (CurIsland != 0 && GetCellIslandId(CX, CY, Domain) != CurIsland) return;
        const FVector2f V = Found->DirGrid[CellIdx(CX, CY)];
        if (!V.IsNearlyZero())
        {
            Blended.X += static_cast<double>(V.X * Weight);
            Blended.Y += static_cast<double>(V.Y * Weight);
        }
    };
    AccumCorner(X0, Y0, (1.f - Tx) * (1.f - Ty));
    AccumCorner(X1, Y0, Tx * (1.f - Ty));
    AccumCorner(X0, Y1, (1.f - Tx) * Ty);
    AccumCorner(X1, Y1, Tx * Ty);

    if (Blended.SizeSquared() > 1e-4)
    {
        Result.Direction = Blended.GetSafeNormal();
        Result.bFromCachedField = true;
        return Result;
    }

    const FVector2f CenterDir = Found->DirGrid[CellIdx(FromGX, FromGY)];
    if (!CenterDir.IsNearlyZero())
    {
        Result.Direction = FVector2D(CenterDir.X, CenterDir.Y);
        Result.bFromCachedField = true;
        return Result;
    }

    Result.Direction = FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
    Result.bFromCachedField = false;
    return Result;
}

FVector2D UWW3PathfindingSubsystem::SampleFlowFieldDirection(const FVector& FromWorld, const FVector& GoalWorld, EWW3NavDomain Domain)
{
    uint32 SimTick = 0;
    if (UWorld* W = GetWorld())
    {
        if (const UWW3LockstepSubsystem* Lockstep = W->GetSubsystem<UWW3LockstepSubsystem>())
        {
            SimTick = Lockstep->GetCurrentTick();
        }
        else
        {
            SimTick = ++FallbackMonotonicTick;
        }
    }
    else
    {
        SimTick = ++FallbackMonotonicTick;
    }

    const FWW3FlowFieldQueryResult Res = SampleMacroFlowField(
        FWW3FixedVec2::FromWorld(FromWorld),
        FWW3FixedVec2::FromWorld(GoalWorld),
        static_cast<uint8>(Domain),
        SimTick);
    return Res.Direction;
}

bool UWW3PathfindingSubsystem::FindBridgeCorridorAt(const FVector2D& Pos, FVector2D& OutAxisDir, float& OutHalfWidth) const
{
    for (const FWW3BridgeCorridor& B : Bridges)
    {
        const FVector2D StartXY = B.StartUU();
        const FVector2D EndXY   = B.EndUU();
        const float HalfW       = B.HalfWidthUU();
        float T = 0.f;
        const float Dist = PointToSegDist2D(Pos, StartXY, EndXY, &T);
        if (T > 0.02f && T < 0.98f && Dist <= HalfW + 260.f)
        {
            OutAxisDir = (EndXY - StartXY).GetSafeNormal();
            OutHalfWidth = HalfW;
            return true;
        }
    }
    return false;
}

FVector2D UWW3PathfindingSubsystem::ComputeSteeringInternal(
    const FWW3NavAgentState& Self,
    const FVector2D& PreferredVel,
    float MaxSpeedUU,
    EWW3NavDomain Domain,
    TArrayView<const FWW3NavAgentState> Neighbors,
    FVector2D& OutHardPush) const
{
    OutHardPush = FVector2D::ZeroVector;
    const float SafeMaxSpeed = FMath::Max(1.f, MaxSpeedUU);

    if (Domain == EWW3NavDomain::Aircraft)
    {
        FVector2D Sep = FVector2D::ZeroVector;
        for (const FWW3NavAgentState& N : Neighbors)
        {
            const FVector2D Delta = Self.Pos - N.Pos;
            const float MinD = (Self.RadiusUU + N.RadiusUU) * 1.15f;
            const float D2 = static_cast<float>(Delta.SizeSquared());
            if (D2 > 1.f && D2 < MinD * MinD)
            {
                const float D = FMath::Sqrt(D2);
                Sep += (Delta / D) * ((MinD - D) / MinD) * SafeMaxSpeed * 0.65f;
            }
        }
        return (PreferredVel + Sep).GetClampedToMaxSize(SafeMaxSpeed);
    }

    const float PrefSpeed = FMath::Min(SafeMaxSpeed, static_cast<float>(PreferredVel.Size()));
    const bool bHasPrefDir = (PrefSpeed > 1.f);
    const FVector2D PrefDir = bHasPrefDir ? (PreferredVel / static_cast<float>(PreferredVel.Size())) : FVector2D::ZeroVector;
    const FVector2D RightOfPref(-PrefDir.Y, PrefDir.X);

    FVector2D BridgeAxis = FVector2D::ZeroVector;
    float BridgeHalfW = 580.f;
    const bool bInBridge = (Domain != EWW3NavDomain::Naval) && FindBridgeCorridorAt(Self.Pos, BridgeAxis, BridgeHalfW);
    FVector2D BridgeFwd = BridgeAxis;
    FVector2D BridgeRight = FVector2D::ZeroVector;
    FVector2D BridgeCenterPt = Self.Pos;
    if (bInBridge)
    {
        const float TravelSign = bHasPrefDir
            ? ((static_cast<float>(FVector2D::DotProduct(PrefDir, BridgeAxis)) >= 0.f) ? 1.f : -1.f)
            : 1.f;
        BridgeFwd = BridgeAxis * TravelSign;
        BridgeRight = FVector2D(-BridgeFwd.Y, BridgeFwd.X);

        for (const FWW3BridgeCorridor& B : Bridges)
        {
            float T = 0.f;
            const FVector2D StartXY = B.StartUU();
            const FVector2D EndXY   = B.EndUU();
            const float Dist = PointToSegDist2D(Self.Pos, StartXY, EndXY, &T);
            if (T > 0.02f && T < 0.98f && Dist <= B.HalfWidthUU() + 260.f)
            {
                BridgeCenterPt = FMath::Lerp(StartXY, EndXY, T);
                break;
            }
        }
    }

    // 1. Collect Top 10 nearest relevant neighbors (zero heap allocation) & compute priority-weighted hard non-penetration push
    constexpr int32 MaxTopNeighbors = 10;
    const FWW3NavAgentState* TopNeighbors[MaxTopNeighbors];
    float TopScore[MaxTopNeighbors];
    bool TopOnBridge[MaxTopNeighbors];
    int32 TopCount = 0;

    constexpr float HorizonSec = 1.65f;
    FVector2D IdleSepVel = FVector2D::ZeroVector;
    bool bTouchingBuilding = false;
    FVector2D ClosestBuildingNormal = FVector2D::ZeroVector;
    float ClosestBuildingDistSq = TNumericLimits<float>::Max();

    for (const FWW3NavAgentState& N : Neighbors)
    {
        const FVector2D RelPos = N.Pos - Self.Pos;
        const float CombR = Self.RadiusUU + N.RadiusUU;
        const float SafeR = CombR * (N.bIsBuilding ? 1.07f : 1.04f);
        const float DistSq = static_cast<float>(RelPos.SizeSquared());
        const float LookR = SafeR + SafeMaxSpeed * HorizonSec + 180.f;
        if (DistSq > LookR * LookR) continue;

        FVector2D UnusedBA;
        float UnusedBW = 0.f;
        const bool bNeighborOnBridge = !N.bIsBuilding && (Domain != EWW3NavDomain::Naval) && FindBridgeCorridorAt(N.Pos, UnusedBA, UnusedBW);

        if (DistSq < SafeR * SafeR)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D PushDir = (Dist > 1.5f) ? (-RelPos / Dist) : FVector2D(1.f, 0.f);
            const float Overlap = SafeR - Dist;

            float MyShare = 1.0f;
            if (!N.bIsBuilding)
            {
                float MassShare = N.MassTons / FMath::Max(0.5f, Self.MassTons + N.MassTons);
                if (!Self.bIsMoving && N.bIsMoving) MassShare += 0.14f;
                else if (Self.bIsMoving && !N.bIsMoving) MassShare -= 0.08f;
                if (!bInBridge && bNeighborOnBridge) MassShare += 0.18f;
                else if (bInBridge && !bNeighborOnBridge) MassShare -= 0.12f;
                MyShare = FMath::Clamp(MassShare, 0.28f, 0.88f);
            }
            else if (DistSq < ClosestBuildingDistSq)
            {
                ClosestBuildingDistSq = DistSq;
                ClosestBuildingNormal = PushDir;
                bTouchingBuilding = true;
            }

            OutHardPush += PushDir * (Overlap * MyShare * 0.72f);

            if (!bHasPrefDir)
            {
                const float YieldScale = N.bIsBuilding ? 0.55f : (N.bIsMoving ? 0.75f : 0.45f);
                IdleSepVel += PushDir * (FMath::Clamp(Overlap / FMath::Max(20.f, SafeR), 0.1f, 1.f) * SafeMaxSpeed * YieldScale);
            }
        }
        else if (N.bIsBuilding && DistSq < FMath::Square(SafeR + 95.f) && DistSq < ClosestBuildingDistSq)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            ClosestBuildingDistSq = DistSq;
            ClosestBuildingNormal = -RelPos / Dist;
            bTouchingBuilding = true;
        }

        // Priority score for top-10 selection: closer clearance gap wins (buildings slightly prioritized)
        const float GapScore = FMath::Sqrt(DistSq) - SafeR - (N.bIsBuilding ? 90.f : 0.f);
        if (TopCount < MaxTopNeighbors)
        {
            TopNeighbors[TopCount] = &N;
            TopScore[TopCount] = GapScore;
            TopOnBridge[TopCount] = bNeighborOnBridge;
            ++TopCount;
        }
        else
        {
            int32 WorstIdx = 0;
            for (int32 j = 1; j < MaxTopNeighbors; ++j)
            {
                if (TopScore[j] > TopScore[WorstIdx]) WorstIdx = j;
            }
            if (GapScore < TopScore[WorstIdx])
            {
                TopNeighbors[WorstIdx] = &N;
                TopScore[WorstIdx] = GapScore;
                TopOnBridge[WorstIdx] = bNeighborOnBridge;
            }
        }
    }

    // 2. Sample static obstacle clearance repulsion gradient
    const FVector2D ObsRep = SampleObstacleRepulsion(Self.Pos, Domain, Self.RadiusUU);

    if (!bHasPrefDir)
    {
        if (!ObsRep.IsNearlyZero())
        {
            IdleSepVel += ObsRep * (SafeMaxSpeed * 0.45f);
        }
        return IdleSepVel.GetClampedToMaxSize(SafeMaxSpeed);
    }

    // 3. Build candidate velocities (PrefVel, +/-22, +/-45, +/-70, 0.5x speed, +/-32 half-speed, crawl, + building tangent slide)
    constexpr int32 MaxCandidates = 13;
    FVector2D Candidates[MaxCandidates];
    int32 CandCount = 0;

    auto RotateDir = [](const FVector2D& Dir, float Deg) -> FVector2D
    {
        const float Rad = FMath::DegreesToRadians(Deg);
        const float C = FMath::Cos(Rad);
        const float S = FMath::Sin(Rad);
        return FVector2D(
            static_cast<float>(Dir.X) * C - static_cast<float>(Dir.Y) * S,
            static_cast<float>(Dir.X) * S + static_cast<float>(Dir.Y) * C);
    };

    static constexpr float PrimaryAnglesDeg[7] = { 0.f, 22.f, -22.f, 45.f, -45.f, 70.f, -70.f };
    for (int32 a = 0; a < 7; ++a)
    {
        Candidates[CandCount++] = RotateDir(PrefDir, PrimaryAnglesDeg[a]) * PrefSpeed;
    }
    Candidates[CandCount++] = PrefDir * (PrefSpeed * 0.50f);
    Candidates[CandCount++] = RotateDir(PrefDir, 32.f) * (PrefSpeed * 0.55f);
    Candidates[CandCount++] = RotateDir(PrefDir, -32.f) * (PrefSpeed * 0.55f);
    Candidates[CandCount++] = PrefDir * (PrefSpeed * 0.15f);

    if (bTouchingBuilding && !ClosestBuildingNormal.IsNearlyZero())
    {
        // Clean building-tangent slide aligned with PreferredVel (zero unscaled tangential jolt!)
        const float IntoDot = static_cast<float>(FVector2D::DotProduct(PrefDir, ClosestBuildingNormal));
        FVector2D SlideDir = PrefDir - ClosestBuildingNormal * FMath::Min(0.f, IntoDot);
        if (SlideDir.SizeSquared() > 1e-4)
        {
            SlideDir = SlideDir.GetSafeNormal();
            Candidates[CandCount++] = (SlideDir + ClosestBuildingNormal * 0.10f).GetSafeNormal() * (PrefSpeed * 0.85f);
        }
        else
        {
            const FVector2D Tang(-ClosestBuildingNormal.Y, ClosestBuildingNormal.X);
            Candidates[CandCount++] = (Tang + ClosestBuildingNormal * 0.15f).GetSafeNormal() * (PrefSpeed * 0.75f);
        }
    }

    if (bInBridge)
    {
        // Explicit bridge-aligned forward candidate so units stay crisp inside bridge lanes
        Candidates[CandCount++] = BridgeFwd * PrefSpeed;
    }

    // 4. Score every candidate velocity against TTC (Top 10 neighbors), static obstacles, friendly right-hand lanes & bridge alignment
    float BestPenalty = TNumericLimits<float>::Max();
    FVector2D BestVel = PreferredVel;

    const float BridgeCurLat = bInBridge ? static_cast<float>(FVector2D::DotProduct(Self.Pos - BridgeCenterPt, BridgeRight)) : 0.f;
    const bool bBridgeTwoLane = bInBridge && (BridgeHalfW >= Self.RadiusUU * 2.05f);
    const float BridgeTargetLat = bBridgeTwoLane ? FMath::Min(BridgeHalfW * 0.40f, Self.RadiusUU * 1.15f) : 0.f;
    const float BridgeMaxSafeLat = FMath::Max(90.f, BridgeHalfW - Self.RadiusUU * 0.72f);

    for (int32 c = 0; c < CandCount; ++c)
    {
        const FVector2D& CandVel = Candidates[c];
        const float CandSpeed = static_cast<float>(CandVel.Size());
        const FVector2D CandDir = (CandSpeed > 1.f) ? (CandVel / CandSpeed) : PrefDir;

        // Goal deviation penalty
        float Penalty = 1.75f * (static_cast<float>((CandVel - PreferredVel).Size()) / SafeMaxSpeed);

        // Static obstacle repulsion + lookahead traversability guard
        if (!ObsRep.IsNearlyZero())
        {
            const float IntoWall = -static_cast<float>(FVector2D::DotProduct(CandDir, ObsRep));
            if (IntoWall > 0.f)
            {
                Penalty += 4.8f * IntoWall * static_cast<float>(ObsRep.Size());
            }
            else
            {
                Penalty -= 0.45f * (-IntoWall) * static_cast<float>(ObsRep.Size());
            }
        }
        if (bGridBuilt && CandSpeed > 10.f)
        {
            const FVector LookPos(
                static_cast<float>(Self.Pos.X + CandVel.X * 0.42f),
                static_cast<float>(Self.Pos.Y + CandVel.Y * 0.42f),
                0.f);
            if (!IsTraversable(LookPos, Domain))
            {
                Penalty += 12.0f;
            }
        }

        // Smooth bridge lane alignment on ALL bridge corridors (replaces broken CombR*2 > BridgeHalfW*1.65 check)
        if (bInBridge)
        {
            const float NextLat = BridgeCurLat + static_cast<float>(FVector2D::DotProduct(CandVel, BridgeRight)) * 0.55f;
            if (FMath::Abs(NextLat) > BridgeMaxSafeLat)
            {
                Penalty += 10.0f + 0.03f * (FMath::Abs(NextLat) - BridgeMaxSafeLat);
            }
            const float LatErr = FMath::Abs(NextLat - BridgeTargetLat) / FMath::Max(120.f, BridgeHalfW);
            Penalty += 0.55f * LatErr;
            if (static_cast<float>(FVector2D::DotProduct(CandDir, BridgeFwd)) < 0.25f)
            {
                Penalty += 1.25f;
            }
        }

        // Neighbor VO / TTC evaluation
        for (int32 n = 0; n < TopCount; ++n)
        {
            const FWW3NavAgentState& N = *TopNeighbors[n];
            const FVector2D RelPos = N.Pos - Self.Pos;
            const float CombR = Self.RadiusUU + N.RadiusUU;
            const float SafeR = CombR * (N.bIsBuilding ? 1.07f : 1.05f);
            const float DistSq = static_cast<float>(RelPos.SizeSquared());
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D DirToN = RelPos / Dist;

            float PrioW = 1.0f;
            if (N.bIsBuilding)
            {
                PrioW = 2.6f;
            }
            else
            {
                PrioW = FMath::Clamp(N.MassTons / FMath::Max(1.f, Self.MassTons), 0.72f, 1.75f);
                if (N.bIsMoving && !Self.bIsMoving) PrioW *= 1.25f;
                else if (!N.bIsMoving && Self.bIsMoving && N.TeamId == Self.TeamId) PrioW *= 0.92f;
                if (!bInBridge && TopOnBridge[n]) PrioW *= 1.40f;
                else if (bInBridge && !TopOnBridge[n]) PrioW *= 0.80f;
            }

            // Immediate overlap handling
            if (DistSq < SafeR * SafeR)
            {
                const float IntoNeighbor = static_cast<float>(FVector2D::DotProduct(CandVel, DirToN)) / SafeMaxSpeed;
                if (N.bIsBuilding)
                {
                    // Never push into building; tangent/outward movement pays zero penalty
                    if (IntoNeighbor > -0.02f)
                    {
                        Penalty += 18.0f * (IntoNeighbor + 0.08f);
                    }
                }
                else if (IntoNeighbor > 0.f)
                {
                    Penalty += 8.5f * PrioW * IntoNeighbor;
                }
            }

            // Predicted Time-To-Collision (RVO-damped relative velocity for moving same-team agents)
            const FVector2D EffVel = (!N.bIsBuilding && N.bIsMoving && N.TeamId == Self.TeamId)
                ? (CandVel * 0.75f + Self.Vel * 0.25f)
                : CandVel;
            const FVector2D RelVel = EffVel - N.Vel;
            const float RelSpeedSq = static_cast<float>(RelVel.SizeSquared());
            if (RelSpeedSq > 16.f)
            {
                const float TClosest = FMath::Clamp(static_cast<float>(FVector2D::DotProduct(RelPos, RelVel)) / RelSpeedSq, 0.f, HorizonSec);
                const FVector2D FutureDelta = RelPos - RelVel * TClosest;
                const float FutureDistSq = static_cast<float>(FutureDelta.SizeSquared());
                const float PredictR = SafeR * 1.12f;
                if (FutureDistSq < PredictR * PredictR)
                {
                    const float FutureDist = FMath::Sqrt(FutureDistSq);
                    const float PenFrac = (PredictR - FutureDist) / FMath::Max(1.f, PredictR);
                    const float Urgency = (HorizonSec - TClosest) / HorizonSec;
                    Penalty += PrioW * PenFrac * (1.25f + 2.85f * Urgency * Urgency);
                }
            }

            // Oncoming friendly column right-hand lane passing bias (eliminates head-on deadlocks!)
            if (!N.bIsBuilding && N.TeamId == Self.TeamId && N.bIsMoving && Dist < CombR * 3.8f)
            {
                const FVector2D NVelDir = N.Vel.GetSafeNormal();
                const float AheadDot = static_cast<float>(FVector2D::DotProduct(DirToN, PrefDir));
                if (!NVelDir.IsNearlyZero() &&
                    static_cast<float>(FVector2D::DotProduct(PrefDir, NVelDir)) < -0.35f &&
                    AheadDot > 0.25f)
                {
                    const float RightDot = static_cast<float>(FVector2D::DotProduct(CandDir, RightOfPref));
                    if (RightDot > 0.f)
                    {
                        Penalty -= 0.65f * RightDot;
                    }
                    else
                    {
                        Penalty += 0.90f * (-RightDot);
                    }
                }
            }

            // Same-direction bridge convoy spacing (follow smoothly instead of swerving into guardrails)
            if (bInBridge && !N.bIsBuilding && N.TeamId == Self.TeamId && Dist < CombR * 1.45f)
            {
                const float AlongBridge = static_cast<float>(FVector2D::DotProduct(RelPos, BridgeFwd));
                const float LatDiff = FMath::Abs(static_cast<float>(FVector2D::DotProduct(RelPos, BridgeRight)));
                const float NAlongVel = static_cast<float>(FVector2D::DotProduct(N.Vel, BridgeFwd));
                if (AlongBridge > 10.f && LatDiff < CombR * 1.05f && NAlongVel > -25.f)
                {
                    const float MyFwdSpeed = static_cast<float>(FVector2D::DotProduct(CandVel, BridgeFwd));
                    if (MyFwdSpeed > FMath::Max(20.f, NAlongVel + 35.f))
                    {
                        Penalty += 2.2f * ((MyFwdSpeed - NAlongVel) / SafeMaxSpeed);
                    }
                }
            }
        }

        if (Penalty < BestPenalty)
        {
            BestPenalty = Penalty;
            BestVel = CandVel;
        }
    }

    // Subtle smooth static wall-glide assist when grazing tight clearance cells
    if (!ObsRep.IsNearlyZero())
    {
        BestVel += ObsRep * (SafeMaxSpeed * 0.18f);
    }

    if (static_cast<float>(BestVel.SizeSquared()) > SafeMaxSpeed * SafeMaxSpeed)
    {
        BestVel = BestVel.GetSafeNormal() * SafeMaxSpeed;
    }
    return BestVel;
}

FVector2D UWW3PathfindingSubsystem::ComputeIntelligentSteering(
    const FWW3NavAgentState& Self,
    const FVector2D& PreferredVel,
    float MaxSpeedUU,
    EWW3NavDomain Domain,
    const TArray<FWW3NavAgentState>& Neighbors,
    FVector2D& OutHardPush) const
{
    return ComputeSteeringInternal(Self, PreferredVel, MaxSpeedUU, Domain, TArrayView<const FWW3NavAgentState>(Neighbors), OutHardPush);
}

FVector2D UWW3PathfindingSubsystem::ComputeSteeringZeroAlloc(
    const FWW3NavAgentState& Self,
    TArrayView<const FWW3NavAgentState> Neighbors,
    const FVector2D& DesiredDir) const
{
    FVector2D UnusedHardPush = FVector2D::ZeroVector;
    const float MaxSpeed = FMath::Max(120.f, static_cast<float>(Self.Vel.Size()));
    return ComputeSteeringInternal(Self, DesiredDir.GetSafeNormal() * MaxSpeed, MaxSpeed, EWW3NavDomain::GroundVehicle, Neighbors, UnusedHardPush);
}

bool UWW3PathfindingSubsystem::ClampPositionToBridgeOrLand(FVector& InOutWorldPos, float AgentRadiusUU, EWW3NavDomain Domain, bool& bOutOnBridge) const
{
    bOutOnBridge = false;
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt) return true;

    const FVector2D P(InOutWorldPos.X, InOutWorldPos.Y);

    if (Domain != EWW3NavDomain::Naval)
    {
        for (const FWW3BridgeCorridor& B : Bridges)
        {
            const FVector2D StartXY = B.StartUU();
            const FVector2D EndXY   = B.EndUU();
            const float HalfW       = B.HalfWidthUU();
            const float DeckZ       = B.DeckZUU();
            float T = 0.f;
            const float Dist = PointToSegDist2D(P, StartXY, EndXY, &T);
            if (T > 0.04f && T < 0.96f && Dist <= HalfW + 260.f)
            {
                bOutOnBridge = true;
                const float MaxLat = FMath::Max(120.f, HalfW - AgentRadiusUU * 0.62f);
                if (Dist > MaxLat)
                {
                    const FVector2D OnAxis = FMath::Lerp(StartXY, EndXY, T);
                    const FVector2D OutDir = (P - OnAxis).GetSafeNormal();
                    const FVector2D Clamped = OnAxis + OutDir * MaxLat;
                    InOutWorldPos.X = Clamped.X;
                    InOutWorldPos.Y = Clamped.Y;
                }
                InOutWorldPos.Z = FMath::Max(InOutWorldPos.Z, DeckZ);
                return true;
            }
        }
    }

    int32 GX, GY;
    WorldToCell(InOutWorldPos, GX, GY);
    if (!IsCellPassable(GX, GY, Domain))
    {
        const FVector Safe = ClampToNearestTraversable(InOutWorldPos, Domain, 5);
        InOutWorldPos.X = Safe.X;
        InOutWorldPos.Y = Safe.Y;
        return false;
    }
    return true;
}

float UWW3PathfindingSubsystem::GetTerrainSpeedMultiplier(const FVector& WorldLoc, EWW3NavDomain Domain) const
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt) return 1.0f;
    int32 GX, GY;
    WorldToCell(WorldLoc, GX, GY);
    const FNavCell& C = Cells[CellIdx(GX, GY)];
    if (C.Flags & (FLAG_ROAD | FLAG_BRIDGE)) return (Domain == EWW3NavDomain::GroundVehicle) ? 1.18f : 1.08f;
    if (C.Flags & FLAG_CRATER) return (Domain == EWW3NavDomain::GroundVehicle) ? 0.68f : 0.85f;
    if (C.SlopeDeg > 14.f) return FMath::Clamp(1.0f - (C.SlopeDeg - 14.f) * 0.015f, 0.62f, 1.0f);
    return 1.0f;
}

bool UWW3PathfindingSubsystem::IsOnRoadOrBridge(const FVector& WorldLoc) const
{
    if (!bGridBuilt) return false;
    int32 GX, GY;
    WorldToCell(WorldLoc, GX, GY);
    return (Cells[CellIdx(GX, GY)].Flags & (FLAG_ROAD | FLAG_BRIDGE)) != 0;
}

float UWW3PathfindingSubsystem::SampleTerrainHeightZ(const FVector& WorldLoc, bool bIncludeBridge) const
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return 0.f;

    const float FX = (WorldLoc.X - BoundsMinX) / DynCellSizeX - 0.5f;
    const float FY = (WorldLoc.Y - BoundsMinY) / DynCellSizeY - 0.5f;
    const int32 X0 = FMath::Clamp(FMath::FloorToInt(FX), 0, GridW - 1);
    const int32 Y0 = FMath::Clamp(FMath::FloorToInt(FY), 0, GridH - 1);
    const int32 X1 = FMath::Clamp(X0 + 1, 0, GridW - 1);
    const int32 Y1 = FMath::Clamp(Y0 + 1, 0, GridH - 1);
    const float Tx = FMath::Clamp(FX - static_cast<float>(X0), 0.f, 1.f);
    const float Ty = FMath::Clamp(FY - static_cast<float>(Y0), 0.f, 1.f);

    auto CellZ = [this, bIncludeBridge](int32 GX, int32 GY) -> float
    {
        const FNavCell& C = Cells[CellIdx(GX, GY)];
        if (!bIncludeBridge && (C.Flags & FLAG_BRIDGE) && (C.Flags & FLAG_WATER))
        {
            return -65.f;
        }
        return C.HeightZ;
    };

    const float Z00 = CellZ(X0, Y0);
    const float Z10 = CellZ(X1, Y0);
    const float Z01 = CellZ(X0, Y1);
    const float Z11 = CellZ(X1, Y1);
    const float Z0 = FMath::Lerp(Z00, Z10, Tx);
    const float Z1 = FMath::Lerp(Z01, Z11, Tx);
    return FMath::Lerp(Z0, Z1, Ty);
}

bool UWW3PathfindingSubsystem::SampleTerrainHeightAndNormal(float WorldX, float WorldY, float& OutZ, FVector& OutNormal) const
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH)
    {
        OutZ = 0.f;
        OutNormal = FVector::UpVector;
        return false;
    }

    OutZ = SampleTerrainHeightZ(FVector(WorldX, WorldY, 0.f), true);

    const float StepX = FMath::Max(1.f, DynCellSizeX);
    const float StepY = FMath::Max(1.f, DynCellSizeY);
    const float ZLeft  = SampleTerrainHeightZ(FVector(WorldX - StepX, WorldY, 0.f), true);
    const float ZRight = SampleTerrainHeightZ(FVector(WorldX + StepX, WorldY, 0.f), true);
    const float ZDown  = SampleTerrainHeightZ(FVector(WorldX, WorldY - StepY, 0.f), true);
    const float ZUp    = SampleTerrainHeightZ(FVector(WorldX, WorldY + StepY, 0.f), true);

    const float dZdX = (ZRight - ZLeft) / (2.f * StepX);
    const float dZdY = (ZUp - ZDown) / (2.f * StepY);
    OutNormal = FVector(-dZdX, -dZdY, 1.f).GetSafeNormal();
    return true;
}
