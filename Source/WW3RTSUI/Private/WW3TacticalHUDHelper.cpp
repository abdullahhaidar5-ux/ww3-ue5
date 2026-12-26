#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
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

FVector2D FWW3TacticalHUDHelper::MeasureText(UCanvas* Canvas, const FString& Text, float Scale, bool bLarge)
{
    if (!Canvas || Text.IsEmpty()) return FVector2D::ZeroVector;
    UFont* Font = GEngine ? (bLarge ? GEngine->GetLargeFont() : GEngine->GetMediumFont()) : nullptr;
    if (!Font && GEngine) Font = GEngine->GetSmallFont();
    if (!Font) return FVector2D(Text.Len() * 8.f * Scale, 14.f * Scale);

    float XL = 0.f, YL = 0.f;
    Canvas->TextSize(Font, Text, XL, YL, Scale, Scale);
    return FVector2D(XL, YL);
}

FString FWW3TacticalHUDHelper::TruncateToWidth(UCanvas* Canvas, const FString& Text, float MaxWidthPx, float Scale, bool bLarge)
{
    if (!Canvas || Text.IsEmpty() || MaxWidthPx <= 4.f) return Text;
    if (MeasureText(Canvas, Text, Scale, bLarge).X <= MaxWidthPx) return Text;

    static const FString Ellipsis(TEXT(".."));
    int32 Lo = 1;
    int32 Hi = Text.Len();
    int32 Best = 1;
    while (Lo <= Hi)
    {
        const int32 Mid = (Lo + Hi) / 2;
        const FString Candidate = Text.Left(Mid).TrimEnd() + Ellipsis;
        if (MeasureText(Canvas, Candidate, Scale, bLarge).X <= MaxWidthPx)
        {
            Best = Mid;
            Lo = Mid + 1;
        }
        else
        {
            Hi = Mid - 1;
        }
    }
    return Text.Left(Best).TrimEnd() + Ellipsis;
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

void FWW3TacticalHUDHelper::DrawIconCard(UCanvas* Canvas, UTexture2D* IconTex, float X, float Y, float W, float H,
                                        const FLinearColor& FrameAccent, UTexture2D* CornerFlagTex,
                                        const FString& FallbackCode)
{
    if (!Canvas || W <= 2.f || H <= 2.f) return;

    // Outer recessed gunmetal socket (#080C10)
    DrawRectFill(Canvas, X - 1.f, Y - 1.f, W + 2.f, H + 2.f, FLinearColor(0.02f, 0.028f, 0.038f, 0.96f));
    DrawRectFill(Canvas, X, Y, W, H, FLinearColor(0.048f, 0.068f, 0.092f, 0.96f));
    // Subtle top tactical sheen inside socket
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Max(4.f, H * 0.28f), FLinearColor(1.f, 1.f, 1.f, 0.045f));

    // Centered crisp tactical icon
    const float InnerPad = FMath::Clamp(W * 0.10f, 3.f, 8.f);
    const float IconDim = FMath::Max(8.f, FMath::Min(W, H) - InnerPad * 2.f);
    const float IconX = X + (W - IconDim) * 0.5f;
    const float IconY = Y + (H - IconDim) * 0.5f;
    if (IsValid(IconTex) && IconTex->GetResource())
    {
        FCanvasTileItem Tile(FVector2D(IconX, IconY), IconTex->GetResource(), FVector2D(IconDim, IconDim), FLinearColor(0.96f, 0.97f, 0.95f, 1.f));
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    }
    else if (!FallbackCode.IsEmpty())
    {
        DrawTextStyled(Canvas, FallbackCode.Left(3).ToUpper(), X + W * 0.5f, Y + H * 0.34f, FrameAccent, FMath::Clamp(W / 64.f, 0.55f, 0.95f), false, true);
    }

    // 4-sided 1px steel border + 2px top-left tactical highlight + corner L-ticks
    const FLinearColor SteelBorder(0.32f, 0.39f, 0.46f, 0.92f);
    DrawLine2D(Canvas, X, Y, X + W, Y, SteelBorder, 1.f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, SteelBorder, 1.f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, SteelBorder, 1.f);
    DrawLine2D(Canvas, X, Y + H, X, Y, SteelBorder, 1.f);
    DrawRectFill(Canvas, X, Y, W, 2.f, FrameAccent);

    const float Tick = FMath::Clamp(W * 0.12f, 4.f, 8.f);
    const FLinearColor TickCol(0.95f, 0.82f, 0.38f, 0.88f);
    DrawLine2D(Canvas, X, Y, X + Tick, Y, TickCol, 1.8f);
    DrawLine2D(Canvas, X, Y, X, Y + Tick, TickCol, 1.8f);
    DrawLine2D(Canvas, X + W, Y, X + W - Tick, Y, TickCol, 1.8f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + Tick, TickCol, 1.8f);
    DrawLine2D(Canvas, X, Y + H, X + Tick, Y + H, TickCol, 1.8f);
    DrawLine2D(Canvas, X, Y + H, X, Y + H - Tick, TickCol, 1.8f);
    DrawLine2D(Canvas, X + W, Y + H, X + W - Tick, Y + H, TickCol, 1.8f);
    DrawLine2D(Canvas, X + W, Y + H, X + W, Y + H - Tick, TickCol, 1.8f);

    // Small faction flag / crest corner badge at bottom-right
    const float FlagW = FMath::Clamp(W * 0.38f, 15.f, 30.f);
    const float FlagH = FMath::RoundToFloat(FlagW * 0.62f);
    const float FlagX = X + W - FlagW - 2.f;
    const float FlagY = Y + H - FlagH - 2.f;
    if (IsValid(CornerFlagTex) && CornerFlagTex->GetResource())
    {
        DrawRectFill(Canvas, FlagX - 1.f, FlagY - 1.f, FlagW + 2.f, FlagH + 2.f, FLinearColor(0.02f, 0.025f, 0.03f, 0.96f));
        FCanvasTileItem FlagTile(FVector2D(FlagX, FlagY), CornerFlagTex->GetResource(), FVector2D(FlagW, FlagH), FLinearColor::White);
        FlagTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(FlagTile);
        DrawLine2D(Canvas, FlagX - 1.f, FlagY - 1.f, FlagX + FlagW + 1.f, FlagY - 1.f, FrameAccent, 1.f);
        DrawLine2D(Canvas, FlagX + FlagW + 1.f, FlagY - 1.f, FlagX + FlagW + 1.f, FlagY + FlagH + 1.f, FrameAccent, 1.f);
        DrawLine2D(Canvas, FlagX + FlagW + 1.f, FlagY + FlagH + 1.f, FlagX - 1.f, FlagY + FlagH + 1.f, FrameAccent, 1.f);
        DrawLine2D(Canvas, FlagX - 1.f, FlagY + FlagH + 1.f, FlagX - 1.f, FlagY - 1.f, FrameAccent, 1.f);
    }
    else if (!FallbackCode.IsEmpty())
    {
        DrawRectFill(Canvas, FlagX - 1.f, FlagY - 1.f, FlagW + 2.f, FlagH + 2.f, FLinearColor(0.02f, 0.025f, 0.03f, 0.95f));
        DrawRectFill(Canvas, FlagX, FlagY, FlagW, FlagH, FLinearColor(FrameAccent.R * 0.55f, FrameAccent.G * 0.55f, FrameAccent.B * 0.55f, 0.95f));
        DrawLine2D(Canvas, FlagX, FlagY, FlagX + FlagW, FlagY, FrameAccent, 1.f);
        DrawTextStyled(Canvas, FallbackCode.Left(2).ToUpper(), FlagX + FlagW * 0.5f, FlagY - 0.5f, FLinearColor(0.98f, 0.97f, 0.92f, 1.f), 0.46f, false, true);
    }
}

