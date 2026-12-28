#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3AudioSubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TechAndPerkSubsystem.h"
#include "WW3SpecDatabase.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3TownSectorActor.h"
#include "WW3ProjectileActor.h"
#include "WW3VfxDirector.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"

void AWW3GameMode::PopulateWW3PagesDevMetadata()
{
    struct FCmdrRow
    {
        const TCHAR* Key;
        EWW3GeopoliticalBloc Bloc;
        const TCHAR* CmdrName;
        const TCHAR* CmdrTitle;
        const TCHAR* Passive;
        const TCHAR* LastStand;
        float PassiveInc;
        float DmgBonus;
        float SpdBonus;
        float RngBonus;
        const TCHAR* SigName;
        const TCHAR* SigDesc;
        int32 SigCost;
    };

    static const FCmdrRow Rows[] = {
        { TEXT("IR"), EWW3GeopoliticalBloc::AxisOfResistance, TEXT("Maj. Gen. Ali Abdollahi"), TEXT("Chief of the General Staff"),
          TEXT("Steadfast infantry, rallying banners & artillery/drone fire"), TEXT("Sermon"), 2.f, 0.08f, 0.f, 0.06f,
          TEXT("Pop-Up Missile City"), TEXT("Concealed silo fires a Shahed wave + ballistic missile"), 400 },
        { TEXT("RS"), EWW3GeopoliticalBloc::AxisOfResistance, TEXT("Bilal Abu Issa"), TEXT("Military Commander"),
          TEXT("Hardened cover & tunnels, ambush bonus & fast rockets"), TEXT("Steadfast Line"), 1.5f, 0.10f, 0.04f, 0.05f,
          TEXT("Subterranean Breach"), TEXT("Opens breach tunnel behind enemy lines with Radwan ambushers"), 350 },
        { TEXT("DW"), EWW3GeopoliticalBloc::AxisOfResistance, TEXT("Maj. Gen. Youssef Hassan al-Madani"), TEXT("Chief of the General Staff"),
          TEXT("Faster raiders & technicals, quick rockets & coastal launchers"), TEXT("Highland Rally"), 1.5f, 0.06f, 0.12f, 0.05f,
          TEXT("Toofan Raid Salvo"), TEXT("High-speed desert raiders + long-range ballistic rocket salvo"), 350 },
        { TEXT("RV"), EWW3GeopoliticalBloc::AxisOfResistance, TEXT("Ahmad al-Hamidawi"), TEXT("Brigades Leader"),
          TEXT("Blast-resistant troops, base-defense bonus & rallying banners"), TEXT("Shrine Guard"), 1.5f, 0.08f, 0.03f, 0.04f,
          TEXT("Shrine Volunteer Levy"), TEXT("Calls in battle-hardened Hashd infantry & heavy mortars"), 350 },
        { TEXT("OB"), EWW3GeopoliticalBloc::AxisOfResistance, TEXT("Mohammed Awda"), TEXT("Hamas Al-Qassam Brigades"),
          TEXT("Stealthy cover ambushes & self-mending tunnels"), TEXT("Alley Ambush"), 1.5f, 0.10f, 0.06f, 0.f,
          TEXT("Urban Tunnel Ambush"), TEXT("Deploys cloaked Al-Yassin AT hunters in target sector"), 300 },

        { TEXT("US"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("Gen. Dan Caine"), TEXT("Chairman, Joint Chiefs of Staff"),
          TEXT("+$3/s logistics income & +50% faster armor/air veteran ranks"), TEXT("Shock and Awe"), 3.f, 0.08f, 0.04f, 0.05f,
          TEXT("Strategic Air-Bridge"), TEXT("Air-drops airborne squads, JLTVs & forward supply pallet"), 900 },
        { TEXT("GB"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("ACM Sir Richard Knighton"), TEXT("Chief of the Defense Staff"),
          TEXT("Steady defenders, quick rally & stealth detection"), TEXT("Hold the Line"), 2.f, 0.07f, 0.04f, 0.05f,
          TEXT("SAS Deep Strike"), TEXT("Inserts elite SAS commando fireteam with precision laser lock"), 500 },
        { TEXT("FR"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("Gen. Fabien Mandon"), TEXT("Chief of the Defense Staff"),
          TEXT("Faster vehicles, APCs & quick-reloading artillery"), TEXT("Rapid Strike"), 2.f, 0.06f, 0.10f, 0.06f,
          TEXT("Rafale Precision Run"), TEXT("High-speed Rafale strike along target corridor"), 550 },
        { TEXT("DE"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("Gen. Carsten Breuer"), TEXT("Chief of Defense"),
          TEXT("Hard-hitting, steady tanks"), TEXT("Mission Command"), 2.f, 0.10f, 0.06f, 0.04f,
          TEXT("Battlefield Recovery"), TEXT("Field-repairs damaged armor & recovers battlefield wrecks"), 350 },
        { TEXT("IL"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("Lt. Gen. Eyal Zamir"), TEXT("IDF Chief of the General Staff"),
          TEXT("Longer AA/Iron Dome reach & missile-resistant units"), TEXT("Iron Shield"), 2.f, 0.08f, 0.03f, 0.10f,
          TEXT("Iron Dome Umbrella"), TEXT("Deploys mobile intercept dome shielding friendly forces"), 500 },
        { TEXT("UA"), EWW3GeopoliticalBloc::WesternEuropean, TEXT("Maj. Gen. Ihor Skybiuk"), TEXT("Commander-in-Chief"),
          TEXT("Faster drone output & tough building defenders"), TEXT("Drone Swarm"), 2.f, 0.07f, 0.05f, 0.06f,
          TEXT("FPV Workshop Swarm"), TEXT("Launches rapid wave of loitering FPV strike drones"), 350 },

        { TEXT("RU"), EWW3GeopoliticalBloc::Eurasian, TEXT("Gen. Valery Gerasimov"), TEXT("Chief of the General Staff"),
          TEXT("Longer, faster artillery, rockets & jamming trucks"), TEXT("Maskirovka"), 2.f, 0.08f, 0.02f, 0.10f,
          TEXT("Maskirovka Radar Decoys"), TEXT("Deploys decoy armor + electronic jamming screen"), 150 },
        { TEXT("CN"), EWW3GeopoliticalBloc::Eurasian, TEXT("Gen. Zhang Shengmin"), TEXT("CMC Vice Chairman"),
          TEXT("+$4/s income, faster factories & rapid-fire infantry"), TEXT("Information Dominance"), 4.f, 0.07f, 0.05f, 0.05f,
          TEXT("Cyber Blackout Pulse"), TEXT("Disrupts enemy strike electronics & boosts friendly rof"), 450 },
        { TEXT("KP"), EWW3GeopoliticalBloc::Eurasian, TEXT("Vice Marshal Ri Yong-gil"), TEXT("Chief of the General Staff"),
          TEXT("Faster production, quick artillery & tough wounded units"), TEXT("Supreme Order"), 2.f, 0.08f, 0.05f, 0.06f,
          TEXT("Mass Artillery Barrage"), TEXT("Unleashes dense rocket artillery saturation on sector"), 400 },

        { TEXT("IN"), EWW3GeopoliticalBloc::IndoPacific, TEXT("Gen. N. S. Raja Subramani"), TEXT("Chief of Defense Staff"),
          TEXT("Faster training & self-healing infantry"), TEXT("Cold Start"), 2.f, 0.07f, 0.06f, 0.05f,
          TEXT("High-Altitude Outpost"), TEXT("Builds fortified forward ridge fire-base & repair zone"), 450 },
        { TEXT("JP"), EWW3GeopoliticalBloc::IndoPacific, TEXT("Gen. Hiroaki Uchikura"), TEXT("Chief of Staff, Joint Staff"),
          TEXT("Longer ship/AA/radar reach, stealth spotting & vehicle repair"), TEXT("Precision Lock"), 2.5f, 0.07f, 0.04f, 0.10f,
          TEXT("Type-12 Precision Salvo"), TEXT("Launches precision stand-off cruise missile strike"), 500 },
        { TEXT("KR"), EWW3GeopoliticalBloc::IndoPacific, TEXT("Gen. Kim Gyu-ha"), TEXT("Chairman, Joint Chiefs of Staff"),
          TEXT("Longer, faster artillery & faster War Factories"), TEXT("Firestorm Answer"), 2.5f, 0.08f, 0.04f, 0.10f,
          TEXT("K9 Thunder Firestorm"), TEXT("Rapid counter-battery K9 artillery volley"), 450 },
        { TEXT("PK"), EWW3GeopoliticalBloc::IndoPacific, TEXT("Field Marshal Syed Asim Munir"), TEXT("Chief of Defense Forces"),
          TEXT("Deadlier AT/tanks in cover & faster jet rearm"), TEXT("Killbox Ambush"), 2.f, 0.10f, 0.05f, 0.06f,
          TEXT("Nasr Tactical Strike"), TEXT("Short-range tactical ballistic strike on armor spearheads"), 500 },
        { TEXT("SA"), EWW3GeopoliticalBloc::MiddleEastRegional, TEXT("Gen. Fayyadh Al-Ruwaili"), TEXT("Chief of the General Staff"),
          TEXT("+$5/s war-chest income & faster jet rearm"), TEXT("Royal Air Umbrella"), 5.f, 0.06f, 0.04f, 0.06f,
          TEXT("Petrodollar Air Support"), TEXT("Calls in heavy precision air strike & armor reinforcements"), 600 },
        { TEXT("AE"), EWW3GeopoliticalBloc::MiddleEastRegional, TEXT("Lt. Gen. Issa Saif Al Mazrouei"), TEXT("Chief of Staff, Armed Forces"),
          TEXT("Faster vehicle/air builds, missile protection & repair"), TEXT("Precision Command"), 4.f, 0.07f, 0.06f, 0.06f,
          TEXT("High-Tech Strike Package"), TEXT("Deploys precision EW cover + rapid strike armor"), 550 },
        { TEXT("TR"), EWW3GeopoliticalBloc::MiddleEastRegional, TEXT("Gen. Selçuk Bayraktaroğlu"), TEXT("Chief of the General Staff"),
          TEXT("Faster, rapid-fire drones & spotted-target artillery bonus"), TEXT("Drone Hunt"), 2.f, 0.08f, 0.06f, 0.08f,
          TEXT("Bayraktar TB2 Hunt"), TEXT("Launches loitering UCAV strike wave on enemy armor"), 450 },
        { TEXT("EG"), EWW3GeopoliticalBloc::MiddleEastRegional, TEXT("Lt. Gen. Ahmed Khalifa"), TEXT("Chief of Staff, Armed Forces"),
          TEXT("10% cheaper infantry & tanks, vehicle repair & steady morale"), TEXT("Crossing Smoke"), 2.f, 0.07f, 0.06f, 0.04f,
          TEXT("Suez Smoke Crossing"), TEXT("Deploys wide defensive smoke screen + M1A1 spearhead"), 350 }
    };

    for (const FCmdrRow& R : Rows)
    {
        if (FWW3FactionDef* F = Factions.Find(FName(R.Key)))
        {
            F->Bloc = R.Bloc;
            F->Commander.Name = R.CmdrName;
            F->Commander.Title = R.CmdrTitle;
            F->Commander.PassiveDesc = R.Passive;
            F->Commander.LastStandName = R.LastStand;
            F->Commander.LastStandDesc = FString::Printf(TEXT("Active [E]: %s — +22%% DMG, Fearless aura & immediate reinforcements (Lost forever if commander falls!)"), R.LastStand);
            F->Commander.PassiveIncomePerSec = R.PassiveInc;
            F->Commander.DmgBonus = R.DmgBonus;
            F->Commander.SpeedBonus = R.SpdBonus;
            F->Commander.RangeBonus = R.RngBonus;
            F->Commander.bPermanentIfLost = true;
            F->HeroName = R.CmdrName;
            F->HeroTitle = R.CmdrTitle;
            F->BlocSignatureName = R.SigName;
            F->BlocSignatureDesc = R.SigDesc;
            F->BlocSignatureCost = R.SigCost;

            // Inject full ww3rts.pages.dev Phase 2 Specialized & Tier-3 Super-Units for every nation!
            auto MakeUnit = [](FName Key, const FString& Name, EWW3Category Cat, FName Cls, FName At, int32 Cost, float Time, float HP, FName Arm, float Spd, float Rad, float Dmg, float Rng, float Rof, float Splash, int32 AA, FName Wpn, const FString& Mesh)
            {
                FWW3EntityDef U;
                U.Key = Key; U.Name = Name; U.Category = Cat; U.Cls = Cls; U.ProducedAt = At;
                U.CostFunds = Cost; U.BuildTimeSec = Time; U.HP = HP; U.Armor = Arm; U.Speed = Spd; U.Radius = Rad;
                U.Weapon.Damage = Dmg; U.Weapon.Range = Rng; U.Weapon.CooldownSec = Rof; U.Weapon.Splash = Splash; U.Weapon.AntiAir = AA; U.Weapon.Type = Wpn;
                U.bNoAttack = (Dmg <= 0.f);
                U.MeshKey = Mesh;
                return U;
            };

            const FName FK(R.Key);
            // 1. Infiltrator (Spy) - 5 jobs (single-model stealth operative; NEVER sets bLeader / bForceCommander!)
            if (!F->Units.Contains(TEXT("spy")))
            {
                FWW3EntityDef Spy = MakeUnit(TEXT("spy"), TEXT("Infiltrator"), EWW3Category::Infantry, TEXT("inf"), TEXT("barracks"), 1200, 18.f, 95.f, TEXT("light"), 58.f, 7.f, 0.f, 0.f, 1.f, 0.f, 0, TEXT("none"), FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(EWW3InfantryRole::Sniper));
                Spy.bStealth = true; Spy.bSpy = true; Spy.bLeader = false; Spy.bSingleModelSquad = true; Spy.bForceCommander = false;
                F->Units.Add(Spy.Key, Spy);
            }
            // 2. Tier-3 Super-Heavy Command Tank (supports Modular Roof Turrets!)
            if (!F->Units.Contains(TEXT("super_tank")))
            {
                FString STName = TEXT("Command Dreadnought");
                if (FK == TEXT("US")) STName = TEXT("M1A3 Dreadnought");
                else if (FK == TEXT("RU")) STName = TEXT("T-14 Armata Command");
                else if (FK == TEXT("CN")) STName = TEXT("Type-99G Command");
                else if (FK == TEXT("IL")) STName = TEXT("Merkava Titan");
                else if (FK == TEXT("IR")) STName = TEXT("Karrar-X Command");
                else if (FK == TEXT("DE")) STName = TEXT("Leopard 2A8 Command");
                else if (FK == TEXT("IN")) STName = TEXT("Arjun Mk2 Command");
                const TCHAR* STMesh = TEXT("/Game/Assets/BakedModels/m_kf51/m_kf51/StaticMeshes/m_kf51");
                if (FK == TEXT("US")) STMesh = TEXT("/Game/Assets/BakedModels/m_abrams/m_abrams/StaticMeshes/m_abrams");
                else if (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("IN")) STMesh = TEXT("/Game/Assets/BakedModels/m_t90/m_t90/StaticMeshes/m_t90");
                else if (FK == TEXT("IL")) STMesh = TEXT("/Game/Assets/BakedModels/m_merkava/m_merkava/StaticMeshes/m_merkava");
                else if (FK == TEXT("IR")) STMesh = TEXT("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72");
                else if (FK == TEXT("DE")) STMesh = TEXT("/Game/Assets/BakedModels/m_leo2/m_leo2/StaticMeshes/m_leo2");
                FWW3EntityDef ST = MakeUnit(TEXT("super_tank"), STName, EWW3Category::Vehicle, TEXT("tank"), TEXT("factory"), 2800, 22.f, 1650.f, TEXT("heavy"), 50.f, 18.f, 135.f, 260.f, 1.8f, 38.f, 1, TEXT("cannon"), STMesh);
                ST.TechTier = 3;
                F->Units.Add(ST.Key, ST);
            }
            // 3. Mobile 5x Drone Carrier
            if (!F->Units.Contains(TEXT("drone_carrier")))
            {
                FString DCName = TEXT("Mobile Drone Carrier");
                if (FK == TEXT("IR")) DCName = TEXT("Shahed-Carrier 8x8");
                else if (FK == TEXT("RS")) DCName = TEXT("Radwan Drone Carrier");
                else if (FK == TEXT("RU")) DCName = TEXT("Geran-Carrier Kamaz");
                else if (FK == TEXT("CN")) DCName = TEXT("PHL Drone Carrier");
                else if (FK == TEXT("TR")) DCName = TEXT("Bayraktar-Carrier");
                FWW3EntityDef DC = MakeUnit(TEXT("drone_carrier"), DCName, EWW3Category::Vehicle, TEXT("arty"), TEXT("factory"), 1800, 16.f, 520.f, TEXT("heavy"), 58.f, 15.f, 0.f, 260.f, 2.2f, 0.f, 0, TEXT("none"), TEXT("/Game/Assets/BakedModels/m_ural/m_ural/StaticMeshes/m_ural"));
                DC.bDroneCarrier = true; DC.bNoAttack = false; DC.TechTier = 2;
                F->Units.Add(DC.Key, DC);
            }
            // 4. EW Jamming Truck
            if (!F->Units.Contains(TEXT("ew")))
            {
                FWW3EntityDef EW = MakeUnit(TEXT("ew"), TEXT("EW Jamming Truck"), EWW3Category::Vehicle, TEXT("aa"), TEXT("factory"), 900, 11.f, 440.f, TEXT("heavy"), 62.f, 13.f, 0.f, 0.f, 1.f, 0.f, 0, TEXT("none"), TEXT("/Game/Assets/BakedModels/m_m35/m_m35/StaticMeshes/m_m35"));
                EW.bEWJammer = true; EW.TechTier = 2;
                F->Units.Add(EW.Key, EW);
            }
            // 5. Mobile Iron Dome Battery
            if (!F->Units.Contains(TEXT("idome")))
            {
                FWW3EntityDef ID = MakeUnit(TEXT("idome"), TEXT("Iron Dome Battery"), EWW3Category::Vehicle, TEXT("aa"), TEXT("factory"), 1100, 12.f, 460.f, TEXT("heavy"), 54.f, 13.f, 35.f, 340.f, 0.9f, 0.f, 2, TEXT("missile"), TEXT("/Game/Assets/BakedModels/m_ozelot/m_ozelot/StaticMeshes/m_ozelot"));
                ID.bIronDome = true; ID.TechTier = 2;
                F->Units.Add(ID.Key, ID);
            }
            // 6. Tier-3 Heavy Gunship & Transport Helicopter (skip when bNoAir in live spec)
            if (!F->bNoAir)
            {
                const bool bEastAir = (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") || FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("OB") || FK == TEXT("UA"));
                const TCHAR* GSMesh = bEastAir ? TEXT("/Game/Assets/BakedModels/m_mi28/m_mi28/StaticMeshes/m_mi28") : TEXT("/Game/Assets/BakedModels/m_apache/m_apache/StaticMeshes/m_apache");
                const TCHAR* ALMesh = bEastAir ? TEXT("/Game/Assets/BakedModels/m_mi8/m_mi8/StaticMeshes/m_mi8") : TEXT("/Game/Assets/BakedModels/m_uh60/m_uh60/StaticMeshes/m_uh60");
                if (!F->Units.Contains(TEXT("gunship")))
                {
                    FString GSName = (FK == TEXT("US")) ? TEXT("AC-130J Ghostrider") : (FK == TEXT("IL") ? TEXT("Heron Heavy Gunship") : TEXT("Heavy Strike Gunship"));
                    FWW3EntityDef GS = MakeUnit(TEXT("gunship"), GSName, EWW3Category::Aircraft, TEXT("heli"), TEXT("airfield"), 2600, 20.f, 1100.f, TEXT("air"), 88.f, 18.f, 95.f, 310.f, 1.0f, 52.f, 1, TEXT("shell"), GSMesh);
                    GS.TechTier = 3;
                    F->Units.Add(GS.Key, GS);
                }
                if (!F->Units.Contains(TEXT("airlift")))
                {
                    FWW3EntityDef AL = MakeUnit(TEXT("airlift"), TEXT("Transport Helicopter"), EWW3Category::Aircraft, TEXT("heli"), TEXT("airfield"), 800, 10.f, 520.f, TEXT("air"), 115.f, 15.f, 12.f, 170.f, 0.6f, 0.f, 1, TEXT("gun"), ALMesh);
                    AL.TransportCapacity = 6; AL.bCarryVehicles = false;
                    F->Units.Add(AL.Key, AL);
                }
            }
            // 7. Naval Task Force (skip when bNoShip in live spec, preserve live spec stats when already loaded)
            if (!F->bNoShip)
            {
                const bool bEastNav = (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") || FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV"));
                const FString LegacySubMesh = bEastNav ? TEXT("/Game/Assets/BakedModels/m_sube/m_sube/StaticMeshes/m_sube") : TEXT("/Game/Assets/BakedModels/m_subw/m_subw/StaticMeshes/m_subw");
                const FString LegacyFrgMesh = bEastNav ? TEXT("/Game/Assets/BakedModels/m_fre/m_fre/StaticMeshes/m_fre") : TEXT("/Game/Assets/BakedModels/m_frw/m_frw/StaticMeshes/m_frw");
                const FString RepSubMesh = FWW3FactionVisualRegistry::ResolveUnitReplacementMeshPath(LegacySubMesh, FK, TEXT("sub"));
                const FString RepFrgMesh = FWW3FactionVisualRegistry::ResolveUnitReplacementMeshPath(LegacyFrgMesh, FK, TEXT("ship"));
                const FString SubMesh = !RepSubMesh.IsEmpty() ? RepSubMesh : LegacySubMesh;
                const FString FrgMesh = !RepFrgMesh.IsEmpty() ? RepFrgMesh : LegacyFrgMesh;

                if (!F->Units.Contains(TEXT("carrier")) && !bLoadedLiveSpecOverlay)
                {
                    FString CName = TEXT("Fleet Aircraft Carrier");
                    if (FK == TEXT("US")) CName = TEXT("Ford-class Carrier");
                    else if (FK == TEXT("IN")) CName = TEXT("INS Vikrant Carrier");
                    else if (FK == TEXT("RU")) CName = TEXT("Kuznetsov-class Carrier");
                    else if (FK == TEXT("CN")) CName = TEXT("Fujian-class Carrier");
                    FWW3EntityDef Car = MakeUnit(TEXT("carrier"), CName, EWW3Category::Naval, TEXT("ship"), TEXT("shipyard"), 3600, 28.f, 2400.f, TEXT("heavy"), 42.f, 26.f, 45.f, 340.f, 0.8f, 0.f, 2, TEXT("flak"), TEXT("/Game/Assets/BakedModels/ship/ship/StaticMeshes/ship"));
                    Car.bAircraftCarrier = true; Car.TechTier = 3;
                    F->Units.Add(Car.Key, Car);
                }
                if (!F->Units.Contains(TEXT("sub")))
                {
                    FWW3EntityDef Sub = MakeUnit(TEXT("sub"), TEXT("Attack Submarine"), EWW3Category::Naval, TEXT("sub"), TEXT("shipyard"), 1500, 15.f, 620.f, TEXT("heavy"), 54.f, 18.f, 210.f, 340.f, 3.8f, 35.f, 0, TEXT("torp"), SubMesh);
                    Sub.bStealth = true; Sub.bSubmarine = true;
                    F->Units.Add(Sub.Key, Sub);
                }
                if (!F->Units.Contains(TEXT("ship")))
                {
                    FWW3EntityDef Shp = MakeUnit(TEXT("ship"), TEXT("Guided-Missile Destroyer"), EWW3Category::Naval, TEXT("ship"), TEXT("shipyard"), 2200, 20.f, 1450.f, TEXT("heavy"), 48.f, 22.f, 95.f, 480.f, 2.8f, 55.f, 2, TEXT("shell"), FrgMesh);
                    F->Units.Add(Shp.Key, Shp);
                }
                if (!F->Units.Contains(TEXT("lander")))
                {
                    FWW3EntityDef Lnd = MakeUnit(TEXT("lander"), TEXT("Landing Craft"), EWW3Category::Naval, TEXT("boat"), TEXT("shipyard"), 600, 8.f, 680.f, TEXT("heavy"), 74.f, 16.f, 0.f, 0.f, 1.f, 0.f, 0, TEXT("none"), TEXT("/Game/Assets/BakedModels/boat/boat/StaticMeshes/boat"));
                    Lnd.TransportCapacity = 8; Lnd.bCarryVehicles = true;
                    F->Units.Add(Lnd.Key, Lnd);
                }
            }

            // Tunnel Network & Mountain Fortress: respect live spec flags (only inject unconditionally when spec overlay absent!)
            const FString BlocTunnelMesh = FWW3FactionVisualRegistry::ResolveBuildingMeshPath(FK, TEXT("tunnel"));
            if (FWW3EntityDef* Tun = F->Buildings.Find(TEXT("tunnel")))
            {
                Tun->bTunnelNetwork = true;
                Tun->MeshKey = BlocTunnelMesh;
            }
            else if (!bLoadedLiveSpecOverlay || F->bTunnels)
            {
                FWW3EntityDef T; T.Key = TEXT("tunnel"); T.Name = TEXT("Tunnel Network"); T.Category = EWW3Category::Building; T.Cls = TEXT("building");
                T.CostFunds = 600; T.BuildTimeSec = 9.f; T.HP = 950.f; T.Armor = TEXT("bld"); T.Footprint = 45.f; T.bTunnelNetwork = true;
                T.Weapon.Damage = 18.f; T.Weapon.Range = 220.f; T.Weapon.CooldownSec = 0.5f; T.Weapon.Type = TEXT("gun"); T.Weapon.AntiAir = 1;
                T.MeshKey = BlocTunnelMesh;
                F->Buildings.Add(T.Key, T);
            }
            const FString BlocFortMesh = FWW3FactionVisualRegistry::ResolveBuildingMeshPath(FK, TEXT("fort"));
            if (FWW3EntityDef* Frt = F->Buildings.Find(TEXT("fort")))
            {
                Frt->bMountainFortress = true; Frt->bTunnelNetwork = true; Frt->TechTier = 3;
                Frt->MeshKey = BlocFortMesh;
            }
            else if (!bLoadedLiveSpecOverlay || F->bMountainFortress)
            {
                FWW3EntityDef M; M.Key = TEXT("fort"); M.Name = TEXT("Mountain Fortress"); M.Category = EWW3Category::Building; M.Cls = TEXT("building");
                M.CostFunds = F->bShiaCheapForts ? 1550 : 2600; M.BuildTimeSec = 30.f; M.HP = 5000.f; M.Armor = TEXT("bld"); M.Footprint = 57.f; M.bMountainFortress = true; M.bTunnelNetwork = true; M.TechTier = 3;
                M.Weapon.Damage = 20.f; M.Weapon.Range = 240.f; M.Weapon.CooldownSec = 0.4f; M.Weapon.Type = TEXT("gun"); M.Weapon.AntiAir = 1;
                M.MeshKey = BlocFortMesh;
                F->Buildings.Add(M.Key, M);
            }

            if (FWW3EntityDef* Bar = F->Buildings.Find(TEXT("barracks"))) { Bar->Produces.AddUnique(TEXT("spy")); }
            if (FWW3EntityDef* Fac = F->Buildings.Find(TEXT("factory")))
            {
                if (!bLoadedLiveSpecOverlay)
                {
                    Fac->Produces.AddUnique(TEXT("super_tank"));
                    Fac->Produces.AddUnique(TEXT("drone_carrier"));
                    Fac->Produces.AddUnique(TEXT("ew"));
                    Fac->Produces.AddUnique(TEXT("idome"));
                }
            }
            if (!F->bNoAir)
            {
                if (FWW3EntityDef* Air = F->Buildings.Find(TEXT("airfield")))
                {
                    if (!bLoadedLiveSpecOverlay)
                    {
                        Air->Produces.AddUnique(TEXT("gunship"));
                        Air->Produces.AddUnique(TEXT("airlift"));
                    }
                }
            }
            if (!F->bNoShip)
            {
                if (FWW3EntityDef* Shy = F->Buildings.Find(TEXT("shipyard")))
                {
                    if (!bLoadedLiveSpecOverlay)
                    {
                        Shy->Produces.AddUnique(TEXT("lander"));
                        Shy->Produces.AddUnique(TEXT("sub"));
                        Shy->Produces.AddUnique(TEXT("ship"));
                        Shy->Produces.AddUnique(TEXT("carrier"));
                    }
                }
            }
        }
    }
}

FString AWW3GameMode::GetBlocDisplayName(EWW3GeopoliticalBloc Bloc)
{
    switch (Bloc)
    {
    case EWW3GeopoliticalBloc::AxisOfResistance:   return TEXT("Axis of Resistance");
    case EWW3GeopoliticalBloc::WesternEuropean:    return TEXT("Western & European");
    case EWW3GeopoliticalBloc::Eurasian:           return TEXT("Eurasian Bloc");
    case EWW3GeopoliticalBloc::IndoPacific:        return TEXT("Indo-Pacific Bloc");
    case EWW3GeopoliticalBloc::MiddleEastRegional: return TEXT("Middle East Regional");
    }
    return TEXT("Coalition");
}

FString AWW3GameMode::GetBlocEconomyName(EWW3GeopoliticalBloc Bloc)
{
    switch (Bloc)
    {
    case EWW3GeopoliticalBloc::AxisOfResistance:   return TEXT("Hidden Tunnel Stash (+$11/s)");
    case EWW3GeopoliticalBloc::WesternEuropean:    return TEXT("Supply Drop Zone (+$11/s)");
    case EWW3GeopoliticalBloc::Eurasian:           return TEXT("State Resource Hub (+$11/s)");
    case EWW3GeopoliticalBloc::IndoPacific:        return TEXT("Trade & Tech Center (+$11/s)");
    case EWW3GeopoliticalBloc::MiddleEastRegional: return TEXT("Sovereign Energy Hub (+$11/s)");
    }
    return TEXT("Resource Hub");
}

FString AWW3GameMode::GetBlocDoctrineStepName(EWW3GeopoliticalBloc Bloc, int32 Step1To3)
{
    if (Bloc == EWW3GeopoliticalBloc::AxisOfResistance)
    {
        if (Step1To3 == 1) return TEXT("R1 Tunnel & Rubble Camo");
        if (Step1To3 == 2) return TEXT("R2 Saturation Salvo");
        return TEXT("R3 City-Wide Uprising");
    }
    if (Bloc == EWW3GeopoliticalBloc::WesternEuropean)
    {
        if (Step1To3 == 1) return TEXT("R1 Forward Recon Drone");
        if (Step1To3 == 2) return TEXT("R2 Precision Air Strike");
        return TEXT("R3 Gunship Overwatch");
    }
    if (Bloc == EWW3GeopoliticalBloc::Eurasian)
    {
        if (Step1To3 == 1) return TEXT("R1 Jamming Smoke Screen");
        if (Step1To3 == 2) return TEXT("R2 Thermobaric Rocket Volley");
        return TEXT("R3 Strategic Breakthrough");
    }
    if (Bloc == EWW3GeopoliticalBloc::MiddleEastRegional)
    {
        if (Step1To3 == 1) return TEXT("R1 Emergency Logistics");
        if (Step1To3 == 2) return TEXT("R2 Drone-Guided Strike");
        return TEXT("R3 Air-Superiority Umbrella");
    }
    if (Step1To3 == 1) return TEXT("R1 Linked Radar Sweep");
    if (Step1To3 == 2) return TEXT("R2 Counter-Battery Lock");
    return TEXT("R3 Stand-Off Missile Barrage");
}

void AWW3GameMode::PushFloatingCombatText(const FString& Text, const FVector& WorldLoc, const FLinearColor& Color, float Duration)
{
    FWW3FloatingCombatText FT;
    FT.Text = Text;
    FT.WorldLoc = WorldLoc;
    FT.Color = Color;
    FT.TimeRemaining = Duration;
    FT.TotalTime = Duration;
    FloatingTexts.Add(FT);
    if (FloatingTexts.Num() > 32) FloatingTexts.RemoveAt(0);
}

void AWW3GameMode::SpawnSmokeZone(const FVector& WorldLoc, float RadiusUU, float Duration)
{
    FWW3SmokeZone Z;
    Z.Location = WorldLoc;
    Z.RadiusUU = RadiusUU;
    Z.TimeRemaining = Duration;
    SmokeZones.Add(Z);
    for (int32 i = 0; i < 4; ++i)
    {
        const FVector Off(FMath::FRandRange(-240.f, 240.f), FMath::FRandRange(-240.f, 240.f), 50.f);
        SpawnSmokePuff(WorldLoc + Off, 380.f, FMath::Min(Duration, 6.f));
    }
}

bool AWW3GameMode::IsLocationInSmoke(const FVector& WorldLoc) const
{
    for (const FWW3SmokeZone& Z : SmokeZones)
    {
        if (FVector::DistSquared2D(Z.Location, WorldLoc) <= Z.RadiusUU * Z.RadiusUU) return true;
    }
    return false;
}

bool AWW3GameMode::DoesSmokeBlockLineOfFire(const FVector& Start, const FVector& End, FName WeaponType) const
{
    if (SmokeZones.Num() == 0) return false;
    const FString W = WeaponType.ToString().ToLower();
    const bool bDirectWeapon =
        (W == TEXT("gun") || W == TEXT("cannon") || W == TEXT("at") || W == TEXT("snipe")
         || W == TEXT("tower") || W == TEXT("flak") || W == TEXT("missile")
         || W == TEXT("rifle") || W == TEXT("sniper") || W == TEXT("mg") || W == TEXT("tank") || W == TEXT("auto") || W == TEXT("ap"));
    if (!bDirectWeapon) return false;

    const FVector2D A(Start.X, Start.Y);
    const FVector2D B(End.X, End.Y);
    const FVector2D AB = B - A;
    const float LenSq = static_cast<float>(AB.SizeSquared());

    for (const FWW3SmokeZone& Z : SmokeZones)
    {
        const FVector2D C(Z.Location.X, Z.Location.Y);
        float T = 0.f;
        if (LenSq > 1.f)
        {
            T = FMath::Clamp(static_cast<float>(FVector2D::DotProduct(C - A, AB)) / LenSq, 0.f, 1.f);
        }
        const FVector2D Closest = A + AB * T;
        if (FVector2D::DistSquared(Closest, C) <= Z.RadiusUU * Z.RadiusUU)
        {
            return true;
        }
    }
    return false;
}

bool AWW3GameMode::IsNearFriendlyRevetment(int32 TeamId, EWW3RevetmentKind Kind, const FVector& WorldLoc) const
{
    for (const FWW3RevetmentZone& R : RevetmentZones)
    {
        if (R.Team == TeamId && R.Kind == Kind && FVector::DistSquared2D(R.Location, WorldLoc) <= R.RadiusUU * R.RadiusUU)
        {
            return true;
        }
    }
    return false;
}

void AWW3GameMode::TickTacticalZones(float Dt)
{
    for (int32 i = FloatingTexts.Num() - 1; i >= 0; --i)
    {
        FloatingTexts[i].TimeRemaining -= Dt;
        FloatingTexts[i].WorldLoc.Z += 75.f * Dt;
        if (FloatingTexts[i].TimeRemaining <= 0.f) FloatingTexts.RemoveAt(i);
    }
    for (int32 i = SmokeZones.Num() - 1; i >= 0; --i)
    {
        SmokeZones[i].TimeRemaining -= Dt;
        if (FMath::FRand() < Dt * 1.4f)
        {
            SpawnSmokePuff(SmokeZones[i].Location + FVector(FMath::FRandRange(-260.f, 260.f), FMath::FRandRange(-260.f, 260.f), 45.f), 320.f, 2.5f);
        }
        if (SmokeZones[i].TimeRemaining <= 0.f) SmokeZones.RemoveAt(i);
    }
    for (int32 i = RevetmentZones.Num() - 1; i >= 0; --i)
    {
        RevetmentZones[i].TimeRemaining -= Dt;
        RevetmentZones[i].InterceptCooldown = FMath::Max(0.f, RevetmentZones[i].InterceptCooldown - Dt);
        if (RevetmentZones[i].TimeRemaining <= 0.f) RevetmentZones.RemoveAt(i);
    }
    for (int32 i = ReconScanZones.Num() - 1; i >= 0; --i)
    {
        ReconScanZones[i].TimeRemaining -= Dt;
        if (ReconScanZones[i].TimeRemaining <= 0.f) ReconScanZones.RemoveAt(i);
    }
}

void AWW3GameMode::AwardGeneralXP(int32 TeamId, int32 XPAmount, float BPAmount)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return;
    T->GeneralXP += XPAmount;
    T->BattlePoints = FMath::Min(999.f, T->BattlePoints + BPAmount);

    if (UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr)
    {
        const int32 GainedGP = TechSys->AwardGeneralXP(TeamId, XPAmount);
        T->GeneralRank = TechSys->GetGeneralRank(TeamId);
        T->GeneralPoints = TechSys->GetGeneralPoints(TeamId);
        if (GainedGP > 0 && TeamId == 0)
        {
            AWW3Entity* HQ = FindHQ(0);
            PushTacticalAlert(FString::Printf(TEXT("PROMOTED: GENERAL RANK %d"), T->GeneralRank),
                FString::Printf(TEXT("+%d General Point(s)"), GainedGP),
                HQ ? HQ->GetActorLocation() : FVector::ZeroVector, FLinearColor(1.f, 0.84f, 0.24f, 1.f), 8.f);
        }
        return;
    }

    static const int32 RankThresh[9] = { 0, 1200, 3200, 6400, 11000, 18000, 28000, 42000, 60000 };
    int32 NewRank = 1;
    for (int32 r = 8; r >= 0; --r)
    {
        if (T->GeneralXP >= RankThresh[r]) { NewRank = r + 1; break; }
    }
    if (NewRank > T->GeneralRank)
    {
        T->GeneralPoints += (NewRank - T->GeneralRank);
        T->GeneralRank = NewRank;
        if (TeamId == 0)
        {
            AWW3Entity* HQ = FindHQ(0);
            PushTacticalAlert(FString::Printf(TEXT("PROMOTED: GENERAL RANK %d"), NewRank), TEXT("+1 General Power Point"), HQ ? HQ->GetActorLocation() : FVector::ZeroVector, FLinearColor(1.f, 0.84f, 0.24f, 1.f), 8.f);
        }
    }
}

bool AWW3GameMode::TryUseAirborneDrop(int32 TeamId, const FVector& Target, FString* OutMsg)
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
    if (T->AirborneCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Airborne ready in %.0fs"), T->AirborneCooldown); return false; }
    T->AirborneCooldown = 95.f;
    UWorld* W = GetWorld();
    const FWW3FactionDef* Fac = GetTeamFaction(TeamId);
    const bool bHasAT = Fac && Fac->Units.Contains(TEXT("at"));
    for (int32 i = 0; i < 3; ++i)
    {
        const float Dx = SimRandRange(W, -380.f, 380.f);
        const float Dy = SimRandRange(W, -380.f, 380.f);
        const FVector Pt = Target + FVector(Dx, Dy, 0.f);
        SpawnEntity(TeamId, (i == 2 && bHasAT) ? TEXT("at") : TEXT("inf"), false, Pt, true, TeamId == 0 ? 0.f : 180.f);
    }
    SpawnSmokeZone(Target, 550.f, 8.f);
    PushTacticalAlert(TEXT("AIRBORNE DROP"), TEXT("3 paratrooper squads deployed"), Target, FLinearColor(0.32f, 0.86f, 0.98f, 1.f), 7.f);
    if (OutMsg) *OutMsg = TEXT("AIRBORNE DROP: 3 paratrooper fireteams deployed!");
    return true;
}

bool AWW3GameMode::TryUseAreaRepair(int32 TeamId, const FVector& Target, FString* OutMsg)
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
    if (T->RepairPowerCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Field Repair ready in %.0fs"), T->RepairPowerCooldown); return false; }
    T->RepairPowerCooldown = 80.f;
    int32 Fixed = 0;
    TArray<AWW3Entity*> Nearby;
    QueryEntitiesInRadius(Target, 1800.f, Nearby);
    for (AWW3Entity* E : Nearby)
    {
        if (IsValid(E) && E->IsAlive() && E->Team == TeamId)
        {
            E->Health = FMath::Min(E->MaxHealth, E->Health + E->MaxHealth * 0.55f);
            E->Ammo = E->MaxAmmo;
            ++Fixed;
        }
    }
    SpawnImpactFX(Target + FVector(0, 0, 90.f), 420.f, FLinearColor(0.24f, 0.94f, 0.48f, 1.f), 1.2f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("FIELD REPAIR: Restored %d friendly unit(s) + ammo!"), Fixed);
    return true;
}

bool AWW3GameMode::TryUseBunkerBuster(int32 TeamId, const FVector& Target, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return false;
    if (MatchMode != EWW3MatchMode::TestRange)
    {
        const float LullSec = UWW3SpecDatabase::GetOrDefault(this)->Powers.BunkerBusterLullSec;
        if (MatchTime < LullSec)
        {
            if (OutMsg) *OutMsg = FString::Printf(TEXT("Bunker Buster unlocks in %.0fs"), LullSec - MatchTime);
            return false;
        }
    }
    if (T->BunkerBusterCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Bunker Buster ready in %.0fs"), T->BunkerBusterCooldown); return false; }
    T->BunkerBusterCooldown = 120.f;

    const FVector Origin = Target + FVector((TeamId == 0 ? -7200.f : 7200.f), 0.f, 4200.f);
    const bool bTrackRide = bRideMissileArmed;
    TWeakObjectPtr<AWW3GameMode> WeakGM(this);
    SpawnOffMapBallisticStrike(
        Origin, Target, TEXT("bb"), bTrackRide ? 3.4f : 2.1f, 2600.f, true, bTrackRide,
        [WeakGM, TeamId](AWW3ProjectileActor*, const FVector& HitPos, const FVector& HitDir, bool)
        {
            if (AWW3GameMode* LocalGM = WeakGM.Get())
            {
                LocalGM->ApplyDeferredBallisticExplosion(
                    TeamId, nullptr, HitPos, HitDir,
                    920.f, 650.f, 1600.f, TEXT("bb"), 3,
                    640.f, 820.f, 1.2f);
                LocalGM->PushTacticalAlert(TEXT("BUNKER BUSTER IMPACT"), TEXT("Deep-penetrating warhead detonated"), HitPos, FLinearColor(1.f, 0.42f, 0.14f, 1.f), 8.f);
            }
        });
    RecordSoundtrackStrike(Target);
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->NotifySoundtrackEvent(EWW3SoundtrackEvent::MajorStrike);
    }
    PushTacticalAlert(TEXT("BUNKER BUSTER INBOUND"), TEXT("Deep-penetrating ordnance launched"), Target, FLinearColor(1.f, 0.42f, 0.14f, 1.f), 6.f);
    if (OutMsg) *OutMsg = TEXT("BUNKER BUSTER: Deep-penetrating warhead inbound!");
    return true;
}

bool AWW3GameMode::TryUseNationPower(int32 TeamId, const FVector& Target, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F) return false;
    if (MatchMode != EWW3MatchMode::TestRange)
    {
        const float LullSec = UWW3SpecDatabase::GetOrDefault(this)->Powers.PowerOpeningLullSec;
        if (MatchTime < LullSec)
        {
            if (OutMsg) *OutMsg = FString::Printf(TEXT("National Power unlocks in %.0fs"), LullSec - MatchTime);
            return false;
        }
    }
    if (T->NationPowerCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Nation Power ready in %.0fs"), T->NationPowerCooldown); return false; }
    T->NationPowerCooldown = 110.f;
    const FString PowName = F->GeneralPowers.Num() > 0 ? F->GeneralPowers[0].Name : F->BlocSignatureName;

    // Route each bloc's National Power through a genuinely asymmetric commander perk simulation effect
    EWW3CommanderPerkId MappedPerk = EWW3CommanderPerkId::FPVDroneSwarm;
    if (F->Bloc == EWW3GeopoliticalBloc::AxisOfResistance)        MappedPerk = EWW3CommanderPerkId::FPVDroneSwarm;
    else if (F->Bloc == EWW3GeopoliticalBloc::WesternEuropean)    MappedPerk = EWW3CommanderPerkId::PrecisionCruiseSalvo;
    else if (F->Bloc == EWW3GeopoliticalBloc::Eurasian)           MappedPerk = EWW3CommanderPerkId::EWBlackoutPulse;
    else if (F->Bloc == EWW3GeopoliticalBloc::MiddleEastRegional) MappedPerk = EWW3CommanderPerkId::PrecisionCruiseSalvo;
    else                                                          MappedPerk = EWW3CommanderPerkId::PrecisionCruiseSalvo;

    FString EffectMsg;
    ExecuteCommanderPerkEffect(TeamId, MappedPerk, Target, &EffectMsg);
    PushTacticalAlert(TEXT("NATIONAL POWER"), PowName, Target, F->Color, 8.f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("%s: %s"), *PowName.ToUpper(), *EffectMsg);
    return true;
}

bool AWW3GameMode::TryBuildRevetment(int32 TeamId, EWW3RevetmentKind Kind, const FVector& Loc, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T || Kind == EWW3RevetmentKind::None) return false;
    const int32 Cost = 320;
    if (T->Funds < Cost) { if (OutMsg) *OutMsg = TEXT("Need $320 for Field Revetment"); return false; }
    T->Funds -= Cost;
    FWW3RevetmentZone Z;
    Z.Team = TeamId;
    Z.Kind = Kind;
    Z.Location = Loc;
    Z.RadiusUU = (Kind == EWW3RevetmentKind::ElectronicWarfare) ? 2900.f : 1450.f;
    Z.TimeRemaining = 180.f;
    RevetmentZones.Add(Z);
    const TCHAR* Name = (Kind == EWW3RevetmentKind::Repair) ? TEXT("REV:REP (+12HP/s + Ammo)")
        : (Kind == EWW3RevetmentKind::ElectronicWarfare ? TEXT("REV:EW (Drone/Missile Jam)")
        : (Kind == EWW3RevetmentKind::AntiAir ? TEXT("REV:AA Fortification") : TEXT("REV:AT Fortification")));
    SpawnImpactFX(Loc + FVector(0, 0, 50.f), 260.f, FLinearColor(0.32f, 0.88f, 0.56f, 1.f), 1.0f);
    PushFloatingCombatText(Name, Loc + FVector(0, 0, 140.f), FLinearColor(0.32f, 0.96f, 0.56f, 1.f), 2.2f);

    // Spawn visible 3D Field Revetment sandbag ring + equipment hub on the terrain!
    if (UWorld* W = GetWorld())
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        UStaticMesh* SB = ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
        const bool bIsEW = (Kind == EWW3RevetmentKind::ElectronicWarfare);
        UStaticMesh* Hub = bIsEW
            ? ResolveMesh(TEXT("/Game/Assets/BakedModels/b_radar/b_radar/StaticMeshes/b_radar"), NAME_None)
            : ResolveMesh(TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container"), NAME_None);
        const bool bHubIsRealAsset = (Hub != nullptr);
        if (!Hub) Hub = bIsEW ? CylinderMesh.Get() : CubeMesh.Get();
        const FLinearColor RingCol = (Kind == EWW3RevetmentKind::Repair) ? FLinearColor(0.24f, 0.96f, 0.48f, 0.72f)
            : (bIsEW ? FLinearColor(0.68f, 0.46f, 1.f, 0.72f) : FLinearColor(0.96f, 0.78f, 0.24f, 0.72f));

        if (AActor* RevAct = W->SpawnActor<AActor>(AActor::StaticClass(), Loc, FRotator::ZeroRotator, P))
        {
            USceneComponent* RRoot = NewObject<USceneComponent>(RevAct, TEXT("RevRoot"));
            RevAct->SetRootComponent(RRoot);
            RRoot->RegisterComponent();

            // Glowing tactical radius ring on ground
            if (PlaneMesh)
            {
                UStaticMeshComponent* Ring = NewObject<UStaticMeshComponent>(RevAct);
                Ring->SetupAttachment(RRoot);
                Ring->SetStaticMesh(PlaneMesh);
                Ring->SetRelativeLocation(FVector(0.f, 0.f, 10.f));
                Ring->SetRelativeScale3D(FVector(6.2f, 6.2f, 1.f));
                Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                if (UMaterialInterface* RM = GetTacticalRingMaterial())
                {
                    UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RM, RevAct);
                    MID->SetVectorParameterValue(TEXT("Color"), RingCol);
                    Ring->SetMaterial(0, MID);
                }
                Ring->RegisterComponent();
            }
            // 4 sandbag perimeter walls
            if (SB)
            {
                for (int32 s = 0; s < 4; ++s)
                {
                    const float Ang = s * 90.f;
                    const float Rad = FMath::DegreesToRadians(Ang);
                    UStaticMeshComponent* Wall = NewObject<UStaticMeshComponent>(RevAct);
                    Wall->SetupAttachment(RRoot);
                    Wall->SetStaticMesh(SB);
                    Wall->SetRelativeLocation(FVector(FMath::Cos(Rad) * 260.f, FMath::Sin(Rad) * 260.f, 0.f));
                    Wall->SetRelativeRotation(FRotator(0.f, Ang + 90.f, 0.f));
                    Wall->SetRelativeScale3D(FVector(1.6f));
                    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                    Wall->RegisterComponent();
                }
            }
            // Center equipment hub (verified b_radar for EW revetment, military container for repair/AT/AA)
            if (Hub)
            {
                UStaticMeshComponent* Core = NewObject<UStaticMeshComponent>(RevAct);
                Core->SetupAttachment(RRoot);
                Core->SetStaticMesh(Hub);
                if (bIsEW && bHubIsRealAsset)
                {
                    const FBox B = Hub->GetBounds().GetBox();
                    const FVector Sz = B.GetSize();
                    const float MaxH = FMath::Max3<float>((float)Sz.X, (float)Sz.Y, 1.f);
                    const float Sc = 260.f / MaxH;
                    Core->SetRelativeScale3D(FVector(Sc));
                    Core->SetRelativeLocation(FVector(0.f, 0.f, -(float)B.Min.Z * Sc));
                }
                else
                {
                    Core->SetRelativeLocation(FVector(0.f, 0.f, bIsEW ? 120.f : 10.f));
                    Core->SetRelativeScale3D(bIsEW ? FVector(0.55f, 0.55f, 2.4f) : FVector(0.85f));
                    if (UMaterialInterface* CM = GetMilContainerMaterial()) Core->SetMaterial(0, CM);
                }
                Core->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Core->RegisterComponent();
            }
            BattlefieldProps.Add(RevAct);
        }
    }
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Deployed %s ($320)"), Name);
    return true;
}

bool AWW3GameMode::TryBuyVehicleKit(AWW3Entity* Unit, EWW3VehicleKit Kit, FString* OutMsg)
{
    if (!Unit || !Unit->IsAlive() || Unit->Def.Category != EWW3Category::Vehicle) { if (OutMsg) *OutMsg = TEXT("Select a vehicle/tank"); return false; }
    FWW3TeamState* T = GetTeam(Unit->Team);
    if (!T || T->Funds < 250.f) { if (OutMsg) *OutMsg = TEXT("Need $250 for Vehicle Field Kit"); return false; }
    if (!Unit->ApplyVehicleKit(Kit)) { if (OutMsg) *OutMsg = TEXT("Kit already installed"); return false; }
    T->Funds -= 250.f;
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Installed vehicle field kit on %s ($250)"), *Unit->Def.Name);
    return true;
}

bool AWW3GameMode::TryBuyInfantryKit(AWW3Entity* Unit, EWW3InfantryKit Kit, FString* OutMsg)
{
    if (!Unit || !Unit->IsAlive() || Unit->Def.Category != EWW3Category::Infantry || Kit == EWW3InfantryKit::None)
    {
        if (OutMsg) *OutMsg = TEXT("Select an infantry squad");
        return false;
    }
    FWW3TeamState* T = GetTeam(Unit->Team);
    if (!T || T->Funds < 120.f)
    {
        if (OutMsg) *OutMsg = TEXT("Need $120 for Infantry Field Kit");
        return false;
    }
    if (!Unit->ApplyInfantryKit(Kit))
    {
        if (OutMsg) *OutMsg = TEXT("Infantry kit already equipped");
        return false;
    }
    T->Funds -= 120.f;
    const TCHAR* KitLabel = (Kit == EWW3InfantryKit::Thermobaric) ? TEXT("Thermobaric Breacher")
        : ((Kit == EWW3InfantryKit::AntiDrone) ? TEXT("Anti-Drone Jammer") : TEXT("Anti-Tank Launcher"));
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Equipped %s on %s ($120)"), KitLabel, *Unit->Def.Name);
    return true;
}

bool AWW3GameMode::TryBuyRoofTurret(AWW3Entity* Unit, EWW3RoofTurret Turret, FString* OutMsg)
{
    if (!Unit || !Unit->IsAlive() || Unit->Def.Category != EWW3Category::Vehicle) { if (OutMsg) *OutMsg = TEXT("Select heavy armor"); return false; }
    FWW3TeamState* T = GetTeam(Unit->Team);
    if (!T || T->Funds < 650.f) { if (OutMsg) *OutMsg = TEXT("Need $650 for Modular Roof Turret"); return false; }
    if (!Unit->ApplyRoofTurret(Turret)) { if (OutMsg) *OutMsg = TEXT("Roof turret already mounted"); return false; }
    T->Funds -= 650.f;
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Mounted modular roof turret on %s ($650)"), *Unit->Def.Name);
    return true;
}

bool AWW3GameMode::TryUnlockTechTier(int32 TeamId, int32 TierIdx, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!T || !TechSys) return false;

    // Map legacy HUD indices (0/1 -> Tech Tier 2, 2/3 -> Tech Tier 3) to strict sequential TargetTier (2 or 3)
    const int32 TargetTier = (TierIdx >= 2) ? 3 : 2;
    const bool bHasPrereqBld = (TargetTier == 2) ? HasBuilding(TeamId, TEXT("factory")) : HasBuilding(TeamId, TEXT("airfield"));
    const int32 QualifyingTowns = TownSys
        ? TownSys->GetTeamTownCountAtOrAboveTier(TeamId, (TargetTier == 2) ? EWW3TownTier::LogisticsTown : EWW3TownTier::RegionalHub)
        : 0;

    FString Reason;
    const bool bOk = TechSys->TryUnlockTechTier(TeamId, TargetTier, bHasPrereqBld, QualifyingTowns, T->Funds, Reason);
    if (!bOk)
    {
        if (OutMsg) *OutMsg = Reason;
        return false;
    }

    SyncTeamTechAndTownState(TeamId);
    if (TargetTier == 2)
    {
        PushTacticalAlert(TEXT("TECH TIER 2 UNLOCKED"), TEXT("Armor, Artillery, IFVs, AA & War Factory unlocked"),
            FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : FVector::ZeroVector, FLinearColor(0.32f, 0.86f, 0.98f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("TECH TIER 2 UNLOCKED: Heavy Ground & Air/Fire systems online!");
    }
    else
    {
        PushTacticalAlert(TEXT("TECH TIER 3: TOTAL WAR"), TEXT("Super-Units, Jets, Strike Centers & Strategic Postures unlocked"),
            FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : FVector::ZeroVector, FLinearColor(0.98f, 0.72f, 0.22f, 1.f), 9.f);
        if (OutMsg) *OutMsg = TEXT("TECH TIER 3 TOTAL WAR UNLOCKED! Super-units & Postures active!");
    }
    return true;
}

bool AWW3GameMode::TryUnlockTechFork(int32 TeamId, bool bAirFire, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    if (!T || !TechSys)
    {
        if (OutMsg) *OutMsg = TEXT("Tech subsystem unavailable");
        return false;
    }

    FString Reason;
    const bool bOk = TechSys->TryUnlockTechFork(TeamId, bAirFire, T->Funds, Reason);
    if (!bOk)
    {
        if (OutMsg) *OutMsg = Reason;
        return false;
    }

    SyncTeamTechAndTownState(TeamId);
    T->bTechHeavyGround = TechSys->HasTechHeavyGround(TeamId);
    T->bTechAirFire = TechSys->HasTechAirFire(TeamId);
    const FVector HQLoc = FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : FVector::ZeroVector;
    if (bAirFire)
    {
        PushTacticalAlert(TEXT("TECH FORK: AIR & FIRE SUPPORT"), TEXT("+10% Air/Arty/Drone range unlocked"), HQLoc, FLinearColor(0.32f, 0.86f, 0.98f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("AIR & FIRE SUPPORT FORK UNLOCKED (+10% Air/Arty/Drone range)");
    }
    else
    {
        PushTacticalAlert(TEXT("TECH FORK: HEAVY GROUND"), TEXT("+10% Tank & APC armor HP unlocked"), HQLoc, FLinearColor(0.95f, 0.72f, 0.24f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("HEAVY GROUND FORK UNLOCKED (+10% Tank/APC HP)");
    }
    return true;
}

bool AWW3GameMode::TryUnlockBlocUpgrade(int32 TeamId, FName UpgradeId, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    if (!T || !TechSys)
    {
        if (OutMsg) *OutMsg = TEXT("Tech subsystem unavailable");
        return false;
    }

    FString Reason;
    const bool bOk = TechSys->TryUnlockBlocUpgrade(TeamId, UpgradeId, T->Funds, Reason);
    if (!bOk)
    {
        if (OutMsg) *OutMsg = Reason;
        return false;
    }

    T->ResearchedUpgrades.AddUnique(UpgradeId);
    SyncTeamTechAndTownState(TeamId);
    const FWW3BlocUpgradeSpec* Spec = TechSys->FindBlocUpgradeSpec(UpgradeId);
    const FString UpgName = Spec ? Spec->DisplayName : UpgradeId.ToString();
    const FString UpgDesc = Spec ? Spec->Description : FString();
    PushTacticalAlert(TEXT("BLOC UPGRADE COMPLETE"), UpgName,
        FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : FVector::ZeroVector,
        FLinearColor(0.36f, 0.92f, 0.62f, 1.f), 8.f);
    if (OutMsg) *OutMsg = UpgDesc.IsEmpty() ? FString::Printf(TEXT("Unlocked %s"), *UpgName) : FString::Printf(TEXT("Unlocked %s: %s"), *UpgName, *UpgDesc);
    return true;
}

bool AWW3GameMode::TryUnlockBlocDoctrine(int32 TeamId, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    if (!T || !F || !TechSys) return false;

    const TArray<FWW3CommanderPerkDef> Avail = TechSys->GetAvailablePerksForTeam(TeamId);
    for (const FWW3CommanderPerkDef& Def : Avail)
    {
        if (TechSys->HasPerk(TeamId, Def.PerkId)) continue;
        FString Reason;
        if (TechSys->TryUnlockPerk(TeamId, Def.PerkId, Reason))
        {
            T->BlocDoctrineLevel = FMath::Min(3, T->BlocDoctrineLevel + 1);
            SyncTeamTechAndTownState(TeamId);
            PushTacticalAlert(TEXT("COMMANDER PERK UNLOCKED"), Def.DisplayName,
                FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : FVector::ZeroVector, F->Color, 8.f);
            if (OutMsg) *OutMsg = FString::Printf(TEXT("UNLOCKED %s: %s"), *Def.DisplayName, *Def.Description);
            return true;
        }
        else if (OutMsg && OutMsg->IsEmpty())
        {
            *OutMsg = Reason;
        }
    }
    if (OutMsg && OutMsg->IsEmpty()) *OutMsg = TEXT("No unlockable Commander Perks available at current Tech Tier / General Points");
    return false;
}

bool AWW3GameMode::TrySetStrategicPosture(int32 TeamId, EWW3StrategicPosture Posture, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return false;
    if (!T->bTechTotalWar) { if (OutMsg) *OutMsg = TEXT("Unlock Tier 3 Total War ($2400) first"); return false; }
    T->ActivePosture = Posture;
    const TCHAR* Name = (Posture == EWW3StrategicPosture::Blitz) ? TEXT("BLITZ (+15% Speed, +10% DMG)")
        : (Posture == EWW3StrategicPosture::HoldTheLine ? TEXT("HOLD THE LINE (-18% DMG Taken)") : TEXT("DEEP STRIKE (+25% Power Cooldown Speed)"));
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Strategic Posture -> %s"), Name);
    return true;
}

bool AWW3GameMode::TrySelectBattlePlan(int32 TeamId, EWW3BattlePlan Plan, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return false;
    if (!T->bTechTotalWar) { if (OutMsg) *OutMsg = TEXT("Unlock Tier 3 Total War ($2400) first"); return false; }
    if (T->PermanentPlan != EWW3BattlePlan::None) { if (OutMsg) *OutMsg = TEXT("Permanent Battle Plan already committed"); return false; }
    T->PermanentPlan = Plan;
    const TCHAR* Name = (Plan == EWW3BattlePlan::DeepStrikeDoctrine) ? TEXT("Deep-Strike Doctrine (+18% Air/Arty DMG)") : TEXT("Total Mobilization (+25% Production Speed)");
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Committed Battle Plan: %s"), Name);
    return true;
}

bool AWW3GameMode::TryExecuteHighStakesOrder(int32 TeamId, int32 OrderIdx, AWW3Entity* TargetBld, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    if (!T) return false;
    if (OrderIdx == 0) // Surge Production (120s CD)
    {
        if (T->SurgeOrderCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Surge Production ready in %.0fs"), T->SurgeOrderCooldown); return false; }
        if (T->SurgeProdTimer > 0.f || T->SurgeRetoolTimer > 0.f) { if (OutMsg) *OutMsg = TEXT("Surge Production active/retooling"); return false; }
        T->SurgeProdTimer = 30.f;
        T->SurgeOrderCooldown = 120.f;
        if (OutMsg) *OutMsg = TEXT("HIGH-STAKES: SURGE PRODUCTION! (2x build speed for 30s, then 20s retool pause)");
        return true;
    }
    if (OrderIdx == 1) // +$2000 Emergency Fund (150s CD)
    {
        if (T->EmergencyFundCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Emergency Fund ready in %.0fs"), T->EmergencyFundCooldown); return false; }
        if (T->EmergencyFundPenaltyTimer > 0.f) { if (OutMsg) *OutMsg = TEXT("Emergency War Fund already active"); return false; }
        T->Funds += 2000.f;
        T->EmergencyFundPenaltyTimer = 60.f;
        T->EmergencyFundCooldown = 150.f;
        if (OutMsg) *OutMsg = TEXT("HIGH-STAKES: +$2,000 EMERGENCY FUND (-50% passive income for 60s)");
        return true;
    }
    if (OrderIdx == 2) // Deny Position (60s CD)
    {
        if (T->DenyPositionCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Deny Position ready in %.0fs"), T->DenyPositionCooldown); return false; }
        if (!TargetBld || !TargetBld->IsAlive() || !TargetBld->IsBuilding() || TargetBld->Team != TeamId || TargetBld->Def.Key == TEXT("hq"))
        {
            if (OutMsg) *OutMsg = TEXT("Select a non-HQ friendly building to scuttled-blast");
            return false;
        }
        T->DenyPositionCooldown = 60.f;
        const FVector Loc = TargetBld->GetActorLocation();
        SpawnImpactFX(Loc + FVector(0, 0, 120.f), 850.f, FLinearColor(1.f, 0.35f, 0.08f, 1.f), 1.5f);
        SpawnScorchMark(FVector(Loc.X, Loc.Y, 5.2f), 900.f);
        TriggerCameraShake(Loc, 1.1f);
        int32 Hits = 0;
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(Loc, 1250.f, Nearby);
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(TeamId, E->Team))
            {
                E->ApplyHit(650.f, nullptr, TEXT("boom"));
                ++Hits;
            }
        }
        TargetBld->ApplyHit(TargetBld->MaxHealth * 2.f, nullptr, TEXT("demo"));
        if (OutMsg) *OutMsg = FString::Printf(TEXT("DENY POSITION! Scuttled structure blasted %d enemy unit(s)!"), Hits);
        return true;
    }
    return false;
}

bool AWW3GameMode::TryUseBlocSignature(int32 TeamId, const FVector& Target, FString* OutMsg)
{
    FWW3TeamState* T = GetTeam(TeamId);
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!T || !F) return false;
    if (T->BlocSignatureCooldown > 0.f) { if (OutMsg) *OutMsg = FString::Printf(TEXT("%s ready in %.0fs"), *F->BlocSignatureName, T->BlocSignatureCooldown); return false; }
    if (T->Funds < F->BlocSignatureCost) { if (OutMsg) *OutMsg = FString::Printf(TEXT("Need $%d for %s"), F->BlocSignatureCost, *F->BlocSignatureName); return false; }
    T->Funds -= F->BlocSignatureCost;
    T->BlocSignatureCooldown = 75.f;

    // Route bloc signature through genuinely asymmetric commander perk execution
    EWW3CommanderPerkId SigPerk = EWW3CommanderPerkId::TunnelAmbushDeploy;
    if (F->Bloc == EWW3GeopoliticalBloc::AxisOfResistance)        SigPerk = EWW3CommanderPerkId::TunnelAmbushDeploy;
    else if (F->Bloc == EWW3GeopoliticalBloc::WesternEuropean)    SigPerk = EWW3CommanderPerkId::MobileIronDome;
    else if (F->Bloc == EWW3GeopoliticalBloc::Eurasian)           SigPerk = EWW3CommanderPerkId::EWBlackoutPulse;
    else if (F->Bloc == EWW3GeopoliticalBloc::MiddleEastRegional) SigPerk = EWW3CommanderPerkId::MobileIronDome;
    else                                                          SigPerk = EWW3CommanderPerkId::FieldSalvageRecovery;

    FString EffectMsg;
    ExecuteCommanderPerkEffect(TeamId, SigPerk, Target, &EffectMsg);
    PushTacticalAlert(TEXT("SIGNATURE DEPLOYED"), F->BlocSignatureName, Target, F->Color, 8.f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("SIGNATURE: %s — %s"), *F->BlocSignatureName, *EffectMsg);
    return true;
}

bool AWW3GameMode::TryBuyBlocEconomy(int32 TeamId, FString* OutMsg)
{
    // Legacy invisible BlocEconBuilt clicker retired: redirect cleanly to upgrade the player's lowest-tier owned Town!
    UWorld* W = GetWorld();
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!TownSys)
    {
        if (OutMsg) *OutMsg = TEXT("Town economy unavailable");
        return false;
    }

    int32 BestTownId = INDEX_NONE;
    int32 LowestTierVal = 99;
    for (const FWW3TownRecord& TR : TownSys->GetTowns())
    {
        if (TR.OwnerTeam != TeamId || TR.bRazed || TR.bUpgrading) continue;
        const int32 TV = static_cast<int32>(TR.Tier);
        if (TV < static_cast<int32>(EWW3TownTier::RegionalHub) && TV < LowestTierVal)
        {
            LowestTierVal = TV;
            BestTownId = TR.TownId;
        }
    }
    if (BestTownId == INDEX_NONE)
    {
        if (OutMsg) *OutMsg = TEXT("No upgradeable owned Town available (capture a Town or wait for active upgrade)");
        return false;
    }
    return TryUpgradeTownWithReason(TeamId, BestTownId, OutMsg);
}

bool AWW3GameMode::TryUnlockOrActivateCommanderPerk(int32 TeamId, EWW3CommanderPerkId PerkId, const FVector& TargetWorldLoc)
{
    FWW3TeamState* T = GetTeam(TeamId);
    UWorld* W = GetWorld();
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    if (!T || !TechSys || PerkId == EWW3CommanderPerkId::None) return false;

    const FWW3CommanderPerkDef* Def = TechSys->FindPerkDef(PerkId);
    if (!Def) return false;

    FString Reason;
    if (!TechSys->HasPerk(TeamId, PerkId))
    {
        if (!TechSys->TryUnlockPerk(TeamId, PerkId, Reason))
        {
            if (TeamId == 0 && !Reason.IsEmpty())
            {
                PushTacticalAlert(TEXT("PERK LOCKED"), Reason, TargetWorldLoc, FLinearColor(0.98f, 0.42f, 0.20f, 1.f), 5.f);
            }
            return false;
        }
        SyncTeamTechAndTownState(TeamId);
        if (Def->bPassive)
        {
            PushTacticalAlert(TEXT("PERK UNLOCKED"), Def->DisplayName,
                FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : TargetWorldLoc, FLinearColor(0.32f, 0.92f, 0.56f, 1.f), 8.f);
            return true;
        }
        // Active perk: if activation is ready and affordable right now, fire immediately as well!
        FString ActReason;
        if (TechSys->ConsumePerkActivation(TeamId, PerkId, T->Funds, ActReason))
        {
            ExecuteCommanderPerkEffect(TeamId, PerkId, TargetWorldLoc, nullptr);
            SyncTeamTechAndTownState(TeamId);
        }
        else
        {
            PushTacticalAlert(TEXT("PERK UNLOCKED"), Def->DisplayName,
                FindHQ(TeamId) ? FindHQ(TeamId)->GetActorLocation() : TargetWorldLoc, FLinearColor(0.32f, 0.88f, 0.98f, 1.f), 7.f);
        }
        return true;
    }

    if (Def->bPassive)
    {
        return false; // Already unlocked passive perk
    }

    if (!TechSys->ConsumePerkActivation(TeamId, PerkId, T->Funds, Reason))
    {
        if (TeamId == 0 && !Reason.IsEmpty())
        {
            PushTacticalAlert(TEXT("PERK ON COOLDOWN"), Reason, TargetWorldLoc, FLinearColor(0.95f, 0.72f, 0.24f, 1.f), 5.f);
        }
        return false;
    }

    const bool bExec = ExecuteCommanderPerkEffect(TeamId, PerkId, TargetWorldLoc, nullptr);
    SyncTeamTechAndTownState(TeamId);
    return bExec;
}

bool AWW3GameMode::ExecuteCommanderPerkEffect(int32 TeamId, EWW3CommanderPerkId PerkId, const FVector& TargetWorldLoc, FString* OutMsg)
{
    UWorld* W = GetWorld();
    const FWW3FactionDef* Fac = GetTeamFaction(TeamId);
    const FLinearColor TeamCol = Fac ? Fac->Color : FLinearColor(0.32f, 0.88f, 0.98f, 1.f);

    switch (PerkId)
    {
    case EWW3CommanderPerkId::OrbitalReconScan:
    {
        FWW3ReconScanZone Zone;
        Zone.Team = TeamId;
        Zone.Location = TargetWorldLoc;
        Zone.RadiusUU = 3200.f;
        Zone.TimeRemaining = 20.f;
        ReconScanZones.Add(Zone);
        if (UWW3FogOfWarSubsystem* FoW = W ? W->GetSubsystem<UWW3FogOfWarSubsystem>() : nullptr)
        {
            if (TeamId == 0) FoW->StampVision(TargetWorldLoc, 3200.f);
        }
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(TargetWorldLoc, 3200.f, Nearby);
        int32 RevealedCount = 0;
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(TeamId, E->Team) && E->Def.bStealth)
            {
                E->RevealStealth(20.f);
                ++RevealedCount;
            }
        }
        SpawnImpactFX(TargetWorldLoc + FVector(0.f, 0.f, 110.f), 920.f, FLinearColor(0.24f, 0.86f, 1.f, 1.f), 2.2f);
        PushFloatingCombatText(TEXT("ORBITAL RECON SCAN (20s)"), TargetWorldLoc + FVector(0.f, 0.f, 220.f), FLinearColor(0.28f, 0.90f, 1.f, 1.f), 2.4f);
        PushTacticalAlert(TEXT("ORBITAL RECON SCAN"), FString::Printf(TEXT("3200 UU reveal active (20s, %d stealth spotted)"), RevealedCount), TargetWorldLoc, FLinearColor(0.28f, 0.90f, 1.f, 1.f), 8.f);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("Orbital Recon active for 20s (%d stealth spotted)"), RevealedCount);
        return true;
    }
    case EWW3CommanderPerkId::TunnelAmbushDeploy:
    {
        const float Yaw = (TeamId == 0) ? 0.f : 180.f;
        const bool bHasAT = Fac && Fac->Units.Contains(TEXT("at"));
        for (int32 i = 0; i < 3; ++i)
        {
            const float Dx = SimRandRange(W, -320.f, 320.f);
            const float Dy = SimRandRange(W, -320.f, 320.f);
            const FName UnitKey = (i == 2 && bHasAT) ? FName(TEXT("at")) : FName(TEXT("inf"));
            if (AWW3Entity* Amb = SpawnEntity(TeamId, UnitKey, false, TargetWorldLoc + FVector(Dx, Dy, 0.f), true, Yaw))
            {
                if (i < 2) Amb->Def.bStealth = true;
            }
        }
        SpawnDustPuff(TargetWorldLoc + FVector(0.f, 0.f, 40.f), 420.f, 1.8f);
        PushFloatingCombatText(TEXT("TUNNEL AMBUSH!"), TargetWorldLoc + FVector(0.f, 0.f, 180.f), FLinearColor(0.98f, 0.72f, 0.22f, 1.f), 2.2f);
        PushTacticalAlert(TEXT("TUNNEL AMBUSH DEPLOYED"), TEXT("2 stealth infantry + 1 ATGM squad emerged"), TargetWorldLoc, TeamCol, 8.f);
        if (OutMsg) *OutMsg = TEXT("Deployed 2 stealth infantry + 1 ATGM squad!");
        return true;
    }
    case EWW3CommanderPerkId::FPVDroneSwarm:
    {
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(TargetWorldLoc, 2200.f, Nearby);
        TArray<AWW3Entity*> Enemies;
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(TeamId, E->Team)) Enemies.Add(E);
        }
        const FVector Origin = TargetWorldLoc + FVector((TeamId == 0 ? -5200.f : 5200.f), 0.f, 2200.f);
        TWeakObjectPtr<AWW3GameMode> WeakGM(this);
        for (int32 i = 0; i < 6; ++i)
        {
            const FVector AimPt = (Enemies.Num() > 0)
                ? Enemies[i % Enemies.Num()]->GetActorLocation() + FVector(SimRandRange(W, -120.f, 120.f), SimRandRange(W, -120.f, 120.f), 50.f)
                : TargetWorldLoc + FVector(SimRandRange(W, -650.f, 650.f), SimRandRange(W, -650.f, 650.f), 50.f);
            SpawnOffMapBallisticStrike(
                Origin + FVector(0.f, (i - 2.5f) * 240.f, 0.f), AimPt,
                TEXT("rocket"), 1.45f + static_cast<float>(i) * 0.12f, 1300.f, true, false,
                [WeakGM, TeamId](AWW3ProjectileActor*, const FVector& ImpactPos, const FVector& ImpactDir, bool)
                {
                    if (AWW3GameMode* LocalGM = WeakGM.Get())
                    {
                        LocalGM->ApplyDeferredBallisticExplosion(
                            TeamId, nullptr, ImpactPos, ImpactDir,
                            460.f, 220.f, 220.f, TEXT("rocket"), 3,
                            240.f, 320.f, 0.40f);
                    }
                });
        }
        RecordSoundtrackStrike(TargetWorldLoc);
        PushTacticalAlert(TEXT("FPV DRONE SWARM"), TEXT("6 precision loitering drones inbound"), TargetWorldLoc, FLinearColor(1.f, 0.56f, 0.18f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("Launched 6 loitering FPV strike drones!");
        return true;
    }
    case EWW3CommanderPerkId::EWBlackoutPulse:
    {
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(TargetWorldLoc, 2400.f, Nearby);
        int32 Disrupted = 0;
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(TeamId, E->Team))
            {
                E->EWDisabledTimer = FMath::Max(E->EWDisabledTimer, 12.0f);
                ++Disrupted;
            }
        }
        SpawnImpactFX(TargetWorldLoc + FVector(0.f, 0.f, 120.f), 880.f, FLinearColor(0.68f, 0.36f, 1.f, 1.f), 1.8f);
        PushFloatingCombatText(FString::Printf(TEXT("EW BLACKOUT 12s (%d HIT)"), Disrupted), TargetWorldLoc + FVector(0.f, 0.f, 220.f), FLinearColor(0.76f, 0.52f, 1.f, 1.f), 2.4f);
        PushTacticalAlert(TEXT("EW BLACKOUT PULSE"), FString::Printf(TEXT("%d enemy unit(s)/defense(s) jammed for 12s"), Disrupted), TargetWorldLoc, FLinearColor(0.72f, 0.44f, 1.f, 1.f), 8.f);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("EW Blackout jammed %d enemies for 12s!"), Disrupted);
        return true;
    }
    case EWW3CommanderPerkId::FieldSalvageRecovery:
    {
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(TargetWorldLoc, 2200.f, Nearby);
        int32 Repaired = 0;
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && E->Team == TeamId && !E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle)
            {
                E->Health = FMath::Min(E->MaxHealth, E->Health + E->MaxHealth * 0.35f);
                E->Ammo = E->MaxAmmo;
                ++Repaired;
            }
        }
        SpawnImpactFX(TargetWorldLoc + FVector(0.f, 0.f, 90.f), 640.f, FLinearColor(0.24f, 0.96f, 0.48f, 1.f), 1.4f);
        PushFloatingCombatText(FString::Printf(TEXT("FIELD SALVAGE +%d VEH"), Repaired), TargetWorldLoc + FVector(0.f, 0.f, 190.f), FLinearColor(0.28f, 0.96f, 0.52f, 1.f), 2.2f);
        PushTacticalAlert(TEXT("FIELD SALVAGE RECOVERY"), FString::Printf(TEXT("Repaired %d friendly vehicle(s) (+35%% HP)"), Repaired), TargetWorldLoc, FLinearColor(0.28f, 0.94f, 0.52f, 1.f), 7.f);
        if (OutMsg) *OutMsg = FString::Printf(TEXT("Repaired %d friendly vehicle(s) by +35%% HP!"), Repaired);
        return true;
    }
    case EWW3CommanderPerkId::MobileIronDome:
    {
        FWW3RevetmentZone Dome;
        Dome.Team = TeamId;
        Dome.Kind = EWW3RevetmentKind::AntiAir;
        Dome.Location = TargetWorldLoc;
        Dome.RadiusUU = 2600.f;
        Dome.TimeRemaining = 25.f;
        Dome.bMissileIntercept = true;
        Dome.InterceptCooldown = 0.f;
        RevetmentZones.Add(Dome);
        SpawnImpactFX(TargetWorldLoc + FVector(0.f, 0.f, 100.f), 760.f, FLinearColor(0.36f, 0.92f, 1.f, 1.f), 1.8f);
        PushFloatingCombatText(TEXT("MOBILE IRON DOME (25s)"), TargetWorldLoc + FVector(0.f, 0.f, 200.f), FLinearColor(0.40f, 0.94f, 1.f, 1.f), 2.4f);
        PushTacticalAlert(TEXT("MOBILE IRON DOME ACTIVE"), TEXT("25s anti-missile intercept umbrella deployed"), TargetWorldLoc, FLinearColor(0.36f, 0.92f, 1.f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("Deployed 25s Mobile Iron Dome intercept shield!");
        return true;
    }
    case EWW3CommanderPerkId::PrecisionCruiseSalvo:
    {
        TArray<AWW3Entity*> Nearby;
        QueryEntitiesInRadius(TargetWorldLoc, 2600.f, Nearby);
        TArray<AWW3Entity*> ArmorTargets;
        for (AWW3Entity* E : Nearby)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(TeamId, E->Team) && (E->Def.Category == EWW3Category::Vehicle || E->IsBuilding()))
            {
                ArmorTargets.Add(E);
            }
        }
        ArmorTargets.Sort([](const AWW3Entity& A, const AWW3Entity& B) { return A.Health > B.Health; });
        const FVector Origin = TargetWorldLoc + FVector((TeamId == 0 ? -7800.f : 7800.f), 0.f, 3800.f);
        TWeakObjectPtr<AWW3GameMode> WeakGM(this);
        for (int32 i = 0; i < 4; ++i)
        {
            const FVector AimPt = (ArmorTargets.Num() > 0)
                ? ArmorTargets[i % ArmorTargets.Num()]->GetActorLocation() + FVector(0.f, 0.f, 60.f)
                : TargetWorldLoc + FVector(SimRandRange(W, -500.f, 500.f), SimRandRange(W, -500.f, 500.f), 60.f);
            SpawnOffMapBallisticStrike(
                Origin + FVector(0.f, (i - 1.5f) * 320.f, 0.f), AimPt,
                TEXT("ap"), 1.85f + static_cast<float>(i) * 0.16f, 2200.f, true, false,
                [WeakGM, TeamId](AWW3ProjectileActor*, const FVector& ImpactPos, const FVector& ImpactDir, bool)
                {
                    if (AWW3GameMode* LocalGM = WeakGM.Get())
                    {
                        LocalGM->ApplyDeferredBallisticExplosion(
                            TeamId, nullptr, ImpactPos, ImpactDir,
                            540.f, 380.f, 440.f, TEXT("ap"), 2,
                            360.f, 480.f, 0.85f);
                    }
                });
        }
        RecordSoundtrackStrike(TargetWorldLoc);
        PushTacticalAlert(TEXT("PRECISION CRUISE SALVO"), TEXT("4 high-AP anti-armor missiles launched"), TargetWorldLoc, FLinearColor(1.f, 0.44f, 0.14f, 1.f), 8.f);
        if (OutMsg) *OutMsg = TEXT("Launched 4 high-AP Precision Cruise Missiles!");
        return true;
    }
    default:
        // Passive perks (CashBounty15Pct, FortifiedTownGarrisons, MassConscription, ArmoredSpearhead, ArtilleryOverwatch) apply via FWW3TeamModifiers
        if (OutMsg) *OutMsg = TEXT("Passive Commander Perk active via team modifiers");
        return true;
    }
}

