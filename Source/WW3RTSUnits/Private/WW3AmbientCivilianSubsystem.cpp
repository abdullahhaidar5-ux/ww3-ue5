#include "WW3AmbientCivilianSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "Animation/AnimSequence.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"

namespace
{
    static TAutoConsoleVariable<int32> CVarWW3CiviliansEnabled(
        TEXT("ww3.Civilians.Enabled"),
        1,
        TEXT("Enable lightweight ambient district civilians (1) or disable (0)."),
        ECVF_Default);

    static constexpr int32 kMaxTotalCivilians = 140;
    static constexpr float kHideQuietSeconds = 25.0f;

    template <typename T>
    T* LoadCivOpt(const TCHAR* Path)
    {
        return LoadObject<T>(nullptr, Path, nullptr, LOAD_Quiet | LOAD_NoWarn);
    }

    int32 ComputeDistrictCivCount(const FWW3CivilianDistrictSpec& Spec)
    {
        const FString Tier = Spec.SettlementTier.ToLower();
        float BaseMin = 8.f;
        float BaseMax = 14.f;
        if (Tier == TEXT("city"))
        {
            BaseMin = 18.f;
            BaseMax = 30.f;
        }
        else if (Tier == TEXT("suburb"))
        {
            BaseMin = 10.f;
            BaseMax = 18.f;
        }
        else if (Tier == TEXT("town"))
        {
            BaseMin = 8.f;
            BaseMax = 14.f;
        }
        else // hamlet
        {
            BaseMin = 4.f;
            BaseMax = 8.f;
        }
        const float Density = FMath::Clamp(Spec.CivilianDensity, 0.1f, 1.0f);
        return FMath::Clamp(FMath::RoundToInt(FMath::Lerp(BaseMin, BaseMax, Density)), 3, 32);
    }
}

bool UWW3AmbientCivilianSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    if (const UWorld* W = Cast<UWorld>(Outer))
    {
        return W->IsGameWorld();
    }
    return false;
}

void UWW3AmbientCivilianSubsystem::Deinitialize()
{
    ClearCivilians();
    Super::Deinitialize();
}

bool UWW3AmbientCivilianSubsystem::EnsureAssetsLoaded()
{
    if (bAssetsAttempted)
    {
        return bAssetsReady;
    }
    bAssetsAttempted = true;

    // Real clothed humanoid mesh (avoid silver metallic mannequin look!)
    CivilianMeshPrimary = LoadCivOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_OPFOR_V2.SKM_Soldier_OPFOR_V2"));
    CivilianMeshFallback = LoadCivOpt<USkeletalMesh>(TEXT("/Game/Characters/Soldiers/SKM_Soldier_US.SKM_Soldier_US"));
    if (!CivilianMeshPrimary)
    {
        CivilianMeshPrimary = CivilianMeshFallback;
    }

    // Prefer unarmed animations (gracefully fall back to mannequin walk/jog/idle with bDisableWeaponIK = true)
    UAnimSequence* IdleSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/MM_Idle.MM_Idle"));
    if (!IdleSeq) IdleSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/MM_Idle.MM_Idle"));
    if (!IdleSeq) IdleSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/MF_Rifle_Idle_ADS.MF_Rifle_Idle_ADS"));

    UAnimSequence* WalkSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Walk/MF_Unarmed_Walk_Fwd.MF_Unarmed_Walk_Fwd"));
    if (!WalkSeq) WalkSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/Walk/MF_Rifle_Walk_Fwd.MF_Rifle_Walk_Fwd"));

    UAnimSequence* JogSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/Jog/MF_Unarmed_Jog_Fwd.MF_Unarmed_Jog_Fwd"));
    if (!JogSeq) JogSeq = LoadCivOpt<UAnimSequence>(TEXT("/Game/Characters/Mannequins/Anims/Rifle/Jog/MF_Rifle_Jog_Fwd.MF_Rifle_Jog_Fwd"));

    CivilianAnimSet.IdleADS = IdleSeq;
    for (int32 i = 0; i < 8; ++i)
    {
        CivilianAnimSet.Walk8[i] = WalkSeq;
        CivilianAnimSet.Jog8[i] = JogSeq ? JogSeq : WalkSeq;
    }

    bAssetsReady = (CivilianMeshPrimary != nullptr && CivilianAnimSet.IsValid());
    return bAssetsReady;
}

