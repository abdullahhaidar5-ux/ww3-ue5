#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"

class UCanvas;
class UTexture2D;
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

struct WW3RTSUI_API FWW3MinimapPing
{
    FVector WorldLoc = FVector::ZeroVector;
    FLinearColor Color = FLinearColor(1.f, 0.3f, 0.2f, 1.f);
    float Phase01 = 0.f;
};

/** CoH3-grade tactical minimap renderer & hit-tester:
 *  - Metallic gunmetal/brass CoH3 bezel + topographic desert shading + sector coordinates
 *  - Fog of War explored/visible shading, green/red/orange supply corridors, capturable diamonds
 *  - Animated combat alert pings, unit/armor/hero blips, and crisp camera frustum rectangle. */
class WW3RTSUI_API FWW3MinimapRenderer
{
public:
    FVector2D RectPos = FVector2D(14.f, 14.f);
    FVector2D RectSize = FVector2D(220.f, 220.f);
    float WorldExtentUU = 36000.f;

    void ComputeRect(float ViewportW, float ViewportH);
    bool ScreenToWorld(const FVector2D& ScreenPt, FVector& OutWorld) const;
    FVector2D WorldToMinimap(const FVector& WorldLoc) const;

    void Draw(UCanvas* Canvas,
              int32 PlayerTeam,
              const FVector& CameraFocusWorld,
              float CameraArmLength,
              const UWW3TerritorySubsystem* Territory,
              const UWW3FogOfWarSubsystem* FoW,
              const TArray<FWW3MinimapBlip>& Blips,
              const TArray<FWW3MinimapPing>& Pings = TArray<FWW3MinimapPing>(),
              UTexture2D* TerrainMapTex = nullptr,
              float CameraYawDeg = 0.f) const;
};
