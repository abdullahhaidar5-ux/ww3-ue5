#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"
#include "WW3SimMath.h"
#include "WW3CombatRules.generated.h"

/** Canonical directional armor impact zone (45-deg front, 45..135-deg flank/side, >135-deg rear). */
UENUM(BlueprintType)
enum class EWW3ArmorArc : uint8
{
    Front = 0,
    Side  = 1,
    Rear  = 2
};

/** Single canonical combat ruleset shared across Mass ECS, Physics ballistics, and Combat subsystems.
 *  Eliminates conflicting directional armor, cover reduction, and suppression multipliers. */
namespace WW3CombatRules
{
    // --- Directional Armor Arc Multipliers (CONTRACTS.md 4.1)
    static constexpr int32 Cos45_1000 = 707;          // cos(45 deg) * 1000
    static constexpr float Cos45Float = 0.70710678f;

    static constexpr float HeavyFrontArmorMult = 0.78f;
    static constexpr float HeavySideArmorMult  = 1.35f;
    static constexpr float HeavyRearArmorMult  = 2.10f;

    static constexpr float LightFrontArmorMult = 1.00f;
    static constexpr float LightSideArmorMult  = 1.15f;
    static constexpr float LightRearArmorMult  = 1.45f;

    // --- Cover Damage Reductions (CONTRACTS.md 4.1)
    static constexpr float CoverNoneMult         = 1.00f;
    static constexpr float CoverLightMult        = 0.75f;
    static constexpr float CoverLightHEMult      = 0.90f;
    static constexpr float CoverHeavyMult        = 0.50f;
    static constexpr float CoverHeavyHEMult      = 0.75f;
    static constexpr float CoverDugoutMult       = 0.42f;
    static constexpr float CoverDugoutHEMult     = 0.65f;
    static constexpr float CoverGarrisonMult     = 0.35f;
    static constexpr float CoverGarrisonHEMult   = 0.65f;

    // --- Suppression Thresholds & Multipliers (CONTRACTS.md 4.1)
    static constexpr float SuppressedThreshold       = 0.40f;
    static constexpr float PinnedThreshold           = 0.75f;
    static constexpr float SuppressionDecayPerSec    = 0.14f;
    static constexpr float SuppressedSpeedMult       = 0.55f;
    static constexpr float PinnedSpeedMult           = 0.15f;
    static constexpr float SuppressedCooldownMult    = 1.45f;
    static constexpr float PinnedCooldownMult        = 2.25f;

    /** Classifies impact arc using ShotDir (attacker -> target) dot TargetForward, scaled by 1000.
     *  Front hit means ShotDir opposes TargetForward (Dot < -707); Rear means Dot > +707. */
    FORCEINLINE EWW3ArmorArc ClassifyArmorArcFromShotDot1000(int32 ShotDotTargetFwd1000)
    {
        if (ShotDotTargetFwd1000 < -Cos45_1000) return EWW3ArmorArc::Front;
        if (ShotDotTargetFwd1000 >  Cos45_1000) return EWW3ArmorArc::Rear;
        return EWW3ArmorArc::Side;
    }

    /** Pure deterministic fixed-point impact arc classifier (zero floating-point trig). */
    FORCEINLINE EWW3ArmorArc ClassifyArmorArcFixed(int64 ShotDxMm, int64 ShotDyMm, int32 TargetYaw4096)
    {
        const int64 FwdX = static_cast<int64>(WW3SimMath::Cos1000(TargetYaw4096));
        const int64 FwdY = static_cast<int64>(WW3SimMath::Sin1000(TargetYaw4096));
        const int32 Dot1000 = WW3SimMath::DotNorm1000(ShotDxMm, ShotDyMm, FwdX, FwdY);
        return ClassifyArmorArcFromShotDot1000(Dot1000);
    }

    /** Classifies impact arc from Dot(TargetFwd2D, ToAttacker2D), where ToAttacker2D = -IncomingDir2D. */
    FORCEINLINE EWW3ArmorArc ClassifyArmorArcFromToAttackerDot(float DotFwdToAttacker)
    {
        if (DotFwdToAttacker >  Cos45Float) return EWW3ArmorArc::Front;
        if (DotFwdToAttacker < -Cos45Float) return EWW3ArmorArc::Rear;
        return EWW3ArmorArc::Side;
    }

    FORCEINLINE float GetArmorArcMultiplier(EWW3ArmorArc Arc, bool bHeavyArmor)
    {
        if (bHeavyArmor)
        {
            switch (Arc)
            {
            case EWW3ArmorArc::Front: return HeavyFrontArmorMult;
            case EWW3ArmorArc::Rear:  return HeavyRearArmorMult;
            default:                  return HeavySideArmorMult;
            }
        }
        switch (Arc)
        {
        case EWW3ArmorArc::Front: return LightFrontArmorMult;
        case EWW3ArmorArc::Rear:  return LightRearArmorMult;
        default:                  return LightSideArmorMult;
        }
    }

