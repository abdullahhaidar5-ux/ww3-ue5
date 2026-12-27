#include "WW3InfantryVisualSubsystem.h"
#include "WW3FactionVisualRegistry.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"

namespace
{
    static TAutoConsoleVariable<int32> CVarWW3InfantrySkeletal(
        TEXT("ww3.Infantry.Skeletal"),
        1,
        TEXT("Use full skeletal animated modern soldiers (1) or legacy static mesh fallback (0)."),
        ECVF_Default);

    static TAutoConsoleVariable<int32> CVarWW3InfantryForceKneel(
        TEXT("ww3.Infantry.ForceKneel"),
        0,
        TEXT("Debug toggle: force all skeletal infantry into kneel-in-cover pose (0/1)."),
        ECVF_Default);

    template <typename T>
    T* LoadOpt(const TCHAR* Path)
    {
        return LoadObject<T>(nullptr, Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
    }

    static const TCHAR* kWalkPaths[8] = {
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd.MF_Rifle_Walk_Fwd"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd_Right.MF_Rifle_Walk_Fwd_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Right.MF_Rifle_Walk_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd_Right.MF_Rifle_Walk_Bwd_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd.MF_Rifle_Walk_Bwd"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Bwd_Left.MF_Rifle_Walk_Bwd_Left"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Left.MF_Rifle_Walk_Left"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd_Left.MF_Rifle_Walk_Fwd_Left"),
    };

    static const TCHAR* kJogPaths[8] = {
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd.MF_Rifle_Jog_Fwd"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd_Right.MF_Rifle_Jog_Fwd_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Right.MF_Rifle_Jog_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd_Right.MF_Rifle_Jog_Bwd_Right"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd.MF_Rifle_Jog_Bwd"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Bwd_Left.MF_Rifle_Jog_Bwd_Left"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Left.MF_Rifle_Jog_Left"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd_Left.MF_Rifle_Jog_Fwd_Left"),
    };

    static const TCHAR* kDeathPaths[6] = {
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_01.MM_Death_Front_01"),
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_02.MM_Death_Front_02"),
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Front_03.MM_Death_Front_03"),
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Back_01.MM_Death_Back_01"),
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Left_01.MM_Death_Left_01"),
        TEXT("/Game/Characters/Mannequins/Anims/Death/MM_Death_Right_01.MM_Death_Right_01"),
    };

    static const TCHAR* kHitReactPaths[4] = {
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_01.MM_HitReact_Front_Lgt_01"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_02.MM_HitReact_Front_Lgt_02"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Front_Med_01.MM_HitReact_Front_Med_01"),
        TEXT("/Game/Characters/Mannequins/Anims/Rifle/HitReact/MM_HitReact_Back_Med_01.MM_HitReact_Back_Med_01"),
    };
}

bool UWW3InfantryVisualSubsystem::IsSkeletalInfantryEnabled()
{
    return (CVarWW3InfantrySkeletal.GetValueOnGameThread() != 0) && FApp::CanEverRender();
}

bool UWW3InfantryVisualSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    if (const UWorld* W = Cast<UWorld>(Outer))
    {
        return W->IsGameWorld();
    }
    return false;
}

void UWW3InfantryVisualSubsystem::Deinitialize()
{
    Pool.Reset();
    FreeList.Reset();
    ActiveCount = 0;
    if (IsValid(PoolHost))
    {
        PoolHost->Destroy();
    }
    PoolHost = nullptr;
    Super::Deinitialize();
}

