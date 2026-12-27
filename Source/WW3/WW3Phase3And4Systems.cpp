#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3PlayerController.h"
#include "WW3AudioSubsystem.h"
#include "WW3CoverPropActor.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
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
// Multi-Slot Battle Save / Load (F5 / F9)
// ============================================================================

bool AWW3GameMode::SaveBattleToSlot(const FString& SlotName, FString* OutMsg)
{
    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("mode"), (int32)MatchMode);
    Root->SetStringField(TEXT("pfac"), PlayerFaction.ToString());
    Root->SetStringField(TEXT("efac"), EnemyFaction.ToString());
    Root->SetNumberField(TEXT("map"), SelectedMapIndex);
    Root->SetNumberField(TEXT("time"), MatchTime);

    TArray<TSharedPtr<FJsonValue>> TArr;
    for (const FWW3TeamState& T : Teams)
    {
        TSharedRef<FJsonObject> TO = MakeShared<FJsonObject>();
        TO->SetNumberField(TEXT("funds"), T.Funds);
        TO->SetNumberField(TEXT("bp"), T.BattlePoints);
        TO->SetNumberField(TEXT("xp"), T.GeneralXP);
        TO->SetNumberField(TEXT("rank"), T.GeneralRank);
        TO->SetBoolField(TEXT("cmdr_lost"), T.bCommanderLost);
        TO->SetBoolField(TEXT("t1"), T.bTechHeavyGround);
        TO->SetBoolField(TEXT("t2"), T.bTechAirFire);
        TO->SetBoolField(TEXT("t3"), T.bTechTotalWar);
        TO->SetNumberField(TEXT("bloc_lvl"), T.BlocDoctrineLevel);
        TArr.Add(MakeShared<FJsonValueObject>(TO));
    }
    Root->SetArrayField(TEXT("teams"), TArr);

    TArray<TSharedPtr<FJsonValue>> EArr;
    for (AWW3Entity* E : Entities)
    {
        if (!E || !E->IsAlive()) continue;
        TSharedRef<FJsonObject> EO = MakeShared<FJsonObject>();
        EO->SetNumberField(TEXT("team"), E->Team);
        EO->SetStringField(TEXT("key"), E->Def.Key.ToString());
        EO->SetBoolField(TEXT("bld"), E->IsBuilding());
        EO->SetNumberField(TEXT("x"), E->GetActorLocation().X);
        EO->SetNumberField(TEXT("y"), E->GetActorLocation().Y);
        EO->SetNumberField(TEXT("yaw"), E->GetActorRotation().Yaw);
        EO->SetNumberField(TEXT("hp"), E->Health);
        EO->SetNumberField(TEXT("vet"), E->VetRank);
        EO->SetNumberField(TEXT("kit"), (int32)E->VehicleKit);
        EO->SetNumberField(TEXT("roof"), (int32)E->RoofTurret);
        EArr.Add(MakeShared<FJsonValueObject>(EO));
    }
    Root->SetArrayField(TEXT("entities"), EArr);

    FString Out;
    FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Out));
    const FString Dir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves"));
    IFileManager::Get().MakeDirectory(*Dir, true);
    const bool bOk = FFileHelper::SaveStringToFile(Out, *FPaths::Combine(Dir, SlotName + TEXT(".json")));
    if (bOk)
    {
        SaveQuickMatchSummary();
    }
    if (OutMsg) *OutMsg = bOk ? FString::Printf(TEXT("BATTLE SAVED [%s] (%d entities)"), *SlotName, EArr.Num()) : TEXT("Save failed");
    return bOk;
}