void UWW3AmbientCivilianSubsystem::EnsureHostActor()
{
    if (IsValid(CivilianHost)) return;
    UWorld* W = GetWorld();
    if (!W) return;
    FActorSpawnParameters SP;
    SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    SP.ObjectFlags |= RF_Transient;
    CivilianHost = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SP);
    if (CivilianHost)
    {
        USceneComponent* Root = NewObject<USceneComponent>(CivilianHost, TEXT("CivilianCrowdRoot"));
        CivilianHost->SetRootComponent(Root);
        Root->RegisterComponent();
    }
}

void UWW3AmbientCivilianSubsystem::ClearCivilians()
{
    Civilians.Reset();
    CachedDistricts.Reset();
    OwnedMIDs.Reset();
    for (USkeletalMeshComponent* Comp : OwnedMeshComps)
    {
        if (IsValid(Comp))
        {
            Comp->DestroyComponent();
        }
    }
    OwnedMeshComps.Reset();
    if (IsValid(CivilianHost))
    {
        CivilianHost->Destroy();
    }
    CivilianHost = nullptr;
}

FLinearColor UWW3AmbientCivilianSubsystem::PickRegionalClothingColor(const FString& RegionBiome, FRandomStream& Rng) const
{
    const FString B = RegionBiome.ToLower();
    if (B == TEXT("levant") || B == TEXT("desert"))
    {
        static const FLinearColor Palette[] = {
            FLinearColor(0.84f, 0.78f, 0.66f, 1.f), // Cream robe/linen
            FLinearColor(0.72f, 0.56f, 0.40f, 1.f), // Sandstone tunic
            FLinearColor(0.64f, 0.30f, 0.22f, 1.f), // Terracotta
            FLinearColor(0.18f, 0.26f, 0.44f, 1.f), // Deep indigo
            FLinearColor(0.46f, 0.48f, 0.36f, 1.f), // Olive casual
            FLinearColor(0.24f, 0.48f, 0.50f, 1.f), // Teal shirt
            FLinearColor(0.56f, 0.18f, 0.22f, 1.f), // Burgundy scarf/coat
            FLinearColor(0.32f, 0.34f, 0.36f, 1.f), // Slate jacket
        };
        return Palette[Rng.RandRange(0, UE_ARRAY_COUNT(Palette) - 1)];
    }
    if (B == TEXT("europe"))
    {
        static const FLinearColor Palette[] = {
            FLinearColor(0.16f, 0.22f, 0.36f, 1.f), // Navy coat
            FLinearColor(0.68f, 0.56f, 0.40f, 1.f), // Camel trench
            FLinearColor(0.50f, 0.52f, 0.54f, 1.f), // Heather grey
            FLinearColor(0.20f, 0.36f, 0.24f, 1.f), // Forest jacket
            FLinearColor(0.52f, 0.16f, 0.22f, 1.f), // Burgundy knit
            FLinearColor(0.24f, 0.40f, 0.58f, 1.f), // Denim blue
            FLinearColor(0.78f, 0.64f, 0.22f, 1.f), // Mustard sweater
        };
        return Palette[Rng.RandRange(0, UE_ARRAY_COUNT(Palette) - 1)];
    }
    if (B == TEXT("easteuro"))
    {
        static const FLinearColor Palette[] = {
            FLinearColor(0.24f, 0.26f, 0.28f, 1.f), // Charcoal parka
            FLinearColor(0.32f, 0.36f, 0.26f, 1.f), // Olive winter coat
            FLinearColor(0.28f, 0.38f, 0.50f, 1.f), // Muted slate blue
            FLinearColor(0.56f, 0.28f, 0.20f, 1.f), // Rust wool
            FLinearColor(0.54f, 0.48f, 0.42f, 1.f), // Taupe coat
            FLinearColor(0.68f, 0.68f, 0.66f, 1.f), // Off-white jacket
        };
        return Palette[Rng.RandRange(0, UE_ARRAY_COUNT(Palette) - 1)];
    }
    if (B == TEXT("eastasia"))
    {
        static const FLinearColor Palette[] = {
            FLinearColor(0.86f, 0.86f, 0.84f, 1.f), // Crisp white shirt
            FLinearColor(0.28f, 0.32f, 0.38f, 1.f), // Slate blazer
            FLinearColor(0.40f, 0.62f, 0.80f, 1.f), // Sky blue shirt
            FLinearColor(0.80f, 0.44f, 0.42f, 1.f), // Soft coral
            FLinearColor(0.18f, 0.22f, 0.34f, 1.f), // Navy suit/coat
            FLinearColor(0.48f, 0.60f, 0.48f, 1.f), // Sage green
            FLinearColor(0.66f, 0.60f, 0.46f, 1.f), // Khaki chinos
        };
        return Palette[Rng.RandRange(0, UE_ARRAY_COUNT(Palette) - 1)];
    }
    if (B == TEXT("tropical"))
    {
        static const FLinearColor Palette[] = {
            FLinearColor(0.88f, 0.38f, 0.32f, 1.f), // Vibrant coral
            FLinearColor(0.20f, 0.68f, 0.72f, 1.f), // Aqua
            FLinearColor(0.88f, 0.76f, 0.22f, 1.f), // Bright yellow
            FLinearColor(0.88f, 0.88f, 0.82f, 1.f), // White linen
            FLinearColor(0.24f, 0.60f, 0.34f, 1.f), // Palm green
            FLinearColor(0.22f, 0.34f, 0.66f, 1.f), // Indigo
            FLinearColor(0.86f, 0.50f, 0.20f, 1.f), // Warm orange
        };
        return Palette[Rng.RandRange(0, UE_ARRAY_COUNT(Palette) - 1)];
    }
    // Generic cosmopolitan civilian palette
    static const FLinearColor Fallback[] = {
        FLinearColor(0.76f, 0.72f, 0.64f, 1.f),
        FLinearColor(0.22f, 0.36f, 0.56f, 1.f),
        FLinearColor(0.64f, 0.28f, 0.24f, 1.f),
        FLinearColor(0.32f, 0.48f, 0.36f, 1.f),
        FLinearColor(0.46f, 0.46f, 0.50f, 1.f),
    };
    return Fallback[Rng.RandRange(0, UE_ARRAY_COUNT(Fallback) - 1)];
}

