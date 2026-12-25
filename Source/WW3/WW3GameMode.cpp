#include "WW3GameMode.h"
#include "WW3.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3PlayerController.h"
#include "WW3HUD.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/LightComponent.h"
#include "Materials/MaterialInterface.h"
#include "Sound/SoundBase.h"
#include "Kismet/GameplayStatics.h"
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
    Candidates.Add(TEXT("C:/WW3_Build/_Staging/ww3_spec_manifest.json"));

    FString Text;
    for (const FString& P : Candidates)
    {
        if (FFileHelper::LoadFileToString(Text, *P)) { ManifestPathUsed = P; break; }
    }
    if (ManifestPathUsed.IsEmpty())
    {
        WW3_ERR(TEXT("WW3GameMode: ww3_spec_manifest.json not found (tried %d paths)"), Candidates.Num());
        return false;
    }
    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        WW3_ERR(TEXT("WW3GameMode: failed to parse %s"), *ManifestPathUsed);
        return false;
    }

    const TArray<TSharedPtr<FJsonValue>>* FacArr = JArr(Root, TEXT("factions"));
    if (!FacArr) { WW3_ERR(TEXT("WW3GameMode: manifest has no factions")); return false; }
    int32 NumUnits = 0, NumBlds = 0;
    for (const TSharedPtr<FJsonValue>& FV : *FacArr)
    {
        const TSharedPtr<FJsonObject> FO = FV->AsObject();
        FWW3FactionDef F;
        F.Key = FName(*JStr(FO, TEXT("key")));
        F.Name = JStr(FO, TEXT("name"), F.Key.ToString());
        F.Color = ParseHexColor(JStr(FO, TEXT("color")));
        F.FlagId = FName(*JStr(FO, TEXT("flag_id")));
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
        if (const TArray<TSharedPtr<FJsonValue>>* UA = JArr(FO, TEXT("units")))
        {
            for (const TSharedPtr<FJsonValue>& V : *UA) { FWW3EntityDef D = ParseEntity(V->AsObject()); F.Units.Add(D.Key, D); ++NumUnits; }
        }
        if (const TArray<TSharedPtr<FJsonValue>>* BA = JArr(FO, TEXT("buildings")))
        {
            for (const TSharedPtr<FJsonValue>& V : *BA) { FWW3EntityDef D = ParseEntity(V->AsObject()); D.Category = EWW3Category::Building; F.Buildings.Add(D.Key, D); ++NumBlds; }
        }
        // HQ also produces the supply truck and dozer.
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

    const TSharedPtr<FJsonObject> Mor = JObj(Sys, TEXT("morale"));
    const TSharedPtr<FJsonObject> Sup = JObj(Mor, TEXT("suppression"));
    SuppressedAt = (float)JNum(Sup, TEXT("suppressed_at"), SuppressedAt);
    PinnedAt = (float)JNum(Sup, TEXT("pinned_at"), PinnedAt);
    SuppressionRecover = (float)JNum(Sup, TEXT("recover_per_sec"), SuppressionRecover);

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
    const TSharedPtr<FJsonObject> DN = JObj(Sys, TEXT("day_night"));
    DayCycleSec = FMath::Max(60.f, (float)JNum(DN, TEXT("cycle_sec"), DayCycleSec));
    StartHour = FMath::Clamp((float)JNum(DN, TEXT("start_hour"), StartHour), 8.f, 15.f);

    if (const TSharedPtr<FJsonObject> DM = JObj(Sys, TEXT("damage_matrix")))
    {
        for (const auto& W : DM->Values)
        {
            const TSharedPtr<FJsonObject> Row = W.Value->AsObject();
            if (!Row.IsValid()) continue;
            for (const auto& A : Row->Values) DamageMatrix.Add(FString(*W.Key) + TEXT("|") + FString(*A.Key), (float)A.Value->AsNumber());
        }
    }

    const TSharedPtr<FJsonObject> AI = JObj(Sys, TEXT("skirmish_ai"));
    if (const TArray<TSharedPtr<FJsonValue>>* Diffs = JArr(AI, TEXT("difficulties")))
    {
        if (Diffs->Num() > 1)
        {
            const TSharedPtr<FJsonObject> D = (*Diffs)[1]->AsObject();
            AIThinkSec = FMath::Max(0.3f, (float)JNum(D, TEXT("think"), AIThinkSec));
            AIWaveStart = (float)JNum(D, TEXT("wave"), AIWaveStart);
            AIWaveInc = (float)JNum(D, TEXT("inc"), AIWaveInc);
            AIFirstWave = (float)JNum(D, TEXT("first"), AIFirstWave);
            AIMaxWave = (float)JNum(D, TEXT("maxWave"), AIMaxWave);
        }
    }
    if (const TArray<TSharedPtr<FJsonValue>>* WP = JArr(AI, TEXT("wave_priority")))
    {
        AIWavePriority.Reset();
        for (const TSharedPtr<FJsonValue>& V : *WP) AIWavePriority.Add(FName(*V->AsString()));
    }

    WW3_LOG(TEXT("WW3GameMode: manifest %s -> %d factions, %d unit defs, %d building defs, %d weather kinds"),
        *ManifestPathUsed, Factions.Num(), NumUnits, NumBlds, WeatherKinds.Num());
    for (const FName& K : FactionOrder)
    {
        const FWW3FactionDef& F = Factions[K];
        WW3_LOG(TEXT("  Faction %s '%s' hero='%s' passive='%s' superweapon='%s' morale=%s units=%d buildings=%d"),
            *K.ToString(), *F.Name, *F.HeroName, *F.PassiveName, *F.Superweapon.Name, *F.Morale.Name, F.Units.Num(), F.Buildings.Num());
    }
    return Factions.Num() > 0;
}

