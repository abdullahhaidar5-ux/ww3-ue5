#include "WW3MapAuthoring.h"
#include "WW3FeatureGate.h"
#include "Components/ArrowComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"

namespace
{
    bool IsPointInLocalPolygon(const TArray<FVector2D>& Poly, const FVector2D& Pt)
    {
        const int32 N = Poly.Num();
        if (N < 3)
        {
            return false;
        }
        bool bInside = false;
        for (int32 i = 0, j = N - 1; i < N; j = i++)
        {
            const FVector2D& A = Poly[i];
            const FVector2D& B = Poly[j];
            const bool bIntersects = ((A.Y > Pt.Y) != (B.Y > Pt.Y)) &&
                (Pt.X < (B.X - A.X) * (Pt.Y - A.Y) / FMath::Max(FMath::Abs(B.Y - A.Y), KINDA_SMALL_NUMBER) * ((B.Y > A.Y) ? 1.0 : -1.0) + A.X);
            if (bIntersects)
            {
                bInside = !bInside;
            }
        }
        return bInside;
    }

    bool DoesSegmentTouchCircle2D(const FVector2D& A, const FVector2D& B, const FVector2D& C, float R)
    {
        const FVector2D AB = B - A;
        const double LenSq = AB.SizeSquared();
        double T = 0.0;
        if (LenSq > KINDA_SMALL_NUMBER)
        {
            T = FMath::Clamp(FVector2D::DotProduct(C - A, AB) / LenSq, 0.0, 1.0);
        }
        const FVector2D Closest = A + AB * T;
        return FVector2D::DistSquared(Closest, C) <= (static_cast<double>(R) * static_cast<double>(R));
    }

    bool DoesShapeOverlapCircle2D(const AActor* Owner, EWW3SectorShape Shape, const FVector& BoxExtent,
                                  const TArray<FVector2D>& PolyLocal, const FVector& CenterWorld, float RadiusUU)
    {
        if (!Owner)
        {
            return false;
        }
        const FVector Local3 = Owner->GetActorTransform().InverseTransformPositionNoScale(CenterWorld);
        const FVector2D LocalPt(Local3.X, Local3.Y);
        const float Pad = FMath::Max(0.f, RadiusUU);

        if (Shape == EWW3SectorShape::Polygon && PolyLocal.Num() >= 3)
        {
            if (IsPointInLocalPolygon(PolyLocal, LocalPt))
            {
                return true;
            }
            if (Pad > 0.f)
            {
                for (int32 i = 0, j = PolyLocal.Num() - 1; i < PolyLocal.Num(); j = i++)
                {
                    if (DoesSegmentTouchCircle2D(PolyLocal[j], PolyLocal[i], LocalPt, Pad))
                    {
                        return true;
                    }
                }
            }
            return false;
        }

        const FVector Scale = Owner->GetActorScale3D().GetAbs();
        const float HalfX = FMath::Max(1.f, static_cast<float>(BoxExtent.X * Scale.X));
        const float HalfY = FMath::Max(1.f, static_cast<float>(BoxExtent.Y * Scale.Y));
        const float ClampedX = FMath::Clamp(static_cast<float>(LocalPt.X), -HalfX, HalfX);
        const float ClampedY = FMath::Clamp(static_cast<float>(LocalPt.Y), -HalfY, HalfY);
        const float DX = static_cast<float>(LocalPt.X) - ClampedX;
        const float DY = static_cast<float>(LocalPt.Y) - ClampedY;
        return (DX * DX + DY * DY) <= (Pad * Pad);
    }

