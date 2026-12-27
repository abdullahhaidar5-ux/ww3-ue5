#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Styling/SlateTypes.h"
#include "WW3HUDViewModel.h"
#include "WW3RootMenuLayout.h"
#include "WW3BuildChannel.h"
#include "WW3MapAuthoring.h"
#include "WW3CommonMenuWidget.generated.h"

class SScrollBox;
class SVerticalBox;
class SEditableTextBox;
class UTexture2D;

/** Browser 1:1 Menu Screen IDs mirroring _BrowserSource/CLAUDE.md & Content/Data/ww3_menu_schema.json. */
UENUM(BlueprintType)
enum class EWW3MenuScreen : uint8
{
    TopLevel,
    Play,
    BattleSetup,
    Multiplayer,
    TestRange,
    Missions,
    LoadGame,
    Settings,
    Extras,
    Credits,
    ExtrasEncyclopedia,
    ExtrasMedals,
    ExtrasMapInfo
};

/** Callback payload when the player launches a match from the CommonUI menu. */
struct WW3RTSUI_API FWW3MenuLaunchRequest
{
    int32 ModeIndex = 0;       // 0=Battle, 1=TestRange, 2=Mission, 3=Tutorial
    FName PlayerFaction = TEXT("IR");
    FName EnemyFaction = TEXT("US");
    int32 MapIndex = 0;
    int32 Difficulty = 1;      // 0=Easy, 1=Medium, 2=Hard, 3=Brutal
    int32 AIStyleIndex = 0;    // 0=Balanced, 1=Tank Rush, 2=Guerrilla, 3=Artillery Turtle, 4=Air Power, 5=Naval & Coastal, 6=Random
    int32 ConditionIndex = 1;  // 0=Random..7=Snow
    int32 SeasonIndex = 0;     // 0=Default..3=Winter
    int32 PlayerCountMode = 0; // 0=1v1(500), 1=2v2(500), 2=4v4(300)
    int32 MassUnitsPerSide = 500;
    int32 MissionIndex = 0;
    bool bFogOfWar = true;
    /** Optional authored level package path (e.g. /Game/Maps/Slice/L_DesertStorm). */
    FString LevelPath;
};

DECLARE_DELEGATE_OneParam(FOnWW3MenuLaunch, const FWW3MenuLaunchRequest&);
DECLARE_DELEGATE(FOnWW3MenuResume);
DECLARE_DELEGATE(FOnWW3MenuRestart);
DECLARE_DELEGATE(FOnWW3MenuReturnToMain);
DECLARE_DELEGATE_FourParams(FOnWW3AudioSettingsChanged, float /*Master*/, float /*Music*/, float /*SFX*/, float /*Voice*/);
DECLARE_DELEGATE_FourParams(FOnWW3GraphicsSettingsChanged, int32 /*Quality*/, bool /*Shadows*/, bool /*Weather*/, bool /*VSync*/);
DECLARE_DELEGATE_ThreeParams(FOnWW3ControlsSettingsChanged, bool /*EdgeScroll*/, bool /*ConfineMouse*/, bool /*DeselectAfterOrder*/);
DECLARE_DELEGATE_OneParam(FOnWW3SaveMatchRequested, const FString& /*SlotName*/);
DECLARE_DELEGATE_OneParam(FOnWW3LoadMatchRequested, const FWW3SaveSlotSummary& /*Slot*/);
DECLARE_DELEGATE_OneParam(FOnWW3ControlProfileChanged, int32 /*0=ZeroHourClassic,1=ModernWASD*/);

/** AAA Modern Military CommonUI Single-Root Activatable Menu Stack:
 *  - Supports dedicated Main Menu mode (L_MainMenu) and In-Game Pause Menu mode (WW3_Main)
 *  - Clean navigation stack with visible Back button AND Escape key popping one level at a time
 *  - High-contrast Normal/Hover/Pressed button styles & responsive DPI scaling (1080p-4K)
 *  - Zero overlapping panels and 1:1 _BrowserSource menu parity. */
UCLASS()
class WW3RTSUI_API UWW3CommonMenuWidget : public UCommonActivatableWidget
{
    GENERATED_BODY()

public:
    UWW3CommonMenuWidget(const FObjectInitializer& ObjectInitializer);

