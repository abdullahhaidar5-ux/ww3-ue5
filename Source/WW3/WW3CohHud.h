#pragma once

#include "CoreMinimal.h"
#include "WW3MinimapRenderer.h"
#include "WW3CombatMechanics.h"
#include "WW3Types.h"

class UCanvas;
class UTexture2D;
class UWorld;
class AWW3GameMode;
class UWW3TerritorySubsystem;
class UWW3FogOfWarSubsystem;
class UWW3TownEconomySubsystem;

/** Territory sector polygon/volume snapshot fed to the CoH circular minimap renderer. */
struct FWW3CohSectorPoly
{
    TArray<FVector> WorldVerts;
    FVector CenterWorld = FVector::ZeroVector;
    int32 OwnerTeam = -1;
    int32 CapturingTeam = -1;
    float CaptureProgress = 0.f;
    bool bVictoryPoint = false;
    bool bRazed = false;
};

/** Local floating world text pushed via AWW3HUD::PushWorldText. */
struct FWW3CohWorldTextEntry
{
    FVector WorldLoc = FVector::ZeroVector;
    FText Text;
    FLinearColor Color = FLinearColor::White;
    float ElapsedSec = 0.f;
    float DurationSec = 1.8f;
};

/** GC-rooted handles to procedural CoH HUD textures under /Game/UI/CohHud/ (all optional with flat fallbacks). */
struct FWW3CohHudTexSet
{
    UTexture2D* BrushedGunmetal = nullptr;
    UTexture2D* BevelFrame = nullptr;
    UTexture2D* Rivet = nullptr;
    UTexture2D* MinimapBezel = nullptr;
    UTexture2D* BtnNormal = nullptr;
    UTexture2D* BtnHover = nullptr;
    UTexture2D* BtnPressed = nullptr;
    UTexture2D* TooltipBg = nullptr;
    UTexture2D* IconManpower = nullptr;
    UTexture2D* IconMunitions = nullptr;
    UTexture2D* IconFuel = nullptr;
    UTexture2D* IconPop = nullptr;
    UTexture2D* IconTabBuild = nullptr;
    UTexture2D* IconTabAbilities = nullptr;
    UTexture2D* IconTabStances = nullptr;
    UTexture2D* AlertIcon = nullptr;
    UTexture2D* StarVP = nullptr;
};

/**
 * Company of Heroes MW3 Bottom-Bar Layout Metrics.
 * Single dark gunmetal bottom dock (~21% height) + slim centered top score bar + top-left alert stack.
 * Mathematically non-overlapping across 1280x720, 1600x900, 1920x1080, 2560x1440, 3840x2160, and 3440x1440.
 */
struct FWW3CohHudLayout
{
    float ViewportW = 1600.f;
    float ViewportH = 900.f;
    float Scale = 1.f; // 1.0 at 1600x900

    // Bottom bar outer backdrop (spans full bottom edge)
    FVector4 BottomBarRect = FVector4(0, 709, 1600, 191);

    // (a) Circular minimap bezel (slightly rises above bar top edge)
    FVector4 MinimapBezelRect = FVector4(4, 680, 218, 218);
    FVector2D MinimapCenter = FVector2D(113, 789);
    float MinimapInnerRadius = 81.f;
    float MinimapTiltDeg = 18.f;

    // (b) Resource stack (Manpower / Munitions / Fuel + Pop cap)
    FVector4 ResourceStackRect = FVector4(226, 713, 138, 183);

    // (c) Commander Call-In Strip (top edge of center section)
    FVector4 CallInStripRect = FVector4(368, 713, 975, 54);

    // (d) Selection Card (center below call-in strip)
    FVector4 SelectionCardRect = FVector4(368, 771, 975, 125);

    // (e) Command Grid (4 cols x 3 rows + tab row, bottom-right)
    FVector4 CommandGridRect = FVector4(1347, 713, 249, 183);
    float CommandTabH = 24.f;
    float CommandGridPad = 6.f;
    float CommandCellGap = 3.f;
    float CommandCellW = 57.f;
    float CommandCellH = 46.f;

    // Top of screen: slim centered score/VP bar + top-left event notification stack
    FVector4 TopScoreBarRect = FVector4(600, 8, 400, 42);
    FVector4 EventNotifyRect = FVector4(10, 10, 270, 132);

    static FWW3CohHudLayout Compute(float ClipX, float ClipY);
    static bool RectsOverlap(const FVector4& A, const FVector4& B);
    static bool VerifyZeroOverlap(float ClipX, float ClipY, FString& OutDiag);
};

