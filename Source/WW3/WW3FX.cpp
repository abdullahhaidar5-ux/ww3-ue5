#include "WW3FX.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

AWW3FXActor::AWW3FXActor()
{
    PrimaryActorTick.bCanEverTick = true;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    FlashCore = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlashCore"));
    FlashCore->SetupAttachment(Root);
    FlashCore->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FlashCore->SetCastShadow(false);

    SmokePlume = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SmokePlume"));
    SmokePlume->SetupAttachment(Root);
    SmokePlume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SmokePlume->SetCastShadow(false);

    BlastLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BlastLight"));
    BlastLight->SetupAttachment(Root);
    BlastLight->SetIntensity(0.f);
    BlastLight->SetAttenuationRadius(1400.f);
    BlastLight->SetCastShadows(false);
}

void AWW3FXActor::Init(UStaticMesh* Mesh, UMaterialInterface* FXMat, const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly)
{
    Size = FMath::Max(30.f, SizeUU);
    Lifetime = FMath::Max(0.18f, Life);
    bSmokeOnly = bIsSmokeOnly;
    CoreColor = Color;
    DriftVel = FVector(FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(95.f, 185.f));

    if (Mesh)
    {
        FlashCore->SetStaticMesh(Mesh);
        SmokePlume->SetStaticMesh(Mesh);
    }
    if (FXMat)
    {
        CoreMID = UMaterialInstanceDynamic::Create(FXMat, this);
        CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(Color.R, Color.G, Color.B, 0.92f));
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 5.5f);
        FlashCore->SetMaterial(0, CoreMID);

        SmokeMID = UMaterialInstanceDynamic::Create(FXMat, this);
        SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.12f, 0.11f, 0.10f, 0.65f));
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 0.55f);
        SmokePlume->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    const float InitS = FMath::Max(0.15f, Size * 0.004f);
    FlashCore->SetRelativeScale3D(FVector(InitS));
    SmokePlume->SetRelativeScale3D(FVector(InitS * 1.15f));

    if (BlastLight && !bSmokeOnly)
    {
        BlastLight->SetLightColor(Color);
        BlastLight->SetAttenuationRadius(FMath::Clamp(Size * 6.f, 650.f, 2800.f));
        BlastLight->SetIntensity(FMath::Clamp(Size * 120.f, 8000.f, 65000.f));
    }
}

void AWW3FXActor::Tick(float Dt)
{
    Super::Tick(Dt);
    Age += Dt;
    if (Age >= Lifetime) { Destroy(); return; }

    const float T = Age / Lifetime;

    // Stage 1: Incandescent fireball peaks fast (0..0.28) then collapses
    if (!bSmokeOnly && FlashCore)
    {
        const float FireT = FMath::Clamp(T / 0.38f, 0.f, 1.f);
        const float FireScale = (Size / 100.f) * FMath::Sin(FireT * PI) * 0.85f;
        FlashCore->SetVisibility(FireT < 1.f);
        FlashCore->SetRelativeScale3D(FVector(FMath::Max(0.02f, FireScale)));
        if (CoreMID)
        {
            CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(CoreColor.R, CoreColor.G * (1.f - FireT * 0.5f), CoreColor.B * 0.4f, (1.f - FireT) * 0.9f));
        }
        if (BlastLight)
        {
            BlastLight->SetIntensity(FMath::Max(0.f, (1.f - FireT) * Size * 110.f));
        }
    }

    // Stage 2: Rising, billowing soot/dust smoke plume
    if (SmokePlume)
    {
        const float SmokeGrow = FMath::Lerp(0.45f, 1.85f, FMath::Pow(T, 0.55f));
        const float S = (Size / 100.f) * SmokeGrow;
        SmokePlume->SetRelativeScale3D(FVector(S, S, S * 0.82f));
        SmokePlume->AddLocalOffset(DriftVel * Dt);
        if (SmokeMID)
        {
            const float Alpha = (1.f - T) * (bSmokeOnly ? 0.48f : 0.62f);
            SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.14f, 0.13f, 0.11f, Alpha));
        }
    }
}

AWW3CameraPawn::AWW3CameraPawn()
{
    PrimaryActorTick.bCanEverTick = false;
    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    Arm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
    Arm->SetupAttachment(Root);
    Arm->bDoCollisionTest = false;
    Arm->TargetArmLength = 4200.f;
    Arm->SetRelativeRotation(FRotator(-44.f, 0.f, 0.f));
    Arm->bInheritPitch = false;
    Arm->bInheritRoll = false;
    Arm->bInheritYaw = true;

    Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
    Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
    Camera->FieldOfView = 48.f; // CoH3 tight tactical telephoto FOV (makes armor & squads look heroic & crisp!)
}
