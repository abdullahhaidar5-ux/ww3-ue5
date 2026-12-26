#include "WW3FogOfWarSubsystem.h"
#include "WW3RTSCoreModule.h"
#include "Engine/Texture2D.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MaterialTypes.h"
#include "TextureResource.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIResources.h"

void UWW3FogOfWarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    BoundsMinXY = FVector2D(-28000.f, -22000.f);
    BoundsExtentXY = FVector2D(56000.f, 44000.f);
    StagingSlot = 0;
    bHasVerifiedPPParams = false;
    bMaterialHasFoWTexture = false;
    bMaterialHasLegacyFogTex = false;
    ResetFog(false);
}

void UWW3FogOfWarSubsystem::Deinitialize()
{
    Cells.Empty();
    SmoothVis.Empty();
    UploadBuf.Empty();
    StagingBuffers[0].Reset();
    StagingBuffers[1].Reset();
    StagingSlot = 0;
    FogGPUStreamTexture = nullptr;
    FogRenderTarget = nullptr;
    FogPostProcessMID = nullptr;
    FogPostProcessVolume = nullptr;
    bHasVerifiedPPParams = false;
    Super::Deinitialize();
}

void UWW3FogOfWarSubsystem::ConfigureBounds(const FWW3MapBounds& InBounds)
{
    const FVector2D MinU = InBounds.MinUU();
    const FVector2D ExtU = InBounds.ExtentUU();
    BoundsMinXY = MinU;
    BoundsExtentXY = FVector2D(FMath::Max(1000.f, ExtU.X), FMath::Max(1000.f, ExtU.Y));

    if (FogPostProcessMID)
    {
        FogPostProcessMID->SetVectorParameterValue(TEXT("MapBoundsMinXY"), FLinearColor(BoundsMinXY.X, BoundsMinXY.Y, 0.f, 0.f));
        FogPostProcessMID->SetVectorParameterValue(TEXT("MapExtentXY"), FLinearColor(BoundsExtentXY.X, BoundsExtentXY.Y, 0.f, 0.f));
        FogPostProcessMID->SetScalarParameterValue(TEXT("MapExtentUU"), BoundsExtentXY.X);
    }
}

void UWW3FogOfWarSubsystem::VerifyAndBindPostProcessParameters(const UMaterialInterface* SourceMaterial)
{
    if (!SourceMaterial || !FogPostProcessMID)
    {
        return;
    }

    auto HasParam = [](const TArray<FMaterialParameterInfo>& Infos, FName Name) -> bool
    {
        for (const FMaterialParameterInfo& Info : Infos)
        {
            if (Info.Name == Name)
            {
                return true;
            }
        }
        return false;
    };

    TArray<FMaterialParameterInfo> TexParams;
    TArray<FGuid> TexIds;
    SourceMaterial->GetAllTextureParameterInfo(TexParams, TexIds);

    TArray<FMaterialParameterInfo> ScalarParams;
    TArray<FGuid> ScalarIds;
    SourceMaterial->GetAllScalarParameterInfo(ScalarParams, ScalarIds);

    TArray<FMaterialParameterInfo> VectorParams;
    TArray<FGuid> VectorIds;
    SourceMaterial->GetAllVectorParameterInfo(VectorParams, VectorIds);

    bMaterialHasFoWTexture   = HasParam(TexParams, TEXT("FoWTexture"));
    bMaterialHasLegacyFogTex = HasParam(TexParams, TEXT("FogTex"));
    const bool bHasFogDisabled    = HasParam(ScalarParams, TEXT("FogDisabled"));
    const bool bHasMapBoundsMinXY = HasParam(VectorParams, TEXT("MapBoundsMinXY"));
    const bool bHasMapExtentXY    = HasParam(VectorParams, TEXT("MapExtentXY"));

    if (!bHasVerifiedPPParams)
    {
        bHasVerifiedPPParams = true;
        if (!bMaterialHasFoWTexture)
        {
            UE_LOG(LogWW3Core, Warning,
                TEXT("FoW: Material '%s' is missing expected texture parameter 'FoWTexture'%s."),
                *SourceMaterial->GetName(),
                bMaterialHasLegacyFogTex ? TEXT(" (using legacy 'FogTex' compatibility fallback until W1-006)") : TEXT(" (neither 'FoWTexture' nor 'FogTex' found)"));
        }
        if (!bHasFogDisabled)
        {
            UE_LOG(LogWW3Core, Warning, TEXT("FoW: Material '%s' is missing expected scalar parameter 'FogDisabled'."), *SourceMaterial->GetName());
        }
        if (!bHasMapBoundsMinXY)
        {
            UE_LOG(LogWW3Core, Warning, TEXT("FoW: Material '%s' is missing expected vector parameter 'MapBoundsMinXY'."), *SourceMaterial->GetName());
        }
        if (!bHasMapExtentXY)
        {
            UE_LOG(LogWW3Core, Warning, TEXT("FoW: Material '%s' is missing expected vector parameter 'MapExtentXY'."), *SourceMaterial->GetName());
        }
    }

    if (FogGPUStreamTexture)
    {
        FogPostProcessMID->SetTextureParameterValue(TEXT("FoWTexture"), FogGPUStreamTexture);
        // Compatibility write to legacy "FogTex" until W1-006 updates M_WW3_GPU_FogOfWar_PP.uasset
        FogPostProcessMID->SetTextureParameterValue(TEXT("FogTex"), FogGPUStreamTexture);
    }
    FogPostProcessMID->SetScalarParameterValue(TEXT("FogDisabled"), bFogDisabled ? 1.0f : 0.0f);
    FogPostProcessMID->SetScalarParameterValue(TEXT("MapExtentUU"), BoundsExtentXY.X);
    FogPostProcessMID->SetVectorParameterValue(TEXT("MapBoundsMinXY"), FLinearColor(BoundsMinXY.X, BoundsMinXY.Y, 0.f, 0.f));
    FogPostProcessMID->SetVectorParameterValue(TEXT("MapExtentXY"), FLinearColor(BoundsExtentXY.X, BoundsExtentXY.Y, 0.f, 0.f));
}

