#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"

class UCanvas;
class UTexture2D;

/** Company of Heroes 3-grade tactical HUD drawing utilities:
 *  beveled gunmetal/brass military panels, segmented bars, commander portraits,
 *  cover shields, suppression badges, veterancy stars, and responsive command cards. */
class WW3RTSUI_API FWW3TacticalHUDHelper
{
public:
    static void DrawRectFill(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Color);
    static void DrawLine2D(UCanvas* Canvas, float X1, float Y1, float X2, float Y2, const FLinearColor& Color, float Thickness = 1.f);
    static void DrawTextStyled(UCanvas* Canvas, const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f, bool bLarge = false, bool bCentered = false);
    static FVector2D MeasureText(UCanvas* Canvas, const FString& Text, float Scale = 1.f, bool bLarge = false);
    static FString TruncateToWidth(UCanvas* Canvas, const FString& Text, float MaxWidthPx, float Scale = 1.f, bool bLarge = false);

    static void DrawBevelPanel(UCanvas* Canvas, float X, float Y, float W, float H,
                               const FLinearColor& BgColor, const FLinearColor& BorderColor,
                               const FLinearColor& TopAccent = FLinearColor(0.84f, 0.68f, 0.28f, 0.90f),
                               bool bCornerBrackets = true);

    static void DrawSegmentedBar(UCanvas* Canvas, float X, float Y, float W, float H, float Ratio01,
                                 const FLinearColor& FillColor, const FLinearColor& BgColor, int32 Segments = 0);

    static void DrawTexturePortrait(UCanvas* Canvas, UTexture2D* Tex, float X, float Y, float W, float H,
                                    const FLinearColor& FrameAccent, float Alpha = 1.f);

    static void DrawIconCard(UCanvas* Canvas, UTexture2D* IconTex, float X, float Y, float W, float H,
                             const FLinearColor& FrameAccent, UTexture2D* CornerFlagTex = nullptr,
                             const FString& FallbackCode = FString());

    static void DrawUnitClassShield(UCanvas* Canvas, float X, float Y, float Size,
                                    const FLinearColor& TeamColor, const FString& ClassGlyph, bool bHero = false);

    static void DrawCoverBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3CoverLevel Cover);
    static void DrawSuppressionBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3SuppressionState State);
    static void DrawVetStars(UCanvas* Canvas, float LeftX, float TopY, int32 VetRank, float Scale = 1.f);
    static void DrawAmmoDots(UCanvas* Canvas, float LeftX, float TopY, float Width, float AmmoRatio01, bool bInSupply);

    static bool DrawTacticalButton(UCanvas* Canvas, const FString& Label, const FString& SubLabel, float X, float Y, float W, float H,
                                   const FVector2D& MousePos, bool bHighlighted, bool bEnabled, const FLinearColor& AccentColor,
                                   const FString& HotkeyBadge = FString(), float CooldownRatio01 = 0.f, UTexture2D* IconTex = nullptr,
                                   const FString& RightMetaBadge = FString(), const FLinearColor& RightMetaColor = FLinearColor(0.24f, 0.94f, 0.44f, 1.f),
                                   const FString& LockTierTag = FString());

    static void DrawRadialCooldown(UCanvas* Canvas, float CenterX, float CenterY, float Radius, float CooldownRatio01);
};
