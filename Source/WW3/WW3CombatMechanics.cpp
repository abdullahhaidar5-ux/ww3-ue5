#include "WW3CombatMechanics.h"
#include "WW3Entity.h"
#include "WW3GameMode.h"
#include "WW3HUD.h"
#include "WW3CombatSubsystem.h"
#include "WW3MapAuthoring.h"
#include "WW3CoverPropActor.h"
#include "WW3DebrisActor.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

namespace
{
    static bool HasTagCI(const AActor* Actor, const UPrimitiveComponent* Comp, const TCHAR* TagText)
    {
        const FName TagName(TagText);
        if (Actor && Actor->ActorHasTag(TagName)) return true;
        if (Comp && Comp->ComponentHasTag(TagName)) return true;
        return false;
    }

    static bool IsExcludedGroundOrNonCover(const AActor* Actor)
    {
        if (!Actor) return true;
        const FString NameL = Actor->GetName().ToLower();
        if (NameL.Contains(TEXT("terrain")) || NameL.Contains(TEXT("landscape")) || NameL.Contains(TEXT("water"))
            || NameL.Contains(TEXT("ground")) || NameL.Contains(TEXT("road")) || NameL.Contains(TEXT("bridge"))
            || NameL.Contains(TEXT("sky")) || NameL.Contains(TEXT("floor")) || NameL.Contains(TEXT("decal"))
            || NameL.Contains(TEXT("scorch")) || NameL.Contains(TEXT("track")) || NameL.Contains(TEXT("cratermesh")))
        {
            return true;
        }
        return false;
    }

    static bool IsHEWeapon(FName WeaponType)
    {
        const FString W = WeaponType.ToString().ToLower();
        return W == TEXT("arty") || W == TEXT("mortar") || W == TEXT("he") || W == TEXT("flame")
            || W == TEXT("bomb") || W == TEXT("bb") || W == TEXT("rocket") || W == TEXT("boom");
    }

    static FString GetMeshAndActorLowerName(const AActor* Actor, const UPrimitiveComponent* Comp)
    {
        FString Combined;
        if (Actor) Combined += Actor->GetName();
        if (const UStaticMeshComponent* SMC = Cast<UStaticMeshComponent>(Comp))
        {
            if (SMC->GetStaticMesh())
            {
                Combined += TEXT(" ");
                Combined += SMC->GetStaticMesh()->GetName();
            }
        }
        else if (const AStaticMeshActor* SMA = Cast<AStaticMeshActor>(Actor))
        {
            if (SMA->GetStaticMeshComponent() && SMA->GetStaticMeshComponent()->GetStaticMesh())
            {
                Combined += TEXT(" ");
                Combined += SMA->GetStaticMeshComponent()->GetStaticMesh()->GetName();
            }
        }
        return Combined.ToLower();
    }

    static bool TryGetActorBox2D(const AActor* Actor, FVector& OutOrigin, FVector& OutExtent)
    {
        if (!Actor) return false;
        OutOrigin = Actor->GetActorLocation();
        OutExtent = FVector::ZeroVector;
        if (const AWW3Entity* Ent = Cast<AWW3Entity>(Actor))
        {
            const float R = FMath::Max(60.f, Ent->GetSelectRadius());
            const float H = FMath::Max(80.f, Ent->GetTopZ() - Ent->GetActorLocation().Z);
            OutExtent = FVector(R * 0.85f, R * 0.85f, H * 0.5f);
            OutOrigin.Z += H * 0.5f;
            return true;
        }
        Actor->GetActorBounds(true, OutOrigin, OutExtent);
        return OutExtent.GetMax() > 1.f;
    }

    static bool IsCraterLikeName(const FString& LowerName)
    {
        return LowerName.Contains(TEXT("crater")) || LowerName.Contains(TEXT("shellhole"));
    }

    static bool ScoreCoverCandidate(
        const FVector& CandidateCenter,
        float CandidateRadiusUU,
        const FVector& WallOutwardNormal,
        EWW3CoverLevel Level,
        const FVector& AnchorLoc,
        const FVector& SafeDir2D,
        float MaxSearchRadiusUU,
        float& OutScore,
        FVector& OutSnapPos,
        FVector& OutSafeNormal)
    {
        if (Level == EWW3CoverLevel::None) return false;
        const float Dist = static_cast<float>(FVector::Dist2D(AnchorLoc, CandidateCenter));
        if (Dist > MaxSearchRadiusUU + CandidateRadiusUU) return false;

        FVector SafeN = WallOutwardNormal.GetSafeNormal2D();
        if (SafeN.IsNearlyZero())
        {
            SafeN = SafeDir2D.IsNearlyZero() ? (AnchorLoc - CandidateCenter).GetSafeNormal2D() : SafeDir2D;
            if (SafeN.IsNearlyZero()) SafeN = FVector::ForwardVector;
        }
        else if (!SafeDir2D.IsNearlyZero() && FVector::DotProduct(SafeN, SafeDir2D) < 0.f)
        {
            // For two-sided props/walls pick the face pointing toward the safe side
            SafeN = -SafeN;
        }

        constexpr float EffectiveCoverSlotStandOffUU = 135.f;
        const FVector SnapPos = CandidateCenter + SafeN * (CandidateRadiusUU + EffectiveCoverSlotStandOffUU);
        const float SnapDist = static_cast<float>(FVector::Dist2D(AnchorLoc, SnapPos));
        if (SnapDist > MaxSearchRadiusUU) return false;

        const float LevelBonus = (Level == EWW3CoverLevel::Heavy) ? 260.f
            : (Level == EWW3CoverLevel::Dugout ? 300.f : 120.f);
        const float AlignBonus = SafeDir2D.IsNearlyZero() ? 0.f : (FVector::DotProduct(SafeN, SafeDir2D) * 140.f);
        OutScore = LevelBonus + AlignBonus - SnapDist * 0.45f;
        OutSnapPos = SnapPos;
        OutSafeNormal = SafeN;
        return true;
    }
}