bool UWW3InfantryVisualSubsystem::EnsureAssetsLoaded()
{
    if (bAssetsAttempted) return bAssetsReady;
    bAssetsAttempted = true;

    MeshUS = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_US.SKM_Soldier_US"));
    MeshOPFOR = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR.SKM_Soldier_OPFOR"));
    if (!MeshUS)
    {
        MeshUS = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    }
    if (!MeshOPFOR)
    {
        MeshOPFOR = MeshUS;
    }

    WeaponM4 = LoadOpt<UStaticMesh>(TEXT("/Game/Characters/Weapons/SM_Weapon_M4.SM_Weapon_M4"));
    WeaponAK = LoadOpt<UStaticMesh>(TEXT("/Game/Characters/Weapons/SM_Weapon_AK.SM_Weapon_AK"));

    AnimSet.IdleADS = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS.MF_Rifle_Idle_ADS"));
    AnimSet.KneelIdle = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_Rifle_Kneel_Idle.AS_Rifle_Kneel_Idle"));
    AnimSet.Fire = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Fire.MM_Rifle_Fire"));
    AnimSet.Reload = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Reload.MM_Rifle_Reload"));

    for (int32 i = 0; i < 8; ++i)
    {
        AnimSet.Walk8[i] = LoadOpt<UAnimSequence>(kWalkPaths[i]);
        AnimSet.Jog8[i] = LoadOpt<UAnimSequence>(kJogPaths[i]);
    }
    for (int32 i = 0; i < 6; ++i)
    {
        AnimSet.Deaths[i] = LoadOpt<UAnimSequence>(kDeathPaths[i]);
    }
    for (int32 i = 0; i < 4; ++i)
    {
        AnimSet.HitReacts[i] = LoadOpt<UAnimSequence>(kHitReactPaths[i]);
    }

    bAssetsReady = (MeshUS != nullptr && AnimSet.IsValid());
    UE_LOG(LogTemp, Display, TEXT("[WW3Infantry] AssetsLoaded=%d US=%s OPFOR=%s M4=%d AK=%d Idle=%d Kneel=%d Fire=%d Reload=%d"),
        bAssetsReady ? 1 : 0,
        MeshUS ? *MeshUS->GetName() : TEXT("NULL"),
        MeshOPFOR ? *MeshOPFOR->GetName() : TEXT("NULL"),
        WeaponM4 ? 1 : 0,
        WeaponAK ? 1 : 0,
        AnimSet.IdleADS ? 1 : 0,
        AnimSet.KneelIdle ? 1 : 0,
        AnimSet.Fire ? 1 : 0,
        AnimSet.Reload ? 1 : 0);
    return bAssetsReady;
}

void UWW3InfantryVisualSubsystem::EnsurePoolHost()
{
    if (IsValid(PoolHost)) return;
    UWorld* W = GetWorld();
    if (!W) return;
    FActorSpawnParameters SP;
    SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    SP.ObjectFlags |= RF_Transient;
    PoolHost = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SP);
    if (PoolHost)
    {
        USceneComponent* Root = NewObject<USceneComponent>(PoolHost, TEXT("InfPoolRoot"));
        PoolHost->SetRootComponent(Root);
        Root->RegisterComponent();
    }
}

