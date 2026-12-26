#include "WW3VFXSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitterHandle.h"
#include "NiagaraEmitter.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraRibbonRendererProperties.h"
#include "WW3MassBattleSubsystem.h"
#include "Components/SceneComponent.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"

namespace
{
    bool LoadNiagaraSystemSafe(TObjectPtr<UNiagaraSystem>& OutSlot, const TCHAR* PackagePath)
    {
        if (OutSlot)
        {
            return true;
        }

        const FString PkgStr(PackagePath);
        const FString ObjPath = PkgStr + TEXT(".") + FPackageName::GetShortName(PkgStr);

        if (UNiagaraSystem* Existing = FindObject<UNiagaraSystem>(nullptr, *ObjPath))
        {
            OutSlot = Existing;
            return true;
        }

        if (FPackageName::IsValidLongPackageName(PkgStr) && FPackageName::DoesPackageExist(PkgStr))
        {
            OutSlot = LoadObject<UNiagaraSystem>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }

        return OutSlot != nullptr;
    }

    UMaterialInterface* LoadVFXMaterialSafe(TObjectPtr<UMaterialInterface>& OutSlot, const TCHAR* PackagePath)
    {
        if (OutSlot)
        {
            return OutSlot.Get();
        }
        const FString PkgStr(PackagePath);
        const FString ObjPath = PkgStr + TEXT(".") + FPackageName::GetShortName(PkgStr);
        if (UMaterialInterface* Existing = FindObject<UMaterialInterface>(nullptr, *ObjPath))
        {
            OutSlot = Existing;
            return Existing;
        }
        if (FPackageName::IsValidLongPackageName(PkgStr) && FPackageName::DoesPackageExist(PkgStr))
        {
            OutSlot = LoadObject<UMaterialInterface>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return OutSlot.Get();
    }

    void ApplyMilitarySpriteMaterial(UNiagaraSystem* System, UMaterialInterface* Mat, bool bKeepVelocityAligned = false)
    {
        if (!System || !Mat)
        {
            return;
        }

        auto OverrideRendererMaterial = [Mat, bKeepVelocityAligned](UNiagaraRendererProperties* Renderer)
        {
            if (!Renderer)
            {
                return;
            }
            if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
            {
                Sprite->Material = Mat;
#if WITH_EDITORONLY_DATA
                Sprite->MICMaterial = nullptr;
#endif
                Sprite->SubImageSize = FVector2D(1.0, 1.0);
                if (!bKeepVelocityAligned)
                {
                    // Prevent white/stretched vertical icicle spikes on explosion, smoke, and dust puffs!
                    Sprite->Alignment = ENiagaraSpriteAlignment::Unaligned;
                }
            }
            else if (UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
            {
                Ribbon->Material = Mat;
#if WITH_EDITORONLY_DATA
                Ribbon->MICMaterial = nullptr;
#endif
            }
        };

        for (FNiagaraEmitterHandle& Handle : System->GetEmitterHandles())
        {
            // Standard Niagara emitters
            if (FVersionedNiagaraEmitterData* EmitterData = Handle.GetEmitterData())
            {
                for (UNiagaraRendererProperties* Renderer : EmitterData->GetRenderers())
                {
                    OverrideRendererMaterial(Renderer);
                }
            }

            // UE 5.8 Stateless / FountainLightweight emitters (and any enabled renderer via public NIAGARA_API handle traversal)
            Handle.ForEachEnabledRendererWithIndex(
                [&OverrideRendererMaterial](const UNiagaraRendererProperties* ConstRenderer, int32)
                {
                    OverrideRendererMaterial(const_cast<UNiagaraRendererProperties*>(ConstRenderer));
                });
        }
    }
}

void UWW3VFXSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    LoadedSystemCount = 0;
    LastFrameCounter = 0;
    SpawnsThisFrame = 0;
    PreloadNiagaraSystems();
}

void UWW3VFXSubsystem::Deinitialize()
{
    NS_ArtilleryBlast = nullptr;
    NS_SmallExplosion = nullptr;
    NS_RocketTrailRibbon = nullptr;
    NS_BallisticTracer = nullptr;
    NS_MuzzleFlash = nullptr;
    NS_WreckFireSmoke = nullptr;
    NS_VehicleDust = nullptr;
    MatFireball = nullptr;
    MatSmoke = nullptr;
    MatDust = nullptr;
    MatTracer = nullptr;
    LoadedSystemCount = 0;
    LastFrameCounter = 0;
    SpawnsThisFrame = 0;
    Super::Deinitialize();
}

int32 UWW3VFXSubsystem::PreloadNiagaraSystems()
{
    int32 Count = 0;
    Count += LoadNiagaraSystemSafe(NS_ArtilleryBlast,    TEXT("/Game/VFX/NS_WW3_ArtilleryBlast"))    ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_SmallExplosion,    TEXT("/Game/VFX/NS_WW3_SmallExplosion"))    ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_RocketTrailRibbon, TEXT("/Game/VFX/NS_WW3_RocketTrailRibbon")) ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_BallisticTracer,   TEXT("/Game/VFX/NS_WW3_BallisticTracer"))   ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_MuzzleFlash,       TEXT("/Game/VFX/NS_WW3_MuzzleFlash"))       ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_WreckFireSmoke,    TEXT("/Game/VFX/NS_WW3_WreckFireSmoke"))    ? 1 : 0;
    Count += LoadNiagaraSystemSafe(NS_VehicleDust,       TEXT("/Game/VFX/NS_WW3_VehicleDust"))       ? 1 : 0;

    // Bind grounded military sprite materials (fiery orange-charcoal, dark cordite smoke, khaki dust, amber tracers)
    UMaterialInterface* MFire   = LoadVFXMaterialSafe(MatFireball, TEXT("/Game/Materials/M_WW3_NiagaraFireball"));
    UMaterialInterface* MSmoke  = LoadVFXMaterialSafe(MatSmoke,    TEXT("/Game/Materials/M_WW3_NiagaraSmoke"));
    UMaterialInterface* MDust   = LoadVFXMaterialSafe(MatDust,     TEXT("/Game/Materials/M_WW3_NiagaraDust"));
    UMaterialInterface* MTracer = LoadVFXMaterialSafe(MatTracer,   TEXT("/Game/Materials/M_WW3_NiagaraTracer"));

    ApplyMilitarySpriteMaterial(NS_ArtilleryBlast.Get(),    MFire,   false);
    ApplyMilitarySpriteMaterial(NS_SmallExplosion.Get(),    MFire,   false);
    ApplyMilitarySpriteMaterial(NS_RocketTrailRibbon.Get(), MSmoke,  false);
    ApplyMilitarySpriteMaterial(NS_WreckFireSmoke.Get(),    MSmoke,  false);
    ApplyMilitarySpriteMaterial(NS_VehicleDust.Get(),       MDust,   false);
    ApplyMilitarySpriteMaterial(NS_MuzzleFlash.Get(),       MTracer, true);
    ApplyMilitarySpriteMaterial(NS_BallisticTracer.Get(),   MTracer, true);

    LoadedSystemCount = Count;
    return LoadedSystemCount;
}