// ============================================================================
// 1. Cover Classification & Queries
// ============================================================================

EWW3CoverLevel FWW3CombatMechanics::ClassifyStaticCoverActor(const AActor* Actor, const UPrimitiveComponent* Comp)
{
    if (!Actor) return EWW3CoverLevel::None;

    if (HasTagCI(Actor, Comp, TEXT("NoCover")) || HasTagCI(Actor, Comp, TEXT("WW3_NoCover")))
    {
        return EWW3CoverLevel::None;
    }
    if (HasTagCI(Actor, Comp, TEXT("CoverHeavy")) || HasTagCI(Actor, Comp, TEXT("WW3_CoverHeavy")) || HasTagCI(Actor, Comp, TEXT("HeavyCover")))
    {
        return EWW3CoverLevel::Heavy;
    }
    if (HasTagCI(Actor, Comp, TEXT("CoverLight")) || HasTagCI(Actor, Comp, TEXT("WW3_CoverLight")) || HasTagCI(Actor, Comp, TEXT("LightCover")))
    {
        return EWW3CoverLevel::Light;
    }

    if (const AWW3CoverPropActor* CoverProp = Cast<AWW3CoverPropActor>(Actor))
    {
        return CoverProp->CoverLevel;
    }
    if (const AWW3Entity* Ent = Cast<AWW3Entity>(Actor))
    {
        return (Ent->IsBuilding() && Ent->IsAlive()) ? EWW3CoverLevel::Heavy : EWW3CoverLevel::None;
    }
    if (Actor->IsA(AWW3DebrisActor::StaticClass()))
    {
        return EWW3CoverLevel::Light;
    }
    if (IsExcludedGroundOrNonCover(Actor))
    {
        // Allow craters to grant light cover even though ground meshes are excluded
        const FString NameL = Actor->GetName().ToLower();
        return IsCraterLikeName(NameL) ? EWW3CoverLevel::Light : EWW3CoverLevel::None;
    }

    const FString Lower = GetMeshAndActorLowerName(Actor, Comp);
    if (Lower.Contains(TEXT("sandbag")) || Lower.Contains(TEXT("hesco")) || Lower.Contains(TEXT("jersey"))
        || Lower.Contains(TEXT("barrier")) || Lower.Contains(TEXT("wall")) || Lower.Contains(TEXT("bunker"))
        || Lower.Contains(TEXT("concrete")) || Lower.Contains(TEXT("fort")) || Lower.Contains(TEXT("container"))
        || Lower.Contains(TEXT("house")) || Lower.Contains(TEXT("building")) || Lower.Contains(TEXT("compound")))
    {
        return EWW3CoverLevel::Heavy;
    }
    if (Lower.Contains(TEXT("crate")) || Lower.Contains(TEXT("barrel")) || Lower.Contains(TEXT("drum"))
        || Lower.Contains(TEXT("wreck")) || Lower.Contains(TEXT("hulk")) || Lower.Contains(TEXT("debris"))
        || Lower.Contains(TEXT("crater")) || Lower.Contains(TEXT("fence")) || Lower.Contains(TEXT("pallet"))
        || Lower.Contains(TEXT("rubble")) || Lower.Contains(TEXT("rock")) || Lower.Contains(TEXT("car"))
        || Lower.Contains(TEXT("sedan")) || Lower.Contains(TEXT("bus")) || Lower.Contains(TEXT("truck")))
    {
        return EWW3CoverLevel::Light;
    }

    // Fallback size heuristic for blocking static props/walls
    FVector Origin, Extent;
    if (!TryGetActorBox2D(Actor, Origin, Extent)) return EWW3CoverLevel::None;
    const float SizeX = static_cast<float>(Extent.X) * 2.f;
    const float SizeY = static_cast<float>(Extent.Y) * 2.f;
    const float SizeZ = static_cast<float>(Extent.Z) * 2.f;
    const float MaxXY = FMath::Max(SizeX, SizeY);

    if (MaxXY > 3500.f || MaxXY < 35.f || SizeZ < 45.f || SizeZ < MaxXY * 0.08f)
    {
        return EWW3CoverLevel::None;
    }
    return (SizeZ >= 120.f) ? EWW3CoverLevel::Heavy : EWW3CoverLevel::Light;
}

