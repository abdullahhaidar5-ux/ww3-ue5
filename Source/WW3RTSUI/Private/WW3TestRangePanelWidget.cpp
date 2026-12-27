#include "WW3TestRangePanelWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace WW3TestRangeStyle
{
    static const FLinearColor GlassBg(0.028f, 0.032f, 0.038f, 0.95f);
    static const FLinearColor InsetBg(0.018f, 0.021f, 0.026f, 0.97f);
    static const FLinearColor CardNormal(0.056f, 0.062f, 0.070f, 0.96f);
    static const FLinearColor CardHover(0.118f, 0.128f, 0.144f, 0.99f);
    static const FLinearColor CardPress(0.038f, 0.042f, 0.048f, 0.99f);

    static const FLinearColor PrimaryNormal(0.115f, 0.158f, 0.105f, 0.97f);
    static const FLinearColor PrimaryHover(0.175f, 0.240f, 0.152f, 1.00f);
    static const FLinearColor PrimaryPress(0.085f, 0.118f, 0.078f, 1.00f);

    static const FLinearColor DangerNormal(0.24f, 0.072f, 0.066f, 0.97f);
    static const FLinearColor DangerHover(0.36f, 0.105f, 0.092f, 1.00f);
    static const FLinearColor DangerPress(0.16f, 0.050f, 0.045f, 1.00f);

    static const FLinearColor GoldAccent(0.98f, 0.82f, 0.34f, 1.0f);
    static const FLinearColor SteelBorder(0.46f, 0.44f, 0.36f, 0.95f);
    static const FLinearColor OliveBorder(0.64f, 0.54f, 0.32f, 0.95f);
    static const FLinearColor CrispWhite(0.98f, 0.97f, 0.94f, 1.0f);
    static const FLinearColor SubtitleSilver(0.88f, 0.90f, 0.92f, 1.0f);
    static const FLinearColor MutedText(0.76f, 0.80f, 0.85f, 1.0f);

    static const FLinearColor BlueAccent(0.32f, 0.78f, 1.00f, 1.0f);
    static const FLinearColor RedAccent(0.98f, 0.36f, 0.30f, 1.0f);
    static const FLinearColor GreenAccent(0.34f, 0.94f, 0.52f, 1.0f);
    static const FLinearColor AmberAccent(0.98f, 0.68f, 0.24f, 1.0f);

    static const FVector2D ShadowOffset(1.f, 1.f);
    static const FLinearColor ShadowColor(0.f, 0.f, 0.f, 0.85f);

    static FSlateFontInfo Font(int32 Size, bool bBold = false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::Max(10, Size));
    }

    static FString FormatShortSideNation(const FString& Raw)
    {
        FString Out = Raw.TrimStartAndEnd();
        int32 SlashIdx = INDEX_NONE;
        if (Out.FindChar(TEXT('/'), SlashIdx) && SlashIdx > 0)
        {
            Out = Out.Left(SlashIdx).TrimEnd();
        }
        if (Out.Equals(TEXT("United States"), ESearchCase::IgnoreCase) || Out.Equals(TEXT("United States of America"), ESearchCase::IgnoreCase))
        {
            return TEXT("USA");
        }
        if (Out.Equals(TEXT("United Kingdom"), ESearchCase::IgnoreCase))
        {
            return TEXT("UK");
        }
        if (Out.Equals(TEXT("Saudi Arabia"), ESearchCase::IgnoreCase))
        {
            return TEXT("Saudi");
        }
        if (Out.Equals(TEXT("North Korea"), ESearchCase::IgnoreCase))
        {
            return TEXT("DPRK");
        }
        if (Out.Equals(TEXT("South Korea"), ESearchCase::IgnoreCase))
        {
            return TEXT("S. Korea");
        }
        if (Out.Equals(TEXT("United Arab Emirates"), ESearchCase::IgnoreCase))
        {
            return TEXT("UAE");
        }
        return Out;
    }

    static float ComputeMaxPanelHeight()
    {
        if (GEngine && GEngine->GameViewport)
        {
            FVector2D ViewSize(1920.f, 1080.f);
            GEngine->GameViewport->GetViewportSize(ViewSize);
            if (ViewSize.Y > 100.f)
            {
                const float DpiScale = FMath::Max(0.55f, static_cast<float>(ViewSize.Y) / 1080.f);
                const float AvailSlateH = (static_cast<float>(ViewSize.Y) * 0.788f / DpiScale) - 96.f;
                return FMath::Clamp(AvailSlateH, 400.f, 740.f);
            }
        }
        return 600.f;
    }

    static FSlateBrush MakeSolidBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlinePx = 1.f)
    {
        FSlateBrush B;
        B.DrawAs = ESlateBrushDrawType::RoundedBox;
        B.TintColor = FSlateColor(Fill);
        B.OutlineSettings.Color = FSlateColor(Outline);
        B.OutlineSettings.Width = OutlinePx;
        B.OutlineSettings.CornerRadii = FVector4(2.f, 2.f, 2.f, 2.f);
        B.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
        return B;
    }
}

UWW3TestRangePanelWidget::UWW3TestRangePanelWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(false);
    SetConsumePointerInput(false);
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}

