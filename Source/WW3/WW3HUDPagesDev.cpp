#include "WW3HUD.h"
#include "WW3GameMode.h"
#include "WW3PlayerController.h"
#include "WW3Entity.h"
#include "WW3AudioSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TechAndPerkSubsystem.h"
#include "WW3TacticalHUDHelper.h"
#include "WW3FeatureGate.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"

namespace WW3InGameHelpState
{
    static bool bOpen = false;
    static int32 Page = 0;
    static bool bPrevInMainMenu = false;

    static void DrawWrappedText2Lines(UCanvas* Canvas, const FString& Text, float X, float Y, float MaxW, float LineH, const FLinearColor& Color, float Scale)
    {
        if (!Canvas || Text.IsEmpty()) return;
        if (static_cast<float>(FWW3TacticalHUDHelper::MeasureText(Canvas, Text, Scale).X) <= MaxW)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Text, X, Y, Color, Scale);
            return;
        }
        TArray<FString> Words;
        Text.ParseIntoArrayWS(Words);
        FString Line1;
        int32 SplitIdx = 0;
        for (int32 i = 0; i < Words.Num(); ++i)
        {
            const FString Candidate = Line1.IsEmpty() ? Words[i] : (Line1 + TEXT(" ") + Words[i]);
            if (static_cast<float>(FWW3TacticalHUDHelper::MeasureText(Canvas, Candidate, Scale).X) <= MaxW)
            {
                Line1 = Candidate;
                SplitIdx = i + 1;
            }
            else
            {
                break;
            }
        }
        if (Line1.IsEmpty())
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Text, MaxW, Scale), X, Y, Color, Scale);
            return;
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Line1, X, Y, Color, Scale);
        FString Line2;
        for (int32 i = SplitIdx; i < Words.Num(); ++i)
        {
            Line2 += (Line2.IsEmpty() ? Words[i] : (TEXT(" ") + Words[i]));
        }
        if (!Line2.IsEmpty())
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Line2, MaxW, Scale), X, Y + LineH, Color, Scale);
        }
    }
}

bool WW3IsInGameHelpOpen() { return WW3InGameHelpState::bOpen; }
void WW3SetInGameHelpOpen(bool bInOpen) { WW3InGameHelpState::bOpen = bInOpen; }
void WW3ToggleInGameHelp() { WW3InGameHelpState::bOpen = !WW3InGameHelpState::bOpen; }
int32 WW3GetInGameHelpPage() { return FMath::Clamp(WW3InGameHelpState::Page, 0, 3); }
void WW3StepInGameHelpPage(int32 Delta) { WW3InGameHelpState::Page = (WW3InGameHelpState::Page + Delta + 4) % 4; }
void WW3SetInGameHelpPage(int32 PageIdx) { WW3InGameHelpState::Page = FMath::Clamp(PageIdx, 0, 3); }
void WW3SyncInGameHelpMenuState(bool bInMainMenu) { WW3InGameHelpState::bPrevInMainMenu = bInMainMenu; }

bool WW3HandleInGameHelpEscape(AWW3GameMode* GM, AWW3PlayerController* PC, UWorld* W)
{
    if (!WW3InGameHelpState::bOpen)
    {
        return false;
    }
    const bool bEscPressed = (PC && PC->WasInputKeyJustPressed(EKeys::Escape));
    const bool bMenuJustOpened = (GM && GM->bInMainMenu && !WW3InGameHelpState::bPrevInMainMenu);
    if (!bEscPressed && !bMenuJustOpened)
    {
        return false;
    }

    WW3InGameHelpState::bOpen = false;
    if (GM && GM->bInMainMenu)
    {
        GM->bInMainMenu = false;
        if (PC)
        {
            PC->SetPause(PC->bMatchPaused);
        }
        if (W)
        {
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->NotifyBattlePaused(PC ? PC->bMatchPaused : false);
            }
        }
    }
    WW3InGameHelpState::bPrevInMainMenu = false;
    return true;
}

void AWW3HUD::DrawFloatingCombatTexts()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas || (GM->FloatingTexts.Num() == 0 && LocalWorldTexts.Num() == 0)) return;

    const float S = ActiveCohLayout.Scale;
    const float TextScale = FMath::Clamp(0.84f * FMath::Clamp(S, 0.80f, 1.45f), 0.68f, 1.25f);

    // Guard floating combat texts against the CoH bottom bar, circular bezel, top score bar, and active alerts
    TArray<FVector4, TInlineAllocator<12>> GuardRects;
    auto AddPaddedGuard = [&](const FVector4& R, float Pad)
    {
        if (R.Z <= 0.f || R.W <= 0.f) return;
        GuardRects.Emplace(R.X - Pad, R.Y - Pad, R.Z + Pad * 2.f, R.W + Pad * 2.f);
    };

    AddPaddedGuard(ActiveCohLayout.TopScoreBarRect, 6.f);
    AddPaddedGuard(ActiveCohLayout.BottomBarRect, 4.f);
    AddPaddedGuard(ActiveCohLayout.MinimapBezelRect, 4.f);
    if (GM->TacticalAlerts.Num() > 0)
    {
        AddPaddedGuard(ActiveCohLayout.EventNotifyRect, 4.f);
    }

    auto IsBoxObstructed = [&](const FVector4& TextBox) -> bool
    {
        for (const FVector4& Guard : GuardRects)
        {
            if (FWW3CohHudLayout::RectsOverlap(TextBox, Guard))
            {
                return true;
            }
        }
        return false;
    };

    // Track placed combat callout centers so simultaneous texts stagger vertically (+18px within 60px) and NEVER collide!
    TArray<FVector2D, TInlineAllocator<32>> PlacedCenters;
    const float BadgeClearanceY = 26.f * S;
    const float StaggerHorizPx = 60.f * S;
    const float StaggerStepY = 18.f * S;

    auto ResolveStaggeredCenterY = [&](float CenterX, float BaseY, float MinVertGap) -> float
    {
        float Y = BaseY;
        for (int32 Pass = 0; Pass < 6; ++Pass)
        {
            bool bCollided = false;
            for (const FVector2D& Existing : PlacedCenters)
            {
                if (FMath::Abs(CenterX - Existing.X) < StaggerHorizPx && FMath::Abs(Y - Existing.Y) < MinVertGap)
                {
                    Y = Existing.Y - MinVertGap;
                    bCollided = true;
                    break;
                }
            }
            if (!bCollided) break;
        }
        return Y;
    };

    const FLinearColor VividXpGreen = FLinearColor::FromSRGBColor(FColor(0x7C, 0xFF, 0x4F, 255));
    const FLinearColor VividCritRed = FLinearColor::FromSRGBColor(FColor(0xFF, 0x45, 0x3A, 255));

    auto ClassifyAndRestyleCombatText = [&](const FString& RawText, const FLinearColor& RawColor,
                                            FString& OutText, FLinearColor& OutColor, float& OutScaleMul)
    {
        OutText = RawText;
        OutColor = RawColor;
        OutScaleMul = 1.f;

        const bool bIsCrit =
            RawText.Contains(TEXT("Engine Damaged"), ESearchCase::IgnoreCase) ||
            RawText.Contains(TEXT("Immobilized"), ESearchCase::IgnoreCase) ||
            RawText.Contains(TEXT("Driver Killed"), ESearchCase::IgnoreCase) ||
            RawText.Contains(TEXT("Main Gun Destroyed"), ESearchCase::IgnoreCase) ||
            RawText.Contains(TEXT("Main Gun"), ESearchCase::IgnoreCase);
        if (bIsCrit)
        {
            OutColor = VividCritRed;
            OutScaleMul = 1.05f;
            return;
        }

        const bool bIsXp = RawText.Contains(TEXT("+XP"), ESearchCase::IgnoreCase) ||
            RawText.Contains(TEXT(" XP"), ESearchCase::IgnoreCase) ||
            RawText.EndsWith(TEXT("XP"), ESearchCase::IgnoreCase);
        const bool bIsBounty = RawText.Contains(TEXT("BOUNTY"), ESearchCase::IgnoreCase);
        const bool bIsCashGain = RawText.StartsWith(TEXT("+$"));
        if (bIsXp || bIsBounty || bIsCashGain)
        {
            if (bIsBounty)
            {
                // Convert dull "+$22 BOUNTY" into crisp CoH "+22 XP"
                FString Digits;
                for (TCHAR Ch : RawText)
                {
                    if (FChar::IsDigit(Ch))
                    {
                        Digits.AppendChar(Ch);
                    }
                    else if (!Digits.IsEmpty())
                    {
                        break;
                    }
                }
                OutText = Digits.IsEmpty() ? FString(TEXT("+12 XP")) : FString::Printf(TEXT("+%s XP"), *Digits);
            }
            OutColor = VividXpGreen;
            OutScaleMul = 1.02f;
        }
    };

    for (const FWW3FloatingCombatText& FT : GM->FloatingTexts)
    {
        FVector2D SP;
        if (!PC->ProjectWorldLocationToScreen(FT.WorldLoc, SP, true))
        {
            continue;
        }

        const float LifeFrac = FMath::Clamp(FT.TimeRemaining / FMath::Max(0.2f, FT.TotalTime), 0.f, 1.f);
        // Keep floating text vivid for first 68% of lifetime before fading smoothly
        const float Alpha = (LifeFrac < 0.32f) ? FMath::Clamp(LifeFrac / 0.32f, 0.f, 1.f) : 1.f;
        const float FloatDriftY = -(1.f - LifeFrac) * 18.f * S;
        const bool bIsPinnedText = FT.Text.Contains(TEXT("Pinned"), ESearchCase::IgnoreCase);

        FString StyledText;
        FLinearColor StyledColor = FT.Color;
        float StyleScaleMul = 1.f;
        ClassifyAndRestyleCombatText(FT.Text, FT.Color, StyledText, StyledColor, StyleScaleMul);

        const float EffScale = FMath::Clamp(TextScale * StyleScaleMul, 0.78f, 1.38f);
        const FVector2D TxtSz = FWW3TacticalHUDHelper::MeasureText(Canvas, StyledText, EffScale);
        const float TextW = FMath::Max(24.f, TxtSz.X);
        const float TextH = FMath::Max(14.f, TxtSz.Y);
        const float MinGap = bIsPinnedText ? FMath::Max(StaggerStepY, 26.f * S) : StaggerStepY;
        const float CenterY = ResolveStaggeredCenterY(SP.X, SP.Y - BadgeClearanceY + FloatDriftY, MinGap);
        const float DrawX = SP.X - TextW * 0.5f;
        const float DrawY = CenterY - TextH * 0.5f;

        if (DrawX < 6.f || DrawX + TextW > Canvas->ClipX - 6.f ||
            DrawY < 6.f || DrawY + TextH > Canvas->ClipY - 6.f)
        {
            continue;
        }
        if (IsBoxObstructed(FVector4(DrawX - 3.f, DrawY - 2.f, TextW + 6.f, TextH + (bIsPinnedText ? 22.f : 4.f))))
        {
            continue;
        }

        PlacedCenters.Emplace(SP.X, CenterY);
        if (bIsPinnedText)
        {
            FWW3CohHudDraw::DrawSuppressionAlertBadge(Canvas, SP.X, DrawY - 4.f * S, EWW3SuppressionState::Pinned,
                FMath::Clamp(S * 1.05f, 0.85f, 1.5f), true, Alpha);
        }
        else
        {
            const FLinearColor Col(StyledColor.R, StyledColor.G, StyledColor.B, Alpha);
            FWW3CohHudDraw::DrawOutlinedText(Canvas, StyledText, DrawX, DrawY, Col, EffScale, false, false, 2.2f);
        }
    }

    // CoH-style pushed floating texts (+XP green, Pinned! red, Immobilized / Engine Damaged red-orange) with crisp 2px black outline & upward drift
    for (const FWW3CohWorldTextEntry& LT : LocalWorldTexts)
    {
        FVector2D SP;
        if (!PC->ProjectWorldLocationToScreen(LT.WorldLoc, SP, true))
        {
            continue;
        }

        const float Progress = FMath::Clamp(LT.ElapsedSec / FMath::Max(0.2f, LT.DurationSec), 0.f, 1.f);
        const float DriftY = -32.f * Progress * S;
        const FString RawStr = LT.Text.ToString();
        const bool bIsPinnedText = RawStr.Contains(TEXT("Pinned"), ESearchCase::IgnoreCase);

        FString StyledStr;
        FLinearColor StyledCol = LT.Color;
        float StyleScaleMul = 1.f;
        ClassifyAndRestyleCombatText(RawStr, LT.Color, StyledStr, StyledCol, StyleScaleMul);

        const float LScale = FMath::Clamp(TextScale * (bIsPinnedText ? 1.15f : (1.02f * StyleScaleMul)), 0.80f, 1.46f);
        const FVector2D TxtSz = FWW3TacticalHUDHelper::MeasureText(Canvas, StyledStr, LScale);
        const float TextW = FMath::Max(24.f, TxtSz.X);
        const float TextH = FMath::Max(14.f, TxtSz.Y);
        const float MinGap = bIsPinnedText ? FMath::Max(StaggerStepY, 26.f * S) : StaggerStepY;
        const float CenterY = ResolveStaggeredCenterY(SP.X, SP.Y - BadgeClearanceY + DriftY, MinGap);
        const float DrawX = SP.X - TextW * 0.5f;
        const float DrawY = CenterY - TextH * 0.5f;

        if (DrawX < 6.f || DrawX + TextW > Canvas->ClipX - 6.f ||
            DrawY < 6.f || DrawY + TextH > Canvas->ClipY - 6.f)
        {
            continue;
        }
        if (IsBoxObstructed(FVector4(DrawX - 3.f, DrawY - 2.f, TextW + 6.f, TextH + (bIsPinnedText ? 22.f : 4.f))))
        {
            continue;
        }

        PlacedCenters.Emplace(SP.X, CenterY);
        const float Alpha = (Progress > 0.68f) ? FMath::Clamp((1.f - Progress) / 0.32f, 0.f, 1.f) : 1.f;
        if (bIsPinnedText)
        {
            // Bold 2px black-outlined #FF3B30 "Pinned!" paired with crimson suppression shield (matches ref3_suppression.png)
            FWW3CohHudDraw::DrawSuppressionAlertBadge(Canvas, SP.X, DrawY - 2.f * S, EWW3SuppressionState::Pinned,
                FMath::Clamp(S * 1.08f, 0.88f, 1.55f), true, Alpha);
        }
        else
        {
            const FLinearColor Col(StyledCol.R, StyledCol.G, StyledCol.B, LT.Color.A * Alpha);
            FWW3CohHudDraw::DrawOutlinedText(Canvas, StyledStr, DrawX, DrawY, Col, LScale, false, false, 2.2f);
        }
    }
}

