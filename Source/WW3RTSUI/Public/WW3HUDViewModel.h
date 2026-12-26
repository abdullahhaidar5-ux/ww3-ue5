#pragma once

#include "CoreMinimal.h"
#include "WW3HUDViewModel.generated.h"

/** Frozen Wave 1 -> Wave 5 HUD ViewModel decoupling WW3RTSUI from AWW3GameMode/AWW3Entity internals. */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3HUDViewModel
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    FName FactionKey;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    FText CommanderDisplayName;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 Funds = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 IncomePerSec = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 PowerProduced = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 PowerConsumed = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 TechTier = 1; // 1..3

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 GeneralPoints = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 TownsOwned = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 TownsTotal = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    float MoralePercent = 100.f;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 SelectedCount = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    bool bHasDozerSelected = false; // Drives Dozer-only Build Palette (P0-UI-03)

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    bool bHasTownSelected = false;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 SelectedTownTier = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 HighestTownTier = 0; // 0..3

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 SelectedTownId = INDEX_NONE;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 ActivePerkCount = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    int32 ActiveUnitCount = 0;

    UPROPERTY(BlueprintReadOnly, Category = "WW3|HUD")
    float MatchTimeSeconds = 0.f;
};