void AWW3GameMode::SetAutoBuildTarget(int32 TeamId, FName UnitKey, int32 Delta)
{
    if (FWW3TeamState* T = GetTeam(TeamId))
    {
        int32& Cur = T->AutoBuildTargets.FindOrAdd(UnitKey);
        Cur = FMath::Clamp(Cur + Delta, 0, 80);
    }
}

void AWW3GameMode::TickAutoBuild(float Dt)
{
    AutoBuildAccum += Dt;
    if (AutoBuildAccum < 2.2f) return;
    AutoBuildAccum = 0.f;

    for (FWW3TeamState& T : Teams)
    {
        if (T.bDefeated || T.AutoBuildTargets.Num() == 0) continue;
        TArray<FName> SortedKeys;
        T.AutoBuildTargets.GetKeys(SortedKeys);
        SortedKeys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
        for (const FName& UnitKey : SortedKeys)
        {
            const int32 TargetCount = T.AutoBuildTargets.FindRef(UnitKey);
            if (TargetCount <= 0) continue;
            const int32 Have = CountUnits(T.TeamId, UnitKey);
            if (Have >= TargetCount) continue;
            for (AWW3Entity* B : Entities)
            {
                if (B && B->IsAlive() && B->Team == T.TeamId && B->IsBuilding() && B->bConstructed && B->Queue.Num() == 0 && B->Def.Produces.Contains(UnitKey))
                {
                    if (TryQueueUnit(B, UnitKey)) break;
                }
            }
        }
    }
}