void AWW3HUD::DrawVisionAndCameraOverlays()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float W = Canvas->ClipX, H = Canvas->ClipY;

    // 1. NVG / Thermal FLIR Tactical Scope Border + Indicator
    if (PC->VisionMode != EWW3VisionMode::Normal)
    {
        const bool bNVG = (PC->VisionMode == EWW3VisionMode::NightVision);
        const FLinearColor Tint = bNVG ? FLinearColor(0.18f, 0.96f, 0.36f, 0.72f) : FLinearColor(0.92f, 0.96f, 1.f, 0.72f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, 22.f, 22.f, 92.f, 22.f, Tint, 2.f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, 22.f, 22.f, 22.f, 92.f, Tint, 2.f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, W - 92.f, 22.f, W - 22.f, 22.f, Tint, 2.f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, W - 22.f, 22.f, W - 22.f, 92.f, Tint, 2.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bNVG ? TEXT("OPTICS: NIGHT VISION [NVG]") : TEXT("OPTICS: WHITE-HOT THERMAL [FLIR]"),
            32.f, 30.f, Tint, 0.80f);
    }

    // 2. General's View High-Altitude Scale Bar
    if (PC->bGeneralsView)
    {
        const float BannerH = 26.f;
        const float SX = W * 0.5f - 110.f;
        const float PanelY = TopCenterBannerY;
        RegisterPanelBlocker(SX - 12.f, PanelY, 244.f, BannerH);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, SX - 12.f, PanelY, 244.f, BannerH, FLinearColor(0.03f, 0.05f, 0.08f, 0.86f));
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, SX, PanelY + 18.f, SX + 220.f, PanelY + 18.f, FLinearColor(0.42f, 0.88f, 0.98f, 0.95f), 2.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("GENERAL'S VIEW  |  0     50m     100m"), SX + 4.f, PanelY + 3.f, FLinearColor(0.68f, 0.92f, 1.f, 1.f), 0.72f);
        TopCenterBannerY += BannerH + 6.f;
    }

    // 3. Missile Ride-Cam Banner
    if (PC->bRidingMissile || (GM->bRideMissileArmed && GM->MatchMode == EWW3MatchMode::TestRange))
    {
        const float BannerH = 32.f;
        const float BX = W * 0.5f - 190.f;
        const float BY = TopCenterBannerY;
        RegisterPanelBlocker(BX, BY, 380.f, BannerH);
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, BX, BY, 380.f, BannerH, FLinearColor(0.14f, 0.03f, 0.02f, 0.92f), FLinearColor(0.98f, 0.34f, 0.16f, 0.95f), FLinearColor(1.f, 0.52f, 0.18f, 1.f), true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PC->bRidingMissile ? TEXT("MISSILE RIDE-CAM: TRACKING LIVE WARHEAD") : TEXT("MISSILE RIDE-CAM ARMED: LAUNCH STRIKE TO RIDE"),
            BX + 12.f, BY + 8.f, FLinearColor(1.f, 0.84f, 0.42f, 1.f), 0.72f);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("EXIT"), TEXT(""), BX + 324.f, BY + 5.f, 48.f, 22.f, MousePos, false, true, FLinearColor(0.98f, 0.32f, 0.20f));
        RegisterClickRect(BX + 324.f, BY + 5.f, 48.f, 22.f, TEXT("ExitRide"));
        TopCenterBannerY += BannerH + 6.f;
    }

    // 4. Photo Mode Minimal Bar (hides all other HUD elements)
    if (PC->bPhotoMode)
    {
        static const TCHAR* FilterNames[4] = { TEXT("Natural"), TEXT("Desert"), TEXT("Steel"), TEXT("Contrast") };
        const float PW = 520.f, PH = 42.f;
        const float PX = (W - PW) * 0.5f, PY = H - PH - 18.f;
        RegisterPanelBlocker(PX, PY, PW, PH);
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.06f, 0.90f), FLinearColor(0.45f, 0.52f, 0.58f, 0.85f), FLinearColor(0.92f, 0.76f, 0.30f, 1.f), true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("PHOTO MODE [F8] · Drag Orbit · WASD/Q/E · Wheel"), PX + 12.f, PY + 12.f, FLinearColor(0.90f, 0.92f, 0.88f, 1.f), 0.68f);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, FString::Printf(TEXT("Look:%s"), FilterNames[PC->PhotoFilterIndex % 4]), TEXT(""), PX + 308.f, PY + 8.f, 82.f, 26.f, MousePos, false, true, FLinearColor(0.46f, 0.82f, 0.98f));
        RegisterClickRect(PX + 308.f, PY + 8.f, 82.f, 26.f, TEXT("PhotoFilter"));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SNAP"), TEXT(""), PX + 396.f, PY + 8.f, 54.f, 26.f, MousePos, false, true, FLinearColor(0.32f, 0.92f, 0.48f));
        RegisterClickRect(PX + 396.f, PY + 8.f, 54.f, 26.f, TEXT("PhotoSnap"));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("EXIT"), TEXT(""), PX + 456.f, PY + 8.f, 54.f, 26.f, MousePos, false, true, FLinearColor(0.96f, 0.34f, 0.22f));
        RegisterClickRect(PX + 456.f, PY + 8.f, 54.f, 26.f, TEXT("PhotoMode"));
        return;
    }

    // 5. Top-Right Utility Strip strictly inside upper half of ActiveLayout.TopUtilityRect (ZERO overlap at 720p..4K!)
    // Dev buttons (AUTO/DOC/CAM/MAP/TOOLS+ and extra row) stay hidden unless -WW3Dev or ww3.DevUI 1 is active.
    const bool bDevUI = IsDevUIEnabled();
    const float StripX0 = ActiveLayout.TopUtilityRect.X;
    const float UtilW = ActiveLayout.TopUtilityRect.Z;
    const float UtilH = ActiveLayout.TopUtilityRect.W;
    const float RowGap = 3.f;
    const float BarY = ActiveLayout.TopUtilityRect.Y;
    const float BH = FMath::Max(22.f, FMath::FloorToFloat((UtilH - RowGap) * 0.5f));
    const float BtnGap = FMath::Max(2.f, FMath::RoundToFloat(3.f * ActiveLayout.HudScale));
    const float UtilBtnW = FMath::Max(34.f, (UtilW - BtnGap * 5.f) / 6.f);
    const bool bCompactUtil = (UtilBtnW < 52.f);
    if (bDevUI)
    {
        RegisterPanelBlocker(StripX0, BarY, UtilW, BH);
        float UX = StripX0;
        auto AddUtilBtn = [&](const TCHAR* Lbl, float BW, bool bOn, const FLinearColor& Acc, FName Act, const TCHAR* TipT, const TCHAR* Tip1)
        {
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), UX, BarY, BW, BH, MousePos, bOn, true, Acc))
            {
                HoverTooltipTitle = TipT; HoverTooltipLine1 = Tip1; HoverTooltipAccent = Acc;
            }
            RegisterClickRect(UX, BarY, BW, BH, Act);
            UX += BW + BtnGap;
        };

        AddUtilBtn(TEXT("AUTO"),  UtilBtnW, PC->bShowAutoBuildPanel, FLinearColor(0.45f, 0.88f, 0.68f), TEXT("AutoBuildToggle"), TEXT("AUTO-BUILD [U]"), TEXT("Automatically maintain target counts for unit classes."));
        AddUtilBtn(TEXT("DOC"),   UtilBtnW, PC->bShowDoctrinePanel,  FLinearColor(0.96f, 0.78f, 0.24f), TEXT("DoctrineToggle"),  TEXT("DOCTRINE & TECH [M]"), TEXT("Geopolitical Bloc track, Tech Ladder, Force Commander & High-Stakes Orders."));
        AddUtilBtn(TEXT("CAM"),   UtilBtnW, PC->bGeneralsView,       FLinearColor(0.34f, 0.86f, 0.98f), TEXT("GenView"),         TEXT("GENERAL'S VIEW [SHIFT+TAB]"), TEXT("High-altitude strategic top-down theater overview."));
        if (UWW3FeatureGate::IsVisible(TEXT("MapEditor")))
        {
            AddUtilBtn(TEXT("MAP"),   UtilBtnW, GM->bMapEditorActive,    FLinearColor(0.76f, 0.56f, 0.98f), TEXT("EditorToggle"),    TEXT("MAP EDITOR [F4]"), TEXT("15-Brush Battlefield Editor with Symmetry, Fair-Play Check & Save/Play."));
        }
        AddUtilBtn(bShowExtraToolsRow ? (bCompactUtil ? TEXT("TLS-") : TEXT("TOOLS-")) : (bCompactUtil ? TEXT("TLS+") : TEXT("TOOLS+")), UtilBtnW, bShowExtraToolsRow, FLinearColor(0.68f, 0.78f, 0.88f), TEXT("ToolsToggle"), TEXT("SECONDARY TOOLS"), TEXT("Toggle compact row for Save, Medals, Encyclopedia, Optics & Photo Mode."));
        AddUtilBtn(PC->bMatchPaused ? (bCompactUtil ? TEXT("RES") : TEXT("RESUME")) : TEXT("PAUSE"), UtilBtnW, PC->bMatchPaused, FLinearColor(0.98f, 0.62f, 0.20f), TEXT("MatchPause"), TEXT("PAUSE [P]"), TEXT("Pause or resume the battle."));
    }

    // Native Soundtrack Bar directly below Utility Strip in DevUI, or full clean height of TopUtilityRect in Release
    if (UWW3FeatureGate::IsVisible(TEXT("YouTubeSoundtrack")))
    {
        DrawSoundtrackBar();
    }

    // Optional compact secondary tools row cleanly below TopUtilityRect (dev UI only)
    if (bDevUI && bShowExtraToolsRow)
    {
        float TX = StripX0;
        const float SndBarH = FMath::Max(24.f, UtilH - BH - RowGap);
        const float TY = BarY + FMath::Max(UtilH, BH + RowGap + SndBarH) + 4.f;
        const float TBH = FMath::Clamp(FMath::RoundToFloat(22.f * ActiveLayout.HudScale), 18.f, 34.f);
        const float TBW = FMath::Max(40.f, (UtilW - BtnGap * 4.f) / 5.f);
        RegisterPanelBlocker(StripX0, TY, UtilW, TBH);
        auto AddToolBtn = [&](const TCHAR* Lbl, bool bOn, const FLinearColor& Acc, FName Act, const TCHAR* TipT, const TCHAR* Tip1)
        {
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), TX, TY, TBW, TBH, MousePos, bOn, true, Acc))
            {
                HoverTooltipTitle = TipT; HoverTooltipLine1 = Tip1; HoverTooltipAccent = Acc;
            }
            RegisterClickRect(TX, TY, TBW, TBH, Act);
            TX += TBW + BtnGap;
        };
        if (UWW3FeatureGate::IsVisible(TEXT("SaveMatch")))
        {
            AddToolBtn(TEXT("SAVE"),   false, FLinearColor(0.32f, 0.92f, 0.54f), TEXT("QuickSave"),    TEXT("QUICK SAVE [F5] / LOAD [F9]"), TEXT("Save full match state to disk (press F9 anytime to restore)."));
        }
        AddToolBtn(TEXT("MEDALS"), PC->bShowMedalsProfilePanel, FLinearColor(0.98f, 0.84f, 0.30f), TEXT("MedalsToggle"), TEXT("MEDALS & PROFILE [F3]"), TEXT("32 Achievements, 13 Team Colors, 11 Emblems & Match Statistics."));
        AddToolBtn(TEXT("ENCY"),   PC->bShowEncyclopediaPanel,  FLinearColor(0.42f, 0.78f, 0.98f), TEXT("EncyToggle"),   TEXT("ENCYCLOPEDIA [F2]"), TEXT("Inspect all 23 Nations, Commanders, Blocs, Units & Super-Units + Voice Preview."));
        AddToolBtn(PC->VisionMode == EWW3VisionMode::NightVision ? TEXT("NVG") : (PC->VisionMode == EWW3VisionMode::ThermalFLIR ? TEXT("FLIR") : TEXT("OPTIC")),
                   PC->VisionMode != EWW3VisionMode::Normal, FLinearColor(0.28f, 0.94f, 0.44f), TEXT("Vision"), TEXT("NVG / THERMAL [`]"), TEXT("Cycle Daylight -> Green Phosphor NVG -> White-Hot Thermal FLIR."));
        AddToolBtn(TEXT("PHOTO"),  PC->bPhotoMode, FLinearColor(0.76f, 0.78f, 0.84f), TEXT("PhotoMode"), TEXT("PHOTO MODE [F8]"), TEXT("Free cinematic camera with filters & screenshot capture."));
    }
}

void AWW3HUD::DrawSoundtrackBar()
{
    if (!UWW3FeatureGate::IsVisible(TEXT("YouTubeSoundtrack"))) return;
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !PC || !Canvas) return;
    UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>();
    if (!Aud) return;

    const FWW3SoundtrackUIState St = Aud->GetSoundtrackUIState();
    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // Mood-coded border colors matching ww3rts.pages.dev #ytMus CSS
    FLinearColor Accent(0.47f, 0.70f, 0.78f, 0.92f); // calm
    FLinearColor TextCol(0.91f, 0.87f, 0.75f, 1.f);
    switch (St.Mood)
    {
        case EWW3SoundtrackMood::Tension:
            Accent = FLinearColor(0.94f, 0.75f, 0.30f, 0.96f);
            break;
        case EWW3SoundtrackMood::Skirmish:
        case EWW3SoundtrackMood::Battle:
            Accent = FLinearColor(0.94f, 0.48f, 0.23f, 0.96f);
            break;
        case EWW3SoundtrackMood::Climax:
        case EWW3SoundtrackMood::Siege:
        case EWW3SoundtrackMood::Push:
            Accent = FLinearColor(1.00f, 0.36f, 0.26f, 1.00f);
            break;
        case EWW3SoundtrackMood::Losing:
            Accent = FLinearColor(0.69f, 0.47f, 0.91f, 0.98f);
            TextCol = FLinearColor(0.87f, 0.78f, 1.00f, 1.f);
            break;
        case EWW3SoundtrackMood::Victory:
            Accent = FLinearColor(0.32f, 0.92f, 0.54f, 0.98f);
            break;
        case EWW3SoundtrackMood::Defeat:
            Accent = FLinearColor(0.82f, 0.26f, 0.24f, 0.96f);
            break;
        default:
            break;
    }

    const bool bDevUI = IsDevUIEnabled();
    const float RowGap = 3.f;
    const float BarW = ActiveLayout.TopUtilityRect.Z;
    const float BarX = ActiveLayout.TopUtilityRect.X;
    float BarH = 0.f;
    float BarY = ActiveLayout.TopUtilityRect.Y;
    if (bDevUI)
    {
        const float TopRowH = FMath::Max(22.f, FMath::FloorToFloat((ActiveLayout.TopUtilityRect.W - RowGap) * 0.5f));
        BarH = FMath::Max(24.f, ActiveLayout.TopUtilityRect.W - TopRowH - RowGap);
        BarY = ActiveLayout.TopUtilityRect.Y + TopRowH + RowGap;
    }
    else
    {
        BarH = FMath::Max(30.f, FMath::Min(ActiveLayout.TopUtilityRect.W, FMath::Clamp(FMath::RoundToFloat(32.f * FMath::Max(0.92f, ActiveLayout.HudScale)), 30.f, 44.f)));
    }

    RegisterPanelBlocker(BarX, BarY, BarW, BarH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, BarX, BarY, BarW, BarH,
        FLinearColor(0.05f, 0.07f, 0.085f, 0.93f), Accent, Accent, true);

    float X = BarX + 3.f;
    const float PadY = bDevUI ? 2.f : 3.f;
    const float BY = BarY + PadY;
    const float BH = FMath::Max(bDevUI ? 20.f : 24.f, BarH - PadY * 2.f);
    const float BtnScale = bDevUI ? ActiveLayout.HudScale : FMath::Max(0.90f, ActiveLayout.HudScale);
    const float BtnFontScale = FMath::Clamp(BH >= 40.f ? 0.72f : (BH / 46.f), 0.52f, 0.74f);
    const float CtrlW = FMath::Clamp(FMath::RoundToFloat(24.f * BtnScale), 20.f, 38.f);

    auto Btn = [&](const FString& Lbl, float BW, bool bOn, FName Act, const FString& TipT, const FString& Tip1)
    {
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), X, BY, BW, BH, MousePos, bOn, true, Accent))
        {
            HoverTooltipTitle = TipT;
            HoverTooltipLine1 = Tip1;
            HoverTooltipAccent = Accent;
        }
        RegisterClickRect(X, BY, BW, BH, Act);
        X += BW + 3.f;
    };

    const bool bPlayingNow = !St.bUserPaused;
    Btn(TEXT("|<"), CtrlW, false, TEXT("SoundtrackPrev"), TEXT("PREVIOUS TRACK"), TEXT("Jump to previous soundtrack track."));
    Btn(bPlayingNow ? TEXT("||") : TEXT(">"), CtrlW, bPlayingNow, TEXT("SoundtrackPlay"),
        bPlayingNow ? TEXT("PAUSE SOUNDTRACK") : TEXT("PLAY SOUNDTRACK"),
        TEXT("Play or pause the native orchestral soundtrack."));
    Btn(TEXT(">|"), CtrlW, false, TEXT("SoundtrackNext"), TEXT("NEXT TRACK"), TEXT("Skip to next soundtrack track."));

    // Right-side clean native Mode pill (Mix / Orchestral / Cultural) + compact YT overlay toggle
    const FString ModeLbl = Aud->GetModeDisplayLabel();
    const float YtW = FMath::Max(36.f, static_cast<float>(FWW3TacticalHUDHelper::MeasureText(Canvas, TEXT("YT"), BtnFontScale).X) + 14.f);
    const float MinModeW = (St.Mode == EWW3SoundtrackMode::Mix) ? 48.f : ((St.Mode == EWW3SoundtrackMode::Orchestral) ? 74.f : 64.f);
    const float ModeW = FMath::Max(MinModeW, static_cast<float>(FWW3TacticalHUDHelper::MeasureText(Canvas, ModeLbl, BtnFontScale).X) + 16.f);
    const float RightEdge = BarX + BarW - 3.f;
    const float YtX = RightEdge - YtW;
    const float ModeX = YtX - 3.f - ModeW;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, ModeLbl, TEXT(""), ModeX, BY, ModeW, BH, MousePos, St.Mode != EWW3SoundtrackMode::Mix, true, FLinearColor(0.95f, 0.80f, 0.36f)))
    {
        HoverTooltipTitle = FString::Printf(TEXT("SOUNDTRACK STYLE: %s"), *ModeLbl.ToUpper());
        HoverTooltipLine1 = FString::Printf(TEXT("Click to cycle: Mix / Orchestral / %s"), *St.CultName);
        HoverTooltipAccent = FLinearColor(0.95f, 0.80f, 0.36f);
    }
    RegisterClickRect(ModeX, BY, ModeW, BH, TEXT("SoundtrackMode"));

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("YT"), TEXT(""), YtX, BY, YtW, BH, MousePos, St.bVideoExpanded, true, FLinearColor(0.96f, 0.28f, 0.24f)))
    {
        HoverTooltipTitle = TEXT("YOUTUBE VIDEO OVERLAY");
        HoverTooltipLine1 = St.bVideoExpanded ? TEXT("Hide embedded YouTube soundtrack player.") : TEXT("Show embedded YouTube soundtrack player.");
        HoverTooltipAccent = FLinearColor(0.96f, 0.28f, 0.24f);
    }
    RegisterClickRect(YtX, BY, YtW, BH, TEXT("SoundtrackYT"));

    // Center Mood + Track Title readout (pixel-accurate ellipsis via TruncateToWidth)
    const float TextAreaW = FMath::Max(48.f, ModeX - X - 6.f);
    const float FontS = bDevUI
        ? FMath::Clamp(0.64f * ActiveLayout.HudScale, 0.52f, 0.92f)
        : FMath::Clamp(0.68f * FMath::Max(0.85f, ActiveLayout.HudScale), 0.58f, 0.95f);
    const FString RawDisplay = FString::Printf(TEXT("[%s] %s"), *St.MoodTag.ToUpper(), *St.TrackTitle);
    const FString Display = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, RawDisplay, TextAreaW, FontS);
    const FVector2D TxtSz = FWW3TacticalHUDHelper::MeasureText(Canvas, Display, FontS);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Display, X + 3.f, BarY + FMath::Max(1.f, (BarH - static_cast<float>(TxtSz.Y)) * 0.46f), TextCol, FontS);

    // Rich hover tooltip over the title strip
    if (MousePos.X >= X && MousePos.X <= ModeX && MousePos.Y >= BarY && MousePos.Y <= BarY + BarH)
    {
        HoverTooltipTitle = FString::Printf(TEXT("SOUNDTRACK · %s"), *St.MoodTag.ToUpper());
        HoverTooltipLine1 = St.StatusText;
        HoverTooltipLine2 = FString::Printf(TEXT("Heat %.0f%% · Screen %.0f%% · Energy %.0f%% · Style: %s"),
            St.Heat * 100.f, St.ScreenHeat * 100.f, St.Energy * 100.f, *ModeLbl);
        HoverTooltipAccent = Accent;
    }
}

