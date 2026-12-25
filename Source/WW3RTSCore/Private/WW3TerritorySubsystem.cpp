#include "WW3TerritorySubsystem.h"
#include "WW3RTSCoreModule.h"

void UWW3TerritorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetTerritory();
}

void UWW3TerritorySubsystem::Deinitialize()
{
    ResetTerritory();
    Super::Deinitialize();
}

void UWW3TerritorySubsystem::ResetTerritory()
{
    RoadNodes.Reset();
    Capturables.Reset();
    Craters.Reset();
    DynamicSupplyCircles.Reset();
    SuppliedNodesByTeam.Reset();
}

int32 UWW3TerritorySubsystem::AddRoadNode(const FVector& Location, bool bIsSource, int32 OwnerTeam)
{
    FWW3SupplyNode Node;
    Node.NodeId = RoadNodes.Num();
    Node.Location = Location;
    Node.bIsSupplySource = bIsSource;
    Node.OwnerTeam = OwnerTeam;
    return RoadNodes.Add(Node);
}

void UWW3TerritorySubsystem::ConnectRoadNodes(int32 NodeA, int32 NodeB)
{
    if (!RoadNodes.IsValidIndex(NodeA) || !RoadNodes.IsValidIndex(NodeB) || NodeA == NodeB) return;
    RoadNodes[NodeA].Neighbors.AddUnique(NodeB);
    RoadNodes[NodeB].Neighbors.AddUnique(NodeA);
}

void UWW3TerritorySubsystem::BuildSymmetricSkirmishRoads(const FVector& Team0Base, const FVector& Team1Base)
{
    RoadNodes.Reset();
    const FVector Mid = (Team0Base + Team1Base) * 0.5f;
    const FVector Dir = (Team1Base - Team0Base).GetSafeNormal2D();
    const FVector Right(-Dir.Y, Dir.X, 0.f);
    const float HalfSpan = FVector::Dist2D(Team0Base, Team1Base) * 0.5f;
    const float FlankOffset = FMath::Clamp(HalfSpan * 0.45f, 3500.f, 6500.f);

    // 3-lane symmetric road network (Center highway + North & South flanking roads)
    const int32 N0 = AddRoadNode(Team0Base, true, 0);
    const int32 N1 = AddRoadNode(Team1Base, true, 1);

    const int32 C0 = AddRoadNode(FMath::Lerp(Team0Base, Mid, 0.5f));
    const int32 CM = AddRoadNode(Mid);
    const int32 C1 = AddRoadNode(FMath::Lerp(Team1Base, Mid, 0.5f));

    const int32 NFlank0 = AddRoadNode(FMath::Lerp(Team0Base, Mid, 0.55f) + Right * FlankOffset);
    const int32 NFlankM = AddRoadNode(Mid + Right * FlankOffset);
    const int32 NFlank1 = AddRoadNode(FMath::Lerp(Team1Base, Mid, 0.55f) + Right * FlankOffset);

    const int32 SFlank0 = AddRoadNode(FMath::Lerp(Team0Base, Mid, 0.55f) - Right * FlankOffset);
    const int32 SFlankM = AddRoadNode(Mid - Right * FlankOffset);
    const int32 SFlank1 = AddRoadNode(FMath::Lerp(Team1Base, Mid, 0.55f) - Right * FlankOffset);

    // Center spine
    ConnectRoadNodes(N0, C0); ConnectRoadNodes(C0, CM); ConnectRoadNodes(CM, C1); ConnectRoadNodes(C1, N1);
    // North road
    ConnectRoadNodes(N0, NFlank0); ConnectRoadNodes(NFlank0, NFlankM); ConnectRoadNodes(NFlankM, NFlank1); ConnectRoadNodes(NFlank1, N1);
    // South road
    ConnectRoadNodes(N0, SFlank0); ConnectRoadNodes(SFlank0, SFlankM); ConnectRoadNodes(SFlankM, SFlank1); ConnectRoadNodes(SFlank1, N1);
    // Cross connectors
    ConnectRoadNodes(NFlankM, CM); ConnectRoadNodes(CM, SFlankM);
    ConnectRoadNodes(NFlank0, C0); ConnectRoadNodes(SFlank0, C0);
    ConnectRoadNodes(NFlank1, C1); ConnectRoadNodes(SFlank1, C1);

    RecomputeSupplyNetwork(2);
    UE_LOG(LogWW3Core, Log, TEXT("Territory: Built 3-lane symmetric supply network (%d road nodes)"), RoadNodes.Num());
}

