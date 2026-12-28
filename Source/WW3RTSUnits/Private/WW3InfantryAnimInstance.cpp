#include "WW3InfantryAnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/Skeleton.h"
#include "AnimationRuntime.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "ReferenceSkeleton.h"
#include "TwoBoneIK.h"

namespace
{
    constexpr float kWalkSpeedRef = 175.f;
    constexpr float kJogSpeedRef  = 460.f;
    constexpr float kSprintThreshold = 380.f;
    constexpr float kIdleThreshold = 14.f;
    constexpr float kUpperBodyBlendOutSec = 0.12f;
    constexpr float kProneBlendDurationSec = 0.18f;
}

UWW3InfantryAnimInstance::UWW3InfantryAnimInstance()
{
    bUseMultiThreadedAnimationUpdate = false;
}

void UWW3InfantryAnimInstance::SetAnimSet(const FWW3InfantryAnimSet& InSet)
{
    AnimSet = InSet;
}

void UWW3InfantryAnimInstance::ResetRuntimeState(float RandomPhaseOffset)
{
    SpeedCmPerSec = 0.f;
    MoveAngleDeg = 0.f;
    AimPitchDeg = 0.f;
    PhaseOffset = FMath::Frac(FMath::Abs(RandomPhaseOffset));
    PlayRateJitter = 1.f;
    IdleYawBiasDeg = 0.f;
    StanceArchetype = EWW3InfantryStanceArchetype::StandingReady;
    bKneeling = false;
    bProne = false;
    bDead = false;
    bDisableWeaponIK = false;
    DeathIndex = 0;
    HitReactIndex = 0;
    FireTime = -1.f;
    ReloadTime = -1.f;
    ThrowTime = -1.f;
    HitReactTime = -1.f;
    DeathTime = 0.f;
    Proxy.LocoPhase = RandomPhaseOffset;
    Proxy.IdleTime = RandomPhaseOffset;
    Proxy.CrouchAlpha = 0.f;
    Proxy.ProneAlpha = 0.f;
    Proxy.SprintAlpha = 0.f;
    Proxy.SmoothedAimPitchDeg = 0.f;
    Proxy.IdleSwayBlend = 1.f;
}

void UWW3InfantryAnimInstance::ConfigureSoldierVariation(
    float InNormalizedPhaseOffset,
    float InPlayRateJitter,
    float InIdleYawBiasDeg,
    EWW3InfantryStanceArchetype InStanceArchetype)
{
    PhaseOffset = FMath::Clamp(InNormalizedPhaseOffset, 0.f, 1.f);
    PlayRateJitter = FMath::Clamp(InPlayRateJitter, 0.90f, 1.10f);
    IdleYawBiasDeg = FMath::Clamp(InIdleYawBiasDeg, -14.f, 14.f);
    StanceArchetype = InStanceArchetype;

    // Seed desynchronized idle & locomotion clocks directly from normalized phase
    const double PhaseSec = static_cast<double>(PhaseOffset) * 7.5;
    Proxy.IdleTime = PhaseSec;
    Proxy.LocoPhase = PhaseSec * 0.5;
    // Start LowCrouchWatch soldiers already dropped smoothly into kneeling watch on spawn (no standing pop!)
    Proxy.CrouchAlpha = (StanceArchetype == EWW3InfantryStanceArchetype::LowCrouchWatch) ? 1.f : 0.f;
}

void UWW3InfantryAnimInstance::SetLocomotionState(float InSpeedCmPerSec, float InMoveAngleDeg, bool bInKneeling, bool bInProne)
{
    SpeedCmPerSec = FMath::Max(0.f, InSpeedCmPerSec);
    MoveAngleDeg = FRotator::NormalizeAxis(InMoveAngleDeg);
    bKneeling = bInKneeling;
    bProne = bInProne;
}

void UWW3InfantryAnimInstance::SetAimPitch(float InAimPitchDeg)
{
    AimPitchDeg = FMath::Clamp(InAimPitchDeg, -45.f, 60.f);
}

void UWW3InfantryAnimInstance::TriggerFire()
{
    if (!bDead && AnimSet.Fire)
    {
        FireTime = 0.f;
    }
}

void UWW3InfantryAnimInstance::TriggerReload()
{
    if (!bDead && AnimSet.Reload)
    {
        ReloadTime = 0.f;
    }
}

void UWW3InfantryAnimInstance::TriggerThrow()
{
    if (!bDead && AnimSet.OverhandThrow)
    {
        ThrowTime = 0.f;
        FireTime = -1.f;
    }
}

void UWW3InfantryAnimInstance::TriggerHitReact(int32 Seed)
{
    if (!bDead && AnimSet.HitReacts[0])
    {
        HitReactIndex = FMath::Abs(Seed) % 4;
        if (!AnimSet.HitReacts[HitReactIndex]) HitReactIndex = 0;
        HitReactTime = 0.f;
    }
}

