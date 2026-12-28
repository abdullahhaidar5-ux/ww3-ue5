#include "WW3VfxDirector.h"

#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Stats/Stats.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "WW3MassBattleSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogWW3Vfx, Log, All);

namespace
{
    TAutoConsoleVariable<int32> CVarVfxUseNiagara(
        TEXT("ww3.VfxUseNiagara"),
        0,
        TEXT("When 0 (default), render tuned CoH3 64-frame photogrammetry flipbook ISM explosions, fireballs, dark smoke columns, clods, embers, and missile trails without legacy untextured Niagara template dots. Set 1 to opt-in to Niagara templates."),
        ECVF_Default);

    FAutoConsoleCommandWithWorld CmdVfxTest(
        TEXT("ww3.VfxTest"),
        TEXT("Spawns one of every CoH VFX effect arrayed in front of the active camera for visual inspection."),
        FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
        {
            if (!World)
            {
                return;
            }
            if (UWW3VfxDirector* Director = World->GetSubsystem<UWW3VfxDirector>())
            {
                Director->SpawnVfxTestShowcase();
            }
        }));

    UMaterialInterface* LoadMatSafe(const TCHAR* PackagePath)
    {
        const FString Pkg(PackagePath);
        if (!FPackageName::IsValidLongPackageName(Pkg) || !FPackageName::DoesPackageExist(Pkg))
        {
            return nullptr;
        }
        const FString ObjPath = Pkg + TEXT(".") + FPackageName::GetShortName(Pkg);
        if (UMaterialInterface* Existing = FindObject<UMaterialInterface>(nullptr, *ObjPath))
        {
            return Existing;
        }
        return LoadObject<UMaterialInterface>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    }

    UNiagaraSystem* LoadNiagaraSafe(const TCHAR* PackagePath)
    {
        const FString Pkg(PackagePath);
        if (!FPackageName::IsValidLongPackageName(Pkg) || !FPackageName::DoesPackageExist(Pkg))
        {
            return nullptr;
        }
        const FString ObjPath = Pkg + TEXT(".") + FPackageName::GetShortName(Pkg);
        if (UNiagaraSystem* Existing = FindObject<UNiagaraSystem>(nullptr, *ObjPath))
        {
            return Existing;
        }
        return LoadObject<UNiagaraSystem>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    }

    // Split battle-scar ring-buffer write cursor: 256 crater/scorch slots [0..255] + 128 track-rut slots [256..383]
    // so heavy armor/vehicle traffic never overwrites craters/scorches
    TMap<const UWW3VfxDirector*, int32> GTrackRutWriteCursors;
    constexpr int32 GCraterPoolCount = 256;
    constexpr int32 GTrackPoolStart  = GCraterPoolCount;
    constexpr int32 GTrackPoolCount  = UWW3VfxDirector::MaxBattleScars - GTrackPoolStart; // 128

    void ResolveCameraView(UWorld* World, FVector& OutCamLoc, FVector& OutCamForward, FVector& OutCamRight, FVector& OutCamUp)
    {
        OutCamLoc = FVector(-2000.f, 0.f, 1400.f);
        FRotator CamRot(-32.f, 0.f, 0.f);
        if (World)
        {
            if (APlayerController* PC = World->GetFirstPlayerController())
            {
                if (PC->PlayerCameraManager)
                {
                    OutCamLoc = PC->PlayerCameraManager->GetCameraLocation();
                    CamRot = PC->PlayerCameraManager->GetCameraRotation();
                }
                else
                {
                    PC->GetPlayerViewPoint(OutCamLoc, CamRot);
                }
            }
        }
        const FRotationMatrix RM(CamRot);
        OutCamForward = RM.GetUnitAxis(EAxis::X);
        OutCamRight   = RM.GetUnitAxis(EAxis::Y);
        OutCamUp      = RM.GetUnitAxis(EAxis::Z);
    }

    FQuat MakeBillboardQuat(const FVector& Pos, const FVector& CamLoc, const FVector& CamUpHint, float RollDeg)
    {
        const FVector ZAxis = (CamLoc - Pos).GetSafeNormal();
        if (ZAxis.IsNearlyZero())
        {
            return FQuat::Identity;
        }
        // Build orthonormal basis where +Z faces camera, +Y aligns close to camera up
        FVector XAxis = FVector::CrossProduct(CamUpHint, ZAxis).GetSafeNormal();
        if (XAxis.IsNearlyZero())
        {
            XAxis = FVector::CrossProduct(FVector::ForwardVector, ZAxis).GetSafeNormal();
        }
        const FVector YAxis = FVector::CrossProduct(ZAxis, XAxis).GetSafeNormal();
        const FQuat BaseQ = FMatrix(XAxis, YAxis, ZAxis, FVector::ZeroVector).ToQuat();
        if (FMath::Abs(RollDeg) > 0.01f)
        {
            return FQuat(ZAxis, FMath::DegreesToRadians(RollDeg)) * BaseQ;
        }
        return BaseQ;
    }

    FQuat MakeTracerQuat(const FVector& Pos, const FVector& ForwardDir, const FVector& CamLoc)
    {
        const FVector XAxis = ForwardDir.GetSafeNormal();
        if (XAxis.IsNearlyZero())
        {
            return FQuat::Identity;
        }
        const FVector ToCam = (CamLoc - Pos).GetSafeNormal();
        FVector ZAxis = (ToCam - XAxis * FVector::DotProduct(ToCam, XAxis)).GetSafeNormal();
        if (ZAxis.IsNearlyZero())
        {
            ZAxis = FVector::UpVector;
            ZAxis = (ZAxis - XAxis * FVector::DotProduct(ZAxis, XAxis)).GetSafeNormal();
        }
        const FVector YAxis = FVector::CrossProduct(ZAxis, XAxis).GetSafeNormal();
        return FMatrix(XAxis, YAxis, ZAxis, FVector::ZeroVector).ToQuat();
    }
}

void UWW3VfxDirector::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    BucketISMs.SetNum(BucketCount);
    BucketMaterials.SetNum(BucketCount);
    NiagaraSystems.SetNum(BucketCount);
    FlashLights.Reset();
    Emitters.Reset();
    TotalLiveParticles = 0;
    LoadedNiagaraCount = 0;
    LastNiagaraFrame = 0;
    NiagaraSpawnsThisFrame = 0;
    bAssetsLoaded = false;
    bPoolInitialized = false;
    NextEmitterHandle = 1;
    ActiveShowcaseDemoTimer = 0.f;
}

void UWW3VfxDirector::Deinitialize()
{
    ClearAll();
    if (IsValid(PoolActor))
    {
        PoolActor->Destroy();
    }
    PoolActor = nullptr;
    BucketISMs.Empty();
    BucketMaterials.Empty();
    NiagaraSystems.Empty();
    NS_WW3_ArtilleryBlast = nullptr;
    NS_WW3_SmallExplosion = nullptr;
    NS_WW3_RocketTrailRibbon = nullptr;
    NS_WW3_BallisticTracer = nullptr;
    NS_WW3_MuzzleFlash = nullptr;
    NS_WW3_WreckFireSmoke = nullptr;
    NS_WW3_VehicleDust = nullptr;
    FlashLights.Empty();
    BattleScars.Empty();
    GTrackRutWriteCursors.Remove(this);
    DecalCraterMat = nullptr;
    DecalScorchMat = nullptr;
    DecalTireRutsMat = nullptr;
    QuadMesh = nullptr;
    bAssetsLoaded = false;
    bPoolInitialized = false;
    Super::Deinitialize();
}

bool UWW3VfxDirector::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
    return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::EditorPreview;
}

bool UWW3VfxDirector::IsTickable() const
{
    const UWorld* W = GetWorld();
    return W && !W->bIsTearingDown && !IsRunningDedicatedServer() && FApp::CanEverRender()
        && (TotalLiveParticles > 0 || Emitters.Num() > 0 || ActiveShowcaseDemoTimer > 0.f || FlashLights.Num() > 0 || BattleScars.Num() > 0);
}

TStatId UWW3VfxDirector::GetStatId() const
{
    RETURN_QUICK_DECLARE_CYCLE_STAT(UWW3VfxDirector, STATGROUP_Tickables);
}

void UWW3VfxDirector::LoadAssetsOnce()
{
    if (bAssetsLoaded)
    {
        return;
    }
    bAssetsLoaded = true;

    QuadMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"), nullptr, LOAD_NoWarn | LOAD_Quiet);

    // Primary CoH flipbook material instances (generated by Tools/coh_vfx/import_vfx.py)
    const TCHAR* CohMatPaths[BucketCount] = {
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Explosion_Fireball"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Smoke_Column_Dark"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Smoke_Puff_Grey"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Dust_Burst_Tan"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Dust_Trail_Tan"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Muzzle_Smoke_White"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Fire_Loop"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Smoke_Screen_White"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Debris_Chunks"),
        TEXT("/Game/VFX/Coh/Materials/M_Coh_Tracer_ISM"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Muzzle_Flash_Star"),
    };

    // Graceful fallbacks if Content/ hasn't run import_vfx.py yet
    const TCHAR* FallbackMatPaths[BucketCount] = {
        TEXT("/Game/Materials/M_WW3_NiagaraFireball"),
        TEXT("/Game/Materials/M_WW3_NiagaraSmoke"),
        TEXT("/Game/Materials/M_WW3_NiagaraSmoke"),
        TEXT("/Game/Materials/M_WW3_NiagaraDust"),
        TEXT("/Game/Materials/M_WW3_NiagaraDust"),
        TEXT("/Game/Materials/M_WW3_NiagaraSmoke"),
        TEXT("/Game/Materials/M_WW3_NiagaraFireball"),
        TEXT("/Game/Materials/M_WW3_NiagaraSmoke"),
        TEXT("/Game/Materials/M_WW3_NiagaraDust"),
        TEXT("/Game/Materials/M_WW3_NiagaraTracer"),
        TEXT("/Game/VFX/Coh/Materials/MI_Coh_Explosion_Fireball"),
    };

    int32 LoadedCoh = 0;
    for (int32 i = 0; i < BucketCount; ++i)
    {
        UMaterialInterface* Mat = LoadMatSafe(CohMatPaths[i]);
        if (Mat)
        {
            ++LoadedCoh;
        }
        else
        {
            Mat = LoadMatSafe(FallbackMatPaths[i]);
            if (!Mat && i == static_cast<int32>(EWW3VfxBucket::MuzzleFlashStar))
            {
                Mat = LoadMatSafe(TEXT("/Game/Materials/M_WW3_NiagaraFireball"));
            }
        }
        BucketMaterials[i] = Mat;
    }

    // GPU Niagara systems: 5 CoH systems + 7 WW3 systems = 12 GPU Niagara systems (default enabled via ww3.VfxUseNiagara=1)
    const TCHAR* NiagaraPaths[BucketCount] = {
        TEXT("/Game/VFX/Coh/NS_Coh_Explosion"),
        TEXT("/Game/VFX/Coh/NS_Coh_SmokeColumn"),
        nullptr,
        nullptr,
        TEXT("/Game/VFX/Coh/NS_Coh_DustTrail"),
        TEXT("/Game/VFX/Coh/NS_Coh_MuzzleSmoke"),
        nullptr,
        nullptr,
        nullptr,
        TEXT("/Game/VFX/Coh/NS_Coh_Tracer"),
        nullptr,
    };
    LoadedNiagaraCount = 0;
    for (int32 i = 0; i < BucketCount; ++i)
    {
        if (NiagaraPaths[i])
        {
            NiagaraSystems[i] = LoadNiagaraSafe(NiagaraPaths[i]);
            if (NiagaraSystems[i])
            {
                ++LoadedNiagaraCount;
            }
        }
    }
    // Share NS_Coh_SmokeColumn on SmokePuffGrey bucket without double-counting unique systems
    NiagaraSystems[static_cast<int32>(EWW3VfxBucket::SmokePuffGrey)] = NiagaraSystems[static_cast<int32>(EWW3VfxBucket::SmokeColumnDark)];

    NS_WW3_ArtilleryBlast    = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_ArtilleryBlast"));
    NS_WW3_SmallExplosion    = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_SmallExplosion"));
    NS_WW3_RocketTrailRibbon = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_RocketTrailRibbon"));
    NS_WW3_BallisticTracer   = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_BallisticTracer"));
    NS_WW3_MuzzleFlash       = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_MuzzleFlash"));
    NS_WW3_WreckFireSmoke    = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_WreckFireSmoke"));
    NS_WW3_VehicleDust       = LoadNiagaraSafe(TEXT("/Game/VFX/NS_WW3_VehicleDust"));
    LoadedNiagaraCount += (NS_WW3_ArtilleryBlast    != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_SmallExplosion    != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_RocketTrailRibbon != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_BallisticTracer   != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_MuzzleFlash       != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_WreckFireSmoke    != nullptr ? 1 : 0);
    LoadedNiagaraCount += (NS_WW3_VehicleDust       != nullptr ? 1 : 0);

    // Soft-load persistent desert battle-scar decals (gracefully skipped if missing)
    DecalCraterMat   = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_Crater"));
    DecalScorchMat   = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_Scorch"));
    DecalTireRutsMat = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_TireRuts"));

    UE_LOG(LogWW3Vfx, Display, TEXT("WW3VfxDirector initialized: %d/%d CoH flipbook materials loaded, %d/12 GPU Niagara systems found (UseNiagara=%d), MaxSmokeColumns=%d, decals Crater=%d Scorch=%d Ruts=%d."),
           LoadedCoh, BucketCount, LoadedNiagaraCount, CVarVfxUseNiagara.GetValueOnGameThread(), MaxSmokeColumns,
           DecalCraterMat != nullptr ? 1 : 0, DecalScorchMat != nullptr ? 1 : 0, DecalTireRutsMat != nullptr ? 1 : 0);
}

bool UWW3VfxDirector::EnsurePoolActor()
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return false;
    }
    LoadAssetsOnce();
    if (bPoolInitialized && IsValid(PoolActor))
    {
        return true;
    }

    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    PoolActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!PoolActor)
    {
        return false;
    }

    USceneComponent* Root = NewObject<USceneComponent>(PoolActor, TEXT("VfxPoolRoot"));
    PoolActor->SetRootComponent(Root);
    Root->RegisterComponent();
    PoolActor->SetActorEnableCollision(false);
    PoolActor->SetActorTickEnabled(false);

    for (int32 i = 0; i < BucketCount; ++i)
    {
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(
            PoolActor, *FString::Printf(TEXT("VfxBucketISM_%d"), i));
        ISM->SetupAttachment(Root);
        ISM->SetStaticMesh(QuadMesh);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCastShadow(false);
        ISM->bReceivesDecals = false;
        ISM->bAffectDynamicIndirectLighting = false;
        ISM->bAffectDistanceFieldLighting = false;
        ISM->SetMobility(EComponentMobility::Movable);
        ISM->SetNumCustomDataFloats(NumCustomDataFloats);
        // Disable distance culling quirks on large smoke plumes; frustum culling uses dynamic bounds
        ISM->SetCullDistances(0, 0);
        if (BucketMaterials[i])
        {
            UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BucketMaterials[i], PoolActor);
            ISM->SetMaterial(0, MID ? static_cast<UMaterialInterface*>(MID) : BucketMaterials[i].Get());
        }
        ISM->RegisterComponent();
        BucketISMs[i] = ISM;
    }

    // Pool of 4 reusable flash point lights (no shadows, brief detonation pop only)
    FlashLights.SetNum(MaxFlashLights);
    for (int32 i = 0; i < MaxFlashLights; ++i)
    {
        UPointLightComponent* PL = NewObject<UPointLightComponent>(
            PoolActor, *FString::Printf(TEXT("VfxFlashLight_%d"), i));
        PL->SetupAttachment(Root);
        PL->SetCastShadows(false);
        PL->SetIntensity(0.f);
        PL->SetAttenuationRadius(600.f);
        PL->SetVisibility(false);
        PL->SetMobility(EComponentMobility::Movable);
        PL->RegisterComponent();
        FlashLights[i].Light = PL;
        FlashLights[i].bActive = false;
    }

    bPoolInitialized = true;
    RefreshSunDirection();
    return true;
}

void UWW3VfxDirector::RefreshSunDirection()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    FLinearColor SunCol(1.28f, 1.15f, 0.96f, 1.f);
    for (TActorIterator<ADirectionalLight> It(World); It; ++It)
    {
        if (ADirectionalLight* Sun = *It)
        {
            // Light shines along forward axis, so direction *toward* the sun is -Forward
            CachedSunDir = -Sun->GetActorForwardVector().GetSafeNormal();
            SunCol = Sun->GetLightColor();
            break;
        }
    }

    for (UInstancedStaticMeshComponent* ISM : BucketISMs)
    {
        if (!ISM)
        {
            continue;
        }
        if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(ISM->GetMaterial(0)))
        {
            MID->SetVectorParameterValue(TEXT("SunDirection"), FLinearColor(CachedSunDir.X, CachedSunDir.Y, CachedSunDir.Z, 0.f));
            MID->SetVectorParameterValue(TEXT("SunColor"), SunCol * 1.18f);
        }
    }
}

void UWW3VfxDirector::ClearAll()
{
    for (int32 i = 0; i < BucketCount; ++i)
    {
        Buckets[i].Reset();
        if (i < BucketISMs.Num() && BucketISMs[i])
        {
            BucketISMs[i]->ClearInstances();
        }
    }
    for (FWW3VfxEmitter& Em : Emitters)
    {
        if (Em.NiagaraComp.IsValid())
        {
            Em.NiagaraComp->Deactivate();
        }
    }
    Emitters.Reset();
    for (FWW3VfxFlashLight& FL : FlashLights)
    {
        FL.bActive = false;
        FL.Age = 0.f;
        if (FL.Light)
        {
            FL.Light->SetIntensity(0.f);
            FL.Light->SetVisibility(false);
        }
    }
    TotalLiveParticles = 0;
    ActiveShowcaseDemoTimer = 0.f;
    for (FWW3VfxDecalSlot& Slot : BattleScars)
    {
        Slot.bActive = false;
        Slot.FadeTimer = -1.f;
        Slot.Age = 0.f;
        if (Slot.Decal)
        {
            Slot.Decal->SetVisibility(false);
        }
    }
    BattleScarWriteIdx = 0;
    GTrackRutWriteCursors.FindOrAdd(this) = 0;
    RecentExplosions.Reset();
}