void UWW3TerritorySubsystem::RegisterSupplySource(int32 TeamId, const FVector& Location, float RadiusUU)
{
    FSupplyCircle C;
    C.TeamId = TeamId;
    C.Center = Location;
    C.RadiusSq = FMath::Square(RadiusUU);
    DynamicSupplyCircles.Add(C);
}

void UWW3TerritorySubsystem::ClearDynamicSupplySources()
{
    DynamicSupplyCircles.Reset();
}

float UWW3TerritorySubsystem::PointToSegmentDist2D(const FVector& P, const FVector& A, const FVector& B)
{
    const FVector2D P2(P.X, P.Y), A2(A.X, A.Y), B2(B.X, B.Y);
    const FVector2D AB = B2 - A2;
    const float LenSq = AB.SizeSquared();
    if (LenSq < 1.f) return FVector2D::Distance(P2, A2);
    const float T = FMath::Clamp(FVector2D::DotProduct(P2 - A2, AB) / LenSq, 0.f, 1.f);
    return FVector2D::Distance(P2, A2 + AB * T);
}

bool UWW3TerritorySubsystem::IsEdgeCutByCrater(int32 NodeA, int32 NodeB) const
{
    if (!RoadNodes.IsValidIndex(NodeA) || !RoadNodes.IsValidIndex(NodeB)) return false;
    const FVector& A = RoadNodes[NodeA].Location;
    const FVector& B = RoadNodes[NodeB].Location;
    for (const FWW3Crater& Cr : Craters)
    {
        if (!Cr.bCutsSupply) continue;
        if (PointToSegmentDist2D(Cr.Location, A, B) <= (Cr.RadiusUU + 260.f))
        {
            return true;
        }
    }
    return false;
}

void UWW3TerritorySubsystem::RecomputeSupplyNetwork(int32 NumTeams)
{
    SuppliedNodesByTeam.Reset();
    const int32 N = RoadNodes.Num();
    if (N == 0) return;

    for (int32 TeamId = 0; TeamId < NumTeams; ++TeamId)
    {
        TArray<float> BestRem;
        BestRem.Init(-1.f, N);
        TArray<int32> Queue;

        // Seed from owned source nodes + dynamic supply circles close to road nodes
        for (int32 i = 0; i < N; ++i)
        {
            bool bSeed = (RoadNodes[i].bIsSupplySource && RoadNodes[i].OwnerTeam == TeamId);
            if (!bSeed)
            {
                for (const FSupplyCircle& C : DynamicSupplyCircles)
                {
                    if (C.TeamId == TeamId && FVector::DistSquared2D(C.Center, RoadNodes[i].Location) <= C.RadiusSq)
                    {
                        bSeed = true;
                        break;
                    }
                }
            }
            if (bSeed)
            {
                BestRem[i] = SupplyRoadReachUU;
                Queue.Add(i);
            }
        }

        // Dijkstra-style reach propagation (never through enemy base nodes or crater-cut edges)
        int32 Head = 0;
        while (Head < Queue.Num())
        {
            const int32 U = Queue[Head++];
            const float RemU = BestRem[U];
            if (RemU <= 0.f) continue;

            for (int32 V : RoadNodes[U].Neighbors)
            {
                if (!RoadNodes.IsValidIndex(V)) continue;
                if (RoadNodes[V].bIsSupplySource && RoadNodes[V].OwnerTeam >= 0 && RoadNodes[V].OwnerTeam != TeamId)
                {
                    continue;
                }
                if (IsEdgeCutByCrater(U, V))
                {
                    continue;
                }
                const float EdgeLen = FVector::Dist2D(RoadNodes[U].Location, RoadNodes[V].Location);
                const float RemV = RemU - EdgeLen;
                if (RemV > BestRem[V] && RemV >= 0.f)
                {
                    BestRem[V] = RemV;
                    Queue.Add(V);
                }
            }
        }

        TSet<int32>& TeamNodes = SuppliedNodesByTeam.FindOrAdd(TeamId);
        for (int32 i = 0; i < N; ++i)
        {
            if (BestRem[i] >= 0.f)
            {
                TeamNodes.Add(i);
            }
        }
    }
}

bool UWW3TerritorySubsystem::IsNodeSuppliedForTeam(int32 TeamId, int32 NodeId) const
{
    const TSet<int32>* Set = SuppliedNodesByTeam.Find(TeamId);
    return Set && Set->Contains(NodeId);
}