EWW3CoverLevel FWW3CombatMechanics::EvaluateCoverAtWorld(
    const UWorld* World,
    const AActor* SelfActor,
    const FVector& UnitLoc,
    const FVector& ThreatLoc,
    bool bInDugout,
    bool bInGarrison)
{
    if (bInGarrison) return EWW3CoverLevel::Garrison;
    if (bInDugout)   return EWW3CoverLevel::Dugout;
    if (!World)      return EWW3CoverLevel::None;

    EWW3CoverLevel Best = EWW3CoverLevel::None;
    if (const UWW3CombatSubsystem* Combat = World->GetSubsystem<UWW3CombatSubsystem>())
    {
        Best = Combat->EvaluateCoverAt(UnitLoc, ThreatLoc, false, false);
        if (Best >= EWW3CoverLevel::Heavy)
        {
            return Best;
        }
    }

    const bool bHasThreat = !ThreatLoc.IsNearlyZero();
    const FVector ToThreat = bHasThreat ? (ThreatLoc - UnitLoc).GetSafeNormal2D() : FVector::ZeroVector;

    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WW3CoverEval), false);
    if (SelfActor) Params.AddIgnoredActor(SelfActor);

    const FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);
    const FCollisionShape Sphere = FCollisionShape::MakeSphere(WW3CombatConst::CoverEvalRadiusUU);
    if (World->OverlapMultiByObjectType(Overlaps, UnitLoc + FVector(0.f, 0.f, 70.f), FQuat::Identity, ObjParams, Sphere, Params))
    {
        for (const FOverlapResult& Ov : Overlaps)
        {
            AActor* Act = Ov.GetActor();
            if (!IsValid(Act) || Act == SelfActor) continue;
            const EWW3CoverLevel Lv = ClassifyStaticCoverActor(Act, Ov.GetComponent());
            if (static_cast<uint8>(Lv) <= static_cast<uint8>(Best)) continue;

            FVector BoxOrigin, BoxExtent;
            if (!TryGetActorBox2D(Act, BoxOrigin, BoxExtent)) continue;
            const FVector UnitToProp = (BoxOrigin - UnitLoc).GetSafeNormal2D();
            if (bHasThreat && !UnitToProp.IsNearlyZero())
            {
                const float BlockDot = static_cast<float>(FVector::DotProduct(UnitToProp, ToThreat));
                if (BlockDot < WW3CombatConst::CoverBlockDotMin) continue; // Flanked!
            }
            Best = Lv;
            if (Best >= EWW3CoverLevel::Heavy) break;
        }
    }
    return Best;
}

