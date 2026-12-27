#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3CoreTypes.h"
#include "WW3MapAuthoring.generated.h"

class UArrowComponent;
class UBoxComponent;
class USceneComponent;

/** Resource specialization for an authored territorial sector volume. */
UENUM(BlueprintType)
enum class EWW3SectorResourceType : uint8
{
    Mixed     = 0,
    Manpower  = 1,
    Fuel      = 2,
    Munitions = 3
};

/** 2D footprint shape used by authored sector and no-build volumes. */
UENUM(BlueprintType)
enum class EWW3SectorShape : uint8
{
    Box     = 0,
    Polygon = 1
};

/** Entry in the curated authored-maps registry (configured in Config/DefaultGame.ini). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3CuratedMapEntry
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Maps")
    FName Id = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Maps")
    FString DisplayName;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Maps")
    FString LevelPath;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Maps")
    FString Region;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Maps")
    int32 Players = 2;
};

/** Data-driven CoH-style population cost override (configured in Config/DefaultGame.ini). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3PopCostEntry
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Population")
    FName Key = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Population")
    int32 PopCost = 0;
};

/**
 * Config-backed registry of curated hand-built maps and CoH-style population cap/costs.
 * Configured in Config/DefaultGame.ini under [/Script/WW3RTSCore.WW3CuratedMapConfig].
 * Shared cleanly across WW3 (GameMode/HUD) and WW3RTSUI (CommonMenuWidget).
 */
UCLASS(Config = Game, DefaultConfig)
class WW3RTSCORE_API UWW3CuratedMapConfig : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category = "WW3|Maps")
    TArray<FWW3CuratedMapEntry> CuratedMaps;

    UPROPERTY(Config, EditAnywhere, Category = "WW3|Population")
    int32 DefaultPopCap = 500;

    UPROPERTY(Config, EditAnywhere, Category = "WW3|Population")
    TArray<FWW3PopCostEntry> PopCostByKey;

    UPROPERTY(Config, EditAnywhere, Category = "WW3|Population")
    TArray<FWW3PopCostEntry> PopCostByClass;

    /** Returns true when launched with -WW3LegacyMaps (restores the 144 JSON map list). Non-Release builds only, and only while the LegacyMaps feature is visible. */
    static bool ShouldUseLegacyMaps();

    /** Populates OutMaps from Config/DefaultGame.ini, with a safe built-in fallback for DesertStorm. */
    static void GetCuratedMaps(TArray<FWW3CuratedMapEntry>& OutMaps);

    /** GetCuratedMaps filtered by the release gate (UWW3FeatureGate::IsMapVisible). Use for player-facing map lists and menu map indices. */
    static void GetVisibleCuratedMaps(TArray<FWW3CuratedMapEntry>& OutMaps);

    /** Looks up a curated entry matching a UE long package path (handles PIE prefixes). */
    static bool FindCuratedMapByLevelPath(const FString& LevelPathOrMapName, FWW3CuratedMapEntry& OutEntry);

    /** Looks up a curated entry by Id (case-insensitive). */
    static bool FindCuratedMapById(FName MapId, FWW3CuratedMapEntry& OutEntry);

    /** Returns the configured per-player population cap (defaults to 500). */
    static int32 GetDefaultPopCap();

    /** Returns the per-player unit cap for a match player count (500 for 1v1..4p, 300 for 5..8p). */
    static int32 GetUnitCapForPlayerCount(int32 PlayerCount);

    /** Resolves population cost: 1 per non-building combat unit, 0 for buildings (500-unit scale). */
    static int32 ResolvePopCost(FName UnitKey, FName UnitClass, bool bIsBuilding = false);
};

/**
 * Authored player start / HQ spawn marker.
 * Presence of one or more AWW3PlayerStartMarker actors in a world marks it as a hand-built level,
 * instructing AWW3GameMode to skip procedural terrain/landmark/OSM/cliff spawning.
 */
UCLASS(Blueprintable, ClassGroup = (WW3))
class WW3RTSCORE_API AWW3PlayerStartMarker : public AActor
{
    GENERATED_BODY()

public:
    AWW3PlayerStartMarker();

    virtual void OnConstruction(const FTransform& Transform) override;

    /** Owning team index (0 = Player / Blue, 1 = Enemy / Red). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (ClampMin = "0", ClampMax = "7"))
    int32 TeamIndex = 0;

    /** When true, uses HQFacingYawDeg directly instead of the actor's world yaw. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    bool bOverrideHQFacing = false;

    /** Optional explicit HQ facing yaw in degrees (used when bOverrideHQFacing is true). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (EditCondition = "bOverrideHQFacing"))
    float HQFacingYawDeg = 0.f;

    /** Returns the effective HQ facing yaw in degrees. */
    UFUNCTION(BlueprintPure, Category = "WW3|MapAuthoring")
    float GetEffectiveHQFacingYaw() const;

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<UArrowComponent> FacingArrow;
};