void AWW3GameMode::TestRangeMaxTech(int32 TeamId)
{
    if (FWW3TeamState* T = GetTeam(TeamId))
    {
        const UWW3SpecDatabase* Spec = UWW3SpecDatabase::GetOrDefault(this);
        T->Funds = FMath::Max(T->Funds, static_cast<float>(Spec->TestRange.StartFunds));
        T->BattlePoints = 500.f;
        if (UWW3TechAndPerkSubsystem* TechSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr)
        {
            float DummyFunds = 999999.f;
            FString DummyReason;
            TechSys->TryUnlockTechFork(TeamId, false, DummyFunds, DummyReason);
            TechSys->TryUnlockTechFork(TeamId, true, DummyFunds, DummyReason);
            TechSys->TryUnlockTechTier(TeamId, 3, true, 1, DummyFunds, DummyReason);
            TechSys->AwardGeneralXP(TeamId, 110000);
        }
        SyncTeamTechAndTownState(TeamId);
        T->TechTier = 3;
        T->bTechHeavyGround = true;
        T->bTechAirFire = true;
        T->bTechTotalWar = true;
        T->BlocDoctrineLevel = 3;
        T->GeneralRank = 9;
        T->GeneralPoints = FMath::Max(T->GeneralPoints, 9);
        T->LeaderAbilityCooldown = 0.f;
        T->GeneralPowerCooldown = 0.f;
        T->AirborneCooldown = 0.f;
        T->RepairPowerCooldown = 0.f;
        T->BunkerBusterCooldown = 0.f;
        T->NationPowerCooldown = 0.f;
        T->BlocSignatureCooldown = 0.f;
        T->SurgeOrderCooldown = 0.f;
        T->EmergencyFundCooldown = 0.f;
        T->DenyPositionCooldown = 0.f;
        T->PlanCooldown = 0.f;
        if (const FWW3FactionDef* F = GetTeamFaction(TeamId))
        {
            T->SuperCharge = F->Superweapon.ChargeSec;
        }
    }
}