bool FWW3CombatMechanics::FindSnapCoverSlots(
    const UWorld* World,
    const AActor* SelfActor,
    const FVector& AnchorLoc,
    const FVector& ThreatDir2D,
    int32 MemberCount,
    float MaxSearchRadiusUU,
    FWW3CoverSnapResult& OutResult)
{
    OutResult = FWW3CoverSnapResult();
    if (!World) return false;

    const FVector SafeDir2D = (-ThreatDir2D).GetSafeNormal2D();
    float BestScore = -TNumericLimits<float>::Max();

    auto ConsiderCandidate = [&](const FVector& Center, float RadiusUU, const FVector& WallOutwardN, EWW3CoverLevel Lv)
    {
        float Score = 0.f;
        FVector SnapPos = FVector::ZeroVector;
        FVector SafeN = FVector::ForwardVector;
        if (ScoreCoverCandidate(Center, RadiusUU, WallOutwardN, Lv, AnchorLoc, SafeDir2D, MaxSearchRadiusUU, Score, SnapPos, SafeN))
        {
            if (Score > BestScore)
            {
                BestScore = Score;
                OutResult.bFoundCover = true;
                OutResult.Level = Lv;
                OutResult.SnapCenter = FVector(SnapPos.X, SnapPos.Y, AnchorLoc.Z);
                OutResult.SafeNormal = SafeN;
            }
        }
    };

    // 1. Authored AWW3CoverHint actors (exact directional cover walls)
    for (TActorIterator<AWW3CoverHint> It(const_cast<UWorld*>(World)); It; ++It)
    {
        const AWW3CoverHint* Hint = *It;
        if (!IsValid(Hint)) continue;
        const FVector HintLoc = Hint->GetActorLocation();
        if (FVector::DistSquared2D(AnchorLoc, HintLoc) > FMath::Square(MaxSearchRadiusUU + Hint->LengthUU * 0.5f)) continue;
        const FVector N = Hint->GetCoverNormal().GetSafeNormal2D();
        ConsiderCandidate(HintLoc, 45.f, N, Hint->CoverLevel);
        if (Hint->bBothSides)
        {
            ConsiderCandidate(HintLoc, 45.f, -N, Hint->CoverLevel);
        }
    }

    // 2. GameMode-registered cover props (sandbags, barriers, ruins, dugouts)
    if (const AWW3GameMode* GM = World->GetAuthGameMode<AWW3GameMode>())
    {
        for (const AWW3CoverPropActor* Prop : GM->CoverProps)
        {
            if (!IsValid(Prop)) continue;
            const FVector PropLoc = Prop->GetActorLocation();
            if (FVector::DistSquared2D(AnchorLoc, PropLoc) > FMath::Square(MaxSearchRadiusUU + 260.f)) continue;
            const FVector Fwd = Prop->GetActorForwardVector().GetSafeNormal2D();
            ConsiderCandidate(PropLoc, 65.f, Fwd, Prop->CoverLevel);
            ConsiderCandidate(PropLoc, 65.f, -Fwd, Prop->CoverLevel);
        }
    }

    // 3. Fallback: Tactix cover subsystem query if no direct hint/prop beat BestScore
    if (!OutResult.bFoundCover)
    {
        if (const UWW3CombatSubsystem* Combat = World->GetSubsystem<UWW3CombatSubsystem>())
        {
            const FVector ThreatPos = SafeDir2D.IsNearlyZero() ? FVector::ZeroVector : (AnchorLoc - SafeDir2D * 1800.f);
            FVector BestCovLoc = FVector::ZeroVector;
            if (Combat->FindBestCoverPosition(AnchorLoc, ThreatPos, MaxSearchRadiusUU, BestCovLoc))
            {
                const EWW3CoverLevel Lv = Combat->EvaluateCoverAt(BestCovLoc, ThreatPos, false, false);
                if (Lv != EWW3CoverLevel::None)
                {
                    OutResult.bFoundCover = true;
                    OutResult.Level = Lv;
                    OutResult.SnapCenter = FVector(BestCovLoc.X, BestCovLoc.Y, AnchorLoc.Z);
                    OutResult.SafeNormal = SafeDir2D.IsNearlyZero() ? FVector::ForwardVector : SafeDir2D;
                }
            }
        }
    }

    // 4. Static props / buildings with cover tag or size heuristic
    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WW3CoverSnap), false);
    if (SelfActor) Params.AddIgnoredActor(SelfActor);
    const FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);
    const FCollisionShape Sphere = FCollisionShape::MakeSphere(MaxSearchRadiusUU);
    if (World->OverlapMultiByObjectType(Overlaps, AnchorLoc + FVector(0.f, 0.f, 90.f), FQuat::Identity, ObjParams, Sphere, Params))
    {
        TSet<const AActor*> SeenActors;
        for (const FOverlapResult& Ov : Overlaps)
        {
            const AActor* Act = Ov.GetActor();
            if (!IsValid(Act) || Act == SelfActor || SeenActors.Contains(Act)) continue;
            SeenActors.Add(Act);

            const EWW3CoverLevel Lv = ClassifyStaticCoverActor(Act, Ov.GetComponent());
            if (Lv == EWW3CoverLevel::None) continue;

            FVector BoxOrigin, BoxExtent;
            if (!TryGetActorBox2D(Act, BoxOrigin, BoxExtent)) continue;
            const float RadiusUU = FMath::Clamp(static_cast<float>(FMath::Min(BoxExtent.X, BoxExtent.Y)), 35.f, 450.f);
            ConsiderCandidate(BoxOrigin, RadiusUU, FVector::ZeroVector, Lv);
        }
    }

    if (!OutResult.bFoundCover) return false;

    const int32 Count = FMath::Clamp(MemberCount, 1, 4);
    const FVector Tangent(-OutResult.SafeNormal.Y, OutResult.SafeNormal.X, 0.f);
    const FCollisionShape SlotCheckSphere = FCollisionShape::MakeSphere(32.f);
    auto IsSlotBlockedByProp = [&](const FVector& Pos) -> bool
    {
        TArray<FOverlapResult> SlotOverlaps;
        FCollisionQueryParams SlotQP(SCENE_QUERY_STAT(WW3CoverSlotClear), false);
        if (SelfActor) SlotQP.AddIgnoredActor(SelfActor);
        if (!World->OverlapMultiByObjectType(SlotOverlaps, Pos + FVector(0.f, 0.f, 58.f), FQuat::Identity, ObjParams, SlotCheckSphere, SlotQP))
        {
            return false;
        }
        for (const FOverlapResult& SOv : SlotOverlaps)
        {
            const AActor* HitAct = SOv.GetActor();
            if (!IsValid(HitAct) || HitAct == SelfActor || IsExcludedGroundOrNonCover(HitAct))
            {
                continue;
            }
            return true;
        }
        return false;
    };

    for (int32 i = 0; i < Count; ++i)
    {
        const float Centered = static_cast<float>(i) - 0.5f * static_cast<float>(Count - 1);
        FVector SlotWorld = OutResult.SnapCenter + Tangent * (Centered * WW3CombatConst::CoverSlotSpacingUU);
        if (IsSlotBlockedByProp(SlotWorld))
        {
            bool bCleared = false;
            for (const float PushCm : { 25.f, 50.f, 75.f })
            {
                const FVector Pushed = SlotWorld + OutResult.SafeNormal * PushCm;
                if (!IsSlotBlockedByProp(Pushed))
                {
                    SlotWorld = Pushed;
                    bCleared = true;
                    break;
                }
            }
            if (!bCleared)
            {
                // Still obstructed by adjacent barrel/crate: pull slightly toward SnapCenter and push +75 cm out
                const FVector PullDir = (OutResult.SnapCenter - SlotWorld).GetSafeNormal2D();
                SlotWorld = SlotWorld + OutResult.SafeNormal * 75.f + PullDir * 35.f;
            }
        }
        OutResult.MemberWorldSlots.Add(SlotWorld);
    }
    return true;
}

