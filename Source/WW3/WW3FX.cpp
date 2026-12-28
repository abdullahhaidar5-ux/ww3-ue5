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
#include "Engine/World.h"
#include "Misc/App.h"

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
                       AWW3GameMode* InOwnerGM, EWW3FXStyle InStyle)
{
    OwnerGM = InOwnerGM;
    if (InOwnerGM)
    {
        InOwnerGM->ActiveFXCount++;
    }

    FXStyle = InStyle;
    Size = FMath::Max(25.f, SizeUU);
    Lifetime = FMath::Max(0.10f, Life);
    bSmokeOnly = bIsSmokeOnly;
    bDustPuff = bIsDustPuff;
    CoreColor = Color;

    const bool bIsCookOff = (FXStyle == EWW3FXStyle::AmmoRackCookOff);
    const bool bIsMachRing = (FXStyle == EWW3FXStyle::MachShockwave);
    const bool bIsContrail = (FXStyle == EWW3FXStyle::ContrailPuff);
    const bool bIsWeatherMote = (FXStyle == EWW3FXStyle::WeatherMote);

    // Organic wind drift, brisk thermal rise & asymmetric puff proportions to break up sphere silhouette
    DriftVel = bIsWeatherMote
        ? FVector(FMath::FRandRange(120.f, 240.f), FMath::FRandRange(-60.f, 90.f), FMath::FRandRange(-260.f, -120.f))
        : FVector(
            bIsContrail ? FMath::FRandRange(-12.f, 18.f) : FMath::FRandRange(-35.f, 78.f),
            bIsContrail ? FMath::FRandRange(-14.f, 14.f) : FMath::FRandRange(-42.f, 52.f),
            bIsContrail ? FMath::FRandRange(10.f, 26.f)
                        : (bDustPuff ? FMath::FRandRange(18.f, 48.f)
                                     : (bIsCookOff ? FMath::FRandRange(215.f, 295.f)
                                                   : (bIsMachRing ? FMath::FRandRange(240.f, 340.f) : FMath::FRandRange(128.f, 235.f)))));
    SecDriftVel = FVector(
        FMath::FRandRange(-88.f, 88.f),
        FMath::FRandRange(-88.f, 88.f),
        bIsCookOff ? FMath::FRandRange(155.f, 230.f) : (bIsMachRing ? FMath::FRandRange(165.f, 260.f) : FMath::FRandRange(68.f, 158.f)));

    CoreAsym = bIsCookOff
        ? FVector(FMath::FRandRange(0.45f, 0.62f), FMath::FRandRange(0.45f, 0.62f), FMath::FRandRange(1.85f, 2.35f))
        : FVector(FMath::FRandRange(0.92f, 1.32f), FMath::FRandRange(0.86f, 1.24f), FMath::FRandRange(0.68f, 0.96f));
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

    if (PlaneMesh && !bSmokeOnly && (Size >= 160.f || bIsMachRing))
    {
        ShockRing->SetStaticMesh(PlaneMesh);
        ShockRing->SetRelativeLocation(FVector(0.f, 0.f, bIsMachRing ? 22.f : 6.f));
        GroundNormal = FVector::UpVector;
        if (UWorld* W = GetWorld())
        {
            FHitResult NormHit;
            FCollisionQueryParams NQP(SCENE_QUERY_STAT(WW3FXShockNormal), false);
            NQP.AddIgnoredActor(this);
            if (W->LineTraceSingleByObjectType(NormHit, GetActorLocation() + FVector(0.f, 0.f, 200.f), GetActorLocation() - FVector(0.f, 0.f, 400.f), FCollisionObjectQueryParams(ECC_WorldStatic), NQP)
                && !NormHit.ImpactNormal.IsNearlyZero())
            {
                GroundNormal = NormHit.ImpactNormal.GetSafeNormal();
            }
        }
        const FQuat SlopeRot = FQuat(GroundNormal, FMath::DegreesToRadians(FMath::FRandRange(0.f, 360.f))) * FRotationMatrix::MakeFromZ(GroundNormal).ToQuat();
        ShockRing->SetWorldRotation(SlopeRot);
        ShockRing->SetVisibility(true);
        if (RingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
            const FLinearColor InitRingCol = bIsMachRing
                ? FLinearColor(0.88f, 0.95f, 1.0f, 0.78f)
                : FLinearColor(0.62f, 0.54f, 0.42f, 0.24f);
            RingMID->SetVectorParameterValue(TEXT("Color"), InitRingCol);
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
        const FLinearColor InitFireCol = bIsCookOff
            ? FLinearColor(1.0f, 0.68f, 0.16f, 0.96f)
            : (bIsMachRing ? FLinearColor(1.0f, 0.78f, 0.32f, 0.95f) : FLinearColor(1.0f, 0.50f, 0.12f, 0.92f));
        CoreMID->SetVectorParameterValue(TEXT("Color"), InitFireCol);
        CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsCookOff ? 5.2f : (bIsMachRing ? 4.8f : 3.6f));
        FlashCore->SetMaterial(0, CoreMID);
    }
    if (ActiveSmokeMat)
    {
        SmokeMID = UMaterialInstanceDynamic::Create(ActiveSmokeMat, this);
        // Biome-tinted dust puffs, thick white rocket contrails, oily charcoal-black tank wreck / Mach strike columns, or CoH3 warm smoke
        const FLinearColor SmokeBase = bIsContrail
            ? FLinearColor(CoreColor.R, CoreColor.G, CoreColor.B, FMath::Clamp(CoreColor.A, 0.68f, 0.92f))
            : (bDustPuff
                ? FLinearColor(CoreColor.R, CoreColor.G, CoreColor.B, FMath::Clamp(CoreColor.A, 0.24f, 0.52f))
                : (bIsCookOff
                    ? FLinearColor(0.11f, 0.10f, 0.10f, 0.90f)
                    : (bIsMachRing
                        ? FLinearColor(0.14f, 0.13f, 0.13f, 0.88f)
                        : (bSmokeOnly ? FLinearColor(0.36f, 0.34f, 0.31f, 0.72f) : FLinearColor(0.46f, 0.42f, 0.37f, 0.80f)))));
        SmokeMID->SetVectorParameterValue(TEXT("Color"), SmokeBase);
        SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), bIsContrail ? 1.32f : (bDustPuff ? 0.85f : (bIsCookOff ? 0.48f : 0.92f)));
        SmokePlume->SetMaterial(0, SmokeMID);
        SecondarySmoke->SetMaterial(0, SmokeMID);
    }

    FlashCore->SetVisibility(!bSmokeOnly);
    SecondarySmoke->SetVisibility(!bDustPuff && !bIsContrail && !bIsWeatherMote && (Size >= 90.f || bIsCookOff || bIsMachRing));
    const float InitS = FMath::Max(0.45f, Size * 0.0085f);
    FlashCore->SetRelativeLocation(FVector(0.f, 0.f, bIsCookOff ? 68.f : 38.f));
    FlashCore->SetRelativeScale3D(bIsCookOff ? FVector(InitS * 0.72f, InitS * 1.65f, 1.f) : FVector(InitS * 0.90f));
    SmokePlume->SetRelativeLocation(bIsContrail ? FVector::ZeroVector : FVector(FMath::FRandRange(-28.f, 28.f), FMath::FRandRange(-28.f, 28.f), 55.f));
    SmokePlume->SetRelativeScale3D(FVector(InitS * (bIsContrail ? 1.25f : 1.15f)));
    SecondarySmoke->SetRelativeLocation(FVector(FMath::FRandRange(-68.f, 68.f), FMath::FRandRange(-68.f, 68.f), bIsCookOff ? 125.f : 85.f));
    SecondarySmoke->SetRelativeScale3D(FVector(InitS * 0.95f));

    // Grounded subtle fallback flash illumination (no blown-out orange balloon glare)
    if (BlastLight && !bSmokeOnly)
    {
        const FLinearColor WarmFlash(
            FMath::Lerp(Color.R, 0.96f, 0.35f),
            FMath::Lerp(Color.G, 0.66f, 0.35f),
            FMath::Lerp(Color.B, 0.34f, 0.35f),
            1.0f);
        PeakLightIntensity = bIsCookOff
            ? FMath::Clamp(Size * 42.f, 12000.f, 24000.f)
            : (bIsMachRing ? FMath::Clamp(Size * 78.f, 24000.f, 48000.f) : FMath::Clamp(Size * 46.f, 9500.f, 26000.f));
        BlastLight->SetLightColor(WarmFlash);
        BlastLight->SetAttenuationRadius(FMath::Clamp(Size * 3.8f, 950.f, bIsMachRing ? 4200.f : 2600.f));
        BlastLight->SetIntensity(PeakLightIntensity);
    }
    else if (BlastLight)
    {
        PeakLightIntensity = 0.f;
        BlastLight->SetIntensity(0.f);
        BlastLight->SetVisibility(false);
    }
}

