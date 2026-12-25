#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"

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
    bRicocheted     = false;
    bImpactFired    = false;
    OnImpact        = InImpactDelegate;

    SetActorLocation(Start);
    if (!Velocity.IsNearlyZero())
    {
        SetActorRotation(Velocity.Rotation());
    }

    if (Mesh) ShellMesh->SetStaticMesh(Mesh);

    const float Len = FMath::Clamp(ScaleUU / 32.f, 0.30f, 2.2f);
    ShellMesh->SetWorldScale3D(FVector(Len * 3.8f, Len * 0.14f, Len * 0.14f));

    if (TracerMat)
    {
        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(TracerMat, this))
        {
            MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(Color.R, Color.G, Color.B, 1.f));
            MID->SetScalarParameterValue(TEXT("EmissiveBoost"), bCreatesCraterOnImpact ? 14.f : 10.f);
            ShellMesh->SetMaterial(0, MID);
        }
    }

    if (TracerLight && (bCreatesCraterOnImpact || ScaleUU >= 36.f))
    {
        TracerLight->SetLightColor(Color);
        TracerLight->SetIntensity(bCreatesCraterOnImpact ? 11000.f : 4200.f);
        TracerLight->SetAttenuationRadius(bCreatesCraterOnImpact ? 820.f : 460.f);
    }
}

void AWW3ProjectileActor::DeflectRicochet(const FVector& HitPos, const FVector& ReflectedDirNorm)
{
    bRicocheted = true;
    bImpactFired = true; // Do not trigger damage a second time
    const float Speed = FMath::Clamp(Velocity.Size() * 0.58f, 1600.f, 5200.f);
    Velocity = (ReflectedDirNorm.GetSafeNormal() + FVector(0.f, 0.f, 0.35f)).GetSafeNormal() * Speed;
    SetActorLocation(HitPos + Velocity.GetSafeNormal() * 45.f);
    SetActorRotation(Velocity.Rotation());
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
        SetActorRotation(Velocity.Rotation());
    }

    // Real terrain/bridge swept collision check (prevents shells passing through hills or buildings!)
    if (!bRicocheted && Elapsed > 0.035f && W)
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
    if (Elapsed >= MaxDuration || FVector::DistSquared(NextPos, AimTargetPos) <= FMath::Square(130.f))
    {
        TriggerImpact(AimTargetPos, false);
    }
}
