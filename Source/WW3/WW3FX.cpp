#include "WW3FX.h"
#include "WW3GameMode.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
    UMaterialInterface* GetCoH3VolSmokeMat()
    {
        static TWeakObjectPtr<UMaterialInterface> Cached;
        if (!Cached.IsValid())
        {
            Cached = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_VolSmoke.M_WW3_CoH3_VolSmoke"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return Cached.Get();
    }

    UMaterialInterface* GetCoH3VolFireMat()
    {
        static TWeakObjectPtr<UMaterialInterface> Cached;
        if (!Cached.IsValid())
        {
            Cached = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_VolFire.M_WW3_CoH3_VolFire"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return Cached.Get();
    }

    void FacePlaneTowardCamera(UStaticMeshComponent* Comp, const FVector& CamLoc, float RollDeg)
    {
        if (!Comp || !Comp->IsVisible()) return;
        const FVector ToCam = (CamLoc - Comp->GetComponentLocation()).GetSafeNormal();
        if (ToCam.IsNearlyZero()) return;
        const FQuat BaseQ = FRotationMatrix::MakeFromZ(ToCam).ToQuat();
        const FQuat SpinQ(FVector::UpVector, FMath::DegreesToRadians(RollDeg));
        Comp->SetWorldRotation(BaseQ * SpinQ);
    }
}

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

    UMaterialInterface* VolFireMat  = GetCoH3VolFireMat();
    UMaterialInterface* VolSmokeMat = GetCoH3VolSmokeMat();
    const bool bUseVolBillboards = (PlaneMesh != nullptr) && (VolSmokeMat != nullptr);
    UStaticMesh* CloudMesh = bUseVolBillboards ? PlaneMesh : Mesh;

    if (CloudMesh)
    {
        FlashCore->SetStaticMesh(CloudMesh);
        SmokePlume->SetStaticMesh(CloudMesh);
        SecondarySmoke->SetStaticMesh(CloudMesh);
    }

    // Random initial roll orientations so billowing clouds never repeat identically
    FlashCore->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
    SmokePlume->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
    SecondarySmoke->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));

    if (PlaneMesh && !bSmokeOnly && Size >= 160.f)
    {
        ShockRing->SetStaticMesh(PlaneMesh);
        ShockRing->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        ShockRing->SetRelativeRotation(FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f));
        ShockRing->SetVisibility(true);
        if (RingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.54f, 0.42f, 0.24f));
            ShockRing->SetMaterial(0, RingMID);
        }
    }
    else
    {
        ShockRing->SetVisibility(false);
    }

    UMaterialInterface* ActiveFireMat  = VolFireMat ? VolFireMat : FXMat;
    UMaterialInterface* ActiveSmokeMat = VolSmokeMat ? VolSmokeMat : FXMat;
    if (ActiveFireMat)
    {
        CoreMID = UMaterialInstanceDynamic::Create(ActiveFireMat, this);
        CoreMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.50f, 0.12f, 0.92f));
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 3.6f);
        FlashCore->SetMaterial(0, CoreMID);
    }
    if (ActiveSmokeMat)
    {
        SmokeMID = UMaterialInstanceDynamic::Create(ActiveSmokeMat, this);
        // CoH3 sunlit warm ochre-grey billowing battlefield smoke (Screenshot 4 & 6!)
        const FLinearColor SmokeBase = bDustPuff
            ? FLinearColor(0.64f, 0.56f, 0.44f, 0.34f)
            : (bSmokeOnly ? FLinearColor(0.36f, 0.34f, 0.31f, 0.72f) : FLinearColor(0.46f, 0.42f, 0.37f, 0.80f));
        SmokeMID->SetVectorParameterValue(TEXT("Color"), SmokeBase);
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bDustPuff ? 0.78f : 0.92f);
        SmokePlume->SetMaterial(0, SmokeMID);
        SecondarySmoke->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    SecondarySmoke->SetVisibility(!bDustPuff && Size >= 90.f);
    const float InitS = FMath::Max(0.45f, Size * 0.0085f);
    FlashCore->SetRelativeLocation(FVector(0.f, 0.f, 38.f));
    FlashCore->SetRelativeScale3D(FVector(InitS * 0.90f));
    SmokePlume->SetRelativeLocation(FVector(FMath::FRandRange(-28.f, 28.f), FMath::FRandRange(-28.f, 28.f), 55.f));
    SmokePlume->SetRelativeScale3D(FVector(InitS * 1.15f));
    SecondarySmoke->SetRelativeLocation(FVector(FMath::FRandRange(-68.f, 68.f), FMath::FRandRange(-68.f, 68.f), 85.f));
    SecondarySmoke->SetRelativeScale3D(FVector(InitS * 0.95f));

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
    FVector CamLoc = GetActorLocation() + FVector(0.f, -1500.f, 1800.f);
    if (UWorld* W = GetWorld())
    {
        if (APlayerController* PC = W->GetFirstPlayerController())
        {
            if (PC->PlayerCameraManager)
            {
                CamLoc = PC->PlayerCameraManager->GetCameraLocation();
            }
        }
    }

    // Stage 1: Lush CoH3 incandescent orange-amber licking flame cloud wrapped in dark soot rim
    if (!bSmokeOnly && FlashCore)
    {
        const float FireT = FMath::Clamp(T / 0.34f, 0.f, 1.f);
        const bool bFireVisible = (FireT < 1.f);
        FlashCore->SetVisibility(bFireVisible);
        if (bFireVisible)
        {
            const float Env = FMath::Sin(FireT * PI);
            const float BaseS = FMath::Clamp((Size / 100.f) * FMath::Lerp(0.75f, 1.55f, FMath::Sqrt(FireT)), 0.70f, 2.8f);
            FlashCore->SetRelativeScale3D(FVector(BaseS, BaseS, 1.f));
            FlashCore->AddLocalOffset(FVector(0.f, 0.f, 75.f * Dt));
            FacePlaneTowardCamera(FlashCore, CamLoc, SmokeSpin.Yaw * Age * 0.45f);

            if (CoreMID)
            {
                const FLinearColor StageCol = FMath::Lerp(
                    FLinearColor(1.0f, 0.54f, 0.14f, Env * 0.90f),
                    FLinearColor(0.55f, 0.18f, 0.05f, 0.f),
                    FireT);
                CoreMID->SetVectorParameterValue(TEXT("Color"), StageCol);
                CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(3.6f, 0.75f, FireT));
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
                const float RingAlpha = FMath::Pow(1.f - RingT, 1.5f) * 0.24f;
                RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.54f, 0.42f, RingAlpha));
            }
        }
    }

    // Stage 3: CoH3 billowing camera-facing volumetric battlefield smoke & dust clouds (Screenshots 4 & 6!)
    if (SmokePlume)
    {
        const float EaseExpand = 1.f - FMath::Pow(1.f - T, 1.85f);
        const float SmokeGrow = FMath::Lerp(0.90f, bDustPuff ? 1.85f : 2.35f, EaseExpand);
        const float S = FMath::Clamp((Size / 100.f) * SmokeGrow, 0.75f, 3.8f);
        SmokePlume->SetRelativeScale3D(FVector(S, S, 1.f));

        // Brisk thermal rise that decelerates naturally while wind carries plumes sideways
        const float Buoyancy = FMath::Lerp(1.35f, 0.45f, T);
        SmokePlume->AddLocalOffset(FVector(DriftVel.X * Dt, DriftVel.Y * Dt, DriftVel.Z * Buoyancy * Dt));
        FacePlaneTowardCamera(SmokePlume, CamLoc, SmokeSpin.Yaw * Age * 0.6f);

        if (SecondarySmoke && SecondarySmoke->IsVisible())
        {
            const float S2 = S * FMath::Lerp(0.82f, 1.12f, EaseExpand);
            SecondarySmoke->SetRelativeScale3D(FVector(S2, S2, 1.f));
            SecondarySmoke->AddLocalOffset(FVector(SecDriftVel.X * Dt, SecDriftVel.Y * Dt, SecDriftVel.Z * Buoyancy * Dt));
            FacePlaneTowardCamera(SecondarySmoke, CamLoc, -SecSpin.Yaw * Age * 0.55f + 90.f);
        }

        if (SmokeMID)
        {
            const float FadeIn = FMath::Clamp(T / 0.10f, 0.f, 1.f);
            const float FadeOut = FMath::Pow(1.f - T, 1.35f);
            const float AlphaEnv = FadeIn * FadeOut;
            if (bDustPuff)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.64f, 0.56f, 0.44f, AlphaEnv * 0.34f));
            }
            else if (bSmokeOnly)
            {
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.42f, 0.39f, 0.35f, AlphaEnv * 0.72f));
            }
            else
            {
                // Warm backlit ochre-charcoal smoke shifting to sunlit battlefield pale-grey haze (CoH3 Screenshot 6!)
                const float CoolT = FMath::Clamp(T / 0.40f, 0.f, 1.f);
                const FLinearColor SootCol = FMath::Lerp(
                    FLinearColor(0.48f, 0.34f, 0.24f, AlphaEnv * 0.84f),
                    FLinearColor(0.56f, 0.52f, 0.46f, AlphaEnv * 0.70f),
                    CoolT);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), SootCol);
                SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(1.05f, 0.88f, CoolT));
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
