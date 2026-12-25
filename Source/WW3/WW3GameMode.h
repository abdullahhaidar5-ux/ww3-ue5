#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WW3Types.h"
#include "WW3GameMode.generated.h"

class AWW3Entity;
class AWW3CapturableActor;
class AWW3CoverPropActor;
class UStaticMesh;
class USkeletalMesh;
class UMaterialInterface;
class UTexture2D;
class USoundBase;
class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;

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
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedConditionIndex = 1; // 0=Random, 1=Day, 2=Dusk, 3=Night, 4=Live day, 5=Rain, 6=Sandstorm, 7=Snow
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedSeasonIndex = 0;    // 0=Map default, 1=Summer, 2=Autumn mud, 3=Winter snow
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 SelectedPlayerCountMode = 0;// 0=1v1 (500 cap), 1=2v2 (500 cap), 2=4v4 (300 cap)
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") bool bFogOfWarEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 MassUnitsPerSide = 500;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Match") bool bInMainMenu = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float UUPerSimPx = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float BaseSeparation = 22000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 MaxUnitsPerTeam = 500;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") TArray<FWW3TeamState> Teams;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") int32 WinnerTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") float MatchTime = 0.f;

    // ---- CoH3 Tactical Alert Feed (bottom-left above minimap, clickable to jump camera)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|HUD") TArray<FWW3TacticalAlert> TacticalAlerts;
    void PushTacticalAlert(const FString& Title, const FString& Detail, const FVector& WorldLoc, const FLinearColor& Accent = FLinearColor(0.95f, 0.78f, 0.28f, 1.f), float Duration = 9.f);
    void NotifyPlayerUnderAttack(AWW3Entity* Victim);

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
    UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> TacticalRingMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> FXMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> TracerMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> ScorchMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> BlueprintMaterial;
    UPROPERTY() TObjectPtr<UMaterialInterface> MilContainerMaterial;
    UMaterialInterface* GetTacticalRingMaterial();
    UMaterialInterface* GetFXMaterial();
    UMaterialInterface* GetTracerMaterial();
    UMaterialInterface* GetScorchMaterial();
    UMaterialInterface* GetBlueprintMaterial();
    UMaterialInterface* GetMilContainerMaterial();
    UTexture2D* ResolveTexture(const FString& Key);
    UStaticMesh* GetFallbackMesh(FName Shape) const;
    UStaticMesh* ResolveMesh(const FString& Key, FName Fallback);
    USkeletalMesh* ResolveSkeletalMesh(const FString& Key);
    USoundBase* ResolveSound(const FString& Key);
    void PlayCue(const FString& Key, const FVector& Loc, float Volume = 0.6f);

    // ---- registry
    UPROPERTY() TArray<TObjectPtr<AWW3Entity>> Entities;
    UPROPERTY() TArray<TObjectPtr<AWW3CapturableActor>> CapturableActors;
    UPROPERTY() TArray<TObjectPtr<AWW3CoverPropActor>> CoverProps;
    UPROPERTY() TArray<TObjectPtr<AActor>> BattlefieldProps;
    UPROPERTY() TArray<TObjectPtr<AActor>> ScorchActors;
    void RegisterEntity(AWW3Entity* E);
    void OnEntityDied(AWW3Entity* E, AWW3Entity* Killer);

    // ---- public match & command API
    void RestartMatch(EWW3MatchMode NewMode, FName NewPlayerFaction, FName NewEnemyFaction, int32 NewMapIdx);
    void LaunchMassBattle500v500(int32 UnitsPerSide = 500);
    const FWW3FactionDef* GetFaction(FName Key) const { return Factions.Find(Key); }
    const FWW3FactionDef* GetTeamFaction(int32 TeamId) const;
    const FWW3MapDef* GetCurrentMap() const { return Maps.IsValidIndex(SelectedMapIndex) ? &Maps[SelectedMapIndex] : nullptr; }
    FWW3TeamState* GetTeam(int32 TeamId) { return Teams.IsValidIndex(TeamId) ? &Teams[TeamId] : nullptr; }
    const FWW3TeamState* GetTeamConst(int32 TeamId) const { return Teams.IsValidIndex(TeamId) ? &Teams[TeamId] : nullptr; }
    bool AreEnemies(int32 A, int32 B) const { return A != B; }
    float DamageMultiplier(FName Weapon, FName ArmorClass) const;
    AWW3Entity* SpawnEntity(int32 TeamId, FName Key, bool bBuilding, const FVector& Loc, bool bConstructed = true, float Yaw = 0.f);
    bool HasBuilding(int32 TeamId, FName Key, bool bRequireComplete = true) const;
    bool CanBuild(int32 TeamId, FName BuildingKey, FString* OutReason = nullptr) const;
    bool IsPlacementClear(const FVector& Loc, float RadiusUU) const;
    AWW3Entity* TryPlaceBuilding(int32 TeamId, FName BuildingKey, const FVector& Loc, AWW3Entity* Dozer);
    bool TryQueueUnit(AWW3Entity* Building, FName UnitKey, FString* OutReason = nullptr);
    void OnProductionComplete(AWW3Entity* Building, FName UnitKey);
    bool TryResearchUpgrade(int32 TeamId, int32 UpgradeIdx, FString* OutReason = nullptr);
    bool TryActivateLeaderAbility(int32 TeamId, FString* OutMsg = nullptr);
    bool TryUseGeneralPower(int32 TeamId, const FVector& Target, FString* OutMsg = nullptr);
    bool CanFireSuperweapon(int32 TeamId) const;
    float SuperweaponChargeRatio(int32 TeamId) const;
    bool FireSuperweapon(int32 TeamId, const FVector& Target);
    AWW3Entity* FindHQ(int32 TeamId) const;
    AWW3Entity* FindLeader(int32 TeamId) const;
    int32 CountUnits(int32 TeamId, FName Key = NAME_None) const;
    void SpawnImpactFX(const FVector& Loc, float SizeUU, const FLinearColor& Color, float Life = 0.6f);
    void SpawnSmokePuff(const FVector& Loc, float SizeUU, float Life = 1.6f);
    void SpawnDustPuff(const FVector& Loc, float SizeUU, float Life = 1.0f);
    void SpawnScorchMark(const FVector& Loc, float SizeUU);
    void TriggerCameraShake(const FVector& WorldLoc, float Intensity);
    void SpawnProjectile(const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash);
    FString GetTimeOfDayString() const;