    FOnWW3MenuLaunch OnLaunchMatch;
    FOnWW3MenuResume OnResumeGame;
    FOnWW3MenuRestart OnRestartMatch;
    FOnWW3MenuReturnToMain OnReturnToMainMenu;
    FOnWW3AudioSettingsChanged OnAudioChanged;
    FOnWW3GraphicsSettingsChanged OnGraphicsChanged;
    FOnWW3ControlsSettingsChanged OnControlsChanged;
    FOnWW3SaveMatchRequested OnSaveMatchRequested;
    FOnWW3LoadMatchRequested OnLoadMatchRequested;
    FOnWW3ControlProfileChanged OnControlProfileChanged;

    /** Switch between Main Menu hub (false, on L_MainMenu) and In-Game Pause Menu (true, on WW3_Main). */
    void SetPauseMenuMode(bool bPauseMode);
    bool IsPauseMenuMode() const { return bInGamePauseMode; }

    /** Sync persisted audio/graphics/mouse settings from GameInstance. */
    void SyncSettingsState(
        float InMaster, float InMusic, float InSfx, float InVoice,
        int32 InQuality, bool bInShadows, bool bInWeather, bool bInVSync,
        bool bInEdgeScroll, bool bInPointerLock, bool bInDeselectAfterOrder);

    /** Populates faction & map names from active GameMode + loads ww3_menu_schema.json. */
    void ConfigureMenuData(
        const TArray<FName>& InFactionKeys,
        const TArray<FString>& InFactionDisplayNames,
        const TArray<FString>& InMapNames,
        bool bHasActiveBattle,
        FName CurrentPlayerFac,
        FName CurrentEnemyFac,
        int32 CurrentMapIdx);

    /** Sync persisted saved match slots from GameInstance / disk. */
    void SetSavedMatches(const TArray<FWW3SaveSlotSummary>& InSaves);

    /** Sync active control profile (0=ZeroHourClassic, 1=ModernWASD). */
    void SetControlProfileIdx(int32 InProfileIdx);

    void NavigateToScreen(EWW3MenuScreen NewScreen);
    bool PopScreen();
    bool HandleBackOrEscape();
    void ResetToRootScreen();
    EWW3MenuScreen GetCurrentScreen() const { return CurrentScreen; }
    int32 GetCommonUIStackDepth() const;
    UWW3RootMenuLayout* GetRootMenuLayout() const { return RootMenuLayout; }

    /** Validates every required browser menu label from ww3_menu_schema.json is present (1:1 parity gate). */
    bool VerifyBrowserMenuParity(FString& OutReport) const;

    /** Returns true when NewScreen is allowed under the active release-gate channel. */
    bool IsScreenAllowed(EWW3MenuScreen Screen) const;

    /** Shared release-gate visibility predicates used identically by Slate screen building and -WW3DumpVisibleMenu. */
    void GetVisibleTopEntries(TArray<FName>& OutIds, bool bAssumeSaveExists = false) const;
    void GetVisiblePlayEntries(TArray<FName>& OutIds) const;
    void GetVisibleBattleSetupEntries(TArray<FName>& OutIds) const;
    void GetVisibleExtrasEntries(TArray<FName>& OutIds) const;
    void GetVisiblePauseEntries(TArray<FName>& OutIds) const;
    void GetVisibleHotkeyFeatures(TArray<FName>& OutIds) const;
    void GetVisibleMapIds(TArray<FString>& OutIds) const;

#if WW3_CHANNEL < 2
    /** Serializes the exact visible menu entries & maps to JSON (used by -WW3DumpVisibleMenu=). */
    bool DumpVisibleMenuJson(const FString& OutFilePath) const;
#endif

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
    EWW3MenuScreen CurrentScreen = EWW3MenuScreen::TopLevel;
    TArray<EWW3MenuScreen> ScreenStack;
    bool bInGamePauseMode = false;
    bool bHasBattleInProgress = false;
    bool bHasSavedGame = false;

