#include "WW3SpecDatabase.h"
#include "WW3BuildChannel.h"
#include "WW3RTSCoreModule.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    bool TryGetFloatField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, float& OutVal)
    {
        if (!Obj.IsValid())
        {
            return false;
        }
        double Raw = 0.0;
        if (Obj->TryGetNumberField(FieldName, Raw))
        {
            OutVal = static_cast<float>(Raw);
            return true;
        }
        return false;
    }

    bool TryGetIntField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, int32& OutVal)
    {
        if (!Obj.IsValid())
        {
            return false;
        }
        double Raw = 0.0;
        if (Obj->TryGetNumberField(FieldName, Raw))
        {
            OutVal = FMath::RoundToInt(static_cast<float>(Raw));
            return true;
        }
        return false;
    }

    bool TryGetFlagBoolField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, bool& OutVal)
    {
        if (!Obj.IsValid())
        {
            return false;
        }
        bool BoolRaw = false;
        if (Obj->TryGetBoolField(FieldName, BoolRaw))
        {
            OutVal = BoolRaw;
            return true;
        }
        double NumRaw = 0.0;
        if (Obj->TryGetNumberField(FieldName, NumRaw))
        {
            OutVal = (NumRaw != 0.0);
            return true;
        }
        return false;
    }

    EWW3MoraleDoctrine ParseMoraleDoctrine(const FString& Key)
    {
        if (Key.Equals(TEXT("zeal"), ESearchCase::IgnoreCase)) return EWW3MoraleDoctrine::Zealous;
        if (Key.Equals(TEXT("home"), ESearchCase::IgnoreCase)) return EWW3MoraleDoctrine::HomeDefenders;
        if (Key.Equals(TEXT("fire"), ESearchCase::IgnoreCase)) return EWW3MoraleDoctrine::FirepowerReliant;
        return EWW3MoraleDoctrine::Professional;
    }
}

FWW3EconomySpec::FWW3EconomySpec()
{
    UpkeepPopThresholds = { 0, 26, 51, 76, 100 };
    UpkeepRatesBps      = { 0, 500, 1000, 1400, 1800 };
    EconDiminishingRates = { 1.0f, 0.75f, 0.55f, 0.40f };

    PowerUseByKey.Reserve(5);
    PowerUseByKey.Add(FName(TEXT("sam")),      8);
    PowerUseByKey.Add(FName(TEXT("coast")),    8);
    PowerUseByKey.Add(FName(TEXT("uplink")),  20);
    PowerUseByKey.Add(FName(TEXT("radio")),    5);
    PowerUseByKey.Add(FName(TEXT("airfield")), 10);

    NationOilIncomeMults.Reserve(2);
    NationOilIncomeMults.Add(FName(TEXT("SA")), 1.4f);
    NationOilIncomeMults.Add(FName(TEXT("AE")), 1.25f);
}

int32 FWW3EconomySpec::GetPowerUseForKey(FName BuildingKey) const
{
    if (const int32* Found = PowerUseByKey.Find(BuildingKey))
    {
        return *Found;
    }
    return 0;
}

float FWW3EconomySpec::GetEconBuildingIncomePerSec(int32 BuildingIndexZeroBased) const
{
    if (BuildingIndexZeroBased < 0)
    {
        return 0.f;
    }
    if (EconDiminishingRates.Num() == 0)
    {
        return EconIncomePerSecFirst;
    }
    const int32 ClampedIdx = FMath::Min(BuildingIndexZeroBased, EconDiminishingRates.Num() - 1);
    return EconIncomePerSecFirst * EconDiminishingRates[ClampedIdx];
}

float FWW3EconomySpec::GetCapturableMaxHP(EWW3CapturableKind Kind) const
{
    switch (Kind)
    {
        case EWW3CapturableKind::OilDerrick:    return OilDerrickHP;
        case EWW3CapturableKind::Quarry:        return QuarryHP;
        case EWW3CapturableKind::Mine:          return MineHP;
        case EWW3CapturableKind::PowerPlant:    return PowerPlantHP;
        case EWW3CapturableKind::FieldHospital: return FieldHospitalHP;
        default:                                return 1200.f;
    }
}