void UWW3InfantryAnimInstance::TriggerDeath(int32 VariantIdx)
{
    if (!bDead)
    {
        bDead = true;
        DeathIndex = FMath::Abs(VariantIdx) % 6;
        if (!AnimSet.Deaths[DeathIndex]) DeathIndex = 0;
        DeathTime = 0.f;
        FireTime = -1.f;
        ReloadTime = -1.f;
        ThrowTime = -1.f;
        HitReactTime = -1.f;
    }
}

void UWW3InfantryAnimInstance::TriggerDeath(int32 VariantIdx, const FVector& LocalHitDir)
{
    if (bDead) return;
    int32 ChosenIdx = FMath::Abs(VariantIdx) % 3;
    if (!LocalHitDir.IsNearlyZero())
    {
        const FVector Dir2D = LocalHitDir.GetSafeNormal2D();
        if (!Dir2D.IsNearlyZero())
        {
            // Bullet traveling in +X (same direction soldier faces) hit from behind -> MM_Death_Back_01 (3)
            if (Dir2D.X > 0.45f)
            {
                ChosenIdx = 3;
            }
            else if (Dir2D.Y > 0.50f)
            {
                ChosenIdx = 4; // MM_Death_Left_01
            }
            else if (Dir2D.Y < -0.50f)
            {
                ChosenIdx = 5; // MM_Death_Right_01
            }
            else
            {
                ChosenIdx = FMath::Abs(VariantIdx) % 3; // MM_Death_Front_01..03
            }
        }
    }
    TriggerDeath(ChosenIdx);
}

void UWW3InfantryAnimInstance::ClearDeath()
{
    bDead = false;
    DeathTime = 0.f;
}

void UWW3InfantryAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
    Super::NativeUpdateAnimation(DeltaSeconds);

    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
    if (bDead)
    {
        DeathTime += Dt;
    }
    else
    {
        if (FireTime >= 0.f)
        {
            FireTime += Dt;
            const float Len = AnimSet.Fire ? AnimSet.Fire->GetPlayLength() : 0.f;
            if (FireTime >= Len) FireTime = -1.f;
        }
        if (ReloadTime >= 0.f)
        {
            ReloadTime += Dt;
            const float Len = AnimSet.Reload ? AnimSet.Reload->GetPlayLength() : 0.f;
            if (ReloadTime >= Len) ReloadTime = -1.f;
        }
        if (ThrowTime >= 0.f)
        {
            ThrowTime += Dt;
            const float Len = AnimSet.OverhandThrow ? AnimSet.OverhandThrow->GetPlayLength() : 0.f;
            if (ThrowTime >= Len) ThrowTime = -1.f;
        }
        if (HitReactTime >= 0.f)
        {
            HitReactTime += Dt;
            const UAnimSequence* HR = AnimSet.HitReacts[FMath::Clamp(HitReactIndex, 0, 3)];
            const float Len = HR ? HR->GetPlayLength() : 0.f;
            if (HitReactTime >= Len) HitReactTime = -1.f;
        }
    }
}

void FWW3InfantryAnimInstanceProxy::PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds)
{
    FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);

    UWW3InfantryAnimInstance* Inst = Cast<UWW3InfantryAnimInstance>(InAnimInstance);
    if (!Inst) return;

    Input.IdleADS = Inst->AnimSet.IdleADS.Get();
    Input.KneelIdle = Inst->AnimSet.KneelIdle.Get();
    Input.PronePinned = Inst->AnimSet.PronePinned.Get();
    Input.CrouchIdle = Inst->AnimSet.CrouchIdle.Get();
    Input.CrouchFwd = Inst->AnimSet.CrouchFwd.Get();
    Input.OverhandThrow = Inst->AnimSet.OverhandThrow.Get();
    Input.Fire = Inst->AnimSet.Fire.Get();
    Input.Reload = Inst->AnimSet.Reload.Get();
    for (int32 i = 0; i < 8; ++i)
    {
        Input.Walk8[i] = Inst->AnimSet.Walk8[i].Get();
        Input.Jog8[i] = Inst->AnimSet.Jog8[i].Get();
    }
    for (int32 i = 0; i < 6; ++i) Input.Deaths[i] = Inst->AnimSet.Deaths[i].Get();
    for (int32 i = 0; i < 4; ++i) Input.HitReacts[i] = Inst->AnimSet.HitReacts[i].Get();

    Input.SpeedCmPerSec = Inst->SpeedCmPerSec;
    Input.MoveAngleDeg = Inst->MoveAngleDeg;
    Input.AimPitchDeg = Inst->AimPitchDeg;
    Input.PhaseOffset = Inst->PhaseOffset;
    Input.PlayRateJitter = Inst->PlayRateJitter;
    Input.IdleYawBiasDeg = Inst->IdleYawBiasDeg;
    Input.StanceArchetype = Inst->StanceArchetype;
    Input.bKneeling = Inst->bKneeling;
    Input.bProne = Inst->bProne;
    Input.bDead = Inst->bDead;
    Input.bDisableWeaponIK = Inst->bDisableWeaponIK;
    Input.DeathIndex = Inst->DeathIndex;
    Input.HitReactIndex = Inst->HitReactIndex;
    Input.FireTime = Inst->FireTime;
    Input.ReloadTime = Inst->ReloadTime;
    Input.ThrowTime = Inst->ThrowTime;
    Input.HitReactTime = Inst->HitReactTime;
    Input.DeathTime = Inst->DeathTime;
}

