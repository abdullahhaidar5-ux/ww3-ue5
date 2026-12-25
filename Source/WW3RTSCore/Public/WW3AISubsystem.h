#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Spatial/FTactixInfluenceMap.h"
#include "Squad/FTactixFormation.h"
#include "WW3AISubsystem.generated.h"

/** Tactical Skirmish AI Subsystem built on Tactix::FTactixInfluenceMap & FTactixFormation:
 *  - Channels: 0 = Team0 Power, 1 = Team1 Power, 2 = Danger/Combat Heat, 3 = Objective Value
 *  - Computes flanking vectors, squad formations (Line/Wedge/Box), and threat-aware target selection
 *  - Fair Hard AI: smarter tactics, zero extra money cheats. */
UCLASS()
class WW3RTSCORE_API UWW3AISubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 GridDim = 64;
    static constexpr float WorldExtentUU = 36000.f; // -18000..+18000
    static constexpr float CellSizeUU = WorldExtentUU / GridDim;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ClearInfluence();
    void StampUnitPower(int32 TeamId, const FVector& WorldLoc, float Strength, float RadiusUU = 2400.f);
    void StampCombatHeat(const FVector& WorldLoc, float Heat = 1.0f, float RadiusUU = 2000.f);
    void DecayHeat(float Factor = 0.92f);

    /** Returns enemy threat level at a world position for a given friendly team. */
    float SampleEnemyThreat(int32 FriendlyTeam, const FVector& WorldLoc) const;

    /** Finds a low-threat flanking waypoint between StartLoc and TargetLoc using the Tactix InfluenceMap. */
    FVector ComputeFlankWaypoint(int32 FriendlyTeam, const FVector& StartLoc, const FVector& TargetLoc) const;

    /** Computes CoH3/Tactix formation world positions (Line, Wedge, Column, Box) for a group of units. */
    void ComputeFormationPositions(const FVector& Destination, const FVector& FacingDir, int32 UnitCount, float SpacingUU, bool bLineFormation, TArray<FVector>& OutPositions) const;

private:
    TUniquePtr<Tactix::FTactixInfluenceMap<4>> InfluenceMap;
};
