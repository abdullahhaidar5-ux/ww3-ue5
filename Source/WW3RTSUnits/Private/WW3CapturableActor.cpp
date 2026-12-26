#include "WW3CapturableActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace
{
    TWeakObjectPtr<UStaticMesh> GCachedFlagBannerMesh;
    TWeakObjectPtr<UMaterialInterface> GCachedFlagBaseMat;
    bool GAttemptedFlagAssets = false;

    void GetCachedFlagAssets(UStaticMesh*& OutMesh, UMaterialInterface*& OutMat)
    {
        if (!GAttemptedFlagAssets)
        {
            GAttemptedFlagAssets = true;
            GCachedFlagBannerMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            GCachedFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_MilContainer.M_WW3_CoH3_MilContainer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            if (!GCachedFlagBaseMat.IsValid())
            {
                GCachedFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            }
        }
        OutMesh = GCachedFlagBannerMesh.Get();
        OutMat  = GCachedFlagBaseMat.Get();
    }
}

AWW3CapturableActor::AWW3CapturableActor()
{
    PrimaryActorTick.bCanEverTick = false;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    StructureMeshComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Structure"));
    StructureMeshComp->SetupAttachment(Root);
    StructureMeshComp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    StructureMeshComp->SetCastShadow(true);

    FlagBannerComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagBanner"));
    FlagBannerComp->SetupAttachment(Root);
    FlagBannerComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FlagBannerComp->SetCastShadow(false);
    FlagBannerComp->SetVisibility(false);

    CaptureRingComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CaptureRing"));
    CaptureRingComp->SetupAttachment(Root);
    CaptureRingComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CaptureRingComp->SetCastShadow(false);
}

void AWW3CapturableActor::InitSite(EWW3CapturableKind InKind, int32 InSiteId, UStaticMesh* StructureMesh, UStaticMesh* RingPlaneMesh, UMaterialInterface* RingMat)
{
    Kind = InKind;
    SiteId = InSiteId;

    float StructTopZ = 340.f;
    float StructSpan = 520.f;
    if (StructureMesh)
    {
        StructureMeshComp->SetStaticMesh(StructureMesh);
        // Preserve authentic PBR materials on imported 3D structure meshes! Clamp both footprint AND height so towers never block the RTS camera.
        const FBoxSphereBounds B = StructureMesh->GetBounds();
        const float MaxHoriz = FMath::Max3<float>((float)B.BoxExtent.X * 2.f, (float)B.BoxExtent.Y * 2.f, 1.f);
        const float HeightZ  = FMath::Max<float>((float)B.BoxExtent.Z * 2.f, 1.f);
        const float RefDim   = FMath::Max(MaxHoriz, HeightZ * 0.85f);
        float TargetSpan = 520.f;
        switch (Kind)
        {
            case EWW3CapturableKind::OilDerrick:    TargetSpan = 420.f; break;
            case EWW3CapturableKind::Quarry:        TargetSpan = 600.f; break;
            case EWW3CapturableKind::Mine:          TargetSpan = 580.f; break;
            case EWW3CapturableKind::PowerPlant:    TargetSpan = 720.f; break;
            case EWW3CapturableKind::FieldHospital: TargetSpan = 640.f; break;
        }
        StructSpan = TargetSpan;
        const float S = TargetSpan / RefDim;
        const float BottomZ = ((float)B.Origin.Z - (float)B.BoxExtent.Z) * S;
        StructTopZ = FMath::Clamp(HeightZ * S, 240.f, 640.f);
        StructureMeshComp->SetRelativeScale3D(FVector(S));
        StructureMeshComp->SetRelativeLocation(FVector(-(float)B.Origin.X * S, -(float)B.Origin.Y * S, -BottomZ));
    }

    // Sleek vertical faction pennant banner cleanly mounted beside the structure crown
    UStaticMesh* FlagMesh = nullptr;
    UMaterialInterface* FlagMat = nullptr;
    GetCachedFlagAssets(FlagMesh, FlagMat);
    if (FlagBannerComp && FlagMesh)
    {
        FlagBannerComp->SetStaticMesh(FlagMesh);
        FlagBannerComp->SetRelativeLocation(FVector(StructSpan * 0.34f, -StructSpan * 0.34f, StructTopZ + 48.f));
        FlagBannerComp->SetRelativeRotation(FRotator(0.f, 18.f, 0.f));
        FlagBannerComp->SetRelativeScale3D(FVector(1.30f, 0.016f, 0.76f));
        if (FlagMat)
        {
            FlagMID = UMaterialInstanceDynamic::Create(FlagMat, this);
            FlagBannerComp->SetMaterial(0, FlagMID);
        }
        FlagBannerComp->SetVisibility(false);
    }

    // Crisp CoH3 hairline tactical ground capture ring sized proportionally to site footprint
    if (RingPlaneMesh)
    {
        CaptureRingComp->SetStaticMesh(RingPlaneMesh);
        CaptureRingComp->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        const float RingScale = FMath::Clamp(StructSpan / 72.f, 6.4f, 10.2f);
        CaptureRingComp->SetRelativeScale3D(FVector(RingScale, RingScale, 1.f));
        CaptureRingComp->SetVisibility(true);
    }
    if (RingMat)
    {
        RingMID = UMaterialInstanceDynamic::Create(RingMat, this);
        CaptureRingComp->SetMaterial(0, RingMID);
    }

    UpdateVisualOwner(-1, FLinearColor(0.82f, 0.78f, 0.56f, 0.65f), 0.f);
}

void AWW3CapturableActor::UpdateVisualOwner(int32 NewOwnerTeam, const FLinearColor& OwnerColor, float CaptureProgress01)
{
    OwnerTeam = NewOwnerTeam;
    const float ClampedProg = FMath::Clamp(CaptureProgress01, 0.f, 1.f);
    FLinearColor RC = (OwnerTeam >= 0) ? OwnerColor : FLinearColor(0.85f, 0.80f, 0.55f, 0.55f);
    if (ClampedProg > 0.01f)
    {
        RC = FLinearColor::LerpUsingHSV(RC, FLinearColor(1.f, 0.84f, 0.18f, 0.90f), ClampedProg);
    }

    if (RingMID)
    {
        FLinearColor RingCol = RC;
        RingCol.A = (OwnerTeam >= 0 || ClampedProg > 0.01f) ? 0.82f : 0.48f;
        RingMID->SetVectorParameterValue(TEXT("Color"), RingCol);
    }

    if (FlagBannerComp)
    {
        const bool bShowFlag = (OwnerTeam >= 0 || ClampedProg > 0.05f);
        FlagBannerComp->SetVisibility(bShowFlag);
        if (bShowFlag && FlagMID)
        {
            const FLinearColor BannerCol(
                FMath::Clamp(RC.R * 0.82f, 0.06f, 0.88f),
                FMath::Clamp(RC.G * 0.82f, 0.06f, 0.88f),
                FMath::Clamp(RC.B * 0.82f, 0.06f, 0.88f),
                1.f);
            FlagMID->SetVectorParameterValue(TEXT("Color"), BannerCol);
            FlagMID->SetVectorParameterValue(TEXT("FactionColor"), BannerCol);
            FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.92f);
        }
        // Subtle banner scale feedback while being captured
        if (bShowFlag)
        {
            const float HoistAlpha = (OwnerTeam >= 0) ? 1.f : FMath::Lerp(0.45f, 1.f, ClampedProg);
            FlagBannerComp->SetRelativeScale3D(FVector(1.30f * HoistAlpha, 0.016f, 0.76f * HoistAlpha));
        }
    }
}
