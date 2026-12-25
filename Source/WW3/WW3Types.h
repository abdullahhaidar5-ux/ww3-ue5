#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.h"
#include "WW3Types.generated.h"

UENUM(BlueprintType)
enum class EWW3Category : uint8
{
    Infantry,
    Vehicle,
    Aircraft,
    Naval,
    Building
};

USTRUCT(BlueprintType)
struct FWW3WeaponDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Type = TEXT("none");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Range = 0.f;       // sim px
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CooldownSec = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AntiAir = 0;
};

USTRUCT(BlueprintType)
struct FWW3EntityDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) EWW3Category Category = EWW3Category::Infantry;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Cls;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName ProducedAt;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Requires;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TechTier = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CostFunds = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float BuildTimeSec = 5.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PowerDelta = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HP = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Armor = TEXT("light");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 0.f;       // sim px/s
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 8.f;      // sim px
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Footprint = 0.f;   // buildings, sim px
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FWW3WeaponDef Weapon;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bNoAttack = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bLeader = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString MeshKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> SubMeshKeys;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName MeshFallback = TEXT("Cube");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TextureKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString AudioCueKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> Produces;

    bool IsBuilding() const { return Category == EWW3Category::Building; }
};

USTRUCT(BlueprintType)
struct FWW3UpgradeDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 CostFunds = 1000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ResearchTimeSec = 20.f;
};

USTRUCT(BlueprintType)
struct FWW3GeneralPowerDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CooldownSec = 75.f;
};

USTRUCT(BlueprintType)
struct FWW3SuperweaponDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString BuildingName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChargeSec = 185.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SalvoCount = 6;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 400.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 80.f;    // sim px per impact
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Spread = 150.f;   // sim px
};

USTRUCT(BlueprintType)
struct FWW3MoraleStyle
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key = TEXT("home");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Rout = 0.2f;      // 0 = never routs
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Courage = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Loss = 1.f;
};

USTRUCT(BlueprintType)
struct FWW3FactionDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor Color = FLinearColor::Gray;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName FlagId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PortraitTextureKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString HeroName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString HeroTitle;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName HeroUnitKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PassiveName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PassiveDesc;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DamageMod = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CostMod = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float HPMod = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FWW3MoraleStyle Morale;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FWW3SuperweaponDef Superweapon;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> AIBuildOrder;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWW3UpgradeDef> Upgrades;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWW3GeneralPowerDef> GeneralPowers;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, FWW3EntityDef> Units;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FName, FWW3EntityDef> Buildings;
};

USTRUCT(BlueprintType)
struct FWW3WeatherDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key = TEXT("clear");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name = TEXT("Clear");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Vis = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Acc = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Spd = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float Air = 1.f;
};

USTRUCT()
struct FWW3ProductionItem
{
    GENERATED_BODY()
    UPROPERTY() FName UnitKey;
    UPROPERTY() float Total = 5.f;
    UPROPERTY() float Remaining = 5.f;
};

USTRUCT(BlueprintType)
struct FWW3TacticalAlert
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FString Title;
    UPROPERTY(BlueprintReadOnly) FString Detail;
    UPROPERTY(BlueprintReadOnly) FVector WorldLoc = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FLinearColor Accent = FLinearColor(0.92f, 0.76f, 0.28f, 1.f);
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 8.f;
    UPROPERTY(BlueprintReadOnly) float TotalTime = 8.f;
};

USTRUCT(BlueprintType)
struct FWW3TeamState
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 TeamId = 0;
    UPROPERTY(BlueprintReadOnly) FName Faction;
    UPROPERTY(BlueprintReadOnly) bool bAI = false;
    UPROPERTY(BlueprintReadOnly) bool bDefeated = false;
    UPROPERTY(BlueprintReadOnly) float Funds = 3000.f;
    UPROPERTY(BlueprintReadOnly) float LastIncomePerSec = 0.f;
    UPROPERTY(BlueprintReadOnly) int32 PowerMade = 0;
    UPROPERTY(BlueprintReadOnly) int32 PowerUsed = 0;
    UPROPERTY(BlueprintReadOnly) float Morale = 100.f;
    UPROPERTY(BlueprintReadOnly) float SuperCharge = 0.f;
    UPROPERTY(BlueprintReadOnly) float LeaderAbilityCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float GeneralPowerCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) TArray<FName> ResearchedUpgrades;
    UPROPERTY(BlueprintReadOnly) int32 Kills = 0;
    UPROPERTY(BlueprintReadOnly) int32 Losses = 0;

    // AI state
    float AIThink = 0.f;
    int32 AIBuildIndex = 0;
    float AIWaveSize = 6.f;
    float AIFirstWaveAt = 240.f;
    int32 AIWavesSent = 0;

    bool HasLowPower() const { return PowerUsed > PowerMade; }
    int32 PowerBalance() const { return PowerMade - PowerUsed; }
    bool HasUpgrade(FName UpgradeKey) const { return ResearchedUpgrades.Contains(UpgradeKey); }
};