void AWW3GameMode::TestRangeHealAndElite(int32 TeamId)
{
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId)
        {
            E->Health = E->MaxHealth;
            E->Ammo = E->MaxAmmo;
            E->Morale = 100.f;
            E->Suppression = 0.f;
            if (!E->IsBuilding())
            {
                E->VetRank = 3;
                E->KillCount = FMath::Max(E->KillCount, 6);
            }
        }
    }
}

void AWW3GameMode::TestRangeSpawnWave(int32 TeamId, const FVector& Center)
{
    UWorld* W = GetWorld();
    const float Yaw = (TeamId == 0) ? 0.f : 180.f;
    for (int32 i = 0; i < 4; ++i)
    {
        const float Dx = SimRandRange(W, -450.f, 450.f);
        const float Dy = SimRandRange(W, -450.f, 450.f);
        SpawnEntity(TeamId, TEXT("inf"), false, Center + FVector(Dx, Dy, 0.f), true, Yaw);
    }
    for (int32 i = 0; i < 2; ++i)
    {
        const float Dx = SimRandRange(W, -550.f, 550.f);
        const float Dy = SimRandRange(W, -550.f, 550.f);
        SpawnEntity(TeamId, TEXT("tank"), false, Center + FVector(Dx, Dy, 0.f), true, Yaw);
    }
}