    /** ArmorClass: 0=Infantry, 1=LightVehicle, 2=HeavyArmor, 3=Aircraft. */
    FORCEINLINE float GetArmorArcMultiplierByClass(EWW3ArmorArc Arc, uint8 ArmorClass)
    {
        return GetArmorArcMultiplier(Arc, ArmorClass == 2);
    }

    FORCEINLINE FName GetArmorArcHitZoneName(EWW3ArmorArc Arc)
    {
        switch (Arc)
        {
        case EWW3ArmorArc::Front: return TEXT("FRONT");
        case EWW3ArmorArc::Rear:  return TEXT("REAR");
        default:                  return TEXT("FLANK");
        }
    }

    FORCEINLINE float GetCoverDamageMultiplier(EWW3CoverLevel Cover, bool bIsHEOrArtillery)
    {
        switch (Cover)
        {
        case EWW3CoverLevel::Light:    return bIsHEOrArtillery ? CoverLightHEMult    : CoverLightMult;
        case EWW3CoverLevel::Heavy:    return bIsHEOrArtillery ? CoverHeavyHEMult    : CoverHeavyMult;
        case EWW3CoverLevel::Dugout:   return bIsHEOrArtillery ? CoverDugoutHEMult   : CoverDugoutMult;
        case EWW3CoverLevel::Garrison: return bIsHEOrArtillery ? CoverGarrisonHEMult : CoverGarrisonMult;
        default:                       return CoverNoneMult;
        }
    }

    FORCEINLINE EWW3SuppressionState ClassifySuppression(float Suppression01)
    {
        if (Suppression01 >= PinnedThreshold)     return EWW3SuppressionState::Pinned;
        if (Suppression01 >= SuppressedThreshold) return EWW3SuppressionState::Suppressed;
        return EWW3SuppressionState::None;
    }

    FORCEINLINE float GetSuppressionSpeedMultiplier(EWW3SuppressionState State)
    {
        switch (State)
        {
        case EWW3SuppressionState::Pinned:     return PinnedSpeedMult;
        case EWW3SuppressionState::Suppressed: return SuppressedSpeedMult;
        default:                               return 1.0f;
        }
    }

    FORCEINLINE float GetSuppressionSpeedMultiplier(float Suppression01)
    {
        return GetSuppressionSpeedMultiplier(ClassifySuppression(Suppression01));
    }

    FORCEINLINE float GetSuppressionCooldownMultiplier(EWW3SuppressionState State)
    {
        switch (State)
        {
        case EWW3SuppressionState::Pinned:     return PinnedCooldownMult;
        case EWW3SuppressionState::Suppressed: return SuppressedCooldownMult;
        default:                               return 1.0f;
        }
    }

    FORCEINLINE float GetSuppressionCooldownMultiplier(float Suppression01)
    {
        return GetSuppressionCooldownMultiplier(ClassifySuppression(Suppression01));
    }

    /** Canonical WeaponClass (0=Rifle/MG, 1=Autocannon, 2=AT/Tank, 3=Artillery, 4=AA) vs ArmorClass (0=Inf, 1=Light, 2=Heavy, 3=Air). */
    FORCEINLINE float GetWeaponVsArmorMultiplier(uint8 WeaponClass, uint8 ArmorClass)
    {
        static constexpr float Matrix[5][4] = {
            { 1.00f, 0.35f, 0.08f, 0.25f }, // Rifle/MG
            { 1.25f, 1.15f, 0.50f, 0.85f }, // Autocannon
            { 0.65f, 1.35f, 1.25f, 0.40f }, // AT/Tank
            { 1.40f, 1.10f, 0.85f, 0.15f }, // Artillery/MLRS
            { 0.45f, 0.60f, 0.20f, 1.65f }  // AA
        };
        const int32 W = FMath::Clamp(static_cast<int32>(WeaponClass), 0, 4);
        const int32 A = FMath::Clamp(static_cast<int32>(ArmorClass), 0, 3);
        return Matrix[W][A];
    }

    FORCEINLINE float EvaluateDamage(
        float BaseDamage,
        uint8 WeaponClass,
        uint8 TargetArmorClass,
        EWW3ArmorArc ImpactArc,
        EWW3CoverLevel TargetCover,
        uint8 AttackerVeterancyRank,
        float AttackerFervorBonus,
        float DeterministicRoll)
    {
        const bool bIsHE = (WeaponClass == 3);
        const float WepMult   = GetWeaponVsArmorMultiplier(WeaponClass, TargetArmorClass);
        const float ArcMult   = GetArmorArcMultiplierByClass(ImpactArc, TargetArmorClass);
        const float CoverMult = GetCoverDamageMultiplier(TargetCover, bIsHE);
        const float VetMult   = 1.0f + 0.12f * static_cast<float>(AttackerVeterancyRank) + FMath::Max(0.f, AttackerFervorBonus);
        return FMath::Max(0.f, BaseDamage * WepMult * ArcMult * CoverMult * VetMult * DeterministicRoll);
    }
}
