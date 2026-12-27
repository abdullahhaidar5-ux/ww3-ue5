#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3VFXSubsystem.h"
#include "WW3VfxDirector.h"
#include "NiagaraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/AudioComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"

namespace
{
    struct FCachedOrdnanceMesh
    {
        TWeakObjectPtr<UStaticMesh> Mesh;
        bool bAttempted = false;
        FQuat AlignQuat = FQuat::Identity;
        float MaxAxisUU = 100.f;
        uint8 LongAxis = 0; // 0=X, 1=Y, 2=Z
    };

    enum class EMissileSlot : uint8
    {
        Cruise = 0,
        ATGM = 1,
        Ballistic = 2,
        ArtilleryShell = 3,
        LegacyFallback = 4,
        ExhaustCone = 5,
        Count = 6
    };

    FCachedOrdnanceMesh GOrdnanceMeshes[static_cast<int32>(EMissileSlot::Count)];
    TWeakObjectPtr<UMaterialInterface> GCachedRocketExhaustMat;
    bool GAttemptedExhaustMatLoad = false;
    TWeakObjectPtr<UMaterialInterface> GCachedOrdnanceBodyMat;
    bool GAttemptedOrdnanceBodyMatLoad = false;

    UStaticMesh* TryLoadStaticMeshSafe(const FString& PkgPath)
    {
        if (PkgPath.IsEmpty() || !FPackageName::IsValidLongPackageName(PkgPath) || !FPackageName::DoesPackageExist(PkgPath))
        {
            return nullptr;
        }
        const FString ShortName = FPackageName::GetShortName(PkgPath);
        UStaticMesh* Loaded = LoadObject<UStaticMesh>(nullptr, *(PkgPath + TEXT(".") + ShortName), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Loaded)
        {
            Loaded = LoadObject<UStaticMesh>(nullptr, *PkgPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return Loaded;
    }

    UStaticMesh* ProbeCycle1OrdnanceMesh(const TCHAR* BasePkg)
    {
        const FString Base(BasePkg);
        if (UStaticMesh* M = TryLoadStaticMeshSafe(Base))
        {
            return M;
        }
        const FString Short = FPackageName::GetShortName(Base);
        const FString Nested = FString::Printf(TEXT("%s/StaticMeshes/%s"), *Base, *Short);
        if (UStaticMesh* M = TryLoadStaticMeshSafe(Nested))
        {
            return M;
        }
        const FString DoubleNested = FString::Printf(TEXT("%s/%s/StaticMeshes/%s"), *Base, *Short, *Short);
        return TryLoadStaticMeshSafe(DoubleNested);
    }

    void ComputeLongestAxisAlign(UStaticMesh* Mesh, FQuat& OutAlignQuat, float& OutMaxAxisUU, uint8& OutLongAxis, bool bFlipExhaustTip = false, bool bPreferZAxis = false)
    {
        if (!Mesh)
        {
            OutAlignQuat = FQuat::Identity;
            OutMaxAxisUU = 100.f;
            OutLongAxis = 0;
            return;
        }
        const FVector Sz = Mesh->GetBounds().GetBox().GetSize();
        const float SX = FMath::Max<float>(static_cast<float>(Sz.X), 1.f);
        const float SY = FMath::Max<float>(static_cast<float>(Sz.Y), 1.f);
        const float SZ = FMath::Max<float>(static_cast<float>(Sz.Z), 1.f);
        OutMaxAxisUU = FMath::Max3(SX, SY, SZ);

        // Orient longest axis strictly along +X forward velocity direction (or -X for exhaust flame cone)
        if (bPreferZAxis || (SZ > SX * 1.05f && SZ > SY * 1.05f))
        {
            OutLongAxis = 2;
            OutAlignQuat = FRotator(bFlipExhaustTip ? 90.f : -90.f, 0.f, 0.f).Quaternion();
        }
        else if (SY > SX * 1.05f && SY >= SZ)
        {
            OutLongAxis = 1;
            OutAlignQuat = FRotator(0.f, bFlipExhaustTip ? 90.f : -90.f, 0.f).Quaternion();
        }
        else
        {
            OutLongAxis = 0;
            OutAlignQuat = bFlipExhaustTip ? FRotator(0.f, 180.f, 0.f).Quaternion() : FQuat::Identity;
        }
    }

    UStaticMesh* GetCachedOrdnanceSlot(EMissileSlot Slot, FQuat& OutAlignQuat, float& OutMaxAxisUU, uint8* OutLongAxis = nullptr)
    {
        FCachedOrdnanceMesh& Entry = GOrdnanceMeshes[static_cast<int32>(Slot)];
        if (!Entry.Mesh.IsValid() && !Entry.bAttempted)
        {
            Entry.bAttempted = true;
            UStaticMesh* Loaded = nullptr;
            bool bUsedEngineCone = false;
            switch (Slot)
            {
            case EMissileSlot::Cruise:
                Loaded = ProbeCycle1OrdnanceMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Missile_Cruise"));
                break;
            case EMissileSlot::ATGM:
                Loaded = ProbeCycle1OrdnanceMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Missile_ATGM"));
                break;
            case EMissileSlot::Ballistic:
                Loaded = ProbeCycle1OrdnanceMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Missile_Ballistic"));
                break;
            case EMissileSlot::ArtilleryShell:
                Loaded = ProbeCycle1OrdnanceMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Shell_Artillery"));
                break;
            case EMissileSlot::LegacyFallback:
                Loaded = LoadObject<UStaticMesh>(
                    nullptr,
                    TEXT("/Game/Assets/BakedModels/missile/missile/StaticMeshes/missile.missile"),
                    nullptr,
                    LOAD_NoWarn | LOAD_Quiet);
                break;
            case EMissileSlot::ExhaustCone:
                Loaded = ProbeCycle1OrdnanceMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_RocketExhaustCone"));
                if (!Loaded)
                {
                    Loaded = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"), nullptr, LOAD_NoWarn | LOAD_Quiet);
                    bUsedEngineCone = (Loaded != nullptr);
                }
                break;
            default:
                break;
            }
            if (Loaded)
            {
                Entry.Mesh = Loaded;
                ComputeLongestAxisAlign(Loaded, Entry.AlignQuat, Entry.MaxAxisUU, Entry.LongAxis, Slot == EMissileSlot::ExhaustCone, bUsedEngineCone);
            }
        }
        OutAlignQuat = Entry.AlignQuat;
        OutMaxAxisUU = Entry.MaxAxisUU;
        if (OutLongAxis) *OutLongAxis = Entry.LongAxis;
        return Entry.Mesh.Get();
    }

    UStaticMesh* ResolveMissileMeshForKind(EWW3OrdnanceKind Kind, FQuat& OutAlignQuat, float& OutMaxAxisUU, bool& bOutUsedLegacyFallback)
    {
        bOutUsedLegacyFallback = false;
        EMissileSlot PrimarySlot = EMissileSlot::ATGM;
        if (Kind == EWW3OrdnanceKind::ArtilleryShell || Kind == EWW3OrdnanceKind::MortarShell)
        {
            PrimarySlot = EMissileSlot::ArtilleryShell;
        }
        else if (Kind == EWW3OrdnanceKind::BallisticStrike)
        {
            PrimarySlot = EMissileSlot::Ballistic;
        }
        else if (Kind == EWW3OrdnanceKind::CruiseMissile)
        {
            PrimarySlot = EMissileSlot::Cruise;
        }

        if (UStaticMesh* M = GetCachedOrdnanceSlot(PrimarySlot, OutAlignQuat, OutMaxAxisUU))
        {
            return M;
        }
        bOutUsedLegacyFallback = true;
        return GetCachedOrdnanceSlot(EMissileSlot::LegacyFallback, OutAlignQuat, OutMaxAxisUU);
    }

    UMaterialInterface* GetCachedRocketExhaustMaterial()
    {
        if (!GCachedRocketExhaustMat.IsValid() && !GAttemptedExhaustMatLoad)
        {
            GAttemptedExhaustMatLoad = true;
            const FString MatPkg(TEXT("/Game/Materials/M_WW3_RocketExhaust"));
            if (FPackageName::DoesPackageExist(MatPkg))
            {
                GCachedRocketExhaustMat = LoadObject<UMaterialInterface>(
                    nullptr,
                    TEXT("/Game/Materials/M_WW3_RocketExhaust.M_WW3_RocketExhaust"),
                    nullptr,
                    LOAD_NoWarn | LOAD_Quiet);
            }
        }
        return GCachedRocketExhaustMat.Get();
    }

    UMaterialInterface* GetCachedOrdnanceBodyMaterial()
    {
        if (!GCachedOrdnanceBodyMat.IsValid() && !GAttemptedOrdnanceBodyMatLoad)
        {
            GAttemptedOrdnanceBodyMatLoad = true;
            static const TCHAR* Candidates[] = {
                TEXT("/Game/Materials/M_WW3_Gunmetal"),
                TEXT("/Game/Materials/M_WW3_CoH3_Wreck"),
                TEXT("/Engine/BasicShapes/BasicShapeMaterial")
            };
            for (const TCHAR* Pkg : Candidates)
            {
                const FString PkgStr(Pkg);
                if (FPackageName::DoesPackageExist(PkgStr))
                {
                    const FString Short = FPackageName::GetShortName(PkgStr);
                    if (UMaterialInterface* Loaded = LoadObject<UMaterialInterface>(nullptr, *(PkgStr + TEXT(".") + Short), nullptr, LOAD_NoWarn | LOAD_Quiet))
                    {
                        GCachedOrdnanceBodyMat = Loaded;
                        break;
                    }
                }
            }
        }
        return GCachedOrdnanceBodyMat.Get();
    }

    // Lightweight per-frame contrail guard to keep 60+ FPS even during massive saturation barrages
    uint64 GLastContrailFrame = 0;
    int32 GContrailsThisFrame = 0;
    constexpr int32 GMaxContrailsPerFrame = 10;

    bool TryConsumeContrailFrameBudget()
    {
        if (GFrameCounter != GLastContrailFrame)
        {
            GLastContrailFrame = GFrameCounter;
            GContrailsThisFrame = 0;
        }
        if (GContrailsThisFrame >= GMaxContrailsPerFrame)
        {
            return false;
        }
        ++GContrailsThisFrame;
        return true;
    }
}

AWW3ProjectileActor::AWW3ProjectileActor()
{
    PrimaryActorTick.bCanEverTick = true;

    ShellMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShellMesh"));
    SetRootComponent(ShellMesh);
    ShellMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ShellMesh->SetCastShadow(false);
    ShellMesh->SetReceivesDecals(false);

    RocketExhaustComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RocketExhaustComp"));
    RocketExhaustComp->SetupAttachment(ShellMesh);
    RocketExhaustComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RocketExhaustComp->SetCastShadow(false);
    RocketExhaustComp->SetReceivesDecals(false);
    RocketExhaustComp->SetVisibility(false);

    TracerLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("TracerLight"));
    TracerLight->SetupAttachment(ShellMesh);
    TracerLight->SetIntensity(0.f);
    TracerLight->SetAttenuationRadius(520.f);
    TracerLight->SetCastShadows(false);
}

EWW3OrdnanceKind AWW3ProjectileActor::ClassifyWeaponOrdnance(FName WeaponType, bool bHeavySplash, bool bIsOffMapStrike, bool bAntiAir)
{
    const FString W = WeaponType.ToString().ToLower();
    if (W == TEXT("bb") || W == TEXT("super") || W == TEXT("ballistic") || W == TEXT("shahab") || W == TEXT("icbm")
        || W == TEXT("hwasong") || W == TEXT("df") || W == TEXT("iskander") || W == TEXT("shaheen") || W == TEXT("tayfun")
        || W == TEXT("hyunmoo") || W == TEXT("qadr") || W == TEXT("khorramshahr"))
    {
        return EWW3OrdnanceKind::BallisticStrike;
    }
    if (W == TEXT("cruise") || W == TEXT("tomahawk") || W == TEXT("kalibr") || W == TEXT("scalp")
        || W == TEXT("stormshadow") || W == TEXT("storm") || W == TEXT("taurus") || W == TEXT("neptune")
        || W == TEXT("brahmos"))
    {
        return EWW3OrdnanceKind::CruiseMissile;
    }
    // Keep gun-based "flak" out of SAMGuided (heavy flak burst / autocannon tracer)
    if (W == TEXT("flak") || W == TEXT("aa_gun") || W == TEXT("ciws"))
    {
        return EWW3OrdnanceKind::BulletTracer;
    }
    // Check bAntiAir / sam / aa BEFORE generic "missile" so SAM & coastal AA batteries fire vertical-boost SAMGuided interceptors
    if (bAntiAir || W == TEXT("sam") || W == TEXT("aa") || W == TEXT("patriot") || W == TEXT("s400") || W == TEXT("tor"))
    {
        return EWW3OrdnanceKind::SAMGuided;
    }
    if (W == TEXT("missile"))
    {
        return EWW3OrdnanceKind::CruiseMissile;
    }
    if (W == TEXT("arty") || W == TEXT("howitzer") || W == TEXT("shell_arty") || W == TEXT("artillery") || W == TEXT("spg"))
    {
        return EWW3OrdnanceKind::ArtilleryShell;
    }
    if (W == TEXT("mortar") || W == TEXT("shell_mortar"))
    {
        return EWW3OrdnanceKind::MortarShell;
    }
    if (W == TEXT("at") || W == TEXT("atgm") || W == TEXT("javelin") || W == TEXT("tow") || W == TEXT("kornet"))
    {
        return EWW3OrdnanceKind::ATGMTopAttack;
    }
    if (W == TEXT("rocket") || W == TEXT("mlrs") || W == TEXT("grad") || W == TEXT("himars") || W == TEXT("rpg") || W == TEXT("boom"))
    {
        return EWW3OrdnanceKind::RocketUnguided;
    }
    if (bIsOffMapStrike)
    {
        return EWW3OrdnanceKind::BallisticStrike;
    }
    if (W == TEXT("tank") || W == TEXT("cannon") || W == TEXT("ap") || W == TEXT("shell") || bHeavySplash)
    {
        return EWW3OrdnanceKind::TankAPFSDS;
    }
    return EWW3OrdnanceKind::BulletTracer;
}

bool AWW3ProjectileActor::IsPoweredOrdnance() const
{
    return OrdnanceKind == EWW3OrdnanceKind::RocketUnguided
        || OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack
        || OrdnanceKind == EWW3OrdnanceKind::SAMGuided
        || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile
        || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike;
}

bool AWW3ProjectileActor::IsArtilleryOrdnance() const
{
    return OrdnanceKind == EWW3OrdnanceKind::ArtilleryShell
        || OrdnanceKind == EWW3OrdnanceKind::MortarShell;
}

void AWW3ProjectileActor::SetSourceWeaponType(FName InWeaponType)
{
    SourceWeaponType = InWeaponType;
    if (InWeaponType.ToString().Equals(TEXT("bb"), ESearchCase::IgnoreCase))
    {
        bIsBunkerBuster = true;
    }
}

void AWW3ProjectileActor::SetFlightLoopAudio(UAudioComponent* InAudioComp)
{
    if (FlightLoopAudioComp.IsValid() && FlightLoopAudioComp.Get() != InAudioComp)
    {
        FlightLoopAudioComp->Stop();
    }
    FlightLoopAudioComp = InAudioComp;
}

void AWW3ProjectileActor::StopFlightLoopAudio()
{
    if (UAudioComponent* AC = FlightLoopAudioComp.Get())
    {
        if (AC->IsPlaying())
        {
            AC->FadeOut(0.08f, 0.f);
        }
        AC->Stop();
    }
    FlightLoopAudioComp.Reset();
}

void AWW3ProjectileActor::StopTrailEffects()
{
    if (TrailVfxHandle > 0)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->StopEmitter(TrailVfxHandle);
            }
        }
        TrailVfxHandle = 0;
    }
    if (TrailNiagaraComp)
    {
        TrailNiagaraComp->Deactivate();
        TrailNiagaraComp = nullptr;
    }
}

