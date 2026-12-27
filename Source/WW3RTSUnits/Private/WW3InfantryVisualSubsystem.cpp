#include "WW3InfantryVisualSubsystem.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3PathfindingSubsystem.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "CollisionQueryParams.h"
#include "Engine/HitResult.h"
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
        TEXT("Debug toggle: force all skeletal infantry into crouch/kneel cover stance (0/1)."),
        ECVF_Default);

    static TAutoConsoleVariable<int32> CVarWW3InfantryForceProne(
        TEXT("ww3.Infantry.ForceProne"),
        0,
        TEXT("Debug toggle: force all skeletal infantry into flat-on-belly prone stance (0/1)."),
        ECVF_Default);

    template <typename T>
    T* LoadOpt(const TCHAR* Path)
    {
        return LoadObject<T>(nullptr, Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
    }

    /** Deterministic 0..1 hash helper for reproducible per-soldier phase, tempo, and yaw spread. */
    float HashUnitFloat(uint32 Seed)
    {
        uint32 X = Seed * 747796405u + 2891336453u;
        X = ((X >> ((X >> 28u) + 4u)) ^ X) * 277803737u;
        X = (X >> 22u) ^ X;
        return static_cast<float>(X & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
    }

    /** Assigns a deterministic squad stance mix guaranteeing 1-2 kneeling watch soldiers per 4-man squad. */
    EWW3InfantryStanceArchetype PickSquadStanceArchetype(int32 SquadSeed, int32 MemberIndex)
    {
        static const EWW3InfantryStanceArchetype kPatternTwoKneel[4] = {
            EWW3InfantryStanceArchetype::StandingReady,
            EWW3InfantryStanceArchetype::LowCrouchWatch,
            EWW3InfantryStanceArchetype::StandingAlertAim,
            EWW3InfantryStanceArchetype::LowCrouchWatch,
        };
        static const EWW3InfantryStanceArchetype kPatternOneKneel[4] = {
            EWW3InfantryStanceArchetype::StandingAlertAim,
            EWW3InfantryStanceArchetype::LowCrouchWatch,
            EWW3InfantryStanceArchetype::StandingReady,
            EWW3InfantryStanceArchetype::StandingAlertAim,
        };
        const int32 Slot = (FMath::Abs(MemberIndex) + ((SquadSeed >> 1) & 3)) & 3;
        return ((SquadSeed & 1) == 0) ? kPatternTwoKneel[Slot] : kPatternOneKneel[Slot];
    }

    /**
     * Computes target organic CoH-style fireteam spacing (~125-165 cm between squadmates in open ground,
     * tight sandbag/wall-hugging slots when in cover) and clears walls/vehicles without 4 Hz snapping.
     */
    FVector ComputeTacticalSpacingAndClearanceOffset(
        UWorld* World,
        AActor* PoolHost,
        USkeletalMeshComponent* SkelComp,
        int32 SelfIndex,
        const TArray<FWW3InfantryPoolEntry>& Pool,
        bool bInCover)
    {
        if (!World || !IsValid(SkelComp)) return FVector::ZeroVector;
        USceneComponent* ParentPivot = SkelComp->GetAttachParent();
        if (!IsValid(ParentPivot)) return FVector::ZeroVector;

        AActor* OwnerActor = ParentPivot->GetOwner();
        if (!IsValid(OwnerActor) || OwnerActor == PoolHost) return FVector::ZeroVector;

        const FVector PivotRel = ParentPivot->GetRelativeLocation();
        const float PivotDist2D = static_cast<float>(PivotRel.Size2D());
        const bool bIsMultiManSquad = (PivotDist2D > 15.f);

        const FVector PivotWorld = ParentPivot->GetComponentLocation();
        FVector WorldOffset = FVector::ZeroVector;

        // 1) Widen intra-squad fireteam spread in open ground ONLY — when in cover, keep tight sandbag-hugging slots!
        if (bIsMultiManSquad && !bInCover)
        {
            const float DesiredRadius = FMath::Max(PivotDist2D * 1.40f, 130.f);
            const float ExtraRad = FMath::Clamp(DesiredRadius - PivotDist2D, 0.f, 70.f);
            if (ExtraRad > 1.f)
            {
                const FVector LocalOutDir(static_cast<float>(PivotRel.X) / PivotDist2D, static_cast<float>(PivotRel.Y) / PivotDist2D, 0.f);
                const USceneComponent* SquadRoot = ParentPivot->GetAttachParent();
                const FQuat RootQuat = IsValid(SquadRoot) ? SquadRoot->GetComponentQuat() : OwnerActor->GetActorQuat();
                WorldOffset += RootQuat.RotateVector(LocalOutDir * ExtraRad);
                WorldOffset.Z = 0.f;
            }
        }

        // 2) Enforce mutual 2D separation against every other live pooled soldier (tighter behind sandbag cover)
        FVector CandidateWorld = PivotWorld + WorldOffset;
        const float MinSoldierSepCm = bInCover ? 74.f : 122.f;
        FVector Repulse2D = FVector::ZeroVector;
        for (int32 j = 0; j < Pool.Num(); ++j)
        {
            if (j == SelfIndex) continue;
            const FWW3InfantryPoolEntry& Other = Pool[j];
            if (!Other.bInUse || Other.bIsDead || !IsValid(Other.SkelComp)) continue;
            const FVector OtherPos = Other.SkelComp->GetComponentLocation();
            FVector Diff = CandidateWorld - OtherPos;
            Diff.Z = 0.f;
            const float DistSq = static_cast<float>(Diff.SizeSquared());
            if (DistSq > 1.f && DistSq < (MinSoldierSepCm * MinSoldierSepCm))
            {
                const float Dist = FMath::Sqrt(DistSq);
                Repulse2D += (Diff / Dist) * ((MinSoldierSepCm - Dist) * (bInCover ? 0.35f : 0.52f));
            }
        }
        if (!Repulse2D.IsNearlyZero())
        {
            WorldOffset += Repulse2D.GetClampedToMaxSize(bInCover ? 36.f : 72.f);
            CandidateWorld = PivotWorld + WorldOffset;
        }

        // 3) Vehicle & wall clearance padding ONLY when NOT in cover (in cover, soldiers MUST hug sandbags/low walls!)
        FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3InfantryClearance), false);
        QP.AddIgnoredActor(OwnerActor);
        if (IsValid(PoolHost))
        {
            QP.AddIgnoredActor(PoolHost);
        }
        if (!bInCover)
        {
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

            const FVector ProbeZ(0.f, 0.f, 88.f);
            // 3a) Ensure outward expansion never crosses through a wall or vehicle hull
            if (WorldOffset.SizeSquared2D() > 16.f)
            {
                FHitResult PathHit;
                if (World->LineTraceSingleByObjectType(PathHit, PivotWorld + ProbeZ, CandidateWorld + ProbeZ, ObjParams, QP))
                {
                    const FVector Normal2D = FVector(PathHit.ImpactNormal.X, PathHit.ImpactNormal.Y, 0.f).GetSafeNormal();
                    const FVector SafePt = PathHit.ImpactPoint + Normal2D * 95.f;
                    WorldOffset.X = SafePt.X - PivotWorld.X;
                    WorldOffset.Y = SafePt.Y - PivotWorld.Y;
                    CandidateWorld = PivotWorld + WorldOffset;
                }
            }

            // 3b) 4-way radial wall/vehicle bumper clearance push (110 cm standoff)
            constexpr float WallClearanceCm = 110.f;
            static const FVector kDirs[4] = {
                FVector( 1.f,  0.f, 0.f),
                FVector(-1.f,  0.f, 0.f),
                FVector( 0.f,  1.f, 0.f),
                FVector( 0.f, -1.f, 0.f),
            };
            FVector ClearPush = FVector::ZeroVector;
            for (const FVector& D : kDirs)
            {
                FHitResult SideHit;
                if (World->LineTraceSingleByObjectType(SideHit, CandidateWorld + ProbeZ, CandidateWorld + ProbeZ + D * WallClearanceCm, ObjParams, QP))
                {
                    // Ignore gentle ground slopes (horizontal normal component must indicate a vertical wall/hull)
                    const FVector Norm2D(SideHit.ImpactNormal.X, SideHit.ImpactNormal.Y, 0.f);
                    if (Norm2D.SizeSquared() > 0.25f)
                    {
                        const float PushMag = FMath::Max(0.f, WallClearanceCm - static_cast<float>(SideHit.Distance));
                        ClearPush += Norm2D.GetSafeNormal() * PushMag;
                    }
                }
            }
            if (!ClearPush.IsNearlyZero())
            {
                ClearPush = ClearPush.GetClampedToMaxSize(95.f);
                FHitResult VerifyHit;
                const FVector PushedWorld = CandidateWorld + ClearPush;
                if (!World->LineTraceSingleByObjectType(VerifyHit, CandidateWorld + ProbeZ, PushedWorld + ProbeZ, ObjParams, QP))
                {
                    WorldOffset += ClearPush;
                    CandidateWorld = PushedWorld;
                }
            }
        }

        WorldOffset = WorldOffset.GetClampedToMaxSize(bInCover ? 48.f : 145.f);
        CandidateWorld = PivotWorld + WorldOffset;

        // 4) Conform each soldier's Z height cleanly to NavGrid terrain at that soldier's ACTUAL world XY
        float GroundDeltaZ = 0.f;
        if (const UWW3PathfindingSubsystem* PathSys = World->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            const float SampleZ = PathSys->SampleTerrainHeightZ(CandidateWorld, true);
            GroundDeltaZ = FMath::Clamp(SampleZ - static_cast<float>(PivotWorld.Z), -85.f, 85.f);
        }
        else if (WorldOffset.SizeSquared2D() > 144.f)
        {
            FHitResult GroundHit;
            if (World->LineTraceSingleByObjectType(
                    GroundHit,
                    FVector(CandidateWorld.X, CandidateWorld.Y, PivotWorld.Z + 120.f),
                    FVector(CandidateWorld.X, CandidateWorld.Y, PivotWorld.Z - 160.f),
                    FCollisionObjectQueryParams(ECC_WorldStatic),
                    QP))
            {
                GroundDeltaZ = FMath::Clamp(static_cast<float>(GroundHit.ImpactPoint.Z - PivotWorld.Z), -85.f, 85.f);
            }
        }
        WorldOffset.Z = GroundDeltaZ;

        return ParentPivot->GetComponentTransform().InverseTransformVectorNoScale(WorldOffset);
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

void UWW3InfantryVisualSubsystem::EnsureSocketsRegistered()
{
    // Register 'weapon_r' socket directly onto SK_Mannequin (hand_r) in C++
    if (MeshUS && MeshUS->GetSkeleton())
    {
        USkeleton* Skel = MeshUS->GetSkeleton();
        if (!Skel->FindSocket(TEXT("weapon_r")))
        {
            USkeletalMeshSocket* WepSock = NewObject<USkeletalMeshSocket>(Skel);
            WepSock->SocketName = TEXT("weapon_r");
            WepSock->BoneName = TEXT("hand_r");
            WepSock->RelativeLocation = FVector(
                FWW3InfantryAnimInstanceProxy::WeaponRelLocX,
                FWW3InfantryAnimInstanceProxy::WeaponRelLocY,
                FWW3InfantryAnimInstanceProxy::WeaponRelLocZ);
            WepSock->RelativeRotation = FRotator(
                FWW3InfantryAnimInstanceProxy::WeaponRelRotP,
                FWW3InfantryAnimInstanceProxy::WeaponRelRotY,
                FWW3InfantryAnimInstanceProxy::WeaponRelRotR);
            WepSock->RelativeScale = FVector::OneVector;
            Skel->Sockets.Add(WepSock);
        }
    }

    // Register 'muzzle' sockets onto SM_Weapon_M4 and SM_Weapon_AK
    if (WeaponM4 && !WeaponM4->FindSocket(TEXT("muzzle")))
    {
        UStaticMeshSocket* MS = NewObject<UStaticMeshSocket>(WeaponM4);
        MS->SocketName = TEXT("muzzle");
        MS->RelativeLocation = FVector(57.f, 0.f, 8.4f);
        WeaponM4->AddSocket(MS);
    }
    if (WeaponAK && !WeaponAK->FindSocket(TEXT("muzzle")))
    {
        UStaticMeshSocket* MS = NewObject<UStaticMeshSocket>(WeaponAK);
        MS->SocketName = TEXT("muzzle");
        MS->RelativeLocation = FVector(62.5f, 0.f, 6.8f);
        WeaponAK->AddSocket(MS);
    }
}

bool UWW3InfantryVisualSubsystem::EnsureAssetsLoaded()
{
    if (bAssetsAttempted) return bAssetsReady;
    bAssetsAttempted = true;

    MeshUS = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_US.SKM_Soldier_US"));
    if (!MeshUS)
    {
        MeshUS = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
    }

    // Note: SKM_Soldier_OPFOR_V0 has un-weighted upper-arm A-pose in ref-pose; cycle clean rigged V1/V2/V3 variants across all 4 squad slots!
    static const TCHAR* kOpforPaths[4] = {
        TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V2.SKM_Soldier_OPFOR_V2"),
        TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V1.SKM_Soldier_OPFOR_V1"),
        TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V2.SKM_Soldier_OPFOR_V2"),
        TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V3.SKM_Soldier_OPFOR_V3"),
    };
    USkeletalMesh* LegacyOpfor = LoadOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR.SKM_Soldier_OPFOR"));
    for (int32 i = 0; i < 4; ++i)
    {
        MeshOPFOR[i] = LoadOpt<USkeletalMesh>(kOpforPaths[i]);
        if (!MeshOPFOR[i]) MeshOPFOR[i] = LegacyOpfor ? LegacyOpfor : MeshUS.Get();
    }

    WeaponM4 = LoadOpt<UStaticMesh>(TEXT("/Game/Characters/Weapons/SM_Weapon_M4.SM_Weapon_M4"));
    WeaponAK = LoadOpt<UStaticMesh>(TEXT("/Game/Characters/Weapons/SM_Weapon_AK.SM_Weapon_AK"));

    EnsureSocketsRegistered();

    AnimSet.IdleADS = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS.MF_Rifle_Idle_ADS"));
    AnimSet.KneelIdle = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_Rifle_Kneel_Idle.AS_Rifle_Kneel_Idle"));
    AnimSet.PronePinned = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_Rifle_Prone_Pinned.AS_Rifle_Prone_Pinned"));
    AnimSet.CrouchIdle = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_UAL_Crouch_Idle.AS_UAL_Crouch_Idle"));
    AnimSet.CrouchFwd = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_UAL_Crouch_Fwd.AS_UAL_Crouch_Fwd"));
    AnimSet.OverhandThrow = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Soldiers/Anims/AS_UAL_OverhandThrow.AS_UAL_OverhandThrow"));
    AnimSet.Fire = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Fire.MM_Rifle_Fire"));
    AnimSet.Reload = LoadOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MM_Rifle_Reload.MM_Rifle_Reload"));

    for (int32 i = 0; i < 8; ++i)
    {
        AnimSet.Walk8[i] = LoadOpt<UAnimSequence>(kWalkPaths[i]);
        AnimSet.Jog8[i] = LoadOpt<UAnimSequence>(kJogPaths[i]);
    }
    for (int32 i = 0; i < 6; ++i) AnimSet.Deaths[i] = LoadOpt<UAnimSequence>(kDeathPaths[i]);
    for (int32 i = 0; i < 4; ++i) AnimSet.HitReacts[i] = LoadOpt<UAnimSequence>(kHitReactPaths[i]);

    bAssetsReady = (MeshUS != nullptr && AnimSet.IsValid());
    UE_LOG(LogTemp, Display, TEXT("[WW3Infantry] v3 AssetsLoaded=%d US=%s OP0=%s OP1=%s OP2=%s OP3=%s M4=%d AK=%d Kneel=%d Prone=%d CrouchIdle=%d CrouchFwd=%d Throw=%d"),
        bAssetsReady ? 1 : 0,
        MeshUS ? *MeshUS->GetName() : TEXT("NULL"),
        MeshOPFOR[0] ? *MeshOPFOR[0]->GetName() : TEXT("NULL"),
        MeshOPFOR[1] ? *MeshOPFOR[1]->GetName() : TEXT("NULL"),
        MeshOPFOR[2] ? *MeshOPFOR[2]->GetName() : TEXT("NULL"),
        MeshOPFOR[3] ? *MeshOPFOR[3]->GetName() : TEXT("NULL"),
        WeaponM4 ? 1 : 0, WeaponAK ? 1 : 0,
        AnimSet.KneelIdle ? 1 : 0, AnimSet.PronePinned ? 1 : 0,
        AnimSet.CrouchIdle ? 1 : 0, AnimSet.CrouchFwd ? 1 : 0, AnimSet.OverhandThrow ? 1 : 0);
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
        Skel->SetReceivesDecals(false);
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
        Wep->SetReceivesDecals(false);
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

    if (MemberIndex == 0) ++VariantCycleCounter;
    const int32 SquadSeed = VariantCycleCounter;
    const EWW3VisualBloc Bloc = FWW3FactionVisualRegistry::ResolveBloc(FactionKey);
    const bool bUseOPFOR = (Bloc == EWW3VisualBloc::AxisResistance || Bloc == EWW3VisualBloc::EasternEurasian);
    const int32 VarIdx = (SquadSeed + MemberIndex) & 3;
    USkeletalMesh* DesiredSkel = bUseOPFOR ? MeshOPFOR[VarIdx].Get() : MeshUS.Get();
    UStaticMesh* DesiredWeapon = bUseOPFOR ? WeaponAK.Get() : WeaponM4.Get();

    // Deterministic per-soldier variation (eliminates frozen clone army inside every 4-man squad!)
    const uint32 SoldierSeed = static_cast<uint32>(SquadSeed * 97 + MemberIndex * 31 + Idx * 7 + 13);
    const float PhaseOffset01  = HashUnitFloat(SoldierSeed ^ 0x1A2B3C4Du);
    const float PlayRateJitter = 0.90f + 0.20f * HashUnitFloat(SoldierSeed ^ 0x5E6F7A8Bu);
    const float IdleYawBiasDeg = -14.f + 28.f * HashUnitFloat(SoldierSeed ^ 0x9C0D1E2Fu);
    const EWW3InfantryStanceArchetype Archetype = PickSquadStanceArchetype(SquadSeed, MemberIndex);

    E.IdleYawBiasDeg = IdleYawBiasDeg;
    E.CurrentYawBiasDeg = IdleYawBiasDeg;
    E.StanceArchetype = Archetype;
    E.bInCover = false;
    E.CurrentLocalOffset = FVector::ZeroVector;
    E.TargetLocalOffset = FVector::ZeroVector;
    E.bHasInitialOffset = false;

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
            E.AnimInst->ResetRuntimeState(PhaseOffset01 * 7.5f);
            E.AnimInst->ConfigureSoldierVariation(PhaseOffset01, PlayRateJitter, IdleYawBiasDeg, Archetype);
        }

        // Manny faces +Y in UE -> rotate -90 deg Yaw + subtle per-soldier IdleYawBiasDeg for varied watch sectors!
        E.SkelComp->AttachToComponent(ParentPivot, FAttachmentTransformRules::KeepRelativeTransform);
        E.SkelComp->SetRelativeLocation(FVector::ZeroVector);
        E.SkelComp->SetRelativeRotation(FRotator(0.f, -90.f + IdleYawBiasDeg, 0.f));
        E.SkelComp->SetRelativeScale3D(FVector(Scale));
        E.TargetLocalOffset = ComputeTacticalSpacingAndClearanceOffset(GetWorld(), PoolHost.Get(), E.SkelComp.Get(), Idx, Pool, false);
        E.CurrentLocalOffset = E.TargetLocalOffset;
        E.bHasInitialOffset = true;
        E.SkelComp->SetRelativeLocation(E.CurrentLocalOffset);
        E.SkelComp->SetReceivesDecals(false);
        E.SkelComp->SetVisibility(true, true);
        E.SkelComp->SetHiddenInGame(false, true);
        E.SkelComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
        E.SkelComp->SetComponentTickEnabled(true);
        E.SkelComp->SetComponentTickInterval(0.f);
        E.SkelComp->bPauseAnims = false;
        // Evaluate initial combat pose immediately so newly spawned soldiers NEVER render a single frame in ref A-pose!
        E.SkelComp->TickAnimation(0.016f, false);
        E.SkelComp->RefreshBoneTransforms();

        if (E.WeaponComp)
        {
            E.WeaponComp->SetStaticMesh(DesiredWeapon);
            const bool bHasSocket = E.SkelComp->DoesSocketExist(TEXT("weapon_r"));
            const FName SocketName = bHasSocket ? TEXT("weapon_r") : TEXT("hand_r");
            E.WeaponComp->AttachToComponent(E.SkelComp, FAttachmentTransformRules::SnapToTargetNotIncludingScale, SocketName);
            if (!bHasSocket)
            {
                E.WeaponComp->SetRelativeLocationAndRotation(
                    FVector(FWW3InfantryAnimInstanceProxy::WeaponRelLocX, FWW3InfantryAnimInstanceProxy::WeaponRelLocY, FWW3InfantryAnimInstanceProxy::WeaponRelLocZ),
                    FRotator(FWW3InfantryAnimInstanceProxy::WeaponRelRotP, FWW3InfantryAnimInstanceProxy::WeaponRelRotY, FWW3InfantryAnimInstanceProxy::WeaponRelRotR));
            }
            E.WeaponComp->SetReceivesDecals(false);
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
    E.bInCover = false;
    E.bHasInitialOffset = false;
    E.CurrentLocalOffset = FVector::ZeroVector;
    E.TargetLocalOffset = FVector::ZeroVector;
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

void UWW3InfantryVisualSubsystem::UpdateSoldierState(int32 Handle, float SpeedCmPerSec, float MoveAngleDeg, bool bInCoverOrCrouch, bool bPinned, bool bDead, int32 MemberIndex, bool bInCover)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || !E.AnimInst) return;

    if (E.bInCover != bInCover)
    {
        E.bInCover = bInCover;
        if (!bDead && IsValid(E.SkelComp))
        {
            E.TargetLocalOffset = ComputeTacticalSpacingAndClearanceOffset(GetWorld(), PoolHost.Get(), E.SkelComp.Get(), Handle, Pool, E.bInCover);
        }
    }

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
    const bool bForceProne = (CVarWW3InfantryForceProne.GetValueOnGameThread() != 0);
    const bool bPinnedFinal = bPinned || bForceProne;

    // Smoothly apply per-soldier IdleYawBiasDeg when stationary (straightens cleanly when running!)
    if (IsValid(E.SkelComp))
    {
        const float TargetBias = (SpeedCmPerSec > 16.f) ? 0.f : (bPinnedFinal ? E.IdleYawBiasDeg * 0.5f : E.IdleYawBiasDeg);
        if (!FMath::IsNearlyEqual(E.CurrentYawBiasDeg, TargetBias, 0.15f))
        {
            const float WorldDt = GetWorld() ? FMath::Clamp(GetWorld()->GetDeltaSeconds(), 0.004f, 0.05f) : 0.016f;
            E.CurrentYawBiasDeg = FMath::FInterpTo(E.CurrentYawBiasDeg, TargetBias, WorldDt, 5.5f);
            E.SkelComp->SetRelativeRotation(FRotator(0.f, -90.f + E.CurrentYawBiasDeg, 0.f));
        }
    }

    E.AnimInst->SetLocomotionState(SpeedCmPerSec, MoveAngleDeg, bInCoverOrCrouch || bForceKneel, bPinnedFinal);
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

void UWW3InfantryVisualSubsystem::NotifySoldierThrow(int32 Handle)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || E.bIsDead || !E.AnimInst) return;
    E.AnimInst->TriggerThrow();
}

