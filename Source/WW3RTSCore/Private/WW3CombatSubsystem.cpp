#include "WW3CombatSubsystem.h"
#include "WW3RTSCoreModule.h"

void UWW3CombatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetCombat();
}

void UWW3CombatSubsystem::Deinitialize()
{
    ResetCombat();
    Super::Deinitialize();
}

void UWW3CombatSubsystem::ResetCombat()
{
    for (FCoverMeta& M : CoverEntries)
    {
        if (M.bValid)
        {
            CoverSystem.Unregister(M.Handle);
            M.bValid = false;
        }
    }
    CoverEntries.Reset();
}

int32 UWW3CombatSubsystem::RegisterCoverPoint(const FVector& Location, const FVector& CoverNormal, EWW3CoverLevel Level)
{
    Tactix::FTactixCoverPoint Pt;
    Pt.Position = Tactix::FTactixVec3(Location.X, Location.Y, Location.Z);
    const FVector N = CoverNormal.GetSafeNormal2D();
    Pt.Normal = Tactix::FTactixVec3(N.X, N.Y, 0.f);
    Pt.Height = (Level == EWW3CoverLevel::Heavy || Level == EWW3CoverLevel::Garrison)
        ? Tactix::ETactixCoverHeight::High
        : Tactix::ETactixCoverHeight::Low;

    auto H = CoverSystem.Register(Pt);
    FCoverMeta Meta;
    Meta.Handle = H;
    Meta.Location = Location;
    Meta.Normal = N;
    Meta.Level = Level;
    Meta.bValid = H.IsValid();
    return CoverEntries.Add(Meta);
}

void UWW3CombatSubsystem::UnregisterCoverPoint(int32 CoverHandleIndex)
{
    if (CoverEntries.IsValidIndex(CoverHandleIndex) && CoverEntries[CoverHandleIndex].bValid)
    {
        CoverSystem.Unregister(CoverEntries[CoverHandleIndex].Handle);
        CoverEntries[CoverHandleIndex].bValid = false;
    }
}

EWW3CoverLevel UWW3CombatSubsystem::EvaluateCoverAt(const FVector& UnitLoc, const FVector& ThreatLoc, bool bInDugout, bool bInGarrison) const
{
    if (bInGarrison) return EWW3CoverLevel::Garrison;
    if (bInDugout)   return EWW3CoverLevel::Dugout;

    constexpr float CoverCheckRadiusSq = 380.f * 380.f;
    const bool bHasThreat = !ThreatLoc.IsNearlyZero();
    const FVector ToThreat = bHasThreat ? (ThreatLoc - UnitLoc).GetSafeNormal2D() : FVector::ZeroVector;

    EWW3CoverLevel Best = EWW3CoverLevel::None;
    for (const FCoverMeta& M : CoverEntries)
    {
        if (!M.bValid) continue;
        if (FVector::DistSquared2D(UnitLoc, M.Location) > CoverCheckRadiusSq) continue;

        // Directional check: cover normal points toward threat (or omnidirectional if zero normal)
        if (bHasThreat && !M.Normal.IsNearlyZero())
        {
            const float Align = FVector::DotProduct(M.Normal, ToThreat);
            if (Align < 0.25f) continue; // Flanked! CoH3 flanking bypasses directional cover
        }
        if (static_cast<uint8>(M.Level) > static_cast<uint8>(Best))
        {
            Best = M.Level;
        }
    }
    return Best;
}

bool UWW3CombatSubsystem::FindBestCoverPosition(const FVector& FromLoc, const FVector& ThreatLoc, float MaxRangeUU, FVector& OutCoverLoc) const
{
    Tactix::FTactixCoverSystem<1024>::FQuery Q;
    Q.FromPosition = Tactix::FTactixVec3(FromLoc.X, FromLoc.Y, FromLoc.Z);
    Q.ThreatPosition = Tactix::FTactixVec3(ThreatLoc.X, ThreatLoc.Y, ThreatLoc.Z);
    Q.MaxRange = MaxRangeUU;
    Q.MinBlockDot = 0.2f;
    Q.bExcludeClaimed = false;

    const auto BestH = CoverSystem.QueryBest(Q);
    if (const Tactix::FTactixCoverPoint* Pt = CoverSystem.Get(BestH))
    {
        OutCoverLoc = FVector(Pt->Position.X, Pt->Position.Y, Pt->Position.Z);
        return true;
    }
    return false;
}

float UWW3CombatSubsystem::GetCoverDamageMultiplier(EWW3CoverLevel Cover, FName WeaponType)
{
    // Heavy HE / artillery / flame partially bypass light cover (CoH3 realism)
    const bool bBypass = (WeaponType == TEXT("arty") || WeaponType == TEXT("flame") || WeaponType == TEXT("he"));
    switch (Cover)
    {
        case EWW3CoverLevel::Light:    return bBypass ? 0.90f : 0.72f;
        case EWW3CoverLevel::Heavy:    return bBypass ? 0.78f : 0.48f;
        case EWW3CoverLevel::Dugout:   return bBypass ? 0.65f : 0.40f;
        case EWW3CoverLevel::Garrison: return bBypass ? 0.70f : 0.35f;
        default:                       return 1.00f;
    }
}

float UWW3CombatSubsystem::GetCoverSuppressionMultiplier(EWW3CoverLevel Cover)
{
    switch (Cover)
    {
        case EWW3CoverLevel::Light:    return 0.65f;
        case EWW3CoverLevel::Heavy:    return 0.30f;
        case EWW3CoverLevel::Dugout:   return 0.15f;
        case EWW3CoverLevel::Garrison: return 0.10f;
        default:                       return 1.00f;
    }
}

EWW3SuppressionState UWW3CombatSubsystem::ClassifySuppression(float Suppression01)
{
    if (Suppression01 >= PinnedThreshold)     return EWW3SuppressionState::Pinned;
    if (Suppression01 >= SuppressedThreshold) return EWW3SuppressionState::Suppressed;
    return EWW3SuppressionState::None;
}

float UWW3CombatSubsystem::GetSuppressionSpeedMultiplier(EWW3SuppressionState State)
{
    switch (State)
    {
        case EWW3SuppressionState::Pinned:     return 0.12f;
        case EWW3SuppressionState::Suppressed: return 0.52f;
        default:                               return 1.00f;
    }
}

float UWW3CombatSubsystem::GetSuppressionFireRateMultiplier(EWW3SuppressionState State)
{
    switch (State)
    {
        case EWW3SuppressionState::Pinned:     return 0.35f;
        case EWW3SuppressionState::Suppressed: return 0.68f;
        default:                               return 1.00f;
    }
}

float UWW3CombatSubsystem::GetWeaponSuppressionImpulse(FName WeaponType, float BaseDamage)
{
    if (WeaponType == TEXT("mg") || WeaponType == TEXT("autocannon") || WeaponType == TEXT("aa"))
    {
        return FMath::Clamp(0.14f + BaseDamage * 0.002f, 0.12f, 0.38f);
    }
    if (WeaponType == TEXT("arty") || WeaponType == TEXT("rocket") || WeaponType == TEXT("shell"))
    {
        return FMath::Clamp(0.22f + BaseDamage * 0.0015f, 0.18f, 0.45f);
    }
    if (WeaponType == TEXT("rifle") || WeaponType == TEXT("sniper"))
    {
        return FMath::Clamp(0.05f + BaseDamage * 0.001f, 0.04f, 0.15f);
    }
    return 0.06f;
}