void AWW3ProjectileActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    StopFlightLoopAudio();
    StopTrailEffects();
    Super::EndPlay(EndPlayReason);
}

void AWW3ProjectileActor::SetHomingTarget(AActor* TargetActor)
{
    HomingTarget = TargetActor;
    if (TargetActor)
    {
        PrevHomingTargetPos = TargetActor->GetActorLocation() + FVector(0.f, 0.f, 55.f);
        bHasPrevHomingPos = true;
    }
    else
    {
        bHasPrevHomingPos = false;
    }
}

void AWW3ProjectileActor::SetupOrdnanceVisuals(UStaticMesh* FallbackMesh, UMaterialInterface* TracerMat, const FLinearColor& Color, float ScaleUU)
{
    StopFlightLoopAudio();
    StopTrailEffects();

    const bool bIsMissile = IsPoweredOrdnance();
    const bool bIsArtillery = IsArtilleryOrdnance();
    const bool bUsesOrdnanceMesh = bIsMissile || bIsArtillery;
    const bool bIsTankDart = (OrdnanceKind == EWW3OrdnanceKind::TankAPFSDS);

    ActiveMeshAlignQuat = FQuat::Identity;
    float MissileMaxAxis = 100.f;
    bool bUsedLegacyFallback = false;
    UStaticMesh* OrdnanceMesh = bUsesOrdnanceMesh
        ? ResolveMissileMeshForKind(OrdnanceKind, ActiveMeshAlignQuat, MissileMaxAxis, bUsedLegacyFallback)
        : nullptr;

    if (OrdnanceMesh)
    {
        ShellMesh->SetStaticMesh(OrdnanceMesh);
        ShellMesh->SetVisibility(true);
        // Realistic modern military ordnance proportions (unmistakable dramatic size for silo-launched superweapons!)
        if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        {
            VisualLengthUU = bUseVlsColdLaunch
                ? FMath::Clamp(ScaleUU * 3.8f, 235.f, 310.f)
                : FMath::Clamp(ScaleUU * 2.5f, 150.f, 210.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
        {
            VisualLengthUU = bUseVlsColdLaunch
                ? FMath::Clamp(ScaleUU * 3.1f, 185.f, 245.f)
                : FMath::Clamp(ScaleUU * 2.2f, 130.f, 195.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack || OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 1.5f, 75.f, 115.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::ArtilleryShell)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 0.95f, 52.f, 72.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::MortarShell)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 0.72f, 38.f, 54.f);
        }
        else
        {
            // RocketUnguided (MLRS / Grad / HIMARS / RPG)
            VisualLengthUU = FMath::Clamp(ScaleUU * 0.90f, 44.f, 65.f);
        }
        const float UniformS = FMath::Clamp(VisualLengthUU / FMath::Max(1.f, MissileMaxAxis), 0.05f, 12.f);
        ShellMesh->SetWorldScale3D(FVector(UniformS));

        // Preserve authentic multi-material PBR slots on Cycle-1 meshes (olive/copper/brass 155mm shell,
        // warhead bands/radome/nozzle on Cruise & Ballistic missiles). ONLY apply OliveDrab MID on legacy fallback!
        const bool bMeshHasAuthoredMaterials = !bUsedLegacyFallback
            && OrdnanceMesh->GetStaticMaterials().Num() > 0
            && OrdnanceMesh->GetStaticMaterials()[0].MaterialInterface != nullptr;
        if (bMeshHasAuthoredMaterials)
        {
            ShellMesh->EmptyOverrideMaterials();
        }
        else if (UMaterialInterface* BodyBaseMat = GetCachedOrdnanceBodyMaterial())
        {
            if (UMaterialInstanceDynamic* BodyMID = UMaterialInstanceDynamic::Create(BodyBaseMat, this))
            {
                const FLinearColor OliveDrab(0.18f, 0.21f, 0.16f, 1.0f);
                BodyMID->SetVectorParameterValue(TEXT("BaseColor"), OliveDrab);
                BodyMID->SetVectorParameterValue(TEXT("Color"), OliveDrab);
                BodyMID->SetVectorParameterValue(TEXT("Tint"), OliveDrab);
                BodyMID->SetScalarParameterValue(TEXT("Roughness"), 0.65f);
                BodyMID->SetScalarParameterValue(TEXT("Metallic"), 0.25f);
                const int32 NumMats = FMath::Max(1, ShellMesh->GetNumMaterials());
                for (int32 SlotIdx = 0; SlotIdx < NumMats; ++SlotIdx)
                {
                    ShellMesh->SetMaterial(SlotIdx, BodyMID);
                }
            }
        }
    }
    else
    {
        if (FallbackMesh)
        {
            ShellMesh->SetStaticMesh(FallbackMesh);
        }

        // Prevent double tracers: hide bulky ShellMesh for BulletTracer when WW3VfxDirector spawns the sleek SpawnTracer streak
        const bool bUseSleekVfxTracer = (!bIsTankDart && OrdnanceKind == EWW3OrdnanceKind::BulletTracer
            && GetWorld() && GetWorld()->GetSubsystem<UWW3VfxDirector>() != nullptr);
        ShellMesh->SetVisibility(!bUseSleekVfxTracer);

        if (bIsTankDart)
        {
            // Crisp bright golden tungsten APFSDS saboted penetrator dart
            const float Len = FMath::Clamp(ScaleUU / 28.f, 0.95f, 1.85f);
            VisualLengthUU = Len * 540.f;
            ShellMesh->SetWorldScale3D(FVector(Len * 6.2f, Len * 0.048f, Len * 0.048f));
        }
        else
        {
            // Razor-thin realistic military rifle/autocannon tracer
            const float Len = FMath::Clamp(ScaleUU / 32.f, 0.35f, 1.45f);
            VisualLengthUU = Len * 360.f;
            ShellMesh->SetWorldScale3D(FVector(Len * 4.6f, Len * 0.024f, Len * 0.024f));
        }

        if (TracerMat && !bUseSleekVfxTracer)
        {
            if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(TracerMat, this))
            {
                const FLinearColor TracerCol = bIsTankDart
                    ? FLinearColor(1.0f, 0.86f, 0.34f, 1.0f)
                    : FLinearColor(0.98f, 0.66f, 0.20f, 1.0f);
                MID->SetVectorParameterValue(TEXT("Color"), TracerCol);
                MID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsTankDart ? 5.8f : 3.4f);
                ShellMesh->SetMaterial(0, MID);
            }
        }
    }

    // Glowing flickering rocket exhaust cone behind every powered missile/rocket!
    if (RocketExhaustComp)
    {
        if (bIsMissile)
        {
            float ExhaustMaxAxis = 100.f;
            UStaticMesh* ExhaustMesh = GetCachedOrdnanceSlot(EMissileSlot::ExhaustCone, ExhaustAlignQuat, ExhaustMaxAxis);
            if (ExhaustMesh)
            {
                RocketExhaustComp->SetStaticMesh(ExhaustMesh);
                UMaterialInterface* ExhaustBaseMat = GetCachedRocketExhaustMaterial();
                if (!ExhaustBaseMat)
                {
                    ExhaustBaseMat = TracerMat;
                }
                if (ExhaustBaseMat)
                {
                    ExhaustMID = UMaterialInstanceDynamic::Create(ExhaustBaseMat, this);
                    if (ExhaustMID)
                    {
                        const bool bIsMLRSRocket = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided);
                        const FLinearColor WarmCore = bIsMLRSRocket
                            ? FLinearColor(1.0f, 0.90f, 0.56f, 1.0f)
                            : FLinearColor(1.0f, 0.84f, 0.44f, 1.0f);
                        const FLinearColor WarmFlame = bIsMLRSRocket
                            ? FLinearColor(1.0f, 0.76f, 0.28f, 1.0f)
                            : FLinearColor(1.0f, 0.68f, 0.22f, 1.0f);
                        ExhaustMID->SetVectorParameterValue(TEXT("Color"), WarmCore);
                        ExhaustMID->SetVectorParameterValue(TEXT("BaseColor"), WarmCore);
                        ExhaustMID->SetVectorParameterValue(TEXT("FlameColor"), WarmFlame);
                        ExhaustMID->SetVectorParameterValue(TEXT("EmissiveColor"), WarmCore);
                        ExhaustMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsMLRSRocket ? 16.0f : 14.0f);
                        RocketExhaustComp->SetMaterial(0, ExhaustMID);
                    }
                }
                RocketExhaustComp->SetVisibility(true);
            }
            else
            {
                RocketExhaustComp->SetVisibility(false);
            }
        }
        else
        {
            // Artillery & mortar shells have NO rocket motor!
            RocketExhaustComp->SetVisibility(false);
        }
    }

    // Persistent white-grey smoke + GPU ribbon plume ONLY for powered missiles/rockets (7.5s / 12s / 16s)
    if (bIsMissile)
    {
        if (UWorld* W = GetWorld())
        {
            const float TrailScale = FMath::Clamp(VisualLengthUU / 165.f, 0.85f, 2.4f);
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                EWW3VfxPlumeKind PlumeKind = EWW3VfxPlumeKind::RocketMLRS;
                if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
                {
                    PlumeKind = EWW3VfxPlumeKind::Ballistic;
                }
                else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
                {
                    PlumeKind = EWW3VfxPlumeKind::Cruise;
                }
                else if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
                {
                    PlumeKind = EWW3VfxPlumeKind::SAM;
                }
                TrailVfxHandle = VfxDir->AttachMissilePlume(ShellMesh, TrailScale, PlumeKind);
            }
            else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
            {
                TrailNiagaraComp = VfxSys->AttachRocketTrail(ShellMesh, TrailScale);
            }
        }
    }

    // Terrain-illuminating orange exhaust lights for missiles, white-orange reentry plasma for Ballistic, crisp gold flash for TankAPFSDS
    if (TracerLight)
    {
        if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        {
            BaseLightIntensity = 19000.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.72f, 0.34f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(1500.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
        {
            BaseLightIntensity = 18000.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.52f, 0.10f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(1400.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided)
        {
            BaseLightIntensity = 14000.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.56f, 0.14f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(950.f);
        }
        else if (bIsMissile)
        {
            BaseLightIntensity = 10500.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.54f, 0.14f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(740.f);
        }
        else if (bIsTankDart)
        {
            BaseLightIntensity = 8600.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.86f, 0.38f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(640.f);
        }
        else if (bIsArtillery)
        {
            // Subtle warm copper-base glint ONLY (no rocket motor flare!)
            BaseLightIntensity = 1400.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.72f, 0.32f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(280.f);
        }
        else
        {
            const bool bIsFlakBurst = SourceWeaponType.ToString().Equals(TEXT("flak"), ESearchCase::IgnoreCase);
            if (bIsFlakBurst)
            {
                BaseLightIntensity = 4200.f;
                TracerLight->SetLightColor(FLinearColor(1.0f, 0.78f, 0.34f));
                TracerLight->SetIntensity(BaseLightIntensity);
                TracerLight->SetAttenuationRadius(420.f);
            }
            else
            {
                BaseLightIntensity = 0.f;
                TracerLight->SetIntensity(0.f);
                if (!Color.Equals(FLinearColor::Black))
                {
                    TracerLight->SetLightColor(Color);
                }
            }
        }
    }
}

void AWW3ProjectileActor::UpdateExhaustVisuals(const FVector& Pos, const FVector& DirNorm)
{
    if (!RocketExhaustComp || !RocketExhaustComp->IsVisible() || DirNorm.IsNearlyZero())
    {
        return;
    }

    const bool bIsVlsBoost = ((OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        && bUseVlsColdLaunch && Elapsed < ColdLaunchSec + 0.35f);
    const float VlsBoostAlpha = bIsVlsBoost
        ? FMath::Clamp(1.f - (Elapsed / FMath::Max(0.1f, ColdLaunchSec + 0.35f)), 0.f, 1.f)
        : 0.f;
    const float BoostMul = bIsVlsBoost
        ? FMath::Lerp(1.25f, 2.35f, VlsBoostAlpha)
        : ((Elapsed < 0.35f) ? FMath::Lerp(1.45f, 1.0f, Elapsed / 0.35f) : 1.0f);
    const bool bIsMLRSRocket = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided);
    const bool bIsBallistic = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike);
    const float Flicker = bIsMLRSRocket
        ? (0.76f + 0.42f * FMath::Abs(FMath::Sin(Elapsed * 78.f + CorkscrewPhase)))
        : (0.84f + 0.32f * FMath::Abs(FMath::Sin(Elapsed * 68.f + CorkscrewPhase)));
    const bool bHeavy = (bIsBallistic || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile);

    // Hypersonic reentry plasma sheath stretch & blinding white-orange halo on BallisticStrike descent!
    const float PlasmaStretch = (bIsBallistic && ReentryPlasmaAlpha > 0.05f) ? FMath::Lerp(1.0f, 1.85f, ReentryPlasmaAlpha) : 1.0f;
    const float PlasmaRadiusMul = (bIsBallistic && ReentryPlasmaAlpha > 0.05f) ? FMath::Lerp(1.0f, 1.65f, ReentryPlasmaAlpha) : 1.0f;

    const float FlameLenUU = VisualLengthUU * (bHeavy ? 0.85f : (bIsMLRSRocket ? 0.80f : 0.68f)) * BoostMul * Flicker * PlasmaStretch;
    const float FlameRadUU = VisualLengthUU * (bHeavy ? 0.175f : (bIsMLRSRocket ? 0.165f : 0.140f)) * (0.90f + 0.16f * Flicker) * PlasmaRadiusMul;

    const float TailOffsetMul = (bIsBallistic && ReentryPlasmaAlpha > 0.2f)
        ? FMath::Lerp(0.46f, 0.12f, ReentryPlasmaAlpha) // Pull plasma halo forward around reentry warhead!
        : 0.46f;
    const FVector TailPos = Pos - DirNorm * (VisualLengthUU * TailOffsetMul + FlameLenUU * 0.38f);
    const FQuat VelQ = DirNorm.ToOrientationQuat();
    const FQuat ExhaustRot = VelQ * ExhaustAlignQuat;

    // Scale exhaust cone along its true longest axis (supports X-, Y-, or Z-authored meshes + Engine Cone!)
    const FCachedOrdnanceMesh& ExEntry = GOrdnanceMeshes[static_cast<int32>(EMissileSlot::ExhaustCone)];
    const float AxisDiv = FMath::Max(1.f, ExEntry.MaxAxisUU);
    const float LenScale = FlameLenUU / AxisDiv;
    const float RadScale = FlameRadUU / AxisDiv;
    const FVector ConeScale = (ExEntry.LongAxis == 2)
        ? FVector(RadScale, RadScale, LenScale)
        : ((ExEntry.LongAxis == 1) ? FVector(RadScale, LenScale, RadScale) : FVector(LenScale, RadScale, RadScale));
    RocketExhaustComp->SetWorldLocationAndRotation(TailPos, ExhaustRot.Rotator());
    RocketExhaustComp->SetWorldScale3D(ConeScale);

    if (ExhaustMID)
    {
        if (bIsVlsBoost)
        {
            // Blinding incandescent silo ignition exhaust cone during straight-+Z silo pit climb!
            const FLinearColor SiloCore = FMath::Lerp(FLinearColor(1.0f, 0.86f, 0.46f, 1.0f), FLinearColor(1.0f, 0.97f, 0.78f, 1.0f), VlsBoostAlpha);
            const FLinearColor SiloFlame = FMath::Lerp(FLinearColor(1.0f, 0.68f, 0.22f, 1.0f), FLinearColor(1.0f, 0.84f, 0.38f, 1.0f), VlsBoostAlpha);
            ExhaustMID->SetVectorParameterValue(TEXT("Color"), SiloCore);
            ExhaustMID->SetVectorParameterValue(TEXT("BaseColor"), SiloCore);
            ExhaustMID->SetVectorParameterValue(TEXT("FlameColor"), SiloFlame);
            ExhaustMID->SetVectorParameterValue(TEXT("EmissiveColor"), SiloCore);
            ExhaustMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(15.0f, 26.0f, VlsBoostAlpha));
        }
        else if (bIsBallistic && ReentryPlasmaAlpha > 0.02f)
        {
            const FLinearColor PlasmaCore = FMath::Lerp(FLinearColor(1.0f, 0.84f, 0.44f, 1.0f), FLinearColor(1.0f, 0.95f, 0.80f, 1.0f), ReentryPlasmaAlpha);
            const FLinearColor PlasmaEdge = FMath::Lerp(FLinearColor(1.0f, 0.68f, 0.22f, 1.0f), FLinearColor(1.0f, 0.72f, 0.32f, 1.0f), ReentryPlasmaAlpha);
            ExhaustMID->SetVectorParameterValue(TEXT("Color"), PlasmaCore);
            ExhaustMID->SetVectorParameterValue(TEXT("BaseColor"), PlasmaCore);
            ExhaustMID->SetVectorParameterValue(TEXT("FlameColor"), PlasmaEdge);
            ExhaustMID->SetVectorParameterValue(TEXT("EmissiveColor"), PlasmaCore);
            ExhaustMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(14.0f, 24.0f, ReentryPlasmaAlpha));
        }
    }

    if (TracerLight && BaseLightIntensity > 0.f)
    {
        if (bIsVlsBoost)
        {
            // Dynamic ground-lighting beacon illuminating the open silo pit and surrounding terrain!
            const float SiloLightIntensity = FMath::Lerp(BaseLightIntensity, 46000.f, VlsBoostAlpha);
            TracerLight->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.58f, 0.16f), FLinearColor(1.0f, 0.88f, 0.56f), VlsBoostAlpha));
            TracerLight->SetAttenuationRadius(FMath::Lerp(1550.f, 2400.f, VlsBoostAlpha));
            TracerLight->SetIntensity(SiloLightIntensity * (0.90f + 0.20f * Flicker));
        }
        else if (bIsBallistic && ReentryPlasmaAlpha > 0.02f)
        {
            const float PlasmaIntensity = FMath::Lerp(BaseLightIntensity, 32000.f, ReentryPlasmaAlpha);
            TracerLight->SetLightColor(FMath::Lerp(FLinearColor(1.0f, 0.62f, 0.20f), FLinearColor(1.0f, 0.84f, 0.52f), ReentryPlasmaAlpha));
            TracerLight->SetAttenuationRadius(FMath::Lerp(1500.f, 1950.f, ReentryPlasmaAlpha));
            TracerLight->SetIntensity(PlasmaIntensity * (0.92f + 0.16f * Flicker));
        }
        else
        {
            TracerLight->SetIntensity(BaseLightIntensity * BoostMul * (0.88f + 0.24f * Flicker));
        }
    }
}

