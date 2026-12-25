#include "WW3PathfindingSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Algo/Reverse.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

namespace
{
    struct FAStarNode
    {
        int32 Cell = 0;
        float FScore = 0.f;
        bool operator<(const FAStarNode& Other) const { return FScore < Other.FScore; }
    };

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
    Cells.SetNumZeroed(GridW * GridH);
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
    B.HalfWidthUU = FMath::Max(220.f, HalfWidthUU);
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
                    C.Flags &= ~FLAG_WATER;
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
            RegisterBridgeCorridor(FVector2D(CX - 2350.f, BY), FVector2D(CX + 2350.f, BY), 520.f, 16.f);
        }
    }
    else
    {
        // Re-apply any pre-registered bridges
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
                        C.Flags &= ~FLAG_WATER;
                        C.Flags |= (FLAG_BRIDGE | FLAG_ROAD);
                        C.HeightZ = FMath::Max(C.HeightZ, B.DeckZ);
                        C.SlopeDeg = 0.f;
                    }
                }
            }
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
        return (C.Flags & FLAG_WATER) != 0 && (C.Flags & FLAG_BRIDGE) == 0 && (C.Flags & FLAG_BLOCKED) == 0;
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

    TArray<float> GScore;
    GScore.Init(TNumericLimits<float>::Max(), TotalCells);
    TArray<int32> CameFrom;
    CameFrom.Init(INDEX_NONE, TotalCells);
    TArray<uint8> Closed;
    Closed.Init(0, TotalCells);

    auto Heuristic = [GX, GY](int32 X, int32 Y) -> float
    {
        const float DX = static_cast<float>(FMath::Abs(X - GX));
        const float DY = static_cast<float>(FMath::Abs(Y - GY));
        // Octile distance scaled by minimum possible cell cost (0.58 on bridge) so heuristic stays admissible!
        return ((DX + DY) + (1.41421356f - 2.f) * FMath::Min(DX, DY)) * 0.58f;
    };

    TArray<FAStarNode> OpenHeap;
    OpenHeap.Reserve(512);
    GScore[StartIdx] = 0.f;
    OpenHeap.HeapPush(FAStarNode{ StartIdx, Heuristic(SX, SY) });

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

    while (!OpenHeap.IsEmpty() && Expansions < MaxExpansions)
    {
        FAStarNode Cur;
        OpenHeap.HeapPop(Cur, EAllowShrinking::No);
        if (Closed[Cur.Cell]) continue;
        Closed[Cur.Cell] = 1;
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

        const float CurG = GScore[Cur.Cell];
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
            if (Closed[NIdx]) continue;

            const float StepCost = DirCost[d] * GetCellTraversalCost(NX, NY, Domain, FriendlyTeamForThreat, bAvoidThreat);
            const float TentG = CurG + StepCost;
            if (TentG < GScore[NIdx])
            {
                GScore[NIdx] = TentG;
                CameFrom[NIdx] = Cur.Cell;
                OpenHeap.HeapPush(FAStarNode{ NIdx, TentG + Heuristic(NX, NY) });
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
    for (int32 C = EndIdx; C != INDEX_NONE && C != StartIdx; C = CameFrom[C])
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
    TArray<float> Dist;
    Dist.Init(TNumericLimits<float>::Max(), Total);

    const int32 GoalIdx = CellIdx(GoalGX, GoalGY);
    OutField.GoalCellIdx = GoalIdx;
    OutField.Domain = Domain;
    OutField.Generation = NavGeneration;
    OutField.LastUsedTime = FPlatformTime::Seconds();
    OutField.DirGrid.SetNumZeroed(Total);

    TArray<FAStarNode> Heap;
    Heap.Reserve(1024);
    Dist[GoalIdx] = 0.f;
    Heap.HeapPush(FAStarNode{ GoalIdx, 0.f });

    static constexpr int32 Dirs4[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };

    // Fast Dijkstra integration field from Goal outward
    while (!Heap.IsEmpty())
    {
        FAStarNode Cur;
        Heap.HeapPop(Cur, EAllowShrinking::No);
        if (Cur.FScore > Dist[Cur.Cell] + 1e-3f) continue;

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
            if (ND < Dist[NIdx])
            {
                Dist[NIdx] = ND;
                Heap.HeapPush(FAStarNode{ NIdx, ND });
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
            if (Idx == GoalIdx || Dist[Idx] >= 1e20f) continue;

            float BestD = Dist[Idx];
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
                const float ND = Dist[CellIdx(NX, NY)];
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

    // Predictive RVO / Time-To-Collision Steering + Mass-Weighted Hard Separation
    FVector2D AvoidForce = FVector2D::ZeroVector;
    constexpr float HorizonSec = 1.35f;

    for (const FWW3NavAgentState& N : Neighbors)
    {
        const FVector2D RelPos = N.Pos - Self.Pos;
        const float CombR = Self.RadiusUU + N.RadiusUU;
        const float SafeR = CombR * (N.bIsBuilding ? 1.08f : 1.04f);
        const float DistSq = RelPos.SizeSquared();

        // 1. Hard non-penetration solver (ZERO overlapping tanks or clipping through buildings!)
        if (DistSq < SafeR * SafeR)
        {
            const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
            const FVector2D PushDir = (Dist > 1.5f) ? (-RelPos / Dist) : FVector2D(1.f, 0.f);
            const float Overlap = SafeR - Dist;
            // Mass ratio: buildings are immovable (1.0 push on self), heavier tanks push lighter units more!
            const float MyShare = N.bIsBuilding ? 1.0f : FMath::Clamp(N.MassTons / FMath::Max(0.5f, Self.MassTons + N.MassTons), 0.22f, 0.85f);
            OutHardPush += PushDir * (Overlap * MyShare * 0.72f);

            // Also apply lateral slide tangent so two units in a bridge lane slide past each other cleanly!
            const FVector2D RightTang(-PushDir.Y, PushDir.X);
            AvoidForce += (PushDir * 1.15f + RightTang * 0.55f) * MaxSpeedUU;
            continue;
        }

        // 2. Predictive Velocity Obstacle (looks 1.35s ahead to steer smoothly around oncoming columns!)
        const float LookR = SafeR + MaxSpeedUU * HorizonSec;
        if (DistSq > LookR * LookR) continue;

        const FVector2D RelVel = PreferredVel - N.Vel;
        const float RelSpeedSq = RelVel.SizeSquared();
        if (RelSpeedSq < 25.f) continue;

        const float TClosest = FMath::Clamp(FVector2D::DotProduct(RelPos, RelVel) / RelSpeedSq, 0.f, HorizonSec);
        const FVector2D FutureDelta = RelPos - RelVel * TClosest;
        const float FutureDistSq = FutureDelta.SizeSquared();
        const float PredictR = SafeR * 1.18f;

        if (FutureDistSq < PredictR * PredictR)
        {
            const float FutureDist = FMath::Max(1.f, FMath::Sqrt(FutureDistSq));
            const float Urgency = (1.f - TClosest / HorizonSec) * ((PredictR - FutureDist) / PredictR);
            FVector2D EvadeDir = -FutureDelta / FutureDist;
            // Enforce consistent right-hand passing rule to prevent symmetrical head-on deadlocks!
            const FVector2D Fwd = PreferredVel.GetSafeNormal();
            const FVector2D Right(-Fwd.Y, Fwd.X);
            if (FVector2D::DotProduct(EvadeDir, Right) < -0.15f && !N.bIsBuilding)
            {
                EvadeDir = (EvadeDir + Right * 0.85f).GetSafeNormal();
            }
            const float Weight = N.bIsBuilding ? 1.6f : 1.15f;
            AvoidForce += EvadeDir * (MaxSpeedUU * Urgency * Weight);
        }
    }

    FVector2D ResultVel = PreferredVel + AvoidForce;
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

    // 1. Check if inside or entering a bridge corridor -> keep strictly inside concrete guardrails!
    for (const FWW3BridgeCorridor& B : Bridges)
    {
        float T = 0.f;
        const float Dist = PointToSegDist2D(P, B.StartXY, B.EndXY, &T);
        if (T > 0.04f && T < 0.96f && Dist <= B.HalfWidthUU + 260.f)
        {
            bOutOnBridge = true;
            const float MaxLat = FMath::Max(80.f, B.HalfWidthUU - AgentRadiusUU * 0.78f);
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

    // 2. Otherwise verify cell is passable; if a ground unit was pushed into water, push gently back to shore!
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
