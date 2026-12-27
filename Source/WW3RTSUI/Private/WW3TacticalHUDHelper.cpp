#include "WW3TacticalHUDHelper.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "CanvasItem.h"
#include "HAL/PlatformTime.h"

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

    const float RX = FMath::RoundToFloat(X);
    const float RY = FMath::RoundToFloat(Y);
    FCanvasTextItem Item(FVector2D(RX, RY), FText::FromString(Text), Font, Color);
    Item.Scale = FVector2D(Scale, Scale);
    Item.bCentreX = bCentered;
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.96f), FVector2D(1.f, 1.f));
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

void FWW3TacticalHUDHelper::DrawFactionTopTrim(UCanvas* Canvas, float X, float Y, float W, const FLinearColor& FactionColor)
{
    if (!Canvas || W <= 8.f) return;

    // Slim 2px CoH3 / MW top-edge trim: crisp faction color lead rail + brushed steel-gold right segment + metallic sheen
    const FLinearColor SteelGold(0.86f, 0.74f, 0.36f, 0.96f);
    const FLinearColor FactionBright(
        FMath::Clamp(FactionColor.R * 0.85f + 0.15f, 0.f, 1.f),
        FMath::Clamp(FactionColor.G * 0.85f + 0.15f, 0.f, 1.f),
        FMath::Clamp(FactionColor.B * 0.85f + 0.15f, 0.f, 1.f),
        0.98f);

    const float PrimaryW = FMath::RoundToFloat(W * 0.68f);
    const float GoldW = FMath::Max(0.f, W - PrimaryW - 2.f);

    // Subtle dark 1px seam directly below the 2px trim so it pops cleanly on dark gunmetal slate
    DrawRectFill(Canvas, X, Y + 2.f, W, 1.f, FLinearColor(0.01f, 0.015f, 0.022f, 0.82f));
    // Primary faction color trim (left 68%)
    DrawRectFill(Canvas, X, Y, PrimaryW, 2.f, FactionBright);
    // Crisp specular top hairline on faction bar
    DrawRectFill(Canvas, X, Y, PrimaryW, 0.8f, FLinearColor(1.f, 1.f, 1.f, 0.24f));
    // Brushed steel-gold tactical accent tail (right ~32%) separated by a crisp 2px dark notch
    if (GoldW > 2.f)
    {
        DrawRectFill(Canvas, X + PrimaryW + 2.f, Y, GoldW, 2.f, SteelGold);
        DrawRectFill(Canvas, X + PrimaryW + 2.f, Y, GoldW, 0.8f, FLinearColor(1.f, 0.96f, 0.72f, 0.28f));
    }
    // Crisp 4px bright end-cap pips at left/right bezel edges
    DrawRectFill(Canvas, X, Y, FMath::Min(4.f, W * 0.1f), 2.f, FLinearColor(1.f, 0.94f, 0.68f, 0.92f));
    DrawRectFill(Canvas, X + W - FMath::Min(4.f, W * 0.1f), Y, FMath::Min(4.f, W * 0.1f), 2.f, FLinearColor(1.f, 0.94f, 0.68f, 0.92f));
}

float FWW3TacticalHUDHelper::MeasureTacticalBadgePillWidth(UCanvas* Canvas, const FString& Text, float Scale)
{
    if (!Canvas || Text.IsEmpty()) return 0.f;
    const float S = FMath::Clamp(Scale, 0.70f, 1.48f);
    const float TextScale = FMath::Clamp(0.50f * S, 0.42f, 0.74f);
    const float TxtW = MeasureText(Canvas, Text, TextScale).X;
    const float PadL = FMath::RoundToFloat(5.5f * S);
    const float PadR = FMath::RoundToFloat(4.5f * S);
    return FMath::CeilToFloat(PadL + TxtW + PadR);
}

float FWW3TacticalHUDHelper::DrawTacticalBadgePill(UCanvas* Canvas, float RightX, float TopY, const FString& Text,
                                                   const FLinearColor& FillColor, const FLinearColor& BorderColor,
                                                   const FLinearColor& TextColor, float Scale, bool bLeftAccentBar)
{
    if (!Canvas || Text.IsEmpty()) return 0.f;

    const float S = FMath::Clamp(Scale, 0.70f, 1.48f);
    const float PillH = FMath::Clamp(FMath::RoundToFloat(13.5f * S), 11.f, 20.f);
    const float TextScale = FMath::Clamp(0.50f * S, 0.42f, 0.74f);
    const FVector2D TxtSz = MeasureText(Canvas, Text, TextScale);
    const float PadL = FMath::RoundToFloat(5.5f * S);
    const float PadR = FMath::RoundToFloat(4.5f * S);
    const float PillW = FMath::CeilToFloat(PadL + TxtSz.X + PadR);
    const float X = RightX - PillW;
    const float Y = TopY;

    // Subtle 1px drop shadow + dark recessed slate body + subtle top sheen
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, PillW, PillH, FLinearColor(0.f, 0.f, 0.f, 0.42f));
    DrawRectFill(Canvas, X, Y, PillW, PillH, FillColor);
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, FMath::Max(1.f, PillW - 2.f), FMath::Max(1.5f, PillH * 0.34f), FLinearColor(1.f, 1.f, 1.f, 0.065f));

    // Crisp muted color-coded 4-sided border + optional 2px left rail
    if (bLeftAccentBar)
    {
        DrawRectFill(Canvas, X, Y, 2.f, PillH, BorderColor);
    }
    const FLinearColor BottomRim(BorderColor.R * 0.72f, BorderColor.G * 0.72f, BorderColor.B * 0.72f, BorderColor.A * 0.85f);
    DrawLine2D(Canvas, X, Y, X + PillW, Y, BorderColor, 1.0f);
    DrawLine2D(Canvas, X + PillW, Y, X + PillW, Y + PillH, BorderColor, 0.9f);
    DrawLine2D(Canvas, X + PillW, Y + PillH, X, Y + PillH, BottomRim, 0.9f);
    DrawLine2D(Canvas, X, Y + PillH, X, Y, BorderColor, 0.9f);

    const float TxtX = X + PadL + (bLeftAccentBar ? 0.5f : 0.f);
    const float TxtY = Y + FMath::Max(0.f, (PillH - TxtSz.Y) * 0.42f);
    DrawTextStyled(Canvas, Text, TxtX, TxtY, TextColor, TextScale, false, false);
    return PillW;
}

float FWW3TacticalHUDHelper::MeasureDefconPillWidth(UCanvas* Canvas, int32 DefconLevel, float Scale)
{
    if (!Canvas) return 0.f;
    static const FString Labels[5] = {
        TEXT("DEFCON 1"), TEXT("DEFCON 2"), TEXT("DEFCON 3"), TEXT("DEFCON 4"), TEXT("DEFCON 5")
    };
    const int32 Level = FMath::Clamp(DefconLevel, 1, 5);
    const float S = FMath::Clamp(Scale, 0.66f, 1.85f);
    const float TextScale = FMath::Clamp(0.46f * S, 0.38f, 0.80f);
    const float TxtW = MeasureText(Canvas, Labels[Level - 1], TextScale).X;
    const float DotDim = FMath::Clamp(FMath::RoundToFloat(3.5f * S), 2.5f, 6.5f);
    const float PadL = FMath::RoundToFloat(4.5f * S);
    const float DotGap = FMath::RoundToFloat(3.f * S);
    const float PadR = FMath::RoundToFloat(4.f * S);
    return FMath::CeilToFloat(PadL + DotDim + DotGap + TxtW + PadR);
}

float FWW3TacticalHUDHelper::DrawDefconPill(UCanvas* Canvas, float RightX, float TopY, int32 DefconLevel,
                                            float Pulse01, float Scale, float* OutHeight)
{
    if (!Canvas) return 0.f;

    static const FString Labels[5] = {
        TEXT("DEFCON 1"), TEXT("DEFCON 2"), TEXT("DEFCON 3"), TEXT("DEFCON 4"), TEXT("DEFCON 5")
    };
    const int32 Level = FMath::Clamp(DefconLevel, 1, 5);
    const FString& Label = Labels[Level - 1];

    const float S = FMath::Clamp(Scale, 0.66f, 1.85f);
    const float P = FMath::Clamp(Pulse01, 0.f, 1.f);
    const float TextScale = FMath::Clamp(0.46f * S, 0.38f, 0.80f);
    const FVector2D TxtSz = MeasureText(Canvas, Label, TextScale);
    const float PillH = FMath::Clamp(FMath::RoundToFloat(13.f * S), 10.5f, 24.f);
    const float DotDim = FMath::Clamp(FMath::RoundToFloat(3.5f * S), 2.5f, 6.5f);
    const float PadL = FMath::RoundToFloat(4.5f * S);
    const float DotGap = FMath::RoundToFloat(3.f * S);
    const float PadR = FMath::RoundToFloat(4.f * S);
    const float PillW = FMath::CeilToFloat(PadL + DotDim + DotGap + TxtSz.X + PadR);

    if (OutHeight)
    {
        *OutHeight = PillH;
    }

    const float X = RightX - PillW;
    const float Y = TopY;

    // Color-coded escalation ramp: DEFCON 5 cool slate-cyan -> 4 tactical emerald -> 3 amber -> 2 orange-red -> 1 pulsing crimson
    FLinearColor FillCol(0.028f, 0.064f, 0.088f, 0.96f);
    FLinearColor BorderCol(0.34f, 0.78f, 0.94f, 0.90f);
    FLinearColor TextCol(0.66f, 0.92f, 1.00f, 1.00f);
    FLinearColor DotCol(0.36f, 0.86f, 0.98f, 1.00f);

    switch (Level)
    {
    case 5:
        FillCol   = FLinearColor(0.028f, 0.064f, 0.088f, 0.96f);
        BorderCol = FLinearColor(0.34f, 0.78f, 0.94f, 0.90f);
        TextCol   = FLinearColor(0.68f, 0.92f, 1.00f, 1.00f);
        DotCol    = FLinearColor(0.36f, 0.86f, 0.98f, 0.96f);
        break;
    case 4:
        FillCol   = FLinearColor(0.026f, 0.072f, 0.056f, 0.96f);
        BorderCol = FLinearColor(0.26f, 0.82f, 0.52f, 0.92f);
        TextCol   = FLinearColor(0.60f, 0.96f, 0.76f, 1.00f);
        DotCol    = FLinearColor(0.28f, 0.92f, 0.54f, 0.98f);
        break;
    case 3:
        FillCol   = FLinearColor(0.135f, 0.092f, 0.020f, 0.96f);
        BorderCol = FLinearColor(0.96f, 0.72f, 0.18f, 0.95f);
        TextCol   = FLinearColor(1.00f, 0.88f, 0.42f, 1.00f);
        DotCol    = FLinearColor(1.00f, 0.76f, 0.18f, 1.00f);
        break;
    case 2:
        FillCol   = FLinearColor(0.175f + 0.045f * P, 0.056f, 0.022f, 0.97f);
        BorderCol = FLinearColor(0.98f, 0.42f + 0.12f * P, 0.16f, 0.96f);
        TextCol   = FLinearColor(1.00f, 0.70f + 0.10f * P, 0.42f, 1.00f);
        DotCol    = FLinearColor(1.00f, 0.46f + 0.24f * P, 0.18f, 1.00f);
        break;
    case 1:
    default:
        FillCol   = FLinearColor(0.20f + 0.16f * P, 0.026f + 0.024f * P, 0.030f, 0.98f);
        BorderCol = FLinearColor(1.00f, 0.16f + 0.22f * P, 0.16f + 0.10f * P, 1.00f);
        TextCol   = FLinearColor(1.00f, 0.84f + 0.16f * P, 0.78f + 0.16f * P, 1.00f);
        DotCol    = FLinearColor(1.00f, 0.22f + 0.74f * P, 0.22f + 0.62f * P, 1.00f);
        break;
    }

    // Recessed 1px drop shadow + tinted dark slate body + subtle top metallic sheen (strictly inside [X, X+PillW] x [Y, Y+PillH])
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, PillW, PillH, FLinearColor(0.f, 0.f, 0.f, 0.44f));
    DrawRectFill(Canvas, X, Y, PillW, PillH, FillCol);
    const float SheenAlpha = (Level == 1) ? (0.10f + 0.10f * P) : 0.075f;
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, FMath::Max(1.f, PillW - 2.f), FMath::Max(1.5f, PillH * 0.36f),
        FLinearColor(1.f, (Level <= 2) ? 0.86f : 1.f, (Level <= 2) ? 0.78f : 1.f, SheenAlpha));

    // Crisp 2px left status rail + 4-sided border
    DrawRectFill(Canvas, X, Y, 2.f, PillH, BorderCol);
    const FLinearColor BottomRim(BorderCol.R * 0.72f, BorderCol.G * 0.72f, BorderCol.B * 0.72f, BorderCol.A * 0.88f);
    DrawLine2D(Canvas, X, Y, X + PillW, Y, BorderCol, 1.0f);
    DrawLine2D(Canvas, X + PillW, Y, X + PillW, Y + PillH, BorderCol, 0.9f);
    DrawLine2D(Canvas, X + PillW, Y + PillH, X, Y + PillH, BottomRim, 0.9f);
    DrawLine2D(Canvas, X, Y + PillH, X, Y, BorderCol, 0.9f);

    // Illuminated LED readiness pip
    const float DotX = X + PadL;
    const float DotY = Y + (PillH - DotDim) * 0.5f;
    DrawRectFill(Canvas, DotX - 0.5f, DotY - 0.5f, DotDim + 1.f, DotDim + 1.f, FLinearColor(0.02f, 0.02f, 0.03f, 0.75f));
    DrawRectFill(Canvas, DotX, DotY, DotDim, DotDim, DotCol);

    // Crisp DEFCON level text
    const float TxtX = DotX + DotDim + DotGap;
    const float TxtY = Y + FMath::Max(0.f, (PillH - TxtSz.Y) * 0.42f);
    DrawTextStyled(Canvas, Label, TxtX, TxtY, TextCol, TextScale, false, false);
    return PillW;
}

float FWW3TacticalHUDHelper::DrawTownControlDiamonds(UCanvas* Canvas, float StartX, float CenterY, float MaxRightX,
                                                     int32 PlayerTowns, int32 EnemyTowns, int32 NeutralTowns,
                                                     float Scale)
{
    if (!Canvas) return 0.f;

    const int32 Ply = FMath::Max(0, PlayerTowns);
    const int32 Neu = FMath::Max(0, NeutralTowns);
    const int32 Ene = FMath::Max(0, EnemyTowns);
    const int32 Total = Ply + Neu + Ene;
    const float AvailW = MaxRightX - StartX;
    if (Total <= 0 || AvailW < 6.f) return 0.f;

    const float S = FMath::Clamp(Scale, 0.66f, 1.85f);
    float InnerR = FMath::Clamp(3.4f * S, 2.3f, 6.2f);
    float Gap = FMath::Clamp(3.0f * S, 1.8f, 5.4f);

    // Gracefully tighten diamond pitch if a large theater has many towns so all pips stay strictly inside MaxRightX
    const float NeededAtNominal = static_cast<float>(Total) * ((InnerR + 1.f) * 2.f) + static_cast<float>(Total - 1) * Gap;
    if (NeededAtNominal > AvailW)
    {
        const float MinInnerR = FMath::Clamp(2.2f * S, 1.9f, 3.8f);
        const float MinGap = FMath::Clamp(1.5f * S, 1.2f, 2.8f);
        const float TightScale = FMath::Clamp(AvailW / FMath::Max(1.f, NeededAtNominal), 0.55f, 1.f);
        InnerR = FMath::Max(MinInnerR, InnerR * TightScale);
        Gap = FMath::Max(MinGap, Gap * TightScale);
    }

    const float OuterR = InnerR + 1.0f;
    const float StepX = OuterR * 2.f + Gap;

    const FLinearColor DarkRim(0.015f, 0.022f, 0.032f, 0.96f);
    const FLinearColor PlyFill(0.22f, 0.96f, 0.50f, 1.00f);
    const FLinearColor PlySpec(0.76f, 1.00f, 0.86f, 0.42f);
    const FLinearColor NeuFill(0.46f, 0.52f, 0.58f, 0.92f);
    const FLinearColor NeuSpec(0.82f, 0.88f, 0.94f, 0.24f);
    const FLinearColor EneFill(0.96f, 0.24f, 0.22f, 1.00f);
    const FLinearColor EneSpec(1.00f, 0.72f, 0.68f, 0.34f);

    auto DrawDiamondPip = [&](float CX, float CY, const FLinearColor& FillCol, const FLinearColor& SpecCol)
    {
        // 1. Crisp 1px dark outer backing diamond for clean separation against gunmetal warbar
        const int32 OuterSteps = FMath::Max(2, FMath::CeilToInt(OuterR));
        for (int32 dy = -OuterSteps; dy <= OuterSteps; ++dy)
        {
            const float HW = OuterR - FMath::Abs(static_cast<float>(dy));
            if (HW > 0.25f)
            {
                DrawRectFill(Canvas, CX - HW, CY + static_cast<float>(dy) - 0.5f, HW * 2.f, 1.05f, DarkRim);
            }
        }

        // 2. Rotated 45-degree colored tactical diamond interior + subtle upper facet sheen
        const int32 InnerSteps = FMath::Max(1, FMath::CeilToInt(InnerR));
        for (int32 dy = -InnerSteps; dy <= InnerSteps; ++dy)
        {
            const float HW = InnerR - FMath::Abs(static_cast<float>(dy));
            if (HW > 0.20f)
            {
                DrawRectFill(Canvas, CX - HW, CY + static_cast<float>(dy) - 0.5f, HW * 2.f, 1.05f, FillCol);
                if (dy < 0 && HW > 0.5f)
                {
                    DrawRectFill(Canvas, CX - HW * 0.78f, CY + static_cast<float>(dy) - 0.5f, HW * 1.15f, 0.95f, SpecCol);
                }
            }
        }

        // 3. Razor-sharp 1px dark diagonal rim lines framing all four 45-degree facets
        DrawLine2D(Canvas, CX, CY - OuterR, CX + OuterR, CY, DarkRim, 1.05f);
        DrawLine2D(Canvas, CX + OuterR, CY, CX, CY + OuterR, DarkRim, 1.05f);
        DrawLine2D(Canvas, CX, CY + OuterR, CX - OuterR, CY, DarkRim, 1.05f);
        DrawLine2D(Canvas, CX - OuterR, CY, CX, CY - OuterR, DarkRim, 1.05f);
    };

    float CurCX = StartX + OuterR;
    float LastRightX = StartX;

    // Tactical tug-of-war order: Allied (emerald) -> Neutral (steel-grey) -> Hostile (crimson)
    for (int32 i = 0; i < Total; ++i)
    {
        if (CurCX + OuterR > MaxRightX + 0.05f)
        {
            break;
        }
        if (i < Ply)
        {
            DrawDiamondPip(CurCX, CenterY, PlyFill, PlySpec);
        }
        else if (i < Ply + Neu)
        {
            DrawDiamondPip(CurCX, CenterY, NeuFill, NeuSpec);
        }
        else
        {
            DrawDiamondPip(CurCX, CenterY, EneFill, EneSpec);
        }
        LastRightX = CurCX + OuterR;
        CurCX += StepX;
    }

    return FMath::Max(0.f, LastRightX - StartX);
}

