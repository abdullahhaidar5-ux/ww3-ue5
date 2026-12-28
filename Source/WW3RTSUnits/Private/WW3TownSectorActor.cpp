#include "WW3TownSectorActor.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3ScaleTable.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"

namespace
{
    TWeakObjectPtr<UStaticMesh> GCachedTownCubeMesh;
    TWeakObjectPtr<UStaticMesh> GCachedTownCylinderMesh;
    TWeakObjectPtr<UStaticMesh> GCachedTownPlaneMesh;
    TWeakObjectPtr<UStaticMesh> GCachedTownWavingFlagMesh;
    TWeakObjectPtr<UMaterialInterface> GCachedTownFallbackMat;
    TWeakObjectPtr<UMaterialInterface> GCachedTownFlagBaseMat;
    TMap<FString, TWeakObjectPtr<UTexture2D>> GCachedTownFlagTextures;
    bool GAttemptedTownFallbackAssets = false;

    void EnsureTownFallbackAssets()
    {
        if (GAttemptedTownFallbackAssets)
        {
            return;
        }
        GAttemptedTownFallbackAssets = true;
        GCachedTownCubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedTownCylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedTownPlaneMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        UStaticMesh* Wave7Flag = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner.SM_WW3_Prop_WavingFlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Wave7Flag)
        {
            Wave7Flag = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Wave7/SM_WW3_Prop_WavingFlagBanner/StaticMeshes/SM_WW3_Prop_WavingFlagBanner.SM_WW3_Prop_WavingFlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        GCachedTownWavingFlagMesh = Wave7Flag;
        GCachedTownFlagBaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_FlagBanner.M_WW3_FlagBanner"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedTownFallbackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_MilContainer.M_WW3_CoH3_MilContainer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!GCachedTownFallbackMat.IsValid())
        {
            GCachedTownFallbackMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"), nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        if (!GCachedTownFlagBaseMat.IsValid())
        {
            GCachedTownFlagBaseMat = GCachedTownFallbackMat;
        }
    }

    UTexture2D* LoadCachedTownFlagTexture(const FString& NationCode)
    {
        const FString Code = NationCode.ToUpper().TrimStartAndEnd();
        if (Code.IsEmpty()) return nullptr;
        if (const TWeakObjectPtr<UTexture2D>* Found = GCachedTownFlagTextures.Find(Code))
        {
            return Found->Get();
        }
        const FString TexPath = FWW3FactionVisualRegistry::ResolveFlagTexturePath(FName(*Code));
        if (TexPath.IsEmpty()) return nullptr;
        UTexture2D* Tex = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("%s.T_Flag_%s"), *TexPath, *Code), nullptr, LOAD_NoWarn | LOAD_Quiet);
        GCachedTownFlagTextures.Add(Code, Tex);
        return Tex;
    }

    float PlaceNormalizedMesh(UStaticMeshComponent* Comp, UStaticMesh* Mesh, float TargetSpanUU,
                              const FVector& OffsetUU, const FRotator& Rotation = FRotator::ZeroRotator)
    {
        if (!Comp || !Mesh)
        {
            return 280.f;
        }

        Comp->SetStaticMesh(Mesh);
        const FBoxSphereBounds Bounds = Mesh->GetBounds();
        const float MaxHoriz = FMath::Max3<float>(static_cast<float>(Bounds.BoxExtent.X) * 2.f,
                                                  static_cast<float>(Bounds.BoxExtent.Y) * 2.f, 1.f);
        const float HeightZ  = FMath::Max<float>(static_cast<float>(Bounds.BoxExtent.Z) * 2.f, 1.f);
        const float RefDim   = FMath::Max(MaxHoriz, HeightZ * 0.85f);
        const float Scale    = TargetSpanUU / RefDim;
        const float BottomZ  = (static_cast<float>(Bounds.Origin.Z) - static_cast<float>(Bounds.BoxExtent.Z)) * Scale;

        Comp->SetRelativeScale3D(FVector(Scale));
        Comp->SetRelativeRotation(Rotation);
        Comp->SetRelativeLocation(FVector(OffsetUU.X - static_cast<float>(Bounds.Origin.X) * Scale,
                                          OffsetUU.Y - static_cast<float>(Bounds.Origin.Y) * Scale,
                                          OffsetUU.Z - BottomZ));
        return FMath::Clamp(HeightZ * Scale + OffsetUU.Z, 320.f, 1400.f);
    }
}

