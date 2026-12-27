#include "WW3TechAndPerkSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "WW3SpecDatabase.h"
#include <initializer_list>

namespace
{
    constexpr uint8 BlocBitAxis        = WW3BlocMask::RES;
    constexpr uint8 BlocBitWest        = WW3BlocMask::WST;
    constexpr uint8 BlocBitEurasian    = WW3BlocMask::EUR;
    constexpr uint8 BlocBitIndoPacific = WW3BlocMask::IND;
    constexpr uint8 BlocBitMiddleEast  = WW3BlocMask::MEC;
    constexpr uint8 BlocBitAll         = WW3BlocMask::All;

    constexpr int32 DefaultGeneralRankThresholds[] = { 0, 2500, 7000, 14000, 24000, 38000, 56000, 80000, 110000 };

    static const TCHAR* CanonicalGeneralPowerKeys[] = {
        TEXT("bounty"),
        TEXT("recon"),
        TEXT("repair"),
        TEXT("para"),
        TEXT("barrage"),
        TEXT("mil"),
        TEXT("smug"),
        TEXT("bb"),
        TEXT("nat")
    };

    bool ContainsAnyToken(const FString& Text, std::initializer_list<const TCHAR*> Tokens)
    {
        for (const TCHAR* Token : Tokens)
        {
            if (Text.Contains(Token, ESearchCase::IgnoreCase))
            {
                return true;
            }
        }
        return false;
    }

    uint64 HashLowerAsciiString(const FString& Str)
    {
        uint64 H = 14695981039346656037ULL;
        for (TCHAR Ch : Str)
        {
            const TCHAR Lower = FChar::ToLower(Ch);
            H ^= static_cast<uint64>(static_cast<uint16>(Lower));
            H *= 1099511628211ULL;
        }
        return H;
    }
}

void UWW3TechAndPerkSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    BuildPerkCatalog();
    ResetAllTeams(2);
}

void UWW3TechAndPerkSubsystem::Deinitialize()
{
    TeamStates.Reset();
    PerkCatalog.Reset();
    Super::Deinitialize();
}

void UWW3TechAndPerkSubsystem::BuildPerkCatalog()
{
    PerkCatalog.Reset();
    PerkCatalog.Reserve(12);

    auto AddPerk = [this](EWW3CommanderPerkId Id, FName Key, const TCHAR* Name, const TCHAR* Desc,
                          int32 ReqTier, int32 GPCost, int32 FundsCost, float Cooldown, bool bPassive, uint8 BlocMask)
    {
        FWW3CommanderPerkDef Def;
        Def.PerkId              = Id;
        Def.Key                 = Key;
        Def.DisplayName         = Name;
        Def.Description         = Desc;
        Def.RequiredTechTier    = ReqTier;
        Def.GeneralPointCost    = GPCost;
        Def.ActivationFundsCost = FundsCost;
        Def.CooldownSec         = Cooldown;
        Def.bPassive            = bPassive;
        Def.BlocMask            = BlocMask;
        PerkCatalog.Add(Def);
    };

    AddPerk(EWW3CommanderPerkId::CashBounty15Pct, TEXT("cash_bounty"),
            TEXT("War Spoils Bounty"),
            TEXT("Passive: Earn 15% of destroyed enemy unit and building value directly in funds."),
            1, 1, 0, 0.f, true, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::OrbitalReconScan, TEXT("orbital_recon"),
            TEXT("Orbital Recon Sweep"),
            TEXT("Active: Reveals fog of war and stealth units across a 3200 UU target sector for 20s."),
            1, 1, 250, 55.f, false, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::TunnelAmbushDeploy, TEXT("tunnel_ambush"),
            TEXT("Tunnel Ambush Cell"),
            TEXT("Active (Axis): Emerges a stealth infantry and ATGM ambush squad at the target sector."),
            1, 1, 350, 70.f, false, BlocBitAxis);

    AddPerk(EWW3CommanderPerkId::FPVDroneSwarm, TEXT("fpv_drone_swarm"),
            TEXT("FPV Loitering Swarm"),
            TEXT("Active: Launches 6 precision loitering FPV strike drones into the designated target zone."),
            2, 1, 400, 65.f, false, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::EWBlackoutPulse, TEXT("ew_blackout"),
            TEXT("EW Blackout Pulse"),
            TEXT("Active: Jams enemy radar, SAM sites, and vehicle fire control within 2400 UU for 12s."),
            2, 1, 450, 80.f, false, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::FieldSalvageRecovery, TEXT("field_salvage"),
            TEXT("Field Salvage & Repair"),
            TEXT("Passive + Active: Recovers 25% of friendly vehicle wreck value; activate for rapid area repair burst."),
            1, 1, 300, 60.f, false, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::MobileIronDome, TEXT("mobile_iron_dome"),
            TEXT("Mobile Iron Dome"),
            TEXT("Active (West / Indo-Pacific / Middle East): Deploys a 25s point-defense dome intercepting incoming rockets and missiles."),
            2, 1, 500, 90.f, false, static_cast<uint8>(BlocBitWest | BlocBitIndoPacific | BlocBitMiddleEast));

    AddPerk(EWW3CommanderPerkId::PrecisionCruiseSalvo, TEXT("cruise_salvo"),
            TEXT("Precision Cruise Salvo"),
            TEXT("Active: Calls in a high-penetration anti-armor cruise missile volley on hardened targets."),
            3, 2, 650, 110.f, false, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::FortifiedTownGarrisons, TEXT("fortified_towns"),
            TEXT("Fortified Town Garrisons"),
            TEXT("Passive: +65% Town HP, +25% territorial town income, and reinforced urban garrisons."),
            2, 1, 0, 0.f, true, BlocBitAll);

    AddPerk(EWW3CommanderPerkId::MassConscription, TEXT("mass_conscription"),
            TEXT("Mass Conscription"),
            TEXT("Passive (Axis / Eurasian): +45% infantry training speed and -20% infantry recruitment cost."),
            1, 1, 0, 0.f, true, static_cast<uint8>(BlocBitAxis | BlocBitEurasian));

    AddPerk(EWW3CommanderPerkId::ArmoredSpearhead, TEXT("armored_spearhead"),
            TEXT("Armored Spearhead"),
            TEXT("Passive (West / Eurasian / Middle East): +18% armor penetration, +15% vehicle speed, and +12% armored HP."),
            2, 1, 0, 0.f, true, static_cast<uint8>(BlocBitWest | BlocBitEurasian | BlocBitMiddleEast));

    AddPerk(EWW3CommanderPerkId::ArtilleryOverwatch, TEXT("artillery_overwatch"),
            TEXT("Artillery Overwatch"),
            TEXT("Passive: +18% artillery and rocket range with coordinated counter-battery targeting."),
            3, 2, 0, 0.f, true, BlocBitAll);
}

