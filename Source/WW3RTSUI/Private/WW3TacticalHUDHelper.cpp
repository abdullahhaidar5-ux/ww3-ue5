#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "CanvasItem.h"

static void DrawRectFill(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& C)
{
    FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), C);
    Tile.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Tile);
}

static void DrawTextWithShadow(UCanvas* Canvas, const FString& Text, float X, float Y, const FLinearColor& C, float Scale = 1.f)
{
    UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
    if (!Font) return;
    FCanvasTextItem Sh(FVector2D(X + 1.f, Y + 1.f), FText::FromString(Text), Font, FLinearColor(0.f, 0.f, 0.f, 0.9f));
    Sh.Scale = FVector2D(Scale, Scale);
    Canvas->DrawItem(Sh);
    FCanvasTextItem Tx(FVector2D(X, Y), FText::FromString(Text), Font, C);
    Tx.Scale = FVector2D(Scale, Scale);
    Canvas->DrawItem(Tx);
}

void FWW3TacticalHUDHelper::DrawCoverBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3CoverLevel Cover)
{
    if (!Canvas || Cover == EWW3CoverLevel::None) return;

    FLinearColor ShieldCol(0.95f, 0.82f, 0.22f, 0.95f); // Yellow = Light cover (CoH3)
    FString Glyph = TEXT("L");
    if (Cover == EWW3CoverLevel::Heavy)         { ShieldCol = FLinearColor(0.22f, 0.90f, 0.36f, 0.98f); Glyph = TEXT("H"); }
    else if (Cover == EWW3CoverLevel::Dugout)   { ShieldCol = FLinearColor(0.28f, 0.78f, 0.98f, 0.98f); Glyph = TEXT("D"); }
    else if (Cover == EWW3CoverLevel::Garrison) { ShieldCol = FLinearColor(0.35f, 0.88f, 1.00f, 0.98f); Glyph = TEXT("G"); }

    const float S = 14.f;
    DrawRectFill(Canvas, CenterX - S * 0.5f - 1.f, TopY - 1.f, S + 2.f, S + 2.f, FLinearColor(0.f, 0.f, 0.f, 0.85f));
    DrawRectFill(Canvas, CenterX - S * 0.5f, TopY, S, S, ShieldCol);
    DrawTextWithShadow(Canvas, Glyph, CenterX - 3.5f, TopY + 1.f, FLinearColor::Black, 0.85f);
}

void FWW3TacticalHUDHelper::DrawSuppressionBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3SuppressionState State)
{
    if (!Canvas || State == EWW3SuppressionState::None) return;

    const bool bPinned = (State == EWW3SuppressionState::Pinned);
    const FLinearColor Col = bPinned ? FLinearColor(0.96f, 0.16f, 0.14f, 0.98f) : FLinearColor(0.98f, 0.72f, 0.14f, 0.96f);
    const FString Label = bPinned ? TEXT("PINNED") : TEXT("SUPP");
    const float W = bPinned ? 48.f : 38.f;
    DrawRectFill(Canvas, CenterX - W * 0.5f, TopY, W, 13.f, FLinearColor(0.05f, 0.02f, 0.02f, 0.85f));
    DrawTextWithShadow(Canvas, Label, CenterX - W * 0.5f + 4.f, TopY + 1.f, Col, 0.8f);
}

void FWW3TacticalHUDHelper::DrawAmmoDots(UCanvas* Canvas, float LeftX, float TopY, float Width, float AmmoRatio01, bool bInSupply)
{
    if (!Canvas) return;
    DrawRectFill(Canvas, LeftX, TopY, Width, 3.f, FLinearColor(0.08f, 0.08f, 0.08f, 0.8f));
    const FLinearColor Col = (AmmoRatio01 <= 0.05f)
        ? FLinearColor(0.95f, 0.22f, 0.18f, 0.95f)
        : (bInSupply ? FLinearColor(0.32f, 0.92f, 0.52f, 0.95f) : FLinearColor(0.96f, 0.82f, 0.30f, 0.95f));
    DrawRectFill(Canvas, LeftX, TopY, Width * FMath::Clamp(AmmoRatio01, 0.f, 1.f), 3.f, Col);
}

bool FWW3TacticalHUDHelper::DrawTacticalButton(UCanvas* Canvas, const FString& Label, const FString& SubLabel, float X, float Y, float W, float H,
                                              const FVector2D& MousePos, bool bHighlighted, bool bEnabled, const FLinearColor& AccentColor)
{
    if (!Canvas) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);

    FLinearColor Bg = bHighlighted
        ? FLinearColor(AccentColor.R * 0.35f, AccentColor.G * 0.35f, AccentColor.B * 0.35f, 0.94f)
        : (bHover && bEnabled ? FLinearColor(0.16f, 0.20f, 0.24f, 0.94f) : FLinearColor(0.08f, 0.10f, 0.12f, 0.88f));
    if (!bEnabled) Bg = FLinearColor(0.05f, 0.05f, 0.06f, 0.72f);

    DrawRectFill(Canvas, X, Y, W, H, Bg);
    // Left tactical accent strip
    const FLinearColor Strip = bEnabled ? AccentColor : FLinearColor(0.3f, 0.3f, 0.3f, 0.5f);
    DrawRectFill(Canvas, X, Y, 3.f, H, Strip);
    // Top border highlight on hover
    if (bHover && bEnabled)
    {
        DrawRectFill(Canvas, X, Y, W, 2.f, FLinearColor(0.9f, 0.92f, 0.95f, 0.85f));
    }

    const FLinearColor TxtCol = bEnabled ? FLinearColor(0.94f, 0.95f, 0.96f, 1.f) : FLinearColor(0.48f, 0.50f, 0.52f, 0.9f);
    DrawTextWithShadow(Canvas, Label, X + 9.f, Y + 6.f, TxtCol, 0.95f);
    if (!SubLabel.IsEmpty())
    {
        DrawTextWithShadow(Canvas, SubLabel, X + 9.f, Y + H - 18.f, bEnabled ? FLinearColor(0.75f, 0.82f, 0.76f, 0.95f) : FLinearColor(0.4f, 0.4f, 0.4f, 0.8f), 0.82f);
    }
    return bHover;
}
