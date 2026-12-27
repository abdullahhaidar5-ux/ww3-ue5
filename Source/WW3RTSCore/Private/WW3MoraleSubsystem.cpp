#include "WW3MoraleSubsystem.h"

void UWW3MoraleSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ActiveBuffs.Reset();
    RecentCasualties.Reset();
    FMemory::Memzero(RecentCasualtyCountByTeam, sizeof(RecentCasualtyCountByTeam));
    CasualtyWriteCursor = 0;
}

void UWW3MoraleSubsystem::Deinitialize()
{
    ActiveBuffs.Reset();
    RecentCasualties.Reset();
    FMemory::Memzero(RecentCasualtyCountByTeam, sizeof(RecentCasualtyCountByTeam));
    CasualtyWriteCursor = 0;
    Super::Deinitialize();
}

EWW3MoraleDoctrine UWW3MoraleSubsystem::ResolveDoctrine(FName MoraleKey)
{
    if (MoraleKey == TEXT("zeal")) return EWW3MoraleDoctrine::Zealous;
    if (MoraleKey == TEXT("prof") || MoraleKey == TEXT("pro")) return EWW3MoraleDoctrine::Professional;
    if (MoraleKey == TEXT("fire")) return EWW3MoraleDoctrine::FirepowerReliant;
    return EWW3MoraleDoctrine::HomeDefenders;
}

FWW3MoraleDoctrineProfile UWW3MoraleSubsystem::GetDoctrineProfile(EWW3MoraleDoctrine Doctrine)
{
    FWW3MoraleDoctrineProfile P;
    switch (Doctrine)
    {
        case EWW3MoraleDoctrine::Zealous:
            P.RoutThreshold         = 0.0f;
            P.RoutThresholdInSupply = 0.0f;
            P.Courage               = 1.60f;
            P.LossMult              = 0.20f;
            P.ArtillerySuppMult     = 1.0f;
            P.OfficerRallyMult      = 1.0f;
            P.LonePenalty           = 1.0f;
            P.DamageTakenMult       = 1.07f;
            break;
        case EWW3MoraleDoctrine::Professional:
            P.RoutThreshold         = 0.15f;
            P.RoutThresholdInSupply = 0.15f;
            P.Courage               = 1.25f;
            P.LossMult              = 1.30f;
            P.ArtillerySuppMult     = 0.70f;
            P.OfficerRallyMult      = 1.90f;
            P.LonePenalty           = 1.0f;
            P.DamageTakenMult       = 1.00f;
            break;
        case EWW3MoraleDoctrine::FirepowerReliant:
            P.RoutThreshold         = 0.25f;
            P.RoutThresholdInSupply = 0.25f;
            P.Courage               = 0.85f;
            P.LossMult              = 1.15f;
            P.ArtillerySuppMult     = 1.0f;
            P.OfficerRallyMult      = 1.0f;
            P.LonePenalty           = 1.50f;
            P.DamageTakenMult       = 0.95f;
            break;
        case EWW3MoraleDoctrine::HomeDefenders:
        default:
            P.RoutThreshold         = 0.20f;
            P.RoutThresholdInSupply = 0.08f;
            P.Courage               = 1.00f;
            P.LossMult              = 1.00f;
            P.ArtillerySuppMult     = 1.0f;
            P.OfficerRallyMult      = 1.0f;
            P.LonePenalty           = 1.0f;
            P.DamageTakenMult       = 1.00f;
            break;
    }
    return P;
}

bool UWW3MoraleSubsystem::ShouldUnitRout(EWW3MoraleDoctrine Doctrine, float CurrentMorale01, bool bInSupplyArea, bool bInLeaderAura, bool bFearlessBuffActive) const
{
    // HARD SPEC INVARIANT: Zealous factions NEVER rout in any mode
    if (Doctrine == EWW3MoraleDoctrine::Zealous) return false;
    if (bInLeaderAura || bFearlessBuffActive) return false;

    const FWW3MoraleDoctrineProfile Profile = GetDoctrineProfile(Doctrine);
    const float Threshold = bInSupplyArea ? Profile.RoutThresholdInSupply : Profile.RoutThreshold;
    return CurrentMorale01 <= Threshold;
}

float UWW3MoraleSubsystem::GetMoraleDamageMultiplier(EWW3MoraleDoctrine Doctrine, float CurrentMorale01, int32 NearbyFallenCount, bool bInLeaderAura, bool bFearlessBuffActive) const
{
    float Mult = 1.f;
    if (Doctrine == EWW3MoraleDoctrine::Zealous)
    {
        // Fervor rises as comrades fall (+7% per fallen nearby, capped at +35%)
        Mult += FMath::Min(0.35f, NearbyFallenCount * 0.07f);
    }
    else if (Doctrine == EWW3MoraleDoctrine::FirepowerReliant)
    {
        Mult += 0.08f; // Stronger coordinated fire support
    }
    if (bInLeaderAura) Mult += 0.15f;
    if (bFearlessBuffActive) Mult += 0.15f;
    if (CurrentMorale01 < 0.30f && Doctrine != EWW3MoraleDoctrine::Zealous)
    {
        Mult *= 0.85f;
    }
    return Mult;
}

