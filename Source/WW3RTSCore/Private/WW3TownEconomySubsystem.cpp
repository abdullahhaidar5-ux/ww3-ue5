#include "WW3TownEconomySubsystem.h"
#include "WW3RTSCoreModule.h"
#include "WW3SpecDatabase.h"

void UWW3TownEconomySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetTowns();
}

void UWW3TownEconomySubsystem::Deinitialize()
{
    ResetTowns();
    Super::Deinitialize();
}

void UWW3TownEconomySubsystem::ResetTowns()
{
    Towns.Reset();
}

void UWW3TownEconomySubsystem::GetTierStats(EWW3TownTier Tier, float& OutIncome, float& OutSupplyRadius, float& OutMaxHP,
                                            int32& OutGarrisonSlots, int32& OutDefenseLevel,
                                            EWW3TownFork Fork, bool bIsOutpost)
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault()->Economy;

    if (bIsOutpost)
    {
        OutIncome        = Econ.OutpostIncomePerSec; // $6/s
        OutSupplyRadius  = 1800.f;
        OutMaxHP         = 900.f;
        OutGarrisonSlots = 1;
        OutDefenseLevel  = 0;
        return;
    }

    switch (Tier)
    {
        case EWW3TownTier::Outpost:
            OutIncome        = Econ.TownT1IncomePerSec; // $15/s
            OutSupplyRadius  = 2200.f;
            OutMaxHP         = 1200.f;
            OutGarrisonSlots = 1;
            OutDefenseLevel  = 0;
            break;

        case EWW3TownTier::LogisticsTown:
            OutIncome        = (Fork == EWW3TownFork::Firebase) ? Econ.TownT2FirebaseIncomePerSec : Econ.TownT2LogisticsIncomePerSec; // $20/s or $26/s
            OutSupplyRadius  = (Fork == EWW3TownFork::Firebase) ? 3000.f : 3400.f;
            OutMaxHP         = (Fork == EWW3TownFork::Firebase) ? 2600.f : 2200.f;
            OutGarrisonSlots = 2;
            OutDefenseLevel  = (Fork == EWW3TownFork::Firebase) ? 2 : 1;
            break;

        case EWW3TownTier::RegionalHub:
            OutIncome        = Econ.TownT3IncomePerSec; // $36/s
            OutSupplyRadius  = 4800.f;
            OutMaxHP         = 3600.f;
            OutGarrisonSlots = 3;
            OutDefenseLevel  = (Fork == EWW3TownFork::Firebase) ? 3 : 2;
            break;

        default:
            OutIncome        = 0.f;
            OutSupplyRadius  = 0.f;
            OutMaxHP         = 0.f;
            OutGarrisonSlots = 0;
            OutDefenseLevel  = 0;
            break;
    }
}

int32 UWW3TownEconomySubsystem::GetNextUpgradeCost(EWW3TownTier CurrentTier)
{
    switch (CurrentTier)
    {
        case EWW3TownTier::Outpost:       return UpgradeCostT1ToT2;
        case EWW3TownTier::LogisticsTown: return UpgradeCostT2ToT3;
        default:                          return 0;
    }
}

float UWW3TownEconomySubsystem::GetNextUpgradeTime(EWW3TownTier CurrentTier)
{
    switch (CurrentTier)
    {
        case EWW3TownTier::Outpost:       return UpgradeTimeT1ToT2;
        case EWW3TownTier::LogisticsTown: return UpgradeTimeT2ToT3;
        default:                          return 0.f;
    }
}

int32 UWW3TownEconomySubsystem::ResolveNextUpgradeCost(EWW3TownTier CurrentTier) const
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault(this)->Economy;
    switch (CurrentTier)
    {
        case EWW3TownTier::Outpost:       return FMath::RoundToInt(Econ.TownT1ToT2Cost);
        case EWW3TownTier::LogisticsTown: return FMath::RoundToInt(Econ.TownT2ToT3Cost);
        default:                          return 0;
    }
}