void AWW3GameMode::TestRangeCycleWeather()
{
    TArray<FName> Keys;
    WeatherKinds.GetKeys(Keys);
    if (Keys.Num() == 0) return;
    Keys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
    int32 CurIdx = Keys.IndexOfByKey(CurrentWeather.Key);
    CurIdx = (CurIdx + 1) % Keys.Num();
    CurrentWeather = WeatherKinds[Keys[CurIdx]];
    // Also cycle Day -> Dusk -> Night cleanly when toggling weather
    ActiveConditionIndex = (ActiveConditionIndex == 1) ? 2 : ((ActiveConditionIndex == 2) ? 3 : 1);
    TimeOfDayHours = (ActiveConditionIndex == 1) ? 16.25f : ((ActiveConditionIndex == 2) ? 18.25f : 23.0f);
    ApplyConditionAndWeatherVisuals(true);
    if (UWorld* W = GetWorld())
    {
        if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            PhysSys->SetWeatherWind(CurrentWeather.Key);
        }
    }
    PushTacticalAlert(TEXT("WEATHER / TIME"), FString::Printf(TEXT("%s  (%s)"), *CurrentWeather.Name, *GetTimeOfDayString()), FVector::ZeroVector, FLinearColor(0.45f, 0.82f, 0.98f, 1.f), 5.f);
}

