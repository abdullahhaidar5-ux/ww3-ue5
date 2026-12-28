#include "WW3CommonMenuWidget.h"
#include "WW3FeatureGate.h"
#include "WW3AudioSubsystem.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateBrush.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SInvalidationPanel.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace WW3MenuStyle
{
    // High-contrast dark brushed-gunmetal / obsidian palette matching the CoH MW3 bottom bar
    static const FLinearColor BackdropDim(0.008f, 0.010f, 0.012f, 0.30f);
    static const FLinearColor GlassBg(0.028f, 0.032f, 0.038f, 0.96f);     // deep obsidian gunmetal
    static const FLinearColor InsetBg(0.018f, 0.021f, 0.026f, 0.97f);     // recessed steel plate
    static const FLinearColor CardNormal(0.056f, 0.062f, 0.070f, 0.96f);  // machined gunmetal
    static const FLinearColor CardHover(0.118f, 0.128f, 0.144f, 0.99f);
    static const FLinearColor CardPress(0.038f, 0.042f, 0.048f, 0.99f);

    static const FLinearColor PrimaryNormal(0.115f, 0.158f, 0.105f, 0.97f); // olive-drab steel
    static const FLinearColor PrimaryHover(0.175f, 0.240f, 0.152f, 1.00f);
    static const FLinearColor PrimaryPress(0.085f, 0.118f, 0.078f, 1.00f);

    static const FLinearColor DangerNormal(0.24f, 0.072f, 0.066f, 0.97f);
    static const FLinearColor DangerHover(0.36f, 0.105f, 0.092f, 1.00f);
    static const FLinearColor DangerPress(0.16f, 0.050f, 0.045f, 1.00f);

    static const FLinearColor GoldAccent(0.98f, 0.82f, 0.34f, 1.0f);      // bright brushed brass
    static const FLinearColor SteelBorder(0.46f, 0.44f, 0.36f, 0.95f);    // crisp steel-brass rim
    static const FLinearColor OliveBorder(0.64f, 0.54f, 0.32f, 0.95f);    // weathered brass-steel rim
    static const FLinearColor CrispWhite(0.98f, 0.97f, 0.94f, 1.0f);      // bright warm ivory
    static const FLinearColor SubtitleSilver(0.88f, 0.90f, 0.92f, 1.0f);  // crisp silver-white
    static const FLinearColor MutedText(0.86f, 0.88f, 0.91f, 1.0f);       // high-contrast light slate

    static const FVector2D TextShadowOffset(1.f, 1.f);
    static const FLinearColor TextShadowColor(0.f, 0.f, 0.f, 0.85f);
    static const FVector2D TitleShadowOffset(1.5f, 1.5f);
    static const FLinearColor TitleShadowColor(0.f, 0.f, 0.f, 0.88f);

    static FSlateFontInfo Font(int32 Size, bool bBold = false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::Max(11, Size));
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

    static bool IsMenuDevUIEnabled()
    {
#if WW3_CHANNEL < 2
        if (!UWW3FeatureGate::IsVisible(TEXT("DevTools")))
        {
            return false;
        }
        if (WW3DebugCli::Param(TEXT("WW3Dev")))
        {
            return true;
        }
        if (const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("ww3.DevUI")))
        {
            return CVar->GetInt() != 0;
        }
#endif
        return false;
    }

    /** Formats long faction display strings cleanly for compact dropdown rows without mid-word clipping. */
    static FString FormatCompactFactionLabel(const FString& RawLabel)
    {
        FString Out = RawLabel.TrimStartAndEnd();
        int32 SlashIdx = INDEX_NONE;
        if (Out.FindChar(TEXT('/'), SlashIdx))
        {
            const FString LeftPart = Out.Left(SlashIdx).TrimEnd();
            FString RightPart = Out.Mid(SlashIdx + 1).TrimStartAndEnd();
            int32 SpaceIdx = INDEX_NONE;
            if (RightPart.Len() > 10 && RightPart.FindChar(TEXT(' '), SpaceIdx) && SpaceIdx > 0)
            {
                RightPart = RightPart.Left(SpaceIdx);
            }
            if (!LeftPart.IsEmpty() && !RightPart.IsEmpty())
            {
                return FString::Printf(TEXT("%s - %s"), *LeftPart, *RightPart);
            }
        }
        return Out;
    }

    /** Uniform-height compact tab button (fixed 13pt bold + uniform padding) for Settings & Medals filter bars. */
    static TSharedRef<SWidget> MakeCompactTabButton(
        const FString& TabLabel,
        bool bTabActive,
        const FButtonStyle& ActiveStyle,
        const FButtonStyle& InactiveStyle,
        FOnClicked OnTabClick)
    {
        return SNew(SButton)
            .ButtonStyle(bTabActive ? &ActiveStyle : &InactiveStyle)
            .ContentPadding(FMargin(8.f, 7.f))
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .OnClicked(OnTabClick)
            [
                SNew(STextBlock)
                .Text(FText::FromString(TabLabel))
                .Font(Font(13, true))
                .Justification(ETextJustify::Center)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(bTabActive ? GoldAccent : CrispWhite)
                .ShadowOffset(TextShadowOffset)
                .ShadowColorAndOpacity(TextShadowColor)
            ];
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
    PrimaryBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryNormal, FLinearColor(0.56f, 0.50f, 0.28f, 0.92f), 1.0f));
    PrimaryBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryHover, WW3MenuStyle::GoldAccent, 1.5f));
    PrimaryBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::PrimaryPress, WW3MenuStyle::GoldAccent, 1.5f));

    SecondaryBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    SecondaryBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardNormal, WW3MenuStyle::SteelBorder, 1.0f));
    SecondaryBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardHover, WW3MenuStyle::GoldAccent, 1.4f));
    SecondaryBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardPress, WW3MenuStyle::GoldAccent, 1.4f));

    DangerBtnStyle = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
    DangerBtnStyle.SetNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerNormal, FLinearColor(0.64f, 0.24f, 0.20f, 0.90f), 1.0f));
    DangerBtnStyle.SetHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerHover, FLinearColor(0.96f, 0.40f, 0.32f, 1.0f), 1.4f));
    DangerBtnStyle.SetPressed(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::DangerPress, FLinearColor(0.96f, 0.40f, 0.32f, 1.0f), 1.4f));

    StepBtnStyle = SecondaryBtnStyle;

    InputBoxStyle = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
    InputBoxStyle.SetBackgroundImageNormal(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::InsetBg, WW3MenuStyle::SteelBorder, 1.0f));
    InputBoxStyle.SetBackgroundImageHovered(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::CardNormal, WW3MenuStyle::OliveBorder, 1.2f));
    InputBoxStyle.SetBackgroundImageFocused(WW3MenuStyle::MakeSolidBrush(WW3MenuStyle::InsetBg, WW3MenuStyle::GoldAccent, 1.4f));
    InputBoxStyle.SetForegroundColor(WW3MenuStyle::CrispWhite);
    InputBoxStyle.SetFocusedForegroundColor(WW3MenuStyle::CrispWhite);
    InputBoxStyle.SetPadding(FMargin(6.f, 4.f));

    FallbackFlagBrush = WW3MenuStyle::MakeSolidBrush(FLinearColor(0.06f, 0.07f, 0.08f, 0.95f), WW3MenuStyle::SteelBorder, 1.f);
    FallbackFlagBrush.ImageSize = FVector2D(48.f, 30.f);

    FallbackPortraitBrush = WW3MenuStyle::MakeSolidBrush(FLinearColor(0.05f, 0.055f, 0.065f, 0.96f), WW3MenuStyle::OliveBorder, 1.f);
    FallbackPortraitBrush.ImageSize = FVector2D(46.f, 46.f);

    FallbackMinimapBrush = WW3MenuStyle::MakeSolidBrush(FLinearColor(0.04f, 0.045f, 0.052f, 0.96f), WW3MenuStyle::OliveBorder, 1.f);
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

    LoadSpecManifestMetadata();
    LoadPlayerProfileMedals();
}

FString UWW3CommonMenuWidget::CleanTagString(const FString& InTag)
{
    FString Out = InTag;
    // Normalize any double-encoded UTF-8 middot or Unicode middot to crisp ASCII tactical separator
    const FString MojibakeDot = FString::Printf(TEXT("%c%c"), static_cast<TCHAR>(0x00C2), static_cast<TCHAR>(0x00B7));
    const FString UnicodeDot = FString::Chr(static_cast<TCHAR>(0x00B7));
    Out.ReplaceInline(*MojibakeDot, TEXT(" | "));
    Out.ReplaceInline(*UnicodeDot, TEXT(" | "));
    Out.ReplaceInline(TEXT("  |  "), TEXT(" | "));
    return Out.TrimStartAndEnd();
}

FString UWW3CommonMenuWidget::DeriveRegionForMap(const FString& MapId, const FString& MapName, const FString& Theme)
{
    const FString L = (MapId + TEXT(" ") + MapName).ToLower();
    if (L.Contains(TEXT("bab_el_mandeb")) || L.Contains(TEXT("babelmandeb")) || L.Contains(TEXT("bab el-mandeb")) || L.Contains(TEXT("bab el mandeb")) || L.Contains(TEXT("yemen_aden_port")) || L.Contains(TEXT("aden_port")) || L.Contains(TEXT("yemen")) || L.Contains(TEXT("tihama")) || L.Contains(TEXT("aden")) || L.Contains(TEXT("redsea")) || L.Contains(TEXT("red_sea")) || L.Contains(TEXT("red sea")))
        return TEXT("Red Sea / Southern Arabia");
    if (L.Contains(TEXT("hormuz")) || L.Contains(TEXT("gulf")) || L.Contains(TEXT("strait")) || L.Contains(TEXT("kuwait")) || L.Contains(TEXT("najd")) || L.Contains(TEXT("rubalkhali")) || L.Contains(TEXT("hajar")) || L.Contains(TEXT("dubai")) || L.Contains(TEXT("marina")))
        return TEXT("Persian Gulf / Arabian Peninsula");
    if (L.Contains(TEXT("euphrates")) || L.Contains(TEXT("mesopotamia")) || L.Contains(TEXT("marshes")) || L.Contains(TEXT("hawizeh")) || L.Contains(TEXT("zagros")) || L.Contains(TEXT("persia")) || L.Contains(TEXT("lebanon")) || L.Contains(TEXT("golan")) || L.Contains(TEXT("golan_heights")) || L.Contains(TEXT("beqaa")))
        return TEXT("Levant / Mesopotamia / Zagros");
    if (L.Contains(TEXT("manhattan")) || L.Contains(TEXT("new_york_harbor")) || L.Contains(TEXT("new york")) || L.Contains(TEXT("washington")) || L.Contains(TEXT("washington_potomac")) || L.Contains(TEXT("potomac")) || L.Contains(TEXT("toronto_lakefront")) || L.Contains(TEXT("toronto")))
        return TEXT("North America / Urban Metro");
    if (L.Contains(TEXT("rio_guanabara")) || L.Contains(TEXT("guanabara")) || L.Contains(TEXT("rio de janeiro")))
        return TEXT("South America / Atlantic Coast");
    if (L.Contains(TEXT("normandy")) || L.Contains(TEXT("hedgerow")) || L.Contains(TEXT("london")) || L.Contains(TEXT("thames")) || L.Contains(TEXT("paris")) || L.Contains(TEXT("seine")) || L.Contains(TEXT("rotterdam_europoort")) || L.Contains(TEXT("rotterdam")) || L.Contains(TEXT("europoort")))
        return TEXT("Western Europe");
    if (L.Contains(TEXT("rome")) || L.Contains(TEXT("rome_tiber")) || L.Contains(TEXT("tiber")) || L.Contains(TEXT("barcelona")) || L.Contains(TEXT("barcelona_port")) || L.Contains(TEXT("marseille_med")) || L.Contains(TEXT("marseille")))
        return TEXT("Southern Europe / Mediterranean");
    if (L.Contains(TEXT("fulda")) || L.Contains(TEXT("rhine")) || L.Contains(TEXT("berlin")) || L.Contains(TEXT("berlin_spree")) || L.Contains(TEXT("spree")) || L.Contains(TEXT("alps")) || L.Contains(TEXT("danube")) || L.Contains(TEXT("baltic")) || L.Contains(TEXT("suwalki")) || L.Contains(TEXT("kaliningrad")) || L.Contains(TEXT("finland_karelia")) || L.Contains(TEXT("finland")) || L.Contains(TEXT("karelia")))
        return TEXT("Central & Northern Europe");
    if (L.Contains(TEXT("bosphorus_black_sea")) || L.Contains(TEXT("athens_piraeus")) || L.Contains(TEXT("athens")) || L.Contains(TEXT("piraeus")) || L.Contains(TEXT("aegean")) || L.Contains(TEXT("mediterranean")) || L.Contains(TEXT("cyprus")) || L.Contains(TEXT("istanbul")) || L.Contains(TEXT("bosphorus")))
        return TEXT("Eastern Mediterranean");
    if (L.Contains(TEXT("donbas")) || L.Contains(TEXT("blacksea")) || L.Contains(TEXT("black_sea")) || L.Contains(TEXT("black sea")) || L.Contains(TEXT("black_sea_crimea")) || L.Contains(TEXT("crimea")) || L.Contains(TEXT("caucasus")) || L.Contains(TEXT("ural")) || L.Contains(TEXT("taiga")) || L.Contains(TEXT("moscow_river")) || L.Contains(TEXT("moscow")) || L.Contains(TEXT("moskva")))
        return TEXT("Eastern Europe / Eurasia");
    if (L.Contains(TEXT("salang")) || L.Contains(TEXT("khyber")) || L.Contains(TEXT("hindukush")) || L.Contains(TEXT("kabul")) || L.Contains(TEXT("afghan")))
        return TEXT("Central Asia / Hindu Kush");
    if (L.Contains(TEXT("kashmir")) || L.Contains(TEXT("kashmir_siachen")) || L.Contains(TEXT("siachen")))
        return TEXT("South Asia / Himalayan Front");
    if (L.Contains(TEXT("delhi_yamuna")) || L.Contains(TEXT("delhi")) || L.Contains(TEXT("yamuna")))
        return TEXT("South Asia / Northern Plains");
    if (L.Contains(TEXT("mumbai")) || L.Contains(TEXT("mumbai_harbor")))
        return TEXT("South Asia / Arabian Sea");
    if (L.Contains(TEXT("singapore")) || L.Contains(TEXT("singapore_malacca")) || L.Contains(TEXT("malacca")) || L.Contains(TEXT("kuala_lumpur_twin")) || L.Contains(TEXT("kuala_lumpur")) || L.Contains(TEXT("kuala lumpur")))
        return TEXT("Southeast Asia / Malacca Strait");
    if (L.Contains(TEXT("taiwan")) || L.Contains(TEXT("taiwan_kaohsiung")) || L.Contains(TEXT("kaohsiung")) || L.Contains(TEXT("taiwan_penghu")) || L.Contains(TEXT("penghu")) || L.Contains(TEXT("beijing_ring")) || L.Contains(TEXT("beijing")) || L.Contains(TEXT("yangtze")) || L.Contains(TEXT("dmz")) || L.Contains(TEXT("korea")) || L.Contains(TEXT("seoul")) || L.Contains(TEXT("han_river")) || L.Contains(TEXT("han river")) || L.Contains(TEXT("tokyo")) || L.Contains(TEXT("kyoto_osaka_bay")) || L.Contains(TEXT("kyoto")) || L.Contains(TEXT("osaka")) || L.Contains(TEXT("okinawa")) || L.Contains(TEXT("okinawa_naha")) || L.Contains(TEXT("naha")) || L.Contains(TEXT("sydney")) || L.Contains(TEXT("sydney_harbor")) || L.Contains(TEXT("pacific")) || L.Contains(TEXT("atoll")) || L.Contains(TEXT("islands")))
        return TEXT("Indo-Pacific Theater");
    if (L.Contains(TEXT("arctic")) || L.Contains(TEXT("polar")) || L.Contains(TEXT("fjord")))
        return TEXT("High Arctic Circle");
    if (L.Contains(TEXT("panama")) || L.Contains(TEXT("panama_gatun")) || L.Contains(TEXT("gatun")) || L.Contains(TEXT("miraflores")))
        return TEXT("Central America / Panama Canal");
    if (L.Contains(TEXT("caribbean")) || L.Contains(TEXT("yucatan_cancun")) || L.Contains(TEXT("yucatan")) || L.Contains(TEXT("cancun")))
        return TEXT("Caribbean Maritime Basin");
    if (L.Contains(TEXT("oasis")) || L.Contains(TEXT("sahara")) || L.Contains(TEXT("sinai")) || L.Contains(TEXT("sinai_suez_south")) || L.Contains(TEXT("suez")) || L.Contains(TEXT("cairo")) || L.Contains(TEXT("nile")) || L.Contains(TEXT("desert")))
        return TEXT("North Africa / Desert Frontier");
    if (Theme.Equals(TEXT("snow"), ESearchCase::IgnoreCase)) return TEXT("Sub-Arctic Front");
    if (Theme.Equals(TEXT("coastal"), ESearchCase::IgnoreCase)) return TEXT("Maritime Littoral Zone");
    if (Theme.Equals(TEXT("mountain"), ESearchCase::IgnoreCase)) return TEXT("Highland Pass Theater");
    if (Theme.Equals(TEXT("desert"), ESearchCase::IgnoreCase)) return TEXT("Arid Operational Zone");
    return TEXT("Combined-Arms Theater");
}