bool UWW3TerritorySubsystem::IsInSupplyArea(int32 TeamId, const FVector& WorldLocation) const
{
    // 1. Direct supply circles (buildings & supply trucks)
    for (const FSupplyCircle& C : DynamicSupplyCircles)
    {
        if (C.TeamId == TeamId && FVector::DistSquared2D(WorldLocation, C.Center) <= C.RadiusSq)
        {
            return true;
        }
    }

    // 2. Supplied road corridors
    const TSet<int32>* Nodes = SuppliedNodesByTeam.Find(TeamId);
    if (!Nodes || Nodes->Num() == 0) return false;

    for (int32 U : *Nodes)
    {
        if (!RoadNodes.IsValidIndex(U)) continue;
        if (FVector::DistSquared2D(WorldLocation, RoadNodes[U].Location) <= FMath::Square(RoadHalfWidthUU))
        {
            return true;
        }
        for (int32 V : RoadNodes[U].Neighbors)
        {
            if (V > U && Nodes->Contains(V) && !IsEdgeCutByCrater(U, V))
            {
                if (PointToSegmentDist2D(WorldLocation, RoadNodes[U].Location, RoadNodes[V].Location) <= RoadHalfWidthUU)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

bool UWW3TerritorySubsystem::IsNearFriendlyHospital(int32 TeamId, const FVector& WorldLocation) const
{
    const float R2 = FMath::Square(FieldHospitalRadiusUU);
    for (const FWW3CapturableRecord& R : Capturables)
    {
        if (R.Kind == EWW3CapturableKind::FieldHospital && !R.bDestroyed && R.OwnerTeam == TeamId)
        {
            if (FVector::DistSquared2D(WorldLocation, R.Location) <= R2)
            {
                return true;
            }
        }
    }
    return false;
}

void UWW3TerritorySubsystem::RegisterCrater(const FVector& Location, float RadiusUU)
{
    // Merge with nearby crater if overlapping
    for (FWW3Crater& Existing : Craters)
    {
        if (FVector::Dist2D(Existing.Location, Location) < RadiusUU * 0.65f)
        {
            Existing.RadiusUU = FMath::Max(Existing.RadiusUU, RadiusUU);
            Existing.RepairProgress = 0.f;
            RecomputeSupplyNetwork(2);
            return;
        }
    }
    FWW3Crater C;
    C.Location = Location;
    C.RadiusUU = RadiusUU;
    C.bCutsSupply = true;
    Craters.Add(C);
    if (Craters.Num() > 64) Craters.RemoveAt(0);
    RecomputeSupplyNetwork(2);
}

bool UWW3TerritorySubsystem::RepairCraterAt(const FVector& Location, float DeltaProgress)
{
    for (int32 i = 0; i < Craters.Num(); ++i)
    {
        if (FVector::Dist2D(Craters[i].Location, Location) <= Craters[i].RadiusUU + 450.f)
        {
            Craters[i].RepairProgress += DeltaProgress;
            if (Craters[i].RepairProgress >= 1.f)
            {
                Craters.RemoveAt(i);
                RecomputeSupplyNetwork(2);
                return true;
            }
            return false;
        }
    }
    return false;
}

const FWW3Crater* UWW3TerritorySubsystem::FindNearestCraterOnRoad(const FVector& FromLocation, float MaxDistUU) const
{
    const FWW3Crater* Best = nullptr;
    float BestD2 = FMath::Square(MaxDistUU);
    for (const FWW3Crater& Cr : Craters)
    {
        const float D2 = FVector::DistSquared2D(FromLocation, Cr.Location);
        if (D2 < BestD2)
        {
            BestD2 = D2;
            Best = &Cr;
        }
    }
    return Best;
}

int32 UWW3TerritorySubsystem::RegisterCapturable(EWW3CapturableKind Kind, const FVector& Location, AActor* SiteActor)
{
    FWW3CapturableRecord R;
    R.SiteId = Capturables.Num();
    R.Kind = Kind;
    R.Location = Location;
    R.OwnerTeam = -1;
    R.SiteActor = SiteActor;
    switch (Kind)
    {
        case EWW3CapturableKind::OilDerrick:    R.DisplayName = TEXT("Oil Derrick"); break;
        case EWW3CapturableKind::Quarry:        R.DisplayName = TEXT("Quarry"); break;
        case EWW3CapturableKind::Mine:          R.DisplayName = TEXT("Resource Mine"); break;
        case EWW3CapturableKind::PowerPlant:    R.DisplayName = TEXT("Power Plant"); break;
        case EWW3CapturableKind::FieldHospital: R.DisplayName = TEXT("Field Hospital"); break;
    }
    return Capturables.Add(R);
}

void UWW3TerritorySubsystem::TickCapturables(float DeltaSeconds, const TArray<TPair<int32, FVector>>& InfantryPositions)
{
    constexpr float CapRadiusSq = 1100.f * 1100.f;
    constexpr float CapRatePerSec = 0.14f; // ~7s capture

    for (FWW3CapturableRecord& R : Capturables)
    {
        if (R.bDestroyed) continue;

        int32 TeamCount[4] = {0, 0, 0, 0};
        for (const auto& Pair : InfantryPositions)
        {
            if (Pair.Key >= 0 && Pair.Key < 4 && FVector::DistSquared2D(Pair.Value, R.Location) <= CapRadiusSq)
            {
                TeamCount[Pair.Key]++;
            }
        }

        int32 PresentTeams = 0;
        int32 DominantTeam = -1;
        for (int32 t = 0; t < 4; ++t)
        {
            if (TeamCount[t] > 0)
            {
                PresentTeams++;
                DominantTeam = t;
            }
        }

        // Contested if 2+ teams present; advance capture if only 1 team present and not already owner
        if (PresentTeams == 1 && DominantTeam != R.OwnerTeam)
        {
            if (R.CapturingTeam != DominantTeam)
            {
                R.CapturingTeam = DominantTeam;
                R.CaptureProgress = FMath::Max(0.f, R.CaptureProgress - DeltaSeconds * 0.25f);
            }
            const float SpeedMult = FMath::Min(2.2f, 1.f + 0.25f * (TeamCount[DominantTeam] - 1));
            R.CaptureProgress += DeltaSeconds * CapRatePerSec * SpeedMult;
            if (R.CaptureProgress >= 1.f)
            {
                R.OwnerTeam = DominantTeam;
                R.CapturingTeam = -1;
                R.CaptureProgress = 0.f;
                UE_LOG(LogWW3Core, Log, TEXT("Territory: Team %d captured %s"), DominantTeam, *R.DisplayName);
            }
        }
        else if (PresentTeams == 0 && R.CaptureProgress > 0.f)
        {
            R.CaptureProgress = FMath::Max(0.f, R.CaptureProgress - DeltaSeconds * 0.08f);
            if (R.CaptureProgress <= 0.f) R.CapturingTeam = -1;
        }
    }
}

void UWW3TerritorySubsystem::ComputeCapturableEconomy(int32 TeamId, float& OutFundsPerSec, int32& OutBonusPower) const
{
    OutFundsPerSec = 0.f;
    OutBonusPower = 0;
    for (const FWW3CapturableRecord& R : Capturables)
    {
        if (R.bDestroyed || R.OwnerTeam != TeamId) continue;
        switch (R.Kind)
        {
            case EWW3CapturableKind::OilDerrick: OutFundsPerSec += 14.f; break;
            case EWW3CapturableKind::Quarry:     OutFundsPerSec += 14.f; break;
            case EWW3CapturableKind::Mine:       OutFundsPerSec += 18.f; break;
            case EWW3CapturableKind::PowerPlant: OutBonusPower += 25; break;
            default: break;
        }
    }
}

int32 UWW3TerritorySubsystem::CountCapturablesOwned(int32 TeamId) const
{
    int32 Count = 0;
    for (const FWW3CapturableRecord& R : Capturables)
    {
        if (!R.bDestroyed && R.OwnerTeam == TeamId) ++Count;
    }
    return Count;
}

const FWW3CapturableRecord* UWW3TerritorySubsystem::FindNearestUncapturedSite(int32 TeamId, const FVector& FromLocation) const
{
    const FWW3CapturableRecord* Best = nullptr;
    float BestD2 = TNumericLimits<float>::Max();
    for (const FWW3CapturableRecord& R : Capturables)
    {
        if (R.bDestroyed || R.OwnerTeam == TeamId) continue;
        const float D2 = FVector::DistSquared2D(FromLocation, R.Location);
        if (D2 < BestD2)
        {
            BestD2 = D2;
            Best = &R;
        }
    }
    return Best;
}
