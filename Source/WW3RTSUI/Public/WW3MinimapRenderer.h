#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"

class UCanvas;
class UWW3TerritorySubsystem;
class UWW3FogOfWarSubsystem;

struct WW3RTSUI_API FWW3MinimapBlip
{
    FVector WorldLoc = FVector::ZeroVector;
    FLinearColor Color = FLinearColor::Green;
    float SizePx = 3.f;
    bool bBuilding = false;
    bool bHero = false;
};

/** CoH3-style tactical minimap renderer & hit-tester:
 *  - Shows Fog of War explored/visible shading
 *  - Shows green/red/gray supply lines + dashed crater cuts
 *  - Shows neutral/captured sites, unit/building blips, and live camera frustum box
 *  - Converts screen clicks inside minimap into world coordinates for instant pan/command. */
class WW3RTSUI_API FWW3MinimapRenderer
{
public:
    FVector2D RectPos = FVector2D(16.f, 16.f);
    FVector2D RectSize = FVector2D(228.f, 228.f);
    float WorldExtentUU = 36000.f; // -18000..+18000

    void ComputeRect(float ViewportW, float ViewportH);
    bool ScreenToWorld(const FVector2D& ScreenPt, FVector& OutWorld) const;
    FVector2D WorldToMinimap(const FVector& WorldLoc) const;

    void Draw(UCanvas* Canvas,
              int32 PlayerTeam,
              const FVector& CameraFocusWorld,
              float CameraArmLength,
              const UWW3TerritorySubsystem* Territory,
              const UWW3FogOfWarSubsystem* FoW,
              const TArray<FWW3MinimapBlip>& Blips) const;
};
