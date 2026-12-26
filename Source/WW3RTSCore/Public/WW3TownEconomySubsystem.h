#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TownEconomySubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownOwnershipChanged, int32 /*TownId*/, int32 /*NewOwnerTeam*/, EWW3TownTier /*Tier*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownTierUpgraded, int32 /*TownId*/, int32 /*OwnerTeam*/, EWW3TownTier /*NewTier*/);

/**
 * 3-Tier Territorial Town-Development Economy Subsystem (North Star #4).
 * Replaces legacy passive harvester/invisible-clicker trickle with physical symmetric territorial towns:
 *   Tier 1 Outpost ($16/s, 2200 UU supply) -> Tier 2 Logistics Town ($30/s, 3400 UU supply, unlocks Tech T2)
 *   -> Tier 3 Regional Hub ($48/s, 4800 UU supply, unlocks Tech T3).
 */
UCLASS()
class WW3RTSCORE_API UWW3TownEconomySubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float CaptureRadiusUU = 1150.f;
    static constexpr float CaptureRatePerSec = 0.14f; // ~7.1s uncontested capture
    static constexpr int32 UpgradeCostT1ToT2 = 900;
    static constexpr int32 UpgradeCostT2ToT3 = 1600;
    static constexpr float UpgradeTimeT1ToT2 = 18.f;
    static constexpr float UpgradeTimeT2ToT3 = 26.f;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetTowns();

    /** Registers a physical territorial town sector at WorldLoc. Returns TownId. */
    int32 RegisterTown(const FString& DisplayName, const FVector& WorldLoc, int32 InitialOwnerTeam = -1,
                       EWW3TownTier InitialTier = EWW3TownTier::Outpost, AActor* TownActor = nullptr);

    /** Deterministic fixed-step update: advances capture progress from unit positions + active tier upgrades. */
    void TickTowns(float FixedDt, const TArray<TPair<int32, FVector>>& CapturingUnits);

    /** Attempts to start upgrading a team-owned town to the next tier (T1->T2 or T2->T3). Deducts InOutFunds on success. */
    bool TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds, FString& OutReason);

    /** Applies combat damage to an enemy town; at 0 HP razes tier down (T3->T2->T1->Neutral). */
    void DamageTown(int32 TownId, float Damage, int32 AttackerTeam);

    /** Returns total territorial town income/sec for TeamId (before team TownIncomeMult). */
    float GetTeamTownIncomePerSec(int32 TeamId) const;

    /** Returns number of non-razed towns owned by TeamId. */
    int32 GetTeamTownCount(int32 TeamId) const;

    /** Returns count of towns owned by TeamId at or above MinTier. */
    int32 GetTeamTownCountAtOrAboveTier(int32 TeamId, EWW3TownTier MinTier) const;

    /** Returns highest town tier owned by TeamId (None if 0 towns). */
    EWW3TownTier GetTeamHighestTownTier(int32 TeamId) const;

    /** Finds the town closest to WorldLoc within MaxDistUU (returns INDEX_NONE if none). */
    int32 FindTownNear(const FVector& WorldLoc, float MaxDistUU = 1100.f) const;

    /** Returns read-only view of all towns for supply grid, minimap, and HUD rendering. */
    const TArray<FWW3TownRecord>& GetTowns() const { return Towns; }
    const FWW3TownRecord* GetTown(int32 TownId) const;

    /** Computes deterministic FNV-1a checksum contribution for lockstep parity. */
    uint64 ComputeChecksum(uint64 RunningHash) const;

    static void GetTierStats(EWW3TownTier Tier, float& OutIncome, float& OutSupplyRadius, float& OutMaxHP, int32& OutGarrisonSlots, int32& OutDefenseLevel);
    static int32 GetNextUpgradeCost(EWW3TownTier CurrentTier);
    static float GetNextUpgradeTime(EWW3TownTier CurrentTier);

    FOnWW3TownOwnershipChanged OnTownOwnershipChanged;
    FOnWW3TownTierUpgraded OnTownTierUpgraded;

private:
    UPROPERTY() TArray<FWW3TownRecord> Towns;

    void ApplyTierStats(FWW3TownRecord& Town, bool bResetHealth);
};