/**
 * Drawing helpers for the Company of Heroes MW3 HUD aesthetic:
 * brushed gunmetal panels, 9-slice riveted bevel frames, radial cooldown sweeps,
 * circular tilted minimap with clipped territory polygons, CoH squad badges & buttons.
 */
class FWW3CohHudDraw
{
public:
    /** Soft-loads all CoH HUD textures into a GC-rooted map; returns resolved raw pointer set (nulls trigger flat fallback). */
    static FWW3CohHudTexSet ResolveTextures(TMap<FName, TObjectPtr<UTexture2D>>& Cache, TSet<FName>& MissingKeys);

    /** Soft-loads the rendered CoH unit portrait card (/Game/UI/CohHud/Portraits/T_UnitPort_*) matching an entity; returns nullptr if not imported yet. */
    static UTexture2D* ResolveUnitPortrait(TMap<FName, TObjectPtr<UTexture2D>>& Cache, TSet<FName>& MissingKeys,
                                           FName FactionKey, FName UnitKey, const FString& UnitName,
                                           EWW3Category Category, bool bIsBuilding);

    /** Draws a crisp CoH directional cover shield icon (green=Heavy/Dugout/Garrison, yellow=Light, faint red=Exposed under fire). */
    static void DrawCoverShieldIcon(UCanvas* Canvas, float CenterX, float TopY, float Size,
                                    EWW3CombatCoverState CoverState, bool bUnderFire);

    /** Draws a crisp small CoH ground-level cover indicator dot (green #34E65E heavy, amber-yellow #FFD236 light). */
    static void DrawGroundCoverDot(UCanvas* Canvas, float ScreenX, float ScreenY, bool bHeavyCover, float Scale = 1.f);

    /** Draws dark brushed gunmetal panel with 9-slice bevel frame & machined rivets (flat-color fallback if textures absent). */
    static void DrawGunmetalPanel(UCanvas* Canvas, float X, float Y, float W, float H,
                                  const FWW3CohHudTexSet& Tex, bool bRivets = true,
                                  float TintMul = 1.f, const FLinearColor& TopAccent = FLinearColor(0.f, 0.f, 0.f, 0.f));

    /** Draws dark recessed inset sub-panel (for resource rows, stat table, portrait backing). */
    static void DrawInsetBox(UCanvas* Canvas, float X, float Y, float W, float H,
                             const FLinearColor& Fill = FLinearColor(0.032f, 0.036f, 0.042f, 0.92f));

    /** Draws textured CoH square command/ability button; returns true if hovered. */
    static bool DrawCohButton(UCanvas* Canvas, float X, float Y, float W, float H,
                              const FVector2D& MousePos, const FWW3CohHudTexSet& Tex,
                              UTexture2D* IconTex, const FString& FallbackLabel,
                              const FString& Hotkey, const FString& BottomTag,
                              bool bEnabled, bool bActive, bool bPulseReady,
                              float CooldownFrac01, const FLinearColor& AccentColor,
                              float Scale, const FString& LockTag = FString(),
                              float RealTimeSec = 0.f,
                              const FLinearColor& IconCategoryTint = FLinearColor(1.f, 1.f, 1.f, 1.f));

    /** Draws razor-sharp small-font HUD text (>= 0.80 scale, integer-pixel snapped) with 1px black shadow or bold dark backing. */
    static void DrawCrispSmallText(UCanvas* Canvas, const FString& Text, float X, float Y,
                                   const FLinearColor& Color, float Scale = 0.88f,
                                   bool bCentered = false, bool bBoldShadow = false);

    /** Measures crisp small-font HUD text dimensions at clamped legible scale (>= 0.80). */
    static FVector2D MeasureCrispSmallText(UCanvas* Canvas, const FString& Text, float Scale = 0.88f);

    /** Truncates text to fit MaxWidthPx using crisp small-font metrics (>= 0.80 scale). */
    static FString TruncateCrispSmallText(UCanvas* Canvas, const FString& Text, float MaxWidthPx, float Scale = 0.88f);

    /** Draws a crisp amber CoH field-repair wrench icon next to damaged friendly vehicle badges. */
    static void DrawRepairWrenchIcon(UCanvas* Canvas, float CenterX, float CenterY, float Size, float Pulse01 = 0.f);

    /** Draws a dark clock-sector radial cooldown sweep strictly inside a square/rect button. */
    static void DrawCooldownSweep(UCanvas* Canvas, float X, float Y, float W, float H, float RemainingFrac01);

    /** Draws an optional texture fitted with alpha inside a rect. */
    static void DrawTex(UCanvas* Canvas, UTexture2D* Tex, float X, float Y, float W, float H,
                        const FLinearColor& Tint = FLinearColor::White, bool bTiled = false, float TilePx = 256.f);

