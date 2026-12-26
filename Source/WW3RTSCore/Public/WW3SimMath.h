#pragma once

#include "CoreMinimal.h"
#include "WW3MassFragments.h"

/** Deterministic fixed-point math (millimeters + 4096-unit circle, quarter-wave 1024-entry integer LUT).
 *  Zero platform-dependent floating-point transcendentals (Sin/Cos/Atan2) in simulation logic. */
namespace WW3SimMath
{
    static constexpr int32 Scale1000 = 1000;           // 1.0 = 1000
    static constexpr int32 AngleUnitsPerCircle = 4096; // 0..4095 wraps cleanly with & 4095
    static constexpr int32 AngleMask = 4095;

    WW3RTSCORE_API int32 Sin1000(int32 Angle4096);
    WW3RTSCORE_API int32 Cos1000(int32 Angle4096);
    WW3RTSCORE_API int32 Atan2_4096(int64 DyMm, int64 DxMm);
    WW3RTSCORE_API int32 DeltaAngle4096(int32 FromAngle, int32 ToAngle);
    WW3RTSCORE_API FWW3FixedVec2 StepTowardMm(const FWW3FixedVec2& Current, const FWW3FixedVec2& Goal, int64 MaxStepMm);
    WW3RTSCORE_API int32 DotNorm1000(int64 Ax, int64 Ay, int64 Bx, int64 By);

    FORCEINLINE int32 WrapAngle4096(int32 Angle4096)
    {
        return Angle4096 & AngleMask;
    }

    FORCEINLINE int32 MoveAngleToward4096(int32 CurrentAngle, int32 TargetAngle, int32 MaxStep4096)
    {
        if (MaxStep4096 <= 0) return WrapAngle4096(CurrentAngle);
        const int32 Diff = DeltaAngle4096(CurrentAngle, TargetAngle);
        const int32 Step = FMath::Clamp(Diff, -MaxStep4096, MaxStep4096);
        return WrapAngle4096(CurrentAngle + Step);
    }

    /** Boundary conversion helpers for spawn/presentation layers only (not used inside sim math). */
    FORCEINLINE int32 DegreesToAngle4096(float Degrees)
    {
        const int32 Raw = FMath::RoundToInt(static_cast<double>(Degrees) * (static_cast<double>(AngleUnitsPerCircle) / 360.0));
        return Raw & AngleMask;
    }

    FORCEINLINE float Angle4096ToDegrees(int32 Angle4096)
    {
        return static_cast<float>(Angle4096 & AngleMask) * (360.0f / static_cast<float>(AngleUnitsPerCircle));
    }
}