    int32 GetBuiltinCoHPopCost(FName UnitKey, FName UnitClass, bool bIsBuilding)
    {
        if (bIsBuilding)
        {
            return 0;
        }

        const FString K = UnitKey.ToString().ToLower();
        const FString C = UnitClass.ToString().ToLower();

        // Key-specific CoH-style costs (rifle squad 6-8, AT 4, MG 5, light veh 6-8, IFV 10, MBT 14-16, heli 12)
        if (K == TEXT("at") || K == TEXT("atk") || K == TEXT("fpvt"))            return 4;
        if (K == TEXT("mg") || K == TEXT("hmg") || K == TEXT("mortar"))          return 5;
        if (K == TEXT("inf") || K == TEXT("guer") || K == TEXT("recon") ||
            K == TEXT("sapper") || K == TEXT("medic") || K == TEXT("spy") ||
            K == TEXT("hacker") || K == TEXT("commissar") || K == TEXT("saka") ||
            K == TEXT("officer") || K == TEXT("hero") || K == TEXT("cleric"))    return 6;
        if (K == TEXT("champ"))                                                  return 8;

        if (K == TEXT("dozer") || K == TEXT("harv") || K == TEXT("ammot"))       return 4;
        if (K == TEXT("jeep") || K == TEXT("atgm"))                              return 6;
        if (K == TEXT("raidlead"))                                               return 8;

        if (K == TEXT("ifv") || K == TEXT("apc") || K == TEXT("aa") ||
            K == TEXT("dsam") || K == TEXT("ew") || K == TEXT("idome") ||
            K == TEXT("cbr"))                                                    return 10;
        if (K == TEXT("arty") || K == TEXT("darty") || K == TEXT("krb") ||
            K == TEXT("bmt"))                                                    return 12;
        if (K == TEXT("tank") || K == TEXT("dtank"))                             return 14;
        if (K == TEXT("super_tank") || K == TEXT("dreadnought"))                 return 16;

        if (K == TEXT("drone"))                                                  return 4;
        if (K == TEXT("tb2"))                                                    return 6;
        if (K == TEXT("heli") || K == TEXT("gunship") || K == TEXT("airlift"))   return 12;
        if (K == TEXT("jet"))                                                    return 14;

        if (K == TEXT("boat") || K == TEXT("fast") || K == TEXT("minel") ||
            K == TEXT("sweep") || K == TEXT("lander"))                           return 8;
        if (K == TEXT("sub") || K == TEXT("ship"))                               return 14;
        if (K == TEXT("carrier") || K == TEXT("drone_carrier"))                  return 18;

        // Class fallbacks
        if (C == TEXT("at"))                                                     return 4;
        if (C == TEXT("mg") || C == TEXT("mortar"))                              return 5;
        if (C == TEXT("inf") || C == TEXT("hero") || C == TEXT("hacker"))        return 6;
        if (C == TEXT("dozer") || C == TEXT("harv") || C == TEXT("ammot"))       return 4;
        if (C == TEXT("jeep") || C == TEXT("atgm"))                              return 6;
        if (C == TEXT("raidlead"))                                               return 8;
        if (C == TEXT("ifv") || C == TEXT("aa"))                                 return 10;
        if (C == TEXT("arty"))                                                   return 12;
        if (C == TEXT("tank"))                                                   return 14;
        if (C == TEXT("drone"))                                                  return 4;
        if (C == TEXT("heli"))                                                   return 12;
        if (C == TEXT("jet"))                                                    return 14;
        if (C == TEXT("boat"))                                                   return 8;
        if (C == TEXT("sub") || C == TEXT("ship"))                               return 14;
        return 6;
    }

    FString StripLevelNameToPackageKey(const FString& InPathOrName)
    {
        FString Clean = UWorld::RemovePIEPrefix(InPathOrName);
        Clean.TrimStartAndEndInline();
        int32 QIdx = INDEX_NONE;
        if (Clean.FindChar(TEXT('?'), QIdx))
        {
            Clean = Clean.Left(QIdx);
        }
        return FPackageName::GetShortName(Clean).ToLower();
    }
}

bool UWW3CuratedMapConfig::ShouldUseLegacyMaps()
{
#if WW3_CHANNEL < 2
    return FParse::Param(FCommandLine::Get(), TEXT("WW3LegacyMaps")) && UWW3FeatureGate::IsVisible(TEXT("LegacyMaps"));
#else
    return false;
#endif
}

void UWW3CuratedMapConfig::GetVisibleCuratedMaps(TArray<FWW3CuratedMapEntry>& OutMaps)
{
    GetCuratedMaps(OutMaps);
    OutMaps.RemoveAll([](const FWW3CuratedMapEntry& Entry) { return !UWW3FeatureGate::IsMapVisible(Entry.Id); });
}

