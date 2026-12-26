#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"

void FWW3TacticalHUDHelper::DrawRectFill(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Color)
{
    if (!Canvas || W <= 0.f || H <= 0.f) return;
    FCanvasTileItem Tile(FVector2D(X, Y), FVector2D(W, H), Color);
    Tile.BlendMode = SE_BLEND_Translucent;
    Canvas->DrawItem(Tile);
}

void FWW3TacticalHUDHelper::DrawLine2D(UCanvas* Canvas, float X1, float Y1, float X2, float Y2, const FLinearColor& Color, float Thickness)
{
    if (!Canvas) return;
    FCanvasLineItem Line(FVector2D(X1, Y1), FVector2D(X2, Y2));
    Line.SetColor(Color);
    Line.LineThickness = Thickness;
    Canvas->DrawItem(Line);
}

void FWW3TacticalHUDHelper::DrawTextStyled(UCanvas* Canvas, const FString& Text, float X, float Y, const FLinearColor& Color, float Scale, bool bLarge, bool bCentered)
{
    if (!Canvas || Text.IsEmpty()) return;
    UFont* Font = GEngine ? (bLarge ? GEngine->GetLargeFont() : GEngine->GetMediumFont()) : nullptr;
    if (!Font && GEngine) Font = GEngine->GetSmallFont();
    if (!Font) return;

    FCanvasTextItem Item(FVector2D(X, Y), FText::FromString(Text), Font, Color);
    Item.Scale = FVector2D(Scale, Scale);
    Item.bCentreX = bCentered;
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.92f), FVector2D(1.f, 1.f));
    Canvas->DrawItem(Item);
}

void FWW3TacticalHUDHelper::DrawBevelPanel(UCanvas* Canvas, float X, float Y, float W, float H,
                                           const FLinearColor& BgColor, const FLinearColor& BorderColor,
                                           const FLinearColor& TopAccent, bool bCornerBrackets)
{
    if (!Canvas) return;
    // Drop shadow
    DrawRectFill(Canvas, X + 2.f, Y + 3.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.45f));
    // Main gunmetal slate body
    DrawRectFill(Canvas, X, Y, W, H, BgColor);
    // Subtle top metallic sheen gradient strip
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Min(18.f, H * 0.25f), FLinearColor(1.f, 1.f, 1.f, 0.045f));
    // Crisp metallic border
    DrawLine2D(Canvas, X, Y, X + W, Y, BorderColor, 1.2f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, BorderColor, 1.2f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, BorderColor, 1.2f);
    DrawLine2D(Canvas, X, Y + H, X, Y, BorderColor, 1.2f);
    // Top brass/faction command accent bar
    if (TopAccent.A > 0.01f)
    {
        DrawRectFill(Canvas, X, Y, W, 2.5f, TopAccent);
    }
    // Signature CoH3 corner steel brackets
    if (bCornerBrackets)
    {
        const float BL = FMath::Min(10.f, FMath::Min(W, H) * 0.22f);
        const FLinearColor BrkCol(0.78f, 0.72f, 0.54f, 0.72f);
        DrawLine2D(Canvas, X, Y, X + BL, Y, BrkCol, 2.f);
        DrawLine2D(Canvas, X, Y, X, Y + BL, BrkCol, 2.f);
        DrawLine2D(Canvas, X + W, Y, X + W - BL, Y, BrkCol, 2.f);
        DrawLine2D(Canvas, X + W, Y, X + W, Y + BL, BrkCol, 2.f);
        DrawLine2D(Canvas, X, Y + H, X + BL, Y + H, BrkCol, 2.f);
        DrawLine2D(Canvas, X, Y + H, X, Y + H - BL, BrkCol, 2.f);
        DrawLine2D(Canvas, X + W, Y + H, X + W - BL, Y + H, BrkCol, 2.f);
        DrawLine2D(Canvas, X + W, Y + H, X + W, Y + H - BL, BrkCol, 2.f);
    }
}