void AWW3GameMode::SetMatchTimeDilation(float Scale)
{
    MatchSpeedScale = FMath::Clamp(Scale, 0.f, 4.f);
    if (UWorld* W = GetWorld())
    {
        UGameplayStatics::SetGlobalTimeDilation(W, FMath::Max(0.0001f, MatchSpeedScale));
    }
}

bool AWW3GameMode::TryIronDomeIntercept(int32 AttackerTeam, const FVector& ImpactLoc, FName WeaponType)
{
    const FString WL = WeaponType.ToString().ToLower();
    const bool bInterceptable = (WL == TEXT("shell") || WL == TEXT("arty") || WL == TEXT("mortar")
        || WL == TEXT("rocket") || WL == TEXT("missile") || WL == TEXT("boom")
        || WL == TEXT("cruise") || WL == TEXT("ballistic") || WL == TEXT("bb") || WL == TEXT("super")
        || WL == TEXT("howitzer") || WL == TEXT("mlrs") || WL == TEXT("grad") || WL == TEXT("himars"));
    if (!bInterceptable)
    {
        return false;
    }

    const FWW3SpatialHashGrid& Grid = GetEntitySpatialGrid();
    const TArray<FWW3EntitySpatialEntry>& Entries = GetEntitySpatialEntries();
    constexpr float InterceptR = 2800.f;
    constexpr float InterceptR2 = InterceptR * InterceptR;
    const float IX = static_cast<float>(ImpactLoc.X);
    const float IY = static_cast<float>(ImpactLoc.Y);

    auto LaunchInterceptorSAM = [this, &ImpactLoc](const FVector& LauncherPos, const TCHAR* Label)
    {
        const FVector LaunchPos = LauncherPos + FVector(0.f, 0.f, 180.f);
        const FVector ThreatAirPt = FMath::Lerp(LauncherPos, ImpactLoc, 0.58) + FVector(0.f, 0.f, 680.f);
        if (AWW3ProjectileActor* SamProj = SpawnProjectile(LaunchPos, ThreatAirPt, TEXT("sam"), false, false, nullptr, true))
        {
            SamProj->SetSourceWeaponType(TEXT("sam"));
        }
        if (UWorld* W = GetWorld())
        {
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->PlayMissileVLSLaunch(LaunchPos, false);
            }
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                VfxDir->SpawnSmokePuff(LaunchPos, 150.f, 3.0f, FLinearColor(0.95f, 0.96f, 0.98f, 0.78f));
                VfxDir->SpawnAirburstFlak(ThreatAirPt);
            }
            else
            {
                SpawnImpactFX(ThreatAirPt, 240.f, FLinearColor(0.45f, 0.92f, 1.f, 1.f), 0.7f);
            }
        }
        PushFloatingCombatText(Label, ThreatAirPt + FVector(0.f, 0.f, 95.f), FLinearColor(0.42f, 0.94f, 1.f, 1.f), 1.5f);
    };

    AWW3Entity* Interceptor = nullptr;
    Grid.QueryRadius(IX, IY, InterceptR, [&](int32 EntryIdx) -> bool
    {
        const FWW3EntitySpatialEntry& Entry = Entries[EntryIdx];
        if (!Entry.bIsIronDome || !AreEnemies(AttackerTeam, Entry.Team)) return true;
        const float DX = Entry.Pos.X - IX;
        const float DY = Entry.Pos.Y - IY;
        if (DX * DX + DY * DY > InterceptR2) return true;
        if (AWW3Entity* E = Entry.Entity.Get(); IsValid(E) && E->IsAlive() && !E->IsDisabled() && E->SpecialCooldown <= 0.f)
        {
            Interceptor = E;
            return false;
        }
        return true;
    });

    if (Interceptor)
    {
        Interceptor->SpecialCooldown = 2.4f;
        LaunchInterceptorSAM(Interceptor->GetActorLocation(), TEXT("IRON DOME INTERCEPT!"));
        return true;
    }

    // Also check active Mobile Iron Dome revetment zones
    for (FWW3RevetmentZone& Z : RevetmentZones)
    {
        if (Z.bMissileIntercept && Z.InterceptCooldown <= 0.f && AreEnemies(AttackerTeam, Z.Team)
            && FVector::DistSquared2D(Z.Location, ImpactLoc) <= Z.RadiusUU * Z.RadiusUU)
        {
            Z.InterceptCooldown = 1.6f;
            LaunchInterceptorSAM(Z.Location, TEXT("IRON DOME SHIELD INTERCEPT!"));
            return true;
        }
    }
    return false;
}

int32 AWW3GameMode::TriggerSonarPing(AWW3Entity* Source, float RadiusUU)
{
    if (!Source) return 0;
    const FVector Orig = Source->GetActorLocation();
    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayWeaponShot(EWW3WeaponAudioClass::Sonar_Ping, Orig, Source, 1.0f);
        }
    }
    SpawnImpactFX(Orig + FVector(0, 0, 60.f), RadiusUU * 0.45f, FLinearColor(0.22f, 0.88f, 1.f, 1.f), 1.4f);
    PushFloatingCombatText(TEXT("ACTIVE SONAR PING!"), Orig + FVector(0, 0, 180.f), FLinearColor(0.28f, 0.92f, 1.f, 1.f), 1.8f);
    // Ping briefly reveals the pinging submarine too (authentic ww3rts.pages.dev tradeoff!)
    if (Source->Def.bSubmarine) Source->RevealStealth(6.f);
    int32 Found = 0;
    TArray<AWW3Entity*> Nearby;
    QueryEntitiesInRadius(Orig, RadiusUU, Nearby);
    for (AWW3Entity* E : Nearby)
    {
        if (IsValid(E) && E->IsAlive() && AreEnemies(Source->Team, E->Team) && E->Def.bStealth)
        {
            E->RevealStealth(14.f);
            PushFloatingCombatText(TEXT("SONAR CONTACT!"), E->GetActorLocation() + FVector(0, 0, 150.f), FLinearColor(1.f, 0.34f, 0.24f, 1.f), 2.2f);
            ++Found;
        }
    }
    return Found;
}

int32 AWW3GameMode::TriggerEWJamPulse(AWW3Entity* Source, float RadiusUU)
{
    if (!Source) return 0;
    const FVector Orig = Source->GetActorLocation();
    SpawnImpactFX(Orig + FVector(0, 0, 100.f), 620.f, FLinearColor(0.68f, 0.42f, 1.f, 1.f), 1.3f);
    PushFloatingCombatText(TEXT("EW JAM PULSE!"), Orig + FVector(0, 0, 200.f), FLinearColor(0.76f, 0.56f, 1.f, 1.f), 1.8f);
    int32 Count = 0;
    TArray<AWW3Entity*> Nearby;
    QueryEntitiesInRadius(Orig, RadiusUU, Nearby);
    for (AWW3Entity* E : Nearby)
    {
        if (IsValid(E) && E->IsAlive() && AreEnemies(Source->Team, E->Team))
        {
            if (E->Def.Category == EWW3Category::Aircraft || E->Def.Category == EWW3Category::Vehicle || E->IsBuilding())
            {
                E->SetDisabled(8.f);
                ++Count;
            }
        }
    }
    return Count;
}

bool AWW3GameMode::LaunchDroneWave5x(AWW3Entity* Carrier, const FVector& Target, FString* OutMsg)
{
    if (!Carrier || !Carrier->IsAlive()) return false;
    UWorld* W = GetWorld();
    if (!W) return false;

    const int32 AttTeam = Carrier->Team;
    const FWW3FactionDef* TeamFac = GetTeamFaction(AttTeam);
    const FWW3FactionDef* IRFac = GetFaction(TEXT("IR"));
    const FWW3FactionDef* SpawnFac = TeamFac ? TeamFac : IRFac;
    if (!SpawnFac) return false;

    // Use faction's own "drone" def if present and airborne; otherwise borrow IR's Shahed-136 "drone" def cleanly!
    const FWW3EntityDef* FoundDroneDef = TeamFac ? TeamFac->Units.Find(TEXT("drone")) : nullptr;
    if (!FoundDroneDef || FoundDroneDef->Category != EWW3Category::Aircraft)
    {
        FoundDroneDef = IRFac ? IRFac->Units.Find(TEXT("drone")) : nullptr;
    }

    FWW3EntityDef EffectiveDroneDef;
    if (FoundDroneDef)
    {
        EffectiveDroneDef = *FoundDroneDef;
    }
    else
    {
        EffectiveDroneDef.Key = TEXT("drone");
        EffectiveDroneDef.Name = TEXT("Shahed-136");
        EffectiveDroneDef.Category = EWW3Category::Aircraft;
        EffectiveDroneDef.Cls = TEXT("drone");
        EffectiveDroneDef.ProducedAt = TEXT("airfield");
        EffectiveDroneDef.CostFunds = 200;
        EffectiveDroneDef.BuildTimeSec = 5.f;
        EffectiveDroneDef.HP = 80.f;
        EffectiveDroneDef.Armor = TEXT("air");
        EffectiveDroneDef.Speed = 137.5f;
        EffectiveDroneDef.Radius = 10.f;
        EffectiveDroneDef.Weapon.Type = TEXT("boom");
        EffectiveDroneDef.Weapon.Damage = 240.f;
        EffectiveDroneDef.Weapon.Range = 24.f;
        EffectiveDroneDef.Weapon.CooldownSec = 1.f;
        EffectiveDroneDef.Weapon.Splash = 65.f;
        EffectiveDroneDef.Weapon.AntiAir = 0;
        EffectiveDroneDef.MeshKey = TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Shahed");
    }

    const FVector CarrierPos = Carrier->GetActorLocation();
    FVector LaunchDir2D = (Target - CarrierPos).GetSafeNormal2D();
    if (LaunchDir2D.IsNearlyZero())
    {
        LaunchDir2D = Carrier->GetActorForwardVector().GetSafeNormal2D();
    }
    if (LaunchDir2D.IsNearlyZero())
    {
        LaunchDir2D = FVector::ForwardVector;
    }
    const FVector Right2D(-LaunchDir2D.Y, LaunchDir2D.X, 0.f);
    const float LaunchYaw = static_cast<float>(LaunchDir2D.Rotation().Yaw);

    // Gather live enemies near Target so drones launched onto an enemy cluster lock directly onto them!
    TArray<TWeakObjectPtr<AWW3Entity>> NearbyEnemies;
    {
        TArray<AWW3Entity*> Candidates;
        QueryEntitiesInRadius(Target, 850.f, Candidates);
        for (AWW3Entity* E : Candidates)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(AttTeam, E->Team))
            {
                NearbyEnemies.Add(E);
            }
        }
    }

    const FName SpawnFacKey = SpawnFac->Key;
    auto SpawnSingleCarrierDrone = [WeakGM = TWeakObjectPtr<AWW3GameMode>(this),
        WeakCarrier = TWeakObjectPtr<AWW3Entity>(Carrier),
        AttTeam, SpawnFacKey, EffectiveDroneDef, Target, LaunchDir2D, Right2D, LaunchYaw, NearbyEnemies,
        FallbackCarrierPos = CarrierPos](int32 SlotNumber) -> bool
    {
        AWW3GameMode* LocalGM = WeakGM.Get();
        if (!LocalGM) return false;
        UWorld* LocalW = LocalGM->GetWorld();
        if (!LocalW) return false;
        const FWW3FactionDef* LocalFac = LocalGM->GetFaction(SpawnFacKey);
        if (!LocalFac) return false;

        AWW3Entity* LiveCarrier = WeakCarrier.Get();
        if (SlotNumber > 0 && (!IsValid(LiveCarrier) || !LiveCarrier->IsAlive()))
        {
            return false;
        }
        const FVector RackBase = IsValid(LiveCarrier) ? LiveCarrier->GetActorLocation() : FallbackCarrierPos;
        const FVector CarrierFwd = IsValid(LiveCarrier) ? LiveCarrier->GetActorForwardVector().GetSafeNormal2D() : LaunchDir2D;
        const FVector SafeFwd = CarrierFwd.IsNearlyZero() ? LaunchDir2D : CarrierFwd;
        const FVector SafeRight(-SafeFwd.Y, SafeFwd.X, 0.f);

        const float SlotIdx = static_cast<float>(SlotNumber) - 2.0f; // -2, -1, 0, +1, +2 fanned rack launch
        const FVector RackOrigin = RackBase - SafeFwd * 95.f + SafeRight * (SlotIdx * 36.f) + FVector(0.f, 0.f, 120.f);
        const float FanYaw = LaunchYaw + SlotIdx * 9.5f;

        FActorSpawnParameters SpawnParams;
        SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        AWW3Entity* Drone = LocalW->SpawnActor<AWW3Entity>(
            AWW3Entity::StaticClass(),
            RackOrigin,
            FRotator(0.f, FanYaw, 0.f),
            SpawnParams);
        if (!Drone) return false;

        Drone->InitEntity(LocalGM, AttTeam, *LocalFac, EffectiveDroneDef, true);
        LocalGM->RegisterEntity(Drone);
        Drone->BeginCarrierLaunchLiftOff(static_cast<float>(RackOrigin.Z));

        // Booster-assisted rail launch ignition puffs & rocket audio at rear angled launch rack
        LocalGM->SpawnSmokePuff(RackOrigin, 115.f, 1.35f);
        LocalGM->SpawnDustPuff(RackOrigin - SafeFwd * 45.f, 95.f, 0.90f);
        if (UWW3AudioSubsystem* Aud = LocalW->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayWeaponShot(EWW3WeaponAudioClass::RPG_ATGM_Launch, RackOrigin, LiveCarrier, 0.72f);
        }

        AWW3Entity* EnemyPick = nullptr;
        if (NearbyEnemies.Num() > 0)
        {
            AWW3Entity* Cand = NearbyEnemies[SlotNumber % NearbyEnemies.Num()].Get();
            if (IsValid(Cand) && Cand->IsAlive())
            {
                EnemyPick = Cand;
            }
        }
        if (EnemyPick)
        {
            Drone->OrderAttack(EnemyPick);
        }
        else
        {
            const FVector StaggerTarget = Target
                + Right2D * (SlotIdx * 175.f)
                + LaunchDir2D * (((SlotNumber % 2) == 0 ? 1.f : -1.f) * 120.f);
            Drone->OrderMove(StaggerTarget, true);
        }
        return true;
    };

    // Launch drone 0 immediately and stagger drones 1..4 at 0.35s intervals off the rear rack!
    if (!SpawnSingleCarrierDrone(0))
    {
        return false;
    }
    for (int32 i = 1; i < 5; ++i)
    {
        FTimerHandle StaggerHandle;
        W->GetTimerManager().SetTimer(
            StaggerHandle,
            [SpawnSingleCarrierDrone, i]()
            {
                SpawnSingleCarrierDrone(i);
            },
            0.35f * static_cast<float>(i),
            false);
    }

    Carrier->SpecialCooldown = 28.f;
    RecordSoundtrackStrike(Target);
    PushFloatingCombatText(TEXT("5x SHAHED SWARM LAUNCHING!"), CarrierPos + FVector(0.f, 0.f, 240.f), FLinearColor(1.f, 0.72f, 0.22f, 1.f), 2.4f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("DRONE WAVE (5x staggered): Launching from %s!"), *Carrier->Def.Name);
    return true;
}

