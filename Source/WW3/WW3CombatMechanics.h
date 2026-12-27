#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "WW3CoreTypes.h"
#include "WW3CombatRules.h"
#include "WW3CombatMechanics.generated.h"

class AActor;
class UPrimitiveComponent;
class UWorld;

/** Per-entity CoH-style cover state exposed to HUD and infantry animation. */
UENUM(BlueprintType)
enum class EWW3CombatCoverState : uint8
{
    Exposed  = 0, // Red: in the open (+25% damage when moving in the open)
    Light    = 1, // Yellow: crates/barrels/wrecks/craters (-25% damage)
    Heavy    = 2, // Green: sandbags/hesco/walls/buildings (-50% damage)
    Dugout   = 3, // Dug-in fighting position (-58% damage)
    Garrison = 4  // Inside garrisonable building (-65% damage)
};

/** CoH-style vehicle critical damage types cleared progressively by field repairs. */
UENUM(BlueprintType)
enum class EWW3VehicleCritType : uint8
{
    None             = 0,
    EngineDamaged    = 1, // -50% max speed
    Immobilized      = 2, // 0 speed until repaired
    MainGunDestroyed = 3, // Cannot fire main gun until repaired
    DriverKilled     = 4  // Stops briefly, then -35% max speed until repaired
};

/** Optional interface implemented by authored garrisonable houses/buildings. */
UINTERFACE(MinimalAPI, Blueprintable)
class UWW3Garrisonable : public UInterface
{
    GENERATED_BODY()
};

class WW3_API IWW3Garrisonable
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "WW3|Garrison")
    bool CanBeGarrisoned(int32 TeamId) const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "WW3|Garrison")
    int32 GetGarrisonCapacity() const;
};

/** Tunable Company of Heroes combat constants (cover, suppression, armor/crits, garrison, ballistics). */
namespace WW3CombatConst
{
    // --- 1. Cover ---
    static constexpr float CoverSnapRadiusUU          = 600.f;  // 6 m squad move-end cover snap radius
    static constexpr float CoverEvalRadiusUU          = 380.f;  // 3.8 m directional cover evaluation radius
    static constexpr float CoverSlotStandOffUU        = 110.f;  // Distance from cover prop surface on safe side
    static constexpr float CoverSlotSpacingUU         = 95.f;   // Lateral spacing along cover edge
    static constexpr float CoverBlockDotMin           = 0.25f;  // Min dot(toThreat, coverBlockDir) to count as covered

    static constexpr float CoverHeavyDmgMult          = 0.50f;  // -50% incoming damage
    static constexpr float CoverHeavyHEDmgMult        = 0.75f;
    static constexpr float CoverLightDmgMult          = 0.75f;  // -25% incoming damage
    static constexpr float CoverLightHEDmgMult        = 0.90f;
    static constexpr float CoverExposedMovingDmgMult  = 1.25f;  // +25% when moving in the open
    static constexpr float CoverDugoutDmgMult         = 0.42f;
    static constexpr float CoverDugoutHEDmgMult       = 0.65f;
    static constexpr float CoverGarrisonDmgMult       = 0.35f;
    static constexpr float CoverGarrisonHEDmgMult     = 0.65f;

    // --- 2. Suppression ---
    static constexpr float SuppressedThreshold        = 0.50f;  // >= 0.50 = suppressed (-50% acc, -50% speed, crouch)
    static constexpr float PinnedThreshold            = 0.85f;  // >= 0.85 = pinned (immobile except retreat, prone/kneel)
    static constexpr float SuppressionDecayPerSec     = 0.25f;  // Full 1.0 -> 0.0 in ~4.0 s
    static constexpr float SuppressionCoverDecayMult  = 1.45f;  // Faster recovery while in cover

    static constexpr float SuppressedSpeedMult        = 0.50f;
    static constexpr float PinnedSpeedMult            = 0.00f;
    static constexpr float SuppressedAccuracyMult     = 0.50f;
    static constexpr float PinnedAccuracyMult         = 0.25f;
    static constexpr float SuppressedFireRateMult     = 0.65f;
    static constexpr float PinnedFireRateMult         = 0.35f;