private:
    UPROPERTY() TObjectPtr<ADirectionalLight> Sun;
    UPROPERTY() TObjectPtr<AExponentialHeightFog> Fog;
    UPROPERTY() TObjectPtr<ASkyLight> SkyLightActor;
    TMap<FString, TObjectPtr<UStaticMesh>> MeshCache;
    TMap<FString, TObjectPtr<USkeletalMesh>> SkelMeshCache;
    TMap<FString, TObjectPtr<UTexture2D>> TextureCache;
    TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    TSet<FString> MissingAssets;
    TArray<int32> LastCapturableOwners;
    float EconAccum = 0.f, PowerAccum = 0.f, WeatherAccum = 0.f, StatusAccum = 0.f, SoundBudget = 0.f;
    float FoWAccum = 0.f, InfluenceAccum = 0.f, TerritoryAccum = 0.f;
    float UnderAttackAlertCooldown = 0.f;
    float BaseFogDensity = 0.0028f;
    float BaseSunIntensity = 10.5f;

    bool LoadManifest();
    void LoadBuiltinFallback();
    void SetupEnvironment();
    void ApplyMapThemeTint();
    void ClearMatchActors();
    void SetupMatch();
    void BuildBattlefieldTerrainAndCover(const FVector& Base0, const FVector& Base1);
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
