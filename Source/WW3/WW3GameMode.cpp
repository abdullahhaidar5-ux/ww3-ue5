#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3PlayerController.h"
#include "WW3HUD.h"
#include "WW3TerritorySubsystem.h"
#include "WW3CombatSubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3CapturableActor.h"
#include "WW3CoverPropActor.h"
#include "WW3ProjectileActor.h"
#include "WW3DebrisActor.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    FString JStr(const TSharedPtr<FJsonObject>& O, const TCHAR* K, const FString& Def = FString())
    {
        FString V; return (O.IsValid() && O->TryGetStringField(K, V)) ? V : Def;
    }
    double JNum(const TSharedPtr<FJsonObject>& O, const TCHAR* K, double Def = 0.0)
    {
        double V = Def; if (O.IsValid()) O->TryGetNumberField(K, V); return V;
    }
    bool JBool(const TSharedPtr<FJsonObject>& O, const TCHAR* K, bool Def = false)
    {
        bool V = Def; if (O.IsValid()) O->TryGetBoolField(K, V); return V;
    }
    TSharedPtr<FJsonObject> JObj(const TSharedPtr<FJsonObject>& O, const TCHAR* K)
    {
        const TSharedPtr<FJsonObject>* P = nullptr;
        return (O.IsValid() && O->TryGetObjectField(K, P) && P) ? *P : TSharedPtr<FJsonObject>();
    }
    const TArray<TSharedPtr<FJsonValue>>* JArr(const TSharedPtr<FJsonObject>& O, const TCHAR* K)
    {
        const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
        return (O.IsValid() && O->TryGetArrayField(K, A)) ? A : nullptr;
    }
    EWW3Category ParseCategory(const FString& S)
    {
        if (S == TEXT("vehicle")) return EWW3Category::Vehicle;
        if (S == TEXT("aircraft")) return EWW3Category::Aircraft;
        if (S == TEXT("naval")) return EWW3Category::Naval;
        if (S == TEXT("building")) return EWW3Category::Building;
        return EWW3Category::Infantry;
    }
    FLinearColor ParseHexColor(const FString& Hex)
    {
        if (Hex.Len() < 4) return FLinearColor::Gray;
        return FLinearColor::FromSRGBColor(FColor::FromHex(Hex));
    }
    FWW3EntityDef ParseEntity(const TSharedPtr<FJsonObject>& O)
    {
        FWW3EntityDef D;
        D.Key = FName(*JStr(O, TEXT("key")));
        D.Name = JStr(O, TEXT("name"), D.Key.ToString());
        D.Category = ParseCategory(JStr(O, TEXT("category")));
        D.Cls = FName(*JStr(O, TEXT("cls"), TEXT("building")));
        D.ProducedAt = FName(*JStr(O, TEXT("produced_at")));
        D.Requires = FName(*JStr(O, TEXT("requires")));
        D.TechTier = (int32)JNum(O, TEXT("tech_tier"), 1);
        D.CostFunds = (int32)JNum(O, TEXT("cost_funds"), 0);
        D.BuildTimeSec = (float)JNum(O, TEXT("build_time_sec"), 5);
        D.PowerDelta = (int32)JNum(O, TEXT("power_delta"), 0);
        D.HP = (float)JNum(O, TEXT("hp"), 100);
        D.Armor = FName(*JStr(O, TEXT("armor"), TEXT("light")));
        D.Speed = (float)JNum(O, TEXT("speed"), 0);
        D.Radius = (float)JNum(O, TEXT("radius"), 8);
        D.Footprint = (float)JNum(O, TEXT("footprint"), 0);
        const TSharedPtr<FJsonObject> W = JObj(O, TEXT("weapon"));
        D.Weapon.Type = FName(*JStr(W, TEXT("type"), TEXT("none")));
        D.Weapon.Damage = (float)JNum(W, TEXT("damage"), 0);
        D.Weapon.Range = (float)JNum(W, TEXT("range"), 0);
        D.Weapon.CooldownSec = (float)JNum(W, TEXT("cooldown_sec"), 1);
        D.Weapon.Splash = (float)JNum(W, TEXT("splash"), 0);
        D.Weapon.AntiAir = (int32)JNum(W, TEXT("anti_air"), 0);
        const TSharedPtr<FJsonObject> Fl = JObj(O, TEXT("flags"));
        D.bNoAttack = JBool(Fl, TEXT("no_attack"), D.Weapon.Damage <= 0.f) || JBool(Fl, TEXT("decoy"));
        D.bLeader = JBool(Fl, TEXT("leader"));
        D.MeshKey = JStr(O, TEXT("mesh_key"));
        if (const TArray<TSharedPtr<FJsonValue>>* SM = JArr(O, TEXT("sub_mesh_keys")))
        {
            for (const TSharedPtr<FJsonValue>& V : *SM) D.SubMeshKeys.Add(V->AsString());
        }
        D.MeshFallback = FName(*JStr(O, TEXT("mesh_fallback"), TEXT("Cube")));
        D.TextureKey = JStr(O, TEXT("texture_key"));
        D.AudioCueKey = JStr(O, TEXT("audio_cue_key"));
        if (const TArray<TSharedPtr<FJsonValue>>* P = JArr(O, TEXT("produces")))
        {
            for (const TSharedPtr<FJsonValue>& V : *P) D.Produces.Add(FName(*V->AsString()));
        }
        return D;
    }
}

