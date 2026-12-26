#include "WW3LockstepSubsystem.h"

void UWW3LockstepSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetSession(20261225LL);
}

void UWW3LockstepSubsystem::Deinitialize()
{
    PendingCommands.Reset();
    RegisteredTickables.Reset();
    OnFixedSimTick.Clear();
    OnLockstepChecksum.Clear();
    Super::Deinitialize();
}

void UWW3LockstepSubsystem::ResetSession(int64 Seed)
{
    // SplitMix64 seed conditioning to guarantee non-zero high-entropy initial state
    uint64 Z = static_cast<uint64>(Seed) + 0x9E3779B97F4A7C15ULL;
    Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
    RngState = (Z ^ (Z >> 31));
    if (RngState == 0ULL)
    {
        RngState = 0xD1B54A32D192ED03ULL;
    }

    CurrentTick = 0;
    NextSequenceId = 1;
    AccumulatorSec = 0.0;
    LastStateChecksum = FnvOffsetBasis;
    PendingCommands.Reset();
}

uint64 UWW3LockstepSubsystem::NextRandU64()
{
    uint64 X = RngState;
    X ^= X >> 12;
    X ^= X << 25;
    X ^= X >> 27;
    RngState = X;
    return X * 2685821657736338717ULL;
}

int32 UWW3LockstepSubsystem::NextRandRange(int32 MinInclusive, int32 MaxInclusive)
{
    if (MaxInclusive <= MinInclusive)
    {
        return MinInclusive;
    }
    const uint64 Span = static_cast<uint64>(MaxInclusive - MinInclusive) + 1ULL;
    return MinInclusive + static_cast<int32>(NextRandU64() % Span);
}

float UWW3LockstepSubsystem::NextRandFloat01()
{
    // 24-bit deterministic mantissa fraction [0, 1)
    const uint32 Bits = static_cast<uint32>(NextRandU64() >> 40) & 0x00FFFFFFu;
    return static_cast<float>(Bits) / static_cast<float>(0x01000000u);
}

float UWW3LockstepSubsystem::NextRandFloatRange(float Min, float Max)
{
    if (Max <= Min)
    {
        return Min;
    }
    return Min + NextRandFloat01() * (Max - Min);
}

void UWW3LockstepSubsystem::RegisterSimTickable(IWW3SimTickable* Tickable)
{
    if (Tickable && !RegisteredTickables.Contains(Tickable))
    {
        RegisteredTickables.Add(Tickable);
    }
}

void UWW3LockstepSubsystem::UnregisterSimTickable(IWW3SimTickable* Tickable)
{
    if (Tickable)
    {
        RegisteredTickables.Remove(Tickable);
    }
}

void UWW3LockstepSubsystem::DispatchFixedSimTick(uint32 TickNumber, int32 FixedDtMs)
{
    for (IWW3SimTickable* Tickable : RegisteredTickables)
    {
        if (Tickable)
        {
            Tickable->OnSimTick(TickNumber, FixedDtMs, *this);
        }
    }
    OnFixedSimTick.Broadcast(TickNumber, FixedDtMs);
}

void UWW3LockstepSubsystem::PublishChecksum(uint32 TickNumber, uint64 InChecksum)
{
    LastStateChecksum = InChecksum;
    OnLockstepChecksum.Broadcast(TickNumber, InChecksum);
}

void UWW3LockstepSubsystem::EnqueueCommand(const FWW3LockstepCommand& Cmd)
{
    FWW3LockstepCommand Stamped = Cmd;
    if (Stamped.ExecuteTick <= CurrentTick)
    {
        Stamped.ExecuteTick = CurrentTick + InputDelayTicks;
    }
    Stamped.SequenceId = NextSequenceId++;
    Stamped.UnitIds.Sort();
    PendingCommands.Add(MoveTemp(Stamped));
}

void UWW3LockstepSubsystem::PopCommandsForTick(uint32 TickNumber, TArray<FWW3LockstepCommand>& OutCommands)
{
    OutCommands.Reset();
    for (int32 i = PendingCommands.Num() - 1; i >= 0; --i)
    {
        if (PendingCommands[i].ExecuteTick <= TickNumber)
        {
            OutCommands.Add(MoveTemp(PendingCommands[i]));
            PendingCommands.RemoveAtSwap(i, EAllowShrinking::No);
        }
    }
    // Canonical deterministic ordering across all 8 lockstep clients
    OutCommands.Sort([](const FWW3LockstepCommand& A, const FWW3LockstepCommand& B)
    {
        if (A.ExecuteTick != B.ExecuteTick) return A.ExecuteTick < B.ExecuteTick;
        if (A.PlayerId != B.PlayerId) return A.PlayerId < B.PlayerId;
        return A.SequenceId < B.SequenceId;
    });
}

int32 UWW3LockstepSubsystem::ConsumeFixedSteps(float FrameDeltaSeconds)
{
    const double ClampedDt = FMath::Clamp(static_cast<double>(FrameDeltaSeconds), 0.0, 0.20);
    AccumulatorSec += ClampedDt;
    int32 Steps = 0;
    while (AccumulatorSec >= FixedStepSec && Steps < MaxSubstepsPerFrame)
    {
        AccumulatorSec -= FixedStepSec;
        ++Steps;
    }
    return Steps;
}
