#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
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

void AWW3ProjectileActor::Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                                 UStaticMesh* Mesh, UMaterialInterface* TracerMat, const FLinearColor& Color, float ScaleUU, bool bCreatesCraterOnImpact)
{
    StartPos = Start;
    EndPos = End;
    Duration = FMath::Max(0.055f, FlightTimeSec);
    Elapsed = 0.f;
    ArcHeight = ArcHeightUU;
    bSpawnCrater = bCreatesCraterOnImpact;

    SetActorLocation(StartPos);
    const FVector InitDir = (EndPos - StartPos).GetSafeNormal();
    if (!InitDir.IsNearlyZero()) SetActorRotation(InitDir.Rotation());

    if (Mesh) ShellMesh->SetStaticMesh(Mesh);

    // Sleek elongated CoH3 glowing tracer bolt (thin & fast, never a blocky cube!)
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

    if (TracerLight && (bCreatesCraterOnImpact || ScaleUU >= 40.f))
    {
        TracerLight->SetLightColor(Color);
        TracerLight->SetIntensity(bCreatesCraterOnImpact ? 9500.f : 3800.f);
        TracerLight->SetAttenuationRadius(bCreatesCraterOnImpact ? 750.f : 420.f);
    }
}

void AWW3ProjectileActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Elapsed += DeltaSeconds;
    const float Alpha = FMath::Clamp(Elapsed / Duration, 0.f, 1.f);

    FVector Pos = FMath::Lerp(StartPos, EndPos, Alpha);
    Pos.Z += FMath::Sin(Alpha * PI) * ArcHeight;

    const FVector Prev = GetActorLocation();
    const FVector Vel = Pos - Prev;
    if (!Vel.IsNearlyZero())
    {
        SetActorRotation(Vel.Rotation());
    }
    SetActorLocation(Pos);

    if (Alpha >= 1.f)
    {
        if (bSpawnCrater)
        {
            if (UWorld* W = GetWorld())
            {
                if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
                {
                    Terr->RegisterCrater(EndPos, 360.f);
                }
            }
        }
        Destroy();
    }
}
