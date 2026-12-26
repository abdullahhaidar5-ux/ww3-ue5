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

    if (PlaneMesh && !bSmokeOnly && Size >= 140.f)
    {
        ShockRing->SetStaticMesh(PlaneMesh);
        ShockRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        ShockRing->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
        ShockRing->SetVisibility(true);
        if (RingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.54f, 0.42f, 0.22f));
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
        CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.84f, 0.62f, 0.48f));
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 1.6f);
        FlashCore->SetMaterial(0, CoreMID);

        SmokeMID = UMaterialInstanceDynamic::Create(FXMat, this);
        const FLinearColor SmokeBase = bDustPuff
            ? FLinearColor(0.50f, 0.44f, 0.34f, 0.16f)
            : (bSmokeOnly ? FLinearColor(0.10f, 0.095f, 0.09f, 0.26f) : FLinearColor(0.16f, 0.12f, 0.09f, 0.28f));
        SmokeMID->SetVectorParameterValue(TEXT("Color"), SmokeBase);
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bDustPuff ? 0.05f : (bSmokeOnly ? 0.06f : 0.22f));
        SmokePlume->SetMaterial(0, SmokeMID);
        SecondarySmoke->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    SecondarySmoke->SetVisibility(!bDustPuff && Size >= 120.f);
    const float InitS = FMath::Max(0.06f, Size * 0.0020f);
    FlashCore->SetRelativeScale3D(CoreAsym * (InitS * 0.55f));
    SmokePlume->SetRelativeScale3D(SmokeAsym * (InitS * 0.85f));
    SecondarySmoke->SetRelativeLocation(FVector(FMath::FRandRange(-24.f, 24.f), FMath::FRandRange(-24.f, 24.f), 6.f));
    SecondarySmoke->SetRelativeScale3D(SecAsym * (InitS * 0.55f));

    // Grounded subtle fallback flash illumination (no blown-out orange balloon glare)
    if (BlastLight && !bSmokeOnly)
    {
        const FLinearColor WarmFlash(
            FMath::Lerp(Color.R, 0.96f, 0.35f),
            FMath::Lerp(Color.G, 0.66f, 0.35f),
            FMath::Lerp(Color.B, 0.34f, 0.35f),
            1.0f);
        PeakLightIntensity = FMath::Clamp(Size * 12.f, 1400.f, 5500.f);
        BlastLight->SetLightColor(WarmFlash);
        BlastLight->SetAttenuationRadius(FMath::Clamp(Size * 2.4f, 320.f, 1100.f));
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

    // Stage 1: Brief, tight grounded flash core (NO cartoony oversized orange balloon!)
    if (!bSmokeOnly && FlashCore)
    {
        const float FireT = FMath::Clamp(T / 0.18f, 0.f, 1.f);
        const bool bFireVisible = (FireT < 1.f);
        FlashCore->SetVisibility(bFireVisible);
        if (bFireVisible)
        {
            const float Env = FMath::Sin(FireT * PI);
            const float BaseS = FMath::Max(0.015f, (Size / 100.f) * Env * 0.24f);
            const float SquashXY = FMath::Lerp(0.85f, 1.12f, FireT);
            const float StretchZ = FMath::Lerp(0.70f, 0.92f, FireT);
            FlashCore->SetRelativeScale3D(FVector(CoreAsym.X * BaseS * SquashXY, CoreAsym.Y * BaseS * SquashXY, CoreAsym.Z * BaseS * StretchZ));
            FlashCore->AddLocalOffset(FVector(0.f, 0.f, 24.f * Dt));

            if (CoreMID)
            {
                const FLinearColor StageCol = FMath::Lerp(
                    FLinearColor(0.95f, 0.84f, 0.60f, 0.44f),
                    FLinearColor(0.18f, 0.12f, 0.08f, 0.f),
                    FireT);
                CoreMID->SetVectorParameterValue(TEXT("Color"), StageCol);
                CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(1.6f, 0.15f, FireT));
            }
        }
        if (BlastLight)
        {
            const float LightDecay = bFireVisible ? (1.f - FireT) * (1.f - FireT) : 0.f;
            BlastLight->SetIntensity(PeakLightIntensity * LightDecay);
        }
    }

    // Stage 2: Subtle ground-hugging dust shockwave ring
    if (ShockRing && ShockRing->IsVisible())
    {
        const float RingT = FMath::Clamp(T / 0.34f, 0.f, 1.f);
        if (RingT >= 1.f)
        {
            ShockRing->SetVisibility(false);
        }
        else
        {
            const float EaseOut = 1.f - FMath::Pow(1.f - RingT, 3.f);
            const float RScale = (Size / 100.f) * FMath::Lerp(0.42f, 2.0f, EaseOut);
            ShockRing->SetRelativeScale3D(FVector(RScale, RScale, 1.f));
            if (RingMID)
            {
                const float RingAlpha = FMath::Pow(1.f - RingT, 1.5f) * 0.22f;
                RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.54f, 0.42f, RingAlpha));
            }
        }
    }

    // Stage 3: Grounded, softly translucent charcoal soot / desert dust plumes
    if (SmokePlume)
    {
        const float EaseExpand = 1.f - FMath::Pow(1.f - T, 2.15f);
        const float LateTaper = FMath::Lerp(1.0f, 0.86f, FMath::Clamp((T - 0.65f) / 0.35f, 0.f, 1.f));
        const float SmokeGrow = FMath::Lerp(0.22f, bDustPuff ? 0.66f : 0.68f, EaseExpand) * LateTaper;
        const float S = (Size / 100.f) * SmokeGrow;
        const float HorizSpread = FMath::Lerp(0.88f, bDustPuff ? 1.24f : 1.08f, EaseExpand);
        const float VertStretch = bDustPuff ? FMath::Lerp(0.72f, 0.42f, T) : FMath::Lerp(0.76f, 0.96f, T);
        SmokePlume->SetRelativeScale3D(FVector(SmokeAsym.X * S * HorizSpread, SmokeAsym.Y * S * HorizSpread, SmokeAsym.Z * S * VertStretch));

        // Brisk thermal rise that decelerates naturally while wind carries wisps away
        const float Buoyancy = FMath::Lerp(1.25f, 0.48f, T);
        SmokePlume->AddLocalOffset(FVector(DriftVel.X * Dt, DriftVel.Y * Dt, DriftVel.Z * Buoyancy * Dt));
        SmokePlume->AddLocalRotation(SmokeSpin * Dt);

        if (SecondarySmoke && SecondarySmoke->IsVisible())
        {
            const float S2 = S * FMath::Lerp(0.52f, 0.70f, EaseExpand);
            SecondarySmoke->SetRelativeScale3D(FVector(SecAsym.X * S2 * 1.04f, SecAsym.Y * S2 * 1.04f, SecAsym.Z * S2 * 0.72f));
            SecondarySmoke->AddLocalOffset(FVector(SecDriftVel.X * Dt, SecDriftVel.Y * Dt, SecDriftVel.Z * Buoyancy * Dt));
            SecondarySmoke->AddLocalRotation(SecSpin * Dt);
        }

        if (SmokeMID)
        {
            const float FadeIn = FMath::Clamp(T / 0.10f, 0.f, 1.f);
            const float FadeOut = FMath::Pow(1.f - T, 1.45f);
            const float AlphaEnv = FadeIn * FadeOut;
            if (bDustPuff)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.52f, 0.46f, 0.36f, AlphaEnv * 0.16f));
            }
            else if (bSmokeOnly)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.10f, 0.095f, 0.09f, AlphaEnv * 0.25f));
            }
            else
            {
                // Grounded dark charcoal soot with subtle warm base glow (max opacity 0.28)
                const float CoolT = FMath::Clamp(T / 0.25f, 0.f, 1.f);
                const FLinearColor SootCol = FMath::Lerp(
                    FLinearColor(0.22f, 0.13f, 0.08f, AlphaEnv * 0.28f),
                    FLinearColor(0.08f, 0.075f, 0.07f, AlphaEnv * 0.22f),
                    CoolT);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), SootCol);
                SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(0.24f, 0.04f, CoolT));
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