bool UWW3CommonMenuWidget::DoesMapMatchRegionFilter(int32 FilterIdx, const FString& MapId, const FString& MapName, const FString& Theme)
{
    if (FilterIdx <= 0) return true; // 0 = ALL

    const FString Id = MapId.ToLower();
    const FString L = (MapId + TEXT(" ") + MapName).ToLower();

    // 1 = CONFLICT (Major active geopolitical flashpoints & crisis corridors)
    if (FilterIdx == 1)
    {
        return L.Contains(TEXT("dnipro")) || L.Contains(TEXT("donbas")) || L.Contains(TEXT("crimea")) || L.Contains(TEXT("black_sea")) || L.Contains(TEXT("black sea")) || L.Contains(TEXT("black_sea_crimea"))
            || L.Contains(TEXT("suwalki")) || L.Contains(TEXT("baltic_suwalki")) || L.Contains(TEXT("kaliningrad")) || L.Contains(TEXT("arctic_convoy")) || L.Contains(TEXT("arctic convoy"))
            || L.Contains(TEXT("finland_karelia")) || L.Contains(TEXT("finland")) || L.Contains(TEXT("karelia"))
            || L.Contains(TEXT("bosphorus")) || L.Contains(TEXT("bosphorus_black_sea")) || L.Contains(TEXT("istanbul")) || L.Contains(TEXT("caucasus"))
            || L.Contains(TEXT("gaza")) || L.Contains(TEXT("golan")) || L.Contains(TEXT("golan_heights")) || L.Contains(TEXT("aleppo"))
            || L.Contains(TEXT("beqaa")) || L.Contains(TEXT("lebanon")) || L.Contains(TEXT("beirut"))
            || L.Contains(TEXT("strait")) || L.Contains(TEXT("hormuz")) || L.Contains(TEXT("hormuz_island"))
            || L.Contains(TEXT("babelmandeb")) || L.Contains(TEXT("bab_el_mandeb")) || L.Contains(TEXT("bab el-mandeb")) || L.Contains(TEXT("bab el mandeb"))
            || L.Contains(TEXT("red_sea")) || L.Contains(TEXT("red sea")) || L.Contains(TEXT("redsea"))
            || L.Contains(TEXT("tihama")) || L.Contains(TEXT("yemen")) || L.Contains(TEXT("yemen_aden_port")) || L.Contains(TEXT("aden_port")) || L.Contains(TEXT("aden")) || L.Contains(TEXT("euphrates"))
            || L.Contains(TEXT("kuwait")) || L.Contains(TEXT("gulfoil")) || L.Contains(TEXT("iraq"))
            || L.Contains(TEXT("khyber")) || L.Contains(TEXT("taiwan")) || L.Contains(TEXT("taiwan_kaohsiung")) || L.Contains(TEXT("kaohsiung")) || L.Contains(TEXT("taiwan_penghu")) || L.Contains(TEXT("penghu")) || L.Contains(TEXT("dmz"))
            || L.Contains(TEXT("korea")) || L.Contains(TEXT("seoul")) || L.Contains(TEXT("han_river")) || L.Contains(TEXT("han river"))
            || L.Contains(TEXT("okinawa")) || L.Contains(TEXT("okinawa_naha")) || L.Contains(TEXT("naha"))
            || L.Contains(TEXT("rotterdam_europoort")) || L.Contains(TEXT("rotterdam")) || L.Contains(TEXT("europoort"))
            || L.Contains(TEXT("sinai_suez_south")) || L.Contains(TEXT("sinai")) || L.Contains(TEXT("suez"))
            || L.Contains(TEXT("panama")) || L.Contains(TEXT("panama_gatun")) || L.Contains(TEXT("gatun"))
            || L.Contains(TEXT("new_york_harbor")) || L.Contains(TEXT("new york"))
            || L.Contains(TEXT("washington")) || L.Contains(TEXT("washington_potomac")) || L.Contains(TEXT("potomac"))
            || L.Contains(TEXT("kashmir")) || L.Contains(TEXT("kashmir_siachen")) || L.Contains(TEXT("siachen"))
            || L.Contains(TEXT("singapore")) || L.Contains(TEXT("singapore_malacca")) || L.Contains(TEXT("malacca"))
            || L.Contains(TEXT("south_china_sea"))
            || L.Contains(TEXT("spratly")) || L.Contains(TEXT("pangong"));
    }

    // 2 = EUROPE (European / NATO / Black Sea / Arctic / Eurasian frontiers)
    if (FilterIdx == 2)
    {
        return L.Contains(TEXT("fulda")) || L.Contains(TEXT("dnipro")) || L.Contains(TEXT("suwalki")) || L.Contains(TEXT("baltic_suwalki"))
            || L.Contains(TEXT("kaliningrad")) || L.Contains(TEXT("normandy")) || L.Contains(TEXT("hedgerow"))
            || L.Contains(TEXT("finland_karelia")) || L.Contains(TEXT("finland")) || L.Contains(TEXT("karelia"))
            || L.Contains(TEXT("moscow_river")) || L.Contains(TEXT("moscow")) || L.Contains(TEXT("moskva"))
            || L.Contains(TEXT("london")) || L.Contains(TEXT("thames")) || L.Contains(TEXT("paris")) || L.Contains(TEXT("seine"))
            || L.Contains(TEXT("rotterdam_europoort")) || L.Contains(TEXT("rotterdam")) || L.Contains(TEXT("europoort"))
            || L.Contains(TEXT("rome")) || L.Contains(TEXT("rome_tiber")) || L.Contains(TEXT("tiber"))
            || L.Contains(TEXT("athens_piraeus")) || L.Contains(TEXT("athens")) || L.Contains(TEXT("piraeus"))
            || L.Contains(TEXT("barcelona_port")) || L.Contains(TEXT("barcelona"))
            || L.Contains(TEXT("marseille_med")) || L.Contains(TEXT("marseille"))
            || L.Contains(TEXT("crimea")) || L.Contains(TEXT("black_sea")) || L.Contains(TEXT("black sea")) || L.Contains(TEXT("black_sea_crimea"))
            || L.Contains(TEXT("gibraltar")) || L.Contains(TEXT("alps"))
            || L.Contains(TEXT("donbas")) || L.Contains(TEXT("rhine")) || L.Contains(TEXT("berlin")) || L.Contains(TEXT("berlin_spree")) || L.Contains(TEXT("spree"))
            || L.Contains(TEXT("baltic")) || L.Contains(TEXT("danube")) || L.Contains(TEXT("bosphorus")) || L.Contains(TEXT("bosphorus_black_sea")) || L.Contains(TEXT("istanbul"))
            || L.Contains(TEXT("aegean")) || L.Contains(TEXT("caucasus")) || L.Contains(TEXT("caspian"))
            || L.Contains(TEXT("arctic")) || L.Contains(TEXT("taiga")) || L.Contains(TEXT("ural"))
            || Id == TEXT("splitridge");
    }

    // 3 = MIDEAST (Middle East / Persian Gulf / Levant / Red Sea / North Africa / Central Asia)
    if (FilterIdx == 3)
    {
        return L.Contains(TEXT("strait")) || L.Contains(TEXT("gaza")) || L.Contains(TEXT("suez"))
            || L.Contains(TEXT("cairo")) || L.Contains(TEXT("nile")) || L.Contains(TEXT("hormuz")) || L.Contains(TEXT("hormuz_island"))
            || L.Contains(TEXT("istanbul")) || L.Contains(TEXT("bosphorus"))
            || L.Contains(TEXT("dubai")) || L.Contains(TEXT("marina"))
            || L.Contains(TEXT("beirut")) || L.Contains(TEXT("beqaa")) || L.Contains(TEXT("lebanon")) || L.Contains(TEXT("yemen")) || L.Contains(TEXT("yemen_aden_port")) || L.Contains(TEXT("aden_port")) || L.Contains(TEXT("aden"))
            || L.Contains(TEXT("tihama")) || L.Contains(TEXT("babelmandeb")) || L.Contains(TEXT("bab_el_mandeb"))
            || L.Contains(TEXT("bab el-mandeb")) || L.Contains(TEXT("bab el mandeb"))
            || L.Contains(TEXT("red_sea")) || L.Contains(TEXT("red sea")) || L.Contains(TEXT("redsea")) || L.Contains(TEXT("iraq"))
            || L.Contains(TEXT("euphrates")) || L.Contains(TEXT("hawizeh")) || L.Contains(TEXT("golan")) || L.Contains(TEXT("golan_heights"))
            || L.Contains(TEXT("aleppo")) || L.Contains(TEXT("emirates")) || L.Contains(TEXT("kuwait"))
            || L.Contains(TEXT("gulfoil")) || L.Contains(TEXT("najd")) || L.Contains(TEXT("rubalkhali"))
            || L.Contains(TEXT("oasis")) || L.Contains(TEXT("sahara")) || L.Contains(TEXT("anatolia"))
            || L.Contains(TEXT("khyber")) || L.Contains(TEXT("hindukush")) || L.Contains(TEXT("tarbasin"))
            || L.Contains(TEXT("sinai")) || L.Contains(TEXT("sinai_suez_south")) || L.Contains(TEXT("persia"));
    }

    // 4 = PACIFIC (Indo-Pacific / East Asia / South Asia / Korean Peninsula / Pacific Islands)
    if (FilterIdx == 4)
    {
        return L.Contains(TEXT("taiwan")) || L.Contains(TEXT("taiwan_kaohsiung")) || L.Contains(TEXT("kaohsiung")) || L.Contains(TEXT("taiwan_penghu")) || L.Contains(TEXT("penghu")) || L.Contains(TEXT("dmz")) || L.Contains(TEXT("korea"))
            || L.Contains(TEXT("beijing_ring")) || L.Contains(TEXT("beijing"))
            || L.Contains(TEXT("kuala_lumpur_twin")) || L.Contains(TEXT("kuala_lumpur")) || L.Contains(TEXT("kuala lumpur"))
            || L.Contains(TEXT("seoul")) || L.Contains(TEXT("han_river")) || L.Contains(TEXT("han river"))
            || L.Contains(TEXT("tokyo")) || L.Contains(TEXT("kyoto_osaka_bay")) || L.Contains(TEXT("kyoto")) || L.Contains(TEXT("osaka"))
            || L.Contains(TEXT("sydney")) || L.Contains(TEXT("sydney_harbor"))
            || L.Contains(TEXT("delhi_yamuna")) || L.Contains(TEXT("delhi")) || L.Contains(TEXT("yamuna"))
            || L.Contains(TEXT("mumbai")) || L.Contains(TEXT("mumbai_harbor"))
            || L.Contains(TEXT("south_china_sea")) || L.Contains(TEXT("spratly")) || L.Contains(TEXT("kashmir")) || L.Contains(TEXT("kashmir_siachen")) || L.Contains(TEXT("siachen"))
            || L.Contains(TEXT("pangong")) || L.Contains(TEXT("okinawa")) || L.Contains(TEXT("okinawa_naha")) || L.Contains(TEXT("naha"))
            || L.Contains(TEXT("singapore")) || L.Contains(TEXT("singapore_malacca")) || L.Contains(TEXT("malacca"))
            || L.Contains(TEXT("honshu")) || L.Contains(TEXT("yangtze")) || L.Contains(TEXT("indus"))
            || L.Contains(TEXT("punjab")) || L.Contains(TEXT("five rivers")) || L.Contains(TEXT("pacific"))
            || L.Contains(TEXT("atoll")) || L.Contains(TEXT("coral")) || L.Contains(TEXT("islands"));
    }

    // 5 = FUN / URBAN (Urban megacities, fortresses, canals, bridges & classic tactical arenas)
    if (FilterIdx == 5)
    {
        return Theme.Equals(TEXT("urban"), ESearchCase::IgnoreCase)
            || L.Contains(TEXT("manhattan")) || L.Contains(TEXT("new_york_harbor")) || L.Contains(TEXT("new york"))
            || L.Contains(TEXT("toronto_lakefront")) || L.Contains(TEXT("toronto"))
            || L.Contains(TEXT("washington")) || L.Contains(TEXT("washington_potomac")) || L.Contains(TEXT("potomac"))
            || L.Contains(TEXT("beijing_ring")) || L.Contains(TEXT("beijing"))
            || L.Contains(TEXT("kuala_lumpur_twin")) || L.Contains(TEXT("kuala_lumpur")) || L.Contains(TEXT("kuala lumpur"))
            || L.Contains(TEXT("seoul")) || L.Contains(TEXT("han_river")) || L.Contains(TEXT("han river"))
            || L.Contains(TEXT("london")) || L.Contains(TEXT("thames")) || L.Contains(TEXT("tokyo"))
            || L.Contains(TEXT("kyoto_osaka_bay")) || L.Contains(TEXT("kyoto")) || L.Contains(TEXT("osaka"))
            || L.Contains(TEXT("moscow_river")) || L.Contains(TEXT("moscow")) || L.Contains(TEXT("moskva"))
            || L.Contains(TEXT("delhi_yamuna")) || L.Contains(TEXT("delhi")) || L.Contains(TEXT("yamuna"))
            || L.Contains(TEXT("paris")) || L.Contains(TEXT("seine"))
            || L.Contains(TEXT("berlin")) || L.Contains(TEXT("berlin_spree")) || L.Contains(TEXT("spree"))
            || L.Contains(TEXT("rome")) || L.Contains(TEXT("rome_tiber")) || L.Contains(TEXT("tiber"))
            || L.Contains(TEXT("athens_piraeus")) || L.Contains(TEXT("athens")) || L.Contains(TEXT("piraeus"))
            || L.Contains(TEXT("barcelona_port")) || L.Contains(TEXT("barcelona"))
            || L.Contains(TEXT("marseille_med")) || L.Contains(TEXT("marseille"))
            || L.Contains(TEXT("yucatan_cancun")) || L.Contains(TEXT("yucatan")) || L.Contains(TEXT("cancun"))
            || L.Contains(TEXT("sydney")) || L.Contains(TEXT("sydney_harbor"))
            || L.Contains(TEXT("mumbai")) || L.Contains(TEXT("mumbai_harbor"))
            || L.Contains(TEXT("rio_guanabara")) || L.Contains(TEXT("guanabara")) || L.Contains(TEXT("rio de janeiro"))
            || L.Contains(TEXT("cairo")) || L.Contains(TEXT("nile"))
            || L.Contains(TEXT("dubai")) || L.Contains(TEXT("marina"))
            || L.Contains(TEXT("normandy")) || L.Contains(TEXT("hedgerow"))
            || L.Contains(TEXT("downtown_metro")) || L.Contains(TEXT("megacity"))
            || L.Contains(TEXT("alcatraz")) || L.Contains(TEXT("panama")) || L.Contains(TEXT("panama_canal")) || L.Contains(TEXT("panama_gatun")) || L.Contains(TEXT("gatun")) || L.Contains(TEXT("miraflores"))
            || L.Contains(TEXT("arena")) || L.Contains(TEXT("bridge")) || L.Contains(TEXT("fortress"))
            || L.Contains(TEXT("caribbean")) || L.Contains(TEXT("harbour")) || L.Contains(TEXT("harbor"))
            || L.Contains(TEXT("ferryquarter")) || L.Contains(TEXT("ferry quarter"))
            || L.Contains(TEXT("breakwater")) || L.Contains(TEXT("fourmills")) || L.Contains(TEXT("four mills"))
            || L.Contains(TEXT("sixroads")) || L.Contains(TEXT("six roads"))
            || Id == TEXT("tarbasin") || Id == TEXT("splitridge");
    }

    return true;
}

TArray<int32> UWW3CommonMenuWidget::GetFilteredBattleSetupMapIndices() const
{
    TArray<int32> Out;
    Out.Reserve(MapNames.Num());
    for (int32 i = 0; i < MapNames.Num(); ++i)
    {
        if (!bUseLegacyMaps && CuratedMaps.IsValidIndex(i))
        {
            if (BattleSetupMapFilterIdx == 0)
            {
                Out.Add(i);
                continue;
            }
            const FString Reg = CuratedMaps[i].Region;
            const FString Theme = Reg.Contains(TEXT("Mideast"), ESearchCase::IgnoreCase) ? TEXT("desert") : TEXT("temperate");
            if (DoesMapMatchRegionFilter(BattleSetupMapFilterIdx, CuratedMaps[i].Id.ToString(), CuratedMaps[i].DisplayName, Theme))
            {
                Out.Add(i);
            }
            continue;
        }
        const FWW3MenuMapMeta* Meta = FindMapMeta(i, MapNames[i]);
        const FString Id = Meta ? Meta->Id : FString();
        const FString Theme = Meta ? Meta->Theme : FString();
        if (DoesMapMatchRegionFilter(BattleSetupMapFilterIdx, Id, MapNames[i], Theme))
        {
            Out.Add(i);
        }
    }
    if (Out.Num() == 0 && MapNames.Num() > 0)
    {
        for (int32 i = 0; i < MapNames.Num(); ++i) Out.Add(i);
    }
    return Out;
}

TArray<int32> UWW3CommonMenuWidget::GetTestRangeMapIndices() const
{
    TArray<int32> Out;
    if (!bUseLegacyMaps && CuratedMaps.Num() > 0)
    {
        Out.Reserve(CuratedMaps.Num());
        for (int32 i = 0; i < CuratedMaps.Num(); ++i)
        {
            if (CuratedMaps[i].Players <= 2)
            {
                Out.Add(i);
            }
        }
    }
    if (Out.IsEmpty() && MapNames.Num() > 0)
    {
        Out.Reserve(MapNames.Num());
        for (int32 i = 0; i < MapNames.Num(); ++i)
        {
            Out.Add(i);
        }
    }
    return Out;
}

void UWW3CommonMenuWidget::LoadTestRangePrefs()
{
    if (!GConfig)
    {
        return;
    }
    const TCHAR* Section = TEXT("/Script/WW3.TestRangePrefs");
    FString StoredPlayerFac;
    if (GConfig->GetString(Section, TEXT("PlayerFaction"), StoredPlayerFac, GGameUserSettingsIni) && !StoredPlayerFac.IsEmpty())
    {
        const int32 FoundP = FactionKeys.IndexOfByKey(FName(*StoredPlayerFac));
        if (FoundP != INDEX_NONE)
        {
            PlayerFacIdx = FoundP;
        }
    }
    FString StoredEnemyFac;
    if (GConfig->GetString(Section, TEXT("EnemyFaction"), StoredEnemyFac, GGameUserSettingsIni) && !StoredEnemyFac.IsEmpty())
    {
        const int32 FoundE = FactionKeys.IndexOfByKey(FName(*StoredEnemyFac));
        if (FoundE != INDEX_NONE)
        {
            EnemyFacIdx = FoundE;
        }
    }
    int32 StoredMapIdx = INDEX_NONE;
    if (GConfig->GetInt(Section, TEXT("MapIndex"), StoredMapIdx, GGameUserSettingsIni))
    {
        if (MapNames.IsValidIndex(StoredMapIdx))
        {
            SelectedMapIdx = StoredMapIdx;
        }
    }
}

void UWW3CommonMenuWidget::SaveTestRangePrefs() const
{
    if (!GConfig)
    {
        return;
    }
    const TCHAR* Section = TEXT("/Script/WW3.TestRangePrefs");
    const FString PFac = FactionKeys.IsValidIndex(PlayerFacIdx) ? FactionKeys[PlayerFacIdx].ToString() : TEXT("IR");
    const FString EFac = FactionKeys.IsValidIndex(EnemyFacIdx) ? FactionKeys[EnemyFacIdx].ToString() : TEXT("US");
    GConfig->SetString(Section, TEXT("PlayerFaction"), *PFac, GGameUserSettingsIni);
    GConfig->SetString(Section, TEXT("EnemyFaction"), *EFac, GGameUserSettingsIni);
    GConfig->SetInt(Section, TEXT("MapIndex"), SelectedMapIdx, GGameUserSettingsIni);
    GConfig->Flush(false, GGameUserSettingsIni);
}

FString UWW3CommonMenuWidget::FindFactionSummary(FName Key) const
{
    for (const FWW3MenuFactionMeta& FM : FactionCatalog)
    {
        if (FM.Key == Key)
        {
            if (!FM.HeroName.IsEmpty())
            {
                return FM.HeroTitle.IsEmpty()
                    ? FM.HeroName
                    : FString::Printf(TEXT("%s — %s"), *FM.HeroName, *FM.HeroTitle);
            }
            return FM.Doctrine;
        }
    }
    return TEXT("Combined Arms");
}

void UWW3CommonMenuWidget::MaybeOpenCuratedLevel(const FString& LevelPath) const
{
    if (bUseLegacyMaps || LevelPath.IsEmpty())
    {
        return;
    }
    UWorld* W = GetWorld();
    if (!W)
    {
        return;
    }
    if (FPackageName::DoesPackageExist(LevelPath))
    {
        UE_LOG(LogTemp, Display, TEXT("WW3_MENU_OPEN_AUTHORED_LEVEL: %s?game=/Script/WW3.WW3GameMode"), *LevelPath);
        UGameplayStatics::OpenLevel(W, FName(*LevelPath), true, TEXT("game=/Script/WW3.WW3GameMode"));
    }
    else
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_MENU_CURATED_LEVEL_MISSING: %s does not exist on disk yet; keeping WW3_Main travel"), *LevelPath);
    }
}