void UWW3TechAndPerkSubsystem::ResetAllTeams(int32 NumTeams)
{
    if (PerkCatalog.Num() == 0)
    {
        BuildPerkCatalog();
    }

    const int32 ClampedTeams = FMath::Clamp(NumTeams, 1, 8);
    TeamStates.Reset();
    TeamStates.SetNum(ClampedTeams);
    for (FWW3TeamTechState& State : TeamStates)
    {
        State = FWW3TeamTechState();
        State.bModsDirty = true;
    }
}

void UWW3TechAndPerkSubsystem::EnsureTeamIndex(int32 TeamId)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        return;
    }
    if (TeamId >= TeamStates.Num())
    {
        const int32 OldNum = TeamStates.Num();
        TeamStates.SetNum(TeamId + 1);
        for (int32 i = OldNum; i < TeamStates.Num(); ++i)
        {
            TeamStates[i] = FWW3TeamTechState();
            TeamStates[i].bModsDirty = true;
        }
    }
}

void UWW3TechAndPerkSubsystem::ConfigureTeamBloc(int32 TeamId, uint8 BlocIndex)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        return;
    }
    EnsureTeamIndex(TeamId);
    TeamStates[TeamId].BlocIndex = WW3BlocMask::ClampBlocIndex(BlocIndex);
}

uint8 UWW3TechAndPerkSubsystem::GetTeamBlocIndex(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? WW3BlocMask::ClampBlocIndex(TeamStates[TeamId].BlocIndex) : 0u;
}

void UWW3TechAndPerkSubsystem::TickCooldowns(float FixedDt)
{
    if (FixedDt <= 0.f)
    {
        return;
    }

    for (FWW3TeamTechState& State : TeamStates)
    {
        for (auto It = State.PerkCooldowns.CreateIterator(); It; ++It)
        {
            It.Value() -= FixedDt;
            if (It.Value() <= 0.f)
            {
                It.RemoveCurrent();
            }
        }
    }
}

bool UWW3TechAndPerkSubsystem::TryUnlockTechFork(int32 TeamId, bool bAirFire, float& InOutFunds, FString& OutReason)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }
    EnsureTeamIndex(TeamId);

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (!bAirFire && State.bTechHeavyGround)
    {
        OutReason = TEXT("Heavy Ground tech fork is already unlocked.");
        return false;
    }
    if (bAirFire && State.bTechAirFire)
    {
        OutReason = TEXT("Air, Drones & Fire Support tech fork is already unlocked.");
        return false;
    }

    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const bool bHasAnyFork = State.bTechHeavyGround || State.bTechAirFire;
    const int32 Cost = bHasAnyFork ? Powers.TechForkSecondCost : Powers.TechForkFirstCost;

    if (InOutFunds < static_cast<float>(Cost))
    {
        OutReason = FString::Printf(TEXT("Insufficient funds ($%d required for tech fork)."), Cost);
        return false;
    }

    InOutFunds -= static_cast<float>(Cost);
    if (bAirFire)
    {
        State.bTechAirFire = true;
    }
    else
    {
        State.bTechHeavyGround = true;
    }

    const int32 PrevTier = State.TechTier;
    State.TechTier = FMath::Max(State.TechTier, 2);
    State.bModsDirty = true;
    RecomputeTeamModifiers(State);
    OutReason.Reset();

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d unlocked %s fork (-$%d, TechTier=%d)"),
           TeamId, bAirFire ? TEXT("Air/Fire") : TEXT("Heavy Ground"), Cost, State.TechTier);
    if (State.TechTier > PrevTier)
    {
        OnTechTierUnlocked.Broadcast(TeamId, State.TechTier);
    }
    return true;
}

bool UWW3TechAndPerkSubsystem::CanUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount,
                                                 float CurrentFunds, FString& OutReason) const
{
    if (!TeamStates.IsValidIndex(TeamId))
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }

    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const FWW3TeamTechState& State = TeamStates[TeamId];

    if (TargetTier == 2)
    {
        if (State.TechTier >= 2)
        {
            OutReason = TEXT("Tech Tier 2 is already unlocked.");
            return false;
        }
        if (State.TechTier != 1)
        {
            OutReason = TEXT("Requires Tech Tier 1 before unlocking Tech Tier 2.");
            return false;
        }
        if (!bHasPrereqBuilding && QualifyingTownCount < 1)
        {
            OutReason = TEXT("Requires a War Factory or at least 1 Tier 2 Logistics Town.");
            return false;
        }
        if (CurrentFunds < static_cast<float>(Powers.TechForkFirstCost))
        {
            OutReason = FString::Printf(TEXT("Insufficient funds ($%d required for Tech Tier 2)."), Powers.TechForkFirstCost);
            return false;
        }
        OutReason.Reset();
        return true;
    }

    if (TargetTier == 3)
    {
        if (State.TechTier >= 3)
        {
            OutReason = TEXT("Tech Tier 3 (Total War) is already unlocked.");
            return false;
        }
        if (State.TechTier < 2 || (!State.bTechHeavyGround && !State.bTechAirFire))
        {
            OutReason = TEXT("Must unlock a Tier 2 Tech Fork (Heavy Ground or Air/Fire) before Total War.");
            return false;
        }
        if (!bHasPrereqBuilding && QualifyingTownCount < 1)
        {
            OutReason = TEXT("Requires an Airfield or at least 1 Tier 3 Regional Hub.");
            return false;
        }
        if (CurrentFunds < static_cast<float>(Powers.TechTotalWarCost))
        {
            OutReason = FString::Printf(TEXT("Insufficient funds ($%d required for Tech Tier 3 Total War)."), Powers.TechTotalWarCost);
            return false;
        }
        OutReason.Reset();
        return true;
    }

    OutReason = TEXT("Target tech tier must be 2 or 3.");
    return false;
}

