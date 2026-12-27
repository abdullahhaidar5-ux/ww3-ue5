#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WW3MinimapRenderer.h"
#include "WW3HUDViewModel.h"
#include "WW3CohHud.h"
#include "WW3Types.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3HUD.generated.h"

class AWW3Entity;
class AWW3GameMode;
class AWW3PlayerController;
class UDecalComponent;
class UMaterialInterface;
class UTexture2D;
class UWW3CommonMenuWidget;
class UWW3TestRangePanelWidget;

/** Company of Heroes 3-grade Tactical HUD & Command War Room Menu:
 *  - Top-Center Strategic Match Header (Leader Portraits, Funds/Power/Morale, Sector Control Bar, Match Clock, K/L)
 *  - Bottom-Left Tactical Radar Minimap + Quick Utility Bar + Clickable Tactical Event Alert Feed
 *  - Bottom-Center Selected Unit/Squad Inspector Card (Portrait, Stats, HP/Morale/Ammo, Squad Pips, Queue Bar)
 *  - Bottom-Right 4x2 Command Grid + CoH3 Tactical Stances (Dig-In / Retreat / Stop / Leader / Barrage / Superweapon) + Hover Tooltip
 *  - Clean CoH3 World Unit Decorators (Type Pip, HP/Morale/Ammo, Directional Cover Shield, Suppression, Veterancy Stars)
 *  - Cinematic 3-Page Main Menu (War Room Home, 22-Nation / 53-Map Skirmish Setup, Live Audio/Graphics/Controls Settings). */
UCLASS()
class WW3_API AWW3HUD : public AHUD
{
    GENERATED_BODY()

public:
    AWW3HUD();
    virtual void DrawHUD() override;

    bool HandleLeftClick(const FVector2D& ScreenPos);
    bool HandleRightClick(const FVector2D& ScreenPos);
    bool HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const;
    bool IsPointOverHUD(const FVector2D& ScreenPos) const;
    const FWW3MinimapRenderer& GetMinimap() const { return Minimap; }
    const FWW3HUDLayoutMetrics& GetActiveLayout() const { return ActiveLayout; }
    const FWW3CohHudLayout& GetActiveCohLayout() const { return ActiveCohLayout; }

    /** Pushes floating CoH-style world-space combat text (e.g. "+XP" green, "Pinned!" red, "Immobilized" red). */
    UFUNCTION(BlueprintCallable, Category = "WW3|HUD")
    void PushWorldText(FVector WorldLoc, FText Text, FLinearColor Color, float Duration = 1.8f);

    /** Allows automated playtest / debug to open or switch menu subpages cleanly. */
    UPROPERTY(BlueprintReadWrite, Category = "WW3|HUD") int32 MenuSubPage = 0; // 0 = War Room, 1 = Skirmish Setup, 2 = Settings

    /** Currently inspected territorial town ID (INDEX_NONE when none). */
    UPROPERTY(BlueprintReadWrite, Category = "WW3|HUD") int32 SelectedTownId = INDEX_NONE;

    /** Active 4-tab EndScreen index: 0=Score, 1=Timeline, 2=Awards, 3=Map. */
    UPROPERTY(BlueprintReadWrite, Category = "WW3|HUD") int32 VictoryTabIdx = 0;

    /** Allows playtest/QA to inspect the [TAB] Tactical Match Scoreboard cleanly. */
    UPROPERTY(BlueprintReadWrite, Category = "WW3|HUD") bool bForceShowScoreboard = false;

    UWW3CommonMenuWidget* GetCommonMenuWidget() const { return CommonMenuWidget; }
    UWW3TestRangePanelWidget* GetTestRangePanelWidget() const { return TestRangePanelWidget; }
    bool IsPointOverTestRangePanel() const;