FWW3PowerSystemSpec::FWW3PowerSystemSpec()
{
    RankXPThresholds   = { 0, 2500, 7000, 14000, 24000, 38000, 56000, 80000, 110000 };
    LevelEffectScale   = { 1.0f, 1.4f, 1.8f };
    LevelCooldownScale = { 1.0f, 0.8f, 0.6f };
    BountyPctByLevel   = { 0.15f, 0.22f, 0.30f };
    DoctrineBPCosts    = { 100, 220, 380 };

    ActivePowerOrder = {
        FName(TEXT("bounty")),
        FName(TEXT("recon")),
        FName(TEXT("repair")),
        FName(TEXT("para")),
        FName(TEXT("barrage")),
        FName(TEXT("mil")),
        FName(TEXT("smug")),
        FName(TEXT("bb")),
        FName(TEXT("nat"))
    };

    auto AddPower = [this](const TCHAR* KeyStr, const TCHAR* Name, const TCHAR* Desc,
                           int32 GPCost, float BaseCD, float RadiusSim, int32 CashCost, bool bPassive, bool bNational)
    {
        FWW3GeneralPowerSpec Spec;
        Spec.Key                = FName(KeyStr);
        Spec.DisplayName        = Name;
        Spec.Description        = Desc;
        Spec.UnlockGPCost       = GPCost;
        Spec.BaseCooldownSec    = BaseCD;
        Spec.BaseRadiusSim      = RadiusSim;
        Spec.ActivationCashCost = CashCost;
        Spec.bPassive           = bPassive;
        Spec.bNational          = bNational;
        GeneralPowers.Add(Spec.Key, Spec);
    };

    GeneralPowers.Reserve(9);
    AddPower(TEXT("bounty"),  TEXT("Cash Bounty"),       TEXT("Earn 15% of the cost of every enemy you destroy"), 1,   0.f,   0.f,    0, true,  false);
    AddPower(TEXT("recon"),   TEXT("Recon Sweep"),       TEXT("Reveal an area for 25 seconds"),                   1,  90.f, 450.f,    0, false, false);
    AddPower(TEXT("repair"),  TEXT("Emergency Repair"),  TEXT("Restore 60% health to your forces in an area"),    1, 120.f, 230.f,    0, false, false);
    AddPower(TEXT("para"),    TEXT("Paradrop"),          TEXT("Drop 5 infantry anywhere on land"),                2, 150.f,   0.f,    0, false, false);
    AddPower(TEXT("barrage"), TEXT("Artillery Barrage"), TEXT("10 shells over a wide area or firing corridor"),   2, 170.f, 180.f,    0, false, false);
    AddPower(TEXT("mil"),     TEXT("Proxy Militia"),     TEXT("Call in local fighters at a spot near your base"), 2, 240.f, 110.f,    0, false, false);
    AddPower(TEXT("smug"),    TEXT("Smuggling Route"),   TEXT("Open a back-channel cash route near your base"),   2, 260.f,  90.f,    0, false, false);
    AddPower(TEXT("bb"),      TEXT("Bunker Buster"),     TEXT("Two guided heavy bombs; destroys Mountain Forts"), 3, 420.f,  70.f, 2200, false, false);
    AddPower(TEXT("nat"),     TEXT("National Power"),    TEXT("Nation-specific signature general power"),         3, 200.f, 150.f,    0, false, true);

    auto AddBlocUpg = [this](const TCHAR* IdStr, uint8 BlocIdx, const TCHAR* BlocStr, int32 Tier, int32 Cost, const TCHAR* Name, const TCHAR* Desc)
    {
        FWW3BlocUpgradeSpec U;
        U.Id               = FName(IdStr);
        U.BlocIndex        = BlocIdx;
        U.BlocKey          = FName(BlocStr);
        U.RequiredTechTier = Tier;
        U.Cost             = Cost;
        U.DisplayName      = Name;
        U.Description      = Desc;
        BlocUpgrades.Add(U);
    };

    BlocUpgrades.Reserve(20);
    // Bloc 0: RES (Axis of Resistance)
    AddBlocUpg(TEXT("tandem"),      0, TEXT("RES"), 2,  900, TEXT("Tandem Warheads"),         TEXT("+22% infantry AT and rocket damage against armor."));
    AddBlocUpg(TEXT("imprsmoke"),   0, TEXT("RES"), 2,  900, TEXT("Improvised Smoke Packs"),  TEXT("Infantry and AT teams pop thicker smoke and take -15% damage in smoke."));
    AddBlocUpg(TEXT("tunliners"),   0, TEXT("RES"), 3, 1400, TEXT("Hardened Tunnel Liners"),  TEXT("Tunnels, posts, and stashes take 30% less blast damage and heal troops faster."));
    AddBlocUpg(TEXT("decoywh"),     0, TEXT("RES"), 3, 1400, TEXT("Decoy Warheads"),          TEXT("Rockets and artillery bypass 25% of enemy air-defense interception."));

    // Bloc 1: WST (Western & European)
    AddBlocUpg(TEXT("compkit"),     1, TEXT("WST"), 2,  900, TEXT("Composite Armor Kits"),    TEXT("Tanks and APCs take 14% less incoming damage."));
    AddBlocUpg(TEXT("killchain"),   1, TEXT("WST"), 2,  900, TEXT("Digital Kill-Chain"),      TEXT("+15% damage against marked or spotted targets and +12% sight."));
    AddBlocUpg(TEXT("stealthcoat"), 1, TEXT("WST"), 3, 1400, TEXT("Stealth Coatings"),        TEXT("Aircraft and recon units reduce enemy detection radius by 25%."));
    AddBlocUpg(TEXT("guidedmun"),   1, TEXT("WST"), 3, 1400, TEXT("Guided Munitions"),        TEXT("+20% artillery, jet, and helicopter weapon damage."));

    // Bloc 2: EUR (Eurasian)
    AddBlocUpg(TEXT("erabricks"),   2, TEXT("EUR"), 2,  900, TEXT("Reactive Armor Bricks"),   TEXT("Tanks and heavy vehicles take 22% less AT and missile damage."));
    AddBlocUpg(TEXT("jampods"),     2, TEXT("EUR"), 2,  900, TEXT("Electronic Jammer Pods"),  TEXT("Vehicles slow incoming drone/missile lock and extend EW range +20%."));
    AddBlocUpg(TEXT("hvyboost"),    2, TEXT("EUR"), 3, 1400, TEXT("Heavy Rocket Boosters"),   TEXT("Artillery and rocket launchers gain +18% range and +15% splash damage."));
    AddBlocUpg(TEXT("dualshift"),   2, TEXT("EUR"), 3, 1400, TEXT("Dual-Shift Assembly"),     TEXT("War Factories build 15% faster across the board."));

    // Bloc 3: IND (Indo-Pacific)
    AddBlocUpg(TEXT("alltreads"),   3, TEXT("IND"), 2,  900, TEXT("All-Terrain Treads"),      TEXT("Ground vehicles gain +12% speed and ignore rough terrain slowdown."));
    AddBlocUpg(TEXT("autooptics"),  3, TEXT("IND"), 2,  900, TEXT("Auto-Targeting Optics"),   TEXT("+12% fire rate and accuracy for tanks, AA, and ships."));
    AddBlocUpg(TEXT("actradar"),    3, TEXT("IND"), 3, 1400, TEXT("Active Radar Network"),    TEXT("+25% stealth detection radius and +12% AA/SAM reach."));
    AddBlocUpg(TEXT("nanocoat"),    3, TEXT("IND"), 3, 1400, TEXT("Self-Repair Nanocoating"), TEXT("All vehicles slowly mend 4 HP/s when out of combat."));

    // Bloc 4: MEC (Middle East Regional)
    AddBlocUpg(TEXT("convoyplate"), 4, TEXT("MEC"), 2,  900, TEXT("Armored Convoy Plating"),    TEXT("Supply trucks and APCs gain +35% HP and -18% incoming damage."));
    AddBlocUpg(TEXT("rapidturn"),   4, TEXT("MEC"), 2,  900, TEXT("Rapid-Turnaround Crews"),    TEXT("Airfields rearm jets 40% faster and vehicles reload 10% faster."));
    AddBlocUpg(TEXT("laserpods"),   4, TEXT("MEC"), 3, 1400, TEXT("Active-Defense Laser Pods"), TEXT("Vehicles and aircraft intercept missiles more often and take -16% missile damage."));
    AddBlocUpg(TEXT("dronesens"),   4, TEXT("MEC"), 3, 1400, TEXT("Precision Drone Sensors"),   TEXT("Drones spot 30% farther and grant +18% artillery damage to marked foes."));
}

UWW3SpecDatabase::UWW3SpecDatabase()
{
    PopulateDefaults();
}

void UWW3SpecDatabase::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ReloadSpecs();
}

void UWW3SpecDatabase::Deinitialize()
{
    Super::Deinitialize();
}

const UWW3SpecDatabase* UWW3SpecDatabase::Get(const UObject* WorldContext)
{
    if (!WorldContext)
    {
        return nullptr;
    }

    if (UGameInstance* DirectGI = Cast<UGameInstance>(const_cast<UObject*>(WorldContext)))
    {
        return DirectGI->GetSubsystem<UWW3SpecDatabase>();
    }

    if (const UWorld* World = WorldContext->GetWorld())
    {
        if (UGameInstance* GI = World->GetGameInstance())
        {
            return GI->GetSubsystem<UWW3SpecDatabase>();
        }
    }
    return nullptr;
}

const UWW3SpecDatabase* UWW3SpecDatabase::GetOrDefault(const UObject* WorldContext)
{
    if (const UWW3SpecDatabase* Active = Get(WorldContext))
    {
        return Active;
    }
    return GetDefault<UWW3SpecDatabase>();
}

uint8 UWW3SpecDatabase::GetNationBlocIndex(FName NationKey) const
{
    if (const FWW3NationSpec* Found = Nations.Find(NationKey))
    {
        return WW3BlocMask::ClampBlocIndex(Found->AsymBlocIndex);
    }
    return 0u;
}

void UWW3SpecDatabase::PopulateDefaults()
{
    Economy   = FWW3EconomySpec();
    Powers    = FWW3PowerSystemSpec();
    TestRange = FWW3TestRangeSpec();
    PopulateDefaultBuildings();
    PopulateDefaultNations();
}