// ============================================================================
// 2. Damage, Suppression & Ballistics
// ============================================================================

float FWW3CombatMechanics::GetCoverDamageMultiplier(EWW3CoverLevel Cover, FName WeaponType, bool bMovingInOpen)
{
    const bool bHE = IsHEWeapon(WeaponType);
    switch (Cover)
    {
    case EWW3CoverLevel::Light:    return bHE ? WW3CombatConst::CoverLightHEDmgMult    : WW3CombatConst::CoverLightDmgMult;
    case EWW3CoverLevel::Heavy:    return bHE ? WW3CombatConst::CoverHeavyHEDmgMult    : WW3CombatConst::CoverHeavyDmgMult;
    case EWW3CoverLevel::Dugout:   return bHE ? WW3CombatConst::CoverDugoutHEDmgMult   : WW3CombatConst::CoverDugoutDmgMult;
    case EWW3CoverLevel::Garrison: return bHE ? WW3CombatConst::CoverGarrisonHEDmgMult : WW3CombatConst::CoverGarrisonDmgMult;
    default:                       return bMovingInOpen ? WW3CombatConst::CoverExposedMovingDmgMult : 1.00f;
    }
}

EWW3SuppressionState FWW3CombatMechanics::ClassifySuppression(float Suppression01)
{
    if (Suppression01 >= WW3CombatConst::PinnedThreshold)     return EWW3SuppressionState::Pinned;
    if (Suppression01 >= WW3CombatConst::SuppressedThreshold) return EWW3SuppressionState::Suppressed;
    return EWW3SuppressionState::None;
}

float FWW3CombatMechanics::GetSuppressionSpeedMultiplier(EWW3SuppressionState State)
{
    switch (State)
    {
    case EWW3SuppressionState::Pinned:     return WW3CombatConst::PinnedSpeedMult;
    case EWW3SuppressionState::Suppressed: return WW3CombatConst::SuppressedSpeedMult;
    default:                               return 1.0f;
    }
}

float FWW3CombatMechanics::GetSuppressionFireRateMultiplier(EWW3SuppressionState State)
{
    switch (State)
    {
    case EWW3SuppressionState::Pinned:     return WW3CombatConst::PinnedFireRateMult;
    case EWW3SuppressionState::Suppressed: return WW3CombatConst::SuppressedFireRateMult;
    default:                               return 1.0f;
    }
}

float FWW3CombatMechanics::GetWeaponSuppressionImpulse(FName WeaponType, FName UnitKey, FName UnitCls, float BaseDamage)
{
    const FString W = WeaponType.ToString().ToLower();
    const FString K = UnitKey.ToString().ToLower();
    const FString C = UnitCls.ToString().ToLower();

    const bool bIsMG = (W == TEXT("mg") || W == TEXT("hmg") || W == TEXT("lmg") || W == TEXT("saw") || W == TEXT("gpmg")
        || W == TEXT("auto") || W == TEXT("autocannon") || W == TEXT("aa")
        || K == TEXT("mg") || K == TEXT("hmg") || K == TEXT("lmg") || C == TEXT("mg") || C == TEXT("hmg"));
    if (bIsMG)
    {
        return FMath::Clamp(WW3CombatConst::SuppressionMGImpulse + BaseDamage * 0.002f, 0.22f, 0.42f);
    }
    if (IsHEWeapon(WeaponType) || W == TEXT("tank") || W == TEXT("cannon") || W == TEXT("shell") || W == TEXT("at") || W == TEXT("atgm"))
    {
        return FMath::Clamp(WW3CombatConst::SuppressionCannonImpulse + BaseDamage * 0.0015f, 0.24f, 0.55f);
    }
    return FMath::Clamp(WW3CombatConst::SuppressionRifleImpulse + BaseDamage * 0.0008f, 0.04f, 0.12f);
}