int32 UWW3VfxDirector::GetActiveSmokeColumnCount() const
{
    int32 Count = 0;
    for (const FWW3VfxEmitter& Em : Emitters)
    {
        if (Em.bActive && (Em.Kind == FWW3VfxEmitter::EKind::SmokeColumn || Em.Kind == FWW3VfxEmitter::EKind::WreckFire))
        {
            ++Count;
        }
    }
    return Count;
}

void UWW3VfxDirector::EnforceSmokeColumnCap()
{
    while (GetActiveSmokeColumnCount() >= MaxSmokeColumns)
    {
        int32 OldestIdx = INDEX_NONE;
        float OldestRemaining = FLT_MAX;
        for (int32 i = 0; i < Emitters.Num(); ++i)
        {
            const FWW3VfxEmitter& Em = Emitters[i];
            if (Em.bActive && (Em.Kind == FWW3VfxEmitter::EKind::SmokeColumn || Em.Kind == FWW3VfxEmitter::EKind::WreckFire))
            {
                const float Rem = Em.Duration - Em.Age;
                if (Rem < OldestRemaining)
                {
                    OldestRemaining = Rem;
                    OldestIdx = i;
                }
            }
        }
        if (OldestIdx == INDEX_NONE)
        {
            break;
        }
        if (Emitters[OldestIdx].NiagaraComp.IsValid())
        {
            Emitters[OldestIdx].NiagaraComp->Deactivate();
        }
        Emitters.RemoveAtSwap(OldestIdx);
    }
}

void UWW3VfxDirector::PushParticle(EWW3VfxBucket Bucket, const FWW3VfxParticle& Particle, bool bEvictOldestIfFull)
{
    const int32 Idx = static_cast<int32>(Bucket);
    if (TotalLiveParticles >= MaxLiveParticles)
    {
        if (!bEvictOldestIfFull)
        {
            return;
        }
        // Evict from the same bucket first, else from DustTrailTan / SmokePuffGrey
        int32 EvictBucket = (Buckets[Idx].Num() > 0) ? Idx
            : (Buckets[static_cast<int32>(EWW3VfxBucket::DustTrailTan)].Num() > 0 ? static_cast<int32>(EWW3VfxBucket::DustTrailTan)
            : (Buckets[static_cast<int32>(EWW3VfxBucket::SmokePuffGrey)].Num() > 0 ? static_cast<int32>(EWW3VfxBucket::SmokePuffGrey) : INDEX_NONE));
        if (EvictBucket == INDEX_NONE)
        {
            return;
        }
        Buckets[EvictBucket].RemoveAtSwap(0, 1, EAllowShrinking::No);
        TotalLiveParticles = FMath::Max(0, TotalLiveParticles - 1);
    }

    Buckets[Idx].Add(Particle);
    ++TotalLiveParticles;
}

void UWW3VfxDirector::SpawnFlashLight(const FVector& WorldLoc, const FLinearColor& Color, float Intensity, float RadiusCm, float DurationSec)
{
    if (!EnsurePoolActor() || FlashLights.Num() == 0)
    {
        return;
    }

    // Reuse inactive slot, else steal oldest/most-decayed active light
    int32 BestIdx = 0;
    float BestScore = -1.f;
    for (int32 i = 0; i < FlashLights.Num(); ++i)
    {
        if (!FlashLights[i].bActive)
        {
            BestIdx = i;
            break;
        }
        const float Progress = FlashLights[i].Age / FMath::Max(FlashLights[i].Duration, 0.01f);
        if (Progress > BestScore)
        {
            BestScore = Progress;
            BestIdx = i;
        }
    }

    FWW3VfxFlashLight& FL = FlashLights[BestIdx];
    FL.Age = 0.f;
    FL.Duration = FMath::Max(DurationSec, 0.06f);
    FL.PeakIntensity = Intensity;
    FL.bActive = true;
    if (FL.Light)
    {
        FL.Light->SetWorldLocation(WorldLoc);
        FL.Light->SetLightColor(Color);
        FL.Light->SetAttenuationRadius(RadiusCm);
        FL.Light->SetIntensity(Intensity);
        FL.Light->SetVisibility(true);
    }
}

int32 UWW3VfxDirector::RegisterEmitter(const FWW3VfxEmitter& Emitter)
{
    if (Emitter.Kind == FWW3VfxEmitter::EKind::SmokeColumn || Emitter.Kind == FWW3VfxEmitter::EKind::WreckFire)
    {
        EnforceSmokeColumnCap();
    }
    FWW3VfxEmitter Copy = Emitter;
    Copy.Handle = NextEmitterHandle++;
    Copy.bActive = true;
    Emitters.Add(Copy);
    return Copy.Handle;
}

void UWW3VfxDirector::StopEmitter(int32 Handle)
{
    if (Handle <= 0)
    {
        return;
    }
    for (int32 i = Emitters.Num() - 1; i >= 0; --i)
    {
        if (Emitters[i].Handle == Handle)
        {
            if (Emitters[i].NiagaraComp.IsValid())
            {
                Emitters[i].NiagaraComp->Deactivate();
            }
            Emitters.RemoveAtSwap(i);
            return;
        }
    }
}

bool UWW3VfxDirector::TryConsumeNiagaraBudget()
{
    if (GFrameCounter != LastNiagaraFrame)
    {
        LastNiagaraFrame = GFrameCounter;
        NiagaraSpawnsThisFrame = 0;
    }
    if (NiagaraSpawnsThisFrame >= MaxNiagaraSpawnsPerFrame)
    {
        return false;
    }
    ++NiagaraSpawnsThisFrame;
    return true;
}

UNiagaraComponent* UWW3VfxDirector::TrySpawnNiagaraSystemAt(UNiagaraSystem* System, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
{
    if (CVarVfxUseNiagara.GetValueOnGameThread() == 0 || !System || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return nullptr;
    }
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || !TryConsumeNiagaraBudget())
    {
        return nullptr;
    }
    return UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World, System, Loc, Rot, Scale, true, true, ENCPoolMethod::AutoRelease, true);
}

UNiagaraComponent* UWW3VfxDirector::TryAttachNiagaraSystem(UNiagaraSystem* System, USceneComponent* Parent, const FVector& Scale)
{
    if (CVarVfxUseNiagara.GetValueOnGameThread() == 0 || !System || !Parent || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return nullptr;
    }
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || !TryConsumeNiagaraBudget())
    {
        return nullptr;
    }
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
        System, Parent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
    if (Comp)
    {
        Comp->SetRelativeScale3D(Scale);
    }
    return Comp;
}

