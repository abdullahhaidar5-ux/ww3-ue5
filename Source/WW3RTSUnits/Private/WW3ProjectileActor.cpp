#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3VFXSubsystem.h"
#include "WW3VfxDirector.h"
#include "NiagaraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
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
        LegacyFallback = 3,
        ExhaustCone = 4,
        Count = 5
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

    UStaticMesh* ResolveMissileMeshForKind(EWW3OrdnanceKind Kind, FQuat& OutAlignQuat, float& OutMaxAxisUU)
    {
        EMissileSlot PrimarySlot = EMissileSlot::ATGM;
        if (Kind == EWW3OrdnanceKind::BallisticStrike)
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
    if (bIsOffMapStrike || W == TEXT("bb") || W == TEXT("super") || W == TEXT("ballistic") || W == TEXT("icbm"))
    {
        return EWW3OrdnanceKind::BallisticStrike;
    }
    if (bAntiAir || W == TEXT("sam") || W == TEXT("aa"))
    {
        return EWW3OrdnanceKind::SAMGuided;
    }
    if (W == TEXT("cruise") || W == TEXT("missile") || W == TEXT("tomahawk") || W == TEXT("kalibr"))
    {
        return EWW3OrdnanceKind::CruiseMissile;
    }
    if (W == TEXT("at") || W == TEXT("atgm") || W == TEXT("javelin") || W == TEXT("tow") || W == TEXT("kornet"))
    {
        return EWW3OrdnanceKind::ATGMTopAttack;
    }
    if (W == TEXT("rocket") || W == TEXT("mlrs") || W == TEXT("rpg") || W == TEXT("arty") || W == TEXT("mortar") || W == TEXT("boom"))
    {
        return EWW3OrdnanceKind::RocketUnguided;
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

    const bool bIsMissile = IsPoweredOrdnance();
    const bool bIsTankDart = (OrdnanceKind == EWW3OrdnanceKind::TankAPFSDS);

    ActiveMeshAlignQuat = FQuat::Identity;
    float MissileMaxAxis = 100.f;
    UStaticMesh* MissileMesh = bIsMissile ? ResolveMissileMeshForKind(OrdnanceKind, ActiveMeshAlignQuat, MissileMaxAxis) : nullptr;

    if (MissileMesh)
    {
        ShellMesh->SetStaticMesh(MissileMesh);
        ShellMesh->SetVisibility(true);
        // Realistic modern military ordnance proportions (NEVER giant cartoon bombs or clown rockets!):
        // Cruise / Ballistic: strictly <= 180 cm, ATGM/SAM: <= 110 cm, ArtilleryShell / RocketUnguided / bomb: strictly <= 60 cm
        if (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 2.2f, 120.f, 180.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 2.0f, 110.f, 180.f);
        }
        else if (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack || OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
        {
            VisualLengthUU = FMath::Clamp(ScaleUU * 1.5f, 75.f, 110.f);
        }
        else
        {
            // ArtilleryShell / RocketUnguided / mortar / RPG / bomb (strictly <= 60 cm!)
            VisualLengthUU = FMath::Clamp(ScaleUU * 0.85f, 38.f, 60.f);
        }
        const float UniformS = FMath::Clamp(VisualLengthUU / FMath::Max(1.f, MissileMaxAxis), 0.05f, 12.f);
        ShellMesh->SetWorldScale3D(FVector(UniformS));

        // Override any bright red-and-white clown stripe material slots with matte dark olive steel
        if (UMaterialInterface* BodyBaseMat = GetCachedOrdnanceBodyMaterial())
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
                        ExhaustMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsMLRSRocket ? 14.5f : 13.0f);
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
            RocketExhaustComp->SetVisibility(false);
        }
    }

    // Persistent white smoke + motor glow missile plume via WW3VfxDirector (fallback: legacy Niagara ribbon)
    if (bIsMissile)
    {
        if (UWorld* W = GetWorld())
        {
            const float TrailScale = FMath::Clamp(VisualLengthUU / 180.f, 0.85f, 2.4f);
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                TrailVfxHandle = VfxDir->AttachMissilePlume(ShellMesh, TrailScale);
            }
            else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
            {
                TrailNiagaraComp = VfxSys->AttachRocketTrail(ShellMesh, TrailScale);
            }
        }
    }

    // Bright glowing orange exhaust light for missiles & crisp gold flash for TankAPFSDS
    if (TracerLight)
    {
        if (bIsMissile)
        {
            const bool bHeavyStrategic = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile);
            const bool bIsMLRSRocket = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided);
            BaseLightIntensity = bHeavyStrategic ? 16500.f : (bIsMLRSRocket ? 11600.f : 9800.f);
            TracerLight->SetLightColor(bIsMLRSRocket ? FLinearColor(1.0f, 0.60f, 0.16f) : FLinearColor(1.0f, 0.52f, 0.12f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(bHeavyStrategic ? 1050.f : (bIsMLRSRocket ? 760.f : 680.f));
        }
        else if (bIsTankDart)
        {
            BaseLightIntensity = 8600.f;
            TracerLight->SetLightColor(FLinearColor(1.0f, 0.86f, 0.38f));
            TracerLight->SetIntensity(BaseLightIntensity);
            TracerLight->SetAttenuationRadius(640.f);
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

void AWW3ProjectileActor::UpdateExhaustVisuals(const FVector& Pos, const FVector& DirNorm)
{
    if (!RocketExhaustComp || !RocketExhaustComp->IsVisible() || DirNorm.IsNearlyZero())
    {
        return;
    }

    const float BoostMul = (Elapsed < 0.35f) ? FMath::Lerp(1.45f, 1.0f, Elapsed / 0.35f) : 1.0f;
    const bool bIsMLRSRocket = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided);
    const float Flicker = bIsMLRSRocket
        ? (0.78f + 0.38f * FMath::Abs(FMath::Sin(Elapsed * 76.f + CorkscrewPhase)))
        : (0.84f + 0.32f * FMath::Abs(FMath::Sin(Elapsed * 68.f + CorkscrewPhase)));
    const bool bHeavy = (OrdnanceKind == EWW3OrdnanceKind::BallisticStrike || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile);

    const float FlameLenUU = VisualLengthUU * (bHeavy ? 0.82f : (bIsMLRSRocket ? 0.76f : 0.68f)) * BoostMul * Flicker;
    const float FlameRadUU = VisualLengthUU * (bHeavy ? 0.165f : (bIsMLRSRocket ? 0.155f : 0.140f)) * (0.90f + 0.16f * Flicker);

    const FVector TailPos = Pos - DirNorm * (VisualLengthUU * 0.46f + FlameLenUU * 0.42f);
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

    if (TracerLight && BaseLightIntensity > 0.f)
    {
        TracerLight->SetIntensity(BaseLightIntensity * BoostMul * (0.88f + 0.24f * Flicker));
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
        CruiseSpeedUU = FMath::Clamp(CruiseSpeedUU * 1.15f, 5400.f, 8800.f);
        const FVector DirectDir = (TargetPos - Start).GetSafeNormal();
        Velocity = DirectDir * (CruiseSpeedUU * 0.42f);
        MaxDuration = FMath::Clamp(static_cast<float>(FVector::Dist(Start, TargetPos)) / FMath::Max(2500.f, CruiseSpeedUU) + 1.2f, 0.65f, 4.5f);
        GravScale = 0.04f;
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
    {
        CruiseSpeedUU = FMath::Clamp(CruiseSpeedUU, 3600.f, 6200.f);
        PeakApexZUU = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + FMath::Clamp(HorizDist * 0.18f, 650.f, 1350.f);
        const FVector Dir2D = (TargetPos - Start).GetSafeNormal2D();
        Velocity = (Dir2D * 0.90f + FVector(0.f, 0.f, 0.43f)).GetSafeNormal() * (CruiseSpeedUU * 0.45f);
        MaxDuration = FMath::Clamp((HorizDist * 1.25f) / FMath::Max(1800.f, CruiseSpeedUU) + 1.0f, 1.1f, 6.0f);
        GravScale = 0.05f;
    }
    else if (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided)
    {
        // Rocket booster ramps from 55% launch speed up to full cruise speed in first 0.35s
        Velocity = InitialVelocityUU * 0.58f;
        MaxDuration = FMath::Max(MaxDuration, (HorizDist / FMath::Max(1800.f, CruiseSpeedUU)) * 1.35f + 0.30f);
    }

    SetActorLocation(Start);
    SetupOrdnanceVisuals(Mesh, TracerMat, Color, ScaleUU);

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
    const float Dur = FMath::Clamp(FlightTimeSec, 0.45f, 6.0f);
    const float ApexZ = FMath::Max(static_cast<float>(Start.Z), static_cast<float>(TargetPos.Z)) + FMath::Max(600.f, ApexHeightUU);
    const float H0 = FMath::Max(100.f, ApexZ - static_cast<float>(Start.Z));
    const float H1 = FMath::Max(100.f, ApexZ - static_cast<float>(TargetPos.Z));
    const float SqrtSum = FMath::Sqrt(2.f * H0) + FMath::Sqrt(2.f * H1);
    const float DesiredG = (SqrtSum * SqrtSum) / (Dur * Dur);
    const float GScale = FMath::Clamp(DesiredG / UWW3PhysicsSubsystem::GravityUU, 0.35f, 8.0f);
    const float EffG = UWW3PhysicsSubsystem::GravityUU * GScale;

    const FVector Delta = TargetPos - Start;
    const FVector InitVel(
        Delta.X / Dur,
        Delta.Y / Dur,
        (Delta.Z + 0.5f * EffG * Dur * Dur) / Dur);

    const EWW3OrdnanceKind StrikeKind = (InKind == EWW3OrdnanceKind::BulletTracer || InKind == EWW3OrdnanceKind::TankAPFSDS)
        ? EWW3OrdnanceKind::BallisticStrike
        : InKind;

    LaunchBallistic(Start, TargetPos, InitVel, Dur, 0.f, GScale, Mesh, TracerMat, Color,
        FMath::Max(ScaleUU, 62.f), bCreatesCraterOnImpact, InImpactDelegate,
        StrikeKind, true, InHomingTarget);
    bOffMapStrike = true;
    PeakApexZUU = ApexZ;

    // Preserve exact parabolic off-map strike trajectory velocity for BallisticStrike
    if (StrikeKind == EWW3OrdnanceKind::BallisticStrike)
    {
        Velocity = InitVel;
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
    bImpactFired = true;

    const FVector Dir = Velocity.GetSafeNormal();
    if (OnImpact.IsBound())
    {
        OnImpact.Execute(HitPos, Dir, bHitTerrain);
    }

    // If the impact callback triggered a ricochet deflection, keep flying!
    if (bRicocheted) return;

    // Supersonic Mach condensation shockwave ring + towering black smoke column on CruiseMissile / BallisticStrike detonation!
    if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike)
    {
        if (OnShockwave.IsBound())
        {
            OnShockwave.Execute(HitPos, OrdnanceKind);
        }
        else if (UWorld* W = GetWorld())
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
    }

    const bool bCraterOrdnance = bSpawnCrater
        || OrdnanceKind == EWW3OrdnanceKind::TankAPFSDS
        || OrdnanceKind == EWW3OrdnanceKind::RocketUnguided
        || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile
        || OrdnanceKind == EWW3OrdnanceKind::BallisticStrike;
    if (bCraterOrdnance)
    {
        float CraterRad = 180.f;
        switch (OrdnanceKind)
        {
        case EWW3OrdnanceKind::BallisticStrike: CraterRad = 360.f; break;
        case EWW3OrdnanceKind::CruiseMissile:   CraterRad = 280.f; break;
        case EWW3OrdnanceKind::RocketUnguided:  CraterRad = 215.f; break;
        case EWW3OrdnanceKind::TankAPFSDS:      CraterRad = 155.f; break;
        default:                                CraterRad = 180.f; break;
        }
        if (OnGroundCrater.IsBound())
        {
            OnGroundCrater.Execute(HitPos, CraterRad);
        }
        if (bSpawnCrater)
        {
            if (UWorld* W = GetWorld())
            {
                if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
                {
                    Terr->RegisterCrater(HitPos, FMath::Max(CraterRad, 280.f));
                }
            }
        }
    }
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
    Destroy();
}

void AWW3ProjectileActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Dt = FMath::Clamp(DeltaSeconds, 0.001f, 0.05f);
    Elapsed += Dt;

    UWorld* W = GetWorld();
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

        // 1. Rocket booster acceleration ramp (first 0.35s smoothly accelerates from launch to supersonic cruise!)
        const bool bHasBooster = (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided
            || OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack
            || OrdnanceKind == EWW3OrdnanceKind::SAMGuided
            || OrdnanceKind == EWW3OrdnanceKind::CruiseMissile);
        if (bHasBooster)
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
                // Climb cleanly toward lofted midpoint apex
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
                // Steep roof-attack terminal proportional navigation dive onto target roof!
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
        // 3. SAMGuided proportional-navigation high-G intercept homing!
        else if (OrdnanceKind == EWW3OrdnanceKind::SAMGuided)
        {
            const FVector R = AimTargetPos - PrevPos;
            const float R2 = FMath::Max(100.f, static_cast<float>(R.SizeSquared()));
            const FVector VRel = TargetVelEst - Velocity;
            const FVector Omega = FVector::CrossProduct(R, VRel) / R2;
            const FVector AccelPN = (5.0f * FVector::CrossProduct(Omega, Velocity)).GetClampedToMaxSize(28000.f);
            const FVector DirectPull = ((R.GetSafeNormal() * CurSpeed) - Velocity) * 4.8f;
            TotalAccel += (AccelPN + DirectPull * 0.45f).GetClampedToMaxSize(30000.f);
        }
        // 4. CruiseMissile terrain-hugging cruise + PN terminal dive
        else if (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile)
        {
            const float HorizRem = FVector::Dist2D(PrevPos, AimTargetPos);
            const FVector SteerTarget = (HorizRem > 1350.f)
                ? FVector(AimTargetPos.X, AimTargetPos.Y, PeakApexZUU)
                : AimTargetPos;
            const FVector R = SteerTarget - PrevPos;
            const float R2 = FMath::Max(100.f, static_cast<float>(R.SizeSquared()));
            const FVector VRel = TargetVelEst - Velocity;
            const FVector Omega = FVector::CrossProduct(R, VRel) / R2;
            const FVector AccelPN = (3.5f * FVector::CrossProduct(Omega, Velocity)).GetClampedToMaxSize(18000.f);
            const FVector DirectPull = ((R.GetSafeNormal() * CurSpeed) - Velocity) * 4.2f;
            TotalAccel += (AccelPN + DirectPull * 0.50f).GetClampedToMaxSize(20000.f);
        }
        // 5. RocketUnguided subtle aerodynamic corkscrew weave (MLRS / RPG)
        else if (OrdnanceKind == EWW3OrdnanceKind::RocketUnguided)
        {
            CorkscrewPhase += Dt * 19.5f;
            FVector RightAxis = FVector::CrossProduct(FwdDir, FVector::UpVector).GetSafeNormal();
            if (RightAxis.IsNearlyZero()) RightAxis = FVector::RightVector;
            const FVector UpAxis = FVector::CrossProduct(RightAxis, FwdDir).GetSafeNormal();
            const float WeaveFade = FMath::Clamp(1.f - (Elapsed / FMath::Max(0.25f, MaxDuration)) * 0.65f, 0.25f, 1.f);
            const float WeaveAmp = 720.f * WeaveFade;
            TotalAccel += (RightAxis * FMath::Cos(CorkscrewPhase) + UpAxis * FMath::Sin(CorkscrewPhase)) * WeaveAmp;
        }
    }

    Velocity += TotalAccel * Dt;
    const FVector NextPos = PrevPos + Velocity * Dt;

    if (!Velocity.IsNearlyZero())
    {
        const FVector DirN = Velocity.GetSafeNormal();
        SetActorRotation((DirN.ToOrientationQuat() * ActiveMeshAlignQuat).Rotator());
        UpdateExhaustVisuals(NextPos, DirN);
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

    // Real terrain/bridge swept collision check (prevents shells passing through hills or buildings!)
    const bool bSkipEarlyGround = bOffMapStrike || (OrdnanceKind == EWW3OrdnanceKind::ATGMTopAttack && !bTopAttackDiving) || (OrdnanceKind == EWW3OrdnanceKind::CruiseMissile && FVector::Dist2D(NextPos, AimTargetPos) > 900.f);
    const bool bAllowTerrainTrace = !bSkipEarlyGround || (Elapsed > MaxDuration * 0.45f && Velocity.Z < 0.f);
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
        ? 190.f
        : (OrdnanceKind == EWW3OrdnanceKind::SAMGuided ? 170.f : 140.f);
    if (Elapsed >= MaxDuration || FVector::DistSquared(NextPos, AimTargetPos) <= FMath::Square(ArriveRadiusUU))
    {
        TriggerImpact(AimTargetPos, false);
    }
}