    static constexpr float SuppressionMGImpulse       = 0.26f;  // ~4 MG hits pin an exposed squad
    static constexpr float SuppressionRifleImpulse    = 0.06f;  // Light chip suppression from rifles
    static constexpr float SuppressionCannonImpulse   = 0.32f;  // Tank/AT hit near/on infantry
    static constexpr float SuppressionExplosionMax    = 0.55f;  // High suppression from nearby HE blasts

    // --- 3. Vehicle Directional Armor & Criticals ---
    static constexpr float ArmorFrontEffectiveMult    = 1.00f;
    static constexpr float ArmorSideEffectiveMult     = 0.70f;
    static constexpr float ArmorRearEffectiveMult     = 0.50f;

    static constexpr float ArmorRatingHeavy           = 100.f;  // MBTs, super-tanks
    static constexpr float ArmorRatingMedium          = 60.f;   // IFVs, SPGs, APCs
    static constexpr float ArmorRatingLight           = 25.f;   // Trucks, jeeps, MRAPs, dozers

    static constexpr float DeflectedDamageMult        = 0.12f;  // Glancing deflection chip damage
    static constexpr float DeflectedTextCooldownSec   = 0.85f;  // Throttle "Deflected" spam per vehicle
    static constexpr float PenFrontDmgMult            = 1.00f;
    static constexpr float PenSideDmgMult             = 1.28f;
    static constexpr float PenRearDmgMult             = 1.62f;

    static constexpr float CritChanceFront            = 0.14f;
    static constexpr float CritChanceSide             = 0.24f;
    static constexpr float CritChanceRear             = 0.38f;
    static constexpr float CritLowHPBonusChance       = 0.10f;  // Extra chance below 60% HP
    static constexpr float CritMinPenDamage           = 10.f;   // Ignore tiny chip shots for crits
    static constexpr float EngineDamagedSpeedMult     = 0.50f;
    static constexpr float DriverKilledSpeedMult      = 0.65f;
    static constexpr float DriverKilledStunSec        = 3.50f;
    static constexpr float CritRepairIntervalSec      = 4.0f;   // Seconds of active repair to clear one crit

    // --- 4. Garrison ---
    static constexpr float GarrisonRangeBonusMult     = 1.15f;
    static constexpr float GarrisonMuzzleHeightUU     = 195.f;
    static constexpr float GarrisonEvictDamageFrac    = 0.22f;  // Damage dealt to occupants when building collapses
    static constexpr float GarrisonEvictSuppression   = 0.55f;

    // --- 5. Ballistics / Accuracy ---
    static constexpr float AccCloseRangeFrac          = 0.35f;
    static constexpr float AccMidRangeFrac            = 0.70f;
    static constexpr float AccMidRangeMult            = 0.80f;
    static constexpr float AccLongRangeMult           = 0.55f;
    static constexpr float AccShooterMovingInfMult    = 0.72f;
    static constexpr float AccShooterMovingTurretMult = 0.82f;
    static constexpr float AccTargetLightCoverMult    = 0.88f;
    static constexpr float AccTargetHeavyCoverMult    = 0.76f;
    static constexpr float BaseScatterUU              = 45.f;

    FORCEINLINE constexpr uint8 CritBit(EWW3VehicleCritType Crit)
    {
        return (Crit == EWW3VehicleCritType::None) ? 0u : static_cast<uint8>(1u << (static_cast<uint8>(Crit) - 1u));
    }

    FORCEINLINE EWW3CombatCoverState ToCombatCoverState(EWW3CoverLevel Level)
    {
        switch (Level)
        {
        case EWW3CoverLevel::Light:    return EWW3CombatCoverState::Light;
        case EWW3CoverLevel::Heavy:    return EWW3CombatCoverState::Heavy;
        case EWW3CoverLevel::Dugout:   return EWW3CombatCoverState::Dugout;
        case EWW3CoverLevel::Garrison: return EWW3CombatCoverState::Garrison;
        default:                       return EWW3CombatCoverState::Exposed;
        }
    }
}