AWW3FXActor* AWW3FXActor::SpawnDustPuff(UWorld* World, const FVector& Loc, const FLinearColor& BiomeTint, float Scale, float Life)
{
    if (!World || !FApp::CanEverRender()) return nullptr;
    AWW3GameMode* GM = World->GetAuthGameMode<AWW3GameMode>();
    if (!GM || !GM->PlaneMesh || GM->ActiveFXCount >= 115) return nullptr;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = World->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        const float SizeUU = FMath::Clamp(88.f * Scale, 48.f, 185.f);
        FX->Init(GM->SphereMesh, GM->PlaneMesh, GM->GetFXMaterial(), nullptr, BiomeTint, SizeUU, FMath::Clamp(Life, 0.45f, 1.45f), true, true, GM, EWW3FXStyle::StandardBlast);
        return FX;
    }
    return nullptr;
}

AWW3FXActor* AWW3FXActor::SpawnAmmoRackCookOff(UWorld* World, const FVector& Loc, float Scale)
{
    if (!World || !FApp::CanEverRender()) return nullptr;
    AWW3GameMode* GM = World->GetAuthGameMode<AWW3GameMode>();
    if (!GM || !GM->PlaneMesh || GM->ActiveFXCount >= 120) return nullptr;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = World->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        const float SizeUU = FMath::Clamp(210.f * Scale, 145.f, 380.f);
        FX->Init(GM->SphereMesh, GM->PlaneMesh, GM->GetFXMaterial(), GM->GetTacticalRingMaterial(), FLinearColor(1.0f, 0.56f, 0.12f, 1.f), SizeUU, 6.5f, false, false, GM, EWW3FXStyle::AmmoRackCookOff);
        return FX;
    }
    return nullptr;
}