FVector UWW3AmbientCivilianSubsystem::PickDistrictStrollPoint(const FWW3CivilianDistrictSpec& Dist, FRandomStream& Rng) const
{
    for (int32 Attempt = 0; Attempt < 6; ++Attempt)
    {
        FVector Candidate = Dist.CenterWorld;
        if (Dist.BuildingCenters.Num() > 0 && Rng.FRand() < 0.72f)
        {
            // Stroll along sidewalks/plazas orbiting a building rather than walking through its walls
            const FVector Bld = Dist.BuildingCenters[Rng.RandRange(0, Dist.BuildingCenters.Num() - 1)];
            const float Angle = Rng.FRandRange(0.f, 2.f * PI);
            const float OffsetR = Rng.FRandRange(240.f, 460.f);
            Candidate = Bld + FVector(FMath::Cos(Angle) * OffsetR, FMath::Sin(Angle) * OffsetR, 0.f);
        }
        else
        {
            const float Angle = Rng.FRandRange(0.f, 2.f * PI);
            const float R = FMath::Sqrt(Rng.FRand()) * FMath::Max(320.f, Dist.RadiusUU * 0.85f);
            Candidate = Dist.CenterWorld + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, 0.f);
        }

        bool bTooCloseToBuilding = false;
        for (const FVector& BC : Dist.BuildingCenters)
        {
            if (FVector::DistSquared2D(Candidate, BC) < FMath::Square(190.f))
            {
                bTooCloseToBuilding = true;
                break;
            }
        }
        if (!bTooCloseToBuilding)
        {
            return Candidate;
        }
    }
    return Dist.CenterWorld + FVector(Rng.FRandRange(-250.f, 250.f), Rng.FRandRange(-250.f, 250.f), 0.f);
}

FVector UWW3AmbientCivilianSubsystem::PickNearestShelterDoor(const FWW3CivilianDistrictSpec& Dist, const FVector& FromPos) const
{
    if (Dist.BuildingCenters.Num() == 0)
    {
        return Dist.CenterWorld;
    }
    float BestD2 = TNumericLimits<float>::Max();
    FVector BestDoor = Dist.BuildingCenters[0];
    for (const FVector& BC : Dist.BuildingCenters)
    {
        const float D2 = static_cast<float>(FVector::DistSquared2D(FromPos, BC));
        if (D2 < BestD2)
        {
            BestD2 = D2;
            BestDoor = BC;
        }
    }
    return BestDoor;
}