    /** Draws a dark tooltip card with thin steel-brass rim and top accent bar. */
    static void DrawCohTooltip(UCanvas* Canvas, const FWW3CohHudTexSet& Tex,
                               float X, float Y, float W, float H,
                               const FString& Title, const FString& CostHotkeyLine,
                               const FString& Desc1, const FString& Desc2,
                               const FLinearColor& Accent, float Scale);

    /** Converts a world point to tilted circular minimap screen coordinates. */
    static FVector2D WorldToCircularMinimap(const FWW3CohHudLayout& Layout, float WorldExtentUU, const FVector& WorldLoc);

    /** Converts a screen point to world coordinates if inside the minimap circle (returns false outside circle). */
    static bool CircularMinimapToWorld(const FWW3CohHudLayout& Layout, float WorldExtentUU,
                                       const FVector2D& ScreenPt, FVector& OutWorld);

    /** Gathers authored AWW3SectorVolume polygons (matched to live town owner) or falls back to town/capturable polygons. */
    static void GatherSectorPolygons(UWorld* World, AWW3GameMode* GM,
                                     const UWW3TownEconomySubsystem* TownSys,
                                     const UWW3TerritorySubsystem* Terr,
                                     float WorldExtentUU,
                                     TArray<FWW3CohSectorPoly>& OutSectors);

    /** Renders the clipped tilted circular minimap with terrain, sector fills/borders, FoW, blips, pings, frustum, and steel ring bezel. */
    static void DrawCircularMinimap(UCanvas* Canvas,
                                    const FWW3CohHudLayout& Layout,
                                    const FWW3CohHudTexSet& Tex,
                                    float WorldExtentUU,
                                    int32 PlayerTeam,
                                    const FVector& CameraFocusWorld,
                                    float CameraArmLength,
                                    float CameraYawDeg,
                                    float TimeSec,
                                    UTexture2D* TerrainMapTex,
                                    const UWW3FogOfWarSubsystem* FoW,
                                    const TArray<FWW3CohSectorPoly>& Sectors,
                                    const TArray<FWW3MinimapBlip>& Blips,
                                    const TArray<FWW3MinimapPing>& Pings,
                                    int32 SelectedTownId);

    /** Small round steel bezel button (returns true if hovered). */
    static bool DrawBezelRoundButton(UCanvas* Canvas, float CX, float CY, float Radius,
                                     const FVector2D& MousePos, const FString& Glyph,
                                     bool bActive, const FLinearColor& ActiveColor, float Scale);

    /** Draws text with a crisp multi-pass solid black outline (for CoH world callouts like Pinned! and +XP). */
    static void DrawOutlinedText(UCanvas* Canvas, const FString& Text, float X, float Y,
                                 const FLinearColor& Color, float Scale = 1.f,
                                 bool bLarge = false, bool bCentered = false, float OutlinePx = 2.f);

    /** Draws CoH crimson/amber suppression shield + bold 2px black-outlined Pinned! / Suppressed callout. */
    static void DrawSuppressionAlertBadge(UCanvas* Canvas, float CenterX, float TopY,
                                          EWW3SuppressionState State, float Scale = 1.f,
                                          bool bDrawLabel = true, float Alpha = 1.f);

    /** Draws bold high-contrast geometric NATO military symbol centered inside a squad shield. */
    static void DrawNatoRoleSymbol(UCanvas* Canvas, float CX, float CY, float HalfW, float HalfH,
                                   const FString& RoleGlyph, bool bHero, bool bBuilding);

    /** Constant-screen-size CoH world squad badge: small faction shield with rank chevrons + thin health pips. */
    static void DrawCoHSquadBadge(UCanvas* Canvas, float AnchorX, float AnchorY,
                                  bool bFriendly, bool bHero, bool bBuilding,
                                  const FString& RoleGlyph, int32 VetRank,
                                  float HealthRatio01, int32 HealthPips,
                                  float MoraleRatio01, bool bSuppressed, bool bPinned,
                                  bool bSelected, const FLinearColor& CustomColor);

    /** Draws a yellow round CoH event notification row (alert medallion + headline). */
    static bool DrawEventNotificationRow(UCanvas* Canvas, float X, float Y, float W, float H,
                                         const FWW3CohHudTexSet& Tex,
                                         const FString& Headline, const FLinearColor& Accent,
                                         float Alpha01, const FVector2D& MousePos, float Scale);

    /** Draws filled circle approximation with CanvasTriangleItem using Canvas->DefaultTexture. */
    static void DrawFilledCircle(UCanvas* Canvas, float CX, float CY, float Radius,
                                 const FLinearColor& Color, int32 Segments = 24);
};