float UWW3TownEconomySubsystem::ResolveNextUpgradeTime(EWW3TownTier CurrentTier) const
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault(this)->Economy;
    switch (CurrentTier)
    {
        case EWW3TownTier::Outpost:       return Econ.TownT1ToT2Sec;
        case EWW3TownTier::LogisticsTown: return Econ.TownT2ToT3Sec;
        default:                          return 0.f;
    }
}

float UWW3TownEconomySubsystem::ResolveTownBaseIncomePerSec(const FWW3TownRecord& Town) const
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault(this)->Economy;
    if (Town.bIsOutpost)
    {
        return Econ.OutpostIncomePerSec;
    }
    switch (Town.Tier)
    {
        case EWW3TownTier::Outpost:
            return Econ.TownT1IncomePerSec;
        case EWW3TownTier::LogisticsTown:
            return (Town.Fork == EWW3TownFork::Firebase)
                ? Econ.TownT2FirebaseIncomePerSec
                : Econ.TownT2LogisticsIncomePerSec;
        case EWW3TownTier::RegionalHub:
            return Econ.TownT3IncomePerSec;
        default:
            return 0.f;
    }
}

void UWW3TownEconomySubsystem::ApplyTierStats(FWW3TownRecord& Town, bool bResetHealth)
{
    const float OldMaxHP = Town.MaxHealth;
    GetTierStats(Town.Tier, Town.IncomePerSec, Town.SupplyRadiusUU, Town.MaxHealth,
                 Town.GarrisonSlots, Town.DefenseLevel, Town.Fork, Town.bIsOutpost);
    // Override IncomePerSec with live world spec database if loaded from disk
    Town.IncomePerSec = ResolveTownBaseIncomePerSec(Town);

    if (bResetHealth)
    {
        Town.Health = Town.MaxHealth;
    }
    else if (Town.MaxHealth > OldMaxHP)
    {
        Town.Health = FMath::Clamp(Town.Health + (Town.MaxHealth - OldMaxHP), 0.f, Town.MaxHealth);
    }
    else
    {
        Town.Health = FMath::Clamp(Town.Health, 0.f, Town.MaxHealth);
    }
}

int32 UWW3TownEconomySubsystem::RegisterTown(const FString& DisplayName, const FVector& WorldLoc, int32 InitialOwnerTeam,
                                             EWW3TownTier InitialTier, AActor* TownActor, bool bIsOutpost)
{
    FWW3TownRecord Town;
    Town.TownId = Towns.Num();
    Town.DisplayName = DisplayName.IsEmpty()
        ? FString::Printf(TEXT("Sector %d"), Town.TownId + 1)
        : DisplayName;
    Town.Location = WorldLoc;
    Town.OwnerTeam = InitialOwnerTeam;
    Town.CapturingTeam = -1;
    Town.CaptureProgress = 0.f;
    Town.bIsOutpost = bIsOutpost;
    Town.Tier = bIsOutpost
        ? EWW3TownTier::Outpost
        : ((InitialTier == EWW3TownTier::None) ? EWW3TownTier::Outpost : InitialTier);
    Town.Fork = (!bIsOutpost && static_cast<uint8>(Town.Tier) >= static_cast<uint8>(EWW3TownTier::LogisticsTown))
        ? EWW3TownFork::Logistics
        : EWW3TownFork::None;
    Town.PendingFork = EWW3TownFork::None;
    Town.bUpgrading = false;
    Town.UpgradeRemainingSec = 0.f;
    Town.UpgradeTotalSec = bIsOutpost ? 0.f : ResolveNextUpgradeTime(Town.Tier);
    Town.bRazed = false;
    Town.bCutFromSupply = false;
    Town.bContested = false;
    Town.TownActor = TownActor;

    ApplyTierStats(Town, true);

    const int32 AddedId = Towns.Add(Town);
    UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Registered %s #%d '%s' at (%.0f, %.0f) Owner=%d Tier=%d Inc=$%.1f/s"),
           bIsOutpost ? TEXT("Outpost") : TEXT("Town"), AddedId, *Town.DisplayName,
           WorldLoc.X, WorldLoc.Y, Town.OwnerTeam, static_cast<int32>(Town.Tier), Town.IncomePerSec);
    return AddedId;
}

