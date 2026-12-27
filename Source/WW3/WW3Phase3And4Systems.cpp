#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3Entity.h"
#include "WW3PlayerController.h"
#include "WW3AudioSubsystem.h"
#include "WW3CoverPropActor.h"
#include "WW3LockstepSubsystem.h"
#include "WW3TechAndPerkSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3CombatSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3TownSectorActor.h"
#include "WW3CapturableActor.h"
#include "WW3FactionVisualRegistry.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

void AWW3GameMode::PopulateAll40MapsAndMedals()
{
    // 1. Ensure all 40 named ww3rts.pages.dev battlefields exist in Maps
    struct FMapRow { const TCHAR* Id; const TCHAR* Name; const TCHAR* Theme; int32 MinP; int32 MaxP; bool bWater; };
    static const FMapRow PagesMaps[] = {
        { TEXT("salang_pass"),     TEXT("Salang Pass - Afghanistan"),          TEXT("snow"),      2, 2, false },
        { TEXT("koblenz_rhine"),   TEXT("Koblenz - Rhine Crossing"),           TEXT("green"),     2, 2, true  },
        { TEXT("farasan_islands"), TEXT("Farasan Islands - Red Sea"),          TEXT("desert"),    2, 2, true  },
        { TEXT("dahlak_islands"),  TEXT("Dahlak Islands - Red Sea"),           TEXT("desert"),    2, 2, true  },
        { TEXT("euphrates"),       TEXT("Euphrates Crossing"),                 TEXT("desert"),    2, 2, true  },
        { TEXT("yemen_tihama"),    TEXT("Yemen: Tihama and Highlands"),        TEXT("desert"),    2, 2, true  },
        { TEXT("zagros"),          TEXT("Zagros: Mountain Fortress"),          TEXT("mountain"),  2, 2, false },
        { TEXT("bushehr_port"),    TEXT("Bushehr Port - Iran"),                TEXT("desert"),    2, 2, true  },
        { TEXT("hormuz"),          TEXT("Strait of Hormuz: Island Gate"),      TEXT("desert"),    2, 2, true  },
        { TEXT("taiwan_strait"),   TEXT("Taiwan Strait"),                      TEXT("green"),     2, 2, true  },
        { TEXT("murmansk"),        TEXT("Murmansk: Kola Peninsula"),           TEXT("snow"),      2, 2, true  },
        { TEXT("khyber_pass"),     TEXT("Khyber Pass: Gate of Fortresses"),    TEXT("mountain"),  2, 2, false },
        { TEXT("hajar_mountains"), TEXT("Hajar Mountains: Wadi Passes"),       TEXT("mountain"),  2, 2, false },
        { TEXT("southern_marshes"),TEXT("Southern Marshes"),                   TEXT("desert"),    2, 2, true  },
        { TEXT("black_sea_coast"), TEXT("Black Sea Coast: Green Mountains"),   TEXT("green"),     2, 2, true  },
        { TEXT("suez_canal"),      TEXT("Suez Canal - Ismailia"),              TEXT("desert"),    2, 4, true  },
        { TEXT("fulda_gap"),       TEXT("Fulda Gap - Germany"),                TEXT("green"),     2, 4, false },
        { TEXT("okinawa"),         TEXT("Okinawa - Ryukyu Chain"),             TEXT("green"),     2, 4, true  },
        { TEXT("lofoten"),         TEXT("Lofoten Islands - Norway"),           TEXT("snow"),      2, 4, true  },
        { TEXT("south_lebanon"),   TEXT("South Lebanon"),                      TEXT("mountain"),  2, 4, false },
        { TEXT("bandar_abbas"),    TEXT("Bandar Abbas: Persian Gulf"),         TEXT("desert"),    2, 4, true  },
        { TEXT("yemen_highlands"), TEXT("Yemen Highlands"),                    TEXT("mountain"),  2, 4, false },
        { TEXT("hawizeh_marshes"), TEXT("Hawizeh Marshes"),                    TEXT("desert"),    2, 4, true  },
        { TEXT("dodecanese"),      TEXT("Dodecanese Islands (Aegean)"),        TEXT("green"),     2, 4, true  },
        { TEXT("donbas_steppe"),   TEXT("Donbas Steppe"),                      TEXT("green"),     2, 4, false },
        { TEXT("mesopotamia"),     TEXT("Mesopotamia"),                        TEXT("desert"),    2, 4, true  },
        { TEXT("persian_plateau"), TEXT("Persian Plateau"),                    TEXT("desert"),    2, 4, false },
        { TEXT("siberian_taiga"),  TEXT("Siberian Taiga"),                     TEXT("snow"),      2, 4, false },
        { TEXT("lake_balaton"),    TEXT("Lake Balaton - Hungary"),             TEXT("green"),     2, 6, true  },
        { TEXT("mariana_islands"), TEXT("Mariana Islands - Pacific"),          TEXT("green"),     2, 6, true  },
        { TEXT("aegean_islands"),  TEXT("Aegean Islands"),                     TEXT("green"),     2, 6, true  },
        { TEXT("korean_dmz"),      TEXT("Korean DMZ: Iron Triangle"),          TEXT("snow"),      2, 6, false },
        { TEXT("empty_quarter"),   TEXT("Empty Quarter Edge"),                 TEXT("desert"),    2, 6, false },
        { TEXT("siwa_oasis"),      TEXT("Siwa Oasis (Egypt)"),                 TEXT("desert"),    6, 8, false },
        { TEXT("marshall_islands"),TEXT("Marshall Islands (Pacific)"),         TEXT("green"),     6, 8, true  },
        { TEXT("hindu_kush"),      TEXT("Hindu Kush"),                         TEXT("mountain"),  6, 8, false },
        { TEXT("kuwait_burgan"),   TEXT("Kuwait: Burgan Oil Fields"),          TEXT("desert"),    6, 8, false },
        { TEXT("rhine_front"),     TEXT("Rhine Front"),                        TEXT("green"),     6, 8, true  },
        { TEXT("yangtze_gorges"),  TEXT("Yangtze Gorges"),                     TEXT("green"),     6, 8, true  },
        { TEXT("sinai_mesa"),      TEXT("Sinai: Iron Mesa"),                   TEXT("desert"),    6, 8, false },
        // Cycle-1 New Iconic Conflict & Fun World Maps (7 new maps)
        { TEXT("suwalki_gap"),     TEXT("Suwalki Gap - Poland/Lithuania"),     TEXT("temperate"), 2, 4, false },
        { TEXT("south_china_sea"), TEXT("South China Sea - Spratly Reefs"),    TEXT("coastal"),   2, 4, true  },
        { TEXT("panama_canal"),    TEXT("Panama Canal - Miraflores Locks"),    TEXT("coastal"),   2, 4, true  },
        { TEXT("gibraltar"),       TEXT("Strait of Gibraltar - The Rock"),     TEXT("coastal"),   2, 4, true  },
        { TEXT("kashmir_lac"),     TEXT("Kashmir LAC - Siachen Glacier"),      TEXT("mountain"),  2, 4, false },
        { TEXT("alcatraz_rock"),        TEXT("Alcatraz Rock - San Francisco Bay"),    TEXT("coastal"),   2, 2, true  },
        { TEXT("downtown_metro"),       TEXT("Downtown Metro - Financial District"),  TEXT("urban"),     2, 4, false },
        // Cycle-4 New Iconic Global Conflict Maps (6 new maps)
        { TEXT("manhattan_bridges"),    TEXT("Manhattan Bridges - East River"),       TEXT("urban"),     2, 4, true  },
        { TEXT("arctic_convoy"),        TEXT("Arctic Convoy - Barents Sea"),          TEXT("snow"),      2, 4, true  },
        { TEXT("kaliningrad_pocket"),   TEXT("Kaliningrad Pocket - Baltic Coast"),    TEXT("temperate"), 2, 4, true  },
        { TEXT("bab_el_mandeb_strait"), TEXT("Bab el-Mandeb Strait - Red Sea Gate"),  TEXT("coastal"),   2, 4, true  },
        { TEXT("seoul_han_river"),      TEXT("Seoul - Han River Crossing"),           TEXT("urban"),     2, 4, true  },
        { TEXT("normandy_hedgerows"),   TEXT("Normandy Hedgerows - Bocage Coast"),    TEXT("green"),     2, 4, true  },
        // Cycle-5 New Iconic Global Conflict Maps (4 new maps)
        { TEXT("london_thames"),        TEXT("London - Thames Bridges"),              TEXT("urban"),     2, 4, true  },
        { TEXT("tokyo_bay"),            TEXT("Tokyo Bay - Rainbow Bridge"),           TEXT("coastal"),   2, 4, true  },
        { TEXT("donbas_industrial"),    TEXT("Donbas Industrial - Steelworks Front"), TEXT("urban"),     2, 4, false },
        { TEXT("red_sea_convoy"),       TEXT("Red Sea Convoy - Shipping Corridor"),   TEXT("coastal"),   2, 4, true  },
        // Cycle-6 New Iconic Global Conflict Maps (6 new maps)
        { TEXT("paris_seine"),          TEXT("Paris - Seine Bridges"),                TEXT("urban"),     2, 4, true  },
        { TEXT("istanbul_bosphorus"),   TEXT("Istanbul - Bosphorus Strait"),          TEXT("coastal"),   2, 4, true  },
        { TEXT("cairo_nile"),           TEXT("Cairo - Nile Delta & Giza"),            TEXT("desert"),    2, 4, true  },
        { TEXT("dubai_marina"),         TEXT("Dubai Marina - Palm Coast"),            TEXT("desert"),    2, 4, true  },
        { TEXT("baltic_suwalki"),       TEXT("Baltic - Suwalki Corridor"),            TEXT("temperate"), 2, 4, false },
        { TEXT("hormuz_island"),        TEXT("Hormuz Island - Persian Gulf Gate"),    TEXT("desert"),    2, 4, true  },
        // Cycle-7 New Iconic Global Conflict Maps (6 new maps)
        { TEXT("sydney_harbor"),        TEXT("Sydney Harbor - Opera Bay"),            TEXT("coastal"),   2, 4, true  },
        { TEXT("rome_tiber"),           TEXT("Rome - Tiber River & Colosseum"),       TEXT("urban"),     2, 4, true  },
        { TEXT("okinawa_naha"),         TEXT("Okinawa - Naha Harbor Chain"),          TEXT("coastal"),   2, 4, true  },
        { TEXT("golan_heights"),        TEXT("Golan Heights - Basalt Ridge"),         TEXT("mountain"),  2, 4, false },
        { TEXT("black_sea_crimea"),     TEXT("Black Sea - Crimea Isthmus"),           TEXT("coastal"),   2, 4, true  },
        { TEXT("panama_gatun"),         TEXT("Panama - Gatun Locks Corridor"),        TEXT("coastal"),   2, 4, true  },
        // Cycle-8 New Iconic Global Conflict Maps (6 new maps -> 126 total)
        { TEXT("berlin_spree"),         TEXT("Berlin - Spree & Brandenburg Gate"),    TEXT("urban"),     2, 4, true  },
        { TEXT("washington_potomac"),   TEXT("Washington DC - Potomac & Pentagon"),   TEXT("urban"),     2, 4, true  },
        { TEXT("mumbai_harbor"),        TEXT("Mumbai Harbor - Gateway of India"),     TEXT("coastal"),   2, 4, true  },
        { TEXT("rio_guanabara"),        TEXT("Rio de Janeiro - Guanabara Bay"),       TEXT("coastal"),   2, 4, true  },
        { TEXT("kashmir_siachen"),      TEXT("Kashmir - Siachen Glacier Ridge"),      TEXT("snow"),      2, 4, false },
        { TEXT("singapore_malacca"),    TEXT("Singapore - Malacca Strait Gate"),      TEXT("coastal"),   2, 4, true  },
        // Cycle-9 New Iconic Global Conflict Maps (6 new maps -> 132 total)
        { TEXT("new_york_harbor"),      TEXT("New York Harbor - Statue of Liberty"),  TEXT("urban"),     2, 4, true  },
        { TEXT("athens_piraeus"),       TEXT("Athens - Piraeus & Acropolis"),         TEXT("coastal"),   2, 4, true  },
        { TEXT("barcelona_port"),       TEXT("Barcelona - Port & Sagrada Familia"),   TEXT("urban"),     2, 4, true  },
        { TEXT("yucatan_cancun"),       TEXT("Yucatan - Cancun & Chichen Itza"),      TEXT("coastal"),   2, 4, true  },
        { TEXT("bosphorus_black_sea"),  TEXT("Bosphorus - Black Sea Strait"),         TEXT("coastal"),   2, 4, true  },
        { TEXT("taiwan_kaohsiung"),     TEXT("Taiwan - Kaohsiung Naval Port"),        TEXT("coastal"),   2, 4, true  },
        // Cycle-10 New Iconic Global Conflict Maps (6 new maps -> 138 total)
        { TEXT("beijing_ring"),         TEXT("Beijing - Ring Road & Forbidden City"), TEXT("urban"),     2, 4, false },
        { TEXT("kuala_lumpur_twin"),    TEXT("Kuala Lumpur - Petronas Twin Towers"),  TEXT("urban"),     2, 4, true  },
        { TEXT("toronto_lakefront"),    TEXT("Toronto - Lakefront & CN Tower"),       TEXT("urban"),     2, 4, true  },
        { TEXT("rotterdam_europoort"),  TEXT("Rotterdam - Europoort Harbor"),         TEXT("coastal"),   2, 4, true  },
        { TEXT("taiwan_penghu"),        TEXT("Taiwan - Penghu Archipelago"),          TEXT("coastal"),   2, 4, true  },
        { TEXT("sinai_suez_south"),     TEXT("Sinai - Suez South Canal Gate"),        TEXT("desert"),    2, 4, true  },
        // Cycle-11 New Iconic Global Conflict Maps (6 new maps -> 144 total)
        { TEXT("moscow_river"),         TEXT("Moscow - Moskva River & St. Basil's"),  TEXT("snow"),      2, 4, true  },
        { TEXT("delhi_yamuna"),         TEXT("Delhi - Yamuna River & Taj Mahal"),     TEXT("urban"),     2, 4, true  },
        { TEXT("kyoto_osaka_bay"),      TEXT("Kyoto-Osaka - Kansai Bay & Pavilion"),  TEXT("coastal"),   2, 4, true  },
        { TEXT("marseille_med"),        TEXT("Marseille - Mediterranean Port & Arc"), TEXT("coastal"),   2, 4, true  },
        { TEXT("finland_karelia"),      TEXT("Finland - Karelia Boreal Front"),       TEXT("snow"),      2, 4, false },
        { TEXT("yemen_aden_port"),      TEXT("Yemen - Aden Harbor & Red Sea Gate"),   TEXT("desert"),    2, 4, true  }
    };

    TSet<FName> Existing;
    for (const FWW3MapDef& M : Maps) Existing.Add(M.Id);
    for (const FMapRow& R : PagesMaps)
    {
        if (Existing.Contains(FName(R.Id))) continue;
        FWW3MapDef M;
        M.Id = FName(R.Id);
        M.Name = R.Name;
        M.Theme = FName(R.Theme);
        M.MinPlayers = R.MinP;
        M.MaxPlayers = R.MaxP;
        M.bHasWater = R.bWater;
        if (M.Theme == TEXT("snow"))          { M.GroundTint = FLinearColor(0.48f, 0.51f, 0.55f, 1.f); M.FogTint = FLinearColor(0.58f, 0.65f, 0.72f, 1.f); }
        else if (M.Theme == TEXT("green") || M.Theme == TEXT("temperate")) { M.GroundTint = FLinearColor(0.30f, 0.39f, 0.22f, 1.f); M.FogTint = FLinearColor(0.58f, 0.65f, 0.68f, 1.f); }
        else if (M.Theme == TEXT("mountain")) { M.GroundTint = FLinearColor(0.45f, 0.42f, 0.36f, 1.f); M.FogTint = FLinearColor(0.58f, 0.60f, 0.64f, 1.f); }
        else if (M.Theme == TEXT("urban"))    { M.GroundTint = FLinearColor(0.42f, 0.42f, 0.41f, 1.f); M.FogTint = FLinearColor(0.56f, 0.57f, 0.58f, 1.f); }
        else                                  { M.GroundTint = FLinearColor(0.56f, 0.49f, 0.37f, 1.f); M.FogTint = FLinearColor(0.62f, 0.54f, 0.42f, 1.f); }
        Maps.Add(M);
    }

    // 2. Build all 32 Medals (22 Nation Victories + 10 Tactical Challenges)
    AllMedals.Reset();
    for (const FName& FK : FactionOrder)
    {
        const FWW3FactionDef* FD = Factions.Find(FK);
        FWW3MedalDef MD;
        MD.Id = FName(*FString::Printf(TEXT("win_%s"), *FK.ToString()));
        MD.Name = FString::Printf(TEXT("%s Victory"), FD ? *FD->Name : *FK.ToString());
        MD.Description = FString::Printf(TEXT("Win a Battle commanding %s."), FD ? *FD->Name : *FK.ToString());
        AllMedals.Add(MD);
    }
    struct FSpecMedal { const TCHAR* Id; const TCHAR* Name; const TCHAR* Desc; };
    static const FSpecMedal Challenges[] = {
        { TEXT("ir_labbaik"),      TEXT("Iran: Labbaik ya Hussein"),    TEXT("Activate Supreme Leader Last Stand and achieve victory.") },
        { TEXT("rs_radwan"),       TEXT("Hezbollah: Radwan's Sons"),    TEXT("Win using Hezbollah ambush & tunnel tactics.") },
        { TEXT("rs_rock"),         TEXT("Hezbollah: Rock Stands"),      TEXT("Defend a Mountain Fortress through heavy bombardment.") },
        { TEXT("dw_raiders"),      TEXT("Ansarallah: Desert Raiders"),  TEXT("Win commanding Ansarallah rapid raiders.") },
        { TEXT("dw_steel"),        TEXT("Ansarallah: Steel Untouched"), TEXT("Destroy enemy armor with anti-tank fireteams.") },
        { TEXT("hold_mountain"),   TEXT("Hold the Mountain"),           TEXT("Achieve victory on a mountain battlefield.") },
        { TEXT("fire_and_fury"),   TEXT("Fire and Fury"),               TEXT("Launch a theater Superweapon or Bunker Buster.") },
        { TEXT("outnumbered"),     TEXT("Outnumbered"),                 TEXT("Win a battle on Hard or Brutal difficulty.") },
        { TEXT("iron_wall"),       TEXT("Iron Wall"),                   TEXT("Intercept incoming ordnance with Iron Dome or EW.") },
        { TEXT("vet_commander"),   TEXT("Veteran Commander"),           TEXT("Reach General Rank 3 or achieve 10+ kills in battle.") }
    };
    for (const FSpecMedal& C : Challenges)
    {
        FWW3MedalDef MD; MD.Id = FName(C.Id); MD.Name = C.Name; MD.Description = C.Desc;
        AllMedals.Add(MD);
    }

    LoadPlayerProfile();
}