void AWW3HUD::DrawFloatingTacticalBar()
{
    if (!IsDevUIEnabled()) return;
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    AWW3Entity* Primary = PC->GetPrimarySelectedEntity();
    if (!Primary) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float BarX = ActiveCohLayout.CallInStripRect.X;
    const float MaxBarX = ActiveCohLayout.CommandGridRect.X + ActiveCohLayout.CommandGridRect.Z;
    const float BH = FMath::Clamp(FMath::RoundToFloat(26.f * ActiveCohLayout.Scale), 20.f, 40.f);
    const float BarY = ActiveCohLayout.BottomBarRect.Y - BH - FMath::RoundToFloat(34.f * ActiveCohLayout.Scale);
    float X = BarX;
    float CurY = BarY;
    FloatingBarTopY = BarY;

    auto AddPill = [&](const TCHAR* Lbl, float BW, bool bOn, const FLinearColor& Acc, FName Act, int32 Param, const TCHAR* TipT, const TCHAR* Tip1, FName IconKey = NAME_None)
    {
        UTexture2D* PillIcon = IconKey.IsNone() ? nullptr : GetRootedCommandIcon(GM, IconKey, EWW3Category::Infantry);
        const float IconExtraW = PillIcon ? 14.f : 0.f;
        const float ClampedW = FMath::Min(BW + IconExtraW, FMath::Max(44.f, MaxBarX - BarX));
        // Cleanly wrap pills to a second row upward instead of overflowing off the right edge!
        if (X + ClampedW > MaxBarX && X > BarX)
        {
            RegisterPanelBlocker(BarX, CurY, (X - 4.f) - BarX, BH);
            X = BarX;
            CurY -= (BH + 4.f);
            FloatingBarTopY = FMath::Min(FloatingBarTopY, CurY);
        }
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), X, CurY, ClampedW, BH, MousePos, bOn, true, Acc, TEXT(""), 0.f, PillIcon))
        {
            HoverTooltipTitle = TipT; HoverTooltipLine1 = Tip1; HoverTooltipAccent = Acc;
        }
        RegisterClickRect(X, CurY, ClampedW, BH, Act, Param);
        X += ClampedW + 4.f;
    };

    if (Primary->IsBuilding())
    {
        AddPill(Primary->bIsRepairing ? TEXT("REPAIR:ON") : TEXT("REPAIR [O]"), 86.f, Primary->bIsRepairing, FLinearColor(0.28f, 0.92f, 0.48f), TEXT("RepairBld"), 0, TEXT("REPAIR BUILDING [O]"), TEXT("Gradually restores structure integrity (25% cost)."), TEXT("repair"));
        AddPill(TEXT("SELL [V]"), 68.f, Primary->bIsSelling, FLinearColor(0.98f, 0.72f, 0.22f), TEXT("SellBld"), 0, TEXT("SELL BUILDING [V x2]"), TEXT("Deconstructs structure over 3s for 50% cash refund."), TEXT("sell"));
        AddPill(TEXT("DENY POS"), 78.f, false, FLinearColor(0.98f, 0.26f, 0.18f), TEXT("HighStakes"), 2, TEXT("DENY POSITION"), TEXT("Scuttles selected non-HQ structure in a massive blast against nearby enemies."), TEXT("strike"));
        if (Primary->Def.bTunnelNetwork || Primary->Def.bMountainFortress)
        {
            const FWW3TeamState* TS = GM->GetTeamConst(PC->PlayerTeam);
            const int32 Stored = TS ? TS->TunnelStoredUnitKeys.Num() : 0;
            AddPill(*FString::Printf(TEXT("UNLOAD (%d)"), Stored), 90.f, Stored > 0, FLinearColor(0.36f, 0.88f, 0.98f), TEXT("Unload"), 0, TEXT("EXIT TUNNEL NETWORK"), TEXT("Deploy all units stored in your shared underground tunnel network here."), TEXT("tunnel"));
        }
    }
    else if (Primary->Def.bSpy)
    {
        AddPill(TEXT("STEAL $"), 68.f, Primary->ActiveSpyJob == EWW3SpyJob::StealFunds, FLinearColor(0.32f, 0.96f, 0.50f), TEXT("SpyJob"), (int32)EWW3SpyJob::StealFunds, TEXT("SPY: STEAL FUNDS"), TEXT("Right-click enemy HQ to steal 15% cash (max $2000)."), TEXT("econ"));
        AddPill(TEXT("STEAL TECH"), 84.f, Primary->ActiveSpyJob == EWW3SpyJob::StealResearch, FLinearColor(0.36f, 0.86f, 0.98f), TEXT("SpyJob"), (int32)EWW3SpyJob::StealResearch, TEXT("SPY: STEAL RESEARCH"), TEXT("Right-click enemy production/HQ to copy weapon upgrades."), TEXT("upgrade"));
        AddPill(TEXT("SABOTAGE"), 78.f, Primary->ActiveSpyJob == EWW3SpyJob::Sabotage, FLinearColor(0.98f, 0.62f, 0.20f), TEXT("SpyJob"), (int32)EWW3SpyJob::Sabotage, TEXT("SPY: SABOTAGE"), TEXT("Right-click enemy Power/Strike Center to disable it for 75s."), TEXT("sapper"));
        AddPill(TEXT("CAP BLD"), 70.f, Primary->ActiveSpyJob == EWW3SpyJob::CaptureBuilding, FLinearColor(0.98f, 0.82f, 0.24f), TEXT("SpyJob"), (int32)EWW3SpyJob::CaptureBuilding, TEXT("SPY: CAPTURE BUILDING"), TEXT("Seize enemy structure and retain its faction production tech."), TEXT("spy"));
        AddPill(TEXT("HIJACK"), 66.f, Primary->ActiveSpyJob == EWW3SpyJob::HijackUnit, FLinearColor(0.98f, 0.30f, 0.22f), TEXT("SpyJob"), (int32)EWW3SpyJob::HijackUnit, TEXT("SPY: HIJACK VEHICLE/SHIP"), TEXT("Seize enemy tank, warship, or Aircraft Carrier!"), TEXT("spy"));
    }
    else
    {
        if (Primary->Def.Cls == TEXT("dozer"))
        {
            AddPill(TEXT("TUNNEL $600"), 88.f, PC->PendingBuildingKey == TEXT("tunnel"), FLinearColor(0.94f, 0.78f, 0.28f), TEXT("BuildTunnel"), 0, TEXT("BUILD TUNNEL NETWORK ($600)"), TEXT("Shared underground transport network between all friendly tunnels."), TEXT("tunnel"));
            AddPill(TEXT("FORT $2600"), 84.f, PC->PendingBuildingKey == TEXT("fort"), FLinearColor(0.98f, 0.56f, 0.22f), TEXT("BuildFort"), 0, TEXT("MOUNTAIN FORTRESS ($2600)"), TEXT("5000 HP bunker + tunnel hub. Immune to everything except 2 Bunker Buster hits!"), TEXT("fort"));
            AddPill(TEXT("REV:AA $320"), 84.f, false, FLinearColor(0.36f, 0.86f, 0.98f), TEXT("Revetment"), (int32)EWW3RevetmentKind::AntiAir, TEXT("ANTI-AIR REVETMENT ($320)"), TEXT("Sandbag AA position boosting air-defense cover nearby."), TEXT("aa"));
            AddPill(TEXT("REV:AT $320"), 84.f, false, FLinearColor(0.98f, 0.62f, 0.22f), TEXT("Revetment"), (int32)EWW3RevetmentKind::AntiTank, TEXT("ANTI-TANK REVETMENT ($320)"), TEXT("Sandbag AT firing pit fortifying anti-armor squads."), TEXT("at"));
        }
        if (Primary->Def.bDroneCarrier)
        {
            AddPill(TEXT("5x DRONES [E]"), 98.f, PC->CommandMode == EWW3CommandMode::TargetUnitSpecial, FLinearColor(0.98f, 0.56f, 0.16f), TEXT("UnitSpecial"), 0, TEXT("LAUNCH 5x DRONE WAVE"), TEXT("Right-click target area to launch a 5-drone loitering salvo."), TEXT("drone"));
        }
        if (Primary->Def.bAircraftCarrier)
        {
            AddPill(*FString::Printf(TEXT("AIR WING %d/4"), Primary->AirWingPips), 102.f, PC->CommandMode == EWW3CommandMode::TargetUnitSpecial, FLinearColor(0.36f, 0.88f, 0.98f), TEXT("UnitSpecial"), 0, TEXT("LAUNCH CARRIER AIR WING"), TEXT("Right-click anywhere to launch precision carrier jet strike (regenerates 4 pips)."), TEXT("jet"));
        }
        if (Primary->Def.bSubmarine)
        {
            AddPill(TEXT("SONAR PING [E]"), 102.f, false, FLinearColor(0.28f, 0.92f, 1.f), TEXT("UnitSpecial"), 0, TEXT("ACTIVE SONAR PING [E]"), TEXT("Reveals submerged submarines & stealth units within 3400 UU."), TEXT("sub"));
        }
        if (Primary->Def.bEWJammer)
        {
            AddPill(TEXT("EW JAM [E]"), 84.f, false, FLinearColor(0.74f, 0.48f, 1.f), TEXT("UnitSpecial"), 0, TEXT("ELECTRONIC WARFARE JAM [E]"), TEXT("Disables enemy vehicles/aircraft/buildings in 2900 UU for 8s."), TEXT("ew"));
        }
        if (Primary->Def.Category == EWW3Category::Naval && Primary->Def.Key == TEXT("ship"))
        {
            AddPill(TEXT("NAVAL BARRAGE"), 102.f, PC->CommandMode == EWW3CommandMode::TargetUnitSpecial, FLinearColor(0.98f, 0.52f, 0.18f), TEXT("UnitSpecial"), 0, TEXT("NAVAL SHORE BARRAGE [E]"), TEXT("Fires 6 heavy guided naval shells at target shore position."), TEXT("ship"));
        }
        if (Primary->Def.TransportCapacity > 0)
        {
            AddPill(*FString::Printf(TEXT("UNLOAD (%d/%d)"), Primary->CarriedUnitKeys.Num(), Primary->Def.TransportCapacity), 102.f, Primary->CarriedUnitKeys.Num() > 0, FLinearColor(0.32f, 0.92f, 0.56f), TEXT("Unload"), 0, TEXT("UNLOAD TRANSPORT"), TEXT("Deploys all carried troops/vehicles at current position."), TEXT("airlift"));
        }

        AddPill(TEXT("AMBUSH"), 64.f, Primary->Stance == EWW3TacticalStance::Ambush, FLinearColor(0.96f, 0.80f, 0.22f), TEXT("Stance"), (int32)EWW3TacticalStance::Ambush, TEXT("AMBUSH STANCE"), TEXT("+22% opening shot damage from concealment."), TEXT("recon"));
        AddPill(TEXT("SHOOT"), 58.f, Primary->Stance == EWW3TacticalStance::ShootAndScoot, FLinearColor(0.36f, 0.86f, 0.98f), TEXT("Stance"), (int32)EWW3TacticalStance::ShootAndScoot, TEXT("SHOOT & SCOOT"), TEXT("Fires salvo, auto-pops defensive smoke & reverses 65m."), TEXT("jeep"));
        AddPill(TEXT("ARMOR"), 58.f, Primary->Stance == EWW3TacticalStance::Armored, FLinearColor(0.68f, 0.78f, 0.88f), TEXT("Stance"), (int32)EWW3TacticalStance::Armored, TEXT("ARMORED STANCE"), TEXT("Faces frontal armor toward threat (-14% front damage)."), TEXT("tank"));
        AddPill(TEXT("ATK-MOVE [F]"), 86.f, PC->CommandMode == EWW3CommandMode::TargetAttackMove, FLinearColor(0.98f, 0.28f, 0.22f), TEXT("AttackMove"), 0, TEXT("ATTACK-MOVE [F / A]"), TEXT("Units advance and engage enemies along the route (Shift/Alt queues waypoints)."), TEXT("attack_move"));
        AddPill(TEXT("F-FIRE"), 60.f, PC->CommandMode == EWW3CommandMode::TargetForceFire, FLinearColor(1.0f, 0.56f, 0.14f), TEXT("ForceFire"), 0, TEXT("FORCE-FIRE GROUND [CTRL+CLICK]"), TEXT("Bombard a ground location or blind-fire through smoke/fog."), TEXT("force_fire"));
        AddPill(TEXT("GUARD [G]"), 74.f, Primary->bGuardOrder, FLinearColor(0.36f, 0.90f, 0.56f), TEXT("GuardArea"), 0, TEXT("GUARD SECTOR [G]"), TEXT("Click a spot; unit patrols & holds that area."), TEXT("guard"));
        AddPill(*FString::Printf(TEXT("SMOKE(%d)"), Primary->SmokeCharges), 74.f, false, FLinearColor(0.74f, 0.86f, 0.96f), TEXT("PopSmoke"), 0, TEXT("DEFENSIVE SMOKE [K]"), TEXT("Deploys smoke cloud (-45% incoming damage for 14s)."), TEXT("smoke"));
        AddPill(TEXT("REV:REP"), 66.f, false, FLinearColor(0.28f, 0.92f, 0.48f), TEXT("Revetment"), (int32)EWW3RevetmentKind::Repair, TEXT("FIELD REPAIR REVETMENT ($320)"), TEXT("+12 HP/s repair & ammo refill for nearby friendly units."), TEXT("repair"));
        AddPill(TEXT("REV:EW"), 62.f, false, FLinearColor(0.68f, 0.54f, 0.98f), TEXT("Revetment"), (int32)EWW3RevetmentKind::ElectronicWarfare, TEXT("EW JAMMING REVETMENT ($320)"), TEXT("Jams drones & weakens missiles/artillery by -30% in 290m."), TEXT("ew"));

        if (Primary->Def.Category == EWW3Category::Infantry)
        {
            AddPill(TEXT("THERMO $120"), 88.f, Primary->InfantryKit == EWW3InfantryKit::Thermobaric, FLinearColor(0.98f, 0.52f, 0.20f), TEXT("InfKit"), (int32)EWW3InfantryKit::Thermobaric, TEXT("THERMOBARIC BREACHER ($120)"), TEXT("Equips thermobaric rounds effective vs garrisoned & dug-in targets."), TEXT("barrage"));
            AddPill(TEXT("A-DRONE $120"), 92.f, Primary->InfantryKit == EWW3InfantryKit::AntiDrone, FLinearColor(0.42f, 0.86f, 0.98f), TEXT("InfKit"), (int32)EWW3InfantryKit::AntiDrone, TEXT("ANTI-DRONE JAMMER ($120)"), TEXT("Equips counter-UAS optics & EW rifle against drones."), TEXT("drone"));
            AddPill(TEXT("AT-ROCK $120"), 90.f, Primary->InfantryKit == EWW3InfantryKit::AntiTank, FLinearColor(0.96f, 0.78f, 0.26f), TEXT("InfKit"), (int32)EWW3InfantryKit::AntiTank, TEXT("ANTI-TANK ROCKET ($120)"), TEXT("Equips shoulder-fired AT launcher vs enemy armor."), TEXT("at"));
        }
        else if (Primary->Def.Category == EWW3Category::Vehicle && Primary->Def.Cls != TEXT("dozer"))
        {
            AddPill(TEXT("DOZER $250"), 80.f, Primary->VehicleKit == EWW3VehicleKit::DozerBlade, FLinearColor(0.92f, 0.74f, 0.28f), TEXT("VehKit"), (int32)EWW3VehicleKit::DozerBlade, TEXT("DOZER BLADE KIT ($250)"), TEXT("-15% frontal damage on selected vehicles."), TEXT("dozer"));
            AddPill(TEXT("ARMOR $250"), 82.f, Primary->VehicleKit == EWW3VehicleKit::HeavyArmor, FLinearColor(0.92f, 0.74f, 0.28f), TEXT("VehKit"), (int32)EWW3VehicleKit::HeavyArmor, TEXT("HEAVY ARMOR KIT ($250)"), TEXT("+12% max HP & reinforced hull plating."), TEXT("tank"));
            AddPill(TEXT("SLAT $250"), 72.f, Primary->VehicleKit == EWW3VehicleKit::SlatCage, FLinearColor(0.92f, 0.74f, 0.28f), TEXT("VehKit"), (int32)EWW3VehicleKit::SlatCage, TEXT("SLAT CAGE ARMOR ($250)"), TEXT("-25% incoming AT/rocket/drone damage."), TEXT("upgrade"));
            AddPill(TEXT("ROLLER $250"), 84.f, Primary->VehicleKit == EWW3VehicleKit::HeavyMineRoller, FLinearColor(0.92f, 0.74f, 0.28f), TEXT("VehKit"), (int32)EWW3VehicleKit::HeavyMineRoller, TEXT("MINE ROLLER KIT ($250)"), TEXT("+8% max HP & twin steel mine-roller drums."), TEXT("fort"));
            AddPill(TEXT("ROOF:SAM"), 78.f, Primary->RoofTurret == EWW3RoofTurret::SAM, FLinearColor(0.32f, 0.88f, 0.98f), TEXT("RoofTurret"), (int32)EWW3RoofTurret::SAM, TEXT("MODULAR ROOF SAM ($650)"), TEXT("Mounts automated anti-air missile pod on heavy armor."), TEXT("sam"));
        }
    }

    if (X > BarX)
    {
        RegisterPanelBlocker(BarX, CurY, (X - 4.f) - BarX, BH);
    }
}