float FWW3CombatMechanics::ComputeAccuracyMultiplier(
    float DistUU,
    float MaxRangeUU,
    EWW3CoverLevel TargetCover,
    EWW3SuppressionState ShooterSup,
    bool bShooterMoving,
    bool bStabilizedTurret)
{
    const float SafeRange = FMath::Max(200.f, MaxRangeUU);
    const float Frac = FMath::Clamp(DistUU / SafeRange, 0.f, 1.25f);

    float RangeMult = 1.0f;
    if (Frac <= WW3CombatConst::AccCloseRangeFrac)
    {
        RangeMult = 1.0f;
    }
    else if (Frac <= WW3CombatConst::AccMidRangeFrac)
    {
        const float T = (Frac - WW3CombatConst::AccCloseRangeFrac) / (WW3CombatConst::AccMidRangeFrac - WW3CombatConst::AccCloseRangeFrac);
        RangeMult = FMath::Lerp(1.0f, WW3CombatConst::AccMidRangeMult, T);
    }
    else
    {
        const float T = FMath::Clamp((Frac - WW3CombatConst::AccMidRangeFrac) / (1.0f - WW3CombatConst::AccMidRangeFrac), 0.f, 1.f);
        RangeMult = FMath::Lerp(WW3CombatConst::AccMidRangeMult, WW3CombatConst::AccLongRangeMult, T);
    }

    float SupMult = 1.0f;
    if (ShooterSup == EWW3SuppressionState::Suppressed)  SupMult = WW3CombatConst::SuppressedAccuracyMult;
    else if (ShooterSup == EWW3SuppressionState::Pinned) SupMult = WW3CombatConst::PinnedAccuracyMult;

    const float MoveMult = bShooterMoving
        ? (bStabilizedTurret ? WW3CombatConst::AccShooterMovingTurretMult : WW3CombatConst::AccShooterMovingInfMult)
        : 1.0f;

    float CoverMult = 1.0f;
    if (TargetCover == EWW3CoverLevel::Light) CoverMult = WW3CombatConst::AccTargetLightCoverMult;
    else if (TargetCover >= EWW3CoverLevel::Heavy) CoverMult = WW3CombatConst::AccTargetHeavyCoverMult;

    return FMath::Clamp(RangeMult * SupMult * MoveMult * CoverMult, 0.15f, 1.0f);
}

// ============================================================================
// 3. Vehicle Directional Armor, Penetration, Deflection & Criticals
// ============================================================================

float FWW3CombatMechanics::GetVehicleBaseArmorRating(FName ArmorClass, FName UnitCls)
{
    const FString A = ArmorClass.ToString().ToLower();
    const FString C = UnitCls.ToString().ToLower();
    if (A == TEXT("heavy") || C == TEXT("tank") || C == TEXT("mbt") || C == TEXT("supertank"))
    {
        return WW3CombatConst::ArmorRatingHeavy;
    }
    if (A == TEXT("medium") || C == TEXT("ifv") || C == TEXT("apc") || C == TEXT("arty") || C == TEXT("spg") || C == TEXT("mlrs"))
    {
        return WW3CombatConst::ArmorRatingMedium;
    }
    return WW3CombatConst::ArmorRatingLight;
}

float FWW3CombatMechanics::GetWeaponPenetration(FName WeaponType, FName AttackerKey, FName AttackerCls)
{
    const FString W = WeaponType.ToString().ToLower();
    const FString K = AttackerKey.ToString().ToLower();
    const FString C = AttackerCls.ToString().ToLower();

    if (W == TEXT("at") || W == TEXT("atgm") || W == TEXT("rpg") || W == TEXT("missile") || W == TEXT("javelin")
        || K.Contains(TEXT("atgm")) || K.Contains(TEXT("rpg")) || C == TEXT("at"))
    {
        return 125.f;
    }
    if (W == TEXT("tank") || W == TEXT("ap") || W == TEXT("shell") || W == TEXT("cannon"))
    {
        return 115.f;
    }
    if (W == TEXT("arty") || W == TEXT("mortar") || W == TEXT("bb") || W == TEXT("bomb") || W == TEXT("rocket") || W == TEXT("boom"))
    {
        return 95.f;
    }
    if (W == TEXT("auto") || W == TEXT("autocannon") || C == TEXT("ifv"))
    {
        return 55.f;
    }
    if (W == TEXT("aa") || W == TEXT("sam"))
    {
        return 40.f;
    }
    if (W == TEXT("mg") || W == TEXT("hmg") || K == TEXT("mg") || K == TEXT("hmg"))
    {
        return 18.f;
    }
    if (W == TEXT("sniper") || K.Contains(TEXT("sniper")))
    {
        return 16.f;
    }
    return 8.f;
}