void UWW3SpecDatabase::PopulateDefaultBuildings()
{
    Buildings.Reset();
    Buildings.Reserve(17);

    auto AddBld = [this](const TCHAR* KeyStr, const TCHAR* Name, int32 Cost, float HP, float Size, float BuildSec,
                         int32 PowMake, int32 PowUse, const TCHAR* ReqStr, bool bShore, int32 Cap, float IncPerSec)
    {
        FWW3BuildingSpec B;
        B.Key          = FName(KeyStr);
        B.DisplayName  = Name;
        B.Cost         = Cost;
        B.HP           = HP;
        B.Size         = Size;
        B.BuildSec     = BuildSec;
        B.PowerMake    = PowMake;
        B.PowerUse     = PowUse;
        B.Requires     = (ReqStr && ReqStr[0] != TEXT('\0')) ? FName(ReqStr) : NAME_None;
        B.bShoreOnly   = bShore;
        B.Capacity     = Cap;
        B.IncomePerSec = IncPerSec;
        Buildings.Add(B.Key, B);
    };

    AddBld(TEXT("hq"),       TEXT("Command HQ"),              2000, 3000.f, 103.f, 30.f, 10,  0, nullptr,          false, 0, 0.f);
    AddBld(TEXT("barracks"), TEXT("Barracks"),                 500,  900.f,  69.f,  8.f,  0,  0, nullptr,          false, 0, 0.f);
    AddBld(TEXT("gen"),      TEXT("Power Generator"),          500,  700.f,  53.f,  8.f, 30,  0, nullptr,          false, 0, 0.f);
    AddBld(TEXT("factory"),  TEXT("War Factory"),             1200, 1400.f,  87.f, 12.f,  0,  0, TEXT("barracks"), false, 0, 0.f);
    AddBld(TEXT("airfield"), TEXT("Airfield"),                1500, 1500.f, 110.f, 15.f,  0, 10, TEXT("factory"),  false, 0, 0.f);
    AddBld(TEXT("shipyard"), TEXT("Shipyard"),                1200, 1400.f,  81.f, 12.f,  0,  0, TEXT("barracks"), true,  0, 0.f);
    AddBld(TEXT("turret"),   TEXT("Defense Gun"),              600,  750.f,  39.f,  6.f,  0,  0, TEXT("barracks"), false, 0, 0.f);
    AddBld(TEXT("sam"),      TEXT("Anti-Air Missile Site"),    700,  650.f,  39.f,  7.f,  0,  8, TEXT("barracks"), false, 0, 0.f);
    AddBld(TEXT("coast"),    TEXT("Coastal Missile Battery"), 1000,  800.f,  39.f, 12.f,  0,  8, TEXT("barracks"), true,  0, 0.f);
    AddBld(TEXT("tunnel"),   TEXT("Tunnel Network"),           600,  900.f,  46.f,  9.f,  0,  0, TEXT("barracks"), false, 0, 0.f);
    AddBld(TEXT("radio"),    TEXT("Radio & TV Station"),      1500, 1100.f,  51.f, 14.f,  0,  5, TEXT("barracks"), false, 0, 0.f);
    AddBld(TEXT("uplink"),   TEXT("Strike Center"),           2500, 1800.f,  81.f, 20.f,  0, 20, TEXT("factory"),  false, 0, 0.f);
    AddBld(TEXT("depot"),    TEXT("Supply Depot"),             600, 1000.f,  62.f,  8.f,  0,  0, nullptr,          false, 0, 0.f);
    AddBld(TEXT("garrison"), TEXT("Garrisoned Building"),        0,  800.f,  36.f,  1.f,  0,  0, nullptr,          false, 0, 0.f);
    AddBld(TEXT("econ"),     TEXT("Revenue Center"),          2000, 1100.f,  67.f, 25.f,  0,  0, TEXT("factory"),  false, 0, 3.5f);
    AddBld(TEXT("fort"),     TEXT("Mountain Fortress"),       2600, 5000.f,  57.f, 30.f,  0,  0, TEXT("factory"),  false, 0, 0.f);
    AddBld(TEXT("bunker"),   TEXT("Bunker"),                   400, 1100.f,  53.f,  8.f,  0,  0, TEXT("barracks"), false, 5, 0.f);

    if (FWW3BuildingSpec* Uplink = Buildings.Find(FName(TEXT("uplink"))))
    {
        Uplink->bBattleOverride     = true;
        Uplink->BattleCost          = 5000;
        Uplink->BattleBuildSec      = 40.f;
        Uplink->BattleRequires      = FName(TEXT("airfield"));
        Uplink->BattleNoAirRequires = FName(TEXT("factory"));
        Uplink->BattleChargeSec     = 360.f;
    }
}