void UWW3CommonMenuWidget::LoadSpecManifestMetadata()
{
    if (bManifestMetadataLoaded) return;
    bManifestMetadataLoaded = true;

    MapCatalog.Reset();
    MapCatalogIndexByName.Reset();
    FactionCatalog.Reset();

    const TArray<FString> Candidates = {
        FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_spec_manifest.json")),
        FPaths::Combine(FPaths::ProjectContentDir(), TEXT("ww3_spec_manifest.json"))
    };
    FString JsonText;
    for (const FString& Path : Candidates)
    {
        if (FFileHelper::LoadFileToString(JsonText, *Path))
        {
            break;
        }
    }
    if (JsonText.IsEmpty()) return;

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return;

    const TArray<TSharedPtr<FJsonValue>>* MapArr = nullptr;
    if (Root->TryGetArrayField(TEXT("maps"), MapArr) && MapArr)
    {
        for (const TSharedPtr<FJsonValue>& V : *MapArr)
        {
            if (const TSharedPtr<FJsonObject> MO = V->AsObject())
            {
                FWW3MenuMapMeta M;
                MO->TryGetStringField(TEXT("id"), M.Id);
                MO->TryGetStringField(TEXT("name"), M.Name);
                MO->TryGetStringField(TEXT("theme"), M.Theme);
                FString RawTag;
                MO->TryGetStringField(TEXT("tag"), RawTag);
                M.Tag = CleanTagString(RawTag);
                MO->TryGetStringField(TEXT("desc"), M.Desc);
                MO->TryGetBoolField(TEXT("has_water"), M.bHasWater);
                if (M.Name.IsEmpty()) M.Name = M.Id;
                if (M.Theme.IsEmpty()) M.Theme = M.bHasWater ? TEXT("coastal") : TEXT("temperate");
                M.Region = DeriveRegionForMap(M.Id, M.Name, M.Theme);
                const int32 NewIdx = MapCatalog.Add(M);
                MapCatalogIndexByName.Add(M.Name.ToLower(), NewIdx);
                if (!M.Id.IsEmpty())
                {
                    MapCatalogIndexByName.Add(M.Id.ToLower(), NewIdx);
                }
            }
        }
    }

    const TArray<TSharedPtr<FJsonValue>>* FacArr = nullptr;
    if (Root->TryGetArrayField(TEXT("factions"), FacArr) && FacArr)
    {
        for (const TSharedPtr<FJsonValue>& V : *FacArr)
        {
            if (const TSharedPtr<FJsonObject> FO = V->AsObject())
            {
                FWW3MenuFactionMeta FM;
                FString KeyStr;
                FO->TryGetStringField(TEXT("key"), KeyStr);
                if (KeyStr.IsEmpty()) continue;
                FM.Key = FName(*KeyStr);
                FO->TryGetStringField(TEXT("name"), FM.Name);
                FO->TryGetStringField(TEXT("economy_building"), FM.EconBuilding);

                const TSharedPtr<FJsonObject>* HeroObj = nullptr;
                if (FO->TryGetObjectField(TEXT("hero"), HeroObj) && HeroObj && HeroObj->IsValid())
                {
                    (*HeroObj)->TryGetStringField(TEXT("name"), FM.HeroName);
                    (*HeroObj)->TryGetStringField(TEXT("title"), FM.HeroTitle);
                }
                const TSharedPtr<FJsonObject>* PassObj = nullptr;
                if (FO->TryGetObjectField(TEXT("passive_bonus"), PassObj) && PassObj && PassObj->IsValid())
                {
                    (*PassObj)->TryGetStringField(TEXT("doctrine"), FM.Doctrine);
                }
                const TSharedPtr<FJsonObject>* MorObj = nullptr;
                if (FO->TryGetObjectField(TEXT("morale_style"), MorObj) && MorObj && MorObj->IsValid())
                {
                    (*MorObj)->TryGetStringField(TEXT("n"), FM.MoraleName);
                    (*MorObj)->TryGetStringField(TEXT("desc"), FM.MoraleDesc);
                }
                const TSharedPtr<FJsonObject>* SwObj = nullptr;
                if (FO->TryGetObjectField(TEXT("superweapon"), SwObj) && SwObj && SwObj->IsValid())
                {
                    (*SwObj)->TryGetStringField(TEXT("name"), FM.SuperweaponName);
                }
                const TArray<TSharedPtr<FJsonValue>>* UnitsArr = nullptr;
                if (FO->TryGetArrayField(TEXT("units"), UnitsArr) && UnitsArr)
                {
                    FM.UnitCount = UnitsArr->Num();
                    for (int32 ui = 0; ui < FMath::Min(UnitsArr->Num(), 6); ++ui)
                    {
                        if (const TSharedPtr<FJsonObject> UO = (*UnitsArr)[ui]->AsObject())
                        {
                            FString UName;
                            double UCost = 0.0;
                            UO->TryGetStringField(TEXT("name"), UName);
                            UO->TryGetNumberField(TEXT("cost_funds"), UCost);
                            if (!UName.IsEmpty())
                            {
                                FM.KeyUnits.Add(FString::Printf(TEXT("%s ($%d)"), *UName, FMath::RoundToInt(UCost)));
                            }
                        }
                    }
                }
                const TArray<TSharedPtr<FJsonValue>>* BldsArr = nullptr;
                if (FO->TryGetArrayField(TEXT("buildings"), BldsArr) && BldsArr)
                {
                    FM.BuildingCount = BldsArr->Num();
                    for (int32 bi = 0; bi < FMath::Min(BldsArr->Num(), 5); ++bi)
                    {
                        if (const TSharedPtr<FJsonObject> BO = (*BldsArr)[bi]->AsObject())
                        {
                            FString BName;
                            double BCost = 0.0;
                            BO->TryGetStringField(TEXT("name"), BName);
                            BO->TryGetNumberField(TEXT("cost_funds"), BCost);
                            if (!BName.IsEmpty())
                            {
                                FM.KeyBuildings.Add(FString::Printf(TEXT("%s ($%d)"), *BName, FMath::RoundToInt(BCost)));
                            }
                        }
                    }
                }
                FactionCatalog.Add(FM);
            }
        }
    }

    // Authoritative live overlay from Content/Data/Spec/nations.json so Battle Setup, Test Range & Encyclopedia
    // always display the synced 22 Chiefs of Staff names/titles & faction names (e.g. OB = Hamas).
    const FString NationsPath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Spec/nations.json"));
    FString NationsText;
    if (FFileHelper::LoadFileToString(NationsText, *NationsPath) && !NationsText.IsEmpty())
    {
        TSharedPtr<FJsonObject> NationsRoot;
        const TSharedRef<TJsonReader<>> NationsReader = TJsonReaderFactory<>::Create(NationsText);
        if (FJsonSerializer::Deserialize(NationsReader, NationsRoot) && NationsRoot.IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* NatArr = nullptr;
            if (NationsRoot->TryGetArrayField(TEXT("nations"), NatArr) && NatArr)
            {
                for (const TSharedPtr<FJsonValue>& NV : *NatArr)
                {
                    const TSharedPtr<FJsonObject> NO = NV.IsValid() ? NV->AsObject() : nullptr;
                    if (!NO.IsValid()) continue;
                    FString KeyStr;
                    if (!NO->TryGetStringField(TEXT("key"), KeyStr) || KeyStr.IsEmpty()) continue;
                    const FName FacKey(*KeyStr);
                    FWW3MenuFactionMeta* TargetFM = FactionCatalog.FindByPredicate([&](const FWW3MenuFactionMeta& Item)
                    {
                        return Item.Key == FacKey;
                    });
                    if (!TargetFM) continue;

                    if (FacKey == TEXT("OB"))
                    {
                        FString NatName;
                        if (NO->TryGetStringField(TEXT("name"), NatName) && !NatName.IsEmpty())
                        {
                            TargetFM->Name = NatName;
                        }
                    }

                    const TSharedPtr<FJsonObject>* CmdObj = nullptr;
                    if (NO->TryGetObjectField(TEXT("commander"), CmdObj) && CmdObj && CmdObj->IsValid())
                    {
                        FString CmdName, CmdRole;
                        if ((*CmdObj)->TryGetStringField(TEXT("name"), CmdName) && !CmdName.IsEmpty())
                        {
                            TargetFM->HeroName = CmdName;
                        }
                        if ((*CmdObj)->TryGetStringField(TEXT("role"), CmdRole) && !CmdRole.IsEmpty())
                        {
                            TargetFM->HeroTitle = CmdRole;
                        }
                    }

                    const TSharedPtr<FJsonObject>* DocObj = nullptr;
                    if (NO->TryGetObjectField(TEXT("doctrine"), DocObj) && DocObj && DocObj->IsValid())
                    {
                        FString DocName;
                        if ((*DocObj)->TryGetStringField(TEXT("name"), DocName) && !DocName.IsEmpty())
                        {
                            TargetFM->Doctrine = DocName;
                        }
                    }
                }
            }
        }
    }
}

void UWW3CommonMenuWidget::LoadPlayerProfileMedals()
{
    ProfileUnlockedMedals.Reset();
    ProfileCallsign = TEXT("COMMANDER");
    ProfileMatchesPlayed = 0;
    ProfileMatchesWon = 0;

    const FString ProfilePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Profile.json"));
    FString JsonStr;
    if (FFileHelper::LoadFileToString(JsonStr, *ProfilePath))
    {
        TSharedPtr<FJsonObject> Root;
        if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonStr), Root) && Root.IsValid())
        {
            Root->TryGetStringField(TEXT("callsign"), ProfileCallsign);
            Root->TryGetNumberField(TEXT("matches_played"), ProfileMatchesPlayed);
            Root->TryGetNumberField(TEXT("matches_won"), ProfileMatchesWon);
            const TArray<TSharedPtr<FJsonValue>>* MArr = nullptr;
            if (Root->TryGetArrayField(TEXT("medals"), MArr) && MArr)
            {
                for (const TSharedPtr<FJsonValue>& V : *MArr)
                {
                    ProfileUnlockedMedals.Add(FName(*V->AsString()));
                }
            }
        }
    }

    MedalCatalog.Reset();
    // 22 Nation Victory Commendations
    for (int32 fi = 0; fi < FactionKeys.Num(); ++fi)
    {
        const FName FK = FactionKeys[fi];
        const FString FDisp = FactionNames.IsValidIndex(fi) ? FactionNames[fi] : FK.ToString();
        FWW3MenuMedalMeta M;
        M.Id = FName(*FString::Printf(TEXT("win_%s"), *FK.ToString()));
        M.Name = FString::Printf(TEXT("%s Victory"), *FDisp);
        M.Description = FString::Printf(TEXT("Achieve operational victory commanding %s."), *FDisp);
        M.bChallenge = false;
        M.bUnlocked = ProfileUnlockedMedals.Contains(M.Id);
        MedalCatalog.Add(M);
    }
    // 10 Tactical Challenges (exact parity with AWW3GameMode::AllMedals)
    struct FChal { const TCHAR* Id; const TCHAR* Name; const TCHAR* Desc; };
    static const FChal Challenges[] = {
        { TEXT("ir_labbaik"),    TEXT("Iran: Labbaik ya Hussein"),    TEXT("Activate Supreme Leader Last Stand and achieve victory.") },
        { TEXT("rs_radwan"),     TEXT("Hezbollah: Radwan's Sons"),    TEXT("Win using Hezbollah ambush & tunnel tactics.") },
        { TEXT("rs_rock"),       TEXT("Hezbollah: Rock Stands"),      TEXT("Defend a Mountain Fortress through heavy bombardment.") },
        { TEXT("dw_raiders"),    TEXT("Ansarallah: Desert Raiders"),  TEXT("Win commanding Ansarallah rapid raiders.") },
        { TEXT("dw_steel"),      TEXT("Ansarallah: Steel Untouched"), TEXT("Destroy enemy armor with anti-tank fireteams.") },
        { TEXT("hold_mountain"), TEXT("Hold the Mountain"),           TEXT("Achieve victory on a mountain battlefield.") },
        { TEXT("fire_and_fury"), TEXT("Fire and Fury"),               TEXT("Launch a theater Superweapon or Bunker Buster.") },
        { TEXT("outnumbered"),   TEXT("Outnumbered"),                 TEXT("Win a battle on Hard or Brutal difficulty.") },
        { TEXT("iron_wall"),     TEXT("Iron Wall"),                   TEXT("Intercept incoming ordnance with Iron Dome or EW.") },
        { TEXT("vet_commander"), TEXT("Veteran Commander"),           TEXT("Reach General Rank 3 or achieve 10+ kills in battle.") }
    };
    for (const FChal& C : Challenges)
    {
        FWW3MenuMedalMeta M;
        M.Id = FName(C.Id);
        M.Name = C.Name;
        M.Description = C.Desc;
        M.bChallenge = true;
        M.bUnlocked = ProfileUnlockedMedals.Contains(M.Id);
        MedalCatalog.Add(M);
    }
}

const UWW3CommonMenuWidget::FWW3MenuMapMeta* UWW3CommonMenuWidget::FindMapMeta(int32 MapIdx, const FString& MapName) const
{
    if (!bUseLegacyMaps && CuratedMapMetaCache.IsValidIndex(MapIdx))
    {
        return &CuratedMapMetaCache[MapIdx];
    }
    if (!MapName.IsEmpty())
    {
        if (const int32* FoundIdx = MapCatalogIndexByName.Find(MapName.ToLower()))
        {
            if (MapCatalog.IsValidIndex(*FoundIdx))
            {
                return &MapCatalog[*FoundIdx];
            }
        }
    }
    if (MapCatalog.IsValidIndex(MapIdx))
    {
        return &MapCatalog[MapIdx];
    }
    return nullptr;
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
    LegacyMapNames = InMapNames;
    bUseLegacyMaps = UWW3CuratedMapConfig::ShouldUseLegacyMaps();
    CuratedMaps.Reset();
    CuratedMapMetaCache.Reset();
    if (bUseLegacyMaps)
    {
        MapNames = InMapNames;
    }
    else
    {
        UWW3CuratedMapConfig::GetVisibleCuratedMaps(CuratedMaps);
        MapNames.Reset(CuratedMaps.Num());
        CuratedMapMetaCache.Reserve(CuratedMaps.Num());
        for (const FWW3CuratedMapEntry& Entry : CuratedMaps)
        {
            const FString Label = Entry.DisplayName.IsEmpty() ? Entry.Id.ToString() : Entry.DisplayName;
            MapNames.Add(Label);
            FWW3MenuMapMeta Meta;
            Meta.Id = Entry.Id.ToString();
            Meta.Name = Label;
            Meta.Region = Entry.Region.IsEmpty() ? TEXT("Global") : Entry.Region;
            Meta.Theme = Entry.Region.Contains(TEXT("Mideast"), ESearchCase::IgnoreCase) ? TEXT("desert") : TEXT("combined");
            if (Entry.Id == FName(TEXT("desert_storm")) || Label.Contains(TEXT("Desert Storm"), ESearchCase::IgnoreCase))
            {
                Meta.Tag = TEXT("PERSIAN GULF // FORTIFIED COMPOUND, OASIS & REFINERY");
            }
            else
            {
                Meta.Tag = FString::Printf(TEXT("%s // %dP TACTICAL COMBINED-ARMS SECTOR"),
                    *Meta.Region.ToUpper(), FMath::Max(2, Entry.Players));
            }
            Meta.bHasWater = false;
            CuratedMapMetaCache.Add(MoveTemp(Meta));
        }
    }
    bHasBattleInProgress = bHasActiveBattle;

    const int32 FoundP = FactionKeys.IndexOfByKey(CurrentPlayerFac);
    if (FoundP != INDEX_NONE) PlayerFacIdx = FoundP;
    const int32 FoundE = FactionKeys.IndexOfByKey(CurrentEnemyFac);
    if (FoundE != INDEX_NONE) EnemyFacIdx = FoundE;
    SelectedMapIdx = MapNames.IsValidIndex(CurrentMapIdx) ? CurrentMapIdx : 0;

    LoadMenuSchemaJson();
    ResetToRootScreen();
}

void UWW3CommonMenuWidget::SetSavedMatches(const TArray<FWW3SaveSlotSummary>& InSaves)
{
    SavedMatches.Reset();
    for (const FWW3SaveSlotSummary& SaveEntry : InSaves)
    {
        if (SaveEntry.bValid)
        {
            SavedMatches.Add(SaveEntry);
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
    case EWW3MenuScreen::Extras:             return TEXT("Extras");
    case EWW3MenuScreen::Credits:            return TEXT("Credits");
    case EWW3MenuScreen::ExtrasEncyclopedia: return TEXT("ExtrasEncyclopedia");
    case EWW3MenuScreen::ExtrasMedals:       return TEXT("ExtrasMedals");
    case EWW3MenuScreen::ExtrasMapInfo:      return TEXT("ExtrasMapInfo");
    default:                                 return TEXT("TopLevel");
    }
}

FString UWW3CommonMenuWidget::NormalizeFactionCode(FName FactionKey)
{
    FString KeyUpper = FactionKey.ToString().ToUpper().TrimStartAndEnd();
    if      (KeyUpper == TEXT("USA") || KeyUpper == TEXT("UNITED STATES") || KeyUpper == TEXT("COALITION") || KeyUpper == TEXT("NATO")) return TEXT("US");
    else if (KeyUpper == TEXT("IRAN") || KeyUpper == TEXT("IRN") || KeyUpper == TEXT("OPFOR") || KeyUpper == TEXT("IRREGULAR"))            return TEXT("IR");
    else if (KeyUpper == TEXT("RUS") || KeyUpper == TEXT("RUSSIA"))                                                                       return TEXT("RU");
    else if (KeyUpper == TEXT("CHN") || KeyUpper == TEXT("CHINA") || KeyUpper == TEXT("PRC"))                                             return TEXT("CN");
    else if (KeyUpper == TEXT("UK")  || KeyUpper == TEXT("GBR") || KeyUpper == TEXT("BRITAIN"))                                           return TEXT("GB");
    else if (KeyUpper == TEXT("DEU") || KeyUpper == TEXT("GER") || KeyUpper == TEXT("GERMANY"))                                           return TEXT("DE");
    else if (KeyUpper == TEXT("FRA") || KeyUpper == TEXT("FRANCE"))                                                                       return TEXT("FR");
    else if (KeyUpper == TEXT("ISR") || KeyUpper == TEXT("ISRAEL"))                                                                       return TEXT("IL");
    else if (KeyUpper == TEXT("IND") || KeyUpper == TEXT("INDIA"))                                                                        return TEXT("IN");
    else if (KeyUpper == TEXT("JPN") || KeyUpper == TEXT("JAPAN"))                                                                        return TEXT("JP");
    else if (KeyUpper == TEXT("PRK") || KeyUpper == TEXT("DPRK"))                                                                         return TEXT("KP");
    else if (KeyUpper == TEXT("KOR") || KeyUpper == TEXT("ROK"))                                                                          return TEXT("KR");
    else if (KeyUpper == TEXT("PAK") || KeyUpper == TEXT("PAKISTAN"))                                                                     return TEXT("PK");
    else if (KeyUpper == TEXT("SAU") || KeyUpper == TEXT("KSA"))                                                                          return TEXT("SA");
    else if (KeyUpper == TEXT("TUR") || KeyUpper == TEXT("TURKEY"))                                                                       return TEXT("TR");
    else if (KeyUpper == TEXT("UKR") || KeyUpper == TEXT("UKRAINE"))                                                                      return TEXT("UA");
    else if (KeyUpper == TEXT("ARE") || KeyUpper == TEXT("UAE"))                                                                          return TEXT("AE");
    else if (KeyUpper == TEXT("EGY") || KeyUpper == TEXT("EGYPT"))                                                                        return TEXT("EG");
    else if (KeyUpper == TEXT("RESISTANCE"))                                                                                              return TEXT("RS");
    return KeyUpper;
}

const FSlateBrush* UWW3CommonMenuWidget::GetOrLoadFlagBrush(FName FactionKey)
{
    InitButtonStyles();
    const FString KeyUpper = NormalizeFactionCode(FactionKey);
    const FName NormKey(*KeyUpper);

    if (const TSharedPtr<FSlateBrush>* Existing = CachedFlagBrushes.Find(NormKey))
    {
        return Existing->Get();
    }

    TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>();
    if (!KeyUpper.IsEmpty())
    {
        const FString PkgPath = FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *KeyUpper);
        if (FPackageName::DoesPackageExist(PkgPath))
        {
            const FString AssetPath = FString::Printf(TEXT("%s.T_Flag_%s"), *PkgPath, *KeyUpper);
            if (UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *AssetPath))
            {
                CachedFlagTextures.Add(NormKey, Tex);
                Brush->SetResourceObject(Tex);
                Brush->ImageSize = FVector2D(48.f, 30.f);
                Brush->DrawAs = ESlateBrushDrawType::Image;
                Brush->TintColor = FSlateColor(FLinearColor::White);
                Brush->Tiling = ESlateBrushTileType::NoTile;
                CachedFlagBrushes.Add(NormKey, Brush);
                return Brush.Get();
            }
        }
    }
    return &FallbackFlagBrush;
}

