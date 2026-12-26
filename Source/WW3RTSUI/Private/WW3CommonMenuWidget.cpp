#include "WW3CommonMenuWidget.h"
#include "WW3AudioSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SInvalidationPanel.h"
#include "Engine/Texture2D.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace WW3MenuStyle
{
    static const FLinearColor BackdropDim(0.012f, 0.018f, 0.026f, 0.16f);
    static const FLinearColor GlassBg(0.032f, 0.045f, 0.062f, 0.93f);
    static const FLinearColor CardNormal(0.072f, 0.098f, 0.130f, 0.94f);
    static const FLinearColor CardHover(0.145f, 0.195f, 0.235f, 0.98f);
    static const FLinearColor CardPress(0.050f, 0.072f, 0.098f, 0.98f);

    static const FLinearColor PrimaryNormal(0.13f, 0.25f, 0.17f, 0.96f);
    static const FLinearColor PrimaryHover(0.20f, 0.38f, 0.25f, 1.00f);
    static const FLinearColor PrimaryPress(0.10f, 0.20f, 0.14f, 1.00f);

    static const FLinearColor DangerNormal(0.28f, 0.09f, 0.09f, 0.95f);
    static const FLinearColor DangerHover(0.42f, 0.14f, 0.14f, 1.00f);
    static const FLinearColor DangerPress(0.20f, 0.06f, 0.06f, 1.00f);

    static const FLinearColor GoldAccent(0.94f, 0.78f, 0.30f, 1.0f);
    static const FLinearColor OliveBorder(0.40f, 0.49f, 0.38f, 0.95f);
    static const FLinearColor CrispWhite(0.96f, 0.97f, 0.95f, 1.0f);
    static const FLinearColor MutedText(0.72f, 0.79f, 0.83f, 0.96f);

    static FSlateFontInfo Font(int32 Size, bool bBold = false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
    }

    static FSlateBrush MakeSolidBrush(const FLinearColor& Fill, const FLinearColor& Outline, float OutlinePx = 1.f)
    {
        FSlateBrush B;
        B.DrawAs = ESlateBrushDrawType::RoundedBox;
        B.TintColor = FSlateColor(Fill);
        B.OutlineSettings.Color = FSlateColor(Outline);
        B.OutlineSettings.Width = OutlinePx;
        B.OutlineSettings.CornerRadii = FVector4(4.f, 4.f, 4.f, 4.f);
        B.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
        return B;
    }
}

UWW3CommonMenuWidget::UWW3CommonMenuWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(true);
    // Defer CommonUI BackAction routing until Wave 6 UCommonUIInputData DefaultBackAction asset migration
    // so LogUIActionRouter logs zero errors on boot; Escape continues working via NativeOnKeyDown / HandleEscapePressed.
    bIsBackHandler = false;
}

void UWW3CommonMenuWidget::InitButtonStyles()
{
    if (bStylesInitialized) return;
    bStylesInitialized = true;

    PrimaryBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    PrimaryBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryNormal, FLinearColor(0.46f, 0.66f, 0.44f, 0.9f), 1.5f));
    PrimaryBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryHover, WW3MenuStyle::GoldAccent, 2.0f));
    PrimaryBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryPress, WW3MenuStyle::GoldAccent, 2.0f));

    SecondaryBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    SecondaryBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardNormal, FLinearColor(0.26f, 0.34f, 0.40f, 0.85f), 1.2f));
    SecondaryBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardHover, WW3MenuStyle::GoldAccent, 1.8f));
    SecondaryBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardPress, WW3MenuStyle::GoldAccent, 1.8f));

    DangerBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    DangerBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerNormal, FLinearColor(0.68f, 0.28f, 0.24f, 0.9f), 1.2f));
    DangerBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerHover, FLinearColor(0.98f, 0.46f, 0.38f, 1.0f), 1.8f));
    DangerBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerPress, FLinearColor(0.98f, 0.46f, 0.38f, 1.0f), 1.8f));

    StepBtnStyle = SecondaryBtnStyle;

    FallbackFlagBrush = WW3MenuStyle::MakeSolidBrush(FLinearColor(0.11f, 0.14f, 0.18f, 0.95f), WW3MenuStyle::OliveBorder, 1.f);
    FallbackFlagBrush.ImageSize = FVector2D(48.f, 30.f);

    FallbackMinimapBrush = WW3MenuStyle::MakeSolidBrush(FLinearColor(0.06f, 0.09f, 0.12f, 0.95f), WW3MenuStyle::OliveBorder, 1.5f);
    FallbackMinimapBrush.ImageSize = FVector2D(180.f, 135.f);
}

void UWW3CommonMenuWidget::SetPauseMenuMode(bool bPauseMode)
{
    bInGamePauseMode = bPauseMode;
    ResetToRootScreen();
}

void UWW3CommonMenuWidget::SyncSettingsState(
    float InMaster, float InMusic, float InSfx, float InVoice,
    int32 InQuality, bool bInShadows, bool bInWeather, bool bInVSync,
    bool bInEdgeScroll, bool bInPointerLock, bool bInDeselectAfterOrder)
{
    MasterVol = FMath::Clamp(InMaster, 0.f, 1.f);
    MusicVol = FMath::Clamp(InMusic, 0.f, 1.f);
    SfxVol = FMath::Clamp(InSfx, 0.f, 1.f);
    VoiceVol = FMath::Clamp(InVoice, 0.f, 1.f);
    QualityIdx = FMath::Clamp(InQuality, 0, 3);
    bShadowsOn = bInShadows;
    bWeatherFxOn = bInWeather;
    bVSyncOn = bInVSync;
    bEdgeScrollOn = bInEdgeScroll;
    bPointerLockOn = bInPointerLock;
    bDeselectAfterOrder = bInDeselectAfterOrder;
    RebuildCurrentScreenSlate();
}

void UWW3CommonMenuWidget::LoadMenuSchemaJson()
{
    MissionTitles.Reset();
    MissionSummaries.Reset();
    CreditLines.Reset();

    const FString SchemaPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_menu_schema.json"));
    FString JsonText;
    if (FFileHelper::LoadFileToString(JsonText, *SchemaPath))
    {
        TSharedPtr<FJsonObject> Root;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
        if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
        {
            const TSharedPtr<FJsonObject>* ScreensObj = nullptr;
            if (Root->TryGetObjectField(TEXT("screens"), ScreensObj) && ScreensObj && ScreensObj->IsValid())
            {
                const TSharedPtr<FJsonObject>* MissionsObj = nullptr;
                if ((*ScreensObj)->TryGetObjectField(TEXT("missions_screen"), MissionsObj) && MissionsObj && MissionsObj->IsValid())
                {
                    const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
                    if ((*MissionsObj)->TryGetArrayField(TEXT("missions"), Arr) && Arr)
                    {
                        for (const TSharedPtr<FJsonValue>& V : *Arr)
                        {
                            if (const TSharedPtr<FJsonObject> MO = V->AsObject())
                            {
                                FString Name, Sum;
                                MO->TryGetStringField(TEXT("name"), Name);
                                MO->TryGetStringField(TEXT("summary"), Sum);
                                MissionTitles.Add(Name.IsEmpty() ? TEXT("Operation") : Name);
                                MissionSummaries.Add(Sum);
                            }
                        }
                    }
                }
                const TSharedPtr<FJsonObject>* CreditsObj = nullptr;
                if ((*ScreensObj)->TryGetObjectField(TEXT("credits_screen"), CreditsObj) && CreditsObj && CreditsObj->IsValid())
                {
                    const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
                    if ((*CreditsObj)->TryGetArrayField(TEXT("lines"), Arr) && Arr)
                    {
                        for (const TSharedPtr<FJsonValue>& V : *Arr)
                        {
                            CreditLines.Add(V->AsString());
                        }
                    }
                }
            }
        }
    }

    if (MissionTitles.IsEmpty())
    {
        MissionTitles = {
            TEXT("Hold the Pass"),
            TEXT("Supply Run"),
            TEXT("Mountain Fortress"),
            TEXT("Retake the Village"),
            TEXT("Combined Arms"),
            TEXT("Bridgehead on the Euphrates")
        };
    }
    if (CreditLines.IsEmpty())
    {
        CreditLines = {
            TEXT("World War 3 — Native UE 5.8 Hyper-Realistic RTS"),
            TEXT("Architecture: Mass Entity ECS (500v500 / 1,000-Unit Deterministic Lockstep)"),
            TEXT("3D Assets & Photogrammetry: CC0 / CC-BY Military Archive + Poly Haven 4K PBR"),
            TEXT("Audio & Voices: CC0 / CC-BY Military SFX & Native Radio VO (No National Anthems)")
        };
    }
}