void UWW3TestRangePanelWidget::InitStyles()
{
    if (bStylesInitialized)
    {
        return;
    }
    bStylesInitialized = true;

    BaseBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    BaseBtnStyle.SetNormal(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::CardNormal, FLinearColor(0.34f, 0.36f, 0.40f, 0.65f), 1.0f));
    BaseBtnStyle.SetHovered(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::CardHover, WW3TestRangeStyle::GoldAccent, 1.2f));
    BaseBtnStyle.SetPressed(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::CardPress, WW3TestRangeStyle::GoldAccent, 1.2f));

    PrimaryBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    PrimaryBtnStyle.SetNormal(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::PrimaryNormal, FLinearColor(0.56f, 0.50f, 0.28f, 0.92f), 1.0f));
    PrimaryBtnStyle.SetHovered(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::PrimaryHover, WW3TestRangeStyle::GoldAccent, 1.4f));
    PrimaryBtnStyle.SetPressed(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::PrimaryPress, WW3TestRangeStyle::GoldAccent, 1.4f));

    DangerBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    DangerBtnStyle.SetNormal(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::DangerNormal, FLinearColor(0.64f, 0.24f, 0.20f, 0.85f), 1.0f));
    DangerBtnStyle.SetHovered(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::DangerHover, FLinearColor(0.96f, 0.40f, 0.32f, 1.0f), 1.3f));
    DangerBtnStyle.SetPressed(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::DangerPress, FLinearColor(0.96f, 0.40f, 0.32f, 1.0f), 1.3f));

    SearchBoxStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
    SearchBoxStyle.SetBackgroundImageNormal(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::InsetBg, WW3TestRangeStyle::SteelBorder, 1.0f));
    SearchBoxStyle.SetBackgroundImageHovered(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::CardNormal, WW3TestRangeStyle::OliveBorder, 1.2f));
    SearchBoxStyle.SetBackgroundImageFocused(WW3TestRangeStyle::MakeSolidBrush(WW3TestRangeStyle::InsetBg, WW3TestRangeStyle::GoldAccent, 1.4f));
    SearchBoxStyle.SetForegroundColor(WW3TestRangeStyle::CrispWhite);
    SearchBoxStyle.SetFocusedForegroundColor(WW3TestRangeStyle::CrispWhite);
    SearchBoxStyle.SetPadding(FMargin(6.f, 4.f));
}

FString UWW3TestRangePanelWidget::GetCategoryLabel(EWW3TestRangeCategory Category)
{
    switch (Category)
    {
    case EWW3TestRangeCategory::SuperHeavy: return TEXT("Super-Heavy & Bosses");
    case EWW3TestRangeCategory::Infantry:   return TEXT("Infantry & Leaders");
    case EWW3TestRangeCategory::Armor:      return TEXT("Armor & Vehicles");
    case EWW3TestRangeCategory::Air:        return TEXT("Air & Drones");
    case EWW3TestRangeCategory::Naval:      return TEXT("Naval");
    case EWW3TestRangeCategory::Buildings:  return TEXT("Buildings (Instant)");
    default:                                return TEXT("Units");
    }
}

FString UWW3TestRangePanelWidget::GetAIModeShortLabel(int32 AIMode)
{
    switch (FMath::Clamp(AIMode, 0, 5))
    {
    case 0:  return TEXT("OFF (Passive)");
    case 1:  return TEXT("Defend");
    case 2:  return TEXT("Easy");
    case 3:  return TEXT("Normal");
    case 4:  return TEXT("Hard");
    case 5:  return TEXT("Brutal");
    default: return TEXT("OFF (Passive)");
    }
}

FString UWW3TestRangePanelWidget::GetAIModeDisplayLabel(int32 AIMode)
{
    switch (FMath::Clamp(AIMode, 0, 5))
    {
    case 0:  return TEXT("Passive (OFF)");
    case 1:  return TEXT("Defend Only");
    case 2:  return TEXT("Easy");
    case 3:  return TEXT("Normal");
    case 4:  return TEXT("Hard");
    case 5:  return TEXT("Brutal");
    default: return TEXT("Passive (OFF)");
    }
}

FLinearColor UWW3TestRangePanelWidget::GetAIModeColor(int32 AIMode)
{
    switch (FMath::Clamp(AIMode, 0, 5))
    {
    case 0:  return WW3TestRangeStyle::GreenAccent;
    case 1:  return WW3TestRangeStyle::BlueAccent;
    case 2:  return WW3TestRangeStyle::GoldAccent;
    case 3:  return WW3TestRangeStyle::AmberAccent;
    case 4:
    case 5:  return WW3TestRangeStyle::RedAccent;
    default: return WW3TestRangeStyle::GreenAccent;
    }
}

void UWW3TestRangePanelWidget::SetCollapsed(bool bInCollapsed)
{
    bCollapsed = bInCollapsed;
}

void UWW3TestRangePanelWidget::SetActiveTab(int32 InTabIndex)
{
    ActiveTabIdx = FMath::Clamp(InTabIndex, 0, 2);
}

void UWW3TestRangePanelWidget::SyncState(const FWW3TestRangePanelState& InState)
{
    const bool bSideChanged = (State.SpawnSide != InState.SpawnSide);
    const bool bRosterChanged = (State.Roster != InState.Roster);
    const bool bFirstSync = SelectedSpawnKey.IsNone();

    State = InState;

    if (bFirstSync && !State.PendingSpawnKey.IsNone())
    {
        SelectedSpawnKey = State.PendingSpawnKey;
        bSelectedSpawnIsBuilding = State.bPendingIsBuilding;
    }

    if (bRosterChanged || bFirstSync)
    {
        if (State.Roster.Num() > 0 && !FindSelectedItem())
        {
            bool bMatched = false;
            if (!State.PendingSpawnKey.IsNone())
            {
                for (const FWW3TestRangeSpawnItem& Item : State.Roster)
                {
                    if (Item.Key == State.PendingSpawnKey && Item.bIsBuilding == State.bPendingIsBuilding)
                    {
                        SelectedSpawnKey = Item.Key;
                        bSelectedSpawnIsBuilding = Item.bIsBuilding;
                        bMatched = true;
                        break;
                    }
                }
            }
            if (!bMatched)
            {
                for (const FWW3TestRangeSpawnItem& Item : State.Roster)
                {
                    if (Item.Key == TEXT("tank") && !Item.bIsBuilding)
                    {
                        SelectedSpawnKey = Item.Key;
                        bSelectedSpawnIsBuilding = false;
                        bMatched = true;
                        break;
                    }
                }
            }
            if (!bMatched)
            {
                SelectedSpawnKey = State.Roster[0].Key;
                bSelectedSpawnIsBuilding = State.Roster[0].bIsBuilding;
            }
        }
        else if (State.Roster.IsEmpty())
        {
            SelectedSpawnKey = NAME_None;
            bSelectedSpawnIsBuilding = false;
        }
    }

    if (bSideChanged || bRosterChanged || bFirstSync)
    {
        RebuildRosterList();
    }
}