void UWW3AmbientCivilianSubsystem::RegisterDistrictsAndSpawn(const TArray<FWW3CivilianDistrictSpec>& Districts)
{
    ClearCivilians();
    if (CVarWW3CiviliansEnabled.GetValueOnGameThread() == 0 || !FApp::CanEverRender())
    {
        return;
    }
    if (Districts.IsEmpty()) return;
    if (!EnsureAssetsLoaded()) return;
    EnsureHostActor();
    if (!IsValid(CivilianHost)) return;

    UWorld* W = GetWorld();
    const UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bHasNav = (PathSys && PathSys->IsGridBuilt());

    CachedDistricts = Districts;
    FRandomStream Rng(0x5733C17Fu);

    int32 DesiredTotal = 0;
    TArray<int32> PerDistrictCounts;
    PerDistrictCounts.Reserve(Districts.Num());
    for (const FWW3CivilianDistrictSpec& D : Districts)
    {
        const int32 C = ComputeDistrictCivCount(D);
        PerDistrictCounts.Add(C);
        DesiredTotal += C;
    }

    // Clamp cleanly into 60..140 range when enough districts exist (and strictly <= 140)
    const float ScaleRatio = (DesiredTotal > kMaxTotalCivilians && DesiredTotal > 0)
        ? (static_cast<float>(kMaxTotalCivilians) / static_cast<float>(DesiredTotal))
        : 1.0f;

    int32 SpawnedCount = 0;
    for (int32 Di = 0; Di < CachedDistricts.Num() && SpawnedCount < kMaxTotalCivilians; ++Di)
    {
        const FWW3CivilianDistrictSpec& Dist = CachedDistricts[Di];
        const int32 Count = FMath::Max(2, FMath::RoundToInt(static_cast<float>(PerDistrictCounts[Di]) * ScaleRatio));

        for (int32 k = 0; k < Count && SpawnedCount < kMaxTotalCivilians; ++k)
        {
            const FVector StartXY = PickDistrictStrollPoint(Dist, Rng);
            const float StartZ = bHasNav ? PathSys->SampleTerrainHeightZ(StartXY, true) : static_cast<float>(Dist.CenterWorld.Z);
            const FVector SpawnPos(StartXY.X, StartXY.Y, StartZ);
            const FVector TargetXY = PickDistrictStrollPoint(Dist, Rng);
            const float InitYaw = Rng.FRandRange(0.f, 360.f);
            const float HeightScale = Rng.FRandRange(0.76f, 0.88f); // Matches authored RTS infantry human scale (~160-175 cm)

            USkeletalMeshComponent* Skel = NewObject<USkeletalMeshComponent>(CivilianHost);
            Skel->SetupAttachment(CivilianHost->GetRootComponent());
            Skel->SetSkeletalMeshAsset(CivilianMeshPrimary);
            Skel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Skel->SetGenerateOverlapEvents(false);
            Skel->SetCanEverAffectNavigation(false);
            Skel->SetReceivesDecals(false);
            Skel->CastShadow = false; // Zero shadow cost for ambient crowd!
            Skel->bEnableUpdateRateOptimizations = true;
            Skel->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
            Skel->SetAnimationMode(EAnimationMode::AnimationBlueprint);
            Skel->SetWorldLocationAndRotation(SpawnPos, FRotator(0.f, InitYaw - 90.f, 0.f));
            Skel->SetWorldScale3D(FVector(HeightScale));
            Skel->RegisterComponent();

            if (FAnimUpdateRateParameters* URP = Skel->AnimUpdateRateParams)
            {
                URP->bShouldUseLodMap = true;
                URP->LODToFrameSkipMap.Empty();
                URP->LODToFrameSkipMap.Add(0, 0);
                URP->LODToFrameSkipMap.Add(1, 2);
                URP->LODToFrameSkipMap.Add(2, 4);
                URP->LODToFrameSkipMap.Add(3, 6);
            }

            // Apply vibrant matte regional civilian clothing (using M_WW3_RealismPBR for crisp cloth shading while preserving human skin/head)
            UMaterialInterface* ClothMaster = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_RealismPBR.M_WW3_RealismPBR"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            const FLinearColor ShirtCol = PickRegionalClothingColor(Dist.RegionBiome, Rng);
            const FLinearColor TrouserCol = FLinearColor(
                Rng.FRandRange(0.14f, 0.34f),
                Rng.FRandRange(0.15f, 0.32f),
                Rng.FRandRange(0.18f, 0.38f),
                1.f);
            const TArray<FName> SlotNames = Skel->GetMaterialSlotNames();
            const int32 NM = Skel->GetNumMaterials();
            for (int32 mi = 0; mi < NM; ++mi)
            {
                const FString SName = SlotNames.IsValidIndex(mi) ? SlotNames[mi].ToString().ToLower() : FString();
                if (SName.Contains(TEXT("skin")) || SName.Contains(TEXT("head")) || SName.Contains(TEXT("face")) || SName.Contains(TEXT("hair")) || SName.Contains(TEXT("eye")))
                {
                    continue;
                }
                UMaterialInterface* BaseM = ClothMaster ? ClothMaster : Skel->GetMaterial(mi);
                if (BaseM)
                {
                    if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseM, CivilianHost))
                    {
                        const FLinearColor C = (mi == 0) ? ShirtCol : TrouserCol;
                        MID->SetVectorParameterValue(TEXT("Color"), C);
                        MID->SetVectorParameterValue(TEXT("TintColor"), C);
                        MID->SetVectorParameterValue(TEXT("Tint"), C);
                        MID->SetVectorParameterValue(TEXT("BaseColor"), C);
                        MID->SetVectorParameterValue(TEXT("SurfaceTint"), C);
                        MID->SetScalarParameterValue(TEXT("Roughness"), 0.86f);
                        MID->SetScalarParameterValue(TEXT("Metallic"), 0.02f);
                        MID->SetScalarParameterValue(TEXT("TintStrength"), 0.85f);
                        Skel->SetMaterial(mi, MID);
                        OwnedMIDs.Add(MID);
                    }
                }
            }

            Skel->SetAnimInstanceClass(UWW3InfantryAnimInstance::StaticClass());
            UWW3InfantryAnimInstance* Anim = Cast<UWW3InfantryAnimInstance>(Skel->GetAnimInstance());
            if (Anim)
            {
                Anim->SetAnimSet(CivilianAnimSet);
                Anim->ResetRuntimeState(Rng.FRandRange(0.f, 7.5f));
                Anim->SetDisableWeaponIK(true);
                Anim->ConfigureSoldierVariation(
                    Rng.FRandRange(0.f, 1.f),
                    Rng.FRandRange(0.92f, 1.08f),
                    0.f,
                    EWW3InfantryStanceArchetype::StandingReady);
            }

            Skel->SetComponentTickInterval(0.05f);
            OwnedMeshComps.Add(Skel);

            FWW3AmbientCivilian Civ;
            Civ.SkelComp = Skel;
            Civ.AnimInst = Anim;
            Civ.DistrictIdx = Di;
            Civ.State = (Rng.FRand() < 0.25f) ? EWW3CivilianState::Pausing : EWW3CivilianState::Strolling;
            Civ.WorldPos = SpawnPos;
            Civ.TargetPos = FVector(TargetXY.X, TargetXY.Y, StartZ);
            Civ.CurrentYawDeg = InitYaw;
            Civ.StrollSpeedCmS = Rng.FRandRange(110.f, 155.f);
            Civ.FleeSpeedCmS = Rng.FRandRange(340.f, 420.f);
            Civ.StateTimer = Rng.FRandRange(1.5f, 4.0f);
            Civ.GroundZ = StartZ;
            Civ.GroundSampleTimer = Rng.FRandRange(0.0f, 0.4f);
            Civ.Seed = static_cast<uint32>(SpawnedCount * 131 + 17);
            Civilians.Add(Civ);
            ++SpawnedCount;
        }
    }

    UE_LOG(LogTemp, Display, TEXT("[WW3Civilians] Spawned %d ambient regional civilians across %d districts."),
        Civilians.Num(), CachedDistricts.Num());
}