void UWW3SpecDatabase::PopulateDefaultNations()
{
    Nations.Reset();
    PlayableNationOrder.Reset();
    Nations.Reserve(22);
    PlayableNationOrder.Reserve(22);

    auto AddNat = [this](const TCHAR* KeyStr, const TCHAR* Name, const TCHAR* BlocStr, EWW3MoraleDoctrine Morale,
                         bool bNoAir, bool bNoShip, bool bTunnels, bool bFort, bool bBB, bool bShiaForts,
                         float OilMult, const TCHAR* NatPowName, float NatPowCD, const TCHAR* SwReq)
    {
        FWW3NationSpec N;
        N.Key                       = FName(KeyStr);
        N.DisplayName               = Name;
        N.AsymBlocKey               = FName(BlocStr);
        N.AsymBlocIndex             = WW3BlocMask::KeyToIndex(N.AsymBlocKey);
        N.MoraleDoctrine            = Morale;
        N.bNoAir                    = bNoAir;
        N.bNoShip                   = bNoShip;
        N.bTunnels                  = bTunnels;
        N.bMountainFortress         = bFort;
        N.bBunkerBuster             = bBB;
        N.bShiaCheapForts           = bShiaForts;
        N.OilIncomeMult             = OilMult;
        N.NationalPowerName         = NatPowName;
        N.NationalPowerCooldownSec  = NatPowCD;
        N.SuperweaponBattleCost     = 5000;
        N.SuperweaponBattleChargeSec = 360.f;
        N.SuperweaponBattleReq      = FName(SwReq);
        Nations.Add(N.Key, N);
        PlayableNationOrder.Add(N.Key);
    };

    // RES (Bloc 0)
    AddNat(TEXT("IR"), TEXT("Iran"),                 TEXT("RES"), EWW3MoraleDoctrine::Zealous,          false, false, true,  true,  false, true,  1.0f,  TEXT("Shahed Swarm"),         200.f, TEXT("airfield"));
    AddNat(TEXT("RS"), TEXT("Hezbollah"),            TEXT("RES"), EWW3MoraleDoctrine::Zealous,          true,  true,  true,  true,  false, true,  1.0f,  TEXT("Labbayk Ya Hussein"),   200.f, TEXT("factory"));
    AddNat(TEXT("DW"), TEXT("Ansarallah"),           TEXT("RES"), EWW3MoraleDoctrine::Zealous,          true,  true,  true,  true,  false, true,  1.0f,  TEXT("Desert Raid"),          190.f, TEXT("factory"));
    AddNat(TEXT("RV"), TEXT("Kata'ib Hezbollah"),    TEXT("RES"), EWW3MoraleDoctrine::Zealous,          true,  true,  false, false, false, true,  1.0f,  TEXT("Marsh Rocket Salvo"),   180.f, TEXT("factory"));
    AddNat(TEXT("OB"), TEXT("Hamas"),                TEXT("RES"), EWW3MoraleDoctrine::Zealous,          true,  true,  true,  false, false, true,  1.0f,  TEXT("Rubble Cover"),         200.f, TEXT("factory"));
    // WST (Bloc 1)
    AddNat(TEXT("US"), TEXT("United States"),        TEXT("WST"), EWW3MoraleDoctrine::Professional,     false, false, false, false, true,  false, 1.0f,  TEXT("Shock and Awe"),        200.f, TEXT("airfield"));
    AddNat(TEXT("GB"), TEXT("United Kingdom"),       TEXT("WST"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("SAS Raid"),             200.f, TEXT("airfield"));
    AddNat(TEXT("FR"), TEXT("France"),               TEXT("WST"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("Rafale Strike"),        200.f, TEXT("airfield"));
    AddNat(TEXT("DE"), TEXT("Germany"),              TEXT("WST"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("Panzer Reserve"),       230.f, TEXT("airfield"));
    AddNat(TEXT("IL"), TEXT("Israel"),               TEXT("WST"), EWW3MoraleDoctrine::FirepowerReliant, false, false, false, false, true,  false, 1.0f,  TEXT("Mossad Intelligence"),  180.f, TEXT("airfield"));
    AddNat(TEXT("UA"), TEXT("Ukraine"),              TEXT("WST"), EWW3MoraleDoctrine::HomeDefenders,    false, false, false, false, false, false, 1.0f,  TEXT("Partisan Uprising"),    200.f, TEXT("airfield"));
    // EUR (Bloc 2)
    AddNat(TEXT("RU"), TEXT("Russia"),               TEXT("EUR"), EWW3MoraleDoctrine::Professional,     false, false, false, false, true,  false, 1.0f,  TEXT("Thermobaric Strike"),   230.f, TEXT("airfield"));
    AddNat(TEXT("CN"), TEXT("China"),                TEXT("EUR"), EWW3MoraleDoctrine::Professional,     false, false, false, false, true,  false, 1.0f,  TEXT("Cyber Blackout"),       200.f, TEXT("airfield"));
    AddNat(TEXT("KP"), TEXT("North Korea"),          TEXT("EUR"), EWW3MoraleDoctrine::Zealous,          false, false, true,  true,  false, false, 1.0f,  TEXT("Human Wave"),           210.f, TEXT("airfield"));
    // IND (Bloc 3)
    AddNat(TEXT("IN"), TEXT("India"),                TEXT("IND"), EWW3MoraleDoctrine::HomeDefenders,    false, false, false, false, false, false, 1.0f,  TEXT("Akash Shield"),         200.f, TEXT("airfield"));
    AddNat(TEXT("JP"), TEXT("Japan"),                TEXT("IND"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("Type 12 Salvo"),        180.f, TEXT("airfield"));
    AddNat(TEXT("KR"), TEXT("South Korea"),          TEXT("IND"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("K9 Thunder Barrage"),   180.f, TEXT("airfield"));
    AddNat(TEXT("PK"), TEXT("Pakistan"),             TEXT("IND"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("Nasr Tactical Strike"), 220.f, TEXT("airfield"));
    // MEC (Bloc 4)
    AddNat(TEXT("SA"), TEXT("Saudi Arabia"),         TEXT("MEC"), EWW3MoraleDoctrine::FirepowerReliant, false, false, false, false, false, false, 1.4f,  TEXT("Petrodollar Contract"), 300.f, TEXT("airfield"));
    AddNat(TEXT("AE"), TEXT("United Arab Emirates"), TEXT("MEC"), EWW3MoraleDoctrine::FirepowerReliant, false, false, false, false, false, false, 1.25f, TEXT("Mercenary Contract"),   230.f, TEXT("airfield"));
    AddNat(TEXT("TR"), TEXT("Turkey"),               TEXT("MEC"), EWW3MoraleDoctrine::Professional,     false, false, false, false, false, false, 1.0f,  TEXT("Bayraktar Swarm"),      190.f, TEXT("airfield"));
    AddNat(TEXT("EG"), TEXT("Egypt"),                TEXT("MEC"), EWW3MoraleDoctrine::HomeDefenders,    false, false, false, false, false, false, 1.0f,  TEXT("Smoke and Crossing"),   180.f, TEXT("airfield"));
}

void UWW3SpecDatabase::ReloadSpecs(const FString& OverrideDir)
{
    PopulateDefaults();
    bLoadedAnyFileFromDisk = false;

    FString SpecDir = OverrideDir;
    if (SpecDir.IsEmpty())
    {
#if WW3_CHANNEL < 2
        FString CliDir;
        if (FParse::Value(FCommandLine::Get(), TEXT("WW3SpecDir="), CliDir) && !CliDir.IsEmpty())
        {
            SpecDir = CliDir;
        }
#endif
    }
    if (SpecDir.IsEmpty())
    {
        SpecDir = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data"), TEXT("Spec"));
    }
    ResolvedSpecDir = SpecDir;

    int32 LoadedFiles = 0;

    // Load buildings first, then economy so economy.superweapon overrides uplink battle fields cleanly.
    TSharedPtr<FJsonObject> Root;
    if (LoadJsonObject(FPaths::Combine(SpecDir, TEXT("buildings.json")), Root) && ParseBuildingsJson(Root))
    {
        ++LoadedFiles;
    }
    if (LoadJsonObject(FPaths::Combine(SpecDir, TEXT("economy.json")), Root) && ParseEconomyJson(Root))
    {
        ++LoadedFiles;
    }
    if (LoadJsonObject(FPaths::Combine(SpecDir, TEXT("powers.json")), Root) && ParsePowersJson(Root))
    {
        ++LoadedFiles;
    }
    if (LoadJsonObject(FPaths::Combine(SpecDir, TEXT("nations.json")), Root) && ParseNationsJson(Root))
    {
        ++LoadedFiles;
    }
    if (LoadJsonObject(FPaths::Combine(SpecDir, TEXT("rules.json")), Root) && ParseRulesJson(Root))
    {
        ++LoadedFiles;
    }

    bLoadedAnyFileFromDisk = (LoadedFiles > 0);
    UE_LOG(LogWW3Core, Log, TEXT("SpecDatabase: Loaded %d/5 spec files from '%s' (Buildings=%d, Powers=%d, BlocUpgrades=%d, Nations=%d)"),
           LoadedFiles, *SpecDir, Buildings.Num(), Powers.GeneralPowers.Num(), Powers.BlocUpgrades.Num(), Nations.Num());
}

bool UWW3SpecDatabase::LoadJsonObject(const FString& FilePath, TSharedPtr<FJsonObject>& OutRoot) const
{
    OutRoot.Reset();
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        UE_LOG(LogWW3Core, Warning, TEXT("SpecDatabase: Could not read '%s' -- using canonical fallback defaults."), *FilePath);
        return false;
    }

    TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, OutRoot) || !OutRoot.IsValid())
    {
        UE_LOG(LogWW3Core, Warning, TEXT("SpecDatabase: Failed to parse JSON '%s' -- using canonical fallback defaults."), *FilePath);
        OutRoot.Reset();
        return false;
    }
    return true;
}

bool UWW3SpecDatabase::ParseEconomyJson(const TSharedPtr<FJsonObject>& Root)
{
    if (!Root.IsValid())
    {
        return false;
    }

    // battleStart
    const TSharedPtr<FJsonObject>* BattleStartPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("battleStart"), BattleStartPtr) && BattleStartPtr && BattleStartPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& BS = *BattleStartPtr;
        TryGetFloatField(BS, TEXT("startingCredits"), Economy.BattleStartCredits);
        TryGetFloatField(BS, TEXT("classicNonTerritorialStartingCredits"), Economy.ClassicStartCredits);
        float Stipend10s = 0.f;
        if (TryGetFloatField(BS, TEXT("hqStipend10s"), Stipend10s))
        {
            Economy.HQStipendPerSec = Stipend10s / 10.f;
        }
        const TSharedPtr<FJsonObject>* FobPtr = nullptr;
        if (BS->TryGetObjectField(TEXT("startingFob"), FobPtr) && FobPtr && FobPtr->IsValid())
        {
            TryGetFlagBoolField(*FobPtr, TEXT("harvestersEnabled"), Economy.bHarvestersEnabledInBattle);
        }
    }

    // supplyTrucks
    const TSharedPtr<FJsonObject>* SupplyPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("supplyTrucks"), SupplyPtr) && SupplyPtr && SupplyPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& ST = *SupplyPtr;
        TryGetFlagBoolField(ST, TEXT("harvestersEnabledInBattle"), Economy.bHarvestersEnabledInBattle);
        TryGetIntField(ST, TEXT("unitCost"), Economy.HarvCost);
        TryGetFloatField(ST, TEXT("trainTimeSec"), Economy.HarvTrainSec);
        TryGetFloatField(ST, TEXT("gatherDurationSec"), Economy.HarvGatherSec);
        TryGetFloatField(ST, TEXT("baseHaulAmount"), Economy.HarvBaseLoad);
        TryGetFloatField(ST, TEXT("cutDepotMultiplier"), Economy.HarvCutMult);
    }

    // territorialControl
    const TSharedPtr<FJsonObject>* TerrPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("territorialControl"), TerrPtr) && TerrPtr && TerrPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& TC = *TerrPtr;

        const TSharedPtr<FJsonObject>* NodesPtr = nullptr;
        if (TC->TryGetObjectField(TEXT("nodes"), NodesPtr) && NodesPtr && NodesPtr->IsValid())
        {
            auto ParseNodeInc10s = [](const TSharedPtr<FJsonObject>& Nodes, const TCHAR* Key, float& OutPerSec)
            {
                const TSharedPtr<FJsonObject>* NodeObj = nullptr;
                float Inc10s = 0.f;
                if (Nodes->TryGetObjectField(Key, NodeObj) && NodeObj && NodeObj->IsValid() && TryGetFloatField(*NodeObj, TEXT("income10s"), Inc10s))
                {
                    OutPerSec = Inc10s / 10.f;
                }
            };
            ParseNodeInc10s(*NodesPtr, TEXT("outpost"),        Economy.OutpostIncomePerSec);
            ParseNodeInc10s(*NodesPtr, TEXT("town"),           Economy.TownT1IncomePerSec);
            ParseNodeInc10s(*NodesPtr, TEXT("industrial_hub"), Economy.IndustrialHubIncomePerSec);
            ParseNodeInc10s(*NodesPtr, TEXT("landmark"),       Economy.LandmarkIncomePerSec);
            ParseNodeInc10s(*NodesPtr, TEXT("village"),        Economy.VillageIncomePerSec);
            ParseNodeInc10s(*NodesPtr, TEXT("hamlet"),         Economy.HamletIncomePerSec);

            const TSharedPtr<FJsonObject>* TownNodePtr = nullptr;
            if ((*NodesPtr)->TryGetObjectField(TEXT("town"), TownNodePtr) && TownNodePtr && TownNodePtr->IsValid())
            {
                TryGetIntField(*TownNodePtr, TEXT("firstCapBounty"), Economy.TownFirstCapBounty);
            }
        }

        const TSharedPtr<FJsonObject>* DevPtr = nullptr;
        if (TC->TryGetObjectField(TEXT("townDevelopment"), DevPtr) && DevPtr && DevPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>& Dev = *DevPtr;

            const TSharedPtr<FJsonObject>* T1Ptr = nullptr;
            float Inc10s = 0.f;
            if (Dev->TryGetObjectField(TEXT("tier1"), T1Ptr) && T1Ptr && T1Ptr->IsValid() && TryGetFloatField(*T1Ptr, TEXT("income10s"), Inc10s))
            {
                Economy.TownT1IncomePerSec = Inc10s / 10.f;
            }

            const TSharedPtr<FJsonObject>* T2Ptr = nullptr;
            if (Dev->TryGetObjectField(TEXT("tier2"), T2Ptr) && T2Ptr && T2Ptr->IsValid())
            {
                TryGetFloatField(*T2Ptr, TEXT("cost"), Economy.TownT1ToT2Cost);
                TryGetFloatField(*T2Ptr, TEXT("timeSec"), Economy.TownT1ToT2Sec);

                const TSharedPtr<FJsonObject>* ForksPtr = nullptr;
                if ((*T2Ptr)->TryGetObjectField(TEXT("forks"), ForksPtr) && ForksPtr && ForksPtr->IsValid())
                {
                    const TSharedPtr<FJsonObject>* LogiPtr = nullptr;
                    if ((*ForksPtr)->TryGetObjectField(TEXT("logistics"), LogiPtr) && LogiPtr && LogiPtr->IsValid() && TryGetFloatField(*LogiPtr, TEXT("income10s"), Inc10s))
                    {
                        Economy.TownT2LogisticsIncomePerSec = Inc10s / 10.f;
                    }
                    const TSharedPtr<FJsonObject>* FirePtr = nullptr;
                    if ((*ForksPtr)->TryGetObjectField(TEXT("firebase"), FirePtr) && FirePtr && FirePtr->IsValid() && TryGetFloatField(*FirePtr, TEXT("income10s"), Inc10s))
                    {
                        Economy.TownT2FirebaseIncomePerSec = Inc10s / 10.f;
                    }
                }
            }

            const TSharedPtr<FJsonObject>* T3Ptr = nullptr;
            if (Dev->TryGetObjectField(TEXT("tier3"), T3Ptr) && T3Ptr && T3Ptr->IsValid())
            {
                TryGetFloatField(*T3Ptr, TEXT("cost"), Economy.TownT2ToT3Cost);
                TryGetFloatField(*T3Ptr, TEXT("timeSec"), Economy.TownT2ToT3Sec);
                if (TryGetFloatField(*T3Ptr, TEXT("income10s"), Inc10s))
                {
                    Economy.TownT3IncomePerSec = Inc10s / 10.f;
                }
            }

            const TSharedPtr<FJsonObject>* PlunderPtr = nullptr;
            if (Dev->TryGetObjectField(TEXT("plunder"), PlunderPtr) && PlunderPtr && PlunderPtr->IsValid())
            {
                const TSharedPtr<FJsonObject>* P2Ptr = nullptr;
                if ((*PlunderPtr)->TryGetObjectField(TEXT("tier2"), P2Ptr) && P2Ptr && P2Ptr->IsValid())
                {
                    TryGetFloatField(*P2Ptr, TEXT("cash"), Economy.PlunderT2Cash);
                }
                const TSharedPtr<FJsonObject>* P3Ptr = nullptr;
                if ((*PlunderPtr)->TryGetObjectField(TEXT("tier3"), P3Ptr) && P3Ptr && P3Ptr->IsValid())
                {
                    TryGetFloatField(*P3Ptr, TEXT("cash"), Economy.PlunderT3Cash);
                }
            }
        }

        const TSharedPtr<FJsonObject>* UpkeepPtr = nullptr;
        if (TC->TryGetObjectField(TEXT("upkeep"), UpkeepPtr) && UpkeepPtr && UpkeepPtr->IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* TiersArr = nullptr;
            if ((*UpkeepPtr)->TryGetArrayField(TEXT("tiers"), TiersArr) && TiersArr && TiersArr->Num() > 0)
            {
                TArray<int32> ParsedPop;
                TArray<int32> ParsedBps;
                ParsedPop.Reserve(TiersArr->Num());
                ParsedBps.Reserve(TiersArr->Num());
                for (const TSharedPtr<FJsonValue>& Val : *TiersArr)
                {
                    const TSharedPtr<FJsonObject> TierObj = Val.IsValid() ? Val->AsObject() : nullptr;
                    int32 MinPop = 0;
                    int32 Bps = 0;
                    if (TierObj.IsValid() && TryGetIntField(TierObj, TEXT("minPop"), MinPop) && TryGetIntField(TierObj, TEXT("bps"), Bps))
                    {
                        ParsedPop.Add(MinPop);
                        ParsedBps.Add(Bps);
                    }
                }
                if (ParsedPop.Num() > 0)
                {
                    Economy.UpkeepPopThresholds = MoveTemp(ParsedPop);
                    Economy.UpkeepRatesBps      = MoveTemp(ParsedBps);
                }
            }
        }
    }

    // mapResources
    const TSharedPtr<FJsonObject>* MapResPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("mapResources"), MapResPtr) && MapResPtr && MapResPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& MR = *MapResPtr;
        const TSharedPtr<FJsonObject>* OilPtr = nullptr;
        if (MR->TryGetObjectField(TEXT("oilDerrick"), OilPtr) && OilPtr && OilPtr->IsValid())
        {
            TryGetFloatField(*OilPtr, TEXT("hp"), Economy.OilDerrickHP);
            float OilPer10s = 0.f;
            float OilPer2s  = 0.f;
            if (TryGetFloatField(*OilPtr, TEXT("incomePer10sBase"), OilPer10s))
            {
                Economy.OilDerrickIncomePerSec = OilPer10s / 10.f;
            }
            else if (TryGetFloatField(*OilPtr, TEXT("incomePer2sBase"), OilPer2s))
            {
                Economy.OilDerrickIncomePerSec = OilPer2s / 2.f;
            }
            TryGetFloatField(*OilPtr, TEXT("cutSupplyMultiplier"), Economy.CapturableCutMult);

            const TSharedPtr<FJsonObject>* OilModsPtr = nullptr;
            if ((*OilPtr)->TryGetObjectField(TEXT("nationOilMods"), OilModsPtr) && OilModsPtr && OilModsPtr->IsValid())
            {
                for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*OilModsPtr)->Values)
                {
                    double Mult = 1.0;
                    if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Mult))
                    {
                        Economy.NationOilIncomeMults.Add(FName(*Pair.Key), static_cast<float>(Mult));
                    }
                }
            }
        }

        float TactHP = 1200.f;
        if (TryGetFloatField(MR, TEXT("tacticalBuildingHp"), TactHP))
        {
            Economy.QuarryHP        = TactHP;
            Economy.MineHP          = TactHP;
            Economy.PowerPlantHP    = TactHP;
            Economy.FieldHospitalHP = TactHP;
        }

        const TSharedPtr<FJsonObject>* TactPtr = nullptr;
        if (MR->TryGetObjectField(TEXT("tacticalBuildings"), TactPtr) && TactPtr && TactPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>* QuarryPtr = nullptr;
            float Inc2s = 0.f;
            if ((*TactPtr)->TryGetObjectField(TEXT("quarry"), QuarryPtr) && QuarryPtr && QuarryPtr->IsValid() && TryGetFloatField(*QuarryPtr, TEXT("inc"), Inc2s))
            {
                Economy.QuarryIncomePerSec = Inc2s / 2.f;
            }
            const TSharedPtr<FJsonObject>* MinePtr = nullptr;
            if ((*TactPtr)->TryGetObjectField(TEXT("mine"), MinePtr) && MinePtr && MinePtr->IsValid() && TryGetFloatField(*MinePtr, TEXT("inc"), Inc2s))
            {
                Economy.MineIncomePerSec = Inc2s / 2.f;
            }
            const TSharedPtr<FJsonObject>* HospPtr = nullptr;
            if ((*TactPtr)->TryGetObjectField(TEXT("hosp"), HospPtr) && HospPtr && HospPtr->IsValid())
            {
                TryGetFloatField(*HospPtr, TEXT("heal"), Economy.FieldHospitalHealPctPerSec);
            }
        }
    }

    // econBuildings
    const TSharedPtr<FJsonObject>* EconBldPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("econBuildings"), EconBldPtr) && EconBldPtr && EconBldPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& EB = *EconBldPtr;
        TryGetIntField(EB, TEXT("cost"), Economy.EconBuildingCost);
        TryGetFloatField(EB, TEXT("hp"), Economy.EconBuildingHP);
        TryGetFloatField(EB, TEXT("incomePerSecFirst"), Economy.EconIncomePerSecFirst);

        const TArray<TSharedPtr<FJsonValue>>* RatesArr = nullptr;
        if (EB->TryGetArrayField(TEXT("diminishingRates"), RatesArr) && RatesArr && RatesArr->Num() > 0)
        {
            TArray<float> ParsedRates;
            ParsedRates.Reserve(RatesArr->Num());
            for (const TSharedPtr<FJsonValue>& Val : *RatesArr)
            {
                double Rate = 0.0;
                if (Val.IsValid() && Val->TryGetNumber(Rate))
                {
                    ParsedRates.Add(static_cast<float>(Rate));
                }
            }
            if (ParsedRates.Num() > 0)
            {
                Economy.EconDiminishingRates = MoveTemp(ParsedRates);
            }
        }
    }

    // hackerPassiveIncome
    const TSharedPtr<FJsonObject>* HackerPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("hackerPassiveIncome"), HackerPtr) && HackerPtr && HackerPtr->IsValid())
    {
        TryGetFloatField(*HackerPtr, TEXT("incomePerSec"), Economy.HackerIncomePerSec);
    }

    // power
    const TSharedPtr<FJsonObject>* PowerPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("power"), PowerPtr) && PowerPtr && PowerPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>* TablePtr = nullptr;
        if ((*PowerPtr)->TryGetObjectField(TEXT("table"), TablePtr) && TablePtr && TablePtr->IsValid())
        {
            const TSharedPtr<FJsonObject>& PT = *TablePtr;
            TryGetIntField(PT, TEXT("plant"), Economy.PowerPlantBonus);

            const TSharedPtr<FJsonObject>* MakePtr = nullptr;
            if (PT->TryGetObjectField(TEXT("make"), MakePtr) && MakePtr && MakePtr->IsValid())
            {
                TryGetIntField(*MakePtr, TEXT("hq"), Economy.PowerMakeHQ);
                TryGetIntField(*MakePtr, TEXT("gen"), Economy.PowerMakeGen);
            }

            const TSharedPtr<FJsonObject>* UsePtr = nullptr;
            if (PT->TryGetObjectField(TEXT("use"), UsePtr) && UsePtr && UsePtr->IsValid())
            {
                for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*UsePtr)->Values)
                {
                    double Val = 0.0;
                    if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Val))
                    {
                        Economy.PowerUseByKey.Add(FName(*Pair.Key), FMath::RoundToInt(static_cast<float>(Val)));
                    }
                }
            }
        }
    }

    // superweapon battle overrides -> apply to uplink building spec
    const TSharedPtr<FJsonObject>* SwPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("superweapon"), SwPtr) && SwPtr && SwPtr->IsValid())
    {
        if (FWW3BuildingSpec* Uplink = Buildings.Find(FName(TEXT("uplink"))))
        {
            Uplink->bBattleOverride = true;
            TryGetIntField(*SwPtr, TEXT("battleCost"), Uplink->BattleCost);
            TryGetFloatField(*SwPtr, TEXT("battleBuildTimeSec"), Uplink->BattleBuildSec);
            TryGetFloatField(*SwPtr, TEXT("battleChargeSec"), Uplink->BattleChargeSec);
            FString ReqStr;
            if ((*SwPtr)->TryGetStringField(TEXT("battleReq"), ReqStr) && !ReqStr.IsEmpty())
            {
                Uplink->BattleRequires = FName(*ReqStr);
            }
            FString NoAirReqStr;
            if ((*SwPtr)->TryGetStringField(TEXT("noAirBattleReq"), NoAirReqStr) && !NoAirReqStr.IsEmpty())
            {
                Uplink->BattleNoAirRequires = FName(*NoAirReqStr);
            }
        }
    }

    return true;
}

