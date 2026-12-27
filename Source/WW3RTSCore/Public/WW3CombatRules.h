#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"
#include "WW3SimMath.h"
#include "WW3CombatRules.generated.h"

/** Canonical directional armor impact zone (front, flank/side, rear). */
UENUM(BlueprintType)
enum class EWW3ArmorArc : uint8
{
    Front = 0,
    Side  = 1,
    Rear  = 2
};

/** Vehicle critical damage bitmask shared across Mass ECS and Actor combat. */
UENUM(BlueprintType, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EWW3VehicleCritFlag : uint8
{
    None         = 0 UMETA(Hidden),
    TracksOut    = 1, // 1 << 0: speed 0
    TurretJammed = 2, // 1 << 1: cooldown * 1.60f (does NOT stop firing)
    EngineFire   = 4  // 1 << 2: speed * 0.60f, 0.012f * MaxHP/s DoT down to 5% HP
};
ENUM_CLASS_FLAGS(EWW3VehicleCritFlag)

/** Single canonical combat ruleset shared across Mass ECS, Physics ballistics, and Combat subsystems.
 *  Eliminates conflicting directional armor, cover reduction, and suppression multipliers. */
namespace WW3CombatRules
{
    // --- Directional Armor Arc Multipliers (rules.json / P4 Parity)
    static constexpr int32 Cos45_1000 = 707;              // Legacy cos(45 deg) * 1000
    static constexpr float Cos45Float = 0.70710678f;

    static constexpr float RearDotThreshold     =  0.5817f; // cos(0.95 rad) ~54 deg
    static constexpr float SideDotThreshold     = -0.5048f; // cos(2.1 rad)  ~120 deg
    static constexpr int32 RearDotThreshold1000 =  582;
    static constexpr int32 SideDotThreshold1000 = -505;

    static constexpr float HeavyFrontArmorMult = 0.80f;
    static constexpr float HeavySideArmorMult  = 1.20f;
    static constexpr float HeavyRearArmorMult  = 1.60f;
    static constexpr float HullDownFrontMult   = 0.50f;
    static constexpr float HullDownSideMult    = 0.60f;

    static constexpr float LightFrontArmorMult = 1.00f;
    static constexpr float LightSideArmorMult  = 1.15f;
    static constexpr float LightRearArmorMult  = 1.45f;

    // --- Cover Damage Reductions (Infantry: 0=None, 1=Light, 2=Heavy, 3=Dugout, 4=Garrison)
    static constexpr float CoverDirectMults[5]      = { 1.00f, 0.65f, 0.60f, 0.45f, 0.45f };
    static constexpr float CoverHeavySplashMults[5] = { 1.00f, 0.80f, 0.50f, 0.30f, 0.30f };

    static constexpr float CoverNoneMult         = 1.00f;
    static constexpr float CoverLightMult        = 0.65f;
    static constexpr float CoverLightHEMult      = 0.80f;
    static constexpr float CoverHeavyMult        = 0.60f;
    static constexpr float CoverHeavyHEMult      = 0.50f;
    static constexpr float CoverDugoutMult       = 0.45f;
    static constexpr float CoverDugoutHEMult     = 0.30f;
    static constexpr float CoverGarrisonMult     = 0.45f;
    static constexpr float CoverGarrisonHEMult   = 0.30f;

    // --- Moving-Target Penalty (cannon / at / tower / snipe / gun)
    static constexpr float MovingTargetDmgMult   = 0.85f;
    static constexpr float MovingTargetWindowSec = 0.35f;

    // --- Splash Friendly Fire (Battle mode, allied non-building units only; buildings spared)
    static constexpr float SplashFriendlyFireMult = 0.50f;

    // --- Suppression Thresholds & Multipliers (rules.json / P4 Parity)
    static constexpr float SuppressedThreshold          = 0.50f;
    static constexpr float PinnedThreshold              = 0.85f;
    static constexpr float SuppressionDecayPerSec       = 0.22f;
    static constexpr float MartyrSuppressionDecayPerSec = 0.36f;
    static constexpr float SuppressedSpeedMult          = 0.55f;
    static constexpr float PinnedSpeedMult              = 0.15f;
    static constexpr float SuppressedCooldownMult       = 1.75f;
    static constexpr float PinnedCooldownMult           = 1.75f;
    static constexpr float SuppressedDmgTakenMult       = 0.72f;

    // --- Veterancy (rules.json / P4 Parity)
    static constexpr float VetDamageMults[4]      = { 1.0f, 1.20f, 1.35f, 1.50f };
    static constexpr float VetXPThresholdMults[3] = { 1.0f, 2.5f, 5.0f };
    static constexpr float VetBaseMinCost         = 300.f;
    static constexpr float VetRank3RegenPerSec    = 5.0f;
    static constexpr float VetCouragePerRank      = 0.12f;

    // --- Smoke Screen (rules.json / P4 Parity)
    static constexpr int32 SmokeMaxCharges     = 2;
    static constexpr float SmokeCooldownSec    = 16.f;
    static constexpr float SmokeDurationSec    = 14.f;
    static constexpr float SmokeRadiusUU       = 950.f;
    static constexpr float SmokeLanderRadiusUU = 1250.f;

    // --- Empty-Ammo Infantry Fallback
    static constexpr float EmptyAmmoInfGunDmgMult      = 0.55f;
    static constexpr float EmptyAmmoInfGunCooldownMult = 1.50f;
    static constexpr float EmptyAmmoInfOtherDmgMult    = 0.20f;

    // --- Vehicle Criticals & Re-Crew
    static constexpr float TurretJammedCooldownMult = 1.60f;
    static constexpr float EngineFireSpeedMult      = 0.60f;
    static constexpr float EngineFireDpsFrac        = 0.012f;
    static constexpr float EngineFireMinHPFrac      = 0.05f;
    static constexpr float CritDozerClearSec        = 3.5f;
    static constexpr float CritFactoryClearSec      = 7.0f;
    static constexpr float CrewStunDurationSec      = 8.0f;
    static constexpr float CrewBailHPFrac           = 0.20f;
    static constexpr float CrewBailMoraleHPFrac     = 0.30f;
    static constexpr float ReCrewFriendlySec        = 3.0f;
    static constexpr float ReCrewEnemySec           = 5.0f;
    static constexpr float ReCrewGraceSec           = 8.0f;

    // --- Stances & Retreat
    static constexpr float AmbushFirstShotMult   = 1.50f;
    static constexpr float AmbushCovertMult      = 2.00f;
    static constexpr float PlayerRetreatDmgInMult = 0.70f;
    static constexpr float PlayerRetreatSpeedMult = 1.15f;
    static constexpr float MoraleRoutDmgInMult   = 1.25f;

    /** Classifies impact arc using ShotDir (attacker -> target) dot TargetForward, scaled by 1000.
     *  Front hit means ShotDir opposes TargetForward (Dot < SideDotThreshold1000); Rear means Dot > RearDotThreshold1000. */
    FORCEINLINE EWW3ArmorArc ClassifyArmorArcFromShotDot1000(int32 ShotDotTargetFwd1000)
    {
        if (ShotDotTargetFwd1000 < SideDotThreshold1000) return EWW3ArmorArc::Front;
        if (ShotDotTargetFwd1000 > RearDotThreshold1000) return EWW3ArmorArc::Rear;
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
        if (DotFwdToAttacker > -SideDotThreshold) return EWW3ArmorArc::Front;
        if (DotFwdToAttacker < -RearDotThreshold) return EWW3ArmorArc::Rear;
        return EWW3ArmorArc::Side;
    }

    /** Computes directional armor damage multiplier from TargetForward and ShotTravelDir (shooter -> target). */
    FORCEINLINE float ComputeDirectionalArmorMult(
        const FVector& TargetForward,
        const FVector& ShotTravelDir,
        bool bHeavyArmor,
        bool bHullDown,
        uint8* OutFacing = nullptr)
    {
        const FVector Fwd2D = TargetForward.GetSafeNormal2D();
        const FVector Travel2D = ShotTravelDir.GetSafeNormal2D();
        EWW3ArmorArc Arc = EWW3ArmorArc::Front;
        if (!Fwd2D.IsNearlyZero() && !Travel2D.IsNearlyZero())
        {
            const float Dot = static_cast<float>(FVector::DotProduct(Fwd2D, Travel2D));
            if (Dot > RearDotThreshold)
            {
                Arc = EWW3ArmorArc::Rear;
            }
            else if (Dot < SideDotThreshold)
            {
                Arc = EWW3ArmorArc::Front;
            }
            else
            {
                Arc = EWW3ArmorArc::Side;
            }
        }
        if (OutFacing)
        {
            *OutFacing = static_cast<uint8>(Arc);
        }
        if (!bHeavyArmor)
        {
            return 1.00f;
        }
        switch (Arc)
        {
        case EWW3ArmorArc::Front: return bHullDown ? HullDownFrontMult : HeavyFrontArmorMult;
        case EWW3ArmorArc::Rear:  return HeavyRearArmorMult;
        default:                  return bHullDown ? HullDownSideMult  : HeavySideArmorMult;
        }
    }

    /** Returns true when small arms (gun/snipe) bounce off non-technical heavy tanks for 0 damage. */
    FORCEINLINE bool IsSmallArmsBounce(FName WeaponType, bool bHeavyTank)
    {
        if (!bHeavyTank) return false;
        const FString W = WeaponType.ToString().ToLower();
        return (W == TEXT("gun") || W == TEXT("snipe") || W == TEXT("rifle") || W == TEXT("sniper") || W == TEXT("mg"));
    }

    FORCEINLINE bool IsWeaponSubjectToMovingTargetPenalty(FName WeaponType)
    {
        const FString W = WeaponType.ToString().ToLower();
        return (W == TEXT("cannon") || W == TEXT("at") || W == TEXT("tower") ||
                W == TEXT("snipe") || W == TEXT("gun") ||
                W == TEXT("rifle") || W == TEXT("sniper") || W == TEXT("mg") || W == TEXT("tank"));
    }

    FORCEINLINE bool IsWeaponClassSubjectToMovingTargetPenalty(uint8 WeaponClass)
    {
        // 0=Rifle/MG, 1=Autocannon, 2=AT/Tank; (3=Artillery/Rocket, 4=AA exempt)
        return (WeaponClass <= 2u);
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
        if (ArmorClass == 0 || ArmorClass == 3)
        {
            return 1.00f;
        }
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
        const int32 Idx = FMath::Clamp(static_cast<int32>(Cover), 0, 4);
        return bIsHEOrArtillery ? CoverHeavySplashMults[Idx] : CoverDirectMults[Idx];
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

    FORCEINLINE float GetSuppressionDamageTakenMultiplier(float Suppression01)
    {
        return (Suppression01 >= SuppressedThreshold) ? SuppressedDmgTakenMult : 1.0f;
    }

    FORCEINLINE float ComputeSuppressionGain(
        float Damage,
        float MaxHP,
        bool bSmallArmsOrTower,
        bool bBarrage,
        bool bRubble,
        float DoctrineArtMult = 1.0f)
    {
        const float SafeMaxHP = FMath::Max(1.0f, MaxHP);
        const float Base = (FMath::Max(0.0f, Damage) / SafeMaxHP) * 1.4f + (bSmallArmsOrTower ? 0.06f : 0.12f);
        const float BarrageMul = bBarrage ? 1.5f : 1.0f;
        const float RubbleMul  = bRubble  ? 0.6f : 1.0f;
        return FMath::Max(0.0f, Base * BarrageMul * RubbleMul * FMath::Max(0.0f, DoctrineArtMult));
    }

    FORCEINLINE float GetVetDamageMult(int32 Rank)
    {
        return VetDamageMults[FMath::Clamp(Rank, 0, 3)];
    }

    FORCEINLINE float GetVetXPThreshold(int32 NextRank, float UnitCost)
    {
        if (NextRank < 1 || NextRank > 3) return 0.f;
        const float BaseCost = FMath::Max(VetBaseMinCost, UnitCost);
        return BaseCost * VetXPThresholdMults[NextRank - 1];
    }

    FORCEINLINE int32 GetClassAmmoCap(FName Cls, FName WeaponType, float CooldownSec, FName BlocCode, int32 ExplicitOverride = 0)
    {
        if (WeaponType == TEXT("boom"))
        {
            return 1;
        }
        if (ExplicitOverride > 0)
        {
            return ExplicitOverride;
        }
        const bool bEUR = (BlocCode == TEXT("EUR"));
        if (Cls == TEXT("ammot"))
        {
            return bEUR ? 1350 : 1000;
        }
        if (Cls == TEXT("aa"))
        {
            return (WeaponType == TEXT("missile")) ? 16 : 40;
        }
        if (Cls == TEXT("arty") || WeaponType == TEXT("missile"))
        {
            return bEUR ? 22 : 16;
        }
        if (Cls == TEXT("heli"))
        {
            return 18;
        }
        if (Cls == TEXT("tank"))
        {
            return 22;
        }
        if (Cls == TEXT("at") || WeaponType == TEXT("at"))
        {
            return 12;
        }
        if (Cls == TEXT("inf") && WeaponType == TEXT("shell"))
        {
            return 16;
        }
        const float SafeCooldown = FMath::Max(0.25f, (CooldownSec > 0.f) ? CooldownSec : 0.5f);
        if (Cls == TEXT("inf") && WeaponType == TEXT("gun"))
        {
            return FMath::Clamp(FMath::RoundToInt(130.f / SafeCooldown), 55, 240);
        }
        return FMath::Clamp(FMath::RoundToInt(100.f / SafeCooldown), 20, 200);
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
        const float CoverMult = (TargetArmorClass == 0) ? GetCoverDamageMultiplier(TargetCover, bIsHE) : 1.0f;
        const float VetMult   = GetVetDamageMult(static_cast<int32>(AttackerVeterancyRank)) + FMath::Max(0.f, AttackerFervorBonus);
        return FMath::Max(0.f, BaseDamage * WepMult * ArcMult * CoverMult * VetMult * DeterministicRoll);
    }
}
