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

    FORCEINLINE int32 ClampCoord(float WorldCoord) const
    {
        const int32 C = FMath::FloorToInt((WorldCoord - WorldMinUU) * InvCellSize);
        return FMath::Clamp(C, 0, GridDim - 1);
    }

    FORCEINLINE void Insert(int32 EntryIndex, float WorldX, float WorldY)
    {
        if (EntryIndex >= NextInCell.Num())
        {
            NextInCell.SetNumUninitialized(EntryIndex + 256);
        }
        const int32 CX = ClampCoord(WorldX);
        const int32 CY = ClampCoord(WorldY);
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
        const int32 MinX = ClampCoord(WorldX - RadiusUU);
        const int32 MaxX = ClampCoord(WorldX + RadiusUU);
        const int32 MinY = ClampCoord(WorldY - RadiusUU);
        const int32 MaxY = ClampCoord(WorldY + RadiusUU);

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

private:
    TArray<int32> CellHead;
    TArray<int32> NextInCell;
    int32 EntryCount = 0;
};