bool UWW3TechAndPerkSubsystem::TryUnlockTechTier(int32 TeamId, int32 TargetTier, bool bHasPrereqBuilding, int32 QualifyingTownCount,
                                                 float& InOutFunds, FString& OutReason)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }
    EnsureTeamIndex(TeamId);

    if (!CanUnlockTechTier(TeamId, TargetTier, bHasPrereqBuilding, QualifyingTownCount, InOutFunds, OutReason))
    {
        return false;
    }

    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    FWW3TeamTechState& State = TeamStates[TeamId];

    const int32 Cost = (TargetTier == 2) ? Powers.TechForkFirstCost : Powers.TechTotalWarCost;
    InOutFunds -= static_cast<float>(Cost);
    if (TargetTier == 2)
    {
        // Legacy Tier-2 unlock aliases to Heavy Ground fork so existing callers unlock T2 cleanly
        State.bTechHeavyGround = true;
    }
    State.TechTier = TargetTier;
    State.bModsDirty = true;
    RecomputeTeamModifiers(State);

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d unlocked Tech Tier %d (-$%d)"), TeamId, TargetTier, Cost);
    OnTechTierUnlocked.Broadcast(TeamId, TargetTier);
    return true;
}

int32 UWW3TechAndPerkSubsystem::GetTeamTechTier(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].TechTier : 1;
}

bool UWW3TechAndPerkSubsystem::HasTechHeavyGround(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) && TeamStates[TeamId].bTechHeavyGround;
}

bool UWW3TechAndPerkSubsystem::HasTechAirFire(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) && TeamStates[TeamId].bTechAirFire;
}

int32 UWW3TechAndPerkSubsystem::GetNextTechForkCost(int32 TeamId) const
{
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    if (!TeamStates.IsValidIndex(TeamId))
    {
        return Powers.TechForkFirstCost;
    }
    const FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.bTechHeavyGround && State.bTechAirFire)
    {
        return 0;
    }
    return (State.bTechHeavyGround || State.bTechAirFire) ? Powers.TechForkSecondCost : Powers.TechForkFirstCost;
}

bool UWW3TechAndPerkSubsystem::IsEntityTechUnlocked(int32 TeamId, int32 RequiredTechTier) const
{
    return GetTeamTechTier(TeamId) >= FMath::Max(1, RequiredTechTier);
}

TArray<FWW3BlocUpgradeSpec> UWW3TechAndPerkSubsystem::GetBlocUpgradesForBloc(uint8 BlocIndex) const
{
    const uint8 ClampedBloc = WW3BlocMask::ClampBlocIndex(BlocIndex);
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;

    TArray<FWW3BlocUpgradeSpec> Result;
    Result.Reserve(4);
    for (const FWW3BlocUpgradeSpec& Spec : Powers.BlocUpgrades)
    {
        if (Spec.BlocIndex == ClampedBloc)
        {
            Result.Add(Spec);
        }
    }
    return Result;
}

const FWW3BlocUpgradeSpec* UWW3TechAndPerkSubsystem::FindBlocUpgradeSpec(FName UpgradeId) const
{
    return UWW3SpecDatabase::GetOrDefault(this)->Powers.FindBlocUpgrade(UpgradeId);
}

bool UWW3TechAndPerkSubsystem::HasBlocUpgrade(int32 TeamId, FName UpgradeId) const
{
    return TeamStates.IsValidIndex(TeamId) && TeamStates[TeamId].ResearchedBlocUpgrades.Contains(UpgradeId);
}

bool UWW3TechAndPerkSubsystem::TryUnlockBlocUpgrade(int32 TeamId, FName UpgradeId, float& InOutFunds, FString& OutReason)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }
    EnsureTeamIndex(TeamId);

    const FWW3BlocUpgradeSpec* Spec = FindBlocUpgradeSpec(UpgradeId);
    if (!Spec)
    {
        OutReason = TEXT("Unknown bloc upgrade.");
        return false;
    }

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.ResearchedBlocUpgrades.Contains(Spec->Id))
    {
        OutReason = TEXT("Bloc upgrade is already researched.");
        return false;
    }

    const uint8 TeamBloc = WW3BlocMask::ClampBlocIndex(State.BlocIndex);
    if (Spec->BlocIndex != TeamBloc)
    {
        OutReason = TEXT("Upgrade belongs to a different geopolitical bloc.");
        return false;
    }

    if (State.TechTier < Spec->RequiredTechTier)
    {
        OutReason = FString::Printf(TEXT("Requires Tech Tier %d."), Spec->RequiredTechTier);
        return false;
    }

    if (InOutFunds < static_cast<float>(Spec->Cost))
    {
        OutReason = FString::Printf(TEXT("Insufficient funds ($%d required)."), Spec->Cost);
        return false;
    }

    InOutFunds -= static_cast<float>(Spec->Cost);
    State.ResearchedBlocUpgrades.Add(Spec->Id);
    State.bModsDirty = true;
    RecomputeTeamModifiers(State);
    OutReason.Reset();

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d researched bloc upgrade '%s' (-$%d)"),
           TeamId, *Spec->Id.ToString(), Spec->Cost);
    OnBlocUpgradeUnlocked.Broadcast(TeamId, Spec->Id);
    return true;
}

bool UWW3TechAndPerkSubsystem::RecordResearchedUpgrade(int32 TeamId, FName UpgradeKey, const FString& UpgradeDescription)
{
    if (TeamId < 0 || TeamId >= 8 || UpgradeKey.IsNone())
    {
        return false;
    }
    EnsureTeamIndex(TeamId);

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.ResearchedUpgradeKeys.Contains(UpgradeKey))
    {
        return false;
    }

    State.ResearchedUpgradeKeys.Add(UpgradeKey);
    State.ResearchedUpgradeDescs.Add(UpgradeDescription);
    State.bModsDirty = true;
    RecomputeTeamModifiers(State);

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d researched upgrade '%s'"), TeamId, *UpgradeKey.ToString());
    return true;
}