    /** Returns true when developer UI clutter (Test Lab, director strip, tactical button rows, top-right dev tools) is enabled (-WW3Dev or ww3.DevUI 1). */
    static bool IsDevUIEnabled();

private:
    UPROPERTY(Transient) TObjectPtr<UWW3CommonMenuWidget> CommonMenuWidget = nullptr;
    UPROPERTY(Transient) TObjectPtr<UWW3TestRangePanelWidget> TestRangePanelWidget = nullptr;

    // GC-rooted HUD texture caches (prevents RenderThread CanvasRenderThreadScope dangling texture crash P0-TOOL-04)
    UPROPERTY(Transient) TObjectPtr<UTexture2D> MinimapTerrainTex = nullptr;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> WorldMapTex = nullptr;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedCommandIcons;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedPortraits;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedFlags;
    UPROPERTY(Transient) TMap<FName, TObjectPtr<UTexture2D>> CachedCohTextures;
    UPROPERTY(Transient) TArray<TObjectPtr<UDecalComponent>> FrontlineDecalPool;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> FrontlineBlueMat = nullptr;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> FrontlineRedMat = nullptr;
    bool bFrontlineMatsChecked = false;
    uint32 CachedFrontlineSig = 0;
    FString CachedMinimapTerrainKey;
    TSet<FName> MissingCommandIconKeys;
    TSet<FName> MissingPortraitKeys;
    TSet<FName> MissingFlagKeys;
    TSet<FName> MissingCohTextureKeys;
    bool bMinimapTerrainChecked = false;
    bool bWorldMapTexChecked = false;

    bool bCommonMenuVisible = false;
    bool bTestRangePanelVisible = false;
    bool bShowExtraToolsRow = false;
    bool bTelemetryOverlayVisible = false;
    int32 CommandGridTab = 0; // 0=Build/Train, 1=Abilities, 2=Stances
    TWeakObjectPtr<AWW3Entity> LastPrimarySelectedEntity;
    float LastDrawRealTimeSec = -1.f;
    float LastTestRangeSyncRealSec = -1.f;
    int32 LastTestRangeWeatherIdx = 0;
    int32 LastTestRangeSyncedSpawnTeam = -1;
    FName LastTestRangeSyncedFaction = NAME_None;
    FName LastTestRangeWidgetSelectedKey = NAME_None;
    bool bLastTestRangeWidgetSelectedBld = false;
    float FloatingBarTopY = 530.f;
    float ControlGroupBarTopY = 530.f;
    float TopCenterBannerY = 58.f;
    float MenuVistaTimeSec = 0.f;
    void SyncCommonMenuVisibility(bool bShouldShow);
    void SyncTestRangePanelWidget(bool bShouldShow);
    void UpdateAuthoredMenuVistaCamera(AWW3GameMode* GM, AWW3PlayerController* PC, float Dt);
    UTexture2D* GetRootedMinimapTexture(AWW3GameMode* GM, const FString& AssetPath);
    UTexture2D* GetRootedWorldMapTexture(AWW3GameMode* GM);
    UTexture2D* GetRootedPortraitTexture(AWW3GameMode* GM, FName FactionKey, const FString& PortraitPath);
    UTexture2D* GetRootedFlagTexture(AWW3GameMode* GM, FName FactionKey);
    UTexture2D* GetRootedCommandIcon(AWW3GameMode* GM, FName Key, EWW3Category Cat = EWW3Category::Building);

    struct FClickableRect
    {
        FVector2D Pos;
        FVector2D Size;
        FName Action;
        int32 Param = 0;
        FVector WorldTarget = FVector::ZeroVector;
        FName Payload = NAME_None;
    };

    FWW3HUDLayoutMetrics ActiveLayout;
    FWW3CohHudLayout ActiveCohLayout;
    FWW3MinimapRenderer Minimap;
    TArray<FClickableRect> ClickRects;
    TArray<FBox2D> PanelBlockerRects;
    TArray<FWW3CohSectorPoly> CachedSectorPolys;
    TArray<FWW3MinimapPing> CachedCohMinimapPings;
    TArray<FWW3CohWorldTextEntry> LocalWorldTexts;
    TMap<uint32, int32> LastSeenEntityVetRank;
    TMap<uint32, int32> LastSeenEntityKills;
    TMap<uint32, uint8> LastSeenVehicleCrits;
    TSet<uint32> LastSeenPinnedIds;
    FVector4 LastHoveredButtonRect = FVector4(0.f, 0.f, 0.f, 0.f);
    FVector2D LastCoverCursorPos = FVector2D(-1.f, -1.f);
    bool bUserMovedCursor = false;