AWW3TownSectorActor::AWW3TownSectorActor()
{
    PrimaryActorTick.bCanEverTick = false;

    Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);

    CoreOutpostMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CoreOutpostMesh"));
    CoreOutpostMesh->SetupAttachment(Root);
    CoreOutpostMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    CoreOutpostMesh->SetCastShadow(true);

    Tier2WingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tier2WingMesh"));
    Tier2WingMesh->SetupAttachment(Root);
    Tier2WingMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Tier2WingMesh->SetCastShadow(true);
    Tier2WingMesh->SetVisibility(false);

    Tier3FortressMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Tier3FortressMesh"));
    Tier3FortressMesh->SetupAttachment(Root);
    Tier3FortressMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Tier3FortressMesh->SetCastShadow(true);
    Tier3FortressMesh->SetVisibility(false);

    FlagPoleMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagPoleMesh"));
    FlagPoleMesh->SetupAttachment(Root);
    FlagPoleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FlagPoleMesh->SetCastShadow(false);

    FlagBannerMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("FlagBannerMesh"));
    FlagBannerMesh->SetupAttachment(Root);
    FlagBannerMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    FlagBannerMesh->SetCastShadow(false);
    FlagBannerMesh->SetVisibility(false);

    CaptureRingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CaptureRingMesh"));
    CaptureRingMesh->SetupAttachment(Root);
    CaptureRingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CaptureRingMesh->SetCastShadow(false);
}

void AWW3TownSectorActor::InitTown(int32 InTownId, const FString& InDisplayName,
                                   UStaticMesh* OutpostMesh, UStaticMesh* TownAdditionMesh, UStaticMesh* FortificationMesh,
                                   UStaticMesh* RingMesh, UMaterialInterface* FlagBaseMat, UMaterialInterface* RingBaseMat)
{
    EnsureTownFallbackAssets();

    TownId = InTownId;
    DisplayName = InDisplayName;

    UStaticMesh* ResolvedOutpost   = OutpostMesh       ? OutpostMesh       : GCachedTownCubeMesh.Get();
    UStaticMesh* ResolvedTier2     = TownAdditionMesh  ? TownAdditionMesh  : ResolvedOutpost;
    UStaticMesh* ResolvedTier3     = FortificationMesh ? FortificationMesh : ResolvedOutpost;
    UStaticMesh* ResolvedRing      = RingMesh          ? RingMesh          : GCachedTownPlaneMesh.Get();
    UMaterialInterface* ResolvedFlagMat = GCachedTownFlagBaseMat.IsValid() ? GCachedTownFlagBaseMat.Get() : (FlagBaseMat ? FlagBaseMat : GCachedTownFallbackMat.Get());
    UMaterialInterface* ResolvedRingMat = RingBaseMat  ? RingBaseMat       : GCachedTownFallbackMat.Get();

    // Authoritative CoH town hub footprints from FWW3ScaleTable (1480 / 1960 / 2480 cm)
    const float Tier1SizeCm = FWW3ScaleTable::ResolveTownSizeCm(EWW3TownTier::Outpost);
    const float Tier2SizeCm = FWW3ScaleTable::ResolveTownSizeCm(EWW3TownTier::LogisticsTown);
    const float Tier3SizeCm = FWW3ScaleTable::ResolveTownSizeCm(EWW3TownTier::RegionalHub);

    // Tier 1 core outpost centered at sector origin
    const float CoreTopZ = PlaceNormalizedMesh(CoreOutpostMesh, ResolvedOutpost, Tier1SizeCm, FVector::ZeroVector);

    // Tier 2 logistics wing positioned neatly beside the core compound to expand footprint to Tier2SizeCm
    PlaceNormalizedMesh(Tier2WingMesh, ResolvedTier2, Tier2SizeCm * 0.56f, FVector(Tier1SizeCm * 0.52f, -Tier1SizeCm * 0.28f, 0.f), FRotator(0.f, 16.f, 0.f));
    Tier2WingMesh->SetVisibility(false);

    // Tier 3 elevated regional hub bunker/fortification expanding footprint to Tier3SizeCm
    PlaceNormalizedMesh(Tier3FortressMesh, ResolvedTier3, Tier3SizeCm * 0.54f, FVector(-Tier1SizeCm * 0.48f, Tier1SizeCm * 0.34f, 24.f), FRotator(0.f, -14.f, 0.f));
    Tier3FortressMesh->SetVisibility(false);

    // Flagpole + faction banner rising cleanly above the outpost roofline
    const float PoleHeightUU = FMath::Clamp(CoreTopZ + 220.f, 680.f, 1550.f);
    const FVector PoleBase(Tier1SizeCm * 0.34f, Tier1SizeCm * 0.34f, 0.f);
    if (FlagPoleMesh && GCachedTownCylinderMesh.IsValid())
    {
        FlagPoleMesh->SetStaticMesh(GCachedTownCylinderMesh.Get());
        FlagPoleMesh->SetRelativeLocation(FVector(PoleBase.X, PoleBase.Y, PoleHeightUU * 0.5f));
        FlagPoleMesh->SetRelativeScale3D(FVector(0.10f, 0.10f, PoleHeightUU / 100.f));
    }

    if (FlagBannerMesh && (GCachedTownWavingFlagMesh.IsValid() || GCachedTownPlaneMesh.IsValid()))
    {
        bUsingWave7FlagMesh = GCachedTownWavingFlagMesh.IsValid();
        UStaticMesh* BannerMesh = bUsingWave7FlagMesh ? GCachedTownWavingFlagMesh.Get() : GCachedTownPlaneMesh.Get();
        FlagBannerMesh->SetStaticMesh(BannerMesh);
        FlagBannerMesh->SetRelativeLocation(FVector(PoleBase.X + 78.f, PoleBase.Y, PoleHeightUU - 48.f));
        FlagBannerMesh->SetRelativeRotation(bUsingWave7FlagMesh ? FRotator(0.f, 12.f, 0.f) : FRotator(0.f, 12.f, 90.f));
        FlagBannerMesh->SetRelativeScale3D(bUsingWave7FlagMesh ? FVector(1.20f, 1.20f, 1.20f) : FVector(1.56f, 0.96f, 1.f));
        if (ResolvedFlagMat)
        {
            FlagMID = UMaterialInstanceDynamic::Create(ResolvedFlagMat, this);
            if (FlagMID)
            {
                FlagMID->SetScalarParameterValue(TEXT("WindStrength"), 1.0f);
                FlagMID->SetScalarParameterValue(TEXT("WindSpeed"), 2.1f);
                FlagMID->SetScalarParameterValue(TEXT("TimeOffset"), static_cast<float>(TownId) * 0.61f);
            }
            FlagBannerMesh->SetMaterial(0, FlagMID);
        }
        FlagBannerMesh->SetVisibility(false);
    }

    // Tactical ground capture ring
    if (CaptureRingMesh && ResolvedRing)
    {
        CaptureRingMesh->SetStaticMesh(ResolvedRing);
        CaptureRingMesh->SetRelativeLocation(FVector(0.f, 0.f, 8.f));
        const float InitRingScale = Tier1SizeCm / 92.f;
        CaptureRingMesh->SetRelativeScale3D(FVector(InitRingScale, InitRingScale, 1.f));
        if (ResolvedRingMat)
        {
            RingMID = UMaterialInstanceDynamic::Create(ResolvedRingMat, this);
            CaptureRingMesh->SetMaterial(0, RingMID);
        }
        CaptureRingMesh->SetVisibility(true);
    }

    SyncTownVisuals(-1, FLinearColor(0.82f, 0.78f, 0.56f, 0.65f), EWW3TownTier::Outpost, 0.f, false, false);
}

