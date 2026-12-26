#include "WW3PathfindingSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Algo/Reverse.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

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
}

void UWW3PathfindingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    const int32 TotalCells = GridW * GridH;
    Cells.SetNumZeroed(TotalCells);
    ScratchGScore.SetNumUninitialized(TotalCells);
    ScratchCameFrom.SetNumUninitialized(TotalCells);
    ScratchVisitStamp.SetNumZeroed(TotalCells);
    ScratchClosedStamp.SetNumZeroed(TotalCells);
    ScratchFlowDist.SetNumUninitialized(TotalCells);
    ScratchOpenHeap.Reserve(1024);
    AStarSearchStamp = 1;
    bGridBuilt = false;
    NavGeneration = 1;
}

void UWW3PathfindingSubsystem::Deinitialize()
{
    ResetNavigation();
    Super::Deinitialize();
}

void UWW3PathfindingSubsystem::ResetNavigation()
{
    Cells.SetNumZeroed(GridW * GridH);
    Bridges.Reset();
    FlowCache.Reset();
    bGridBuilt = false;
    ++NavGeneration;
}

void UWW3PathfindingSubsystem::WorldToCell(const FVector& W, int32& OutGX, int32& OutGY) const
{
    OutGX = FMath::Clamp(FMath::FloorToInt((W.X - MinX) / CellSizeX), 0, GridW - 1);
    OutGY = FMath::Clamp(FMath::FloorToInt((W.Y - MinY) / CellSizeY), 0, GridH - 1);
}

FVector UWW3PathfindingSubsystem::CellToWorld(int32 GX, int32 GY) const
{
    const float X = MinX + (GX + 0.5f) * CellSizeX;
    const float Y = MinY + (GY + 0.5f) * CellSizeY;
    const float Z = (InBounds(GX, GY) && Cells.Num() == GridW * GridH) ? Cells[CellIdx(GX, GY)].HeightZ : 0.f;
    return FVector(X, Y, Z);
}