void AWW3GameMode::LoadPlayerProfile()
{
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Profile.json"));
    FString JsonStr;
    if (FFileHelper::LoadFileToString(JsonStr, *Path))
    {
        TSharedPtr<FJsonObject> Root;
        if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(JsonStr), Root) && Root.IsValid())
        {
            Root->TryGetStringField(TEXT("callsign"), PlayerProfile.Callsign);
            Root->TryGetNumberField(TEXT("color_idx"), PlayerProfile.ColorIndex);
            Root->TryGetNumberField(TEXT("emblem_idx"), PlayerProfile.EmblemIndex);
            Root->TryGetNumberField(TEXT("matches_played"), PlayerProfile.MatchesPlayed);
            Root->TryGetNumberField(TEXT("matches_won"), PlayerProfile.MatchesWon);
            Root->TryGetNumberField(TEXT("highlights"), PlayerProfile.HighlightsSaved);
            PlayerProfile.UnlockedMedals.Reset();
            const TArray<TSharedPtr<FJsonValue>>* MArr = nullptr;
            if (Root->TryGetArrayField(TEXT("medals"), MArr) && MArr)
            {
                for (const TSharedPtr<FJsonValue>& V : *MArr) PlayerProfile.UnlockedMedals.AddUnique(FName(*V->AsString()));
            }
        }
    }
    for (FWW3MedalDef& M : AllMedals) M.bUnlocked = PlayerProfile.UnlockedMedals.Contains(M.Id);
}

void AWW3GameMode::SavePlayerProfile()
{
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("callsign"), PlayerProfile.Callsign);
    Root->SetNumberField(TEXT("color_idx"), PlayerProfile.ColorIndex);
    Root->SetNumberField(TEXT("emblem_idx"), PlayerProfile.EmblemIndex);
    Root->SetNumberField(TEXT("matches_played"), PlayerProfile.MatchesPlayed);
    Root->SetNumberField(TEXT("matches_won"), PlayerProfile.MatchesWon);
    Root->SetNumberField(TEXT("highlights"), PlayerProfile.HighlightsSaved);
    TArray<TSharedPtr<FJsonValue>> MArr;
    for (const FName& Id : PlayerProfile.UnlockedMedals) MArr.Add(MakeShared<FJsonValueString>(Id.ToString()));
    Root->SetArrayField(TEXT("medals"), MArr);

    FString Out;
    const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Out);
    FJsonSerializer::Serialize(Root, W);
    FFileHelper::SaveStringToFile(Out, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Profile.json")));
}

bool AWW3GameMode::UnlockMedal(FName MedalId)
{
    if (PlayerProfile.UnlockedMedals.Contains(MedalId)) return false;
    PlayerProfile.UnlockedMedals.Add(MedalId);
    FString NiceName = MedalId.ToString();
    for (FWW3MedalDef& M : AllMedals)
    {
        if (M.Id == MedalId) { M.bUnlocked = true; NiceName = M.Name; break; }
    }
    SavePlayerProfile();
    PushTacticalAlert(TEXT("★ MEDAL UNLOCKED"), NiceName, FindHQ(0) ? FindHQ(0)->GetActorLocation() : FVector::ZeroVector, FLinearColor(1.f, 0.84f, 0.24f, 1.f), 10.f);
    return true;
}

FLinearColor AWW3GameMode::GetProfileTeamColor(int32 ColorIdx)
{
    static const FLinearColor Palette[13] = {
        FLinearColor(0.22f, 0.90f, 0.42f, 1.f), // Emerald
        FLinearColor(0.96f, 0.78f, 0.22f, 1.f), // Gold
        FLinearColor(0.24f, 0.68f, 0.98f, 1.f), // Cobalt
        FLinearColor(0.96f, 0.28f, 0.22f, 1.f), // Crimson
        FLinearColor(0.98f, 0.54f, 0.16f, 1.f), // Amber
        FLinearColor(0.72f, 0.44f, 0.98f, 1.f), // Violet
        FLinearColor(0.20f, 0.88f, 0.86f, 1.f), // Cyan
        FLinearColor(0.86f, 0.86f, 0.88f, 1.f), // Silver
        FLinearColor(0.56f, 0.76f, 0.34f, 1.f), // Olive
        FLinearColor(0.94f, 0.40f, 0.68f, 1.f), // Rose
        FLinearColor(0.78f, 0.60f, 0.42f, 1.f), // Sand
        FLinearColor(0.32f, 0.46f, 0.84f, 1.f), // Navy
        FLinearColor(0.98f, 0.92f, 0.48f, 1.f)  // Sunburst
    };
    return Palette[FMath::Abs(ColorIdx) % 13];
}

FString AWW3GameMode::GetProfileEmblemName(int32 EmblemIdx)
{
    static const TCHAR* Names[11] = {
        TEXT("Star & Shield"), TEXT("Crescent Banner"), TEXT("Eagle Crest"), TEXT("Twin Swords"),
        TEXT("Iron Fortress"), TEXT("Thunderbolt"), TEXT("Falcon Wings"), TEXT("Crossed Rifles"),
        TEXT("Naval Anchor"), TEXT("Missile Spear"), TEXT("Golden Lion")
    };
    return Names[FMath::Abs(EmblemIdx) % 11];
}

void AWW3GameMode::PushTeamPing(int32 Kind, const FVector& WorldLoc)
{
    FWW3TeamPing P;
    P.Kind = Kind;
    P.WorldLoc = WorldLoc;
    P.TimeRemaining = 12.f;
    if (Kind == 0)      { P.Label = TEXT("ATTACK HERE!"); P.Color = FLinearColor(0.98f, 0.26f, 0.20f, 1.f); }
    else if (Kind == 1) { P.Label = TEXT("DEFEND SECTOR"); P.Color = FLinearColor(0.32f, 0.74f, 0.98f, 1.f); }
    else                { P.Label = TEXT("RALLY / MOVE");  P.Color = FLinearColor(0.30f, 0.94f, 0.48f, 1.f); }
    TeamPings.Add(P);
    if (TeamPings.Num() > 8) TeamPings.RemoveAt(0);
    PushTacticalAlert(TEXT("TEAM PING"), P.Label, WorldLoc, P.Color, 6.f);
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayUISFX(TEXT("click"), 0.75f);
    }
}

void AWW3GameMode::AddMapStroke(const FVector& StartWorld, const FVector& EndWorld)
{
    FWW3MapStroke S;
    S.StartWorld = StartWorld;
    S.EndWorld = EndWorld;
    S.Color = GetProfileTeamColor(PlayerProfile.ColorIndex);
    S.TimeRemaining = 25.f;
    MapStrokes.Add(S);
    if (MapStrokes.Num() > 48) MapStrokes.RemoveAt(0);
}

void AWW3GameMode::ClearMapStrokes()
{
    MapStrokes.Reset();
}