    struct FWW3AirborneMissileInfo
    {
        FVector WorldLoc = FVector::ZeroVector;
        float HeadingYawDeg = 0.f;
        bool bHostile = false;
        bool bBallistic = false;
    };

    struct FWW3KillfeedEntry
    {
        FString Tag;
        FString Headline;
        FLinearColor LeftTickColor = FLinearColor(0.28f, 0.92f, 0.48f, 1.f);
        FLinearColor RightTickColor = FLinearColor(0.96f, 0.30f, 0.24f, 1.f);
        FVector WorldLoc = FVector::ZeroVector;
        float SpawnTime = 0.f;
        float Duration = 6.5f;
        bool bUrgent = false;
    };

    struct FWW3TrackedEntitySnap
    {
        FString DisplayName;
        int32 Team = 0;
        FName FactionKey = NAME_None;
        bool bBuilding = false;
        bool bLeader = false;
        FVector LastWorldLoc = FVector::ZeroVector;
        bool bWasAlive = true;
    };

    struct FWW3TacticalRadarPing
    {
        FVector WorldLoc = FVector::ZeroVector;
        FLinearColor Color = FLinearColor(0.98f, 0.24f, 0.18f, 1.f);
        float SpawnTimeSec = -99.f;
        float LifetimeSec = 2.4f;
        float MaxRadiusPx = 22.f;
        bool bUrgent = false;
        bool bActive = false;
    };

    static constexpr int32 MaxTacticalMinimapPings = 8;
    static constexpr float TacticalMinimapPingLifetimeSec = 2.4f;
    FWW3TacticalRadarPing TacticalRadarPings[MaxTacticalMinimapPings];
    int32 TacticalRadarPingWriteIdx = 0;
    float LastTrackedPingMatchTime = -1.f;
    float PrevOrderMarkerTimer = 0.f;
    FVector PrevOrderWorldLoc = FVector::ZeroVector;
    FVector LastPowerPreviewPingLoc = FVector::ZeroVector;
    float LastPowerPreviewPingTime = -99.f;
    float PrevPowerCooldownSum = 0.f;
    int32 LastTrackedTeamPingCount = 0;

    // Reusable per-frame HUD buffers (zero per-frame heap allocations)
    TArray<FWW3MinimapBlip> CachedMinimapBlips;
    TArray<UWW3MassBattleSubsystem::FUnitSummary> CachedMassSnap;
    TArray<FWW3MinimapPing> CachedMinimapPings;
    TArray<const FWW3EntityDef*> CachedEncyItems;
    TArray<FWW3UnitHandle> CachedGroupMembers;
    TArray<FWW3AirborneMissileInfo> CachedAirborneMissiles;
    TArray<FWW3KillfeedEntry> KillfeedEntries;
    TMap<uint32, FWW3TrackedEntitySnap> TrackedEntitySnaps;
    TSet<uint32> SeenHostileMissileIds;
    TSet<FString> SeenAlertSignatures;
    float LastKillfeedMatchTime = -1.f;
    int32 LastKnownPlayerKills = 0;
    int32 LastKnownPlayerLosses = 0;

    FString HoverTooltipTitle;
    FString HoverTooltipLine1;
    FString HoverTooltipLine2;
    FLinearColor HoverTooltipAccent = FLinearColor(0.84f, 0.68f, 0.28f, 1.f);