void UWW3PathfindingSubsystem::RegisterBridgeCorridor(const FVector2D& StartXY, const FVector2D& EndXY, float HalfWidthUU, float DeckZ)
{
    FWW3BridgeCorridor B;
    B.StartXY = StartXY;
    B.EndXY = EndXY;
    B.HalfWidthUU = FMath::Max(260.f, HalfWidthUU);
    B.DeckZ = DeckZ;
    Bridges.Add(B);

    if (Cells.Num() == GridW * GridH)
    {
        for (int32 GY = 0; GY < GridH; ++GY)
        {
            const float Y = MinY + (GY + 0.5f) * CellSizeY;
            for (int32 GX = 0; GX < GridW; ++GX)
            {
                const float X = MinX + (GX + 0.5f) * CellSizeX;
                const float D = PointToSegDist2D(FVector2D(X, Y), StartXY, EndXY);
                if (D <= B.HalfWidthUU)
                {
                    FNavCell& C = Cells[CellIdx(GX, GY)];
                    // Preserve FLAG_WATER underneath bridges so Naval units can sail cleanly under bridge spans!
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
    FlowCache.Reset();
    ++NavGeneration;

    // 1. Sample exact terrain elevation, slope normal, and water channels across the entire 256x200 grid
    FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3NavGridBuild), false);
    const FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);

    for (int32 GY = 0; GY < GridH; ++GY)
    {
        const float Y = MinY + (GY + 0.5f) * CellSizeY;
        for (int32 GX = 0; GX < GridW; ++GX)
        {
            const float X = MinX + (GX + 0.5f) * CellSizeX;
            FNavCell& C = Cells[CellIdx(GX, GY)];
            FHitResult Hit;
            if (World->LineTraceSingleByObjectType(Hit, FVector(X, Y, 4500.f), FVector(X, Y, -1800.f), ObjParams, QP))
            {
                C.HeightZ = Hit.ImpactPoint.Z;
                const float CosA = FMath::Clamp(Hit.ImpactNormal.Z, -1.f, 1.f);
                C.SlopeDeg = FMath::RadiansToDegrees(FMath::Acos(CosA));
                // Check if hit actor is a bridge deck!
                if (Hit.GetActor() && Hit.GetActor()->GetName().Contains(TEXT("Bridge")))
                {
                    C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                    C.SlopeDeg = 0.f;
                    // Also check underneath bridge deck so Naval pathfinding knows deep water passes below!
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

    // 2. Register Straits of Thunder 3 bridge corridors (North +4800, Center 0, South -4800) if water exists
    if (bMapHasWater && Bridges.IsEmpty())
    {
        // Straits channel center X(y) = 1150*sin(y/4600) + 520*cos(y/9500) - 0.14*y
        const float BridgeYs[3] = { -4800.f, 0.f, 4800.f };
        for (float BY : BridgeYs)
        {
            const float CX = 1150.f * FMath::Sin(BY / 4600.f) + 520.f * FMath::Cos(BY / 9500.f) - 0.14f * BY;
            RegisterBridgeCorridor(FVector2D(CX - 2350.f, BY), FVector2D(CX + 2350.f, BY), 580.f, 16.f);
        }
    }
    else
    {
        // Re-apply any pre-registered bridges (preserving FLAG_WATER underneath for Naval passage!)
        for (const FWW3BridgeCorridor& B : Bridges)
        {
            for (int32 GY = 0; GY < GridH; ++GY)
            {
                const float Y = MinY + (GY + 0.5f) * CellSizeY;
                for (int32 GX = 0; GX < GridW; ++GX)
                {
                    const float X = MinX + (GX + 0.5f) * CellSizeX;
                    if (PointToSegDist2D(FVector2D(X, Y), B.StartXY, B.EndXY) <= B.HalfWidthUU)
                    {
                        FNavCell& C = Cells[CellIdx(GX, GY)];
                        C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                        C.HeightZ = FMath::Max(C.HeightZ, B.DeckZ);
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

    // 3. Stamp paved road network from UWW3TerritorySubsystem so vehicles prefer roads naturally!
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
                    const float Y = MinY + (GY + 0.5f) * CellSizeY;
                    for (int32 GX = X0; GX <= X1; ++GX)
                    {
                        const float X = MinX + (GX + 0.5f) * CellSizeX;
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

    // 4. Add a 1-cell shoreline safety margin around deep water so wide tanks never dangle off riverbanks!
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
        const float Y = MinY + (GY + 0.5f) * CellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = MinX + (GX + 0.5f) * CellSizeX;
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
        const float Y = MinY + (GY + 0.5f) * CellSizeY;
        for (int32 GX = X0; GX <= X1; ++GX)
        {
            const float X = MinX + (GX + 0.5f) * CellSizeX;
            if (FMath::Square(X - WorldLoc.X) + FMath::Square(Y - WorldLoc.Y) <= R2)
            {
                Cells[CellIdx(GX, GY)].Flags |= FLAG_CRATER;
            }
        }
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
        // Naval vessels can sail cleanly under bridges over deep channel water!
        return (C.Flags & FLAG_WATER) != 0 && (C.Flags & FLAG_BLOCKED) == 0;
    }

    // GroundVehicle & Infantry:
    if (C.Flags & FLAG_BLOCKED) return false;
    if ((C.Flags & FLAG_WATER) && !(C.Flags & FLAG_BRIDGE)) return false;
    if (Domain == EWW3NavDomain::GroundVehicle && C.SlopeDeg > 33.f && !(C.Flags & FLAG_BRIDGE)) return false;
    if (Domain == EWW3NavDomain::Infantry && C.SlopeDeg > 48.f && !(C.Flags & FLAG_BRIDGE)) return false;
    return true;
}

float UWW3PathfindingSubsystem::GetCellTraversalCost(int32 GX, int32 GY, EWW3NavDomain Domain, int32 ThreatTeam, bool bAvoidThreat) const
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
    }
    else if (Domain == EWW3NavDomain::Infantry)
    {
        if (C.Flags & FLAG_BRIDGE) Cost = 0.70f;
        else if (C.Flags & FLAG_ROAD) Cost = 0.85f;
        else Cost = 1.0f + FMath::Max(0.f, (C.SlopeDeg - 16.f) * 0.04f);
        // Infantry actually likes craters slightly less slowdown (uses them as cover!)
        if (C.Flags & FLAG_CRATER) Cost += 0.20f;
    }
    else if (Domain == EWW3NavDomain::Naval)
    {
        Cost = (C.HeightZ < -90.f) ? 0.85f : 1.35f; // Prefer deeper channel center
    }

    if (bAvoidThreat && ThreatTeam >= 0)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3AISubsystem* AI = W->GetSubsystem<UWW3AISubsystem>())
            {
                const float Threat = AI->SampleEnemyThreat(ThreatTeam, CellToWorld(GX, GY));
                Cost += FMath::Clamp(Threat * 0.65f, 0.f, 4.5f);
            }
        }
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
        // Supercover corner safety check (never clip past water/building corner!)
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

    // Fast path: if completely clear straight-line LOS and not avoiding threat, return direct!
    if (!bAvoidThreat && HasClearGridLineOfSight(SX, SY, GX, GY, Domain))
    {
        // Only shortcut if it doesn't skip a much faster nearby road or cross water
        if (FVector::DistSquared2D(SafeStart, SafeGoal) < FMath::Square(3200.f))
        {
            OutWaypoints.Add(SafeGoal);
            return true;
        }
    }

    const int32 TotalCells = GridW * GridH;
    const int32 StartIdx = CellIdx(SX, SY);
    const int32 GoalIdx  = CellIdx(GX, GY);

    // Zero-allocation A* scratch buffers via generation stamp (avoids 460KB alloc/clear per FindPath call!)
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

    auto Heuristic = [GX, GY](int32 X, int32 Y) -> float
    {
        const float DX = static_cast<float>(FMath::Abs(X - GX));
        const float DY = static_cast<float>(FMath::Abs(Y - GY));
        // Octile distance scaled by minimum possible cell cost (0.58 on bridge) so heuristic stays admissible!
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
            // Prevent diagonal corner cutting around buildings or water edges!
            if (d >= 4)
            {
                if (!IsCellPassable(CX + Dirs[d][0], CY, Domain) || !IsCellPassable(CX, CY + Dirs[d][1], Domain))
                {
                    continue;
                }
            }
            const int32 NIdx = CellIdx(NX, NY);
            if (ScratchClosedStamp[NIdx] == Stamp) continue;

            const float StepCost = DirCost[d] * GetCellTraversalCost(NX, NY, Domain, FriendlyTeamForThreat, bAvoidThreat);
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

    // Reconstruct raw grid cells
    TArray<FIntPoint> RawCells;
    for (int32 C = EndIdx; C != INDEX_NONE && C != StartIdx && ScratchVisitStamp[C] == Stamp; C = ScratchCameFrom[C])
    {
        RawCells.Add(FIntPoint(C % GridW, C / GridW));
        if (RawCells.Num() > 1024) break;
    }
    RawCells.Add(FIntPoint(SX, SY));
    Algo::Reverse(RawCells);

    // String-pull smoothing (LOS visibility funneling -> clean natural RTS waypoints!)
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

    // Convert smoothed cells (skipping start cell) to world waypoints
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

void UWW3PathfindingSubsystem::BuildFlowField(int32 GoalGX, int32 GoalGY, EWW3NavDomain Domain, FCachedFlowField& OutField) const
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
    OutField.GoalCellIdx = GoalIdx;
    OutField.Domain = Domain;
    OutField.Generation = NavGeneration;
    OutField.LastUsedTime = FPlatformTime::Seconds();
    OutField.DirGrid.SetNumZeroed(Total);

    ScratchOpenHeap.Reset();
    ScratchFlowDist[GoalIdx] = 0.f;
    ScratchOpenHeap.HeapPush(FAStarHeapNode{ GoalIdx, 0.f });

    static constexpr int32 Dirs4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

    // Fast Dijkstra integration field from Goal outward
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
            const float Cost = GetCellTraversalCost(NX, NY, Domain, -1, false);
            const float ND = Cur.FScore + Cost;
            if (ND < ScratchFlowDist[NIdx])
            {
                ScratchFlowDist[NIdx] = ND;
                ScratchOpenHeap.HeapPush(FAStarHeapNode{ NIdx, ND });
            }
        }
    }

    // Compute smooth 8-neighbor gradient vectors pointing downhill to Goal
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

FVector2D UWW3PathfindingSubsystem::SampleFlowFieldDirection(const FVector& FromWorld, const FVector& GoalWorld, EWW3NavDomain Domain)
{
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt)
    {
        return FVector2D(GoalWorld.X - FromWorld.X, GoalWorld.Y - FromWorld.Y).GetSafeNormal();
    }

    const FVector SafeGoal = ClampToNearestTraversable(GoalWorld, Domain, 16);
    int32 GGX, GGY;
    WorldToCell(SafeGoal, GGX, GGY);
    // Bucket goal cell to 2x2 macro tiles so nearby orders share ONE cached flow field!
    GGX = FMath::Clamp((GGX & ~1), 0, GridW - 1);
    GGY = FMath::Clamp((GGY & ~1), 0, GridH - 1);
    if (!IsCellPassable(GGX, GGY, Domain))
    {
        WorldToCell(SafeGoal, GGX, GGY);
    }
    const int32 GoalIdx = CellIdx(GGX, GGY);
    const double Now = FPlatformTime::Seconds();

    FCachedFlowField* Found = nullptr;
    for (FCachedFlowField& CF : FlowCache)
    {
        if (CF.GoalCellIdx == GoalIdx && CF.Domain == Domain && CF.Generation == NavGeneration)
        {
            CF.LastUsedTime = Now;
            Found = &CF;
            break;
        }
    }

    if (!Found)
    {
        constexpr int32 MaxCache = 14;
        if (FlowCache.Num() >= MaxCache)
        {
            int32 OldestIdx = 0;
            double OldestT = FlowCache[0].LastUsedTime;
            for (int32 i = 1; i < FlowCache.Num(); ++i)
            {
                if (FlowCache[i].LastUsedTime < OldestT)
                {
                    OldestT = FlowCache[i].LastUsedTime;
                    OldestIdx = i;
                }
            }
            Found = &FlowCache[OldestIdx];
        }
        else
        {
            Found = &FlowCache.AddDefaulted_GetRef();
        }
        BuildFlowField(GGX, GGY, Domain, *Found);
    }

    int32 FX, FY;
    WorldToCell(FromWorld, FX, FY);
    const FVector2f DirF = Found->DirGrid[CellIdx(FX, FY)];
    if (!DirF.IsNearlyZero())
    {
        return FVector2D(DirF.X, DirF.Y);
    }
    return FVector2D(SafeGoal.X - FromWorld.X, SafeGoal.Y - FromWorld.Y).GetSafeNormal();
}

bool UWW3PathfindingSubsystem::FindBridgeCorridorAt(const FVector2D& Pos, FVector2D& OutAxisDir, float& OutHalfWidth) const
{
    for (const FWW3BridgeCorridor& B : Bridges)
    {
        float T = 0.f;
        const float Dist = PointToSegDist2D(Pos, B.StartXY, B.EndXY, &T);
        if (T > 0.02f && T < 0.98f && Dist <= B.HalfWidthUU + 260.f)
        {
            OutAxisDir = (B.EndXY - B.StartXY).GetSafeNormal();
            OutHalfWidth = B.HalfWidthUU;
            return true;
        }
    }
    return false;
}

FVector2D UWW3PathfindingSubsystem::ComputeIntelligentSteering(
    const FWW3NavAgentState& Self,
    const FVector2D& PreferredVel,
    float MaxSpeedUU,
    EWW3NavDomain Domain,
    const TArray<FWW3NavAgentState>& Neighbors,
    FVector2D& OutHardPush) const
{
    OutHardPush = FVector2D::ZeroVector;
    if (Domain == EWW3NavDomain::Aircraft)
    {
        // Aircraft only keep gentle horizontal air-separation so squadrons fly in neat formation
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

    // Predictive RVO / Time-To-Collision Steering + Mass-Weighted Hard Separation + Bridge Convoy Discipline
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

        // 0. Bridge corridor longitudinal convoy spacing: when two ground units exceed comfortable 2-lane bridge width,
        //    space them LONGITUDINALLY along the bridge axis instead of crushing them laterally into the guardrails!
        if (bInBridge && !N.bIsBuilding && (CombR * 2.0f > BridgeHalfW * 1.65f))
        {
            const float ConvoySpacingR = CombR * 1.32f;
            if (DistSq < ConvoySpacingR * ConvoySpacingR)
            {
                const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
                const float AlongAxis = FVector2D::DotProduct(RelPos, BridgeAxis);
                const float TravelAxisSign = bHasPrefDir ? (FVector2D::DotProduct(PrefDir, BridgeAxis) >= 0.f ? 1.f : -1.f) : (AlongAxis >= 0.f ? 1.f : -1.f);
                const float AheadAlongTravel = AlongAxis * TravelAxisSign;

                // If N is ahead of us in our travel direction on the bridge, yield longitudinally & queue cleanly behind!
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

        // 1. Hard non-penetration solver (ZERO overlapping tanks, infantry plow-throughs, or clipping through buildings!)
        if (DistSq < SafeR * SafeR)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D PushDir = (Dist > 1.5f) ? (-RelPos / Dist) : FVector2D(1.f, 0.f);
            const float Overlap = SafeR - Dist;
            // Raised minimum yield share (0.45) so heavy tanks yield/steer around infantry instead of plowing straight through!
            const float MyShare = N.bIsBuilding ? 1.0f : FMath::Clamp(N.MassTons / FMath::Max(0.5f, Self.MassTons + N.MassTons), 0.45f, 0.88f);
            OutHardPush += PushDir * (Overlap * MyShare * 0.78f);

            // Apply lateral slide tangent so units glide around each other cleanly
            const FVector2D RightTang(-PushDir.Y, PushDir.X);
            AvoidForce += (PushDir * 1.25f + RightTang * 0.75f) * MaxSpeedUU;
            if (bHasPrefDir && FVector2D::DotProduct(RelPos / Dist, PrefDir) > 0.35f)
            {
                ForwardBrakeMult = FMath::Min(ForwardBrakeMult, 0.20f);
            }
            continue;
        }

        // 1b. Immediate forward proximity braking & strong tangential steering when a friendly/blocking unit is directly ahead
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
                // Right-hand tangential steer around the blocking unit
                const FVector2D RightOfPref(-PrefDir.Y, PrefDir.X);
                const float SideSign = (FVector2D::DotProduct(DirToN, RightOfPref) >= 0.f) ? -1.f : 1.f;
                AvoidForce += RightOfPref * (SideSign * MaxSpeedUU * (1.f - ProxT) * 1.35f);
            }
        }

        // 2. Predictive Velocity Obstacle (looks 1.45s ahead to steer smoothly around oncoming columns!)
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
            // Enforce consistent right-hand passing rule to prevent symmetrical head-on deadlocks!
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
    // Clamp final speed cleanly
    if (ResultVel.SizeSquared() > MaxSpeedUU * MaxSpeedUU)
    {
        ResultVel = ResultVel.GetSafeNormal() * MaxSpeedUU;
    }
    return ResultVel;
}

bool UWW3PathfindingSubsystem::ClampPositionToBridgeOrLand(FVector& InOutWorldPos, float AgentRadiusUU, EWW3NavDomain Domain, bool& bOutOnBridge) const
{
    bOutOnBridge = false;
    if (Domain == EWW3NavDomain::Aircraft || !bGridBuilt) return true;

    const FVector2D P(InOutWorldPos.X, InOutWorldPos.Y);

    // 1. Check if inside or entering a bridge corridor -> keep ground units strictly inside guardrails!
    //    CRITICAL: NEVER clamp Naval vessels onto bridges — ships sail UNDER bridges on water!
    if (Domain != EWW3NavDomain::Naval)
    {
        for (const FWW3BridgeCorridor& B : Bridges)
        {
            float T = 0.f;
            const float Dist = PointToSegDist2D(P, B.StartXY, B.EndXY, &T);
            if (T > 0.04f && T < 0.96f && Dist <= B.HalfWidthUU + 260.f)
            {
                bOutOnBridge = true;
                const float MaxLat = FMath::Max(120.f, B.HalfWidthUU - AgentRadiusUU * 0.62f);
                if (Dist > MaxLat)
                {
                    const FVector2D OnAxis = FMath::Lerp(B.StartXY, B.EndXY, T);
                    const FVector2D OutDir = (P - OnAxis).GetSafeNormal();
                    const FVector2D Clamped = OnAxis + OutDir * MaxLat;
                    InOutWorldPos.X = Clamped.X;
                    InOutWorldPos.Y = Clamped.Y;
                }
                InOutWorldPos.Z = FMath::Max(InOutWorldPos.Z, B.DeckZ);
                return true;
            }
        }
    }

    // 2. Otherwise verify cell is passable; if pushed out of domain (ground into water / ship onto land), push gently back!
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

    const float FX = (WorldLoc.X - MinX) / CellSizeX - 0.5f;
    const float FY = (WorldLoc.Y - MinY) / CellSizeY - 0.5f;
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