int32 UWW3TechAndPerkSubsystem::AwardGeneralXP(int32 TeamId, int32 DeltaXP)
{
    if (TeamId < 0 || TeamId >= 8 || DeltaXP <= 0)
    {
        return 0;
    }
    EnsureTeamIndex(TeamId);

    FWW3TeamTechState& State = TeamStates[TeamId];
    State.GeneralXP += DeltaXP;

    const TArray<int32>& SpecThresholds = UWW3SpecDatabase::GetOrDefault(this)->Powers.RankXPThresholds;
    int32 NewRank = 1;
    if (SpecThresholds.Num() > 0)
    {
        for (int32 Idx = 1; Idx < SpecThresholds.Num(); ++Idx)
        {
            if (State.GeneralXP >= SpecThresholds[Idx])
            {
                NewRank = Idx + 1;
            }
        }
    }
    else
    {
        for (int32 Idx = 1; Idx < UE_ARRAY_COUNT(DefaultGeneralRankThresholds); ++Idx)
        {
            if (State.GeneralXP >= DefaultGeneralRankThresholds[Idx])
            {
                NewRank = Idx + 1;
            }
        }
    }

    const int32 GrantedGP = FMath::Max(0, NewRank - State.GeneralRank);
    if (GrantedGP > 0)
    {
        State.GeneralRank = NewRank;
        State.GeneralPoints += GrantedGP;
        UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d promoted to General Rank %d (+%d GP, Total GP=%d, XP=%d)"),
               TeamId, State.GeneralRank, GrantedGP, State.GeneralPoints, State.GeneralXP);
    }
    return GrantedGP;
}

int32 UWW3TechAndPerkSubsystem::GetGeneralXP(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].GeneralXP : 0;
}

int32 UWW3TechAndPerkSubsystem::GetGeneralPoints(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].GeneralPoints : 0;
}

int32 UWW3TechAndPerkSubsystem::GetGeneralRank(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].GeneralRank : 1;
}

int32 UWW3TechAndPerkSubsystem::GetNextRankXPThreshold(int32 TeamId) const
{
    const int32 CurRank = GetGeneralRank(TeamId);
    const TArray<int32>& SpecThresholds = UWW3SpecDatabase::GetOrDefault(this)->Powers.RankXPThresholds;
    if (SpecThresholds.IsValidIndex(CurRank))
    {
        return SpecThresholds[CurRank];
    }
    if (SpecThresholds.Num() > 0)
    {
        return SpecThresholds.Last();
    }
    return DefaultGeneralRankThresholds[UE_ARRAY_COUNT(DefaultGeneralRankThresholds) - 1];
}

int32 UWW3TechAndPerkSubsystem::GetGeneralPowerLevel(int32 TeamId, FName PowerKey) const
{
    if (!TeamStates.IsValidIndex(TeamId) || PowerKey.IsNone())
    {
        return 0;
    }
    if (const int32* Level = TeamStates[TeamId].GeneralPowerLevels.Find(PowerKey))
    {
        return FMath::Clamp(*Level, 0, 3);
    }
    return 0;
}

int32 UWW3TechAndPerkSubsystem::GetGeneralPowerUpgradeCost(int32 TeamId, FName PowerKey) const
{
    const FWW3GeneralPowerSpec* Spec = UWW3SpecDatabase::GetOrDefault(this)->Powers.FindPower(PowerKey);
    if (!Spec)
    {
        return 0;
    }
    const int32 CurLevel = GetGeneralPowerLevel(TeamId, Spec->Key);
    return Spec->GetCostForNextLevel(CurLevel);
}

bool UWW3TechAndPerkSubsystem::TryUpgradeGeneralPower(int32 TeamId, FName PowerKey, FString& OutReason)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }
    EnsureTeamIndex(TeamId);

    const FWW3GeneralPowerSpec* Spec = UWW3SpecDatabase::GetOrDefault(this)->Powers.FindPower(PowerKey);
    if (!Spec)
    {
        OutReason = TEXT("Unknown General's Power.");
        return false;
    }

    FWW3TeamTechState& State = TeamStates[TeamId];
    const int32 CurLevel = GetGeneralPowerLevel(TeamId, Spec->Key);
    if (CurLevel >= 3)
    {
        OutReason = TEXT("General's Power is already at maximum level (3).");
        return false;
    }

    const int32 CostGP = Spec->GetCostForNextLevel(CurLevel);
    if (State.GeneralPoints < CostGP)
    {
        OutReason = FString::Printf(TEXT("Insufficient General Points (%d GP required)."), CostGP);
        return false;
    }

    State.GeneralPoints -= CostGP;
    const int32 NewLevel = CurLevel + 1;
    State.GeneralPowerLevels.Add(Spec->Key, NewLevel);

    if (Spec->Key == FName(TEXT("bounty")))
    {
        State.bModsDirty = true;
        RecomputeTeamModifiers(State);
    }

    OutReason.Reset();
    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d upgraded General Power '%s' to Level %d (-%d GP, RemGP=%d)"),
           TeamId, *Spec->Key.ToString(), NewLevel, CostGP, State.GeneralPoints);
    OnGeneralPowerUpgraded.Broadcast(TeamId, Spec->Key, NewLevel);
    return true;
}

float UWW3TechAndPerkSubsystem::GetGeneralPowerCooldownScale(int32 TeamId, FName PowerKey) const
{
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const int32 Level = GetGeneralPowerLevel(TeamId, PowerKey);
    const int32 Idx = FMath::Clamp(Level - 1, 0, 2);
    if (Powers.LevelCooldownScale.IsValidIndex(Idx))
    {
        return Powers.LevelCooldownScale[Idx];
    }
    static constexpr float FallbackCD[3] = { 1.0f, 0.8f, 0.6f };
    return FallbackCD[Idx];
}

float UWW3TechAndPerkSubsystem::GetGeneralPowerEffectScale(int32 TeamId, FName PowerKey) const
{
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const int32 Level = GetGeneralPowerLevel(TeamId, PowerKey);
    const int32 Idx = FMath::Clamp(Level - 1, 0, 2);
    if (Powers.LevelEffectScale.IsValidIndex(Idx))
    {
        return Powers.LevelEffectScale[Idx];
    }
    static constexpr float FallbackEff[3] = { 1.0f, 1.4f, 1.8f };
    return FallbackEff[Idx];
}

bool UWW3TechAndPerkSubsystem::IsPowerAvailableAfterLull(FName PowerKey, float MatchElapsedSec) const
{
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    if (PowerKey == FName(TEXT("bounty")))
    {
        return true;
    }
    if (PowerKey == FName(TEXT("bb")))
    {
        return MatchElapsedSec >= Powers.BunkerBusterLullSec;
    }
    return MatchElapsedSec >= Powers.PowerOpeningLullSec;
}