AWW3FXActor* AWW3FXActor::SpawnMachShockwave(UWorld* World, const FVector& Loc, float RadiusUU)
{
    if (!World || !FApp::CanEverRender()) return nullptr;
    AWW3GameMode* GM = World->GetAuthGameMode<AWW3GameMode>();
    if (!GM || !GM->PlaneMesh || GM->ActiveFXCount >= 125) return nullptr;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = World->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        const float SizeUU = FMath::Clamp(RadiusUU * 0.55f, 260.f, 620.f);
        FX->Init(GM->SphereMesh, GM->PlaneMesh, GM->GetFXMaterial(), GM->GetTacticalRingMaterial(), FLinearColor(0.90f, 0.96f, 1.0f, 1.f), SizeUU, 4.6f, false, false, GM, EWW3FXStyle::MachShockwave);
        return FX;
    }
    return nullptr;
}

AWW3FXActor* AWW3FXActor::SpawnWeatherMote(UWorld* World, const FVector& Loc, const FLinearColor& Tint, const FVector& WindDriftVel, float SizeUU, float Life)
{
    if (!World || !FApp::CanEverRender() || IsRunningCommandlet()) return nullptr;
    AWW3GameMode* GM = World->GetAuthGameMode<AWW3GameMode>();
    if (!GM || !GM->SphereMesh || GM->ActiveFXCount >= 120) return nullptr;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = World->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(GM->SphereMesh, nullptr, GM->GetFXMaterial(), nullptr, Tint, FMath::Clamp(SizeUU, 16.f, 96.f), FMath::Clamp(Life, 0.45f, 3.0f), true, true, GM, EWW3FXStyle::WeatherMote);
        FX->DriftVel = WindDriftVel;
        return FX;
    }
    return nullptr;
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

    const bool bIsCookOff = (FXStyle == EWW3FXStyle::AmmoRackCookOff);
    const bool bIsMachRing = (FXStyle == EWW3FXStyle::MachShockwave);
    const bool bIsContrail = (FXStyle == EWW3FXStyle::ContrailPuff);

    // Stage 1: Lush CoH3 incandescent orange-amber licking flame cloud / vertical ammo-rack cook-off jet
    if (!bSmokeOnly && FlashCore)
    {
        const float FireFrac = bIsCookOff ? 0.42f : (bIsMachRing ? 0.24f : 0.34f);
        const float FireT = FMath::Clamp(T / FireFrac, 0.f, 1.f);
        const bool bFireVisible = (FireT < 1.f);
        FlashCore->SetVisibility(bFireVisible);
        if (bFireVisible)
        {
            const float Env = FMath::Sin(FireT * PI);
            if (bIsCookOff)
            {
                // Tall roaring vertical propellant jet shooting skyward from breached turret ring!
                const float Flicker = 0.85f + 0.15f * FMath::Sin(Age * 36.f);
                const float JetW = FMath::Clamp((Size / 100.f) * FMath::Lerp(0.68f, 1.15f, FireT) * Flicker, 0.55f, 2.2f);
                const float JetH = FMath::Clamp((Size / 100.f) * FMath::Lerp(1.65f, 3.35f, FMath::Sqrt(FireT)) * Flicker, 1.15f, 5.4f);
                FlashCore->SetRelativeScale3D(FVector(JetW, JetH, 1.f));
                FlashCore->AddLocalOffset(FVector(0.f, 0.f, 185.f * Dt));
                FacePlaneTowardCamera(FlashCore, CamLoc, 0.f);
                if (CoreMID)
                {
                    const FLinearColor JetCol = FMath::Lerp(
                        FLinearColor(1.0f, 0.72f, 0.22f, Env * 0.96f),
                        FLinearColor(0.88f, 0.26f, 0.04f, 0.f),
                        FireT);
                    CoreMID->SetVectorParameterValue(TEXT("Color"), JetCol);
                    CoreMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(5.4f, 1.1f, FireT) * Flicker);
                }
            }
            else
            {
                const float BaseS = FMath::Clamp((Size / 100.f) * FMath::Lerp(0.75f, bIsMachRing ? 2.15f : 1.55f, FMath::Sqrt(FireT)), 0.70f, bIsMachRing ? 4.4f : 2.8f);
                FlashCore->SetRelativeScale3D(FVector(BaseS, BaseS, 1.f));
                FlashCore->AddLocalOffset(FVector(0.f, 0.f, (bIsMachRing ? 140.f : 75.f) * Dt));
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
        }
        if (BlastLight)
        {
            const float Flicker = bIsCookOff ? (0.82f + 0.18f * FMath::Sin(Age * 42.f)) : 1.f;
            const float LightDecay = bFireVisible ? FMath::Clamp(FMath::Exp(-4.0f * FireT) * (1.f - FireT * 0.12f), 0.f, 1.f) * Flicker : 0.f;
            BlastLight->SetIntensity(PeakLightIntensity * LightDecay);
        }
    }

    // Stage 2: Ground-hugging dust shockwave ring OR high-speed expanding supersonic Mach condensation ring!
    if (ShockRing && ShockRing->IsVisible())
    {
        const float RingFrac = bIsMachRing ? 0.18f : 0.34f;
        const float RingT = FMath::Clamp(T / RingFrac, 0.f, 1.f);
        if (RingT >= 1.f)
        {
            ShockRing->SetVisibility(false);
        }
        else
        {
            const float EaseOut = 1.f - FMath::Pow(1.f - RingT, 3.f);
            const float RScale = bIsMachRing
                ? (Size / 100.f) * FMath::Lerp(0.55f, 4.95f, EaseOut)
                : (Size / 100.f) * FMath::Lerp(0.42f, 2.0f, EaseOut);
            ShockRing->SetRelativeScale3D(FVector(RScale, RScale, 1.f));
            if (RingMID)
            {
                if (bIsMachRing)
                {
                    const float RingAlpha = FMath::Pow(1.f - RingT, 1.25f) * 0.78f;
                    RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.90f, 0.96f, 1.0f, RingAlpha));
                }
                else
                {
                    const float RingAlpha = FMath::Pow(1.f - RingT, 1.5f) * 0.24f;
                    RingMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.62f, 0.54f, 0.42f, RingAlpha));
                }
            }
        }
    }

    // Stage 3: CoH3 billowing camera-facing volumetric battlefield smoke, white rocket contrails, biome dust & towering black wreck/missile plumes!
    if (SmokePlume)
    {
        const float EaseExpand = 1.f - FMath::Pow(1.f - T, 1.85f);
        const float MaxGrow = bIsContrail ? 2.15f : (bDustPuff ? 1.85f : (bIsCookOff ? 3.25f : (bIsMachRing ? 3.65f : 2.35f)));
        const float SmokeGrow = FMath::Lerp(bIsContrail ? 0.95f : 0.90f, MaxGrow, EaseExpand);
        const float MaxScaleCap = (bIsCookOff || bIsMachRing) ? 6.2f : 3.8f;
        const float S = FMath::Clamp((Size / 100.f) * SmokeGrow, 0.75f, MaxScaleCap);
        SmokePlume->SetRelativeScale3D(FVector(S, S, 1.f));

        // Brisk thermal rise that decelerates naturally while wind carries plumes sideways
        const float Buoyancy = bIsContrail ? 0.45f : (bIsCookOff ? FMath::Lerp(1.45f, 0.75f, T) : FMath::Lerp(1.35f, 0.45f, T));
        SmokePlume->AddLocalOffset(FVector(DriftVel.X * Dt, DriftVel.Y * Dt, DriftVel.Z * Buoyancy * Dt));
        FacePlaneTowardCamera(SmokePlume, CamLoc, SmokeSpin.Yaw * Age * 0.6f);

        if (SecondarySmoke && SecondarySmoke->IsVisible())
        {
            const float S2 = S * FMath::Lerp(0.82f, 1.18f, EaseExpand);
            SecondarySmoke->SetRelativeScale3D(FVector(S2, S2, 1.f));
            SecondarySmoke->AddLocalOffset(FVector(SecDriftVel.X * Dt, SecDriftVel.Y * Dt, SecDriftVel.Z * Buoyancy * Dt));
            FacePlaneTowardCamera(SecondarySmoke, CamLoc, -SecSpin.Yaw * Age * 0.55f + 90.f);
        }

        if (SmokeMID)
        {
            const float FadeIn = FMath::Clamp(T / (bIsContrail ? 0.04f : 0.08f), 0.f, 1.f);
            const float FadeOut = FMath::Pow(1.f - T, bIsCookOff ? 1.15f : (bIsContrail ? 1.20f : 1.35f));
            const float AlphaEnv = FadeIn * FadeOut;
            if (bIsContrail)
            {
                const float BaseA = FMath::Clamp(CoreColor.A, 0.72f, 0.94f);
                const FLinearColor ContrailCol = FMath::Lerp(
                    FLinearColor(0.97f, 0.97f, 0.99f, AlphaEnv * BaseA),
                    FLinearColor(0.82f, 0.85f, 0.90f, AlphaEnv * BaseA * 0.72f),
                    T);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), ContrailCol);
                SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(1.38f, 1.05f, T));
            }
            else if (bDustPuff)
            {
                const float BaseA = FMath::Clamp(CoreColor.A, 0.24f, 0.52f);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(CoreColor.R, CoreColor.G, CoreColor.B, AlphaEnv * BaseA));
            }
            else if (bIsCookOff || bIsMachRing)
            {
                // Dense billowing black oil wreck smoke / towering strategic warhead soot column!
                const float CoolT = FMath::Clamp(T / 0.35f, 0.f, 1.f);
                const FLinearColor OilCol = FMath::Lerp(
                    FLinearColor(0.16f, 0.11f, 0.08f, AlphaEnv * 0.92f),
                    FLinearColor(0.08f, 0.08f, 0.09f, AlphaEnv * 0.84f),
                    CoolT);
                SmokeMID->SetVectorParameterValue(TEXT("Color"), OilCol);
                SmokeMID->SetScalarParameterValue(TEXT("EmissiveBoost"), FMath::Lerp(0.72f, 0.38f, CoolT));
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
