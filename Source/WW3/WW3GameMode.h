#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WW3Types.h"
#include "WW3GameMode.generated.h"

class AWW3Entity;
class UStaticMesh;
class UMaterialInterface;
class USoundBase;
class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;

/** Skirmish rules: loads ww3_spec_manifest.json (21 factions), runs the Funds/Power economy, day/night + weather,
 *  production, superweapons, morale bookkeeping and the skirmish AI. */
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
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") TMap<FName, FWW3WeatherDef> WeatherKinds;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Data") FString ManifestPathUsed;
    TMap<FString, float> DamageMatrix; // "weapon|armor" -> multiplier

    // ---- match
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") FName PlayerFaction = TEXT("IR");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") FName EnemyFaction = TEXT("US");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float UUPerSimPx = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") float BaseSeparation = 22000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Match") int32 MaxUnitsPerTeam = 220;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") TArray<FWW3TeamState> Teams;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") int32 WinnerTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Match") float MatchTime = 0.f;

    // ---- economy tunables (overridden by manifest)
    float HQTricklePerSec = 4.f;
    float SupplyTruckLoad = 150.f;
    float SupplyTripSec = 22.f;
    float EconIncomePerSec = 6.f;
    int32 PowerMakeHQ = 10, PowerMakeGen = 30;
    TMap<FName, int32> PowerUse;

    // ---- environment
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float DayCycleSec = 1440.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float StartHour = 9.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float WeatherCycleSec = 420.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Environment") float WeatherChangeChance = 0.35f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Environment") float TimeOfDayHours = 9.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Environment") FWW3WeatherDef CurrentWeather;

    // ---- morale / suppression
    float SuppressedAt = 0.4f, PinnedAt = 0.75f, SuppressionRecover = 0.12f;

    // ---- AI
    float AIThinkSec = 1.f, AIWaveStart = 6.f, AIWaveInc = 1.f, AIFirstWave = 270.f, AIMaxWave = 22.f;
    TArray<FName> AIWavePriority;

    // ---- assets
    UPROPERTY() TObjectPtr<UStaticMesh> CubeMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> CylinderMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> ConeMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> SphereMesh;
    UPROPERTY() TObjectPtr<UStaticMesh> PlaneMesh;
    UPROPERTY() TObjectPtr<UMaterialInterface> BaseMaterial;
    UStaticMesh* GetFallbackMesh(FName Shape) const;
    UStaticMesh* ResolveMesh(const FString& Key, FName Fallback);
    USoundBase* ResolveSound(const FString& Key);
    void PlayCue(const FString& Key, const FVector& Loc, float Volume = 0.6f);

    // ---- registry
    UPROPERTY() TArray<TObjectPtr<AWW3Entity>> Entities;
    void RegisterEntity(AWW3Entity* E);
    void OnEntityDied(AWW3Entity* E, AWW3Entity* Killer);

    // ---- API used by controller / AI / entities
    const FWW3FactionDef* GetFaction(FName Key) const { return Factions.Find(Key); }
    const FWW3FactionDef* GetTeamFaction(int32 TeamId) const;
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
    bool CanFireSuperweapon(int32 TeamId) const;
    float SuperweaponChargeRatio(int32 TeamId) const;
    bool FireSuperweapon(int32 TeamId, const FVector& Target);
    AWW3Entity* FindHQ(int32 TeamId) const;
    int32 CountUnits(int32 TeamId, FName Key = NAME_None) const;
    void SpawnImpactFX(const FVector& Loc, float SizeUU, const FLinearColor& Color, float Life = 0.6f);
    FString GetTimeOfDayString() const;

private:
    UPROPERTY() TObjectPtr<ADirectionalLight> Sun;
    UPROPERTY() TObjectPtr<AExponentialHeightFog> Fog;
    UPROPERTY() TObjectPtr<ASkyLight> SkyLightActor;
    TMap<FString, TObjectPtr<UStaticMesh>> MeshCache;
    TMap<FString, TObjectPtr<USoundBase>> SoundCache;
    TSet<FString> MissingAssets;
    float EconAccum = 0.f, PowerAccum = 0.f, WeatherAccum = 0.f, StatusAccum = 0.f, SoundBudget = 0.f;
    float BaseFogDensity = 0.02f;
    float BaseSunIntensity = 8.f;

    bool LoadManifest();
    void LoadBuiltinFallback();
    void SetupEnvironment();
    void SetupMatch();
    void SpawnStartingBase(int32 TeamId, const FVector& Center, float FacingYaw);
    void TickEconomy(float Dt);
    void RecomputePower();
    void TickDayNight(float Dt);
    void TickWeather(float Dt);
    void TickAI(int32 TeamId, float Dt);
    void CheckVictory();
    FVector FindBuildSpot(int32 TeamId, float RadiusUU) const;
};
