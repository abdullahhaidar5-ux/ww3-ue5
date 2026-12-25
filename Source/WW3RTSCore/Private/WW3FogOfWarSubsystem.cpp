#include "WW3FogOfWarSubsystem.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "RHIResources.h"

void UWW3FogOfWarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetFog(false);
}

void UWW3FogOfWarSubsystem::Deinitialize()
{
    Cells.Empty();
    SmoothVis.Empty();
    UploadBuf.Empty();
    FogGPUStreamTexture = nullptr;
    FogRenderTarget = nullptr;
    FogPostProcessMID = nullptr;
    FogPostProcessVolume = nullptr;
    Super::Deinitialize();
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

    if (!FogRenderTarget && GetWorld())
    {
        FogRenderTarget = NewObject<UTextureRenderTarget2D>(this, TEXT("RT_WW3_FogOfWar"));
        if (FogRenderTarget)
        {
            FogRenderTarget->RenderTargetFormat = RTF_RGBA8;
            FogRenderTarget->ClearColor = FLinearColor(0.08f, 0.08f, 0.08f, 1.f);
            FogRenderTarget->bAutoGenerateMips = false;
            FogRenderTarget->AddressX = TA_Clamp;
            FogRenderTarget->AddressY = TA_Clamp;
            FogRenderTarget->InitAutoFormat(GridSize, GridSize);
            FogRenderTarget->UpdateResourceImmediate(true);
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
                FogPostProcessMID->SetTextureParameterValue(TEXT("FoWTexture"), FogGPUStreamTexture);
                FogPostProcessMID->SetScalarParameterValue(TEXT("MapExtentUU"), MapExtentUU);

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
    const float U = (WorldLoc.X + MapExtentUU * 0.5f) / MapExtentUU;
    const float V = (WorldLoc.Y + MapExtentUU * 0.5f) / MapExtentUU;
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
    const float CellUU = MapExtentUU / GridSize;
    const int32 RCells = FMath::Max(1, FMath::CeilToInt(SightRadiusUU / CellUU));
    const int32 R2 = RCells * RCells;

    const int32 X0 = FMath::Max(0, CX - RCells);
    const int32 X1 = FMath::Min(GridSize - 1, CX + RCells);
    const int32 Y0 = FMath::Max(0, CY - RCells);
    const int32 Y1 = FMath::Min(GridSize - 1, CY + RCells);

    for (int32 y = Y0; y <= Y1; ++y)
    {
        const int32 DY = y - CY;
        const int32 Row = y * GridSize;
        for (int32 x = X0; x <= X1; ++x)
        {
            const int32 DX = x - CX;
            if (DX * DX + DY * DY <= R2)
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
        TArray<FColor> CopyBuf = UploadBuf;
        const int32 Size = GridSize;
        ENQUEUE_RENDER_COMMAND(WW3UpdateFoWTexture)(
            [Res, CopyBuf = MoveTemp(CopyBuf), Size](FRHICommandListImmediate& RHICmdList)
            {
                if (FRHITexture* TexRHI = Res->GetTextureRHI())
                {
                    const FUpdateTextureRegion2D Region(0, 0, 0, 0, Size, Size);
                    RHICmdList.UpdateTexture2D(TexRHI, 0, Region, Size * sizeof(FColor), reinterpret_cast<const uint8*>(CopyBuf.GetData()));
                }
            }
        );
    }

    if (FogPostProcessMID)
    {
        FogPostProcessMID->SetTextureParameterValue(TEXT("FoWTexture"), FogGPUStreamTexture);
        FogPostProcessMID->SetScalarParameterValue(TEXT("FogDisabled"), bFogDisabled ? 1.0f : 0.0f);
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