void UWW3InfantryVisualSubsystem::NotifySoldierHit(int32 Handle, int32 Seed)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || E.bIsDead || !E.AnimInst) return;
    E.AnimInst->TriggerHitReact(Seed);
}

void UWW3InfantryVisualSubsystem::NotifySoldierHit(int32 Handle, const FVector& HitDir)
{
    if (!Pool.IsValidIndex(Handle)) return;
    FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || E.bIsDead || !E.AnimInst) return;

    int32 Seed = Handle;
    if (!HitDir.IsNearlyZero() && IsValid(E.SkelComp))
    {
        const USceneComponent* ParentPivot = E.SkelComp->GetAttachParent();
        const FVector Facing2D = IsValid(ParentPivot)
            ? ParentPivot->GetForwardVector().GetSafeNormal2D()
            : E.SkelComp->GetRightVector().GetSafeNormal2D();
        const FVector HitDir2D = HitDir.GetSafeNormal2D();
        const float RearDot = static_cast<float>(FVector::DotProduct(Facing2D, HitDir2D));
        if (RearDot > 0.25f)
        {
            // Incoming fire traveled in the same direction soldier faces -> hit from behind (MM_HitReact_Back_Med_01)
            Seed = 3;
        }
        else
        {
            Seed = FMath::Abs(Handle + FMath::RoundToInt(static_cast<float>(HitDir2D.X) * 17.f + static_cast<float>(HitDir2D.Y) * 31.f)) % 3;
        }
    }
    E.AnimInst->TriggerHitReact(Seed);
}

