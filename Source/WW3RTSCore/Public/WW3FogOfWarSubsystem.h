#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3MapBounds.h"
#include "WW3FogOfWarSubsystem.generated.h"

class UTexture2D;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;
class APostProcessVolume;

/** GPU-backed 128x128 Fog of War Subsystem (Unexplored / Explored / Visible):
 *  - Maintains deterministic visibility grid + temporally smoothed GPU Texture & UTextureRenderTarget2D
 *  - Drives BOTH the 3D battlefield Post-Process shroud material and the tactical minimap overlay. */
UCLASS()
class WW3RTSCORE_API UWW3FogOfWarSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 GridSize = 128;
    static constexpr float MapExtentUU = 36000.f; // -18000..+18000

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ConfigureBounds(const FWW3MapBounds& InBounds);
    void ResetFog(bool bRevealAll = false);
    void BeginVisionFrame();
    void StampVision(const FVector& WorldLoc, float SightRadiusUU);

    /** Smoothly blends CPU visibility grid into GPU Texture/RenderTarget and binds Post-Process shroud. */
    UFUNCTION(BlueprintCallable, Category = "WW3|FoW")
    void FlushVisionToGPU(float DeltaSeconds = 0.1f);

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    EWW3FoWState GetStateAtWorld(const FVector& WorldLoc) const;

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    bool IsLocationVisible(const FVector& WorldLoc) const { return bFogDisabled || GetStateAtWorld(WorldLoc) == EWW3FoWState::Visible; }

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    UTexture2D* GetFogTexture() const { return FogGPUStreamTexture; }

    UFUNCTION(BlueprintPure, Category = "WW3|FoW")
    UTextureRenderTarget2D* GetFogRenderTarget() const { return FogRenderTarget; }

    bool bFogDisabled = false; // Enabled in Test Range or spectator debug
    const TArray<uint8>& GetGridData() const { return Cells; }

private:
    TArray<uint8> Cells;       // 0 = Unexplored, 1 = Explored, 2 = Visible
    TArray<float> SmoothVis;   // Temporally smoothed 0..1 shroud factor per texel
    TArray<FColor> UploadBuf;  // BGRA8 staging buffer

    // Per-instance double-buffered RHI staging pools (zero file-scope static globals)
    TSharedPtr<TArray<FColor>, ESPMode::ThreadSafe> StagingBuffers[2];
    int32 StagingSlot = 0;

    // World bounds covered by the FoW texture (default matches 560m x 440m battlefield)
    FVector2D BoundsMinXY = FVector2D(-28000.f, -22000.f);
    FVector2D BoundsExtentXY = FVector2D(56000.f, 44000.f);
    bool bHasVerifiedPPParams = false;
    bool bMaterialHasFoWTexture = false;
    bool bMaterialHasLegacyFogTex = false;

    UPROPERTY(Transient) TObjectPtr<UTexture2D> FogGPUStreamTexture = nullptr;
    UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> FogRenderTarget = nullptr;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FogPostProcessMID = nullptr;
    UPROPERTY(Transient) TObjectPtr<APostProcessVolume> FogPostProcessVolume = nullptr;

    void EnsureGPUResources();
    void VerifyAndBindPostProcessParameters(const UMaterialInterface* SourceMaterial);
    bool WorldToCell(const FVector& WorldLoc, int32& OutX, int32& OutY) const;
};
