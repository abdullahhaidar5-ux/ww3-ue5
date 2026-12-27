#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "WW3CoreTypes.h"
#include "WW3MassFragments.generated.h"

class AActor;

/** Deterministic 64-bit fixed-point 2D coordinate (millimeters: 1 UU = 10 mm).
 *  Guarantees bit-identical movement & distances across all clients for 8-player lockstep. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3FixedVec2
{
    GENERATED_BODY()

    static constexpr int64 MmPerUU = 10;

    UPROPERTY() int64 Xmm = 0;
    UPROPERTY() int64 Ymm = 0;

    FWW3FixedVec2() = default;
    FWW3FixedVec2(int64 InXmm, int64 InYmm) : Xmm(InXmm), Ymm(InYmm) {}

    static FWW3FixedVec2 FromWorld(const FVector& WorldPos)
    {
        return FWW3FixedVec2(
            FMath::RoundToInt64(static_cast<double>(WorldPos.X) * static_cast<double>(MmPerUU)),
            FMath::RoundToInt64(static_cast<double>(WorldPos.Y) * static_cast<double>(MmPerUU))
        );
    }

    FVector ToWorld(float Z = 0.f) const
    {
        return FVector(
            static_cast<float>(Xmm) / static_cast<float>(MmPerUU),
            static_cast<float>(Ymm) / static_cast<float>(MmPerUU),
            Z
        );
    }

    int64 DistSqMm(const FWW3FixedVec2& Other) const
    {
        const int64 Dx = Xmm - Other.Xmm;
        const int64 Dy = Ymm - Other.Ymm;
        return Dx * Dx + Dy * Dy;
    }

    /** Deterministic integer square root (floor) for exact lockstep distance calculations. */
    static int64 ISqrt64(int64 Value)
    {
        if (Value <= 0) return 0;
        uint64 N = static_cast<uint64>(Value);
        uint64 X = N;
        uint64 Y = (X + 1ULL) >> 1;
        while (Y < X)
        {
            X = Y;
            Y = (X + N / X) >> 1;
        }
        return static_cast<int64>(X);
    }

    int64 DistMm(const FWW3FixedVec2& Other) const
    {
        return ISqrt64(DistSqMm(Other));
    }

    FORCEINLINE bool operator==(const FWW3FixedVec2& Other) const { return Xmm == Other.Xmm && Ymm == Other.Ymm; }
    FORCEINLINE bool operator!=(const FWW3FixedVec2& Other) const { return !(*this == Other); }
};

/** Unit class categories driving tiered 3D meshes, directional armor, and weapon matchups. */
UENUM(BlueprintType)
enum class EWW3MassUnitClass : uint8
{
    Infantry     = 0,
    LightVehicle = 1,
    HeavyArmor   = 2,
    Artillery    = 3,
    Aircraft     = 4
};

/** Tactical order issued to a Mass combat unit (numeric values 0..6 frozen for compatibility). */
UENUM(BlueprintType)
enum class EWW3MassOrderType : uint8
{
    Idle            = 0,
    Move            = 1,
    AttackMove      = 2,
    AttackTarget    = 3,
    Guard           = 4,
    Dugout          = 5,
    Retreat         = 6,
    VacateDugout    = 7,
    ForceFireGround = 8,
    ReverseMove     = 9,
    Patrol          = 10,
    Scatter         = 11
};

/** Tag identifying all active WW3 Mass combat units. */
USTRUCT()
struct WW3RTSCORE_API FWW3UnitTag : public FMassTag
{
    GENERATED_BODY()
};

/** Tag marking entities pending deferred destruction (excluded from live sim queries). */
USTRUCT()
struct WW3RTSCORE_API FWW3DeadTag : public FMassTag
{
    GENERATED_BODY()
};

/** Tag for static non-ticking building/town proxies sharing the unified SpatialHash & combat pipeline. */
USTRUCT()
struct WW3RTSCORE_API FWW3StaticStructureTag : public FMassTag
{
    GENERATED_BODY()
};

/** Identity, archetype, and tiered 3D LOD metadata. */
USTRUCT()
struct WW3RTSCORE_API FWW3UnitIdentityFragment : public FMassFragment
{
    GENERATED_BODY()