void AWW3ProjectileActor::Launch(
    const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact,
    EWW3OrdnanceKind InKind, bool bExplicitOrdnanceKind, AActor* InHomingTarget)
{
    const float Dur = FMath::Max(0.06f, FlightTimeSec);
    // Exact Newtonian initial velocity matching Start -> End in Dur with peak arc = ArcHeightUU
    const float GScale = (ArcHeightUU > 10.f)
        ? FMath::Clamp((8.f * ArcHeightUU) / (UWW3PhysicsSubsystem::GravityUU * Dur * Dur), 0.25f, 3.5f)
        : 0.35f;
    const float EffG = UWW3PhysicsSubsystem::GravityUU * GScale;
    const FVector Delta = End - Start;
    const FVector InitVel(
        Delta.X / Dur,
        Delta.Y / Dur,
        (Delta.Z + 0.5f * EffG * Dur * Dur) / Dur);

    LaunchBallistic(Start, End, InitVel, Dur, 0.000008f, GScale, Mesh, TracerMat, Color,
        ScaleUU, bCreatesCraterOnImpact, FWW3OnProjectileImpact(),
        InKind, bExplicitOrdnanceKind, InHomingTarget);
}

void AWW3ProjectileActor::LaunchBallistic(
    const FVector& Start, const FVector& TargetPos, const FVector& InitialVelocityUU,
    float EstFlightSec, float DragCoeff, float GravityScale,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact, FWW3OnProjectileImpact InImpactDelegate,
    EWW3OrdnanceKind InKind, bool bExplicitOrdnanceKind, AActor* InHomingTarget)
{
    LaunchStartPos  = Start;
    AimTargetPos    = TargetPos;
    Velocity        = InitialVelocityUU;
    Elapsed         = 0.f;
    ContrailTimer   = 0.f;
    CorkscrewPhase  = FMath::FRandRange(0.f, 6.283185f);
    MaxDuration     = FMath::Max(0.06f, EstFlightSec);
    DragCoefficient = FMath::Max(0.f, DragCoeff);
    GravScale       = FMath::Max(0.f, GravityScale);
    bSpawnCrater    = bCreatesCraterOnImpact;
    bOffMapStrike   = false;
    bRicocheted     = false;
    bImpactFired    = false;
    bTopAttackDiving = false;
    bVlsPlumeSpawned = false;
    bBallisticBoostArcSolved = false;
    bCruiseTerminalDive = false;
    bWhistleTriggered = false;
    bPoweredAudioTriggered = false;
    bPendingSubterraneanDetonation = false;
    SubterraneanDelayRemaining = 0.f;
    ReentryPlasmaAlpha = 0.f;
    VaporTrailTimer = 0.f;
    SiloPlumePulseTimer = 0.f;
    OnImpact        = InImpactDelegate;

    SetHomingTarget(InHomingTarget);

    // Resolve ordnance archetype (auto-infer cleanly for legacy callers that don't pass explicit kind)
    if (bExplicitOrdnanceKind)
    {
        OrdnanceKind = InKind;
    }
    else
    {
        const float LaunchSpeed = InitialVelocityUU.Size();
        const float PitchSin = (LaunchSpeed > 1.f) ? (FMath::Abs(InitialVelocityUU.Z) / LaunchSpeed) : 0.f;
        const bool bLegacyOrdnance =
            (ScaleUU >= 56.f && bCreatesCraterOnImpact) ||
            (LaunchSpeed <= 6500.f && (bCreatesCraterOnImpact || ScaleUU >= 46.f || DragCoeff >= 0.0000095f || PitchSin >= 0.28f)) ||
            (PitchSin >= 0.34f && (bCreatesCraterOnImpact || ScaleUU >= 46.f));
        const bool bLegacyTank = !bLegacyOrdnance &&
            (bCreatesCraterOnImpact || ScaleUU >= 36.f || (DragCoeff <= 0.000009f && LaunchSpeed >= 7000.f && LaunchSpeed <= 10400.f));

        if (bLegacyOrdnance)
        {
            OrdnanceKind = (ScaleUU >= 60.f) ? EWW3OrdnanceKind::CruiseMissile : EWW3OrdnanceKind::RocketUnguided;
        }
        else if (bLegacyTank)
        {
            OrdnanceKind = EWW3OrdnanceKind::TankAPFSDS;
        }
        else
        {
            OrdnanceKind = EWW3OrdnanceKind::BulletTracer;
        }
    }

    // Configure missile flight profile & booster cruise speed
    const float HorizDist = FMath::Max(100.f, static_cast<float>(FVector::Dist2D(Start, TargetPos)));
    CruiseSpeedUU = FMath::Max(2400.f, static_cast<float>(InitialVelocityUU.Size()));
    BaseBallisticSpeedUU = FMath::Clamp(static_cast<float>(InitialVelocityUU.Size()), 3400.f, 7000.f);

    if (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack)
    {
        // Javelin-style top-attack loft: launch upward at ~36 deg with booster ramp, climb to apex, then dive steeply onto tank roof!
        CruiseSpeedUU = FMath::Clamp(HorizDist / FMath::Clamp(MaxDuration, 0.55f, 2.2f), 3200.f, 5600.f);
        PeakApexZUU = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + FMath::Clamp(HorizDist * 0.32f, 580.f, 1550.f);
        const FVector Dir2D = (TargetPos - Start).GetSafeNormal2D();
        const FVector LoftDir = (Dir2D * 0.80f + FVector(0.f, 0.f, 0.60f)).GetSafeNormal();
        Velocity = LoftDir * (CruiseSpeedUU * 0.42f); // Booster accelerates to full CruiseSpeedUU over first 0.35s
        MaxDuration = FMath::Clamp((HorizDist * 1.35f) / FMath::Max(1500.f, CruiseSpeedUU) + 0.65f, 0.85f, 4.5f);
        GravScale = 0.08f;
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
    {
        // Patriot/S-400/Tor crisp vertical boost (0.20s) -> sharp high-G intercept turn!
        CruiseSpeedUU = FMath::Clamp(CruiseSpeedUU * 1.20f, 6000.f, 9200.f);
        const FVector DirectDir = (TargetPos - Start).GetSafeNormal();
        const FVector VerticalBoostDir = (FVector::UpVector * 0.94f + DirectDir * 0.34f).GetSafeNormal();
        Velocity = VerticalBoostDir * 2100.f;
        MaxDuration = FMath::Clamp(static_cast<float>(FVector::Dist(Start, TargetPos)) / FMath::Max(2500.f, CruiseSpeedUU) + 1.55f, 0.85f, 5.2f);
        GravScale = 0.03f;
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
    {
        CruiseSpeedUU = FMath::Clamp(CruiseSpeedUU, 4200.f, 6400.f);
        // Enable vertical VLS cold-launch when launched from ground/ship/uplink (NOT already high-altitude off-map!)
        if (!bExplicitVlsSetting)
        {
            bUseVlsColdLaunch = (Start.Z <= TargetPos.Z + 1200.f);
        }
        PeakApexZUU = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + FMath::Clamp(HorizDist * 0.11f, 540.f, 980.f);
        if (bUseVlsColdLaunch)
        {
            Velocity = FVector(0.f, 0.f, 950.f); // Dramatic straight-+Z silo pit vertical climb (950 -> 1350 cm/s over ColdLaunchSec)
            MaxDuration = FMath::Clamp(ColdLaunchSec + PitchOverSec + (HorizDist * 1.35f) / FMath::Max(2200.f, CruiseSpeedUU) + 1.85f, 3.0f, 20.0f);
        }
        else
        {
            const FVector Dir2D = (TargetPos - Start).GetSafeNormal2D();
            Velocity = (Dir2D * 0.94f + FVector(0.f, 0.f, 0.34f)).GetSafeNormal() * (CruiseSpeedUU * 0.65f);
            MaxDuration = FMath::Clamp((HorizDist * 1.25f) / FMath::Max(1800.f, CruiseSpeedUU) + 1.2f, 1.3f, 14.0f);
        }
        GravScale = 0.04f;
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike && bUseVlsColdLaunch)
    {
        // Silo-launched ICBM / theater ballistic missile: vertical pit ejection -> pitch-over -> 5400 UU ballistic apogee -> hypersonic reentry dive!
        PeakApexZUU = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + 5400.f;
        Velocity = FVector(0.f, 0.f, 950.f);
        GravScale = 0.04f;
        bBallisticBoostArcSolved = false;
        MaxDuration = FMath::Clamp(ColdLaunchSec + PitchOverSec + FMath::Max(2.8f, MaxDuration), 5.0f, 14.0f);
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided)
    {
        // Rocket booster ramps from 55% launch speed up to full cruise speed in first 0.35s
        Velocity = InitialVelocityUU * 0.58f;
        MaxDuration = FMath::Max(MaxDuration, (HorizDist / FMath::Max(1800.f, CruiseSpeedUU)) * 1.35f + 0.30f);
    }
    // ArtilleryShell & MortarShell keep exact Newtonian high-arc ballistic InitialVelocityUU!

    SetActorLocation(Start);
    SetupOrdnanceVisuals(Mesh, TracerMat, Color, ScaleUU);

    if (UWorld* W = GetWorld())
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            if ((OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
                && bUseVlsColdLaunch && !bVlsPlumeSpawned)
            {
                VfxDir->SpawnVlsLaunchPlume(Start);
                // Dense billowing ground-hugging silo ignition smoke collar around the open pit!
                const int32 CollarCount = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike) ? 6 : 4;
                for (int32 ci = 0; ci < CollarCount; ++ci)
                {
                    const float Ang = (2.f * PI * static_cast<float>(ci)) / static_cast<float>(CollarCount);
                    const FVector CollarPos = Start + FVector(FMath::Cos(Ang) * 145.f, FMath::Sin(Ang) * 145.f, 28.f);
                    VfxDir->SpawnSmokePuff(CollarPos, OrdnanceKind == EWW3OrdnanceKind::BallisticStrike ? 260.f : 210.f, 3.8f, FLinearColor(0.95f, 0.93f, 0.88f, 0.85f));
                }
                bVlsPlumeSpawned = true;
            }
            else if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
            {
                VfxDir->SpawnSmokePuff(Start + FVector(0.f, 0.f, 35.f), 145.f, 3.2f, FLinearColor(0.95f, 0.96f, 0.98f, 0.72f));
            }
        }
    }

    if (IsPoweredOrdnance() && OnPoweredLaunchAudio && !bPoweredAudioTriggered)
    {
        bPoweredAudioTriggered = true;
        OnPoweredLaunchAudio(this);
    }

    if (!Velocity.IsNearlyZero())
    {
        const FVector DirN = Velocity.GetSafeNormal();
        SetActorRotation((DirN.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
        UpdateExhaustVisuals(Start, DirN);
    }
}

void AWW3ProjectileActor::LaunchOffMapStrike(
    const FVector& Start, const FVector& TargetPos, float FlightTimeSec, float ApexHeightUU,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact, FWW3OnProjectileImpact InImpactDelegate,
    EWW3OrdnanceKind InKind, AActor* InHomingTarget)
{
    const EWW3OrdnanceKind StrikeKind = (InKind == EWW3OrdnanceKind::BulletTracer || InKind == EWW3OrdnanceKind::TankAPFSDS)
        ? EWW3OrdnanceKind::BallisticStrike
        : InKind;

    // Enforce towering upper-sky apogee (>= 5400 UU for silo ballistic, >= 4800 UU for off-map)
    const float EffectiveApexH = (StrikeKind == EWW3OrdnanceKind::BallisticStrike)
        ? FMath::Max(bUseVlsColdLaunch ? 5400.f : 4800.f, ApexHeightUU)
        : FMath::Max(600.f, ApexHeightUU);

    const float Dur = FMath::Clamp(FlightTimeSec, 0.45f, 8.5f);
    const float ApexZ = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + EffectiveApexH;
    const float H0 = FMath::Max(100.f, ApexZ - static_cast<float>(Start.Z));
    const float H1 = FMath::Max(100.f, ApexZ - static_cast<float>(TargetPos.Z));
    const float SqrtSum = FMath::Sqrt(2.f * H0) + FMath::Sqrt(2.f * H1);
    const float DesiredG = (SqrtSum * SqrtSum) / (Dur * Dur);
    const float GScale = FMath::Clamp(DesiredG / UWW3PhysicsSubsystem::GravityUU, 0.35f, 12.0f);
    const float EffG = UWW3PhysicsSubsystem::GravityUU * GScale;

    const FVector Delta = TargetPos - Start;
    const FVector InitVel(
        Delta.X / Dur,
        Delta.Y / Dur,
        (Delta.Z + 0.5f * EffG * Dur * Dur) / Dur);

    LaunchBallistic(Start, TargetPos, InitVel, Dur, 0.f, GScale, Mesh, TracerMat, Color,
        FMath::Max(ScaleUU, 62.f), bCreatesCraterOnImpact, InImpactDelegate,
        StrikeKind, true, InHomingTarget);
    bOffMapStrike = true;
    PeakApexZUU = (StrikeKind == EWW3OrdnanceKind::CruiseMissile)
        ? (FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + FMath::Clamp(static_cast<float>(FVector::Dist2D(Start, TargetPos)) * 0.11f, 540.f, 980.f))
        : ApexZ;

    if (StrikeKind == EWW3OrdnanceKind::BallisticStrike && bUseVlsColdLaunch)
    {
        // Silo cold-launch ballistic missile: preserve straight-+Z vertical climb & solve full 5400 UU parabolic arc post-pitchover!
        Velocity = FVector(0.f, 0.f, 950.f);
        BaseBallisticSpeedUU = FMath::Clamp(static_cast<float>(InitVel.Size()), 4200.f, 7600.f);
        GravScale = 0.04f;
        bBallisticBoostArcSolved = false;
        MaxDuration = FMath::Clamp(ColdLaunchSec + PitchOverSec + Dur, 5.2f, 14.0f);
        SetActorRotation((FVector::UpVector.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
        UpdateExhaustVisuals(Start, FVector::UpVector);
    }
    // Preserve exact parabolic off-map strike trajectory velocity for non-VLS BallisticStrike, ArtilleryShell & MortarShell
    else if (StrikeKind == EWW3OrdnanceKind::BallisticStrike
        || StrikeKind == EWW3OrdnanceKind::ArtilleryShell
        || StrikeKind == EWW3OrdnanceKind::MortarShell)
    {
        Velocity = InitVel;
        BaseBallisticSpeedUU = FMath::Clamp(static_cast<float>(InitVel.Size()), 3600.f, 7600.f);
        GravScale = GScale;
        MaxDuration = Dur;
        if (!Velocity.IsNearlyZero())
        {
            const FVector DirN = Velocity.GetSafeNormal();
            SetActorRotation((DirN.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
            UpdateExhaustVisuals(Start, DirN);
        }
    }
}

void AWW3ProjectileActor::DeflectRicochet(const FVector& HitPos, const FVector& ReflectedDirNorm)
{
    bRicocheted = true;
    bImpactFired = true; // Do not trigger damage a second time
    HomingTarget.Reset();
    const float Speed = FMath::Clamp(Velocity.Size() * 0.62f, 1800.f, 5800.f);
    Velocity = (ReflectedDirNorm.GetSafeNormal() + FVector(0.f, 0.f, 0.38f)).GetSafeNormal() * Speed;
    const FVector DirN = Velocity.GetSafeNormal();
    SetActorLocation(HitPos + DirN * 45.f);
    SetActorRotation((DirN.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
    Elapsed = 0.f;
    MaxDuration = 0.48f;
    GravScale = 1.4f;
    if (RocketExhaustComp)
    {
        RocketExhaustComp->SetVisibility(false);
    }
    if (TracerLight)
    {
        TracerLight->SetLightColor(FLinearColor(1.f, 0.94f, 0.52f));
        TracerLight->SetIntensity(16000.f);
        TracerLight->SetAttenuationRadius(750.f);
    }
}

void AWW3ProjectileActor::TriggerImpact(const FVector& HitPos, bool bHitTerrain)
{
    if (bImpactFired) return;

    // Bunker Buster (WeaponType == "bb"): bury slightly, puff concrete/dust entry, 0.35s ground tremor pause -> colossal delayed eruption!
    if (bIsBunkerBuster && !bPendingSubterraneanDetonation && !bRicocheted)
    {
        bPendingSubterraneanDetonation = true;
        SubterraneanDelayRemaining = 0.35f;
        PendingSubterraneanPos = HitPos;
        PendingSubterraneanDir = Velocity.IsNearlyZero() ? FVector(0.f, 0.f, -1.f) : Velocity.GetSafeNormal();
        bPendingSubterraneanTerrain = bHitTerrain;
        Velocity = FVector::ZeroVector;
        StopFlightLoopAudio();
        StopTrailEffects();
        if (RocketExhaustComp)
        {
            RocketExhaustComp->SetVisibility(false);
        }
        if (TracerLight)
        {
            TracerLight->SetIntensity(0.f);
        }
        SetActorLocation(HitPos + PendingSubterraneanDir * 36.f - FVector(0.f, 0.f, 24.f));
        if (UWorld* W = GetWorld())
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnBunkerEntryPuff(HitPos);
            }
        }
        return;
    }

    const FVector Dir = Velocity.IsNearlyZero() ? FVector(0.f, 0.f, -1.f) : Velocity.GetSafeNormal();
    FinalizeImpact(HitPos, Dir, bHitTerrain, false);
}

void AWW3ProjectileActor::FinalizeImpact(const FVector& HitPos, const FVector& HitDir, bool bHitTerrain, bool bFromSubterranean)
{
    if (bImpactFired) return;
    bImpactFired = true;

    StopFlightLoopAudio();
    StopTrailEffects();

    if (OnImpact.IsBound())
    {
        OnImpact.Execute(HitPos, HitDir, bHitTerrain);
    }

    // If the impact callback triggered a ricochet deflection, keep flying!
    if (bRicocheted) return;

    UWorld* W = GetWorld();

    // SAM interceptor & heavy flak autocannon crisp airburst flak detonation cloud!
    const bool bIsFlakWeapon = SourceWeaponType.ToString().Equals(TEXT("flak"), ESearchCase::IgnoreCase);
    if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided || bIsFlakWeapon)
    {
        if (W)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnAirburstFlak(HitPos);
            }
        }
    }

    // Bunker Buster colossal delayed subterranean eruption geyser!
    if (bFromSubterranean && W)
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->PlayBunkerBusterEruption(HitPos);
        }
    }

    // Supersonic Mach condensation shockwave ring + towering smoke column on CruiseMissile / BallisticStrike detonation!
    if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
    {
        if (OnShockwave.IsBound())
        {
            OnShockwave.Execute(HitPos, OrdnanceKind);
        }
        else if (W && !bFromSubterranean)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->PlayExplosion(OrdnanceKind == EWW3OrdnanceKind::BallisticStrike ? EWW3VfxExplosionSize::Massive : EWW3VfxExplosionSize::Large, HitPos, EWW3VfxSurface::Sand);
            }
            else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
            {
                VfxSys->SpawnExplosion(HitPos, OrdnanceKind == EWW3OrdnanceKind::BallisticStrike ? 2.4f : 1.85f, true);
            }
        }
        if (OnMassiveImpactAudio)
        {
            OnMassiveImpactAudio(HitPos, bIsBunkerBuster);
        }
    }

    const bool bCraterOrdnance = (OrdnanceKind != EWW3OrdnanceKind::SAMGuided)
        && (bSpawnCrater
            || OrdnanceKind == EWW3OrdnanceKind::TankAPFSDS
            || OrdnanceKind == EWW3OrdnanceKind::ArtilleryShell
            || OrdnanceKind == EWW3OrdnanceKind::MortarShell
            || OrdnanceKind == EWW3OrdnanceKind::RocketUnguided
            || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile
            || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike);
    if (bCraterOrdnance)
    {
        float CraterRad = 180.f;
        switch (OrdnanceKind)
        {
        case EWW3OrdnanceKind::BallisticStrike: CraterRad = bIsBunkerBuster ? 480.f : 380.f; break;
        case EWW3OrdnanceKind::CruiseMissile:   CraterRad = 290.f; break;
        case EWW3OrdnanceKind::ArtilleryShell:  CraterRad = 240.f; break;
        case EWW3OrdnanceKind::MortarShell:     CraterRad = 145.f; break;
        case EWW3OrdnanceKind::RocketUnguided:  CraterRad = 215.f; break;
        case EWW3OrdnanceKind::TankAPFSDS:      CraterRad = 155.f; break;
        default:                                CraterRad = 180.f; break;
        }
        if (OnGroundCrater.IsBound())
        {
            OnGroundCrater.Execute(HitPos, CraterRad);
        }
        if (bSpawnCrater && W)
        {
            if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
            {
                Terr->RegisterCrater(HitPos, FMath::Max(CraterRad, 280.f));
            }
        }
    }
    Destroy();
}

