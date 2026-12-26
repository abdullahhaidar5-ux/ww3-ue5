#include "WW3FX.h"
#include "WW3GameMode.h"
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
    BlastLight->SetAttenuationRadius(1100.f);
    BlastLight->SetCastShadows(false);
}

void AWW3FXActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (AWW3GameMode* GM = OwnerGM.Get())
    {
        GM->ActiveFXCount = FMath::Max(0, GM->ActiveFXCount - 1);
    }
    OwnerGM.Reset();
    Super::EndPlay(EndPlayReason);
}

void AWW3FXActor::Init(UStaticMesh* Mesh, UStaticMesh* PlaneMesh, UMaterialInterface* FXMat, UMaterialInterface* RingMat,
                       const FLinearColor& Color, float SizeUU, float Life, bool bIsSmokeOnly, bool bIsDustPuff,
                       AWW3GameMode* InOwnerGM)
{
    OwnerGM = InOwnerGM;
    if (InOwnerGM)
    {
        InOwnerGM->ActiveFXCount++;
    }

    Size = FMath::Max(25.f, SizeUU);
    Lifetime = FMath::Max(0.10f, Life);
    bSmokeOnly = bIsSmokeOnly;
    bDustPuff = bIsDustPuff;
    CoreColor = Color;

    // Organic wind drift, brisk thermal rise & asymmetric puff proportions to break up sphere silhouette
    DriftVel = FVector(
        FMath::FRandRange(-35.f, 78.f),
        FMath::FRandRange(-42.f, 52.f),
        bDustPuff ? FMath::FRandRange(18.f, 48.f) : FMath::FRandRange(128.f, 235.f));
    SecDriftVel = FVector(
        FMath::FRandRange(-88.f, 88.f),
        FMath::FRandRange(-88.f, 88.f),
        FMath::FRandRange(68.f, 158.f));

    CoreAsym = FVector(
        FMath::FRandRange(0.92f, 1.32f),
        FMath::FRandRange(0.86f, 1.24f),
        FMath::FRandRange(0.68f, 0.96f));
    SmokeAsym = bDustPuff
        ? FVector(FMath::FRandRange(1.18f, 1.55f), FMath::FRandRange(1.05f, 1.45f), FMath::FRandRange(0.42f, 0.62f))
        : FVector(FMath::FRandRange(0.88f, 1.32f), FMath::FRandRange(0.84f, 1.28f), FMath::FRandRange(0.72f, 1.12f));
    SecAsym = FVector(
        FMath::FRandRange(0.82f, 1.38f),
        FMath::FRandRange(0.78f, 1.26f),
        FMath::FRandRange(0.58f, 0.94f));

    SmokeSpin = FRotator(FMath::FRandRange(-28.f, 28.f), FMath::FRandRange(-45.f, 45.f), FMath::FRandRange(-22.f, 22.f));
    SecSpin   = FRotator(FMath::FRandRange(-36.f, 36.f), FMath::FRandRange(-55.f, 55.f), FMath::FRandRange(-28.f, 28.f));

    if (Mesh)
    {
        FlashCore->SetStaticMesh(Mesh);
        SmokePlume->SetStaticMesh(Mesh);
        SecondarySmoke->SetStaticMesh(Mesh);
    }

    // Random initial orientations so plumes never align uniformly
    FlashCore->SetRelativeRotation(FRotator(FMath::FRandRange(-18.f, 18.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(-18.f, 18.f)));
    SmokePlume->SetRelativeRotation(FRotator(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(-30.f, 30.f)));
    SecondarySmoke->SetRelativeRotation(FRotator(FMath::FRandRange(-35.f, 35.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(-35.f, 35.f)));

    if (PlaneMesh && !bSmokeOnly && Size >= 110.f)
    {
        ShockRing->SetStaticMesh(PlaneMesh);
        ShockRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        ShockRing->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
        ShockRing->SetVisibility(true);
        if (RingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.68f, 0.26f, 0.62f));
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
        CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.86f, 0.42f, 0.96f));
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 5.5f);
        FlashCore->SetMaterial(0, CoreMID);

        SmokeMID = UMaterialInstanceDynamic::Create(FXMat, this);
        const FLinearColor SmokeBase = bDustPuff
            ? FLinearColor(0.56f, 0.49f, 0.37f, 0.28f)
            : (bSmokeOnly ? FLinearColor(0.11f, 0.10f, 0.095f, 0.46f) : FLinearColor(0.28f, 0.15f, 0.07f, 0.56f));
        SmokeMID->SetVectorParameterValue(TEXT("Color"), SmokeBase);
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bDustPuff ? 0.18f : (bSmokeOnly ? 0.22f : 0.65f));
        SmokePlume->SetMaterial(0, SmokeMID);
        SecondarySmoke->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    SecondarySmoke->SetVisibility(!bDustPuff && Size >= 100.f);
    const float InitS = FMath::Max(0.10f, Size * 0.0038f);
    FlashCore->SetRelativeScale3D(CoreAsym * InitS);
    SmokePlume->SetRelativeScale3D(SmokeAsym * (InitS * 1.05f));
    SecondarySmoke->SetRelativeLocation(FVector(FMath::FRandRange(-32.f, 32.f), FMath::FRandRange(-32.f, 32.f), 8.f));
    SecondarySmoke->SetRelativeScale3D(SecAsym * (InitS * 0.72f));

    // Realistic warm cinematic blast illumination (4,500..16,000 intensity, tight attenuation radius)
    if (BlastLight && !bSmokeOnly)
    {
        const FLinearColor WarmFlash(
            FMath::Lerp(Color.R, 1.0f, 0.45f),
            FMath::Lerp(Color.G, 0.58f, 0.45f),
            FMath::Lerp(Color.B, 0.20f, 0.45f),
            1.0f);
        PeakLightIntensity = FMath::Clamp(Size * 28.f, 4500.f, 16000.f);
        BlastLight->SetLightColor(WarmFlash);
        BlastLight->SetAttenuationRadius(FMath::Clamp(Size * 3.8f, 520.f, 1850.f));
        BlastLight->SetIntensity(PeakLightIntensity);
    }
    else if (BlastLight)
    {
        PeakLightIntensity = 0.f;
        BlastLight->SetIntensity(0.f);
        BlastLight->SetVisibility(false);
    }
}