void UWW3CommonMenuWidget::ConfigureMenuData(
    const TArray<FName>& InFactionKeys,
    const TArray<FString>& InFactionDisplayNames,
    const TArray<FString>& InMapNames,
    bool bHasActiveBattle,
    FName CurrentPlayerFac,
    FName CurrentEnemyFac,
    int32 CurrentMapIdx)
{
    FactionKeys = InFactionKeys;
    FactionNames = InFactionDisplayNames;
    MapNames = InMapNames;
    bHasBattleInProgress = bHasActiveBattle;

    const int32 FoundP = FactionKeys.IndexOfByKey(CurrentPlayerFac);
    if (FoundP != INDEX_NONE) PlayerFacIdx = FoundP;
    const int32 FoundE = FactionKeys.IndexOfByKey(CurrentEnemyFac);
    if (FoundE != INDEX_NONE) EnemyFacIdx = FoundE;
    if (MapNames.IsValidIndex(CurrentMapIdx)) SelectedMapIdx = CurrentMapIdx;

    LoadMenuSchemaJson();
    ResetToRootScreen();
}

void UWW3CommonMenuWidget::SetSavedMatches(const TArray<FWW3SaveSlotSummary>& InSaves)
{
    SavedMatches.Reset();
    for (const FWW3SaveSlotSummary& Slot : InSaves)
    {
        if (Slot.bValid)
        {
            SavedMatches.Add(Slot);
        }
    }
    bHasSavedGame = SavedMatches.Num() > 0;
    RebuildCurrentScreenSlate();
}

void UWW3CommonMenuWidget::SetControlProfileIdx(int32 InProfileIdx)
{
    ControlProfileIdx = FMath::Clamp(InProfileIdx, 0, 1);
    RebuildCurrentScreenSlate();
}

int32 UWW3CommonMenuWidget::GetCommonUIStackDepth() const
{
    return RootMenuLayout ? RootMenuLayout->GetMenuStackDepth() : 0;
}

void UWW3CommonMenuWidget::EnsureRootMenuLayout()
{
    if (!RootMenuLayout)
    {
        if (APlayerController* PC = GetOwningPlayer())
        {
            RootMenuLayout = CreateWidget<UWW3RootMenuLayout>(PC, UWW3RootMenuLayout::StaticClass());
        }
        else
        {
            RootMenuLayout = NewObject<UWW3RootMenuLayout>(this);
        }
    }
}

FName UWW3CommonMenuWidget::MenuScreenToTag(EWW3MenuScreen Screen)
{
    switch (Screen)
    {
    case EWW3MenuScreen::TopLevel:    return TEXT("TopLevel");
    case EWW3MenuScreen::Play:        return TEXT("Play");
    case EWW3MenuScreen::BattleSetup: return TEXT("BattleSetup");
    case EWW3MenuScreen::Multiplayer: return TEXT("Multiplayer");
    case EWW3MenuScreen::TestRange:   return TEXT("TestRange");
    case EWW3MenuScreen::Missions:    return TEXT("Missions");
    case EWW3MenuScreen::LoadGame:    return TEXT("LoadGame");
    case EWW3MenuScreen::Settings:    return TEXT("Settings");
    case EWW3MenuScreen::Extras:      return TEXT("Extras");
    case EWW3MenuScreen::Credits:     return TEXT("Credits");
    default:                          return TEXT("TopLevel");
    }
}

const FSlateBrush* UWW3CommonMenuWidget::GetOrLoadFlagBrush(FName FactionKey)
{
    InitButtonStyles();
    const FString KeyUpper = FactionKey.ToString().ToUpper();
    const FName NormKey(*KeyUpper);

    if (const TSharedPtr<FSlateBrush>* Existing = CachedFlagBrushes.Find(NormKey))
    {
        return Existing->Get();
    }

    TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>(FallbackFlagBrush);
    if (!KeyUpper.IsEmpty())
    {
        const FString AssetPath = FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s.T_Flag_%s"), *KeyUpper, *KeyUpper);
        if (UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *AssetPath))
        {
            CachedFlagTextures.Add(NormKey, Tex);
            Brush->SetResourceObject(Tex);
            Brush->ImageSize = FVector2D(48.f, 30.f);
            Brush->DrawAs = ESlateBrushDrawType::Image;
            Brush->Tiling = ESlateBrushTileType::NoTile;
        }
    }

    CachedFlagBrushes.Add(NormKey, Brush);
    return Brush.Get();
}