TArray<FWW3LeaderAbilityDef> UWW3MoraleSubsystem::GetLeaderAbilitiesForFaction(FName FactionKey) const
{
    TArray<FWW3LeaderAbilityDef> Out;
    if (FactionKey == TEXT("IR") || FactionKey == TEXT("RS") || FactionKey == TEXT("DW") || FactionKey == TEXT("RV") || FactionKey == TEXT("OB"))
    {
        FWW3LeaderAbilityDef A;
        A.Key = TEXT("steadfast"); A.Name = TEXT("Steadfast"); A.Description = TEXT("Nearby squads gain fearless resolve & +25% fire rate for 18s");
        A.CooldownSec = 55.f; A.DurationSec = 18.f; A.RadiusUU = 3600.f; A.DamageBonus = 0.25f; A.bGrantsFearless = true;
        Out.Add(A);

        FWW3LeaderAbilityDef B;
        B.Key = TEXT("call_to_arms"); B.Name = TEXT("Call to Arms"); B.Description = TEXT("Rally all forces in sector: +35% damage & suppression immunity for 14s");
        B.CooldownSec = 85.f; B.DurationSec = 14.f; B.RadiusUU = 4800.f; B.DamageBonus = 0.35f; B.bGrantsFearless = true;
        Out.Add(B);
    }
    else if (FactionKey == TEXT("KP"))
    {
        FWW3LeaderAbilityDef A;
        A.Key = TEXT("guidance"); A.Name = TEXT("On-the-Spot Guidance"); A.Description = TEXT("Production & combat fervor +30% in sector for 20s");
        A.CooldownSec = 60.f; A.DurationSec = 20.f; A.RadiusUU = 3800.f; A.DamageBonus = 0.30f; A.bGrantsFearless = true;
        Out.Add(A);
    }
    else
    {
        FWW3LeaderAbilityDef A;
        A.Key = TEXT("rally_cmd"); A.Name = TEXT("Tactical Rally"); A.Description = TEXT("Restore morale, clear suppression & +20% accuracy for 15s");
        A.CooldownSec = 60.f; A.DurationSec = 15.f; A.RadiusUU = 3400.f; A.DamageBonus = 0.20f; A.bGrantsFearless = true;
        Out.Add(A);
    }
    return Out;
}

void UWW3MoraleSubsystem::TriggerLeaderBuff(int32 TeamId, const FVector& Center, float RadiusUU, float DurationSec, float DamageBonus, bool bFearless)
{
    FActiveLeaderBuff B;
    B.TeamId = TeamId;
    B.Center = Center;
    B.RadiusSq = FMath::Square(RadiusUU);
    B.TimeRemaining = DurationSec;
    B.DamageBonus = DamageBonus;
    B.bFearless = bFearless;
    ActiveBuffs.Add(B);
}

void UWW3MoraleSubsystem::TickLeaderBuffs(float DeltaSeconds)
{
    for (int32 i = ActiveBuffs.Num() - 1; i >= 0; --i)
    {
        ActiveBuffs[i].TimeRemaining -= DeltaSeconds;
        if (ActiveBuffs[i].TimeRemaining <= 0.f) ActiveBuffs.RemoveAtSwap(i);
    }
    for (int32 i = RecentCasualties.Num() - 1; i >= 0; --i)
    {
        RecentCasualties[i].Age += DeltaSeconds;
        if (RecentCasualties[i].Age > 25.f)
        {
            const int32 Tid = RecentCasualties[i].TeamId;
            if (Tid >= 0 && Tid < 8 && RecentCasualtyCountByTeam[Tid] > 0) --RecentCasualtyCountByTeam[Tid];
            RecentCasualties.RemoveAtSwap(i);
        }
    }
}

bool UWW3MoraleSubsystem::IsTeamLocationBuffed(int32 TeamId, const FVector& Loc, float& OutDamageBonus, bool& OutFearless) const
{
    OutDamageBonus = 0.f;
    OutFearless = false;
    if (ActiveBuffs.IsEmpty()) return false;
    bool bAny = false;
    for (const FActiveLeaderBuff& B : ActiveBuffs)
    {
        if (B.TeamId == TeamId && FVector::DistSquared2D(Loc, B.Center) <= B.RadiusSq)
        {
            OutDamageBonus = FMath::Max(OutDamageBonus, B.DamageBonus);
            OutFearless = OutFearless || B.bFearless;
            bAny = true;
        }
    }
    return bAny;
}

void UWW3MoraleSubsystem::RecordFriendlyCasualty(int32 TeamId, const FVector& Loc)
{
    FRecentCasualty C;
    C.TeamId = TeamId;
    C.Loc = Loc;
    C.Age = 0.f;
    if (RecentCasualties.Num() < 128)
    {
        RecentCasualties.Add(C);
    }
    else
    {
        const int32 Idx = CasualtyWriteCursor % 128;
        const int32 OldTid = RecentCasualties[Idx].TeamId;
        if (OldTid >= 0 && OldTid < 8 && RecentCasualtyCountByTeam[OldTid] > 0) --RecentCasualtyCountByTeam[OldTid];
        RecentCasualties[Idx] = C;
        CasualtyWriteCursor = (Idx + 1) % 128;
    }
    if (TeamId >= 0 && TeamId < 8) ++RecentCasualtyCountByTeam[TeamId];
}

int32 UWW3MoraleSubsystem::CountRecentFriendlyCasualtiesNear(int32 TeamId, const FVector& Loc, float RadiusUU) const
{
    if (RecentCasualties.IsEmpty()) return 0;
    if (TeamId >= 0 && TeamId < 8 && RecentCasualtyCountByTeam[TeamId] <= 0) return 0;
    const float R2 = FMath::Square(RadiusUU);
    int32 Count = 0;
    for (const FRecentCasualty& C : RecentCasualties)
    {
        if (C.TeamId == TeamId && FVector::DistSquared2D(C.Loc, Loc) <= R2) ++Count;
    }
    return Count;
}