void AWW3GameMode::LoadBuiltinFallback()
{
    // Minimal safety net so the map never comes up empty if the manifest is missing.
    auto MakeEnt = [](const TCHAR* Key, const TCHAR* Name, EWW3Category Cat, int32 Cost, float Time, float HP, float Speed, float Dmg, float Rng, float Cd, const TCHAR* From, int32 Pow = 0)
    {
        FWW3EntityDef D; D.Key = Key; D.Name = Name; D.Category = Cat; D.CostFunds = Cost; D.BuildTimeSec = Time; D.HP = HP; D.Speed = Speed;
        D.Weapon.Damage = Dmg; D.Weapon.Range = Rng; D.Weapon.CooldownSec = Cd; D.Weapon.Type = Dmg > 0 ? FName(TEXT("gun")) : FName(TEXT("none"));
        D.bNoAttack = Dmg <= 0; D.ProducedAt = From; D.PowerDelta = Pow; D.Radius = Cat == EWW3Category::Infantry ? 7 : 14; D.Footprint = 80;
        D.Armor = Cat == EWW3Category::Infantry ? FName(TEXT("light")) : FName(TEXT("heavy")); D.Cls = Key;
        return D;
    };
    const TCHAR* Keys[] = { TEXT("IR"), TEXT("US") };
    const FLinearColor Cols[] = { FLinearColor(0.1f, 0.6f, 0.25f), FLinearColor(0.2f, 0.4f, 0.9f) };
    for (int32 i = 0; i < 2; ++i)
    {
        FWW3FactionDef F; F.Key = Keys[i]; F.Name = Keys[i]; F.Color = Cols[i]; F.HeroName = TEXT("Commander");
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
    WW3_ERR(TEXT("WW3GameMode: using built-in fallback data (2 factions)"));
}

// ------------------------------------------------------------------------------------------------ lifecycle
void AWW3GameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    WW3_LOG(TEXT("WW3GameMode::InitGame map=%s"), *MapName);
    if (!LoadManifest()) { Factions.Reset(); FactionOrder.Reset(); LoadBuiltinFallback(); }
    if (WeatherKinds.Num() == 0)
    {
        FWW3WeatherDef Clear; WeatherKinds.Add(Clear.Key, Clear);
    }
    CurrentWeather = WeatherKinds.Contains(TEXT("clear")) ? WeatherKinds[TEXT("clear")] : WeatherKinds.CreateConstIterator().Value();
}

void AWW3GameMode::BeginPlay()
{
    Super::BeginPlay();
    SetupEnvironment();
    SetupMatch();
    WW3_LOG(TEXT("WW3GameMode: match started on %s - player %s vs AI %s, %d entities spawned"),
        *UWorld::RemovePIEPrefix(GetWorld()->GetOutermost()->GetName()), *PlayerFaction.ToString(), *EnemyFaction.ToString(), Entities.Num());
}

