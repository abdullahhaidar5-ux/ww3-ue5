#include "WW3AISubsystem.h"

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
    const Tactix::FTactixVec3 LeaderPos(Destination.X, Destination.Y, Destination.Z);
    const Tactix::FTactixVec3 LeaderFwd(Fwd.X, Fwd.Y, 0.f);

    Tactix::FTactixFormation<64> Form;
    const Tactix::ETactixFormationKind Kind = bLineFormation
        ? Tactix::ETactixFormationKind::Line
        : (UnitCount <= 5 ? Tactix::ETactixFormationKind::Wedge : Tactix::ETactixFormationKind::Box);

    const float EffectiveSpacing = FMath::Max(SpacingUU, 160.f);
    const uint32 ClampedCount = static_cast<uint32>(FMath::Min(UnitCount, 64));
    Form.Build(Kind, ClampedCount, EffectiveSpacing);

    // Measure exact backward depth of one 64-unit formation block so additional ranks (>64)
    // tile cleanly behind the formation instead of stacking onto identical coordinates!
    float MinLocalX = 0.f;
    for (uint32 k = 0; k < ClampedCount; ++k)
    {
        MinLocalX = FMath::Min(MinLocalX, Form.GetSlot(k).LocalOffset.X);
    }
    const float BlockDepthUU = (-MinLocalX) + EffectiveSpacing;

    OutPositions.Reserve(UnitCount);
    const int32 BlockSize = static_cast<int32>(ClampedCount);
    for (int32 i = 0; i < UnitCount; ++i)
    {
        const int32 RankBlock = i / BlockSize;
        const uint32 SlotIdx = static_cast<uint32>(i % BlockSize);
        const float BackOffsetUU = static_cast<float>(RankBlock) * BlockDepthUU;
        const Tactix::FTactixVec3 BlockLeaderPos(
            LeaderPos.X - LeaderFwd.X * BackOffsetUU,
            LeaderPos.Y - LeaderFwd.Y * BackOffsetUU,
            LeaderPos.Z);
        const Tactix::FTactixVec3 W = Form.GetSlotWorldPosition(SlotIdx, BlockLeaderPos, LeaderFwd);
        OutPositions.Add(FVector(W.X, W.Y, Destination.Z));
    }
}
