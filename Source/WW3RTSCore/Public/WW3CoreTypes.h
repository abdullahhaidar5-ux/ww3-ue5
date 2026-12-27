#pragma once

#include "CoreMinimal.h"
#include "WW3CoreTypes.generated.h"

/** Game mode kind per WW3 standing spec (Battle + Test Range + Missions + Tutorial; no Conquest/Campaign). */
UENUM(BlueprintType)
enum class EWW3MatchMode : uint8
{
    Battle,
    TestRange,
    Mission,
    Tutorial
};

/** Directional / positional cover level (CoH3-style: yellow light, green heavy, dugout, garrison). */
UENUM(BlueprintType)
enum class EWW3CoverLevel : uint8
{
    None,
    Light,
    Heavy,
    Dugout,
    Garrison
};

/** Suppression state driven by incoming automatic/HE fire. */
UENUM(BlueprintType)
enum class EWW3SuppressionState : uint8
{
    None,
    Suppressed,
    Pinned
};

/** 4 authoritative WW3 morale doctrines (Zealous NEVER routs). */
UENUM(BlueprintType)
enum class EWW3MoraleDoctrine : uint8
{
    Zealous,          // rout=0 (NEVER routs: IR, RS, DW, RV, KP, OB)
    Professional,     // rout<15% enemy strength (RU, CN, PK, EG, KR, DE, FR, GB, US, JP)
    HomeDefenders,    // rout<8% inside supply area / 20% outside (IN, UA, TR)
    FirepowerReliant  // rout<25%, stronger fire support (SA, AE, IL)
};

/** Neutral capturable structures on Battle maps (TB table in ww3sim.js / economy.json). */
UENUM(BlueprintType)
enum class EWW3CapturableKind : uint8
{
    OilDerrick,    // +$7/s funds, 1500 HP (0.6x when cut)
    Quarry,        // +$7/s funds, 1200 HP (0.6x when cut)
    Mine,          // +$9/s funds, 1200 HP (0.6x when cut)
    PowerPlant,    // +20 power, 1200 HP
    FieldHospital  // heals friendly infantry within 2600 UU (1.5% HP/sec), 1200 HP
};

/** 5 canonical Asymmetric Geopolitical Blocs (indices 0..4 match nations.json asymBlocs). */
UENUM(BlueprintType)
enum class EWW3AsymBloc : uint8
{
    RES = 0, // Axis of Resistance (IR, RS, DW, RV, OB)
    WST = 1, // Western & European (US, GB, FR, DE, IL, UA)
    EUR = 2, // Eurasian (RU, CN, KP)
    IND = 3, // Indo-Pacific (IN, JP, KR, PK)
    MEC = 4  // Middle East Regional (SA, AE, TR, EG)
};

/** Bitmask & index conversion helpers for the 5 canonical WW3 asymmetric blocs. */
namespace WW3BlocMask
{
    static constexpr uint8 MaxBlocIndex = 4u;
    static constexpr uint8 NumBlocs     = 5u;
    static constexpr uint8 RES          = static_cast<uint8>(1u << 0);
    static constexpr uint8 WST          = static_cast<uint8>(1u << 1);
    static constexpr uint8 EUR          = static_cast<uint8>(1u << 2);
    static constexpr uint8 IND          = static_cast<uint8>(1u << 3);
    static constexpr uint8 MEC          = static_cast<uint8>(1u << 4);
    static constexpr uint8 All          = 0xFFu;

    FORCEINLINE uint8 ClampBlocIndex(uint8 BlocIndex)
    {
        return FMath::Min<uint8>(BlocIndex, MaxBlocIndex);
    }

    FORCEINLINE uint8 ToBit(uint8 BlocIndex)
    {
        return static_cast<uint8>(1u << ClampBlocIndex(BlocIndex));
    }

    FORCEINLINE FName IndexToKey(uint8 BlocIndex)
    {
        switch (ClampBlocIndex(BlocIndex))
        {
            case 0: return FName(TEXT("RES"));
            case 1: return FName(TEXT("WST"));
            case 2: return FName(TEXT("EUR"));
            case 3: return FName(TEXT("IND"));
            case 4: return FName(TEXT("MEC"));
            default: return FName(TEXT("RES"));
        }
    }

    FORCEINLINE uint8 KeyToIndex(FName BlocKey)
    {
        if (BlocKey == FName(TEXT("WST"))) return 1u;
        if (BlocKey == FName(TEXT("EUR"))) return 2u;
        if (BlocKey == FName(TEXT("IND"))) return 3u;
        if (BlocKey == FName(TEXT("MEC"))) return 4u;
        return 0u;
    }
}

/** Fog of war cell visibility state. */
UENUM(BlueprintType)
enum class EWW3FoWState : uint8
{
    Unexplored = 0,
    Explored   = 1,
    Visible    = 2
};