void AWW3HUD::DrawDoctrinePanel()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float MinTopY = (GM->MatchMode == EWW3MatchMode::TestRange) ? 104.f : 64.f;
    const float MaxBottomY = FloatingBarTopY - 8.f;
    const float PW = FMath::Min(840.f, FMath::Max(620.f, Canvas->ClipX - 24.f));
    const float PH = FMath::Min(548.f, FMath::Max(320.f, MaxBottomY - MinTopY));
    const float PX = FMath::RoundToFloat((Canvas->ClipX - PW) * 0.5f);
    const float PY = FMath::RoundToFloat(FMath::Clamp((Canvas->ClipY - PH) * 0.5f - 12.f, MinTopY, FMath::Max(MinTopY, MaxBottomY - PH)));

    const int32 CurTechTier = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : (T->bTechTotalWar ? 3 : ((T->bTechHeavyGround || T->bTechAirFire) ? 2 : 1));
    const int32 CurGP = TechSys ? TechSys->GetGeneralPoints(PC->PlayerTeam) : T->GeneralPoints;
    const int32 TownsOwned = TownSys ? TownSys->GetTeamTownCount(PC->PlayerTeam) : 0;
    const int32 TownsTotal = TownSys ? TownSys->GetTowns().Num() : 0;

    const FLinearColor IvoryTxt = FLinearColor::FromSRGBColor(FColor(0xF6, 0xF4, 0xEC, 255));
    const FLinearColor GoldTxt  = FLinearColor::FromSRGBColor(FColor(0xFF, 0xE2, 0x7A, 255));
    const FLinearColor CyanTxt  = FLinearColor::FromSRGBColor(FColor(0x8C, 0xE0, 0xFF, 255));
    const FLinearColor GunmetalBg = FLinearColor::FromSRGBColor(FColor(0x11, 0x14, 0x18, 250));
    const FLinearColor BrassBorder = FLinearColor::FromSRGBColor(FColor(0xC8, 0xA8, 0x58, 248));

    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, GunmetalBg, BrassBorder, F->Color, true);
    FWW3TacticalHUDHelper::DrawFactionTopTrim(Canvas, PX, PY, PW, F->Color);
    const FString HeaderTitle = FString::Printf(TEXT("DOCTRINE, TECH & COMMANDER PERKS  //  %s  (%s)"), *F->Name.ToUpper(), *AWW3GameMode::GetBlocDisplayName(F->Bloc).ToUpper());
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, HeaderTitle, PW - 64.f, 1.00f), PX + 16.f, PY + 9.f, GoldTxt, 1.00f);
    const FString TelemetryLine = FString::Printf(TEXT("TECH TIER %d/3  |  GENERAL POINTS: %d  |  TOWNS: %d/%d  |  BP: %.0f  |  FUNDS: $%.0f"),
        CurTechTier, CurGP, TownsOwned, TownsTotal, T->BattlePoints, T->Funds);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TelemetryLine, PW - 64.f, 0.82f),
        PX + 16.f, PY + 31.f, CyanTxt, 0.82f);

    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 36.f, PY + 9.f, 26.f, 26.f, MousePos, false, true, FLinearColor(0.98f, 0.34f, 0.26f));
    RegisterClickRect(PX + PW - 36.f, PY + 9.f, 26.f, 26.f, TEXT("DoctrineToggle"));

    // Force Commander Strip
    float Y = PY + 52.f;
    const FLinearColor CmdrCol = T->bCommanderLost ? FLinearColor(1.00f, 0.34f, 0.28f, 1.f) : FLinearColor::FromSRGBColor(FColor(0x78, 0xF5, 0x8C, 255));
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX + 14.f, Y, PW - 28.f, 38.f, FLinearColor::FromSRGBColor(FColor(0x18, 0x1D, 0x24, 245)));
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX + 14.f, Y, 3.f, 38.f, BrassBorder);
    const FString CmdrHead = FString::Printf(TEXT("FORCE COMMANDER: %s (%s)  —  %s"), *F->Commander.Name.ToUpper(), *F->Commander.Title, T->bCommanderLost ? TEXT("KIA (LOST)") : TEXT("ACTIVE"));
    const FString CmdrSub  = FString::Printf(TEXT("Passive: %s  |  Last Stand [E]: %s"), *F->Commander.PassiveDesc, *F->Commander.LastStandName);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, CmdrHead, PW - 48.f, 0.82f), PX + 24.f, Y + 3.f, CmdrCol, 0.82f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, CmdrSub, PW - 48.f, 0.78f), PX + 24.f, Y + 19.f, IvoryTxt, 0.78f);

    // Asymmetric Tech Ladder (T1 -> Dual T2 Forks $1200/$1400 -> Total War T3 $2400)
    Y += 42.f;
    const FString LadderTitle = TEXT("TECH LADDER:  T1 BASE  ->  T2 FORKS: HEAVY GROUND / AIR-DRONES-FIRE ($1200/$1400)  ->  T3 TOTAL WAR ($2400)");
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, LadderTitle, PW - 32.f, 0.76f), PX + 16.f, Y, GoldTxt, 0.76f);
    Y += 16.f;
    const float TW = (PW - 44.f) / 3.f;
    const float TW4 = (PW - 50.f) / 4.f;
    const bool bHasFactory = GM->HasBuilding(PC->PlayerTeam, TEXT("factory"));
    const int32 T2Towns = TownSys ? TownSys->GetTeamTownCountAtOrAboveTier(PC->PlayerTeam, EWW3TownTier::LogisticsTown) : 0;
    const bool bT2Prereq = bHasFactory || T2Towns > 0;
    const bool bHasAirfield = GM->HasBuilding(PC->PlayerTeam, TEXT("airfield"));
    const int32 T3Towns = TownSys ? TownSys->GetTeamTownCountAtOrAboveTier(PC->PlayerTeam, EWW3TownTier::RegionalHub) : 0;
    const bool bT3Prereq = bHasAirfield || T3Towns > 0;

    const bool bHasHeavyFork = TechSys ? TechSys->HasTechHeavyGround(PC->PlayerTeam) : T->bTechHeavyGround;
    const bool bHasAirFork   = TechSys ? TechSys->HasTechAirFire(PC->PlayerTeam) : T->bTechAirFire;
    const int32 NextForkCost = TechSys
        ? TechSys->GetNextTechForkCost(PC->PlayerTeam)
        : ((bHasHeavyFork || bHasAirFork) ? UWW3TechAndPerkSubsystem::TechTier2SecondForkCost : UWW3TechAndPerkSubsystem::TechTier2Cost);

    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("T1: FIELD OPS"), TEXT("ACTIVE — BASE TIER"), PX + 16.f, Y, TW4, 40.f, MousePos, CurTechTier >= 1, false, FLinearColor(0.45f, 0.90f, 0.58f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("hq")));

    const bool bHeavyCan = !bHasHeavyFork && bT2Prereq && (T->Funds >= NextForkCost);
    const FString HeavySub = bHasHeavyFork
        ? TEXT("UNLOCKED (+10% HP)")
        : (bT2Prereq ? FString::Printf(TEXT("$%d ($1200/$1400)"), NextForkCost) : FString::Printf(TEXT("$%d · NEED FAC/T2"), NextForkCost));
    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("HEAVY GROUND"), HeavySub, PX + 22.f + TW4, Y, TW4, 40.f, MousePos, bHasHeavyFork, bHeavyCan, GoldTxt, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("tank"))))
    {
        HoverTooltipTitle = FString::Printf(TEXT("T2 FORK: HEAVY GROUND ($%d)"), NextForkCost);
        HoverTooltipLine1 = TEXT("+10% Tank & APC HP and unlocks Tech Tier 2 heavy armor.");
        HoverTooltipLine2 = bHasHeavyFork ? TEXT("Unlocked.") : (bT2Prereq ? TEXT("Click to unlock Heavy Ground ($1200 first / $1400 second).") : TEXT("Requires War Factory or T2 Logistics Town."));
        HoverTooltipAccent = GoldTxt;
    }
    RegisterClickRect(PX + 22.f + TW4, Y, TW4, 40.f, TEXT("TechFork"), 0);

    const bool bAirCan = !bHasAirFork && bT2Prereq && (T->Funds >= NextForkCost);
    const FString AirSub = bHasAirFork
        ? TEXT("UNLOCKED (+10% RNG)")
        : (bT2Prereq ? FString::Printf(TEXT("$%d ($1200/$1400)"), NextForkCost) : FString::Printf(TEXT("$%d · NEED FAC/T2"), NextForkCost));
    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("AIR/DRONES/FIRE"), AirSub, PX + 28.f + TW4 * 2.f, Y, TW4, 40.f, MousePos, bHasAirFork, bAirCan, CyanTxt, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("jet"))))
    {
        HoverTooltipTitle = FString::Printf(TEXT("T2 FORK: AIR / DRONES / FIRE ($%d)"), NextForkCost);
        HoverTooltipLine1 = TEXT("+10% Air, Artillery & Drone range and unlocks Tech Tier 2 firepower.");
        HoverTooltipLine2 = bHasAirFork ? TEXT("Unlocked.") : (bT2Prereq ? TEXT("Click to unlock Air/Drones/Fire ($1200 first / $1400 second).") : TEXT("Requires War Factory or T2 Logistics Town."));
        HoverTooltipAccent = CyanTxt;
    }
    RegisterClickRect(PX + 28.f + TW4 * 2.f, Y, TW4, 40.f, TEXT("TechFork"), 1);

    const bool bT3Done = (CurTechTier >= 3 || T->bTechTotalWar);
    const bool bHasT2Fork = (CurTechTier >= 2 || bHasHeavyFork || bHasAirFork);
    const bool bT3Can = !bT3Done && bHasT2Fork && bT3Prereq && (T->Funds >= UWW3TechAndPerkSubsystem::TechTier3Cost);
    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("TOTAL WAR"), bT3Done ? TEXT("ACTIVE") : (bHasT2Fork && bT3Prereq ? TEXT("$2400 — UNLOCK") : TEXT("$2400 · NEED T2+HUB")), PX + 34.f + TW4 * 3.f, Y, TW4, 40.f, MousePos, bT3Done, bT3Can, FLinearColor(1.00f, 0.42f, 0.30f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("uplink"))))
    {
        HoverTooltipTitle = TEXT("TIER 3: TOTAL WAR ($2400)");
        HoverTooltipLine1 = TEXT("Prerequisite: Any T2 Fork + (Airfield OR >=1 Tier 3 Regional Hub).");
        HoverTooltipLine2 = bT3Done ? TEXT("Unlocked.") : ((bHasT2Fork && bT3Prereq) ? TEXT("Click to unlock Tier 3 super-units, Postures & Battle Plans.") : TEXT("LOCKED: Requires T2 Fork + Airfield or T3 Regional Hub."));
        HoverTooltipAccent = FLinearColor(1.00f, 0.42f, 0.30f, 1.f);
    }
    RegisterClickRect(PX + 34.f + TW4 * 3.f, Y, TW4, 40.f, TEXT("TechTier"), 3);

    // Bloc Momentum Doctrine Track (100/220/380 BP) + Develop Town + Nation Signature
    Y += 44.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TERRITORIAL ECONOMY & BLOC DOCTRINE  (100/220/380 BP)"), PX + 16.f, Y, GoldTxt, 0.78f);
    Y += 16.f;
    const FString NextDoc = (T->BlocDoctrineLevel < 3) ? AWW3GameMode::GetBlocDoctrineStepName(F->Bloc, T->BlocDoctrineLevel + 1) : TEXT("R3 MASTERED");
    const int32 NextBP = (T->BlocDoctrineLevel == 0) ? 100 : (T->BlocDoctrineLevel == 1 ? 220 : 380);
    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, NextDoc, T->BlocDoctrineLevel < 3 ? FString::Printf(TEXT("%d BP"), NextBP) : TEXT("MAX (380 BP)"), PX + 16.f, Y, TW, 38.f, MousePos, T->BlocDoctrineLevel >= 3, T->BlocDoctrineLevel < 3 && T->BattlePoints >= NextBP, F->Color, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("perk"))))
    {
        HoverTooltipTitle = TEXT("BLOC DOCTRINE PROGRESSION");
        HoverTooltipLine1 = FString::Printf(TEXT("Rank %d/3 — Thresholds: 100 / 220 / 380 BP (Current: %.0f BP)."), T->BlocDoctrineLevel, T->BattlePoints);
        HoverTooltipLine2 = T->BlocDoctrineLevel < 3 ? FString::Printf(TEXT("Next: %s (%d BP)."), *NextDoc, NextBP) : TEXT("All 3 Bloc Doctrine ranks mastered.");
        HoverTooltipAccent = F->Color;
    }
    RegisterClickRect(PX + 16.f, Y, TW, 38.f, TEXT("BlocDoc"), 0);

    int32 LowestTownId = INDEX_NONE;
    EWW3TownTier LowestTier = EWW3TownTier::RegionalHub;
    int32 LowestUpgradeCost = 0;
    if (TownSys)
    {
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (TR.OwnerTeam == PC->PlayerTeam && !TR.bRazed && !TR.bUpgrading &&
                (TR.Tier == EWW3TownTier::Outpost || TR.Tier == EWW3TownTier::LogisticsTown))
            {
                if (LowestTownId == INDEX_NONE || static_cast<uint8>(TR.Tier) < static_cast<uint8>(LowestTier))
                {
                    LowestTownId = TR.TownId;
                    LowestTier = TR.Tier;
                    LowestUpgradeCost = UWW3TownEconomySubsystem::GetNextUpgradeCost(TR.Tier);
                }
            }
        }
    }
    if (LowestTownId != INDEX_NONE)
    {
        const FString DevSub = FString::Printf(TEXT("T%d->T%d ($%d)"), static_cast<int32>(LowestTier), static_cast<int32>(LowestTier) + 1, LowestUpgradeCost);
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DEVELOP TOWN"), DevSub, PX + 22.f + TW, Y, TW, 38.f, MousePos, false, T->Funds >= LowestUpgradeCost, FLinearColor(0.38f, 0.96f, 0.58f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("depot"))))
        {
            HoverTooltipTitle = TEXT("DEVELOP TERRITORIAL TOWN");
            HoverTooltipLine1 = FString::Printf(TEXT("Upgrades your lowest-tier owned town to T%d ($%d)."), static_cast<int32>(LowestTier) + 1, LowestUpgradeCost);
            HoverTooltipLine2 = TEXT("Increases town $/s income, supply radius, HP & unlocks Tech Tier 2/3.");
            HoverTooltipAccent = FLinearColor(0.38f, 0.96f, 0.58f, 1.f);
        }
        RegisterClickRect(PX + 22.f + TW, Y, TW, 38.f, TEXT("UpgradeTown"), LowestTownId, FVector::ZeroVector, FName(*FString::FromInt(LowestTownId)));
    }
    else
    {
        const bool bAllMaxed = (TownsOwned > 0);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DEVELOP TOWN"), bAllMaxed ? TEXT("MAX / UPGRADING") : TEXT("BLOC FALLBACK ($1400)"), PX + 22.f + TW, Y, TW, 38.f, MousePos, bAllMaxed, !bAllMaxed && T->BlocEconBuilt < 4 && T->Funds >= 1400.f, FLinearColor(0.38f, 0.96f, 0.58f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("econ")));
        RegisterClickRect(PX + 22.f + TW, Y, TW, 38.f, TEXT("BlocEcon"), 0);
    }

    const float SigCdFrac = (T->BlocSignatureCooldown > 0.f) ? FMath::Clamp(T->BlocSignatureCooldown / 75.f, 0.f, 1.f) : 0.f;
    const bool bSigReady = (T->BlocSignatureCooldown <= 0.f && T->Funds >= F->BlocSignatureCost);
    const FString SigSub = (T->BlocSignatureCooldown > 0.f) ? FString::Printf(TEXT("%.0fs"), T->BlocSignatureCooldown) : FString::Printf(TEXT("$%d"), F->BlocSignatureCost);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, F->BlocSignatureName.Left(20), SigSub, PX + 28.f + TW * 2.f, Y, TW, 38.f, MousePos, false, bSigReady, FLinearColor(1.00f, 0.66f, 0.24f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("strike")), FString(), FLinearColor::White, FString(), SigCdFrac, bSigReady);
    RegisterClickRect(PX + 28.f + TW * 2.f, Y, TW, 38.f, TEXT("BlocSig"), 0);

    // 4-Slot Asymmetric Bloc Upgrades Row ($900 T2 / $1400 T3)
    Y += 42.f;
    const uint8 BlocIdx = TechSys ? TechSys->GetTeamBlocIndex(PC->PlayerTeam) : static_cast<uint8>(F->Bloc);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("BLOC UPGRADES  (%s)"), *AWW3GameMode::GetBlocDisplayName(F->Bloc).ToUpper()), PX + 16.f, Y, GoldTxt, 0.78f);
    Y += 16.f;
    if (TechSys)
    {
        const TArray<FWW3BlocUpgradeSpec> BlocUpgrades = TechSys->GetBlocUpgradesForBloc(BlocIdx);
        const int32 ShowUpg = FMath::Min(BlocUpgrades.Num(), 4);
        const float UpgGap = 6.f;
        const float UpgW = (PW - 32.f - UpgGap * 3.f) / 4.f;
        for (int32 ui = 0; ui < ShowUpg; ++ui)
        {
            const FWW3BlocUpgradeSpec& Upg = BlocUpgrades[ui];
            const bool bOwned = TechSys->HasBlocUpgrade(PC->PlayerTeam, Upg.Id);
            const bool bTierOk = (CurTechTier >= Upg.RequiredTechTier);
            const bool bCanBuy = !bOwned && bTierOk && (T->Funds >= Upg.Cost);
            const FString StateSub = bOwned ? TEXT("[OWNED]") : FString::Printf(TEXT("$%d"), Upg.Cost);
            const FString TierTag = (!bOwned && !bTierOk) ? FString::Printf(TEXT("[T%d]"), Upg.RequiredTechTier) : FString();
            const float UX = PX + 16.f + ui * (UpgW + UpgGap);
            const FLinearColor UpgCol = bOwned ? FLinearColor(0.38f, 0.96f, 0.58f) : GoldTxt;
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Upg.DisplayName.Left(18), StateSub, UX, Y, UpgW, 38.f, MousePos, bOwned, bCanBuy, UpgCol, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("upgrade")), FString(), FLinearColor::White, TierTag))
            {
                HoverTooltipTitle = FString::Printf(TEXT("%s  [T%d · $%d]"), *Upg.DisplayName.ToUpper(), Upg.RequiredTechTier, Upg.Cost);
                HoverTooltipLine1 = Upg.Description;
                HoverTooltipLine2 = bOwned ? TEXT("[OWNED] Active for all matching units.") : (bTierOk ? FString::Printf(TEXT("Click to research ($%d)."), Upg.Cost) : FString::Printf(TEXT("LOCKED: Requires Tech Tier %d."), Upg.RequiredTechTier));
                HoverTooltipAccent = UpgCol;
            }
            RegisterClickRect(UX, Y, UpgW, 38.f, TEXT("BlocUpgrade"), ui, FVector::ZeroVector, Upg.Id);
        }
    }

    // Asymmetric Commander Perks (up to 6 visible compact buttons from UWW3TechAndPerkSubsystem)
    Y += 42.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("COMMANDER PERKS  (GENERAL POINTS: %d)"), CurGP), PX + 16.f, Y, CyanTxt, 0.78f);
    Y += 16.f;
    if (TechSys)
    {
        const TArray<FWW3CommanderPerkDef> Perks = TechSys->GetAvailablePerksForTeam(PC->PlayerTeam);
        const int32 ShowPerks = FMath::Min(Perks.Num(), 6);
        const float PerkGap = 5.f;
        const float PerkW = (PW - 32.f - PerkGap * 5.f) / 6.f;
        for (int32 pi = 0; pi < ShowPerks; ++pi)
        {
            const FWW3CommanderPerkDef& Perk = Perks[pi];
            const bool bUnlocked = TechSys->HasPerk(PC->PlayerTeam, Perk.PerkId);
            const float CdRem = TechSys->GetPerkCooldownRemaining(PC->PlayerTeam, Perk.PerkId);
            FString StateLbl;
            bool bHi = false;
            bool bEn = false;
            if (!bUnlocked)
            {
                StateLbl = FString::Printf(TEXT("GP:%d"), Perk.GeneralPointCost);
                bEn = (CurGP >= Perk.GeneralPointCost) && (CurTechTier >= Perk.RequiredTechTier);
            }
            else if (Perk.bPassive)
            {
                StateLbl = TEXT("PASSIVE");
                bHi = true;
                bEn = false;
            }
            else if (CdRem > 0.1f)
            {
                StateLbl = FString::Printf(TEXT("CD %.0fs"), CdRem);
                bHi = false;
                bEn = false;
            }
            else
            {
                StateLbl = TEXT("READY");
                bHi = true;
                bEn = (T->Funds >= Perk.ActivationFundsCost);
            }

            const float BX = PX + 16.f + pi * (PerkW + PerkGap);
            const FLinearColor PerkCol = Perk.bPassive ? FLinearColor(0.42f, 0.94f, 0.62f) : FLinearColor(1.00f, 0.70f, 0.30f);
            const FString PerkTierTag = (!bUnlocked && CurTechTier < Perk.RequiredTechTier) ? FString::Printf(TEXT("[T%d]"), Perk.RequiredTechTier) : FString();
            const float PerkCdFrac = (bUnlocked && !Perk.bPassive && CdRem > 0.1f) ? FMath::Clamp(CdRem / FMath::Max(1.f, Perk.CooldownSec), 0.f, 1.f) : 0.f;
            const bool bPerkPulseReady = (bUnlocked && !Perk.bPassive && CdRem <= 0.1f && bEn);
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Perk.DisplayName.Left(16), StateLbl, BX, Y, PerkW, 44.f, MousePos, bHi, bEn, PerkCol, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("perk")), FString(), FLinearColor::White, PerkTierTag, PerkCdFrac, bPerkPulseReady))
            {
                HoverTooltipTitle = FString::Printf(TEXT("%s  [T%d · GP:%d]"), *Perk.DisplayName.ToUpper(), Perk.RequiredTechTier, Perk.GeneralPointCost);
                HoverTooltipLine1 = Perk.Description;
                HoverTooltipLine2 = bUnlocked
                    ? (Perk.bPassive ? TEXT("Passive perk active for your entire army.") : (CdRem > 0.1f ? FString::Printf(TEXT("Recharging: %.0fs remaining."), CdRem) : TEXT("Click to activate at camera tactical focus.")))
                    : FString::Printf(TEXT("Click to unlock (%d GP, requires Tech Tier %d)."), Perk.GeneralPointCost, Perk.RequiredTechTier);
                HoverTooltipAccent = PerkCol;
            }
            RegisterClickRect(BX, Y, PerkW, 44.f, TEXT("CommanderPerk"), static_cast<int32>(Perk.PerkId), FVector::ZeroVector, FName(*FString::FromInt(static_cast<int32>(Perk.PerkId))));
        }
    }

    // Strategic Postures (Tier 3) + Permanent Battle Plans (DeepStrikeDoctrine / TotalMobilization)
    Y += 48.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("STRATEGIC POSTURES & BATTLE PLANS  (TIER 3)"), PX + 16.f, Y, IvoryTxt, 0.78f);
    Y += 16.f;
    const float SW = (PW - 56.f) / 5.f;
    const bool bT3Unlocked = (CurTechTier >= 3 || T->bTechTotalWar);
    const FString T3Tag = bT3Unlocked ? FString() : TEXT("[T3]");
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("BLITZ"), TEXT("+15% SPD"), PX + 16.f, Y, SW, 36.f, MousePos, T->ActivePosture == EWW3StrategicPosture::Blitz, bT3Unlocked, FLinearColor(1.00f, 0.62f, 0.22f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("tank")), FString(), FLinearColor::White, T3Tag);
    RegisterClickRect(PX + 16.f, Y, SW, 36.f, TEXT("Posture"), static_cast<int32>(EWW3StrategicPosture::Blitz));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("HOLD LINE"), TEXT("-18% DMG"), PX + 22.f + SW, Y, SW, 36.f, MousePos, T->ActivePosture == EWW3StrategicPosture::HoldTheLine, bT3Unlocked, CyanTxt, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("hold")), FString(), FLinearColor::White, T3Tag);
    RegisterClickRect(PX + 22.f + SW, Y, SW, 36.f, TEXT("Posture"), static_cast<int32>(EWW3StrategicPosture::HoldTheLine));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DEEP STRIKE"), TEXT("+25% CD"), PX + 28.f + SW * 2.f, Y, SW, 36.f, MousePos, T->ActivePosture == EWW3StrategicPosture::DeepStrike, bT3Unlocked, FLinearColor(1.00f, 0.40f, 0.30f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("barrage")), FString(), FLinearColor::White, T3Tag);
    RegisterClickRect(PX + 28.f + SW * 2.f, Y, SW, 36.f, TEXT("Posture"), static_cast<int32>(EWW3StrategicPosture::DeepStrike));

    const bool bPlanOpen = bT3Unlocked && (T->PermanentPlan == EWW3BattlePlan::None);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DEEP-STRIKE"), T->PermanentPlan == EWW3BattlePlan::DeepStrikeDoctrine ? TEXT("COMMITTED") : TEXT("+18% Air/Arty"), PX + 34.f + SW * 3.f, Y, SW, 36.f, MousePos, T->PermanentPlan == EWW3BattlePlan::DeepStrikeDoctrine, bPlanOpen, FLinearColor(1.00f, 0.56f, 0.28f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("strike")), FString(), FLinearColor::White, T3Tag);
    RegisterClickRect(PX + 34.f + SW * 3.f, Y, SW, 36.f, TEXT("BattlePlan"), static_cast<int32>(EWW3BattlePlan::DeepStrikeDoctrine));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("TOTAL MOBIL"), T->PermanentPlan == EWW3BattlePlan::TotalMobilization ? TEXT("COMMITTED") : TEXT("+25% Prod"), PX + 40.f + SW * 4.f, Y, SW, 36.f, MousePos, T->PermanentPlan == EWW3BattlePlan::TotalMobilization, bPlanOpen, FLinearColor(0.38f, 0.96f, 0.60f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("barracks")), FString(), FLinearColor::White, T3Tag);
    RegisterClickRect(PX + 40.f + SW * 4.f, Y, SW, 36.f, TEXT("BattlePlan"), static_cast<int32>(EWW3BattlePlan::TotalMobilization));

    // High-Stakes Orders + All 5 General's Powers Quick-Arm Row
    Y += 40.f;
    const FString OrdersHeader = TEXT("HIGH-STAKES ORDERS & POWERS  [C] AIRBORNE | [B] BARRAGE | [Y] REPAIR | [N] BUSTER | [J] NATION");
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, OrdersHeader, PW - 32.f, 0.76f), PX + 16.f, Y, GoldTxt, 0.76f);
    Y += 16.f;
    const float RowGap = 4.f;
    const float GW = (PW - 32.f - RowGap * 6.f) / 7.f;
    const float GH = FMath::Clamp((PY + PH - 10.f) - Y, 34.f, 42.f);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SURGE"), TEXT("2x 30s"), PX + 16.f, Y, GW, GH, MousePos, T->SurgeProdTimer > 0.f, T->SurgeProdTimer <= 0.f && T->SurgeRetoolTimer <= 0.f, GoldTxt, TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("factory")));
    RegisterClickRect(PX + 16.f, Y, GW, GH, TEXT("HighStakes"), 0);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("+$2000"), TEXT("-50% 60s"), PX + 16.f + (GW + RowGap) * 1.f, Y, GW, GH, MousePos, T->EmergencyFundPenaltyTimer > 0.f, T->EmergencyFundPenaltyTimer <= 0.f, FLinearColor(0.38f, 0.96f, 0.56f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("econ")));
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 1.f, Y, GW, GH, TEXT("HighStakes"), 1);
    const float AirborneCdFrac = (T->AirborneCooldown > 0.f) ? FMath::Clamp(T->AirborneCooldown / 95.f, 0.f, 1.f) : 0.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("AIRBORNE"), T->AirborneCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->AirborneCooldown) : TEXT("READY"), PX + 16.f + (GW + RowGap) * 2.f, Y, GW, GH, MousePos, PC->CommandMode == EWW3CommandMode::TargetAirborneDrop, T->AirborneCooldown <= 0.f, CyanTxt, TEXT("C"), 0.f, GetRootedCommandIcon(GM, TEXT("airlift")), FString(), FLinearColor::White, FString(), AirborneCdFrac, T->AirborneCooldown <= 0.f);
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 2.f, Y, GW, GH, TEXT("Airborne"), 0);
    const float DocBarrageCdFrac = (T->GeneralPowerCooldown > 0.f) ? FMath::Clamp(T->GeneralPowerCooldown / 70.f, 0.f, 1.f) : 0.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("BARRAGE"), T->GeneralPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->GeneralPowerCooldown) : TEXT("READY"), PX + 16.f + (GW + RowGap) * 3.f, Y, GW, GH, MousePos, PC->CommandMode == EWW3CommandMode::TargetGeneralPower, T->GeneralPowerCooldown <= 0.f, FLinearColor(1.00f, 0.56f, 0.22f), TEXT("B"), 0.f, GetRootedCommandIcon(GM, TEXT("barrage")), FString(), FLinearColor::White, FString(), DocBarrageCdFrac, T->GeneralPowerCooldown <= 0.f);
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 3.f, Y, GW, GH, TEXT("GenPower"), 0);
    const float RepairCdFrac = (T->RepairPowerCooldown > 0.f) ? FMath::Clamp(T->RepairPowerCooldown / 80.f, 0.f, 1.f) : 0.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("REPAIR"), T->RepairPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->RepairPowerCooldown) : TEXT("READY"), PX + 16.f + (GW + RowGap) * 4.f, Y, GW, GH, MousePos, PC->CommandMode == EWW3CommandMode::TargetAreaRepair, T->RepairPowerCooldown <= 0.f, FLinearColor(0.38f, 0.96f, 0.56f), TEXT("Y"), 0.f, GetRootedCommandIcon(GM, TEXT("repair")), FString(), FLinearColor::White, FString(), RepairCdFrac, T->RepairPowerCooldown <= 0.f);
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 4.f, Y, GW, GH, TEXT("AreaRepair"), 0);
    const float BusterCdFrac = (T->BunkerBusterCooldown > 0.f) ? FMath::Clamp(T->BunkerBusterCooldown / 120.f, 0.f, 1.f) : 0.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("B.BUSTER"), T->BunkerBusterCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->BunkerBusterCooldown) : TEXT("READY"), PX + 16.f + (GW + RowGap) * 5.f, Y, GW, GH, MousePos, PC->CommandMode == EWW3CommandMode::TargetBunkerBuster, T->BunkerBusterCooldown <= 0.f, FLinearColor(1.00f, 0.36f, 0.24f), TEXT("N"), 0.f, GetRootedCommandIcon(GM, TEXT("strike")), FString(), FLinearColor::White, FString(), BusterCdFrac, T->BunkerBusterCooldown <= 0.f);
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 5.f, Y, GW, GH, TEXT("BunkerBuster"), 0);
    const float NationCdFrac = (T->NationPowerCooldown > 0.f) ? FMath::Clamp(T->NationPowerCooldown / 110.f, 0.f, 1.f) : 0.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NATION"), T->NationPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->NationPowerCooldown) : TEXT("READY"), PX + 16.f + (GW + RowGap) * 6.f, Y, GW, GH, MousePos, PC->CommandMode == EWW3CommandMode::TargetNationPower, T->NationPowerCooldown <= 0.f, F->Color, TEXT("J"), 0.f, GetRootedCommandIcon(GM, TEXT("hero")), FString(), FLinearColor::White, FString(), NationCdFrac, T->NationPowerCooldown <= 0.f);
    RegisterClickRect(PX + 16.f + (GW + RowGap) * 6.f, Y, GW, GH, TEXT("NationPower"), 0);
}