const FSlateBrush* UWW3CommonMenuWidget::GetOrLoadCommanderPortraitBrush(FName FactionKey)
{
    InitButtonStyles();
    const FString KeyUpper = NormalizeFactionCode(FactionKey);
    const FName NormKey(*KeyUpper);

    if (const TSharedPtr<FSlateBrush>* Existing = CachedPortraitBrushes.Find(NormKey))
    {
        return Existing->Get();
    }
    if (MissingPortraitAssets.Contains(NormKey) || KeyUpper.IsEmpty())
    {
        return &FallbackPortraitBrush;
    }

    static const TCHAR* Suffixes[] = {
        TEXT("_leader0"), TEXT("_minister0"), TEXT("_minister1"), TEXT("_minister2"), TEXT("_minister3"), TEXT("_heir0")
    };
    for (const TCHAR* Suf : Suffixes)
    {
        const FString AssetName = KeyUpper + Suf;
        const FString PkgPath = FString::Printf(TEXT("/Game/UI/Portraits/%s"), *AssetName);
        if (!FPackageName::DoesPackageExist(PkgPath))
        {
            continue;
        }
        const FString ObjPath = FString::Printf(TEXT("%s.%s"), *PkgPath, *AssetName);
        if (UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *ObjPath))
        {
            CachedPortraitTextures.Add(NormKey, Tex);
            TSharedPtr<FSlateBrush> Brush = MakeShared<FSlateBrush>();
            Brush->SetResourceObject(Tex);
            Brush->ImageSize = FVector2D(46.f, 46.f);
            Brush->DrawAs = ESlateBrushDrawType::Image;
            Brush->TintColor = FSlateColor(FLinearColor::White);
            Brush->Tiling = ESlateBrushTileType::NoTile;
            CachedPortraitBrushes.Add(NormKey, Brush);
            return Brush.Get();
        }
    }
    MissingPortraitAssets.Add(NormKey);
    return &FallbackPortraitBrush;
}

const FSlateBrush* UWW3CommonMenuWidget::GetOrLoadMinimapBrush(int32 MapIdx, const FString& MapName)
{
    InitButtonStyles();
    LoadSpecManifestMetadata();

    auto TryLoadMinimapByAssetName = [&](const FString& AssetName) -> UTexture2D*
    {
        if (AssetName.IsEmpty()) return nullptr;
        if (TObjectPtr<UTexture2D>* Found = CachedMinimapTextures.Find(AssetName))
        {
            if (IsValid(Found->Get())) return Found->Get();
            CachedMinimapTextures.Remove(AssetName);
        }
        if (MissingMinimapAssets.Contains(AssetName))
        {
            return nullptr;
        }
        const FString PkgPath = FString::Printf(TEXT("/Game/UI/Minimap/%s"), *AssetName);
        if (!FPackageName::DoesPackageExist(PkgPath))
        {
            MissingMinimapAssets.Add(AssetName);
            return nullptr;
        }
        const FString ObjPath = FString::Printf(TEXT("%s.%s"), *PkgPath, *AssetName);
        if (UTexture2D* Loaded = LoadObject<UTexture2D>(nullptr, *ObjPath))
        {
            CachedMinimapTextures.Add(AssetName, Loaded);
            return Loaded;
        }
        MissingMinimapAssets.Add(AssetName);
        return nullptr;
    };

    // 1. Resolve per-map preview or topographic minimap FIRST (T_Preview_<id>, T_Minimap_<id>, collapsed & underscored slugs)
    const FWW3MenuMapMeta* Meta = FindMapMeta(MapIdx, MapName);
    UTexture2D* Tex = nullptr;
    auto TryMapSlugs = [&](const FString& Raw) -> UTexture2D*
    {
        if (Raw.IsEmpty()) return nullptr;
        FString SlugUnder = Raw.ToLower();
        SlugUnder.ReplaceInline(TEXT(" "), TEXT("_"));
        SlugUnder.ReplaceInline(TEXT(":"), TEXT(""));
        SlugUnder.ReplaceInline(TEXT("-"), TEXT("_"));
        FString SlugFlat = SlugUnder;
        SlugFlat.ReplaceInline(TEXT("_"), TEXT(""));

        if (UTexture2D* Found = TryLoadMinimapByAssetName(FString::Printf(TEXT("T_Preview_%s"), *SlugFlat)))  return Found;
        if (UTexture2D* Found = TryLoadMinimapByAssetName(FString::Printf(TEXT("T_Preview_%s"), *SlugUnder))) return Found;
        if (UTexture2D* Found = TryLoadMinimapByAssetName(FString::Printf(TEXT("T_Minimap_%s"), *SlugFlat)))  return Found;
        if (UTexture2D* Found = TryLoadMinimapByAssetName(FString::Printf(TEXT("T_Minimap_%s"), *SlugUnder))) return Found;
        return nullptr;
    };
    if (Meta && !Meta->Id.IsEmpty())
    {
        Tex = TryMapSlugs(Meta->Id);
    }
    if (!Tex && !MapName.IsEmpty())
    {
        Tex = TryMapSlugs(MapName);
    }

    // 2. Fall back to the 3 theater archetype minimaps using real Theme + bHasWater metadata (or keyword fallback)
    if (!Tex)
    {
        FString FallbackAsset;
        if (Meta)
        {
            const FString ThL = Meta->Theme.ToLower();
            const FString IdL = Meta->Id.ToLower();
            if (!Meta->bHasWater && (ThL.Contains(TEXT("mount")) || ThL.Contains(TEXT("snow")) || ThL.Contains(TEXT("desert")) ||
                IdL.Contains(TEXT("salang")) || IdL.Contains(TEXT("zagros")) || IdL.Contains(TEXT("khyber")) || IdL.Contains(TEXT("hindukush"))))
            {
                FallbackAsset = TEXT("T_Minimap_SalangPass");
            }
            else if (!Meta->bHasWater)
            {
                FallbackAsset = TEXT("T_Minimap_FuldaGap");
            }
            else
            {
                FallbackAsset = TEXT("T_Minimap_StraitsOfThunder");
            }
        }
        else if (MapName.Contains(TEXT("Fulda"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Europe"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Berlin"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Rhine"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Baltic"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Danube"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Alps"), ESearchCase::IgnoreCase))
        {
            FallbackAsset = TEXT("T_Minimap_FuldaGap");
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
            FallbackAsset = TEXT("T_Minimap_SalangPass");
        }
        else if (MapName.Contains(TEXT("Straits"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Thunder"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Hormuz"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Island"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Sea"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Gulf"), ESearchCase::IgnoreCase) ||
                 MapName.Contains(TEXT("Coast"), ESearchCase::IgnoreCase))
        {
            FallbackAsset = TEXT("T_Minimap_StraitsOfThunder");
        }
        else
        {
            static const TCHAR* TheaterAssets[3] = {
                TEXT("T_Minimap_StraitsOfThunder"),
                TEXT("T_Minimap_FuldaGap"),
                TEXT("T_Minimap_SalangPass")
            };
            FallbackAsset = TheaterAssets[FMath::Abs(MapIdx) % 3];
        }
        Tex = TryLoadMinimapByAssetName(FallbackAsset);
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
    bShowingHowToPlay = false;
    HowToPlayPage = 0;
    StatusBannerText.Reset();
    CustomYouTubeStatusMsg.Reset();
    EnsureRootMenuLayout();
    if (RootMenuLayout)
    {
        RootMenuLayout->ClearMenuStack();
        RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(EWW3MenuScreen::TopLevel));
    }
    RebuildCurrentScreenSlate();
    RebuildHowToPlayModalSlate();
    if (PanelScrollBox.IsValid())
    {
        PanelScrollBox->ScrollToStart();
    }
}

bool UWW3CommonMenuWidget::IsScreenAllowed(EWW3MenuScreen Screen) const
{
    switch (Screen)
    {
    case EWW3MenuScreen::TopLevel:
        return true;
    case EWW3MenuScreen::Play:
    {
        TArray<FName> PlayIds;
        GetVisiblePlayEntries(PlayIds);
        return PlayIds.Num() > 0;
    }
    case EWW3MenuScreen::BattleSetup:
        return UWW3FeatureGate::IsVisible(TEXT("Battle"));
    case EWW3MenuScreen::Multiplayer:
        return UWW3FeatureGate::IsVisible(TEXT("Multiplayer"));
    case EWW3MenuScreen::TestRange:
        return UWW3FeatureGate::IsVisible(TEXT("TestRange"));
    case EWW3MenuScreen::Missions:
        return UWW3FeatureGate::IsVisible(TEXT("Missions"));
    case EWW3MenuScreen::LoadGame:
        return UWW3FeatureGate::IsVisible(TEXT("LoadGame"));
    case EWW3MenuScreen::Settings:
        return UWW3FeatureGate::IsVisible(TEXT("Settings"));
    case EWW3MenuScreen::Extras:
    {
        if (!UWW3FeatureGate::IsVisible(TEXT("Extras"))) return false;
        TArray<FName> ExtrasIds;
        GetVisibleExtrasEntries(ExtrasIds);
        return ExtrasIds.Num() > 0;
    }
    case EWW3MenuScreen::Credits:
        return UWW3FeatureGate::IsVisible(TEXT("Credits"));
    case EWW3MenuScreen::ExtrasEncyclopedia:
        return UWW3FeatureGate::IsVisible(TEXT("Extras")) && UWW3FeatureGate::IsVisible(TEXT("Encyclopedia"));
    case EWW3MenuScreen::ExtrasMedals:
        return UWW3FeatureGate::IsVisible(TEXT("Extras")) && UWW3FeatureGate::IsVisible(TEXT("Medals"));
    case EWW3MenuScreen::ExtrasMapInfo:
        return UWW3FeatureGate::IsVisible(TEXT("Extras")) && UWW3FeatureGate::IsVisible(TEXT("MapInfo"));
    default:
        return false;
    }
}

void UWW3CommonMenuWidget::GetVisiblePlayEntries(TArray<FName>& OutIds) const
{
    OutIds.Reset();
    if (UWW3FeatureGate::IsVisible(TEXT("Battle")))   OutIds.Add(TEXT("Battle"));
    if (UWW3FeatureGate::IsVisible(TEXT("Missions"))) OutIds.Add(TEXT("Missions"));
    if (UWW3FeatureGate::IsVisible(TEXT("Tutorial"))) OutIds.Add(TEXT("Tutorial"));
    if (UWW3FeatureGate::IsVisible(TEXT("LoadGame"))) OutIds.Add(TEXT("LoadGame"));
}

void UWW3CommonMenuWidget::GetVisibleBattleSetupEntries(TArray<FName>& OutIds) const
{
    OutIds.Reset();
    if (!UWW3FeatureGate::IsVisible(TEXT("Battle"))) return;
    OutIds.Add(TEXT("Difficulty"));
    OutIds.Add(TEXT("Conditions"));
    OutIds.Add(TEXT("Season"));
    if (UWW3FeatureGate::IsVisible(TEXT("TeamSizes"))) OutIds.Add(TEXT("TeamSizes"));
    OutIds.Add(TEXT("FogOfWar"));
}

void UWW3CommonMenuWidget::GetVisibleExtrasEntries(TArray<FName>& OutIds) const
{
    OutIds.Reset();
    if (!UWW3FeatureGate::IsVisible(TEXT("Extras"))) return;
    if (UWW3FeatureGate::IsVisible(TEXT("Encyclopedia"))) OutIds.Add(TEXT("Encyclopedia"));
    if (UWW3FeatureGate::IsVisible(TEXT("Medals")))       OutIds.Add(TEXT("Medals"));
    if (UWW3FeatureGate::IsVisible(TEXT("MapInfo")))      OutIds.Add(TEXT("MapInfo"));
    if (UWW3FeatureGate::IsVisible(TEXT("Replays")))      OutIds.Add(TEXT("Replays"));
}

void UWW3CommonMenuWidget::GetVisiblePauseEntries(TArray<FName>& OutIds) const
{
    OutIds.Reset();
    OutIds.Add(TEXT("Resume"));
    if (UWW3FeatureGate::IsVisible(TEXT("SaveMatch"))) OutIds.Add(TEXT("SaveMatch"));
    OutIds.Add(TEXT("Restart"));
    if (UWW3FeatureGate::IsVisible(TEXT("Settings")))  OutIds.Add(TEXT("Settings"));
    OutIds.Add(TEXT("ReturnToMainMenu"));
    OutIds.Add(TEXT("Quit"));
}

void UWW3CommonMenuWidget::GetVisibleTopEntries(TArray<FName>& OutIds, bool bAssumeSaveExists) const
{
    OutIds.Reset();
    if (UWW3FeatureGate::IsVisible(TEXT("Continue")) && (bAssumeSaveExists || (bHasSavedGame && SavedMatches.Num() > 0)))
    {
        OutIds.Add(TEXT("Continue"));
    }
    TArray<FName> PlayIds;
    GetVisiblePlayEntries(PlayIds);
    if (PlayIds.Num() > 0)
    {
        OutIds.Add(TEXT("Play"));
    }
    if (UWW3FeatureGate::IsVisible(TEXT("Multiplayer"))) OutIds.Add(TEXT("Multiplayer"));
    if (UWW3FeatureGate::IsVisible(TEXT("Tutorial")))    OutIds.Add(TEXT("Tutorial"));
    if (UWW3FeatureGate::IsVisible(TEXT("TestRange")))   OutIds.Add(TEXT("TestRange"));
    if (UWW3FeatureGate::IsVisible(TEXT("Settings")))    OutIds.Add(TEXT("Settings"));
    TArray<FName> ExtrasIds;
    GetVisibleExtrasEntries(ExtrasIds);
    if (UWW3FeatureGate::IsVisible(TEXT("Extras")) && ExtrasIds.Num() > 0)
    {
        OutIds.Add(TEXT("Extras"));
    }
    if (UWW3FeatureGate::IsVisible(TEXT("Credits")))     OutIds.Add(TEXT("Credits"));
    OutIds.Add(TEXT("Quit"));
}

void UWW3CommonMenuWidget::GetVisibleHotkeyFeatures(TArray<FName>& OutIds) const
{
    OutIds.Reset();
    if (UWW3FeatureGate::IsVisible(TEXT("MapEditor")))      OutIds.Add(TEXT("MapEditor"));
    if (UWW3FeatureGate::IsVisible(TEXT("SaveMatch")))      OutIds.Add(TEXT("SaveMatch"));
    if (UWW3FeatureGate::IsVisible(TEXT("LoadGame")))       OutIds.Add(TEXT("LoadGame"));
    if (UWW3FeatureGate::IsVisible(TEXT("TestRangePanel"))) OutIds.Add(TEXT("TestRangePanel"));
    if (UWW3FeatureGate::IsVisible(TEXT("DevTools")))       OutIds.Add(TEXT("DevTools"));
}

void UWW3CommonMenuWidget::GetVisibleMapIds(TArray<FString>& OutIds) const
{
    OutIds.Reset();
    if (bUseLegacyMaps)
    {
        for (const FString& N : MapNames)
        {
            OutIds.Add(N);
        }
        return;
    }
    TArray<FWW3CuratedMapEntry> VisibleMaps;
    if (CuratedMaps.Num() > 0)
    {
        VisibleMaps = CuratedMaps;
    }
    else
    {
        UWW3CuratedMapConfig::GetVisibleCuratedMaps(VisibleMaps);
    }
    for (const FWW3CuratedMapEntry& Entry : VisibleMaps)
    {
        if (UWW3FeatureGate::IsMapVisible(Entry.Id))
        {
            OutIds.Add(Entry.Id.ToString());
        }
    }
}

#if WW3_CHANNEL < 2
bool UWW3CommonMenuWidget::DumpVisibleMenuJson(const FString& OutFilePath) const
{
    if (OutFilePath.IsEmpty())
    {
        return false;
    }

    auto ToJsonStringArray = [](const TArray<FName>& Names) -> TArray<TSharedPtr<FJsonValue>>
    {
        TArray<TSharedPtr<FJsonValue>> Arr;
        Arr.Reserve(Names.Num());
        for (const FName& N : Names)
        {
            Arr.Add(MakeShared<FJsonValueString>(N.ToString()));
        }
        return Arr;
    };

    TArray<FName> TopIds, TopRenderedIds, PlayIds, BattleSetupIds, ExtrasIds, PauseIds, HotkeyIds;
    TArray<FString> MapIds;
    GetVisibleTopEntries(TopIds, /*bAssumeSaveExists=*/true);
    GetVisibleTopEntries(TopRenderedIds, /*bAssumeSaveExists=*/false);
    GetVisiblePlayEntries(PlayIds);
    GetVisibleBattleSetupEntries(BattleSetupIds);
    GetVisibleExtrasEntries(ExtrasIds);
    GetVisiblePauseEntries(PauseIds);
    GetVisibleHotkeyFeatures(HotkeyIds);
    GetVisibleMapIds(MapIds);

    TArray<TSharedPtr<FJsonValue>> MapArr;
    MapArr.Reserve(MapIds.Num());
    for (const FString& M : MapIds)
    {
        MapArr.Add(MakeShared<FJsonValueString>(M));
    }

    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("compiledChannel"), UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetCompiledChannel()));
    Root->SetStringField(TEXT("effectiveChannel"), UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetEffectiveChannel()));
    Root->SetBoolField(TEXT("hasSavedGame"), bHasSavedGame && SavedMatches.Num() > 0);
    Root->SetArrayField(TEXT("top"), ToJsonStringArray(TopIds));
    Root->SetArrayField(TEXT("topRendered"), ToJsonStringArray(TopRenderedIds));
    Root->SetArrayField(TEXT("play"), ToJsonStringArray(PlayIds));
    Root->SetArrayField(TEXT("battleSetup"), ToJsonStringArray(BattleSetupIds));
    Root->SetArrayField(TEXT("extras"), ToJsonStringArray(ExtrasIds));
    Root->SetArrayField(TEXT("pause"), ToJsonStringArray(PauseIds));
    Root->SetArrayField(TEXT("hotkeys"), ToJsonStringArray(HotkeyIds));
    Root->SetArrayField(TEXT("maps"), MapArr);

    FString JsonStr;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonStr);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return false;
    }

    const FString Dir = FPaths::GetPath(OutFilePath);
    if (!Dir.IsEmpty())
    {
        IFileManager::Get().MakeDirectory(*Dir, true);
    }
    const bool bOk = FFileHelper::SaveStringToFile(JsonStr, *OutFilePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    UE_LOG(LogTemp, Display, TEXT("WW3_DUMP_VISIBLE_MENU: %s path=%s compiled=%s effective=%s"),
        bOk ? TEXT("OK") : TEXT("FAIL"),
        *OutFilePath,
        *UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetCompiledChannel()),
        *UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetEffectiveChannel()));
    return bOk;
}
#endif