bool UWW3TechAndPerkSubsystem::AddMomentum(int32 TeamId, float Delta)
{
    if (TeamId < 0 || TeamId >= 8 || Delta <= 0.f)
    {
        return false;
    }
    EnsureTeamIndex(TeamId);

    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const float MaxMomentum = FMath::Max(1.f, Powers.MomentumMax);

    FWW3TeamTechState& State = TeamStates[TeamId];
    State.Momentum += Delta;
    if (State.Momentum >= MaxMomentum)
    {
        State.Momentum = 0.f;
        State.MomentumSurgeTimer = Powers.MomentumSurgeDurSec;
        State.bModsDirty = true;
        RecomputeTeamModifiers(State);

        UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d triggered WAR MOMENTUM SURGE (%.0fs: %.2fx dmg, %.2fx ROF CD)"),
               TeamId, State.MomentumSurgeTimer, Powers.MomentumSurgeDmgMult, Powers.MomentumSurgeRofMult);
        OnMomentumSurgeStarted.Broadcast(TeamId);
        return true;
    }
    return false;
}

void UWW3TechAndPerkSubsystem::TickMomentum(int32 TeamId, float Dt)
{
    if (!TeamStates.IsValidIndex(TeamId) || Dt <= 0.f)
    {
        return;
    }

    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    const float MaxMomentum = FMath::Max(1.f, Powers.MomentumMax);

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.Momentum >= MaxMomentum)
    {
        State.Momentum = 0.f;
        State.MomentumSurgeTimer = Powers.MomentumSurgeDurSec;
        State.bModsDirty = true;
        RecomputeTeamModifiers(State);
        OnMomentumSurgeStarted.Broadcast(TeamId);
        return;
    }

    if (State.MomentumSurgeTimer > 0.f)
    {
        State.MomentumSurgeTimer = FMath::Max(0.f, State.MomentumSurgeTimer - Dt);
        if (State.MomentumSurgeTimer <= 0.f)
        {
            State.bModsDirty = true;
            RecomputeTeamModifiers(State);
        }
    }
}

float UWW3TechAndPerkSubsystem::GetMomentum(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].Momentum : 0.f;
}

float UWW3TechAndPerkSubsystem::GetMomentumSurgeRemaining(int32 TeamId) const
{
    return TeamStates.IsValidIndex(TeamId) ? FMath::Max(0.f, TeamStates[TeamId].MomentumSurgeTimer) : 0.f;
}

bool UWW3TechAndPerkSubsystem::IsMomentumSurgeActive(int32 TeamId) const
{
    return GetMomentumSurgeRemaining(TeamId) > 0.f;
}

const FWW3CommanderPerkDef* UWW3TechAndPerkSubsystem::FindPerkDef(EWW3CommanderPerkId PerkId) const
{
    for (const FWW3CommanderPerkDef& Def : PerkCatalog)
    {
        if (Def.PerkId == PerkId)
        {
            return &Def;
        }
    }
    return nullptr;
}

TArray<FWW3CommanderPerkDef> UWW3TechAndPerkSubsystem::GetAvailablePerksForTeam(int32 TeamId) const
{
    const uint8 BlocIdx = TeamStates.IsValidIndex(TeamId) ? TeamStates[TeamId].BlocIndex : 0u;
    const uint8 BlocBit = WW3BlocMask::ToBit(BlocIdx);

    TArray<FWW3CommanderPerkDef> Result;
    Result.Reserve(PerkCatalog.Num());
    for (const FWW3CommanderPerkDef& Def : PerkCatalog)
    {
        if ((Def.BlocMask & BlocBit) != 0)
        {
            Result.Add(Def);
        }
    }
    return Result;
}

bool UWW3TechAndPerkSubsystem::HasPerk(int32 TeamId, EWW3CommanderPerkId PerkId) const
{
    return TeamStates.IsValidIndex(TeamId) && TeamStates[TeamId].UnlockedPerks.Contains(PerkId);
}

bool UWW3TechAndPerkSubsystem::TryUnlockPerk(int32 TeamId, EWW3CommanderPerkId PerkId, FString& OutReason)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }
    EnsureTeamIndex(TeamId);

    const FWW3CommanderPerkDef* Def = FindPerkDef(PerkId);
    if (!Def)
    {
        OutReason = TEXT("Unknown commander perk.");
        return false;
    }

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.UnlockedPerks.Contains(PerkId))
    {
        OutReason = TEXT("Commander perk is already unlocked.");
        return false;
    }

    const uint8 BlocBit = WW3BlocMask::ToBit(State.BlocIndex);
    if ((Def->BlocMask & BlocBit) == 0)
    {
        OutReason = TEXT("Commander perk is restricted to another faction bloc.");
        return false;
    }

    if (State.TechTier < Def->RequiredTechTier)
    {
        OutReason = FString::Printf(TEXT("Requires Tech Tier %d."), Def->RequiredTechTier);
        return false;
    }

    if (State.GeneralPoints < Def->GeneralPointCost)
    {
        OutReason = FString::Printf(TEXT("Insufficient General Points (%d GP required)."), Def->GeneralPointCost);
        return false;
    }

    State.GeneralPoints -= Def->GeneralPointCost;
    State.UnlockedPerks.Add(PerkId);
    State.bModsDirty = true;
    RecomputeTeamModifiers(State);
    OutReason.Reset();

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d unlocked Commander Perk '%s' (-%d GP)"),
           TeamId, *Def->DisplayName, Def->GeneralPointCost);
    OnCommanderPerkUnlocked.Broadcast(TeamId, PerkId);
    return true;
}