void AWW3ProjectileActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.05f);
    Elapsed += Dt;

    UWorld* W = GetWorld();

    // Deferred powered launch audio trigger in case caller bound OnPoweredLaunchAudio right after Launch()
    if (!bPoweredAudioTriggered && !bRicocheted && IsPoweredOrdnance() && OnPoweredLaunchAudio)
    {
        bPoweredAudioTriggered = true;
        OnPoweredLaunchAudio(this);
    }

    // Bunker Buster 0.35s subterranean penetration tremor pause -> colossal delayed eruption!
    if (bPendingSubterraneanDetonation)
    {
        SubterraneanDelayRemaining -= Dt;
        if (W && FMath::FRand() < 0.45f)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnDustPuff(
                    PendingSubterraneanPos + FVector(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), 14.f),
                    95.f, 0.55f, FLinearColor(0.76f, 0.72f, 0.66f, 0.65f));
            }
        }
        if (SubterraneanDelayRemaining <= 0.f)
        {
            bPendingSubterraneanDetonation = false;
            FinalizeImpact(PendingSubterraneanPos, PendingSubterraneanDir, bPendingSubterraneanTerrain, true);
        }
        return;
    }

    FVector WindVel = FVector::ZeroVector;
    if (W)
    {
        if (UWW3PhysicsSubsystem* Phys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            WindVel = Phys->WindVelocityUU;
        }
    }

    const FVector PrevPos = GetActorLocation();

    // Update dynamic homing target position & velocity estimate for PN guidance
    FVector TargetVelEst = FVector::ZeroVector;
    if (!bRicocheted && HomingTarget.IsValid())
    {
        const FVector CurTargetPos = HomingTarget->GetActorLocation() + FVector(0.f, 0.f, 55.f);
        if (bHasPrevHomingPos)
        {
            TargetVelEst = (CurTargetPos - PrevHomingTargetPos) / Dt;
            TargetVelEst = TargetVelEst.GetClampedToMaxSize(3500.f);
        }
        PrevHomingTargetPos = CurTargetPos;
        bHasPrevHomingPos = true;
        AimTargetPos = CurTargetPos;
    }

    // True Newtonian acceleration + Ordnance-specific propulsion & guidance physics
    const FVector RelAirVel = Velocity - WindVel * 0.35f;
    const float AirSpeed = RelAirVel.Size();
    FVector TotalAccel = -RelAirVel * (DragCoefficient * AirSpeed) + FVector(0.f, 0.f, -UWW3PhysicsSubsystem::GravityUU * GravScale);

    if (!bRicocheted)
    {
        const float CurSpeed = FMath::Max(100.f, static_cast<float>(Velocity.Size()));
        const FVector FwdDir = Velocity / CurSpeed;

        // 1. Rocket booster acceleration ramp (MLRS / ATGM; Cruise & SAM manage their own multi-stage profiles below)
        const bool bHasSimpleBooster = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided
            || OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack);
        if (bHasSimpleBooster)
        {
            const float RampAlpha = FMath::SmoothStep(0.f, 0.35f, Elapsed);
            const float DesiredSpeed = FMath::Lerp(CruiseSpeedUU * 0.42f, CruiseSpeedUU, RampAlpha);
            const float SpeedErr = DesiredSpeed - CurSpeed;
            TotalAccel += FwdDir * FMath::Clamp(SpeedErr * 10.f, -4000.f, 16000.f);
        }

        // 2. Javelin-style ATGMTopAttack loft -> steep roof dive + proportional navigation homing
        if (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack)
        {
            const float HorizRem = static_cast<float>(FVector::Dist2D(PrevPos, AimTargetPos));
            if (!bTopAttackDiving)
            {
                const float LaunchHoriz = static_cast<float>(FVector::Dist2D(LaunchStartPos, AimTargetPos));
                if (PrevPos.Z >= PeakApexZUU - 90.f || HorizRem <= FMath::Max(480.f, LaunchHoriz * 0.38f) || Elapsed >= MaxDuration * 0.48f)
                {
                    bTopAttackDiving = true;
                }
            }

            if (!bTopAttackDiving)
            {
                const FVector ApexTarget(
                    FMath::Lerp(static_cast<float>(PrevPos.X), static_cast<float>(AimTargetPos.X), 0.55f),
                    FMath::Lerp(static_cast<float>(PrevPos.Y), static_cast<float>(AimTargetPos.Y), 0.55f),
                    PeakApexZUU);
                const FVector WantDir = (ApexTarget - PrevPos).GetSafeNormal();
                const FVector SteerDelta = (WantDir * CurSpeed - Velocity) * 5.2f;
                TotalAccel += SteerDelta.GetClampedToMaxSize(14000.f);
            }
            else
            {
                const FVector RoofPos = AimTargetPos + FVector(0.f, 0.f, 30.f);
                const FVector R = RoofPos - PrevPos;
                const float R2 = FMath::Max(100.f, static_cast<float>(R.SizeSquared()));
                const FVector VRel = TargetVelEst - Velocity;
                const FVector Omega = FVector::CrossProduct(R, VRel) / R2;
                const FVector AccelPN = (4.2f * FVector::CrossProduct(Omega, Velocity)).GetClampedToMaxSize(22000.f);
                const FVector DirectPull = ((R.GetSafeNormal() * CurSpeed) - Velocity) * 6.5f;
                TotalAccel += (AccelPN + DirectPull * 0.55f).GetClampedToMaxSize(24000.f);
            }
        }
        // 3. SAMGuided: crisp 0.20s vertical boost -> sharp high-G PN intercept turn!
        else if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
        {
            if (Elapsed < SamVerticalBoostSec)
            {
                const float BoostT = Elapsed / FMath::Max(0.05f, SamVerticalBoostSec);
                const float WantSpeed = FMath::Lerp(2100.f, 3600.f, BoostT);
                const FVector WantVel = FVector(0.f, 0.f, WantSpeed);
                TotalAccel = (WantVel - Velocity) * 14.f;
            }
            else
            {
                const float PostT = FMath::SmoothStep(0.f, 0.45f, Elapsed - SamVerticalBoostSec);
                const float DesiredSpeed = FMath::Lerp(3600.f, CruiseSpeedUU, PostT);
                const float SpeedErr = DesiredSpeed - CurSpeed;
                TotalAccel += FwdDir * FMath::Clamp(SpeedErr * 12.f, -4000.f, 22000.f);

                const FVector R = AimTargetPos - PrevPos;
                const float R2 = FMath::Max(100.f, static_cast<float>(R.SizeSquared()));
                const FVector VRel = TargetVelEst - Velocity;
                const FVector Omega = FVector::CrossProduct(R, VRel) / R2;
                const FVector AccelPN = (5.5f * FVector::CrossProduct(Omega, Velocity)).GetClampedToMaxSize(36000.f);
                const FVector DirectPull = ((R.GetSafeNormal() * DesiredSpeed) - Velocity) * 6.2f;
                TotalAccel += (AccelPN + DirectPull * 0.50f).GetClampedToMaxSize(38000.f);
            }
        }
        // 4. CruiseMissile: Dramatic VLS Cold-Launch (+Z 1.20s, ~1350 UU climb) -> Smooth Pitch-Over (0.75s) -> Terrain-Hugging Cruise -> Pop-Up & Steep Dive!
        else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
        {
            const FVector Dir2D = (AimTargetPos - PrevPos).GetSafeNormal2D();
            if (bUseVlsColdLaunch && Elapsed < ColdLaunchSec)
            {
                // Stage 1: Straight vertical cold-launch ejection (950 -> 1350 cm/s, ~1350 UU vertical climb out of silo pit!)
                const float ColdT = Elapsed / FMath::Max(0.05f, ColdLaunchSec);
                const float VertSpeed = FMath::Lerp(950.f, 1350.f, ColdT);
                TotalAccel = (FVector(0.f, 0.f, VertSpeed) - Velocity) * 14.f;
            }
            else if (bUseVlsColdLaunch && Elapsed < ColdLaunchSec + PitchOverSec)
            {
                // Stage 2: Smooth pitch-over over 0.75s from +Z onto horizontal cruise vector & cruise altitude
                const float PitchT = FMath::SmoothStep(0.f, 1.f, (Elapsed - ColdLaunchSec) / FMath::Max(0.05f, PitchOverSec));
                const FVector SafeDir2D = Dir2D.IsNearlyZero() ? FVector::ForwardVector : Dir2D;
                const float AltErr = FMath::Clamp((PeakApexZUU - static_cast<float>(PrevPos.Z)) / 900.f, -0.35f, 0.45f);
                const FVector CruiseDir = (SafeDir2D + FVector(0.f, 0.f, AltErr)).GetSafeNormal();
                const FVector PitchDir = FMath::Lerp(FVector::UpVector, CruiseDir, static_cast<double>(PitchT)).GetSafeNormal();
                const float DesiredSpeed = FMath::Lerp(1350.f, CruiseSpeedUU, PitchT);
                TotalAccel = (PitchDir * DesiredSpeed - Velocity) * 9.5f;
            }
            else
            {
                // Stage 3 & 4: Terrain-hugging cruise -> pop-up -> steep -40..-60 deg terminal dive!
                const float HorizRem = static_cast<float>(FVector::Dist2D(PrevPos, AimTargetPos));
                if (!bCruiseTerminalDive && (HorizRem <= 760.f || (HorizRem <= 980.f && PrevPos.Z >= PeakApexZUU + 190.f)))
                {
                    bCruiseTerminalDive = true;
                }

                const float TargetSpeed = bCruiseTerminalDive ? (CruiseSpeedUU * 1.18f) : CruiseSpeedUU;
                const float SpeedErr = TargetSpeed - CurSpeed;
                TotalAccel += FwdDir * FMath::Clamp(SpeedErr * 10.f, -4000.f, 18000.f);

                FVector SteerTarget = AimTargetPos;
                if (!bCruiseTerminalDive)
                {
                    if (HorizRem > 1180.f)
                    {
                        SteerTarget = FVector(AimTargetPos.X, AimTargetPos.Y, PeakApexZUU);
                    }
                    else
                    {
                        // Pre-terminal pop-up climb (+280 UU) to set up steep -45..-58 deg terminal attack dive!
                        SteerTarget = FVector(
                            FMath::Lerp(static_cast<float>(PrevPos.X), static_cast<float>(AimTargetPos.X), 0.55f),
                            FMath::Lerp(static_cast<float>(PrevPos.Y), static_cast<float>(AimTargetPos.Y), 0.55f),
                            PeakApexZUU + 280.f);
                    }
                }
                const FVector R = SteerTarget - PrevPos;
                const float R2 = FMath::Max(100.f, static_cast<float>(R.SizeSquared()));
                const FVector VRel = TargetVelEst - Velocity;
                const FVector Omega = FVector::CrossProduct(R, VRel) / R2;
                const float PnGain = bCruiseTerminalDive ? 5.2f : 3.6f;
                const FVector AccelPN = (PnGain * FVector::CrossProduct(Omega, Velocity)).GetClampedToMaxSize(24000.f);
                const FVector DirectPull = ((R.GetSafeNormal() * TargetSpeed) - Velocity) * (bCruiseTerminalDive ? 7.5f : 4.6f);
                TotalAccel += (AccelPN + DirectPull * 0.55f).GetClampedToMaxSize(26000.f);
            }
        }
        // 5. BallisticStrike: optional dramatic vertical silo cold-launch (1.20s +Z climb -> 0.75s pitch-over -> 5400 UU apogee -> hypersonic reentry plasma dive!)
        else if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        {
            if (bUseVlsColdLaunch && Elapsed < ColdLaunchSec)
            {
                // Stage 1: Straight +Z climb out of open silo doors (950 -> 1350 cm/s, ~1350 UU vertical climb!)
                const float ColdT = Elapsed / FMath::Max(0.05f, ColdLaunchSec);
                const float VertSpeed = FMath::Lerp(950.f, 1350.f, ColdT);
                TotalAccel = (FVector(0.f, 0.f, VertSpeed) - Velocity) * 14.f;
                ReentryPlasmaAlpha = 0.f;
            }
            else if (bUseVlsColdLaunch && Elapsed < ColdLaunchSec + PitchOverSec)
            {
                // Stage 2: Smooth pitch-over from vertical into towering ballistic boost arc toward upper sky!
                const float PitchT = FMath::SmoothStep(0.f, 1.f, (Elapsed - ColdLaunchSec) / FMath::Max(0.05f, PitchOverSec));
                const FVector Dir2D = (AimTargetPos - PrevPos).GetSafeNormal2D();
                const FVector SafeDir2D = Dir2D.IsNearlyZero() ? FVector::ForwardVector : Dir2D;
                const FVector BoostDir = (SafeDir2D * 0.52f + FVector(0.f, 0.f, 0.85f)).GetSafeNormal();
                const FVector PitchDir = FMath::Lerp(FVector::UpVector, BoostDir, static_cast<double>(PitchT)).GetSafeNormal();
                const float DesiredSpeed = FMath::Lerp(1350.f, FMath::Max(BaseBallisticSpeedUU, 4400.f), PitchT);
                TotalAccel = (PitchDir * DesiredSpeed - Velocity) * 10.f;
                ReentryPlasmaAlpha = 0.f;
            }
            else
            {
                if (bUseVlsColdLaunch && !bBallisticBoostArcSolved)
                {
                    // Solve exact towering 5400 UU ballistic boost arc -> apogee -> target reentry from post-pitchover position!
                    bBallisticBoostArcSolved = true;
                    const float RemDur = FMath::Max(1.8f, MaxDuration - Elapsed);
                    const float ApexZ = FMath::Max(PeakApexZUU, static_cast<float>(PrevPos.Z) + 1600.f);
                    const float H0 = FMath::Max(150.f, ApexZ - static_cast<float>(PrevPos.Z));
                    const float H1 = FMath::Max(150.f, ApexZ - static_cast<float>(AimTargetPos.Z));
                    const float SqrtSum = FMath::Sqrt(2.f * H0) + FMath::Sqrt(2.f * H1);
                    const float DesiredG = (SqrtSum * SqrtSum) / (RemDur * RemDur);
                    GravScale = FMath::Clamp(DesiredG / UWW3PhysicsSubsystem::GravityUU, 0.45f, 12.0f);
                    const float EffG = UWW3PhysicsSubsystem::GravityUU * GravScale;
                    const FVector RemDelta = AimTargetPos - PrevPos;
                    Velocity = FVector(
                        RemDelta.X / RemDur,
                        RemDelta.Y / RemDur,
                        (RemDelta.Z + 0.5f * EffG * RemDur * RemDur) / RemDur);
                    BaseBallisticSpeedUU = FMath::Clamp(static_cast<float>(Velocity.Size()), 4200.f, 7600.f);
                    TotalAccel = FVector(0.f, 0.f, -EffG);
                }

                const float BallisticPhaseOffset = bUseVlsColdLaunch ? (ColdLaunchSec + PitchOverSec) : 0.f;
                const float BallisticSpan = FMath::Max(0.25f, MaxDuration - BallisticPhaseOffset);
                const float ArcFrac = FMath::Clamp((Elapsed - BallisticPhaseOffset) / BallisticSpan, 0.f, 1.f);

                if (Velocity.Z < 0.f || ArcFrac >= 0.55f)
                {
                    ReentryPlasmaAlpha = FMath::SmoothStep(0.55f, 0.92f, ArcFrac);
                }
                if (ArcFrac >= 0.65f && Velocity.Z < 0.f)
                {
                    const float TermT = FMath::Clamp((ArcFrac - 0.65f) / 0.35f, 0.f, 1.f);
                    const float SpeedMult = FMath::Lerp(1.0f, 1.85f, TermT * TermT);
                    const float DesiredSpeed = FMath::Max(BaseBallisticSpeedUU, 4200.f) * SpeedMult;
                    const FVector ToTarget = (AimTargetPos - PrevPos).GetSafeNormal();
                    const FVector WantVel = ToTarget * DesiredSpeed;
                    TotalAccel = (WantVel - Velocity) * 8.5f;
                }
            }
        }
        // 6. RocketUnguided: aerodynamic corkscrew weave (MLRS / Grad / HIMARS / RPG — NEVER applied to Artillery/Mortar!)
        else if (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided)
        {
            CorkscrewPhase += Dt * 19.5f;
            FVector RightAxis = FVector::CrossProduct(FwdDir, FVector::UpVector).GetSafeNormal();
            if (RightAxis.IsNearlyZero()) RightAxis = FVector::RightVector;
            const FVector UpAxis = FVector::CrossProduct(RightAxis, FwdDir).GetSafeNormal();
            const float WeaveFade = FMath::Clamp(1.f - (Elapsed / FMath::Max(0.25f, MaxDuration)) * 0.65f, 0.25f, 1.f);
            const float WeaveAmp = 760.f * WeaveFade;
            TotalAccel += (RightAxis * FMath::Cos(CorkscrewPhase) + UpAxis * FMath::Sin(CorkscrewPhase)) * WeaveAmp;
        }
        // 7. ArtilleryShell & MortarShell: pure clean high-arc Newtonian ballistic trajectory (zero weave, zero rocket motor!)
    }

    Velocity += TotalAccel * Dt;
    const FVector NextPos = PrevPos + Velocity * Dt;

    if (!Velocity.IsNearlyZero())
    {
        const FVector DirN = Velocity.GetSafeNormal();
        SetActorRotation((DirN.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
        UpdateExhaustVisuals(NextPos, DirN);
    }

    // Incoming whistle audio trigger once at <= 0.85s before impact for Artillery, Mortar, Cruise & Ballistic!
    if (!bWhistleTriggered && !bRicocheted && Elapsed > 0.15f && OnIncomingWhistleAudio)
    {
        const bool bWhistleOrdnance = IsArtilleryOrdnance()
            || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile
            || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike;
        if (bWhistleOrdnance)
        {
            const float DistToTarget = static_cast<float>(FVector::Dist(NextPos, AimTargetPos));
            const FVector ToTargetDir = (AimTargetPos - NextPos).GetSafeNormal();
            const float ClosingSpeed = FMath::Max(600.f, static_cast<float>(FVector::DotProduct(Velocity, ToTargetDir)));
            const float RemainingFlightSec = FMath::Min(MaxDuration - Elapsed, DistToTarget / ClosingSpeed);
            const bool bDescendingOrTerminal = (Velocity.Z < 0.f) || (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile && bCruiseTerminalDive);
            if (RemainingFlightSec <= 0.85f && (bDescendingOrTerminal || RemainingFlightSec <= 0.65f))
            {
                bWhistleTriggered = true;
                float PitchScale = 1.0f;
                switch (OrdnanceKind)
                {
                case EWW3OrdnanceKind::MortarShell:     PitchScale = 1.22f; break;
                case EWW3OrdnanceKind::ArtilleryShell:  PitchScale = 1.00f; break;
                case EWW3OrdnanceKind::CruiseMissile:   PitchScale = 0.85f; break;
                case EWW3OrdnanceKind::BallisticStrike: PitchScale = 0.68f; break;
                default: break;
                }
                OnIncomingWhistleAudio(AimTargetPos, PitchScale);
            }
        }
    }

    // Subtle translucent white aerodynamic vapor trail for unpowered ArtilleryShell & MortarShell (NOT rocket flame/smoke!)
    if (!bRicocheted && IsArtilleryOrdnance() && W)
    {
        VaporTrailTimer += Dt;
        constexpr float VaporStep = 0.030f;
        if (VaporTrailTimer >= VaporStep)
        {
            VaporTrailTimer -= VaporStep;
            if (TryConsumeContrailFrameBudget())
            {
                if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
                {
                    const FVector DirN = Velocity.IsNearlyZero() ? FVector::ForwardVector : Velocity.GetSafeNormal();
                    const FVector TailPos = NextPos - DirN * (VisualLengthUU * 0.55f);
                    const float VaporSize = (OrdnanceKind == EWW3OrdnanceKind::ArtilleryShell) ? 24.f : 16.f;
                    VfxDir->SpawnAerodynamicVaporPuff(TailPos, VaporSize, 0.72f);
                }
            }
        }
    }

    // Fallback contrail puffs ONLY when WW3VfxDirector::AttachMissilePlume is not active (prevents duplicate floating cotton blobs!)
    if (!bRicocheted && IsPoweredOrdnance() && TrailVfxHandle <= 0)
    {
        const float ContrailStep = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided) ? 0.036f : 0.045f;
        ContrailTimer += Dt;
        if (ContrailTimer >= ContrailStep)
        {
            ContrailTimer -= ContrailStep;
            if (TryConsumeContrailFrameBudget())
            {
                const FVector DirN = Velocity.IsNearlyZero() ? FVector::ForwardVector : Velocity.GetSafeNormal();
                const FVector TailPos = NextPos - DirN * (VisualLengthUU * 0.54f);
                const bool bHeavyStrategic = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile);
                const float PuffSize = bHeavyStrategic ? 145.f : 96.f;
                const float PuffLife = bHeavyStrategic ? 1.50f : 1.15f;
                if (OnContrailPuff.IsBound())
                {
                    OnContrailPuff.Execute(TailPos, PuffSize, PuffLife);
                }
                else if (W)
                {
                    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
                    {
                        VfxDir->SpawnSmokePuff(TailPos, PuffSize, PuffLife, FLinearColor(0.94f, 0.95f, 0.97f, 0.80f));
                    }
                    else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
                    {
                        VfxSys->SpawnVehicleDust(TailPos, bHeavyStrategic ? 0.65f : 0.42f);
                    }
                }
            }
        }
    }

    // Dense billowing silo ignition smoke column during the 1.20s vertical cold-launch climb (Cruise & Ballistic!)
    if (!bRicocheted && bUseVlsColdLaunch && Elapsed < ColdLaunchSec + 0.15f
        && (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike) && W)
    {
        SiloPlumePulseTimer += Dt;
        if (SiloPlumePulseTimer >= 0.085f)
        {
            SiloPlumePulseTimer -= 0.085f;
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                const bool bIsHeavyICBM = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike);
                const FVector TailPos = NextPos - FVector(0.f, 0.f, VisualLengthUU * 0.60f);
                VfxDir->SpawnSmokePuff(TailPos, bIsHeavyICBM ? 220.f : 170.f, 3.2f, FLinearColor(0.96f, 0.94f, 0.90f, 0.86f));
                // Pit mouth steam & exhaust boil
                const FVector PitPuff = LaunchStartPos + FVector(FMath::FRandRange(-130.f, 130.f), FMath::FRandRange(-130.f, 130.f), FMath::FRandRange(20.f, 95.f));
                VfxDir->SpawnSmokePuff(PitPuff, bIsHeavyICBM ? 250.f : 195.f, 3.6f, FLinearColor(0.93f, 0.90f, 0.85f, 0.78f));
            }
        }
    }

    // Real terrain/bridge swept collision check (skip during VLS cold-launch/pitch-over & SAM vertical boost!)
    const bool bInVlsLaunch = ((OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        && bUseVlsColdLaunch && Elapsed < ColdLaunchSec + PitchOverSec);
    const bool bInSamBoost = (OrdnanceKind == EWW3OrdnanceKind::SAMGuided && Elapsed < SamVerticalBoostSec);
    const bool bSkipEarlyGround = bInVlsLaunch || bInSamBoost || bOffMapStrike
        || (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack && !bTopAttackDiving)
        || (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile && !bCruiseTerminalDive && FVector::Dist2D(NextPos, AimTargetPos) > 900.f);
    const bool bAllowTerrainTrace = !bInVlsLaunch && !bInSamBoost
        && (!bSkipEarlyGround || (Elapsed > MaxDuration * 0.45f && Velocity.Z < 0.f));
    if (!bRicocheted && bAllowTerrainTrace && Elapsed > 0.04f && W)
    {
        FHitResult Hit;
        FCollisionQueryParams QP(SCENE_QUERY_STAT(WW3BallisticTrace), false);
        QP.AddIgnoredActor(this);
        if (W->LineTraceSingleByObjectType(Hit, PrevPos, NextPos, FCollisionObjectQueryParams(ECC_WorldStatic), QP))
        {
            SetActorLocation(Hit.ImpactPoint);
            TriggerImpact(Hit.ImpactPoint, true);
            return;
        }
    }

    SetActorLocation(NextPos);

    if (bRicocheted)
    {
        if (Elapsed >= MaxDuration) Destroy();
        return;
    }

    // Arrive at target zone
    const float ArriveRadiusUU = (bOffMapStrike || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        ? 195.f
        : (OrdnanceKind == EWW3OrdnanceKind::SAMGuided ? 175.f : 140.f);
    if (Elapsed >= MaxDuration || FVector::DistSquared(NextPos, AimTargetPos) <= FMath::Square(ArriveRadiusUU))
    {
        TriggerImpact(AimTargetPos, false);
    }
}
