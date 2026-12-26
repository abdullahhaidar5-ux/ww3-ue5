#pragma once

#include "CoreMinimal.h"
#include "WW3HUDViewModel.generated.h"

/**
 * Resolution-independent DPI-scaled Tactical HUD Layout Metrics (Wave 6 — North Star #6, P0-UI-03, P0-UI-04).
 * Computes mathematically non-overlapping rects across 1280x720, 1920x1080, 2560x1440, 3840x2160, and 3440x1440.
 */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3HUDLayoutMetrics
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) float ViewportW = 1920.f;
    UPROPERTY(BlueprintReadOnly) float ViewportH = 1080.f;
    UPROPERTY(BlueprintReadOnly) float HudScale = 1.f;

    // Non-overlapping tactical HUD anchor rects (FVector4: X, Y, W, H)
    UPROPERTY(BlueprintReadOnly) FVector4 TopWarbarRect = FVector4(8, 8, 860, 56);
    UPROPERTY(BlueprintReadOnly) FVector4 TopUtilityRect = FVector4(1500, 8, 412, 56);
    UPROPERTY(BlueprintReadOnly) FVector4 MinimapRect = FVector4(8, 840, 224, 232);
    UPROPERTY(BlueprintReadOnly) FVector4 AlertFeedRect = FVector4(8, 636, 260, 196);
    UPROPERTY(BlueprintReadOnly) FVector4 UnitInspectorRect = FVector4(240, 916, 400, 156);
    UPROPERTY(BlueprintReadOnly) FVector4 CommandCardRect = FVector4(648, 916, 780, 156);
    UPROPERTY(BlueprintReadOnly) FVector4 FloatingTacticalRect = FVector4(648, 876, 620, 34);

    static FORCEINLINE FWW3HUDLayoutMetrics Compute(float ClipX, float ClipY)
    {
        FWW3HUDLayoutMetrics M;
        M.ViewportW = FMath::Max(640.f, ClipX);
        M.ViewportH = FMath::Max(480.f, ClipY);
        M.HudScale = FMath::Clamp(FMath::Min(M.ViewportW / 1920.f, M.ViewportH / 1080.f), 0.66f, 1.85f);

        const float Pad = FMath::RoundToFloat(8.f * M.HudScale);
        const float TopH = FMath::RoundToFloat(56.f * M.HudScale);
        const float TopUtilW = FMath::Clamp(FMath::RoundToFloat(410.f * M.HudScale), 260.f, M.ViewportW * 0.34f);
        const float TopWarW = FMath::Clamp(M.ViewportW - TopUtilW - Pad * 3.f, 420.f, FMath::RoundToFloat(920.f * M.HudScale));

        M.TopWarbarRect = FVector4(Pad, Pad, TopWarW, TopH);
        M.TopUtilityRect = FVector4(M.ViewportW - TopUtilW - Pad, Pad, TopUtilW, TopH);

        const float MapDim = FMath::Clamp(FMath::RoundToFloat(220.f * M.HudScale), 152.f, 340.f);
        const float MapH = MapDim + FMath::RoundToFloat(26.f * M.HudScale);
        M.MinimapRect = FVector4(Pad, M.ViewportH - MapH - Pad, MapDim, MapH);

        const float AlertW = FMath::Clamp(FMath::RoundToFloat(260.f * M.HudScale), 180.f, 380.f);
        const float AlertH = FMath::Clamp(FMath::RoundToFloat(184.f * M.HudScale), 110.f, M.MinimapRect.Y - TopH - Pad * 3.f);
        M.AlertFeedRect = FVector4(Pad, M.MinimapRect.Y - AlertH - Pad, AlertW, AlertH);

        const float BotH = FMath::Clamp(FMath::RoundToFloat(162.f * M.HudScale), 118.f, 240.f);
        const float BotY = M.ViewportH - BotH - Pad;
        const float AvailBotW = FMath::Max(420.f, M.ViewportW - (M.MinimapRect.X + M.MinimapRect.Z) - Pad * 3.f);
        const float InspW = FMath::Clamp(AvailBotW * 0.33f, 210.f, FMath::RoundToFloat(410.f * M.HudScale));
        const float CmdW = FMath::Clamp(AvailBotW - InspW - Pad, 260.f, FMath::RoundToFloat(880.f * M.HudScale));

        M.UnitInspectorRect = FVector4(M.MinimapRect.X + M.MinimapRect.Z + Pad, BotY, InspW, BotH);
        M.CommandCardRect = FVector4(M.UnitInspectorRect.X + M.UnitInspectorRect.Z + Pad, BotY, CmdW, BotH);

        const float FloatH = FMath::RoundToFloat(32.f * M.HudScale);
        M.FloatingTacticalRect = FVector4(M.CommandCardRect.X, BotY - FloatH - Pad * 0.75f, FMath::Min(CmdW, FMath::RoundToFloat(760.f * M.HudScale)), FloatH);
        return M;
    }

    static FORCEINLINE bool RectsOverlap(const FVector4& A, const FVector4& B)
    {
        return (A.X < B.X + B.Z - 0.5f) && (A.X + A.Z > B.X + 0.5f) &&
               (A.Y < B.Y + B.W - 0.5f) && (A.Y + A.W > B.Y + 0.5f);
    }

    static FORCEINLINE bool VerifyZeroOverlap(float ClipX, float ClipY, FString& OutDiag)
    {
        const FWW3HUDLayoutMetrics M = Compute(ClipX, ClipY);
        const TPair<const TCHAR*, FVector4> Rects[] = {
            { TEXT("TopWarbar"), M.TopWarbarRect },
            { TEXT("TopUtility"), M.TopUtilityRect },
            { TEXT("Minimap"), M.MinimapRect },
            { TEXT("AlertFeed"), M.AlertFeedRect },
            { TEXT("UnitInspector"), M.UnitInspectorRect },
            { TEXT("CommandCard"), M.CommandCardRect },
            { TEXT("FloatingTactical"), M.FloatingTacticalRect }
        };
        const int32 Count = UE_ARRAY_COUNT(Rects);
        for (int32 i = 0; i < Count; ++i)
        {
            const FVector4& R = Rects[i].Value;
            if (R.X < -0.5f || R.Y < -0.5f || R.X + R.Z > ClipX + 0.5f || R.Y + R.W > ClipY + 0.5f)
            {
                OutDiag = FString::Printf(TEXT("%dx%d: %s out of bounds (%.1f,%.1f %.1fx%.1f)"),
                    FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), Rects[i].Key, R.X, R.Y, R.Z, R.W);
                return false;
            }
            for (int32 j = i + 1; j < Count; ++j)
            {
                if (RectsOverlap(R, Rects[j].Value))
                {
                    OutDiag = FString::Printf(TEXT("%dx%d: %s overlaps %s"),
                        FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), Rects[i].Key, Rects[j].Key);
                    return false;
                }
            }
        }
        OutDiag = FString::Printf(TEXT("%dx%d OK (Scale=%.2f)"), FMath::RoundToInt(ClipX), FMath::RoundToInt(ClipY), M.HudScale);
        return true;
    }
};