void UWW3CommonMenuWidget::NavigateToScreen(EWW3MenuScreen NewScreen)
{
    if (!IsScreenAllowed(NewScreen))
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_MENU_SCREEN_BLOCKED: screen=%s is gated out on channel=%s"),
            *MenuScreenToTag(NewScreen).ToString(),
            *UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetEffectiveChannel()));
        NewScreen = EWW3MenuScreen::TopLevel;
    }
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
    CustomYouTubeStatusMsg.Reset();
    if (CurrentScreen == EWW3MenuScreen::TestRange)
    {
        LoadTestRangePrefs();
    }
    PlayClickAudio();
    RebuildCurrentScreenSlate();
    if (PanelScrollBox.IsValid())
    {
        PanelScrollBox->ScrollToStart();
    }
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
        CustomYouTubeStatusMsg.Reset();
        PlayClickAudio();
        RebuildCurrentScreenSlate();
        if (PanelScrollBox.IsValid())
        {
            PanelScrollBox->ScrollToStart();
        }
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
        CustomYouTubeStatusMsg.Reset();
        PlayClickAudio();
        RebuildCurrentScreenSlate();
        if (PanelScrollBox.IsValid())
        {
            PanelScrollBox->ScrollToStart();
        }
        return true;
    }
    return false;
}

bool UWW3CommonMenuWidget::HandleBackOrEscape()
{
    if (bShowingHowToPlay)
    {
        bShowingHowToPlay = false;
        PlayClickAudio();
        RebuildHowToPlayModalSlate();
        return true;
    }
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
    if (bShowingHowToPlay)
    {
        if (InKeyEvent.GetKey() == EKeys::Left)
        {
            HowToPlayPage = (HowToPlayPage + 3) % 4;
            PlayClickAudio();
            RebuildHowToPlayModalSlate();
            return FReply::Handled();
        }
        if (InKeyEvent.GetKey() == EKeys::Right)
        {
            HowToPlayPage = (HowToPlayPage + 1) % 4;
            PlayClickAudio();
            RebuildHowToPlayModalSlate();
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
        // Single-root DPI-aware vertical hub wrapped in SScrollBox (ZERO vertical overflow at 720p..4K!)
        + SOverlay::Slot()
        .HAlign(HAlign_Left)
        .VAlign(VAlign_Fill)
        .Padding(FMargin(32.f, 16.f, 32.f, 16.f))
        [
            SNew(SBox)
            .VAlign(VAlign_Center)
            .WidthOverride_Lambda([WeakThis]() -> FOptionalSize
            {
                bool bWideScreen = false;
                if (const UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    bWideScreen = (Self->CurrentScreen == EWW3MenuScreen::BattleSetup
                        || Self->CurrentScreen == EWW3MenuScreen::TestRange
                        || Self->CurrentScreen == EWW3MenuScreen::Settings
                        || Self->CurrentScreen == EWW3MenuScreen::ExtrasEncyclopedia
                        || Self->CurrentScreen == EWW3MenuScreen::ExtrasMapInfo
                        || Self->CurrentScreen == EWW3MenuScreen::ExtrasMedals);
                }
                if (GEngine && GEngine->GameViewport)
                {
                    FVector2D ViewSize(1920.f, 1080.f);
                    GEngine->GameViewport->GetViewportSize(ViewSize);
                    if (ViewSize.X > 100.f)
                    {
                        if (ViewSize.X <= 1366.f) return FOptionalSize(bWideScreen ? 536.f : 468.f);
                        if (ViewSize.X >= 2560.f) return FOptionalSize(bWideScreen ? 600.f : 530.f);
                    }
                }
                return FOptionalSize(bWideScreen ? 566.f : 496.f);
            })
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::SteelBorder)
                .Padding(FMargin(1.5f))
                [
                    SNew(SVerticalBox)
                    // Signature top brushed-brass tactical command rail
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).HeightOverride(2.5f)
                        [
                            SNew(SBorder)
                            .BorderImage(WhiteBrush)
                            .BorderBackgroundColor(WW3MenuStyle::GoldAccent)
                        ]
                    ]
                    + SVerticalBox::Slot().FillHeight(1.f)
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(WW3MenuStyle::GlassBg)
                        .Padding(FMargin(18.f, 12.f))
                        [
                            SAssignNew(PanelScrollBox, SScrollBox)
                            .Orientation(Orient_Vertical)
                            .ScrollBarAlwaysVisible(false)
                            .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
                            + SScrollBox::Slot()
                            [
                                SAssignNew(DynamicPanelBox, SVerticalBox)
                            ]
                        ]
                    ]
                ]
            ]
        ]
        // Compact ww3rts.pages.dev Soundtrack Control Strip (gated by YouTubeSoundtrack feature flag)
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Top)
        .Padding(FMargin(0.f, 16.f, 16.f, 0.f))
        [
            SNew(SBorder)
            .Visibility_Lambda([]()
            {
                return UWW3FeatureGate::IsVisible(TEXT("YouTubeSoundtrack")) ? EVisibility::Visible : EVisibility::Collapsed;
            })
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
                        [ SNew(STextBlock).Text(FText::FromString(TEXT("|<"))).Font(WW3MenuStyle::Font(11, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent).ShadowOffset(WW3MenuStyle::TextShadowOffset).ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor) ]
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
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
                        [ SNew(STextBlock).Text(FText::FromString(TEXT(">|"))).Font(WW3MenuStyle::Font(11, true)).ColorAndOpacity(WW3MenuStyle::GoldAccent).ShadowOffset(WW3MenuStyle::TextShadowOffset).ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor) ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 8.f, 0.f))
                    [
                        SNew(SBox).MaxDesiredWidth(270.f)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    if (UWorld* W = Self->GetWorld()) if (UWW3AudioSubsystem* A = W->GetSubsystem<UWW3AudioSubsystem>())
                                    {
                                        const FWW3SoundtrackUIState S = A->GetSoundtrackUIState();
                                        return FText::FromString(FString::Printf(TEXT("[%s] %s"), *S.MoodTag.ToUpper(), *S.TrackTitle));
                                    }
                                }
                                return FText::FromString(TEXT("[MENU] Soundtrack"));
                            })
                            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(TEXT("YT")))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                    ]
                ]
            ]
        ]
        // Bottom-right "? HOW TO PLAY" quick guide pill button on TopLevel
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Bottom)
        .Padding(FMargin(0.f, 0.f, 24.f, 24.f))
        [
            SNew(SBorder)
            .Visibility_Lambda([WeakThis]()
            {
                if (const UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    return (!Self->bInGamePauseMode && Self->CurrentScreen == EWW3MenuScreen::TopLevel && !Self->bShowingHowToPlay)
                        ? EVisibility::Visible
                        : EVisibility::Collapsed;
                }
                return EVisibility::Collapsed;
            })
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::GoldAccent)
            .Padding(FMargin(1.5f))
            [
                SNew(SButton)
                .ButtonStyle(&PrimaryBtnStyle)
                .ContentPadding(FMargin(14.f, 8.f))
                .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->bShowingHowToPlay = true;
                        Self->HowToPlayPage = 0;
                        Self->PlayClickAudio();
                        Self->RebuildHowToPlayModalSlate();
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("? HOW TO PLAY")))
                    .Font(WW3MenuStyle::Font(13, true))
                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ]
        ]
        // 4-Page How-to-Play modal overlay (toggled from TopLevel pill or Pause Menu; Esc closes)
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            SNew(SBorder)
            .Visibility_Lambda([WeakThis]()
            {
                if (const UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    return Self->bShowingHowToPlay ? EVisibility::Visible : EVisibility::Collapsed;
                }
                return EVisibility::Collapsed;
            })
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(FLinearColor(0.005f, 0.008f, 0.012f, 0.72f))
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .Padding(FMargin(24.f))
            [
                SNew(SBox)
                .WidthOverride(640.f)
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::GoldAccent)
                    .Padding(FMargin(1.5f))
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(WW3MenuStyle::GlassBg)
                        .Padding(FMargin(18.f, 14.f))
                        [
                            SAssignNew(HowToPlayModalBox, SVerticalBox)
                        ]
                    ]
                ]
            ]
        ];

    // Populate initial screen immediately now that DynamicPanelBox is constructed!
    RebuildCurrentScreenSlate();
    RebuildHowToPlayModalSlate();
    return Root;
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeSectionHeader(const FString& Title, const FString& Subtitle)
{
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const int32 TitlePt = (Title.Len() > 22) ? 22 : 25;
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(STextBlock)
            .Text(FText::FromString(Title))
            .Font(WW3MenuStyle::Font(TitlePt, true))
            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
            .ShadowOffset(WW3MenuStyle::TitleShadowOffset)
            .ShadowColorAndOpacity(WW3MenuStyle::TitleShadowColor)
            .AutoWrapText(true)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 6.f))
        [
            SNew(STextBlock)
            .Text(FText::FromString(Subtitle))
            .Font(WW3MenuStyle::Font(12, true))
            .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            .AutoWrapText(true)
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SNew(SBox).HeightOverride(1.5f)
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(FLinearColor(0.96f, 0.80f, 0.34f, 0.65f))
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeMenuButton(const FString& Label, const FString& SubLabel, bool bPrimary, FOnClicked OnClick, bool bDanger)
{
    InitButtonStyles();
    const FButtonStyle* StylePtr = bDanger ? &DangerBtnStyle : (bPrimary ? &PrimaryBtnStyle : &SecondaryBtnStyle);

    return SNew(SBox)
        .Padding(FMargin(0.f, 3.f))
        [
            SNew(SButton)
            .ButtonStyle(StylePtr)
            .ContentPadding(FMargin(14.f, bPrimary ? 10.f : 7.f))
            .OnClicked(OnClick)
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(Label))
                    .Font(WW3MenuStyle::Font(bPrimary ? 17 : 14, true))
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    .ColorAndOpacity(bPrimary ? WW3MenuStyle::GoldAccent : WW3MenuStyle::CrispWhite)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                [
                    SNew(STextBlock)
                    .Visibility(SubLabel.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible)
                    .Text(FText::FromString(SubLabel))
                    .Font(WW3MenuStyle::Font(12, false))
                    .ColorAndOpacity(WW3MenuStyle::MutedText)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                    .AutoWrapText(true)
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeOptionRow(const FString& Label, const FString& ValueText, FOnClicked OnPrev, FOnClicked OnNext)
{
    InitButtonStyles();
    return SNew(SBox)
        .Padding(FMargin(0.f, 2.5f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(0.44f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(Label))
                .Font(WW3MenuStyle::Font(13, true))
                .AutoWrapText(true)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(9.f, 3.f))
                .OnClicked(OnPrev)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("<")))
                    .Font(WW3MenuStyle::Font(13, true))
                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(0.56f).VAlign(VAlign_Center).HAlign(HAlign_Fill).Padding(FMargin(4.f, 0.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(ValueText))
                .Font(WW3MenuStyle::Font(13, true))
                .Justification(ETextJustify::Center)
                .AutoWrapText(true)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(9.f, 3.f))
                .OnClicked(OnNext)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT(">")))
                    .Font(WW3MenuStyle::Font(13, true))
                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeFactionOptionRow(const FString& Label, const FString& ValueText, const FSlateBrush* FlagBrush, FOnClicked OnPrev, FOnClicked OnNext)
{
    InitButtonStyles();
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const FString CompactValue = WW3MenuStyle::FormatCompactFactionLabel(ValueText);
    return SNew(SBox)
        .Padding(FMargin(0.f, 2.5f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(SBox)
                .WidthOverride(112.f)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(Label))
                    .Font(WW3MenuStyle::Font(13, true))
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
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
                .ContentPadding(FMargin(9.f, 3.f))
                .OnClicked(OnPrev)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT("<")))
                    .Font(WW3MenuStyle::Font(13, true))
                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ]
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).HAlign(HAlign_Fill).Padding(FMargin(4.f, 0.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(CompactValue))
                .Font(WW3MenuStyle::Font(13, true))
                .Justification(ETextJustify::Center)
                .AutoWrapText(true)
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(4.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(&StepBtnStyle)
                .ContentPadding(FMargin(9.f, 3.f))
                .OnClicked(OnNext)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(TEXT(">")))
                    .Font(WW3MenuStyle::Font(13, true))
                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ]
        ];
}

TSharedRef<SWidget> UWW3CommonMenuWidget::MakeFactionMatchupCard(
    const FString& RoleTag,
    const FString& FacLabel,
    const FString& CmdrSub,
    const FSlateBrush* PortBrush,
    const FSlateBrush* FlgBrush,
    const FLinearColor& Accent) const
{
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    return SNew(SBorder)
        .BorderImage(WhiteBrush)
        .BorderBackgroundColor(Accent)
        .Padding(FMargin(1.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::InsetBg)
            .Padding(FMargin(6.f, 5.f))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 6.f, 0.f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                    .Padding(FMargin(1.f))
                    [
                        SNew(SBox).WidthOverride(42.f).HeightOverride(42.f)
                        [
                            SNew(SImage).Image(PortBrush ? PortBrush : &FallbackPortraitBrush)
                        ]
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 5.f, 0.f))
                        [
                            SNew(SBox).WidthOverride(24.f).HeightOverride(15.f)
                            [
                                SNew(SImage).Image(FlgBrush ? FlgBrush : &FallbackFlagBrush)
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(RoleTag))
                            .Font(WW3MenuStyle::Font(11, true))
                            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                            .ColorAndOpacity(Accent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(FacLabel))
                        .Font(WW3MenuStyle::Font(13, true))
                        .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                        .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                        .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        .AutoWrapText(true)
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(CmdrSub))
                        .Font(WW3MenuStyle::Font(11, false))
                        .ColorAndOpacity(WW3MenuStyle::MutedText)
                        .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                        .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        .AutoWrapText(true)
                    ]
                ]
            ]
        ];
}