void UWW3CuratedMapConfig::GetCuratedMaps(TArray<FWW3CuratedMapEntry>& OutMaps)
{
    OutMaps.Reset();
    const UWW3CuratedMapConfig* Cfg = GetDefault<UWW3CuratedMapConfig>();
    if (Cfg && Cfg->CuratedMaps.Num() > 0)
    {
        for (const FWW3CuratedMapEntry& Entry : Cfg->CuratedMaps)
        {
            if (!Entry.Id.IsNone() && !Entry.LevelPath.IsEmpty())
            {
                OutMaps.Add(Entry);
            }
        }
    }

    if (OutMaps.Num() == 0)
    {
        FWW3CuratedMapEntry DesertStorm;
        DesertStorm.Id = TEXT("DesertStorm");
        DesertStorm.DisplayName = TEXT("Desert Storm");
        DesertStorm.LevelPath = TEXT("/Game/Maps/Slice/L_DesertStorm");
        DesertStorm.Region = TEXT("Mideast");
        DesertStorm.Players = 2;
        OutMaps.Add(DesertStorm);
    }
}

bool UWW3CuratedMapConfig::FindCuratedMapByLevelPath(const FString& LevelPathOrMapName, FWW3CuratedMapEntry& OutEntry)
{
    const FString NeedleShort = StripLevelNameToPackageKey(LevelPathOrMapName);
    if (NeedleShort.IsEmpty())
    {
        return false;
    }
    TArray<FWW3CuratedMapEntry> Maps;
    GetCuratedMaps(Maps);
    for (const FWW3CuratedMapEntry& Entry : Maps)
    {
        const FString EntryShort = StripLevelNameToPackageKey(Entry.LevelPath);
        if (EntryShort == NeedleShort || Entry.LevelPath.Equals(LevelPathOrMapName, ESearchCase::IgnoreCase))
        {
            OutEntry = Entry;
            return true;
        }
    }
    return false;
}

bool UWW3CuratedMapConfig::FindCuratedMapById(FName MapId, FWW3CuratedMapEntry& OutEntry)
{
    if (MapId.IsNone())
    {
        return false;
    }
    TArray<FWW3CuratedMapEntry> Maps;
    GetCuratedMaps(Maps);
    for (const FWW3CuratedMapEntry& Entry : Maps)
    {
        if (Entry.Id == MapId)
        {
            OutEntry = Entry;
            return true;
        }
    }
    return false;
}

int32 UWW3CuratedMapConfig::GetDefaultPopCap()
{
    const UWW3CuratedMapConfig* Cfg = GetDefault<UWW3CuratedMapConfig>();
    return (Cfg && Cfg->DefaultPopCap > 0) ? Cfg->DefaultPopCap : 200;
}

int32 UWW3CuratedMapConfig::ResolvePopCost(FName UnitKey, FName UnitClass, bool bIsBuilding)
{
    if (bIsBuilding)
    {
        return 0;
    }
    if (const UWW3CuratedMapConfig* Cfg = GetDefault<UWW3CuratedMapConfig>())
    {
        for (const FWW3PopCostEntry& Entry : Cfg->PopCostByKey)
        {
            if (Entry.Key == UnitKey && Entry.PopCost >= 0)
            {
                return Entry.PopCost;
            }
        }
        for (const FWW3PopCostEntry& Entry : Cfg->PopCostByClass)
        {
            if (Entry.Key == UnitClass && Entry.PopCost >= 0)
            {
                return Entry.PopCost;
            }
        }
    }
    return GetBuiltinCoHPopCost(UnitKey, UnitClass, bIsBuilding);
}

// -----------------------------------------------------------------------------
// AWW3PlayerStartMarker
// -----------------------------------------------------------------------------
AWW3PlayerStartMarker::AWW3PlayerStartMarker()
{
    PrimaryActorTick.bCanEverTick = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    FacingArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("FacingArrow"));
    FacingArrow->SetupAttachment(SceneRoot);
    FacingArrow->SetArrowLength(420.f);
    FacingArrow->SetArrowSize(2.5f);
    FacingArrow->SetArrowColor(FLinearColor(FColor(64, 210, 255)));
    FacingArrow->bIsEditorOnly = true;
    FacingArrow->SetHiddenInGame(true);
}

void AWW3PlayerStartMarker::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (FacingArrow)
    {
        FacingArrow->SetArrowColor(FLinearColor((TeamIndex == 0) ? FColor(64, 210, 255) : FColor(255, 86, 68)));
        if (bOverrideHQFacing)
        {
            FacingArrow->SetWorldRotation(FRotator(0.f, HQFacingYawDeg, 0.f));
        }
        else
        {
            FacingArrow->SetRelativeRotation(FRotator::ZeroRotator);
        }
    }
}

float AWW3PlayerStartMarker::GetEffectiveHQFacingYaw() const
{
    return bOverrideHQFacing ? HQFacingYawDeg : static_cast<float>(GetActorRotation().Yaw);
}