    // Live setup selections (exact browser parity)
    TArray<FName> FactionKeys;
    TArray<FString> FactionNames;
    TArray<FString> MapNames;
    TArray<FString> LegacyMapNames;
    TArray<FWW3CuratedMapEntry> CuratedMaps;
    bool bUseLegacyMaps = false;
    int32 PlayerFacIdx = 0;
    int32 EnemyFacIdx = 5;
    int32 SelectedMapIdx = 0;
    int32 BattleSetupMapFilterIdx = 0; // 0=ALL, 1=CONFLICT, 2=EUROPE, 3=MIDEAST, 4=PACIFIC, 5=FUN/URBAN
    int32 DifficultyIdx = 1;       // Easy / Medium / Hard / Brutal
    int32 BattleAIStyleIdx = 0;    // 0=Balanced, 1=Tank Rush, 2=Guerrilla, 3=Artillery Turtle, 4=Air Power, 5=Naval & Coastal, 6=Random
    int32 ConditionIdx = 1;        // Random / Day / Dusk / Night / Live day / Rain / Sandstorm / Snow
    int32 SeasonIdx = 0;           // Map default / Summer / Autumn mud / Winter snow
    int32 PlayerCountIdx = 0;      // 1v1 (500 cap) / 2v2 (500 cap) / 4v4 (300 cap)
    bool bFogOfWar = true;

    // Settings state
    int32 SettingsTabIdx = 0; // 0=Audio, 1=Graphics, 2=Mouse & Controls
    float MasterVol = 0.90f;
    float MusicVol = 0.55f;
    float SfxVol = 0.85f;
    float VoiceVol = 0.90f;
    int32 QualityIdx = 2; // Low/Med/High/Ultra
    bool bShadowsOn = true;
    bool bWeatherFxOn = true;
    bool bVSyncOn = false;
    bool bEdgeScrollOn = true;
    bool bPointerLockOn = false;
    bool bDeselectAfterOrder = false;
    int32 ControlProfileIdx = 0; // 0=ZeroHourClassic, 1=ModernWASD

    // Shallow CommonUI Root Layout & disk save slots (Wave 6)
    UPROPERTY(Transient) TObjectPtr<UWW3RootMenuLayout> RootMenuLayout;
    TArray<FWW3SaveSlotSummary> SavedMatches;

    // GC-rooted 22 nation flag, commander portrait & per-theater minimap preview textures (Wave 6 / CoH Menu)
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedFlagTextures;
    TMap<FName, TSharedPtr<FSlateBrush>> CachedFlagBrushes;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedPortraitTextures;
    TMap<FName, TSharedPtr<FSlateBrush>> CachedPortraitBrushes;
    TSet<FName> MissingPortraitAssets;
    UPROPERTY(Transient) TMap<FString, TObjectPtr<UTexture2D>> CachedMinimapTextures;
    TSet<FString> MissingMinimapAssets;
    FSlateBrush ActiveMinimapBrush;
    FSlateBrush FallbackFlagBrush;
    FSlateBrush FallbackPortraitBrush;
    FSlateBrush FallbackMinimapBrush;

    // Rich manifest metadata for per-map minimaps, OSM/biome/region tags & interactive Extras sub-panels
    struct FWW3MenuMapMeta
    {
        FString Id;
        FString Name;
        FString Theme;
        FString Tag;
        FString Desc;
        FString Region;
        bool bHasWater = false;
    };
    struct FWW3MenuFactionMeta
    {
        FName Key;
        FString Name;
        FString HeroName;
        FString HeroTitle;
        FString Doctrine;
        FString MoraleName;
        FString MoraleDesc;
        FString SuperweaponName;
        FString EconBuilding;
        int32 UnitCount = 0;
        int32 BuildingCount = 0;
        TArray<FString> KeyUnits;
        TArray<FString> KeyBuildings;
    };
    struct FWW3MenuMedalMeta
    {
        FName Id;
        FString Name;
        FString Description;
        bool bChallenge = false;
        bool bUnlocked = false;
    };

    TArray<FWW3MenuMapMeta> MapCatalog;
    mutable TArray<FWW3MenuMapMeta> CuratedMapMetaCache;
    TMap<FString, int32> MapCatalogIndexByName;
    TArray<FWW3MenuFactionMeta> FactionCatalog;
    TArray<FWW3MenuMedalMeta> MedalCatalog;
    bool bManifestMetadataLoaded = false;

