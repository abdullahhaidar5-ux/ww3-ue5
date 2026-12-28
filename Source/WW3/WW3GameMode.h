#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WW3Types.h"
#include "WW3SpatialHashGrid.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3TheaterConfig.h"
#include "WW3HUDViewModel.h"
#include "WW3MapAuthoring.h"
#include "UObject/ObjectKey.h"
#include "WW3GameMode.generated.h"

class AWW3Entity;
class AWW3CapturableActor;
class AWW3TownSectorActor;
class AWW3CoverPropActor;
class AWW3ProjectileActor;
enum class EWW3OrdnanceKind : uint8;
class UStaticMesh;
class USkeletalMesh;
class UMaterialInterface;
class UTexture2D;
class USoundBase;
class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class ASkyAtmosphere;
class APostProcessVolume;
class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UDecalComponent;

/** Compact per-frame spatial entry shared by WW3Entity, WW3GameMode & WW3PagesDevSystems O(k) queries. */
struct FWW3EntitySpatialEntry
{
    TWeakObjectPtr<AWW3Entity> Entity;
    FVector2D Pos = FVector2D::ZeroVector;
    FVector2D Vel = FVector2D::ZeroVector;
    float RadiusUU = 80.f;
    float SelectRadiusUU = 80.f;
    float MassTons = 1.f;
    int32 Team = 0;
    EWW3Category Category = EWW3Category::Infantry;
    FName Cls = NAME_None;
    bool bIsBuilding = false;
    bool bIsMoving = false;
    bool bIsCloaked = false;
    bool bIsIronDome = false;
    bool bIsStealth = false;
};

/** Single real-world OSM district / suburb / village / landmark entry loaded from Content/Data/Maps/<map_id>_osm.json. */
struct FWW3OsmBuildingPlacement
{
    FString Kind;
    FVector2D Pos = FVector2D::ZeroVector;
    float YawDeg = 0.f;
    float ScaleMul = 1.f;
};

struct FWW3OsmDistrict
{
    FString Name;
    FString Kind; // urban_midrise, suburb_house, village_villa, industrial_depot, landmark_tower, landmark_mosque, landmark_cathedral, landmark_port_crane, landmark_fortress
    FString SettlementTier; // city, suburb, town, hamlet, industrial, port, landmark
    float CivilianDensity = 1.f;
    FVector2D Center = FVector2D::ZeroVector;
    float RadiusUU = 1600.f;
    int32 BuildingCount = 6;
    float YawDeg = 0.f;
    float ScaleMul = 1.f;
    bool bIsLandmark = false;
    TArray<FWW3OsmBuildingPlacement> ExplicitBuildings;
};

struct FWW3SettlementObstacleRecord
{
    FVector Center = FVector::ZeroVector;
    FVector HalfExtents = FVector(380.f, 380.f, 500.f);
    float YawDeg = 0.f;
    FString SettlementTier;
    float CivilianDensity = 1.f;
};

struct FWW3OsmRoadPolyline
{
    TArray<FVector2D> Points;
    float WidthUU = 360.f;
};

struct FWW3OsmStreetProp
{
    FString Prop; // streetlamp, parked_sedan, jersey_barrier, power_pylon, highway_overpass, harbor_pier, suburb_fence_yard, civilian_bus
    FVector2D Pos = FVector2D::ZeroVector;
    float YawDeg = 0.f;
};

struct FWW3OsmMapData
{
    bool bLoadedFromJson = false;
    FName MapId = NAME_None;
    FString Biome;
    FString Archetype;
    TArray<FString> TownNames;
    TArray<FWW3OsmDistrict> Districts;
    // Cycle 2: Bespoke Hero Landmarks, Curved OSM Street Polylines & Street Furniture
    FString HeroLandmark;
    FVector2D HeroLandmarkPos2D = FVector2D::ZeroVector;
    float HeroLandmarkYawDeg = 0.f;
    bool bHasHeroLandmark = false;
    FVector HeroLandmarkWorldPos = FVector::ZeroVector;
    TArray<FWW3OsmRoadPolyline> RoadPolylines;
    TArray<FWW3OsmStreetProp> StreetProps;
    TArray<FWW3SettlementObstacleRecord> SettlementObstacles;
    TArray<FVector> SettlementCenters;
    int32 SpawnedDistrictBuildings = 0;
    int32 SpawnedLandmarks = 0;
    int32 SpawnedRoadSegments = 0;
    int32 SpawnedStreetProps = 0;

    void Reset()
    {
        bLoadedFromJson = false;
        MapId = NAME_None;
        Biome.Reset();
        Archetype.Reset();
        TownNames.Reset();
        Districts.Reset();
        HeroLandmark.Reset();
        HeroLandmarkPos2D = FVector2D::ZeroVector;
        HeroLandmarkYawDeg = 0.f;
        bHasHeroLandmark = false;
        HeroLandmarkWorldPos = FVector::ZeroVector;
        RoadPolylines.Reset();
        StreetProps.Reset();
        SettlementObstacles.Reset();
        SettlementCenters.Reset();
        SpawnedDistrictBuildings = 0;
        SpawnedLandmarks = 0;
        SpawnedRoadSegments = 0;
        SpawnedStreetProps = 0;
    }
};

