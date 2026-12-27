#include "WW3AISubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "Engine/World.h"

void UWW3AISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    const Tactix::FTactixVec2 Origin(-WorldExtentUU * 0.5f, -WorldExtentUU * 0.5f);
    InfluenceMap = MakeUnique<Tactix::FTactixInfluenceMap<4>>(GridDim, GridDim, CellSizeUU, Origin);
}

void UWW3AISubsystem::Deinitialize()
{
    InfluenceMap.Reset();
    Super::Deinitialize();
}

void UWW3AISubsystem::ClearInfluence()
{
    if (!InfluenceMap) return;
    InfluenceMap->Clear(0);
    InfluenceMap->Clear(1);
    InfluenceMap->Clear(3);
}

void UWW3AISubsystem::StampUnitPower(int32 TeamId, const FVector& WorldLoc, float Strength, float RadiusUU)
{
    if (!InfluenceMap) return;
    const std::size_t Ch = (TeamId == 0) ? 0 : 1;
    InfluenceMap->Stamp(Ch, Tactix::FTactixVec2(WorldLoc.X, WorldLoc.Y), RadiusUU, Strength);
}

void UWW3AISubsystem::StampCombatHeat(const FVector& WorldLoc, float Heat, float RadiusUU)
{
    if (!InfluenceMap) return;
    InfluenceMap->Stamp(2, Tactix::FTactixVec2(WorldLoc.X, WorldLoc.Y), RadiusUU, Heat);
}

void UWW3AISubsystem::DecayHeat(float Factor)
{
    if (!InfluenceMap) return;
    InfluenceMap->Decay(2, FMath::Clamp(1.0f - Factor, 0.0f, 1.0f));
}

float UWW3AISubsystem::SampleEnemyThreat(int32 FriendlyTeam, const FVector& WorldLoc) const
{
    if (!InfluenceMap) return 0.f;
    const std::size_t EnemyCh = (FriendlyTeam == 0) ? 1 : 0;
    return InfluenceMap->SampleBilinear(EnemyCh, Tactix::FTactixVec2(WorldLoc.X, WorldLoc.Y));
}

FVector UWW3AISubsystem::ComputeFlankWaypoint(int32 FriendlyTeam, const FVector& StartLoc, const FVector& TargetLoc) const
{
    const FVector Mid = (StartLoc + TargetLoc) * 0.5f;
    const FVector Dir = (TargetLoc - StartLoc).GetSafeNormal2D();
    const FVector Right(-Dir.Y, Dir.X, 0.f);
    const float FlankDist = FMath::Clamp(FVector::Dist2D(StartLoc, TargetLoc) * 0.32f, 1800.f, 5200.f);

    const FVector CandCenter = Mid;
    const FVector CandLeft   = Mid - Right * FlankDist;
    const FVector CandRight  = Mid + Right * FlankDist;

    const float TCenter = SampleEnemyThreat(FriendlyTeam, CandCenter);
    const float TLeft   = SampleEnemyThreat(FriendlyTeam, CandLeft);
    const float TRight  = SampleEnemyThreat(FriendlyTeam, CandRight);

    if (TLeft <= TRight && TLeft < TCenter * 0.85f)  return CandLeft;
    if (TRight < TLeft  && TRight < TCenter * 0.85f) return CandRight;
    return CandCenter;
}

