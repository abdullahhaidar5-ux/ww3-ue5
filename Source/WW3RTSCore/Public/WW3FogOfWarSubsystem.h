#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3FogOfWarSubsystem.generated.h"

/** Fast 128x128 Fog of War grid (Unexplored / Explored / Visible) for player vision & minimap masking. */
UCLASS()
class WW3RTSCORE_API UWW3FogOfWarSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 GridSize = 128;
    static constexpr float MapExtentUU = 36000.f; // -18000..+18000

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetFog(bool bRevealAll = false);
    void BeginVisionFrame();
    void StampVision(const FVector& WorldLoc, float SightRadiusUU);

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    EWW3FoWState GetStateAtWorld(const FVector& WorldLoc) const;

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    bool IsLocationVisible(const FVector& WorldLoc) const { return bFogDisabled || GetStateAtWorld(WorldLoc) == EWW3FoWState::Visible; }

    bool bFogDisabled = false; // Enabled in Test Range or spectator debug
    const TArray<uint8>& GetGridData() const { return Cells; }

private:
    TArray<uint8> Cells; // 0 = Unexplored, 1 = Explored, 2 = Visible
    bool WorldToCell(const FVector& WorldLoc, int32& OutX, int32& OutY) const;
};