const FWW3TestRangeSpawnItem* UWW3TestRangePanelWidget::FindSelectedItem() const
{
    if (SelectedSpawnKey.IsNone())
    {
        return nullptr;
    }
    for (const FWW3TestRangeSpawnItem& Item : State.Roster)
    {
        if (Item.Key == SelectedSpawnKey && Item.bIsBuilding == bSelectedSpawnIsBuilding)
        {
            return &Item;
        }
    }
    for (const FWW3TestRangeSpawnItem& Item : State.Roster)
    {
        if (Item.Key == SelectedSpawnKey)
        {
            return &Item;
        }
    }
    return nullptr;
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::MakeReactiveButton(
    TAttribute<FText> LabelAttr,
    TAttribute<bool> ActiveAttr,
    FLinearColor ActiveBorderCol,
    FLinearColor ActiveFillCol,
    FOnClicked OnClicked,
    int32 FontPt,
    FMargin ContentPad,
    bool bDangerBase)
{
    InitStyles();
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const FButtonStyle* StylePtr = bDangerBase ? &DangerBtnStyle : &BaseBtnStyle;

    return SNew(SBorder)
        .Clipping(EWidgetClipping::ClipToBounds)
        .BorderImage(WhiteBrush)
        .BorderBackgroundColor_Lambda([ActiveAttr, ActiveBorderCol, bDangerBase]()
        {
            if (ActiveAttr.Get(false))
            {
                return ActiveBorderCol;
            }
            return bDangerBase ? FLinearColor(0.55f, 0.22f, 0.18f, 0.70f) : FLinearColor(0.28f, 0.30f, 0.34f, 0.75f);
        })
        .Padding(FMargin(1.f))
        [
            SNew(SButton)
            .ButtonStyle(StylePtr)
            .ContentPadding(ContentPad)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .ButtonColorAndOpacity_Lambda([ActiveAttr, ActiveFillCol]()
            {
                return ActiveAttr.Get(false) ? ActiveFillCol : FLinearColor::White;
            })
            .OnClicked(OnClicked)
            [
                SNew(STextBlock)
                .Text(LabelAttr)
                .Font(WW3TestRangeStyle::Font(FontPt, true))
                .Justification(ETextJustify::Center)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity_Lambda([ActiveAttr, ActiveBorderCol]()
                {
                    return ActiveAttr.Get(false) ? ActiveBorderCol : WW3TestRangeStyle::CrispWhite;
                })
                .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
            ]
        ];
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::RebuildWidget()
{
    InitStyles();
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);

    TSharedRef<SWidget> Root =
        SNew(SOverlay)
        .Visibility(EVisibility::SelfHitTestInvisible)
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Top)
        .Padding(FMargin(0.f, 66.f, 10.f, 10.f))
        [
            SNew(SBox)
            .WidthOverride(344.f)
            .MaxDesiredHeight_Lambda([]()
            {
                return FOptionalSize(WW3TestRangeStyle::ComputeMaxPanelHeight());
            })
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3TestRangeStyle::SteelBorder)
                .Padding(FMargin(1.5f))
                [
                    SNew(SVerticalBox)
                    // Signature top brushed-brass tactical rail
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).HeightOverride(2.f)
                        [
                            SNew(SBorder)
                            .BorderImage(WhiteBrush)
                            .BorderBackgroundColor(WW3TestRangeStyle::GoldAccent)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(WW3TestRangeStyle::GlassBg)
                        .Padding(FMargin(8.f, 6.f))
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                BuildHeaderSection()
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(SVerticalBox)
                                .Visibility_Lambda([WeakThis]()
                                {
                                    const UWW3TestRangePanelWidget* Self = WeakThis.Get();
                                    return (Self && !Self->bCollapsed) ? EVisibility::Visible : EVisibility::Collapsed;
                                })
                                // 3-Tab Navigation Bar: SPAWN | ENEMY AI | GOD MODE
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 6.f))
                                [
                                    SNew(SHorizontalBox)
                                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
                                    [
                                        MakeReactiveButton(
                                            FText::FromString(TEXT("SPAWN")),
                                            TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->ActiveTabIdx == 0; }),
                                            WW3TestRangeStyle::GoldAccent,
                                            FLinearColor(1.45f, 1.35f, 0.95f, 1.f),
                                            FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->SetActiveTab(0); return FReply::Handled(); }),
                                            10, FMargin(2.f, 5.f))
                                    ]
                                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f))
                                    [
                                        MakeReactiveButton(
                                            FText::FromString(TEXT("ENEMY AI")),
                                            TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->ActiveTabIdx == 1; }),
                                            WW3TestRangeStyle::GoldAccent,
                                            FLinearColor(1.45f, 1.35f, 0.95f, 1.f),
                                            FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->SetActiveTab(1); return FReply::Handled(); }),
                                            10, FMargin(2.f, 5.f))
                                    ]
                                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
                                    [
                                        MakeReactiveButton(
                                            FText::FromString(TEXT("GOD MODE")),
                                            TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->ActiveTabIdx == 2; }),
                                            WW3TestRangeStyle::GoldAccent,
                                            FLinearColor(1.45f, 1.35f, 0.95f, 1.f),
                                            FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->SetActiveTab(2); return FReply::Handled(); }),
                                            10, FMargin(2.f, 5.f))
                                    ]
                                ]
                                // Tab body switcher (preserves search box focus & scroll position across SyncState/tab flips)
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(SBox)
                                    .MaxDesiredHeight_Lambda([]()
                                    {
                                        return FOptionalSize(FMath::Max(240.f, WW3TestRangeStyle::ComputeMaxPanelHeight() - 108.f));
                                    })
                                    [
                                        SNew(SScrollBox)
                                        .Orientation(Orient_Vertical)
                                        .ScrollBarAlwaysVisible(false)
                                        .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
                                        + SScrollBox::Slot()
                                        [
                                            SNew(SWidgetSwitcher)
                                            .WidgetIndex_Lambda([WeakThis]()
                                            {
                                                const UWW3TestRangePanelWidget* Self = WeakThis.Get();
                                                return Self ? Self->ActiveTabIdx : 0;
                                            })
                                            + SWidgetSwitcher::Slot()[ BuildSpawnTab() ]
                                            + SWidgetSwitcher::Slot()[ BuildEnemyAITab() ]
                                            + SWidgetSwitcher::Slot()[ BuildGodModeTab() ]
                                        ]
                                    ]
                                ]
                            ]
                        ]
                    ]
                ]
            ]
        ];

    RebuildRosterList();
    return Root;
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::BuildHeaderSection()
{
    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("TEST RANGE")))
                .Font(WW3TestRangeStyle::Font(13, true))
                .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).HAlign(HAlign_Right).Padding(FMargin(6.f, 0.f))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text_Lambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString(FString::Printf(TEXT("%d Blue"), S ? S->State.BlueCount : 0));
                    })
                    .Font(WW3TestRangeStyle::Font(11, true))
                    .ColorAndOpacity(WW3TestRangeStyle::BlueAccent)
                    .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                    .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT(" · ")))
                    .Font(WW3TestRangeStyle::Font(11, true))
                    .ColorAndOpacity(WW3TestRangeStyle::MutedText)
                ]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text_Lambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString(FString::Printf(TEXT("%d Red"), S ? S->State.RedCount : 0));
                    })
                    .Font(WW3TestRangeStyle::Font(11, true))
                    .ColorAndOpacity(WW3TestRangeStyle::RedAccent)
                    .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                    .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SButton)
                .ButtonStyle(&BaseBtnStyle)
                .ContentPadding(FMargin(6.f, 2.f))
                .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        S->SetCollapsed(!S->bCollapsed);
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(STextBlock)
                    .Text_Lambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString((S && S->bCollapsed) ? TEXT("▸") : TEXT("▾"));
                    })
                    .Font(WW3TestRangeStyle::Font(12, true))
                    .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                ]
            ]
        ]
        // Quick Enemy AI status pill toggle in header
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor_Lambda([WeakThis]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                return GetAIModeColor(S ? S->State.AIMode : 0);
            })
            .Padding(FMargin(1.f))
            [
                SNew(SButton)
                .ButtonStyle(&BaseBtnStyle)
                .ContentPadding(FMargin(6.f, 2.f))
                .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        const int32 NextMode = (S->State.AIMode + 1) % 6;
                        S->State.AIMode = NextMode;
                        S->OnSetAIMode.ExecuteIfBound(NextMode);
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([WeakThis]()
                        {
                            const UWW3TestRangePanelWidget* S = WeakThis.Get();
                            return FText::FromString(FString::Printf(TEXT("Enemy: %s"), *GetAIModeShortLabel(S ? S->State.AIMode : 0)));
                        })
                        .Font(WW3TestRangeStyle::Font(10, true))
                        .ColorAndOpacity_Lambda([WeakThis]()
                        {
                            const UWW3TestRangePanelWidget* S = WeakThis.Get();
                            return GetAIModeColor(S ? S->State.AIMode : 0);
                        })
                        .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                        .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TEXT("Cycle ↻")))
                        .Font(WW3TestRangeStyle::Font(10, false))
                        .ColorAndOpacity(WW3TestRangeStyle::MutedText)
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::BuildSpawnTab()
{
    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    return SNew(SVerticalBox)
        // Blue / Red Side Switcher
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 5.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    TAttribute<FText>::CreateLambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        const FString RawNat = (S && !S->State.BlueNationName.IsEmpty()) ? S->State.BlueNationName : TEXT("Blue");
                        return FText::FromString(FString::Printf(TEXT("Blue (%s)"), *WW3TestRangeStyle::FormatShortSideNation(RawNat)));
                    }),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.SpawnSide == 0; }),
                    WW3TestRangeStyle::BlueAccent,
                    FLinearColor(0.85f, 1.35f, 1.65f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            if (S->State.SpawnSide != 0)
                            {
                                S->State.SpawnSide = 0;
                                S->RebuildRosterList();
                            }
                            S->OnSpawnSideChanged.ExecuteIfBound(0);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [
                MakeReactiveButton(
                    TAttribute<FText>::CreateLambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        const FString RawNat = (S && !S->State.RedNationName.IsEmpty()) ? S->State.RedNationName : TEXT("Red");
                        return FText::FromString(FString::Printf(TEXT("Red (%s)"), *WW3TestRangeStyle::FormatShortSideNation(RawNat)));
                    }),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.SpawnSide == 1; }),
                    WW3TestRangeStyle::RedAccent,
                    FLinearColor(1.65f, 0.90f, 0.85f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            if (S->State.SpawnSide != 1)
                            {
                                S->State.SpawnSide = 1;
                                S->RebuildRosterList();
                            }
                            S->OnSpawnSideChanged.ExecuteIfBound(1);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f))
            ]
        ]
        // Search filter input box
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 5.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                SAssignNew(SearchTextBox, SEditableTextBox)
                .Style(&SearchBoxStyle)
                .Font(WW3TestRangeStyle::Font(11, false))
                .HintText(FText::FromString(TEXT("Search units or buildings…")))
                .ClearKeyboardFocusOnCommit(true)
                .OnTextChanged_Lambda([WeakThis](const FText& NewText)
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        S->SearchQuery = NewText.ToString().TrimStartAndEnd();
                        S->RebuildRosterList();
                    }
                })
                .OnKeyDownHandler_Lambda([](const FGeometry&, const FKeyEvent& KeyEvent)
                {
                    if (KeyEvent.GetKey() == EKeys::Escape)
                    {
                        FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
                        return FReply::Handled();
                    }
                    return FReply::Unhandled();
                })
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(3.f, 0.f, 0.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&BaseBtnStyle)
                .ContentPadding(FMargin(6.f, 3.f))
                .Visibility_Lambda([WeakThis]()
                {
                    const UWW3TestRangePanelWidget* S = WeakThis.Get();
                    return (S && !S->SearchQuery.IsEmpty()) ? EVisibility::Visible : EVisibility::Collapsed;
                })
                .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        S->SearchQuery.Reset();
                        if (S->SearchTextBox.IsValid())
                        {
                            S->SearchTextBox->SetText(FText::GetEmpty());
                        }
                        S->RebuildRosterList();
                        FSlateApplication::Get().ClearKeyboardFocus(EFocusCause::SetDirectly);
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("X")))
                    .Font(WW3TestRangeStyle::Font(10, true))
                    .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                ]
            ]
        ]
        // Scrollable 6-category roster list
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3TestRangeStyle::InsetBg)
            .Padding(FMargin(3.f))
            [
                SNew(SBox)
                .MinDesiredHeight(104.f)
                .MaxDesiredHeight_Lambda([]()
                {
                    const float MaxPanelH = WW3TestRangeStyle::ComputeMaxPanelHeight();
                    return FOptionalSize(FMath::Clamp(MaxPanelH - 392.f, 110.f, 218.f));
                })
                [
                    SAssignNew(RosterScrollBox, SScrollBox)
                    .Orientation(Orient_Vertical)
                    .ScrollBarAlwaysVisible(false)
                    .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
                    + SScrollBox::Slot()
                    [
                        SAssignNew(RosterListBox, SVerticalBox)
                    ]
                ]
            ]
        ]
        // Active selected brush banner
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(STextBlock)
            .Clipping(EWidgetClipping::ClipToBounds)
            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
            .Text_Lambda([WeakThis]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                if (S)
                {
                    if (const FWW3TestRangeSpawnItem* Item = S->FindSelectedItem())
                    {
                        const FString SideLabel = (S->State.SpawnSide == 0) ? TEXT("Blue") : TEXT("Red");
                        return FText::FromString(FString::Printf(TEXT("Brush [%s]: %s (%dx)"),
                            *SideLabel, *Item->DisplayName, FMath::Max(1, S->State.BatchQty)));
                    }
                }
                return FText::FromString(TEXT("Select a unit or building above"));
            })
            .Font(WW3TestRangeStyle::Font(10, true))
            .ColorAndOpacity(WW3TestRangeStyle::SubtitleSilver)
        ]
        // Batch Qty (1x / 5x / 10x) + Spawn
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("1x")),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.BatchQty == 1; }),
                    WW3TestRangeStyle::GoldAccent, FLinearColor(1.4f, 1.3f, 0.9f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->State.BatchQty = 1; return FReply::Handled(); }),
                    11, FMargin(8.f, 4.f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("5x")),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.BatchQty == 5; }),
                    WW3TestRangeStyle::GoldAccent, FLinearColor(1.4f, 1.3f, 0.9f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->State.BatchQty = 5; return FReply::Handled(); }),
                    11, FMargin(8.f, 4.f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(2.f, 0.f, 4.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("10x")),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.BatchQty == 10; }),
                    WW3TestRangeStyle::GoldAccent, FLinearColor(1.4f, 1.3f, 0.9f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3TestRangePanelWidget* S = WeakThis.Get()) S->State.BatchQty = 10; return FReply::Handled(); }),
                    11, FMargin(7.f, 4.f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                SNew(SButton)
                .ButtonStyle(&PrimaryBtnStyle)
                .ContentPadding(FMargin(8.f, 4.f))
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        const FWW3TestRangeSpawnItem* Item = S->FindSelectedItem();
                        if (!Item && S->State.Roster.Num() > 0)
                        {
                            Item = &S->State.Roster[0];
                            S->SelectedSpawnKey = Item->Key;
                            S->bSelectedSpawnIsBuilding = Item->bIsBuilding;
                        }
                        if (Item)
                        {
                            const int32 Qty = FMath::Max(1, S->State.BatchQty);
                            S->OnSpawnRequested.ExecuteIfBound(Item->Key, S->State.SpawnSide, Qty, Item->bIsBuilding);
                        }
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("Spawn")))
                    .Font(WW3TestRangeStyle::Font(11, true))
                    .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                    .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                    .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                ]
            ]
        ]
        // Click Map toggle + Send Wave
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    TAttribute<FText>::CreateLambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString((S && S->State.bClickMap) ? TEXT("Click Map: ON") : TEXT("Click Map: OFF"));
                    }),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.bClickMap; }),
                    WW3TestRangeStyle::GreenAccent, FLinearColor(0.9f, 1.55f, 1.0f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->State.bClickMap = !S->State.bClickMap;
                            S->OnToggleClickMap.ExecuteIfBound(S->State.bClickMap);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("Send Wave")),
                    false,
                    WW3TestRangeStyle::AmberAccent, FLinearColor::White,
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->OnSendWave.ExecuteIfBound();
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f))
            ]
        ]
        // Compact Spawn Beacon Pin placement row: [Set Blue Pin] / [Set Red Pin] (fits cleanly at 720p)
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    TAttribute<FText>::CreateLambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString((S && S->State.bSettingBluePin) ? TEXT("Click Map: Blue Pin") : TEXT("Set Blue Pin"));
                    }),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.bSettingBluePin; }),
                    WW3TestRangeStyle::BlueAccent, FLinearColor(0.85f, 1.35f, 1.65f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            const bool bNext = !S->State.bSettingBluePin;
                            S->State.bSettingBluePin = bNext;
                            S->State.bSettingRedPin = false;
                            S->OnSetSpawnPinMode.ExecuteIfBound(0);
                        }
                        return FReply::Handled();
                    }),
                    10, FMargin(4.f, 3.f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [
                MakeReactiveButton(
                    TAttribute<FText>::CreateLambda([WeakThis]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        return FText::FromString((S && S->State.bSettingRedPin) ? TEXT("Click Map: Red Pin") : TEXT("Set Red Pin"));
                    }),
                    TAttribute<bool>::CreateLambda([WeakThis]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.bSettingRedPin; }),
                    WW3TestRangeStyle::RedAccent, FLinearColor(1.65f, 0.90f, 0.85f, 1.f),
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            const bool bNext = !S->State.bSettingRedPin;
                            S->State.bSettingRedPin = bNext;
                            S->State.bSettingBluePin = false;
                            S->OnSetSpawnPinMode.ExecuteIfBound(1);
                        }
                        return FReply::Handled();
                    }),
                    10, FMargin(4.f, 3.f))
            ]
        ]
        // Clear Red / Clear Blue
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("Clear Red")),
                    false,
                    WW3TestRangeStyle::RedAccent, FLinearColor::White,
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->OnClearSide.ExecuteIfBound(1);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f), true)
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(TEXT("Clear Blue")),
                    false,
                    WW3TestRangeStyle::BlueAccent, FLinearColor::White,
                    FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->OnClearSide.ExecuteIfBound(0);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 4.f))
            ]
        ];
}