UNiagaraComponent* UWW3VfxDirector::TrySpawnNiagaraAt(EWW3VfxBucket Bucket, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
{
    const int32 Idx = static_cast<int32>(Bucket);
    if (!NiagaraSystems.IsValidIndex(Idx) || !NiagaraSystems[Idx])
    {
        return nullptr;
    }
    return TrySpawnNiagaraSystemAt(NiagaraSystems[Idx].Get(), Loc, Rot, Scale);
}

UNiagaraComponent* UWW3VfxDirector::TryAttachNiagara(EWW3VfxBucket Bucket, USceneComponent* Parent, const FVector& Scale)
{
    const int32 Idx = static_cast<int32>(Bucket);
    if (!NiagaraSystems.IsValidIndex(Idx) || !NiagaraSystems[Idx])
    {
        return nullptr;
    }
    return TryAttachNiagaraSystem(NiagaraSystems[Idx].Get(), Parent, Scale);
}

FLinearColor UWW3VfxDirector::GetSurfaceDustColor(EWW3VfxSurface Surface) const
{
    switch (Surface)
    {
    case EWW3VfxSurface::Sand:     return FLinearColor(0.95f, 0.85f, 0.68f, 1.f);
    case EWW3VfxSurface::Dirt:     return FLinearColor(0.68f, 0.56f, 0.42f, 1.f);
    case EWW3VfxSurface::Concrete: return FLinearColor(0.78f, 0.77f, 0.74f, 1.f);
    case EWW3VfxSurface::Metal:    return FLinearColor(0.55f, 0.55f, 0.54f, 1.f);
    case EWW3VfxSurface::Water:    return FLinearColor(0.88f, 0.92f, 0.96f, 1.f);
    case EWW3VfxSurface::Snow:     return FLinearColor(0.94f, 0.96f, 1.00f, 1.f);
    default:                       return FLinearColor::White;
    }
}

FLinearColor UWW3VfxDirector::GetSurfaceDebrisTint(EWW3VfxSurface Surface) const
{
    switch (Surface)
    {
    case EWW3VfxSurface::Sand:     return FLinearColor(0.88f, 0.76f, 0.58f, 1.f);
    case EWW3VfxSurface::Dirt:     return FLinearColor(0.62f, 0.48f, 0.35f, 1.f);
    case EWW3VfxSurface::Concrete: return FLinearColor(0.72f, 0.71f, 0.68f, 1.f);
    case EWW3VfxSurface::Metal:    return FLinearColor(0.45f, 0.44f, 0.42f, 1.f);
    case EWW3VfxSurface::Water:    return FLinearColor(0.82f, 0.88f, 0.94f, 1.f);
    case EWW3VfxSurface::Snow:     return FLinearColor(0.92f, 0.95f, 1.00f, 1.f);
    default:                       return FLinearColor::White;
    }
}

// ---------------------------------------------------------------------------
// Public Combat VFX Triggers
// ---------------------------------------------------------------------------

void UWW3VfxDirector::PlayExplosionScaled(float Scale, const FVector& WorldLoc, EWW3VfxSurface Surface)
{
    EWW3VfxExplosionSize Size = EWW3VfxExplosionSize::Medium;
    if (Scale < 0.75f)
    {
        Size = EWW3VfxExplosionSize::Small;
    }
    else if (Scale < 1.35f)
    {
        Size = EWW3VfxExplosionSize::Medium;
    }
    else if (Scale < 2.0f)
    {
        Size = EWW3VfxExplosionSize::Large;
    }
    else
    {
        Size = EWW3VfxExplosionSize::Massive;
    }
    PlayExplosion(Size, WorldLoc, Surface);
}

void UWW3VfxDirector::PlayExplosion(EWW3VfxExplosionSize Size, const FVector& WorldLoc, EWW3VfxSurface Surface)
{
    if (!EnsurePoolActor())
    {
        return;
    }

    // Deduplicate near-identical explosion calls within 0.08s & 160 UU so stacked callbacks never triple-blast!
    const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : FPlatformTime::Seconds();
    for (int32 i = RecentExplosions.Num() - 1; i >= 0; --i)
    {
        if (NowSec - RecentExplosions[i].TimeSec > 0.25)
        {
            RecentExplosions.RemoveAtSwap(i, 1, EAllowShrinking::No);
        }
    }
    bool bMatchedExisting = false;
    for (FRecentExplosionStamp& Stamp : RecentExplosions)
    {
        if ((NowSec - Stamp.TimeSec) <= 0.08 && FVector::DistSquared(Stamp.WorldLoc, WorldLoc) <= FMath::Square(160.f))
        {
            if (static_cast<uint8>(Stamp.Size) >= static_cast<uint8>(Size))
            {
                return;
            }
            Stamp.Size = Size;
            Stamp.TimeSec = NowSec;
            Stamp.WorldLoc = WorldLoc;
            bMatchedExisting = true;
            break;
        }
    }
    if (!bMatchedExisting)
    {
        if (RecentExplosions.Num() >= 64)
        {
            int32 OldestIdx = 0;
            for (int32 i = 1; i < RecentExplosions.Num(); ++i)
            {
                if (RecentExplosions[i].TimeSec < RecentExplosions[OldestIdx].TimeSec)
                {
                    OldestIdx = i;
                }
            }
            RecentExplosions[OldestIdx] = { WorldLoc, NowSec, Size };
        }
        else
        {
            RecentExplosions.Add({ WorldLoc, NowSec, Size });
        }
    }

    float CoreScale = 1.f;
    int32 FirePuffs = 4;
    int32 ClodCount = 8;
    int32 SparkCount = 10;
    float FireStartCm = 205.f;
    float FireEndCm = 390.f;
    float DustRingStartCm = 160.f;
    float DustRingEndCm = 440.f;
    float SmokeColDur = 36.f;
    float SmokeColScale = 0.80f;
    float FlashIntensity = 18000.f;
    float FlashRadius = 2100.f;
    float FlashDur = 0.30f;
    float CoreFlashSize = 210.f;
    float CoreFlashDur = 0.08f;
    bool bSpawnColumn = true;

    switch (Size)
    {
    case EWW3VfxExplosionSize::Small:
        CoreScale = 0.72f; FirePuffs = 3; ClodCount = 5; SparkCount = 6;
        FireStartCm = 165.f; FireEndCm = 330.f;
        DustRingStartCm = 105.f; DustRingEndCm = 290.f;
        SmokeColDur = 14.f; SmokeColScale = 0.45f;
        FlashIntensity = 12000.f; FlashRadius = 1650.f; FlashDur = 0.24f;
        CoreFlashSize = 160.f; CoreFlashDur = 0.08f;
        break;
    case EWW3VfxExplosionSize::Medium:
        CoreScale = 1.00f; FirePuffs = 4; ClodCount = 8; SparkCount = 10;
        FireStartCm = 210.f; FireEndCm = 400.f;
        DustRingStartCm = 165.f; DustRingEndCm = 470.f;
        SmokeColDur = 36.f; SmokeColScale = 0.80f;
        FlashIntensity = 18000.f; FlashRadius = 2100.f; FlashDur = 0.30f;
        CoreFlashSize = 230.f; CoreFlashDur = 0.09f;
        break;
    case EWW3VfxExplosionSize::Large:
        CoreScale = 1.38f; FirePuffs = 6; ClodCount = 12; SparkCount = 14;
        FireStartCm = 255.f; FireEndCm = 490.f;
        DustRingStartCm = 235.f; DustRingEndCm = 680.f;
        SmokeColDur = 62.f; SmokeColScale = 1.22f;
        FlashIntensity = 30000.f; FlashRadius = 2850.f; FlashDur = 0.36f;
        CoreFlashSize = 310.f; CoreFlashDur = 0.11f;
        break;
    case EWW3VfxExplosionSize::Massive:
        CoreScale = 1.85f; FirePuffs = 9; ClodCount = 18; SparkCount = 20;
        FireStartCm = 340.f; FireEndCm = 660.f;
        DustRingStartCm = 350.f; DustRingEndCm = 1350.f;
        SmokeColDur = 95.f; SmokeColScale = 1.65f;
        FlashIntensity = 48000.f; FlashRadius = 4200.f; FlashDur = 0.52f;
        CoreFlashSize = 460.f; CoreFlashDur = 0.14f;
        break;
    }

    // Layer 0) GPU Niagara combat blast (layered cleanly WITH CPU ISM dust rings, clods, embers, smoke columns & craters!)
    const FRotator RandBlastRot(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
    TrySpawnNiagaraAt(EWW3VfxBucket::ExplosionFireball, WorldLoc, RandBlastRot, FVector(CoreScale));
    if (Size == EWW3VfxExplosionSize::Massive || Size == EWW3VfxExplosionSize::Large)
    {
        TrySpawnNiagaraSystemAt(NS_WW3_ArtilleryBlast.Get(), WorldLoc, RandBlastRot,
            FVector(Size == EWW3VfxExplosionSize::Massive ? 1.15f : 0.78f));
        if (Size == EWW3VfxExplosionSize::Massive && Surface != EWW3VfxSurface::Water)
        {
            TrySpawnNiagaraSystemAt(NS_WW3_WreckFireSmoke.Get(), WorldLoc + FVector(0.f, 0.f, 45.f), RandBlastRot, FVector(1.35f));
        }
    }
    else
    {
        TrySpawnNiagaraSystemAt(NS_WW3_SmallExplosion.Get(), WorldLoc, RandBlastRot, FVector(CoreScale * 0.55f));
    }

    // Stage 1) Blinding hot core flash (~0.08s) + dynamic terrain-illuminating flash light
    SpawnFlashLight(WorldLoc + FVector(0.f, 0.f, 95.f * CoreScale), FLinearColor(1.0f, 0.66f, 0.24f), FlashIntensity, FlashRadius, FlashDur);
    {
        FWW3VfxParticle CoreFlash;
        CoreFlash.Position = WorldLoc + FVector(0.f, 0.f, 75.f * CoreScale);
        CoreFlash.OriginZ = WorldLoc.Z;
        CoreFlash.Tint = (Surface == EWW3VfxSurface::Water)
            ? FLinearColor(0.92f, 0.96f, 1.0f)
            : FLinearColor(1.0f, 0.92f, 0.68f);
        CoreFlash.Lifetime = CoreFlashDur;
        CoreFlash.StartSizeCm = CoreFlashSize;
        CoreFlash.EndSizeCm = CoreFlashSize * 2.15f;
        CoreFlash.RollDeg = FMath::FRandRange(0.f, 360.f);
        CoreFlash.PeakAlpha = 1.0f;
        CoreFlash.FadeInFrac = 0.0f;
        CoreFlash.FadeOutStart = 0.20f;
        CoreFlash.EmissiveBoost = (Size == EWW3VfxExplosionSize::Massive) ? 8.5f : 6.2f;
        CoreFlash.FrameOffset = float(FMath::RandRange(0, 15));
        CoreFlash.FrameRate = 0.f;
        CoreFlash.NumFrames = 16;
        PushParticle(EWW3VfxBucket::MuzzleFlashStar, CoreFlash, true);
    }

    // Stage 2) Multi-puff 3D expanding fireball cluster (staggered vertical + radial puffs for genuine 3D volume from every RTS angle!)
    for (int32 i = 0; i < FirePuffs; ++i)
    {
        const bool bCenter = (i == 0);
        const bool bUpperTower = (Size == EWW3VfxExplosionSize::Massive && i >= 6) || (Size == EWW3VfxExplosionSize::Large && i == 5);
        const float RadialAng = (2.f * PI * static_cast<float>(i)) / static_cast<float>(FMath::Max(1, FirePuffs - 1)) + FMath::FRandRange(-0.3f, 0.3f);
        const float RadialDist = bCenter ? 0.f : (bUpperTower ? FMath::FRandRange(18.f, 65.f) : FMath::FRandRange(48.f, 118.f) * CoreScale);
        const float VertOff = bCenter ? 0.f : (bUpperTower ? (160.f + (i - 5) * 125.f) : FMath::FRandRange(18.f, 92.f) * CoreScale);
        const FVector Jitter = FVector(FMath::Cos(RadialAng) * RadialDist, FMath::Sin(RadialAng) * RadialDist, VertOff);

        FWW3VfxParticle P;
        P.Position = WorldLoc + Jitter + FVector(0.f, 0.f, 52.f * CoreScale);
        P.OriginZ = WorldLoc.Z;
        P.Velocity = bUpperTower
            ? FVector(FMath::Cos(RadialAng) * 42.f, FMath::Sin(RadialAng) * 42.f, FMath::FRandRange(220.f, 340.f))
            : (bCenter
                ? FVector(0.f, 0.f, FMath::FRandRange(65.f, 115.f) * CoreScale)
                : FVector(FMath::Cos(RadialAng) * FMath::FRandRange(85.f, 185.f) * CoreScale,
                          FMath::Sin(RadialAng) * FMath::FRandRange(85.f, 185.f) * CoreScale,
                          FMath::FRandRange(75.f, 165.f) * CoreScale));
        // Rich incandescent orange-gold tint preserves sharp golden flame tongues & dark soot edges under ACES!
        P.Tint = (Surface == EWW3VfxSurface::Water)
            ? FLinearColor(0.88f, 0.92f, 0.95f)
            : (bUpperTower ? FLinearColor(1.0f, 0.54f, 0.12f) : FLinearColor(1.0f, 0.44f, 0.06f));
        P.Lifetime = bCenter ? FMath::FRandRange(1.05f, 1.38f)
            : (bUpperTower ? FMath::FRandRange(1.25f, 1.65f) : FMath::FRandRange(0.62f, 1.02f));
        P.StartSizeCm = bCenter ? FireStartCm : (bUpperTower ? FireStartCm * 0.90f : FireStartCm * FMath::FRandRange(0.68f, 0.88f));
        P.EndSizeCm = bCenter ? FireEndCm : (bUpperTower ? FireEndCm * 1.18f : FireEndCm * FMath::FRandRange(0.75f, 0.98f));
        P.Drag = bUpperTower ? 1.6f : 2.5f;
        P.BuoyancyZ = bUpperTower ? 135.f : 64.f;
        P.WindScale = bUpperTower ? 0.24f : 0.14f;
        P.RollDeg = FMath::FRandRange(-18.f, 18.f);
        P.RollSpeedDeg = FMath::FRandRange(-18.f, 18.f);
        P.PeakAlpha = bCenter ? 0.98f : 0.90f;
        P.FadeInFrac = bUpperTower ? 0.08f : 0.015f;
        P.FadeOutStart = 0.58f;
        P.EmissiveBoost = (Surface == EWW3VfxSurface::Water) ? 0.0f : (bUpperTower ? 2.75f : 2.25f);
        P.NumFrames = 64;
        P.FrameOffset = bCenter ? 0.f : FMath::FRandRange(0.f, 6.f);
        P.FrameRate = (bCenter || bUpperTower) ? (64.f / P.Lifetime) : (32.f / P.Lifetime);
        P.FlipX = (i % 2 == 0) ? 1.f : -1.f;
        PushParticle(EWW3VfxBucket::ExplosionFireball, P, /*bEvictOldestIfFull=*/true);
    }

    // Sample terrain surface normal so ground shockwave dust ring aligns strictly with hillside/slope!
    FVector GroundNormal = FVector::UpVector;
    if (UWorld* World = GetWorld(); World && Surface != EWW3VfxSurface::Water)
    {
        FHitResult NormHit;
        FCollisionQueryParams NQP(SCENE_QUERY_STAT(WW3BlastNormal), false);
        if (World->LineTraceSingleByObjectType(
                NormHit,
                WorldLoc + FVector(0.f, 0.f, 240.f),
                WorldLoc - FVector(0.f, 0.f, 400.f),
                FCollisionObjectQueryParams(ECC_WorldStatic),
                NQP) && !NormHit.ImpactNormal.IsNearlyZero())
        {
            GroundNormal = NormHit.ImpactNormal.GetSafeNormal();
        }
    }

    // Stage 3) Wide expanding terrain-slope-aligned ground dust shockwave ring + radial blast base puffs
    const FLinearColor DustCol = GetSurfaceDustColor(Surface);
    {
        FWW3VfxParticle Ring;
        Ring.Position = WorldLoc + GroundNormal * 14.f;
        Ring.OriginZ = WorldLoc.Z;
        Ring.Tint = DustCol;
        Ring.Lifetime = (Size == EWW3VfxExplosionSize::Massive) ? FMath::FRandRange(1.35f, 1.80f) : FMath::FRandRange(0.88f, 1.25f);
        Ring.StartSizeCm = DustRingStartCm;
        Ring.EndSizeCm = FMath::Min(DustRingEndCm, Size == EWW3VfxExplosionSize::Massive ? 1450.f : 760.f);
        Ring.AspectX = FMath::FRandRange(0.94f, 1.08f);
        Ring.AspectY = FMath::FRandRange(0.94f, 1.08f);
        Ring.RollDeg = FMath::FRandRange(0.f, 360.f);
        Ring.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
        Ring.PeakAlpha = (Size == EWW3VfxExplosionSize::Massive) ? 0.68f : 0.50f;
        Ring.FadeInFrac = 0.04f;
        Ring.FadeOutStart = 0.38f;
        Ring.NumFrames = 64;
        Ring.FrameRate = 64.f / Ring.Lifetime;
        Ring.WindScale = 0.08f;
        Ring.bGroundAligned = true;
        Ring.GroundNormal = GroundNormal;
        Ring.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::DustBurstTan, Ring, true);
    }
    if (Surface != EWW3VfxSurface::Water)
    {
        const int32 RadialPuffs = (Size == EWW3VfxExplosionSize::Massive) ? 6 : 3;
        const float BaseAng = FMath::FRandRange(0.f, 2.f * PI);
        for (int32 k = 0; k < RadialPuffs; ++k)
        {
            const float Ang = BaseAng + static_cast<float>(k) * (2.f * PI / static_cast<float>(RadialPuffs)) + FMath::FRandRange(-0.35f, 0.35f);
            const float PushSpd = (Size == EWW3VfxExplosionSize::Massive) ? 285.f : 110.f;
            FWW3VfxParticle SandBlast;
            SandBlast.Position = WorldLoc + FVector(FMath::Cos(Ang) * 42.f * CoreScale, FMath::Sin(Ang) * 42.f * CoreScale, 18.f);
            SandBlast.OriginZ = WorldLoc.Z;
            SandBlast.Velocity = FVector(FMath::Cos(Ang) * PushSpd, FMath::Sin(Ang) * PushSpd, Size == EWW3VfxExplosionSize::Massive ? 28.f : 0.f);
            SandBlast.Tint = DustCol;
            SandBlast.Lifetime = (Size == EWW3VfxExplosionSize::Massive) ? FMath::FRandRange(1.35f, 1.85f) : FMath::FRandRange(0.95f, 1.30f);
            SandBlast.StartSizeCm = (Size == EWW3VfxExplosionSize::Massive) ? 260.f : 165.f;
            SandBlast.EndSizeCm = (Size == EWW3VfxExplosionSize::Massive) ? 820.f : 480.f;
            SandBlast.AspectX = FMath::FRandRange(0.96f, 1.14f);
            SandBlast.AspectY = FMath::FRandRange(0.96f, 1.14f);
            SandBlast.Drag = (Size == EWW3VfxExplosionSize::Massive) ? 1.8f : 2.4f;
            SandBlast.WindScale = 0.14f;
            SandBlast.RollDeg = FMath::FRandRange(0.f, 360.f);
            SandBlast.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
            SandBlast.PeakAlpha = (Size == EWW3VfxExplosionSize::Massive) ? 0.56f : 0.42f;
            SandBlast.FadeInFrac = 0.04f;
            SandBlast.FadeOutStart = 0.38f;
            SandBlast.NumFrames = 64;
            SandBlast.FrameOffset = FMath::FRandRange(0.f, 6.f);
            SandBlast.FrameRate = 58.f / SandBlast.Lifetime;
            SandBlast.bGroundAligned = true;
            SandBlast.GroundNormal = GroundNormal;
            SandBlast.FlipX = (k % 2 == 0) ? 1.f : -1.f;
            PushParticle(EWW3VfxBucket::DustBurstTan, SandBlast, true);
        }
    }

    // Layer 3a) 12 dark jagged dirt/charcoal clods & splinters (Frames 0..9, 11..24 cm, darker earth tint 0.24..0.38)
    const FLinearColor DebrisTint = GetSurfaceDebrisTint(Surface);
    for (int32 i = 0; i < ClodCount; ++i)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float HorizSpd = FMath::FRandRange(210.f, 740.f) * FMath::Clamp(CoreScale, 0.78f, 1.50f);
        FWW3VfxParticle Chunk;
        Chunk.Position = WorldLoc + FVector(FMath::Cos(Ang) * 24.f * CoreScale, FMath::Sin(Ang) * 24.f * CoreScale, 26.f);
        Chunk.Velocity = FVector(FMath::Cos(Ang) * HorizSpd, FMath::Sin(Ang) * HorizSpd, FMath::FRandRange(440.f, 1140.f) * FMath::Sqrt(CoreScale));
        Chunk.FrameOffset = float(FMath::RandRange(0, 9));
        Chunk.FrameRate = 0.f;
        Chunk.NumFrames = 16;
        Chunk.Tint = DebrisTint * FMath::FRandRange(0.24f, 0.38f);
        Chunk.EmissiveBoost = 0.f;
        Chunk.Lifetime = FMath::FRandRange(1.1f, 2.2f);
        Chunk.StartSizeCm = FMath::FRandRange(11.f, 24.f) * FMath::Clamp(CoreScale, 0.85f, 1.30f);
        Chunk.EndSizeCm = Chunk.StartSizeCm;
        Chunk.Drag = 0.35f;
        Chunk.GravityZ = -1180.f;
        Chunk.WindScale = 0.04f;
        Chunk.RollDeg = FMath::FRandRange(0.f, 360.f);
        Chunk.RollSpeedDeg = FMath::FRandRange(-480.f, 480.f);
        Chunk.PeakAlpha = 0.98f;
        Chunk.FadeInFrac = 0.01f;
        Chunk.FadeOutStart = 0.78f;
        Chunk.bUseGravityBounce = true;
        Chunk.GroundZ = WorldLoc.Z + 6.f;
        Chunk.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::Debris, Chunk, false);
    }

    // Layer 3b) 14 bright glowing orange-gold flying sparks/embers (Frames 10..15, EmissiveBoost=6.5, crisp ballistic arcs!)
    if (Surface != EWW3VfxSurface::Water)
    {
        for (int32 i = 0; i < SparkCount; ++i)
        {
            const float Ang = (2.f * PI * float(i) / float(FMath::Max(SparkCount, 1))) + FMath::FRandRange(-0.26f, 0.26f);
            const float HorizSpd = FMath::FRandRange(340.f, 960.f) * FMath::Clamp(CoreScale, 0.80f, 1.45f);
            FWW3VfxParticle Spark;
            Spark.Position = WorldLoc + FVector(FMath::Cos(Ang) * 20.f * CoreScale, FMath::Sin(Ang) * 20.f * CoreScale, 42.f * CoreScale);
            Spark.Velocity = FVector(FMath::Cos(Ang) * HorizSpd, FMath::Sin(Ang) * HorizSpd, FMath::FRandRange(480.f, 1260.f) * FMath::Sqrt(CoreScale));
            Spark.FrameOffset = float(FMath::RandRange(10, 15));
            Spark.FrameRate = 0.f;
            Spark.NumFrames = 16;
            Spark.Tint = FLinearColor(1.0f, FMath::FRandRange(0.72f, 0.88f), FMath::FRandRange(0.24f, 0.42f));
            Spark.EmissiveBoost = 6.5f;
            Spark.Lifetime = FMath::FRandRange(0.65f, 1.35f);
            Spark.StartSizeCm = FMath::FRandRange(14.f, 26.f) * FMath::Clamp(CoreScale, 0.85f, 1.25f);
            Spark.EndSizeCm = Spark.StartSizeCm * 0.52f;
            Spark.Drag = 0.55f;
            Spark.GravityZ = -1050.f;
            Spark.WindScale = 0.08f;
            Spark.RollDeg = FMath::FRandRange(0.f, 360.f);
            Spark.RollSpeedDeg = FMath::FRandRange(-260.f, 260.f);
            Spark.PeakAlpha = 1.0f;
            Spark.FadeInFrac = 0.01f;
            Spark.FadeOutStart = 0.55f;
            Spark.bUseGravityBounce = true;
            Spark.GroundZ = WorldLoc.Z + 8.f;
            Spark.FlipX = (FMath::RandBool() ? 1.f : -1.f);
            PushParticle(EWW3VfxBucket::Debris, Spark, true);
        }
    }

    // Stage 4) Tall billowing organic dark-soot smoke column rising out of ALL blasts (proportional scale) + towering mushroom stem & toroidal cap on Massive/Superweapon blasts!
    if (bSpawnColumn && Surface != EWW3VfxSurface::Water)
    {
        SpawnSmokeColumn(WorldLoc + FVector(0.f, 0.f, 30.f), SmokeColDur, SmokeColScale);
        if (Size == EWW3VfxExplosionSize::Massive)
        {
            // Towering mushroom stem stack
            for (int32 s = 0; s < 8; ++s)
            {
                const float HeightFrac = static_cast<float>(s) / 7.f;
                FWW3VfxParticle Stem;
                Stem.Position = WorldLoc + FVector(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), 85.f + HeightFrac * 680.f);
                Stem.OriginZ = WorldLoc.Z;
                Stem.Velocity = FVector(FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(-24.f, 24.f), FMath::Lerp(240.f, 420.f, HeightFrac));
                Stem.Tint = FMath::Lerp(FLinearColor(0.32f, 0.24f, 0.18f), FLinearColor(0.46f, 0.42f, 0.38f), HeightFrac);
                Stem.Lifetime = FMath::FRandRange(10.5f, 15.5f);
                Stem.StartSizeCm = FMath::Lerp(190.f, 260.f, HeightFrac);
                Stem.EndSizeCm = FMath::Lerp(420.f, 620.f, HeightFrac);
                Stem.Drag = 0.85f;
                Stem.BuoyancyZ = 72.f;
                Stem.WindScale = 0.42f;
                Stem.WindShearPer1000Cm = 0.55f;
                Stem.RollDeg = FMath::FRandRange(0.f, 360.f);
                Stem.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
                Stem.PeakAlpha = 0.72f;
                Stem.FadeInFrac = 0.08f;
                Stem.FadeOutStart = 0.48f;
                Stem.FrameOffset = FMath::FRandRange(0.f, 63.f);
                Stem.FrameRate = 16.f;
                Stem.NumFrames = 64;
                Stem.bLoop = true;
                Stem.FlipX = (s % 2 == 0) ? 1.f : -1.f;
                PushParticle(EWW3VfxBucket::SmokeColumnDark, Stem, true);
            }
            // Billowing toroidal mushroom cap
            for (int32 c = 0; c < 10; ++c)
            {
                const float Ang = (2.f * PI * static_cast<float>(c)) / 10.f + FMath::FRandRange(-0.18f, 0.18f);
                FWW3VfxParticle Cap;
                Cap.Position = WorldLoc + FVector(FMath::Cos(Ang) * 145.f, FMath::Sin(Ang) * 145.f, FMath::FRandRange(760.f, 940.f));
                Cap.OriginZ = WorldLoc.Z;
                Cap.Velocity = FVector(FMath::Cos(Ang) * FMath::FRandRange(220.f, 320.f), FMath::Sin(Ang) * FMath::FRandRange(220.f, 320.f), FMath::FRandRange(110.f, 195.f));
                Cap.Tint = (c % 2 == 0) ? FLinearColor(0.54f, 0.46f, 0.38f) : FLinearColor(0.38f, 0.35f, 0.32f);
                Cap.Lifetime = FMath::FRandRange(12.5f, 18.0f);
                Cap.StartSizeCm = FMath::FRandRange(280.f, 360.f);
                Cap.EndSizeCm = FMath::FRandRange(740.f, 960.f);
                Cap.AspectX = 1.24f;
                Cap.AspectY = 0.82f;
                Cap.Drag = 0.95f;
                Cap.BuoyancyZ = 48.f;
                Cap.WindScale = 0.48f;
                Cap.WindShearPer1000Cm = 0.65f;
                Cap.RollDeg = FMath::FRandRange(0.f, 360.f);
                Cap.RollSpeedDeg = FMath::FRandRange(-12.f, 12.f);
                Cap.PeakAlpha = 0.74f;
                Cap.FadeInFrac = 0.08f;
                Cap.FadeOutStart = 0.50f;
                Cap.FrameOffset = FMath::FRandRange(0.f, 63.f);
                Cap.FrameRate = 15.f;
                Cap.NumFrames = 64;
                Cap.bLoop = true;
                Cap.FlipX = (c % 2 == 0) ? 1.f : -1.f;
                PushParticle(EWW3VfxBucket::SmokeColumnDark, Cap, true);
            }
        }
    }

    // Stage 5) Larger unmistakable dark charred crater decal right underneath every blast (up to 950 cm on Massive/Superweapons!)
    if (Surface != EWW3VfxSurface::Water)
    {
        float CraterRad = 260.f;
        float InnerScorchRad = 0.f;
        bool bScorchOnly = (Surface == EWW3VfxSurface::Concrete || Surface == EWW3VfxSurface::Metal);
        switch (Size)
        {
        case EWW3VfxExplosionSize::Small:   CraterRad = 135.f; bScorchOnly = true; break;
        case EWW3VfxExplosionSize::Medium:  CraterRad = 260.f; InnerScorchRad = 185.f; break;
        case EWW3VfxExplosionSize::Large:   CraterRad = 380.f; InnerScorchRad = 260.f; break;
        case EWW3VfxExplosionSize::Massive: CraterRad = 720.f; InnerScorchRad = 460.f; break;
        }
        StampCraterDecal(WorldLoc, CraterRad, bScorchOnly);
        if (!bScorchOnly && InnerScorchRad > 0.f)
        {
            StampCraterDecal(WorldLoc + FVector(FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(-14.f, 14.f), 0.f), InnerScorchRad, true);
        }
    }
}