bool UWW3SpecDatabase::ParseBuildingsJson(const TSharedPtr<FJsonObject>& Root)
{
    if (!Root.IsValid())
    {
        return false;
    }

    const TSharedPtr<FJsonObject>* StructsPtr = nullptr;
    if (!Root->TryGetObjectField(TEXT("structures"), StructsPtr) || !StructsPtr || !StructsPtr->IsValid())
    {
        return false;
    }

    for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*StructsPtr)->Values)
    {
        const TSharedPtr<FJsonObject> Obj = Pair.Value.IsValid() ? Pair.Value->AsObject() : nullptr;
        if (!Obj.IsValid())
        {
            continue;
        }

        const FName Key(*Pair.Key);
        FWW3BuildingSpec& B = Buildings.FindOrAdd(Key);
        B.Key = Key;

        FString NameStr;
        if (Obj->TryGetStringField(TEXT("name"), NameStr))
        {
            B.DisplayName = NameStr;
        }
        TryGetIntField(Obj, TEXT("cost"), B.Cost);
        TryGetFloatField(Obj, TEXT("hp"), B.HP);
        TryGetFloatField(Obj, TEXT("size"), B.Size);
        TryGetFloatField(Obj, TEXT("buildTimeSec"), B.BuildSec);
        TryGetIntField(Obj, TEXT("powerMake"), B.PowerMake);
        TryGetIntField(Obj, TEXT("powerUse"), B.PowerUse);
        TryGetFlagBoolField(Obj, TEXT("shore"), B.bShoreOnly);
        TryGetIntField(Obj, TEXT("capacity"), B.Capacity);
        TryGetFloatField(Obj, TEXT("incomePerSec"), B.IncomePerSec);

        FString ReqStr;
        if (Obj->TryGetStringField(TEXT("req"), ReqStr) && !ReqStr.IsEmpty())
        {
            B.Requires = FName(*ReqStr);
        }
        else
        {
            B.Requires = NAME_None;
        }
    }

    // Ensure canonical Battle overrides remain set on uplink (refined further when economy.json parses)
    if (FWW3BuildingSpec* Uplink = Buildings.Find(FName(TEXT("uplink"))))
    {
        Uplink->bBattleOverride = true;
        if (Uplink->BattleCost <= 0)          Uplink->BattleCost          = 5000;
        if (Uplink->BattleBuildSec <= 0.f)    Uplink->BattleBuildSec      = 40.f;
        if (Uplink->BattleChargeSec <= 0.f)   Uplink->BattleChargeSec     = 360.f;
        if (Uplink->BattleRequires.IsNone())  Uplink->BattleRequires      = FName(TEXT("airfield"));
        if (Uplink->BattleNoAirRequires.IsNone()) Uplink->BattleNoAirRequires = FName(TEXT("factory"));
    }

    return true;
}