void AWW3GameMode::SetupEnvironment()
{
    UWorld* W = GetWorld();
    for (TActorIterator<ADirectionalLight> It(W); It; ++It) { Sun = *It; break; }
    for (TActorIterator<AExponentialHeightFog> It(W); It; ++It) { Fog = *It; break; }
    for (TActorIterator<ASkyLight> It(W); It; ++It) { SkyLightActor = *It; break; }
    bool bHasAtmosphere = false;
    for (TActorIterator<AActor> It(W); It; ++It)
    {
        if (It->FindComponentByClass<USkyAtmosphereComponent>()) { bHasAtmosphere = true; break; }
    }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (!Sun)
    {
        Sun = W->SpawnActor<ADirectionalLight>(FVector(0, 0, 3000), FRotator(-50.f, 30.f, 0.f), P);
        WW3_LOG(TEXT("WW3GameMode: no DirectionalLight in map - spawned one"));
    }
    if (Sun)
    {
        if (ULightComponent* LC = Sun->GetLightComponent())
        {
            if (LC->Mobility != EComponentMobility::Movable) LC->SetMobility(EComponentMobility::Movable);
            BaseSunIntensity = FMath::Max(3.f, LC->Intensity);
            if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(LC)) DLC->SetAtmosphereSunLight(true);
        }
    }
    if (!bHasAtmosphere)
    {
        AActor* Sky = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
        if (Sky)
        {
            USkyAtmosphereComponent* SA = NewObject<USkyAtmosphereComponent>(Sky, TEXT("SkyAtmosphere"));
            Sky->SetRootComponent(SA);
            SA->RegisterComponent();
            WW3_LOG(TEXT("WW3GameMode: no SkyAtmosphere in map - spawned one"));
        }
    }
    if (!SkyLightActor)
    {
        SkyLightActor = W->SpawnActor<ASkyLight>(FVector(0, 0, 500), FRotator::ZeroRotator, P);
        if (SkyLightActor && SkyLightActor->GetLightComponent())
        {
            SkyLightActor->GetLightComponent()->SetMobility(EComponentMobility::Movable);
            SkyLightActor->GetLightComponent()->SetIntensity(1.f);
            SkyLightActor->GetLightComponent()->RecaptureSky();
        }
    }
    if (!Fog)
    {
        Fog = W->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator, P);
    }
    if (Fog && Fog->GetComponent()) BaseFogDensity = FMath::Clamp(Fog->GetComponent()->FogDensity, 0.002f, 0.05f);
    TimeOfDayHours = StartHour;
    TickDayNight(0.f);
}

void AWW3GameMode::SetupMatch()
{
    FString Pf, Ef;
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Faction="), Pf)) PlayerFaction = FName(*Pf);
    if (FParse::Value(FCommandLine::Get(), TEXT("WW3Enemy="), Ef)) EnemyFaction = FName(*Ef);
    if (!Factions.Contains(PlayerFaction)) PlayerFaction = FactionOrder.Num() ? FactionOrder[0] : NAME_None;
    if (!Factions.Contains(EnemyFaction) || EnemyFaction == PlayerFaction)
    {
        EnemyFaction = NAME_None;
        for (const FName& K : FactionOrder) { if (K != PlayerFaction) { EnemyFaction = K; break; } }
        if (EnemyFaction.IsNone()) EnemyFaction = PlayerFaction;
    }
    Teams.SetNum(2);
    Teams[0].TeamId = 0; Teams[0].Faction = PlayerFaction; Teams[0].bAI = false;
    Teams[1].TeamId = 1; Teams[1].Faction = EnemyFaction; Teams[1].bAI = true;
    for (FWW3TeamState& T : Teams)
    {
        T.Funds = 3000.f;
        T.AIWaveSize = AIWaveStart;
        T.AIFirstWaveAt = AIFirstWave;
        T.AIThink = 2.f;
    }
    SpawnStartingBase(0, FVector(-BaseSeparation * 0.5f, 0.f, 0.f), 0.f);
    SpawnStartingBase(1, FVector(BaseSeparation * 0.5f, 0.f, 0.f), 180.f);
    RecomputePower();
}

