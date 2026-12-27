#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"

class UCanvas;
class UTexture2D;

/** Rich Modern Warfare / Zero Hour command button hover briefing payload. */
struct WW3RTSUI_API FWW3CommandTooltipData
{
    FString Title;
    FString Desc;
    FString RoleHint;
    FString Hotkey;
    FString RequirementWarning;
    int32 CostFunds = 0;
    int32 PowerDelta = 0;
    bool bWarningCritical = false;
    FLinearColor AccentColor = FLinearColor(0.86f, 0.70f, 0.28f, 1.f);
    UTexture2D* IconTex = nullptr;
};

/** Side commander summary card for the [TAB] Tactical Match Scoreboard overlay. */
struct WW3RTSUI_API FWW3ScoreboardCommanderData
{
    FString SideTag;
    FString FactionCode;
    FString FactionName;
    FString CommanderName;
    FString CommanderTitle;
    FLinearColor AccentColor = FLinearColor(0.24f, 0.92f, 0.46f, 1.f);
    UTexture2D* PortraitTex = nullptr;
    UTexture2D* FlagTex = nullptr;
    int32 VictoryPoints = 0;
    int32 TotalVictoryPoints = 7;
    int32 TownsControlled = 0;
    int32 TotalTowns = 0;
    int32 TechTier = 1;
    int32 ActiveForces = 0;
    int32 UnitsEliminated = 0;
    int32 UnitsLost = 0;
    float IncomePerSec = 0.f;
};

/** Full payload for the centered Zero Hour / Modern Warfare [TAB] Tactical Match Scoreboard. */
struct WW3RTSUI_API FWW3TacticalScoreboardData
{
    FString TheaterName;
    FString MatchClock;
    FString WeatherTimeText;
    FString ModeText;
    FWW3ScoreboardCommanderData Player;
    FWW3ScoreboardCommanderData Enemy;
};

/** Company of Heroes 3-grade tactical HUD drawing utilities:
 *  beveled gunmetal/brass military panels, segmented bars, commander portraits,
 *  cover shields, suppression badges, veterancy stars, and responsive command cards. */
class WW3RTSUI_API FWW3TacticalHUDHelper
{
public:
    static void DrawRectFill(UCanvas* Canvas, float X, float Y, float W, float H, const FLinearColor& Color);
    static void DrawLine2D(UCanvas* Canvas, float X1, float Y1, float X2, float Y2, const FLinearColor& Color, float Thickness = 1.f);
    static void DrawTextStyled(UCanvas* Canvas, const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f, bool bLarge = false, bool bCentered = false);
    static FVector2D MeasureText(UCanvas* Canvas, const FString& Text, float Scale = 1.f, bool bLarge = false);
    static FString TruncateToWidth(UCanvas* Canvas, const FString& Text, float MaxWidthPx, float Scale = 1.f, bool bLarge = false);

    static void DrawBevelPanel(UCanvas* Canvas, float X, float Y, float W, float H,
                               const FLinearColor& BgColor, const FLinearColor& BorderColor,
                               const FLinearColor& TopAccent = FLinearColor(0.84f, 0.68f, 0.28f, 0.90f),
                               bool bCornerBrackets = true);

    /** Crisp slim 2px CoH3/MW top-edge faction + tactical steel-gold bevel trim bar. */
    static void DrawFactionTopTrim(UCanvas* Canvas, float X, float Y, float W, const FLinearColor& FactionColor);

    /** Compact dark-slate tactical badge pill (Armor Class / Kill Record / Combat Status) with muted color-coded border. */
    static float MeasureTacticalBadgePillWidth(UCanvas* Canvas, const FString& Text, float Scale = 1.f);
    static float DrawTacticalBadgePill(UCanvas* Canvas, float RightX, float TopY, const FString& Text,
                                       const FLinearColor& FillColor, const FLinearColor& BorderColor,
                                       const FLinearColor& TextColor, float Scale = 1.f, bool bLeftAccentBar = true);

    /** Sleek Zero Hour / Modern Warfare color-coded DEFCON 5..1 escalation readiness pill.
     *  Right-aligned at RightX; returns rendered pill width in pixels. Strictly fits inside Top Warbar. */
    static float MeasureDefconPillWidth(UCanvas* Canvas, int32 DefconLevel, float Scale = 1.f);
    static float DrawDefconPill(UCanvas* Canvas, float RightX, float TopY, int32 DefconLevel,
                                float Pulse01, float Scale = 1.f, float* OutHeight = nullptr);