void FWW3TacticalHUDHelper::DrawSegmentedBar(UCanvas* Canvas, float X, float Y, float W, float H, float Ratio01,
                                             const FLinearColor& FillColor, const FLinearColor& BgColor, int32 Segments)
{
    if (!Canvas || W <= 0.f || H <= 0.f) return;
    const float R = FMath::Clamp(Ratio01, 0.f, 1.f);
    DrawRectFill(Canvas, X, Y, W, H, BgColor);
    if (R > 0.002f)
    {
        DrawRectFill(Canvas, X, Y, W * R, H, FillColor);
        // Subtle specular top highlight on bar fill
        DrawRectFill(Canvas, X, Y, W * R, FMath::Max(1.f, H * 0.35f), FLinearColor(1.f, 1.f, 1.f, 0.16f));
    }
    if (Segments > 1)
    {
        const float Step = W / static_cast<float>(Segments);
        for (int32 i = 1; i < Segments; ++i)
        {
            DrawRectFill(Canvas, X + i * Step, Y, 1.2f, H, FLinearColor(0.02f, 0.03f, 0.04f, 0.85f));
        }
    }
    DrawLine2D(Canvas, X, Y, X + W, Y, FLinearColor(0.f, 0.f, 0.f, 0.7f), 1.f);
    DrawLine2D(Canvas, X, Y + H, X + W, Y + H, FLinearColor(0.32f, 0.36f, 0.38f, 0.4f), 1.f);
}

void FWW3TacticalHUDHelper::DrawTexturePortrait(UCanvas* Canvas, UTexture2D* Tex, float X, float Y, float W, float H,
                                                const FLinearColor& FrameAccent, float Alpha)
{
    if (!Canvas) return;
    DrawRectFill(Canvas, X - 1.f, Y - 1.f, W + 2.f, H + 2.f, FLinearColor(0.03f, 0.04f, 0.05f, 0.95f * Alpha));
    if (IsValid(Tex) && Tex->GetResource())
    {
        FCanvasTileItem Tile(FVector2D(X, Y), Tex->GetResource(), FVector2D(W, H), FLinearColor(1.f, 1.f, 1.f, Alpha));
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    }
    else
    {
        DrawRectFill(Canvas, X, Y, W, H, FLinearColor(FrameAccent.R * 0.35f, FrameAccent.G * 0.35f, FrameAccent.B * 0.35f, 0.9f * Alpha));
    }
    // Faction brass border
    DrawLine2D(Canvas, X, Y, X + W, Y, FrameAccent, 1.6f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, FrameAccent, 1.6f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, FrameAccent, 1.6f);
    DrawLine2D(Canvas, X, Y + H, X, Y, FrameAccent, 1.6f);
}

void FWW3TacticalHUDHelper::DrawCoverBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3CoverLevel Cover)
{
    if (!Canvas || Cover == EWW3CoverLevel::None) return;

    FLinearColor ShieldCol(0.95f, 0.80f, 0.18f, 0.98f); // Yellow = Light cover (CoH3)
    FString Glyph = TEXT("L");
    if (Cover == EWW3CoverLevel::Heavy)         { ShieldCol = FLinearColor(0.20f, 0.88f, 0.36f, 0.98f); Glyph = TEXT("H"); }
    else if (Cover == EWW3CoverLevel::Dugout)   { ShieldCol = FLinearColor(0.24f, 0.76f, 0.98f, 0.98f); Glyph = TEXT("D"); }
    else if (Cover == EWW3CoverLevel::Garrison) { ShieldCol = FLinearColor(0.32f, 0.88f, 1.00f, 0.98f); Glyph = TEXT("G"); }

    const float S = 14.f;
    DrawRectFill(Canvas, CenterX - S * 0.5f - 1.f, TopY - 1.f, S + 2.f, S + 2.f, FLinearColor(0.02f, 0.02f, 0.03f, 0.92f));
    DrawRectFill(Canvas, CenterX - S * 0.5f, TopY, S, S, ShieldCol);
    DrawTextStyled(Canvas, Glyph, CenterX, TopY - 1.f, FLinearColor(0.04f, 0.04f, 0.04f, 1.f), 0.72f, false, true);
}