float FWW3TacticalHUDHelper::DrawBattlegroupRoleChips(UCanvas* Canvas, float X, float Y, float MaxW, float H,
                                                      const int32* RoleCounts, int32 TotalSelected, float Scale)
{
    if (!Canvas || !RoleCounts || MaxW <= 24.f || H <= 7.f) return 0.f;

    // Collect & sort active roles descending by count using zero heap allocations (stack-only arrays)
    int32 OrderedRoles[6];
    int32 ActiveCount = 0;
    for (int32 r = 0; r < 6; ++r)
    {
        if (RoleCounts[r] > 0)
        {
            OrderedRoles[ActiveCount++] = r;
        }
    }
    if (ActiveCount == 0) return 0.f;

    for (int32 i = 1; i < ActiveCount; ++i)
    {
        const int32 KeyRole = OrderedRoles[i];
        const int32 KeyCnt = RoleCounts[KeyRole];
        int32 j = i - 1;
        while (j >= 0 && RoleCounts[OrderedRoles[j]] < KeyCnt)
        {
            OrderedRoles[j + 1] = OrderedRoles[j];
            --j;
        }
        OrderedRoles[j + 1] = KeyRole;
    }

    struct FRoleChipStyle
    {
        const TCHAR* Tag;
        FLinearColor Fill;
        FLinearColor Border;
        FLinearColor Text;
    };
    static const FRoleChipStyle Styles[6] = {
        // 0: INF (Tactical Emerald-Olive)
        { TEXT("INF"),  FLinearColor(0.030f, 0.072f, 0.050f, 0.96f), FLinearColor(0.28f, 0.80f, 0.46f, 0.90f), FLinearColor(0.64f, 0.96f, 0.74f, 1.00f) },
        // 1: ARM (Heavy Brass-Gold)
        { TEXT("ARM"),  FLinearColor(0.088f, 0.068f, 0.022f, 0.96f), FLinearColor(0.88f, 0.70f, 0.26f, 0.92f), FLinearColor(0.98f, 0.88f, 0.46f, 1.00f) },
        // 2: ARTY (Ordnance Amber-Orange)
        { TEXT("ARTY"), FLinearColor(0.110f, 0.052f, 0.018f, 0.96f), FLinearColor(0.96f, 0.50f, 0.18f, 0.92f), FLinearColor(1.00f, 0.74f, 0.42f, 1.00f) },
        // 3: AIR (Sky Tactical Cyan)
        { TEXT("AIR"),  FLinearColor(0.024f, 0.066f, 0.094f, 0.96f), FLinearColor(0.30f, 0.82f, 0.98f, 0.92f), FLinearColor(0.68f, 0.94f, 1.00f, 1.00f) },
        // 4: NAV (Deep Cobalt-Teal)
        { TEXT("NAV"),  FLinearColor(0.022f, 0.050f, 0.094f, 0.96f), FLinearColor(0.30f, 0.62f, 0.96f, 0.92f), FLinearColor(0.64f, 0.84f, 1.00f, 1.00f) },
        // 5: SUP (Logistics Steel-Violet)
        { TEXT("SUP"),  FLinearColor(0.062f, 0.050f, 0.086f, 0.96f), FLinearColor(0.68f, 0.56f, 0.90f, 0.90f), FLinearColor(0.86f, 0.78f, 0.98f, 1.00f) }
    };

    const float S = FMath::Clamp(Scale, 0.70f, 1.48f);
    const float ChipH = FMath::Clamp(H, 10.f, 20.f);
    const float TextScale = FMath::Clamp(0.47f * S, 0.40f, 0.72f);
    const float ChipGap = FMath::Clamp(FMath::RoundToFloat(3.5f * S), 2.5f, 6.f);
    const float PadL = FMath::RoundToFloat(4.5f * S);
    const float PadR = FMath::RoundToFloat(3.5f * S);
    const float RightLimit = X + MaxW;
    float CurX = X;

    auto DrawSingleChip = [&](const FString& Txt, const FLinearColor& Fill, const FLinearColor& Border, const FLinearColor& TxtCol, float ChipW, const FVector2D& TxtSz)
    {
        DrawRectFill(Canvas, CurX + 1.f, Y + 1.f, ChipW, ChipH, FLinearColor(0.f, 0.f, 0.f, 0.36f));
        DrawRectFill(Canvas, CurX, Y, ChipW, ChipH, Fill);
        DrawRectFill(Canvas, CurX + 1.f, Y + 1.f, FMath::Max(1.f, ChipW - 2.f), FMath::Max(1.f, ChipH * 0.34f), FLinearColor(1.f, 1.f, 1.f, 0.06f));
        DrawRectFill(Canvas, CurX, Y, 2.f, ChipH, Border);
        const FLinearColor BotRim(Border.R * 0.70f, Border.G * 0.70f, Border.B * 0.70f, Border.A * 0.85f);
        DrawLine2D(Canvas, CurX, Y, CurX + ChipW, Y, Border, 0.95f);
        DrawLine2D(Canvas, CurX + ChipW, Y, CurX + ChipW, Y + ChipH, Border, 0.85f);
        DrawLine2D(Canvas, CurX + ChipW, Y + ChipH, CurX, Y + ChipH, BotRim, 0.85f);
        DrawLine2D(Canvas, CurX, Y + ChipH, CurX, Y, Border, 0.85f);
        DrawTextStyled(Canvas, Txt, CurX + PadL + 0.5f, Y + FMath::Max(0.f, (ChipH - TxtSz.Y) * 0.42f), TxtCol, TextScale, false, false);
        CurX += ChipW + ChipGap;
    };

    // Leading compact total-selected tag pill (e.g. SEL:57)
    if (TotalSelected > 1)
    {
        const FString SelTxt = FString::Printf(TEXT("SEL:%d"), TotalSelected);
        const FVector2D SelSz = MeasureText(Canvas, SelTxt, TextScale);
        const float SelW = FMath::CeilToFloat(PadL + SelSz.X + PadR);
        if (CurX + SelW <= RightLimit)
        {
            DrawSingleChip(SelTxt,
                FLinearColor(0.036f, 0.048f, 0.066f, 0.96f),
                FLinearColor(0.50f, 0.58f, 0.66f, 0.88f),
                FLinearColor(0.90f, 0.94f, 0.96f, 1.00f),
                SelW, SelSz);
        }
    }

    // Reserve width for "+N" overflow chip whenever additional roles remain so nothing ever clips even at 720p
    const float OverflowReserveW = FMath::CeilToFloat(PadL + MeasureText(Canvas, TEXT("+5"), TextScale).X + PadR);

    for (int32 i = 0; i < ActiveCount; ++i)
    {
        const int32 RoleIdx = OrderedRoles[i];
        const FRoleChipStyle& St = Styles[RoleIdx];
        const FString ChipTxt = FString::Printf(TEXT("%s x%d"), St.Tag, RoleCounts[RoleIdx]);
        const FVector2D ChipSz = MeasureText(Canvas, ChipTxt, TextScale);
        const float ChipW = FMath::CeilToFloat(PadL + ChipSz.X + PadR);
        const int32 RemainingAfter = ActiveCount - 1 - i;
        const float NeededRight = CurX + ChipW + ((RemainingAfter > 0) ? (ChipGap + OverflowReserveW) : 0.f);

        if (NeededRight > RightLimit + 0.5f)
        {
            const int32 HiddenRoles = ActiveCount - i;
            const FString OverTxt = FString::Printf(TEXT("+%d"), HiddenRoles);
            const FVector2D OverSz = MeasureText(Canvas, OverTxt, TextScale);
            const float OverW = FMath::CeilToFloat(PadL + OverSz.X + PadR);
            if (CurX + OverW <= RightLimit + 0.5f)
            {
                DrawSingleChip(OverTxt,
                    FLinearColor(0.050f, 0.058f, 0.072f, 0.96f),
                    FLinearColor(0.76f, 0.68f, 0.36f, 0.88f),
                    FLinearColor(0.94f, 0.88f, 0.64f, 0.98f),
                    OverW, OverSz);
            }
            break;
        }

        DrawSingleChip(ChipTxt, St.Fill, St.Border, St.Text, ChipW, ChipSz);
    }

    return FMath::Max(0.f, (CurX > X) ? (CurX - X - ChipGap) : 0.f);
}