void UWW3VfxDirector::SpawnSmokePuff(const FVector& WorldLoc, float SizeCm, float DurationSec, const FLinearColor& Tint)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    FLinearColor SafeTint = Tint;
    if (SafeTint.GetLuminance() > 0.68f)
    {
        SafeTint = FLinearColor(0.68f, 0.63f, 0.56f, SafeTint.A);
    }
    FWW3VfxParticle P;
    P.Position = WorldLoc;
    P.OriginZ = WorldLoc.Z;
    P.Velocity = FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(34.f, 68.f));
    P.Tint = SafeTint;
    P.Lifetime = FMath::Clamp(DurationSec, 0.35f, 5.5f);
    P.StartSizeCm = FMath::Clamp(SizeCm * 0.55f, 30.f, 220.f);
    P.EndSizeCm = FMath::Clamp(SizeCm * 1.25f, 60.f, 360.f);
    P.AspectX = FMath::FRandRange(0.90f, 1.12f);
    P.AspectY = FMath::FRandRange(0.92f, 1.16f);
    P.Drag = 1.6f;
    P.BuoyancyZ = 18.f;
    P.WindScale = 0.55f;
    P.WindShearPer1000Cm = 0.35f;
    P.RollDeg = FMath::FRandRange(-180.f, 180.f);
    P.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
    P.PeakAlpha = FMath::Clamp(Tint.A * 0.42f, 0.14f, 0.34f);
    P.FadeInFrac = 0.08f;
    P.FadeOutStart = 0.42f;
    P.NumFrames = 64;
    P.FrameOffset = FMath::FRandRange(0.f, 12.f);
    P.FrameRate = 52.f / P.Lifetime;
    P.FlipX = (FMath::RandBool() ? 1.f : -1.f);
    const float Lum = SafeTint.GetLuminance();
    const EWW3VfxBucket Bucket = (Lum < 0.38f)
        ? EWW3VfxBucket::SmokeColumnDark
        : EWW3VfxBucket::SmokePuffGrey;
    PushParticle(Bucket, P, false);
}

void UWW3VfxDirector::SpawnDustPuff(const FVector& WorldLoc, float SizeCm, float DurationSec, const FLinearColor& Tint)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    FWW3VfxParticle D;
    D.Position = WorldLoc;
    D.OriginZ = WorldLoc.Z;
    D.Velocity = FVector(FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(8.f, 22.f));
    D.Tint = Tint;
    D.Lifetime = FMath::Clamp(DurationSec, 0.40f, 0.85f);
    D.StartSizeCm = FMath::Clamp(SizeCm * 0.48f, 35.f, 55.f);
    D.EndSizeCm = FMath::Clamp(SizeCm * 1.15f, 80.f, 130.f);
    D.AspectX = FMath::FRandRange(1.12f, 1.34f);
    D.AspectY = FMath::FRandRange(0.72f, 0.88f);
    D.Drag = 2.2f;
    D.BuoyancyZ = 4.f;
    D.WindScale = 0.45f;
    D.WindShearPer1000Cm = 0.15f;
    D.RollDeg = FMath::FRandRange(-180.f, 180.f);
    D.RollSpeedDeg = FMath::FRandRange(-12.f, 12.f);
    D.PeakAlpha = FMath::Clamp(Tint.A * 0.24f, 0.10f, 0.24f);
    D.FadeInFrac = 0.10f;
    D.FadeOutStart = 0.35f;
    D.NumFrames = 64;
    D.FrameOffset = FMath::FRandRange(0.f, 63.f);
    D.FrameRate = 22.f;
    D.bLoop = true;
    D.FlipX = (FMath::RandBool() ? 1.f : -1.f);
    PushParticle(EWW3VfxBucket::DustTrailTan, D, false);
}

void UWW3VfxDirector::StampDecalInternal(UMaterialInterface* Mat, const FVector& WorldLoc, float YawDeg, const FVector& DecalSize, int32 SortOrder)
{
    if (!Mat || !EnsurePoolActor() || !PoolActor->GetRootComponent())
    {
        return;
    }

    FVector StampPos = WorldLoc;
    if (UWorld* World = GetWorld())
    {
        FHitResult Hit;
        FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3VfxDecalStamp), false);
        if (World->LineTraceSingleByObjectType(
                Hit,
                FVector(WorldLoc.X, WorldLoc.Y, WorldLoc.Z + 350.f),
                FVector(WorldLoc.X, WorldLoc.Y, WorldLoc.Z - 900.f),
                FCollisionObjectQueryParams(ECC_WorldStatic),
                QP))
        {
            StampPos = Hit.ImpactPoint + FVector(0.f, 0.f, 12.f);
        }
    }

    // Split 256-slot battle-scar pool: [0..127] = craters/scorches, [128..255] = vehicle track ruts
    if (BattleScars.Num() < MaxBattleScars)
    {
        BattleScars.SetNum(MaxBattleScars);
    }

    const bool bIsTrackPool = (SortOrder <= 1);
    const int32 PoolStart = bIsTrackPool ? GTrackPoolStart : 0;
    const int32 PoolCount = bIsTrackPool ? GTrackPoolCount : GCraterPoolCount;
    int32& LocalCursor = bIsTrackPool ? GTrackRutWriteCursors.FindOrAdd(this) : BattleScarWriteIdx;
    LocalCursor = ((LocalCursor % PoolCount) + PoolCount) % PoolCount;
    const int32 TargetIdx = PoolStart + LocalCursor;

    FWW3VfxDecalSlot& Slot = BattleScars[TargetIdx];
    if (!Slot.Decal)
    {
        UDecalComponent* DC = NewObject<UDecalComponent>(
            PoolActor, *FString::Printf(TEXT("VfxBattleScar_%d"), TargetIdx));
        DC->SetupAttachment(PoolActor->GetRootComponent());
        DC->SetMobility(EComponentMobility::Movable);
        DC->SetFadeScreenSize(0.0005f);
        DC->RegisterComponent();
        Slot.Decal = DC;
    }
    else
    {
        // Pre-fade the oldest ~12 slots ahead of this partition's write cursor via smooth MID FadeAlpha (no SetFadeOut!)
        constexpr int32 FadeLeadCount = 12;
        for (int32 k = 1; k <= FadeLeadCount; ++k)
        {
            const int32 TailIdx = PoolStart + ((LocalCursor + k) % PoolCount);
            if (BattleScars.IsValidIndex(TailIdx) && BattleScars[TailIdx].bActive && BattleScars[TailIdx].FadeTimer < 0.f)
            {
                BattleScars[TailIdx].FadeTimer = 0.f;
            }
        }
    }

    FVector EffectiveSize = DecalSize;
    EffectiveSize.X = FMath::Max<double>(EffectiveSize.X, 220.0);

    Slot.BaseSize = EffectiveSize;
    Slot.Age = 0.f;
    Slot.FadeTimer = -1.f;
    Slot.bActive = true;
    if (Slot.Decal)
    {
        if (!Slot.DecalMID || Slot.DecalMID->Parent != Mat)
        {
            Slot.DecalMID = UMaterialInstanceDynamic::Create(Mat, PoolActor);
        }
        if (Slot.DecalMID)
        {
            Slot.DecalMID->SetScalarParameterValue(TEXT("FadeAlpha"), 1.0f);
            Slot.Decal->SetDecalMaterial(Slot.DecalMID);
        }
        else
        {
            Slot.Decal->SetDecalMaterial(Mat);
        }
        Slot.Decal->SetSortOrder(SortOrder);
        Slot.Decal->SetFadeScreenSize(0.0005f);
        Slot.Decal->SetWorldLocationAndRotation(StampPos, FRotator(-90.f, YawDeg, 0.f));
        Slot.Decal->DecalSize = EffectiveSize;
        Slot.Decal->SetVisibility(true);
        Slot.Decal->MarkRenderStateDirty();
    }

    LocalCursor = (LocalCursor + 1) % PoolCount;
}

void UWW3VfxDirector::StampCraterDecal(const FVector& WorldLoc, float RadiusCm, bool bScorchOnly)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    UMaterialInterface* Mat = bScorchOnly
        ? (DecalScorchMat ? DecalScorchMat.Get() : DecalCraterMat.Get())
        : (DecalCraterMat ? DecalCraterMat.Get() : DecalScorchMat.Get());
    if (!Mat)
    {
        return;
    }
    const float R = FMath::Clamp(RadiusCm, 45.f, 950.f);
    const float RandYaw = FMath::FRandRange(0.f, 360.f);
    const float Aspect = FMath::FRandRange(0.88f, 1.14f);
    // SortOrder: 4 for charred craters, 3 for inner scorch, 1 for track ruts (craters ALWAYS beat track ruts!)
    StampDecalInternal(Mat, WorldLoc, RandYaw, FVector(220.f, R * Aspect, R / Aspect), bScorchOnly ? 3 : 4);
}

bool UWW3VfxDirector::StampTrackRut(const FVector& WorldLoc, float YawDeg, float WidthCm, float LengthCm)
{
    if (!EnsurePoolActor() || !DecalTireRutsMat)
    {
        return false;
    }
    const float HalfW = FMath::Clamp(FMath::Max(WidthCm * 0.56f, 88.f), 88.f, 240.f);
    const float HalfL = FMath::Clamp(FMath::Max(LengthCm * 0.62f, 115.f), 115.f, 220.f);
    // FRotator(-90, YawDeg, 0) maps decal local +Z along vehicle heading and local +Y across vehicle width
    StampDecalInternal(DecalTireRutsMat.Get(), WorldLoc, YawDeg, FVector(220.f, HalfW, HalfL), 1);
    return true;
}

void UWW3VfxDirector::TickBattleScars(float Dt)
{
    for (FWW3VfxDecalSlot& Slot : BattleScars)
    {
        if (!Slot.bActive)
        {
            continue;
        }
        Slot.Age += Dt;
        if (Slot.FadeTimer >= 0.f && Slot.Decal)
        {
            Slot.FadeTimer += Dt;
            const float T = FMath::Clamp(Slot.FadeTimer / 4.5f, 0.f, 1.f);
            if (Slot.DecalMID)
            {
                Slot.DecalMID->SetScalarParameterValue(TEXT("FadeAlpha"), 1.0f - T);
            }
            if (T >= 1.f)
            {
                Slot.bActive = false;
                Slot.Decal->SetVisibility(false);
            }
        }
    }
}