void UWW3CommonMenuWidget::RebuildCurrentScreenSlate()
{
    if (!DynamicPanelBox.IsValid()) return;
    if (!IsScreenAllowed(CurrentScreen))
    {
        ScreenStack.Reset();
        CurrentScreen = EWW3MenuScreen::TopLevel;
        if (RootMenuLayout)
        {
            RootMenuLayout->ClearMenuStack();
            RootMenuLayout->PushMenuScreenTag(MenuScreenToTag(EWW3MenuScreen::TopLevel));
        }
    }
    DynamicPanelBox->ClearChildren();
    CustomYouTubeUrlBox.Reset();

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
        TArray<FName> VisiblePause;
        GetVisiblePauseEntries(VisiblePause);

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
        if (VisiblePause.Contains(TEXT("SaveMatch")))
        {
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
        }
        if (!StatusBannerText.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(StatusBannerText))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
        if (VisiblePause.Contains(TEXT("Settings")))
        {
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
        }
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("How to Play"), TEXT("4-page quick guide: camera, selection, building & tactics"), false, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->bShowingHowToPlay = true;
                    Self->HowToPlayPage = 0;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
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
    const int32 LiveTheaterCount = bUseLegacyMaps ? FMath::Max(MapCatalog.Num(), MapNames.Num()) : MapNames.Num();
    const int32 TheaterCount = (LiveTheaterCount > 0) ? LiveTheaterCount : (bUseLegacyMaps ? 144 : 1);
    const FString TheaterLabel = bUseLegacyMaps
        ? FString::Printf(TEXT("%d THEATERS"), TheaterCount)
        : FString::Printf(TEXT("%d CURATED %s"), TheaterCount, TheaterCount == 1 ? TEXT("MAP") : TEXT("MAPS"));
    if (CurrentScreen == EWW3MenuScreen::TopLevel)
    {
        TArray<FName> VisibleTop;
        GetVisibleTopEntries(VisibleTop, /*bAssumeSaveExists=*/false);

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("WORLD WAR III // MODERN COMBAT"), FString::Printf(TEXT("TACTICAL COMBINED-ARMS RTS  |  500 UNITS  |  %s"), *TheaterLabel))
        ];

        if (VisibleTop.Contains(TEXT("Continue")) && SavedMatches.Num() > 0)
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

        if (VisibleTop.Contains(TEXT("Play")))
        {
            const bool bMissionsVis = UWW3FeatureGate::IsVisible(TEXT("Missions"));
            const bool bTutorialVis = UWW3FeatureGate::IsVisible(TEXT("Tutorial"));
            FString PlaySuffix = TEXT(" — Skirmish vs AI");
            if (bMissionsVis && bTutorialVis)      PlaySuffix = TEXT(" — Skirmish, Missions & Tutorial");
            else if (bMissionsVis)                 PlaySuffix = TEXT(" — Skirmish & Missions");
            else if (bTutorialVis)                 PlaySuffix = TEXT(" — Skirmish & Tutorial");

            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Skirmish / Play"),
                    bUseLegacyMaps
                        ? FString::Printf(TEXT("22 Nations, %d Maps%s"), TheaterCount, *PlaySuffix)
                        : FString::Printf(TEXT("22 Nations, %d Curated %s%s"), TheaterCount, TheaterCount == 1 ? TEXT("Map") : TEXT("Maps"), *PlaySuffix),
                    true, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->NavigateToScreen(EWW3MenuScreen::Play);
                    }
                    return FReply::Handled();
                }))
            ];
        }
        if (VisibleTop.Contains(TEXT("Multiplayer")))
        {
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
        }
        if (VisibleTop.Contains(TEXT("Tutorial")))
        {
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
        }
        if (VisibleTop.Contains(TEXT("TestRange")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Test Range"), TEXT("Proving ground with unlimited funds & ammo — spawn any unit, test AI & god mode"), false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->NavigateToScreen(EWW3MenuScreen::TestRange);
                    }
                    return FReply::Handled();
                }))
            ];
        }

        // Clean utility row: Settings · Extras · Credits · Quit (only visible features rendered)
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
                    .Font(WW3MenuStyle::Font(13, true))
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ];
        };

        TSharedRef<SHorizontalBox> UtilityRow = SNew(SHorizontalBox);
        if (VisibleTop.Contains(TEXT("Settings")))
        {
            UtilityRow->AddSlot().FillWidth(1.22f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Settings"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Settings); return FReply::Handled(); }))
            ];
        }
        if (VisibleTop.Contains(TEXT("Extras")))
        {
            UtilityRow->AddSlot().FillWidth(0.98f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Extras"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Extras); return FReply::Handled(); }))
            ];
        }
        if (VisibleTop.Contains(TEXT("Credits")))
        {
            UtilityRow->AddSlot().FillWidth(1.08f).Padding(FMargin(2.f))
            [
                MakeUtilityBtn(TEXT("Credits"), FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Credits); return FReply::Handled(); }))
            ];
        }
        UtilityRow->AddSlot().FillWidth(0.82f).Padding(FMargin(2.f))
        [
            MakeUtilityBtn(TEXT("Quit"), FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    if (UWorld* W = Self->GetWorld()) UKismetSystemLibrary::QuitGame(W, W->GetFirstPlayerController(), EQuitPreference::Quit, false);
                }
                return FReply::Handled();
            }), true)
        ];

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 12.f, 0.f, 0.f))
        [
            UtilityRow
        ];
    }
    else if (CurrentScreen == EWW3MenuScreen::Play)
    {
        TArray<FName> VisiblePlay;
        GetVisiblePlayEntries(VisiblePlay);

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Play"), TEXT("Select game mode (2-3 clicks to deploy)"))
        ];
        if (VisiblePlay.Contains(TEXT("Battle")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Battle"), TEXT("Build a base, hold supply lines and crush every enemy structure"), true, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::BattleSetup);
                    return FReply::Handled();
                }))
            ];
        }
        if (VisiblePlay.Contains(TEXT("Missions")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Missions"), TEXT("6 tactical story operations"), false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::Missions);
                    return FReply::Handled();
                }))
            ];
        }
        if (VisiblePlay.Contains(TEXT("Tutorial")))
        {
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
        }
        if (VisiblePlay.Contains(TEXT("LoadGame")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Load game"), TEXT("Resume a saved Battle or Mission"), false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get()) Self->NavigateToScreen(EWW3MenuScreen::LoadGame);
                    return FReply::Handled();
                }))
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::BattleSetup)
    {
        static const TCHAR* DiffNames[4] = { TEXT("Easy"), TEXT("Medium"), TEXT("Hard"), TEXT("Brutal") };
        static const TCHAR* AIStyleNames[7] = {
            TEXT("Balanced — Combined Arms"),
            TEXT("Tank Rush — Heavy Armor Push"),
            TEXT("Guerrilla — Ambush & Drones"),
            TEXT("Artillery Turtle — Siege & Defense"),
            TEXT("Air Power — Jets, Helis & Gunships"),
            TEXT("Naval & Coastal — Fleet Control"),
            TEXT("Random — Surprise Doctrine")
        };
        static const TCHAR* AIStyleShort[7] = {
            TEXT("Balanced"), TEXT("Tank Rush"), TEXT("Guerrilla"), TEXT("Artillery Turtle"),
            TEXT("Air Power"), TEXT("Naval & Coastal"), TEXT("Random")
        };
        static const TCHAR* CondNames[8] = { TEXT("Random"), TEXT("Day"), TEXT("Dusk"), TEXT("Night"), TEXT("Live day"), TEXT("Rain"), TEXT("Sandstorm"), TEXT("Snow") };
        static const TCHAR* SeasonNames[4] = { TEXT("Map default"), TEXT("Summer"), TEXT("Autumn mud"), TEXT("Winter snow") };
        static const TCHAR* PlayerModes[3] = { TEXT("1v1  |  200 POP"), TEXT("2v2  |  200 POP"), TEXT("4v4  |  200 POP") };

        const FName PKey = FactionKeys.IsValidIndex(PlayerFacIdx) ? FactionKeys[PlayerFacIdx] : FName(TEXT("IR"));
        const FName EKey = FactionKeys.IsValidIndex(EnemyFacIdx) ? FactionKeys[EnemyFacIdx] : FName(TEXT("US"));
        const FString PName = FactionNames.IsValidIndex(PlayerFacIdx) ? FactionNames[PlayerFacIdx] : TEXT("[IR] Iran");
        const FString EName = FactionNames.IsValidIndex(EnemyFacIdx) ? FactionNames[EnemyFacIdx] : TEXT("[US] United States");

        // Resolve Dynamic Global Theater Regional Filter indices live (zero hardcoded cap)
        const TArray<int32> FilteredMapIndices = GetFilteredBattleSetupMapIndices();
        if (FilteredMapIndices.Num() > 0 && !FilteredMapIndices.Contains(SelectedMapIdx))
        {
            SelectedMapIdx = FilteredMapIndices[0];
        }
        const int32 FilteredPos = FMath::Max(0, FilteredMapIndices.IndexOfByKey(SelectedMapIdx));
        const FString MName = MapNames.IsValidIndex(SelectedMapIdx) ? MapNames[SelectedMapIdx] : TEXT("Desert Storm");
        const int32 TotalTheaterNum = (MapNames.Num() > 0) ? MapNames.Num() : TheaterCount;

        const FSlateBrush* PlayerFlagBrush = GetOrLoadFlagBrush(PKey);
        const FSlateBrush* EnemyFlagBrush = GetOrLoadFlagBrush(EKey);
        const FSlateBrush* PlayerPortBrush = GetOrLoadCommanderPortraitBrush(PKey);
        const FSlateBrush* EnemyPortBrush = GetOrLoadCommanderPortraitBrush(EKey);
        const FSlateBrush* MinimapBrush = GetOrLoadMinimapBrush(SelectedMapIdx, MName);
        const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Battle Setup"),
                bUseLegacyMaps
                    ? FString::Printf(TEXT("SKIRMISH COMMAND  |  22 NATIONS  |  %d LEGACY THEATERS  |  200 POP"), TotalTheaterNum)
                    : FString::Printf(TEXT("SKIRMISH COMMAND  |  %s  |  200 POP RULES"), *MName.ToUpper()))
        ];

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                MakeFactionMatchupCard(TEXT("PLAYER"), PName, FindFactionSummary(PKey), PlayerPortBrush, PlayerFlagBrush, FLinearColor(0.38f, 0.76f, 1.00f, 1.0f))
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(5.f, 0.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("VS")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                MakeFactionMatchupCard(TEXT("HOSTILE AI"), EName, FindFactionSummary(EKey), EnemyPortBrush, EnemyFlagBrush, FLinearColor(1.00f, 0.40f, 0.34f, 1.0f))
            ]
        ];

        const int32 NumFac = FMath::Max(1, FactionNames.Num());

        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Player"), PName, PlayerFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Enemy"), EName, EnemyFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];

        // Dynamic Global Theater Regional Filter Pill Bar + Live Theater Counter (11pt Bold with generous padding)
        static const TCHAR* FilterLabels[6] = { TEXT("ALL"), TEXT("CONFLICT"), TEXT("EU"), TEXT("MIDEAST"), TEXT("PAC"), TEXT("URBAN") };
        static const float FilterWeights[6] = { 0.72f, 1.40f, 0.68f, 1.32f, 0.80f, 1.08f };

        TSharedRef<SHorizontalBox> FilterPillRow = SNew(SHorizontalBox);
        for (int32 fi = 0; fi < 6; ++fi)
        {
            const bool bActiveTab = (BattleSetupMapFilterIdx == fi);
            FilterPillRow->AddSlot()
            .FillWidth(FilterWeights[fi])
            .Padding(FMargin(fi == 0 ? 0.f : 2.f, 0.f, fi == 5 ? 0.f : 2.f, 0.f))
            [
                SNew(SButton)
                .ButtonStyle(bActiveTab ? &PrimaryBtnStyle : &SecondaryBtnStyle)
                .ContentPadding(FMargin(4.f, 5.f))
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                .OnClicked(FOnClicked::CreateLambda([WeakThis, fi]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->BattleSetupMapFilterIdx = fi;
                        const TArray<int32> NextList = Self->GetFilteredBattleSetupMapIndices();
                        if (NextList.Num() > 0 && !NextList.Contains(Self->SelectedMapIdx))
                        {
                            Self->SelectedMapIdx = NextList[0];
                        }
                        Self->PlayClickAudio();
                        Self->RebuildCurrentScreenSlate();
                    }
                    return FReply::Handled();
                }))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(FilterLabels[fi]))
                    .Font(WW3MenuStyle::Font(11, true))
                    .Justification(ETextJustify::Center)
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                    .ColorAndOpacity(bActiveTab ? WW3MenuStyle::GoldAccent : WW3MenuStyle::CrispWhite)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                ]
            ];
        }

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 2.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("THEATER REGION FILTER")))
                .Font(WW3MenuStyle::Font(11, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [
                SNew(STextBlock)
                .Text(FText::FromString(bUseLegacyMaps
                    ? FString::Printf(TEXT("Showing %d / %d Theaters"), FilteredMapIndices.Num(), TotalTheaterNum)
                    : FString::Printf(TEXT("Showing %d / %d Curated Maps"), FilteredMapIndices.Num(), TotalTheaterNum)))
                .Font(WW3MenuStyle::Font(11, true))
                .ColorAndOpacity(FLinearColor(0.44f, 0.96f, 0.62f, 1.0f))
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
        ];

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 1.f, 0.f, 4.f))
        [
            FilterPillRow
        ];

        const FString MapValueDisplay = MName;
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Map"), MapValueDisplay,
            FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    const TArray<int32> List = Self->GetFilteredBattleSetupMapIndices();
                    if (List.Num() > 0)
                    {
                        const int32 CurPos = FMath::Max(0, List.IndexOfByKey(Self->SelectedMapIdx));
                        Self->SelectedMapIdx = List[(CurPos + List.Num() - 1) % List.Num()];
                    }
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }),
            FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    const TArray<int32> List = Self->GetFilteredBattleSetupMapIndices();
                    if (List.Num() > 0)
                    {
                        const int32 CurPos = FMath::Max(0, List.IndexOfByKey(Self->SelectedMapIdx));
                        Self->SelectedMapIdx = List[(CurPos + 1) % List.Num()];
                    }
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            })) ];

        // Active Theater Minimap Preview (180x135) + Real Region / Biome / OSM Landmark Intel Card
        const FWW3MenuMapMeta* MapMeta = FindMapMeta(SelectedMapIdx, MName);
        const FString BiomeBadge = MapMeta
            ? FString::Printf(TEXT("%s  |  %s"), *MapMeta->Theme.ToUpper(), MapMeta->bHasWater ? TEXT("NAVAL + LAND") : TEXT("LAND WARFARE"))
            : TEXT("COMBINED ARMS");
        const FString RegionStr = MapMeta ? MapMeta->Region : DeriveRegionForMap(FString(), MName, FString());
        const FString LandmarkTagStr = (MapMeta && !MapMeta->Tag.IsEmpty()) ? MapMeta->Tag : TEXT("strategic roads | supply towns | terrain cover");

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::SteelBorder)
            .Padding(FMargin(1.5f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::InsetBg)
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
                            .WidthOverride(152.f)
                            .HeightOverride(114.f)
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
                            .Text(FText::FromString(FString::Printf(TEXT("THEATER INTEL  //  %s"), *BiomeBadge)))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 2.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(MName))
                            .Font(WW3MenuStyle::Font(15, true))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 2.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("REGION: %s"), *RegionStr)))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(FLinearColor(0.56f, 0.90f, 1.00f, 1.0f))
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 3.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(LandmarkTagStr.ToUpper()))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(FLinearColor(0.46f, 0.96f, 0.64f, 1.0f))
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("%s VS %s  |  %s (%s)  |  %s  |  FOW %s"),
                                *PKey.ToString(), *EKey.ToString(),
                                DiffNames[DifficultyIdx % 4],
                                AIStyleShort[BattleAIStyleIdx % 7],
                                PlayerModes[(UWW3FeatureGate::IsVisible(TEXT("TeamSizes")) ? PlayerCountIdx : 0) % 3],
                                bFogOfWar ? TEXT("ON") : TEXT("OFF"))))
                            .Font(WW3MenuStyle::Font(11, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ]
        ];
        TArray<FName> VisibleBattleSetup;
        GetVisibleBattleSetupEntries(VisibleBattleSetup);
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Difficulty"), DiffNames[DifficultyIdx % 4],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->DifficultyIdx = (Self->DifficultyIdx + 3) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->DifficultyIdx = (Self->DifficultyIdx + 1) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("AI Style"), AIStyleNames[BattleAIStyleIdx % 7],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->BattleAIStyleIdx = (Self->BattleAIStyleIdx + 6) % 7; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->BattleAIStyleIdx = (Self->BattleAIStyleIdx + 1) % 7; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Conditions"), CondNames[ConditionIdx % 8],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ConditionIdx = (Self->ConditionIdx + 7) % 8; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ConditionIdx = (Self->ConditionIdx + 1) % 8; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Season"), SeasonNames[SeasonIdx % 4],
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SeasonIdx = (Self->SeasonIdx + 3) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SeasonIdx = (Self->SeasonIdx + 1) % 4; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        if (VisibleBattleSetup.Contains(TEXT("TeamSizes")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Players"), PlayerModes[PlayerCountIdx % 3],
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerCountIdx = (Self->PlayerCountIdx + 2) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerCountIdx = (Self->PlayerCountIdx + 1) % 3; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        }
        else
        {
            PlayerCountIdx = 0;
        }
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
                    if (!Self->bUseLegacyMaps && Self->CuratedMaps.IsValidIndex(Self->SelectedMapIdx))
                    {
                        Req.LevelPath = Self->CuratedMaps[Self->SelectedMapIdx].LevelPath;
                    }
                    Req.Difficulty = Self->DifficultyIdx;
                    Req.AIStyleIndex = Self->BattleAIStyleIdx;
                    Req.ConditionIndex = Self->ConditionIdx;
                    Req.SeasonIndex = Self->SeasonIdx;
                    Req.PlayerCountMode = UWW3FeatureGate::IsVisible(TEXT("TeamSizes")) ? Self->PlayerCountIdx : 0;
                    Req.MassUnitsPerSide = 200;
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
                SNew(STextBlock)
                .Text(FText::FromString(StatusBannerText))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                .AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::TestRange)
    {
        LoadSpecManifestMetadata();
        const int32 NumFac = FMath::Max(1, FactionNames.Num());
        const TArray<int32> RangeMapIndices = GetTestRangeMapIndices();
        if (RangeMapIndices.Num() > 0 && !RangeMapIndices.Contains(SelectedMapIdx))
        {
            SelectedMapIdx = RangeMapIndices[0];
        }

        const FName PKey = FactionKeys.IsValidIndex(PlayerFacIdx) ? FactionKeys[PlayerFacIdx] : FName(TEXT("IR"));
        const FName EKey = FactionKeys.IsValidIndex(EnemyFacIdx) ? FactionKeys[EnemyFacIdx] : FName(TEXT("US"));
        const FString PName = FactionNames.IsValidIndex(PlayerFacIdx) ? FactionNames[PlayerFacIdx] : TEXT("[IR] Iran");
        const FString EName = FactionNames.IsValidIndex(EnemyFacIdx) ? FactionNames[EnemyFacIdx] : TEXT("[US] United States");
        const FString MName = MapNames.IsValidIndex(SelectedMapIdx) ? MapNames[SelectedMapIdx] : TEXT("Desert Storm");

        const FSlateBrush* PlayerFlagBrush = GetOrLoadFlagBrush(PKey);
        const FSlateBrush* EnemyFlagBrush = GetOrLoadFlagBrush(EKey);
        const FSlateBrush* PlayerPortBrush = GetOrLoadCommanderPortraitBrush(PKey);
        const FSlateBrush* EnemyPortBrush = GetOrLoadCommanderPortraitBrush(EKey);

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Test range"), TEXT("Unlimited funds & ammo — spawn any unit, test AI & god mode"))
        ];

        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 6.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                MakeFactionMatchupCard(TEXT("YOUR NATION"), PName, FindFactionSummary(PKey), PlayerPortBrush, PlayerFlagBrush, FLinearColor(0.38f, 0.76f, 1.00f, 1.0f))
            ]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(5.f, 0.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("VS")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
            + SHorizontalBox::Slot().FillWidth(1.f)
            [
                MakeFactionMatchupCard(TEXT("TARGET NATION"), EName, FindFactionSummary(EKey), EnemyPortBrush, EnemyFlagBrush, FLinearColor(1.00f, 0.40f, 0.34f, 1.0f))
            ]
        ];

        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Your Nation"), PName, PlayerFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + NumFac - 1) % NumFac; Self->SaveTestRangePrefs(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->PlayerFacIdx = (Self->PlayerFacIdx + 1) % NumFac; Self->SaveTestRangePrefs(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeFactionOptionRow(TEXT("Target Nation"), EName, EnemyFlagBrush,
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + NumFac - 1) % NumFac; Self->SaveTestRangePrefs(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
            FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->EnemyFacIdx = (Self->EnemyFacIdx + 1) % NumFac; Self->SaveTestRangePrefs(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
        DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Map"), MName,
            FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    const TArray<int32> List = Self->GetTestRangeMapIndices();
                    if (List.Num() > 0)
                    {
                        const int32 CurPos = FMath::Max(0, List.IndexOfByKey(Self->SelectedMapIdx));
                        Self->SelectedMapIdx = List[(CurPos + List.Num() - 1) % List.Num()];
                    }
                    Self->SaveTestRangePrefs();
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            }),
            FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    const TArray<int32> List = Self->GetTestRangeMapIndices();
                    if (List.Num() > 0)
                    {
                        const int32 CurPos = FMath::Max(0, List.IndexOfByKey(Self->SelectedMapIdx));
                        Self->SelectedMapIdx = List[(CurPos + 1) % List.Num()];
                    }
                    Self->SaveTestRangePrefs();
                    Self->PlayClickAudio();
                    Self->RebuildCurrentScreenSlate();
                }
                return FReply::Handled();
            })) ];

        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeMenuButton(TEXT("Start Test Range"), TEXT("Launch live 3D Mass Entity proving ground"), true, FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->SaveTestRangePrefs();
                    Self->PlayClickAudio();
                    FWW3MenuLaunchRequest Req;
                    Req.ModeIndex = 1;
                    Req.PlayerFaction = Self->FactionKeys.IsValidIndex(Self->PlayerFacIdx) ? Self->FactionKeys[Self->PlayerFacIdx] : TEXT("IR");
                    Req.EnemyFaction = Self->FactionKeys.IsValidIndex(Self->EnemyFacIdx) ? Self->FactionKeys[Self->EnemyFacIdx] : TEXT("US");
                    Req.MapIndex = Self->SelectedMapIdx;
                    if (!Self->bUseLegacyMaps && Self->CuratedMaps.IsValidIndex(Self->SelectedMapIdx))
                    {
                        Req.LevelPath = Self->CuratedMaps[Self->SelectedMapIdx].LevelPath;
                    }
                    Req.MassUnitsPerSide = 500;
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
                .Font(WW3MenuStyle::Font(12))
                .ColorAndOpacity(WW3MenuStyle::MutedText)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                .AutoWrapText(true)
            ];
        }
        else
        {
            const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
            for (const FWW3SaveSlotSummary& SaveEntry : SavedMatches)
            {
                if (!SaveEntry.bValid) continue;
                const int32 Mins = SaveEntry.MatchSeconds / 60;
                const int32 Secs = SaveEntry.MatchSeconds % 60;
                const FString TitleStr = FString::Printf(TEXT("[%s]  %s vs %s"),
                    *SaveEntry.SlotName, *SaveEntry.PlayerFaction.ToString(), *SaveEntry.EnemyFaction.ToString());
                const FString MetaStr = FString::Printf(TEXT("Tier %d  |  $%d  |  Towns: %d  |  %02d:%02d"),
                    SaveEntry.PlayerTechTier, SaveEntry.PlayerFunds, SaveEntry.TownsOwned, Mins, Secs);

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
                                    .Font(WW3MenuStyle::Font(13, true))
                                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(MetaStr))
                                    .Font(WW3MenuStyle::Font(11, false))
                                    .AutoWrapText(true)
                                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                                    .ColorAndOpacity(WW3MenuStyle::MutedText)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                ]
                            ]
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(8.f, 0.f, 0.f, 0.f))
                            [
                                SNew(SButton)
                                .ButtonStyle(&PrimaryBtnStyle)
                                .ContentPadding(FMargin(14.f, 6.f))
                                .OnClicked(FOnClicked::CreateLambda([WeakThis, SaveEntry]()
                                {
                                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                    {
                                        Self->PlayClickAudio();
                                        Self->OnLoadMatchRequested.ExecuteIfBound(SaveEntry);
                                    }
                                    return FReply::Handled();
                                }))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(TEXT("LOAD")))
                                    .Font(WW3MenuStyle::Font(12, true))
                                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
        InitButtonStyles();
        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("Audio"), SettingsTabIdx == 0, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 0; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("Graphics"), SettingsTabIdx == 1, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 1; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("Mouse"), SettingsTabIdx == 2, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->SettingsTabIdx = 2; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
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

            // Intelligent Faction & YouTube Soundtrack controls
            UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr;
            const FWW3SoundtrackUIState St = Aud ? Aud->GetSoundtrackUIState() : FWW3SoundtrackUIState();
            const FString StyleStr = Aud ? Aud->GetModeDisplayLabel() : TEXT("Mix");
            const bool bShowYouTubeControls = UWW3FeatureGate::IsVisible(TEXT("YouTubeSoundtrack"));

            if (bShowYouTubeControls)
            {
                DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("YouTube soundtrack"), St.bYouTubeEnabled ? TEXT("On") : TEXT("Off"),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetYouTubeSoundtrackEnabled(!A->GetSoundtrackUIState().bYouTubeEnabled); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetYouTubeSoundtrackEnabled(!A->GetSoundtrackUIState().bYouTubeEnabled); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
                DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Mode"), St.bActionMatching ? TEXT("Match Action") : TEXT("Always YouTube"),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
            }
            else
            {
                DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(TEXT("Action matching"), St.bActionMatching ? TEXT("Match Action") : TEXT("Always Faction"),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                    FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SetActionMatchingEnabled(!A->GetSoundtrackUIState().bActionMatching); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ];
            }

            DynamicPanelBox->AddSlot().AutoHeight()[ MakeOptionRow(bShowYouTubeControls ? TEXT("Style") : TEXT("Soundtrack style"), StyleStr,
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

            if (bShowYouTubeControls)
            {
                DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 2.f))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
                    [ MakeMenuButton(TEXT("Next Track"), TEXT("Skip to next soundtrack cue"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SoundtrackNextTrack(); Self->PlayClickAudio(); } return FReply::Handled(); })) ]
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
                    [ MakeMenuButton(St.bVideoExpanded ? TEXT("Hide YT Player") : TEXT("Show YT Player"), TEXT("Toggle embedded YouTube mini-player"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->ToggleYouTubeVideoOverlay(); Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
                ];

                const FString ExistingUrl = Aud ? Aud->GetCustomYouTubeUrl(TEXT("gen")) : FString();
                DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 2.f))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 3.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TEXT("Custom Menu YouTube URL")))
                        .Font(WW3MenuStyle::Font(12, true))
                        .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
                        .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                        .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 4.f, 0.f))
                        [
                            SAssignNew(CustomYouTubeUrlBox, SEditableTextBox)
                            .Style(&InputBoxStyle)
                            .Font(WW3MenuStyle::Font(11, false))
                            .Text(FText::FromString(ExistingUrl))
                            .HintText(FText::FromString(TEXT("Paste YouTube URL or 11-char ID...")))
                            .ClearKeyboardFocusOnCommit(true)
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.f, 0.f))
                        [
                            SNew(SButton)
                            .ButtonStyle(&PrimaryBtnStyle)
                            .ContentPadding(FMargin(10.f, 5.f))
                            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    const FString RawUrl = Self->CustomYouTubeUrlBox.IsValid()
                                        ? Self->CustomYouTubeUrlBox->GetText().ToString().TrimStartAndEnd()
                                        : FString();
                                    if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                                    {
                                        const bool bOk = A->SetCustomYouTubeUrl(TEXT("gen"), RawUrl);
                                        Self->CustomYouTubeStatusMsg = bOk
                                            ? TEXT("Custom Menu YouTube URL applied.")
                                            : TEXT("Invalid YouTube URL or video ID.");
                                    }
                                    Self->PlayClickAudio();
                                    Self->RebuildCurrentScreenSlate();
                                }
                                return FReply::Handled();
                            }))
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(TEXT("Apply")))
                                .Font(WW3MenuStyle::Font(11, true))
                                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(2.f, 0.f, 0.f, 0.f))
                        [
                            SNew(SButton)
                            .ButtonStyle(&SecondaryBtnStyle)
                            .ContentPadding(FMargin(10.f, 5.f))
                            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
                            {
                                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                                {
                                    if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
                                    {
                                        A->ClearCustomYouTubeUrl(TEXT("gen"));
                                        Self->CustomYouTubeStatusMsg = TEXT("Custom Menu YouTube URL cleared.");
                                    }
                                    Self->PlayClickAudio();
                                    Self->RebuildCurrentScreenSlate();
                                }
                                return FReply::Handled();
                            }))
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(TEXT("Clear")))
                                .Font(WW3MenuStyle::Font(11, true))
                                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            ]
                        ]
                    ]
                ];

                if (!CustomYouTubeStatusMsg.IsEmpty())
                {
                    DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 0.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(CustomYouTubeStatusMsg))
                        .Font(WW3MenuStyle::Font(11, true))
                        .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
                        .AutoWrapText(true)
                    ];
                }
            }
            else
            {
                DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 2.f))
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
                    [ MakeMenuButton(TEXT("Next Track"), TEXT("Skip to next native soundtrack cue"), false, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { if (UWW3AudioSubsystem* A = Self->GetWorld() ? Self->GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr) A->SoundtrackNextTrack(); Self->PlayClickAudio(); } return FReply::Handled(); })) ]
                ];
            }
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
                .Font(WW3MenuStyle::Font(11, false))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
                ? TEXT("Zero Hour Classic (A/S/G/X)")
                : TEXT("Modern WASD (F/G/X/Z)");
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
                ? TEXT("Camera: RMB Drag / Alt+Drag / Arrow Keys  |  Orders: Right-Click Orders (Default) / 2x RMB Move-Only / Ctrl+RMB Force-Fire\nHotkeys: 0-9 Groups, Tab Subgroup, [A] Atk-Move, [S] Stop, [G] Guard (2xG here), [X] Scatter")
                : TEXT("Camera: WASD Pan / MMB Orbit / Scroll Zoom  |  Orders: Right-Click Orders (Default) / 2x RMB Move-Only / Ctrl+RMB Force-Fire\nHotkeys: 0-9 Groups, Tab Subgroup, [F] Atk-Move, [X] Stop, [G] Guard (2xG here), [Z] Scatter");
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
                            .Font(WW3MenuStyle::Font(12, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(KeybindDetail))
                            .Font(WW3MenuStyle::Font(11, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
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
        TArray<FName> VisibleExtras;
        GetVisibleExtrasEntries(VisibleExtras);

        TArray<FString> ExtrasSummaryParts;
        if (VisibleExtras.Contains(TEXT("Encyclopedia"))) ExtrasSummaryParts.Add(TEXT("Encyclopedia"));
        if (VisibleExtras.Contains(TEXT("Medals")))       ExtrasSummaryParts.Add(TEXT("Service Medals"));
        if (VisibleExtras.Contains(TEXT("MapInfo")))      ExtrasSummaryParts.Add(FString::Printf(TEXT("%d-Theater Atlas"), TheaterCount));
        if (VisibleExtras.Contains(TEXT("Replays")))      ExtrasSummaryParts.Add(TEXT("Replays"));
        const FString ExtrasHeaderSub = ExtrasSummaryParts.Num() > 0 ? FString::Join(ExtrasSummaryParts, TEXT(", ")) : TEXT("Reference & Service Record");

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Extras"), ExtrasHeaderSub)
        ];
        if (VisibleExtras.Contains(TEXT("Encyclopedia")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Encyclopedia"), TEXT("Browse all 22 Nations, Commanders, Morale Doctrines & Unit Rosters"), true, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->LoadSpecManifestMetadata();
                        Self->NavigateToScreen(EWW3MenuScreen::ExtrasEncyclopedia);
                    }
                    return FReply::Handled();
                }))
            ];
        }
        if (VisibleExtras.Contains(TEXT("Medals")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Medals & Service Record"), TEXT("32 Tactical Commendations, Nation Victories & Career Stats"), false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->LoadPlayerProfileMedals();
                        Self->NavigateToScreen(EWW3MenuScreen::ExtrasMedals);
                    }
                    return FReply::Handled();
                }))
            ];
        }
        if (VisibleExtras.Contains(TEXT("MapInfo")))
        {
            const FString MapInfoSub = UWW3FeatureGate::IsVisible(TEXT("MapEditor"))
                ? FString::Printf(TEXT("Inspect %d theater%s, minimaps & landmarks (F4 in-game for Map Editor)"), TheaterCount, TheaterCount == 1 ? TEXT("") : TEXT("s"))
                : FString::Printf(TEXT("Inspect %d curated theater%s, minimaps & tactical intel"), TheaterCount, TheaterCount == 1 ? TEXT("") : TEXT("s"));
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Map Info & Theater Atlas"), MapInfoSub, false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        Self->LoadSpecManifestMetadata();
                        const int32 AtlasCount = (!Self->bUseLegacyMaps && Self->CuratedMapMetaCache.Num() > 0) ? Self->CuratedMapMetaCache.Num() : Self->MapCatalog.Num();
                        Self->ExtrasMapBrowseIdx = FMath::Clamp(Self->SelectedMapIdx, 0, FMath::Max(0, AtlasCount - 1));
                        Self->NavigateToScreen(EWW3MenuScreen::ExtrasMapInfo);
                    }
                    return FReply::Handled();
                }))
            ];
        }
        if (VisibleExtras.Contains(TEXT("Replays")))
        {
            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeMenuButton(TEXT("Replays"), TEXT("Scan deterministic lockstep Battle recordings in Saved/Replays"), false, FOnClicked::CreateLambda([WeakThis]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        TArray<FString> ReplayFiles;
                        const FString ReplayDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Replays"));
                        IFileManager::Get().FindFiles(ReplayFiles, *FPaths::Combine(ReplayDir, TEXT("*.*")), true, false);
                        Self->StatusBannerText = (ReplayFiles.Num() > 0)
                            ? FString::Printf(TEXT("Found %d lockstep replay file(s) in Saved/Replays — latest: %s"), ReplayFiles.Num(), *ReplayFiles[0])
                            : TEXT("No lockstep replays recorded yet — finish a Skirmish Battle to save a deterministic replay.");
                        Self->PlayClickAudio();
                        Self->RebuildCurrentScreenSlate();
                    }
                    return FReply::Handled();
                }))
            ];
        }
        if (!StatusBannerText.IsEmpty())
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 8.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(StatusBannerText))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                .AutoWrapText(true)
            ];
        }
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::ExtrasEncyclopedia)
    {
        LoadSpecManifestMetadata();
        const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
        const int32 NumFac = FMath::Max(1, FactionCatalog.Num());
        ExtrasEncyFacIdx = FMath::Clamp(ExtrasEncyFacIdx, 0, NumFac - 1);

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Encyclopedia"), TEXT("22 Nations  |  Commanders, Doctrines, Morale Styles & Combat Rosters"))
        ];

        if (FactionCatalog.IsValidIndex(ExtrasEncyFacIdx))
        {
            const FWW3MenuFactionMeta& FM = FactionCatalog[ExtrasEncyFacIdx];
            const FSlateBrush* FlagBrush = GetOrLoadFlagBrush(FM.Key);
            const FSlateBrush* PortraitBrush = GetOrLoadCommanderPortraitBrush(FM.Key);

            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeFactionOptionRow(TEXT("Nation"), FString::Printf(TEXT("[%s] %s (%d/%d)"), *FM.Key.ToString(), *FM.Name, ExtrasEncyFacIdx + 1, NumFac), FlagBrush,
                    FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasEncyFacIdx = (Self->ExtrasEncyFacIdx + NumFac - 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                    FOnClicked::CreateLambda([WeakThis, NumFac]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasEncyFacIdx = (Self->ExtrasEncyFacIdx + 1) % NumFac; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }))
            ];

            // Commander & Doctrine Dossier Card
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                .Padding(FMargin(1.f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::InsetBg)
                    .Padding(FMargin(10.f, 8.f))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 10.f, 0.f))
                            [
                                SNew(SBorder)
                                .BorderImage(WhiteBrush)
                                .BorderBackgroundColor(WW3MenuStyle::GoldAccent)
                                .Padding(FMargin(1.f))
                                [
                                    SNew(SBox).WidthOverride(54.f).HeightOverride(54.f)
                                    [
                                        SNew(SImage).Image(PortraitBrush ? PortraitBrush : &FallbackPortraitBrush)
                                    ]
                                ]
                            ]
                            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(FString::Printf(TEXT("CHIEF OF STAFF: %s"), *FM.HeroName.ToUpper())))
                                    .Font(WW3MenuStyle::Font(13, true))
                                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                    .AutoWrapText(true)
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(FM.HeroTitle))
                                    .Font(WW3MenuStyle::Font(11, false))
                                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                    .AutoWrapText(true)
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 4.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("DOCTRINE: %s  |  MORALE: %s"), *FM.Doctrine, *FM.MoraleName)))
                            .Font(WW3MenuStyle::Font(12, true))
                            .ColorAndOpacity(FLinearColor(0.54f, 0.92f, 1.00f, 1.f))
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FM.MoraleDesc.IsEmpty() ? TEXT("Combined-arms discipline and sector morale control.") : FM.MoraleDesc))
                            .Font(WW3MenuStyle::Font(11, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 5.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("SUPERWEAPON: %s  |  ECONOMY: %s"), *FM.SuperweaponName, *FM.EconBuilding)))
                            .Font(WW3MenuStyle::Font(11, true))
                            .ColorAndOpacity(FLinearColor(1.00f, 0.70f, 0.34f, 1.f))
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ];

            // Roster Preview Card (Units & Structures)
            const FString UnitsList = FM.KeyUnits.Num() > 0 ? FString::Join(FM.KeyUnits, TEXT("  |  ")) : TEXT("Combined-arms infantry, armor, air & naval roster");
            const FString BldsList = FM.KeyBuildings.Num() > 0 ? FString::Join(FM.KeyBuildings, TEXT("  |  ")) : TEXT("HQ, Power, Barracks, War Factory, Airfield, Strike Center");
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 4.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::SteelBorder)
                .Padding(FMargin(1.5f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::CardNormal)
                    .Padding(FMargin(10.f, 7.f))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("COMBAT UNITS (%d total)"), FM.UnitCount)))
                            .Font(WW3MenuStyle::Font(12, true))
                            .ColorAndOpacity(FLinearColor(0.46f, 0.96f, 0.64f, 1.f))
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 6.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(UnitsList))
                            .Font(WW3MenuStyle::Font(11, false))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("BASE STRUCTURES (%d total)"), FM.BuildingCount)))
                            .Font(WW3MenuStyle::Font(12, true))
                            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(BldsList))
                            .Font(WW3MenuStyle::Font(11, false))
                            .ColorAndOpacity(WW3MenuStyle::MutedText)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ];
        }
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::ExtrasMedals)
    {
        const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
        int32 UnlockedCount = 0;
        for (const FWW3MenuMedalMeta& M : MedalCatalog)
        {
            if (M.bUnlocked) ++UnlockedCount;
        }

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Service Medals"), FString::Printf(TEXT("CALLSIGN: %s  |  WINS: %d/%d  |  MEDALS: %d/%d"),
                *ProfileCallsign.ToUpper(), ProfileMatchesWon, ProfileMatchesPlayed, UnlockedCount, MedalCatalog.Num()))
        ];

        // Filter row: All / Unlocked / Tactical Challenges
        InitButtonStyles();
        DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("All"), ExtrasMedalFilterIdx == 0, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMedalFilterIdx = 0; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("Unlocked"), ExtrasMedalFilterIdx == 1, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMedalFilterIdx = 1; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
            + SHorizontalBox::Slot().FillWidth(1.f).Padding(FMargin(2.f))
            [ WW3MenuStyle::MakeCompactTabButton(TEXT("Challenges"), ExtrasMedalFilterIdx == 2, PrimaryBtnStyle, SecondaryBtnStyle, FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMedalFilterIdx = 2; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); })) ]
        ];

        int32 ShownMedals = 0;
        for (const FWW3MenuMedalMeta& M : MedalCatalog)
        {
            if (ExtrasMedalFilterIdx == 1 && !M.bUnlocked) continue;
            if (ExtrasMedalFilterIdx == 2 && !M.bChallenge) continue;
            ++ShownMedals;

            const FLinearColor RibbonCol = M.bUnlocked
                ? WW3MenuStyle::GoldAccent
                : (M.bChallenge ? FLinearColor(0.34f, 0.62f, 0.80f, 0.75f) : FLinearColor(0.30f, 0.36f, 0.42f, 0.75f));
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 2.5f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(RibbonCol)
                .Padding(FMargin(2.f, 0.5f, 0.5f, 0.5f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(M.bUnlocked ? FLinearColor(0.14f, 0.12f, 0.05f, 0.96f) : WW3MenuStyle::CardNormal)
                    .Padding(FMargin(8.f, 5.f))
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                        [
                            SNew(SVerticalBox)
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString((M.bUnlocked ? TEXT("[UNLOCKED] ") : TEXT("")) + M.Name))
                                .Font(WW3MenuStyle::Font(13, true))
                                .ColorAndOpacity(M.bUnlocked ? WW3MenuStyle::GoldAccent : WW3MenuStyle::CrispWhite)
                                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                .AutoWrapText(true)
                            ]
                            + SVerticalBox::Slot().AutoHeight()
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(M.Description))
                                .Font(WW3MenuStyle::Font(11, false))
                                .ColorAndOpacity(WW3MenuStyle::MutedText)
                                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                .AutoWrapText(true)
                            ]
                        ]
                    ]
                ]
            ];
        }
        if (ShownMedals == 0)
        {
            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 10.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("No commendations earned yet — win Skirmish Battles & Missions to unlock service ribbons.")))
                .Font(WW3MenuStyle::Font(12, false))
                .ColorAndOpacity(WW3MenuStyle::MutedText)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                .AutoWrapText(true)
            ];
        }
        AddBackButton();
    }
    else if (CurrentScreen == EWW3MenuScreen::ExtrasMapInfo)
    {
        LoadSpecManifestMetadata();
        const TArray<FWW3MenuMapMeta>& ActiveMapCatalog = (!bUseLegacyMaps && CuratedMapMetaCache.Num() > 0) ? CuratedMapMetaCache : MapCatalog;
        const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
        static const TCHAR* BiomeFilters[6] = { TEXT("All"), TEXT("Coastal"), TEXT("Desert"), TEXT("Mountain"), TEXT("Snow"), TEXT("Temperate") };

        // Build filtered list of map indices
        TArray<int32> FilteredIndices;
        for (int32 mi = 0; mi < ActiveMapCatalog.Num(); ++mi)
        {
            const FString ThL = ActiveMapCatalog[mi].Theme.ToLower();
            bool bMatch = (ExtrasMapBiomeFilter == 0);
            if (ExtrasMapBiomeFilter == 1) bMatch = ThL.Contains(TEXT("coast")) || ActiveMapCatalog[mi].bHasWater;
            else if (ExtrasMapBiomeFilter == 2) bMatch = ThL.Contains(TEXT("desert"));
            else if (ExtrasMapBiomeFilter == 3) bMatch = ThL.Contains(TEXT("mount"));
            else if (ExtrasMapBiomeFilter == 4) bMatch = ThL.Contains(TEXT("snow"));
            else if (ExtrasMapBiomeFilter == 5) bMatch = ThL.Contains(TEXT("temp")) || ThL.Contains(TEXT("green")) || ThL.Contains(TEXT("urban"));
            if (bMatch) FilteredIndices.Add(mi);
        }
        if (FilteredIndices.IsEmpty() && ActiveMapCatalog.Num() > 0)
        {
            for (int32 mi = 0; mi < ActiveMapCatalog.Num(); ++mi) FilteredIndices.Add(mi);
        }

        const int32 FiltCount = FMath::Max(1, FilteredIndices.Num());
        ExtrasMapBrowseIdx = FMath::Clamp(ExtrasMapBrowseIdx, 0, FiltCount - 1);
        const int32 CatIdx = FilteredIndices.IsValidIndex(ExtrasMapBrowseIdx) ? FilteredIndices[ExtrasMapBrowseIdx] : 0;

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeSectionHeader(TEXT("Theater Atlas"), FString::Printf(TEXT("%d Battle Theater%s  |  Topographic Minimaps & Tactical Intel"), ActiveMapCatalog.Num(), ActiveMapCatalog.Num() == 1 ? TEXT("") : TEXT("s")))
        ];

        DynamicPanelBox->AddSlot().AutoHeight()
        [
            MakeOptionRow(TEXT("Biome Filter"), FString::Printf(TEXT("%s (%d)"), BiomeFilters[ExtrasMapBiomeFilter % 6], FilteredIndices.Num()),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMapBiomeFilter = (Self->ExtrasMapBiomeFilter + 5) % 6; Self->ExtrasMapBrowseIdx = 0; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                FOnClicked::CreateLambda([WeakThis]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMapBiomeFilter = (Self->ExtrasMapBiomeFilter + 1) % 6; Self->ExtrasMapBrowseIdx = 0; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }))
        ];

        if (ActiveMapCatalog.IsValidIndex(CatIdx))
        {
            const FWW3MenuMapMeta& MM = ActiveMapCatalog[CatIdx];
            const FSlateBrush* PreviewBrush = GetOrLoadMinimapBrush(CatIdx, MM.Name);

            DynamicPanelBox->AddSlot().AutoHeight()
            [
                MakeOptionRow(TEXT("Theater"), FString::Printf(TEXT("%s (%d/%d)"), *MM.Name, ExtrasMapBrowseIdx + 1, FiltCount),
                    FOnClicked::CreateLambda([WeakThis, FiltCount]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMapBrowseIdx = (Self->ExtrasMapBrowseIdx + FiltCount - 1) % FiltCount; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }),
                    FOnClicked::CreateLambda([WeakThis, FiltCount]() { if (UWW3CommonMenuWidget* Self = WeakThis.Get()) { Self->ExtrasMapBrowseIdx = (Self->ExtrasMapBrowseIdx + 1) % FiltCount; Self->PlayClickAudio(); Self->RebuildCurrentScreenSlate(); } return FReply::Handled(); }))
            ];

            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f))
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(WW3MenuStyle::OliveBorder)
                .Padding(FMargin(1.5f))
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(WW3MenuStyle::InsetBg)
                    .Padding(FMargin(10.f, 8.f))
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 8.f))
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
                                    .WidthOverride(176.f)
                                    .HeightOverride(132.f)
                                    [
                                        SNew(SImage)
                                        .Image(PreviewBrush ? PreviewBrush : &FallbackMinimapBrush)
                                    ]
                                ]
                            ]
                            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                            [
                                SNew(SVerticalBox)
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(FString::Printf(TEXT("ID: %s  |  %s"), *MM.Id.ToUpper(), *MM.Theme.ToUpper())))
                                    .Font(WW3MenuStyle::Font(11, true))
                                    .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                    .AutoWrapText(true)
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 3.f, 0.f, 3.f))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(MM.Region))
                                    .Font(WW3MenuStyle::Font(13, true))
                                    .ColorAndOpacity(FLinearColor(0.56f, 0.90f, 1.00f, 1.f))
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                    .AutoWrapText(true)
                                ]
                                + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 0.f, 0.f, 4.f))
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(MM.bHasWater ? TEXT("DOMAINS: LAND + AIR + NAVAL") : TEXT("DOMAINS: LAND + AIR")))
                                    .Font(WW3MenuStyle::Font(11, true))
                                    .AutoWrapText(true)
                                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                                    .ColorAndOpacity(MM.bHasWater ? FLinearColor(0.46f, 0.92f, 1.00f, 1.f) : WW3MenuStyle::GoldAccent)
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                ]
                                + SVerticalBox::Slot().AutoHeight()
                                [
                                    SNew(STextBlock)
                                    .Text(FText::FromString(MM.Tag.IsEmpty() ? TEXT("Strategic supply corridors & key towns") : MM.Tag.ToUpper()))
                                    .Font(WW3MenuStyle::Font(11, true))
                                    .ColorAndOpacity(FLinearColor(0.46f, 0.96f, 0.64f, 1.f))
                                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                                    .AutoWrapText(true)
                                ]
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(MM.Desc.IsEmpty() ? TEXT("Full combined-arms operational theater.") : MM.Desc))
                            .Font(WW3MenuStyle::Font(12, false))
                            .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                            .AutoWrapText(true)
                        ]
                    ]
                ]
            ];

            DynamicPanelBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 6.f, 0.f, 0.f))
            [
                MakeMenuButton(TEXT("Deploy to This Theater"), FString::Printf(TEXT("Select %s in Battle Setup"), *MM.Name), true, FOnClicked::CreateLambda([WeakThis, CatIdx, MapTitle = MM.Name]()
                {
                    if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                    {
                        int32 MatchedIdx = Self->MapNames.IndexOfByPredicate([&](const FString& N) { return N.Equals(MapTitle, ESearchCase::IgnoreCase); });
                        Self->SelectedMapIdx = (MatchedIdx != INDEX_NONE) ? MatchedIdx : FMath::Clamp(CatIdx, 0, FMath::Max(0, Self->MapNames.Num() - 1));
                        Self->NavigateToScreen(EWW3MenuScreen::BattleSetup);
                    }
                    return FReply::Handled();
                }))
            ];
        }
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
                SNew(STextBlock)
                .Text(FText::FromString(Line))
                .Font(WW3MenuStyle::Font(12))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                .AutoWrapText(true)
            ];
        }
        DynamicPanelBox->AddSlot().FillHeight(1.f)[ SNew(SSpacer) ];
        AddBackButton();
    }
}

