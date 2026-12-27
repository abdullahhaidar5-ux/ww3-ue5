#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TechAndPerkSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3TechTierUnlocked, int32 /*TeamId*/, int32 /*NewTechTier*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3CommanderPerkUnlocked, int32 /*TeamId*/, EWW3CommanderPerkId /*PerkId*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3GeneralPowerUpgraded, int32 /*TeamId*/, FName /*PowerKey*/, int32 /*NewLevel*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3BlocUpgradeUnlocked, int32 /*TeamId*/, FName /*UpgradeId*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnWW3MomentumSurgeStarted, int32 /*TeamId*/);

/** Per-team tech ladder, asym forks, bloc upgrades, 9 General Powers, War Momentum, and commander perk state. */
USTRUCT()
struct WW3RTSCORE_API FWW3TeamTechState
{
    GENERATED_BODY()

    int32 TechTier = 1; // Sequential: 1 -> 2 (HeavyGround or AirFire fork) -> 3 (Total War)
    bool bTechHeavyGround = false;
    bool bTechAirFire = false;
    int32 GeneralPoints = 1;
    int32 GeneralXP = 0;
    int32 GeneralRank = 1;
    uint8 BlocIndex = 0; // 0=RES, 1=WST, 2=EUR, 3=IND, 4=MEC
    TArray<FName> ResearchedUpgradeKeys;
    TArray<FString> ResearchedUpgradeDescs;
    TArray<FName> ResearchedBlocUpgrades;
    TMap<FName, int32> GeneralPowerLevels;
    TArray<EWW3CommanderPerkId> UnlockedPerks;
    TMap<EWW3CommanderPerkId, float> PerkCooldowns;
    float Momentum = 0.f;
    float MomentumSurgeTimer = 0.f;
    FWW3TeamModifiers CachedMods;
    bool bModsDirty = true;
};

/**
 * Authoritative P2 Tech Ladder, 20 Bloc Upgrades, 9 General's Powers, War Momentum, and Commander Perks Subsystem.
 * - 9-rank General XP table [0, 2500, 7000, 14000, 24000, 38000, 56000, 80000, 110000]
 * - 5 asymmetric blocs (0=RES, 1=WST, 2=EUR, 3=IND, 4=MEC)
 * - Tech Fork T2 ($1200 first / $1400 second) -> Total War T3 ($2400)
 * - 20 Bloc Upgrades (4 per bloc x 5 blocs: T2 $900, T3 $1400)
 * - 9 General's Powers (L1..L3 GP scaling, effect [1.0/1.4/1.8], cooldown [1.0/0.8/0.6])
 * - War Momentum (0..100 -> 20s surge: 1.12x dmg, 0.89x ROF cooldown)
 */