/** Result of a squad cover snap query when a move order ends near cover. */
struct WW3_API FWW3CoverSnapResult
{
    bool bFoundCover = false;
    EWW3CoverLevel Level = EWW3CoverLevel::None;
    FVector SnapCenter = FVector::ZeroVector;
    FVector SafeNormal = FVector::ForwardVector; // Points away from cover wall toward safe side
    TArray<FVector, TInlineAllocator<4>> MemberWorldSlots;
};

/** Result of evaluating directional armor, penetration, deflection, and critical hits. */
struct WW3_API FWW3VehicleHitEval
{
    EWW3ArmorArc Arc = EWW3ArmorArc::Front;
    FName HitZone = TEXT("FRONT");
    bool bDeflected = false;
    float EffectiveArmor = 100.f;
    float WeaponPen = 0.f;
    float PenChance = 1.f;
    float DamageMult = 1.f;
    float IncidenceDeg = 0.f;
    FVector ReflectDir = FVector::UpVector;
    EWW3VehicleCritType InflictedCrit = EWW3VehicleCritType::None;
};

/** CoH-style combat helpers shared by AWW3Entity and AWW3GameMode (non-Mass per-actor combat only). */
struct WW3_API FWW3CombatMechanics
{
    // --- Cover classification & queries ---
    static EWW3CoverLevel ClassifyStaticCoverActor(const AActor* Actor, const UPrimitiveComponent* Comp = nullptr);
    static EWW3CoverLevel EvaluateCoverAtWorld(
        const UWorld* World,
        const AActor* SelfActor,
        const FVector& UnitLoc,
        const FVector& ThreatLoc,
        bool bInDugout,
        bool bInGarrison);
    static bool FindSnapCoverSlots(
        const UWorld* World,
        const AActor* SelfActor,
        const FVector& AnchorLoc,
        const FVector& ThreatDir2D,
        int32 MemberCount,
        float MaxSearchRadiusUU,
        FWW3CoverSnapResult& OutResult);

    // --- Damage, suppression & ballistics ---
    static float GetCoverDamageMultiplier(EWW3CoverLevel Cover, FName WeaponType, bool bMovingInOpen);
    static EWW3SuppressionState ClassifySuppression(float Suppression01);
    static float GetSuppressionSpeedMultiplier(EWW3SuppressionState State);
    static float GetSuppressionFireRateMultiplier(EWW3SuppressionState State);
    static float GetWeaponSuppressionImpulse(FName WeaponType, FName UnitKey, FName UnitCls, float BaseDamage);
    static float ComputeAccuracyMultiplier(
        float DistUU,
        float MaxRangeUU,
        EWW3CoverLevel TargetCover,
        EWW3SuppressionState ShooterSup,
        bool bShooterMoving,
        bool bStabilizedTurret);

    // --- Vehicle armor & criticals ---
    static float GetVehicleBaseArmorRating(FName ArmorClass, FName UnitCls);
    static float GetWeaponPenetration(FName WeaponType, FName AttackerKey = NAME_None, FName AttackerCls = NAME_None);
    static FWW3VehicleHitEval EvaluateVehicleHit(
        UWorld* World,
        const FVector& IncomingDirNorm,
        const FVector& TargetFwd2D,
        const FVector& TargetRight2D,
        FName WeaponType,
        FName AttackerKey,
        FName AttackerCls,
        FName TargetArmorClass,
        FName TargetUnitCls,
        float TargetHealthRatio,
        uint8 ExistingCritsMask,
        float IncomingBaseDamage);
    static FString GetVehicleCritLabel(EWW3VehicleCritType Crit);

    // --- Garrison ---
    static bool IsGarrisonableActor(const AActor* Actor, int32* OutCapacity = nullptr);
    static int32 ComputeActorGarrisonCapacity(const AActor* Actor);
    static float GetActorFootprintRadiusUU(const AActor* Actor);

    // --- HUD world-text helper (safe in headless / null-HUD runs) ---
    static void PushCombatWorldText(
        UWorld* World,
        const FVector& WorldLoc,
        const FString& Text,
        const FLinearColor& Color,
        float Duration = 1.8f);
};
