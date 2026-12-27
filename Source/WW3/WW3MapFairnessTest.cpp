#include "WW3MapFairnessTest.h"

#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3BuildChannel.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

void WW3RunMapFairnessSelfTest(AWW3GameMode* GM, const FString& RequestedMapId, int32 SimTicks)
{
    if (!GM)
    {
        return;
    }

    UWorld* W = GM->GetWorld();
    const int32 ClampedTicks = FMath::Clamp(SimTicks, 1, 1800);
    constexpr float StepDt = 0.05f;

    // Preserve prior menu/AI state while stepping AI-vs-AI simulation.
    const bool bPrevInMainMenu = GM->bInMainMenu;
    const bool bPrevAI0 = GM->Teams.IsValidIndex(0) ? GM->Teams[0].bAI : false;
    const bool bPrevAI1 = GM->Teams.IsValidIndex(1) ? GM->Teams[1].bAI : false;

    GM->bInMainMenu = false;
    if (GM->Teams.IsValidIndex(0))
    {
        GM->Teams[0].bAI = true;
    }
    if (GM->Teams.IsValidIndex(1))
    {
        GM->Teams[1].bAI = true;
    }

    TArray<TWeakObjectPtr<AWW3Entity>> EntitySnapshot;
    for (int32 TickIdx = 0; TickIdx < ClampedTicks; ++TickIdx)
    {
        GM->Tick(StepDt);

        EntitySnapshot.Reset(GM->Entities.Num());
        for (AWW3Entity* Ent : GM->Entities)
        {
            if (IsValid(Ent) && !Ent->bDead)
            {
                EntitySnapshot.Add(Ent);
            }
        }
        for (const TWeakObjectPtr<AWW3Entity>& WeakEnt : EntitySnapshot)
        {
            if (AWW3Entity* Ent = WeakEnt.Get(); IsValid(Ent) && !Ent->bDead)
            {
                Ent->Tick(StepDt);
            }
        }
    }

    // 1. bMapResolved: current map ID matches RequestedMapId (or DesertStorm when authored).
    const FWW3MapDef* CurMap = GM->GetCurrentMap();
    const FName ActiveMapId = GM->bIsAuthoredMap
        ? GM->ActiveAuthoredMapId
        : (CurMap ? CurMap->Id : NAME_None);
    const FString ActiveMapIdStr = ActiveMapId.IsNone() ? FString(TEXT("None")) : ActiveMapId.ToString();
    const FString ReportMapId = !RequestedMapId.IsEmpty() ? RequestedMapId : ActiveMapIdStr;
    const bool bMapResolved = !RequestedMapId.IsEmpty()
        ? ActiveMapIdStr.Equals(RequestedMapId, ESearchCase::IgnoreCase)
        : !ActiveMapId.IsNone();

    // 2. bHQsValid: Team 0 and Team 1 both have alive HQ entities on traversable / non-NaN ground.
    AWW3Entity* HQ0 = GM->FindHQ(0);
    AWW3Entity* HQ1 = GM->FindHQ(1);
    const bool bHQAlive0 = IsValid(HQ0) && HQ0->IsAlive();
    const bool bHQAlive1 = IsValid(HQ1) && HQ1->IsAlive();
    const FVector Loc0 = bHQAlive0 ? HQ0->GetActorLocation() : FVector::ZeroVector;
    const FVector Loc1 = bHQAlive1 ? HQ1->GetActorLocation() : FVector::ZeroVector;
    const bool bNonNaN0 = bHQAlive0 && !Loc0.ContainsNaN() && FMath::IsFinite(Loc0.Z);
    const bool bNonNaN1 = bHQAlive1 && !Loc1.ContainsNaN() && FMath::IsFinite(Loc1.Z);
    const bool bSeparated = bHQAlive0 && bHQAlive1 && (FVector::Dist2D(Loc0, Loc1) >= 2000.f);

    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    bool bGround0 = bNonNaN0;
    bool bGround1 = bNonNaN1;
    if (PathSys && PathSys->IsGridBuilt() && bNonNaN0 && bNonNaN1)
    {
        // HQs stamp their own footprint as blocked on the navgrid, so probe the perimeter around each HQ.
        const FVector Near0 = PathSys->ClampToNearestTraversable(Loc0, EWW3NavDomain::GroundVehicle, 12);
        const FVector Near1 = PathSys->ClampToNearestTraversable(Loc1, EWW3NavDomain::GroundVehicle, 12);
        const float MaxOffset0 = FMath::Max(HQ0->GetSelectRadius() + 900.f, 1500.f);
        const float MaxOffset1 = FMath::Max(HQ1->GetSelectRadius() + 900.f, 1500.f);
        bGround0 = PathSys->IsTraversable(Near0, EWW3NavDomain::GroundVehicle) && (FVector::Dist2D(Loc0, Near0) <= MaxOffset0);
        bGround1 = PathSys->IsTraversable(Near1, EWW3NavDomain::GroundVehicle) && (FVector::Dist2D(Loc1, Near1) <= MaxOffset1);
    }
    const bool bHQsValid = bHQAlive0 && bHQAlive1 && bNonNaN0 && bNonNaN1 && bSeparated && bGround0 && bGround1;

    // 3. bPathExists: pathfinding check between Team 0 HQ and Team 1 HQ succeeds (or map has water/strait naval connectivity).
    bool bPathExists = false;
    if (bHQsValid && PathSys && PathSys->IsGridBuilt())
    {
        const FVector Probe0 = PathSys->ClampToNearestTraversable(Loc0, EWW3NavDomain::GroundVehicle, 12);
        const FVector Probe1 = PathSys->ClampToNearestTraversable(Loc1, EWW3NavDomain::GroundVehicle, 12);
        const FVector ReachVeh = PathSys->ClampToNearestTraversableForStart(Probe0, Probe1, EWW3NavDomain::GroundVehicle);
        const FVector ReachInf = PathSys->ClampToNearestTraversableForStart(Probe0, Probe1, EWW3NavDomain::Infantry);
        const float VehGapUU = static_cast<float>(FVector::Dist2D(ReachVeh, Probe1));
        const float InfGapUU = static_cast<float>(FVector::Dist2D(ReachInf, Probe1));

        TArray<FVector> Waypoints;
        const bool bVehOk = PathSys->FindPath(Probe0, Probe1, EWW3NavDomain::GroundVehicle, Waypoints, -1, false)
            && Waypoints.Num() > 0 && (FVector::Dist2D(Waypoints.Last(), Probe1) <= 2200.f);
        if (bVehOk)
        {
            bPathExists = true;
        }
        else if (PathSys->FindPath(Probe0, Probe1, EWW3NavDomain::Infantry, Waypoints, -1, false)
            && Waypoints.Num() > 0 && (FVector::Dist2D(Waypoints.Last(), Probe1) <= 2200.f))
        {
            bPathExists = true;
        }
        else
        {
            const bool bMapHasWater = GM->ActiveTheaterProfile.bHasSeaChannel || (CurMap && CurMap->bHasWater);
            if (bMapHasWater)
            {
                const FVector NavalStart = PathSys->ClampToNearestTraversable(Loc0, EWW3NavDomain::Naval, 48);
                const FVector NavalGoal  = PathSys->ClampToNearestTraversable(Loc1, EWW3NavDomain::Naval, 48);
                if (PathSys->IsTraversable(NavalStart, EWW3NavDomain::Naval)
                    && PathSys->IsTraversable(NavalGoal, EWW3NavDomain::Naval)
                    && PathSys->FindPath(NavalStart, NavalGoal, EWW3NavDomain::Naval, Waypoints, -1, false)
                    && Waypoints.Num() > 0)
                {
                    bPathExists = true;
                }
            }
        }
        UE_LOG(LogTemp, Display, TEXT("WW3_FAIRNESS_PATHDIAG Map=%s VehGap=%.0f InfGap=%.0f Wps=%d PathOk=%d"),
            *ReportMapId, VehGapUU, InfGapUU, Waypoints.Num(), bPathExists ? 1 : 0);
    }

    // 4. bTownsSymmetric: TownSys->GetTowns().Num() >= 2, avg town distance to Team 0 HQ vs Team 1 HQ within <= 20% delta.
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    int32 TownCount = 0;
    float AvgDist0 = 0.f;
    float AvgDist1 = 0.f;
    float SymPct = 100.f;
    if (TownSys)
    {
        const TArray<FWW3TownRecord>& Towns = TownSys->GetTowns();
        TownCount = Towns.Num();
        if (bHQsValid && TownCount > 0)
        {
            double Sum0 = 0.0;
            double Sum1 = 0.0;
            for (const FWW3TownRecord& TR : Towns)
            {
                Sum0 += static_cast<double>(FVector::Dist2D(TR.Location, Loc0));
                Sum1 += static_cast<double>(FVector::Dist2D(TR.Location, Loc1));
            }
            AvgDist0 = static_cast<float>(Sum0 / static_cast<double>(TownCount));
            AvgDist1 = static_cast<float>(Sum1 / static_cast<double>(TownCount));
            const float MaxAvg = FMath::Max(AvgDist0, AvgDist1);
            SymPct = (MaxAvg > KINDA_SMALL_NUMBER)
                ? (FMath::Abs(AvgDist0 - AvgDist1) / MaxAvg) * 100.f
                : 0.f;
        }
    }
    const bool bTownsSymmetric = bHQsValid && (TownCount >= 2) && (SymPct <= 20.f);

    // 5. bBothSidesActive: after sim ticks, both Team 0 and Team 1 have LastIncomePerSec > 0 and alive units > 0.
    const float Inc0 = GM->Teams.IsValidIndex(0) ? GM->Teams[0].LastIncomePerSec : 0.f;
    const float Inc1 = GM->Teams.IsValidIndex(1) ? GM->Teams[1].LastIncomePerSec : 0.f;
    UWW3MassBattleSubsystem* MassSys = W ? W->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    const int32 Units0 = GM->CountUnits(0) + (MassSys ? MassSys->GetAliveCount(0) : 0);
    const int32 Units1 = GM->CountUnits(1) + (MassSys ? MassSys->GetAliveCount(1) : 0);
    const bool bBothSidesActive = (Inc0 > 0.f) && (Inc1 > 0.f) && (Units0 > 0) && (Units1 > 0);

    const bool bAllPass = bMapResolved && bHQsValid && bPathExists && bTownsSymmetric && bBothSidesActive;

    UE_LOG(LogTemp, Display,
        TEXT("WW3_MAP_FAIRNESS=%s Map=%s HQs=%d Path=%d Towns=%d SymPct=%.1f Inc0=%.1f Inc1=%.1f Units0=%d Units1=%d"),
        bAllPass ? TEXT("PASS") : TEXT("FAIL"),
        *ReportMapId,
        bHQsValid ? 1 : 0,
        bPathExists ? 1 : 0,
        TownCount,
        SymPct,
        Inc0,
        Inc1,
        Units0,
        Units1);

    FString SafeFileId = ReportMapId;
    SafeFileId.ReplaceInline(TEXT("/"), TEXT("_"));
    SafeFileId.ReplaceInline(TEXT("\\"), TEXT("_"));
    SafeFileId.ReplaceInline(TEXT(" "), TEXT("_"));

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"map_id\": \"%s\",\n  \"active_map_id\": \"%s\",\n  \"map_resolved\": %s,\n  \"hqs_valid\": %s,\n  \"path_exists\": %s,\n  \"towns\": %d,\n  \"towns_symmetric\": %s,\n  \"sym_pct\": %.2f,\n  \"avg_town_dist0\": %.1f,\n  \"avg_town_dist1\": %.1f,\n  \"inc0\": %.2f,\n  \"inc1\": %.2f,\n  \"units0\": %d,\n  \"units1\": %d,\n  \"both_sides_active\": %s,\n  \"sim_ticks\": %d,\n  \"sim_seconds\": %.2f\n}\n"),
        bAllPass ? TEXT("PASS") : TEXT("FAIL"),
        *ReportMapId.Replace(TEXT("\""), TEXT("_")),
        *ActiveMapIdStr.Replace(TEXT("\""), TEXT("_")),
        bMapResolved ? TEXT("true") : TEXT("false"),
        bHQsValid ? TEXT("true") : TEXT("false"),
        bPathExists ? TEXT("true") : TEXT("false"),
        TownCount,
        bTownsSymmetric ? TEXT("true") : TEXT("false"),
        SymPct,
        AvgDist0,
        AvgDist1,
        Inc0,
        Inc1,
        Units0,
        Units1,
        bBothSidesActive ? TEXT("true") : TEXT("false"),
        ClampedTicks,
        static_cast<float>(ClampedTicks) * StepDt);

    const FString OutPath = FPaths::Combine(
        FPaths::ProjectSavedDir(),
        FString::Printf(TEXT("Logs/WW3_Fairness_%s.json"), *SafeFileId));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);

    // Restore prior state.
    GM->bInMainMenu = bPrevInMainMenu;
    if (GM->Teams.IsValidIndex(0))
    {
        GM->Teams[0].bAI = bPrevAI0;
    }
    if (GM->Teams.IsValidIndex(1))
    {
        GM->Teams[1].bAI = bPrevAI1;
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
    {
        FPlatformMisc::RequestExit(false);
    }
}