AWW3GameMode::AWW3GameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PrePhysics;
    PlayerControllerClass = AWW3PlayerController::StaticClass();
    HUDClass = AWW3HUD::StaticClass();
    DefaultPawnClass = AWW3CameraPawn::StaticClass();

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeF(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylF(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeF(TEXT("/Engine/BasicShapes/Cone.Cone"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphF(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneF(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatF(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    CubeMesh = CubeF.Object;
    CylinderMesh = CylF.Object;
    ConeMesh = ConeF.Object;
    SphereMesh = SphF.Object;
    PlaneMesh = PlaneF.Object;
    BaseMaterial = MatF.Object;

    AIWavePriority = { TEXT("tank"), TEXT("inf"), TEXT("at"), TEXT("arty"), TEXT("aa"), TEXT("heli"), TEXT("jet") };
}

// ------------------------------------------------------------------------------------------------ manifest
bool AWW3GameMode::LoadManifest()
{
    TArray<FString> Candidates;
    FString CmdPath;
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Manifest="), CmdPath)) Candidates.Add(CmdPath);
    Candidates.Add(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_spec_manifest.json")));
    Candidates.Add(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("ww3_spec_manifest.json")));
    Candidates.Add(TEXT("C:/WW3_Build/_Staging/ww3_spec_manifest.json"));

    FString Text;
    for (const FString& P : Candidates)
    {
        if (FFileHelper::LoadFileToString(Text, *P)) { ManifestPathUsed = P; break; }
    }
    if (ManifestPathUsed.IsEmpty()) return false;

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return false;

    const TArray<TSharedPtr<FJsonValue>>* FacArr = JArr(Root, TEXT("factions"));
    if (!FacArr) return false;

    int32 NumUnits = 0, NumBlds = 0;
    for (const TSharedPtr<FJsonValue>& FV : *FacArr)
    {
        const TSharedPtr<FJsonObject> FO = FV->AsObject();
        FWW3FactionDef F;
        F.Key = FName(*JStr(FO, TEXT("key")));
        F.Name = JStr(FO, TEXT("name"), F.Key.ToString());
        F.Color = ParseHexColor(JStr(FO, TEXT("color")));
        F.FlagId = FName(*JStr(FO, TEXT("flag_id")));
        F.PortraitTextureKey = JStr(FO, TEXT("portrait_texture_key"));
        const TSharedPtr<FJsonObject> Hero = JObj(FO, TEXT("hero"));
        F.HeroName = JStr(Hero, TEXT("name"));
        F.HeroTitle = JStr(Hero, TEXT("title"));
        F.HeroUnitKey = FName(*JStr(Hero, TEXT("unit_key"), TEXT("hero")));
        const TSharedPtr<FJsonObject> PB = JObj(FO, TEXT("passive_bonus"));
        F.PassiveName = JStr(PB, TEXT("doctrine"));
        F.PassiveDesc = JStr(PB, TEXT("description"));
        const TSharedPtr<FJsonObject> Mods = JObj(PB, TEXT("modifiers"));
        F.DamageMod = (float)JNum(Mods, TEXT("dmg"), 1.0);
        F.CostMod = (float)JNum(Mods, TEXT("cost"), 1.0);
        F.HPMod = (float)JNum(Mods, TEXT("hp"), 1.0);
        const TSharedPtr<FJsonObject> MS = JObj(FO, TEXT("morale_style"));
        F.Morale.Key = FName(*JStr(MS, TEXT("key"), TEXT("home")));
        F.Morale.Name = JStr(MS, TEXT("n"), F.Morale.Key.ToString());
        F.Morale.Rout = (float)JNum(MS, TEXT("rout"), 0.2);
        F.Morale.Courage = (float)JNum(MS, TEXT("cour"), 1.0);
        F.Morale.Loss = (float)JNum(MS, TEXT("loss"), 1.0);
        const TSharedPtr<FJsonObject> SW = JObj(FO, TEXT("superweapon"));
        F.Superweapon.Name = JStr(SW, TEXT("name"), TEXT("Strike Salvo"));
        F.Superweapon.BuildingName = JStr(SW, TEXT("building_name"), TEXT("Strike Center"));
        F.Superweapon.ChargeSec = (float)JNum(SW, TEXT("charge_sec"), 185);
        F.Superweapon.SalvoCount = FMath::Max(1, (int32)JNum(SW, TEXT("salvo_count"), 6));
        F.Superweapon.Damage = (float)JNum(SW, TEXT("damage"), 400);
        F.Superweapon.Radius = (float)JNum(SW, TEXT("radius"), 80);
        F.Superweapon.Spread = (float)JNum(SW, TEXT("spread"), 150);

        if (const TArray<TSharedPtr<FJsonValue>>* BO = JArr(FO, TEXT("ai_build_order")))
        {
            for (const TSharedPtr<FJsonValue>& V : *BO) F.AIBuildOrder.Add(FName(*V->AsString()));
        }
        if (const TArray<TSharedPtr<FJsonValue>>* UP = JArr(FO, TEXT("upgrades")))
        {
            for (const TSharedPtr<FJsonValue>& V : *UP)
            {
                const TSharedPtr<FJsonObject> UO = V->AsObject();
                FWW3UpgradeDef U;
                U.Key = FName(*JStr(UO, TEXT("key")));
                U.Name = JStr(UO, TEXT("name"), U.Key.ToString());
                U.Description = JStr(UO, TEXT("desc"));
                U.CostFunds = (int32)JNum(UO, TEXT("cost_funds"), 1000);
                U.ResearchTimeSec = (float)JNum(UO, TEXT("research_time_sec"), 20);
                F.Upgrades.Add(U);
            }
        }
        if (const TArray<TSharedPtr<FJsonValue>>* GP = JArr(FO, TEXT("general_powers")))
        {
            for (const TSharedPtr<FJsonValue>& V : *GP)
            {
                const TSharedPtr<FJsonObject> GO = V->AsObject();
                FWW3GeneralPowerDef P;
                P.Key = FName(*JStr(GO, TEXT("key")));
                P.Name = JStr(GO, TEXT("name"), P.Key.ToString());
                P.Description = JStr(GO, TEXT("desc"));
                F.GeneralPowers.Add(P);
            }
        }
        if (const TArray<TSharedPtr<FJsonValue>>* UA = JArr(FO, TEXT("units")))
        {
            for (const TSharedPtr<FJsonValue>& V : *UA) { FWW3EntityDef D = ParseEntity(V->AsObject()); F.Units.Add(D.Key, D); ++NumUnits; }
        }
        if (const TArray<TSharedPtr<FJsonValue>>* BA = JArr(FO, TEXT("buildings")))
        {
            for (const TSharedPtr<FJsonValue>& V : *BA) { FWW3EntityDef D = ParseEntity(V->AsObject()); D.Category = EWW3Category::Building; F.Buildings.Add(D.Key, D); ++NumBlds; }
        }
        if (FWW3EntityDef* HQ = F.Buildings.Find(TEXT("hq")))
        {
            HQ->Produces.AddUnique(TEXT("dozer"));
            HQ->Produces.AddUnique(TEXT("harv"));
        }
        if (!F.Key.IsNone())
        {
            FactionOrder.Add(F.Key);
            Factions.Add(F.Key, F);
        }
    }

    // Parse all 53 maps
    Maps.Reset();
    if (const TArray<TSharedPtr<FJsonValue>>* MapArr = JArr(Root, TEXT("maps")))
    {
        for (const TSharedPtr<FJsonValue>& MV : *MapArr)
        {
            const TSharedPtr<FJsonObject> MO = MV->AsObject();
            FWW3MapDef M;
            M.Id = FName(*JStr(MO, TEXT("id")));
            M.Name = JStr(MO, TEXT("name"), M.Id.ToString());
            M.Theme = FName(*JStr(MO, TEXT("theme"), TEXT("coastal")));
            M.Tag = JStr(MO, TEXT("tag"));
            M.Description = JStr(MO, TEXT("desc"));
            M.bHasWater = JBool(MO, TEXT("has_water"), true);
            if (M.Theme == TEXT("snow") || M.Theme == TEXT("arctic"))
            {
                M.GroundTint = FLinearColor(0.46f, 0.50f, 0.54f, 1.f);
                M.FogTint = FLinearColor(0.56f, 0.64f, 0.72f, 1.f);
            }
            else if (M.Theme == TEXT("mountain") || M.Theme == TEXT("alpine"))
            {
                M.GroundTint = FLinearColor(0.44f, 0.42f, 0.36f, 1.f);
                M.FogTint = FLinearColor(0.58f, 0.60f, 0.64f, 1.f);
            }
            else if (M.Theme == TEXT("temperate") || M.Theme == TEXT("forest") || M.Theme == TEXT("euro") || M.Theme == TEXT("green"))
            {
                M.GroundTint = FLinearColor(0.30f, 0.38f, 0.22f, 1.f);
                M.FogTint = FLinearColor(0.58f, 0.64f, 0.68f, 1.f);
            }
            else if (M.Theme == TEXT("urban") || M.Theme == TEXT("city"))
            {
                M.GroundTint = FLinearColor(0.40f, 0.39f, 0.36f, 1.f);
                M.FogTint = FLinearColor(0.58f, 0.56f, 0.52f, 1.f);
            }
            else
            {
                M.GroundTint = FLinearColor(0.56f, 0.49f, 0.37f, 1.f);
                M.FogTint = FLinearColor(0.62f, 0.54f, 0.42f, 1.f);
            }
            Maps.Add(M);
        }
    }
    if (Maps.Num() == 0)
    {
        FWW3MapDef DefMap; DefMap.Id = TEXT("tarbasin"); DefMap.Name = TEXT("Tar Basin"); DefMap.Theme = TEXT("desert");
        Maps.Add(DefMap);
    }

    const TSharedPtr<FJsonObject> Sys = JObj(Root, TEXT("systems"));
    const TSharedPtr<FJsonObject> Econ = JObj(Sys, TEXT("economy"));
    HQTricklePerSec = (float)JNum(Econ, TEXT("hq_trickle_per_sec"), HQTricklePerSec);
    SupplyTruckLoad = (float)JNum(Econ, TEXT("supply_truck_load"), SupplyTruckLoad);
    SupplyTripSec = FMath::Max(1.f, (float)JNum(Econ, TEXT("supply_trip_sec"), SupplyTripSec));
    const TSharedPtr<FJsonObject> Pow = JObj(Econ, TEXT("power"));
    const TSharedPtr<FJsonObject> Make = JObj(Pow, TEXT("make"));
    PowerMakeHQ = (int32)JNum(Make, TEXT("hq"), PowerMakeHQ);
    PowerMakeGen = (int32)JNum(Make, TEXT("gen"), PowerMakeGen);
    if (const TSharedPtr<FJsonObject> Use = JObj(Pow, TEXT("use")))
    {
        for (const auto& KV : Use->Values) PowerUse.Add(FName(*KV.Key), (int32)KV.Value->AsNumber());
    }

    const TSharedPtr<FJsonObject> Wx = JObj(Sys, TEXT("weather"));
    WeatherCycleSec = (float)JNum(Wx, TEXT("cycle_sec"), WeatherCycleSec);
    WeatherChangeChance = (float)JNum(Wx, TEXT("change_chance"), WeatherChangeChance);
    if (const TSharedPtr<FJsonObject> Kinds = JObj(Wx, TEXT("kinds")))
    {
        for (const auto& KV : Kinds->Values)
        {
            const TSharedPtr<FJsonObject> K = KV.Value->AsObject();
            FWW3WeatherDef WD;
            WD.Key = FName(*KV.Key);
            WD.Name = JStr(K, TEXT("name"), FString(*KV.Key));
            WD.Vis = (float)JNum(K, TEXT("vis"), 1); WD.Acc = (float)JNum(K, TEXT("acc"), 1);
            WD.Spd = (float)JNum(K, TEXT("spd"), 1); WD.Air = (float)JNum(K, TEXT("air"), 1);
            WeatherKinds.Add(WD.Key, WD);
        }
    }

    if (const TSharedPtr<FJsonObject> DM = JObj(Sys, TEXT("damage_matrix")))
    {
        for (const auto& W : DM->Values)
        {
            const TSharedPtr<FJsonObject> Row = W.Value->AsObject();
            if (!Row.IsValid()) continue;
            for (const auto& A : Row->Values) DamageMatrix.Add(FString(*W.Key) + TEXT("|") + FString(*A.Key), (float)A.Value->AsNumber());
        }
    }

    WW3_LOG(TEXT("WW3GameMode: loaded %d factions, %d maps, %d unit defs, %d building defs"),
        Factions.Num(), Maps.Num(), NumUnits, NumBlds);
    return Factions.Num() > 0;
}

void AWW3GameMode::LoadBuiltinFallback()
{
    auto MakeEnt = [](const TCHAR* Key, const TCHAR* Name, EWW3Category Cat, int32 Cost, float Time, float HP, float Speed, float Dmg, float Rng, float Cd, const TCHAR* From, int32 Pow = 0)
    {
        FWW3EntityDef D; D.Key = Key; D.Name = Name; D.Category = Cat; D.CostFunds = Cost; D.BuildTimeSec = Time; D.HP = HP; D.Speed = Speed;
        D.Weapon.Damage = Dmg; D.Weapon.Range = Rng; D.Weapon.CooldownSec = Cd; D.Weapon.Type = Dmg > 0 ? FName(TEXT("gun")) : FName(TEXT("none"));
        D.bNoAttack = Dmg <= 0; D.ProducedAt = From; D.PowerDelta = Pow; D.Radius = Cat == EWW3Category::Infantry ? 7 : 14; D.Footprint = 80;
        D.Armor = Cat == EWW3Category::Infantry ? FName(TEXT("light")) : FName(TEXT("heavy")); D.Cls = Key;
        return D;
    };
    const TCHAR* Keys[] = { TEXT("IR"), TEXT("US") };
    const FLinearColor Cols[] = { FLinearColor(0.18f, 0.65f, 0.30f), FLinearColor(0.20f, 0.45f, 0.88f) };
    for (int32 i = 0; i < 2; ++i)
    {
        FWW3FactionDef F; F.Key = Keys[i]; F.Name = Keys[i]; F.Color = Cols[i]; F.HeroName = TEXT("Commander");
        F.Morale.Key = (i == 0) ? TEXT("zeal") : TEXT("pro");
        F.Morale.Name = (i == 0) ? TEXT("Zealous") : TEXT("Professional");
        F.Morale.Rout = (i == 0) ? 0.f : 0.15f;
        F.Superweapon.Name = TEXT("Rocket Barrage");
        F.AIBuildOrder = { TEXT("gen"), TEXT("barracks"), TEXT("factory"), TEXT("uplink") };
        for (const FWW3EntityDef& D : { MakeEnt(TEXT("inf"), TEXT("Rifle Squad"), EWW3Category::Infantry, 150, 5, 160, 50, 12, 170, 0.7f, TEXT("barracks")),
                                         MakeEnt(TEXT("tank"), TEXT("Main Battle Tank"), EWW3Category::Vehicle, 700, 10, 650, 58, 60, 200, 1.6f, TEXT("factory")),
                                         MakeEnt(TEXT("dozer"), TEXT("Construction Vehicle"), EWW3Category::Vehicle, 750, 10, 420, 64, 0, 0, 1, TEXT("hq")),
                                         MakeEnt(TEXT("harv"), TEXT("Supply Truck"), EWW3Category::Vehicle, 575, 8, 450, 62, 0, 0, 1, TEXT("hq")) })
        {
            FWW3EntityDef C = D; C.Cls = C.Key == TEXT("inf") ? FName(TEXT("inf")) : C.Key; F.Units.Add(C.Key, C);
        }
        FWW3EntityDef HQ = MakeEnt(TEXT("hq"), TEXT("Command HQ"), EWW3Category::Building, 2000, 30, 3000, 0, 0, 0, 1, TEXT(""), 10); HQ.Produces = { TEXT("dozer"), TEXT("harv") }; HQ.Footprint = 118;
        FWW3EntityDef BR = MakeEnt(TEXT("barracks"), TEXT("Barracks"), EWW3Category::Building, 500, 8, 900, 0, 0, 0, 1, TEXT("")); BR.Produces = { TEXT("inf") };
        FWW3EntityDef GN = MakeEnt(TEXT("gen"), TEXT("Generator"), EWW3Category::Building, 500, 8, 700, 0, 0, 0, 1, TEXT(""), 30);
        FWW3EntityDef FA = MakeEnt(TEXT("factory"), TEXT("War Factory"), EWW3Category::Building, 1200, 12, 1400, 0, 0, 0, 1, TEXT("")); FA.Produces = { TEXT("tank") }; FA.Requires = TEXT("barracks");
        FWW3EntityDef UP = MakeEnt(TEXT("uplink"), TEXT("Strike Center"), EWW3Category::Building, 2500, 20, 1500, 0, 0, 0, 1, TEXT(""), -20); UP.Requires = TEXT("factory");
        for (const FWW3EntityDef& B : { HQ, BR, GN, FA, UP }) { FWW3EntityDef C = B; C.Category = EWW3Category::Building; F.Buildings.Add(C.Key, C); }
        FactionOrder.Add(F.Key);
        Factions.Add(F.Key, F);
    }
}

void AWW3GameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    if (!LoadManifest()) { Factions.Reset(); FactionOrder.Reset(); LoadBuiltinFallback(); }
    PopulateWW3PagesDevMetadata();
    PopulateAll40MapsAndMedals();
    if (WeatherKinds.Num() == 0) { FWW3WeatherDef Clear; WeatherKinds.Add(Clear.Key, Clear); }
    CurrentWeather = WeatherKinds.Contains(TEXT("clear")) ? WeatherKinds[TEXT("clear")] : WeatherKinds.CreateConstIterator().Value();

    // Consume match configuration passed from L_MainMenu via UWW3GameInstance
    if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
    {
        if (GI->PendingMatch.bConfigured)
        {
            if (GI->PendingMatch.ModeIndex == 1)      MatchMode = EWW3MatchMode::TestRange;
            else if (GI->PendingMatch.ModeIndex == 2) MatchMode = EWW3MatchMode::Mission;
            else if (GI->PendingMatch.ModeIndex == 3) MatchMode = EWW3MatchMode::Tutorial;
            else                                      MatchMode = EWW3MatchMode::Battle;

            if (Factions.Contains(GI->PendingMatch.PlayerFaction)) PlayerFaction = GI->PendingMatch.PlayerFaction;
            if (Factions.Contains(GI->PendingMatch.EnemyFaction))  EnemyFaction = GI->PendingMatch.EnemyFaction;
            if (Maps.IsValidIndex(GI->PendingMatch.MapIndex))      SelectedMapIndex = GI->PendingMatch.MapIndex;

            AIDifficulty = FMath::Clamp(GI->PendingMatch.Difficulty, 0, 3);
            SelectedConditionIndex = GI->PendingMatch.ConditionIndex;
            SelectedSeasonIndex = GI->PendingMatch.SeasonIndex;
            SelectedPlayerCountMode = GI->PendingMatch.PlayerCountMode;
            MassUnitsPerSide = FMath::Clamp(GI->PendingMatch.MassUnitsPerSide, 48, 500);
            bFogOfWarEnabled = GI->PendingMatch.bFogOfWar;
            UE_LOG(LogTemp, Display, TEXT("WW3_MATCH_CONFIG_APPLIED: Mode=%d Player=%s Enemy=%s Map=%d Diff=%d Mass=%d FoW=%d"),
                GI->PendingMatch.ModeIndex, *PlayerFaction.ToString(), *EnemyFaction.ToString(), SelectedMapIndex, AIDifficulty, MassUnitsPerSide, bFogOfWarEnabled ? 1 : 0);
        }
    }

    // WW3_Main starts in live match mode (L_MainMenu handles boot-to-main-menu); Esc opens Pause Menu anytime.
    bInMainMenu = false;
    int32 MenuFlag = 0;
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Menu="), MenuFlag)) bInMainMenu = (MenuFlag != 0);
}

void AWW3GameMode::BeginPlay()
{
    Super::BeginPlay();
    // Suppress noisy UE viewport warnings ("LIGHTING NEEDS TO BE REBUILT" etc.) for clean CoH3 presentation
    if (GEngine)
    {
        GEngine->bEnableOnScreenDebugMessages = false;
    }
    SetupEnvironment();
    SetupMatch();

    if (FParse::Param(FCommandLine::Get(), TEXT("WW3StressTest500")))
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
            {
                const auto Rep = MassSys->Run500v500StressAndParityTest(500, 120, 20261225LL);
                const FString JsonOut = FString::Printf(
                    TEXT("{\n  \"total_units\": %d,\n  \"team0_alive\": %d,\n  \"team1_alive\": %d,\n  \"ticks\": %d,\n  \"avg_tick_ms\": %.4f,\n  \"max_tick_ms\": %.4f,\n  \"checksum_a\": \"%llu\",\n  \"checksum_b\": \"%llu\",\n  \"deterministic_match\": %s,\n  \"under_4ms_budget\": %s\n}\n"),
                    Rep.TotalUnitsSpawned, Rep.Team0Alive, Rep.Team1Alive, Rep.TicksSimulated,
                    Rep.AvgTickMs, Rep.MaxTickMs,
                    static_cast<unsigned long long>(Rep.ChecksumRunA),
                    static_cast<unsigned long long>(Rep.ChecksumRunB),
                    Rep.bDeterministicMatch ? TEXT("true") : TEXT("false"),
                    Rep.bUnder4msBudget ? TEXT("true") : TEXT("false"));
                const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_StressTest500.json"));
                FFileHelper::SaveStringToFile(JsonOut, *OutPath);
                UE_LOG(LogTemp, Display, TEXT("WW3_STRESS500_RESULT: Units=%d AvgTickMs=%.3f MaxTickMs=%.3f DetMatch=%d Under4ms=%d Checksum=%llu"),
                    Rep.TotalUnitsSpawned, Rep.AvgTickMs, Rep.MaxTickMs,
                    Rep.bDeterministicMatch ? 1 : 0, Rep.bUnder4msBudget ? 1 : 0,
                    static_cast<unsigned long long>(Rep.ChecksumRunA));
            }
        }
        if (FParse::Param(FCommandLine::Get(), TEXT("WW3StressExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }
}

void AWW3GameMode::SetupEnvironment()
{
    UWorld* W = GetWorld();
    if (!W) return;
    for (TActorIterator<ADirectionalLight> It(W); It; ++It) { Sun = *It; break; }
    for (TActorIterator<AExponentialHeightFog> It(W); It; ++It) { Fog = *It; break; }
    for (TActorIterator<ASkyLight> It(W); It; ++It) { SkyLightActor = *It; break; }

    if (Sun)
    {
        if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
        {
            DLC->SetMobility(EComponentMobility::Movable);
            DLC->SetAtmosphereSunLight(true);
            DLC->bUseTemperature = true;
            DLC->SetTemperature(5800.f);
            BaseSunIntensity = FMath::Clamp(DLC->Intensity, 6.5f, 9.5f);
            DLC->SetIntensity(BaseSunIntensity);
        }
    }
    if (Fog)
    {
        if (UExponentialHeightFogComponent* FC = Fog->GetComponent())
        {
            FC->SetMobility(EComponentMobility::Movable);
            BaseFogDensity = FMath::Clamp(FC->FogDensity, 0.005f, 0.010f);
            FC->SetFogDensity(BaseFogDensity);
        }
    }
    TimeOfDayHours = StartHour;
    TickDayNight(0.f);
}

void AWW3GameMode::ClearMatchActors()
{
    for (AWW3Entity* E : Entities) { if (IsValid(E)) E->Destroy(); }
    Entities.Reset();
    for (AWW3CapturableActor* C : CapturableActors) { if (IsValid(C)) C->Destroy(); }
    CapturableActors.Reset();
    for (AWW3CoverPropActor* P : CoverProps) { if (IsValid(P)) P->Destroy(); }
    CoverProps.Reset();
    for (AActor* A : BattlefieldProps) { if (IsValid(A)) A->Destroy(); }
    BattlefieldProps.Reset();
    for (AActor* S : ScorchActors) { if (IsValid(S)) S->Destroy(); }
    ScorchActors.Reset();
    TacticalAlerts.Reset();
    FloatingTexts.Reset();
    SmokeZones.Reset();
    RevetmentZones.Reset();
    TeamPings.Reset();
    MapStrokes.Reset();
    RecentKillTimestamps.Reset();
    ActiveRideMissile = nullptr;
    LastCapturableOwners.Reset();
    if (UWorld* W = GetWorld())
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            MassSys->ClearAllUnits();
        }
    }
}

void AWW3GameMode::LaunchMassBattle500v500(int32 UnitsPerSide)
{
    MassUnitsPerSide = FMath::Clamp(UnitsPerSide, 50, 500);
    if (UWorld* W = GetWorld())
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, MassUnitsPerSide, 20261225LL);
            PushTacticalAlert(
                FString::Printf(TEXT("%dv%d MASS BATTLE ACTIVE"), MassUnitsPerSide, MassUnitsPerSide),
                TEXT("Deterministic Mass Entity ECS (LOD0/1/2)"),
                FVector::ZeroVector,
                FLinearColor(0.28f, 0.88f, 0.96f, 1.f),
                9.f);
        }
    }
}

void AWW3GameMode::RestartMatch(EWW3MatchMode NewMode, FName NewPlayerFaction, FName NewEnemyFaction, int32 NewMapIdx)
{
    MatchMode = NewMode;
    PlayerFaction = NewPlayerFaction;
    EnemyFaction = NewEnemyFaction;
    if (Maps.IsValidIndex(NewMapIdx)) SelectedMapIndex = NewMapIdx;

    ClearMatchActors();
    WinnerTeam = -1;
    MatchTime = 0.f;
    SetupMatch();

    if (FParse::Param(FCommandLine::Get(), TEXT("WW3StressTest500")))
    {
        if (UWorld* W = GetWorld())
        {
            if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
            {
                const auto Rep = MassSys->Run500v500StressAndParityTest(500, 120, 20261225LL);
                const FString JsonOut = FString::Printf(
                    TEXT("{\n  \"total_units\": %d,\n  \"team0_alive\": %d,\n  \"team1_alive\": %d,\n  \"ticks\": %d,\n  \"avg_tick_ms\": %.4f,\n  \"max_tick_ms\": %.4f,\n  \"checksum_a\": \"%llu\",\n  \"checksum_b\": \"%llu\",\n  \"deterministic_match\": %s,\n  \"under_4ms_budget\": %s\n}\n"),
                    Rep.TotalUnitsSpawned, Rep.Team0Alive, Rep.Team1Alive, Rep.TicksSimulated,
                    Rep.AvgTickMs, Rep.MaxTickMs,
                    static_cast<unsigned long long>(Rep.ChecksumRunA),
                    static_cast<unsigned long long>(Rep.ChecksumRunB),
                    Rep.bDeterministicMatch ? TEXT("true") : TEXT("false"),
                    Rep.bUnder4msBudget ? TEXT("true") : TEXT("false"));
                const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_StressTest500.json"));
                FFileHelper::SaveStringToFile(JsonOut, *OutPath);
                UE_LOG(LogTemp, Display, TEXT("WW3_STRESS500_RESULT: Units=%d AvgTickMs=%.3f MaxTickMs=%.3f DetMatch=%d Under4ms=%d Checksum=%llu"),
                    Rep.TotalUnitsSpawned, Rep.AvgTickMs, Rep.MaxTickMs,
                    Rep.bDeterministicMatch ? 1 : 0, Rep.bUnder4msBudget ? 1 : 0,
                    static_cast<unsigned long long>(Rep.ChecksumRunA));
            }
        }
        if (FParse::Param(FCommandLine::Get(), TEXT("WW3StressExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }
}

void AWW3GameMode::SetupMatch()
{
    FString Pf, Ef, ModeStr;
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Faction="), Pf)) PlayerFaction = FName(*Pf);
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Enemy="), Ef)) EnemyFaction = FName(*Ef);
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Mode="), ModeStr))
    {
        if (ModeStr.Equals(TEXT("TestRange"), ESearchCase::IgnoreCase)) MatchMode = EWW3MatchMode::TestRange;
    }

    if (!Factions.Contains(PlayerFaction)) PlayerFaction = FactionOrder.Num() ? FactionOrder[0] : NAME_None;
    if (!Factions.Contains(EnemyFaction) || EnemyFaction == PlayerFaction)
    {
        EnemyFaction = NAME_None;
        for (const FName& K : FactionOrder) { if (K != PlayerFaction) { EnemyFaction = K; break; } }
        if (EnemyFaction.IsNone()) EnemyFaction = PlayerFaction;
    }

    if (MatchMode == EWW3MatchMode::Tutorial)
    {
        if (Factions.Contains(TEXT("RS"))) PlayerFaction = TEXT("RS");
        TutorialStep = 0;
    }
    if (MatchMode == EWW3MatchMode::TestRange)
    {
        TestRangeAIMode = EWW3TestRangeAI::Passive;
        bGodInfAmmo = true;
        bGodInvincible = false;
        bGodInstBuild = false;
        bTestRangeClickToSpawn = false;
        bTestRangeControlBoth = true;
        bTestRangeStageFreeze = false;
        bTestRangeAutoOrbit = false;
        MatchSpeedScale = 1.f;
    }
    Teams.SetNum(2);
    Teams[0] = FWW3TeamState(); Teams[0].TeamId = 0; Teams[0].Faction = PlayerFaction; Teams[0].bAI = false;
    Teams[1] = FWW3TeamState(); Teams[1].TeamId = 1; Teams[1].Faction = EnemyFaction; Teams[1].bAI = true;
    for (FWW3TeamState& T : Teams)
    {
        T.Funds = (MatchMode == EWW3MatchMode::TestRange) ? 50000.f : (MatchMode == EWW3MatchMode::Tutorial ? 4500.f : 3200.f);
        T.AIWaveSize = AIWaveStart;
        T.AIFirstWaveAt = AIFirstWave;
        T.AIThink = 1.5f;
    }

    const FVector Base0(-BaseSeparation * 0.5f, 0.f, 0.f);
    const FVector Base1(BaseSeparation * 0.5f, 0.f, 0.f);

    if (UWorld* W = GetWorld())
    {
        if (UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>()) Combat->ResetCombat();
        if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>()) Terr->ResetTerritory();
        if (UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>())
        {
            FoW->bFogDisabled = (MatchMode == EWW3MatchMode::TestRange) || !bFogOfWarEnabled;
            FoW->ResetFog(FoW->bFogDisabled);
        }
    }

    BuildBattlefieldTerrainAndCover(Base0, Base1);
    BuildDistinctMapFeatures(GetCurrentMap(), Base0, Base1);
    ApplyMapThemeTint();

    // Build 256x200 terrain/water/bridge/slope/road Navigation Grid BEFORE spawning bases & armies!
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            PathSys->ResetNavigation();
            const FWW3MapDef* CM = GetCurrentMap();
            PathSys->BuildNavigationGridFromWorld(CM ? CM->bHasWater : true);
        }
        if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            PhysSys->SetWeatherWind(CurrentWeather.Key);
        }
    }

    SpawnStartingBase(0, Base0, 0.f);
    SpawnStartingBase(1, Base1, 180.f);
    if (MatchMode == EWW3MatchMode::TestRange)
    {
        // Clean ww3rts.pages.dev Test Range: spawn a live Red target range outpost right across midfield for instant testing!
        TestRangeSpawnEnemyOutpost((Base0 + Base1) * 0.5f + FVector(2200.f, 0.f, 0.f));
    }
    if (UWorld* W = GetWorld())
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            const bool bForce500 = FParse::Param(FCommandLine::Get(), TEXT("WW3Mass500"));
            if (bForce500)
            {
                MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, MassUnitsPerSide, 20261225LL);
            }
            else if (MatchMode != EWW3MatchMode::TestRange)
            {
                MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, 48, 20261225LL);
            }
        }
    }
    RecomputePower();
    TickTerritoryAndFoW(0.1f);
    RecentSoundtrackStrikes.Reset();
    SoundtrackSceneAccum = 0.f;
    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
            {
                Aud->MasterVolume = GI->MasterVolume;
                Aud->MusicVolume = GI->MusicVolume;
                Aud->SFXVolume = GI->SFXVolume;
                Aud->VOVolume = GI->VoiceVolume;
                Aud->ApplyMixVolumes();
            }
            Aud->NotifyMatchStarted(PlayerFaction, MatchMode == EWW3MatchMode::TestRange);
        }
    }
    PushTacticalAlert(TEXT("OPERATIONS COMMENCED"), GetCurrentMap() ? GetCurrentMap()->Name : TEXT("Skirmish"), Base0, FLinearColor(0.86f, 0.72f, 0.28f, 1.f), 7.f);
}

