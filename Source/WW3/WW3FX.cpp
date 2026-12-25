#include "WW3FX.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"

AWW3FXActor::AWW3FXActor()
{
    PrimaryActorTick.bCanEverTick = true;
    Puff = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Puff"));
    SetRootComponent(Puff);
    Puff->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Puff->CastShadow = false;
    Puff->SetCanEverAffectNavigation(false);
}

void AWW3FXActor::Init(UStaticMesh* Mesh, UMaterialInterface* BaseMat, const FLinearColor& Color, float SizeUU, float Life)
{
    Puff->SetStaticMesh(Mesh);
    if (BaseMat)
    {
        UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this);
        MID->SetVectorParameterValue(TEXT("Color"), Color * 3.f);
        Puff->SetMaterial(0, MID);
    }
    Size = SizeUU;
    Lifetime = FMath::Max(0.1f, Life);
    Puff->SetRelativeScale3D(FVector(0.05f));
    SetLifeSpan(Lifetime + 0.05f);
}

void AWW3FXActor::Tick(float Dt)
{
    Super::Tick(Dt);
    Age += Dt;
    const float T = FMath::Clamp(Age / Lifetime, 0.f, 1.f);
    const float Grow = T < 0.35f ? FMath::InterpEaseOut(0.1f, 1.f, T / 0.35f, 2.f) : FMath::Lerp(1.f, 0.05f, (T - 0.35f) / 0.65f);
    Puff->SetRelativeScale3D(FVector(Size / 100.f * Grow));
    AddActorWorldOffset(FVector(0.f, 0.f, Size * 0.4f * Dt));
}

AWW3CameraPawn::AWW3CameraPawn()
{
    PrimaryActorTick.bCanEverTick = false;
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
    Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("Arm"));
    Arm->SetupAttachment(Root);
    Arm->TargetArmLength = 5200.f;
    Arm->bDoCollisionTest = false;
    Arm->bEnableCameraLag = true;
    Arm->CameraLagSpeed = 10.f;
    Arm->bUsePawnControlRotation = false;
    Arm->bInheritPitch = false;
    Arm->bInheritRoll = false;
    Arm->bInheritYaw = true;
    Arm->SetRelativeRotation(FRotator(-55.f, 0.f, 0.f));
    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
    Camera->FieldOfView = 60.f;
    bFindCameraComponentWhenViewTarget = true;
    SetActorEnableCollision(false);
}