    /** Zero Hour / CoH3 rotated 45-degree color-coded Strategic Town ownership diamond pips
     *  (bright emerald player -> muted steel-grey neutral -> crimson enemy, each with crisp 1px dark rim)
     *  rendered strictly inside [StartX, MaxRightX] along CenterY. Returns horizontal width consumed. */
    static float DrawTownControlDiamonds(UCanvas* Canvas, float StartX, float CenterY, float MaxRightX,
                                         int32 PlayerTowns, int32 EnemyTowns, int32 NeutralTowns,
                                         float Scale = 1.f);

    /** Compact Zero Hour / CoH3 color-coded Mixed-Squad Battlegroup Role Composition Chips
     *  ([INF xN] [ARM xN] [ARTY xN] [AIR xN] [NAV xN] [SUP xN]) rendered strictly inside [X, X+MaxW] x [Y, Y+H].
     *  RoleCounts must point to 6 ints: [0]=INF, [1]=ARM, [2]=ARTY, [3]=AIR, [4]=NAV, [5]=SUP. */
    static float DrawBattlegroupRoleChips(UCanvas* Canvas, float X, float Y, float MaxW, float H,
                                          const int32* RoleCounts, int32 TotalSelected,
                                          float Scale = 1.f);

    /** Smooth multi-segment expanding radar sonar/warning ring + crisp center crosshair strictly clipped to RadarRect (X,Y,W,H). */
    static void DrawMinimapPingRing(UCanvas* Canvas, const FVector2D& CenterPx, const FVector4& RadarRect,
                                    const FLinearColor& Color, float Phase01, float MaxRadiusPx = 22.f,
                                    bool bUrgentDoubleRing = false);

    static void DrawSegmentedBar(UCanvas* Canvas, float X, float Y, float W, float H, float Ratio01,
                                 const FLinearColor& FillColor, const FLinearColor& BgColor, int32 Segments = 0);

    /** Illuminated Zero Hour / Modern Warfare Strategic Strike charge progress gauge:
     *  recessed tactical dark track with 4 quarter-ticks (25/50/75/100%), luminous horizontal gradient fill
     *  (steel-cyan < 50% -> warm amber 50-99% -> pulsing crimson-gold at 100% ready), and crisp leading edge bloom.
     *  Renders strictly inside [X, X+W] x [Y, Y+H] with zero rect expansion across 720p..4K. */
    static void DrawStrikeChargeGauge(UCanvas* Canvas, float X, float Y, float W, float H,
                                      float Charge01, bool bReady, float Pulse01 = 0.f);

    /** CoH3 / MW chamfered dark-gunmetal telemetry micro-gauge with brass/cyan/green fill & value readout. */
    static void DrawStatMicroBar(UCanvas* Canvas, float X, float Y, float W, float H,
                                 const FString& Label, float Value01, const FString& ValueText,
                                 const FLinearColor& BarCol);

    /** Sleek MW / Zero Hour floating Tactical Briefing Tooltip anchored above the Command Card. */
    static void DrawCommandBriefingTooltip(UCanvas* Canvas, const FWW3CommandTooltipData& Tip,
                                           const FVector4& AnchorCommandCardRect, float CeilingY,
                                           float MinX, float Scale = 1.f);

    static void DrawTexturePortrait(UCanvas* Canvas, UTexture2D* Tex, float X, float Y, float W, float H,
                                    const FLinearColor& FrameAccent, float Alpha = 1.f);

    /** Beveled brushed-brass Commander Portrait Frame with chamfered corner L-brackets,
     *  inner metallic rim, and (when Leader Ability [E] is ready) subtle warm-gold perimeter
     *  breathing glow + bottom-right LDR RDY emerald/gold status dot.
     *  Renders strictly inside [X, X+W] x [Y, Y+H] with zero rect expansion. */
    static void DrawCommanderPortraitFrame(UCanvas* Canvas, UTexture2D* PortraitTex,
                                           float X, float Y, float W, float H,
                                           const FLinearColor& FactionAccent,
                                           bool bLeaderReady, float Pulse01 = 0.f,
                                           bool bShowReadyLabel = true, float Alpha = 1.f);

    static void DrawIconCard(UCanvas* Canvas, UTexture2D* IconTex, float X, float Y, float W, float H,
                             const FLinearColor& FrameAccent, UTexture2D* CornerFlagTex = nullptr,
                             const FString& FallbackCode = FString());

    static void DrawUnitClassShield(UCanvas* Canvas, float X, float Y, float Size,
                                    const FLinearColor& TeamColor, const FString& ClassGlyph, bool bHero = false);