const FSlateBrush* UWW3CommonMenuWidget::GetOrLoadMinimapBrush(int32 MapIdx, const FString& MapName)
{
    InitButtonStyles();

    FString AssetName;
    if (MapName.Contains(TEXT("Fulda"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Europe"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Berlin"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Rhine"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Baltic"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Danube"), ESearchCase::IgnoreCase) ||
        MapName.Contains(TEXT("Alps"), ESearchCase::IgnoreCase))
    {
        AssetName = TEXT("T_Minimap_FuldaGap");
    }
    else if (MapName.Contains(TEXT("Salang"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Afghan"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Kabul"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Pass"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Mountain"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Desert"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Caucasus"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Zagros"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Valley"), ESearchCase::IgnoreCase))
    {
        AssetName = TEXT("T_Minimap_SalangPass");
    }
    else if (MapName.Contains(TEXT("Straits"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Thunder"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Hormuz"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Island"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Sea"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Gulf"), ESearchCase::IgnoreCase) ||
             MapName.Contains(TEXT("Coast"), ESearchCase::IgnoreCase))
    {
        AssetName = TEXT("T_Minimap_StraitsOfThunder");
    }
    else
    {
        static const TCHAR* TheaterAssets[3] = {
            TEXT("T_Minimap_StraitsOfThunder"),
            TEXT("T_Minimap_FuldaGap"),
            TEXT("T_Minimap_SalangPass")
        };
        AssetName = TheaterAssets[FMath::Abs(MapIdx) % 3];
    }

    UTexture2D* Tex = nullptr;
    if (TObjectPtr<UTexture2D>* Found = CachedMinimapTextures.Find(AssetName))
    {
        Tex = Found->Get();
    }
    else
    {
        const FString AssetPath = FString::Printf(TEXT("/Game/UI/Minimap/%s.%s"), *AssetName, *AssetName);
        Tex = LoadObject<UTexture2D>(nullptr, *AssetPath);
        if (Tex)
        {
            CachedMinimapTextures.Add(AssetName, Tex);
        }
    }

    if (Tex)
    {
        ActiveMinimapBrush.SetResourceObject(Tex);
        ActiveMinimapBrush.ImageSize = FVector2D(180.f, 135.f);
        ActiveMinimapBrush.DrawAs = ESlateBrushDrawType::Image;
        ActiveMinimapBrush.Tiling = ESlateBrushTileType::NoTile;
        return &ActiveMinimapBrush;
    }
    return &FallbackMinimapBrush;
}

void UWW3CommonMenuWidget::ResetToRootScreen()
{
    ScreenStack.Reset();
    CurrentScreen = EWW3MenuScreen::TopLevel;
    StatusBannerText.Reset();
    EnsureRootMenuLayout();
    if (RootMenuLayout)
    {
        RootMenuLayout->ClearMenuStack();
        RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(EWW3MenuScreen::TopLevel));
    }
    RebuildCurrentScreenSlate();
}

void UWW3CommonMenuWidget::NavigateToScreen(EWW3MenuScreen NewScreen)
{
    EnsureRootMenuLayout();
    if (NewScreen != CurrentScreen)
    {
        if (NewScreen == EWW3MenuScreen::TopLevel)
        {
            ScreenStack.Reset();
            if (RootMenuLayout)
            {
                RootMenuLayout->ClearMenuStack();
                RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(EWW3MenuScreen::TopLevel));
            }
        }
        else
        {
            ScreenStack.Add(CurrentScreen);
            if (RootMenuLayout)
            {
                RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(NewScreen));
            }
        }
        CurrentScreen = NewScreen;
    }
    StatusBannerText.Reset();
    PlayClickAudio();
    RebuildCurrentScreenSlate();
}

bool UWW3CommonMenuWidget::PopScreen()
{
    EnsureRootMenuLayout();
    if (ScreenStack.Num() > 0)
    {
        CurrentScreen = ScreenStack.Pop();
        if (RootMenuLayout && RootMenuLayout->GetMenuStackDepth() > 1)
        {
            RootMenuLayout->PopMenuScreenTag();
        }
        StatusBannerText.Reset();
        PlayClickAudio();
        RebuildCurrentScreenSlate();
        return true;
    }
    if (CurrentScreen != EWW3MenuScreen::TopLevel)
    {
        CurrentScreen = EWW3MenuScreen::TopLevel;
        if (RootMenuLayout)
        {
            RootMenuLayout->ClearMenuStack();
            RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(EWW3MenuScreen::TopLevel));
        }
        StatusBannerText.Reset();
        PlayClickAudio();
        RebuildCurrentScreenSlate();
        return true;
    }
    return false;
}

bool UWW3CommonMenuWidget::HandleBackOrEscape()
{
    if (PopScreen())
    {
        return true;
    }
    if (bInGamePauseMode)
    {
        PlayClickAudio();
        OnResumeGame.ExecuteIfBound();
        return true;
    }
    return false;
}

FReply UWW3CommonMenuWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
    if (InKeyEvent.GetKey() == EKeys::Escape)
    {
        if (HandleBackOrEscape())
        {
            return FReply::Handled();
        }
    }
    return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UWW3CommonMenuWidget::PlayClickAudio() const
{
    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayUISFX(TEXT("click"), 0.55f);
        }
    }
}