bool UWW3TechAndPerkSubsystem::CanActivatePerk(int32 TeamId, EWW3CommanderPerkId PerkId, float CurrentFunds, FString& OutReason) const
{
    if (!TeamStates.IsValidIndex(TeamId))
    {
        OutReason = TEXT("Invalid team.");
        return false;
    }

    const FWW3CommanderPerkDef* Def = FindPerkDef(PerkId);
    if (!Def)
    {
        OutReason = TEXT("Unknown commander perk.");
        return false;
    }
    if (Def->bPassive)
    {
        OutReason = TEXT("Passive perks are always active and cannot be manually triggered.");
        return false;
    }
    if (!HasPerk(TeamId, PerkId))
    {
        OutReason = TEXT("Commander perk has not been unlocked yet.");
        return false;
    }

    const float RemainingCD = GetPerkCooldownRemaining(TeamId, PerkId);
    if (RemainingCD > 0.f)
    {
        OutReason = FString::Printf(TEXT("Ability recharging (%.0fs remaining)."), FMath::CeilToFloat(RemainingCD));
        return false;
    }

    if (CurrentFunds < static_cast<float>(Def->ActivationFundsCost))
    {
        OutReason = FString::Printf(TEXT("Insufficient funds ($%d required)."), Def->ActivationFundsCost);
        return false;
    }

    OutReason.Reset();
    return true;
}

bool UWW3TechAndPerkSubsystem::ConsumePerkActivation(int32 TeamId, EWW3CommanderPerkId PerkId, float& InOutFunds, FString& OutReason)
{
    if (!CanActivatePerk(TeamId, PerkId, InOutFunds, OutReason))
    {
        return false;
    }

    const FWW3CommanderPerkDef* Def = FindPerkDef(PerkId);
    InOutFunds -= static_cast<float>(Def->ActivationFundsCost);
    if (Def->CooldownSec > 0.f)
    {
        TeamStates[TeamId].PerkCooldowns.Add(PerkId, Def->CooldownSec);
    }

    UE_LOG(LogWW3Core, Log, TEXT("Tech: Team %d activated Commander Perk '%s' (-$%d, CD=%.0fs)"),
           TeamId, *Def->DisplayName, Def->ActivationFundsCost, Def->CooldownSec);
    return true;
}

float UWW3TechAndPerkSubsystem::GetPerkCooldownRemaining(int32 TeamId, EWW3CommanderPerkId PerkId) const
{
    if (!TeamStates.IsValidIndex(TeamId))
    {
        return 0.f;
    }
    if (const float* Found = TeamStates[TeamId].PerkCooldowns.Find(PerkId))
    {
        return FMath::Max(0.f, *Found);
    }
    return 0.f;
}

const FWW3TeamModifiers& UWW3TechAndPerkSubsystem::GetTeamModifiers(int32 TeamId)
{
    if (TeamId < 0 || TeamId >= 8)
    {
        return DefaultMods;
    }
    EnsureTeamIndex(TeamId);

    FWW3TeamTechState& State = TeamStates[TeamId];
    if (State.bModsDirty)
    {
        RecomputeTeamModifiers(State);
    }
    return State.CachedMods;
}

void UWW3TechAndPerkSubsystem::RecomputeTeamModifiers(FWW3TeamTechState& State) const
{
    const FWW3PowerSystemSpec& Powers = UWW3SpecDatabase::GetOrDefault(this)->Powers;
    State.CachedMods.Reset();

    // 1. Asym Tech Forks & Total War
    if (State.bTechHeavyGround)
    {
        State.CachedMods.TankApcHPMult *= 1.10f;
    }
    if (State.bTechAirFire)
    {
        State.CachedMods.AirArtyDroneRangeMult *= 1.10f;
    }
    if (State.TechTier >= 3)
    {
        // Total War equips T1 infantry with body armor
        State.CachedMods.InfantryTotalWarDmgInMult *= 0.85f;
    }

    // 2. 20 Asymmetric Bloc Upgrades
    for (const FName UpgradeId : State.ResearchedBlocUpgrades)
    {
        ApplyBlocUpgradeEffect(State.CachedMods, UpgradeId);
    }

    // 3. General Power passive bounty scaling (0.15 / 0.22 / 0.30)
    if (const int32* BountyLv = State.GeneralPowerLevels.Find(FName(TEXT("bounty"))))
    {
        const int32 Lv = FMath::Clamp(*BountyLv, 0, 3);
        if (Lv >= 1)
        {
            const int32 Idx = Lv - 1;
            const float Rate = Powers.BountyPctByLevel.IsValidIndex(Idx)
                ? Powers.BountyPctByLevel[Idx]
                : (Lv == 1 ? 0.15f : (Lv == 2 ? 0.22f : 0.30f));
            State.CachedMods.CashBountyRate = FMath::Max(State.CachedMods.CashBountyRate, Rate);
        }
    }

    // 4. War Momentum Surge
    if (State.MomentumSurgeTimer > 0.f)
    {
        State.CachedMods.MomentumDmgMult         *= Powers.MomentumSurgeDmgMult; // 1.12f
        State.CachedMods.MomentumRofCooldownMult *= Powers.MomentumSurgeRofMult; // 0.89f
    }

    // 5. Legacy faction upgrades parsed by key + description
    const int32 UpgradeCount = FMath::Min(State.ResearchedUpgradeKeys.Num(), State.ResearchedUpgradeDescs.Num());
    for (int32 i = 0; i < UpgradeCount; ++i)
    {
        ApplyParsedUpgradeEffect(State.CachedMods, State.ResearchedUpgradeKeys[i], State.ResearchedUpgradeDescs[i].ToLower());
    }

    // 6. Legacy Commander Perks
    for (EWW3CommanderPerkId PerkId : State.UnlockedPerks)
    {
        switch (PerkId)
        {
            case EWW3CommanderPerkId::CashBounty15Pct:
                State.CachedMods.CashBountyRate = FMath::Max(State.CachedMods.CashBountyRate, 0.15f);
                break;

            case EWW3CommanderPerkId::FieldSalvageRecovery:
                State.CachedMods.SalvageRefundRate += 0.25f;
                break;

            case EWW3CommanderPerkId::FortifiedTownGarrisons:
                State.CachedMods.TownHPMult     *= 1.65f;
                State.CachedMods.TownIncomeMult *= 1.25f;
                break;

            case EWW3CommanderPerkId::MassConscription:
                State.CachedMods.InfantryTrainSpeedMult *= 1.45f;
                State.CachedMods.InfantryCostMult       *= 0.80f;
                break;

            case EWW3CommanderPerkId::ArmoredSpearhead:
                State.CachedMods.ArmorPenMult  *= 1.18f;
                State.CachedMods.MoveSpeedMult *= 1.15f;
                State.CachedMods.VehicleHPMult *= 1.12f;
                break;

            case EWW3CommanderPerkId::ArtilleryOverwatch:
                State.CachedMods.ArtilleryRangeMult *= 1.18f;
                break;

            default:
                break;
        }
    }

    State.bModsDirty = false;
}