UCLASS()
class WW3RTSCORE_API UWW3TechAndPerkSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 TechTier2Cost = 1200;
    static constexpr int32 TechTier2SecondForkCost = 1400;
    static constexpr int32 TechTier3Cost = 2400;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetAllTeams(int32 NumTeams = 2);
    void ConfigureTeamBloc(int32 TeamId, uint8 BlocIndex);
    uint8 GetTeamBlocIndex(int32 TeamId) const;

    /** Deterministic tick for legacy commander perk cooldowns. */
    void TickCooldowns(float FixedDt);

    /** Asym Tech Fork unlock ($1200 first fork, $1400 second fork; grants +10% Tank/APC HP or +10% Air/Arty/Drone range; advances TechTier >= 2). */
    bool TryUnlockTechFork(int32 TeamId, bool bAirFire, float& InOutFunds, FString& OutReason);

    /** Strict sequential tech unlock (Tier 2 acts as Heavy Ground fork alias for legacy callers; Tier 3 Total War costs $2400 and requires a T2 fork). */
    bool CanUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount, float CurrentFunds, FString& OutReason) const;
    bool TryUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount, float& InOutFunds, FString& OutReason);

    int32 GetTeamTechTier(int32 TeamId) const;
    bool HasTechHeavyGround(int32 TeamId) const;
    bool HasTechAirFire(int32 TeamId) const;
    int32 GetNextTechForkCost(int32 TeamId) const;
    bool IsEntityTechUnlocked(int32 TeamId, int32 RequiredTechTier) const;

    /** 20 Asymmetric Bloc Upgrades (4 per bloc x 5 blocs; T2=$900, T3=$1400). */
    TArray<FWW3BlocUpgradeSpec> GetBlocUpgradesForBloc(uint8 BlocIndex) const;
    const FWW3BlocUpgradeSpec* FindBlocUpgradeSpec(FName UpgradeId) const;
    bool HasBlocUpgrade(int32 TeamId, FName UpgradeId) const;
    bool TryUnlockBlocUpgrade(int32 TeamId, FName UpgradeId, float& InOutFunds, FString& OutReason);

    /** Registers a faction upgrade and recomputes differentiated stat modifiers from its key + description. */
    bool RecordResearchedUpgrade(int32 TeamId, FName UpgradeKey, const FString& UpgradeDescription);

    /** Awards General XP against the 9-rank ladder and grants GeneralPoints on rank-up (returns newly granted GP). */
    int32 AwardGeneralXP(int32 TeamId, int32 DeltaXP);
    int32 GetGeneralXP(int32 TeamId) const;
    int32 GetGeneralPoints(int32 TeamId) const;
    int32 GetGeneralRank(int32 TeamId) const;
    int32 GetNextRankXPThreshold(int32 TeamId) const;

    /** 9 General's Powers GP unlock/leveling (bounty, recon, repair, para, barrage, mil, smug, bb, nat; L1..L3). */
    bool TryUpgradeGeneralPower(int32 TeamId, FName PowerKey, FString& OutReason);
    int32 GetGeneralPowerLevel(int32 TeamId, FName PowerKey) const;
    int32 GetGeneralPowerUpgradeCost(int32 TeamId, FName PowerKey) const;
    float GetGeneralPowerCooldownScale(int32 TeamId, FName PowerKey) const;
    float GetGeneralPowerEffectScale(int32 TeamId, FName PowerKey) const;
    bool IsPowerAvailableAfterLull(FName PowerKey, float MatchElapsedSec) const;

    /** War Momentum (0..100 -> resets to 0 and triggers 20s surge with 1.12x dmg & 0.89x ROF cooldown). */
    bool AddMomentum(int32 TeamId, float Delta);
    void TickMomentum(int32 TeamId, float Dt);
    float GetMomentum(int32 TeamId) const;
    float GetMomentumSurgeRemaining(int32 TeamId) const;
    bool IsMomentumSurgeActive(int32 TeamId) const;

    /** Asymmetric commander perk catalog & unlocks (spends GeneralPoints). */
    const TArray<FWW3CommanderPerkDef>& GetPerkCatalog() const { return PerkCatalog; }
    const FWW3CommanderPerkDef* FindPerkDef(EWW3CommanderPerkId PerkId) const;
    TArray<FWW3CommanderPerkDef> GetAvailablePerksForTeam(int32 TeamId) const;

    bool HasPerk(int32 TeamId, EWW3CommanderPerkId PerkId) const;
    bool TryUnlockPerk(int32 TeamId, EWW3CommanderPerkId PerkId, FString& OutReason);
    bool CanActivatePerk(int32 TeamId, EWW3CommanderPerkId PerkId, float CurrentFunds, FString& OutReason) const;
    bool ConsumePerkActivation(int32 TeamId, EWW3CommanderPerkId PerkId, float& InOutFunds, FString& OutReason);
    float GetPerkCooldownRemaining(int32 TeamId, EWW3CommanderPerkId PerkId) const;

    /** Returns differentiated, cached team modifiers (forks, bloc upgrades, perks, Total War, War Momentum). */
    const FWW3TeamModifiers& GetTeamModifiers(int32 TeamId);

    /** Computes deterministic FNV-1a checksum contribution for lockstep parity. */
    uint64 ComputeChecksum(uint64 RunningHash) const;

    FOnWW3TechTierUnlocked OnTechTierUnlocked;
    FOnWW3CommanderPerkUnlocked OnCommanderPerkUnlocked;
    FOnWW3GeneralPowerUpgraded OnGeneralPowerUpgraded;
    FOnWW3BlocUpgradeUnlocked OnBlocUpgradeUnlocked;
    FOnWW3MomentumSurgeStarted OnMomentumSurgeStarted;

private:
    TArray<FWW3CommanderPerkDef> PerkCatalog;
    TArray<FWW3TeamTechState> TeamStates;
    FWW3TeamModifiers DefaultMods;

    void BuildPerkCatalog();
    void EnsureTeamIndex(int32 TeamId);
    void RecomputeTeamModifiers(FWW3TeamTechState& State) const;
    static void ApplyBlocUpgradeEffect(FWW3TeamModifiers& Mods, FName UpgradeId);
    static void ApplyParsedUpgradeEffect(FWW3TeamModifiers& Mods, FName UpgradeKey, const FString& LowerDesc);
};