void AWW3TownSectorActor::SyncTownVisuals(int32 NewOwnerTeam, const FLinearColor& OwnerColor, EWW3TownTier NewTier,
                                          float CaptureProgress01, bool bUpgrading, bool bRazed)
{
    OwnerTeam = NewOwnerTeam;
    CurrentTier = NewTier;

    const float ClampedProg = FMath::Clamp(CaptureProgress01, 0.f, 1.f);
    const uint8 TierValue = static_cast<uint8>(NewTier);

    if (CoreOutpostMesh)
    {
        CoreOutpostMesh->SetVisibility(true);
    }
    if (Tier2WingMesh)
    {
        Tier2WingMesh->SetVisibility(!bRazed && TierValue >= static_cast<uint8>(EWW3TownTier::LogisticsTown));
    }
    if (Tier3FortressMesh)
    {
        Tier3FortressMesh->SetVisibility(!bRazed && TierValue >= static_cast<uint8>(EWW3TownTier::RegionalHub));
    }

    // Determine effective faction/state color
    FLinearColor EffectiveColor = (OwnerTeam >= 0) ? OwnerColor : FLinearColor(0.84f, 0.78f, 0.54f, 0.62f);
    if (bRazed)
    {
        EffectiveColor = FLinearColor(0.32f, 0.20f, 0.16f, 0.36f);
    }
    else if (ClampedProg > 0.01f)
    {
        EffectiveColor = FLinearColor::LerpUsingHSV(EffectiveColor, FLinearColor(1.f, 0.86f, 0.20f, 0.92f), ClampedProg);
    }
    else if (bUpgrading)
    {
        EffectiveColor = FLinearColor::LerpUsingHSV(EffectiveColor, FLinearColor(0.30f, 0.90f, 1.f, 0.92f), 0.35f);
    }

    // Flagpole & faction banner feedback
    if (FlagPoleMesh)
    {
        FlagPoleMesh->SetVisibility(!bRazed);
    }
    if (FlagBannerMesh)
    {
        const bool bShowBanner = !bRazed && (OwnerTeam >= 0 || ClampedProg > 0.05f);
        FlagBannerMesh->SetVisibility(bShowBanner);
        if (bShowBanner)
        {
            const float TierScale = (TierValue >= 3) ? 1.32f : ((TierValue == 2) ? 1.15f : 1.0f);
            const float HoistAlpha = (OwnerTeam >= 0) ? 1.f : FMath::Lerp(0.45f, 1.f, ClampedProg);
            FlagBannerMesh->SetRelativeScale3D(bUsingWave7FlagMesh
                ? FVector(1.20f * TierScale * HoistAlpha, 1.20f * TierScale * HoistAlpha, 1.20f * TierScale * HoistAlpha)
                : FVector(1.56f * TierScale * HoistAlpha, 0.96f * TierScale * HoistAlpha, 1.f));

            if (FlagMID)
            {
                if (OwnerTeam >= 0 && bHasBoundFlagTexture && !bRazed)
                {
                    FlagMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor::White);
                    FlagMID->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::White);
                    FlagMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
                    FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.f);
                }
                else
                {
                    const FLinearColor NeutralCol(0.76f, 0.72f, 0.62f, 1.f);
                    const FLinearColor BannerCol = (OwnerTeam >= 0)
                        ? FLinearColor(
                            FMath::Clamp(EffectiveColor.R * 0.88f, 0.06f, 0.92f),
                            FMath::Clamp(EffectiveColor.G * 0.88f, 0.06f, 0.92f),
                            FMath::Clamp(EffectiveColor.B * 0.88f, 0.06f, 0.92f),
                            1.f)
                        : NeutralCol;
                    FlagMID->SetVectorParameterValue(TEXT("FactionColor"), BannerCol);
                    FlagMID->SetVectorParameterValue(TEXT("TintColor"), BannerCol);
                    FlagMID->SetVectorParameterValue(TEXT("Color"), BannerCol);
                    FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), (OwnerTeam >= 0) ? 0.85f : 0.45f);
                }
            }
        }
    }

    // Ground capture ring scaling & color feedback
    if (CaptureRingMesh)
    {
        const float TierSpanCm = FWW3ScaleTable::ResolveTownSizeCm(NewTier);
        const float BaseRingScale = bRazed
            ? (FWW3ScaleTable::TownTier1SizeCm * 0.0085f)
            : (TierSpanCm / 92.f);
        const float PulseMult = 1.f + 0.08f * ClampedProg + (bUpgrading ? 0.05f : 0.f);
        const float FinalRingScale = BaseRingScale * PulseMult;
        CaptureRingMesh->SetRelativeScale3D(FVector(FinalRingScale, FinalRingScale, 1.f));

        if (RingMID)
        {
            FLinearColor RingCol = EffectiveColor;
            RingCol.A = bRazed ? 0.30f : ((OwnerTeam >= 0 || ClampedProg > 0.01f || bUpgrading) ? 0.86f : 0.50f);
            RingMID->SetVectorParameterValue(TEXT("Color"), RingCol);
            RingMID->SetVectorParameterValue(TEXT("FactionColor"), RingCol);
            RingMID->SetScalarParameterValue(TEXT("FactionTintStrength"), bRazed ? 0.35f : 0.85f);
        }
    }
}