void FWW3TacticalHUDHelper::DrawMinimapPingRing(UCanvas* Canvas, const FVector2D& CenterPx, const FVector4& RadarRect,
                                                const FLinearColor& Color, float Phase01, float MaxRadiusPx,
                                                bool bUrgentDoubleRing)
{
    if (!Canvas || RadarRect.Z <= 8.f || RadarRect.W <= 8.f) return;

    const float P = FMath::Clamp(Phase01, 0.f, 1.f);
    if (P >= 0.995f) return;

    const float MinX = RadarRect.X + 1.5f;
    const float MinY = RadarRect.Y + 1.5f;
    const float MaxX = RadarRect.X + RadarRect.Z - 1.5f;
    const float MaxY = RadarRect.Y + RadarRect.W - 1.5f;
    if (MinX >= MaxX || MinY >= MaxY) return;

    // Liang-Barsky exact 2D line segment clipping strictly inside the inner radar frame (ZERO spillover!)
    auto DrawClippedLine = [&](float X0, float Y0, float X1, float Y1, const FLinearColor& Col, float Thickness)
    {
        if (Col.A <= 0.01f) return;
        const float DX = X1 - X0;
        const float DY = Y1 - Y0;
        float T0 = 0.f;
        float T1 = 1.f;

        auto ClipEdge = [&](float PEdge, float QEdge) -> bool
        {
            if (FMath::Abs(PEdge) < KINDA_SMALL_NUMBER)
            {
                return QEdge >= 0.f;
            }
            const float R = QEdge / PEdge;
            if (PEdge < 0.f)
            {
                if (R > T1) return false;
                if (R > T0) T0 = R;
            }
            else
            {
                if (R < T0) return false;
                if (R < T1) T1 = R;
            }
            return true;
        };

        if (!ClipEdge(-DX, X0 - MinX)) return;
        if (!ClipEdge( DX, MaxX - X0)) return;
        if (!ClipEdge(-DY, Y0 - MinY)) return;
        if (!ClipEdge( DY, MaxY - Y0)) return;
        if (T1 < T0) return;

        DrawLine2D(Canvas, X0 + T0 * DX, Y0 + T0 * DY, X0 + T1 * DX, Y0 + T1 * DY, Col, Thickness);
    };

    auto DrawRingPoly = [&](float Radius, const FLinearColor& RingCol, float CoreThickness, bool bWithHalo)
    {
        if (Radius <= 1.2f || RingCol.A <= 0.015f) return;
        constexpr int32 NumSegs = 24;
        const FLinearColor HaloCol(RingCol.R, RingCol.G, RingCol.B, RingCol.A * 0.30f);
        const float StepAng = (2.f * PI) / static_cast<float>(NumSegs);

        float PrevX = CenterPx.X + Radius;
        float PrevY = CenterPx.Y;
        for (int32 i = 1; i <= NumSegs; ++i)
        {
            const float Ang = StepAng * static_cast<float>(i);
            const float CurX = CenterPx.X + FMath::Cos(Ang) * Radius;
            const float CurY = CenterPx.Y + FMath::Sin(Ang) * Radius;
            if (bWithHalo)
            {
                DrawClippedLine(PrevX, PrevY, CurX, CurY, HaloCol, CoreThickness + 1.5f);
            }
            DrawClippedLine(PrevX, PrevY, CurX, CurY, RingCol, CoreThickness);
            PrevX = CurX;
            PrevY = CurY;
        }
    };

    const float ClampedMaxR = FMath::Clamp(MaxRadiusPx, 10.f, FMath::Min(RadarRect.Z, RadarRect.W) * 0.32f);

    // 1. Primary smooth ease-out expanding sonar ring
    const float Ease1 = 1.f - FMath::Pow(1.f - P, 2.2f);
    const float Alpha1 = FMath::Pow(1.f - P, 1.35f) * 0.96f;
    const float R1 = FMath::Lerp(3.2f, ClampedMaxR, Ease1);
    DrawRingPoly(R1, FLinearColor(Color.R, Color.G, Color.B, Alpha1), bUrgentDoubleRing ? 1.65f : 1.40f, true);

    // 2. Trailing concentric echo ring for authentic Zero Hour / MW radar sonar depth
    if (P > 0.14f)
    {
        const float P2 = FMath::Clamp((P - 0.14f) / 0.86f, 0.f, 1.f);
        const float Ease2 = 1.f - FMath::Pow(1.f - P2, 2.0f);
        const float Alpha2 = FMath::Pow(1.f - P2, 1.45f) * (bUrgentDoubleRing ? 0.84f : 0.58f);
        const float R2 = FMath::Lerp(2.4f, ClampedMaxR * 0.72f, Ease2);
        const FLinearColor EchoCol(
            FMath::Clamp(Color.R * 0.75f + 0.25f, 0.f, 1.f),
            FMath::Clamp(Color.G * 0.75f + 0.25f, 0.f, 1.f),
            FMath::Clamp(Color.B * 0.75f + 0.25f, 0.f, 1.f),
            Alpha2);
        DrawRingPoly(R2, EchoCol, bUrgentDoubleRing ? 1.35f : 1.10f, bUrgentDoubleRing);
    }

    // 3. Urgent incoming-threat third inner warning pulse ring
    if (bUrgentDoubleRing && P > 0.32f)
    {
        const float P3 = FMath::Clamp((P - 0.32f) / 0.68f, 0.f, 1.f);
        const float Ease3 = 1.f - FMath::Pow(1.f - P3, 1.9f);
        const float Alpha3 = FMath::Pow(1.f - P3, 1.5f) * 0.72f;
        const float R3 = FMath::Lerp(2.0f, ClampedMaxR * 0.46f, Ease3);
        DrawRingPoly(R3, FLinearColor(1.0f, 0.86f, 0.42f, Alpha3), 1.1f, false);
    }

    // 4. Crisp center crosshair dot + cardinal reticles strictly inside inner radar bounds
    const float CoreFade = FMath::Clamp((1.f - P) * 2.4f, 0.f, 1.f);
    if (CoreFade > 0.02f &&
        CenterPx.X >= MinX + 1.f && CenterPx.X <= MaxX - 1.f &&
        CenterPx.Y >= MinY + 1.f && CenterPx.Y <= MaxY - 1.f)
    {
        const float TickIn = 2.6f;
        const float TickOut = bUrgentDoubleRing ? 6.2f : 5.2f;
        const FLinearColor CrossCol(Color.R, Color.G, Color.B, 0.92f * CoreFade);
        DrawClippedLine(CenterPx.X - TickOut, CenterPx.Y, CenterPx.X - TickIn, CenterPx.Y, CrossCol, 1.25f);
        DrawClippedLine(CenterPx.X + TickIn,  CenterPx.Y, CenterPx.X + TickOut, CenterPx.Y, CrossCol, 1.25f);
        DrawClippedLine(CenterPx.X, CenterPx.Y - TickOut, CenterPx.X, CenterPx.Y - TickIn, CrossCol, 1.25f);
        DrawClippedLine(CenterPx.X, CenterPx.Y + TickIn,  CenterPx.X, CenterPx.Y + TickOut, CrossCol, 1.25f);

        // Dark contrast backing + crisp bright center dot (clamped within RadarRect)
        const float DotHalf = 1.4f;
        const float BackHalf = 2.2f;
        const float BX0 = FMath::Clamp(CenterPx.X - BackHalf, MinX, MaxX);
        const float BY0 = FMath::Clamp(CenterPx.Y - BackHalf, MinY, MaxY);
        const float BX1 = FMath::Clamp(CenterPx.X + BackHalf, MinX, MaxX);
        const float BY1 = FMath::Clamp(CenterPx.Y + BackHalf, MinY, MaxY);
        DrawRectFill(Canvas, BX0, BY0, BX1 - BX0, BY1 - BY0, FLinearColor(0.015f, 0.020f, 0.028f, 0.86f * CoreFade));

        const float DX0 = FMath::Clamp(CenterPx.X - DotHalf, MinX, MaxX);
        const float DY0 = FMath::Clamp(CenterPx.Y - DotHalf, MinY, MaxY);
        const float DX1 = FMath::Clamp(CenterPx.X + DotHalf, MinX, MaxX);
        const float DY1 = FMath::Clamp(CenterPx.Y + DotHalf, MinY, MaxY);
        const FLinearColor DotCol(
            FMath::Clamp(Color.R * 0.45f + 0.55f, 0.f, 1.f),
            FMath::Clamp(Color.G * 0.45f + 0.55f, 0.f, 1.f),
            FMath::Clamp(Color.B * 0.45f + 0.55f, 0.f, 1.f),
            0.98f * CoreFade);
        DrawRectFill(Canvas, DX0, DY0, DX1 - DX0, DY1 - DY0, DotCol);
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

void FWW3TacticalHUDHelper::DrawStrikeChargeGauge(UCanvas* Canvas, float X, float Y, float W, float H,
                                                  float Charge01, bool bReady, float Pulse01)
{
    if (!Canvas || W <= 8.f || H <= 2.f) return;

    const float Ratio = bReady ? 1.f : FMath::Clamp(Charge01, 0.f, 1.f);
    const float P = bReady ? FMath::Clamp(Pulse01, 0.f, 1.f) : 0.f;
    const bool bMidTier = (!bReady && Ratio >= 0.50f);

    // 1. Recessed tactical dark track strictly inside [X, X+W] x [Y, Y+H]
    const FLinearColor TrackBg = bReady
        ? FLinearColor(0.14f + 0.08f * P, 0.032f + 0.018f * P, 0.022f, 0.96f)
        : FLinearColor(0.028f, 0.038f, 0.054f, 0.96f);
    DrawRectFill(Canvas, X, Y, W, H, TrackBg);

    const float InnerX = X + 1.f;
    const float InnerY = Y + 1.f;
    const float InnerW = FMath::Max(1.f, W - 2.f);
    const float InnerH = FMath::Max(1.f, H - 2.f);

    // Subtle upper recessed shadow groove along track interior
    DrawRectFill(Canvas, InnerX, InnerY, InnerW, FMath::Max(1.f, InnerH * 0.28f), FLinearColor(0.008f, 0.012f, 0.018f, 0.55f));

    // 2. Crisp luminous multi-band horizontal gradient fill (steel-cyan <50% -> warm amber 50-99% -> pulsing crimson-gold 100% READY)
    const float FillW = InnerW * Ratio;
    if (FillW > 0.5f)
    {
        constexpr int32 GradSlices = 12;
        const int32 ActiveSlices = FMath::Clamp(FMath::CeilToInt((FillW / InnerW) * static_cast<float>(GradSlices)), 1, GradSlices);
        const float SliceW = FillW / static_cast<float>(ActiveSlices);

        for (int32 i = 0; i < ActiveSlices; ++i)
        {
            const float T = (ActiveSlices > 1)
                ? (static_cast<float>(i) / static_cast<float>(ActiveSlices - 1))
                : 1.f;

            FLinearColor SliceCol;
            if (bReady)
            {
                // Pulsing crimson-gold readiness gradient (deep crimson left -> fiery amber mid -> molten gold right)
                const FLinearColor LeftCol(0.86f + 0.14f * P, 0.14f + 0.14f * P, 0.08f, 1.00f);
                const FLinearColor MidCol(1.00f, 0.38f + 0.24f * P, 0.10f + 0.08f * P, 1.00f);
                const FLinearColor RightCol(1.00f, 0.80f + 0.18f * P, 0.24f + 0.24f * P, 1.00f);
                const FLinearColor& ACol = (T < 0.5f) ? LeftCol : MidCol;
                const FLinearColor& BCol = (T < 0.5f) ? MidCol : RightCol;
                const float LocalT = (T < 0.5f) ? (T * 2.f) : ((T - 0.5f) * 2.f);
                SliceCol = FLinearColor(
                    FMath::Lerp(ACol.R, BCol.R, LocalT),
                    FMath::Lerp(ACol.G, BCol.G, LocalT),
                    FMath::Lerp(ACol.B, BCol.B, LocalT),
                    FMath::Lerp(ACol.A, BCol.A, LocalT));
            }
            else if (bMidTier)
            {
                // 50-99% warm burnished amber -> radiant tactical gold gradient
                const FLinearColor LeftCol(0.68f, 0.34f, 0.08f, 0.98f);
                const FLinearColor RightCol(1.00f, 0.80f, 0.22f, 1.00f);
                SliceCol = FLinearColor(
                    FMath::Lerp(LeftCol.R, RightCol.R, T),
                    FMath::Lerp(LeftCol.G, RightCol.G, T),
                    FMath::Lerp(LeftCol.B, RightCol.B, T),
                    FMath::Lerp(LeftCol.A, RightCol.A, T));
            }
            else
            {
                // <50% steel-blue -> luminous tactical cyan gradient
                const FLinearColor LeftCol(0.12f, 0.46f, 0.68f, 0.96f);
                const FLinearColor RightCol(0.34f, 0.90f, 1.00f, 1.00f);
                SliceCol = FLinearColor(
                    FMath::Lerp(LeftCol.R, RightCol.R, T),
                    FMath::Lerp(LeftCol.G, RightCol.G, T),
                    FMath::Lerp(LeftCol.B, RightCol.B, T),
                    FMath::Lerp(LeftCol.A, RightCol.A, T));
            }

            const float SX = InnerX + static_cast<float>(i) * SliceW;
            const float SW = (i == ActiveSlices - 1) ? FMath::Max(0.5f, (InnerX + FillW) - SX) : (SliceW + 0.35f);
            DrawRectFill(Canvas, SX, InnerY, SW, InnerH, SliceCol);
        }

        // Crisp luminous top specular sheen along filled energy bar
        const float SheenH = FMath::Max(1.f, InnerH * 0.34f);
        const FLinearColor SheenCol = bReady
            ? FLinearColor(1.00f, 0.94f, 0.68f, 0.24f + 0.22f * P)
            : (bMidTier ? FLinearColor(1.00f, 0.94f, 0.72f, 0.24f) : FLinearColor(0.84f, 0.98f, 1.00f, 0.24f));
        DrawRectFill(Canvas, InnerX, InnerY, FillW, SheenH, SheenCol);

        // Luminous leading-edge tip pip while charging (clamped strictly inside InnerX..InnerX+InnerW)
        if (!bReady && FillW > 3.f)
        {
            const float TipW = FMath::Min(2.f, FillW);
            const FLinearColor TipCol = bMidTier
                ? FLinearColor(1.00f, 0.94f, 0.64f, 0.94f)
                : FLinearColor(0.76f, 0.98f, 1.00f, 0.94f);
            DrawRectFill(Canvas, InnerX + FillW - TipW, InnerY, TipW, InnerH, TipCol);
        }
    }

    // 3. Four crisp quarter-ticks (25%, 50%, 75% interior notches + 100% terminal readiness notch)
    for (int32 q = 1; q <= 4; ++q)
    {
        const float QFrac = static_cast<float>(q) * 0.25f;
        const bool bReached = (Ratio >= QFrac - 0.005f);
        if (q < 4)
        {
            const float TickX = FMath::RoundToFloat(InnerX + InnerW * QFrac);
            // Dark recessed vertical divider notch
            DrawRectFill(Canvas, TickX, InnerY, 1.f, InnerH, FLinearColor(0.015f, 0.022f, 0.032f, 0.88f));
            // Subtle bottom/top tactical micro-pip (50% midpoint slightly more prominent)
            const float PipH = (q == 2) ? FMath::Max(1.5f, InnerH * 0.42f) : FMath::Max(1.f, InnerH * 0.28f);
            const FLinearColor PipCol = bReached
                ? (bReady ? FLinearColor(1.00f, 0.92f, 0.56f, 0.82f) : FLinearColor(0.95f, 0.96f, 0.98f, 0.48f))
                : FLinearColor(0.40f, 0.50f, 0.58f, 0.58f);
            DrawRectFill(Canvas, TickX, InnerY + InnerH - PipH, 1.f, PipH, PipCol);
        }
        else
        {
            // 100% terminal readiness cap-tick strictly inside the right inner edge
            const float CapW = FMath::Min(2.f, InnerW * 0.04f);
            const float CapX = InnerX + InnerW - CapW;
            const FLinearColor CapCol = bReady
                ? FLinearColor(1.00f, 0.90f + 0.10f * P, 0.42f + 0.34f * P, 1.00f)
                : FLinearColor(0.54f, 0.62f, 0.68f, 0.68f);
            DrawRectFill(Canvas, CapX, InnerY, CapW, InnerH, CapCol);
        }
    }

    // 4. Crisp 4-sided metallic tactical bezel strictly along [X, X+W] x [Y, Y+H]
    const FLinearColor TopRim = bReady
        ? FLinearColor(1.00f, 0.34f + 0.46f * P, 0.14f + 0.18f * P, 0.98f)
        : (bMidTier ? FLinearColor(0.86f, 0.64f, 0.20f, 0.90f) : FLinearColor(0.28f, 0.58f, 0.72f, 0.86f));
    const FLinearColor BotRim(TopRim.R * 0.66f, TopRim.G * 0.66f, TopRim.B * 0.66f, TopRim.A * 0.88f);
    DrawLine2D(Canvas, X, Y, X + W, Y, TopRim, 1.0f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + H, TopRim, 0.9f);
    DrawLine2D(Canvas, X + W, Y + H, X, Y + H, BotRim, 0.9f);
    DrawLine2D(Canvas, X, Y + H, X, Y, TopRim, 0.9f);
}

void FWW3TacticalHUDHelper::DrawStatMicroBar(UCanvas* Canvas, float X, float Y, float W, float H,
                                             const FString& Label, float Value01, const FString& ValueText,
                                             const FLinearColor& BarCol)
{
    if (!Canvas || W <= 14.f || H <= 10.f) return;

    const float Ratio = FMath::Clamp(Value01, 0.f, 1.f);
    const float Chamfer = FMath::Clamp(H * 0.16f, 2.f, 4.5f);

    // Chamfered dark-gunmetal recessed micro-gauge plate
    DrawRectFill(Canvas, X, Y, W, H, FLinearColor(0.024f, 0.034f, 0.048f, 0.94f));
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Max(2.f, H * 0.28f), FLinearColor(1.f, 1.f, 1.f, 0.035f));

    // Steel border with chamfered top-right & bottom-left corner cuts + colored left telemetry rail
    const FLinearColor FrameCol(0.24f, 0.31f, 0.38f, 0.88f);
    DrawLine2D(Canvas, X, Y, X + W - Chamfer, Y, FrameCol, 1.f);
    DrawLine2D(Canvas, X + W - Chamfer, Y, X + W, Y + Chamfer, BarCol, 1.1f);
    DrawLine2D(Canvas, X + W, Y + Chamfer, X + W, Y + H, FrameCol, 1.f);
    DrawLine2D(Canvas, X + W, Y + H, X + Chamfer, Y + H, FrameCol, 1.f);
    DrawLine2D(Canvas, X + Chamfer, Y + H, X, Y + H - Chamfer, FrameCol, 1.f);
    DrawLine2D(Canvas, X, Y + H - Chamfer, X, Y, FrameCol, 1.f);
    DrawRectFill(Canvas, X, Y, 2.f, FMath::Max(4.f, H - Chamfer * 0.5f), BarCol);

    // Inner layout: upper text strip (Label left, ValueText right) + lower segmented fill bar
    const float PadX = FMath::Clamp(W * 0.04f, 4.f, 7.f);
    const float InnerX = X + PadX + 1.f;
    const float InnerW = FMath::Max(10.f, W - PadX * 2.f - 1.f);
    const float BarH = FMath::Clamp(H * 0.26f, 3.5f, 7.f);
    const float BarY = Y + H - BarH - FMath::Clamp(H * 0.11f, 2.f, 3.5f);
    const float TextZoneH = FMath::Max(8.f, BarY - Y - 1.f);
    const float TextScale = FMath::Clamp(TextZoneH / 18.5f, 0.44f, 0.72f);

    const float ValMaxW = InnerW * 0.50f;
    const FString CleanVal = ValueText.IsEmpty() ? FString() : TruncateToWidth(Canvas, ValueText, ValMaxW, TextScale);
    const FVector2D ValSz = MeasureText(Canvas, CleanVal, TextScale);
    const float LblMaxW = FMath::Max(12.f, InnerW - (ValSz.X > 0.f ? (ValSz.X + 4.f) : 0.f));
    const FString CleanLbl = TruncateToWidth(Canvas, Label, LblMaxW, TextScale);
    const float LblH = MeasureText(Canvas, CleanLbl, TextScale).Y;
    const float TextY = Y + FMath::Max(0.5f, (TextZoneH - LblH) * 0.42f);

    DrawTextStyled(Canvas, CleanLbl, InnerX, TextY, FLinearColor(0.74f, 0.81f, 0.85f, 0.96f), TextScale, false, false);
    if (!CleanVal.IsEmpty())
    {
        const FLinearColor ValCol(
            FMath::Clamp(BarCol.R * 0.65f + 0.35f, 0.f, 1.f),
            FMath::Clamp(BarCol.G * 0.65f + 0.35f, 0.f, 1.f),
            FMath::Clamp(BarCol.B * 0.65f + 0.35f, 0.f, 1.f),
            1.f);
        DrawTextStyled(Canvas, CleanVal, InnerX + InnerW - ValSz.X, TextY, ValCol, TextScale, false, false);
    }

    DrawSegmentedBar(Canvas, InnerX, BarY, InnerW, BarH, Ratio, BarCol, FLinearColor(0.06f, 0.08f, 0.10f, 0.96f), 4);
}

void FWW3TacticalHUDHelper::DrawCommandBriefingTooltip(UCanvas* Canvas, const FWW3CommandTooltipData& Tip,
                                                       const FVector4& AnchorCommandCardRect, float CeilingY,
                                                       float MinX, float Scale)
{
    if (!Canvas || Tip.Title.IsEmpty()) return;

    const float S = FMath::Clamp(Scale, 0.68f, 1.55f);
    const float Pad = FMath::RoundToFloat(9.f * S);
    const float GapY = FMath::RoundToFloat(4.f * S);
    const bool bHasRole = !Tip.RoleHint.IsEmpty();
    const bool bHasDesc = !Tip.Desc.IsEmpty();
    const bool bHasWarn = !Tip.RequirementWarning.IsEmpty();

    const float HdrH = FMath::Clamp(FMath::RoundToFloat(28.f * S), 22.f, 44.f);
    const float RoleLineH = bHasRole ? FMath::Clamp(FMath::RoundToFloat(15.f * S), 12.f, 24.f) : 0.f;
    const float DescLineH = bHasDesc ? FMath::Clamp(FMath::RoundToFloat(15.f * S), 12.f, 24.f) : 0.f;
    const float WarnBarH  = bHasWarn ? FMath::Clamp(FMath::RoundToFloat(19.f * S), 15.f, 30.f) : 0.f;

    float TipW = FMath::Clamp(AnchorCommandCardRect.Z * 0.72f, 330.f * S, 540.f * S);
    const float MaxSafeW = FMath::Max(220.f, Canvas->ClipX - MinX - 10.f);
    TipW = FMath::Min(TipW, MaxSafeW);

    const float TipH = Pad * 1.4f + HdrH
        + (bHasRole ? (RoleLineH + GapY) : 0.f)
        + (bHasDesc ? (DescLineH + GapY * 0.7f) : 0.f)
        + (bHasWarn ? (WarnBarH + GapY) : 0.f)
        + 4.f * S;

    const float SafeMinX = FMath::Clamp(MinX, 8.f, FMath::Max(8.f, Canvas->ClipX - TipW - 8.f));
    const float TipX = FMath::Clamp(AnchorCommandCardRect.X, SafeMinX, FMath::Max(SafeMinX, Canvas->ClipX - TipW - 8.f));
    const float AnchorTop = FMath::Min(AnchorCommandCardRect.Y, CeilingY);
    const float TipY = FMath::Clamp(AnchorTop - TipH - 8.f * S, 8.f, FMath::Max(8.f, Canvas->ClipY - TipH - 8.f));

    // MW / Zero Hour beveled gunmetal tactical briefing panel
    const FLinearColor TopStripCol = bHasWarn && Tip.bWarningCritical
        ? FLinearColor(0.96f, 0.28f, 0.22f, 0.98f)
        : Tip.AccentColor;
    DrawBevelPanel(Canvas, TipX, TipY, TipW, TipH,
        FLinearColor(0.026f, 0.038f, 0.054f, 0.97f),
        FLinearColor(0.34f, 0.42f, 0.48f, 0.94f),
        TopStripCol, true);

    // Header band backing strip
    DrawRectFill(Canvas, TipX + 2.f, TipY + 2.5f, TipW - 4.f, HdrH + 3.f, FLinearColor(0.048f, 0.068f, 0.092f, 0.95f));
    DrawLine2D(Canvas, TipX + 3.f, TipY + HdrH + 5.5f, TipX + TipW - 3.f, TipY + HdrH + 5.5f, FLinearColor(0.26f, 0.34f, 0.40f, 0.85f), 1.f);

    float CurX = TipX + Pad;
    const float HdrTopY = TipY + 4.f;
    const float IconDim = FMath::Clamp(HdrH - 4.f, 18.f, 36.f);
    if (IsValid(Tip.IconTex) && Tip.IconTex->GetResource())
    {
        const float IcY = HdrTopY + (HdrH - IconDim) * 0.5f;
        DrawRectFill(Canvas, CurX - 1.f, IcY - 1.f, IconDim + 2.f, IconDim + 2.f, FLinearColor(0.018f, 0.024f, 0.034f, 0.96f));
        FCanvasTileItem IcTile(FVector2D(CurX, IcY), Tip.IconTex->GetResource(), FVector2D(IconDim, IconDim), FLinearColor::White);
        IcTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IcTile);
        DrawLine2D(Canvas, CurX - 1.f, IcY - 1.f, CurX + IconDim + 1.f, IcY - 1.f, TopStripCol, 1.2f);
        CurX += IconDim + 7.f * S;
    }

    // Right-aligned pills inside Header bar: [Power] [$Cost] [Hotkey] (right-to-left so zero overlap!)
    const float PillScale = FMath::Clamp(0.60f * S, 0.48f, 0.86f);
    const float PillH = FMath::Clamp(17.f * S, 13.f, 26.f);
    const float PillY = HdrTopY + (HdrH - PillH) * 0.5f;
    float RightEdge = TipX + TipW - Pad;

    auto DrawHeaderPill = [&](const FString& Text, const FLinearColor& Fill, const FLinearColor& Rim, const FLinearColor& TxtCol)
    {
        if (Text.IsEmpty()) return;
        const FVector2D Sz = MeasureText(Canvas, Text, PillScale);
        const float PW = Sz.X + 10.f * S;
        const float PX = RightEdge - PW;
        DrawRectFill(Canvas, PX, PillY, PW, PillH, Fill);
        DrawLine2D(Canvas, PX, PillY, PX + PW, PillY, Rim, 1.2f);
        DrawLine2D(Canvas, PX + PW, PillY, PX + PW, PillY + PillH, Rim, 1.f);
        DrawLine2D(Canvas, PX + PW, PillY + PillH, PX, PillY + PillH, Rim, 1.f);
        DrawLine2D(Canvas, PX, PillY + PillH, PX, PillY, Rim, 1.f);
        DrawTextStyled(Canvas, Text, PX + PW * 0.5f, PillY + FMath::Max(0.f, (PillH - Sz.Y) * 0.42f), TxtCol, PillScale, false, true);
        RightEdge = PX - 5.f * S;
    };

    if (Tip.PowerDelta != 0)
    {
        const bool bPos = (Tip.PowerDelta > 0);
        const FString PwrStr = FString::Printf(TEXT("%+d PWR"), Tip.PowerDelta);
        DrawHeaderPill(PwrStr,
            bPos ? FLinearColor(0.05f, 0.16f, 0.10f, 0.95f) : FLinearColor(0.20f, 0.06f, 0.06f, 0.95f),
            bPos ? FLinearColor(0.24f, 0.92f, 0.50f, 0.95f) : FLinearColor(0.98f, 0.42f, 0.34f, 0.95f),
            bPos ? FLinearColor(0.36f, 0.98f, 0.58f, 1.f)   : FLinearColor(1.0f, 0.56f, 0.48f, 1.f));
    }
    if (Tip.CostFunds > 0)
    {
        DrawHeaderPill(FString::Printf(TEXT("$%d"), Tip.CostFunds),
            FLinearColor(0.18f, 0.14f, 0.04f, 0.95f),
            FLinearColor(0.96f, 0.80f, 0.28f, 0.95f),
            FLinearColor(1.0f, 0.88f, 0.36f, 1.f));
    }
    if (!Tip.Hotkey.IsEmpty())
    {
        const FString HK = Tip.Hotkey.StartsWith(TEXT("[")) ? Tip.Hotkey : FString::Printf(TEXT("[%s]"), *Tip.Hotkey);
        DrawHeaderPill(HK,
            FLinearColor(0.06f, 0.09f, 0.12f, 0.96f),
            FLinearColor(0.76f, 0.68f, 0.40f, 0.92f),
            FLinearColor(0.98f, 0.92f, 0.64f, 1.f));
    }

    // Bold Header Title truncated strictly before pills
    const float TitleScale = FMath::Clamp(0.76f * S, 0.58f, 1.12f);
    const float AvailTitleW = FMath::Max(40.f, RightEdge - CurX - 4.f);
    const FString CleanTitle = TruncateToWidth(Canvas, Tip.Title.ToUpper(), AvailTitleW, TitleScale);
    const float TitleH = MeasureText(Canvas, CleanTitle, TitleScale).Y;
    DrawTextStyled(Canvas, CleanTitle, CurX, HdrTopY + FMath::Max(0.f, (HdrH - TitleH) * 0.45f), FLinearColor(0.98f, 0.97f, 0.92f, 1.f), TitleScale, false, false);

    // Body rows
    float BodyY = TipY + HdrH + 9.f * S;
    const float BodyX = TipX + Pad;
    const float BodyW = TipW - Pad * 2.f;

    if (bHasRole)
    {
        const float RoleScale = FMath::Clamp(0.64f * S, 0.50f, 0.94f);
        // Subtle cyan/brass role pip + counter hint line
        DrawRectFill(Canvas, BodyX, BodyY + 2.f * S, 3.f, RoleLineH - 4.f * S, FLinearColor(0.32f, 0.86f, 0.98f, 0.95f));
        const FString CleanRole = TruncateToWidth(Canvas, Tip.RoleHint, BodyW - 9.f, RoleScale);
        DrawTextStyled(Canvas, CleanRole, BodyX + 8.f, BodyY, FLinearColor(0.68f, 0.92f, 0.98f, 0.98f), RoleScale, false, false);
        BodyY += RoleLineH + GapY;
    }

    if (bHasDesc)
    {
        const float DescScale = FMath::Clamp(0.62f * S, 0.48f, 0.90f);
        const FString CleanDesc = TruncateToWidth(Canvas, Tip.Desc, BodyW, DescScale);
        DrawTextStyled(Canvas, CleanDesc, BodyX, BodyY, FLinearColor(0.84f, 0.88f, 0.86f, 0.94f), DescScale, false, false);
        BodyY += DescLineH + GapY * 0.7f;
    }

    if (bHasWarn)
    {
        const FLinearColor WarnFill = Tip.bWarningCritical
            ? FLinearColor(0.24f, 0.05f, 0.05f, 0.96f)
            : FLinearColor(0.22f, 0.14f, 0.03f, 0.96f);
        const FLinearColor WarnRim = Tip.bWarningCritical
            ? FLinearColor(0.98f, 0.28f, 0.22f, 0.98f)
            : FLinearColor(0.98f, 0.72f, 0.16f, 0.98f);
        const FLinearColor WarnTxt = Tip.bWarningCritical
            ? FLinearColor(1.0f, 0.52f, 0.44f, 1.f)
            : FLinearColor(1.0f, 0.86f, 0.36f, 1.f);

        DrawRectFill(Canvas, BodyX, BodyY, BodyW, WarnBarH, WarnFill);
        DrawRectFill(Canvas, BodyX, BodyY, 3.5f, WarnBarH, WarnRim);
        DrawLine2D(Canvas, BodyX, BodyY, BodyX + BodyW, BodyY, WarnRim, 1.f);
        DrawLine2D(Canvas, BodyX, BodyY + WarnBarH, BodyX + BodyW, BodyY + WarnBarH, WarnRim, 1.f);

        const float WarnScale = FMath::Clamp(0.62f * S, 0.48f, 0.90f);
        const FString CleanWarn = TruncateToWidth(Canvas, Tip.RequirementWarning.ToUpper(), BodyW - 12.f, WarnScale);
        const float WarnTxtH = MeasureText(Canvas, CleanWarn, WarnScale).Y;
        DrawTextStyled(Canvas, CleanWarn, BodyX + 8.f, BodyY + FMath::Max(0.5f, (WarnBarH - WarnTxtH) * 0.45f), WarnTxt, WarnScale, false, false);
    }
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

void FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(UCanvas* Canvas, UTexture2D* PortraitTex,
                                                       float X, float Y, float W, float H,
                                                       const FLinearColor& FactionAccent,
                                                       bool bLeaderReady, float Pulse01,
                                                       bool bShowReadyLabel, float Alpha)
{
    if (!Canvas || W <= 4.f || H <= 4.f || Alpha <= 0.01f) return;

    const float P = bLeaderReady ? FMath::Clamp(Pulse01, 0.f, 1.f) : 0.f;
    const float MinDim = FMath::Min(W, H);

    // 1. Dark recessed gunmetal housing strictly inside [X, X+W] x [Y, Y+H]
    DrawRectFill(Canvas, X, Y, W, H, FLinearColor(0.018f, 0.024f, 0.034f, 0.96f * Alpha));

    // 2. Inset commander portrait texture (or tinted faction metallic fallback)
    const float Inset = FMath::Clamp(FMath::RoundToFloat(MinDim * 0.055f), 1.5f, 3.0f);
    const float ImgX = X + Inset;
    const float ImgY = Y + Inset;
    const float ImgW = FMath::Max(2.f, W - Inset * 2.f);
    const float ImgH = FMath::Max(2.f, H - Inset * 2.f);

    if (IsValid(PortraitTex) && PortraitTex->GetResource())
    {
        FCanvasTileItem Tile(FVector2D(ImgX, ImgY), PortraitTex->GetResource(), FVector2D(ImgW, ImgH), FLinearColor(1.f, 1.f, 1.f, Alpha));
        Tile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(Tile);
    }
    else
    {
        DrawRectFill(Canvas, ImgX, ImgY, ImgW, ImgH,
            FLinearColor(FactionAccent.R * 0.34f + 0.04f, FactionAccent.G * 0.34f + 0.05f, FactionAccent.B * 0.34f + 0.06f, 0.92f * Alpha));
    }

    // Subtle top tactical glass sheen & lower contrast vignette strictly inside portrait
    DrawRectFill(Canvas, ImgX, ImgY, ImgW, FMath::Max(2.f, ImgH * 0.16f), FLinearColor(1.f, 0.97f, 0.88f, 0.065f * Alpha));
    DrawRectFill(Canvas, ImgX, ImgY + ImgH * 0.72f, ImgW, ImgH * 0.28f, FLinearColor(0.01f, 0.015f, 0.024f, 0.42f * Alpha));

    // 3. Live Leader-Ability [E] READY warm gold perimeter breathing glow (strictly inside [X, X+W] x [Y, Y+H])
    if (bLeaderReady)
    {
        const float OuterGlowT = FMath::Clamp(MinDim * 0.065f, 1.8f, 3.6f);
        const float OuterGlowA = (0.24f + 0.34f * P) * Alpha;
        const FLinearColor OuterGlow(1.00f, 0.84f, 0.26f, OuterGlowA);
        DrawRectFill(Canvas, X, Y, W, OuterGlowT, OuterGlow);
        DrawRectFill(Canvas, X, Y + H - OuterGlowT, W, OuterGlowT, OuterGlow);
        DrawRectFill(Canvas, X, Y + OuterGlowT, OuterGlowT, FMath::Max(0.f, H - OuterGlowT * 2.f), OuterGlow);
        DrawRectFill(Canvas, X + W - OuterGlowT, Y + OuterGlowT, OuterGlowT, FMath::Max(0.f, H - OuterGlowT * 2.f), OuterGlow);

        const float InnerGlowA = (0.20f + 0.32f * P) * Alpha;
        const FLinearColor InnerGlow(1.00f, 0.92f, 0.48f, InnerGlowA);
        DrawLine2D(Canvas, ImgX, ImgY, ImgX + ImgW, ImgY, InnerGlow, 1.0f);
        DrawLine2D(Canvas, ImgX + ImgW, ImgY, ImgX + ImgW, ImgY + ImgH, InnerGlow, 1.0f);
        DrawLine2D(Canvas, ImgX + ImgW, ImgY + ImgH, ImgX, ImgY + ImgH, InnerGlow, 1.0f);
        DrawLine2D(Canvas, ImgX, ImgY + ImgH, ImgX, ImgY, InnerGlow, 1.0f);
    }

    // 4. Brushed-brass inner metallic bevel rim (lit top-left, burnished bottom-right)
    const float RimIn = 1.0f;
    const float RX0 = X + RimIn;
    const float RY0 = Y + RimIn;
    const float RX1 = X + W - RimIn;
    const float RY1 = Y + H - RimIn;

    const FLinearColor BrassHi = bLeaderReady
        ? FLinearColor(1.00f, 0.87f + 0.08f * P, 0.36f + 0.14f * P, (0.90f + 0.10f * P) * Alpha)
        : FLinearColor(0.84f, 0.71f, 0.35f, 0.90f * Alpha);
    const FLinearColor BrassMid = bLeaderReady
        ? FLinearColor(0.86f, 0.69f, 0.24f, 0.92f * Alpha)
        : FLinearColor(0.62f, 0.50f, 0.22f, 0.88f * Alpha);
    const FLinearColor BrassSpec(1.00f, 0.95f, 0.72f, (bLeaderReady ? (0.34f + 0.20f * P) : 0.22f) * Alpha);

    const FLinearColor OuterBevel(0.05f, 0.07f, 0.10f, 0.90f * Alpha);
    DrawLine2D(Canvas, X + 0.5f, Y + 0.5f, X + W - 0.5f, Y + 0.5f, OuterBevel, 1.0f);
    DrawLine2D(Canvas, X + W - 0.5f, Y + 0.5f, X + W - 0.5f, Y + H - 0.5f, OuterBevel, 1.0f);
    DrawLine2D(Canvas, X + W - 0.5f, Y + H - 0.5f, X + 0.5f, Y + H - 0.5f, OuterBevel, 1.0f);
    DrawLine2D(Canvas, X + 0.5f, Y + H - 0.5f, X + 0.5f, Y + 0.5f, OuterBevel, 1.0f);

    DrawLine2D(Canvas, RX0, RY0, RX1, RY0, BrassHi, 1.35f);
    DrawLine2D(Canvas, RX0, RY0, RX0, RY1, BrassHi, 1.25f);
    DrawLine2D(Canvas, RX1, RY0, RX1, RY1, BrassMid, 1.25f);
    DrawLine2D(Canvas, RX0, RY1, RX1, RY1, BrassMid, 1.35f);
    DrawRectFill(Canvas, RX0 + 2.f, RY0, FMath::Max(2.f, (RX1 - RX0) - 4.f), 0.9f, BrassSpec);

    // 5. Crisp chamfered corner L-brackets (all 4 corners, strictly inside [X, X+W] x [Y, Y+H])
    const float BL = FMath::Clamp(FMath::RoundToFloat(MinDim * 0.23f), 5.f, 14.f);
    const float Cham = FMath::Clamp(FMath::RoundToFloat(MinDim * 0.075f), 2.f, 4.5f);
    const float BrkThick = FMath::Clamp(MinDim * 0.036f, 1.35f, 2.2f);
    const FLinearColor BrkCol = bLeaderReady
        ? FLinearColor(1.00f, 0.90f + 0.06f * P, 0.44f + 0.14f * P, 0.98f * Alpha)
        : FLinearColor(0.92f, 0.80f, 0.44f, 0.95f * Alpha);

    // Subtle faction crest micro-bar tucked cleanly along top rim between corner brackets
    const float CrestSpan = (W - BL * 2.f) - 4.f;
    if (CrestSpan >= 6.f)
    {
        const FLinearColor FactionBar(
            FMath::Clamp(FactionAccent.R * 0.85f + 0.15f, 0.f, 1.f),
            FMath::Clamp(FactionAccent.G * 0.85f + 0.15f, 0.f, 1.f),
            FMath::Clamp(FactionAccent.B * 0.85f + 0.15f, 0.f, 1.f),
            0.92f * Alpha);
        DrawRectFill(Canvas, X + BL + 2.f, Y + 1.f, CrestSpan, 1.5f, FactionBar);
    }

    const float BX0 = X + 0.6f;
    const float BY0 = Y + 0.6f;
    const float BX1 = X + W - 0.6f;
    const float BY1 = Y + H - 0.6f;

    // Top-Left chamfered L-bracket
    DrawLine2D(Canvas, BX0, BY0 + Cham, BX0 + Cham, BY0, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX0 + Cham, BY0, BX0 + BL, BY0, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX0, BY0 + Cham, BX0, BY0 + BL, BrkCol, BrkThick);

    // Top-Right chamfered L-bracket
    DrawLine2D(Canvas, BX1 - BL, BY0, BX1 - Cham, BY0, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX1 - Cham, BY0, BX1, BY0 + Cham, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX1, BY0 + Cham, BX1, BY0 + BL, BrkCol, BrkThick);

    // Bottom-Left chamfered L-bracket
    DrawLine2D(Canvas, BX0, BY1 - BL, BX0, BY1 - Cham, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX0, BY1 - Cham, BX0 + Cham, BY1, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX0 + Cham, BY1, BX0 + BL, BY1, BrkCol, BrkThick);

    // Bottom-Right chamfered L-bracket
    DrawLine2D(Canvas, BX1 - BL, BY1, BX1 - Cham, BY1, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX1 - Cham, BY1, BX1, BY1 - Cham, BrkCol, BrkThick);
    DrawLine2D(Canvas, BX1, BY1 - Cham, BX1, BY1 - BL, BrkCol, BrkThick);

    // 6. Live bottom-right "LDR RDY" emerald/gold status dot (+ micro-tag when portrait width permits)
    if (bLeaderReady)
    {
        const FLinearColor DotHalo(1.00f, 0.86f, 0.28f, (0.42f + 0.44f * P) * Alpha);
        const FLinearColor DotCore(
            FMath::Lerp(0.18f, 0.64f, P),
            FMath::Lerp(0.94f, 1.00f, P),
            FMath::Lerp(0.46f, 0.30f, P),
            Alpha);

        const float Margin = FMath::Clamp(Inset + 1.f, 2.f, 4.f);
        const float MaxTagW = W - Margin * 2.f;
        const float DotSz = FMath::Clamp(FMath::RoundToFloat(MinDim * 0.095f), 3.0f, 5.5f);
        const float TagScale = FMath::Clamp(MinDim / 138.f, 0.34f, 0.50f);

        FString ReadyTag;
        FVector2D TagTxtSz = FVector2D::ZeroVector;
        float PillW = 0.f;
        const float PillPadL = 2.5f;
        const float DotGap = 2.5f;
        const float PillPadR = 2.5f;

        if (bShowReadyLabel && MaxTagW >= 24.f)
        {
            const FVector2D FullSz = MeasureText(Canvas, TEXT("LDR RDY"), TagScale);
            const float FullW = FMath::CeilToFloat(PillPadL + DotSz + DotGap + FullSz.X + PillPadR);
            if (FullW <= MaxTagW)
            {
                ReadyTag = TEXT("LDR RDY");
                TagTxtSz = FullSz;
                PillW = FullW;
            }
            else
            {
                const FVector2D ShortSz = MeasureText(Canvas, TEXT("RDY"), TagScale);
                const float ShortW = FMath::CeilToFloat(PillPadL + DotSz + DotGap + ShortSz.X + PillPadR);
                if (ShortW <= MaxTagW)
                {
                    ReadyTag = TEXT("RDY");
                    TagTxtSz = ShortSz;
                    PillW = ShortW;
                }
            }
        }

        if (!ReadyTag.IsEmpty())
        {
            const float PillH = FMath::Clamp(FMath::CeilToFloat(FMath::Max(DotSz + 3.f, TagTxtSz.Y + 1.5f)), 8.5f, 14.f);
            const float PillX = X + W - Margin - PillW;
            const float PillY = Y + H - Margin - PillH;

            DrawRectFill(Canvas, PillX, PillY, PillW, PillH, FLinearColor(0.022f, 0.064f, 0.048f, 0.94f * Alpha));
            const FLinearColor PillBorder(
                FMath::Lerp(0.28f, 0.98f, P * 0.65f),
                FMath::Lerp(0.88f, 0.84f, P * 0.35f),
                FMath::Lerp(0.48f, 0.28f, P * 0.65f),
                0.96f * Alpha);
            DrawLine2D(Canvas, PillX, PillY, PillX + PillW, PillY, PillBorder, 1.0f);
            DrawLine2D(Canvas, PillX + PillW, PillY, PillX + PillW, PillY + PillH, PillBorder, 0.9f);
            DrawLine2D(Canvas, PillX + PillW, PillY + PillH, PillX, PillY + PillH, PillBorder, 0.9f);
            DrawLine2D(Canvas, PillX, PillY + PillH, PillX, PillY, PillBorder, 0.9f);

            const float DotX = PillX + PillPadL;
            const float DotY = PillY + (PillH - DotSz) * 0.5f;
            DrawRectFill(Canvas, DotX - 0.8f, DotY - 0.8f, DotSz + 1.6f, DotSz + 1.6f, DotHalo);
            DrawRectFill(Canvas, DotX, DotY, DotSz, DotSz, DotCore);

            const FLinearColor TagCol(
                FMath::Lerp(0.64f, 1.00f, P * 0.55f),
                FMath::Lerp(0.98f, 0.92f, P * 0.35f),
                FMath::Lerp(0.72f, 0.44f, P * 0.65f),
                Alpha);
            DrawTextStyled(Canvas, ReadyTag, DotX + DotSz + DotGap, PillY + FMath::Max(0.f, (PillH - TagTxtSz.Y) * 0.38f), TagCol, TagScale, false, false);
        }
        else
        {
            const float DotBox = FMath::Clamp(DotSz + 2.f, 5.f, 8.f);
            const float DotX = X + W - Margin - DotBox;
            const float DotY = Y + H - Margin - DotBox;
            DrawRectFill(Canvas, DotX - 1.f, DotY - 1.f, DotBox + 2.f, DotBox + 2.f, DotHalo);
            DrawRectFill(Canvas, DotX, DotY, DotBox, DotBox, FLinearColor(0.02f, 0.04f, 0.03f, 0.96f * Alpha));
            DrawRectFill(Canvas, DotX + 1.f, DotY + 1.f, DotBox - 2.f, DotBox - 2.f, DotCore);
        }
    }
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

float FWW3TacticalHUDHelper::DrawWorldVetChevrons(UCanvas* Canvas, float RightX, float CenterY, int32 VetRank, float Scale)
{
    if (!Canvas || VetRank <= 0) return 0.f;

    const int32 Rank = FMath::Clamp(VetRank, 1, 3);
    const float S = FMath::Clamp(Scale, 0.72f, 1.65f);
    const float HalfSpan = 3.4f * S;
    const float ChevDrop = 2.6f * S;
    const float StackStep = 3.0f * S;
    const float TotalW = FMath::CeilToFloat(HalfSpan * 2.f + 3.0f * S);
    const float CX = RightX - TotalW * 0.5f;
    const float TotalStackH = ChevDrop + static_cast<float>(Rank - 1) * StackStep;
    const float TopApexY = CenterY - TotalStackH * 0.5f;

    const float CoreThick = FMath::Clamp(1.35f * S, 1.15f, 2.20f);
    const float OutlineThick = CoreThick + 1.85f;
    const float OutExtX = 0.65f * S;
    const float OutExtY = 0.50f * S;

    const FLinearColor DarkOutline(0.016f, 0.020f, 0.028f, 0.96f);
    const FLinearColor GoldDeep(0.76f, 0.54f, 0.10f, 0.98f);
    const FLinearColor GoldPrimary = (Rank >= 3)
        ? FLinearColor(1.00f, 0.90f, 0.36f, 1.00f)
        : ((Rank == 2) ? FLinearColor(0.98f, 0.84f, 0.28f, 1.00f) : FLinearColor(0.94f, 0.78f, 0.24f, 1.00f));
    const FLinearColor GoldSpec(1.00f, 0.97f, 0.72f, 0.96f);

    // Pass 1: crisp dark 1px vector backing outline behind all stacked chevrons (^, ^^, ^^^) for terrain-proof contrast
    for (int32 i = 0; i < Rank; ++i)
    {
        const float ApexY = TopApexY + static_cast<float>(i) * StackStep;
        DrawLine2D(Canvas, CX - HalfSpan - OutExtX, ApexY + ChevDrop + OutExtY, CX, ApexY - 0.35f, DarkOutline, OutlineThick);
        DrawLine2D(Canvas, CX, ApexY - 0.35f, CX + HalfSpan + OutExtX, ApexY + ChevDrop + OutExtY, DarkOutline, OutlineThick);
    }

    // Pass 2: brushed-gold stacked vector chevrons with lower bronze bevel & specular apex glint
    for (int32 i = 0; i < Rank; ++i)
    {
        const float ApexY = TopApexY + static_cast<float>(i) * StackStep;
        // Subtle lower brushed-bronze shadow edge
        DrawLine2D(Canvas, CX - HalfSpan, ApexY + ChevDrop + 0.55f, CX, ApexY + 0.55f, GoldDeep, CoreThick);
        DrawLine2D(Canvas, CX, ApexY + 0.55f, CX + HalfSpan, ApexY + ChevDrop + 0.55f, GoldDeep, CoreThick);
        // Primary razor-sharp brushed-gold chevron arms
        DrawLine2D(Canvas, CX - HalfSpan, ApexY + ChevDrop, CX, ApexY, GoldPrimary, CoreThick);
        DrawLine2D(Canvas, CX, ApexY, CX + HalfSpan, ApexY + ChevDrop, GoldPrimary, CoreThick);
        // Tiny specular highlight at chevron peak
        DrawRectFill(Canvas, CX - 0.65f, ApexY - 0.45f, 1.3f, 1.1f, GoldSpec);
    }

    return TotalW;
}

float FWW3TacticalHUDHelper::MeasureVetRankBadgePillWidth(UCanvas* Canvas, int32 VetRank, float Scale)
{
    if (!Canvas || VetRank <= 0) return 0.f;
    const int32 Rank = FMath::Clamp(VetRank, 1, 3);
    const float S = FMath::Clamp(Scale, 0.72f, 1.48f);
    const float PillH = FMath::Clamp(FMath::RoundToFloat(14.5f * S), 11.f, 22.f);
    const float ChevSlotW = FMath::Clamp(FMath::RoundToFloat(PillH * 0.76f), 8.5f, 16.f);
    const float TextScale = FMath::Clamp(0.54f * S, 0.42f, 0.82f);
    const FString Label = (Rank >= 3) ? TEXT("VET III") : ((Rank == 2) ? TEXT("VET II") : TEXT("VET I"));
    const float TxtW = MeasureText(Canvas, Label, TextScale).X;
    const float PadL = FMath::RoundToFloat(4.5f * S);
    const float Gap = FMath::RoundToFloat(3.5f * S);
    const float PadR = FMath::RoundToFloat(5.f * S);
    return FMath::CeilToFloat(PadL + ChevSlotW + Gap + TxtW + PadR);
}

float FWW3TacticalHUDHelper::DrawVetRankBadgePill(UCanvas* Canvas, float RightX, float TopY, int32 VetRank, float Scale)
{
    if (!Canvas || VetRank <= 0) return 0.f;

    const int32 Rank = FMath::Clamp(VetRank, 1, 3);
    const float S = FMath::Clamp(Scale, 0.72f, 1.48f);
    const float PillH = FMath::Clamp(FMath::RoundToFloat(14.5f * S), 11.f, 22.f);
    const float ChevSlotW = FMath::Clamp(FMath::RoundToFloat(PillH * 0.76f), 8.5f, 16.f);
    const float TextScale = FMath::Clamp(0.54f * S, 0.42f, 0.82f);
    const FString Label = (Rank >= 3) ? TEXT("VET III") : ((Rank == 2) ? TEXT("VET II") : TEXT("VET I"));
    const FVector2D TxtSz = MeasureText(Canvas, Label, TextScale);

    const float PadL = FMath::RoundToFloat(4.5f * S);
    const float Gap = FMath::RoundToFloat(3.5f * S);
    const float PadR = FMath::RoundToFloat(5.f * S);
    const float PillW = FMath::CeilToFloat(PadL + ChevSlotW + Gap + TxtSz.X + PadR);
    const float X = RightX - PillW;
    const float Y = TopY;

    // Metallic dark-bronze/gold recessed pill body with subtle top gold sheen
    const FLinearColor BgCol = (Rank >= 3)
        ? FLinearColor(0.24f, 0.165f, 0.030f, 0.98f)
        : ((Rank == 2) ? FLinearColor(0.18f, 0.130f, 0.032f, 0.96f) : FLinearColor(0.13f, 0.098f, 0.030f, 0.96f));
    const FLinearColor GoldRim = (Rank >= 3)
        ? FLinearColor(1.0f, 0.88f, 0.34f, 1.0f)
        : FLinearColor(0.95f, 0.78f, 0.26f, 0.96f);
    const FLinearColor GoldHi(1.0f, 0.92f, 0.42f, 1.0f);
    const FLinearColor GoldDeep(0.76f, 0.56f, 0.12f, 1.0f);

    DrawRectFill(Canvas, X + 1.f, Y + 1.f, PillW, PillH, FLinearColor(0.f, 0.f, 0.f, 0.44f));
    DrawRectFill(Canvas, X, Y, PillW, PillH, BgCol);
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, PillW - 2.f, FMath::Max(2.f, PillH * 0.38f), FLinearColor(1.0f, 0.90f, 0.45f, (Rank >= 3) ? 0.20f : 0.13f));

    // Left brass bar + 4-sided crisp metallic gold border
    DrawRectFill(Canvas, X, Y, 2.f, PillH, GoldRim);
    DrawLine2D(Canvas, X, Y, X + PillW, Y, GoldRim, 1.2f);
    DrawLine2D(Canvas, X + PillW, Y, X + PillW, Y + PillH, GoldRim, 1.0f);
    DrawLine2D(Canvas, X + PillW, Y + PillH, X, Y + PillH, GoldDeep, 1.0f);
    DrawLine2D(Canvas, X, Y + PillH, X, Y, GoldRim, 1.0f);

    // Compact stacked metallic brass chevrons on left inside pill
    const float ChevCX = X + PadL + ChevSlotW * 0.5f;
    const float HalfSpan = FMath::Max(2.4f, ChevSlotW * 0.40f);
    const float ChevDrop = FMath::Clamp(2.2f * S, 1.8f, 3.6f);
    const float ChevThick = FMath::Clamp(1.35f * S, 1.15f, 2.2f);

    auto DrawPillChevron = [&](float ApexY)
    {
        DrawLine2D(Canvas, ChevCX - HalfSpan, ApexY + ChevDrop + 0.7f, ChevCX, ApexY + 0.7f, GoldDeep, ChevThick);
        DrawLine2D(Canvas, ChevCX, ApexY + 0.7f, ChevCX + HalfSpan, ApexY + ChevDrop + 0.7f, GoldDeep, ChevThick);
        DrawLine2D(Canvas, ChevCX - HalfSpan, ApexY + ChevDrop, ChevCX, ApexY, GoldHi, ChevThick);
        DrawLine2D(Canvas, ChevCX, ApexY, ChevCX + HalfSpan, ApexY + ChevDrop, GoldHi, ChevThick);
    };

    if (Rank == 1)
    {
        DrawPillChevron(Y + (PillH - ChevDrop) * 0.48f);
    }
    else if (Rank == 2)
    {
        DrawPillChevron(Y + PillH * 0.22f);
        DrawPillChevron(Y + PillH * 0.52f);
    }
    else
    {
        DrawPillChevron(Y + PillH * 0.14f);
        DrawPillChevron(Y + PillH * 0.40f);
        DrawPillChevron(Y + PillH * 0.66f);
    }

    // Crisp metallic gold VET I / VET II / VET III label
    const float TxtX = X + PadL + ChevSlotW + Gap;
    const float TxtY = Y + FMath::Max(0.f, (PillH - TxtSz.Y) * 0.44f);
    DrawTextStyled(Canvas, Label, TxtX, TxtY, GoldHi, TextScale, false, false);
    return PillW;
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
                                              const FString& LockTierTag,
                                              float CooldownFrac01, bool bPulseReady)
{
    if (!Canvas || W <= 1.f || H <= 1.f) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);
    const bool bActiveLook = bHighlighted || (bHover && bEnabled);
    const float PowerCdFrac = FMath::Clamp(CooldownFrac01, 0.f, 1.f);
    const bool bShowPowerCooldown = (PowerCdFrac > 0.001f);
    const bool bShowReadyPulse = bPulseReady && bEnabled && !bShowPowerCooldown;
    const float ReadyPulse01 = bShowReadyPulse
        ? (0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 3.5f))
        : 0.f;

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
        ? (bHighlighted ? FLinearColor(0.56f, 0.96f, 0.68f, 1.f) : FLinearColor(0.84f, 0.86f, 0.90f, 0.95f))
        : (SubLabel.StartsWith(TEXT("$"))
            ? FLinearColor(1.00f, 0.88f, 0.42f, 1.f)
            : (SubLabel.Contains(TEXT("READY")) || SubLabel.Contains(TEXT("LAUNCH")) || SubLabel.Contains(TEXT("ACTIVE")) || SubLabel.Contains(TEXT("UNLOCKED"))
                ? FLinearColor(0.46f, 0.98f, 0.62f, 1.f)
                : FLinearColor(0.88f, 0.92f, 0.96f, 1.f)));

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

    // Helper: Zero Hour General's Power cooldown sweep curtain, glowing bottom amber-brass progress bar & crisp readout
    auto DrawPowerCooldownOverlay = [&](bool bDrawReadoutPill, float ReadoutCenterX, float ReadoutCenterY, float ReadoutMaxRightX)
    {
        if (!bShowPowerCooldown) return;

        const float InnerW = FMath::Max(2.f, W - 2.f);
        const float InnerH = FMath::Max(2.f, H - 2.f);
        const float SweepH = InnerH * PowerCdFrac;
        DrawRectFill(Canvas, X + 1.f, Y + 1.f, InnerW, SweepH, FLinearColor(0.012f, 0.018f, 0.028f, 0.56f));
        if (PowerCdFrac < 0.99f && SweepH >= 2.f)
        {
            const float EdgeY = Y + 1.f + SweepH;
            DrawLine2D(Canvas, X + 2.f, EdgeY, X + W - 2.f, EdgeY, FLinearColor(1.0f, 0.78f, 0.24f, 0.86f), 1.25f);
        }

        // Glowing amber-brass horizontal progress bar along bottom edge (fills left-to-right as recharge completes)
        const float BarH = FMath::Clamp(H * 0.09f, 2.5f, 4.5f);
        const float BarX = X + 2.5f;
        const float BarW = FMath::Max(4.f, W - 4.f);
        const float BarY = Y + H - BarH - 1.f;
        const float Charge01 = FMath::Clamp(1.f - PowerCdFrac, 0.f, 1.f);
        DrawRectFill(Canvas, BarX, BarY, BarW, BarH, FLinearColor(0.018f, 0.024f, 0.034f, 0.96f));
        DrawLine2D(Canvas, BarX, BarY, BarX + BarW, BarY, FLinearColor(0.44f, 0.34f, 0.14f, 0.74f), 0.8f);
        if (Charge01 > 0.005f)
        {
            const float FillW = BarW * Charge01;
            DrawRectFill(Canvas, BarX, BarY, FillW, BarH, FLinearColor(0.98f, 0.74f, 0.18f, 0.98f));
            DrawRectFill(Canvas, BarX, BarY, FillW, FMath::Max(1.f, BarH * 0.42f), FLinearColor(1.0f, 0.94f, 0.62f, 0.64f));
            DrawRectFill(Canvas, FMath::Max(BarX, BarX + FillW - 2.f), BarY, FMath::Min(2.f, FillW), BarH, FLinearColor(1.0f, 0.98f, 0.82f, 0.98f));
        }

        // Crisp remaining seconds readout badge (clamped strictly left of HotkeyBadge for zero overlap across 720p..4K)
        if (bDrawReadoutPill && !SubLabel.IsEmpty())
        {
            const float ReadScale = FMath::Clamp(H / 64.f, 0.48f, 0.74f);
            const FVector2D RdSz = MeasureText(Canvas, SubLabel, ReadScale);
            const float PillW = FMath::Clamp(RdSz.X + 7.f, 18.f, FMath::Max(18.f, W - 6.f));
            const float PillH = FMath::Clamp(RdSz.Y + 3.f, 10.f, FMath::Max(10.f, H * 0.36f));
            const float MaxPillX = FMath::Max(X + 3.f, ReadoutMaxRightX - PillW);
            const float PillX = FMath::Clamp(ReadoutCenterX - PillW * 0.5f, X + 3.f, MaxPillX);
            const float PillY = FMath::Clamp(ReadoutCenterY - PillH * 0.5f, Y + 1.5f, FMath::Max(Y + 1.5f, BarY - PillH - 1.f));
            DrawRectFill(Canvas, PillX, PillY, PillW, PillH, FLinearColor(0.020f, 0.028f, 0.042f, 0.92f));
            DrawLine2D(Canvas, PillX, PillY, PillX + PillW, PillY, FLinearColor(0.98f, 0.78f, 0.24f, 0.94f), 1.1f);
            DrawLine2D(Canvas, PillX, PillY + PillH, PillX + PillW, PillY + PillH, FLinearColor(0.70f, 0.52f, 0.14f, 0.82f), 0.9f);
            DrawTextStyled(Canvas, SubLabel, PillX + PillW * 0.5f, PillY + FMath::Max(0.f, (PillH - RdSz.Y) * 0.42f), FLinearColor(1.0f, 0.90f, 0.44f, 1.f), ReadScale, false, true);
        }
    };

    // Helper: Zero Hour 100% READY subtle animated golden-brass corner pulse (sin(Time * 3.5f))
    auto DrawReadyPulseOverlay = [&]()
    {
        if (!bShowReadyPulse) return;

        DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Max(2.f, H * 0.24f),
            FLinearColor(1.0f, 0.86f, 0.30f, FMath::Lerp(0.025f, 0.105f, ReadyPulse01)));

        const FLinearColor PulseRim(
            1.0f,
            FMath::Lerp(0.76f, 0.92f, ReadyPulse01),
            FMath::Lerp(0.20f, 0.46f, ReadyPulse01),
            FMath::Lerp(0.36f, 0.88f, ReadyPulse01));
        DrawLine2D(Canvas, X, Y, X + W, Y, PulseRim, 1.35f);
        DrawLine2D(Canvas, X + W, Y, X + W, Y + H, PulseRim, 1.25f);
        DrawLine2D(Canvas, X + W, Y + H, X, Y + H, PulseRim, 1.35f);
        DrawLine2D(Canvas, X, Y + H, X, Y, PulseRim, 1.25f);

        const float BrkLen = FMath::Clamp(FMath::Min(W, H) * 0.22f, 4.5f, 9.f);
        const float BrkThick = FMath::Lerp(1.6f, 2.4f, ReadyPulse01);
        const FLinearColor BrkCol(
            1.0f,
            FMath::Lerp(0.80f, 0.96f, ReadyPulse01),
            FMath::Lerp(0.24f, 0.58f, ReadyPulse01),
            FMath::Lerp(0.60f, 1.0f, ReadyPulse01));
        DrawLine2D(Canvas, X, Y, X + BrkLen, Y, BrkCol, BrkThick);
        DrawLine2D(Canvas, X, Y, X, Y + BrkLen, BrkCol, BrkThick);
        DrawLine2D(Canvas, X + W, Y, X + W - BrkLen, Y, BrkCol, BrkThick);
        DrawLine2D(Canvas, X + W, Y, X + W, Y + BrkLen, BrkCol, BrkThick);
        DrawLine2D(Canvas, X, Y + H, X + BrkLen, Y + H, BrkCol, BrkThick);
        DrawLine2D(Canvas, X, Y + H, X, Y + H - BrkLen, BrkCol, BrkThick);
        DrawLine2D(Canvas, X + W, Y + H, X + W - BrkLen, Y + H, BrkCol, BrkThick);
        DrawLine2D(Canvas, X + W, Y + H, X + W, Y + H - BrkLen, BrkCol, BrkThick);

        DrawRectFill(Canvas, X + 2.5f, Y + H - 2.f, FMath::Max(2.f, W - 4.f), 2.f,
            FLinearColor(1.0f, 0.84f, 0.28f, FMath::Lerp(0.42f, 0.92f, ReadyPulse01)));
    };

    // Helper: draw bottom metadata row ($Cost left-amber + PowerDelta right-emerald/coral) with zero overlap
    auto DrawMetaRow = [&](float RowX, float RowY, float RowW, float RowH, float BaseScale)
    {
        if (!bHasMetaRow || RowW <= 8.f) return;
        const float MetaScale = FMath::Clamp(BaseScale, 0.58f, 0.74f);
        const float RightW = RightMetaBadge.IsEmpty() ? 0.f : MeasureText(Canvas, RightMetaBadge, MetaScale).X;
        const float LeftAvailW = FMath::Max(8.f, RowW - (RightW > 0.f ? (RightW + 4.f) : 0.f));

        if (!SubLabel.IsEmpty())
        {
            const FString CleanSub = TruncateToWidth(Canvas, SubLabel, LeftAvailW, MetaScale);
            const float SubY = RowY + FMath::Max(0.f, (RowH - MeasureText(Canvas, CleanSub, MetaScale).Y) * 0.42f);
            DrawTextStyled(Canvas, CleanSub, RowX, SubY, SubColorResolved, MetaScale, false, false);
        }
        if (!RightMetaBadge.IsEmpty())
        {
            const FString CleanRight = TruncateToWidth(Canvas, RightMetaBadge, FMath::Max(16.f, RowW * 0.52f), MetaScale);
            const FVector2D RSz = MeasureText(Canvas, CleanRight, MetaScale);
            const FLinearColor RCol = bEnabled ? RightMetaColor : FLinearColor(RightMetaColor.R * 0.80f, RightMetaColor.G * 0.80f, RightMetaColor.B * 0.80f, 0.90f);
            const float RX = RowX + RowW - RSz.X;
            const float RY = RowY + FMath::Max(0.f, (RowH - RSz.Y) * 0.42f);
            DrawTextStyled(Canvas, CleanRight, RX, RY, RCol, MetaScale, false, false);
        }
    };

    // =========================================================================
    // MODE 0: WIDE HORIZONTAL ICON-LEFT CARD (Doctrine / Tech Ladder / Pop-up rows)
    // Crisp square icon on left + bold high-contrast 2-line typography on right!
    // =========================================================================
    if (bHasValidIcon && H >= 32.f && W >= H * 3.1f && (W - FMath::Clamp(H - 8.f, 24.f, 44.f) - 42.f) >= 72.f)
    {
        const float SockDim = FMath::Clamp(H - 8.f, 24.f, 44.f);
        const float SockX = X + 5.f;
        const float SockY = Y + (H - SockDim) * 0.5f;
        DrawRectFill(Canvas, SockX, SockY, SockDim, SockDim, FLinearColor(0.018f, 0.024f, 0.034f, 0.96f));
        const FLinearColor SockRim = bActiveLook ? FLinearColor(Border.R, Border.G, Border.B, 0.92f) : FLinearColor(0.32f, 0.38f, 0.44f, 0.88f);
        DrawLine2D(Canvas, SockX, SockY, SockX + SockDim, SockY, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY, SockX + SockDim, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY + SockDim, SockX, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX, SockY + SockDim, SockX, SockY, SockRim, 1.f);

        const FLinearColor IconTint = (bEnabled || bHighlighted)
            ? (bHover ? FLinearColor(1.14f, 1.12f, 1.08f, 1.f) : FLinearColor(1.06f, 1.04f, 1.00f, 1.f))
            : FLinearColor(0.62f, 0.64f, 0.68f, 0.90f);
        FCanvasTileItem IconTile(FVector2D(SockX + 2.f, SockY + 2.f), IconTex->GetResource(), FVector2D(SockDim - 4.f, SockDim - 4.f), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        float RightReserve = 6.f;
        const FString CornerTag = !LockTierTag.IsEmpty() ? LockTierTag : HotkeyBadge;
        if (!CornerTag.IsEmpty())
        {
            const bool bIsLock = !LockTierTag.IsEmpty();
            const float PillScale = 0.64f;
            const float BW = FMath::Clamp(MeasureText(Canvas, CornerTag, PillScale).X + 8.f, 18.f, 40.f);
            DrawCornerPill(CornerTag, X + W - BW - 4.f, Y + 3.f, 15.f,
                bIsLock ? FLinearColor(0.96f, 0.34f, 0.26f, 0.98f) : Strip,
                bIsLock ? FLinearColor(1.0f, 0.72f, 0.62f, 1.f) : FLinearColor(1.0f, 0.90f, 0.48f, 1.f),
                PillScale);
            RightReserve = BW + 10.f;
        }

        const float TextX = SockX + SockDim + 8.f;
        const float TitleAvailW = FMath::Max(24.f, (X + W - RightReserve) - TextX);
        const float SubAvailW = FMath::Max(24.f, (X + W - 8.f) - TextX);
        const float TitleScale = FMath::Clamp(H / 54.f, 0.74f, 0.88f);
        const float SubScale = FMath::Clamp(H / 62.f, 0.66f, 0.78f);
        const FLinearColor TxtCol = (bEnabled || bHighlighted)
            ? FLinearColor(0.97f, 0.96f, 0.92f, 1.f)
            : FLinearColor(0.80f, 0.83f, 0.86f, 0.96f);

        const FString CleanLbl = TruncateToWidth(Canvas, Label, TitleAvailW, TitleScale);
        const FVector2D LblSz = MeasureText(Canvas, CleanLbl, TitleScale);
        if (bHasMetaRow && !SubLabel.IsEmpty() && !bShowPowerCooldown)
        {
            const FString CleanSub = TruncateToWidth(Canvas, SubLabel, SubAvailW, SubScale);
            const FVector2D SubSz = MeasureText(Canvas, CleanSub, SubScale);
            const float LineGap = 2.f;
            const float TotalH = LblSz.Y + LineGap + SubSz.Y;
            const float TopY = Y + FMath::Max(2.f, (H - TotalH) * 0.46f);
            DrawTextStyled(Canvas, CleanLbl, TextX, TopY, TxtCol, TitleScale, false, false);
            DrawTextStyled(Canvas, CleanSub, TextX, TopY + LblSz.Y + LineGap, SubColorResolved, SubScale, false, false);
        }
        else
        {
            DrawTextStyled(Canvas, CleanLbl, TextX, Y + FMath::Max(2.f, (H - LblSz.Y) * 0.46f), TxtCol, TitleScale, false, false);
        }

        if (!bEnabled && !bHighlighted && !bShowPowerCooldown)
        {
            DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, H - 2.f, FLinearColor(0.01f, 0.014f, 0.02f, 0.16f));
        }
        DrawPowerCooldownOverlay(true, SockX + SockDim * 0.5f, SockY + SockDim * 0.5f, X + W - RightReserve);
        DrawReadyPulseOverlay();
        return bHover;
    }

    // =========================================================================
    // MODE 1 & 2 UNIFIED: ICON-TOP AAA COMMAND CARD (H >= 32px — 720p/900p/1080p/1440p/4K)
    // =========================================================================
    if (bHasValidIcon && H >= 32.f)
    {
        const bool bCompactCard = (H < 48.f);
        const float MetaH = bHasMetaRow
            ? (bCompactCard ? FMath::Clamp(H * 0.28f, 11.f, 13.5f) : FMath::Clamp(H * 0.25f, 13.f, 18.f))
            : 0.f;
        const float TitleH = bCompactCard
            ? FMath::Clamp(H * 0.30f, 12.f, 15.f)
            : FMath::Clamp(H * 0.27f, 14.f, 20.f);
        const float IconZoneH = FMath::Max(14.f, H - TitleH - MetaH - (bCompactCard ? 1.5f : 2.5f));
        const float IconDim = bCompactCard
            ? FMath::Min(18.f, FMath::Max(12.f, IconZoneH - 1.f))
            : FMath::Clamp(IconZoneH - 3.f, 18.f, 26.f);
        const float PadSock = bCompactCard ? 2.f : 3.f;
        const float SockDim = IconDim + PadSock;
        const float SockX = X + (W - SockDim) * 0.5f;
        const float SockY = Y + (bCompactCard ? 1.f : 2.f) + FMath::Max(0.f, (IconZoneH - SockDim) * 0.5f);

        // Recessed dark icon socket frame
        DrawRectFill(Canvas, SockX, SockY, SockDim, SockDim, FLinearColor(0.020f, 0.030f, 0.044f, 0.96f));
        const FLinearColor SockRim = bActiveLook ? FLinearColor(Border.R, Border.G, Border.B, 0.84f) : FLinearColor(0.24f, 0.30f, 0.36f, 0.86f);
        DrawLine2D(Canvas, SockX, SockY, SockX + SockDim, SockY, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY, SockX + SockDim, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX + SockDim, SockY + SockDim, SockX, SockY + SockDim, SockRim, 1.f);
        DrawLine2D(Canvas, SockX, SockY + SockDim, SockX, SockY, SockRim, 1.f);

        const FLinearColor IconTint = (bEnabled || bHighlighted)
            ? (bHover ? FLinearColor(1.14f, 1.12f, 1.08f, 1.f) : FLinearColor(1.06f, 1.04f, 1.00f, 1.f))
            : FLinearColor(0.62f, 0.64f, 0.68f, 0.88f);
        const float HalfPad = PadSock * 0.5f;
        FCanvasTileItem IconTile(FVector2D(SockX + HalfPad, SockY + HalfPad), IconTex->GetResource(), FVector2D(IconDim, IconDim), IconTint);
        IconTile.BlendMode = SE_BLEND_Translucent;
        Canvas->DrawItem(IconTile);

        if (!bShowPowerCooldown && CooldownRatio01 > 0.01f)
        {
            DrawRadialCooldown(Canvas, SockX + SockDim * 0.5f, SockY + SockDim * 0.5f, IconDim * 0.50f, CooldownRatio01);
        }

        // Centered Full-Width Title Strip cleanly below icon socket, strictly above metadata row!
        const float TitleY = Y + H - MetaH - TitleH;
        DrawRectFill(Canvas, X + 2.5f, TitleY, W - 3.5f, TitleH, FLinearColor(0.018f, 0.026f, 0.038f, 0.92f));
        const FLinearColor TxtCol = (bEnabled || bHighlighted) ? FLinearColor(0.97f, 0.96f, 0.92f, 1.f) : FLinearColor(0.78f, 0.81f, 0.85f, 0.95f);
        const float TitleScale = bCompactCard
            ? FMath::Clamp(H / 64.f, 0.62f, 0.72f)
            : FMath::Clamp(H / 72.f, 0.66f, 0.78f);
        const FString CleanLbl = TruncateToWidth(Canvas, Label, FMath::Max(16.f, W - 6.f), TitleScale);
        const float LblH = MeasureText(Canvas, CleanLbl, TitleScale).Y;
        DrawTextStyled(Canvas, CleanLbl, X + W * 0.5f + 0.5f, TitleY + FMath::Max(0.f, (TitleH - LblH) * 0.42f), TxtCol, TitleScale, false, true);

        // Reserved Bottom Metadata Row ($Cost left-amber + PowerDelta right-emerald/coral) with zero overlap
        if (bHasMetaRow)
        {
            const float MetaY = Y + H - MetaH;
            DrawRectFill(Canvas, X + 2.5f, MetaY, W - 3.5f, MetaH - 0.5f, FLinearColor(0.014f, 0.020f, 0.030f, 0.95f));
            DrawLine2D(Canvas, X + 3.f, MetaY, X + W - 1.f, MetaY, FLinearColor(0.24f, 0.29f, 0.34f, 0.72f), 0.8f);
            if (!bShowPowerCooldown)
            {
                const float MetaScale = bCompactCard ? FMath::Clamp(H / 72.f, 0.58f, 0.66f) : FMath::Clamp(H / 82.f, 0.62f, 0.72f);
                DrawMetaRow(X + 4.f, MetaY, W - 7.f, MetaH - 0.5f, MetaScale);
            }
        }

        // Light disabled veil (keeps locked card text crisp and readable)
        if (!bEnabled && !bHighlighted && !bShowPowerCooldown)
        {
            DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, H - 2.f, FLinearColor(0.010f, 0.014f, 0.020f, 0.18f));
        }

        // Top-left Lock/Tier tag ([T2]/[T3]) cleanly in corner flanking the centered-top icon
        const float CornerPillH = bCompactCard ? 12.f : 13.5f;
        const float CornerPillScale = bCompactCard ? 0.54f : 0.60f;
        float HotkeyLeftX = X + W - 3.f;
        if (!HotkeyBadge.IsEmpty())
        {
            const float HKScale = bCompactCard ? 0.56f : 0.62f;
            const float HKW = FMath::Clamp(MeasureText(Canvas, HotkeyBadge, HKScale).X + 6.f, 14.f, 28.f);
            HotkeyLeftX = X + W - HKW - 3.5f;
        }

        DrawPowerCooldownOverlay(true, SockX + SockDim * 0.5f, SockY + SockDim * 0.5f, HotkeyLeftX);
        DrawReadyPulseOverlay();

        if (!LockTierTag.IsEmpty())
        {
            DrawCornerPill(LockTierTag, X + 3.5f, Y + 1.5f, CornerPillH, FLinearColor(0.96f, 0.34f, 0.26f, 0.98f), FLinearColor(1.0f, 0.70f, 0.60f, 1.f), CornerPillScale);
        }

        // Top-right Hotkey Tag pill flanking the centered-top icon
        if (!HotkeyBadge.IsEmpty())
        {
            const float HKScale = bCompactCard ? 0.56f : 0.62f;
            const float HKW = FMath::Clamp(MeasureText(Canvas, HotkeyBadge, HKScale).X + 6.f, 14.f, 28.f);
            DrawCornerPill(HotkeyBadge, X + W - HKW - 2.f, Y + 1.5f, CornerPillH, Strip, FLinearColor(1.0f, 0.90f, 0.48f, 1.f), HKScale);
        }
        return bHover;
    }

    // =========================================================================
    // MODE 3: MINI-ICON PILL / COMPACT BUTTON (H < 32px with IconTex)
    // =========================================================================
    if (bHasValidIcon && W >= 26.f)
    {
        if (!bShowPowerCooldown && CooldownRatio01 > 0.01f)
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
        DrawPowerCooldownOverlay(true, X + W * 0.5f, Y + H * 0.46f, X + W - 3.f);
        DrawReadyPulseOverlay();
        return bHover;
    }

    // =========================================================================
    // MODE 4: TEXT-ONLY TACTICAL BUTTON (menus, mini controls, modal tabs)
    // =========================================================================
    if (!bShowPowerCooldown && CooldownRatio01 > 0.01f)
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
    const bool bCenterCompact = (!bHasMetaRow && CornerTag.IsEmpty() && W <= 56.f);
    const float AvailMainW = FMath::Max(bCenterCompact ? 10.f : 14.f, W - (bCenterCompact ? 6.f : 12.f) - TopRightReserve);
    const float MainScale = FMath::Clamp(H >= 40.f ? 0.72f : (H / 46.f), 0.52f, 0.74f);
    const FString CleanLbl = TruncateToWidth(Canvas, Label, AvailMainW, MainScale);
    const float LblH = static_cast<float>(MeasureText(Canvas, CleanLbl, MainScale).Y);

    if (bHasMetaRow)
    {
        DrawTextStyled(Canvas, CleanLbl, X + 7.f, Y + 4.f, TxtCol, MainScale, false, false);
        if (!bShowPowerCooldown)
        {
            DrawMetaRow(X + 7.f, Y + H - 15.f, FMath::Max(16.f, W - 12.f), 13.f, (W < 120.f) ? 0.56f : 0.64f);
        }
    }
    else if (bCenterCompact)
    {
        DrawTextStyled(Canvas, CleanLbl, X + W * 0.5f, Y + FMath::Max(1.f, (H - LblH) * 0.46f), TxtCol, MainScale, false, true);
    }
    else
    {
        DrawTextStyled(Canvas, CleanLbl, X + 7.f, Y + FMath::Max(1.f, (H - LblH) * 0.46f), TxtCol, MainScale, false, false);
    }
    DrawPowerCooldownOverlay(true, X + W * 0.5f, Y + H * 0.54f, X + W - TopRightReserve - 3.f);
    DrawReadyPulseOverlay();
    return bHover;
}