/** Active crater that can sever road supply lines until repaired by a Construction Vehicle / Dozer. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3Crater
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) float RadiusUU = 320.f;
    UPROPERTY(BlueprintReadOnly) float RepairProgress = 0.f;
    UPROPERTY(BlueprintReadOnly) bool bCutsSupply = true;
};

/** Road graph node for WW3 supply lines (LG_REACH = 1500 sim px = 15000 UU). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3SupplyNode
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 NodeId = -1;
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) TArray<int32> Neighbors;
    UPROPERTY(BlueprintReadOnly) int32 OwnerTeam = -1;
    UPROPERTY(BlueprintReadOnly) bool bIsSupplySource = false; // HQ or Supply Depot
};

/** Registered capturable site data tracked by UWW3TerritorySubsystem. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3CapturableRecord
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 SiteId = -1;
    UPROPERTY(BlueprintReadOnly) EWW3CapturableKind Kind = EWW3CapturableKind::OilDerrick;
    UPROPERTY(BlueprintReadOnly) FString DisplayName;
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) int32 OwnerTeam = -1; // -1 = neutral
    UPROPERTY(BlueprintReadOnly) int32 CapturingTeam = -1;
    UPROPERTY(BlueprintReadOnly) float CaptureProgress = 0.f; // 0..1
    UPROPERTY(BlueprintReadOnly) float Health = 1200.f;
    UPROPERTY(BlueprintReadOnly) float MaxHealth = 1200.f;
    UPROPERTY(BlueprintReadOnly) bool bCutFromSupply = false;
    UPROPERTY(BlueprintReadOnly) bool bDestroyed = false;
    UPROPERTY() TWeakObjectPtr<AActor> SiteActor;

    /** Canonical max HP by capturable kind (OilDerrick=1500, Quarry/Mine/PowerPlant/FieldHospital=1200). */
    static FORCEINLINE float GetDefaultMaxHealthForKind(EWW3CapturableKind InKind)
    {
        return (InKind == EWW3CapturableKind::OilDerrick) ? 1500.f : 1200.f;
    }
};

/** Leader ability definition (Ayatollah / Dear Leader / Sub-leaders). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3LeaderAbilityDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CooldownSec = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DurationSec = 18.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float RadiusUU = 3200.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float MoraleBoost = 40.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float DamageBonus = 0.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bGrantsFearless = true;
};

/** Skirmish map descriptor parsed from ww3sim.js / MIGRATION_MANIFEST.json. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3MapDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Id;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Theme = TEXT("desert");
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Tag;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MinPlayers = 2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxPlayers = 4;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor GroundTint = FLinearColor(0.58f, 0.50f, 0.36f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FLinearColor FogTint = FLinearColor(0.74f, 0.68f, 0.56f, 1.f);
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float SunPitch = -38.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasWater = true;
};

/** Canonical tactical domain shared across Mass ECS, Pathfinding, Combat, and UI. */
UENUM(BlueprintType)
enum class EWW3UnitDomain : uint8
{
    Ground    = 0,
    Infantry  = 1,
    Naval     = 2,
    Air       = 3,
    Structure = 4
};

/** Unified simulation entity kind across Mass units, static buildings, and territorial towns. */
UENUM(BlueprintType)
enum class EWW3SimEntityKind : uint8
{
    MassUnit = 0,
    Building = 1,
    Town     = 2
};

/** Lightweight handle identifying any deterministic simulation unit or static proxy. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3UnitHandle
{
    GENERATED_BODY()

    UPROPERTY() uint32 DeterministicId = 0;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Core") EWW3SimEntityKind Kind = EWW3SimEntityKind::MassUnit;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Core") EWW3UnitDomain Domain = EWW3UnitDomain::Ground;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Core") int32 TeamId = 0;

    FORCEINLINE bool IsValid() const { return DeterministicId != 0; }
    FORCEINLINE void Reset() { DeterministicId = 0; Generation = 0; }

    FORCEINLINE bool operator==(const FWW3UnitHandle& Other) const
    {
        return DeterministicId == Other.DeterministicId && Generation == Other.Generation && Kind == Other.Kind;
    }

    FORCEINLINE bool operator!=(const FWW3UnitHandle& Other) const
    {
        return !(*this == Other);
    }
};

FORCEINLINE uint32 GetTypeHash(const FWW3UnitHandle& Handle)
{
    return HashCombine(GetTypeHash(Handle.DeterministicId), GetTypeHash(Handle.Generation));
}

/** 3-tier territorial town development progression replacing legacy resource trickle (North Star #4). */
UENUM(BlueprintType)
enum class EWW3TownTier : uint8
{
    None          = 0,
    Outpost       = 1, // Tier 1 Town: +$15/s (Crossroads Outpost if bIsOutpost: +$6/s), 2200 UU supply radius, 1 garrison slot
    LogisticsTown = 2, // Tier 2 Town: Logistics +$26/s or Firebase +$20/s, 3400/3000 UU supply radius, 2 garrison slots
    RegionalHub   = 3  // Tier 3 Town: +$36/s, 4800 UU supply radius, 3 garrison slots
};