void AWW3GameMode::RecordKillForHighlight(const FVector& Loc)
{
    RecentKillTimestamps.Add(MatchTime);
    RecentKillTimestamps.RemoveAll([this](float T) { return (MatchTime - T) > 6.0f; });
    if (RecentKillTimestamps.Num() >= 4 && (MatchTime - LastHighlightTime) > 15.f)
    {
        LastHighlightTime = MatchTime;
        PlayerProfile.HighlightsSaved++;
        SavePlayerProfile();
        const FString Line = FString::Printf(TEXT("[t=%.1fs] Multi-kill (%d casualties in 6s) at (%.0f, %.0f)\n"),
            MatchTime, RecentKillTimestamps.Num(), Loc.X, Loc.Y);
        FFileHelper::SaveStringToFile(Line, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Highlights.log")),
            FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
        PushTacticalAlert(TEXT("★ HIGHLIGHT SAVED"), FString::Printf(TEXT("Multi-kill: %d units in 6s"), RecentKillTimestamps.Num()), Loc, FLinearColor(1.f, 0.86f, 0.24f, 1.f), 9.f);
    }
}

// ============================================================================
// Guided 7-Step Battle Tutorial (Hezbollah, $4,500 starting cash)
// ============================================================================

void AWW3GameMode::TickTutorial(float Dt)
{
    if (MatchMode != EWW3MatchMode::Tutorial || TutorialStep >= 7) return;

    bool bDone = false;
    if (TutorialStep == 0)
    {
        // Step 1/7: Build Power Generator (count >= 2 since base starts with 1)
        int32 Gens = 0;
        for (AWW3Entity* E : Entities) if (E && E->IsAlive() && E->Team == 0 && E->Def.Key == TEXT("gen")) ++Gens;
        bDone = (Gens >= 2);
    }
    else if (TutorialStep == 1)
    {
        bDone = HasBuilding(0, TEXT("depot"), false) || HasBuilding(0, TEXT("econ"), false);
    }
    else if (TutorialStep == 2)
    {
        int32 Bars = 0;
        for (AWW3Entity* E : Entities) if (E && E->IsAlive() && E->Team == 0 && E->Def.Key == TEXT("barracks")) ++Bars;
        bDone = (Bars >= 2);
    }
    else if (TutorialStep == 3)
    {
        bDone = HasBuilding(0, TEXT("factory"), false);
    }
    else if (TutorialStep == 4)
    {
        bDone = (CountUnits(0, TEXT("tank")) >= 3) || (CountUnits(0, TEXT("super_tank")) >= 1);
    }
    else if (TutorialStep == 5)
    {
        // Step 6/7: Supply Network (sup — Press L to inspect Supply Overlay & Territorial Logistics)
        if (UWorld* W = GetWorld())
        {
            if (AWW3PlayerController* PC = Cast<AWW3PlayerController>(W->GetFirstPlayerController()))
            {
                bDone = PC->bShowSupplyOverlay;
            }
        }
    }
    else if (TutorialStep == 6)
    {
        bDone = (WinnerTeam == 0) || (Teams.IsValidIndex(0) && Teams[0].Kills >= 2);
    }

    if (bDone)
    {
        TutorialStep++;
        if (TutorialStep >= 7)
        {
            PushTacticalAlert(TEXT("TUTORIAL COMPLETE!"), TEXT("You are ready for full Theater Command!"), FindHQ(0) ? FindHQ(0)->GetActorLocation() : FVector::ZeroVector, FLinearColor(0.30f, 0.96f, 0.50f, 1.f), 12.f);
        }
        else
        {
            PushTacticalAlert(FString::Printf(TEXT("TUTORIAL STEP %d/7"), TutorialStep + 1), GetTutorialStepTitle(), GetTutorialTargetWorld(), FLinearColor(0.98f, 0.82f, 0.24f, 1.f), 8.f);
        }
    }
}

FString AWW3GameMode::GetTutorialStepTitle() const
{
    static const TCHAR* Titles[7] = {
        TEXT("Step 1/7: Build a Power Generator"),
        TEXT("Step 2/7: Expand Resource Economy"),
        TEXT("Step 3/7: Construct Forward Barracks"),
        TEXT("Step 4/7: Build a War Factory"),
        TEXT("Step 5/7: Train Armor from War Factory"),
        TEXT("Step 6/7: Inspect Supply Network"),
        TEXT("Step 7/7: Launch Combined-Arms Assault")
    };
    return (TutorialStep >= 0 && TutorialStep < 7) ? Titles[TutorialStep] : TEXT("Tutorial Complete!");
}

FString AWW3GameMode::GetTutorialStepInstruction() const
{
    static const TCHAR* Tips[7] = {
        TEXT("Press [1] (or click Diesel Gen) and Left-Click near your HQ to power SAMs & Strike Centers."),
        TEXT("Press [7] to construct an Economy/Supply building to sustain late-game production."),
        TEXT("Press [2] to place a forward Barracks near the front line (hold Shift to queue multiple)."),
        TEXT("Press [3] to build a War Factory next to your base (unlocks tanks, drone carriers & EW)."),
        TEXT("Click your War Factory and press [1] to train an additional Tank into your battlegroup."),
        TEXT("Press [L] (or click [SUP] on the radar) to inspect Supply Lines & Territorial Logistics."),
        TEXT("Press Ctrl+A to select your army and Right-Click the enemy HQ across the battlefield!")
    };
    return (TutorialStep >= 0 && TutorialStep < 7) ? Tips[TutorialStep] : TEXT("Destroy all remaining enemy structures or return to Menu.");
}

FVector AWW3GameMode::GetTutorialTargetWorld() const
{
    AWW3Entity* HQ = FindHQ(0);
    const FVector HLoc = HQ ? HQ->GetActorLocation() : FVector(-11000.f, 0.f, 0.f);
    if (TutorialStep == 0) return HLoc + FVector(-900.f, -1500.f, 0.f);
    if (TutorialStep == 1) return HLoc + FVector(-1400.f, 1400.f, 0.f);
    if (TutorialStep == 2) return HLoc + FVector(1500.f, 1400.f, 0.f);
    if (TutorialStep == 3) return HLoc + FVector(1700.f, -1300.f, 0.f);
    if (TutorialStep == 4) return HLoc + FVector(1700.f, -1300.f, 0.f);
    if (TutorialStep == 5) return HLoc + FVector(3200.f, 0.f, 0.f);
    AWW3Entity* EHQ = FindHQ(1);
    return EHQ ? EHQ->GetActorLocation() : FVector(11000.f, 0.f, 0.f);
}

void AWW3GameMode::SkipTutorialStep()
{
    if (TutorialStep < 7) TutorialStep++;
}

// ============================================================================
// Distinct Procedural Layouts Across All 40 Battlefields
// ============================================================================

void AWW3GameMode::BuildDistinctMapFeatures(const FWW3MapDef* CurMap, const FVector& Base0, const FVector& Base1)
{
    UWorld* W = GetWorld();
    if (!W || !CurMap) return;

    const uint32 Seed = GetTypeHash(CurMap->Id);
    FRandomStream Rng((int32)(Seed & 0x7FFFFFFF));
    const FVector Mid = (Base0 + Base1) * 0.5f;

    UStaticMesh* Tree1   = ResolveMesh(TEXT("/Game/Assets/BakedModels/tree1/tree1/StaticMeshes/tree1"), NAME_None);
    UStaticMesh* Tree2   = ResolveMesh(TEXT("/Game/Assets/BakedModels/tree2/tree2/StaticMeshes/tree2"), NAME_None);
    UStaticMesh* BldM    = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_barr/b_barr/StaticMeshes/b_barr"), NAME_None);
    UStaticMesh* ContM   = ResolveMesh(TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container"), NAME_None);
    UStaticMesh* SandM   = ResolveMesh(TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag"), NAME_None);
    UStaticMesh* BoulderM = ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01"), NAME_None);

    FActorSpawnParameters P;
    P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    auto SpawnFeatureProp = [&](UStaticMesh* M, const FVector& Pos, float Yaw, const FVector& Scale, UMaterialInterface* MatOverride = nullptr)
    {
        if (!M) return;
        FHitResult Hit;
        float Z = 0.f;
        if (W->LineTraceSingleByObjectType(Hit, FVector(Pos.X, Pos.Y, 5000.f), FVector(Pos.X, Pos.Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionQueryParams(SCENE_QUERY_STAT(WW3MapFeat), false)))
        {
            Z = Hit.ImpactPoint.Z;
            if (Z < -30.f) return;
        }
        if (AStaticMeshActor* Act = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FVector(Pos.X, Pos.Y, Z), FRotator(0.f, Yaw, 0.f), P))
        {
            UStaticMeshComponent* SMC = Act->GetStaticMeshComponent();
            SMC->SetMobility(EComponentMobility::Movable);
            SMC->SetStaticMesh(M);
            SMC->SetWorldScale3D(Scale);
            if (MatOverride)
            {
                for (int32 mi = 0; mi < SMC->GetNumMaterials(); ++mi) SMC->SetMaterial(mi, MatOverride);
            }
            BattlefieldProps.Add(Act);
        }
    };

    if (CurMap->Theme == TEXT("mountain") || CurMap->Theme == TEXT("snow"))
    {
        // Verified Poly Haven photogrammetry rocky boulders framing mountain choke passes + pine forest belts
        const float BoulderBaseSpan = BoulderM ? FMath::Max3<float>((float)BoulderM->GetBounds().BoxExtent.X * 2.f, (float)BoulderM->GetBounds().BoxExtent.Y * 2.f, 1.f) : 100.f;
        for (int32 i = 0; i < 14; ++i)
        {
            const float X = Mid.X + Rng.FRandRange(-7200.f, 7200.f);
            const float Y = (i % 2 == 0 ? 1.f : -1.f) * Rng.FRandRange(2200.f, 7400.f);
            if (BoulderM)
            {
                const float BaseS = Rng.FRandRange(680.f, 1280.f) / BoulderBaseSpan;
                SpawnFeatureProp(BoulderM, FVector(X, Y, 0.f), Rng.FRandRange(0.f, 360.f),
                    FVector(BaseS * Rng.FRandRange(0.9f, 1.35f), BaseS * Rng.FRandRange(0.85f, 1.25f), BaseS * Rng.FRandRange(0.75f, 1.20f)));
            }
            else
            {
                SpawnFeatureProp(CubeMesh, FVector(X, Y, 0.f), Rng.FRandRange(0.f, 360.f), FVector(Rng.FRandRange(4.f, 8.f), Rng.FRandRange(3.f, 6.f), Rng.FRandRange(2.2f, 4.5f)), GetConcreteMaterial());
            }
            if (Tree1) SpawnFeatureProp(Tree1, FVector(X + 420.f, Y - 320.f, 0.f), Rng.FRandRange(0.f, 360.f), FVector(Rng.FRandRange(1.4f, 2.2f)));
        }
    }
    else if (CurMap->Theme == TEXT("green") || CurMap->Theme == TEXT("temperate"))
    {
        // European / Asian forested ridges + central urban town block (Qeshm / Fulda style)
        for (int32 i = 0; i < 24; ++i)
        {
            const float X = Mid.X + Rng.FRandRange(-8500.f, 8500.f);
            const float Y = Rng.FRandRange(-6800.f, 6800.f);
            if (FMath::Abs(Y) < 1100.f) continue; // Keep central road lane clear
            SpawnFeatureProp((i % 2 == 0) ? Tree1 : Tree2, FVector(X, Y, 0.f), Rng.FRandRange(0.f, 360.f), FVector(Rng.FRandRange(1.5f, 2.6f)));
        }
        // Central town compound
        for (int32 b = 0; b < 4; ++b)
        {
            const float BX = Mid.X + ((b % 2 == 0) ? -750.f : 750.f);
            const float BY = Mid.Y + ((b < 2) ? 1850.f : -1850.f);
            SpawnFeatureProp(BldM ? BldM : ContM, FVector(BX, BY, 0.f), b * 90.f, FVector(1.35f));
        }
    }
    else
    {
        // Desert / Gulf / Strait maps: port container yards, dunes/mesas & fortified desert checkpoints
        for (int32 i = 0; i < 16; ++i)
        {
            const float X = Mid.X + Rng.FRandRange(-7800.f, 7800.f);
            const float Y = (i % 2 == 0 ? 1.f : -1.f) * Rng.FRandRange(1900.f, 6900.f);
            SpawnFeatureProp((i % 2 == 0 && ContM) ? ContM : SandM, FVector(X, Y, 0.f), Rng.FRandRange(0.f, 180.f), FVector(Rng.FRandRange(1.6f, 2.5f)), (i % 2 == 0) ? GetMilContainerMaterial() : nullptr);
        }
    }
}

// ============================================================================
// In-Game 15-Brush Map Editor (F4)
// ============================================================================

void AWW3GameMode::ApplyEditorBrushAt(const FVector& WorldLoc)
{
    UWorld* W = GetWorld();
    if (!W) return;

    auto PlaceOne = [&](const FVector& Pos)
    {
        if (EditorBrush == EWW3EditorBrush::Erase)
        {
            for (int32 i = EditorSpawnedActors.Num() - 1; i >= 0; --i)
            {
                if (IsValid(EditorSpawnedActors[i]) && FVector::Dist2D(EditorSpawnedActors[i]->GetActorLocation(), Pos) < 650.f)
                {
                    EditorSpawnedActors[i]->Destroy();
                    EditorSpawnedActors.RemoveAt(i);
                }
            }
            CustomMapProps.RemoveAll([&](const FWW3EditorPropRecord& R) { return FVector::Dist2D(R.Location, Pos) < 650.f; });
            return;
        }
        if (EditorBrush == EWW3EditorBrush::Move) return;

        UStaticMesh* Mesh = CubeMesh.Get();
        FVector Scale(2.4f);
        if (EditorBrush == EWW3EditorBrush::Forest)      { Mesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/tree1/tree1/StaticMeshes/tree1"), NAME_None); Scale = FVector(2.2f); }
        else if (EditorBrush == EWW3EditorBrush::Town || EditorBrush == EWW3EditorBrush::Hamlet) { Mesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_barr/b_barr/StaticMeshes/b_barr"), NAME_None); Scale = FVector(1.6f); }
        else if (EditorBrush == EWW3EditorBrush::Oil)    { Mesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/watertower/watertower/StaticMeshes/watertower"), NAME_None); Scale = FVector(1.8f); }
        else if (EditorBrush == EWW3EditorBrush::Supply) { Mesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/container/container/StaticMeshes/container"), NAME_None); Scale = FVector(2.2f); }
        else if (EditorBrush == EWW3EditorBrush::Bridge || EditorBrush == EWW3EditorBrush::Road) { Mesh = PlaneMesh.Get(); Scale = FVector(8.5f, 4.2f, 1.f); }
        else if (EditorBrush == EWW3EditorBrush::RaiseRidge || EditorBrush == EWW3EditorBrush::Rocks)
        {
            Mesh = ResolveMesh(TEXT("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01"), NAME_None);
            if (Mesh)
            {
                const float Span = FMath::Max3<float>((float)Mesh->GetBounds().BoxExtent.X * 2.f, (float)Mesh->GetBounds().BoxExtent.Y * 2.f, 1.f);
                const float TargetSpan = (EditorBrush == EWW3EditorBrush::RaiseRidge) ? 950.f : 560.f;
                const float Sc = TargetSpan / Span;
                Scale = FVector(Sc * 1.15f, Sc, Sc * (EditorBrush == EWW3EditorBrush::RaiseRidge ? 1.1f : 0.85f));
            }
            else
            {
                Mesh = CubeMesh.Get();
                Scale = FVector(6.5f, 5.2f, 3.2f);
            }
        }
        else if (EditorBrush == EWW3EditorBrush::LowerWater || EditorBrush == EWW3EditorBrush::River) { Mesh = PlaneMesh.Get(); Scale = FVector(9.0f, 9.0f, 1.f); }
        else if (EditorBrush == EWW3EditorBrush::Start)  { Mesh = CylinderMesh.Get(); Scale = FVector(3.5f, 3.5f, 0.35f); }
        if (!Mesh) Mesh = CubeMesh.Get();

        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if (AStaticMeshActor* Act = W->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), FVector(Pos.X, Pos.Y, Pos.Z + 8.f), FRotator::ZeroRotator, P))
        {
            UStaticMeshComponent* SMC = Act->GetStaticMeshComponent();
            SMC->SetMobility(EComponentMobility::Movable);
            SMC->SetStaticMesh(Mesh);
            SMC->SetWorldScale3D(Scale);
            if (EditorBrush == EWW3EditorBrush::LowerWater || EditorBrush == EWW3EditorBrush::River)
            {
                if (UMaterialInterface* WaterMat = GetWaterMaterial())
                {
                    if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(WaterMat, Act))
                    {
                        MID->SetVectorParameterValue(TEXT("ShallowColor"), FLinearColor(0.04f, 0.16f, 0.19f, 1.f));
                        MID->SetVectorParameterValue(TEXT("DeepColor"), FLinearColor(0.012f, 0.045f, 0.075f, 1.f));
                        SMC->SetMaterial(0, MID);
                    }
                    else
                    {
                        SMC->SetMaterial(0, WaterMat);
                    }
                }
            }
            EditorSpawnedActors.Add(Act);
            FWW3EditorPropRecord Rec; Rec.Brush = EditorBrush; Rec.Location = Pos; Rec.Scale = Scale.X;
            CustomMapProps.Add(Rec);
        }
    };

    PlaceOne(WorldLoc);
    if (EditorSymmetry >= 1) PlaceOne(FVector(-WorldLoc.X, WorldLoc.Y, WorldLoc.Z));
    if (EditorSymmetry >= 2)
    {
        PlaceOne(FVector(WorldLoc.X, -WorldLoc.Y, WorldLoc.Z));
        PlaceOne(FVector(-WorldLoc.X, -WorldLoc.Y, WorldLoc.Z));
    }
}

bool AWW3GameMode::RunEditorFairPlayCheck(FString& OutReport) const
{
    int32 LeftN = 0, RightN = 0, OilN = 0, TownN = 0;
    for (const FWW3EditorPropRecord& R : CustomMapProps)
    {
        if (R.Location.X < 0.f) ++LeftN; else ++RightN;
        if (R.Brush == EWW3EditorBrush::Oil) ++OilN;
        if (R.Brush == EWW3EditorBrush::Town) ++TownN;
    }
    const bool bBalanced = FMath::Abs(LeftN - RightN) <= 2;
    OutReport = FString::Printf(TEXT("FAIR-PLAY %s: Props=%d (L:%d R:%d) | Oils=%d | Towns=%d"),
        bBalanced ? TEXT("PASS") : TEXT("ASYMMETRIC"), CustomMapProps.Num(), LeftN, RightN, OilN, TownN);
    return bBalanced;
}

bool AWW3GameMode::SaveCustomMap(const FString& MapName, FString* OutMsg)
{
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("name"), MapName);
    Root->SetNumberField(TEXT("biome"), EditorBiome);
    TArray<TSharedPtr<FJsonValue>> Arr;
    for (const FWW3EditorPropRecord& R : CustomMapProps)
    {
        TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
        O->SetNumberField(TEXT("brush"), (int32)R.Brush);
        O->SetNumberField(TEXT("x"), R.Location.X);
        O->SetNumberField(TEXT("y"), R.Location.Y);
        O->SetNumberField(TEXT("z"), R.Location.Z);
        Arr.Add(MakeShared<FJsonValueObject>(O));
    }
    Root->SetArrayField(TEXT("props"), Arr);
    FString Out;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out));
    const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CustomMaps"));
    IFileManager::Get().MakeDirectory(*Dir, true);
    const FString FilePath = FPaths::Combine(Dir, MapName + TEXT(".ww3map.json"));
    const bool bOk = FFileHelper::SaveStringToFile(Out, *FilePath);
    if (OutMsg) *OutMsg = bOk ? FString::Printf(TEXT("Saved custom map (%d props) to %s"), CustomMapProps.Num(), *MapName) : TEXT("Failed to save custom map");
    return bOk;
}

bool AWW3GameMode::LoadCustomMap(const FString& MapName, FString* OutMsg)
{
    const FString FilePath = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("CustomMaps"), MapName + TEXT(".ww3map.json"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *FilePath)) { if (OutMsg) *OutMsg = TEXT("No saved custom map found"); return false; }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()) return false;

    for (AActor* A : EditorSpawnedActors) if (IsValid(A)) A->Destroy();
    EditorSpawnedActors.Reset();
    CustomMapProps.Reset();
    Root->TryGetNumberField(TEXT("biome"), EditorBiome);
    const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
    if (Root->TryGetArrayField(TEXT("props"), Arr) && Arr)
    {
        const int32 SavedSym = EditorSymmetry;
        EditorSymmetry = 0;
        for (const TSharedPtr<FJsonValue>& V : *Arr)
        {
            const TSharedPtr<FJsonObject> O = V->AsObject();
            int32 B = 0; double X = 0, Y = 0, Z = 0;
            O->TryGetNumberField(TEXT("brush"), B);
            O->TryGetNumberField(TEXT("x"), X); O->TryGetNumberField(TEXT("y"), Y); O->TryGetNumberField(TEXT("z"), Z);
            EditorBrush = static_cast<EWW3EditorBrush>(FMath::Clamp(B, 0, 14));
            ApplyEditorBrushAt(FVector(X, Y, Z));
        }
        EditorSymmetry = SavedSym;
    }
    if (OutMsg) *OutMsg = FString::Printf(TEXT("Loaded custom map (%d props)"), CustomMapProps.Num());
    return true;
}

void AWW3GameMode::PlayCustomMapNow()
{
    bMapEditorActive = false;
    PushTacticalAlert(TEXT("CUSTOM MAP LIVE"), FString::Printf(TEXT("Playing with %d custom props"), CustomMapProps.Num()), FVector::ZeroVector, FLinearColor(0.32f, 0.94f, 0.50f, 1.f), 8.f);
}

// ============================================================================
// Multi-Slot Full Mid-Match Battle Save / Load v2 (F5 / F9 / Continue / Load)
// ============================================================================

namespace
{
    FString SanitizeBattleSlotName(const FString& SlotName)
    {
        FString Clean = SlotName.TrimStartAndEnd();
        Clean.ReplaceInline(TEXT("/"), TEXT("_"));
        Clean.ReplaceInline(TEXT("\\"), TEXT("_"));
        Clean.ReplaceInline(TEXT(".."), TEXT("_"));
        return Clean.IsEmpty() ? TEXT("QuickSave") : Clean;
    }