bool UWW3InfantryVisualSubsystem::GetSoldierMuzzleWorldLocation(int32 Handle, FVector& OutLoc, FVector& OutDir) const
{
    if (!Pool.IsValidIndex(Handle)) return false;
    const FWW3InfantryPoolEntry& E = Pool[Handle];
    if (!E.bInUse || !IsValid(E.WeaponComp) || !E.WeaponComp->GetStaticMesh()) return false;
    if (E.WeaponComp->DoesSocketExist(TEXT("muzzle")))
    {
        const FTransform S = E.WeaponComp->GetSocketTransform(TEXT("muzzle"), RTS_World);
        OutLoc = S.GetLocation();
        OutDir = E.WeaponComp->GetForwardVector();
        return true;
    }
    OutLoc = E.WeaponComp->GetComponentTransform().TransformPosition(FVector(58.f, 0.f, 7.5f));
    OutDir = E.WeaponComp->GetForwardVector();
    return true;
}

void UWW3InfantryVisualSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (ActiveCount <= 0) return;

    const float ClampedDt = FMath::Clamp(DeltaTime, 0.001f, 0.05f);
    BudgetTimer -= ClampedDt;
    if (BudgetTimer <= 0.f)
    {
        BudgetTimer = 0.25f;
        RefreshBudgetLODs();
    }

    // Smooth per-tick interpolation of local tactical offset + per-soldier NavGrid terrain Z conformance (ZERO 4 Hz snap-teleports!)
    UWorld* W = GetWorld();
    const UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bHasNavGrid = (PathSys && PathSys->IsGridBuilt());

    for (int32 i = 0; i < Pool.Num(); ++i)
    {
        FWW3InfantryPoolEntry& E = Pool[i];
        if (!E.bInUse || E.bIsDead || !IsValid(E.SkelComp)) continue;

        USceneComponent* ParentPivot = E.SkelComp->GetAttachParent();
        if (!IsValid(ParentPivot) || ParentPivot->GetOwner() == PoolHost) continue;

        if (!E.bHasInitialOffset)
        {
            E.CurrentLocalOffset = E.TargetLocalOffset;
            E.bHasInitialOffset = true;
        }
        else
        {
            E.CurrentLocalOffset = FMath::VInterpTo(E.CurrentLocalOffset, E.TargetLocalOffset, ClampedDt, 7.5f);
        }

        if (bHasNavGrid)
        {
            const FVector PivotWorld = ParentPivot->GetComponentLocation();
            const FVector WorldOffsetXY = ParentPivot->GetComponentTransform().TransformVectorNoScale(
                FVector(E.CurrentLocalOffset.X, E.CurrentLocalOffset.Y, 0.f));
            const FVector ActualWorldXY(PivotWorld.X + WorldOffsetXY.X, PivotWorld.Y + WorldOffsetXY.Y, PivotWorld.Z);
            const float SampleZ = PathSys->SampleTerrainHeightZ(ActualWorldXY, true);
            const float TargetLocalZ = FMath::Clamp(SampleZ - static_cast<float>(PivotWorld.Z), -85.f, 85.f);
            E.CurrentLocalOffset.Z = FMath::FInterpTo(static_cast<float>(E.CurrentLocalOffset.Z), TargetLocalZ, ClampedDt, 12.f);
        }

        E.SkelComp->SetRelativeLocation(E.CurrentLocalOffset);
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

    for (int32 i = 0; i < Pool.Num(); ++i)
    {
        FWW3InfantryPoolEntry& E = Pool[i];
        if (!E.bInUse || !IsValid(E.SkelComp)) continue;
        if (!E.bIsDead)
        {
            E.TargetLocalOffset = ComputeTacticalSpacingAndClearanceOffset(W, PoolHost.Get(), E.SkelComp.Get(), i, Pool, E.bInCover);
        }
        if (!bHaveCam)
        {
            E.SkelComp->SetComponentTickInterval(0.033f);
            continue;
        }
        const float Dist = FVector::Dist(CamLoc, E.SkelComp->GetComponentLocation());
        if (Dist < 2200.f * DensityTighten)      E.SkelComp->SetComponentTickInterval(0.f);
        else if (Dist < 4200.f * DensityTighten) E.SkelComp->SetComponentTickInterval(0.033f);
        else if (Dist < 6800.f * DensityTighten) E.SkelComp->SetComponentTickInterval(0.066f);
        else                                     E.SkelComp->SetComponentTickInterval(0.125f);
    }
}
