#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WW3MinimapRenderer.h"
#include "WW3HUD.generated.h"

class UWW3CommonMenuWidget;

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
    virtual void DrawHUD() override;

    bool HandleLeftClick(const FVector2D& ScreenPos);
    bool HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const;
    const FWW3MinimapRenderer& GetMinimap() const { return Minimap; }

    /** Allows automated playtest / debug to open or switch menu subpages cleanly. */
    UPROPERTY(BlueprintReadWrite, Category = "WW3|HUD") int32 MenuSubPage = 0; // 0 = War Room, 1 = Skirmish Setup, 2 = Settings

    UWW3CommonMenuWidget* GetCommonMenuWidget() const { return CommonMenuWidget; }

private:
    UPROPERTY(Transient) TObjectPtr<UWW3CommonMenuWidget> CommonMenuWidget = nullptr;
    bool bCommonMenuVisible = false;
    bool bShowExtraToolsRow = false;
    float FloatingBarTopY = 530.f;
    void SyncCommonMenuVisibility(bool bShouldShow);
    struct FClickableRect
    {
        FVector2D Pos;
        FVector2D Size;
        FName Action;
        int32 Param = 0;
        FVector WorldTarget = FVector::ZeroVector;
    };

    FWW3MinimapRenderer Minimap;
    TArray<FClickableRect> ClickRects;

    FString HoverTooltipTitle;
    FString HoverTooltipLine1;
    FString HoverTooltipLine2;
    FLinearColor HoverTooltipAccent = FLinearColor(0.84f, 0.68f, 0.28f, 1.f);

    void DrawSupplyLineOverlay();
    void DrawCapturableBadges();
    void DrawUnitBars();
    void DrawFloatingCombatTexts();
    void DrawMarqueeAndMarkers();
    void DrawVisionAndCameraOverlays();
    void DrawSoundtrackBar();
    void DrawTopBar();
    void DrawTacticalMinimap();
    void DrawTacticalAlertFeed();
    void DrawFloatingTacticalBar();
    void DrawBottomConsole();
    void DrawDoctrinePanel();
    void DrawAutoBuildPanel();
    void DrawEncyclopediaPanel();
    void DrawMedalsProfilePanel();
    void DrawTutorialOverlay();
    void DrawTeamPingsAndStrokes();
    void DrawMapEditorOverlay();
    void DrawTestRangeConsole();
    void DrawHoverTooltip();
    void DrawVictoryOverlay();
    void DrawMainMenuOverlay();
    void RegisterClickRect(float X, float Y, float W, float H, FName Action, int32 Param = 0, const FVector& WorldTarget = FVector::ZeroVector);
};