    uint32 DeterministicId = 0;
    FName FactionKey = NAME_None;
    FName UnitKey = NAME_None;
    EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
    uint8 MeshArchetypeIdx = 0;
    uint8 CurrentLOD = 2; // 0 = Close Skeletal/Articulated, 1 = Mid VAT Static, 2 = Far ISM
};

/** Deterministic spatial transform, heading, turret yaw, and kinematic velocity. */
USTRUCT()
struct WW3RTSCORE_API FWW3TransformFragment : public FMassFragment
{
    GENERATED_BODY()

    FWW3FixedVec2 FixedPos;
    FWW3FixedVec2 VelocityMmPerSec;
    FVector WorldPos = FVector::ZeroVector;
    FVector2D Velocity = FVector2D::ZeroVector;
    int32 Yaw4096 = 0;
    int32 TurretYaw4096 = 0;
    int32 MaxSpeedMmPerSec = 4500;
    uint32 LastMoveTick = 0; // 1-based sim tick when unit last displaced (0 = never moved)
    float YawDeg = 0.f;
    float TurretYawDeg = 0.f;
    float RadiusUU = 55.f;
    float MoveSpeedUU = 450.f;
    float VisualScale = 1.f;
    float AnimPhase = 0.f;
};

/** Health and directional armor (Front / Side / Rear) for CoH3 / Modern Warfare realism. */
USTRUCT()
struct WW3RTSCORE_API FWW3HealthFragment : public FMassFragment
{
    GENERATED_BODY()

    float HP = 150.f;
    float MaxHP = 150.f;
    float FrontArmorMult = 1.0f;  // Front arc multiplier
    float SideArmorMult  = 1.20f; // Flanking side arc multiplier
    float RearArmorMult  = 1.60f; // Rear penetration arc multiplier
    uint8 ArmorClass = 0;         // 0=Inf, 1=Light, 2=Heavy, 3=Air
    uint8 bAlive = 1;
    uint8 bAbandoned = 0;         // 1 = crew bailed out (can be re-crewed)
    uint8 CritFlags = 0;          // EWW3VehicleCritFlag bitmask
};

/** Combat stats, staggered targeting cadence, ammo supply, and ballistic fire state. */
USTRUCT()
struct WW3RTSCORE_API FWW3CombatFragment : public FMassFragment
{
    GENERATED_BODY()

    float Damage = 18.f;
    float RangeUU = 1900.f;
    float FireCooldownSec = 0.9f;
    float CooldownRemaining = 0.f;
    float SplashRadiusUU = 0.f;
    int32 Ammo = 12;
    int32 MaxAmmo = 12;
    uint8 WeaponClass = 0; // 0=Rifle/MG, 1=Autocannon, 2=AT/Tank, 3=Artillery/Rocket, 4=AA
    uint32 TargetDeterministicId = 0;
    uint32 NextTargetScanTick = 0;
    float MuzzleFlashTimer = 0.f;
};

/** Faction ownership, morale doctrine, supply connectivity, and player selection flags. */
USTRUCT()
struct WW3RTSCORE_API FWW3FactionFragment : public FMassFragment
{
    GENERATED_BODY()

    int32 TeamId = 0;
    EWW3MoraleDoctrine MoraleDoctrine = EWW3MoraleDoctrine::Professional;
    uint8 bInSupplyArea = 1;
    uint8 bSelected = 0;
    uint8 bInDugout = 0;
    uint8 CoverLevel = 0; // EWW3CoverLevel
};

/** Morale, suppression, veterancy, and Zealous fervor state (Zealous NEVER routs). */
USTRUCT()
struct WW3RTSCORE_API FWW3MoraleFragment : public FMassFragment
{
    GENERATED_BODY()

    float Morale01 = 1.0f;
    float Suppression01 = 0.0f;
    float FervorDamageBonus = 0.0f;
    uint8 bRouting = 0;
    uint8 VeterancyRank = 0;
    uint16 Kills = 0;
};

/** Active player or AI tactical order. */
USTRUCT()
struct WW3RTSCORE_API FWW3OrderFragment : public FMassFragment
{
    GENERATED_BODY()

