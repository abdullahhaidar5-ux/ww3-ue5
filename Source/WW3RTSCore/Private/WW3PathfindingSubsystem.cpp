#include "WW3PathfindingSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Algo/Reverse.h"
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
    ActiveCongestionCells.Reset();
    bCongestionDirty = false;
    bHadActiveCongestion = false;
    LastCongestionInvalidateTick = 0;
    ScratchGScore.SetNumUninitialized(TotalCells);
    ScratchCameFrom.SetNumUninitialized(TotalCells);
    ScratchVisitStamp.SetNumZeroed(TotalCells);
    ScratchClosedStamp.SetNumZeroed(TotalCells);
    ScratchFlowDist.SetNumUninitialized(TotalCells);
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
    bGridBuilt = true;
    ++NavGeneration;
    ResetFlowFieldCache();

    UE_LOG(LogWW3Core, Log, TEXT("Pathfinding: Loaded baked %dx%d NavGrid '%s' (0 startup raycasts)."), GridW, GridH, *MapId);
    return true;
}

void UWW3PathfindingSubsystem::ResetNavigation()
{
    Cells.SetNumZeroed(GridW * GridH);
    CongestionPenalty.SetNumZeroed(GridW * GridH);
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
    ResetFlowFieldCache();
    ++NavGeneration;

    // 1. Sample terrain elevation, slope normal, and water channels across the 256x200 grid
    FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3NavGridBuild), false);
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
                C.HeightZ = Hit.ImpactPoint.Z;
                const float CosA = FMath::Clamp(Hit.ImpactNormal.Z, -1.f, 1.f);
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
                        if (World->LineTraceSingleByObjectType(UnderHit, FVector(X, Y, Hit.ImpactPoint.Z - 30.f), FVector(X, Y, -1800.f), ObjParams, UnderQP))
                        {
                            if (UnderHit.ImpactPoint.Z < -26.f)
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

    // 2. Dynamic World-Actor Bridge Detection (P2-GPY-02): scan world actors matching WW3_Env_Bridge or Bridge
    if (Bridges.IsEmpty())
    {
        TArray<FWW3BridgeCorridor> DiscoveredBridges;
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
        for (const FWW3BridgeCorridor& B : Bridges)
        {
            const FVector2D StartXY = B.StartUU();
            const FVector2D EndXY   = B.EndUU();
            const float HalfW       = B.HalfWidthUU();
            const float DeckZ       = B.DeckZUU();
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

    bGridBuilt = true;
    const double Ms = (FPlatformTime::Seconds() - StartSec) * 1000.0;
    UE_LOG(LogWW3Core, Log, TEXT("Pathfinding: Built %dx%d multi-layer NavGrid (%d bridges) in %.2f ms"),
        GridW, GridH, Bridges.Num(), Ms);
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
            const float DX = X - WorldLoc.X;
            const float DY = Y - WorldLoc.Y;
            if (DX * DX + DY * DY <= R2)
            {
                FNavCell& C = Cells[CellIdx(GX, GY)];
                if (bBlocked)
                {
                    C.ObstacleRef = FMath::Min<uint8>(250, C.ObstacleRef + 1);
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
}

void UWW3PathfindingSubsystem::StampCraterPenalty(const FVector& WorldLoc, float RadiusUU)
{
    if (!bGridBuilt || Cells.Num() != GridW * GridH) return;
    int32 X0, Y0, X1, Y1;
    WorldToCell(WorldLoc - FVector(RadiusUU, RadiusUU, 0.f), X0, Y0);
    WorldToCell(WorldLoc + FVector(RadiusUU, RadiusUU, 0.f), X1, Y1);
    const float R2 = RadiusUU * RadiusUU;
    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            if (FMath::Square(X - WorldLoc.X) + FMath::Square(Y - WorldLoc.Y) <= R2)
            {
                Cells[CellIdx(GX, GY)].Flags |= FLAG_CRATER;
            }
        }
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

    for (int32 GY = Y0; GY <= Y1; ++GY)
    {
        const float Y = BoundsMinY + (GY + 0.5f) * DynCellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = BoundsMinX + (GX + 0.5f) * DynCellSizeX;
            const float D2 = FMath::Square(X - WorldPos.X) + FMath::Square(Y - WorldPos.Y);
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
                }
            }
        }
    }

    if (bModified)
    {
        bCongestionDirty = true;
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

float UWW3PathfindingSubsystem::GetCellTraversalCost(int32 GX, int32 GY, EWW3NavDomain Domain, int32 ThreatTeam, bool bAvoidThreat, const UWW3AISubsystem* CachedAI) const
{
    if (Domain == EWW3NavDomain::Aircraft) return 1.0f;
    const FNavCell& C = Cells[CellIdx(GX, GY)];
    float Cost = 1.0f;

    if (Domain == EWW3NavDomain::GroundVehicle)
    {
        if (C.Flags & FLAG_BRIDGE) Cost = 0.58f;
        else if (C.Flags & FLAG_ROAD) Cost = 0.65f;
        else
        {
            Cost = 1.0f + FMath::Max(0.f, (C.SlopeDeg - 8.f) * 0.08f);
        }
        if (C.Flags & FLAG_CRATER) Cost += 1.25f;
        const int32 Idx = CellIdx(GX, GY);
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
        if (C.Flags & FLAG_CRATER) Cost += 0.20f;
        const int32 Idx = CellIdx(GX, GY);
        if (CongestionPenalty.IsValidIndex(Idx) && CongestionPenalty[Idx] > 0.f)
        {
            Cost += CongestionPenalty[Idx] * 0.65f;
        }
    }
    else if (Domain == EWW3NavDomain::Naval)
    {
        Cost = (C.HeightZ < -90.f) ? 0.85f : 1.35f;
    }

    if (bAvoidThreat && ThreatTeam >= 0 && CachedAI)
    {
        const float Threat = CachedAI->SampleEnemyThreat(ThreatTeam, CellToWorld(GX, GY));
        Cost += FMath::Clamp(Threat * 0.65f, 0.f, 4.5f);
    }
    return Cost;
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
                    const float D2 = FVector::DistSquared2D(W, TargetWorld);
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

bool UWW3PathfindingSubsystem::HasClearGridLineOfSight(int32 X0, int32 Y0, int32 X1, int32 Y1, EWW3NavDomain Domain) const
{
    int32 DX = FMath::Abs(X1 - X0);
    int32 DY = FMath::Abs(Y1 - Y0);
    int32 SX = (X0 < X1) ? 1 : -1;
    int32 SY = (Y0 < Y1) ? 1 : -1;
    int32 Err = DX - DY;
    int32 X = X0, Y = Y0;

    while (true)
    {
        if (!IsCellPassable(X, Y, Domain)) return false;
        if (X == X1 && Y == Y1) break;
        const int32 E2 = 2 * Err;
        const int32 PrevX = X, PrevY = Y;
        if (E2 > -DY) { Err -= DY; X += SX; }
        if (E2 <  DX) { Err += DX; Y += SY; }
        if (X != PrevX && Y != PrevY)
        {
            if (!IsCellPassable(PrevX, Y, Domain) || !IsCellPassable(X, PrevY, Domain))
            {
                return false;
            }
        }
    }
    return true;
}

bool UWW3PathfindingSubsystem::FindPath(
    const FVector& StartWorld, const FVector& GoalWorld, EWW3NavDomain Domain,
    TArray<FVector>& OutWaypoints, int32 FriendlyTeamForThreat, bool bAvoidThreat) const
{
    OutWaypoints.Reset();
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt)
    {
        OutWaypoints.Add(GoalWorld);
        return true;
    }

    const FVector SafeStart = ClampToNearestTraversable(StartWorld, Domain, 10);
    const FVector SafeGoal  = ClampToNearestTraversable(GoalWorld, Domain, 18);

    int32 SX, SY, GX, GY;
    WorldToCell(SafeStart, SX, SY);
    WorldToCell(SafeGoal, GX, GY);
    if (SX == GX && SY == GY)
    {
        OutWaypoints.Add(SafeGoal);
        return true;
    }

    if (!bAvoidThreat && HasClearGridLineOfSight(SX, SY, GX, GY, Domain))
    {
        if (FVector::DistSquared2D(SafeStart, SafeGoal) < FMath::Square(3200.f))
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
        return ((DX + DY) + (1.41421356f - 2.f) * FMath::Min(DX, DY)) * 0.58f;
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
    constexpr int32 MaxExpansions = 12000;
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

            const float StepCost = DirCost[d] * GetCellTraversalCost(NX, NY, Domain, FriendlyTeamForThreat, bAvoidThreat, CachedAI);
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
        OutWaypoints.Add(SafeGoal);
        return false;
    }

    TArray<FIntPoint> RawCells;
    for (int32 C = EndIdx; C != INDEX_NONE && C != StartIdx && ScratchVisitStamp[C] == Stamp; C = ScratchCameFrom[C])
    {
        RawCells.Add(FIntPoint(C % GridW, C / GridW));
        if (RawCells.Num() > 1024) break;
    }
    RawCells.Add(FIntPoint(SX, SY));
    Algo::Reverse(RawCells);

    TArray<FIntPoint> SmoothCells;
    int32 Anchor = 0;
    SmoothCells.Add(RawCells[0]);
    while (Anchor < RawCells.Num() - 1)
    {
        int32 Furthest = Anchor + 1;
        for (int32 Probe = FMath::Min(RawCells.Num() - 1, Anchor + 28); Probe > Anchor + 1; --Probe)
        {
            if (HasClearGridLineOfSight(RawCells[Anchor].X, RawCells[Anchor].Y, RawCells[Probe].X, RawCells[Probe].Y, Domain))
            {
                Furthest = Probe;
                break;
            }
        }
        SmoothCells.Add(RawCells[Furthest]);
        Anchor = Furthest;
    }

    for (int32 i = 1; i < SmoothCells.Num(); ++i)
    {
        FVector WP = CellToWorld(SmoothCells[i].X, SmoothCells[i].Y);
        if (i == SmoothCells.Num() - 1 && bReached)
        {
            WP = SafeGoal;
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
    OutField.Domain = Domain;
    OutField.Generation = NavGeneration;
    OutField.LastUsedSimTick = CurrentSimTick;
    OutField.DirGrid.SetNumZeroed(Total);

    ScratchOpenHeap.Reset();
    ScratchFlowDist[GoalIdx] = 0.f;
    ScratchOpenHeap.HeapPush(FAStarHeapNode{ GoalIdx, 0.f });

    static constexpr int32 Dirs4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

    while (!ScratchOpenHeap.IsEmpty())
    {
        FAStarHeapNode Cur;
        ScratchOpenHeap.HeapPop(Cur, EAllowShrinking::No);
        if (Cur.FScore > ScratchFlowDist[Cur.Cell] + 1e-3f) continue;

        const int32 CX = Cur.Cell % GridW;
        const int32 CY = Cur.Cell / GridW;

        for (int32 d = 0; d < 4; ++d)
        {
            const int32 NX = CX + Dirs4[d][0];
            const int32 NY = CY + Dirs4[d][1];
            if (!IsCellPassable(NX, NY, Domain)) continue;
            const int32 NIdx = CellIdx(NX, NY);
            const float Cost = GetCellTraversalCost(NX, NY, Domain, -1, false, nullptr);
            const float ND = Cur.FScore + Cost;
            if (ND < ScratchFlowDist[NIdx])
            {
                ScratchFlowDist[NIdx] = ND;
                ScratchOpenHeap.HeapPush(FAStarHeapNode{ NIdx, ND });
            }
        }
    }

    static constexpr int32 Dirs8[8][2] = {
        { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 },
        { 1, 1 }, { 1, -1 }, { -1, 1 }, { -1, -1 }
    };
    for (int32 GY = 0; GY < GridH; ++GY)
    {
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const int32 Idx = CellIdx(GX, GY);
            if (Idx == GoalIdx || ScratchFlowDist[Idx] >= 1e20f) continue;

            float BestD = ScratchFlowDist[Idx];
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

void UWW3PathfindingSubsystem::AdvanceFlowFieldBudget(uint32 CurrentSimTick, int32 MaxRebuildsThisTick)
{
    if (CurrentSimTick != LastBudgetTick)
    {
        DecayTemporaryCongestion(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
        // CongestionPenalty is applied directly in single-unit A* stuck-replanning (FindPath)
        // without invalidating global NavGeneration / 64-slot macro FlowCache.
        bCongestionDirty = false;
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

    // Fast O(1) macro-sector quantization BEFORE expensive ClampToNearestTraversable spiral search!
    // On mountainous/coastal real-world AWS DEM terrains, running ClampToNearestTraversable(r=16)
    // on every cache hit wastes ~1,000 cell checks per unit per tick. Defer clamping strictly to cache misses.
    int32 RawGGX, RawGGY;
    WorldToCell(GoalWorld, RawGGX, RawGGY);

    // Coarse 8x8 macro-sector quantization so regiments attacking the same zone share 1 cached field
    const int32 GoalMacroX = RawGGX >> 3;
    const int32 GoalMacroY = RawGGY >> 3;
    const int32 MacroKey = (GoalMacroY << 5) | GoalMacroX;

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
            // Beyond per-tick rebuild budget: return clean direct normalized direction without stalling Game Thread
            ++FlowCacheBudgetDeferrals;
            Result.Direction = FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
            Result.bFromCachedField = false;
            return Result;
        }

        const FVector SafeGoal = IsCellPassable(RawGGX, RawGGY, Domain)
            ? GoalWorld
            : ClampToNearestTraversable(GoalWorld, Domain, 16);
        WorldToCell(SafeGoal, RawGGX, RawGGY);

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

        int32 SeedGX = FMath::Clamp((GoalMacroX << 3) + 4, 0, GridW - 1);
        int32 SeedGY = FMath::Clamp((GoalMacroY << 3) + 4, 0, GridH - 1);
        if (!IsCellPassable(SeedGX, SeedGY, Domain))
        {
            SeedGX = RawGGX;
            SeedGY = RawGGY;
        }
        BuildFlowField(SeedGX, SeedGY, MacroKey, Domain, CurrentSimTick, *Found);
    }

    int32 FX, FY;
    WorldToCell(FromWorld, FX, FY);
    const FVector2f DirF = Found->DirGrid[CellIdx(FX, FY)];
    if (!DirF.IsNearlyZero())
    {
        Result.Direction = FVector2D(DirF.X, DirF.Y);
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
    if (Domain == EWW3NavDomain::Aircraft)
    {
        FVector2D Sep = FVector2D::ZeroVector;
        for (const FWW3NavAgentState& N : Neighbors)
        {
            const FVector2D Delta = Self.Pos - N.Pos;
            const float MinD = (Self.RadiusUU + N.RadiusUU) * 1.15f;
            const float D2 = Delta.SizeSquared();
            if (D2 > 1.f && D2 < MinD * MinD)
            {
                const float D = FMath::Sqrt(D2);
                Sep += (Delta / D) * ((MinD - D) / MinD) * MaxSpeedUU * 0.65f;
            }
        }
        return (PreferredVel + Sep).GetClampedToMaxSize(MaxSpeedUU);
    }

    FVector2D AvoidForce = FVector2D::ZeroVector;
    float ForwardBrakeMult = 1.0f;
    constexpr float HorizonSec = 1.45f;

    FVector2D BridgeAxis = FVector2D::ZeroVector;
    float BridgeHalfW = 580.f;
    const bool bInBridge = (Domain != EWW3NavDomain::Naval) && FindBridgeCorridorAt(Self.Pos, BridgeAxis, BridgeHalfW);
    const FVector2D PrefDir = PreferredVel.GetSafeNormal();
    const bool bHasPrefDir = !PrefDir.IsNearlyZero();

    for (const FWW3NavAgentState& N : Neighbors)
    {
        const FVector2D RelPos = N.Pos - Self.Pos;
        const float CombR = Self.RadiusUU + N.RadiusUU;
        const float SafeR = CombR * (N.bIsBuilding ? 1.08f : 1.05f);
        const float DistSq = RelPos.SizeSquared();

        if (bInBridge && !N.bIsBuilding && (CombR * 2.0f > BridgeHalfW * 1.65f))
        {
            const float ConvoySpacingR = CombR * 1.32f;
            if (DistSq < ConvoySpacingR * ConvoySpacingR)
            {
                const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
                const float AlongAxis = FVector2D::DotProduct(RelPos, BridgeAxis);
                const float TravelAxisSign = bHasPrefDir ? (FVector2D::DotProduct(PrefDir, BridgeAxis) >= 0.f ? 1.f : -1.f) : (AlongAxis >= 0.f ? 1.f : -1.f);
                const float AheadAlongTravel = AlongAxis * TravelAxisSign;

                if (AheadAlongTravel > -20.f)
                {
                    const FVector2D BackAxisDir = -BridgeAxis * TravelAxisSign;
                    const float Pen = FMath::Max(0.f, SafeR - Dist);
                    if (Pen > 0.f)
                    {
                        OutHardPush += BackAxisDir * (Pen * 0.72f);
                    }
                    const float GapRatio = FMath::Clamp((Dist - SafeR) / FMath::Max(40.f, ConvoySpacingR - SafeR), 0.f, 1.f);
                    ForwardBrakeMult = FMath::Min(ForwardBrakeMult, GapRatio * 0.65f);
                    AvoidForce += BackAxisDir * (MaxSpeedUU * (1.f - GapRatio) * 0.85f);
                    continue;
                }
            }
        }

        if (DistSq < SafeR * SafeR)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D PushDir = (Dist > 1.5f) ? (-RelPos / Dist) : FVector2D(1.f, 0.f);
            const float Overlap = SafeR - Dist;
            const float MyShare = N.bIsBuilding ? 1.0f : FMath::Clamp(N.MassTons / FMath::Max(0.5f, Self.MassTons + N.MassTons), 0.45f, 0.88f);
            OutHardPush += PushDir * (Overlap * MyShare * 0.78f);

            const FVector2D RightTang(-PushDir.Y, PushDir.X);
            AvoidForce += (PushDir * 1.25f + RightTang * 0.75f) * MaxSpeedUU;
            if (bHasPrefDir && FVector2D::DotProduct(RelPos / Dist, PrefDir) > 0.35f)
            {
                ForwardBrakeMult = FMath::Min(ForwardBrakeMult, 0.20f);
            }
            continue;
        }

        const float ProxAheadR = CombR * 1.38f;
        if (bHasPrefDir && DistSq < ProxAheadR * ProxAheadR)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D DirToN = RelPos / Dist;
            const float AheadDot = FVector2D::DotProduct(DirToN, PrefDir);
            if (AheadDot > 0.50f)
            {
                const float ProxT = FMath::Clamp((Dist - SafeR) / FMath::Max(25.f, ProxAheadR - SafeR), 0.f, 1.f);
                ForwardBrakeMult = FMath::Min(ForwardBrakeMult, FMath::Lerp(0.18f, 0.92f, ProxT));
                const FVector2D RightOfPref(-PrefDir.Y, PrefDir.X);
                const float SideSign = (FVector2D::DotProduct(DirToN, RightOfPref) >= 0.f) ? -1.f : 1.f;
                AvoidForce += RightOfPref * (SideSign * MaxSpeedUU * (1.f - ProxT) * 1.35f);
            }
        }

        const float LookR = SafeR + MaxSpeedUU * HorizonSec;
        if (DistSq > LookR * LookR) continue;

        const FVector2D RelVel = PreferredVel - N.Vel;
        const float RelSpeedSq = RelVel.SizeSquared();
        if (RelSpeedSq < 25.f) continue;

        const float TClosest = FMath::Clamp(FVector2D::DotProduct(RelPos, RelVel) / RelSpeedSq, 0.f, HorizonSec);
        const FVector2D FutureDelta = RelPos - RelVel * TClosest;
        const float FutureDistSq = FutureDelta.SizeSquared();
        const float PredictR = SafeR * 1.22f;

        if (FutureDistSq < PredictR * PredictR)
        {
            const float FutureDist = FMath::Max(1.f, FMath::Sqrt(FutureDistSq));
            const float Urgency = (1.f - TClosest / HorizonSec) * ((PredictR - FutureDist) / PredictR);
            FVector2D EvadeDir = -FutureDelta / FutureDist;
            const FVector2D Right(-PrefDir.Y, PrefDir.X);
            if (bHasPrefDir && FVector2D::DotProduct(EvadeDir, Right) < -0.15f && !N.bIsBuilding)
            {
                EvadeDir = (EvadeDir + Right * 0.85f).GetSafeNormal();
            }
            const float Weight = N.bIsBuilding ? 1.65f : 1.30f;
            AvoidForce += EvadeDir * (MaxSpeedUU * Urgency * Weight);
        }
    }

    FVector2D ResultVel = PreferredVel * ForwardBrakeMult + AvoidForce;
    if (ResultVel.SizeSquared() > MaxSpeedUU * MaxSpeedUU)
    {
        ResultVel = ResultVel.GetSafeNormal() * MaxSpeedUU;
    }
    return ResultVel;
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
