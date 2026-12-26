#pragma once

#include "CoreMinimal.h"
#include "WW3MassFragments.h"
#include "WW3MapBounds.generated.h"

/** Authoritative bridge corridor geometry shared across Pathfinding, Mass ECS, and Territory. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3BridgeCorridor
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") FName CorridorId = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") FWW3FixedVec2 StartMm;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") FWW3FixedVec2 EndMm;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int32 HalfWidthMm = 7000;  // 700 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int32 DeckHeightMm = 2600; // 260 UU

    FORCEINLINE FVector2D StartUU() const
    {
        return FVector2D(static_cast<float>(StartMm.Xmm) * 0.1f, static_cast<float>(StartMm.Ymm) * 0.1f);
    }

    FORCEINLINE FVector2D EndUU() const
    {
        return FVector2D(static_cast<float>(EndMm.Xmm) * 0.1f, static_cast<float>(EndMm.Ymm) * 0.1f);
    }

    FORCEINLINE float HalfWidthUU() const { return static_cast<float>(HalfWidthMm) * 0.1f; }
    FORCEINLINE float DeckZUU() const     { return static_cast<float>(DeckHeightMm) * 0.1f; }
};

/** Single source of truth for map coordinates across SpatialHash, Pathfinding, FoW, Territory, AI, and Minimap. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3MapBounds
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") FName MapId = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int64 MinXmm = -240000; // -24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int64 MaxXmm =  240000; // +24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int64 MinYmm = -240000; // -24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int64 MaxYmm =  240000; // +24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") bool bHasWater = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") int32 WaterSurfaceZmm = -1200;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") TArray<FWW3BridgeCorridor> Bridges;

    FORCEINLINE int64 WidthMm() const  { return FMath::Max<int64>(1, MaxXmm - MinXmm); }
    FORCEINLINE int64 HeightMm() const { return FMath::Max<int64>(1, MaxYmm - MinYmm); }

    FORCEINLINE FVector2D MinUU() const
    {
        return FVector2D(static_cast<float>(MinXmm) * 0.1f, static_cast<float>(MinYmm) * 0.1f);
    }

    FORCEINLINE FVector2D MaxUU() const
    {
        return FVector2D(static_cast<float>(MaxXmm) * 0.1f, static_cast<float>(MaxYmm) * 0.1f);
    }

    FORCEINLINE FVector2D ExtentUU() const
    {
        return FVector2D(static_cast<float>(WidthMm()) * 0.1f, static_cast<float>(HeightMm()) * 0.1f);
    }

    FORCEINLINE FWW3FixedVec2 ClampFixedPos(const FWW3FixedVec2& Pos) const
    {
        return FWW3FixedVec2(
            FMath::Clamp<int64>(Pos.Xmm, MinXmm, MaxXmm),
            FMath::Clamp<int64>(Pos.Ymm, MinYmm, MaxYmm)
        );
    }
};