bool UWW3VFXSubsystem::TryConsumeBudget()
{
    const uint32 CurrentFrame = static_cast<uint32>(GFrameCounter);
    if (CurrentFrame != LastFrameCounter)
    {
        LastFrameCounter = CurrentFrame;
        SpawnsThisFrame = 0;
    }

    if (SpawnsThisFrame >= MaxNiagaraSpawnsPerFrame)
    {
        return false;
    }

    ++SpawnsThisFrame;
    return true;
}

bool UWW3VFXSubsystem::SpawnExplosion(const FVector& WorldLoc, float Scale, bool bHeavyArtillery)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return false;
    }

    UNiagaraSystem* System = bHeavyArtillery
        ? (NS_ArtilleryBlast ? NS_ArtilleryBlast.Get() : NS_SmallExplosion.Get())
        : (NS_SmallExplosion ? NS_SmallExplosion.Get() : NS_ArtilleryBlast.Get());
    if (!System || !TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale * (bHeavyArtillery ? 0.62f : 0.44f), 0.22f, 1.25f);
    const FRotator RandYaw(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World,
        System,
        WorldLoc,
        RandYaw,
        FVector(ClampedScale),
        /*bAutoDestroy=*/true,
        /*bAutoActivate=*/true,
        ENCPoolMethod::AutoRelease,
        /*bPreCullCheck=*/true);

    // CoH3 layered volumetric explosion: wrap every fiery blast core in a rich billowing dark-ochre smoke cloud!
    if (NS_WreckFireSmoke && TryConsumeBudget())
    {
        const float SmokeScale = FMath::Clamp(ClampedScale * 1.35f, 0.38f, 1.65f);
        UNiagaraFunctionLibrary::SpawnSystemAtLocation(
            World,
            NS_WreckFireSmoke.Get(),
            WorldLoc + FVector(0.f, 0.f, 28.f),
            FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f),
            FVector(SmokeScale),
            /*bAutoDestroy=*/true,
            /*bAutoActivate=*/true,
            ENCPoolMethod::AutoRelease,
            /*bPreCullCheck=*/true);
    }
    return Comp != nullptr;
}