bool AWW3GameMode::LaunchCarrierAirWing(AWW3Entity* Carrier, const FVector& Target, FString* OutMsg)
{
    if (!Carrier || !Carrier->IsAlive()) return false;
    if (Carrier->AirWingPips <= 0) { if (OutMsg) *OutMsg = TEXT("Carrier Air Wing rearming (0/4 pips)"); return false; }
    UWorld* W = GetWorld();
    if (!W) return false;

    const int32 AttTeam = Carrier->Team;
    const FWW3FactionDef* TeamFac = GetTeamFaction(AttTeam);
    const FWW3FactionDef* USFac = GetFaction(TEXT("US"));
    const FWW3FactionDef* SpawnFac = TeamFac ? TeamFac : USFac;
    if (!SpawnFac) return false;

    const FWW3EntityDef* FoundJetDef = TeamFac ? TeamFac->Units.Find(TEXT("jet")) : nullptr;
    if (!FoundJetDef || FoundJetDef->Category != EWW3Category::Aircraft)
    {
        FoundJetDef = USFac ? USFac->Units.Find(TEXT("jet")) : nullptr;
    }

    FWW3EntityDef EffectiveJetDef;
    if (FoundJetDef)
    {
        EffectiveJetDef = *FoundJetDef;
    }
    else
    {
        EffectiveJetDef.Key = TEXT("jet");
        EffectiveJetDef.Name = TEXT("Carrier Strike Fighter");
        EffectiveJetDef.Category = EWW3Category::Aircraft;
        EffectiveJetDef.Cls = TEXT("jet");
        EffectiveJetDef.ProducedAt = TEXT("airfield");
        EffectiveJetDef.CostFunds = 1200;
        EffectiveJetDef.BuildTimeSec = 12.f;
        EffectiveJetDef.HP = 420.f;
        EffectiveJetDef.Armor = TEXT("air");
        EffectiveJetDef.Speed = 245.f;
        EffectiveJetDef.Radius = 15.f;
        EffectiveJetDef.Weapon.Type = TEXT("bomb");
        EffectiveJetDef.Weapon.Damage = 150.f;
        EffectiveJetDef.Weapon.Range = 260.f;
        EffectiveJetDef.Weapon.CooldownSec = 1.6f;
        EffectiveJetDef.Weapon.Splash = 65.f;
        EffectiveJetDef.Weapon.AntiAir = 1;
        EffectiveJetDef.MeshKey = TEXT("/Game/Assets/BakedModels/jet/jet/StaticMeshes/jet");
    }

    const FVector CarrierPos = Carrier->GetActorLocation();
    FVector DeckFwd2D = Carrier->GetActorForwardVector().GetSafeNormal2D();
    if (DeckFwd2D.IsNearlyZero())
    {
        DeckFwd2D = (Target - CarrierPos).GetSafeNormal2D();
    }
    if (DeckFwd2D.IsNearlyZero())
    {
        DeckFwd2D = FVector::ForwardVector;
    }
    const FVector DeckRight2D(-DeckFwd2D.Y, DeckFwd2D.X, 0.f);
    const float LaunchYaw = static_cast<float>(DeckFwd2D.Rotation().Yaw);

    TArray<AWW3Entity*> NearbyEnemies;
    {
        TArray<AWW3Entity*> Candidates;
        QueryEntitiesInRadius(Target, 1100.f, Candidates);
        for (AWW3Entity* E : Candidates)
        {
            if (IsValid(E) && E->IsAlive() && AreEnemies(AttTeam, E->Team))
            {
                NearbyEnemies.Add(E);
            }
        }
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    constexpr int32 JetCount = 3;
    int32 SpawnedJets = 0;
    TWeakObjectPtr<AWW3GameMode> WeakGM(this);
    TWeakObjectPtr<AWW3Entity> WeakCarrier(Carrier);

    for (int32 i = 0; i < JetCount; ++i)
    {
        const float Slot = static_cast<float>(i) - 1.0f; // -1, 0, +1 deck launch echelon
        const FVector DeckPos = CarrierPos + DeckFwd2D * (120.f + i * 165.f) + DeckRight2D * (Slot * 160.f) + FVector(0.f, 0.f, 165.f);
        AWW3Entity* Jet = W->SpawnActor<AWW3Entity>(
            AWW3Entity::StaticClass(),
            DeckPos,
            FRotator(0.f, LaunchYaw, 0.f),
            SpawnParams);
        if (!Jet) continue;

        Jet->InitEntity(this, AttTeam, *SpawnFac, EffectiveJetDef, true);
        RegisterEntity(Jet);
        Jet->BeginCarrierLaunchLiftOff(static_cast<float>(DeckPos.Z));

        // Catapult steam puff + roaring afterburner sound off the carrier flight deck!
        SpawnSmokePuff(DeckPos - DeckFwd2D * 65.f, 185.f, 2.2f);
        SpawnSmokePuff(DeckPos - DeckFwd2D * 140.f, 145.f, 1.8f);
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->PlayJetFlybySonic(DeckPos);
        }

        if (NearbyEnemies.Num() > 0)
        {
            Jet->OrderAttack(NearbyEnemies[i % NearbyEnemies.Num()]);
        }
        else
        {
            const FVector StrikePt = Target + DeckRight2D * (Slot * 240.f) + DeckFwd2D * (i * 120.f);
            Jet->OrderMove(StrikePt, true);
        }

        // Automatically return toward carrier after strike pass, then cleanly recover/timeout
        TWeakObjectPtr<AWW3Entity> WeakJet(Jet);
        FTimerHandle ReturnHandle;
        W->GetTimerManager().SetTimer(
            ReturnHandle,
            [WeakGM, WeakCarrier, WeakJet, CarrierPos]()
            {
                AWW3Entity* LiveJet = WeakJet.Get();
                if (!IsValid(LiveJet) || !LiveJet->IsAlive()) return;
                const FVector HomePos = (IsValid(WeakCarrier.Get()) && WeakCarrier->IsAlive())
                    ? WeakCarrier->GetActorLocation()
                    : CarrierPos;
                LiveJet->OrderMove(HomePos + FVector(0.f, 0.f, 180.f), false);
            },
            20.0f + i * 1.2f,
            false);

        FTimerHandle RecoverHandle;
        W->GetTimerManager().SetTimer(
            RecoverHandle,
            [WeakJet]()
            {
                AWW3Entity* LiveJet = WeakJet.Get();
                if (!IsValid(LiveJet) || !LiveJet->IsAlive()) return;
                LiveJet->bDead = true;
                LiveJet->SetSelected(false);
                LiveJet->SetActorEnableCollision(false);
                LiveJet->SetActorHiddenInGame(true);
                LiveJet->SetLifeSpan(0.05f);
            },
            34.0f + i * 1.2f,
            false);

        ++SpawnedJets;
    }

    if (SpawnedJets <= 0) return false;

    Carrier->AirWingPips--;
    Carrier->SpecialCooldown = 8.f;
    RecordSoundtrackStrike(Target);
    PushFloatingCombatText(FString::Printf(TEXT("CARRIER AIR WING (%dx JETS | %d/4)"), SpawnedJets, Carrier->AirWingPips), CarrierPos + FVector(0.f, 0.f, 260.f), FLinearColor(0.36f, 0.88f, 1.f, 1.f), 2.4f);
    if (OutMsg) *OutMsg = FString::Printf(TEXT("CARRIER AIR WING: %d fighter jets launched off deck (%d/4 pips left)!"), SpawnedJets, Carrier->AirWingPips);
    return true;
}

bool AWW3GameMode::LaunchNavalBarrage(AWW3Entity* Ship, const FVector& Target, FString* OutMsg)
{
    if (!Ship || !Ship->IsAlive()) return false;
    Ship->SpecialCooldown = 32.f;
    UWorld* W = GetWorld();
    const FVector Orig = Ship->GetActorLocation() + FVector(0, 0, 180.f);
    const int32 AttTeam = Ship->Team;
    TWeakObjectPtr<AWW3GameMode> WeakGM(this);
    TWeakObjectPtr<AWW3Entity> WeakShip(Ship);
    for (int32 i = 0; i < 6; ++i)
    {
        const float Dx = SimRandRange(W, -640.f, 640.f);
        const float Dy = SimRandRange(W, -640.f, 640.f);
        const FVector Imp = Target + FVector(Dx, Dy, 0.f);
        const bool bTrackRide = (i == 0 && bRideMissileArmed);
        const float Dist = FVector::Dist2D(Orig, Imp);
        const float FlightSec = bTrackRide ? 3.5f : FMath::Clamp(Dist / 4000.f, 1.0f, 2.8f) + static_cast<float>(i) * 0.14f;
        SpawnOffMapBallisticStrike(
            Orig, Imp, TEXT("arty"), FlightSec, FMath::Clamp(Dist * 0.25f, 850.f, 2100.f), true, bTrackRide,
            [WeakGM, WeakShip, AttTeam](AWW3ProjectileActor*, const FVector& HitPos, const FVector& HitDir, bool)
            {
                if (AWW3GameMode* LocalGM = WeakGM.Get())
                {
                    LocalGM->ApplyDeferredBallisticExplosion(
                        AttTeam, WeakShip.Get(), HitPos, HitDir,
                        580.f, 210.f, 210.f, TEXT("shell"), 3,
                        340.f, 520.f, 0.55f);
                }
            });
    }
    if (OutMsg) *OutMsg = TEXT("NAVAL BARRAGE: 6 heavy naval shells inbound!");
    return true;
}