FWW3VehicleHitEval FWW3CombatMechanics::EvaluateVehicleHit(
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
    float IncomingBaseDamage)
{
    FWW3VehicleHitEval Eval;

    const FVector SafeIn = IncomingDirNorm.IsNearlyZero() ? FVector::ForwardVector : IncomingDirNorm.GetSafeNormal();
    const FVector ToAttacker2D = FVector(-SafeIn.X, -SafeIn.Y, 0.f).GetSafeNormal();
    const FVector Fwd2D = TargetFwd2D.GetSafeNormal2D().IsNearlyZero() ? FVector::ForwardVector : TargetFwd2D.GetSafeNormal2D();
    const FVector Right2D = TargetRight2D.GetSafeNormal2D().IsNearlyZero() ? FVector::RightVector : TargetRight2D.GetSafeNormal2D();

    const float DotFwd = static_cast<float>(FVector::DotProduct(Fwd2D, ToAttacker2D));
    const float DotRight = static_cast<float>(FVector::DotProduct(Right2D, ToAttacker2D));

    Eval.Arc = WW3CombatRules::ClassifyArmorArcFromToAttackerDot(DotFwd);
    Eval.HitZone = WW3CombatRules::GetArmorArcHitZoneName(Eval.Arc);

    const float ArcArmorMult = (Eval.Arc == EWW3ArmorArc::Front)
        ? WW3CombatConst::ArmorFrontEffectiveMult
        : ((Eval.Arc == EWW3ArmorArc::Side) ? WW3CombatConst::ArmorSideEffectiveMult : WW3CombatConst::ArmorRearEffectiveMult);

    const float BaseArmor = GetVehicleBaseArmorRating(TargetArmorClass, TargetUnitCls);
    Eval.EffectiveArmor = FMath::Max(10.f, BaseArmor * ArcArmorMult);
    Eval.WeaponPen = GetWeaponPenetration(WeaponType, AttackerKey, AttackerCls);

    // Surface normal for incidence / ricochet reflection spark
    FVector FaceNormal;
    if (Eval.Arc == EWW3ArmorArc::Front)
    {
        FaceNormal = (Fwd2D * 0.78f + FVector(0.f, 0.f, 0.62f)).GetSafeNormal();
    }
    else if (Eval.Arc == EWW3ArmorArc::Rear)
    {
        FaceNormal = (-Fwd2D * 0.94f + FVector(0.f, 0.f, 0.34f)).GetSafeNormal();
    }
    else
    {
        const float SideSign = (DotRight >= 0.f) ? 1.f : -1.f;
        FaceNormal = (Right2D * SideSign * 0.95f + FVector(0.f, 0.f, 0.31f)).GetSafeNormal();
    }

    const float CosInc = FMath::Clamp(static_cast<float>(FVector::DotProduct(-SafeIn, FaceNormal)), 0.05f, 1.0f);
    Eval.IncidenceDeg = FMath::RadiansToDegrees(FMath::Acos(CosInc));
    Eval.ReflectDir = (SafeIn - 2.f * FVector::DotProduct(SafeIn, FaceNormal) * FaceNormal).GetSafeNormal();

    const float ObliquePenalty = (Eval.IncidenceDeg > 55.f)
        ? FMath::Clamp((Eval.IncidenceDeg - 55.f) / 35.f * 0.25f, 0.f, 0.25f)
        : 0.f;

    float PenChance = 0.50f + ((Eval.WeaponPen - Eval.EffectiveArmor) / FMath::Max(Eval.EffectiveArmor, 20.f)) * 0.65f - ObliquePenalty;
    if (Eval.WeaponPen <= 20.f && BaseArmor >= WW3CombatConst::ArmorRatingHeavy)
    {
        // Small arms nearly always deflect off MBT armor
        const float Cap = (Eval.Arc == EWW3ArmorArc::Rear) ? 0.16f : ((Eval.Arc == EWW3ArmorArc::Side) ? 0.10f : 0.05f);
        PenChance = FMath::Min(PenChance, Cap);
    }
    Eval.PenChance = FMath::Clamp(PenChance, 0.05f, 0.98f);

    const float PenRoll = AWW3GameMode::SimRand01(World);
    if (PenRoll >= Eval.PenChance)
    {
        Eval.bDeflected = true;
        Eval.DamageMult = WW3CombatConst::DeflectedDamageMult;
        return Eval;
    }

    Eval.bDeflected = false;
    Eval.DamageMult = (Eval.Arc == EWW3ArmorArc::Front)
        ? WW3CombatConst::PenFrontDmgMult
        : ((Eval.Arc == EWW3ArmorArc::Side) ? WW3CombatConst::PenSideDmgMult : WW3CombatConst::PenRearDmgMult);

    // Critical hit roll on meaningful penetrating hits
    if (IncomingBaseDamage * Eval.DamageMult >= WW3CombatConst::CritMinPenDamage && Eval.WeaponPen >= 35.f)
    {
        float CritChance = (Eval.Arc == EWW3ArmorArc::Rear)
            ? WW3CombatConst::CritChanceRear
            : ((Eval.Arc == EWW3ArmorArc::Side) ? WW3CombatConst::CritChanceSide : WW3CombatConst::CritChanceFront);
        if (TargetHealthRatio < 0.60f)
        {
            CritChance += WW3CombatConst::CritLowHPBonusChance;
        }
        if (AWW3GameMode::SimRand01(World) < CritChance)
        {
            TArray<EWW3VehicleCritType, TInlineAllocator<8>> Pool;
            auto AddIfMissing = [&](EWW3VehicleCritType C, int32 Weight)
            {
                if ((ExistingCritsMask & WW3CombatConst::CritBit(C)) == 0)
                {
                    for (int32 w = 0; w < Weight; ++w) Pool.Add(C);
                }
            };
            if (Eval.Arc == EWW3ArmorArc::Rear)
            {
                AddIfMissing(EWW3VehicleCritType::EngineDamaged, 3);
                AddIfMissing(EWW3VehicleCritType::Immobilized, 2);
                AddIfMissing(EWW3VehicleCritType::DriverKilled, 1);
                AddIfMissing(EWW3VehicleCritType::MainGunDestroyed, 1);
            }
            else if (Eval.Arc == EWW3ArmorArc::Front)
            {
                AddIfMissing(EWW3VehicleCritType::DriverKilled, 2);
                AddIfMissing(EWW3VehicleCritType::MainGunDestroyed, 2);
                AddIfMissing(EWW3VehicleCritType::Immobilized, 1);
                AddIfMissing(EWW3VehicleCritType::EngineDamaged, 1);
            }
            else
            {
                AddIfMissing(EWW3VehicleCritType::Immobilized, 2);
                AddIfMissing(EWW3VehicleCritType::EngineDamaged, 2);
                AddIfMissing(EWW3VehicleCritType::MainGunDestroyed, 1);
                AddIfMissing(EWW3VehicleCritType::DriverKilled, 1);
            }

            if (Pool.Num() > 0)
            {
                const int32 Pick = AWW3GameMode::SimRandInt(World, 0, Pool.Num() - 1);
                Eval.InflictedCrit = Pool[Pick];
            }
        }
    }
    return Eval;
}