void AWW3GameMode::SpawnStartingBase(int32 TeamId, const FVector& C, float Yaw)
{
    const float Fwd = (Yaw == 0.f) ? 1.f : -1.f;
    SpawnEntity(TeamId, TEXT("hq"), true, C, true, Yaw);
    SpawnEntity(TeamId, TEXT("barracks"), true, C + FVector(0.f, 1900.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("gen"), true, C + FVector(-300.f * Fwd, -1800.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("dozer"), false, C + FVector(1300.f * Fwd, -700.f, 0.f), true, Yaw);
    AWW3Entity* Truck = SpawnEntity(TeamId, TEXT("harv"), false, C + FVector(-1300.f * Fwd, 900.f, 0.f), true, Yaw);
    if (Truck) Truck->JobPhase = 1;
    for (int32 i = 0; i < 6; ++i)
    {
        SpawnEntity(TeamId, TEXT("inf"), false, C + FVector((1800.f + (i / 3) * 260.f) * Fwd, -260.f + (i % 3) * 260.f, 0.f), true, Yaw);
    }
    SpawnEntity(TeamId, TEXT("tank"), false, C + FVector(2500.f * Fwd, -500.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("tank"), false, C + FVector(2500.f * Fwd, 500.f, 0.f), true, Yaw);
    // The faction's leader/hero (Ayatollah, Dear Leader, ... or the special-forces hero).
    if (const FWW3FactionDef* F = GetTeamFaction(TeamId))
    {
        if (F->Units.Contains(F->HeroUnitKey))
        {
            if (AWW3Entity* Hero = SpawnEntity(TeamId, F->HeroUnitKey, false, C + FVector(900.f * Fwd, 600.f, 0.f), true, Yaw))
            {
                if (!F->HeroName.IsEmpty()) Hero->Def.Name = F->HeroName;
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
            if (!MissingAssets.Contains(Key)) { MissingAssets.Add(Key); WW3_LOG(TEXT("Mesh %s not imported - using engine basic-shape fallback"), *Key); }
        }
    }
    return Fallback.IsNone() ? nullptr : GetFallbackMesh(Fallback);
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

void AWW3GameMode::RegisterEntity(AWW3Entity* E)
{
    if (E) Entities.Add(E);
}

AWW3Entity* AWW3GameMode::SpawnEntity(int32 TeamId, FName Key, bool bBuilding, const FVector& InLoc, bool bConstructed, float Yaw)
{
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return nullptr;
    const FWW3EntityDef* D = bBuilding ? F->Buildings.Find(Key) : F->Units.Find(Key);
    if (!D)
    {
        WW3_LOG(TEXT("SpawnEntity: %s has no %s '%s'"), *F->Key.ToString(), bBuilding ? TEXT("building") : TEXT("unit"), *Key.ToString());
        return nullptr;
    }
    FVector Loc = InLoc;
    FHitResult Hit;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3Ground), false);
    if (GetWorld()->LineTraceSingleByObjectType(Hit, FVector(Loc.X, Loc.Y, 50000.f), FVector(Loc.X, Loc.Y, -50000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
    {
        Loc.Z = Hit.ImpactPoint.Z;
    }
    else { Loc.Z = 0.f; }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AWW3Entity* E = GetWorld()->SpawnActor<AWW3Entity>(AWW3Entity::StaticClass(), Loc, FRotator(0.f, Yaw, 0.f), P);
    if (!E) return nullptr;
    E->InitEntity(this, TeamId, *F, *D, bConstructed);
    RegisterEntity(E);
    return E;
}

// ------------------------------------------------------------------------------------------------ tick
void AWW3GameMode::Tick(float Dt)
{
    Super::Tick(Dt);
    MatchTime += Dt;
    SoundBudget = FMath::Min(4.f, SoundBudget + Dt * 4.f);
    Entities.RemoveAll([](const TObjectPtr<AWW3Entity>& E) { return !IsValid(E) || E->bDead; });
    TickEconomy(Dt);
    PowerAccum += Dt;
    if (PowerAccum >= 0.5f) { PowerAccum = 0.f; RecomputePower(); }
    TickDayNight(Dt);
    TickWeather(Dt);
    for (int32 i = 0; i < Teams.Num(); ++i) { if (Teams[i].bAI && !Teams[i].bDefeated && WinnerTeam < 0) TickAI(i, Dt); }
    StatusAccum += Dt;
    if (StatusAccum >= 60.f)
    {
        StatusAccum = 0.f;
        WW3_LOG(TEXT("Status t=%.0fs %s weather=%s | P funds=%.0f power=%d/%d | AI funds=%.0f power=%d/%d | entities=%d"),
            MatchTime, *GetTimeOfDayString(), *CurrentWeather.Name, Teams[0].Funds, Teams[0].PowerMade, Teams[0].PowerUsed,
            Teams[1].Funds, Teams[1].PowerMade, Teams[1].PowerUsed, Entities.Num());
    }
}

void AWW3GameMode::TickEconomy(float Dt)
{
    EconAccum += Dt;
    if (EconAccum < 1.f) return;
    const float Step = EconAccum;
    EconAccum = 0.f;
    for (FWW3TeamState& T : Teams)
    {
        if (T.bDefeated) continue;
        float Income = 0.f;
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
                    // Supply trucks shuttle between the HQ and a forward supply dump so the economy is visible.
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
        T.Funds += Income * Step;
        T.Morale = NUnits ? MoraleSum / NUnits : 100.f;
        const FWW3FactionDef* F = GetTeamFaction(T.TeamId);
        if (F && HasBuilding(T.TeamId, TEXT("uplink")) && !T.HasLowPower())
        {
            T.SuperCharge = FMath::Min(F->Superweapon.ChargeSec, T.SuperCharge + Step);
        }
    }
}

void AWW3GameMode::RecomputePower()
{
    for (FWW3TeamState& T : Teams) { T.PowerMade = 0; T.PowerUsed = 0; }
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || !E->IsBuilding() || !E->bConstructed) continue;
        FWW3TeamState* T = GetTeam(E->Team);
        if (!T) continue;
        int32 Delta = E->Def.PowerDelta;
        if (Delta == 0)
        {
            if (E->Def.Key == TEXT("hq")) Delta = PowerMakeHQ;
            else if (E->Def.Key == TEXT("gen")) Delta = PowerMakeGen;
            else if (const int32* U = PowerUse.Find(E->Def.Key)) Delta = -*U;
        }
        if (Delta >= 0) T->PowerMade += Delta; else T->PowerUsed += -Delta;
    }
}

FString AWW3GameMode::GetTimeOfDayString() const
{
    const int32 H = FMath::FloorToInt(TimeOfDayHours) % 24;
    const int32 M = FMath::FloorToInt(FMath::Frac(TimeOfDayHours) * 60.f);
    return FString::Printf(TEXT("%02d:%02d"), H, M);
}

void AWW3GameMode::TickDayNight(float Dt)
{
    TimeOfDayHours = FMath::Fmod(StartHour + 24.f * MatchTime / DayCycleSec, 24.f);
    if (!Sun) return;
    const float Elev = FMath::Sin((TimeOfDayHours - 6.f) / 12.f * PI) * 72.f; // degrees above horizon
    const float Yaw = TimeOfDayHours / 24.f * 360.f - 90.f;
    float Pitch, Intensity;
    FLinearColor Color;
    if (Elev > 6.f)
    {
        const float K = FMath::Clamp(Elev / 45.f, 0.f, 1.f);
        Pitch = -Elev;
        Intensity = BaseSunIntensity * (0.45f + 0.55f * K);
        Color = FMath::Lerp(FLinearColor(1.f, 0.62f, 0.38f), FLinearColor(1.f, 0.97f, 0.92f), K);
    }
    else
    {
        // Night / twilight: keep a low, cool key light just above the horizon so the battlefield never goes black.
        const float K = FMath::Clamp((Elev + 12.f) / 18.f, 0.f, 1.f);
        Pitch = -6.f;
        Intensity = BaseSunIntensity * FMath::Lerp(0.18f, 0.45f, K);
        Color = FMath::Lerp(FLinearColor(0.5f, 0.6f, 1.f), FLinearColor(1.f, 0.62f, 0.38f), K);
    }
    Sun->SetActorRotation(FRotator(Pitch, Yaw, 0.f));
    if (ULightComponent* LC = Sun->GetLightComponent())
    {
        LC->SetIntensity(Intensity);
        LC->SetLightColor(Color);
    }
}

void AWW3GameMode::TickWeather(float Dt)
{
    WeatherAccum += Dt;
    if (WeatherAccum >= WeatherCycleSec)
    {
        WeatherAccum = 0.f;
        if (FMath::FRand() < WeatherChangeChance && WeatherKinds.Num() > 1)
        {
            TArray<FName> Keys; WeatherKinds.GetKeys(Keys);
            const FName Pick = Keys[FMath::RandRange(0, Keys.Num() - 1)];
            CurrentWeather = WeatherKinds[Pick];
        }
        else if (WeatherKinds.Contains(TEXT("clear")))
        {
            CurrentWeather = WeatherKinds[TEXT("clear")];
        }
        WW3_LOG(TEXT("Weather now %s (vis %.2f, acc %.2f, spd %.2f, air %.2f)"), *CurrentWeather.Name, CurrentWeather.Vis, CurrentWeather.Acc, CurrentWeather.Spd, CurrentWeather.Air);
    }
    if (Fog && Fog->GetComponent())
    {
        const float Target = BaseFogDensity / FMath::Max(0.3f, CurrentWeather.Vis * CurrentWeather.Vis);
        UExponentialHeightFogComponent* FC = Fog->GetComponent();
        const float Cur = FC->FogDensity;
        if (!FMath::IsNearlyEqual(Cur, Target, 0.0002f)) FC->SetFogDensity(FMath::FInterpTo(Cur, Target, Dt, 0.5f));
    }
}

// ------------------------------------------------------------------------------------------------ rules API
float AWW3GameMode::DamageMultiplier(FName Weapon, FName ArmorClass) const
{
    if (const float* M = DamageMatrix.Find(Weapon.ToString() + TEXT("|") + ArmorClass.ToString())) return *M;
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
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3TeamState* T = GetTeamConst(TeamId);
    const FWW3EntityDef* D = F ? F->Buildings.Find(Key) : nullptr;
    if (!D || !T) { if (OutReason) *OutReason = TEXT("unknown building"); return false; }
    if (!D->Requires.IsNone() && !HasBuilding(TeamId, D->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("requires %s"), *D->Requires.ToString()); return false; }
    if (T->Funds < D->CostFunds * F->CostMod) { if (OutReason) *OutReason = TEXT("insufficient funds"); return false; }
    return true;
}

bool AWW3GameMode::IsPlacementClear(const FVector& Loc, float R) const
{
    if (FMath::Abs(Loc.X) > BaseSeparation * 0.5f + 9000.f || FMath::Abs(Loc.Y) > 15000.f) return false;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || !E->IsBuilding()) continue;
        const float Min = R + E->GetSelectRadius() + 120.f;
        if (FVector::DistSquared2D(E->GetActorLocation(), Loc) < Min * Min) return false;
    }
    return true;
}

AWW3Entity* AWW3GameMode::TryPlaceBuilding(int32 TeamId, FName Key, const FVector& Loc, AWW3Entity* Dozer)
{
    FString Why;
    if (!CanBuild(TeamId, Key, &Why)) return nullptr;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3EntityDef& D = F->Buildings[Key];
    const float R = FMath::Clamp(D.Footprint * UUPerSimPx, 400.f, 1500.f) * 0.6f;
    if (!IsPlacementClear(Loc, R)) return nullptr;
    FWW3TeamState* T = GetTeam(TeamId);
    T->Funds -= D.CostFunds * F->CostMod;
    AWW3Entity* B = SpawnEntity(TeamId, Key, true, Loc, false, TeamId == 0 ? 0.f : 180.f);
    if (B && Dozer) Dozer->OrderBuild(B);
    if (B) WW3_LOG(TEXT("Team %d placed %s (%s) for $%d"), TeamId, *D.Name, *Key.ToString(), D.CostFunds);
    return B;
}

bool AWW3GameMode::TryQueueUnit(AWW3Entity* Building, FName UnitKey, FString* OutReason)
{
    if (!Building || !Building->IsAlive() || !Building->IsBuilding() || !Building->bConstructed) { if (OutReason) *OutReason = TEXT("building not ready"); return false; }
    const FWW3FactionDef* F = GetTeamFaction(Building->Team);
    FWW3TeamState* T = GetTeam(Building->Team);
    const FWW3EntityDef* U = F ? F->Units.Find(UnitKey) : nullptr;
    if (!U || !T) { if (OutReason) *OutReason = TEXT("unknown unit"); return false; }
    if (!Building->Def.Produces.Contains(UnitKey)) { if (OutReason) *OutReason = TEXT("not produced here"); return false; }
    if (!U->Requires.IsNone() && !HasBuilding(Building->Team, U->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("requires %s"), *U->Requires.ToString()); return false; }
    if (Building->Queue.Num() >= 9) { if (OutReason) *OutReason = TEXT("queue full"); return false; }
    if (CountUnits(Building->Team) >= MaxUnitsPerTeam) { if (OutReason) *OutReason = TEXT("unit cap"); return false; }
    if (U->bLeader && CountUnits(Building->Team, UnitKey) > 0) { if (OutReason) *OutReason = TEXT("only one leader"); return false; }
    const float Cost = U->CostFunds * F->CostMod;
    if (T->Funds < Cost) { if (OutReason) *OutReason = TEXT("insufficient funds"); return false; }
    T->Funds -= Cost;
    FWW3ProductionItem Item;
    Item.UnitKey = UnitKey;
    Item.Total = FMath::Max(1.f, U->BuildTimeSec);
    Item.Remaining = Item.Total;
    Building->Queue.Add(Item);
    return true;
}

void AWW3GameMode::OnProductionComplete(AWW3Entity* Building, FName UnitKey)
{
    if (!Building) return;
    const float Side = Building->Team == 0 ? 1.f : -1.f;
    const FVector Exit = Building->GetActorLocation() + FVector((Building->GetSelectRadius() + 250.f) * Side, FMath::FRandRange(-300.f, 300.f), 0.f);
    AWW3Entity* U = SpawnEntity(Building->Team, UnitKey, false, Exit, true, Building->Team == 0 ? 0.f : 180.f);
    if (!U) return;
    const FWW3FactionDef* F = GetTeamFaction(Building->Team);
    if (F && U->Def.bLeader && !F->HeroName.IsEmpty() && UnitKey == F->HeroUnitKey) U->Def.Name = F->HeroName;
    if (Building->bHasRally) U->OrderMove(Building->RallyPoint + FVector(FMath::FRandRange(-200.f, 200.f), FMath::FRandRange(-200.f, 200.f), 0.f));
    else U->OrderMove(Exit + FVector(600.f * Side, FMath::FRandRange(-400.f, 400.f), 0.f));
}

bool AWW3GameMode::CanFireSuperweapon(int32 TeamId) const
{
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3TeamState* T = GetTeamConst(TeamId);
    return F && T && HasBuilding(TeamId, TEXT("uplink")) && T->SuperCharge >= F->Superweapon.ChargeSec;
}

float AWW3GameMode::SuperweaponChargeRatio(int32 TeamId) const
{
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    const FWW3TeamState* T = GetTeamConst(TeamId);
    return (F && T && F->Superweapon.ChargeSec > 0.f) ? FMath::Clamp(T->SuperCharge / F->Superweapon.ChargeSec, 0.f, 1.f) : 0.f;
}

bool AWW3GameMode::FireSuperweapon(int32 TeamId, const FVector& Target)
{
    if (!CanFireSuperweapon(TeamId)) return false;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    FWW3TeamState* T = GetTeam(TeamId);
    T->SuperCharge = 0.f;
    const FWW3SuperweaponDef& SW = F->Superweapon;
    const float Spread = SW.Spread * UUPerSimPx;
    const float R = FMath::Max(300.f, SW.Radius * UUPerSimPx);
    int32 Hits = 0;
    for (int32 i = 0; i < SW.SalvoCount; ++i)
    {
        const FVector P = Target + FVector(FMath::FRandRange(-Spread, Spread), FMath::FRandRange(-Spread, Spread), 0.f) * (SW.SalvoCount > 1 ? 1.f : 0.f);
        SpawnImpactFX(P + FVector(0, 0, 150.f), R * 1.6f, FLinearColor(1.f, 0.45f, 0.08f), 1.4f);
        TArray<AWW3Entity*> Victims;
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && AreEnemies(TeamId, E->Team) && FVector::DistSquared2D(E->GetActorLocation(), P) < FMath::Square(R + E->GetSelectRadius())) Victims.Add(E);
        }
        for (AWW3Entity* E : Victims) { E->ApplyHit(SW.Damage, nullptr); ++Hits; }
    }
    PlayCue(TEXT("/Game/Audio/Music/rumble"), Target, 1.f);
    WW3_LOG(TEXT("Team %d fired superweapon '%s' (%d impacts, %d hits)"), TeamId, *SW.Name, SW.SalvoCount, Hits);
    return true;
}