/** Persisted disk save slot summary shared by MainMenu Continue/LoadGame and Pause Save Match (Wave 6). */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3SaveSlotSummary
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) FString SlotName = TEXT("QuickSave");
    UPROPERTY(BlueprintReadOnly) FName PlayerFaction = TEXT("IR");
    UPROPERTY(BlueprintReadOnly) FName EnemyFaction = TEXT("US");
    UPROPERTY(BlueprintReadOnly) int32 MapIndex = 0;
    UPROPERTY(BlueprintReadOnly) int32 ModeIndex = 0;
    UPROPERTY(BlueprintReadOnly) int32 Difficulty = 1;
    UPROPERTY(BlueprintReadOnly) int32 MissionIndex = 0;
    UPROPERTY(BlueprintReadOnly) int32 PlayerFunds = 3000;
    UPROPERTY(BlueprintReadOnly) int32 PlayerTechTier = 1;
    UPROPERTY(BlueprintReadOnly) int32 TownsOwned = 1;
    UPROPERTY(BlueprintReadOnly) int32 MatchSeconds = 0;
    UPROPERTY(BlueprintReadOnly) FString TimestampIso;
    UPROPERTY(BlueprintReadOnly) bool bValid = false;
};

/** Frozen Wave 1 -> Wave 6 HUD ViewModel decoupling WW3RTSUI from AWW3GameMode/AWW3Entity internals. */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3HUDViewModel
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") FName FactionKey;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") FText CommanderDisplayName;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 Funds = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 IncomePerSec = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 PowerProduced = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 PowerConsumed = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 TechTier = 1;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 GeneralPoints = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 TownsOwned = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 TownsTotal = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") float MoralePercent = 100.f;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 SelectedCount = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") bool bHasDozerSelected = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") bool bHasTownSelected = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 SelectedTownTier = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 HighestTownTier = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 SelectedTownId = INDEX_NONE;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 ActivePerkCount = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") int32 ActiveUnitCount = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD") float MatchTimeSeconds = 0.f;
};
