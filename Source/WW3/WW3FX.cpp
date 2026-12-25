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

    SecondarySmoke = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SecondarySmoke"));
    SecondarySmoke->SetupAttachment(Root);
    SecondarySmoke->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SecondarySmoke->SetCastShadow(false);

    ShockRing = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShockRing"));
    ShockRing->SetupAttachment(Root);
    ShockRing->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ShockRing->SetCastShadow(false);

    BlastLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("BlastLight"));
    BlastLight->SetupAttachment(Root);
    BlastLight->SetIntensity(0.f);
    BlastLight->SetAttenuationRadius(1600.f);
    BlastLight->SetCastShadows(false);
}

void AWW3FXActor::Init(UStaticMesh* Mesh, UStaticMesh* PlaneMesh, UMaterialInterface* FXMat, UMaterialInterface* RingMat,
                       const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly, bool bIsDustPuff)
{
    Size = FMath::Max(25.f, SizeUU);
    Lifetime = FMath::Max(0.16f, Life);
    bSmokeOnly = bIsSmokeOnly;
    bDustPuff = bIsDustPuff;
    CoreColor = Color;
    DriftVel = FVector(FMath::FRandRange(-42.f, 68.f), FMath::FRandRange(-45.f, 45.f), bDustPuff ? FMath::FRandRange(22.f, 55.f) : FMath::FRandRange(90.f, 195.f));
    SecDriftVel = FVector(FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(-75.f, 75.f), FMath::FRandRange(50.f, 120.f));

    if (Mesh)
    {
        FlashCore->SetStaticMesh(Mesh);
        SmokePlume->SetStaticMesh(Mesh);
        SecondarySmoke->SetStaticMesh(Mesh);
    }
    if (PlaneMesh && !bSmokeOnly && Size >= 120.f)
    {
        ShockRing->SetStaticMesh(PlaneMesh);
        ShockRing->SetRelativeLocation(FVector(0.f, 0.f, 14.f));
        ShockRing->SetVisibility(true);
        if (RingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.72f, 0.30f, 0.75f));
            ShockRing->SetMaterial(0, RingMID);
        }
    }
    else
    {
        ShockRing->SetVisibility(false);
    }

    if (FXMat)
    {
        CoreMID = UMaterialInstanceDynamic::Create(FXMat, this);
        CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(Color.R, Color.G, Color.B, 0.96f));
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 7.5f);
        FlashCore->SetMaterial(0, CoreMID);

        SmokeMID = UMaterialInstanceDynamic::Create(FXMat, this);
        const FLinearColor SmokeBase = bDustPuff ? FLinearColor(0.54f, 0.47f, 0.36f, 0.42f) : FLinearColor(0.11f, 0.10f, 0.09f, 0.68f);
        SmokeMID->SetVectorParameterValue(TEXT("Color"), SmokeBase);
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bDustPuff ? 0.35f : 0.45f);
        SmokePlume->SetMaterial(0, SmokeMID);
        SecondarySmoke->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    SecondarySmoke->SetVisibility(!bDustPuff && Size >= 110.f);
    const float InitS = FMath::Max(0.12f, Size * 0.004f);
    FlashCore->SetRelativeScale3D(FVector(InitS));
    SmokePlume->SetRelativeScale3D(FVector(InitS * 1.1f));
    SecondarySmoke->SetRelativeLocation(FVector(FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-25.f, 25.f), 10.f));
    SecondarySmoke->SetRelativeScale3D(FVector(InitS * 0.75f));

    if (BlastLight && !bSmokeOnly)
    {
        BlastLight->SetLightColor(Color);
        BlastLight->SetAttenuationRadius(FMath::Clamp(Size * 6.5f, 750.f, 3400.f));
        BlastLight->SetIntensity(FMath::Clamp(Size * 145.f, 9500.f, 82000.f));
    }
}

void AWW3FXActor::Tick(float Dt)
{
    Super::Tick(Dt);
    Age += Dt;
    if (Age >= Lifetime) { Destroy(); return; }

    const float T = Age / Lifetime;

    // Stage 1: Incandescent fireball core + dynamic light flash
    if (!bSmokeOnly && FlashCore)
    {
        const float FireT = FMath::Clamp(T / 0.36f, 0.f, 1.f);
        const float FireScale = (Size / 100.f) * FMath::Sin(FireT * PI) * 0.92f;
        FlashCore->SetVisibility(FireT < 1.f);
        FlashCore->SetRelativeScale3D(FVector(FMath::Max(0.02f, FireScale)));
        if (CoreMID)
        {
            CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(CoreColor.R, CoreColor.G * (1.f - FireT * 0.55f), CoreColor.B * 0.35f, (1.f - FireT) * 0.95f));
        }
        if (BlastLight)
        {
            BlastLight->SetIntensity(FMath::Max(0.f, (1.f - FireT) * (1.f - FireT) * Size * 145.f));
        }
    }

    // Stage 2: Fast expanding ground blast shockwave ring
    if (ShockRing && ShockRing->IsVisible())
    {
        const float RingT = FMath::Clamp(T / 0.45f, 0.f, 1.f);
        if (RingT >= 1.f)
        {
            ShockRing->SetVisibility(false);
        }
        else
        {
            const float RScale = (Size / 100.f) * FMath::Lerp(0.6f, 3.2f, FMath::Pow(RingT, 0.6f));
            ShockRing->SetRelativeScale3D(FVector(RScale, RScale, 1.f));
            if (RingMID)
            {
                RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.70f, 0.28f, (1.f - RingT) * 0.65f));
            }
        }
    }

    // Stage 3: Rising, billowing soot or desert dust smoke plumes
    if (SmokePlume)
    {
        const float SmokeGrow = FMath::Lerp(0.45f, bDustPuff ? 1.55f : 2.05f, FMath::Pow(T, 0.52f));
        const float S = (Size / 100.f) * SmokeGrow;
        SmokePlume->SetRelativeScale3D(FVector(S, S, S * 0.80f));
        SmokePlume->AddLocalOffset(DriftVel * Dt);
        if (SecondarySmoke && SecondarySmoke->IsVisible())
        {
            const float S2 = S * 0.72f;
            SecondarySmoke->SetRelativeScale3D(FVector(S2, S2, S2 * 0.75f));
            SecondarySmoke->AddLocalOffset(SecDriftVel * Dt);
        }
        if (SmokeMID)
        {
            const float Fade = FMath::Pow(1.f - T, 1.15f);
            if (bDustPuff)
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.56f, 0.49f, 0.37f, Fade * 0.36f));
            else
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.12f, 0.11f, 0.10f, Fade * (bSmokeOnly ? 0.50f : 0.65f)));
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
    Camera->FieldOfView = 46.f; // CoH3 tight tactical telephoto FOV
}
