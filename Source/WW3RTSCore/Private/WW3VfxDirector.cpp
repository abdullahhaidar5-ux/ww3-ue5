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
        TEXT("When 1, prefer /Game/VFX/Coh/NS_Coh_* Niagara systems if present. Default 0 uses the tuned pooled ISM flipbook renderer."),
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

    // Split battle-scar ring-buffer write cursor for dedicated 128-slot track-rut pool (slots 128..255)
    // so heavy armor/vehicle traffic never overwrites craters/scorches (slots 0..127)
    TMap<const UWW3VfxDirector*, int32> GTrackRutWriteCursors;
    constexpr int32 GCraterPoolCount = UWW3VfxDirector::MaxBattleScars / 2; // 128
    constexpr int32 GTrackPoolStart  = GCraterPoolCount;                     // 128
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
        }
        BucketMaterials[i] = Mat;
    }

    // Optional Niagara systems under /Game/VFX/Coh/ (only used if CVar ww3.VfxUseNiagara == 1)
    const TCHAR* NiagaraPaths[BucketCount] = {
        TEXT("/Game/VFX/Coh/NS_Coh_Explosion"),
        TEXT("/Game/VFX/Coh/NS_Coh_SmokeColumn"),
        TEXT("/Game/VFX/Coh/NS_Coh_SmokeColumn"),
        nullptr,
        TEXT("/Game/VFX/Coh/NS_Coh_DustTrail"),
        TEXT("/Game/VFX/Coh/NS_Coh_MuzzleSmoke"),
        nullptr,
        nullptr,
        nullptr,
        TEXT("/Game/VFX/Coh/NS_Coh_Tracer"),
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

    // Soft-load persistent desert battle-scar decals (gracefully skipped if missing)
    DecalCraterMat   = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_Crater"));
    DecalScorchMat   = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_Scorch"));
    DecalTireRutsMat = LoadMatSafe(TEXT("/Game/Environment/Desert/Materials/M_Decal_TireRuts"));

    UE_LOG(LogWW3Vfx, Display, TEXT("WW3VfxDirector initialized: %d/%d CoH flipbook materials loaded, %d optional Niagara assets found (UseNiagara=%d), decals Crater=%d Scorch=%d Ruts=%d."),
           LoadedCoh, BucketCount, LoadedNiagaraCount, CVarVfxUseNiagara.GetValueOnGameThread(),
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

UNiagaraComponent* UWW3VfxDirector::TrySpawnNiagaraAt(EWW3VfxBucket Bucket, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
{
    if (CVarVfxUseNiagara.GetValueOnGameThread() == 0)
    {
        return nullptr;
    }
    UWorld* World = GetWorld();
    const int32 Idx = static_cast<int32>(Bucket);
    if (!World || !NiagaraSystems.IsValidIndex(Idx) || !NiagaraSystems[Idx])
    {
        return nullptr;
    }
    return UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World, NiagaraSystems[Idx].Get(), Loc, Rot, Scale, true, true, ENCPoolMethod::AutoRelease, true);
}

UNiagaraComponent* UWW3VfxDirector::TryAttachNiagara(EWW3VfxBucket Bucket, USceneComponent* Parent, const FVector& Scale)
{
    if (CVarVfxUseNiagara.GetValueOnGameThread() == 0 || !Parent)
    {
        return nullptr;
    }
    const int32 Idx = static_cast<int32>(Bucket);
    if (!NiagaraSystems.IsValidIndex(Idx) || !NiagaraSystems[Idx])
    {
        return nullptr;
    }
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
        NiagaraSystems[Idx].Get(), Parent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset, true);
    if (Comp)
    {
        Comp->SetRelativeScale3D(Scale);
    }
    return Comp;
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

    float CoreScale = 1.f;
    int32 FirePuffs = 2;
    int32 DebrisCount = 16;
    float FireStartCm = 155.f;
    float FireEndCm = 335.f;
    float DustRingStartCm = 145.f;
    float DustRingEndCm = 360.f;
    float SmokeColDur = 35.f;
    float FlashIntensity = 4200.f;
    float FlashRadius = 980.f;
    float FlashDur = 0.16f;
    bool bSpawnColumn = true;

    switch (Size)
    {
    case EWW3VfxExplosionSize::Small:
        CoreScale = 0.68f; FirePuffs = 1; DebrisCount = 10;
        FireStartCm = 120.f; FireEndCm = 260.f;
        DustRingStartCm = 95.f; DustRingEndCm = 220.f;
        SmokeColDur = 0.f; FlashIntensity = 2000.f; FlashRadius = 560.f; FlashDur = 0.11f; bSpawnColumn = false;
        break;
    case EWW3VfxExplosionSize::Medium:
        CoreScale = 1.00f; FirePuffs = 2; DebrisCount = 16;
        FireStartCm = 155.f; FireEndCm = 340.f;
        DustRingStartCm = 145.f; DustRingEndCm = 360.f;
        SmokeColDur = 36.f; FlashIntensity = 4400.f; FlashRadius = 1020.f; FlashDur = 0.16f;
        break;
    case EWW3VfxExplosionSize::Large:
        CoreScale = 1.32f; FirePuffs = 2; DebrisCount = 20;
        FireStartCm = 195.f; FireEndCm = 415.f;
        DustRingStartCm = 190.f; DustRingEndCm = 490.f;
        SmokeColDur = 58.f; FlashIntensity = 7200.f; FlashRadius = 1550.f; FlashDur = 0.24f;
        break;
    case EWW3VfxExplosionSize::Massive:
        CoreScale = 1.65f; FirePuffs = 3; DebrisCount = 24;
        FireStartCm = 220.f; FireEndCm = 460.f;
        DustRingStartCm = 230.f; DustRingEndCm = 580.f;
        SmokeColDur = 85.f; FlashIntensity = 9800.f; FlashRadius = 2200.f; FlashDur = 0.30f;
        break;
    }

    if (TrySpawnNiagaraAt(EWW3VfxBucket::ExplosionFireball, WorldLoc, FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), FVector(CoreScale)))
    {
        SpawnFlashLight(WorldLoc + FVector(0.f, 0.f, 80.f * CoreScale), FLinearColor(1.0f, 0.72f, 0.34f), FlashIntensity, FlashRadius, FlashDur);
        if (bSpawnColumn)
        {
            SpawnSmokeColumn(WorldLoc, SmokeColDur, CoreScale * 0.85f);
        }
        return;
    }

    // Layer 1) Short hot flash light + crisp vivid fiery fireball tightly centered at ground blast point (ref3/ref5)
    SpawnFlashLight(WorldLoc + FVector(0.f, 0.f, 75.f * CoreScale), FLinearColor(1.0f, 0.72f, 0.34f), FlashIntensity, FlashRadius, FlashDur);

    for (int32 i = 0; i < FirePuffs; ++i)
    {
        const FVector Jitter = (i == 0)
            ? FVector::ZeroVector
            : FVector(FMath::FRandRange(-36.f, 36.f) * CoreScale, FMath::FRandRange(-36.f, 36.f) * CoreScale, FMath::FRandRange(22.f, 52.f));
        FWW3VfxParticle P;
        P.Position = WorldLoc + Jitter + FVector(0.f, 0.f, FMath::Clamp(70.f + i * 32.f, 70.f, 130.f));
        P.Velocity = FVector(FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(75.f, 135.f) * CoreScale);
        P.Tint = (Surface == EWW3VfxSurface::Water)
            ? FLinearColor(0.88f, 0.92f, 0.95f)
            : (i == 0 ? FLinearColor(1.0f, 0.58f, 0.16f) : FLinearColor(1.0f, 0.54f, 0.13f));
        P.Lifetime = FMath::FRandRange(0.95f, 1.25f) * (i == 0 ? 0.98f : 1.04f);
        P.StartSizeCm = FireStartCm * FMath::FRandRange(0.92f, 1.06f);
        P.EndSizeCm = FireEndCm * FMath::FRandRange(0.94f, 1.06f);
        P.Drag = 2.6f;
        P.BuoyancyZ = 82.f;
        P.WindScale = 0.16f;
        P.RollDeg = FMath::FRandRange(-18.f, 18.f);
        P.RollSpeedDeg = FMath::FRandRange(-20.f, 20.f);
        P.PeakAlpha = 0.96f;
        P.FadeInFrac = 0.02f;
        P.FadeOutStart = 0.56f;
        P.EmissiveBoost = (Surface == EWW3VfxSurface::Water) ? 0.0f : (i == 0 ? 4.40f : 4.00f);
        P.NumFrames = 64;
        P.FrameOffset = (i == 0) ? 0.f : FMath::FRandRange(0.f, 3.f);
        P.FrameRate = 64.f / P.Lifetime;
        P.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::ExplosionFireball, P, /*bEvictOldestIfFull=*/true);
    }

    // Layer 2) Sharp flat ground-aligned dust shockwave skirt radiating cleanly along the sand (ZERO opaque vertical tan wall!)
    const FLinearColor DustCol = GetSurfaceDustColor(Surface);
    {
        FWW3VfxParticle Ring;
        Ring.Position = WorldLoc + FVector(0.f, 0.f, 14.f);
        Ring.OriginZ = WorldLoc.Z;
        Ring.Tint = DustCol;
        Ring.Lifetime = FMath::FRandRange(0.85f, 1.15f);
        Ring.StartSizeCm = DustRingStartCm;
        Ring.EndSizeCm = FMath::Min(DustRingEndCm, 580.f);
        Ring.AspectX = FMath::FRandRange(0.94f, 1.08f);
        Ring.AspectY = FMath::FRandRange(0.94f, 1.08f);
        Ring.RollDeg = FMath::FRandRange(0.f, 360.f);
        Ring.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
        Ring.PeakAlpha = 0.48f;
        Ring.FadeInFrac = 0.04f;
        Ring.FadeOutStart = 0.38f;
        Ring.NumFrames = 64;
        Ring.FrameRate = 64.f / Ring.Lifetime;
        Ring.WindScale = 0.08f;
        Ring.bGroundAligned = true;
        Ring.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::DustBurstTan, Ring, true);
    }

    // Layer 3) Crisp dark angular flying rock / metal debris chunks with gravity & bounce (ZERO stray floating grey cotton puffs!)
    const FLinearColor DebrisTint = GetSurfaceDebrisTint(Surface);
    for (int32 i = 0; i < DebrisCount; ++i)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float HorizSpd = FMath::FRandRange(220.f, 760.f) * FMath::Clamp(CoreScale, 0.75f, 1.55f);
        FWW3VfxParticle Chunk;
        Chunk.Position = WorldLoc + FVector(FMath::Cos(Ang) * 26.f * CoreScale, FMath::Sin(Ang) * 26.f * CoreScale, 28.f);
        Chunk.Velocity = FVector(FMath::Cos(Ang) * HorizSpd, FMath::Sin(Ang) * HorizSpd, FMath::FRandRange(420.f, 1120.f) * FMath::Sqrt(CoreScale));
        // Frames 14-15 of Debris_Chunks are hot ember shards; rest are sharp dark rock/metal chunks
        const bool bHotShard = (Surface != EWW3VfxSurface::Water && i < DebrisCount / 5);
        Chunk.FrameOffset = bHotShard ? float(FMath::RandRange(14, 15)) : float(FMath::RandRange(0, 13));
        Chunk.FrameRate = 0.f;
        Chunk.NumFrames = 16;
        Chunk.Tint = bHotShard ? FLinearColor(1.0f, 0.76f, 0.34f) : DebrisTint * FMath::FRandRange(0.38f, 0.62f);
        Chunk.EmissiveBoost = bHotShard ? 2.4f : 0.f;
        Chunk.Lifetime = FMath::FRandRange(1.1f, 2.3f);
        Chunk.StartSizeCm = FMath::FRandRange(22.f, 48.f) * FMath::Clamp(CoreScale * 0.85f, 0.75f, 1.35f);
        Chunk.EndSizeCm = Chunk.StartSizeCm;
        Chunk.Drag = 0.35f;
        Chunk.GravityZ = -1150.f;
        Chunk.WindScale = 0.04f;
        Chunk.RollDeg = FMath::FRandRange(0.f, 360.f);
        Chunk.RollSpeedDeg = FMath::FRandRange(-420.f, 420.f);
        Chunk.PeakAlpha = 0.96f;
        Chunk.FadeInFrac = 0.01f;
        Chunk.FadeOutStart = 0.76f;
        Chunk.bUseGravityBounce = true;
        Chunk.GroundZ = WorldLoc.Z + 6.f;
        Chunk.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::Debris, Chunk, false);
    }

    // Layer 4) Tall billowing coherent dark-soot smoke column rising smoothly straight out of the blast crater
    if (bSpawnColumn && Surface != EWW3VfxSurface::Water)
    {
        SpawnSmokeColumn(WorldLoc + FVector(0.f, 0.f, 30.f), SmokeColDur, FMath::Clamp(CoreScale * 0.85f, 0.70f, 1.35f));
    }

    // Layer 5) Permanent dark charred crater decal right underneath the blast
    if (Surface != EWW3VfxSurface::Water)
    {
        float CraterRad = 165.f;
        float InnerScorchRad = 0.f;
        bool bScorchOnly = (Surface == EWW3VfxSurface::Concrete || Surface == EWW3VfxSurface::Metal);
        switch (Size)
        {
        case EWW3VfxExplosionSize::Small:   CraterRad = 90.f;  bScorchOnly = true; break;
        case EWW3VfxExplosionSize::Medium:  CraterRad = 165.f; break;
        case EWW3VfxExplosionSize::Large:   CraterRad = 250.f; InnerScorchRad = 185.f; break;
        case EWW3VfxExplosionSize::Massive: CraterRad = 340.f; InnerScorchRad = 245.f; break;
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
    FWW3VfxParticle P;
    P.Position = WorldLoc;
    P.OriginZ = WorldLoc.Z;
    P.Velocity = FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(34.f, 68.f));
    P.Tint = Tint;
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
    P.PeakAlpha = FMath::Clamp(Tint.A * 0.55f, 0.20f, 0.56f);
    P.FadeInFrac = 0.08f;
    P.FadeOutStart = 0.42f;
    P.NumFrames = 64;
    P.FrameOffset = FMath::FRandRange(0.f, 12.f);
    P.FrameRate = 52.f / P.Lifetime;
    P.FlipX = (FMath::RandBool() ? 1.f : -1.f);
    const float Lum = Tint.GetLuminance();
    const EWW3VfxBucket Bucket = (Lum > 0.72f)
        ? EWW3VfxBucket::SmokeScreenWhite
        : ((Lum < 0.38f) ? EWW3VfxBucket::SmokeColumnDark : EWW3VfxBucket::SmokePuffGrey);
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
    const float R = FMath::Clamp(RadiusCm, 45.f, 360.f);
    const float RandYaw = FMath::FRandRange(0.f, 360.f);
    const float Aspect = FMath::FRandRange(0.88f, 1.14f);
    StampDecalInternal(Mat, WorldLoc, RandYaw, FVector(220.f, R * Aspect, R / Aspect), bScorchOnly ? 2 : 3);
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

int32 UWW3VfxDirector::AttachMissilePlume(USceneComponent* TargetComp, float Scale)
{
    if (!TargetComp || !EnsurePoolActor())
    {
        return 0;
    }
    FWW3VfxEmitter Em;
    Em.Kind = FWW3VfxEmitter::EKind::MissilePlume;
    Em.AttachComp = TargetComp;
    Em.WorldLoc = TargetComp->GetComponentLocation();
    Em.LastAttachLoc = Em.WorldLoc;
    Em.bHasLastAttachLoc = true;
    Em.Duration = 25.f;
    Em.Scale = FMath::Clamp(Scale, 0.35f, 2.8f);
    Em.SpawnAccum = 0.04f;
    Em.NiagaraComp = TryAttachNiagara(EWW3VfxBucket::SmokeScreenWhite, TargetComp, FVector(Em.Scale));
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

    if (TrySpawnNiagaraAt(EWW3VfxBucket::MuzzleSmokeWhite, WorldLoc, Dir.Rotation(), FVector(SizeScale)))
    {
        return;
    }

    if (WeaponClass >= EWW3VfxWeaponClass::Autocannon)
    {
        SpawnFlashLight(WorldLoc + Dir * 30.f, FLinearColor(1.0f, 0.78f, 0.42f), FlashIntensity, 380.f * SizeScale, 0.08f);
    }

    // Crisp bright golden muzzle micro-flash (55->110 cm cannons, 22->48 cm rifles, Emissive=4.8)
    const bool bIsCannonClass = (WeaponClass >= EWW3VfxWeaponClass::TankCannon);
    {
        FWW3VfxParticle Flash;
        Flash.Position = WorldLoc + Dir * (bIsCannonClass ? 28.f : 12.f);
        Flash.Velocity = Dir * (bIsCannonClass ? 120.f : 65.f);
        Flash.Tint = FLinearColor(1.0f, 0.78f, 0.28f);
        Flash.Lifetime = bIsCannonClass ? 0.16f : 0.12f;
        Flash.StartSizeCm = bIsCannonClass ? FMath::Clamp(55.f * SizeScale, 48.f, 75.f) : FMath::Clamp(22.f * (SizeScale / 0.28f), 20.f, 34.f);
        Flash.EndSizeCm = bIsCannonClass ? FMath::Clamp(110.f * SizeScale, 96.f, 145.f) : FMath::Clamp(48.f * (SizeScale / 0.28f), 42.f, 68.f);
        Flash.Drag = 4.5f;
        Flash.RollDeg = FMath::FRandRange(-25.f, 25.f);
        Flash.PeakAlpha = 0.98f;
        Flash.FadeInFrac = 0.0f;
        Flash.FadeOutStart = 0.35f;
        Flash.EmissiveBoost = 4.8f;
        Flash.FrameOffset = 0.f;
        Flash.FrameRate = 14.f / Flash.Lifetime;
        Flash.NumFrames = 64;
        Flash.FlipX = (FMath::RandBool() ? 1.f : -1.f);
        PushParticle(EWW3VfxBucket::ExplosionFireball, Flash, true);
    }

    // Single subtle translucent cordite puff right at barrel tip (PeakAlpha=0.28, Life=0.55s; ZERO lingering grey blobs!)
    {
        FWW3VfxParticle Smoke;
        Smoke.Position = WorldLoc + Dir * (bIsCannonClass ? 26.f : 12.f);
        Smoke.Velocity = Dir * (bIsCannonClass ? 185.f : 95.f)
            + FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(12.f, 28.f));
        Smoke.Tint = FLinearColor(0.94f, 0.92f, 0.88f);
        Smoke.Lifetime = 0.55f;
        Smoke.StartSizeCm = FMath::Clamp(SmokeSize * 0.26f, 20.f, 68.f);
        Smoke.EndSizeCm = FMath::Clamp(SmokeSize * 0.58f, 44.f, 145.f);
        Smoke.Drag = 3.8f;
        Smoke.BuoyancyZ = 24.f;
        Smoke.WindScale = 0.45f;
        Smoke.RollDeg = FMath::FRandRange(-30.f, 30.f);
        Smoke.RollSpeedDeg = FMath::FRandRange(-16.f, 16.f);
        Smoke.PeakAlpha = 0.28f;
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

    FWW3VfxParticle Tr;
    Tr.Position = FromWorld;
    Tr.ForwardDir = Dir;
    Tr.Velocity = Dir * (Dist / Life);
    Tr.Tint = Color;
    Tr.Lifetime = Life;
    Tr.StretchLengthCm = FMath::Clamp(Speed * 0.0045f, 260.f, FMath::Min(Dist * 0.85f, 420.f));
    Tr.StartSizeCm = FMath::Clamp(WidthCm, 6.f, 12.f);
    Tr.EndSizeCm = Tr.StartSizeCm;
    Tr.PeakAlpha = 0.96f;
    Tr.FadeInFrac = 0.02f;
    Tr.FadeOutStart = 0.85f;
    Tr.EmissiveBoost = 3.2f; // Bright hot gold-amber gunfire streak readable on RTS camera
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
        // Fast exponential falloff so flash pops cleanly without lingering glow
        const float Decay = FMath::Pow(1.f - T, 2.4f);
        if (FL.Light)
        {
            FL.Light->SetIntensity(FL.PeakIntensity * Decay);
        }
    }
}

