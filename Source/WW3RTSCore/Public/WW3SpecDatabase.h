#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3SpecDatabase.generated.h"

/** Canonical economy, territorial town, capturable, revenue-center, and power parameters loaded from economy.json. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3EconomySpec
{
    GENERATED_BODY()

    FWW3EconomySpec();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float BattleStartCredits = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float ClassicStartCredits = 3000.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HQStipendPerSec = 12.f; // $120 / 10s
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") bool bHarvestersEnabledInBattle = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 HarvCost = 600;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HarvTrainSec = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HarvGatherSec = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HarvBaseLoad = 160.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HarvCutMult = 0.6f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float OutpostIncomePerSec = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT1IncomePerSec = 15.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT2LogisticsIncomePerSec = 26.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT2FirebaseIncomePerSec = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT3IncomePerSec = 36.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT1ToT2Cost = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT1ToT2Sec = 15.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT2ToT3Cost = 600.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float TownT2ToT3Sec = 25.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") TArray<int32> UpkeepPopThresholds;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") TArray<int32> UpkeepRatesBps;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float OilDerrickIncomePerSec = 7.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float OilDerrickHP = 1500.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float QuarryIncomePerSec = 7.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float QuarryHP = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float MineIncomePerSec = 9.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float MineHP = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 PowerPlantBonus = 20;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float PowerPlantHP = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float FieldHospitalHP = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float FieldHospitalHealPctPerSec = 0.015f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float CapturableCutMult = 0.6f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 EconBuildingCost = 2000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float EconBuildingHP = 1100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float EconIncomePerSecFirst = 3.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") TArray<float> EconDiminishingRates;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 PowerMakeHQ = 10;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 PowerMakeGen = 30;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") TMap<FName, int32> PowerUseByKey;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float IndustrialHubIncomePerSec = 24.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float LandmarkIncomePerSec = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float VillageIncomePerSec = 5.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HamletIncomePerSec = 3.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") int32 TownFirstCapBounty = 100;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float PlunderT2Cash = 150.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float PlunderT3Cash = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") float HackerIncomePerSec = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Economy") TMap<FName, float> NationOilIncomeMults;

    int32 GetPowerUseForKey(FName BuildingKey) const;
    float GetEconBuildingIncomePerSec(int32 BuildingIndexZeroBased) const;
    float GetCapturableMaxHP(EWW3CapturableKind Kind) const;
};

/** Structure specification loaded from buildings.json structures + Battle superweapon overrides. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3BuildingSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") FName Key = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") int32 Cost = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float HP = 1000.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float Size = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float BuildSec = 10.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") int32 PowerMake = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") int32 PowerUse = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") FName Requires = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") bool bShoreOnly = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") int32 Capacity = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float IncomePerSec = 0.f;

    // Battle-mode override fields (e.g. uplink: $5000, req airfield / factory if noAir, 40s build, 360s superweapon charge)
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") bool bBattleOverride = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") int32 BattleCost = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float BattleBuildSec = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") FName BattleRequires = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") FName BattleNoAirRequires = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Buildings") float BattleChargeSec = 0.f;

    int32 GetEffectiveCost(bool bBattleMode) const
    {
        return (bBattleMode && bBattleOverride && BattleCost > 0) ? BattleCost : Cost;
    }

    float GetEffectiveBuildSec(bool bBattleMode) const
    {
        return (bBattleMode && bBattleOverride && BattleBuildSec > 0.f) ? BattleBuildSec : BuildSec;
    }

    FName GetEffectiveRequires(bool bBattleMode, bool bNoAirFaction = false) const
    {
        if (bBattleMode && bBattleOverride)
        {
            if (bNoAirFaction && !BattleNoAirRequires.IsNone())
            {
                return BattleNoAirRequires;
            }
            if (!BattleRequires.IsNone())
            {
                return BattleRequires;
            }
        }
        return Requires;
    }
};

/** Single General's Power definition (9 canonical powers in Battle). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3GeneralPowerSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") FName Key = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") int32 UnlockGPCost = 1;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float BaseCooldownSec = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float BaseRadiusSim = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") int32 ActivationCashCost = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") bool bPassive = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") bool bNational = false;

    /** GP cost to advance from CurrentLevel (0->1 = base, 1->2 = base+1, 2->3 = base+2, >=3 = 0). */
    int32 GetCostForNextLevel(int32 CurrentLevel) const
    {
        if (CurrentLevel < 0 || CurrentLevel >= 3)
        {
            return 0;
        }
        return UnlockGPCost + CurrentLevel;
    }
};

