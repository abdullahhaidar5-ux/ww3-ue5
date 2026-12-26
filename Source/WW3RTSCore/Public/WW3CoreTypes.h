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

/** Neutral capturable structures on Battle maps (TB table in ww3sim.js). */
UENUM(BlueprintType)
enum class EWW3CapturableKind : uint8
{
    OilDerrick,    // +14/s funds
    Quarry,        // +14/s funds
    Mine,          // +18/s funds
    PowerPlant,    // +25 power
    FieldHospital  // heals friendly infantry within 2600 UU (1.5% HP/sec)
};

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
    UPROPERTY(BlueprintReadOnly) float Health = 900.f;
    UPROPERTY(BlueprintReadOnly) float MaxHealth = 900.f;
    UPROPERTY(BlueprintReadOnly) bool bDestroyed = false;
    UPROPERTY() TWeakObjectPtr<AActor> SiteActor;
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
    Outpost       = 1, // Tier 1: +$16/s, 2200 UU supply radius, 1 garrison slot
    LogisticsTown = 2, // Tier 2: +$30/s, 3400 UU supply radius, 2 garrison slots, enables Tech Tier 2
    RegionalHub   = 3  // Tier 3: +$48/s, 4800 UU supply radius, 3 garrison slots, enables Tech Tier 3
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
    UPROPERTY(BlueprintReadOnly) bool bUpgrading = false;
    UPROPERTY(BlueprintReadOnly) float UpgradeRemainingSec = 0.f;
    UPROPERTY(BlueprintReadOnly) float UpgradeTotalSec = 18.f;
    UPROPERTY(BlueprintReadOnly) float Health = 1200.f;
    UPROPERTY(BlueprintReadOnly) float MaxHealth = 1200.f;
    UPROPERTY(BlueprintReadOnly) bool bRazed = false;
    UPROPERTY(BlueprintReadOnly) float IncomePerSec = 16.f;
    UPROPERTY(BlueprintReadOnly) float SupplyRadiusUU = 2200.f;
    UPROPERTY(BlueprintReadOnly) int32 GarrisonSlots = 1;
    UPROPERTY(BlueprintReadOnly) int32 DefenseLevel = 0;
    UPROPERTY() TWeakObjectPtr<AActor> TownActor;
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

    void Reset() { *this = FWW3TeamModifiers(); }
};
