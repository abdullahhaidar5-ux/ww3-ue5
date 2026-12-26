#include "WW3VFXSubsystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "WW3MassBattleSubsystem.h"
#include "Components/SceneComponent.h"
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
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer())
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

    const float ClampedScale = FMath::Clamp(Scale, 0.25f, 5.0f);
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
    return Comp != nullptr;
}

bool UWW3VFXSubsystem::SpawnMuzzleFlash(const FVector& WorldLoc, const FVector& ForwardDir, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !NS_MuzzleFlash)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const FVector SafeDir = ForwardDir.IsNearlyZero() ? FVector::ForwardVector : ForwardDir.GetSafeNormal();
    const float ClampedScale = FMath::Clamp(Scale, 0.20f, 4.0f);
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
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !NS_BallisticTracer)
    {
        return false;
    }

    const FVector Delta = EndLoc - StartLoc;
    const float Dist = Delta.Size();
    if (Dist < 20.f || !TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale, 0.25f, 3.0f);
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
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !AttachParent || !NS_RocketTrailRibbon)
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
        Comp->SetRelativeScale3D(FVector(FMath::Clamp(Scale, 0.25f, 4.0f)));
    }
    return Comp;
}

bool UWW3VFXSubsystem::SpawnWreckFireSmoke(const FVector& WorldLoc, float Scale)
{
    UWorld* World = GetWorld();
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !NS_WreckFireSmoke)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale, 0.30f, 4.0f);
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
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer() || !NS_VehicleDust)
    {
        return false;
    }

    if (!TryConsumeBudget())
    {
        return false;
    }

    const float ClampedScale = FMath::Clamp(Scale, 0.30f, 3.5f);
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
    if (!World || World->bIsTearingDown || IsRunningDedicatedServer())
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