void AWW3GameMode::ApplyMapThemeTint()
{
    const FWW3MapDef* CurMap = GetCurrentMap();
    UWorld* W = GetWorld();
    if (!CurMap || !W) return;

    // Hyper-realistic CoH3 biome calibration across all 53 maps (clamped to realistic sRGB 40-180 albedos!)
    FLinearColor PrimaryTint(0.56f, 0.49f, 0.37f, 1.f);
    FLinearColor SecondaryTint(0.42f, 0.36f, 0.27f, 1.f);
    float SnowBlend = 0.0f;
    float SunTempK = 5800.f;
    FLinearColor WaterShallow(0.04f, 0.16f, 0.19f, 1.f);
    FLinearColor WaterDeep(0.012f, 0.045f, 0.075f, 1.f);

    const bool bForceWinter = (SelectedSeasonIndex == 3);
    const bool bForceAutumn = (SelectedSeasonIndex == 2);

    if (bForceWinter || CurMap->Theme == TEXT("snow") || CurMap->Theme == TEXT("arctic"))
    {
        PrimaryTint = FLinearColor(0.48f, 0.51f, 0.54f, 1.f);
        SecondaryTint = FLinearColor(0.32f, 0.34f, 0.36f, 1.f);
        SnowBlend = 0.72f;
        SunTempK = 6800.f;
        WaterShallow = FLinearColor(0.05f, 0.12f, 0.18f, 1.f);
        WaterDeep = FLinearColor(0.015f, 0.035f, 0.065f, 1.f);
    }
    else if (CurMap->Theme == TEXT("temperate") || CurMap->Theme == TEXT("forest") || CurMap->Theme == TEXT("euro") || CurMap->Theme == TEXT("green"))
    {
        PrimaryTint = bForceAutumn ? FLinearColor(0.44f, 0.36f, 0.22f, 1.f) : FLinearColor(0.28f, 0.38f, 0.21f, 1.f);
        SecondaryTint = FLinearColor(0.30f, 0.26f, 0.19f, 1.f);
        SunTempK = 6100.f;
        WaterShallow = FLinearColor(0.03f, 0.12f, 0.14f, 1.f);
        WaterDeep = FLinearColor(0.01f, 0.04f, 0.06f, 1.f);
    }
    else if (CurMap->Theme == TEXT("mountain") || CurMap->Theme == TEXT("alpine"))
    {
        PrimaryTint = FLinearColor(0.45f, 0.42f, 0.36f, 1.f);
        SecondaryTint = FLinearColor(0.32f, 0.31f, 0.29f, 1.f);
        SnowBlend = 0.16f;
        SunTempK = 6000.f;
    }
    else if (CurMap->Theme == TEXT("urban") || CurMap->Theme == TEXT("city"))
    {
        PrimaryTint = FLinearColor(0.42f, 0.40f, 0.36f, 1.f);
        SecondaryTint = FLinearColor(0.30f, 0.29f, 0.27f, 1.f);
        SunTempK = 5600.f;
    }

    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        UStaticMeshComponent* SMC = It->GetStaticMeshComponent();
        if (!SMC) continue;
        const FString Name = It->GetName();
        UMaterialInterface* Mat0 = SMC->GetMaterial(0);
        const bool bIsGround = Name.Contains(TEXT("Battlefield_Ground")) || (Mat0 && Mat0->GetName().Contains(TEXT("M_WW3_CoH3_Terrain")));
        if (bIsGround)
        {
            if (UMaterialInstanceDynamic* MID = SMC->CreateAndSetMaterialInstanceDynamic(0))
            {
                MID->SetVectorParameterValue(TEXT("GroundTint"), PrimaryTint);
                MID->SetVectorParameterValue(TEXT("SecondaryTint"), SecondaryTint);
                MID->SetScalarParameterValue(TEXT("SnowBlend"), SnowBlend);
            }
        }
        else if (Name.Contains(TEXT("WaterPlane")) || (Mat0 && Mat0->GetName().Contains(TEXT("M_WW3_CoH3_Water"))))
        {
            It->SetActorHiddenInGame(!CurMap->bHasWater);
            if (CurMap->bHasWater)
            {
                if (UMaterialInstanceDynamic* WMID = SMC->CreateAndSetMaterialInstanceDynamic(0))
                {
                    WMID->SetVectorParameterValue(TEXT("ShallowColor"), WaterShallow);
                    WMID->SetVectorParameterValue(TEXT("DeepColor"), WaterDeep);
                }
            }
        }
    }
    if (Sun)
    {
        if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
        {
            DLC->SetTemperature(SunTempK);
        }
    }
    if (Fog)
    {
        if (UExponentialHeightFogComponent* FC = Fog->GetComponent())
        {
            FC->SetFogInscatteringColor(CurMap->FogTint);
        }
    }
}

void AWW3GameMode::PushTacticalAlert(const FString& Title, const FString& Detail, const FVector& WorldLoc, const FLinearColor& Accent, float Duration)
{
    FWW3TacticalAlert A;
    A.Title = Title;
    A.Detail = Detail;
    A.WorldLoc = WorldLoc;
    A.Accent = Accent;
    A.TimeRemaining = Duration;
    A.TotalTime = Duration;
    TacticalAlerts.Insert(A, 0);
    if (TacticalAlerts.Num() > 5) TacticalAlerts.SetNum(5);
}

void AWW3GameMode::NotifyPlayerUnderAttack(AWW3Entity* Victim)
{
    if (!Victim || UnderAttackAlertCooldown > 0.f) return;
    UnderAttackAlertCooldown = 7.5f;
    const bool bIsBase = Victim->IsBuilding();
    PushTacticalAlert(
        bIsBase ? TEXT("BASE UNDER ATTACK!") : TEXT("FORCES ENGAGED"),
        Victim->Def.Name,
        Victim->GetActorLocation(),
        FLinearColor(0.98f, 0.24f, 0.18f, 1.f),
        8.f);

    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayFactionVO(Victim->FactionKey, bIsBase ? TEXT("base_attack") : TEXT("underfire"), 0.85f);
        if (bIsBase) Aud->PlayUISFX(TEXT("alert"), 0.65f);
        Aud->NotifySoundtrackEvent(bIsBase ? EWW3SoundtrackEvent::BaseUnderAttack : EWW3SoundtrackEvent::TroopsUnderFire);
    }
}

void AWW3GameMode::RecordSoundtrackStrike(const FVector& WorldLoc)
{
    RecentSoundtrackStrikes.Add(TPair<FVector, float>(WorldLoc, 5.5f));
    if (RecentSoundtrackStrikes.Num() > 16)
    {
        RecentSoundtrackStrikes.RemoveAt(0);
    }
}