void AWW3TownSectorActor::SetOwnerNationCode(const FString& InNationCode)
{
    OwnerNationCode = InNationCode.ToUpper().TrimStartAndEnd();
    bHasBoundFlagTexture = false;
    if (!FlagMID) return;

    if (OwnerNationCode.IsEmpty())
    {
        const FLinearColor NeutralCol(0.76f, 0.72f, 0.62f, 1.f);
        FlagMID->SetVectorParameterValue(TEXT("FactionColor"), NeutralCol);
        FlagMID->SetVectorParameterValue(TEXT("Color"), NeutralCol);
        FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.45f);
        return;
    }

    if (UTexture2D* FlagTex = LoadCachedTownFlagTexture(OwnerNationCode))
    {
        FlagMID->SetTextureParameterValue(TEXT("FlagTexture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("Texture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("BaseTexture"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("Albedo"), FlagTex);
        FlagMID->SetTextureParameterValue(TEXT("MainTex"), FlagTex);
        FlagMID->SetVectorParameterValue(TEXT("FactionColor"), FLinearColor::White);
        FlagMID->SetVectorParameterValue(TEXT("TintColor"), FLinearColor::White);
        FlagMID->SetVectorParameterValue(TEXT("Color"), FLinearColor::White);
        FlagMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.f);
        bHasBoundFlagTexture = true;
    }
}
