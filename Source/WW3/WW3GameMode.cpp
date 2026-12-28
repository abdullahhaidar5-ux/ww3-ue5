#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3PlayerController.h"
#include "WW3HUD.h"
#include "WW3CommonMenuWidget.h"
#include "WW3TerritorySubsystem.h"
#include "WW3CombatSubsystem.h"
#include "WW3CombatMechanics.h"
#include "WW3MoraleSubsystem.h"
#include "WW3AISubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TechAndPerkSubsystem.h"
#include "WW3SpecDatabase.h"
#include "WW3ScaleTable.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3TheaterConfig.h"
#include "WW3FeatureGate.h"
#include "WW3MapFairnessTest.h"
#include "WW3SaveLoadTest.h"
#include "WW3VFXSubsystem.h"
#include "WW3VfxDirector.h"
#include "WW3CapturableActor.h"
#include "WW3TownSectorActor.h"
#include "WW3CoverPropActor.h"
#include "WW3ProjectileActor.h"
#include "WW3DebrisActor.h"
#include "WW3AmbientCivilianSubsystem.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DecalActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Engine/PostProcessVolume.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/LightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Components/AudioComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/Material.h"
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
#include "Misc/DateTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/App.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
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
        double RawTechTier = 0.0;
        if (O.IsValid() && O->TryGetNumberField(TEXT("tech_tier"), RawTechTier) && RawTechTier >= 1.0)
        {
            D.TechTier = FMath::Clamp(static_cast<int32>(RawTechTier), 1, 3);
        }
        else
        {
            const bool bTier3 = (D.Key == TEXT("super_tank") || D.Key == TEXT("gunship") || D.Key == TEXT("carrier")
                || D.Key == TEXT("jet") || D.Key == TEXT("uplink") || D.Key == TEXT("fort")
                || D.Cls == TEXT("jet"));
            const bool bTier2 = (D.Key == TEXT("tank") || D.Key == TEXT("arty") || D.Key == TEXT("ifv")
                || D.Key == TEXT("aa") || D.Key == TEXT("factory") || D.Key == TEXT("airfield")
                || D.Key == TEXT("sam") || D.Key == TEXT("econ")
                || D.Cls == TEXT("tank") || D.Cls == TEXT("arty") || D.Cls == TEXT("ifv") || D.Cls == TEXT("aa"));
            D.TechTier = bTier3 ? 3 : (bTier2 ? 2 : 1);
        }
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
        D.bForceCommander = D.bLeader;
        D.bSingleModelSquad = D.bLeader;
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

    uint64 GSimFallbackRngState = 0x9E3779B97F4A7C15ULL;

    uint64 NextFallbackSimRandU64()
    {
        uint64 X = GSimFallbackRngState;
        if (X == 0ULL) X = 0x9E3779B97F4A7C15ULL;
        X ^= X >> 12;
        X ^= X << 25;
        X ^= X >> 27;
        GSimFallbackRngState = X;
        return X * 2685821657736338717ULL;
    }
}

float AWW3GameMode::SimRand01(UWorld* World)
{
    if (World)
    {
        if (UWW3LockstepSubsystem* LS = World->GetSubsystem<UWW3LockstepSubsystem>())
        {
            return LS->NextRandFloat01();
        }
    }
    const uint32 Bits = static_cast<uint32>((NextFallbackSimRandU64() >> 40) & 0xFFFFFFu);
    return static_cast<float>(Bits) / 16777216.f;
}

float AWW3GameMode::SimRandRange(UWorld* World, float Min, float Max)
{
    return Min + (Max - Min) * SimRand01(World);
}

int32 AWW3GameMode::SimRandInt(UWorld* World, int32 MinInclusive, int32 MaxInclusive)
{
    if (MaxInclusive <= MinInclusive) return MinInclusive;
    if (World)
    {
        if (UWW3LockstepSubsystem* LS = World->GetSubsystem<UWW3LockstepSubsystem>())
        {
            return LS->NextRandRange(MinInclusive, MaxInclusive);
        }
    }
    const uint64 Span = static_cast<uint64>(static_cast<int64>(MaxInclusive) - static_cast<int64>(MinInclusive) + 1LL);
    return MinInclusive + static_cast<int32>(NextFallbackSimRandU64() % Span);
}

uint8 AWW3GameMode::MapWeaponToLUTIndex(FName Weapon)
{
    static const FName W_Gun(TEXT("gun"));
    static const FName W_AT(TEXT("at"));
    static const FName W_Cannon(TEXT("cannon"));
    static const FName W_Shell(TEXT("shell"));
    static const FName W_Torp(TEXT("torp"));
    static const FName W_Boom(TEXT("boom"));
    static const FName W_Tower(TEXT("tower"));
    static const FName W_Flak(TEXT("flak"));
    static const FName W_Missile(TEXT("missile"));
    static const FName W_Snipe(TEXT("snipe"));
    static const FName W_BB(TEXT("bb"));
    static const FName W_Bomb(TEXT("bomb"));
    static const FName W_Super(TEXT("super"));
    static const FName W_Demo(TEXT("demo"));

    if (Weapon == W_Gun)     return 0;
    if (Weapon == W_AT)      return 1;
    if (Weapon == W_Cannon)  return 2;
    if (Weapon == W_Shell)   return 3;
    if (Weapon == W_Torp)    return 4;
    if (Weapon == W_Boom)    return 5;
    if (Weapon == W_Tower)   return 6;
    if (Weapon == W_Flak)    return 7;
    if (Weapon == W_Missile) return 8;
    if (Weapon == W_Snipe)   return 9;
    if (Weapon == W_BB)      return 10;
    if (Weapon == W_Bomb)    return 11;
    if (Weapon == W_Super)   return 12;
    if (Weapon == W_Demo)    return 13;
    return 255;
}

uint8 AWW3GameMode::MapArmorToLUTIndex(FName ArmorClass)
{
    static const FName A_Light(TEXT("light"));
    static const FName A_Heavy(TEXT("heavy"));
    static const FName A_Bld(TEXT("bld"));
    static const FName A_Air(TEXT("air"));

    if (ArmorClass == A_Light) return 0;
    if (ArmorClass == A_Heavy) return 1;
    if (ArmorClass == A_Bld)   return 2;
    if (ArmorClass == A_Air)   return 3;
    return 255;
}

void AWW3GameMode::InitDefaultDamageLUT()
{
    for (int32 w = 0; w < DamageLUTWeaponCount; ++w)
    {
        for (int32 a = 0; a < DamageLUTArmorCount; ++a)
        {
            DamageMultLUT[w][a] = 1.f;
        }
    }
    bHasExtraDamageMatrixKeys = false;
}

AWW3GameMode::AWW3GameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bTickEvenWhenPaused = true;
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
    MaxPopCap = 500;
    MaxUnitsPerTeam = 500;
    InitDefaultDamageLUT();
}

// ------------------------------------------------------------------------------------------------ manifest
bool AWW3GameMode::LoadManifest()
{
    TArray<FString> Candidates;
    FString CmdPath;
    if (WW3DebugCli::Value(TEXT("WW3Manifest="), CmdPath)) Candidates.Add(CmdPath);
    Candidates.Add(FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_spec_manifest.json")));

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

    // Canonical 22 playable nations allow-list (P0-FAC-02: excludes synthetic "EU")
    static const TSet<FName> Canonical22Nations = {
        TEXT("IR"), TEXT("RS"), TEXT("DW"), TEXT("RV"), TEXT("OB"),
        TEXT("US"), TEXT("GB"), TEXT("FR"), TEXT("DE"), TEXT("IL"), TEXT("UA"),
        TEXT("RU"), TEXT("CN"), TEXT("KP"),
        TEXT("IN"), TEXT("JP"), TEXT("KR"), TEXT("PK"), TEXT("SA"), TEXT("AE"), TEXT("TR"), TEXT("EG")
    };

    int32 NumUnits = 0, NumBlds = 0;
    for (const TSharedPtr<FJsonValue>& FV : *FacArr)
    {
        const TSharedPtr<FJsonObject> FO = FV->AsObject();
        const FName ParsedKey(*JStr(FO, TEXT("key")));
        if (ParsedKey.IsNone() || ParsedKey == TEXT("EU") || !Canonical22Nations.Contains(ParsedKey))
        {
            continue;
        }
        FWW3FactionDef F;
        F.Key = ParsedKey;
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
            for (const TSharedPtr<FJsonValue>& V : *UA)
            {
                FWW3EntityDef D = ParseEntity(V->AsObject());
                if (!F.HeroUnitKey.IsNone() && D.Key == F.HeroUnitKey)
                {
                    D.bForceCommander = true;
                    D.bSingleModelSquad = true;
                }
                F.Units.Add(D.Key, D);
                ++NumUnits;
            }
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
    // Ensure Wave 5 real-world theater 'arab_salim' (South Lebanon) is always registered in Maps[]
    {
        bool bHasArabSalim = false;
        for (const FWW3MapDef& M : Maps)
        {
            if (M.Id == TEXT("arab_salim")) { bHasArabSalim = true; break; }
        }
        if (!bHasArabSalim)
        {
            FWW3MapDef ArabSalim;
            ArabSalim.Id = TEXT("arab_salim");
            ArabSalim.Name = TEXT("Nabatieh & Arab Salim (South Lebanon)");
            ArabSalim.Theme = TEXT("levant");
            ArabSalim.Tag = TEXT("LEVANT RIDGE");
            ArabSalim.Description = TEXT("Major regional city of Nabatieh and terraced hillside town of Arab Salim overlooking Maqam Nabi Salim shrine, Mleeta ridge, and the Zahrani valley.");
            ArabSalim.bHasWater = false;
            ArabSalim.GroundTint = FLinearColor(0.54f, 0.50f, 0.39f, 1.f);
            ArabSalim.FogTint = FLinearColor(0.66f, 0.64f, 0.58f, 1.f);
            Maps.Add(ArabSalim);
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

    InitDefaultDamageLUT();
    DamageMatrix.Reset();
    if (const TSharedPtr<FJsonObject> DM = JObj(Sys, TEXT("damage_matrix")))
    {
        for (const auto& W : DM->Values)
        {
            const TSharedPtr<FJsonObject> Row = W.Value->AsObject();
            if (!Row.IsValid()) continue;
            const FName WepName(*W.Key);
            const uint8 WIdx = MapWeaponToLUTIndex(WepName);
            for (const auto& A : Row->Values)
            {
                const float Mult = static_cast<float>(A.Value->AsNumber());
                DamageMatrix.Add(FString(*W.Key) + TEXT("|") + FString(*A.Key), Mult);
                const uint8 AIdx = MapArmorToLUTIndex(FName(*A.Key));
                if (WIdx < DamageLUTWeaponCount && AIdx < DamageLUTArmorCount)
                {
                    DamageMultLUT[WIdx][AIdx] = Mult;
                }
                else
                {
                    bHasExtraDamageMatrixKeys = true;
                }
            }
        }
    }

    bLoadedLiveSpecOverlay = OverlayLiveSpecJsons();
    WW3_LOG(TEXT("WW3GameMode: loaded %d factions, %d maps, %d unit defs, %d building defs (liveSpecOverlay=%d)"),
        Factions.Num(), Maps.Num(), NumUnits, NumBlds, bLoadedLiveSpecOverlay ? 1 : 0);
    return Factions.Num() > 0;
}

bool AWW3GameMode::OverlayLiveSpecJsons()
{
    FString SpecDir = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Spec"));
    if (const UWW3SpecDatabase* SpecDb = UWW3SpecDatabase::Get(this))
    {
        if (!SpecDb->GetResolvedSpecDir().IsEmpty())
        {
            SpecDir = SpecDb->GetResolvedSpecDir();
        }
    }

    auto LoadSpecJson = [&](const TCHAR* FileName, TSharedPtr<FJsonObject>& OutObj) -> bool
    {
        FString Raw;
        const FString FullPath = FPaths::Combine(SpecDir, FileName);
        if (!FFileHelper::LoadFileToString(Raw, *FullPath)) return false;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
        return FJsonSerializer::Deserialize(Reader, OutObj) && OutObj.IsValid();
    };

    auto ParseAsymBloc = [](const FString& Code) -> EWW3GeopoliticalBloc
    {
        const FString Up = Code.ToUpper();
        if (Up == TEXT("WST")) return EWW3GeopoliticalBloc::WesternEuropean;
        if (Up == TEXT("EUR")) return EWW3GeopoliticalBloc::Eurasian;
        if (Up == TEXT("IND")) return EWW3GeopoliticalBloc::IndoPacific;
        if (Up == TEXT("MEC")) return EWW3GeopoliticalBloc::MiddleEastRegional;
        return EWW3GeopoliticalBloc::AxisOfResistance;
    };

    auto ParseSpecCategory = [](const FString& Cat, const FString& Dom) -> EWW3Category
    {
        const FString C = Cat.ToLower();
        const FString D = Dom.ToLower();
        if (C == TEXT("veh") || C == TEXT("vehicle")) return EWW3Category::Vehicle;
        if (C == TEXT("air") || C == TEXT("aircraft") || D == TEXT("air")) return EWW3Category::Aircraft;
        if (C == TEXT("sea") || C == TEXT("nav") || C == TEXT("naval") || D == TEXT("naval")) return EWW3Category::Naval;
        if (C == TEXT("bld") || C == TEXT("building")) return EWW3Category::Building;
        return EWW3Category::Infantry;
    };

    int32 FilesApplied = 0;

    // 1. nations.json -> 5 blocs, morale styles, restriction flags, commander & mods
    TSharedPtr<FJsonObject> NationsRoot;
    if (LoadSpecJson(TEXT("nations.json"), NationsRoot))
    {
        ++FilesApplied;
        if (const TArray<TSharedPtr<FJsonValue>>* NatArr = JArr(NationsRoot, TEXT("nations")))
        {
            for (const TSharedPtr<FJsonValue>& NV : *NatArr)
            {
                const TSharedPtr<FJsonObject> NO = NV.IsValid() ? NV->AsObject() : nullptr;
                if (!NO.IsValid()) continue;
                const FName Key(*JStr(NO, TEXT("key")));
                FWW3FactionDef* F = Factions.Find(Key);
                if (!F) continue;

                const FString AsymCode = JStr(NO, TEXT("asymBloc"));
                if (!AsymCode.IsEmpty()) F->Bloc = ParseAsymBloc(AsymCode);

                const FString MoraleKey = JStr(NO, TEXT("moraleStyleKey"));
                if (!MoraleKey.IsEmpty()) F->Morale.Key = FName(*MoraleKey);
                if (const TSharedPtr<FJsonObject> MS = JObj(NO, TEXT("moraleStyle")))
                {
                    F->Morale.Name = JStr(MS, TEXT("n"), F->Morale.Name);
                    F->Morale.Rout = static_cast<float>(JNum(MS, TEXT("rout"), F->Morale.Rout));
                    F->Morale.Courage = static_cast<float>(JNum(MS, TEXT("cour"), F->Morale.Courage));
                    F->Morale.Loss = static_cast<float>(JNum(MS, TEXT("loss"), F->Morale.Loss));
                }

                if (const TSharedPtr<FJsonObject> Fl = JObj(NO, TEXT("flags")))
                {
                    F->bNoAir = JBool(Fl, TEXT("noAir"), F->bNoAir);
                    F->bNoShip = JBool(Fl, TEXT("noShip"), F->bNoShip);
                    F->bShiaCheapForts = JBool(Fl, TEXT("shiaCheapForts"), F->bShiaCheapForts);
                    F->bTunnels = JBool(Fl, TEXT("tunnels"), F->bTunnels);
                    F->bHiddenPost = JBool(Fl, TEXT("hiddenPost"), F->bHiddenPost);
                    F->bMountainFortress = JBool(Fl, TEXT("mountainFortress"), F->bMountainFortress);
                }

                if (const TSharedPtr<FJsonObject> Mods = JObj(NO, TEXT("mods")))
                {
                    F->DamageMod = static_cast<float>(JNum(Mods, TEXT("dmg"), F->DamageMod));
                    F->CostMod = static_cast<float>(JNum(Mods, TEXT("cost"), F->CostMod));
                    F->HPMod = static_cast<float>(JNum(Mods, TEXT("hp"), F->HPMod));
                }

                if (const TSharedPtr<FJsonObject> Cmd = JObj(NO, TEXT("commander")))
                {
                    const FString CmdUnit = JStr(Cmd, TEXT("unitKey"));
                    if (!CmdUnit.IsEmpty()) F->HeroUnitKey = FName(*CmdUnit);
                    const FString CmdName = JStr(Cmd, TEXT("name"));
                    if (!CmdName.IsEmpty()) F->HeroName = CmdName;
                    const FString CmdRole = JStr(Cmd, TEXT("role"));
                    if (!CmdRole.IsEmpty()) F->HeroTitle = CmdRole;
                }
            }
        }
    }

    // 2. economy.json -> power table & Battle superweapon parameters (360s charge, $5000 cost)
    TSharedPtr<FJsonObject> EconRoot;
    if (LoadSpecJson(TEXT("economy.json"), EconRoot))
    {
        ++FilesApplied;
        if (const TSharedPtr<FJsonObject> Pow = JObj(EconRoot, TEXT("power")))
        {
            if (const TSharedPtr<FJsonObject> Tbl = JObj(Pow, TEXT("table")))
            {
                if (const TSharedPtr<FJsonObject> Mk = JObj(Tbl, TEXT("make")))
                {
                    PowerMakeHQ = static_cast<int32>(JNum(Mk, TEXT("hq"), 10.0));
                    PowerMakeGen = static_cast<int32>(JNum(Mk, TEXT("gen"), 30.0));
                }
                if (const TSharedPtr<FJsonObject> Us = JObj(Tbl, TEXT("use")))
                {
                    PowerUse.Reset();
                    for (const auto& KV : Us->Values)
                    {
                        PowerUse.Add(FName(*KV.Key), static_cast<int32>(KV.Value->AsNumber()));
                    }
                }
            }
        }
        if (const TSharedPtr<FJsonObject> SW = JObj(EconRoot, TEXT("superweapon")))
        {
            const float DefaultBattleCharge = static_cast<float>(JNum(SW, TEXT("battleChargeSec"), 360.0));
            if (const TSharedPtr<FJsonObject> ByNat = JObj(SW, TEXT("byNation")))
            {
                for (const auto& KV : ByNat->Values)
                {
                    FWW3FactionDef* F = Factions.Find(FName(*KV.Key));
                    const TSharedPtr<FJsonObject> SO = KV.Value.IsValid() ? KV.Value->AsObject() : nullptr;
                    if (!F || !SO.IsValid()) continue;
                    const FString StrikeName = JStr(SO, TEXT("strikeName"));
                    if (!StrikeName.IsEmpty()) F->Superweapon.Name = StrikeName;
                    const FString UpName = JStr(SO, TEXT("uplinkName"));
                    if (!UpName.IsEmpty()) F->Superweapon.BuildingName = UpName;
                    const FString UpStyle = JStr(SO, TEXT("uplinkStyle")).ToLower();
                    if (!UpStyle.IsEmpty()) FactionUplinkStyles.Add(FName(*KV.Key), UpStyle);
                    F->Superweapon.ChargeSec = static_cast<float>(JNum(SO, TEXT("battleChargeSec"), DefaultBattleCharge));
                    if (const TSharedPtr<FJsonObject> Salvo = JObj(SO, TEXT("salvo")))
                    {
                        F->Superweapon.SalvoCount = FMath::Max(1, static_cast<int32>(JNum(Salvo, TEXT("n"), F->Superweapon.SalvoCount)));
                        F->Superweapon.Damage = static_cast<float>(JNum(Salvo, TEXT("dmg"), F->Superweapon.Damage));
                        F->Superweapon.Radius = static_cast<float>(JNum(Salvo, TEXT("r"), F->Superweapon.Radius));
                        F->Superweapon.Spread = static_cast<float>(JNum(Salvo, TEXT("spread"), F->Superweapon.Spread));
                    }
                }
            }
        }
    }

    // 3. buildings.json -> 17 structures + per-nation Battle overrides (bunker, uplink $5000/40s/req airfield|factory, Shia 0.6x forts, restrictions)
    TSharedPtr<FJsonObject> BldRoot;
    if (LoadSpecJson(TEXT("buildings.json"), BldRoot))
    {
        ++FilesApplied;
        const TSharedPtr<FJsonObject> Structs = JObj(BldRoot, TEXT("structures"));
        const TSharedPtr<FJsonObject> ByNation = JObj(BldRoot, TEXT("byNation"));
        if (ByNation.IsValid())
        {
            for (const auto& NatKV : ByNation->Values)
            {
                FWW3FactionDef* F = Factions.Find(FName(*NatKV.Key));
                const TSharedPtr<FJsonObject> NBlds = NatKV.Value.IsValid() ? NatKV.Value->AsObject() : nullptr;
                if (!F || !NBlds.IsValid()) continue;

                for (const auto& BKV : NBlds->Values)
                {
                    const FName BKey(*BKV.Key);
                    const TSharedPtr<FJsonObject> BO = BKV.Value.IsValid() ? BKV.Value->AsObject() : nullptr;
                    if (BKey.IsNone() || !BO.IsValid()) continue;

                    const TSharedPtr<FJsonObject> BaseStruct = Structs.IsValid() ? JObj(Structs, *BKV.Key) : nullptr;
                    const TSharedPtr<FJsonObject> BattleObj = JObj(BO, TEXT("battle"));
                    const TSharedPtr<FJsonObject> EncObj = JObj(BO, TEXT("encyclopedia"));
                    const TSharedPtr<FJsonObject> StatObj = BattleObj.IsValid() ? BattleObj : EncObj;

                    FWW3EntityDef& B = F->Buildings.FindOrAdd(BKey);
                    B.Key = BKey;
                    B.Category = EWW3Category::Building;
                    B.Cls = TEXT("building");
                    B.Armor = TEXT("bld");

                    bool bAllowed = JBool(BO, TEXT("allowedInBattle"), true);
                    if (F->bNoAir && BKey == TEXT("airfield")) bAllowed = false;
                    if (F->bNoShip && (BKey == TEXT("shipyard") || BKey == TEXT("coast"))) bAllowed = false;
                    if (!F->bTunnels && BKey == TEXT("tunnel")) bAllowed = false;
                    if (!F->bMountainFortress && BKey == TEXT("fort")) bAllowed = false;
                    B.bAllowedInBattle = bAllowed;

                    if (StatObj.IsValid())
                    {
                        const FString BName = JStr(StatObj, TEXT("name"));
                        if (!BName.IsEmpty()) B.Name = BName;
                        B.CostFunds = static_cast<int32>(JNum(StatObj, TEXT("cost"), B.CostFunds));
                        B.HP = static_cast<float>(JNum(StatObj, TEXT("hp"), B.HP));
                        B.Footprint = static_cast<float>(JNum(StatObj, TEXT("size"), B.Footprint));
                        B.BuildTimeSec = static_cast<float>(JNum(StatObj, TEXT("time"), B.BuildTimeSec));
                        const FString ReqStr = JStr(StatObj, TEXT("req"));
                        B.Requires = ReqStr.IsEmpty() ? NAME_None : FName(*ReqStr);

                        const float BDmg = static_cast<float>(JNum(StatObj, TEXT("dmg"), 0.0));
                        const float BRng = static_cast<float>(JNum(StatObj, TEXT("rng"), 0.0));
                        const float BRof = static_cast<float>(JNum(StatObj, TEXT("rof"), 0.0));
                        if (BDmg > 0.f)
                        {
                            B.Weapon.Damage = BDmg;
                            B.Weapon.Range = (BRng > 0.f) ? BRng : B.Weapon.Range;
                            B.Weapon.CooldownSec = (BRof > 0.f) ? BRof : FMath::Max(0.25f, B.Weapon.CooldownSec);
                            B.bNoAttack = false;
                        }
                    }

                    if (BaseStruct.IsValid())
                    {
                        if (const TSharedPtr<FJsonObject> BaseWep = JObj(BaseStruct, TEXT("weapon")))
                        {
                            const FString WType = JStr(BaseWep, TEXT("wpn"));
                            if (!WType.IsEmpty()) B.Weapon.Type = FName(*WType);
                            B.Weapon.AntiAir = static_cast<int32>(JNum(BaseWep, TEXT("aa"), B.Weapon.AntiAir));
                            if (B.Weapon.Damage <= 0.f)
                            {
                                B.Weapon.Damage = static_cast<float>(JNum(BaseWep, TEXT("dmg"), 0.0));
                                B.Weapon.Range = static_cast<float>(JNum(BaseWep, TEXT("rng"), 0.0));
                                B.Weapon.CooldownSec = FMath::Max(0.25f, static_cast<float>(JNum(BaseWep, TEXT("rof"), 1.0)));
                                B.bNoAttack = (B.Weapon.Damage <= 0.f);
                            }
                        }
                    }

                    const int32 PM = static_cast<int32>(JNum(BO, TEXT("powerMake"), 0.0));
                    const int32 PU = static_cast<int32>(JNum(BO, TEXT("powerUse"), 0.0));
                    B.PowerDelta = (PM > 0) ? PM : -PU;

                    // Canonical Battle uplink override ($5000 / 40s / 360s / req airfield or factory for noAir)
                    if (BKey == TEXT("uplink"))
                    {
                        B.CostFunds = 5000;
                        B.BuildTimeSec = 40.f;
                        B.Requires = F->bNoAir ? FName(TEXT("factory")) : FName(TEXT("airfield"));
                        B.PowerDelta = -20;
                        B.TechTier = 3;
                    }
                    else if (BKey == TEXT("fort"))
                    {
                        B.bMountainFortress = true;
                        B.bTunnelNetwork = true;
                        B.TechTier = 3;
                        if (F->bShiaCheapForts && B.CostFunds >= 2400)
                        {
                            B.CostFunds = FMath::RoundToInt(static_cast<float>(B.CostFunds) * 0.6f);
                        }
                    }
                    else if (BKey == TEXT("tunnel"))
                    {
                        B.bTunnelNetwork = true;
                    }
                    else if (BKey == TEXT("bunker"))
                    {
                        B.TechTier = 1;
                    }

                    if (const TArray<TSharedPtr<FJsonValue>>* ProdArr = JArr(BO, TEXT("produces")))
                    {
                        if (ProdArr->Num() > 0)
                        {
                            B.Produces.Reset();
                            for (const TSharedPtr<FJsonValue>& PV : *ProdArr)
                            {
                                if (PV.IsValid()) B.Produces.AddUnique(FName(*PV->AsString()));
                            }
                        }
                    }
                    if (BKey == TEXT("hq"))
                    {
                        B.Produces.AddUnique(TEXT("dozer"));
                        B.Produces.AddUnique(TEXT("harv"));
                    }

                    if (B.MeshKey.IsEmpty() || B.MeshKey.Contains(TEXT("ImportedFromBrowser"), ESearchCase::IgnoreCase))
                    {
                        B.MeshKey = (BKey == TEXT("bunker"))
                            ? FString(TEXT("/Game/Assets/Cycle9/SM_WW3_Def_AutocannonBunker_HD"))
                            : FWW3FactionVisualRegistry::ResolveBuildingMeshPath(F->Key, BKey);
                    }
                }
            }
        }
    }

    // 4. units.json -> weaponVsArmor + full 22-nation Dec-25 live unit stats, speeds, ammo, limits & rosters
    TSharedPtr<FJsonObject> UnitsRoot;
    if (LoadSpecJson(TEXT("units.json"), UnitsRoot))
    {
        ++FilesApplied;

        if (const TSharedPtr<FJsonObject> WvA = JObj(UnitsRoot, TEXT("weaponVsArmor")))
        {
            for (const auto& W : WvA->Values)
            {
                const TSharedPtr<FJsonObject> Row = W.Value.IsValid() ? W.Value->AsObject() : nullptr;
                if (!Row.IsValid()) continue;
                const FName WepName(*W.Key);
                const uint8 WIdx = MapWeaponToLUTIndex(WepName);
                for (const auto& A : Row->Values)
                {
                    const float Mult = static_cast<float>(A.Value->AsNumber());
                    DamageMatrix.Add(FString(*W.Key) + TEXT("|") + FString(*A.Key), Mult);
                    const uint8 AIdx = MapArmorToLUTIndex(FName(*A.Key));
                    if (WIdx < DamageLUTWeaponCount && AIdx < DamageLUTArmorCount)
                    {
                        DamageMultLUT[WIdx][AIdx] = Mult;
                    }
                    else
                    {
                        bHasExtraDamageMatrixKeys = true;
                    }
                }
            }
        }

        if (const TSharedPtr<FJsonObject> NatMap = JObj(UnitsRoot, TEXT("nations")))
        {
            for (const auto& NatKV : NatMap->Values)
            {
                FWW3FactionDef* F = Factions.Find(FName(*NatKV.Key));
                const TSharedPtr<FJsonObject> NObj = NatKV.Value.IsValid() ? NatKV.Value->AsObject() : nullptr;
                if (!F || !NObj.IsValid()) continue;

                if (const TSharedPtr<FJsonObject> UMap = JObj(NObj, TEXT("units")))
                {
                    TSet<FName> LiveUnitKeys;
                    LiveUnitKeys.Reserve(UMap->Values.Num());
                    for (const auto& UKV : UMap->Values)
                    {
                        const FName UKey(*UKV.Key);
                        const TSharedPtr<FJsonObject> UO = UKV.Value.IsValid() ? UKV.Value->AsObject() : nullptr;
                        if (UKey.IsNone() || !UO.IsValid()) continue;
                        LiveUnitKeys.Add(UKey);

                        const bool bExisted = F->Units.Contains(UKey);
                        FWW3EntityDef& U = F->Units.FindOrAdd(UKey);
                        U.Key = UKey;

                        const FString DName = JStr(UO, TEXT("displayName"), JStr(UO, TEXT("name")));
                        if (!DName.IsEmpty()) U.Name = DName;

                        const FString CatStr = JStr(UO, TEXT("category"));
                        const FString DomStr = JStr(UO, TEXT("domain"));
                        if (!CatStr.IsEmpty() || !DomStr.IsEmpty())
                        {
                            U.Category = ParseSpecCategory(CatStr, DomStr);
                        }
                        const FString ClsStr = JStr(UO, TEXT("class"));
                        if (!ClsStr.IsEmpty()) U.Cls = FName(*ClsStr);
                        const FString ProdAt = JStr(UO, TEXT("productionBuilding"));
                        if (!ProdAt.IsEmpty()) U.ProducedAt = FName(*ProdAt);

                        const TSharedPtr<FJsonObject> Res = JObj(UO, TEXT("resolved"));
                        const TSharedPtr<FJsonObject> Raw = JObj(UO, TEXT("raw"));
                        const TSharedPtr<FJsonObject> Stat = Res.IsValid() ? Res : Raw;
                        if (Stat.IsValid())
                        {
                            U.CostFunds = static_cast<int32>(JNum(Stat, TEXT("cost"), U.CostFunds));
                            const double TrainT = JNum(Stat, TEXT("battleTrainTime"), JNum(Stat, TEXT("time"), U.BuildTimeSec));
                            if (TrainT > 0.0) U.BuildTimeSec = static_cast<float>(TrainT);
                            U.HP = FMath::Max(1.f, static_cast<float>(JNum(Stat, TEXT("hp"), U.HP)));
                            const FString ArmStr = JStr(Stat, TEXT("armor"));
                            if (!ArmStr.IsEmpty()) U.Armor = FName(*ArmStr);
                            U.Speed = static_cast<float>(JNum(Stat, TEXT("spd"), U.Speed));
                            U.Radius = FMath::Max(4.f, static_cast<float>(JNum(Stat, TEXT("radius"), U.Radius)));
                            U.MinRange = static_cast<float>(JNum(Stat, TEXT("minr"), U.MinRange));
                        }

                        if (const TSharedPtr<FJsonObject> Wep = JObj(UO, TEXT("weapon")))
                        {
                            const FString WType = JStr(Wep, TEXT("type"));
                            if (!WType.IsEmpty()) U.Weapon.Type = FName(*WType);
                            U.Weapon.Damage = static_cast<float>(JNum(Wep, TEXT("dmgPerShot"), U.Weapon.Damage));
                            U.Weapon.CooldownSec = FMath::Max(0.12f, static_cast<float>(JNum(Wep, TEXT("cooldownSec"), U.Weapon.CooldownSec)));
                            U.Weapon.Range = static_cast<float>(JNum(Wep, TEXT("range"), U.Weapon.Range));
                            U.Weapon.Splash = static_cast<float>(JNum(Wep, TEXT("blastRadius"), U.Weapon.Splash));
                            U.Weapon.AntiAir = static_cast<int32>(JNum(Wep, TEXT("targetsAirLevel"), U.Weapon.AntiAir));
                            U.MinRange = FMath::Max(U.MinRange, static_cast<float>(JNum(Wep, TEXT("minRange"), 0.0)));
                        }

                        if (const TSharedPtr<FJsonObject> AmmoObj = JObj(UO, TEXT("ammo")))
                        {
                            const int32 ExplicitCap = static_cast<int32>(JNum(AmmoObj, TEXT("explicitAmCap"), 0.0));
                            const int32 MagCap = static_cast<int32>(JNum(AmmoObj, TEXT("magazineCap"), 0.0));
                            if (ExplicitCap > 0) U.MaxAmmo = ExplicitCap;
                            else if (MagCap > 0) U.MaxAmmo = MagCap;
                        }

                        if (const TSharedPtr<FJsonObject> Pre = JObj(UO, TEXT("prerequisites")))
                        {
                            U.GeneralRankGate = static_cast<int32>(JNum(Pre, TEXT("generalRankGate"), 0.0));
                            U.UnitLimit = static_cast<int32>(JNum(Pre, TEXT("limit"), 0.0));
                            U.bOnePerMatchPermanent = JBool(Pre, TEXT("onePerMatchPermanent"), false);
                            bool bAllowed = !JBool(Pre, TEXT("disabledInTerritorialBattle"), false);
                            if (F->bNoAir && U.Category == EWW3Category::Aircraft && U.ProducedAt == TEXT("airfield")) bAllowed = false;
                            if (F->bNoShip && U.Category == EWW3Category::Naval) bAllowed = false;
                            U.bAllowedInBattle = bAllowed;
                        }

                        if (const TSharedPtr<FJsonObject> Tr = JObj(UO, TEXT("specialTraits")))
                        {
                            U.bNoAttack = JBool(Tr, TEXT("noAttack"), U.Weapon.Damage <= 0.f);
                            const FString UKeyL = UKey.ToString().ToLower();
                            U.bStealth = JBool(Tr, TEXT("stealth"), U.bStealth)
                                || JBool(Tr, TEXT("spy"), false)
                                || JBool(Tr, TEXT("sub"), false)
                                || (UKey == TEXT("spy"))
                                || (UKey == TEXT("sub"))
                                || (UKey == TEXT("hero"))
                                || UKeyL.Contains(TEXT("snip"));
                            U.bSpy = JBool(Tr, TEXT("spy"), U.bSpy);
                            U.bSubmarine = JBool(Tr, TEXT("sub"), U.bSubmarine);
                            U.bAircraftCarrier = JBool(Tr, TEXT("carrier"), U.bAircraftCarrier);
                            U.bDroneCarrier = U.bDroneCarrier || (UKey == TEXT("dcarrier")) || (UKey == TEXT("drone_carrier"));
                            U.bEWJammer = U.bEWJammer || (JNum(Tr, TEXT("jamRange"), 0.0) > 0.0) || (UKey == TEXT("ew"));
                            U.bIronDome = U.bIronDome || (JNum(Tr, TEXT("interceptRange"), 0.0) > 0.0) || (UKey == TEXT("idome"));
                            U.TransportCapacity = static_cast<int32>(JNum(Tr, TEXT("transportCap"), U.TransportCapacity));
                            U.bCarryVehicles = JBool(Tr, TEXT("carryVeh"), U.bCarryVehicles);
                            U.bHasSmoke = JBool(Tr, TEXT("hasSmoke"), U.bHasSmoke);
                        }

                        if (UKey == TEXT("cleric") || (!F->HeroUnitKey.IsNone() && UKey == F->HeroUnitKey))
                        {
                            U.bLeader = true;
                            U.bForceCommander = true;
                            U.bSingleModelSquad = true;
                        }
                        if (U.bSpy)
                        {
                            U.bLeader = false;
                            U.bForceCommander = false;
                            U.bSingleModelSquad = true;
                        }

                        if (!bExisted)
                        {
                            const bool bTier3 = (UKey == TEXT("overlord") || UKey == TEXT("ac130") || UKey == TEXT("c17")
                                || UKey == TEXT("carrier") || UKey == TEXT("jet") || UKey == TEXT("super_tank") || UKey == TEXT("gunship"));
                            const bool bTier2 = (UKey == TEXT("tank") || UKey == TEXT("arty") || UKey == TEXT("aa")
                                || UKey == TEXT("dcarrier") || UKey == TEXT("uav") || UKey == TEXT("heli") || UKey == TEXT("heavylift")
                                || UKey == TEXT("ew") || UKey == TEXT("idome") || UKey == TEXT("sub") || UKey == TEXT("ship"));
                            U.TechTier = bTier3 ? 3 : (bTier2 ? 2 : 1);
                        }

                        if (U.MeshKey.IsEmpty() || U.MeshKey.Contains(TEXT("ImportedFromBrowser"), ESearchCase::IgnoreCase))
                        {
                            FString Rep = FWW3FactionVisualRegistry::ResolveUnitReplacementMeshPath(FString(), F->Key, UKey);
                            if (Rep.IsEmpty())
                            {
                                if (U.Category == EWW3Category::Infantry)
                                {
                                    Rep = FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(
                                        FWW3FactionVisualRegistry::ResolveInfantryRole(UKey, U.Cls, U.bLeader, U.bForceCommander));
                                }
                                else if (U.Category == EWW3Category::Aircraft)
                                {
                                    Rep = (U.Cls == TEXT("heli") || UKey == TEXT("heli"))
                                        ? TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_Gunship_HD")
                                        : TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_StealthJet_HD");
                                }
                                else if (U.Category == EWW3Category::Naval)
                                {
                                    Rep = (UKey == TEXT("carrier"))
                                        ? TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_Carrier_HD")
                                        : ((UKey == TEXT("boat") || UKey == TEXT("fast") || UKey == TEXT("lander"))
                                            ? TEXT("/Game/Assets/Units/SM_WW3_Unit_Gunboat")
                                            : TEXT("/Game/Assets/Units/SM_WW3_Unit_Frigate"));
                                }
                                else
                                {
                                    Rep = (U.Cls == TEXT("ammot") || UKey == TEXT("ammot") || U.Cls == TEXT("harv"))
                                        ? TEXT("/Game/Assets/Cycle6/SM_WW3_Unit_HEMTT_Supply_HD")
                                        : ((U.Cls == TEXT("apc") || UKey == TEXT("apc"))
                                            ? TEXT("/Game/Assets/Cycle5/SM_WW3_Unit_IFV_HD")
                                            : TEXT("/Game/Assets/Units/SM_WW3_Unit_HeavyMBT"));
                                }
                            }
                            U.MeshKey = Rep;
                        }
                    }
                    // Hide legacy manifest unit keys absent from the canonical Dec-25 live spec (e.g. stale "hero")
                    for (TPair<FName, FWW3EntityDef>& OldKV : F->Units)
                    {
                        if (!LiveUnitKeys.Contains(OldKV.Key) && OldKV.Key != TEXT("dozer") && OldKV.Key != TEXT("harv"))
                        {
                            OldKV.Value.bAllowedInBattle = false;
                        }
                    }
                }

                if (const TSharedPtr<FJsonObject> Roster = JObj(NObj, TEXT("rosterByBuilding")))
                {
                    for (const auto& RKV : Roster->Values)
                    {
                        const FName BKey(*RKV.Key);
                        FWW3EntityDef* Bld = F->Buildings.Find(BKey);
                        const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
                        if (!Bld || !RKV.Value.IsValid() || !RKV.Value->TryGetArray(Arr) || !Arr) continue;
                        Bld->Produces.Reset();
                        for (const TSharedPtr<FJsonValue>& UV : *Arr)
                        {
                            if (UV.IsValid()) Bld->Produces.AddUnique(FName(*UV->AsString()));
                        }
                        if (BKey == TEXT("hq"))
                        {
                            Bld->Produces.AddUnique(TEXT("dozer"));
                            Bld->Produces.AddUnique(TEXT("harv"));
                        }
                    }
                }
            }
        }
    }

    return FilesApplied > 0;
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
        F.Morale.Key = (i == 0) ? TEXT("zeal") : TEXT("prof");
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
    if (const FWW3WeatherDef* ClearW = WeatherKinds.Find(TEXT("clear")))
    {
        CurrentWeather = *ClearW;
    }
    else
    {
        TArray<FName> WKeys;
        WeatherKinds.GetKeys(WKeys);
        WKeys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
        CurrentWeather = WeatherKinds[WKeys[0]];
    }

    // Consume match configuration passed from L_MainMenu via UWW3GameInstance
    const bool bLegacyMaps = UWW3CuratedMapConfig::ShouldUseLegacyMaps();
    if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
    {
        if (GI->PendingMatch.bConfigured)
        {
            if (GI->PendingMatch.ModeIndex == 1 && UWW3FeatureGate::IsVisible(TEXT("TestRange")))      MatchMode = EWW3MatchMode::TestRange;
            else if (GI->PendingMatch.ModeIndex == 2 && UWW3FeatureGate::IsVisible(TEXT("Missions")))  MatchMode = EWW3MatchMode::Mission;
            else if (GI->PendingMatch.ModeIndex == 3 && UWW3FeatureGate::IsVisible(TEXT("Tutorial")))  MatchMode = EWW3MatchMode::Tutorial;
            else                                                                                       MatchMode = EWW3MatchMode::Battle;

            if (Factions.Contains(GI->PendingMatch.PlayerFaction)) PlayerFaction = GI->PendingMatch.PlayerFaction;
            if (Factions.Contains(GI->PendingMatch.EnemyFaction))  EnemyFaction = GI->PendingMatch.EnemyFaction;
            if (bLegacyMaps && Maps.IsValidIndex(GI->PendingMatch.MapIndex))
            {
                SelectedMapIndex = GI->PendingMatch.MapIndex;
            }
            else if (!bLegacyMaps)
            {
                TArray<FWW3CuratedMapEntry> Curated;
                UWW3CuratedMapConfig::GetVisibleCuratedMaps(Curated);
                if (Curated.IsValidIndex(GI->PendingMatch.MapIndex))
                {
                    const FName CuratedId = Curated[GI->PendingMatch.MapIndex].Id;
                    for (int32 mi = 0; mi < Maps.Num(); ++mi)
                    {
                        if (Maps[mi].Id == CuratedId)
                        {
                            SelectedMapIndex = mi;
                            break;
                        }
                    }
                }
            }

            AIDifficulty = FMath::Clamp(GI->PendingMatch.Difficulty, 0, 3);
            SelectedAIStyle = GI->PendingMatch.AIStyle;
            SelectedConditionIndex = GI->PendingMatch.ConditionIndex;
            SelectedSeasonIndex = GI->PendingMatch.SeasonIndex;
            SelectedPlayerCountMode = UWW3FeatureGate::IsVisible(TEXT("TeamSizes")) ? GI->PendingMatch.PlayerCountMode : 0;
            MassUnitsPerSide = FMath::Clamp(GI->PendingMatch.MassUnitsPerSide, 48, 500);
            ActiveMissionIndex = FMath::Clamp(GI->PendingMatch.MissionIndex, 0, NumScriptedMissions - 1);
            bFogOfWarEnabled = GI->PendingMatch.bFogOfWar;
            UE_LOG(LogTemp, Display, TEXT("WW3_MATCH_CONFIG_APPLIED: Mode=%d Player=%s Enemy=%s Map=%d Diff=%d Mass=%d FoW=%d"),
                GI->PendingMatch.ModeIndex, *PlayerFaction.ToString(), *EnemyFaction.ToString(), SelectedMapIndex, AIDifficulty, MassUnitsPerSide, bFogOfWarEnabled ? 1 : 0);
        }
    }

    // Allow headless P8 map fairness runner & live DX12 showcase to target any manifest/curated map by Id directly
    {
        FString TargetMapIdStr;
        if (!WW3DebugCli::Value(TEXT("WW3FairnessMap="), TargetMapIdStr) || TargetMapIdStr.IsEmpty())
        {
            WW3DebugCli::Value(TEXT("WW3Map="), TargetMapIdStr);
        }
        if (!TargetMapIdStr.IsEmpty())
        {
            const FName TargetId(*TargetMapIdStr.TrimStartAndEnd());
            for (int32 mi = 0; mi < Maps.Num(); ++mi)
            {
                if (Maps[mi].Id == TargetId)
                {
                    SelectedMapIndex = mi;
                    break;
                }
            }
        }
    }

    // WW3_Main starts in live match mode (L_MainMenu handles boot-to-main-menu); Esc opens Pause Menu anytime.
    bInMainMenu = false;
    int32 MenuFlag = 0;
    if (WW3DebugCli::Value(TEXT("WW3Menu="), MenuFlag)) bInMainMenu = (MenuFlag != 0);
}

void AWW3GameMode::BeginPlay()
{
    Super::BeginPlay();
    bHeadlessBenchmarkMode = !FApp::CanEverRender()
        || IsRunningCommandlet()
        || IsRunningDedicatedServer()
        || FParse::Param(FCommandLine::Get(), TEXT("NullRHI"))
        || WW3DebugCli::Param(TEXT("WW3StressTest500"));
    // Suppress noisy UE viewport warnings ("LIGHTING NEEDS TO BE REBUILT" etc.) for clean CoH3 presentation
    if (GEngine)
    {
        GEngine->bEnableOnScreenDebugMessages = false;
    }
    MaxPopCap = GetTeamPopCap(0);
    MaxUnitsPerTeam = MaxPopCap;
    SetupEnvironment();
    SetupMatch();

    if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
    {
        if (!GI->PendingMatch.LoadSlotName.IsEmpty())
        {
            const FString SlotToLoad = GI->PendingMatch.LoadSlotName;
            GI->PendingMatch.LoadSlotName.Reset();
            LoadBattleFromSlot(SlotToLoad);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3StressTest500")))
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
        if (WW3DebugCli::Param(TEXT("WW3StressExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave2")))
    {
        RunWave2SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave3")))
    {
        RunWave3SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave4")))
    {
        RunWave4SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave5")))
    {
        RunWave5SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave6")))
    {
        RunWave6SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyP4")))
    {
        RunP4CombatParitySelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyRealism")))
    {
        RunRealismSelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyP9")))
    {
        WW3RunSaveLoadRoundTripSelfTest(this);
    }

    {
        FString FairnessMapId;
        if (WW3DebugCli::Value(TEXT("WW3FairnessMap="), FairnessMapId) && !FairnessMapId.IsEmpty())
        {
            int32 FairnessTicks = 600;
            WW3DebugCli::Value(TEXT("WW3FairnessTicks="), FairnessTicks);
            WW3RunMapFairnessSelfTest(this, FairnessMapId.TrimStartAndEnd(), FairnessTicks);
        }
    }
}

void AWW3GameMode::SetupEnvironment()
{
    UWorld* W = GetWorld();
    if (!W) return;
    DetectAndCacheAuthoredMap(nullptr);
    Sun = nullptr;
    Fog = nullptr;
    SkyLightActor = nullptr;
    SkyAtmosphereActor = nullptr;
    MasterPPVActor = nullptr;
    APostProcessVolume* MasterPPV = nullptr;
    for (TActorIterator<ADirectionalLight> It(W); It; ++It)
    {
        if (!Sun) Sun = *It;
        FString Lbl = It->GetName();
#if WITH_EDITOR
        Lbl += TEXT(" ") + It->GetActorLabel();
#endif
        if (Lbl.Contains(TEXT("WW3_Sun_DirectionalLight"))) { Sun = *It; break; }
    }
    for (TActorIterator<AExponentialHeightFog> It(W); It; ++It) { Fog = *It; break; }
    for (TActorIterator<ASkyLight> It(W); It; ++It) { SkyLightActor = *It; break; }
    for (TActorIterator<ASkyAtmosphere> It(W); It; ++It) { SkyAtmosphereActor = *It; break; }
    for (TActorIterator<APostProcessVolume> It(W); It; ++It)
    {
        if (!MasterPPV || It->bUnbound) MasterPPV = *It;
        FString Lbl = It->GetName();
#if WITH_EDITOR
        Lbl += TEXT(" ") + It->GetActorLabel();
#endif
        if (Lbl.Contains(TEXT("WW3_Master_PostProcessVolume"))) { MasterPPV = *It; break; }
    }
    MasterPPVActor = MasterPPV;

    // Preserve hand-authored level lighting/post-process when loading an authored map under default Day/Clear conditions.
    // Computed BEFORE any Sun / SkyLight / MasterPPV / Fog mutation so L_DesertStorm's desaturated 0.74 CoH grade & soft shadows are untouched!
    const bool bPreserveAuthoredLighting = bIsAuthoredMap && (Sun != nullptr || MasterPPV != nullptr)
        && (SelectedConditionIndex == 1 || SelectedConditionIndex == 0);

    // SelectedConditionIndex: 0=Random, 1=Day, 2=Dusk, 3=Night, 4=Live day, 5=Rain, 6=Sandstorm, 7=Snow
    ActiveConditionIndex = bPreserveAuthoredLighting
        ? 1
        : ((SelectedConditionIndex == 0) ? SimRandInt(W, 1, 7) : FMath::Clamp(SelectedConditionIndex, 1, 7));
    bLiveDayCycleEnabled = !bPreserveAuthoredLighting && (ActiveConditionIndex == 4);

    auto PickWeather = [&](FName Key)
    {
        if (const FWW3WeatherDef* Found = WeatherKinds.Find(Key))
        {
            CurrentWeather = *Found;
        }
        else if (const FWW3WeatherDef* ClearW = WeatherKinds.Find(TEXT("clear")))
        {
            CurrentWeather = *ClearW;
        }
        else
        {
            CurrentWeather = FWW3WeatherDef();
            CurrentWeather.Key = Key;
            CurrentWeather.Name = Key.ToString();
        }
    };

    switch (ActiveConditionIndex)
    {
    case 2: // Dusk
        TimeOfDayHours = 18.25f;
        PickWeather(TEXT("clear"));
        break;
    case 3: // Night
        TimeOfDayHours = 23.0f;
        PickWeather(TEXT("clear"));
        break;
    case 4: // Live day (starts at dramatic golden hour, slowly advances)
        TimeOfDayHours = 16.25f;
        PickWeather(TEXT("clear"));
        break;
    case 5: // Rain
        TimeOfDayHours = 14.5f;
        PickWeather(TEXT("rain"));
        break;
    case 6: // Sandstorm
        TimeOfDayHours = 15.5f;
        PickWeather(TEXT("sandstorm"));
        break;
    case 7: // Snow
        TimeOfDayHours = 12.5f;
        PickWeather(TEXT("snow"));
        break;
    case 1: // Day (Golden Hour)
    default:
        TimeOfDayHours = 16.25f;
        PickWeather(TEXT("clear"));
        break;
    }

    bHasAppliedSunRot = false;
    SunUpdateAccum = 0.f;
    if (!bPreserveAuthoredLighting)
    {
        if (Sun)
        {
            if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
            {
                DLC->SetMobility(EComponentMobility::Movable);
                DLC->SetAtmosphereSunLight(true);
                DLC->bUseTemperature = true;
                // Subtle cinematic golden-hour light shafts (god rays) & crisp contact shadows
                DLC->SetEnableLightShaftOcclusion(true);
                DLC->SetOcclusionMaskDarkness(0.25f);
                DLC->SetEnableLightShaftBloom(true);
                DLC->SetBloomScale(0.16f);
                DLC->SetBloomThreshold(2.0f);
                DLC->ContactShadowLength = 0.10f;
                DLC->MarkRenderStateDirty();
            }
        }
        if (SkyLightActor)
        {
            if (USkyLightComponent* SLC = SkyLightActor->GetLightComponent())
            {
                if (SLC->Mobility == EComponentMobility::Static)
                {
                    SLC->SetMobility(EComponentMobility::Movable);
                }
                SLC->SetRealTimeCapture(true);
            }
        }
        if (MasterPPV)
        {
            FPostProcessSettings& PP = MasterPPV->Settings;
            PP.bOverride_FilmSlope = true;
            PP.FilmSlope = 0.88f;
            PP.bOverride_FilmToe = true;
            PP.FilmToe = 0.55f;
            PP.bOverride_VignetteIntensity = true;
            PP.VignetteIntensity = 0.18f;
            PP.bOverride_BloomIntensity = true;
            PP.BloomIntensity = 0.16f;
            PP.bOverride_AmbientOcclusionIntensity = true;
            PP.AmbientOcclusionIntensity = 0.72f;
            PP.bOverride_AmbientOcclusionRadius = true;
            PP.AmbientOcclusionRadius = 150.f;
            PP.bOverride_ColorSaturation = true;
            PP.ColorSaturation = FVector4(1.08, 1.08, 1.08, 1.0);
            PP.bOverride_ColorContrast = true;
            PP.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);
        }
        if (Fog)
        {
            if (UExponentialHeightFogComponent* FC = Fog->GetComponent())
            {
                FC->SetMobility(EComponentMobility::Movable);
            }
        }
        ApplyConditionAndWeatherVisuals(true);
    }

    if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
    {
        PhysSys->SetWeatherWind(CurrentWeather.Key);
    }
}

void AWW3GameMode::ApplyConditionAndWeatherVisuals(bool bForceSunUpdate)
{
    // Never overwrite hand-authored map lighting/post-process/fog under default Day/Clear conditions
    const bool bDefaultClearWx = (CurrentWeather.Key.IsNone() || CurrentWeather.Key == TEXT("clear"));
    if (bIsAuthoredMap && (Sun != nullptr || MasterPPVActor != nullptr)
        && (SelectedConditionIndex == 1 || SelectedConditionIndex == 0)
        && !bLiveDayCycleEnabled && ActiveConditionIndex == 1 && bDefaultClearWx)
    {
        return;
    }

    const bool bIsDusk = (ActiveConditionIndex == 2) || (bLiveDayCycleEnabled && ((TimeOfDayHours >= 17.4f && TimeOfDayHours < 20.2f) || (TimeOfDayHours >= 5.5f && TimeOfDayHours < 7.5f)));
    const bool bIsNight = (ActiveConditionIndex == 3) || (bLiveDayCycleEnabled && (TimeOfDayHours >= 20.2f || TimeOfDayHours < 5.5f));
    const FName ActiveConditionKey = bIsNight ? TEXT("night") : (bIsDusk ? TEXT("dusk") : TEXT("day"));
    const FName CurrentWeatherKey = CurrentWeather.Key;

    // Single authoritative Wave 4 lighting & bounded Histogram exposure preset
    const FWW3LightingPreset Preset = FWW3LightingPreset::ForTimeAndWeather(ActiveConditionKey, CurrentWeatherKey);
    const bool bClearWeather = (CurrentWeatherKey.IsNone() || CurrentWeatherKey == TEXT("clear"));
    const bool bUseTheaterAtmo = ActiveTheaterAtmo.bValid && !bIsNight && !bIsDusk && bClearWeather;

    float DesiredPitch = bUseTheaterAtmo ? ActiveTheaterAtmo.SunPitchDeg : Preset.SunPitchDeg;
    float DesiredYaw = bUseTheaterAtmo ? ActiveTheaterAtmo.SunYawDeg : Preset.SunYawDeg;
    float DesiredLux = bUseTheaterAtmo ? ActiveTheaterAtmo.SunIntensityLux : Preset.SunIntensityLux;
    float DesiredTempK = bUseTheaterAtmo ? 6500.f : Preset.SunTempK;
    FLinearColor DesiredSunColor = bUseTheaterAtmo ? ActiveTheaterAtmo.SunColor : FLinearColor::White;
    float DesiredFog = bUseTheaterAtmo ? ActiveTheaterAtmo.FogDensity : Preset.FogDensity;
    float DesiredFogStart = bUseTheaterAtmo ? ActiveTheaterAtmo.FogStartDistance : 3600.f;
    FLinearColor DesiredFogTint = bUseTheaterAtmo ? ActiveTheaterAtmo.FogInscattering : Preset.FogInscattering;
    FLinearColor DesiredSkyTint = bUseTheaterAtmo ? ActiveTheaterAtmo.SkyLightTint : FLinearColor::White;
    float DesiredSkyIntensity = bUseTheaterAtmo ? ActiveTheaterAtmo.SkyLightIntensity : Preset.SkyLightIntensity;

    if (bLiveDayCycleEnabled && !bIsNight && !bIsDusk)
    {
        const float DayFrac = FMath::Clamp((TimeOfDayHours - 6.f) / 12.f, 0.f, 1.f);
        DesiredPitch = -FMath::Lerp(16.f, 40.f, FMath::Sin(DayFrac * PI));
        DesiredYaw = FMath::Lerp(-64.f, 38.f, DayFrac);
        const float PeakLux = bUseTheaterAtmo ? ActiveTheaterAtmo.SunIntensityLux : Preset.SunIntensityLux;
        DesiredLux = FMath::Lerp(PeakLux * 0.68f, PeakLux, FMath::Sin(DayFrac * PI));
        if (!bUseTheaterAtmo)
        {
            DesiredTempK = FMath::Lerp(4300.f, Preset.SunTempK, FMath::Sin(DayFrac * PI));
        }
    }
    else if (CurrentWeatherKey == TEXT("snow") && !bIsNight)
    {
        DesiredLux *= 0.82f;
        DesiredTempK = 7000.f;
        DesiredSunColor = FLinearColor(1.0f, 0.97f, 0.94f, 1.f);
        DesiredFog = FMath::Max(DesiredFog, 0.0062f);
        DesiredFogTint = FLinearColor(0.62f, 0.72f, 0.85f, 1.f);
    }

    BaseSunIntensity = DesiredLux;
    BaseFogDensity = DesiredFog;

    if (Sun)
    {
        const FRotator DesiredRot(DesiredPitch, DesiredYaw, 0.f);
        const float AngDelta = FMath::Abs(DesiredRot.Pitch - LastAppliedSunRot.Pitch) + FMath::Abs(DesiredRot.Yaw - LastAppliedSunRot.Yaw);
        // Prevent per-frame VSM cache invalidation: only rotate Sun when forced, >= 0.5 deg moved, or 3s elapsed with real movement
        if (bForceSunUpdate || !bHasAppliedSunRot || AngDelta >= 0.5f || (SunUpdateAccum >= 3.0f && AngDelta >= 0.05f))
        {
            Sun->SetActorRotation(DesiredRot);
            LastAppliedSunRot = DesiredRot;
            bHasAppliedSunRot = true;
            SunUpdateAccum = 0.f;
        }
        if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
        {
            DLC->SetLightColor(DesiredSunColor);
            DLC->bUseTemperature = true;
            DLC->SetTemperature(DesiredTempK);
            DLC->SetIntensity(DesiredLux);
        }
    }
    if (Fog)
    {
        if (UExponentialHeightFogComponent* FC = Fog->GetComponent())
        {
            FC->SetFogDensity(DesiredFog);
            FC->SetFogInscatteringColor(DesiredFogTint);
            FC->SetStartDistance(DesiredFogStart);
        }
    }
    if (SkyLightActor)
    {
        if (USkyLightComponent* SLC = SkyLightActor->GetLightComponent())
        {
            SLC->SetLightColor(DesiredSkyTint);
            SLC->SetIntensity(DesiredSkyIntensity);
            SLC->SetRealTimeCapture(Preset.bSkyLightRealTimeCapture);
        }
    }

    // Dynamic SkyAtmosphere Rayleigh/Multi-Scattering/Mie modulation per theater biome & weather!
    ASkyAtmosphere* SkyAtmo = SkyAtmosphereActor.Get();
    if (!SkyAtmo)
    {
        if (UWorld* W = GetWorld())
        {
            for (TActorIterator<ASkyAtmosphere> It(W); It; ++It) { SkyAtmo = *It; break; }
            SkyAtmosphereActor = SkyAtmo;
        }
    }
    if (SkyAtmo)
    {
        if (USkyAtmosphereComponent* SkyAtmoComp = SkyAtmo->GetComponent())
        {
            float DesiredRayleighScale = ActiveTheaterAtmo.bValid ? ActiveTheaterAtmo.RayleighScatteringScale : 0.0331f;
            FLinearColor DesiredRayleighCol = ActiveTheaterAtmo.bValid ? ActiveTheaterAtmo.RayleighScatteringColor : FLinearColor(0.175287f, 0.409607f, 1.0f, 1.f);
            float DesiredMultiScatter = ActiveTheaterAtmo.bValid ? ActiveTheaterAtmo.MultiScatteringFactor : 1.0f;
            float DesiredMieScale = ActiveTheaterAtmo.bValid ? ActiveTheaterAtmo.MieScatteringScale : 0.003996f;

            if (bIsNight)
            {
                DesiredRayleighScale *= 0.65f;
                DesiredMultiScatter = 0.45f;
                DesiredMieScale = 0.0028f;
            }
            else if (bIsDusk)
            {
                DesiredRayleighScale *= 1.15f;
                DesiredMultiScatter = 0.92f;
                DesiredMieScale = FMath::Max(DesiredMieScale, 0.0085f);
            }
            else if (CurrentWeatherKey == TEXT("sandstorm"))
            {
                DesiredRayleighCol = FLinearColor(0.36f, 0.40f, 0.62f, 1.f);
                DesiredRayleighScale = 0.024f;
                DesiredMultiScatter = 0.85f;
                DesiredMieScale = 0.0165f;
            }
            else if (CurrentWeatherKey == TEXT("rain") || CurrentWeatherKey == TEXT("snow"))
            {
                DesiredRayleighScale *= 0.88f;
                DesiredMultiScatter = 0.90f;
                DesiredMieScale = FMath::Max(DesiredMieScale, 0.0105f);
            }

            SkyAtmoComp->SetRayleighScatteringScale(DesiredRayleighScale);
            SkyAtmoComp->SetRayleighScattering(DesiredRayleighCol);
            SkyAtmoComp->SetMultiScatteringFactor(DesiredMultiScatter);
            SkyAtmoComp->SetMieScatteringScale(DesiredMieScale);
        }
    }

    APostProcessVolume* PPV = MasterPPVActor.Get();
    if (!PPV)
    {
        if (UWorld* W = GetWorld())
        {
            for (TActorIterator<APostProcessVolume> It(W); It; ++It)
            {
                if (!PPV || It->bUnbound) PPV = *It;
                FString Lbl = It->GetName();
#if WITH_EDITOR
                Lbl += TEXT(" ") + It->GetActorLabel();
#endif
                if (Lbl.Contains(TEXT("WW3_Master_PostProcessVolume"))) { PPV = *It; break; }
            }
            MasterPPVActor = PPV;
        }
    }
    if (PPV)
    {
        FPostProcessSettings& PP = PPV->Settings;
        PP.bOverride_AutoExposureMethod = true;
        PP.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
        PP.bOverride_AutoExposureMinBrightness = true;
        PP.AutoExposureMinBrightness = Preset.MinEV100;
        PP.bOverride_AutoExposureMaxBrightness = true;
        PP.AutoExposureMaxBrightness = Preset.MaxEV100;
        PP.bOverride_AutoExposureBias = true;
        PP.AutoExposureBias = Preset.ExposureBias;
        PP.bOverride_BloomIntensity = true;
        PP.BloomIntensity = Preset.BloomIntensity;
        PP.bOverride_ColorSaturation = true;
        PP.ColorSaturation = bUseTheaterAtmo ? ActiveTheaterAtmo.ColorSaturation : FVector4(1.08, 1.08, 1.08, 1.0);
        PP.bOverride_ColorContrast = true;
        PP.ColorContrast = bUseTheaterAtmo ? ActiveTheaterAtmo.ColorContrast : FVector4(1.06, 1.06, 1.06, 1.0);
        PP.bOverride_ColorGain = true;
        PP.ColorGain = bUseTheaterAtmo ? ActiveTheaterAtmo.ColorGain : FVector4(1.0, 1.0, 1.0, 1.0);
    }
}

void AWW3GameMode::PrewarmCoreAssets()
{
    GetTacticalRingMaterial();
    GetFXMaterial();
    GetTracerMaterial();
    GetScorchMaterial();
    GetBlueprintMaterial();
    GetMilContainerMaterial();
    GetConcreteMaterial();
    GetWreckMaterial();
    GetWaterMaterial();
    GetTireTracksMaterial();
    if (UWorld* W = GetWorld())
    {
        if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
        {
            VfxSys->PreloadNiagaraSystems();
        }
    }

    // Preload projectile, debris, roof-turret, capturable & battlefield meshes into GC-rooted UPROPERTY() slots once at startup
    // so ZERO mid-battle FlushAsyncLoading stalls occur during combat!
    PreloadedMissileMesh     = ResolveMesh(TEXT("/Game/Assets/BakedModels/missile/missile/StaticMeshes/missile"), NAME_None);
    PreloadedRubbleMesh      = ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01"), NAME_None);
    PreloadedSandbagMesh     = ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
    PreloadedSamRoofMesh     = ResolveMesh(TEXT("/Game/Assets/BakedModels/sam/sam/StaticMeshes/sam"), NAME_None);
    PreloadedTurretRoofMesh  = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_turret/b_turret/StaticMeshes/b_turret"), NAME_None);
    PreloadedRadarRoofMesh   = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_radar/b_radar/StaticMeshes/b_radar"), NAME_None);
    PreloadedWatertowerMesh  = ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_OilDerrick"), NAME_None);
    if (!PreloadedWatertowerMesh)
    {
        PreloadedWatertowerMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/watertower/watertower/StaticMeshes/watertower"), NAME_None);
    }
    // Prewarm Cycle-1 realistic ordnance meshes so mid-battle barrages never hitch
    ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Shell_Artillery"), NAME_None);
    ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Missile_Cruise"), NAME_None);
    ResolveMesh(TEXT("/Game/Assets/Cycle1/SM_WW3_Missile_Ballistic"), NAME_None);
    PreloadedTentMesh        = ResolveMesh(TEXT("/Game/Assets/BakedModels/tent/tent/StaticMeshes/tent"), NAME_None);
    PreloadedFactoryPropMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_fact/b_fact/StaticMeshes/b_fact"), NAME_None);

    // Pre-warm common battlefield photogrammetry/prop & fallback combat meshes
    static const TCHAR* CommonMeshes[] = {
        TEXT("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01"),
        TEXT("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/modular_chainlink_fence"),
        TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container"),
        TEXT("/Game/Assets/BakedModels/containerG/containerG/StaticMeshes/containerG"),
        TEXT("/Game/Assets/BakedModels/barrel/barrel/StaticMeshes/barrel"),
        TEXT("/Game/Assets/BakedModels/tree1/tree1/StaticMeshes/tree1"),
        TEXT("/Game/Assets/BakedModels/tree2/tree2/StaticMeshes/tree2"),
        TEXT("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank"),
        TEXT("/Game/Assets/BakedModels/b_barr/b_barr/StaticMeshes/b_barr"),
        TEXT("/Game/Assets/BakedModels/jet/jet/StaticMeshes/jet"),
        TEXT("/Game/Assets/BakedModels/boat/boat/StaticMeshes/boat")
    };
    for (const TCHAR* MP : CommonMeshes)
    {
        ResolveMesh(MP, NAME_None);
    }

    // Preload active match factions' unit & building meshes so production/spawning never hitches mid-battle
    auto PreloadFactionMeshes = [&](const FWW3FactionDef* Fac)
    {
        if (!Fac) return;
        for (const auto& KV : Fac->Units)
        {
            if (!KV.Value.MeshKey.IsEmpty()) ResolveMesh(KV.Value.MeshKey, NAME_None);
        }
        for (const auto& KV : Fac->Buildings)
        {
            if (!KV.Value.MeshKey.IsEmpty()) ResolveMesh(KV.Value.MeshKey, NAME_None);
        }
    };
    const FWW3FactionDef* PF = GetFaction(PlayerFaction);
    const FWW3FactionDef* EF = GetFaction(EnemyFaction);
    PreloadFactionMeshes(PF);
    if (EF != PF) PreloadFactionMeshes(EF);

    if (PF)
    {
        ResolveTexture(PF->PortraitTextureKey);
        ResolveTexture(FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *PF->Key.ToString()));
    }
    if (EF)
    {
        ResolveTexture(EF->PortraitTextureKey);
        ResolveTexture(FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *EF->Key.ToString()));
    }
    ResolveTexture(TEXT("/Game/UI/Minimap/T_Minimap_StraitsOfThunder"));

    static const TCHAR* IconKeys[] = {
        TEXT("hq"), TEXT("barracks"), TEXT("gen"), TEXT("factory"), TEXT("airfield"), TEXT("turret"),
        TEXT("sam"), TEXT("econ"), TEXT("uplink"), TEXT("digin"), TEXT("retreat"), TEXT("hold"),
        TEXT("leader"), TEXT("barrage"), TEXT("strike"), TEXT("upgrade"), TEXT("inf"), TEXT("tank")
    };
    for (const TCHAR* IK : IconKeys)
    {
        ResolveTexture(FString::Printf(TEXT("/Game/UI/Icons/T_Cmd_%s"), IK));
    }
}

void AWW3GameMode::ClearMatchActors()
{
    for (AWW3Entity* E : Entities) { if (IsValid(E)) E->Destroy(); }
    Entities.Reset();
    EntityByUniqueId.Reset();
    NextEntityUniqueId = 1000000u;
    MassBridgeSyncAccum = 0.f;
    ExternalTargetsScratch.Reset();
    ExternalDamageScratch.Reset();
    for (AWW3CapturableActor* C : CapturableActors) { if (IsValid(C)) C->Destroy(); }
    CapturableActors.Reset();
    for (AWW3TownSectorActor* TA : TownActors) { if (IsValid(TA)) TA->Destroy(); }
    TownActors.Reset();
    AuthoredSectors.Reset();
    NoBuildVolumes.Reset();
    GarrisonRegistry.Reset();
    for (AWW3CoverPropActor* P : CoverProps) { if (IsValid(P)) P->Destroy(); }
    CoverProps.Reset();
    for (AActor* A : BattlefieldProps) { if (IsValid(A)) A->Destroy(); }
    BattlefieldProps.Reset();
    if (IsValid(CoH3DressingHost)) { CoH3DressingHost->Destroy(); }
    CoH3DressingHost = nullptr;
    if (IsValid(ImpactCraterHost)) { ImpactCraterHost->Destroy(); }
    ImpactCraterHost = nullptr;
    ImpactCraterHISM = nullptr;
    ImpactCraterDecals.Reset();
    ImpactCraterWriteIdx = 0;
    ImpactCraterCount = 0;
    if (IsValid(DynamicWeatherHost)) { DynamicWeatherHost->Destroy(); }
    DynamicWeatherHost = nullptr;
    DynamicWeatherISM = nullptr;
    DynamicWeatherMID = nullptr;
    ActiveDynamicWeatherMode = 0;
    bDynamicWeatherInitialized = false;
    for (AActor* S : ScorchActors) { if (IsValid(S)) S->Destroy(); }
    ScorchActors.Reset();
    for (const TWeakObjectPtr<AActor>& TM : TrackMarkActors)
    {
        if (AActor* A = TM.Get(); IsValid(A)) A->Destroy();
    }
    TrackMarkActors.Reset();
    TrackMarkWriteIdx = 0;
    TacticalAlerts.Reset();
    FloatingTexts.Reset();
    SmokeZones.Reset();
    RevetmentZones.Reset();
    ReconScanZones.Reset();
    TeamPings.Reset();
    MapStrokes.Reset();
    RecentKillTimestamps.Reset();
    PendingSalvoShots.Reset();
    ActiveRideMissile = nullptr;
    LastLaunchSiloLoc = FVector::ZeroVector;
    SiloLaunchBannerTimer = 0.f;
    LastLaunchSuperweaponName.Reset();
    LastLaunchTeamId = 0;
    BaseUnderAttackAlertCooldown = 0.f;
    TroopsUnderFireAlertCooldown = 0.f;
    LastCapturableOwners.Reset();
    CachedLeaders[0] = nullptr;
    CachedLeaders[1] = nullptr;
    bLeaderCacheDirty[0] = true;
    bLeaderCacheDirty[1] = true;
    InvalidateEntitySpatialGrid();
    if (UWorld* W = GetWorld())
    {
        for (TActorIterator<AWW3FXActor> It(W); It; ++It)
        {
            if (IsValid(*It)) It->Destroy();
        }
        for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It)
        {
            if (IsValid(*It)) It->Destroy();
        }
        ActiveFXCount = 0;
        if (UWW3CommandRouterSubsystem* Router = W->GetSubsystem<UWW3CommandRouterSubsystem>())
        {
            Router->ResetSession();
        }
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            MassSys->ClearAllUnits();
        }
        if (UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>())
        {
            if (TownOwnershipHandle.IsValid()) { TownSys->OnTownOwnershipChanged.Remove(TownOwnershipHandle); TownOwnershipHandle.Reset(); }
            if (TownUpgradeHandle.IsValid()) { TownSys->OnTownTierUpgraded.Remove(TownUpgradeHandle); TownUpgradeHandle.Reset(); }
            TownSys->ResetTowns();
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
    MaxPopCap = GetTeamPopCap(0);
    MaxUnitsPerTeam = MaxPopCap;
    SetupEnvironment();
    SetupMatch();

    if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
    {
        if (!GI->PendingMatch.LoadSlotName.IsEmpty())
        {
            const FString SlotToLoad = GI->PendingMatch.LoadSlotName;
            GI->PendingMatch.LoadSlotName.Reset();
            LoadBattleFromSlot(SlotToLoad);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3StressTest500")))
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
        if (WW3DebugCli::Param(TEXT("WW3StressExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave2")))
    {
        RunWave2SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave3")))
    {
        RunWave3SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave4")))
    {
        RunWave4SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave5")))
    {
        RunWave5SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyWave6")))
    {
        RunWave6SelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyP4")))
    {
        RunP4CombatParitySelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }

    if (WW3DebugCli::Param(TEXT("WW3VerifyRealism")))
    {
        RunRealismSelfTest();
        if (WW3DebugCli::Param(TEXT("WW3VerifyExit")))
        {
            FPlatformMisc::RequestExit(false);
        }
    }
}

void AWW3GameMode::SetupMatch()
{
    auto ResolveCliFactionKey = [&](const FString& RawIn) -> FName
    {
        FString Tok = RawIn.TrimStartAndEnd();
        Tok.TrimQuotesInline();
        if (Tok.IsEmpty()) return NAME_None;
        const FString Upper = Tok.ToUpper();
        const FName Direct(*Upper);
        if (Factions.Contains(Direct)) return Direct;

        const FString Lower = Tok.ToLower();
        struct FFactionAlias { const TCHAR* Alias; const TCHAR* Code; };
        static const FFactionAlias Aliases[] = {
            { TEXT("usa"),            TEXT("US") },
            { TEXT("united_states"),  TEXT("US") },
            { TEXT("unitedstates"),   TEXT("US") },
            { TEXT("america"),        TEXT("US") },
            { TEXT("coalition"),      TEXT("US") },
            { TEXT("nato"),           TEXT("US") },
            { TEXT("west"),           TEXT("US") },
            { TEXT("blufor"),         TEXT("US") },
            { TEXT("iran"),           TEXT("IR") },
            { TEXT("opfor"),          TEXT("IR") },
            { TEXT("irgc"),           TEXT("IR") },
            { TEXT("persia"),         TEXT("IR") },
            { TEXT("axis"),           TEXT("IR") },
            { TEXT("hezbollah"),      TEXT("RS") },
            { TEXT("resistance"),     TEXT("RS") },
            { TEXT("houthis"),        TEXT("DW") },
            { TEXT("yemen"),          TEXT("DW") },
            { TEXT("uk"),             TEXT("GB") },
            { TEXT("britain"),        TEXT("GB") },
            { TEXT("england"),        TEXT("GB") },
            { TEXT("united_kingdom"), TEXT("GB") },
            { TEXT("france"),         TEXT("FR") },
            { TEXT("germany"),        TEXT("DE") },
            { TEXT("israel"),         TEXT("IL") },
            { TEXT("idf"),            TEXT("IL") },
            { TEXT("ukraine"),        TEXT("UA") },
            { TEXT("russia"),         TEXT("RU") },
            { TEXT("ussr"),           TEXT("RU") },
            { TEXT("soviet"),         TEXT("RU") },
            { TEXT("china"),          TEXT("CN") },
            { TEXT("prc"),            TEXT("CN") },
            { TEXT("pla"),            TEXT("CN") },
            { TEXT("north_korea"),    TEXT("KP") },
            { TEXT("dprk"),           TEXT("KP") },
            { TEXT("india"),          TEXT("IN") },
            { TEXT("japan"),          TEXT("JP") },
            { TEXT("south_korea"),    TEXT("KR") },
            { TEXT("rok"),            TEXT("KR") },
            { TEXT("pakistan"),       TEXT("PK") },
            { TEXT("saudi"),          TEXT("SA") },
            { TEXT("saudi_arabia"),   TEXT("SA") },
            { TEXT("ksa"),            TEXT("SA") },
            { TEXT("uae"),            TEXT("AE") },
            { TEXT("emirates"),       TEXT("AE") },
            { TEXT("turkey"),         TEXT("TR") },
            { TEXT("turkiye"),        TEXT("TR") },
            { TEXT("egypt"),          TEXT("EG") },
        };
        for (const FFactionAlias& Entry : Aliases)
        {
            if (Lower == Entry.Alias)
            {
                const FName Mapped(Entry.Code);
                if (Factions.Contains(Mapped)) return Mapped;
            }
        }
        for (const TPair<FName, FWW3FactionDef>& KV : Factions)
        {
            if (KV.Key.ToString().Equals(Upper, ESearchCase::IgnoreCase)
                || KV.Value.Name.Contains(Tok, ESearchCase::IgnoreCase))
            {
                return KV.Key;
            }
        }
        return NAME_None;
    };

    FString Pf, Ef, ModeStr;
    if (WW3DebugCli::Value(TEXT("WW3Faction="), Pf))
    {
        const FName ResolvedP = ResolveCliFactionKey(Pf);
        if (!ResolvedP.IsNone()) PlayerFaction = ResolvedP;
    }
    if (WW3DebugCli::Value(TEXT("WW3Enemy="), Ef))
    {
        const FName ResolvedE = ResolveCliFactionKey(Ef);
        if (!ResolvedE.IsNone()) EnemyFaction = ResolvedE;
    }
    if (WW3DebugCli::Value(TEXT("WW3Mode="), ModeStr))
    {
        if (ModeStr.Equals(TEXT("TestRange"), ESearchCase::IgnoreCase) && UWW3FeatureGate::IsVisible(TEXT("TestRange"))) MatchMode = EWW3MatchMode::TestRange;
    }

    if (!Factions.Contains(PlayerFaction))
    {
        PlayerFaction = Factions.Contains(TEXT("US")) ? FName(TEXT("US")) : (FactionOrder.Num() ? FactionOrder[0] : NAME_None);
    }
    if (!Factions.Contains(EnemyFaction) || EnemyFaction == PlayerFaction)
    {
        // Prefer canonical opposing 2-letter nations (US vs IR) so flags never resolve to a missing/same-bloc fallback
        if (PlayerFaction != TEXT("US") && Factions.Contains(TEXT("US")))
        {
            EnemyFaction = TEXT("US");
        }
        else if (PlayerFaction != TEXT("IR") && Factions.Contains(TEXT("IR")))
        {
            EnemyFaction = TEXT("IR");
        }
        else
        {
            EnemyFaction = NAME_None;
            for (const FName& K : FactionOrder) { if (K != PlayerFaction) { EnemyFaction = K; break; } }
            if (EnemyFaction.IsNone()) EnemyFaction = PlayerFaction;
        }
    }
    UE_LOG(LogTemp, Display, TEXT("WW3_MATCH_FACTIONS: Player=%s Enemy=%s"), *PlayerFaction.ToString(), *EnemyFaction.ToString());

    if (MatchMode == EWW3MatchMode::Tutorial)
    {
        if (Factions.Contains(TEXT("RS"))) PlayerFaction = TEXT("RS");
        TutorialStep = 0;
    }
    else if (MatchMode == EWW3MatchMode::Mission)
    {
        ActiveMissionIndex = FMath::Clamp(ActiveMissionIndex, 0, NumScriptedMissions - 1);
        auto FindMapContaining = [&](const TCHAR* Token, bool bRequireWater = false) -> int32
        {
            for (int32 mi = 0; mi < Maps.Num(); ++mi)
            {
                if (bRequireWater && !Maps[mi].bHasWater) continue;
                if (Maps[mi].Id.ToString().Contains(Token, ESearchCase::IgnoreCase) ||
                    Maps[mi].Name.Contains(Token, ESearchCase::IgnoreCase) ||
                    Maps[mi].Theme.ToString().Contains(Token, ESearchCase::IgnoreCase))
                {
                    return mi;
                }
            }
            return INDEX_NONE;
        };
        struct FMissionPreset { FName PFac; FName EFac; const TCHAR* MapToken; bool bNeedWater; };
        static const FMissionPreset Presets[NumScriptedMissions] = {
            { TEXT("IR"), TEXT("US"), TEXT("strait"), true  }, // 0: Operation Strait Breaker
            { TEXT("DE"), TEXT("RU"), TEXT("fulda"),  false }, // 1: Fulda Steel Wall
            { TEXT("US"), TEXT("IR"), TEXT("salang"), false }, // 2: Salang Highland Sweep
            { TEXT("IL"), TEXT("RS"), TEXT("desert"), false }, // 3: Desert Shield Bastion
            { TEXT("JP"), TEXT("CN"), TEXT("taiwan"), true  }, // 4: Pacific Island Chain
            { TEXT("US"), TEXT("CN"), TEXT("green"),  false }  // 5: Joint Combined-Arms Finale
        };
        const FMissionPreset& P = Presets[ActiveMissionIndex];
        if (Factions.Contains(P.PFac)) PlayerFaction = P.PFac;
        if (Factions.Contains(P.EFac)) EnemyFaction = P.EFac;
        int32 MapMatch = FindMapContaining(P.MapToken, P.bNeedWater);
        if (MapMatch == INDEX_NONE && P.bNeedWater)
        {
            MapMatch = FindMapContaining(TEXT("hormuz"), true);
        }
        if (Maps.IsValidIndex(MapMatch))
        {
            SelectedMapIndex = MapMatch;
        }
    }
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    if (MatchMode == EWW3MatchMode::TestRange)
    {
        TestRangeAIMode = EWW3TestRangeAI::Passive;
        bGodInstBuild = Spec->TestRange.bDefaultInstBuild;   // true
        bGodInfAmmo = Spec->TestRange.bDefaultInfAmmo;       // false
        bGodInvincible = Spec->TestRange.bDefaultInvincible; // false
        bTestRangeClickToSpawn = true;
        bTestRangeSettingBluePin = false;
        bTestRangeSettingRedPin = false;
        bTestRangeControlBoth = true;
        bTestRangeStageFreeze = false;
        bTestRangeAutoOrbit = false;
        TestRangeRespawnAccum = 0.f;
        bTestRangeAutoRespawnSuppressed = false;
        MatchSpeedScale = 1.f;
    }
    Teams.SetNum(2);
    Teams[0] = FWW3TeamState(); Teams[0].TeamId = 0; Teams[0].Faction = PlayerFaction; Teams[0].bAI = false;
    Teams[1] = FWW3TeamState(); Teams[1].TeamId = 1; Teams[1].Faction = EnemyFaction; Teams[1].bAI = true;
    static constexpr float DiffFirstWave[4] = { 420.f, 270.f, 220.f, 200.f };
    static constexpr float DiffStartWave[4] = { 4.f, 6.f, 6.f, 7.f };
    const int32 ClampedDiff = FMath::Clamp(AIDifficulty, 0, 3);
    UWorld* SetupWorld = GetWorld();
    for (FWW3TeamState& T : Teams)
    {
        T.Funds = (MatchMode == EWW3MatchMode::TestRange)
            ? static_cast<float>(Spec->TestRange.StartFunds)
            : (MatchMode == EWW3MatchMode::Tutorial ? 4500.f : Spec->Economy.BattleStartCredits);
        EWW3AIStyle ResolvedStyle = SelectedAIStyle;
        if (ResolvedStyle == EWW3AIStyle::Random)
        {
            ResolvedStyle = static_cast<EWW3AIStyle>(SimRandInt(SetupWorld, 0, 5));
        }
        T.AIStyle = ResolvedStyle;
        float StyleFirstMult = 1.f;
        float StyleWaveMult = 1.f;
        switch (ResolvedStyle)
        {
        case EWW3AIStyle::TankRush:        StyleFirstMult = 0.80f; StyleWaveMult = 0.85f; break;
        case EWW3AIStyle::Guerrilla:       StyleFirstMult = 0.85f; StyleWaveMult = 0.95f; break;
        case EWW3AIStyle::ArtilleryTurtle: StyleFirstMult = 1.05f; StyleWaveMult = 1.00f; break;
        case EWW3AIStyle::AirPower:        StyleFirstMult = 0.95f; StyleWaveMult = 0.95f; break;
        case EWW3AIStyle::NavalCoastal:    StyleFirstMult = 0.90f; StyleWaveMult = 0.95f; break;
        default: break;
        }
        T.AIWaveSize = FMath::Max(3.f, DiffStartWave[ClampedDiff] * StyleWaveMult);
        T.AIFirstWaveAt = DiffFirstWave[ClampedDiff] * StyleFirstMult;
        T.AIThink = 1.5f;
    }

    TArray<AWW3PlayerStartMarker*> StartMarkers;
    DetectAndCacheAuthoredMap(&StartMarkers);

    FVector Base0(-BaseSeparation * 0.5f, 0.f, 0.f);
    FVector Base1(BaseSeparation * 0.5f, 0.f, 0.f);
    float Facing0 = 0.f;
    float Facing1 = 180.f;
    if (bIsAuthoredMap && StartMarkers.Num() > 0)
    {
        const AWW3PlayerStartMarker* M0 = nullptr;
        const AWW3PlayerStartMarker* M1 = nullptr;
        for (const AWW3PlayerStartMarker* M : StartMarkers)
        {
            if (!IsValid(M)) continue;
            if (M->TeamIndex == 0 && !M0) M0 = M;
            else if (M->TeamIndex == 1 && !M1) M1 = M;
        }
        if (!M0) M0 = StartMarkers[0];
        Base0 = M0->GetActorLocation();
        Facing0 = M0->GetEffectiveHQFacingYaw();
        if (M1)
        {
            Base1 = M1->GetActorLocation();
            Facing1 = M1->GetEffectiveHQFacingYaw();
        }
        else if (StartMarkers.Num() >= 2 && StartMarkers[1] != M0)
        {
            Base1 = StartMarkers[1]->GetActorLocation();
            Facing1 = StartMarkers[1]->GetEffectiveHQFacingYaw();
        }
        else
        {
            Base1 = -Base0;
            Facing1 = FRotator::NormalizeAxis(Facing0 + 180.f);
        }
        UE_LOG(LogTemp, Display, TEXT("WW3_AUTHORED_MAP_DETECTED: Map='%s' Markers=%d Base0=(%.0f,%.0f,Yaw=%.0f) Base1=(%.0f,%.0f,Yaw=%.0f)"),
            *GetActiveMapDisplayName(), StartMarkers.Num(),
            Base0.X, Base0.Y, Facing0, Base1.X, Base1.Y, Facing1);
    }

    if (UWorld* W = GetWorld())
    {
        if (UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>()) Combat->ResetCombat();
        if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>()) Terr->ResetTerritory();
        if (UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>())
        {
            TechSys->ResetAllTeams(Teams.Num());
            for (int32 i = 0; i < Teams.Num(); ++i)
            {
                if (const FWW3FactionDef* Fac = GetTeamFaction(i))
                {
                    TechSys->ConfigureTeamBloc(i, static_cast<uint8>(Fac->Bloc));
                }
            }
        }
        if (UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>())
        {
            FoW->bFogDisabled = (MatchMode == EWW3MatchMode::TestRange) || !bFogOfWarEnabled;
            FoW->ResetFog(FoW->bFogDisabled);
        }
    }

    PrewarmCoreAssets();
    const FWW3MapDef* MatchCurMap = GetCurrentMap();
    if (!bIsAuthoredMap)
    {
        LoadOsmMapData(MatchCurMap ? MatchCurMap->Id : NAME_None);
        BuildBattlefieldTerrainAndCover(Base0, Base1);
        BuildDistinctMapFeatures(MatchCurMap, Base0, Base1);
        ApplyMapThemeTint();
    }

    // Build 256x200 terrain/water/bridge/slope/road Navigation Grid BEFORE spawning bases & armies!
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            PathSys->ResetNavigation();
            const FWW3MapDef* CM = GetCurrentMap();
            const bool bHasWaterTerrain = !bIsAuthoredMap && ActiveTheaterProfile.bHasSeaChannel && (CM ? CM->bHasWater : true);
            PathSys->BuildNavigationGridFromWorld(bHasWaterTerrain);
        }
        if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            PhysSys->SetWeatherWind(CurrentWeather.Key);
        }
    }

    if (bIsAuthoredMap)
    {
        RegisterAuthoredMapActors();
    }
    else
    {
        // Spawn 6 symmetric 3-tier territorial towns on dry traversable ground (P0-ECO-01)
        SpawnSymmetricTowns(Base0, Base1);
    }

    SpawnStartingBase(0, Base0, Facing0);
    SpawnStartingBase(1, Base1, Facing1);
    if (!bIsAuthoredMap)
    {
        SpawnCoH3EnvironmentDressing(Base0, Base1);
    }
    SyncWorldFlagpoleNations();
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
        {
            PathSys->StampWorldStaticObstaclesPass();
        }
    }
    if (MatchMode == EWW3MatchMode::Mission)
    {
        ApplyScriptedMissionSetup(Base0, Base1);
    }
    if (MatchMode == EWW3MatchMode::TestRange)
    {
        // Full Test Range sandbox init: max Team 0 tech/rank/funds + Blue/Red Spawn Beacons + live Red target pack ahead of Red HQ!
        TestRangeBlueSpawnPin = Base0 + FVector(1600.f, 0.f, 0.f);
        TestRangeRedSpawnPin  = Base1 + FVector(-1600.f, 0.f, 0.f);
        if (UWorld* TRW = GetWorld())
        {
            if (UWW3PathfindingSubsystem* PS = TRW->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
            {
                TestRangeBlueSpawnPin.Z = PS->SampleTerrainHeightZ(TestRangeBlueSpawnPin, true);
                TestRangeRedSpawnPin.Z  = PS->SampleTerrainHeightZ(TestRangeRedSpawnPin, true);
            }
        }
        TestRangeMaxTech(0);
        if (Teams.IsValidIndex(0)) Teams[0].Funds = static_cast<float>(Spec->TestRange.StartFunds);
        if (Teams.IsValidIndex(1)) Teams[1].Funds = static_cast<float>(Spec->TestRange.StartFunds);
        TestRangeSpawnEnemyOutpost(Base1);
    }
    if (UWorld* W = GetWorld())
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            const bool bForce500 = WW3DebugCli::Param(TEXT("WW3Mass500"));
            if (bForce500)
            {
                MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, MassUnitsPerSide, 20261225LL);
            }
            else if (!bIsAuthoredMap && MatchMode != EWW3MatchMode::TestRange)
            {
                MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, 48, 20261225LL);
            }
        }
    }
    for (int32 i = 0; i < Teams.Num(); ++i)
    {
        SyncTeamTechAndTownState(i);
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
    PushTacticalAlert(TEXT("OPERATIONS COMMENCED"), GetActiveMapDisplayName(), Base0, FLinearColor(0.86f, 0.72f, 0.28f, 1.f), 7.f);
}

bool AWW3GameMode::LoadOsmMapData(FName MapId)
{
    ActiveOsmMapData.Reset();
    ActiveOsmMapData.MapId = MapId;
    if (MapId.IsNone()) return false;

    const FString IdLower = MapId.ToString().ToLower();
    const FString FilePath = FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/Maps"), IdLower + TEXT("_osm.json"));
    FString JsonStr;
    if (!FFileHelper::LoadFileToString(JsonStr, *FilePath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonStr), Root) || !Root.IsValid())
    {
        return false;
    }

    ActiveOsmMapData.bLoadedFromJson = true;
    Root->TryGetStringField(TEXT("biome"), ActiveOsmMapData.Biome);
    if (!Root->TryGetStringField(TEXT("archetype"), ActiveOsmMapData.Archetype))
    {
        if (!Root->TryGetStringField(TEXT("dem_archetype"), ActiveOsmMapData.Archetype))
        {
            Root->TryGetStringField(TEXT("terrain_archetype"), ActiveOsmMapData.Archetype);
        }
    }

    // Parse authentic real-world town_names for the 6 Territorial Town Sectors
    const TArray<TSharedPtr<FJsonValue>>* TownArr = nullptr;
    if (Root->TryGetArrayField(TEXT("town_names"), TownArr) && TownArr)
    {
        for (const TSharedPtr<FJsonValue>& V : *TownArr)
        {
            if (!V.IsValid()) continue;
            FString TName;
            if (V->TryGetString(TName) && !TName.IsEmpty())
            {
                ActiveOsmMapData.TownNames.Add(TName);
            }
            else if (const TSharedPtr<FJsonObject>* ObjPtr = nullptr; V->TryGetObject(ObjPtr) && ObjPtr && (*ObjPtr).IsValid())
            {
                if ((*ObjPtr)->TryGetStringField(TEXT("name"), TName) && !TName.IsEmpty())
                {
                    ActiveOsmMapData.TownNames.Add(TName);
                }
            }
        }
    }

    auto ParseXY = [](const TSharedPtr<FJsonObject>& Obj, FVector2D& OutPos) -> bool
    {
        if (!Obj.IsValid()) return false;
        double X = 0.0, Y = 0.0;
        bool bHasXY = false;
        if (Obj->TryGetNumberField(TEXT("x"), X) && Obj->TryGetNumberField(TEXT("y"), Y))
        {
            bHasXY = true;
        }
        else
        {
            const TArray<TSharedPtr<FJsonValue>>* CenterArr = nullptr;
            if (Obj->TryGetArrayField(TEXT("center"), CenterArr) && CenterArr && CenterArr->Num() >= 2)
            {
                X = (*CenterArr)[0]->AsNumber();
                Y = (*CenterArr)[1]->AsNumber();
                bHasXY = true;
            }
            else
            {
                const TSharedPtr<FJsonObject>* PosObj = nullptr;
                if (Obj->TryGetObjectField(TEXT("pos"), PosObj) && PosObj && (*PosObj).IsValid())
                {
                    if ((*PosObj)->TryGetNumberField(TEXT("x"), X) && (*PosObj)->TryGetNumberField(TEXT("y"), Y))
                    {
                        bHasXY = true;
                    }
                }
            }
        }
        if (!bHasXY) return false;
        // Support both normalized [-1..1] coordinates and direct Unreal world cm coordinates
        if (FMath::Abs(X) <= 1.05 && FMath::Abs(Y) <= 1.05)
        {
            OutPos = FVector2D(static_cast<float>(X * 13500.0), static_cast<float>(Y * 7800.0));
        }
        else
        {
            OutPos = FVector2D(static_cast<float>(X), static_cast<float>(Y));
        }
        return true;
    };

    auto ParseDistrictList = [&](const TCHAR* FieldName, bool bDefaultLandmark, const TCHAR* DefaultKind)
    {
        const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
        if (!Root->TryGetArrayField(FieldName, Arr) || !Arr) return;
        for (const TSharedPtr<FJsonValue>& V : *Arr)
        {
            if (!V.IsValid()) continue;
            const TSharedPtr<FJsonObject> O = V->AsObject();
            if (!O.IsValid()) continue;

            FWW3OsmDistrict D;
            O->TryGetStringField(TEXT("name"), D.Name);
            if (!O->TryGetStringField(TEXT("kind"), D.Kind))
            {
                if (!O->TryGetStringField(TEXT("type"), D.Kind))
                {
                    if (!O->TryGetStringField(TEXT("arch"), D.Kind))
                    {
                        O->TryGetStringField(TEXT("mesh"), D.Kind);
                    }
                }
            }
            if (D.Kind.IsEmpty()) D.Kind = DefaultKind;
            D.bIsLandmark = bDefaultLandmark || D.Kind.ToLower().Contains(TEXT("landmark"));
            O->TryGetStringField(TEXT("settlement_tier"), D.SettlementTier);
            if (D.SettlementTier.IsEmpty())
            {
                const FString KL = D.Kind.ToLower();
                if (D.bIsLandmark || KL.Contains(TEXT("landmark"))) D.SettlementTier = TEXT("landmark");
                else if (KL.Contains(TEXT("city")) || KL.Contains(TEXT("urban")) || KL.Contains(TEXT("downtown")) || KL.Contains(TEXT("metro")) || KL.Contains(TEXT("nabatieh"))) D.SettlementTier = TEXT("city");
                else if (KL.Contains(TEXT("town")) || KL.Contains(TEXT("souq")) || KL.Contains(TEXT("market"))) D.SettlementTier = TEXT("town");
                else if (KL.Contains(TEXT("suburb"))) D.SettlementTier = TEXT("suburb");
                else if (KL.Contains(TEXT("port")) || KL.Contains(TEXT("harbor")) || KL.Contains(TEXT("dock"))) D.SettlementTier = TEXT("port");
                else if (KL.Contains(TEXT("industrial")) || KL.Contains(TEXT("depot")) || KL.Contains(TEXT("factory"))) D.SettlementTier = TEXT("industrial");
                else D.SettlementTier = TEXT("hamlet");
            }
            double CivDenNum = 1.0;
            FString CivDenStr;
            if (O->TryGetNumberField(TEXT("civilian_density"), CivDenNum))
            {
                D.CivilianDensity = FMath::Clamp(static_cast<float>(CivDenNum), 0.f, 2.5f);
            }
            else if (O->TryGetStringField(TEXT("civilian_density"), CivDenStr))
            {
                const FString CL = CivDenStr.ToLower();
                D.CivilianDensity = CL.Contains(TEXT("high")) ? 1.5f : (CL.Contains(TEXT("low")) ? 0.5f : (CL.Contains(TEXT("none")) ? 0.f : 1.f));
            }
            else
            {
                const FString TL = D.SettlementTier.ToLower();
                D.CivilianDensity = (TL == TEXT("city")) ? 1.5f : ((TL == TEXT("town")) ? 1.2f : ((TL == TEXT("suburb")) ? 1.0f : ((TL == TEXT("hamlet")) ? 0.7f : 0.f)));
            }
            ParseXY(O, D.Center);

            double Rad = 1550.0;
            if (O->TryGetNumberField(TEXT("radius_uu"), Rad) || O->TryGetNumberField(TEXT("radius"), Rad))
            {
                D.RadiusUU = (Rad <= 1.0) ? static_cast<float>(Rad * 13500.0) : FMath::Clamp(static_cast<float>(Rad), 350.f, 4200.f);
            }
            double Yaw = 0.0, Sc = 1.0;
            if (O->TryGetNumberField(TEXT("yaw"), Yaw) || O->TryGetNumberField(TEXT("rotation"), Yaw)) D.YawDeg = static_cast<float>(Yaw);
            if (O->TryGetNumberField(TEXT("scale"), Sc)) D.ScaleMul = FMath::Clamp(static_cast<float>(Sc), 0.5f, 2.5f);

            int32 Cnt = D.bIsLandmark ? 1 : 6;
            if (O->TryGetNumberField(TEXT("count"), Cnt) || O->TryGetNumberField(TEXT("density"), Cnt))
            {
                D.BuildingCount = FMath::Clamp(Cnt, 1, 18);
            }
            else
            {
                D.BuildingCount = D.bIsLandmark ? 1 : 6;
            }

            // Optional explicit per-building footprint list inside district
            const TArray<TSharedPtr<FJsonValue>>* BldArr = nullptr;
            if (O->TryGetArrayField(TEXT("buildings"), BldArr) && BldArr)
            {
                for (const TSharedPtr<FJsonValue>& BV : *BldArr)
                {
                    const TSharedPtr<FJsonObject> BO = BV.IsValid() ? BV->AsObject() : nullptr;
                    if (!BO.IsValid()) continue;
                    FWW3OsmBuildingPlacement BP;
                    if (!ParseXY(BO, BP.Pos)) continue;
                    FString BMesh;
                    if (BO->TryGetStringField(TEXT("mesh"), BMesh) && !BMesh.IsEmpty())
                    {
                        BP.Kind = BMesh;
                    }
                    else if (!BO->TryGetStringField(TEXT("kind"), BP.Kind) && !BO->TryGetStringField(TEXT("type"), BP.Kind))
                    {
                        BP.Kind = D.Kind;
                    }
                    double BYaw = D.YawDeg, BSc = D.ScaleMul;
                    BO->TryGetNumberField(TEXT("yaw"), BYaw);
                    BO->TryGetNumberField(TEXT("scale"), BSc);
                    BP.YawDeg = static_cast<float>(BYaw);
                    BP.ScaleMul = FMath::Clamp(static_cast<float>(BSc), 0.5f, 2.5f);
                    D.ExplicitBuildings.Add(BP);
                }
                if (D.ExplicitBuildings.Num() > 0)
                {
                    D.BuildingCount = D.ExplicitBuildings.Num();
                }
            }

            ActiveOsmMapData.Districts.Add(MoveTemp(D));
        }
    };

    ParseDistrictList(TEXT("districts"),     false, TEXT("suburb_house"));
    ParseDistrictList(TEXT("neighborhoods"), false, TEXT("urban_midrise"));
    ParseDistrictList(TEXT("suburbs"),       false, TEXT("suburb_house"));
    ParseDistrictList(TEXT("villages"),      false, TEXT("village_villa"));
    ParseDistrictList(TEXT("landmarks"),     true,  TEXT("landmark_tower"));

    // Cycle 2: Parse bespoke Hero Landmark + [x, y, yaw] placement (backward-compatible)
    if (Root->TryGetStringField(TEXT("hero_landmark"), ActiveOsmMapData.HeroLandmark) && !ActiveOsmMapData.HeroLandmark.IsEmpty())
    {
        bool bParsedHeroPos = false;
        const TArray<TSharedPtr<FJsonValue>>* HeroPosArr = nullptr;
        if (Root->TryGetArrayField(TEXT("hero_landmark_pos"), HeroPosArr) && HeroPosArr && HeroPosArr->Num() >= 2)
        {
            const double HX = (*HeroPosArr)[0].IsValid() ? (*HeroPosArr)[0]->AsNumber() : 0.0;
            const double HY = (*HeroPosArr)[1].IsValid() ? (*HeroPosArr)[1]->AsNumber() : 0.0;
            if (FMath::Abs(HX) <= 1.05 && FMath::Abs(HY) <= 1.05)
            {
                ActiveOsmMapData.HeroLandmarkPos2D = FVector2D(static_cast<float>(HX * 13500.0), static_cast<float>(HY * 7800.0));
            }
            else
            {
                ActiveOsmMapData.HeroLandmarkPos2D = FVector2D(static_cast<float>(HX), static_cast<float>(HY));
            }
            if (HeroPosArr->Num() >= 3 && (*HeroPosArr)[2].IsValid())
            {
                ActiveOsmMapData.HeroLandmarkYawDeg = static_cast<float>((*HeroPosArr)[2]->AsNumber());
            }
            bParsedHeroPos = true;
        }
        else if (const TSharedPtr<FJsonObject>* HeroPosObj = nullptr;
                 Root->TryGetObjectField(TEXT("hero_landmark_pos"), HeroPosObj) && HeroPosObj && (*HeroPosObj).IsValid())
        {
            if (ParseXY(*HeroPosObj, ActiveOsmMapData.HeroLandmarkPos2D))
            {
                double HYaw = 0.0;
                if ((*HeroPosObj)->TryGetNumberField(TEXT("yaw"), HYaw) || (*HeroPosObj)->TryGetNumberField(TEXT("rotation"), HYaw))
                {
                    ActiveOsmMapData.HeroLandmarkYawDeg = static_cast<float>(HYaw);
                }
                bParsedHeroPos = true;
            }
        }
        if (!bParsedHeroPos)
        {
            for (const FWW3OsmDistrict& D : ActiveOsmMapData.Districts)
            {
                if (D.bIsLandmark)
                {
                    ActiveOsmMapData.HeroLandmarkPos2D = D.Center;
                    ActiveOsmMapData.HeroLandmarkYawDeg = D.YawDeg;
                    bParsedHeroPos = true;
                    break;
                }
            }
        }
        ActiveOsmMapData.bHasHeroLandmark = bParsedHeroPos;
    }

    // Cycle 2: Parse curved OSM road_polylines (points: [[x,y], ...], width_uu)
    const TArray<TSharedPtr<FJsonValue>>* RoadArr = nullptr;
    if (Root->TryGetArrayField(TEXT("road_polylines"), RoadArr) && RoadArr)
    {
        for (const TSharedPtr<FJsonValue>& RV : *RoadArr)
        {
            const TSharedPtr<FJsonObject> RO = RV.IsValid() ? RV->AsObject() : nullptr;
            if (!RO.IsValid()) continue;
            FWW3OsmRoadPolyline Poly;
            double WUU = 360.0;
            if (RO->TryGetNumberField(TEXT("width_uu"), WUU) || RO->TryGetNumberField(TEXT("width"), WUU))
            {
                Poly.WidthUU = FMath::Clamp(static_cast<float>(WUU), 160.f, 920.f);
            }
            const TArray<TSharedPtr<FJsonValue>>* PtArr = nullptr;
            if (RO->TryGetArrayField(TEXT("points"), PtArr) && PtArr)
            {
                Poly.Points.Reserve(PtArr->Num());
                for (const TSharedPtr<FJsonValue>& PV : *PtArr)
                {
                    if (!PV.IsValid()) continue;
                    const TArray<TSharedPtr<FJsonValue>>* PairArr = nullptr;
                    if (PV->TryGetArray(PairArr) && PairArr && PairArr->Num() >= 2
                        && (*PairArr)[0].IsValid() && (*PairArr)[1].IsValid())
                    {
                        const double PX = (*PairArr)[0]->AsNumber();
                        const double PY = (*PairArr)[1]->AsNumber();
                        if (FMath::Abs(PX) <= 1.05 && FMath::Abs(PY) <= 1.05)
                        {
                            Poly.Points.Add(FVector2D(static_cast<float>(PX * 13500.0), static_cast<float>(PY * 7800.0)));
                        }
                        else
                        {
                            Poly.Points.Add(FVector2D(static_cast<float>(PX), static_cast<float>(PY)));
                        }
                    }
                    else if (const TSharedPtr<FJsonObject>* PO = nullptr; PV->TryGetObject(PO) && PO && (*PO).IsValid())
                    {
                        FVector2D Pt2D;
                        if (ParseXY(*PO, Pt2D))
                        {
                            Poly.Points.Add(Pt2D);
                        }
                    }
                }
            }
            if (Poly.Points.Num() >= 2)
            {
                ActiveOsmMapData.RoadPolylines.Add(MoveTemp(Poly));
            }
        }
    }

    // Cycle 2: Parse instanced OSM street_props (prop, x, y, yaw)
    const TArray<TSharedPtr<FJsonValue>>* PropArr = nullptr;
    if (Root->TryGetArrayField(TEXT("street_props"), PropArr) && PropArr)
    {
        ActiveOsmMapData.StreetProps.Reserve(PropArr->Num());
        for (const TSharedPtr<FJsonValue>& PV : *PropArr)
        {
            const TSharedPtr<FJsonObject> PO = PV.IsValid() ? PV->AsObject() : nullptr;
            if (!PO.IsValid()) continue;
            FWW3OsmStreetProp SP;
            if (!PO->TryGetStringField(TEXT("prop"), SP.Prop))
            {
                if (!PO->TryGetStringField(TEXT("kind"), SP.Prop))
                {
                    PO->TryGetStringField(TEXT("type"), SP.Prop);
                }
            }
            if (SP.Prop.IsEmpty() || !ParseXY(PO, SP.Pos)) continue;
            double PYaw = 0.0;
            if (PO->TryGetNumberField(TEXT("yaw"), PYaw) || PO->TryGetNumberField(TEXT("rotation"), PYaw))
            {
                SP.YawDeg = static_cast<float>(PYaw);
            }
            ActiveOsmMapData.StreetProps.Add(MoveTemp(SP));
        }
    }

    UE_LOG(LogTemp, Display, TEXT("[WW3OSM] Loaded %s: Biome=%s Archetype=%s Towns=%d Districts=%d Hero=%s Roads=%d Props=%d"),
        *FilePath, *ActiveOsmMapData.Biome, *ActiveOsmMapData.Archetype,
        ActiveOsmMapData.TownNames.Num(), ActiveOsmMapData.Districts.Num(),
        ActiveOsmMapData.bHasHeroLandmark ? *ActiveOsmMapData.HeroLandmark : TEXT("none"),
        ActiveOsmMapData.RoadPolylines.Num(), ActiveOsmMapData.StreetProps.Num());
    return true;
}

void AWW3GameMode::ApplyMapThemeTint()
{
    const FWW3MapDef* CurMap = GetCurrentMap();
    UWorld* W = GetWorld();
    if (!CurMap || !W) return;

    // Resolve multi-theater real DEM/OSM terrain profile across all 12 DEM archetypes & 7 biomes
    ActiveTheaterProfile = FWW3TheaterTerrainProfile::ResolveForMap(CurMap->Id, CurMap->Theme, CurMap->bHasWater);
    const bool bShowWater = ActiveTheaterProfile.bHasSeaChannel && CurMap->bHasWater;
    UStaticMesh* TargetTerrainMesh = !ActiveTheaterProfile.TerrainMeshAssetPath.IsEmpty()
        ? ResolveMesh(ActiveTheaterProfile.TerrainMeshAssetPath, NAME_None)
        : nullptr;
    bool bSwappedTerrainMesh = false;

    // Authoritative 7-biome calibration + Cycle-1 M_WW3_CoH3_Terrain material modulation
    // (BiomeTint, SnowAmount, AridityAmount, UrbanAmount + legacy GroundTint/SecondaryTint/SnowBlend)
    const FString IdL = CurMap->Id.ToString().ToLower();
    const FString ThemeL = CurMap->Theme.ToString().ToLower();
    const FString BiomeStr = (!ActiveOsmMapData.Biome.IsEmpty() ? ActiveOsmMapData.Biome : ActiveTheaterProfile.BiomeKey.ToString()).ToLower();
    FLinearColor PrimaryTint(1.06f, 0.96f, 0.84f, 1.f);
    FLinearColor SecondaryTint(0.92f, 0.84f, 0.72f, 1.f);
    FLinearColor BiomeTint(1.12f, 0.96f, 0.76f, 1.f);
    float SnowAmount = 0.0f;
    float AridityAmount = 0.0f;
    float UrbanAmount = 0.0f;
    float SunTempK = 5150.f;
    FLinearColor WaterShallow(0.032f, 0.072f, 0.092f, 1.f);
    FLinearColor WaterDeep(0.012f, 0.028f, 0.048f, 1.f);

    const bool bForceWinter = (SelectedSeasonIndex == 3);
    const bool bForceAutumn = (SelectedSeasonIndex == 2);

    const bool bSnowTheater = bForceWinter
        || IdL == TEXT("korean_dmz") || IdL == TEXT("dmz") || IdL == TEXT("dmziron")
        || IdL == TEXT("kashmir_lac") || IdL == TEXT("kashmir") || IdL == TEXT("kashmir_siachen")
        || IdL.Contains(TEXT("alps")) || IdL == TEXT("arctic") || IdL == TEXT("arctic_convoy") || IdL == TEXT("taiga") || IdL == TEXT("siberian_taiga")
        || IdL == TEXT("murmansk") || IdL == TEXT("lofoten") || IdL == TEXT("salang_pass") || IdL == TEXT("salang")
        || IdL == TEXT("finland_karelia") || IdL == TEXT("moscow_river")
        || BiomeStr.Contains(TEXT("snow")) || BiomeStr.Contains(TEXT("arctic")) || BiomeStr.Contains(TEXT("alpine"))
        || ThemeL == TEXT("snow") || ThemeL == TEXT("arctic");

    const bool bMedLevantTheater = !bSnowTheater && (
        IdL == TEXT("arab_salim") || IdL.Contains(TEXT("arab_salim"))
        || (BiomeStr.Contains(TEXT("levant")) && !BiomeStr.Contains(TEXT("urban_levant")) && !BiomeStr.Contains(TEXT("desert")) && !BiomeStr.Contains(TEXT("arid"))));

    const bool bDesertLevantTheater = !bMedLevantTheater && (
        IdL == TEXT("strait") || IdL.Contains(TEXT("hormuz")) || IdL == TEXT("bab_el_mandeb_strait") || IdL == TEXT("red_sea_convoy")
        || IdL == TEXT("cairo_nile") || IdL == TEXT("dubai_marina") || IdL == TEXT("golan_heights")
        || IdL == TEXT("gaza") || IdL == TEXT("suez") || IdL == TEXT("suez_canal") || IdL == TEXT("sinai_suez_south") || IdL == TEXT("yemen_aden_port")
        || BiomeStr.Contains(TEXT("urban_levant")) || BiomeStr.Contains(TEXT("desert")) || BiomeStr.Contains(TEXT("arid"))
        || ThemeL == TEXT("desert") || ThemeL == TEXT("arid"));

    const bool bUrbanMetroTheater =
        IdL == TEXT("dnipro") || IdL == TEXT("downtown_metro") || IdL == TEXT("aleppo")
        || IdL == TEXT("manhattan_bridges") || IdL == TEXT("seoul_han_river")
        || IdL == TEXT("london_thames") || IdL == TEXT("donbas_industrial")
        || IdL == TEXT("paris_seine") || IdL == TEXT("rome_tiber")
        || IdL == TEXT("berlin_spree") || IdL == TEXT("washington_potomac")
        || IdL == TEXT("new_york_harbor") || IdL == TEXT("barcelona_port")
        || IdL == TEXT("beijing_ring") || IdL == TEXT("kuala_lumpur_twin") || IdL == TEXT("toronto_lakefront") || IdL == TEXT("delhi_yamuna")
        || BiomeStr.Contains(TEXT("urban")) || ThemeL == TEXT("urban") || ThemeL == TEXT("city");

    const bool bCoastalSubtropicalTheater =
        IdL == TEXT("taiwan") || IdL == TEXT("taiwan_strait") || IdL == TEXT("panama_canal") || IdL == TEXT("gibraltar")
        || IdL == TEXT("south_china_sea") || IdL == TEXT("okinawa") || IdL == TEXT("caribbean")
        || IdL == TEXT("tokyo_bay") || IdL == TEXT("istanbul_bosphorus")
        || IdL == TEXT("sydney_harbor") || IdL == TEXT("okinawa_naha") || IdL == TEXT("panama_gatun")
        || IdL == TEXT("mumbai_harbor") || IdL == TEXT("rio_guanabara") || IdL == TEXT("singapore_malacca")
        || IdL == TEXT("athens_piraeus") || IdL == TEXT("yucatan_cancun") || IdL == TEXT("bosphorus_black_sea") || IdL == TEXT("taiwan_kaohsiung")
        || IdL == TEXT("taiwan_penghu") || IdL == TEXT("kyoto_osaka_bay") || IdL == TEXT("marseille_med")
        || BiomeStr.Contains(TEXT("tropical")) || BiomeStr.Contains(TEXT("pacific")) || BiomeStr.Contains(TEXT("coastal"));

    const bool bTemperateGreenTheater =
        IdL == TEXT("fulda_gap") || IdL == TEXT("fulda") || IdL == TEXT("suwalki_gap") || IdL == TEXT("suwalki")
        || IdL == TEXT("donbas") || IdL == TEXT("donbas_steppe")
        || IdL == TEXT("kaliningrad_pocket") || IdL == TEXT("normandy_hedgerows") || IdL == TEXT("baltic_suwalki")
        || IdL == TEXT("black_sea_crimea") || IdL == TEXT("rotterdam_europoort")
        || BiomeStr.Contains(TEXT("temperate")) || BiomeStr.Contains(TEXT("europe"))
        || ThemeL == TEXT("temperate") || ThemeL == TEXT("forest") || ThemeL == TEXT("euro") || ThemeL == TEXT("green");

    FTheaterAtmoGrade Atmo;
    Atmo.bValid = true;

    if (bSnowTheater)
    {
        // Snow / Alpine / Korean DMZ / Kashmir / Arctic: crisp white-slate snowpack + high-altitude steel-blue sky bounce
        BiomeTint = FLinearColor(0.90f, 0.94f, 1.00f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.82f, 0.86f, 0.94f, 1.f);
        SnowAmount = 0.85f;
        AridityAmount = 0.0f;
        UrbanAmount = 0.0f;
        SunTempK = 6800.f;
        WaterShallow = FLinearColor(0.038f, 0.095f, 0.148f, 1.f);
        WaterDeep = FLinearColor(0.011f, 0.028f, 0.058f, 1.f);

        Atmo.SunColor = FLinearColor(1.00f, 0.97f, 0.94f, 1.f);
        Atmo.SunIntensityLux = 8.6f;
        Atmo.SunPitchDeg = -26.f;
        Atmo.SunYawDeg = -42.f;
        Atmo.SkyLightTint = FLinearColor(0.76f, 0.86f, 1.00f, 1.f);
        Atmo.SkyLightIntensity = 1.38f;
        Atmo.FogInscattering = FLinearColor(0.62f, 0.72f, 0.85f, 1.f);
        Atmo.FogDensity = 0.0046f;
        Atmo.FogStartDistance = 4600.f;
        Atmo.ColorSaturation = FVector4(0.98, 1.00, 1.04, 1.0);
        Atmo.ColorContrast = FVector4(1.06, 1.06, 1.07, 1.0);
        Atmo.ColorGain = FVector4(0.98, 1.00, 1.03, 1.0);
        Atmo.RayleighScatteringScale = 0.042f;
        Atmo.RayleighScatteringColor = FLinearColor(0.135f, 0.365f, 1.00f, 1.f);
        Atmo.MultiScatteringFactor = 1.15f;
        Atmo.MieScatteringScale = 0.0022f;
    }
    else if (bMedLevantTheater)
    {
        // Arab Salim / South Lebanon Mediterranean Levant Hills: warm sunlit limestone, olive-green terraces & golden azure sky
        BiomeTint = FLinearColor(0.88f, 0.92f, 0.72f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.84f, 0.78f, 0.64f, 1.f);
        SnowAmount = 0.0f;
        AridityAmount = 0.28f;
        UrbanAmount = 0.12f;
        SunTempK = 5300.f;
        WaterShallow = FLinearColor(0.042f, 0.165f, 0.205f, 1.f);
        WaterDeep = FLinearColor(0.012f, 0.048f, 0.088f, 1.f);

        Atmo.SunColor = FLinearColor(1.00f, 0.94f, 0.82f, 1.f);
        Atmo.SunIntensityLux = 9.0f;
        Atmo.SunPitchDeg = -29.f;
        Atmo.SunYawDeg = -46.f;
        Atmo.SkyLightTint = FLinearColor(0.92f, 0.94f, 0.98f, 1.f);
        Atmo.SkyLightIntensity = 1.38f;
        Atmo.FogInscattering = FLinearColor(0.76f, 0.78f, 0.74f, 1.f);
        Atmo.FogDensity = 0.0044f;
        Atmo.FogStartDistance = 5000.f;
        Atmo.ColorSaturation = FVector4(1.06, 1.06, 1.02, 1.0);
        Atmo.ColorContrast = FVector4(1.06, 1.06, 1.05, 1.0);
        Atmo.ColorGain = FVector4(1.02, 1.01, 0.98, 1.0);
        Atmo.RayleighScatteringScale = 0.035f;
        Atmo.RayleighScatteringColor = FLinearColor(0.24f, 0.46f, 0.92f, 1.f);
        Atmo.MultiScatteringFactor = 1.12f;
        Atmo.MieScatteringScale = 0.0048f;
    }
    else if (bDesertLevantTheater)
    {
        // Desert / Strait / Gaza / Suez / DesertStorm: warm sandy ochre + dusty golden-hour desert sun
        BiomeTint = FLinearColor(1.12f, 0.96f, 0.76f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.96f, 0.84f, 0.66f, 1.f);
        SnowAmount = 0.0f;
        AridityAmount = 0.85f;
        UrbanAmount = (IdL == TEXT("gaza") || BiomeStr.Contains(TEXT("urban"))) ? 0.55f : 0.0f;
        SunTempK = 5150.f;

        Atmo.SunColor = FLinearColor(1.00f, 0.91f, 0.78f, 1.f);
        Atmo.SunIntensityLux = 8.8f;
        Atmo.SunPitchDeg = -27.f;
        Atmo.SunYawDeg = -48.f;
        Atmo.SkyLightTint = FLinearColor(0.96f, 0.92f, 0.86f, 1.f);
        Atmo.SkyLightIntensity = 1.32f;
        Atmo.FogInscattering = FLinearColor(0.84f, 0.72f, 0.56f, 1.f);
        Atmo.FogDensity = 0.0052f;
        Atmo.FogStartDistance = 4800.f;
        Atmo.ColorSaturation = FVector4(1.06, 1.04, 1.00, 1.0);
        Atmo.ColorContrast = FVector4(1.07, 1.06, 1.05, 1.0);
        Atmo.ColorGain = FVector4(1.02, 1.00, 0.96, 1.0);
        Atmo.RayleighScatteringScale = 0.028f;
        Atmo.RayleighScatteringColor = FLinearColor(0.32f, 0.44f, 0.72f, 1.f);
        Atmo.MultiScatteringFactor = 0.92f;
        Atmo.MieScatteringScale = 0.0095f;
    }
    else if (bUrbanMetroTheater)
    {
        // Urban Metro / Dnipro / Downtown Metro: weathered concrete-asphalt + moody CoH3/MW crisp overcast-sun break
        BiomeTint = FLinearColor(0.80f, 0.80f, 0.82f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.68f, 0.69f, 0.71f, 1.f);
        SnowAmount = 0.0f;
        AridityAmount = 0.0f;
        UrbanAmount = 0.75f;
        SunTempK = 5500.f;
        WaterShallow = FLinearColor(0.032f, 0.095f, 0.118f, 1.f);
        WaterDeep = FLinearColor(0.012f, 0.032f, 0.052f, 1.f);

        Atmo.SunColor = FLinearColor(0.96f, 0.96f, 0.98f, 1.f);
        Atmo.SunIntensityLux = 8.2f;
        Atmo.SunPitchDeg = -28.f;
        Atmo.SunYawDeg = -52.f;
        Atmo.SkyLightTint = FLinearColor(0.84f, 0.89f, 0.96f, 1.f);
        Atmo.SkyLightIntensity = 1.36f;
        Atmo.FogInscattering = FLinearColor(0.58f, 0.65f, 0.74f, 1.f);
        Atmo.FogDensity = 0.0048f;
        Atmo.FogStartDistance = 4500.f;
        Atmo.ColorSaturation = FVector4(0.96, 0.98, 1.02, 1.0);
        Atmo.ColorContrast = FVector4(1.07, 1.07, 1.08, 1.0);
        Atmo.ColorGain = FVector4(0.99, 1.00, 1.02, 1.0);
        Atmo.RayleighScatteringScale = 0.034f;
        Atmo.RayleighScatteringColor = FLinearColor(0.19f, 0.40f, 0.88f, 1.f);
        Atmo.MultiScatteringFactor = 1.02f;
        Atmo.MieScatteringScale = 0.0052f;
    }
    else if (bCoastalSubtropicalTheater)
    {
        // Subtropical Coastal / Taiwan / Panama Canal / Gibraltar: bright humid coastal sun + turquoise-blue horizon haze
        BiomeTint = FLinearColor(0.82f, 0.96f, 0.76f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.84f, 0.84f, 0.68f, 1.f);
        SnowAmount = 0.0f;
        AridityAmount = 0.0f;
        UrbanAmount = 0.0f;
        SunTempK = 5400.f;
        WaterShallow = FLinearColor(0.048f, 0.205f, 0.215f, 1.f);
        WaterDeep = FLinearColor(0.012f, 0.054f, 0.092f, 1.f);

        Atmo.SunColor = FLinearColor(1.00f, 0.96f, 0.88f, 1.f);
        Atmo.SunIntensityLux = 9.2f;
        Atmo.SunPitchDeg = -31.f;
        Atmo.SunYawDeg = -44.f;
        Atmo.SkyLightTint = FLinearColor(0.86f, 0.95f, 1.00f, 1.f);
        Atmo.SkyLightIntensity = 1.42f;
        Atmo.FogInscattering = FLinearColor(0.52f, 0.70f, 0.82f, 1.f);
        Atmo.FogDensity = 0.0045f;
        Atmo.FogStartDistance = 4900.f;
        Atmo.ColorSaturation = FVector4(1.08, 1.08, 1.06, 1.0);
        Atmo.ColorContrast = FVector4(1.06, 1.06, 1.06, 1.0);
        Atmo.ColorGain = FVector4(1.01, 1.01, 1.00, 1.0);
        Atmo.RayleighScatteringScale = 0.039f;
        Atmo.RayleighScatteringColor = FLinearColor(0.16f, 0.48f, 1.00f, 1.f);
        Atmo.MultiScatteringFactor = 1.22f;
        Atmo.MieScatteringScale = 0.0068f;
    }
    else if (bTemperateGreenTheater)
    {
        // Lush European Meadow / Fulda Gap / Suwalki Gap: moody CoH3/MW crisp European overcast-sun break + slate-blue depth
        BiomeTint = bForceAutumn ? FLinearColor(1.02f, 0.84f, 0.62f, 1.f) : FLinearColor(0.74f, 0.92f, 0.62f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.70f, 0.68f, 0.56f, 1.f);
        SnowAmount = 0.0f;
        AridityAmount = 0.0f;
        UrbanAmount = 0.0f;
        SunTempK = 5650.f;
        WaterShallow = FLinearColor(0.038f, 0.125f, 0.155f, 1.f);
        WaterDeep = FLinearColor(0.012f, 0.040f, 0.068f, 1.f);

        Atmo.SunColor = FLinearColor(0.96f, 0.96f, 0.98f, 1.f);
        Atmo.SunIntensityLux = 8.2f;
        Atmo.SunPitchDeg = -28.f;
        Atmo.SunYawDeg = -52.f;
        Atmo.SkyLightTint = FLinearColor(0.84f, 0.89f, 0.96f, 1.f);
        Atmo.SkyLightIntensity = 1.36f;
        Atmo.FogInscattering = FLinearColor(0.58f, 0.65f, 0.74f, 1.f);
        Atmo.FogDensity = 0.0048f;
        Atmo.FogStartDistance = 4500.f;
        Atmo.ColorSaturation = FVector4(0.96, 0.98, 1.02, 1.0);
        Atmo.ColorContrast = FVector4(1.07, 1.07, 1.08, 1.0);
        Atmo.ColorGain = FVector4(0.99, 1.00, 1.02, 1.0);
        Atmo.RayleighScatteringScale = 0.038f;
        Atmo.RayleighScatteringColor = FLinearColor(0.16f, 0.42f, 0.98f, 1.f);
        Atmo.MultiScatteringFactor = 1.08f;
        Atmo.MieScatteringScale = 0.0036f;
    }
    else if (BiomeStr.Contains(TEXT("arid_mountain")) || ThemeL == TEXT("mountain"))
    {
        // Arid Mountain: sun-baked terracotta shale & highland ochre
        BiomeTint = FLinearColor(1.06f, 0.92f, 0.74f, 1.f);
        PrimaryTint = BiomeTint;
        SecondaryTint = FLinearColor(0.84f, 0.75f, 0.64f, 1.f);
        SnowAmount = 0.08f;
        AridityAmount = 0.75f;
        UrbanAmount = 0.0f;
        SunTempK = 5450.f;

        Atmo.SunColor = FLinearColor(1.00f, 0.91f, 0.78f, 1.f);
        Atmo.SunIntensityLux = 8.8f;
        Atmo.SunPitchDeg = -27.f;
        Atmo.SunYawDeg = -48.f;
        Atmo.SkyLightTint = FLinearColor(0.94f, 0.91f, 0.86f, 1.f);
        Atmo.SkyLightIntensity = 1.32f;
        Atmo.FogInscattering = FLinearColor(0.84f, 0.72f, 0.56f, 1.f);
        Atmo.FogDensity = 0.0050f;
        Atmo.FogStartDistance = 4800.f;
        Atmo.ColorSaturation = FVector4(1.05, 1.03, 1.00, 1.0);
        Atmo.ColorContrast = FVector4(1.07, 1.06, 1.05, 1.0);
        Atmo.ColorGain = FVector4(1.02, 1.00, 0.96, 1.0);
        Atmo.RayleighScatteringScale = 0.031f;
        Atmo.RayleighScatteringColor = FLinearColor(0.26f, 0.43f, 0.82f, 1.f);
        Atmo.MultiScatteringFactor = 0.98f;
        Atmo.MieScatteringScale = 0.0065f;
    }
    else
    {
        // Default arid coastal warm ochre
        BiomeTint = FLinearColor(1.12f, 0.96f, 0.76f, 1.f);
        PrimaryTint = BiomeTint;
        AridityAmount = 0.85f;

        Atmo.SunColor = FLinearColor(1.00f, 0.91f, 0.78f, 1.f);
        Atmo.SunIntensityLux = 8.8f;
        Atmo.SunPitchDeg = -27.f;
        Atmo.SunYawDeg = -48.f;
        Atmo.SkyLightTint = FLinearColor(0.96f, 0.92f, 0.86f, 1.f);
        Atmo.SkyLightIntensity = 1.32f;
        Atmo.FogInscattering = FLinearColor(0.84f, 0.72f, 0.56f, 1.f);
        Atmo.FogDensity = 0.0052f;
        Atmo.FogStartDistance = 4800.f;
        Atmo.ColorSaturation = FVector4(1.06, 1.04, 1.00, 1.0);
        Atmo.ColorContrast = FVector4(1.07, 1.06, 1.05, 1.0);
        Atmo.ColorGain = FVector4(1.02, 1.00, 0.96, 1.0);
        Atmo.RayleighScatteringScale = 0.029f;
        Atmo.RayleighScatteringColor = FLinearColor(0.30f, 0.44f, 0.76f, 1.f);
        Atmo.MultiScatteringFactor = 0.94f;
        Atmo.MieScatteringScale = 0.0085f;
    }
    if (bShowWater && (IdL == TEXT("arctic") || IdL == TEXT("donbas") || IdL == TEXT("dmziron") || IdL == TEXT("dnipro")))
    {
        WaterShallow = ActiveTheaterProfile.WaterShallowColor;
        WaterDeep = ActiveTheaterProfile.WaterDeepColor;
    }
    ActiveTheaterAtmo = Atmo;

    // Only keep baked WW3_Main.umap static desert mud-huts / sand slabs / ochre boulders visible on desert/arid/mideast maps!
    const bool bShowBakedDesertProps = !bSnowTheater && !bMedLevantTheater && !bUrbanMetroTheater
        && !bCoastalSubtropicalTheater && !bTemperateGreenTheater
        && (bDesertLevantTheater || BiomeStr.Contains(TEXT("desert")) || BiomeStr.Contains(TEXT("mideast"))
            || BiomeStr.Contains(TEXT("sand")) || BiomeStr.Contains(TEXT("arid"))
            || ThemeL == TEXT("desert") || ThemeL == TEXT("arid") || ThemeL == TEXT("sand"));

    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        UStaticMeshComponent* SMC = It->GetStaticMeshComponent();
        if (!SMC) continue;
        FString Name = It->GetName();
#if WITH_EDITOR
        Name += TEXT(" ") + It->GetActorLabel();
#endif
        UMaterialInterface* Mat0 = SMC->GetMaterial(0);
        const FString MatName = Mat0 ? Mat0->GetName() : FString();
        const FString CurMeshName = SMC->GetStaticMesh() ? SMC->GetStaticMesh()->GetName() : FString();
        const bool bIsGround = Name.Contains(TEXT("Battlefield_Ground"))
            || CurMeshName.Contains(TEXT("SM_WW3_StraitsOfThunder_Terrain"))
            || CurMeshName.Contains(TEXT("SM_WW3_Theater_"))
            || CurMeshName.Contains(TEXT("SM_WW3_Terrain_"))
            || MatName.Contains(TEXT("M_WW3_CoH3_Terrain"));
        const bool bIsWater  = Name.Contains(TEXT("WaterPlane")) || Name.Contains(TEXT("WW3_Env_WaterPlane")) || MatName.Contains(TEXT("M_WW3_CoH3_Water"));
        const bool bIsWaterAssocProp =
            Name.Contains(TEXT("WW3_Env_ShoreFoam")) || Name.Contains(TEXT("ShoreFoam")) || MatName.Contains(TEXT("M_WW3_ShoreFoam")) ||
            Name.Contains(TEXT("WW3_Env_BridgeDeck")) || Name.Contains(TEXT("WW3_Env_BridgeRail")) ||
            Name.Contains(TEXT("WW3_Env_BridgeCap"))  || Name.Contains(TEXT("WW3_Env_BridgePost")) ||
            Name.Contains(TEXT("WW3_Env_BridgeGlobe"))|| Name.Contains(TEXT("WW3_Env_BridgePier")) ||
            Name.Contains(TEXT("WW3_Env_BridgeAbut")) || Name.Contains(TEXT("WW3_Env_Bridge")) ||
            MatName.Contains(TEXT("M_WW3_BridgeDeck"));
        const bool bIsBakedDesertProp =
            Name.Contains(TEXT("WW3_Env_VillH"))
            || Name.Contains(TEXT("WW3_Env_Boulder"))
            || Name.Contains(TEXT("WW3_Pass3_"));

        if (bIsGround)
        {
            if (TargetTerrainMesh && SMC->GetStaticMesh() != TargetTerrainMesh)
            {
                UMaterialInterface* PrevTerrainMat = Mat0;
                if (SMC->Mobility != EComponentMobility::Movable)
                {
                    SMC->SetMobility(EComponentMobility::Movable);
                }
                SMC->SetStaticMesh(TargetTerrainMesh);
                if (PrevTerrainMat && MatName.Contains(TEXT("M_WW3_CoH3_Terrain")))
                {
                    SMC->SetMaterial(0, PrevTerrainMat);
                }
                SMC->RecreatePhysicsState();
                bSwappedTerrainMesh = true;
            }
            if (UMaterialInstanceDynamic* MID = SMC->CreateAndSetMaterialInstanceDynamic(0))
            {
                const bool bIsDemTerrain = (SMC->GetStaticMesh() && SMC->GetStaticMesh()->GetName().Contains(TEXT("SM_WW3_Terrain_")));
                MID->SetVectorParameterValue(TEXT("BiomeTint"), BiomeTint);
                MID->SetVectorParameterValue(TEXT("GroundTint"), PrimaryTint);
                MID->SetVectorParameterValue(TEXT("SecondaryTint"), SecondaryTint);
                MID->SetScalarParameterValue(TEXT("SnowAmount"), SnowAmount);
                MID->SetScalarParameterValue(TEXT("SnowBlend"), SnowAmount);
                MID->SetScalarParameterValue(TEXT("AridityAmount"), AridityAmount);
                MID->SetScalarParameterValue(TEXT("UrbanAmount"), UrbanAmount);
                MID->SetScalarParameterValue(TEXT("UseVertexSplat"), bIsDemTerrain ? 1.0f : 0.0f);
            }
        }
        else if (bIsWater)
        {
            It->SetActorHiddenInGame(!bShowWater);
            // ALWAYS keep WaterPlane collision disabled so NavGrid traces hit the real terrain mesh below (never mark entire coastal maps as water!)
            It->SetActorEnableCollision(false);
            SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            if (bShowWater)
            {
                if (UMaterialInstanceDynamic* WMID = SMC->CreateAndSetMaterialInstanceDynamic(0))
                {
                    WMID->SetVectorParameterValue(TEXT("ShallowColor"), WaterShallow);
                    WMID->SetVectorParameterValue(TEXT("DeepColor"), WaterDeep);
                }
            }
        }
        else if (bIsWaterAssocProp)
        {
            // Dry maps must NEVER show bridges, piers, abutments, lamp posts, or floating shore foam over a dry trench!
            It->SetActorHiddenInGame(!bShowWater);
            It->SetActorEnableCollision(bShowWater);
        }
        else if (bIsBakedDesertProp)
        {
            // Hide baked WW3_Main desert mud-huts, ochre boulders & sand slabs on non-desert maps!
            It->SetActorHiddenInGame(!bShowBakedDesertProps);
            It->SetActorEnableCollision(bShowBakedDesertProps);
        }
    }
    if (bSwappedTerrainMesh)
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            PathSys->ResetNavigation();
            PathSys->BuildNavigationGridFromWorld(bShowWater);
        }
    }
    // Re-apply SelectedConditionIndex & weather lighting/fog cleanly on top of map theme
    ApplyConditionAndWeatherVisuals(true);
}

void AWW3GameMode::PushTacticalAlert(const FString& Title, const FString& Detail, const FVector& WorldLoc, const FLinearColor& Accent, float Duration)
{
    // Suppress PERK UNLOCKED / TECH FORK toast banners during Tutorial startup so Step 1/7 starts clean
    if (MatchMode == EWW3MatchMode::Tutorial && MatchTime < 2.0f)
    {
        const FString TL = Title.ToLower();
        if (TL.Contains(TEXT("perk unlocked")) || TL.Contains(TEXT("tech fork")))
        {
            return;
        }
    }
    // Suppress opening sector/territory loss toast spam during first 5s of match startup
    if (MatchTime < 5.0f)
    {
        const FString TL = Title.ToLower();
        if (TL.Contains(TEXT("sector")) || TL.Contains(TEXT("town")) || TL.Contains(TEXT("captur")) || TL.Contains(TEXT("lost")) || TL.Contains(TEXT("losing")))
        {
            return;
        }
    }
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
    if (!Victim) return;
    const bool bIsBase = Victim->IsBuilding();
    // Separate siege/base alert cooldown from stray infantry fire cooldown so infantry hits NEVER suppress BaseUnderAttack siege music heat!
    float& ActiveCooldown = bIsBase ? BaseUnderAttackAlertCooldown : TroopsUnderFireAlertCooldown;
    if (ActiveCooldown > 0.f) return;
    ActiveCooldown = bIsBase ? 6.5f : 7.5f;
    PushTacticalAlert(
        bIsBase ? TEXT("BASE UNDER ATTACK!") : TEXT("FORCES ENGAGED"),
        Victim->Def.Name,
        Victim->GetActorLocation(),
        FLinearColor(0.98f, 0.24f, 0.18f, 1.f),
        8.f);

    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayBarkByName(Victim->FactionKey, bIsBase ? TEXT("base_attack") : TEXT("underfire"), Victim->GetActorLocation(), static_cast<int32>(Victim->GetUniqueID() & 0x7FFFFFFFu), 0.95f);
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
        { EWW3CapturableKind::OilDerrick,    Mid + FVector(-2450.f, -680.f, 0.f),  TEXT("/Game/Assets/Cycle1/SM_WW3_OilDerrick") },
        { EWW3CapturableKind::Mine,          Mid + FVector(2450.f,  5450.f, 0.f),  TEXT("/Game/Assets/Cycle11/SM_WW3_Env_OilTankDepot_HD") },
        { EWW3CapturableKind::Quarry,        Mid + FVector(-2450.f, -5450.f, 0.f), TEXT("/Game/Assets/Blocs/West/SM_WW3_W_depot") },
        { EWW3CapturableKind::PowerPlant,    Mid + FVector(-4600.f, 3400.f, 0.f),  TEXT("/Game/Assets/Blocs/East/SM_WW3_E_gen") },
        { EWW3CapturableKind::PowerPlant,    Mid + FVector(4600.f, -3400.f, 0.f),  TEXT("/Game/Assets/Blocs/West/SM_WW3_W_gen") },
        { EWW3CapturableKind::FieldHospital, Mid + FVector(-4600.f, -3400.f, 0.f), TEXT("/Game/Assets/BakedModels/tent/tent/StaticMeshes/tent") },
        { EWW3CapturableKind::FieldHospital, Mid + FVector(4600.f, 3400.f, 0.f),   TEXT("/Game/Assets/BakedModels/tent/tent/StaticMeshes/tent") }
    };

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto GroundAt = [&](const FVector& InPos) -> FVector
    {
        FHitResult Hit;
        FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3SiteGround), true);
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
            if (!Mesh && S.Kind == EWW3CapturableKind::OilDerrick)
            {
                Mesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/watertower/watertower/StaticMeshes/watertower"), NAME_None);
            }
            Act->InitSite(S.Kind, Id, Mesh, PlaneMesh, GetTacticalRingMaterial());
            CapturableActors.Add(Act);
        }
    }

    // Spawn CoH3 directional cover props (real 3D sandbag walls + verified Poly Haven photogrammetry chainlink fences & barrels!)
    UStaticMesh* SandbagMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
    UStaticMesh* FenceMesh   = ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_modular_chainlink_fence/modular_chainlink_fence_1k/StaticMeshes/modular_chainlink_fence"), NAME_None);
    if (!FenceMesh) FenceMesh = ResolveMesh(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_SuburbFenceYard"), NAME_None);
    if (!FenceMesh) FenceMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/fence/fence/StaticMeshes/fence"), NAME_None);
    UStaticMesh* CrateMesh   = ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_Barrel_01/Barrel_01_1k/StaticMeshes/ph_Barrel_01"), NAME_None);
    if (!CrateMesh) CrateMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/barrel/barrel/StaticMeshes/barrel"), NAME_None);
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
            const float MaxE = FMath::Max3<float>(static_cast<float>(B.BoxExtent.X), static_cast<float>(B.BoxExtent.Y), FMath::Max<float>(static_cast<float>(B.BoxExtent.Z), 1.f)) * 2.f;
            const float S = FMath::Clamp(TargetSpanUU / MaxE, 0.05f, 12.f);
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
        const FVector TLoc = GroundAt(FVector(FMath::Cos(Ang) * RadX, FMath::Sin(Ang) * RadY, 0.f));
        if (TLoc.Z < -20.f) continue;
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
            const float MaxH = FMath::Max3<float>(static_cast<float>(B.BoxExtent.X) * 2.f, static_cast<float>(B.BoxExtent.Y) * 2.f, FMath::Max<float>(static_cast<float>(B.BoxExtent.Z) * 2.f, 1.f));
            const float S = FMath::Clamp(((PM == ContMesh) ? 620.f : 440.f) / MaxH, 0.05f, 12.f);
            SMC->SetWorldScale3D(FVector(S));
            const float BottomZ = (static_cast<float>(B.Origin.Z) - static_cast<float>(B.BoxExtent.Z)) * S;
            TA->SetActorLocation(FVector(TLoc.X, TLoc.Y, TLoc.Z - BottomZ));
            BattlefieldProps.Add(TA);
        }
    }
}

void AWW3GameMode::SpawnCoH3EnvironmentDressing(const FVector& Base0, const FVector& Base1)
{
    // Skip visual-only photogrammetry HISM dressing in headless/NullRHI soak tests so 500v500 soak stays < 4ms
    if (!FApp::CanEverRender())
    {
        return;
    }
    UWorld* W = GetWorld();
    if (!W)
    {
        return;
    }
    if (IsValid(CoH3DressingHost))
    {
        CoH3DressingHost->Destroy();
        CoH3DressingHost = nullptr;
    }

    FActorSpawnParameters HostParams;
    HostParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    CoH3DressingHost = W->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, HostParams);
    if (!CoH3DressingHost)
    {
        return;
    }
    USceneComponent* RootComp = NewObject<USceneComponent>(CoH3DressingHost, TEXT("CoH3DressingRoot"));
    RootComp->SetMobility(EComponentMobility::Static);
    CoH3DressingHost->SetRootComponent(RootComp);
    RootComp->RegisterComponent();

    const FWW3MapDef* CurMap = GetCurrentMap();
    const FName Theme = CurMap ? CurMap->Theme : TEXT("desert");
    const FString MapIdL = CurMap ? CurMap->Id.ToString().ToLower() : FString();
    const FString ThemeL = Theme.ToString().ToLower();
    const FString BiomeStr = (!ActiveOsmMapData.Biome.IsEmpty() ? ActiveOsmMapData.Biome : ActiveTheaterProfile.BiomeKey.ToString()).ToLower();
    const bool bIsColdBiome =
        MapIdL == TEXT("korean_dmz") || MapIdL == TEXT("dmz") || MapIdL == TEXT("dmziron")
        || MapIdL == TEXT("kashmir_lac") || MapIdL == TEXT("kashmir") || MapIdL == TEXT("kashmir_siachen") || MapIdL.Contains(TEXT("alps"))
        || MapIdL == TEXT("arctic") || MapIdL == TEXT("arctic_convoy") || MapIdL == TEXT("taiga") || MapIdL == TEXT("siberian_taiga")
        || MapIdL == TEXT("murmansk") || MapIdL == TEXT("lofoten") || MapIdL == TEXT("salang_pass") || MapIdL == TEXT("salang")
        || MapIdL == TEXT("finland_karelia") || MapIdL == TEXT("moscow_river")
        || BiomeStr.Contains(TEXT("arctic")) || BiomeStr.Contains(TEXT("alpine")) || BiomeStr.Contains(TEXT("snow"))
        || ThemeL == TEXT("snow") || ThemeL == TEXT("arctic") || SelectedSeasonIndex == 3;
    const bool bIsGazaMap = (MapIdL == TEXT("gaza"));
    const bool bIsArabSalimMap = (MapIdL == TEXT("arab_salim") || MapIdL.Contains(TEXT("arab_salim")));
    const bool bIsLevantBiome = !bIsColdBiome && (bIsArabSalimMap || (BiomeStr.Contains(TEXT("levant")) && !bIsGazaMap && !BiomeStr.Contains(TEXT("urban_levant"))));
    const bool bIsDesertBiome = !bIsColdBiome && !bIsLevantBiome && (
        bIsGazaMap || MapIdL == TEXT("strait") || MapIdL.Contains(TEXT("hormuz")) || MapIdL == TEXT("suez") || MapIdL == TEXT("suez_canal")
        || MapIdL == TEXT("sinai_suez_south") || MapIdL == TEXT("yemen_aden_port")
        || BiomeStr.Contains(TEXT("desert")) || BiomeStr.Contains(TEXT("arid")) || BiomeStr.Contains(TEXT("urban_levant"))
        || ThemeL == TEXT("desert") || ThemeL == TEXT("arid"));
    const bool bIsAridBiome = bIsDesertBiome;
    const bool bIsUrbanBiome = !bIsColdBiome && !bIsLevantBiome && (
        bIsGazaMap || MapIdL == TEXT("downtown_metro") || MapIdL == TEXT("dnipro") || MapIdL == TEXT("aleppo")
        || MapIdL == TEXT("donbas_industrial") || MapIdL == TEXT("manhattan_bridges") || MapIdL == TEXT("seoul_han_river")
        || BiomeStr.Contains(TEXT("urban")) || ThemeL == TEXT("urban") || ThemeL == TEXT("city"));
    const bool bIsTropicalBiome = !bIsColdBiome && !bIsDesertBiome && !bIsLevantBiome && (
        MapIdL == TEXT("taiwan") || MapIdL.Contains(TEXT("taiwan")) || MapIdL.Contains(TEXT("panama")) || MapIdL == TEXT("south_china_sea")
        || MapIdL.Contains(TEXT("okinawa")) || MapIdL == TEXT("singapore_malacca") || MapIdL == TEXT("caribbean")
        || BiomeStr.Contains(TEXT("tropical")) || BiomeStr.Contains(TEXT("pacific")));
    const bool bIsTemperate = !bIsColdBiome && !bIsDesertBiome && !bIsLevantBiome && !bIsUrbanBiome && !bIsTropicalBiome && (
        MapIdL.Contains(TEXT("suwalki")) || MapIdL.Contains(TEXT("fulda")) || MapIdL == TEXT("donbas") || MapIdL == TEXT("donbas_steppe")
        || BiomeStr.Contains(TEXT("temperate")) || BiomeStr.Contains(TEXT("europe"))
        || ThemeL == TEXT("temperate") || ThemeL == TEXT("forest") || ThemeL == TEXT("euro") || ThemeL == TEXT("green"));
    const bool bSuppressLushDeciduous = bIsColdBiome || bIsDesertBiome || bIsUrbanBiome;
    const uint32 MapSeed = CurMap ? GetTypeHash(CurMap->Id) : 20261226u;
    FRandomStream Rng(static_cast<int32>((MapSeed ^ 0x5A17C03Du) & 0x7FFFFFFFu));
    ActiveOsmMapData.SpawnedDistrictBuildings = 0;
    ActiveOsmMapData.SpawnedLandmarks = 0;
    ActiveOsmMapData.SpawnedRoadSegments = 0;
    ActiveOsmMapData.SpawnedStreetProps = 0;
    ActiveOsmMapData.SettlementObstacles.Reset();
    ActiveOsmMapData.SettlementCenters.Reset();

    // Build exact exclusion circles around every spawned building, town center, and capturable site
    struct FExclZone { FVector2D Pos; float LargeR; float SmallR; };
    TArray<FExclZone> ExclZones;
    ExclZones.Reserve(Entities.Num() + TownActors.Num() + CapturableActors.Num() + 4);
    for (AWW3Entity* E : Entities)
    {
        if (!IsValid(E) || !E->IsAlive()) continue;
        const FVector EL = E->GetActorLocation();
        if (E->IsBuilding())
        {
            const float R = E->GetSelectRadius();
            ExclZones.Add({ FVector2D(EL.X, EL.Y), R + 320.f, R + 90.f });
        }
        else
        {
            ExclZones.Add({ FVector2D(EL.X, EL.Y), 260.f, 80.f });
        }
    }
    TArray<FVector> TownCenters;
    for (AWW3TownSectorActor* TA : TownActors)
    {
        if (!IsValid(TA)) continue;
        const FVector TL = TA->GetActorLocation();
        TownCenters.Add(TL);
        ExclZones.Add({ FVector2D(TL.X, TL.Y), 1080.f, 480.f });
    }
    for (AWW3CapturableActor* CA : CapturableActors)
    {
        if (!IsValid(CA)) continue;
        const FVector CL = CA->GetActorLocation();
        ExclZones.Add({ FVector2D(CL.X, CL.Y), 760.f, 340.f });
    }

    // Pre-register Cycle 2 Hero Landmark exclusion BEFORE any cliff rocks, boulders, containers, or trees spawn!
    if (ActiveOsmMapData.bHasHeroLandmark && !ActiveOsmMapData.HeroLandmark.IsEmpty())
    {
        ExclZones.Add({ ActiveOsmMapData.HeroLandmarkPos2D, 2750.f, 1650.f });
    }

    auto IsBlocked = [&](float X, float Y, bool bSmallFoliage) -> bool
    {
        const FVector2D P(X, Y);
        // Keep central main road corridor clear for vehicles (allow grass right up to shoulders!)
        if (!bSmallFoliage && FMath::Abs(Y) < 560.f && FMath::Abs(X) < 12400.f)
        {
            return true;
        }
        if (bSmallFoliage && FMath::Abs(Y) < 340.f && FMath::Abs(X) < 12000.f)
        {
            return true;
        }
        for (const FExclZone& Z : ExclZones)
        {
            const float R = bSmallFoliage ? Z.SmallR : Z.LargeR;
            if (FVector2D::DistSquared(P, Z.Pos) < R * R)
            {
                return true;
            }
        }
        return false;
    };

    const bool bMapHasWater = ActiveTheaterProfile.bHasSeaChannel && (CurMap ? CurMap->bHasWater : true);
    UStaticMeshComponent* TerrainSMC = nullptr;
    for (TActorIterator<AStaticMeshActor> It(W); It; ++It)
    {
        UStaticMeshComponent* SMC = It->GetStaticMeshComponent();
        if (!SMC || !SMC->GetStaticMesh()) continue;
        FString Lbl = It->GetName();
#if WITH_EDITOR
        Lbl += TEXT(" ") + It->GetActorLabel();
#endif
        const FString MName = SMC->GetStaticMesh()->GetName();
        const FString Mat0Name = SMC->GetMaterial(0) ? SMC->GetMaterial(0)->GetName() : FString();
        if (Lbl.Contains(TEXT("Battlefield_Ground")) || MName.Contains(TEXT("SM_WW3_StraitsOfThunder_Terrain")) || MName.Contains(TEXT("SM_WW3_Theater_")) || MName.Contains(TEXT("SM_WW3_Terrain_")) || Mat0Name.Contains(TEXT("M_WW3_CoH3_Terrain")))
        {
            TerrainSMC = SMC;
            break;
        }
    }

    // Strict terrain-only trace: mathematically impossible to hit WaterPlane, BridgeDeck, ShoreFoam, or buildings!
    auto TraceGround = [&](float X, float Y, float& OutZ, FVector& OutNormal, bool bAllowShoreline = false) -> bool
    {
        if (bMapHasWater && !bAllowShoreline && FMath::Abs(X) < 2250.f)
        {
            return false; // Never place vegetation, ruins, or crates inside the central sea channel / bridge span!
        }
        FHitResult Hit;
        FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3CoH3DressTrace), true);
        bool bHit = false;
        if (TerrainSMC)
        {
            bHit = TerrainSMC->LineTraceComponent(Hit, FVector(X, Y, 6000.f), FVector(X, Y, -2500.f), Q);
        }
        else
        {
            bHit = W->LineTraceSingleByObjectType(Hit, FVector(X, Y, 6000.f), FVector(X, Y, -2500.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q);
            if (bHit && Hit.GetActor())
            {
                const FString HitName = Hit.GetActor()->GetName();
                if (HitName.Contains(TEXT("Water")) || HitName.Contains(TEXT("Bridge")) || HitName.Contains(TEXT("Shore")))
                {
                    return false;
                }
            }
        }
        if (!bHit) return false;
        OutZ = static_cast<float>(Hit.ImpactPoint.Z);
        OutNormal = Hit.ImpactNormal;
        const float MinAllowedZ = bAllowShoreline ? -48.f : -12.f;
        if (OutZ < MinAllowedZ) return false;
        return true;
    };

    struct FHismPool
    {
        UHierarchicalInstancedStaticMeshComponent* Comp = nullptr;
        UStaticMesh* Mesh = nullptr;
        float RefSpan = 100.f;
        float HeightSpan = 100.f;
        float MinZ = 0.f;
        bool bUseHeightNorm = false;
    };

    TMap<FString, TUniquePtr<FHismPool>> Pools;
    int32 PoolIdx = 0;

    auto GetPool = [&](const TCHAR* AssetPath, bool bCastShadow, int32 StartCull, int32 EndCull, bool bHeightNorm) -> FHismPool*
    {
        const FString Key(AssetPath);
        if (TUniquePtr<FHismPool>* Existing = Pools.Find(Key))
        {
            return (Existing->IsValid() && (*Existing)->Comp) ? Existing->Get() : nullptr;
        }
        TUniquePtr<FHismPool> NewPool = MakeUnique<FHismPool>();
        UStaticMesh* SM = ResolveMesh(Key, NAME_None);
        if (SM)
        {
            UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(
                CoH3DressingHost, FName(*FString::Printf(TEXT("CoH3_HISM_%d"), PoolIdx++)));
            HISM->SetupAttachment(RootComp);
            HISM->SetMobility(EComponentMobility::Static);
            HISM->SetStaticMesh(SM);
            HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            HISM->SetGenerateOverlapEvents(false);
            HISM->SetCanEverAffectNavigation(false);
            HISM->SetCastShadow(bCastShadow);
            HISM->bAffectDistanceFieldLighting = false;
            if (EndCull > 0)
            {
                HISM->SetCullDistances(StartCull, EndCull);
            }
            HISM->RegisterComponent();

            const FBoxSphereBounds B = SM->GetBounds();
            const float ExX = static_cast<float>(B.BoxExtent.X) * 2.f;
            const float ExY = static_cast<float>(B.BoxExtent.Y) * 2.f;
            const float ExZ = FMath::Max<float>(static_cast<float>(B.BoxExtent.Z) * 2.f, 1.f);
            NewPool->Comp = HISM;
            NewPool->Mesh = SM;
            NewPool->RefSpan = FMath::Max3<float>(ExX, ExY, ExZ);
            NewPool->HeightSpan = ExZ;
            NewPool->MinZ = static_cast<float>(B.Origin.Z) - static_cast<float>(B.BoxExtent.Z);
            NewPool->bUseHeightNorm = bHeightNorm;
        }
        FHismPool* RawPtr = NewPool->Comp ? NewPool.Get() : nullptr;
        Pools.Add(Key, MoveTemp(NewPool));
        return RawPtr;
    };

    int32 TotalInstances = 0;
    auto AddInst = [&](FHismPool* Pool, float X, float Y, float Z, const FVector& GroundN,
                       float TargetCm, float YawDeg, float TiltBlend, float SinkCm,
                       float ScaleXYMul = 1.f, float ScaleZMul = 1.f)
    {
        if (!Pool || !Pool->Comp) return;
        const float Denom = Pool->bUseHeightNorm ? FMath::Max(Pool->HeightSpan, 1.f) : FMath::Max(Pool->RefSpan, 1.f);
        const float BaseS = FMath::Clamp(TargetCm / Denom, 0.01f, 65.f);
        const FVector S3(BaseS * ScaleXYMul, BaseS * ScaleXYMul, BaseS * ScaleZMul);
        const float FlushZ = Z - (Pool->MinZ * S3.Z) - SinkCm;

        FQuat QRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
        if (TiltBlend > 0.01f && GroundN.Z > 0.35f)
        {
            const FVector BlendedN = FMath::Lerp(FVector::UpVector, GroundN.GetSafeNormal(), TiltBlend).GetSafeNormal();
            const FQuat AlignQ = FQuat::FindBetweenNormals(FVector::UpVector, BlendedN);
            QRot = AlignQ * QRot;
        }
        Pool->Comp->AddInstance(FTransform(QRot, FVector(X, Y, FlushZ), S3), true);
        TotalInstances++;
    };

    // Load photogrammetry pools from /Game/Assets/CoH3_Env/ (all 26 CC0 Poly Haven models!)
    // IMPORTANT: Normalize cliffs by max horizontal RefSpan (bHeightNorm=false) so cliffs are ~25-36m wide mesas, NEVER 150m mega-slabs!
    // Gate ochre namaqualand_cliff / coastal_cliff horizon rings ONLY to desert / coastal-rock / mountain / Levant biomes
    // (skip on Arctic, Suwalki, Donbas, Dnipro, DMZ, Taiwan, Panama, and temperate/urban theaters to prevent orange desert slabs!)
    const bool bAllowOchreCliffRing = !bIsColdBiome && !bIsUrbanBiome && !bIsTropicalBiome && !bIsTemperate
        && (bIsDesertBiome || bIsLevantBiome
            || BiomeStr.Contains(TEXT("mountain")) || BiomeStr.Contains(TEXT("rock")) || BiomeStr.Contains(TEXT("coastal_rock"))
            || ThemeL == TEXT("mountain") || ThemeL == TEXT("desert") || ThemeL == TEXT("arid")
            || MapIdL == TEXT("gibraltar") || MapIdL == TEXT("alcatraz_rock"));

    TArray<FHismPool*> CliffPools;
    if (bAllowOchreCliffRing)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/namaqualand_cliff_01"),
            TEXT("/Game/Assets/CoH3_Env/namaqualand_cliff_02"),
            TEXT("/Game/Assets/CoH3_Env/coastal_cliff_01"),
            TEXT("/Game/Assets/CoH3_Env/coastal_cliff_02") })
        {
            if (FHismPool* Pool = GetPool(P, true, 0, 0, false)) CliffPools.Add(Pool);
        }
    }

    TArray<FHismPool*> BoulderPools;
    if (bAllowOchreCliffRing)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/namaqualand_boulder_02"),
            TEXT("/Game/Assets/CoH3_Env/namaqualand_boulder_03"),
            TEXT("/Game/Assets/CoH3_Env/coast_rocks_01"),
            TEXT("/Game/Assets/CoH3_Env/sand_rocks_small_01") })
        {
            if (FHismPool* Pool = GetPool(P, true, 16000, 22000, false)) BoulderPools.Add(Pool);
        }
    }
    else
    {
        // Cool slate/neutral coastal rocks only on Snow/Temperate/Urban/Tropical theaters (never ochre sand boulders!)
        if (FHismPool* Pool = GetPool(TEXT("/Game/Assets/CoH3_Env/coast_rocks_01"), true, 16000, 22000, false)) BoulderPools.Add(Pool);
    }

    TArray<FHismPool*> TreePools;
    if (bIsGazaMap)
    {
        // Gaza: arid urban Levant — skip lush deciduous trees so compounds never look like green jungles
    }
    else if (bIsArabSalimMap || bIsLevantBiome)
    {
        // Arab Salim / South Lebanon Mediterranean Levant hills: olive, Mediterranean pine & cypress mix!
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/fir_tree_01"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_03"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_01") })
        {
            if (FHismPool* Pool = GetPool(P, true, 18000, 25000, true)) TreePools.Add(Pool);
        }
    }
    else if (bIsColdBiome)
    {
        // Snow / Korean DMZ / Alpine / Arctic: sparse dark evergreen conifers ONLY (no summer deciduous trees)
        if (FHismPool* Pool = GetPool(TEXT("/Game/Assets/CoH3_Env/fir_tree_01"), true, 18000, 25000, true)) TreePools.Add(Pool);
    }
    else if (bIsDesertBiome)
    {
        // Desert / Strait / Suez: sparse dry scrub/palm only — never bright-green deciduous canopies
        if (FHismPool* Pool = GetPool(TEXT("/Game/Assets/CoH3_Env/island_tree_01"), true, 18000, 25000, true)) TreePools.Add(Pool);
    }
    else if (bIsUrbanBiome)
    {
        // Urban Metro / Dnipro / Downtown: occasional sparse street tree only (heavily thinned below)
        if (FHismPool* Pool = GetPool(TEXT("/Game/Assets/CoH3_Env/fir_tree_01"), true, 18000, 25000, true)) TreePools.Add(Pool);
    }
    else if (bIsTropicalBiome)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/island_tree_01"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_02"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_03") })
        {
            if (FHismPool* Pool = GetPool(P, true, 18000, 25000, true)) TreePools.Add(Pool);
        }
    }
    else if (bIsTemperate)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/fir_tree_01"),
            TEXT("/Game/Assets/CoH3_Env/jacaranda_tree"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_03") })
        {
            if (FHismPool* Pool = GetPool(P, true, 18000, 25000, true)) TreePools.Add(Pool);
        }
    }
    else
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/island_tree_01"),
            TEXT("/Game/Assets/CoH3_Env/island_tree_03") })
        {
            if (FHismPool* Pool = GetPool(P, true, 18000, 25000, true)) TreePools.Add(Pool);
        }
    }
    // Cycle 11 HD Foliage upgrades: PineTree_HD for temperate/boreal/snow (!bIsAridBiome) & PalmTree_HD for arid/desert/tropical (bIsAridBiome || bIsTropicalBiome)
    if (!bIsGazaMap)
    {
        if (!bIsAridBiome && !bIsTropicalBiome)
        {
            if (FHismPool* PineHD = GetPool(TEXT("/Game/Assets/Cycle11/SM_WW3_Env_PineTree_HD"), true, 18000, 25000, true))
            {
                TreePools.Add(PineHD);
            }
        }
        if (bIsAridBiome || bIsTropicalBiome)
        {
            if (FHismPool* PalmHD = GetPool(TEXT("/Game/Assets/Cycle11/SM_WW3_Env_PalmTree_HD"), true, 18000, 25000, true))
            {
                TreePools.Add(PalmHD);
            }
        }
    }

    TArray<FHismPool*> GrassPools;
    if (!bSuppressLushDeciduous)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/grass_medium_01"),
            TEXT("/Game/Assets/CoH3_Env/grass_medium_02") })
        {
            if (FHismPool* Pool = GetPool(P, false, 11000, 15500, false)) GrassPools.Add(Pool);
        }
    }

    TArray<FHismPool*> ScrubPools;
    if (bIsColdBiome)
    {
        // Snow / Korean DMZ: dry winter twigs only (zero summer green bushes or ferns)
        if (FHismPool* Pool = GetPool(TEXT("/Game/Assets/CoH3_Env/dry_branches_medium_01"), true, 12500, 17500, false)) ScrubPools.Add(Pool);
    }
    else if (bIsDesertBiome || bIsUrbanBiome)
    {
        // Desert / Gaza / Urban Metro: dry arid brush & branches only (no lush ferns)
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/didelta_spinosa"),
            TEXT("/Game/Assets/CoH3_Env/dry_branches_medium_01") })
        {
            if (FHismPool* Pool = GetPool(P, true, 12500, 17500, false)) ScrubPools.Add(Pool);
        }
    }
    else if (bIsTropicalBiome || bIsTemperate)
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/fern_02"),
            TEXT("/Game/Assets/CoH3_Env/didelta_spinosa"),
            TEXT("/Game/Assets/CoH3_Env/dry_branches_medium_01") })
        {
            if (FHismPool* Pool = GetPool(P, true, 12500, 17500, false)) ScrubPools.Add(Pool);
        }
    }
    else
    {
        for (const TCHAR* P : {
            TEXT("/Game/Assets/CoH3_Env/didelta_spinosa"),
            TEXT("/Game/Assets/CoH3_Env/othonna_cerarioides"),
            TEXT("/Game/Assets/CoH3_Env/dry_branches_medium_01") })
        {
            if (FHismPool* Pool = GetPool(P, true, 12500, 17500, false)) ScrubPools.Add(Pool);
        }
    }

    // Cycle-1 Real-World OSM Neighborhood, Suburb, Village & Iconic Landmark Architectural HISM Pools
    // + Cycle-11 HD Urban Apartment Blocks, Tactical FOB Checkpoints & Strategic Oil Tank Depots
    FHismPool* ArchUrbanMidrise   = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_urban_midrise"),      true, 24000, 32000, false);
    FHismPool* ArchUrbanAptHD     = GetPool(TEXT("/Game/Assets/Cycle11/SM_WW3_Env_UrbanApt_HD"),               true, 24000, 32000, false);
    FHismPool* TacticalFOBPool    = GetPool(TEXT("/Game/Assets/Cycle11/SM_WW3_Env_TacticalFOB_HD"),            true, 22000, 30000, false);
    FHismPool* OilTankDepotPool   = GetPool(TEXT("/Game/Assets/Cycle11/SM_WW3_Env_OilTankDepot_HD"),           true, 24000, 32000, false);
    FHismPool* ArchSuburbHouse    = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_suburb_house"),       true, 22000, 30000, false);
    FHismPool* ArchVillageVilla   = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_village_villa"),      true, 22000, 30000, false);
    FHismPool* ArchIndustrial     = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_industrial_depot"),   true, 24000, 32000, false);
    FHismPool* ArchLandmarkTower  = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_landmark_tower"),     true, 28000, 38000, false);
    FHismPool* ArchLandmarkMosque = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_landmark_mosque"),    true, 28000, 38000, false);
    FHismPool* ArchLandmarkCath   = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_landmark_cathedral"), true, 28000, 38000, false);
    FHismPool* ArchLandmarkCrane  = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_landmark_port_crane"),true, 28000, 38000, false);
    FHismPool* ArchLandmarkFort   = GetPool(TEXT("/Game/Assets/Neighborhoods/SM_WW3_Arch_landmark_fortress"),  true, 28000, 38000, false);

    // Arab Salim / South Lebanon Mediterranean Levant landmarks & Lebanese villas
    FHismPool* LebaneseVillaPool    = (bIsArabSalimMap || bIsLevantBiome) ? GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_LebaneseVilla"), true, 22000, 30000, false) : nullptr;
    FHismPool* NabiSalimShrinePool  = (bIsArabSalimMap || bIsLevantBiome) ? GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_NabiSalimShrine"), true, 28000, 38000, false) : nullptr;
    FHismPool* ArabSalimMosquePool  = (bIsArabSalimMap || bIsLevantBiome) ? GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_ArabSalimMosque"), true, 28000, 38000, false) : nullptr;
    FHismPool* MleetaLookoutPool    = (bIsArabSalimMap || bIsLevantBiome) ? GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_MleetaLookout"), true, 28000, 38000, false) : nullptr;

    // Wave 7 Track A2 regional architectural pools (gracefully fall back to existing Pools if not yet on disk)
    FHismPool* ArchNabatiehMidrise    = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_NabatiehMidrise"),    true, 24000, 32000, false);
    FHismPool* ArchNabatiehSouq       = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_NabatiehSouq"),       true, 24000, 32000, false);
    FHismPool* ArchLevantSuburbHome   = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_LevantSuburbHome"),   true, 22000, 30000, false);
    FHismPool* ArchLevantHamlet       = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_LevantHamletCottage"),true, 22000, 30000, false);
    FHismPool* ArchEuroCityBlock      = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_EuroCityBlock"),      true, 24000, 32000, false);
    FHismPool* ArchEuroSuburbHome     = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_EuroSuburbHome"),     true, 22000, 30000, false);
    FHismPool* ArchEastEuroPanel      = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_EastEuroPanelBlock"), true, 24000, 32000, false);
    FHismPool* ArchEastAsiaShop       = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_EastAsiaShophouse"),  true, 24000, 32000, false);
    FHismPool* ArchRuralBarnHamlet    = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Arch_RuralBarnHamlet"),    true, 22000, 30000, false);

    // Wave 7 Civilian Plaza & Street Life Props (used instead of military clutter in civilian neighborhoods)
    FHismPool* CivSidewalkPlazaPool   = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_SidewalkPlazaTile"),   false, 20000, 28000, false);
    FHismPool* CivMarketStallPool     = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_MarketStall"),         true, 16000, 22000, false);
    FHismPool* CivFountainPlazaPool   = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_TownFountainPlaza"),   true, 20000, 28000, false);
    FHismPool* CivBenchTreePool       = GetPool(TEXT("/Game/Assets/Wave7/SM_WW3_Prop_BenchStreetTree"),     true, 16000, 22000, true);
    FHismPool* CivLampPool            = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_Streetlamp"),    true, 16000, 22000, true);
    FHismPool* CivBusPool             = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_CivilianBusTruck"), true, 18000, 25000, false);

    // Strictly gate Middle-Eastern mud-brick compounds (b_barr_me / b_hq_me) to desert/Levantine/mideast biomes!
    // European, East Asian, Arctic & Tropical theaters use ArchUrbanAptHD / ArchSuburbHouse / TacticalFOBPool instead.
    const bool bAllowMeArchitecture = !bIsColdBiome && (bIsDesertBiome || bIsLevantBiome || BiomeStr.Contains(TEXT("mideast")));
    FHismPool* FortRuinPool = bAllowMeArchitecture
        ? GetPool(TEXT("/Game/Assets/BakedModels/b_barr_me/b_barr_me/StaticMeshes/b_barr_me"), true, 22000, 28000, false)
        : (TacticalFOBPool ? TacticalFOBPool : (ArchUrbanAptHD ? ArchUrbanAptHD : ArchSuburbHouse));
    FHismPool* VillagePool = bAllowMeArchitecture
        ? (LebaneseVillaPool ? LebaneseVillaPool : GetPool(TEXT("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me"), true, 22000, 28000, false))
        : ((bIsUrbanBiome && ArchUrbanAptHD) ? ArchUrbanAptHD : (ArchSuburbHouse ? ArchSuburbHouse : (ArchUrbanAptHD ? ArchUrbanAptHD : TacticalFOBPool)));

    FHismPool* ParkedVehPool      = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_ParkedSedan"),        true, 16000, 22000, false);
    if (!ParkedVehPool) ParkedVehPool = CivBusPool;
    FHismPool* SuburbFencePool    = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_SuburbFenceYard"),   true, 14000, 19000, false);
    if (!SuburbFencePool) SuburbFencePool = GetPool(TEXT("/Game/Assets/BakedModels/fence/fence/StaticMeshes/fence"), true, 14000, 19000, false);

    auto ResolveOsmArchPool = [&](const FString& RawKind, float& OutTargetCm) -> FHismPool*
    {
        const FString K = RawKind.ToLower().TrimStartAndEnd();
        // 1. Wave 7 regional architectural meshes (with clean fallbacks)
        if (K == TEXT("nabatieh_midrise"))
        {
            OutTargetCm = 1180.f;
            return ArchNabatiehMidrise ? ArchNabatiehMidrise : (ArchUrbanAptHD ? ArchUrbanAptHD : (ArchUrbanMidrise ? ArchUrbanMidrise : VillagePool));
        }
        if (K == TEXT("nabatieh_souq"))
        {
            OutTargetCm = 980.f;
            return ArchNabatiehSouq ? ArchNabatiehSouq : (ArchUrbanMidrise ? ArchUrbanMidrise : (LebaneseVillaPool ? LebaneseVillaPool : VillagePool));
        }
        if (K == TEXT("levant_suburb_home"))
        {
            OutTargetCm = 860.f;
            return ArchLevantSuburbHome ? ArchLevantSuburbHome : (LebaneseVillaPool ? LebaneseVillaPool : (ArchSuburbHouse ? ArchSuburbHouse : VillagePool));
        }
        if (K == TEXT("levant_hamlet_cottage"))
        {
            OutTargetCm = 760.f;
            return ArchLevantHamlet ? ArchLevantHamlet : (LebaneseVillaPool ? LebaneseVillaPool : (ArchVillageVilla ? ArchVillageVilla : VillagePool));
        }
        if (K == TEXT("euro_city_block"))
        {
            OutTargetCm = 1180.f;
            return ArchEuroCityBlock ? ArchEuroCityBlock : (ArchUrbanAptHD ? ArchUrbanAptHD : (ArchUrbanMidrise ? ArchUrbanMidrise : VillagePool));
        }
        if (K == TEXT("euro_suburb_home"))
        {
            OutTargetCm = 820.f;
            return ArchEuroSuburbHome ? ArchEuroSuburbHome : (ArchSuburbHouse ? ArchSuburbHouse : VillagePool);
        }
        if (K == TEXT("east_euro_panel_block"))
        {
            OutTargetCm = 1240.f;
            return ArchEastEuroPanel ? ArchEastEuroPanel : (ArchUrbanAptHD ? ArchUrbanAptHD : (ArchUrbanMidrise ? ArchUrbanMidrise : VillagePool));
        }
        if (K == TEXT("east_asia_shophouse"))
        {
            OutTargetCm = 1040.f;
            return ArchEastAsiaShop ? ArchEastAsiaShop : (ArchUrbanMidrise ? ArchUrbanMidrise : (ArchSuburbHouse ? ArchSuburbHouse : VillagePool));
        }
        if (K == TEXT("rural_barn_hamlet"))
        {
            OutTargetCm = 780.f;
            return ArchRuralBarnHamlet ? ArchRuralBarnHamlet : (ArchVillageVilla ? ArchVillageVilla : (ArchSuburbHouse ? ArchSuburbHouse : VillagePool));
        }

        // 2. Wave 7 street/plaza prop pools if referenced directly by mesh key
        if (K == TEXT("sidewalk_plaza_tile")) { OutTargetCm = 1100.f; return CivSidewalkPlazaPool ? CivSidewalkPlazaPool : VillagePool; }
        if (K == TEXT("market_stall"))        { OutTargetCm = 360.f;  return CivMarketStallPool ? CivMarketStallPool : VillagePool; }
        if (K == TEXT("town_fountain_plaza")) { OutTargetCm = 720.f;  return CivFountainPlazaPool ? CivFountainPlazaPool : VillagePool; }
        if (K == TEXT("bench_street_tree"))   { OutTargetCm = 480.f;  return CivBenchTreePool ? CivBenchTreePool : VillagePool; }

        // 3. Explicit Landmarks (must match BEFORE generic suburb/village/port fallbacks!)
        if (K == TEXT("nabi_salim_shrine") || K.Contains(TEXT("nabi_salim")))
        {
            OutTargetCm = 1750.f;
            if (!NabiSalimShrinePool) NabiSalimShrinePool = GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_NabiSalimShrine"), true, 28000, 38000, false);
            return NabiSalimShrinePool ? NabiSalimShrinePool : (ArchLandmarkMosque ? ArchLandmarkMosque : VillagePool);
        }
        if (K == TEXT("arab_salim_mosque") || K.Contains(TEXT("arab_salim_mosque")))
        {
            OutTargetCm = 1700.f;
            if (!ArabSalimMosquePool) ArabSalimMosquePool = GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_ArabSalimMosque"), true, 28000, 38000, false);
            return ArabSalimMosquePool ? ArabSalimMosquePool : (ArchLandmarkMosque ? ArchLandmarkMosque : VillagePool);
        }
        if (K == TEXT("mleeta_lookout") || K.Contains(TEXT("mleeta")))
        {
            OutTargetCm = 1850.f;
            if (!MleetaLookoutPool) MleetaLookoutPool = GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_MleetaLookout"), true, 28000, 38000, false);
            return MleetaLookoutPool ? MleetaLookoutPool : (ArchLandmarkFort ? ArchLandmarkFort : FortRuinPool);
        }
        if (K == TEXT("landmark_port_crane") || K.Contains(TEXT("port_crane")) || K.Contains(TEXT("crane")))
        {
            OutTargetCm = 1700.f;
            return ArchLandmarkCrane ? ArchLandmarkCrane : (ArchIndustrial ? ArchIndustrial : FortRuinPool);
        }
        if (K == TEXT("landmark_fortress") || K.Contains(TEXT("fort")) || K.Contains(TEXT("castle")) || K.Contains(TEXT("bunker")))
        {
            OutTargetCm = 1620.f;
            return ArchLandmarkFort ? ArchLandmarkFort : (FortRuinPool ? FortRuinPool : VillagePool);
        }
        if (K == TEXT("landmark_cathedral") || K.Contains(TEXT("cathedral")) || K.Contains(TEXT("church")) || K.Contains(TEXT("citadel")))
        {
            OutTargetCm = 1750.f;
            return ArchLandmarkCath ? ArchLandmarkCath : (ArchLandmarkFort ? ArchLandmarkFort : VillagePool);
        }
        if (K == TEXT("landmark_mosque") || K.Contains(TEXT("mosque")) || K.Contains(TEXT("minaret")))
        {
            OutTargetCm = 1650.f;
            if ((bIsArabSalimMap || bIsLevantBiome) && ArabSalimMosquePool) return ArabSalimMosquePool;
            return ArchLandmarkMosque ? ArchLandmarkMosque : (VillagePool ? VillagePool : FortRuinPool);
        }
        if (K == TEXT("landmark_tower") || K.Contains(TEXT("tower")) || K.Contains(TEXT("skyscraper")))
        {
            OutTargetCm = 1850.f;
            return ArchLandmarkTower ? ArchLandmarkTower : (ArchUrbanMidrise ? ArchUrbanMidrise : VillagePool);
        }
        if (K == TEXT("landmark"))
        {
            OutTargetCm = 1700.f;
            if (ArchLandmarkTower) return ArchLandmarkTower;
            if (ArchLandmarkFort)  return ArchLandmarkFort;
            if (ArchLandmarkCath)  return ArchLandmarkCath;
            if (ArchLandmarkMosque)return ArchLandmarkMosque;
            return FortRuinPool ? FortRuinPool : VillagePool;
        }

        // 4. Port districts (without explicit crane) spawn industrial warehouses/depots, NEVER 6 giant cranes!
        if (K == TEXT("port") || K.Contains(TEXT("port")) || K.Contains(TEXT("harbor")) || K.Contains(TEXT("dock"))
            || K.Contains(TEXT("industrial")) || K.Contains(TEXT("depot")) || K.Contains(TEXT("warehouse")) || K.Contains(TEXT("factory")))
        {
            OutTargetCm = 1180.f;
            return ArchIndustrial ? ArchIndustrial : (FortRuinPool ? FortRuinPool : VillagePool);
        }

        if (K.Contains(TEXT("lebanese_villa")))
        {
            OutTargetCm = 880.f;
            if (!LebaneseVillaPool) LebaneseVillaPool = GetPool(TEXT("/Game/Assets/Landmarks/SM_WW3_LM_LebaneseVilla"), true, 22000, 30000, false);
            return LebaneseVillaPool ? LebaneseVillaPool : (ArchVillageVilla ? ArchVillageVilla : VillagePool);
        }
        if (K.Contains(TEXT("urban")) || K.Contains(TEXT("midrise")) || K.Contains(TEXT("metro")) || K.Contains(TEXT("apartment")) || K.Contains(TEXT("downtown")) || K.Contains(TEXT("city")))
        {
            OutTargetCm = 1120.f;
            if (bIsLevantBiome && ArchNabatiehMidrise) return ArchNabatiehMidrise;
            if (ArchUrbanAptHD && (!ArchUrbanMidrise || Rng.FRand() < 0.55f))
            {
                return ArchUrbanAptHD;
            }
            return ArchUrbanMidrise ? ArchUrbanMidrise : (VillagePool ? VillagePool : FortRuinPool);
        }
        if (K.Contains(TEXT("suburb")) || K.Contains(TEXT("house")) || K.Contains(TEXT("residential")))
        {
            OutTargetCm = 780.f;
            if (bIsLevantBiome && ArchLevantSuburbHome) return ArchLevantSuburbHome;
            if ((bIsArabSalimMap || bIsLevantBiome) && LebaneseVillaPool) return LebaneseVillaPool;
            return ArchSuburbHouse ? ArchSuburbHouse : (VillagePool ? VillagePool : FortRuinPool);
        }
        OutTargetCm = 860.f;
        if (bIsLevantBiome && ArchLevantHamlet) return ArchLevantHamlet;
        if ((bIsArabSalimMap || bIsLevantBiome) && LebaneseVillaPool) return LebaneseVillaPool;
        return ArchVillageVilla ? ArchVillageVilla : (VillagePool ? VillagePool : FortRuinPool);
    };

    TArray<FHismPool*> ClutterPools;
    for (const TCHAR* P : {
        TEXT("/Game/Assets/CoH3_Env/old_military_crate"),
        TEXT("/Game/Assets/CoH3_Env/wooden_military_crate"),
        TEXT("/Game/Assets/CoH3_Env/wooden_barrels_01"),
        TEXT("/Game/Assets/CoH3_Env/Barrel_02"),
        TEXT("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier") })
    {
        if (FHismPool* Pool = GetPool(P, true, 12000, 16500, false)) ClutterPools.Add(Pool);
    }

    // ------------------------------------------------------------------------
    // LAYER 1: Dramatic Sunlit Ochre Cliffs & Mesas STRICTLY on the Far Outer Horizon (CoH3 Screenshot 4)
    // ------------------------------------------------------------------------
    if (CliffPools.Num() > 0)
    {
        const FVector2D B0_2D(Base0.X, Base0.Y);
        const FVector2D B1_2D(Base1.X, Base1.Y);
        const bool bKeepHeroClear = ActiveOsmMapData.bHasHeroLandmark && !ActiveOsmMapData.HeroLandmark.IsEmpty();
        const FVector2D Hero2D = ActiveOsmMapData.HeroLandmarkPos2D;
        // North & South canyon walls framing the outer horizon
        for (int32 i = 0; i < 44; ++i)
        {
            const float Side = (i % 2 == 0) ? 1.f : -1.f;
            const float X = FMath::Lerp(-17000.f, 17000.f, static_cast<float>(i / 2) / 21.f) + Rng.FRandRange(-480.f, 480.f);
            const float Y = Side * Rng.FRandRange(9400.f, 12600.f);
            if (FVector2D::Distance(FVector2D(X, Y), B0_2D) < 4800.f || FVector2D::Distance(FVector2D(X, Y), B1_2D) < 4800.f) continue;
            if (bKeepHeroClear && FVector2D::Distance(FVector2D(X, Y), Hero2D) < 6200.f) continue;
            float Z = 0.f; FVector N = FVector::UpVector;
            if (!TraceGround(X, Y, Z, N, true)) continue;
            FHismPool* CP = CliffPools[Rng.RandRange(0, CliffPools.Num() - 1)];
            AddInst(CP, X, Y, Z, N, Rng.FRandRange(2400.f, 3600.f), Rng.FRandRange(0.f, 360.f), 0.10f, 120.f, 1.f, Rng.FRandRange(1.05f, 1.45f));
        }
        // West & East backdrop mesas safely far behind both HQs
        for (int32 i = 0; i < 20; ++i)
        {
            const float Side = (i % 2 == 0) ? -1.f : 1.f;
            const float X = Side * Rng.FRandRange(16200.f, 18800.f);
            const float Y = FMath::Lerp(-8600.f, 8600.f, static_cast<float>(i / 2) / 9.f) + Rng.FRandRange(-450.f, 450.f);
            if (FVector2D::Distance(FVector2D(X, Y), B0_2D) < 5000.f || FVector2D::Distance(FVector2D(X, Y), B1_2D) < 5000.f) continue;
            if (bKeepHeroClear && FVector2D::Distance(FVector2D(X, Y), Hero2D) < 6200.f) continue;
            float Z = 0.f; FVector N = FVector::UpVector;
            if (!TraceGround(X, Y, Z, N, true)) continue;
            FHismPool* CP = CliffPools[Rng.RandRange(0, CliffPools.Num() - 1)];
            AddInst(CP, X, Y, Z, N, Rng.FRandRange(2300.f, 3400.f), Rng.FRandRange(0.f, 360.f), 0.10f, 120.f, 1.f, Rng.FRandRange(1.05f, 1.40f));
        }
    }

    // ------------------------------------------------------------------------
    // LAYER 2: Ruined Stone Fortresses & Mediterranean Village Facades around Towns & Lanes (CoH3 Screenshots 5 & 6)
    // ------------------------------------------------------------------------
    auto SpawnClutterCluster = [&](const FVector& Anchor, int32 Count, float SpreadCm)
    {
        if (ClutterPools.Num() == 0) return;
        for (int32 c = 0; c < Count; ++c)
        {
            const float Ang = Rng.FRandRange(0.f, 2.f * PI);
            const float Dist = Rng.FRandRange(90.f, SpreadCm);
            const float CX = Anchor.X + FMath::Cos(Ang) * Dist;
            const float CY = Anchor.Y + FMath::Sin(Ang) * Dist;
            if (IsBlocked(CX, CY, true)) continue;
            float CZ = 0.f; FVector CN = FVector::UpVector;
            if (!TraceGround(CX, CY, CZ, CN, false)) continue;
            const int32 Pick = Rng.RandRange(0, ClutterPools.Num() - 1);
            const float Sz = (Pick == ClutterPools.Num() - 1) ? Rng.FRandRange(220.f, 290.f) : Rng.FRandRange(110.f, 160.f);
            AddInst(ClutterPools[Pick], CX, CY, CZ, CN, Sz, Rng.FRandRange(0.f, 360.f), 0.15f, 6.f);
        }
    };

    const FVector2D Base0_2D(Base0.X, Base0.Y);
    const FVector2D Base1_2D(Base1.X, Base1.Y);
    for (int32 TownIdx = 0; TownIdx < TownCenters.Num(); ++TownIdx)
    {
        const FVector& TC = TownCenters[TownIdx];
        // Surround midfield towns with weathered Mediterranean compounds (never crowd Base0/Base1 opening sightlines!)
        const bool bNearStartBase = (FVector2D::Distance(FVector2D(TC.X, TC.Y), Base0_2D) < 4200.f) || (FVector2D::Distance(FVector2D(TC.X, TC.Y), Base1_2D) < 4200.f);
        if (!bNearStartBase)
        {
            for (int32 k = 0; k < 2; ++k)
            {
                const float Ang = (PI * k) + Rng.FRandRange(-0.45f, 0.45f);
                const float Dist = Rng.FRandRange(1380.f, 1780.f);
                const float RX = TC.X + FMath::Cos(Ang) * Dist;
                const float RY = TC.Y + FMath::Sin(Ang) * Dist;
                if (IsBlocked(RX, RY, false)) continue;
                float RZ = 0.f; FVector RN = FVector::UpVector;
                if (!TraceGround(RX, RY, RZ, RN, false)) continue;
                FHismPool* RP = ((k % 2 == 0) && FortRuinPool) ? FortRuinPool : (VillagePool ? VillagePool : FortRuinPool);
                if (RP)
                {
                    const float Yaw = FMath::RadiansToDegrees(Ang) + 90.f + Rng.FRandRange(-18.f, 18.f);
                    AddInst(RP, RX, RY, RZ, RN, Rng.FRandRange(820.f, 1080.f), Yaw, 0.04f, 12.f);
                    SpawnClutterCluster(FVector(RX, RY, RZ), 5, 380.f);
                }
            }

            // Cycle 11: Accent midfield strategic towns with Hesco Tactical FOB checkpoints & Oil Tank Depots (zero collision/nav impact!)
            if (TacticalFOBPool || OilTankDepotPool)
            {
                const bool bPlaceOilDepot = ((TownIdx % 2) == 1 && OilTankDepotPool != nullptr) || (TacticalFOBPool == nullptr);
                FHismPool* AccentPool = bPlaceOilDepot ? OilTankDepotPool : TacticalFOBPool;
                const float BaseAng = (PI * 0.5f) + (static_cast<float>(TownIdx) * 1.37f) + Rng.FRandRange(-0.32f, 0.32f);
                for (int32 TryIdx = 0; TryIdx < 4; ++TryIdx)
                {
                    const float CandAng = BaseAng + (static_cast<float>(TryIdx) * (PI * 0.5f));
                    const float CandDist = Rng.FRandRange(1500.f, 1960.f);
                    const float AX = TC.X + FMath::Cos(CandAng) * CandDist;
                    const float AY = TC.Y + FMath::Sin(CandAng) * CandDist;
                    if (FVector2D::Distance(FVector2D(AX, AY), Base0_2D) < 3600.f || FVector2D::Distance(FVector2D(AX, AY), Base1_2D) < 3600.f)
                    {
                        continue;
                    }
                    if (IsBlocked(AX, AY, false)) continue;
                    float AZ = 0.f; FVector AN = FVector::UpVector;
                    if (!TraceGround(AX, AY, AZ, AN, false) || AN.Z < 0.78f) continue;

                    const float TargetCm = bPlaceOilDepot ? Rng.FRandRange(1080.f, 1340.f) : Rng.FRandRange(880.f, 1120.f);
                    const float Yaw = FMath::RadiansToDegrees(CandAng) + 90.f + Rng.FRandRange(-15.f, 15.f);
                    AddInst(AccentPool, AX, AY, AZ, AN, TargetCm, Yaw, 0.04f, 12.f);
                    ExclZones.Add({ FVector2D(AX, AY), TargetCm * 0.58f, TargetCm * 0.36f });
                    SpawnClutterCluster(FVector(AX, AY, AZ), 4, 380.f);
                    break;
                }
            }
        }
        // Courtyard crates/barrels/barriers right around each Town Outpost
        SpawnClutterCluster(TC + FVector(560.f, -420.f, 0.f), 6, 360.f);
        SpawnClutterCluster(TC + FVector(-560.f, 440.f, 0.f), 6, 360.f);
    }

    // Supply dumps & concrete checkpoints around both starting bases (visible immediately in opening shots!)
    const FVector BaseOffsets[] = {
        FVector(1050.f,  860.f, 0.f), FVector(1050.f, -860.f, 0.f),
        FVector(-1150.f, 1150.f, 0.f), FVector(-1150.f, -1150.f, 0.f),
        FVector(1850.f,  980.f, 0.f), FVector(1850.f, -980.f, 0.f),
        FVector(2500.f,  740.f, 0.f), FVector(2500.f, -740.f, 0.f)
    };
    for (const FVector& Off : BaseOffsets)
    {
        SpawnClutterCluster(Base0 + Off, 6, 360.f);
        SpawnClutterCluster(Base1 - Off, 6, 360.f);
    }

    // Midfield ruined stone fortress walls along bridgehead approaches (CoH3 Screenshot 6!)
    if (FortRuinPool)
    {
        const FVector Mid = (Base0 + Base1) * 0.5f;
        const FVector RuinSpots[] = {
            Mid + FVector(-3900.f,  1550.f, 0.f), Mid + FVector(-3900.f, -1550.f, 0.f),
            Mid + FVector( 3900.f,  1550.f, 0.f), Mid + FVector( 3900.f, -1550.f, 0.f),
            Mid + FVector(-5800.f,  2800.f, 0.f), Mid + FVector( 5800.f, -2800.f, 0.f),
            Mid + FVector(-8200.f, -2400.f, 0.f), Mid + FVector( 8200.f,  2400.f, 0.f)
        };
        for (const FVector& RS : RuinSpots)
        {
            if (IsBlocked(RS.X, RS.Y, false)) continue;
            float RZ = 0.f; FVector RN = FVector::UpVector;
            if (!TraceGround(RS.X, RS.Y, RZ, RN, false)) continue;
            AddInst(FortRuinPool, RS.X, RS.Y, RZ, RN, Rng.FRandRange(1080.f, 1480.f), Rng.FRandRange(0.f, 360.f), 0.08f, 24.f);
            SpawnClutterCluster(FVector(RS.X, RS.Y, RZ), 5, 420.f);
        }
    }

    // ------------------------------------------------------------------------
    // LAYER 2B: Cycle 2 Bespoke Hero Landmarks, Curved OSM Street Polylines, Street Furniture & OSM Neighborhoods
    // ------------------------------------------------------------------------
    {
        const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
        auto SampleOsmGroundZ = [&](float X, float Y, float& OutZ, FVector& OutN, bool bAllowShore) -> bool
        {
            if (PathSys && PathSys->IsGridBuilt())
            {
                const float ZC = PathSys->SampleTerrainHeightZ(FVector(X, Y, 0.f), false);
                constexpr float Step = 80.f;
                const float DzDx = (PathSys->SampleTerrainHeightZ(FVector(X + Step, Y, 0.f), false) - PathSys->SampleTerrainHeightZ(FVector(X - Step, Y, 0.f), false)) / (2.f * Step);
                const float DzDy = (PathSys->SampleTerrainHeightZ(FVector(X, Y + Step, 0.f), false) - PathSys->SampleTerrainHeightZ(FVector(X, Y - Step, 0.f), false)) / (2.f * Step);
                OutZ = ZC;
                OutN = FVector(-DzDx, -DzDy, 1.f).GetSafeNormal();
                const float MinZ = bAllowShore ? -48.f : -18.f;
                return OutZ >= MinZ;
            }
            return TraceGround(X, Y, OutZ, OutN, bAllowShore);
        };

        // 1. Bespoke Cycle 2 & Cycle 3 Hero Landmarks (/Game/Assets/HeroLandmarks/SM_WW3_Hero_*)
        if (ActiveOsmMapData.bHasHeroLandmark && !ActiveOsmMapData.HeroLandmark.IsEmpty())
        {
            const FString HeroKeyL = ActiveOsmMapData.HeroLandmark.ToLower();
            const TCHAR* HeroAssetPath = nullptr;
            if (HeroKeyL == TEXT("taipei_tower"))               HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_TaipeiTower");
            else if (HeroKeyL == TEXT("azovstal_works"))        HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_AzovstalWorks");
            else if (HeroKeyL == TEXT("miraflores_locks"))      HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_MirafloresLocks");
            else if (HeroKeyL == TEXT("gibraltar_bastion"))     HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_GibraltarBastion");
            else if (HeroKeyL == TEXT("alcatraz_cellhouse"))    HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_AlcatrazCellhouse");
            else if (HeroKeyL == TEXT("manhattan_skyscraper"))  HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_ManhattanSkyscraper");
            else if (HeroKeyL == TEXT("fulda_cathedral"))       HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_FuldaCathedral");
            else if (HeroKeyL == TEXT("minaret_dome"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_MinaretDome");
            else if (HeroKeyL == TEXT("kremlin_tower"))         HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_KremlinTower");
            else if (HeroKeyL == TEXT("golden_gate_pylon"))     HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_GoldenGatePylon");
            else if (HeroKeyL == TEXT("suez_control_tower"))    HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_SuezControlTower");
            else if (HeroKeyL == TEXT("seoul_namsan_tower"))    HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_SeoulNamsanTower");
            else if (HeroKeyL == TEXT("alpine_bunker_fort"))    HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_AlpineBunkerFort");
            else if (HeroKeyL == TEXT("oil_refinery_rig"))      HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_OilRefineryRig");
            else if (HeroKeyL == TEXT("eiffel_tower"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_EiffelTower");
            else if (HeroKeyL == TEXT("bosphorus_bridge"))      HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_BosphorusBridge");
            else if (HeroKeyL == TEXT("giza_pyramid"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_GizaPyramid");
            else if (HeroKeyL == TEXT("burj_spire"))            HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_BurjSpire");
            else if (HeroKeyL == TEXT("big_ben_tower"))         HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_BigBenTower");
            else if (HeroKeyL == TEXT("sydney_opera"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_SydneyOpera");
            else if (HeroKeyL == TEXT("colosseum"))             HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_Colosseum");
            else if (HeroKeyL == TEXT("tokyo_tower"))           HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_TokyoTower");
            else if (HeroKeyL == TEXT("brandenburg_gate"))      HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_BrandenburgGate");
            else if (HeroKeyL == TEXT("taj_gateway"))           HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_TajGateway");
            else if (HeroKeyL == TEXT("christ_redeemer"))       HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_ChristRedeemer");
            else if (HeroKeyL == TEXT("pentagon_citadel"))      HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_PentagonCitadel");
            else if (HeroKeyL == TEXT("statue_liberty"))        HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_StatueLiberty");
            else if (HeroKeyL == TEXT("acropolis_parthenon"))   HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_AcropolisParthenon");
            else if (HeroKeyL == TEXT("sagrada_towers"))        HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_SagradaTowers");
            else if (HeroKeyL == TEXT("chichen_pyramid"))       HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_ChichenPyramid");
            else if (HeroKeyL == TEXT("petronas_towers"))       HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_PetronasTowers");
            else if (HeroKeyL == TEXT("cn_spire_tower"))        HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_CNSpireTower");
            else if (HeroKeyL == TEXT("forbidden_pavilion"))    HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_ForbiddenPavilion");
            else if (HeroKeyL == TEXT("tower_bridge"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_TowerBridge");
            else if (HeroKeyL == TEXT("taj_mahal"))             HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_TajMahal");
            else if (HeroKeyL == TEXT("golden_temple"))         HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_GoldenTemple");
            else if (HeroKeyL == TEXT("arc_triomphe"))          HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_ArcTriomphe");
            else if (HeroKeyL == TEXT("st_basils_dome"))        HeroAssetPath = TEXT("/Game/Assets/HeroLandmarks/SM_WW3_Hero_StBasilsDome");
            else if (HeroKeyL == TEXT("nabi_salim_shrine"))     HeroAssetPath = TEXT("/Game/Assets/Landmarks/SM_WW3_LM_NabiSalimShrine");
            else if (HeroKeyL == TEXT("arab_salim_mosque"))     HeroAssetPath = TEXT("/Game/Assets/Landmarks/SM_WW3_LM_ArabSalimMosque");
            else if (HeroKeyL == TEXT("mleeta_lookout"))        HeroAssetPath = TEXT("/Game/Assets/Landmarks/SM_WW3_LM_MleetaLookout");

            UStaticMesh* HeroMesh = HeroAssetPath ? ResolveMesh(HeroAssetPath, NAME_None) : nullptr;
            const float HX = ActiveOsmMapData.HeroLandmarkPos2D.X;
            const float HY = ActiveOsmMapData.HeroLandmarkPos2D.Y;
            float HZ = 0.f;
            FVector HN = FVector::UpVector;
            if (!SampleOsmGroundZ(HX, HY, HZ, HN, true))
            {
                HZ = (PathSys && PathSys->IsGridBuilt()) ? PathSys->SampleTerrainHeightZ(FVector(HX, HY, 0.f), false) : 0.f;
            }
            ActiveOsmMapData.HeroLandmarkWorldPos = FVector(HX, HY, HZ);

            if (HeroMesh)
            {
                UStaticMeshComponent* HeroComp = NewObject<UStaticMeshComponent>(CoH3DressingHost, TEXT("CoH3_HeroLandmark"));
                HeroComp->SetupAttachment(RootComp);
                HeroComp->SetMobility(EComponentMobility::Static);
                HeroComp->SetStaticMesh(HeroMesh);
                HeroComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                HeroComp->SetGenerateOverlapEvents(false);
                HeroComp->SetCastShadow(true);

                const FBoxSphereBounds HB = HeroMesh->GetBounds();
                const float ExX = static_cast<float>(HB.BoxExtent.X) * 2.f;
                const float ExY = static_cast<float>(HB.BoxExtent.Y) * 2.f;
                const float ExZ = FMath::Max<float>(static_cast<float>(HB.BoxExtent.Z) * 2.f, 1.f);
                const float MaxSpan = FMath::Max3<float>(ExX, ExY, ExZ);
                float HeroScale = 1.f;
                if (MaxSpan < 400.f)
                {
                    HeroScale = FMath::Clamp(2400.f / FMath::Max(MaxSpan, 1.f), 1.f, 40.f);
                }
                else if (MaxSpan > 6500.f)
                {
                    HeroScale = 6500.f / MaxSpan;
                }
                const float MinZ = static_cast<float>(HB.Origin.Z) - static_cast<float>(HB.BoxExtent.Z);
                // Cleanly grounded with subtle -18 cm foundation sink so it NEVER floats on slopes!
                const float FlushZ = HZ - (MinZ * HeroScale) - 18.f;
                HeroComp->SetWorldLocationAndRotation(FVector(HX, HY, FlushZ), FRotator(0.f, ActiveOsmMapData.HeroLandmarkYawDeg, 0.f));
                HeroComp->SetWorldScale3D(FVector(HeroScale));
                HeroComp->RegisterComponent();

                const float FootR = FMath::Clamp(FMath::Max(ExX, ExY) * HeroScale * 0.58f, 750.f, 1800.f);
                ExclZones.Add({ FVector2D(HX, HY), FootR + 280.f, FootR + 80.f });
                ++ActiveOsmMapData.SpawnedLandmarks;
                ++TotalInstances;
            }
            else
            {
                // Keep HeroLandmarkWorldPos recorded even if asset is not yet cooked, or clear bHasHeroLandmark only if invalid
                UE_LOG(LogTemp, Warning, TEXT("[WW3OSM] Hero landmark mesh missing for key '%s' (%s)"), *ActiveOsmMapData.HeroLandmark, HeroAssetPath ? HeroAssetPath : TEXT("unknown"));
            }
        }

        // 1B. Cycle 6 3D Steel-Truss Highway Bridge Spans (/Game/Assets/Cycle6/SM_WW3_Bridge_TrussSpan_HD)
        // Tiled cleanly along each water-map bridge corridor with roadbed flush to DeckZ; legacy bridge deck collision & nav stay 100% untouched!
        if (bMapHasWater && PathSys && PathSys->IsGridBuilt())
        {
            const TArray<FWW3BridgeCorridor>& BridgeCorridors = PathSys->GetBridgeCorridors();
            if (BridgeCorridors.Num() > 0)
            {
                if (FHismPool* TrussPool = GetPool(TEXT("/Game/Assets/Cycle6/SM_WW3_Bridge_TrussSpan_HD"), true, 0, 0, false); TrussPool && TrussPool->Comp && TrussPool->Mesh)
                {
                    TrussPool->Comp->SetCanEverAffectNavigation(false);
                    const FBoxSphereBounds TB = TrussPool->Mesh->GetBounds();
                    const float RawX = FMath::Max<float>(static_cast<float>(TB.BoxExtent.X) * 2.f, 1.f);
                    const float RawY = FMath::Max<float>(static_cast<float>(TB.BoxExtent.Y) * 2.f, 1.f);
                    const float RawZ = FMath::Max<float>(static_cast<float>(TB.BoxExtent.Z) * 2.f, 1.f);
                    const bool bLongIsY = (RawY > RawX * 1.15f);
                    const float MeshLen = bLongIsY ? RawY : RawX;
                    const float MeshWid = bLongIsY ? RawX : RawY;
                    const float MinZ = static_cast<float>(TB.Origin.Z) - static_cast<float>(TB.BoxExtent.Z);
                    const FQuat MeshAxisAlignQ = bLongIsY ? FQuat(FVector::UpVector, FMath::DegreesToRadians(-90.f)) : FQuat::Identity;

                    // Align roadbed top flush with bridge traffic Z so tanks & infantry drive cleanly underneath the Pratt truss arches
                    float RoadbedLocalZ = 0.f;
                    if (MinZ >= -0.02f * RawZ)
                    {
                        RoadbedLocalZ = MinZ + 0.08f * RawZ;
                    }
                    else if (MinZ < -0.25f * RawZ)
                    {
                        RoadbedLocalZ = MinZ + 0.10f * RawZ;
                    }

                    int32 SpawnedTrussSpans = 0;
                    for (const FWW3BridgeCorridor& B : BridgeCorridors)
                    {
                        const FVector2D StartXY = B.StartUU();
                        const FVector2D EndXY   = B.EndUU();
                        const FVector2D Delta   = EndXY - StartXY;
                        const float SpanLen = static_cast<float>(Delta.Size());
                        if (SpanLen < 250.f) continue;

                        const FVector2D Dir2D = Delta / SpanLen;
                        const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Dir2D.Y, Dir2D.X));
                        const float TargetWidth = FMath::Clamp(B.HalfWidthUU() * 2.15f, 820.f, 1650.f);
                        const float WidthScale = FMath::Clamp(TargetWidth / MeshWid, 0.25f, 25.f);
                        const float IdealTileLen = FMath::Clamp(MeshLen * WidthScale, 900.f, 1950.f);
                        const int32 NumTiles = FMath::Clamp(FMath::RoundToInt(SpanLen / FMath::Max(IdealTileLen, 1.f)), 1, 8);
                        const float TileLen = SpanLen / static_cast<float>(NumTiles);
                        const float LenScale = FMath::Clamp((TileLen * 1.02f) / MeshLen, 0.25f, 25.f);
                        const float HeightScale = FMath::Clamp(WidthScale, 0.35f, 12.f);
                        const FVector TrussScale = bLongIsY ? FVector(WidthScale, LenScale, HeightScale) : FVector(LenScale, WidthScale, HeightScale);
                        const FQuat TrussRot = FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg)) * MeshAxisAlignQ;
                        const float PlaceZ = B.DeckZUU() - (RoadbedLocalZ * HeightScale) + 2.f;
                        const FVector CenterOffXY = TrussRot.RotateVector(FVector(
                            static_cast<float>(TB.Origin.X) * static_cast<float>(TrussScale.X),
                            static_cast<float>(TB.Origin.Y) * static_cast<float>(TrussScale.Y),
                            0.f));

                        for (int32 ti = 0; ti < NumTiles; ++ti)
                        {
                            const float Frac = (static_cast<float>(ti) + 0.5f) / static_cast<float>(NumTiles);
                            const FVector2D TileCenter = StartXY + Delta * Frac;
                            const FVector TileWorldPos(TileCenter.X - CenterOffXY.X, TileCenter.Y - CenterOffXY.Y, PlaceZ);
                            TrussPool->Comp->AddInstance(FTransform(TrussRot, TileWorldPos, TrussScale), true);
                            ++SpawnedTrussSpans;
                            ++TotalInstances;
                        }
                    }

                    // Hide ONLY legacy bridge visual railings/posts/lamp-globes so they don't clip through the 3D steel truss walls,
                    // keeping WW3_Env_BridgeDeck collision/nav traversability 100% identical!
                    if (SpawnedTrussSpans > 0)
                    {
                        for (TActorIterator<AStaticMeshActor> BIt(W); BIt; ++BIt)
                        {
                            FString BName = BIt->GetName();
#if WITH_EDITOR
                            BName += TEXT(" ") + BIt->GetActorLabel();
#endif
                            if (BName.Contains(TEXT("WW3_Env_BridgeRail")) || BName.Contains(TEXT("WW3_Env_BridgeCap"))
                                || BName.Contains(TEXT("WW3_Env_BridgePost")) || BName.Contains(TEXT("WW3_Env_BridgeGlobe")))
                            {
                                BIt->SetActorHiddenInGame(true);
                            }
                        }
                    }
                }
            }
        }

        // 2. Curved OSM Street Polylines (HISM instances of SM_WW3_Prop_AsphaltRoadSeg every ~460 cm, terrain-pitched +-16 deg, +8 cm offset)
        if (ActiveOsmMapData.RoadPolylines.Num() > 0)
        {
            if (FHismPool* RoadSegPool = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_AsphaltRoadSeg"), false, 22000, 32000, false); RoadSegPool && RoadSegPool->Comp && RoadSegPool->Mesh)
            {
                const FBoxSphereBounds RB = RoadSegPool->Mesh->GetBounds();
                const float RawX = FMath::Max<float>(static_cast<float>(RB.BoxExtent.X) * 2.f, 1.f);
                const float RawY = FMath::Max<float>(static_cast<float>(RB.BoxExtent.Y) * 2.f, 1.f);
                const float RawZ = FMath::Max<float>(static_cast<float>(RB.BoxExtent.Z) * 2.f, 1.f);
                const bool bLongIsY = (RawY > RawX * 1.15f);
                const float MeshLen = bLongIsY ? RawY : RawX;
                const float MeshWid = bLongIsY ? RawX : RawY;
                const float MeshMinZ = static_cast<float>(RB.Origin.Z) - static_cast<float>(RB.BoxExtent.Z);
                const float ScaleZ = (RawZ > 36.f) ? (14.f / RawZ) : 1.f;
                const FQuat MeshAxisAlignQ = bLongIsY ? FQuat(FVector::UpVector, FMath::DegreesToRadians(-90.f)) : FQuat::Identity;

                for (const FWW3OsmRoadPolyline& Poly : ActiveOsmMapData.RoadPolylines)
                {
                    if (Poly.Points.Num() < 2) continue;
                    const float WidthScale = FMath::Clamp(Poly.WidthUU / MeshWid, 0.25f, 18.f);
                    for (int32 pi = 0; pi + 1 < Poly.Points.Num(); ++pi)
                    {
                        const FVector2D P0 = Poly.Points[pi];
                        const FVector2D P1 = Poly.Points[pi + 1];
                        const FVector2D Delta = P1 - P0;
                        const float SegLen = static_cast<float>(Delta.Size());
                        if (SegLen < 40.f) continue;

                        const FVector2D Dir2D = Delta / SegLen;
                        const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Dir2D.Y, Dir2D.X));
                        const int32 NumSteps = FMath::Max(1, FMath::RoundToInt(SegLen / 460.f));
                        const float StepLen = SegLen / static_cast<float>(NumSteps);
                        const float LenScale = FMath::Clamp((StepLen * 1.05f) / MeshLen, 0.25f, 22.f);
                        const FVector RoadScale = bLongIsY ? FVector(WidthScale, LenScale, ScaleZ) : FVector(LenScale, WidthScale, ScaleZ);

                        for (int32 si = 0; si < NumSteps; ++si)
                        {
                            const FVector2D A2D = P0 + Dir2D * (static_cast<float>(si) * StepLen);
                            const FVector2D B2D = P0 + Dir2D * (static_cast<float>(si + 1) * StepLen);
                            const FVector2D M2D = 0.5f * (A2D + B2D);

                            float ZA = 0.f, ZB = 0.f, ZM = 0.f;
                            FVector NA = FVector::UpVector, NB = FVector::UpVector, NM = FVector::UpVector;
                            // Strict terrain-only trace for OSM road segments so roads ALWAYS hug pure earth and NEVER jump onto container/building roofs!
                            const bool bValidA = TraceGround(A2D.X, A2D.Y, ZA, NA, false);
                            const bool bValidB = TraceGround(B2D.X, B2D.Y, ZB, NB, false);
                            const bool bValidM = TraceGround(M2D.X, M2D.Y, ZM, NM, false);
                            // Skip points submerged under water (Z < -18 cm) or directly inside a Hero Landmark / HQ building footprint
                            if (!bValidM || ZM < -18.f || (bValidA && ZA < -18.f) || (bValidB && ZB < -18.f))
                            {
                                continue;
                            }
                            if (ActiveOsmMapData.bHasHeroLandmark && FVector2D::DistSquared(M2D, ActiveOsmMapData.HeroLandmarkPos2D) < (1150.f * 1150.f))
                            {
                                continue;
                            }
                            if (!bValidA) ZA = ZM;
                            if (!bValidB) ZB = ZM;

                            const float PitchDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(ZB - ZA, StepLen)), -24.f, 24.f);
                            const FQuat SegRot = FRotator(PitchDeg, YawDeg, 0.f).Quaternion() * MeshAxisAlignQ;
                            const float PlaceZ = ZM - (MeshMinZ * ScaleZ) + 3.f;
                            RoadSegPool->Comp->AddInstance(FTransform(SegRot, FVector(M2D.X, M2D.Y, PlaceZ), RoadScale), true);
                            ++ActiveOsmMapData.SpawnedRoadSegments;
                            ++TotalInstances;
                        }
                    }
                }
            }
        }

        // 3. Instanced HISM Street Furniture (Cycle 2 + Cycle 3 Google Street View props)
        if (ActiveOsmMapData.StreetProps.Num() > 0)
        {
            FHismPool* PropLampPool     = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_Streetlamp"),       true, 16000, 22000, true);
            FHismPool* PropSedanPool    = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_ParkedSedan"),      true, 16000, 22000, false);
            FHismPool* PropJerseyPool   = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_ConcreteJersey"),   true, 15000, 21000, false);
            FHismPool* PropPylonPool    = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_PowerPylon"),       true, 22000, 30000, true);
            FHismPool* PropOverpassPool = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_HighwayOverpass"),  true, 24000, 34000, false);
            FHismPool* PropPierPool     = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_HarborPier"),       true, 20000, 28000, false);
            FHismPool* PropFencePool    = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_SuburbFenceYard"),  true, 16000, 22000, false);
            FHismPool* PropBusPool      = GetPool(TEXT("/Game/Assets/StreetProps/SM_WW3_Prop_CivilianBusTruck"), true, 18000, 25000, false);

            for (const FWW3OsmStreetProp& SP : ActiveOsmMapData.StreetProps)
            {
                const FString PK = SP.Prop.ToLower();
                const bool bIsHarborPier = (PK == TEXT("harbor_pier") || PK.Contains(TEXT("pier")) || PK.Contains(TEXT("dock")));

                // Skip HQ base footprints and water channel (allow harbor_pier to project cleanly over shoreline water edges!)
                if (FVector2D::Distance(SP.Pos, Base0_2D) < 2500.f || FVector2D::Distance(SP.Pos, Base1_2D) < 2500.f)
                {
                    continue;
                }
                if (bMapHasWater && !bIsHarborPier && FMath::Abs(SP.Pos.X) < 2250.f)
                {
                    continue;
                }
                bool bInsideExcl = false;
                for (const FExclZone& Z : ExclZones)
                {
                    if (FVector2D::DistSquared(SP.Pos, Z.Pos) < Z.SmallR * Z.SmallR)
                    {
                        bInsideExcl = true;
                        break;
                    }
                }
                if (bInsideExcl) continue;

                float PZ = 0.f;
                FVector PN = FVector::UpVector;
                const float PropMinZ = bIsHarborPier ? -48.f : -18.f;
                if (!SampleOsmGroundZ(SP.Pos.X, SP.Pos.Y, PZ, PN, bIsHarborPier) || PZ < PropMinZ)
                {
                    continue;
                }

                FHismPool* Pool = nullptr;
                float TargetCm = 460.f;
                float TiltBlend = 0.15f;
                float SinkCm = 4.f;
                if (PK == TEXT("streetlamp") || PK.Contains(TEXT("lamp")))
                {
                    Pool = PropLampPool;
                    TargetCm = 680.f;
                    TiltBlend = 0.02f;
                    SinkCm = 6.f;
                }
                else if (PK == TEXT("parked_sedan") || PK.Contains(TEXT("sedan")) || PK.Contains(TEXT("car")))
                {
                    Pool = PropSedanPool;
                    TargetCm = 460.f;
                    TiltBlend = 0.45f;
                    SinkCm = 3.f;
                }
                else if (PK == TEXT("jersey_barrier") || PK.Contains(TEXT("jersey")) || PK.Contains(TEXT("barrier")))
                {
                    Pool = PropJerseyPool;
                    TargetCm = 260.f;
                    TiltBlend = 0.35f;
                    SinkCm = 4.f;
                }
                else if (PK == TEXT("power_pylon") || PK.Contains(TEXT("pylon")))
                {
                    Pool = PropPylonPool;
                    TargetCm = 1650.f;
                    TiltBlend = 0.02f;
                    SinkCm = 18.f;
                }
                else if (PK == TEXT("highway_overpass") || PK.Contains(TEXT("overpass")))
                {
                    Pool = PropOverpassPool;
                    TargetCm = 2400.f;
                    TiltBlend = 0.04f;
                    SinkCm = 22.f;
                }
                else if (bIsHarborPier)
                {
                    Pool = PropPierPool;
                    TargetCm = 1600.f;
                    TiltBlend = 0.0f;
                    SinkCm = 14.f;
                }
                else if (PK == TEXT("suburb_fence_yard") || PK.Contains(TEXT("fence")) || PK.Contains(TEXT("yard")))
                {
                    Pool = PropFencePool;
                    TargetCm = 720.f;
                    TiltBlend = 0.30f;
                    SinkCm = 6.f;
                }
                else if (PK == TEXT("civilian_bus") || PK.Contains(TEXT("bus")) || PK.Contains(TEXT("civ_truck")))
                {
                    Pool = PropBusPool;
                    TargetCm = 1020.f;
                    TiltBlend = 0.42f;
                    SinkCm = 3.f;
                }

                if (Pool)
                {
                    AddInst(Pool, SP.Pos.X, SP.Pos.Y, PZ, PN, TargetCm, SP.YawDeg, TiltBlend, SinkCm);
                    ++ActiveOsmMapData.SpawnedStreetProps;
                }
            }
        }

        TArray<FWW3OsmDistrict> EffectiveDistricts = ActiveOsmMapData.Districts;
        if (EffectiveDistricts.IsEmpty())
        {
            // Synthesize deterministic biome-authentic districts + iconic regional landmarks when a map has no _osm.json yet
            const FString DefaultResKind = bIsUrbanBiome
                ? TEXT("urban_midrise")
                : (bIsTemperate ? TEXT("suburb_house") : TEXT("village_villa"));
            const FString DefaultLandmarkKind = bIsUrbanBiome
                ? TEXT("landmark_tower")
                : (bMapHasWater ? TEXT("landmark_port_crane") : (bIsTemperate ? TEXT("landmark_cathedral") : (BiomeStr.Contains(TEXT("mountain")) ? TEXT("landmark_fortress") : TEXT("landmark_mosque"))));

            const FVector2D SynthAnchors[4] = {
                FVector2D(-5600.f,  4600.f),
                FVector2D( 5600.f, -4600.f),
                FVector2D(-6200.f, -4400.f),
                FVector2D( 6200.f,  4400.f)
            };
            for (int32 di = 0; di < 4; ++di)
            {
                FWW3OsmDistrict D;
                D.Name = FString::Printf(TEXT("District_%d"), di + 1);
                D.Kind = (di == 3) ? TEXT("industrial_depot") : DefaultResKind;
                D.Center = SynthAnchors[di] + FVector2D(Rng.FRandRange(-450.f, 450.f), Rng.FRandRange(-350.f, 350.f));
                D.RadiusUU = 1450.f;
                D.BuildingCount = bIsUrbanBiome ? 7 : 5;
                D.YawDeg = Rng.FRandRange(0.f, 360.f);
                D.bIsLandmark = false;
                EffectiveDistricts.Add(MoveTemp(D));
            }

            // 2 regional landmarks framing North/South ridges
            for (int32 li = 0; li < 2; ++li)
            {
                FWW3OsmDistrict L;
                L.Name = FString::Printf(TEXT("Landmark_%d"), li + 1);
                L.Kind = DefaultLandmarkKind;
                L.Center = FVector2D((li == 0 ? -4200.f : 4200.f), (li == 0 ? 5800.f : -5800.f));
                L.RadiusUU = 650.f;
                L.BuildingCount = 1;
                L.YawDeg = (li == 0) ? 15.f : -165.f;
                L.bIsLandmark = true;
                EffectiveDistricts.Add(MoveTemp(L));
            }
        }

        auto DressNeighborhoodYard = [&](const FVector& BldPos, bool bCivilianDistrict, const FString& TierLower, float CivDensity)
        {
            if (bCivilianDistrict)
            {
                // Civilian city/suburb/town/hamlet blocks: ZERO military crates, oil drums, concrete barriers, chainlink fences, or military jeeps!
                // Dress with realistic urban/suburban life: streetlamps, market stalls, benches/trees, civilian cars/buses, suburb yard fences & flora.
                const bool bIsCityOrTown = (TierLower == TEXT("city") || TierLower == TEXT("town"));
                if (CivLampPool && Rng.FRand() < (bIsCityOrTown ? 0.65f : 0.35f))
                {
                    const float LAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float LX = BldPos.X + FMath::Cos(LAng) * 420.f;
                    const float LY = BldPos.Y + FMath::Sin(LAng) * 420.f;
                    float LZ = 0.f; FVector LN = FVector::UpVector;
                    if (!IsBlocked(LX, LY, true) && TraceGround(LX, LY, LZ, LN, false))
                    {
                        AddInst(CivLampPool, LX, LY, LZ, LN, 640.f, FMath::RadiansToDegrees(LAng) + 90.f, 0.02f, 6.f);
                    }
                }
                if (CivMarketStallPool && bIsCityOrTown && Rng.FRand() < 0.55f * FMath::Clamp(CivDensity, 0.4f, 1.8f))
                {
                    const float MAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float MX = BldPos.X + FMath::Cos(MAng) * Rng.FRandRange(340.f, 470.f);
                    const float MY = BldPos.Y + FMath::Sin(MAng) * Rng.FRandRange(340.f, 470.f);
                    float MZ = 0.f; FVector MN = FVector::UpVector;
                    if (!IsBlocked(MX, MY, true) && TraceGround(MX, MY, MZ, MN, false))
                    {
                        AddInst(CivMarketStallPool, MX, MY, MZ, MN, 340.f, FMath::RadiansToDegrees(MAng) + 90.f, 0.08f, 4.f);
                    }
                }
                if (CivBenchTreePool && Rng.FRand() < (bIsCityOrTown ? 0.50f : 0.30f))
                {
                    const float BAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float BX = BldPos.X + FMath::Cos(BAng) * Rng.FRandRange(380.f, 520.f);
                    const float BY = BldPos.Y + FMath::Sin(BAng) * Rng.FRandRange(380.f, 520.f);
                    float BZ = 0.f; FVector BN = FVector::UpVector;
                    if (!IsBlocked(BX, BY, true) && TraceGround(BX, BY, BZ, BN, false))
                    {
                        AddInst(CivBenchTreePool, BX, BY, BZ, BN, 460.f, Rng.FRandRange(0.f, 360.f), 0.05f, 8.f);
                    }
                }
                if (!bIsCityOrTown && SuburbFencePool)
                {
                    const float FAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float FX = BldPos.X + FMath::Cos(FAng) * 440.f;
                    const float FY = BldPos.Y + FMath::Sin(FAng) * 440.f;
                    float FZ = 0.f; FVector FN = FVector::UpVector;
                    if (!IsBlocked(FX, FY, true) && TraceGround(FX, FY, FZ, FN, false))
                    {
                        AddInst(SuburbFencePool, FX, FY, FZ, FN, 340.f, FMath::RadiansToDegrees(FAng) + 90.f, 0.12f, 4.f);
                    }
                }
                FHismPool* CivVehPool = (bIsCityOrTown && CivBusPool && Rng.FRand() < 0.28f) ? CivBusPool : ParkedVehPool;
                const float CivVehTargetCm = (CivVehPool == CivBusPool) ? 920.f : 440.f;
                if (CivVehPool && Rng.FRand() < 0.45f * FMath::Clamp(CivDensity, 0.5f, 1.6f))
                {
                    const float VAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float VX = BldPos.X + FMath::Cos(VAng) * 520.f;
                    const float VY = BldPos.Y + FMath::Sin(VAng) * 520.f;
                    float VZ = 0.f; FVector VN = FVector::UpVector;
                    if (!IsBlocked(VX, VY, false) && TraceGround(VX, VY, VZ, VN, false))
                    {
                        AddInst(CivVehPool, VX, VY, VZ, VN, CivVehTargetCm, Rng.FRandRange(0.f, 360.f), 0.35f, 4.f);
                    }
                }
            }
            else
            {
                // Industrial / port / military fortress yards retain industrial crates & barriers
                SpawnClutterCluster(BldPos + FVector(Rng.FRandRange(-320.f, 320.f), Rng.FRandRange(-320.f, 320.f), 0.f), 3, 280.f);
            }

            if (TreePools.Num() > 0 && (!bSuppressLushDeciduous || Rng.FRand() < 0.22f))
            {
                const int32 YardTrees = bSuppressLushDeciduous ? 1 : 2;
                for (int32 ti = 0; ti < YardTrees; ++ti)
                {
                    const float TAng = Rng.FRandRange(0.f, 2.f * PI);
                    const float TX = BldPos.X + FMath::Cos(TAng) * Rng.FRandRange(480.f, 820.f);
                    const float TY = BldPos.Y + FMath::Sin(TAng) * Rng.FRandRange(480.f, 820.f);
                    float TZ = 0.f; FVector TN = FVector::UpVector;
                    if (!IsBlocked(TX, TY, false) && TraceGround(TX, TY, TZ, TN, false) && TN.Z >= 0.72f)
                    {
                        AddInst(TreePools[Rng.RandRange(0, TreePools.Num() - 1)], TX, TY, TZ, TN, Rng.FRandRange(560.f, 940.f), Rng.FRandRange(0.f, 360.f), 0.08f, 16.f);
                    }
                }
            }
            if ((GrassPools.Num() > 0 || ScrubPools.Num() > 0) && !bIsColdBiome)
            {
                const int32 YardTufts = bSuppressLushDeciduous ? 1 : 4;
                for (int32 gi = 0; gi < YardTufts; ++gi)
                {
                    const float GX = BldPos.X + Rng.FRandRange(-620.f, 620.f);
                    const float GY = BldPos.Y + Rng.FRandRange(-620.f, 620.f);
                    float GZ = 0.f; FVector GN = FVector::UpVector;
                    if (!IsBlocked(GX, GY, true) && TraceGround(GX, GY, GZ, GN, false))
                    {
                        if (gi == 0 && ScrubPools.Num() > 0)
                        {
                            AddInst(ScrubPools[Rng.RandRange(0, ScrubPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(130.f, 220.f), Rng.FRandRange(0.f, 360.f), 0.45f, 6.f);
                        }
                        else if (GrassPools.Num() > 0)
                        {
                            AddInst(GrassPools[Rng.RandRange(0, GrassPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(115.f, 195.f), Rng.FRandRange(0.f, 360.f), 0.55f, 5.f);
                        }
                    }
                }
            }
        };

        auto IsClearOfBasesAndRoads = [&](float X, float Y) -> bool
        {
            const FVector2D P(X, Y);
            if (FVector2D::Distance(P, Base0_2D) < 3400.f || FVector2D::Distance(P, Base1_2D) < 3400.f)
            {
                return false;
            }
            return !IsBlocked(X, Y, false);
        };

        for (const FWW3OsmDistrict& Dist : EffectiveDistricts)
        {
            const FString TierLower = Dist.SettlementTier.IsEmpty() ? Dist.Kind.ToLower() : Dist.SettlementTier.ToLower();
            const bool bIsCivilianDistrict = !Dist.bIsLandmark
                && TierLower != TEXT("industrial") && TierLower != TEXT("port") && TierLower != TEXT("landmark")
                && !Dist.Kind.ToLower().Contains(TEXT("industrial"))
                && !Dist.Kind.ToLower().Contains(TEXT("port"))
                && !Dist.Kind.ToLower().Contains(TEXT("fort"));

            // Dress city & town centers with paved sidewalk plaza tile + fountain square
            if (bIsCivilianDistrict && (TierLower == TEXT("city") || TierLower == TEXT("town"))
                && IsClearOfBasesAndRoads(Dist.Center.X, Dist.Center.Y))
            {
                float CZ = 0.f; FVector CN = FVector::UpVector;
                if (TraceGround(Dist.Center.X, Dist.Center.Y, CZ, CN, false) && CN.Z >= 0.72f)
                {
                    if (CivSidewalkPlazaPool)
                    {
                        AddInst(CivSidewalkPlazaPool, Dist.Center.X, Dist.Center.Y, CZ, CN, 1400.f, Dist.YawDeg, 0.25f, 2.f);
                    }
                    if (CivFountainPlazaPool)
                    {
                        AddInst(CivFountainPlazaPool, Dist.Center.X, Dist.Center.Y, CZ, CN, 680.f, Dist.YawDeg, 0.05f, 8.f);
                    }
                    ActiveOsmMapData.SettlementCenters.Add(FVector(Dist.Center.X, Dist.Center.Y, CZ));
                }
            }
            else if (bIsCivilianDistrict && Dist.CivilianDensity > 0.f)
            {
                float CZ = 0.f; FVector CN = FVector::UpVector;
                if (TraceGround(Dist.Center.X, Dist.Center.Y, CZ, CN, false))
                {
                    ActiveOsmMapData.SettlementCenters.Add(FVector(Dist.Center.X, Dist.Center.Y, CZ));
                }
            }

            if (Dist.ExplicitBuildings.Num() > 0)
            {
                for (const FWW3OsmBuildingPlacement& BP : Dist.ExplicitBuildings)
                {
                    if (!IsClearOfBasesAndRoads(BP.Pos.X, BP.Pos.Y)) continue;
                    float BZ = 0.f; FVector BN = FVector::UpVector;
                    if (!TraceGround(BP.Pos.X, BP.Pos.Y, BZ, BN, false) || BN.Z < 0.70f) continue;
                    float TargetCm = 900.f;
                    FHismPool* Pool = ResolveOsmArchPool(BP.Kind.IsEmpty() ? Dist.Kind : BP.Kind, TargetCm);
                    if (!Pool) continue;
                    const float FinalCm = TargetCm * BP.ScaleMul;
                    AddInst(Pool, BP.Pos.X, BP.Pos.Y, BZ, BN, FinalCm, BP.YawDeg, 0.04f, 14.f);
                    ExclZones.Add({ BP.Pos, FinalCm * 0.58f, FinalCm * 0.36f });
                    ActiveOsmMapData.SettlementObstacles.Add({ FVector(BP.Pos.X, BP.Pos.Y, BZ), FVector(FinalCm * 0.42f, FinalCm * 0.42f, 520.f), BP.YawDeg, TierLower, Dist.CivilianDensity });
                    if (Dist.bIsLandmark) ++ActiveOsmMapData.SpawnedLandmarks;
                    else ++ActiveOsmMapData.SpawnedDistrictBuildings;
                    DressNeighborhoodYard(FVector(BP.Pos.X, BP.Pos.Y, BZ), bIsCivilianDistrict, TierLower, Dist.CivilianDensity);
                }
            }
            else if (Dist.bIsLandmark)
            {
                if (!IsClearOfBasesAndRoads(Dist.Center.X, Dist.Center.Y)) continue;
                float LZ = 0.f; FVector LN = FVector::UpVector;
                if (!TraceGround(Dist.Center.X, Dist.Center.Y, LZ, LN, false)) continue;
                float TargetCm = 1700.f;
                FHismPool* Pool = ResolveOsmArchPool(Dist.Kind, TargetCm);
                if (!Pool) continue;
                const float FinalCm = TargetCm * Dist.ScaleMul;
                AddInst(Pool, Dist.Center.X, Dist.Center.Y, LZ, LN, FinalCm, Dist.YawDeg, 0.03f, 18.f);
                ExclZones.Add({ Dist.Center, FinalCm * 0.65f, FinalCm * 0.45f });
                ActiveOsmMapData.SettlementObstacles.Add({ FVector(Dist.Center.X, Dist.Center.Y, LZ), FVector(FinalCm * 0.46f, FinalCm * 0.46f, 650.f), Dist.YawDeg, TEXT("landmark"), 0.f });
                ++ActiveOsmMapData.SpawnedLandmarks;
                DressNeighborhoodYard(FVector(Dist.Center.X, Dist.Center.Y, LZ), false, TEXT("landmark"), 0.f);
            }
            else
            {
                const int32 BldCount = FMath::Clamp(Dist.BuildingCount, 2, 12);
                for (int32 bi = 0; bi < BldCount; ++bi)
                {
                    const float Ang = (2.f * PI * static_cast<float>(bi)) / static_cast<float>(BldCount) + Rng.FRandRange(-0.28f, 0.28f);
                    const float RingR = (bi == 0) ? Rng.FRandRange(120.f, 360.f) : Rng.FRandRange(Dist.RadiusUU * 0.38f, Dist.RadiusUU * 0.92f);
                    const float BX = Dist.Center.X + FMath::Cos(Ang) * RingR;
                    const float BY = Dist.Center.Y + FMath::Sin(Ang) * RingR;
                    if (!IsClearOfBasesAndRoads(BX, BY)) continue;
                    float BZ = 0.f; FVector BN = FVector::UpVector;
                    if (!TraceGround(BX, BY, BZ, BN, false) || BN.Z < 0.72f) continue;
                    float TargetCm = 860.f;
                    FHismPool* Pool = ResolveOsmArchPool(Dist.Kind, TargetCm);
                    if (!Pool) continue;
                    const float BYaw = Dist.YawDeg + (bi % 2 == 0 ? 0.f : 90.f) + Rng.FRandRange(-12.f, 12.f);
                    const float BScale = Dist.ScaleMul * Rng.FRandRange(0.88f, 1.15f);
                    const float FinalCm = TargetCm * BScale;
                    AddInst(Pool, BX, BY, BZ, BN, FinalCm, BYaw, 0.04f, 14.f);
                    ExclZones.Add({ FVector2D(BX, BY), FinalCm * 0.56f, FinalCm * 0.34f });
                    ActiveOsmMapData.SettlementObstacles.Add({ FVector(BX, BY, BZ), FVector(FinalCm * 0.42f, FinalCm * 0.42f, 520.f), BYaw, TierLower, Dist.CivilianDensity });
                    ++ActiveOsmMapData.SpawnedDistrictBuildings;
                    DressNeighborhoodYard(FVector(BX, BY, BZ), bIsCivilianDistrict, TierLower, Dist.CivilianDensity);
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // LAYER 3: Organic 3D Tree Groves framing Bases, Roadsides, Towns & Hills (Biome-filtered!)
    // ------------------------------------------------------------------------
    TArray<FVector> TreeAnchors;
    if (TreePools.Num() > 0)
    {
        const int32 BaseGroves  = bSuppressLushDeciduous ? 3 : 12;
        const int32 TownGroves  = bSuppressLushDeciduous ? 1 : 5;
        const int32 FlankGroves = bIsColdBiome ? 20 : (bIsUrbanBiome ? 10 : (bIsDesertBiome ? 12 : 80));

        // Guaranteed scenic groves framing Base0, Base1, and all 6 Towns
        for (const FVector& Center : { Base0, Base1 })
        {
            for (int32 g = 0; g < BaseGroves; ++g)
            {
                const float Ang = (2.f * PI * g) / FMath::Max(1, BaseGroves) + Rng.FRandRange(-0.22f, 0.22f);
                const float R = Rng.FRandRange(1450.f, 3400.f);
                TreeAnchors.Add(Center + FVector(FMath::Cos(Ang) * R, FMath::Sin(Ang) * R, 0.f));
            }
        }
        for (const FVector& TC : TownCenters)
        {
            for (int32 g = 0; g < TownGroves; ++g)
            {
                const float Ang = (2.f * PI * g) / FMath::Max(1, TownGroves) + Rng.FRandRange(-0.32f, 0.32f);
                const float R = Rng.FRandRange(1120.f, 2050.f);
                TreeAnchors.Add(TC + FVector(FMath::Cos(Ang) * R, FMath::Sin(Ang) * R, 0.f));
            }
        }
        // Battlefield flanking groves (biome-scaled cluster density)
        for (int32 g = 0; g < FlankGroves; ++g)
        {
            const float GX = Rng.FRandRange(-14200.f, 14200.f);
            const float GY = Rng.FRandRange(-8200.f, 8200.f);
            TreeAnchors.Add(FVector(GX, GY, 0.f));
        }

        for (const FVector& Anchor : TreeAnchors)
        {
            const int32 GroveSize = bSuppressLushDeciduous ? Rng.RandRange(1, 2) : Rng.RandRange(2, 4);
            for (int32 t = 0; t < GroveSize; ++t)
            {
                const float TX = Anchor.X + Rng.FRandRange(-480.f, 480.f);
                const float TY = Anchor.Y + Rng.FRandRange(-480.f, 480.f);
                if (IsBlocked(TX, TY, false)) continue;
                float TZ = 0.f; FVector TN = FVector::UpVector;
                if (!TraceGround(TX, TY, TZ, TN, false) || TN.Z < 0.72f) continue;
                FHismPool* TP = TreePools[Rng.RandRange(0, TreePools.Num() - 1)];
                AddInst(TP, TX, TY, TZ, TN, Rng.FRandRange(640.f, 1120.f), Rng.FRandRange(0.f, 360.f), 0.08f, 18.f, Rng.FRandRange(0.88f, 1.18f), 1.f);

                // Undergrowth around each tree trunk (skipped on snow/arid/urban biomes)
                const int32 UnderCount = bSuppressLushDeciduous ? 1 : 5;
                for (int32 u = 0; u < UnderCount; ++u)
                {
                    const float UX = TX + Rng.FRandRange(-300.f, 300.f);
                    const float UY = TY + Rng.FRandRange(-300.f, 300.f);
                    float UZ = 0.f; FVector UN = FVector::UpVector;
                    if (!TraceGround(UX, UY, UZ, UN, false)) continue;
                    if (u == 0 && ScrubPools.Num() > 0)
                    {
                        AddInst(ScrubPools[Rng.RandRange(0, ScrubPools.Num() - 1)], UX, UY, UZ, UN, Rng.FRandRange(135.f, 240.f), Rng.FRandRange(0.f, 360.f), 0.45f, 8.f);
                    }
                    else if (GrassPools.Num() > 0)
                    {
                        AddInst(GrassPools[Rng.RandRange(0, GrassPools.Num() - 1)], UX, UY, UZ, UN, Rng.FRandRange(125.f, 215.f), Rng.FRandRange(0.f, 360.f), 0.55f, 6.f);
                    }
                }
            }
        }
    }

    // ------------------------------------------------------------------------
    // LAYER 4: Boulders & Shoreline Rocks (Kept clear of Base0/Base1 camera cores!)
    // ------------------------------------------------------------------------
    if (BoulderPools.Num() > 0)
    {
        const FVector2D B0_2D(Base0.X, Base0.Y);
        const FVector2D B1_2D(Base1.X, Base1.Y);
        const bool bKeepHeroClear = ActiveOsmMapData.bHasHeroLandmark && !ActiveOsmMapData.HeroLandmark.IsEmpty();
        const FVector2D Hero2D = ActiveOsmMapData.HeroLandmarkPos2D;
        for (int32 r = 0; r < 240; ++r)
        {
            const float RX = Rng.FRandRange(-14800.f, 14800.f);
            const float RY = Rng.FRandRange(-8600.f, 8600.f);
            if (IsBlocked(RX, RY, false)) continue;
            const bool bSmallRock = (r % 3 != 0);
            if (!bSmallRock && (FVector2D::Distance(FVector2D(RX, RY), B0_2D) < 2400.f || FVector2D::Distance(FVector2D(RX, RY), B1_2D) < 2400.f))
            {
                continue;
            }
            if (bKeepHeroClear && FVector2D::Distance(FVector2D(RX, RY), Hero2D) < (bSmallRock ? 2600.f : 3800.f))
            {
                continue;
            }
            float RZ = 0.f; FVector RN = FVector::UpVector;
            if (!TraceGround(RX, RY, RZ, RN, bSmallRock)) continue;
            FHismPool* BP = BoulderPools[bSmallRock ? (BoulderPools.Num() - 1) : Rng.RandRange(0, BoulderPools.Num() - 1)];
            const float TargetSz = bSmallRock ? Rng.FRandRange(95.f, 210.f) : Rng.FRandRange(240.f, 520.f);
            AddInst(BP, RX, RY, RZ, RN, TargetSz, Rng.FRandRange(0.f, 360.f), 0.35f, TargetSz * 0.14f, Rng.FRandRange(0.85f, 1.3f), Rng.FRandRange(0.75f, 1.15f));
        }
    }

    // ------------------------------------------------------------------------
    // LAYER 5: Biome-Filtered Wild Grass Tufts, Scrub Bushes & Dry Branches
    // ------------------------------------------------------------------------
    if (GrassPools.Num() > 0 || ScrubPools.Num() > 0)
    {
        const int32 RoadStrips   = bIsColdBiome ? 24 : (bSuppressLushDeciduous ? 42 : 160);
        const int32 BroadPatches = bIsColdBiome ? 40 : (bSuppressLushDeciduous ? 75 : 320);
        const int32 TuftsPerPatch = bSuppressLushDeciduous ? 2 : 6;

        // Roadside & base-fringe vegetation strips
        for (int32 s = 0; s < RoadStrips; ++s)
        {
            const float SX = Rng.FRandRange(-13200.f, 13200.f);
            const float Side = (s % 2 == 0) ? 1.f : -1.f;
            const float SY = Side * Rng.FRandRange(440.f, 1550.f);
            for (int32 k = 0; k < TuftsPerPatch; ++k)
            {
                const float GX = SX + Rng.FRandRange(-340.f, 340.f);
                const float GY = SY + Rng.FRandRange(-280.f, 280.f);
                if (IsBlocked(GX, GY, true)) continue;
                float GZ = 0.f; FVector GN = FVector::UpVector;
                if (!TraceGround(GX, GY, GZ, GN, false)) continue;
                if (k == 0 && ScrubPools.Num() > 0)
                {
                    AddInst(ScrubPools[Rng.RandRange(0, ScrubPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(130.f, 240.f), Rng.FRandRange(0.f, 360.f), 0.45f, 8.f);
                }
                else if (GrassPools.Num() > 0)
                {
                    AddInst(GrassPools[Rng.RandRange(0, GrassPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(120.f, 215.f), Rng.FRandRange(0.f, 360.f), 0.55f, 6.f);
                }
            }
        }

        // Broad battlefield organic grass & scrub patches
        for (int32 p = 0; p < BroadPatches; ++p)
        {
            const float PX = Rng.FRandRange(-14200.f, 14200.f);
            const float PY = Rng.FRandRange(-8200.f, 8200.f);
            for (int32 k = 0; k < TuftsPerPatch; ++k)
            {
                const float GX = PX + Rng.FRandRange(-420.f, 420.f);
                const float GY = PY + Rng.FRandRange(-420.f, 420.f);
                if (IsBlocked(GX, GY, true)) continue;
                float GZ = 0.f; FVector GN = FVector::UpVector;
                if (!TraceGround(GX, GY, GZ, GN, false)) continue;
                if (k < 2 && ScrubPools.Num() > 0)
                {
                    AddInst(ScrubPools[Rng.RandRange(0, ScrubPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(130.f, 245.f), Rng.FRandRange(0.f, 360.f), 0.45f, 8.f);
                }
                else if (GrassPools.Num() > 0)
                {
                    AddInst(GrassPools[Rng.RandRange(0, GrassPools.Num() - 1)], GX, GY, GZ, GN, Rng.FRandRange(115.f, 210.f), Rng.FRandRange(0.f, 360.f), 0.55f, 6.f);
                }
            }
        }
    }

    RegisterSettlementNavAndCivilians(Base0, Base1);

    UE_LOG(LogTemp, Display, TEXT("[CoH3Dressing] Spawned %d GPU-instanced photogrammetry props across %d HISM pools (Theme=%s TerrainSMC=%s)"),
        TotalInstances, PoolIdx, *Theme.ToString(), TerrainSMC ? *TerrainSMC->GetName() : TEXT("Fallback"));
}

void AWW3GameMode::SpawnStartingBase(int32 TeamId, const FVector& C, float Yaw)
{
    const FRotator FacingRot(0.f, Yaw, 0.f);
    const FVector FwdDir = FRotationMatrix(FacingRot).GetUnitAxis(EAxis::X);
    const FVector RightDir = FRotationMatrix(FacingRot).GetUnitAxis(EAxis::Y);
    auto RelOffset = [&](float ForwardUU, float RightUU) -> FVector
    {
        return C + FwdDir * ForwardUU + RightDir * RightUU;
    };
    const FWW3FactionDef* Fac = GetTeamFaction(TeamId);

    struct FPlacedOpening
    {
        FVector2D Pos = FVector2D::ZeroVector;
        float RadiusUU = 120.f;
    };
    TArray<FPlacedOpening> Placed;
    Placed.Reserve(20);

    // Seed with any already-spawned entities so opening armies never overlap pre-existing actors
    for (AWW3Entity* Existing : Entities)
    {
        if (IsValid(Existing) && Existing->IsAlive())
        {
            const FVector EL = Existing->GetActorLocation();
            Placed.Add({ FVector2D(EL.X, EL.Y), Existing->GetSelectRadius() });
        }
    }

    auto EstimateSpawnRadius = [&](FName Key, bool bBuilding) -> float
    {
        if (bIsAuthoredMap && bBuilding)
        {
            const FString KL = Key.ToString().ToLower();
            if (KL == TEXT("hq") || KL == TEXT("factory") || KL == TEXT("warfactory")) return 560.f;
            if (KL == TEXT("barracks")) return 500.f;
            if (KL == TEXT("gen") || KL == TEXT("power")) return 240.f;
            if (KL == TEXT("supply") || KL == TEXT("depot") || KL == TEXT("econ")) return 340.f;
            if (KL == TEXT("turret") || KL == TEXT("defense") || KL == TEXT("bunker")) return 220.f;
        }
        if (!Fac) return bBuilding ? 520.f : 140.f;
        const FWW3EntityDef* D = bBuilding ? Fac->Buildings.Find(Key) : Fac->Units.Find(Key);
        if (!D) return bBuilding ? 520.f : 140.f;
        switch (D->Category)
        {
            case EWW3Category::Infantry: return D->IsSingleModelInfantry() ? 78.f : 128.f;
            case EWW3Category::Vehicle:  return FWW3ScaleTable::ResolveVehicleSizeCm(D->Key, D->Cls, D->Radius) * 0.54f;
            case EWW3Category::Aircraft: return FWW3ScaleTable::ResolveAircraftSizeCm(D->Key) * 0.50f;
            case EWW3Category::Naval:    return FWW3ScaleTable::ResolveNavalSizeCm(D->Key) * 0.50f;
            case EWW3Category::Building:
            default:                     return FWW3ScaleTable::ResolveBuildingSizeCm(D->Key, D->Footprint) * 0.54f;
        }
    };

    auto IsClearOfPlaced = [&](const FVector2D& Cand, float CandR) -> bool
    {
        const float MinGapUU = bIsAuthoredMap ? 80.f : 120.f;
        for (const FPlacedOpening& P : Placed)
        {
            const float MinSep = CandR + P.RadiusUU + MinGapUU;
            if (FVector2D::DistSquared(Cand, P.Pos) < MinSep * MinSep)
            {
                return false;
            }
        }
        return true;
    };

    auto FindClearSpot = [&](const FVector& Desired, float CandR) -> FVector
    {
        FVector2D Best(Desired.X, Desired.Y);
        if (IsClearOfPlaced(Best, CandR)) return Desired;
        for (int32 Ring = 1; Ring <= 8; ++Ring)
        {
            const float Dist = static_cast<float>(Ring) * 220.f;
            for (int32 s = 0; s < 16; ++s)
            {
                const float Ang = (2.f * PI * static_cast<float>(s)) / 16.f;
                const FVector2D Cand = Best + FVector2D(FMath::Cos(Ang) * Dist, FMath::Sin(Ang) * Dist);
                if (IsClearOfPlaced(Cand, CandR))
                {
                    return FVector(Cand.X, Cand.Y, Desired.Z);
                }
            }
        }
        return Desired;
    };

    UWorld* W = GetWorld();
    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;

    auto SpawnOpening = [&](FName Key, bool bBuilding, const FVector& Desired) -> AWW3Entity*
    {
        const float EstR = EstimateSpawnRadius(Key, bBuilding);
        const FVector ClearLoc = FindClearSpot(Desired, EstR);
        AWW3Entity* E = SpawnEntity(TeamId, Key, bBuilding, ClearLoc, true, Yaw);
        if (E)
        {
            const float RealR = E->GetSelectRadius();
            const FVector CurLoc = E->GetActorLocation();
            if (!IsClearOfPlaced(FVector2D(CurLoc.X, CurLoc.Y), RealR))
            {
                FVector Adjusted = FindClearSpot(CurLoc, RealR);
                if (PathSys && PathSys->IsGridBuilt() && E->Def.Category != EWW3Category::Aircraft && E->Def.Category != EWW3Category::Naval)
                {
                    Adjusted.Z = PathSys->SampleTerrainHeightZ(Adjusted, true);
                }
                E->SetActorLocation(Adjusted);
            }
            const FVector FinalLoc = E->GetActorLocation();
            Placed.Add({ FVector2D(FinalLoc.X, FinalLoc.Y), RealR });
        }
        return E;
    };

    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    const bool bSpawnHarvester = Spec->Economy.bHarvestersEnabledInBattle || (MatchMode == EWW3MatchMode::Tutorial);

    if (MatchMode == EWW3MatchMode::TestRange)
    {
        // P6 Test Range Pre-Built Bases:
        // Blue (Team 0): hq, 2x gen, barracks, factory, airfield (+ shipyard if water)
        // Red  (Team 1): hq, barracks, factory, turret, sam
        const float Span = bIsAuthoredMap ? 0.65f : 1.0f;
        SpawnOpening(TEXT("hq"), true, C);
        if (TeamId == 0)
        {
            SpawnOpening(TEXT("gen"), true, RelOffset(-450.f * Span, -1900.f * Span));
            SpawnOpening(TEXT("gen"), true, RelOffset(-1150.f * Span, -1900.f * Span));
            SpawnOpening(TEXT("barracks"), true, RelOffset(0.f, 2000.f * Span));
            SpawnOpening(TEXT("factory"), true, RelOffset(1250.f * Span, -1700.f * Span));
            if (Fac && !Fac->bNoAir && Fac->Buildings.Contains(TEXT("airfield")))
            {
                SpawnOpening(TEXT("airfield"), true, RelOffset(-1500.f * Span, 1700.f * Span));
            }
            const FWW3MapDef* CurMap = GetCurrentMap();
            const bool bMapHasWater = !bIsAuthoredMap && ActiveTheaterProfile.bHasSeaChannel && (CurMap ? CurMap->bHasWater : false);
            if (bMapHasWater && Fac && !Fac->bNoShip && Fac->Buildings.Contains(TEXT("shipyard")))
            {
                SpawnOpening(TEXT("shipyard"), true, RelOffset(2400.f * Span, 2400.f * Span));
            }
            SpawnOpening(TEXT("dozer"), false, RelOffset(1450.f * Span, -950.f * Span));
            for (int32 i = 0; i < 3; ++i)
            {
                SpawnOpening(TEXT("inf"), false, RelOffset(1900.f * Span, (-450.f + i * 450.f) * Span));
            }
            const FName ArmorKey = (Fac && Fac->Units.Contains(TEXT("tank"))) ? FName(TEXT("tank")) : FName(TEXT("apc"));
            SpawnOpening(ArmorKey, false, RelOffset(2500.f * Span, -450.f * Span));
            SpawnOpening(ArmorKey, false, RelOffset(2500.f * Span,  450.f * Span));
            if (Fac && Fac->Units.Contains(Fac->HeroUnitKey))
            {
                if (AWW3Entity* Hero = SpawnOpening(Fac->HeroUnitKey, false, RelOffset(1450.f * Span, 650.f * Span)))
                {
                    if (!Fac->HeroName.IsEmpty()) Hero->Def.Name = Fac->HeroName;
                    Hero->Def.bLeader = true;
                    Hero->Def.bForceCommander = true;
                    Hero->Def.bSingleModelSquad = true;
                    CachedLeaders[0] = Hero;
                    bLeaderCacheDirty[0] = false;
                }
            }
        }
        else
        {
            SpawnOpening(TEXT("barracks"), true, RelOffset(0.f, 1900.f * Span));
            SpawnOpening(TEXT("factory"), true, RelOffset(0.f, -1900.f * Span));
            SpawnOpening(TEXT("turret"), true, RelOffset(1300.f * Span, -850.f * Span));
            SpawnOpening(TEXT("sam"), true, RelOffset(1300.f * Span, 850.f * Span));
        }
        return;
    }

    if (bIsAuthoredMap)
    {
        // Compact, grounded military FOB cluster around AWW3PlayerStartMarker with asymmetric US armored wedge vs OPFOR irregular flanking formation
        const EWW3VisualBloc OpeningBloc = Fac ? FWW3FactionVisualRegistry::ResolveBloc(Fac->Key) : EWW3VisualBloc::WesternNATO;
        const bool bIrregularLayout = (OpeningBloc == EWW3VisualBloc::AxisResistance || OpeningBloc == EWW3VisualBloc::EasternEurasian);

        SpawnOpening(TEXT("hq"), true, C);
        SpawnOpening(TEXT("barracks"), true, bIrregularLayout ? RelOffset(-180.f, 1280.f) : RelOffset(0.f, 1400.f));
        SpawnOpening(TEXT("gen"), true, bIrregularLayout ? RelOffset(160.f, -1180.f) : RelOffset(-150.f, -1100.f));
        SpawnOpening(TEXT("factory"), true, bIrregularLayout ? RelOffset(-1050.f, -1080.f) : RelOffset(-1150.f, 1180.f));
        // Replace legacy dark dozer with CoH Desert Storm light tactical vehicle (M1151_Humvee for US / Hilux_DShK for OPFOR)
        const FName OpeningSupportKey = (Fac && Fac->Units.Contains(TEXT("jeep"))) ? TEXT("jeep") : TEXT("inf");
        AWW3Entity* SupportVeh = SpawnOpening(
            OpeningSupportKey,
            false,
            bIrregularLayout ? RelOffset(1220.f, -1060.f) : RelOffset(920.f, -1220.f));
        if (bSpawnHarvester)
        {
            AWW3Entity* Truck = SpawnOpening(TEXT("harv"), false, bIrregularLayout ? RelOffset(-780.f, 940.f) : RelOffset(-850.f, 850.f));
            if (Truck) Truck->JobPhase = 1;
        }

        if (bIrregularLayout)
        {
            // Asymmetric OPFOR irregular flanking cluster angled toward the compound gate
            const FVector2D OpforInfOffsets[6] = {
                FVector2D(1020.f, -580.f),
                FVector2D(1320.f, -240.f),
                FVector2D(1120.f,  180.f),
                FVector2D(1480.f,  460.f),
                FVector2D( 880.f,  640.f),
                FVector2D(1560.f, -680.f)
            };
            for (int32 i = 0; i < 6; ++i)
            {
                SpawnOpening(TEXT("inf"), false, RelOffset(OpforInfOffsets[i].X, OpforInfOffsets[i].Y));
            }
            AWW3Entity* Tank0 = SpawnOpening(TEXT("tank"), false, RelOffset(1740.f, -240.f));
            AWW3Entity* Tank1 = SpawnOpening(TEXT("tank"), false, RelOffset(1360.f,  760.f));
            if (MatchMode != EWW3MatchMode::TestRange)
            {
                if (Tank0) Tank0->OrderMove(RelOffset(2520.f, -120.f), false);
                if (Tank1) Tank1->OrderMove(RelOffset(2180.f,  640.f), false);
                if (SupportVeh && SupportVeh->Def.Category == EWW3Category::Vehicle)
                {
                    SupportVeh->OrderMove(RelOffset(2040.f, -680.f), false);
                }
            }
        }
        else
        {
            // Organized US Coalition armored wedge + disciplined two-echelon rifle fireteam line
            const FVector2D USInfOffsets[6] = {
                FVector2D(1100.f, -520.f),
                FVector2D(1100.f,    0.f),
                FVector2D(1100.f,  520.f),
                FVector2D(1460.f, -280.f),
                FVector2D(1460.f,  280.f),
                FVector2D( 820.f,  260.f)
            };
            for (int32 i = 0; i < 6; ++i)
            {
                SpawnOpening(TEXT("inf"), false, RelOffset(USInfOffsets[i].X, USInfOffsets[i].Y));
            }
            AWW3Entity* Tank0 = SpawnOpening(TEXT("tank"), false, RelOffset(1720.f, -560.f));
            AWW3Entity* Tank1 = SpawnOpening(TEXT("tank"), false, RelOffset(1720.f,  560.f));
            // Roll armor & recon forward ~8 m right after match start so fresh curving twin tread tracks appear across the sand!
            if (MatchMode != EWW3MatchMode::TestRange)
            {
                if (Tank0) Tank0->OrderMove(RelOffset(2480.f, -440.f), false);
                if (Tank1) Tank1->OrderMove(RelOffset(2480.f,  660.f), false);
                if (SupportVeh && SupportVeh->Def.Category == EWW3Category::Vehicle)
                {
                    SupportVeh->OrderMove(RelOffset(1620.f, -1080.f), false);
                }
            }
        }

        if (Fac)
        {
            if (Fac->Units.Contains(TEXT("at")))
            {
                SpawnOpening(TEXT("at"), false, bIrregularLayout ? RelOffset(1320.f, 920.f) : RelOffset(1520.f, 780.f));
            }
            if (Fac->Units.Contains(Fac->HeroUnitKey))
            {
                const FVector HeroPos = bIrregularLayout ? RelOffset(920.f, -360.f) : RelOffset(1050.f, 480.f);
                if (AWW3Entity* Hero = SpawnOpening(Fac->HeroUnitKey, false, HeroPos))
                {
                    if (!Fac->HeroName.IsEmpty()) Hero->Def.Name = Fac->HeroName;
                    Hero->Def.bLeader = true;
                    Hero->Def.bForceCommander = true;
                    Hero->Def.bSingleModelSquad = true;
                    if (TeamId >= 0 && TeamId < 2)
                    {
                        CachedLeaders[TeamId] = Hero;
                        bLeaderCacheDirty[TeamId] = false;
                    }
                }
            }
        }
        return;
    }

    SpawnOpening(TEXT("hq"), true, C);
    SpawnOpening(TEXT("barracks"), true, RelOffset(0.f, 2550.f));
    SpawnOpening(TEXT("gen"), true, RelOffset(-450.f, -2400.f));
    SpawnOpening(TEXT("factory"), true, RelOffset(-1850.f, 1650.f));
    SpawnOpening(TEXT("dozer"), false, RelOffset(1950.f, -1250.f));
    if (bSpawnHarvester)
    {
        AWW3Entity* Truck = SpawnOpening(TEXT("harv"), false, RelOffset(-1950.f, 1350.f));
        if (Truck) Truck->JobPhase = 1;
    }

    // Starting CoH3 combat battlegroup: 6 spaced 4-man infantry fireteams + 2 MBTs + AT squad + Faction Hero
    // Placed cleanly forward of the CoH 2360 cm HQ courtyard and clear of the Mass artillery center-lane corridor!
    for (int32 i = 0; i < 6; ++i)
    {
        SpawnOpening(TEXT("inf"), false, RelOffset(2550.f + (i / 3) * 480.f, -540.f + (i % 3) * 540.f));
    }
    SpawnOpening(TEXT("tank"), false, RelOffset(3850.f, -1320.f));
    SpawnOpening(TEXT("tank"), false, RelOffset(3850.f,  1320.f));

    if (Fac)
    {
        if (Fac->Units.Contains(TEXT("at")))
        {
            SpawnOpening(TEXT("at"), false, RelOffset(2900.f, 1180.f));
        }
        if (Fac->Units.Contains(Fac->HeroUnitKey))
        {
            if (AWW3Entity* Hero = SpawnOpening(Fac->HeroUnitKey, false, RelOffset(1950.f, 950.f)))
            {
                if (!Fac->HeroName.IsEmpty()) Hero->Def.Name = Fac->HeroName;
                Hero->Def.bLeader = true;
                Hero->Def.bForceCommander = true;
                Hero->Def.bSingleModelSquad = true;
                if (TeamId >= 0 && TeamId < 2)
                {
                    CachedLeaders[TeamId] = Hero;
                    bLeaderCacheDirty[TeamId] = false;
                }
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
            auto TryLoadPkg = [](const FString& PkgPath) -> UStaticMesh*
            {
                if (PkgPath.IsEmpty() || !FPackageName::IsValidLongPackageName(PkgPath) || !FPackageName::DoesPackageExist(PkgPath))
                {
                    return nullptr;
                }
                const FString ShortName = FPackageName::GetShortName(PkgPath);
                UStaticMesh* Loaded = LoadObject<UStaticMesh>(nullptr, *(PkgPath + TEXT(".") + ShortName), nullptr, LOAD_NoWarn | LOAD_Quiet);
                if (!Loaded)
                {
                    Loaded = LoadObject<UStaticMesh>(nullptr, *PkgPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
                }
                return Loaded;
            };

            UStaticMesh* M = TryLoadPkg(Key);
            if (!M && FPackageName::IsValidLongPackageName(Key) && !Key.Contains(TEXT("/StaticMeshes/")))
            {
                const bool bWave5AssetRoot =
                    Key.StartsWith(TEXT("/Game/Assets/Blocs/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Towns/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Infantry/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Units/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Environment/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle1/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle3/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle4/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle5/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle6/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle7/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle8/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle9/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle10/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Cycle11/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Wave7/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/HeroLandmarks/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/StreetProps/")) ||
                    Key.StartsWith(TEXT("/Game/Assets/Neighborhoods/")) ||
                    Key.StartsWith(TEXT("/Game/Maps/Terrain/"));
                if (bWave5AssetRoot)
                {
                    const FString ShortName = FPackageName::GetShortName(Key);
                    const FString ParentDir = FPackageName::GetLongPackagePath(Key);
                    const FString NestedCandidates[] = {
                        FString::Printf(TEXT("%s/StaticMeshes/%s"), *Key, *ShortName),
                        FString::Printf(TEXT("%s/StaticMeshes/%s"), *ParentDir, *ShortName),
                        FString::Printf(TEXT("%s/%s/StaticMeshes/%s"), *Key, *ShortName, *ShortName)
                    };
                    for (const FString& Cand : NestedCandidates)
                    {
                        if ((M = TryLoadPkg(Cand)) != nullptr)
                        {
                            break;
                        }
                    }
                }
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

void AWW3GameMode::InvalidateEntitySpatialGrid()
{
    bEntitySpatialDirty = true;
    EntitySpatialBuiltFrame = MAX_uint64;
    EntitySpatialWorld.Reset();
    EntitySpatialEntries.Reset();
    EntitySpatialGrid.Reset(64);
}

void AWW3GameMode::EnsureEntitySpatialGrid() const
{
    UWorld* W = GetWorld();
    if (!W) return;
    if (!bEntitySpatialDirty && EntitySpatialBuiltFrame == GFrameCounter && EntitySpatialWorld.Get() == W)
    {
        return;
    }

    EntitySpatialBuiltFrame = GFrameCounter;
    EntitySpatialWorld = W;
    bEntitySpatialDirty = false;

    EntitySpatialEntries.Reset();
    const int32 Num = Entities.Num();
    EntitySpatialEntries.Reserve(Num);
    EntitySpatialGrid.Reset(Num);

    for (AWW3Entity* E : Entities)
    {
        if (!IsValid(E) || !E->IsAlive()) continue;
        const FVector L = E->GetActorLocation();
        FWW3EntitySpatialEntry Entry;
        Entry.Entity         = E;
        Entry.Pos            = FVector2D(static_cast<float>(L.X), static_cast<float>(L.Y));
        Entry.Vel            = E->GetVelocity2D();
        Entry.SelectRadiusUU = E->GetSelectRadius();
        Entry.RadiusUU       = Entry.SelectRadiusUU * (E->IsBuilding() ? 0.96f : 0.88f);
        Entry.MassTons       = E->GetMassTons();
        Entry.Team           = E->Team;
        Entry.Category       = E->Def.Category;
        Entry.Cls            = E->Def.Cls;
        Entry.bIsBuilding    = E->IsBuilding();
        Entry.bIsMoving      = E->IsMoving();
        Entry.bIsCloaked     = E->IsCloaked();
        Entry.bIsIronDome    = E->Def.bIronDome;
        Entry.bIsStealth     = E->Def.bStealth;
        const int32 Idx = EntitySpatialEntries.Add(Entry);
        EntitySpatialGrid.Insert(Idx, Entry.Pos.X, Entry.Pos.Y);
    }
}

void AWW3GameMode::QueryEntitiesInRadius(const FVector& Center, float RadiusUU, TArray<AWW3Entity*>& OutEntities, float ExtraPadUU) const
{
    OutEntities.Reset();
    if (RadiusUU <= 0.f) return;
    EnsureEntitySpatialGrid();

    const float R2 = RadiusUU * RadiusUU;
    const float CX = static_cast<float>(Center.X);
    const float CY = static_cast<float>(Center.Y);
    EntitySpatialGrid.QueryRadius(CX, CY, RadiusUU + ExtraPadUU, [&](int32 EntryIdx) -> bool
    {
        const FWW3EntitySpatialEntry& Entry = EntitySpatialEntries[EntryIdx];
        const float DX = Entry.Pos.X - CX;
        const float DY = Entry.Pos.Y - CY;
        if (DX * DX + DY * DY <= R2)
        {
            if (AWW3Entity* E = Entry.Entity.Get(); IsValid(E) && E->IsAlive())
            {
                OutEntities.Add(E);
            }
        }
        return true;
    });
}

void AWW3GameMode::RegisterEntity(AWW3Entity* E)
{
    if (!E) return;
    if (E->UniqueEntityId == 0)
    {
        E->UniqueEntityId = ++NextEntityUniqueId;
    }
    EntityByUniqueId.Add(E->UniqueEntityId, E);
    Entities.Add(E);
    if (!E->IsBuilding() && E->Def.IsForceCommanderUnit() && E->Team >= 0 && E->Team < 2)
    {
        CachedLeaders[E->Team] = E;
        bLeaderCacheDirty[E->Team] = false;
    }

    // Incrementally insert into current frame's spatial grid so same-frame spawns are immediately discoverable
    UWorld* W = GetWorld();
    if (!bEntitySpatialDirty && W && EntitySpatialBuiltFrame == GFrameCounter && EntitySpatialWorld.Get() == W && E->IsAlive())
    {
        const FVector L = E->GetActorLocation();
        FWW3EntitySpatialEntry Entry;
        Entry.Entity         = E;
        Entry.Pos            = FVector2D(static_cast<float>(L.X), static_cast<float>(L.Y));
        Entry.Vel            = E->GetVelocity2D();
        Entry.SelectRadiusUU = E->GetSelectRadius();
        Entry.RadiusUU       = Entry.SelectRadiusUU * (E->IsBuilding() ? 0.96f : 0.88f);
        Entry.MassTons       = E->GetMassTons();
        Entry.Team           = E->Team;
        Entry.Category       = E->Def.Category;
        Entry.Cls            = E->Def.Cls;
        Entry.bIsBuilding    = E->IsBuilding();
        Entry.bIsMoving      = E->IsMoving();
        Entry.bIsCloaked     = E->IsCloaked();
        Entry.bIsIronDome    = E->Def.bIronDome;
        Entry.bIsStealth     = E->Def.bStealth;
        const int32 Idx = EntitySpatialEntries.Add(Entry);
        EntitySpatialGrid.Insert(Idx, Entry.Pos.X, Entry.Pos.Y);
    }
    else
    {
        bEntitySpatialDirty = true;
    }
}

AWW3Entity* AWW3GameMode::FindEntityByUniqueId(uint32 UniqueId) const
{
    if (UniqueId == 0) return nullptr;
    if (const TWeakObjectPtr<AWW3Entity>* Found = EntityByUniqueId.Find(UniqueId))
    {
        if (AWW3Entity* E = Found->Get(); IsValid(E) && E->IsAlive())
        {
            return E;
        }
    }
    return nullptr;
}

void AWW3GameMode::SyncMassExternalCombatBridge(UWW3MassBattleSubsystem* MassSys)
{
    if (!MassSys) return;

    ExternalTargetsScratch.Reset();
    ExternalTargetsScratch.Reserve(Entities.Num());
    for (AWW3Entity* E : Entities)
    {
        if (!IsValid(E) || !E->IsAlive() || E->UniqueEntityId == 0) continue;
        FWW3ExternalCombatTarget Target;
        Target.ProxyId  = E->UniqueEntityId;
        Target.TeamId   = E->Team;
        Target.WorldPos = E->GetActorLocation();
        Target.RadiusUU = E->GetSelectRadius();
        Target.HP       = E->Health;
        ExternalTargetsScratch.Add(Target);
    }
    MassSys->SetExternalStructureTargets(ExternalTargetsScratch);

    ExternalDamageScratch.Reset();
    MassSys->DrainExternalStructureDamage(ExternalDamageScratch);
    for (const TPair<uint32, float>& Entry : ExternalDamageScratch)
    {
        if (Entry.Value <= 0.f) continue;
        if (AWW3Entity* Victim = FindEntityByUniqueId(Entry.Key))
        {
            Victim->ApplyHit(Entry.Value, nullptr, TEXT("auto"));
        }
    }
}

AWW3Entity* AWW3GameMode::SpawnEntity(int32 TeamId, FName Key, bool bBuilding, const FVector& InLoc, bool bConstructed, float Yaw)
{
    UWorld* W = GetWorld();
    if (!W) return nullptr;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return nullptr;
    const FWW3EntityDef* D = bBuilding ? F->Buildings.Find(Key) : F->Units.Find(Key);
    if (!D) return nullptr;

    FVector Loc = InLoc;
    FHitResult Hit;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3Ground), true);
    if (W->LineTraceSingleByObjectType(Hit, FVector(Loc.X, Loc.Y, 50000.f), FVector(Loc.X, Loc.Y, -50000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
    {
        Loc.Z = Hit.ImpactPoint.Z;
    }
    else Loc.Z = 0.f;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AWW3Entity* E = W->SpawnActor<AWW3Entity>(AWW3Entity::StaticClass(), Loc, FRotator(0.f, Yaw, 0.f), P);
    if (!E) return nullptr;
    E->InitEntity(this, TeamId, *F, *D, bConstructed);
    RegisterEntity(E);
    return E;
}

void AWW3GameMode::Tick(float Dt)
{
    Super::Tick(Dt);
    UWorld* W = GetWorld();
    Entities.RemoveAll([](const TObjectPtr<AWW3Entity>& E) { return !IsValid(E) || E->bDead; });
    CoverProps.RemoveAll([](const TObjectPtr<AWW3CoverPropActor>& P) { return !IsValid(P); });

    AWW3PlayerController* WPC = W ? Cast<AWW3PlayerController>(W->GetFirstPlayerController()) : nullptr;
    const bool bEffectivelyPaused = bInMainMenu || (WPC && WPC->bMatchPaused);

    if (W)
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            if (bEffectivelyPaused != bLastNotifiedPauseState)
            {
                bLastNotifiedPauseState = bEffectivelyPaused;
                Aud->NotifyBattlePaused(bEffectivelyPaused);
            }
            if (!bEffectivelyPaused)
            {
                TickSoundtrackSceneAnalyzer(Dt);
            }
            int32 Outcome = 0;
            if (WinnerTeam >= 0) Outcome = (WinnerTeam == 0) ? 1 : -1;
            const bool bRain = CurrentWeather.Key == TEXT("rain") || CurrentWeather.Key == TEXT("storm");
            // Never pass bInMainMenu=true during an active match pause so battle soundtrack isn't hijacked by Main Menu music!
            Aud->TickAudio(Dt, false, Outcome, bRain);
        }
    }

    // Pause gameplay simulation, combat, economy, weather & AI cleanly while Pause Menu is open
    if (bEffectivelyPaused)
    {
        return;
    }

    MatchTime += Dt;
    SoundBudget = FMath::Min(4.f, SoundBudget + Dt * 4.f);

    if (W)
    {
        if (UWW3MoraleSubsystem* Mor = W->GetSubsystem<UWW3MoraleSubsystem>()) Mor->TickLeaderBuffs(Dt);
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            const FVector CamFocus = WPC ? WPC->GetCameraFocusWorld() : FVector::ZeroVector;
            MassSys->TickMassBattle(Dt, CamFocus);

            MassBridgeSyncAccum += Dt;
            if (MassBridgeSyncAccum >= 0.25f)
            {
                MassBridgeSyncAccum = 0.f;
                SyncMassExternalCombatBridge(MassSys);
            }

            TArray<FWW3MassCombatEvent> MassEvents;
            MassSys->ConsumeCombatEvents(MassEvents);
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>(); Aud && MassEvents.Num() > 0)
            {
                // Forward Mass battle gunfire & explosions into live combat SFX and dynamic soundtrack intensity!
                const int32 MaxAudEvents = FMath::Min(MassEvents.Num(), 24);
                for (int32 ei = 0; ei < MaxAudEvents; ++ei)
                {
                    const FWW3MassCombatEvent& Ev = MassEvents[ei];
                    const bool bIsExplosion = (Ev.Kind == FWW3MassCombatEvent::EKind::Explosion
                        || Ev.Kind == FWW3MassCombatEvent::EKind::ArtilleryCrater
                        || Ev.Kind == FWW3MassCombatEvent::EKind::UnitDestroyed);
                    const FVector EvWorldLoc = (bIsExplosion && !Ev.EndWorld.IsNearlyZero())
                        ? Ev.EndWorld
                        : Ev.StartWorld;
                    Aud->IngestMassCombatEvent(EvWorldLoc, CamFocus, bIsExplosion, Ev.WeaponClass);
                }
            }
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                // Route all Mass combat visuals into pooled flipbook/decal VFX director (zero SpawnActor churn!)
                VfxDir->ConsumeMassCombatEvents(MassEvents);
                int32 CraterMarksThisFrame = 0;
                for (const FWW3MassCombatEvent& Ev : MassEvents)
                {
                    if (Ev.Kind == FWW3MassCombatEvent::EKind::ArtilleryCrater)
                    {
                        if (CraterMarksThisFrame < 4)
                        {
                            VfxDir->StampCraterDecal(Ev.StartWorld, 185.f, false);
                            ++CraterMarksThisFrame;
                        }
                        if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
                        {
                            Terr->RegisterCrater(Ev.StartWorld, 340.f);
                        }
                    }
                }
            }
            else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
            {
                // Fallback to legacy Niagara subsystem if director is unavailable
                VfxSys->ConsumeMassCombatEvents(MassEvents);
                int32 CraterMarksThisFrame = 0;
                for (const FWW3MassCombatEvent& Ev : MassEvents)
                {
                    if (Ev.Kind == FWW3MassCombatEvent::EKind::ArtilleryCrater)
                    {
                        if (CraterMarksThisFrame < 4)
                        {
                            SpawnImpactCrater(Ev.StartWorld, 175.f);
                            ++CraterMarksThisFrame;
                        }
                        if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
                        {
                            Terr->RegisterCrater(Ev.StartWorld, 340.f);
                        }
                    }
                }
            }
            else
            {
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
                        SpawnImpactCrater(Ev.StartWorld, 185.f);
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
        }
    }

    BaseUnderAttackAlertCooldown = FMath::Max(0.f, BaseUnderAttackAlertCooldown - Dt);
    TroopsUnderFireAlertCooldown = FMath::Max(0.f, TroopsUnderFireAlertCooldown - Dt);
    SiloLaunchBannerTimer = FMath::Max(0.f, SiloLaunchBannerTimer - Dt);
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
    TickPendingSalvos(Dt);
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
    TickDynamicWeather(Dt);

    // P6 Test Range per-tick sandbox enforcement: infinite treasury, zero Team-0 cooldowns, 30x/instant superweapon, 4s target-pack auto-respawn
    if (MatchMode == EWW3MatchMode::TestRange)
    {
        const UWW3SpecDatabase* TRSpec = UWW3SpecDatabase::GetOrDefault(this);
        for (FWW3TeamState& T : Teams)
        {
            if (T.Funds < static_cast<float>(TRSpec->TestRange.RefillThreshold))
            {
                T.Funds = static_cast<float>(TRSpec->TestRange.RefillValue);
            }
            if (const FWW3FactionDef* TF = GetTeamFaction(T.TeamId); TF && HasBuilding(T.TeamId, TEXT("uplink")) && !T.HasLowPower())
            {
                T.SuperCharge = TF->Superweapon.ChargeSec;
            }
        }
        if (Teams.IsValidIndex(0))
        {
            FWW3TeamState& T0 = Teams[0];
            T0.LeaderAbilityCooldown = 0.f;
            T0.GeneralPowerCooldown = 0.f;
            T0.AirborneCooldown = 0.f;
            T0.RepairPowerCooldown = 0.f;
            T0.BunkerBusterCooldown = 0.f;
            T0.NationPowerCooldown = 0.f;
            T0.BlocSignatureCooldown = 0.f;
            T0.SurgeOrderCooldown = 0.f;
            T0.EmergencyFundCooldown = 0.f;
            T0.DenyPositionCooldown = 0.f;
            T0.PlanCooldown = 0.f;
        }
        if (static_cast<int32>(TestRangeAIMode) <= static_cast<int32>(EWW3TestRangeAI::DefendOnly) && !bTestRangeAutoRespawnSuppressed)
        {
            int32 AliveRedUnits = 0;
            for (const AWW3Entity* E : Entities)
            {
                if (E && E->IsAlive() && E->Team == 1 && !E->IsBuilding())
                {
                    ++AliveRedUnits;
                }
            }
            if (AliveRedUnits == 0)
            {
                TestRangeRespawnAccum += Dt;
                if (TestRangeRespawnAccum >= TRSpec->TestRange.RespawnSec)
                {
                    TestRangeRespawnAccum = 0.f;
                    AWW3Entity* RedHQ = FindHQ(1);
                    const FVector RespawnAnchor = RedHQ ? RedHQ->GetActorLocation() : FVector(BaseSeparation * 0.5f, 0.f, 0.f);
                    TestRangeSpawnEnemyOutpost(RespawnAnchor);
                }
            }
            else
            {
                TestRangeRespawnAccum = 0.f;
            }
        }
        else
        {
            TestRangeRespawnAccum = 0.f;
        }
    }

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
            TArray<TPair<int32, FVector>> HostileRoadUnits;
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
                else
                {
                    if (E->Def.Category == EWW3Category::Infantry)
                    {
                        InfPositions.Add(TPair<int32, FVector>(E->Team, E->GetActorLocation()));
                    }
                    if (E->IsCombatUnit() && !E->bAbandoned && E->Def.Category != EWW3Category::Aircraft && E->Def.Category != EWW3Category::Naval)
                    {
                        HostileRoadUnits.Add(TPair<int32, FVector>(E->Team, E->GetActorLocation()));
                    }
                }
            }
            if (UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>())
            {
                for (const FWW3TownRecord& TR : TownSys->GetTowns())
                {
                    if (TR.OwnerTeam >= 0 && !TR.bRazed)
                    {
                        const FWW3TeamState* OwnT = GetTeamConst(TR.OwnerTeam);
                        const float RadMult = OwnT ? FMath::Max(0.5f, OwnT->ActiveMods.SupplyRadiusMult) : 1.f;
                        const FWW3AuthoredSectorMeta* SecMeta = FindAuthoredSectorForTown(TR.TownId);
                        const float BaseSupplyR = SecMeta ? FMath::Max(TR.SupplyRadiusUU, SecMeta->SupplyRadiusUU) : TR.SupplyRadiusUU;
                        Terr->RegisterSupplySource(TR.OwnerTeam, TR.Location, BaseSupplyR * RadMult);
                    }
                }
            }
            Terr->UpdateEnemyRoadBlocks(HostileRoadUnits);
            Terr->RecomputeSupplyNetwork(Teams.Num());
            if (UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>())
            {
                for (const FWW3TownRecord& TR : TownSys->GetTowns())
                {
                    if (TR.OwnerTeam >= 0 && !TR.bRazed)
                    {
                        const bool bCut = !Terr->IsLocationConnectedToHQ(TR.OwnerTeam, TR.Location);
                        TownSys->SetTownCutFromSupply(TR.TownId, bCut);
                    }
                }
            }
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
                    if (MatchTime >= 5.0f)
                    {
                        if (R.OwnerTeam == 0)
                        {
                            PushTacticalAlert(TEXT("SECTOR SECURED"), R.DisplayName, R.Location, FLinearColor(0.24f, 0.94f, 0.44f, 1.f), 9.f);
                            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                            {
                                Aud->PlayUISFX(TEXT("capture"), 0.78f);
                                Aud->PlayBarkByName(PlayerFaction, TEXT("town_taken"), R.Location, -1, 0.90f);
                            }
                        }
                        else if (PrevOwner == 0)
                        {
                            PushTacticalAlert(TEXT("SECTOR LOST!"), R.DisplayName, R.Location, FLinearColor(0.98f, 0.24f, 0.18f, 1.f), 9.f);
                            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                            {
                                Aud->PlayUISFX(TEXT("alert"), 0.72f);
                                Aud->PlayBarkByName(PlayerFaction, TEXT("town_lost"), R.Location, -1, 0.90f);
                            }
                        }
                    }
                }
                if (AWW3CapturableActor* Act = Cast<AWW3CapturableActor>(R.SiteActor.Get()))
                {
                    const FWW3FactionDef* OwnFac = (R.OwnerTeam >= 0) ? GetTeamFaction(R.OwnerTeam) : nullptr;
                    Act->UpdateVisualOwner(R.OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f), R.CaptureProgress);
                }
            }
            SyncWorldFlagpoleNations();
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
            for (const FWW3ReconScanZone& Scan : ReconScanZones)
            {
                if (Scan.Team == 0)
                {
                    FoW->StampVision(Scan.Location, Scan.RadiusUU);
                }
                TArray<AWW3Entity*> Revealed;
                QueryEntitiesInRadius(Scan.Location, Scan.RadiusUU, Revealed);
                for (AWW3Entity* RE : Revealed)
                {
                    if (IsValid(RE) && RE->IsAlive() && AreEnemies(Scan.Team, RE->Team) && RE->Def.bStealth)
                    {
                        RE->RevealStealth(2.f);
                    }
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
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    if (TechSys)
    {
        TechSys->TickCooldowns(Dt);
    }

    EconAccum += Dt;
    if (EconAccum < 0.5f) return;
    const float Step = EconAccum;
    EconAccum = 0.f;

    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;

    // Advance 3-tier territorial towns using BOTH AWW3Entity and UWW3MassBattleSubsystem mobile units
    if (TownSys)
    {
        TownCapturersScratch.Reset();
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && !E->IsBuilding() && E->Def.Category != EWW3Category::Aircraft && E->Def.Category != EWW3Category::Naval)
            {
                TownCapturersScratch.Add(TPair<int32, FVector>(E->Team, E->GetActorLocation()));
            }
        }
        if (UWW3MassBattleSubsystem* MassSys = W ? W->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
        {
            TArray<UWW3MassBattleSubsystem::FUnitSummary> MassSnaps;
            MassSys->GatherRenderSnapshots(MassSnaps);
            TownCapturersScratch.Reserve(TownCapturersScratch.Num() + MassSnaps.Num());
            for (const UWW3MassBattleSubsystem::FUnitSummary& MS : MassSnaps)
            {
                if (MS.HP > 0.f && MS.UnitClass != EWW3MassUnitClass::Aircraft)
                {
                    TownCapturersScratch.Add(TPair<int32, FVector>(MS.TeamId, MS.WorldPos));
                }
            }
        }
        TownSys->TickTowns(Step, TownCapturersScratch);

        // Keep town capture rings & tier visuals synced with subsystem records
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(TR.TownActor.Get()))
            {
                const FWW3FactionDef* OwnFac = (TR.OwnerTeam >= 0) ? GetTeamFaction(TR.OwnerTeam) : nullptr;
                Act->SyncTownVisuals(TR.OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f),
                    TR.Tier, TR.CaptureProgress, TR.bUpgrading, TR.bRazed);
            }
        }
    }

    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    for (FWW3TeamState& T : Teams)
    {
        if (T.bDefeated) continue;
        if (TechSys)
        {
            TechSys->TickMomentum(T.TeamId, Step);
        }
        SyncTeamTechAndTownState(T.TeamId);

        float Income = 0.f;
        int32 BonusPow = 0;
        if (Terr) Terr->ComputeCapturableEconomy(T.TeamId, Income, BonusPow);

        int32 NUnits = 0; float MoraleSum = 0.f;
        int32 EconCount = 0;
        AWW3Entity* HQ = FindHQ(T.TeamId);
        // HQ stipend ($12/s from Spec.Economy.HQStipendPerSec) + 3-tier territorial Town income with Upkeep deduction
        if (HQ) Income += Spec->Economy.HQStipendPerSec;
        if (TownSys)
        {
            const float TownMult = FMath::Max(0.25f, T.ActiveMods.TownIncomeMult);
            float SectorIncome = TownSys->GetTeamTownIncomePerSec(T.TeamId);
            if (bIsAuthoredMap && AuthoredSectors.Num() > 0)
            {
                for (const FWW3AuthoredSectorMeta& Meta : AuthoredSectors)
                {
                    if (const FWW3TownRecord* TR = TownSys->GetTown(Meta.TownId))
                    {
                        if (TR->OwnerTeam == T.TeamId && !TR->bRazed)
                        {
                            // Adjust Outpost's default $15/s to the sector's authored ResourceValue.
                            SectorIncome += (Meta.ResourceValue - Spec->Economy.TownT1IncomePerSec);
                        }
                    }
                }
            }
            const int32 UpkeepBps = UWW3TownEconomySubsystem::ComputeUpkeepRateBps(GetTeamPopUsed(T.TeamId), this);
            const float UpkeepMult = FMath::Clamp(1.f - static_cast<float>(UpkeepBps) / 10000.f, 0.f, 1.f);
            Income += FMath::Max(0.f, SectorIncome) * TownMult * UpkeepMult;
        }

        for (AWW3Entity* E : Entities)
        {
            if (!E || !E->IsAlive() || E->Team != T.TeamId) continue;
            if (!E->IsBuilding())
            {
                ++NUnits; MoraleSum += E->Morale;
                // Field repair & ammo resupply support: harv (mobile support truck), dozer, and engineer infantry!
                // WAVE7_C3_HOOK: Set bEnableLegacyGameModeSupportAuras = false once Track C3 per-entity support auras on AWW3Entity are merged to prevent double-healing.
                constexpr bool bEnableLegacyGameModeSupportAuras = true;
                if (bEnableLegacyGameModeSupportAuras)
                {
                    const bool bIsHarv = (E->Def.Cls == TEXT("harv"));
                    const bool bIsDozer = (E->Def.Cls == TEXT("dozer"));
                    const bool bIsEngineer = (E->Def.Category == EWW3Category::Infantry &&
                        (E->Def.Cls == TEXT("eng") || E->Def.Key == TEXT("eng") || E->Def.Name.Contains(TEXT("Engineer"), ESearchCase::IgnoreCase)));
                    if (bIsHarv || bIsDozer || bIsEngineer)
                    {
                        const float SupportRadiusUU = bIsHarv ? 1600.f : 750.f;
                        const float RepairPerSec = bIsDozer ? 24.f : (bIsEngineer ? 20.f : 10.f);
                        TArray<AWW3Entity*> NearbySupport;
                        QueryEntitiesInRadius(E->GetActorLocation(), SupportRadiusUU, NearbySupport);
                        for (AWW3Entity* Ally : NearbySupport)
                        {
                            if (IsValid(Ally) && Ally != E && Ally->IsAlive() && Ally->Team == T.TeamId && !Ally->IsBuilding())
                            {
                                if (Ally->Health < Ally->MaxHealth || Ally->HasAnyVehicleCrit())
                                {
                                    Ally->ApplyFieldRepair(RepairPerSec * Step, Step);
                                }
                                if (bIsHarv && Ally->MaxAmmo > 0.f && Ally->Ammo < Ally->MaxAmmo)
                                {
                                    Ally->Ammo = FMath::Min(Ally->MaxAmmo, Ally->Ammo + 2.5f * Step);
                                }
                            }
                        }
                    }
                }
            }
            else if (E->bConstructed && E->Def.Key == TEXT("econ") && !E->IsDisabled())
            {
                Income += Spec->Economy.GetEconBuildingIncomePerSec(EconCount++);
            }
        }
        const FWW3FactionDef* F = GetTeamFaction(T.TeamId);
        // Force Commander passive income + Emergency Fund penalty + Easy-only AI handicap (Medium/Hard/Brutal 1.0x fair!)
        if (F && !T.bCommanderLost)
        {
            Income += F->Commander.PassiveIncomePerSec;
        }
        if (T.EmergencyFundPenaltyTimer > 0.f)
        {
            Income *= 0.50f;
        }
        if (T.bAI && AIDifficulty == 0 && MatchMode != EWW3MatchMode::TestRange)
        {
            Income *= 0.70f;
        }
        T.LastIncomePerSec = Income;
        T.Funds += Income * Step;
        if (MatchMode == EWW3MatchMode::TestRange && T.Funds < static_cast<float>(Spec->TestRange.RefillThreshold))
        {
            T.Funds = static_cast<float>(Spec->TestRange.RefillValue);
        }
        T.Morale = NUnits ? MoraleSum / NUnits : 100.f;
        if (F && HasBuilding(T.TeamId, TEXT("uplink")) && !T.HasLowPower())
        {
            const float SuperRate = (MatchMode == EWW3MatchMode::TestRange) ? Spec->TestRange.SuperChargeMult : 1.f;
            T.SuperCharge = FMath::Min(F->Superweapon.ChargeSec, T.SuperCharge + Step * SuperRate);
        }
        // Cooldown decay for all General's Powers & High-Stakes Orders
        const float CdMul = (T.ActivePosture == EWW3StrategicPosture::DeepStrike) ? 1.25f : 1.f;
        T.LeaderAbilityCooldown = FMath::Max(0.f, T.LeaderAbilityCooldown - Step * CdMul);
        T.GeneralPowerCooldown  = FMath::Max(0.f, T.GeneralPowerCooldown - Step * CdMul);
        T.AirborneCooldown      = FMath::Max(0.f, T.AirborneCooldown - Step * CdMul);
        T.RepairPowerCooldown   = FMath::Max(0.f, T.RepairPowerCooldown - Step * CdMul);
        T.BunkerBusterCooldown  = FMath::Max(0.f, T.BunkerBusterCooldown - Step * CdMul);
        T.NationPowerCooldown   = FMath::Max(0.f, T.NationPowerCooldown - Step * CdMul);
        T.BlocSignatureCooldown = FMath::Max(0.f, T.BlocSignatureCooldown - Step * CdMul);
        T.SurgeOrderCooldown    = FMath::Max(0.f, T.SurgeOrderCooldown - Step);
        T.EmergencyFundCooldown = FMath::Max(0.f, T.EmergencyFundCooldown - Step);
        T.DenyPositionCooldown  = FMath::Max(0.f, T.DenyPositionCooldown - Step);
        T.PlanCooldown          = FMath::Max(0.f, T.PlanCooldown - Step);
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
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    const int32 MakeHQ = Spec->Economy.PowerMakeHQ;
    const int32 MakeGen = Spec->Economy.PowerMakeGen;
    UWW3TerritorySubsystem* Terr = GetWorld() ? GetWorld()->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    for (FWW3TeamState& T : Teams)
    {
        T.PowerMade = T.ActiveMods.BonusPower;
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
        if (E->Def.Key == TEXT("hq")) T->PowerMade += MakeHQ;
        else if (E->Def.Key == TEXT("gen")) T->PowerMade += MakeGen;
        else
        {
            const int32 SpecUse = Spec->Economy.GetPowerUseForKey(E->Def.Key);
            if (SpecUse > 0) T->PowerUsed += SpecUse;
            else if (E->Def.PowerDelta > 0) T->PowerMade += E->Def.PowerDelta;
            else if (E->Def.PowerDelta < 0) T->PowerUsed += -E->Def.PowerDelta;
            else if (const int32* U = PowerUse.Find(E->Def.Key)) T->PowerUsed += *U;
        }
    }
    // Enforce low-power disabling of radio, radar, SAM, uplink, airfield, coast & power-draining structures
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->IsBuilding() && E->bConstructed)
        {
            const FWW3TeamState* T = GetTeamConst(E->Team);
            const bool bLowPow = (T && T->HasLowPower());
            const bool bPowerCritical =
                (E->Def.Key == TEXT("radio") || E->Def.Key == TEXT("radar") ||
                 E->Def.Key == TEXT("sam") || E->Def.Key == TEXT("uplink") ||
                 E->Def.Key == TEXT("airfield") || E->Def.Key == TEXT("coast") ||
                 Spec->Economy.GetPowerUseForKey(E->Def.Key) > 0 ||
                 E->Def.PowerDelta < 0);
            E->bPoweredOffline = bLowPow && bPowerCritical;
        }
        else
        {
            E->bPoweredOffline = false;
        }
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
    if (Dt <= 0.f)
    {
        ApplyConditionAndWeatherVisuals(true);
        return;
    }
    if (!bLiveDayCycleEnabled)
    {
        return; // Keep golden-hour / dusk / night sun static with zero VSM cache thrashing
    }
    TimeOfDayHours = FMath::Fmod(TimeOfDayHours + (24.f * Dt) / FMath::Max(60.f, DayCycleSec), 24.f);
    SunUpdateAccum += Dt;
    if (SunUpdateAccum >= 3.0f)
    {
        ApplyConditionAndWeatherVisuals(false);
    }
}

void AWW3GameMode::TickWeather(float Dt)
{
    // Preserve authored map lighting/atmosphere under default Day/Clear conditions
    if (bIsAuthoredMap && (SelectedConditionIndex == 1 || SelectedConditionIndex == 0))
    {
        return;
    }
    WeatherAccum += Dt;
    if (WeatherAccum < WeatherCycleSec) return;
    WeatherAccum = 0.f;
    UWorld* W = GetWorld();
    if (WeatherKinds.Num() <= 1 || SimRand01(W) > WeatherChangeChance) return;
    TArray<FName> Keys;
    WeatherKinds.GetKeys(Keys);
    Keys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
    const FName OldKey = CurrentWeather.Key;
    CurrentWeather = WeatherKinds[Keys[SimRandInt(W, 0, Keys.Num() - 1)]];
    if (CurrentWeather.Key != OldKey)
    {
        ApplyConditionAndWeatherVisuals(true);
        if (W)
        {
            if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
            {
                PhysSys->SetWeatherWind(CurrentWeather.Key);
            }
        }
    }
}

void AWW3GameMode::TickDynamicWeather(float Dt)
{
    // Strictly disabled in headless / NullRHI / commandlet / 500v500 benchmark soak so tick budget stays ~2.5ms!
    if (bHeadlessBenchmarkMode || !FApp::CanEverRender() || IsRunningCommandlet() || IsRunningDedicatedServer())
    {
        return;
    }

    UWorld* W = GetWorld();
    if (!W || !SphereMesh) return;

    // 1. Classify active atmospheric weather particle mode from explicit weather state + active map biome
    const FWW3MapDef* CurMap = GetCurrentMap();
    const FString MapIdL = CurMap ? CurMap->Id.ToString().ToLower() : FString();
    const FString ThemeL = CurMap ? CurMap->Theme.ToString().ToLower() : FString();
    const FString BiomeL = (!ActiveOsmMapData.Biome.IsEmpty() ? ActiveOsmMapData.Biome : ActiveTheaterProfile.BiomeKey.ToString()).ToLower();
    const FString WxL = CurrentWeather.Key.ToString().ToLower();

    const bool bSnowBiome = (SelectedSeasonIndex == 3)
        || ThemeL == TEXT("snow") || ThemeL == TEXT("arctic")
        || BiomeL.Contains(TEXT("snow")) || BiomeL.Contains(TEXT("arctic")) || BiomeL.Contains(TEXT("alpine")) || BiomeL.Contains(TEXT("taiga"))
        || MapIdL == TEXT("korean_dmz") || MapIdL == TEXT("arctic_convoy") || MapIdL == TEXT("salang_pass")
        || MapIdL == TEXT("kashmir_lac") || MapIdL == TEXT("kashmir_siachen") || MapIdL == TEXT("murmansk") || MapIdL == TEXT("lofoten") || MapIdL == TEXT("siberian_taiga")
        || MapIdL == TEXT("finland_karelia") || MapIdL == TEXT("moscow_river");

    const bool bDesertBiome =
        ThemeL == TEXT("desert") || ThemeL == TEXT("arid")
        || BiomeL.Contains(TEXT("desert")) || BiomeL.Contains(TEXT("arid")) || BiomeL.Contains(TEXT("urban_levant"))
        || MapIdL == TEXT("strait") || MapIdL == TEXT("gaza") || MapIdL.Contains(TEXT("hormuz"))
        || MapIdL == TEXT("bab_el_mandeb_strait") || MapIdL == TEXT("red_sea_convoy") || MapIdL == TEXT("suez_canal") || MapIdL == TEXT("sinai_mesa") || MapIdL == TEXT("sinai_suez_south") || MapIdL == TEXT("yemen_aden_port")
        || MapIdL == TEXT("cairo_nile") || MapIdL == TEXT("dubai_marina") || MapIdL == TEXT("golan_heights")
        || MapIdL == TEXT("empty_quarter") || MapIdL == TEXT("siwa_oasis") || MapIdL == TEXT("kuwait_burgan");

    const bool bTemperateOrUrbanBiome =
        ThemeL == TEXT("temperate") || ThemeL == TEXT("green") || ThemeL == TEXT("urban") || ThemeL == TEXT("city")
        || MapIdL == TEXT("london_thames") || MapIdL == TEXT("donbas_industrial")
        || MapIdL == TEXT("paris_seine") || MapIdL == TEXT("baltic_suwalki") || MapIdL == TEXT("istanbul_bosphorus")
        || MapIdL == TEXT("rome_tiber") || MapIdL == TEXT("black_sea_crimea")
        || MapIdL == TEXT("berlin_spree") || MapIdL == TEXT("washington_potomac")
        || MapIdL == TEXT("new_york_harbor") || MapIdL == TEXT("barcelona_port")
        || MapIdL == TEXT("beijing_ring") || MapIdL == TEXT("kuala_lumpur_twin") || MapIdL == TEXT("toronto_lakefront") || MapIdL == TEXT("rotterdam_europoort")
        || MapIdL == TEXT("delhi_yamuna") || MapIdL == TEXT("kyoto_osaka_bay") || MapIdL == TEXT("marseille_med")
        || MapIdL == TEXT("sydney_harbor") || MapIdL == TEXT("okinawa_naha") || MapIdL == TEXT("panama_gatun")
        || MapIdL == TEXT("mumbai_harbor") || MapIdL == TEXT("rio_guanabara") || MapIdL == TEXT("singapore_malacca")
        || MapIdL == TEXT("athens_piraeus") || MapIdL == TEXT("yucatan_cancun") || MapIdL == TEXT("bosphorus_black_sea") || MapIdL == TEXT("taiwan_kaohsiung") || MapIdL == TEXT("taiwan_penghu")
        || BiomeL.Contains(TEXT("temperate")) || BiomeL.Contains(TEXT("europe")) || BiomeL.Contains(TEXT("urban"));

    uint8 DesiredMode = 0; // 0=None, 1=SnowFlurries, 2=DesertDust, 3=RainStreaks
    if (WxL == TEXT("snow"))
    {
        DesiredMode = 1;
    }
    else if (WxL == TEXT("sandstorm") || WxL == TEXT("dust"))
    {
        DesiredMode = 2;
    }
    else if (WxL == TEXT("rain") || WxL == TEXT("storm"))
    {
        DesiredMode = 3;
    }
    else if (WxL == TEXT("overcast") || WxL == TEXT("fog"))
    {
        DesiredMode = bSnowBiome ? 1 : (bDesertBiome ? 2 : 3);
    }
    else if (bSnowBiome)
    {
        DesiredMode = 1;
    }
    else if (bDesertBiome)
    {
        DesiredMode = 2;
    }
    else if (bTemperateOrUrbanBiome && (SelectedConditionIndex == 5 || SelectedSeasonIndex == 2))
    {
        DesiredMode = 3;
    }

    if (DesiredMode == 0)
    {
        if (IsValid(DynamicWeatherISM) && DynamicWeatherISM->IsVisible())
        {
            DynamicWeatherISM->SetVisibility(false);
        }
        ActiveDynamicWeatherMode = 0;
        return;
    }

    // 2. Lazily allocate single zero-GC host actor + 36-instance ISM once per match
    constexpr float HalfXY = 2300.f;
    constexpr float MinZ = 80.f;
    constexpr float MaxZ = 1900.f;
    constexpr float DustMaxZ = 980.f;

    if (!IsValid(DynamicWeatherHost) || !IsValid(DynamicWeatherISM))
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        DynamicWeatherHost = W->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, P);
        if (!IsValid(DynamicWeatherHost)) return;

        USceneComponent* WxRoot = NewObject<USceneComponent>(DynamicWeatherHost, TEXT("WW3_DynamicWeatherRoot"));
        WxRoot->SetMobility(EComponentMobility::Movable);
        DynamicWeatherHost->SetRootComponent(WxRoot);
        WxRoot->RegisterComponent();

        DynamicWeatherISM = NewObject<UInstancedStaticMeshComponent>(DynamicWeatherHost, TEXT("WW3_DynamicWeatherISM"));
        DynamicWeatherISM->SetupAttachment(WxRoot);
        DynamicWeatherISM->SetMobility(EComponentMobility::Movable);
        DynamicWeatherISM->SetStaticMesh(SphereMesh);
        DynamicWeatherISM->SetCastShadow(false);
        DynamicWeatherISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        DynamicWeatherISM->SetGenerateOverlapEvents(false);
        DynamicWeatherISM->bAffectDistanceFieldLighting = false;
        DynamicWeatherISM->bUseAsOccluder = false;

        if (UMaterialInterface* BaseWxMat = GetFXMaterial())
        {
            DynamicWeatherMID = UMaterialInstanceDynamic::Create(BaseWxMat, DynamicWeatherHost);
            if (DynamicWeatherMID)
            {
                DynamicWeatherISM->SetMaterial(0, DynamicWeatherMID);
            }
        }

        DynamicWeatherISM->RegisterComponent();

        FRandomStream Rng(0xC4F1A7);
        WeatherMoteTransformsScratch.SetNumUninitialized(NumWeatherMotes);
        for (int32 i = 0; i < NumWeatherMotes; ++i)
        {
            WeatherMoteRelOffsets[i] = FVector(
                Rng.FRandRange(-HalfXY, HalfXY),
                Rng.FRandRange(-HalfXY, HalfXY),
                Rng.FRandRange(MinZ, MaxZ));
            WeatherMotePhases[i] = Rng.FRandRange(0.f, 6.283185f);
            WeatherMoteSpeeds[i] = Rng.FRandRange(0.78f, 1.28f);
            WeatherMoteScales[i] = Rng.FRandRange(0.75f, 1.35f);
            WeatherMoteTransformsScratch[i] = FTransform::Identity;
            DynamicWeatherISM->AddInstance(FTransform::Identity, true);
        }
        bDynamicWeatherInitialized = true;
        ActiveDynamicWeatherMode = 0; // Force material tint update below
    }

    if (!DynamicWeatherISM->IsVisible())
    {
        DynamicWeatherISM->SetVisibility(true);
    }

    // 3. Apply crisp per-biome material tint when mode transitions
    if (ActiveDynamicWeatherMode != DesiredMode)
    {
        ActiveDynamicWeatherMode = DesiredMode;
        if (DynamicWeatherMID)
        {
            if (DesiredMode == 1)
            {
                // Crisp drifting white snow flurries
                DynamicWeatherMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.98f, 1.00f, 0.72f));
                DynamicWeatherMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 1.18f);
            }
            else if (DesiredMode == 2)
            {
                // Subtle blowing golden desert sand/dust motes
                DynamicWeatherMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.88f, 0.73f, 0.45f, 0.34f));
                DynamicWeatherMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 0.88f);
            }
            else
            {
                // Crisp diagonal silver-slate rain streaks
                DynamicWeatherMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.78f, 0.86f, 0.96f, 0.48f));
                DynamicWeatherMID->SetScalarParameterValue(TEXT("EmissiveBoost"), 1.06f);
            }
        }
    }

    // 4. Locate camera focus anchor cleanly
    FVector Anchor = FVector::ZeroVector;
    if (APlayerController* PC = W->GetFirstPlayerController())
    {
        if (APawn* Pawn = PC->GetPawn())
        {
            Anchor = Pawn->GetActorLocation();
        }
        else if (PC->PlayerCameraManager)
        {
            Anchor = PC->PlayerCameraManager->GetCameraLocation() + PC->PlayerCameraManager->GetActorForwardVector() * 1400.f;
        }
    }

    const float ClampedDt = FMath::Clamp(Dt, 0.001f, 0.05f);
    const float TimeSec = W->GetTimeSeconds();
    const float ActiveMaxZ = (DesiredMode == 2) ? DustMaxZ : MaxZ;
    const float SpanXY = HalfXY * 2.f;
    const float SpanZ = ActiveMaxZ - MinZ;

    FVector WindXY(165.f, 70.f, 0.f);
    if (const UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
    {
        if (!PhysSys->WindVelocityUU.IsNearlyZero())
        {
            WindXY = FVector(PhysSys->WindVelocityUU.X * 0.55f, PhysSys->WindVelocityUU.Y * 0.55f, 0.f);
        }
    }

    if (WeatherMoteTransformsScratch.Num() != NumWeatherMotes)
    {
        WeatherMoteTransformsScratch.SetNumUninitialized(NumWeatherMotes);
    }

    for (int32 i = 0; i < NumWeatherMotes; ++i)
    {
        FVector& Rel = WeatherMoteRelOffsets[i];
        const float Phase = WeatherMotePhases[i];
        const float Spd = WeatherMoteSpeeds[i];
        const float Scl = WeatherMoteScales[i];

        FVector Vel = FVector::ZeroVector;
        FQuat RotQ = FQuat::Identity;
        FVector Scale3D(0.14f * Scl);

        if (DesiredMode == 1)
        {
            // Gently drifting fluttering white snow flurries
            Vel = FVector(
                WindXY.X * 0.65f + FMath::Sin(TimeSec * 1.35f + Phase) * 62.f,
                WindXY.Y * 0.65f + FMath::Cos(TimeSec * 1.10f + Phase) * 52.f,
                -195.f * Spd);
            Scale3D = FVector(0.14f * Scl, 0.14f * Scl, 0.12f * Scl);
        }
        else if (DesiredMode == 2)
        {
            // Subtle wind-swept golden desert sand/dust motes
            Vel = FVector(
                (440.f + WindXY.X * 0.75f) * Spd + FMath::Sin(TimeSec * 1.6f + Phase) * 38.f,
                (170.f + WindXY.Y * 0.75f) * Spd,
                -18.f + FMath::Sin(TimeSec * 2.1f + Phase) * 24.f);
            const FVector DirN = Vel.GetSafeNormal();
            RotQ = DirN.IsNearlyZero() ? FQuat::Identity : DirN.ToOrientationQuat();
            Scale3D = FVector(0.36f * Scl, 0.085f * Scl, 0.065f * Scl);
        }
        else
        {
            // Crisp diagonal rain streaks
            Vel = FVector(
                (340.f + WindXY.X * 0.85f) * Spd,
                (135.f + WindXY.Y * 0.85f) * Spd,
                -1880.f * Spd);
            const FVector DirN = Vel.GetSafeNormal();
            RotQ = DirN.IsNearlyZero() ? FQuat::Identity : FRotationMatrix::MakeFromZ(DirN).ToQuat();
            Scale3D = FVector(0.034f * Scl, 0.034f * Scl, 1.38f * Scl);
        }

        Rel += Vel * ClampedDt;

        // Toroidal wrap inside camera-relative volume (zero allocations!)
        if (Rel.X > HalfXY)       Rel.X -= SpanXY;
        else if (Rel.X < -HalfXY) Rel.X += SpanXY;
        if (Rel.Y > HalfXY)       Rel.Y -= SpanXY;
        else if (Rel.Y < -HalfXY) Rel.Y += SpanXY;
        if (Rel.Z < MinZ)         Rel.Z += SpanZ;
        else if (Rel.Z > ActiveMaxZ) Rel.Z = MinZ + FMath::Fmod(static_cast<float>(Rel.Z) - MinZ, SpanZ);

        WeatherMoteTransformsScratch[i] = FTransform(RotQ, Anchor + Rel, Scale3D);
    }

    DynamicWeatherISM->BatchUpdateInstancesTransforms(0, WeatherMoteTransformsScratch, true, true, true);
}

float AWW3GameMode::DamageMultiplier(FName Weapon, FName ArmorClass) const
{
    const uint8 WIdx = MapWeaponToLUTIndex(Weapon);
    const uint8 AIdx = MapArmorToLUTIndex(ArmorClass);
    if (WIdx < DamageLUTWeaponCount && AIdx < DamageLUTArmorCount)
    {
        return DamageMultLUT[WIdx][AIdx];
    }
    if (!bHasExtraDamageMatrixKeys)
    {
        return 1.f;
    }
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
    if (TeamId >= 0 && TeamId < 2)
    {
        if (AWW3Entity* Cached = CachedLeaders[TeamId].Get(); Cached && Cached->IsAlive() && !Cached->IsBuilding() && Cached->Def.IsForceCommanderUnit() && Cached->Team == TeamId)
        {
            return Cached;
        }
        if (!bLeaderCacheDirty[TeamId] && !CachedLeaders[TeamId].IsValid())
        {
            return nullptr;
        }
        CachedLeaders[TeamId] = nullptr;
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && E->Team == TeamId && !E->IsBuilding() && E->Def.IsForceCommanderUnit())
            {
                CachedLeaders[TeamId] = E;
                bLeaderCacheDirty[TeamId] = false;
                return E;
            }
        }
        bLeaderCacheDirty[TeamId] = false;
        return nullptr;
    }
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && !E->IsBuilding() && E->Def.IsForceCommanderUnit()) return E;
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
    const bool bTestRangeBypass = (MatchMode == EWW3MatchMode::TestRange && TeamId == 0);
    if (!bTestRangeBypass && !D->bAllowedInBattle)
    {
        if (OutReason) *OutReason = TEXT("Unavailable in Battle");
        return false;
    }
    if (!bTestRangeBypass && D->GeneralRankGate > 0 && T->GeneralRank < D->GeneralRankGate)
    {
        if (OutReason) *OutReason = FString::Printf(TEXT("Requires General Rank %d!"), D->GeneralRankGate);
        return false;
    }
    const UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const bool bTechOk = bTestRangeBypass || (TechSys ? TechSys->IsEntityTechUnlocked(TeamId, D->TechTier) : (T->TechTier >= D->TechTier));
    if (!bTechOk)
    {
        if (OutReason) *OutReason = FString::Printf(TEXT("Requires Tech Tier %d!"), D->TechTier);
        return false;
    }
    if (!bTestRangeBypass && !D->Requires.IsNone() && !HasBuilding(TeamId, D->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("Requires %s"), *D->Requires.ToString()); return false; }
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

bool AWW3GameMode::ValidateBuildingPlacement(int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg, FString& OutFailReason) const
{
    OutFailReason.Reset();
    const FWW3TeamState* T = GetTeamConst(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F)
    {
        OutFailReason = TEXT("Invalid team or faction");
        return false;
    }
    const FWW3EntityDef* D = F->Buildings.Find(BuildingKey);
    if (!D)
    {
        OutFailReason = TEXT("Building unavailable for faction");
        return false;
    }

    const float FootprintR = FWW3ScaleTable::ResolveBuildingSizeCm(BuildingKey, D->Footprint) * 0.54f;

    // 1. Playable map bounds check
    if (WorldLoc.X < UWW3PathfindingSubsystem::MinX + FootprintR
        || WorldLoc.X > UWW3PathfindingSubsystem::MaxX - FootprintR
        || WorldLoc.Y < UWW3PathfindingSubsystem::MinY + FootprintR
        || WorldLoc.Y > UWW3PathfindingSubsystem::MaxY - FootprintR)
    {
        OutFailReason = TEXT("Out of map bounds");
        return false;
    }

    UWorld* W = GetWorld();
    const FWW3MapDef* CurMap = GetCurrentMap();

    // 2. NavGrid traversability, water/bridge rejection, and terrain slope < 15 deg (bilinear 4-point gradient)
    if (const UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr)
    {
        if (PathSys->IsGridBuilt())
        {
            if (!PathSys->IsTraversable(WorldLoc, EWW3NavDomain::GroundVehicle))
            {
                OutFailReason = TEXT("Blocked terrain or water");
                return false;
            }

            // Check 4 rotated footprint corners so building never overhangs water/cliffs
            const float Rad = FMath::DegreesToRadians(YawDeg);
            const FVector2D Fwd2D(FMath::Cos(Rad), FMath::Sin(Rad));
            const FVector2D Right2D(-Fwd2D.Y, Fwd2D.X);
            const float CornerOff = FootprintR * 0.65f;
            const FVector2D CornerSigns[4] = { {1.f, 1.f}, {1.f, -1.f}, {-1.f, 1.f}, {-1.f, -1.f} };
            for (const FVector2D& S : CornerSigns)
            {
                const FVector CornerPt(
                    WorldLoc.X + (Fwd2D.X * S.X + Right2D.X * S.Y) * CornerOff,
                    WorldLoc.Y + (Fwd2D.Y * S.X + Right2D.Y * S.Y) * CornerOff,
                    WorldLoc.Z);
                if (!PathSys->IsTraversable(CornerPt, EWW3NavDomain::GroundVehicle))
                {
                    OutFailReason = TEXT("Footprint overhangs blocked terrain or water");
                    return false;
                }
            }

            // Reject bridges and water elevation
            FVector BridgeProbe = WorldLoc;
            bool bOnBridge = false;
            PathSys->ClampPositionToBridgeOrLand(BridgeProbe, FootprintR, EWW3NavDomain::GroundVehicle, bOnBridge);
            if (bOnBridge)
            {
                OutFailReason = TEXT("Cannot build on bridge");
                return false;
            }
            const float ZNoBridge   = PathSys->SampleTerrainHeightZ(WorldLoc, false);
            const float ZWithBridge = PathSys->SampleTerrainHeightZ(WorldLoc, true);
            if ((ZWithBridge - ZNoBridge) > 25.f)
            {
                OutFailReason = TEXT("Cannot build on bridge");
                return false;
            }
            if (CurMap && CurMap->bHasWater && ZNoBridge < -25.f)
            {
                OutFailReason = TEXT("Cannot build on water");
                return false;
            }

            // Bilinear 4-point slope check (< 15 deg)
            constexpr float StepUU = 180.f;
            const float ZPx = PathSys->SampleTerrainHeightZ(WorldLoc + FVector(StepUU, 0.f, 0.f), false);
            const float ZNx = PathSys->SampleTerrainHeightZ(WorldLoc - FVector(StepUU, 0.f, 0.f), false);
            const float ZPy = PathSys->SampleTerrainHeightZ(WorldLoc + FVector(0.f, StepUU, 0.f), false);
            const float ZNy = PathSys->SampleTerrainHeightZ(WorldLoc - FVector(0.f, StepUU, 0.f), false);
            const float DzDx = (ZPx - ZNx) / (2.f * StepUU);
            const float DzDy = (ZPy - ZNy) / (2.f * StepUU);
            const float SlopeDeg = FMath::RadiansToDegrees(FMath::Atan(FMath::Sqrt(DzDx * DzDx + DzDy * DzDy)));
            if (SlopeDeg >= 15.f)
            {
                OutFailReason = FString::Printf(TEXT("Terrain slope too steep (%.0f deg)"), SlopeDeg);
                return false;
            }
        }
    }

    // 3. Minimum clearance from existing buildings
    for (AWW3Entity* E : Entities)
    {
        if (!IsValid(E) || !E->IsAlive() || !E->IsBuilding()) continue;
        if (FVector::Dist2D(E->GetActorLocation(), WorldLoc) < E->GetSelectRadius() + FootprintR + 120.f)
        {
            OutFailReason = TEXT("Too close to existing building");
            return false;
        }
    }

    // 4. Minimum clearance from Towns
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (TownSys && TownSys->FindTownNear(WorldLoc, FootprintR + 520.f) != INDEX_NONE)
    {
        OutFailReason = TEXT("Too close to Town sector");
        return false;
    }

    // 5. Minimum clearance from Capturable sites
    for (AWW3CapturableActor* Cap : CapturableActors)
    {
        if (IsValid(Cap) && FVector::Dist2D(Cap->GetActorLocation(), WorldLoc) < FootprintR + 420.f)
        {
            OutFailReason = TEXT("Too close to capturable site");
            return false;
        }
    }

    // 5b. Authored no-build volumes (if placed in the level)
    for (const TWeakObjectPtr<AWW3NoBuildVolume>& VolPtr : NoBuildVolumes)
    {
        if (const AWW3NoBuildVolume* Vol = VolPtr.Get(); IsValid(Vol) && Vol->OverlapsCircle2D(WorldLoc, FootprintR))
        {
            OutFailReason = Vol->Reason.IsEmpty() ? TEXT("Construction restricted in this zone") : Vol->Reason;
            return false;
        }
    }

    // 6. Friendly territory / supply check (with 2800 UU base/town grace radius; skipped in TestRange sandbox)
    if (MatchMode != EWW3MatchMode::TestRange)
    {
        bool bHasFriendlyAnchor = false;
        bool bInFriendlyGrace = false;
        constexpr float BaseGraceR2 = 2800.f * 2800.f;

        for (AWW3Entity* E : Entities)
        {
            if (!IsValid(E) || !E->IsAlive() || !E->IsBuilding() || E->Team != TeamId) continue;
            bHasFriendlyAnchor = true;
            if (FVector::DistSquared2D(E->GetActorLocation(), WorldLoc) <= BaseGraceR2)
            {
                bInFriendlyGrace = true;
                break;
            }
        }
        if (!bInFriendlyGrace && TownSys)
        {
            for (const FWW3TownRecord& TR : TownSys->GetTowns())
            {
                if (TR.OwnerTeam != TeamId || TR.bRazed) continue;
                bHasFriendlyAnchor = true;
                if (FVector::DistSquared2D(TR.Location, WorldLoc) <= BaseGraceR2)
                {
                    bInFriendlyGrace = true;
                    break;
                }
            }
        }
        bool bInSupply = bInFriendlyGrace;
        if (!bInSupply && W)
        {
            if (const UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
            {
                bInSupply = Terr->IsInSupplyArea(TeamId, WorldLoc);
            }
        }
        if (bHasFriendlyAnchor && !bInSupply)
        {
            OutFailReason = TEXT("Outside friendly supply/base territory");
            return false;
        }
    }

    return true;
}

AWW3Entity* AWW3GameMode::TryPlaceBuildingRotated(int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg)
{
    if (!Teams.IsValidIndex(TeamId) || !CanBuild(TeamId, BuildingKey)) return nullptr;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F || !F->Buildings.Contains(BuildingKey)) return nullptr;

    const FVector SnappedLoc(
        FMath::RoundToFloat(static_cast<float>(WorldLoc.X) / 100.f) * 100.f,
        FMath::RoundToFloat(static_cast<float>(WorldLoc.Y) / 100.f) * 100.f,
        WorldLoc.Z);

    FString FailReason;
    if (!ValidateBuildingPlacement(TeamId, BuildingKey, SnappedLoc, YawDeg, FailReason))
    {
        return nullptr;
    }

    const FWW3EntityDef& D = F->Buildings[BuildingKey];
    Teams[TeamId].Funds -= D.CostFunds * F->CostMod;
    return SpawnEntity(TeamId, BuildingKey, true, SnappedLoc, false, YawDeg);
}

AWW3Entity* AWW3GameMode::TryPlaceBuilding(int32 TeamId, FName Key, const FVector& Loc, AWW3Entity* Dozer)
{
    AWW3Entity* Site = TryPlaceBuildingRotated(TeamId, Key, Loc, TeamId == 0 ? 0.f : 180.f);
    if (Site && Dozer && Dozer->IsAlive()) Dozer->OrderBuild(Site);
    return Site;
}

bool AWW3GameMode::TryQueueUnit(AWW3Entity* Building, FName UnitKey, FString* OutReason)
{
    if (!Building || !Building->IsAlive() || !Building->IsBuilding() || !Building->bConstructed) return false;
    if (Building->bPoweredOffline || Building->EWDisabledTimer > 0.f)
    {
        if (OutReason) *OutReason = Building->bPoweredOffline ? TEXT("Building Offline: Restore Power!") : TEXT("Building Disrupted by EW!");
        return false;
    }
    const int32 TeamId = Building->Team;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    FWW3TeamState* T = GetTeam(TeamId);
    if (!F || !T) return false;
    const FWW3EntityDef* U = F->Units.Find(UnitKey);
    if (!U) { if (OutReason) *OutReason = TEXT("Unit unavailable"); return false; }
    const bool bTestRangeBypass = (MatchMode == EWW3MatchMode::TestRange && TeamId == 0);
    const bool bTutorialHarvAllow = (MatchMode == EWW3MatchMode::Tutorial && UnitKey == TEXT("harv"));
    if (!bTestRangeBypass && !U->bAllowedInBattle && !bTutorialHarvAllow)
    {
        if (OutReason) *OutReason = TEXT("Unit unavailable in Battle");
        return false;
    }
    if (!bTestRangeBypass && U->GeneralRankGate > 0 && T->GeneralRank < U->GeneralRankGate)
    {
        const FString Msg = FString::Printf(TEXT("Requires General Rank %d!"), U->GeneralRankGate);
        if (OutReason) *OutReason = Msg;
        return false;
    }
    if (!bTestRangeBypass && U->bOnePerMatchPermanent)
    {
        if (T->PermanentOnePerMatchLost.Contains(UnitKey) || (U->IsForceCommanderUnit() && T->bCommanderLost))
        {
            if (OutReason) *OutReason = TEXT("Unique unit lost permanently this match");
            return false;
        }
    }
    if (!bTestRangeBypass && U->UnitLimit > 0)
    {
        int32 AliveAndQueued = CountUnits(TeamId, UnitKey);
        for (const AWW3Entity* B : Entities)
        {
            if (B && B->IsAlive() && B->Team == TeamId && B->IsBuilding())
            {
                for (const FWW3ProductionItem& QI : B->Queue)
                {
                    if (QI.UnitKey == UnitKey) ++AliveAndQueued;
                }
            }
        }
        if (AliveAndQueued >= U->UnitLimit)
        {
            if (OutReason) *OutReason = FString::Printf(TEXT("Unit limit reached (%d/%d)"), AliveAndQueued, U->UnitLimit);
            return false;
        }
    }
    const UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const bool bTechOk = bTestRangeBypass || (TechSys ? TechSys->IsEntityTechUnlocked(TeamId, U->TechTier) : (T->TechTier >= U->TechTier));
    if (!bTechOk)
    {
        const FString Msg = FString::Printf(TEXT("Requires Tech Tier %d!"), U->TechTier);
        if (OutReason) *OutReason = Msg;
        if (TeamId == 0)
        {
            PushTacticalAlert(TEXT("TECH LOCKED"), Msg, Building->GetActorLocation(), FLinearColor(0.98f, 0.42f, 0.20f, 1.f), 5.f);
        }
        return false;
    }
    const int32 PopCost = GetUnitPopCost(UnitKey, U);
    const int32 PopUsed = GetTeamPopUsed(TeamId, true);
    const int32 PopCap = GetTeamPopCap(TeamId);
    if (PopUsed + PopCost > PopCap)
    {
        if (OutReason) *OutReason = FString::Printf(TEXT("Pop cap reached (%d/%d, need %d)"), PopUsed, PopCap, PopCost);
        return false;
    }
    if (!bTestRangeBypass && !U->Requires.IsNone() && !HasBuilding(TeamId, U->Requires)) { if (OutReason) *OutReason = FString::Printf(TEXT("Requires %s"), *U->Requires.ToString()); return false; }
    float ModCostMult = 1.f;
    if (U->Category == EWW3Category::Infantry)      ModCostMult = T->ActiveMods.InfantryCostMult;
    else if (U->Category == EWW3Category::Vehicle)  ModCostMult = T->ActiveMods.VehicleCostMult;
    const float Cost = U->CostFunds * F->CostMod * FMath::Max(0.25f, ModCostMult);
    if (T->Funds < Cost) { if (OutReason) *OutReason = FString::Printf(TEXT("Need $%.0f"), Cost); return false; }
    T->Funds -= Cost;
    FWW3ProductionItem Item;
    Item.UnitKey = UnitKey;
    Item.Total = FMath::Max(1.5f, U->BuildTimeSec);
    Item.Remaining = Item.Total;
    Building->Queue.Add(Item);
    return true;
}

bool AWW3GameMode::CancelQueuedUnit(AWW3Entity* Building, int32 QueueIndex)
{
    if (!Building || !Building->IsAlive() || !Building->IsBuilding()) return false;
    if (!Building->Queue.IsValidIndex(QueueIndex)) return false;

    const FName UnitKey = Building->Queue[QueueIndex].UnitKey;
    const int32 TeamId = Building->Team;
    if (FWW3TeamState* T = GetTeam(TeamId))
    {
        if (const FWW3FactionDef* F = GetTeamFaction(TeamId))
        {
            if (const FWW3EntityDef* U = F->Units.Find(UnitKey))
            {
                float ModCostMult = 1.f;
                if (U->Category == EWW3Category::Infantry)      ModCostMult = T->ActiveMods.InfantryCostMult;
                else if (U->Category == EWW3Category::Vehicle)  ModCostMult = T->ActiveMods.VehicleCostMult;
                const float Refund = U->CostFunds * F->CostMod * FMath::Max(0.25f, ModCostMult);
                T->Funds += Refund;
            }
        }
    }
    Building->Queue.RemoveAt(QueueIndex);
    return true;
}

void AWW3GameMode::OnProductionComplete(AWW3Entity* Building, FName UnitKey)
{
    if (!Building || !Building->IsAlive()) return;
    const float SpawnOffsetY = SimRandRange(GetWorld(), -200.f, 200.f);
    FVector ForwardDir(Building->Team == 0 ? 1.f : -1.f, 0.f, 0.f);
    if (bIsAuthoredMap)
    {
        const FVector ActorFwd = Building->GetActorForwardVector().GetSafeNormal2D();
        if (!ActorFwd.IsNearlyZero()) ForwardDir = ActorFwd;
    }
    const FVector RightDir(-ForwardDir.Y, ForwardDir.X, 0.f);
    const FVector SpawnLoc = Building->GetActorLocation() + ForwardDir * (Building->GetSelectRadius() + 280.f) + RightDir * SpawnOffsetY;
    AWW3Entity* U = SpawnEntity(Building->Team, UnitKey, false, SpawnLoc, true, static_cast<float>(ForwardDir.Rotation().Yaw));
    if (U && Building->bHasRally) U->OrderMove(Building->RallyPoint, true);
    if (U && Building->Team == 0)
    {
        PushTacticalAlert(TEXT("UNIT DEPLOYED"), U->Def.Name, U->GetActorLocation(), FLinearColor(0.32f, 0.82f, 0.98f, 1.f), 6.f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayBarkByName(U->FactionKey, TEXT("ready"), U->GetActorLocation(), static_cast<int32>(U->GetUniqueID() & 0x7FFFFFFFu), 0.90f);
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
    if (UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr)
    {
        TechSys->RecordResearchedUpgrade(TeamId, Upg.Key, Upg.Description);
        SyncTeamTechAndTownState(TeamId);
    }
    if (TeamId == 0)
    {
        PushTacticalAlert(TEXT("DOCTRINE UPGRADED"), Upg.Name, FindHQ(0) ? FindHQ(0)->GetActorLocation() : FVector::ZeroVector, FLinearColor(0.55f, 0.78f, 1.f, 1.f), 7.f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayUISFX(TEXT("capture"), 0.65f);
        }
    }
    if (OutReason) *OutReason = FString::Printf(TEXT("Researched %s (%s)"), *Upg.Name, *Upg.Description);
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

    UWorld* W = GetWorld();
    if (!W) return false;
    if (UWW3MoraleSubsystem* Mor = W->GetSubsystem<UWW3MoraleSubsystem>())
    {
        const TArray<FWW3LeaderAbilityDef> Abs = Mor->GetLeaderAbilitiesForFaction(T->Faction);
        const FWW3LeaderAbilityDef A = Abs.Num() > 0 ? Abs[0] : FWW3LeaderAbilityDef();
        Mor->TriggerLeaderBuff(TeamId, Anchor->GetActorLocation(), A.RadiusUU * 1.35f, FMath::Max(20.f, A.DurationSec), FMath::Max(0.22f, A.DamageBonus), true);
        T->LeaderAbilityCooldown = A.CooldownSec;
        if (UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>())
        {
            TechSys->AddMomentum(TeamId, 8.f);
            T->Momentum = TechSys->GetMomentum(TeamId);
            T->MomentumSurgeTimer = TechSys->GetMomentumSurgeRemaining(TeamId);
        }
        if (!bIsAuthoredMap)
        {
            SpawnImpactFX(Anchor->GetActorLocation() + FVector(0, 0, 140.f), 580.f, FLinearColor(1.f, 0.85f, 0.22f), 1.5f);
        }
        // Also reinforce with 2 rapid airborne/guard infantry squads around the commander!
        for (int32 k = 0; k < 2; ++k)
        {
            const float Dx = SimRandRange(W, -420.f, 420.f);
            const float Dy = SimRandRange(W, -420.f, 420.f);
            const FVector Drop = Anchor->GetActorLocation() + FVector(Dx, Dy, 0.f);
            SpawnEntity(TeamId, TEXT("inf"), false, Drop, true, TeamId == 0 ? 0.f : 180.f);
        }
        if (!bIsAuthoredMap)
        {
            PushTacticalAlert(TEXT("LAST STAND ACTIVATED"), FString::Printf(TEXT("%s: %s"), *F->Commander.Name, *F->Commander.LastStandName), Anchor->GetActorLocation(), FLinearColor(1.f, 0.82f, 0.24f, 1.f), 9.f);
        }
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayBarkByName(T->Faction, TEXT("hab"), Anchor->GetActorLocation(), static_cast<int32>(Anchor->GetUniqueID() & 0x7FFFFFFFu), 0.95f);
            Aud->PlayUISFX(TEXT("capture"), 0.70f);
            if (TeamId == 0) Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorVictoryMoment);
        }
        if (OutMsg)
        {
            *OutMsg = bIsAuthoredMap
                ? FString()
                : FString::Printf(TEXT("LAST STAND: %s (%s)! +22%% DMG, Fearless & Reinforcements!"), *F->Commander.LastStandName, *F->Commander.Name);
        }
        return true;
    }
    return false;
}

bool AWW3GameMode::TryUseGeneralPower(int32 TeamId, const FVector& Target, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return false;
    if (MatchMode != EWW3MatchMode::TestRange)
    {
        const float LullSec = UWW3SpecDatabase::GetOrDefault(this)->Powers.PowerOpeningLullSec;
        if (MatchTime < LullSec)
        {
            if (OutMsg) *OutMsg = FString::Printf(TEXT("General's Powers unlock in %.0fs"), LullSec - MatchTime);
            return false;
        }
    }
    if (T->GeneralPowerCooldown > 0.f) return false;
    T->GeneralPowerCooldown = 70.f;

    // Off-map staggered 12-shell artillery barrage walking across the target zone over ~2.4s (ZERO Frame-0 instant damage!)
    UWorld* W = GetWorld();
    if (W && FApp::CanEverRender())
    {
        // Grounded CoH-style red smoke flare + subtle dark-crimson ~35% opacity ring marking the barrage zone
        FVector FlareGround = Target;
        if (UWW3PathfindingSubsystem* PS = W->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
        {
            FlareGround.Z = PS->SampleTerrainHeightZ(Target, true);
        }
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->SpawnSmokePuff(FlareGround + FVector(0.f, 0.f, 22.f), 115.f, 3.4f, FLinearColor(0.58f, 0.08f, 0.06f, 0.62f));
            VfxDir->SpawnSmokePuff(FlareGround + FVector(0.f, 0.f, 65.f), 145.f, 4.0f, FLinearColor(0.50f, 0.09f, 0.07f, 0.48f));
        }
        if (PlaneMesh && GetTacticalRingMaterial())
        {
            FActorSpawnParameters RP;
            RP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            if (AStaticMeshActor* RingAct = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FlareGround + FVector(0.f, 0.f, 10.f), FRotator::ZeroRotator, RP))
            {
                if (UStaticMeshComponent* SMC = RingAct->GetStaticMeshComponent())
                {
                    SMC->SetMobility(EComponentMobility::Movable);
                    SMC->SetStaticMesh(PlaneMesh);
                    SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    SMC->SetCastShadow(false);
                    SMC->SetReceivesDecals(false);
                    if (UMaterialInstanceDynamic* RMID = UMaterialInstanceDynamic::Create(GetTacticalRingMaterial(), RingAct))
                    {
                        RMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.56f, 0.07f, 0.06f, 0.35f));
                        SMC->SetMaterial(0, RMID);
                    }
                }
                RingAct->SetActorScale3D(FVector(7.5f, 7.5f, 1.f));
                RingAct->SetLifeSpan(3.2f);
            }
        }
    }
    if (W)
    {
        if (UWW3AmbientCivilianSubsystem* CivSys = W->GetSubsystem<UWW3AmbientCivilianSubsystem>())
        {
            CivSys->NotifyCombatDanger(Target, 3400.f);
        }
        TArray<AWW3Entity*> StrikeDangerUnits;
        QueryEntitiesInRadius(Target, 1650.f, StrikeDangerUnits);
        for (AWW3Entity* EvUnit : StrikeDangerUnits)
        {
            if (EvUnit && EvUnit->IsAlive() && !EvUnit->IsBuilding())
            {
                EvUnit->NotifyIncomingStrikeDanger(Target, 1650.f);
            }
        }
    }
    const float SideSign = (TeamId == 0 ? -1.f : 1.f);
    const FVector LaunchOrigin = Target + FVector(SideSign * 7800.f, 0.f, 2600.f);
    constexpr int32 BarrageShellCount = 12;
    float StaggerAccum = 0.f;
    for (int32 i = 0; i < BarrageShellCount; ++i)
    {
        // Progressive creeping barrage walking across the target zone along attack axis + realistic artillery dispersion
        const float WalkFrac = (static_cast<float>(i) / static_cast<float>(BarrageShellCount - 1)) - 0.5f; // -0.5 .. +0.5
        const float AlongX = (-SideSign) * WalkFrac * 1850.f + SimRandRange(W, -320.f, 320.f);
        const float LatY = SimRandRange(W, -760.f, 760.f);

        FPendingSalvoShot Shot;
        Shot.DelayRemaining = StaggerAccum;
        Shot.TeamId = TeamId;
        Shot.Start = LaunchOrigin + FVector(0.f, (static_cast<float>(i) - 5.5f) * 210.f, 0.f);
        Shot.Target = Target + FVector(AlongX, LatY, 0.f);
        Shot.WeaponType = TEXT("arty"); // Authentic unpowered ArtilleryShell with incoming whistle + vapor trail!
        Shot.FlightTimeSec = SimRandRange(W, 1.75f, 2.05f);
        Shot.ApexHeightUU = 2150.f;
        Shot.bCreatesCrater = true;
        Shot.bTrackForRideCam = false;
        Shot.bUseVlsColdLaunch = false;
        Shot.bPlayVlsLaunchAudio = false;
        Shot.bHeavyLaunchAudio = false;
        Shot.SplashRadiusUU = 680.f;
        Shot.UnitDamage = 195.f;
        Shot.BuildingDamage = 195.f;
        Shot.MassWeaponClass = 3;
        Shot.CraterRadiusUU = 360.f;
        Shot.FXScaleUU = 560.f;
        Shot.ShakeIntensity = 0.62f;

        if (i == 0)
        {
            LaunchSalvoShotNow(Shot);
        }
        else
        {
            PendingSalvoShots.Add(Shot);
        }
        StaggerAccum += SimRandRange(W, 0.18f, 0.24f);
    }
    RecordSoundtrackStrike(Target);
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayBarkByName(T->Faction, TEXT("msl"), Target, -1, 0.92f);
        Aud->ReportCombatEvent(0.35f);
        Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorStrike);
    }
    if (OutMsg) *OutMsg = TEXT("GENERAL POWER: 12-shell Creeping Artillery Barrage inbound!");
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
    if (!Teams.IsValidIndex(TeamId) || !CanFireSuperweapon(TeamId)) return false;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return false;
    const FWW3SuperweaponDef& SW = F->Superweapon;
    Teams[TeamId].SuperCharge = 0.f;

    UWorld* W = GetWorld();
    if (W && FApp::CanEverRender())
    {
        FVector FlareGround = Target;
        if (UWW3PathfindingSubsystem* PS = W->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
        {
            FlareGround.Z = PS->SampleTerrainHeightZ(Target, true);
        }
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->SpawnSmokePuff(FlareGround + FVector(0.f, 0.f, 24.f), 135.f, 4.2f, FLinearColor(0.60f, 0.08f, 0.06f, 0.65f));
            VfxDir->SpawnSmokePuff(FlareGround + FVector(0.f, 0.f, 75.f), 165.f, 4.8f, FLinearColor(0.52f, 0.09f, 0.07f, 0.50f));
        }
        if (PlaneMesh && GetTacticalRingMaterial())
        {
            FActorSpawnParameters RP;
            RP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
            if (AStaticMeshActor* RingAct = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FlareGround + FVector(0.f, 0.f, 10.f), FRotator::ZeroRotator, RP))
            {
                if (UStaticMeshComponent* SMC = RingAct->GetStaticMeshComponent())
                {
                    SMC->SetMobility(EComponentMobility::Movable);
                    SMC->SetStaticMesh(PlaneMesh);
                    SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    SMC->SetCastShadow(false);
                    SMC->SetReceivesDecals(false);
                    if (UMaterialInstanceDynamic* RMID = UMaterialInstanceDynamic::Create(GetTacticalRingMaterial(), RingAct))
                    {
                        RMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.56f, 0.07f, 0.06f, 0.35f));
                        SMC->SetMaterial(0, RMID);
                    }
                }
                RingAct->SetActorScale3D(FVector(9.0f, 9.0f, 1.f));
                RingAct->SetLifeSpan(4.0f);
            }
        }
    }

    // Determine authentic faction superweapon profile:
    //   - Off-map HighSkyOrigin is ONLY for true aircraft carpet-bombing styles (uplinkStyle == "air", e.g. IL / EG).
    //   - EVERY missile superweapon (Cruise vls AND Ballistic city/rock/tel/IR Shahab/RU Iskander/CN DF-21/KP Hwasong/
    //     PK Shaheen/IN BrahMos/TR Tayfun/KR Hyunmoo/SA Ballistic) launches directly out of the team's UplinkBld silo shaft
    //     with a 1.25s dramatic pre-launch telegraph (blast doors opening, warning klaxon, strobe, steam vent) and VLS cold-launch!
    const FString UpStyle = FactionUplinkStyles.FindRef(F->Key).ToLower();
    const FString SWNameL = SW.Name.ToLower();
    const FString UpNameL = SW.BuildingName.ToLower();

    const bool bExplicitCruise = SWNameL.Contains(TEXT("cruise")) || SWNameL.Contains(TEXT("tomahawk"))
        || SWNameL.Contains(TEXT("kalibr")) || SWNameL.Contains(TEXT("scalp"))
        || SWNameL.Contains(TEXT("storm shadow")) || SWNameL.Contains(TEXT("taurus"))
        || SWNameL.Contains(TEXT("neptune")) || SWNameL.Contains(TEXT("type 12"))
        || SWNameL.Contains(TEXT("precision missile")) || SWNameL.Contains(TEXT("brahmos"))
        || UpNameL.Contains(TEXT("tomahawk")) || UpNameL.Contains(TEXT("scalp")) || UpNameL.Contains(TEXT("storm shadow"));
    const bool bExplicitBallistic = SWNameL.Contains(TEXT("ballistic")) || SWNameL.Contains(TEXT("mirv"))
        || SWNameL.Contains(TEXT("shahab")) || SWNameL.Contains(TEXT("qadr"))
        || SWNameL.Contains(TEXT("khorramshahr")) || SWNameL.Contains(TEXT("hwasong"))
        || SWNameL.Contains(TEXT("df-")) || SWNameL.Contains(TEXT("iskander"))
        || SWNameL.Contains(TEXT("thermobaric")) || SWNameL.Contains(TEXT("hypersonic"))
        || SWNameL.Contains(TEXT("shaheen")) || SWNameL.Contains(TEXT("tayfun"))
        || SWNameL.Contains(TEXT("hyunmoo")) || SWNameL.Contains(TEXT("cluster"))
        || UpStyle == TEXT("tel") || UpStyle == TEXT("city") || UpStyle == TEXT("rock");
    const bool bIsAirStrikeSW = (UpStyle == TEXT("air")) && !bExplicitCruise && !bExplicitBallistic;
    const bool bSiloMissileSW = !bIsAirStrikeSW;
    const bool bIsCruiseSW = bSiloMissileSW && (bExplicitCruise || (UpStyle == TEXT("vls") && !bExplicitBallistic));

    // Locate alive Uplink silo building for visible vertical shaft launch!
    AWW3Entity* UplinkBld = nullptr;
    for (AWW3Entity* E : Entities)
    {
        if (IsValid(E) && E->IsAlive() && E->Team == TeamId && E->IsBuilding() && E->Def.Key == TEXT("uplink"))
        {
            UplinkBld = E;
            break;
        }
    }

    const float SpreadUU = FMath::Max(650.f, SW.Spread * UUPerSimPx);
    const float ImpactRadiusUU = FMath::Max(550.f, SW.Radius * UUPerSimPx);
    const int32 LaunchCount = bIsCruiseSW
        ? FMath::Clamp(SW.SalvoCount < 6 ? 6 : SW.SalvoCount, 6, 8)
        : FMath::Clamp(SW.SalvoCount < 3 ? 3 : SW.SalvoCount, 3, 4);
    const float DamageScale = (LaunchCount > SW.SalvoCount && SW.SalvoCount > 0)
        ? FMath::Clamp(static_cast<float>(SW.SalvoCount) / static_cast<float>(LaunchCount), 0.55f, 1.0f)
        : 1.0f;
    const float PerShotDamage = SW.Damage * DamageScale;

    const FVector HighSkyOrigin = Target + FVector((TeamId == 0 ? -9600.f : 9600.f), 0.f, 4800.f);
    const FVector SiloBaseLoc = UplinkBld
        ? UplinkBld->GetActorLocation()
        : (FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : (Target + FVector((TeamId == 0 ? -7200.f : 7200.f), 0.f, 0.f)));
    const FVector SiloShaftOrigin = SiloBaseLoc + FVector(0.f, 0.f, 95.f);

    // Pre-Launch Dramatic Telegraph (1.25s): open blast doors, flash strobe, vent steam, sound launch klaxon & arm live HUD banner!
    constexpr float PreLaunchTelegraphSec = 1.25f;
    if (bSiloMissileSW)
    {
        if (UplinkBld)
        {
            UplinkBld->TriggerSiloLaunchSequence(PreLaunchTelegraphSec, LaunchCount);
        }
        LastLaunchSiloLoc = SiloBaseLoc;
        SiloLaunchBannerTimer = 9.0f;
        LastLaunchSuperweaponName = SW.Name;
        LastLaunchTeamId = TeamId;
        if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlaySuperweaponLaunchKlaxon(SiloBaseLoc, TeamId == 0);
        }
    }
    if (W)
    {
        if (UWW3AmbientCivilianSubsystem* CivSys = W->GetSubsystem<UWW3AmbientCivilianSubsystem>())
        {
            CivSys->NotifyCombatDanger(Target, 4200.f);
        }
        TArray<AWW3Entity*> SwDangerUnits;
        QueryEntitiesInRadius(Target, 2100.f, SwDangerUnits);
        for (AWW3Entity* EvUnit : SwDangerUnits)
        {
            if (EvUnit && EvUnit->IsAlive() && !EvUnit->IsBuilding())
            {
                EvUnit->NotifyIncomingStrikeDanger(Target, 2100.f);
            }
        }
    }

    float StaggerAccum = bSiloMissileSW ? PreLaunchTelegraphSec : 0.f;
    for (int32 i = 0; i < LaunchCount; ++i)
    {
        const float Dx = SimRandRange(W, -SpreadUU, SpreadUU);
        const float Dy = SimRandRange(W, -SpreadUU, SpreadUU);
        const FVector Impact = Target + FVector(Dx, Dy, 0.f);
        const bool bTrackRide = (i == 0 && bRideMissileArmed);

        FPendingSalvoShot Shot;
        Shot.DelayRemaining = StaggerAccum;
        Shot.TeamId = TeamId;
        Shot.Target = Impact;
        Shot.bCreatesCrater = true;
        Shot.bTrackForRideCam = bTrackRide;
        Shot.bBindRideCandidate = (i == 0);
        Shot.bPlayVlsLaunchAudio = true;
        Shot.SplashRadiusUU = ImpactRadiusUU;
        Shot.UnitDamage = PerShotDamage;
        Shot.BuildingDamage = PerShotDamage;
        Shot.MassWeaponClass = 3;
        Shot.CraterRadiusUU = FMath::Clamp(ImpactRadiusUU * 0.80f, 460.f, 1150.f);
        Shot.FXScaleUU = FMath::Max(ImpactRadiusUU * 1.45f, 720.f);
        Shot.ShakeIntensity = bIsCruiseSW ? 0.92f : 1.15f;

        if (bIsAirStrikeSW)
        {
            // True aircraft carpet-bombing / off-map air strike (uplinkStyle == "air" for IL / EG)
            Shot.Start = HighSkyOrigin + FVector(0.f, (static_cast<float>(i) - 0.5f * static_cast<float>(LaunchCount - 1)) * 460.f, 0.f);
            Shot.WeaponType = TEXT("ballistic");
            Shot.bUseVlsColdLaunch = false;
            Shot.bHeavyLaunchAudio = true;
            Shot.ApexHeightUU = 5000.f;
            Shot.FlightTimeSec = bTrackRide ? 4.2f : SimRandRange(W, 2.65f, 3.15f);
            StaggerAccum += SimRandRange(W, 0.45f, 0.65f);
        }
        else if (bIsCruiseSW)
        {
            // VLS cell grid offset inside the open Uplink silo pit
            const float CellX = ((i % 4) - 1.5f) * 85.f;
            const float CellY = ((i / 4) - 0.5f) * 95.f;
            Shot.Start = SiloShaftOrigin + FVector(CellX, CellY, 0.f);
            Shot.WeaponType = TEXT("tomahawk");
            Shot.bUseVlsColdLaunch = true;
            Shot.bHeavyLaunchAudio = false;
            Shot.ApexHeightUU = 1050.f;
            Shot.FlightTimeSec = bTrackRide ? 5.2f : SimRandRange(W, 3.5f, 4.3f);
            StaggerAccum += SimRandRange(W, 0.55f, 0.75f);
        }
        else
        {
            // Colossal silo-launched Ballistic Missile (city/rock/tel/Shahab/Iskander/DF-21/Hwasong/Shaheen/Tayfun/Hyunmoo/SA)
            const float ShaftOffX = ((i % 2) == 0 ? -38.f : 38.f);
            const float ShaftOffY = ((i / 2) == 0 ? -34.f : 34.f);
            Shot.Start = SiloShaftOrigin + FVector(ShaftOffX, ShaftOffY, 0.f);
            Shot.WeaponType = TEXT("ballistic");
            Shot.bUseVlsColdLaunch = true;
            Shot.bHeavyLaunchAudio = true;
            Shot.ApexHeightUU = 5400.f;
            Shot.FlightTimeSec = bTrackRide ? 4.8f : SimRandRange(W, 3.3f, 4.1f);
            StaggerAccum += SimRandRange(W, 0.55f, 0.75f);
        }

        if (!bSiloMissileSW && i == 0)
        {
            LaunchSalvoShotNow(Shot);
        }
        else
        {
            PendingSalvoShots.Add(Shot);
        }
    }

    RecordSoundtrackStrike(Target);
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayBarkByName(F->Key, TEXT("msl"), Target, -1, 1.0f);
        Aud->PlayUISFX(TEXT("alert"), 0.85f);
        Aud->ReportCombatEvent(0.50f);
        Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorStrike);
    }
    PushTacticalAlert(TEXT("SUPERWEAPON LAUNCHED"), SW.Name, bSiloMissileSW ? SiloBaseLoc : Target, FLinearColor(1.f, 0.25f, 0.14f, 1.f), 10.f);
    return true;
}

void AWW3GameMode::LaunchSalvoShotNow(const FPendingSalvoShot& Shot)
{
    UWorld* W = GetWorld();
    if (!W) return;

    if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
    {
        if (Shot.bUseVlsColdLaunch)
        {
            Aud->PlaySiloIgnitionRoar(Shot.Start);
        }
        else if (Shot.bPlayVlsLaunchAudio)
        {
            Aud->PlayMissileVLSLaunch(Shot.Start, Shot.bHeavyLaunchAudio);
        }
    }

    TWeakObjectPtr<AWW3GameMode> WeakGM(this);
    const int32 TeamId = Shot.TeamId;
    const FName WeaponType = Shot.WeaponType;
    const float SplashRadiusUU = Shot.SplashRadiusUU;
    const float UnitDamage = Shot.UnitDamage;
    const float BuildingDamage = Shot.BuildingDamage;
    const uint8 MassWeaponClass = Shot.MassWeaponClass;
    const float CraterRadiusUU = Shot.CraterRadiusUU;
    const float FXScaleUU = Shot.FXScaleUU;
    const float ShakeIntensity = Shot.ShakeIntensity;

    AWW3ProjectileActor* Proj = SpawnOffMapBallisticStrike(
        Shot.Start,
        Shot.Target,
        WeaponType,
        Shot.FlightTimeSec,
        Shot.ApexHeightUU,
        Shot.bCreatesCrater,
        Shot.bTrackForRideCam,
        [WeakGM, TeamId, WeaponType, SplashRadiusUU, UnitDamage, BuildingDamage, MassWeaponClass, CraterRadiusUU, FXScaleUU, ShakeIntensity](
            AWW3ProjectileActor*, const FVector& HitPos, const FVector& HitDir, bool)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                LocalGM->ApplyDeferredBallisticExplosion(
                    TeamId, nullptr, HitPos, HitDir,
                    SplashRadiusUU, UnitDamage, BuildingDamage, WeaponType, MassWeaponClass,
                    CraterRadiusUU, FXScaleUU, ShakeIntensity);
            }
        },
        nullptr,
        Shot.bUseVlsColdLaunch);

    // Always bind Shot 0 as ActiveRideMissile candidate so [RIDE MISSILE] works immediately even if clicked after launch!
    if (Proj && (Shot.bTrackForRideCam || Shot.bBindRideCandidate))
    {
        ActiveRideMissile = Proj;
    }
}

void AWW3GameMode::TickPendingSalvos(float Dt)
{
    if (PendingSalvoShots.IsEmpty())
    {
        return;
    }
    TArray<FPendingSalvoShot> ReadyToFire;
    for (int32 i = PendingSalvoShots.Num() - 1; i >= 0; --i)
    {
        PendingSalvoShots[i].DelayRemaining -= Dt;
        if (PendingSalvoShots[i].DelayRemaining <= 0.f)
        {
            ReadyToFire.Add(PendingSalvoShots[i]);
            PendingSalvoShots.RemoveAtSwap(i);
        }
    }
    for (const FPendingSalvoShot& Shot : ReadyToFire)
    {
        LaunchSalvoShotNow(Shot);
    }
}

void AWW3GameMode::BindProjectileAudioCallbacks(AWW3ProjectileActor* Proj, EWW3OrdnanceKind Kind, bool bBindFallbackMassiveAudio)
{
    if (!Proj) return;
    TWeakObjectPtr<AWW3GameMode> WeakGM(this);

    if (Proj->IsPoweredOrdnance()
        || Kind == EWW3OrdnanceKind::RocketUnguided
        || Kind == EWW3OrdnanceKind::ATGMTopAttack
        || Kind == EWW3OrdnanceKind::SAMGuided
        || Kind == EWW3OrdnanceKind::CruiseMissile
        || Kind == EWW3OrdnanceKind::BallisticStrike)
    {
        const bool bHeavyMissile = (Kind == EWW3OrdnanceKind::CruiseMissile || Kind == EWW3OrdnanceKind::BallisticStrike);
        Proj->OnPoweredLaunchAudio = [WeakGM, bHeavyMissile](AWW3ProjectileActor* P)
        {
            if (!IsValid(P)) return;
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AudioSubsystem* Aud = LW->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        if (UAudioComponent* LoopComp = Aud->SpawnMissileFlightLoop(P->ShellMesh, bHeavyMissile))
                        {
                            P->SetFlightLoopAudio(LoopComp);
                        }
                    }
                }
            }
        };
    }

    if (Kind == EWW3OrdnanceKind::ArtilleryShell
        || Kind == EWW3OrdnanceKind::MortarShell
        || Kind == EWW3OrdnanceKind::CruiseMissile
        || Kind == EWW3OrdnanceKind::BallisticStrike)
    {
        Proj->OnIncomingWhistleAudio = [WeakGM](const FVector& TargetLoc, float PitchScale)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AudioSubsystem* Aud = LW->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->PlayIncomingWhistle(TargetLoc, PitchScale);
                    }
                }
            }
        };
    }

    if (bBindFallbackMassiveAudio && (Kind == EWW3OrdnanceKind::BallisticStrike || Kind == EWW3OrdnanceKind::CruiseMissile))
    {
        Proj->OnMassiveImpactAudio = [WeakGM](const FVector& ImpactLoc, bool)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3AudioSubsystem* Aud = LW->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->PlayMassiveExplosionSound(ImpactLoc);
                    }
                }
            }
        };
    }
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

UMaterialInterface* AWW3GameMode::GetWaterMaterial()
{
    if (!WaterMaterial)
    {
        WaterMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_Water.M_WW3_CoH3_Water"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return WaterMaterial ? WaterMaterial.Get() : BaseMaterial.Get();
}

UMaterialInterface* AWW3GameMode::GetTireTracksMaterial()
{
    if (!TireTracksMaterial)
    {
        TireTracksMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_TireTracks.M_WW3_CoH3_TireTracks"), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    return TireTracksMaterial.Get();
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
    UWorld* W = GetWorld();
    if (!W) return;
    if (UWW3AmbientCivilianSubsystem* CivSys = W->GetSubsystem<UWW3AmbientCivilianSubsystem>())
    {
        CivSys->NotifyCombatDanger(Loc, FMath::Clamp(SizeUU * 10.f, 1800.f, 4200.f));
    }
    if (!FApp::CanEverRender()) return;
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        const bool bHeavyArtillery = (SizeUU >= 240.f);
        const float Scale = FMath::Clamp(SizeUU / (bHeavyArtillery ? 280.f : 140.f), 0.45f, 2.4f);
        VfxDir->PlayExplosionScaled(Scale, Loc, EWW3VfxSurface::Sand);
        return;
    }
    if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        const bool bHeavyArtillery = (SizeUU >= 240.f);
        const float Scale = FMath::Clamp(SizeUU / (bHeavyArtillery ? 280.f : 140.f), 0.45f, 2.4f);
        VfxSys->SpawnExplosion(Loc, Scale, bHeavyArtillery);
    }
    // CoH3 layered volumetric billowing smoke & licking fire cloud billboards (Screenshots 4 & 6!)
    if (!PlaneMesh || ActiveFXCount >= 85) return;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = W->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), bIsAuthoredMap ? nullptr : GetTacticalRingMaterial(), Color, FMath::Max(SizeUU, 130.f), FMath::Max(Life, 1.35f), false, false, this);
    }
}

void AWW3GameMode::SpawnSmokePuff(const FVector& Loc, float SizeUU, float Life)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->SpawnSmokePuff(Loc, FMath::Max(SizeUU, 100.f), FMath::Max(Life, 1.2f), FLinearColor(0.45f, 0.42f, 0.37f, 0.78f));
        return;
    }
    if (!PlaneMesh || ActiveFXCount >= 95) return;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = W->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), nullptr, FLinearColor(0.45f, 0.42f, 0.37f, 0.74f), FMath::Max(SizeUU, 120.f), FMath::Max(Life, 1.85f), true, false, this);
    }
}

void AWW3GameMode::SpawnContrailPuff(const FVector& Loc, float SizeUU, float Life)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->SpawnSmokePuff(Loc, FMath::Clamp(SizeUU, 36.f, 95.f), FMath::Clamp(Life, 0.90f, 1.6f), FLinearColor(0.94f, 0.95f, 0.97f, 0.58f));
        return;
    }
    // Cap active contrail + FX billboard clouds cleanly so FPS stays 60+ during heavy missile salvos!
    if (!PlaneMesh || ActiveFXCount >= 115) return;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = W->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
    {
        // Crisp sunlit thick white missile contrail smoke ribbon cloud
        FX->Init(SphereMesh, PlaneMesh, GetFXMaterial(), nullptr, FLinearColor(0.95f, 0.96f, 0.99f, 0.88f), FMath::Clamp(SizeUU, 85.f, 200.f), FMath::Clamp(Life, 0.90f, 1.85f), true, false, this, EWW3FXStyle::ContrailPuff);
    }
}

FLinearColor AWW3GameMode::GetBiomeDustTint() const
{
    const FWW3MapDef* CurMap = GetCurrentMap();
    const FString MapIdL = CurMap ? CurMap->Id.ToString().ToLower() : FString();
    const FString ThemeL = CurMap ? CurMap->Theme.ToString().ToLower() : FString();
    const FString BiomeStr = (!ActiveOsmMapData.Biome.IsEmpty() ? ActiveOsmMapData.Biome : ActiveTheaterProfile.BiomeKey.ToString()).ToLower();

    const bool bIsSnow =
        SelectedSeasonIndex == 3
        || ThemeL == TEXT("snow") || ThemeL == TEXT("arctic")
        || BiomeStr.Contains(TEXT("snow")) || BiomeStr.Contains(TEXT("arctic")) || BiomeStr.Contains(TEXT("alpine")) || BiomeStr.Contains(TEXT("taiga"))
        || MapIdL == TEXT("korean_dmz") || MapIdL == TEXT("arctic_convoy") || MapIdL == TEXT("kashmir_lac") || MapIdL == TEXT("kashmir_siachen") || MapIdL == TEXT("salang_pass")
        || MapIdL == TEXT("murmansk") || MapIdL == TEXT("lofoten") || MapIdL == TEXT("siberian_taiga")
        || MapIdL == TEXT("finland_karelia") || MapIdL == TEXT("moscow_river");
    if (bIsSnow)
    {
        return FLinearColor(0.93f, 0.96f, 1.00f, 0.44f); // Crisp snow-white powder plume
    }

    const bool bIsDesert =
        ThemeL == TEXT("desert") || ThemeL == TEXT("arid")
        || BiomeStr.Contains(TEXT("desert")) || BiomeStr.Contains(TEXT("arid")) || BiomeStr.Contains(TEXT("urban_levant"))
        || MapIdL == TEXT("strait") || MapIdL == TEXT("gaza") || MapIdL == TEXT("bab_el_mandeb_strait") || MapIdL == TEXT("red_sea_convoy") || MapIdL == TEXT("suez_canal") || MapIdL == TEXT("sinai_mesa") || MapIdL == TEXT("sinai_suez_south") || MapIdL == TEXT("yemen_aden_port")
        || MapIdL == TEXT("cairo_nile") || MapIdL == TEXT("dubai_marina") || MapIdL == TEXT("golan_heights")
        || MapIdL.Contains(TEXT("hormuz")) || MapIdL == TEXT("empty_quarter") || MapIdL == TEXT("siwa_oasis");
    if (bIsDesert)
    {
        return FLinearColor(0.86f, 0.72f, 0.46f, 0.42f); // Warm golden desert sand roostertail
    }

    const bool bIsUrban =
        ThemeL == TEXT("urban") || ThemeL == TEXT("city")
        || BiomeStr.Contains(TEXT("urban")) || MapIdL == TEXT("downtown_metro") || MapIdL == TEXT("dnipro")
        || MapIdL == TEXT("manhattan_bridges") || MapIdL == TEXT("seoul_han_river")
        || MapIdL == TEXT("london_thames") || MapIdL == TEXT("donbas_industrial") || MapIdL == TEXT("paris_seine")
        || MapIdL == TEXT("rome_tiber") || MapIdL == TEXT("berlin_spree") || MapIdL == TEXT("washington_potomac")
        || MapIdL == TEXT("new_york_harbor") || MapIdL == TEXT("barcelona_port")
        || MapIdL == TEXT("beijing_ring") || MapIdL == TEXT("kuala_lumpur_twin") || MapIdL == TEXT("toronto_lakefront") || MapIdL == TEXT("delhi_yamuna");
    if (bIsUrban)
    {
        return FLinearColor(0.62f, 0.61f, 0.58f, 0.36f); // Concrete/asphalt urban dust
    }

    return FLinearColor(0.58f, 0.50f, 0.38f, 0.38f); // Temperate earthy dust
}

void AWW3GameMode::SpawnTankCookOffFX(const FVector& Loc, float VisualRadiusUU)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;
    const float CookScale = FMath::Clamp(VisualRadiusUU / 165.f, 0.85f, 1.75f);
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->PlayExplosion(EWW3VfxExplosionSize::Large, Loc, EWW3VfxSurface::Metal);
        VfxDir->SpawnWreckFire(Loc, 75.f, CookScale);
    }
    else
    {
        AWW3FXActor::SpawnAmmoRackCookOff(W, Loc, CookScale);
        AWW3FXActor::SpawnAmmoRackCookOff(W, Loc + FVector(FMath::FRandRange(-28.f, 28.f), FMath::FRandRange(-28.f, 28.f), 55.f), CookScale * 0.82f);
    }
    if (AWW3PlayerController* PC = Cast<AWW3PlayerController>(W->GetFirstPlayerController()))
    {
        PC->TriggerTacticalCameraShake(Loc, 0.85f);
    }
}

void AWW3GameMode::SpawnMachShockwaveFX(const FVector& Loc, EWW3OrdnanceKind Kind)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;
    const bool bBallistic = (Kind == EWW3OrdnanceKind::BallisticStrike);
    const float RingRadius = bBallistic ? 1050.f : 760.f;

    // Expanding translucent supersonic Mach condensation shockwave dome/ring on ALL maps (including L_DesertStorm!)
    AWW3FXActor::SpawnMachShockwave(W, Loc + FVector(0.f, 0.f, 28.f), RingRadius);

    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->PlayExplosion(bBallistic ? EWW3VfxExplosionSize::Massive : EWW3VfxExplosionSize::Large, Loc, EWW3VfxSurface::Sand);
    }
    else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        VfxSys->SpawnExplosion(Loc, bBallistic ? 2.4f : 1.85f, true);
    }

    // Subtle distance-attenuated damped camera micro-shake on nearby Heavy/Massive impacts (never nauseating!)
    TriggerCameraShake(Loc, bBallistic ? 0.90f : 0.65f);
}

void AWW3GameMode::SpawnPoppedTurretDebris(UStaticMesh* TurretStaticMesh, const FVector& WorldLoc, const FRotator& WorldRot, const FVector& WorldScale)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    UStaticMesh* MeshToLaunch = TurretStaticMesh ? TurretStaticMesh : CubeMesh.Get();
    if (!MeshToLaunch) return;

    if (AWW3DebrisActor* PoppedTurret = W->SpawnActor<AWW3DebrisActor>(AWW3DebrisActor::StaticClass(), WorldLoc + FVector(0.f, 0.f, 34.f), WorldRot, P))
    {
        const float Ang = FMath::FRandRange(0.f, 2.f * PI);
        const float HorizSpd = FMath::FRandRange(160.f, 360.f);
        // High-energy vertical ammo-rack turret pop-off ballistic spin!
        const FVector LaunchVel(FMath::Cos(Ang) * HorizSpd, FMath::Sin(Ang) * HorizSpd, FMath::FRandRange(880.f, 1380.f));
        const FVector TumblingSpin(FMath::FRandRange(-420.f, 420.f), FMath::FRandRange(-360.f, 360.f), FMath::FRandRange(-520.f, 520.f));
        PoppedTurret->InitDebris(MeshToLaunch, GetWreckMaterial(), WorldScale, LaunchVel, TumblingSpin, 1450.f, 16.f, false);
    }
}

void AWW3GameMode::SpawnDustPuff(const FVector& Loc, float SizeUU, float Life)
{
    UWorld* W = GetWorld();
    if (!W) return;
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->SpawnDustPuff(Loc, SizeUU, Life, GetBiomeDustTint());
        return;
    }
    if (AWW3FXActor::SpawnDustPuff(W, Loc, GetBiomeDustTint(), FMath::Clamp(SizeUU / 88.f, 0.45f, 1.9f), Life))
    {
        return;
    }
    if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        VfxSys->SpawnVehicleDust(Loc, FMath::Clamp(SizeUU / 140.f, 0.35f, 1.8f));
    }
}

void AWW3GameMode::SpawnScorchMark(const FVector& Loc, float SizeUU)
{
    UWorld* W = GetWorld();
    if (!W) return;
    if (bIsAuthoredMap)
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->StampCraterDecal(Loc, FMath::Clamp(SizeUU * 0.30f, 55.f, 185.f), true);
            return;
        }
    }
    UMaterialInterface* Mat = GetScorchMaterial();
    if (!Mat) return;
    if (ScorchActors.Num() >= 48)
    {
        if (IsValid(ScorchActors[0])) ScorchActors[0]->Destroy();
        ScorchActors.RemoveAt(0);
    }
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    FVector HitPos(Loc.X, Loc.Y, Loc.Z);
    FVector HitNorm = FVector::UpVector;
    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
    {
        constexpr float StepUU = 85.f;
        const float ZC = PathSys->SampleTerrainHeightZ(Loc, true);
        const float DzDx = (PathSys->SampleTerrainHeightZ(Loc + FVector(StepUU, 0.f, 0.f), true) - PathSys->SampleTerrainHeightZ(Loc - FVector(StepUU, 0.f, 0.f), true)) / (2.f * StepUU);
        const float DzDy = (PathSys->SampleTerrainHeightZ(Loc + FVector(0.f, StepUU, 0.f), true) - PathSys->SampleTerrainHeightZ(Loc - FVector(0.f, StepUU, 0.f), true)) / (2.f * StepUU);
        HitPos.Z = ZC;
        HitNorm = FVector(-DzDx, -DzDy, 1.f).GetSafeNormal();
    }
    else
    {
        FHitResult ScorchHit;
        if (W->LineTraceSingleByObjectType(ScorchHit, FVector(Loc.X, Loc.Y, 5000.f), FVector(Loc.X, Loc.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(WW3Scorch), false)))
        {
            HitPos = ScorchHit.ImpactPoint;
            HitNorm = ScorchHit.ImpactNormal.GetSafeNormal();
        }
    }

    const float RandYaw = FMath::FRandRange(0.f, 360.f);
    const UMaterial* BaseM = Mat->GetMaterial();
    const bool bIsDeferredDecalMat = (BaseM && BaseM->MaterialDomain == MD_DeferredDecal);

    // Project downward as a true terrain-conforming ADecalActor/UDecalComponent when a DeferredDecal material is used
    if (bIsDeferredDecalMat)
    {
        if (ADecalActor* DecalAct = W->SpawnActor<ADecalActor>(ADecalActor::StaticClass(), HitPos, FRotator(-90.f, RandYaw, 0.f), P))
        {
            if (UDecalComponent* DC = DecalAct->GetDecal())
            {
                const float HalfRad = FMath::Clamp(SizeUU * 0.5f, 110.f, 600.f);
                DC->DecalSize = FVector(140.f, HalfRad, HalfRad);
                DC->SetDecalMaterial(Mat);
                DC->SetFadeScreenSize(0.002f);
            }
            ScorchActors.Add(DecalAct);
        }
        return;
    }

    // Fallback for MD_Surface scorch material: align tightly to terrain ImpactNormal so scorches hug slopes without hovering!
    if (!PlaneMesh) return;
    const FQuat AlignQ = FQuat::FindBetweenNormals(FVector::UpVector, HitNorm) * FQuat(FVector::UpVector, FMath::DegreesToRadians(RandYaw));
    if (AStaticMeshActor* Act = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), HitPos + HitNorm * 2.2f, AlignQ.Rotator(), P))
    {
        UStaticMeshComponent* SMC = Act->GetStaticMeshComponent();
        SMC->SetMobility(EComponentMobility::Movable);
        SMC->SetStaticMesh(PlaneMesh);
        SMC->SetMaterial(0, Mat);
        SMC->SetCastShadow(false);
        SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        const float Sc = FMath::Clamp(SizeUU / 100.f, 2.2f, 10.5f);
        Act->SetActorScale3D(FVector(Sc, Sc, 1.f));
        ScorchActors.Add(Act);
    }
}

void AWW3GameMode::SpawnImpactCrater(const FVector& WorldPos, float RadiusUU)
{
    UWorld* W = GetWorld();
    UMaterialInterface* Mat = GetScorchMaterial();
    if (!W || !Mat || !FApp::CanEverRender()) return;

    // Same-frame proximity dedup so dual impact+explosion callbacks never double-stamp the same detonation
    static uint64 GLastCraterFrame = MAX_uint64;
    static FVector GLastCraterPos = FVector::ZeroVector;
    if (GFrameCounter == GLastCraterFrame && FVector::DistSquared2D(GLastCraterPos, WorldPos) < 1600.f)
    {
        return;
    }

    FVector HitPos(WorldPos.X, WorldPos.Y, WorldPos.Z);
    FVector HitNorm = FVector::UpVector;
    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
    {
        constexpr float StepUU = 85.f;
        const float ZC = PathSys->SampleTerrainHeightZ(WorldPos, true);
        const float DzDx = (PathSys->SampleTerrainHeightZ(WorldPos + FVector(StepUU, 0.f, 0.f), true) - PathSys->SampleTerrainHeightZ(WorldPos - FVector(StepUU, 0.f, 0.f), true)) / (2.f * StepUU);
        const float DzDy = (PathSys->SampleTerrainHeightZ(WorldPos + FVector(0.f, StepUU, 0.f), true) - PathSys->SampleTerrainHeightZ(WorldPos - FVector(0.f, StepUU, 0.f), true)) / (2.f * StepUU);
        HitPos.Z = ZC;
        HitNorm = FVector(-DzDx, -DzDy, 1.f).GetSafeNormal();
    }
    else
    {
        FHitResult CraterHit;
        if (W->LineTraceSingleByObjectType(CraterHit, FVector(WorldPos.X, WorldPos.Y, 5000.f), FVector(WorldPos.X, WorldPos.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(WW3ImpactCrater), false)))
        {
            HitPos = CraterHit.ImpactPoint;
            HitNorm = CraterHit.ImpactNormal.GetSafeNormal();
        }
    }

    // Never stamp persistent earth craters deep under water channel
    if (ActiveTheaterProfile.bHasSeaChannel && (GetCurrentMap() ? GetCurrentMap()->bHasWater : true) && HitPos.Z < -35.f)
    {
        return;
    }

    GLastCraterFrame = GFrameCounter;
    GLastCraterPos = HitPos;

    // On authored maps, route impact craters through WW3VfxDirector's crisp M_Decal_Crater pool (never legacy oversized pitch-black scorch smears!)
    if (bIsAuthoredMap)
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->StampCraterDecal(HitPos, FMath::Clamp(RadiusUU * 0.55f, 65.f, 650.f), false);
            return;
        }
    }

    if (!IsValid(ImpactCraterHost))
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        ImpactCraterHost = W->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, P);
        if (!IsValid(ImpactCraterHost)) return;
        USceneComponent* CraterRoot = NewObject<USceneComponent>(ImpactCraterHost, TEXT("WW3_ImpactCraterRoot"));
        CraterRoot->SetMobility(EComponentMobility::Movable);
        ImpactCraterHost->SetRootComponent(CraterRoot);
        CraterRoot->RegisterComponent();
        ImpactCraterHISM = nullptr;
        ImpactCraterDecals.Reset();
        ImpactCraterWriteIdx = 0;
        ImpactCraterCount = 0;
    }

    const float RandYaw = FMath::FRandRange(0.f, 360.f);
    const float ClampedRad = FMath::Clamp(RadiusUU, 110.f, 520.f);
    const UMaterial* BaseM = Mat->GetMaterial();
    const bool bIsDeferredDecalMat = (BaseM && BaseM->MaterialDomain == MD_DeferredDecal);

    if (bIsDeferredDecalMat)
    {
        // Zero-GC capped 64-slot UDecalComponent ring buffer attached to a single host actor
        UDecalComponent* DC = nullptr;
        if (ImpactCraterDecals.Num() < MaxImpactCraters)
        {
            DC = NewObject<UDecalComponent>(ImpactCraterHost, FName(*FString::Printf(TEXT("WW3_CraterDecal_%d"), ImpactCraterDecals.Num())));
            DC->SetupAttachment(ImpactCraterHost->GetRootComponent());
            DC->SetMobility(EComponentMobility::Movable);
            DC->SetDecalMaterial(Mat);
            DC->SetFadeScreenSize(0.0018f);
            DC->RegisterComponent();
            ImpactCraterDecals.Add(DC);
        }
        else
        {
            DC = ImpactCraterDecals[ImpactCraterWriteIdx].Get();
        }
        if (DC)
        {
            DC->SetWorldLocationAndRotation(FVector(HitPos.X, HitPos.Y, HitPos.Z + 6.f), FRotator(-90.f, RandYaw, 0.f));
            DC->DecalSize = FVector(140.f, ClampedRad, ClampedRad);
            DC->MarkRenderStateDirty();
        }
        ImpactCraterWriteIdx = (ImpactCraterWriteIdx + 1) % MaxImpactCraters;
        ImpactCraterCount = FMath::Min(MaxImpactCraters, ImpactCraterCount + 1);
        return;
    }

    // Zero-GC capped 64-slot HISM ring buffer (1 draw call total for all persistent craters!)
    if (!PlaneMesh) return;
    if (!IsValid(ImpactCraterHISM))
    {
        ImpactCraterHISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(ImpactCraterHost, TEXT("WW3_ImpactCraterHISM"));
        ImpactCraterHISM->SetupAttachment(ImpactCraterHost->GetRootComponent());
        ImpactCraterHISM->SetMobility(EComponentMobility::Movable);
        ImpactCraterHISM->SetStaticMesh(PlaneMesh);
        ImpactCraterHISM->SetMaterial(0, Mat);
        ImpactCraterHISM->SetCastShadow(false);
        ImpactCraterHISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ImpactCraterHISM->SetGenerateOverlapEvents(false);
        ImpactCraterHISM->bAffectDistanceFieldLighting = false;
        ImpactCraterHISM->RegisterComponent();
    }

    const FQuat AlignQ = FQuat::FindBetweenNormals(FVector::UpVector, HitNorm) * FQuat(FVector::UpVector, FMath::DegreesToRadians(RandYaw));
    const float PlaneScale = FMath::Clamp((ClampedRad * 2.15f) / 100.f, 2.2f, 11.2f);
    const float AspectX = FMath::FRandRange(0.90f, 1.12f);
    const float AspectY = FMath::FRandRange(0.90f, 1.12f);
    const FVector CraterLoc = FVector(HitPos.X, HitPos.Y, HitPos.Z + 6.f) + FVector(HitNorm.X * 1.5f, HitNorm.Y * 1.5f, 0.f);
    const FTransform Xform(AlignQ, CraterLoc, FVector(PlaneScale * AspectX, PlaneScale * AspectY, 1.f));

    if (ImpactCraterHISM->GetInstanceCount() < MaxImpactCraters)
    {
        ImpactCraterHISM->AddInstance(Xform, true);
    }
    else
    {
        ImpactCraterHISM->UpdateInstanceTransform(ImpactCraterWriteIdx, Xform, true, true, true);
    }
    ImpactCraterWriteIdx = (ImpactCraterWriteIdx + 1) % MaxImpactCraters;
    ImpactCraterCount = FMath::Min(MaxImpactCraters, ImpactCraterCount + 1);
}

void AWW3GameMode::SpawnTrackMark(const FVector& WorldLoc, float YawDeg, float WidthUU)
{
    UWorld* W = GetWorld();
    if (!W || !PlaneMesh) return;

    constexpr int32 MaxTrackMarks = 90;

    FVector HitPos(WorldLoc.X, WorldLoc.Y, WorldLoc.Z);
    FVector HitNorm = FVector::UpVector;
    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
    {
        constexpr float StepUU = 85.f;
        const float ZC = PathSys->SampleTerrainHeightZ(WorldLoc, true);
        const float DzDx = (PathSys->SampleTerrainHeightZ(WorldLoc + FVector(StepUU, 0.f, 0.f), true) - PathSys->SampleTerrainHeightZ(WorldLoc - FVector(StepUU, 0.f, 0.f), true)) / (2.f * StepUU);
        const float DzDy = (PathSys->SampleTerrainHeightZ(WorldLoc + FVector(0.f, StepUU, 0.f), true) - PathSys->SampleTerrainHeightZ(WorldLoc - FVector(0.f, StepUU, 0.f), true)) / (2.f * StepUU);
        HitPos.Z = ZC;
        HitNorm = FVector(-DzDx, -DzDy, 1.f).GetSafeNormal();
    }
    else
    {
        FHitResult Hit;
        const FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3TrackMark), true);
        const FCollisionObjectQueryParams ObjQ(ECC_WorldStatic);
        if (W->LineTraceSingleByObjectType(Hit, FVector(WorldLoc.X, WorldLoc.Y, WorldLoc.Z + 500.f), FVector(WorldLoc.X, WorldLoc.Y, WorldLoc.Z - 1500.f), ObjQ, Q) ||
            W->LineTraceSingleByObjectType(Hit, FVector(WorldLoc.X, WorldLoc.Y, 5000.f), FVector(WorldLoc.X, WorldLoc.Y, -2000.f), ObjQ, Q))
        {
            HitPos = Hit.ImpactPoint;
            HitNorm = Hit.ImpactNormal.GetSafeNormal();
        }
    }

    if (const FWW3MapDef* CM = GetCurrentMap(); CM && CM->bHasWater && HitPos.Z < -45.f)
    {
        return;
    }

    const float ClampedWidth = FMath::Clamp(WidthUU, 45.f, 480.f);
    // Prefer pooled M_Decal_TireRuts battle-scar ring buffer (dedicated 128-slot track pool, zero SpawnActor churn!)
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        if (VfxDir->StampTrackRut(HitPos, YawDeg, ClampedWidth, 210.f))
        {
            return;
        }
    }

    UMaterialInterface* TrackMat = GetTireTracksMaterial();
    UMaterialInterface* FallbackScorch = (!TrackMat) ? GetScorchMaterial() : nullptr;
    if (!TrackMat && !FallbackScorch)
    {
        FallbackScorch = GetFXMaterial();
    }

    const FQuat AlignQ = FQuat::FindBetweenNormals(FVector::UpVector, HitNorm) * FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
    const FVector SpawnPos = HitPos + HitNorm * 1.8f;

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AStaticMeshActor* Act = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), SpawnPos, AlignQ.Rotator(), P);
    if (!Act) return;

    if (UStaticMeshComponent* SMC = Act->GetStaticMeshComponent())
    {
        SMC->SetMobility(EComponentMobility::Movable);
        SMC->SetStaticMesh(PlaneMesh);
        SMC->SetCastShadow(false);
        SMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if (TrackMat)
        {
            SMC->SetMaterial(0, TrackMat);
        }
        else if (FallbackScorch)
        {
            if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(FallbackScorch, Act))
            {
                MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.07f, 0.055f, 0.42f));
                MID->SetScalarParameterValue(TEXT("EmissiveBoost"), 0.0f);
                SMC->SetMaterial(0, MID);
            }
            else
            {
                SMC->SetMaterial(0, FallbackScorch);
            }
        }
    }

    Act->SetActorScale3D(FVector(ClampedWidth * 0.011f, ClampedWidth * 0.0085f, 1.f));

    // Capped ring buffer (max 90 actors) — zero unbounded memory/draw-call growth
    if (TrackMarkActors.Num() < MaxTrackMarks)
    {
        TrackMarkActors.Add(Act);
    }
    else
    {
        if (AActor* Old = TrackMarkActors[TrackMarkWriteIdx].Get(); IsValid(Old))
        {
            Old->Destroy();
        }
        TrackMarkActors[TrackMarkWriteIdx] = Act;
        TrackMarkWriteIdx = (TrackMarkWriteIdx + 1) % MaxTrackMarks;
    }
}

void AWW3GameMode::SpawnMuzzleBlast(const FVector& MuzzleLoc, const FVector& Dir, float ScaleUU, bool bHeavyCannon)
{
    UWorld* W = GetWorld();
    if (!W) return;

    const FVector NormDir = Dir.IsNearlyZero() ? FVector::ForwardVector : Dir.GetSafeNormal();
    const bool bNormalizedInfantrySpark = (!bHeavyCannon && ScaleUU > 0.f && ScaleUU <= 2.5f);
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        const EWW3VfxWeaponClass WepClass = bHeavyCannon
            ? EWW3VfxWeaponClass::TankCannon
            : (bNormalizedInfantrySpark ? EWW3VfxWeaponClass::SmallArms : EWW3VfxWeaponClass::Autocannon);
        VfxDir->PlayMuzzle(MuzzleLoc + NormDir * (bHeavyCannon ? 18.f : 8.f), NormDir, WepClass);
        return;
    }
    if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        const float NiagaraScale = bHeavyCannon
            ? FMath::Clamp(ScaleUU / 90.f, 0.85f, 1.9f)
            : (bNormalizedInfantrySpark ? FMath::Clamp(ScaleUU, 0.25f, 1.25f) : FMath::Clamp(ScaleUU / 55.f, 0.45f, 1.1f));
        VfxSys->SpawnMuzzleFlash(MuzzleLoc + NormDir * (bHeavyCannon ? 18.f : 8.f), NormDir, NiagaraScale);
        if (bHeavyCannon)
        {
            const FVector DustLoc = MuzzleLoc - FVector(0.f, 0.f, 70.f) + NormDir * 60.f;
            VfxSys->SpawnVehicleDust(DustLoc, FMath::Clamp(ScaleUU / 110.f, 0.70f, 1.5f));
        }
        return;
    }

    if (!SphereMesh || ActiveFXCount >= 110) return;

    const FVector PlumeAxis = (NormDir * 0.72f + FVector::UpVector * 0.69f).GetSafeNormal();
    const FRotator BlastRot = FQuat::FindBetweenNormals(FVector::UpVector, PlumeAxis).Rotator();

    const float FlashSize = bHeavyCannon
        ? FMath::Clamp(ScaleUU, 78.f, 165.f)
        : (bNormalizedInfantrySpark ? FMath::Clamp(ScaleUU * 56.f, 18.f, 62.f) : FMath::Clamp(ScaleUU, 28.f, 62.f));
    const float FlashLife = bHeavyCannon ? 0.26f : (bNormalizedInfantrySpark ? 0.10f : 0.14f);
    const FLinearColor FlashCol = bHeavyCannon
        ? FLinearColor(1.0f, 0.74f, 0.26f, 1.0f)
        : FLinearColor(1.0f, 0.84f, 0.40f, 1.0f);

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3FXActor* FX = W->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), MuzzleLoc + NormDir * (bHeavyCannon ? 18.f : 8.f), BlastRot, P))
    {
        // Pass nullptr for PlaneMesh/RingMat so muzzle flash + gun-smoke wisp stay crisp without mid-air ground rings
        FX->Init(SphereMesh, nullptr, GetFXMaterial(), nullptr, FlashCol, FlashSize, FlashLife, false, false, this);
    }

    if (bHeavyCannon)
    {
        // Authentic tank main-gun overpressure dust kick-up right below the barrel tip
        const FVector DustLoc = MuzzleLoc - FVector(0.f, 0.f, 70.f) + NormDir * 60.f;
        SpawnDustPuff(DustLoc, FMath::Clamp(ScaleUU * 1.15f, 88.f, 168.f), 0.95f);
    }
}

void AWW3GameMode::SpawnRicochetFX(const FVector& ImpactLoc, const FVector& ImpactNormal)
{
    UWorld* W = GetWorld();
    if (!W || !FApp::CanEverRender()) return;

    const FVector Norm = ImpactNormal.IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal();
    if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
    {
        VfxDir->PlayMuzzle(ImpactLoc + Norm * 14.f, Norm, EWW3VfxWeaponClass::Autocannon);
        return;
    }
    if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>(); VfxSys && VfxSys->GetLoadedSystemCount() > 0)
    {
        VfxSys->SpawnMuzzleFlash(ImpactLoc + Norm * 14.f, Norm, 0.75f);
    }

    if (!SphereMesh || ActiveFXCount >= 120) return;

    // Shower of 3 crisp white-gold metallic APFSDS ricochet spark flares bouncing visibly off sloped armor!
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (int32 s = 0; s < 3; ++s)
    {
        const FVector Jitter = (s == 0)
            ? FVector::ZeroVector
            : FVector(FMath::FRandRange(-0.35f, 0.35f), FMath::FRandRange(-0.35f, 0.35f), FMath::FRandRange(0.10f, 0.45f));
        const FVector SparkDir = (Norm + Jitter).GetSafeNormal();
        const FRotator SparkRot = FQuat::FindBetweenNormals(FVector::UpVector, SparkDir).Rotator();
        const float SparkSize = (s == 0) ? 72.f : FMath::FRandRange(44.f, 62.f);
        if (AWW3FXActor* FX = W->SpawnActor<AWW3FXActor>(AWW3FXActor::StaticClass(), ImpactLoc + SparkDir * (14.f + s * 18.f), SparkRot, P))
        {
            FX->Init(SphereMesh, nullptr, GetFXMaterial(), nullptr, FLinearColor(1.0f, 0.92f, 0.56f, 1.0f), SparkSize, 0.24f + s * 0.05f, false, false, this);
        }
    }
}

void AWW3GameMode::TriggerCameraShake(const FVector& WorldLoc, float Intensity)
{
    if (UWorld* W = GetWorld())
    {
        if (AWW3PlayerController* PC = Cast<AWW3PlayerController>(W->GetFirstPlayerController()))
        {
            const float ClampedIntensity = FMath::Clamp(Intensity, 0.f, 1.0f);
            const float Dist = static_cast<float>(FVector::Dist2D(WorldLoc, PC->GetCameraFocusWorld()));
            const float LinearFalloff = FMath::Clamp(1.f - Dist / 6800.f, 0.f, 1.f);
            const float QuadFalloff = LinearFalloff * LinearFalloff;
            if (QuadFalloff > 0.04f)
            {
                PC->AddCameraShake(ClampedIntensity * QuadFalloff * 0.55f);
            }
            if (ClampedIntensity >= 0.45f && QuadFalloff > 0.04f)
            {
                PC->TriggerTacticalCameraShake(WorldLoc, ClampedIntensity * 0.85f);
            }
        }
    }
}

AWW3ProjectileActor* AWW3GameMode::SpawnBallisticProjectile(
    const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash,
    TFunction<void(AWW3ProjectileActor*, const FVector&, const FVector&, bool)> OnImpactFn,
    AActor* HomingTarget, bool bAntiAir)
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

        const EWW3OrdnanceKind Kind = AWW3ProjectileActor::ClassifyWeaponOrdnance(WeaponType, bHeavySplash, false, bAntiAir);
        const bool bIsOrdnance = (Kind != EWW3OrdnanceKind::BulletTracer && Kind != EWW3OrdnanceKind::TankAPFSDS);
        const bool bIsCannon = (Kind == EWW3OrdnanceKind::TankAPFSDS);
        const FLinearColor Col = bIsOrdnance
            ? FLinearColor(1.0f, 0.48f, 0.12f)
            : (bIsCannon ? FLinearColor(1.0f, 0.86f, 0.36f) : FLinearColor(1.0f, 0.72f, 0.24f));
        const float ProjScale = bIsOrdnance ? 62.f : (bIsCannon ? 42.f : 26.f);
        if (!bIsOrdnance)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnTracer(Start, End, bIsCannon ? 105000.f : 90000.f, bIsCannon ? 9.5f : 5.5f,
                    FLinearColor(Col.R, Col.G, Col.B, 1.0f));
            }
        }
        TWeakObjectPtr<AWW3ProjectileActor> WeakProj(Proj);
        TWeakObjectPtr<AWW3GameMode> WeakGM(this);
        FWW3OnProjectileImpact Del;
        if (OnImpactFn)
        {
            Del.BindLambda([WeakProj, OnImpactFn](const FVector& HitPos, const FVector& HitDir, bool bHitTerr)
            {
                OnImpactFn(WeakProj.Get(), HitPos, HitDir, bHitTerr);
            });
        }
        if (bIsOrdnance)
        {
            FWW3OnProjectileContrailPuff ContrailDel;
            ContrailDel.BindLambda([WeakGM](const FVector& Pos, float SizeUU, float LifeSec)
            {
                if (AWW3GameMode* LocalGM = WeakGM.Get())
                {
                    LocalGM->SpawnContrailPuff(Pos, SizeUU, LifeSec);
                }
            });
            Proj->SetContrailCallback(ContrailDel);

            if (Kind == EWW3OrdnanceKind::CruiseMissile || Kind == EWW3OrdnanceKind::BallisticStrike)
            {
                FWW3OnProjectileShockwave ShockDel;
                ShockDel.BindLambda([WeakGM](const FVector& HitPos, EWW3OrdnanceKind HitKind)
                {
                    if (AWW3GameMode* LocalGM = WeakGM.Get())
                    {
                        LocalGM->SpawnMachShockwaveFX(HitPos, HitKind);
                    }
                });
                Proj->SetShockwaveCallback(ShockDel);
            }
        }

        if (bIsOrdnance || bIsCannon || bHeavySplash)
        {
            FWW3OnProjectileGroundCrater CraterDel;
            CraterDel.BindLambda([WeakGM](const FVector& HitPos, float CraterRad)
            {
                if (AWW3GameMode* LocalGM = WeakGM.Get())
                {
                    if (UWorld* LW = LocalGM->GetWorld())
                    {
                        if (UWW3PathfindingSubsystem* PS = LW->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
                        {
                            if (HitPos.Z > PS->SampleTerrainHeightZ(HitPos, true) + 320.f)
                            {
                                return; // Skip mid-air interceptions
                            }
                        }
                    }
                    LocalGM->SpawnImpactCrater(HitPos, CraterRad);
                }
            });
            Proj->SetCraterCallback(CraterDel);
        }

        Proj->SetSourceWeaponType(WeaponType);
        BindProjectileAudioCallbacks(Proj, Kind, false);

        const float HorizDist = FVector::Dist2D(Start, End);
        if (bHighArc && Kind == EWW3OrdnanceKind::BallisticStrike && (Start.Z - End.Z > 1200.f || HorizDist > 4500.f))
        {
            const float StrikeDur = FMath::Clamp(HorizDist / 4200.f, 1.15f, 3.2f);
            const float ApexH = FMath::Clamp(HorizDist * 0.24f, 1200.f, 2800.f);
            Proj->LaunchOffMapStrike(Start, End, StrikeDur, ApexH, SphereMesh, GetTracerMaterial(), Col, ProjScale, bHeavySplash, Del, Kind, HomingTarget);
        }
        else
        {
            Proj->LaunchBallistic(Start, End, LaunchVel, EstSec, DragC, GravS, SphereMesh, GetTracerMaterial(), Col, ProjScale, bHeavySplash, Del, Kind, true, HomingTarget);
        }
        return Proj;
    }
    return nullptr;
}

AWW3ProjectileActor* AWW3GameMode::SpawnOffMapBallisticStrike(
    const FVector& Start, const FVector& End, FName WeaponType, float FlightTimeSec, float ApexHeightUU,
    bool bCreatesCrater, bool bTrackForRideCam,
    TFunction<void(AWW3ProjectileActor*, const FVector&, const FVector&, bool)> OnImpactFn,
    AActor* HomingTarget, bool bForceVlsColdLaunch)
{
    UWorld* W = GetWorld();
    if (!W) return nullptr;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3ProjectileActor* Proj = W->SpawnActor<AWW3ProjectileActor>(AWW3ProjectileActor::StaticClass(), Start, FRotator::ZeroRotator, P))
    {
        const FLinearColor Col(1.0f, 0.46f, 0.12f);
        TWeakObjectPtr<AWW3ProjectileActor> WeakProj(Proj);
        TWeakObjectPtr<AWW3GameMode> WeakGM(this);
        FWW3OnProjectileImpact Del;
        if (OnImpactFn)
        {
            Del.BindLambda([WeakProj, OnImpactFn](const FVector& HitPos, const FVector& HitDir, bool bHitTerr)
            {
                OnImpactFn(WeakProj.Get(), HitPos, HitDir, bHitTerr);
            });
        }
        FWW3OnProjectileContrailPuff ContrailDel;
        ContrailDel.BindLambda([WeakGM](const FVector& Pos, float SizeUU, float LifeSec)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                LocalGM->SpawnContrailPuff(Pos, SizeUU, LifeSec);
            }
        });
        Proj->SetContrailCallback(ContrailDel);

        FWW3OnProjectileShockwave ShockDel;
        ShockDel.BindLambda([WeakGM](const FVector& HitPos, EWW3OrdnanceKind HitKind)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                LocalGM->SpawnMachShockwaveFX(HitPos, HitKind);
            }
        });
        Proj->SetShockwaveCallback(ShockDel);

        FWW3OnProjectileGroundCrater CraterDel;
        CraterDel.BindLambda([WeakGM](const FVector& HitPos, float CraterRad)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                if (UWorld* LW = LocalGM->GetWorld())
                {
                    if (UWW3PathfindingSubsystem* PS = LW->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
                    {
                        if (HitPos.Z > PS->SampleTerrainHeightZ(HitPos, true) + 320.f)
                        {
                            return;
                        }
                    }
                }
                LocalGM->SpawnImpactCrater(HitPos, CraterRad);
            }
        });
        Proj->SetCraterCallback(CraterDel);

        const EWW3OrdnanceKind StrikeKind = AWW3ProjectileActor::ClassifyWeaponOrdnance(WeaponType, true, true, false);
        Proj->SetSourceWeaponType(WeaponType);
        if (StrikeKind == EWW3OrdnanceKind::CruiseMissile || StrikeKind == EWW3OrdnanceKind::BallisticStrike)
        {
            bool bUseCold = bForceVlsColdLaunch;
            if (!bUseCold && StrikeKind == EWW3OrdnanceKind::CruiseMissile)
            {
                float LaunchGroundZ = static_cast<float>(End.Z);
                if (UWW3PathfindingSubsystem* PS = W->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
                {
                    LaunchGroundZ = PS->SampleTerrainHeightZ(Start, true);
                }
                bUseCold = (Start.Z <= LaunchGroundZ + 800.f);
            }
            if (bUseCold)
            {
                Proj->SetVlsColdLaunch(true, 1.20f);
            }
            else if (StrikeKind == EWW3OrdnanceKind::CruiseMissile)
            {
                Proj->SetVlsColdLaunch(false, 1.20f);
            }
        }
        BindProjectileAudioCallbacks(Proj, StrikeKind, false);
        Proj->LaunchOffMapStrike(Start, End, FlightTimeSec, ApexHeightUU, SphereMesh, GetTracerMaterial(), Col, 66.f, bCreatesCrater, Del, StrikeKind, HomingTarget);
        if (bTrackForRideCam)
        {
            ActiveRideMissile = Proj;
        }
        return Proj;
    }
    return nullptr;
}

void AWW3GameMode::ApplyDeferredBallisticExplosion(
    int32 AttackerTeam, AWW3Entity* InstigatorEnt, const FVector& ImpactPos, const FVector& ImpactDir,
    float RadiusUU, float UnitDamage, float BuildingDamage, FName WeaponType, uint8 MassWeaponClass,
    float CraterRadiusUU, float FXScaleUU, float ShakeIntensity)
{
    // 1. Iron Dome / Mobile Iron Dome intercept check on arrival!
    if (TryIronDomeIntercept(AttackerTeam, ImpactPos, WeaponType))
    {
        return;
    }

    // 2. AWW3Entity splash damage (with Battle-mode 0.50x splash friendly fire to allied non-building units)
    TArray<AWW3Entity*> Victims;
    QueryEntitiesInRadius(ImpactPos, RadiusUU, Victims);
    for (AWW3Entity* E : Victims)
    {
        if (!IsValid(E) || !E->IsAlive()) continue;
        if (AreEnemies(AttackerTeam, E->Team))
        {
            const float Dmg = E->IsBuilding() ? BuildingDamage : UnitDamage;
            E->ApplyHit(Dmg, InstigatorEnt, WeaponType, ImpactDir);
        }
        else if (MatchMode == EWW3MatchMode::Battle && !E->IsBuilding() && E != InstigatorEnt)
        {
            E->ApplyHit(UnitDamage * WW3CombatRules::SplashFriendlyFireMult, InstigatorEnt, WeaponType, ImpactDir);
        }
    }

    // 3. Cross-Universe Mass unit splash damage
    UWorld* W = GetWorld();
    if (W)
    {
        if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
        {
            MassSys->ApplyExternalDamageInRadius(ImpactPos, RadiusUU, UnitDamage, AttackerTeam, MassWeaponClass);
        }
    }

    // 4. Destructible CoverProps splash damage
    if (CoverProps.Num() > 0)
    {
        const float R2 = RadiusUU * RadiusUU;
        TArray<AWW3CoverPropActor*, TInlineAllocator<16>> HitProps;
        for (AWW3CoverPropActor* Prop : CoverProps)
        {
            if (IsValid(Prop) && FVector::DistSquared2D(Prop->GetActorLocation(), ImpactPos) < R2)
            {
                HitProps.Add(Prop);
            }
        }
        for (AWW3CoverPropActor* Prop : HitProps)
        {
            if (IsValid(Prop)) Prop->ApplyExplosiveDamage(UnitDamage * 0.55f);
        }
    }

    // 5. Persistent battleground impact crater & terrain crater registration
    if (CraterRadiusUU > 10.f)
    {
        SpawnImpactCrater(ImpactPos, FMath::Max(CraterRadiusUU, 200.f));
        if (W)
        {
            if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
            {
                Terr->RegisterCrater(ImpactPos, CraterRadiusUU);
            }
        }
    }

    // 6. Explosion shockwave physics impulse
    ApplyExplosionShockwaveToNearby(ImpactPos, FMath::Max(RadiusUU * 1.25f, 480.f), FMath::Clamp(UnitDamage * 0.25f, 12.f, 95.f));

    // 7. Explosion FX, audio, combat heat & camera shake
    SpawnImpactFX(ImpactPos + FVector(0.f, 0.f, 70.f), FMath::Max(FXScaleUU, 280.f), FLinearColor(1.f, 0.42f, 0.10f, 1.f), 1.25f);
    if (ShakeIntensity > 0.05f)
    {
        TriggerCameraShake(ImpactPos, ShakeIntensity);
    }
    if (W)
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            const EWW3ExplosionSize ExpSize = (RadiusUU >= 700.f) ? EWW3ExplosionSize::Large
                : ((RadiusUU >= 420.f) ? EWW3ExplosionSize::Medium : EWW3ExplosionSize::Small);
            Aud->PlayExplosion(ExpSize, ImpactPos, FMath::Clamp(0.75f + ShakeIntensity * 0.25f, 0.6f, 1.0f));
            const FString WT = WeaponType.ToString().ToLower();
            if (RadiusUU >= 700.f || ShakeIntensity >= 1.0f
                || WT == TEXT("bb") || WT == TEXT("super") || WT == TEXT("ballistic")
                || WT == TEXT("cruise") || WT == TEXT("tomahawk"))
            {
                Aud->PlayMassiveExplosionSound(ImpactPos);
            }
        }
        if (UWW3AISubsystem* AI = W->GetSubsystem<UWW3AISubsystem>())
        {
            AI->StampCombatHeat(ImpactPos, 2.0f);
        }
    }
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
    TArray<AWW3Entity*> Nearby;
    QueryEntitiesInRadius(Center, RadiusUU, Nearby);
    for (AWW3Entity* E : Nearby)
    {
        if (IsValid(E) && E->IsAlive() && !E->IsBuilding())
        {
            E->ApplyBlastImpulse(Center, RadiusUU, YieldKg);
        }
    }
}

AWW3ProjectileActor* AWW3GameMode::SpawnProjectile(const FVector& Start, const FVector& End, FName WeaponType, bool bHeavySplash, bool bTrackForRideCam, AActor* HomingTarget, bool bAntiAir)
{
    UWorld* W = GetWorld();
    if (!W) return nullptr;
    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    if (AWW3ProjectileActor* Proj = W->SpawnActor<AWW3ProjectileActor>(AWW3ProjectileActor::StaticClass(), Start, FRotator::ZeroRotator, P))
    {
        const EWW3OrdnanceKind Kind = AWW3ProjectileActor::ClassifyWeaponOrdnance(WeaponType, bHeavySplash, bTrackForRideCam, bAntiAir);
        const bool bArc = (Kind != EWW3OrdnanceKind::BulletTracer && Kind != EWW3OrdnanceKind::TankAPFSDS);
        const bool bIsCannon = (Kind == EWW3OrdnanceKind::TankAPFSDS);
        const float Dist = FVector::Dist2D(Start, End);
        const float FlightSec = bTrackForRideCam ? 3.8f : (bArc ? FMath::Clamp(Dist / 4200.f, 0.40f, 1.45f) : FMath::Clamp(Dist / 10500.f, 0.065f, 0.32f));
        const float ArcH = bTrackForRideCam ? 3200.f : (bArc ? FMath::Clamp(Dist * 0.28f, 450.f, 2200.f) : 35.f);
        const FLinearColor Col = bArc
            ? FLinearColor(1.0f, 0.48f, 0.12f)
            : (bIsCannon ? FLinearColor(1.0f, 0.86f, 0.36f) : FLinearColor(1.0f, 0.72f, 0.24f));
        const float ProjScale = bArc ? 62.f : (bIsCannon ? 42.f : 26.f);
        if (!bArc)
        {
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnTracer(Start, End, bIsCannon ? 105000.f : 90000.f, bIsCannon ? 9.5f : 5.5f,
                    FLinearColor(Col.R, Col.G, Col.B, 1.0f));
            }
        }
        if (bArc)
        {
            TWeakObjectPtr<AWW3GameMode> WeakGM(this);
            FWW3OnProjectileContrailPuff ContrailDel;
            ContrailDel.BindLambda([WeakGM](const FVector& Pos, float SizeUU, float LifeSec)
            {
                if (AWW3GameMode* LocalGM = WeakGM.Get())
                {
                    LocalGM->SpawnContrailPuff(Pos, SizeUU, LifeSec);
                }
            });
            Proj->SetContrailCallback(ContrailDel);

            if (Kind == EWW3OrdnanceKind::CruiseMissile || Kind == EWW3OrdnanceKind::BallisticStrike)
            {
                FWW3OnProjectileShockwave ShockDel;
                ShockDel.BindLambda([WeakGM](const FVector& HitPos, EWW3OrdnanceKind HitKind)
                {
                    if (AWW3GameMode* LocalGM = WeakGM.Get())
                    {
                        LocalGM->SpawnMachShockwaveFX(HitPos, HitKind);
                    }
                });
                Proj->SetShockwaveCallback(ShockDel);
            }
        }
        if (bArc || bIsCannon || bHeavySplash)
        {
            TWeakObjectPtr<AWW3GameMode> WeakGM2(this);
            FWW3OnProjectileGroundCrater CraterDel;
            CraterDel.BindLambda([WeakGM2](const FVector& HitPos, float CraterRad)
            {
                if (AWW3GameMode* LocalGM = WeakGM2.Get())
                {
                    if (UWorld* LW = LocalGM->GetWorld())
                    {
                        if (UWW3PathfindingSubsystem* PS = LW->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
                        {
                            if (HitPos.Z > PS->SampleTerrainHeightZ(HitPos, true) + 320.f)
                            {
                                return;
                            }
                        }
                    }
                    LocalGM->SpawnImpactCrater(HitPos, CraterRad);
                }
            });
            Proj->SetCraterCallback(CraterDel);
        }
        Proj->SetSourceWeaponType(WeaponType);
        BindProjectileAudioCallbacks(Proj, Kind, true);
        Proj->Launch(Start, End, FlightSec, ArcH, SphereMesh, GetTracerMaterial(), Col, ProjScale, bHeavySplash, Kind, true, HomingTarget);
        if (bTrackForRideCam)
        {
            ActiveRideMissile = Proj;
        }
        return Proj;
    }
    return nullptr;
}

bool AWW3GameMode::RegisterGarrisonOccupant(AActor* Building, AWW3Entity* Squad, FString* OutMsg)
{
    if (!IsValid(Building) || !IsValid(Squad) || !Squad->IsAlive() || Squad->Def.Category != EWW3Category::Infantry)
    {
        return false;
    }

    int32 Cap = 0;
    if (!FWW3CombatMechanics::IsGarrisonableActor(Building, &Cap) || Cap <= 0)
    {
        if (OutMsg) *OutMsg = TEXT("Building cannot be garrisoned");
        return false;
    }

    const FObjectKey Key(Building);
    TArray<TWeakObjectPtr<AWW3Entity>>& Occupants = GarrisonRegistry.FindOrAdd(Key);
    Occupants.RemoveAll([](const TWeakObjectPtr<AWW3Entity>& W)
    {
        return !W.IsValid() || !W->IsAlive();
    });

    if (Occupants.Contains(Squad))
    {
        return true;
    }

    // Prevent opposing teams from co-garrisoning the same structure
    for (const TWeakObjectPtr<AWW3Entity>& Existing : Occupants)
    {
        if (Existing.IsValid() && Existing->IsAlive() && AreEnemies(Existing->Team, Squad->Team))
        {
            if (OutMsg) *OutMsg = TEXT("Building occupied by enemy");
            return false;
        }
    }

    if (Occupants.Num() >= Cap)
    {
        if (OutMsg) *OutMsg = FString::Printf(TEXT("Garrison full (%d/%d)"), Occupants.Num(), Cap);
        return false;
    }

    Occupants.Add(Squad);
    return true;
}

void AWW3GameMode::UnregisterGarrisonOccupant(AActor* Building, AWW3Entity* Squad)
{
    if (!Building) return;
    const FObjectKey Key(Building);
    if (TArray<TWeakObjectPtr<AWW3Entity>>* Occupants = GarrisonRegistry.Find(Key))
    {
        Occupants->RemoveAll([Squad](const TWeakObjectPtr<AWW3Entity>& W)
        {
            return !W.IsValid() || W.Get() == Squad || !W->IsAlive();
        });
        if (Occupants->IsEmpty())
        {
            GarrisonRegistry.Remove(Key);
        }
    }
}

int32 AWW3GameMode::GetGarrisonOccupantCount(const AActor* Building) const
{
    if (!Building) return 0;
    const FObjectKey Key(Building);
    if (const TArray<TWeakObjectPtr<AWW3Entity>>* Occupants = GarrisonRegistry.Find(Key))
    {
        int32 Count = 0;
        for (const TWeakObjectPtr<AWW3Entity>& W : *Occupants)
        {
            if (W.IsValid() && W->IsAlive()) ++Count;
        }
        return Count;
    }
    return 0;
}

int32 AWW3GameMode::EvictAllGarrisonedFrom(AActor* Building, bool bBuildingDestroyed)
{
    if (!Building) return 0;
    const FObjectKey Key(Building);
    TArray<TWeakObjectPtr<AWW3Entity>> Occupants;
    if (!GarrisonRegistry.RemoveAndCopyValue(Key, Occupants))
    {
        return 0;
    }

    const FVector BldLoc = Building->GetActorLocation();
    const float ExitR = FWW3CombatMechanics::GetActorFootprintRadiusUU(Building) + 170.f;
    int32 Evicted = 0;
    for (int32 i = 0; i < Occupants.Num(); ++i)
    {
        AWW3Entity* Squad = Occupants[i].Get();
        if (!Squad || !Squad->IsAlive()) continue;
        const float Angle = (2.f * PI * static_cast<float>(i)) / FMath::Max(1.f, static_cast<float>(Occupants.Num()));
        const FVector ExitPos = BldLoc + FVector(FMath::Cos(Angle) * ExitR, FMath::Sin(Angle) * ExitR, 0.f);
        Squad->ExitGarrison(ExitPos);
        if (bBuildingDestroyed)
        {
            Squad->Suppression = FMath::Min(1.f, Squad->Suppression + WW3CombatConst::GarrisonEvictSuppression);
            Squad->ApplyHit(Squad->MaxHealth * WW3CombatConst::GarrisonEvictDamageFrac, nullptr, TEXT("he"), (ExitPos - BldLoc).GetSafeNormal());
        }
        ++Evicted;
    }
    return Evicted;
}

void AWW3GameMode::OnEntityDied(AWW3Entity* E, AWW3Entity* Killer)
{
    if (!E) return;
    if (E->IsBuilding())
    {
        EvictAllGarrisonedFrom(E, true);
    }
    if (E->UniqueEntityId != 0)
    {
        EntityByUniqueId.Remove(E->UniqueEntityId);
    }
    const bool bWasForceCommander = E->Def.IsForceCommanderUnit();
    if (E->Team >= 0 && E->Team < 2 && (bWasForceCommander || CachedLeaders[E->Team].Get() == E))
    {
        CachedLeaders[E->Team] = nullptr;
        bLeaderCacheDirty[E->Team] = true;
    }
    if (Teams.IsValidIndex(E->Team))
    {
        Teams[E->Team].Losses++;
        // Wreck Salvage refund on friendly vehicle loss
        if (!E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle && E->Def.CostFunds > 0 && Teams[E->Team].ActiveMods.SalvageRefundRate > 0.f)
        {
            const float Salvage = static_cast<float>(E->Def.CostFunds) * Teams[E->Team].ActiveMods.SalvageRefundRate;
            Teams[E->Team].Funds += Salvage;
            PushFloatingCombatText(FString::Printf(TEXT("+$%.0f SALVAGE"), Salvage), E->GetActorLocation() + FVector(0.f, 0.f, 120.f), FLinearColor(0.32f, 0.94f, 0.56f, 1.f), 1.8f);
        }
        // Permanent Force Commander / One-per-match unit death check (ONLY real Force Commanders, NEVER Spies!)
        if (E->Def.bOnePerMatchPermanent)
        {
            Teams[E->Team].PermanentOnePerMatchLost.AddUnique(E->Def.Key);
        }
        if (bWasForceCommander && !Teams[E->Team].bCommanderLost)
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
        const int32 Val = E->IsBuilding()
            ? ((E->Def.Key == TEXT("hq")) ? 2000 : FMath::Max(400, E->Def.CostFunds))
            : FMath::Max(0, E->Def.CostFunds);
        const float BPKill = E->IsBuilding() ? 18.f
            : ((E->Def.Cls == TEXT("tank") || E->Def.Key == TEXT("overlord") || E->Def.Key == TEXT("super_tank")) ? 14.f
            : ((E->Def.Category == EWW3Category::Aircraft) ? 12.f : 5.f));
        AwardGeneralXP(Killer->Team, Val, BPKill);
        if (Killer->Team != E->Team)
        {
            if (UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr)
            {
                const float MomDelta = E->IsBuilding() ? 14.f : FMath::Clamp(static_cast<float>(Val) / 140.f, 2.f, 12.f);
                TechSys->AddMomentum(Killer->Team, MomDelta);
                Teams[Killer->Team].Momentum = TechSys->GetMomentum(Killer->Team);
                Teams[Killer->Team].MomentumSurgeTimer = TechSys->GetMomentumSurgeRemaining(Killer->Team);
            }
        }
        // Cash Bounty perk payout on enemy destruction
        if (Killer->Team != E->Team && E->Def.CostFunds > 0 && Teams[Killer->Team].ActiveMods.CashBountyRate > 0.f)
        {
            const float Bounty = static_cast<float>(E->Def.CostFunds) * Teams[Killer->Team].ActiveMods.CashBountyRate;
            Teams[Killer->Team].Funds += Bounty;
            PushFloatingCombatText(FString::Printf(TEXT("+$%.0f BOUNTY"), Bounty), E->GetActorLocation() + FVector(0.f, 0.f, 160.f), FLinearColor(0.98f, 0.86f, 0.22f, 1.f), 1.8f);
        }
        RecordKillForHighlight(E->GetActorLocation());
        if (Killer->Team == 0 && Teams[0].Kills >= 10) UnlockMedal(TEXT("vet_commander"));
    }

    // O(k) spatial hash morale shock to nearby friendly units
    TArray<AWW3Entity*> NearbyFriendlies;
    QueryEntitiesInRadius(E->GetActorLocation(), 1600.f, NearbyFriendlies);
    const float ShockAmt = E->IsBuilding() ? 18.f : 10.f;
    for (AWW3Entity* O : NearbyFriendlies)
    {
        if (IsValid(O) && O != E && O->IsAlive() && O->Team == E->Team)
        {
            O->AddMoraleShock(ShockAmt);
        }
    }
    if (UWorld* W = GetWorld())
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            if (!E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle)
            {
                VfxDir->SpawnWreckFire(E->GetActorLocation(), 70.f, 1.15f);
            }
            else if (E->IsBuilding())
            {
                VfxDir->SpawnWreckFire(E->GetActorLocation(), 90.f, 1.45f);
            }
        }
        else if (UWW3VFXSubsystem* VfxSys = W->GetSubsystem<UWW3VFXSubsystem>())
        {
            if (!E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle)
            {
                VfxSys->SpawnWreckFireSmoke(E->GetActorLocation(), 1.15f);
            }
            else if (E->IsBuilding())
            {
                VfxSys->SpawnWreckFireSmoke(E->GetActorLocation(), 1.45f);
            }
        }
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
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
    UWorld* W = GetWorld();
    const UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    for (int32 Ring = 0; Ring < 6; ++Ring)
    {
        const float Dist = 2400.f + Ring * 900.f;
        for (int32 Try = 0; Try < 12; ++Try)
        {
            const float Ang = FMath::DegreesToRadians(Toward + SimRandRange(W, -150.f, 150.f));
            const FVector P = C + FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * Dist;
            if (!IsPlacementClear(P, R)) continue;
            if (TownSys && TownSys->FindTownNear(P, R + 520.f) != INDEX_NONE) continue;
            if (PathSys && PathSys->IsGridBuilt() && !PathSys->IsTraversable(P, EWW3NavDomain::GroundVehicle)) continue;
            return P;
        }
    }
    return FVector::ZeroVector;
}

void AWW3GameMode::TickAI(int32 TeamId, float Dt)
{
    if (!Teams.IsValidIndex(TeamId)) return;
    static constexpr float DiffCadence[4] = { 1.60f, 1.00f, 0.60f, 0.45f };
    static constexpr float DiffMaxWave[4] = { 10.f, 22.f, 26.f, 30.f };
    const int32 ClampedDiff = FMath::Clamp(AIDifficulty, 0, 3);
    const float DiffSpeed = DiffCadence[ClampedDiff];
    FWW3TeamState& T = Teams[TeamId];
    T.AIThink -= Dt;
    if (T.AIThink > 0.f) return;
    T.AIThink = AIThinkSec * DiffSpeed;

    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return;
    UWorld* W = GetWorld();
    const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    UWW3AISubsystem* AISub = W ? W->GetSubsystem<UWW3AISubsystem>() : nullptr;

    // 0b) Wave 2 AI Economy/Tech/Perk progression: upgrade towns T1->T2->T3, unlock Tech Fork -> T3, spend GeneralPoints
    if (TownSys)
    {
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (TR.OwnerTeam != TeamId || TR.bRazed || TR.bUpgrading) continue;
            if (TR.Tier == EWW3TownTier::Outpost && T.Funds >= UWW3TownEconomySubsystem::UpgradeCostT1ToT2 + 300.f)
            {
                if (TryUpgradeTown(TeamId, TR.TownId)) break;
            }
            else if (TR.Tier == EWW3TownTier::LogisticsTown && T.TechTier >= 2 && T.Funds >= UWW3TownEconomySubsystem::UpgradeCostT2ToT3 + 400.f)
            {
                if (TryUpgradeTown(TeamId, TR.TownId)) break;
            }
        }
    }
    if (TechSys)
    {
        const int32 CurTier = TechSys->GetTeamTechTier(TeamId);
        const bool bPreferAirFire = (T.AIStyle == EWW3AIStyle::AirPower || T.AIStyle == EWW3AIStyle::ArtilleryTurtle);
        if (CurTier == 1 && T.Funds >= UWW3TechAndPerkSubsystem::TechTier2Cost + 200.f)
        {
            TryUnlockTechFork(TeamId, bPreferAirFire);
        }
        else if (CurTier == 2 && T.Funds >= UWW3TechAndPerkSubsystem::TechTier3Cost + 300.f)
        {
            TryUnlockTechTier(TeamId, 2);
        }
        if (TechSys->GetGeneralPoints(TeamId) > 0)
        {
            const TArray<FWW3CommanderPerkDef> Avail = TechSys->GetAvailablePerksForTeam(TeamId);
            for (const FWW3CommanderPerkDef& PDef : Avail)
            {
                if (!TechSys->HasPerk(TeamId, PDef.PerkId) && PDef.RequiredTechTier <= TechSys->GetTeamTechTier(TeamId) && PDef.GeneralPointCost <= TechSys->GetGeneralPoints(TeamId))
                {
                    const FVector PerkTarget = FindHQ(1 - TeamId) ? FindHQ(1 - TeamId)->GetActorLocation() : FVector::ZeroVector;
                    if (TryUnlockOrActivateCommanderPerk(TeamId, PDef.PerkId, PerkTarget)) break;
                }
            }
        }
    }

    AWW3Entity* HQ = FindHQ(TeamId);
    AWW3Entity* Dozer = nullptr;
    bool bConstructing = false;
    TArray<AWW3Entity*> Producers;
    TArray<AWW3Entity*> SpecialUnits;
    TMap<FName, int32> BldCounts;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || E->Team != TeamId) continue;
        if (E->IsBuilding())
        {
            BldCounts.FindOrAdd(E->Def.Key)++;
            if (!E->bConstructed) bConstructing = true;
            else if (E->Def.Produces.Num() > 0) Producers.Add(E);
        }
        else
        {
            if (E->Def.Cls == TEXT("dozer") && !Dozer) Dozer = E;
            if (E->SpecialCooldown <= 0.f && !E->IsDisabled() &&
                (E->Def.bDroneCarrier || E->Def.bAircraftCarrier || E->Def.bEWJammer || E->Def.bSubmarine))
            {
                SpecialUnits.Add(E);
            }
        }
    }

    // 0) AI Supply Logistics: dispatch idle Dozer to repair craters on supply lines; pull empty units back to supply!
    if (Dozer && Dozer->IsIdle() && Terr)
    {
        if (const FWW3Crater* Cr = Terr->FindNearestCraterOnRoad(Dozer->GetActorLocation()))
        {
            Dozer->OrderMove(Cr->Location);
        }
    }

    // 1) Base construction driven by EWW3AIStyle build orders (fair economy — zero money cheats)
    if (!bConstructing)
    {
        const FWW3MapDef* CurMap = GetCurrentMap();
        const bool bMapWater = !bIsAuthoredMap && ActiveTheaterProfile.bHasSeaChannel && (CurMap ? CurMap->bHasWater : false);

        TArray<FName> StyleOrder;
        switch (T.AIStyle)
        {
        case EWW3AIStyle::TankRush:
            StyleOrder = { TEXT("barracks"), TEXT("factory"), TEXT("factory"), TEXT("turret"), TEXT("sam"), TEXT("uplink") };
            break;
        case EWW3AIStyle::Guerrilla:
            StyleOrder = { TEXT("barracks"), TEXT("tunnel"), TEXT("factory"), TEXT("turret"), TEXT("sam"), TEXT("uplink") };
            break;
        case EWW3AIStyle::ArtilleryTurtle:
            StyleOrder = { TEXT("barracks"), TEXT("factory"), TEXT("turret"), TEXT("sam"), TEXT("turret"), TEXT("uplink") };
            break;
        case EWW3AIStyle::AirPower:
            StyleOrder = { TEXT("barracks"), TEXT("factory"), TEXT("airfield"), TEXT("sam"), TEXT("airfield"), TEXT("uplink") };
            break;
        case EWW3AIStyle::NavalCoastal:
            if (bMapWater && !F->bNoShip)
                StyleOrder = { TEXT("barracks"), TEXT("shipyard"), TEXT("factory"), TEXT("coast"), TEXT("shipyard"), TEXT("uplink") };
            else
                StyleOrder = F->AIBuildOrder;
            break;
        case EWW3AIStyle::Balanced:
        default:
            StyleOrder = F->AIBuildOrder;
            break;
        }
        if (StyleOrder.Num() == 0)
        {
            StyleOrder = { TEXT("barracks"), TEXT("factory"), TEXT("turret"), TEXT("sam"), TEXT("airfield"), TEXT("uplink") };
        }

        FName Want = NAME_None;
        if (T.HasLowPower() || T.PowerBalance() < 6)
        {
            Want = TEXT("gen");
        }
        else
        {
            const bool bAllowNavalBlds = (T.AIStyle == EWW3AIStyle::NavalCoastal && bMapWater && !F->bNoShip);
            static const TSet<FName> BaseSkip = { TEXT("hq"), TEXT("garrison"), TEXT("depot") };
            while (StyleOrder.IsValidIndex(T.AIBuildIndex))
            {
                const FName K = StyleOrder[T.AIBuildIndex];
                const bool bIsNavalBld = (K == TEXT("shipyard") || K == TEXT("coast"));
                const FWW3EntityDef* BDef = F->Buildings.Find(K);
                if (BaseSkip.Contains(K) || (bIsNavalBld && !bAllowNavalBlds) || !BDef || !BDef->bAllowedInBattle)
                {
                    ++T.AIBuildIndex;
                    continue;
                }
                // Count how many copies of K appear up through AIBuildIndex so TankRush/AirPower/NavalCoastal build 2nd factories/airfields/shipyards!
                int32 TargetCopies = 0;
                for (int32 oi = 0; oi <= T.AIBuildIndex; ++oi)
                {
                    if (StyleOrder[oi] == K) ++TargetCopies;
                }
                if (BldCounts.FindRef(K) >= TargetCopies)
                {
                    ++T.AIBuildIndex;
                    continue;
                }
                Want = K;
                break;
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

    // 2) Production weighted by EWW3AIStyle
    float WInf = 1.0f, WVeh = 1.0f, WArty = 1.0f, WAir = 1.0f, WNav = 1.0f;
    switch (T.AIStyle)
    {
    case EWW3AIStyle::TankRush:        WVeh = 3.0f; WInf = 0.6f; WArty = 0.7f; WAir = 0.6f; WNav = 0.4f; break;
    case EWW3AIStyle::Guerrilla:       WInf = 1.3f; WVeh = 1.0f; WArty = 0.8f; WAir = 0.5f; WNav = 0.4f; break;
    case EWW3AIStyle::ArtilleryTurtle: WArty = 2.5f; WVeh = 1.5f; WInf = 1.0f; WAir = 0.7f; WNav = 0.4f; break;
    case EWW3AIStyle::AirPower:        WAir = 3.5f; WVeh = 1.0f; WInf = 0.9f; WArty = 0.8f; WNav = 0.4f; break;
    case EWW3AIStyle::NavalCoastal:    WNav = 3.0f; WVeh = 1.2f; WInf = 1.0f; WArty = 1.2f; WAir = 0.8f; break;
    case EWW3AIStyle::Balanced:
    default: break;
    }

    const bool bAIUseHarv = Spec->Economy.bHarvestersEnabledInBattle || (MatchMode == EWW3MatchMode::Tutorial);
    for (AWW3Entity* B : Producers)
    {
        if (B->Queue.Num() > 0) continue;
        if (B->Def.Key == TEXT("hq"))
        {
            if (bAIUseHarv && CountUnits(TeamId, TEXT("harv")) < 1) TryQueueUnit(B, TEXT("harv"));
            else if (!Dozer) TryQueueUnit(B, TEXT("dozer"));
            continue;
        }
        TArray<TPair<FName, float>> WeightedOptions;
        float TotalWeight = 0.f;
        for (const FName& K : B->Def.Produces)
        {
            const FWW3EntityDef* U = F->Units.Find(K);
            if (!U || U->bNoAttack || U->bLeader || !U->bAllowedInBattle || U->Weapon.Damage <= 0.f) continue;
            if (U->GeneralRankGate > 0 && T.GeneralRank < U->GeneralRankGate) continue;
            float Wt = 1.0f;
            if (U->Category == EWW3Category::Aircraft)      Wt = WAir;
            else if (U->Category == EWW3Category::Naval)    Wt = WNav;
            else if (U->Cls == TEXT("arty") || U->Weapon.Type == TEXT("arty") || U->Weapon.Type == TEXT("rocket")) Wt = WArty;
            else if (U->Category == EWW3Category::Vehicle)  Wt = WVeh;
            else                                            Wt = WInf;
            if (AIWavePriority.Contains(K)) Wt *= 1.35f;
            WeightedOptions.Add(TPair<FName, float>(K, Wt));
            TotalWeight += Wt;
        }
        if (WeightedOptions.Num() == 0 || TotalWeight <= 0.f) continue;
        float Roll = SimRand01(W) * TotalWeight;
        FName Pick = WeightedOptions.Last().Key;
        for (const TPair<FName, float>& Opt : WeightedOptions)
        {
            Roll -= Opt.Value;
            if (Roll <= 0.f) { Pick = Opt.Key; break; }
        }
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
                const float Rx = SimRandRange(W, -900.f, 900.f);
                const float Ry = SimRandRange(W, -900.f, 900.f);
                E->OrderMove(HQ->GetActorLocation() + FVector(Rx, Ry, 0.f));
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
        // Prioritize capturing neutral/enemy territorial towns with up to 3 idle combat units
        if (TownSys && IdleCombat.Num() >= 1)
        {
            int32 TownCapSent = 0;
            for (AWW3Entity* E : IdleCombat)
            {
                if (TownCapSent >= 3) break;
                const FWW3TownRecord* BestTown = nullptr;
                float BestD2 = TNumericLimits<float>::Max();
                for (const FWW3TownRecord& TR : TownSys->GetTowns())
                {
                    if (TR.OwnerTeam == TeamId) continue;
                    const float D2 = FVector::DistSquared2D(E->GetActorLocation(), TR.Location);
                    if (D2 < BestD2) { BestD2 = D2; BestTown = &TR; }
                }
                if (BestTown)
                {
                    const float Rx = SimRandRange(W, -260.f, 260.f);
                    const float Ry = SimRandRange(W, -260.f, 260.f);
                    E->OrderMove(BestTown->Location + FVector(Rx, Ry, 0.f), true);
                    ++TownCapSent;
                }
            }
        }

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
                        const float Rx = SimRandRange(W, -220.f, 220.f);
                        const float Ry = SimRandRange(W, -220.f, 220.f);
                        E->OrderMove(Site->Location + FVector(Rx, Ry, 0.f), true);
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
                T.AIWaveSize = FMath::Min(DiffMaxWave[ClampedDiff], T.AIWaveSize + AIWaveInc);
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

    // 4) Intelligent AI unit special activations (drone carriers, aircraft carriers, EW jammers, submarines)
    for (AWW3Entity* SU : SpecialUnits)
    {
        if (!IsValid(SU) || !SU->IsAlive() || SU->SpecialCooldown > 0.f || SU->IsDisabled()) continue;
        const FVector SPos = SU->GetActorLocation();

        if (SU->Def.bEWJammer)
        {
            bool bHasEnemyNear = false;
            TArray<AWW3Entity*> Nearby;
            QueryEntitiesInRadius(SPos, 2600.f, Nearby);
            for (AWW3Entity* NE : Nearby)
            {
                if (IsValid(NE) && NE->IsAlive() && AreEnemies(TeamId, NE->Team) &&
                    (NE->Def.Category == EWW3Category::Aircraft || NE->Def.Category == EWW3Category::Vehicle || NE->IsBuilding()))
                {
                    bHasEnemyNear = true;
                    break;
                }
            }
            if (bHasEnemyNear)
            {
                SU->TryActivateUnitSpecial(SPos);
            }
        }
        else if (SU->Def.bSubmarine)
        {
            bool bHasEnemyNear = false;
            TArray<AWW3Entity*> Nearby;
            QueryEntitiesInRadius(SPos, 3200.f, Nearby);
            for (AWW3Entity* NE : Nearby)
            {
                if (IsValid(NE) && NE->IsAlive() && AreEnemies(TeamId, NE->Team))
                {
                    bHasEnemyNear = true;
                    break;
                }
            }
            if (bHasEnemyNear)
            {
                SU->TryActivateUnitSpecial(SPos);
            }
        }
        else if (SU->Def.bDroneCarrier || SU->Def.bAircraftCarrier)
        {
            if (SU->Def.bAircraftCarrier && SU->AirWingPips <= 0) continue;
            FVector TargetLoc = FVector::ZeroVector;
            bool bFoundTarget = false;
            if (AWW3Entity* CurTgt = SU->GetAttackTarget(); IsValid(CurTgt) && CurTgt->IsAlive() && AreEnemies(TeamId, CurTgt->Team))
            {
                TargetLoc = CurTgt->GetActorLocation();
                bFoundTarget = true;
            }
            else
            {
                float BestD2 = FMath::Square(22000.f);
                for (AWW3Entity* E : Entities)
                {
                    if (!IsValid(E) || !E->IsAlive() || !AreEnemies(TeamId, E->Team)) continue;
                    const float D2 = FVector::DistSquared2D(SPos, E->GetActorLocation());
                    if (D2 < BestD2)
                    {
                        BestD2 = D2;
                        TargetLoc = E->GetActorLocation();
                        bFoundTarget = true;
                    }
                }
                if (!bFoundTarget)
                {
                    if (AWW3Entity* EHQ = FindHQ(1 - TeamId))
                    {
                        TargetLoc = EHQ->GetActorLocation();
                        bFoundTarget = true;
                    }
                }
            }
            if (bFoundTarget)
            {
                SU->TryActivateUnitSpecial(TargetLoc);
            }
        }
    }
}

FString AWW3GameMode::GetActiveMapDisplayName() const
{
    if (bIsAuthoredMap && !ActiveAuthoredMapDisplayName.IsEmpty())
    {
        return ActiveAuthoredMapDisplayName;
    }
    return GetCurrentMap() ? GetCurrentMap()->Name : TEXT("Skirmish");
}

int32 AWW3GameMode::GetTeamPopCap(int32 /*TeamId*/) const
{
    const int32 ActivePlayerCount = (SelectedPlayerCountMode == 2) ? 8 : ((SelectedPlayerCountMode == 1) ? 4 : FMath::Max(2, Teams.Num()));
    return UWW3CuratedMapConfig::GetUnitCapForPlayerCount(ActivePlayerCount);
}

int32 AWW3GameMode::GetUnitPopCost(FName UnitKey, const FWW3EntityDef* Def) const
{
    if (Def && Def->IsBuilding())
    {
        return 0;
    }
    return UWW3CuratedMapConfig::ResolvePopCost(UnitKey, Def ? Def->Cls : NAME_None, Def ? Def->IsBuilding() : false);
}

int32 AWW3GameMode::GetTeamPopUsed(int32 TeamId, bool bIncludeQueued) const
{
    int32 Used = 0;
    for (const AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive() || E->Team != TeamId) continue;
        if (!E->IsBuilding())
        {
            Used += GetUnitPopCost(E->Def.Key, &E->Def);
        }
        else if (bIncludeQueued && E->Queue.Num() > 0)
        {
            const FWW3FactionDef* Fac = GetTeamFaction(TeamId);
            for (const FWW3ProductionItem& Item : E->Queue)
            {
                const FWW3EntityDef* QDef = Fac ? Fac->Units.Find(Item.UnitKey) : nullptr;
                Used += GetUnitPopCost(Item.UnitKey, QDef);
            }
        }
    }
    return Used;
}

const AWW3GameMode::FWW3AuthoredSectorMeta* AWW3GameMode::FindAuthoredSectorForTown(int32 TownId) const
{
    for (const FWW3AuthoredSectorMeta& Meta : AuthoredSectors)
    {
        if (Meta.TownId == TownId)
        {
            return &Meta;
        }
    }
    return nullptr;
}

bool AWW3GameMode::SetAuthoredSectorOwner(FName SectorId, int32 NewOwnerTeam)
{
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!TownSys || NewOwnerTeam < 0) return false;

    for (const FWW3AuthoredSectorMeta& Meta : AuthoredSectors)
    {
        if (Meta.SectorId != SectorId) continue;
        const FWW3TownRecord* Rec = TownSys->GetTown(Meta.TownId);
        if (!Rec) return false;
        if (Rec->OwnerTeam == NewOwnerTeam) return true;

        TArray<TPair<int32, FVector>> Capturers;
        Capturers.Emplace(NewOwnerTeam, Rec->Location);
        const int32 PrevAlerts = TacticalAlerts.Num();
        TownSys->TickTowns(10.f, Capturers);
        while (TacticalAlerts.Num() > PrevAlerts)
        {
            // PushTacticalAlert inserts at index 0, so trim newly-prepended setup alerts from the front
            TacticalAlerts.RemoveAt(0);
        }
        return true;
    }
    return false;
}

bool AWW3GameMode::DetectAndCacheAuthoredMap(TArray<AWW3PlayerStartMarker*>* OutMarkers)
{
    UWorld* W = GetWorld();
    TArray<AWW3PlayerStartMarker*> FoundMarkers;
    if (W)
    {
        for (TActorIterator<AWW3PlayerStartMarker> It(W); It; ++It)
        {
            if (IsValid(*It))
            {
                FoundMarkers.Add(*It);
            }
        }
    }
    FoundMarkers.Sort([](const AWW3PlayerStartMarker& A, const AWW3PlayerStartMarker& B)
    {
        return A.TeamIndex < B.TeamIndex;
    });

    bIsAuthoredMap = (FoundMarkers.Num() > 0);
    if (bIsAuthoredMap && W)
    {
        FWW3CuratedMapEntry CuratedMatch;
        const FString PackageName = W->GetOutermost() ? W->GetOutermost()->GetName() : W->GetMapName();
        if (UWW3CuratedMapConfig::FindCuratedMapByLevelPath(PackageName, CuratedMatch)
            || UWW3CuratedMapConfig::FindCuratedMapByLevelPath(W->GetMapName(), CuratedMatch))
        {
            ActiveAuthoredMapId = CuratedMatch.Id;
            ActiveAuthoredMapDisplayName = CuratedMatch.DisplayName.IsEmpty() ? CuratedMatch.Id.ToString() : CuratedMatch.DisplayName;
        }
        else
        {
            FString ShortName = FPackageName::GetShortName(UWorld::RemovePIEPrefix(W->GetMapName()));
            ShortName.RemoveFromStart(TEXT("L_"));
            ActiveAuthoredMapId = FName(*ShortName);
            ActiveAuthoredMapDisplayName = ShortName;
        }
    }
    else
    {
        ActiveAuthoredMapId = NAME_None;
        ActiveAuthoredMapDisplayName.Reset();
    }

    if (OutMarkers)
    {
        *OutMarkers = MoveTemp(FoundMarkers);
    }
    return bIsAuthoredMap;
}

void AWW3GameMode::RegisterAuthoredMapActors()
{
    UWorld* W = GetWorld();
    if (!W) return;

    AuthoredSectors.Reset();
    NoBuildVolumes.Reset();
    GarrisonRegistry.Reset();

    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>();

    if (TownSys)
    {
        if (TownOwnershipHandle.IsValid()) { TownSys->OnTownOwnershipChanged.Remove(TownOwnershipHandle); TownOwnershipHandle.Reset(); }
        if (TownUpgradeHandle.IsValid()) { TownSys->OnTownTierUpgraded.Remove(TownUpgradeHandle); TownUpgradeHandle.Reset(); }
        TownSys->ResetTowns();
        TownOwnershipHandle = TownSys->OnTownOwnershipChanged.AddUObject(this, &AWW3GameMode::HandleTownOwnershipChanged);
        TownUpgradeHandle   = TownSys->OnTownTierUpgraded.AddUObject(this, &AWW3GameMode::HandleTownTierUpgraded);
    }

    // 1. Sectors -> Town economy records + Territory supply road graph
    TArray<AWW3SectorVolume*> Sectors;
    for (TActorIterator<AWW3SectorVolume> It(W); It; ++It)
    {
        if (IsValid(*It)) Sectors.Add(*It);
    }
    Sectors.Sort([](const AWW3SectorVolume& A, const AWW3SectorVolume& B)
    {
        return A.SectorId.LexicalLess(B.SectorId);
    });

    TMap<FName, int32> SectorIdToRoadNode;
    for (AWW3SectorVolume* Sector : Sectors)
    {
        const FString Label = !Sector->DisplayName.IsEmpty()
            ? Sector->DisplayName
            : (!Sector->SectorId.IsNone() ? Sector->SectorId.ToString() : Sector->GetName());
        const FVector Loc = Sector->GetActorLocation();

        int32 TownId = INDEX_NONE;
        if (TownSys)
        {
            TownId = TownSys->RegisterTown(Label, Loc, Sector->InitialOwnerTeam, EWW3TownTier::Outpost, Sector);
        }

        if (Terr)
        {
            const int32 NodeId = Terr->AddRoadNode(Loc, Sector->InitialOwnerTeam >= 0, Sector->InitialOwnerTeam);
            if (!Sector->SectorId.IsNone())
            {
                SectorIdToRoadNode.Add(Sector->SectorId, NodeId);
            }
        }

        FWW3AuthoredSectorMeta Meta;
        Meta.TownId = TownId;
        Meta.SectorId = Sector->SectorId;
        Meta.ResourceType = Sector->ResourceType;
        Meta.ResourceValue = Sector->ResourceValue;
        Meta.SupplyRadiusUU = Sector->SupplyRadiusUU;
        Meta.bVictoryPoint = Sector->bVictoryPoint;
        Meta.SectorActor = Sector;
        AuthoredSectors.Add(Meta);
    }

    if (Terr)
    {
        for (const AWW3SectorVolume* Sector : Sectors)
        {
            const int32* NodeAPtr = SectorIdToRoadNode.Find(Sector->SectorId);
            if (!NodeAPtr) continue;
            for (const FName& NeighborId : Sector->NeighborSectorIds)
            {
                if (const int32* NodeBPtr = SectorIdToRoadNode.Find(NeighborId))
                {
                    if (*NodeAPtr != *NodeBPtr)
                    {
                        Terr->ConnectRoadNodes(*NodeAPtr, *NodeBPtr);
                    }
                }
            }
        }
    }

    // 2. Optional directional cover hints -> CombatSubsystem cover points
    int32 CoverPointCount = 0;
    if (Combat)
    {
        for (TActorIterator<AWW3CoverHint> It(W); It; ++It)
        {
            const AWW3CoverHint* Hint = *It;
            if (!IsValid(Hint)) continue;
            const FVector Center = Hint->GetActorLocation();
            const FVector Normal = Hint->GetCoverNormal();
            const FVector Tangent(-Normal.Y, Normal.X, 0.f);
            const int32 Samples = FMath::Clamp(FMath::RoundToInt(Hint->LengthUU / 160.f), 1, 7);
            for (int32 s = 0; s < Samples; ++s)
            {
                const float Alpha = (Samples == 1) ? 0.f : (static_cast<float>(s) / static_cast<float>(Samples - 1) - 0.5f);
                const FVector Pt = Center + Tangent * (Alpha * Hint->LengthUU);
                Combat->RegisterCoverPoint(Pt, Normal, Hint->CoverLevel);
                ++CoverPointCount;
                if (Hint->bBothSides)
                {
                    Combat->RegisterCoverPoint(Pt, -Normal, Hint->CoverLevel);
                    ++CoverPointCount;
                }
            }
        }
    }

    // 3. No-build volumes cached for ValidateBuildingPlacement
    for (TActorIterator<AWW3NoBuildVolume> It(W); It; ++It)
    {
        if (IsValid(*It)) NoBuildVolumes.Add(*It);
    }

    UE_LOG(LogTemp, Display, TEXT("WW3_AUTHORED_MAP_REGISTERED: Sectors=%d CoverPoints=%d NoBuildVolumes=%d"),
        AuthoredSectors.Num(), CoverPointCount, NoBuildVolumes.Num());
}

void AWW3GameMode::SpawnSymmetricTowns(const FVector& Base0, const FVector& Base1)
{
    UWorld* W = GetWorld();
    if (!W) return;
    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    if (!TownSys) return;

    if (TownOwnershipHandle.IsValid()) { TownSys->OnTownOwnershipChanged.Remove(TownOwnershipHandle); TownOwnershipHandle.Reset(); }
    if (TownUpgradeHandle.IsValid()) { TownSys->OnTownTierUpgraded.Remove(TownUpgradeHandle); TownUpgradeHandle.Reset(); }
    TownSys->ResetTowns();
    for (AWW3TownSectorActor* OldAct : TownActors) { if (IsValid(OldAct)) OldAct->Destroy(); }
    TownActors.Reset();

    TownOwnershipHandle = TownSys->OnTownOwnershipChanged.AddUObject(this, &AWW3GameMode::HandleTownOwnershipChanged);
    TownUpgradeHandle   = TownSys->OnTownTierUpgraded.AddUObject(this, &AWW3GameMode::HandleTownTierUpgraded);

    UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
    const FVector Mid = (Base0 + Base1) * 0.5f;

    struct FTownSpec
    {
        const TCHAR* Name;
        FVector Pos;
        int32 InitialOwner;
    };
    // 6 symmetric towns mirrored cleanly across (0,0)
    const FTownSpec Specs[6] = {
        { TEXT("West Home Outpost"),     Mid + FVector(-7200.f,     0.f, 0.f),  0 },
        { TEXT("East Home Outpost"),     Mid + FVector( 7200.f,     0.f, 0.f),  1 },
        { TEXT("North Bridgehead Town"), Mid + FVector(    0.f,  5200.f, 0.f), -1 },
        { TEXT("South Bridgehead Town"), Mid + FVector(    0.f, -5200.f, 0.f), -1 },
        { TEXT("West Midfield Town"),    Mid + FVector(-3400.f,  2200.f, 0.f), -1 },
        { TEXT("East Midfield Town"),    Mid + FVector( 3400.f, -2200.f, 0.f), -1 }
    };

    UStaticMesh* OutpostMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::Outpost), NAME_None);
    if (!OutpostMesh) OutpostMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_barr_me/b_barr_me/StaticMeshes/b_barr_me"), TEXT("Cube"));
    UStaticMesh* TownWingMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::LogisticsTown), NAME_None);
    if (!TownWingMesh) TownWingMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me"), TEXT("Cube"));
    UStaticMesh* FortMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::RegionalHub), NAME_None);
    if (!FortMesh) FortMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me"), TEXT("Cube"));

    FActorSpawnParameters SP;
    SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    for (int32 SpecIdx = 0; SpecIdx < 6; ++SpecIdx)
    {
        const FTownSpec& S = Specs[SpecIdx];
        const FString TownDisplayName = (ActiveOsmMapData.TownNames.IsValidIndex(SpecIdx) && !ActiveOsmMapData.TownNames[SpecIdx].IsEmpty())
            ? ActiveOsmMapData.TownNames[SpecIdx]
            : FString(S.Name);
        FVector SafePos = S.Pos;
        if (PathSys && PathSys->IsGridBuilt())
        {
            if (!PathSys->IsTraversable(SafePos, EWW3NavDomain::GroundVehicle))
            {
                SafePos = PathSys->ClampToNearestTraversable(SafePos, EWW3NavDomain::GroundVehicle, 24);
            }
            SafePos.Z = PathSys->SampleTerrainHeightZ(SafePos, false);
        }
        else
        {
            FHitResult Hit;
            FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3TownGround), true);
            if (W->LineTraceSingleByObjectType(Hit, FVector(SafePos.X, SafePos.Y, 5000.f), FVector(SafePos.X, SafePos.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), Q))
            {
                SafePos.Z = Hit.ImpactPoint.Z;
            }
        }

        AWW3TownSectorActor* TownAct = W->SpawnActor<AWW3TownSectorActor>(AWW3TownSectorActor::StaticClass(), SafePos, FRotator::ZeroRotator, SP);
        const int32 TownId = TownSys->RegisterTown(TownDisplayName, SafePos, S.InitialOwner, EWW3TownTier::Outpost, TownAct);
        if (TownAct)
        {
            TownAct->InitTown(TownId, TownDisplayName, OutpostMesh, TownWingMesh, FortMesh, PlaneMesh, BaseMaterial, GetTacticalRingMaterial());
            const FWW3FactionDef* OwnFac = (S.InitialOwner >= 0) ? GetTeamFaction(S.InitialOwner) : nullptr;
            TownAct->SyncTownVisuals(S.InitialOwner, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f),
                EWW3TownTier::Outpost, (S.InitialOwner >= 0) ? 1.f : 0.f, false, false);
            TownActors.Add(TownAct);
        }
    }
}

void AWW3GameMode::HandleTownOwnershipChanged(int32 TownId, int32 NewOwnerTeam, EWW3TownTier Tier)
{
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const FWW3TownRecord* Rec = TownSys ? TownSys->GetTown(TownId) : nullptr;
    if (!Rec) return;

    const FWW3FactionDef* OwnFac = (NewOwnerTeam >= 0) ? GetTeamFaction(NewOwnerTeam) : nullptr;
    if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(Rec->TownActor.Get()))
    {
        Act->SyncTownVisuals(NewOwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f),
            Tier, Rec->CaptureProgress, Rec->bUpgrading, Rec->bRazed);
    }

    if (NewOwnerTeam >= 0)
    {
        AwardGeneralXP(NewOwnerTeam, 120, 10.f);
    }

    if (MatchTime >= 5.0f)
    {
        if (NewOwnerTeam == 0)
        {
            PushTacticalAlert(TEXT("TOWN CAPTURED"), Rec->DisplayName, Rec->Location, FLinearColor(0.24f, 0.94f, 0.44f, 1.f), 9.f);
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->PlayUISFX(TEXT("capture"), 0.80f);
                Aud->PlayBarkByName(PlayerFaction, TEXT("town_taken"), Rec->Location, -1, 0.90f);
            }
        }
        else if (NewOwnerTeam > 0)
        {
            PushTacticalAlert(TEXT("TOWN LOST TO ENEMY"), Rec->DisplayName, Rec->Location, FLinearColor(0.98f, 0.24f, 0.18f, 1.f), 9.f);
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->PlayUISFX(TEXT("alert"), 0.72f);
                Aud->PlayBarkByName(PlayerFaction, TEXT("town_lost"), Rec->Location, -1, 0.90f);
            }
        }
        else
        {
            PushTacticalAlert(TEXT("TOWN NEUTRALIZED"), Rec->DisplayName, Rec->Location, FLinearColor(0.95f, 0.78f, 0.24f, 1.f), 8.f);
        }
    }

    for (int32 i = 0; i < Teams.Num(); ++i)
    {
        SyncTeamTechAndTownState(i);
    }
    SyncWorldFlagpoleNations();
}

void AWW3GameMode::HandleTownTierUpgraded(int32 TownId, int32 OwnerTeam, EWW3TownTier NewTier)
{
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const FWW3TownRecord* Rec = TownSys ? TownSys->GetTown(TownId) : nullptr;
    if (!Rec) return;

    const FWW3FactionDef* OwnFac = (OwnerTeam >= 0) ? GetTeamFaction(OwnerTeam) : nullptr;
    if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(Rec->TownActor.Get()))
    {
        Act->SyncTownVisuals(OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f),
            NewTier, Rec->CaptureProgress, Rec->bUpgrading, Rec->bRazed);
    }

    if (OwnerTeam >= 0)
    {
        AwardGeneralXP(OwnerTeam, 120, 12.f);
        SyncTeamTechAndTownState(OwnerTeam);
    }

    const FString TierStr = (NewTier == EWW3TownTier::RegionalHub) ? TEXT("TIER 3 REGIONAL HUB (+$48/s)") : TEXT("TIER 2 LOGISTICS TOWN (+$30/s)");
    PushTacticalAlert(FString::Printf(TEXT("%s UPGRADED"), *Rec->DisplayName.ToUpper()), TierStr, Rec->Location,
        OwnFac ? OwnFac->Color : FLinearColor(0.32f, 0.88f, 0.96f, 1.f), 9.f);
}

void AWW3GameMode::SyncTeamTechAndTownState(int32 TeamId)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return;
    UWorld* W = GetWorld();
    if (UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr)
    {
        T->TownsOwned = TownSys->GetTeamTownCount(TeamId);
        T->HighestTownTier = static_cast<int32>(TownSys->GetTeamHighestTownTier(TeamId));
    }
    if (UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr)
    {
        T->TechTier = TechSys->GetTeamTechTier(TeamId);
        T->GeneralPoints = TechSys->GetGeneralPoints(TeamId);
        T->GeneralRank = TechSys->GetGeneralRank(TeamId);
        T->ActiveMods = TechSys->GetTeamModifiers(TeamId);
        T->bTechHeavyGround = TechSys->HasTechHeavyGround(TeamId);
        T->bTechAirFire = TechSys->HasTechAirFire(TeamId);
        T->bTechTotalWar = (T->TechTier >= 3);
        T->Momentum = TechSys->GetMomentum(TeamId);
        T->MomentumSurgeTimer = TechSys->GetMomentumSurgeRemaining(TeamId);
    }
}

bool AWW3GameMode::TryUpgradeTownWithReason(int32 TeamId, int32 TownId, FString* OutReason)
{
    FWW3TeamState* T = GetTeam(TeamId);
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!T || !TownSys)
    {
        if (OutReason) *OutReason = TEXT("Town economy unavailable");
        return false;
    }

    FString Reason;
    const bool bOk = TownSys->TryStartTownUpgrade(TeamId, TownId, T->Funds, Reason);
    if (OutReason) *OutReason = Reason;
    if (bOk)
    {
        if (const FWW3TownRecord* Rec = TownSys->GetTown(TownId))
        {
            if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(Rec->TownActor.Get()))
            {
                const FWW3FactionDef* OwnFac = GetTeamFaction(TeamId);
                Act->SyncTownVisuals(Rec->OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor::White,
                    Rec->Tier, Rec->CaptureProgress, Rec->bUpgrading, Rec->bRazed);
            }
            if (TeamId == 0)
            {
                PushTacticalAlert(TEXT("TOWN UPGRADE STARTED"), Rec->DisplayName, Rec->Location, FLinearColor(0.32f, 0.88f, 0.98f, 1.f), 6.f);
            }
        }
        SyncTeamTechAndTownState(TeamId);
    }
    return bOk;
}

bool AWW3GameMode::TryUpgradeTown(int32 TeamId, int32 TownId)
{
    return TryUpgradeTownWithReason(TeamId, TownId, nullptr);
}

int32 AWW3GameMode::FindTownAtWorldLocation(const FVector& WorldLoc, float MaxRadiusUU) const
{
    UWorld* W = GetWorld();
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    return TownSys ? TownSys->FindTownNear(WorldLoc, MaxRadiusUU) : INDEX_NONE;
}

void AWW3GameMode::RunWave2SelfTest()
{
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;

    const bool bFactions22 = (Factions.Num() == 22) && !Factions.Contains(TEXT("EU"));
    const bool bTowns6 = (TownSys != nullptr && TownSys->GetTowns().Num() == 6 && TownActors.Num() == 6);

    bool bTier3BlockedAtT1 = false;
    bool bJump1To3Blocked = false;
    bool bTownUpgradeIncreasedInc = false;
    bool bSeqTech123 = false;
    bool bPerksSpentGP = false;

    float IncomeBefore = 0.f;
    float IncomeAfter = 0.f;
    int32 GPBefore = 0;
    int32 GPAfter = 0;

    if (Teams.IsValidIndex(0) && TownSys && TechSys)
    {
        FWW3TeamState& T0 = Teams[0];
        T0.Funds = 25000.f;
        SyncTeamTechAndTownState(0);

        // 1) Verify TryQueueUnit rejects Tier 3 super_tank while at Tech Tier 1
        AWW3Entity* TestFactory = nullptr;
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && E->Team == 0 && E->IsBuilding() && E->Def.Key == TEXT("factory"))
            {
                TestFactory = E;
                break;
            }
        }
        if (!TestFactory)
        {
            TestFactory = SpawnEntity(0, TEXT("factory"), true, FVector(-9500.f, 1800.f, 0.f), true, 0.f);
        }
        if (TestFactory)
        {
            FString RejectMsg;
            bTier3BlockedAtT1 = !TryQueueUnit(TestFactory, TEXT("super_tank"), &RejectMsg);
        }

        // 2) Verify jumping directly from Tech Tier 1 -> Tier 3 is strictly rejected
        FString JumpReason;
        bJump1To3Blocked = !TechSys->TryUnlockTechTier(0, 3, true, 1, T0.Funds, JumpReason);

        // 3) Verify Town T1 -> T2 upgrade succeeds and increases town income
        int32 HomeTownId = INDEX_NONE;
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (TR.OwnerTeam == 0 && TR.Tier == EWW3TownTier::Outpost)
            {
                HomeTownId = TR.TownId;
                break;
            }
        }
        IncomeBefore = TownSys->GetTeamTownIncomePerSec(0);
        if (HomeTownId != INDEX_NONE && TryUpgradeTown(0, HomeTownId))
        {
            const TArray<TPair<int32, FVector>> NoCapturers;
            TownSys->TickTowns(UWW3TownEconomySubsystem::UpgradeTimeT1ToT2 + 1.f, NoCapturers);
            IncomeAfter = TownSys->GetTeamTownIncomePerSec(0);
            bTownUpgradeIncreasedInc = (IncomeAfter > IncomeBefore) && (TownSys->GetTeamTownCountAtOrAboveTier(0, EWW3TownTier::LogisticsTown) >= 1);
        }

        // 4) Verify sequential Tech Tier 1 -> 2 -> 3 unlock works (and unlocks Tier 3 super_tank!)
        FString T2Msg, T3Msg, AcceptMsg;
        const bool bUnlockedT2 = TryUnlockTechTier(0, 0, &T2Msg) && (TechSys->GetTeamTechTier(0) == 2);
        bool bUpgradedT3Town = false;
        if (HomeTownId != INDEX_NONE && TryUpgradeTown(0, HomeTownId))
        {
            const TArray<TPair<int32, FVector>> NoCapturers;
            TownSys->TickTowns(UWW3TownEconomySubsystem::UpgradeTimeT2ToT3 + 1.f, NoCapturers);
            bUpgradedT3Town = (TownSys->GetTeamTownCountAtOrAboveTier(0, EWW3TownTier::RegionalHub) >= 1);
        }
        const bool bUnlockedT3 = bUnlockedT2 && bUpgradedT3Town && TryUnlockTechTier(0, 2, &T3Msg) && (TechSys->GetTeamTechTier(0) == 3);
        const bool bTier3AllowedAtT3 = bUnlockedT3 && TestFactory && TryQueueUnit(TestFactory, TEXT("super_tank"), &AcceptMsg);
        bSeqTech123 = bUnlockedT2 && bUnlockedT3 && bTier3AllowedAtT3;

        // 5) Verify unlocking & executing asymmetric perks spends GeneralPoints cleanly
        AwardGeneralXP(0, 4000, 0.f);
        SyncTeamTechAndTownState(0);
        GPBefore = TechSys->GetGeneralPoints(0);
        const bool bPerkPassiveOk = TryUnlockOrActivateCommanderPerk(0, EWW3CommanderPerkId::CashBounty15Pct, FVector::ZeroVector);
        const bool bPerkActiveOk  = TryUnlockOrActivateCommanderPerk(0, EWW3CommanderPerkId::OrbitalReconScan, FVector::ZeroVector);
        SyncTeamTechAndTownState(0);
        GPAfter = TechSys->GetGeneralPoints(0);
        bPerksSpentGP = bPerkPassiveOk && bPerkActiveOk && (GPAfter < GPBefore)
            && TechSys->HasPerk(0, EWW3CommanderPerkId::CashBounty15Pct)
            && TechSys->HasPerk(0, EWW3CommanderPerkId::OrbitalReconScan)
            && (Teams[0].ActiveMods.CashBountyRate > 0.f)
            && (ReconScanZones.Num() > 0);
    }

    const bool bPass = bFactions22 && bTowns6 && bTier3BlockedAtT1 && bJump1To3Blocked && bTownUpgradeIncreasedInc && bSeqTech123 && bPerksSpentGP;
    UE_LOG(LogTemp, Display, TEXT("WW3_WAVE2_VERIFY=%s Factions=%d Towns=%d T3Blocked=%d Jump1To3Blocked=%d TownInc=%.1f->%.1f SeqTech=%d PerksGP=%d->%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        Factions.Num(), TownActors.Num(),
        bTier3BlockedAtT1 ? 1 : 0, bJump1To3Blocked ? 1 : 0,
        IncomeBefore, IncomeAfter,
        bSeqTech123 ? 1 : 0, GPBefore, GPAfter);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"factions_count\": %d,\n  \"eu_excluded\": %s,\n  \"towns_spawned\": %d,\n  \"tier3_rejected_at_tier1\": %s,\n  \"jump_1_to_3_rejected\": %s,\n  \"town_income_before\": %.2f,\n  \"town_income_after\": %.2f,\n  \"town_upgrade_increased_income\": %s,\n  \"sequential_tech_1_2_3_ok\": %s,\n  \"gp_before\": %d,\n  \"gp_after\": %d,\n  \"perks_spent_gp_and_executed\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        Factions.Num(),
        !Factions.Contains(TEXT("EU")) ? TEXT("true") : TEXT("false"),
        TownActors.Num(),
        bTier3BlockedAtT1 ? TEXT("true") : TEXT("false"),
        bJump1To3Blocked ? TEXT("true") : TEXT("false"),
        IncomeBefore, IncomeAfter,
        bTownUpgradeIncreasedInc ? TEXT("true") : TEXT("false"),
        bSeqTech123 ? TEXT("true") : TEXT("false"),
        GPBefore, GPAfter,
        bPerksSpentGP ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_Wave2Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RunWave3SelfTest()
{
    UWorld* W = GetWorld();
    UWW3CommandRouterSubsystem* Router = W ? W->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr;
    UWW3MassBattleSubsystem* MassSys = W ? W->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;

    bool bRouterGroupsAndTabOk = false;
    bool bWaypointsAndForceFireOk = false;
    bool bPlacementValidationOk = false;
    bool bDeferredStrikeZeroFrame0Ok = false;
    bool bCrossCombatBridgeOk = false;

    int32 AirborneProjectilesAfterStrike = 0;
    float StrikeTargetHPBefore = 0.f;
    float StrikeTargetHPFrame0 = 0.f;

    // 1) CommandRouterSubsystem: 0..9 Control Groups + Tab Subgroup cycling across mixed Mass + Entity handles
    if (Router)
    {
        Router->ResetSession();
        FWW3UnitHandle HMass1; HMass1.DeterministicId = 101u; HMass1.Kind = EWW3SimEntityKind::MassUnit; HMass1.Domain = EWW3UnitDomain::Ground; HMass1.TeamId = 0;
        FWW3UnitHandle HMass2; HMass2.DeterministicId = 102u; HMass2.Kind = EWW3SimEntityKind::MassUnit; HMass2.Domain = EWW3UnitDomain::Infantry; HMass2.TeamId = 0;
        FWW3UnitHandle HEnt1;  HEnt1.DeterministicId  = 1000010u; HEnt1.Kind = EWW3SimEntityKind::Building; HEnt1.Domain = EWW3UnitDomain::Structure; HEnt1.TeamId = 0;

        TArray<FWW3UnitHandle> Mixed = { HMass1, HMass2, HEnt1 };
        TArray<FName> Types = { TEXT("tank"), TEXT("inf"), TEXT("barr") };
        Router->SetSelection(Mixed, Types);
        Router->AssignControlGroup(1, false);
        Router->AssignControlGroup(9, false);

        TArray<FWW3UnitHandle> Recalled1, Recalled9;
        const bool bRec1 = Router->RecallControlGroup(1, Recalled1) && Recalled1.Num() == 3;
        const bool bRec9 = Router->RecallControlGroup(9, Recalled9) && Recalled9.Num() == 3;

        const int32 SubCount = Router->GetDistinctSubgroupCount();
        const FName SubA = Router->GetActiveSubgroupKey();
        const FName SubB = Router->CycleActiveSubgroup();
        const FName SubC = Router->CycleActiveSubgroup();
        bRouterGroupsAndTabOk = bRec1 && bRec9 && (SubCount == 3) && (SubA != SubB) && (SubB != SubC);
    }

    // 2) Multi-Waypoint queue (3 waypoints) & OrderForceFireGround on AWW3Entity
    AWW3Entity* HQ0 = FindHQ(0);
    const FVector Base0Pos = HQ0 ? HQ0->GetActorLocation() : FVector(-11000.f, 0.f, 0.f);
    if (AWW3Entity* TestUnit = SpawnEntity(0, TEXT("tank"), false, Base0Pos + FVector(1200.f, 600.f, 0.f), true, 0.f))
    {
        TestUnit->OrderStop();
        TestUnit->QueueWaypointOrder(EWW3MassOrderType::Move, Base0Pos + FVector(1800.f, 600.f, 0.f));
        TestUnit->QueueWaypointOrder(EWW3MassOrderType::AttackMove, Base0Pos + FVector(2400.f, 900.f, 0.f));
        TestUnit->QueueWaypointOrder(EWW3MassOrderType::Move, Base0Pos + FVector(3000.f, 600.f, 0.f));
        const bool bWPOk = TestUnit->HasMoveOrder() && (TestUnit->GetWaypointQueue().Num() == 2);

        const FVector FFPos = Base0Pos + FVector(2000.f, 600.f, 0.f);
        TestUnit->OrderForceFireGround(FFPos);
        const bool bFFOk = TestUnit->bForceFireGround && (FVector::Dist2D(TestUnit->ForceFireLocation, FFPos) < 5.f) && TestUnit->GetWaypointQueue().IsEmpty();
        bWaypointsAndForceFireOk = bWPOk && bFFOk;
    }

    // 3) Unified ValidateBuildingPlacement: reject OOB, reject overlap, reject water/untraversable, accept valid dry base spot
    {
        const FWW3FactionDef* F0 = GetTeamFaction(0);
        FName TestBldKey = TEXT("barr");
        if (F0 && !F0->Buildings.Contains(TestBldKey) && F0->Buildings.Num() > 0)
        {
            for (const auto& KV : F0->Buildings) { TestBldKey = KV.Key; break; }
        }
        FString Reason;
        const bool bRejectOOB = !ValidateBuildingPlacement(0, TestBldKey, FVector(99999.f, 0.f, 0.f), 0.f, Reason);
        const bool bRejectOverlap = HQ0 ? !ValidateBuildingPlacement(0, TestBldKey, HQ0->GetActorLocation(), 0.f, Reason) : true;

        bool bRejectWaterOrBlocked = false;
        if (PathSys && PathSys->IsGridBuilt())
        {
            FVector BadSpot(0.f, 0.f, 0.f);
            bool bFoundBad = false;
            for (float X = -12000.f; X <= 12000.f && !bFoundBad; X += 600.f)
            {
                for (float Y = -8000.f; Y <= 8000.f && !bFoundBad; Y += 600.f)
                {
                    const FVector Probe(X, Y, 0.f);
                    if (!PathSys->IsTraversable(Probe, EWW3NavDomain::GroundVehicle)
                        || PathSys->SampleTerrainHeightZ(Probe, false) < -25.f)
                    {
                        BadSpot = Probe;
                        bFoundBad = true;
                    }
                }
            }
            bRejectWaterOrBlocked = bFoundBad
                ? !ValidateBuildingPlacement(0, TestBldKey, BadSpot, 0.f, Reason)
                : !ValidateBuildingPlacement(0, TestBldKey, FVector(0.f, -15950.f, 0.f), 0.f, Reason);
        }
        else
        {
            bRejectWaterOrBlocked = !ValidateBuildingPlacement(0, TestBldKey, FVector(0.f, -15950.f, 0.f), 0.f, Reason);
        }

        bool bAcceptValidSpot = false;
        for (int32 Ring = 0; Ring < 5 && !bAcceptValidSpot; ++Ring)
        {
            const float Dist = 1400.f + Ring * 350.f;
            for (int32 k = 0; k < 16 && !bAcceptValidSpot; ++k)
            {
                const float Ang = (2.f * PI * static_cast<float>(k)) / 16.f;
                const FVector Cand(
                    FMath::RoundToFloat((static_cast<float>(Base0Pos.X) + FMath::Cos(Ang) * Dist) / 100.f) * 100.f,
                    FMath::RoundToFloat((static_cast<float>(Base0Pos.Y) + FMath::Sin(Ang) * Dist) / 100.f) * 100.f,
                    0.f);
                if (ValidateBuildingPlacement(0, TestBldKey, Cand, 45.f, Reason))
                {
                    bAcceptValidSpot = true;
                }
            }
        }
        bPlacementValidationOk = bRejectOOB && bRejectOverlap && bRejectWaterOrBlocked && bAcceptValidSpot;
    }

    // 4) Deferred ballistic strike deals ZERO damage on Frame 0 and spawns live airborne AWW3ProjectileActors!
    if (W && Teams.IsValidIndex(0))
    {
        const FVector StrikePos = Base0Pos + FVector(3800.f, -1200.f, 0.f);
        if (AWW3Entity* TargetTank = SpawnEntity(1, TEXT("tank"), false, StrikePos, true, 180.f))
        {
            StrikeTargetHPBefore = TargetTank->Health;
            int32 ProjBefore = 0;
            for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It) { if (IsValid(*It)) ++ProjBefore; }

            Teams[0].GeneralPowerCooldown = 0.f;
            FString GPMsg;
            const bool bLaunched = TryUseGeneralPower(0, StrikePos, &GPMsg);
            StrikeTargetHPFrame0 = TargetTank->Health;

            // Advance staggered salvo launcher queue (without ticking projectiles to impact) so all staggered shells launch airborne
            for (int32 SalvoStep = 0; SalvoStep < 14 && !PendingSalvoShots.IsEmpty(); ++SalvoStep)
            {
                TickPendingSalvos(0.25f);
            }

            int32 ProjAfter = 0;
            for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It) { if (IsValid(*It)) ++ProjAfter; }
            AirborneProjectilesAfterStrike = ProjAfter - ProjBefore;

            bDeferredStrikeZeroFrame0Ok = bLaunched
                && TargetTank->IsAlive()
                && FMath::IsNearlyEqual(StrikeTargetHPFrame0, StrikeTargetHPBefore, 0.01f)
                && (AirborneProjectilesAfterStrike >= 8);
        }
    }

    // 5) Cross-combat Mass <-> Entity bridge (SetExternalStructureTargets + FindNearestEnemyMassUnit + ApplyExternalDamageInRadius)
    if (MassSys)
    {
        const FVector MassPos = Base0Pos + FVector(2600.f, 1400.f, 0.f);
        const uint32 SpawnedMassId = MassSys->SpawnMassUnit(
            1, EnemyFaction, TEXT("tank"), EWW3MassUnitClass::HeavyArmor,
            MassPos, 180.f, 180.f, 18.f, 2200.f, 400.f, 1.0f, 16, 2, 2, 0.f);

        SyncMassExternalCombatBridge(MassSys);
        MassSys->ExecuteDeterministicTick(0.05f);

        uint32 FoundMassId = 0;
        FVector FoundMassPos = FVector::ZeroVector;
        const bool bFoundEnemyMass = MassSys->FindNearestEnemyMassUnit(MassPos + FVector(-600.f, 0.f, 0.f), 0, 1800.f, FoundMassId, FoundMassPos);
        const int32 Team1Before = MassSys->GetAliveCount(1);
        MassSys->ApplyExternalDamageInRadius(MassPos, 650.f, 500.f, 0, 3);
        MassSys->ExecuteDeterministicTick(0.05f);
        const int32 Team1After = MassSys->GetAliveCount(1);

        bCrossCombatBridgeOk = (SpawnedMassId != 0) && bFoundEnemyMass && (FoundMassId != 0) && (Team1After < Team1Before);
    }

    const bool bPass = bRouterGroupsAndTabOk && bWaypointsAndForceFireOk && bPlacementValidationOk && bDeferredStrikeZeroFrame0Ok && bCrossCombatBridgeOk;
    UE_LOG(LogTemp, Display, TEXT("WW3_WAVE3_VERIFY=%s Router=%d WaypointFF=%d Placement=%d DeferredStrike=%d (Proj=%d HP=%.1f->%.1f) CrossCombat=%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bRouterGroupsAndTabOk ? 1 : 0,
        bWaypointsAndForceFireOk ? 1 : 0,
        bPlacementValidationOk ? 1 : 0,
        bDeferredStrikeZeroFrame0Ok ? 1 : 0,
        AirborneProjectilesAfterStrike, StrikeTargetHPBefore, StrikeTargetHPFrame0,
        bCrossCombatBridgeOk ? 1 : 0);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"router_groups_and_tab_ok\": %s,\n  \"waypoints_and_force_fire_ok\": %s,\n  \"placement_validation_ok\": %s,\n  \"deferred_strike_zero_frame0_ok\": %s,\n  \"airborne_projectiles_launched\": %d,\n  \"strike_target_hp_before\": %.2f,\n  \"strike_target_hp_frame0\": %.2f,\n  \"cross_combat_bridge_ok\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bRouterGroupsAndTabOk ? TEXT("true") : TEXT("false"),
        bWaypointsAndForceFireOk ? TEXT("true") : TEXT("false"),
        bPlacementValidationOk ? TEXT("true") : TEXT("false"),
        bDeferredStrikeZeroFrame0Ok ? TEXT("true") : TEXT("false"),
        AirborneProjectilesAfterStrike,
        StrikeTargetHPBefore,
        StrikeTargetHPFrame0,
        bCrossCombatBridgeOk ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_Wave3Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RunWave4SelfTest()
{
    UWorld* W = GetWorld();

    // 1) CoH Unit-to-Building Metric Proportions (FWW3ScaleTable)
    const float MbtCm        = FWW3ScaleTable::ResolveVehicleSizeCm(TEXT("tank"), TEXT("tank"), 12.f);
    const float BarracksCm   = FWW3ScaleTable::ResolveBuildingSizeCm(TEXT("barracks"), 60.f);
    const float WarFactoryCm = FWW3ScaleTable::ResolveBuildingSizeCm(TEXT("factory"), 60.f);
    const float HqCm         = FWW3ScaleTable::ResolveBuildingSizeCm(TEXT("hq"), 118.f);
    const float DroneCm      = FWW3ScaleTable::ResolveAircraftSizeCm(TEXT("drone"));
    const float OilDerrickCm = FWW3ScaleTable::ResolveCapturableSizeCm(EWW3CapturableKind::OilDerrick);

    const float BarracksRatio   = (MbtCm > 0.f) ? (BarracksCm / MbtCm) : 0.f;
    const float WarFactoryRatio = (MbtCm > 0.f) ? (WarFactoryCm / MbtCm) : 0.f;
    const float HqRatio         = (MbtCm > 0.f) ? (HqCm / MbtCm) : 0.f;

    const bool bProportionsOk = (MbtCm > 0.f)
        && (BarracksCm >= 2.0f * MbtCm)
        && (WarFactoryCm >= 2.7f * MbtCm)
        && (HqCm >= 3.0f * MbtCm)
        && (DroneCm <= 250.f)
        && (OilDerrickCm >= 1000.f);

    // 2) Native Niagara VFX Subsystem
    UWW3VFXSubsystem* VfxSys = W ? W->GetSubsystem<UWW3VFXSubsystem>() : nullptr;
    if (VfxSys && VfxSys->GetLoadedSystemCount() == 0)
    {
        VfxSys->PreloadNiagaraSystems();
    }
    const int32 VfxLoadedCount = VfxSys ? VfxSys->GetLoadedSystemCount() : 0;
    const bool bHasExplosionNiagara = VfxSys ? VfxSys->HasExplosionNiagara() : false;
    const bool bVfxOk = (VfxLoadedCount >= 5) && bHasExplosionNiagara;

    // 3) Multi-Theater Terrain Profiles & Disk Assets (FuldaGap + SalangPass)
    auto LoadTerrainMeshChecked = [](const FString& AssetPath) -> UStaticMesh*
    {
        if (AssetPath.IsEmpty()) return nullptr;
        UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *(AssetPath + TEXT(".") + FPackageName::GetShortName(AssetPath)), nullptr, LOAD_NoWarn | LOAD_Quiet);
        if (!Mesh)
        {
            Mesh = LoadObject<UStaticMesh>(nullptr, *AssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return Mesh;
    };

    const FWW3TheaterTerrainProfile Fulda = FWW3TheaterTerrainProfile::ResolveForMap(TEXT("fulda"), TEXT("temperate"), false);
    UStaticMesh* FuldaMesh = LoadTerrainMeshChecked(Fulda.TerrainMeshAssetPath);
    const bool bFuldaOk = (Fulda.TheaterArchetype == TEXT("FuldaGap")) && !Fulda.bHasSeaChannel && (FuldaMesh != nullptr);

    const FWW3TheaterTerrainProfile Salang = FWW3TheaterTerrainProfile::ResolveForMap(TEXT("salang"), TEXT("mountain"), false);
    UStaticMesh* SalangMesh = LoadTerrainMeshChecked(Salang.TerrainMeshAssetPath);
    const bool bSalangOk = (Salang.TheaterArchetype == TEXT("SalangPass")) && !Salang.bHasSeaChannel && (SalangMesh != nullptr);

    // 4) Unified Lighting, SkyLight Real-Time Capture & Bounded Histogram Night Exposure
    ASkyLight* CheckSky = SkyLightActor.Get();
    if (!CheckSky && W)
    {
        for (TActorIterator<ASkyLight> It(W); It; ++It) { CheckSky = *It; break; }
    }
    USkyLightComponent* SLC = CheckSky ? CheckSky->GetLightComponent() : nullptr;
    const bool bSkyLightRealTimeCapture = (SLC != nullptr) && SLC->bRealTimeCapture;

    const FWW3LightingPreset NightPreset = FWW3LightingPreset::ForTimeAndWeather(TEXT("night"), TEXT("clear"));
    const bool bNightHistogramBounded = (NightPreset.MinEV100 < 0.f) && (NightPreset.MaxEV100 > NightPreset.MinEV100) && NightPreset.bSkyLightRealTimeCapture;

    APostProcessVolume* CheckPPV = MasterPPVActor.Get();
    if (!CheckPPV && W)
    {
        for (TActorIterator<APostProcessVolume> It(W); It; ++It)
        {
            if (!CheckPPV || It->bUnbound) CheckPPV = *It;
            FString Lbl = It->GetName();
#if WITH_EDITOR
            Lbl += TEXT(" ") + It->GetActorLabel();
#endif
            if (Lbl.Contains(TEXT("WW3_Master_PostProcessVolume"))) { CheckPPV = *It; break; }
        }
    }
    const bool bPpvHistogramOk = !CheckPPV || (CheckPPV->Settings.bOverride_AutoExposureMethod && CheckPPV->Settings.AutoExposureMethod == EAutoExposureMethod::AEM_Histogram);
    const bool bLightingOk = bSkyLightRealTimeCapture && bNightHistogramBounded && bPpvHistogramOk;

    const bool bPass = bProportionsOk && bVfxOk && bFuldaOk && bSalangOk && bLightingOk;
    UE_LOG(LogTemp, Display, TEXT("WW3_WAVE4_VERIFY=%s Proportions=%d (Barracks=%.2fx Factory=%.2fx HQ=%.2fx Drone=%.0f Oil=%.0f) VFX=%d (Loaded=%d HasExp=%d) Fulda=%d Salang=%d Lighting=%d (SkyRT=%d NightMinEV=%.2f PPVHist=%d)"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bProportionsOk ? 1 : 0, BarracksRatio, WarFactoryRatio, HqRatio, DroneCm, OilDerrickCm,
        bVfxOk ? 1 : 0, VfxLoadedCount, bHasExplosionNiagara ? 1 : 0,
        bFuldaOk ? 1 : 0, bSalangOk ? 1 : 0,
        bLightingOk ? 1 : 0, bSkyLightRealTimeCapture ? 1 : 0, NightPreset.MinEV100, bPpvHistogramOk ? 1 : 0);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"proportions_ok\": %s,\n  \"barracks_to_mbt_ratio\": %.3f,\n  \"war_factory_to_mbt_ratio\": %.3f,\n  \"hq_to_mbt_ratio\": %.3f,\n  \"drone_span_cm\": %.1f,\n  \"oil_derrick_cm\": %.1f,\n  \"vfx_ok\": %s,\n  \"vfx_loaded_systems\": %d,\n  \"has_explosion_niagara\": %s,\n  \"fulda_terrain_ok\": %s,\n  \"salang_terrain_ok\": %s,\n  \"lighting_ok\": %s,\n  \"skylight_realtime_capture\": %s,\n  \"night_min_ev100\": %.2f,\n  \"night_max_ev100\": %.2f,\n  \"ppv_histogram_ok\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bProportionsOk ? TEXT("true") : TEXT("false"),
        BarracksRatio, WarFactoryRatio, HqRatio, DroneCm, OilDerrickCm,
        bVfxOk ? TEXT("true") : TEXT("false"),
        VfxLoadedCount,
        bHasExplosionNiagara ? TEXT("true") : TEXT("false"),
        bFuldaOk ? TEXT("true") : TEXT("false"),
        bSalangOk ? TEXT("true") : TEXT("false"),
        bLightingOk ? TEXT("true") : TEXT("false"),
        bSkyLightRealTimeCapture ? TEXT("true") : TEXT("false"),
        NightPreset.MinEV100, NightPreset.MaxEV100,
        bPpvHistogramOk ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_Wave4Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RunWave5SelfTest()
{
    UWorld* W = GetWorld();

    // 1) Zero-Overlap Architectural Bloc Buildings: 4 representative blocs x 15 building keys = 60/60
    static const FName RepFactions[4] = {
        FName(TEXT("US")), FName(TEXT("RU")), FName(TEXT("IR")), FName(TEXT("JP"))
    };
    static const FName BuildingKeys[15] = {
        FName(TEXT("hq")), FName(TEXT("barracks")), FName(TEXT("factory")), FName(TEXT("gen")),
        FName(TEXT("airfield")), FName(TEXT("turret")), FName(TEXT("sam")), FName(TEXT("uplink")),
        FName(TEXT("radio")), FName(TEXT("depot")), FName(TEXT("econ")), FName(TEXT("shipyard")),
        FName(TEXT("coast")), FName(TEXT("tunnel")), FName(TEXT("fort"))
    };
    int32 BlocBuildingsLoaded = 0;
    TSet<FString> UniqueBuildingPaths;
    TSet<UStaticMesh*> UniqueBuildingMeshes;
    for (const FName& FK : RepFactions)
    {
        for (const FName& BK : BuildingKeys)
        {
            const FString PkgPath = FWW3FactionVisualRegistry::ResolveBuildingMeshPath(FK, BK);
            UniqueBuildingPaths.Add(PkgPath);
            if (UStaticMesh* M = ResolveMesh(PkgPath, NAME_None))
            {
                ++BlocBuildingsLoaded;
                UniqueBuildingMeshes.Add(M);
            }
        }
    }
    const int32 CrossBlocBuildingOverlap = (60 - UniqueBuildingPaths.Num()) + FMath::Max(0, BlocBuildingsLoaded - UniqueBuildingMeshes.Num());

    // 2) 5 Distinct Infantry Role Silhouettes
    static const EWW3InfantryRole InfRoles[5] = {
        EWW3InfantryRole::Rifleman,
        EWW3InfantryRole::ATGM,
        EWW3InfantryRole::Sniper,
        EWW3InfantryRole::Engineer,
        EWW3InfantryRole::Commander
    };
    int32 InfantryRolesLoaded = 0;
    for (EWW3InfantryRole InfRole : InfRoles)
    {
        if (ResolveMesh(FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(InfRole), NAME_None) != nullptr)
        {
            ++InfantryRolesLoaded;
        }
    }

    // 3) 3 Distinct Territorial Town Hub Tiers
    static const EWW3TownTier TownTiers[3] = {
        EWW3TownTier::Outpost,
        EWW3TownTier::LogisticsTown,
        EWW3TownTier::RegionalHub
    };
    int32 TownTiersLoaded = 0;
    for (EWW3TownTier Tier : TownTiers)
    {
        if (ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(Tier), NAME_None) != nullptr)
        {
            ++TownTiersLoaded;
        }
    }

    // 4) 6 Realistic Unit Replacements (HeavyMBT, Gunboat, Frigate, Submarine_W, Submarine_E, Technical)
    static const TCHAR* UnitReplacementPaths[6] = {
        TEXT("/Game/Assets/Units/SM_WW3_Unit_HeavyMBT"),
        TEXT("/Game/Assets/Units/SM_WW3_Unit_Gunboat"),
        TEXT("/Game/Assets/Units/SM_WW3_Unit_Frigate"),
        TEXT("/Game/Assets/Units/SM_WW3_Unit_Submarine_W"),
        TEXT("/Game/Assets/Units/SM_WW3_Unit_Submarine_E"),
        TEXT("/Game/Assets/Units/SM_WW3_Unit_Technical")
    };
    int32 UnitReplacementsLoaded = 0;
    for (const TCHAR* UPath : UnitReplacementPaths)
    {
        if (ResolveMesh(UPath, NAME_None) != nullptr)
        {
            ++UnitReplacementsLoaded;
        }
    }

    // 5) GPU Vertex Animation Texture (VAT) Mass Soldier Mesh + Position Texture + Material + Active Mass Subsystem Binding
    UStaticMesh* VatMesh = ResolveMesh(FWW3FactionVisualRegistry::GetMassSoldierVATMeshPath(), NAME_None);
    const FString VatTexPkg = FWW3FactionVisualRegistry::GetMassSoldierVATTexturePath();
    UTexture2D* VatTex = ResolveTexture(VatTexPkg);
    if (!VatTex)
    {
        VatTex = LoadObject<UTexture2D>(nullptr, *(VatTexPkg + TEXT(".") + FPackageName::GetShortName(VatTexPkg)), nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    if (!VatTex)
    {
        VatTex = LoadObject<UTexture2D>(nullptr, *VatTexPkg, nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    const FString VatMatPkg = FWW3FactionVisualRegistry::GetMassSoldierVATMaterialPath();
    UMaterialInterface* VatMat = LoadObject<UMaterialInterface>(nullptr, *(VatMatPkg + TEXT(".") + FPackageName::GetShortName(VatMatPkg)), nullptr, LOAD_NoWarn | LOAD_Quiet);
    if (!VatMat)
    {
        VatMat = LoadObject<UMaterialInterface>(nullptr, *VatMatPkg, nullptr, LOAD_NoWarn | LOAD_Quiet);
    }
    UWW3MassBattleSubsystem* MassSys = W ? W->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    if (MassSys && MassSys->GetTotalUnitCount() == 0)
    {
        MassSys->SpawnCombinedArmsBattle(PlayerFaction, EnemyFaction, 8, 20261225LL);
    }
    const bool bMassVatActive = (MassSys != nullptr) && MassSys->HasVATMaterialActive();
    const bool bVatOk = (VatMesh != nullptr) && (VatTex != nullptr) && (VatMat != nullptr) && bMassVatActive;

    // 6) Zero Legacy ImportedFromBrowser/Models References across all loaded Factions
    int32 ImportedBrowserModelRefs = 0;
    for (const TPair<FName, FWW3FactionDef>& FacPair : Factions)
    {
        for (const TPair<FName, FWW3EntityDef>& UnitPair : FacPair.Value.Units)
        {
            if (UnitPair.Value.MeshKey.Contains(TEXT("ImportedFromBrowser/Models"), ESearchCase::IgnoreCase))
            {
                ++ImportedBrowserModelRefs;
            }
        }
        for (const TPair<FName, FWW3EntityDef>& BldPair : FacPair.Value.Buildings)
        {
            if (BldPair.Value.MeshKey.Contains(TEXT("ImportedFromBrowser/Models"), ESearchCase::IgnoreCase))
            {
                ++ImportedBrowserModelRefs;
            }
        }
    }

    const bool bPass =
        (BlocBuildingsLoaded == 60) &&
        (CrossBlocBuildingOverlap == 0) &&
        (InfantryRolesLoaded == 5) &&
        (TownTiersLoaded == 3) &&
        (UnitReplacementsLoaded == 6) &&
        bVatOk &&
        (ImportedBrowserModelRefs == 0);

    UE_LOG(LogTemp, Display, TEXT("WW3_WAVE5_VERIFY=%s Blocs=%d/60 Overlap=%d Infantry=%d/5 Towns=%d/3 UnitReps=%d/6 VAT=%d (Mesh=%d Tex=%d Mat=%d MassActive=%d) LegacyBrowserRefs=%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        BlocBuildingsLoaded, CrossBlocBuildingOverlap,
        InfantryRolesLoaded, TownTiersLoaded, UnitReplacementsLoaded,
        bVatOk ? 1 : 0, (VatMesh != nullptr) ? 1 : 0, (VatTex != nullptr) ? 1 : 0, (VatMat != nullptr) ? 1 : 0, bMassVatActive ? 1 : 0,
        ImportedBrowserModelRefs);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"bloc_buildings_loaded\": %d,\n  \"cross_bloc_building_overlap\": %d,\n  \"infantry_roles_loaded\": %d,\n  \"town_tiers_loaded\": %d,\n  \"unit_replacements_loaded\": %d,\n  \"vat_ok\": %s,\n  \"vat_mesh_loaded\": %s,\n  \"vat_texture_loaded\": %s,\n  \"vat_material_loaded\": %s,\n  \"vat_mass_active\": %s,\n  \"imported_browser_model_refs\": %d\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        BlocBuildingsLoaded,
        CrossBlocBuildingOverlap,
        InfantryRolesLoaded,
        TownTiersLoaded,
        UnitReplacementsLoaded,
        bVatOk ? TEXT("true") : TEXT("false"),
        (VatMesh != nullptr) ? TEXT("true") : TEXT("false"),
        (VatTex != nullptr) ? TEXT("true") : TEXT("false"),
        (VatMat != nullptr) ? TEXT("true") : TEXT("false"),
        bMassVatActive ? TEXT("true") : TEXT("false"),
        ImportedBrowserModelRefs);
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_Wave5Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

FString AWW3GameMode::GetScriptedMissionTitle(int32 MissionIdx) const
{
    static const TCHAR* Titles[NumScriptedMissions] = {
        TEXT("Operation Strait Breaker"),
        TEXT("Fulda Steel Wall"),
        TEXT("Salang Highland Sweep"),
        TEXT("Desert Shield Bastion"),
        TEXT("Pacific Island Chain"),
        TEXT("Joint Combined-Arms Finale")
    };
    return (MissionIdx >= 0 && MissionIdx < NumScriptedMissions) ? FString(Titles[MissionIdx]) : FString();
}

void AWW3GameMode::ApplyScriptedMissionSetup(const FVector& Base0, const FVector& Base1)
{
    const int32 MIdx = FMath::Clamp(ActiveMissionIndex, 0, NumScriptedMissions - 1);
    FWW3TeamState* T0 = GetTeam(0);
    if (!T0) return;

    const FString Title = GetScriptedMissionTitle(MIdx);
    FString Brief;

    switch (MIdx)
    {
        case 0: // Operation Strait Breaker (Straits of Thunder, IR vs US, amphibious bridgehead assault, bonus assault armor)
            SpawnEntity(0, TEXT("tank"), false, Base0 + FVector(2200.f, -680.f, 0.f), true, 0.f);
            SpawnEntity(0, TEXT("tank"), false, Base0 + FVector(2200.f,  680.f, 0.f), true, 0.f);
            SpawnEntity(0, TEXT("inf"),  false, Base0 + FVector(1900.f,  0.f,   0.f), true, 0.f);
            Brief = TEXT("Straits of Thunder (IR vs US): Seize the amphibious bridgehead with bonus assault armor.");
            break;

        case 1: // Fulda Steel Wall (Fulda Gap, DE vs RU, heavy armored clash, +2 extra MBTs)
            SpawnEntity(0, TEXT("tank"), false, Base0 + FVector(2400.f, -540.f, 0.f), true, 0.f);
            SpawnEntity(0, TEXT("tank"), false, Base0 + FVector(2400.f,  540.f, 0.f), true, 0.f);
            Brief = TEXT("Fulda Gap (DE vs RU): Hold the armored corridor with +2 extra Main Battle Tanks.");
            break;

        case 2: // Salang Highland Sweep (Salang Pass, US vs IR, mountain convoy defense, +2 AT squads + helo)
            SpawnEntity(0, TEXT("at"),   false, Base0 + FVector(2100.f, -520.f, 0.f), true, 0.f);
            SpawnEntity(0, TEXT("at"),   false, Base0 + FVector(2100.f,  520.f, 0.f), true, 0.f);
            SpawnEntity(0, TEXT("heli"), false, Base0 + FVector(1700.f,  0.f,   0.f), true, 0.f);
            Brief = TEXT("Salang Pass (US vs IR): Defend the mountain pass with +2 AT squads and Attack Helicopter.");
            break;

        case 3: // Desert Shield Bastion (Desert theater, IL vs RS, air-defense & town hold, +1 SAM + +$1500)
            SpawnEntity(0, TEXT("sam"), true, Base0 + FVector(1500.f, -950.f, 0.f), true, 0.f);
            T0->Funds += 1500.f;
            Brief = TEXT("Desert Theater (IL vs RS): Fortify towns with bonus SAM Battery and +$1,500 war chest.");
            break;

        case 4: // Pacific Island Chain (Naval theater, JP vs CN, maritime strike, +$2000 & Tech Tier 2 start)
            T0->Funds += 2000.f;
            if (UWorld* W = GetWorld())
            {
                if (UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>())
                {
                    float FreeBudget = 99999.f;
                    FString DummyReason;
                    TechSys->TryUnlockTechTier(0, 2, true, 1, FreeBudget, DummyReason);
                }
            }
            T0->bTechHeavyGround = true;
            T0->TechTier = FMath::Max(T0->TechTier, 2);
            Brief = TEXT("Pacific Maritime Theater (JP vs CN): Launch naval strike with +$2,000 and Tech Tier 2 unlocked.");
            break;

        case 5: // Joint Combined-Arms Finale (All-arms decisive battle, US vs CN, +3000 funds, +2 bonus General Points)
        default:
            T0->Funds += 3000.f;
            AwardGeneralXP(0, 3500, 25.f);
            SyncTeamTechAndTownState(0);
            T0->GeneralPoints = FMath::Max(T0->GeneralPoints, 3);
            Brief = TEXT("Joint Combined-Arms Finale (US vs CN): Decisive all-arms assault with +$3,000 and +2 General Points.");
            break;
    }

    PushTacticalAlert(FString::Printf(TEXT("MISSION %d: %s"), MIdx + 1, *Title.ToUpper()), Brief, Base0, FLinearColor(0.98f, 0.80f, 0.24f, 1.f), 11.f);
    if (UWorld* W = GetWorld())
    {
        if (AWW3PlayerController* PC = Cast<AWW3PlayerController>(W->GetFirstPlayerController()))
        {
            PC->ShowNotice(FString::Printf(TEXT("MISSION %d: %s — %s"), MIdx + 1, *Title, *Brief), 7.f);
        }
    }
}

bool AWW3GameMode::WriteSaveSlotSummaryJson(const FWW3SaveSlotSummary& Summary, const FString& FilePath)
{
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("slot_name"), Summary.SlotName);
    Root->SetStringField(TEXT("player_faction"), Summary.PlayerFaction.ToString());
    Root->SetStringField(TEXT("enemy_faction"), Summary.EnemyFaction.ToString());
    Root->SetNumberField(TEXT("map_index"), Summary.MapIndex);
    Root->SetNumberField(TEXT("mode_index"), Summary.ModeIndex);
    Root->SetNumberField(TEXT("difficulty"), Summary.Difficulty);
    Root->SetNumberField(TEXT("mission_index"), Summary.MissionIndex);
    Root->SetNumberField(TEXT("player_funds"), Summary.PlayerFunds);
    Root->SetNumberField(TEXT("player_tech_tier"), Summary.PlayerTechTier);
    Root->SetNumberField(TEXT("towns_owned"), Summary.TownsOwned);
    Root->SetNumberField(TEXT("match_seconds"), Summary.MatchSeconds);
    Root->SetStringField(TEXT("timestamp_iso"), Summary.TimestampIso);
    Root->SetBoolField(TEXT("valid"), Summary.bValid);

    FString Out;
    if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out)))
    {
        return false;
    }
    const FString Dir = FPaths::GetPath(FilePath);
    if (!Dir.IsEmpty())
    {
        IFileManager::Get().MakeDirectory(*Dir, true);
    }
    return FFileHelper::SaveStringToFile(Out, *FilePath);
}

bool AWW3GameMode::ReadSaveSlotSummaryJson(const FString& FilePath, FWW3SaveSlotSummary& OutSummary)
{
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        return false;
    }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonText), Root) || !Root.IsValid())
    {
        return false;
    }

    FString SlotStr, PFacStr, EFacStr, TsStr;
    Root->TryGetStringField(TEXT("slot_name"), SlotStr);
    Root->TryGetStringField(TEXT("player_faction"), PFacStr);
    Root->TryGetStringField(TEXT("enemy_faction"), EFacStr);
    Root->TryGetStringField(TEXT("timestamp_iso"), TsStr);

    OutSummary.SlotName = SlotStr;
    OutSummary.PlayerFaction = FName(*PFacStr);
    OutSummary.EnemyFaction = FName(*EFacStr);
    Root->TryGetNumberField(TEXT("map_index"), OutSummary.MapIndex);
    Root->TryGetNumberField(TEXT("mode_index"), OutSummary.ModeIndex);
    Root->TryGetNumberField(TEXT("difficulty"), OutSummary.Difficulty);
    Root->TryGetNumberField(TEXT("mission_index"), OutSummary.MissionIndex);
    Root->TryGetNumberField(TEXT("player_funds"), OutSummary.PlayerFunds);
    Root->TryGetNumberField(TEXT("player_tech_tier"), OutSummary.PlayerTechTier);
    Root->TryGetNumberField(TEXT("towns_owned"), OutSummary.TownsOwned);
    Root->TryGetNumberField(TEXT("match_seconds"), OutSummary.MatchSeconds);
    OutSummary.TimestampIso = TsStr;
    Root->TryGetBoolField(TEXT("valid"), OutSummary.bValid);
    return OutSummary.bValid;
}

bool AWW3GameMode::SaveQuickMatchSummary(FString* OutMsg) const
{
    const FWW3TeamState* T0 = GetTeamConst(0);
    const UWorld* W = GetWorld();
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;

    FWW3SaveSlotSummary Summary;
    Summary.SlotName = TEXT("QuickSave");
    Summary.PlayerFaction = PlayerFaction;
    Summary.EnemyFaction = EnemyFaction;
    Summary.MapIndex = SelectedMapIndex;
    Summary.ModeIndex = static_cast<int32>(MatchMode);
    Summary.Difficulty = AIDifficulty;
    Summary.MissionIndex = ActiveMissionIndex;
    Summary.PlayerFunds = T0 ? FMath::RoundToInt(T0->Funds) : 3000;
    Summary.PlayerTechTier = TechSys ? TechSys->GetTeamTechTier(0) : (T0 ? T0->TechTier : 1);
    Summary.TownsOwned = TownSys ? TownSys->GetTeamTownCount(0) : 0;
    Summary.MatchSeconds = FMath::FloorToInt(MatchTime);
    Summary.TimestampIso = FDateTime::UtcNow().ToIso8601();
    Summary.bValid = true;

    const FString SavePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames/WW3_QuickSave.json"));
    const bool bOk = WriteSaveSlotSummaryJson(Summary, SavePath);
    if (OutMsg)
    {
        *OutMsg = bOk ? TEXT("QuickSave written to Saved/SaveGames/WW3_QuickSave.json") : TEXT("Failed to write QuickSave");
    }
    return bOk;
}

void AWW3GameMode::RunWave6SelfTest()
{
    UWorld* W = GetWorld();

    // 1) Multi-resolution DPI-scaled HUD layout zero-overlap check across all 5 canonical viewports
    static const FIntPoint TestResolutions[5] = {
        FIntPoint(1280, 720),
        FIntPoint(1920, 1080),
        FIntPoint(2560, 1440),
        FIntPoint(3840, 2160),
        FIntPoint(3440, 1440)
    };
    bool bHudLayoutAllPass = true;
    FString LayoutFailDiag;
    for (const FIntPoint& Res : TestResolutions)
    {
        FString Diag;
        if (!FWW3HUDLayoutMetrics::VerifyZeroOverlap(static_cast<float>(Res.X), static_cast<float>(Res.Y), Diag))
        {
            bHudLayoutAllPass = false;
            LayoutFailDiag = Diag;
            break;
        }
    }

    // 2) CommonUI browser menu parity check (exercises real UWW3RootMenuLayout + UCommonActivatableWidgetStack!)
    FString MenuParityReport;
    bool bCommonUiParityOk = false;
    if (W)
    {
        if (UWW3CommonMenuWidget* MenuProbe = CreateWidget<UWW3CommonMenuWidget>(W, UWW3CommonMenuWidget::StaticClass()))
        {
            MenuProbe->SetPauseMenuMode(false);
            MenuProbe->NavigateToScreen(EWW3MenuScreen::Play);
            MenuProbe->NavigateToScreen(EWW3MenuScreen::BattleSetup);
            bCommonUiParityOk = MenuProbe->VerifyBrowserMenuParity(MenuParityReport);
            UE_LOG(LogTemp, Display, TEXT("WW3_WAVE6_MENU_PARITY: %s"), *MenuParityReport);
        }
    }

    // 3) Zero ImportedFromBrowser references across all loaded Factions (Units MeshKey, Buildings MeshKey, PortraitTextureKey)
    int32 ImportedBrowserRefCount = 0;
    for (const TPair<FName, FWW3FactionDef>& FacPair : Factions)
    {
        if (FacPair.Value.PortraitTextureKey.Contains(TEXT("ImportedFromBrowser"), ESearchCase::IgnoreCase))
        {
            ++ImportedBrowserRefCount;
        }
        for (const TPair<FName, FWW3EntityDef>& UnitPair : FacPair.Value.Units)
        {
            if (UnitPair.Value.MeshKey.Contains(TEXT("ImportedFromBrowser"), ESearchCase::IgnoreCase))
            {
                ++ImportedBrowserRefCount;
            }
        }
        for (const TPair<FName, FWW3EntityDef>& BldPair : FacPair.Value.Buildings)
        {
            if (BldPair.Value.MeshKey.Contains(TEXT("ImportedFromBrowser"), ESearchCase::IgnoreCase))
            {
                ++ImportedBrowserRefCount;
            }
        }
    }
    const bool bZeroImportedBrowserRefs = (ImportedBrowserRefCount == 0);

    // 4 & 5) Portraits (/Game/UI/Portraits/*) and Flags (/Game/UI/Flags/T_Flag_<KEY>) loaded across all 22 canonical nations
    static const FName CanonicalNations[22] = {
        TEXT("AE"), TEXT("CN"), TEXT("DE"), TEXT("DW"), TEXT("EG"), TEXT("FR"),
        TEXT("GB"), TEXT("IL"), TEXT("IN"), TEXT("IR"), TEXT("JP"), TEXT("KP"),
        TEXT("KR"), TEXT("OB"), TEXT("PK"), TEXT("RS"), TEXT("RU"), TEXT("RV"),
        TEXT("SA"), TEXT("TR"), TEXT("UA"), TEXT("US")
    };
    int32 PortraitsLoaded = 0;
    int32 FlagsLoaded = 0;
    for (const FName& NationKey : CanonicalNations)
    {
        UTexture2D* PortTex = nullptr;
        if (const FWW3FactionDef* Fac = Factions.Find(NationKey))
        {
            if (Fac->PortraitTextureKey.StartsWith(TEXT("/Game/UI/Portraits/"), ESearchCase::IgnoreCase))
            {
                PortTex = ResolveTexture(Fac->PortraitTextureKey);
            }
        }
        if (!PortTex)
        {
            static const TCHAR* PortraitSuffixes[] = {
                TEXT("_leader0"), TEXT("_minister0"), TEXT("_minister1"), TEXT("_minister2"), TEXT("_minister3"), TEXT("_heir0")
            };
            for (const TCHAR* Suf : PortraitSuffixes)
            {
                PortTex = ResolveTexture(FString::Printf(TEXT("/Game/UI/Portraits/%s%s"), *NationKey.ToString(), Suf));
                if (PortTex) break;
            }
        }
        if (!PortTex)
        {
            PortTex = ResolveTexture(FString::Printf(TEXT("/Game/UI/Portraits/T_Portrait_%s"), *NationKey.ToString()));
        }
        if (!PortTex)
        {
            PortTex = ResolveTexture(FString::Printf(TEXT("/Game/UI/Portraits/%s"), *NationKey.ToString()));
        }
        if (PortTex != nullptr)
        {
            ++PortraitsLoaded;
        }

        const FString FlagPath = FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *NationKey.ToString());
        if (ResolveTexture(FlagPath) != nullptr)
        {
            ++FlagsLoaded;
        }
    }

    // 6) Tutorial steps check: verify all 7 steps (0..6) return valid non-empty step titles
    const int32 SavedTutorialStep = TutorialStep;
    int32 VerifiedTutorialSteps = 0;
    for (int32 s = 0; s < 7; ++s)
    {
        TutorialStep = s;
        const FString Title = GetTutorialStepTitle();
        if (!Title.IsEmpty() && !Title.Equals(TEXT("Tutorial Complete!"), ESearchCase::IgnoreCase))
        {
            ++VerifiedTutorialSteps;
        }
    }
    TutorialStep = SavedTutorialStep;

    // 7) Scripted missions wired check (all 6 missions 0..5)
    int32 MissionsWired = 0;
    for (int32 m = 0; m < NumScriptedMissions; ++m)
    {
        if (!GetScriptedMissionTitle(m).IsEmpty())
        {
            ++MissionsWired;
        }
    }

    // 8) Save/Load roundtrip check using frozen FWW3SaveSlotSummary to Saved/SaveGames/WW3_VerifyTmp.json
    const FString TmpSavePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames/WW3_VerifyTmp.json"));
    FWW3SaveSlotSummary WriteSum;
    WriteSum.SlotName = TEXT("Wave6VerifySlot");
    WriteSum.PlayerFaction = TEXT("IR");
    WriteSum.EnemyFaction = TEXT("US");
    WriteSum.MapIndex = 3;
    WriteSum.ModeIndex = 2;
    WriteSum.Difficulty = 2;
    WriteSum.MissionIndex = 4;
    WriteSum.PlayerFunds = 6450;
    WriteSum.PlayerTechTier = 2;
    WriteSum.TownsOwned = 3;
    WriteSum.MatchSeconds = 425;
    WriteSum.TimestampIso = TEXT("2026-12-26T00:00:00Z");
    WriteSum.bValid = true;

    FWW3SaveSlotSummary ReadSum;
    const bool bWroteTmp = WriteSaveSlotSummaryJson(WriteSum, TmpSavePath);
    const bool bReadTmp = bWroteTmp && ReadSaveSlotSummaryJson(TmpSavePath, ReadSum);
    const bool bSaveLoadRoundtripOk = bReadTmp &&
        (ReadSum.SlotName == WriteSum.SlotName) &&
        (ReadSum.PlayerFaction == WriteSum.PlayerFaction) &&
        (ReadSum.EnemyFaction == WriteSum.EnemyFaction) &&
        (ReadSum.MapIndex == WriteSum.MapIndex) &&
        (ReadSum.ModeIndex == WriteSum.ModeIndex) &&
        (ReadSum.Difficulty == WriteSum.Difficulty) &&
        (ReadSum.MissionIndex == WriteSum.MissionIndex) &&
        (ReadSum.PlayerFunds == WriteSum.PlayerFunds) &&
        (ReadSum.PlayerTechTier == WriteSum.PlayerTechTier) &&
        (ReadSum.TownsOwned == WriteSum.TownsOwned) &&
        (ReadSum.MatchSeconds == WriteSum.MatchSeconds) &&
        (ReadSum.TimestampIso == WriteSum.TimestampIso) &&
        (ReadSum.bValid == WriteSum.bValid);
    IFileManager::Get().Delete(*TmpSavePath, false, true, true);

    // 9) Audio subsystem ready: YouTube soundtrack defaults ON with safe headless/NullRHI fallback
    const UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr;
    const FWW3SoundtrackUIState AudioUI = Aud ? Aud->GetSoundtrackUIState() : FWW3SoundtrackUIState();
    const bool bNativeAudioNoWebBrowser = (Aud != nullptr) && (!bHeadlessBenchmarkMode || !AudioUI.bYouTubePlaying);

    // 10) Overall PASS gate
    const bool bPass =
        bHudLayoutAllPass &&
        bCommonUiParityOk &&
        bZeroImportedBrowserRefs &&
        (PortraitsLoaded >= 22) &&
        (FlagsLoaded >= 22) &&
        (VerifiedTutorialSteps == 7) &&
        (MissionsWired == 6) &&
        bSaveLoadRoundtripOk &&
        bNativeAudioNoWebBrowser;

    UE_LOG(LogTemp, Display,
        TEXT("WW3_WAVE6_VERIFY=%s Layout5Res=%d MenuParity=%d ZeroBrowserRefs=%d(%d) Portraits=%d/22 Flags=%d/22 Tutorial=%d/7 Missions=%d/6 SaveRT=%d NativeAudio=%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bHudLayoutAllPass ? 1 : 0,
        bCommonUiParityOk ? 1 : 0,
        bZeroImportedBrowserRefs ? 1 : 0, ImportedBrowserRefCount,
        PortraitsLoaded, FlagsLoaded,
        VerifiedTutorialSteps, MissionsWired,
        bSaveLoadRoundtripOk ? 1 : 0,
        bNativeAudioNoWebBrowser ? 1 : 0);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"hud_layout_no_overlap_multi_res\": %s,\n  \"common_ui_parity_ok\": %s,\n  \"zero_imported_browser_refs\": %s,\n  \"imported_browser_ref_count\": %d,\n  \"portraits_loaded\": %d,\n  \"flags_loaded\": %d,\n  \"tutorial_steps\": %d,\n  \"missions_wired\": %d,\n  \"save_load_roundtrip_ok\": %s,\n  \"native_audio_no_webbrowser\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bHudLayoutAllPass ? TEXT("true") : TEXT("false"),
        bCommonUiParityOk ? TEXT("true") : TEXT("false"),
        bZeroImportedBrowserRefs ? TEXT("true") : TEXT("false"),
        ImportedBrowserRefCount,
        PortraitsLoaded,
        FlagsLoaded,
        VerifiedTutorialSteps,
        MissionsWired,
        bSaveLoadRoundtripOk ? TEXT("true") : TEXT("false"),
        bNativeAudioNoWebBrowser ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_Wave6Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RunP4CombatParitySelfTest()
{
    // 1) Directional armor 0.80 : 1.20 : 1.60
    const FVector TargetFwd(1.f, 0.f, 0.f);
    const float FrontMult = WW3CombatRules::ComputeDirectionalArmorMult(TargetFwd, FVector(-1.f, 0.f, 0.f), true, false);
    const float SideMult  = WW3CombatRules::ComputeDirectionalArmorMult(TargetFwd, FVector(0.f, 1.f, 0.f), true, false);
    const float RearMult  = WW3CombatRules::ComputeDirectionalArmorMult(TargetFwd, FVector(1.f, 0.f, 0.f), true, false);
    const bool bDirArmorOk = FMath::IsNearlyEqual(FrontMult, 0.80f, 0.001f)
        && FMath::IsNearlyEqual(SideMult, 1.20f, 0.001f)
        && FMath::IsNearlyEqual(RearMult, 1.60f, 0.001f);

    // 2) Morale doctrine key "prof" -> Professional
    const EWW3MoraleDoctrine ProfDoc = UWW3MoraleSubsystem::ResolveDoctrine(TEXT("prof"));
    const bool bMoraleProfOk = (ProfDoc == EWW3MoraleDoctrine::Professional);

    // 3) Class ammo cap: tank == 22
    const int32 TankAmmoCap = WW3CombatRules::GetClassAmmoCap(TEXT("tank"), TEXT("cannon"), 1.6f, TEXT("WST"), 0);
    const bool bTankAmmoOk = (TankAmmoCap == 22);

    // 4) Pop cap == 500 (1v1 / <=4p) and unit pop cost == 1 / building == 0
    const int32 PopCap500 = GetTeamPopCap(0);
    const int32 UnitPop = GetUnitPopCost(TEXT("tank"), nullptr);
    const int32 BldPop = UWW3CuratedMapConfig::ResolvePopCost(TEXT("hq"), TEXT("building"), true);
    const bool bPopCapOk = (PopCap500 == 500) && (UnitPop == 1) && (BldPop == 0);

    // 5) Veterancy damage multipliers [1.0, 1.20, 1.35, 1.50]
    const bool bVetOk =
        FMath::IsNearlyEqual(WW3CombatRules::GetVetDamageMult(0), 1.00f, 0.001f) &&
        FMath::IsNearlyEqual(WW3CombatRules::GetVetDamageMult(1), 1.20f, 0.001f) &&
        FMath::IsNearlyEqual(WW3CombatRules::GetVetDamageMult(2), 1.35f, 0.001f) &&
        FMath::IsNearlyEqual(WW3CombatRules::GetVetDamageMult(3), 1.50f, 0.001f);

    const bool bPass = bDirArmorOk && bMoraleProfOk && bTankAmmoOk && bPopCapOk && bVetOk;

    UE_LOG(LogTemp, Display,
        TEXT("WW3_P4_VERIFY=%s DirArmor=%d(%.2f/%.2f/%.2f) ProfMorale=%d TankAmmo=%d(%d) PopCap=%d(%d) VetMult=%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bDirArmorOk ? 1 : 0, FrontMult, SideMult, RearMult,
        bMoraleProfOk ? 1 : 0,
        bTankAmmoOk ? 1 : 0, TankAmmoCap,
        bPopCapOk ? 1 : 0, PopCap500,
        bVetOk ? 1 : 0);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"dir_armor_ok\": %s,\n  \"prof_morale_ok\": %s,\n  \"tank_ammo_cap\": %d,\n  \"pop_cap\": %d,\n  \"vet_mult_ok\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bDirArmorOk ? TEXT("true") : TEXT("false"),
        bMoraleProfOk ? TEXT("true") : TEXT("false"),
        TankAmmoCap,
        PopCap500,
        bVetOk ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_P4Verify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RunRealismSelfTest()
{
    // 1) Artillery & Mortar ordnance classification (strictly separated out of RocketUnguided!)
    const EWW3OrdnanceKind ArtyKind      = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("arty"), true, false, false);
    const EWW3OrdnanceKind HowitzerKind  = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("howitzer"), true, false, false);
    const EWW3OrdnanceKind ShellArtyKind = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("shell_arty"), true, false, false);
    const EWW3OrdnanceKind MortarKind    = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("mortar"), true, false, false);
    const bool bArtyOk = (ArtyKind == EWW3OrdnanceKind::ArtilleryShell)
        && (HowitzerKind == EWW3OrdnanceKind::ArtilleryShell)
        && (ShellArtyKind == EWW3OrdnanceKind::ArtilleryShell)
        && (ArtyKind != EWW3OrdnanceKind::RocketUnguided);
    const bool bMortarOk = (MortarKind == EWW3OrdnanceKind::MortarShell)
        && (MortarKind != EWW3OrdnanceKind::RocketUnguided);

    // 2) Cruise & Ballistic missile classification
    const EWW3OrdnanceKind TomahawkKind = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("tomahawk"), true, false, false);
    const EWW3OrdnanceKind KalibrKind   = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("kalibr"), true, false, false);
    const EWW3OrdnanceKind ScalpKind    = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("scalp"), true, false, false);
    const EWW3OrdnanceKind BbKind       = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("bb"), true, false, false);
    const EWW3OrdnanceKind ShahabKind   = AWW3ProjectileActor::ClassifyWeaponOrdnance(TEXT("shahab"), true, false, false);
    const bool bCruiseOk = (TomahawkKind == EWW3OrdnanceKind::CruiseMissile)
        && (KalibrKind == EWW3OrdnanceKind::CruiseMissile)
        && (ScalpKind == EWW3OrdnanceKind::CruiseMissile);
    const bool bBallisticOk = (BbKind == EWW3OrdnanceKind::BallisticStrike)
        && (ShahabKind == EWW3OrdnanceKind::BallisticStrike);

    // 3) Clean CoH3 64-frame flipbook ISM VFX default (ww3.VfxUseNiagara == 0, preventing legacy untextured white-dot Niagara templates) & MaxSmokeColumns >= 64
    int32 NiagaraCVarVal = -1;
    if (IConsoleVariable* NiagaraCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("ww3.VfxUseNiagara")))
    {
        NiagaraCVarVal = NiagaraCVar->GetInt();
    }
    const bool bNiagaraDefaultOk = (NiagaraCVarVal == 0);
    const int32 SmokeColCap = UWW3VfxDirector::MaxSmokeColumns;
    const bool bSmokeColsOk = (SmokeColCap >= 64);

    // 4) Tutorial Frame-0 PERK UNLOCKED / TECH FORK alert suppression
    const EWW3MatchMode SavedMode = MatchMode;
    const float SavedTime = MatchTime;
    const TArray<FWW3TacticalAlert> SavedAlerts = TacticalAlerts;
    MatchMode = EWW3MatchMode::Tutorial;
    MatchTime = 0.25f;
    const int32 AlertsBefore = TacticalAlerts.Num();
    PushTacticalAlert(TEXT("PERK UNLOCKED"), TEXT("Test Perk"), FVector::ZeroVector);
    PushTacticalAlert(TEXT("TECH FORK: AIR & FIRE"), TEXT("Test Fork"), FVector::ZeroVector);
    const bool bTutorialCleanOk = (TacticalAlerts.Num() == AlertsBefore);
    TacticalAlerts = SavedAlerts;
    MatchMode = SavedMode;
    MatchTime = SavedTime;

    // 5) C&C Generals Command Semantics (OrderGuardEntity, OrderScatter, OrderForceFireEntity)
    bool bGeneralsOrdersOk = false;
    if (UWorld* W = GetWorld())
    {
        FActorSpawnParameters SP;
        SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AWW3Entity* UnitA = W->SpawnActor<AWW3Entity>(AWW3Entity::StaticClass(), FVector(1000.f, 1000.f, 0.f), FRotator::ZeroRotator, SP);
        AWW3Entity* UnitB = W->SpawnActor<AWW3Entity>(AWW3Entity::StaticClass(), FVector(2400.f, 1200.f, 0.f), FRotator::ZeroRotator, SP);
        if (UnitA && UnitB)
        {
            UnitA->SetActorTickEnabled(false);
            UnitB->SetActorTickEnabled(false);
            UnitA->Team = 0;
            UnitB->Team = 0;
            UnitA->Def.Category = EWW3Category::Vehicle;
            UnitB->Def.Category = EWW3Category::Vehicle;
            UnitA->Def.bNoAttack = false;
            UnitA->Def.Weapon.Damage = 50.f;
            UnitA->Def.Weapon.Range = 220.f;
            UnitA->MaxHealth = 100.f;
            UnitA->Health = 100.f;
            UnitA->bDead = false;
            UnitB->MaxHealth = 100.f;
            UnitB->Health = 100.f;
            UnitB->bDead = false;

            UnitA->OrderGuardEntity(UnitB);
            const bool bGuardEntOk = UnitA->bGuardOrder
                && (UnitA->GuardFollowTarget.Get() == UnitB)
                && (static_cast<float>(FVector::Dist2D(UnitA->GuardAnchor, UnitB->GetActorLocation())) < 10.f);

            UnitA->OrderScatter(FVector(1000.f, 1000.f, 0.f), 0, 2);
            const bool bScatterOk = UnitA->HasMoveOrder()
                && !UnitA->IsAttackMoveOrder()
                && !UnitA->bGuardOrder
                && !UnitA->GuardFollowTarget.IsValid()
                && (static_cast<float>(FVector::Dist2D(UnitA->GetMoveTarget(), UnitA->GetActorLocation())) > 400.f);

            UnitA->OrderForceFireEntity(UnitB);
            const bool bForceFireEntOk = UnitA->bForceFireEntity
                && (UnitA->ForceFireTarget.Get() == UnitB);

            bGeneralsOrdersOk = bGuardEntOk && bScatterOk && bForceFireEntOk;
        }
        if (UnitA) UnitA->Destroy();
        if (UnitB) UnitB->Destroy();
    }

    // 6) Super-Intelligent Pathfinding: NavGrid, Clearance/Island Clamp, Dynamic OBB Obstacle & Detour Routing
    bool bPathingOk = false;
    if (UWorld* W = GetWorld())
    {
        if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            // Locate a clean open traversable corridor with lateral clearance to place a temporary OBB test obstacle
            const FVector ProbeAnchors[7] = {
                FVector(-6000.f, 0.f, 0.f),
                FVector(-8200.f, 1600.f, 0.f),
                FVector( 6000.f, 0.f, 0.f),
                FVector(    0.f, 4200.f, 0.f),
                FVector(    0.f,-4200.f, 0.f),
                FVector(-4200.f,-2400.f, 0.f),
                FVector(    0.f, 0.f, 0.f)
            };
            const FVector ProbeDirs[4] = {
                FVector(1800.f, 0.f, 0.f),
                FVector(-1800.f, 0.f, 0.f),
                FVector(0.f, 1800.f, 0.f),
                FVector(0.f, -1800.f, 0.f)
            };

            FVector StartPt = FVector::ZeroVector;
            FVector GoalPt = FVector::ZeroVector;
            FVector MidPt = FVector::ZeroVector;
            bool bFoundCorridor = false;

            for (int32 a = 0; a < 7 && !bFoundCorridor; ++a)
            {
                const FVector CandStart = PathSys->ClampToNearestTraversable(ProbeAnchors[a], EWW3NavDomain::GroundVehicle, 24);
                if (!PathSys->IsTraversable(CandStart, EWW3NavDomain::GroundVehicle)) continue;
                for (int32 d = 0; d < 4; ++d)
                {
                    const FVector CandGoal = CandStart + ProbeDirs[d];
                    const FVector CandMid = (CandStart + CandGoal) * 0.5f;
                    const FVector Perp = FVector(-ProbeDirs[d].Y, ProbeDirs[d].X, 0.f).GetSafeNormal2D();
                    if (PathSys->IsTraversable(CandMid, EWW3NavDomain::GroundVehicle) &&
                        PathSys->IsTraversable(CandGoal, EWW3NavDomain::GroundVehicle) &&
                        PathSys->IsSegmentTraversable(CandStart, CandGoal, EWW3NavDomain::GroundVehicle, 140.f) &&
                        (PathSys->IsTraversable(CandMid + Perp * 780.f, EWW3NavDomain::GroundVehicle) ||
                         PathSys->IsTraversable(CandMid - Perp * 780.f, EWW3NavDomain::GroundVehicle)))
                    {
                        StartPt = CandStart;
                        GoalPt = CandGoal;
                        MidPt = CandMid;
                        bFoundCorridor = true;
                        break;
                    }
                }
            }

            if (bFoundCorridor)
            {
                const FVector TravelDir = (GoalPt - StartPt).GetSafeNormal2D();
                const float ObbYawDeg = FMath::RadiansToDegrees(FMath::Atan2(static_cast<float>(TravelDir.Y), static_cast<float>(TravelDir.X)));
                const FVector ObbHalfExtents(240.f, 440.f, 200.f);

                const uint32 GenBefore = PathSys->GetNavGeneration();
                PathSys->SetBuildingObstacleOBB(MidPt, ObbHalfExtents, ObbYawDeg, true);
                const uint32 GenAfterBlock = PathSys->GetNavGeneration();
                const bool bObbBlockedOk = (GenAfterBlock > GenBefore)
                    && !PathSys->IsTraversable(MidPt, EWW3NavDomain::GroundVehicle)
                    && !PathSys->IsSegmentTraversable(StartPt, GoalPt, EWW3NavDomain::GroundVehicle, 140.f);

                const FVector ClampedFromObb = PathSys->ClampToNearestTraversableForStart(StartPt, MidPt, EWW3NavDomain::GroundVehicle, 140.f);
                const bool bIslandClampOk = PathSys->IsTraversable(ClampedFromObb, EWW3NavDomain::GroundVehicle);

                TArray<FVector> DetourPath;
                const bool bFoundDetour = PathSys->FindPath(StartPt, GoalPt, EWW3NavDomain::GroundVehicle, DetourPath, -1, false, 140.f);
                bool bDetourOk = bFoundDetour && (DetourPath.Num() >= 2);
                if (bDetourOk)
                {
                    for (const FVector& WP : DetourPath)
                    {
                        if (!PathSys->IsTraversable(WP, EWW3NavDomain::GroundVehicle))
                        {
                            bDetourOk = false;
                            break;
                        }
                    }
                }

                PathSys->SetBuildingObstacleOBB(MidPt, ObbHalfExtents, ObbYawDeg, false);
                const uint32 GenAfterUnblock = PathSys->GetNavGeneration();
                const bool bObbUnblockedOk = (GenAfterUnblock > GenAfterBlock)
                    && PathSys->IsTraversable(MidPt, EWW3NavDomain::GroundVehicle);

                bPathingOk = bObbBlockedOk && bIslandClampOk && bDetourOk && bObbUnblockedOk;
            }
        }
    }

    const bool bPass = bArtyOk && bMortarOk && bCruiseOk && bBallisticOk && bNiagaraDefaultOk && bSmokeColsOk && bTutorialCleanOk && bGeneralsOrdersOk && bPathingOk;

    UE_LOG(LogTemp, Display,
        TEXT("WW3_REALISM_VERIFY=%s Arty=%d Mortar=%d Cruise=%d Ballistic=%d NiagaraDefault=%d(%d) MaxSmokeCols=%d(%d) TutAlertClean=%d GeneralsOrders=%d Pathing=%d"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bArtyOk ? 1 : 0,
        bMortarOk ? 1 : 0,
        bCruiseOk ? 1 : 0,
        bBallisticOk ? 1 : 0,
        bNiagaraDefaultOk ? 1 : 0, NiagaraCVarVal,
        bSmokeColsOk ? 1 : 0, SmokeColCap,
        bTutorialCleanOk ? 1 : 0,
        bGeneralsOrdersOk ? 1 : 0,
        bPathingOk ? 1 : 0);

    const FString JsonOut = FString::Printf(
        TEXT("{\n  \"result\": \"%s\",\n  \"arty_ok\": %s,\n  \"mortar_ok\": %s,\n  \"cruise_ok\": %s,\n  \"ballistic_ok\": %s,\n  \"niagara_default_val\": %d,\n  \"max_smoke_columns\": %d,\n  \"tutorial_alert_clean\": %s,\n  \"generals_orders_ok\": %s,\n  \"pathing_ok\": %s\n}\n"),
        bPass ? TEXT("PASS") : TEXT("FAIL"),
        bArtyOk ? TEXT("true") : TEXT("false"),
        bMortarOk ? TEXT("true") : TEXT("false"),
        bCruiseOk ? TEXT("true") : TEXT("false"),
        bBallisticOk ? TEXT("true") : TEXT("false"),
        NiagaraCVarVal,
        SmokeColCap,
        bTutorialCleanOk ? TEXT("true") : TEXT("false"),
        bGeneralsOrdersOk ? TEXT("true") : TEXT("false"),
        bPathingOk ? TEXT("true") : TEXT("false"));
    const FString OutPath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_RealismVerify.json"));
    FFileHelper::SaveStringToFile(JsonOut, *OutPath);
}

void AWW3GameMode::RegisterSettlementNavAndCivilians(const FVector& Base0, const FVector& Base1)
{
    UWorld* W = GetWorld();
    if (!W) return;

    if (UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>())
    {
        PathSys->ClearRegisteredStaticObstacles();
        for (const FWW3SettlementObstacleRecord& Obs : ActiveOsmMapData.SettlementObstacles)
        {
            // Keep HQ build pads & major bridge approach lanes unobstructed for army fairness
            if (FVector::Dist2D(Obs.Center, Base0) < 2500.f || FVector::Dist2D(Obs.Center, Base1) < 2500.f)
            {
                continue;
            }
            PathSys->RegisterStaticObstacleBox(Obs.Center, FVector2D(Obs.HalfExtents.X, Obs.HalfExtents.Y), Obs.YawDeg);
        }
    }
    if (UWW3AmbientCivilianSubsystem* CivSys = W->GetSubsystem<UWW3AmbientCivilianSubsystem>())
    {
        CivSys->ClearCivilians();
        TArray<FWW3CivilianDistrictSpec> CivDistricts;
        const FString MapBiomeLower = ActiveOsmMapData.Biome.ToLower();
        const FName ActiveMapId = ActiveOsmMapData.MapId;
        FString RegionBiome = TEXT("europe");
        if (MapBiomeLower.Contains(TEXT("levant")) || MapBiomeLower.Contains(TEXT("mediterranean")) || ActiveMapId == TEXT("arab_salim") || ActiveMapId == TEXT("gibraltar"))
            RegionBiome = TEXT("levant");
        else if (MapBiomeLower.Contains(TEXT("desert")) || MapBiomeLower.Contains(TEXT("arid")) || MapBiomeLower.Contains(TEXT("suez")) || MapBiomeLower.Contains(TEXT("khyber")))
            RegionBiome = TEXT("desert");
        else if (MapBiomeLower.Contains(TEXT("urban")) || MapBiomeLower.Contains(TEXT("steppe")) || MapBiomeLower.Contains(TEXT("arctic")) || ActiveMapId == TEXT("dnipro") || ActiveMapId == TEXT("donbas") || ActiveMapId == TEXT("crimea") || ActiveMapId == TEXT("arctic"))
            RegionBiome = TEXT("easteuro");
        else if (MapBiomeLower.Contains(TEXT("asia")) || ActiveMapId == TEXT("taiwan") || ActiveMapId == TEXT("dmziron"))
            RegionBiome = TEXT("eastasia");
        else if (MapBiomeLower.Contains(TEXT("tropical")) || ActiveMapId == TEXT("panama_canal"))
            RegionBiome = TEXT("tropical");

        for (const FWW3OsmDistrict& Dist : ActiveOsmMapData.Districts)
        {
            if (Dist.bIsLandmark || Dist.CivilianDensity <= 0.02f) continue;
            const FVector WorldCenter(Dist.Center.X, Dist.Center.Y, 0.f);
            if (FVector::Dist2D(WorldCenter, Base0) < 2800.f || FVector::Dist2D(WorldCenter, Base1) < 2800.f) continue;

            FWW3CivilianDistrictSpec Spec;
            Spec.DistrictName = Dist.Name;
            Spec.CenterWorld = WorldCenter;
            Spec.RadiusUU = FMath::Max(Dist.RadiusUU, 1100.f);
            Spec.SettlementTier = Dist.SettlementTier.IsEmpty() ? TEXT("town") : Dist.SettlementTier;
            Spec.CivilianDensity = Dist.CivilianDensity;
            Spec.RegionBiome = RegionBiome;
            for (const FWW3SettlementObstacleRecord& Obs : ActiveOsmMapData.SettlementObstacles)
            {
                if (FVector::Dist2D(Obs.Center, WorldCenter) <= Spec.RadiusUU * 1.25f)
                {
                    Spec.BuildingCenters.Add(Obs.Center);
                }
            }
            CivDistricts.Add(MoveTemp(Spec));
        }
        if (CivDistricts.Num() > 0)
        {
            CivSys->RegisterDistrictsAndSpawn(CivDistricts);
        }
    }
}

void AWW3GameMode::SyncWorldFlagpoleNations()
{
    UWorld* W = GetWorld();
    if (!W) return;

    if (UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>())
    {
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(TR.TownActor.Get()))
            {
                const FWW3FactionDef* Fac = (TR.OwnerTeam >= 0) ? GetTeamFaction(TR.OwnerTeam) : nullptr;
                Act->SetOwnerNationCode(Fac ? Fac->Key.ToString() : FString());
            }
        }
    }
    if (UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>())
    {
        for (const FWW3CapturableRecord& CR : Terr->GetCapturables())
        {
            if (AWW3CapturableActor* Act = Cast<AWW3CapturableActor>(CR.SiteActor.Get()))
            {
                const FWW3FactionDef* Fac = (CR.OwnerTeam >= 0) ? GetTeamFaction(CR.OwnerTeam) : nullptr;
                Act->SetOwnerNationCode(Fac ? Fac->Key.ToString() : FString());
            }
        }
    }
}
