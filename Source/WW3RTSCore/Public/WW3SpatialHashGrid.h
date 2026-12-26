#pragma once

#include "CoreMinimal.h"

/** Zero-allocation, deterministic O(N) 2D Spatial Hash Grid for 500v500 (1,000+ units).
 *  Uses fixed cell buckets + intrusive index list so insertion is O(1) and radius queries
 *  scan only touched cells with deterministic iteration order (never uses TSet/TMap). */
class WW3RTSCORE_API FWW3SpatialHashGrid
{
public:
    static constexpr int32 GridDim = 64;
    static constexpr int32 TotalCells = GridDim * GridDim;
    static constexpr float WorldMinUU = -24000.f;
    static constexpr float WorldMaxUU =  24000.f;
    static constexpr float CellSizeUU = (WorldMaxUU - WorldMinUU) / static_cast<float>(GridDim); // 750 UU
    static constexpr float InvCellSize = 1.0f / CellSizeUU;

    FWW3SpatialHashGrid()
    {
        CellHead.Init(INDEX_NONE, TotalCells);
        ConfigureBounds(WorldMinUU, WorldMaxUU, WorldMinUU, WorldMaxUU);
    }

    /** Reconfigures dynamic spatial hash bounds (defaults to -24000..+24000 on both axes). Zero heap allocations. */
    void ConfigureBounds(float InMinX, float InMaxX, float InMinY, float InMaxY)
    {
        BoundsMinXUU = FMath::Min(InMinX, InMaxX - 1.f);
        BoundsMaxXUU = FMath::Max(InMaxX, BoundsMinXUU + 1.f);
        BoundsMinYUU = FMath::Min(InMinY, InMaxY - 1.f);
        BoundsMaxYUU = FMath::Max(InMaxY, BoundsMinYUU + 1.f);
        InvCellSizeX = static_cast<float>(GridDim) / (BoundsMaxXUU - BoundsMinXUU);
        InvCellSizeY = static_cast<float>(GridDim) / (BoundsMaxYUU - BoundsMinYUU);
    }

    void Reset(int32 ExpectedCapacity)
    {
        FMemory::Memset(CellHead.GetData(), 0xFF, TotalCells * sizeof(int32));
        if (NextInCell.Num() < ExpectedCapacity)
        {
            NextInCell.SetNumUninitialized(ExpectedCapacity);
        }
        EntryCount = 0;
    }

    FORCEINLINE int32 ClampCoordX(float WorldX) const
    {
        const int32 C = FMath::FloorToInt((WorldX - BoundsMinXUU) * InvCellSizeX);
        return FMath::Clamp(C, 0, GridDim - 1);
    }

    FORCEINLINE int32 ClampCoordY(float WorldY) const
    {
        const int32 C = FMath::FloorToInt((WorldY - BoundsMinYUU) * InvCellSizeY);
        return FMath::Clamp(C, 0, GridDim - 1);
    }

    FORCEINLINE int32 ClampCoord(float WorldCoord) const
    {
        return ClampCoordX(WorldCoord);
    }

    FORCEINLINE void Insert(int32 EntryIndex, float WorldX, float WorldY)
    {
        if (EntryIndex >= NextInCell.Num())
        {
            NextInCell.SetNumUninitialized(EntryIndex + 256);
        }
        const int32 CX = ClampCoordX(WorldX);
        const int32 CY = ClampCoordY(WorldY);
        const int32 CellIdx = CY * GridDim + CX;
        NextInCell[EntryIndex] = CellHead[CellIdx];
        CellHead[CellIdx] = EntryIndex;
        ++EntryCount;
    }

    /** Visits every entry in cells overlapping the AABB [X-R, X+R] x [Y-R, Y+R].
     *  Callback signature: bool(int32 EntryIndex) — return false to stop early. */
    template <typename TVisitor>
    FORCEINLINE void QueryRadius(float WorldX, float WorldY, float RadiusUU, TVisitor&& Visitor) const
    {
        const int32 MinX = ClampCoordX(WorldX - RadiusUU);
        const int32 MaxX = ClampCoordX(WorldX + RadiusUU);
        const int32 MinY = ClampCoordY(WorldY - RadiusUU);
        const int32 MaxY = ClampCoordY(WorldY + RadiusUU);

        for (int32 CY = MinY; CY <= MaxY; ++CY)
        {
            const int32 RowOffset = CY * GridDim;
            for (int32 CX = MinX; CX <= MaxX; ++CX)
            {
                int32 Idx = CellHead[RowOffset + CX];
                while (Idx != INDEX_NONE)
                {
                    if (!Visitor(Idx))
                    {
                        return;
                    }
                    Idx = NextInCell[Idx];
                }
            }
        }
    }

    int32 GetEntryCount() const { return EntryCount; }
    float GetBoundsMinX() const { return BoundsMinXUU; }
    float GetBoundsMaxX() const { return BoundsMaxXUU; }
    float GetBoundsMinY() const { return BoundsMinYUU; }
    float GetBoundsMaxY() const { return BoundsMaxYUU; }

private:
    TArray<int32> CellHead;
    TArray<int32> NextInCell;
    int32 EntryCount = 0;
    float BoundsMinXUU = WorldMinUU;
    float BoundsMaxXUU = WorldMaxUU;
    float BoundsMinYUU = WorldMinUU;
    float BoundsMaxYUU = WorldMaxUU;
    float InvCellSizeX = InvCellSize;
    float InvCellSizeY = InvCellSize;
};