bool FWW3TacticalHUDHelper::DrawControlGroupPill(UCanvas* Canvas, int32 GroupNumber, int32 LiveCount,
                                                 float X, float Y, float W, float H,
                                                 const FVector2D& MousePos, bool bSelected,
                                                 UTexture2D* ClassIconTex, const FString& FallbackGlyph)
{
    if (!Canvas || W <= 12.f || H <= 10.f) return false;
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);
    const bool bLit = bSelected || bHover;
    const float Chamfer = FMath::Clamp(H * 0.22f, 3.f, 6.f);

    // Chamfered dark gunmetal plate with warm brass lift when group is active
    const FLinearColor Bg = bSelected
        ? FLinearColor(0.18f, 0.145f, 0.055f, 0.96f)
        : (bHover ? FLinearColor(0.105f, 0.135f, 0.175f, 0.95f) : FLinearColor(0.036f, 0.050f, 0.068f, 0.92f));
    const FLinearColor RimCol = bSelected
        ? FLinearColor(0.98f, 0.84f, 0.30f, 0.98f)
        : (bHover ? FLinearColor(0.94f, 0.80f, 0.36f, 0.94f) : FLinearColor(0.32f, 0.39f, 0.46f, 0.86f));
    const FLinearColor BrassCol(0.98f, 0.84f, 0.32f, 1.f);

    DrawRectFill(Canvas, X + 1.f, Y + 2.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.36f));
    DrawRectFill(Canvas, X, Y, W, H, Bg);
    DrawRectFill(Canvas, X + 1.f, Y + 1.f, W - 2.f, FMath::Max(2.f, H * 0.28f), FLinearColor(1.f, 1.f, 1.f, bLit ? 0.09f : 0.035f));

    // Chamfered Zero Hour border (top-right and bottom-left angled corners)
    const float BorderT = bSelected ? 1.5f : 1.0f;
    DrawLine2D(Canvas, X, Y, X + W - Chamfer, Y, RimCol, BorderT);
    DrawLine2D(Canvas, X + W - Chamfer, Y, X + W, Y + Chamfer, bLit ? BrassCol : RimCol, BorderT + 0.2f);
    DrawLine2D(Canvas, X + W, Y + Chamfer, X + W, Y + H, RimCol, BorderT);
    DrawLine2D(Canvas, X + W, Y + H, X + Chamfer, Y + H, RimCol, BorderT);
    DrawLine2D(Canvas, X + Chamfer, Y + H, X, Y + H - Chamfer, RimCol, BorderT);
    DrawLine2D(Canvas, X, Y + H - Chamfer, X, Y, RimCol, BorderT);

    // Left brass rail & top highlight bar when selected
    DrawRectFill(Canvas, X, Y, bSelected ? 3.f : 2.f, FMath::Max(4.f, H - Chamfer * 0.6f), bLit ? BrassCol : FLinearColor(0.68f, 0.58f, 0.28f, 0.88f));
    if (bSelected)
    {
        DrawRectFill(Canvas, X, Y, W - Chamfer, 2.f, BrassCol);
    }

    // Inner layout: [KeyBadge] + [Optional Small Icon] + [Squad Count]
    const float TextScale = FMath::Clamp(H / 34.f, 0.48f, 0.72f);
    const FString KeyStr = FString::Printf(TEXT("%d"), GroupNumber);
    const FVector2D KeySz = MeasureText(Canvas, KeyStr, TextScale);
    const float KeyBoxW = FMath::Clamp(KeySz.X + 6.f, 12.f, 22.f);
    const float KeyBoxH = FMath::Max(10.f, H - 6.f);
    const float KeyBoxX = X + 4.f;
    const float KeyBoxY = Y + (H - KeyBoxH) * 0.5f;

    DrawRectFill(Canvas, KeyBoxX, KeyBoxY, KeyBoxW, KeyBoxH,
        bSelected ? FLinearColor(0.96f, 0.80f, 0.24f, 0.96f) : FLinearColor(0.02f, 0.028f, 0.04f, 0.95f));
    DrawLine2D(Canvas, KeyBoxX, KeyBoxY, KeyBoxX + KeyBoxW, KeyBoxY, BrassCol, 1.f);
    DrawTextStyled(Canvas, KeyStr, KeyBoxX + KeyBoxW * 0.5f, KeyBoxY + FMath::Max(0.f, (KeyBoxH - KeySz.Y) * 0.40f),
        bSelected ? FLinearColor(0.04f, 0.04f, 0.03f, 1.f) : BrassCol, TextScale, false, true);

    float CurX = KeyBoxX + KeyBoxW + 3.f;
    const FString CountStr = FString::Printf(TEXT("%d"), FMath::Max(0, LiveCount));
    const FVector2D CntSz = MeasureText(Canvas, CountStr, TextScale);
    const float RightLimit = X + W - 4.f;
    const float AvailForIcon = RightLimit - CurX - CntSz.X - 3.f;
    const float IconDim = FMath::Clamp(H - 8.f, 10.f, 18.f);

    if (AvailForIcon >= IconDim)
    {
        const float IconY = Y + (H - IconDim) * 0.5f;
        if (IsValid(ClassIconTex) && ClassIconTex->GetResource())
        {
            FCanvasTileItem IcTile(FVector2D(CurX, IconY), ClassIconTex->GetResource(), FVector2D(IconDim, IconDim),
                bSelected ? FLinearColor(1.f, 0.98f, 0.90f, 1.f) : FLinearColor(0.86f, 0.92f, 0.94f, 0.96f));
            IcTile.BlendMode = SE_BLEND_Translucent;
            Canvas->DrawItem(IcTile);
        }
        else if (!FallbackGlyph.IsEmpty())
        {
            DrawTextStyled(Canvas, FallbackGlyph.Left(1).ToUpper(), CurX + IconDim * 0.5f, IconY - 0.5f,
                FLinearColor(0.68f, 0.86f, 0.94f, 0.95f), FMath::Clamp(TextScale * 0.92f, 0.44f, 0.68f), false, true);
        }
        CurX += IconDim + 2.5f;
    }

    const float CntX = FMath::Max(CurX, RightLimit - CntSz.X);
    const FLinearColor CntCol = bSelected ? FLinearColor(1.0f, 0.95f, 0.70f, 1.f) : FLinearColor(0.94f, 0.96f, 0.94f, 0.98f);
    DrawTextStyled(Canvas, CountStr, CntX, Y + FMath::Max(0.5f, (H - CntSz.Y) * 0.44f), CntCol, TextScale, false, false);
    return bHover;
}

