#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3VFXSubsystem.h"
#include "NiagaraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
    // Cached static ordnance mesh (zero per-shot LoadObject calls!)
    TWeakObjectPtr<UStaticMesh> GCachedMissileMesh;
    bool GAttemptedMissileLoad = false;
    FQuat GCachedMissileAlignQuat = FQuat::Identity;
    float GCachedMissileMaxAxisUU = 100.f;

    UStaticMesh* GetCachedMissileMesh(FQuat& OutAlignQuat, float& OutMaxAxisUU)
    {
        if (!GCachedMissileMesh.IsValid() && !GAttemptedMissileLoad)
        {
            GAttemptedMissileLoad = true;
            UStaticMesh* Loaded = LoadObject<UStaticMesh>(
                nullptr,
                TEXT("/Game/Assets/BakedModels/missile/missile/StaticMeshes/missile.missile"),
                nullptr,
                LOAD_NoWarn | LOAD_Quiet);
            if (Loaded)
            {
                GCachedMissileMesh = Loaded;
                const FVector Sz = Loaded->GetBounds().GetBox().GetSize();
                const float SX = FMath::Max<float>(static_cast<float>(Sz.X), 1.f);
                const float SY = FMath::Max<float>(static_cast<float>(Sz.Y), 1.f);
                const float SZ = FMath::Max<float>(static_cast<float>(Sz.Z), 1.f);
                GCachedMissileMaxAxisUU = FMath::Max3(SX, SY, SZ);
                // Orient longest missile axis along +X forward flight direction
                if (SY >= SX && SY >= SZ)
                {
                    GCachedMissileAlignQuat = FRotator(0.f, -90.f, 0.f).Quaternion();
                }
                else if (SZ > SX && SZ > SY)
                {
                    GCachedMissileAlignQuat = FRotator(-90.f, 0.f, 0.f).Quaternion();
                }
                else
                {
                    GCachedMissileAlignQuat = FQuat::Identity;
                }
            }
        }
        OutAlignQuat = GCachedMissileAlignQuat;
        OutMaxAxisUU = GCachedMissileMaxAxisUU;
        return GCachedMissileMesh.Get();
    }

    FRotator ComputeProjectileRotation(const FVector& Vel, const UStaticMeshComponent* ShellComp)
    {
        const FQuat VelQ = Vel.ToOrientationQuat();
        if (ShellComp && GCachedMissileMesh.IsValid() && ShellComp->GetStaticMesh() == GCachedMissileMesh.Get())
        {
            return (VelQ * GCachedMissileAlignQuat).Rotator();
        }
        return VelQ.Rotator();
    }
}

AWW3ProjectileActor::AWW3ProjectileActor()
{
    PrimaryActorTick.bCanEverTick = true;

    ShellMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShellMesh"));
    SetRootComponent(ShellMesh);
    ShellMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ShellMesh->SetCastShadow(false);

    TracerLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("TracerLight"));
    TracerLight->SetupAttachment(ShellMesh);
    TracerLight->SetIntensity(0.f);
    TracerLight->SetAttenuationRadius(450.f);
    TracerLight->SetCastShadows(false);
}

void AWW3ProjectileActor::Launch(
    const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact)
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

    LaunchBallistic(Start, End, InitVel, Dur, 0.000008f, GScale, Mesh, TracerMat, Color, ScaleUU, bCreatesCraterOnImpact, FWW3OnProjectileImpact());
}