bool UWW3VFXSubsystem::SpawnMuzzleFlash(const FVector& WorldLoc, const FVector& ForwardDir, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender() || !NS_MuzzleFlash)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const FVector SafeDir = ForwardDir.IsNearlyZero() ? FVector::ForwardVector : ForwardDir.GetSafeNormal();
    const float ClampedScale = FMath::Clamp(Scale * 0.35f, 0.16f, 0.72f);
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World,
        NS_MuzzleFlash.Get(),
        WorldLoc,
        SafeDir.Rotation(),
        FVector(ClampedScale),
        /*bAutoDestroy=*/true,
        /*bAutoActivate=*/true,
        ENCPoolMethod::AutoRelease,
        /*bPreCullCheck=*/true);
    return Comp != nullptr;
}

bool UWW3VFXSubsystem::SpawnTracer(const FVector& StartLoc, const FVector& EndLoc, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender() || !NS_BallisticTracer)
    {
        return false;
    }

    const FVector Delta = EndLoc - StartLoc;
    const float Dist = Delta.Size();
    if (Dist < 20.f || !TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale * 0.35f, 0.18f, 0.68f);
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World,
        NS_BallisticTracer.Get(),
        StartLoc,
        (Delta / Dist).Rotation(),
        FVector(ClampedScale),
        /*bAutoDestroy=*/true,
        /*bAutoActivate=*/true,
        ENCPoolMethod::AutoRelease,
        /*bPreCullCheck=*/true);
    if (Comp)
    {
        Comp->SetVariablePosition(FName(TEXT("BeamEnd")), EndLoc);
        Comp->SetVariableVec3(FName(TEXT("User.BeamEnd")), EndLoc);
        Comp->SetVariableFloat(FName(TEXT("TracerLength")), Dist);
    }
    return Comp != nullptr;
}

UNiagaraComponent* UWW3VFXSubsystem::AttachRocketTrail(USceneComponent* AttachParent, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender() || !AttachParent || !NS_RocketTrailRibbon)
    {
        return nullptr;
    }

    if (!TryConsumeBudget())
    {
        return nullptr;
    }

    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAttached(
        NS_RocketTrailRibbon.Get(),
        AttachParent,
        NAME_None,
        FVector::ZeroVector,
        FRotator::ZeroRotator,
        EAttachLocation::KeepRelativeOffset,
        /*bAutoDestroy=*/true);
    if (Comp)
    {
        Comp->SetRelativeScale3D(FVector(FMath::Clamp(Scale * 0.45f, 0.20f, 0.95f)));
    }
    return Comp;
}