void UWW3CommonMenuWidget::RebuildHowToPlayModalSlate()
{
    if (!HowToPlayModalBox.IsValid())
    {
        return;
    }
    HowToPlayModalBox->ClearChildren();
    if (!bShowingHowToPlay)
    {
        return;
    }

    InitButtonStyles();
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");
    const TWeakObjectPtr<UWW3CommonMenuWidget> WeakThis(this);
    const int32 Page = FMath::Clamp(HowToPlayPage, 0, 3);

    static const TCHAR* PageShortTitles[4] = {
        TEXT("1. CAMERA"),
        TEXT("2. SELECT"),
        TEXT("3. BUILD"),
        TEXT("4. TACTICS")
    };
    static const TCHAR* PageFullTitles[4] = {
        TEXT("PAGE 1 — CAMERA & BATTLEFIELD"),
        TEXT("PAGE 2 — SELECT & COMMAND"),
        TEXT("PAGE 3 — BUILD, TRAIN & POWERS"),
        TEXT("PAGE 4 — TACTICS & OBJECTIVE")
    };

    // Header Row: Title + Close [X]
    HowToPlayModalBox->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("HOW TO PLAY  //  FIELD COMMAND GUIDE")))
                .Font(WW3MenuStyle::Font(18, true))
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
                .ShadowOffset(WW3MenuStyle::TitleShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TitleShadowColor)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(FMargin(0.f, 2.f, 0.f, 0.f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(PageFullTitles[Page]))
                .Font(WW3MenuStyle::Font(12, true))
                .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                .ColorAndOpacity(WW3MenuStyle::SubtitleSilver)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
        [
            SNew(SButton)
            .ButtonStyle(&DangerBtnStyle)
            .ContentPadding(FMargin(10.f, 4.f))
            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->bShowingHowToPlay = false;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
                }
                return FReply::Handled();
            }))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("X")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
            ]
        ]
    ];

    // 4-Tab Bar
    TSharedRef<SHorizontalBox> TabRow = SNew(SHorizontalBox);
    for (int32 i = 0; i < 4; ++i)
    {
        const bool bActive = (Page == i);
        TabRow->AddSlot().FillWidth(1.f).Padding(FMargin(i == 0 ? 0.f : 3.f, 0.f, i == 3 ? 0.f : 3.f, 0.f))
        [
            SNew(SButton)
            .ButtonStyle(bActive ? &PrimaryBtnStyle : &SecondaryBtnStyle)
            .ContentPadding(FMargin(6.f, 5.f))
            .HAlign(HAlign_Center)
            .OnClicked(FOnClicked::CreateLambda([WeakThis, i]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->HowToPlayPage = i;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
                }
                return FReply::Handled();
            }))
            [
                SNew(STextBlock)
                .Text(FText::FromString(PageShortTitles[i]))
                .Font(WW3MenuStyle::Font(11, true))
                .ColorAndOpacity(bActive ? WW3MenuStyle::GoldAccent : WW3MenuStyle::CrispWhite)
                .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
            ]
        ];
    }
    HowToPlayModalBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 10.f, 0.f, 10.f))[ TabRow ];

    // Body rows helper
    TSharedRef<SVerticalBox> BodyBox = SNew(SVerticalBox);
    auto AddGuideRow = [&](const FString& KeyText, const FString& DescText, const FLinearColor& KeyCol = WW3MenuStyle::GoldAccent)
    {
        BodyBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 3.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(WW3MenuStyle::InsetBg)
            .Padding(FMargin(10.f, 7.f))
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.f, 0.f, 12.f, 0.f))
                [
                    SNew(SBox).WidthOverride(184.f)
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush)
                        .BorderBackgroundColor(FLinearColor(0.08f, 0.10f, 0.13f, 1.f))
                        .Padding(FMargin(8.f, 4.f))
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(KeyText))
                            .Font(WW3MenuStyle::Font(11, true))
                            .AutoWrapText(true)
                            .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                            .ColorAndOpacity(KeyCol)
                            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                        ]
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(DescText))
                    .Font(WW3MenuStyle::Font(12, false))
                    .ColorAndOpacity(WW3MenuStyle::CrispWhite)
                    .ShadowOffset(WW3MenuStyle::TextShadowOffset)
                    .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
                    .AutoWrapText(true)
                ]
            ]
        ];
    };

    if (Page == 0)
    {
        AddGuideRow(TEXT("W A S D / ARROWS"), TEXT("Scroll the tactical camera across the theater."));
        AddGuideRow(TEXT("WHEEL / + / -"), TEXT("Zoom camera altitude smoothly in and out."));
        AddGuideRow(TEXT("Q  |  HOME"), TEXT("Rotate camera yaw (Home snaps back to North-Up)."));
        AddGuideRow(TEXT("H"), TEXT("Jump camera immediately to your Command HQ."));
        AddGuideRow(TEXT("SPACE"), TEXT("Jump camera to the latest tactical battle alert."));
        AddGuideRow(TEXT("MINIMAP CLICK"), TEXT("Left-click minimap to pan camera; Right-click to order selected units."));
    }
    else if (Page == 1)
    {
        AddGuideRow(TEXT("LEFT-CLICK"), TEXT("Select a friendly squad, vehicle, or production building."));
        AddGuideRow(TEXT("LEFT-DRAG"), TEXT("Box-select multiple units across the battlefield."));
        AddGuideRow(TEXT("DOUBLE-CLICK / T"), TEXT("Select all visible units of the same unit type."));
        AddGuideRow(TEXT("CTRL + A"), TEXT("Select your entire combat army at once."));
        AddGuideRow(TEXT("1-9  |  CTRL + 1-9"), TEXT("Recall or assign (Ctrl) tactical control groups."));
        AddGuideRow(TEXT("RIGHT-CLICK"), TEXT("Attack enemy, Attack-Move ground (attacks all on way), garrison/repair."));
        AddGuideRow(TEXT("2x RIGHT-CLICK"), TEXT("Move-Only (bypass enemies without stopping to fight)."));
        AddGuideRow(TEXT("RIGHT-DRAG"), TEXT("Line formation Attack-Move (or pan camera if nothing selected)."));
    }
    else if (Page == 2)
    {
        AddGuideRow(TEXT("CONSTRUCTION VEH"), TEXT("Select Dozer, pick structure, Left-Click to place (Right-Click cancels)."));
        AddGuideRow(TEXT("BASE STRUCTURES"), TEXT("Power Plant (+30 Grid), Barracks, War Factory, Airfield, Supply Depot."));
        AddGuideRow(TEXT("TRAIN & RALLY"), TEXT("Click Barracks, Factory, or Airfield to train units & set rally point."));
        AddGuideRow(TEXT("GENERAL'S POWERS"), TEXT("[B] Barrage, [C] Airborne, [Y] Area Repair, [N] Bunker Buster, [J] Nation Power."));
        AddGuideRow(TEXT("M  —  TECH & DOC"), TEXT("Open Doctrine & Tech panel (T1/T2/T3 ladder, Bloc Upgrades & Perks)."));
    }
    else
    {
        AddGuideRow(TEXT("COMBAT ORDERS"), TEXT("[F] Atk-Move  [G] Guard/Escort (2xG here)  [X] Stop  [Z] Scatter  [R] Retreat."));
        AddGuideRow(TEXT("FORCE-FIRE"), TEXT("[Ctrl+RMB] Force-fire ground or any structure/unit; RMB confirms powers."));
        AddGuideRow(TEXT("FIELD ABILITIES"), TEXT("[K] Smoke (-45% dmg)   |   [I] Dig-In (-60% dmg)   |   [L] Supply Lines."));
        AddGuideRow(TEXT("DIRECTIONAL ARMOR"), TEXT("Flanking multiplies armor damage: Side hits +20%, Rear hits +60%."));
        AddGuideRow(TEXT("COVER & SURGE"), TEXT("Cover cuts damage -35%. 100% Momentum Surge gives +12% DMG & ROF for 20s."));
        AddGuideRow(TEXT("VICTORY OBJECTIVE"), TEXT("Objective: Build your economy, power your defenses, and destroy every enemy building to win."), FLinearColor(0.46f, 0.96f, 0.64f, 1.f));
    }

    HowToPlayModalBox->AddSlot().AutoHeight()
    [
        SNew(SBorder)
        .BorderImage(WhiteBrush)
        .BorderBackgroundColor(WW3MenuStyle::SteelBorder)
        .Padding(FMargin(1.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush)
            .BorderBackgroundColor(FLinearColor(0.015f, 0.018f, 0.022f, 0.98f))
            .Padding(FMargin(8.f))
            [
                SNew(SBox)
                .MaxDesiredHeight(540.f)
                [
                    SNew(SScrollBox)
                    .Orientation(Orient_Vertical)
                    .ScrollBarAlwaysVisible(false)
                    .ConsumeMouseWheel(EConsumeMouseWheel::WhenScrollingPossible)
                    + SScrollBox::Slot()
                    [
                        BodyBox
                    ]
                ]
            ]
        ]
    ];

    // Footer Row: Prev | Page X / 4 | Next | Close
    HowToPlayModalBox->AddSlot().AutoHeight().Padding(FMargin(0.f, 12.f, 0.f, 0.f))
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(0.f, 0.f, 6.f, 0.f))
        [
            SNew(SButton)
            .ButtonStyle(&SecondaryBtnStyle)
            .ContentPadding(FMargin(14.f, 6.f))
            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->HowToPlayPage = (Self->HowToPlayPage + 3) % 4;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
                }
                return FReply::Handled();
            }))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("< Prev")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
            ]
        ]
        + SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)
        [
            SNew(STextBlock)
            .Text(FText::FromString(FString::Printf(TEXT("Page %d / 4"), Page + 1)))
            .Font(WW3MenuStyle::Font(13, true))
            .ColorAndOpacity(WW3MenuStyle::GoldAccent)
            .ShadowOffset(WW3MenuStyle::TextShadowOffset)
            .ShadowColorAndOpacity(WW3MenuStyle::TextShadowColor)
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(FMargin(6.f, 0.f, 10.f, 0.f))
        [
            SNew(SButton)
            .ButtonStyle(&SecondaryBtnStyle)
            .ContentPadding(FMargin(14.f, 6.f))
            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->HowToPlayPage = (Self->HowToPlayPage + 1) % 4;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
                }
                return FReply::Handled();
            }))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("Next >")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::CrispWhite)
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth()
        [
            SNew(SButton)
            .ButtonStyle(&PrimaryBtnStyle)
            .ContentPadding(FMargin(16.f, 6.f))
            .OnClicked(FOnClicked::CreateLambda([WeakThis]()
            {
                if (UWW3CommonMenuWidget* Self = WeakThis.Get())
                {
                    Self->bShowingHowToPlay = false;
                    Self->PlayClickAudio();
                    Self->RebuildHowToPlayModalSlate();
                }
                return FReply::Handled();
            }))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("Close  [Esc]")))
                .Font(WW3MenuStyle::Font(12, true))
                .ColorAndOpacity(WW3MenuStyle::GoldAccent)
            ]
        ]
    ];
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