void AWW3GameMode::TickSoundtrackSceneAnalyzer(float Dt)
{
    for (int32 i = RecentSoundtrackStrikes.Num() - 1; i >= 0; --i)
    {
        RecentSoundtrackStrikes[i].Value -= Dt;
        if (RecentSoundtrackStrikes[i].Value <= 0.f)
        {
            RecentSoundtrackStrikes.RemoveAt(i);
        }
    }

    SoundtrackSceneAccum += Dt;
    if (SoundtrackSceneAccum < 0.5f) return;
    SoundtrackSceneAccum = 0.f;

    UWorld* W = GetWorld();
    if (!W || bInMainMenu || WinnerTeam >= 0) return;
    UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>();
    if (!Aud) return;

    APlayerController* PC = W->GetFirstPlayerController();
    int32 ViewW = 1280, ViewH = 720;
    if (PC) PC->GetViewportSize(ViewW, ViewH);
    const float MarginX = ViewW * 0.12f;
    const float MarginY = ViewH * 0.12f;

    auto IsOnScreen = [&](const FVector& WorldLoc) -> bool
    {
        if (!PC || ViewW <= 0 || ViewH <= 0) return true;
        FVector2D SP;
        if (!PC->ProjectWorldLocationToScreen(WorldLoc, SP, true)) return false;
        return SP.X >= -MarginX && SP.X <= ViewW + MarginX && SP.Y >= -MarginY && SP.Y <= ViewH + MarginY;
    };

    const float NowSec = W->GetTimeSeconds();
    FWW3BattleSceneSnapshot Snap;
    Snap.MatchTime = MatchTime;
    Snap.bIsSandbox = (MatchMode == EWW3MatchMode::TestRange);

    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || E->Team < 0) continue;
        const bool bIsMe = (E->Team == 0);
        const bool bConstructedBld = E->IsBuilding() ? E->bConstructed : true;

        // Force-balance totals for Last Stand detection (ytFactionLosing)
        if (bConstructedBld)
        {
            const float HP = FMath::Max(0.f, E->Health);
            if (bIsMe)
            {
                Snap.MyTotalHP += HP;
                if (E->IsBuilding())
                {
                    Snap.MyBuildings++;
                    if (E->Def.Key == TEXT("hq"))
                    {
                        Snap.MyHQCount++;
                        if (E->MaxHealth > 0.f && HP < E->MaxHealth * 0.45f) Snap.bHQLow = true;
                    }
                }
            }
            else
            {
                Snap.FoeTotalHP += HP;
            }
        }

        const bool bOn = IsOnScreen(E->GetActorLocation());
        const bool bFiring = (E->LastFireTime > 0.f && (NowSec - E->LastFireTime) < 2.2f);
        const bool bHit = (E->LastHitTime > 0.f && (NowSec - E->LastHitTime) < 2.4f);
        const bool bIsAir = (E->Def.Category == EWW3Category::Aircraft);
        const bool bIsHeavy = (E->Def.Category == EWW3Category::Vehicle || E->Def.Category == EWW3Category::Naval || E->Def.Armor == TEXT("heavy") || (E->IsBuilding() && E->Def.Weapon.Damage > 0.f));

        if (bOn)
        {
            if (!E->IsBuilding() && !E->Def.bNoAttack)
            {
                if (bIsMe) Snap.ScrMyUnits++;
                else Snap.ScrFoeUnits++;
            }
            if (bFiring) Snap.ScrFire += (bIsHeavy || bIsAir) ? 1.8f : 1.0f;
            if (bHit) Snap.ScrHit++;
            if ((bFiring || bHit) && bIsHeavy) Snap.ScrHeavy++;
            if ((bFiring || bHit) && bIsAir) Snap.ScrAir++;
            if (bHit && E->IsBuilding())
            {
                if (bIsMe) Snap.ScrMyBldHit++;
                else Snap.ScrFoeBldHit++;
            }
        }
        else if (bIsMe && bHit)
        {
            Snap.OffMyHit++;
            if (E->IsBuilding()) Snap.OffMyBldHit++;
        }
    }

    for (const TPair<FVector, float>& St : RecentSoundtrackStrikes)
    {
        if (IsOnScreen(St.Key)) Snap.ScrStrike++;
    }

    for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It)
    {
        AWW3ProjectileActor* P = *It;
        if (!P || !IsValid(P)) continue;
        if (IsOnScreen(P->GetActorLocation()))
        {
            Snap.ScrProj++;
        }
    }

    Aud->UpdateBattleScene(Snap);
}

void AWW3GameMode::BuildBattlefieldTerrainAndCover(const FVector& Base0, const FVector& Base1)
{
    UWorld* W = GetWorld();
    if (!W) return;

    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    if (Terr)
    {
        Terr->BuildSymmetricSkirmishRoads(Base0, Base1);
    }

    // Spawn symmetric neutral capturable structures (Oil Derricks, Quarries, Mines, Power Plants, Field Hospitals)
    const FVector Mid = (Base0 + Base1) * 0.5f;
    struct FSiteSpec { EWW3CapturableKind Kind; FVector Pos; const TCHAR* MeshPath; };
    const TArray<FSiteSpec> Sites = {
        { EWW3CapturableKind::OilDerrick,    Mid + FVector(-2450.f, -680.f, 0.f),  TEXT("/Game/Assets/BakedModels/watertower/watertower/StaticMeshes/watertower") },
        { EWW3CapturableKind::Mine,          Mid + FVector(2450.f,  5450.f, 0.f),  TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container") },
        { EWW3CapturableKind::Quarry,        Mid + FVector(-2450.f, -5450.f, 0.f), TEXT("/Game/Assets/BakedModels/containerG/containerG/StaticMeshes/containerG") },
        { EWW3CapturableKind::PowerPlant,    Mid + FVector(-4600.f, 3400.f, 0.f),  TEXT("/Game/Assets/BakedModels/b_fact/b_fact/StaticMeshes/b_fact") },
        { EWW3CapturableKind::PowerPlant,    Mid + FVector(4600.f, -3400.f, 0.f),  TEXT("/Game/Assets/BakedModels/b_fact/b_fact/StaticMeshes/b_fact") },
        { EWW3CapturableKind::FieldHospital, Mid + FVector(-4600.f, -3400.f, 0.f), TEXT("/Game/Assets/BakedModels/tent/tent/StaticMeshes/tent") },
        { EWW3CapturableKind::FieldHospital, Mid + FVector(4600.f, 3400.f, 0.f),   TEXT("/Game/Assets/BakedModels/tent/tent/StaticMeshes/tent") }
    };

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto GroundAt = [&](const FVector& InPos) -> FVector
    {
        FHitResult Hit;
        FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3SiteGround), false);
        if (W->LineTraceSingleByObjectType(Hit, FVector(InPos.X, InPos.Y, 5000.f), FVector(InPos.X, InPos.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
        {
            return FVector(InPos.X, InPos.Y, Hit.ImpactPoint.Z);
        }
        return FVector(InPos.X, InPos.Y, 0.f);
    };

    for (const FSiteSpec& S : Sites)
    {
        const FVector GPos = GroundAt(S.Pos);
        if (AWW3CapturableActor* Act = W->SpawnActor<AWW3CapturableActor>(AWW3CapturableActor::StaticClass(), GPos, FRotator::ZeroRotator, P))
        {
            const int32 Id = Terr ? Terr->RegisterCapturable(S.Kind, GPos, Act) : -1;
            UStaticMesh* Mesh = ResolveMesh(S.MeshPath, NAME_None);
            Act->InitSite(S.Kind, Id, Mesh, PlaneMesh, GetTacticalRingMaterial());
            CapturableActors.Add(Act);
        }
    }

    // Spawn CoH3 directional cover props (real 3D sandbag walls, fences, barrels, realistic trees!)
    UStaticMesh* SandbagMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
    UStaticMesh* FenceMesh   = ResolveMesh(TEXT("/Game/Assets/BakedModels/fence/fence/StaticMeshes/fence"), NAME_None);
    UStaticMesh* CrateMesh   = ResolveMesh(TEXT("/Game/Assets/BakedModels/barrel/barrel/StaticMeshes/barrel"), NAME_None);
    UStaticMesh* TreeMesh    = ResolveMesh(TEXT("/Game/Assets/BakedModels/tree1/tree1/StaticMeshes/tree1"), NAME_None);
    UStaticMesh* TreeMesh2   = ResolveMesh(TEXT("/Game/Assets/BakedModels/tree2/tree2/StaticMeshes/tree2"), NAME_None);

    auto SpawnCover = [&](const FVector& Pos, float Yaw, EWW3CoverLevel Lv, UStaticMesh* M, float TargetSpanUU)
    {
        if (!M) return;
        const FVector GPos = GroundAt(Pos);
        if (GPos.Z < -35.f) return; // Never spawn sandbags underwater in the sea strait!
        if (AWW3CoverPropActor* Prop = W->SpawnActor<AWW3CoverPropActor>(AWW3CoverPropActor::StaticClass(), GPos, FRotator(0.f, Yaw, 0.f), P))
        {
            const FBoxSphereBounds B = M->GetBounds();
            const float MaxE = FMath::Max3<float>((float)B.BoxExtent.X, (float)B.BoxExtent.Y, 1.f) * 2.f;
            const float S = TargetSpanUU / MaxE;
            Prop->InitCoverProp(Lv, M, nullptr, FVector(S), Lv == EWW3CoverLevel::Heavy ? 500.f : 260.f);
            CoverProps.Add(Prop);
        }
    };

    // Symmetric tactical sandbag lines & fighting positions on Center, North, and South lanes
    const float LanesY[3] = { -4800.f, 0.f, 4800.f };
    const float OffsetsX[3] = { -6200.f, -2400.f, 2400.f };
    for (float LY : LanesY)
    {
        for (float OX : OffsetsX)
        {
            SpawnCover(Mid + FVector(OX, LY + 580.f, 0.f), 0.f, EWW3CoverLevel::Heavy, SandbagMesh, 440.f);
            SpawnCover(Mid + FVector(OX, LY - 580.f, 0.f), 0.f, EWW3CoverLevel::Heavy, SandbagMesh, 440.f);
            SpawnCover(Mid + FVector(OX + 900.f, LY + 1200.f, 0.f), 30.f, EWW3CoverLevel::Light, CrateMesh, 220.f);
            SpawnCover(Mid + FVector(OX - 900.f, LY - 1200.f, 0.f), -30.f, EWW3CoverLevel::Light, FenceMesh, 420.f);
        }
    }

    // Realistic military perimeter fortifications (weathered olive shipping containers, sandbags, fences)
    UStaticMesh* ContMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container"), NAME_None);
    UMaterialInterface* ContMat = GetMilContainerMaterial();
    for (int32 i = 0; i < 28; ++i)
    {
        UStaticMesh* PM = (i % 3 == 0 && ContMesh) ? ContMesh : ((i % 3 == 1 && SandbagMesh) ? SandbagMesh : FenceMesh);
        if (!PM) continue;
        const float Ang = (2.f * PI * i) / 28.f;
        const float RadX = 13800.f + FMath::Sin(i * 2.3f) * 1200.f;
        const float RadY = 9200.f + FMath::Cos(i * 1.9f) * 900.f;
        const FVector TLoc(FMath::Cos(Ang) * RadX, FMath::Sin(Ang) * RadY, 0.f);
        if (AStaticMeshActor* TA = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), TLoc, FRotator(0.f, FMath::RadiansToDegrees(Ang) + 90.f, 0.f), P))
        {
            UStaticMeshComponent* SMC = TA->GetStaticMeshComponent();
            SMC->SetMobility(EComponentMobility::Movable);
            SMC->SetStaticMesh(PM);
            if (PM == ContMesh && ContMat)
            {
                for (int32 mi = 0; mi < SMC->GetNumMaterials(); ++mi) SMC->SetMaterial(mi, ContMat);
            }
            const FBoxSphereBounds B = PM->GetBounds();
            const float MaxH = FMath::Max3<float>((float)B.BoxExtent.X * 2.f, (float)B.BoxExtent.Y * 2.f, 1.f);
            const float S = ((PM == ContMesh) ? 620.f : 440.f) / MaxH;
            SMC->SetWorldScale3D(FVector(S));
            BattlefieldProps.Add(TA);
        }
    }
}

