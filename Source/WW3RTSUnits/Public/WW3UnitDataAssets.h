#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "WW3CoreTypes.h"
#include "WW3UnitDataAssets.generated.h"

class UStaticMesh;
class USoundBase;
class UTexture2D;

/** DataTable row schema for batch-imported WW3 units & buildings (parsed from ww3_spec_manifest.json). */
USTRUCT(BlueprintType)
struct WW3RTSUNITS_API FWW3UnitTableRow : public FTableRowBase
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName FactionKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName UnitKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Category = TEXT("infantry");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Cls = TEXT("inf");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CostFunds = 150;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BuildTimeSec = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxHP = 150.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ArmorClass = TEXT("inf");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MoveSpeedSimPx = 45.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName WeaponType = TEXT("rifle");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeaponDamage = 18.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeaponRangeSimPx = 190.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeaponCooldownSec = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeaponSplashSimPx = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxAmmo = 12;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString MeshAssetPath;
};

/** PrimaryDataAsset representing a single WW3 unit or building archetype. */
UCLASS(BlueprintType)
class WW3RTSUNITS_API UWW3UnitDataAsset : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Unit") FWW3UnitTableRow Stats;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Unit") TSoftObjectPtr<UStaticMesh> MeshAsset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Unit") TSoftObjectPtr<UTexture2D> PortraitTexture;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Unit") TSoftObjectPtr<USoundBase> FireSound;
};

/** PrimaryDataAsset representing one of the 22 playable WW3 nations. */
UCLASS(BlueprintType)
class WW3RTSUNITS_API UWW3FactionDataAsset : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") FName FactionKey;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") FLinearColor TeamColor = FLinearColor::Green;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") EWW3MoraleDoctrine MoraleDoctrine = EWW3MoraleDoctrine::Professional;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") FString HeroName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") FString SuperweaponName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") TSoftObjectPtr<UTexture2D> FlagTexture;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") TSoftObjectPtr<UTexture2D> LeaderPortraitTexture;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") TArray<FName> UnitKeys;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Faction") TArray<FName> BuildingKeys;
};

/** PrimaryDataAsset describing a WW3 skirmish battle map. */
UCLASS(BlueprintType)
class WW3RTSUNITS_API UWW3MapDataAsset : public UPrimaryDataAsset
{
    GENERATED_BODY()

public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Map") FWW3MapDef MapInfo;
};