void UWW3AISubsystem::ComputeFormationPositions(const FVector& Destination, const FVector& FacingDir, int32 UnitCount, float SpacingUU, bool bLineFormation, TArray<FVector>& OutPositions) const
{
    OutPositions.Reset();
    if (UnitCount <= 0) return;

    const FVector Fwd = FacingDir.IsNearlyZero() ? FVector::ForwardVector : FacingDir.GetSafeNormal2D();
    const FVector Right(-Fwd.Y, Fwd.X, 0.f);
    const float EffectiveSpacing = FMath::Max(SpacingUU, 160.f);

    const UWW3PathfindingSubsystem* PathSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bGridReady = (PathSys && PathSys->IsGridBuilt());

    FVector SafeDest = Destination;
    if (bGridReady)
    {
        SafeDest = PathSys->ClampToNearestTraversable(Destination, EWW3NavDomain::GroundVehicle, 20);
        SafeDest.Z = PathSys->SampleTerrainHeightZ(SafeDest, true);
    }

    // Build aspect-balanced tactical formation slots (replacing awkward 2-wide Box snake!)
    TArray<FVector> RawSlots;
    RawSlots.Reserve(UnitCount);

    if (UnitCount == 1)
    {
        RawSlots.Add(SafeDest);
    }
    else if (bLineFormation)
    {
        const int32 MaxLineCols = 12;
        const int32 Cols = FMath::Min(UnitCount, MaxLineCols);
        for (int32 i = 0; i < UnitCount; ++i)
        {
            const int32 Row = i / Cols;
            const int32 Col = i % Cols;
            const int32 RowCols = FMath::Min(Cols, UnitCount - Row * Cols);
            const float Lat = (static_cast<float>(Col) - static_cast<float>(RowCols - 1) * 0.5f) * EffectiveSpacing;
            const float Depth = -static_cast<float>(Row) * EffectiveSpacing;
            RawSlots.Add(SafeDest + Right * Lat + Fwd * Depth);
        }
    }
    else if (UnitCount <= 5)
    {
        // Clean centered tactical wedge / chevron for small squads
        static constexpr float WedgeLat[5]   = { 0.f, -0.95f,  0.95f, -1.90f,  1.90f };
        static constexpr float WedgeDepth[5] = { 0.55f, -0.25f, -0.25f, -1.05f, -1.05f };
        for (int32 i = 0; i < UnitCount; ++i)
        {
            RawSlots.Add(SafeDest + Right * (WedgeLat[i] * EffectiveSpacing) + Fwd * (WedgeDepth[i] * EffectiveSpacing));
        }
    }
    else
    {
        // Aspect-balanced tactical ranks: wider frontline (~1.6:1), centered rows, trailing cleanly behind click anchor
        const int32 Cols = FMath::Clamp(FMath::CeilToInt(FMath::Sqrt(static_cast<float>(UnitCount) * 1.6f)), 3, 10);
        const int32 Rows = (UnitCount + Cols - 1) / Cols;
        for (int32 i = 0; i < UnitCount; ++i)
        {
            const int32 Row = i / Cols;
            const int32 Col = i % Cols;
            const int32 RowCols = FMath::Min(Cols, UnitCount - Row * Cols);
            const float Lat = (static_cast<float>(Col) - static_cast<float>(RowCols - 1) * 0.5f) * EffectiveSpacing;
            const float Depth = -(static_cast<float>(Row) - static_cast<float>(Rows - 1) * 0.35f) * EffectiveSpacing;
            RawSlots.Add(SafeDest + Right * Lat + Fwd * Depth);
        }
    }

    OutPositions.Reserve(UnitCount);
    if (!bGridReady)
    {
        for (FVector Slot : RawSlots)
        {
            Slot.Z = Destination.Z;
            OutPositions.Add(Slot);
        }
        return;
    }

    // Validate every slot against NavGrid clearance & SafeDest's reachability island, spiral-searching outward/backward on collision
    const float ProbeRadiusUU = FMath::Clamp(EffectiveSpacing * 0.36f, 90.f, 220.f);
    const float MinSepSq = FMath::Square(EffectiveSpacing * 0.62f);

    auto OverlapsAssigned = [&OutPositions, MinSepSq](const FVector& Cand) -> bool
    {
        for (const FVector& Existing : OutPositions)
        {
            if (static_cast<float>(FVector::DistSquared2D(Cand, Existing)) < MinSepSq)
            {
                return true;
            }
        }
        return false;
    };

    // Outward/backward biased spiral directions (rearward & lateral first so obstructed slots step back, never into enemy fire)
    const FVector SearchDirs[8] = {
        -Fwd,
        (-Fwd + Right).GetSafeNormal2D(),
        (-Fwd - Right).GetSafeNormal2D(),
        Right,
        -Right,
        (Fwd + Right).GetSafeNormal2D(),
        (Fwd - Right).GetSafeNormal2D(),
        Fwd
    };

    for (const FVector& Raw : RawSlots)
    {
        FVector Accepted = PathSys->ClampToNearestTraversableForStart(SafeDest, Raw, EWW3NavDomain::GroundVehicle, ProbeRadiusUU);
        const bool bRawClean = (static_cast<float>(FVector::DistSquared2D(Accepted, Raw)) < FMath::Square(95.f)) && !OverlapsAssigned(Accepted);

        if (!bRawClean)
        {
            bool bFoundSpiral = false;
            const float RingStep = EffectiveSpacing * 0.58f;
            for (int32 Ring = 1; Ring <= 8 && !bFoundSpiral; ++Ring)
            {
                const float R = RingStep * static_cast<float>(Ring);
                for (int32 d = 0; d < 8; ++d)
                {
                    const FVector Probe = Raw + SearchDirs[d] * R;
                    const FVector Clamped = PathSys->ClampToNearestTraversableForStart(SafeDest, Probe, EWW3NavDomain::GroundVehicle, ProbeRadiusUU);
                    if (PathSys->IsTraversable(Clamped, EWW3NavDomain::GroundVehicle) && !OverlapsAssigned(Clamped))
                    {
                        Accepted = Clamped;
                        bFoundSpiral = true;
                        break;
                    }
                }
            }
        }

        Accepted.Z = PathSys->SampleTerrainHeightZ(Accepted, true);
        OutPositions.Add(Accepted);
    }
}
