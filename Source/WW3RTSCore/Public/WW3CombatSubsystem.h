#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3CombatRules.h"
#include "WW3SpatialHashGrid.h"
#include "Cover/FTactixCoverSystem.h"
#include "WW3CombatSubsystem.generated.h"

/** Manages CoH3-style directional cover (via Tactix::FTactixCoverSystem),
 *  suppression tiers, dugouts, weapon-vs-armor damage modifiers, and crater spawning. */
UCLASS()
class WW3RTSCORE_API UWW3CombatSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr float SuppressedThreshold = WW3CombatRules::SuppressedThreshold;
    static constexpr float PinnedThreshold     = WW3CombatRules::PinnedThreshold;
    static constexpr float SuppressionDecaySec = WW3CombatRules::SuppressionDecayPerSec;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetCombat();

    // --- Tactix Cover System integration
    int32 RegisterCoverPoint(const FVector& Location, const FVector& CoverNormal, EWW3CoverLevel Level);
    void UnregisterCoverPoint(int32 CoverHandleIndex);

    /** Evaluates CoH3 directional cover against an incoming threat location (falls back to ambient proximity cover if Threat == Zero). */
    UFUNCTION(BlueprintPure, Category = "WW3|Combat")
    EWW3CoverLevel EvaluateCoverAt(const FVector& UnitLoc, const FVector& ThreatLoc, bool bInDugout = false, bool bInGarrison = false) const;

    /** Queries Tactix CoverSystem for the nearest unclaimed cover facing away from ThreatLoc. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Combat")
    bool FindBestCoverPosition(const FVector& FromLoc, const FVector& ThreatLoc, float MaxRangeUU, FVector& OutCoverLoc) const;

    // --- CoH3 cover, directional armor & suppression modifiers (delegated to WW3CombatRules)
    static float GetCoverDamageMultiplier(EWW3CoverLevel Cover, FName WeaponType);
    static float GetCoverSuppressionMultiplier(EWW3CoverLevel Cover);
    static float GetDirectionalArmorMultiplier(const FVector& TargetForward, const FVector& ShotTravelDir, bool bHeavyArmor, bool bHullDown = false, uint8* OutFacing = nullptr);
    static EWW3SuppressionState ClassifySuppression(float Suppression01);
    static float GetSuppressionSpeedMultiplier(EWW3SuppressionState State);
    static float GetSuppressionFireRateMultiplier(EWW3SuppressionState State);
    static float GetSuppressionDamageTakenMultiplier(float Suppression01);

    /** Computes weapon suppression added per shot based on weapon archetype. */
    static float GetWeaponSuppressionImpulse(FName WeaponType, float BaseDamage);

    int32 GetRegisteredCoverCount() const { return static_cast<int32>(CoverSystem.Num()); }

private:
    struct FCoverMeta
    {
        Tactix::FTactixCoverSystem<1024>::FHandle Handle;
        FVector Location = FVector::ZeroVector;
        FVector OutwardNormal = FVector::ForwardVector; // Points away from wall toward protected unit
        EWW3CoverLevel Level = EWW3CoverLevel::Light;
        int32 ExternalId = INDEX_NONE;
    };

    Tactix::FTactixCoverSystem<1024> CoverSystem;
    TArray<FCoverMeta> CoverEntries;   // Dense packed live cover entries (zero tombstones)
    TArray<int32> IdToDenseIndex;      // External handle ID -> dense index in CoverEntries (or INDEX_NONE)
    TArray<int32> FreeExternalIds;     // Recycled external handle IDs

    mutable FWW3SpatialHashGrid CoverSpatialGrid;
    mutable bool bCoverGridDirty = true;

    void RebuildCoverSpatialGridIfDirty() const;
};
