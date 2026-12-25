#include "WW3CapturableActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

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

    CaptureRingComp = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CaptureRing"));
    CaptureRingComp->SetupAttachment(Root);
    CaptureRingComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CaptureRingComp->SetCastShadow(false);
}

void AWW3CapturableActor::InitSite(EWW3CapturableKind InKind, int32 InSiteId, UStaticMesh* StructureMesh, UStaticMesh* RingMesh, UMaterialInterface* BaseMat)
{
    Kind = InKind;
    SiteId = InSiteId;

    if (StructureMesh)
    {
        StructureMeshComp->SetStaticMesh(StructureMesh);
        // Scale distinct silhouettes per capturable type if using fallback shape
        const FBoxSphereBounds B = StructureMesh->GetBounds();
        const float MaxExtent = FMath::Max3(B.BoxExtent.X, B.BoxExtent.Y, B.BoxExtent.Z);
        if (MaxExtent < 100.f) // engine basic shape fallback
        {
            switch (Kind)
            {
                case EWW3CapturableKind::OilDerrick:    StructureMeshComp->SetRelativeScale3D(FVector(2.2f, 2.2f, 5.8f)); break;
                case EWW3CapturableKind::Quarry:        StructureMeshComp->SetRelativeScale3D(FVector(5.2f, 4.4f, 1.8f)); break;
                case EWW3CapturableKind::Mine:          StructureMeshComp->SetRelativeScale3D(FVector(4.4f, 3.8f, 2.8f)); break;
                case EWW3CapturableKind::PowerPlant:    StructureMeshComp->SetRelativeScale3D(FVector(4.8f, 3.6f, 3.6f)); break;
                case EWW3CapturableKind::FieldHospital: StructureMeshComp->SetRelativeScale3D(FVector(5.0f, 3.4f, 2.4f)); break;
            }
            StructureMeshComp->SetRelativeLocation(FVector(0.f, 0.f, StructureMeshComp->GetRelativeScale3D().Z * 50.f));
        }
        else
        {
            const float TargetH = 380.f;
            const float S = TargetH / FMath::Max(B.BoxExtent.Z * 2.f, 1.f);
            StructureMeshComp->SetRelativeScale3D(FVector(S));
            StructureMeshComp->SetRelativeLocation(FVector(0.f, 0.f, -B.Origin.Z * S + B.BoxExtent.Z * S));
        }
    }

    if (RingMesh)
    {
        FlagBannerComp->SetStaticMesh(RingMesh);
        FlagBannerComp->SetRelativeLocation(FVector(0.f, 0.f, 560.f));
        FlagBannerComp->SetRelativeScale3D(FVector(1.6f, 0.15f, 1.1f));

        CaptureRingComp->SetStaticMesh(RingMesh);
        CaptureRingComp->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        CaptureRingComp->SetRelativeScale3D(FVector(14.f, 14.f, 0.04f));
    }

    if (BaseMat)
    {
        BodyMID = UMaterialInstanceDynamic::Create(BaseMat, this);
        FlagMID = UMaterialInstanceDynamic::Create(BaseMat, this);
        RingMID = UMaterialInstanceDynamic::Create(BaseMat, this);

        FLinearColor StructTint(0.42f, 0.40f, 0.36f, 1.f);
        if (Kind == EWW3CapturableKind::FieldHospital) StructTint = FLinearColor(0.82f, 0.84f, 0.85f, 1.f);
        else if (Kind == EWW3CapturableKind::OilDerrick) StructTint = FLinearColor(0.22f, 0.22f, 0.24f, 1.f);
        else if (Kind == EWW3CapturableKind::PowerPlant) StructTint = FLinearColor(0.32f, 0.42f, 0.52f, 1.f);

        BodyMID->SetVectorParameterValue(TEXT("BaseColor"), StructTint);
        BodyMID->SetVectorParameterValue(TEXT("Color"), StructTint);
        StructureMeshComp->SetMaterial(0, BodyMID);

        FlagBannerComp->SetMaterial(0, FlagMID);
        CaptureRingComp->SetMaterial(0, RingMID);
    }

    UpdateVisualOwner(-1, FLinearColor(0.65f, 0.65f, 0.65f, 1.f), 0.f);
}

void AWW3CapturableActor::UpdateVisualOwner(int32 NewOwnerTeam, const FLinearColor& OwnerColor, float CaptureProgress01)
{
    OwnerTeam = NewOwnerTeam;
    const FLinearColor C = (OwnerTeam >= 0) ? OwnerColor : FLinearColor(0.75f, 0.72f, 0.62f, 1.f);
    if (FlagMID)
    {
        FlagMID->SetVectorParameterValue(TEXT("BaseColor"), C);
        FlagMID->SetVectorParameterValue(TEXT("Color"), C);
    }
    if (RingMID)
    {
        const FLinearColor RC = (CaptureProgress01 > 0.01f) ? FLinearColor::LerpUsingHSV(C, FLinearColor(1.f, 0.85f, 0.2f, 1.f), CaptureProgress01) : C * 0.65f;
        RingMID->SetVectorParameterValue(TEXT("BaseColor"), RC);
        RingMID->SetVectorParameterValue(TEXT("Color"), RC);
    }
}