void FWW3TacticalHUDHelper::DrawSuppressionBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3SuppressionState State)
{
    if (!Canvas || State == EWW3SuppressionState::None) return;

    const bool bPinned = (State == EWW3SuppressionState::Pinned);
    const FLinearColor Col = bPinned ? FLinearColor(0.98f, 0.18f, 0.14f, 0.98f) : FLinearColor(0.98f, 0.72f, 0.14f, 0.98f);
    const FString Label = bPinned ? TEXT("PINNED") : TEXT("SUPPRESSED");
    const float W = bPinned ? 54.f : 72.f;
    DrawRectFill(Canvas, CenterX - W * 0.5f, TopY, W, 14.f, FLinearColor(0.05f, 0.02f, 0.02f, 0.90f));
    DrawLine2D(Canvas, CenterX - W * 0.5f, TopY, CenterX + W * 0.5f, TopY, Col, 1.5f);
    DrawTextStyled(Canvas, Label, CenterX, TopY, Col, 0.68f, false, true);
}

void FWW3TacticalHUDHelper::DrawVetStars(UCanvas* Canvas, float LeftX, float TopY, int32 VetRank)
{
    if (!Canvas || VetRank <= 0) return;
    const FLinearColor Gold(1.0f, 0.84f, 0.24f, 1.f);
    for (int32 i = 0; i < FMath::Min(VetRank, 3); ++i)
    {
        const float SX = LeftX + i * 7.f;
        DrawRectFill(Canvas, SX, TopY, 5.f, 5.f, FLinearColor(0.05f, 0.04f, 0.02f, 0.9f));
        DrawRectFill(Canvas, SX + 1.f, TopY + 1.f, 3.f, 3.f, Gold);
    }
}

void FWW3TacticalHUDHelper::DrawAmmoDots(UCanvas* Canvas, float LeftX, float TopY, float Width, float AmmoRatio01, bool bInSupply)
{
    if (!Canvas) return;
    DrawRectFill(Canvas, LeftX, TopY, Width, 2.5f, FLinearColor(0.05f, 0.05f, 0.06f, 0.85f));
    const FLinearColor Col = (AmmoRatio01 <= 0.05f)
        ? FLinearColor(0.96f, 0.22f, 0.16f, 0.98f)
        : (bInSupply ? FLinearColor(0.32f, 0.90f, 0.56f, 0.95f) : FLinearColor(0.96f, 0.78f, 0.26f, 0.95f));
    DrawRectFill(Canvas, LeftX, TopY, Width * FMath::Clamp(AmmoRatio01, 0.f, 1.f), 2.5f, Col);
}

void FWW3TacticalHUDHelper::DrawRadialCooldown(UCanvas* Canvas, float CenterX, float CenterY, float Radius, float CooldownRatio01)
{
    if (!Canvas || CooldownRatio01 <= 0.01f) return;
    const float R = FMath::Clamp(CooldownRatio01, 0.f, 1.f);
    // At 0% charge (CooldownRatio01 >= 0.99f), show a subtle dark overlay only (no bright vertical yellow line)
    if (R >= 0.99f)
    {
        DrawRectFill(Canvas, CenterX - Radius, CenterY - Radius, Radius * 2.f, Radius * 2.f, FLinearColor(0.02f, 0.03f, 0.04f, 0.58f));
        return;
    }
    // Segmented 16-spoke radial clock sweep from 12 o'clock clockwise
    constexpr int32 TotalSlices = 16;
    const int32 ActiveSlices = FMath::CeilToInt(R * TotalSlices);
    const FLinearColor SweepCol(0.02f, 0.03f, 0.04f, 0.66f);
    const FLinearColor EdgeCol(0.96f, 0.78f, 0.28f, 0.78f);
    for (int32 i = 0; i < ActiveSlices; ++i)
    {
        const float Ang = -HALF_PI + (2.f * PI * (i + 0.5f)) / TotalSlices;
        const float X2 = CenterX + FMath::Cos(Ang) * Radius;
        const float Y2 = CenterY + FMath::Sin(Ang) * Radius;
        DrawLine2D(Canvas, CenterX, CenterY, X2, Y2, SweepCol, FMath::Max(3.5f, Radius * 0.34f));
    }
    const float HandAng = -HALF_PI + 2.f * PI * R;
    DrawLine2D(Canvas, CenterX, CenterY, CenterX + FMath::Cos(HandAng) * Radius, CenterY + FMath::Sin(HandAng) * Radius, EdgeCol, 1.5f);
}

