#include "WW3TownEconomySubsystem.h"
#include "WW3RTSCoreModule.h"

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

void UWW3TownEconomySubsystem::GetTierStats(EWW3TownTier Tier, float& OutIncome, float& OutSupplyRadius, float& OutMaxHP, int32& OutGarrisonSlots, int32& OutDefenseLevel)
{
    switch (Tier)
    {
        case EWW3TownTier::Outpost:
            OutIncome        = 16.f;
            OutSupplyRadius  = 2200.f;
            OutMaxHP         = 1200.f;
            OutGarrisonSlots = 1;
            OutDefenseLevel  = 0;
            break;

        case EWW3TownTier::LogisticsTown:
            OutIncome        = 30.f;
            OutSupplyRadius  = 3400.f;
            OutMaxHP         = 2200.f;
            OutGarrisonSlots = 2;
            OutDefenseLevel  = 1;
            break;

        case EWW3TownTier::RegionalHub:
            OutIncome        = 48.f;
            OutSupplyRadius  = 4800.f;
            OutMaxHP         = 3600.f;
            OutGarrisonSlots = 3;
            OutDefenseLevel  = 2;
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

void UWW3TownEconomySubsystem::ApplyTierStats(FWW3TownRecord& Town, bool bResetHealth)
{
    const float OldMaxHP = Town.MaxHealth;
    GetTierStats(Town.Tier, Town.IncomePerSec, Town.SupplyRadiusUU, Town.MaxHealth, Town.GarrisonSlots, Town.DefenseLevel);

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
                                             EWW3TownTier InitialTier, AActor* TownActor)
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
    Town.Tier = (InitialTier == EWW3TownTier::None) ? EWW3TownTier::Outpost : InitialTier;
    Town.bUpgrading = false;
    Town.UpgradeRemainingSec = 0.f;
    Town.UpgradeTotalSec = GetNextUpgradeTime(Town.Tier);
    Town.bRazed = false;
    Town.TownActor = TownActor;

    ApplyTierStats(Town, true);

    const int32 AddedId = Towns.Add(Town);
    UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Registered Town #%d '%s' at (%.0f, %.0f) Owner=%d Tier=%d"),
           AddedId, *Town.DisplayName, WorldLoc.X, WorldLoc.Y, Town.OwnerTeam, static_cast<int32>(Town.Tier));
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
                Town.UpgradeRemainingSec = 0.f;
                Town.bRazed = false;
                if (Town.Tier == EWW3TownTier::None)
                {
                    Town.Tier = EWW3TownTier::Outpost;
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
                }
                else if (Town.Tier == EWW3TownTier::LogisticsTown)
                {
                    Town.Tier = EWW3TownTier::RegionalHub;
                }

                Town.UpgradeTotalSec = GetNextUpgradeTime(Town.Tier);
                ApplyTierStats(Town, false);

                UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' upgraded to Tier %d (Owner=%d)"),
                       Town.TownId, *Town.DisplayName, static_cast<int32>(Town.Tier), Town.OwnerTeam);
                OnTownTierUpgraded.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
            }
        }
    }
}

bool UWW3TownEconomySubsystem::TryStartTownUpgrade(int32 TeamId, int32 TownId, float& InOutFunds, FString& OutReason)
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

    const int32 Cost = GetNextUpgradeCost(Town.Tier);
    const float TimeSec = GetNextUpgradeTime(Town.Tier);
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
    Town.UpgradeTotalSec = TimeSec;
    Town.UpgradeRemainingSec = TimeSec;
    OutReason.Reset();

    UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Team %d started upgrading Town #%d '%s' (-$%d, %.0fs)"),
           TeamId, Town.TownId, *Town.DisplayName, Cost, TimeSec);
    return true;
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
        Town.UpgradeRemainingSec = 0.f;

        if (Town.Tier == EWW3TownTier::RegionalHub)
        {
            Town.Tier = EWW3TownTier::LogisticsTown;
            ApplyTierStats(Town, true);
            Town.UpgradeTotalSec = GetNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' demoted to Logistics Town by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
        else if (Town.Tier == EWW3TownTier::LogisticsTown)
        {
            Town.Tier = EWW3TownTier::Outpost;
            ApplyTierStats(Town, true);
            Town.UpgradeTotalSec = GetNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' demoted to Outpost by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
        else
        {
            Town.OwnerTeam = -1;
            Town.CapturingTeam = -1;
            Town.CaptureProgress = 0.f;
            Town.Tier = EWW3TownTier::Outpost;
            Town.bRazed = true;
            ApplyTierStats(Town, false);
            Town.Health = 0.f;
            Town.UpgradeTotalSec = GetNextUpgradeTime(Town.Tier);
            UE_LOG(LogWW3Core, Log, TEXT("TownEcon: Town #%d '%s' razed and neutralized by Team %d"),
                   Town.TownId, *Town.DisplayName, AttackerTeam);
            OnTownOwnershipChanged.Broadcast(Town.TownId, Town.OwnerTeam, Town.Tier);
        }
    }
}

float UWW3TownEconomySubsystem::GetTeamTownIncomePerSec(int32 TeamId) const
{
    float TotalIncome = 0.f;
    for (const FWW3TownRecord& Town : Towns)
    {
        if (Town.OwnerTeam == TeamId && !Town.bRazed)
        {
            TotalIncome += Town.IncomePerSec;
        }
    }
    return TotalIncome;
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
        if (Town.OwnerTeam == TeamId && !Town.bRazed && static_cast<uint8>(Town.Tier) >= MinTierVal)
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
        Mix(Town.bUpgrading ? 1ULL : 0ULL);
        Mix(Town.bRazed ? 1ULL : 0ULL);
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(Town.CaptureProgress * 1000.f))));
        Mix(static_cast<uint64>(static_cast<int64>(FMath::RoundToInt(Town.Health))));
    }
    return RunningHash;
}