bool UWW3SpecDatabase::ParsePowersJson(const TSharedPtr<FJsonObject>& Root)
{
    if (!Root.IsValid())
    {
        return false;
    }

    // generalRanks
    const TSharedPtr<FJsonObject>* RanksPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("generalRanks"), RanksPtr) && RanksPtr && RanksPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& GR = *RanksPtr;

        const TArray<TSharedPtr<FJsonValue>>* XpArr = nullptr;
        if (GR->TryGetArrayField(TEXT("xpThresholds"), XpArr) && XpArr && XpArr->Num() > 0)
        {
            TArray<int32> ParsedXP;
            ParsedXP.Reserve(XpArr->Num());
            for (const TSharedPtr<FJsonValue>& Val : *XpArr)
            {
                double Num = 0.0;
                if (Val.IsValid() && Val->TryGetNumber(Num))
                {
                    ParsedXP.Add(FMath::RoundToInt(static_cast<float>(Num)));
                }
            }
            if (ParsedXP.Num() > 0)
            {
                Powers.RankXPThresholds = MoveTemp(ParsedXP);
            }
        }

        TryGetFloatField(GR, TEXT("openingLullSec"), Powers.PowerOpeningLullSec);

        auto ParseFloatArray = [](const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, TArray<float>& OutArr)
        {
            const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
            if (Obj->TryGetArrayField(Field, Arr) && Arr && Arr->Num() > 0)
            {
                TArray<float> Parsed;
                Parsed.Reserve(Arr->Num());
                for (const TSharedPtr<FJsonValue>& Val : *Arr)
                {
                    double Num = 0.0;
                    if (Val.IsValid() && Val->TryGetNumber(Num))
                    {
                        Parsed.Add(static_cast<float>(Num));
                    }
                }
                if (Parsed.Num() > 0)
                {
                    OutArr = MoveTemp(Parsed);
                }
            }
        };

        ParseFloatArray(GR, TEXT("levelEffectMultipliers"),   Powers.LevelEffectScale);
        ParseFloatArray(GR, TEXT("levelCooldownMultipliers"), Powers.LevelCooldownScale);
        ParseFloatArray(GR, TEXT("bountyPctByLevel"),         Powers.BountyPctByLevel);

        const TSharedPtr<FJsonObject>* UnlockCostsPtr = nullptr;
        if (GR->TryGetObjectField(TEXT("unlockPointCosts"), UnlockCostsPtr) && UnlockCostsPtr && UnlockCostsPtr->IsValid())
        {
            for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*UnlockCostsPtr)->Values)
            {
                double Cost = 0.0;
                if (Pair.Value.IsValid() && Pair.Value->TryGetNumber(Cost))
                {
                    const FName Key(*Pair.Key);
                    FWW3GeneralPowerSpec& Spec = Powers.GeneralPowers.FindOrAdd(Key);
                    Spec.Key = Key;
                    Spec.UnlockGPCost = FMath::RoundToInt(static_cast<float>(Cost));
                }
            }
        }

        const TArray<TSharedPtr<FJsonValue>>* ActiveKeysArr = nullptr;
        if (GR->TryGetArrayField(TEXT("activePowerKeys"), ActiveKeysArr) && ActiveKeysArr && ActiveKeysArr->Num() > 0)
        {
            TArray<FName> ParsedKeys;
            ParsedKeys.Reserve(ActiveKeysArr->Num());
            for (const TSharedPtr<FJsonValue>& Val : *ActiveKeysArr)
            {
                FString Str;
                if (Val.IsValid() && Val->TryGetString(Str) && !Str.IsEmpty())
                {
                    ParsedKeys.Add(FName(*Str));
                }
            }
            if (ParsedKeys.Num() > 0)
            {
                Powers.ActivePowerOrder = MoveTemp(ParsedKeys);
            }
        }
    }

    // basePowers -> hydrate names/descs/CDs/radii/cash for the 9 canonical general powers
    const TSharedPtr<FJsonObject>* BasePowersPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("basePowers"), BasePowersPtr) && BasePowersPtr && BasePowersPtr->IsValid())
    {
        for (TPair<FName, FWW3GeneralPowerSpec>& Pair : Powers.GeneralPowers)
        {
            const TSharedPtr<FJsonObject>* PObj = nullptr;
            if ((*BasePowersPtr)->TryGetObjectField(Pair.Key.ToString(), PObj) && PObj && PObj->IsValid())
            {
                FWW3GeneralPowerSpec& Spec = Pair.Value;
                FString NameStr, DescStr;
                if ((*PObj)->TryGetStringField(TEXT("name"), NameStr)) Spec.DisplayName = NameStr;
                if ((*PObj)->TryGetStringField(TEXT("desc"), DescStr)) Spec.Description = DescStr;
                TryGetFloatField(*PObj, TEXT("cd"), Spec.BaseCooldownSec);
                TryGetFloatField(*PObj, TEXT("r"), Spec.BaseRadiusSim);
                TryGetIntField(*PObj, TEXT("cash"), Spec.ActivationCashCost);
                TryGetFlagBoolField(*PObj, TEXT("passive"), Spec.bPassive);
                TryGetFlagBoolField(*PObj, TEXT("nat"), Spec.bNational);
            }
        }
    }

    // momentum
    const TSharedPtr<FJsonObject>* MomPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("momentum"), MomPtr) && MomPtr && MomPtr->IsValid())
    {
        TryGetFloatField(*MomPtr, TEXT("max"),              Powers.MomentumMax);
        TryGetFloatField(*MomPtr, TEXT("surgeDurationSec"), Powers.MomentumSurgeDurSec);
        TryGetFloatField(*MomPtr, TEXT("surgeDamageMult"),  Powers.MomentumSurgeDmgMult);
        TryGetFloatField(*MomPtr, TEXT("surgeRofMult"),     Powers.MomentumSurgeRofMult);
    }

    // doctrineAndTech
    const TSharedPtr<FJsonObject>* DocTechPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("doctrineAndTech"), DocTechPtr) && DocTechPtr && DocTechPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& DT = *DocTechPtr;

        const TSharedPtr<FJsonObject>* LadderPtr = nullptr;
        if (DT->TryGetObjectField(TEXT("asymTechLadder"), LadderPtr) && LadderPtr && LadderPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>* ForksPtr = nullptr;
            if ((*LadderPtr)->TryGetObjectField(TEXT("forks"), ForksPtr) && ForksPtr && ForksPtr->IsValid())
            {
                const TSharedPtr<FJsonObject>* HeavyPtr = nullptr;
                if ((*ForksPtr)->TryGetObjectField(TEXT("heavy"), HeavyPtr) && HeavyPtr && HeavyPtr->IsValid())
                {
                    TryGetIntField(*HeavyPtr, TEXT("cost"),       Powers.TechForkFirstCost);
                    TryGetIntField(*HeavyPtr, TEXT("secondCost"), Powers.TechForkSecondCost);
                }
            }
            const TSharedPtr<FJsonObject>* TiersPtr = nullptr;
            if ((*LadderPtr)->TryGetObjectField(TEXT("tiers"), TiersPtr) && TiersPtr && TiersPtr->IsValid())
            {
                const TSharedPtr<FJsonObject>* T3Ptr = nullptr;
                if ((*TiersPtr)->TryGetObjectField(TEXT("3"), T3Ptr) && T3Ptr && T3Ptr->IsValid())
                {
                    TryGetIntField(*T3Ptr, TEXT("cost"), Powers.TechTotalWarCost);
                }
            }
        }

        const TSharedPtr<FJsonObject>* TracksPtr = nullptr;
        if (DT->TryGetObjectField(TEXT("asymDoctrineTracks"), TracksPtr) && TracksPtr && TracksPtr->IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* BpArr = nullptr;
            if ((*TracksPtr)->TryGetArrayField(TEXT("bpCosts"), BpArr) && BpArr && BpArr->Num() > 0)
            {
                TArray<int32> ParsedBP;
                ParsedBP.Reserve(BpArr->Num());
                for (const TSharedPtr<FJsonValue>& Val : *BpArr)
                {
                    double Num = 0.0;
                    if (Val.IsValid() && Val->TryGetNumber(Num))
                    {
                        ParsedBP.Add(FMath::RoundToInt(static_cast<float>(Num)));
                    }
                }
                if (ParsedBP.Num() > 0)
                {
                    Powers.DoctrineBPCosts = MoveTemp(ParsedBP);
                }
            }
        }
    }

    // upgrades.asymBlocUpgrades (20 bloc upgrades across 5 blocs in canonical order RES/WST/EUR/IND/MEC)
    const TSharedPtr<FJsonObject>* UpgradesPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("upgrades"), UpgradesPtr) && UpgradesPtr && UpgradesPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>* BlocUpgsPtr = nullptr;
        if ((*UpgradesPtr)->TryGetObjectField(TEXT("asymBlocUpgrades"), BlocUpgsPtr) && BlocUpgsPtr && BlocUpgsPtr->IsValid())
        {
            static const TCHAR* CanonicalBlocs[5] = { TEXT("RES"), TEXT("WST"), TEXT("EUR"), TEXT("IND"), TEXT("MEC") };
            TArray<FWW3BlocUpgradeSpec> ParsedUpgrades;
            ParsedUpgrades.Reserve(20);

            for (uint8 BlocIdx = 0; BlocIdx < 5; ++BlocIdx)
            {
                const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
                if (!(*BlocUpgsPtr)->TryGetArrayField(CanonicalBlocs[BlocIdx], Arr) || !Arr)
                {
                    continue;
                }
                for (const TSharedPtr<FJsonValue>& Val : *Arr)
                {
                    const TSharedPtr<FJsonObject> UObj = Val.IsValid() ? Val->AsObject() : nullptr;
                    FString IdStr;
                    if (!UObj.IsValid() || !UObj->TryGetStringField(TEXT("id"), IdStr) || IdStr.IsEmpty())
                    {
                        continue;
                    }
                    FWW3BlocUpgradeSpec Spec;
                    Spec.Id        = FName(*IdStr);
                    Spec.BlocIndex = BlocIdx;
                    Spec.BlocKey   = FName(CanonicalBlocs[BlocIdx]);
                    TryGetIntField(UObj, TEXT("tier"), Spec.RequiredTechTier);
                    TryGetIntField(UObj, TEXT("cost"), Spec.Cost);
                    UObj->TryGetStringField(TEXT("name"), Spec.DisplayName);
                    UObj->TryGetStringField(TEXT("desc"), Spec.Description);
                    ParsedUpgrades.Add(MoveTemp(Spec));
                }
            }

            if (ParsedUpgrades.Num() > 0)
            {
                Powers.BlocUpgrades = MoveTemp(ParsedUpgrades);
            }
        }
    }

    return true;
}