void AWW3GameMode::TestRangeSpawnSuperUnits(int32 TeamId, const FVector& Center)
{
    const float Yaw = (TeamId == 0) ? 0.f : 180.f;
    SpawnEntity(TeamId, TEXT("super_tank"), false, Center + FVector(-350.f, -250.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("drone_carrier"), false, Center + FVector(-350.f, 250.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("idome"), false, Center + FVector(150.f, -350.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("ew"), false, Center + FVector(150.f, 350.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("gunship"), false, Center + FVector(0.f, 0.f, 0.f), true, Yaw);
}

void AWW3GameMode::TestRangeSpawnNavalAndSpecial(int32 TeamId, const FVector& Center)
{
    const float Yaw = (TeamId == 0) ? 0.f : 180.f;
    SpawnEntity(TeamId, TEXT("spy"), false, Center + FVector(-220.f, -150.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("airlift"), false, Center + FVector(220.f, -150.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("carrier"), false, Center + FVector(-550.f, 550.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("sub"), false, Center + FVector(150.f, 550.f, 0.f), true, Yaw);
    SpawnEntity(TeamId, TEXT("ship"), false, Center + FVector(550.f, 550.f, 0.f), true, Yaw);
}

int32 AWW3GameMode::TestRangeSpawnKey(int32 TeamId, FName Key, bool bIsBuilding, int32 Count, const FVector& Center)
{
    const int32 N = FMath::Clamp(Count, 1, 10);
    const float Yaw = (TeamId == 0) ? 0.f : 180.f;
    int32 Spawned = 0;
    const FWW3FactionDef* F = GetTeamFaction(TeamId);
    if (!F) return 0;

    // Resolve commander/leader key dynamically if "leader" requested
    FName RealKey = Key;
    if (Key == TEXT("leader")) RealKey = F->HeroUnitKey.IsNone() ? FName(TEXT("hero")) : F->HeroUnitKey;

    const FWW3EntityDef* UDef = bIsBuilding ? F->Buildings.Find(RealKey) : F->Units.Find(RealKey);
    const bool bIsInfantry = (!bIsBuilding && UDef && UDef->Category == EWW3Category::Infantry);
    const float Spacing = bIsBuilding ? 920.f : (bIsInfantry ? 240.f : 540.f);
    const int32 Cols = FMath::CeilToInt(FMath::Sqrt((float)N));
    for (int32 i = 0; i < N; ++i)
    {
        const int32 R = i / Cols, C = i % Cols;
        const FVector Off((C - (Cols - 1) * 0.5f) * Spacing, (R - (Cols - 1) * 0.5f) * Spacing, 0.f);
        if (SpawnEntity(TeamId, RealKey, bIsBuilding, Center + Off, true, Yaw))
        {
            ++Spawned;
        }
    }
    return Spawned;
}

void AWW3GameMode::TestRangeSendAttackWave(const FVector& SpawnOrigin)
{
    bTestRangeAutoRespawnSuppressed = false;
    AWW3Entity* BlueHQ = FindHQ(0);
    const FVector Target = BlueHQ ? BlueHQ->GetActorLocation() : FVector(-8000.f, 0.f, 0.f);
    UWorld* W = GetWorld();
    const FName WaveKeys[6] = { TEXT("inf"), TEXT("inf"), TEXT("at"), TEXT("tank"), TEXT("tank"), TEXT("arty") };
    for (int32 i = 0; i < 6; ++i)
    {
        const float Dx = SimRandRange(W, -450.f, 450.f);
        const float Dy = SimRandRange(W, -450.f, 450.f);
        const FVector Pt = SpawnOrigin + FVector(Dx, Dy, 0.f);
        if (AWW3Entity* E = SpawnEntity(1, WaveKeys[i], false, Pt, true, 180.f))
        {
            E->OrderMove(Target, true);
        }
    }
    PushTacticalAlert(TEXT("TEST RANGE WAVE"), TEXT("Red combined-arms wave advancing"), SpawnOrigin, FLinearColor(0.98f, 0.30f, 0.22f, 1.f), 7.f);
}

void AWW3GameMode::TestRangeSpawnEnemyOutpost(const FVector& Center)
{
    const FWW3FactionDef* RedFac = GetTeamFaction(1);
    AWW3Entity* RedHQ = FindHQ(1);
    FVector Anchor = RedHQ ? RedHQ->GetActorLocation() : Center;
    if (!RedHQ)
    {
        RedHQ = SpawnEntity(1, TEXT("hq"), true, Center, true, 180.f);
        if (RedHQ) Anchor = RedHQ->GetActorLocation();
    }

    // Orient target pack forward of Red HQ toward Blue HQ
    AWW3Entity* BlueHQ = FindHQ(0);
    FVector Fwd = BlueHQ ? (BlueHQ->GetActorLocation() - Anchor).GetSafeNormal2D() : FVector(-1.f, 0.f, 0.f);
    if (Fwd.IsNearlyZero()) Fwd = FVector(-1.f, 0.f, 0.f);
    const FVector Right(-Fwd.Y, Fwd.X, 0.f);
    const float Yaw = static_cast<float>(Fwd.Rotation().Yaw);
    auto PackPos = [&](float FwdOff, float RightOff) -> FVector
    {
        return Anchor + Fwd * FwdOff + Right * RightOff;
    };

    // Canonical target pack: 6 inf, 2 at, 3 tank (fallback apc), 1 aa, 1 arty, 1 heli (+ 1 boat if water)
    for (int32 i = 0; i < 6; ++i)
    {
        const float Row = static_cast<float>(i / 3) * 320.f;
        const float Col = (static_cast<float>(i % 3) - 1.f) * 360.f;
        SpawnEntity(1, TEXT("inf"), false, PackPos(1600.f + Row, Col), true, Yaw);
    }
    if (!RedFac || RedFac->Units.Contains(TEXT("at")))
    {
        SpawnEntity(1, TEXT("at"), false, PackPos(1850.f, -520.f), true, Yaw);
        SpawnEntity(1, TEXT("at"), false, PackPos(1850.f,  520.f), true, Yaw);
    }
    const FName ArmorKey = (RedFac && RedFac->Units.Contains(TEXT("tank"))) ? FName(TEXT("tank"))
        : ((RedFac && RedFac->Units.Contains(TEXT("apc"))) ? FName(TEXT("apc")) : FName(TEXT("tank")));
    for (int32 i = 0; i < 3; ++i)
    {
        SpawnEntity(1, ArmorKey, false, PackPos(2350.f, (static_cast<float>(i) - 1.f) * 580.f), true, Yaw);
    }
    if (!RedFac || RedFac->Units.Contains(TEXT("aa")))
    {
        SpawnEntity(1, TEXT("aa"), false, PackPos(1350.f, -680.f), true, Yaw);
    }
    if (!RedFac || RedFac->Units.Contains(TEXT("arty")))
    {
        SpawnEntity(1, TEXT("arty"), false, PackPos(1150.f, 680.f), true, Yaw);
    }
    if (RedFac && !RedFac->bNoAir && RedFac->Units.Contains(TEXT("heli")))
    {
        SpawnEntity(1, TEXT("heli"), false, PackPos(1550.f, 0.f), true, Yaw);
    }
    const FWW3MapDef* CurMap = GetCurrentMap();
    const bool bMapWater = !bIsAuthoredMap && ActiveTheaterProfile.bHasSeaChannel && (CurMap ? CurMap->bHasWater : false);
    if (bMapWater && RedFac && !RedFac->bNoShip && RedFac->Units.Contains(TEXT("boat")))
    {
        SpawnEntity(1, TEXT("boat"), false, PackPos(2600.f, 1400.f), true, Yaw);
    }
    TestRangeRespawnAccum = 0.f;
}

int32 AWW3GameMode::TestRangeClearTeamUnits(int32 TeamId)
{
    int32 Removed = 0;
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && E->Team == TeamId && !E->IsBuilding())
        {
            E->bDead = true;
            E->SetSelected(false);
            E->SetActorEnableCollision(false);
            E->SetActorHiddenInGame(true);
            E->SetLifeSpan(0.05f);
            ++Removed;
        }
    }
    if (TeamId == 1)
    {
        bTestRangeAutoRespawnSuppressed = true;
        TestRangeRespawnAccum = 0.f;
    }
    return Removed;
}

void AWW3GameMode::TestRangeSetAIMode(EWW3TestRangeAI NewMode)
{
    TestRangeAIMode = NewMode;
    if ((int32)NewMode >= (int32)EWW3TestRangeAI::Easy)
    {
        AIDifficulty = (int32)NewMode - (int32)EWW3TestRangeAI::Easy;
    }
    if (NewMode == EWW3TestRangeAI::Passive)
    {
        for (AWW3Entity* E : Entities)
        {
            if (E && E->IsAlive() && E->Team != 0 && !E->IsBuilding()) E->OrderStop();
        }
    }
}

void AWW3GameMode::TestRangeSetWeatherAndTime(int32 PresetIdx)
{
    // 0=Day, 1=Dusk, 2=Night, 3=LiveDay, 4=Rain, 5=Sandstorm, 6=Snow (matches WW3TestRangePanelWidget's 7 presets)
    auto SetW = [&](FName WKey)
    {
        if (const FWW3WeatherDef* W = WeatherKinds.Find(WKey)) CurrentWeather = *W;
        else if (const FWW3WeatherDef* C = WeatherKinds.Find(TEXT("clear"))) CurrentWeather = *C;
    };
    bLiveDayCycleEnabled = false;
    if (PresetIdx == 0)      { ActiveConditionIndex = 1; TimeOfDayHours = 16.25f; SetW(TEXT("clear")); }
    else if (PresetIdx == 1) { ActiveConditionIndex = 2; TimeOfDayHours = 18.25f; SetW(TEXT("clear")); }
    else if (PresetIdx == 2) { ActiveConditionIndex = 3; TimeOfDayHours = 23.0f;  SetW(TEXT("clear")); }
    else if (PresetIdx == 3) { ActiveConditionIndex = 4; TimeOfDayHours = 10.25f; SetW(TEXT("clear")); bLiveDayCycleEnabled = true; }
    else if (PresetIdx == 4) { ActiveConditionIndex = 5; TimeOfDayHours = 14.5f;  SetW(TEXT("rain")); }
    else if (PresetIdx == 5) { ActiveConditionIndex = 6; TimeOfDayHours = 15.5f;  SetW(TEXT("sandstorm")); }
    else                     { ActiveConditionIndex = 7; TimeOfDayHours = 12.5f;  SetW(TEXT("snow")); }
    ApplyConditionAndWeatherVisuals(true);
    if (UWorld* W = GetWorld())
    {
        if (UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>())
        {
            PhysSys->SetWeatherWind(CurrentWeather.Key);
        }
    }
    PushTacticalAlert(TEXT("CONDITIONS UPDATED"), FString::Printf(TEXT("%s (%s)"), *CurrentWeather.Name, *GetTimeOfDayString()), FVector::ZeroVector, FLinearColor(0.45f, 0.84f, 0.98f, 1.f), 4.f);
}

void AWW3GameMode::TestRangeCycleNation(int32 TeamId)
{
    if (FactionOrder.Num() == 0) return;
    FName& TargetFac = (TeamId == 0) ? PlayerFaction : EnemyFaction;
    int32 Idx = FactionOrder.IndexOfByKey(TargetFac);
    Idx = (Idx + 1) % FactionOrder.Num();
    TargetFac = FactionOrder[Idx];
    RestartMatch(EWW3MatchMode::TestRange, PlayerFaction, EnemyFaction, SelectedMapIndex);
}

bool AWW3GameMode::TestRangeSaveSetup(FString* OutMsg)
{
    return SaveBattleToSlot(TEXT("WW3_TestRangeSetup"), OutMsg);
}

bool AWW3GameMode::TestRangeRematch(FString* OutMsg)
{
    if (LoadBattleFromSlot(TEXT("WW3_TestRangeSetup"), OutMsg))
    {
        MatchMode = EWW3MatchMode::TestRange;
        return true;
    }
    RestartMatch(EWW3MatchMode::TestRange, PlayerFaction, EnemyFaction, SelectedMapIndex);
    if (OutMsg) *OutMsg = TEXT("Test Range reset to fresh sandbox!");
    return true;
}

void AWW3GameMode::TestRangeSpawnPreset(int32 PresetIdx, const FVector& Center)
{
    // Clear existing mobile clutter so the staged cinematic spectacle is crisp & centered
    TestRangeClearTeamUnits(0);
    TestRangeClearTeamUnits(1);
    bTestRangeStageFreeze = false;
    if (TestRangeAIMode == EWW3TestRangeAI::Passive) TestRangeSetAIMode(EWW3TestRangeAI::DefendOnly);

    const FVector Left = Center + FVector(-2200.f, 0.f, 0.f);
    const FVector Right = Center + FVector(2200.f, 0.f, 0.f);

    auto SpawnOpposing = [&](FName Key, int32 CountPerSide, float SpreadY, bool bAttackCenter, bool bMountKits = false)
    {
        for (int32 TeamId = 0; TeamId <= 1; ++TeamId)
        {
            const FVector Base = (TeamId == 0) ? Left : Right;
            const float Yaw = (TeamId == 0) ? 0.f : 180.f;
            for (int32 i = 0; i < CountPerSide; ++i)
            {
                const float Alpha = (CountPerSide > 1) ? ((float)i / (CountPerSide - 1) - 0.5f) : 0.f;
                const FVector Pos = Base + FVector((TeamId == 0 ? -1.f : 1.f) * (i % 2) * 380.f, Alpha * SpreadY, 0.f);
                if (AWW3Entity* E = SpawnEntity(TeamId, Key, false, Pos, true, Yaw))
                {
                    if (bMountKits && E->Def.Category == EWW3Category::Vehicle)
                    {
                        E->ApplyVehicleKit((i % 2 == 0) ? EWW3VehicleKit::DozerBlade : EWW3VehicleKit::SlatCage);
                        if (Key == TEXT("super_tank")) E->ApplyRoofTurret((TeamId == 0) ? EWW3RoofTurret::SAM : EWW3RoofTurret::Bunker);
                    }
                    // Keep Test Range units stationary in staged formation until instructed (or CLASH! is clicked)
                    (void)bAttackCenter;
                }
            }
        }
    };

    if (PresetIdx == 0) // ARMOR CLASH
    {
        SpawnOpposing(TEXT("tank"), 6, 2600.f, true, true);
        SpawnOpposing(TEXT("super_tank"), 2, 1100.f, true, true);
        SpawnOpposing(TEXT("arty"), 2, 1400.f, false, false);
        PushTacticalAlert(TEXT("LAB SCENARIO: ARMOR CLASH"), TEXT("Heavy MBT & Dreadnought duel engaged!"), Center, FLinearColor(0.98f, 0.62f, 0.18f, 1.f), 8.f);
    }
    else if (PresetIdx == 1) // INFANTRY SIEGE
    {
        SpawnOpposing(TEXT("inf"), 6, 2400.f, true, false);
        SpawnOpposing(TEXT("at"), 3, 1800.f, true, false);
        for (int32 t = 0; t <= 1; ++t)
        {
            const FVector B = (t == 0) ? Left : Right;
            TestRangeSpawnKey(t, TEXT("leader"), false, 1, B + FVector(0, 0, 0));
            TryBuildRevetment(t, EWW3RevetmentKind::Repair, B + FVector(t == 0 ? 450.f : -450.f, -550.f, 0.f));
            TryBuildRevetment(t, EWW3RevetmentKind::ElectronicWarfare, B + FVector(t == 0 ? 450.f : -450.f, 550.f, 0.f));
        }
        SpawnSmokeZone(Center, 850.f, 16.f);
        PushTacticalAlert(TEXT("LAB SCENARIO: INFANTRY SIEGE"), TEXT("Combined infantry, commanders, revetments & smoke!"), Center, FLinearColor(0.32f, 0.90f, 0.56f, 1.f), 8.f);
    }
    else if (PresetIdx == 2) // AIR & DRONE WAR
    {
        SpawnOpposing(TEXT("drone_carrier"), 2, 1200.f, false, false);
        SpawnOpposing(TEXT("idome"), 2, 1600.f, false, false);
        SpawnOpposing(TEXT("aa"), 2, 1800.f, false, false);
        SpawnOpposing(TEXT("heli"), 3, 2000.f, true, false);
        SpawnOpposing(TEXT("gunship"), 1, 400.f, true, false);
        PushTacticalAlert(TEXT("LAB SCENARIO: AIR & DRONE WAR"), TEXT("Drone Carriers, Iron Dome intercepts & Gunships!"), Center, FLinearColor(0.36f, 0.88f, 1.f, 1.f), 8.f);
    }
    else if (PresetIdx == 3) // SUPERWEAPON DUEL
    {
        TestRangeMaxTech(0);
        TestRangeMaxTech(1);
        bRideMissileArmed = true;
        SpawnEntity(0, TEXT("uplink"), true, Left + FVector(-400.f, -650.f, 0.f), true, 0.f);
        SpawnEntity(0, TEXT("fort"),   true, Left + FVector(450.f,   450.f, 0.f), true, 0.f);
        SpawnEntity(0, TEXT("tunnel"), true, Left + FVector(650.f,  -450.f, 0.f), true, 0.f);
        SpawnEntity(1, TEXT("uplink"), true, Right + FVector(400.f, -650.f, 0.f), true, 180.f);
        SpawnEntity(1, TEXT("fort"),   true, Right + FVector(-450.f, 450.f, 0.f), true, 180.f);
        SpawnEntity(1, TEXT("tunnel"), true, Right + FVector(-650.f,-450.f, 0.f), true, 180.f);
        SpawnOpposing(TEXT("idome"), 2, 1400.f, false, false);
        PushTacticalAlert(TEXT("LAB SCENARIO: SUPERWEAPON DUEL"), TEXT("Both Strike Centers 100% READY + Ride-Cam Armed!"), Center, FLinearColor(1.f, 0.28f, 0.16f, 1.f), 9.f);
    }
    else if (PresetIdx == 4) // NAVAL & SPY OPS
    {
        SpawnOpposing(TEXT("carrier"), 1, 400.f, false, false);
        SpawnOpposing(TEXT("ship"), 2, 1600.f, true, false);
        SpawnOpposing(TEXT("sub"), 2, 1800.f, true, false);
        SpawnOpposing(TEXT("lander"), 1, 900.f, false, false);
        SpawnOpposing(TEXT("spy"), 2, 1200.f, false, false);
        PushTacticalAlert(TEXT("LAB SCENARIO: NAVAL & SPY OPS"), TEXT("Carriers, Stealth Subs [E Sonar], Destroyers & Spies!"), Center, FLinearColor(0.28f, 0.84f, 0.98f, 1.f), 8.f);
    }
    else // FULL COMBINED ARMS (EPIC)
    {
        TestRangeMaxTech(0);
        TestRangeMaxTech(1);
        SpawnOpposing(TEXT("inf"), 6, 2800.f, true, false);
        SpawnOpposing(TEXT("at"), 2, 1800.f, true, false);
        SpawnOpposing(TEXT("tank"), 5, 2600.f, true, true);
        SpawnOpposing(TEXT("super_tank"), 2, 1200.f, true, true);
        SpawnOpposing(TEXT("drone_carrier"), 1, 500.f, false, false);
        SpawnOpposing(TEXT("idome"), 1, 700.f, false, false);
        SpawnOpposing(TEXT("ew"), 1, 900.f, false, false);
        SpawnOpposing(TEXT("heli"), 2, 1600.f, true, false);
        SpawnOpposing(TEXT("gunship"), 1, 300.f, true, false);
        TestRangeSpawnKey(0, TEXT("leader"), false, 1, Left);
        TestRangeSpawnKey(1, TEXT("leader"), false, 1, Right);
        PushTacticalAlert(TEXT("LAB SCENARIO: EPIC COMBINED ARMS"), TEXT("Full multi-branch cinematic battle — press F1 to command either side!"), Center, FLinearColor(1.f, 0.82f, 0.24f, 1.f), 10.f);
    }
}

int32 AWW3GameMode::TestRangeForceClash(const FVector& FocusCenter)
{
    bTestRangeStageFreeze = false;
    if (TestRangeAIMode == EWW3TestRangeAI::Passive) TestRangeSetAIMode(EWW3TestRangeAI::DefendOnly);
    UWorld* W = GetWorld();
    int32 Ordered = 0;
    for (AWW3Entity* E : Entities)
    {
        if (E && E->IsAlive() && !E->IsBuilding() && E->IsCombatUnit())
        {
            const float Dx = SimRandRange(W, -420.f, 420.f);
            const float Dy = SimRandRange(W, -650.f, 650.f);
            const FVector Off(Dx, Dy, 0.f);
            E->OrderMove(FocusCenter + Off, true);
            ++Ordered;
        }
    }
    PushTacticalAlert(TEXT("FORCE CLASH!"), FString::Printf(TEXT("%d units charging into battle!"), Ordered), FocusCenter, FLinearColor(1.f, 0.42f, 0.16f, 1.f), 6.f);
    return Ordered;
}

void AWW3GameMode::TestRangeTriggerBarrageShow(const FVector& FocusCenter)
{
    if (Teams.IsValidIndex(0)) Teams[0].GeneralPowerCooldown = 0.f;
    if (Teams.IsValidIndex(1)) Teams[1].GeneralPowerCooldown = 0.f;
    TryUseGeneralPower(0, FocusCenter + FVector(650.f, 0.f, 0.f));
    TryUseGeneralPower(1, FocusCenter + FVector(-650.f, 0.f, 0.f));
    SpawnSmokeZone(FocusCenter, 920.f, 14.f);
}