int32 UWW3VfxDirector::SpawnSmokeColumn(const FVector& WorldLoc, float DurationSec, float Scale)
{
    if (!EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::SmokeColumn;
    Em.WorldLoc = WorldLoc;
    Em.Duration = FMath::Clamp(DurationSec, 5.f, 180.f);
    Em.Scale = FMath::Clamp(Scale, 0.35f, 3.0f);
    Em.NiagaraComp = TrySpawnNiagaraAt(EWW3VfxBucket::SmokeColumnDark, WorldLoc, FRotator::ZeroRotator, FVector(Em.Scale));
    // Seed immediate rising base puffs so frame 0 anchors tightly out of the crater
    Em.SpawnAccum = 0.82f;
    return RegisterEmitter(Em);
}

int32 UWW3VfxDirector::SpawnWreckFire(const FVector& WorldLoc, float DurationSec, float Scale)
{
    if (!EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::WreckFire;
    Em.WorldLoc = WorldLoc;
    Em.Duration = FMath::Clamp(DurationSec, 5.f, 240.f);
    Em.Scale = FMath::Clamp(Scale, 0.4f, 2.8f);
    Em.NiagaraComp = TrySpawnNiagaraSystemAt(NS_WW3_WreckFireSmoke.Get(), WorldLoc + FVector(0.f, 0.f, 25.f), FRotator::ZeroRotator, FVector(Em.Scale * 0.65f));
    Em.SpawnAccum = 1.26f;
    return RegisterEmitter(Em);
}

int32 UWW3VfxDirector::AttachDustTrail(USceneComponent* TargetComp, float SpeedCmPerSec, float Scale)
{
    if (!TargetComp || !EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::DustTrail;
    Em.AttachComp = TargetComp;
    Em.WorldLoc = TargetComp->GetComponentLocation();
    Em.LastAttachLoc = Em.WorldLoc;
    Em.bHasLastAttachLoc = true;
    Em.TrackedSpeedCmPerSec = SpeedCmPerSec;
    Em.Duration = 600.f; // Lives until detached or component destroyed
    Em.Scale = FMath::Clamp(Scale, 0.3f, 2.5f);
    Em.NiagaraComp = TryAttachNiagara(EWW3VfxBucket::DustTrailTan, TargetComp, FVector(Em.Scale));
    if (!Em.NiagaraComp.IsValid() && NS_WW3_VehicleDust)
    {
        Em.NiagaraComp = TryAttachNiagaraSystem(NS_WW3_VehicleDust.Get(), TargetComp, FVector(Em.Scale * 0.35f));
    }
    return RegisterEmitter(Em);
}

void UWW3VfxDirector::UpdateDustTrailSpeed(int32 Handle, float SpeedCmPerSec)
{
    for (FWW3VfxEmitter& Em : Emitters)
    {
        if (Em.Handle == Handle && Em.Kind == FWW3VfxEmitter::EKind::DustTrail)
        {
            Em.TrackedSpeedCmPerSec = FMath::Max(0.f, SpeedCmPerSec);
            return;
        }
    }
}

int32 UWW3VfxDirector::AttachMissilePlume(USceneComponent* TargetComp, float Scale, EWW3VfxPlumeKind PlumeKind, float VisualLengthCm)
{
    if (!TargetComp || !EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::MissilePlume;
    Em.PlumeKind = PlumeKind;
    Em.AttachComp = TargetComp;
    Em.WorldLoc = TargetComp->GetComponentLocation();
    Em.LastAttachLoc = Em.WorldLoc;
    Em.bHasLastAttachLoc = true;
    Em.Duration = 35.f;
    Em.Scale = FMath::Clamp(Scale, 0.35f, 2.8f);
    Em.VisualLengthCm = VisualLengthCm;
    Em.SpawnAccum = 0.04f;
    // GPU Niagara ribbon contrail layered cleanly WITH persistent 7.5-16s billowing ISM smoke arcs!
    Em.NiagaraComp = TryAttachNiagaraSystem(NS_WW3_RocketTrailRibbon.Get(), TargetComp, FVector(FMath::Clamp(Em.Scale * 0.55f, 0.25f, 1.15f)));
    return RegisterEmitter(Em);
}

void UWW3VfxDirector::SpawnWaterWakePuff(const FVector& WorldLoc, float SizeCm, float DurationSec)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    FWW3VfxParticle Wake;
    Wake.Position = WorldLoc;
    Wake.OriginZ = WorldLoc.Z;
    Wake.Velocity = FVector(FMath::FRandRange(-16.f, 16.f), FMath::FRandRange(-16.f, 16.f), 4.f);
    Wake.Tint = FLinearColor(0.92f, 0.96f, 1.0f);
    Wake.Lifetime = FMath::Clamp(DurationSec, 0.8f, 4.5f);
    Wake.StartSizeCm = FMath::Clamp(SizeCm * 0.65f, 32.f, 120.f);
    Wake.EndSizeCm = FMath::Clamp(SizeCm * 2.15f, 95.f, 280.f);
    Wake.AspectX = FMath::FRandRange(0.95f, 1.18f);
    Wake.AspectY = FMath::FRandRange(0.95f, 1.18f);
    Wake.Drag = 1.6f;
    Wake.WindScale = 0.06f;
    Wake.RollDeg = FMath::FRandRange(0.f, 360.f);
    Wake.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
    Wake.PeakAlpha = 0.54f;
    Wake.FadeInFrac = 0.04f;
    Wake.FadeOutStart = 0.35f;
    Wake.NumFrames = 64;
    Wake.FrameOffset = FMath::FRandRange(0.f, 63.f);
    Wake.FrameRate = 18.f;
    Wake.bLoop = true;
    Wake.bGroundAligned = true;
    Wake.GroundNormal = FVector::UpVector;
    Wake.FlipX = (FMath::RandBool() ? 1.f : -1.f);
    PushParticle(EWW3VfxBucket::SmokeScreenWhite, Wake, false);
}

void UWW3VfxDirector::SpawnVlsLaunchPlume(const FVector& Loc)
{
    if (!EnsurePoolActor())
    {
        return;
    }

    // Bright orange VLS booster ignition ground scorch flash light
    SpawnFlashLight(Loc + FVector(0.f, 0.f, 80.f), FLinearColor(1.0f, 0.58f, 0.14f), 20000.f, 1350.f, 0.42f);

    // Optional GPU muzzle/blast spark burst at launch cell
    TrySpawnNiagaraSystemAt(NS_WW3_MuzzleFlash.Get(), Loc + FVector(0.f, 0.f, 35.f), FRotator(90.f, 0.f, 0.f), FVector(0.85f));
    TrySpawnNiagaraAt(EWW3VfxBucket::MuzzleSmokeWhite, Loc + FVector(0.f, 0.f, 40.f), FRotator(90.f, 0.f, 0.f), FVector(1.5f));

    // Orange booster ignition fireball flare at the silo/launch cell mouth
    {
        FWW3VfxParticle Ign;
        Ign.Position = Loc + FVector(0.f, 0.f, 45.f);
        Ign.OriginZ = Loc.Z;
        Ign.Velocity = FVector(0.f, 0.f, 180.f);
        Ign.Tint = FLinearColor(1.0f, 0.52f, 0.08f);
        Ign.Lifetime = 0.48f;
        Ign.StartSizeCm = 135.f;
        Ign.EndSizeCm = 270.f;
        Ign.Drag = 2.6f;
        Ign.PeakAlpha = 0.96f;
        Ign.FadeInFrac = 0.02f;
        Ign.FadeOutStart = 0.45f;
        Ign.EmissiveBoost = 3.2f;
        Ign.NumFrames = 64;
        Ign.FrameRate = 64.f / Ign.Lifetime;
        PushParticle(EWW3VfxBucket::ExplosionFireball, Ign, true);
    }

    // Dense expanding white VLS cold-launch exhaust cloud billowing outward & upward around launcher
    for (int32 i = 0; i < 12; ++i)
    {
        const float Ang = (2.f * PI * static_cast<float>(i) / 12.f) + FMath::FRandRange(-0.22f, 0.22f);
        const float OutSpd = FMath::FRandRange(110.f, 290.f);
        FWW3VfxParticle S;
        S.Position = Loc + FVector(FMath::Cos(Ang) * 35.f, FMath::Sin(Ang) * 35.f, FMath::FRandRange(18.f, 95.f));
        S.OriginZ = Loc.Z;
        S.Velocity = FVector(FMath::Cos(Ang) * OutSpd, FMath::Sin(Ang) * OutSpd, FMath::FRandRange(55.f, 195.f));
        S.Tint = FLinearColor(0.95f, 0.96f, 0.98f) * FMath::FRandRange(0.92f, 1.0f);
        S.Lifetime = FMath::FRandRange(5.5f, 8.5f);
        S.StartSizeCm = FMath::FRandRange(68.f, 105.f);
        S.EndSizeCm = FMath::FRandRange(240.f, 340.f);
        S.AspectX = FMath::FRandRange(0.95f, 1.22f);
        S.AspectY = FMath::FRandRange(0.88f, 1.15f);
        S.Drag = 1.4f;
        S.BuoyancyZ = 22.f;
        S.WindScale = 0.58f;
        S.WindShearPer1000Cm = 0.38f;
        S.RollDeg = FMath::FRandRange(0.f, 360.f);
        S.RollSpeedDeg = FMath::FRandRange(-18.f, 18.f);
        S.PeakAlpha = FMath::FRandRange(0.58f, 0.74f);
        S.FadeInFrac = 0.04f;
        S.FadeOutStart = 0.42f;
        S.FrameOffset = FMath::FRandRange(0.f, 63.f);
        S.FrameRate = 18.f;
        S.NumFrames = 64;
        S.bLoop = true;
        S.FlipX = (i % 2 == 0) ? 1.f : -1.f;
        PushParticle(EWW3VfxBucket::SmokeScreenWhite, S, true);
    }

    // Ground scorch ring under launch cell
    StampCraterDecal(Loc, 145.f, true);
}

void UWW3VfxDirector::SpawnAirburstFlak(const FVector& Loc)
{
    if (!EnsurePoolActor())
    {
        return;
    }

    // Brief sharp intercept flash light + GPU small explosion burst
    SpawnFlashLight(Loc, FLinearColor(1.0f, 0.88f, 0.62f), 14000.f, 1200.f, 0.16f);
    TrySpawnNiagaraSystemAt(NS_WW3_SmallExplosion.Get(), Loc, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), FVector(0.65f));

    // Blinding white-amber detonation core star
    {
        FWW3VfxParticle Star;
        Star.Position = Loc;
        Star.OriginZ = Loc.Z;
        Star.Tint = FLinearColor(1.0f, 0.92f, 0.68f);
        Star.Lifetime = 0.18f;
        Star.StartSizeCm = 140.f;
        Star.EndSizeCm = 320.f;
        Star.RollDeg = FMath::FRandRange(0.f, 360.f);
        Star.PeakAlpha = 1.0f;
        Star.FadeInFrac = 0.0f;
        Star.FadeOutStart = 0.25f;
        Star.EmissiveBoost = 6.8f;
        Star.FrameOffset = float(FMath::RandRange(0, 15));
        Star.FrameRate = 0.f;
        Star.NumFrames = 16;
        PushParticle(EWW3VfxBucket::MuzzleFlashStar, Star, true);
    }

    // Sharp black-grey cordite flak center + white expanding shock puffs
    for (int32 i = 0; i < 4; ++i)
    {
        const FVector Dir = FMath::VRand();
        FWW3VfxParticle Dark;
        Dark.Position = Loc + Dir * FMath::FRandRange(10.f, 38.f);
        Dark.OriginZ = Loc.Z;
        Dark.Velocity = Dir * FMath::FRandRange(65.f, 155.f);
        Dark.Tint = FLinearColor(0.24f, 0.23f, 0.22f);
        Dark.Lifetime = FMath::FRandRange(4.8f, 7.2f);
        Dark.StartSizeCm = FMath::FRandRange(85.f, 125.f);
        Dark.EndSizeCm = FMath::FRandRange(220.f, 310.f);
        Dark.Drag = 2.2f;
        Dark.WindScale = 0.55f;
        Dark.RollDeg = FMath::FRandRange(0.f, 360.f);
        Dark.RollSpeedDeg = FMath::FRandRange(-20.f, 20.f);
        Dark.PeakAlpha = 0.72f;
        Dark.FadeInFrac = 0.02f;
        Dark.FadeOutStart = 0.45f;
        Dark.FrameOffset = FMath::FRandRange(0.f, 63.f);
        Dark.FrameRate = 16.f;
        Dark.NumFrames = 64;
        Dark.bLoop = true;
        PushParticle(EWW3VfxBucket::SmokeColumnDark, Dark, true);
    }
    for (int32 i = 0; i < 4; ++i)
    {
        const FVector Dir = FMath::VRand();
        FWW3VfxParticle White;
        White.Position = Loc + Dir * FMath::FRandRange(18.f, 52.f);
        White.OriginZ = Loc.Z;
        White.Velocity = Dir * FMath::FRandRange(110.f, 220.f);
        White.Tint = FLinearColor(0.92f, 0.94f, 0.97f);
        White.Lifetime = FMath::FRandRange(3.2f, 5.2f);
        White.StartSizeCm = FMath::FRandRange(95.f, 145.f);
        White.EndSizeCm = FMath::FRandRange(260.f, 360.f);
        White.Drag = 2.0f;
        White.WindScale = 0.55f;
        White.RollDeg = FMath::FRandRange(0.f, 360.f);
        White.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
        White.PeakAlpha = 0.56f;
        White.FadeInFrac = 0.02f;
        White.FadeOutStart = 0.40f;
        White.FrameOffset = FMath::FRandRange(0.f, 63.f);
        White.FrameRate = 18.f;
        White.NumFrames = 64;
        White.bLoop = true;
        PushParticle(EWW3VfxBucket::SmokeScreenWhite, White, true);
    }

    // 14 hot metallic shrapnel sparks spraying radially in 3D
    for (int32 i = 0; i < 14; ++i)
    {
        const FVector Dir = FMath::VRand();
        FWW3VfxParticle Spark;
        Spark.Position = Loc + Dir * 18.f;
        Spark.Velocity = Dir * FMath::FRandRange(420.f, 1080.f);
        Spark.FrameOffset = float(FMath::RandRange(10, 15));
        Spark.FrameRate = 0.f;
        Spark.NumFrames = 16;
        Spark.Tint = FLinearColor(1.0f, FMath::FRandRange(0.76f, 0.92f), FMath::FRandRange(0.32f, 0.54f));
        Spark.EmissiveBoost = 7.0f;
        Spark.Lifetime = FMath::FRandRange(0.45f, 0.95f);
        Spark.StartSizeCm = FMath::FRandRange(12.f, 22.f);
        Spark.EndSizeCm = Spark.StartSizeCm * 0.45f;
        Spark.Drag = 0.85f;
        Spark.GravityZ = -680.f;
        Spark.RollDeg = FMath::FRandRange(0.f, 360.f);
        Spark.RollSpeedDeg = FMath::FRandRange(-320.f, 320.f);
        Spark.PeakAlpha = 1.0f;
        Spark.FadeInFrac = 0.01f;
        Spark.FadeOutStart = 0.45f;
        PushParticle(EWW3VfxBucket::Debris, Spark, true);
    }
}

void UWW3VfxDirector::SpawnAerodynamicVaporPuff(const FVector& Loc, float SizeCm, float DurationSec)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    FWW3VfxParticle V;
    V.Position = Loc;
    V.OriginZ = Loc.Z;
    V.Velocity = FVector(FMath::FRandRange(-8.f, 8.f), FMath::FRandRange(-8.f, 8.f), FMath::FRandRange(-4.f, 8.f));
    V.Tint = FLinearColor(0.95f, 0.97f, 1.00f);
    V.Lifetime = FMath::Clamp(DurationSec, 0.35f, 1.25f);
    V.StartSizeCm = FMath::Clamp(SizeCm, 12.f, 40.f);
    V.EndSizeCm = FMath::Clamp(SizeCm * 2.1f, 28.f, 82.f);
    V.Drag = 1.6f;
    V.WindScale = 0.28f;
    V.RollDeg = FMath::FRandRange(0.f, 360.f);
    V.RollSpeedDeg = FMath::FRandRange(-12.f, 12.f);
    V.PeakAlpha = 0.22f; // Translucent white aerodynamic condensation vapor (NOT thick rocket smoke!)
    V.FadeInFrac = 0.04f;
    V.FadeOutStart = 0.25f;
    V.FrameOffset = FMath::FRandRange(0.f, 63.f);
    V.FrameRate = 18.f;
    V.NumFrames = 64;
    V.bLoop = true;
    V.FlipX = (FMath::RandBool() ? 1.f : -1.f);
    PushParticle(EWW3VfxBucket::SmokeScreenWhite, V, false);
}

void UWW3VfxDirector::SpawnBunkerEntryPuff(const FVector& Loc)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    const FLinearColor ConcreteDust = GetSurfaceDustColor(EWW3VfxSurface::Concrete);
    for (int32 i = 0; i < 6; ++i)
    {
        const float Ang = (2.f * PI * static_cast<float>(i) / 6.f) + FMath::FRandRange(-0.25f, 0.25f);
        FWW3VfxParticle P;
        P.Position = Loc + FVector(FMath::Cos(Ang) * 28.f, FMath::Sin(Ang) * 28.f, 20.f);
        P.OriginZ = Loc.Z;
        P.Velocity = FVector(FMath::Cos(Ang) * 95.f, FMath::Sin(Ang) * 95.f, FMath::FRandRange(180.f, 340.f));
        P.Tint = ConcreteDust;
        P.Lifetime = FMath::FRandRange(0.85f, 1.35f);
        P.StartSizeCm = 75.f;
        P.EndSizeCm = 210.f;
        P.Drag = 2.0f;
        P.WindScale = 0.22f;
        P.RollDeg = FMath::FRandRange(0.f, 360.f);
        P.PeakAlpha = 0.56f;
        P.FadeInFrac = 0.04f;
        P.FadeOutStart = 0.45f;
        P.NumFrames = 64;
        P.FrameRate = 32.f;
        PushParticle(EWW3VfxBucket::DustBurstTan, P, true);
    }
    for (int32 i = 0; i < 10; ++i)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        FWW3VfxParticle Chunk;
        Chunk.Position = Loc + FVector(FMath::Cos(Ang) * 18.f, FMath::Sin(Ang) * 18.f, 22.f);
        Chunk.Velocity = FVector(FMath::Cos(Ang) * FMath::FRandRange(110.f, 320.f), FMath::Sin(Ang) * FMath::FRandRange(110.f, 320.f), FMath::FRandRange(380.f, 760.f));
        Chunk.FrameOffset = float(FMath::RandRange(0, 9));
        Chunk.FrameRate = 0.f;
        Chunk.NumFrames = 16;
        Chunk.Tint = ConcreteDust * 0.42f;
        Chunk.Lifetime = FMath::FRandRange(0.9f, 1.5f);
        Chunk.StartSizeCm = FMath::FRandRange(12.f, 22.f);
        Chunk.EndSizeCm = Chunk.StartSizeCm;
        Chunk.GravityZ = -1180.f;
        Chunk.RollDeg = FMath::FRandRange(0.f, 360.f);
        Chunk.RollSpeedDeg = FMath::FRandRange(-420.f, 420.f);
        Chunk.PeakAlpha = 0.96f;
        Chunk.bUseGravityBounce = true;
        Chunk.GroundZ = Loc.Z + 6.f;
        PushParticle(EWW3VfxBucket::Debris, Chunk, true);
    }
    StampCraterDecal(Loc, 160.f, true);
}

void UWW3VfxDirector::PlayBunkerBusterEruption(const FVector& Loc)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    // Primary colossal Massive detonation
    PlayExplosion(EWW3VfxExplosionSize::Massive, Loc, EWW3VfxSurface::Concrete);

    // Towering subterranean vertical debris & flame geyser blasting 900-1500 cm skyward!
    for (int32 i = 0; i < 6; ++i)
    {
        FWW3VfxParticle Geyser;
        Geyser.Position = Loc + FVector(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), 50.f + i * 75.f);
        Geyser.OriginZ = Loc.Z;
        Geyser.Velocity = FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(520.f, 920.f));
        Geyser.Tint = (i < 3) ? FLinearColor(1.0f, 0.46f, 0.08f) : FLinearColor(0.28f, 0.25f, 0.22f);
        Geyser.Lifetime = (i < 3) ? FMath::FRandRange(1.1f, 1.5f) : FMath::FRandRange(4.5f, 7.5f);
        Geyser.StartSizeCm = FMath::FRandRange(150.f, 230.f);
        Geyser.EndSizeCm = FMath::FRandRange(380.f, 560.f);
        Geyser.Drag = 1.6f;
        Geyser.BuoyancyZ = 75.f;
        Geyser.WindScale = 0.25f;
        Geyser.RollDeg = FMath::FRandRange(0.f, 360.f);
        Geyser.RollSpeedDeg = FMath::FRandRange(-24.f, 24.f);
        Geyser.PeakAlpha = (i < 3) ? 0.96f : 0.74f;
        Geyser.FadeInFrac = 0.03f;
        Geyser.FadeOutStart = 0.45f;
        Geyser.EmissiveBoost = (i < 3) ? 2.8f : 0.f;
        Geyser.NumFrames = 64;
        Geyser.FrameRate = 48.f / Geyser.Lifetime;
        PushParticle(i < 3 ? EWW3VfxBucket::ExplosionFireball : EWW3VfxBucket::SmokeColumnDark, Geyser, true);
    }
    for (int32 i = 0; i < 18; ++i)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float HSpd = FMath::FRandRange(140.f, 520.f);
        FWW3VfxParticle Chunk;
        Chunk.Position = Loc + FVector(FMath::Cos(Ang) * 35.f, FMath::Sin(Ang) * 35.f, 40.f);
        Chunk.Velocity = FVector(FMath::Cos(Ang) * HSpd, FMath::Sin(Ang) * HSpd, FMath::FRandRange(980.f, 1780.f));
        Chunk.FrameOffset = float(FMath::RandRange(0, 9));
        Chunk.FrameRate = 0.f;
        Chunk.NumFrames = 16;
        Chunk.Tint = FLinearColor(0.24f, 0.22f, 0.20f);
        Chunk.Lifetime = FMath::FRandRange(1.8f, 3.0f);
        Chunk.StartSizeCm = FMath::FRandRange(18.f, 36.f);
        Chunk.EndSizeCm = Chunk.StartSizeCm;
        Chunk.Drag = 0.28f;
        Chunk.GravityZ = -1180.f;
        Chunk.RollDeg = FMath::FRandRange(0.f, 360.f);
        Chunk.RollSpeedDeg = FMath::FRandRange(-540.f, 540.f);
        Chunk.PeakAlpha = 1.0f;
        Chunk.FadeInFrac = 0.01f;
        Chunk.FadeOutStart = 0.80f;
        Chunk.bUseGravityBounce = true;
        Chunk.GroundZ = Loc.Z + 8.f;
        PushParticle(EWW3VfxBucket::Debris, Chunk, true);
    }
    StampCraterDecal(Loc, 920.f, false);
}