void FWW3InfantryAnimInstanceProxy::Update(float DeltaSeconds)
{
    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
    const float Rate = FMath::Clamp(Input.PlayRateJitter, 0.90f, 1.10f);
    IdleTime += static_cast<double>(Dt * Rate);

    const bool bMoving = (Input.SpeedCmPerSec > kIdleThreshold);
    // Tuned zero-skate stride rate for 480-650 cm/s tactical sprints + subtle deterministic per-soldier cadence (0.93..1.07)
    const float CadenceFactor = 0.93f + 0.14f * FMath::Clamp(Input.PhaseOffset, 0.f, 1.f);
    const float StrideRate = bMoving
        ? FMath::Clamp(Input.SpeedCmPerSec / 255.f, 0.30f, 2.35f) * CadenceFactor
        : 0.f;
    LocoPhase += static_cast<double>(Dt * StrideRate);

    // Tactical sprint torso forward lean (> 380 cm/s)
    const float TargetSprint = (bMoving && Input.SpeedCmPerSec > kSprintThreshold && !Input.bProne && !Input.bKneeling)
        ? FMath::Clamp((Input.SpeedCmPerSec - kSprintThreshold) / 140.f, 0.f, 1.f)
        : 0.f;
    SprintAlpha = FMath::FInterpTo(SprintAlpha, TargetSprint, Dt, 8.5f);

    SmoothedAimPitchDeg = FMath::FInterpTo(SmoothedAimPitchDeg, FMath::Clamp(Input.AimPitchDeg, -45.f, 60.f), Dt, 9.0f);

    // Rapid 0.18s drop to flat-on-belly prone when Pinned!
    const float TargetProne = Input.bProne ? 1.f : 0.f;
    ProneAlpha = FMath::FInterpConstantTo(ProneAlpha, TargetProne, Dt, 1.f / kProneBlendDurationSec);

    // Cover/suppressed kneel OR stationary LowCrouchWatch archetype (1-2 men per squad drop to one-knee watch!)
    const bool bHasCrouchClip = (Input.KneelIdle != nullptr || Input.CrouchIdle != nullptr || Input.CrouchFwd != nullptr);
    const bool bStationaryWatchKneel = (!bMoving && Input.StanceArchetype == EWW3InfantryStanceArchetype::LowCrouchWatch);
    const bool bWantCrouch = (!Input.bProne) && (Input.bKneeling || bStationaryWatchKneel);
    const float TargetCrouch = (bWantCrouch && bHasCrouchClip) ? 1.f : 0.f;
    CrouchAlpha = FMath::FInterpTo(CrouchAlpha, TargetCrouch, Dt, 7.5f);

    const float TargetIdleSway = (bMoving || Input.bDead) ? 0.f : (Input.bProne ? 0.25f : 1.f);
    IdleSwayBlend = FMath::FInterpTo(IdleSwayBlend, TargetIdleSway, Dt, 5.0f);
}