void UWW3TechAndPerkSubsystem::ApplyBlocUpgradeEffect(FWW3TeamModifiers& Mods, FName UpgradeId)
{
    // Bloc 0: RES
    if (UpgradeId == FName(TEXT("tandem")))
    {
        Mods.AntiTankDamageMult *= 1.22f;
    }
    else if (UpgradeId == FName(TEXT("imprsmoke")))
    {
        Mods.SmokeDamageTakenMult *= 0.85f;
    }
    else if (UpgradeId == FName(TEXT("tunliners")))
    {
        Mods.BlastBuildingDamageTakenMult *= 0.70f;
    }
    else if (UpgradeId == FName(TEXT("decoywh")))
    {
        Mods.AirDefenseBypassRate = FMath::Clamp(Mods.AirDefenseBypassRate + 0.25f, 0.f, 0.9f);
    }
    // Bloc 1: WST
    else if (UpgradeId == FName(TEXT("compkit")))
    {
        Mods.TankDamageTakenMult *= 0.86f;
    }
    else if (UpgradeId == FName(TEXT("killchain")))
    {
        Mods.MarkedTargetDamageMult *= 1.15f;
        Mods.SightRangeMult         *= 1.12f;
    }
    else if (UpgradeId == FName(TEXT("stealthcoat")))
    {
        Mods.EnemyDetectionRadiusMult *= 0.75f;
    }
    else if (UpgradeId == FName(TEXT("guidedmun")))
    {
        Mods.AirDamageMult       *= 1.20f;
        Mods.ArtilleryDamageMult *= 1.20f;
    }
    // Bloc 2: EUR
    else if (UpgradeId == FName(TEXT("erabricks")))
    {
        Mods.TankDamageTakenMult    *= 0.78f;
        Mods.MissileDamageTakenMult *= 0.78f;
    }
    else if (UpgradeId == FName(TEXT("jampods")))
    {
        Mods.EWRangeMult            *= 1.20f;
        Mods.MissileDamageTakenMult *= 0.90f;
    }
    else if (UpgradeId == FName(TEXT("hvyboost")))
    {
        Mods.ArtilleryRangeMult *= 1.18f;
        Mods.SplashDamageMult   *= 1.15f;
    }
    else if (UpgradeId == FName(TEXT("dualshift")))
    {
        Mods.VehicleTrainSpeedMult *= 1.15f;
    }
    // Bloc 3: IND
    else if (UpgradeId == FName(TEXT("alltreads")))
    {
        Mods.MoveSpeedMult *= 1.12f;
    }
    else if (UpgradeId == FName(TEXT("autooptics")))
    {
        Mods.VehicleReloadMult *= 0.88f;
        Mods.VehicleDamageMult *= 1.12f;
    }
    else if (UpgradeId == FName(TEXT("actradar")))
    {
        Mods.StealthDetectRadiusMult *= 1.25f;
        Mods.WeaponRangeMult         *= 1.12f;
    }
    else if (UpgradeId == FName(TEXT("nanocoat")))
    {
        Mods.VehicleRegenPerSec += 4.f;
    }
    // Bloc 4: MEC
    else if (UpgradeId == FName(TEXT("convoyplate")))
    {
        Mods.TankApcHPMult       *= 1.35f;
        Mods.TankDamageTakenMult *= 0.82f;
    }
    else if (UpgradeId == FName(TEXT("rapidturn")))
    {
        Mods.AirRearmSpeedMult *= 1.40f;
        Mods.VehicleReloadMult *= 0.90f;
    }
    else if (UpgradeId == FName(TEXT("laserpods")))
    {
        Mods.MissileDamageTakenMult *= 0.84f;
    }
    else if (UpgradeId == FName(TEXT("dronesens")))
    {
        Mods.DroneSightRangeMult    *= 1.30f;
        Mods.MarkedTargetDamageMult *= 1.18f;
    }
}