bool FWW3TacticalHUDHelper::DrawKillfeedRow(UCanvas* Canvas, float X, float Y, float W, float H,
                                            const FString& TagText, const FString& HeadlineText,
                                            const FLinearColor& LeftTickColor, const FLinearColor& RightTickColor,
                                            float Alpha01, const FVector2D& MousePos, bool bUrgent)
{
    if (!Canvas || W <= 30.f || H <= 10.f || Alpha01 <= 0.01f) return false;
    const float A = FMath::Clamp(Alpha01, 0.f, 1.f);
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);

    // Sleek CoD Modern Warfare translucent gunmetal plate
    const FLinearColor Bg = bUrgent
        ? FLinearColor(0.16f, 0.04f, 0.035f, (bHover ? 0.94f : 0.86f) * A)
        : FLinearColor(0.028f, 0.040f, 0.056f, (bHover ? 0.92f : 0.82f) * A);
    DrawRectFill(Canvas, X + 1.f, Y + 1.5f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.30f * A));
    DrawRectFill(Canvas, X, Y, W, H, Bg);
    DrawRectFill(Canvas, X + 3.f, Y + 1.f, W - 6.f, FMath::Max(1.5f, H * 0.25f), FLinearColor(1.f, 1.f, 1.f, 0.035f * A));

    // Left & right faction color ticks + subtle steel top/bottom hairlines
    const FLinearColor LTick(LeftTickColor.R, LeftTickColor.G, LeftTickColor.B, 0.96f * A);
    const FLinearColor RTick(RightTickColor.R, RightTickColor.G, RightTickColor.B, 0.92f * A);
    DrawRectFill(Canvas, X, Y, 3.f, H, LTick);
    DrawRectFill(Canvas, X + W - 2.5f, Y, 2.5f, H, RTick);

    const FLinearColor BorderCol = bHover
        ? FLinearColor(0.95f, 0.82f, 0.38f, 0.85f * A)
        : (bUrgent ? FLinearColor(0.98f, 0.34f, 0.20f, 0.72f * A) : FLinearColor(0.24f, 0.31f, 0.38f, 0.62f * A));
    DrawLine2D(Canvas, X, Y, X + W, Y, BorderCol, 1.f);
    DrawLine2D(Canvas, X, Y + H, X + W, Y + H, BorderCol, 0.9f);

    const float TextScale = FMath::Clamp(H / 33.f, 0.48f, 0.74f);
    float CurX = X + 6.5f;

    if (!TagText.IsEmpty())
    {
        const FVector2D TagSz = MeasureText(Canvas, TagText, TextScale);
        const float PillW = FMath::Clamp(TagSz.X + 7.f, 20.f, W * 0.34f);
        const float PillH = FMath::Max(10.f, H - 6.f);
        const float PillY = Y + (H - PillH) * 0.5f;
        DrawRectFill(Canvas, CurX, PillY, PillW, PillH, FLinearColor(LeftTickColor.R * 0.22f, LeftTickColor.G * 0.22f, LeftTickColor.B * 0.22f, 0.92f * A));
        DrawLine2D(Canvas, CurX, PillY, CurX + PillW, PillY, LTick, 1.f);
        DrawTextStyled(Canvas, TagText, CurX + PillW * 0.5f, PillY + FMath::Max(0.f, (PillH - TagSz.Y) * 0.40f),
            FLinearColor(FMath::Clamp(LeftTickColor.R * 0.45f + 0.55f, 0.f, 1.f),
                         FMath::Clamp(LeftTickColor.G * 0.45f + 0.55f, 0.f, 1.f),
                         FMath::Clamp(LeftTickColor.B * 0.45f + 0.55f, 0.f, 1.f), A),
            TextScale, false, true);
        CurX += PillW + 6.f;
    }

    const float AvailW = FMath::Max(24.f, (X + W - 7.f) - CurX);
    const FString CleanHead = TruncateToWidth(Canvas, HeadlineText, AvailW, TextScale);
    const float HeadH = MeasureText(Canvas, CleanHead, TextScale).Y;
    const FLinearColor HeadCol = bUrgent
        ? FLinearColor(1.0f, 0.88f, 0.54f, A)
        : FLinearColor(0.93f, 0.95f, 0.92f, 0.96f * A);
    DrawTextStyled(Canvas, CleanHead, CurX, Y + FMath::Max(0.5f, (H - HeadH) * 0.45f), HeadCol, TextScale, false, false);
    return bHover;
}