    static void DrawCoverBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3CoverLevel Cover);
    static void DrawSuppressionBadge(UCanvas* Canvas, float CenterX, float TopY, EWW3SuppressionState State);
    static void DrawVetStars(UCanvas* Canvas, float LeftX, float TopY, int32 VetRank, float Scale = 1.f);
    /** Razor-sharp world-space stacked vector gold veteran chevron pips (^, ^^, ^^^ in brushed gold
     *  with dark 1px backing outline), right-aligned at RightX immediately to the left of a unit's
     *  overhead health bar. Zero heap/GC allocations; returns total horizontal width consumed. */
    static float DrawWorldVetChevrons(UCanvas* Canvas, float RightX, float CenterY, int32 VetRank, float Scale = 1.f);
    static float MeasureVetRankBadgePillWidth(UCanvas* Canvas, int32 VetRank, float Scale = 1.f);
    static float DrawVetRankBadgePill(UCanvas* Canvas, float RightX, float TopY, int32 VetRank, float Scale = 1.f);
    static void DrawAmmoDots(UCanvas* Canvas, float LeftX, float TopY, float Width, float AmmoRatio01, bool bInSupply);

    static bool DrawTacticalButton(UCanvas* Canvas, const FString& Label, const FString& SubLabel, float X, float Y, float W, float H,
                                   const FVector2D& MousePos, bool bHighlighted, bool bEnabled, const FLinearColor& AccentColor,
                                   const FString& HotkeyBadge = FString(), float CooldownRatio01 = 0.f, UTexture2D* IconTex = nullptr,
                                   const FString& RightMetaBadge = FString(), const FLinearColor& RightMetaColor = FLinearColor(0.24f, 0.94f, 0.44f, 1.f),
                                   const FString& LockTierTag = FString(),
                                   float CooldownFrac01 = 0.f, bool bPulseReady = false);

    static void DrawRadialCooldown(UCanvas* Canvas, float CenterX, float CenterY, float Radius, float CooldownRatio01);

    /** Zero Hour compact chamfered clickable Control Group pill ([1] icon count) with brass active highlight. */
    static bool DrawControlGroupPill(UCanvas* Canvas, int32 GroupNumber, int32 LiveCount,
                                     float X, float Y, float W, float H,
                                     const FVector2D& MousePos, bool bSelected,
                                     UTexture2D* ClassIconTex = nullptr, const FString& FallbackGlyph = FString());

    /** CoD Modern Warfare translucent gunmetal Tactical Killfeed row with left/right faction color ticks. */
    static bool DrawKillfeedRow(UCanvas* Canvas, float X, float Y, float W, float H,
                                const FString& TagText, const FString& HeadlineText,
                                const FLinearColor& LeftTickColor, const FLinearColor& RightTickColor,
                                float Alpha01, const FVector2D& MousePos, bool bUrgent = false);

    /** Pulsing crimson-amber Modern Warfare Incoming Missile Strike warning banner below Top Warbar. */
    static bool DrawIncomingMissileBanner(UCanvas* Canvas, float X, float Y, float W, float H,
                                          const FString& BannerText, float Pulse01, int32 ThreatCount,
                                          const FVector2D& MousePos);

    /** Sleek pulsing Zero Hour / Modern Warfare screen-edge directional chevron bracket + compact threat tag (MSL / AIR / ATK). */
    static void DrawPerimeterThreatChevron(UCanvas* Canvas, const FVector2D& EdgePos, const FVector2D& Dir2D,
                                           const FString& TagText, const FLinearColor& ThreatColor,
                                           float Pulse01, float HudScale = 1.f, bool bUrgentDoubleChevron = false);

    /** Illuminated Zero Hour building production queue bottom progress strip (cyan-emerald) & top-right gold queued-count pip (x1..xN).
     *  Renders strictly inside [X, X+W] x [Y, Y+H] so button layout rects stay invariant across 720p..4K. */
    static void DrawProductionQueueOverlay(UCanvas* Canvas, float X, float Y, float W, float H,
                                           int32 QueuedCount, float Progress01, bool bActivelyTraining,
                                           float HudScale = 1.f);

    /** Centered translucent Call of Duty: Modern Warfare / Zero Hour [TAB] Tactical Match Scoreboard (~620x310 responsive). */
    static void DrawTacticalScoreboard(UCanvas* Canvas, const FWW3TacticalScoreboardData& Data, float HudScale = 1.f);
};