void UWW3TechAndPerkSubsystem::ApplyParsedUpgradeEffect(FWW3TeamModifiers& Mods, FName UpgradeKey, const FString& LowerDesc)
{
    const FString Combined = UpgradeKey.ToString().ToLower() + TEXT(" ") + LowerDesc;
    bool bApplied = false;

    // 1. Production / mobilization speed
    if (ContainsAnyToken(Combined, { TEXT("train"), TEXT("mobiliz"), TEXT("faster"), TEXT("conscript"), TEXT("assembly"), TEXT("production") }))
    {
        if (ContainsAnyToken(Combined, { TEXT("vehicle"), TEXT("tank"), TEXT("armor"), TEXT("factory"), TEXT("mechaniz") }))
        {
            Mods.VehicleTrainSpeedMult *= 1.22f;
        }
        else
        {
            Mods.InfantryTrainSpeedMult *= 1.25f;
        }
        bApplied = true;
    }

    // 2. Optics, fire control, radar, artillery range
    if (ContainsAnyToken(Combined, { TEXT("range"), TEXT("optic"), TEXT("fire control"), TEXT("radar"), TEXT("sensor"), TEXT("targeting"), TEXT("artillery"), TEXT("howitzer"), TEXT("mlrs") }))
    {
        if (ContainsAnyToken(Combined, { TEXT("artillery"), TEXT("howitzer"), TEXT("mlrs"), TEXT("rocket"), TEXT("mortar"), TEXT("barrage") }))
        {
            Mods.ArtilleryRangeMult *= 1.15f;
        }
        else
        {
            Mods.WeaponRangeMult *= 1.12f;
        }
        bApplied = true;
    }

    // 3. Armor plating, ERA, composite, fortifications
    if (ContainsAnyToken(Combined, { TEXT("armor"), TEXT("era"), TEXT("composite"), TEXT("fortif"), TEXT("bunker"), TEXT("reactive"), TEXT("kevlar"), TEXT("ceramic") }))
    {
        if (ContainsAnyToken(Combined, { TEXT("fortif"), TEXT("bunker"), TEXT("building"), TEXT("base"), TEXT("concrete") }))
        {
            Mods.BuildingHPMult *= 1.18f;
        }
        else if (ContainsAnyToken(Combined, { TEXT("infantry"), TEXT("kevlar"), TEXT("body"), TEXT("vest") }))
        {
            Mods.InfantryHPMult *= 1.16f;
        }
        else
        {
            Mods.VehicleHPMult *= 1.14f;
        }
        bApplied = true;
    }

    // 4. Armor penetration, APFSDS, tandem warheads, ATGMs
    if (ContainsAnyToken(Combined, { TEXT("pen"), TEXT("apfsds"), TEXT("tandem"), TEXT("kornet"), TEXT("anti-tank"), TEXT("atgm"), TEXT("sabot"), TEXT("javelin"), TEXT("tow") }))
    {
        Mods.ArmorPenMult *= 1.18f;
        bApplied = true;
    }

    // 5. Engines, turbines, tactical mobility
    if (ContainsAnyToken(Combined, { TEXT("speed"), TEXT("engine"), TEXT("turbine"), TEXT("mobility"), TEXT("turbo"), TEXT("diesel") }))
    {
        Mods.MoveSpeedMult *= 1.12f;
        bApplied = true;
    }

    // 6. Airpower, jets, helicopters, drones
    if (ContainsAnyToken(Combined, { TEXT("air"), TEXT("jet"), TEXT("heli"), TEXT("drone"), TEXT("uav"), TEXT("stealth"), TEXT("sortie") }))
    {
        Mods.AirDamageMult *= 1.15f;
        bApplied = true;
    }

    // 7. Economy, contracts, trade, bounties
    if (ContainsAnyToken(Combined, { TEXT("bounty"), TEXT("econ"), TEXT("contract"), TEXT("bazaar"), TEXT("trade"), TEXT("export"), TEXT("finance") }))
    {
        Mods.TownIncomeMult *= 1.12f;
        bApplied = true;
    }

    // 8. Power grid & reactors
    if (ContainsAnyToken(Combined, { TEXT("power"), TEXT("grid"), TEXT("reactor"), TEXT("generator"), TEXT("substation") }))
    {
        Mods.BonusPower += 15;
        bApplied = true;
    }

    // 9. Supply & logistics reach
    if (ContainsAnyToken(Combined, { TEXT("supply"), TEXT("logist"), TEXT("convoy"), TEXT("depot"), TEXT("fuel") }))
    {
        Mods.SupplyRadiusMult *= 1.20f;
        bApplied = true;
    }

    // 10. Suppression resistance / unit discipline
    if (ContainsAnyToken(Combined, { TEXT("suppress"), TEXT("morale"), TEXT("disciplin"), TEXT("zeal"), TEXT("doctrine") }))
    {
        Mods.SuppressionResistMult *= 1.15f;
        bApplied = true;
    }

    // Targeted fallback -- never blind identical +10% DMG / +8% HP
    if (!bApplied)
    {
        if (ContainsAnyToken(Combined, { TEXT("tank"), TEXT("vehicle"), TEXT("ifv"), TEXT("apc"), TEXT("cannon"), TEXT("mech") }))
        {
            Mods.VehicleDamageMult *= 1.08f;
        }
        else if (ContainsAnyToken(Combined, { TEXT("inf"), TEXT("rifle"), TEXT("squad"), TEXT("commando"), TEXT("troop"), TEXT("militia") }))
        {
            Mods.InfantryDamageMult *= 1.08f;
        }
        else
        {
            Mods.InfantryDamageMult *= 1.08f;
            Mods.VehicleDamageMult  *= 1.08f;
        }
    }
}

uint64 UWW3TechAndPerkSubsystem::ComputeChecksum(uint64 RunningHash) const
{
    auto Mix = [&RunningHash](uint64 Value)
    {
        RunningHash ^= Value;
        RunningHash *= 1099511628211ULL;
    };

    Mix(static_cast<uint64>(TeamStates.Num()));
    for (int32 TeamIdx = 0; TeamIdx < TeamStates.Num(); ++TeamIdx)
    {
        const FWW3TeamTechState& State = TeamStates[TeamIdx];
        Mix(static_cast<uint64>(TeamIdx));
        Mix(static_cast<uint64>(State.TechTier));
        Mix(State.bTechHeavyGround ? 1ULL : 0ULL);
        Mix(State.bTechAirFire ? 1ULL : 0ULL);
        Mix(static_cast<uint64>(State.GeneralPoints));
        Mix(static_cast<uint64>(State.GeneralXP));
        Mix(static_cast<uint64>(State.GeneralRank));
        Mix(static_cast<uint64>(State.BlocIndex));
        Mix(static_cast<uint64>(State.ResearchedUpgradeKeys.Num()));

        // Bloc upgrades (deterministic string hash over lowercase name, never process-local FName index)
        Mix(static_cast<uint64>(State.ResearchedBlocUpgrades.Num()));
        for (const FName UpgradeId : State.ResearchedBlocUpgrades)
        {
            Mix(HashLowerAsciiString(UpgradeId.ToString()));
        }

        // General's Powers in canonical fixed key order so TMap bucket order never diverges
        for (const TCHAR* KeyStr : CanonicalGeneralPowerKeys)
        {
            const int32* Level = State.GeneralPowerLevels.Find(FName(KeyStr));
            Mix(static_cast<uint64>(Level ? *Level : 0));
        }

        // War Momentum state
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(State.Momentum * 100.f))));
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(State.MomentumSurgeTimer * 100.f))));

        // Legacy commander perks
        Mix(static_cast<uint64>(State.UnlockedPerks.Num()));
        for (EWW3CommanderPerkId Perk : State.UnlockedPerks)
        {
            Mix(static_cast<uint64>(static_cast<uint8>(Perk)));
        }

        // Canonical enum order (1..12) so TMap hash order never causes lockstep divergence
        for (uint8 PerkVal = 1; PerkVal <= static_cast<uint8>(EWW3CommanderPerkId::ArtilleryOverwatch); ++PerkVal)
        {
            const EWW3CommanderPerkId PerkId = static_cast<EWW3CommanderPerkId>(PerkVal);
            if (const float* CD = State.PerkCooldowns.Find(PerkId))
            {
                Mix(static_cast<uint64>(PerkVal));
                Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt((*CD) * 100.f))));
            }
        }
    }
    return RunningHash;
}