FString FWW3CombatMechanics::GetVehicleCritLabel(EWW3VehicleCritType Crit)
{
    switch (Crit)
    {
    case EWW3VehicleCritType::EngineDamaged:    return TEXT("Engine Damaged");
    case EWW3VehicleCritType::Immobilized:      return TEXT("Immobilized");
    case EWW3VehicleCritType::MainGunDestroyed: return TEXT("Main Gun Destroyed");
    case EWW3VehicleCritType::DriverKilled:     return TEXT("Driver Killed");
    default:                                    return FString();
    }
}

// ============================================================================
// 4. Garrison Helpers
// ============================================================================

bool FWW3CombatMechanics::IsGarrisonableActor(const AActor* Actor, int32* OutCapacity)
{
    if (!IsValid(Actor)) return false;

    if (Actor->GetClass()->ImplementsInterface(UWW3Garrisonable::StaticClass()))
    {
        const int32 Cap = FMath::Max(0, IWW3Garrisonable::Execute_GetGarrisonCapacity(const_cast<AActor*>(Actor)));
        if (OutCapacity) *OutCapacity = Cap > 0 ? Cap : ComputeActorGarrisonCapacity(Actor);
        return true;
    }

    if (Actor->ActorHasTag(TEXT("Garrisonable")) || Actor->ActorHasTag(TEXT("WW3_Garrisonable")))
    {
        if (OutCapacity) *OutCapacity = ComputeActorGarrisonCapacity(Actor);
        return true;
    }

    if (const AWW3Entity* Ent = Cast<AWW3Entity>(Actor))
    {
        if (Ent->IsBuilding() && Ent->IsAlive() && Ent->bConstructed)
        {
            if (OutCapacity) *OutCapacity = ComputeActorGarrisonCapacity(Actor);
            return true;
        }
    }

    // Authored static houses/compounds tagged or named appropriately
    if (Actor->IsA(AStaticMeshActor::StaticClass()) && !IsExcludedGroundOrNonCover(Actor))
    {
        const FString Lower = GetMeshAndActorLowerName(Actor, nullptr);
        if (Lower.Contains(TEXT("house")) || Lower.Contains(TEXT("villa")) || Lower.Contains(TEXT("bunker"))
            || Lower.Contains(TEXT("barracks")) || Lower.Contains(TEXT("compound_bld")) || Lower.Contains(TEXT("garrison")))
        {
            if (OutCapacity) *OutCapacity = ComputeActorGarrisonCapacity(Actor);
            return true;
        }
    }
    return false;
}

int32 FWW3CombatMechanics::ComputeActorGarrisonCapacity(const AActor* Actor)
{
    if (!IsValid(Actor)) return 0;
    if (Actor->GetClass()->ImplementsInterface(UWW3Garrisonable::StaticClass()))
    {
        const int32 IfaceCap = IWW3Garrisonable::Execute_GetGarrisonCapacity(const_cast<AActor*>(Actor));
        if (IfaceCap > 0) return IfaceCap;
    }

    FVector Origin, Extent;
    if (!TryGetActorBox2D(Actor, Origin, Extent)) return 2;

    const float AreaM2 = (static_cast<float>(Extent.X) * 2.f * static_cast<float>(Extent.Y) * 2.f) / 10000.f;
    if (AreaM2 < 45.f)  return 1;
    if (AreaM2 < 130.f) return 2;
    if (AreaM2 < 280.f) return 3;
    return 4;
}

float FWW3CombatMechanics::GetActorFootprintRadiusUU(const AActor* Actor)
{
    FVector Origin, Extent;
    if (!TryGetActorBox2D(Actor, Origin, Extent)) return 260.f;
    return FMath::Clamp(static_cast<float>(FMath::Max(Extent.X, Extent.Y)), 140.f, 1200.f);
}

// ============================================================================
// 5. HUD World Text Helper
// ============================================================================

void FWW3CombatMechanics::PushCombatWorldText(
    UWorld* World,
    const FVector& WorldLoc,
    const FString& Text,
    const FLinearColor& Color,
    float Duration)
{
    if (!World || Text.IsEmpty()) return;
    if (APlayerController* PC = World->GetFirstPlayerController())
    {
        if (AWW3HUD* HUD = Cast<AWW3HUD>(PC->GetHUD()))
        {
            HUD->PushWorldText(WorldLoc, FText::FromString(Text), Color, Duration);
        }
    }
}
