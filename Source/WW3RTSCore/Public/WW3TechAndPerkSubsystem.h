#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3TechAndPerkSubsystem.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3TechTierUnlocked, int32 /*TeamId*/, int32 /*NewTechTier*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3CommanderPerkUnlocked, int32 /*TeamId*/, EWW3CommanderPerkId /*PerkId*/);

/** Per-team tech ladder, researched upgrades, and asymmetric commander perk state. */
USTRUCT()
struct FWW3TeamTechState
{
    GENERATED_BODY()

    int32 TechTier = 1; // Strict sequential: 1 -> 2 -> 3
    int32 GeneralPoints = 1;
    int32 GeneralXP = 0;
    int32 GeneralRank = 1;
    uint8 BlocIndex = 0; // 0=Axis, 1=West, 2=Eurasian, 3=IndoPacific
    TArray<FName> ResearchedUpgradeKeys;
    TArray<FString> ResearchedUpgradeDescs;
    TArray<EWW3CommanderPerkId> UnlockedPerks;
    TMap<EWW3CommanderPerkId, float> PerkCooldowns;
    FWW3TeamModifiers CachedMods;
    bool bModsDirty = true;
};

/**
 * Authoritative 3-Step Tech Tree & Asymmetric Commander Perks Subsystem (North Star #4).
 * Enforces sequential Tier 1 -> Tier 2 -> Tier 3 progression, computes real differentiated
 * per-upgrade modifiers (zero identical +10%/+8% clones), and tracks GeneralPoints + 12 asymmetric perks.
 */
UCLASS()
class WW3RTSCORE_API UWW3TechAndPerkSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 TechTier2Cost = 1100;
    static constexpr int32 TechTier3Cost = 2000;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetAllTeams(int32 NumTeams = 2);
    void ConfigureTeamBloc(int32 TeamId, uint8 BlocIndex);

    /** Deterministic tick for perk cooldowns. */
    void TickCooldowns(float FixedDt);

    /** Strict sequential tech unlock (Tier 2 requires Tier 1 + [WarFactory OR >=1 Tier 2 Town]; Tier 3 requires Tier 2 + [Airfield OR >=1 Tier 3 Town]). */
    bool CanUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount, float CurrentFunds, FString& OutReason) const;
    bool TryUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount, float& InOutFunds, FString& OutReason);

    int32 GetTeamTechTier(int32 TeamId) const;
    bool IsEntityTechUnlocked(int32 TeamId, int32 RequiredTechTier) const;

    /** Registers a faction upgrade and recomputes differentiated stat modifiers from its key + description. */
    bool RecordResearchedUpgrade(int32 TeamId, FName UpgradeKey, const FString& UpgradeDescription);

    /** Awards General XP and grants GeneralPoints on rank-up (returns newly granted GP). */
    int32 AwardGeneralXP(int32 TeamId, int32 DeltaXP);
    int32 GetGeneralPoints(int32 TeamId) const;
    int32 GetGeneralRank(int32 TeamId) const;

    /** Asymmetric commander perk catalog & unlocks (spends GeneralPoints). */
    const TArray<FWW3CommanderPerkDef>& GetPerkCatalog() const { return PerkCatalog; }
    const FWW3CommanderPerkDef* FindPerkDef(EWW3CommanderPerkId PerkId) const;
    TArray<FWW3CommanderPerkDef> GetAvailablePerksForTeam(int32 TeamId) const;

    bool HasPerk(int32 TeamId, EWW3CommanderPerkId PerkId) const;
    bool TryUnlockPerk(int32 TeamId, EWW3CommanderPerkId PerkId, FString& OutReason);
    bool CanActivatePerk(int32 TeamId, EWW3CommanderPerkId PerkId, float CurrentFunds, FString& OutReason) const;
    bool ConsumePerkActivation(int32 TeamId, EWW3CommanderPerkId PerkId, float& InOutFunds, FString& OutReason);
    float GetPerkCooldownRemaining(int32 TeamId, EWW3CommanderPerkId PerkId) const;

    /** Returns differentiated, cached team modifiers (infantry/vehicle/air/range/speed/pen/bounty/town bonuses). */
    const FWW3TeamModifiers& GetTeamModifiers(int32 TeamId);

    /** Computes deterministic FNV-1a checksum contribution for lockstep parity. */
    uint64 ComputeChecksum(uint64 RunningHash) const;

    FOnWW3TechTierUnlocked OnTechTierUnlocked;
    FOnWW3CommanderPerkUnlocked OnCommanderPerkUnlocked;

private:
    TArray<FWW3CommanderPerkDef> PerkCatalog;
    TArray<FWW3TeamTechState> TeamStates;
    FWW3TeamModifiers DefaultMods;

    void BuildPerkCatalog();
    void EnsureTeamIndex(int32 TeamId);
    void RecomputeTeamModifiers(FWW3TeamTechState& State) const;
    static void ApplyParsedUpgradeEffect(FWW3TeamModifiers& Mods, FName UpgradeKey, const FString& LowerDesc);
};
