#include "WW3CapturableActor.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3ScaleTable.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
    TWeakObjectPtr<UStaticMesh> GCachedFlagBannerMesh;
    TWeakObjectPtr<UMaterialInterface> GCachedFlagBaseMat;
    TMap<FString, TWeakObjectPtr<UTexture2D>> GCachedFlagTextures;
    bool GAttemptedFlagAssets = false;
    bool GCachedIsWave7FlagMesh = false;

    void GetCachedFlagAssets(UStaticMesh*& OutMesh, UMaterialInterface*& OutMat, bool& bOutIsWave7Mesh)
    {
        if (!GAttemptedFlagAssets)
        {
            GAttemptedFlagAssets = true;
            UStaticMesh* Wave7Flag = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner.SM_WW3_Prop_WavingFlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            if (!Wave7Flag)
            {
                Wave7Flag = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner/StaticMeshes/SM_WW3_Prop_WavingFlagBanner.SM_WW3_Prop_WavingFlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            }
            if (Wave7Flag)
            {
                GCachedFlagBannerMesh = Wave7Flag;
                GCachedIsWave7FlagMesh = true;
            }
            else
            {
                GCachedFlagBannerMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"), nullptr, LOAD_NoWarn | LOAD_Quiet);
                GCachedIsWave7FlagMesh = false;
            }
            GCachedFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_FlagBanner.M_WW3_FlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            if (!GCachedFlagBaseMat.IsValid())
            {
                GCachedFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_MilContainer.M_WW3_CoH3_MilContainer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            }
            if (!GCachedFlagBaseMat.IsValid())
            {
                GCachedFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            }
        }
        OutMesh = GCachedFlagBannerMesh.Get();
        OutMat  = GCachedFlagBaseMat.Get();
        bOutIsWave7Mesh = GCachedIsWave7FlagMesh;
    }

    UTexture2D* LoadCachedFlagTexture(const FString& NationCode)
    {
        const FString Code = NationCode.ToUpper().TrimStartAndEnd();
        if (Code.IsEmpty()) return nullptr;
        if (const TWeakObjectPtr<UTexture2D>* Found = GCachedFlagTextures.Find(Code))
        {
            return Found->Get();
        }
        const FString TexPath = FWW3FactionVisualRegistry::ResolveFlagTexturePath(FName(*Code));
        if (TexPath.IsEmpty()) return nullptr;
        const FString ShortN = Code;
        UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.T_Flag_%s"), *TexPath, *ShortN), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedFlagTextures.Add(Code, Tex);
        return Tex;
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

    const float TargetSpan = FWW3ScaleTable::ResolveCapturableSizeCm(Kind);
    float StructTopZ = 520.f;
    float StructSpan = TargetSpan;
    if (StructureMesh)
    {
        StructureMeshComp->SetStaticMesh(StructureMesh);
        // Preserve authentic PBR materials on imported 3D structure meshes and normalize against authoritative FWW3ScaleTable CoH proportions.
        const FBoxSphereBounds B = StructureMesh->GetBounds();
        const float MaxHoriz = FMath::Max3<float>((float)B.BoxExtent.X * 2.f, (float)B.BoxExtent.Y * 2.f, 1.f);
        const float HeightZ  = FMath::Max<float>((float)B.BoxExtent.Z * 2.f, 1.f);
        const float RefDim   = FMath::Max(MaxHoriz, HeightZ * 0.85f);
        const float S = TargetSpan / RefDim;
        const float BottomZ = ((float)B.Origin.Z - (float)B.BoxExtent.Z) * S;
        StructTopZ = FMath::Clamp(HeightZ * S, 360.f, 1180.f);
        StructureMeshComp->SetRelativeScale3D(FVector(S));
        StructureMeshComp->SetRelativeLocation(FVector(-(float)B.Origin.X * S, -(float)B.Origin.Y * S, -BottomZ));
    }

    // Waving 3D cloth faction flag mounted cleanly beside the structure crown (real nation flag texture!)
    UStaticMesh* FlagMesh = nullptr;
    UMaterialInterface* FlagMat = nullptr;
    GetCachedFlagAssets(FlagMesh, FlagMat, bUsingWave7FlagMesh);
    if (FlagBannerComp && FlagMesh)
    {
        FlagBannerComp->SetStaticMesh(FlagMesh);
        FlagBannerComp->SetRelativeLocation(FVector(StructSpan * 0.34f, -StructSpan * 0.34f, StructTopZ + 48.f));
        FlagBannerComp->SetRelativeRotation(bUsingWave7FlagMesh ? FRotator(0.f, 18.f, 0.f) : FRotator(0.f, 18.f, 90.f));
        FlagBannerComp->SetRelativeScale3D(bUsingWave7FlagMesh ? FVector(1.10f, 1.10f, 1.10f) : FVector(1.38f, 0.86f, 1.f));
        if (FlagMat)
        {
            FlagMID = UMaterialInstanceDynamic::Create(FlagMat, this);
            if (FlagMID)
            {
                FlagMID->SetScalarParameterValue(TEXT("WindStrength"), 1.0f);
                FlagMID->SetScalarParameterValue(TEXT("WindSpeed"), 2.2f);
                FlagMID->SetScalarParameterValue(TEXT("TimeOffset"), static_cast<float>(SiteId) * 0.73f);
            }
            FlagBannerComp->SetMaterial(0, FlagMID);
        }
        FlagBannerComp->SetVisibility(false);
    }

    // Crisp CoH3 hairline tactical ground capture ring sized proportionally to site footprint
    if (RingPlaneMesh)
    {
        CaptureRingComp->SetStaticMesh(RingPlaneMesh);
        CaptureRingComp->SetRelativeLocation(FVector(0.f, 0.f, 6.f));
        const float RingScale = FMath::Clamp(StructSpan / 78.f, 12.5f, 18.5f);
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
            if (OwnerTeam >= 0 && bHasBoundFlagTexture)
            {
                FlagMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
                FlagMID->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::White);
                FlagMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor::White);
                FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.f);
            }
            else
            {
                const FLinearColor NeutralCol(0.76f, 0.72f, 0.62f, 1.f);
                const FLinearColor BannerCol = (OwnerTeam >= 0)
                    ? FLinearColor(FMath::Clamp(RC.R * 0.85f, 0.06f, 0.90f), FMath::Clamp(RC.G * 0.85f, 0.06f, 0.90f), FMath::Clamp(RC.B * 0.85f, 0.06f, 0.90f), 1.f)
                    : NeutralCol;
                FlagMID->SetVectorParameterValue(TEXT("Color"), BannerCol);
                FlagMID->SetVectorParameterValue(TEXT("TintColor"), BannerCol);
                FlagMID->SetVectorParameterValue(TEXT("FactionColor"), BannerCol);
                FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), (OwnerTeam >= 0) ? 0.92f : 0.45f);
            }
        }
        // Subtle banner hoist scale feedback while being captured
        if (bShowFlag)
        {
            const float HoistAlpha = (OwnerTeam >= 0) ? 1.f : FMath::Lerp(0.45f, 1.f, ClampedProg);
            FlagBannerComp->SetRelativeScale3D(bUsingWave7FlagMesh
                ? FVector(1.10f * HoistAlpha, 1.10f * HoistAlpha, 1.10f * HoistAlpha)
                : FVector(1.38f * HoistAlpha, 0.86f * HoistAlpha, 1.f));
        }
    }
}

void AWW3CapturableActor::SetOwnerNationCode(const FString& InNationCode)
{
    OwnerNationCode = InNationCode.ToUpper().TrimStartAndEnd();
    bHasBoundFlagTexture = false;
    if (!FlagMID) return;

    if (OwnerNationCode.IsEmpty())
    {
        const FLinearColor NeutralCol(0.76f, 0.72f, 0.62f, 1.f);
        FlagMID->SetVectorParameterValue(TEXT("Color"), NeutralCol);
        FlagMID->SetVectorParameterValue(TEXT("FactionColor"), NeutralCol);
        FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.45f);
        return;
    }

    if (UTexture2D* FlagTex = LoadCachedFlagTexture(OwnerNationCode))
    {
        FlagMID->SetTextureParameterValue(TEXT("FlagTexture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("Texture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("BaseTexture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("Albedo"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("MainTex"), FlagTex);
        FlagMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
        FlagMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor::White);
        FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.f);
        bHasBoundFlagTexture = true;
    }
}