void UWW3TestRangePanelWidget::RebuildRosterList()
{
    if (!RosterListBox.IsValid())
    {
        return;
    }

    RosterListBox->ClearChildren();

    static const EWW3TestRangeCategory CategoryOrder[6] = {
        EWW3TestRangeCategory::SuperHeavy,
        EWW3TestRangeCategory::Infantry,
        EWW3TestRangeCategory::Armor,
        EWW3TestRangeCategory::Air,
        EWW3TestRangeCategory::Naval,
        EWW3TestRangeCategory::Buildings
    };

    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const FString QueryLower = SearchQuery.ToLower();
    int32 TotalShown = 0;

    for (EWW3TestRangeCategory Cat : CategoryOrder)
    {
        const FString CatLabel = GetCategoryLabel(Cat);
        TArray<const FWW3TestRangeSpawnItem*> Matching;
        for (const FWW3TestRangeSpawnItem& Item : State.Roster)
        {
            if (Item.Category != Cat)
            {
                continue;
            }
            if (!QueryLower.IsEmpty())
            {
                const bool bMatchName = Item.DisplayName.ToLower().Contains(QueryLower);
                const bool bMatchKey = Item.Key.ToString().ToLower().Contains(QueryLower);
                const bool bMatchCat = CatLabel.ToLower().Contains(QueryLower);
                if (!bMatchName && !bMatchKey && !bMatchCat)
                {
                    continue;
                }
            }
            Matching.Add(&Item);
        }

        if (Matching.IsEmpty())
        {
            continue;
        }

        TotalShown += Matching.Num();

        // Category header
        FString HeaderText = CatLabel.ToUpper();
        if (Cat == EWW3TestRangeCategory::Naval && !State.bHasWater)
        {
            HeaderText += TEXT(" (WATER)");
        }
        RosterListBox->AddSlot().AutoHeight().Padding(FMargin(2.f, 5.f, 2.f, 2.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(HeaderText))
            .Font(WW3TestRangeStyle::Font(10, true))
            .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
            .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
            .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
        ];

        for (const FWW3TestRangeSpawnItem* Item : Matching)
        {
            const FName ItemKey = Item->Key;
            const bool bItemBuilding = Item->bIsBuilding;
            const FString ItemName = Item->DisplayName.IsEmpty() ? ItemKey.ToString() : Item->DisplayName;
            const FString CostStr = (Item->Cost > 0) ? FString::Printf(TEXT("$%d"), Item->Cost) : TEXT("FREE");

            RosterListBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 1.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor_Lambda([WeakThis, ItemKey, bItemBuilding]()
                {
                    const UWW3TestRangePanelWidget* S = WeakThis.Get();
                    const bool bSelected = S && S->SelectedSpawnKey == ItemKey && S->bSelectedSpawnIsBuilding == bItemBuilding;
                    if (bSelected)
                    {
                        return (S->State.SpawnSide == 0) ? WW3TestRangeStyle::BlueAccent : WW3TestRangeStyle::RedAccent;
                    }
                    return FLinearColor(0.20f, 0.22f, 0.26f, 0.55f);
                })
                .Padding(FMargin(1.f))
                [
                    SNew(SButton)
                    .ButtonStyle(&BaseBtnStyle)
                    .ContentPadding(FMargin(6.f, 3.f))
                    .ButtonColorAndOpacity_Lambda([WeakThis, ItemKey, bItemBuilding]()
                    {
                        const UWW3TestRangePanelWidget* S = WeakThis.Get();
                        const bool bSelected = S && S->SelectedSpawnKey == ItemKey && S->bSelectedSpawnIsBuilding == bItemBuilding;
                        if (bSelected)
                        {
                            return (S->State.SpawnSide == 0)
                                ? FLinearColor(0.85f, 1.35f, 1.65f, 1.f)
                                : FLinearColor(1.65f, 0.90f, 0.85f, 1.f);
                        }
                        return FLinearColor::White;
                    })
                    .OnClicked(FOnClicked::CreateLambda([WeakThis, ItemKey, bItemBuilding]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->SelectedSpawnKey = ItemKey;
                            S->bSelectedSpawnIsBuilding = bItemBuilding;
                            S->OnSelectSpawnItem.ExecuteIfBound(ItemKey, S->State.SpawnSide, bItemBuilding);
                        }
                        return FReply::Handled();
                    }))
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Clipping(EWidgetClipping::ClipToBounds)
                            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                            .Text(FText::FromString(ItemName))
                            .Font(WW3TestRangeStyle::Font(11, false))
                            .ColorAndOpacity(WW3TestRangeStyle::CrispWhite)
                            .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                            .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(6.f, 0.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(CostStr))
                            .Font(WW3TestRangeStyle::Font(10, true))
                            .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                        ]
                    ]
                ]
            ];
        }
    }

    if (TotalShown == 0)
    {
        RosterListBox->AddSlot().AutoHeight().Padding(FMargin(6.f, 14.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(State.Roster.IsEmpty()
                ? TEXT("Waiting for Test Range roster…")
                : TEXT("No units or buildings match your search.")))
            .Font(WW3TestRangeStyle::Font(11, false))
            .Justification(ETextJustify::Center)
            .ColorAndOpacity(WW3TestRangeStyle::MutedText)
            .AutoWrapText(true)
        ];
    }
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::BuildEnemyAITab()
{
    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
        // Live status banner
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor_Lambda([WeakThis]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                return GetAIModeColor(S ? S->State.AIMode : 0);
            })
            .Padding(FMargin(1.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3TestRangeStyle::InsetBg)
                .Padding(FMargin(8.f, 6.f))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text_Lambda([WeakThis]()
                        {
                            const UWW3TestRangePanelWidget* S = WeakThis.Get();
                            const int32 Mode = S ? S->State.AIMode : 0;
                            return FText::FromString(FString::Printf(TEXT("ENEMY AI: %s"), *GetAIModeDisplayLabel(Mode).ToUpper()));
                        })
                        .Font(WW3TestRangeStyle::Font(12, true))
                        .ColorAndOpacity_Lambda([WeakThis]()
                        {
                            const UWW3TestRangePanelWidget* S = WeakThis.Get();
                            return GetAIModeColor(S ? S->State.AIMode : 0);
                        })
                        .ShadowOffset(WW3TestRangeStyle::ShadowOffset)
                        .ShadowColorAndOpacity(WW3TestRangeStyle::ShadowColor)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                    [
                        SNew(STextBlock)
                        .Clipping(EWidgetClipping::ClipToBounds)
                        .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                        .Text_Lambda([WeakThis]()
                        {
                            const UWW3TestRangePanelWidget* S = WeakThis.Get();
                            const FString RawNat = (S && !S->State.RedNationName.IsEmpty()) ? S->State.RedNationName : TEXT("Red");
                            return FText::FromString(FString::Printf(TEXT("Target Force: %s  (%d active)"),
                                *WW3TestRangeStyle::FormatShortSideNation(RawNat),
                                S ? S->State.RedCount : 0));
                        })
                        .Font(WW3TestRangeStyle::Font(10, false))
                        .ColorAndOpacity(WW3TestRangeStyle::SubtitleSilver)
                    ]
                ]
            ]
        ];

    // 6 AI mode buttons in 2x3 grid
    for (int32 Row = 0; Row < 3; ++Row)
    {
        const int32 ModeA = Row * 2;
        const int32 ModeB = Row * 2 + 1;
        Box->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(GetAIModeDisplayLabel(ModeA)),
                    TAttribute<bool>::CreateLambda([WeakThis, ModeA]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.AIMode == ModeA; }),
                    GetAIModeColor(ModeA),
                    FLinearColor(1.35f, 1.35f, 1.35f, 1.f),
                    FOnClicked::CreateLambda([WeakThis, ModeA]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->State.AIMode = ModeA;
                            S->OnSetAIMode.ExecuteIfBound(ModeA);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 6.f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [
                MakeReactiveButton(
                    FText::FromString(GetAIModeDisplayLabel(ModeB)),
                    TAttribute<bool>::CreateLambda([WeakThis, ModeB]() { const UWW3TestRangePanelWidget* S = WeakThis.Get(); return S && S->State.AIMode == ModeB; }),
                    GetAIModeColor(ModeB),
                    FLinearColor(1.35f, 1.35f, 1.35f, 1.f),
                    FOnClicked::CreateLambda([WeakThis, ModeB]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->State.AIMode = ModeB;
                            S->OnSetAIMode.ExecuteIfBound(ModeB);
                        }
                        return FReply::Handled();
                    }),
                    11, FMargin(4.f, 6.f))
            ]
        ];
    }

    // Concise hint explaining auto-respawn vs AI behavior
    Box->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 0.f))
    [
        SNew(SBorder)
        .BorderImage(WhiteBrush)
        .BorderBackgroundColor(WW3TestRangeStyle::InsetBg)
        .Padding(FMargin(8.f, 6.f))
        [
            SNew(STextBlock)
            .Text_Lambda([WeakThis]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                const int32 Mode = S ? S->State.AIMode : 0;
                if (Mode == 0)
                {
                    return FText::FromString(TEXT("Passive (OFF): Red units hold position, never return fire, and only spawn when you place them or press Send Wave."));
                }
                if (Mode == 1)
                {
                    return FText::FromString(TEXT("Defend Only: Red returns fire at targets in range without counter-attacking or auto-producing new bases."));
                }
                return FText::FromString(TEXT("Skirmish AI Active: Red builds bases, auto-respawns attack waves, flanks, and deploys commander powers at the chosen difficulty."));
            })
            .Font(WW3TestRangeStyle::Font(10, false))
            .ColorAndOpacity(WW3TestRangeStyle::MutedText)
            .AutoWrapText(true)
        ]
    ];

    return Box;
}

