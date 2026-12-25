#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WW3MinimapRenderer.h"
#include "WW3HUD.generated.h"

/** CoH3-inspired Tactical HUD:
 *  - Interactive Minimap (Fog of War + Supply Lines + Capturables + Unit Blips + Camera Frustum)
 *  - Clickable Bottom Command Card (Dozer Build / Building Production Queue / Dig-In / Leader / Power / Superweapon)
 *  - Floating Unit Bars with CoH3 Cover Shields (Yellow/Green/Cyan), Suppression badges & Ammo Supply bars
 *  - Optional 3D Road Supply Line overlay (L key)
 *  - Clean Main Menu & 22-Faction / 53-Map Skirmish Setup overlay ([Esc] or [MENU]). */
UCLASS()
class WW3_API AWW3HUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;

    /** Handles left-click on HUD buttons / Minimap / Main Menu. Returns true if consumed. */
    bool HandleLeftClick(const FVector2D& ScreenPos);
    /** Handles right-click on Minimap (returns World location in OutWorld if clicked inside minimap). */
    bool HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const;

    const FWW3MinimapRenderer& GetMinimap() const { return Minimap; }

private:
    struct FClickableRect
    {
        FVector2D Pos;
        FVector2D Size;
        FName Action;
        int32 Param = 0;
    };

    FWW3MinimapRenderer Minimap;
    TArray<FClickableRect> ClickRects;
    int32 MenuSubPage = 0; // 0 = Main, 1 = Battle Setup (Factions/Maps), 2 = Settings/Controls

    void DrawSupplyLineOverlay();
    void DrawCapturableBadges();
    void DrawUnitBars();
    void DrawMarqueeAndMarkers();
    void DrawTopBar();
    void DrawBottomCommandBar();
    void DrawTacticalMinimap();
    void DrawMainMenuOverlay();
    void DrawShadowText(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f);
    void RegisterClickRect(float X, float Y, float W, float H, FName Action, int32 Param = 0);
};
