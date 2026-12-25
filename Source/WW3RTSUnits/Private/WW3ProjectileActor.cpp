#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"

AWW3ProjectileActor::AWW3ProjectileActor()
{
    PrimaryActorTick.bCanEverTick = true;

    ShellMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShellMesh"));
    SetRootComponent(ShellMesh);
    ShellMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ShellMesh->SetCastShadow(false);
}

void AWW3ProjectileActor::Launch(const FVector& Start, const FVector& End, float FlightTimeSec, float ArcHeightUU,
                                 UStaticMesh* Mesh, UMaterialInterface* BaseMat, const FLinearColor& Color, float ScaleUU, bool bCreatesCraterOnImpact)
{
    StartPos = Start;
    EndPos = End;
    Duration = FMath::Max(0.06f, FlightTimeSec);
    Elapsed = 0.f;
    ArcHeight = ArcHeightUU;
    bSpawnCrater = bCreatesCraterOnImpact;

    SetActorLocation(StartPos);
    if (Mesh) ShellMesh->SetStaticMesh(Mesh);
    const float Len = FMath::Max(0.35f, ScaleUU / 40.f);
    ShellMesh->SetWorldScale3D(FVector(Len * 2.4f, Len * 0.35f, Len * 0.35f));

    if (BaseMat)
    {
        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this))
        {
            MID->SetVectorParameterValue(TEXT("BaseColor"), Color);
            MID->SetVectorParameterValue(TEXT("Color"), Color);
            MID->SetVectorParameterValue(TEXT("EmissiveColor"), Color * 4.f);
            ShellMesh->SetMaterial(0, MID);
        }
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