void UWW3AmbientCivilianSubsystem::NotifyCombatDanger(const FVector& DangerWorldLoc, float PanicRadiusUU)
{
    if (Civilians.IsEmpty()) return;
    const float R2 = FMath::Square(FMath::Max(400.f, PanicRadiusUU));

    for (FWW3AmbientCivilian& Civ : Civilians)
    {
        if (!CachedDistricts.IsValidIndex(Civ.DistrictIdx)) continue;
        if (FVector::DistSquared2D(Civ.WorldPos, DangerWorldLoc) <= R2)
        {
            Civ.LastDangerTimeSec = WorldClockSec;
            if (Civ.State != EWW3CivilianState::HiddenInBuilding && Civ.State != EWW3CivilianState::Fleeing)
            {
                Civ.State = EWW3CivilianState::Fleeing;
                Civ.TargetPos = PickNearestShelterDoor(CachedDistricts[Civ.DistrictIdx], Civ.WorldPos);
                Civ.StateTimer = 6.0f;
            }
        }
    }
}

int32 UWW3AmbientCivilianSubsystem::GetVisibleCivilianCount() const
{
    int32 Count = 0;
    for (const FWW3AmbientCivilian& Civ : Civilians)
    {
        if (Civ.State != EWW3CivilianState::HiddenInBuilding && IsValid(Civ.SkelComp) && Civ.SkelComp->IsVisible())
        {
            ++Count;
        }
    }
    return Count;
}