    TArray<TSharedPtr<FJsonValue>> NameArrayToJson(const TArray<FName>& Names)
    {
        TArray<TSharedPtr<FJsonValue>> Arr;
        Arr.Reserve(Names.Num());
        for (const FName& N : Names)
        {
            if (!N.IsNone())
            {
                Arr.Add(MakeShared<FJsonValueString>(N.ToString()));
            }
        }
        return Arr;
    }

    void JsonArrayToNameArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* FieldName, TArray<FName>& OutNames)
    {
        OutNames.Reset();
        const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
        if (!Obj.IsValid() || !Obj->TryGetArrayField(FieldName, Arr) || !Arr)
        {
            return;
        }
        OutNames.Reserve(Arr->Num());
        for (const TSharedPtr<FJsonValue>& V : *Arr)
        {
            FString S;
            if (V.IsValid() && V->TryGetString(S) && !S.IsEmpty())
            {
                OutNames.Add(FName(*S));
            }
        }
    }

    const TCHAR* CanonicalSaveGeneralPowerKeys[] = {
        TEXT("bounty"),
        TEXT("recon"),
        TEXT("repair"),
        TEXT("para"),
        TEXT("barrage"),
        TEXT("mil"),
        TEXT("smug"),
        TEXT("bb"),
        TEXT("nat")
    };
}

bool AWW3GameMode::SaveBattleToSlot(const FString& SlotName, FString* OutMsg)
{
    const FString CleanSlot = SanitizeBattleSlotName(SlotName);
    const FString SavedAtIso = FDateTime::UtcNow().ToIso8601();

    UWorld* W = GetWorld();
    UWW3LockstepSubsystem* Lockstep = W ? W->GetSubsystem<UWW3LockstepSubsystem>() : nullptr;
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;

    // Resolve current map ID & clean package LevelPath
    const FWW3MapDef* CurMap = GetCurrentMap();
    const FName ResolvedMapId = bIsAuthoredMap && !ActiveAuthoredMapId.IsNone()
        ? ActiveAuthoredMapId
        : (CurMap ? CurMap->Id : NAME_None);

    FString LevelPath = TEXT("/Game/Maps/WW3_Main");
    if (W)
    {
        const FString RawPkg = W->GetOutermost() ? W->GetOutermost()->GetName() : W->GetMapName();
        FWW3CuratedMapEntry CuratedMatch;
        if (UWW3CuratedMapConfig::FindCuratedMapByLevelPath(RawPkg, CuratedMatch)
            || UWW3CuratedMapConfig::FindCuratedMapByLevelPath(W->GetMapName(), CuratedMatch))
        {
            if (!CuratedMatch.LevelPath.IsEmpty())
            {
                LevelPath = CuratedMatch.LevelPath;
            }
        }
        else
        {
            const FString CleanPkg = UWorld::RemovePIEPrefix(RawPkg);
            if (CleanPkg.StartsWith(TEXT("/Game/")))
            {
                LevelPath = CleanPkg;
            }
        }
    }

    const float PlayerFundsVal = Teams.IsValidIndex(0) ? Teams[0].Funds : 3000.f;
    const int32 PlayerTechTierVal = TechSys
        ? TechSys->GetTeamTechTier(0)
        : (Teams.IsValidIndex(0) ? Teams[0].TechTier : 1);
    const int32 TownsOwnedVal = TownSys
        ? TownSys->GetTeamTownCount(0)
        : (Teams.IsValidIndex(0) ? Teams[0].TownsOwned : 0);

    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("version"), 2);

    // Backwards-compatible v1 top-level fields
    Root->SetNumberField(TEXT("mode"), static_cast<int32>(MatchMode));
    Root->SetStringField(TEXT("pfac"), PlayerFaction.ToString());
    Root->SetStringField(TEXT("efac"), EnemyFaction.ToString());
    Root->SetNumberField(TEXT("map"), SelectedMapIndex);
    Root->SetNumberField(TEXT("time"), MatchTime);

    // v2 structured header
    TSharedRef<FJsonObject> HeaderObj = MakeShared<FJsonObject>();
    HeaderObj->SetStringField(TEXT("slotName"), CleanSlot);
    HeaderObj->SetStringField(TEXT("savedAtIso"), SavedAtIso);
    HeaderObj->SetNumberField(TEXT("matchMode"), static_cast<int32>(MatchMode));
    HeaderObj->SetStringField(TEXT("mapId"), ResolvedMapId.IsNone() ? TEXT("") : ResolvedMapId.ToString());
    HeaderObj->SetStringField(TEXT("mapName"), GetActiveMapDisplayName());
    HeaderObj->SetNumberField(TEXT("mapIndex"), SelectedMapIndex);
    HeaderObj->SetStringField(TEXT("levelPath"), LevelPath);
    HeaderObj->SetStringField(TEXT("playerFaction"), PlayerFaction.ToString());
    HeaderObj->SetStringField(TEXT("enemyFaction"), EnemyFaction.ToString());
    HeaderObj->SetNumberField(TEXT("aiDifficulty"), AIDifficulty);
    HeaderObj->SetNumberField(TEXT("missionIndex"), ActiveMissionIndex);
    HeaderObj->SetNumberField(TEXT("conditionIndex"), SelectedConditionIndex);
    HeaderObj->SetNumberField(TEXT("seasonIndex"), SelectedSeasonIndex);
    HeaderObj->SetBoolField(TEXT("bFogOfWar"), bFogOfWarEnabled);
    HeaderObj->SetNumberField(TEXT("matchTime"), MatchTime);
    HeaderObj->SetNumberField(TEXT("timeOfDayHours"), TimeOfDayHours);
    HeaderObj->SetStringField(TEXT("weatherKey"), CurrentWeather.Key.IsNone() ? TEXT("clear") : CurrentWeather.Key.ToString());
    HeaderObj->SetNumberField(TEXT("winnerTeam"), WinnerTeam);
    HeaderObj->SetNumberField(TEXT("playerFunds"), PlayerFundsVal);
    HeaderObj->SetNumberField(TEXT("playerTechTier"), PlayerTechTierVal);
    HeaderObj->SetNumberField(TEXT("townsOwned"), TownsOwnedVal);
    Root->SetObjectField(TEXT("header"), HeaderObj);

    // Lockstep deterministic state
    if (Lockstep)
    {
        TSharedRef<FJsonObject> LockObj = MakeShared<FJsonObject>();
        LockObj->SetNumberField(TEXT("currentTick"), static_cast<double>(Lockstep->GetCurrentTick()));
        LockObj->SetStringField(TEXT("rngState"), FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Lockstep->GetRngState())));
        LockObj->SetStringField(TEXT("lastChecksum"), FString::Printf(TEXT("%llu"), static_cast<unsigned long long>(Lockstep->GetLastChecksum())));
        Root->SetObjectField(TEXT("lockstep"), LockObj);
    }

    // Teams + UWW3TechAndPerkSubsystem per-team state
    TArray<TSharedPtr<FJsonValue>> TArr;
    TArr.Reserve(Teams.Num());
    for (int32 i = 0; i < Teams.Num(); ++i)
    {
        const FWW3TeamState& T = Teams[i];
        TSharedRef<FJsonObject> TO = MakeShared<FJsonObject>();

        const int32 TechTierVal = TechSys ? FMath::Max(T.TechTier, TechSys->GetTeamTechTier(i)) : T.TechTier;
        const bool bHeavyGroundVal = T.bTechHeavyGround || (TechSys && TechSys->HasTechHeavyGround(i));
        const bool bAirFireVal = T.bTechAirFire || (TechSys && TechSys->HasTechAirFire(i));
        const bool bTotalWarVal = T.bTechTotalWar || (TechTierVal >= 3);
        const int32 GenXPVal = TechSys ? FMath::Max(T.GeneralXP, TechSys->GetGeneralXP(i)) : T.GeneralXP;
        const int32 GenRankVal = TechSys ? FMath::Max(T.GeneralRank, TechSys->GetGeneralRank(i)) : T.GeneralRank;
        const int32 GenPointsVal = TechSys ? TechSys->GetGeneralPoints(i) : T.GeneralPoints;

        const float SysMom = TechSys ? TechSys->GetMomentum(i) : 0.f;
        const float SysSurge = TechSys ? TechSys->GetMomentumSurgeRemaining(i) : 0.f;
        const float EffSurge = FMath::Max(T.MomentumSurgeTimer, SysSurge);
        const float EffMomentum = (TechSys && TechSys->IsMomentumSurgeActive(i))
            ? SysMom
            : FMath::Max(T.Momentum, SysMom);

        const FWW3FactionDef* TeamFac = GetTeamFaction(i);
        const uint8 BlocIdx = TechSys
            ? TechSys->GetTeamBlocIndex(i)
            : (TeamFac ? static_cast<uint8>(TeamFac->Bloc) : 0u);

        TO->SetNumberField(TEXT("teamId"), T.TeamId);
        TO->SetStringField(TEXT("faction"), T.Faction.ToString());
        TO->SetBoolField(TEXT("bAI"), T.bAI);
        TO->SetBoolField(TEXT("bDefeated"), T.bDefeated);
        TO->SetNumberField(TEXT("funds"), T.Funds);
        TO->SetNumberField(TEXT("bp"), T.BattlePoints);
        TO->SetNumberField(TEXT("powerMade"), T.PowerMade);
        TO->SetNumberField(TEXT("powerUsed"), T.PowerUsed);
        TO->SetNumberField(TEXT("morale"), T.Morale);
        TO->SetNumberField(TEXT("superCharge"), T.SuperCharge);
        TO->SetNumberField(TEXT("kills"), T.Kills);
        TO->SetNumberField(TEXT("losses"), T.Losses);
        TO->SetBoolField(TEXT("cmdr_lost"), T.bCommanderLost);
        TO->SetNumberField(TEXT("techTier"), TechTierVal);
        TO->SetBoolField(TEXT("t1"), bHeavyGroundVal);
        TO->SetBoolField(TEXT("t2"), bAirFireVal);
        TO->SetBoolField(TEXT("t3"), bTotalWarVal);
        TO->SetNumberField(TEXT("bloc_lvl"), T.BlocDoctrineLevel);
        TO->SetNumberField(TEXT("blocEconBuilt"), T.BlocEconBuilt);
        TO->SetNumberField(TEXT("blocIndex"), static_cast<int32>(BlocIdx));
        TO->SetNumberField(TEXT("xp"), GenXPVal);
        TO->SetNumberField(TEXT("rank"), GenRankVal);
        TO->SetNumberField(TEXT("generalPoints"), GenPointsVal);
        TO->SetNumberField(TEXT("momentum"), EffMomentum);
        TO->SetNumberField(TEXT("momentumSurgeTimer"), EffSurge);

        // AI state
        TO->SetNumberField(TEXT("aiStyle"), static_cast<int32>(T.AIStyle));
        TO->SetNumberField(TEXT("aiThink"), T.AIThink);
        TO->SetNumberField(TEXT("aiBuildIdx"), T.AIBuildIndex);
        TO->SetNumberField(TEXT("aiWaveSize"), T.AIWaveSize);
        TO->SetNumberField(TEXT("aiFirstWaveAt"), T.AIFirstWaveAt);
        TO->SetNumberField(TEXT("aiWavesSent"), T.AIWavesSent);

        // Cooldowns & timers
        TO->SetNumberField(TEXT("cdLeaderAbility"), T.LeaderAbilityCooldown);
        TO->SetNumberField(TEXT("cdGeneralPower"), T.GeneralPowerCooldown);
        TO->SetNumberField(TEXT("cdAirborne"), T.AirborneCooldown);
        TO->SetNumberField(TEXT("cdRepairPower"), T.RepairPowerCooldown);
        TO->SetNumberField(TEXT("cdBunkerBuster"), T.BunkerBusterCooldown);
        TO->SetNumberField(TEXT("cdNationPower"), T.NationPowerCooldown);
        TO->SetNumberField(TEXT("cdBlocSignature"), T.BlocSignatureCooldown);
        TO->SetNumberField(TEXT("cdSurgeOrder"), T.SurgeOrderCooldown);
        TO->SetNumberField(TEXT("cdEmergencyFund"), T.EmergencyFundCooldown);
        TO->SetNumberField(TEXT("cdDenyPosition"), T.DenyPositionCooldown);
        TO->SetNumberField(TEXT("cdPlan"), T.PlanCooldown);
        TO->SetNumberField(TEXT("surgeProdTimer"), T.SurgeProdTimer);
        TO->SetNumberField(TEXT("surgeRetoolTimer"), T.SurgeRetoolTimer);
        TO->SetNumberField(TEXT("emergencyFundPenaltyTimer"), T.EmergencyFundPenaltyTimer);
        TO->SetNumberField(TEXT("upgradeDamageMult"), T.UpgradeDamageMult);
        TO->SetNumberField(TEXT("upgradeHPMult"), T.UpgradeHPMult);

        TO->SetNumberField(TEXT("activePosture"), static_cast<int32>(T.ActivePosture));
        TO->SetNumberField(TEXT("permanentPlan"), static_cast<int32>(T.PermanentPlan));

        TO->SetArrayField(TEXT("researchedUpgrades"), NameArrayToJson(T.ResearchedUpgrades));
        TO->SetArrayField(TEXT("tunnelStoredUnitKeys"), NameArrayToJson(T.TunnelStoredUnitKeys));
        TO->SetArrayField(TEXT("permanentOnePerMatchLost"), NameArrayToJson(T.PermanentOnePerMatchLost));

        if (T.AutoBuildTargets.Num() > 0)
        {
            TSharedRef<FJsonObject> AutoObj = MakeShared<FJsonObject>();
            for (const TPair<FName, int32>& Pair : T.AutoBuildTargets)
            {
                if (!Pair.Key.IsNone() && Pair.Value > 0)
                {
                    AutoObj->SetNumberField(Pair.Key.ToString(), Pair.Value);
                }
            }
            TO->SetObjectField(TEXT("autoBuildTargets"), AutoObj);
        }

        if (TechSys)
        {
            TArray<TSharedPtr<FJsonValue>> BlocUpgArr;
            const TArray<FWW3BlocUpgradeSpec> BlocSpecs = TechSys->GetBlocUpgradesForBloc(BlocIdx);
            for (const FWW3BlocUpgradeSpec& Spec : BlocSpecs)
            {
                if (TechSys->HasBlocUpgrade(i, Spec.Id))
                {
                    BlocUpgArr.Add(MakeShared<FJsonValueString>(Spec.Id.ToString()));
                }
            }
            TO->SetArrayField(TEXT("researchedBlocUpgrades"), BlocUpgArr);

            TSharedRef<FJsonObject> PowerLvObj = MakeShared<FJsonObject>();
            for (const TCHAR* PKey : CanonicalSaveGeneralPowerKeys)
            {
                const int32 Lv = TechSys->GetGeneralPowerLevel(i, FName(PKey));
                if (Lv > 0)
                {
                    PowerLvObj->SetNumberField(PKey, Lv);
                }
            }
            TO->SetObjectField(TEXT("generalPowerLevels"), PowerLvObj);

            TArray<TSharedPtr<FJsonValue>> PerksArr;
            for (const FWW3CommanderPerkDef& PDef : TechSys->GetPerkCatalog())
            {
                if (TechSys->HasPerk(i, PDef.PerkId))
                {
                    PerksArr.Add(MakeShared<FJsonValueNumber>(static_cast<int32>(PDef.PerkId)));
                }
            }
            TO->SetArrayField(TEXT("unlockedPerks"), PerksArr);
        }

        TArr.Add(MakeShared<FJsonValueObject>(TO));
    }
    Root->SetArrayField(TEXT("teams"), TArr);

    // Alive entities (buildings + units, with full tactical state, orders, queues & waypoints)
    TArray<TSharedPtr<FJsonValue>> EArr;
    EArr.Reserve(Entities.Num());
    for (AWW3Entity* E : Entities)
    {
        if (!IsValid(E) || !E->IsAlive()) continue;
        TSharedRef<FJsonObject> EO = MakeShared<FJsonObject>();
        const FVector Loc = E->GetActorLocation();

        EO->SetNumberField(TEXT("team"), E->Team);
        EO->SetStringField(TEXT("key"), E->Def.Key.ToString());
        EO->SetBoolField(TEXT("bld"), E->IsBuilding());
        EO->SetNumberField(TEXT("x"), Loc.X);
        EO->SetNumberField(TEXT("y"), Loc.Y);
        EO->SetNumberField(TEXT("z"), Loc.Z);
        EO->SetNumberField(TEXT("yaw"), E->GetActorRotation().Yaw);
        EO->SetNumberField(TEXT("turretYaw"), E->TurretYawDeg);
        EO->SetNumberField(TEXT("hp"), E->Health);
        EO->SetNumberField(TEXT("maxHp"), E->MaxHealth);
        EO->SetNumberField(TEXT("ammo"), E->Ammo);
        EO->SetNumberField(TEXT("maxAmmo"), E->MaxAmmo);
        EO->SetNumberField(TEXT("morale"), E->Morale);
        EO->SetNumberField(TEXT("suppression"), E->Suppression);
        EO->SetNumberField(TEXT("vet"), E->VetRank);
        EO->SetNumberField(TEXT("unitXp"), E->UnitXP);
        EO->SetNumberField(TEXT("killCount"), E->KillCount);
        EO->SetBoolField(TEXT("bConstructed"), E->bConstructed);
        EO->SetNumberField(TEXT("buildProgress"), E->BuildProgress);
        EO->SetNumberField(TEXT("kit"), static_cast<int32>(E->VehicleKit));
        EO->SetNumberField(TEXT("infKit"), static_cast<int32>(E->InfantryKit));
        EO->SetNumberField(TEXT("roof"), static_cast<int32>(E->RoofTurret));
        EO->SetNumberField(TEXT("stance"), static_cast<int32>(E->Stance));
        EO->SetBoolField(TEXT("bInDugout"), E->bInDugout);
        EO->SetBoolField(TEXT("bInGarrison"), E->bInGarrison);
        EO->SetBoolField(TEXT("bAbandoned"), E->bAbandoned);
        EO->SetNumberField(TEXT("vehicleCritsMask"), static_cast<int32>(E->VehicleCritsMask));
        EO->SetNumberField(TEXT("smokeCharges"), E->SmokeCharges);
        EO->SetNumberField(TEXT("smokeCooldown"), E->SmokeCooldown);

        if (E->CarriedUnitKeys.Num() > 0)
        {
            EO->SetArrayField(TEXT("carriedUnitKeys"), NameArrayToJson(E->CarriedUnitKeys));
        }

        EO->SetBoolField(TEXT("bHasRally"), E->bHasRally);
        if (E->bHasRally)
        {
            EO->SetNumberField(TEXT("rallyX"), E->RallyPoint.X);
            EO->SetNumberField(TEXT("rallyY"), E->RallyPoint.Y);
            EO->SetNumberField(TEXT("rallyZ"), E->RallyPoint.Z);
        }

        if (E->Queue.Num() > 0)
        {
            TArray<TSharedPtr<FJsonValue>> QArr;
            QArr.Reserve(E->Queue.Num());
            for (const FWW3ProductionItem& Item : E->Queue)
            {
                TSharedRef<FJsonObject> QO = MakeShared<FJsonObject>();
                QO->SetStringField(TEXT("unitKey"), Item.UnitKey.ToString());
                QO->SetNumberField(TEXT("remainingSec"), Item.Remaining);
                QO->SetNumberField(TEXT("totalSec"), Item.Total);
                QArr.Add(MakeShared<FJsonValueObject>(QO));
            }
            EO->SetArrayField(TEXT("queue"), QArr);
        }

        const bool bHasMoveOrder = E->HasMoveOrder();
        EO->SetBoolField(TEXT("bHasMove"), bHasMoveOrder);
        EO->SetBoolField(TEXT("bAttackMove"), E->IsAttackMoveOrder());
        if (bHasMoveOrder)
        {
            const FVector MT = E->GetMoveTarget();
            EO->SetNumberField(TEXT("moveX"), MT.X);
            EO->SetNumberField(TEXT("moveY"), MT.Y);
            EO->SetNumberField(TEXT("moveZ"), MT.Z);
        }

        EO->SetBoolField(TEXT("bGuardOrder"), E->bGuardOrder);
        if (E->bGuardOrder)
        {
            EO->SetNumberField(TEXT("guardX"), E->GuardAnchor.X);
            EO->SetNumberField(TEXT("guardY"), E->GuardAnchor.Y);
            EO->SetNumberField(TEXT("guardZ"), E->GuardAnchor.Z);
        }

        EO->SetBoolField(TEXT("bForceFireGround"), E->bForceFireGround);
        if (E->bForceFireGround)
        {
            EO->SetNumberField(TEXT("forceFireX"), E->ForceFireLocation.X);
            EO->SetNumberField(TEXT("forceFireY"), E->ForceFireLocation.Y);
            EO->SetNumberField(TEXT("forceFireZ"), E->ForceFireLocation.Z);
        }

        const TArray<FWW3UnifiedWaypoint>& WPs = E->GetWaypointQueue();
        if (WPs.Num() > 0)
        {
            TArray<TSharedPtr<FJsonValue>> WPArr;
            WPArr.Reserve(WPs.Num());
            for (const FWW3UnifiedWaypoint& WP : WPs)
            {
                TSharedRef<FJsonObject> WPO = MakeShared<FJsonObject>();
                WPO->SetNumberField(TEXT("orderType"), static_cast<int32>(WP.OrderType));
                WPO->SetNumberField(TEXT("x"), WP.WorldPos.X);
                WPO->SetNumberField(TEXT("y"), WP.WorldPos.Y);
                WPO->SetNumberField(TEXT("z"), WP.WorldPos.Z);
                WPO->SetNumberField(TEXT("targetDetId"), static_cast<double>(WP.TargetDeterministicId));
                WPArr.Add(MakeShared<FJsonValueObject>(WPO));
            }
            EO->SetArrayField(TEXT("waypoints"), WPArr);
        }

        EArr.Add(MakeShared<FJsonValueObject>(EO));
    }
    Root->SetArrayField(TEXT("entities"), EArr);

    // Territorial towns
    if (TownSys)
    {
        TArray<TSharedPtr<FJsonValue>> TownsArr;
        const TArray<FWW3TownRecord>& Towns = TownSys->GetTowns();
        TownsArr.Reserve(Towns.Num());
        for (const FWW3TownRecord& TR : Towns)
        {
            TSharedRef<FJsonObject> TownO = MakeShared<FJsonObject>();
            TownO->SetNumberField(TEXT("townId"), TR.TownId);
            TownO->SetStringField(TEXT("displayName"), TR.DisplayName);
            TownO->SetNumberField(TEXT("x"), TR.Location.X);
            TownO->SetNumberField(TEXT("y"), TR.Location.Y);
            TownO->SetNumberField(TEXT("z"), TR.Location.Z);
            TownO->SetNumberField(TEXT("ownerTeam"), TR.OwnerTeam);
            TownO->SetNumberField(TEXT("capturingTeam"), TR.CapturingTeam);
            TownO->SetNumberField(TEXT("captureProgress"), TR.CaptureProgress);
            TownO->SetNumberField(TEXT("tier"), static_cast<int32>(TR.Tier));
            TownO->SetNumberField(TEXT("fork"), static_cast<int32>(TR.Fork));
            TownO->SetNumberField(TEXT("pendingFork"), static_cast<int32>(TR.PendingFork));
            TownO->SetBoolField(TEXT("bUpgrading"), TR.bUpgrading);
            TownO->SetNumberField(TEXT("upgradeRemainingSec"), TR.UpgradeRemainingSec);
            TownO->SetNumberField(TEXT("health"), TR.Health);
            TownO->SetBoolField(TEXT("bRazed"), TR.bRazed);
            TownO->SetBoolField(TEXT("bCutFromSupply"), TR.bCutFromSupply);
            TownO->SetBoolField(TEXT("bIsOutpost"), TR.bIsOutpost);
            TownsArr.Add(MakeShared<FJsonValueObject>(TownO));
        }
        Root->SetArrayField(TEXT("towns"), TownsArr);
    }

    // Capturable sites & road craters
    if (Terr)
    {
        TArray<TSharedPtr<FJsonValue>> CapsArr;
        const TArray<FWW3CapturableRecord>& Caps = Terr->GetCapturables();
        CapsArr.Reserve(Caps.Num());
        for (const FWW3CapturableRecord& CR : Caps)
        {
            TSharedRef<FJsonObject> CO = MakeShared<FJsonObject>();
            CO->SetNumberField(TEXT("siteId"), CR.SiteId);
            CO->SetNumberField(TEXT("kind"), static_cast<int32>(CR.Kind));
            CO->SetNumberField(TEXT("x"), CR.Location.X);
            CO->SetNumberField(TEXT("y"), CR.Location.Y);
            CO->SetNumberField(TEXT("z"), CR.Location.Z);
            CO->SetNumberField(TEXT("ownerTeam"), CR.OwnerTeam);
            CO->SetNumberField(TEXT("capturingTeam"), CR.CapturingTeam);
            CO->SetNumberField(TEXT("captureProgress"), CR.CaptureProgress);
            CO->SetNumberField(TEXT("health"), CR.Health);
            CO->SetBoolField(TEXT("bDestroyed"), CR.bDestroyed);
            CapsArr.Add(MakeShared<FJsonValueObject>(CO));
        }
        Root->SetArrayField(TEXT("capturables"), CapsArr);

        TArray<TSharedPtr<FJsonValue>> CratersArr;
        const TArray<FWW3Crater>& Craters = Terr->GetCraters();
        CratersArr.Reserve(Craters.Num());
        for (const FWW3Crater& Cr : Craters)
        {
            TSharedRef<FJsonObject> CrO = MakeShared<FJsonObject>();
            CrO->SetNumberField(TEXT("x"), Cr.Location.X);
            CrO->SetNumberField(TEXT("y"), Cr.Location.Y);
            CrO->SetNumberField(TEXT("z"), Cr.Location.Z);
            CrO->SetNumberField(TEXT("radiusUU"), Cr.RadiusUU);
            CrO->SetNumberField(TEXT("repairProgress"), Cr.RepairProgress);
            CrO->SetBoolField(TEXT("bCutsSupply"), Cr.bCutsSupply);
            CratersArr.Add(MakeShared<FJsonValueObject>(CrO));
        }
        Root->SetArrayField(TEXT("craters"), CratersArr);
    }

    FString Out;
    if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out)))
    {
        if (OutMsg) *OutMsg = TEXT("Save serialization failed");
        return false;
    }

    const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves"));
    IFileManager::Get().MakeDirectory(*Dir, true);
    const bool bOk = FFileHelper::SaveStringToFile(Out, *FPaths::Combine(Dir, CleanSlot + TEXT(".json")));
    if (bOk)
    {
        // Keep GameInstance summary metadata in sync so Main Menu Continue & Load Game show this save immediately
        if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()))
        {
            FWW3SaveSlotSummary Summary;
            Summary.SlotName = CleanSlot;
            Summary.PlayerFaction = PlayerFaction;
            Summary.EnemyFaction = EnemyFaction;
            Summary.MapIndex = SelectedMapIndex;
            Summary.ModeIndex = static_cast<int32>(MatchMode);
            Summary.Difficulty = AIDifficulty;
            Summary.MissionIndex = ActiveMissionIndex;
            Summary.PlayerFunds = FMath::RoundToInt(PlayerFundsVal);
            Summary.PlayerTechTier = PlayerTechTierVal;
            Summary.TownsOwned = TownsOwnedVal;
            Summary.MatchSeconds = FMath::Max(0, FMath::FloorToInt(MatchTime));
            Summary.TimestampIso = SavedAtIso;
            Summary.bValid = true;
            GI->SaveMatchToSlot(Summary);
        }

        if (!CleanSlot.StartsWith(TEXT("__")))
        {
            SaveQuickMatchSummary();
        }
    }

    if (OutMsg) *OutMsg = bOk ? FString::Printf(TEXT("BATTLE SAVED [%s] (%d entities)"), *CleanSlot, EArr.Num()) : TEXT("Save failed");
    return bOk;
}