int32 UWW3VfxDirector::SpawnIncomingRocketDemo(const FVector& StartWorld, const FVector& TargetWorld, float FlightSec, float Scale)
{
    if (!EnsurePoolActor())
    {
        return 0;
    }
    const float Dist = FVector::Dist(StartWorld, TargetWorld);
    if (Dist < 80.f)
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::RocketDemo;
    Em.StartWorld = StartWorld;
    Em.TargetWorld = TargetWorld;
    Em.WorldLoc = StartWorld;
    Em.LastAttachLoc = StartWorld;
    Em.bHasLastAttachLoc = true;
    Em.ArcHeightCm = FMath::Clamp(Dist * 0.14f, 160.f, 520.f);
    Em.Duration = FMath::Clamp(FlightSec, 0.25f, 8.0f);
    Em.Scale = FMath::Clamp(Scale, 0.5f, 2.5f);
    Em.SpawnAccum = 0.02f;
    return RegisterEmitter(Em);
}

int32 UWW3VfxDirector::SpawnSmokeScreen(const FVector& WorldLoc, float RadiusCm, float DurationSec)
{
    if (!EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::SmokeScreen;
    Em.WorldLoc = WorldLoc;
    Em.RadiusCm = FMath::Clamp(RadiusCm, 250.f, 2400.f);
    Em.Duration = FMath::Clamp(DurationSec, 6.f, 90.f);
    Em.Scale = FMath::Clamp(RadiusCm / 900.f, 0.5f, 2.2f);
    Em.SpawnAccum = 0.4f;
    return RegisterEmitter(Em);
}

void UWW3VfxDirector::PlayMuzzle(const FVector& WorldLoc, const FVector& ForwardDir, EWW3VfxWeaponClass WeaponClass)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    const FVector Dir = ForwardDir.IsNearlyZero() ? FVector::ForwardVector : ForwardDir.GetSafeNormal();

    float SizeScale = 0.35f;
    float FlashIntensity = 900.f;
    float SmokeSize = 85.f;
    bool bKickGroundDust = false;
    switch (WeaponClass)
    {
    case EWW3VfxWeaponClass::SmallArms:  SizeScale = 0.25f; FlashIntensity = 420.f;  SmokeSize = 48.f;  break;
    case EWW3VfxWeaponClass::MG:         SizeScale = 0.36f; FlashIntensity = 680.f;  SmokeSize = 72.f;  break;
    case EWW3VfxWeaponClass::Autocannon: SizeScale = 0.58f; FlashIntensity = 1250.f; SmokeSize = 125.f; break;
    case EWW3VfxWeaponClass::TankCannon: SizeScale = 1.15f; FlashIntensity = 3600.f; SmokeSize = 270.f; bKickGroundDust = true; break;
    case EWW3VfxWeaponClass::ATGM:       SizeScale = 0.90f; FlashIntensity = 2100.f; SmokeSize = 240.f; bKickGroundDust = true; break;
    case EWW3VfxWeaponClass::Artillery:  SizeScale = 1.45f; FlashIntensity = 4600.f; SmokeSize = 360.f; bKickGroundDust = true; break;
    case EWW3VfxWeaponClass::Rocket:     SizeScale = 0.85f; FlashIntensity = 1900.f; SmokeSize = 210.f; bKickGroundDust = true; break;
    }

    // Layer GPU Niagara muzzle smoke & flash alongside crisp flash light, star flash & ground overpressure dust
    TrySpawnNiagaraAt(EWW3VfxBucket::MuzzleSmokeWhite, WorldLoc, Dir.Rotation(), FVector(SizeScale));
    if (WeaponClass >= EWW3VfxWeaponClass::Autocannon)
    {
        TrySpawnNiagaraSystemAt(NS_WW3_MuzzleFlash.Get(), WorldLoc + Dir * 22.f, Dir.Rotation(), FVector(FMath::Clamp(SizeScale * 0.45f, 0.20f, 0.85f)));
    }

    if (WeaponClass >= EWW3VfxWeaponClass::Autocannon)
    {
        SpawnFlashLight(WorldLoc + Dir * 30.f, FLinearColor(1.0f, 0.78f, 0.42f), FlashIntensity, 380.f * SizeScale, 0.08f);
    }

    // Crisp additive star-burst white-gold muzzle flash + dual side muzzle-brake jets right at barrel tip (NEVER ExplosionFireball!)
    const bool bIsCannonClass = (WeaponClass >= EWW3VfxWeaponClass::TankCannon);
    {
        FWW3VfxParticle Flash;
        Flash.Position = WorldLoc + Dir * (bIsCannonClass ? 34.f : 14.f);
        Flash.Velocity = Dir * (bIsCannonClass ? 95.f : 45.f);
        Flash.Tint = FLinearColor(1.0f, 0.90f, 0.55f);
        Flash.Lifetime = bIsCannonClass ? 0.18f : 0.14f;
        Flash.StartSizeCm = bIsCannonClass ? FMath::Clamp(95.f * SizeScale, 90.f, 130.f) : FMath::Clamp(38.f * (SizeScale / 0.30f), 36.f, 56.f);
        Flash.EndSizeCm = bIsCannonClass ? FMath::Clamp(145.f * SizeScale, 135.f, 185.f) : FMath::Clamp(68.f * (SizeScale / 0.30f), 60.f, 92.f);
        Flash.Drag = 4.2f;
        Flash.RollDeg = FMath::FRandRange(-16.f, 16.f);
        Flash.PeakAlpha = 1.0f;
        Flash.FadeInFrac = 0.0f;
        Flash.FadeOutStart = 0.42f;
        Flash.EmissiveBoost = 6.5f;
        Flash.FrameOffset = float(FMath::RandRange(0, 15));
        Flash.FrameRate = 0.f;
        Flash.NumFrames = 16;
        Flash.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::MuzzleFlashStar, Flash, true);
    }

    // Single subtle translucent cordite puff right at barrel tip (PeakAlpha=0.15, warm dusty tan-grey, Life=0.35s; ZERO milky white blobs!)
    {
        FWW3VfxParticle Smoke;
        Smoke.Position = WorldLoc + Dir * (bIsCannonClass ? 26.f : 12.f);
        Smoke.Velocity = Dir * (bIsCannonClass ? 185.f : 95.f)
            + FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(12.f, 28.f));
        Smoke.Tint = FLinearColor(0.76f, 0.72f, 0.66f);
        Smoke.Lifetime = 0.35f;
        Smoke.StartSizeCm = FMath::Clamp(SmokeSize * 0.26f, 20.f, 68.f);
        Smoke.EndSizeCm = FMath::Clamp(SmokeSize * 0.58f, 44.f, 145.f);
        Smoke.Drag = 3.8f;
        Smoke.BuoyancyZ = 24.f;
        Smoke.WindScale = 0.45f;
        Smoke.RollDeg = FMath::FRandRange(-30.f, 30.f);
        Smoke.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
        Smoke.PeakAlpha = 0.15f;
        Smoke.FadeInFrac = 0.06f;
        Smoke.FadeOutStart = 0.36f;
        Smoke.NumFrames = 64;
        Smoke.FrameRate = 64.f / Smoke.Lifetime;
        Smoke.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::MuzzleSmokeWhite, Smoke, false);
    }

    // Compact ground-aligned overpressure dust blast directly beneath heavy gun muzzle
    if (bKickGroundDust)
    {
        FWW3VfxParticle Ring;
        Ring.Position = FVector(WorldLoc.X, WorldLoc.Y, FMath::Max(WorldLoc.Z - 140.f, 14.f)) + Dir * 115.f;
        Ring.Tint = GetSurfaceDustColor(EWW3VfxSurface::Sand);
        Ring.Lifetime = 0.78f;
        Ring.StartSizeCm = 75.f * SizeScale;
        Ring.EndSizeCm = FMath::Min(240.f * SizeScale, 320.f);
        Ring.RollDeg = FMath::FRandRange(0.f, 360.f);
        Ring.PeakAlpha = 0.34f;
        Ring.FadeInFrac = 0.05f;
        Ring.FadeOutStart = 0.36f;
        Ring.NumFrames = 64;
        Ring.FrameRate = 64.f / Ring.Lifetime;
        Ring.bGroundAligned = true;
        PushParticle(EWW3VfxBucket::DustBurstTan, Ring, false);
    }
}

void UWW3VfxDirector::SpawnTracer(const FVector& FromWorld, const FVector& ToWorld, float SpeedCmPerSec, float WidthCm, const FLinearColor& Color)
{
    if (!EnsurePoolActor())
    {
        return;
    }
    const FVector Delta = ToWorld - FromWorld;
    const float Dist = Delta.Size();
    if (Dist < 40.f)
    {
        return;
    }
    const FVector Dir = Delta / Dist;
    // Default ~900 m/s = 90,000 cm/s visual speed; guarantee minimum flight time so tracers remain readable
    const float Speed = FMath::Max(SpeedCmPerSec, 15000.f);
    const float Life = FMath::Max(Dist / Speed, 0.16f);

    // Saturate pale/high-G/high-B caller tints toward deep golden-amber so ACES never desaturates tracers to white sticks!
    FLinearColor EffectiveColor = Color;
    if (EffectiveColor.B > 0.15f || EffectiveColor.G > 0.65f)
    {
        EffectiveColor = FLinearColor(1.0f, 0.38f, 0.03f, 1.0f);
    }

    FWW3VfxParticle Tr;
    Tr.Position = FromWorld;
    Tr.ForwardDir = Dir;
    Tr.Velocity = Dir * (Dist / Life);
    Tr.Tint = EffectiveColor;
    Tr.Lifetime = Life;
    Tr.StretchLengthCm = FMath::Min(FMath::Clamp(Speed * 0.0052f, 240.f, 440.f), Dist * 0.90f);
    Tr.StartSizeCm = FMath::Clamp(WidthCm, 4.5f, 8.0f);
    Tr.EndSizeCm = Tr.StartSizeCm;
    Tr.PeakAlpha = 1.0f;
    Tr.FadeInFrac = 0.02f;
    Tr.FadeOutStart = 0.85f;
    Tr.EmissiveBoost = 2.55f; // Crisp saturated golden-amber gunfire streak under ACES filmic tonemapper
    Tr.WindScale = 0.f;
    PushParticle(EWW3VfxBucket::Tracer, Tr, true);
}

void UWW3VfxDirector::ConsumeMassCombatEvents(const TArray<FWW3MassCombatEvent>& Events)
{
    if (Events.IsEmpty())
    {
        return;
    }
    int32 ExplosionsThisBatch = 0;
    int32 TracersThisBatch = 0;
    for (const FWW3MassCombatEvent& Ev : Events)
    {
        switch (Ev.Kind)
        {
        case FWW3MassCombatEvent::EKind::Explosion:
            if (ExplosionsThisBatch < 8)
            {
                PlayExplosionScaled(Ev.Scale, Ev.EndWorld, EWW3VfxSurface::Sand);
                ++ExplosionsThisBatch;
            }
            break;
        case FWW3MassCombatEvent::EKind::ArtilleryCrater:
            if (ExplosionsThisBatch < 8)
            {
                PlayExplosion(EWW3VfxExplosionSize::Large, Ev.EndWorld, EWW3VfxSurface::Sand);
                ++ExplosionsThisBatch;
            }
            break;
        case FWW3MassCombatEvent::EKind::UnitDestroyed:
            PlayExplosionScaled(FMath::Max(Ev.Scale, 1.0f), Ev.EndWorld, EWW3VfxSurface::Metal);
            if (Ev.WeaponClass >= 1 || Ev.Scale >= 0.95f)
            {
                SpawnWreckFire(Ev.EndWorld, 65.f, FMath::Clamp(Ev.Scale, 0.7f, 1.6f));
            }
            break;
        case FWW3MassCombatEvent::EKind::MuzzleFlash:
            PlayMuzzle(Ev.StartWorld, Ev.EndWorld - Ev.StartWorld,
                       Ev.WeaponClass >= 3 ? EWW3VfxWeaponClass::Artillery
                       : (Ev.WeaponClass == 2 ? EWW3VfxWeaponClass::TankCannon
                       : (Ev.WeaponClass == 1 ? EWW3VfxWeaponClass::Autocannon : EWW3VfxWeaponClass::SmallArms)));
            break;
        case FWW3MassCombatEvent::EKind::Tracer:
            if (TracersThisBatch < 32)
            {
                SpawnTracer(Ev.StartWorld, Ev.EndWorld, 90000.f, Ev.WeaponClass >= 1 ? 8.f : 5.f);
                ++TracersThisBatch;
            }
            break;
        }
    }
}

void UWW3VfxDirector::SpawnVfxTestShowcase()
{
    if (!EnsurePoolActor())
    {
        return;
    }
    ClearAll();

    UWorld* World = GetWorld();
    FVector CamLoc, CamFwd, CamRight, CamUp;
    ResolveCameraView(World, CamLoc, CamFwd, CamRight, CamUp);
    const FVector FlatFwd = FVector(CamFwd.X, CamFwd.Y, 0.f).GetSafeNormal();
    const FVector FlatRight = FVector(CamRight.X, CamRight.Y, 0.f).GetSafeNormal();

    FVector Anchor = CamLoc + CamFwd * 2400.f;
    // Project down to ground level near view center if terrain exists
    if (World)
    {
        FHitResult Hit;
        if (World->LineTraceSingleByObjectType(
                Hit,
                Anchor + FVector(0.f, 0.f, 2000.f),
                Anchor - FVector(0.f, 0.f, 4000.f),
                FCollisionObjectQueryParams(ECC_WorldStatic)))
        {
            Anchor = Hit.ImpactPoint;
        }
        else
        {
            Anchor.Z = FMath::Max(0.f, CamLoc.Z - 950.f);
        }
    }

    ShowcaseBaseLoc = Anchor;
    ShowcaseRight = FlatRight.IsNearlyZero() ? FVector::RightVector : FlatRight;
    ActiveShowcaseDemoTimer = 14.0f;

    // Row of all distinct effects across ~34 m wide frame for single screenshot capture:
    // [-3] Smoke Screen  [-2] Wreck Fire  [-1] Dark Smoke Column  [0] Explosion  [+1] Muzzle+Dust  [+2] Missile Plume  [+3] Tracers
    SpawnSmokeScreen(Anchor - ShowcaseRight * 1200.f, 520.f, 40.f);
    SpawnWreckFire(Anchor - ShowcaseRight * 700.f, 75.f, 1.0f);
    SpawnSmokeColumn(Anchor - ShowcaseRight * 280.f, 70.f, 1.15f);
    PlayExplosion(EWW3VfxExplosionSize::Large, Anchor + ShowcaseRight * 140.f, EWW3VfxSurface::Sand);
    PlayMuzzle(Anchor + ShowcaseRight * 580.f + FVector(0.f, 0.f, 140.f), FlatFwd.IsNearlyZero() ? FVector::ForwardVector : -ShowcaseRight, EWW3VfxWeaponClass::TankCannon);

    // Seed visible soft dust trail puffs at [+980]
    for (int32 i = 0; i < 6; ++i)
    {
        FWW3VfxParticle Dust;
        Dust.Position = Anchor + ShowcaseRight * (860.f + i * 75.f) + FVector(0.f, 0.f, 35.f);
        Dust.Velocity = FVector(FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(-20.f, 20.f), 28.f);
        Dust.Tint = GetSurfaceDustColor(EWW3VfxSurface::Sand);
        Dust.Lifetime = 6.0f;
        Dust.StartSizeCm = 110.f + i * 28.f;
        Dust.EndSizeCm = 240.f + i * 42.f;
        Dust.BuoyancyZ = 18.f;
        Dust.WindScale = 0.6f;
        Dust.PeakAlpha = 0.42f;
        Dust.FadeInFrac = 0.08f;
        Dust.FadeOutStart = 0.45f;
        Dust.NumFrames = 64;
        Dust.FrameRate = 20.f;
        Dust.bLoop = true;
        PushParticle(EWW3VfxBucket::DustTrailTan, Dust, false);
    }

    // Seed a missile white smoke trail arcing overhead
    const FVector PlumeStart = Anchor + ShowcaseRight * 1100.f + FVector(0.f, 0.f, 220.f);
    for (int32 i = 0; i < 18; ++i)
    {
        FWW3VfxParticle P;
        P.Position = PlumeStart - ShowcaseRight * (i * 85.f) + FVector(0.f, 0.f, i * 28.f);
        P.Velocity = FVector(0.f, 0.f, 18.f);
        P.Tint = FLinearColor(0.95f, 0.96f, 0.97f);
        P.Lifetime = 6.5f;
        P.StartSizeCm = 55.f + i * 8.f;
        P.EndSizeCm = 160.f + i * 16.f;
        P.WindScale = 0.4f;
        P.PeakAlpha = 0.72f * (1.f - i * 0.025f);
        P.FadeInFrac = 0.04f;
        P.FadeOutStart = 0.55f;
        P.NumFrames = 64;
        P.FrameRate = 16.f;
        P.bLoop = true;
        PushParticle(EWW3VfxBucket::SmokeScreenWhite, P, false);
    }
    // Fire glowing missile motor head
    SpawnTracer(Anchor - ShowcaseRight * 900.f + FVector(0.f, 0.f, 180.f), Anchor + ShowcaseRight * 1000.f + FVector(0.f, 0.f, 180.f), 55000.f, 9.f);

    UE_LOG(LogWW3Vfx, Display, TEXT("ww3.VfxTest spawned showcase at %s (LiveParticles=%d Emitters=%d)"),
           *Anchor.ToString(), TotalLiveParticles, Emitters.Num());
}

// ---------------------------------------------------------------------------
// Per-frame Simulation & Instanced Upload
// ---------------------------------------------------------------------------

