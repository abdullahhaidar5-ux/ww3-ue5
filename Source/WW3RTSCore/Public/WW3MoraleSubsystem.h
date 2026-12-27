#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3MoraleSubsystem.generated.h"

/** Spec profile for one of the 4 authoritative WW3 morale doctrines. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3MoraleDoctrineProfile
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float RoutThreshold = 0.20f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float RoutThresholdInSupply = 0.20f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float Courage = 1.00f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float LossMult = 1.00f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float ArtillerySuppMult = 1.00f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float OfficerRallyMult = 1.00f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float LonePenalty = 1.00f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Morale")
    float DamageTakenMult = 1.00f;
};

/** Authoritative WW3 Morale & Leader Subsystem:
 *  - Enforces 4 morale doctrines: Zealous (NEVER routs, fervor stacks), Professional (15%), Home Defenders (8% supplied / 20% outside), Firepower-Reliant (25%)
 *  - Manages Leader auras & active Leader abilities (Ayatollah / Dear Leader / Sub-leaders). */
UCLASS()
class WW3RTSCORE_API UWW3MoraleSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    static EWW3MoraleDoctrine ResolveDoctrine(FName MoraleKey);
    static FWW3MoraleDoctrineProfile GetDoctrineProfile(EWW3MoraleDoctrine Doctrine);

    /** Returns true ONLY if the unit is allowed to rout under WW3 standing rules.
     *  GUARANTEE: Zealous factions (IR, RS, DW, RV, KP, OB) NEVER rout under any condition. */
    UFUNCTION(BlueprintPure, Category = "WW3|Morale")
    bool ShouldUnitRout(EWW3MoraleDoctrine Doctrine, float CurrentMorale01, bool bInSupplyArea, bool bInLeaderAura, bool bFearlessBuffActive) const;

    /** Computes damage bonus from Zealous fervor (as nearby comrades fall) + active leader buff. */
    UFUNCTION(BlueprintPure, Category = "WW3|Morale")
    float GetMoraleDamageMultiplier(EWW3MoraleDoctrine Doctrine, float CurrentMorale01, int32 NearbyFallenCount, bool bInLeaderAura, bool bFearlessBuffActive) const;

    /** Returns faction-specific leader abilities (Ayatollah for IR/RS/DW, Dear Leader for KP, Coalition Command for others). */
    TArray<FWW3LeaderAbilityDef> GetLeaderAbilitiesForFaction(FName FactionKey) const;

    void TriggerLeaderBuff(int32 TeamId, const FVector& Center, float RadiusUU, float DurationSec, float DamageBonus, bool bFearless);
    void TickLeaderBuffs(float DeltaSeconds);
    bool IsTeamLocationBuffed(int32 TeamId, const FVector& Loc, float& OutDamageBonus, bool& OutFearless) const;

    void RecordFriendlyCasualty(int32 TeamId, const FVector& Loc);
    int32 CountRecentFriendlyCasualtiesNear(int32 TeamId, const FVector& Loc, float RadiusUU = 2600.f) const;

private:
    struct FActiveLeaderBuff
    {
        int32 TeamId = 0;
        FVector Center = FVector::ZeroVector;
        float RadiusSq = 0.f;
        float TimeRemaining = 0.f;
        float DamageBonus = 0.2f;
        bool bFearless = true;
    };

    struct FRecentCasualty
    {
        int32 TeamId = 0;
        FVector Loc = FVector::ZeroVector;
        float Age = 0.f;
    };

    TArray<FActiveLeaderBuff> ActiveBuffs;
    TArray<FRecentCasualty> RecentCasualties;
    int32 RecentCasualtyCountByTeam[8] = { 0 };
    int32 CasualtyWriteCursor = 0;
};
