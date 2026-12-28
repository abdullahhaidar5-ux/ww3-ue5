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

UENUM(BlueprintType)
enum class EWW3GeopoliticalBloc : uint8
{
    AxisOfResistance = 0,
    WesternEuropean = 1,
    Eurasian = 2,
    IndoPacific = 3,
    MiddleEastRegional = 4
};

UENUM(BlueprintType)
enum class EWW3AIStyle : uint8
{
    Balanced,
    TankRush,
    Guerrilla,
    ArtilleryTurtle,
    AirPower,
    NavalCoastal,
    Random
};

UENUM(BlueprintType)
enum class EWW3InfantryKit : uint8
{
    None,
    Thermobaric,
    AntiDrone,
    AntiTank
};

UENUM(BlueprintType)
enum class EWW3TacticalStance : uint8
{
    Normal,
    Ambush,
    ShootAndScoot,
    Armored,
    PullBack
};

UENUM(BlueprintType)
enum class EWW3StrategicPosture : uint8
{
    None,
    Blitz,
    HoldTheLine,
    DeepStrike
};

UENUM(BlueprintType)
enum class EWW3BattlePlan : uint8
{
    None,
    DeepStrikeDoctrine,
    TotalMobilization
};

UENUM(BlueprintType)
enum class EWW3VisionMode : uint8
{
    Normal,
    NightVision,
    ThermalFLIR
};

UENUM(BlueprintType)
enum class EWW3RevetmentKind : uint8
{
    None,
    AntiAir,
    AntiTank,
    Repair,
    ElectronicWarfare
};

UENUM(BlueprintType)
enum class EWW3VehicleKit : uint8
{
    None,
    DozerBlade,
    HeavyArmor,
    SlatCage,
    HeavyMineRoller
};

UENUM(BlueprintType)
enum class EWW3RoofTurret : uint8
{
    None,
    Bunker,
    SAM,
    Tower
};

UENUM(BlueprintType)
enum class EWW3SpyJob : uint8
{
    StealFunds,
    StealResearch,
    Sabotage,
    CaptureBuilding,
    HijackUnit
};

UENUM(BlueprintType)
enum class EWW3TestRangeAI : uint8
{
    Passive = 0,    // Enemy stands still and does not shoot back
    DefendOnly = 1, // Enemy holds position and returns fire within weapon range
    Easy = 2,       // Full skirmish AI (Easy)
    Normal = 3,     // Full skirmish AI (Normal)
    Hard = 4,       // Full skirmish AI (Hard)
    Brutal = 5      // Full skirmish AI (Brutal)
};

USTRUCT(BlueprintType)
struct FWW3ForceCommanderDef
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Title;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString PassiveDesc;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString LastStandName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString LastStandDesc;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float PassiveIncomePerSec = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DmgBonus = 0.05f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float SpeedBonus = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float RangeBonus = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bPermanentIfLost = true;
};

USTRUCT(BlueprintType)
struct FWW3FloatingCombatText
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FString Text;
    UPROPERTY(BlueprintReadOnly) FVector WorldLoc = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor::White;
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 1.6f;
    UPROPERTY(BlueprintReadOnly) float TotalTime = 1.6f;
};

USTRUCT(BlueprintType)
struct FWW3SmokeZone
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) float RadiusUU = 720.f;
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 14.f;
};

USTRUCT(BlueprintType)
struct FWW3RevetmentZone
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Team = 0;
    UPROPERTY(BlueprintReadOnly) EWW3RevetmentKind Kind = EWW3RevetmentKind::None;
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) float RadiusUU = 1400.f;
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 180.f;
    UPROPERTY(BlueprintReadOnly) bool bMissileIntercept = false;
    UPROPERTY(BlueprintReadOnly) float InterceptCooldown = 0.f;
};

USTRUCT(BlueprintType)
struct FWW3ReconScanZone
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Team = 0;
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) float RadiusUU = 3200.f;
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 20.f;
};

USTRUCT(BlueprintType)
struct FWW3TeamPing
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) int32 Kind = 0; // 0=Attack(,), 1=Defend(.), 2=Move(/)
    UPROPERTY(BlueprintReadOnly) FVector WorldLoc = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FString Label;
    UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor::Red;
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 12.f;
};

USTRUCT(BlueprintType)
struct FWW3MapStroke
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FVector StartWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FVector EndWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor(0.98f, 0.82f, 0.24f, 1.f);
    UPROPERTY(BlueprintReadOnly) float TimeRemaining = 25.f;
};

USTRUCT(BlueprintType)
struct FWW3MedalDef
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FName Id;
    UPROPERTY(BlueprintReadOnly) FString Name;
    UPROPERTY(BlueprintReadOnly) FString Description;
    UPROPERTY(BlueprintReadOnly) bool bUnlocked = false;
};

USTRUCT(BlueprintType)
struct FWW3PlayerProfile
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadWrite) FString Callsign = TEXT("COMMANDER");
    UPROPERTY(BlueprintReadWrite) int32 ColorIndex = 0;   // 0..12 (13 colors)
    UPROPERTY(BlueprintReadWrite) int32 EmblemIndex = 0;  // 0..10 (11 emblems)
    UPROPERTY(BlueprintReadWrite) int32 MatchesPlayed = 0;
    UPROPERTY(BlueprintReadWrite) int32 MatchesWon = 0;
    UPROPERTY(BlueprintReadWrite) int32 HighlightsSaved = 0;
    UPROPERTY(BlueprintReadWrite) TArray<FName> UnlockedMedals;
};