void UWW3VfxDirector::TickEmitters(float Dt)
{
    for (int32 i = Emitters.Num() - 1; i >= 0; --i)
    {
        FWW3VfxEmitter& Em = Emitters[i];
        Em.Age += Dt;
        const bool bAttachedKind = (Em.Kind == FWW3VfxEmitter::EKind::DustTrail || Em.Kind == FWW3VfxEmitter::EKind::MissilePlume);
        if (!Em.bActive || Em.Age >= Em.Duration || (bAttachedKind && !Em.AttachComp.IsValid()))
        {
            if (Em.NiagaraComp.IsValid())
            {
                Em.NiagaraComp->Deactivate();
            }
            Emitters.RemoveAtSwap(i);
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

        if (Em.NiagaraComp.IsValid())
        {
            continue; // Niagara handles particle emission directly
        }

        Em.SpawnAccum += Dt;

        switch (Em.Kind)
        {
        case FWW3VfxEmitter::EKind::SmokeColumn:
        {
            // Single clean continuous dark-soot column stream rising smoothly out of the blast crater (NO disconnected grey puffs!)
            const float Interval = 0.26f;
            int32 SeedIdx = 0;
            while (Em.SpawnAccum >= Interval && SeedIdx < 4)
            {
                Em.SpawnAccum -= Interval;
                FWW3VfxParticle P;
                const float RadXY = 16.f * Em.Scale;
                P.Position = Em.WorldLoc + FVector(
                    FMath::FRandRange(-RadXY, RadXY),
                    FMath::FRandRange(-RadXY, RadXY),
                    (SeedIdx * 48.f + FMath::FRandRange(-6.f, 12.f)) * Em.Scale);
                P.OriginZ = Em.WorldLoc.Z;
                P.Velocity = FVector(FMath::FRandRange(-10.f, 10.f), FMath::FRandRange(-10.f, 10.f), FMath::FRandRange(125.f, 170.f) * Em.Scale);
                P.Tint = FLinearColor(0.18f, 0.17f, 0.16f) * FMath::FRandRange(0.90f, 1.10f);
                P.Lifetime = FMath::FRandRange(6.5f, 9.5f);
                P.StartSizeCm = FMath::FRandRange(132.f, 152.f) * Em.Scale;
                P.EndSizeCm = FMath::FRandRange(355.f, 405.f) * Em.Scale;
                P.AspectX = FMath::FRandRange(0.96f, 1.14f);
                P.AspectY = FMath::FRandRange(1.00f, 1.18f);
                P.Drag = FMath::FRandRange(0.42f, 0.56f);
                P.BuoyancyZ = FMath::FRandRange(44.f, 64.f);
                P.WindScale = FMath::FRandRange(0.40f, 0.58f);
                P.WindShearPer1000Cm = 0.42f;
                P.RollDeg = FMath::FRandRange(-20.f, 20.f);
                P.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
                P.PeakAlpha = 0.72f * GlobalFade;
                P.FadeInFrac = 0.08f;
                P.FadeOutStart = 0.52f;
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
                // Vivid flickering orange wreck flames
                FWW3VfxParticle F;
                F.Position = Em.WorldLoc + FVector(FMath::FRandRange(-28.f, 28.f) * Em.Scale, FMath::FRandRange(-28.f, 28.f) * Em.Scale, 62.f * Em.Scale);
                F.OriginZ = Em.WorldLoc.Z;
                F.Velocity = FVector(0.f, 0.f, 34.f * Em.Scale);
                F.Tint = FLinearColor(1.0f, 0.56f, 0.14f);
                F.Lifetime = FMath::FRandRange(1.1f, 1.7f);
                F.StartSizeCm = 148.f * Em.Scale;
                F.EndSizeCm = 205.f * Em.Scale;
                F.AspectX = FMath::FRandRange(0.90f, 1.06f);
                F.AspectY = FMath::FRandRange(1.06f, 1.24f);
                F.WindScale = 0.18f;
                F.WindShearPer1000Cm = 0.35f;
                F.RollDeg = FMath::FRandRange(-12.f, 12.f);
                F.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
                F.PeakAlpha = 0.96f * GlobalFade;
                F.FadeInFrac = 0.10f;
                F.FadeOutStart = 0.68f;
                F.EmissiveBoost = 3.80f;
                F.FrameOffset = FMath::FRandRange(0.f, 63.f);
                F.FrameRate = 24.f;
                F.NumFrames = 64;
                F.bLoop = true;
                F.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                PushParticle(EWW3VfxBucket::FireLoop, F, false);

                // Coherent single-stream dark charcoal soot rising cleanly above the burning wreck
                FWW3VfxParticle S;
                S.Position = Em.WorldLoc + FVector(
                    FMath::FRandRange(-24.f, 24.f) * Em.Scale,
                    FMath::FRandRange(-24.f, 24.f) * Em.Scale,
                    (110.f + SeedIdx * 55.f) * Em.Scale);
                S.OriginZ = Em.WorldLoc.Z;
                S.Velocity = FVector(FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(-14.f, 14.f), FMath::FRandRange(120.f, 168.f) * Em.Scale);
                S.Tint = FLinearColor(0.18f, 0.17f, 0.16f) * FMath::FRandRange(0.90f, 1.10f);
                S.Lifetime = FMath::FRandRange(6.5f, 9.5f);
                S.StartSizeCm = FMath::FRandRange(135.f, 155.f) * Em.Scale;
                S.EndSizeCm = FMath::FRandRange(355.f, 410.f) * Em.Scale;
                S.AspectX = FMath::FRandRange(0.96f, 1.14f);
                S.AspectY = FMath::FRandRange(1.00f, 1.18f);
                S.Drag = 0.46f;
                S.BuoyancyZ = FMath::FRandRange(44.f, 66.f);
                S.WindScale = FMath::FRandRange(0.42f, 0.62f);
                S.WindShearPer1000Cm = 0.42f;
                S.RollDeg = FMath::FRandRange(-20.f, 20.f);
                S.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
                S.PeakAlpha = 0.72f * GlobalFade;
                S.FadeInFrac = 0.10f;
                S.FadeOutStart = 0.50f;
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
            // Small low ground-hugging translucent desert dust wisps (Start 45 -> End 130 cm, PeakAlpha <= 0.24, rapid 0.8s fade!)
            const float Interval = FMath::Clamp(220.f / FMath::Max(Speed, 100.f), 0.14f, 0.40f);
            while (Em.SpawnAccum >= Interval)
            {
                Em.SpawnAccum -= Interval;
                FWW3VfxParticle D;
                D.Position = Em.WorldLoc + FVector(FMath::FRandRange(-26.f, 26.f), FMath::FRandRange(-26.f, 26.f), 26.f);
                D.OriginZ = Em.WorldLoc.Z;
                D.Velocity = FVector(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(8.f, 18.f));
                D.Tint = GetSurfaceDustColor(EWW3VfxSurface::Sand);
                D.Lifetime = FMath::FRandRange(0.65f, 0.85f);
                D.StartSizeCm = FMath::Clamp(45.f * Em.Scale, 35.f, 55.f);
                D.EndSizeCm = FMath::Clamp(120.f * Em.Scale, 85.f, 130.f);
                D.AspectX = FMath::FRandRange(1.16f, 1.38f);
                D.AspectY = FMath::FRandRange(0.70f, 0.86f);
                D.Drag = 2.2f;
                D.BuoyancyZ = 4.f;
                D.WindScale = 0.45f;
                D.WindShearPer1000Cm = 0.15f;
                D.RollDeg = FMath::FRandRange(-180.f, 180.f);
                D.RollSpeedDeg = FMath::FRandRange(-14.f, 14.f);
                D.PeakAlpha = FMath::Clamp(Speed / 1800.f, 0.12f, 0.24f);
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
            // Tight continuous bright white-grey exhaust contrail interpolated smoothly along missile flight path!
            const float Interval = 0.015f;
            const int32 Steps = FMath::Clamp(FMath::FloorToInt(Em.SpawnAccum / Interval), 0, 6);
            if (Steps > 0)
            {
                Em.SpawnAccum -= Interval * static_cast<float>(Steps);
                if (Em.SpawnAccum >= Interval) Em.SpawnAccum = FMath::Fmod(Em.SpawnAccum, Interval);

                const FVector SegDelta = Em.WorldLoc - PrevAttachLoc;
                const FVector TravelDir = SegDelta.GetSafeNormal();
                const FVector TailBias = TravelDir.IsNearlyZero() ? FVector::ZeroVector : (-TravelDir * (58.f * Em.Scale));

                for (int32 s = 0; s < Steps; ++s)
                {
                    const double Frac = static_cast<double>(s + 1) / static_cast<double>(Steps);
                    const FVector SamplePos = FMath::Lerp(PrevAttachLoc, Em.WorldLoc, Frac) + TailBias;

                    FWW3VfxParticle S;
                    S.Position = SamplePos;
                    S.OriginZ = SamplePos.Z;
                    S.Velocity = FVector(FMath::FRandRange(-10.f, 10.f), FMath::FRandRange(-10.f, 10.f), FMath::FRandRange(4.f, 16.f));
                    S.Tint = FLinearColor(0.95f, 0.96f, 0.98f);
                    S.Lifetime = 1.6f;
                    S.StartSizeCm = 28.f * Em.Scale;
                    S.EndSizeCm = 95.f * Em.Scale;
                    S.Drag = 1.8f;
                    S.BuoyancyZ = 8.f;
                    S.WindScale = 0.25f;
                    S.RollDeg = FMath::FRandRange(0.f, 360.f);
                    S.RollSpeedDeg = FMath::FRandRange(-10.f, 10.f);
                    S.PeakAlpha = 0.58f;
                    S.FadeInFrac = 0.02f;
                    S.FadeOutStart = 0.42f;
                    S.FrameOffset = FMath::FRandRange(0.f, 63.f);
                    S.FrameRate = 18.f;
                    S.NumFrames = 64;
                    S.bLoop = true;
                    S.FlipX = (FMath::RandBool() ? 1.f : -1.f);
                    PushParticle(EWW3VfxBucket::SmokeScreenWhite, S, true);
                }

                // Bright glowing warm orange-white rocket motor exhaust core right at nozzle
                FWW3VfxParticle M;
                M.Position = Em.WorldLoc + TailBias;
                M.Tint = FLinearColor(1.0f, 0.80f, 0.36f);
                M.Lifetime = 0.07f;
                M.StartSizeCm = 42.f * Em.Scale;
                M.EndSizeCm = 20.f * Em.Scale;
                M.PeakAlpha = 0.96f;
                M.FadeInFrac = 0.0f;
                M.FadeOutStart = 0.25f;
                M.EmissiveBoost = 4.6f;
                M.NumFrames = 64;
                M.FrameRate = 24.f;
                PushParticle(EWW3VfxBucket::ExplosionFireball, M, true);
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
                Rot = FQuat(FVector::UpVector, FMath::DegreesToRadians(P.RollDeg));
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