/** Tier-2 town specialization fork (Logistics Hub vs Forward Firebase). */
UENUM(BlueprintType)
enum class EWW3TownFork : uint8
{
    None      = 0,
    Logistics = 1, // +$26/s, vehicle repair & ammo resupply aura
    Firebase  = 2  // +$20/s, infantry heal aura, defensive nest & rally spawn
};

/** Runtime state of a single territorial town sector managed by UWW3TownEconomySubsystem. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3TownRecord
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) int32 TownId = -1;
    UPROPERTY(BlueprintReadOnly) FString DisplayName;
    UPROPERTY(BlueprintReadOnly) FVector Location = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) int32 OwnerTeam = -1; // -1 = neutral
    UPROPERTY(BlueprintReadOnly) int32 CapturingTeam = -1;
    UPROPERTY(BlueprintReadOnly) float CaptureProgress = 0.f; // 0..1
    UPROPERTY(BlueprintReadOnly) EWW3TownTier Tier = EWW3TownTier::Outpost;
    UPROPERTY(BlueprintReadOnly) EWW3TownFork Fork = EWW3TownFork::None;
    UPROPERTY(BlueprintReadOnly) EWW3TownFork PendingFork = EWW3TownFork::None;
    UPROPERTY(BlueprintReadOnly) bool bUpgrading = false;
    UPROPERTY(BlueprintReadOnly) float UpgradeRemainingSec = 0.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeTotalSec = 15.f;
    UPROPERTY(BlueprintReadOnly) float Health = 1200.f;
    UPROPERTY(BlueprintReadOnly) float MaxHealth = 1200.f;
    UPROPERTY(BlueprintReadOnly) bool bRazed = false;
    UPROPERTY(BlueprintReadOnly) bool bCutFromSupply = false;
    UPROPERTY(BlueprintReadOnly) bool bContested = false;
    UPROPERTY(BlueprintReadOnly) bool bIsOutpost = false;
    UPROPERTY(BlueprintReadOnly) float IncomePerSec = 15.f;
    UPROPERTY(BlueprintReadOnly) float SupplyRadiusUU = 2200.f;
    UPROPERTY(BlueprintReadOnly) int32 GarrisonSlots = 1;
    UPROPERTY(BlueprintReadOnly) int32 DefenseLevel = 0;
    UPROPERTY() TWeakObjectPtr<AActor> TownActor;
};

/** Descriptor for one of the 20 asymmetric bloc upgrades (4 per bloc x 5 blocs; T2=$900, T3=$1400). */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3BlocUpgradeSpec
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") FName Id = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") uint8 BlocIndex = 0; // 0=RES, 1=WST, 2=EUR, 3=IND, 4=MEC
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") FName BlocKey = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") int32 RequiredTechTier = 2; // 2 or 3
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") int32 Cost = 900;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Tech") FString Description;
};

/** 12 genuinely asymmetric commander perks & bloc doctrine abilities (spending GeneralPoints). */
UENUM(BlueprintType)
enum class EWW3CommanderPerkId : uint8
{
    None                   = 0,
    CashBounty15Pct        = 1,  // Passive: earn 15% of destroyed enemy unit/building cost
    OrbitalReconScan       = 2,  // Active: reveals FoW & stealth in 3200 UU target radius for 20s
    TunnelAmbushDeploy     = 3,  // Active (Axis): spawns stealth infantry+ATGM ambush team at target
    FPVDroneSwarm          = 4,  // Active: launches 6 precision loitering FPV strikes at target area
    EWBlackoutPulse        = 5,  // Active: stuns/disables enemy radar/SAM/weapons in 2400 UU for 12s
    FieldSalvageRecovery   = 6,  // Passive+Active: 25% wreck refund + rapid area repair burst
    MobileIronDome         = 7,  // Active (West/Regional): spawns 25s missile-intercept shield dome
    PrecisionCruiseSalvo   = 8,  // Active: high-penetration anti-armor cruise missile salvo
    FortifiedTownGarrisons = 9,  // Passive: +65% Town HP, +25% town income, auto-repair
    MassConscription       = 10, // Passive: +45% infantry train speed, -20% infantry cost
    ArmoredSpearhead       = 11, // Passive: +18% armor penetration, +15% vehicle speed, +12% tank HP
    ArtilleryOverwatch     = 12  // Passive: +18% artillery/rocket range, +20% splash radius
};