void AWW3ProjectileActor::LaunchBallistic(
    const FVector& Start, const FVector& TargetPos, const FVector& InitialVelocityUU,
    float EstFlightSec, float DragCoeff, float GravityScale,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact, FWW3OnProjectileImpact InImpactDelegate)
{
    AimTargetPos    = TargetPos;
    Velocity        = InitialVelocityUU;
    Elapsed         = 0.f;
    MaxDuration     = FMath::Max(0.06f, EstFlightSec);
    DragCoefficient = FMath::Max(0.f, DragCoeff);
    GravScale       = FMath::Max(0.f, GravityScale);
    bSpawnCrater    = bCreatesCraterOnImpact;
    bOffMapStrike   = false;
    bRicocheted     = false;
    bImpactFired    = false;
    OnImpact        = InImpactDelegate;

    SetActorLocation(Start);

    // Distinguish 3 visual ballistic archetypes:
    //  1) Rockets / ATGM / Missiles / High-Arc Artillery & Superweapons -> real BakedModels/missile mesh + Niagara smoke trail
    //  2) Tank APFSDS / Direct Heavy Cannon Shells -> sleek subtle tungsten dart (0.35x width, warm amber-gold)
    //  3) Rifle / MG / Autocannon Tracers -> razor-thin realistic military tracer (0.35x width, warm amber-gold)
    const float LaunchSpeed = InitialVelocityUU.Size();
    const float PitchSin = (LaunchSpeed > 1.f) ? (FMath::Abs(InitialVelocityUU.Z) / LaunchSpeed) : 0.f;
    const bool bIsOrdnance =
        (ScaleUU >= 56.f && bCreatesCraterOnImpact) ||
        (LaunchSpeed <= 6500.f && (bCreatesCraterOnImpact || ScaleUU >= 46.f || DragCoeff >= 0.0000095f || PitchSin >= 0.28f)) ||
        (PitchSin >= 0.34f && (bCreatesCraterOnImpact || ScaleUU >= 46.f));
    const bool bIsTankCannon = !bIsOrdnance &&
        (bCreatesCraterOnImpact || ScaleUU >= 36.f || (DragCoeff <= 0.000009f && LaunchSpeed >= 7000.f && LaunchSpeed <= 10400.f));

    if (TrailNiagaraComp)
    {
        TrailNiagaraComp->Deactivate();
        TrailNiagaraComp = nullptr;
    }

    FQuat MissileAlignQuat = FQuat::Identity;
    float MissileMaxAxis = 100.f;
    UStaticMesh* MissileMesh = bIsOrdnance ? GetCachedMissileMesh(MissileAlignQuat, MissileMaxAxis) : nullptr;

    if (MissileMesh)
    {
        ShellMesh->SetStaticMesh(MissileMesh);
        const float TargetLenUU = bCreatesCraterOnImpact
            ? FMath::Clamp(ScaleUU * 3.8f, 175.f, 290.f)
            : FMath::Clamp(ScaleUU * 4.2f, 130.f, 210.f);
        const float UniformS = FMath::Clamp(TargetLenUU / FMath::Max(1.f, MissileMaxAxis), 0.15f, 35.f);
        ShellMesh->SetWorldScale3D(FVector(UniformS));
    }
    else
    {
        if (Mesh) ShellMesh->SetStaticMesh(Mesh);

        const float Len = bIsTankCannon
            ? FMath::Clamp(ScaleUU / 32.f, 0.75f, 1.65f)
            : FMath::Clamp(ScaleUU / 32.f, 0.35f, 1.50f);
        const float LenMult = bIsTankCannon ? 5.2f : 4.6f;
        const float ThickMult = (bIsTankCannon ? 0.10f : 0.065f) * 0.35f;
        ShellMesh->SetWorldScale3D(FVector(Len * LenMult, Len * ThickMult, Len * ThickMult));

        if (TracerMat)
        {
            if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(TracerMat, this))
            {
                const FLinearColor TracerCol = bIsTankCannon
                    ? FLinearColor(1.0f, 0.78f, 0.34f, 1.0f)
                    : FLinearColor(0.98f, 0.66f, 0.20f, 1.0f);
                MID->SetVectorParameterValue(TEXT("Color"), TracerCol);
                MID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsTankCannon ? 4.2f : 3.2f);
                ShellMesh->SetMaterial(0, MID);
            }
        }
    }

    if (bIsOrdnance)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
            {
                const float TrailScale = FMath::Clamp(ScaleUU / 48.f, 0.75f, 2.5f);
                TrailNiagaraComp = VfxSys->AttachRocketTrail(ShellMesh, TrailScale);
            }
        }
    }

    if (!Velocity.IsNearlyZero())
    {
        SetActorRotation(ComputeProjectileRotation(Velocity, ShellMesh));
    }

    if (TracerLight && (bIsOrdnance || bIsTankCannon))
    {
        const FLinearColor LightCol = bIsTankCannon ? FLinearColor(1.0f, 0.85f, 0.42f) : Color;
        TracerLight->SetLightColor(LightCol);
        TracerLight->SetIntensity(bIsOrdnance ? (bCreatesCraterOnImpact ? 11000.f : 4200.f) : 7200.f);
        TracerLight->SetAttenuationRadius(bIsOrdnance ? (bCreatesCraterOnImpact ? 820.f : 460.f) : 620.f);
    }
}