void AWW3FXActor::Tick(float Dt)
{
    Super::Tick(Dt);
    Age += Dt;
    if (Age >= Lifetime) { Destroy(); return; }

    const float T = Age / Lifetime;

    // Stage 1: Multi-stage incandescent fireball (white-yellow flash -> fiery amber -> crimson soot)
    if (!bSmokeOnly && FlashCore)
    {
        const float FireT = FMath::Clamp(T / 0.38f, 0.f, 1.f);
        const bool bFireVisible = (FireT < 1.f);
        FlashCore->SetVisibility(bFireVisible);
        if (bFireVisible)
        {
            const float Env = FMath::Sin(FireT * PI);
            const float BaseS = FMath::Max(0.02f, (Size / 100.f) * Env * 0.68f);
            // Flatten slightly as it expands outward, rising slightly with thermal buoyancy
            const float SquashXY = FMath::Lerp(0.88f, 1.24f, FireT);
            const float StretchZ = FMath::Lerp(0.76f, 1.06f, FireT);
            FlashCore->SetRelativeScale3D(FVector(CoreAsym.X * BaseS * SquashXY, CoreAsym.Y * BaseS * SquashXY, CoreAsym.Z * BaseS * StretchZ));
            FlashCore->AddLocalOffset(FVector(0.f, 0.f, 48.f * Dt));

            if (CoreMID)
            {
                FLinearColor StageCol;
                if (FireT < 0.35f)
                {
                    const float K = FireT / 0.35f;
                    StageCol = FMath::Lerp(FLinearColor(1.0f, 0.94f, 0.68f, 0.96f), FLinearColor(CoreColor.R, CoreColor.G * 0.85f, CoreColor.B * 0.35f, 0.92f), K);
                }
                else
                {
                    const float K = (FireT - 0.35f) / 0.65f;
                    StageCol = FMath::Lerp(FLinearColor(1.0f, 0.52f, 0.12f, 0.90f), FLinearColor(0.32f, 0.08f, 0.03f, 0.f), K);
                }
                CoreMID->SetVectorParameterValue(TEXT("Color"), StageCol);
                CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(5.5f, 0.8f, FireT));
            }
        }
        if (BlastLight)
        {
            const float LightDecay = bFireVisible ? (1.f - FireT) * (1.f - FireT) : 0.f;
            BlastLight->SetIntensity(PeakLightIntensity * LightDecay);
        }
    }

    // Stage 2: Crisp ground-hugging expanding shockwave ring
    if (ShockRing && ShockRing->IsVisible())
    {
        const float RingT = FMath::Clamp(T / 0.42f, 0.f, 1.f);
        if (RingT >= 1.f)
        {
            ShockRing->SetVisibility(false);
        }
        else
        {
            const float EaseOut = 1.f - FMath::Pow(1.f - RingT, 3.f);
            const float RScale = (Size / 100.f) * FMath::Lerp(0.55f, 3.4f, EaseOut);
            ShockRing->SetRelativeScale3D(FVector(RScale, RScale, 1.f));
            if (RingMID)
            {
                const float RingAlpha = FMath::Pow(1.f - RingT, 1.35f) * 0.58f;
                RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.72f, 0.32f, RingAlpha));
            }
        }
    }

    // Stage 3: Organic rising, tapering & softly translucent charcoal soot / desert dust plumes
    if (SmokePlume)
    {
        const float EaseExpand = 1.f - FMath::Pow(1.f - T, 2.15f);
        const float LateTaper = FMath::Lerp(1.0f, 0.88f, FMath::Clamp((T - 0.65f) / 0.35f, 0.f, 1.f));
        const float SmokeGrow = FMath::Lerp(0.30f, bDustPuff ? 1.04f : 1.08f, EaseExpand) * LateTaper;
        const float S = (Size / 100.f) * SmokeGrow;
        const float HorizSpread = FMath::Lerp(0.90f, bDustPuff ? 1.30f : 1.14f, EaseExpand);
        const float VertStretch = bDustPuff ? FMath::Lerp(0.82f, 0.48f, T) : FMath::Lerp(0.82f, 1.08f, T);
        SmokePlume->SetRelativeScale3D(FVector(SmokeAsym.X * S * HorizSpread, SmokeAsym.Y * S * HorizSpread, SmokeAsym.Z * S * VertStretch));

        // Brisk thermal rise that decelerates naturally while wind carries wisps away
        const float Buoyancy = FMath::Lerp(1.32f, 0.52f, T);
        SmokePlume->AddLocalOffset(FVector(DriftVel.X * Dt, DriftVel.Y * Dt, DriftVel.Z * Buoyancy * Dt));
        SmokePlume->AddLocalRotation(SmokeSpin * Dt);

        if (SecondarySmoke && SecondarySmoke->IsVisible())
        {
            const float S2 = S * FMath::Lerp(0.58f, 0.78f, EaseExpand);
            SecondarySmoke->SetRelativeScale3D(FVector(SecAsym.X * S2 * 1.06f, SecAsym.Y * S2 * 1.06f, SecAsym.Z * S2 * 0.76f));
            SecondarySmoke->AddLocalOffset(FVector(SecDriftVel.X * Dt, SecDriftVel.Y * Dt, SecDriftVel.Z * Buoyancy * Dt));
            SecondarySmoke->AddLocalRotation(SecSpin * Dt);
        }

        if (SmokeMID)
        {
            const float FadeIn = FMath::Clamp(T / 0.10f, 0.f, 1.f);
            const float FadeOut = FMath::Pow(1.f - T, 1.35f);
            const float AlphaEnv = FadeIn * FadeOut;
            if (bDustPuff)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.58f, 0.51f, 0.39f, AlphaEnv * 0.28f));
            }
            else if (bSmokeOnly)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.11f, 0.105f, 0.10f, AlphaEnv * 0.44f));
            }
            else
            {
                // Multi-stage cooling from fiery ember-lit smoke -> airy rising charcoal soot (max opacity 0.56)
                const float CoolT = FMath::Clamp(T / 0.34f, 0.f, 1.f);
                const FLinearColor SootCol = FMath::Lerp(
                    FLinearColor(0.36f, 0.16f, 0.05f, AlphaEnv * 0.56f),
                    FLinearColor(0.09f, 0.085f, 0.08f, AlphaEnv * 0.48f),
                    CoolT);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), SootCol);
                SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(0.95f, 0.10f, CoolT));
            }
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