void UWW3FogOfWarSubsystem::EnsureGPUResources()
{
    if (IsRunningDedicatedServer()) return;

    if (!FogGPUStreamTexture)
    {
        FogGPUStreamTexture = UTexture2D::CreateTransient(GridSize, GridSize, PF_B8G8R8A8, TEXT("T_WW3_FogOfWar_GPU"));
        if (FogGPUStreamTexture)
        {
            FogGPUStreamTexture->SRGB = false;
            FogGPUStreamTexture->Filter = TF_Bilinear;
            FogGPUStreamTexture->AddressX = TA_Clamp;
            FogGPUStreamTexture->AddressY = TA_Clamp;
            FogGPUStreamTexture->CompressionSettings = TC_VectorDisplacementmap;
            FogGPUStreamTexture->UpdateResource();
        }
    }

    // Bind Post-Process Fog of War Shroud Material if present in Content/Materials
    if (!FogPostProcessMID && GetWorld())
    {
        if (UMaterialInterface* FoWMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_GPU_FogOfWar_PP.M_WW3_GPU_FogOfWar_PP")))
        {
            FogPostProcessMID = UMaterialInstanceDynamic::Create(FoWMat, this);
            if (FogPostProcessMID)
            {
                VerifyAndBindPostProcessParameters(FoWMat);

                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                FogPostProcessVolume = GetWorld()->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, Params);
                if (FogPostProcessVolume)
                {
                    FogPostProcessVolume->bUnbound = true;
                    FogPostProcessVolume->Priority = 10.f;
                    FogPostProcessVolume->Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.0f, FogPostProcessMID));
                }
            }
        }
    }
}

void UWW3FogOfWarSubsystem::ResetFog(bool bRevealAll)
{
    const int32 Total = GridSize * GridSize;
    Cells.Init(bRevealAll ? static_cast<uint8>(EWW3FoWState::Visible) : static_cast<uint8>(EWW3FoWState::Unexplored), Total);
    SmoothVis.Init(bRevealAll ? 1.0f : 0.0f, Total);
    UploadBuf.SetNumZeroed(Total);
}

bool UWW3FogOfWarSubsystem::WorldToCell(const FVector& WorldLoc, int32& OutX, int32& OutY) const
{
    const float U = (WorldLoc.X - BoundsMinXY.X) / FMath::Max(1.f, BoundsExtentXY.X);
    const float V = (WorldLoc.Y - BoundsMinXY.Y) / FMath::Max(1.f, BoundsExtentXY.Y);
    OutX = FMath::Clamp(FMath::FloorToInt(U * GridSize), 0, GridSize - 1);
    OutY = FMath::Clamp(FMath::FloorToInt(V * GridSize), 0, GridSize - 1);
    return true;
}

void UWW3FogOfWarSubsystem::BeginVisionFrame()
{
    if (bFogDisabled) return;
    for (uint8& C : Cells)
    {
        if (C == static_cast<uint8>(EWW3FoWState::Visible))
        {
            C = static_cast<uint8>(EWW3FoWState::Explored);
        }
    }
}