void UWW3AmbientCivilianSubsystem::RefreshLODs()
{
    UWorld* W = GetWorld();
    if (!W) return;
    APlayerController* PC = W->GetFirstPlayerController();
    const bool bHaveCam = (PC && PC->PlayerCameraManager);
    const FVector CamLoc = bHaveCam ? PC->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;

    for (FWW3AmbientCivilian& Civ : Civilians)
    {
        if (!IsValid(Civ.SkelComp)) continue;
        if (Civ.State == EWW3CivilianState::HiddenInBuilding)
        {
            Civ.SkelComp->SetComponentTickEnabled(false);
            continue;
        }
        if (!bHaveCam)
        {
            Civ.SkelComp->SetComponentTickInterval(0.05f);
            continue;
        }
        const float D2 = static_cast<float>(FVector::DistSquared(CamLoc, Civ.WorldPos));
        if (D2 < FMath::Square(2600.f))      { Civ.SkelComp->SetComponentTickEnabled(true); Civ.SkelComp->SetComponentTickInterval(0.f); }
        else if (D2 < FMath::Square(5200.f)) { Civ.SkelComp->SetComponentTickEnabled(true); Civ.SkelComp->SetComponentTickInterval(0.05f); }
        else if (D2 < FMath::Square(8000.f)) { Civ.SkelComp->SetComponentTickEnabled(true); Civ.SkelComp->SetComponentTickInterval(0.12f); }
        else                                 { Civ.SkelComp->SetComponentTickEnabled(false); }
    }
}