/** General rank ladder, 9 General Powers, Momentum, Tech Fork costs, Doctrine BP costs, and 20 Bloc Upgrades loaded from powers.json. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3PowerSystemSpec
{
    GENERATED_BODY()

    FWW3PowerSystemSpec();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<int32> RankXPThresholds;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float PowerOpeningLullSec = 180.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float BunkerBusterLullSec = 300.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<float> LevelEffectScale;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<float> LevelCooldownScale;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<float> BountyPctByLevel;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<FName> ActivePowerOrder;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TMap<FName, FWW3GeneralPowerSpec> GeneralPowers;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float MomentumMax = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float MomentumSurgeDurSec = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float MomentumSurgeDmgMult = 1.12f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") float MomentumSurgeRofMult = 0.89f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") int32 TechForkFirstCost = 1200;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") int32 TechForkSecondCost = 1400;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") int32 TechTotalWarCost = 2400;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<int32> DoctrineBPCosts;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Powers") TArray<FWW3BlocUpgradeSpec> BlocUpgrades;

    const FWW3GeneralPowerSpec* FindPower(FName PowerKey) const
    {
        return GeneralPowers.Find(PowerKey);
    }

    const FWW3BlocUpgradeSpec* FindBlocUpgrade(FName UpgradeId) const
    {
        for (const FWW3BlocUpgradeSpec& Spec : BlocUpgrades)
        {
            if (Spec.Id == UpgradeId)
            {
                return &Spec;
            }
        }
        return nullptr;
    }
};

/** Compact nation metadata loaded from nations.json (22 playable nations across 5 asym blocs). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3NationSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FName Key = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FName AsymBlocKey = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") uint8 AsymBlocIndex = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") EWW3MoraleDoctrine MoraleDoctrine = EWW3MoraleDoctrine::Professional;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bNoAir = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bNoShip = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bTunnels = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bMountainFortress = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bBunkerBuster = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") bool bShiaCheapForts = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") float OilIncomeMult = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FString NationalPowerName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") float NationalPowerCooldownSec = 200.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FString SuperweaponName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") int32 SuperweaponBattleCost = 5000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") float SuperweaponBattleChargeSec = 360.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|Nations") FName SuperweaponBattleReq = TEXT("airfield");
};

/** Test Range sandbox parameters loaded from rules.json testRangeSandbox. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3TestRangeSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") int32 StartFunds = 999999;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") int32 RefillThreshold = 900000;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") int32 RefillValue = 999999;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") float BuildSpeedMult = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") float SuperChargeMult = 30.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") float RespawnSec = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") bool bDefaultInstBuild = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") bool bDefaultInvincible = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Spec|TestRange") bool bDefaultInfAmmo = false;
};

/**
 * Authoritative runtime specification database loaded from Content/Data/Spec/*.json
 * (economy.json, buildings.json, powers.json, nations.json, rules.json).
 * Populates canonical fallback defaults in its constructor so GetOrDefault() is always safe
 * even in headless unit tests or when a spec JSON file is absent.
 */
UCLASS()
class WW3RTSCORE_API UWW3SpecDatabase : public UGameInstanceSubsystem
{
    GENERATED_BODY()

public:
    UWW3SpecDatabase();

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Loads all spec JSONs from OverrideDir (or Content/Data/Spec / -WW3SpecDir= when Dev/Playtest). */
    void ReloadSpecs(const FString& OverrideDir = FString());

    /** Returns the active GameInstance subsystem if available, or nullptr. */
    static const UWW3SpecDatabase* Get(const UObject* WorldContext);

    /** Returns the active GameInstance subsystem if available, otherwise the canonical CDO defaults (never null). */
    static const UWW3SpecDatabase* GetOrDefault(const UObject* WorldContext = nullptr);

    const FWW3EconomySpec& GetEconomy() const { return Economy; }
    const FWW3PowerSystemSpec& GetPowers() const { return Powers; }
    const FWW3TestRangeSpec& GetTestRange() const { return TestRange; }
    const TMap<FName, FWW3BuildingSpec>& GetBuildings() const { return Buildings; }
    const TMap<FName, FWW3NationSpec>& GetNations() const { return Nations; }
    const TArray<FName>& GetPlayableNationOrder() const { return PlayableNationOrder; }

    const FWW3BuildingSpec* FindBuilding(FName BuildingKey) const { return Buildings.Find(BuildingKey); }
    const FWW3NationSpec* FindNation(FName NationKey) const { return Nations.Find(NationKey); }
    uint8 GetNationBlocIndex(FName NationKey) const;

    bool HasLoadedFromDisk() const { return bLoadedAnyFileFromDisk; }
    const FString& GetResolvedSpecDir() const { return ResolvedSpecDir; }

    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") FWW3EconomySpec Economy;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") TMap<FName, FWW3BuildingSpec> Buildings;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") FWW3PowerSystemSpec Powers;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") TMap<FName, FWW3NationSpec> Nations;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") TArray<FName> PlayableNationOrder;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|Spec") FWW3TestRangeSpec TestRange;

private:
    FString ResolvedSpecDir;
    bool bLoadedAnyFileFromDisk = false;

    void PopulateDefaults();
    void PopulateDefaultBuildings();
    void PopulateDefaultNations();

    bool LoadJsonObject(const FString& FilePath, TSharedPtr<class FJsonObject>& OutRoot) const;
    bool ParseEconomyJson(const TSharedPtr<class FJsonObject>& Root);
    bool ParseBuildingsJson(const TSharedPtr<class FJsonObject>& Root);
    bool ParsePowersJson(const TSharedPtr<class FJsonObject>& Root);
    bool ParseNationsJson(const TSharedPtr<class FJsonObject>& Root);
    bool ParseRulesJson(const TSharedPtr<class FJsonObject>& Root);
};
