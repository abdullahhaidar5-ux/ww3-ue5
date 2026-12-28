#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "WW3InfantryAnimInstance.generated.h"

class UAnimSequence;

/** Per-soldier stationary watch stance archetype so squads never look like frozen standing clones. */
UENUM()
enum class EWW3InfantryStanceArchetype : uint8
{
    StandingReady    = 0,
    LowCrouchWatch   = 1,
    StandingAlertAim = 2
};

/** Loaded UE 5.8 Mannequin + CC0 Quaternius UAL + custom kneel/prone animation set shared across all infantry. */
USTRUCT()
struct WW3RTSUNITS_API FWW3InfantryAnimSet
{
    GENERATED_BODY()

    UPROPERTY() TObjectPtr<UAnimSequence> IdleADS = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> KneelIdle = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> PronePinned = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> CrouchIdle = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> CrouchFwd = nullptr;
    UPROPERTY() TObjectPtr<UAnimSequence> OverhandThrow = nullptr;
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
    const UAnimSequence* PronePinned = nullptr;
    const UAnimSequence* CrouchIdle = nullptr;
    const UAnimSequence* CrouchFwd = nullptr;
    const UAnimSequence* OverhandThrow = nullptr;
    const UAnimSequence* Fire = nullptr;
    const UAnimSequence* Reload = nullptr;
    const UAnimSequence* Walk8[8] = {};
    const UAnimSequence* Jog8[8] = {};
    const UAnimSequence* Deaths[6] = {};
    const UAnimSequence* HitReacts[4] = {};

    float SpeedCmPerSec = 0.f;
    float MoveAngleDeg = 0.f;
    float AimPitchDeg = 0.f;          // -45..+60 deg (+ = aiming UP at aircraft, - = aiming DOWN from hills)
    float PhaseOffset = 0.f;          // Normalized 0..1 per-soldier phase seed
    float PlayRateJitter = 1.f;       // 0.90..1.10 per-soldier tempo jitter
    float IdleYawBiasDeg = 0.f;       // -14..+14 deg subtle sector-watch yaw bias
    EWW3InfantryStanceArchetype StanceArchetype = EWW3InfantryStanceArchetype::StandingReady;

    bool bKneeling = false;
    bool bProne = false;
    bool bDead = false;
    bool bDisableWeaponIK = false;    // True for unarmed ambient civilians
    int32 DeathIndex = 0;
    int32 HitReactIndex = 0;

    float FireTime = -1.f;
    float ReloadTime = -1.f;
    float HitReactTime = -1.f;
    float ThrowTime = -1.f;
    float DeathTime = 0.f;
};

/**
 * Pure C++ FAnimInstanceProxy: evaluates Idle -> 8-way Walk -> 8-way Jog locomotion,
 * per-soldier stance variation (StandingReady / LowCrouchWatch / StandingAlertAim) with
 * procedural spine_02/head look-around micro-sway, asymmetric one-knee tactical kneel in cover
 * or crouch-walk when moving, rapid full-body flat-on-belly Prone when Pinned!, upper-body
 * rifle Fire/Reload/HitReact/OverhandThrow layers, two-bone left-hand weapon IK, and clamped Death.
 */
struct FWW3InfantryAnimInstanceProxy : public FAnimInstanceProxy
{
    FWW3InfantryAnimInstanceProxy() = default;
    explicit FWW3InfantryAnimInstanceProxy(UAnimInstance* InInstance) : FAnimInstanceProxy(InInstance) {}

    // Shared exact weapon_r grip offset on hand_r (computed from MF_Rifle_Idle_ADS)
    static constexpr float WeaponRelLocX = -2.033f;
    static constexpr float WeaponRelLocY =  1.456f;
    static constexpr float WeaponRelLocZ = -1.498f;
    static constexpr float WeaponRelRotP = -1.946f;
    static constexpr float WeaponRelRotY = 155.923f;
    static constexpr float WeaponRelRotR = 19.465f;

    FWW3InfantryAnimInput Input;
    double LocoPhase = 0.0;
    double IdleTime = 0.0;
    float CrouchAlpha = 0.f;
    float ProneAlpha = 0.f;
    float SprintAlpha = 0.f;
    float SmoothedAimPitchDeg = 0.f;
    float IdleSwayBlend = 1.f;

    TArray<float> UpperBodyWeights;
    uint16 CachedBoneSerial = 0xFFFF;
    FCompactPoseBoneIndex PelvisIdx    = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex Spine02Idx   = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex HeadIdx      = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex UpperArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex UpperArmRIdx = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex LowerArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex HandLIdx     = FCompactPoseBoneIndex(INDEX_NONE);
    FCompactPoseBoneIndex HandRIdx     = FCompactPoseBoneIndex(INDEX_NONE);

    virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override;
    virtual void Update(float DeltaSeconds) override;
    virtual bool Evaluate(FPoseContext& Output) override;

private:
    void RebuildBoneCacheIfNeeded(const FBoneContainer& Bones);
    const UAnimSequence* PickDirectional(const UAnimSequence* const Arr[8], float AngleDeg) const;
    void SampleLooping(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const;
    void SampleClamped(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const;
    void ApplyIdleVariationAndSway(FPoseContext& Output) const;
    void ApplySprintLeanAndAimPitch(FPoseContext& Output) const;
    void ApplyProceduralProneFallback(FPoseContext& Output, float Alpha) const;
    void ApplyLeftHandWeaponIK(FPoseContext& Output, float Weight) const;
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
    void ConfigureSoldierVariation(
        float InNormalizedPhaseOffset,
        float InPlayRateJitter,
        float InIdleYawBiasDeg,
        EWW3InfantryStanceArchetype InStanceArchetype);
    void SetLocomotionState(float InSpeedCmPerSec, float InMoveAngleDeg, bool bInKneeling, bool bInProne);
    void SetAimPitch(float InAimPitchDeg);
    void SetDisableWeaponIK(bool bDisable) { bDisableWeaponIK = bDisable; }
    void TriggerFire();
    void TriggerReload();
    void TriggerThrow();
    void TriggerHitReact(int32 Seed);
    void TriggerDeath(int32 VariantIdx);
    void TriggerDeath(int32 VariantIdx, const FVector& LocalHitDir);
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
    float AimPitchDeg = 0.f;
    float PhaseOffset = 0.f;
    float PlayRateJitter = 1.f;
    float IdleYawBiasDeg = 0.f;
    EWW3InfantryStanceArchetype StanceArchetype = EWW3InfantryStanceArchetype::StandingReady;

    bool bKneeling = false;
    bool bProne = false;
    bool bDead = false;
    bool bDisableWeaponIK = false;
    int32 DeathIndex = 0;
    int32 HitReactIndex = 0;

    float FireTime = -1.f;
    float ReloadTime = -1.f;
    float ThrowTime = -1.f;
    float HitReactTime = -1.f;
    float DeathTime = 0.f;
};
