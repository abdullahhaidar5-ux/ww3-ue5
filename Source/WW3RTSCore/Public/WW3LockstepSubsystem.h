#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3MassFragments.h"
#include "WW3LockstepSubsystem.generated.h"

/** Deterministic player/AI command stamped to an exact lockstep simulation tick (8-player ready). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3LockstepCommand
{
    GENERATED_BODY()

    UPROPERTY() uint32 ExecuteTick = 0;
    UPROPERTY() uint8 PlayerId = 0;
    UPROPERTY() uint32 SequenceId = 0;
    UPROPERTY() EWW3MassOrderType OrderType = EWW3MassOrderType::Move;
    UPROPERTY() FWW3FixedVec2 TargetFixedPos;
    UPROPERTY() uint32 TargetUnitId = 0;
    UPROPERTY() TArray<uint32> UnitIds;
    UPROPERTY() bool bAppendToQueue = false;
};

class UWW3LockstepSubsystem;

/** Implemented by every deterministic world subsystem ticked by UWW3LockstepSubsystem at fixed 20Hz (50ms). */
class WW3RTSCORE_API IWW3SimTickable
{
public:
    virtual ~IWW3SimTickable() = default;
    virtual void OnSimTick(uint32 TickNumber, int32 FixedDtMs, UWW3LockstepSubsystem& Lockstep) = 0;
    virtual uint64 ComputeSimChecksum(uint64 RunningHash) const = 0;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3FixedSimTick, uint32 /*TickNumber*/, int32 /*FixedDtMs*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3LockstepChecksum, uint32 /*TickNumber*/, uint64 /*StateChecksum*/);

/** 8-Player Deterministic Lockstep Simulation Coordinator:
 *  - Owns the canonical XorShift64* deterministic PRNG (zero FMath::Rand usage)
 *  - Fixed-timestep 20 Hz lockstep accumulator (50ms/tick) with deterministic command sorting
 *  - Computes 64-bit FNV-1a world-state checksums for desync detection & parity verification. */
UCLASS()
class WW3RTSCORE_API UWW3LockstepSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr double FixedStepSec = 1.0 / 20.0; // 20 Hz deterministic lockstep ticks
    static constexpr int32 FixedStepMs = 50;
    static constexpr int32 MaxSubstepsPerFrame = 4;

    FOnWW3FixedSimTick OnFixedSimTick;
    FOnWW3LockstepChecksum OnLockstepChecksum;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Resets simulation tick, PRNG seed, and pending command buffer. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Lockstep")
    void ResetSession(int64 Seed = 20261225LL);

    /** Deterministic XorShift64* RNG — strictly replaces FMath::Rand in gameplay code. */
    uint64 NextRandU64();
    uint32 NextRandU32() { return static_cast<uint32>(NextRandU64() >> 32); }
    int32 NextRandRange(int32 MinInclusive, int32 MaxInclusive);
    float NextRandFloat01();
    float NextRandFloatRange(float Min, float Max);

    void RegisterSimTickable(IWW3SimTickable* Tickable);
    void UnregisterSimTickable(IWW3SimTickable* Tickable);
    void DispatchFixedSimTick(uint32 TickNumber, int32 FixedDtMs = FixedStepMs);
    void PublishChecksum(uint32 TickNumber, uint64 InChecksum);

    /** Enqueues a lockstep order to execute on TargetTick (defaults to CurrentTick + InputDelayTicks). */
    void EnqueueCommand(const FWW3LockstepCommand& Cmd);

    /** Consumes all commands scheduled for TickNumber in canonical (PlayerId, SequenceId) order. */
    void PopCommandsForTick(uint32 TickNumber, TArray<FWW3LockstepCommand>& OutCommands);

    /** Advances fixed-step accumulator and returns how many deterministic simulation ticks to execute this frame. */
    int32 ConsumeFixedSteps(float FrameDeltaSeconds);

    void AdvanceTickCounter() { ++CurrentTick; }

    uint32 GetCurrentTick() const { return CurrentTick; }
    uint64 GetRngState() const { return RngState; }
    uint64 GetLastChecksum() const { return LastStateChecksum; }
    void SetLastChecksum(uint64 InChecksum) { LastStateChecksum = InChecksum; }

    /** FNV-1a 64-bit mixing helper for deterministic state checksums. */
    static FORCEINLINE uint64 HashMix64(uint64 Hash, uint64 Value)
    {
        Hash ^= Value;
        Hash *= 1099511628211ULL;
        return Hash;
    }

    static constexpr uint64 FnvOffsetBasis = 14695981039346656037ULL;

private:
    uint64 RngState = 0x9E3779B97F4A7C15ULL;
    uint32 CurrentTick = 0;
    uint32 NextSequenceId = 1;
    uint32 InputDelayTicks = 1;
    double AccumulatorSec = 0.0;
    uint64 LastStateChecksum = 0;

    TArray<FWW3LockstepCommand> PendingCommands;
    TArray<IWW3SimTickable*> RegisteredTickables;
};