void AWW3HUD::DrawAutoBuildPanel()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!T) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float PW = 300.f, PH = 264.f;
    const float TestRangeOffset = (GM->MatchMode == EWW3MatchMode::TestRange) ? 356.f : 0.f;
    const float PX = FMath::Max(10.f, Canvas->ClipX - PW - 10.f - TestRangeOffset);
    const float PY = FMath::Min(bShowExtraToolsRow ? 92.f : 68.f, FMath::Max(58.f, FloatingBarTopY - 8.f - PH));
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.065f, 0.95f), FLinearColor(0.38f, 0.56f, 0.50f, 0.92f), F ? F->Color : FLinearColor(0.32f, 0.92f, 0.58f, 1.f), true);
    FWW3TacticalHUDHelper::DrawFactionTopTrim(Canvas, PX, PY, PW, F ? F->Color : FLinearColor(0.32f, 0.92f, 0.58f, 1.f));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("AUTO-BUILD TARGETS [U]"), PW - 48.f, 0.78f), PX + 12.f, PY + 10.f, FLinearColor(0.45f, 0.94f, 0.68f, 1.f), 0.78f);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 30.f, PY + 8.f, 22.f, 22.f, MousePos, false, true, FLinearColor(0.96f, 0.30f, 0.22f));
    RegisterClickRect(PX + PW - 30.f, PY + 8.f, 22.f, 22.f, TEXT("AutoBuildToggle"));

    static const FName Keys[6] = { TEXT("inf"), TEXT("at"), TEXT("tank"), TEXT("arty"), TEXT("aa"), TEXT("heli") };
    static const TCHAR* Labels[6] = { TEXT("Riflemen"), TEXT("Anti-Tank"), TEXT("Main Battle Tank"), TEXT("Artillery"), TEXT("Mobile AA"), TEXT("Attack Heli") };

    float Y = PY + 42.f;
    for (int32 i = 0; i < 6; ++i)
    {
        const int32 Cur = T->AutoBuildTargets.FindRef(Keys[i]);
        const int32 Have = GM->CountUnits(PC->PlayerTeam, Keys[i]);
        const FString RowText = FString::Printf(TEXT("%s (%d / %d)"), Labels[i], Have, Cur);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, RowText, PW - 92.f, 0.72f), PX + 12.f, Y + 6.f, FLinearColor(0.88f, 0.92f, 0.90f, 1.f), 0.72f);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("-"), TEXT(""), PX + PW - 72.f, Y + 2.f, 26.f, 24.f, MousePos, false, Cur > 0, FLinearColor(0.92f, 0.44f, 0.24f));
        RegisterClickRect(PX + PW - 72.f, Y + 2.f, 26.f, 24.f, TEXT("AutoBuildDelta"), -(i + 1));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("+"), TEXT(""), PX + PW - 40.f, Y + 2.f, 26.f, 24.f, MousePos, false, true, FLinearColor(0.30f, 0.92f, 0.50f));
        RegisterClickRect(PX + PW - 40.f, Y + 2.f, 26.f, 24.f, TEXT("AutoBuildDelta"), +(i + 1));
        Y += 34.f;
    }
}