bool FWW3TacticalHUDHelper::DrawIncomingMissileBanner(UCanvas* Canvas, float X, float Y, float W, float H,
                                                      const FString& BannerText, float Pulse01, int32 ThreatCount,
                                                      const FVector2D& MousePos)
{
    if (!Canvas || W <= 60.f || H <= 14.f) return false;
    const float P = FMath::Clamp(Pulse01, 0.f, 1.f);
    const bool bHover = (MousePos.X >= X && MousePos.X <= X + W && MousePos.Y >= Y && MousePos.Y <= Y + H);

    // Sleek CoH dark gunmetal (#140A0A @ 94%) + vivid crimson 2px border + bold bright white-gold text
    const FLinearColor DarkBase = FLinearColor::FromSRGBColor(FColor(0x14, 0x0A, 0x0A, 255));
    const FLinearColor DarkPeak = FLinearColor::FromSRGBColor(FColor(0x24, 0x0C, 0x0C, 255));
    FLinearColor Bg(
        FMath::Lerp(DarkBase.R, DarkPeak.R, P),
        FMath::Lerp(DarkBase.G, DarkPeak.G, P),
        FMath::Lerp(DarkBase.B, DarkPeak.B, P),
        bHover ? 0.98f : 0.94f);
    const FLinearColor CrimsonBase = FLinearColor::FromSRGBColor(FColor(0xE0, 0x24, 0x20, 255));
    const FLinearColor CrimsonBright = FLinearColor::FromSRGBColor(FColor(0xFF, 0x44, 0x36, 255));
    const FLinearColor BorderCol(
        FMath::Lerp(CrimsonBase.R, CrimsonBright.R, P),
        FMath::Lerp(CrimsonBase.G, CrimsonBright.G, P),
        FMath::Lerp(CrimsonBase.B, CrimsonBright.B, P),
        1.0f);
    const FLinearColor GoldCol = FLinearColor::FromSRGBColor(FColor(0xFF, 0xDF, 0x6E, 255));

    DrawRectFill(Canvas, X + 2.f, Y + 3.f, W, H, FLinearColor(0.f, 0.f, 0.f, 0.62f));
    DrawRectFill(Canvas, X, Y, W, H, Bg);
    // Subtle dark crimson metallic top highlight + vivid 2px crimson perimeter & side warning bars
    DrawRectFill(Canvas, X + 2.f, Y + 2.f, W - 4.f, FMath::Max(2.f, H * 0.26f), FLinearColor(0.85f, 0.14f, 0.12f, 0.06f + 0.06f * P));
    DrawRectFill(Canvas, X, Y, 4.f, H, BorderCol);
    DrawRectFill(Canvas, X + W - 4.f, Y, 4.f, H, BorderCol);
    DrawRectFill(Canvas, X, Y, W, 2.f, BorderCol);
    DrawRectFill(Canvas, X, Y + H - 2.f, W, 2.f, BorderCol);

    // Crisp gold hazard corner brackets
    const float Brk = FMath::Clamp(H * 0.30f, 6.f, 11.f);
    DrawLine2D(Canvas, X, Y, X + Brk, Y, GoldCol, 2.0f);
    DrawLine2D(Canvas, X, Y, X, Y + Brk, GoldCol, 2.0f);
    DrawLine2D(Canvas, X + W, Y, X + W - Brk, Y, GoldCol, 2.0f);
    DrawLine2D(Canvas, X + W, Y, X + W, Y + Brk, GoldCol, 2.0f);
    DrawLine2D(Canvas, X, Y + H, X + Brk, Y + H, GoldCol, 2.0f);
    DrawLine2D(Canvas, X, Y + H, X, Y + H - Brk, GoldCol, 2.0f);
    DrawLine2D(Canvas, X + W, Y + H, X + W - Brk, Y + H, GoldCol, 2.0f);
    DrawLine2D(Canvas, X + W, Y + H, X + W, Y + H - Brk, GoldCol, 2.0f);

    // Optional compact threat count badge on right edge when multiple missiles are inbound
    float RightReserve = 12.f;
    const float FontScale = FMath::Clamp(H / 30.f, 0.64f, 1.02f);
    if (ThreatCount > 1)
    {
        const FString CntTxt = FString::Printf(TEXT("x%d"), ThreatCount);
        const float BadgeScale = FMath::Clamp(FontScale * 0.90f, 0.58f, 0.90f);
        const FVector2D CntSz = MeasureText(Canvas, CntTxt, BadgeScale);
        const float BW = CntSz.X + 10.f;
        const float BH = FMath::Max(14.f, H - 8.f);
        const float BX = X + W - BW - 8.f;
        const float BY = Y + (H - BH) * 0.5f;
        DrawRectFill(Canvas, BX, BY, BW, BH, FLinearColor(0.02f, 0.01f, 0.01f, 0.96f));
        DrawLine2D(Canvas, BX, BY, BX + BW, BY, GoldCol, 1.2f);
        DrawLine2D(Canvas, BX, BY + BH, BX + BW, BY + BH, GoldCol, 1.2f);
        DrawTextStyled(Canvas, CntTxt, BX + BW * 0.5f, BY + FMath::Max(0.f, (BH - CntSz.Y) * 0.42f), GoldCol, BadgeScale, false, true);
        RightReserve = BW + 16.f;
    }

    const float AvailW = FMath::Max(60.f, W - RightReserve - 12.f);
    const FString CleanText = TruncateToWidth(Canvas, BannerText.ToUpper(), AvailW, FontScale);
    const float TxtH = MeasureText(Canvas, CleanText, FontScale).Y;
    const FLinearColor WhiteGoldBase = FLinearColor::FromSRGBColor(FColor(0xFF, 0xF0, 0xBE, 255));
    const FLinearColor WhiteGoldPeak = FLinearColor::FromSRGBColor(FColor(0xFF, 0xFA, 0xE6, 255));
    const FLinearColor TxtCol(
        FMath::Lerp(WhiteGoldBase.R, WhiteGoldPeak.R, P),
        FMath::Lerp(WhiteGoldBase.G, WhiteGoldPeak.G, P),
        FMath::Lerp(WhiteGoldBase.B, WhiteGoldPeak.B, P),
        1.0f);
    const float CenterX = X + (W - (RightReserve - 12.f)) * 0.5f;
    DrawTextStyled(Canvas, CleanText, CenterX, Y + FMath::Max(1.f, (H - TxtH) * 0.45f), TxtCol, FontScale, false, true);
    return bHover;
}