UENUM(BlueprintType)
enum class EWW3EditorBrush : uint8
{
    Move = 0,
    RaiseRidge,
    LowerWater,
    Flatten,
    River,
    Bridge,
    Road,
    Forest,
    Rocks,
    Town,
    Oil,
    Hamlet,
    Supply,
    Start,
    Erase
};

USTRUCT(BlueprintType)
struct FWW3EditorPropRecord
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadWrite) EWW3EditorBrush Brush = EWW3EditorBrush::Forest;
    UPROPERTY(BlueprintReadWrite) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadWrite) float Scale = 1.f;
    UPROPERTY(BlueprintReadWrite) float Yaw = 0.f;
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
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSingleModelSquad = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bForceCommander = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bStealth = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAirOnly = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSpy = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bDroneCarrier = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAircraftCarrier = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bSubmarine = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bEWJammer = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bIronDome = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bTunnelNetwork = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMountainFortress = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TransportCapacity = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCarryVehicles = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAllowedInBattle = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bOnePerMatchPermanent = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 UnitLimit = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxAmmo = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GeneralRankGate = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinRange = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasSmoke = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString MeshKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> SubMeshKeys;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName MeshFallback = TEXT("Cube");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TextureKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString AudioCueKey;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FName> Produces;

    bool IsBuilding() const { return Category == EWW3Category::Building; }
    bool IsSingleModelInfantry() const
    {
        if (Key == TEXT("champ") && !bForceCommander) return false;
        return bLeader || bForceCommander || bSingleModelSquad
            || Key == TEXT("hero") || Key == TEXT("cleric") || Cls == TEXT("hero");
    }
    bool IsForceCommanderUnit() const { return bForceCommander || (bLeader && !bSingleModelSquad && !bSpy); }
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
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bNoAir = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bNoShip = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bShiaCheapForts = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bTunnels = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHiddenPost = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bMountainFortress = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FWW3MoraleStyle Morale;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) EWW3GeopoliticalBloc Bloc = EWW3GeopoliticalBloc::WesternEuropean;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FWW3ForceCommanderDef Commander;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString BlocSignatureName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString BlocSignatureDesc;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BlocSignatureCost = 400;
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
    UPROPERTY(BlueprintReadOnly) float AirborneCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float RepairPowerCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float BunkerBusterCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float NationPowerCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float BlocSignatureCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) TArray<FName> ResearchedUpgrades;
    UPROPERTY(BlueprintReadOnly) int32 Kills = 0;
    UPROPERTY(BlueprintReadOnly) int32 Losses = 0;

    // ww3rts.pages.dev Permanent Force Commander, Geopolitical Blocs, Tech Ladder, Ranks & Auto-Build
    UPROPERTY(BlueprintReadOnly) bool bCommanderLost = false;
    UPROPERTY(BlueprintReadOnly) float BattlePoints = 40.f;
    UPROPERTY(BlueprintReadOnly) int32 GeneralXP = 0;
    UPROPERTY(BlueprintReadOnly) int32 GeneralRank = 1;
    UPROPERTY(BlueprintReadOnly) int32 GeneralPoints = 1;
    UPROPERTY(BlueprintReadOnly) int32 TechTier = 1;
    UPROPERTY(BlueprintReadOnly) int32 TownsOwned = 0;
    UPROPERTY(BlueprintReadOnly) int32 HighestTownTier = 0;
    UPROPERTY(BlueprintReadOnly) FWW3TeamModifiers ActiveMods;
    UPROPERTY(BlueprintReadOnly) bool bTechHeavyGround = false;
    UPROPERTY(BlueprintReadOnly) bool bTechAirFire = false;
    UPROPERTY(BlueprintReadOnly) bool bTechTotalWar = false;
    UPROPERTY(BlueprintReadOnly) int32 BlocDoctrineLevel = 0; // 0..3 (R1, R2, R3)
    UPROPERTY(BlueprintReadOnly) int32 BlocEconBuilt = 0;     // max 4
    UPROPERTY(BlueprintReadOnly) EWW3StrategicPosture ActivePosture = EWW3StrategicPosture::None;
    UPROPERTY(BlueprintReadOnly) EWW3BattlePlan PermanentPlan = EWW3BattlePlan::None;
    UPROPERTY(BlueprintReadOnly) float SurgeProdTimer = 0.f;
    UPROPERTY(BlueprintReadOnly) float SurgeRetoolTimer = 0.f;
    UPROPERTY(BlueprintReadOnly) float EmergencyFundPenaltyTimer = 0.f;
    UPROPERTY(BlueprintReadOnly) EWW3AIStyle AIStyle = EWW3AIStyle::Balanced;
    UPROPERTY(BlueprintReadOnly) float Momentum = 0.f;
    UPROPERTY(BlueprintReadOnly) float MomentumSurgeTimer = 0.f;
    UPROPERTY(BlueprintReadOnly) float SurgeOrderCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float EmergencyFundCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float DenyPositionCooldown = 0.f;
    UPROPERTY(BlueprintReadOnly) float PlanCooldown = 0.f;
    UPROPERTY() TArray<FName> PermanentOnePerMatchLost;
    UPROPERTY() TMap<FName, int32> AutoBuildTargets;
    UPROPERTY() TArray<FName> TunnelStoredUnitKeys;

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
