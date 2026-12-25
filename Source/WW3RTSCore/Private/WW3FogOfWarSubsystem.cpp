#include "WW3FogOfWarSubsystem.h"

void UWW3FogOfWarSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetFog(false);
}

void UWW3FogOfWarSubsystem::Deinitialize()
{
    Cells.Empty();
    Super::Deinitialize();
}

void UWW3FogOfWarSubsystem::ResetFog(bool bRevealAll)
{
    Cells.Init(bRevealAll ? static_cast<uint8>(EWW3FoWState::Visible) : static_cast<uint8>(EWW3FoWState::Unexplored), GridSize * GridSize);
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
    // Downgrade currently Visible (2) cells to Explored (1)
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

EWW3FoWState UWW3FogOfWarSubsystem::GetStateAtWorld(const FVector& WorldLoc) const
{
    if (bFogDisabled) return EWW3FoWState::Visible;
    if (Cells.Num() != GridSize * GridSize) return EWW3FoWState::Visible;
    int32 CX = 0, CY = 0;
    WorldToCell(WorldLoc, CX, CY);
    return static_cast<EWW3FoWState>(Cells[CY * GridSize + CX]);
}