void FWW3TacticalHUDHelper::DrawPerimeterThreatChevron(UCanvas* Canvas, const FVector2D& EdgePos, const FVector2D& Dir2D,
                                                       const FString& TagText, const FLinearColor& ThreatColor,
                                                       float Pulse01, float HudScale, bool bUrgentDoubleChevron)
{
    if (!Canvas) return;

    const FVector2D D = Dir2D.IsNearlyZero(1e-4f) ? FVector2D(0.f, -1.f) : Dir2D.GetSafeNormal();
    const FVector2D Perp(-D.Y, D.X);
    const float S = FMath::Clamp(HudScale, 0.72f, 1.45f);
    const float P = FMath::Clamp(Pulse01, 0.f, 1.f);

    // 1. Sleek pulsing directional chevron bracket rotated smoothly along Dir2D
    const float Breath = FMath::Lerp(0.f, 2.4f * S, P);
    const FVector2D Tip = EdgePos + D * (6.5f * S + Breath);
    const float WingBack = 9.5f * S;
    const float WingHalf = 7.8f * S;
    const FVector2D WingL = Tip - D * WingBack + Perp * WingHalf;
    const FVector2D WingR = Tip - D * WingBack - Perp * WingHalf;

    const FLinearColor ShadowCol(0.014f, 0.020f, 0.030f, 0.88f);
    const FLinearColor HaloCol(ThreatColor.R, ThreatColor.G, ThreatColor.B, FMath::Lerp(0.24f, 0.54f, P));
    const FLinearColor CoreCol(
        FMath::Clamp(FMath::Lerp(ThreatColor.R, 1.0f, 0.30f * P), 0.f, 1.f),
        FMath::Clamp(FMath::Lerp(ThreatColor.G, 0.96f, 0.24f * P), 0.f, 1.f),
        FMath::Clamp(FMath::Lerp(ThreatColor.B, 0.86f, 0.18f * P), 0.f, 1.f),
        0.98f);

    const float MainThick = FMath::Clamp(2.1f * S, 1.7f, 3.2f);
    DrawLine2D(Canvas, WingL.X, WingL.Y, Tip.X, Tip.Y, ShadowCol, MainThick + 2.4f);
    DrawLine2D(Canvas, WingR.X, WingR.Y, Tip.X, Tip.Y, ShadowCol, MainThick + 2.4f);
    DrawLine2D(Canvas, WingL.X, WingL.Y, Tip.X, Tip.Y, HaloCol, MainThick + 1.6f);
    DrawLine2D(Canvas, WingR.X, WingR.Y, Tip.X, Tip.Y, HaloCol, MainThick + 1.6f);
    DrawLine2D(Canvas, WingL.X, WingL.Y, Tip.X, Tip.Y, CoreCol, MainThick);
    DrawLine2D(Canvas, WingR.X, WingR.Y, Tip.X, Tip.Y, CoreCol, MainThick);

    // Crisp luminous apex pip
    const float PipR = FMath::Clamp(1.3f * S, 1.1f, 2.2f);
    DrawRectFill(Canvas, Tip.X - PipR, Tip.Y - PipR, PipR * 2.f, PipR * 2.f, FLinearColor(1.f, 0.96f, 0.82f, 0.98f));

    // 2. Urgent secondary nested chevron bracket for incoming missiles (Zero Hour / MW priority threat)
    if (bUrgentDoubleChevron)
    {
        const FVector2D Tip2 = EdgePos + D * (1.0f * S + Breath * 0.65f);
        const float WingBack2 = 6.8f * S;
        const float WingHalf2 = 5.4f * S;
        const FVector2D Wing2L = Tip2 - D * WingBack2 + Perp * WingHalf2;
        const FVector2D Wing2R = Tip2 - D * WingBack2 - Perp * WingHalf2;
        const FLinearColor InnerCol(1.0f, FMath::Lerp(0.62f, 0.88f, P), 0.24f, FMath::Lerp(0.55f, 0.96f, P));
        const float InnerThick = FMath::Clamp(1.55f * S, 1.25f, 2.4f);

        DrawLine2D(Canvas, Wing2L.X, Wing2L.Y, Tip2.X, Tip2.Y, ShadowCol, InnerThick + 1.8f);
        DrawLine2D(Canvas, Wing2R.X, Wing2R.Y, Tip2.X, Tip2.Y, ShadowCol, InnerThick + 1.8f);
        DrawLine2D(Canvas, Wing2L.X, Wing2L.Y, Tip2.X, Tip2.Y, InnerCol, InnerThick);
        DrawLine2D(Canvas, Wing2R.X, Wing2R.Y, Tip2.X, Tip2.Y, InnerCol, InnerThick);
    }

    // 3. Compact dark-slate threat tag pill positioned strictly INWARD (-D) from EdgePos so it never clips viewport edges
    if (!TagText.IsEmpty())
    {
        const float TagScale = FMath::Clamp(0.50f * S, 0.42f, 0.72f);
        const FVector2D TxtSz = MeasureText(Canvas, TagText, TagScale);
        const float IconSlotW = FMath::RoundToFloat(7.5f * S);
        const float PillW = FMath::Clamp(FMath::CeilToFloat(IconSlotW + TxtSz.X + 7.5f * S), 28.f * S, 54.f * S);
        const float PillH = FMath::Clamp(FMath::RoundToFloat(13.5f * S), 11.f, 20.f);

        // Exact rectangle support distance along -D so the pill always clears the chevron wings cleanly
        const float InwardDist = FMath::Abs(D.X) * (PillW * 0.5f + 5.5f * S) + FMath::Abs(D.Y) * (PillH * 0.5f + 5.5f * S);
        const FVector2D PillCenter = EdgePos - D * InwardDist;
        const float PX = FMath::Clamp(PillCenter.X - PillW * 0.5f, 4.f, FMath::Max(4.f, Canvas->ClipX - PillW - 4.f));
        const float PY = FMath::Clamp(PillCenter.Y - PillH * 0.5f, 4.f, FMath::Max(4.f, Canvas->ClipY - PillH - 4.f));

        const FLinearColor PillBg = bUrgentDoubleChevron
            ? FLinearColor(FMath::Lerp(0.14f, 0.24f, P), 0.026f, 0.026f, 0.93f)
            : FLinearColor(0.032f, 0.042f, 0.058f, 0.92f);
        const FLinearColor PillRim(ThreatColor.R, ThreatColor.G, ThreatColor.B, FMath::Lerp(0.76f, 1.0f, P));

        DrawRectFill(Canvas, PX + 1.f, PY + 1.f, PillW, PillH, FLinearColor(0.f, 0.f, 0.f, 0.46f));
        DrawRectFill(Canvas, PX, PY, PillW, PillH, PillBg);
        DrawRectFill(Canvas, PX + 1.f, PY + 1.f, FMath::Max(1.f, PillW - 2.f), FMath::Max(1.5f, PillH * 0.34f),
            FLinearColor(1.f, 1.f, 1.f, 0.055f + 0.045f * P));
        DrawRectFill(Canvas, PX, PY, 2.f, PillH, PillRim);
        DrawLine2D(Canvas, PX, PY, PX + PillW, PY, PillRim, 1.0f);
        DrawLine2D(Canvas, PX + PillW, PY, PX + PillW, PY + PillH, PillRim, 0.9f);
        DrawLine2D(Canvas, PX + PillW, PY + PillH, PX, PY + PillH, FLinearColor(PillRim.R * 0.7f, PillRim.G * 0.7f, PillRim.B * 0.7f, 0.85f), 0.9f);

        // Micro vector threat icon (warhead diamond for urgent/missile, delta wing for aircraft/alert)
        const float IconCX = PX + 2.5f + IconSlotW * 0.5f;
        const float IconCY = PY + PillH * 0.5f;
        const float IR = FMath::Clamp(2.5f * S, 2.0f, 3.8f);
        if (bUrgentDoubleChevron)
        {
            DrawLine2D(Canvas, IconCX, IconCY - IR, IconCX + IR, IconCY, CoreCol, 1.2f);
            DrawLine2D(Canvas, IconCX + IR, IconCY, IconCX, IconCY + IR, CoreCol, 1.2f);
            DrawLine2D(Canvas, IconCX, IconCY + IR, IconCX - IR, IconCY, CoreCol, 1.2f);
            DrawLine2D(Canvas, IconCX - IR, IconCY, IconCX, IconCY - IR, CoreCol, 1.2f);
            DrawRectFill(Canvas, IconCX - 0.8f, IconCY - 0.8f, 1.6f, 1.6f, FLinearColor(1.f, 0.92f, 0.62f, 1.f));
        }
        else
        {
            DrawLine2D(Canvas, IconCX - IR, IconCY + IR * 0.7f, IconCX, IconCY - IR, CoreCol, 1.25f);
            DrawLine2D(Canvas, IconCX, IconCY - IR, IconCX + IR, IconCY + IR * 0.7f, CoreCol, 1.25f);
            DrawLine2D(Canvas, IconCX - IR * 0.6f, IconCY + IR * 0.5f, IconCX + IR * 0.6f, IconCY + IR * 0.5f, CoreCol, 1.0f);
        }

        const float TxtX = PX + 3.f + IconSlotW + 1.f;
        const float TxtY = PY + FMath::Max(0.f, (PillH - TxtSz.Y) * 0.42f);
        DrawTextStyled(Canvas, TagText, TxtX, TxtY, CoreCol, TagScale, false, false);
    }
}

void FWW3TacticalHUDHelper::DrawProductionQueueOverlay(UCanvas* Canvas, float X, float Y, float W, float H,
                                                       int32 QueuedCount, float Progress01, bool bActivelyTraining,
                                                       float HudScale)
{
    if (!Canvas || W <= 10.f || H <= 10.f || QueuedCount <= 0) return;

    const float Prog = FMath::Clamp(Progress01, 0.f, 1.f);
    const float Pulse01 = 0.5f + 0.5f * FMath::Sin(static_cast<float>(FPlatformTime::Seconds()) * 4.5f);
    const FLinearColor CyanEmerald(0.14f, 0.94f, 0.78f, 0.98f);
    const FLinearColor CyanSpecular(0.76f, 1.0f, 0.95f, 0.72f);
    const FLinearColor BrassBorder(0.96f, 0.80f, 0.28f, 0.98f);
    const FLinearColor BrassDeep(0.68f, 0.52f, 0.14f, 0.92f);
    const FLinearColor GoldText(1.0f, 0.91f, 0.46f, 1.0f);

    // 1. Subtle illuminated cyan-emerald inner rim when this unit is actively training right now
    if (bActivelyTraining)
    {
        const FLinearColor ActiveRim(0.18f, 0.96f, 0.82f, FMath::Lerp(0.42f, 0.88f, Pulse01));
        DrawLine2D(Canvas, X + 1.f, Y + 1.f, X + W - 1.f, Y + 1.f, ActiveRim, 1.25f);
        DrawLine2D(Canvas, X + 1.f, Y + 1.f, X + 1.f, Y + H - 1.f, ActiveRim, 1.15f);
        DrawLine2D(Canvas, X + W - 1.f, Y + 1.f, X + W - 1.f, Y + H - 1.f, ActiveRim, 1.15f);
    }

    // 2. Illuminated Bottom Progress Fill Strip strictly inside [X+2.5 .. X+W-1.5] x [Y+H-BarH-0.5 .. Y+H-0.5]
    const float BarX = X + 2.5f;
    const float BarW = FMath::Max(4.f, W - 4.f);
    if (bActivelyTraining)
    {
        const float BarH = FMath::Clamp(FMath::RoundToFloat(H * 0.085f), 3.0f, 5.0f);
        const float BarY = Y + H - BarH - 0.5f;

        // Subtle luminous cyan-emerald underglow bleeding 2.5px upward inside the bottom edge
        DrawRectFill(Canvas, BarX, FMath::Max(Y + 2.f, BarY - 2.5f), BarW * Prog, 2.5f,
            FLinearColor(0.14f, 0.94f, 0.78f, FMath::Lerp(0.10f, 0.22f, Pulse01)));

        // Dark recessed progress track + top hairline
        DrawRectFill(Canvas, BarX, BarY, BarW, BarH, FLinearColor(0.016f, 0.026f, 0.038f, 0.96f));
        DrawLine2D(Canvas, BarX, BarY, BarX + BarW, BarY, FLinearColor(0.16f, 0.44f, 0.46f, 0.82f), 0.8f);

        if (Prog > 0.002f)
        {
            const float FillW = FMath::Clamp(BarW * Prog, 2.f, BarW);
            DrawRectFill(Canvas, BarX, BarY, FillW, BarH, CyanEmerald);
            DrawRectFill(Canvas, BarX, BarY, FillW, FMath::Max(1.f, BarH * 0.40f), CyanSpecular);
            // Luminous leading-edge tip
            const float TipW = FMath::Min(2.5f, FillW);
            DrawRectFill(Canvas, BarX + FillW - TipW, BarY, TipW, BarH, FLinearColor(0.92f, 1.0f, 0.98f, 1.0f));
        }
    }
    else
    {
        // Waiting in queue behind another unit: slim 2px warm brass-amber bottom indicator rail
        DrawRectFill(Canvas, BarX, Y + H - 2.5f, BarW, 2.f, FLinearColor(0.94f, 0.76f, 0.26f, 0.52f));
    }

    // 3. Top-right Gold Queued-Count Badge Pip (x1, x2, x3...) strictly inside [X, X+W] x [Y, Y+H]
    static const FString CachedQueueLabels[16] = {
        TEXT("x1"),  TEXT("x2"),  TEXT("x3"),  TEXT("x4"),
        TEXT("x5"),  TEXT("x6"),  TEXT("x7"),  TEXT("x8"),
        TEXT("x9"),  TEXT("x10"), TEXT("x11"), TEXT("x12"),
        TEXT("x13"), TEXT("x14"), TEXT("x15"), TEXT("x16")
    };
    const FString OverflowLabel = (QueuedCount > 16) ? FString::Printf(TEXT("x%d"), QueuedCount) : FString();
    const FString& CountLabel = (QueuedCount <= 16) ? CachedQueueLabels[QueuedCount - 1] : OverflowLabel;

    const float S = FMath::Clamp(HudScale, 0.72f, 1.48f);
    const bool bCompact = (H < 48.f);
    const float TextScale = bCompact
        ? FMath::Clamp(H / 98.f, 0.42f, 0.50f)
        : FMath::Clamp(0.48f * S, 0.46f, 0.66f);
    const FVector2D TxtSz = MeasureText(Canvas, CountLabel, TextScale);
    const float PipH = bCompact
        ? FMath::Clamp(FMath::RoundToFloat(H * 0.25f), 10.f, 12.f)
        : FMath::Clamp(FMath::RoundToFloat(H * 0.23f), 11.5f, 16.5f);
    const float PipW = FMath::Clamp(FMath::CeilToFloat(TxtSz.X + (bCompact ? 6.f : 8.f)), bCompact ? 15.f : 18.f, FMath::Max(15.f, W * 0.44f));
    const float PipX = X + W - PipW - 2.f;
    const float PipY = Y + 2.f;

    // Dark slate badge + subtle warm gold sheen + 2px left brass accent bar + crisp warm brass border
    DrawRectFill(Canvas, PipX + 1.f, PipY + 1.f, PipW, PipH, FLinearColor(0.f, 0.f, 0.f, 0.48f));
    DrawRectFill(Canvas, PipX, PipY, PipW, PipH, FLinearColor(0.032f, 0.044f, 0.062f, 0.96f));
    DrawRectFill(Canvas, PipX + 1.f, PipY + 1.f, FMath::Max(1.f, PipW - 2.f), FMath::Max(1.5f, PipH * 0.36f),
        FLinearColor(1.0f, 0.88f, 0.38f, bActivelyTraining ? 0.20f : 0.11f));
    DrawRectFill(Canvas, PipX, PipY, 2.f, PipH, BrassBorder);
    DrawLine2D(Canvas, PipX, PipY, PipX + PipW, PipY, BrassBorder, 1.1f);
    DrawLine2D(Canvas, PipX + PipW, PipY, PipX + PipW, PipY + PipH, BrassBorder, 0.95f);
    DrawLine2D(Canvas, PipX + PipW, PipY + PipH, PipX, PipY + PipH, BrassDeep, 0.95f);
    DrawLine2D(Canvas, PipX, PipY + PipH, PipX, PipY, BrassBorder, 0.95f);

    DrawTextStyled(Canvas, CountLabel, PipX + PipW * 0.5f + 0.5f, PipY + FMath::Max(0.f, (PipH - TxtSz.Y) * 0.40f),
        GoldText, TextScale, false, true);
}