    // Rich MW / Zero Hour Command Card hover briefing state (reset each DrawHUD frame)
    FString HoveredCmdTitle;
    FString HoveredCmdDesc;
    int32 HoveredCmdCost = 0;
    int32 HoveredCmdPower = 0;
    FString HoveredCmdRole;
    FString HoveredCmdHotkey;
    FString HoveredCmdReqWarning;
    bool bHoveredCmdWarningCritical = false;
    FLinearColor HoveredCmdAccent = FLinearColor(0.86f, 0.70f, 0.28f, 1.f);
    UPROPERTY(Transient) TObjectPtr<UTexture2D> HoveredCmdIcon = nullptr;

    void PushTacticalRadarPing(const FVector& WorldLoc, const FLinearColor& Color, float NowSec, float MaxRadiusPx = 22.f, bool bUrgent = false);
    void UpdateTacticalRadarPings(AWW3GameMode* GM, AWW3PlayerController* PC, float NowSec);
    void PushKillfeedEntry(const FString& Tag, const FString& Headline, const FLinearColor& LeftTick, const FLinearColor& RightTick, const FVector& WorldLoc, float MatchTime, bool bUrgent = false);
    void ScanAirborneMissilesAndUpdateKillfeed();
    void DrawIncomingMissileBanner();
    void DrawPerimeterThreatChevrons();
    void DrawTacticalKillfeed();
    void DrawControlGroupBar();
    void DrawSupplyLineOverlay();
    void HideFrontlineDecals();
    void DrawWorldTerritoryBorders();
    void DrawWorldCoverHints();
    void DrawCapturableBadges();
    void DrawTownBadges();
    void DrawUnitBars();
    void DrawFloatingCombatTexts();
    void DrawSelectedOrderReticles();
    void DrawMarqueeAndMarkers();
    void DrawVisionAndCameraOverlays();
    void DrawSoundtrackBar();
    void DrawTopBar();
    void DrawCohTelemetryStrip();
    void DrawStatusToast();
    void DrawTacticalMinimap();
    void DrawTacticalAlertFeed();
    void DrawFloatingTacticalBar();
    void DrawBottomConsole();
    void DrawCohResourceStack(const FWW3CohHudTexSet& Tex);
    void DrawCohCallInStrip(const FWW3CohHudTexSet& Tex);
    void DrawCohSelectionCard(const FWW3CohHudTexSet& Tex);
    void DrawCohCommandGrid(const FWW3CohHudTexSet& Tex);
    void UpdateAutoWorldTexts(AWW3GameMode* GM, AWW3PlayerController* PC, float Dt);
    void DrawDoctrinePanel();
    void DrawAutoBuildPanel();
    void DrawEncyclopediaPanel();
    void DrawMedalsProfilePanel();
    void DrawTutorialOverlay();
    void DrawTeamPingsAndStrokes();
    void DrawMapEditorOverlay();
    void DrawTestRangeConsole();
    void DrawHoverTooltip();
    void DrawTacticalScoreboard();
    void DrawVictoryOverlay();
    void DrawMainMenuOverlay();
    static FORCEINLINE int32 ResolveEffectiveVetRank(int32 VetRank, int32 KillCount)
    {
        const int32 KillDerived = (KillCount >= 6) ? 3 : ((KillCount >= 4) ? 2 : ((KillCount >= 2) ? 1 : 0));
        return FMath::Clamp(FMath::Max(VetRank, KillDerived), 0, 3);
    }
    int32 ComputeLiveDefconLevel(const AWW3GameMode* GM, const AWW3PlayerController* PC, int32 CurTechTier,
                                 int32& OutHostileMissiles, int32& OutCombinedCasualties) const;
    static int32 ClassifyUnitTacticalRole(const FWW3EntityDef& Def);
    static AWW3Entity* ResolvePrimaryDisplayEntity(const AWW3PlayerController* PC);
    static FString ClassifyArmorDisplayLabel(const AWW3Entity* E);
    void RegisterClickRect(float X, float Y, float W, float H, FName Action, int32 Param = 0, const FVector& WorldTarget = FVector::ZeroVector, FName Payload = NAME_None);
    void RegisterPanelBlocker(float X, float Y, float W, float H);
};
