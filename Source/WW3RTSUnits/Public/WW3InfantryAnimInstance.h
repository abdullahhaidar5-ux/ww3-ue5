#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "WW3InfantryAnimInstance.generated.h"

class UAnimSequence;

/** Loaded UE 5.8 Mannequin + custom kneel animation set shared across all infantry. */
USTRUCT()
struct WW3RTSUNITS_API FWW3InfantryAnimSet
{
    GENERATED_BODY()

    UPROPERTY() TObjectPtr<UAnimSequence> IdleADS = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> KneelIdle = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> Fire = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> Reload = nullptr;
    // Order: 0=Fwd, 1=FwdR, 2=Right, 3=BwdR, 4=Bwd, 5=BwdL, 6=Left, 7=FwdL
    UPROPERTY() TObjectPtr<UAnimSequence> Walk8[8] = {};
    UPROPERTY() TObjectPtr<UAnimSequence> Jog8[8] = {};
    UPROPERTY() TObjectPtr<UAnimSequence> Deaths[6] = {};
    UPROPERTY() TObjectPtr<UAnimSequence> HitReacts[4] = {};

    bool IsValid() const { return IdleADS != nullptr; }
};

/** Thread-safe POD snapshot copied from game thread to animation proxy each tick. */
struct FWW3InfantryAnimInput
{
    const UAnimSequence* IdleADS = nullptr;
    const UAnimSequence* KneelIdle = nullptr;
    const UAnimSequence* Fire = nullptr;
    const UAnimSequence* Reload = nullptr;
    const UAnimSequence* Walk8[8] = {};
    const UAnimSequence* Jog8[8] = {};
    const UAnimSequence* Deaths[6] = {};
    const UAnimSequence* HitReacts[4] = {};

    float SpeedCmPerSec = 0.f;
    float MoveAngleDeg = 0.f;
    float PhaseOffset = 0.f;
    bool bKneeling = false;
    bool bProne = false;
    bool bDead = false;
    int32 DeathIndex = 0;
    int32 HitReactIndex = 0;

    float FireTime = -1.f;
    float ReloadTime = -1.f;
    float HitReactTime = -1.f;
    float DeathTime = 0.f;
};

/**
 * Pure C++ FAnimInstanceProxy: evaluates Idle -> 8-way Walk -> 8-way Jog locomotion,
 * Kneel-in-cover stance, upper-body Fire/Reload/HitReact layered blend per bone (spine_01+),
 * and clamped 6-variant Death playback — zero AnimBlueprint graph required.
 */
struct FWW3InfantryAnimInstanceProxy : public FAnimInstanceProxy
{
    FWW3InfantryAnimInstanceProxy() = default;
    explicit FWW3InfantryAnimInstanceProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

    FWW3InfantryAnimInput Input;
    double LocoPhase = 0.0;
    double IdleTime = 0.0;
    float KneelAlpha = 0.f;

    TArray<float> UpperBodyWeights;
    uint16 CachedBoneSerial = 0xFFFF;

    virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
    virtual void Update(float DeltaSeconds) override;
    virtual bool Evaluate(FPoseContext& Output) override;

private:
    void RebuildUpperBodyMaskIfNeeded(const FBoneContainer& Bones);
    const UAnimSequence* PickDirectional(const UAnimSequence* const Arr[8], float AngleDeg) const;
    void SampleLooping(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const;
    void SampleClamped(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const;
};

/** Pure C++ AnimInstance subclass attached to pooled WW3 infantry USkeletalMeshComponents. */
UCLASS(Transient)
class WW3RTSUNITS_API UWW3InfantryAnimInstance : public UAnimInstance
{
    GENERATED_BODY()

public:
    UWW3InfantryAnimInstance();

    void SetAnimSet(const FWW3InfantryAnimSet& InSet);
    void ResetRuntimeState(float RandomPhaseOffset);
    void SetLocomotionState(float InSpeedCmPerSec, float InMoveAngleDeg, bool bInKneeling, bool bInProne);
    void TriggerFire();
    void TriggerReload();
    void TriggerHitReact(int32 Seed);
    void TriggerDeath(int32 VariantIdx);
    void ClearDeath();

    bool IsDead() const { return bDead; }

protected:
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return &Proxy; }
    virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override {}
    virtual void NativeUpdateAnimation(float DeltaSeconds) override;

private:
    friend struct FWW3InfantryAnimInstanceProxy;

    FWW3InfantryAnimInstanceProxy Proxy;

    UPROPERTY(Transient) FWW3InfantryAnimSet AnimSet;

    float SpeedCmPerSec = 0.f;
    float MoveAngleDeg = 0.f;
    float PhaseOffset = 0.f;
    bool bKneeling = false;
    bool bProne = false;
    bool bDead = false;
    int32 DeathIndex = 0;
    int32 HitReactIndex = 0;

    float FireTime = -1.f;
    float ReloadTime = -1.f;
    float HitReactTime = -1.f;
    float DeathTime = 0.f;
};