void UWW3TownEconomySubsystem::TickTowns(float FixedDt, const TArray<TPair<int32, FVector>>& CapturingUnits)
{
    if (FixedDt <= 0.f)
    {
        return;
    }

    constexpr float CapRadiusSq = CaptureRadiusUU * CaptureRadiusUU;

    for (FWW3TownRecord& Town : Towns)
    {
        // Deterministic per-team count inside CaptureRadiusUU (supports up to 8 teams)
        int32 TeamCount[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        for (const TPair<int32, FVector>& UnitPair : CapturingUnits)
        {
            const int32 UnitTeam = UnitPair.Key;
            if (UnitTeam >= 0 && UnitTeam < 8 && FVector::DistSquared2D(UnitPair.Value, Town.Location) <= CapRadiusSq)
            {
                TeamCount[UnitTeam]++;
            }
        }

        int32 PresentTeams = 0;
        int32 DominantTeam = -1;
        for (int32 TeamIdx = 0; TeamIdx < 8; ++TeamIdx)
        {
            if (TeamCount[TeamIdx] > 0)
            {
                PresentTeams++;
                DominantTeam = TeamIdx;
            }
        }

        // Contested whenever 2+ teams occupy the sector OR an enemy is actively capturing an owned sector
        Town.bContested = (PresentTeams >= 2) || (PresentTeams == 1 && Town.OwnerTeam >= 0 && DominantTeam != Town.OwnerTeam);

        // Capture progression: only advances when exactly 1 non-owning team occupies the town zone
        if (PresentTeams == 1 && DominantTeam != Town.OwnerTeam)
        {
            if (Town.CapturingTeam != DominantTeam)
            {
                Town.CapturingTeam = DominantTeam;
                Town.CaptureProgress = 0.f;
            }

            const int32 EffectiveUnits = FMath::Clamp(TeamCount[DominantTeam], 1, 3);
            Town.CaptureProgress += CaptureRatePerSec * FixedDt * static_cast<float>(EffectiveUnits);

            if (Town.CaptureProgress >= 1.f)
            {
                Town.OwnerTeam = DominantTeam;
                Town.CapturingTeam = -1;
                Town.CaptureProgress = 0.f;
                Town.bUpgrading = false;
                Town.PendingFork = EWW3TownFork::None;
                Town.UpgradeRemainingSec = 0.f;
                Town.bRazed = false;
                Town.bContested = false;
                Town.bCutFromSupply = false;
                if (Town.Tier == EWW3TownTier::None)
                {
                    Town.Tier = EWW3TownTier::Outpost;
                    Town.Fork = EWW3TownFork::None;
                }
                if (Town.Health <= 0.f)
                {
                    ApplyTierStats(Town, true);
                }

                UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Team %d captured Town #%d '%s' (Tier %d)"),
                       Town.OwnerTeam, Town.TownId, *Town.DisplayName, static_cast<int32>(Town.Tier));
                OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
            }
        }
        else if (PresentTeams == 1 && DominantTeam == Town.OwnerTeam && Town.CaptureProgress > 0.f)
        {
            // Friendly garrison clears partial enemy capture progress
            Town.CaptureProgress = FMath::Max(0.f, Town.CaptureProgress - FixedDt * 0.20f);
            if (Town.CaptureProgress <= 0.f)
            {
                Town.CapturingTeam = -1;
            }
        }
        else if (PresentTeams == 0 && Town.CaptureProgress > 0.f)
        {
            // Unoccupied capture progress decays gently
            Town.CaptureProgress = FMath::Max(0.f, Town.CaptureProgress - FixedDt * 0.08f);
            if (Town.CaptureProgress <= 0.f)
            {
                Town.CapturingTeam = -1;
            }
        }

        // Advance active town tier upgrade
        if (Town.bUpgrading && !Town.bRazed && Town.OwnerTeam >= 0)
        {
            Town.UpgradeRemainingSec -= FixedDt;
            if (Town.UpgradeRemainingSec <= 0.f)
            {
                Town.bUpgrading = false;
                Town.UpgradeRemainingSec = 0.f;

                if (Town.Tier == EWW3TownTier::Outpost)
                {
                    Town.Tier = EWW3TownTier::LogisticsTown;
                    Town.Fork = (Town.PendingFork == EWW3TownFork::None) ? EWW3TownFork::Logistics : Town.PendingFork;
                }
                else if (Town.Tier == EWW3TownTier::LogisticsTown)
                {
                    Town.Tier = EWW3TownTier::RegionalHub;
                    if (Town.Fork == EWW3TownFork::None)
                    {
                        Town.Fork = EWW3TownFork::Logistics;
                    }
                }
                Town.PendingFork = EWW3TownFork::None;

                Town.UpgradeTotalSec = ResolveNextUpgradeTime(Town.Tier);
                ApplyTierStats(Town, false);

                UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' upgraded to Tier %d Fork=%d (Owner=%d, Inc=$%.1f/s)"),
                       Town.TownId, *Town.DisplayName, static_cast<int32>(Town.Tier), static_cast<int32>(Town.Fork),
                       Town.OwnerTeam, Town.IncomePerSec);
                OnTownTierUpgraded.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
            }
        }
    }
}

