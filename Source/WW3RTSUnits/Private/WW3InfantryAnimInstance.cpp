#include "WW3InfantryAnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimNodeBase.h"
#include "AnimationRuntime.h"
#include "BoneContainer.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"

namespace
{
    constexpr float kWalkSpeedRef = 175.f;
    constexpr float kJogSpeedRef  = 345.f;
    constexpr float kIdleThreshold = 14.f;
    constexpr float kUpperBodyBlendOutSec = 0.10f;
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
    HitReactTime = -1.f;
    DeathTime = 0.f;
    Proxy.LocoPhase = RandomPhaseOffset;
    Proxy.IdleTime = RandomPhaseOffset;
    Proxy.KneelAlpha = 0.f;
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

    const float TargetKneel = (Input.bKneeling && Input.SpeedCmPerSec <= kIdleThreshold * 1.4f && Input.KneelIdle != nullptr) ? 1.f : 0.f;
    KneelAlpha = FMath::FInterpTo(KneelAlpha, TargetKneel, Dt, 8.f);
}

void FWW3InfantryAnimInstanceProxy::RebuildUpperBodyMaskIfNeeded(const FBoneContainer& Bones)
{
    const uint16 Serial = Bones.GetSerialNumber();
    const int32 NumCompact = Bones.GetCompactPoseNumBones();
    if (CachedBoneSerial == Serial && UpperBodyWeights.Num() == NumCompact)
    {
        return;
    }
    CachedBoneSerial = Serial;
    UpperBodyWeights.Init(0.f, NumCompact);

    const FReferenceSkeleton& RefSkel = Bones.GetSkeletonAsset()
        ? Bones.GetSkeletonAsset()->GetReferenceSkeleton()
        : Bones.GetReferenceSkeleton();
    const int32 SpineSkelIdx = RefSkel.FindBoneIndex(TEXT("spine_01"));
    if (SpineSkelIdx == INDEX_NONE)
    {
        return;
    }

    for (FCompactPoseBoneIndex CompactIdx(0); CompactIdx < NumCompact; ++CompactIdx)
    {
        const int32 SkelBoneIdx = Bones.GetSkeletonAsset()
            ? Bones.GetSkeletonPoseIndexFromCompactPoseIndex(CompactIdx).GetInt()
            : Bones.MakeMeshPoseIndex(CompactIdx).GetInt();
        if (SkelBoneIdx != INDEX_NONE && (SkelBoneIdx == SpineSkelIdx || RefSkel.BoneIsChildOf(SkelBoneIdx, SpineSkelIdx)))
        {
            UpperBodyWeights[CompactIdx.GetInt()] = 1.f;
        }
    }
}

const UAnimSequence* FWW3InfantryAnimInstanceProxy::PickDirectional(const UAnimSequence* const Arr[8], float AngleDeg) const
{
    // Map [-180, 180] -> 8 sectors (0=Fwd, 1=FwdR, 2=Right, 3=BwdR, 4=Bwd, 5=BwdL, 6=Left, 7=FwdL)
    float Norm = FMath::Fmod(AngleDeg + 360.f + 22.5f, 360.f);
    int32 Sector = FMath::Clamp(FMath::FloorToInt(Norm / 45.f), 0, 7);
    if (Arr[Sector]) return Arr[Sector];
    return Arr[0];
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

bool FWW3InfantryAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
    if (!Input.IdleADS)
    {
        Output.ResetToRefPose();
        return true;
    }

    const FBoneContainer& PoseBones = Output.Pose.GetBoneContainer();
    RebuildUpperBodyMaskIfNeeded(PoseBones);

    // 1. Full-body Death playback (clamped at final frame so corpse stays on ground)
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

    // 2. Base Locomotion: Idle -> 8-way Walk -> 8-way Jog
    const float Speed = Input.SpeedCmPerSec;
    if (Speed <= kIdleThreshold)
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

    // 3. Kneel-in-cover stance blend (authored on Manny skeleton!)
    if (KneelAlpha > 0.01f && Input.KneelIdle)
    {
        FPoseContext KneelPose(Output);
        SampleLooping(Input.KneelIdle, IdleTime, KneelPose);
        FPoseContext BaseCopy(Output);
        BaseCopy.Pose.CopyBonesFrom(Output.Pose);
        BaseCopy.Curve.CopyFrom(Output.Curve);
        FAnimationPoseData OutData(Output);
        FAnimationRuntime::BlendTwoPosesTogether(FAnimationPoseData(BaseCopy), FAnimationPoseData(KneelPose), 1.f - KneelAlpha, OutData);
    }

    // 4. Upper-body layered blend per bone (spine_01+) for Fire / Reload / HitReact
    auto BlendUpperSeq = [&](const UAnimSequence* Seq, float SeqTime, float MaxWeight)
    {
        if (!Seq || SeqTime < 0.f || UpperBodyWeights.Num() == 0) return;
        const float Len = Seq->GetPlayLength();
        if (Len <= KINDA_SMALL_NUMBER || SeqTime >= Len) return;
        const float FadeIn = FMath::Clamp(SeqTime / 0.04f, 0.f, 1.f);
        const float FadeOut = FMath::Clamp((Len - SeqTime) / kUpperBodyBlendOutSec, 0.f, 1.f);
        const float W = FMath::Min(FadeIn, FadeOut) * MaxWeight;
        if (W <= 0.01f) return;

        FPoseContext UpperPose(Output);
        SampleClamped(Seq, SeqTime, UpperPose);
        FPoseContext BaseCopy(Output);
        BaseCopy.Pose.CopyBonesFrom(Output.Pose);
        BaseCopy.Curve.CopyFrom(Output.Curve);
        if (W >= 0.99f)
        {
            FAnimationPoseData OutData(Output);
            FAnimationRuntime::BlendTwoPosesTogetherPerBone(FAnimationPoseData(BaseCopy), FAnimationPoseData(UpperPose), UpperBodyWeights, OutData);
        }
        else
        {
            TArray<float> ScaledWeights;
            ScaledWeights.SetNumUninitialized(UpperBodyWeights.Num());
            for (int32 i = 0; i < UpperBodyWeights.Num(); ++i)
            {
                ScaledWeights[i] = UpperBodyWeights[i] * W;
            }
            FAnimationPoseData OutData(Output);
            FAnimationRuntime::BlendTwoPosesTogetherPerBone(FAnimationPoseData(BaseCopy), FAnimationPoseData(UpperPose), ScaledWeights, OutData);
        }
    };

    if (Input.ReloadTime >= 0.f && Input.Reload)
    {
        BlendUpperSeq(Input.Reload, Input.ReloadTime, 1.f);
    }
    else if (Input.FireTime >= 0.f && Input.Fire)
    {
        BlendUpperSeq(Input.Fire, Input.FireTime, 1.f);
    }
    if (Input.HitReactTime >= 0.f)
    {
        const UAnimSequence* HR = Input.HitReacts[FMath::Clamp(Input.HitReactIndex, 0, 3)];
        BlendUpperSeq(HR, Input.HitReactTime, 0.85f);
    }

    return true;
}