/** Authoritative WW3 UE 5.8 Battle GameMode (Company of Heroes 3 Realism):
 *  - Loads full 22+ faction & 53-map manifest from Content/Data/ww3_spec_manifest.json
 *  - Orchestrates Territory/Supply Lines, Tactix Cover/Suppression, 4-Doctrine Morale/Leaders,
 *    Fog of War, Tactix InfluenceMap/Formation Skirmish AI, Dynamic Audio, and Tactical Alert Feed. */
UCLASS()
class WW3_API AWW3GameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AWW3GameMode();
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

    // ---- data
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") TMap<FName, FWW3FactionDef> Factions;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") TArray<FName> FactionOrder;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") TArray<FWW3MapDef> Maps;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") TMap<FName, FWW3WeatherDef> WeatherKinds;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") FString ManifestPathUsed;
    TMap<FString, float> DamageMatrix;

    // ---- match & menu state
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") EWW3MatchMode MatchMode = EWW3MatchMode::Battle;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") FName PlayerFaction = TEXT("IR");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") FName EnemyFaction = TEXT("US");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedMapIndex = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 AIDifficulty = 1; // 0=Easy, 1=Medium, 2=Hard, 3=Brutal
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") EWW3AIStyle SelectedAIStyle = EWW3AIStyle::Balanced;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedConditionIndex = 1; // 0=Random, 1=Day, 2=Dusk, 3=Night, 4=Live day, 5=Rain, 6=Sandstorm, 7=Snow
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedSeasonIndex = 0;    // 0=Map default, 1=Summer, 2=Autumn mud, 3=Winter snow
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedPlayerCountMode = 0;// 0=1v1 (500 cap), 1=2v2 (500 cap), 2=4v4 (300 cap)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") bool bFogOfWarEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 MassUnitsPerSide = 500;
    static constexpr int32 NumScriptedMissions = 6;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 ActiveMissionIndex = 0;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Match") bool bInMainMenu = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float UUPerSimPx = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float BaseSeparation = 22000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 MaxUnitsPerTeam = 500;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Population") int32 MaxPopCap = 500;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") bool bLoadedLiveSpecOverlay = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring") bool bIsAuthoredMap = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring") FName ActiveAuthoredMapId = NAME_None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|MapAuthoring") FString ActiveAuthoredMapDisplayName;
    struct FWW3AuthoredSectorMeta
    {
        int32 TownId = INDEX_NONE;
        FName SectorId = NAME_None;
        EWW3SectorResourceType ResourceType = EWW3SectorResourceType::Mixed;
        float ResourceValue = 16.f;
        float SupplyRadiusUU = 2600.f;
        bool bVictoryPoint = false;
        TWeakObjectPtr<AWW3SectorVolume> SectorActor;
    };
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") TArray<FWW3TeamState> Teams;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") int32 WinnerTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") float MatchTime = 0.f;

    // ---- CoH3 Tactical Alert Feed (bottom-left above minimap, clickable to jump camera)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|HUD") TArray<FWW3TacticalAlert> TacticalAlerts;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|HUD") TArray<FWW3FloatingCombatText> FloatingTexts;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") TArray<FWW3SmokeZone> SmokeZones;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") TArray<FWW3RevetmentZone> RevetmentZones;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") TArray<FWW3ReconScanZone> ReconScanZones;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Comms") TArray<FWW3TeamPing> TeamPings;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Comms") TArray<FWW3MapStroke> MapStrokes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Meta") FWW3PlayerProfile PlayerProfile;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Meta") TArray<FWW3MedalDef> AllMedals;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Tutorial") int32 TutorialStep = 0; // 0..6 (7 steps), 7 = complete
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Editor") bool bMapEditorActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Editor") EWW3EditorBrush EditorBrush = EWW3EditorBrush::Forest;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Editor") int32 EditorBiome = 0;    // 0=Desert, 1=Green, 2=Snow
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Editor") int32 EditorSymmetry = 1; // 0=Off, 1=L<->R, 2=4-Way
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Editor") TArray<FWW3EditorPropRecord> CustomMapProps;
    UPROPERTY() TArray<TObjectPtr<AActor>> EditorSpawnedActors;
    void PushTacticalAlert(const FString& Title, const FString& Detail, const FVector& WorldLoc, const FLinearColor& Accent = FLinearColor(0.95f, 0.78f, 0.28f, 1.f), float Duration = 9.f);
    void PushFloatingCombatText(const FString& Text, const FVector& WorldLoc, const FLinearColor& Color, float Duration = 1.6f);
    void SpawnSmokeZone(const FVector& WorldLoc, float RadiusUU = 950.f, float Duration = 14.f);
    bool IsLocationInSmoke(const FVector& WorldLoc) const;
    bool DoesSmokeBlockLineOfFire(const FVector& Start, const FVector& End, FName WeaponType) const;
    bool IsNearFriendlyRevetment(int32 TeamId, EWW3RevetmentKind Kind, const FVector& WorldLoc) const;
    void NotifyPlayerUnderAttack(AWW3Entity* Victim);
    void RecordSoundtrackStrike(const FVector& WorldLoc);

    // ---- ww3rts.pages.dev Test Range Sandbox Rules, AI & God Mode Console
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") EWW3TestRangeAI TestRangeAIMode = EWW3TestRangeAI::Passive;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") int32 TestRangeTab = 0;         // 0=SPAWN, 1=LAB/CINE, 2=ENEMY AI, 3=GOD MODE
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") int32 TestRangeSpawnTeam = 0;   // 0=BLUE (You), 1=RED (Target)
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") int32 TestRangeSpawnCount = 1;  // 1, 5, or 10
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeClickToSpawn = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") FVector TestRangeBlueSpawnPin = FVector::ZeroVector;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") FVector TestRangeRedSpawnPin = FVector::ZeroVector;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeSettingBluePin = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeSettingRedPin = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeControlBoth = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeStageFreeze = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeAutoOrbit = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") FName TestRangePendingSpawnKey = TEXT("tank");
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangePendingIsBuilding = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bGodInvincible = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bGodInfAmmo = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bGodInstBuild = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bRideMissileArmed = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") float MatchSpeedScale = 1.f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") float TestRangeRespawnAccum = 0.f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|TestRange") bool bTestRangeAutoRespawnSuppressed = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|TestRange") TWeakObjectPtr<AWW3ProjectileActor> ActiveRideMissile;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Combat") FVector LastLaunchSiloLoc = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Combat") float SiloLaunchBannerTimer = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Combat") FString LastLaunchSuperweaponName;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Combat") int32 LastLaunchTeamId = 0;

    // ---- economy tunables
    float HQTricklePerSec = 4.f;
    float SupplyTruckLoad = 150.f;
    float SupplyTripSec = 22.f;
    float EconIncomePerSec = 6.f;
    int32 PowerMakeHQ = 10, PowerMakeGen = 30;
    TMap<FName, int32> PowerUse;

    // ---- environment
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float DayCycleSec = 1440.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float StartHour = 10.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float WeatherCycleSec = 420.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float WeatherChangeChance = 0.35f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Environment") float TimeOfDayHours = 10.25f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Environment") FWW3WeatherDef CurrentWeather;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Environment") FWW3TheaterTerrainProfile ActiveTheaterProfile;
    const FWW3TheaterTerrainProfile& GetActiveTheaterProfile() const { return ActiveTheaterProfile; }
    FWW3OsmMapData ActiveOsmMapData;
    const FWW3OsmMapData& GetActiveOsmMapData() const { return ActiveOsmMapData; }
    bool LoadOsmMapData(FName MapId);

    // ---- morale / suppression
    float SuppressedAt = 0.40f, PinnedAt = 0.75f, SuppressionRecover = 0.14f;

    // ---- AI
    float AIThinkSec = 1.f, AIWaveStart = 6.f, AIWaveInc = 1.f, AIFirstWave = 145.f, AIMaxWave = 22.f;
    TArray<FName> AIWavePriority;

    // ---- assets
    UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> ConeMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedMissileMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedRubbleMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedSandbagMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedSamRoofMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedTurretRoofMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedRadarRoofMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedWatertowerMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedTentMesh;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> PreloadedFactoryPropMesh;
    UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> TacticalRingMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> FXMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> TracerMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> ScorchMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> BlueprintMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> MilContainerMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> ConcreteMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> WreckMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> WaterMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> TireTracksMaterial;
    UMaterialInterface* GetTacticalRingMaterial();
    UMaterialInterface* GetFXMaterial();
    UMaterialInterface* GetTracerMaterial();
    UMaterialInterface* GetScorchMaterial();
    UMaterialInterface* GetBlueprintMaterial();
    UMaterialInterface* GetMilContainerMaterial();
    UMaterialInterface* GetConcreteMaterial();
    UMaterialInterface* GetWreckMaterial();
    UMaterialInterface* GetWaterMaterial();
    UMaterialInterface* GetTireTracksMaterial();
    UTexture2D* ResolveTexture(const FString& Key);
    UStaticMesh* GetFallbackMesh(FName Shape) const;
    UStaticMesh* ResolveMesh(const FString& Key, FName Fallback);
    USkeletalMesh* ResolveSkeletalMesh(const FString& Key);
    USoundBase* ResolveSound(const FString& Key);
    void PlayCue(const FString& Key, const FVector& Loc, float Volume = 0.6f);

    // ---- registry
    UPROPERTY() TArray<TObjectPtr<AWW3Entity>> Entities;
    UPROPERTY() TArray<TObjectPtr<AWW3CapturableActor>> CapturableActors;
    UPROPERTY() TArray<TObjectPtr<AWW3TownSectorActor>> TownActors;
    UPROPERTY() TArray<TObjectPtr<AWW3CoverPropActor>> CoverProps;
    UPROPERTY() TArray<TObjectPtr<AActor>> BattlefieldProps;
    UPROPERTY() TArray<TObjectPtr<AActor>> ScorchActors;
    TArray<TWeakObjectPtr<AActor>> TrackMarkActors;
    int32 TrackMarkWriteIdx = 0;
    int32 ActiveFXCount = 0;
    void RegisterEntity(AWW3Entity* E);
    void OnEntityDied(AWW3Entity* E, AWW3Entity* Killer);
    AWW3Entity* FindEntityByUniqueId(uint32 UniqueId) const;

    // ---- CoH Garrison Registry (existing AWW3Entity buildings + authored houses)
    bool RegisterGarrisonOccupant(AActor* Building, AWW3Entity* Squad, FString* OutMsg = nullptr);
    void UnregisterGarrisonOccupant(AActor* Building, AWW3Entity* Squad);
    int32 GetGarrisonOccupantCount(const AActor* Building) const;
    int32 EvictAllGarrisonedFrom(AActor* Building, bool bBuildingDestroyed = false);

    // ---- Shared O(k) Spatial Hash Grid queries (rebuilt at most once per frame; auto-resets on World transitions)
    void EnsureEntitySpatialGrid() const;
    void InvalidateEntitySpatialGrid();
    const FWW3SpatialHashGrid& GetEntitySpatialGrid() const { EnsureEntitySpatialGrid(); return EntitySpatialGrid; }
    const TArray<FWW3EntitySpatialEntry>& GetEntitySpatialEntries() const { EnsureEntitySpatialGrid(); return EntitySpatialEntries; }
    void QueryEntitiesInRadius(const FVector& Center, float RadiusUU, TArray<AWW3Entity*>& OutEntities, float ExtraPadUU = 0.f) const;

    // ---- Deterministic simulation RNG (backed by UWW3LockstepSubsystem with deterministic XorShift64* fallback)
    static float SimRand01(UWorld* World);
    static float SimRandRange(UWorld* World, float Min, float Max);
    static int32 SimRandInt(UWorld* World, int32 MinInclusive, int32 MaxInclusive);

    // ---- public match & command API
    void RestartMatch(EWW3MatchMode NewMode, FName NewPlayerFaction, FName NewEnemyFaction, int32 NewMapIdx);
    void LaunchMassBattle500v500(int32 UnitsPerSide = 500);
    const FWW3FactionDef* GetFaction(FName Key) const { return Factions.Find(Key); }
    const FWW3FactionDef* GetTeamFaction(int32 TeamId) const;
    const FWW3MapDef* GetCurrentMap() const { return Maps.IsValidIndex(SelectedMapIndex) ? &Maps[SelectedMapIndex] : nullptr; }
    bool IsAuthoredMap() const { return bIsAuthoredMap; }
    FString GetActiveMapDisplayName() const;
    int32 GetTeamPopCap(int32 TeamId) const;
    int32 GetUnitPopCost(FName UnitKey, const FWW3EntityDef* Def = nullptr) const;
    int32 GetTeamPopUsed(int32 TeamId, bool bIncludeQueued = true) const;
    const FWW3AuthoredSectorMeta* FindAuthoredSectorForTown(int32 TownId) const;
    FWW3TeamState* GetTeam(int32 TeamId) { return Teams.IsValidIndex(TeamId) ? &Teams[TeamId] : nullptr; }
    const FWW3TeamState* GetTeamConst(int32 TeamId) const { return Teams.IsValidIndex(TeamId) ? &Teams[TeamId] : nullptr; }
    bool AreEnemies(int32 A, int32 B) const { return A != B; }
    float DamageMultiplier(FName Weapon, FName ArmorClass) const;
    AWW3Entity* SpawnEntity(int32 TeamId, FName Key, bool bBuilding, const FVector& Loc, bool bConstructed = true, float Yaw = 0.f);
    bool HasBuilding(int32 TeamId, FName Key, bool bRequireComplete = true) const;
    bool CanBuild(int32 TeamId, FName BuildingKey, FString* OutReason = nullptr) const;
    bool IsPlacementClear(const FVector& Loc, float RadiusUU) const;
    bool ValidateBuildingPlacement(int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg, FString& OutFailReason) const;
    AWW3Entity* TryPlaceBuildingRotated(int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg);
    AWW3Entity* TryPlaceBuilding(int32 TeamId, FName BuildingKey, const FVector& Loc, AWW3Entity* Dozer = nullptr);
    bool TryQueueUnit(AWW3Entity* Building, FName UnitKey, FString* OutReason = nullptr);
    bool CancelQueuedUnit(AWW3Entity* Building, int32 QueueIndex);
    void OnProductionComplete(AWW3Entity* Building, FName UnitKey);
    bool TryResearchUpgrade(int32 TeamId, int32 UpgradeIdx, FString* OutReason = nullptr);
    bool TryActivateLeaderAbility(int32 TeamId, FString* OutMsg = nullptr);
    bool TryUseGeneralPower(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryUseAirborneDrop(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryUseAreaRepair(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryUseBunkerBuster(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryUseNationPower(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryBuildRevetment(int32 TeamId, EWW3RevetmentKind Kind, const FVector& Loc, FString* OutMsg = nullptr);
    bool TryBuyVehicleKit(AWW3Entity* Unit, EWW3VehicleKit Kit, FString* OutMsg = nullptr);
    bool TryBuyInfantryKit(AWW3Entity* Unit, EWW3InfantryKit Kit, FString* OutMsg = nullptr);
    bool TryBuyRoofTurret(AWW3Entity* Unit, EWW3RoofTurret Turret, FString* OutMsg = nullptr);
    bool TryUnlockTechTier(int32 TeamId, int32 TierIdx, FString* OutMsg = nullptr);
    bool TryUnlockTechFork(int32 TeamId, bool bAirFire, FString* OutMsg = nullptr);
    bool TryUnlockBlocUpgrade(int32 TeamId, FName UpgradeId, FString* OutMsg = nullptr);
    bool TryUpgradeTown(int32 TeamId, int32 TownId);
    bool TryUnlockOrActivateCommanderPerk(int32 TeamId, EWW3CommanderPerkId PerkId, const FVector& TargetWorldLoc);
    int32 FindTownAtWorldLocation(const FVector& WorldLoc, float MaxRadiusUU = 1100.f) const;
    bool TryUnlockBlocDoctrine(int32 TeamId, FString* OutMsg = nullptr);
    bool TrySetStrategicPosture(int32 TeamId, EWW3StrategicPosture Posture, FString* OutMsg = nullptr);
    bool TrySelectBattlePlan(int32 TeamId, EWW3BattlePlan Plan, FString* OutMsg = nullptr);
    bool TryExecuteHighStakesOrder(int32 TeamId, int32 OrderIdx, AWW3Entity* TargetBld, FString* OutMsg = nullptr);
    bool TryUseBlocSignature(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool TryBuyBlocEconomy(int32 TeamId, FString* OutMsg = nullptr);
    void SetAutoBuildTarget(int32 TeamId, FName UnitKey, int32 Delta);
    void AwardGeneralXP(int32 TeamId, int32 XPAmount, float BPAmount);
    static FString GetBlocDisplayName(EWW3GeopoliticalBloc Bloc);
    static FString GetBlocDoctrineStepName(EWW3GeopoliticalBloc Bloc, int32 Step1To3);
    static FString GetBlocEconomyName(EWW3GeopoliticalBloc Bloc);

    // Test Range God Mode & Sandbox helpers (ww3rts.pages.dev 1:1)
    void TestRangeMaxTech(int32 TeamId);
    void TestRangeHealAndElite(int32 TeamId);
    void TestRangeSpawnWave(int32 TeamId, const FVector& Center);
    void TestRangeSpawnSuperUnits(int32 TeamId, const FVector& Center);
    void TestRangeSpawnNavalAndSpecial(int32 TeamId, const FVector& Center);
    int32 TestRangeSpawnKey(int32 TeamId, FName Key, bool bIsBuilding, int32 Count, const FVector& Center);
    void TestRangeSendAttackWave(const FVector& SpawnOrigin);
    void TestRangeSpawnEnemyOutpost(const FVector& Center);
    int32 TestRangeClearTeamUnits(int32 TeamId);
    void TestRangeSetAIMode(EWW3TestRangeAI NewMode);
    void TestRangeSetWeatherAndTime(int32 PresetIdx); // 0=Day, 1=Dusk, 2=Night, 3=LiveDay, 4=Rain, 5=Sandstorm, 6=Snow
    void TestRangeCycleNation(int32 TeamId);
    bool TestRangeSaveSetup(FString* OutMsg = nullptr);
    bool TestRangeRematch(FString* OutMsg = nullptr);
    void TestRangeSpawnPreset(int32 PresetIdx, const FVector& Center);
    int32 TestRangeForceClash(const FVector& FocusCenter);
    void TestRangeTriggerBarrageShow(const FVector& FocusCenter);
    void TestRangeCycleWeather();
    void SetMatchTimeDilation(float Scale);
    bool TryIronDomeIntercept(int32 AttackerTeam, const FVector& ImpactLoc, FName WeaponType);
    int32 TriggerSonarPing(AWW3Entity* Source, float RadiusUU = 3400.f);
    int32 TriggerEWJamPulse(AWW3Entity* Source, float RadiusUU = 2900.f);
    bool LaunchDroneWave5x(AWW3Entity* Carrier, const FVector& Target, FString* OutMsg = nullptr);
    bool LaunchCarrierAirWing(AWW3Entity* Carrier, const FVector& Target, FString* OutMsg = nullptr);
    bool LaunchNavalBarrage(AWW3Entity* Ship, const FVector& Target, FString* OutMsg = nullptr);

    // ---- Phase 3 & 4: Tutorial, Pings, Highlights, 32 Medals, Profile, 40-Map Layouts, Map Editor & Save/Load
    void PopulateAll40MapsAndMedals();
    void LoadPlayerProfile();
    void SavePlayerProfile();
    bool UnlockMedal(FName MedalId);
    static FLinearColor GetProfileTeamColor(int32 ColorIdx);
    static FString GetProfileEmblemName(int32 EmblemIdx);
    void PushTeamPing(int32 Kind, const FVector& WorldLoc);
    void AddMapStroke(const FVector& StartWorld, const FVector& EndWorld);
    void ClearMapStrokes();
    void RecordKillForHighlight(const FVector& Loc);
    void TickTutorial(float Dt);
    FString GetTutorialStepTitle() const;
    FString GetTutorialStepInstruction() const;
    FVector GetTutorialTargetWorld() const;
    void SkipTutorialStep();
    void BuildDistinctMapFeatures(const FWW3MapDef* CurMap, const FVector& Base0, const FVector& Base1);
    void ApplyEditorBrushAt(const FVector& WorldLoc);
    bool RunEditorFairPlayCheck(FString& OutReport) const;
    bool SaveCustomMap(const FString& MapName, FString* OutMsg = nullptr);
    bool LoadCustomMap(const FString& MapName, FString* OutMsg = nullptr);
    void PlayCustomMapNow();
    bool SaveBattleToSlot(const FString& SlotName, FString* OutMsg = nullptr);
    bool LoadBattleFromSlot(const FString& SlotName, FString* OutMsg = nullptr);
    bool SaveQuickMatchSummary(FString* OutMsg = nullptr) const;
    static bool WriteSaveSlotSummaryJson(const FWW3SaveSlotSummary& Summary, const FString& FilePath);
    static bool ReadSaveSlotSummaryJson(const FString& FilePath, FWW3SaveSlotSummary& OutSummary);
    FString GetScriptedMissionTitle(int32 MissionIdx) const;
    bool CanFireSuperweapon(int32 TeamId) const;
    float SuperweaponChargeRatio(int32 TeamId) const;
    bool FireSuperweapon(int32 TeamId, const FVector& Target);
    AWW3ProjectileActor* SpawnProjectile(const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash, bool bTrackForRideCam = false, AActor* HomingTarget = nullptr, bool bAntiAir = false);
    AWW3ProjectileActor* SpawnBallisticProjectile(const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash, TFunction<void(AWW3ProjectileActor*, const FVector&, const FVector&, bool)> OnImpactFn, AActor* HomingTarget = nullptr, bool bAntiAir = false);
    AWW3ProjectileActor* SpawnOffMapBallisticStrike(const FVector& Start, const FVector& End, FName WeaponType, float FlightTimeSec, float ApexHeightUU, bool bCreatesCrater, bool bTrackForRideCam, TFunction<void(AWW3ProjectileActor*, const FVector&, const FVector&, bool)> OnImpactFn, AActor* HomingTarget = nullptr, bool bForceVlsColdLaunch = false);
    void ApplyDeferredBallisticExplosion(int32 AttackerTeam, AWW3Entity* InstigatorEnt, const FVector& ImpactPos, const FVector& ImpactDir, float RadiusUU, float UnitDamage, float BuildingDamage, FName WeaponType, uint8 MassWeaponClass, float CraterRadiusUU, float FXScaleUU, float ShakeIntensity);
    void SpawnPhysicsWreckAndDebris(UStaticMesh* SourceMesh, const FVector& Loc, const FRotator& Rot, const FVector& MeshScale, float VisualRadiusUU, bool bIsBuilding);
    void SpawnPoppedTurretDebris(UStaticMesh* TurretStaticMesh, const FVector& WorldLoc, const FRotator& WorldRot, const FVector& WorldScale);
    void SpawnTankCookOffFX(const FVector& Loc, float VisualRadiusUU);
    void SpawnMachShockwaveFX(const FVector& Loc, EWW3OrdnanceKind Kind);
    FLinearColor GetBiomeDustTint() const;
    void ApplyExplosionShockwaveToNearby(const FVector& Center, float RadiusUU, float YieldKg);
    AWW3Entity* FindHQ(int32 TeamId) const;
    AWW3Entity* FindLeader(int32 TeamId) const;
    int32 CountUnits(int32 TeamId, FName Key = NAME_None) const;
    void SpawnImpactFX(const FVector& Loc, float SizeUU, const FLinearColor& Color, float Life = 0.6f);
    void SpawnSmokePuff(const FVector& Loc, float SizeUU, float Life = 1.6f);
    void SpawnContrailPuff(const FVector& Loc, float SizeUU, float Life = 1.25f);
    void SpawnDustPuff(const FVector& Loc, float SizeUU, float Life = 1.0f);
    void SpawnScorchMark(const FVector& Loc, float SizeUU);
    void SpawnImpactCrater(const FVector& WorldPos, float RadiusUU);
    int32 GetImpactCraterCount() const { return ImpactCraterCount; }
    void SpawnTrackMark(const FVector& WorldLoc, float YawDeg, float WidthUU);
    void SpawnMuzzleBlast(const FVector& MuzzleLoc, const FVector& Dir, float ScaleUU, bool bHeavyCannon);
    void SpawnRicochetFX(const FVector& ImpactLoc, const FVector& ImpactNormal);
    void TriggerCameraShake(const FVector& WorldLoc, float Intensity);
    FString GetTimeOfDayString() const;
    AActor* GetCoH3DressingHost() const { return CoH3DressingHost; }
    bool SetAuthoredSectorOwner(FName SectorId, int32 NewOwnerTeam);

private:
    UPROPERTY() TObjectPtr<ADirectionalLight> Sun;
    UPROPERTY() TObjectPtr<AExponentialHeightFog> Fog;
    UPROPERTY() TObjectPtr<ASkyLight> SkyLightActor;
    UPROPERTY() TObjectPtr<ASkyAtmosphere> SkyAtmosphereActor;
    UPROPERTY() TObjectPtr<APostProcessVolume> MasterPPVActor;
    UPROPERTY(Transient) TObjectPtr<AActor> CoH3DressingHost;
    UPROPERTY(Transient) TObjectPtr<AActor> ImpactCraterHost;
    UPROPERTY(Transient) TObjectPtr<UHierarchicalInstancedStaticMeshComponent> ImpactCraterHISM;
    UPROPERTY(Transient) TArray<TObjectPtr<UDecalComponent>> ImpactCraterDecals;
    int32 ImpactCraterWriteIdx = 0;
    int32 ImpactCraterCount = 0;
    static constexpr int32 MaxImpactCraters = 64;

    // Cycle 4: Zero-GC camera-relative dynamic atmospheric weather ISM (36 motes, 1 draw call, disabled in headless/NullRHI)
    static constexpr int32 NumWeatherMotes = 36;
    UPROPERTY(Transient) TObjectPtr<AActor> DynamicWeatherHost;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DynamicWeatherISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DynamicWeatherMID;
    uint8 ActiveDynamicWeatherMode = 0; // 0=None, 1=SnowFlurries, 2=DesertDust, 3=RainStreaks
    bool bDynamicWeatherInitialized = false;
    bool bHeadlessBenchmarkMode = false;
    FVector WeatherMoteRelOffsets[NumWeatherMotes];
    float WeatherMotePhases[NumWeatherMotes];
    float WeatherMoteSpeeds[NumWeatherMotes];
    float WeatherMoteScales[NumWeatherMotes];
    TArray<FTransform> WeatherMoteTransformsScratch;
    void TickDynamicWeather(float Dt);

    // Cycle 3: CoD Modern Warfare per-theater atmospheric lighting & sky grading cache
    struct FTheaterAtmoGrade
    {
        bool bValid = false;
        FLinearColor SunColor = FLinearColor(1.0f, 0.91f, 0.78f, 1.f);
        float SunIntensityLux = 8.8f;
        float SunPitchDeg = -27.f;
        float SunYawDeg = -48.f;
        FLinearColor SkyLightTint = FLinearColor(0.96f, 0.92f, 0.86f, 1.f);
        float SkyLightIntensity = 1.35f;
        FLinearColor FogInscattering = FLinearColor(0.84f, 0.72f, 0.56f, 1.f);
        float FogDensity = 0.0052f;
        float FogStartDistance = 4800.f;
        FVector4 ColorSaturation = FVector4(1.06, 1.04, 1.00, 1.0);
        FVector4 ColorContrast = FVector4(1.07, 1.06, 1.05, 1.0);
        FVector4 ColorGain = FVector4(1.02, 1.00, 0.96, 1.0);
        float RayleighScatteringScale = 0.0331f;
        FLinearColor RayleighScatteringColor = FLinearColor(0.175287f, 0.409607f, 1.0f, 1.f);
        float MultiScatteringFactor = 1.0f;
        float MieScatteringScale = 0.003996f;
    };
    FTheaterAtmoGrade ActiveTheaterAtmo;
    UPROPERTY(Transient) TMap<FString, TObjectPtr<UStaticMesh>> MeshCache;
    UPROPERTY(Transient) TMap<FString, TObjectPtr<USkeletalMesh>> SkelMeshCache;
    UPROPERTY(Transient) TMap<FString, TObjectPtr<UTexture2D>> TextureCache;
    UPROPERTY(Transient) TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    TSet<FString> MissingAssets;
    TArray<int32> LastCapturableOwners;
    float EconAccum = 0.f, PowerAccum = 0.f, WeatherAccum = 0.f, StatusAccum = 0.f, SoundBudget = 0.f;
    float FoWAccum = 0.f, InfluenceAccum = 0.f, TerritoryAccum = 0.f;
    float BaseUnderAttackAlertCooldown = 0.f;
    float TroopsUnderFireAlertCooldown = 0.f;
    float BaseFogDensity = 0.0042f;
    float BaseSunIntensity = 8.5f;
    FRotator LastAppliedSunRot = FRotator(-32.f, -46.f, 0.f);
    float SunUpdateAccum = 0.f;
    bool bHasAppliedSunRot = false;
    bool bLiveDayCycleEnabled = false;
    int32 ActiveConditionIndex = 1;
    bool bLastNotifiedPauseState = false;
    mutable TWeakObjectPtr<AWW3Entity> CachedLeaders[2];
    mutable bool bLeaderCacheDirty[2] = { true, true };

    static constexpr int32 DamageLUTWeaponCount = 16;
    static constexpr int32 DamageLUTArmorCount = 4;
    float DamageMultLUT[DamageLUTWeaponCount][DamageLUTArmorCount];
    bool bHasExtraDamageMatrixKeys = false;
    void InitDefaultDamageLUT();
    static uint8 MapWeaponToLUTIndex(FName Weapon);
    static uint8 MapArmorToLUTIndex(FName ArmorClass);

    mutable uint64 EntitySpatialBuiltFrame = MAX_uint64;
    mutable TWeakObjectPtr<UWorld> EntitySpatialWorld;
    mutable bool bEntitySpatialDirty = true;
    mutable FWW3SpatialHashGrid EntitySpatialGrid;
    mutable TArray<FWW3EntitySpatialEntry> EntitySpatialEntries;

    // Wave 2: Territorial Towns, Tech/Perks & Preallocated Capturer Scratch
    TArray<TPair<int32, FVector>> TownCapturersScratch;
    FDelegateHandle TownOwnershipHandle;
    FDelegateHandle TownUpgradeHandle;

    void SpawnSymmetricTowns(const FVector& Base0, const FVector& Base1);
    bool DetectAndCacheAuthoredMap(TArray<AWW3PlayerStartMarker*>* OutMarkers = nullptr);
    void RegisterAuthoredMapActors();
    TArray<FWW3AuthoredSectorMeta> AuthoredSectors;
    TArray<TWeakObjectPtr<AWW3NoBuildVolume>> NoBuildVolumes;
    TMap<FObjectKey, TArray<TWeakObjectPtr<AWW3Entity>>> GarrisonRegistry;
    void HandleTownOwnershipChanged(int32 TownId, int32 NewOwnerTeam, EWW3TownTier Tier);
    void HandleTownTierUpgraded(int32 TownId, int32 OwnerTeam, EWW3TownTier NewTier);
    void SyncTeamTechAndTownState(int32 TeamId);
    bool TryUpgradeTownWithReason(int32 TeamId, int32 TownId, FString* OutReason);
    bool ExecuteCommanderPerkEffect(int32 TeamId, EWW3CommanderPerkId PerkId, const FVector& TargetWorldLoc, FString* OutMsg = nullptr);
    void RunWave2SelfTest();
    void RunWave3SelfTest();
    void RunWave4SelfTest();
    void RunWave5SelfTest();
    void RunWave6SelfTest();
    void RunP4CombatParitySelfTest();
    void RunRealismSelfTest();
    void ApplyScriptedMissionSetup(const FVector& Base0, const FVector& Base1);

    // Wave 3 Track 3: Deterministic staggered barrage & superweapon salvo queue (zero dangling timers)
    struct FPendingSalvoShot
    {
        float DelayRemaining = 0.f;
        int32 TeamId = 0;
        FVector Start = FVector::ZeroVector;
        FVector Target = FVector::ZeroVector;
        FName WeaponType = TEXT("arty");
        float FlightTimeSec = 2.0f;
        float ApexHeightUU = 1850.f;
        bool bCreatesCrater = true;
        bool bTrackForRideCam = false;
        bool bBindRideCandidate = false;
        bool bUseVlsColdLaunch = false;
        bool bPlayVlsLaunchAudio = false;
        bool bHeavyLaunchAudio = false;
        float SplashRadiusUU = 680.f;
        float UnitDamage = 210.f;
        float BuildingDamage = 210.f;
        uint8 MassWeaponClass = 3;
        float CraterRadiusUU = 380.f;
        float FXScaleUU = 580.f;
        float ShakeIntensity = 0.65f;
    };
    TArray<FPendingSalvoShot> PendingSalvoShots;
    TMap<FName, FString> FactionUplinkStyles;
    void LaunchSalvoShotNow(const FPendingSalvoShot& Shot);
    void TickPendingSalvos(float Dt);
    void BindProjectileAudioCallbacks(AWW3ProjectileActor* Proj, EWW3OrdnanceKind Kind, bool bBindFallbackMassiveAudio = false);

    // Wave 3: Mass <-> Entity Cross-Combat Bridge & Unique Entity Registry
    uint32 NextEntityUniqueId = 1000000u;
    TMap<uint32, TWeakObjectPtr<AWW3Entity>> EntityByUniqueId;
    float MassBridgeSyncAccum = 0.f;
    TArray<FWW3ExternalCombatTarget> ExternalTargetsScratch;
    TArray<TPair<uint32, float>> ExternalDamageScratch;
    void SyncMassExternalCombatBridge(UWW3MassBattleSubsystem* MassSys);

    bool LoadManifest();
    bool OverlayLiveSpecJsons();
    void LoadBuiltinFallback();
    void PopulateWW3PagesDevMetadata();
    void PrewarmCoreAssets();
    void ApplyConditionAndWeatherVisuals(bool bForceSunUpdate = false);
    void TickAutoBuild(float Dt);
    void TickTacticalZones(float Dt);
    void TickSoundtrackSceneAnalyzer(float Dt);
    float AutoBuildAccum = 0.f;
    float SoundtrackSceneAccum = 0.f;
    TArray<TPair<FVector, float>> RecentSoundtrackStrikes;
    TArray<float> RecentKillTimestamps;
    float LastHighlightTime = -30.f;
    void SetupEnvironment();
    void ApplyMapThemeTint();
    void ClearMatchActors();
    void SetupMatch();
    void BuildBattlefieldTerrainAndCover(const FVector& Base0, const FVector& Base1);
    void SpawnCoH3EnvironmentDressing(const FVector& Base0, const FVector& Base1);
    void RegisterSettlementNavAndCivilians(const FVector& Base0, const FVector& Base1);
    void SyncWorldFlagpoleNations();
    void SpawnStartingBase(int32 TeamId, const FVector& Center, float FacingYaw);
    void TickEconomy(float Dt);
    void TickTerritoryAndFoW(float Dt);
    void TickInfluenceMap(float Dt);
    void RecomputePower();
    void TickDayNight(float Dt);
    void TickWeather(float Dt);
    void TickAI(int32 TeamId, float Dt);
    void CheckVictory();
    FVector FindBuildSpot(int32 TeamId, float RadiusUU) const;
};