void UWW3VfxDirector::Tick(float DeltaTime)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return;
    }

    const float Dt = FMath::Clamp(DeltaTime, 0.001f, 0.05f);

    SunRefreshAccum += Dt;
    if (SunRefreshAccum >= 2.0f)
    {
        SunRefreshAccum = 0.f;
        RefreshSunDirection();
    }

    // Optional repeating bursts during ww3.VfxTest so live screenshots always catch tracers/explosion/muzzle
    if (ActiveShowcaseDemoTimer > 0.f)
    {
        const float Prev = ActiveShowcaseDemoTimer;
        ActiveShowcaseDemoTimer -= Dt;
        if (FMath::FloorToInt(Prev * 2.5f) != FMath::FloorToInt(ActiveShowcaseDemoTimer * 2.5f))
        {
            SpawnTracer(ShowcaseBaseLoc - ShowcaseRight * 900.f + FVector(0.f, 0.f, 175.f + FMath::FRandRange(-20.f, 20.f)),
                        ShowcaseBaseLoc + ShowcaseRight * 1050.f + FVector(0.f, 0.f, 175.f + FMath::FRandRange(-20.f, 20.f)),
                        75000.f, 8.f);
        }
        if (FMath::FloorToInt(Prev * 0.45f) != FMath::FloorToInt(ActiveShowcaseDemoTimer * 0.45f))
        {
            PlayExplosion(EWW3VfxExplosionSize::Large, ShowcaseBaseLoc + ShowcaseRight * 140.f, EWW3VfxSurface::Sand);
            PlayMuzzle(ShowcaseBaseLoc + ShowcaseRight * 580.f + FVector(0.f, 0.f, 140.f), -ShowcaseRight, EWW3VfxWeaponClass::TankCannon);
        }
    }

    TickFlashLights(Dt);
    TickBattleScars(Dt);
    TickEmitters(Dt);
    TickParticlesAndUpload(Dt);
}

void UWW3VfxDirector::TickFlashLights(float Dt)
{
    for (FWW3VfxFlashLight& FL : FlashLights)
    {
        if (!FL.bActive)
        {
            continue;
        }
        FL.Age += Dt;
        if (FL.Age >= FL.Duration)
        {
            FL.bActive = false;
            if (FL.Light)
            {
                FL.Light->SetIntensity(0.f);
                FL.Light->SetVisibility(false);
            }
            continue;
        }
        const float T = FL.Age / FL.Duration;
        // Smooth exponential falloff so intense barrage flashes pop cinematically and decay naturally
        const float Decay = FMath::Clamp(FMath::Exp(-4.2f * T) * (1.f - T * 0.15f), 0.f, 1.f);
        if (FL.Light)
        {
            FL.Light->SetIntensity(FL.PeakIntensity * Decay);
        }
    }
}

void UWW3VfxDirector::TickEmitters(float Dt)
{
    TArray<FVector> PendingRocketDetonations;
    for (int32 i = Emitters.Num() - 1; i >= 0; --i)
    {
        FWW3VfxEmitter& Em = Emitters[i];
        Em.Age += Dt;
        const bool bAttachedKind = (Em.Kind == FWW3VfxEmitter::EKind::DustTrail || Em.Kind == FWW3VfxEmitter::EKind::MissilePlume);
        if (!Em.bActive || Em.Age >= Em.Duration || (bAttachedKind && !Em.AttachComp.IsValid()))
        {
            const bool bDetonateRocket = (Em.Kind == FWW3VfxEmitter::EKind::RocketDemo && Em.bActive && Em.Age >= Em.Duration);
            const FVector ImpactLoc = Em.TargetWorld;
            if (Em.NiagaraComp.IsValid())
            {
                Em.NiagaraComp->Deactivate();
            }
            Emitters.RemoveAtSwap(i);
            if (bDetonateRocket)
            {
                PendingRocketDetonations.Add(ImpactLoc);
            }
            continue;
        }

        const float AgeRatio = Em.Age / FMath::Max(Em.Duration, 0.01f);
        const float GlobalFade = (Em.Duration > 6.f && AgeRatio > 0.78f)
            ? FMath::Clamp((1.f - AgeRatio) / 0.22f, 0.f, 1.f)
            : 1.f;

        FVector PrevAttachLoc = Em.WorldLoc;
        if (bAttachedKind && Em.AttachComp.IsValid())
        {
            const FVector CurLoc = Em.AttachComp->GetComponentLocation();
            PrevAttachLoc = Em.bHasLastAttachLoc ? Em.LastAttachLoc : CurLoc;
            if (Em.bHasLastAttachLoc && Dt > KINDA_SMALL_NUMBER)
            {
                const float FiniteVel = FVector::Dist(CurLoc, Em.LastAttachLoc) / Dt;
                Em.TrackedSpeedCmPerSec = FMath::Lerp(Em.TrackedSpeedCmPerSec, FiniteVel, 0.35f);
            }
            Em.LastAttachLoc = CurLoc;
            Em.bHasLastAttachLoc = true;
            Em.WorldLoc = CurLoc;
        }

        // Keep CPU ISM persistent smoke arcs & burning wreck flames layered even when GPU Niagara ribbon/smoke is active!
        const bool bLayerCpuWithNiagara = (Em.Kind == FWW3VfxEmitter::EKind::MissilePlume || Em.Kind == FWW3VfxEmitter::EKind::WreckFire);
        if (Em.NiagaraComp.IsValid() && !bLayerCpuWithNiagara)
        {
            continue; // Niagara handles particle emission directly
        }

        Em.SpawnAccum += Dt;

        switch (Em.Kind)
        {
        case FWW3VfxEmitter::EKind::SmokeColumn:
        {
            // Organic billowing dark charcoal-soot column expanding & wind-shearing naturally (ZERO smooth cylinder!)
            const float Interval = 0.28f;
            int32 SeedIdx = 0;
            while (Em.SpawnAccum >= Interval && SeedIdx < 4)
            {
                Em.SpawnAccum -= Interval;
                FWW3VfxParticle P;
                const float RadXY = 26.f * Em.Scale;
                const float CurlAng = Em.Age * 2.1f + SeedIdx * 1.7f;
                P.Position = Em.WorldLoc + FVector(
                    FMath::FRandRange(-RadXY, RadXY),
                    FMath::FRandRange(-RadXY, RadXY),
                    (SeedIdx * 52.f + FMath::FRandRange(-8.f, 16.f)) * Em.Scale);
                P.OriginZ = Em.WorldLoc.Z;
                P.Velocity = FVector(
                    FMath::Cos(CurlAng) * 32.f + FMath::FRandRange(-18.f, 18.f),
                    FMath::Sin(CurlAng) * 32.f + FMath::FRandRange(-18.f, 18.f),
                    FMath::FRandRange(120.f, 175.f) * Em.Scale);
                P.Tint = FLinearColor(0.66f, 0.61f, 0.55f) * FMath::FRandRange(0.90f, 1.08f);
                P.Lifetime = FMath::FRandRange(6.8f, 9.8f);
                P.StartSizeCm = FMath::FRandRange(115.f, 145.f) * Em.Scale;
                P.EndSizeCm = FMath::FRandRange(340.f, 420.f) * Em.Scale;
                P.AspectX = FMath::FRandRange(0.94f, 1.24f);
                P.AspectY = FMath::FRandRange(0.92f, 1.18f);
                P.Drag = FMath::FRandRange(0.42f, 0.58f);
                P.BuoyancyZ = FMath::FRandRange(46.f, 68.f);
                P.WindScale = FMath::FRandRange(0.58f, 0.86f);
                P.WindShearPer1000Cm = 0.65f;
                P.RollDeg = FMath::FRandRange(-35.f, 35.f);
                P.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
                P.PeakAlpha = 0.56f * GlobalFade;
                P.FadeInFrac = 0.08f;
                P.FadeOutStart = 0.50f;
                P.FrameOffset = FMath::FRandRange(0.f, 63.f);
                P.FrameRate = FMath::FRandRange(16.f, 22.f);
                P.NumFrames = 64;
                P.bLoop = true;
                P.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                PushParticle(EWW3VfxBucket::SmokeColumnDark, P, false);
                ++SeedIdx;
            }
            if (Em.SpawnAccum >= Interval) Em.SpawnAccum = FMath::Fmod(Em.SpawnAccum, Interval);
            break;
        }
        case FWW3VfxEmitter::EKind::WreckFire:
        {
            const float FireInterval = 0.34f;
            int32 SeedIdx = 0;
            while (Em.SpawnAccum >= FireInterval && SeedIdx < 4)
            {
                Em.SpawnAccum -= FireInterval;
                // Single fiery base tightly anchored on the ground (Z + 45 cm, NEVER floating midway up column!)
                if (SeedIdx == 0)
                {
                    FWW3VfxParticle F;
                    F.Position = Em.WorldLoc + FVector(FMath::FRandRange(-16.f, 16.f) * Em.Scale, FMath::FRandRange(-16.f, 16.f) * Em.Scale, 45.f * Em.Scale);
                    F.OriginZ = Em.WorldLoc.Z;
                    F.Velocity = FVector(0.f, 0.f, 14.f * Em.Scale);
                    F.Tint = FLinearColor(1.0f, 0.48f, 0.08f);
                    F.Lifetime = FMath::FRandRange(0.75f, 1.05f);
                    F.StartSizeCm = 115.f * Em.Scale;
                    F.EndSizeCm = 165.f * Em.Scale;
                    F.AspectX = FMath::FRandRange(0.92f, 1.08f);
                    F.AspectY = FMath::FRandRange(1.04f, 1.22f);
                    F.Drag = 2.4f;
                    F.WindScale = 0.08f;
                    F.WindShearPer1000Cm = 0.15f;
                    F.RollDeg = FMath::FRandRange(-8.f, 8.f);
                    F.RollSpeedDeg = FMath::FRandRange(-8.f, 8.f);
                    F.PeakAlpha = 0.98f * GlobalFade;
                    F.FadeInFrac = 0.08f;
                    F.FadeOutStart = 0.65f;
                    F.EmissiveBoost = 2.4f;
                    F.FrameOffset = FMath::FRandRange(0.f, 63.f);
                    F.FrameRate = 26.f;
                    F.NumFrames = 64;
                    F.bLoop = true;
                    F.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                    PushParticle(EWW3VfxBucket::FireLoop, F, false);
                }

                // Organic wind-sheared sunlit charcoal-grey smoke billowing above the burning wreck (base puff under-lit warm fiery amber!)
                FWW3VfxParticle S;
                const float CurlAng = Em.Age * 2.0f + SeedIdx * 1.9f;
                S.Position = Em.WorldLoc + FVector(
                    FMath::FRandRange(-28.f, 28.f) * Em.Scale,
                    FMath::FRandRange(-28.f, 28.f) * Em.Scale,
                    (95.f + SeedIdx * 58.f) * Em.Scale);
                S.OriginZ = Em.WorldLoc.Z;
                S.Velocity = FVector(
                    FMath::Cos(CurlAng) * 34.f + FMath::FRandRange(-20.f, 20.f),
                    FMath::Sin(CurlAng) * 34.f + FMath::FRandRange(-20.f, 20.f),
                    FMath::FRandRange(125.f, 175.f) * Em.Scale);
                S.Tint = (SeedIdx == 0)
                    ? (FLinearColor(0.82f, 0.56f, 0.36f) * FMath::FRandRange(0.94f, 1.06f))
                    : (FLinearColor(0.66f, 0.61f, 0.55f) * FMath::FRandRange(0.90f, 1.08f));
                S.Lifetime = FMath::FRandRange(6.8f, 9.8f);
                S.StartSizeCm = FMath::FRandRange(115.f, 145.f) * Em.Scale;
                S.EndSizeCm = FMath::FRandRange(340.f, 420.f) * Em.Scale;
                S.AspectX = FMath::FRandRange(0.94f, 1.24f);
                S.AspectY = FMath::FRandRange(0.92f, 1.18f);
                S.Drag = 0.46f;
                S.BuoyancyZ = FMath::FRandRange(46.f, 68.f);
                S.WindScale = FMath::FRandRange(0.58f, 0.86f);
                S.WindShearPer1000Cm = 0.65f;
                S.RollDeg = FMath::FRandRange(-35.f, 35.f);
                S.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
                S.PeakAlpha = 0.56f * GlobalFade;
                S.FadeInFrac = 0.10f;
                S.FadeOutStart = 0.48f;
                S.FrameOffset = FMath::FRandRange(0.f, 63.f);
                S.FrameRate = FMath::FRandRange(16.f, 22.f);
                S.NumFrames = 64;
                S.bLoop = true;
                S.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                PushParticle(EWW3VfxBucket::SmokeColumnDark, S, false);
                ++SeedIdx;
            }
            if (Em.SpawnAccum >= FireInterval) Em.SpawnAccum = FMath::Fmod(Em.SpawnAccum, FireInterval);
            break;
        }
        case FWW3VfxEmitter::EKind::DustTrail:
        {
            const float Speed = Em.TrackedSpeedCmPerSec;
            if (Speed < 45.f)
            {
                Em.SpawnAccum = FMath::Min(Em.SpawnAccum, 0.12f);
                break;
            }
            // Warm khaki low ground-hugging desert dust kick-up behind moving armor (Start 55 -> End 145 cm, PeakAlpha <= 0.28)
            const float Interval = FMath::Clamp(220.f / FMath::Max(Speed, 100.f), 0.14f, 0.40f);
            while (Em.SpawnAccum >= Interval)
            {
                Em.SpawnAccum -= Interval;
                FWW3VfxParticle D;
                D.Position = Em.WorldLoc + FVector(FMath::FRandRange(-26.f, 26.f), FMath::FRandRange(-26.f, 26.f), 20.f);
                D.OriginZ = Em.WorldLoc.Z;
                D.Velocity = FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(6.f, 16.f));
                D.Tint = FLinearColor(0.94f, 0.84f, 0.66f);
                D.Lifetime = FMath::FRandRange(0.70f, 0.92f);
                D.StartSizeCm = FMath::Clamp(55.f * Em.Scale, 45.f, 70.f);
                D.EndSizeCm = FMath::Clamp(145.f * Em.Scale, 115.f, 175.f);
                D.AspectX = FMath::FRandRange(1.16f, 1.38f);
                D.AspectY = FMath::FRandRange(0.70f, 0.86f);
                D.Drag = 2.2f;
                D.BuoyancyZ = 4.f;
                D.WindScale = 0.45f;
                D.WindShearPer1000Cm = 0.15f;
                D.RollDeg = FMath::FRandRange(-180.f, 180.f);
                D.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
                D.PeakAlpha = FMath::Clamp(Speed / 1500.f, 0.16f, 0.28f);
                D.FadeInFrac = 0.10f;
                D.FadeOutStart = 0.35f;
                D.FrameOffset = FMath::FRandRange(0.f, 63.f);
                D.FrameRate = 22.f;
                D.NumFrames = 64;
                D.bLoop = true;
                D.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                PushParticle(EWW3VfxBucket::DustTrailTan, D, false);
            }
            break;
        }
        case FWW3VfxEmitter::EKind::MissilePlume:
        {
            // Persistent billowing white-grey missile/MLRS/SAM/Ballistic smoke arcs across the sky:
            //   MLRS/ATGM: 7.5s | SAM/Cruise: 12.0s | Ballistic: 16.0s
            //   Turbulent wind drift + slow billowing expansion (32cm -> 240cm+) + soft alpha fade-out
            float Interval = 0.026f;
            float PuffLifeMin = 7.0f;
            float PuffLifeMax = 8.2f;
            float StartBaseCm = 32.f;
            float EndBaseCm = 240.f;
            float PuffAlpha = 0.50f;
            FLinearColor SmokeTint(0.91f, 0.92f, 0.94f);
            bool bPlasmaGlow = false;

            switch (Em.PlumeKind)
            {
            case EWW3VfxPlumeKind::SAM:
                Interval = 0.024f;
                PuffLifeMin = 11.2f; PuffLifeMax = 12.8f;
                StartBaseCm = 28.f; EndBaseCm = 225.f;
                PuffAlpha = 0.56f;
                SmokeTint = FLinearColor(0.96f, 0.97f, 0.99f);
                break;
            case EWW3VfxPlumeKind::Cruise:
                Interval = 0.024f;
                PuffLifeMin = 11.2f; PuffLifeMax = 12.8f;
                StartBaseCm = 34.f; EndBaseCm = 245.f;
                PuffAlpha = 0.54f;
                SmokeTint = FLinearColor(0.92f, 0.93f, 0.95f);
                break;
            case EWW3VfxPlumeKind::Ballistic:
                Interval = 0.022f;
                PuffLifeMin = 15.0f; PuffLifeMax = 17.2f;
                StartBaseCm = 42.f; EndBaseCm = 310.f;
                PuffAlpha = 0.62f;
                SmokeTint = FLinearColor(0.94f, 0.95f, 0.97f);
                bPlasmaGlow = true;
                break;
            case EWW3VfxPlumeKind::RocketMLRS:
            default:
                Interval = 0.026f;
                PuffLifeMin = 7.0f; PuffLifeMax = 8.2f;
                StartBaseCm = 32.f; EndBaseCm = 240.f;
                PuffAlpha = 0.52f;
                SmokeTint = FLinearColor(0.90f, 0.91f, 0.93f);
                break;
            }

            const int32 Steps = FMath::Clamp(FMath::FloorToInt(Em.SpawnAccum / Interval), 0, 5);
            if (Steps > 0)
            {
                Em.SpawnAccum -= Interval * static_cast<float>(Steps);
                if (Em.SpawnAccum >= Interval) Em.SpawnAccum = FMath::Fmod(Em.SpawnAccum, Interval);

                const FVector SegDelta = Em.WorldLoc - PrevAttachLoc;
                const FVector TravelDir = SegDelta.GetSafeNormal();
                const float TailOffsetUU = (Em.VisualLengthCm > 1.f) ? (Em.VisualLengthCm * 0.52f) : (56.f * Em.Scale);
                const FVector TailBias = TravelDir.IsNearlyZero() ? FVector::ZeroVector : (-TravelDir * TailOffsetUU);
                FVector RightAxis = TravelDir.IsNearlyZero() ? FVector::RightVector : FVector::CrossProduct(TravelDir, FVector::UpVector).GetSafeNormal();
                if (RightAxis.IsNearlyZero()) RightAxis = FVector::RightVector;
                const FVector UpAxis = TravelDir.IsNearlyZero() ? FVector::UpVector : FVector::CrossProduct(RightAxis, TravelDir).GetSafeNormal();
                const float SizeMul = FMath::Clamp(Em.Scale, 0.72f, 1.55f);

                for (int32 s = 0; s < Steps; ++s)
                {
                    const double Frac = static_cast<double>(s + 1) / static_cast<double>(Steps);
                    const FVector SamplePos = FMath::Lerp(PrevAttachLoc, Em.WorldLoc, Frac) + TailBias;
                    const float CurlAng = Em.Age * 8.5f + static_cast<float>(s) * 1.55f;
                    const float TurbSpd = FMath::FRandRange(16.f, 42.f);

                    FWW3VfxParticle S;
                    S.Position = SamplePos + FVector(FMath::FRandRange(-4.f, 4.f), FMath::FRandRange(-4.f, 4.f), FMath::FRandRange(-4.f, 4.f));
                    S.OriginZ = SamplePos.Z;
                    S.Velocity = (RightAxis * FMath::Cos(CurlAng) + UpAxis * FMath::Sin(CurlAng)) * TurbSpd
                        + FVector(FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(8.f, 24.f));
                    S.Tint = SmokeTint * FMath::FRandRange(0.93f, 1.02f);
                    S.Lifetime = FMath::FRandRange(PuffLifeMin, PuffLifeMax);
                    S.StartSizeCm = StartBaseCm * SizeMul;
                    S.EndSizeCm = EndBaseCm * SizeMul;
                    S.AspectX = FMath::FRandRange(0.92f, 1.16f);
                    S.AspectY = FMath::FRandRange(0.90f, 1.14f);
                    S.Drag = 0.68f;
                    S.BuoyancyZ = 10.f;
                    S.WindScale = 0.65f;
                    S.WindShearPer1000Cm = 0.42f;
                    S.RollDeg = FMath::FRandRange(0.f, 360.f);
                    S.RollSpeedDeg = FMath::FRandRange(-15.f, 15.f);
                    S.PeakAlpha = PuffAlpha;
                    S.FadeInFrac = 0.015f;
                    S.FadeOutStart = 0.34f;
                    S.FrameOffset = FMath::FRandRange(0.f, 63.f);
                    S.FrameRate = 16.f;
                    S.NumFrames = 64;
                    S.bLoop = true;
                    S.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                    PushParticle(EWW3VfxBucket::SmokeScreenWhite, S, true);
                }

                // Bright glowing warm white-gold rocket motor exhaust flare right at nozzle (+ white-orange plasma sheath for Ballistic!)
                FWW3VfxParticle M;
                M.Position = Em.WorldLoc + TailBias;
                M.Tint = bPlasmaGlow ? FLinearColor(1.0f, 0.92f, 0.72f) : FLinearColor(1.0f, 0.86f, 0.44f);
                M.Lifetime = bPlasmaGlow ? 0.12f : 0.08f;
                M.StartSizeCm = (bPlasmaGlow ? 92.f : 66.f) * Em.Scale;
                M.EndSizeCm = (bPlasmaGlow ? 44.f : 28.f) * Em.Scale;
                M.PeakAlpha = 1.0f;
                M.FadeInFrac = 0.0f;
                M.FadeOutStart = 0.25f;
                M.EmissiveBoost = bPlasmaGlow ? 8.5f : 6.5f;
                M.NumFrames = 16;
                M.FrameOffset = float(FMath::RandRange(0, 15));
                M.FrameRate = 0.f;
                PushParticle(EWW3VfxBucket::MuzzleFlashStar, M, true);
            }
            break;
        }
        case FWW3VfxEmitter::EKind::RocketDemo:
        {
            // Self-contained arcing barrage rocket/ATGM with blazing white-gold flare + dense continuous curving white-grey contrail (ref5!)
            const float PrevT = FMath::Clamp((Em.Age - Dt) / FMath::Max(Em.Duration, 0.01f), 0.f, 1.f);
            const float CurT  = FMath::Clamp(Em.Age / FMath::Max(Em.Duration, 0.01f), 0.f, 1.f);
            auto EvalArc = [&](float T) -> FVector
            {
                FVector Pos = FMath::Lerp(Em.StartWorld, Em.TargetWorld, T);
                Pos.Z += 4.f * Em.ArcHeightCm * T * (1.f - T);
                return Pos;
            };
            const FVector PrevPos = EvalArc(PrevT);
            const FVector CurPos  = EvalArc(CurT);
            Em.WorldLoc = CurPos;
            const FVector TravelDir = (CurPos - PrevPos).GetSafeNormal();

            const float Interval = 0.012f;
            const int32 Steps = FMath::Clamp(FMath::FloorToInt(Em.SpawnAccum / Interval), 1, 8);
            Em.SpawnAccum = FMath::Fmod(Em.SpawnAccum, Interval);

            for (int32 s = 0; s < Steps; ++s)
            {
                const float Frac = static_cast<float>(s + 1) / static_cast<float>(Steps);
                const FVector SamplePos = EvalArc(FMath::Lerp(PrevT, CurT, Frac));

                FWW3VfxParticle S;
                S.Position = SamplePos + FVector(FMath::FRandRange(-3.f, 3.f), FMath::FRandRange(-3.f, 3.f), FMath::FRandRange(-3.f, 3.f));
                S.OriginZ = SamplePos.Z;
                S.Velocity = FVector(FMath::FRandRange(-6.f, 6.f), FMath::FRandRange(-6.f, 6.f), FMath::FRandRange(4.f, 12.f));
                S.Tint = FLinearColor(0.92f, 0.93f, 0.95f);
                S.Lifetime = FMath::FRandRange(7.0f, 8.2f);
                S.StartSizeCm = 28.f * Em.Scale;
                S.EndSizeCm = 195.f * Em.Scale;
                S.Drag = 0.85f;
                S.BuoyancyZ = 9.f;
                S.WindScale = 0.55f;
                S.WindShearPer1000Cm = 0.35f;
                S.RollDeg = FMath::FRandRange(0.f, 360.f);
                S.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
                S.PeakAlpha = 0.52f;
                S.FadeInFrac = 0.02f;
                S.FadeOutStart = 0.36f;
                S.FrameOffset = FMath::FRandRange(0.f, 63.f);
                S.FrameRate = 18.f;
                S.NumFrames = 64;
                S.bLoop = true;
                S.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                PushParticle(EWW3VfxBucket::SmokeScreenWhite, S, true);
            }

            // Sleek glowing golden-orange rocket motor exhaust flame right behind warhead
            FWW3VfxParticle Flare;
            Flare.Position = CurPos - TravelDir * (18.f * Em.Scale);
            Flare.Tint = FLinearColor(1.0f, 0.52f, 0.08f);
            Flare.Lifetime = 0.06f;
            Flare.StartSizeCm = 48.f * Em.Scale;
            Flare.EndSizeCm = 24.f * Em.Scale;
            Flare.PeakAlpha = 1.0f;
            Flare.FadeInFrac = 0.0f;
            Flare.FadeOutStart = 0.30f;
            Flare.EmissiveBoost = 2.8f;
            Flare.NumFrames = 16;
            Flare.FrameOffset = float(FMath::RandRange(0, 15));
            Flare.FrameRate = 0.f;
            PushParticle(EWW3VfxBucket::MuzzleFlashStar, Flare, true);

            // Short bright tapered golden-amber warhead streak along flight vector
            if (!TravelDir.IsNearlyZero())
            {
                FWW3VfxParticle Head;
                Head.Position = CurPos + TravelDir * (14.f * Em.Scale);
                Head.ForwardDir = TravelDir;
                Head.Velocity = FVector::ZeroVector;
                Head.Tint = FLinearColor(1.0f, 0.42f, 0.04f);
                Head.Lifetime = 0.05f;
                Head.StretchLengthCm = 95.f * Em.Scale;
                Head.StartSizeCm = 6.5f * Em.Scale;
                Head.EndSizeCm = 6.5f * Em.Scale;
                Head.PeakAlpha = 1.0f;
                Head.FadeInFrac = 0.0f;
                Head.FadeOutStart = 0.5f;
                Head.EmissiveBoost = 3.2f;
                PushParticle(EWW3VfxBucket::Tracer, Head, true);
            }
            break;
        }
        case FWW3VfxEmitter::EKind::SmokeScreen:
        {
            const float Interval = 0.40f;
            const float ExpandT = FMath::Clamp(Em.Age / 3.0f, 0.25f, 1.0f);
            while (Em.SpawnAccum >= Interval)
            {
                Em.SpawnAccum -= Interval;
                for (int32 k = 0; k < 2; ++k)
                {
                    const float Ang = FMath::FRandRange(0.f, 2.f * PI);
                    const float Dist = FMath::Sqrt(FMath::FRand()) * Em.RadiusCm * ExpandT;
                    FWW3VfxParticle S;
                    S.Position = Em.WorldLoc + FVector(FMath::Cos(Ang) * Dist, FMath::Sin(Ang) * Dist, (65.f + k * 40.f) * Em.Scale);
                    S.OriginZ = Em.WorldLoc.Z;
                    S.Velocity = FVector(FMath::Cos(Ang) * 58.f, FMath::Sin(Ang) * 58.f, FMath::FRandRange(30.f, 70.f));
                    S.Tint = FLinearColor(0.92f, 0.91f, 0.88f) * FMath::FRandRange(0.86f, 1.0f);
                    S.Lifetime = FMath::FRandRange(5.5f, 8.8f);
                    S.StartSizeCm = FMath::FRandRange(210.f, 275.f) * Em.Scale;
                    S.EndSizeCm = FMath::FRandRange(480.f, 590.f) * Em.Scale;
                    S.AspectX = FMath::FRandRange(1.16f, 1.38f);
                    S.AspectY = FMath::FRandRange(0.78f, 0.98f);
                    S.Drag = 0.85f;
                    S.BuoyancyZ = 18.f;
                    S.WindScale = 0.58f;
                    S.WindShearPer1000Cm = 0.35f;
                    S.RollDeg = FMath::FRandRange(-180.f, 180.f);
                    S.RollSpeedDeg = FMath::FRandRange(-9.f, 9.f);
                    S.PeakAlpha = FMath::FRandRange(0.68f, 0.86f) * GlobalFade;
                    S.FadeInFrac = 0.14f;
                    S.FadeOutStart = 0.56f;
                    S.FrameOffset = FMath::FRandRange(0.f, 63.f);
                    S.FrameRate = 16.f;
                    S.NumFrames = 64;
                    S.bLoop = true;
                    S.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                    PushParticle(EWW3VfxBucket::SmokeScreenWhite, S, false);
                }
            }
            break;
        }
        }
    }

    for (const FVector& ImpactLoc : PendingRocketDetonations)
    {
        PlayExplosion(EWW3VfxExplosionSize::Large, ImpactLoc, EWW3VfxSurface::Sand);
    }
}