bool UWW3SpecDatabase::ParseNationsJson(const TSharedPtr<FJsonObject>& Root)
{
    if (!Root.IsValid())
    {
        return false;
    }

    const TArray<TSharedPtr<FJsonValue>>* OrderArr = nullptr;
    if (Root->TryGetArrayField(TEXT("playableOrder"), OrderArr) && OrderArr && OrderArr->Num() > 0)
    {
        TArray<FName> ParsedOrder;
        ParsedOrder.Reserve(OrderArr->Num());
        for (const TSharedPtr<FJsonValue>& Val : *OrderArr)
        {
            FString KeyStr;
            if (Val.IsValid() && Val->TryGetString(KeyStr) && !KeyStr.IsEmpty())
            {
                ParsedOrder.Add(FName(*KeyStr));
            }
        }
        if (ParsedOrder.Num() > 0)
        {
            PlayableNationOrder = MoveTemp(ParsedOrder);
        }
    }

    const TArray<TSharedPtr<FJsonValue>>* NationsArr = nullptr;
    if (!Root->TryGetArrayField(TEXT("nations"), NationsArr) || !NationsArr)
    {
        return false;
    }

    for (const TSharedPtr<FJsonValue>& Val : *NationsArr)
    {
        const TSharedPtr<FJsonObject> Obj = Val.IsValid() ? Val->AsObject() : nullptr;
        FString KeyStr;
        if (!Obj.IsValid() || !Obj->TryGetStringField(TEXT("key"), KeyStr) || KeyStr.IsEmpty())
        {
            continue;
        }

        const FName Key(*KeyStr);
        FWW3NationSpec& N = Nations.FindOrAdd(Key);
        N.Key = Key;

        Obj->TryGetStringField(TEXT("name"), N.DisplayName);

        FString BlocStr;
        if (Obj->TryGetStringField(TEXT("asymBloc"), BlocStr) && !BlocStr.IsEmpty())
        {
            N.AsymBlocKey   = FName(*BlocStr);
            N.AsymBlocIndex = WW3BlocMask::KeyToIndex(N.AsymBlocKey);
        }

        FString MoraleStr;
        if (Obj->TryGetStringField(TEXT("moraleStyleKey"), MoraleStr))
        {
            N.MoraleDoctrine = ParseMoraleDoctrine(MoraleStr);
        }

        const TSharedPtr<FJsonObject>* FlagsPtr = nullptr;
        if (Obj->TryGetObjectField(TEXT("flags"), FlagsPtr) && FlagsPtr && FlagsPtr->IsValid())
        {
            TryGetFlagBoolField(*FlagsPtr, TEXT("noAir"),            N.bNoAir);
            TryGetFlagBoolField(*FlagsPtr, TEXT("noShip"),           N.bNoShip);
            TryGetFlagBoolField(*FlagsPtr, TEXT("tunnels"),          N.bTunnels);
            TryGetFlagBoolField(*FlagsPtr, TEXT("mountainFortress"), N.bMountainFortress);
            TryGetFlagBoolField(*FlagsPtr, TEXT("bunkerBuster"),     N.bBunkerBuster);
            TryGetFlagBoolField(*FlagsPtr, TEXT("shiaCheapForts"),   N.bShiaCheapForts);
        }

        if (const float* OilMult = Economy.NationOilIncomeMults.Find(Key))
        {
            N.OilIncomeMult = *OilMult;
        }

        const TSharedPtr<FJsonObject>* SigPtr = nullptr;
        if (Obj->TryGetObjectField(TEXT("signature"), SigPtr) && SigPtr && SigPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>* NatPowPtr = nullptr;
            if ((*SigPtr)->TryGetObjectField(TEXT("nationalPower"), NatPowPtr) && NatPowPtr && NatPowPtr->IsValid())
            {
                (*NatPowPtr)->TryGetStringField(TEXT("name"), N.NationalPowerName);
                TryGetFloatField(*NatPowPtr, TEXT("cd"), N.NationalPowerCooldownSec);
            }
        }

        const TSharedPtr<FJsonObject>* SwPtr = nullptr;
        if (Obj->TryGetObjectField(TEXT("superweapon"), SwPtr) && SwPtr && SwPtr->IsValid())
        {
            (*SwPtr)->TryGetStringField(TEXT("strikeName"), N.SuperweaponName);
            TryGetIntField(*SwPtr, TEXT("battleCost"), N.SuperweaponBattleCost);
            TryGetFloatField(*SwPtr, TEXT("battleChargeSec"), N.SuperweaponBattleChargeSec);
            FString ReqStr;
            if ((*SwPtr)->TryGetStringField(TEXT("battleReq"), ReqStr) && !ReqStr.IsEmpty())
            {
                N.SuperweaponBattleReq = FName(*ReqStr);
            }
        }
    }

    return true;
}