void AWW3GameMode::SpawnStartingBase(int32 TeamId, const FVector& C, float Yaw)
{
    const float Fwd = (Yaw == 0.f) ? 1.f : -1.f;
    SpawnEntity(TeamId, TEXT("hq"), true, C, true, Yaw);
    SpawnEntity(TeamId, TEXT("barracks"), true, C + FVector(0.f, 1950.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("gen"), true, C + FVector(-350.f * Fwd, -1850.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("dozer"), false, C + FVector(1250.f * Fwd, -820.f, 0.f), true, Yaw);
    AWW3Entity* Truck = SpawnEntity(TeamId, TEXT("harv"), false, C + FVector(-1350.f * Fwd, 950.f, 0.f), true, Yaw);
    if (Truck) Truck->JobPhase = 1;

    // Starting CoH3 combat battlegroup: 6 spaced 4-man infantry fireteams + 2 MBTs + AT squad + Faction Hero
    for (int32 i = 0; i < 6; ++i)
    {
        SpawnEntity(TeamId, TEXT("inf"), false, C + FVector((1850.f + (i / 3) * 460.f) * Fwd, -520.f + (i % 3) * 520.f, 0.f), true, Yaw);
    }
    SpawnEntity(TeamId, TEXT("tank"), false, C + FVector(2850.f * Fwd, -680.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("tank"), false, C + FVector(2850.f * Fwd, 680.f, 0.f), true, Yaw);

    if (const FWW3FactionDef* F = GetTeamFaction(TeamId))
    {
        if (F->Units.Contains(TEXT("at")))
        {
            SpawnEntity(TeamId, TEXT("at"), false, C + FVector(2200.f * Fwd, 900.f, 0.f), true, Yaw);
        }
        if (F->Units.Contains(F->HeroUnitKey))
        {
            if (AWW3Entity* Hero = SpawnEntity(TeamId, F->HeroUnitKey, false, C + FVector(1100.f * Fwd, 650.f, 0.f), true, Yaw))
            {
                if (!F->HeroName.IsEmpty()) Hero->Def.Name = F->HeroName;
                Hero->Def.bLeader = true;
            }
        }
    }
}

const FWW3FactionDef* AWW3GameMode::GetTeamFaction(int32 TeamId) const
{
    const FWW3TeamState* T = GetTeamConst(TeamId);
    return T ? Factions.Find(T->Faction) : nullptr;
}

UStaticMesh* AWW3GameMode::GetFallbackMesh(FName Shape) const
{
    if (Shape == TEXT("Cylinder")) return CylinderMesh;
    if (Shape == TEXT("Cone")) return ConeMesh;
    if (Shape == TEXT("Sphere")) return SphereMesh;
    if (Shape == TEXT("Plane")) return PlaneMesh;
    return CubeMesh;
}

UStaticMesh* AWW3GameMode::ResolveMesh(const FString& Key, FName Fallback)
{
    if (!Key.IsEmpty())
    {
        if (TObjectPtr<UStaticMesh>* Found = MeshCache.Find(Key)) { if (*Found) return *Found; }
        else
        {
            UStaticMesh* M = nullptr;
            if (FPackageName::IsValidLongPackageName(Key) && FPackageName::DoesPackageExist(Key))
            {
                M = LoadObject<UStaticMesh>(nullptr, *(Key + TEXT(".") + FPackageName::GetShortName(Key)), nullptr, LOAD_NoWarn | LOAD_Quiet);
            }
            MeshCache.Add(Key, M);
            if (M) return M;
            if (!MissingAssets.Contains(Key)) { MissingAssets.Add(Key); }
        }
    }
    return Fallback.IsNone() ? nullptr : GetFallbackMesh(Fallback);
}

USkeletalMesh* AWW3GameMode::ResolveSkeletalMesh(const FString& Key)
{
    if (Key.IsEmpty()) return nullptr;
    if (TObjectPtr<USkeletalMesh>* Found = SkelMeshCache.Find(Key)) return Found->Get();
    USkeletalMesh* M = nullptr;
    if (FPackageName::IsValidLongPackageName(Key) && FPackageName::DoesPackageExist(Key))
    {
        M = LoadObject<USkeletalMesh>(nullptr, *(Key + TEXT(".") + FPackageName::GetShortName(Key)), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    SkelMeshCache.Add(Key, M);
    return M;
}

USoundBase* AWW3GameMode::ResolveSound(const FString& Key)
{
    if (Key.IsEmpty()) return nullptr;
    if (TObjectPtr<USoundBase>* Found = SoundCache.Find(Key)) return *Found;
    USoundBase* S = nullptr;
    if (FPackageName::IsValidLongPackageName(Key) && FPackageName::DoesPackageExist(Key))
    {
        S = LoadObject<USoundBase>(nullptr, *(Key + TEXT(".") + FPackageName::GetShortName(Key)), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    SoundCache.Add(Key, S);
    return S;
}

void AWW3GameMode::PlayCue(const FString& Key, const FVector& Loc, float Volume)
{
    if (SoundBudget <= 0.f) return;
    if (USoundBase* S = ResolveSound(Key))
    {
        SoundBudget -= 1.f;
        UGameplayStatics::PlaySoundAtLocation(this, S, Loc, FMath::Clamp(Volume * 0.35f, 0.05f, 0.6f));
    }
}

void AWW3GameMode::RegisterEntity(AWW3Entity* E) { if (E) Entities.Add(E); }

AWW3Entity* AWW3GameMode::SpawnEntity(int32 TeamId, FName Key, bool bBuilding, const FVector& InLoc, bool bConstructed, float Yaw)
{
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return nullptr;
    const FWW3EntityDef* D = bBuilding ? F->Buildings.Find(Key) : F->Units.Find(Key);
    if (!D) return nullptr;

    FVector Loc = InLoc;
    FHitResult Hit;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3Ground), false);
    if (GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Loc.X, Loc.Y, 50000.f), FVector(Loc.X, Loc.Y, -50000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
    {
        Loc.Z = Hit.ImpactPoint.Z;
    }
    else Loc.Z = 0.f;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AWW3Entity* E = GetWorld()->SpawnActor<AWW3Entity>(AWW3Entity::StaticClass(), Loc, FRotator(0.f, Yaw, 0.f), P);
    if (!E) return nullptr;
    E->InitEntity(this, TeamId, *F, *D, bConstructed);
    RegisterEntity(E);
    return E;
}

void AWW3GameMode::Tick(float Dt)
{
    Super::Tick(Dt);
    MatchTime += Dt;
    SoundBudget = FMath::Min(4.f, SoundBudget + Dt * 4.f);
    Entities.RemoveAll([](const TObjectPtr<AWW3Entity>& E) { return !IsValid(E) || E->bDead; });
    CoverProps.RemoveAll([](const TObjectPtr<AWW3CoverPropActor>& P) { return !IsValid(P); });

    for (FWW3TeamState& T : Teams)
    {
        T.LeaderAbilityCooldown = FMath::Max(0.f, T.LeaderAbilityCooldown - Dt);
        T.GeneralPowerCooldown = FMath::Max(0.f, T.GeneralPowerCooldown - Dt);
    }

    if (UWorld* W = GetWorld())
    {
        if (UWW3MoraleSubsystem* Mor = W->GetSubsystem<UWW3MoraleSubsystem>()) Mor->TickLeaderBuffs(Dt);
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            FVector CamFocus = FVector::ZeroVector;
            if (APlayerController* PC = W->GetFirstPlayerController())
            {
                if (const AWW3PlayerController* WPC = Cast<AWW3PlayerController>(PC)) CamFocus = WPC->GetCameraFocusWorld();
            }
            MassSys->TickMassBattle(Dt, CamFocus);

            TArray<FWW3MassCombatEvent> MassEvents;
            MassSys->ConsumeCombatEvents(MassEvents);
            const int32 MaxFXPerFrame = FMath::Min(MassEvents.Num(), 18);
            for (int32 ei = 0; ei < MaxFXPerFrame; ++ei)
            {
                const FWW3MassCombatEvent& Ev = MassEvents[ei];
                if (Ev.Kind == FWW3MassCombatEvent::EKind::Tracer)
                {
                    SpawnProjectile(Ev.StartWorld, Ev.EndWorld, Ev.WeaponClass == 0 ? TEXT("rifle") : TEXT("auto"), false);
                }
                else if (Ev.Kind == FWW3MassCombatEvent::EKind::Explosion)
                {
                    SpawnProjectile(Ev.StartWorld, Ev.EndWorld, Ev.WeaponClass == 3 ? TEXT("arty") : TEXT("tank"), true);
                    SpawnImpactFX(Ev.EndWorld, 160.f * Ev.Scale, FLinearColor(1.0f, 0.62f, 0.18f), 0.55f);
                }
                else if (Ev.Kind == FWW3MassCombatEvent::EKind::ArtilleryCrater)
                {
                    SpawnImpactFX(Ev.StartWorld, 340.f, FLinearColor(1.0f, 0.48f, 0.12f), 0.85f);
                    SpawnSmokePuff(Ev.StartWorld + FVector(0.f, 0.f, 80.f), 260.f, 2.2f);
                    SpawnScorchMark(Ev.StartWorld, 340.f);
                    if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
                    {
                        Terr->RegisterCrater(Ev.StartWorld, 340.f);
                    }
                }
                else if (Ev.Kind == FWW3MassCombatEvent::EKind::UnitDestroyed)
                {
                    SpawnImpactFX(Ev.StartWorld, 200.f * Ev.Scale, FLinearColor(1.0f, 0.52f, 0.15f), 0.7f);
                    SpawnSmokePuff(Ev.StartWorld + FVector(0.f, 0.f, 50.f), 190.f * Ev.Scale, 1.8f);
                }
            }
        }
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            TickSoundtrackSceneAnalyzer(Dt);
            int32 Outcome = 0;
            if (WinnerTeam >= 0) Outcome = (WinnerTeam == 0) ? 1 : -1;
            const bool bRain = CurrentWeather.Key == TEXT("rain") || CurrentWeather.Key == TEXT("storm");
            Aud->TickAudio(Dt, bInMainMenu, Outcome, bRain);
        }
    }

    UnderAttackAlertCooldown = FMath::Max(0.f, UnderAttackAlertCooldown - Dt);
    for (int32 i = TacticalAlerts.Num() - 1; i >= 0; --i)
    {
        TacticalAlerts[i].TimeRemaining -= Dt;
        if (TacticalAlerts[i].TimeRemaining <= 0.f) TacticalAlerts.RemoveAt(i);
    }

    if (MatchMode == EWW3MatchMode::TestRange && bTestRangeStageFreeze)
    {
        return;
    }

    TickTacticalZones(Dt);
    TickTutorial(Dt);
    for (int32 i = TeamPings.Num() - 1; i >= 0; --i) { TeamPings[i].TimeRemaining -= Dt; if (TeamPings[i].TimeRemaining <= 0.f) TeamPings.RemoveAt(i); }
    for (int32 i = MapStrokes.Num() - 1; i >= 0; --i) { MapStrokes[i].TimeRemaining -= Dt; if (MapStrokes[i].TimeRemaining <= 0.f) MapStrokes.RemoveAt(i); }
    TickEconomy(Dt);
    TickAutoBuild(Dt);
    TickTerritoryAndFoW(Dt);
    TickInfluenceMap(Dt);

    PowerAccum += Dt;
    if (PowerAccum >= 0.5f) { PowerAccum = 0.f; RecomputePower(); }

    TickDayNight(Dt);
    TickWeather(Dt);

    for (int32 i = 0; i < Teams.Num(); ++i)
    {
        if (Teams[i].bAI && !Teams[i].bDefeated && WinnerTeam < 0)
        {
            if (MatchMode == EWW3MatchMode::TestRange)
            {
                // In Test Range, AI only acts when mode is Easy/Normal/Hard/Brutal (never in Passive or Defend Only!)
                if ((int32)TestRangeAIMode >= (int32)EWW3TestRangeAI::Easy)
                {
                    AIDifficulty = (int32)TestRangeAIMode - (int32)EWW3TestRangeAI::Easy;
                    TickAI(i, Dt);
                }
            }
            else
            {
                TickAI(i, Dt);
            }
        }
    }
}

void AWW3GameMode::TickTerritoryAndFoW(float Dt)
{
    UWorld* W = GetWorld();
    if (!W) return;

    TerritoryAccum += Dt;
    if (TerritoryAccum >= 0.35f)
    {
        const float Step = TerritoryAccum;
        TerritoryAccum = 0.f;

        if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
        {
            Terr->ClearDynamicSupplySources();
            TArray<TPair<int32, FVector>> InfPositions;
            for (AWW3Entity* E : Entities)
            {
                if (!E || !E->IsAlive()) continue;
                if (E->IsBuilding() && E->bConstructed)
                {
                    Terr->RegisterSupplySource(E->Team, E->GetActorLocation(), UWW3TerritorySubsystem::BuildingSupplyRadiusUU);
                }
                else if (E->Def.Cls == TEXT("harv"))
                {
                    Terr->RegisterSupplySource(E->Team, E->GetActorLocation(), UWW3TerritorySubsystem::SupplyTruckRadiusUU);
                }
                else if (E->Def.Category == EWW3Category::Infantry)
                {
                    InfPositions.Add(TPair<int32, FVector>(E->Team, E->GetActorLocation()));
                }
            }
            Terr->RecomputeSupplyNetwork(Teams.Num());
            Terr->TickCapturables(Step, InfPositions);

            // Sync visual flags/rings on capturable actors + announce site captures!
            const TArray<FWW3CapturableRecord>& Recs = Terr->GetCapturables();
            if (LastCapturableOwners.Num() != Recs.Num())
            {
                LastCapturableOwners.Init(-1, Recs.Num());
            }
            for (int32 ri = 0; ri < Recs.Num(); ++ri)
            {
                const FWW3CapturableRecord& R = Recs[ri];
                if (R.OwnerTeam != LastCapturableOwners[ri])
                {
                    const int32 PrevOwner = LastCapturableOwners[ri];
                    LastCapturableOwners[ri] = R.OwnerTeam;
                    if (R.OwnerTeam == 0)
                    {
                        PushTacticalAlert(TEXT("SECTOR SECURED"), R.DisplayName, R.Location, FLinearColor(0.24f, 0.94f, 0.44f, 1.f), 9.f);
                        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                        {
                            Aud->PlayUISFX(TEXT("capture"), 0.78f);
                            Aud->PlayFactionVO(PlayerFaction, TEXT("town_taken"), 0.88f);
                        }
                    }
                    else if (PrevOwner == 0)
                    {
                        PushTacticalAlert(TEXT("SECTOR LOST!"), R.DisplayName, R.Location, FLinearColor(0.98f, 0.24f, 0.18f, 1.f), 9.f);
                        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                        {
                            Aud->PlayUISFX(TEXT("alert"), 0.72f);
                            Aud->PlayFactionVO(PlayerFaction, TEXT("town_lost"), 0.88f);
                        }
                    }
                }
                if (AWW3CapturableActor* Act = Cast<AWW3CapturableActor>(R.SiteActor.Get()))
                {
                    const FWW3FactionDef* OwnFac = (R.OwnerTeam >= 0) ? GetTeamFaction(R.OwnerTeam) : nullptr;
                    Act->UpdateVisualOwner(R.OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f), R.CaptureProgress);
                }
            }
        }
    }

    FoWAccum += Dt;
    if (FoWAccum >= 0.25f)
    {
        FoWAccum = 0.f;
        if (UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>(); FoW && !FoW->bFogDisabled)
        {
            FoW->BeginVisionFrame();
            for (AWW3Entity* E : Entities)
            {
                if (E && E->IsAlive() && E->Team == 0)
                {
                    FoW->StampVision(E->GetActorLocation(), E->SightRadiusUU());
                }
            }
            if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
            {
                MassSys->StampFriendlyVisionToFoW(0);
            }
            FoW->FlushVisionToGPU(0.25f);
            // Hide unseen enemy mobile units under Fog of War
            for (AWW3Entity* E : Entities)
            {
                if (E && E->IsAlive() && E->Team != 0 && !E->IsBuilding())
                {
                    const bool bVis = FoW->IsLocationVisible(E->GetActorLocation());
                    E->SetActorHiddenInGame(!bVis);
                }
            }
        }
    }
}

void AWW3GameMode::TickInfluenceMap(float Dt)
{
    InfluenceAccum += Dt;
    if (InfluenceAccum < 0.8f) return;
    InfluenceAccum = 0.f;

    if (UWW3AISubsystem* AI = GetWorld() ? GetWorld()->GetSubsystem<UWW3AISubsystem>() : nullptr)
    {
        AI->ClearInfluence();
        AI->DecayHeat(0.90f);
        for (AWW3Entity* E : Entities)
        {
            if (!E || !E->IsAlive()) continue;
            const float Str = E->IsBuilding() ? 1.5f : (E->Def.Category == EWW3Category::Vehicle ? 2.5f : 1.0f);
            AI->StampUnitPower(E->Team, E->GetActorLocation(), Str, 2600.f);
        }
    }
}

void AWW3GameMode::TickEconomy(float Dt)
{
    EconAccum += Dt;
    if (EconAccum < 1.f) return;
    const float Step = EconAccum;
    EconAccum = 0.f;

    UWW3TerritorySubsystem* Terr = GetWorld() ? GetWorld()->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    for (FWW3TeamState& T : Teams)
    {
        if (T.bDefeated) continue;
        float Income = 0.f;
        int32 BonusPow = 0;
        if (Terr) Terr->ComputeCapturableEconomy(T.TeamId, Income, BonusPow);

        int32 NUnits = 0; float MoraleSum = 0.f;
        AWW3Entity* HQ = FindHQ(T.TeamId);
        if (HQ) Income += HQTricklePerSec;

        for (AWW3Entity* E : Entities)
        {
            if (!E || !E->IsAlive() || E->Team != T.TeamId) continue;
            if (!E->IsBuilding())
            {
                ++NUnits; MoraleSum += E->Morale;
                if (E->Def.Cls == TEXT("harv"))
                {
                    Income += SupplyTruckLoad / SupplyTripSec;
                    if (HQ && E->IsIdle())
                    {
                        const float Side = T.TeamId == 0 ? 1.f : -1.f;
                        const FVector Dump = HQ->GetActorLocation() + FVector(-2600.f * Side, 2600.f, 0.f);
                        E->JobPhase = 1 - E->JobPhase;
                        E->OrderMove(E->JobPhase ? Dump : HQ->GetActorLocation() + FVector(-900.f * Side, 700.f, 0.f));
                    }
                }
            }
            else if (E->bConstructed && E->Def.Key == TEXT("econ"))
            {
                Income += EconIncomePerSec;
            }
        }
        const FWW3FactionDef* F = GetTeamFaction(T.TeamId);
        // Force Commander passive income + Bloc Economy buildings + Emergency Fund penalty
        if (F && !T.bCommanderLost)
        {
            Income += F->Commander.PassiveIncomePerSec;
        }
        Income += T.BlocEconBuilt * 11.f;
        if (T.EmergencyFundPenaltyTimer > 0.f)
        {
            Income *= 0.50f;
        }
        T.LastIncomePerSec = Income;
        T.Funds += Income * Step;
        if (MatchMode == EWW3MatchMode::TestRange && T.Funds < 25000.f)
        {
            T.Funds = 50000.f; // Unlimited Test Range sandbox treasury for BOTH Blue and Red!
        }
        T.Morale = NUnits ? MoraleSum / NUnits : 100.f;
        T.BattlePoints = FMath::Min(999.f, T.BattlePoints + Step * 0.85f);
        if (F && HasBuilding(T.TeamId, TEXT("uplink")) && !T.HasLowPower())
        {
            T.SuperCharge = FMath::Min(F->Superweapon.ChargeSec, T.SuperCharge + Step * (bGodInstBuild && MatchMode == EWW3MatchMode::TestRange ? 15.f : 1.f));
        }
        // Cooldown decay for all ww3rts.pages.dev General's Powers & High-Stakes Orders
        const float CdMul = (T.ActivePosture == EWW3StrategicPosture::DeepStrike) ? 1.25f : 1.f;
        T.LeaderAbilityCooldown = FMath::Max(0.f, T.LeaderAbilityCooldown - Step * CdMul);
        T.GeneralPowerCooldown  = FMath::Max(0.f, T.GeneralPowerCooldown - Step * CdMul);
        T.AirborneCooldown      = FMath::Max(0.f, T.AirborneCooldown - Step * CdMul);
        T.RepairPowerCooldown   = FMath::Max(0.f, T.RepairPowerCooldown - Step * CdMul);
        T.BunkerBusterCooldown  = FMath::Max(0.f, T.BunkerBusterCooldown - Step * CdMul);
        T.NationPowerCooldown   = FMath::Max(0.f, T.NationPowerCooldown - Step * CdMul);
        T.BlocSignatureCooldown = FMath::Max(0.f, T.BlocSignatureCooldown - Step * CdMul);
        if (T.SurgeProdTimer > 0.f)
        {
            T.SurgeProdTimer = FMath::Max(0.f, T.SurgeProdTimer - Step);
            if (T.SurgeProdTimer <= 0.f) T.SurgeRetoolTimer = 20.f;
        }
        else if (T.SurgeRetoolTimer > 0.f)
        {
            T.SurgeRetoolTimer = FMath::Max(0.f, T.SurgeRetoolTimer - Step);
        }
        if (T.EmergencyFundPenaltyTimer > 0.f)
        {
            T.EmergencyFundPenaltyTimer = FMath::Max(0.f, T.EmergencyFundPenaltyTimer - Step);
        }
    }
}

void AWW3GameMode::RecomputePower()
{
    UWW3TerritorySubsystem* Terr = GetWorld() ? GetWorld()->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    for (FWW3TeamState& T : Teams)
    {
        T.PowerMade = 0;
        T.PowerUsed = 0;
        if (Terr)
        {
            float DummyFunds = 0.f; int32 CapPow = 0;
            Terr->ComputeCapturableEconomy(T.TeamId, DummyFunds, CapPow);
            T.PowerMade += CapPow;
        }
    }
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || !E->IsBuilding() || !E->bConstructed) continue;
        FWW3TeamState* T = GetTeam(E->Team);
        if (!T) continue;
        if (E->Def.Key == TEXT("hq")) T->PowerMade += PowerMakeHQ;
        else if (E->Def.Key == TEXT("gen")) T->PowerMade += PowerMakeGen;
        else if (E->Def.PowerDelta > 0) T->PowerMade += E->Def.PowerDelta;
        else if (E->Def.PowerDelta < 0) T->PowerUsed += -E->Def.PowerDelta;
        else if (const int32* U = PowerUse.Find(E->Def.Key)) T->PowerUsed += *U;
    }
}

FString AWW3GameMode::GetTimeOfDayString() const
{
    const int32 H = FMath::FloorToInt(TimeOfDayHours) % 24;
    const int32 M = FMath::FloorToInt((TimeOfDayHours - FMath::Floor(TimeOfDayHours)) * 60.f);
    return FString::Printf(TEXT("%02d:%02d"), H, M);
}

void AWW3GameMode::TickDayNight(float Dt)
{
    TimeOfDayHours = FMath::Fmod(TimeOfDayHours + (24.f * Dt) / DayCycleSec, 24.f);
    if (Sun)
    {
        const float DayFrac = FMath::Clamp((TimeOfDayHours - 6.f) / 12.f, 0.f, 1.f);
        const float Pitch = -FMath::Lerp(18.f, 62.f, FMath::Sin(DayFrac * PI));
        const float Yaw = FMath::Lerp(-65.f, 65.f, DayFrac);
        Sun->SetActorRotation(FRotator(Pitch, Yaw, 0.f));
    }
}

void AWW3GameMode::TickWeather(float Dt)
{
    WeatherAccum += Dt;
    if (WeatherAccum < WeatherCycleSec) return;
    WeatherAccum = 0.f;
    if (WeatherKinds.Num() <= 1 || FMath::FRand() > WeatherChangeChance) return;
    TArray<FName> Keys; WeatherKinds.GetKeys(Keys);
    CurrentWeather = WeatherKinds[Keys[FMath::RandRange(0, Keys.Num() - 1)]];
}

float AWW3GameMode::DamageMultiplier(FName Weapon, FName ArmorClass) const
{
    if (const float* V = DamageMatrix.Find(Weapon.ToString() + TEXT("|") + ArmorClass.ToString())) return *V;
    return 1.f;
}

bool AWW3GameMode::HasBuilding(int32 TeamId, FName Key, bool bRequireComplete) const
{
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && E->IsBuilding() && E->Def.Key == Key && (!bRequireComplete || E->bConstructed)) return true;
    }
    return false;
}