void UWW3VfxDirector::TickParticlesAndUpload(float Dt)
{
    if (!EnsurePoolActor())
    {
        return;
    }

    FVector CamLoc, CamFwd, CamRight, CamUp;
    ResolveCameraView(GetWorld(), CamLoc, CamFwd, CamRight, CamUp);

    int32 NewTotal = 0;

    for (int32 b = 0; b < BucketCount; ++b)
    {
        TArray<FWW3VfxParticle>& List = Buckets[b];
        UInstancedStaticMeshComponent* ISM = BucketISMs.IsValidIndex(b) ? BucketISMs[b].Get() : nullptr;
        const bool bIsTracer = (b == static_cast<int32>(EWW3VfxBucket::Tracer));

        ScratchTransforms.Reset(List.Num());
        ScratchCustomData.Reset(List.Num() * NumCustomDataFloats);

        for (int32 i = List.Num() - 1; i >= 0; --i)
        {
            FWW3VfxParticle& P = List[i];
            P.Age += Dt;
            if (P.Age >= P.Lifetime)
            {
                List.RemoveAtSwap(i, 1, EAllowShrinking::No);
                continue;
            }

            // Simple semi-implicit Euler physics: drag, gravity, buoyancy, height-sheared wind drift
            if (P.Drag > 0.f)
            {
                P.Velocity *= FMath::Exp(-P.Drag * Dt);
            }
            P.Velocity.Z += (P.GravityZ + P.BuoyancyZ) * Dt;
            const float HeightAboveOriginCm = FMath::Max(0.f, P.Position.Z - P.OriginZ);
            const float WindShearMult = 1.f + (HeightAboveOriginCm / 1000.f) * P.WindShearPer1000Cm;
            P.Position += (P.Velocity + WindVelocity * (P.WindScale * WindShearMult)) * Dt;
            P.RollDeg += P.RollSpeedDeg * Dt;

            if (P.bUseGravityBounce && P.Position.Z < P.GroundZ)
            {
                P.Position.Z = P.GroundZ;
                if (P.Velocity.Z < -60.f)
                {
                    P.Velocity.Z = -P.Velocity.Z * 0.28f;
                    P.Velocity.X *= 0.55f;
                    P.Velocity.Y *= 0.55f;
                    P.RollSpeedDeg *= 0.5f;
                }
                else
                {
                    P.Velocity = FVector::ZeroVector;
                    P.RollSpeedDeg = 0.f;
                }
            }

            const float Age01 = FMath::Clamp(P.Age / FMath::Max(P.Lifetime, 0.001f), 0.f, 1.f);
            const float SizeCm = FMath::Lerp(P.StartSizeCm, P.EndSizeCm, FMath::Sqrt(Age01));
            float Alpha = P.PeakAlpha;
            if (P.FadeInFrac > 0.001f && Age01 < P.FadeInFrac)
            {
                Alpha *= Age01 / P.FadeInFrac;
            }
            if (Age01 > P.FadeOutStart)
            {
                const float FadeT = (Age01 - P.FadeOutStart) / FMath::Max(1.f - P.FadeOutStart, 0.001f);
                Alpha *= FMath::Square(1.f - FMath::Clamp(FadeT, 0.f, 1.f));
            }

            float FrameIdx = P.FrameOffset + P.Age * P.FrameRate;
            if (P.bLoop && P.NumFrames > 0)
            {
                FrameIdx = FMath::Fmod(FrameIdx, float(P.NumFrames));
                if (FrameIdx < 0.f)
                {
                    FrameIdx += float(P.NumFrames);
                }
            }
            else if (P.NumFrames > 0)
            {
                FrameIdx = FMath::Clamp(FrameIdx, 0.f, float(P.NumFrames - 1));
            }

            FQuat Rot;
            FVector ScaleVec;
            if (bIsTracer)
            {
                Rot = MakeTracerQuat(P.Position, P.ForwardDir, CamLoc);
                ScaleVec = FVector(P.StretchLengthCm / 100.f, SizeCm / 100.f, 1.f);
            }
            else if (P.bGroundAligned)
            {
                const FVector Norm = P.GroundNormal.IsNearlyZero() ? FVector::UpVector : P.GroundNormal.GetSafeNormal();
                Rot = FQuat(Norm, FMath::DegreesToRadians(P.RollDeg)) * FRotationMatrix::MakeFromZ(Norm).ToQuat();
                ScaleVec = FVector((SizeCm * P.AspectX) / 100.f, (SizeCm * P.AspectY) / 100.f, 1.f);
            }
            else
            {
                Rot = MakeBillboardQuat(P.Position, CamLoc, CamUp, P.RollDeg);
                ScaleVec = FVector((SizeCm * P.AspectX) / 100.f, (SizeCm * P.AspectY) / 100.f, 1.f);
            }

            ScratchTransforms.Add(FTransform(Rot, P.Position, ScaleVec));
            ScratchCustomData.Add(FrameIdx);
            ScratchCustomData.Add(FMath::Clamp(Alpha, 0.f, 1.f));
            ScratchCustomData.Add(P.Tint.R);
            ScratchCustomData.Add(P.Tint.G);
            ScratchCustomData.Add(P.Tint.B);
            ScratchCustomData.Add(P.EmissiveBoost);
            ScratchCustomData.Add(Age01);
            ScratchCustomData.Add(P.FlipX);
        }

        NewTotal += List.Num();

        if (!ISM)
        {
            continue;
        }
        const int32 NewCount = ScratchTransforms.Num();
        const int32 CurCount = ISM->GetInstanceCount();
        if (NewCount == 0)
        {
            if (CurCount > 0)
            {
                ISM->ClearInstances();
            }
            continue;
        }

        if (NewCount == CurCount)
        {
            ISM->BatchUpdateInstancesTransforms(0, ScratchTransforms, true, false, true);
        }
        else if (NewCount > CurCount)
        {
            if (CurCount > 0)
            {
                ISM->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(ScratchTransforms.GetData(), CurCount), true, false, true);
            }
            ScratchExtraTransforms.Reset();
            ScratchExtraTransforms.Append(ScratchTransforms.GetData() + CurCount, NewCount - CurCount);
            ISM->AddInstances(ScratchExtraTransforms, false, true);
        }
        else
        {
            ISM->BatchUpdateInstancesTransforms(0, ScratchTransforms, true, false, true);
            for (int32 r = CurCount - 1; r >= NewCount; --r)
            {
                ISM->RemoveInstance(r);
            }
        }

        const float* DataPtr = ScratchCustomData.GetData();
        for (int32 k = 0; k < NewCount; ++k)
        {
            ISM->SetCustomData(k, TArrayView<const float>(DataPtr + k * NumCustomDataFloats, NumCustomDataFloats), false);
        }
        ISM->MarkRenderStateDirty();
    }

    TotalLiveParticles = NewTotal;
}