bool UWW3SpecDatabase::ParseRulesJson(const TSharedPtr<FJsonObject>& Root)
{
    if (!Root.IsValid())
    {
        return false;
    }

    const TSharedPtr<FJsonObject>* SandboxPtr = nullptr;
    if (!Root->TryGetObjectField(TEXT("testRangeSandbox"), SandboxPtr) || !SandboxPtr || !SandboxPtr->IsValid())
    {
        return false;
    }

    const TSharedPtr<FJsonObject>& SB = *SandboxPtr;
    TryGetIntField(SB, TEXT("creditsStart"), TestRange.StartFunds);
    TryGetIntField(SB, TEXT("creditsTopUpThreshold"), TestRange.RefillThreshold);
    TryGetIntField(SB, TEXT("creditsTopUpValue"), TestRange.RefillValue);
    TryGetFloatField(SB, TEXT("buildSpeedMultiplier"), TestRange.BuildSpeedMult);
    TryGetFloatField(SB, TEXT("superweaponChargeMultiplier"), TestRange.SuperChargeMult);

    const TSharedPtr<FJsonObject>* GodPtr = nullptr;
    if (SB->TryGetObjectField(TEXT("godModeDefaultFlags"), GodPtr) && GodPtr && GodPtr->IsValid())
    {
        TryGetFlagBoolField(*GodPtr, TEXT("fast"), TestRange.bDefaultInstBuild);
        TryGetFlagBoolField(*GodPtr, TEXT("inv"),  TestRange.bDefaultInvincible);
        TryGetFlagBoolField(*GodPtr, TEXT("ammo"), TestRange.bDefaultInfAmmo);
    }

    const TSharedPtr<FJsonObject>* PackPtr = nullptr;
    if (SB->TryGetObjectField(TEXT("enemyTargetPack"), PackPtr) && PackPtr && PackPtr->IsValid())
    {
        TryGetFloatField(*PackPtr, TEXT("respawnDelaySec"), TestRange.RespawnSec);
    }

    return true;
}