void UWW3AmbientCivilianSubsystem::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (Civilians.IsEmpty()) return;

    const float Dt = FMath::Clamp(DeltaTime, 0.001f, 0.05f);
    WorldClockSec += Dt;

    LodRefreshTimer -= Dt;
    if (LodRefreshTimer <= 0.f)
    {
        LodRefreshTimer = 0.5f;
        RefreshLODs();
    }

    UWorld* W = GetWorld();
    const UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bHasNav = (PathSys && PathSys->IsGridBuilt());

    for (FWW3AmbientCivilian& Civ : Civilians)
    {
        if (!CachedDistricts.IsValidIndex(Civ.DistrictIdx) || !IsValid(Civ.SkelComp)) continue;
        const FWW3CivilianDistrictSpec& Dist = CachedDistricts[Civ.DistrictIdx];

        if (Civ.State == EWW3CivilianState::HiddenInBuilding)
        {
            if ((WorldClockSec - Civ.LastDangerTimeSec) >= kHideQuietSeconds)
            {
                // Danger cleared for 25s -> cautiously emerge onto district street again!
                FRandomStream Rng(static_cast<int32>(Civ.Seed ^ FMath::RoundToInt(WorldClockSec * 13.f)));
                Civ.State = EWW3CivilianState::Strolling;
                const FVector EmergePos = PickDistrictStrollPoint(Dist, Rng);
                Civ.WorldPos.X = EmergePos.X;
                Civ.WorldPos.Y = EmergePos.Y;
                Civ.WorldPos.Z = bHasNav ? PathSys->SampleTerrainHeightZ(Civ.WorldPos, true) : static_cast<float>(Dist.CenterWorld.Z);
                Civ.GroundZ = static_cast<float>(Civ.WorldPos.Z);
                Civ.TargetPos = PickDistrictStrollPoint(Dist, Rng);
                Civ.SkelComp->SetVisibility(true, true);
                Civ.SkelComp->SetHiddenInGame(false, true);
                Civ.SkelComp->SetComponentTickEnabled(true);
            }
            continue;
        }

        float MoveSpeed = 0.f;
        if (Civ.State == EWW3CivilianState::Pausing)
        {
            Civ.StateTimer -= Dt;
            if (Civ.StateTimer <= 0.f)
            {
                FRandomStream Rng(static_cast<int32>(Civ.Seed + FMath::RoundToInt(WorldClockSec * 7.f)));
                Civ.State = EWW3CivilianState::Strolling;
                Civ.TargetPos = PickDistrictStrollPoint(Dist, Rng);
            }
        }
        else
        {
            const bool bIsFleeing = (Civ.State == EWW3CivilianState::Fleeing);
            const FVector ToTarget(Civ.TargetPos.X - Civ.WorldPos.X, Civ.TargetPos.Y - Civ.WorldPos.Y, 0.f);
            const float DistToTarget = static_cast<float>(ToTarget.Size2D());

            if (DistToTarget < (bIsFleeing ? 95.f : 65.f))
            {
                if (bIsFleeing)
                {
                    // Duck safely inside nearest building door!
                    Civ.State = EWW3CivilianState::HiddenInBuilding;
                    Civ.SkelComp->SetVisibility(false, true);
                    Civ.SkelComp->SetHiddenInGame(true, true);
                    Civ.SkelComp->SetComponentTickEnabled(false);
                    continue;
                }
                else
                {
                    FRandomStream Rng(static_cast<int32>(Civ.Seed ^ FMath::RoundToInt(WorldClockSec * 19.f)));
                    Civ.State = EWW3CivilianState::Pausing;
                    Civ.StateTimer = Rng.FRandRange(1.5f, 4.0f);
                }
            }
            else
            {
                MoveSpeed = bIsFleeing ? Civ.FleeSpeedCmS : Civ.StrollSpeedCmS;
                const FVector Dir = ToTarget / FMath::Max(1.f, DistToTarget);
                Civ.WorldPos.X += Dir.X * MoveSpeed * Dt;
                Civ.WorldPos.Y += Dir.Y * MoveSpeed * Dt;

                const float WantYaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)));
                Civ.CurrentYawDeg = static_cast<float>(FMath::FixedTurn(Civ.CurrentYawDeg, WantYaw, (bIsFleeing ? 420.f : 220.f) * Dt));

                if (bIsFleeing)
                {
                    Civ.StateTimer -= Dt;
                    if (Civ.StateTimer <= 0.f)
                    {
                        // Safety fallback if shelter obstructed
                        Civ.State = EWW3CivilianState::HiddenInBuilding;
                        Civ.SkelComp->SetVisibility(false, true);
                        Civ.SkelComp->SetHiddenInGame(true, true);
                        Civ.SkelComp->SetComponentTickEnabled(false);
                        continue;
                    }
                }
            }
        }

        Civ.GroundSampleTimer -= Dt;
        if (bHasNav && Civ.GroundSampleTimer <= 0.f)
        {
            Civ.GroundSampleTimer = 0.25f;
            Civ.GroundZ = PathSys->SampleTerrainHeightZ(Civ.WorldPos, true);
        }
        Civ.WorldPos.Z = FMath::FInterpTo(static_cast<float>(Civ.WorldPos.Z), Civ.GroundZ, Dt, 10.f);

        Civ.SkelComp->SetWorldLocationAndRotation(Civ.WorldPos, FRotator(0.f, Civ.CurrentYawDeg - 90.f, 0.f));
        if (Civ.AnimInst)
        {
            Civ.AnimInst->SetLocomotionState(MoveSpeed, 0.f, false, false);
        }
    }
}
