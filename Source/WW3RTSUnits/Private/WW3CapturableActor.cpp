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
        const float S = TargetSpan / RefDim;
        const float BottomZ = ((float)B.Origin.Z - (float)B.BoxExtent.Z) * S;
        StructureMeshComp->SetRelativeScale3D(FVector(S));
        StructureMeshComp->SetRelativeLocation(FVector(-(float)B.Origin.X * S, -(float)B.Origin.Y * S, -BottomZ));
    }

    // Crisp CoH3 hairline tactical ground capture ring
    if (RingPlaneMesh)
    {
        CaptureRingComp->SetStaticMesh(RingPlaneMesh);
        CaptureRingComp->SetRelativeLocation(FVector(0.f, 0.f, 7.f));
        CaptureRingComp->SetRelativeScale3D(FVector(8.2f, 8.2f, 1.f));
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
    if (RingMID)
    {
        FLinearColor RC = (OwnerTeam >= 0) ? OwnerColor : FLinearColor(0.85f, 0.80f, 0.55f, 0.55f);
        if (CaptureProgress01 > 0.01f)
        {
            RC = FLinearColor::LerpUsingHSV(RC, FLinearColor(1.f, 0.84f, 0.18f, 0.90f), CaptureProgress01);
        }
        RC.A = (OwnerTeam >= 0 || CaptureProgress01 > 0.01f) ? 0.82f : 0.45f;
        RingMID->SetVectorParameterValue(TEXT("Color"), RC);
    }
}