void FWW3TacticalHUDHelper::DrawTacticalScoreboard(UCanvas* Canvas, const FWW3TacticalScoreboardData& Data, float HudScale)
{
    if (!Canvas) return;

    const float S = FMath::Clamp(HudScale, 0.72f, 1.45f);
    const float IdealW = FMath::RoundToFloat(690.f * S);
    const float IdealH = FMath::RoundToFloat(344.f * S);
    const float BoardW = FMath::Clamp(IdealW, FMath::Min(580.f, Canvas->ClipX - 24.f), FMath::Max(320.f, Canvas->ClipX - 24.f));
    const float BoardH = FMath::Clamp(IdealH, FMath::Min(304.f, Canvas->ClipY - 24.f), FMath::Max(220.f, Canvas->ClipY - 24.f));
    const float BX = FMath::RoundToFloat((Canvas->ClipX - BoardW) * 0.5f);
    const float BY = FMath::Clamp(FMath::RoundToFloat((Canvas->ClipY - BoardH) * 0.46f), 12.f, FMath::Max(12.f, Canvas->ClipY - BoardH - 12.f));
    const float SB = FMath::Clamp(BoardH / 344.f, 0.80f, 1.48f);

    const FLinearColor BrassCol(0.98f, 0.84f, 0.34f, 1.f);
    const FLinearColor SlateBorder(0.46f, 0.52f, 0.58f, 0.95f);

    // Subtle dark tactical backdrop scrim (translucent so live battlefield stays readable underneath)
    DrawRectFill(Canvas, 0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.008f, 0.012f, 0.018f, 0.36f));

    // Main Modern Warfare / Zero Hour dark gunmetal bevel panel
    DrawBevelPanel(Canvas, BX, BY, BoardW, BoardH,
        FLinearColor(0.016f, 0.022f, 0.032f, 0.96f),
        SlateBorder,
        BrassCol, true);

    // =========================================================================
    // 1. HEADER BAR: Theater Name, Match Clock, Weather/Time, and Mode
    // =========================================================================
    const float PadX = FMath::RoundToFloat(14.f * SB);
    const float HdrH = FMath::RoundToFloat(48.f * SB);
    DrawRectFill(Canvas, BX + 2.f, BY + 2.5f, BoardW - 4.f, HdrH, FLinearColor(0.028f, 0.040f, 0.056f, 0.96f));
    DrawLine2D(Canvas, BX + 3.f, BY + HdrH + 2.5f, BX + BoardW - 3.f, BY + HdrH + 2.5f, FLinearColor(0.36f, 0.44f, 0.52f, 0.90f), 1.f);

    // Right-to-left header pills on top row so Theater Name never collides
    const float PillScale = FMath::Clamp(0.68f * SB, 0.58f, 0.96f);
    const float PillH = FMath::Clamp(19.f * SB, 15.f, 26.f);
    const float TopRowY = BY + 6.f * SB;
    float HdrRightX = BX + BoardW - PadX;

    auto DrawHdrPill = [&](const FString& Txt, const FLinearColor& Fill, const FLinearColor& Rim, const FLinearColor& TxtCol)
    {
        if (Txt.IsEmpty()) return;
        const FVector2D Sz = MeasureText(Canvas, Txt, PillScale);
        const float PW = Sz.X + 10.f * SB;
        const float PX = HdrRightX - PW;
        DrawRectFill(Canvas, PX, TopRowY, PW, PillH, Fill);
        DrawLine2D(Canvas, PX, TopRowY, PX + PW, TopRowY, Rim, 1.2f);
        DrawLine2D(Canvas, PX + PW, TopRowY, PX + PW, TopRowY + PillH, Rim, 0.9f);
        DrawLine2D(Canvas, PX + PW, TopRowY + PillH, PX, TopRowY + PillH, Rim, 0.9f);
        DrawLine2D(Canvas, PX, TopRowY + PillH, PX, TopRowY, Rim, 0.9f);
        DrawTextStyled(Canvas, Txt, PX + PW * 0.5f, TopRowY + FMath::Max(0.f, (PillH - Sz.Y) * 0.42f), TxtCol, PillScale, false, true);
        HdrRightX = PX - 6.f * SB;
    };

    DrawHdrPill(Data.ModeText.IsEmpty() ? TEXT("SKIRMISH") : Data.ModeText.ToUpper(),
        FLinearColor(0.16f, 0.12f, 0.035f, 0.95f),
        BrassCol,
        FLinearColor(1.0f, 0.88f, 0.42f, 1.f));
    DrawHdrPill(Data.MatchClock.IsEmpty() ? TEXT("00:00") : Data.MatchClock,
        FLinearColor(0.05f, 0.085f, 0.12f, 0.95f),
        FLinearColor(0.36f, 0.82f, 0.98f, 0.92f),
        FLinearColor(0.76f, 0.95f, 1.0f, 1.f));

    // Left Theater Name + brass chevron accent
    const float TitleScale = FMath::Clamp(0.94f * SB, 0.76f, 1.32f);
    const float TheaterX = BX + PadX;
    DrawRectFill(Canvas, TheaterX, TopRowY + 2.f * SB, 3.5f, PillH - 3.f * SB, BrassCol);
    const FString TheaterTitle = TruncateToWidth(Canvas,
        (Data.TheaterName.IsEmpty() ? TEXT("TACTICAL THEATER") : Data.TheaterName.ToUpper()),
        FMath::Max(80.f, HdrRightX - (TheaterX + 10.f * SB)), TitleScale);
    DrawTextStyled(Canvas, TheaterTitle, TheaterX + 8.f * SB, TopRowY - 1.f, FLinearColor(0.98f, 0.97f, 0.94f, 1.f), TitleScale, false, false);

    // Sub-header row: Weather/Time left + Sector Score summary right
    const float SubScale = FMath::Clamp(0.68f * SB, 0.56f, 0.94f);
    const float SubRowY = BY + 28.f * SB;
    const FString WxStr = Data.WeatherTimeText.IsEmpty() ? TEXT("CLEAR  |  10:00 HRS") : Data.WeatherTimeText;
    const FString VpSum = FString::Printf(TEXT("VP SECTORS  %d - %d  (%d TOTAL)"),
        Data.Player.VictoryPoints, Data.Enemy.VictoryPoints, FMath::Max(1, Data.Player.TotalVictoryPoints));
    const FVector2D VpSz = MeasureText(Canvas, VpSum, SubScale);
    const float WxMaxW = FMath::Max(80.f, (BoardW - PadX * 2.f) - VpSz.X - 12.f * SB);
    DrawTextStyled(Canvas, TruncateToWidth(Canvas, WxStr, WxMaxW, SubScale), TheaterX + 8.f * SB, SubRowY, FLinearColor(0.76f, 0.94f, 1.00f, 1.f), SubScale, false, false);
    DrawTextStyled(Canvas, VpSum, BX + BoardW - PadX - VpSz.X, SubRowY, FLinearColor(0.94f, 0.96f, 0.94f, 1.f), SubScale, false, false);

    // =========================================================================
    // 2. SIDE-BY-SIDE PLAYER VS ENEMY COMMANDER CARDS
    // =========================================================================
    const float FooterH = FMath::RoundToFloat(22.f * SB);
    const float CardsY = BY + HdrH + 10.f * SB;
    const float CardsH = FMath::Max(140.f, (BY + BoardH - FooterH - 6.f * SB) - CardsY);
    const float MidGap = FMath::RoundToFloat(20.f * SB);
    const float CardW = (BoardW - PadX * 2.f - MidGap) * 0.5f;
    const float LeftCardX = BX + PadX;
    const float RightCardX = LeftCardX + CardW + MidGap;

    auto DrawCommanderCard = [&](const FWW3ScoreboardCommanderData& C, float CX, float CY, float CW, float CH, bool bIsPlayer)
    {
        const FLinearColor SideCol = bIsPlayer
            ? FLinearColor(0.24f, 0.92f, 0.48f, 0.98f)
            : FLinearColor(0.96f, 0.30f, 0.24f, 0.98f);
        const FLinearColor CardBg = bIsPlayer
            ? FLinearColor(0.030f, 0.052f, 0.052f, 0.94f)
            : FLinearColor(0.056f, 0.032f, 0.038f, 0.94f);
        const FLinearColor CardRim = bIsPlayer
            ? FLinearColor(0.22f, 0.56f, 0.36f, 0.88f)
            : FLinearColor(0.58f, 0.24f, 0.22f, 0.88f);

        DrawBevelPanel(Canvas, CX, CY, CW, CH, CardBg, CardRim, SideCol, false);
        DrawRectFill(Canvas, CX, CY, 3.f, CH, SideCol);

        const float CPad = FMath::RoundToFloat(8.f * SB);
        const float PortDim = FMath::Clamp(FMath::RoundToFloat(56.f * SB), 42.f, 84.f);
        const float PortX = CX + CPad + 1.f;
        const float PortY = CY + CPad + 1.f;

        // Photorealistic 512x512 Commander Portrait
        DrawTexturePortrait(Canvas, C.PortraitTex, PortX, PortY, PortDim, PortDim, SideCol, 1.f);

        // Right of Portrait: Side Tag + Flag Crest, Faction Name, Commander Name
        const float InfoX = PortX + PortDim + 8.f * SB;
        const float InfoRight = CX + CW - CPad;
        const float InfoW = FMath::Max(60.f, InfoRight - InfoX);

        // National Flag Crest top-right of card header
        const float FlagH = FMath::Clamp(FMath::RoundToFloat(16.f * SB), 12.f, 24.f);
        const float FlagW = FMath::RoundToFloat(FlagH * 1.56f);
        const float FlagX = InfoRight - FlagW;
        const float FlagY = PortY;
        DrawTexturePortrait(Canvas, C.FlagTex, FlagX, FlagY, FlagW, FlagH, SideCol, 1.f);
        if (!IsValid(C.FlagTex) || !C.FlagTex->GetResource())
        {
            const FString Code = C.FactionCode.IsEmpty() ? (bIsPlayer ? TEXT("P1") : TEXT("AI")) : C.FactionCode.Left(2).ToUpper();
            DrawTextStyled(Canvas, Code, FlagX + FlagW * 0.5f, FlagY + 0.5f, FLinearColor(0.98f, 0.98f, 0.95f, 1.f), FMath::Clamp(0.46f * SB, 0.38f, 0.68f), false, true);
        }

        const float TagScale = FMath::Clamp(0.62f * SB, 0.52f, 0.86f);
        const float FacScale = FMath::Clamp(0.86f * SB, 0.70f, 1.22f);
        const float CmdScale = FMath::Clamp(0.68f * SB, 0.56f, 0.94f);
        const float UpperTextW = FMath::Max(40.f, (FlagX - 5.f * SB) - InfoX);

        const FString SideLabel = C.SideTag.IsEmpty() ? (bIsPlayer ? TEXT("ALLIED COMMAND") : TEXT("HOSTILE COMMAND")) : C.SideTag;
        DrawTextStyled(Canvas, TruncateToWidth(Canvas, SideLabel.ToUpper(), UpperTextW, TagScale), InfoX, PortY - 1.f, SideCol, TagScale, false, false);

        const FString FacLabel = C.FactionName.IsEmpty() ? C.FactionCode : C.FactionName.ToUpper();
        DrawTextStyled(Canvas, TruncateToWidth(Canvas, FacLabel, InfoW, FacScale), InfoX, PortY + 14.f * SB, FLinearColor(0.98f, 0.97f, 0.94f, 1.f), FacScale, false, false);

        const FString CmdrLabel = C.CommanderName.IsEmpty() ? TEXT("FIELD COMMANDER") : C.CommanderName;
        DrawTextStyled(Canvas, TruncateToWidth(Canvas, CmdrLabel, InfoW, CmdScale), InfoX, PortY + 33.f * SB, BrassCol, CmdScale, false, false);

        if (!C.CommanderTitle.IsEmpty())
        {
            DrawTextStyled(Canvas, TruncateToWidth(Canvas, C.CommanderTitle, InfoW, TagScale), InfoX, PortY + 48.f * SB, FLinearColor(0.84f, 0.90f, 0.94f, 0.98f), TagScale, false, false);
        }

        // Divider below portrait header
        const float DivY = PortY + PortDim + 6.f * SB;
        DrawLine2D(Canvas, CX + CPad, DivY, CX + CW - CPad, DivY, FLinearColor(0.28f, 0.35f, 0.42f, 0.75f), 1.f);

        // 3x2 Telemetry Grid inside Commander Card
        const float GridX = CX + CPad;
        const float GridY = DivY + 6.f * SB;
        const float GridW = CW - CPad * 2.f;
        const float GridH = FMath::Max(60.f, (CY + CH - CPad) - GridY);
        const float ColGap = FMath::RoundToFloat(6.f * SB);
        const float RowGap = FMath::RoundToFloat(5.f * SB);
        const float CellW = (GridW - ColGap) * 0.5f;
        const float CellH = FMath::Max(18.f, (GridH - RowGap * 2.f) / 3.f);

        auto DrawStatTile = [&](int32 Row, int32 Col, const TCHAR* Lbl, const FString& Val, const FLinearColor& RailCol, const FLinearColor& ValCol)
        {
            const float TX = GridX + Col * (CellW + ColGap);
            const float TY = GridY + Row * (CellH + RowGap);
            DrawRectFill(Canvas, TX, TY, CellW, CellH, FLinearColor(0.018f, 0.026f, 0.038f, 0.92f));
            DrawRectFill(Canvas, TX, TY, 2.f, CellH, RailCol);
            DrawLine2D(Canvas, TX, TY, TX + CellW, TY, FLinearColor(0.20f, 0.26f, 0.32f, 0.75f), 0.8f);
            DrawLine2D(Canvas, TX, TY + CellH, TX + CellW, TY + CellH, FLinearColor(0.14f, 0.18f, 0.24f, 0.70f), 0.8f);

            const float LblS = FMath::Clamp(0.64f * SB, 0.54f, 0.90f);
            const float ValS = FMath::Clamp(0.78f * SB, 0.64f, 1.10f);
            const FString CleanVal = TruncateToWidth(Canvas, Val, CellW * 0.54f, ValS);
            const FVector2D ValSz = MeasureText(Canvas, CleanVal, ValS);
            const float LblAvail = FMath::Max(16.f, CellW - ValSz.X - 12.f * SB);
            const FString CleanLbl = TruncateToWidth(Canvas, Lbl, LblAvail, LblS);
            const float LblH = MeasureText(Canvas, CleanLbl, LblS).Y;

            DrawTextStyled(Canvas, CleanLbl, TX + 5.f * SB, TY + FMath::Max(0.5f, (CellH - LblH) * 0.46f), FLinearColor(0.84f, 0.89f, 0.92f, 1.00f), LblS, false, false);
            DrawTextStyled(Canvas, CleanVal, TX + CellW - 5.f * SB - ValSz.X, TY + FMath::Max(0.5f, (CellH - ValSz.Y) * 0.44f), ValCol, ValS, false, false);
        };

        const FString VpVal = FString::Printf(TEXT("%d / %d"), C.VictoryPoints, FMath::Max(1, C.TotalVictoryPoints));
        const FString TownVal = (C.TotalTowns > 0)
            ? FString::Printf(TEXT("%d / %d"), C.TownsControlled, C.TotalTowns)
            : FString::Printf(TEXT("%d"), C.TownsControlled);
        const FString TechVal = FString::Printf(TEXT("T%d"), FMath::Clamp(C.TechTier, 1, 3));
        const FString ForceVal = FString::Printf(TEXT("%d"), FMath::Max(0, C.ActiveForces));
        const FString KlVal = FString::Printf(TEXT("%d / %d"), FMath::Max(0, C.UnitsEliminated), FMath::Max(0, C.UnitsLost));
        const FString IncVal = FString::Printf(TEXT("+$%.0f/s"), FMath::Max(0.f, C.IncomePerSec));

        DrawStatTile(0, 0, TEXT("VICTORY PTS"), VpVal, SideCol, SideCol);
        DrawStatTile(0, 1, TEXT("TOWNS"), TownVal, BrassCol, FLinearColor(0.98f, 0.86f, 0.36f, 1.f));
        DrawStatTile(1, 0, TEXT("TECH TIER"), TechVal, FLinearColor(0.32f, 0.86f, 0.98f, 1.f), FLinearColor(0.46f, 0.92f, 1.0f, 1.f));
        DrawStatTile(1, 1, TEXT("ACTIVE FORCES"), ForceVal, FLinearColor(0.74f, 0.82f, 0.88f, 1.f), FLinearColor(0.96f, 0.97f, 0.95f, 1.f));
        DrawStatTile(2, 0, TEXT("ELIM / LOST"), KlVal, FLinearColor(0.94f, 0.56f, 0.24f, 1.f), FLinearColor(0.96f, 0.92f, 0.84f, 1.f));
        DrawStatTile(2, 1, TEXT("INCOME"), IncVal, FLinearColor(0.96f, 0.82f, 0.26f, 1.f), FLinearColor(1.0f, 0.88f, 0.34f, 1.f));
    };

    DrawCommanderCard(Data.Player, LeftCardX, CardsY, CardW, CardsH, true);
    DrawCommanderCard(Data.Enemy, RightCardX, CardsY, CardW, CardsH, false);

    // Subtle centered VS brass badge nested cleanly inside the center gutter (zero card overlap!)
    const float VsDim = FMath::Clamp(18.f * SB, 15.f, 26.f);
    const float VsX = BX + (BoardW - VsDim) * 0.5f;
    const float VsY = CardsY + FMath::RoundToFloat(28.f * SB);
    DrawRectFill(Canvas, VsX, VsY, VsDim, VsDim, FLinearColor(0.032f, 0.044f, 0.060f, 0.98f));
    DrawLine2D(Canvas, VsX, VsY, VsX + VsDim, VsY, BrassCol, 1.3f);
    DrawLine2D(Canvas, VsX + VsDim, VsY, VsX + VsDim, VsY + VsDim, BrassCol, 1.1f);
    DrawLine2D(Canvas, VsX + VsDim, VsY + VsDim, VsX, VsY + VsDim, BrassCol, 1.1f);
    DrawLine2D(Canvas, VsX, VsY + VsDim, VsX, VsY, BrassCol, 1.1f);
    const float VsScale = FMath::Clamp(0.52f * SB, 0.44f, 0.76f);
    const float VsTxtH = MeasureText(Canvas, TEXT("VS"), VsScale).Y;
    DrawTextStyled(Canvas, TEXT("VS"), VsX + VsDim * 0.5f, VsY + FMath::Max(0.f, (VsDim - VsTxtH) * 0.44f), BrassCol, VsScale, false, true);

    // =========================================================================
    // 3. BOTTOM HINT BAR: HOLD [TAB] TACTICAL OVERVIEW
    // =========================================================================
    const float FootY = BY + BoardH - FooterH;
    DrawLine2D(Canvas, BX + PadX, FootY, BX + BoardW - PadX, FootY, FLinearColor(0.32f, 0.40f, 0.48f, 0.75f), 0.9f);
    const float HintScale = FMath::Clamp(0.66f * SB, 0.54f, 0.90f);
    const FString HintText(TEXT("HOLD [TAB] TACTICAL OVERVIEW  |  [M] TECH TREE & DOCTRINE"));
    const float HintH = MeasureText(Canvas, HintText, HintScale).Y;
    DrawTextStyled(Canvas, HintText, BX + BoardW * 0.5f, FootY + FMath::Max(1.f, (FooterH - HintH) * 0.46f),
        FLinearColor(0.88f, 0.92f, 0.94f, 0.96f), HintScale, false, true);
}