AWW3Entity* AWW3GameMode::FindHQ(int32 TeamId) const
{
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && E->IsBuilding() && E->Def.Key == TEXT("hq")) return E;
    }
    return nullptr;
}

AWW3Entity* AWW3GameMode::FindLeader(int32 TeamId) const
{
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && !E->IsBuilding() && E->Def.bLeader) return E;
    }
    return nullptr;
}

int32 AWW3GameMode::CountUnits(int32 TeamId, FName Key) const
{
    int32 N = 0;
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && !E->IsBuilding() && (Key.IsNone() || E->Def.Key == Key)) ++N;
    }
    return N;
}

bool AWW3GameMode::CanBuild(int32 TeamId, FName Key, FString* OutReason) const
{
    const FWW3TeamState* T = GetTeamConst(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F) { if (OutReason) *OutReason = TEXT("No team"); return false; }
    const FWW3EntityDef* D = F->Buildings.Find(Key);
    if (!D) { if (OutReason) *OutReason = TEXT("Unavailable for faction"); return false; }
    if (!D->Requires.IsNone() && !HasBuilding(TeamId, D->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("Requires %s"), *D->Requires.ToString()); return false; }
    const float Cost = D->CostFunds * F->CostMod;
    if (T->Funds < Cost) { if (OutReason) *OutReason = FString::Printf(TEXT("Need $%.0f"), Cost); return false; }
    return true;
}

bool AWW3GameMode::IsPlacementClear(const FVector& Loc, float R) const
{
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || !E->IsBuilding()) continue;
        if (FVector::Dist2D(E->GetActorLocation(), Loc) < E->GetSelectRadius() + R + 120.f) return false;
    }
    return true;
}

AWW3Entity* AWW3GameMode::TryPlaceBuilding(int32 TeamId, FName Key, const FVector& Loc, AWW3Entity* Dozer)
{
    if (!CanBuild(TeamId, Key)) return nullptr;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3EntityDef& D = F->Buildings[Key];
    const float R = FMath::Clamp(D.Footprint * UUPerSimPx, 400.f, 1400.f) * 0.6f;
    if (!IsPlacementClear(Loc, R)) return nullptr;
    Teams[TeamId].Funds -= D.CostFunds * F->CostMod;
    AWW3Entity* Site = SpawnEntity(TeamId, Key, true, Loc, false, TeamId == 0 ? 0.f : 180.f);
    if (Site && Dozer && Dozer->IsAlive()) Dozer->OrderBuild(Site);
    return Site;
}

bool AWW3GameMode::TryQueueUnit(AWW3Entity* Building, FName UnitKey, FString* OutReason)
{
    if (!Building || !Building->IsAlive() || !Building->IsBuilding() || !Building->bConstructed) return false;
    const int32 TeamId = Building->Team;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    FWW3TeamState* T = GetTeam(TeamId);
    if (!F || !T) return false;
    const FWW3EntityDef* U = F->Units.Find(UnitKey);
    if (!U) { if (OutReason) *OutReason = TEXT("Unit unavailable"); return false; }
    if (CountUnits(TeamId) >= MaxUnitsPerTeam) { if (OutReason) *OutReason = TEXT("Unit limit reached"); return false; }
    if (!U->Requires.IsNone() && !HasBuilding(TeamId, U->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("Requires %s"), *U->Requires.ToString()); return false; }
    const float Cost = U->CostFunds * F->CostMod;
    if (T->Funds < Cost) { if (OutReason) *OutReason = FString::Printf(TEXT("Need $%.0f"), Cost); return false; }
    T->Funds -= Cost;
    FWW3ProductionItem Item;
    Item.UnitKey = UnitKey;
    Item.Total = FMath::Max(1.5f, U->BuildTimeSec);
    Item.Remaining = Item.Total;
    Building->Queue.Add(Item);
    return true;
}

void AWW3GameMode::OnProductionComplete(AWW3Entity* Building, FName UnitKey)
{
    if (!Building || !Building->IsAlive()) return;
    const float Side = Building->Team == 0 ? 1.f : -1.f;
    const FVector SpawnLoc = Building->GetActorLocation() + FVector(Side * (Building->GetSelectRadius() + 280.f), FMath::FRandRange(-200.f, 200.f), 0.f);
    AWW3Entity* U = SpawnEntity(Building->Team, UnitKey, false, SpawnLoc, true, Building->Team == 0 ? 0.f : 180.f);
    if (U && Building->bHasRally) U->OrderMove(Building->RallyPoint, true);
    if (U && Building->Team == 0)
    {
        PushTacticalAlert(TEXT("UNIT DEPLOYED"), U->Def.Name, U->GetActorLocation(), FLinearColor(0.32f, 0.82f, 0.98f, 1.f), 6.f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayFactionVO(U->FactionKey, TEXT("ready"), 0.82f);
        }
    }
}

bool AWW3GameMode::TryResearchUpgrade(int32 TeamId, int32 UpgradeIdx, FString* OutReason)
{
    FWW3TeamState* T = GetTeam(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F || !F->Upgrades.IsValidIndex(UpgradeIdx)) return false;
    const FWW3UpgradeDef& Upg = F->Upgrades[UpgradeIdx];
    if (T->HasUpgrade(Upg.Key)) { if (OutReason) *OutReason = TEXT("Already researched"); return false; }
    if (T->Funds < Upg.CostFunds) { if (OutReason) *OutReason = FString::Printf(TEXT("Need $%d"), Upg.CostFunds); return false; }

    T->Funds -= Upg.CostFunds;
    T->ResearchedUpgrades.Add(Upg.Key);
    // Per-team upgrade modifiers (never mutates shared FWW3FactionDef across matches or mirror matchups!)
    T->UpgradeDamageMult *= 1.10f;
    T->UpgradeHPMult *= 1.08f;
    if (TeamId == 0)
    {
        PushTacticalAlert(TEXT("DOCTRINE UPGRADED"), Upg.Name, FindHQ(0) ? FindHQ(0)->GetActorLocation() : FVector::ZeroVector, FLinearColor(0.55f, 0.78f, 1.f, 1.f), 7.f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayUISFX(TEXT("capture"), 0.65f);
        }
    }
    if (OutReason) *OutReason = FString::Printf(TEXT("Researched %s (+10%% Firepower, +8%% Armor)!"), *Upg.Name);
    return true;
}

bool AWW3GameMode::TryActivateLeaderAbility(int32 TeamId, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F) return false;
    if (T->bCommanderLost)
    {
        if (OutMsg) *OutMsg = FString::Printf(TEXT("%s WAS KILLED IN ACTION — LAST STAND LOST PERMANENTLY!"), *F->Commander.Name.ToUpper());
        return false;
    }
    if (T->LeaderAbilityCooldown > 0.f)
    {
        if (OutMsg) *OutMsg = FString::Printf(TEXT("%s ready in %.0fs"), *F->Commander.LastStandName, T->LeaderAbilityCooldown);
        return false;
    }
    AWW3Entity* Anchor = FindLeader(TeamId);
    if (!Anchor) Anchor = FindHQ(TeamId);
    if (!Anchor) return false;

    if (UWW3MoraleSubsystem* Mor = GetWorld() ? GetWorld()->GetSubsystem<UWW3MoraleSubsystem>() : nullptr)
    {
        const TArray<FWW3LeaderAbilityDef> Abs = Mor->GetLeaderAbilitiesForFaction(T->Faction);
        const FWW3LeaderAbilityDef A = Abs.Num() > 0 ? Abs[0] : FWW3LeaderAbilityDef();
        Mor->TriggerLeaderBuff(TeamId, Anchor->GetActorLocation(), A.RadiusUU * 1.35f, FMath::Max(20.f, A.DurationSec), FMath::Max(0.22f, A.DamageBonus), true);
        T->LeaderAbilityCooldown = A.CooldownSec;
        SpawnImpactFX(Anchor->GetActorLocation() + FVector(0, 0, 140.f), 580.f, FLinearColor(1.f, 0.85f, 0.22f), 1.5f);
        // Also reinforce with 2 rapid airborne/guard infantry squads around the commander!
        for (int32 k = 0; k < 2; ++k)
        {
            const FVector Drop = Anchor->GetActorLocation() + FVector(FMath::FRandRange(-420.f, 420.f), FMath::FRandRange(-420.f, 420.f), 0.f);
            SpawnEntity(TeamId, TEXT("inf"), false, Drop, true, TeamId == 0 ? 0.f : 180.f);
        }
        PushTacticalAlert(TEXT("LAST STAND ACTIVATED"), FString::Printf(TEXT("%s: %s"), *F->Commander.Name, *F->Commander.LastStandName), Anchor->GetActorLocation(), FLinearColor(1.f, 0.82f, 0.24f, 1.f), 9.f);
        if (UWW3AudioSubsystem* Aud = GetWorld()->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayFactionVO(T->Faction, TEXT("hab"), 0.92f);
            Aud->PlayUISFX(TEXT("capture"), 0.70f);
            if (TeamId == 0) Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorVictoryMoment);
        }
        if (OutMsg) *OutMsg = FString::Printf(TEXT("LAST STAND: %s (%s)! +22%% DMG, Fearless & Reinforcements!"), *F->Commander.LastStandName, *F->Commander.Name);
        return true;
    }
    return false;
}