void AWW3ProjectileActor::LaunchOffMapStrike(
    const FVector& Start, const FVector& TargetPos, float FlightTimeSec, float ApexHeightUU,
    UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color,
    float ScaleUU, bool bCreatesCraterOnImpact, FWW3OnProjectileImpact InImpactDelegate)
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

    LaunchBallistic(Start, TargetPos, InitVel, Dur, 0.f, GScale, Mesh, TracerMat, Color,
        FMath::Max(ScaleUU, 58.f), bCreatesCraterOnImpact, InImpactDelegate);
    bOffMapStrike = true;

    if (!TrailNiagaraComp)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
            {
                const float TrailScale = FMath::Clamp(FMath::Max(ScaleUU, 58.f) / 48.f, 1.0f, 2.5f);
                TrailNiagaraComp = VfxSys->AttachRocketTrail(ShellMesh, TrailScale);
            }
        }
    }
}

void AWW3ProjectileActor::DeflectRicochet(const FVector& HitPos, const FVector& ReflectedDirNorm)
{
    bRicocheted = true;
    bImpactFired = true; // Do not trigger damage a second time
    const float Speed = FMath::Clamp(Velocity.Size() * 0.58f, 1600.f, 5200.f);
    Velocity = (ReflectedDirNorm.GetSafeNormal() + FVector(0.f, 0.f, 0.35f)).GetSafeNormal() * Speed;
    SetActorLocation(HitPos + Velocity.GetSafeNormal() * 45.f);
    SetActorRotation(ComputeProjectileRotation(Velocity, ShellMesh));
    Elapsed = 0.f;
    MaxDuration = 0.42f;
    GravScale = 1.4f;
    if (TracerLight)
    {
        TracerLight->SetLightColor(FLinearColor(1.f, 0.92f, 0.45f));
        TracerLight->SetIntensity(14000.f);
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

    if (bSpawnCrater)
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
            {
                Terr->RegisterCrater(HitPos, 360.f);
            }
        }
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

    // True Newtonian acceleration: gravity + quadratic air drag + weather wind advection
    const FVector RelAirVel = Velocity - WindVel * 0.35f;
    const float AirSpeed = RelAirVel.Size();
    const FVector DragAccel = -RelAirVel * (DragCoefficient * AirSpeed);
    const FVector GravAccel(0.f, 0.f, -UWW3PhysicsSubsystem::GravityUU * GravScale);

    const FVector PrevPos = GetActorLocation();
    Velocity += (GravAccel + DragAccel) * Dt;
    const FVector NextPos = PrevPos + Velocity * Dt;

    if (!Velocity.IsNearlyZero())
    {
        SetActorRotation(ComputeProjectileRotation(Velocity, ShellMesh));
    }

    // Real terrain/bridge swept collision check (prevents shells passing through hills or buildings!)
    const bool bAllowTerrainTrace = !bOffMapStrike || (Elapsed > MaxDuration * 0.45f && Velocity.Z < 0.f);
    if (!bRicocheted && bAllowTerrainTrace && Elapsed > 0.035f && W)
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
    const float ArriveRadiusUU = bOffMapStrike ? 180.f : 130.f;
    if (Elapsed >= MaxDuration || FVector::DistSquared(NextPos, AimTargetPos) <= FMath::Square(ArriveRadiusUU))
    {
        TriggerImpact(AimTargetPos, false);
    }
}