int32 UWW3InfantryVisualSubsystem::AcquireSoldier(USceneComponent* ParentPivot, FName FactionKey, int32 MemberIndex, float Scale)
{
    if (!IsSkeletalInfantryEnabled() || !ParentPivot) return INDEX_NONE;
    if (!EnsureAssetsLoaded()) return INDEX_NONE;
    EnsurePoolHost();
    if (!IsValid(PoolHost)) return INDEX_NONE;

    int32 Idx = INDEX_NONE;
    if (FreeList.Num() > 0)
    {
        Idx = FreeList.Pop(EAllowShrinking::No);
    }
    else
    {
        FWW3InfantryPoolEntry Entry;
        USkeletalMeshComponent* Skel = NewObject<USkeletalMeshComponent>(PoolHost);
        Skel->SetupAttachment(PoolHost->GetRootComponent());
        Skel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Skel->SetGenerateOverlapEvents(false);
        Skel->SetCanEverAffectNavigation(false);
        Skel->CastShadow = true;
        Skel->bEnableUpdateRateOptimizations = true;
        Skel->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
        Skel->SetAnimationMode(EAnimationMode::AnimationBlueprint);
        Skel->RegisterComponent();
        if (FAnimUpdateRateParameters* URP = Skel->AnimUpdateRateParams)
        {
            URP->bShouldUseLodMap = true;
            URP->LODToFrameSkipMap.Empty();
            URP->LODToFrameSkipMap.Add(0, 0);
            URP->LODToFrameSkipMap.Add(1, 1);
            URP->LODToFrameSkipMap.Add(2, 2);
            URP->LODToFrameSkipMap.Add(3, 4);
        }

        UStaticMeshComponent* Wep = NewObject<UStaticMeshComponent>(PoolHost);
        Wep->SetupAttachment(Skel);
        Wep->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Wep->SetGenerateOverlapEvents(false);
        Wep->SetCanEverAffectNavigation(false);
        Wep->CastShadow = true;
        Wep->RegisterComponent();

        Entry.SkelComp = Skel;
        Entry.WeaponComp = Wep;
        Idx = Pool.Add(Entry);
    }

    FWW3InfantryPoolEntry& E = Pool[Idx];
    E.bInUse = true;
    E.bIsDead = false;
    E.FireCooldownAnim = 0.f;
    E.ShotsSinceReload = 0.f;

    const EWW3VisualBloc Bloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
    const bool bUseOPFOR = (Bloc == EWW3VisualBloc::AxisResistance || Bloc == EWW3VisualBloc::EasternEurasian);
    USkeletalMesh* DesiredSkel = bUseOPFOR ? MeshOPFOR.Get() : MeshUS.Get();
    UStaticMesh* DesiredWeapon = bUseOPFOR ? WeaponAK.Get() : WeaponM4.Get();

    if (E.SkelComp)
    {
        if (E.SkelComp->GetSkeletalMeshAsset() != DesiredSkel)
        {
            E.SkelComp->SetSkeletalMeshAsset(DesiredSkel);
        }
        E.SkelComp->SetAnimInstanceClass(UWW3InfantryAnimInstance::StaticClass());
        E.AnimInst = Cast<UWW3InfantryAnimInstance>(E.SkelComp->GetAnimInstance());
        if (E.AnimInst)
        {
            E.AnimInst->SetAnimSet(AnimSet);
            E.AnimInst->ResetRuntimeState(FMath::FRandRange(0.f, 7.5f) + MemberIndex * 0.71f);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("[WW3Infantry] AnimInstance creation returned null for %s"), DesiredSkel ? *DesiredSkel->GetName() : TEXT("NULL"));
        }

        // Manny faces +Y in UE -> rotate -90 deg Yaw so nose/rifle barrel points straight down SquadPivot +X forward!
        E.SkelComp->AttachToComponent(ParentPivot, FAttachmentTransformRules::KeepRelativeTransform);
        E.SkelComp->SetRelativeLocation(FVector::ZeroVector);
        E.SkelComp->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
        E.SkelComp->SetRelativeScale3D(FVector(Scale));
        E.SkelComp->SetVisibility(true, true);
        E.SkelComp->SetHiddenInGame(false, true);
        E.SkelComp->SetComponentTickEnabled(true);
        E.SkelComp->SetComponentTickInterval(0.f);
        E.SkelComp->bPauseAnims = false;

        if (E.WeaponComp)
        {
            E.WeaponComp->SetStaticMesh(DesiredWeapon);
            const bool bHasSocket = E.SkelComp->DoesSocketExist(TEXT("weapon_r"));
            const FName SocketName = bHasSocket ? TEXT("weapon_r") : TEXT("hand_r");
            E.WeaponComp->AttachToComponent(E.SkelComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
            if (!bHasSocket)
            {
                // Exact grip-to-handguard transform relative to Manny's hand_r computed from MF_Rifle_Idle_ADS
                E.WeaponComp->SetRelativeLocationAndRotation(
                    FVector(-2.033f, 1.456f, -1.498f),
                    FRotator(-1.946f, 155.923f, 19.465f));
            }
            E.WeaponComp->SetVisibility(DesiredWeapon != nullptr);
            E.WeaponComp->SetHiddenInGame(DesiredWeapon == nullptr);
        }
    }

    ++ActiveCount;
    return Idx;
}