bool AWW3GameMode::TryUseGeneralPower(int32 TeamId, const FVector& Target, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T || T->GeneralPowerCooldown > 0.f) return false;
    T->GeneralPowerCooldown = 70.f;

    // Off-map saturation rocket/artillery barrage (8 arcing rockets + craters!)
    const FVector LaunchOrigin = Target + FVector((TeamId == 0 ? -7500.f : 7500.f), 0.f, 2600.f);
    int32 Hits = 0;
    for (int32 i = 0; i < 8; ++i)
    {
        const FVector Impact = Target + FVector(FMath::FRandRange(-950.f, 950.f), FMath::FRandRange(-950.f, 950.f), 0.f);
        SpawnProjectile(LaunchOrigin, Impact, TEXT("arty"), true);
        SpawnImpactFX(Impact + FVector(0, 0, 80.f), 580.f, FLinearColor(1.f, 0.45f, 0.08f), 1.1f);
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && AreEnemies(TeamId, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), Impact) < FMath::Square(680.f))
            {
                E->ApplyHit(210.f, nullptr, TEXT("arty"));
                ++Hits;
            }
        }
    }
    RecordSoundtrackStrike(Target);
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayExplosionSFX(Target, true, 0.95f);
        Aud->PlayFactionVO(T->Faction, TEXT("msl"), 0.85f);
        Aud->ReportCombatEvent(0.35f);
        Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorStrike);
    }
    SpawnScorchMark(FVector(Target.X, Target.Y, 5.2f), 780.f);
    TriggerCameraShake(Target, 0.85f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("GENERAL POWER: Off-Map Saturation Barrage (%d hits)!"), Hits);
    return true;
}

bool AWW3GameMode::CanFireSuperweapon(int32 TeamId) const
{
    const FWW3TeamState* T = GetTeamConst(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    return T && F && HasBuilding(TeamId, TEXT("uplink")) && T->SuperCharge >= F->Superweapon.ChargeSec;
}

float AWW3GameMode::SuperweaponChargeRatio(int32 TeamId) const
{
    const FWW3TeamState* T = GetTeamConst(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F || F->Superweapon.ChargeSec <= 0.f) return 0.f;
    return FMath::Clamp(T->SuperCharge / F->Superweapon.ChargeSec, 0.f, 1.f);
}

bool AWW3GameMode::FireSuperweapon(int32 TeamId, const FVector& Target)
{
    if (!CanFireSuperweapon(TeamId)) return false;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3SuperweaponDef& SW = F->Superweapon;
    Teams[TeamId].SuperCharge = 0.f;

    const FVector Origin = Target + FVector((TeamId == 0 ? -9000.f : 9000.f), 0.f, 4500.f);
    int32 Hits = 0;
    for (int32 i = 0; i < SW.SalvoCount; ++i)
    {
        const FVector Impact = Target + FVector(FMath::FRandRange(-SW.Spread * UUPerSimPx, SW.Spread * UUPerSimPx),
                                                FMath::FRandRange(-SW.Spread * UUPerSimPx, SW.Spread * UUPerSimPx), 0.f);
        SpawnProjectile(Origin, Impact, TEXT("arty"), true, i == 0 && bRideMissileArmed);
        SpawnImpactFX(Impact + FVector(0, 0, 100.f), SW.Radius * UUPerSimPx * 1.4f, FLinearColor(1.f, 0.35f, 0.05f), 1.6f);
        const float R2 = FMath::Square(SW.Radius * UUPerSimPx);
        TArray<AWW3Entity*> Victims;
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && AreEnemies(TeamId, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), Impact) <= R2) Victims.Add(E);
        }
        for (AWW3Entity* E : Victims) { E->ApplyHit(SW.Damage, nullptr, TEXT("arty")); ++Hits; }
    }
    RecordSoundtrackStrike(Target);
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayExplosionSFX(Target, true, 1.f);
        Aud->PlayFactionVO(F->Key, TEXT("msl"), 0.95f);
        Aud->PlayUISFX(TEXT("alert"), 0.85f);
        Aud->ReportCombatEvent(0.50f);
        Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorStrike);
    }
    SpawnScorchMark(FVector(Target.X, Target.Y, 5.2f), 1150.f);
    TriggerCameraShake(Target, 1.35f);
    PushTacticalAlert(TEXT("SUPERWEAPON DETONATION"), SW.Name, Target, FLinearColor(1.f, 0.25f, 0.14f, 1.f), 10.f);
    return true;
}

UMaterialInterface* AWW3GameMode::GetTacticalRingMaterial()
{
    if (!TacticalRingMaterial)
    {
        TacticalRingMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_TacticalRing.M_WW3_CoH3_TacticalRing"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return TacticalRingMaterial ? TacticalRingMaterial.Get() : BaseMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetFXMaterial()
{
    if (!FXMaterial)
    {
        FXMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_FX.M_WW3_CoH3_FX"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return FXMaterial ? FXMaterial.Get() : BaseMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetTracerMaterial()
{
    if (!TracerMaterial)
    {
        TracerMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Tracer.M_WW3_CoH3_Tracer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return TracerMaterial ? TracerMaterial.Get() : GetFXMaterial();
}

UMaterialInterface* AWW3GameMode::GetScorchMaterial()
{
    if (!ScorchMaterial)
    {
        ScorchMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Scorch.M_WW3_CoH3_Scorch"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return ScorchMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetBlueprintMaterial()
{
    if (!BlueprintMaterial)
    {
        BlueprintMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Blueprint.M_WW3_CoH3_Blueprint"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return BlueprintMaterial ? BlueprintMaterial.Get() : BaseMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetMilContainerMaterial()
{
    if (!MilContainerMaterial)
    {
        MilContainerMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_MilContainer.M_WW3_CoH3_MilContainer"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return MilContainerMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetConcreteMaterial()
{
    if (!ConcreteMaterial)
    {
        ConcreteMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Concrete.M_WW3_CoH3_Concrete"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return ConcreteMaterial ? ConcreteMaterial.Get() : BaseMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetWreckMaterial()
{
    if (!WreckMaterial)
    {
        WreckMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Wreck.M_WW3_CoH3_Wreck"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return WreckMaterial ? WreckMaterial.Get() : GetMilContainerMaterial();
}

UTexture2D* AWW3GameMode::ResolveTexture(const FString& Key)
{
    if (Key.IsEmpty() || MissingAssets.Contains(Key)) return nullptr;
    if (TObjectPtr<UTexture2D>* Found = TextureCache.Find(Key))
    {
        if (IsValid(Found->Get())) return Found->Get();
        TextureCache.Remove(Key);
    }
    UTexture2D* Tex = nullptr;
    if (FPackageName::IsValidLongPackageName(Key) && FPackageName::DoesPackageExist(Key))
    {
        Tex = LoadObject<UTexture2D>(nullptr, *(Key + TEXT(".") + FPackageName::GetShortName(Key)), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    if (Tex) TextureCache.Add(Key, Tex);
    else MissingAssets.Add(Key);
    return Tex;
}

void AWW3GameMode::SpawnImpactFX(const FVector& Loc, float SizeUU, const FLinearColor& Color, float Life)
{
    if (!SphereMesh) return;
    int32 Count = 0;
    for (TActorIterator<AWW3FXActor> It(GetWorld()); It; ++It) { if (++Count > 110) return; }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = GetWorld()->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), GetTacticalRingMaterial(), Color, SizeUU, Life, false, false);
    }
}

void AWW3GameMode::SpawnSmokePuff(const FVector& Loc, float SizeUU, float Life)
{
    if (!SphereMesh) return;
    int32 Count = 0;
    for (TActorIterator<AWW3FXActor> It(GetWorld()); It; ++It) { if (++Count > 90) return; }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = GetWorld()->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), nullptr, FLinearColor(0.14f, 0.13f, 0.12f, 0.65f), SizeUU, Life, true, false);
    }
}

void AWW3GameMode::SpawnDustPuff(const FVector& Loc, float SizeUU, float Life)
{
    if (!SphereMesh) return;
    int32 Count = 0;
    for (TActorIterator<AWW3FXActor> It(GetWorld()); It; ++It) { if (++Count > 85) return; }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = GetWorld()->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), nullptr, FLinearColor(0.56f, 0.49f, 0.37f, 0.40f), SizeUU, Life, true, true);
    }
}

void AWW3GameMode::SpawnScorchMark(const FVector& Loc, float SizeUU)
{
    UWorld* W = GetWorld();
    UMaterialInterface* Mat = GetScorchMaterial();
    if (!W || !PlaneMesh || !Mat) return;
    if (ScorchActors.Num() >= 48)
    {
        if (IsValid(ScorchActors[0])) ScorchActors[0]->Destroy();
        ScorchActors.RemoveAt(0);
    }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    FHitResult ScorchHit;
    float ScorchZ = Loc.Z + 5.2f;
    if (W->LineTraceSingleByObjectType(ScorchHit, FVector(Loc.X, Loc.Y, 5000.f), FVector(Loc.X, Loc.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(WW3Scorch), false)))
    {
        ScorchZ = ScorchHit.ImpactPoint.Z + 5.2f;
    }
    if (AStaticMeshActor* Act = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FVector(Loc.X, Loc.Y, ScorchZ), FRotator(0.f, FMath::FRandRange(0.f, 360.f), 0.f), P))
    {
        UStaticMeshComponent* SMC = Act->GetStaticMeshComponent();
        SMC->SetMobility(EComponentMobility::Movable);
        SMC->SetStaticMesh(PlaneMesh);
        SMC->SetMaterial(0, Mat);
        SMC->SetCastShadow(false);
        SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        const float Sc = FMath::Clamp(SizeUU / 100.f, 2.2f, 12.f);
        Act->SetActorScale3D(FVector(Sc, Sc, 1.f));
        ScorchActors.Add(Act);
    }
}

void AWW3GameMode::TriggerCameraShake(const FVector& WorldLoc, float Intensity)
{
    if (UWorld* W = GetWorld())
    {
        if (AWW3PlayerController* PC = Cast<AWW3PlayerController>(W->GetFirstPlayerController()))
        {
            const float Dist = FVector::Dist2D(WorldLoc, PC->GetCameraFocusWorld());
            const float Falloff = FMath::Clamp(1.f - Dist / 9000.f, 0.f, 1.f);
            if (Falloff > 0.05f)
            {
                PC->AddCameraShake(Intensity * Falloff);
            }
        }
    }
}

AWW3ProjectileActor* AWW3GameMode::SpawnBallisticProjectile(
    const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash,
    TFunction<void(AWW3ProjectileActor*, const FVector&, const FVector&, bool)> OnImpactFn)
{
    UWorld* W = GetWorld();
    if (!W) return nullptr;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3ProjectileActor* Proj = W->SpawnActor<AWW3ProjectileActor>(AWW3ProjectileActor::StaticClass(), Start, FRotator::ZeroRotator, P))
    {
        float MuzzleSpd = 9000.f, DragC = 0.00001f, GravS = 1.f;
        bool bHighArc = false;
        UWW3PhysicsSubsystem::GetWeaponBallisticProfile(WeaponType, bHeavySplash, MuzzleSpd, DragC, GravS, bHighArc);

        FVector LaunchVel = (End - Start).GetSafeNormal() * MuzzleSpd;
        float EstSec = 0.25f;
        if (UWW3PhysicsSubsystem* Phys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            Phys->SolveBallisticVelocity(Start, End, MuzzleSpd, bHighArc, LaunchVel, EstSec);
        }

        const FLinearColor Col = bHighArc ? FLinearColor(1.f, 0.48f, 0.12f) : (bHeavySplash ? FLinearColor(1.f, 0.78f, 0.28f) : FLinearColor(1.f, 0.92f, 0.56f));
        TWeakObjectPtr<AWW3ProjectileActor> WeakProj(Proj);
        FWW3OnProjectileImpact Del;
        if (OnImpactFn)
        {
            Del.BindLambda([WeakProj, OnImpactFn](const FVector& HitPos, const FVector& HitDir, bool bHitTerr)
            {
                OnImpactFn(WeakProj.Get(), HitPos, HitDir, bHitTerr);
            });
        }
        Proj->LaunchBallistic(Start, End, LaunchVel, EstSec, DragC, GravS, SphereMesh, GetTracerMaterial(), Col, bHeavySplash ? 58.f : 26.f, bHeavySplash, Del);
        return Proj;
    }
    return nullptr;
}

void AWW3GameMode::SpawnPhysicsWreckAndDebris(UStaticMesh* SourceMesh, const FVector& Loc, const FRotator& Rot, const FVector& MeshScale, float VisualRadiusUU, bool bIsBuilding)
{
    UWorld* W = GetWorld();
    if (!W) return;
    int32 ActiveDebris = 0;
    for (TActorIterator<AWW3DebrisActor> It(W); It; ++It) { if (++ActiveDebris > 28) return; }

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    UMaterialInterface* WreckM = GetWreckMaterial();

    // 1. Charred smoking Chaos rigid-body hull hulk (jolted upward & twisted by internal ammo-rack detonation!)
    if (!bIsBuilding && SourceMesh)
    {
        if (AWW3DebrisActor* Hulk = W->SpawnActor<AWW3DebrisActor>(AWW3DebrisActor::StaticClass(), Loc + FVector(0.f, 0.f, 22.f), Rot, P))
        {
            const FVector HulkVel(FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(-90.f, 90.f), FMath::FRandRange(120.f, 220.f));
            const FVector HulkAng(FMath::FRandRange(-35.f, 35.f), FMath::FRandRange(-35.f, 35.f), FMath::FRandRange(-50.f, 50.f));
            Hulk->InitDebris(SourceMesh, WreckM, MeshScale, HulkVel, HulkAng, 2800.f, 24.f, true);
        }
    }

    // 2. 3-5 explosive flying armor / concrete debris chunks simulated via UE5 Chaos physics!
    const int32 NumChunks = bIsBuilding ? 5 : 3;
    for (int32 i = 0; i < NumChunks; ++i)
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float HorizSpd = FMath::FRandRange(320.f, 820.f);
        const FVector Vel(FMath::Cos(Ang) * HorizSpd, FMath::Sin(Ang) * HorizSpd, FMath::FRandRange(420.f, 920.f));
        const FVector AngVel(FMath::FRandRange(-280.f, 280.f), FMath::FRandRange(-280.f, 280.f), FMath::FRandRange(-280.f, 280.f));
        const FVector SpawnP = Loc + FVector(FMath::Cos(Ang) * VisualRadiusUU * 0.35f, FMath::Sin(Ang) * VisualRadiusUU * 0.35f, 65.f);
        if (AWW3DebrisActor* Chunk = W->SpawnActor<AWW3DebrisActor>(AWW3DebrisActor::StaticClass(), SpawnP, FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), 0.f), P))
        {
            const FVector Sc(FMath::FRandRange(0.45f, 1.15f), FMath::FRandRange(0.35f, 0.95f), FMath::FRandRange(0.22f, 0.55f));
            Chunk->InitDebris(CubeMesh, WreckM, Sc, Vel, AngVel, 180.f, 14.f, false);
        }
    }
}

void AWW3GameMode::ApplyExplosionShockwaveToNearby(const FVector& Center, float RadiusUU, float YieldKg)
{
    const float R2 = RadiusUU * RadiusUU;
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && !E->IsBuilding() && FVector::DistSquared2D(E->GetActorLocation(), Center) <= R2)
        {
            E->ApplyBlastImpulse(Center, RadiusUU, YieldKg);
        }
    }
}