/** Metadata for a single commander perk unlockable via GeneralPoints. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3CommanderPerkDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite) EWW3CommanderPerkId PerkId = EWW3CommanderPerkId::None;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName Key = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Description;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 RequiredTechTier = 1; // 1..3
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 GeneralPointCost = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ActivationFundsCost = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) float CooldownSec = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bPassive = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) uint8 BlocMask = 0xFF; // Bitmask of allowed blocs (0xFF = all)
};

/** Differentiated per-team simulation modifiers computed by UWW3TechAndPerkSubsystem from upgrades + perks. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3TeamModifiers
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) float InfantryDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float VehicleDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float AirDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float AllDamageMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float InfantryHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float VehicleHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float BuildingHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float WeaponRangeMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float ArtilleryRangeMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float MoveSpeedMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float ArmorPenMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float InfantryTrainSpeedMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float VehicleTrainSpeedMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float InfantryCostMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float VehicleCostMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float TownIncomeMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float TownHPMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float SupplyRadiusMult = 1.f;
    UPROPERTY(BlueprintReadOnly) float CashBountyRate = 0.f; // 0.15 = 15% of killed enemy cost
    UPROPERTY(BlueprintReadOnly) float SalvageRefundRate = 0.f; // 0.25 = 25% friendly wreck refund
    UPROPERTY(BlueprintReadOnly) int32 BonusPower = 0;
    UPROPERTY(BlueprintReadOnly) float SuppressionResistMult = 1.f;

    // --- P2 Tech Fork, Bloc Upgrades, Total War & War Momentum modifiers ---
    UPROPERTY(BlueprintReadOnly) float TankApcHPMult = 1.f;                // Heavy Ground fork (+10%), convoyplate (+35%)
    UPROPERTY(BlueprintReadOnly) float AirArtyDroneRangeMult = 1.f;        // Air/Fire fork (+10%)
    UPROPERTY(BlueprintReadOnly) float AntiTankDamageMult = 1.f;           // tandem (+22%)
    UPROPERTY(BlueprintReadOnly) float TankDamageTakenMult = 1.f;          // compkit (0.86), erabricks (0.78), convoyplate (0.82)
    UPROPERTY(BlueprintReadOnly) float MissileDamageTakenMult = 1.f;       // erabricks (0.78), jampods (0.90), laserpods (0.84)
    UPROPERTY(BlueprintReadOnly) float BlastBuildingDamageTakenMult = 1.f; // tunliners (0.70)
    UPROPERTY(BlueprintReadOnly) float VehicleRegenPerSec = 0.f;           // nanocoat (+4 HP/s)
    UPROPERTY(BlueprintReadOnly) float AirRearmSpeedMult = 1.f;            // rapidturn (1.40)
    UPROPERTY(BlueprintReadOnly) float MomentumDmgMult = 1.f;              // War Momentum surge (1.12)
    UPROPERTY(BlueprintReadOnly) float MomentumRofCooldownMult = 1.f;      // War Momentum surge (0.89)
    UPROPERTY(BlueprintReadOnly) float InfantryTotalWarDmgInMult = 1.f;    // Tech T3 Total War body armor (0.85)

    // --- Additional differentiated bloc upgrade modifiers ---
    UPROPERTY(BlueprintReadOnly) float ArtilleryDamageMult = 1.f;          // guidedmun (+20%)
    UPROPERTY(BlueprintReadOnly) float SplashDamageMult = 1.f;             // hvyboost (+15%)
    UPROPERTY(BlueprintReadOnly) float VehicleReloadMult = 1.f;            // autooptics (0.88), rapidturn (0.90)
    UPROPERTY(BlueprintReadOnly) float MarkedTargetDamageMult = 1.f;       // killchain (+15%), dronesens (+18%)
    UPROPERTY(BlueprintReadOnly) float SightRangeMult = 1.f;               // killchain (+12%)
    UPROPERTY(BlueprintReadOnly) float DroneSightRangeMult = 1.f;          // dronesens (+30%)
    UPROPERTY(BlueprintReadOnly) float StealthDetectRadiusMult = 1.f;      // actradar (+25%)
    UPROPERTY(BlueprintReadOnly) float EnemyDetectionRadiusMult = 1.f;     // stealthcoat (0.75)
    UPROPERTY(BlueprintReadOnly) float EWRangeMult = 1.f;                  // jampods (+20%)
    UPROPERTY(BlueprintReadOnly) float SmokeDamageTakenMult = 1.f;         // imprsmoke (0.85)
    UPROPERTY(BlueprintReadOnly) float AirDefenseBypassRate = 0.f;         // decoywh (+0.25)

    void Reset() { *this = FWW3TeamModifiers(); }
};