void FWW3InfantryAnimInstanceProxy::RebuildBoneCacheIfNeeded(const FBoneContainer& Bones)
{
    const uint16 Serial = Bones.GetSerialNumber();
    const int32 NumCompact = Bones.GetCompactPoseNumBones();
    if (CachedBoneSerial == Serial && UpperBodyWeights.Num() == NumCompact)
    {
        return;
    }
    CachedBoneSerial = Serial;
    UpperBodyWeights.Init(0.f, NumCompact);

    PelvisIdx    = FCompactPoseBoneIndex(INDEX_NONE);
    Spine02Idx   = FCompactPoseBoneIndex(INDEX_NONE);
    HeadIdx      = FCompactPoseBoneIndex(INDEX_NONE);
    UpperArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    UpperArmRIdx = FCompactPoseBoneIndex(INDEX_NONE);
    LowerArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    HandLIdx     = FCompactPoseBoneIndex(INDEX_NONE);
    HandRIdx     = FCompactPoseBoneIndex(INDEX_NONE);

    const FReferenceSkeleton& RefSkel = Bones.GetSkeletonAsset()
        ? Bones.GetSkeletonAsset()->GetReferenceSkeleton()
        : Bones.GetReferenceSkeleton();
    const int32 PelvisSkelIdx  = RefSkel.FindBoneIndex(TEXT("pelvis"));
    const int32 Spine01SkelIdx = RefSkel.FindBoneIndex(TEXT("spine_01"));
    const int32 Spine02SkelIdx = RefSkel.FindBoneIndex(TEXT("spine_02"));
    const int32 HeadSkelIdx    = RefSkel.FindBoneIndex(TEXT("head"));
    const int32 UpperArmLSkel  = RefSkel.FindBoneIndex(TEXT("upperarm_l"));
    const int32 UpperArmRSkel  = RefSkel.FindBoneIndex(TEXT("upperarm_r"));
    const int32 LowerArmLSkel  = RefSkel.FindBoneIndex(TEXT("lowerarm_l"));
    const int32 HandLSkel      = RefSkel.FindBoneIndex(TEXT("hand_l"));
    const int32 HandRSkel      = RefSkel.FindBoneIndex(TEXT("hand_r"));

    for (FCompactPoseBoneIndex CompactIdx(0); CompactIdx < NumCompact; ++CompactIdx)
    {
        const int32 SkelBoneIdx = Bones.GetSkeletonAsset()
            ? Bones.GetSkeletonPoseIndexFromCompactPoseIndex(CompactIdx).GetInt()
            : Bones.MakeMeshPoseIndex(CompactIdx).GetInt();
        if (SkelBoneIdx == INDEX_NONE) continue;
        if (Spine01SkelIdx != INDEX_NONE && (SkelBoneIdx == Spine01SkelIdx || RefSkel.BoneIsChildOf(SkelBoneIdx, Spine01SkelIdx)))
        {
            UpperBodyWeights[CompactIdx.GetInt()] = 1.f;
        }
        if (SkelBoneIdx == PelvisSkelIdx)  PelvisIdx    = CompactIdx;
        if (SkelBoneIdx == Spine02SkelIdx) Spine02Idx   = CompactIdx;
        if (SkelBoneIdx == HeadSkelIdx)    HeadIdx      = CompactIdx;
        if (SkelBoneIdx == UpperArmLSkel)  UpperArmLIdx = CompactIdx;
        if (SkelBoneIdx == UpperArmRSkel)  UpperArmRIdx = CompactIdx;
        if (SkelBoneIdx == LowerArmLSkel)  LowerArmLIdx = CompactIdx;
        if (SkelBoneIdx == HandLSkel)      HandLIdx     = CompactIdx;
        if (SkelBoneIdx == HandRSkel)      HandRIdx     = CompactIdx;
    }
}

const UAnimSequence* FWW3InfantryAnimInstanceProxy::PickDirectional(const UAnimSequence* const Arr[8], float AngleDeg) const
{
    float Norm = FMath::Fmod(AngleDeg + 360.f + 22.5f, 360.f);
    int32 Sector = FMath::Clamp(FMath::FloorToInt(Norm / 45.f), 0, 7);
    return Arr[Sector] ? Arr[Sector] : Arr[0];
}