AWW3ProjectileActor* AWW3GameMode::SpawnProjectile(const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash, bool bTrackForRideCam)
{
    UWorld* W = GetWorld();
    if (!W) return nullptr;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3ProjectileActor* Proj = W->SpawnActor<AWW3ProjectileActor>(AWW3ProjectileActor::StaticClass(), Start, FRotator::ZeroRotator, P))
    {
        const bool bArc = (WeaponType == TEXT("arty") || WeaponType == TEXT("rocket") || WeaponType == TEXT("mortar"));
        const float Dist = FVector::Dist2D(Start, End);
        const float FlightSec = bTrackForRideCam ? 3.8f : (bArc ? FMath::Clamp(Dist / 4200.f, 0.35f, 1.35f) : FMath::Clamp(Dist / 10500.f, 0.065f, 0.32f));
        const float ArcH = bTrackForRideCam ? 3200.f : (bArc ? FMath::Clamp(Dist * 0.28f, 450.f, 2200.f) : 35.f);
        const FLinearColor Col = bArc ? FLinearColor(1.f, 0.48f, 0.12f) : (bHeavySplash ? FLinearColor(1.f, 0.78f, 0.28f) : FLinearColor(1.f, 0.92f, 0.56f));
        Proj->Launch(Start, End, FlightSec, ArcH, SphereMesh, GetTracerMaterial(), Col, bHeavySplash ? 62.f : 26.f, bHeavySplash);
        if (bTrackForRideCam)
        {
            ActiveRideMissile = Proj;
        }
        return Proj;
    }
    return nullptr;
}

void AWW3GameMode::OnEntityDied(AWW3Entity* E, AWW3Entity* Killer)
{
    if (!E) return;
    if (Teams.IsValidIndex(E->Team))
    {
        Teams[E->Team].Losses++;
        // Permanent Force Commander death check (ww3rts.pages.dev rule!)
        if (E->Def.bLeader && !Teams[E->Team].bCommanderLost)
        {
            Teams[E->Team].bCommanderLost = true;
            const FWW3FactionDef* FD = GetTeamFaction(E->Team);
            const FString Cmdr = FD ? FD->Commander.Name : TEXT("Force Commander");
            PushTacticalAlert(TEXT("FORCE COMMANDER KILLED!"), FString::Printf(TEXT("%s lost permanently!"), *Cmdr), E->GetActorLocation(), FLinearColor(1.f, 0.16f, 0.12f, 1.f), 14.f);
        }
    }
    if (Killer && Teams.IsValidIndex(Killer->Team))
    {
        Teams[Killer->Team].Kills++;
        AwardGeneralXP(Killer->Team, E->IsBuilding() ? 450 : FMath::Max(120, E->Def.CostFunds / 3), E->IsBuilding() ? 18.f : 6.f);
        RecordKillForHighlight(E->GetActorLocation());
        if (Killer->Team == 0 && Teams[0].Kills >= 10) UnlockMedal(TEXT("vet_commander"));
    }

    for (AWW3Entity* O : Entities)
    {
        if (O && O != E && O->IsAlive() && O->Team == E->Team && FVector::DistSquared2D(O->GetActorLocation(), E->GetActorLocation()) < FMath::Square(1600.f))
        {
            O->AddMoraleShock(E->IsBuilding() ? 18.f : 10.f);
        }
    }
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        if (E->Team == 0)
        {
            Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::UnitLost);
        }
        else if (Killer && Killer->Team == 0)
        {
            Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::EnemyDestroyed);
        }
    }
    CheckVictory();
}

void AWW3GameMode::CheckVictory()
{
    if (WinnerTeam >= 0 || MatchMode == EWW3MatchMode::TestRange) return;
    TArray<int32> Alive;
    for (FWW3TeamState& T : Teams)
    {
        bool bAny = false;
        for (AWW3Entity* E : Entities) { if (E && E->IsAlive() && E->Team == T.TeamId && E->IsBuilding()) { bAny = true; break; } }
        T.bDefeated = !bAny;
        if (bAny) Alive.Add(T.TeamId);
    }
    if (Alive.Num() == 1)
    {
        WinnerTeam = Alive[0];
        PlayerProfile.MatchesPlayed++;
        if (WinnerTeam == 0)
        {
            PlayerProfile.MatchesWon++;
            UnlockMedal(FName(*FString::Printf(TEXT("win_%s"), *PlayerFaction.ToString())));
            if (AIDifficulty >= 2) UnlockMedal(TEXT("outnumbered"));
            if (const FWW3MapDef* CM = GetCurrentMap(); CM && CM->Theme == TEXT("mountain")) UnlockMedal(TEXT("hold_mountain"));
        }
        SavePlayerProfile();
    }
}

FVector AWW3GameMode::FindBuildSpot(int32 TeamId, float R) const
{
    AWW3Entity* HQ = FindHQ(TeamId);
    const FVector C = HQ ? HQ->GetActorLocation() : FVector((TeamId == 0 ? -1.f : 1.f) * BaseSeparation * 0.5f, 0.f, 0.f);
    const float Toward = TeamId == 0 ? 0.f : 180.f;
    for (int32 Ring = 0; Ring < 6; ++Ring)
    {
        const float Dist = 2400.f + Ring * 900.f;
        for (int32 Try = 0; Try < 12; ++Try)
        {
            const float Ang = FMath::DegreesToRadians(Toward + FMath::FRandRange(-150.f, 150.f));
            const FVector P = C + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Dist;
            if (IsPlacementClear(P, R)) return P;
        }
    }
    return FVector::ZeroVector;
}

void AWW3GameMode::TickAI(int32 TeamId, float Dt)
{
    const float DiffSpeed = (AIDifficulty == 0) ? 1.55f : (AIDifficulty == 2 ? 0.72f : 1.0f);
    FWW3TeamState& T = Teams[TeamId];
    T.AIThink -= Dt;
    if (T.AIThink > 0.f) return;
    T.AIThink = AIThinkSec * DiffSpeed;

    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return;
    UWorld* W = GetWorld();
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    UWW3AISubsystem* AISub = W ? W->GetSubsystem<UWW3AISubsystem>() : nullptr;

    AWW3Entity* HQ = FindHQ(TeamId);
    AWW3Entity* Dozer = nullptr;
    bool bConstructing = false;
    TArray<AWW3Entity*> Producers;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || E->Team != TeamId) continue;
        if (E->IsBuilding()) { if (!E->bConstructed) bConstructing = true; else if (E->Def.Produces.Num() > 0) Producers.Add(E); }
        else if (E->Def.Cls == TEXT("dozer") && !Dozer) Dozer = E;
    }

    // 0) AI Supply Logistics: dispatch idle Dozer to repair craters on supply lines; pull empty units back to supply!
    if (Dozer && Dozer->IsIdle() && Terr)
    {
        if (const FWW3Crater* Cr = Terr->FindNearestCraterOnRoad(Dozer->GetActorLocation()))
        {
            Dozer->OrderMove(Cr->Location);
        }
    }

    // 1) Base construction (fair economy — zero money cheats)
    if (!bConstructing)
    {
        FName Want = NAME_None;
        if (T.HasLowPower() || T.PowerBalance() < 6) Want = TEXT("gen");
        else
        {
            static const TSet<FName> Skip = { TEXT("hq"), TEXT("shipyard"), TEXT("coast"), TEXT("garrison"), TEXT("depot") };
            while (F->AIBuildOrder.IsValidIndex(T.AIBuildIndex))
            {
                const FName K = F->AIBuildOrder[T.AIBuildIndex];
                if (Skip.Contains(K) || !F->Buildings.Contains(K) || HasBuilding(TeamId, K, false)) { ++T.AIBuildIndex; continue; }
                Want = K; break;
            }
        }
        if (!Want.IsNone() && F->Buildings.Contains(Want))
        {
            const FWW3EntityDef& D = F->Buildings[Want];
            if (CanBuild(TeamId, Want) && T.Funds >= D.CostFunds * F->CostMod + (Want == TEXT("gen") ? 0.f : 250.f))
            {
                const float R = FMath::Clamp(D.Footprint * UUPerSimPx, 400.f, 1400.f) * 0.6f;
                const FVector Spot = FindBuildSpot(TeamId, R);
                if (!Spot.IsZero() && TryPlaceBuilding(TeamId, Want, Spot, Dozer) && Want != TEXT("gen")) ++T.AIBuildIndex;
            }
        }
    }

    // 2) Production
    for (AWW3Entity* B : Producers)
    {
        if (B->Queue.Num() > 0) continue;
        if (B->Def.Key == TEXT("hq"))
        {
            if (CountUnits(TeamId, TEXT("harv")) < 2) TryQueueUnit(B, TEXT("harv"));
            else if (!Dozer) TryQueueUnit(B, TEXT("dozer"));
            continue;
        }
        TArray<FName> Options;
        for (const FName& K : AIWavePriority) { if (B->Def.Produces.Contains(K)) Options.Add(K); }
        for (const FName& K : B->Def.Produces)
        {
            const FWW3EntityDef* U = F->Units.Find(K);
            if (U && !U->bNoAttack && !U->bLeader && U->Weapon.Damage > 0.f) Options.AddUnique(K);
        }
        if (Options.Num() == 0) continue;
        const FName Pick = Options[FMath::RandRange(0, FMath::Min(Options.Num() - 1, 3))];
        const FWW3EntityDef* U = F->Units.Find(Pick);
        if (U && T.Funds >= U->CostFunds * F->CostMod + 250.f) TryQueueUnit(B, Pick);
    }

    // 3) Tactical unit management: capture neutral sites, resupply empty units, defend base, Tactix-flank attack waves!
    TArray<AWW3Entity*> IdleCombat;
    AWW3Entity* Intruder = nullptr;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team == TeamId && E->IsCombatUnit())
        {
            if (E->IsOutOfAmmo() && HQ)
            {
                E->OrderMove(HQ->GetActorLocation() + FVector(FMath::FRandRange(-900.f, 900.f), FMath::FRandRange(-900.f, 900.f), 0.f));
                continue;
            }
            if (E->IsIdle()) IdleCombat.Add(E);
        }
        if (HQ && E->Team != TeamId && !E->IsBuilding() && FVector::DistSquared2D(E->GetActorLocation(), HQ->GetActorLocation()) < FMath::Square(4800.f)) Intruder = E;
    }

    if (Intruder)
    {
        for (AWW3Entity* E : IdleCombat) E->OrderMove(Intruder->GetActorLocation(), true);
    }
    else
    {
        // Send 2 idle infantry squads early to contest neutral capturable buildings (Oil Derrick / Mine / Hospital)
        if (Terr && IdleCombat.Num() >= 2)
        {
            int32 CapSent = 0;
            for (AWW3Entity* E : IdleCombat)
            {
                if (E->Def.Category == EWW3Category::Infantry && CapSent < 2)
                {
                    if (const FWW3CapturableRecord* Site = Terr->FindNearestUncapturedSite(TeamId, E->GetActorLocation()))
                    {
                        E->OrderMove(Site->Location + FVector(FMath::FRandRange(-220.f, 220.f), FMath::FRandRange(-220.f, 220.f), 0.f), true);
                        ++CapSent;
                    }
                }
            }
        }

        // Tactix InfluenceMap flanking attack wave
        if (MatchTime >= T.AIFirstWaveAt && IdleCombat.Num() >= FMath::FloorToInt(T.AIWaveSize))
        {
            AWW3Entity* Goal = nullptr; float Best = TNumericLimits<float>::Max();
            const FVector From = HQ ? HQ->GetActorLocation() : FVector::ZeroVector;
            for (AWW3Entity* E : Entities)
            {
                if (E && E->IsAlive() && E->Team != TeamId && E->IsBuilding())
                {
                    const float D = FVector::DistSquared2D(E->GetActorLocation(), From);
                    if (D < Best) { Best = D; Goal = E; }
                }
            }
            if (Goal)
            {
                const FVector FlankPt = AISub ? AISub->ComputeFlankWaypoint(TeamId, From, Goal->GetActorLocation()) : Goal->GetActorLocation();
                const FVector TargetPt = (T.AIWavesSent % 2 == 1) ? FlankPt : Goal->GetActorLocation();
                TArray<FVector> FormPts;
                if (AISub) AISub->ComputeFormationPositions(TargetPt, (TargetPt - From).GetSafeNormal2D(), IdleCombat.Num(), 280.f, false, FormPts);
                for (int32 i = 0; i < IdleCombat.Num(); ++i)
                {
                    IdleCombat[i]->OrderMove(FormPts.IsValidIndex(i) ? FormPts[i] : TargetPt, true);
                }
                ++T.AIWavesSent;
                T.AIWaveSize = FMath::Min(AIMaxWave, T.AIWaveSize + AIWaveInc);
            }
        }
    }

    if (CanFireSuperweapon(TeamId))
    {
        for (const FWW3TeamState& O : Teams)
        {
            if (O.TeamId == TeamId) continue;
            if (AWW3Entity* EHQ = FindHQ(O.TeamId)) { FireSuperweapon(TeamId, EHQ->GetActorLocation()); break; }
        }
    }
}