bool AWW3GameMode::LoadBattleFromSlot(const FString& SlotName, FString* OutMsg)
{
    const FString CleanSlot = SanitizeBattleSlotName(SlotName);
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves"), CleanSlot + TEXT(".json"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *Path))
    {
        if (OutMsg) *OutMsg = TEXT("No saved battle found (press F5 first)");
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid())
    {
        if (OutMsg) *OutMsg = TEXT("Saved battle file is corrupted");
        return false;
    }

    UWorld* W = GetWorld();
    if (!W)
    {
        if (OutMsg) *OutMsg = TEXT("World unavailable");
        return false;
    }

    // Parse header (v2) with graceful fallback to legacy v1 top-level fields
    int32 ModeI = static_cast<int32>(MatchMode);
    int32 MapI = SelectedMapIndex;
    int32 DiffI = AIDifficulty;
    int32 MissionI = ActiveMissionIndex;
    int32 CondI = SelectedConditionIndex;
    int32 SeasonI = SelectedSeasonIndex;
    int32 WinnerI = -1;
    bool bFoW = bFogOfWarEnabled;
    double MT = 0.0;
    double ToD = TimeOfDayHours;
    FString PF, EF, MapIdStr, WeatherKeyStr;

    Root->TryGetNumberField(TEXT("mode"), ModeI);
    Root->TryGetStringField(TEXT("pfac"), PF);
    Root->TryGetStringField(TEXT("efac"), EF);
    Root->TryGetNumberField(TEXT("map"), MapI);
    Root->TryGetNumberField(TEXT("time"), MT);

    const TSharedPtr<FJsonObject>* HeaderPtr = nullptr;
    if (Root->TryGetObjectField(TEXT("header"), HeaderPtr) && HeaderPtr && HeaderPtr->IsValid())
    {
        const TSharedPtr<FJsonObject>& H = *HeaderPtr;
        H->TryGetNumberField(TEXT("matchMode"), ModeI);
        H->TryGetStringField(TEXT("playerFaction"), PF);
        H->TryGetStringField(TEXT("enemyFaction"), EF);
        H->TryGetStringField(TEXT("mapId"), MapIdStr);
        H->TryGetNumberField(TEXT("mapIndex"), MapI);
        H->TryGetNumberField(TEXT("aiDifficulty"), DiffI);
        H->TryGetNumberField(TEXT("missionIndex"), MissionI);
        H->TryGetNumberField(TEXT("conditionIndex"), CondI);
        H->TryGetNumberField(TEXT("seasonIndex"), SeasonI);
        H->TryGetBoolField(TEXT("bFogOfWar"), bFoW);
        H->TryGetNumberField(TEXT("matchTime"), MT);
        H->TryGetNumberField(TEXT("timeOfDayHours"), ToD);
        H->TryGetStringField(TEXT("weatherKey"), WeatherKeyStr);
        H->TryGetNumberField(TEXT("winnerTeam"), WinnerI);
    }

    MatchMode = static_cast<EWW3MatchMode>(FMath::Clamp(ModeI, 0, 3));
    if (!PF.IsEmpty() && Factions.Contains(FName(*PF))) PlayerFaction = FName(*PF);
    if (!EF.IsEmpty() && Factions.Contains(FName(*EF))) EnemyFaction = FName(*EF);

    bool bMatchedMapById = false;
    if (!MapIdStr.IsEmpty())
    {
        const FName TargetMapId(*MapIdStr);
        for (int32 mi = 0; mi < Maps.Num(); ++mi)
        {
            if (Maps[mi].Id == TargetMapId)
            {
                SelectedMapIndex = mi;
                bMatchedMapById = true;
                break;
            }
        }
    }
    if (!bMatchedMapById && Maps.IsValidIndex(MapI))
    {
        SelectedMapIndex = MapI;
    }

    AIDifficulty = FMath::Clamp(DiffI, 0, 3);
    ActiveMissionIndex = FMath::Clamp(MissionI, 0, NumScriptedMissions - 1);
    SelectedConditionIndex = FMath::Clamp(CondI, 0, 7);
    SelectedSeasonIndex = FMath::Clamp(SeasonI, 0, 3);
    bFogOfWarEnabled = bFoW;
    TimeOfDayHours = FMath::Fmod(FMath::Max(0.f, static_cast<float>(ToD)), 24.f);
    if (!WeatherKeyStr.IsEmpty())
    {
        if (const FWW3WeatherDef* FoundW = WeatherKinds.Find(FName(*WeatherKeyStr)))
        {
            CurrentWeather = *FoundW;
        }
    }

    ClearMatchActors();
    WinnerTeam = WinnerI;
    MatchTime = FMath::Max(0.f, static_cast<float>(MT));

    // Reset subsystems cleanly before restoring state
    UWW3LockstepSubsystem* Lockstep = W->GetSubsystem<UWW3LockstepSubsystem>();
    UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>();
    UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>();
    UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
    UWW3PhysicsSubsystem* PhysSys = W->GetSubsystem<UWW3PhysicsSubsystem>();

    if (Combat) Combat->ResetCombat();
    if (Terr) Terr->ResetTerritory();

    // Restore lockstep state (using public getters/setters only)
    if (Lockstep)
    {
        const TSharedPtr<FJsonObject>* LockPtr = nullptr;
        if (Root->TryGetObjectField(TEXT("lockstep"), LockPtr) && LockPtr && LockPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>& LO = *LockPtr;
            double TickD = 0.0;
            FString RngStr, ChecksumStr;
            LO->TryGetNumberField(TEXT("currentTick"), TickD);
            LO->TryGetStringField(TEXT("rngState"), RngStr);
            LO->TryGetStringField(TEXT("lastChecksum"), ChecksumStr);

            const uint64 SavedRng = !RngStr.IsEmpty() ? FCString::Strtoui64(*RngStr, nullptr, 10) : 20261225ULL;
            const uint64 SavedChecksum = !ChecksumStr.IsEmpty() ? FCString::Strtoui64(*ChecksumStr, nullptr, 10) : UWW3LockstepSubsystem::FnvOffsetBasis;
            Lockstep->ResetSession(static_cast<int64>(SavedRng));

            const uint32 ClampedTicks = FMath::Min<uint32>(static_cast<uint32>(FMath::Max(0.0, TickD)), 200000u);
            for (uint32 t = 0; t < ClampedTicks; ++t)
            {
                Lockstep->AdvanceTickCounter();
            }
            Lockstep->SetLastChecksum(SavedChecksum);
        }
    }

    // Initialize Teams[] and TechSys
    const TArray<TSharedPtr<FJsonValue>>* TArr = nullptr;
    Root->TryGetArrayField(TEXT("teams"), TArr);
    const int32 NumTeams = FMath::Clamp(TArr ? FMath::Max(2, TArr->Num()) : 2, 2, 8);

    Teams.SetNum(NumTeams);
    for (int32 i = 0; i < NumTeams; ++i)
    {
        Teams[i] = FWW3TeamState();
        Teams[i].TeamId = i;
        Teams[i].Faction = (i == 0) ? PlayerFaction : EnemyFaction;
        Teams[i].bAI = (i != 0);
    }

    if (TechSys)
    {
        TechSys->ResetAllTeams(NumTeams);
        for (int32 i = 0; i < NumTeams; ++i)
        {
            if (const FWW3FactionDef* Fac = GetTeamFaction(i))
            {
                TechSys->ConfigureTeamBloc(i, static_cast<uint8>(Fac->Bloc));
            }
        }
    }

    if (TArr)
    {
        for (int32 i = 0; i < FMath::Min(TArr->Num(), Teams.Num()); ++i)
        {
            if (!(*TArr)[i].IsValid()) continue;
            const TSharedPtr<FJsonObject> TO = (*TArr)[i]->AsObject();
            if (!TO.IsValid()) continue;

            FWW3TeamState& T = Teams[i];
            FString FacStr;
            if (TO->TryGetStringField(TEXT("faction"), FacStr) && !FacStr.IsEmpty() && Factions.Contains(FName(*FacStr)))
            {
                T.Faction = FName(*FacStr);
            }
            TO->TryGetBoolField(TEXT("bAI"), T.bAI);
            TO->TryGetBoolField(TEXT("bDefeated"), T.bDefeated);

            double NumD = 0.0;
            int32 NumI = 0;
            bool BoolV = false;

            if (TO->TryGetNumberField(TEXT("funds"), NumD))               T.Funds = static_cast<float>(NumD);
            if (TO->TryGetNumberField(TEXT("bp"), NumD))                  T.BattlePoints = static_cast<float>(NumD);
            if (TO->TryGetNumberField(TEXT("powerMade"), NumI))           T.PowerMade = NumI;
            if (TO->TryGetNumberField(TEXT("powerUsed"), NumI))           T.PowerUsed = NumI;
            if (TO->TryGetNumberField(TEXT("morale"), NumD))              T.Morale = FMath::Clamp(static_cast<float>(NumD), 0.f, 100.f);
            if (TO->TryGetNumberField(TEXT("superCharge"), NumD))         T.SuperCharge = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("kills"), NumI))               T.Kills = FMath::Max(0, NumI);
            if (TO->TryGetNumberField(TEXT("losses"), NumI))              T.Losses = FMath::Max(0, NumI);
            if (TO->TryGetBoolField(TEXT("cmdr_lost"), BoolV))            T.bCommanderLost = BoolV;
            if (TO->TryGetNumberField(TEXT("techTier"), NumI))            T.TechTier = FMath::Clamp(NumI, 1, 3);
            if (TO->TryGetBoolField(TEXT("t1"), BoolV))                   T.bTechHeavyGround = BoolV;
            if (TO->TryGetBoolField(TEXT("t2"), BoolV))                   T.bTechAirFire = BoolV;
            if (TO->TryGetBoolField(TEXT("t3"), BoolV))                   T.bTechTotalWar = BoolV;
            if (T.bTechTotalWar)                                          T.TechTier = FMath::Max(T.TechTier, 3);
            else if (T.bTechHeavyGround || T.bTechAirFire)                T.TechTier = FMath::Max(T.TechTier, 2);

            if (TO->TryGetNumberField(TEXT("bloc_lvl"), NumI))            T.BlocDoctrineLevel = FMath::Clamp(NumI, 0, 3);
            if (TO->TryGetNumberField(TEXT("blocEconBuilt"), NumI))       T.BlocEconBuilt = FMath::Clamp(NumI, 0, 4);
            if (TO->TryGetNumberField(TEXT("xp"), NumI))                  T.GeneralXP = FMath::Max(0, NumI);
            if (TO->TryGetNumberField(TEXT("rank"), NumI))                T.GeneralRank = FMath::Clamp(NumI, 1, 9);
            if (TO->TryGetNumberField(TEXT("generalPoints"), NumI))       T.GeneralPoints = FMath::Max(0, NumI);
            if (TO->TryGetNumberField(TEXT("momentum"), NumD))            T.Momentum = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("momentumSurgeTimer"), NumD))  T.MomentumSurgeTimer = FMath::Max(0.f, static_cast<float>(NumD));

            if (TO->TryGetNumberField(TEXT("aiStyle"), NumI))             T.AIStyle = static_cast<EWW3AIStyle>(FMath::Clamp(NumI, 0, static_cast<int32>(EWW3AIStyle::Random)));
            if (TO->TryGetNumberField(TEXT("aiThink"), NumD))             T.AIThink = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("aiBuildIdx"), NumI))          T.AIBuildIndex = FMath::Max(0, NumI);
            if (TO->TryGetNumberField(TEXT("aiWaveSize"), NumD))          T.AIWaveSize = FMath::Max(1.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("aiFirstWaveAt"), NumD))       T.AIFirstWaveAt = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("aiWavesSent"), NumI))         T.AIWavesSent = FMath::Max(0, NumI);

            // Cooldowns & timers
            if (TO->TryGetNumberField(TEXT("cdLeaderAbility"), NumD))           T.LeaderAbilityCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdGeneralPower"), NumD))            T.GeneralPowerCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdAirborne"), NumD))                T.AirborneCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdRepairPower"), NumD))             T.RepairPowerCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdBunkerBuster"), NumD))            T.BunkerBusterCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdNationPower"), NumD))             T.NationPowerCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdBlocSignature"), NumD))           T.BlocSignatureCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdSurgeOrder"), NumD))              T.SurgeOrderCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdEmergencyFund"), NumD))           T.EmergencyFundCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdDenyPosition"), NumD))            T.DenyPositionCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("cdPlan"), NumD))                    T.PlanCooldown = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("surgeProdTimer"), NumD))            T.SurgeProdTimer = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("surgeRetoolTimer"), NumD))          T.SurgeRetoolTimer = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("emergencyFundPenaltyTimer"), NumD)) T.EmergencyFundPenaltyTimer = FMath::Max(0.f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("upgradeDamageMult"), NumD))         T.UpgradeDamageMult = FMath::Max(0.1f, static_cast<float>(NumD));
            if (TO->TryGetNumberField(TEXT("upgradeHPMult"), NumD))             T.UpgradeHPMult = FMath::Max(0.1f, static_cast<float>(NumD));

            if (TO->TryGetNumberField(TEXT("activePosture"), NumI))
            {
                T.ActivePosture = static_cast<EWW3StrategicPosture>(FMath::Clamp(NumI, 0, static_cast<int32>(EWW3StrategicPosture::DeepStrike)));
            }
            if (TO->TryGetNumberField(TEXT("permanentPlan"), NumI))
            {
                T.PermanentPlan = static_cast<EWW3BattlePlan>(FMath::Clamp(NumI, 0, static_cast<int32>(EWW3BattlePlan::TotalMobilization)));
            }

            JsonArrayToNameArray(TO, TEXT("researchedUpgrades"), T.ResearchedUpgrades);
            JsonArrayToNameArray(TO, TEXT("tunnelStoredUnitKeys"), T.TunnelStoredUnitKeys);
            JsonArrayToNameArray(TO, TEXT("permanentOnePerMatchLost"), T.PermanentOnePerMatchLost);

            T.AutoBuildTargets.Reset();
            const TSharedPtr<FJsonObject>* AutoPtr = nullptr;
            if (TO->TryGetObjectField(TEXT("autoBuildTargets"), AutoPtr) && AutoPtr && AutoPtr->IsValid())
            {
                for (const auto& Pair : (*AutoPtr)->Values)
                {
                    if (!Pair.Value.IsValid()) continue;
                    const FString KeyStr(Pair.Key);
                    const int32 TargetCount = FMath::Max(0, static_cast<int32>(Pair.Value->AsNumber()));
                    if (!KeyStr.IsEmpty() && TargetCount > 0)
                    {
                        T.AutoBuildTargets.Add(FName(*KeyStr), TargetCount);
                    }
                }
            }

            // Replay into UWW3TechAndPerkSubsystem via public APIs (never touching team funds)
            if (TechSys)
            {
                const FWW3FactionDef* Fac = GetTeamFaction(i);
                int32 SavedBlocIdx = Fac ? static_cast<int32>(Fac->Bloc) : 0;
                TO->TryGetNumberField(TEXT("blocIndex"), SavedBlocIdx);
                TechSys->ConfigureTeamBloc(i, static_cast<uint8>(FMath::Clamp(SavedBlocIdx, 0, 4)));

                if (T.GeneralXP > 0)
                {
                    TechSys->AwardGeneralXP(i, T.GeneralXP);
                }

                float ScratchFunds = 1000000.f;
                FString ScratchReason;
                if (T.bTechHeavyGround)
                {
                    TechSys->TryUnlockTechFork(i, false, ScratchFunds, ScratchReason);
                }
                if (T.bTechAirFire)
                {
                    TechSys->TryUnlockTechFork(i, true, ScratchFunds, ScratchReason);
                }
                if (T.TechTier >= 3 || T.bTechTotalWar)
                {
                    if (!TechSys->HasTechHeavyGround(i) && !TechSys->HasTechAirFire(i))
                    {
                        TechSys->TryUnlockTechFork(i, false, ScratchFunds, ScratchReason);
                    }
                    TechSys->TryUnlockTechTier(i, 3, true, 1, ScratchFunds, ScratchReason);
                }

                TArray<FName> BlocUpgrades;
                JsonArrayToNameArray(TO, TEXT("researchedBlocUpgrades"), BlocUpgrades);
                for (const FName& UpgId : BlocUpgrades)
                {
                    ScratchFunds = 1000000.f;
                    TechSys->TryUnlockBlocUpgrade(i, UpgId, ScratchFunds, ScratchReason);
                }

                for (const FName& UpgKey : T.ResearchedUpgrades)
                {
                    FString Desc;
                    if (Fac)
                    {
                        for (const FWW3UpgradeDef& UDef : Fac->Upgrades)
                        {
                            if (UDef.Key == UpgKey)
                            {
                                Desc = UDef.Description;
                                break;
                            }
                        }
                    }
                    TechSys->RecordResearchedUpgrade(i, UpgKey, Desc);
                }

                const TSharedPtr<FJsonObject>* PowerLvPtr = nullptr;
                if (TO->TryGetObjectField(TEXT("generalPowerLevels"), PowerLvPtr) && PowerLvPtr && PowerLvPtr->IsValid())
                {
                    for (const auto& Pair : (*PowerLvPtr)->Values)
                    {
                        if (!Pair.Value.IsValid()) continue;
                        const FString KeyStr(Pair.Key);
                        const int32 TargetLv = FMath::Clamp(static_cast<int32>(Pair.Value->AsNumber()), 0, 3);
                        const FName PowerKey(*KeyStr);
                        for (int32 step = 0; step < TargetLv; ++step)
                        {
                            if (TechSys->GetGeneralPowerLevel(i, PowerKey) >= TargetLv) break;
                            if (!TechSys->TryUpgradeGeneralPower(i, PowerKey, ScratchReason)) break;
                        }
                    }
                }

                const TArray<TSharedPtr<FJsonValue>>* PerksArr = nullptr;
                if (TO->TryGetArrayField(TEXT("unlockedPerks"), PerksArr) && PerksArr)
                {
                    for (const TSharedPtr<FJsonValue>& PV : *PerksArr)
                    {
                        if (!PV.IsValid()) continue;
                        const int32 PerkInt = static_cast<int32>(PV->AsNumber());
                        if (PerkInt > 0 && PerkInt <= static_cast<int32>(EWW3CommanderPerkId::ArtilleryOverwatch))
                        {
                            TechSys->TryUnlockPerk(i, static_cast<EWW3CommanderPerkId>(PerkInt), ScratchReason);
                        }
                    }
                }

                // Restore War Momentum & Surge timer
                if (T.MomentumSurgeTimer > 0.f)
                {
                    TechSys->AddMomentum(i, 1000.f);
                    const float RemAfterTrigger = TechSys->GetMomentumSurgeRemaining(i);
                    const float DeltaTick = RemAfterTrigger - T.MomentumSurgeTimer;
                    if (DeltaTick > 0.01f)
                    {
                        TechSys->TickMomentum(i, DeltaTick);
                    }
                    if (T.Momentum > 0.f && T.Momentum < 99.9f)
                    {
                        TechSys->AddMomentum(i, T.Momentum);
                    }
                }
                else if (T.Momentum > 0.f)
                {
                    TechSys->AddMomentum(i, FMath::Clamp(T.Momentum, 0.f, 99.9f));
                }

                // Trigger modifier recomputation
                TechSys->GetTeamModifiers(i);
            }
        }
    }

    // Rebuild battlefield terrain, roads, capturables, nav grid, and authored/procedural towns
    TArray<AWW3PlayerStartMarker*> StartMarkers;
    DetectAndCacheAuthoredMap(&StartMarkers);

    FVector Base0(-BaseSeparation * 0.5f, 0.f, 0.f);
    FVector Base1(BaseSeparation * 0.5f, 0.f, 0.f);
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
        Base1 = M1 ? M1->GetActorLocation() : -Base0;
    }

    PrewarmCoreAssets();
    const FWW3MapDef* CurMap = GetCurrentMap();
    if (!bIsAuthoredMap)
    {
        LoadOsmMapData(CurMap ? CurMap->Id : NAME_None);
        BuildBattlefieldTerrainAndCover(Base0, Base1);
        BuildDistinctMapFeatures(CurMap, Base0, Base1);
        ApplyMapThemeTint();
    }

    if (PathSys)
    {
        PathSys->ResetNavigation();
        const bool bHasWaterTerrain = !bIsAuthoredMap && ActiveTheaterProfile.bHasSeaChannel && (CurMap ? CurMap->bHasWater : true);
        PathSys->BuildNavigationGridFromWorld(bHasWaterTerrain);
    }
    if (PhysSys)
    {
        PhysSys->SetWeatherWind(CurrentWeather.Key);
    }

    // Restore territorial towns
    const TArray<TSharedPtr<FJsonValue>>* TownsArr = nullptr;
    const bool bHasSavedTowns = Root->TryGetArrayField(TEXT("towns"), TownsArr) && TownsArr && TownsArr->Num() > 0;
    if (bIsAuthoredMap)
    {
        RegisterAuthoredMapActors();
    }

    if (TownSys && bHasSavedTowns)
    {
        // Disconnect callbacks during restore so we don't fire fake capture alerts or duplicate XP
        if (TownOwnershipHandle.IsValid()) { TownSys->OnTownOwnershipChanged.Remove(TownOwnershipHandle); TownOwnershipHandle.Reset(); }
        if (TownUpgradeHandle.IsValid())   { TownSys->OnTownTierUpgraded.Remove(TownUpgradeHandle); TownUpgradeHandle.Reset(); }

        // Preserve authored sector actor bindings if on an authored map
        TArray<AActor*> PreservedTownActors;
        if (bIsAuthoredMap)
        {
            for (const FWW3TownRecord& Existing : TownSys->GetTowns())
            {
                PreservedTownActors.Add(Existing.TownActor.Get());
            }
        }

        TownSys->ResetTowns();
        for (AWW3TownSectorActor* OldAct : TownActors) { if (IsValid(OldAct)) OldAct->Destroy(); }
        TownActors.Reset();

        UStaticMesh* OutpostMesh = nullptr;
        UStaticMesh* TownWingMesh = nullptr;
        UStaticMesh* FortMesh = nullptr;
        if (!bIsAuthoredMap)
        {
            OutpostMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::Outpost), NAME_None);
            if (!OutpostMesh) OutpostMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_barr_me/b_barr_me/StaticMeshes/b_barr_me"), TEXT("Cube"));
            TownWingMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::LogisticsTown), NAME_None);
            if (!TownWingMesh) TownWingMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me"), TEXT("Cube"));
            FortMesh = ResolveMesh(FWW3FactionVisualRegistry::ResolveTownTierMeshPath(EWW3TownTier::RegionalHub), NAME_None);
            if (!FortMesh) FortMesh = ResolveMesh(TEXT("/Game/Assets/BakedModels/b_hq_me/b_hq_me/StaticMeshes/b_hq_me"), TEXT("Cube"));
        }

        struct FPendingTownCapture { int32 TownId; int32 TeamId; FVector Loc; float NeededDt; };
        struct FPendingTownUpgrade { int32 TownId; int32 OwnerTeam; EWW3TownFork PendingFork; float RemainingSec; };
        TArray<FPendingTownCapture> PendingTownCaptures;
        TArray<FPendingTownUpgrade> PendingTownUpgrades;
        TArray<TPair<int32, bool>> PendingCutStates;

        FActorSpawnParameters SP;
        SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        const TArray<TPair<int32, FVector>> NoUnits;

        for (int32 ti = 0; ti < TownsArr->Num(); ++ti)
        {
            if (!(*TownsArr)[ti].IsValid()) continue;
            const TSharedPtr<FJsonObject> TownO = (*TownsArr)[ti]->AsObject();
            if (!TownO.IsValid()) continue;

            FString DispName;
            double X = 0.0, Y = 0.0, Z = 0.0, CapProg = 0.0, HP = 1200.0, UpgRem = 0.0;
            int32 OwnerTm = -1, CapTm = -1, TierI = 1, ForkI = 0, PendForkI = 0;
            bool bUpg = false, bRazed = false, bCut = false, bOutpost = false;

            TownO->TryGetStringField(TEXT("displayName"), DispName);
            TownO->TryGetNumberField(TEXT("x"), X);
            TownO->TryGetNumberField(TEXT("y"), Y);
            TownO->TryGetNumberField(TEXT("z"), Z);
            TownO->TryGetNumberField(TEXT("ownerTeam"), OwnerTm);
            TownO->TryGetNumberField(TEXT("capturingTeam"), CapTm);
            TownO->TryGetNumberField(TEXT("captureProgress"), CapProg);
            TownO->TryGetNumberField(TEXT("tier"), TierI);
            TownO->TryGetNumberField(TEXT("fork"), ForkI);
            TownO->TryGetNumberField(TEXT("pendingFork"), PendForkI);
            TownO->TryGetBoolField(TEXT("bUpgrading"), bUpg);
            TownO->TryGetNumberField(TEXT("upgradeRemainingSec"), UpgRem);
            const bool bHasHP = TownO->TryGetNumberField(TEXT("health"), HP);
            TownO->TryGetBoolField(TEXT("bRazed"), bRazed);
            TownO->TryGetBoolField(TEXT("bCutFromSupply"), bCut);
            TownO->TryGetBoolField(TEXT("bIsOutpost"), bOutpost);

            const FVector TownLoc(X, Y, Z);
            const EWW3TownTier SavedTier = static_cast<EWW3TownTier>(FMath::Clamp(TierI, 1, 3));
            const EWW3TownFork SavedFork = static_cast<EWW3TownFork>(FMath::Clamp(ForkI, 0, 2));
            const EWW3TownFork SavedPendFork = static_cast<EWW3TownFork>(FMath::Clamp(PendForkI, 0, 2));

            AActor* BoundActor = nullptr;
            AWW3TownSectorActor* SpawnedTownAct = nullptr;
            if (bIsAuthoredMap && PreservedTownActors.IsValidIndex(ti))
            {
                BoundActor = PreservedTownActors[ti];
            }
            else if (!bIsAuthoredMap)
            {
                SpawnedTownAct = W->SpawnActor<AWW3TownSectorActor>(AWW3TownSectorActor::StaticClass(), TownLoc, FRotator::ZeroRotator, SP);
                BoundActor = SpawnedTownAct;
            }

            // Register at Outpost first when upgrading to exact Fork via TryStartTownUpgrade, or directly if neutral/outpost
            const EWW3TownTier RegTier = (!bOutpost && !bRazed && OwnerTm >= 0) ? EWW3TownTier::Outpost : SavedTier;
            const int32 TownId = TownSys->RegisterTown(DispName, TownLoc, bRazed ? -1 : OwnerTm, RegTier, BoundActor, bOutpost);

            if (SpawnedTownAct)
            {
                SpawnedTownAct->InitTown(TownId, DispName, OutpostMesh, TownWingMesh, FortMesh, PlaneMesh, BaseMaterial, GetTacticalRingMaterial());
                TownActors.Add(SpawnedTownAct);
            }

            if (bRazed)
            {
                TownSys->DamageTown(TownId, 99999.f, 0);
            }
            else if (!bOutpost && OwnerTm >= 0)
            {
                float ScratchFunds = 100000.f;
                FString ScratchReason;
                if (static_cast<uint8>(SavedTier) >= static_cast<uint8>(EWW3TownTier::LogisticsTown))
                {
                    if (TownSys->TryStartTownUpgrade(OwnerTm, TownId, ScratchFunds, ScratchReason, SavedFork))
                    {
                        TownSys->TickTowns(100.f, NoUnits);
                    }
                }
                if (static_cast<uint8>(SavedTier) >= static_cast<uint8>(EWW3TownTier::RegionalHub))
                {
                    if (TownSys->TryStartTownUpgrade(OwnerTm, TownId, ScratchFunds, ScratchReason, SavedFork))
                    {
                        TownSys->TickTowns(100.f, NoUnits);
                    }
                }
                if (bUpg && UpgRem > 0.f)
                {
                    PendingTownUpgrades.Add({ TownId, OwnerTm, SavedPendFork, static_cast<float>(UpgRem) });
                }
            }

            if (!bRazed && bHasHP && HP > 0.0)
            {
                if (const FWW3TownRecord* Rec = TownSys->GetTown(TownId))
                {
                    if (HP < static_cast<double>(Rec->MaxHealth) - 0.5)
                    {
                        TownSys->DamageTown(TownId, Rec->MaxHealth - static_cast<float>(HP), 0);
                    }
                }
            }

            if (!bRazed && CapProg > 0.001 && CapTm >= 0 && CapTm != OwnerTm)
            {
                const float ClampedProg = FMath::Clamp(static_cast<float>(CapProg), 0.f, 0.99f);
                PendingTownCaptures.Add({ TownId, CapTm, TownLoc, ClampedProg / UWW3TownEconomySubsystem::CaptureRatePerSec });
            }

            PendingCutStates.Add(TPair<int32, bool>(TownId, bCut));
        }

        // Restore partial capture progress simultaneously in descending-duration slices (zero decay!)
        if (PendingTownCaptures.Num() > 0)
        {
            PendingTownCaptures.Sort([](const FPendingTownCapture& A, const FPendingTownCapture& B)
            {
                return A.NeededDt > B.NeededDt;
            });
            for (int32 ci = 0; ci < PendingTownCaptures.Num(); ++ci)
            {
                const float NextDt = (ci + 1 < PendingTownCaptures.Num()) ? PendingTownCaptures[ci + 1].NeededDt : 0.f;
                const float SliceDt = PendingTownCaptures[ci].NeededDt - NextDt;
                if (SliceDt <= 0.f) continue;
                TArray<TPair<int32, FVector>> CapUnits;
                CapUnits.Reserve(ci + 1);
                for (int32 j = 0; j <= ci; ++j)
                {
                    CapUnits.Add(TPair<int32, FVector>(PendingTownCaptures[j].TeamId, PendingTownCaptures[j].Loc));
                }
                TownSys->TickTowns(SliceDt, CapUnits);
            }
        }

        // Start any in-progress town tier upgrades
        for (const FPendingTownUpgrade& PU : PendingTownUpgrades)
        {
            float ScratchFunds = 100000.f;
            FString ScratchReason;
            TownSys->TryStartTownUpgrade(PU.OwnerTeam, PU.TownId, ScratchFunds, ScratchReason, PU.PendingFork);
        }

        for (const TPair<int32, bool>& CutPair : PendingCutStates)
        {
            TownSys->SetTownCutFromSupply(CutPair.Key, CutPair.Value);
        }

        // Sync visuals on every town sector actor & rebind delegates
        for (const FWW3TownRecord& TR : TownSys->GetTowns())
        {
            if (AWW3TownSectorActor* Act = Cast<AWW3TownSectorActor>(TR.TownActor.Get()))
            {
                const FWW3FactionDef* OwnFac = (TR.OwnerTeam >= 0) ? GetTeamFaction(TR.OwnerTeam) : nullptr;
                Act->SyncTownVisuals(TR.OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f),
                    TR.Tier, TR.CaptureProgress, TR.bUpgrading, TR.bRazed);
            }
        }

        TownOwnershipHandle = TownSys->OnTownOwnershipChanged.AddUObject(this, &AWW3GameMode::HandleTownOwnershipChanged);
        TownUpgradeHandle   = TownSys->OnTownTierUpgraded.AddUObject(this, &AWW3GameMode::HandleTownTierUpgraded);
    }
    else if (!bIsAuthoredMap)
    {
        // Legacy v1 save without towns array
        SpawnSymmetricTowns(Base0, Base1);
    }

    // Restore capturables & craters into UWW3TerritorySubsystem
    if (Terr)
    {
        const TArray<TSharedPtr<FJsonValue>>* CapsArr = nullptr;
        if (Root->TryGetArrayField(TEXT("capturables"), CapsArr) && CapsArr)
        {
            struct FPendingCapCapture { int32 TeamId; FVector Loc; float NeededDt; };
            TArray<FPendingCapCapture> PendingCapCaptures;
            const TArray<FWW3CapturableRecord>& ExistingCaps = Terr->GetCapturables();

            for (const TSharedPtr<FJsonValue>& CV : *CapsArr)
            {
                if (!CV.IsValid()) continue;
                const TSharedPtr<FJsonObject> CO = CV->AsObject();
                if (!CO.IsValid()) continue;

                int32 SiteId = -1, OwnerTm = -1, CapTm = -1;
                double CapProg = 0.0, HP = 1200.0;
                bool bDest = false;
                CO->TryGetNumberField(TEXT("siteId"), SiteId);
                CO->TryGetNumberField(TEXT("ownerTeam"), OwnerTm);
                CO->TryGetNumberField(TEXT("capturingTeam"), CapTm);
                CO->TryGetNumberField(TEXT("captureProgress"), CapProg);
                const bool bHasHP = CO->TryGetNumberField(TEXT("health"), HP);
                CO->TryGetBoolField(TEXT("bDestroyed"), bDest);

                if (!ExistingCaps.IsValidIndex(SiteId)) continue;

                if (bDest)
                {
                    Terr->SetCapturableDestroyed(SiteId, true);
                }
                else
                {
                    if (OwnerTm >= 0)
                    {
                        TArray<TPair<int32, FVector>> SingleCap;
                        SingleCap.Add(TPair<int32, FVector>(OwnerTm, ExistingCaps[SiteId].Location));
                        Terr->TickCapturables(8.0f, SingleCap);
                    }
                    if (CapProg > 0.001 && CapTm >= 0 && CapTm != OwnerTm)
                    {
                        const float ClampedProg = FMath::Clamp(static_cast<float>(CapProg), 0.f, 0.99f);
                        PendingCapCaptures.Add({ CapTm, ExistingCaps[SiteId].Location, ClampedProg / 0.14f });
                    }
                    if (bHasHP && HP > 0.0 && HP < static_cast<double>(ExistingCaps[SiteId].MaxHealth) - 0.5)
                    {
                        Terr->DamageCapturable(SiteId, ExistingCaps[SiteId].MaxHealth - static_cast<float>(HP));
                    }
                }
            }

            if (PendingCapCaptures.Num() > 0)
            {
                PendingCapCaptures.Sort([](const FPendingCapCapture& A, const FPendingCapCapture& B)
                {
                    return A.NeededDt > B.NeededDt;
                });
                for (int32 ci = 0; ci < PendingCapCaptures.Num(); ++ci)
                {
                    const float NextDt = (ci + 1 < PendingCapCaptures.Num()) ? PendingCapCaptures[ci + 1].NeededDt : 0.f;
                    const float SliceDt = PendingCapCaptures[ci].NeededDt - NextDt;
                    if (SliceDt <= 0.f) continue;
                    TArray<TPair<int32, FVector>> CapUnits;
                    CapUnits.Reserve(ci + 1);
                    for (int32 j = 0; j <= ci; ++j)
                    {
                        CapUnits.Add(TPair<int32, FVector>(PendingCapCaptures[j].TeamId, PendingCapCaptures[j].Loc));
                    }
                    Terr->TickCapturables(SliceDt, CapUnits);
                }
            }

            // Sync visual actors & LastCapturableOwners so no false capture alerts fire on first tick
            const TArray<FWW3CapturableRecord>& RestoredCaps = Terr->GetCapturables();
            LastCapturableOwners.SetNum(RestoredCaps.Num());
            for (int32 ri = 0; ri < RestoredCaps.Num(); ++ri)
            {
                const FWW3CapturableRecord& R = RestoredCaps[ri];
                LastCapturableOwners[ri] = R.OwnerTeam;
                if (AWW3CapturableActor* Act = Cast<AWW3CapturableActor>(R.SiteActor.Get()))
                {
                    const FWW3FactionDef* OwnFac = (R.OwnerTeam >= 0) ? GetTeamFaction(R.OwnerTeam) : nullptr;
                    Act->UpdateVisualOwner(R.OwnerTeam, OwnFac ? OwnFac->Color : FLinearColor(0.75f, 0.72f, 0.62f, 1.f), R.CaptureProgress);
                }
            }
        }

        // Restore road craters
        const TArray<TSharedPtr<FJsonValue>>* CratersArr = nullptr;
        if (Root->TryGetArrayField(TEXT("craters"), CratersArr) && CratersArr)
        {
            for (const TSharedPtr<FJsonValue>& CrV : *CratersArr)
            {
                if (!CrV.IsValid()) continue;
                const TSharedPtr<FJsonObject> CrO = CrV->AsObject();
                if (!CrO.IsValid()) continue;
                double X = 0.0, Y = 0.0, Z = 0.0, Rad = 340.0, Rep = 0.0;
                CrO->TryGetNumberField(TEXT("x"), X);
                CrO->TryGetNumberField(TEXT("y"), Y);
                CrO->TryGetNumberField(TEXT("z"), Z);
                CrO->TryGetNumberField(TEXT("radiusUU"), Rad);
                CrO->TryGetNumberField(TEXT("repairProgress"), Rep);
                const FVector CrLoc(X, Y, Z);
                Terr->RegisterCrater(CrLoc, FMath::Max(50.f, static_cast<float>(Rad)));
                if (Rep > 0.0 && Rep < 1.0)
                {
                    Terr->RepairCraterAt(CrLoc, static_cast<float>(Rep));
                }
                SpawnImpactCrater(CrLoc, FMath::Max(50.f, static_cast<float>(Rad)));
            }
        }
    }

    // Restore entities in 2 passes: buildings first (pass 0), mobile units second (pass 1) so garrisons resolve cleanly
    int32 LoadedEnts = 0;
    const TArray<TSharedPtr<FJsonValue>>* EArr = nullptr;
    if (Root->TryGetArrayField(TEXT("entities"), EArr) && EArr)
    {
        for (int32 Pass = 0; Pass < 2; ++Pass)
        {
            const bool bWantBuilding = (Pass == 0);
            for (const TSharedPtr<FJsonValue>& V : *EArr)
            {
                if (!V.IsValid()) continue;
                const TSharedPtr<FJsonObject> EO = V->AsObject();
                if (!EO.IsValid()) continue;

                bool bBld = false;
                EO->TryGetBoolField(TEXT("bld"), bBld);
                if (bBld != bWantBuilding) continue;

                int32 Tm = 0, Vet = 0, Kit = 0, InfKit = 0, Roof = 0, StanceI = 0, KillCnt = 0, CritsMask = 0, SmokeChg = 2;
                double X = 0.0, Y = 0.0, Z = 0.0, Yaw = 0.0, TurretYaw = 0.0;
                double HP = 100.0, MaxHP = 0.0, AmmoV = 0.0, MaxAmmoV = 0.0, MoraleV = 100.0, SuppV = 0.0;
                double UnitXPV = 0.0, BuildProg = 1.0, SmokeCD = 0.0;
                bool bConstructed = true, bInDugout = false, bInGarrison = false, bAbandoned = false;
                bool bHasRally = false, bHasMove = false, bAttackMove = false, bGuardOrder = false, bForceFire = false;
                FString Key;

                EO->TryGetNumberField(TEXT("team"), Tm);
                EO->TryGetStringField(TEXT("key"), Key);
                EO->TryGetNumberField(TEXT("x"), X);
                EO->TryGetNumberField(TEXT("y"), Y);
                const bool bHasZ = EO->TryGetNumberField(TEXT("z"), Z);
                EO->TryGetNumberField(TEXT("yaw"), Yaw);
                EO->TryGetNumberField(TEXT("turretYaw"), TurretYaw);
                EO->TryGetNumberField(TEXT("hp"), HP);
                const bool bHasMaxHP = EO->TryGetNumberField(TEXT("maxHp"), MaxHP);
                const bool bHasAmmo = EO->TryGetNumberField(TEXT("ammo"), AmmoV);
                const bool bHasMaxAmmo = EO->TryGetNumberField(TEXT("maxAmmo"), MaxAmmoV);
                const bool bHasMorale = EO->TryGetNumberField(TEXT("morale"), MoraleV);
                const bool bHasSupp = EO->TryGetNumberField(TEXT("suppression"), SuppV);
                EO->TryGetNumberField(TEXT("vet"), Vet);
                EO->TryGetNumberField(TEXT("unitXp"), UnitXPV);
                EO->TryGetNumberField(TEXT("killCount"), KillCnt);
                EO->TryGetBoolField(TEXT("bConstructed"), bConstructed);
                EO->TryGetNumberField(TEXT("buildProgress"), BuildProg);
                EO->TryGetNumberField(TEXT("kit"), Kit);
                EO->TryGetNumberField(TEXT("infKit"), InfKit);
                EO->TryGetNumberField(TEXT("roof"), Roof);
                EO->TryGetNumberField(TEXT("stance"), StanceI);
                EO->TryGetBoolField(TEXT("bInDugout"), bInDugout);
                EO->TryGetBoolField(TEXT("bInGarrison"), bInGarrison);
                EO->TryGetBoolField(TEXT("bAbandoned"), bAbandoned);
                EO->TryGetNumberField(TEXT("vehicleCritsMask"), CritsMask);
                const bool bHasSmokeChg = EO->TryGetNumberField(TEXT("smokeCharges"), SmokeChg);
                const bool bHasSmokeCD = EO->TryGetNumberField(TEXT("smokeCooldown"), SmokeCD);
                EO->TryGetBoolField(TEXT("bHasRally"), bHasRally);
                EO->TryGetBoolField(TEXT("bHasMove"), bHasMove);
                EO->TryGetBoolField(TEXT("bAttackMove"), bAttackMove);
                EO->TryGetBoolField(TEXT("bGuardOrder"), bGuardOrder);
                EO->TryGetBoolField(TEXT("bForceFireGround"), bForceFire);

                AWW3Entity* E = SpawnEntity(Tm, FName(*Key), bBld, FVector(X, Y, Z), bConstructed, static_cast<float>(Yaw));
                if (!E) continue;

                // Preserve airborne altitude for aircraft
                if (bHasZ && E->Def.Category == EWW3Category::Aircraft && Z > E->GetActorLocation().Z + 5.0)
                {
                    E->SetActorLocation(FVector(X, Y, Z));
                }

                // Apply kits & roof turret FIRST so MaxHealth/Health restoration isn't overwritten by kit HP multipliers
                if (Kit > 0 && Kit <= static_cast<int32>(EWW3VehicleKit::HeavyMineRoller))
                {
                    E->ApplyVehicleKit(static_cast<EWW3VehicleKit>(Kit));
                }
                if (InfKit > 0 && InfKit <= static_cast<int32>(EWW3InfantryKit::AntiTank))
                {
                    E->ApplyInfantryKit(static_cast<EWW3InfantryKit>(InfKit));
                }
                if (Roof > 0 && Roof <= static_cast<int32>(EWW3RoofTurret::Tower))
                {
                    E->ApplyRoofTurret(static_cast<EWW3RoofTurret>(Roof));
                }

                if (bHasMaxHP && MaxHP > 0.0)
                {
                    E->MaxHealth = static_cast<float>(MaxHP);
                }
                E->Health = FMath::Clamp(static_cast<float>(HP), 1.f, E->MaxHealth);

                if (bHasMaxAmmo && MaxAmmoV >= 0.0)
                {
                    E->MaxAmmo = static_cast<float>(MaxAmmoV);
                }
                if (bHasAmmo)
                {
                    E->Ammo = FMath::Clamp(static_cast<float>(AmmoV), 0.f, FMath::Max(E->MaxAmmo, static_cast<float>(AmmoV)));
                }
                if (bHasMorale) E->Morale = FMath::Clamp(static_cast<float>(MoraleV), 0.f, 100.f);
                if (bHasSupp)   E->Suppression = FMath::Clamp(static_cast<float>(SuppV), 0.f, 1.f);

                E->VetRank = FMath::Clamp(Vet, 0, 3);
                E->UnitXP = FMath::Max(0.f, static_cast<float>(UnitXPV));
                E->KillCount = FMath::Max(0, KillCnt);
                E->bConstructed = bConstructed;
                E->BuildProgress = bConstructed ? 1.f : FMath::Clamp(static_cast<float>(BuildProg), 0.f, 1.f);

                E->TurretYawDeg = static_cast<float>(TurretYaw);
                if (E->bHasIndependentTurret && E->TurretPivot)
                {
                    E->TurretPivot->SetRelativeRotation(FRotator(0.f, E->TurretYawDeg, 0.f));
                }

                E->Stance = static_cast<EWW3TacticalStance>(FMath::Clamp(StanceI, 0, static_cast<int32>(EWW3TacticalStance::PullBack)));
                E->bAbandoned = bAbandoned;
                E->VehicleCritsMask = static_cast<uint8>(FMath::Clamp(CritsMask, 0, 255));
                if (bHasSmokeChg) E->SmokeCharges = FMath::Max(0, SmokeChg);
                if (bHasSmokeCD)  E->SmokeCooldown = FMath::Max(0.f, static_cast<float>(SmokeCD));

                JsonArrayToNameArray(EO, TEXT("carriedUnitKeys"), E->CarriedUnitKeys);

                E->bHasRally = bHasRally;
                if (bHasRally)
                {
                    double RX = 0.0, RY = 0.0, RZ = 0.0;
                    EO->TryGetNumberField(TEXT("rallyX"), RX);
                    EO->TryGetNumberField(TEXT("rallyY"), RY);
                    EO->TryGetNumberField(TEXT("rallyZ"), RZ);
                    E->RallyPoint = FVector(RX, RY, RZ);
                }

                // Production queue
                E->Queue.Reset();
                const TArray<TSharedPtr<FJsonValue>>* QArr = nullptr;
                if (EO->TryGetArrayField(TEXT("queue"), QArr) && QArr)
                {
                    for (const TSharedPtr<FJsonValue>& QV : *QArr)
                    {
                        if (!QV.IsValid()) continue;
                        const TSharedPtr<FJsonObject> QO = QV->AsObject();
                        if (!QO.IsValid()) continue;
                        FString UKeyStr;
                        double RemS = 5.0, TotS = 5.0;
                        if (QO->TryGetStringField(TEXT("unitKey"), UKeyStr) && !UKeyStr.IsEmpty())
                        {
                            QO->TryGetNumberField(TEXT("remainingSec"), RemS);
                            QO->TryGetNumberField(TEXT("totalSec"), TotS);
                            FWW3ProductionItem Item;
                            Item.UnitKey = FName(*UKeyStr);
                            Item.Total = FMath::Max(0.1f, static_cast<float>(TotS));
                            Item.Remaining = FMath::Clamp(static_cast<float>(RemS), 0.f, Item.Total);
                            E->Queue.Add(Item);
                        }
                    }
                }

                // Dugout, garrison, or tactical orders + waypoints
                if (bInDugout && !E->IsBuilding())
                {
                    E->OrderDigIn();
                }
                else if (bInGarrison && !E->IsBuilding())
                {
                    AWW3Entity* BestBld = nullptr;
                    float BestD2 = FMath::Square(1400.f);
                    for (AWW3Entity* Cand : Entities)
                    {
                        if (!IsValid(Cand) || !Cand->IsAlive() || !Cand->IsBuilding() || Cand == E) continue;
                        if (Cand->Team != E->Team) continue;
                        const float D2 = FVector::DistSquared2D(E->GetActorLocation(), Cand->GetActorLocation());
                        if (D2 < BestD2)
                        {
                            BestD2 = D2;
                            BestBld = Cand;
                        }
                    }
                    if (BestBld)
                    {
                        E->EnterGarrison(BestBld);
                    }
                }
                else if (!E->IsBuilding())
                {
                    if (bGuardOrder)
                    {
                        double GX = X, GY = Y, GZ = Z;
                        EO->TryGetNumberField(TEXT("guardX"), GX);
                        EO->TryGetNumberField(TEXT("guardY"), GY);
                        EO->TryGetNumberField(TEXT("guardZ"), GZ);
                        E->OrderGuard(FVector(GX, GY, GZ));
                    }
                    else if (bForceFire)
                    {
                        double FX = X, FY = Y, FZ = Z;
                        EO->TryGetNumberField(TEXT("forceFireX"), FX);
                        EO->TryGetNumberField(TEXT("forceFireY"), FY);
                        EO->TryGetNumberField(TEXT("forceFireZ"), FZ);
                        E->OrderForceFireGround(FVector(FX, FY, FZ));
                    }
                    else if (bHasMove)
                    {
                        double MX = X, MY = Y, MZ = Z;
                        EO->TryGetNumberField(TEXT("moveX"), MX);
                        EO->TryGetNumberField(TEXT("moveY"), MY);
                        EO->TryGetNumberField(TEXT("moveZ"), MZ);
                        // Use QueueWaypointOrder on idle unit so movement resumes cleanly without load-time bark spam
                        E->QueueWaypointOrder(
                            bAttackMove ? EWW3MassOrderType::AttackMove : EWW3MassOrderType::Move,
                            FVector(MX, MY, MZ),
                            nullptr);
                    }

                    const TArray<TSharedPtr<FJsonValue>>* WPArr = nullptr;
                    if (EO->TryGetArrayField(TEXT("waypoints"), WPArr) && WPArr)
                    {
                        for (const TSharedPtr<FJsonValue>& WPV : *WPArr)
                        {
                            if (E->WaypointQueue.Num() >= AWW3Entity::MaxQueuedWaypoints) break;
                            if (!WPV.IsValid()) continue;
                            const TSharedPtr<FJsonObject> WPO = WPV->AsObject();
                            if (!WPO.IsValid()) continue;
                            int32 OrdTypeI = 1;
                            double WX = 0.0, WY = 0.0, WZ = 0.0, DetIdD = 0.0;
                            WPO->TryGetNumberField(TEXT("orderType"), OrdTypeI);
                            WPO->TryGetNumberField(TEXT("x"), WX);
                            WPO->TryGetNumberField(TEXT("y"), WY);
                            WPO->TryGetNumberField(TEXT("z"), WZ);
                            WPO->TryGetNumberField(TEXT("targetDetId"), DetIdD);

                            FWW3UnifiedWaypoint WP;
                            WP.OrderType = static_cast<EWW3MassOrderType>(FMath::Clamp(OrdTypeI, 0, static_cast<int32>(EWW3MassOrderType::Scatter)));
                            WP.WorldPos = FVector(WX, WY, WZ);
                            WP.TargetDeterministicId = static_cast<uint32>(FMath::Max(0.0, DetIdD));
                            E->WaypointQueue.Add(WP);
                        }
                    }
                }

                ++LoadedEnts;
            }
        }
    }

    if (!bIsAuthoredMap)
    {
        SpawnCoH3EnvironmentDressing(Base0, Base1);
    }

    // Recompute power, supply network, team tech modifiers, weather/lighting, and initial FoW vision
    RecomputePower();

    if (Terr)
    {
        Terr->ClearDynamicSupplySources();
        for (AWW3Entity* E : Entities)
        {
            if (IsValid(E) && E->IsAlive() && E->IsBuilding() && E->bConstructed)
            {
                if (E->Def.Key == TEXT("hq") || E->Def.Key == TEXT("depot") || E->Def.Key == TEXT("supply"))
                {
                    Terr->RegisterSupplySource(E->Team, E->GetActorLocation(), UWW3TerritorySubsystem::BuildingSupplyRadiusUU);
                }
            }
        }
        if (TownSys)
        {
            Terr->RegisterTownSupplyCircles(TownSys->GetTowns(), 1.f);
        }
        Terr->RecomputeSupplyNetwork(Teams.Num());
    }

    if (TechSys)
    {
        for (int32 i = 0; i < Teams.Num(); ++i)
        {
            TechSys->GetTeamModifiers(i);
            SyncTeamTechAndTownState(i);
        }
    }

    if (FoW)
    {
        FoW->bFogDisabled = (MatchMode == EWW3MatchMode::TestRange) || !bFogOfWarEnabled;
        FoW->ResetFog(FoW->bFogDisabled);
        if (!FoW->bFogDisabled)
        {
            FoW->BeginVisionFrame();
            for (AWW3Entity* E : Entities)
            {
                if (IsValid(E) && E->IsAlive() && E->Team == 0)
                {
                    FoW->StampVision(E->GetActorLocation(), E->SightRadiusUU());
                }
            }
            FoW->FlushVisionToGPU(0.25f);
        }
    }

    ApplyConditionAndWeatherVisuals(true);

    if (OutMsg) *OutMsg = FString::Printf(TEXT("BATTLE LOADED [%s] (%d entities restored)"), *CleanSlot, LoadedEnts);
    return true;
}
