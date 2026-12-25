#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"

class UCanvas;

/** CoH3-style tactical HUD drawing utilities (cover shields, suppression icons, clickable menu/command buttons). */
class WW3RTSUI_API FWW3TacticalHUDHelper
{
public:
    static void DrawCoverBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3CoverLevel Cover);
    static void DrawSuppressionBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3SuppressionState State);
    static void DrawAmmoDots(UCanvas* Canvas, float LeftX, float TopY, float Width, float AmmoRatio01, bool bInSupply);
    static bool DrawTacticalButton(UCanvas* Canvas, const FString& Label, const FString& SubLabel, float X, float Y, float W, float H,
                                   const FVector2D& MousePos, bool bHighlighted, bool bEnabled, const FLinearColor& AccentColor);
};