    // Interactive Extras sub-panel state
    int32 ExtrasEncyFacIdx = 0;
    int32 ExtrasMedalFilterIdx = 0; // 0=All, 1=Unlocked, 2=Challenges
    int32 ExtrasMapBrowseIdx = 0;
    int32 ExtrasMapBiomeFilter = 0; // 0=All, 1=Coastal, 2=Desert, 3=Mountain, 4=Snow, 5=Temperate
    FString ProfileCallsign = TEXT("COMMANDER");
    int32 ProfileMatchesPlayed = 0;
    int32 ProfileMatchesWon = 0;
    TSet<FName> ProfileUnlockedMedals;

    // Loaded schema data from Content/Data/ww3_menu_schema.json
    TArray<FString> MissionTitles;
    TArray<FString> MissionSummaries;
    TArray<FString> CreditLines;
    FString StatusBannerText;

    // Persistent high-contrast Slate button & input styles (Normal / Hovered / Pressed)
    FButtonStyle PrimaryBtnStyle;
    FButtonStyle SecondaryBtnStyle;
    FButtonStyle DangerBtnStyle;
    FButtonStyle StepBtnStyle;
    FEditableTextBoxStyle InputBoxStyle;
    bool bStylesInitialized = false;

    // Slate root container rebuilt cleanly on screen transitions inside SScrollBox
    // 4-Page How-to-Play quick guide modal state (zero risk to EWW3MenuScreen / MENU_PARITY checks)
    bool bShowingHowToPlay = false;
    int32 HowToPlayPage = 0; // 0..3
    TSharedPtr<SVerticalBox> HowToPlayModalBox;
    TSharedPtr<SScrollBox> PanelScrollBox;
    TSharedPtr<SVerticalBox> DynamicPanelBox;
    TSharedPtr<SEditableTextBox> CustomYouTubeUrlBox;
    FString CustomYouTubeStatusMsg;

    void InitButtonStyles();
    void LoadMenuSchemaJson();
    void LoadSpecManifestMetadata();
    void LoadPlayerProfileMedals();
    void LoadTestRangePrefs();
    void SaveTestRangePrefs() const;
    TArray<int32> GetTestRangeMapIndices() const;
    FString FindFactionSummary(FName Key) const;
    TSharedRef<SWidget> MakeFactionMatchupCard(const FString& RoleTag, const FString& FacLabel, const FString& CmdrSub,
                                               const FSlateBrush* PortBrush, const FSlateBrush* FlgBrush, const FLinearColor& Accent) const;
    const FWW3MenuMapMeta* FindMapMeta(int32 MapIdx, const FString& MapName) const;
    static FString CleanTagString(const FString& InTag);
    static FString DeriveRegionForMap(const FString& MapId, const FString& MapName, const FString& Theme);
    static bool DoesMapMatchRegionFilter(int32 FilterIdx, const FString& MapId, const FString& MapName, const FString& Theme);
    TArray<int32> GetFilteredBattleSetupMapIndices() const;
    void MaybeOpenCuratedLevel(const FString& LevelPath) const;
    void RebuildCurrentScreenSlate();
    void RebuildHowToPlayModalSlate();
    void PlayClickAudio() const;
    void EnsureRootMenuLayout();
    static FName MenuScreenToTag(EWW3MenuScreen Screen);
    static FString NormalizeFactionCode(FName FactionKey);
    const FSlateBrush* GetOrLoadFlagBrush(FName FactionKey);
    const FSlateBrush* GetOrLoadCommanderPortraitBrush(FName FactionKey);
    const FSlateBrush* GetOrLoadMinimapBrush(int32 MapIdx, const FString& MapName);

    TSharedRef<SWidget> MakeMenuButton(const FString& Label, const FString& SubLabel, bool bPrimary, FOnClicked OnClick, bool bDanger = false);
    TSharedRef<SWidget> MakeOptionRow(const FString& Label, const FString& ValueText, FOnClicked OnPrev, FOnClicked OnNext);
    TSharedRef<SWidget> MakeFactionOptionRow(const FString& Label, const FString& ValueText, const FSlateBrush* FlagBrush, FOnClicked OnPrev, FOnClicked OnNext);
    TSharedRef<SWidget> MakeSectionHeader(const FString& Title, const FString& Subtitle);
};