bool UWW3TownEconomySubsystem::TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds, FString& OutReason,
                                                   EWW3TownFork ChosenFork)
{
    if (!Towns.IsValidIndex(TownId))
    {
        OutReason = TEXT("Invalid town sector.");
        return false;
    }

    FWW3TownRecord& Town = Towns[TownId];
    if (Town.OwnerTeam != TeamId)
    {
        OutReason = TEXT("Town sector is not controlled by your faction.");
        return false;
    }
    if (Town.bIsOutpost)
    {
        OutReason = TEXT("Crossroads Outposts cannot be upgraded to higher town tiers.");
        return false;
    }
    if (Town.bRazed)
    {
        OutReason = TEXT("Town sector is razed and must be recaptured first.");
        return false;
    }
    if (Town.bUpgrading)
    {
        OutReason = TEXT("Town upgrade is already in progress.");
        return false;
    }
    if (static_cast<uint8>(Town.Tier) >= static_cast<uint8>(EWW3TownTier::RegionalHub))
    {
        OutReason = TEXT("Town is already at maximum tier (Regional Hub).");
        return false;
    }

    const int32 Cost = ResolveNextUpgradeCost(Town.Tier);
    const float TimeSec = ResolveNextUpgradeTime(Town.Tier);
    if (Cost <= 0 || TimeSec <= 0.f)
    {
        OutReason = TEXT("Town cannot be upgraded further.");
        return false;
    }
    if (InOutFunds < static_cast<float>(Cost))
    {
        OutReason = FString::Printf(TEXT("Insufficient funds ($%d required)."), Cost);
        return false;
    }

    InOutFunds -= static_cast<float>(Cost);
    Town.bUpgrading = true;
    Town.PendingFork = (Town.Tier == EWW3TownTier::Outpost)
        ? ((ChosenFork == EWW3TownFork::None) ? EWW3TownFork::Logistics : ChosenFork)
        : Town.Fork;
    Town.UpgradeTotalSec = TimeSec;
    Town.UpgradeRemainingSec = TimeSec;
    OutReason.Reset();

    UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Team %d started upgrading Town #%d '%s' Fork=%d (-$%d, %.0fs)"),
           TeamId, Town.TownId, *Town.DisplayName, static_cast<int32>(Town.PendingFork), Cost, TimeSec);
    return true;
}