/**
 * Authored territorial sector volume (box or XY polygon).
 * Registered with UWW3TownEconomySubsystem as a town sector and linked in UWW3TerritorySubsystem's
 * supply road graph via NeighborSectorIds.
 */
UCLASS(Blueprintable, ClassGroup = (WW3))
class WW3RTSCORE_API AWW3SectorVolume : public AActor
{
    GENERATED_BODY()

public:
    AWW3SectorVolume();

    virtual void OnConstruction(const FTransform& Transform) override;

    /** Stable sector identifier referenced by NeighborSectorIds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    FName SectorId = NAME_None;

    /** Human-readable HUD name (falls back to SectorId / actor name when empty). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    FString DisplayName;

    /** Shape used for XY containment queries. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    EWW3SectorShape Shape = EWW3SectorShape::Box;

    /** Half-extents (cm) when Shape == Box. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (EditCondition = "Shape == EWW3SectorShape::Box"))
    FVector BoxExtent = FVector(1800.f, 1800.f, 400.f);

    /** Local XY polygon vertices (cm) when Shape == Polygon. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (EditCondition = "Shape == EWW3SectorShape::Polygon"))
    TArray<FVector2D> PolygonPointsLocal;

    /** Primary resource type granted while controlled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    EWW3SectorResourceType ResourceType = EWW3SectorResourceType::Mixed;

    /** Income rate per second granted while controlled (maps onto town economy). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (ClampMin = "0.0"))
    float ResourceValue = 16.f;

    /** Adjacent sector IDs linked for supply line connectivity. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    TArray<FName> NeighborSectorIds;

    /** Marks this sector as a Victory Point (VP) objective. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    bool bVictoryPoint = false;

    /** Initial owner team (-1 = neutral, 0 = Team 0, 1 = Team 1). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (ClampMin = "-1", ClampMax = "7"))
    int32 InitialOwnerTeam = -1;

    /** Supply radius (cm) contributed when owned. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (ClampMin = "200.0"))
    float SupplyRadiusUU = 2600.f;

    /** Returns true if WorldPoint lies inside this sector's XY footprint. */
    UFUNCTION(BlueprintPure, Category = "WW3|MapAuthoring")
    bool ContainsWorldPoint2D(const FVector& WorldPoint) const;

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<UBoxComponent> BoundsBox;
};

/**
 * Optional authored directional cover hint registered with UWW3CombatSubsystem at match start.
 * Actor forward (+X) points from the cover wall toward protected units (or both ways if bBothSides is true).
 */
UCLASS(Blueprintable, ClassGroup = (WW3))
class WW3RTSCORE_API AWW3CoverHint : public AActor
{
    GENERATED_BODY()

public:
    AWW3CoverHint();

    virtual void OnConstruction(const FTransform& Transform) override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    EWW3CoverLevel CoverLevel = EWW3CoverLevel::Heavy;

    /** Total length (cm) along local Y over which cover points are sampled. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (ClampMin = "60.0"))
    float LengthUU = 360.f;

    /** When true, registers cover facing both +Forward and -Forward. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    bool bBothSides = false;

    UFUNCTION(BlueprintPure, Category = "WW3|MapAuthoring")
    FVector GetCoverNormal() const;

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<UBoxComponent> HintBox;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<UArrowComponent> NormalArrow;
};

/**
 * Authored volume prohibiting player/AI building placement (box or XY polygon).
 */
UCLASS(Blueprintable, ClassGroup = (WW3))
class WW3RTSCORE_API AWW3NoBuildVolume : public AActor
{
    GENERATED_BODY()

public:
    AWW3NoBuildVolume();

    virtual void OnConstruction(const FTransform& Transform) override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    EWW3SectorShape Shape = EWW3SectorShape::Box;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (EditCondition = "Shape == EWW3SectorShape::Box"))
    FVector BoxExtent = FVector(1200.f, 1200.f, 500.f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring", meta = (EditCondition = "Shape == EWW3SectorShape::Polygon"))
    TArray<FVector2D> PolygonPointsLocal;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|MapAuthoring")
    FString Reason = TEXT("Construction restricted in this zone");

    UFUNCTION(BlueprintPure, Category = "WW3|MapAuthoring")
    bool ContainsWorldPoint2D(const FVector& WorldPoint, float ExtraPadUU = 0.f) const;

    UFUNCTION(BlueprintPure, Category = "WW3|MapAuthoring")
    bool OverlapsCircle2D(const FVector& Center, float RadiusUU) const;

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring")
    TObjectPtr<UBoxComponent> BoundsBox;
};