void UWW3FogOfWarSubsystem::StampVision(const FVector& WorldLoc, float SightRadiusUU)
{
    if (bFogDisabled || Cells.Num() != GridSize * GridSize) return;
    int32 CX = 0, CY = 0;
    WorldToCell(WorldLoc, CX, CY);
    const float CellXUU = FMath::Max(1.f, BoundsExtentXY.X / static_cast<float>(GridSize));
    const float CellYUU = FMath::Max(1.f, BoundsExtentXY.Y / static_cast<float>(GridSize));
    const int32 RCellsX = FMath::Max(1, FMath::CeilToInt(SightRadiusUU / CellXUU));
    const int32 RCellsY = FMath::Max(1, FMath::CeilToInt(SightRadiusUU / CellYUU));
    const float R2UU = SightRadiusUU * SightRadiusUU;

    const int32 X0 = FMath::Max(0, CX - RCellsX);
    const int32 X1 = FMath::Min(GridSize - 1, CX + RCellsX);
    const int32 Y0 = FMath::Max(0, CY - RCellsY);
    const int32 Y1 = FMath::Min(GridSize - 1, CY + RCellsY);

    for (int32 y = Y0; y <= Y1; ++y)
    {
        const float DYUU = (y - CY) * CellYUU;
        const float DY2 = DYUU * DYUU;
        const int32 Row = y * GridSize;
        for (int32 x = X0; x <= X1; ++x)
        {
            const float DXUU = (x - CX) * CellXUU;
            if (DXUU * DXUU + DY2 <= R2UU)
            {
                Cells[Row + x] = static_cast<uint8>(EWW3FoWState::Visible);
            }
        }
    }
}

void UWW3FogOfWarSubsystem::FlushVisionToGPU(float DeltaSeconds)
{
    EnsureGPUResources();
    if (!FogGPUStreamTexture || Cells.Num() != GridSize * GridSize) return;

    const int32 Total = GridSize * GridSize;
    if (SmoothVis.Num() != Total) SmoothVis.Init(0.f, Total);
    if (UploadBuf.Num() != Total) UploadBuf.SetNumZeroed(Total);

    const float Blend = FMath::Clamp(DeltaSeconds * 8.0f, 0.15f, 1.0f);
    for (int32 i = 0; i < Total; ++i)
    {
        const float Target = bFogDisabled ? 1.0f : (Cells[i] == 2 ? 1.0f : (Cells[i] == 1 ? 0.42f : 0.06f));
        SmoothVis[i] = FMath::Lerp(SmoothVis[i], Target, Blend);
        const uint8 Val = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(SmoothVis[i] * 255.f), 0, 255));
        const uint8 Explored = (bFogDisabled || Cells[i] >= 1) ? 255 : 0;
        // R = smooth visibility, G = explored mask, B = live visible, A = 255
        UploadBuf[i] = FColor(Val, Explored, (bFogDisabled || Cells[i] == 2) ? 255 : 0, 255);
    }

    if (FTextureResource* Res = FogGPUStreamTexture->GetResource())
    {
        StagingSlot = (StagingSlot + 1) & 1;
        TSharedPtr<TArray<FColor>, ESPMode::ThreadSafe>& Staging = StagingBuffers[StagingSlot];
        if (!Staging.IsValid() || !Staging.IsUnique())
        {
            Staging = MakeShared<TArray<FColor>, ESPMode::ThreadSafe>();
        }
        if (Staging->Num() != Total)
        {
            Staging->SetNumUninitialized(Total);
        }
        FMemory::Memcpy(Staging->GetData(), UploadBuf.GetData(), Total * sizeof(FColor));

        const int32 Size = GridSize;
        ENQUEUE_RENDER_COMMAND(WW3UpdateFoWTexture)(
            [Res, Staging, Size](FRHICommandListImmediate& RHICmdList)
            {
                if (FRHITexture* TexRHI = Res->GetTextureRHI())
                {
                    const FUpdateTextureRegion2D Region(0, 0, 0, 0, Size, Size);
                    RHICmdList.UpdateTexture2D(TexRHI, 0, Region, Size * sizeof(FColor), reinterpret_cast<const uint8*>(Staging->GetData()));
                }
            }
        );
    }

    if (FogPostProcessMID)
    {
        FogPostProcessMID->SetTextureParameterValue(TEXT("FoWTexture"), FogGPUStreamTexture);
        FogPostProcessMID->SetTextureParameterValue(TEXT("FogTex"), FogGPUStreamTexture);
        FogPostProcessMID->SetScalarParameterValue(TEXT("FogDisabled"), bFogDisabled ? 1.0f : 0.0f);
        FogPostProcessMID->SetVectorParameterValue(TEXT("MapBoundsMinXY"), FLinearColor(BoundsMinXY.X, BoundsMinXY.Y, 0.f, 0.f));
        FogPostProcessMID->SetVectorParameterValue(TEXT("MapExtentXY"), FLinearColor(BoundsExtentXY.X, BoundsExtentXY.Y, 0.f, 0.f));
    }
}

EWW3FoWState UWW3FogOfWarSubsystem::GetStateAtWorld(const FVector& WorldLoc) const
{
    if (bFogDisabled) return EWW3FoWState::Visible;
    if (Cells.Num() != GridSize * GridSize) return EWW3FoWState::Visible;
    int32 CX = 0, CY = 0;
    WorldToCell(WorldLoc, CX, CY);
    return static_cast<EWW3FoWState>(Cells[CY * GridSize + CX]);
}