void FWW3TacticalHUDHelper::DrawUnitClassShield(UCanvas* Canvas, float X, float Y, float Size,
                                               const FLinearColor& TeamColor, const FString& ClassGlyph, bool bHero)
{
    if (!Canvas || Size <= 4.f) return;

    // CoH3-style compact tactical shield badge with dark 1px backing plate & tapered lower chevron tip
    const float W = Size;
    const float BodyH = FMath::RoundToFloat(Size * 0.72f);
    const float TipH = Size - BodyH;
    const float CX = X + W * 0.5f;

    // Dark outline plate
    DrawRectFill(Canvas, X - 1.f, Y - 1.f, W + 2.f, BodyH + 2.f, FLinearColor(0.02f, 0.025f, 0.035f, 0.92f));
    DrawRectFill(Canvas, X + 1.f, Y + BodyH, W - 2.f, FMath::Max(1.f, TipH * 0.65f), FLinearColor(0.02f, 0.025f, 0.035f, 0.92f));

    // Shield inner body (deep steel base + subtle team-color crest fill)
    const FLinearColor FillCol(TeamColor.R * 0.78f, TeamColor.G * 0.78f, TeamColor.B * 0.78f, 0.94f);
    DrawRectFill(Canvas, X, Y, W, BodyH, FillCol);
    DrawRectFill(Canvas, X + 1.5f, Y + BodyH, FMath::Max(2.f, W - 3.f), FMath::Max(1.f, TipH * 0.5f), FillCol);
    // Subtle upper metallic sheen
    DrawRectFill(Canvas, X, Y, W, FMath::Max(1.5f, BodyH * 0.30f), FLinearColor(1.f, 1.f, 1.f, 0.22f));

    // Crisp outer border lines forming the shield silhouette
    const FLinearColor Rim = bHero ? FLinearColor(1.0f, 0.88f, 0.30f, 0.98f) : FLinearColor(0.10f, 0.13f, 0.17f, 0.95f);
    DrawLine2D(Canvas, X, Y, X + W, Y, Rim, 1.f);
    DrawLine2D(Canvas, X, Y, X, Y + BodyH, Rim, 1.f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + BodyH, Rim, 1.f);
    DrawLine2D(Canvas, X, Y + BodyH, CX, Y + Size, Rim, 1.1f);
    DrawLine2D(Canvas, X + W, Y + BodyH, CX, Y + Size, Rim, 1.1f);

    if (!ClassGlyph.IsEmpty())
    {
        const FLinearColor GlyphCol = bHero ? FLinearColor(0.06f, 0.05f, 0.02f, 1.f) : FLinearColor(0.04f, 0.05f, 0.06f, 1.f);
        DrawTextStyled(Canvas, ClassGlyph.Left(1), CX, Y - 1.5f, GlyphCol, FMath::Clamp(Size / 19.5f, 0.46f, 0.72f), false, true);
    }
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

void FWW3TacticalHUDHelper::DrawVetStars(UCanvas* Canvas, float LeftX, float TopY, int32 VetRank, float Scale)
{
    if (!Canvas || VetRank <= 0) return;

    const int32 Rank = FMath::Clamp(VetRank, 1, 3);
    const float S = FMath::Clamp(Scale, 0.72f, 1.65f);
    const float BadgeW = FMath::RoundToFloat(10.f * S);
    const float BadgeH = FMath::RoundToFloat(((Rank == 3) ? 12.f : (Rank == 2 ? 10.f : 8.f)) * S);
    const float CX = LeftX + BadgeW * 0.5f;

    // Dark gunmetal backing plate with 1px brass/dark outline
    DrawRectFill(Canvas, LeftX - 1.f, TopY - 1.f, BadgeW + 2.f, BadgeH + 2.f, FLinearColor(0.02f, 0.025f, 0.035f, 0.94f));
    DrawRectFill(Canvas, LeftX, TopY, BadgeW, BadgeH, FLinearColor(0.06f, 0.075f, 0.095f, 0.92f));
    const FLinearColor PlateRim = (Rank >= 3)
        ? FLinearColor(1.0f, 0.86f, 0.28f, 0.92f)
        : FLinearColor(0.68f, 0.56f, 0.24f, 0.75f);
    DrawLine2D(Canvas, LeftX, TopY, LeftX + BadgeW, TopY, PlateRim, 1.f);
    DrawLine2D(Canvas, LeftX + BadgeW, TopY, LeftX + BadgeW, TopY + BadgeH, PlateRim, 1.f);
    DrawLine2D(Canvas, LeftX + BadgeW, TopY + BadgeH, LeftX, TopY + BadgeH, PlateRim, 1.f);
    DrawLine2D(Canvas, LeftX, TopY + BadgeH, LeftX, TopY, PlateRim, 1.f);

    const FLinearColor GoldHi(1.0f, 0.88f, 0.28f, 1.f);
    const FLinearColor GoldDeep(0.86f, 0.64f, 0.14f, 1.f);
    const float HalfSpan = FMath::Max(2.5f, BadgeW * 0.34f);
    const float ChevDrop = FMath::Max(2.2f, 2.6f * S);
    const float Thick = FMath::Clamp(1.6f * S, 1.3f, 2.6f);

    auto DrawChevron = [&](float ApexY)
    {
        // Subtle 1px drop shadow + crisp gold chevron arms
        DrawLine2D(Canvas, CX - HalfSpan, ApexY + ChevDrop + 0.8f, CX, ApexY + 0.8f, GoldDeep, Thick);
        DrawLine2D(Canvas, CX, ApexY + 0.8f, CX + HalfSpan, ApexY + ChevDrop + 0.8f, GoldDeep, Thick);
        DrawLine2D(Canvas, CX - HalfSpan, ApexY + ChevDrop, CX, ApexY, GoldHi, Thick);
        DrawLine2D(Canvas, CX, ApexY, CX + HalfSpan, ApexY + ChevDrop, GoldHi, Thick);
    };

    if (Rank == 1)
    {
        DrawChevron(TopY + BadgeH * 0.32f);
    }
    else if (Rank == 2)
    {
        DrawChevron(TopY + BadgeH * 0.20f);
        DrawChevron(TopY + BadgeH * 0.52f);
    }
    else
    {
        // Rank 3 Heroic: crisp gold star diamond above two stacked chevrons
        const float StarY = TopY + 2.5f * S;
        const float SR = FMath::Max(1.6f, 1.9f * S);
        DrawLine2D(Canvas, CX, StarY - SR, CX + SR, StarY, GoldHi, 1.4f);
        DrawLine2D(Canvas, CX + SR, StarY, CX, StarY + SR, GoldHi, 1.4f);
        DrawLine2D(Canvas, CX, StarY + SR, CX - SR, StarY, GoldHi, 1.4f);
        DrawLine2D(Canvas, CX - SR, StarY, CX, StarY - SR, GoldHi, 1.4f);
        DrawRectFill(Canvas, CX - 1.f, StarY - 1.f, 2.f, 2.f, FLinearColor(1.f, 0.96f, 0.64f, 1.f));
        DrawChevron(TopY + BadgeH * 0.44f);
        DrawChevron(TopY + BadgeH * 0.68f);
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
                                              const FString& HotkeyBadge, float CooldownRatio01, UTexture2D* IconTex,
                                              const FString& RightMetaBadge, const FLinearColor& RightMetaColor,
                                              const FString& LockTierTag)
{
    if (!Canvas || W <= 1.f || H <= 1.f) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);
    const bool bActiveLook = bHighlighted || (bHover && bEnabled);

    // AAA CoD MW + CoH3 + Zero Hour translucent gunmetal-slate fill (#0E1319 @ 0.92)
    FLinearColor Bg(0.055f, 0.075f, 0.098f, 0.92f);
    if (!bEnabled)
    {
        Bg = FLinearColor(0.032f, 0.038f, 0.048f, 0.88f);
    }
    else if (bHighlighted)
    {
        Bg = FLinearColor(
            FMath::Clamp(AccentColor.R * 0.24f + 0.06f, 0.f, 0.36f),
            FMath::Clamp(AccentColor.G * 0.24f + 0.08f, 0.f, 0.36f),
            FMath::Clamp(AccentColor.B * 0.22f + 0.07f, 0.f, 0.34f),
            0.96f);
    }
    else if (bHover)
    {
        Bg = FLinearColor(0.115f, 0.155f, 0.205f, 0.96f);
    }

    DrawRectFill(Canvas, X, Y, W, H, Bg);

    // Subtle top tactical glass sheen + 2px top-left tactical highlight
    if (bEnabled)
    {
        DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Max(2.f, H * 0.30f),
            FLinearColor(1.f, 1.f, 1.f, bHover ? 0.085f : 0.038f));
    }

    const FLinearColor Strip = bEnabled
        ? (bHighlighted ? FLinearColor(FMath::Min(1.f, AccentColor.R + 0.12f), FMath::Min(1.f, AccentColor.G + 0.12f), FMath::Min(1.f, AccentColor.B + 0.08f), 1.f) : AccentColor)
        : FLinearColor(0.26f, 0.29f, 0.33f, 0.58f);

    // Left accent stripe + 2px top-left tactical highlight bar
    DrawRectFill(Canvas, X, Y, 2.5f, H, Strip);
    if (bEnabled)
    {
        DrawRectFill(Canvas, X, Y, FMath::Min(W * 0.38f, 18.f), 2.f,
            bActiveLook ? FLinearColor(0.98f, 0.86f, 0.42f, 0.96f) : FLinearColor(Strip.R, Strip.G, Strip.B, 0.72f));
    }

    // Crisp 4-sided 1px steel border
    const FLinearColor Border = (bHover && bEnabled)
        ? FLinearColor(0.98f, 0.86f, 0.44f, 0.98f)
        : (bHighlighted
            ? FLinearColor(AccentColor.R, AccentColor.G, AccentColor.B, 0.96f)
            : (bEnabled ? FLinearColor(0.26f, 0.33f, 0.40f, 0.86f) : FLinearColor(0.18f, 0.21f, 0.25f, 0.74f)));
    const float BorderThick = bActiveLook ? 1.25f : 1.f;
    DrawLine2D(Canvas, X, Y, X + W, Y, Border, BorderThick);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, Border, 1.f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, Border, 1.f);
    DrawLine2D(Canvas, X, Y + H, X, Y, Border, 1.f);

    // 3px corner L-ticks on hover / active / selected
    if (bActiveLook)
    {
        const float Tick = FMath::Clamp(FMath::Min(W, H) * 0.16f, 3.f, 6.f);
        const FLinearColor TickCol = (bHover && bEnabled)
            ? FLinearColor(1.0f, 0.88f, 0.42f, 1.f)
            : FLinearColor(FMath::Min(1.f, AccentColor.R + 0.18f), FMath::Min(1.f, AccentColor.G + 0.18f), FMath::Min(1.f, AccentColor.B + 0.12f), 0.98f);
        DrawLine2D(Canvas, X, Y, X + Tick, Y, TickCol, 1.8f);
        DrawLine2D(Canvas, X, Y, X, Y + Tick, TickCol, 1.8f);
        DrawLine2D(Canvas, X + W, Y, X + W - Tick, Y, TickCol, 1.8f);
        DrawLine2D(Canvas, X + W, Y, X + W, Y + Tick, TickCol, 1.8f);
        DrawLine2D(Canvas, X, Y + H, X + Tick, Y + H, TickCol, 1.8f);
        DrawLine2D(Canvas, X, Y + H, X, Y + H - Tick, TickCol, 1.8f);
        DrawLine2D(Canvas, X + W, Y + H, X + W - Tick, Y + H, TickCol, 1.8f);
        DrawLine2D(Canvas, X + W, Y + H, X + W, Y + H - Tick, TickCol, 1.8f);
    }

    const bool bHasValidIcon = IsValid(IconTex) && IconTex->GetResource() != nullptr;
    const bool bHasMetaRow = !SubLabel.IsEmpty() || !RightMetaBadge.IsEmpty();
    const FLinearColor SubColorResolved = !bEnabled
        ? FLinearColor(0.56f, 0.58f, 0.62f, 0.88f)
        : (SubLabel.StartsWith(TEXT("$"))
            ? FLinearColor(0.98f, 0.84f, 0.30f, 1.f)
            : (SubLabel.Contains(TEXT("READY")) || SubLabel.Contains(TEXT("LAUNCH")) || SubLabel.Contains(TEXT("ACTIVE"))
                ? FLinearColor(0.30f, 0.94f, 0.54f, 1.f)
                : FLinearColor(0.76f, 0.84f, 0.88f, 0.96f)));

    auto DrawCornerPill = [&](const FString& Tag, float PillX, float PillY, float PillH, const FLinearColor& RimCol, const FLinearColor& TextCol, float Scale) -> float
    {
        if (Tag.IsEmpty()) return 0.f;
        const FVector2D Sz = MeasureText(Canvas, Tag, Scale);
        const float PW = FMath::Clamp(Sz.X + 6.f, 14.f, W * 0.48f);
        DrawRectFill(Canvas, PillX, PillY, PW, PillH, FLinearColor(0.02f, 0.03f, 0.045f, 0.94f));
        DrawLine2D(Canvas, PillX, PillY, PillX + PW, PillY, RimCol, 1.1f);
        DrawLine2D(Canvas, PillX, PillY + PillH, PillX + PW, PillY + PillH, FLinearColor(0.18f, 0.22f, 0.26f, 0.8f), 0.8f);
        DrawTextStyled(Canvas, Tag, PillX + PW * 0.5f, PillY + FMath::Max(0.f, (PillH - Sz.Y) * 0.35f), TextCol, Scale, false, true);
        return PW;
    };

    // Helper: draw bottom metadata row ($Cost left-amber + PowerDelta right-emerald/coral) with zero overlap
    auto DrawMetaRow = [&](float RowX, float RowY, float RowW, float RowH, float BaseScale)
    {
        if (!bHasMetaRow || RowW <= 8.f) return;
        const float MetaScale = FMath::Clamp(BaseScale, 0.46f, 0.64f);
        const float RightW = RightMetaBadge.IsEmpty() ? 0.f : MeasureText(Canvas, RightMetaBadge, MetaScale).X;
        const float LeftAvailW = FMath::Max(8.f, RowW - (RightW > 0.f ? (RightW + 4.f) : 0.f));

        if (!SubLabel.IsEmpty())
        {
            const FString CleanSub = TruncateToWidth(Canvas, SubLabel, LeftAvailW, MetaScale);
            const float SubY = RowY + FMath::Max(0.f, (RowH - MeasureText(Canvas, CleanSub, MetaScale).Y) * 0.4f);
            DrawTextStyled(Canvas, CleanSub, RowX, SubY, SubColorResolved, MetaScale, false, false);
        }
        if (!RightMetaBadge.IsEmpty())
        {
            const FString CleanRight = TruncateToWidth(Canvas, RightMetaBadge, FMath::Max(16.f, RowW * 0.52f), MetaScale);
            const FVector2D RSz = MeasureText(Canvas, CleanRight, MetaScale);
            const FLinearColor RCol = bEnabled ? RightMetaColor : FLinearColor(RightMetaColor.R * 0.65f, RightMetaColor.G * 0.65f, RightMetaColor.B * 0.65f, 0.78f);
            const float RX = RowX + RowW - RSz.X;
            const float RY = RowY + FMath::Max(0.f, (RowH - RSz.Y) * 0.4f);
            DrawTextStyled(Canvas, CleanRight, RX, RY, RCol, MetaScale, false, false);
        }
    };

    // =========================================================================
    // MODE 1: TALL ICON-FIRST AAA COMMAND CARD (H >= 48px — 900p/1080p/1440p/4K)
    // =========================================================================
    if (bHasValidIcon && H >= 48.f)
    {
        const float MetaH = bHasMetaRow ? FMath::Clamp(H * 0.21f, 11.5f, 16.f) : 0.f;
        const float TitleH = FMath::Clamp(H * 0.23f, 12.f, 18.f);
        const float IconZoneH = FMath::Max(18.f, H - TitleH - MetaH - 3.f);
        const float IconDim = FMath::Clamp(IconZoneH - 4.f, 16.f, 28.f);
        const float SockDim = IconDim + 4.f;
        const float SockX = X + (W - SockDim) * 0.5f;
        const float SockY = Y + 2.f + FMath::Max(0.f, (IconZoneH - SockDim) * 0.5f);

        // Recessed dark icon socket frame
        DrawRectFill(Canvas, SockX, SockY, SockDim, SockDim, FLinearColor(0.025f, 0.036f, 0.050f, 0.95f));
        const FLinearColor SockRim = bActiveLook ? FLinearColor(Border.R, Border.G, Border.B, 0.75f) : FLinearColor(0.20f, 0.26f, 0.32f, 0.82f);
        DrawLine2D(Canvas, SockX, SockY, SockX + SockDim, SockY, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY, SockX + SockDim, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY + SockDim, SockX, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX, SockY + SockDim, SockX, SockY, SockRim, 1.f);

        const FLinearColor IconTint = bEnabled
            ? (bHover ? FLinearColor(1.f, 1.f, 1.f, 1.f) : FLinearColor(0.92f, 0.95f, 0.94f, 0.98f))
            : FLinearColor(0.45f, 0.48f, 0.52f, 0.68f);
        FCanvasTileItem IconTile(FVector2D(SockX + 2.f, SockY + 2.f), IconTex->GetResource(), FVector2D(IconDim, IconDim), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        if (CooldownRatio01 > 0.01f)
        {
            DrawRadialCooldown(Canvas, SockX + SockDim * 0.5f, SockY + SockDim * 0.5f, IconDim * 0.50f, CooldownRatio01);
        }

        // Bottom Title Strip (cleanly below icon socket, strictly above metadata row!)
        const float TitleY = Y + H - MetaH - TitleH;
        DrawRectFill(Canvas, X + 2.5f, TitleY, W - 3.5f, TitleH, FLinearColor(0.024f, 0.034f, 0.048f, 0.84f));
        const FLinearColor TxtCol = bEnabled ? FLinearColor(0.96f, 0.97f, 0.94f, 1.f) : FLinearColor(0.54f, 0.57f, 0.62f, 0.90f);
        const float TitleScale = FMath::Clamp(H / 92.f, 0.52f, 0.72f);
        const FString CleanLbl = TruncateToWidth(Canvas, Label, W - 8.f, TitleScale);
        const float LblH = MeasureText(Canvas, CleanLbl, TitleScale).Y;
        DrawTextStyled(Canvas, CleanLbl, X + W * 0.5f + 0.5f, TitleY + FMath::Max(0.f, (TitleH - LblH) * 0.42f), TxtCol, TitleScale, false, true);

        // Reserved Bottom Metadata Row ($Cost left-amber + PowerDelta right-emerald/coral)
        if (bHasMetaRow)
        {
            const float MetaY = Y + H - MetaH;
            DrawRectFill(Canvas, X + 2.5f, MetaY, W - 3.5f, MetaH - 1.f, FLinearColor(0.018f, 0.024f, 0.035f, 0.92f));
            DrawLine2D(Canvas, X + 3.f, MetaY, X + W - 1.f, MetaY, FLinearColor(0.20f, 0.25f, 0.30f, 0.65f), 0.8f);
            DrawMetaRow(X + 5.f, MetaY, W - 9.f, MetaH - 1.f, FMath::Clamp(H / 106.f, 0.48f, 0.60f));
        }

        // Disabled dark veil (drawn before LockTierTag so the lock pill pops crisply)
        if (!bEnabled)
        {
            DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, H - 2.f, FLinearColor(0.012f, 0.016f, 0.024f, 0.32f));
        }

        // Top-left Lock/Tier tag ([T2]/[T3]) cleanly in corner above title
        if (!LockTierTag.IsEmpty())
        {
            DrawCornerPill(LockTierTag, X + 4.f, Y + 2.f, 11.5f, FLinearColor(0.96f, 0.32f, 0.24f, 0.96f), FLinearColor(1.0f, 0.56f, 0.42f, 1.f), 0.50f);
        }

        // Top-right Hotkey Tag pill
        if (!HotkeyBadge.IsEmpty())
        {
            const float HKScale = 0.52f;
            const float HKW = FMath::Clamp(MeasureText(Canvas, HotkeyBadge, HKScale).X + 6.f, 14.f, 28.f);
            DrawCornerPill(HotkeyBadge, X + W - HKW - 2.f, Y + 2.f, 11.5f, Strip, FLinearColor(0.98f, 0.88f, 0.50f, 1.f), HKScale);
        }
        return bHover;
    }

    // =========================================================================
    // MODE 2: COMPACT ICON-CARD (32px <= H < 48px — 720p/900p command cards & Row2!)
    // Icons NEVER vanish! Left recessed icon socket + right 2-row title & metadata stack.
    // =========================================================================
    if (bHasValidIcon && H >= 32.f)
    {
        const float IconDim = FMath::Clamp(H - 12.f, 16.f, 24.f);
        const float SockDim = IconDim + 4.f;
        const float SockX = X + 5.f;
        const float SockY = Y + (H - SockDim) * 0.5f;

        // Recessed dark icon socket frame
        DrawRectFill(Canvas, SockX, SockY, SockDim, SockDim, FLinearColor(0.025f, 0.036f, 0.050f, 0.95f));
        const FLinearColor SockRim = bActiveLook ? FLinearColor(Border.R, Border.G, Border.B, 0.78f) : FLinearColor(0.20f, 0.26f, 0.32f, 0.82f);
        DrawLine2D(Canvas, SockX, SockY, SockX + SockDim, SockY, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY, SockX + SockDim, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY + SockDim, SockX, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX, SockY + SockDim, SockX, SockY, SockRim, 1.f);

        const FLinearColor IconTint = bEnabled
            ? (bHover ? FLinearColor(1.f, 1.f, 1.f, 1.f) : FLinearColor(0.92f, 0.95f, 0.94f, 0.98f))
            : FLinearColor(0.45f, 0.48f, 0.52f, 0.68f);
        FCanvasTileItem IconTile(FVector2D(SockX + 2.f, SockY + 2.f), IconTex->GetResource(), FVector2D(IconDim, IconDim), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        if (CooldownRatio01 > 0.01f)
        {
            DrawRadialCooldown(Canvas, SockX + SockDim * 0.5f, SockY + SockDim * 0.5f, IconDim * 0.50f, CooldownRatio01);
        }

        const float TextX = SockX + SockDim + 5.f;
        const float RightLimit = X + W - 4.f;
        float TopBadgeReserveW = 0.f;

        // Top-right pill: LockTierTag takes priority when locked, otherwise HotkeyBadge
        const FString CornerTag = !LockTierTag.IsEmpty() ? LockTierTag : HotkeyBadge;
        if (!CornerTag.IsEmpty())
        {
            const float TagScale = 0.48f;
            const float TagW = FMath::Clamp(MeasureText(Canvas, CornerTag, TagScale).X + 5.f, 13.f, 26.f);
            const bool bIsLock = !LockTierTag.IsEmpty();
            DrawCornerPill(CornerTag, X + W - TagW - 2.f, Y + 2.f, 10.5f,
                bIsLock ? FLinearColor(0.96f, 0.32f, 0.24f, 0.96f) : Strip,
                bIsLock ? FLinearColor(1.0f, 0.56f, 0.42f, 1.f) : FLinearColor(0.98f, 0.88f, 0.50f, 1.f),
                TagScale);
            TopBadgeReserveW = TagW + 4.f;
        }

        const float TitleMaxW = FMath::Max(16.f, RightLimit - TextX - TopBadgeReserveW);
        const float TitleScale = FMath::Clamp(H / 64.f, 0.52f, 0.66f);
        const FLinearColor TxtCol = bEnabled ? FLinearColor(0.96f, 0.97f, 0.94f, 1.f) : FLinearColor(0.54f, 0.57f, 0.62f, 0.90f);
        const FString CleanLbl = TruncateToWidth(Canvas, Label, TitleMaxW, TitleScale);

        if (bHasMetaRow)
        {
            DrawTextStyled(Canvas, CleanLbl, TextX, Y + 3.f, TxtCol, TitleScale, false, false);
            const float MetaH = FMath::Clamp(H * 0.36f, 11.f, 15.f);
            const float MetaY = Y + H - MetaH - 1.5f;
            DrawMetaRow(TextX, MetaY, FMath::Max(16.f, RightLimit - TextX), MetaH, FMath::Clamp(H / 76.f, 0.46f, 0.56f));
        }
        else
        {
            const float LblH = MeasureText(Canvas, CleanLbl, TitleScale).Y;
            DrawTextStyled(Canvas, CleanLbl, TextX, Y + FMath::Max(2.f, (H - LblH) * 0.45f), TxtCol, TitleScale, false, false);
        }

        if (!bEnabled)
        {
            DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, H - 2.f, FLinearColor(0.012f, 0.016f, 0.024f, 0.28f));
        }
        return bHover;
    }

    // =========================================================================
    // MODE 3: MINI-ICON PILL / COMPACT BUTTON (H < 32px with IconTex)
    // =========================================================================
    if (bHasValidIcon && W >= 26.f)
    {
        if (CooldownRatio01 > 0.01f)
        {
            const float CH = H * FMath::Clamp(CooldownRatio01, 0.f, 1.f);
            DrawRectFill(Canvas, X, Y + H - CH, W, CH, FLinearColor(0.02f, 0.02f, 0.03f, 0.55f));
        }

        const float IconDim = FMath::Clamp(H - 6.f, 10.f, 18.f);
        const float IconX = X + 4.5f;
        const float IconY = Y + (H - IconDim) * 0.5f;
        DrawRectFill(Canvas, IconX - 1.f, IconY - 1.f, IconDim + 2.f, IconDim + 2.f, FLinearColor(0.02f, 0.03f, 0.045f, 0.90f));
        const FLinearColor IconTint = bEnabled
            ? (bHover ? FLinearColor(1.f, 1.f, 1.f, 1.f) : FLinearColor(0.92f, 0.95f, 0.94f, 0.96f))
            : FLinearColor(0.48f, 0.50f, 0.54f, 0.65f);
        FCanvasTileItem IconTile(FVector2D(IconX, IconY), IconTex->GetResource(), FVector2D(IconDim, IconDim), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        const float TextX = IconX + IconDim + 4.f;
        const float TextAvailW = FMath::Max(6.f, (X + W - 3.f) - TextX);
        if (!Label.IsEmpty() && TextAvailW >= 10.f)
        {
            const float LblScale = FMath::Clamp(H / 34.f, 0.48f, 0.66f);
            const FString CleanLbl = TruncateToWidth(Canvas, Label, TextAvailW, LblScale);
            const float LblH = MeasureText(Canvas, CleanLbl, LblScale).Y;
            const FLinearColor TxtCol = bEnabled ? FLinearColor(0.96f, 0.96f, 0.93f, 1.f) : FLinearColor(0.50f, 0.53f, 0.56f, 0.88f);
            DrawTextStyled(Canvas, CleanLbl, TextX, Y + FMath::Max(1.f, (H - LblH) * 0.45f), TxtCol, LblScale, false, false);
        }
        return bHover;
    }

    // =========================================================================
    // MODE 4: TEXT-ONLY TACTICAL BUTTON (menus, mini controls, modal tabs)
    // =========================================================================
    if (CooldownRatio01 > 0.01f)
    {
        const float CH = H * FMath::Clamp(CooldownRatio01, 0.f, 1.f);
        DrawRectFill(Canvas, X, Y + H - CH, W, CH, FLinearColor(0.02f, 0.02f, 0.03f, 0.55f));
    }

    float TopRightReserve = 0.f;
    const FString CornerTag = !LockTierTag.IsEmpty() ? LockTierTag : HotkeyBadge;
    if (!CornerTag.IsEmpty())
    {
        const bool bIsLock = !LockTierTag.IsEmpty();
        const float PillScale = 0.56f;
        const float BW = FMath::Clamp(MeasureText(Canvas, CornerTag, PillScale).X + 7.f, 16.f, 34.f);
        const float BX = X + W - BW - 3.f;
        DrawCornerPill(CornerTag, BX, Y + 2.5f, FMath::Min(13.f, H - 5.f),
            bIsLock ? FLinearColor(0.96f, 0.32f, 0.24f, 0.96f) : Strip,
            bIsLock ? FLinearColor(1.0f, 0.56f, 0.42f, 1.f) : FLinearColor(0.98f, 0.88f, 0.50f, 1.f),
            PillScale);
        TopRightReserve = BW + 6.f;
    }

    const FLinearColor TxtCol = bEnabled ? FLinearColor(0.95f, 0.96f, 0.93f, 1.f) : FLinearColor(0.48f, 0.52f, 0.56f, 0.88f);
    const float AvailMainW = FMath::Max(14.f, W - 12.f - TopRightReserve);
    const float MainScale = FMath::Clamp(H >= 40.f ? 0.72f : (H / 46.f), 0.52f, 0.74f);
    const FString CleanLbl = TruncateToWidth(Canvas, Label, AvailMainW, MainScale);
    const float LblH = MeasureText(Canvas, CleanLbl, MainScale).Y;

    if (bHasMetaRow)
    {
        DrawTextStyled(Canvas, CleanLbl, X + 7.f, Y + 4.f, TxtCol, MainScale, false, false);
        DrawMetaRow(X + 7.f, Y + H - 15.f, FMath::Max(16.f, W - 12.f), 13.f, (W < 120.f) ? 0.56f : 0.64f);
    }
    else
    {
        DrawTextStyled(Canvas, CleanLbl, X + 7.f, Y + FMath::Max(1.f, (H - LblH) * 0.46f), TxtCol, MainScale, false, false);
    }
    return bHover;
}