void UWW3InfantryVisualSubsystem::ReleaseSoldier(int32 Handle)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse) return;
    E.bInUse = false;
    E.bIsDead = false;
    if (IsValid(E.SkelComp))
    {
        E.SkelComp->SetVisibility(false, true);
        E.SkelComp->SetHiddenInGame(true, true);
        E.SkelComp->SetComponentTickEnabled(false);
        E.SkelComp->bPauseAnims = true;
        if (IsValid(PoolHost) && PoolHost->GetRootComponent())
        {
            E.SkelComp->AttachToComponent(PoolHost->GetRootComponent(), FAttachmentTransformRules::KeepRelativeTransform);
        }
    }
    FreeList.Add(Handle);
    ActiveCount = FMath::Max(0, ActiveCount - 1);
}

void UWW3InfantryVisualSubsystem::UpdateSoldierState(int32 Handle, float SpeedCmPerSec, float MoveAngleDeg, bool bInCoverOrCrouch, bool bPinned, bool bDead, int32 MemberIndex)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || !E.AnimInst) return;

    if (bDead)
    {
        if (!E.bIsDead)
        {
            E.bIsDead = true;
            E.AnimInst->TriggerDeath(Handle + MemberIndex);
        }
        return;
    }

    if (E.bIsDead)
    {
        E.bIsDead = false;
        E.AnimInst->ClearDeath();
    }

    const bool bForceKneel = (CVarWW3InfantryForceKneel.GetValueOnGameThread() != 0);
    E.AnimInst->SetLocomotionState(SpeedCmPerSec, MoveAngleDeg, bInCoverOrCrouch || bForceKneel, bPinned);
}

void UWW3InfantryVisualSubsystem::NotifySoldierFired(int32 Handle)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || E.bIsDead || !E.AnimInst) return;
    E.ShotsSinceReload += 1.f;
    if (E.ShotsSinceReload >= 12.f)
    {
        E.ShotsSinceReload = 0.f;
        E.AnimInst->TriggerReload();
    }
    else
    {
        E.AnimInst->TriggerFire();
    }
}

void UWW3InfantryVisualSubsystem::NotifySoldierHit(int32 Handle, int32 Seed)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || E.bIsDead || !E.AnimInst) return;
    E.AnimInst->TriggerHitReact(Seed);
}

void UWW3InfantryVisualSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (ActiveCount <= 0) return;

    BudgetTimer -= DeltaTime;
    if (BudgetTimer <= 0.f)
    {
        BudgetTimer = 0.25f;
        RefreshBudgetLODs();
    }
}

void UWW3InfantryVisualSubsystem::RefreshBudgetLODs()
{
    UWorld* W = GetWorld();
    if (!W) return;
    APlayerController* PC = W->GetFirstPlayerController();
    const FVector CamLoc = (PC && PC->PlayerCameraManager) ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
    const bool bHaveCam = (PC && PC->PlayerCameraManager);
    const float DensityTighten = (ActiveCount > 140) ? 0.65f : 1.0f;

    for (FWW3InfantryPoolEntry& E : Pool)
    {
        if (!E.bInUse || !IsValid(E.SkelComp)) continue;
        if (!bHaveCam)
        {
            E.SkelComp->SetComponentTickInterval(0.033f);
            continue;
        }
        const float Dist = FVector::Dist(CamLoc, E.SkelComp->GetComponentLocation());
        if (Dist < 2200.f * DensityTighten)
        {
            E.SkelComp->SetComponentTickInterval(0.f);       // Full 60Hz+
        }
        else if (Dist < 4200.f * DensityTighten)
        {
            E.SkelComp->SetComponentTickInterval(0.033f);  // 30Hz
        }
        else if (Dist < 6800.f * DensityTighten)
        {
            E.SkelComp->SetComponentTickInterval(0.066f);  // 15Hz
        }
        else
        {
            E.SkelComp->SetComponentTickInterval(0.125f);  // 8Hz distant silhouettes
        }
    }
}