// -----------------------------------------------------------------------------
// AWW3SectorVolume
// -----------------------------------------------------------------------------
AWW3SectorVolume::AWW3SectorVolume()
{
    PrimaryActorTick.bCanEverTick = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    BoundsBox = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundsBox"));
    BoundsBox->SetupAttachment(SceneRoot);
    BoundsBox->SetBoxExtent(BoxExtent);
    BoundsBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BoundsBox->SetHiddenInGame(true);
    BoundsBox->ShapeColor = FColor(235, 198, 72);
    BoundsBox->SetLineThickness(6.f);
}

void AWW3SectorVolume::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (BoundsBox)
    {
        BoundsBox->SetBoxExtent(BoxExtent);
        BoundsBox->ShapeColor = bVictoryPoint ? FColor(255, 180, 48) : FColor(96, 224, 152);
    }
}

bool AWW3SectorVolume::ContainsWorldPoint2D(const FVector& WorldPoint) const
{
    return DoesShapeOverlapCircle2D(this, Shape, BoxExtent, PolygonPointsLocal, WorldPoint, 0.f);
}

// -----------------------------------------------------------------------------
// AWW3CoverHint
// -----------------------------------------------------------------------------
AWW3CoverHint::AWW3CoverHint()
{
    PrimaryActorTick.bCanEverTick = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    HintBox = CreateDefaultSubobject<UBoxComponent>(TEXT("HintBox"));
    HintBox->SetupAttachment(SceneRoot);
    HintBox->SetBoxExtent(FVector(45.f, LengthUU * 0.5f, 80.f));
    HintBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    HintBox->SetHiddenInGame(true);
    HintBox->ShapeColor = FColor(72, 220, 108);

    NormalArrow = CreateDefaultSubobject<UArrowComponent>(TEXT("NormalArrow"));
    NormalArrow->SetupAttachment(SceneRoot);
    NormalArrow->SetArrowLength(180.f);
    NormalArrow->SetArrowSize(1.6f);
    NormalArrow->SetArrowColor(FLinearColor(FColor(72, 220, 108)));
    NormalArrow->bIsEditorOnly = true;
    NormalArrow->SetHiddenInGame(true);
}

void AWW3CoverHint::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (HintBox)
    {
        HintBox->SetBoxExtent(FVector(45.f, FMath::Max(30.f, LengthUU * 0.5f), 80.f));
        HintBox->ShapeColor = (CoverLevel == EWW3CoverLevel::Heavy || CoverLevel == EWW3CoverLevel::Dugout || CoverLevel == EWW3CoverLevel::Garrison)
            ? FColor(72, 220, 108)
            : FColor(242, 210, 64);
    }
    if (NormalArrow)
    {
        NormalArrow->SetArrowColor(FLinearColor(HintBox ? HintBox->ShapeColor : FColor(72, 220, 108)));
    }
}

FVector AWW3CoverHint::GetCoverNormal() const
{
    const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
    return Fwd.IsNearlyZero() ? FVector::ForwardVector : Fwd;
}

// -----------------------------------------------------------------------------
// AWW3NoBuildVolume
// -----------------------------------------------------------------------------
AWW3NoBuildVolume::AWW3NoBuildVolume()
{
    PrimaryActorTick.bCanEverTick = false;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    BoundsBox = CreateDefaultSubobject<UBoxComponent>(TEXT("BoundsBox"));
    BoundsBox->SetupAttachment(SceneRoot);
    BoundsBox->SetBoxExtent(BoxExtent);
    BoundsBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BoundsBox->SetHiddenInGame(true);
    BoundsBox->ShapeColor = FColor(240, 68, 62);
    BoundsBox->SetLineThickness(5.f);
}

void AWW3NoBuildVolume::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    if (BoundsBox)
    {
        BoundsBox->SetBoxExtent(BoxExtent);
    }
}

bool AWW3NoBuildVolume::ContainsWorldPoint2D(const FVector& WorldPoint, float ExtraPadUU) const
{
    return DoesShapeOverlapCircle2D(this, Shape, BoxExtent, PolygonPointsLocal, WorldPoint, ExtraPadUU);
}

bool AWW3NoBuildVolume::OverlapsCircle2D(const FVector& Center, float RadiusUU) const
{
    return DoesShapeOverlapCircle2D(this, Shape, BoxExtent, PolygonPointsLocal, Center, RadiusUU);
}