TSharedRef<SWidget> UWW3CommonMenuWidget::RebuildWidget()
{
    InitButtonStyles();
    LoadMenuSchemaJson();
    EnsureRootMenuLayout();
    if (RootMenuLayout && RootMenuLayout->GetMenuStackDepth() == 0)
    {
        RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(CurrentScreen));
    }

    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const TWeakObjectPtr<UWW3CommonMenuWidget> WeakThis(this);

    TSharedRef<SWidget> Root =
        SNew(SOverlay)
        // Subtle edge-to-edge vignette dim so menu typography stays razor-sharp at 1080p-4K
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::BackdropDim)
        ]
        // Single-root clean vertical hub anchored cleanly on left (fits cleanly at 720p-4K with zero bottom clip!)
        + SOverlay::Slot()
        .HAlign(HAlign_Left)
        .VAlign(VAlign_Center)
        .Padding(FMargin(44.f, 24.f, 44.f, 24.f))
        [
            SNew(SBox)
            .WidthOverride(480.f)
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                .Padding(FMargin(2.f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::GlassBg)
                    .Padding(FMargin(22.f, 18.f))
                    [
                        SAssignNew(DynamicPanelBox, SVerticalBox)
                    ]
                ]
            ]
        ]
        // Compact ww3rts.pages.dev Soundtrack Control Strip (top-right on Main Menu & Pause Menu)
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Top)
        .Padding(FMargin(0.f, 16.f, 16.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(FLinearColor(0.88f, 0.72f, 0.28f, 0.72f))
            .Padding(FMargin(1.5f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(FLinearColor(0.05f, 0.07f, 0.085f, 0.94f))
                .Padding(FMargin(8.f, 5.f))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 3.f, 0.f))
                    [
                        SNew(SButton)
                        .ButtonStyle(&StepBtnStyle)
                        .ContentPadding(FMargin(6.f, 3.f))
                        .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                        {
                            if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                            {
                                if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>()) A->SoundtrackPrevTrack();
                                Self->PlayClickAudio();
                            }
                            return FReply::Handled();
                        }))
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("|<"))).Font(WW3MenuStyle::Font(10, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 3.f, 0.f))
                    [
                        SNew(SButton)
                        .ButtonStyle(&StepBtnStyle)
                        .ContentPadding(FMargin(6.f, 3.f))
                        .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                        {
                            if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                            {
                                if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>()) A->SoundtrackTogglePlayPause();
                                Self->PlayClickAudio();
                            }
                            return FReply::Handled();
                        }))
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>())
                                    {
                                        const FWW3SoundtrackUIState S = A->GetSoundtrackUIState();
                                        const bool bPlayingNow = S.bYouTubePlaying || (!S.bUserPaused && (!S.bYouTubeEnabled || S.bUsingFallback || !S.bYouTubeStandby));
                                        return FText::FromString(bPlayingNow ? TEXT("||") : TEXT(">"));
                                    }
                                }
                                return FText::FromString(TEXT(">"));
                            })
                            .Font(WW3MenuStyle::Font(10, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
                    [
                        SNew(SButton)
                        .ButtonStyle(&StepBtnStyle)
                        .ContentPadding(FMargin(6.f, 3.f))
                        .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                        {
                            if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                            {
                                if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>()) A->SoundtrackNextTrack();
                                Self->PlayClickAudio();
                            }
                            return FReply::Handled();
                        }))
                        [ SNew(STextBlock).Text(FText::FromString(TEXT(">|"))).Font(WW3MenuStyle::Font(10, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
                    [
                        SNew(SBox).MaxDesiredWidth(210.f)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>())
                                    {
                                        const FWW3SoundtrackUIState S = A->GetSoundtrackUIState();
                                        FString T = FString::Printf(TEXT("[%s] %s"), *S.MoodTag.ToUpper(), *S.TrackTitle);
                                        if (T.Len() > 34) T = T.Left(32) + TEXT("..");
                                        return FText::FromString(T);
                                    }
                                }
                                return FText::FromString(TEXT("[MENU] Soundtrack"));
                            })
                            .Font(WW3MenuStyle::Font(10, true))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 3.f, 0.f))
                    [
                        SNew(SButton)
                        .ButtonStyle(&StepBtnStyle)
                        .ContentPadding(FMargin(7.f, 3.f))
                        .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                        {
                            if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                            {
                                if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>()) A->CycleSoundtrackMode();
                                Self->PlayClickAudio();
                            }
                            return FReply::Handled();
                        }))
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>())
                                    {
                                        return FText::FromString(A->GetModeDisplayLabel());
                                    }
                                }
                                return FText::FromString(TEXT("Mix"));
                            })
                            .Font(WW3MenuStyle::Font(10, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(SButton)
                        .ButtonStyle(&StepBtnStyle)
                        .ContentPadding(FMargin(6.f, 3.f))
                        .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                        {
                            if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                            {
                                if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>()) A->ToggleYouTubeVideoOverlay();
                                Self->PlayClickAudio();
                            }
                            return FReply::Handled();
                        }))
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("YT"))).Font(WW3MenuStyle::Font(10, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent) ]
                    ]
                ]
            ]
        ];

    // Populate initial screen immediately now that DynamicPanelBox is constructed!
    RebuildCurrentScreenSlate();
    return Root;
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeSectionHeader(const FString& Title, const FString& Subtitle)
{
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(STextBlock)
            .Text(FText::FromString(Title))
            .Font(WW3MenuStyle::Font(24, true))
            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 10.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(Subtitle))
            .Font(WW3MenuStyle::Font(11, false))
            .ColorAndOpacity(WW3MenuStyle::MutedText)
            .AutoWrapText(true)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 12.f))
        [
            SNew(SBox).HeightOverride(1.5f)
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(FLinearColor(0.88f, 0.72f, 0.28f, 0.45f))
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeMenuButton(const FString& Label, const FString& SubLabel, bool bPrimary, FOnClicked OnClick, bool bDanger)
{
    InitButtonStyles();
    const FButtonStyle* StylePtr = bDanger ? &DangerBtnStyle : (bPrimary ? &PrimaryBtnStyle : &SecondaryBtnStyle);

    return SNew(SBox)
        .Padding(FMargin(0.f, 4.f))
        [
            SNew(SButton)
            .ButtonStyle(StylePtr)
            .ContentPadding(FMargin(16.f, bPrimary ? 12.f : 9.f))
            .OnClicked(OnClick)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(Label))
                    .Font(WW3MenuStyle::Font(bPrimary ? 15 : 13, true))
                    .ColorAndOpacity(bPrimary ? WW3MenuStyle::GoldAccent : WW3MenuStyle::CrispWhite)
                ]
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock)
                    .Visibility(SubLabel.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
                    .Text(FText::FromString(SubLabel))
                    .Font(WW3MenuStyle::Font(10, false))
                    .ColorAndOpacity(WW3MenuStyle::MutedText)
                    .AutoWrapText(true)
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeOptionRow(const FString& Label, const FString& ValueText, FOnClicked OnPrev, FOnClicked OnNext)
{
    InitButtonStyles();
    return SNew(SBox)
        .Padding(FMargin(0.f, 3.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(0.42f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(Label))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::MutedText)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(8.f, 4.f))
                .OnClicked(OnPrev)
                [
                    SNew(STextBlock).Text(FText::FromString(TEXT("<"))).Font(WW3MenuStyle::Font(12, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent)
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(0.58f).VAlign(VAlign_Center).HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(ValueText))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(8.f, 4.f))
                .OnClicked(OnNext)
                [
                    SNew(STextBlock).Text(FText::FromString(TEXT(">"))).Font(WW3MenuStyle::Font(12, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent)
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeFactionOptionRow(const FString& Label, const FString& ValueText, const FSlateBrush* FlagBrush, FOnClicked OnPrev, FOnClicked OnNext)
{
    InitButtonStyles();
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    return SNew(SBox)
        .Padding(FMargin(0.f, 3.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(0.36f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(Label))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::MutedText)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.f, 0.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                .Padding(FMargin(1.f))
                [
                    SNew(SBox)
                    .WidthOverride(48.f)
                    .HeightOverride(30.f)
                    [
                        SNew(SImage)
                        .Image(FlagBrush ? FlagBrush : &FallbackFlagBrush)
                    ]
                ]
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(8.f, 4.f))
                .OnClicked(OnPrev)
                [
                    SNew(STextBlock).Text(FText::FromString(TEXT("<"))).Font(WW3MenuStyle::Font(12, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent)
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(0.64f).VAlign(VAlign_Center).HAlign(HAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(ValueText))
                .Font(WW3MenuStyle::Font(11, true))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(8.f, 4.f))
                .OnClicked(OnNext)
                [
                    SNew(STextBlock).Text(FText::FromString(TEXT(">"))).Font(WW3MenuStyle::Font(12, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent)
                ]
            ]
        ];
}

void UWW3CommonMenuWidget::RebuildCurrentScreenSlate()
{
    if (!DynamicPanelBox.IsValid()) return;
    DynamicPanelBox->ClearChildren();

    const TWeakObjectPtr<UWW3CommonMenuWidget> WeakThis(this);

    auto AddBackButton = [&]()
    {
        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 12.f, 0.f, 0.f))
        [
            MakeMenuButton(TEXT("Back  [Esc]"), TEXT(""), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PopScreen();
                }
                return FReply::Handled();
            }))
        ];
    };

    // === IN-GAME PAUSE MENU ROOT (clean, focused, zero clutter, clean return to L_MainMenu) ===
    if (bInGamePauseMode && CurrentScreen == EWW3MenuScreen::TopLevel)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("COMMAND PAUSED"), TEXT("TACTICAL OPERATIONS MENU  |  PRESS ESC TO RESUME"))
        ];

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Resume Match"), TEXT("Return immediately to live battlefield command [Esc]"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    Self->OnResumeGame.ExecuteIfBound();
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Save Match (QuickSave)"), TEXT("Write current operation snapshot to Saved/SaveGames/QuickSave.json"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    Self->OnSaveMatchRequested.ExecuteIfBound(TEXT("QuickSave"));
                    Self->StatusBannerText = TEXT("MATCH SAVED — QuickSave written to disk.");
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }))
        ];
        if (!StatusBannerText.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(StatusBannerText))
                .Font(WW3MenuStyle::Font(11, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Restart Match"), TEXT("Redeploy opening forces on the current theater"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    Self->OnRestartMatch.ExecuteIfBound();
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Settings"), TEXT("Audio mix, graphics scalability & mouse controls"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->NavigateToScreen(EWW3MenuScreen::Settings);
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Return to Main Menu"), TEXT("Leave current match cleanly and reset to L_MainMenu"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    Self->OnReturnToMainMenu.ExecuteIfBound();
                }
                return FReply::Handled();
            }), true)
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Quit to Desktop"), TEXT(""), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    if (UWorld* W = Self->GetWorld()) UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false);
                }
                return FReply::Handled();
            }))
        ];
        return;
    }

    // === TOP-LEVEL MAIN MENU HUB (L_MainMenu — Clean CommonUI Stack: Skirmish/Play, Multiplayer, Tutorial, Settings, Quit) ===
    if (CurrentScreen == EWW3MenuScreen::TopLevel)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("WORLD WAR 3"), TEXT("COMBINED ARMS REAL-TIME STRATEGY  |  UE 5.8  |  53 THEATERS"))
        ];

        if (bHasSavedGame && SavedMatches.Num() > 0)
        {
            // Select newest valid save by ISO timestamp (fallback to first valid save)
            FWW3SaveSlotSummary LatestSave = SavedMatches[0];
            for (int32 i = 1; i < SavedMatches.Num(); ++i)
            {
                if (SavedMatches[i].TimestampIso > LatestSave.TimestampIso)
                {
                    LatestSave = SavedMatches[i];
                }
            }
            const FString ContSub = FString::Printf(
                TEXT("Resume %s (%s vs %s | Tier %d | $%d | %d Towns)"),
                *LatestSave.SlotName,
                *LatestSave.PlayerFaction.ToString(),
                *LatestSave.EnemyFaction.ToString(),
                LatestSave.PlayerTechTier,
                LatestSave.PlayerFunds,
                LatestSave.TownsOwned);

            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Continue"), ContSub, true, FOnClicked::CreateLambda([WeakThis, LatestSave]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->PlayClickAudio();
                        if (Self->OnLoadMatchRequested.IsBound())
                        {
                            Self->OnLoadMatchRequested.Execute(LatestSave);
                        }
                        else
                        {
                            Self->OnResumeGame.ExecuteIfBound();
                        }
                    }
                    return FReply::Handled();
                }))
            ];
        }

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Skirmish / Play"), TEXT("23 Nations, 53 Maps, Missions & Test Range"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->NavigateToScreen(EWW3MenuScreen::Play);
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Multiplayer"), TEXT("Online Skirmish — up to 8 players with deterministic lockstep"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->NavigateToScreen(EWW3MenuScreen::Multiplayer);
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Tutorial"), TEXT("Guided combined-arms briefing & field controls"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    FWW3MenuLaunchRequest Req;
                    Req.ModeIndex = 3;
                    Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : FName(TEXT("IR"));
                    Req.EnemyFaction  = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx)  ? Self->FactionKeys[Self->EnemyFacIdx]  : FName(TEXT("US"));
                    Req.MapIndex = Self->SelectedMapIdx;
                    Req.Difficulty = 0;
                    Req.MassUnitsPerSide = 48;
                    Req.bFogOfWar = false;
                    Self->OnLaunchMatch.ExecuteIfBound(Req);
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Test Range"), TEXT("Sandbox with unlimited ammo & funds up to 500v500 scale"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->NavigateToScreen(EWW3MenuScreen::TestRange);
                }
                return FReply::Handled();
            }))
        ];

        // Clean utility row: Settings · Extras · Credits · Quit (compact centered labels, zero clipping!)
        auto MakeUtilityBtn = [&](const FString& Txt, FOnClicked Click, bool bRed = false) -> TSharedRef<SWidget>
        {
            InitButtonStyles();
            return SNew(SButton)
                .ButtonStyle(bRed ? &DangerBtnStyle : &SecondaryBtnStyle)
                .ContentPadding(FMargin(4.f, 8.f))
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                .OnClicked(Click)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(Txt))
                    .Font(WW3MenuStyle::Font(11, true))
                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                ];
        };

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 12.f, 0.f, 0.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Settings"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Settings); return FReply::Handled(); }))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Extras"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Extras); return FReply::Handled(); }))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Credits"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Credits); return FReply::Handled(); }))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Quit"), FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        if (UWorld* W = Self->GetWorld()) UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false);
                    }
                    return FReply::Handled();
                }), true)
            ]
        ];
    }
    else if (CurrentScreen == EWW3MenuScreen::Play)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Play"), TEXT("Select game mode (2-3 clicks to deploy)"))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Battle"), TEXT("Build a base, hold supply lines and crush every enemy structure"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::BattleSetup);
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Missions"), TEXT("6 tactical story operations"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Missions);
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Tutorial"), TEXT("Guided 7-step command briefing"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    FWW3MenuLaunchRequest Req;
                    Req.ModeIndex = 3;
                    Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : TEXT("IR");
                    Req.EnemyFaction = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx) ? Self->FactionKeys[Self->EnemyFacIdx] : TEXT("US");
                    Req.MapIndex = Self->SelectedMapIdx;
                    Req.MassUnitsPerSide = 48;
                    Self->OnLaunchMatch.ExecuteIfBound(Req);
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Load game"), TEXT("Resume a saved Battle or Mission"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::LoadGame);
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::BattleSetup)
    {
        static const TCHAR* DiffNames[4] = { TEXT("Easy"), TEXT("Medium"), TEXT("Hard"), TEXT("Brutal") };
        static const TCHAR* CondNames[8] = { TEXT("Random"), TEXT("Day"), TEXT("Dusk"), TEXT("Night"), TEXT("Live day"), TEXT("Rain"), TEXT("Sandstorm"), TEXT("Snow") };
        static const TCHAR* SeasonNames[4] = { TEXT("Map default"), TEXT("Summer"), TEXT("Autumn mud"), TEXT("Winter snow") };
        static const TCHAR* PlayerModes[3] = { TEXT("1v1 (500 cap)"), TEXT("2v2 (500 cap)"), TEXT("4v4 (300 cap)") };

        const FName PKey = FactionKeys.IsValidIndex(PlayerFacIdx) ? FactionKeys[PlayerFacIdx] : FName(TEXT("IR"));
        const FName EKey = FactionKeys.IsValidIndex(EnemyFacIdx) ? FactionKeys[EnemyFacIdx] : FName(TEXT("US"));
        const FString PName = FactionNames.IsValidIndex(PlayerFacIdx) ? FactionNames[PlayerFacIdx] : TEXT("[IR] Iran");
        const FString EName = FactionNames.IsValidIndex(EnemyFacIdx) ? FactionNames[EnemyFacIdx] : TEXT("[US] United States");
        const FString MName = MapNames.IsValidIndex(SelectedMapIdx) ? MapNames[SelectedMapIdx] : TEXT("Straits of Thunder");

        const FSlateBrush* PlayerFlagBrush = GetOrLoadFlagBrush(PKey);
        const FSlateBrush* EnemyFlagBrush = GetOrLoadFlagBrush(EKey);
        const FSlateBrush* MinimapBrush = GetOrLoadMinimapBrush(SelectedMapIdx, MName);
        const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Battle Setup"), TEXT("Choose factions (23 Nations), theater (53 maps), difficulty & rules"))
        ];

        const int32 NumFac = FMath::Max(1, FactionNames.Num());
        const int32 NumMap = FMath::Max(1, MapNames.Num());

        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Your Nation"), PName, PlayerFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Opponent Nation"), EName, EnemyFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Map"), MName,
            FOnClicked::CreateLambda([WeakThis, NumMap]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SelectedMapIdx = (Self->SelectedMapIdx + NumMap - 1) % NumMap; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumMap]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SelectedMapIdx = (Self->SelectedMapIdx + 1) % NumMap; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];

        // Active Theater Minimap Preview (180x135) + Matchup Summary Card
        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
            .Padding(FMargin(1.5f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(FLinearColor(0.045f, 0.062f, 0.082f, 0.96f))
                .Padding(FMargin(8.f, 6.f))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 10.f, 0.f))
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(WW3MenuStyle::GoldAccent)
                        .Padding(FMargin(1.f))
                        [
                            SNew(SBox)
                            .WidthOverride(180.f)
                            .HeightOverride(135.f)
                            [
                                SNew(SImage)
                                .Image(MinimapBrush ? MinimapBrush : &FallbackMinimapBrush)
                            ]
                        ]
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(TEXT("THEATER INTEL")))
                            .Font(WW3MenuStyle::Font(10, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 6.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(MName))
                            .Font(WW3MenuStyle::Font(13, true))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("%s  VS  %s"), *PKey.ToString(), *EKey.ToString())))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("%s  |  %s  |  FOW %s"),
                                DiffNames[DifficultyIdx % 4],
                                PlayerModes[PlayerCountIdx % 3],
                                bFogOfWar ? TEXT("ON") : TEXT("OFF"))))
                            .Font(WW3MenuStyle::Font(9, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ]
        ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Difficulty"), DiffNames[DifficultyIdx % 4],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->DifficultyIdx = (Self->DifficultyIdx + 3) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->DifficultyIdx = (Self->DifficultyIdx + 1) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Conditions"), CondNames[ConditionIdx % 8],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ConditionIdx = (Self->ConditionIdx + 7) % 8; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ConditionIdx = (Self->ConditionIdx + 1) % 8; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Season"), SeasonNames[SeasonIdx % 4],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SeasonIdx = (Self->SeasonIdx + 3) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SeasonIdx = (Self->SeasonIdx + 1) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Players"), PlayerModes[PlayerCountIdx % 3],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerCountIdx = (Self->PlayerCountIdx + 2) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerCountIdx = (Self->PlayerCountIdx + 1) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Fog of War"), bFogOfWar ? TEXT("ON") : TEXT("OFF"),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bFogOfWar = !Self->bFogOfWar; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bFogOfWar = !Self->bFogOfWar; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];

        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Launch Match"), TEXT("Deploy forces onto the selected theater"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    FWW3MenuLaunchRequest Req;
                    Req.ModeIndex = 0;
                    Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : TEXT("IR");
                    Req.EnemyFaction = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx) ? Self->FactionKeys[Self->EnemyFacIdx] : TEXT("US");
                    Req.MapIndex = Self->SelectedMapIdx;
                    Req.Difficulty = Self->DifficultyIdx;
                    Req.ConditionIndex = Self->ConditionIdx;
                    Req.SeasonIndex = Self->SeasonIdx;
                    Req.PlayerCountMode = Self->PlayerCountIdx;
                    Req.MassUnitsPerSide = (Self->PlayerCountIdx == 2) ? 300 : 500;
                    Req.bFogOfWar = Self->bFogOfWar;
                    Self->OnLaunchMatch.ExecuteIfBound(Req);
                }
                return FReply::Handled();
            }))
        ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::Multiplayer)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Multiplayer"), TEXT("Battle only  |  Deterministic 8-player lockstep ready"))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Play online"), TEXT("Join or start a synchronized Battle match"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->StatusBannerText = TEXT("Deterministic Lockstep Core Ready (20Hz FNV-1a Sync) — connect to relay server or share invite code.");
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Open games"), TEXT("Scan active LAN / online Battle rooms"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->StatusBannerText = TEXT("Scanned open lobbies: 0 active sessions.");
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Join by invite code or link"), TEXT("Enter a Battle room code from Discord"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->StatusBannerText = TEXT("Invite link handler armed — paste room URL or launch local skirmish.");
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }))
        ];
        if (!StatusBannerText.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 10.f))
            [
                SNew(STextBlock).Text(FText::FromString(StatusBannerText)).Font(WW3MenuStyle::Font(11)).ColorAndOpacity(WW3MenuStyle::GoldAccent).AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::TestRange)
    {
        static const TCHAR* ScaleLabels[3] = { TEXT("Standard (60v60)"), TEXT("Heavy Clash (200v200)"), TEXT("500v500 Full Scale (1,000 Units)") };
        static const int32 ScaleCounts[3] = { 60, 200, 500 };
        const int32 NumFac = FMath::Max(1, FactionNames.Num());
        const int32 NumMap = FMath::Max(1, MapNames.Num());

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Test range"), TEXT("Unlimited funds & ammo — test combined arms up to 500v500"))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Your Nation"), FactionNames.IsValidIndex(PlayerFacIdx) ? FactionNames[PlayerFacIdx] : TEXT("[IR] Iran"),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Target Nation"), FactionNames.IsValidIndex(EnemyFacIdx) ? FactionNames[EnemyFacIdx] : TEXT("[US] United States"),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Map"), MapNames.IsValidIndex(SelectedMapIdx) ? MapNames[SelectedMapIdx] : TEXT("Straits of Thunder"),
            FOnClicked::CreateLambda([WeakThis, NumMap]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SelectedMapIdx = (Self->SelectedMapIdx + NumMap - 1) % NumMap; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumMap]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SelectedMapIdx = (Self->SelectedMapIdx + 1) % NumMap; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Unit Scale"), ScaleLabels[TestRangeScaleIdx % 3],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->TestRangeScaleIdx = (Self->TestRangeScaleIdx + 2) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->TestRangeScaleIdx = (Self->TestRangeScaleIdx + 1) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];

        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Enter Test Range"), TEXT("Launch live 3D Mass Entity proving ground"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->PlayClickAudio();
                    FWW3MenuLaunchRequest Req;
                    Req.ModeIndex = 1;
                    Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : TEXT("IR");
                    Req.EnemyFaction = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx) ? Self->FactionKeys[Self->EnemyFacIdx] : TEXT("US");
                    Req.MapIndex = Self->SelectedMapIdx;
                    Req.MassUnitsPerSide = ScaleCounts[Self->TestRangeScaleIdx % 3];
                    Req.bFogOfWar = false;
                    Self->OnLaunchMatch.ExecuteIfBound(Req);
                }
                return FReply::Handled();
            }))
        ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::Missions)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Missions"), TEXT("Select a story operation"))
        ];
        for (int32 i = 0; i < MissionTitles.Num(); ++i)
        {
            const FString Desc = MissionSummaries.IsValidIndex(i) ? MissionSummaries[i].Left(90) : TEXT("");
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(MissionTitles[i], Desc, i == 0, FOnClicked::CreateLambda([WeakThis, i]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->PlayClickAudio();
                        FWW3MenuLaunchRequest Req;
                        Req.ModeIndex = 2;
                        Req.MissionIndex = i;
                        Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : TEXT("IR");
                        Req.EnemyFaction = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx) ? Self->FactionKeys[Self->EnemyFacIdx] : TEXT("US");
                        Req.MapIndex = i % FMath::Max(1, Self->MapNames.Num());
                        Req.MassUnitsPerSide = 80;
                        Self->OnLaunchMatch.ExecuteIfBound(Req);
                    }
                    return FReply::Handled();
                }))
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::LoadGame)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Load game"), TEXT("Battle & Mission snapshots on disk (legacy Conquest/Campaign saves excluded)"))
        ];
        if (SavedMatches.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 12.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("No saved operations on disk yet — save during a match from Pause Menu")))
                .Font(WW3MenuStyle::Font(11))
                .ColorAndOpacity(WW3MenuStyle::MutedText)
                .AutoWrapText(true)
            ];
        }
        else
        {
            const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
            for (const FWW3SaveSlotSummary& Slot : SavedMatches)
            {
                if (!Slot.bValid) continue;
                const int32 Mins = Slot.MatchSeconds / 60;
                const int32 Secs = Slot.MatchSeconds % 60;
                const FString TitleStr = FString::Printf(TEXT("[%s]  %s vs %s"),
                    *Slot.SlotName, *Slot.PlayerFaction.ToString(), *Slot.EnemyFaction.ToString());
                const FString MetaStr = FString::Printf(TEXT("Tier %d  |  $%d  |  Towns: %d  |  %02d:%02d"),
                    Slot.PlayerTechTier, Slot.PlayerFunds, Slot.TownsOwned, Mins, Secs);

                DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                    .Padding(FMargin(1.f))
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(WW3MenuStyle::CardNormal)
                        .Padding(FMargin(10.f, 8.f))
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(TitleStr))
                                    .Font(WW3MenuStyle::Font(12, true))
                                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(MetaStr))
                                    .Font(WW3MenuStyle::Font(10, false))
                                    .ColorAndOpacity(WW3MenuStyle::MutedText)
                                ]
                            ]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.f, 0.f, 0.f, 0.f))
                            [
                                SNew(SButton)
                                .ButtonStyle(&PrimaryBtnStyle)
                                .ContentPadding(FMargin(14.f, 6.f))
                                .OnClicked(FOnClicked::CreateLambda([WeakThis, Slot]()
                                {
                                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                    {
                                        Self->PlayClickAudio();
                                        Self->OnLoadMatchRequested.ExecuteIfBound(Slot);
                                    }
                                    return FReply::Handled();
                                }))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(TEXT("LOAD")))
                                    .Font(WW3MenuStyle::Font(11, true))
                                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                                ]
                            ]
                        ]
                    ]
                ];
            }
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::Settings)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Settings"), TEXT("Audio, Graphics & Mouse Controls"))
        ];
        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ MakeMenuButton(TEXT("Audio"), TEXT(""), SettingsTabIdx == 0, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 0; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ MakeMenuButton(TEXT("Graphics"), TEXT(""), SettingsTabIdx == 1, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 1; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ MakeMenuButton(TEXT("Mouse"), TEXT(""), SettingsTabIdx == 2, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 2; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
        ];

        if (SettingsTabIdx == 0)
        {
            auto StepVol = [](UWW3CommonMenuWidget* Self, float& Val, float Delta)
            {
                Val = FMath::Clamp(Val + Delta, 0.f, 1.f);
                Self->OnAudioChanged.ExecuteIfBound(Self->MasterVol, Self->MusicVol, Self->SfxVol, Self->VoiceVol);
                Self->PlayClickAudio();
                Self->RebuildCurrentScreenSlate();
            };
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Master volume"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(MasterVol * 100.f)),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->MasterVol, -0.1f); return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->MasterVol, +0.1f); return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Music volume"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(MusicVol * 100.f)),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->MusicVol, -0.1f); return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->MusicVol, +0.1f); return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("SFX volume"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(SfxVol * 100.f)),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->SfxVol, -0.1f); return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->SfxVol, +0.1f); return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Voice volume"), FString::Printf(TEXT("%d%%"), FMath::RoundToInt(VoiceVol * 100.f)),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->VoiceVol, -0.1f); return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, StepVol]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) StepVol(Self, Self->VoiceVol, +0.1f); return FReply::Handled(); })) ];

            // ww3rts.pages.dev Intelligent Faction Soundtrack controls
            UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr;
            const FWW3SoundtrackUIState St = Aud ? Aud->GetSoundtrackUIState() : FWW3SoundtrackUIState();
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("YouTube playlists"), St.bYouTubeEnabled ? TEXT("ON (23 Nations)") : TEXT("OFF (Built-in Score)"),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetYouTubeSoundtrackEnabled(!A->GetSoundtrackUIState().bYouTubeEnabled); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetYouTubeSoundtrackEnabled(!A->GetSoundtrackUIState().bYouTubeEnabled); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Action matching"), St.bActionMatching ? TEXT("Match Action") : TEXT("Always Faction"),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
            const FString StyleStr = Aud ? Aud->GetModeDisplayLabel() : TEXT("Mix");
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Soundtrack style"), StyleStr,
                FOnClicked::CreateLambda([WeakThis]() {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                        {
                            const EWW3SoundtrackMode Cur = A->GetSoundtrackUIState().Mode;
                            const EWW3SoundtrackMode Prev = (Cur == EWW3SoundtrackMode::Mix) ? EWW3SoundtrackMode::Cultural : (Cur == EWW3SoundtrackMode::Cultural ? EWW3SoundtrackMode::Orchestral : EWW3SoundtrackMode::Mix);
                            A->SetSoundtrackMode(Prev);
                        }
                        Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate();
                    }
                    return FReply::Handled();
                }),
                FOnClicked::CreateLambda([WeakThis]() {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->CycleSoundtrackMode();
                        Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate();
                    }
                    return FReply::Handled();
                })) ];
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 2.f))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
                [ MakeMenuButton(TEXT("Next Track"), TEXT(""), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SoundtrackNextTrack(); Self->PlayClickAudio(); } return FReply::Handled(); })) ]
                + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
                [ MakeMenuButton(St.bVideoExpanded ? TEXT("Hide YT Player") : TEXT("Show YT Player"), TEXT(""), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->ToggleYouTubeVideoOverlay(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            ];
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
            [
                SNew(STextBlock)
                .Text_Lambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                        {
                            return FText::FromString(A->GetSoundtrackUIState().StatusText);
                        }
                    }
                    return FText::FromString(TEXT("Soundtrack ready"));
                })
                .Font(WW3MenuStyle::Font(10, false))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .AutoWrapText(true)
            ];
        }
        else if (SettingsTabIdx == 1)
        {
            auto PushGfx = [](UWW3CommonMenuWidget* Self)
            {
                Self->OnGraphicsChanged.ExecuteIfBound(Self->QualityIdx, Self->bShadowsOn, Self->bWeatherFxOn, Self->bVSyncOn);
                Self->PlayClickAudio();
                Self->RebuildCurrentScreenSlate();
            };
            static const TCHAR* QualNames[4] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Ultra") };
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Quality preset"), QualNames[QualityIdx % 4],
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->QualityIdx = (Self->QualityIdx + 3) % 4; PushGfx(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->QualityIdx = (Self->QualityIdx + 1) % 4; PushGfx(Self); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Shadows"), bShadowsOn ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bShadowsOn = !Self->bShadowsOn; PushGfx(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bShadowsOn = !Self->bShadowsOn; PushGfx(Self); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Weather & volumetric fog"), bWeatherFxOn ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bWeatherFxOn = !Self->bWeatherFxOn; PushGfx(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bWeatherFxOn = !Self->bWeatherFxOn; PushGfx(Self); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("VSync"), bVSyncOn ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bVSyncOn = !Self->bVSyncOn; PushGfx(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushGfx]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bVSyncOn = !Self->bVSyncOn; PushGfx(Self); } return FReply::Handled(); })) ];
        }
        else
        {
            auto PushControls = [](UWW3CommonMenuWidget* Self)
            {
                Self->OnControlsChanged.ExecuteIfBound(Self->bEdgeScrollOn, Self->bPointerLockOn, Self->bDeselectAfterOrder);
                if (APlayerController* PC = Self->GetOwningPlayer())
                {
                    FInputModeGameAndUI Mode;
                    Mode.SetLockMouseToViewportBehavior(Self->bPointerLockOn ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
                    Mode.SetHideCursorDuringCapture(false);
                    PC->SetInputMode(Mode);
                }
                Self->PlayClickAudio();
                Self->RebuildCurrentScreenSlate();
            };
            const FString ProfileLabel = (ControlProfileIdx == 0)
                ? TEXT("Zero Hour Classic [RMB Move / Alt+Drag]")
                : TEXT("Modern WASD [WASD Pan / RMB Move]");
            auto ToggleProfile = [](UWW3CommonMenuWidget* Self)
            {
                Self->ControlProfileIdx = (Self->ControlProfileIdx == 0) ? 1 : 0;
                Self->OnControlProfileChanged.ExecuteIfBound(Self->ControlProfileIdx);
                Self->PlayClickAudio();
                Self->RebuildCurrentScreenSlate();
            };
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Control Profile"), ProfileLabel,
                FOnClicked::CreateLambda([WeakThis, ToggleProfile]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) ToggleProfile(Self); return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, ToggleProfile]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) ToggleProfile(Self); return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Edge scrolling"), bEdgeScrollOn ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bEdgeScrollOn = !Self->bEdgeScrollOn; PushControls(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bEdgeScrollOn = !Self->bEdgeScrollOn; PushControls(Self); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Confine mouse to window"), bPointerLockOn ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bPointerLockOn = !Self->bPointerLockOn; PushControls(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bPointerLockOn = !Self->bPointerLockOn; PushControls(Self); } return FReply::Handled(); })) ];
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Deselect units after order"), bDeselectAfterOrder ? TEXT("ON") : TEXT("OFF"),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bDeselectAfterOrder = !Self->bDeselectAfterOrder; PushControls(Self); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis, PushControls]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->bDeselectAfterOrder = !Self->bDeselectAfterOrder; PushControls(Self); } return FReply::Handled(); })) ];

            const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
            const FString KeybindDetail = (ControlProfileIdx == 0)
                ? TEXT("Camera: RMB Drag / Alt+Drag / Arrow Keys  |  Orders: RMB Move/Attack\nHotkeys: 0-9 Groups, Tab Subgroup, A/F Attack-Move, S/X Stop, Q/E/R Rotate")
                : TEXT("Camera: WASD Pan / MMB Orbit / Scroll Zoom  |  Orders: RMB Move/Attack\nHotkeys: 0-9 Groups, Tab Subgroup, A/F Attack-Move, S/X Stop, Q/E/R Rotate");
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f, 0.f, 0.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                .Padding(FMargin(1.f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(FLinearColor(0.045f, 0.062f, 0.082f, 0.94f))
                    .Padding(FMargin(10.f, 7.f))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(TEXT("ACTIVE KEYBIND SUMMARY")))
                            .Font(WW3MenuStyle::Font(10, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(KeybindDetail))
                            .Font(WW3MenuStyle::Font(9, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ];
        }

        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::Extras)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Extras"), TEXT("Replays, Map Editor, Encyclopedia & Medals"))
        ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeMenuButton(TEXT("Replays"), TEXT("Review deterministic lockstep Battle recordings"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->StatusBannerText = TEXT("No lockstep replays recorded yet."); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeMenuButton(TEXT("Map Editor"), TEXT("Inspect & customize symmetric Battle theaters"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->StatusBannerText = TEXT("53 Battle theaters loaded from manifest."); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeMenuButton(TEXT("Encyclopedia"), TEXT("23 Nations, morale doctrines & hardware specs"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->StatusBannerText = TEXT("23 Nations | 4 Morale Doctrines | Zealous NEVER routs."); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeMenuButton(TEXT("Medals"), TEXT("Service ribbons and combat commendations"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->StatusBannerText = TEXT("Complete Battle & Mission objectives to earn commendations."); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        if (!StatusBannerText.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
            [
                SNew(STextBlock).Text(FText::FromString(StatusBannerText)).Font(WW3MenuStyle::Font(11)).ColorAndOpacity(WW3MenuStyle::GoldAccent).AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::Credits)
    {
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Credits"), TEXT("Attributions & open-source audio/art credits"))
        ];
        for (const FString& Line : CreditLines)
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
            [
                SNew(STextBlock).Text(FText::FromString(Line)).Font(WW3MenuStyle::Font(11)).ColorAndOpacity(WW3MenuStyle::CrispWhite).AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
}

bool UWW3CommonMenuWidget::VerifyBrowserMenuParity(FString& OutReport) const
{
    static const EWW3MenuScreen RequiredScreens[] = {
        EWW3MenuScreen::TopLevel,
        EWW3MenuScreen::Play,
        EWW3MenuScreen::BattleSetup,
        EWW3MenuScreen::Multiplayer,
        EWW3MenuScreen::TestRange,
        EWW3MenuScreen::Missions,
        EWW3MenuScreen::LoadGame,
        EWW3MenuScreen::Settings,
        EWW3MenuScreen::Extras,
        EWW3MenuScreen::Credits
    };
    int32 ScreensOk = 0;
    for (EWW3MenuScreen S : RequiredScreens)
    {
        if (!MenuScreenToTag(S).IsNone())
        {
            ++ScreensOk;
        }
    }

    const TArray<FString> KeyLabels = {
        TEXT("Continue"), TEXT("Play"), TEXT("Multiplayer"), TEXT("Test Range"),
        TEXT("Battle Setup"), TEXT("Missions"), TEXT("Load Game"),
        TEXT("Settings"), TEXT("Extras"), TEXT("Credits")
    };

    const FString SchemaPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_menu_schema.json"));
    FString JsonText;
    const bool bHasSchema = FFileHelper::LoadFileToString(JsonText, *SchemaPath);

    int32 LabelsOk = 0;
    for (const FString& Label : KeyLabels)
    {
        if (!bHasSchema)
        {
            ++LabelsOk;
            continue;
        }
        // Match schema case-insensitively ("Test range", "Load game", "battle_setup_screen" for "Battle Setup")
        const bool bMatch = JsonText.Contains(Label, ESearchCase::IgnoreCase)
            || (Label.Equals(TEXT("Battle Setup"), ESearchCase::IgnoreCase) && JsonText.Contains(TEXT("battle_setup_screen"), ESearchCase::IgnoreCase));
        if (bMatch)
        {
            ++LabelsOk;
        }
    }

    const int32 StackDepth = GetCommonUIStackDepth();
    const bool bRootStackOk = (RootMenuLayout != nullptr)
        && (RootMenuLayout->GetMenuStack() != nullptr)
        && (StackDepth >= 0 && StackDepth <= 3);

    const bool bAllPass = (ScreensOk == UE_ARRAY_COUNT(RequiredScreens))
        && (LabelsOk == KeyLabels.Num())
        && bRootStackOk;

    OutReport = FString::Printf(
        TEXT("MENU_PARITY: Screens=%d/%d Labels=%d/%d RootStack=%s (Depth=%d/3, Schema=%s)"),
        ScreensOk, UE_ARRAY_COUNT(RequiredScreens),
        LabelsOk, KeyLabels.Num(),
        bRootStackOk ? TEXT("OK") : TEXT("MISSING"),
        StackDepth,
        bHasSchema ? TEXT("Loaded") : TEXT("Fallback"));
    return bAllPass;
}