    EWW3MassOrderType OrderType = EWW3MassOrderType::Idle;
    FWW3FixedVec2 GoalFixedPos;
    FVector GoalWorldPos = FVector::ZeroVector;
    uint32 TargetDeterministicId = 0;
    uint8 bGoalReached = 1;
};

/** Zero-allocation inline queued order entry for Shift+RMB waypoint queueing. */
USTRUCT()
struct WW3RTSCORE_API FWW3QueuedOrder
{
    GENERATED_BODY()

    EWW3MassOrderType OrderType = EWW3MassOrderType::Idle;
    FWW3FixedVec2 GoalFixedPos;
    uint32 TargetDeterministicId = 0;
};

/** 8-slot inline ring buffer of queued tactical orders per Mass entity (zero heap alloc). */
USTRUCT()
struct WW3RTSCORE_API FWW3OrderQueueFragment : public FMassFragment
{
    GENERATED_BODY()

    static constexpr int32 MaxQueuedOrders = 8;

    FWW3QueuedOrder Queue[MaxQueuedOrders];
    uint8 Head = 0;
    uint8 Count = 0;

    FORCEINLINE bool IsEmpty() const { return Count == 0; }
    FORCEINLINE void Clear() { Head = 0; Count = 0; }

    FORCEINLINE bool Push(const FWW3QueuedOrder& Entry)
    {
        if (Count >= MaxQueuedOrders) return false;
        const uint8 Slot = static_cast<uint8>((Head + Count) % MaxQueuedOrders);
        Queue[Slot] = Entry;
        ++Count;
        return true;
    }

    FORCEINLINE bool Pop(FWW3QueuedOrder& OutEntry)
    {
        if (Count == 0) return false;
        OutEntry = Queue[Head];
        Head = static_cast<uint8>((Head + 1) % MaxQueuedOrders);
        --Count;
        return true;
    }
};

/** Client-only LOD & PerInstanceCustomData fragment (excluded from lockstep FNV-1a checksum). */
USTRUCT()
struct WW3RTSCORE_API FWW3RenderLODFragment : public FMassFragment
{
    GENERATED_BODY()

    float CustomData[4] = { 0.f, 0.f, 0.f, 1.f }; // [0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash, [3]=HP01
    uint8 bVisibleToLocalTeam = 1;
    uint8 ResolvedLOD = 2; // 0=Close, 1=Mid, 2=Far (maps to 1-indexed ForcedLodModel = ResolvedLOD + 1)
};

/** Links a static non-ticking building/town proxy actor to a Mass spatial entity. */
USTRUCT()
struct WW3RTSCORE_API FWW3ActorProxyFragment : public FMassFragment
{
    GENERATED_BODY()

    TWeakObjectPtr<AActor> ProxyActor;
    EWW3SimEntityKind Kind = EWW3SimEntityKind::Building;
    int32 TownOrSiteId = INDEX_NONE;
};

/** Pure deterministic fixed-point kinematics contract fragment (forward-compatible W1 contract). */
USTRUCT()
struct WW3RTSCORE_API FWW3DeterministicKinematicsFragment : public FMassFragment
{
    GENERATED_BODY()

    FWW3FixedVec2 FixedPos;
    FWW3FixedVec2 VelocityMmPerSec;
    int32 Yaw4096 = 0;
    int32 TurretYaw4096 = 0;
    int32 RadiusMm = 550;
    int32 MaxSpeedMmPerSec = 4500;
    int32 AccelMmPerSecSq = 18000;
    int32 TurnRate4096PerSec = 2400;
};

/** Client-only visual presentation contract fragment (excluded from lockstep checksum). */
USTRUCT()
struct WW3RTSCORE_API FWW3PresentationFragment : public FMassFragment
{
    GENERATED_BODY()

    FVector RenderWorldPos = FVector::ZeroVector;
    float RenderYawDeg = 0.f;
    float RenderTurretYawDeg = 0.f;
    float VisualScale = 1.f;
    float AnimPhase = 0.f;
    float MuzzleFlashTimer = 0.f;
    uint8 CurrentLOD = 2;
    uint8 bVisibleToLocalTeam = 1;
};