void FWW3InfantryAnimInstanceProxy::SampleLooping(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const
{
    if (!Seq)
    {
        OutPose.ResetToRefPose();
        return;
    }
    const float Len = Seq->GetPlayLength();
    const double SampleT = (Len > KINDA_SMALL_NUMBER) ? FMath::Fmod(FMath::Max(0.0, TimeSec), static_cast<double>(Len)) : 0.0;
    FAnimationPoseData PoseData(OutPose);
    Seq->GetAnimationPose(PoseData, FAnimExtractContext(SampleT, false));
}

void FWW3InfantryAnimInstanceProxy::SampleClamped(const UAnimSequence* Seq, double TimeSec, FPoseContext& OutPose) const
{
    if (!Seq)
    {
        OutPose.ResetToRefPose();
        return;
    }
    const float Len = Seq->GetPlayLength();
    const double SampleT = FMath::Clamp(TimeSec, 0.0, static_cast<double>(Len));
    FAnimationPoseData PoseData(OutPose);
    Seq->GetAnimationPose(PoseData, FAnimExtractContext(SampleT, false));
}

void FWW3InfantryAnimInstanceProxy::ApplyIdleVariationAndSway(FPoseContext& Output) const
{
    if (IdleSwayBlend <= 0.02f || (!Spine02Idx.IsValid() && !HeadIdx.IsValid()))
    {
        return;
    }

    const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
    const float T = static_cast<float>(IdleTime);
    const float Phi = Input.PhaseOffset * 6.2831853f;
    const float FreqMul = FMath::Clamp(Input.PlayRateJitter, 0.90f, 1.10f);

    // Per-archetype subtle upper-body posture bias so StandingReady / StandingAlertAim / LowCrouchWatch read distinct
    float BaseSpinePitchDeg = 0.f;
    float BaseSpineYawDeg   = Input.IdleYawBiasDeg * 0.25f;
    float ScanAmpScale      = 1.0f;
    if (Input.StanceArchetype == EWW3InfantryStanceArchetype::StandingAlertAim)
    {
        BaseSpinePitchDeg = -3.8f; // Alert slight forward combat lean into the sights
        ScanAmpScale      = 0.72f; // Tighter focused sector scan
    }
    else if (Input.StanceArchetype == EWW3InfantryStanceArchetype::LowCrouchWatch)
    {
        BaseSpinePitchDeg = -2.0f;
        ScanAmpScale      = 0.85f;
    }

    // Gentle organic look-around & breathing micro-sway with unique per-soldier frequency & phase
    const float SpineYawDeg   = (BaseSpineYawDeg + FMath::Sin(T * 0.52f * FreqMul + Phi) * 5.2f * ScanAmpScale) * IdleSwayBlend;
    const float SpinePitchDeg = (BaseSpinePitchDeg + FMath::Sin(T * 1.45f * FreqMul + Phi * 1.7f) * 1.45f) * IdleSwayBlend;
    const float HeadYawDeg    = (FMath::Sin(T * 0.78f * FreqMul + Phi * 2.3f + 0.9f) * 10.5f * ScanAmpScale) * IdleSwayBlend;
    const float HeadPitchDeg  = (FMath::Sin(T * 0.61f * FreqMul + Phi * 1.3f + 2.1f) * 2.8f * ScanAmpScale) * IdleSwayBlend;

    auto ApplyCSDeltaToLocal = [&](FCompactPoseBoneIndex BoneIdx, const FQuat& DeltaCS)
    {
        if (!BoneIdx.IsValid()) return;
        FCSPose<FCompactPose> CSPose;
        CSPose.InitPose(Output.Pose);
        const FCompactPoseBoneIndex ParentIdx = Bones.GetParentBoneIndex(BoneIdx);
        const FQuat ParentCSRot = ParentIdx.IsValid() ? CSPose.GetComponentSpaceTransform(ParentIdx).GetRotation() : FQuat::Identity;
        const FQuat BoneCSRot   = CSPose.GetComponentSpaceTransform(BoneIdx).GetRotation();
        // Rotate bone in Component Space without counter-rotating children (children inherit smoothly via FK!)
        const FQuat NewLocalRot = (ParentCSRot.Inverse() * (DeltaCS * BoneCSRot)).GetNormalized();
        Output.Pose[BoneIdx].SetRotation(NewLocalRot);
    };

    if (Spine02Idx.IsValid())
    {
        const FQuat SpineDeltaCS =
            FQuat(FVector::UpVector, FMath::DegreesToRadians(SpineYawDeg)) *
            FQuat(FVector::ForwardVector, FMath::DegreesToRadians(SpinePitchDeg));
        ApplyCSDeltaToLocal(Spine02Idx, SpineDeltaCS);
    }

    if (HeadIdx.IsValid())
    {
        const FQuat HeadDeltaCS =
            FQuat(FVector::UpVector, FMath::DegreesToRadians(HeadYawDeg)) *
            FQuat(FVector::ForwardVector, FMath::DegreesToRadians(HeadPitchDeg));
        ApplyCSDeltaToLocal(HeadIdx, HeadDeltaCS);
    }
}

void FWW3InfantryAnimInstanceProxy::ApplySprintLeanAndAimPitch(FPoseContext& Output) const
{
    const float ClampedAim = FMath::Clamp(SmoothedAimPitchDeg, -45.f, 60.f) * (1.f - ProneAlpha * 0.75f);
    const bool bNeedSprint = (SprintAlpha > 0.01f);
    const bool bNeedAim = (FMath::Abs(ClampedAim) > 0.75f && !Input.bDisableWeaponIK);
    if (!bNeedSprint && !bNeedAim)
    {
        return;
    }

    const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
    auto ApplyCSRotDelta = [&](FCompactPoseBoneIndex BoneIdx, float PitchDegAroundFwd)
    {
        if (!BoneIdx.IsValid() || FMath::Abs(PitchDegAroundFwd) < 0.05f) return;
        FCSPose<FCompactPose> CSPose;
        CSPose.InitPose(Output.Pose);
        const FCompactPoseBoneIndex ParentIdx = Bones.GetParentBoneIndex(BoneIdx);
        const FQuat ParentCSRot = ParentIdx.IsValid() ? CSPose.GetComponentSpaceTransform(ParentIdx).GetRotation() : FQuat::Identity;
        const FQuat BoneCSRot = CSPose.GetComponentSpaceTransform(BoneIdx).GetRotation();
        // Manny faces +Y in Component Space: negative rotation around +X pitches forward/down, positive pitches UP!
        const FQuat DeltaCS(FVector::ForwardVector, FMath::DegreesToRadians(PitchDegAroundFwd));
        Output.Pose[BoneIdx].SetRotation((ParentCSRot.Inverse() * (DeltaCS * BoneCSRot)).GetNormalized());
    };

    // Forward torso lean (+12 deg into sprint direction when SpeedCmPerSec > 380)
    float SpinePitchDelta = bNeedSprint ? (-12.0f * SprintAlpha) : 0.f;
    if (bNeedAim)
    {
        SpinePitchDelta += ClampedAim * 0.50f;
    }
    if (Spine02Idx.IsValid())
    {
        ApplyCSRotDelta(Spine02Idx, SpinePitchDelta);
    }
    if (bNeedAim)
    {
        // Tilt firing arm upward/downward cleanly; two-bone left-hand IK runs immediately after to keep off-hand locked on handguard!
        if (UpperArmRIdx.IsValid())
        {
            ApplyCSRotDelta(UpperArmRIdx, ClampedAim * 0.45f);
        }
        if (HeadIdx.IsValid())
        {
            ApplyCSRotDelta(HeadIdx, ClampedAim * 0.25f);
        }
    }
}

void FWW3InfantryAnimInstanceProxy::ApplyProceduralProneFallback(FPoseContext& Output, float Alpha) const
{
    // Safe fallback if AS_Rifle_Prone_Pinned has not been imported yet: drops pelvis to Z=18cm and pitches flat.
    if (Alpha <= 0.01f || !PelvisIdx.IsValid()) return;
    const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
    FCSPose<FCompactPose> CSPose;
    CSPose.InitPose(Output.Pose);

    const FCompactPoseBoneIndex ParentIdx = Bones.GetParentBoneIndex(PelvisIdx);
    const FTransform ParentCS = ParentIdx.IsValid() ? CSPose.GetComponentSpaceTransform(ParentIdx) : FTransform::Identity;
    FTransform PelvisCS = CSPose.GetComponentSpaceTransform(PelvisIdx);
    const FQuat PitchCS = FQuat(FVector::ForwardVector, FMath::DegreesToRadians(-80.f * Alpha));
    PelvisCS.SetRotation((PitchCS * PelvisCS.GetRotation()).GetNormalized());
    FVector Loc = PelvisCS.GetLocation();
    Loc.Z = FMath::Lerp(Loc.Z, 18.0, static_cast<double>(Alpha));
    PelvisCS.SetLocation(Loc);

    Output.Pose[PelvisIdx] = PelvisCS.GetRelativeTransform(ParentCS);
}

void FWW3InfantryAnimInstanceProxy::ApplyLeftHandWeaponIK(FPoseContext& Output, float Weight) const
{
    if (Weight <= 0.05f
        || !UpperArmLIdx.IsValid()
        || !LowerArmLIdx.IsValid()
        || !HandLIdx.IsValid()
        || !HandRIdx.IsValid())
    {
        return;
    }

    FCSPose<FCompactPose> CSPose;
    CSPose.InitPose(Output.Pose);

    const FTransform HandRCS = CSPose.GetComponentSpaceTransform(HandRIdx);
    const FTransform WeaponRel(FRotator(WeaponRelRotP, WeaponRelRotY, WeaponRelRotR), FVector(WeaponRelLocX, WeaponRelLocY, WeaponRelLocZ));
    const FTransform WeaponCS = WeaponRel * HandRCS;

    // Foregrip / handguard grip point 29 cm forward along weapon +X, 5.5 cm up along weapon +Z
    const FVector TargetCS = WeaponCS.TransformPosition(FVector(29.f, 0.f, 5.5f));
    FTransform UpperArmCS = CSPose.GetComponentSpaceTransform(UpperArmLIdx);
    FTransform LowerArmCS = CSPose.GetComponentSpaceTransform(LowerArmLIdx);
    FTransform HandLCS    = CSPose.GetComponentSpaceTransform(HandLIdx);

    // Elbow pole target: outward & down (kept low/wide when prone so elbow stays planted in sand)
    const FVector PoleOffset = FMath::Lerp(FVector(22.0, 6.0, -26.0), FVector(26.0, 12.0, -14.0), static_cast<double>(ProneAlpha));
    const FVector ElbowTargetCS = UpperArmCS.GetLocation() + PoleOffset;
    const FVector BlendedEffector = FMath::Lerp(HandLCS.GetLocation(), TargetCS, FMath::Clamp(Weight, 0.f, 1.f));

    AnimationCore::SolveTwoBoneIK(UpperArmCS, LowerArmCS, HandLCS, ElbowTargetCS, BlendedEffector, false, 1.0, 1.0);

    CSPose.SetComponentSpaceTransform(UpperArmLIdx, UpperArmCS);
    CSPose.SetComponentSpaceTransform(LowerArmLIdx, LowerArmCS);
    CSPose.SetComponentSpaceTransform(HandLIdx, HandLCS);
    FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(CSPose, Output.Pose);
}

bool FWW3InfantryAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
    if (!Input.IdleADS)
    {
        Output.ResetToRefPose();
        return true;
    }

    const FBoneContainer& PoseBones = Output.Pose.GetBoneContainer();
    RebuildBoneCacheIfNeeded(PoseBones);

    // 1. Full-body Death playback (clamped on final frame)
    if (Input.bDead)
    {
        const UAnimSequence* DeathSeq = Input.Deaths[FMath::Clamp(Input.DeathIndex, 0, 5)];
        if (!DeathSeq) DeathSeq = Input.Deaths[0];
        if (DeathSeq)
        {
            SampleClamped(DeathSeq, Input.DeathTime, Output);
            return true;
        }
    }

    // 2. Standing Locomotion: Idle -> 8-way Walk -> 8-way Jog
    const float Speed = Input.SpeedCmPerSec;
    const bool bMoving = (Speed > kIdleThreshold);
    if (!bMoving)
    {
        SampleLooping(Input.IdleADS, IdleTime, Output);
    }
    else if (Speed < kWalkSpeedRef)
    {
        const float Alpha = FMath::Clamp((Speed - kIdleThreshold) / (kWalkSpeedRef - kIdleThreshold), 0.f, 1.f);
        FPoseContext IdlePose(Output);
        FPoseContext WalkPose(Output);
        SampleLooping(Input.IdleADS, IdleTime, IdlePose);
        SampleLooping(PickDirectional(Input.Walk8, Input.MoveAngleDeg), LocoPhase, WalkPose);
        FAnimationPoseData OutData(Output);
        FAnimationRuntime::BlendTwoPosesTogether(FAnimationPoseData(IdlePose), FAnimationPoseData(WalkPose), 1.f - Alpha, OutData);
    }
    else if (Speed < kJogSpeedRef)
    {
        const float Alpha = FMath::Clamp((Speed - kWalkSpeedRef) / (kJogSpeedRef - kWalkSpeedRef), 0.f, 1.f);
        FPoseContext WalkPose(Output);
        FPoseContext JogPose(Output);
        SampleLooping(PickDirectional(Input.Walk8, Input.MoveAngleDeg), LocoPhase, WalkPose);
        SampleLooping(PickDirectional(Input.Jog8, Input.MoveAngleDeg), LocoPhase, JogPose);
        FAnimationPoseData OutData(Output);
        FAnimationRuntime::BlendTwoPosesTogether(FAnimationPoseData(WalkPose), FAnimationPoseData(JogPose), 1.f - Alpha, OutData);
    }
    else
    {
        SampleLooping(PickDirectional(Input.Jog8, Input.MoveAngleDeg), LocoPhase, Output);
    }

    auto BlendUpperSeq = [&](const UAnimSequence* Seq, float SeqTime, float MaxWeight, bool bLooping)
    {
        if (!Seq || UpperBodyWeights.Num() == 0 || MaxWeight <= 0.01f) return;
        const float Len = Seq->GetPlayLength();
        if (Len <= KINDA_SMALL_NUMBER) return;
        float W = MaxWeight;
        if (!bLooping)
        {
            if (SeqTime < 0.f || SeqTime >= Len) return;
            const float FadeIn = FMath::Clamp(SeqTime / 0.05f, 0.f, 1.f);
            const float FadeOut = FMath::Clamp((Len - SeqTime) / kUpperBodyBlendOutSec, 0.f, 1.f);
            W = FMath::Min(FadeIn, FadeOut) * MaxWeight;
        }
        if (W <= 0.01f) return;

        FPoseContext UpperPose(Output);
        if (bLooping) SampleLooping(Seq, SeqTime, UpperPose);
        else          SampleClamped(Seq, SeqTime, UpperPose);
        FPoseContext BaseCopy(Output);
        BaseCopy.Pose.CopyBonesFrom(Output.Pose);
        BaseCopy.Curve.CopyFrom(Output.Curve);
        FAnimationPoseData OutData(Output);
        if (W >= 0.99f)
        {
            FAnimationRuntime::BlendTwoPosesTogetherPerBone(FAnimationPoseData(BaseCopy), FAnimationPoseData(UpperPose), UpperBodyWeights, OutData);
        }
        else
        {
            TArray<float> Scaled;
            Scaled.SetNumUninitialized(UpperBodyWeights.Num());
            for (int32 i = 0; i < UpperBodyWeights.Num(); ++i) Scaled[i] = UpperBodyWeights[i] * W;
            FAnimationRuntime::BlendTwoPosesTogetherPerBone(FAnimationPoseData(BaseCopy), FAnimationPoseData(UpperPose), Scaled, OutData);
        }
    };

    // 3. Cover / Suppressed / LowCrouchWatch:
    //    Stationary -> prefer clean asymmetric one-knee AS_Rifle_Kneel_Idle!
    //    Moving     -> AS_UAL_Crouch_Fwd with upper-body Rifle ADS layered on spine_01+!
    if (CrouchAlpha > 0.01f)
    {
        const UAnimSequence* CrouchClip = bMoving
            ? (Input.CrouchFwd ? Input.CrouchFwd : (Input.KneelIdle ? Input.KneelIdle : Input.CrouchIdle))
            : (Input.KneelIdle ? Input.KneelIdle : Input.CrouchIdle);
        if (CrouchClip)
        {
            FPoseContext CrouchPose(Output);
            SampleLooping(CrouchClip, bMoving ? LocoPhase : IdleTime, CrouchPose);
            if (CrouchClip == Input.CrouchIdle || CrouchClip == Input.CrouchFwd)
            {
                FPoseContext AdsPose(Output);
                SampleLooping(Input.IdleADS, IdleTime, AdsPose);
                FPoseContext CrouchCopy(Output);
                CrouchCopy.Pose.CopyBonesFrom(CrouchPose.Pose);
                CrouchCopy.Curve.CopyFrom(CrouchPose.Curve);
                FAnimationPoseData COut(CrouchPose);
                FAnimationRuntime::BlendTwoPosesTogetherPerBone(FAnimationPoseData(CrouchCopy), FAnimationPoseData(AdsPose), UpperBodyWeights, COut);
            }
            FPoseContext BaseCopy(Output);
            BaseCopy.Pose.CopyBonesFrom(Output.Pose);
            BaseCopy.Curve.CopyFrom(Output.Curve);
            FAnimationPoseData OutData(Output);
            FAnimationRuntime::BlendTwoPosesTogether(FAnimationPoseData(BaseCopy), FAnimationPoseData(CrouchPose), 1.f - CrouchAlpha, OutData);
        }
    }

    // 4. Full-body PRONE flat-on-stomach override when Pinned! (suppresses upright standing & kneeling)
    if (ProneAlpha > 0.01f)
    {
        if (Input.PronePinned)
        {
            FPoseContext PronePose(Output);
            SampleLooping(Input.PronePinned, IdleTime, PronePose);
            FPoseContext BaseCopy(Output);
            BaseCopy.Pose.CopyBonesFrom(Output.Pose);
            BaseCopy.Curve.CopyFrom(Output.Curve);
            FAnimationPoseData OutData(Output);
            FAnimationRuntime::BlendTwoPosesTogether(FAnimationPoseData(BaseCopy), FAnimationPoseData(PronePose), 1.f - ProneAlpha, OutData);
        }
        else
        {
            ApplyProceduralProneFallback(Output, ProneAlpha);
        }
    }

    // 5. Upper-body action layers (attenuated while flat prone so standing clips never pop torso upright!)
    const float UprightActionScale = FMath::Clamp(1.f - ProneAlpha * 1.15f, 0.f, 1.f);
    float LeftHandIKWeight = FMath::Lerp(0.88f, 0.78f, ProneAlpha);
    if (Input.ThrowTime >= 0.f && Input.OverhandThrow && UprightActionScale > 0.05f)
    {
        BlendUpperSeq(Input.OverhandThrow, Input.ThrowTime, UprightActionScale, false);
        LeftHandIKWeight = 0.f;
    }
    else if (Input.ReloadTime >= 0.f && Input.Reload && UprightActionScale > 0.05f)
    {
        BlendUpperSeq(Input.Reload, Input.ReloadTime, UprightActionScale, false);
        LeftHandIKWeight = 0.f;
    }
    else if (Input.FireTime >= 0.f && Input.Fire && UprightActionScale > 0.05f)
    {
        BlendUpperSeq(Input.Fire, Input.FireTime, UprightActionScale, false);
        LeftHandIKWeight = 0.80f;
    }
    if (Input.HitReactTime >= 0.f && UprightActionScale > 0.05f)
    {
        const UAnimSequence* HR = Input.HitReacts[FMath::Clamp(Input.HitReactIndex, 0, 3)];
        BlendUpperSeq(HR, Input.HitReactTime, 0.85f * UprightActionScale, false);
        LeftHandIKWeight *= 0.35f;
    }

    // 6. Gentle procedural spine_02 / head look-around micro-sway & stance archetype variation
    ApplyIdleVariationAndSway(Output);

    // 6b. Forward tactical sprint torso lean (>380 cm/s) & real-time target elevation aim pitch tracking (-45..+60 deg)
    ApplySprintLeanAndAimPitch(Output);

    // 7. Two-bone left-hand IK keeping off-hand locked cleanly onto weapon handguard (skipped for unarmed civilians!)
    if (!Input.bDisableWeaponIK)
    {
        ApplyLeftHandWeaponIK(Output, LeftHandIKWeight);
    }
    return true;
}
