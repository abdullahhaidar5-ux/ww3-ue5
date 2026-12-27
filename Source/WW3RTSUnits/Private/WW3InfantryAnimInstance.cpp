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
    constexpr float kJogSpeedRef  = 345.f;
    constexpr float kIdleThreshold = 14.f;
    constexpr float kUpperBodyBlendOutSec = 0.12f;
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
    PhaseOffset = RandomPhaseOffset;
    bKneeling = false;
    bProne = false;
    bDead = false;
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
}

void UWW3InfantryAnimInstance::SetLocomotionState(float InSpeedCmPerSec, float InMoveAngleDeg, bool bInKneeling, bool bInProne)
{
    SpeedCmPerSec = FMath::Max(0.f, InSpeedCmPerSec);
    MoveAngleDeg = FRotator::NormalizeAxis(InMoveAngleDeg);
    bKneeling = bInKneeling;
    bProne = bInProne;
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
    Input.PhaseOffset = Inst->PhaseOffset;
    Input.bKneeling = Inst->bKneeling;
    Input.bProne = Inst->bProne;
    Input.bDead = Inst->bDead;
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
    IdleTime += Dt;
    const float StrideRate = (Input.SpeedCmPerSec > kIdleThreshold)
        ? FMath::Clamp(Input.SpeedCmPerSec / 170.f, 0.65f, 1.95f)
        : 0.f;
    LocoPhase += Dt * StrideRate;

    const bool bHasCrouchClip = (Input.CrouchIdle != nullptr || Input.KneelIdle != nullptr);
    const float TargetCrouch = (Input.bKneeling && bHasCrouchClip) ? 1.f : 0.f;
    CrouchAlpha = FMath::FInterpTo(CrouchAlpha, TargetCrouch, Dt, 7.5f);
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

    UpperArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    LowerArmLIdx = FCompactPoseBoneIndex(INDEX_NONE);
    HandLIdx     = FCompactPoseBoneIndex(INDEX_NONE);
    HandRIdx     = FCompactPoseBoneIndex(INDEX_NONE);

    const FReferenceSkeleton& RefSkel = Bones.GetSkeletonAsset()
        ? Bones.GetSkeletonAsset()->GetReferenceSkeleton()
        : Bones.GetReferenceSkeleton();
    const int32 SpineSkelIdx = RefSkel.FindBoneIndex(TEXT("spine_01"));
    const int32 UpperArmLSkel = RefSkel.FindBoneIndex(TEXT("upperarm_l"));
    const int32 LowerArmLSkel = RefSkel.FindBoneIndex(TEXT("lowerarm_l"));
    const int32 HandLSkel     = RefSkel.FindBoneIndex(TEXT("hand_l"));
    const int32 HandRSkel     = RefSkel.FindBoneIndex(TEXT("hand_r"));

    for (FCompactPoseBoneIndex CompactIdx(0); CompactIdx < NumCompact; ++CompactIdx)
    {
        const int32 SkelBoneIdx = Bones.GetSkeletonAsset()
            ? Bones.GetSkeletonPoseIndexFromCompactPoseIndex(CompactIdx).GetInt()
            : Bones.MakeMeshPoseIndex(CompactIdx).GetInt();
        if (SkelBoneIdx == INDEX_NONE) continue;
        if (SpineSkelIdx != INDEX_NONE && (SkelBoneIdx == SpineSkelIdx || RefSkel.BoneIsChildOf(SkelBoneIdx, SpineSkelIdx)))
        {
            UpperBodyWeights[CompactIdx.GetInt()] = 1.f;
        }
        if (SkelBoneIdx == UpperArmLSkel) UpperArmLIdx = CompactIdx;
        if (SkelBoneIdx == LowerArmLSkel) LowerArmLIdx = CompactIdx;
        if (SkelBoneIdx == HandLSkel)     HandLIdx     = CompactIdx;
        if (SkelBoneIdx == HandRSkel)     HandRIdx     = CompactIdx;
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

    // Elbow pole target: slightly left/outward & downward in Manny component space (+X left, -Z down)
    const FVector ElbowTargetCS = UpperArmCS.GetLocation() + FVector(22.f, 6.f, -26.f);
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
        if (!Seq || UpperBodyWeights.Num() == 0) return;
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

    // 3. Cover / Suppressed Crouch-Idle or Crouch-Move (CC0 Quaternius UAL legs + upper-body Rifle ADS!)
    if (CrouchAlpha > 0.01f)
    {
        const UAnimSequence* CrouchClip = bMoving
            ? (Input.CrouchFwd ? Input.CrouchFwd : (Input.CrouchIdle ? Input.CrouchIdle : Input.KneelIdle))
            : (Input.CrouchIdle ? Input.CrouchIdle : Input.KneelIdle);
        if (CrouchClip)
        {
            FPoseContext CrouchPose(Output);
            SampleLooping(CrouchClip, bMoving ? LocoPhase : IdleTime, CrouchPose);
            // Layer Manny Rifle ADS upper body onto Quaternius crouch legs so rifle aims straight forward!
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

    // 4. Upper-body action layers: OverhandThrow / Reload / Fire / HitReact
    float LeftHandIKWeight = 0.88f;
    if (Input.ThrowTime >= 0.f && Input.OverhandThrow)
    {
        BlendUpperSeq(Input.OverhandThrow, Input.ThrowTime, 1.f, false);
        LeftHandIKWeight = 0.f;
    }
    else if (Input.ReloadTime >= 0.f && Input.Reload)
    {
        BlendUpperSeq(Input.Reload, Input.ReloadTime, 1.f, false);
        LeftHandIKWeight = 0.f;
    }
    else if (Input.FireTime >= 0.f && Input.Fire)
    {
        BlendUpperSeq(Input.Fire, Input.FireTime, 1.f, false);
        LeftHandIKWeight = 0.80f;
    }
    if (Input.HitReactTime >= 0.f)
    {
        const UAnimSequence* HR = Input.HitReacts[FMath::Clamp(Input.HitReactIndex, 0, 3)];
        BlendUpperSeq(HR, Input.HitReactTime, 0.85f, false);
        LeftHandIKWeight *= 0.35f;
    }

    // 5. Two-bone left-hand IK keeping off-hand locked cleanly onto weapon handguard!
    ApplyLeftHandWeaponIK(Output, LeftHandIKWeight);
    return true;
}