bool UWW3TownEconomySubsystem::TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds, EWW3TownFork ChosenFork)
{
    FString IgnoredReason;
    return TryStartTownUpgrade(TeamId, TownId, InOutFunds, IgnoredReason, ChosenFork);
}

void UWW3TownEconomySubsystem::DamageTown(int32 TownId, float Damage, int32 AttackerTeam)
{
    if (!Towns.IsValidIndex(TownId) || Damage <= 0.f)
    {
        return;
    }

    FWW3TownRecord& Town = Towns[TownId];
    if (Town.bRazed && Town.OwnerTeam == -1)
    {
        return;
    }

    Town.Health -= Damage;
    if (Town.Health <= 0.f)
    {
        Town.bUpgrading = false;
        Town.PendingFork = EWW3TownFork::None;
        Town.UpgradeRemainingSec = 0.f;

        if (Town.Tier == EWW3TownTier::RegionalHub)
        {
            Town.Tier = EWW3TownTier::LogisticsTown;
            ApplyTierStats(Town, true);
            Town.UpgradeTotalSec = ResolveNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' demoted to Logistics Town by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
        else if (Town.Tier == EWW3TownTier::LogisticsTown)
        {
            Town.Tier = EWW3TownTier::Outpost;
            Town.Fork = EWW3TownFork::None;
            ApplyTierStats(Town, true);
            Town.UpgradeTotalSec = ResolveNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' demoted to Tier 1 Town by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
        else
        {
            Town.OwnerTeam = -1;
            Town.CapturingTeam = -1;
            Town.CaptureProgress = 0.f;
            Town.Tier = EWW3TownTier::Outpost;
            Town.Fork = EWW3TownFork::None;
            Town.bRazed = true;
            Town.bCutFromSupply = false;
            Town.bContested = false;
            ApplyTierStats(Town, false);
            Town.Health = 0.f;
            Town.UpgradeTotalSec = Town.bIsOutpost ? 0.f : ResolveNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' razed and neutralized by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
    }
}

void UWW3TownEconomySubsystem::SetTownCutFromSupply(int32 TownId, bool bCut)
{
    if (Towns.IsValidIndex(TownId))
    {
        Towns[TownId].bCutFromSupply = bCut;
    }
}

void UWW3TownEconomySubsystem::SetTownContested(int32 TownId, bool bContested)
{
    if (Towns.IsValidIndex(TownId))
    {
        Towns[TownId].bContested = bContested;
    }
}

int32 UWW3TownEconomySubsystem::ComputeUpkeepRateBps(int32 PopUsed, const UObject* WorldContext)
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault(WorldContext)->Economy;
    int32 RateBps = 0;
    const int32 Count = FMath::Min(Econ.UpkeepPopThresholds.Num(), Econ.UpkeepRatesBps.Num());
    for (int32 i = 0; i < Count; ++i)
    {
        if (PopUsed >= Econ.UpkeepPopThresholds[i])
        {
            RateBps = Econ.UpkeepRatesBps[i];
        }
    }
    return RateBps;
}

float UWW3TownEconomySubsystem::ComputeTeamTownIncomePerSec(int32 TeamId, int32 PopUsed) const
{
    const FWW3EconomySpec& Econ = UWW3SpecDatabase::GetOrDefault(this)->Economy;
    float TotalIncome = 0.f;

    for (const FWW3TownRecord& Town : Towns)
    {
        if (Town.OwnerTeam != TeamId || Town.bRazed || Town.bContested)
        {
            continue;
        }
        float Inc = ResolveTownBaseIncomePerSec(Town);
        if (Town.bCutFromSupply)
        {
            Inc *= Econ.CapturableCutMult; // 0.6x when cut from HQ supply
        }
        TotalIncome += Inc;
    }

    if (PopUsed > 0 && TotalIncome > 0.f)
    {
        const int32 UpkeepBps = ComputeUpkeepRateBps(PopUsed, this);
        TotalIncome *= FMath::Clamp(1.f - static_cast<float>(UpkeepBps) / 10000.f, 0.f, 1.f);
    }

    return TotalIncome;
}

float UWW3TownEconomySubsystem::GetTeamTownIncomePerSec(int32 TeamId) const
{
    return ComputeTeamTownIncomePerSec(TeamId, 0);
}

int32 UWW3TownEconomySubsystem::GetTeamTownCount(int32 TeamId) const
{
    int32 Count = 0;
    for (const FWW3TownRecord& Town : Towns)
    {
        if (Town.OwnerTeam == TeamId && !Town.bRazed)
        {
            ++Count;
        }
    }
    return Count;
}

int32 UWW3TownEconomySubsystem::GetTeamTownCountAtOrAboveTier(int32 TeamId, EWW3TownTier MinTier) const
{
    int32 Count = 0;
    const uint8 MinTierVal = static_cast<uint8>(MinTier);
    for (const FWW3TownRecord& Town : Towns)
    {
        if (Town.OwnerTeam == TeamId && !Town.bRazed && !Town.bIsOutpost && static_cast<uint8>(Town.Tier) >= MinTierVal)
        {
            ++Count;
        }
    }
    return Count;
}

EWW3TownTier UWW3TownEconomySubsystem::GetTeamHighestTownTier(int32 TeamId) const
{
    uint8 Highest = static_cast<uint8>(EWW3TownTier::None);
    for (const FWW3TownRecord& Town : Towns)
    {
        if (Town.OwnerTeam == TeamId && !Town.bRazed)
        {
            Highest = FMath::Max(Highest, static_cast<uint8>(Town.Tier));
        }
    }
    return static_cast<EWW3TownTier>(Highest);
}

int32 UWW3TownEconomySubsystem::FindTownNear(const FVector& WorldLoc, float MaxDistUU) const
{
    int32 BestTownId = INDEX_NONE;
    float BestDistSq = FMath::Square(FMath::Max(0.f, MaxDistUU));

    for (const FWW3TownRecord& Town : Towns)
    {
        const float DistSq = FVector::DistSquared2D(WorldLoc, Town.Location);
        if (DistSq <= BestDistSq)
        {
            BestDistSq = DistSq;
            BestTownId = Town.TownId;
        }
    }
    return BestTownId;
}

const FWW3TownRecord* UWW3TownEconomySubsystem::GetTown(int32 TownId) const
{
    return Towns.IsValidIndex(TownId) ? &Towns[TownId] : nullptr;
}

uint64 UWW3TownEconomySubsystem::ComputeChecksum(uint64 RunningHash) const
{
    auto Mix = [&RunningHash](uint64 Value)
    {
        RunningHash ^= Value;
        RunningHash *= 1099511628211ULL;
    };

    Mix(static_cast<uint64>(Towns.Num()));
    for (const FWW3TownRecord& Town : Towns)
    {
        Mix(static_cast<uint64>(Town.TownId));
        Mix(static_cast<uint64>(static_cast<int64>(Town.OwnerTeam)));
        Mix(static_cast<uint64>(static_cast<uint8>(Town.Tier)));
        Mix(static_cast<uint64>(static_cast<uint8>(Town.Fork)));
        Mix(static_cast<uint64>(static_cast<uint8>(Town.PendingFork)));
        Mix(Town.bUpgrading ? 1ULL : 0ULL);
        Mix(Town.bRazed ? 1ULL : 0ULL);
        Mix(Town.bCutFromSupply ? 1ULL : 0ULL);
        Mix(Town.bContested ? 1ULL : 0ULL);
        Mix(Town.bIsOutpost ? 1ULL : 0ULL);
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(Town.CaptureProgress * 1000.f))));
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(Town.Health))));
    }
    return RunningHash;
}