bool FWW3TacticalHUDHelper::DrawTacticalButton(UCanvas* Canvas, const FString& Label, const FString& SubLabel, float X, float Y, float W, float H,
                                              const FVector2D& MousePos, bool bHighlighted, bool bEnabled, const FLinearColor& AccentColor,
                                              const FString& HotkeyBadge, float CooldownRatio01, UTexture2D* IconTex)
{
    if (!Canvas) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);

    FLinearColor Bg = bHighlighted
        ? FLinearColor(AccentColor.R * 0.32f + 0.07f, AccentColor.G * 0.32f + 0.08f, AccentColor.B * 0.32f + 0.07f, 0.96f)
        : (bHover && bEnabled ? FLinearColor(0.14f, 0.19f, 0.23f, 0.97f) : FLinearColor(0.065f, 0.085f, 0.105f, 0.94f));
    if (!bEnabled) Bg = FLinearColor(0.04f, 0.046f, 0.054f, 0.82f);

    DrawRectFill(Canvas, X, Y, W, H, Bg);
    // Subtle tactical glass top sheen
    if (bEnabled)
    {
        DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, H * 0.34f, FLinearColor(1.f, 1.f, 1.f, bHover ? 0.09f : 0.04f));
    }

    // Left accent stripe + top micro-accent + crisp metallic outline
    const FLinearColor Strip = bEnabled ? AccentColor : FLinearColor(0.28f, 0.30f, 0.32f, 0.55f);
    DrawRectFill(Canvas, X, Y, 3.f, H, Strip);

    const FLinearColor Border = (bHover && bEnabled)
        ? FLinearColor(0.96f, 0.86f, 0.52f, 0.98f)
        : (bHighlighted ? AccentColor : FLinearColor(0.28f, 0.34f, 0.39f, 0.84f));
    DrawLine2D(Canvas, X, Y, X + W, Y, Border, (bHover || bHighlighted) ? 1.6f : 1.f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, Border, 1.f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, Border, 1.f);

    if (IsValid(IconTex) && IconTex->GetResource() && H >= 44.f)
    {
        // --- ICON-FIRST AAA COMMAND CARD BUTTON ---
        // Reserve top 14px for SubLabel & Hotkey badges and bottom 16px for Label so the icon never collides
        const float TopZoneH = 14.f;
        const float BotZoneH = 16.f;
        const float MidZoneH = FMath::Max(16.f, H - TopZoneH - BotZoneH);
        const float IconDim = FMath::Clamp(MidZoneH, 18.f, 30.f);
        const float IconX = X + (W - IconDim) * 0.5f;
        const float IconY = Y + TopZoneH + (MidZoneH - IconDim) * 0.5f;
        const FLinearColor IconTint = bEnabled
            ? (bHover ? FLinearColor(1.f, 1.f, 1.f, 1.f) : FLinearColor(0.92f, 0.94f, 0.92f, 0.96f))
            : FLinearColor(0.42f, 0.44f, 0.46f, 0.65f);
        FCanvasTileItem IconTile(FVector2D(IconX, IconY), IconTex->GetResource(), FVector2D(IconDim, IconDim), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        // Radial clock-sweep cooldown overlay over icon
        if (CooldownRatio01 > 0.01f)
        {
            DrawRadialCooldown(Canvas, IconX + IconDim * 0.5f, IconY + IconDim * 0.5f, IconDim * 0.50f, CooldownRatio01);
        }

        // Bottom crisp label strip (never truncated mid-word; auto-scales gently if long!)
        DrawRectFill(Canvas, X + 3.f, Y + H - BotZoneH, W - 4.f, BotZoneH - 1.f, FLinearColor(0.02f, 0.03f, 0.04f, 0.80f));
        const FLinearColor TxtCol = bEnabled ? FLinearColor(0.96f, 0.96f, 0.92f, 1.f) : FLinearColor(0.50f, 0.53f, 0.56f, 0.88f);
        const float AutoScale = FMath::Clamp((W - 8.f) / FMath::Max(1.f, Label.Len() * 8.4f), 0.54f, 0.68f);
        DrawTextStyled(Canvas, Label, X + W * 0.5f + 1.f, Y + H - BotZoneH + 0.5f, TxtCol, AutoScale, false, true);

        // Top-left Cost / Status Badge pill (cleanly in reserved top band above icon)
        if (!SubLabel.IsEmpty())
        {
            const bool bIsCost = SubLabel.StartsWith(TEXT("$"));
            const float MaxPillW = FMath::Max(22.f, W - 36.f);
            const float PillW = FMath::Clamp(SubLabel.Len() * 5.6f + 6.f, 22.f, MaxPillW);
            DrawRectFill(Canvas, X + 4.f, Y + 2.f, PillW, 11.5f, FLinearColor(0.02f, 0.03f, 0.04f, 0.92f));
            const FLinearColor SubCol = !bEnabled
                ? FLinearColor(0.55f, 0.55f, 0.55f, 0.85f)
                : (bIsCost ? FLinearColor(0.98f, 0.86f, 0.34f, 1.f) : FLinearColor(0.42f, 0.92f, 0.58f, 1.f));
            DrawTextStyled(Canvas, SubLabel, X + 4.f + PillW * 0.5f, Y + 1.5f, SubCol, 0.55f, false, true);
        }

        // Top-right Hotkey Tag pill
        if (!HotkeyBadge.IsEmpty())
        {
            const float BW = FMath::Clamp(HotkeyBadge.Len() * 5.8f + 6.f, 15.f, 28.f);
            const float BX = X + W - BW - 3.f;
            DrawRectFill(Canvas, BX, Y + 2.f, BW, 11.5f, FLinearColor(0.02f, 0.03f, 0.04f, 0.92f));
            DrawLine2D(Canvas, BX, Y + 2.f, BX + BW, Y + 2.f, Strip, 1.2f);
            DrawTextStyled(Canvas, HotkeyBadge, BX + BW * 0.5f, Y + 1.5f, FLinearColor(0.98f, 0.88f, 0.50f, 1.f), 0.55f, false, true);
        }
        return bHover;
    }

    // --- FALLBACK TEXT BUTTON (menus, mini radar controls) ---
    if (CooldownRatio01 > 0.01f)
    {
        const float CH = H * FMath::Clamp(CooldownRatio01, 0.f, 1.f);
        DrawRectFill(Canvas, X, Y + H - CH, W, CH, FLinearColor(0.02f, 0.02f, 0.03f, 0.55f));
    }

    if (!HotkeyBadge.IsEmpty())
    {
        const float BW = FMath::Clamp(HotkeyBadge.Len() * 6.2f + 7.f, 16.f, 34.f);
        const float BX = X + W - BW - 4.f;
        DrawRectFill(Canvas, BX, Y + 3.f, BW, 14.f, FLinearColor(0.02f, 0.03f, 0.04f, 0.92f));
        DrawLine2D(Canvas, BX, Y + 3.f, BX + BW, Y + 3.f, Strip, 1.f);
        DrawTextStyled(Canvas, HotkeyBadge, BX + BW * 0.5f, Y + 2.5f, FLinearColor(0.96f, 0.86f, 0.48f, 1.f), 0.64f, false, true);
    }

    const FLinearColor TxtCol = bEnabled ? FLinearColor(0.95f, 0.95f, 0.92f, 1.f) : FLinearColor(0.46f, 0.49f, 0.52f, 0.88f);
    const float MainScale = FMath::Clamp((W - 14.f) / FMath::Max(1.f, Label.Len() * 8.6f), 0.58f, (H >= 42.f) ? 0.78f : 0.72f);
    DrawTextStyled(Canvas, Label, X + 8.f, Y + (SubLabel.IsEmpty() ? (H * 0.5f - 6.f) : 5.f), TxtCol, MainScale, false, false);
    if (!SubLabel.IsEmpty())
    {
        const FLinearColor SubCol = bEnabled ? FLinearColor(0.76f, 0.84f, 0.74f, 0.95f) : FLinearColor(0.38f, 0.40f, 0.42f, 0.82f);
        DrawTextStyled(Canvas, SubLabel, X + 8.f, Y + H - 16.f, SubCol, (W < 120.f) ? 0.64f : 0.70f, false, false);
    }
    return bHover;
}