bool AWW3GameMode::LoadBattleFromSlot(const FString& SlotName, FString* OutMsg)
{
    const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Saves"), SlotName + TEXT(".json"));
    FString Text;
    if (!FFileHelper::LoadFileToString(Text, *Path)) { if (OutMsg) *OutMsg = TEXT("No saved battle found (press F5 first)"); return false; }
    TSharedPtr<FJsonObject> Root;
    if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root.IsValid()) return false;

    FString PF, EF;
    int32 ModeI = 0, MapI = 0; double MT = 0.0;
    Root->TryGetNumberField(TEXT("mode"), ModeI);
    Root->TryGetStringField(TEXT("pfac"), PF);
    Root->TryGetStringField(TEXT("efac"), EF);
    Root->TryGetNumberField(TEXT("map"), MapI);
    Root->TryGetNumberField(TEXT("time"), MT);

    MatchMode = static_cast<EWW3MatchMode>(FMath::Clamp(ModeI, 0, 3));
    if (Factions.Contains(FName(*PF))) PlayerFaction = FName(*PF);
    if (Factions.Contains(FName(*EF))) EnemyFaction = FName(*EF);
    if (Maps.IsValidIndex(MapI)) SelectedMapIndex = MapI;

    ClearMatchActors();
    WinnerTeam = -1;
    MatchTime = (float)MT;
    Teams.SetNum(2);
    Teams[0] = FWW3TeamState(); Teams[0].TeamId = 0; Teams[0].Faction = PlayerFaction; Teams[0].bAI = false;
    Teams[1] = FWW3TeamState(); Teams[1].TeamId = 1; Teams[1].Faction = EnemyFaction; Teams[1].bAI = true;

    const TArray<TSharedPtr<FJsonValue>>* TArr = nullptr;
    if (Root->TryGetArrayField(TEXT("teams"), TArr) && TArr)
    {
        for (int32 i = 0; i < FMath::Min(TArr->Num(), Teams.Num()); ++i)
        {
            const TSharedPtr<FJsonObject> TO = (*TArr)[i]->AsObject();
            double Fnd = 3200.0, BP = 40.0; int32 XP = 0, Rk = 1, BL = 0;
            TO->TryGetNumberField(TEXT("funds"), Fnd); Teams[i].Funds = (float)Fnd;
            TO->TryGetNumberField(TEXT("bp"), BP); Teams[i].BattlePoints = (float)BP;
            TO->TryGetNumberField(TEXT("xp"), XP); Teams[i].GeneralXP = XP;
            TO->TryGetNumberField(TEXT("rank"), Rk); Teams[i].GeneralRank = Rk;
            TO->TryGetBoolField(TEXT("cmdr_lost"), Teams[i].bCommanderLost);
            TO->TryGetBoolField(TEXT("t1"), Teams[i].bTechHeavyGround);
            TO->TryGetBoolField(TEXT("t2"), Teams[i].bTechAirFire);
            TO->TryGetBoolField(TEXT("t3"), Teams[i].bTechTotalWar);
            TO->TryGetNumberField(TEXT("bloc_lvl"), BL); Teams[i].BlocDoctrineLevel = BL;
        }
    }

    const FVector Base0(-BaseSeparation * 0.5f, 0.f, 0.f);
    const FVector Base1(BaseSeparation * 0.5f, 0.f, 0.f);
    BuildBattlefieldTerrainAndCover(Base0, Base1);
    ApplyMapThemeTint();

    int32 LoadedEnts = 0;
    const TArray<TSharedPtr<FJsonValue>>* EArr = nullptr;
    if (Root->TryGetArrayField(TEXT("entities"), EArr) && EArr)
    {
        for (const TSharedPtr<FJsonValue>& V : *EArr)
        {
            const TSharedPtr<FJsonObject> EO = V->AsObject();
            int32 Tm = 0, Vet = 0, Kit = 0, Roof = 0; bool bBld = false;
            double X = 0, Y = 0, Yaw = 0, HP = 100; FString Key;
            EO->TryGetNumberField(TEXT("team"), Tm);
            EO->TryGetStringField(TEXT("key"), Key);
            EO->TryGetBoolField(TEXT("bld"), bBld);
            EO->TryGetNumberField(TEXT("x"), X); EO->TryGetNumberField(TEXT("y"), Y);
            EO->TryGetNumberField(TEXT("yaw"), Yaw); EO->TryGetNumberField(TEXT("hp"), HP);
            EO->TryGetNumberField(TEXT("vet"), Vet); EO->TryGetNumberField(TEXT("kit"), Kit); EO->TryGetNumberField(TEXT("roof"), Roof);
            if (AWW3Entity* E = SpawnEntity(Tm, FName(*Key), bBld, FVector(X, Y, 0.f), true, (float)Yaw))
            {
                E->Health = FMath::Clamp((float)HP, 1.f, E->MaxHealth);
                E->VetRank = Vet;
                if (Kit > 0) E->ApplyVehicleKit(static_cast<EWW3VehicleKit>(Kit));
                if (Roof > 0) E->ApplyRoofTurret(static_cast<EWW3RoofTurret>(Roof));
                ++LoadedEnts;
            }
        }
    }
    RecomputePower();
    if (OutMsg) *OutMsg = FString::Printf(TEXT("BATTLE LOADED [%s] (%d entities restored)"), *SlotName, LoadedEnts);
    return true;
}