TSharedRef<SWidget> UWW3TestRangePanelWidget::BuildGodModeTab()
{
    const TWeakObjectPtr<UWW3TestRangePanelWidget> WeakThis(this);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    auto MakeGodToggle = [&](const FString& Label, FName FlagName, bool FWW3TestRangePanelState::* FieldPtr, FLinearColor Accent) -> TSharedRef<SWidget>
    {
        return MakeReactiveButton(
            FText::FromString(Label),
            TAttribute<bool>::CreateLambda([WeakThis, FieldPtr]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                return S && (S->State.*FieldPtr);
            }),
            Accent, FLinearColor(1.25f, 1.45f, 1.25f, 1.f),
            FOnClicked::CreateLambda([WeakThis, FlagName, FieldPtr]()
            {
                if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                {
                    S->State.*FieldPtr = !(S->State.*FieldPtr);
                    S->OnToggleGodFlag.ExecuteIfBound(FlagName);
                }
                return FReply::Handled();
            }),
            11, FMargin(4.f, 5.f));
    };

    auto MakeActionBtn = [&](const FString& Label, FName ActionName, FLinearColor Accent, bool bDanger = false) -> TSharedRef<SWidget>
    {
        return MakeReactiveButton(
            FText::FromString(Label),
            false,
            Accent, FLinearColor::White,
            FOnClicked::CreateLambda([WeakThis, ActionName]()
            {
                if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                {
                    S->OnGodAction.ExecuteIfBound(ActionName);
                }
                return FReply::Handled();
            }),
            11, FMargin(4.f, 5.f), bDanger);
    };

    // Speed buttons row
    struct FSpeedOpt { const TCHAR* Label; float Scale; };
    static const FSpeedOpt SpeedOpts[5] = {
        { TEXT("Pause"), 0.f },
        { TEXT("0.25x"), 0.25f },
        { TEXT("1x"),    1.f },
        { TEXT("2x"),    2.f },
        { TEXT("4x"),    4.f }
    };
    TSharedRef<SHorizontalBox> SpeedRow = SNew(SHorizontalBox);
    for (int32 i = 0; i < 5; ++i)
    {
        const float TargetScale = SpeedOpts[i].Scale;
        const bool bIsPause = (i == 0);
        SpeedRow->AddSlot().FillWidth(i == 0 ? 1.2f : 1.0f).Padding(FMargin(i == 0 ? 0.f : 2.f, 0.f, i == 4 ? 0.f : 2.f, 0.f))
        [
            MakeReactiveButton(
                FText::FromString(SpeedOpts[i].Label),
                TAttribute<bool>::CreateLambda([WeakThis, bIsPause, TargetScale]()
                {
                    const UWW3TestRangePanelWidget* S = WeakThis.Get();
                    if (!S) return false;
                    return bIsPause ? S->State.bPaused : (!S->State.bPaused && FMath::IsNearlyEqual(S->State.SpeedScale, TargetScale, 0.05f));
                }),
                WW3TestRangeStyle::BlueAccent, FLinearColor(0.95f, 1.35f, 1.6f, 1.f),
                FOnClicked::CreateLambda([WeakThis, bIsPause, TargetScale]()
                {
                    if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                    {
                        S->State.bPaused = bIsPause;
                        if (!bIsPause)
                        {
                            S->State.SpeedScale = TargetScale;
                        }
                        S->OnSetTimeScale.ExecuteIfBound(TargetScale);
                    }
                    return FReply::Handled();
                }),
                10, FMargin(2.f, 4.f))
        ];
    }

    // Collapsible Weather & Time grid (7 presets: Day, Dusk, Night, Live Day, Rain, Sandstorm, Snow)
    static const TCHAR* WeatherLabels[7] = {
        TEXT("Day"), TEXT("Dusk"), TEXT("Night"), TEXT("Live Day"),
        TEXT("Rain"), TEXT("Sandstorm"), TEXT("Snow")
    };
    TSharedRef<SVerticalBox> WeatherGrid = SNew(SVerticalBox)
        .Visibility_Lambda([WeakThis]()
        {
            const UWW3TestRangePanelWidget* S = WeakThis.Get();
            return (S && S->bWeatherExpanded) ? EVisibility::Visible : EVisibility::Collapsed;
        });

    auto MakeWeatherBtn = [&](int32 Idx) -> TSharedRef<SWidget>
    {
        return MakeReactiveButton(
            FText::FromString(WeatherLabels[Idx]),
            TAttribute<bool>::CreateLambda([WeakThis, Idx]()
            {
                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                return S && S->State.ActiveWeatherIdx == Idx;
            }),
            WW3TestRangeStyle::GoldAccent, FLinearColor(1.4f, 1.3f, 0.9f, 1.f),
            FOnClicked::CreateLambda([WeakThis, Idx]()
            {
                if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                {
                    S->State.ActiveWeatherIdx = Idx;
                    S->OnSetWeatherPreset.ExecuteIfBound(Idx);
                }
                return FReply::Handled();
            }),
            10, FMargin(3.f, 4.f));
    };

    WeatherGrid->AddSlot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 3.f))
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))[ MakeWeatherBtn(0) ]
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f))[ MakeWeatherBtn(1) ]
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f))[ MakeWeatherBtn(2) ]
        + SHorizontalBox::Slot().FillWidth(1.2f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))[ MakeWeatherBtn(3) ]
    ];
    WeatherGrid->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))[ MakeWeatherBtn(4) ]
        + SHorizontalBox::Slot().FillWidth(1.2f).Padding(FMargin(2.f, 0.f))[ MakeWeatherBtn(5) ]
        + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))[ MakeWeatherBtn(6) ]
    ];

    return SNew(SVerticalBox)
        // 4 cheat toggles (2x2)
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [ MakeGodToggle(TEXT("Invincible"), TEXT("Invincible"), &FWW3TestRangePanelState::bInvincible, WW3TestRangeStyle::GreenAccent) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [ MakeGodToggle(TEXT("Inf Ammo"), TEXT("InfAmmo"), &FWW3TestRangePanelState::bInfAmmo, WW3TestRangeStyle::GreenAccent) ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [ MakeGodToggle(TEXT("Inst Build"), TEXT("InstBuild"), &FWW3TestRangePanelState::bInstBuild, WW3TestRangeStyle::BlueAccent) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [ MakeGodToggle(TEXT("Ride Missile"), TEXT("RideMissile"), &FWW3TestRangePanelState::bRideMissile, WW3TestRangeStyle::AmberAccent) ]
        ]
        // 3 instant actions
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [ MakeActionBtn(TEXT("Max Tech & Pow"), TEXT("MaxTech"), WW3TestRangeStyle::GoldAccent) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [ MakeActionBtn(TEXT("Heal & Max Vet"), TEXT("HealElite"), WW3TestRangeStyle::GreenAccent) ]
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            MakeActionBtn(TEXT("Delete Selected"), TEXT("DeleteSelected"), WW3TestRangeStyle::RedAccent, true)
        ]
        // Speed row
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 3.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(TEXT("SIMULATION SPEED")))
            .Font(WW3TestRangeStyle::Font(10, true))
            .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SpeedRow
        ]
        // Arena row
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 3.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(TEXT("ARENA")))
            .Font(WW3TestRangeStyle::Font(10, true))
            .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(0.f, 0.f, 2.f, 0.f))
            [ MakeActionBtn(TEXT("Save Setup"), TEXT("SaveSetup"), WW3TestRangeStyle::GreenAccent) ]
            + SHorizontalBox::Slot().FillWidth(0.95f).Padding(FMargin(2.f, 0.f))
            [ MakeActionBtn(TEXT("Rematch"), TEXT("Rematch"), WW3TestRangeStyle::GoldAccent) ]
            + SHorizontalBox::Slot().FillWidth(1.15f).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
            [ MakeActionBtn(TEXT("Nations…"), TEXT("ChangeNations"), WW3TestRangeStyle::BlueAccent) ]
        ]
        // Collapsible Weather & Time header + grid
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3TestRangeStyle::InsetBg)
            .Padding(FMargin(4.f))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SButton)
                    .ButtonStyle(&BaseBtnStyle)
                    .ContentPadding(FMargin(6.f, 4.f))
                    .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                    {
                        if (UWW3TestRangePanelWidget* S = WeakThis.Get())
                        {
                            S->bWeatherExpanded = !S->bWeatherExpanded;
                        }
                        return FReply::Handled();
                    }))
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                                return FText::FromString((S && S->bWeatherExpanded) ? TEXT("▾ Weather & Time") : TEXT("▸ Weather & Time"));
                            })
                            .Font(WW3TestRangeStyle::Font(11, true))
                            .ColorAndOpacity(WW3TestRangeStyle::GoldAccent)
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                const UWW3TestRangePanelWidget* S = WeakThis.Get();
                                const int32 WIdx = FMath::Clamp(S ? S->State.ActiveWeatherIdx : 0, 0, 6);
                                return FText::FromString(WeatherLabels[WIdx]);
                            })
                            .Font(WW3TestRangeStyle::Font(10, true))
                            .ColorAndOpacity(WW3TestRangeStyle::SubtitleSilver)
                        ]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    WeatherGrid
                ]
            ]
        ];
}