void AWW3HUD::DrawTestRangeConsole()
{
    const bool bDevUI = IsDevUIEnabled();
    if (!bDevUI) return;
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    // Director LAB tab (1) is DevTools-only; keep player TestRangePanel on SPAWN / AI / GOD.
    if (!bDevUI && GM->TestRangeTab == 1)
    {
        GM->TestRangeTab = 0;
    }

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // ---- A. TOP-CENTER SIDE SWITCHER (+ DIRECTOR BAR when DevTools -WW3Dev is active) ----
    const FWW3FactionDef* BF = GM->GetTeamFaction(0);
    const FWW3FactionDef* RF = GM->GetTeamFaction(1);
    const float ViewportW = FMath::Max(320.f, static_cast<float>(Canvas->ClipX));
    const float DesiredDirW = bDevUI ? 608.f : 249.f;
    const float DirW = FMath::Min(DesiredDirW, FMath::Max(220.f, ViewportW - 20.f));
    const float DirH = 34.f;
    const float MaxLeftZone = FMath::Max(DirW + 20.f, ViewportW - 420.f);
    const float DirX = FMath::Max(10.f, FMath::Clamp((MaxLeftZone - DirW) * 0.5f + 10.f, 10.f, FMath::Max(10.f, ViewportW - 420.f - DirW)));
    const float DirY = TopCenterBannerY;
    const FLinearColor ActiveCol = (PC->PlayerTeam == 0) ? FLinearColor(0.24f, 0.78f, 0.98f, 1.f) : FLinearColor(0.98f, 0.28f, 0.22f, 1.f);
    RegisterPanelBlocker(DirX, DirY, DirW, DirH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, DirX, DirY, DirW, DirH, FLinearColor(0.03f, 0.045f, 0.065f, 0.94f), ActiveCol, ActiveCol, true);
    TopCenterBannerY += DirH + 6.f;

    float DX = DirX + 6.f;
    const float DY = DirY + 5.f;
    auto DirBtn = [&](float W, const TCHAR* Lbl, bool bOn, const FLinearColor& Acc, FName Act, int32 P, const TCHAR* TipT, const TCHAR* Tip1)
    {
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), DX, DY, W, 24.f, MousePos, bOn, true, Acc))
        {
            HoverTooltipTitle = TipT; HoverTooltipLine1 = Tip1; HoverTooltipAccent = Acc;
        }
        RegisterClickRect(DX, DY, W, 24.f, Act, P);
        DX += W + 5.f;
    };

    DirBtn(116.f, *FString::Printf(TEXT("BLUE: %s"), BF ? *BF->Key.ToString() : TEXT("IR")), PC->PlayerTeam == 0, FLinearColor(0.24f, 0.78f, 0.98f), TEXT("TRCmdSide"), 0, TEXT("COMMAND BLUE FACTION [F1]"), TEXT("Take direct command of Blue units, powers, doctrine & superweapon."));
    DirBtn(116.f, *FString::Printf(TEXT("RED: %s"), RF ? *RF->Key.ToString() : TEXT("US")), PC->PlayerTeam == 1, FLinearColor(0.98f, 0.30f, 0.22f), TEXT("TRCmdSide"), 1, TEXT("COMMAND RED FACTION [F1]"), TEXT("Take direct command of Red units, powers, doctrine & superweapon."));
    if (bDevUI)
    {
        DirBtn(118.f, GM->bTestRangeStageFreeze ? TEXT("> ACTION! [F7]") : TEXT("STAGE [F7]"), GM->bTestRangeStageFreeze, GM->bTestRangeStageFreeze ? FLinearColor(0.28f, 0.96f, 0.46f) : FLinearColor(0.98f, 0.78f, 0.24f), TEXT("TRStage"), 0, TEXT("STAGE & CHOREOGRAPH [F7]"), TEXT("Freeze battle to position & order BOTH Blue and Red armies, then hit ACTION!"));
        DirBtn(94.f, TEXT("CLASH!"), false, FLinearColor(0.98f, 0.42f, 0.16f), TEXT("TRForceClash"), 0, TEXT("FORCE CLASH!"), TEXT("Orders all Blue and Red combat units to charge into camera focus!"));
        DirBtn(74.f, TEXT("ORBIT"), GM->bTestRangeAutoOrbit, FLinearColor(0.76f, 0.56f, 0.98f), TEXT("TRAutoOrbit"), 0, TEXT("CINEMATIC AUTO-ORBIT"), TEXT("Smoothly orbits the camera 360 degrees around the active battle."));
        DirBtn(64.f, TEXT("CINE"), PC->bPhotoMode, FLinearColor(0.86f, 0.88f, 0.92f), TEXT("PhotoMode"), 0, TEXT("CINEMA CAM [F8]"), TEXT("Hide HUD for borderless live 360 cinematic viewing & photo capture."));
    }

    // ---- B. LEFT TEST RANGE CONSOLE (SPAWN | [LAB if DevTools] | ENEMY AI | GOD MODE) ----
    const float PW = FMath::Clamp(286.f, 220.f, FMath::Max(220.f, ViewportW - 24.f));
    const float PX = FMath::Max(10.f, FMath::Clamp(14.f, 10.f, FMath::Max(10.f, ViewportW - PW - 10.f)));
    const float PY = FMath::Max(DirY + DirH + 6.f, 52.f);
    const float MaxLabBottom = (Minimap.RectPos.Y > PY + 140.f) ? (Minimap.RectPos.Y - 28.f) : (Canvas->ClipY - 120.f);
    const float DesiredPH = (Canvas->ClipY <= 820.f) ? 356.f : 380.f;
    const float PH = FMath::Clamp(MaxLabBottom - PY, 260.f, DesiredPH);
    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.065f, 0.94f), FLinearColor(0.86f, 0.68f, 0.24f, 0.92f), ActiveCol, true);

    static const TCHAR* AINames[6] = { TEXT("PASSIVE"), TEXT("DEFEND"), TEXT("EASY"), TEXT("NORMAL"), TEXT("HARD"), TEXT("BRUTAL") };
    const FString ConsoleHdr = FString::Printf(TEXT("%s // %s | AI:%s"), bDevUI ? TEXT("TEST LAB") : TEXT("TEST RANGE"), PC->PlayerTeam == 0 ? TEXT("BLUE") : TEXT("RED"), AINames[(int32)GM->TestRangeAIMode % 6]);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, ConsoleHdr, PW - 20.f, 0.72f), PX + 10.f, PY + 8.f, ActiveCol, 0.72f);

    float Y = PY + 28.f;
    if (bDevUI)
    {
        const float TabW = (PW - 32.f) / 4.f;
        static const TCHAR* TabNames[4] = { TEXT("SPAWN"), TEXT("LAB"), TEXT("AI"), TEXT("GOD") };
        for (int32 t = 0; t < 4; ++t)
        {
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TabNames[t], TEXT(""), PX + 10.f + t * (TabW + 4.f), Y, TabW, 24.f, MousePos, GM->TestRangeTab == t, true, FLinearColor(0.96f, 0.78f, 0.24f));
            RegisterClickRect(PX + 10.f + t * (TabW + 4.f), Y, TabW, 24.f, TEXT("TRTab"), t);
        }
    }
    else
    {
        const float TabW = (PW - 28.f) / 3.f;
        static const TCHAR* PlayerTabNames[3] = { TEXT("SPAWN"), TEXT("AI"), TEXT("GOD") };
        static const int32 PlayerTabIds[3] = { 0, 2, 3 };
        for (int32 idx = 0; idx < 3; ++idx)
        {
            const int32 t = PlayerTabIds[idx];
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, PlayerTabNames[idx], TEXT(""), PX + 10.f + idx * (TabW + 4.f), Y, TabW, 24.f, MousePos, GM->TestRangeTab == t, true, FLinearColor(0.96f, 0.78f, 0.24f));
            RegisterClickRect(PX + 10.f + idx * (TabW + 4.f), Y, TabW, 24.f, TEXT("TRTab"), t);
        }
    }
    Y += 30.f;

    auto Btn = [&](float X, float W, float H, const TCHAR* Lbl, bool bOn, const FLinearColor& Acc, FName Act, int32 P)
    {
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, TEXT(""), X, Y, W, H, MousePos, bOn, true, Acc);
        RegisterClickRect(X, Y, W, H, Act, P);
    };

    const float HalfW = (PW - 24.f) * 0.5f;
    const float ThirdW = (PW - 28.f) / 3.f;
    const float QtrW = (PW - 32.f) / 4.f;

    if (GM->TestRangeTab == 0)
    {
        // TAB 1: SPAWN (Blue/Red side, 1x/5x/10x, At Camera/Click Map, 20-unit roster, Send Wave, Clear Red/Blue)
        Btn(PX + 10.f, HalfW, 22.f, *FString::Printf(TEXT("SPAWN BLUE (%s)"), BF ? *BF->Key.ToString() : TEXT("YOU")), GM->TestRangeSpawnTeam == 0, FLinearColor(0.28f, 0.78f, 0.98f), TEXT("TRSide"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 22.f, *FString::Printf(TEXT("SPAWN RED (%s)"), RF ? *RF->Key.ToString() : TEXT("FOE")), GM->TestRangeSpawnTeam == 1, FLinearColor(0.98f, 0.30f, 0.22f), TEXT("TRSide"), 1);
        Y += 26.f;

        Btn(PX + 10.f, QtrW, 22.f, TEXT("1x"), GM->TestRangeSpawnCount == 1, FLinearColor(0.92f, 0.78f, 0.32f), TEXT("TRCount"), 1);
        Btn(PX + 14.f + QtrW, QtrW, 22.f, TEXT("5x"), GM->TestRangeSpawnCount == 5, FLinearColor(0.92f, 0.78f, 0.32f), TEXT("TRCount"), 5);
        Btn(PX + 18.f + QtrW * 2.f, QtrW, 22.f, TEXT("10x"), GM->TestRangeSpawnCount == 10, FLinearColor(0.92f, 0.78f, 0.32f), TEXT("TRCount"), 10);
        Btn(PX + 22.f + QtrW * 3.f, QtrW, 22.f, GM->bTestRangeClickToSpawn ? TEXT("CLICK") : TEXT("CAM"), GM->bTestRangeClickToSpawn, FLinearColor(0.32f, 0.94f, 0.56f), TEXT("TRClickMode"), 0);
        Y += 28.f;

        static const TCHAR* SpawnLabels[20] = {
            TEXT("Rifle"), TEXT("AT"), TEXT("Spy"), TEXT("Cmdr"),
            TEXT("Tank"), TEXT("Dreadn"), TEXT("Arty"), TEXT("AA"),
            TEXT("DroneC"), TEXT("EW"), TEXT("IDome"), TEXT("Dozer"),
            TEXT("Heli"), TEXT("Jet"), TEXT("Gunshp"), TEXT("Airlft"),
            TEXT("Carrer"), TEXT("Sub"), TEXT("Destry"), TEXT("Fort")
        };
        const FLinearColor SideCol = (GM->TestRangeSpawnTeam == 0) ? FLinearColor(0.34f, 0.80f, 0.98f) : FLinearColor(0.98f, 0.38f, 0.26f);
        for (int32 i = 0; i < 20; ++i)
        {
            const float BX = PX + 10.f + (i % 4) * (QtrW + 4.f);
            const float BY = Y + (i / 4) * 25.f;
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, SpawnLabels[i], TEXT(""), BX, BY, QtrW, 22.f, MousePos, false, true, SideCol);
            RegisterClickRect(BX, BY, QtrW, 22.f, TEXT("TRSpawnKey"), i);
        }
        Y += 5 * 25.f + 8.f;

        Btn(PX + 10.f, HalfW, 24.f, TEXT("+SUPER PACK"), false, FLinearColor(0.98f, 0.78f, 0.24f), TEXT("TRSupers"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, TEXT("+NAVAL/SPY"), false, FLinearColor(0.36f, 0.88f, 0.98f), TEXT("TRNaval"), 0);
        Y += 28.f;
        Btn(PX + 10.f, ThirdW, 24.f, TEXT("SEND WAVE"), false, FLinearColor(0.98f, 0.44f, 0.18f), TEXT("TRSendWave"), 0);
        Btn(PX + 14.f + ThirdW, ThirdW, 24.f, TEXT("CLEAR RED"), false, FLinearColor(0.98f, 0.28f, 0.20f), TEXT("TRClear"), 1);
        Btn(PX + 18.f + ThirdW * 2.f, ThirdW, 24.f, TEXT("CLEAR BLU"), false, FLinearColor(0.32f, 0.74f, 0.98f), TEXT("TRClear"), 0);
        Y += 30.f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, GM->bTestRangeClickToSpawn ? TEXT("CLICK-MAP ON: Left-click ground (RMB off)") : TEXT("Click ANY Blue/Red unit to command it!"), PW - 20.f, 0.62f), PX + 10.f, Y, FLinearColor(0.76f, 0.86f, 0.90f, 0.92f), 0.62f);
    }
    else if (bDevUI && GM->TestRangeTab == 1)
    {
        // TAB 2: CINEMATIC BATTLE LABORATORY (Dual Control + 6 Choreographed Scenarios + Director Tools!)
        Btn(PX + 10.f, PW - 20.f, 24.f, GM->bTestRangeControlBoth ? TEXT("CLICK-ANY-FACTION: ON (BLUE+RED)") : TEXT("CLICK-ANY-FACTION: OFF (USE F1)"), GM->bTestRangeControlBoth, FLinearColor(0.32f, 0.94f, 0.56f), TEXT("TRDualToggle"), 0);
        Y += 28.f;
        Btn(PX + 10.f, HalfW, 26.f, GM->bTestRangeStageFreeze ? TEXT("> ACTION! [F7]") : TEXT("STAGE FREEZE"), GM->bTestRangeStageFreeze, FLinearColor(0.98f, 0.78f, 0.24f), TEXT("TRStage"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 26.f, TEXT("FORCE CLASH!"), false, FLinearColor(0.98f, 0.36f, 0.18f), TEXT("TRForceClash"), 0);
        Y += 32.f;

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("ONE-CLICK CINEMATIC BATTLE SCENARIOS"), PW - 20.f, 0.66f), PX + 10.f, Y, FLinearColor(0.98f, 0.82f, 0.30f, 1.f), 0.66f);
        Y += 16.f;
        static const TCHAR* Presets[6] = {
            TEXT("1. ARMOR CLASH"), TEXT("2. INFANTRY SIEGE"),
            TEXT("3. AIR & DRONES"), TEXT("4. SUPERWEAPONS"),
            TEXT("5. NAVAL & SPIES"), TEXT("6. EPIC COMBINED")
        };
        for (int32 p = 0; p < 6; ++p)
        {
            const float BX = PX + 10.f + (p % 2) * (HalfW + 4.f);
            const float BY = Y + (p / 2) * 30.f;
            const FLinearColor Col = (p == 5) ? FLinearColor(1.f, 0.82f, 0.24f) : ((p == 3) ? FLinearColor(0.98f, 0.30f, 0.20f) : FLinearColor(0.36f, 0.86f, 0.98f));
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Presets[p], TEXT(""), BX, BY, HalfW, 26.f, MousePos, false, true, Col);
            RegisterClickRect(BX, BY, HalfW, 26.f, TEXT("TRPreset"), p);
        }
        Y += 98.f;

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("CINEMATIC DIRECTOR TOOLS"), PW - 20.f, 0.64f), PX + 10.f, Y, FLinearColor(0.78f, 0.84f, 0.90f, 0.95f), 0.64f);
        Y += 16.f;
        Btn(PX + 10.f, HalfW, 26.f, TEXT("BARRAGE SHOW"), false, FLinearColor(0.98f, 0.50f, 0.16f), TEXT("TRBarrageShow"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 26.f, TEXT("AUTO-ORBIT"), GM->bTestRangeAutoOrbit, FLinearColor(0.76f, 0.56f, 0.98f), TEXT("TRAutoOrbit"), 0);
        Y += 30.f;
        Btn(PX + 10.f, HalfW, 26.f, TEXT("SLOW-MO 0.25x"), FMath::IsNearlyEqual(GM->MatchSpeedScale, 0.25f, 0.05f), FLinearColor(0.36f, 0.84f, 0.98f), TEXT("TRSpeed"), 1);
        Btn(PX + 14.f + HalfW, HalfW, 26.f, TEXT("NORMAL 1.0x"), FMath::IsNearlyEqual(GM->MatchSpeedScale, 1.0f, 0.05f), FLinearColor(0.32f, 0.92f, 0.54f), TEXT("TRSpeed"), 2);
        Y += 30.f;
        Btn(PX + 10.f, HalfW, 26.f, TEXT("CINEMA CAM [F8]"), PC->bPhotoMode, FLinearColor(0.86f, 0.88f, 0.92f), TEXT("PhotoMode"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 26.f, TEXT("CLEAR ALL"), false, FLinearColor(0.98f, 0.26f, 0.20f), TEXT("TRClearAll"), 0);
    }
    else if (GM->TestRangeTab == 2)
    {
        // TAB 3: ENEMY AI (Passive, Defend Only, Easy, Normal, Hard, Brutal + Target Range Controls)
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("ENEMY AI BEHAVIOR MODE"), PW - 20.f, 0.68f), PX + 10.f, Y, FLinearColor(0.94f, 0.80f, 0.34f, 1.f), 0.68f);
        Y += 18.f;
        static const TCHAR* ModeLabels[6] = { TEXT("PASSIVE"), TEXT("DEFEND ONLY"), TEXT("EASY AI"), TEXT("NORMAL AI"), TEXT("HARD AI"), TEXT("BRUTAL AI") };
        for (int32 m = 0; m < 6; ++m)
        {
            const float BX = PX + 10.f + (m % 2) * (HalfW + 4.f);
            const float BY = Y + (m / 2) * 30.f;
            const FLinearColor Col = (m == 0) ? FLinearColor(0.32f, 0.92f, 0.56f) : (m == 1 ? FLinearColor(0.36f, 0.84f, 0.98f) : FLinearColor(0.98f, 0.42f, 0.20f));
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, ModeLabels[m], TEXT(""), BX, BY, HalfW, 26.f, MousePos, (int32)GM->TestRangeAIMode == m, true, Col);
            RegisterClickRect(BX, BY, HalfW, 26.f, TEXT("TRAI"), m);
        }
        Y += 98.f;
        const TCHAR* Desc = (GM->TestRangeAIMode == EWW3TestRangeAI::Passive) ? TEXT("Passive: Enemy units stand still & never shoot.")
            : (GM->TestRangeAIMode == EWW3TestRangeAI::DefendOnly ? TEXT("Defend Only: Both sides fire at targets in range.") : TEXT("Full Skirmish AI active (builds, flanks & attacks)."));
        WW3InGameHelpState::DrawWrappedText2Lines(Canvas, Desc, PX + 10.f, Y, PW - 20.f, 12.f, FLinearColor(0.84f, 0.90f, 0.88f, 0.95f), 0.64f);
        Y += 26.f;

        Btn(PX + 10.f, PW - 20.f, 28.f, TEXT("SPAWN RED TARGET OUTPOST"), false, FLinearColor(0.98f, 0.54f, 0.18f), TEXT("TROutpost"), 0);
        Y += 34.f;
        Btn(PX + 10.f, PW - 20.f, 28.f, TEXT("SEND RED ATTACK WAVE"), false, FLinearColor(0.98f, 0.32f, 0.22f), TEXT("TRSendWave"), 0);
        Y += 34.f;
        Btn(PX + 10.f, HalfW, 26.f, TEXT("CLEAR RED"), false, FLinearColor(0.98f, 0.28f, 0.20f), TEXT("TRClear"), 1);
        Btn(PX + 14.f + HalfW, HalfW, 26.f, TEXT("CLEAR BLUE"), false, FLinearColor(0.32f, 0.74f, 0.98f), TEXT("TRClear"), 0);
    }
    else
    {
        // TAB 4: GOD MODE (Cheats, Speed, Save Setup/Rematch, Change Nations, Weather & Time)
        Btn(PX + 10.f, HalfW, 24.f, TEXT("INVINCIBLE"), GM->bGodInvincible, FLinearColor(0.32f, 0.94f, 0.48f), TEXT("TRGod"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, TEXT("INF AMMO"), GM->bGodInfAmmo, FLinearColor(0.32f, 0.94f, 0.48f), TEXT("TRGod"), 1);
        Y += 28.f;
        Btn(PX + 10.f, HalfW, 24.f, TEXT("INST BUILD"), GM->bGodInstBuild, FLinearColor(0.36f, 0.86f, 0.98f), TEXT("TRGod"), 2);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, TEXT("RIDE MISSILE"), GM->bRideMissileArmed, FLinearColor(0.98f, 0.42f, 0.18f), TEXT("TRGod"), 3);
        Y += 28.f;
        Btn(PX + 10.f, HalfW, 24.f, TEXT("MAX TECH & POW"), false, FLinearColor(0.96f, 0.78f, 0.24f), TEXT("TRMaxTech"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, TEXT("HEAL & *3"), false, FLinearColor(0.32f, 0.94f, 0.48f), TEXT("TRHeal"), 0);
        Y += 28.f;
        Btn(PX + 10.f, PW - 20.f, 24.f, TEXT("DELETE SELECTED UNITS"), false, FLinearColor(0.98f, 0.28f, 0.22f), TEXT("TRDeleteSel"), 0);
        Y += 32.f;

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("SPEED"), PX + 10.f, Y, FLinearColor(0.78f, 0.84f, 0.88f, 0.92f), 0.62f);
        Y += 15.f;
        const float SpW = (PW - 36.f) / 5.f;
        static const TCHAR* SL[5] = { TEXT("||"), TEXT("0.25x"), TEXT("1x"), TEXT("2x"), TEXT("4x") };
        const float SV[5] = { 0.f, 0.25f, 1.f, 2.f, 4.f };
        for (int32 i = 0; i < 5; ++i)
        {
            const bool bActive = (i == 0) ? PC->bMatchPaused : (!PC->bMatchPaused && FMath::IsNearlyEqual(GM->MatchSpeedScale, SV[i], 0.05f));
            Btn(PX + 10.f + i * (SpW + 4.f), SpW, 22.f, SL[i], bActive, FLinearColor(0.42f, 0.84f, 0.98f), TEXT("TRSpeed"), i);
        }
        Y += 28.f;

        Btn(PX + 10.f, HalfW, 24.f, TEXT("SAVE SETUP"), false, FLinearColor(0.32f, 0.92f, 0.56f), TEXT("TRSaveSetup"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, TEXT("REMATCH"), false, FLinearColor(0.98f, 0.78f, 0.24f), TEXT("TRRematch"), 0);
        Y += 28.f;
        Btn(PX + 10.f, HalfW, 24.f, *FString::Printf(TEXT("BLUE: %s >"), *GM->PlayerFaction.ToString()), false, FLinearColor(0.32f, 0.78f, 0.98f), TEXT("TRNation"), 0);
        Btn(PX + 14.f + HalfW, HalfW, 24.f, *FString::Printf(TEXT("RED: %s >"), *GM->EnemyFaction.ToString()), false, FLinearColor(0.98f, 0.34f, 0.24f), TEXT("TRNation"), 1);
        Y += 32.f;

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("WEATHER & TIME"), PX + 10.f, Y, FLinearColor(0.86f, 0.78f, 0.44f, 0.95f), 0.62f);
        Y += 15.f;
        static const TCHAR* WxN[7] = { TEXT("Day"), TEXT("Dusk"), TEXT("Night"), TEXT("Rain"), TEXT("Sand"), TEXT("Snow"), TEXT("Storm") };
        const float W4 = (PW - 32.f) / 4.f;
        for (int32 w = 0; w < 7; ++w)
        {
            const float BX = PX + 10.f + (w % 4) * (W4 + 4.f);
            const float BY = Y + (w / 4) * 24.f;
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, WxN[w], TEXT(""), BX, BY, W4, 21.f, MousePos, false, true, FLinearColor(0.76f, 0.80f, 0.88f));
            RegisterClickRect(BX, BY, W4, 21.f, TEXT("TRWxPreset"), w);
        }
    }
}