bool UWW3VFXSubsystem::SpawnWreckFireSmoke(const FVector& WorldLoc, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender() || !NS_WreckFireSmoke)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale * 0.55f, 0.45f, 0.95f);
    const FRotator RandYaw(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World,
        NS_WreckFireSmoke.Get(),
        WorldLoc,
        RandYaw,
        FVector(ClampedScale),
        /*bAutoDestroy=*/true,
        /*bAutoActivate=*/true,
        ENCPoolMethod::AutoRelease,
        /*bPreCullCheck=*/true);
    return Comp != nullptr;
}

bool UWW3VFXSubsystem::SpawnVehicleDust(const FVector& WorldLoc, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender() || !NS_VehicleDust)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale * 0.30f, 0.14f, 0.45f);
    const FRotator RandYaw(0.f, FMath::FRandRange(0.f, 360.f), 0.f);
    UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
        World,
        NS_VehicleDust.Get(),
        WorldLoc,
        RandYaw,
        FVector(ClampedScale),
        /*bAutoDestroy=*/true,
        /*bAutoActivate=*/true,
        ENCPoolMethod::AutoRelease,
        /*bPreCullCheck=*/true);
    return Comp != nullptr;
}

void UWW3VFXSubsystem::ConsumeMassCombatEvents(const TArray<FWW3MassCombatEvent>& Events)
{
    if (Events.IsEmpty() || LoadedSystemCount <= 0)
    {
        return;
    }

    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !FApp::CanEverRender())
    {
        return;
    }

    auto IsBudgetExhausted = [this]() -> bool
    {
        return static_cast<uint32>(GFrameCounter) == LastFrameCounter && SpawnsThisFrame >= MaxNiagaraSpawnsPerFrame;
    };

    // Pass 1: High-impact battlefield explosions, craters, and burning armored wrecks (zero SpawnActor!)
    for (const FWW3MassCombatEvent& Ev : Events)
    {
        if (IsBudgetExhausted())
        {
            return;
        }

        switch (Ev.Kind)
        {
        case FWW3MassCombatEvent::EKind::Explosion:
            SpawnExplosion(Ev.EndWorld, Ev.Scale, Ev.WeaponClass >= 2 || Ev.Scale >= 1.4f);
            break;

        case FWW3MassCombatEvent::EKind::ArtilleryCrater:
            SpawnExplosion(Ev.EndWorld, FMath::Max(Ev.Scale, 1.35f), true);
            break;

        case FWW3MassCombatEvent::EKind::UnitDestroyed:
            SpawnExplosion(Ev.EndWorld, FMath::Max(Ev.Scale, 0.95f), Ev.WeaponClass >= 2);
            if (!IsBudgetExhausted() && (Ev.WeaponClass >= 1 || Ev.Scale >= 0.95f))
            {
                SpawnWreckFireSmoke(Ev.EndWorld, FMath::Clamp(Ev.Scale, 0.75f, 2.2f));
            }
            break;

        default:
            break;
        }
    }

    // Pass 2: Directional muzzle flashes and sleek ballistic tracers
    for (const FWW3MassCombatEvent& Ev : Events)
    {
        if (IsBudgetExhausted())
        {
            return;
        }

        switch (Ev.Kind)
        {
        case FWW3MassCombatEvent::EKind::MuzzleFlash:
            SpawnMuzzleFlash(Ev.StartWorld, Ev.EndWorld - Ev.StartWorld, Ev.Scale);
            break;

        case FWW3MassCombatEvent::EKind::Tracer:
            SpawnTracer(Ev.StartWorld, Ev.EndWorld, Ev.Scale);
            if (!IsBudgetExhausted() && Ev.WeaponClass >= 1)
            {
                SpawnMuzzleFlash(Ev.StartWorld, Ev.EndWorld - Ev.StartWorld, Ev.Scale * 0.85f);
            }
            break;

        default:
            break;
        }
    }
}
