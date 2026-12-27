#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TownEconomySubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownOwnershipChanged, int32 /*TownId*/, int32 /*NewOwnerTeam*/, EWW3TownTier /*Tier*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownTierUpgraded, int32 /*TownId*/, int32 /*OwnerTeam*/, EWW3TownTier /*NewTier*/);

/**
 * 3-Tier Territorial Town-Development Economy Subsystem (North Star #4 + P1 Parity).
 * Canonical spec rates (loaded via UWW3SpecDatabase):
 *   Crossroads Outpost (bIsOutpost=true): +$6/s
 *   Town Tier 1 (Outpost tier):           +$15/s, 2200 UU supply, 1 garrison slot
 *   Town Tier 2 Logistics Hub:            +$26/s, 3400 UU supply, 2 garrison slots ($300, 15s)
 *   Town Tier 2 Forward Firebase:         +$20/s, 3000 UU supply, 2 garrison slots ($300, 15s)
 *   Town Tier 3 Regional Hub:             +$36/s, 4800 UU supply, 3 garrison slots ($600, 25s)
 * Cut-off towns pay 0.6x; contested towns pay $0/s; soft-cap upkeep reduces income by 0/5/10/14/18%.
 */
UCLASS()
class WW3RTSCORE_API UWW3TownEconomySubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float CaptureRadiusUU = 1150.f;
    static constexpr float CaptureRatePerSec = 0.14f; // ~7.1s uncontested capture
    static constexpr int32 UpgradeCostT1ToT2 = 300;
    static constexpr int32 UpgradeCostT2ToT3 = 600;
    static constexpr float UpgradeTimeT1ToT2 = 15.f;
    static constexpr float UpgradeTimeT2ToT3 = 25.f;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetTowns();

    /** Registers a physical territorial town sector (or crossroads outpost when bIsOutpost=true) at WorldLoc. Returns TownId. */
    int32 RegisterTown(const FString& DisplayName, const FVector& WorldLoc, int32 InitialOwnerTeam = -1,
                       EWW3TownTier InitialTier = EWW3TownTier::Outpost, AActor* TownActor = nullptr, bool bIsOutpost = false);

    /** Deterministic fixed-step update: advances capture progress, contested state, and active tier upgrades. */
    void TickTowns(float FixedDt, const TArray<TPair<int32, FVector>>& CapturingUnits);

    /** Attempts to start upgrading a team-owned town to the next tier (T1->T2 with ChosenFork, or T2->T3). Deducts InOutFunds on success. */
    bool TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds, FString& OutReason,
                             EWW3TownFork ChosenFork = EWW3TownFork::Logistics);

    /** Convenience overload without OutReason (same parameter order: TeamId, TownId, InOutFunds, ChosenFork). */
    bool TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds,
                             EWW3TownFork ChosenFork = EWW3TownFork::Logistics);

    /** Applies combat damage to an enemy town; at 0 HP razes tier down (T3->T2->T1->Neutral). */
    void DamageTown(int32 TownId, float Damage, int32 AttackerTeam);

    /** Marks whether a town is currently severed from HQ supply lines (updated by UWW3TerritorySubsystem). */
    void SetTownCutFromSupply(int32 TownId, bool bCut);

    /** Manually sets contested state for tests or external capture logic. */
    void SetTownContested(int32 TownId, bool bContested);

    /** Computes canonical territorial upkeep rate in basis points (0/500/1000/1400/1800 at 0/26/51/76/100 pop). */
    static int32 ComputeUpkeepRateBps(int32 PopUsed, const UObject* WorldContext = nullptr);

    /** Computes total territorial town income/sec for TeamId accounting for bIsOutpost, Fork, bCutFromSupply (0.6x), bContested (0.0x), and optional PopUsed upkeep. */
    float ComputeTeamTownIncomePerSec(int32 TeamId, int32 PopUsed = 0) const;

    /** Returns total territorial town income/sec for TeamId (before team TownIncomeMult and upkeep; delegates to ComputeTeamTownIncomePerSec(TeamId, 0)). */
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

    static void GetTierStats(EWW3TownTier Tier, float& OutIncome, float& OutSupplyRadius, float& OutMaxHP,
                             int32& OutGarrisonSlots, int32& OutDefenseLevel,
                             EWW3TownFork Fork = EWW3TownFork::None, bool bIsOutpost = false);
    static int32 GetNextUpgradeCost(EWW3TownTier CurrentTier);
    static float GetNextUpgradeTime(EWW3TownTier CurrentTier);

    FOnWW3TownOwnershipChanged OnTownOwnershipChanged;
    FOnWW3TownTierUpgraded OnTownTierUpgraded;

private:
    UPROPERTY() TArray<FWW3TownRecord> Towns;

    void ApplyTierStats(FWW3TownRecord& Town, bool bResetHealth);
    float ResolveTownBaseIncomePerSec(const FWW3TownRecord& Town) const;
    int32 ResolveNextUpgradeCost(EWW3TownTier CurrentTier) const;
    float ResolveNextUpgradeTime(EWW3TownTier CurrentTier) const;
};