void AWW3HUD::DrawTeamPingsAndStrokes()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    for (const FWW3MapStroke& S : GM->MapStrokes)
    {
        FVector2D A, B;
        if (PC->ProjectWorldLocationToScreen(S.StartWorld, A, true) && PC->ProjectWorldLocationToScreen(S.EndWorld, B, true))
        {
            const float Alpha = FMath::Clamp(S.TimeRemaining / 4.f, 0.f, 1.f) * 0.72f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, A.X, A.Y, B.X, B.Y, FLinearColor(S.Color.R, S.Color.G, S.Color.B, Alpha), 1.75f);
        }
    }
    for (const FWW3TeamPing& P : GM->TeamPings)
    {
        FVector2D SP;
        if (PC->ProjectWorldLocationToScreen(P.WorldLoc + FVector(0, 0, 120.f), SP, true))
        {
            const float Pulse = 10.f + FMath::Sin(GM->MatchTime * 6.f) * 3.5f;
            const FLinearColor PingCol(P.Color.R, P.Color.G, P.Color.B, 0.86f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SP.X - Pulse, SP.Y, SP.X, SP.Y - Pulse, PingCol, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SP.X, SP.Y - Pulse, SP.X + Pulse, SP.Y, PingCol, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SP.X + Pulse, SP.Y, SP.X, SP.Y + Pulse, PingCol, 1.6f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, SP.X, SP.Y + Pulse, SP.X - Pulse, SP.Y, PingCol, 1.6f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, SP.X - 1.5f, SP.Y - 1.5f, 3.f, 3.f, PingCol);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, P.Label, SP.X, SP.Y - Pulse - 14.f, PingCol, 0.68f, false, true);
        }
    }
}

