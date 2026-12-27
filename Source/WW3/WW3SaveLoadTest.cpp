#include "WW3SaveLoadTest.h"
#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3Entity.h"
#include "WW3BuildChannel.h"
#include "WW3TechAndPerkSubsystem.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

void WW3RunSaveLoadRoundTripSelfTest(AWW3GameMode* GM)
{
    if (!GM)
    {
        UE_LOG(LogTemp, Error, TEXT("WW3_P9_VERIFY=FAIL Reason=NullGameMode"));
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
        return;
    }

    UWorld* W = GM->GetWorld();
    UWW3GameInstance* GI = Cast<UWW3GameInstance>(GM->GetGameInstance());
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;

    const FString TempSlot = TEXT("__P9Verify");
    const FVector ProbePos(-3210.f, 1840.f, 0.f);
    const FVector ProbeMoveDest(-1200.f, 900.f, 0.f);
    const float ExpectedFunds = 7321.5f;
    const float ExpectedMomentum = 42.f;
    const float ExpectedMatchTime = 123.4f;
    const float ExpectedHealth = 333.f;
    const int32 ExpectedAmmo = 11;
    const int32 ExpectedVetRank = 2;

    if (GM->Teams.Num() < 2)
    {
        GM->Teams.SetNum(2);
    }

    // 1. Mutate live match state distinctly
    GM->Teams[0].Funds = ExpectedFunds;
    GM->Teams[0].Momentum = ExpectedMomentum;
    GM->Teams[0].MomentumSurgeTimer = 0.f;
    if (TechSys)
    {
        TechSys->ResetAllTeams(GM->Teams.Num());
        TechSys->AddMomentum(0, ExpectedMomentum);
    }
    GM->MatchTime = ExpectedMatchTime;

    // Resolve a guaranteed tank key for Team 0's faction
    FName TankKey(TEXT("tank"));
    if (const FWW3FactionDef* Fac0 = GM->GetTeamFaction(0))
    {
        if (!Fac0->Units.Contains(TankKey) && Fac0->Units.Num() > 0)
        {
            TankKey = Fac0->Units.CreateConstIterator()->Key;
        }
    }

    AWW3Entity* SpawnedTank = GM->SpawnEntity(0, TankKey, false, ProbePos, true, 35.f);
    const bool bSpawnedProbe = (SpawnedTank != nullptr);
    if (SpawnedTank)
    {
        if (SpawnedTank->MaxHealth < 500.f)
        {
            SpawnedTank->MaxHealth = 600.f;
        }
        SpawnedTank->Health = ExpectedHealth;
        if (SpawnedTank->MaxAmmo < 20.f)
        {
            SpawnedTank->MaxAmmo = 22.f;
        }
        SpawnedTank->Ammo = static_cast<float>(ExpectedAmmo);
        SpawnedTank->VetRank = ExpectedVetRank;
        SpawnedTank->UnitXP = 150.f;
        SpawnedTank->KillCount = 3;
        SpawnedTank->TurretYawDeg = 47.5f;
        SpawnedTank->QueueWaypointOrder(EWW3MassOrderType::AttackMove, ProbeMoveDest, nullptr);
    }

    // 2. Save full mid-match v2 snapshot
    FString SaveMsg;
    const bool bSaved = GM->SaveBattleToSlot(TempSlot, &SaveMsg);

    // Check GameInstance summary scanner reads the v2 snapshot header cleanly
    bool bSummaryOk = true;
    if (GI)
    {
        FWW3SaveSlotSummary ReadSummary;
        bSummaryOk = GI->LoadMatchSummary(TempSlot, ReadSummary)
            && ReadSummary.bValid
            && (FMath::Abs(ReadSummary.PlayerFunds - FMath::RoundToInt(ExpectedFunds)) <= 2)
            && (FMath::Abs(ReadSummary.MatchSeconds - FMath::FloorToInt(ExpectedMatchTime)) <= 1);
    }

    // 3. Wipe / corrupt live match state completely
    GM->Teams[0].Funds = 1.f;
    GM->Teams[0].Momentum = 0.f;
    GM->Teams[0].MomentumSurgeTimer = 0.f;
    if (TechSys)
    {
        TechSys->ResetAllTeams(GM->Teams.Num());
    }
    for (AWW3Entity* E : GM->Entities)
    {
        if (IsValid(E))
        {
            E->Destroy();
        }
    }
    GM->Entities.Reset();
    GM->MatchTime = 0.f;

    // 4. Load full mid-match v2 snapshot back
    FString LoadMsg;
    const bool bLoaded = GM->LoadBattleFromSlot(TempSlot, &LoadMsg);

    // 5. Assert all invariants
    const float RestoredFunds = GM->Teams.IsValidIndex(0) ? GM->Teams[0].Funds : -1.f;
    const float RestoredMatchTime = GM->MatchTime;
    const float RestoredMomentum = GM->Teams.IsValidIndex(0) ? GM->Teams[0].Momentum : -1.f;

    const bool bFundsOk = GM->Teams.IsValidIndex(0) && FMath::IsNearlyEqual(RestoredFunds, ExpectedFunds, 1.f);
    const bool bTimeOk = FMath::IsNearlyEqual(RestoredMatchTime, ExpectedMatchTime, 0.5f);
    const bool bMomentumOk = GM->Teams.IsValidIndex(0) && FMath::IsNearlyEqual(RestoredMomentum, ExpectedMomentum, 0.5f);

    bool bTankFound = false;
    bool bTankStatsOk = false;
    float FoundTankDist = -1.f;
    float FoundTankHP = -1.f;
    int32 FoundTankAmmo = -1;
    int32 FoundTankVet = -1;
    bool bFoundTankAttackMove = false;

    for (AWW3Entity* E : GM->Entities)
    {
        if (!IsValid(E) || !E->IsAlive() || E->IsBuilding()) continue;
        if (E->Team != 0 || E->Def.Key != TankKey) continue;
        const float Dist2D = FVector::Dist2D(E->GetActorLocation(), ProbePos);
        if (Dist2D <= 50.f)
        {
            bTankFound = true;
            FoundTankDist = Dist2D;
            FoundTankHP = E->Health;
            FoundTankAmmo = FMath::RoundToInt(E->Ammo);
            FoundTankVet = E->VetRank;
            bFoundTankAttackMove = E->HasMoveOrder() && E->IsAttackMoveOrder();

            if (FMath::IsNearlyEqual(E->Health, ExpectedHealth, 1.f)
                && FoundTankAmmo == ExpectedAmmo
                && E->VetRank == ExpectedVetRank)
            {
                bTankStatsOk = true;
                break;
            }
        }
    }

    // 6. Clean up temporary __P9Verify save files
    const FString SnapshotPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves"), TempSlot + TEXT(".json"));
    const FString SummaryPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames"), TempSlot + TEXT(".json"));
    IFileManager::Get().Delete(*SnapshotPath, false, true, true);
    IFileManager::Get().Delete(*SummaryPath, false, true, true);

    const bool bPass = bSpawnedProbe && bSaved && bLoaded && bSummaryOk && bFundsOk && bTimeOk && bMomentumOk && bTankFound && bTankStatsOk;

    UE_LOG(LogTemp, Display,
        TEXT("WW3_P9_VERIFY=%s Saved=%d Loaded=%d Summary=%d Funds=%d(%.1f) Time=%d(%.1f) Momentum=%d(%.1f) Tank=%d(dist=%.1f hp=%.1f ammo=%d vet=%d amove=%d) SaveMsg='%s' LoadMsg='%s'"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bSaved ? 1 : 0,
        bLoaded ? 1 : 0,
        bSummaryOk ? 1 : 0,
        bFundsOk ? 1 : 0, RestoredFunds,
        bTimeOk ? 1 : 0, RestoredMatchTime,
        bMomentumOk ? 1 : 0, RestoredMomentum,
        (bTankFound && bTankStatsOk) ? 1 : 0, FoundTankDist, FoundTankHP, FoundTankAmmo, FoundTankVet, bFoundTankAttackMove ? 1 : 0,
        *SaveMsg,
        *LoadMsg);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"saved\": %s,\n  \"loaded\": %s,\n  \"summary_ok\": %s,\n  \"funds_ok\": %s,\n  \"restored_funds\": %.2f,\n  \"time_ok\": %s,\n  \"restored_time\": %.2f,\n  \"momentum_ok\": %s,\n  \"restored_momentum\": %.2f,\n  \"tank_found\": %s,\n  \"tank_stats_ok\": %s,\n  \"tank_dist_uu\": %.2f,\n  \"tank_hp\": %.2f,\n  \"tank_ammo\": %d,\n  \"tank_vet\": %d,\n  \"tank_attack_move\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bSaved ? TEXT("true") : TEXT("false"),
        bLoaded ? TEXT("true") : TEXT("false"),
        bSummaryOk ? TEXT("true") : TEXT("false"),
        bFundsOk ? TEXT("true") : TEXT("false"),
        RestoredFunds,
        bTimeOk ? TEXT("true") : TEXT("false"),
        RestoredMatchTime,
        bMomentumOk ? TEXT("true") : TEXT("false"),
        RestoredMomentum,
        bTankFound ? TEXT("true") : TEXT("false"),
        bTankStatsOk ? TEXT("true") : TEXT("false"),
        FoundTankDist,
        FoundTankHP,
        FoundTankAmmo,
        FoundTankVet,
        bFoundTankAttackMove ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_P9Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);

    if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
    {
        FPlatformMisc::RequestExit(false);
    }
}