void AWW3GameMode::SpawnImpactFX(const FVector& Loc, float SizeUU, const FLinearColor& Color, float Life)
{
    static int32 Live = 0;
    if (!SphereMesh) return;
    int32 Count = 0;
    for (TActorIterator<AWW3FXActor> It(GetWorld()); It; ++It) { if (++Count > 120) return; }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = GetWorld()->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, BaseMaterial, Color, SizeUU, Life);
    }
}

void AWW3GameMode::OnEntityDied(AWW3Entity* E, AWW3Entity* Killer)
{
    if (!E) return;
    for (AWW3Entity* O : Entities)
    {
        if (O && O != E && O->IsAlive() && O->Team == E->Team && FVector::DistSquared2D(O->GetActorLocation(), E->GetActorLocation()) < FMath::Square(1600.f))
        {
            O->AddMoraleShock(E->IsBuilding() ? 18.f : 10.f);
        }
    }
    if (E->IsBuilding()) WW3_LOG(TEXT("Team %d lost building %s"), E->Team, *E->Def.Name);
    CheckVictory();
}

void AWW3GameMode::CheckVictory()
{
    if (WinnerTeam >= 0) return;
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
        WW3_LOG(TEXT("Match over: team %d (%s) wins at %.0fs"), WinnerTeam, *Teams[WinnerTeam].Faction.ToString(), MatchTime);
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
    FWW3TeamState& T = Teams[TeamId];
    T.AIThink -= Dt;
    if (T.AIThink > 0.f) return;
    T.AIThink = AIThinkSec;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return;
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

    // 1) Base construction following the faction's build order (power first when short).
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
            const float Reserve = Want == TEXT("gen") ? 0.f : 250.f;
            if (CanBuild(TeamId, Want) && T.Funds >= D.CostFunds * F->CostMod + Reserve)
            {
                const float R = FMath::Clamp(D.Footprint * UUPerSimPx, 400.f, 1500.f) * 0.6f;
                const FVector Spot = FindBuildSpot(TeamId, R);
                if (!Spot.IsZero() && TryPlaceBuilding(TeamId, Want, Spot, Dozer) && Want != TEXT("gen")) ++T.AIBuildIndex;
            }
        }
    }

    // 2) Production: keep 2 supply trucks + a dozer, then the wave mix.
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
        if (U && T.Funds >= U->CostFunds * F->CostMod + 300.f) TryQueueUnit(B, Pick);
    }

    // 3) Defend the base, then attack waves.
    TArray<AWW3Entity*> Idle;
    AWW3Entity* Intruder = nullptr;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team == TeamId && E->IsCombatUnit() && E->IsIdle()) Idle.Add(E);
        if (HQ && E->Team != TeamId && !E->IsBuilding() && FVector::DistSquared2D(E->GetActorLocation(), HQ->GetActorLocation()) < FMath::Square(4500.f)) Intruder = E;
    }
    if (Intruder)
    {
        for (AWW3Entity* E : Idle) E->OrderMove(Intruder->GetActorLocation(), true);
    }
    else if (MatchTime >= T.AIFirstWaveAt && Idle.Num() >= FMath::FloorToInt(T.AIWaveSize))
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
            for (AWW3Entity* E : Idle) E->OrderMove(Goal->GetActorLocation() + FVector(FMath::FRandRange(-500.f, 500.f), FMath::FRandRange(-500.f, 500.f), 0.f), true);
            ++T.AIWavesSent;
            WW3_LOG(TEXT("AI team %d sends attack wave %d (%d units) at %s"), TeamId, T.AIWavesSent, Idle.Num(), *Goal->Def.Name);
            T.AIWaveSize = FMath::Min(AIMaxWave, T.AIWaveSize + AIWaveInc);
        }
    }

    // 4) Superweapon at the enemy HQ.
    if (CanFireSuperweapon(TeamId))
    {
        for (const FWW3TeamState& O : Teams)
        {
            if (O.TeamId == TeamId) continue;
            if (AWW3Entity* EHQ = FindHQ(O.TeamId)) { FireSuperweapon(TeamId, EHQ->GetActorLocation()); break; }
        }
    }
}