void AWW3HUD::DrawTutorialOverlay()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // Golden 3D objective ring marker in world space
    FVector2D GoalSP;
    if (GM->TutorialStep < 7 && PC->ProjectWorldLocationToScreen(GM->GetTutorialTargetWorld() + FVector(0, 0, 110.f), GoalSP, true))
    {
        const float R = 14.f + FMath::Sin(GM->MatchTime * 5.f) * 3.5f;
        const FLinearColor Gold(0.95f, 0.80f, 0.26f, 0.88f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, GoalSP.X - R, GoalSP.Y, GoalSP.X, GoalSP.Y - R, Gold, 1.7f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, GoalSP.X, GoalSP.Y - R, GoalSP.X + R, GoalSP.Y, Gold, 1.7f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, GoalSP.X + R, GoalSP.Y, GoalSP.X, GoalSP.Y + R, Gold, 1.7f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, GoalSP.X, GoalSP.Y + R, GoalSP.X - R, GoalSP.Y, Gold, 1.7f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, GoalSP.X - 1.5f, GoalSP.Y - 1.5f, 3.f, 3.f, Gold);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("OBJECTIVE"), GoalSP.X, GoalSP.Y - R - 15.f, Gold, 0.68f, false, true);
    }

    const float PW = FMath::Min(470.f, Canvas->ClipX - 24.f);
    const float PH = 114.f;
    const float PX = FMath::RoundToFloat((Canvas->ClipX - PW) * 0.5f);
    const float PY = TopCenterBannerY;
    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.05f, 0.045f, 0.025f, 0.94f), FLinearColor(0.98f, 0.80f, 0.24f, 0.95f), FLinearColor(1.f, 0.84f, 0.24f, 1.f), true);
    TopCenterBannerY += PH + 6.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, GM->GetTutorialStepTitle().ToUpper(), PW - 28.f, 0.84f), PX + 14.f, PY + 10.f, FLinearColor(1.f, 0.86f, 0.30f, 1.f), 0.84f);
    WW3InGameHelpState::DrawWrappedText2Lines(Canvas, GM->GetTutorialStepInstruction(), PX + 14.f, PY + 36.f, PW - 28.f, 16.f, FLinearColor(0.92f, 0.94f, 0.90f, 1.f), 0.70f);

    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SHOW ME"), TEXT(""), PX + 14.f, PY + 76.f, 96.f, 26.f, MousePos, false, true, FLinearColor(0.32f, 0.88f, 0.98f));
    RegisterClickRect(PX + 14.f, PY + 76.f, 96.f, 26.f, TEXT("TutShowMe"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SKIP STEP"), TEXT(""), PX + 118.f, PY + 76.f, 96.f, 26.f, MousePos, false, GM->TutorialStep < 7, FLinearColor(0.98f, 0.76f, 0.22f));
    RegisterClickRect(PX + 118.f, PY + 76.f, 96.f, 26.f, TEXT("TutSkip"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("EXIT TUTORIAL"), TEXT(""), PX + PW - 122.f, PY + 76.f, 108.f, 26.f, MousePos, false, true, FLinearColor(0.96f, 0.32f, 0.22f));
    RegisterClickRect(PX + PW - 122.f, PY + 76.f, 108.f, 26.f, TEXT("TutExit"));
}

void AWW3HUD::DrawEncyclopediaPanel()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas || GM->FactionOrder.Num() == 0) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const FName FK = GM->FactionOrder[FMath::Clamp(PC->EncyFactionIdx, 0, GM->FactionOrder.Num() - 1)];
    const FWW3FactionDef* F = GM->GetFaction(FK);
    if (!F) return;

    const float MinTopY = (GM->MatchMode == EWW3MatchMode::TestRange) ? 96.f : 56.f;
    const float MaxBottomY = FloatingBarTopY - 8.f;
    const float PW = FMath::Min(700.f, Canvas->ClipX - 24.f);
    const float PH = FMath::Min(380.f, FMath::Max(364.f, MaxBottomY - MinTopY));
    const float PX = (Canvas->ClipX - PW) * 0.5f;
    const float PY = FMath::Clamp((Canvas->ClipY - PH) * 0.5f - 24.f, MinTopY, FMath::Max(MinTopY, MaxBottomY - PH));
    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.065f, 0.96f), FLinearColor(0.42f, 0.56f, 0.68f, 0.92f), F->Color, true);
    FWW3TacticalHUDHelper::DrawFactionTopTrim(Canvas, PX, PY, PW, F->Color);
    const FString EncyTitle = FString::Printf(TEXT("ENCYCLOPEDIA  //  [%s] %s  (%s)"), *FK.ToString(), *F->Name.ToUpper(), *AWW3GameMode::GetBlocDisplayName(F->Bloc));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, EncyTitle, PW - 58.f, 0.88f), PX + 16.f, PY + 12.f, FLinearColor(0.98f, 0.86f, 0.42f, 1.f), 0.88f);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 34.f, PY + 10.f, 24.f, 24.f, MousePos, false, true, FLinearColor(0.96f, 0.30f, 0.22f));
    RegisterClickRect(PX + PW - 34.f, PY + 10.f, 24.f, 24.f, TEXT("EncyToggle"));

    // Nation switcher + Voice Preview
    float Y = PY + 44.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< PREV NATION"), TEXT(""), PX + 16.f, Y, 118.f, 26.f, MousePos, false, true, FLinearColor(0.42f, 0.80f, 0.98f));
    RegisterClickRect(PX + 16.f, Y, 118.f, 26.f, TEXT("EncyFac"), -1);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT NATION >"), TEXT(""), PX + 140.f, Y, 118.f, 26.f, MousePos, false, true, FLinearColor(0.42f, 0.80f, 0.98f));
    RegisterClickRect(PX + 140.f, Y, 118.f, 26.f, TEXT("EncyFac"), +1);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("VOICE PREVIEW"), TEXT(""), PX + 266.f, Y, 122.f, 26.f, MousePos, false, true, FLinearColor(0.32f, 0.94f, 0.52f));
    RegisterClickRect(PX + 266.f, Y, 122.f, 26.f, TEXT("EncyVoice"), 0);

    // Nation Commander & Doctrine Card
    Y += 36.f;
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX + 16.f, Y, PW - 32.f, 76.f, FLinearColor(0.06f, 0.08f, 0.11f, 0.92f));
    const FString CmdrStr = FString::Printf(TEXT("COMMANDER: %s (%s)  |  LAST STAND [E]: %s"), *F->Commander.Name, *F->Commander.Title, *F->Commander.LastStandName);
    const FString PassiveStr = FString::Printf(TEXT("Passive: %s"), *F->Commander.PassiveDesc);
    const FString MoraleStr = FString::Printf(TEXT("Morale: %s  |  Signature: %s ($%d)  |  Superweapon: %s"), *F->Morale.Name, *F->BlocSignatureName, F->BlocSignatureCost, *F->Superweapon.Name);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, CmdrStr, PW - 48.f, 0.74f), PX + 24.f, Y + 6.f, FLinearColor(0.98f, 0.84f, 0.34f, 1.f), 0.74f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, PassiveStr, PW - 48.f, 0.68f), PX + 24.f, Y + 26.f, FLinearColor(0.84f, 0.90f, 0.88f, 1.f), 0.68f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MoraleStr, PW - 48.f, 0.68f), PX + 24.f, Y + 48.f, FLinearColor(0.64f, 0.84f, 0.96f, 1.f), 0.68f);

    // Category Tabs
    Y += 86.f;
    static const TCHAR* Cats[6] = { TEXT("ALL"), TEXT("INFANTRY"), TEXT("VEHICLES"), TEXT("AIRCRAFT"), TEXT("NAVAL"), TEXT("BUILDINGS") };
    const float CW = (PW - 52.f) / 6.f;
    for (int32 c = 0; c < 6; ++c)
    {
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Cats[c], TEXT(""), PX + 16.f + c * (CW + 4.f), Y, CW, 24.f, MousePos, PC->EncyCategory == c, true, FLinearColor(0.86f, 0.72f, 0.28f));
        RegisterClickRect(PX + 16.f + c * (CW + 4.f), Y, CW, 24.f, TEXT("EncyCat"), c);
    }

    // Gather matching items (reusable buffer, zero per-frame heap allocation)
    CachedEncyItems.Reset();
    if (PC->EncyCategory != 5)
    {
        for (const TPair<FName, FWW3EntityDef>& P : F->Units)
        {
            if (PC->EncyCategory == 0 ||
                (PC->EncyCategory == 1 && P.Value.Category == EWW3Category::Infantry) ||
                (PC->EncyCategory == 2 && P.Value.Category == EWW3Category::Vehicle) ||
                (PC->EncyCategory == 3 && P.Value.Category == EWW3Category::Aircraft) ||
                (PC->EncyCategory == 4 && P.Value.Category == EWW3Category::Naval))
            {
                CachedEncyItems.Add(&P.Value);
            }
        }
    }
    if (PC->EncyCategory == 0 || PC->EncyCategory == 5)
    {
        for (const TPair<FName, FWW3EntityDef>& P : F->Buildings) CachedEncyItems.Add(&P.Value);
    }

    Y += 34.f;
    if (CachedEncyItems.Num() > 0)
    {
        const int32 Idx = PC->EncyItemIdx % CachedEncyItems.Num();
        const FWW3EntityDef* D = CachedEncyItems[Idx];
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX + 16.f, Y, PW - 32.f, 152.f, FLinearColor(0.05f, 0.07f, 0.095f, 0.92f));
        const FString ItemTitleStr = FString::Printf(TEXT("%s  (%d / %d)  —  TIER %d"), *D->Name.ToUpper(), Idx + 1, CachedEncyItems.Num(), D->TechTier);
        const FString ItemStatStr = FString::Printf(TEXT("COST: $%d   |   HP: %.0f   |   ARMOR: %s   |   SPEED: %.0f"), D->CostFunds, D->HP, *D->Armor.ToString().ToUpper(), D->Speed);
        const FString ItemWepStr = FString::Printf(TEXT("WEAPON: %s   |   DMG: %.0f   |   RNG: %.0f   |   ROF: %.2fs   |   AA: %d"), *D->Weapon.Type.ToString().ToUpper(), D->Weapon.Damage, D->Weapon.Range, D->Weapon.CooldownSec, D->Weapon.AntiAir);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, ItemTitleStr, PW - 52.f, 0.86f), PX + 26.f, Y + 12.f, FLinearColor(0.98f, 0.94f, 0.84f, 1.f), 0.86f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, ItemStatStr, PW - 52.f, 0.74f), PX + 26.f, Y + 42.f, FLinearColor(0.74f, 0.90f, 0.82f, 1.f), 0.74f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, ItemWepStr, PW - 52.f, 0.74f), PX + 26.f, Y + 68.f, FLinearColor(0.96f, 0.82f, 0.56f, 1.f), 0.74f);
        FString Traits;
        if (D->bStealth) Traits += TEXT("STEALTH · ");
        if (D->bSpy) Traits += TEXT("5 SPY JOBS · ");
        if (D->bDroneCarrier) Traits += TEXT("5x DRONE SALVO · ");
        if (D->bAircraftCarrier) Traits += TEXT("4-PIP AIR WING · ");
        if (D->bSubmarine) Traits += TEXT("ACTIVE SONAR · ");
        if (D->bEWJammer) Traits += TEXT("EW JAM PULSE · ");
        if (D->bIronDome) Traits += TEXT("MISSILE INTERCEPT · ");
        if (D->bTunnelNetwork) Traits += TEXT("TUNNEL NETWORK · ");
        if (D->bMountainFortress) Traits += TEXT("BUNKER-BUSTER ONLY · ");
        if (D->TransportCapacity > 0) Traits += FString::Printf(TEXT("TRANSPORT (%d) · "), D->TransportCapacity);
        if (Traits.IsEmpty()) Traits = TEXT("Flank hits +20% · Rear hits +60% · High ground +15%");
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("CAPABILITIES: ") + Traits, PW - 52.f, 0.70f), PX + 26.f, Y + 96.f, FLinearColor(0.45f, 0.88f, 0.98f, 1.f), 0.70f);

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< PREV UNIT"), TEXT(""), PX + 26.f, Y + 120.f, 110.f, 24.f, MousePos, false, true, FLinearColor(0.86f, 0.72f, 0.28f));
        RegisterClickRect(PX + 26.f, Y + 120.f, 110.f, 24.f, TEXT("EncyItem"), -1);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT UNIT >"), TEXT(""), PX + 144.f, Y + 120.f, 110.f, 24.f, MousePos, false, true, FLinearColor(0.86f, 0.72f, 0.28f));
        RegisterClickRect(PX + 144.f, Y + 120.f, 110.f, 24.f, TEXT("EncyItem"), +1);
    }
    CachedEncyItems.Reset();
}

void AWW3HUD::DrawMedalsProfilePanel()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float MinTopY = (GM->MatchMode == EWW3MatchMode::TestRange) ? 96.f : 56.f;
    const float MaxBottomY = FloatingBarTopY - 8.f;
    const float PW = FMath::Min(720.f, Canvas->ClipX - 24.f);
    const float PH = FMath::Min(430.f, FMath::Max(320.f, MaxBottomY - MinTopY));
    const float PX = (Canvas->ClipX - PW) * 0.5f;
    const float PY = FMath::Clamp((Canvas->ClipY - PH) * 0.5f - 24.f, MinTopY, FMath::Max(MinTopY, MaxBottomY - PH));
    const FLinearColor ProfCol = AWW3GameMode::GetProfileTeamColor(GM->PlayerProfile.ColorIndex);

    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.065f, 0.96f), FLinearColor(0.86f, 0.72f, 0.28f, 0.92f), ProfCol, true);
    FWW3TacticalHUDHelper::DrawFactionTopTrim(Canvas, PX, PY, PW, ProfCol);
    const FString MedalsHdr = FString::Printf(TEXT("PROFILE & 32 MEDALS  //  %s  (%s)"), *GM->PlayerProfile.Callsign, *AWW3GameMode::GetProfileEmblemName(GM->PlayerProfile.EmblemIndex).ToUpper());
    const FString MedalsStats = FString::Printf(TEXT("WINS: %d / %d   |   MEDALS: %d / %d   |   AUTO-HIGHLIGHTS: %d"), GM->PlayerProfile.MatchesWon, GM->PlayerProfile.MatchesPlayed, GM->PlayerProfile.UnlockedMedals.Num(), GM->AllMedals.Num(), GM->PlayerProfile.HighlightsSaved);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MedalsHdr, PW - 58.f, 0.86f), PX + 16.f, PY + 12.f, FLinearColor(1.f, 0.86f, 0.36f, 1.f), 0.86f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MedalsStats, PW - 58.f, 0.72f), PX + 16.f, PY + 34.f, FLinearColor(0.76f, 0.88f, 0.94f, 1.f), 0.72f);

    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 34.f, PY + 10.f, 24.f, 24.f, MousePos, false, true, FLinearColor(0.96f, 0.30f, 0.22f));
    RegisterClickRect(PX + PW - 34.f, PY + 10.f, 24.f, 24.f, TEXT("MedalsToggle"));

    // 13 Team Colors + 11 Emblems Selector
    float Y = PY + 62.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TEAM COLOR (13):"), PX + 16.f, Y + 4.f, FLinearColor(0.88f, 0.90f, 0.88f, 1.f), 0.68f);
    for (int32 c = 0; c < 13; ++c)
    {
        const float CX = PX + 132.f + c * 26.f;
        const FLinearColor Sw = AWW3GameMode::GetProfileTeamColor(c);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, CX, Y, 20.f, 20.f, Sw);
        if (GM->PlayerProfile.ColorIndex == c) FWW3TacticalHUDHelper::DrawLine2D(Canvas, CX - 2.f, Y + 22.f, CX + 22.f, Y + 22.f, FLinearColor::White, 2.5f);
        RegisterClickRect(CX, Y, 20.f, 20.f, TEXT("ProfColor"), c);
    }
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT EMBLEM >"), TEXT(""), PX + PW - 134.f, Y - 2.f, 118.f, 24.f, MousePos, false, true, ProfCol);
    RegisterClickRect(PX + PW - 134.f, Y - 2.f, 118.f, 24.f, TEXT("ProfEmblem"), +1);

    // 32 Medals 4-column Grid (dynamically fits inside clamped PH so modal never touches Floating Tactical Bar)
    Y += 36.f;
    const int32 Cols = 4;
    const float CellW = (PW - 44.f) / Cols;
    const float AvailGridH = FMath::Max(200.f, (PY + PH - 10.f) - Y);
    const float CellH = FMath::Min(36.f, (AvailGridH - 28.f) / 8.f);
    const float SubOffsetY = FMath::Max(14.f, CellH * 0.54f);
    for (int32 i = 0; i < FMath::Min(GM->AllMedals.Num(), 32); ++i)
    {
        const FWW3MedalDef& M = GM->AllMedals[i];
        const float X = PX + 16.f + (i % Cols) * (CellW + 4.f);
        const float MY2 = Y + (i / Cols) * (CellH + 4.f);
        const FLinearColor BG = M.bUnlocked ? FLinearColor(0.16f, 0.13f, 0.04f, 0.94f) : FLinearColor(0.05f, 0.065f, 0.085f, 0.85f);
        const FLinearColor TC = M.bUnlocked ? FLinearColor(1.f, 0.86f, 0.28f, 1.f) : FLinearColor(0.62f, 0.68f, 0.72f, 0.85f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, MY2, CellW, CellH, BG);
        const FString MedalNameStr = (M.bUnlocked ? TEXT("* ") : TEXT("- ")) + M.Name;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MedalNameStr, CellW - 12.f, 0.64f), X + 6.f, MY2 + 4.f, TC, 0.64f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, M.bUnlocked ? TEXT("UNLOCKED") : TEXT("LOCKED"), CellW - 12.f, 0.56f), X + 6.f, MY2 + SubOffsetY, M.bUnlocked ? FLinearColor(0.32f, 0.94f, 0.50f, 1.f) : FLinearColor(0.45f, 0.50f, 0.54f, 0.75f), 0.56f);
    }
}

void AWW3HUD::DrawMapEditorOverlay()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float PW = 250.f, PH = 384.f;
    const float PX = Canvas->ClipX - PW - 10.f;
    const float PY = FMath::Min(bShowExtraToolsRow ? 92.f : 68.f, FMath::Max(58.f, FloatingBarTopY - 8.f - PH));
    RegisterPanelBlocker(PX, PY, PW, PH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PW, PH, FLinearColor(0.03f, 0.045f, 0.065f, 0.95f), FLinearColor(0.74f, 0.54f, 0.98f, 0.92f), FLinearColor(0.76f, 0.56f, 0.98f, 1.f), true);
    const FString EditorHdr = FString::Printf(TEXT("MAP EDITOR [F4] (%d props)"), GM->CustomMapProps.Num());
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, EditorHdr, PW - 48.f, 0.74f), PX + 12.f, PY + 10.f, FLinearColor(0.84f, 0.70f, 1.f, 1.f), 0.74f);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 30.f, PY + 8.f, 22.f, 22.f, MousePos, false, true, FLinearColor(0.96f, 0.30f, 0.22f));
    RegisterClickRect(PX + PW - 30.f, PY + 8.f, 22.f, 22.f, TEXT("EditorToggle"));

    static const TCHAR* BrushNames[15] = {
        TEXT("Move"), TEXT("Raise"), TEXT("Water"), TEXT("Flat"), TEXT("River"),
        TEXT("Bridge"), TEXT("Road"), TEXT("Forest"), TEXT("Rocks"), TEXT("Town"),
        TEXT("Oil"), TEXT("Hamlet"), TEXT("Supply"), TEXT("Start"), TEXT("Erase")
    };
    float Y = PY + 38.f;
    const float BW = (PW - 32.f) / 3.f;
    for (int32 i = 0; i < 15; ++i)
    {
        const float BX = PX + 12.f + (i % 3) * (BW + 4.f);
        const float BY = Y + (i / 3) * 28.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, BrushNames[i], TEXT(""), BX, BY, BW, 24.f, MousePos, (int32)GM->EditorBrush == i, true, i == 14 ? FLinearColor(0.98f, 0.30f, 0.22f) : FLinearColor(0.46f, 0.84f, 0.98f));
        RegisterClickRect(BX, BY, BW, 24.f, TEXT("EdBrush"), i);
    }

    Y += 5 * 28.f + 10.f;
    static const TCHAR* SymNames[3] = { TEXT("Sym: OFF"), TEXT("Sym: L<->R"), TEXT("Sym: 4-WAY") };
    static const TCHAR* BioNames[3] = { TEXT("Biome: Desert"), TEXT("Biome: Green"), TEXT("Biome: Snow") };
    const float HW = (PW - 28.f) * 0.5f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, SymNames[GM->EditorSymmetry % 3], TEXT(""), PX + 12.f, Y, HW, 26.f, MousePos, true, true, FLinearColor(0.96f, 0.78f, 0.24f));
    RegisterClickRect(PX + 12.f, Y, HW, 26.f, TEXT("EdSym"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, BioNames[GM->EditorBiome % 3], TEXT(""), PX + 16.f + HW, Y, HW, 26.f, MousePos, false, true, FLinearColor(0.32f, 0.92f, 0.54f));
    RegisterClickRect(PX + 16.f + HW, Y, HW, 26.f, TEXT("EdBiome"));

    Y += 34.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("FAIR-PLAY CHECK"), TEXT(""), PX + 12.f, Y, PW - 24.f, 26.f, MousePos, false, true, FLinearColor(0.36f, 0.86f, 0.98f));
    RegisterClickRect(PX + 12.f, Y, PW - 24.f, 26.f, TEXT("EdFairPlay"));
    Y += 32.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SAVE MAP"), TEXT(""), PX + 12.f, Y, HW, 26.f, MousePos, false, true, FLinearColor(0.32f, 0.92f, 0.52f));
    RegisterClickRect(PX + 12.f, Y, HW, 26.f, TEXT("EdSave"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("LOAD MAP"), TEXT(""), PX + 16.f + HW, Y, HW, 26.f, MousePos, false, true, FLinearColor(0.96f, 0.76f, 0.24f));
    RegisterClickRect(PX + 16.f + HW, Y, HW, 26.f, TEXT("EdLoad"));
    Y += 34.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("> PLAY THIS MAP"), TEXT(""), PX + 12.f, Y, PW - 24.f, 30.f, MousePos, true, true, FLinearColor(0.28f, 0.96f, 0.46f));
    RegisterClickRect(PX + 12.f, Y, PW - 24.f, 30.f, TEXT("EdPlay"));
}
