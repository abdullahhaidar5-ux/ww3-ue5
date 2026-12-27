#include "WW3HUD.h"
#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3PlayerController.h"
#include "WW3Entity.h"
#include "WW3ProjectileActor.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3AudioSubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3TechAndPerkSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3TacticalHUDHelper.h"
#include "WW3TheaterConfig.h"
#include "WW3FeatureGate.h"
#include "WW3MapAuthoring.h"
#include "WW3FX.h"
#include "WW3CommonMenuWidget.h"
#include "WW3TestRangePanelWidget.h"
#include "Blueprint/UserWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GameFramework/GameUserSettings.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/SoftObjectPath.h"

bool WW3IsInGameHelpOpen();
void WW3SetInGameHelpOpen(bool bInOpen);
void WW3ToggleInGameHelp();
int32 WW3GetInGameHelpPage();
void WW3StepInGameHelpPage(int32 Delta);
void WW3SetInGameHelpPage(int32 PageIdx);
void WW3SyncInGameHelpMenuState(bool bInMainMenu);
bool WW3HandleInGameHelpEscape(AWW3GameMode* GM, AWW3PlayerController* PC, UWorld* W);

namespace
{
#if WW3_CHANNEL < 2
    TAutoConsoleVariable<int32> CVarWW3DevUI(
        TEXT("ww3.DevUI"),
        0,
        TEXT("Show developer UI panels (Test Lab, director strip, stance/revetment button rows, top-right dev buttons). 0=Hidden (default), 1=Shown."),
        ECVF_Default);
#endif
}

bool AWW3HUD::IsDevUIEnabled()
{
#if WW3_CHANNEL < 2
    if (!UWW3FeatureGate::IsVisible(TEXT("DevTools")))
    {
        return false;
    }
    static bool bCmdLineChecked = false;
    if (!bCmdLineChecked)
    {
        bCmdLineChecked = true;
        if (WW3DebugCli::Param(TEXT("WW3Dev")))
        {
            CVarWW3DevUI->Set(1, ECVF_SetByConsole);
        }
    }
    return CVarWW3DevUI.GetValueOnGameThread() != 0;
#else
    return false;
#endif
}

AWW3HUD::AWW3HUD()
{
    ClickRects.Reserve(160);
    PanelBlockerRects.Reserve(32);
    CachedMinimapBlips.Reserve(1024);
    CachedMassSnap.Reserve(1024);
    CachedMinimapPings.Reserve(16);
    CachedCohMinimapPings.Reserve(16);
    CachedSectorPolys.Reserve(32);
    LocalWorldTexts.Reserve(48);
    CachedEncyItems.Reserve(64);
    CachedGroupMembers.Reserve(64);
    CachedAirborneMissiles.Reserve(32);
    KillfeedEntries.Reserve(8);
}

void AWW3HUD::PushWorldText(FVector WorldLoc, FText Text, FLinearColor Color, float Duration)
{
    if (Text.IsEmpty()) return;
    FWW3CohWorldTextEntry E;
    E.WorldLoc = WorldLoc;
    E.Text = Text;
    E.Color = Color;
    E.ElapsedSec = 0.f;
    E.DurationSec = FMath::Max(0.4f, Duration);
    if (LocalWorldTexts.Num() >= 48)
    {
        LocalWorldTexts.RemoveAt(0);
    }
    LocalWorldTexts.Add(MoveTemp(E));
}

void AWW3HUD::UpdateAutoWorldTexts(AWW3GameMode* GM, AWW3PlayerController* PC, float Dt)
{
    if (Dt > 0.f)
    {
        for (int32 i = LocalWorldTexts.Num() - 1; i >= 0; --i)
        {
            LocalWorldTexts[i].ElapsedSec += Dt;
            if (LocalWorldTexts[i].ElapsedSec >= LocalWorldTexts[i].DurationSec)
            {
                LocalWorldTexts.RemoveAtSwap(i, 1, EAllowShrinking::No);
            }
        }
    }

    if (!GM || !PC) return;

    const FLinearColor VividXpGreen = FLinearColor::FromSRGBColor(FColor(0x7C, 0xFF, 0x4F, 255));
    const FLinearColor VividCritRed = FLinearColor::FromSRGBColor(FColor(0xFF, 0x45, 0x3A, 255));
    const FLinearColor VividPinRed  = FLinearColor::FromSRGBColor(FColor(0xFF, 0x3B, 0x30, 255));

    TSet<uint32> AliveIds;
    AliveIds.Reserve(GM->Entities.Num());
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive() || E->IsBuilding()) continue;
        const uint32 Id = E->GetUniqueID();
        AliveIds.Add(Id);

        bool bPushedXpThisFrame = false;
        const int32 EffVet = ResolveEffectiveVetRank(E->VetRank, E->KillCount);
        if (int32* PrevVet = LastSeenEntityVetRank.Find(Id))
        {
            if (EffVet > *PrevVet && E->Team == PC->PlayerTeam)
            {
                const int32 XpAmt = (EffVet >= 3) ? 30 : ((EffVet == 2) ? 20 : 15);
                PushWorldText(E->GetActorLocation() + FVector(0.f, 0.f, E->GetTopZ() + 44.f),
                    FText::FromString(FString::Printf(TEXT("+%d XP"), XpAmt)), VividXpGreen, 2.0f);
                bPushedXpThisFrame = true;
            }
            *PrevVet = EffVet;
        }
        else
        {
            LastSeenEntityVetRank.Add(Id, EffVet);
        }

        // Emit crisp CoH "+XP" popup whenever a friendly unit scores a kill
        if (int32* PrevKills = LastSeenEntityKills.Find(Id))
        {
            if (E->KillCount > *PrevKills && E->Team == PC->PlayerTeam && !bPushedXpThisFrame)
            {
                const int32 DeltaKills = E->KillCount - *PrevKills;
                const int32 XpGain = FMath::Clamp(DeltaKills * ((E->Def.Category == EWW3Category::Vehicle) ? 14 : 10), 6, 48);
                PushWorldText(E->GetActorLocation() + FVector(0.f, 0.f, E->GetTopZ() + 44.f),
                    FText::FromString(FString::Printf(TEXT("+%d XP"), XpGain)), VividXpGreen, 1.95f);
            }
            *PrevKills = E->KillCount;
        }
        else
        {
            LastSeenEntityKills.Add(Id, E->KillCount);
        }

        // Emit high-contrast CoH vehicle critical callouts ("Immobilized", "Engine Damaged", "Main Gun Destroyed", "Driver Killed")
        if (E->Def.Category == EWW3Category::Vehicle)
        {
            const uint8 CurCrits = E->VehicleCritsMask;
            if (uint8* PrevCrits = LastSeenVehicleCrits.Find(Id))
            {
                const uint8 NewBits = CurCrits & static_cast<uint8>(~(*PrevCrits));
                if (NewBits != 0)
                {
                    const TCHAR* CritText = nullptr;
                    if (NewBits & WW3CombatConst::CritBit(EWW3VehicleCritType::Immobilized))           CritText = TEXT("Immobilized");
                    else if (NewBits & WW3CombatConst::CritBit(EWW3VehicleCritType::MainGunDestroyed)) CritText = TEXT("Main Gun Destroyed");
                    else if (NewBits & WW3CombatConst::CritBit(EWW3VehicleCritType::EngineDamaged))    CritText = TEXT("Engine Damaged");
                    else if (NewBits & WW3CombatConst::CritBit(EWW3VehicleCritType::DriverKilled))     CritText = TEXT("Driver Killed");
                    if (CritText)
                    {
                        PushWorldText(E->GetActorLocation() + FVector(0.f, 0.f, E->GetTopZ() + 58.f),
                            FText::FromString(CritText), VividCritRed, 2.35f);
                    }
                }
                *PrevCrits = CurCrits;
            }
            else
            {
                LastSeenVehicleCrits.Add(Id, CurCrits);
            }
        }

        const bool bPinnedNow = E->IsPinned();
        const bool bWasPinned = LastSeenPinnedIds.Contains(Id);
        if (bPinnedNow && !bWasPinned)
        {
            LastSeenPinnedIds.Add(Id);
            PushWorldText(E->GetActorLocation() + FVector(0.f, 0.f, E->GetTopZ() + 88.f),
                FText::FromString(TEXT("Pinned!")), VividPinRed, 2.1f);
        }
        else if (!bPinnedNow && bWasPinned)
        {
            LastSeenPinnedIds.Remove(Id);
        }
    }

    if (LastSeenEntityVetRank.Num() > AliveIds.Num() + 32)
    {
        for (auto It = LastSeenEntityVetRank.CreateIterator(); It; ++It)
        {
            if (!AliveIds.Contains(It.Key())) It.RemoveCurrent();
        }
        for (auto It = LastSeenEntityKills.CreateIterator(); It; ++It)
        {
            if (!AliveIds.Contains(It.Key())) It.RemoveCurrent();
        }
        for (auto It = LastSeenVehicleCrits.CreateIterator(); It; ++It)
        {
            if (!AliveIds.Contains(It.Key())) It.RemoveCurrent();
        }
        for (auto It = LastSeenPinnedIds.CreateIterator(); It; ++It)
        {
            if (!AliveIds.Contains(*It)) It.RemoveCurrent();
        }
    }
}

UTexture2D* AWW3HUD::GetRootedMinimapTexture(AWW3GameMode* GM, const FString& AssetPath)
{
    if (!GM || AssetPath.IsEmpty()) return nullptr;
    if (CachedMinimapTerrainKey != AssetPath)
    {
        CachedMinimapTerrainKey = AssetPath;
        MinimapTerrainTex = nullptr;
        bMinimapTerrainChecked = false;
    }
    if (!bMinimapTerrainChecked)
    {
        bMinimapTerrainChecked = true;
        MinimapTerrainTex = GM->ResolveTexture(AssetPath);
        static const FString FallbackPath(TEXT("/Game/UI/Minimap/T_Minimap_StraitsOfThunder"));
        if (!MinimapTerrainTex && AssetPath != FallbackPath)
        {
            MinimapTerrainTex = GM->ResolveTexture(FallbackPath);
        }
    }
    return IsTextureReadyForCanvas(MinimapTerrainTex.Get()) ? MinimapTerrainTex.Get() : nullptr;
}

UTexture2D* AWW3HUD::GetRootedWorldMapTexture(AWW3GameMode* GM)
{
    if (!GM) return nullptr;
    if (!bWorldMapTexChecked)
    {
        bWorldMapTexChecked = true;
        WorldMapTex = GM->ResolveTexture(TEXT("/Game/UI/Backgrounds/T_MenuWorld"));
    }
    return IsTextureReadyForCanvas(WorldMapTex.Get()) ? WorldMapTex.Get() : nullptr;
}

UTexture2D* AWW3HUD::GetRootedPortraitTexture(AWW3GameMode* GM, FName FactionKey, const FString& PortraitPath)
{
    if (!GM || PortraitPath.IsEmpty()) return nullptr;
    const FName CacheKey = FactionKey.IsNone() ? FName(*PortraitPath) : FactionKey;
    if (const TObjectPtr<UTexture2D>* Found = CachedPortraits.Find(CacheKey))
    {
        UTexture2D* Tex = Found->Get();
        if (IsValid(Tex))
        {
            return IsTextureReadyForCanvas(Tex) ? Tex : nullptr;
        }
        CachedPortraits.Remove(CacheKey);
    }
    if (MissingPortraitKeys.Contains(CacheKey))
    {
        return nullptr;
    }
    UTexture2D* Resolved = GM->ResolveTexture(PortraitPath);
    if (IsValid(Resolved))
    {
        CachedPortraits.Add(CacheKey, Resolved);
        return IsTextureReadyForCanvas(Resolved) ? Resolved : nullptr;
    }
    MissingPortraitKeys.Add(CacheKey);
    return nullptr;
}

UTexture2D* AWW3HUD::GetRootedFlagTexture(AWW3GameMode* GM, FName FactionKey)
{
    if (!GM || FactionKey.IsNone()) return nullptr;
    FString UpperKey = FactionKey.ToString().ToUpper().TrimStartAndEnd();
    // Normalize common nation codes / aliases case-insensitively so both left & right flags always resolve
    if      (UpperKey == TEXT("USA") || UpperKey == TEXT("UNITED STATES") || UpperKey == TEXT("COALITION") || UpperKey == TEXT("NATO")) UpperKey = TEXT("US");
    else if (UpperKey == TEXT("IRAN") || UpperKey == TEXT("IRN") || UpperKey == TEXT("OPFOR") || UpperKey == TEXT("IRREGULAR"))            UpperKey = TEXT("IR");
    else if (UpperKey == TEXT("RUS") || UpperKey == TEXT("RUSSIA"))                                                                       UpperKey = TEXT("RU");
    else if (UpperKey == TEXT("CHN") || UpperKey == TEXT("CHINA") || UpperKey == TEXT("PRC"))                                             UpperKey = TEXT("CN");
    else if (UpperKey == TEXT("UK")  || UpperKey == TEXT("GBR") || UpperKey == TEXT("BRITAIN"))                                           UpperKey = TEXT("GB");
    else if (UpperKey == TEXT("DEU") || UpperKey == TEXT("GER") || UpperKey == TEXT("GERMANY"))                                           UpperKey = TEXT("DE");
    else if (UpperKey == TEXT("FRA") || UpperKey == TEXT("FRANCE"))                                                                       UpperKey = TEXT("FR");
    else if (UpperKey == TEXT("ISR") || UpperKey == TEXT("ISRAEL"))                                                                       UpperKey = TEXT("IL");
    else if (UpperKey == TEXT("IND") || UpperKey == TEXT("INDIA"))                                                                        UpperKey = TEXT("IN");
    else if (UpperKey == TEXT("JPN") || UpperKey == TEXT("JAPAN"))                                                                        UpperKey = TEXT("JP");
    else if (UpperKey == TEXT("PRK") || UpperKey == TEXT("DPRK"))                                                                         UpperKey = TEXT("KP");
    else if (UpperKey == TEXT("KOR") || UpperKey == TEXT("ROK"))                                                                          UpperKey = TEXT("KR");
    else if (UpperKey == TEXT("PAK") || UpperKey == TEXT("PAKISTAN"))                                                                     UpperKey = TEXT("PK");
    else if (UpperKey == TEXT("SAU") || UpperKey == TEXT("KSA"))                                                                          UpperKey = TEXT("SA");
    else if (UpperKey == TEXT("TUR") || UpperKey == TEXT("TURKEY"))                                                                       UpperKey = TEXT("TR");
    else if (UpperKey == TEXT("UKR") || UpperKey == TEXT("UKRAINE"))                                                                      UpperKey = TEXT("UA");
    else if (UpperKey == TEXT("ARE") || UpperKey == TEXT("UAE"))                                                                          UpperKey = TEXT("AE");
    else if (UpperKey == TEXT("EGY") || UpperKey == TEXT("EGYPT"))                                                                        UpperKey = TEXT("EG");
    else if (UpperKey == TEXT("RESISTANCE"))                                                                                              UpperKey = TEXT("RS");

    const FName NormKey(*UpperKey);
    if (const TObjectPtr<UTexture2D>* Found = CachedFlags.Find(NormKey))
    {
        UTexture2D* Tex = Found->Get();
        if (IsValid(Tex))
        {
            return IsTextureReadyForCanvas(Tex) ? Tex : nullptr;
        }
        CachedFlags.Remove(NormKey);
    }
    if (MissingFlagKeys.Contains(NormKey))
    {
        return nullptr;
    }
    auto TryResolveFlagCode = [&](const FString& Code) -> UTexture2D*
    {
        const FString PkgPath = FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *Code);
        if (FPackageName::DoesPackageExist(PkgPath))
        {
            if (UTexture2D* Resolved = GM->ResolveTexture(PkgPath); IsValid(Resolved))
            {
                return Resolved;
            }
        }
        return nullptr;
    };
    UTexture2D* Resolved = TryResolveFlagCode(UpperKey);
    if (!Resolved && UpperKey.Len() > 2)
    {
        Resolved = TryResolveFlagCode(UpperKey.Left(2));
    }
    if (IsValid(Resolved))
    {
        CachedFlags.Add(NormKey, Resolved);
        return IsTextureReadyForCanvas(Resolved) ? Resolved : nullptr;
    }
    MissingFlagKeys.Add(NormKey);
    return nullptr;
}

UTexture2D* AWW3HUD::GetRootedCommandIcon(AWW3GameMode* GM, FName Key, EWW3Category Cat)
{
    if (!GM) return nullptr;

    // Normalize key -> canonical 64+ icon name (exact T_Cmd_<key> first, safe fallback if not yet imported)
    FString Raw = Key.ToString().ToLower().TrimStartAndEnd();
    Raw.ReplaceInline(TEXT("-"), TEXT("_"));

    // Resolve aliases to canonical icon keys (preserving T_Cmd_hero distinctly from T_Cmd_leader!)
    FName PrimaryKey = NAME_None;
    FName FallbackKey = TEXT("barracks");

    if (Raw == TEXT("hq") || Raw == TEXT("command_hq"))                     { PrimaryKey = TEXT("hq");          FallbackKey = TEXT("hq"); }
    else if (Raw == TEXT("gen") || Raw == TEXT("power"))                    { PrimaryKey = TEXT("gen");         FallbackKey = TEXT("gen"); }
    else if (Raw == TEXT("barracks"))                                       { PrimaryKey = TEXT("barracks");    FallbackKey = TEXT("barracks"); }
    else if (Raw == TEXT("factory") || Raw == TEXT("war_factory"))          { PrimaryKey = TEXT("factory");     FallbackKey = TEXT("factory"); }
    else if (Raw == TEXT("airfield"))                                       { PrimaryKey = TEXT("airfield");    FallbackKey = TEXT("airfield"); }
    else if (Raw == TEXT("turret") || Raw == TEXT("defense"))               { PrimaryKey = TEXT("turret");      FallbackKey = TEXT("turret"); }
    else if (Raw == TEXT("sam"))                                            { PrimaryKey = TEXT("sam");         FallbackKey = TEXT("sam"); }
    else if (Raw == TEXT("depot") || Raw == TEXT("supply"))                 { PrimaryKey = TEXT("depot");       FallbackKey = TEXT("depot"); }
    else if (Raw == TEXT("econ") || Raw == TEXT("bazaar"))                  { PrimaryKey = TEXT("econ");        FallbackKey = TEXT("econ"); }
    else if (Raw == TEXT("shipyard"))                                       { PrimaryKey = TEXT("shipyard");    FallbackKey = TEXT("shipyard"); }
    else if (Raw == TEXT("uplink"))                                         { PrimaryKey = TEXT("uplink");      FallbackKey = TEXT("uplink"); }
    else if (Raw == TEXT("fort") || Raw == TEXT("fortress"))                { PrimaryKey = TEXT("fort");        FallbackKey = TEXT("barracks"); }
    else if (Raw == TEXT("tunnel"))                                         { PrimaryKey = TEXT("tunnel");      FallbackKey = TEXT("barracks"); }
    else if (Raw == TEXT("coast"))                                          { PrimaryKey = TEXT("coast");       FallbackKey = TEXT("sam"); }
    else if (Raw == TEXT("radio"))                                          { PrimaryKey = TEXT("radio");       FallbackKey = TEXT("uplink"); }
    else if (Raw == TEXT("upgrade"))                                        { PrimaryKey = TEXT("upgrade");     FallbackKey = TEXT("upgrade"); }
    else if (Raw == TEXT("dozer"))                                          { PrimaryKey = TEXT("dozer");       FallbackKey = TEXT("dozer"); }
    else if (Raw == TEXT("harv") || Raw == TEXT("harvester"))               { PrimaryKey = TEXT("harv");        FallbackKey = TEXT("harv"); }
    else if (Raw == TEXT("ammot") || Raw == TEXT("ammo"))                   { PrimaryKey = TEXT("ammot");       FallbackKey = TEXT("harv"); }
    else if (Raw == TEXT("inf") || Raw == TEXT("rifle"))                    { PrimaryKey = TEXT("inf");         FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("at"))                                             { PrimaryKey = TEXT("at");          FallbackKey = TEXT("at"); }
    else if (Raw == TEXT("atgm"))                                           { PrimaryKey = TEXT("atgm");        FallbackKey = TEXT("at"); }
    else if (Raw == TEXT("sniper"))                                         { PrimaryKey = TEXT("sniper");      FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("mortar"))                                         { PrimaryKey = TEXT("mortar");      FallbackKey = TEXT("arty"); }
    else if (Raw == TEXT("recon") || Raw == TEXT("ambush"))                 { PrimaryKey = TEXT("recon");       FallbackKey = TEXT("digin"); }
    else if (Raw == TEXT("medic"))                                          { PrimaryKey = TEXT("medic");       FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("sapper") || Raw == TEXT("sabotage"))              { PrimaryKey = TEXT("sapper");      FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("guer") || Raw == TEXT("guerrilla"))               { PrimaryKey = TEXT("guer");        FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("spy"))                                            { PrimaryKey = TEXT("spy");         FallbackKey = TEXT("inf"); }
    else if (Raw == TEXT("officer"))                                        { PrimaryKey = TEXT("officer");     FallbackKey = TEXT("leader"); }
    else if (Raw == TEXT("hero") || Raw == TEXT("cleric"))                  { PrimaryKey = TEXT("hero");        FallbackKey = TEXT("leader"); }
    else if (Raw == TEXT("leader") || Raw == TEXT("commander"))             { PrimaryKey = TEXT("leader");      FallbackKey = TEXT("leader"); }
    else if (Raw == TEXT("tank") || Raw == TEXT("super_tank") || Raw == TEXT("armored")) { PrimaryKey = TEXT("tank"); FallbackKey = TEXT("tank"); }
    else if (Raw == TEXT("jeep") || Raw == TEXT("apc") || Raw == TEXT("ifv") || Raw == TEXT("shoot")) { PrimaryKey = TEXT("jeep"); FallbackKey = TEXT("tank"); }
    else if (Raw == TEXT("raidlead"))                                       { PrimaryKey = TEXT("raidlead");    FallbackKey = TEXT("tank"); }
    else if (Raw == TEXT("arty"))                                           { PrimaryKey = TEXT("arty");        FallbackKey = TEXT("arty"); }
    else if (Raw == TEXT("aa"))                                             { PrimaryKey = TEXT("aa");          FallbackKey = TEXT("sam"); }
    else if (Raw == TEXT("ew"))                                             { PrimaryKey = TEXT("ew");          FallbackKey = TEXT("uplink"); }
    else if (Raw == TEXT("idome") || Raw == TEXT("iron_dome"))              { PrimaryKey = TEXT("idome");       FallbackKey = TEXT("sam"); }
    else if (Raw == TEXT("drone") || Raw == TEXT("drone_carrier"))          { PrimaryKey = TEXT("drone");       FallbackKey = TEXT("jet"); }
    else if (Raw == TEXT("tb2"))                                            { PrimaryKey = TEXT("tb2");         FallbackKey = TEXT("jet"); }
    else if (Raw == TEXT("fpvt") || Raw == TEXT("fpv"))                     { PrimaryKey = TEXT("fpvt");        FallbackKey = TEXT("jet"); }
    else if (Raw == TEXT("heli") || Raw == TEXT("gunship"))                 { PrimaryKey = TEXT("heli");        FallbackKey = TEXT("heli"); }
    else if (Raw == TEXT("jet"))                                            { PrimaryKey = TEXT("jet");         FallbackKey = TEXT("jet"); }
    else if (Raw == TEXT("airlift") || Raw == TEXT("airborne"))             { PrimaryKey = TEXT("airlift");     FallbackKey = TEXT("heli"); }
    else if (Raw == TEXT("boat"))                                           { PrimaryKey = TEXT("boat");        FallbackKey = TEXT("shipyard"); }
    else if (Raw == TEXT("ship"))                                           { PrimaryKey = TEXT("ship");        FallbackKey = TEXT("shipyard"); }
    else if (Raw == TEXT("carrier"))                                        { PrimaryKey = TEXT("carrier");     FallbackKey = TEXT("shipyard"); }
    else if (Raw == TEXT("sub") || Raw == TEXT("sonar"))                    { PrimaryKey = TEXT("sub");         FallbackKey = TEXT("shipyard"); }
    else if (Raw == TEXT("barrage") || Raw == TEXT("genpower"))             { PrimaryKey = TEXT("barrage");     FallbackKey = TEXT("barrage"); }
    else if (Raw == TEXT("strike") || Raw == TEXT("superweapon") || Raw == TEXT("bunker_buster")) { PrimaryKey = TEXT("strike"); FallbackKey = TEXT("strike"); }
    else if (Raw == TEXT("digin"))                                          { PrimaryKey = TEXT("digin");       FallbackKey = TEXT("digin"); }
    else if (Raw == TEXT("retreat"))                                        { PrimaryKey = TEXT("retreat");     FallbackKey = TEXT("retreat"); }
    else if (Raw == TEXT("hold") || Raw == TEXT("stop"))                    { PrimaryKey = TEXT("hold");        FallbackKey = TEXT("hold"); }
    else if (Raw == TEXT("attack_move") || Raw == TEXT("atk_move"))         { PrimaryKey = TEXT("attack_move"); FallbackKey = TEXT("barrage"); }
    else if (Raw == TEXT("force_fire") || Raw == TEXT("f_fire"))            { PrimaryKey = TEXT("force_fire");  FallbackKey = TEXT("strike"); }
    else if (Raw == TEXT("guard"))                                          { PrimaryKey = TEXT("guard");       FallbackKey = TEXT("hold"); }
    else if (Raw == TEXT("smoke"))                                          { PrimaryKey = TEXT("smoke");       FallbackKey = TEXT("digin"); }
    else if (Raw == TEXT("repair") || Raw == TEXT("area_repair"))           { PrimaryKey = TEXT("repair");      FallbackKey = TEXT("dozer"); }
    else if (Raw == TEXT("sell"))                                           { PrimaryKey = TEXT("sell");        FallbackKey = TEXT("econ"); }
    else if (Raw == TEXT("rally") || Raw == TEXT("north"))                  { PrimaryKey = TEXT("rally");       FallbackKey = TEXT("uplink"); }
    else if (Raw == TEXT("perk") || Raw == TEXT("doctrine") || Raw == TEXT("bloc_sig") || Raw == TEXT("nation_power")) { PrimaryKey = TEXT("perk"); FallbackKey = TEXT("upgrade"); }
    else
    {
        // Unknown custom key: still try T_Cmd_<raw> first, then category fallback
        PrimaryKey = Raw.IsEmpty() ? NAME_None : FName(*Raw);
        switch (Cat)
        {
        case EWW3Category::Infantry: FallbackKey = TEXT("inf"); break;
        case EWW3Category::Vehicle:  FallbackKey = TEXT("tank"); break;
        case EWW3Category::Aircraft: FallbackKey = TEXT("jet"); break;
        case EWW3Category::Naval:    FallbackKey = TEXT("shipyard"); break;
        default:                     FallbackKey = TEXT("barracks"); break;
        }
        if (PrimaryKey.IsNone()) PrimaryKey = FallbackKey;
    }

    if (const TObjectPtr<UTexture2D>* Found = CachedCommandIcons.Find(PrimaryKey))
    {
        UTexture2D* Tex = Found->Get();
        if (IsValid(Tex))
        {
            return IsTextureReadyForCanvas(Tex) ? Tex : nullptr;
        }
        CachedCommandIcons.Remove(PrimaryKey);
    }
    if (MissingCommandIconKeys.Contains(PrimaryKey))
    {
        return nullptr;
    }

    auto TryLoadIcon = [&](FName Suffix) -> UTexture2D*
    {
        if (Suffix.IsNone()) return nullptr;
        const FString PkgPath = FString::Printf(TEXT("/Game/UI/Icons/T_Cmd_%s"), *Suffix.ToString());
        if (!FPackageName::DoesPackageExist(PkgPath))
        {
            return nullptr;
        }
        return GM->ResolveTexture(PkgPath);
    };

    UTexture2D* Resolved = TryLoadIcon(PrimaryKey);
    if (!IsValid(Resolved) && FallbackKey != PrimaryKey)
    {
        if (const TObjectPtr<UTexture2D>* FoundFb = CachedCommandIcons.Find(FallbackKey))
        {
            Resolved = FoundFb->Get();
        }
        if (!IsValid(Resolved))
        {
            Resolved = TryLoadIcon(FallbackKey);
        }
    }

    if (IsValid(Resolved))
    {
        CachedCommandIcons.Add(PrimaryKey, Resolved);
        return IsTextureReadyForCanvas(Resolved) ? Resolved : nullptr;
    }
    MissingCommandIconKeys.Add(PrimaryKey);
    return nullptr;
}

void AWW3HUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas) return;

    ClickRects.Reset();
    PanelBlockerRects.Reset();
    HoverTooltipTitle.Reset();
    HoverTooltipLine1.Reset();
    HoverTooltipLine2.Reset();
    HoveredCmdTitle.Reset();
    HoveredCmdDesc.Reset();
    HoveredCmdCost = 0;
    HoveredCmdPower = 0;
    HoveredCmdRole.Reset();
    HoveredCmdHotkey.Reset();
    HoveredCmdReqWarning.Reset();
    bHoveredCmdWarningCritical = false;
    HoveredCmdIcon = nullptr;
    LastHoveredButtonRect = FVector4(0.f, 0.f, 0.f, 0.f);
    ActiveLayout = FWW3HUDLayoutMetrics::Compute(Canvas->ClipX, Canvas->ClipY);
    ActiveCohLayout = FWW3CohHudLayout::Compute(Canvas->ClipX, Canvas->ClipY);
    FloatingBarTopY = ActiveCohLayout.BottomBarRect.Y - FMath::RoundToFloat(36.f * ActiveCohLayout.Scale);
    ControlGroupBarTopY = ActiveCohLayout.BottomBarRect.Y;
    TopCenterBannerY = ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W + FMath::RoundToFloat(6.f * ActiveCohLayout.Scale);
    {
        // Keep legacy Minimap rect synced to inscribed square inside the circular minimap
        const float Inscribed = ActiveCohLayout.MinimapInnerRadius * 1.414f;
        Minimap.RectSize = FVector2D(Inscribed, Inscribed);
        Minimap.RectPos = ActiveCohLayout.MinimapCenter - FVector2D(Inscribed * 0.5f, Inscribed * 0.5f);
    }

    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());

    const float RealNow = W ? static_cast<float>(W->GetRealTimeSeconds()) : (GM ? GM->MatchTime : 0.f);
    const float DrawDt = (LastDrawRealTimeSec >= 0.f) ? FMath::Clamp(RealNow - LastDrawRealTimeSec, 0.f, 0.25f) : 0.f;
    LastDrawRealTimeSec = RealNow;

    WW3HandleInGameHelpEscape(GM, PC, W);
    const bool bWantMenu = (GM && GM->bInMainMenu);
    WW3SyncInGameHelpMenuState(bWantMenu);
    if (bWantMenu)
    {
        WW3SetInGameHelpOpen(false);
    }
    const bool bWantTestRangePanel = !bWantMenu
        && !(PC && PC->bPhotoMode)
        && (GM && GM->MatchMode == EWW3MatchMode::TestRange)
        && UWW3FeatureGate::IsVisible(TEXT("TestRangePanel"));
    SyncCommonMenuVisibility(bWantMenu);
    SyncTestRangePanelWidget(bWantTestRangePanel);
    if (bWantMenu)
    {
        HideFrontlineDecals();
        CachedFrontlineSig = 0;
        if (CommonMenuWidget && !CommonMenuWidget->IsPauseMenuMode() && GM->bIsAuthoredMap)
        {
            UpdateAuthoredMenuVistaCamera(GM, PC, DrawDt);
        }
        // UWW3CommonMenuWidget is the sole menu UI over the live 3D battlefield diorama
        return;
    }

    if (PC && PC->bPhotoMode)
    {
        DrawVisionAndCameraOverlays();
        return;
    }

    if (PC && PC->WasInputKeyJustPressed(EKeys::F10))
    {
        bTelemetryOverlayVisible = !bTelemetryOverlayVisible;
    }

    // Auto-select Build/Train tab when player switches selection to a friendly building
    if (PC)
    {
        AWW3Entity* CurPrim = PC->GetPrimarySelectedEntity();
        if (CurPrim != LastPrimarySelectedEntity.Get())
        {
            LastPrimarySelectedEntity = CurPrim;
            if (CurPrim && CurPrim->IsBuilding() && CurPrim->Team == PC->PlayerTeam)
            {
                CommandGridTab = 0;
            }
        }
    }

    UpdateAutoWorldTexts(GM, PC, DrawDt);
    ScanAirborneMissilesAndUpdateKillfeed();

    const bool bDevUI = IsDevUIEnabled();
    const bool bShowTabScoreboard = PC && GM && !GM->bInMainMenu && !bCommonMenuVisible && GM->WinnerTeam < 0 &&
        (bForceShowScoreboard || (PC->IsInputKeyDown(EKeys::Tab) && !PC->IsInputKeyDown(EKeys::LeftShift) && !PC->IsInputKeyDown(EKeys::RightShift)));

    if (W && GM)
    {
        FWW3CohHudDraw::GatherSectorPolygons(W, GM,
            W->GetSubsystem<UWW3TownEconomySubsystem>(),
            W->GetSubsystem<UWW3TerritorySubsystem>(),
            Minimap.WorldExtentUU, CachedSectorPolys);
    }

    if (PC && PC->bShowSupplyOverlay) DrawSupplyLineOverlay();
    DrawWorldTerritoryBorders();
    DrawWorldCoverHints();
    DrawCapturableBadges();
    DrawTownBadges();
    DrawUnitBars();
    DrawFloatingCombatTexts();
    DrawTeamPingsAndStrokes();
    DrawMarqueeAndMarkers();

    // Always block box-select underneath the CoH bottom bar and circular bezel
    RegisterPanelBlocker(ActiveCohLayout.BottomBarRect.X, ActiveCohLayout.BottomBarRect.Y, ActiveCohLayout.BottomBarRect.Z, ActiveCohLayout.BottomBarRect.W);
    RegisterPanelBlocker(ActiveCohLayout.MinimapBezelRect.X, ActiveCohLayout.MinimapBezelRect.Y, ActiveCohLayout.MinimapBezelRect.Z, ActiveCohLayout.MinimapBezelRect.W);

    DrawTopBar();
    if (bShowTabScoreboard || bTelemetryOverlayVisible || bDevUI)
    {
        DrawCohTelemetryStrip();
    }
    DrawIncomingMissileBanner();
    if (bDevUI && GM && GM->MatchMode == EWW3MatchMode::TestRange) DrawTestRangeConsole();
    DrawVisionAndCameraOverlays();
    if (bShowTabScoreboard || bTelemetryOverlayVisible || bDevUI)
    {
        DrawTacticalKillfeed();
    }
    DrawBottomConsole();
    DrawTacticalMinimap();
    DrawControlGroupBar();
    DrawTacticalAlertFeed();
    if (bDevUI) DrawFloatingTacticalBar();
    DrawPerimeterThreatChevrons();
    if (GM && GM->MatchMode == EWW3MatchMode::Tutorial) DrawTutorialOverlay();
    DrawStatusToast();
    if (PC && PC->bShowDoctrinePanel) DrawDoctrinePanel();
    if (PC && PC->bShowAutoBuildPanel) DrawAutoBuildPanel();
    if (PC && PC->bShowEncyclopediaPanel) DrawEncyclopediaPanel();
    if (PC && PC->bShowMedalsProfilePanel) DrawMedalsProfilePanel();
    if (GM && GM->bMapEditorActive && UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) DrawMapEditorOverlay();

    if (WW3IsInGameHelpOpen())
    {
        const FWW3CohHudTexSet HelpTex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
        const float HS = FMath::Clamp(ActiveCohLayout.Scale, 0.80f, 1.35f);
        float MX = 0.f, MY = 0.f;
        if (PC) PC->GetMousePosition(MX, MY);
        const FVector2D HelpMouse(MX, MY);

        const float MinTopY = FMath::Max(TopCenterBannerY + 4.f, ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W + 10.f);
        const float MaxBottomY = (bDevUI ? FloatingBarTopY : ActiveCohLayout.BottomBarRect.Y) - 8.f;
        const float PW = FMath::Clamp(660.f * HS, 460.f, Canvas->ClipX - 28.f);
        const float PH = FMath::Clamp(376.f * HS, 290.f, FMath::Max(290.f, MaxBottomY - MinTopY));
        const float PX = FMath::RoundToFloat((Canvas->ClipX - PW) * 0.5f);
        const float PY = FMath::RoundToFloat(FMath::Clamp((Canvas->ClipY - PH) * 0.48f, MinTopY, FMath::Max(MinTopY, MaxBottomY - PH)));

        const FLinearColor BrassAcc = FLinearColor::FromSRGBColor(FColor(0xC8, 0xA8, 0x58, 255));
        const FLinearColor GoldTxt  = FLinearColor::FromSRGBColor(FColor(0xFF, 0xE2, 0x7A, 255));
        const FLinearColor IvoryTxt = FLinearColor::FromSRGBColor(FColor(0xF6, 0xF4, 0xEC, 255));
        const FLinearColor CyanTxt  = FLinearColor::FromSRGBColor(FColor(0x8C, 0xE0, 0xFF, 255));
        const int32 Page = WW3GetInGameHelpPage();

        static const TCHAR* HelpTabTitles[4] = {
            TEXT("1. CAMERA"), TEXT("2. SELECT"), TEXT("3. BUILD"), TEXT("4. TACTICS")
        };
        static const TCHAR* HelpPageHeads[4] = {
            TEXT("PAGE 1 / 4  —  CAMERA & BATTLEFIELD"),
            TEXT("PAGE 2 / 4  —  SELECT & COMMAND"),
            TEXT("PAGE 3 / 4  —  BUILD, TRAIN & POWERS"),
            TEXT("PAGE 4 / 4  —  TACTICS & OBJECTIVE")
        };

        RegisterPanelBlocker(PX, PY, PW, PH);
        FWW3CohHudDraw::DrawGunmetalPanel(Canvas, PX, PY, PW, PH, HelpTex, true, 0.98f, BrassAcc);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("QUICK HOTKEY GUIDE  //  FIELD MANUAL"), PX + 16.f * HS, PY + 10.f * HS, GoldTxt, 0.94f * HS);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HelpPageHeads[Page], PX + 16.f * HS, PY + 30.f * HS, CyanTxt, 0.74f * HS);

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("X"), TEXT(""), PX + PW - 34.f * HS, PY + 10.f * HS, 24.f * HS, 24.f * HS, HelpMouse, false, true, FLinearColor(0.96f, 0.30f, 0.22f));
        RegisterClickRect(PX + PW - 34.f * HS, PY + 10.f * HS, 24.f * HS, 24.f * HS, TEXT("HelpClose"));

        const float TabY = PY + 52.f * HS;
        const float TabH = 26.f * HS;
        const float TabGap = 6.f * HS;
        const float TabW = (PW - 32.f * HS - TabGap * 3.f) / 4.f;
        for (int32 ti = 0; ti < 4; ++ti)
        {
            const float TX = PX + 16.f * HS + ti * (TabW + TabGap);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, HelpTabTitles[ti], TEXT(""), TX, TabY, TabW, TabH, HelpMouse, Page == ti, true, Page == ti ? GoldTxt : FLinearColor(0.54f, 0.64f, 0.72f));
            RegisterClickRect(TX, TabY, TabW, TabH, TEXT("HelpPage"), ti);
        }

        const float BodyX = PX + 16.f * HS;
        const float BodyY = TabY + TabH + 8.f * HS;
        const float BodyW = PW - 32.f * HS;
        const float FootH = 30.f * HS;
        const float FootY = PY + PH - FootH - 12.f * HS;
        const float BodyH = FMath::Max(120.f, FootY - BodyY - 8.f * HS);
        FWW3CohHudDraw::DrawInsetBox(Canvas, BodyX, BodyY, BodyW, BodyH, FLinearColor(0.02f, 0.025f, 0.032f, 0.96f));

        struct FHelpRow { const TCHAR* Key; const TCHAR* Desc; FLinearColor KeyCol; };
        TArray<FHelpRow, TInlineAllocator<8>> Rows;
        if (Page == 0)
        {
            Rows.Add({ TEXT("WASD / ARROWS"), TEXT("Scroll camera smoothly across the theater"), GoldTxt });
            Rows.Add({ TEXT("WHEEL / + / -"), TEXT("Zoom camera altitude in and out"), GoldTxt });
            Rows.Add({ TEXT("Q  |  HOME"), TEXT("Rotate camera yaw (Home resets North-Up)"), GoldTxt });
            Rows.Add({ TEXT("H"), TEXT("Jump camera immediately to Command HQ"), GoldTxt });
            Rows.Add({ TEXT("SPACE"), TEXT("Jump camera to the latest tactical alert"), GoldTxt });
            Rows.Add({ TEXT("MINIMAP CLICK"), TEXT("LMB pans camera; RMB orders selected units"), GoldTxt });
        }
        else if (Page == 1)
        {
            Rows.Add({ TEXT("LEFT-CLICK"), TEXT("Select a squad, vehicle, or production building"), GoldTxt });
            Rows.Add({ TEXT("LEFT-DRAG"), TEXT("Box-select multiple friendly units"), GoldTxt });
            Rows.Add({ TEXT("DBL-CLICK / T"), TEXT("Select all visible units of the same type"), GoldTxt });
            Rows.Add({ TEXT("CTRL + A"), TEXT("Select your entire combat army"), GoldTxt });
            Rows.Add({ TEXT("1-9 | CTRL+1-9"), TEXT("Recall or assign tactical control groups"), GoldTxt });
            Rows.Add({ TEXT("RIGHT-CLICK"), TEXT("Attack enemy, Attack-Move ground (attacks all on way), garrison/repair"), GoldTxt });
            Rows.Add({ TEXT("2x RIGHT-CLICK"), TEXT("Move-Only (bypass enemies without stopping to fight)"), GoldTxt });
            Rows.Add({ TEXT("RIGHT-DRAG"), TEXT("Line formation Attack-Move (or pan camera if nothing selected)"), GoldTxt });
        }
        else if (Page == 2)
        {
            Rows.Add({ TEXT("DOZER BUILD"), TEXT("Select Dozer, pick structure, LMB place (RMB cancel)"), GoldTxt });
            Rows.Add({ TEXT("BASE GRID"), TEXT("Power Plant (+30), Barracks, Factory, Airfield, Depot"), GoldTxt });
            Rows.Add({ TEXT("TRAIN & RALLY"), TEXT("Select production building to queue units & set rally"), GoldTxt });
            Rows.Add({ TEXT("GEN POWERS"), TEXT("[B] Barrage  [C] Airborne  [Y] Repair  [N] Buster  [J] Nation"), GoldTxt });
            Rows.Add({ TEXT("M — DOCTRINE"), TEXT("Open Tech Ladder (T1/T2/T3), Bloc Upgrades & Perks"), GoldTxt });
        }
        else
        {
            Rows.Add({ TEXT("COMBAT ORDERS"), TEXT("[F] Atk-Move  [G] Guard/Escort (2xG here)  [X] Stop  [Z] Scatter  [R] Retreat"), GoldTxt });
            Rows.Add({ TEXT("FORCE-FIRE"), TEXT("[Ctrl+RMB] Force-fire ground or any structure/unit; RMB confirms powers"), GoldTxt });
            Rows.Add({ TEXT("FIELD TOOLS"), TEXT("[K] Smoke  [I] Dig-In  [L] Supply Lines overlay"), GoldTxt });
            Rows.Add({ TEXT("FLANK ARMOR"), TEXT("Directional armor damage: Side +20%, Rear +60%"), GoldTxt });
            Rows.Add({ TEXT("COVER & SURGE"), TEXT("Cover -35% dmg; 100% Surge -> +12% DMG/ROF for 20s"), GoldTxt });
            Rows.Add({ TEXT("OBJECTIVE"), TEXT("Build economy, power defenses & destroy all enemy buildings"), FLinearColor(0.42f, 0.96f, 0.60f, 1.f) });
        }

        const float RowStep = (BodyH - 12.f * HS) / FMath::Max(1, Rows.Num());
        const float KeyColW = 158.f * HS;
        const float RowFont = FMath::Clamp(0.76f * HS, 0.62f, 1.05f);
        for (int32 ri = 0; ri < Rows.Num(); ++ri)
        {
            const float RY = BodyY + 6.f * HS + ri * RowStep;
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, BodyX + 8.f * HS, RY + 2.f, KeyColW, RowStep - 5.f, FLinearColor(0.07f, 0.09f, 0.12f, 0.95f));
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas,
                FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Rows[ri].Key, KeyColW - 10.f, RowFont * 0.90f),
                BodyX + 13.f * HS, RY + (RowStep - 16.f * HS) * 0.45f, Rows[ri].KeyCol, RowFont * 0.90f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas,
                FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Rows[ri].Desc, BodyW - KeyColW - 28.f * HS, RowFont),
                BodyX + KeyColW + 18.f * HS, RY + (RowStep - 16.f * HS) * 0.45f, IvoryTxt, RowFont);
        }

        const float NavW = 92.f * HS;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< PREV"), TEXT(""), BodyX, FootY, NavW, FootH, HelpMouse, false, true, CyanTxt);
        RegisterClickRect(BodyX, FootY, NavW, FootH, TEXT("HelpStep"), -1);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("PAGE %d / 4"), Page + 1), PX + PW * 0.5f, FootY + 6.f * HS, GoldTxt, 0.84f * HS, false, true);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT >"), TEXT(""), BodyX + NavW + 8.f * HS, FootY, NavW, FootH, HelpMouse, false, true, CyanTxt);
        RegisterClickRect(BodyX + NavW + 8.f * HS, FootY, NavW, FootH, TEXT("HelpStep"), +1);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("CLOSE [ESC]"), TEXT(""), BodyX + BodyW - 118.f * HS, FootY, 118.f * HS, FootH, HelpMouse, true, true, BrassAcc);
        RegisterClickRect(BodyX + BodyW - 118.f * HS, FootY, 118.f * HS, FootH, TEXT("HelpClose"));
    }

    DrawHoverTooltip();

    if (bShowTabScoreboard)
    {
        DrawTacticalScoreboard();
    }

    if (GM && GM->WinnerTeam >= 0)
    {
        DrawVictoryOverlay();
    }
}

void AWW3HUD::SyncCommonMenuVisibility(bool bShouldShow)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !PC) return;

    if (bShouldShow && !CommonMenuWidget)
    {
        CommonMenuWidget = CreateWidget<UWW3CommonMenuWidget>(PC, UWW3CommonMenuWidget::StaticClass());
        if (CommonMenuWidget)
        {
            UWW3GameInstance* GI = Cast<UWW3GameInstance>(W->GetGameInstance());
            TWeakObjectPtr<AWW3GameMode> WeakGM(GM);
            TWeakObjectPtr<AWW3PlayerController> WeakPC(PC);
            TWeakObjectPtr<UWW3GameInstance> WeakGI(GI);
            TWeakObjectPtr<UWorld> WeakW(W);

            CommonMenuWidget->SetPauseMenuMode(true);
            CommonMenuWidget->OnResumeGame.BindLambda([WeakGM, WeakPC, WeakGI, WeakW]()
            {
                if (AWW3GameMode* G = WeakGM.Get()) G->bInMainMenu = false;
                if (AWW3PlayerController* P = WeakPC.Get())
                {
                    P->SetPause(P->bMatchPaused);
                    FInputModeGameAndUI Mode;
                    const bool bConfine = WeakGI.IsValid() && WeakGI->bConfineMouseToWindow;
                    Mode.SetLockMouseToViewportBehavior(bConfine ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
                    Mode.SetHideCursorDuringCapture(false);
                    P->SetInputMode(Mode);
                    P->SetShowMouseCursor(true);
                    if (UWorld* World = WeakW.Get())
                    {
                        if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                        {
                            Aud->NotifyBattlePaused(P->bMatchPaused);
                        }
                    }
                }
            });
            CommonMenuWidget->OnRestartMatch.BindLambda([WeakGM, WeakPC, WeakW]()
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                UWorld* World = WeakW.Get();
                if (!G || !P) return;
                G->bInMainMenu = false;
                P->bMatchPaused = false;
                P->SetPause(false);
                G->RestartMatch(G->MatchMode, G->PlayerFaction, G->EnemyFaction, G->SelectedMapIndex);
                P->JumpCameraToHQ();
                if (World)
                {
                    if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->NotifyBattlePaused(false);
                        Aud->PlayUISFX(TEXT("confirm"), 0.72f);
                    }
                }
            });
            CommonMenuWidget->OnSaveMatchRequested.BindLambda([WeakGM, WeakGI](const FString& SlotName)
            {
                if (!UWW3FeatureGate::IsVisible(TEXT("SaveMatch"))) return;
                AWW3GameMode* G = WeakGM.Get();
                UWW3GameInstance* Inst = WeakGI.Get();
                if (!G || !Inst) return;
                const FString ResolvedSlot = SlotName.IsEmpty() ? TEXT("QuickSave") : SlotName;
                G->SaveBattleToSlot(ResolvedSlot);
            });
            CommonMenuWidget->OnControlProfileChanged.BindLambda([WeakGI, WeakW](int32 ProfileIdx)
            {
                if (UWW3GameInstance* Inst = WeakGI.Get())
                {
                    Inst->ControlProfileIdx = FMath::Clamp(ProfileIdx, 0, 1);
                    Inst->SaveUserSettingsToDisk();
                }
                if (UWorld* World = WeakW.Get())
                {
                    if (UWW3CommandRouterSubsystem* CmdRouter = World->GetSubsystem<UWW3CommandRouterSubsystem>())
                    {
                        CmdRouter->SetControlProfile(ProfileIdx == 1 ? EWW3ControlProfile::ModernWASD : EWW3ControlProfile::ZeroHourClassic);
                    }
                }
            });
            CommonMenuWidget->OnReturnToMainMenu.BindLambda([WeakGM, WeakPC, WeakGI, WeakW]()
            {
                if (AWW3GameMode* G = WeakGM.Get()) G->bInMainMenu = false;
                if (AWW3PlayerController* P = WeakPC.Get())
                {
                    P->bMatchPaused = false;
                    P->SetPause(false);
                }
                UWorld* World = WeakW.Get();
                if (World)
                {
                    if (UWW3MassBattleSubsystem* MassSys = World->GetSubsystem<UWW3MassBattleSubsystem>())
                    {
                        MassSys->ClearAllUnits();
                    }
                }
                if (UWW3GameInstance* Inst = WeakGI.Get())
                {
                    Inst->ResetMatchConfig();
                }
                if (World)
                {
                    UE_LOG(LogTemp, Display, TEXT("WW3_RETURN_TO_MAIN_MENU: Cleanly returning to /Game/Maps/L_MainMenu"));
                    UGameplayStatics::OpenLevel(World, TEXT("/Game/Maps/L_MainMenu"));
                }
            });
            CommonMenuWidget->OnLaunchMatch.BindLambda([WeakGM, WeakPC, WeakGI, WeakW](const FWW3MenuLaunchRequest& Req)
            {
                FName RequiredModeFeature = NAME_None;
                switch (Req.ModeIndex)
                {
                case 0: RequiredModeFeature = TEXT("Battle");    break;
                case 1: RequiredModeFeature = TEXT("TestRange"); break;
                case 2: RequiredModeFeature = TEXT("Missions");  break;
                case 3: RequiredModeFeature = TEXT("Tutorial");  break;
                default: break;
                }
                if (!UWW3FeatureGate::IsVisible(RequiredModeFeature)) return;
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                UWorld* World = WeakW.Get();
                if (!G || !P) return;

                int32 ResolvedGMMapIdx = Req.MapIndex;
                int32 PendingCuratedMapIdx = Req.MapIndex;
                FString TargetLevel;
                if (!UWW3CuratedMapConfig::ShouldUseLegacyMaps())
                {
                    TArray<FWW3CuratedMapEntry> VisibleMaps;
                    UWW3CuratedMapConfig::GetVisibleCuratedMaps(VisibleMaps);
                    if (VisibleMaps.Num() > 0)
                    {
                        PendingCuratedMapIdx = VisibleMaps.IsValidIndex(Req.MapIndex) ? Req.MapIndex : 0;
                        const FWW3CuratedMapEntry& ChosenEntry = VisibleMaps[PendingCuratedMapIdx];
                        if (!Req.LevelPath.IsEmpty())
                        {
                            TargetLevel = !ChosenEntry.LevelPath.IsEmpty() ? ChosenEntry.LevelPath : Req.LevelPath;
                        }
                        for (int32 mi = 0; mi < G->Maps.Num(); ++mi)
                        {
                            if (G->Maps[mi].Id == ChosenEntry.Id)
                            {
                                ResolvedGMMapIdx = mi;
                                break;
                            }
                        }
                    }
                }
                else if (!Req.LevelPath.IsEmpty())
                {
                    TargetLevel = Req.LevelPath;
                }

                const int32 ResolvedPlayerCountMode = UWW3FeatureGate::IsVisible(TEXT("TeamSizes")) ? Req.PlayerCountMode : 0;
                const FString CurrentWorldPkg = World
                    ? UWorld::RemovePIEPrefix(World->GetOutermost() ? World->GetOutermost()->GetName() : World->GetMapName())
                    : FString();

                if (World && !TargetLevel.IsEmpty()
                    && !TargetLevel.Equals(CurrentWorldPkg, ESearchCase::IgnoreCase)
                    && FPackageName::DoesPackageExist(TargetLevel))
                {
                    G->bInMainMenu = false;
                    P->bMatchPaused = false;
                    P->SetPause(false);
                    if (UWW3MassBattleSubsystem* MassSys = World->GetSubsystem<UWW3MassBattleSubsystem>())
                    {
                        MassSys->ClearAllUnits();
                    }
                    if (UWW3GameInstance* Inst = WeakGI.Get())
                    {
                        Inst->PendingMatch.bConfigured = true;
                        Inst->PendingMatch.ModeIndex = Req.ModeIndex;
                        Inst->PendingMatch.PlayerFaction = Req.PlayerFaction;
                        Inst->PendingMatch.EnemyFaction = Req.EnemyFaction;
                        Inst->PendingMatch.MapIndex = PendingCuratedMapIdx;
                        Inst->PendingMatch.Difficulty = FMath::Clamp(Req.Difficulty, 0, 3);
                        Inst->PendingMatch.ConditionIndex = Req.ConditionIndex;
                        Inst->PendingMatch.SeasonIndex = Req.SeasonIndex;
                        Inst->PendingMatch.PlayerCountMode = ResolvedPlayerCountMode;
                        Inst->PendingMatch.MassUnitsPerSide = Req.MassUnitsPerSide;
                        Inst->PendingMatch.MissionIndex = FMath::Clamp(Req.MissionIndex, 0, AWW3GameMode::NumScriptedMissions - 1);
                        Inst->PendingMatch.bFogOfWar = Req.bFogOfWar;
                    }
                    if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->NotifyBattlePaused(false);
                        Aud->PlayUISFX(TEXT("confirm"), 0.72f);
                    }
                    UGameplayStatics::OpenLevel(World, FName(*TargetLevel), true, TEXT("game=/Script/WW3.WW3GameMode"));
                    return;
                }

                G->bInMainMenu = false;
                P->bMatchPaused = false;
                P->SetPause(false);
                G->AIDifficulty = FMath::Clamp(Req.Difficulty, 0, 3);
                G->SelectedConditionIndex = Req.ConditionIndex;
                G->SelectedSeasonIndex = Req.SeasonIndex;
                G->SelectedPlayerCountMode = ResolvedPlayerCountMode;
                G->bFogOfWarEnabled = Req.bFogOfWar;
                G->MassUnitsPerSide = Req.MassUnitsPerSide;
                G->ActiveMissionIndex = FMath::Clamp(Req.MissionIndex, 0, AWW3GameMode::NumScriptedMissions - 1);
                EWW3MatchMode Mode = EWW3MatchMode::Battle;
                if (Req.ModeIndex == 1) Mode = EWW3MatchMode::TestRange;
                else if (Req.ModeIndex == 2) Mode = EWW3MatchMode::Mission;
                else if (Req.ModeIndex == 3) Mode = EWW3MatchMode::Tutorial;
                G->RestartMatch(Mode, Req.PlayerFaction, Req.EnemyFaction, ResolvedGMMapIdx);
                P->JumpCameraToHQ();
                if (World)
                {
                    if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->NotifyBattlePaused(false);
                        Aud->PlayUISFX(TEXT("confirm"), 0.72f);
                    }
                }
            });
            CommonMenuWidget->OnAudioChanged.BindLambda([WeakGI, WeakW](float Master, float Music, float Sfx, float Voice)
            {
                if (UWW3GameInstance* Inst = WeakGI.Get())
                {
                    Inst->MasterVolume = Master;
                    Inst->MusicVolume = Music;
                    Inst->SFXVolume = Sfx;
                    Inst->VoiceVolume = Voice;
                }
                if (UWorld* World = WeakW.Get())
                {
                    if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->MasterVolume = Master;
                        Aud->MusicVolume = Music;
                        Aud->SFXVolume = Sfx;
                        Aud->VOVolume = Voice;
                        Aud->ApplyMixVolumes();
                    }
                }
            });
            CommonMenuWidget->OnGraphicsChanged.BindLambda([WeakGI](int32 Quality, bool bShadows, bool bWeather, bool bVSync)
            {
                if (UWW3GameInstance* Inst = WeakGI.Get())
                {
                    Inst->ApplyGraphicsSettings(Quality, bShadows, bWeather, bVSync);
                }
            });
            CommonMenuWidget->OnControlsChanged.BindLambda([WeakGI, WeakPC](bool bEdgeScroll, bool bConfineMouse, bool bDeselectAfterOrder)
            {
                if (UWW3GameInstance* Inst = WeakGI.Get())
                {
                    Inst->bEdgeScrollEnabled = bEdgeScroll;
                    Inst->bConfineMouseToWindow = bConfineMouse;
                    Inst->bDeselectAfterOrder = bDeselectAfterOrder;
                }
                if (AWW3PlayerController* P = WeakPC.Get())
                {
                    FInputModeGameAndUI Mode;
                    Mode.SetLockMouseToViewportBehavior(bConfineMouse ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
                    Mode.SetHideCursorDuringCapture(false);
                    P->SetInputMode(Mode);
                }
            });
            CommonMenuWidget->AddToViewport(50);
        }
    }

    if (CommonMenuWidget && bShouldShow != bCommonMenuVisible)
    {
        bCommonMenuVisible = bShouldShow;
        if (bShouldShow)
        {
            TArray<FString> FacNames;
            for (const FName& FK : GM->FactionOrder)
            {
                const FWW3FactionDef* FD = GM->GetFaction(FK);
                FacNames.Add(FD ? FString::Printf(TEXT("[%s] %s"), *FK.ToString(), *FD->Name) : FK.ToString());
            }
            TArray<FString> MapTitles;
            for (const FWW3MapDef& MD : GM->Maps) MapTitles.Add(MD.Name);
            CommonMenuWidget->SetPauseMenuMode(true);
            CommonMenuWidget->ConfigureMenuData(GM->FactionOrder, FacNames, MapTitles, true, GM->PlayerFaction, GM->EnemyFaction, GM->SelectedMapIndex);
            if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(W->GetGameInstance()))
            {
                CommonMenuWidget->SyncSettingsState(
                    GI->MasterVolume, GI->MusicVolume, GI->SFXVolume, GI->VoiceVolume,
                    GI->QualityPreset, GI->bShadowsEnabled, GI->bWeatherFxEnabled, GI->bVSyncEnabled,
                    GI->bEdgeScrollEnabled, GI->bConfineMouseToWindow, GI->bDeselectAfterOrder);
            }
            CommonMenuWidget->SetVisibility(ESlateVisibility::Visible);
            CommonMenuWidget->ActivateWidget();
            FInputModeGameAndUI Mode;
            Mode.SetWidgetToFocus(CommonMenuWidget->TakeWidget());
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            Mode.SetHideCursorDuringCapture(false);
            PC->SetInputMode(Mode);
            PC->SetShowMouseCursor(true);
        }
        else
        {
            CommonMenuWidget->DeactivateWidget();
            CommonMenuWidget->SetVisibility(ESlateVisibility::Collapsed);
            const UWW3GameInstance* GI = Cast<UWW3GameInstance>(W->GetGameInstance());
            FInputModeGameAndUI Mode;
            Mode.SetLockMouseToViewportBehavior((GI && GI->bConfineMouseToWindow) ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
            Mode.SetHideCursorDuringCapture(false);
            PC->SetInputMode(Mode);
            PC->SetShowMouseCursor(true);
        }
    }
}

void AWW3HUD::SyncTestRangePanelWidget(bool bShouldShow)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !PC) return;

    if (bShouldShow && !TestRangePanelWidget)
    {
        TestRangePanelWidget = CreateWidget<UWW3TestRangePanelWidget>(PC, UWW3TestRangePanelWidget::StaticClass());
        if (TestRangePanelWidget)
        {
            TWeakObjectPtr<AWW3GameMode> WeakGM(GM);
            TWeakObjectPtr<AWW3PlayerController> WeakPC(PC);
            TWeakObjectPtr<AWW3HUD> WeakHUD(this);

            TestRangePanelWidget->OnSpawnRequested.BindLambda([WeakGM, WeakPC](FName Key, int32 Side, int32 Qty, bool bIsBuilding)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                const FVector& PinLoc = (Side == 0) ? G->TestRangeBlueSpawnPin : G->TestRangeRedSpawnPin;
                const FVector SpawnOrigin = !PinLoc.IsNearlyZero() ? PinLoc : P->GetCameraFocusWorld();
                const int32 N = G->TestRangeSpawnKey(Side, Key, bIsBuilding, Qty, SpawnOrigin);
                P->ShowNotice(FString::Printf(TEXT("Spawned %dx %s (%s) at %s Beacon"),
                    N, *Key.ToString(), Side == 0 ? TEXT("BLUE") : TEXT("RED"), Side == 0 ? TEXT("BLUE") : TEXT("RED")), 1.8f);
            });

            TestRangePanelWidget->OnSelectSpawnItem.BindLambda([WeakGM](FName Key, int32 Side, bool bIsBuilding)
            {
                if (AWW3GameMode* G = WeakGM.Get())
                {
                    G->TestRangePendingSpawnKey = Key;
                    G->TestRangeSpawnTeam = FMath::Clamp(Side, 0, 1);
                    G->bTestRangePendingIsBuilding = bIsBuilding;
                }
            });

            TestRangePanelWidget->OnSpawnSideChanged.BindLambda([WeakGM, WeakHUD](int32 NewSide)
            {
                if (AWW3GameMode* G = WeakGM.Get())
                {
                    G->TestRangeSpawnTeam = FMath::Clamp(NewSide, 0, 1);
                }
                if (AWW3HUD* H = WeakHUD.Get())
                {
                    H->LastTestRangeSyncRealSec = -1.f;
                }
            });

            TestRangePanelWidget->OnToggleClickMap.BindLambda([WeakGM, WeakPC](bool bEnabled)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                G->bTestRangeClickToSpawn = bEnabled;
                G->bTestRangeSettingBluePin = false;
                G->bTestRangeSettingRedPin = false;
                P->ShowNotice(bEnabled ? TEXT("CLICK MAP TO SPAWN: LMB places units | RMB issues orders | ESC exits") : TEXT("Click-to-Spawn OFF (Box-select units)"), 2.2f);
            });

            TestRangePanelWidget->OnSetSpawnPinMode.BindLambda([WeakGM, WeakPC, WeakHUD](int32 Side)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                if (Side == 0)
                {
                    const bool bNext = !G->bTestRangeSettingBluePin;
                    G->bTestRangeSettingBluePin = bNext;
                    G->bTestRangeSettingRedPin = false;
                    P->ShowNotice(bNext ? TEXT("Left-click map to place BLUE Spawn Beacon (ESC/RMB cancels)") : TEXT("BLUE Spawn Beacon placement cancelled"), 2.2f);
                }
                else
                {
                    const bool bNext = !G->bTestRangeSettingRedPin;
                    G->bTestRangeSettingRedPin = bNext;
                    G->bTestRangeSettingBluePin = false;
                    P->ShowNotice(bNext ? TEXT("Left-click map to place RED Spawn Beacon (ESC/RMB cancels)") : TEXT("RED Spawn Beacon placement cancelled"), 2.2f);
                }
                if (AWW3HUD* H = WeakHUD.Get())
                {
                    H->LastTestRangeSyncRealSec = -1.f;
                }
            });

            TestRangePanelWidget->OnSendWave.BindLambda([WeakGM, WeakPC]()
            {
                if (AWW3GameMode* G = WeakGM.Get())
                {
                    if (AWW3PlayerController* P = WeakPC.Get())
                    {
                        const FVector WaveOrigin = !G->TestRangeRedSpawnPin.IsNearlyZero()
                            ? G->TestRangeRedSpawnPin
                            : P->GetCameraFocusWorld();
                        G->TestRangeSendAttackWave(WaveOrigin);
                    }
                }
            });

            TestRangePanelWidget->OnClearSide.BindLambda([WeakGM, WeakPC](int32 Side)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                const int32 N = G->TestRangeClearTeamUnits(Side);
                P->ShowNotice(FString::Printf(TEXT("Cleared %d %s unit(s)"), N, Side == 0 ? TEXT("BLUE") : TEXT("RED")), 2.f);
            });

            TestRangePanelWidget->OnSetAIMode.BindLambda([WeakGM, WeakPC](int32 AIMode)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                const int32 Clamped = FMath::Clamp(AIMode, 0, 5);
                G->TestRangeSetAIMode(static_cast<EWW3TestRangeAI>(Clamped));
                static const TCHAR* AN[6] = { TEXT("PASSIVE"), TEXT("DEFEND ONLY"), TEXT("EASY"), TEXT("NORMAL"), TEXT("HARD"), TEXT("BRUTAL") };
                P->ShowNotice(FString::Printf(TEXT("Enemy AI -> %s"), AN[Clamped]), 2.2f);
            });

            TestRangePanelWidget->OnToggleGodFlag.BindLambda([WeakGM](FName FlagName)
            {
                AWW3GameMode* G = WeakGM.Get();
                if (!G) return;
                if (FlagName == TEXT("Invincible"))       G->bGodInvincible = !G->bGodInvincible;
                else if (FlagName == TEXT("InfAmmo"))     G->bGodInfAmmo = !G->bGodInfAmmo;
                else if (FlagName == TEXT("InstBuild"))   G->bGodInstBuild = !G->bGodInstBuild;
                else if (FlagName == TEXT("RideMissile")) G->bRideMissileArmed = !G->bRideMissileArmed;
            });

            TestRangePanelWidget->OnGodAction.BindLambda([WeakGM, WeakPC, WeakHUD](FName ActionName)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;

                if (ActionName == TEXT("MaxTech"))
                {
                    G->TestRangeMaxTech(0);
                    P->ShowNotice(TEXT("GOD MODE: Max Tech, Funds, Ranks & Powers!"), 2.5f);
                }
                else if (ActionName == TEXT("HealElite"))
                {
                    G->TestRangeHealAndElite(0);
                    P->ShowNotice(TEXT("GOD MODE: Healed & Promoted all units to Max Vet (*3)!"), 2.5f);
                }
                else if (ActionName == TEXT("DeleteSelected"))
                {
                    P->DeleteSelectedInTestRange();
                }
                else if (ActionName == TEXT("SaveSetup"))
                {
                    FString Msg;
                    G->TestRangeSaveSetup(&Msg);
                    if (!Msg.IsEmpty()) P->ShowNotice(Msg, 2.5f);
                }
                else if (ActionName == TEXT("Rematch"))
                {
                    FString Msg;
                    G->TestRangeRematch(&Msg);
                    if (!Msg.IsEmpty()) P->ShowNotice(Msg, 2.5f);
                }
                else if (ActionName == TEXT("ChangeNations"))
                {
                    G->bInMainMenu = true;
                    P->SetPause(true);
                    if (AWW3HUD* H = WeakHUD.Get())
                    {
                        H->SyncCommonMenuVisibility(true);
                        if (H->CommonMenuWidget)
                        {
                            H->CommonMenuWidget->NavigateToScreen(EWW3MenuScreen::TestRange);
                        }
                    }
                }
            });

            TestRangePanelWidget->OnSetTimeScale.BindLambda([WeakGM, WeakPC](float Scale)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                if (!G || !P) return;
                if (Scale <= 0.01f)
                {
                    P->bMatchPaused = true;
                    P->SetPause(true);
                    P->ShowNotice(TEXT("Test Range PAUSED"), 1.8f);
                }
                else
                {
                    P->bMatchPaused = false;
                    P->SetPause(false);
                    G->SetMatchTimeDilation(Scale);
                    P->ShowNotice(FString::Printf(TEXT("Battle Speed: %.2fx"), Scale), 1.8f);
                }
            });

            TestRangePanelWidget->OnSetWeatherPreset.BindLambda([WeakGM, WeakHUD](int32 PresetIdx)
            {
                if (AWW3HUD* H = WeakHUD.Get())
                {
                    H->LastTestRangeWeatherIdx = FMath::Clamp(PresetIdx, 0, 6);
                }
                if (AWW3GameMode* G = WeakGM.Get())
                {
                    G->TestRangeSetWeatherAndTime(PresetIdx);
                }
            });

            TestRangePanelWidget->AddToViewport(15);
            bTestRangePanelVisible = true;
            LastTestRangeSyncRealSec = -1.f;
        }
    }

    if (TestRangePanelWidget && bShouldShow != bTestRangePanelVisible)
    {
        bTestRangePanelVisible = bShouldShow;
        TestRangePanelWidget->SetVisibility(bShouldShow ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
        if (bShouldShow)
        {
            LastTestRangeSyncRealSec = -1.f;
        }
    }

    if (!bShouldShow || !TestRangePanelWidget) return;

    if (LastTestRangeSyncRealSec >= 0.f)
    {
        GM->TestRangeSpawnCount = FMath::Clamp(TestRangePanelWidget->GetState().BatchQty, 1, 10);
    }

    const float RealNow = static_cast<float>(W->GetRealTimeSeconds());
    const int32 SpawnSide = FMath::Clamp(GM->TestRangeSpawnTeam, 0, 1);
    const FWW3FactionDef* SpawnFac = GM->GetTeamFaction(SpawnSide);
    const FName CurFacKey = SpawnFac ? SpawnFac->Key : NAME_None;
    const bool bNeedSync = (LastTestRangeSyncRealSec < 0.f)
        || (RealNow - LastTestRangeSyncRealSec >= 0.2f)
        || (LastTestRangeSyncedSpawnTeam != SpawnSide)
        || (LastTestRangeSyncedFaction != CurFacKey);
    if (!bNeedSync) return;

    LastTestRangeSyncRealSec = RealNow;
    LastTestRangeSyncedSpawnTeam = SpawnSide;
    LastTestRangeSyncedFaction = CurFacKey;

    FWW3TestRangePanelState State;
    for (AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && !E->IsBuilding())
        {
            if (E->Team == 0) ++State.BlueCount;
            else if (E->Team == 1) ++State.RedCount;
        }
    }

    const FWW3FactionDef* BF = GM->GetTeamFaction(0);
    const FWW3FactionDef* RF = GM->GetTeamFaction(1);
    State.BlueNationName = BF ? BF->Name : GM->PlayerFaction.ToString();
    State.RedNationName = RF ? RF->Name : GM->EnemyFaction.ToString();
    State.SpawnSide = SpawnSide;
    State.BatchQty = FMath::Clamp(GM->TestRangeSpawnCount, 1, 10);
    State.bClickMap = GM->bTestRangeClickToSpawn;
    State.PendingSpawnKey = GM->TestRangePendingSpawnKey;
    State.bPendingIsBuilding = GM->bTestRangePendingIsBuilding;
    State.bSettingBluePin = GM->bTestRangeSettingBluePin;
    State.bSettingRedPin = GM->bTestRangeSettingRedPin;
    State.AIMode = FMath::Clamp(static_cast<int32>(GM->TestRangeAIMode), 0, 5);
    State.bInvincible = GM->bGodInvincible;
    State.bInfAmmo = GM->bGodInfAmmo;
    State.bInstBuild = GM->bGodInstBuild;
    State.bRideMissile = GM->bRideMissileArmed;
    State.bPaused = PC->bMatchPaused;
    State.SpeedScale = GM->MatchSpeedScale;
    State.ActiveWeatherIdx = LastTestRangeWeatherIdx;
    const FWW3MapDef* CurMap = GM->GetCurrentMap();
    State.bHasWater = CurMap ? CurMap->bHasWater : false;

    if (SpawnFac)
    {
        State.Roster.Reserve(SpawnFac->Units.Num() + SpawnFac->Buildings.Num());
        for (const TPair<FName, FWW3EntityDef>& Pair : SpawnFac->Units)
        {
            if (!Pair.Value.bAllowedInBattle) continue;
            FWW3TestRangeSpawnItem Item;
            Item.Key = Pair.Key;
            Item.DisplayName = Pair.Value.Name.IsEmpty() ? Pair.Key.ToString() : Pair.Value.Name;
            Item.Cost = Pair.Value.CostFunds;
            Item.bIsBuilding = false;

            const FString KeyL = Pair.Key.ToString().ToLower();
            const FString ClsL = Pair.Value.Cls.ToString().ToLower();
            if (KeyL == TEXT("super_tank") || KeyL == TEXT("overlord") || KeyL == TEXT("carrier")
                || KeyL == TEXT("cleric") || KeyL == TEXT("hero")
                || (!SpawnFac->HeroUnitKey.IsNone() && Pair.Key == SpawnFac->HeroUnitKey)
                || Pair.Value.bForceCommander || Pair.Value.bLeader)
            {
                Item.Category = EWW3TestRangeCategory::SuperHeavy;
            }
            else if (Pair.Value.Category == EWW3Category::Infantry)
            {
                Item.Category = EWW3TestRangeCategory::Infantry;
            }
            else if (Pair.Value.Category == EWW3Category::Aircraft || ClsL == TEXT("drone") || KeyL == TEXT("drone"))
            {
                Item.Category = EWW3TestRangeCategory::Air;
            }
            else if (Pair.Value.Category == EWW3Category::Naval)
            {
                Item.Category = EWW3TestRangeCategory::Naval;
            }
            else
            {
                Item.Category = EWW3TestRangeCategory::Armor;
            }
            State.Roster.Add(MoveTemp(Item));
        }

        for (const TPair<FName, FWW3EntityDef>& Pair : SpawnFac->Buildings)
        {
            if (!Pair.Value.bAllowedInBattle) continue;
            FWW3TestRangeSpawnItem Item;
            Item.Key = Pair.Key;
            Item.DisplayName = Pair.Value.Name.IsEmpty() ? Pair.Key.ToString() : Pair.Value.Name;
            Item.Cost = Pair.Value.CostFunds;
            Item.Category = EWW3TestRangeCategory::Buildings;
            Item.bIsBuilding = true;
            State.Roster.Add(MoveTemp(Item));
        }

        State.Roster.Sort([](const FWW3TestRangeSpawnItem& A, const FWW3TestRangeSpawnItem& B)
        {
            if (A.Category != B.Category) return static_cast<uint8>(A.Category) < static_cast<uint8>(B.Category);
            if (A.Cost != B.Cost) return A.Cost < B.Cost;
            const int32 NameCmp = A.DisplayName.Compare(B.DisplayName, ESearchCase::IgnoreCase);
            if (NameCmp != 0) return NameCmp < 0;
            return A.Key.LexicalLess(B.Key);
        });
    }

    TestRangePanelWidget->SyncState(State);

    const FName WidgetSelKey = TestRangePanelWidget->GetSelectedSpawnKey();
    const bool bWidgetSelBld = TestRangePanelWidget->IsSelectedSpawnBuilding();
    if (!WidgetSelKey.IsNone() && (WidgetSelKey != LastTestRangeWidgetSelectedKey || bWidgetSelBld != bLastTestRangeWidgetSelectedBld))
    {
        LastTestRangeWidgetSelectedKey = WidgetSelKey;
        bLastTestRangeWidgetSelectedBld = bWidgetSelBld;
        GM->TestRangePendingSpawnKey = WidgetSelKey;
        GM->bTestRangePendingIsBuilding = bWidgetSelBld;
    }
}

bool AWW3HUD::IsPointOverTestRangePanel() const
{
    if (!TestRangePanelWidget || !bTestRangePanelVisible) return false;
    const ESlateVisibility Vis = TestRangePanelWidget->GetVisibility();
    if (Vis == ESlateVisibility::Collapsed || Vis == ESlateVisibility::Hidden) return false;
    if (!FSlateApplication::IsInitialized()) return false;
    const TSharedPtr<SWidget> RootSlate = TestRangePanelWidget->GetCachedWidget();
    if (!RootSlate.IsValid()) return false;
    const FVector2D CursorDesktop = FSlateApplication::Get().GetCursorPos();
    const FWidgetPath Path = FSlateApplication::Get().LocateWindowUnderMouse(
        CursorDesktop, FSlateApplication::Get().GetInteractiveTopLevelWindows(), false);
    return Path.IsValid() && Path.ContainsWidget(RootSlate.Get());
}

void AWW3HUD::RegisterClickRect(float X, float Y, float W, float H, FName Action, int32 Param, const FVector& WorldTarget, FName Payload)
{
    FClickableRect R;
    R.Pos = FVector2D(X, Y);
    R.Size = FVector2D(W, H);
    R.Action = Action;
    R.Param = Param;
    R.WorldTarget = WorldTarget;
    R.Payload = Payload;
    ClickRects.Add(R);
}

void AWW3HUD::RegisterPanelBlocker(float X, float Y, float W, float H)
{
    if (W <= 0.f || H <= 0.f) return;
    PanelBlockerRects.Emplace(FVector2D(X, Y), FVector2D(X + W, Y + H));
}

bool AWW3HUD::IsPointOverHUD(const FVector2D& ScreenPos) const
{
    if (IsPointOverTestRangePanel())
    {
        return true;
    }
    for (const FBox2D& Rect : PanelBlockerRects)
    {
        if (ScreenPos.X >= Rect.Min.X && ScreenPos.X <= Rect.Max.X &&
            ScreenPos.Y >= Rect.Min.Y && ScreenPos.Y <= Rect.Max.Y)
        {
            return true;
        }
    }
    for (const FClickableRect& R : ClickRects)
    {
        if (ScreenPos.X >= R.Pos.X && ScreenPos.X <= R.Pos.X + R.Size.X &&
            ScreenPos.Y >= R.Pos.Y && ScreenPos.Y <= R.Pos.Y + R.Size.Y)
        {
            return true;
        }
    }
    return false;
}

bool AWW3HUD::HandleRightClick(const FVector2D& ScreenPos)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return false;

    for (int32 i = ClickRects.Num() - 1; i >= 0; --i)
    {
        const FClickableRect& R = ClickRects[i];
        if (ScreenPos.X >= R.Pos.X && ScreenPos.X <= R.Pos.X + R.Size.X &&
            ScreenPos.Y >= R.Pos.Y && ScreenPos.Y <= R.Pos.Y + R.Size.Y)
        {
            if (R.Action == TEXT("ProdQueueCancel"))
            {
                if (AWW3Entity* SelBld = PC->GetPrimarySelectedBuilding())
                {
                    if (GM->CancelQueuedUnit(SelBld, R.Param))
                    {
                        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                        {
                            Aud->PlayUISFX(TEXT("click"), 0.55f);
                        }
                        PC->ShowNotice(TEXT("Cancelled queued unit (100% refunded)"), 1.8f);
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

bool AWW3HUD::HandleLeftClick(const FVector2D& ScreenPos)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return false;

    UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr;

    for (int32 i = ClickRects.Num() - 1; i >= 0; --i)
    {
        const FClickableRect& R = ClickRects[i];
        if (ScreenPos.X >= R.Pos.X && ScreenPos.X <= R.Pos.X + R.Size.X &&
            ScreenPos.Y >= R.Pos.Y && ScreenPos.Y <= R.Pos.Y + R.Size.Y)
        {
            if (Aud) Aud->PlayUISFX(TEXT("click"), 0.55f);

            if (R.Action == TEXT("Slot"))             PC->TriggerSlot(R.Param);
            else if (R.Action == TEXT("DigIn"))       PC->OrderSelectedDigIn();
            else if (R.Action == TEXT("Retreat"))     PC->RetreatSelectedUnits();
            else if (R.Action == TEXT("Stop"))        PC->StopSelectedUnits();
            else if (R.Action == TEXT("Scatter"))     PC->ScatterSelectedUnits();
            else if (R.Action == TEXT("Leader"))      PC->ActivateLeaderAbility();
            else if (R.Action == TEXT("GenPower"))    PC->BeginGeneralPowerTargeting();
            else if (R.Action == TEXT("Superweapon")) PC->BeginSuperweaponTargeting();
            else if (R.Action == TEXT("Supply"))      PC->ToggleSupplyOverlay();
            else if (R.Action == TEXT("JumpHQ"))      PC->JumpCameraToHQ();
            else if (R.Action == TEXT("IdleDozer"))   PC->JumpCameraToIdleDozer();
            else if (R.Action == TEXT("NorthCam"))    PC->ResetCameraNorth();
            else if (R.Action == TEXT("BuildTab"))    CommandGridTab = FMath::Clamp(R.Param, 0, 2);
            else if (R.Action == TEXT("PingAlert"))
            {
                if (GM->TacticalAlerts.Num() > 0 && !GM->TacticalAlerts[0].WorldLoc.IsNearlyZero())
                {
                    PC->JumpCameraToWorld(GM->TacticalAlerts[0].WorldLoc);
                }
                else
                {
                    PC->PingAttackAtCursor();
                }
            }
            else if (R.Action == TEXT("ToggleScoreboard")) bForceShowScoreboard = !bForceShowScoreboard;
            else if (R.Action == TEXT("ToggleTelemetry"))  bTelemetryOverlayVisible = !bTelemetryOverlayVisible;
            else if (R.Action == TEXT("ControlGroup")) PC->HandleNumberKey(R.Param);
            else if (R.Action == TEXT("JumpAlert"))   PC->JumpCameraToWorld(R.WorldTarget);
            else if (R.Action == TEXT("GenView"))     PC->ToggleGeneralsView();
            else if (R.Action == TEXT("Vision"))      PC->CycleVisionMode();
            else if (R.Action == TEXT("PhotoMode"))   PC->TogglePhotoMode();
            else if (R.Action == TEXT("PhotoFilter")) PC->CyclePhotoFilter();
            else if (R.Action == TEXT("PhotoSnap"))   PC->TakePhotoCapture();
            else if (R.Action == TEXT("DoctrineToggle"))  PC->ToggleDoctrinePanel();
            else if (R.Action == TEXT("AutoBuildToggle")) PC->ToggleAutoBuildPanel();
            else if (R.Action == TEXT("ToolsToggle"))     bShowExtraToolsRow = !bShowExtraToolsRow;
            else if (R.Action == TEXT("MatchPause"))  PC->ToggleMatchPause();
            else if (R.Action == TEXT("SoundtrackPrev"))  { if (Aud) Aud->SoundtrackPrevTrack(); }
            else if (R.Action == TEXT("SoundtrackPlay"))  { if (Aud) Aud->SoundtrackTogglePlayPause(); }
            else if (R.Action == TEXT("SoundtrackNext"))  { if (Aud) Aud->SoundtrackNextTrack(); }
            else if (R.Action == TEXT("SoundtrackMode"))  { if (Aud) { Aud->CycleSoundtrackMode(); PC->ShowNotice(FString::Printf(TEXT("Soundtrack style: %s"), *Aud->GetModeDisplayLabel()), 2.f); } }
            else if (R.Action == TEXT("SoundtrackYT"))    { if (Aud) Aud->ToggleYouTubeVideoOverlay(); }
            else if (R.Action == TEXT("ProdQueueCancel"))
            {
                if (AWW3Entity* SelBld = PC->GetPrimarySelectedBuilding())
                {
                    if (GM->CancelQueuedUnit(SelBld, R.Param))
                    {
                        PC->ShowNotice(TEXT("Cancelled queued unit (100% refunded)"), 1.8f);
                    }
                }
            }
            else if (R.Action == TEXT("VictoryTab"))      { VictoryTabIdx = FMath::Clamp(R.Param, 0, 3); }
            else if (R.Action == TEXT("ExitRide"))    PC->ExitRideMissile();
            else if (R.Action == TEXT("ViewLaunchSilo"))
            {
                if (PC->bRidingMissile)
                {
                    PC->ExitRideMissile();
                }
                const FVector SiloDest = !R.WorldTarget.IsNearlyZero() ? R.WorldTarget : GM->LastLaunchSiloLoc;
                PC->JumpCameraToWorld(SiloDest);
                PC->ShowNotice(TEXT("VIEWING MISSILE LAUNCH SILO"), 2.0f);
            }
            else if (R.Action == TEXT("RideLaunchMissile"))
            {
                GM->bRideMissileArmed = true;
                if (!GM->ActiveRideMissile.IsValid() && W)
                {
                    AWW3ProjectileActor* BestMissile = nullptr;
                    for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It)
                    {
                        AWW3ProjectileActor* P = *It;
                        if (!IsValid(P)) continue;
                        const EWW3OrdnanceKind Kind = P->GetOrdnanceKind();
                        if (Kind == EWW3OrdnanceKind::BallisticStrike || Kind == EWW3OrdnanceKind::CruiseMissile)
                        {
                            BestMissile = P;
                            break;
                        }
                    }
                    if (BestMissile)
                    {
                        GM->ActiveRideMissile = BestMissile;
                    }
                    else if (!GM->LastLaunchSiloLoc.IsNearlyZero())
                    {
                        // Pre-launch 1.25s telegraph window: jump to silo pit so player watches blast doors open before Ride-Cam locks on!
                        PC->JumpCameraToWorld(GM->LastLaunchSiloLoc);
                    }
                }
                PC->ShowNotice(TEXT("RIDE MISSILE CAM ARMED — [ESC] to exit"), 2.4f);
            }
            else if (R.Action == TEXT("PopSmoke"))    PC->OrderSelectedPopSmoke();
            else if (R.Action == TEXT("GuardArea"))   PC->BeginGuardAreaTargeting();
            else if (R.Action == TEXT("AttackMove"))  PC->BeginAttackMoveTargeting();
            else if (R.Action == TEXT("ForceFire"))   PC->BeginForceFireTargeting();
            else if (R.Action == TEXT("ToggleProfile")) PC->ToggleControlProfile();
            else if (R.Action == TEXT("ToggleMouseScheme"))
            {
                if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(W->GetGameInstance()))
                {
                    GI->MouseScheme = (GI->MouseScheme == 0) ? 1 : 0;
                    PC->ShowNotice(GI->MouseScheme == 1 ? TEXT("Mouse Scheme: Classic Left-Click Orders") : TEXT("Mouse Scheme: Right-Click Orders (Default)"), 2.4f);
                }
            }
            else if (R.Action == TEXT("Airborne"))    PC->BeginAirborneTargeting();
            else if (R.Action == TEXT("AreaRepair"))  PC->BeginAreaRepairTargeting();
            else if (R.Action == TEXT("BunkerBuster")) PC->BeginBunkerBusterTargeting();
            else if (R.Action == TEXT("NationPower")) PC->BeginNationPowerTargeting();
            else if (R.Action == TEXT("BlocSig"))     PC->BeginBlocSignatureTargeting();
            else if (R.Action == TEXT("SellBld"))     PC->SellSelectedBuilding();
            else if (R.Action == TEXT("RepairBld"))   PC->ToggleRepairSelectedBuilding();
            else if (R.Action == TEXT("Stance"))      PC->SetSelectedStance(static_cast<EWW3TacticalStance>(R.Param));
            else if (R.Action == TEXT("Revetment"))   PC->DeployRevetmentAtSelection(static_cast<EWW3RevetmentKind>(R.Param));
            else if (R.Action == TEXT("VehKit"))      PC->BuyKitForSelected(static_cast<EWW3VehicleKit>(R.Param));
            else if (R.Action == TEXT("InfKit"))
            {
                const EWW3InfantryKit Kit = static_cast<EWW3InfantryKit>(R.Param);
                FString Msg;
                int32 Bought = 0;
                for (const TWeakObjectPtr<AWW3Entity>& WeakE : PC->Selected)
                {
                    if (AWW3Entity* U = WeakE.Get(); U && U->IsAlive() && U->Team == PC->PlayerTeam && U->Def.Category == EWW3Category::Infantry)
                    {
                        if (GM->TryBuyInfantryKit(U, Kit, &Msg)) ++Bought;
                    }
                }
                if (Bought == 0)
                {
                    if (AWW3Entity* Prim = PC->GetPrimarySelectedEntity(); Prim && Prim->IsAlive() && Prim->Team == PC->PlayerTeam && Prim->Def.Category == EWW3Category::Infantry)
                    {
                        if (GM->TryBuyInfantryKit(Prim, Kit, &Msg)) ++Bought;
                    }
                }
                PC->ShowNotice(Bought > 0 ? FString::Printf(TEXT("Equipped infantry refit on %d squad(s)"), Bought) : (Msg.IsEmpty() ? TEXT("Select infantry squad for $120 refit") : Msg), 2.5f);
            }
            else if (R.Action == TEXT("RoofTurret"))  PC->BuyRoofTurretForSelected(static_cast<EWW3RoofTurret>(R.Param));
            else if (R.Action == TEXT("ToggleHelp"))  { WW3ToggleInGameHelp(); return true; }
            else if (R.Action == TEXT("HelpPage"))    { WW3SetInGameHelpPage(R.Param); return true; }
            else if (R.Action == TEXT("HelpStep"))    { WW3StepInGameHelpPage(R.Param); return true; }
            else if (R.Action == TEXT("HelpClose"))   { WW3SetInGameHelpOpen(false); return true; }
            else if (R.Action == TEXT("TechTier"))    { FString M; GM->TryUnlockTechTier(PC->PlayerTeam, R.Param, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("TechFork"))    { FString M; GM->TryUnlockTechFork(PC->PlayerTeam, R.Param != 0, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("BlocUpgrade")) { FString M; GM->TryUnlockBlocUpgrade(PC->PlayerTeam, R.Payload, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("BlocDoc"))     { FString M; GM->TryUnlockBlocDoctrine(PC->PlayerTeam, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("Posture"))     { FString M; GM->TrySetStrategicPosture(PC->PlayerTeam, static_cast<EWW3StrategicPosture>(R.Param), &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("BattlePlan"))  { FString M; GM->TrySelectBattlePlan(PC->PlayerTeam, static_cast<EWW3BattlePlan>(R.Param), &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("HighStakes"))  { FString M; GM->TryExecuteHighStakesOrder(PC->PlayerTeam, R.Param, PC->GetPrimarySelectedBuilding(), &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("BlocEcon"))    { FString M; GM->TryBuyBlocEconomy(PC->PlayerTeam, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("UpgradeTown"))
            {
                const int32 TownId = R.Payload.IsNone() ? R.Param : FCString::Atoi(*R.Payload.ToString());
                if (GM->TryUpgradeTown(PC->PlayerTeam, TownId))
                {
                    PC->ShowNotice(TEXT("Town development started!"), 2.5f);
                }
                else
                {
                    PC->ShowNotice(TEXT("Cannot develop town (need ownership & funds)"), 2.5f);
                }
            }
            else if (R.Action == TEXT("CommanderPerk"))
            {
                const int32 RawId = R.Payload.IsNone() ? R.Param : FCString::Atoi(*R.Payload.ToString());
                const EWW3CommanderPerkId PerkId = static_cast<EWW3CommanderPerkId>(RawId);
                const FVector TargetLoc = PC->GetCameraFocusWorld();
                if (GM->TryUnlockOrActivateCommanderPerk(PC->PlayerTeam, PerkId, TargetLoc))
                {
                    if (const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>())
                    {
                        if (const FWW3CommanderPerkDef* PDef = TechSys->FindPerkDef(PerkId))
                        {
                            PC->ShowNotice(FString::Printf(TEXT("COMMANDER PERK: %s"), *PDef->DisplayName), 2.8f);
                        }
                    }
                }
                else
                {
                    PC->ShowNotice(TEXT("Perk locked (need GP/Tech Tier) or recharging"), 2.4f);
                }
            }
            else if (R.Action == TEXT("AutoBuildDelta"))
            {
                static const FName Keys[6] = { TEXT("inf"), TEXT("at"), TEXT("tank"), TEXT("arty"), TEXT("aa"), TEXT("heli") };
                const int32 KIdx = FMath::Abs(R.Param) - 1;
                if (KIdx >= 0 && KIdx < 6) GM->SetAutoBuildTarget(PC->PlayerTeam, Keys[KIdx], R.Param > 0 ? 1 : -1);
            }
            else if (R.Action == TEXT("TRGod"))
            {
                if (R.Param == 0) GM->bGodInvincible = !GM->bGodInvincible;
                else if (R.Param == 1) GM->bGodInfAmmo = !GM->bGodInfAmmo;
                else if (R.Param == 2) GM->bGodInstBuild = !GM->bGodInstBuild;
                else if (R.Param == 3) GM->bRideMissileArmed = !GM->bRideMissileArmed;
            }
            else if (R.Action == TEXT("TRMaxTech"))   { GM->TestRangeMaxTech(PC->PlayerTeam); PC->ShowNotice(TEXT("GOD MODE: Max Tech, Funds, Ranks & Powers!"), 2.5f); }
            else if (R.Action == TEXT("TRHeal"))      { GM->TestRangeHealAndElite(PC->PlayerTeam); PC->ShowNotice(TEXT("GOD MODE: Healed & Promoted all units to Max Vet (*3)!"), 2.5f); }
            else if (R.Action == TEXT("TRSpawn"))     { GM->TestRangeSpawnWave(R.Param, PC->GetCameraFocusWorld()); PC->ShowNotice(R.Param == 0 ? TEXT("Spawned Blue Wave at camera") : TEXT("Spawned Red Wave at camera"), 2.f); }
            else if (R.Action == TEXT("TRSpeed"))
            {
                const float Spds[5] = { 0.0f, 0.25f, 1.0f, 2.0f, 4.0f };
                if (R.Param >= 0 && R.Param < 5)
                {
                    if (R.Param == 0) { PC->bMatchPaused = true; PC->SetPause(true); PC->ShowNotice(TEXT("Test Range PAUSED"), 1.8f); }
                    else { PC->bMatchPaused = false; PC->SetPause(false); GM->SetMatchTimeDilation(Spds[R.Param]); PC->ShowNotice(FString::Printf(TEXT("Battle Speed: %.2fx"), Spds[R.Param]), 1.8f); }
                }
            }
            else if (R.Action == TEXT("TRTab"))
            {
                if (IsDevUIEnabled() || UWW3FeatureGate::IsVisible(TEXT("TestRangePanel")))
                {
                    int32 ClampedTab = FMath::Clamp(R.Param, 0, 3);
                    if (!IsDevUIEnabled() && ClampedTab == 1) ClampedTab = 0;
                    GM->TestRangeTab = ClampedTab;
                }
            }
            else if (R.Action == TEXT("TRCmdSide"))   { PC->SetCommandSide(R.Param); }
            else if (R.Action == TEXT("TRDualToggle")){ if (IsDevUIEnabled()) { GM->bTestRangeControlBoth = !GM->bTestRangeControlBoth; PC->ShowNotice(GM->bTestRangeControlBoth ? TEXT("AUTO-SWITCH SIDE: ON (Click any Blue or Red unit to command it!)") : TEXT("AUTO-SWITCH SIDE: OFF (Use F1 to switch sides)"), 2.5f); } }
            else if (R.Action == TEXT("TRStage"))     { PC->ToggleStageFreeze(); }
            else if (R.Action == TEXT("TRAutoOrbit")) { if (IsDevUIEnabled()) { GM->bTestRangeAutoOrbit = !GM->bTestRangeAutoOrbit; PC->ShowNotice(GM->bTestRangeAutoOrbit ? TEXT("CINEMATIC AUTO-ORBIT: ON") : TEXT("CINEMATIC AUTO-ORBIT: OFF"), 2.f); } }
            else if (R.Action == TEXT("TRPreset"))    { if (IsDevUIEnabled()) { GM->TestRangeSpawnPreset(R.Param, PC->GetCameraFocusWorld()); } }
            else if (R.Action == TEXT("TRForceClash")){ if (IsDevUIEnabled()) { GM->TestRangeForceClash(PC->GetCameraFocusWorld()); } }
            else if (R.Action == TEXT("TRBarrageShow")){ if (IsDevUIEnabled()) { GM->TestRangeTriggerBarrageShow(PC->GetCameraFocusWorld()); PC->ShowNotice(TEXT("CINEMATIC BARRAGE SHOW LAUNCHED!"), 2.5f); } }
            else if (R.Action == TEXT("TRClearAll"))  { if (IsDevUIEnabled()) { const int32 N = GM->TestRangeClearTeamUnits(0) + GM->TestRangeClearTeamUnits(1); PC->ClearSelection(); PC->ShowNotice(FString::Printf(TEXT("Cleared all %d mobile units from battlefield"), N), 2.f); } }
            else if (R.Action == TEXT("TRSide"))      { GM->TestRangeSpawnTeam = FMath::Clamp(R.Param, 0, 1); }
            else if (R.Action == TEXT("TRCount"))     { GM->TestRangeSpawnCount = FMath::Clamp(R.Param, 1, 10); }
            else if (R.Action == TEXT("TRClickMode")) { GM->bTestRangeClickToSpawn = !GM->bTestRangeClickToSpawn; GM->bTestRangeSettingBluePin = false; GM->bTestRangeSettingRedPin = false; PC->ShowNotice(GM->bTestRangeClickToSpawn ? TEXT("CLICK MAP TO SPAWN: LMB places units | RMB issues orders | ESC exits") : TEXT("Spawn Mode: At Spawn Beacon"), 2.2f); }
            else if (R.Action == TEXT("TRSpawnKey"))
            {
                static const FName Keys[20] = {
                    TEXT("inf"), TEXT("at"), TEXT("spy"), TEXT("leader"),
                    TEXT("tank"), TEXT("super_tank"), TEXT("arty"), TEXT("aa"),
                    TEXT("drone_carrier"), TEXT("ew"), TEXT("idome"), TEXT("dozer"),
                    TEXT("heli"), TEXT("jet"), TEXT("gunship"), TEXT("airlift"),
                    TEXT("carrier"), TEXT("sub"), TEXT("ship"), TEXT("fort")
                };
                if (R.Param >= 0 && R.Param < 20)
                {
                    const bool bIsBld = (R.Param == 19);
                    GM->TestRangePendingSpawnKey = Keys[R.Param];
                    GM->bTestRangePendingIsBuilding = bIsBld;
                    if (GM->bTestRangeClickToSpawn)
                    {
                        PC->ShowNotice(FString::Printf(TEXT("Armed %dx %s (%s) — Left-click map to spawn"), GM->TestRangeSpawnCount, *Keys[R.Param].ToString(), GM->TestRangeSpawnTeam == 0 ? TEXT("BLUE") : TEXT("RED")), 2.5f);
                    }
                    else
                    {
                        const FVector& PinLoc = (GM->TestRangeSpawnTeam == 0) ? GM->TestRangeBlueSpawnPin : GM->TestRangeRedSpawnPin;
                        const FVector SpawnOrigin = !PinLoc.IsNearlyZero() ? PinLoc : PC->GetCameraFocusWorld();
                        const int32 N = GM->TestRangeSpawnKey(GM->TestRangeSpawnTeam, Keys[R.Param], bIsBld, GM->TestRangeSpawnCount, SpawnOrigin);
                        PC->ShowNotice(FString::Printf(TEXT("Spawned %dx %s (%s)"), N, *Keys[R.Param].ToString(), GM->TestRangeSpawnTeam == 0 ? TEXT("BLUE") : TEXT("RED")), 1.8f);
                    }
                }
            }
            else if (R.Action == TEXT("TRSendWave"))  { GM->TestRangeSendAttackWave(!GM->TestRangeRedSpawnPin.IsNearlyZero() ? GM->TestRangeRedSpawnPin : PC->GetCameraFocusWorld()); }
            else if (R.Action == TEXT("TROutpost"))   { GM->TestRangeSpawnEnemyOutpost(PC->GetCameraFocusWorld()); PC->ShowNotice(TEXT("Spawned Red Target Outpost at camera"), 2.f); }
            else if (R.Action == TEXT("TRClear"))     { const int32 N = GM->TestRangeClearTeamUnits(R.Param); PC->ShowNotice(FString::Printf(TEXT("Cleared %d %s unit(s)"), N, R.Param == 0 ? TEXT("BLUE") : TEXT("RED")), 2.f); }
            else if (R.Action == TEXT("TRAI"))        { GM->TestRangeSetAIMode(static_cast<EWW3TestRangeAI>(R.Param)); static const TCHAR* AN[6] = { TEXT("PASSIVE"), TEXT("DEFEND ONLY"), TEXT("EASY"), TEXT("NORMAL"), TEXT("HARD"), TEXT("BRUTAL") }; PC->ShowNotice(FString::Printf(TEXT("Enemy AI -> %s"), AN[FMath::Clamp(R.Param, 0, 5)]), 2.2f); }
            else if (R.Action == TEXT("TRDeleteSel")) { PC->DeleteSelectedInTestRange(); }
            else if (R.Action == TEXT("TRSaveSetup")) { FString M; GM->TestRangeSaveSetup(&M); PC->ShowNotice(M, 2.5f); }
            else if (R.Action == TEXT("TRRematch"))   { FString M; GM->TestRangeRematch(&M); PC->ShowNotice(M, 2.5f); }
            else if (R.Action == TEXT("TRNation"))    { GM->TestRangeCycleNation(R.Param); PC->JumpCameraToHQ(); }
            else if (R.Action == TEXT("TRWxPreset"))  { GM->TestRangeSetWeatherAndTime(R.Param); }
            else if (R.Action == TEXT("TRWeather"))   { GM->TestRangeCycleWeather(); }
            else if (R.Action == TEXT("TRSupers"))    { GM->TestRangeSpawnSuperUnits(PC->PlayerTeam, PC->GetCameraFocusWorld()); PC->ShowNotice(TEXT("Spawned Tier-3 Super-Units (Dreadnought, Drone Carrier, Iron Dome, EW, Gunship)!"), 3.f); }
            else if (R.Action == TEXT("TRNaval"))     { GM->TestRangeSpawnNavalAndSpecial(PC->PlayerTeam, PC->GetCameraFocusWorld()); PC->ShowNotice(TEXT("Spawned Carrier, Sub, Destroyer, Airlift & Infiltrator Spy!"), 3.f); return true; }
            if (R.Action == TEXT("SpyJob"))           { PC->SetSelectedSpyJob(static_cast<EWW3SpyJob>(R.Param)); return true; }
            if (R.Action == TEXT("UnitSpecial"))      { PC->BeginUnitSpecialTargeting(); return true; }
            else if (R.Action == TEXT("Unload"))      { PC->UnloadSelectedContainer(); }
            else if (R.Action == TEXT("BuildTunnel")) { PC->BeginBuildPlacement(TEXT("tunnel")); }
            else if (R.Action == TEXT("BuildFort"))   { PC->BeginBuildPlacement(TEXT("fort")); }
            else if (R.Action == TEXT("EncyToggle"))  { PC->ToggleEncyclopediaPanel(); }
            else if (R.Action == TEXT("MedalsToggle")){ PC->ToggleMedalsProfilePanel(); }
            else if (R.Action == TEXT("EditorToggle")){ PC->ToggleMapEditor(); }
            else if (R.Action == TEXT("QuickSave"))   { PC->QuickSaveBattle(); }
            else if (R.Action == TEXT("QuickLoad"))   { PC->QuickLoadBattle(); }
            else if (R.Action == TEXT("TutShowMe"))   { PC->JumpCameraToWorld(GM->GetTutorialTargetWorld()); }
            else if (R.Action == TEXT("TutSkip"))     { GM->SkipTutorialStep(); }
            else if (R.Action == TEXT("TutExit"))     { GM->MatchMode = EWW3MatchMode::Battle; PC->ShowNotice(TEXT("Exited Tutorial — Skirmish Battle active"), 2.f); }
            else if (R.Action == TEXT("EncyFac"))     { if (GM->FactionOrder.Num() > 0) { PC->EncyFactionIdx = (PC->EncyFactionIdx + R.Param + GM->FactionOrder.Num()) % GM->FactionOrder.Num(); PC->EncyItemIdx = 0; } }
            else if (R.Action == TEXT("EncyCat"))     { PC->EncyCategory = R.Param; PC->EncyItemIdx = 0; }
            else if (R.Action == TEXT("EncyItem"))    { PC->EncyItemIdx = FMath::Max(0, PC->EncyItemIdx + R.Param); }
            else if (R.Action == TEXT("EncyVoice"))
            {
                if (GM->FactionOrder.IsValidIndex(PC->EncyFactionIdx) && Aud)
                {
                    Aud->PlayFactionVO(GM->FactionOrder[PC->EncyFactionIdx], TEXT("select"), 0.92f);
                }
            }
            else if (R.Action == TEXT("ProfColor"))   { GM->PlayerProfile.ColorIndex = R.Param; GM->SavePlayerProfile(); }
            else if (R.Action == TEXT("ProfEmblem"))  { GM->PlayerProfile.EmblemIndex = (GM->PlayerProfile.EmblemIndex + R.Param + 11) % 11; GM->SavePlayerProfile(); }
            else if (R.Action == TEXT("EdBrush"))     { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { GM->EditorBrush = static_cast<EWW3EditorBrush>(R.Param); } }
            else if (R.Action == TEXT("EdSym"))       { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { GM->EditorSymmetry = (GM->EditorSymmetry + 1) % 3; } }
            else if (R.Action == TEXT("EdBiome"))     { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { GM->EditorBiome = (GM->EditorBiome + 1) % 3; GM->SelectedSeasonIndex = (GM->EditorBiome == 2 ? 3 : 0); } }
            else if (R.Action == TEXT("EdFairPlay"))  { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { FString Rep; GM->RunEditorFairPlayCheck(Rep); PC->ShowNotice(Rep, 4.f); } }
            else if (R.Action == TEXT("EdSave"))      { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { FString M; GM->SaveCustomMap(TEXT("MyCustomBattlefield"), &M); PC->ShowNotice(M, 3.f); } }
            else if (R.Action == TEXT("EdLoad"))      { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { FString M; GM->LoadCustomMap(TEXT("MyCustomBattlefield"), &M); PC->ShowNotice(M, 3.f); } }
            else if (R.Action == TEXT("EdPlay"))      { if (UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) { GM->PlayCustomMapNow(); } }
            else if (R.Action == TEXT("Upgrade"))
            {
                FString Why;
                if (GM->TryResearchUpgrade(PC->PlayerTeam, R.Param, &Why)) PC->ShowNotice(Why, 2.5f);
                else if (!Why.IsEmpty()) PC->ShowNotice(Why, 2.f);
                return true;
            }
            if (R.Action == TEXT("MenuToggle"))  { PC->ToggleMainMenu(); MenuSubPage = 0; return true; }
            if (R.Action == TEXT("ReturnToMainMenu"))
            {
                GM->bInMainMenu = false;
                PC->bMatchPaused = false;
                PC->SetPause(false);
                if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
                {
                    MassSys->ClearAllUnits();
                }
                if (UWW3GameInstance* GI = Cast<UWW3GameInstance>(W->GetGameInstance()))
                {
                    GI->ResetMatchConfig();
                }
                UGameplayStatics::OpenLevel(W, TEXT("/Game/Maps/L_MainMenu"));
            }
            else if (R.Action == TEXT("MenuResume"))
            {
                GM->bInMainMenu = false;
                PC->SetPause(PC->bMatchPaused);
                if (Aud) Aud->NotifyBattlePaused(PC->bMatchPaused);
                PC->JumpCameraToHQ();
            }
            else if (R.Action == TEXT("MenuSetup"))   { MenuSubPage = 1; }
            else if (R.Action == TEXT("MenuSettings")){ MenuSubPage = 2; }
            else if (R.Action == TEXT("MenuBack"))    { MenuSubPage = 0; }
            else if (R.Action == TEXT("StartBattle"))
            {
                GM->bInMainMenu = false;
                GM->RestartMatch(EWW3MatchMode::Battle, GM->PlayerFaction, GM->EnemyFaction, GM->SelectedMapIndex);
                PC->JumpCameraToHQ();
                if (Aud) Aud->PlayUISFX(TEXT("confirm"), 0.7f);
            }
            else if (R.Action == TEXT("StartTestRange"))
            {
                GM->bInMainMenu = false;
                GM->RestartMatch(EWW3MatchMode::TestRange, GM->PlayerFaction, GM->EnemyFaction, GM->SelectedMapIndex);
                PC->JumpCameraToHQ();
                if (Aud) Aud->PlayUISFX(TEXT("confirm"), 0.7f);
            }
            else if (R.Action == TEXT("PickPlayerFac") && GM->FactionOrder.IsValidIndex(R.Param))
            {
                GM->PlayerFaction = GM->FactionOrder[R.Param];
            }
            else if (R.Action == TEXT("PickEnemyFac") && GM->FactionOrder.IsValidIndex(R.Param))
            {
                GM->EnemyFaction = GM->FactionOrder[R.Param];
            }
            else if (R.Action == TEXT("NextMap") && GM->Maps.Num() > 0)
            {
                GM->SelectedMapIndex = (GM->SelectedMapIndex + FMath::Max(1, R.Param)) % GM->Maps.Num();
            }
            else if (R.Action == TEXT("PrevMap") && GM->Maps.Num() > 0)
            {
                GM->SelectedMapIndex = (GM->SelectedMapIndex - FMath::Max(1, R.Param) + GM->Maps.Num()) % GM->Maps.Num();
            }
            else if (R.Action == TEXT("SetDiff"))
            {
                GM->AIDifficulty = FMath::Clamp(R.Param, 0, 3);
                return true;
            }
            if (R.Action == TEXT("VolBar") && Aud)
            {
                const float Ratio = FMath::Clamp((ScreenPos.X - R.Pos.X) / FMath::Max(1.f, R.Size.X), 0.f, 1.f);
                switch (R.Param)
                {
                case 0: Aud->MasterVolume = Ratio; break;
                case 1: Aud->MusicVolume = Ratio; break;
                case 2: Aud->SFXVolume = Ratio; break;
                case 3: Aud->VOVolume = Ratio; break;
                case 4: Aud->AmbienceVolume = Ratio; break;
                default: break;
                }
                Aud->ApplyMixVolumes();
                return true;
            }
            if (R.Action == TEXT("SetGfx"))
            {
                if (UGameUserSettings* GUS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
                {
                    const int32 Lv = FMath::Clamp(R.Param, 1, 3);
                    GUS->SetOverallScalabilityLevel(Lv);
                    GUS->ApplySettings(false);
                }
            }
            else if (R.Action == TEXT("ToggleFoW"))
            {
                if (UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>())
                {
                    FoW->bFogDisabled = !FoW->bFogDisabled;
                    if (FoW->bFogDisabled) FoW->ResetFog(true);
                }
            }
            return true;
        }
    }

    FVector MiniWorld;
    if (!GM->bInMainMenu && FWW3CohHudDraw::CircularMinimapToWorld(ActiveCohLayout, Minimap.WorldExtentUU, ScreenPos, MiniWorld))
    {
        PC->JumpCameraToWorld(MiniWorld);
        return true;
    }

    return GM->bInMainMenu;
}

bool AWW3HUD::HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const
{
    return FWW3CohHudDraw::CircularMinimapToWorld(ActiveCohLayout, Minimap.WorldExtentUU, ScreenPos, OutWorld);
}

void AWW3HUD::DrawSupplyLineOverlay()
{
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!Terr || !PC || !Canvas) return;

    const float ViewW = Canvas->ClipX;
    const float ViewH = Canvas->ClipY;
    auto ClipSegmentToViewport = [ViewW, ViewH](FVector2D& A, FVector2D& B) -> bool
    {
        float T0 = 0.f, T1 = 1.f;
        const float DX = B.X - A.X;
        const float DY = B.Y - A.Y;
        const float P[4] = { -DX, DX, -DY, DY };
        const float Q[4] = { A.X, ViewW - A.X, A.Y, ViewH - A.Y };
        for (int32 k = 0; k < 4; ++k)
        {
            if (FMath::IsNearlyZero(P[k]))
            {
                if (Q[k] < 0.f) return false;
            }
            else
            {
                const float R = Q[k] / P[k];
                if (P[k] < 0.f) { if (R > T1) return false; if (R > T0) T0 = R; }
                else            { if (R < T0) return false; if (R < T1) T1 = R; }
            }
        }
        if (T1 <= T0) return false;
        const FVector2D OrigA = A;
        A = FVector2D(OrigA.X + T0 * DX, OrigA.Y + T0 * DY);
        B = FVector2D(OrigA.X + T1 * DX, OrigA.Y + T1 * DY);
        return true;
    };

    const TArray<FWW3SupplyNode>& Nodes = Terr->GetRoadNodes();
    for (int32 i = 0; i < Nodes.Num(); ++i)
    {
        for (int32 Nb : Nodes[i].Neighbors)
        {
            if (Nb <= i || !Nodes.IsValidIndex(Nb)) continue;
            const FVector PA = Project(Nodes[i].Location + FVector(0, 0, 25.f));
            const FVector PB = Project(Nodes[Nb].Location + FVector(0, 0, 25.f));
            // Strictly skip behind-camera or near-plane blowup projections
            if (PA.Z <= 0.01f || PB.Z <= 0.01f) continue;
            if (!FMath::IsFinite(PA.X) || !FMath::IsFinite(PA.Y) || !FMath::IsFinite(PB.X) || !FMath::IsFinite(PB.Y)) continue;
            if (FMath::Abs(PA.X) > ViewW * 4.f || FMath::Abs(PA.Y) > ViewH * 4.f ||
                FMath::Abs(PB.X) > ViewW * 4.f || FMath::Abs(PB.Y) > ViewH * 4.f) continue;

            FVector2D SA(PA.X, PA.Y);
            FVector2D SB(PB.X, PB.Y);
            if (!ClipSegmentToViewport(SA, SB)) continue;

            const bool bCut = Terr->IsEdgeCutByCrater(i, Nb);
            const bool bPly = Terr->IsNodeSuppliedForTeam(PC->PlayerTeam, i) && Terr->IsNodeSuppliedForTeam(PC->PlayerTeam, Nb);
            const bool bEne = Terr->IsNodeSuppliedForTeam(1 - PC->PlayerTeam, i) && Terr->IsNodeSuppliedForTeam(1 - PC->PlayerTeam, Nb);

            // Subtle, thin translucent tactical dashed blue/amber corridors (never an edge-to-edge neon laser)
            FLinearColor C(0.68f, 0.64f, 0.52f, 0.22f);
            if (bCut)      C = FLinearColor(0.94f, 0.58f, 0.22f, 0.34f);
            else if (bPly) C = FLinearColor(0.32f, 0.76f, 0.94f, 0.28f);
            else if (bEne) C = FLinearColor(0.90f, 0.34f, 0.28f, 0.26f);

            const float Len = FVector2D::Distance(SA, SB);
            if (Len < 4.f) continue;
            const FVector2D Dir = (SB - SA) / Len;
            constexpr float DashLen = 14.f;
            constexpr float GapLen = 10.f;
            for (float D = 0.f; D < Len; D += (DashLen + GapLen))
            {
                const float D1 = FMath::Min(D + DashLen, Len);
                const FVector2D P0 = SA + Dir * D;
                const FVector2D P1 = SA + Dir * D1;
                DrawLine(P0.X, P0.Y, P1.X, P1.Y, C, 1.4f);
            }
        }
    }
}

void AWW3HUD::DrawCapturableBadges()
{
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!Terr || !PC) return;

    for (const FWW3CapturableRecord& Site : Terr->GetCapturables())
    {
        if (Site.bDestroyed) continue;
        const FVector Proj = Project(Site.Location + FVector(0, 0, 500.f));
        if (Proj.Z <= 0.f || Proj.X < 20.f || Proj.X > Canvas->ClipX - 20.f || Proj.Y < ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W + 10.f || Proj.Y > ActiveCohLayout.BottomBarRect.Y - 12.f) continue;

        FLinearColor Col(0.94f, 0.84f, 0.42f, 0.98f);
        if (Site.OwnerTeam == PC->PlayerTeam) Col = FLinearColor(0.24f, 0.95f, 0.44f, 0.98f);
        else if (Site.OwnerTeam >= 0)         Col = FLinearColor(0.96f, 0.28f, 0.22f, 0.98f);

        const float WBox = 114.f, HBox = Site.CaptureProgress > 0.01f ? 28.f : 22.f;
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, Proj.X - WBox * 0.5f, Proj.Y - 14.f, WBox, HBox,
            FLinearColor(0.04f, 0.055f, 0.07f, 0.86f), FLinearColor(0.26f, 0.30f, 0.34f, 0.8f), Col, false);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Site.DisplayName.ToUpper(), Proj.X, Proj.Y - 10.f, Col, 0.68f, false, true);

        if (Site.CaptureProgress > 0.01f)
        {
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, Proj.X - WBox * 0.5f + 5.f, Proj.Y + 6.f, WBox - 10.f, 4.f,
                Site.CaptureProgress, FLinearColor(1.f, 0.82f, 0.20f, 1.f), FLinearColor(0.08f, 0.09f, 0.10f, 0.9f), 5);
        }
    }
}

void AWW3HUD::DrawTownBadges()
{
    UWorld* W = GetWorld();
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!TownSys || !PC || !Canvas) return;

    for (const FWW3TownRecord& Town : TownSys->GetTowns())
    {
        const FVector Proj = Project(Town.Location + FVector(0.f, 0.f, 580.f));
        if (Proj.Z <= 0.f || Proj.X < 20.f || Proj.X > Canvas->ClipX - 20.f || Proj.Y < ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W + 10.f || Proj.Y > ActiveCohLayout.BottomBarRect.Y - 16.f) continue;

        FLinearColor Col(0.94f, 0.84f, 0.42f, 0.98f);
        if (Town.bRazed)                            Col = FLinearColor(0.55f, 0.55f, 0.58f, 0.95f);
        else if (Town.OwnerTeam == PC->PlayerTeam)  Col = FLinearColor(0.24f, 0.95f, 0.44f, 0.98f);
        else if (Town.OwnerTeam >= 0)               Col = FLinearColor(0.96f, 0.28f, 0.22f, 0.98f);

        FString TierTag = TEXT("[T1 OUTPOST]");
        if (Town.bRazed || Town.Tier == EWW3TownTier::None)      TierTag = TEXT("[RAZED]");
        else if (Town.Tier == EWW3TownTier::LogisticsTown)       TierTag = TEXT("[T2 TOWN]");
        else if (Town.Tier == EWW3TownTier::RegionalHub)         TierTag = TEXT("[T3 HUB]");

        const FString IncStr = (!Town.bRazed && Town.OwnerTeam >= 0)
            ? FString::Printf(TEXT("+$%.0f/s"), Town.IncomePerSec)
            : (Town.bRazed ? TEXT("$0/s") : FString::Printf(TEXT("$%.0f/s"), Town.IncomePerSec));

        const bool bShowCap = (Town.CapturingTeam >= 0 && Town.CaptureProgress > 0.01f && Town.CaptureProgress < 0.999f);
        const bool bHasBar = Town.bUpgrading || bShowCap;
        const float WBox = 152.f;
        const float HBox = bHasBar ? 44.f : 34.f;
        const float TopY = Proj.Y - HBox * 0.5f;
        const FLinearColor BorderAcc = (SelectedTownId == Town.TownId) ? FLinearColor(1.0f, 0.92f, 0.34f, 1.f) : Col;

        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, Proj.X - WBox * 0.5f, TopY, WBox, HBox,
            FLinearColor(0.035f, 0.05f, 0.07f, 0.88f), BorderAcc, BorderAcc, SelectedTownId == Town.TownId);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Town.DisplayName.Left(16).ToUpper(), Proj.X, TopY + 3.f, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), 0.64f, false, true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%s  %s"), *TierTag, *IncStr), Proj.X, TopY + 17.f, Col, 0.60f, false, true);

        if (Town.bUpgrading)
        {
            const float UpgProg = FMath::Clamp(1.f - (Town.UpgradeRemainingSec / FMath::Max(0.1f, Town.UpgradeTotalSec)), 0.f, 1.f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, Proj.X - WBox * 0.5f + 6.f, TopY + 33.f, WBox - 12.f, 5.f,
                UpgProg, FLinearColor(0.32f, 0.88f, 0.98f, 1.f), FLinearColor(0.08f, 0.09f, 0.11f, 0.9f), 6);
        }
        else if (bShowCap)
        {
            const FLinearColor CapCol = (Town.CapturingTeam == PC->PlayerTeam) ? FLinearColor(0.28f, 0.94f, 0.48f, 1.f) : FLinearColor(0.98f, 0.32f, 0.22f, 1.f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, Proj.X - WBox * 0.5f + 6.f, TopY + 33.f, WBox - 12.f, 5.f,
                Town.CaptureProgress, CapCol, FLinearColor(0.08f, 0.09f, 0.11f, 0.9f), 5);
        }
    }
}

void AWW3HUD::DrawUnitBars()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3FogOfWarSubsystem* FoW = W ? W->GetSubsystem<UWW3FogOfWarSubsystem>() : nullptr;
    if (!GM || !PC) return;

    const float TopClipY = ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W + 8.f;
    const float BotClipY = ActiveCohLayout.BottomBarRect.Y - 8.f;

    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(E->GetActorLocation())) continue;

        const FVector Anchor(E->GetActorLocation().X, E->GetActorLocation().Y, E->GetTopZ() + 28.f);
        const FVector Proj = Project(Anchor);
        if (Proj.Z <= 0.f || Proj.X < -60.f || Proj.X > Canvas->ClipX + 60.f || Proj.Y < TopClipY || Proj.Y > BotClipY) continue;

        const bool bFriendly = (E->Team == PC->PlayerTeam);
        const bool bIsHero = E->Def.bLeader || E->Def.IsForceCommanderUnit();

        FString RoleGlyph = TEXT("I");
        if (bIsHero) RoleGlyph = TEXT("H");
        else if (E->IsBuilding()) RoleGlyph = TEXT("B");
        else if (E->Def.Key == TEXT("arty") || E->Def.Key == TEXT("mortar") || E->Def.Key == TEXT("mlrs")) RoleGlyph = TEXT("R");
        else if (E->Def.Category == EWW3Category::Vehicle)
        {
            const FString KLow = E->Def.Key.ToString().ToLower();
            const bool bLightOrRecon =
                KLow == TEXT("jeep") || KLow == TEXT("recon") || KLow == TEXT("apc") ||
                KLow == TEXT("dozer") || KLow == TEXT("harv") || KLow == TEXT("ammot") ||
                KLow == TEXT("truck") || KLow == TEXT("ew") || KLow == TEXT("aa") ||
                KLow.Contains(TEXT("humvee")) || KLow.Contains(TEXT("hilux")) ||
                KLow.Contains(TEXT("lav")) || KLow.Contains(TEXT("btr"));
            RoleGlyph = bLightOrRecon ? TEXT("L") : TEXT("A");
        }
        else if (E->Def.Category == EWW3Category::Aircraft) RoleGlyph = TEXT("F");
        else if (E->Def.Category == EWW3Category::Naval) RoleGlyph = TEXT("N");

        const int32 EffVet = ResolveEffectiveVetRank(E->VetRank, E->KillCount);
        const int32 HpPips = (E->Def.Category == EWW3Category::Infantry && !bIsHero) ? 4
            : (E->IsBuilding() ? 5 : (E->Def.Category == EWW3Category::Vehicle ? 3 : 4));
        const bool bPinned = !E->IsBuilding() && E->IsPinned();
        const bool bSuppressed = !E->IsBuilding() && E->IsSuppressed();
        const float SubRatio = E->IsBuilding() ? (E->bConstructed ? 1.f : E->BuildProgress) : E->GetMoraleRatio();

        FLinearColor CustomCol(0.f, 0.f, 0.f, 0.f);
        if (E->IsBuilding())
        {
            CustomCol = bFriendly ? FLinearColor(0.24f, 0.46f, 0.72f, 0.96f) : FLinearColor(0.76f, 0.24f, 0.20f, 0.96f);
        }

        // Constant-screen-size CoH squad badge (shield with role + rank chevrons + thin health pips)
        FWW3CohHudDraw::DrawCoHSquadBadge(
            Canvas, Proj.X, Proj.Y,
            bFriendly, bIsHero, E->IsBuilding(),
            RoleGlyph, E->IsBuilding() ? 0 : EffVet,
            E->GetHealthRatio(), HpPips,
            SubRatio, bSuppressed, bPinned,
            E->bSelected, CustomCol);

        // CoH directional cover shield icon tucked cleanly to the left of infantry squad badges
        if (!E->IsBuilding() && E->Def.Category == EWW3Category::Infantry)
        {
            EWW3CombatCoverState EffCover = E->CoverState;
            if (EffCover == EWW3CombatCoverState::Exposed && E->CurrentCover != EWW3CoverLevel::None)
            {
                EffCover = WW3CombatConst::ToCombatCoverState(E->CurrentCover);
            }
            const bool bUnderFire = bSuppressed || bPinned || E->Suppression > 0.08f ||
                (E->GetAttackTarget() != nullptr) || (E->GetHealthRatio() < 0.96f);
            const float ShieldOffset = bIsHero ? 26.f : 24.f;
            FWW3CohHudDraw::DrawCoverShieldIcon(Canvas, Proj.X - ShieldOffset - 7.f, Proj.Y - 15.f, 13.f, EffCover, bUnderFire);
        }
        else if (E->CurrentCover != EWW3CoverLevel::None && !E->IsBuilding())
        {
            const float ShieldOffset = 25.f;
            FWW3CohHudDraw::DrawCoverShieldIcon(Canvas, Proj.X - ShieldOffset - 7.f, Proj.Y - 15.f, 12.f,
                WW3CombatConst::ToCombatCoverState(E->CurrentCover), false);
        }

        // Crisp amber CoH repair-wrench icon next to damaged friendly vehicles (HP < 75%, matching ref6!)
        if (bFriendly && !E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle && E->GetHealthRatio() < 0.75f)
        {
            const float WrenchPulse = (E->GetHealthRatio() < 0.42f)
                ? (0.5f + 0.5f * FMath::Sin(GM->MatchTime * 5.2f))
                : 0.15f;
            const float WrenchX = Proj.X + (bIsHero ? 36.f : 34.f);
            const float WrenchY = Proj.Y - 10.f;
            FWW3CohHudDraw::DrawRepairWrenchIcon(Canvas, WrenchX, WrenchY, 14.f, WrenchPulse);
        }

        // Bold CoH suppression / pinned alert badge + crimson shield lifted cleanly above the squad NATO shield
        const EWW3SuppressionState SupSt = E->GetSuppressionState();
        bool bHasAboveTag = false;
        if (!E->IsBuilding() && SupSt != EWW3SuppressionState::None)
        {
            const float BadgeS = ActiveCohLayout.Scale;
            FWW3CohHudDraw::DrawSuppressionAlertBadge(Canvas, Proj.X, Proj.Y - (EffVet > 0 ? 52.f : 44.f) - 14.f * BadgeS, SupSt, 1.0f, true, 1.0f);
            bHasAboveTag = true;
        }
        else if (!E->IsBuilding() && E->Def.Category == EWW3Category::Vehicle && E->VehicleCritsMask != 0)
        {
            // Bold CoH red-orange (#FF453A) 2px-outlined vehicle critical status callout above damaged armor
            FString CritLbl;
            if (E->HasVehicleCrit(EWW3VehicleCritType::Immobilized))
            {
                CritLbl = TEXT("Immobilized");
            }
            else if (E->HasVehicleCrit(EWW3VehicleCritType::MainGunDestroyed))
            {
                CritLbl = TEXT("Main Gun Destroyed");
            }
            else if (E->HasVehicleCrit(EWW3VehicleCritType::EngineDamaged))
            {
                CritLbl = TEXT("Engine Damaged");
            }
            else if (E->HasVehicleCrit(EWW3VehicleCritType::DriverKilled))
            {
                CritLbl = TEXT("Driver Killed");
            }
            if (!CritLbl.IsEmpty())
            {
                const FLinearColor CritCol = FLinearColor::FromSRGBColor(FColor(0xFF, 0x45, 0x3A, 255));
                const float TagY = Proj.Y - (EffVet > 0 ? 38.f : 31.f);
                FWW3CohHudDraw::DrawOutlinedText(Canvas, CritLbl, Proj.X, TagY, CritCol, 0.86f, false, true, 2.0f);
                bHasAboveTag = true;
            }
        }
        (void)bHasAboveTag;
    }
}

int32 AWW3HUD::ComputeLiveDefconLevel(const AWW3GameMode* GM, const AWW3PlayerController* PC, int32 CurTechTier,
                                      int32& OutHostileMissiles, int32& OutCombinedCasualties) const
{
    OutHostileMissiles = 0;
    OutCombinedCasualties = 0;
    if (!GM || !PC) return 5;

    const FWW3TeamState* PlyT = GM->GetTeamConst(PC->PlayerTeam);
    const FWW3TeamState* EneT = GM->GetTeamConst(1 - PC->PlayerTeam);

    int32 BallisticAirborne = 0;
    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        if (M.bHostile) ++OutHostileMissiles;
        if (M.bBallistic) ++BallisticAirborne;
    }
    const int32 AirborneCount = CachedAirborneMissiles.Num();

    const int32 PlySum = PlyT ? (PlyT->Kills + PlyT->Losses) : 0;
    const int32 EneSum = EneT ? (EneT->Kills + EneT->Losses) : 0;
    OutCombinedCasualties = FMath::Max(PlySum, EneSum);

    const float PlySWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const float EneSWPct = GM->SuperweaponChargeRatio(1 - PC->PlayerTeam);
    const float MaxSWPct = FMath::Max(PlySWPct, EneSWPct);
    const bool bAnySWReady = GM->CanFireSuperweapon(PC->PlayerTeam) || GM->CanFireSuperweapon(1 - PC->PlayerTeam);

    const bool bPowerEscalation =
        (PlyT && (PlyT->GeneralPowerCooldown > 0.f || PlyT->BunkerBusterCooldown > 0.f || PlyT->BlocSignatureCooldown > 0.f)) ||
        (EneT && (EneT->GeneralPowerCooldown > 0.f || EneT->BunkerBusterCooldown > 0.f || EneT->BlocSignatureCooldown > 0.f));

    const int32 ActiveAlerts = GM->TacticalAlerts.Num();
    const float MatchSec = GM->MatchTime;

    // DEFCON 1: Critical strike / nuclear threshold
    if (bAnySWReady || BallisticAirborne > 0 || OutHostileMissiles >= 2 || AirborneCount >= 4 ||
        (MaxSWPct >= 0.95f && OutCombinedCasualties >= 20))
    {
        return 1;
    }
    // DEFCON 2: Missile / General Power escalation
    if (AirborneCount >= 1 || bPowerEscalation || MaxSWPct >= 0.75f || OutCombinedCasualties >= 45 || CurTechTier >= 3)
    {
        return 2;
    }
    // DEFCON 3: Heavy combat / theater escalation
    if (OutCombinedCasualties >= 18 || ActiveAlerts >= 3 || MatchSec >= 240.f || MaxSWPct >= 0.40f || CurTechTier >= 2)
    {
        return 3;
    }
    // DEFCON 4: Skirmish / initial contact
    if (OutCombinedCasualties >= 3 || ActiveAlerts >= 1 || MatchSec >= 90.f)
    {
        return 4;
    }
    // DEFCON 5: Calm opening readiness
    return 5;
}

int32 AWW3HUD::ClassifyUnitTacticalRole(const FWW3EntityDef& Def)
{
    // 0=INF, 1=ARM, 2=ARTY, 3=AIR, 4=NAV, 5=SUP (zero heap allocations)
    if (Def.Category == EWW3Category::Aircraft) return 3;
    if (Def.Category == EWW3Category::Naval)    return 4;

    static const FName KeyDozer(TEXT("dozer"));
    static const FName KeyEng(TEXT("eng"));
    static const FName KeyHarv(TEXT("harv"));
    static const FName KeyAmmot(TEXT("ammot"));
    static const FName KeySupply(TEXT("supply"));
    static const FName KeyTruck(TEXT("truck"));
    static const FName KeyEW(TEXT("ew"));
    static const FName KeyRadar(TEXT("radar"));
    static const FName KeyMedic(TEXT("medic"));

    if (Def.bEWJammer || Def.bNoAttack ||
        Def.Key == KeyDozer || Def.Key == KeyEng || Def.Key == KeyHarv ||
        Def.Key == KeyAmmot || Def.Key == KeySupply || Def.Key == KeyTruck ||
        Def.Key == KeyEW || Def.Key == KeyRadar || Def.Key == KeyMedic ||
        Def.Name.Contains(TEXT("Dozer"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Engineer"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Supply"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Ammo"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Harv"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Jammer"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Radar"), ESearchCase::IgnoreCase))
    {
        return 5;
    }

    static const FName KeyArty(TEXT("arty"));
    static const FName KeyMlrs(TEXT("mlrs"));
    static const FName KeySpg(TEXT("spg"));
    static const FName KeyHowitzer(TEXT("howitzer"));
    static const FName KeyMortar(TEXT("mortar"));
    static const FName KeyScud(TEXT("scud"));
    static const FName KeyHimars(TEXT("himars"));

    if (Def.Key == KeyArty || Def.Key == KeyMlrs || Def.Key == KeySpg ||
        Def.Key == KeyHowitzer || Def.Key == KeyMortar || Def.Key == KeyScud || Def.Key == KeyHimars ||
        Def.Cls == KeyArty || Def.Cls == KeyMlrs ||
        Def.Name.Contains(TEXT("Artillery"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("MLRS"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Howitzer"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Mortar"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("SPG"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("HIMARS"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("Grad"), ESearchCase::IgnoreCase) ||
        Def.Name.Contains(TEXT("TOS-"), ESearchCase::IgnoreCase) ||
        (Def.Category == EWW3Category::Vehicle && Def.Weapon.Range >= 340.f && Def.Weapon.AntiAir == 0))
    {
        return 2;
    }

    if (Def.Category == EWW3Category::Vehicle)
    {
        return 1;
    }

    return 0;
}

AWW3Entity* AWW3HUD::ResolvePrimaryDisplayEntity(const AWW3PlayerController* PC)
{
    if (!PC) return nullptr;

    // CoH military display priority for multi-select:
    // MBT / Heavy Tank > IFV / APC > Infantry Squad > Recon / Jeep / Technical > Artillery / Support > Building
    auto ScoreEntity = [&](const AWW3Entity* E) -> float
    {
        if (!E || !E->IsAlive()) return -1e9f;

        float Score = (E->Team == PC->PlayerTeam) ? 10000.f : 0.f;
        const FString KeyL = E->Def.Key.ToString().ToLower();
        const FString NameL = E->Def.Name.ToLower();
        const FString Combined = KeyL + TEXT(" ") + NameL;

        if (E->IsBuilding())
        {
            Score += 100.f;
        }
        else if (E->Def.Category == EWW3Category::Vehicle)
        {
            const bool bIsLightRecon =
                KeyL == TEXT("jeep") || KeyL == TEXT("recon") || KeyL == TEXT("aa") || KeyL == TEXT("ew") ||
                Combined.Contains(TEXT("humvee")) || Combined.Contains(TEXT("hmmwv")) || Combined.Contains(TEXT("m1151")) ||
                Combined.Contains(TEXT("hilux")) || Combined.Contains(TEXT("dshk")) || Combined.Contains(TEXT("zu-23")) ||
                Combined.Contains(TEXT("zu23")) || Combined.Contains(TEXT("technical")) || Combined.Contains(TEXT("recon patrol")) ||
                Combined.Contains(TEXT("scout")) || Combined.Contains(TEXT("buggy"));

            const bool bIsSupportVeh =
                E->Def.bNoAttack || KeyL == TEXT("dozer") || KeyL == TEXT("harv") ||
                KeyL == TEXT("ammot") || KeyL == TEXT("truck") || KeyL == TEXT("supply") ||
                Combined.Contains(TEXT("dozer")) || Combined.Contains(TEXT("harv")) || Combined.Contains(TEXT("supply"));

            const bool bIsArtyVeh =
                KeyL == TEXT("arty") || KeyL == TEXT("mlrs") || KeyL == TEXT("spg") || KeyL == TEXT("mortar") ||
                KeyL == TEXT("scud") || KeyL == TEXT("himars") ||
                Combined.Contains(TEXT("artillery")) || Combined.Contains(TEXT("mlrs")) ||
                Combined.Contains(TEXT("howitzer")) || Combined.Contains(TEXT("himars")) || Combined.Contains(TEXT("grad"));

            const bool bIsIfvApc =
                KeyL == TEXT("ifv") || KeyL == TEXT("apc") || KeyL == TEXT("raidlead") ||
                Combined.Contains(TEXT("bradley")) || Combined.Contains(TEXT("m2a3")) || Combined.Contains(TEXT("m2a2")) ||
                Combined.Contains(TEXT("lav")) || Combined.Contains(TEXT("stryker")) ||
                Combined.Contains(TEXT("bmp")) || Combined.Contains(TEXT("btr"));

            const bool bIsMbt =
                !bIsLightRecon && !bIsSupportVeh && !bIsArtyVeh && !bIsIfvApc &&
                (KeyL == TEXT("tank") || KeyL == TEXT("super_tank") ||
                 Combined.Contains(TEXT("abrams")) || Combined.Contains(TEXT("m1a2")) || Combined.Contains(TEXT("m1a1")) ||
                 Combined.Contains(TEXT("t-72")) || Combined.Contains(TEXT("t72")) || Combined.Contains(TEXT("t-80")) ||
                 Combined.Contains(TEXT("t-90")) || Combined.Contains(TEXT("t-55")) || Combined.Contains(TEXT("t55")) ||
                 Combined.Contains(TEXT("t-62")) || Combined.Contains(TEXT("karrar")) || Combined.Contains(TEXT("zulfiqar")) ||
                 Combined.Contains(TEXT("leopard")) || Combined.Contains(TEXT("merkava")) || Combined.Contains(TEXT("mbt")) ||
                 Combined.Contains(TEXT("tank")));

            if (bIsMbt)               Score += 600.f;
            else if (bIsIfvApc)       Score += 500.f;
            else if (bIsLightRecon)   Score += 300.f;
            else if (bIsArtyVeh)      Score += 220.f;
            else if (bIsSupportVeh)   Score += 160.f;
            else                      Score += 350.f;
        }
        else if (E->Def.Category == EWW3Category::Infantry)
        {
            const bool bCombatInf = !E->Def.bNoAttack && E->Def.Weapon.Damage > 0.f && !E->Def.bSpy;
            Score += bCombatInf ? 400.f : 260.f;
        }
        else if (E->Def.Category == EWW3Category::Aircraft || E->Def.Category == EWW3Category::Naval)
        {
            Score += 240.f;
        }
        else
        {
            Score += 180.f;
        }

        // Tie-breaker: prefer higher-cost, heavier combat units within the same class
        Score += FMath::Clamp(static_cast<float>(E->Def.CostFunds) * 0.02f, 0.f, 60.f);
        Score += FMath::Clamp(E->MaxHealth * 0.004f, 0.f, 25.f);
        Score += E->GetHealthRatio() * 2.f;
        return Score;
    };

    AWW3Entity* Best = nullptr;
    float BestScore = -1e9f;
    for (const TWeakObjectPtr<AWW3Entity>& WeakE : PC->Selected)
    {
        if (AWW3Entity* E = WeakE.Get())
        {
            if (!E->IsAlive()) continue;
            const float S = ScoreEntity(E);
            if (!Best || S > BestScore)
            {
                Best = E;
                BestScore = S;
            }
        }
    }
    return Best ? Best : PC->GetPrimarySelectedEntity();
}

FString AWW3HUD::ClassifyArmorDisplayLabel(const AWW3Entity* E)
{
    if (!E) return TEXT("LT");

    const FString KeyL = E->Def.Key.ToString().ToLower();
    const FString NameL = E->Def.Name.ToLower();
    const FString Combined = KeyL + TEXT(" ") + NameL;

    if (E->IsBuilding())
    {
        const bool bHeavyBld =
            KeyL == TEXT("hq") || KeyL == TEXT("fort") || KeyL == TEXT("uplink") || KeyL == TEXT("factory") ||
            E->Def.bMountainFortress || E->MaxHealth >= 1400.f ||
            Combined.Contains(TEXT("fortress")) || Combined.Contains(TEXT("bunker")) || Combined.Contains(TEXT("command"));
        return bHeavyBld ? TEXT("HVY") : TEXT("MED");
    }

    if (E->Def.Category == EWW3Category::Infantry || E->Def.Category == EWW3Category::Aircraft)
    {
        return TEXT("LT");
    }

    if (E->Def.Category == EWW3Category::Naval)
    {
        if (KeyL == TEXT("carrier") || KeyL == TEXT("ship") || E->Def.bAircraftCarrier) return TEXT("HVY");
        if (KeyL == TEXT("sub") || E->Def.bSubmarine) return TEXT("MED");
        return TEXT("LT");
    }

    // Vehicle classification:
    // HVY ONLY for MBTs / SuperTanks; MED for IFVs / APCs / Artillery; LT for Humvees / Technicals / Jeeps / Drones
    if (KeyL == TEXT("jeep") || KeyL == TEXT("recon") || KeyL == TEXT("truck") || KeyL == TEXT("harv") ||
        KeyL == TEXT("ammot") || KeyL == TEXT("supply") || KeyL == TEXT("ew") || KeyL == TEXT("drone") ||
        KeyL == TEXT("fpvt") || KeyL == TEXT("fpv") ||
        Combined.Contains(TEXT("humvee")) || Combined.Contains(TEXT("hmmwv")) || Combined.Contains(TEXT("m1151")) ||
        Combined.Contains(TEXT("hilux")) || Combined.Contains(TEXT("dshk")) || Combined.Contains(TEXT("zu-23")) ||
        Combined.Contains(TEXT("zu23")) || Combined.Contains(TEXT("technical")) || Combined.Contains(TEXT("recon patrol")) ||
        Combined.Contains(TEXT("drone")) || Combined.Contains(TEXT("scout")) || Combined.Contains(TEXT("buggy")))
    {
        return TEXT("LT");
    }

    if (KeyL == TEXT("tank") || KeyL == TEXT("super_tank") ||
        Combined.Contains(TEXT("abrams")) || Combined.Contains(TEXT("m1a2")) || Combined.Contains(TEXT("m1a1")) ||
        Combined.Contains(TEXT("t-72")) || Combined.Contains(TEXT("t72")) || Combined.Contains(TEXT("t-80")) ||
        Combined.Contains(TEXT("t-90")) || Combined.Contains(TEXT("t-55")) || Combined.Contains(TEXT("t55")) ||
        Combined.Contains(TEXT("t-62")) || Combined.Contains(TEXT("karrar")) || Combined.Contains(TEXT("zulfiqar")) ||
        Combined.Contains(TEXT("leopard")) || Combined.Contains(TEXT("merkava")) || Combined.Contains(TEXT("challenger")) ||
        Combined.Contains(TEXT("mbt")) || Combined.Contains(TEXT("tank")))
    {
        return TEXT("HVY");
    }

    if (KeyL == TEXT("ifv") || KeyL == TEXT("apc") || KeyL == TEXT("arty") || KeyL == TEXT("mlrs") ||
        KeyL == TEXT("spg") || KeyL == TEXT("aa") || KeyL == TEXT("dozer") || KeyL == TEXT("raidlead") ||
        KeyL == TEXT("idome") ||
        Combined.Contains(TEXT("bradley")) || Combined.Contains(TEXT("m2a3")) || Combined.Contains(TEXT("m2a2")) ||
        Combined.Contains(TEXT("lav")) || Combined.Contains(TEXT("stryker")) || Combined.Contains(TEXT("bmp")) ||
        Combined.Contains(TEXT("btr")) || Combined.Contains(TEXT("artillery")) || Combined.Contains(TEXT("mlrs")) ||
        Combined.Contains(TEXT("howitzer")) || Combined.Contains(TEXT("himars")) || Combined.Contains(TEXT("grad")) ||
        Combined.Contains(TEXT("shilka")))
    {
        return TEXT("MED");
    }

    return (E->MaxHealth >= 600.f) ? TEXT("HVY") : ((E->MaxHealth >= 360.f) ? TEXT("MED") : TEXT("LT"));
}

void AWW3HUD::DrawTopBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    if (!GM || !PC) return;

    const FWW3FactionDef* PF = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3FactionDef* EF = GM->GetTeamFaction(1 - PC->PlayerTeam);
    if (!PF) return;

    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    const FVector4& R = ActiveCohLayout.TopScoreBarRect;
    const float X0 = R.X, Y0 = R.Y, BarW = R.Z, BarH = R.W;
    const float S = ActiveCohLayout.Scale;
    TopCenterBannerY = FMath::Max(TopCenterBannerY, Y0 + BarH + FMath::RoundToFloat(6.f * S));

    RegisterPanelBlocker(X0, Y0, BarW, BarH);
    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, X0, Y0, BarW, BarH, Tex, true, 0.96f);

    const int32 PlyCaps = Terr ? Terr->CountCapturablesOwned(PC->PlayerTeam) : 0;
    const int32 EneCaps = Terr ? Terr->CountCapturablesOwned(1 - PC->PlayerTeam) : 0;
    const int32 TotCaps = FMath::Max(1, Terr ? Terr->GetCapturables().Num() : 0);
    const int32 PlyTowns = TownSys ? TownSys->GetTeamTownCount(PC->PlayerTeam) : 0;
    const int32 EneTowns = TownSys ? TownSys->GetTeamTownCount(1 - PC->PlayerTeam) : 0;
    const int32 TotTowns = TownSys ? TownSys->GetTowns().Num() : 0;

    // Prefer towns when present (authored maps have sector towns), else capturable points
    const int32 PlyVP = (TotTowns > 0) ? PlyTowns : PlyCaps;
    const int32 EneVP = (TotTowns > 0) ? EneTowns : EneCaps;
    const int32 TotVP = FMath::Max(1, (TotTowns > 0) ? TotTowns : TotCaps);

    const float Pad = FMath::RoundToFloat(5.f * S);
    const float FlagH = FMath::Clamp(BarH - Pad * 2.f, 16.f, 44.f);
    const float FlagW = FMath::RoundToFloat(FlagH * 1.48f);
    const float FlagY = Y0 + (BarH - FlagH) * 0.5f;

    const FName PlyFlagKey = PF->Key;
    FName EneFlagKey = EF ? EF->Key : GM->EnemyFaction;
    if (EneFlagKey.IsNone())
    {
        EneFlagKey = (PlyFlagKey == TEXT("US")) ? FName(TEXT("IR")) : FName(TEXT("US"));
    }
    UTexture2D* PlyFlag = GetRootedFlagTexture(GM, PlyFlagKey);
    UTexture2D* EneFlag = GetRootedFlagTexture(GM, EneFlagKey);
    if (!EneFlag && EneFlagKey != TEXT("US") && PlyFlagKey != TEXT("US"))
    {
        EneFlag = GetRootedFlagTexture(GM, TEXT("US"));
    }
    const FLinearColor PlyCol(0.28f, 0.54f, 0.84f, 1.f);
    const FLinearColor EneCol(0.84f, 0.26f, 0.20f, 1.f);
    const FLinearColor FlagSteelRim = FLinearColor::FromSRGBColor(FColor(0x6A, 0x71, 0x78, 255));

    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, PlyFlag, X0 + Pad, FlagY, FlagW, FlagH, FlagSteelRim);
    if (!PlyFlag)
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PlyFlagKey.ToString().Left(2).ToUpper(),
            X0 + Pad + FlagW * 0.5f, FlagY + FlagH * 0.18f, FLinearColor::White, 0.54f * S, false, true);
    }

    const float EneFlagX = X0 + BarW - Pad - FlagW;
    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, EneFlag, EneFlagX, FlagY, FlagW, FlagH, FlagSteelRim);
    if (!EneFlag)
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EneFlagKey.ToString().Left(2).ToUpper(),
            EneFlagX + FlagW * 0.5f, FlagY + FlagH * 0.18f, FLinearColor::White, 0.54f * S, false, true);
    }

    // Center Match Timer plaque
    const float CX = X0 + BarW * 0.5f;
    const float TimerW = FMath::RoundToFloat(66.f * S);
    const float TimerX = CX - TimerW * 0.5f;
    FWW3CohHudDraw::DrawInsetBox(Canvas, TimerX, Y0 + 4.f * S, TimerW, BarH - 8.f * S, FLinearColor(0.025f, 0.028f, 0.034f, 0.96f));
    const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
    const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
    const FString ClockStr = (GM->MatchMode == EWW3MatchMode::TestRange) ? FString(TEXT("TEST")) : FString::Printf(TEXT("%02d:%02d"), Mins, Secs);
    const float ClockScale = FMath::Clamp(0.90f * S, 0.82f, 1.42f);
    FWW3CohHudDraw::DrawCrispSmallText(Canvas, ClockStr, CX, Y0 + 7.f * S, FLinearColor::FromSRGBColor(FColor(0xF0, 0xEC, 0xE0, 255)), ClockScale, true, false);

    // Compact VP star row inside lower half of timer plaque
    const int32 ShowStars = FMath::Clamp(TotVP, 1, 7);
    const float StarSz = FMath::Clamp(7.5f * S, 5.f, 16.f);
    const float StarGap = FMath::Max(1.5f, 2.f * S);
    const float StarsTotW = ShowStars * StarSz + (ShowStars - 1) * StarGap;
    float SX = CX - StarsTotW * 0.5f;
    const float SY = Y0 + BarH - StarSz - 6.5f * S;
    for (int32 i = 0; i < ShowStars; ++i)
    {
        FLinearColor SCol(0.32f, 0.34f, 0.38f, 0.85f);
        if (i < PlyVP) SCol = PlyCol;
        else if (i >= ShowStars - EneVP) SCol = EneCol;
        if (IsTextureReadyForCanvas(Tex.StarVP))
        {
            FWW3CohHudDraw::DrawTex(Canvas, Tex.StarVP, SX, SY, StarSz, StarSz, SCol);
        }
        else
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, SX, SY, StarSz, StarSz, SCol);
        }
        SX += StarSz + StarGap;
    }

    // Left & Right faction VP bars + crisp numbers (CoH "500 vs 239" style)
    const float BarGap = FMath::RoundToFloat(6.f * S);
    const float SideBarH = FMath::Clamp(9.f * S, 6.f, 18.f);
    const float SideBarY = Y0 + (BarH - SideBarH) * 0.5f + 6.f * S;
    const float NumScale = FMath::Clamp(0.92f * S, 0.82f, 1.48f);

    const float LBarX = X0 + Pad + FlagW + BarGap;
    const float LBarW = FMath::Max(24.f, TimerX - BarGap - LBarX);
    FWW3CohHudDraw::DrawInsetBox(Canvas, LBarX, SideBarY, LBarW, SideBarH, FLinearColor(0.03f, 0.035f, 0.042f, 0.96f));
    const float PlyFillFrac = FMath::Clamp(static_cast<float>(PlyVP) / static_cast<float>(TotVP), 0.f, 1.f);
    if (PlyFillFrac > 0.01f)
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, LBarX + LBarW * (1.f - PlyFillFrac), SideBarY + 1.f, LBarW * PlyFillFrac, SideBarH - 2.f, PlyCol);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, LBarX + LBarW * (1.f - PlyFillFrac), SideBarY + 1.f, LBarW * PlyFillFrac, FMath::Max(1.f, SideBarH * 0.30f), FLinearColor(1.f, 1.f, 1.f, 0.22f));
    }
    const FString PlyNumStr = FString::Printf(TEXT("%d/%d"), PlyVP, TotVP);
    FWW3CohHudDraw::DrawCrispSmallText(Canvas, PlyNumStr, LBarX + LBarW * 0.5f, Y0 + 5.f * S, FLinearColor(0.86f, 0.94f, 1.f, 1.f), NumScale, true, false);

    const float RBarX = TimerX + TimerW + BarGap;
    const float RBarW = FMath::Max(24.f, (EneFlagX - BarGap) - RBarX);
    FWW3CohHudDraw::DrawInsetBox(Canvas, RBarX, SideBarY, RBarW, SideBarH, FLinearColor(0.03f, 0.035f, 0.042f, 0.96f));
    const float EneFillFrac = FMath::Clamp(static_cast<float>(EneVP) / static_cast<float>(TotVP), 0.f, 1.f);
    if (EneFillFrac > 0.01f)
    {
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, RBarX, SideBarY + 1.f, RBarW * EneFillFrac, SideBarH - 2.f, EneCol);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, RBarX, SideBarY + 1.f, RBarW * EneFillFrac, FMath::Max(1.f, SideBarH * 0.30f), FLinearColor(1.f, 1.f, 1.f, 0.22f));
    }
    const FString EneNumStr = FString::Printf(TEXT("%d/%d"), EneVP, TotVP);
    FWW3CohHudDraw::DrawCrispSmallText(Canvas, EneNumStr, RBarX + RBarW * 0.5f, Y0 + 5.f * S, FLinearColor(1.f, 0.86f, 0.84f, 1.f), NumScale, true, false);

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    if (MX >= X0 && MX <= X0 + BarW && MY >= Y0 && MY <= Y0 + BarH)
    {
        HoverTooltipTitle = GM->GetActiveMapDisplayName().ToUpper();
        HoverTooltipLine1 = FString::Printf(TEXT("Sectors: Allied %d  |  Hostile %d  |  Total %d"), PlyVP, EneVP, TotVP);
        HoverTooltipLine2 = TEXT("Hold [TAB] for Scoreboard, DEFCON & Weather  |  [F10] Telemetry");
        HoverTooltipAccent = FLinearColor(0.86f, 0.70f, 0.28f, 1.f);
    }

    // Compact "?" Quick Hotkey Guide toggle button tucked cleanly right of TopScoreBarRect
    const float HelpW = FMath::Clamp(FMath::RoundToFloat(28.f * S), 22.f, 44.f);
    const float HelpH = FMath::Max(20.f, BarH - FMath::RoundToFloat(10.f * S));
    const float HelpMaxX = ActiveLayout.TopUtilityRect.X - HelpW - 4.f;
    const float HelpX = FMath::Min(X0 + BarW + FMath::RoundToFloat(6.f * S), HelpMaxX);
    const float HelpY = Y0 + FMath::RoundToFloat((BarH - HelpH) * 0.5f);
    if (HelpX > X0 + BarW - 2.f)
    {
        const bool bHelpOn = WW3IsInGameHelpOpen();
        const FLinearColor HelpBrass = FLinearColor::FromSRGBColor(FColor(0xC8, 0xA8, 0x58, 255));
        RegisterPanelBlocker(HelpX, HelpY, HelpW, HelpH);
        if (FWW3CohHudDraw::DrawCohButton(Canvas, HelpX, HelpY, HelpW, HelpH, FVector2D(MX, MY), Tex, nullptr,
            TEXT("?"), FString(), FString(), true, bHelpOn, false, 0.f, HelpBrass, S * 0.90f))
        {
            HoverTooltipTitle = TEXT("QUICK HOTKEY GUIDE [?]");
            HoverTooltipLine1 = TEXT("Toggle the 4-page battlefield controls, economy & tactics card (Esc closes).");
            HoverTooltipAccent = HelpBrass;
            LastHoveredButtonRect = FVector4(HelpX, HelpY, HelpW, HelpH);
        }
        RegisterClickRect(HelpX, HelpY, HelpW, HelpH, TEXT("ToggleHelp"));
    }
}

void AWW3HUD::DrawCohTelemetryStrip()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!T) return;

    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
    const int32 CurTechTier = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : FMath::Clamp(T->TechTier, 1, 3);
    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;

    const float S = ActiveCohLayout.Scale;
    const float StripW = FMath::Min(Canvas->ClipX - 24.f, FMath::RoundToFloat(430.f * S));
    const float StripH = FMath::RoundToFloat(32.f * S);
    const float SX = FMath::RoundToFloat((Canvas->ClipX - StripW) * 0.5f);
    const float SY = TopCenterBannerY;
    TopCenterBannerY += StripH + FMath::RoundToFloat(6.f * S);

    RegisterPanelBlocker(SX, SY, StripW, StripH);
    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, SX, SY, StripW, StripH, Tex, false, 0.94f);

    // 1. DEFCON 5..1 pill
    int32 HostileMissiles = 0, CombinedCasualties = 0;
    const int32 DefconLevel = ComputeLiveDefconLevel(GM, PC, CurTechTier, HostileMissiles, CombinedCasualties);
    const float DefconPulse = 0.5f + 0.5f * FMath::Sin(RealSec * ((DefconLevel == 1) ? 7.5f : 3.2f));
    float DefconH = 0.f;
    const float DefconW = FWW3TacticalHUDHelper::DrawDefconPill(Canvas, SX + 88.f * S, SY + 7.f * S, DefconLevel, DefconPulse, S, &DefconH);
    (void)DefconW;

    // 2. Strategic Strike charge gauge
    const float SWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const float GaugeX = SX + 98.f * S;
    const float GaugeW = FMath::RoundToFloat(158.f * S);
    const float GaugeH = FMath::Clamp(8.f * S, 6.f, 16.f);
    const float StrikePulse = bSWReady ? (0.5f + 0.5f * FMath::Sin(RealSec * 5.8f)) : 0.f;
    const FString StrikeLbl = bSWReady ? FString(TEXT("STRIKE READY [F6]")) : FString::Printf(TEXT("STRIKE %.0f%%"), SWPct * 100.f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, StrikeLbl, GaugeX, SY + 3.f * S,
        bSWReady ? FLinearColor(1.f, 0.62f, 0.22f, 1.f) : FLinearColor(0.84f, 0.86f, 0.84f, 0.95f), 0.56f * S);
    FWW3TacticalHUDHelper::DrawStrikeChargeGauge(Canvas, GaugeX, SY + StripH - GaugeH - 5.f * S, GaugeW, GaugeH, SWPct, bSWReady, StrikePulse);
    if (bSWReady)
    {
        RegisterClickRect(GaugeX, SY + 2.f, GaugeW, StripH - 4.f, TEXT("Superweapon"));
    }

    // 3. Weather / Time-of-Day pill
    const FString WxStr = FString::Printf(TEXT("%s  %s"), *GM->CurrentWeather.Name.ToUpper(), *GM->GetTimeOfDayString());
    const float WxX = GaugeX + GaugeW + 10.f * S;
    const float WxW = FMath::Max(40.f, (SX + StripW - 8.f * S) - WxX);
    FWW3CohHudDraw::DrawInsetBox(Canvas, WxX, SY + 6.f * S, WxW, StripH - 12.f * S);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas,
        FWW3TacticalHUDHelper::TruncateToWidth(Canvas, WxStr, WxW - 8.f, 0.56f * S),
        WxX + WxW * 0.5f, SY + 8.f * S, FLinearColor(0.88f, 0.88f, 0.82f, 0.96f), 0.56f * S, false, true);
}

void AWW3HUD::DrawStatusToast()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    if (PC->StatusMessageTimer <= 0.f || PC->StatusMessage.IsEmpty()) return;

    const float BarW = ActiveCohLayout.TopScoreBarRect.Z;
    const float X0 = ActiveCohLayout.TopScoreBarRect.X;
    const float ToastH = FMath::Clamp(FMath::RoundToFloat(24.f * ActiveCohLayout.Scale), 20.f, 36.f);
    const float ToastScale = 0.72f;
    const float ViewportMaxW = FMath::Max(220.f, static_cast<float>(Canvas->ClipX) * 0.72f);
    const float MeasuredW = static_cast<float>(FWW3TacticalHUDHelper::MeasureText(Canvas, PC->StatusMessage, ToastScale).X) + 28.f;
    float MaxToastW = ViewportMaxW;
    float WBox = 0.f;
    float XBox = 0.f;

    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        const float SafeLeft = 310.f;
        const float SafeRight = FMath::Max(SafeLeft + 220.f, ActiveLayout.TopUtilityRect.X - 10.f);
        MaxToastW = FMath::Min(MaxToastW, SafeRight - SafeLeft);
        WBox = FMath::Clamp(MeasuredW, 200.f, FMath::Max(200.f, MaxToastW));
        XBox = SafeLeft + (SafeRight - SafeLeft - WBox) * 0.5f;
    }
    else
    {
        WBox = FMath::Clamp(MeasuredW, 200.f, MaxToastW);
        XBox = X0 + (BarW - WBox) * 0.5f;
    }

    const float TY = TopCenterBannerY;
    RegisterPanelBlocker(XBox, TY, WBox, ToastH);
    const FWW3CohHudTexSet ToastTex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    const FLinearColor BrassAccent = FLinearColor::FromSRGBColor(FColor(0xA6, 0x8B, 0x52, 255));
    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, XBox, TY, WBox, ToastH, ToastTex, false, 0.95f, BrassAccent);
    const FString SafeToastMsg = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, PC->StatusMessage, FMath::Max(40.f, WBox - 20.f), ToastScale);
    const FVector2D ToastSz = FWW3TacticalHUDHelper::MeasureText(Canvas, SafeToastMsg, ToastScale);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SafeToastMsg, XBox + WBox * 0.5f, TY + FMath::Max(2.f, (ToastH - static_cast<float>(ToastSz.Y)) * 0.46f), FLinearColor(0.95f, 0.88f, 0.64f, 1.f), ToastScale, false, true);
    TopCenterBannerY += ToastH + 6.f;
}

void AWW3HUD::PushTacticalRadarPing(const FVector& WorldLoc, const FLinearColor& Color, float NowSec, float MaxRadiusPx, bool bUrgent)
{
    if (WorldLoc.IsNearlyZero(1.f)) return;

    // Deduplicate bursts at the same radar sector (zero-GC scan over fixed 8-slot ring buffer)
    const float MinRepeatSec = bUrgent ? 0.90f : 0.65f;
    constexpr float DedupeRadiusSq = 700.f * 700.f;
    for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
    {
        const FWW3TacticalRadarPing& Existing = TacticalRadarPings[i];
        if (!Existing.bActive) continue;
        const float Age = NowSec - Existing.SpawnTimeSec;
        if (Age >= 0.f && Age < MinRepeatSec && Existing.bUrgent == bUrgent &&
            FVector::DistSquared2D(Existing.WorldLoc, WorldLoc) <= DedupeRadiusSq)
        {
            return;
        }
    }

    int32 SlotIdx = INDEX_NONE;
    for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
    {
        if (!TacticalRadarPings[i].bActive)
        {
            SlotIdx = i;
            break;
        }
    }
    if (SlotIdx == INDEX_NONE)
    {
        SlotIdx = TacticalRadarPingWriteIdx;
        TacticalRadarPingWriteIdx = (TacticalRadarPingWriteIdx + 1) % MaxTacticalMinimapPings;
    }

    FWW3TacticalRadarPing& Dst = TacticalRadarPings[SlotIdx];
    Dst.WorldLoc = WorldLoc;
    Dst.Color = Color;
    Dst.SpawnTimeSec = NowSec;
    Dst.LifetimeSec = TacticalMinimapPingLifetimeSec;
    Dst.MaxRadiusPx = MaxRadiusPx;
    Dst.bUrgent = bUrgent;
    Dst.bActive = true;
}

void AWW3HUD::UpdateTacticalRadarPings(AWW3GameMode* GM, AWW3PlayerController* PC, float NowSec)
{
    if (!GM || !PC) return;

    // Clean reset on match restart or clock rewind
    if (LastTrackedPingMatchTime < 0.f || NowSec + 0.5f < LastTrackedPingMatchTime)
    {
        for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
        {
            TacticalRadarPings[i].bActive = false;
        }
        TacticalRadarPingWriteIdx = 0;
        PrevOrderMarkerTimer = 0.f;
        PrevOrderWorldLoc = FVector::ZeroVector;
        LastPowerPreviewPingLoc = FVector::ZeroVector;
        LastPowerPreviewPingTime = -99.f;
        PrevPowerCooldownSum = 0.f;
        LastTrackedTeamPingCount = GM->TeamPings.Num();
    }
    LastTrackedPingMatchTime = NowSec;

    // 1. Expire completed pings
    for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
    {
        FWW3TacticalRadarPing& Pg = TacticalRadarPings[i];
        if (Pg.bActive && (NowSec < Pg.SpawnTimeSec || (NowSec - Pg.SpawnTimeSec) >= Pg.LifetimeSec))
        {
            Pg.bActive = false;
        }
    }

    // 2. Active GM->TacticalAlerts: crimson expanding warning pulse rings for incoming strikes & under-attack sectors
    for (const FWW3TacticalAlert& A : GM->TacticalAlerts)
    {
        if (A.WorldLoc.IsNearlyZero(1.f)) continue;
        const float AlertAge = FMath::Max(0.f, A.TotalTime - A.TimeRemaining);
        if (AlertAge > 4.5f) continue;

        const bool bUrgentThreat =
            A.Title.Contains(TEXT("ATTACK"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("MISSILE"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("STRIKE"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("SUPERWEAPON"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("INCOMING"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("LOST"), ESearchCase::IgnoreCase) ||
            A.Title.Contains(TEXT("KILLED"), ESearchCase::IgnoreCase);

        const FLinearColor PingCol = bUrgentThreat
            ? FLinearColor(1.0f, 0.22f, 0.18f, 1.f)
            : A.Accent;
        PushTacticalRadarPing(A.WorldLoc, PingCol, NowSec, bUrgentThreat ? 24.f : 19.f, bUrgentThreat);
    }

    // 3. Airborne hostile missiles: crimson early-warning radar lock pulse rings
    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        if (!M.bHostile || M.WorldLoc.IsNearlyZero(1.f)) continue;
        PushTacticalRadarPing(M.WorldLoc, FLinearColor(1.0f, 0.20f, 0.16f, 1.f), NowSec, 23.f, true);
    }

    // 4. Newly issued move / attack order destinations (read-only PC->OrderMarkerTimer & LastOrderWorld)
    if (PC->OrderMarkerTimer > 0.f && !PC->LastOrderWorld.IsNearlyZero(1.f))
    {
        const bool bFreshOrder =
            (PrevOrderMarkerTimer <= 0.f) ||
            (PC->OrderMarkerTimer > PrevOrderMarkerTimer + 0.05f) ||
            (FVector::DistSquared2D(PC->LastOrderWorld, PrevOrderWorldLoc) > 2500.f);
        if (bFreshOrder)
        {
            const FLinearColor OrderCol = PC->bLastOrderMoveOnly
                ? FLinearColor(0.24f, 0.94f, 0.44f, 1.f)
                : (PC->bLastOrderAttack
                    ? FLinearColor(0.96f, 0.28f, 0.20f, 1.f)
                    : FLinearColor(0.24f, 0.92f, 1.0f, 1.f));
            PushTacticalRadarPing(PC->LastOrderWorld, OrderCol, NowSec, PC->bLastOrderAttack ? 21.f : 18.f, false);
        }
    }
    PrevOrderMarkerTimer = PC->OrderMarkerTimer;
    PrevOrderWorldLoc = PC->LastOrderWorld;

    // 5. Active General's Power / Superweapon / Special targeting preview & launch confirmation sonar ring
    auto IsPowerTargetMode = [](EWW3CommandMode Mode) -> bool
    {
        return Mode == EWW3CommandMode::TargetGeneralPower ||
               Mode == EWW3CommandMode::TargetSuperweapon ||
               Mode == EWW3CommandMode::TargetAirborneDrop ||
               Mode == EWW3CommandMode::TargetAreaRepair ||
               Mode == EWW3CommandMode::TargetBunkerBuster ||
               Mode == EWW3CommandMode::TargetNationPower ||
               Mode == EWW3CommandMode::TargetBlocSignature ||
               Mode == EWW3CommandMode::TargetUnitSpecial;
    };

    const bool bCurPowerTarget = IsPowerTargetMode(PC->CommandMode);
    if (bCurPowerTarget && !PC->CursorWorld.IsNearlyZero(1.f))
    {
        const bool bMovedFar = FVector::DistSquared2D(PC->CursorWorld, LastPowerPreviewPingLoc) > (900.f * 900.f);
        if (bMovedFar || (NowSec - LastPowerPreviewPingTime) >= 0.90f)
        {
            const bool bSuper = (PC->CommandMode == EWW3CommandMode::TargetSuperweapon);
            const FLinearColor PowerCol = bSuper
                ? FLinearColor(1.0f, 0.42f, 0.16f, 1.f)
                : FLinearColor(1.0f, 0.84f, 0.26f, 1.f);
            PushTacticalRadarPing(PC->CursorWorld, PowerCol, NowSec, bSuper ? 24.f : 21.f, bSuper);
            LastPowerPreviewPingLoc = PC->CursorWorld;
            LastPowerPreviewPingTime = NowSec;
        }
    }

    if (const FWW3TeamState* TeamSt = GM->GetTeamConst(PC->PlayerTeam))
    {
        const float CurPowerCdSum =
            FMath::Max(0.f, TeamSt->GeneralPowerCooldown) +
            FMath::Max(0.f, TeamSt->AirborneCooldown) +
            FMath::Max(0.f, TeamSt->RepairPowerCooldown) +
            FMath::Max(0.f, TeamSt->BunkerBusterCooldown) +
            FMath::Max(0.f, TeamSt->NationPowerCooldown) +
            FMath::Max(0.f, TeamSt->BlocSignatureCooldown);

        if (CurPowerCdSum > PrevPowerCooldownSum + 1.5f)
        {
            const FVector StrikeLoc = !PC->CursorWorld.IsNearlyZero(1.f) ? PC->CursorWorld : LastPowerPreviewPingLoc;
            if (!StrikeLoc.IsNearlyZero(1.f))
            {
                PushTacticalRadarPing(StrikeLoc, FLinearColor(1.0f, 0.86f, 0.28f, 1.f), NowSec, 25.f, true);
            }
        }
        PrevPowerCooldownSum = CurPowerCdSum;
    }

    // 6. Newly issued Team Comms Pings (Attack/Defend/Move pings)
    const int32 CurTeamPingCount = GM->TeamPings.Num();
    if (CurTeamPingCount > LastTrackedTeamPingCount)
    {
        for (int32 pi = FMath::Max(0, LastTrackedTeamPingCount); pi < CurTeamPingCount; ++pi)
        {
            const FWW3TeamPing& TP = GM->TeamPings[pi];
            PushTacticalRadarPing(TP.WorldLoc, TP.Color, NowSec, 21.f, TP.Kind == 0);
        }
    }
    LastTrackedTeamPingCount = CurTeamPingCount;
}

void AWW3HUD::DrawTacticalMinimap()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>();
    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();

    CachedMinimapBlips.Reset();
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(E->GetActorLocation())) continue;
        FWW3MinimapBlip B;
        B.WorldLoc = E->GetActorLocation();
        const bool bIsAir = (E->Def.Category == EWW3Category::Aircraft);
        if (bIsAir)
        {
            B.BlipKind = (E->Team == PC->PlayerTeam) ? EWW3MinimapBlipKind::AirFriendly : EWW3MinimapBlipKind::AirHostile;
            const FVector2D Vel2D = E->GetVelocity2D();
            B.HeadingYawDeg = (Vel2D.SizeSquared() > 25.f)
                ? FMath::RadiansToDegrees(FMath::Atan2(Vel2D.Y, Vel2D.X))
                : E->GetActorRotation().Yaw;
            B.Color = (E->Team == PC->PlayerTeam) ? FLinearColor(0.32f, 0.72f, 1.f, 1.f) : FLinearColor(1.f, 0.26f, 0.18f, 1.f);
            B.SizePx = 3.8f;
        }
        else
        {
            B.Color = (E->Team == PC->PlayerTeam)
                ? (E->Def.bLeader ? FLinearColor(1.f, 0.86f, 0.22f) : FLinearColor(0.28f, 0.68f, 0.98f))
                : FLinearColor(0.94f, 0.26f, 0.20f);
            B.bBuilding = E->IsBuilding();
            B.bHero = E->Def.bLeader;
            B.BlipKind = B.bHero ? EWW3MinimapBlipKind::Hero : (B.bBuilding ? EWW3MinimapBlipKind::Building : EWW3MinimapBlipKind::Ground);
            B.SizePx = B.bHero ? 3.8f : (B.bBuilding ? 3.4f : ((E->Def.Category == EWW3Category::Vehicle) ? 3.0f : 2.2f));
        }
        CachedMinimapBlips.Add(B);
    }

    if (UWW3MassBattleSubsystem* MassSys = W->GetSubsystem<UWW3MassBattleSubsystem>())
    {
        CachedMassSnap.Reset();
        MassSys->GatherRenderSnapshots(CachedMassSnap);
        for (const auto& U : CachedMassSnap)
        {
            if (U.TeamId != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(U.WorldPos)) continue;
            FWW3MinimapBlip B;
            B.WorldLoc = U.WorldPos;
            if (U.UnitClass == EWW3MassUnitClass::Aircraft)
            {
                B.BlipKind = (U.TeamId == PC->PlayerTeam) ? EWW3MinimapBlipKind::AirFriendly : EWW3MinimapBlipKind::AirHostile;
                B.Color = (U.TeamId == PC->PlayerTeam) ? FLinearColor(0.32f, 0.72f, 1.f) : FLinearColor(1.f, 0.26f, 0.18f);
                B.SizePx = 3.6f;
            }
            else
            {
                B.Color = (U.TeamId == PC->PlayerTeam) ? FLinearColor(0.28f, 0.68f, 0.98f) : FLinearColor(0.94f, 0.26f, 0.20f);
                B.BlipKind = EWW3MinimapBlipKind::Ground;
                B.SizePx = (U.UnitClass == EWW3MassUnitClass::HeavyArmor) ? 2.6f : 1.8f;
            }
            CachedMinimapBlips.Add(B);
        }
    }

    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        FWW3MinimapBlip B;
        B.WorldLoc = M.WorldLoc;
        B.BlipKind = M.bHostile ? EWW3MinimapBlipKind::MissileHostile : EWW3MinimapBlipKind::MissileFriendly;
        B.HeadingYawDeg = M.HeadingYawDeg;
        B.Color = M.bHostile ? FLinearColor(1.f, 0.24f, 0.16f, 1.f) : FLinearColor(0.96f, 0.86f, 0.34f, 1.f);
        B.SizePx = 3.8f;
        CachedMinimapBlips.Add(B);
    }

    UpdateTacticalRadarPings(GM, PC, GM->MatchTime);
    CachedCohMinimapPings.Reset();
    for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
    {
        const FWW3TacticalRadarPing& Pg = TacticalRadarPings[i];
        if (!Pg.bActive) continue;
        const float Phase01 = FMath::Clamp((GM->MatchTime - Pg.SpawnTimeSec) / FMath::Max(0.1f, Pg.LifetimeSec), 0.f, 1.f);
        if (Phase01 >= 1.f) continue;
        FWW3MinimapPing MP;
        MP.WorldLoc = Pg.WorldLoc;
        MP.Color = Pg.Color;
        MP.Phase01 = Phase01;
        CachedCohMinimapPings.Add(MP);
    }

    if (CachedSectorPolys.Num() == 0)
    {
        FWW3CohHudDraw::GatherSectorPolygons(W, GM, TownSys, Terr, Minimap.WorldExtentUU, CachedSectorPolys);
    }

    const FWW3MapDef* CurMap = GM->GetCurrentMap();
    const FWW3TheaterTerrainProfile TheaterProfile = CurMap
        ? FWW3TheaterTerrainProfile::ResolveForMap(CurMap->Id, CurMap->Theme, CurMap->bHasWater)
        : FWW3TheaterTerrainProfile::ResolveForMap(NAME_None, NAME_None, true);
    FString MinimapPath = TheaterProfile.MinimapTexturePath;
    if (GM->bIsAuthoredMap)
    {
        FString AuthSlug = !GM->ActiveAuthoredMapId.IsNone()
            ? GM->ActiveAuthoredMapId.ToString().ToLower()
            : FString();
        if (AuthSlug.IsEmpty() && W)
        {
            FWW3CuratedMapEntry CurEntry;
            if (UWW3CuratedMapConfig::FindCuratedMapByLevelPath(W->GetMapName(), CurEntry) && !CurEntry.Id.IsNone())
            {
                AuthSlug = CurEntry.Id.ToString().ToLower();
            }
        }
        if (!AuthSlug.IsEmpty())
        {
            const FString AuthPath = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *AuthSlug);
            if (FPackageName::DoesPackageExist(AuthPath))
            {
                MinimapPath = AuthPath;
            }
        }
    }
    else if (CurMap && !CurMap->Id.IsNone())
    {
        const FString PerMapPath = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *CurMap->Id.ToString().ToLower());
        if (FPackageName::DoesPackageExist(PerMapPath))
        {
            MinimapPath = PerMapPath;
        }
    }
    UTexture2D* ReadyMinimapTex = GetRootedMinimapTexture(GM, MinimapPath);

    FWW3CohHudDraw::DrawCircularMinimap(
        Canvas, ActiveCohLayout, Tex,
        Minimap.WorldExtentUU, PC->PlayerTeam,
        PC->GetCameraFocusWorld(), PC->GetCurrentArmLength(), PC->GetCameraYaw(),
        GM->MatchTime,
        IsTextureReadyForCanvas(ReadyMinimapTex) ? ReadyMinimapTex : nullptr,
        FoW,
        CachedSectorPolys,
        CachedMinimapBlips,
        CachedCohMinimapPings,
        SelectedTownId);

    // Test Range Blue & Red Spawn Beacon Pins directly on the circular minimap!
    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        auto DrawMinimapSpawnPin = [&](const FVector& PinWorld, const FLinearColor& PinCol, const TCHAR* ShortTag)
        {
            if (PinWorld.IsNearlyZero()) return;
            const FVector2D MP = FWW3CohHudDraw::WorldToCircularMinimap(ActiveCohLayout, Minimap.WorldExtentUU, PinWorld);
            if (FVector2D::Distance(MP, ActiveCohLayout.MinimapCenter) > ActiveCohLayout.MinimapInnerRadius - 4.f) return;
            const float R = 5.5f;
            DrawLine(MP.X, MP.Y - R, MP.X + R, MP.Y, PinCol, 1.8f);
            DrawLine(MP.X + R, MP.Y, MP.X, MP.Y + R, PinCol, 1.8f);
            DrawLine(MP.X, MP.Y + R, MP.X - R, MP.Y, PinCol, 1.8f);
            DrawLine(MP.X - R, MP.Y, MP.X, MP.Y - R, PinCol, 1.8f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, MP.X - 2.f, MP.Y - 2.f, 4.f, 4.f, PinCol);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, ShortTag, MP.X + 6.f, MP.Y - 6.f, PinCol, 0.56f);
        };
        DrawMinimapSpawnPin(GM->TestRangeBlueSpawnPin, FLinearColor(0.28f, 0.86f, 1.0f, 1.f), TEXT("B"));
        DrawMinimapSpawnPin(GM->TestRangeRedSpawnPin, FLinearColor(1.0f, 0.32f, 0.24f, 1.f), TEXT("R"));
    }

    // Small round steel buttons docked along the upper-left arc of the circular bezel (ping, toggles)
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float S = ActiveCohLayout.Scale;
    const float BtnR = FMath::Clamp(12.f * S, 9.5f, 26.f);
    const float ArcR = ActiveCohLayout.MinimapBezelRect.Z * 0.495f;
    struct FBezelBtnDef { float AngleDeg; const TCHAR* Glyph; FName Action; bool bActive; FLinearColor Col; const TCHAR* TipT; const TCHAR* Tip1; };
    const FBezelBtnDef BezelBtns[5] = {
        { -138.f, TEXT("!"),  TEXT("PingAlert"), false,                    FLinearColor(0.96f, 0.78f, 0.22f, 1.f), TEXT("PING / LAST ALERT [SPACE]"), TEXT("Jump to latest combat alert or send tactical ping.") },
        { -116.f, TEXT("D"),  TEXT("IdleDozer"), false,                    FLinearColor(0.84f, 0.68f, 0.28f, 1.f), TEXT("IDLE DOZER"),               TEXT("Select & jump camera to your Construction Vehicle.") },
        {  -94.f, TEXT("H"),  TEXT("JumpHQ"),    false,                    FLinearColor(0.32f, 0.80f, 0.48f, 1.f), TEXT("JUMP TO HQ [H]"),           TEXT("Center camera on your Command Headquarters.") },
        {  -70.f, TEXT("S"),  TEXT("Supply"),    PC->bShowSupplyOverlay,   FLinearColor(0.36f, 0.74f, 0.94f, 1.f), TEXT("SUPPLY LINES [L]"),         TEXT("Toggle battlefield supply corridor & crater overlay.") },
        {  -48.f, TEXT("N"),  TEXT("NorthCam"),  false,                    FLinearColor(0.78f, 0.72f, 0.48f, 1.f), TEXT("NORTH-UP CAMERA [HOME]"),   TEXT("Reset tactical camera bearing back to North-Up.") },
    };
    for (const FBezelBtnDef& B : BezelBtns)
    {
        const float Rad = FMath::DegreesToRadians(B.AngleDeg);
        const float BCX = ActiveCohLayout.MinimapCenter.X + FMath::Cos(Rad) * ArcR;
        const float BCY = ActiveCohLayout.MinimapCenter.Y + FMath::Sin(Rad) * ArcR;
        RegisterPanelBlocker(BCX - BtnR - 2.f, BCY - BtnR - 2.f, (BtnR + 2.f) * 2.f, (BtnR + 2.f) * 2.f);
        if (FWW3CohHudDraw::DrawBezelRoundButton(Canvas, BCX, BCY, BtnR, MousePos, B.Glyph, B.bActive, B.Col, S))
        {
            HoverTooltipTitle = B.TipT;
            HoverTooltipLine1 = B.Tip1;
            HoverTooltipAccent = B.Col;
            LastHoveredButtonRect = FVector4(BCX - BtnR, BCY - BtnR, BtnR * 2.f, BtnR * 2.f);
        }
        RegisterClickRect(BCX - BtnR, BCY - BtnR, BtnR * 2.f, BtnR * 2.f, B.Action);
    }
}

void AWW3HUD::PushKillfeedEntry(const FString& Tag, const FString& Headline, const FLinearColor& LeftTick, const FLinearColor& RightTick, const FVector& WorldLoc, float MatchTime, bool bUrgent)
{
    FWW3KillfeedEntry E;
    E.Tag = Tag;
    E.Headline = Headline;
    E.LeftTickColor = LeftTick;
    E.RightTickColor = RightTick;
    E.WorldLoc = WorldLoc;
    E.SpawnTime = MatchTime;
    E.Duration = 6.5f;
    E.bUrgent = bUrgent;
    KillfeedEntries.Insert(E, 0);
    if (KillfeedEntries.Num() > 4)
    {
        KillfeedEntries.SetNum(4, EAllowShrinking::No);
    }
}

void AWW3HUD::ScanAirborneMissilesAndUpdateKillfeed()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !PC) return;

    const float Now = GM->MatchTime;
    const FWW3TeamState* PlyTeamState = GM->GetTeamConst(PC->PlayerTeam);
    if (LastKillfeedMatchTime < 0.f || Now < LastKillfeedMatchTime - 0.5f)
    {
        KillfeedEntries.Reset();
        TrackedEntitySnaps.Reset();
        SeenHostileMissileIds.Reset();
        SeenAlertSignatures.Reset();
        LastKnownPlayerKills = PlyTeamState ? PlyTeamState->Kills : 0;
        LastKnownPlayerLosses = PlyTeamState ? PlyTeamState->Losses : 0;
    }
    LastKillfeedMatchTime = Now;

    // Expire killfeed entries smoothly after 6.5s
    for (int32 i = KillfeedEntries.Num() - 1; i >= 0; --i)
    {
        if ((Now - KillfeedEntries[i].SpawnTime) >= KillfeedEntries[i].Duration)
        {
            KillfeedEntries.RemoveAt(i, EAllowShrinking::No);
        }
    }

    const FWW3FactionDef* PlyFac = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3FactionDef* EneFac = GM->GetTeamFaction(1 - PC->PlayerTeam);
    const FLinearColor PlyCol = PlyFac ? PlyFac->Color : FLinearColor(0.24f, 0.94f, 0.48f, 1.f);
    const FLinearColor EneCol = EneFac ? EneFac->Color : FLinearColor(0.96f, 0.28f, 0.22f, 1.f);

    AWW3Entity* PlyHQ = GM->FindHQ(PC->PlayerTeam);
    AWW3Entity* EneHQ = GM->FindHQ(1 - PC->PlayerTeam);

    // 1. Single-pass scan of airborne Cruise Missiles & Ballistic Strikes (feeds BOTH MW warning banner & Radar Minimap)
    CachedAirborneMissiles.Reset();
    for (TActorIterator<AWW3ProjectileActor> It(W); It; ++It)
    {
        AWW3ProjectileActor* Proj = *It;
        if (!IsValid(Proj)) continue;
        const EWW3OrdnanceKind Kind = Proj->GetOrdnanceKind();
        if (Kind != EWW3OrdnanceKind::CruiseMissile && Kind != EWW3OrdnanceKind::BallisticStrike)
        {
            continue;
        }

        const FVector Pos = Proj->GetActorLocation();
        const FVector Vel = Proj->GetVelocityUU();
        const FVector2D Vel2D(Vel.X, Vel.Y);
        const FVector2D Dir2D = Vel2D.IsNearlyZero(1.f)
            ? FVector2D(Proj->GetActorForwardVector().X, Proj->GetActorForwardVector().Y).GetSafeNormal()
            : Vel2D.GetSafeNormal();

        bool bHostile = false;
        if (const AWW3Entity* OwnerEnt = Cast<AWW3Entity>(Proj->GetOwner()))
        {
            bHostile = (OwnerEnt->Team != PC->PlayerTeam);
        }
        else
        {
            // Infer inbound target allegiance along the projectile's forward flight corridor
            float BestPlyScore = TNumericLimits<float>::Max();
            float BestEneScore = TNumericLimits<float>::Max();
            for (AWW3Entity* E : GM->Entities)
            {
                if (!E || !E->IsAlive()) continue;
                const FVector2D ToE(E->GetActorLocation().X - Pos.X, E->GetActorLocation().Y - Pos.Y);
                const float Along = FVector2D::DotProduct(ToE, Dir2D);
                if (Along < -200.f || Along > 14000.f) continue;
                const float PerpSq = FMath::Max(0.f, ToE.SizeSquared() - Along * Along);
                if (PerpSq > (2400.f * 2400.f)) continue;
                const float Score = PerpSq + Along * Along * 0.12f;
                if (E->Team == PC->PlayerTeam)
                {
                    BestPlyScore = FMath::Min(BestPlyScore, Score);
                }
                else
                {
                    BestEneScore = FMath::Min(BestEneScore, Score);
                }
            }

            if (BestPlyScore < TNumericLimits<float>::Max() || BestEneScore < TNumericLimits<float>::Max())
            {
                bHostile = (BestPlyScore < BestEneScore);
            }
            else if (PlyHQ && EneHQ)
            {
                const FVector2D ToPlyHQ = FVector2D(PlyHQ->GetActorLocation().X - Pos.X, PlyHQ->GetActorLocation().Y - Pos.Y).GetSafeNormal();
                const FVector2D ToEneHQ = FVector2D(EneHQ->GetActorLocation().X - Pos.X, EneHQ->GetActorLocation().Y - Pos.Y).GetSafeNormal();
                const float DotPly = FVector2D::DotProduct(Dir2D, ToPlyHQ);
                const float DotEne = FVector2D::DotProduct(Dir2D, ToEneHQ);
                bHostile = (DotPly > 0.35f && DotPly > DotEne + 0.15f);
            }
        }

        FWW3AirborneMissileInfo Info;
        Info.WorldLoc = Pos;
        Info.HeadingYawDeg = (Vel2D.SizeSquared() > 10.f)
            ? FMath::RadiansToDegrees(FMath::Atan2(Vel.Y, Vel.X))
            : Proj->GetActorRotation().Yaw;
        Info.bHostile = bHostile;
        Info.bBallistic = (Kind == EWW3OrdnanceKind::BallisticStrike);
        CachedAirborneMissiles.Add(Info);

        if (bHostile)
        {
            const uint32 ProjId = Proj->GetUniqueID();
            if (!SeenHostileMissileIds.Contains(ProjId))
            {
                if (SeenHostileMissileIds.Num() > 128) SeenHostileMissileIds.Reset();
                SeenHostileMissileIds.Add(ProjId);
                PushKillfeedEntry(
                    TEXT("WARN"),
                    Info.bBallistic ? TEXT("HOSTILE BALLISTIC STRIKE INBOUND!") : TEXT("HOSTILE CRUISE MISSILE INBOUND!"),
                    FLinearColor(1.0f, 0.24f, 0.16f, 1.f),
                    FLinearColor(1.0f, 0.72f, 0.18f, 1.f),
                    Pos, Now, true);
            }
        }
    }

    // 2. Scan live AWW3Entity deaths/destructions for Modern Warfare Tactical Killfeed
    bool bEmittedActorKill = false;
    bool bEmittedActorLoss = false;
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E) continue;
        const uint32 Id = E->GetUniqueID();
        if (E->IsAlive())
        {
            FWW3TrackedEntitySnap& Snap = TrackedEntitySnaps.FindOrAdd(Id);
            Snap.DisplayName = E->Def.Name;
            Snap.Team = E->Team;
            Snap.FactionKey = E->FactionKey;
            Snap.bBuilding = E->IsBuilding();
            Snap.bLeader = E->Def.bLeader;
            Snap.LastWorldLoc = E->GetActorLocation();
            Snap.bWasAlive = true;
        }
        else if (FWW3TrackedEntitySnap* Snap = TrackedEntitySnaps.Find(Id))
        {
            if (Snap->bWasAlive)
            {
                Snap->bWasAlive = false;
                // Ignore transport/tunnel boarding (which sets bDead=true while Health > 0)
                if (E->Health <= 0.f)
                {
                    const bool bEnemyDied = (Snap->Team != PC->PlayerTeam);
                    const FString FacCode = Snap->FactionKey.IsNone()
                        ? (bEnemyDied ? TEXT("ENY") : TEXT("PLY"))
                        : Snap->FactionKey.ToString().ToUpper();
                    const FString UnitNm = Snap->DisplayName.IsEmpty() ? TEXT("UNIT") : Snap->DisplayName.ToUpper();
                    const FString Verb = Snap->bLeader
                        ? TEXT("KIA!")
                        : (Snap->bBuilding ? TEXT("DESTROYED") : (bEnemyDied ? TEXT("ELIMINATED") : TEXT("LOST")));
                    const FString Head = FString::Printf(TEXT("%s %s"), *UnitNm, *Verb);
                    if (bEnemyDied)
                    {
                        PushKillfeedEntry(FacCode, Head, FLinearColor(0.24f, 0.94f, 0.48f, 1.f), EneCol, Snap->LastWorldLoc, Now, Snap->bLeader);
                        bEmittedActorKill = true;
                    }
                    else
                    {
                        PushKillfeedEntry(FacCode, Head, FLinearColor(0.98f, 0.28f, 0.22f, 1.f), PlyCol, Snap->LastWorldLoc, Now, Snap->bLeader || Snap->bBuilding);
                        bEmittedActorLoss = true;
                    }
                }
            }
        }
    }
    if (TrackedEntitySnaps.Num() > 512)
    {
        for (auto It = TrackedEntitySnaps.CreateIterator(); It; ++It)
        {
            if (!It.Value().bWasAlive) It.RemoveCurrent();
        }
    }

    // 3. Fallback kill/loss delta feed for 500v500 Mass ECS battles
    if (PlyTeamState)
    {
        const int32 DK = PlyTeamState->Kills - LastKnownPlayerKills;
        const int32 DL = PlyTeamState->Losses - LastKnownPlayerLosses;
        LastKnownPlayerKills = PlyTeamState->Kills;
        LastKnownPlayerLosses = PlyTeamState->Losses;
        if (DK > 0 && !bEmittedActorKill)
        {
            const FString EneCode = EneFac ? EneFac->Key.ToString().ToUpper() : TEXT("ENY");
            const FString Head = (DK == 1)
                ? FString::Printf(TEXT("%s TARGET ELIMINATED"), *EneCode)
                : FString::Printf(TEXT("+%d %s TARGETS ELIMINATED"), DK, *EneCode);
            PushKillfeedEntry(TEXT("ELIM"), Head, FLinearColor(0.24f, 0.94f, 0.48f, 1.f), EneCol, FVector::ZeroVector, Now, false);
        }
        if (DL > 0 && !bEmittedActorLoss)
        {
            const FString PlyCode = PlyFac ? PlyFac->Key.ToString().ToUpper() : TEXT("ALLY");
            const FString Head = (DL == 1)
                ? FString::Printf(TEXT("%s SQUAD LOST"), *PlyCode)
                : FString::Printf(TEXT("%d %s SQUADS LOST"), DL, *PlyCode);
            PushKillfeedEntry(TEXT("LOSS"), Head, FLinearColor(0.98f, 0.28f, 0.22f, 1.f), PlyCol, FVector::ZeroVector, Now, false);
        }
    }

    // 4. Mirror high-signal live combat/capture/strike alerts from GM->TacticalAlerts
    for (const FWW3TacticalAlert& A : GM->TacticalAlerts)
    {
        if (A.TimeRemaining < A.TotalTime - 0.65f) continue;
        const bool bIsCombatEvent =
            A.Title.Contains(TEXT("ATTACK")) ||
            A.Title.Contains(TEXT("SUPERWEAPON")) ||
            A.Title.Contains(TEXT("KILLED")) ||
            A.Title.Contains(TEXT("LAST STAND")) ||
            A.Title.Contains(TEXT("SECTOR")) ||
            A.Title.Contains(TEXT("TOWN CAPTURED")) ||
            A.Title.Contains(TEXT("TOWN LOST")) ||
            A.Title.Contains(TEXT("TOWN NEUTRALIZED"));
        if (!bIsCombatEvent) continue;

        const FString Sig = FString::Printf(TEXT("%s|%s|%d"), *A.Title, *A.Detail, FMath::RoundToInt(Now * 0.5f));
        if (!SeenAlertSignatures.Contains(Sig))
        {
            if (SeenAlertSignatures.Num() > 96) SeenAlertSignatures.Reset();
            SeenAlertSignatures.Add(Sig);
            const bool bUrgent = A.Title.Contains(TEXT("LOST")) || A.Title.Contains(TEXT("ATTACK")) ||
                                 A.Title.Contains(TEXT("SUPERWEAPON")) || A.Title.Contains(TEXT("KILLED"));
            const FString Tag = A.Title.Contains(TEXT("SUPERWEAPON")) ? TEXT("STRIKE")
                : (A.Title.Contains(TEXT("TOWN")) ? TEXT("TOWN")
                : (A.Title.Contains(TEXT("SECTOR")) ? TEXT("SECTOR") : TEXT("COMBAT")));
            const FString Head = A.Detail.IsEmpty() ? A.Title.ToUpper() : FString::Printf(TEXT("%s — %s"), *A.Title.ToUpper(), *A.Detail);
            PushKillfeedEntry(Tag, Head, A.Accent, bUrgent ? EneCol : PlyCol, A.WorldLoc, Now, bUrgent);
        }
    }
}

void AWW3HUD::DrawIncomingMissileBanner()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float S = ActiveCohLayout.Scale;

    // 1. Live Missile Silo Launch Tactical Alert Strip with 1-Click [VIEW SILO] & [RIDE MISSILE] buttons!
    if (GM->SiloLaunchBannerTimer > 0.f)
    {
        const float SiloH = FMath::Clamp(FMath::RoundToFloat(32.f * S), 26.f, 44.f);
        float SiloW = FMath::Clamp(FMath::RoundToFloat(540.f * S), 360.f, 640.f);
        float SBX = 0.f;
        if (GM->MatchMode == EWW3MatchMode::TestRange)
        {
            const float SafeLeft = 290.f;
            const float SafeRight = FMath::Max(SafeLeft + 340.f, Canvas->ClipX - 366.f);
            SiloW = FMath::Min(SiloW, SafeRight - SafeLeft);
            SBX = SafeLeft + (SafeRight - SafeLeft - SiloW) * 0.5f;
        }
        else
        {
            SBX = FMath::RoundToFloat((Canvas->ClipX - SiloW) * 0.5f);
        }
        const float SBY = TopCenterBannerY;
        const float Pulse01 = 0.5f + 0.5f * FMath::Sin(GM->MatchTime * 10.f);
        const bool bFriendlyLaunch = (GM->LastLaunchTeamId == PC->PlayerTeam);
        const FLinearColor AccentCol = bFriendlyLaunch
            ? FMath::Lerp(FLinearColor(0.92f, 0.62f, 0.14f, 1.f), FLinearColor(1.0f, 0.84f, 0.32f, 1.f), Pulse01)
            : FMath::Lerp(FLinearColor(0.92f, 0.22f, 0.14f, 1.f), FLinearColor(1.0f, 0.42f, 0.26f, 1.f), Pulse01);

        RegisterPanelBlocker(SBX, SBY, SiloW, SiloH);
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, SBX, SBY, SiloW, SiloH,
            FLinearColor(0.045f, 0.048f, 0.056f, 0.94f),
            FLinearColor(AccentCol.R, AccentCol.G, AccentCol.B, 0.85f),
            AccentCol, true);

        const float PadX = FMath::RoundToFloat(8.f * S);
        const float BtnGap = FMath::RoundToFloat(6.f * S);
        const float BtnH = SiloH - 8.f;
        const float BtnY = SBY + 4.f;
        const float RideW = FMath::Clamp(FMath::RoundToFloat(106.f * S), 84.f, 132.f);
        const float ViewW = FMath::Clamp(FMath::RoundToFloat(88.f * S), 72.f, 112.f);
        const float RideX = SBX + SiloW - PadX - RideW;
        const float ViewX = RideX - BtnGap - ViewW;

        // Left headline: MISSILE SILO LAUNCH: <SW.Name>
        const FString SWDisplay = GM->LastLaunchSuperweaponName.IsEmpty() ? TEXT("STRATEGIC MISSILE") : GM->LastLaunchSuperweaponName.ToUpper();
        const float TitleMaxW = FMath::Max(80.f, (ViewX - BtnGap) - (SBX + PadX + 8.f));
        const FString RawHeadline = FString::Printf(TEXT("MISSILE SILO LAUNCH: %s"), *SWDisplay);
        const FString Headline = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, RawHeadline, TitleMaxW, 0.80f * S);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, SBX + 4.f, SBY + 5.f, 3.5f, SiloH - 10.f, AccentCol);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Headline, SBX + PadX + 4.f, SBY + (SiloH - 13.f * S) * 0.5f, AccentCol, 0.80f * S);

        // Clickable [VIEW SILO] button
        const bool bHoverView = (MousePos.X >= ViewX && MousePos.X <= ViewX + ViewW && MousePos.Y >= BtnY && MousePos.Y <= BtnY + BtnH);
        const FLinearColor ViewFill = bHoverView ? FLinearColor(0.18f, 0.28f, 0.36f, 0.98f) : FLinearColor(0.09f, 0.14f, 0.19f, 0.96f);
        const FLinearColor ViewBorder = bHoverView ? FLinearColor(0.45f, 0.88f, 1.0f, 1.f) : FLinearColor(0.28f, 0.68f, 0.90f, 0.90f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, ViewX, BtnY, ViewW, BtnH, ViewFill);
        DrawLine(ViewX, BtnY, ViewX + ViewW, BtnY, ViewBorder, 1.2f);
        DrawLine(ViewX + ViewW, BtnY, ViewX + ViewW, BtnY + BtnH, ViewBorder, 1.2f);
        DrawLine(ViewX + ViewW, BtnY + BtnH, ViewX, BtnY + BtnH, ViewBorder, 1.2f);
        DrawLine(ViewX, BtnY + BtnH, ViewX, BtnY, ViewBorder, 1.2f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("VIEW SILO"), ViewX + ViewW * 0.5f, BtnY + (BtnH - 11.f * S) * 0.5f,
            FLinearColor(0.84f, 0.96f, 1.0f, 1.f), 0.72f * S, false, true);
        RegisterClickRect(ViewX, BtnY, ViewW, BtnH, TEXT("ViewLaunchSilo"), 0, GM->LastLaunchSiloLoc);
        if (bHoverView)
        {
            HoverTooltipTitle = TEXT("VIEW LAUNCH SILO");
            HoverTooltipLine1 = TEXT("Jump camera directly to the firing missile silo pit.");
            HoverTooltipAccent = ViewBorder;
        }

        // Clickable [RIDE MISSILE] button
        const bool bHoverRide = (MousePos.X >= RideX && MousePos.X <= RideX + RideW && MousePos.Y >= BtnY && MousePos.Y <= BtnY + BtnH);
        const bool bRideActive = GM->bRideMissileArmed;
        const FLinearColor RideFill = bRideActive
            ? FLinearColor(0.28f, 0.20f, 0.06f, 0.98f)
            : (bHoverRide ? FLinearColor(0.32f, 0.16f, 0.08f, 0.98f) : FLinearColor(0.18f, 0.10f, 0.06f, 0.96f));
        const FLinearColor RideBorder = bRideActive
            ? FLinearColor(1.0f, 0.86f, 0.30f, 1.f)
            : (bHoverRide ? FLinearColor(1.0f, 0.68f, 0.24f, 1.f) : FLinearColor(0.92f, 0.52f, 0.18f, 0.92f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, RideX, BtnY, RideW, BtnH, RideFill);
        DrawLine(RideX, BtnY, RideX + RideW, BtnY, RideBorder, 1.2f);
        DrawLine(RideX + RideW, BtnY, RideX + RideW, BtnY + BtnH, RideBorder, 1.2f);
        DrawLine(RideX + RideW, BtnY + BtnH, RideX, BtnY + BtnH, RideBorder, 1.2f);
        DrawLine(RideX, BtnY + BtnH, RideX, BtnY, RideBorder, 1.2f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bRideActive ? TEXT("RIDING CAM") : TEXT("RIDE MISSILE"),
            RideX + RideW * 0.5f, BtnY + (BtnH - 11.f * S) * 0.5f,
            FLinearColor(1.0f, 0.92f, 0.64f, 1.f), 0.72f * S, false, true);
        RegisterClickRect(RideX, BtnY, RideW, BtnH, TEXT("RideLaunchMissile"), 0, GM->LastLaunchSiloLoc);
        if (bHoverRide)
        {
            HoverTooltipTitle = TEXT("RIDE MISSILE CAMERA");
            HoverTooltipLine1 = TEXT("Lock chase camera onto the launched missile from silo lift-off to impact [ESC exits].");
            HoverTooltipAccent = RideBorder;
        }

        TopCenterBannerY += SiloH + FMath::RoundToFloat(6.f * S);
    }

    int32 HostileCount = 0;
    FVector NearestThreatLoc = FVector::ZeroVector;
    float BestDistSq = TNumericLimits<float>::Max();
    const FVector CamFocus = PC->GetCameraFocusWorld();
    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        if (!M.bHostile) continue;
        ++HostileCount;
        const float D2 = FVector::DistSquared2D(M.WorldLoc, CamFocus);
        if (D2 < BestDistSq)
        {
            BestDistSq = D2;
            NearestThreatLoc = M.WorldLoc;
        }
    }
    if (HostileCount <= 0) return;

    const float BannerH = FMath::Clamp(FMath::RoundToFloat(28.f * S), 22.f, 44.f);
    float MaxBannerW = FMath::Clamp(ActiveCohLayout.TopScoreBarRect.Z + 80.f, 240.f, FMath::RoundToFloat(450.f * S));
    float BX = 0.f;
    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        const float SafeLeft = 310.f;
        const float SafeRight = FMath::Max(SafeLeft + 240.f, ActiveLayout.TopUtilityRect.X - 10.f);
        MaxBannerW = FMath::Min(MaxBannerW, SafeRight - SafeLeft);
        BX = SafeLeft + (SafeRight - SafeLeft - MaxBannerW) * 0.5f;
    }
    else
    {
        BX = FMath::RoundToFloat((Canvas->ClipX - MaxBannerW) * 0.5f);
    }
    const float BY = TopCenterBannerY;
    const float Pulse01 = 0.5f + 0.5f * FMath::Sin(GM->MatchTime * 11.f);

    RegisterPanelBlocker(BX, BY, MaxBannerW, BannerH);
    if (FWW3TacticalHUDHelper::DrawIncomingMissileBanner(Canvas, BX, BY, MaxBannerW, BannerH,
        TEXT("! INCOMING MISSILE STRIKE — EVADE !"), Pulse01, HostileCount, MousePos))
    {
        HoverTooltipTitle = TEXT("INCOMING HOSTILE ORDNANCE");
        HoverTooltipLine1 = FString::Printf(TEXT("%d hostile missile(s) inbound! Click to jump camera to threat."), HostileCount);
        HoverTooltipAccent = FLinearColor(1.0f, 0.30f, 0.18f, 1.f);
    }
    RegisterClickRect(BX, BY, MaxBannerW, BannerH, TEXT("JumpAlert"), 0, NearestThreatLoc);
    TopCenterBannerY += BannerH + FMath::RoundToFloat(6.f * S);
}

void AWW3HUD::DrawPerimeterThreatChevrons()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    if (GM->bInMainMenu || PC->bPhotoMode || GM->WinnerTeam >= 0) return;

    const float ViewW = Canvas->ClipX;
    const float ViewH = Canvas->ClipY;
    if (ViewW < 320.f || ViewH < 240.f) return;

    const float S = ActiveCohLayout.Scale;
    const float TopWarbarBottom = ActiveCohLayout.TopScoreBarRect.Y + ActiveCohLayout.TopScoreBarRect.W;
    const float BottomConsoleTop = FMath::Min(
        ActiveCohLayout.BottomBarRect.Y,
        FMath::Min(FloatingBarTopY, ControlGroupBarTopY));

    // Safe inner perimeter margin: X in [36, W-36], Y in [TopWarbarBottom+26, BottomConsoleTop-26]
    const float SafeLeft = 36.f;
    const float SafeRight = FMath::Max(SafeLeft + 80.f, ViewW - 36.f);
    const float SafeTop = TopWarbarBottom + 26.f;
    const float SafeBot = FMath::Max(SafeTop + 60.f, BottomConsoleTop - 26.f);
    const FVector2D SafeCenter((SafeLeft + SafeRight) * 0.5f, (SafeTop + SafeBot) * 0.5f);

    FVector CamLoc = FVector::ZeroVector;
    FRotator CamRot = FRotator::ZeroRotator;
    PC->GetPlayerViewPoint(CamLoc, CamRot);
    const FRotationMatrix CamMat(CamRot);
    const FVector CamRight = CamMat.GetScaledAxis(EAxis::Y);
    const FVector CamUp = CamMat.GetScaledAxis(EAxis::Z);

    struct FPerimeterThreatEntry
    {
        FVector WorldLoc = FVector::ZeroVector;
        FVector2D EdgePos = FVector2D::ZeroVector;
        FVector2D Dir2D = FVector2D(0.f, -1.f);
        uint8 Kind = 0; // 0 = MSL (crimson), 1 = AIR (amber), 2 = ATK (off-screen urgent alert)
    };

    static constexpr int32 MaxChevrons = 6;
    FPerimeterThreatEntry Entries[MaxChevrons];
    int32 EntryCount = 0;

    const float MinClusterDistSq = FMath::Square(FMath::Clamp(36.f * S, 28.f, 54.f));
    const float BlockerPadX = FMath::Clamp(26.f * S, 20.f, 40.f);
    const float BlockerPadY = FMath::Clamp(18.f * S, 14.f, 28.f);

    auto TryAddThreat = [&](const FVector& WorldLoc, uint8 Kind)
    {
        if (EntryCount >= MaxChevrons || WorldLoc.IsNearlyZero(1.f)) return;

        // Project world position; if already visible inside the safe center playfield viewport, skip edge chevron
        const FVector Proj = Project(WorldLoc);
        const bool bInFrontFinite = (Proj.Z > 0.01f) && FMath::IsFinite(Proj.X) && FMath::IsFinite(Proj.Y);
        if (bInFrontFinite &&
            Proj.X >= SafeLeft && Proj.X <= SafeRight &&
            Proj.Y >= SafeTop  && Proj.Y <= SafeBot)
        {
            return;
        }

        // Resolve outward 2D direction vector from SafeCenter (handles both off-screen front & behind-camera targets)
        FVector2D Dir2D = FVector2D::ZeroVector;
        if (bInFrontFinite)
        {
            Dir2D = FVector2D(Proj.X - SafeCenter.X, Proj.Y - SafeCenter.Y);
        }
        if (Dir2D.SizeSquared() < 1.f)
        {
            const FVector Rel = WorldLoc - CamLoc;
            const float RightDot = FVector::DotProduct(Rel, CamRight);
            const float UpDot = FVector::DotProduct(Rel, CamUp);
            Dir2D = FVector2D(RightDot, -UpDot);
        }
        if (Dir2D.SizeSquared() < 1e-4f)
        {
            Dir2D = FVector2D(0.f, -1.f);
        }
        else
        {
            Dir2D.Normalize();
        }

        // Ray-box intersection from SafeCenter along Dir2D onto [SafeLeft, SafeRight] x [SafeTop, SafeBot]
        const float TX = (Dir2D.X > 1e-4f)
            ? ((SafeRight - SafeCenter.X) / Dir2D.X)
            : ((Dir2D.X < -1e-4f) ? ((SafeLeft - SafeCenter.X) / Dir2D.X) : 1e9f);
        const float TY = (Dir2D.Y > 1e-4f)
            ? ((SafeBot - SafeCenter.Y) / Dir2D.Y)
            : ((Dir2D.Y < -1e-4f) ? ((SafeTop - SafeCenter.Y) / Dir2D.Y) : 1e9f);
        const float TMin = FMath::Max(0.f, FMath::Min(TX, TY));
        FVector2D EdgePos = SafeCenter + Dir2D * TMin;
        EdgePos.X = FMath::Clamp(EdgePos.X, SafeLeft, SafeRight);
        EdgePos.Y = FMath::Clamp(EdgePos.Y, SafeTop, SafeBot);

        // Nudge cleanly around active HUD blockers (Incoming Banner, Killfeed, Minimap, AlertFeed, TestRange Lab)
        // while remaining strictly inside [SafeLeft, SafeRight] x [SafeTop, SafeBot]
        for (int32 Pass = 0; Pass < 2; ++Pass)
        {
            for (const FBox2D& Blk : PanelBlockerRects)
            {
                const float MinX = Blk.Min.X - BlockerPadX;
                const float MaxX = Blk.Max.X + BlockerPadX;
                const float MinY = Blk.Min.Y - BlockerPadY;
                const float MaxY = Blk.Max.Y + BlockerPadY;
                if (EdgePos.X >= MinX && EdgePos.X <= MaxX && EdgePos.Y >= MinY && EdgePos.Y <= MaxY)
                {
                    if (Blk.Max.Y < ViewH * 0.52f)
                    {
                        // Upper banner / top-right killfeed: slide cleanly below blocker
                        EdgePos.Y = FMath::Clamp(Blk.Max.Y + BlockerPadY + 2.f, SafeTop, SafeBot);
                    }
                    else if (Blk.Max.X < ViewW * 0.45f)
                    {
                        // Bottom-left minimap / alert feed: lift above or shift right cleanly
                        if (EdgePos.X <= SafeLeft + 28.f)
                        {
                            EdgePos.Y = FMath::Clamp(Blk.Min.Y - BlockerPadY - 2.f, SafeTop, SafeBot);
                        }
                        else
                        {
                            EdgePos.X = FMath::Clamp(Blk.Max.X + BlockerPadX + 2.f, SafeLeft, SafeRight);
                        }
                    }
                    else
                    {
                        // Bottom console / right dock: lift cleanly above blocker
                        EdgePos.Y = FMath::Clamp(Blk.Min.Y - BlockerPadY - 2.f, SafeTop, SafeBot);
                    }
                }
            }
        }

        EdgePos.X = FMath::Clamp(EdgePos.X, SafeLeft, SafeRight);
        EdgePos.Y = FMath::Clamp(EdgePos.Y, SafeTop, SafeBot);

        // Final strict zero-overlap verification against active HUD panel blockers
        for (const FBox2D& Blk : PanelBlockerRects)
        {
            if (EdgePos.X >= Blk.Min.X - 10.f && EdgePos.X <= Blk.Max.X + 10.f &&
                EdgePos.Y >= Blk.Min.Y - 10.f && EdgePos.Y <= Blk.Max.Y + 10.f)
            {
                return;
            }
        }

        // Deduplicate tightly clustered edge chevrons of the same threat class
        for (int32 ei = 0; ei < EntryCount; ++ei)
        {
            if (Entries[ei].Kind == Kind && FVector2D::DistSquared(Entries[ei].EdgePos, EdgePos) < MinClusterDistSq)
            {
                return;
            }
        }

        FPerimeterThreatEntry& Out = Entries[EntryCount++];
        Out.WorldLoc = WorldLoc;
        Out.EdgePos = EdgePos;
        Out.Dir2D = Dir2D;
        Out.Kind = Kind;
    };

    // Priority 1: Hostile airborne cruise & ballistic missiles (always early-warning visible, crimson MSL)
    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        if (EntryCount >= MaxChevrons) break;
        if (!M.bHostile) continue;
        TryAddThreat(M.WorldLoc, 0);
    }

    // Priority 2: Off-screen visible hostile aircraft (AWW3Entity + Mass ECS air units, amber AIR)
    UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>();
    if (EntryCount < MaxChevrons)
    {
        for (AWW3Entity* E : GM->Entities)
        {
            if (EntryCount >= MaxChevrons) break;
            if (!E || !E->IsAlive() || E->Team == PC->PlayerTeam) continue;
            if (E->Def.Category != EWW3Category::Aircraft) continue;
            const FVector Loc = E->GetActorLocation();
            if (FoW && !FoW->IsLocationVisible(Loc)) continue;
            TryAddThreat(Loc, 1);
        }
    }
    if (EntryCount < MaxChevrons)
    {
        for (const UWW3MassBattleSubsystem::FUnitSummary& U : CachedMassSnap)
        {
            if (EntryCount >= MaxChevrons) break;
            if (U.TeamId == PC->PlayerTeam || U.UnitClass != EWW3MassUnitClass::Aircraft) continue;
            if (FoW && !FoW->IsLocationVisible(U.WorldPos)) continue;
            TryAddThreat(U.WorldPos, 1);
        }
    }

    // Priority 3: Active urgent off-screen combat/strike tactical alerts (amber-crimson ATK)
    if (EntryCount < MaxChevrons)
    {
        for (const FWW3TacticalAlert& A : GM->TacticalAlerts)
        {
            if (EntryCount >= MaxChevrons) break;
            if (A.WorldLoc.IsNearlyZero(1.f)) continue;
            const float AlertAge = FMath::Max(0.f, A.TotalTime - A.TimeRemaining);
            if (AlertAge > 5.5f) continue;

            const bool bUrgentAlert =
                A.Title.Contains(TEXT("ATTACK"), ESearchCase::IgnoreCase) ||
                A.Title.Contains(TEXT("MISSILE"), ESearchCase::IgnoreCase) ||
                A.Title.Contains(TEXT("STRIKE"), ESearchCase::IgnoreCase) ||
                A.Title.Contains(TEXT("SUPERWEAPON"), ESearchCase::IgnoreCase) ||
                A.Title.Contains(TEXT("INCOMING"), ESearchCase::IgnoreCase) ||
                A.Title.Contains(TEXT("LOST"), ESearchCase::IgnoreCase);
            if (!bUrgentAlert) continue;

            TryAddThreat(A.WorldLoc, 2);
        }
    }

    if (EntryCount <= 0) return;

    // Zero-allocation static tags & pulsing draw pass
    static const FString TagMSL(TEXT("MSL"));
    static const FString TagAIR(TEXT("AIR"));
    static const FString TagATK(TEXT("ATK"));
    const FLinearColor ColMSL(1.0f, 0.20f, 0.16f, 1.f);
    const FLinearColor ColAIR(1.0f, 0.72f, 0.16f, 1.f);
    const FLinearColor ColATK(0.98f, 0.44f, 0.18f, 1.f);

    const float PulseFast = 0.5f + 0.5f * FMath::Sin(GM->MatchTime * 10.5f);
    const float PulseMed  = 0.5f + 0.5f * FMath::Sin(GM->MatchTime * 6.5f);
    const float HitHalf = FMath::Clamp(18.f * S, 14.f, 26.f);

    for (int32 i = 0; i < EntryCount; ++i)
    {
        const FPerimeterThreatEntry& Item = Entries[i];
        const bool bIsMissile = (Item.Kind == 0);
        const bool bIsAir = (Item.Kind == 1);
        const FString& Tag = bIsMissile ? TagMSL : (bIsAir ? TagAIR : TagATK);
        const FLinearColor& Col = bIsMissile ? ColMSL : (bIsAir ? ColAIR : ColATK);
        const float Pulse = bIsMissile ? PulseFast : PulseMed;

        FWW3TacticalHUDHelper::DrawPerimeterThreatChevron(
            Canvas, Item.EdgePos, Item.Dir2D, Tag, Col, Pulse, S, bIsMissile);
        RegisterClickRect(Item.EdgePos.X - HitHalf, Item.EdgePos.Y - HitHalf, HitHalf * 2.f, HitHalf * 2.f,
            TEXT("JumpAlert"), i, Item.WorldLoc);
    }
}

void AWW3HUD::DrawTacticalKillfeed()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas || KillfeedEntries.Num() == 0) return;

    // Avoid overlapping Map Editor dock when active on the right edge
    if (GM->bMapEditorActive) return;

    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float S = ActiveCohLayout.Scale;
    const float RightMargin = FMath::RoundToFloat(10.f * S);
    const float FeedW = FMath::Clamp(FMath::RoundToFloat(280.f * S), 200.f, FMath::RoundToFloat(460.f * S));
    const float FeedX = FMath::Max(8.f, Canvas->ClipX - FeedW - RightMargin);
    const float DevTopOff = IsDevUIEnabled() ? (ActiveLayout.TopUtilityRect.Y + ActiveLayout.TopUtilityRect.W + (bShowExtraToolsRow ? 30.f : 6.f)) : FMath::RoundToFloat(10.f * S);
    float CurY = DevTopOff;
    const float RowH = FMath::Clamp(FMath::RoundToFloat(22.f * S), 18.f, 38.f);
    const float RowGap = FMath::Clamp(FMath::RoundToFloat(3.f * S), 2.f, 6.f);
    const float MaxBottomY = ActiveCohLayout.BottomBarRect.Y - 12.f;

    const float Now = GM->MatchTime;
    const int32 ShowN = FMath::Min(KillfeedEntries.Num(), 4);
    for (int32 i = 0; i < ShowN; ++i)
    {
        if (CurY + RowH > MaxBottomY) break;
        const FWW3KillfeedEntry& E = KillfeedEntries[i];
        const float Age = FMath::Max(0.f, Now - E.SpawnTime);
        const float Rem = E.Duration - Age;
        if (Rem <= 0.f) continue;

        const float FadeIn = FMath::Clamp(Age / 0.22f, 0.f, 1.f);
        const float FadeOut = FMath::Clamp(Rem / 1.5f, 0.f, 1.f);
        const float Alpha = FadeIn * FadeOut;

        RegisterPanelBlocker(FeedX, CurY, FeedW, RowH);
        const bool bHovered = FWW3TacticalHUDHelper::DrawKillfeedRow(
            Canvas, FeedX, CurY, FeedW, RowH,
            E.Tag, E.Headline, E.LeftTickColor, E.RightTickColor,
            Alpha, MousePos, E.bUrgent);
        if (!E.WorldLoc.IsNearlyZero())
        {
            RegisterClickRect(FeedX, CurY, FeedW, RowH, TEXT("JumpAlert"), i, E.WorldLoc);
            if (bHovered)
            {
                HoverTooltipTitle = E.Headline;
                HoverTooltipLine1 = TEXT("Click to snap tactical camera to combat event.");
                HoverTooltipAccent = E.LeftTickColor;
            }
        }
        CurY += RowH + RowGap;
    }
}

void AWW3HUD::DrawControlGroupBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;

    UWW3CommandRouterSubsystem* Router = PC->GetCommandRouter();
    if (!Router) return;

    struct FActiveGroupPill
    {
        int32 GroupIdx = 1;
        int32 LiveCount = 0;
        bool bSelected = false;
        FName RepKey = NAME_None;
        EWW3Category RepCat = EWW3Category::Infantry;
        FString RepName;
    };

    TArray<FActiveGroupPill, TInlineAllocator<9>> ActiveGroups;
    const int32 TotalRouterSelected = Router->GetSelectedCount();

    for (int32 g = 1; g <= 9; ++g)
    {
        if (Router->GetControlGroupCount(g) <= 0) continue;

        CachedGroupMembers.Reset();
        if (!Router->RecallControlGroup(g, CachedGroupMembers) || CachedGroupMembers.Num() == 0) continue;

        int32 LiveCount = 0;
        int32 SelectedInGroup = 0;
        FName RepKey = NAME_None;
        EWW3Category RepCat = EWW3Category::Infantry;
        FString RepName;

        for (const FWW3UnitHandle& H : CachedGroupMembers)
        {
            if (H.Kind == EWW3SimEntityKind::MassUnit)
            {
                for (const UWW3MassBattleSubsystem::FUnitSummary& U : CachedMassSnap)
                {
                    if (U.DeterministicId == H.DeterministicId)
                    {
                        ++LiveCount;
                        if (U.bSelected) ++SelectedInGroup;
                        if (RepKey.IsNone())
                        {
                            switch (U.UnitClass)
                            {
                            case EWW3MassUnitClass::HeavyArmor:   RepKey = TEXT("tank"); RepCat = EWW3Category::Vehicle;  RepName = TEXT("Armor"); break;
                            case EWW3MassUnitClass::LightVehicle: RepKey = TEXT("jeep"); RepCat = EWW3Category::Vehicle;  RepName = TEXT("Light Armor"); break;
                            case EWW3MassUnitClass::Artillery:    RepKey = TEXT("arty"); RepCat = EWW3Category::Vehicle;  RepName = TEXT("Artillery"); break;
                            case EWW3MassUnitClass::Aircraft:     RepKey = TEXT("jet");  RepCat = EWW3Category::Aircraft; RepName = TEXT("Air Wing"); break;
                            default:                              RepKey = TEXT("inf");  RepCat = EWW3Category::Infantry; RepName = TEXT("Infantry"); break;
                            }
                        }
                        break;
                    }
                }
            }
            else
            {
                for (AWW3Entity* E : GM->Entities)
                {
                    if (E && E->IsAlive() && E->GetUniqueID() == H.DeterministicId)
                    {
                        ++LiveCount;
                        if (E->bSelected) ++SelectedInGroup;
                        if (RepKey.IsNone())
                        {
                            RepKey = E->Def.Key;
                            RepCat = E->Def.Category;
                            RepName = E->Def.Name;
                        }
                        break;
                    }
                }
            }
        }

        if (LiveCount > 0)
        {
            FActiveGroupPill Pill;
            Pill.GroupIdx = g;
            Pill.LiveCount = LiveCount;
            Pill.bSelected = (SelectedInGroup == LiveCount && TotalRouterSelected > 0 && TotalRouterSelected <= LiveCount);
            Pill.RepKey = RepKey;
            Pill.RepCat = RepCat;
            Pill.RepName = RepName.IsEmpty() ? TEXT("Combat Group") : RepName;
            ActiveGroups.Add(Pill);
        }
    }

    // Keep completely hidden when no control groups 1..9 contain live units (zero opening-screen clutter!)
    if (ActiveGroups.Num() == 0)
    {
        ControlGroupBarTopY = ActiveCohLayout.BottomBarRect.Y;
        return;
    }

    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // Anchored cleanly directly above the CoH bottom dock over the center selection section
    const float S = ActiveCohLayout.Scale;
    const float BarX = ActiveCohLayout.CallInStripRect.X;
    const float MaxBarW = ActiveCohLayout.CallInStripRect.Z;
    const float MaxBarX = BarX + MaxBarW;
    const float PillH = FMath::Clamp(FMath::RoundToFloat(24.f * S), 20.f, 44.f);
    const float BaseY = ActiveCohLayout.BottomBarRect.Y - PillH - FMath::RoundToFloat(4.f * S);
    const float PillGap = FMath::Clamp(FMath::RoundToFloat(4.f * S), 3.f, 7.f);

    const float IdealPillW = FMath::Clamp(FMath::RoundToFloat(58.f * S), 42.f, 94.f);
    const float SingleRowFitW = (MaxBarW - PillGap * FMath::Max(0, ActiveGroups.Num() - 1)) / static_cast<float>(ActiveGroups.Num());
    const float MinCompactW = FMath::Clamp(FMath::RoundToFloat(40.f * S), 34.f, 64.f);
    const float PillW = (SingleRowFitW >= MinCompactW) ? FMath::Min(IdealPillW, SingleRowFitW) : IdealPillW;

    float X = BarX;
    float CurY = BaseY;
    ControlGroupBarTopY = BaseY;

    for (const FActiveGroupPill& G : ActiveGroups)
    {
        if (X + PillW > MaxBarX + 0.5f && X > BarX)
        {
            RegisterPanelBlocker(BarX, CurY, (X - PillGap) - BarX, PillH);
            X = BarX;
            CurY -= (PillH + PillGap);
            ControlGroupBarTopY = FMath::Min(ControlGroupBarTopY, CurY);
        }

        UTexture2D* ClassIcon = G.RepKey.IsNone() ? nullptr : GetRootedCommandIcon(GM, G.RepKey, G.RepCat);
        FString FallbackGlyph = TEXT("I");
        if (G.RepCat == EWW3Category::Vehicle)       FallbackGlyph = TEXT("V");
        else if (G.RepCat == EWW3Category::Aircraft) FallbackGlyph = TEXT("A");
        else if (G.RepCat == EWW3Category::Naval)    FallbackGlyph = TEXT("N");
        else if (G.RepCat == EWW3Category::Building) FallbackGlyph = TEXT("B");

        if (FWW3TacticalHUDHelper::DrawControlGroupPill(Canvas, G.GroupIdx, G.LiveCount, X, CurY, PillW, PillH,
            MousePos, G.bSelected, ClassIcon, FallbackGlyph))
        {
            HoverTooltipTitle = FString::Printf(TEXT("CONTROL GROUP [%d]  —  %d UNIT(S)"), G.GroupIdx, G.LiveCount);
            HoverTooltipLine1 = FString::Printf(TEXT("Lead: %s  |  Click: Select  |  Double-Click: Focus Camera"), *G.RepName);
            HoverTooltipLine2 = TEXT("Ctrl+1..9: Assign selection  |  Shift+1..9: Append selection");
            HoverTooltipAccent = FLinearColor(0.98f, 0.84f, 0.32f, 1.f);
        }
        RegisterClickRect(X, CurY, PillW, PillH, TEXT("ControlGroup"), G.GroupIdx);
        X += PillW + PillGap;
    }

    if (X > BarX)
    {
        RegisterPanelBlocker(BarX, CurY, (X - PillGap) - BarX, PillH);
    }
}

void AWW3HUD::DrawTacticalAlertFeed()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || GM->TacticalAlerts.Num() == 0) return;

    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float S = ActiveCohLayout.Scale;
    const float FeedX = ActiveCohLayout.EventNotifyRect.X;
    const float FeedW = ActiveCohLayout.EventNotifyRect.Z;
    float CurY = ActiveCohLayout.EventNotifyRect.Y;
    const float RowH = FMath::Clamp(FMath::RoundToFloat(28.f * S), 22.f, 56.f);
    const float RowGap = FMath::Max(3.f, FMath::RoundToFloat(4.f * S));

    // CoH-style concise ALL-CAPS event phrasing helper
    auto FormatCohAlert = [](const FWW3TacticalAlert& A) -> FString
    {
        const FString TL = A.Title.ToLower();
        if (TL.Contains(TEXT("town")) || TL.Contains(TEXT("sector")) || TL.Contains(TEXT("captur")) || TL.Contains(TEXT("lost")))
        {
            return TEXT("LOSING TERRITORY!");
        }
        if (TL.Contains(TEXT("tank")) || TL.Contains(TEXT("vehicle")) || TL.Contains(TEXT("armor")) || TL.Contains(TEXT("truck")))
        {
            return TEXT("VEHICLE ATTACKED!");
        }
        if (TL.Contains(TEXT("infantry")) || TL.Contains(TEXT("squad")) || TL.Contains(TEXT("unit")) || TL.Contains(TEXT("attack")) || TL.Contains(TEXT("contact")))
        {
            return TEXT("INFANTRY ATTACKED!");
        }
        if (TL.Contains(TEXT("base")) || TL.Contains(TEXT("building")) || TL.Contains(TEXT("hq")) || TL.Contains(TEXT("structure")))
        {
            return TEXT("BASE UNDER ATTACK!");
        }
        return A.Title.ToUpper();
    };

    int32 Drawn = 0;
    for (int32 i = 0; i < GM->TacticalAlerts.Num() && Drawn < 4; ++i)
    {
        const FWW3TacticalAlert& A = GM->TacticalAlerts[i];
        // Enforce 6s CoH fade-out window
        const float AgeSec = FMath::Max(0.f, A.TotalTime - A.TimeRemaining);
        if (AgeSec >= 6.0f) continue;
        const float Alpha = (AgeSec > 4.5f) ? FMath::Clamp((6.0f - AgeSec) / 1.5f, 0.f, 1.f) : 1.f;

        const FString Headline = FormatCohAlert(A);
        RegisterPanelBlocker(FeedX, CurY, FeedW, RowH);
        if (FWW3CohHudDraw::DrawEventNotificationRow(Canvas, FeedX, CurY, FeedW, RowH, Tex, Headline, A.Accent, Alpha, MousePos, S))
        {
            HoverTooltipTitle = A.Title.ToUpper();
            HoverTooltipLine1 = A.Detail;
            HoverTooltipLine2 = TEXT("Click to jump camera to event.");
            HoverTooltipAccent = FLinearColor(0.95f, 0.78f, 0.16f, 1.f);
            LastHoveredButtonRect = FVector4(FeedX, CurY, FeedW, RowH);
        }
        RegisterClickRect(FeedX, CurY, FeedW, RowH, TEXT("JumpAlert"), i, A.WorldLoc);
        CurY += RowH + RowGap;
        ++Drawn;
    }
}

void AWW3HUD::DrawBottomConsole()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);

    // Continuous heavy dark cast-gunmetal bottom dock plate spanning full viewport width
    const FVector4& BR = ActiveCohLayout.BottomBarRect;
    RegisterPanelBlocker(BR.X, BR.Y, BR.Z, BR.W);
    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, BR.X, BR.Y, BR.Z, BR.W, Tex, true, 0.92f);

    DrawCohResourceStack(Tex);
    DrawCohCallInStrip(Tex);
    DrawCohSelectionCard(Tex);
    DrawCohCommandGrid(Tex);
}

void AWW3HUD::DrawCohResourceStack(const FWW3CohHudTexSet& Tex)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!T) return;

    const FVector4& R = ActiveCohLayout.ResourceStackRect;
    const float S = ActiveCohLayout.Scale;
    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, R.X, R.Y, R.Z, R.W, Tex, true, 0.98f);

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const float Pad = FMath::RoundToFloat(5.f * S);
    const float Gap = FMath::RoundToFloat(4.f * S);
    const float PopH = FMath::RoundToFloat(24.f * S);
    const float MomH = FMath::RoundToFloat(18.f * S);
    const float RowsH = FMath::Max(48.f, R.W - Pad * 2.f - PopH - MomH - Gap * 2.f);
    const float RowH = (RowsH - Gap * 2.f) / 3.f;
    const float InnerW = R.Z - Pad * 2.f;

    const bool bLowPower = T->HasLowPower();
    const int32 PowerBal = T->PowerBalance();
    const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
    const int32 CurGP = TechSys ? TechSys->GetGeneralPoints(PC->PlayerTeam) : T->GeneralPoints;
    const float CdMul = (T->ActivePosture == EWW3StrategicPosture::DeepStrike) ? 1.25f : 1.f;

    auto DrawResRow = [&](int32 RowIdx, UTexture2D* Icon, const TCHAR* Glyph, const FString& ValStr,
                          const FString& RateStr, const FLinearColor& ValCol, const FLinearColor& RateCol,
                          const FString& TipT, const FString& Tip1, const FString& Tip2)
    {
        const float RX = R.X + Pad;
        const float RY = R.Y + Pad + RowIdx * (RowH + Gap);
        FWW3CohHudDraw::DrawInsetBox(Canvas, RX, RY, InnerW, RowH, FLinearColor(0.025f, 0.028f, 0.034f, 0.96f));

        const float IcSz = FMath::Clamp(RowH - 6.f * S, 16.f, 52.f);
        const float IcY = RY + (RowH - IcSz) * 0.5f;
        if (IsTextureReadyForCanvas(Icon))
        {
            FWW3CohHudDraw::DrawTex(Canvas, Icon, RX + 3.f * S, IcY, IcSz, IcSz, FLinearColor::White);
        }
        else
        {
            FWW3CohHudDraw::DrawFilledCircle(Canvas, RX + 3.f * S + IcSz * 0.5f, IcY + IcSz * 0.5f, IcSz * 0.44f, FLinearColor(0.18f, 0.20f, 0.24f, 0.96f), 16);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Glyph, RX + 3.f * S + IcSz * 0.5f, IcY + 2.f * S, ValCol, 0.56f * S, false, true);
        }

        const float TxtX = RX + IcSz + 6.f * S;
        const float VScale = FMath::Clamp(1.02f * S, 0.74f, 1.96f);
        const float RScale = FMath::Clamp(0.78f * S, 0.58f, 1.48f);
        const FVector2D RSz = FWW3TacticalHUDHelper::MeasureText(Canvas, RateStr, RScale);
        const float RateX = RX + InnerW - 6.f * S - RSz.X;
        const float MaxValW = FMath::Max(24.f, RateX - TxtX - 4.f * S);
        const FString SafeVal = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, ValStr, MaxValW, VScale);
        const FVector2D VSz = FWW3TacticalHUDHelper::MeasureText(Canvas, SafeVal, VScale);
        const float MidY = RY + (RowH - VSz.Y) * 0.44f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SafeVal, TxtX, MidY, ValCol, VScale);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, RateStr, RateX,
            RY + (RowH - RSz.Y) * 0.48f, RateCol, RScale);

        if (MX >= RX && MX <= RX + InnerW && MY >= RY && MY <= RY + RowH)
        {
            HoverTooltipTitle = TipT;
            HoverTooltipLine1 = Tip1;
            HoverTooltipLine2 = Tip2;
            HoverTooltipAccent = ValCol;
            LastHoveredButtonRect = FVector4(RX, RY, InnerW, RowH);
        }
    };

    const FLinearColor ManpowerCol = FLinearColor::FromSRGBColor(FColor(0x78, 0xF5, 0x8C, 255));
    const FLinearColor MunitionsCol = FLinearColor::FromSRGBColor(FColor(0xFF, 0xD9, 0x66, 255));
    const FLinearColor FuelCol = FLinearColor::FromSRGBColor(FColor(0x78, 0xCC, 0xFF, 255));

    // Row 1: Manpower -> War Funds (+income/s)
    const bool bTestRangeMode = (GM->MatchMode == EWW3MatchMode::TestRange);
    DrawResRow(0, Tex.IconManpower, TEXT("$"),
        bTestRangeMode ? FString(TEXT("UNLIMITED")) : FString::Printf(TEXT("%d"), FMath::FloorToInt(T->Funds)),
        bTestRangeMode ? FString() : FString::Printf(TEXT("+%d"), FMath::Max(0, FMath::RoundToInt(T->LastIncomePerSec))),
        ManpowerCol,
        bLowPower ? FLinearColor::FromSRGBColor(FColor(0xFF, 0xAA, 0x44, 255)) : FLinearColor::FromSRGBColor(FColor(0x96, 0xFF, 0xA8, 255)),
        TEXT("MANPOWER / WAR FUNDS"),
        bTestRangeMode ? FString(TEXT("Funds: UNLIMITED (Test Range)")) : FString::Printf(TEXT("Funds: $%d  |  Income: +$%.1f/s"), FMath::FloorToInt(T->Funds), T->LastIncomePerSec),
        bLowPower ? TEXT("LOW POWER! Air defense, Strike Center, Airfield & Radar offline.") : TEXT("Used to construct structures and train squads."));

    // Row 2: Munitions -> Battle/Command Points (+rate)
    DrawResRow(1, Tex.IconMunitions, TEXT("M"),
        FString::Printf(TEXT("%d"), FMath::FloorToInt(T->BattlePoints)),
        FString::Printf(TEXT("+%d"), FMath::Max(0, FMath::RoundToInt(0.85f * CdMul))),
        MunitionsCol,
        FLinearColor::FromSRGBColor(FColor(0xFF, 0xE6, 0x8C, 255)),
        TEXT("MUNITIONS / COMMAND"),
        FString::Printf(TEXT("Battle Pts: %d  |  General Pts (GP): %d"), FMath::FloorToInt(T->BattlePoints), CurGP),
        TEXT("Tracks operational readiness and commander progression."));

    // Row 3: Fuel -> Diesel Power Grid (made + surplus/deficit)
    const float LowPulse = bLowPower ? (0.5f + 0.5f * FMath::Sin(RealSec * 6.8f)) : 0.f;
    DrawResRow(2, Tex.IconFuel, TEXT("F"),
        FString::Printf(TEXT("%d"), T->PowerMade),
        FString::Printf(TEXT("%+d"), PowerBal),
        bLowPower ? FLinearColor(1.f, 0.34f + 0.25f * LowPulse, 0.26f, 1.f) : FuelCol,
        bLowPower ? FLinearColor(1.f, 0.34f + 0.25f * LowPulse, 0.26f, 1.f) : FLinearColor::FromSRGBColor(FColor(0x9A, 0xE0, 0xFF, 255)),
        TEXT("FUEL / POWER GRID"),
        FString::Printf(TEXT("Power Made: %d  |  Used: %d  |  Net: %+d"), T->PowerMade, T->PowerUsed, PowerBal),
        bLowPower ? TEXT("BROWNOUT! Build a Power Generator immediately.") : TEXT("Positive grid margin maintains full build & radar speed."));

    // War Momentum strip (0..100% -> 20s SURGE +12% DMG/ROF)
    {
        const float MomPct = TechSys ? FMath::Clamp(TechSys->GetMomentum(PC->PlayerTeam), 0.f, 100.f) : 0.f;
        const bool bSurgeActive = TechSys && TechSys->IsMomentumSurgeActive(PC->PlayerTeam);
        const float SurgeRem = TechSys ? FMath::Max(0.f, TechSys->GetMomentumSurgeRemaining(PC->PlayerTeam)) : 0.f;
        const float MomY = R.Y + Pad + RowsH + Gap;
        const float MomX = R.X + Pad;
        FWW3CohHudDraw::DrawInsetBox(Canvas, MomX, MomY, InnerW, MomH, FLinearColor(0.020f, 0.023f, 0.028f, 0.97f));
        const float FillFrac = bSurgeActive ? FMath::Clamp(SurgeRem / 20.f, 0.f, 1.f) : (MomPct / 100.f);
        const float SurgePulse = bSurgeActive ? (0.5f + 0.5f * FMath::Sin(RealSec * 8.0f)) : 0.f;
        const FLinearColor MomBarCol = bSurgeActive
            ? FLinearColor(1.0f, 0.42f + 0.28f * SurgePulse, 0.14f, 0.92f)
            : FLinearColor(0.92f, 0.66f, 0.22f, 0.78f);
        if (FillFrac > 0.01f)
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, MomX + 2.f, MomY + 2.f, FMath::Max(2.f, (InnerW - 4.f) * FillFrac), FMath::Max(2.f, MomH - 4.f), MomBarCol);
        }
        const FString MomLabel = bSurgeActive
            ? FString::Printf(TEXT("SURGE %.0fs +12%% DMG/ROF"), SurgeRem)
            : FString::Printf(TEXT("MOMENTUM %.0f%%"), MomPct);
        const float MomTxtScale = FMath::Clamp(0.68f * S, 0.56f, 1.24f);
        const FString SafeMom = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MomLabel, InnerW - 8.f * S, MomTxtScale);
        const FVector2D MomSz = FWW3TacticalHUDHelper::MeasureText(Canvas, SafeMom, MomTxtScale);
        const FLinearColor MomTxtCol = bSurgeActive
            ? FLinearColor(1.0f, 0.92f, 0.62f, 1.f)
            : FLinearColor::FromSRGBColor(FColor(0xF6, 0xEC, 0xD4, 255));
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SafeMom, MomX + InnerW * 0.5f, MomY + (MomH - MomSz.Y) * 0.46f, MomTxtCol, MomTxtScale, false, true);
        if (MX >= MomX && MX <= MomX + InnerW && MY >= MomY && MY <= MomY + MomH)
        {
            HoverTooltipTitle = bSurgeActive ? TEXT("WAR MOMENTUM SURGE ACTIVE!") : TEXT("WAR MOMENTUM");
            HoverTooltipLine1 = bSurgeActive
                ? FString::Printf(TEXT("SURGE: %.1fs remaining — +12%% Damage & +12%% Fire Rate."), SurgeRem)
                : FString::Printf(TEXT("Momentum: %.0f%% (Builds from combat kills & sector captures)."), MomPct);
            HoverTooltipLine2 = TEXT("At 100% triggers a 20s War Momentum Surge (+12% DMG / ROF).");
            HoverTooltipAccent = bSurgeActive ? FLinearColor(1.0f, 0.44f, 0.16f, 1.f) : FLinearColor(0.95f, 0.72f, 0.24f, 1.f);
            LastHoveredButtonRect = FVector4(MomX, MomY, InnerW, MomH);
        }
    }

    // Bottom Pop Cap row ("POP x/200")
    const float PY = R.Y + R.W - Pad - PopH;
    const float PX = R.X + Pad;
    FWW3CohHudDraw::DrawInsetBox(Canvas, PX, PY, InnerW, PopH, FLinearColor(0.020f, 0.023f, 0.028f, 0.97f));
    const int32 PopUsed = GM->GetTeamPopUsed(PC->PlayerTeam, true);
    const int32 PopCap = FMath::Max(1, GM->GetTeamPopCap(PC->PlayerTeam));
    const float PopRatio = static_cast<float>(PopUsed) / static_cast<float>(PopCap);
    const FLinearColor PopCol = (PopUsed >= PopCap)
        ? FLinearColor(1.f, 0.30f + 0.24f * (0.5f + 0.5f * FMath::Sin(RealSec * 6.8f)), 0.24f, 1.f)
        : ((PopRatio >= 0.85f) ? MunitionsCol : FLinearColor::FromSRGBColor(FColor(0xF6, 0xF4, 0xEC, 255)));

    const float PopIcSz = FMath::Clamp(PopH - 6.f * S, 14.f, 36.f);
    if (IsTextureReadyForCanvas(Tex.IconPop))
    {
        FWW3CohHudDraw::DrawTex(Canvas, Tex.IconPop, PX + 4.f * S, PY + (PopH - PopIcSz) * 0.5f, PopIcSz, PopIcSz, FLinearColor::White);
    }
    const FString PopStr = FString::Printf(TEXT("POP %d/%d"), PopUsed, PopCap);
    const float PScale = FMath::Clamp(0.84f * S, 0.64f, 1.56f);
    const FVector2D PopSz = FWW3TacticalHUDHelper::MeasureText(Canvas, PopStr, PScale);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas,
        FWW3TacticalHUDHelper::TruncateToWidth(Canvas, PopStr, FMath::Max(32.f, InnerW - PopIcSz - 10.f * S), PScale),
        PX + PopIcSz + 7.f * S, PY + (PopH - PopSz.Y) * 0.46f, PopCol, PScale);
}

void AWW3HUD::DrawCohCallInStrip(const FWW3CohHudTexSet& Tex)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    const FVector4& R = ActiveCohLayout.CallInStripRect;
    const float S = ActiveCohLayout.Scale;
    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, R.X, R.Y, R.Z, R.W, Tex, true, 0.96f);

    const float Pad = FMath::RoundToFloat(4.f * S);
    const float Gap = FMath::Max(2.f, FMath::RoundToFloat(3.f * S));
    const float SlotH = FMath::Max(22.f, R.W - Pad * 2.f);
    const float SlotW = SlotH;
    const float FlagW = FMath::RoundToFloat(SlotH * 1.15f);
    const float SlotY = R.Y + Pad;

    // Faction flag crest on the left of the call-in strip (machined steel bezel, zero cyan)
    UTexture2D* FlagTex = GetRootedFlagTexture(GM, F->Key);
    const FLinearColor SteelRimCol = FLinearColor::FromSRGBColor(FColor(0x6A, 0x71, 0x78, 255));
    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, FlagTex, R.X + Pad, SlotY, FlagW, SlotH, SteelRimCol);
    if (!FlagTex)
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, F->Key.ToString().Left(2).ToUpper(),
            R.X + Pad + FlagW * 0.5f, SlotY + SlotH * 0.25f, FLinearColor::White, 0.56f * S, false, true);
    }

    // Reserve right end for wide non-overlapping match utility buttons (STATS / PAUSE / MENU)
    const float UtilH = SlotH;
    const float UtilW = FMath::RoundToFloat(58.f * S);
    const float UtilTotalW = UtilW * 3.f + Gap * 2.f;
    float UX = R.X + R.Z - Pad - UtilTotalW;
    auto DrawStripUtil = [&](const TCHAR* Lbl, const TCHAR* Hk, bool bOn, FName Act, const TCHAR* TipT, const TCHAR* Tip1, const FLinearColor& Acc)
    {
        const bool bHoverUtil = (MousePos.X >= UX && MousePos.X <= UX + UtilW && MousePos.Y >= SlotY && MousePos.Y <= SlotY + UtilH);
        const FLinearColor SlotBg = bOn
            ? FLinearColor::FromSRGBColor(FColor(0x18, 0x1D, 0x22, 248))
            : (bHoverUtil ? FLinearColor::FromSRGBColor(FColor(0x30, 0x36, 0x3C, 248)) : FLinearColor::FromSRGBColor(FColor(0x22, 0x27, 0x2C, 248)));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, UX + 1.f, SlotY + 1.f, FMath::Max(1.f, UtilW - 2.f), FMath::Max(1.f, UtilH - 2.f), SlotBg);

        UTexture2D* BgUtilTex = bOn ? Tex.BtnPressed : (bHoverUtil ? Tex.BtnHover : Tex.BtnNormal);
        if (IsTextureReadyForCanvas(BgUtilTex))
        {
            FWW3CohHudDraw::DrawTex(Canvas, BgUtilTex, UX + 1.f, SlotY + 1.f, FMath::Max(1.f, UtilW - 2.f), FMath::Max(1.f, UtilH - 2.f),
                FLinearColor(0.94f, 0.93f, 0.89f, 0.48f));
        }

        // Subtle dark upper hotkey strip so top hotkey & bottom label sit in clean distinct rows
        const float TopStripH = FMath::RoundToFloat(FMath::Clamp(UtilH * 0.38f, 14.f, 20.f * S));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, UX + 2.f, SlotY + 2.f, FMath::Max(1.f, UtilW - 4.f), TopStripH,
            FLinearColor(0.008f, 0.010f, 0.014f, 0.86f));

        // Machined gunmetal / brass bevel rim
        const FLinearColor RimOuter = FLinearColor::FromSRGBColor(FColor(0x0B, 0x0D, 0x10, 255));
        const FLinearColor RimTop = bHoverUtil
            ? FLinearColor::FromSRGBColor(FColor(0xFF, 0xDF, 0x70, 255))
            : (bOn ? FLinearColor::FromSRGBColor(FColor(0xC8, 0xA8, 0x56, 255)) : FLinearColor::FromSRGBColor(FColor(0x6E, 0x76, 0x80, 245)));
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX, SlotY, UX + UtilW, SlotY, RimOuter, 1.8f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX, SlotY, UX, SlotY + UtilH, RimOuter, 1.8f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX + 1.3f, SlotY + 1.3f, UX + UtilW - 1.3f, SlotY + 1.3f, RimTop, bHoverUtil ? 2.0f : 1.4f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX + 1.3f, SlotY + 1.3f, UX + 1.3f, SlotY + UtilH - 1.3f, RimTop, 1.3f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX, SlotY + UtilH, UX + UtilW, SlotY + UtilH, RimOuter, 2.0f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, UX + UtilW, SlotY, UX + UtilW, SlotY + UtilH, RimOuter, 1.9f);
        if (bOn || bHoverUtil)
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, UX + 2.f, SlotY + UtilH - 3.f, FMath::Max(1.f, UtilW - 4.f), 2.f,
                FLinearColor::FromSRGBColor(FColor(0xFF, 0xDA, 0x64, 255)));
        }

        // Top row: crisp bright gold hotkey; Bottom row: crisp bright white label with clean padding
        const float HkScale = FMath::Clamp(0.86f * S, 0.80f, 1.18f);
        const float LblScale = FMath::Clamp(0.90f * S, 0.82f, 1.24f);
        const FVector2D HkSz = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, Hk, HkScale);
        const FVector2D LblSz = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, Lbl, LblScale);
        const float HkY = SlotY + FMath::Max(2.f, (TopStripH - HkSz.Y) * 0.5f + 1.5f);
        const float BotRegionY = SlotY + TopStripH + 2.f;
        const float BotRegionH = FMath::Max(12.f, UtilH - TopStripH - 4.f);
        const float LblY = FMath::Max(HkY + HkSz.Y + 2.f, BotRegionY + (BotRegionH - LblSz.Y) * 0.48f);
        const float BtnCX = UX + UtilW * 0.5f;

        FWW3CohHudDraw::DrawCrispSmallText(Canvas, Hk, BtnCX, HkY,
            FLinearColor::FromSRGBColor(FColor(0xFF, 0xE4, 0x7A, 255)), HkScale, true, true);
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, Lbl, BtnCX, LblY,
            FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255)), LblScale, true, true);

        if (bHoverUtil)
        {
            HoverTooltipTitle = TipT;
            HoverTooltipLine1 = Tip1;
            HoverTooltipAccent = Acc;
            LastHoveredButtonRect = FVector4(UX, SlotY, UtilW, UtilH);
        }
        RegisterClickRect(UX, SlotY, UtilW, UtilH, Act);
        UX += UtilW + Gap;
    };
    DrawStripUtil(TEXT("STATS"), TEXT("TAB"), bForceShowScoreboard, TEXT("ToggleScoreboard"), TEXT("SCOREBOARD [TAB]"), TEXT("Toggle tactical match stats, DEFCON, strike gauge & weather."), FLinearColor(0.76f, 0.78f, 0.80f, 1.f));
    DrawStripUtil(PC->bMatchPaused ? TEXT("PLAY") : TEXT("PAUSE"), TEXT("P"), PC->bMatchPaused, TEXT("MatchPause"), TEXT("PAUSE [P]"), TEXT("Pause or resume the match."), FLinearColor(0.95f, 0.72f, 0.26f, 1.f));
    DrawStripUtil(TEXT("MENU"), TEXT("ESC"), false, TEXT("MenuToggle"), TEXT("MENU [ESC]"), TEXT("Open Pause / Skirmish / Settings menu."), FLinearColor(0.86f, 0.70f, 0.28f, 1.f));

    // Up to 9 General's Power call-in slots (warm brass-orange strike tint; olive-emerald for field repair)
    const FLinearColor CallInStrikeTint(1.22f, 0.88f, 0.56f, 1.0f);
    const FLinearColor CallInSupportTint(0.76f, 1.14f, 0.82f, 1.0f);
    float SX = R.X + Pad + FlagW + Gap * 2.f;
    const float MaxSX = R.X + R.Z - Pad - UtilTotalW - Gap * 2.f;
    auto DrawPowerSlot = [&](const FString& Name, const FString& Hk, const FString& CostOrCd, bool bActive, bool bReady,
                             float CdFrac, FName Action, int32 Param, FName IconKey, int32 CostFunds,
                             const FString& Desc, const FString& Warn, bool bWarnCrit, const FLinearColor& Acc,
                             const FLinearColor& CatTint = FLinearColor(1.22f, 0.88f, 0.56f, 1.0f))
    {
        if (SX + SlotW > MaxSX + 0.5f) return;
        UTexture2D* Ic = GetRootedCommandIcon(GM, IconKey, EWW3Category::Building);
        if (FWW3CohHudDraw::DrawCohButton(Canvas, SX, SlotY, SlotW, SlotH, MousePos, Tex, Ic, Name.Left(4), Hk, CostOrCd,
                                          bReady || bActive, bActive, bReady && CdFrac <= 0.f, CdFrac, Acc, S, FString(), RealSec, CatTint))
        {
            HoveredCmdTitle = Name.ToUpper();
            HoveredCmdHotkey = Hk;
            HoveredCmdCost = CostFunds;
            HoveredCmdPower = 0;
            HoveredCmdRole = TEXT("Commander Call-In Ability");
            HoveredCmdDesc = Desc;
            HoveredCmdReqWarning = Warn;
            bHoveredCmdWarningCritical = bWarnCrit;
            HoveredCmdAccent = Acc;
            HoveredCmdIcon = Ic;
            LastHoveredButtonRect = FVector4(SX, SlotY, SlotW, SlotH);
        }
        RegisterClickRect(SX, SlotY, SlotW, SlotH, Action, Param);
        SX += SlotW + Gap;
    };

    const bool bLeaderReady = !T->bCommanderLost && T->LeaderAbilityCooldown <= 0.f;
    DrawPowerSlot(TEXT("LEADER"), TEXT("E"),
        T->bCommanderLost ? FString(TEXT("KIA")) : (T->LeaderAbilityCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->LeaderAbilityCooldown) : FString(TEXT("RDY"))),
        false, bLeaderReady, FMath::Clamp(T->LeaderAbilityCooldown / 75.f, 0.f, 1.f), TEXT("Leader"), 0, TEXT("leader"), 0,
        TEXT("Morale surge + firepower boost aura centered on Commander or HQ."),
        T->bCommanderLost ? FString(TEXT("FORCE COMMANDER KIA")) : (T->LeaderAbilityCooldown > 0.f ? FString::Printf(TEXT("Ready in %.0fs"), T->LeaderAbilityCooldown) : FString()),
        T->bCommanderLost, FLinearColor(0.95f, 0.78f, 0.24f, 1.f), CallInStrikeTint);

    const bool bBarReady = T->GeneralPowerCooldown <= 0.f;
    DrawPowerSlot(TEXT("BARRAGE"), TEXT("B"),
        bBarReady ? FString(TEXT("RDY")) : FString::Printf(TEXT("%.0fs"), T->GeneralPowerCooldown),
        PC->CommandMode == EWW3CommandMode::TargetGeneralPower, bBarReady, FMath::Clamp(T->GeneralPowerCooldown / 70.f, 0.f, 1.f),
        TEXT("GenPower"), 0, TEXT("barrage"), 0,
        TEXT("Off-map heavy artillery barrage (8 shells). Click target area."),
        bBarReady ? FString() : FString::Printf(TEXT("Reloading %.0fs"), T->GeneralPowerCooldown),
        false, FLinearColor(0.96f, 0.44f, 0.18f, 1.f), CallInStrikeTint);

    const bool bAirReady = T->AirborneCooldown <= 0.f;
    DrawPowerSlot(TEXT("AIRBORNE"), TEXT("C"),
        bAirReady ? FString(TEXT("RDY")) : FString::Printf(TEXT("%.0fs"), T->AirborneCooldown),
        PC->CommandMode == EWW3CommandMode::TargetAirborneDrop, bAirReady, FMath::Clamp(T->AirborneCooldown / 95.f, 0.f, 1.f),
        TEXT("Airborne"), 0, TEXT("airlift"), 0,
        TEXT("Paratroop infantry & AT drop anywhere visible on the map."),
        bAirReady ? FString() : FString::Printf(TEXT("Ready in %.0fs"), T->AirborneCooldown),
        false, FLinearColor(0.56f, 0.78f, 0.94f, 1.f), CallInStrikeTint);

    const bool bRepReady = T->RepairPowerCooldown <= 0.f;
    DrawPowerSlot(TEXT("REPAIR"), TEXT("Y"),
        bRepReady ? FString(TEXT("RDY")) : FString::Printf(TEXT("%.0fs"), T->RepairPowerCooldown),
        PC->CommandMode == EWW3CommandMode::TargetAreaRepair, bRepReady, FMath::Clamp(T->RepairPowerCooldown / 80.f, 0.f, 1.f),
        TEXT("AreaRepair"), 0, TEXT("repair"), 0,
        TEXT("Field repair burst restoring nearby friendly vehicles & structures."),
        bRepReady ? FString() : FString::Printf(TEXT("Ready in %.0fs"), T->RepairPowerCooldown),
        false, FLinearColor(0.32f, 0.88f, 0.50f, 1.f), CallInSupportTint);

    const bool bBnkReady = T->BunkerBusterCooldown <= 0.f;
    DrawPowerSlot(TEXT("BUNKER BUST"), TEXT("N"),
        bBnkReady ? FString(TEXT("RDY")) : FString::Printf(TEXT("%.0fs"), T->BunkerBusterCooldown),
        PC->CommandMode == EWW3CommandMode::TargetBunkerBuster, bBnkReady, FMath::Clamp(T->BunkerBusterCooldown / 120.f, 0.f, 1.f),
        TEXT("BunkerBuster"), 0, TEXT("arty"), 0,
        TEXT("Precision ballistic penetrator against fortified bunkers & bases."),
        bBnkReady ? FString() : FString::Printf(TEXT("Ready in %.0fs"), T->BunkerBusterCooldown),
        false, FLinearColor(0.96f, 0.58f, 0.22f, 1.f), CallInStrikeTint);

    const FString NatPowName = F->GeneralPowers.Num() > 0 ? F->GeneralPowers[0].Name : FString(TEXT("Nation Power"));
    const bool bNatReady = T->NationPowerCooldown <= 0.f;
    DrawPowerSlot(NatPowName, TEXT("J"),
        bNatReady ? FString(TEXT("RDY")) : FString::Printf(TEXT("%.0fs"), T->NationPowerCooldown),
        PC->CommandMode == EWW3CommandMode::TargetNationPower, bNatReady, FMath::Clamp(T->NationPowerCooldown / 110.f, 0.f, 1.f),
        TEXT("NationPower"), 0, TEXT("power"), 0,
        F->GeneralPowers.Num() > 0 ? F->GeneralPowers[0].Description.Left(90) : FString(TEXT("Faction signature tactical power.")),
        bNatReady ? FString() : FString::Printf(TEXT("Ready in %.0fs"), T->NationPowerCooldown),
        false, F->Color, CallInStrikeTint);

    const bool bBlocReady = T->BlocSignatureCooldown <= 0.f && T->Funds >= F->BlocSignatureCost;
    DrawPowerSlot(F->BlocSignatureName.IsEmpty() ? FString(TEXT("BLOC SIG")) : F->BlocSignatureName, TEXT(""),
        T->BlocSignatureCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->BlocSignatureCooldown) : FString::Printf(TEXT("$%d"), F->BlocSignatureCost),
        PC->CommandMode == EWW3CommandMode::TargetBlocSignature, bBlocReady, FMath::Clamp(T->BlocSignatureCooldown / 75.f, 0.f, 1.f),
        TEXT("BlocSig"), 0, TEXT("perk"), F->BlocSignatureCost,
        F->BlocSignatureDesc.Left(90),
        T->BlocSignatureCooldown > 0.f ? FString::Printf(TEXT("Ready in %.0fs"), T->BlocSignatureCooldown) : (T->Funds < F->BlocSignatureCost ? FString::Printf(TEXT("Need $%d"), F->BlocSignatureCost) : FString()),
        T->Funds < F->BlocSignatureCost, FLinearColor(0.84f, 0.68f, 0.34f, 1.f), CallInStrikeTint);

    const bool bHasSilo = GM->HasBuilding(PC->PlayerTeam, TEXT("uplink"));
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const float SWCharge01 = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const float SWRemSec = FMath::Max(0.f, (1.f - SWCharge01) * FMath::Max(1.f, F->Superweapon.ChargeSec));
    DrawPowerSlot(F->Superweapon.Name.IsEmpty() ? FString(TEXT("STRIKE")) : F->Superweapon.Name, TEXT("F6"),
        bSWReady ? FString(TEXT("RDY")) : (bHasSilo ? FString::Printf(TEXT("%.0fs"), SWRemSec) : FString(TEXT("SILO"))),
        PC->CommandMode == EWW3CommandMode::TargetSuperweapon, bSWReady, (bHasSilo && !bSWReady) ? FMath::Clamp(1.f - SWCharge01, 0.f, 1.f) : 0.f,
        TEXT("Superweapon"), 0, TEXT("strike"), 0,
        TEXT("Strategic theater superweapon salvo. Right-click target coordinates."),
        !bHasSilo ? FString(TEXT("Requires Strategic Missile Silo")) : (!bSWReady ? FString::Printf(TEXT("Charging %.0f%%"), SWCharge01 * 100.f) : FString()),
        !bHasSilo, FLinearColor(0.98f, 0.24f, 0.18f, 1.f), CallInStrikeTint);

    // Next available faction doctrine upgrade (e.g., Mass Mobilize)
    for (int32 ui = 0; ui < F->Upgrades.Num(); ++ui)
    {
        if (!T->HasUpgrade(F->Upgrades[ui].Key))
        {
            const FWW3UpgradeDef& Upg = F->Upgrades[ui];
            const bool bCanUpg = (T->Funds >= Upg.CostFunds);
            DrawPowerSlot(Upg.Name, TEXT("UP"), FString::Printf(TEXT("$%d"), Upg.CostFunds), false, bCanUpg, 0.f,
                TEXT("Upgrade"), ui, TEXT("upgrade"), Upg.CostFunds,
                Upg.Description.Left(92),
                bCanUpg ? FString() : FString::Printf(TEXT("Need $%d Funds"), Upg.CostFunds),
                !bCanUpg, FLinearColor::FromSRGBColor(FColor(0xA6, 0x8B, 0x52, 255)), FLinearColor(1.18f, 1.02f, 0.72f, 1.0f));
            break;
        }
    }

    // Clickable riveted gunmetal Theater / [M] Tech Tree Button Plate filling the middle-right span between Slot 9 and STATS/PAUSE/MENU
    const float PlateX = SX + Gap;
    const float PlateW = (MaxSX - Gap) - PlateX;
    if (PlateW >= 78.f * S && SlotH >= 22.f)
    {
        const bool bHoverPlate = (MousePos.X >= PlateX && MousePos.X <= PlateX + PlateW && MousePos.Y >= SlotY && MousePos.Y <= SlotY + SlotH);
        const bool bDoctrineOpen = PC->bShowDoctrinePanel;

        const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
        const UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
        const int32 CurTier = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : FMath::Clamp(T->TechTier, 1, 3);
        const int32 CurGP = TechSys ? TechSys->GetGeneralPoints(PC->PlayerTeam) : T->GeneralPoints;
        const bool bHasFac = GM->HasBuilding(PC->PlayerTeam, TEXT("factory"));
        const bool bHasAir = GM->HasBuilding(PC->PlayerTeam, TEXT("airfield"));
        const int32 T2Towns = TownSys ? TownSys->GetTeamTownCountAtOrAboveTier(PC->PlayerTeam, EWW3TownTier::LogisticsTown) : 0;
        const int32 T3Towns = TownSys ? TownSys->GetTeamTownCountAtOrAboveTier(PC->PlayerTeam, EWW3TownTier::RegionalHub) : 0;
        const bool bT2Ready = (CurTier == 1) && (bHasFac || T2Towns > 0) && (T->Funds >= UWW3TechAndPerkSubsystem::TechTier2Cost);
        const bool bT3Ready = (CurTier == 2) && (bHasAir || T3Towns > 0) && (T->Funds >= UWW3TechAndPerkSubsystem::TechTier3Cost);
        bool bTownUpgReady = false;
        if (TownSys)
        {
            for (const FWW3TownRecord& TR : TownSys->GetTowns())
            {
                if (TR.OwnerTeam == PC->PlayerTeam && !TR.bRazed && !TR.bUpgrading &&
                    (TR.Tier == EWW3TownTier::Outpost || TR.Tier == EWW3TownTier::LogisticsTown) &&
                    T->Funds >= UWW3TownEconomySubsystem::GetNextUpgradeCost(TR.Tier))
                {
                    bTownUpgReady = true;
                    break;
                }
            }
        }
        const bool bUpgradeReady = bT2Ready || bT3Ready || bTownUpgReady;
        const float ReadyPulse = bUpgradeReady ? (0.5f + 0.5f * FMath::Sin(RealSec * 4.0f)) : 0.f;

        const FLinearColor PlateFill  = bHoverPlate
            ? FLinearColor::FromSRGBColor(FColor(0x22, 0x27, 0x2E, 252))
            : (bDoctrineOpen ? FLinearColor::FromSRGBColor(FColor(0x1D, 0x22, 0x28, 252)) : FLinearColor::FromSRGBColor(FColor(0x14, 0x17, 0x1A, 250)));
        const FLinearColor BrightGold = FLinearColor::FromSRGBColor(FColor(0xFF, 0xDA, 0x5C, 255));
        const FLinearColor BrassCol   = (bHoverPlate || bDoctrineOpen || bUpgradeReady)
            ? BrightGold
            : FLinearColor::FromSRGBColor(FColor(0xB8, 0x9A, 0x58, 255));
        const FLinearColor WarmIvory  = FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255));
        const FLinearColor SubGold    = bUpgradeReady
            ? FLinearColor(1.0f, FMath::Lerp(0.84f, 0.96f, ReadyPulse), FMath::Lerp(0.32f, 0.58f, ReadyPulse), 1.f)
            : FLinearColor::FromSRGBColor(FColor(0xFF, 0xDF, 0x7A, 255));
        const FLinearColor GrooveCol  = FLinearColor::FromSRGBColor(FColor(0x09, 0x0B, 0x0D, 255));
        const FLinearColor RivetCol   = FLinearColor::FromSRGBColor(FColor(0x5E, 0x64, 0x6B, 250));
        const FLinearColor RivetHi    = FLinearColor::FromSRGBColor(FColor(0xAE, 0xB4, 0xBA, 245));

        FWW3CohHudDraw::DrawInsetBox(Canvas, PlateX, SlotY, PlateW, SlotH, PlateFill);
        if (bHoverPlate || bDoctrineOpen || bUpgradeReady)
        {
            const float RimAlpha = bHoverPlate ? 1.0f : (bDoctrineOpen ? 0.94f : FMath::Lerp(0.55f, 0.95f, ReadyPulse));
            const FLinearColor HiRim(BrightGold.R, BrightGold.G, BrightGold.B, RimAlpha);
            const float RimThick = bHoverPlate ? 1.8f : 1.5f;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, PlateX, SlotY, PlateX + PlateW, SlotY, HiRim, RimThick);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, PlateX, SlotY + SlotH, PlateX + PlateW, SlotY + SlotH, HiRim, RimThick);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, PlateX, SlotY, PlateX, SlotY + SlotH, HiRim, RimThick);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, PlateX + PlateW, SlotY, PlateX + PlateW, SlotY + SlotH, HiRim, RimThick);
        }
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PlateX + 2.f, SlotY + 1.5f, FMath::Max(1.f, PlateW - 4.f), 2.0f, BrassCol);

        // Four distinct stamped corner rivets on the nameplate (R >= 2.8px)
        const float RR = FMath::Clamp(3.0f * S, 2.4f, 4.0f);
        const float RO = FMath::Max(5.5f, RR * 2.0f);
        const FVector2D PRivs[4] = {
            FVector2D(PlateX + RO, SlotY + RO),
            FVector2D(PlateX + PlateW - RO, SlotY + RO),
            FVector2D(PlateX + RO, SlotY + SlotH - RO),
            FVector2D(PlateX + PlateW - RO, SlotY + SlotH - RO)
        };
        for (const FVector2D& PR : PRivs)
        {
            FWW3CohHudDraw::DrawFilledCircle(Canvas, PR.X + 0.5f, PR.Y + 0.6f, RR + 0.9f, GrooveCol, 12);
            FWW3CohHudDraw::DrawFilledCircle(Canvas, PR.X, PR.Y, RR, RivetCol, 12);
            FWW3CohHudDraw::DrawFilledCircle(Canvas, PR.X - RR * 0.28f, PR.Y - RR * 0.28f, FMath::Max(1.0f, RR * 0.36f), RivetHi, 8);
        }

        const FString FacCode = F->Key.ToString().ToUpper().TrimStartAndEnd();
        FString DoctrineHeader;
        if (FacCode == TEXT("US") || FacCode == TEXT("USA") || FacCode == TEXT("COALITION"))
        {
            DoctrineHeader = TEXT("US CENTCOM // COMBINED ARMS");
        }
        else if (FacCode == TEXT("IR") || FacCode == TEXT("IRN") || FacCode == TEXT("OPFOR") || FacCode == TEXT("RS"))
        {
            DoctrineHeader = TEXT("OPFOR VANGUARD // ASYMMETRIC");
        }
        else
        {
            const TCHAR* BlocTag = TEXT("COMBINED ARMS");
            switch (F->Bloc)
            {
            case EWW3GeopoliticalBloc::AxisOfResistance: BlocTag = TEXT("ASYMMETRIC"); break;
            case EWW3GeopoliticalBloc::Eurasian:         BlocTag = TEXT("ARMORED SPEARHEAD"); break;
            case EWW3GeopoliticalBloc::IndoPacific:      BlocTag = TEXT("JOINT STRIKE"); break;
            default:                                     BlocTag = TEXT("COMBINED ARMS"); break;
            }
            DoctrineHeader = FString::Printf(TEXT("%s COMMAND // %s"), *F->Name.ToUpper(), BlocTag);
        }

        const FString SubHeader = (PlateW >= 180.f * S)
            ? FString::Printf(TEXT("TECH TREE [M]: TIER T%d  (CLICK)"), CurTier)
            : FString::Printf(TEXT("TECH TREE [M]: T%d"), CurTier);

        const float TxtMaxW = FMath::Max(32.f, PlateW - 24.f * S);
        const float HScale = FMath::Clamp(0.92f * S, 0.82f, 1.34f);
        const float SubScale = FMath::Clamp(0.88f * S, 0.80f, 1.28f);
        const float PlateCX = PlateX + PlateW * 0.5f;
        const FString SafeHead = FWW3CohHudDraw::TruncateCrispSmallText(Canvas, DoctrineHeader, TxtMaxW, HScale);
        const FString SafeSub  = FWW3CohHudDraw::TruncateCrispSmallText(Canvas, SubHeader, TxtMaxW, SubScale);
        const FVector2D HeadSz = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, SafeHead, HScale);
        const FVector2D SubSz  = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, SafeSub, SubScale);
        const float LineGap = 2.5f;
        const bool bTwoLine = (SlotH >= HeadSz.Y + SubSz.Y + LineGap + 6.f);
        const float BlockH = bTwoLine ? (HeadSz.Y + LineGap + SubSz.Y) : HeadSz.Y;
        const float Line1Y = SlotY + (SlotH - BlockH) * 0.5f + 1.f;
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, SafeHead, PlateCX, Line1Y, WarmIvory, HScale, true, false);
        if (bTwoLine)
        {
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, SafeSub, PlateCX, Line1Y + HeadSz.Y + LineGap, SubGold, SubScale, true, false);
        }

        if (bHoverPlate)
        {
            HoverTooltipTitle = FString::Printf(TEXT("TECH TREE & DOCTRINE [M]  —  TIER T%d"), CurTier);
            HoverTooltipLine1 = TEXT("Click or press [M] to advance Tech Tier (T1->T2->T3), develop Towns & unlock Commander Perks.");
            HoverTooltipLine2 = bUpgradeReady
                ? TEXT("READY: Tech Tier advancement or Town upgrade available now!")
                : FString::Printf(TEXT("Theater: %s  |  General Points: %d"), *GM->GetActiveMapDisplayName(), CurGP);
            HoverTooltipAccent = BrightGold;
            LastHoveredButtonRect = FVector4(PlateX, SlotY, PlateW, SlotH);
        }
        RegisterClickRect(PlateX, SlotY, PlateW, SlotH, TEXT("DoctrineToggle"));
    }
}

void AWW3HUD::DrawCohSelectionCard(const FWW3CohHudTexSet& Tex)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    const FVector4& R = ActiveCohLayout.SelectionCardRect;
    const float S = ActiveCohLayout.Scale;
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, R.X, R.Y, R.Z, R.W, Tex, true, 0.98f);
    const FLinearColor BrassAccent = FLinearColor::FromSRGBColor(FColor(0xA6, 0x8B, 0x52, 255));

    const float Pad = FMath::RoundToFloat(7.f * S);
    const float Gap = FMath::RoundToFloat(7.f * S);
    const float InnerH = FMath::Max(40.f, R.W - Pad * 2.f);
    const float PortDim = FMath::Clamp(InnerH, 52.f, 220.f);
    const float PortX = R.X + Pad;
    const float PortY = R.Y + Pad;

    const float TableW = FMath::Clamp(FMath::RoundToFloat(168.f * S), 120.f, R.Z * 0.31f);
    const float TableX = PortX + PortDim + Gap;
    const float InfoX = TableX + TableW + Gap;
    const float InfoW = FMath::Max(80.f, (R.X + R.Z - Pad) - InfoX);

    AWW3Entity* Primary = ResolvePrimaryDisplayEntity(PC);
    UWW3CommandRouterSubsystem* Router = W->GetSubsystem<UWW3CommandRouterSubsystem>();
    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    const FWW3TownRecord* SelTown = (TownSys && SelectedTownId != INDEX_NONE) ? TownSys->GetTown(SelectedTownId) : nullptr;
    if (SelectedTownId != INDEX_NONE && !SelTown) SelectedTownId = INDEX_NONE;

    UTexture2D* CommanderPort = GetRootedPortraitTexture(GM, F->Key, F->PortraitTextureKey);
    UTexture2D* ReadyFlag = GetRootedFlagTexture(GM, F->Key);
    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    const bool bLeaderReady = !T->bCommanderLost && T->LeaderAbilityCooldown <= 0.f;

    auto DrawStatTable4 = [&](const TCHAR* L0, const FString& V0, const FLinearColor& C0,
                              const TCHAR* L1, const FString& V1, const FLinearColor& C1,
                              const TCHAR* L2, const FString& V2, const FLinearColor& C2,
                              const TCHAR* L3, const FString& V3, const FLinearColor& C3)
    {
        FWW3CohHudDraw::DrawInsetBox(Canvas, TableX, PortY, TableW, InnerH, FLinearColor(0.024f, 0.028f, 0.034f, 0.97f));
        const float RH = InnerH / 4.f;
        const TCHAR* Lbls[4] = { L0, L1, L2, L3 };
        const FString Vals[4] = { V0, V1, V2, V3 };
        const FLinearColor Cols[4] = { C0, C1, C2, C3 };
        const float LScale = FMath::Clamp(0.88f * S, 0.80f, 1.32f);
        const float VScale = FMath::Clamp(0.94f * S, 0.84f, 1.38f);
        const float PadRight = FMath::RoundToFloat(7.f * S);
        const FLinearColor IvoryTxt = FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255));
        const FLinearColor LabelTxt = FLinearColor::FromSRGBColor(FColor(0xD8, 0xD6, 0xCE, 255));
        for (int32 i = 0; i < 4; ++i)
        {
            const float RY = PortY + i * RH;
            if (i > 0) FWW3TacticalHUDHelper::DrawLine2D(Canvas, TableX + 4.f, RY, TableX + TableW - 4.f, RY, FLinearColor(0.22f, 0.25f, 0.29f, 0.78f), 1.f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, TableX + 4.f * S, RY + RH * 0.24f, 4.f * S, RH * 0.52f, Cols[i]);
            const float LblX = TableX + 11.f * S;
            const FVector2D LSz = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, Lbls[i], LScale);
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, Lbls[i], LblX, RY + (RH - LSz.Y) * 0.5f, LabelTxt, LScale, false, false);

            // Conservative right-aligned width (accounts for shadow + kerning so PIN!/100% NEVER clips at 720p..4K)
            const float MinValX = LblX + LSz.X * 1.04f + 5.f * S;
            const float MaxValW = FMath::Max(18.f, (TableX + TableW - PadRight) - MinValX);
            const FString SafeVal = FWW3CohHudDraw::TruncateCrispSmallText(Canvas, Vals[i], MaxValW, VScale);
            const FVector2D VSz = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, SafeVal, VScale);
            const float SafeVSpan = VSz.X * 1.04f + 1.5f * S;
            const float ValX = FMath::Max(MinValX, (TableX + TableW - PadRight) - SafeVSpan);
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, SafeVal, ValX, RY + (RH - VSz.Y) * 0.5f, IvoryTxt, VScale, false, false);
        }
    };

    if (Primary)
    {
        const bool bIsHero = Primary->Def.bLeader || Primary->Def.IsForceCommanderUnit() || Primary->Def.Key == F->HeroUnitKey;
        FWW3CohHudDraw::DrawInsetBox(Canvas, PortX, PortY, PortDim, InnerH, FLinearColor(0.025f, 0.028f, 0.034f, 0.98f));
        if (bIsHero && IsTextureReadyForCanvas(CommanderPort))
        {
            FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(Canvas, CommanderPort, PortX, PortY, PortDim, InnerH, BrassAccent, bLeaderReady, 0.5f + 0.5f * FMath::Sin(RealSec * 3.4f), false);
        }
        else
        {
            const FName PortFacKey = Primary->FactionKey.IsNone() ? F->Key : Primary->FactionKey;
            UTexture2D* UnitPort = FWW3CohHudDraw::ResolveUnitPortrait(
                CachedCohTextures, MissingCohTextureKeys,
                PortFacKey, Primary->Def.Key, Primary->Def.Name,
                Primary->Def.Category, Primary->IsBuilding());
            if (IsTextureReadyForCanvas(UnitPort))
            {
                const float IX = PortX + 2.f;
                const float IY = PortY + 2.f;
                const float IW = FMath::Max(8.f, PortDim - 4.f);
                const float IH = FMath::Max(8.f, InnerH - 4.f);
                FWW3CohHudDraw::DrawTex(Canvas, UnitPort, IX, IY, IW, IH, FLinearColor::White);
                // Subtle top glass sheen + bottom dark contrast band + crisp weathered brass/steel rim
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, IX, IY, IW, FMath::Max(2.f, IH * 0.14f), FLinearColor(1.f, 0.96f, 0.88f, 0.05f));
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, IX, IY + IH * 0.76f, IW, IH * 0.24f, FLinearColor(0.01f, 0.014f, 0.02f, 0.42f));
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, IX, IY, IW, 1.8f, BrassAccent);
                const FLinearColor RimCol = FLinearColor::FromSRGBColor(FColor(0x6A, 0x71, 0x78, 235));
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, IX, IY, IX + IW, IY, RimCol, 1.f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, IX + IW, IY, IX + IW, IY + IH, RimCol, 1.f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, IX + IW, IY + IH, IX, IY + IH, RimCol, 1.f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, IX, IY + IH, IX, IY, RimCol, 1.f);

                // Small bottom-right faction flag badge
                if (IsTextureReadyForCanvas(ReadyFlag))
                {
                    const float FW = FMath::Clamp(IW * 0.34f, 16.f, 30.f);
                    const float FH = FMath::RoundToFloat(FW * 0.62f);
                    const float FX = IX + IW - FW - 3.f;
                    const float FY = IY + IH - FH - 3.f;
                    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyFlag, FX, FY, FW, FH, BrassAccent);
                }
            }
            else
            {
                UTexture2D* UnitIcon = GetRootedCommandIcon(GM, Primary->Def.Key, Primary->Def.Category);
                FWW3TacticalHUDHelper::DrawIconCard(Canvas, IsTextureReadyForCanvas(UnitIcon) ? UnitIcon : nullptr, PortX + 2.f, PortY + 2.f, PortDim - 4.f, InnerH - 4.f, BrassAccent, ReadyFlag, F->Key.ToString());
            }
        }

        // Veterancy stars pinned bottom of portrait
        const int32 EffVet = ResolveEffectiveVetRank(Primary->VetRank, Primary->KillCount);
        if (EffVet > 0)
        {
            const float StarSz = FMath::Clamp(12.f * S, 9.f, 24.f);
            for (int32 vi = 0; vi < FMath::Clamp(EffVet, 1, 3); ++vi)
            {
                const float VX = PortX + 5.f * S + vi * (StarSz + 2.f * S);
                const float VY = PortY + InnerH - StarSz - 4.f * S;
                if (IsTextureReadyForCanvas(Tex.StarVP))
                    FWW3CohHudDraw::DrawTex(Canvas, Tex.StarVP, VX, VY, StarSz, StarSz, FLinearColor(1.f, 0.86f, 0.28f, 1.f));
                else
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, VX, VY, StarSz, StarSz, FLinearColor(1.f, 0.86f, 0.28f, 1.f));
            }
        }

        // 4-row kill/stat table (true armor classification: HVY ONLY for MBTs/SuperTanks/Heavy Buildings, MED for IFVs/APCs/Arty, LT for Humvees/Technicals/Infantry/Drones)
        const float Cool = FMath::Max(0.15f, Primary->Def.Weapon.CooldownSec);
        const float Dps = (Primary->Def.bNoAttack || Primary->Def.Weapon.Damage <= 0.f) ? 0.f : (Primary->Def.Weapon.Damage / Cool);
        const FString ArmLbl = ClassifyArmorDisplayLabel(Primary);
        const FString RngStr = (Primary->Def.bNoAttack || Primary->Def.Weapon.Damage <= 0.f) ? FString(TEXT("--")) : FString::Printf(TEXT("%.0fm"), Primary->Def.Weapon.Range);
        const FString MorStr = Primary->IsBuilding()
            ? FString::Printf(TEXT("%.0f%%"), T->Morale)
            : (Primary->IsPinned() ? FString(TEXT("PIN!")) : FString::Printf(TEXT("%.0f%%"), Primary->Morale));

        DrawStatTable4(
            TEXT("KILLS"), FString::Printf(TEXT("%d"), Primary->KillCount), FLinearColor(0.95f, 0.78f, 0.26f, 1.f),
            TEXT("DPS"),   (Dps > 0.1f) ? FString::Printf(TEXT("%.0f"), Dps) : FString(TEXT("0")), FLinearColor(0.92f, 0.44f, 0.26f, 1.f),
            TEXT("ARMOR"), ArmLbl, FLinearColor::FromSRGBColor(FColor(0x88, 0x92, 0x9A, 255)),
            Primary->IsBuilding() ? TEXT("MOR") : (Primary->IsPinned() ? TEXT("SUPP") : TEXT("MOR")), MorStr,
            (!Primary->IsBuilding() && Primary->IsPinned()) ? FLinearColor(0.98f, 0.24f, 0.18f, 1.f) : FLinearColor(0.32f, 0.88f, 0.50f, 1.f));

        // Right info column: Name (x/y), CoH cover / vehicle critical tags, segmented HP bar, status line, and squad badges
        const int32 AliveModels = Primary->IsBuilding() ? 1 : (Primary->Def.Category == EWW3Category::Infantry && !bIsHero ? FMath::Clamp(Primary->GetAliveSquadMembers(), 0, 4) : 1);
        const int32 MaxModels = Primary->IsBuilding() ? 1 : (Primary->Def.Category == EWW3Category::Infantry && !bIsHero ? 4 : 1);
        const FString TitleStr = FString::Printf(TEXT("%s (%d/%d)"), *Primary->Def.Name.ToUpper(), AliveModels, MaxModels);

        // Draw right-aligned status pills on the title row (Vehicle Criticals OR Infantry Cover State) before truncating title
        float StatusRightX = InfoX + InfoW;
        const float PillGap = FMath::RoundToFloat(4.f * S);
        if (!Primary->IsBuilding() && Primary->Def.Category == EWW3Category::Vehicle && Primary->VehicleCritsMask != 0)
        {
            struct FCritBadgeDef { EWW3VehicleCritType Type; const TCHAR* Tag; FLinearColor Fill; FLinearColor Rim; FLinearColor Txt; };
            static const FCritBadgeDef CritDefs[] = {
                { EWW3VehicleCritType::Immobilized,      TEXT("IMMOB"),   FLinearColor(0.18f, 0.03f, 0.03f, 0.96f), FLinearColor(0.98f, 0.24f, 0.18f, 0.98f), FLinearColor(1.00f, 0.78f, 0.74f, 1.f) },
                { EWW3VehicleCritType::MainGunDestroyed, TEXT("GUN DMG"), FLinearColor(0.18f, 0.03f, 0.03f, 0.96f), FLinearColor(0.98f, 0.24f, 0.18f, 0.98f), FLinearColor(1.00f, 0.78f, 0.74f, 1.f) },
                { EWW3VehicleCritType::EngineDamaged,    TEXT("ENG DMG"), FLinearColor(0.16f, 0.09f, 0.02f, 0.96f), FLinearColor(0.96f, 0.66f, 0.18f, 0.96f), FLinearColor(1.00f, 0.88f, 0.56f, 1.f) },
                { EWW3VehicleCritType::DriverKilled,     TEXT("DRV KIA"), FLinearColor(0.16f, 0.09f, 0.02f, 0.96f), FLinearColor(0.96f, 0.66f, 0.18f, 0.96f), FLinearColor(1.00f, 0.88f, 0.56f, 1.f) }
            };
            for (const FCritBadgeDef& CD : CritDefs)
            {
                if (!Primary->HasVehicleCrit(CD.Type)) continue;
                const float EstW = FWW3TacticalHUDHelper::MeasureTacticalBadgePillWidth(Canvas, CD.Tag, S);
                if (StatusRightX - EstW < InfoX + 110.f * S) break;
                const float DrawnW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(Canvas, StatusRightX, PortY + 1.f * S, CD.Tag, CD.Fill, CD.Rim, CD.Txt, S, true);
                StatusRightX -= (DrawnW + PillGap);
            }
        }
        else if (!Primary->IsBuilding() && Primary->Def.Category == EWW3Category::Infantry)
        {
            EWW3CombatCoverState EffCover = Primary->CoverState;
            if (EffCover == EWW3CombatCoverState::Exposed && Primary->CurrentCover != EWW3CoverLevel::None)
            {
                EffCover = WW3CombatConst::ToCombatCoverState(Primary->CurrentCover);
            }
            const bool bUnderFire = Primary->IsSuppressed() || Primary->IsPinned() || Primary->Suppression > 0.08f ||
                (Primary->GetAttackTarget() != nullptr) || (Primary->GetHealthRatio() < 0.96f);
            if (EffCover != EWW3CombatCoverState::Exposed || bUnderFire)
            {
                const TCHAR* CovTag = TEXT("EXPOSED");
                FLinearColor CovFill(0.16f, 0.03f, 0.03f, 0.92f);
                FLinearColor CovRim(0.88f, 0.24f, 0.18f, 0.90f);
                FLinearColor CovTxt(1.00f, 0.72f, 0.68f, 1.00f);
                if (EffCover == EWW3CombatCoverState::Heavy)
                {
                    CovTag = TEXT("HEAVY COVER");
                    CovFill = FLinearColor(0.03f, 0.12f, 0.05f, 0.94f);
                    CovRim  = FLinearColor(0.20f, 0.86f, 0.36f, 0.95f);
                    CovTxt  = FLinearColor(0.68f, 1.00f, 0.76f, 1.00f);
                }
                else if (EffCover == EWW3CombatCoverState::Dugout)
                {
                    CovTag = TEXT("DUG IN");
                    CovFill = FLinearColor(0.03f, 0.13f, 0.07f, 0.94f);
                    CovRim  = FLinearColor(0.22f, 0.90f, 0.48f, 0.95f);
                    CovTxt  = FLinearColor(0.72f, 1.00f, 0.84f, 1.00f);
                }
                else if (EffCover == EWW3CombatCoverState::Garrison)
                {
                    CovTag = TEXT("GARRISON");
                    CovFill = FLinearColor(0.03f, 0.11f, 0.12f, 0.94f);
                    CovRim  = FLinearColor(0.24f, 0.88f, 0.74f, 0.95f);
                    CovTxt  = FLinearColor(0.74f, 1.00f, 0.96f, 1.00f);
                }
                else if (EffCover == EWW3CombatCoverState::Light)
                {
                    CovTag = TEXT("LIGHT COVER");
                    CovFill = FLinearColor(0.14f, 0.11f, 0.02f, 0.94f);
                    CovRim  = FLinearColor(0.95f, 0.78f, 0.16f, 0.95f);
                    CovTxt  = FLinearColor(1.00f, 0.92f, 0.58f, 1.00f);
                }
                const float ShieldSz = FMath::Clamp(13.f * S, 10.f, 22.f);
                const float EstW = FWW3TacticalHUDHelper::MeasureTacticalBadgePillWidth(Canvas, CovTag, S) + ShieldSz + 4.f * S;
                if (StatusRightX - EstW >= InfoX + 110.f * S)
                {
                    const float DrawnW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(Canvas, StatusRightX, PortY + 1.f * S, CovTag, CovFill, CovRim, CovTxt, S, true);
                    FWW3CohHudDraw::DrawCoverShieldIcon(Canvas, StatusRightX - DrawnW - ShieldSz * 0.65f - 2.f * S, PortY + 1.f * S, ShieldSz, EffCover, bUnderFire);
                    StatusRightX -= (DrawnW + ShieldSz + 6.f * S);
                }
            }
        }

        const float TitleMaxW = FMath::Max(60.f, StatusRightX - InfoX - 6.f * S);
        const float TitleScale = FMath::Clamp(0.92f * S, 0.82f, 1.56f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TitleStr, TitleMaxW, TitleScale),
            InfoX, PortY - 1.f, FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255)), TitleScale);

        const float HpY = PortY + 19.f * S;
        const float HpH = FMath::Clamp(7.f * S, 5.f, 14.f);
        const float HpR = Primary->GetHealthRatio();
        const FLinearColor HpCol = HpR > 0.55f ? FLinearColor(0.24f, 0.88f, 0.42f, 1.f) : (HpR > 0.28f ? FLinearColor(0.96f, 0.76f, 0.18f, 1.f) : FLinearColor(0.96f, 0.24f, 0.18f, 1.f));
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, InfoX, HpY, FMath::Min(InfoW, 280.f * S), HpH, HpR, HpCol, FLinearColor(0.06f, 0.07f, 0.09f, 0.95f), 4);

        const float MetaY = HpY + HpH + 3.f * S;
        const float MScale = FMath::Clamp(0.92f * S, 0.82f, 1.36f);
        const FString MetaStr = FString::Printf(TEXT("HP %.0f/%.0f | RNG %s | AMMO %.0f%%"), Primary->Health, Primary->MaxHealth, *RngStr, Primary->GetAmmoRatio() * 100.f);
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, FWW3CohHudDraw::TruncateCrispSmallText(Canvas, MetaStr, InfoW, MScale),
            InfoX, MetaY, FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255)), MScale, false, false);

        const float BadgesY = MetaY + 16.f * S;
        const float BadgesH = FMath::Max(20.f, (PortY + InnerH) - BadgesY);
        const float BadgeDim = FMath::Clamp(BadgesH - 2.f * S, 26.f, 56.f);
        float SummaryStartX = InfoX;
        const FLinearColor CombatUnitTint(0.86f, 1.04f, 1.18f, 1.0f);

        if (Primary->IsBuilding() && !Primary->bConstructed)
        {
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, FString::Printf(TEXT("CONSTRUCTING %.0f%%"), Primary->BuildProgress * 100.f), InfoX, BadgesY, FLinearColor(0.96f, 0.78f, 0.24f, 1.f), MScale, false, false);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, InfoX, BadgesY + 14.f * S, FMath::Min(InfoW, 280.f * S), 8.f * S, Primary->BuildProgress, FLinearColor(0.96f, 0.74f, 0.18f, 1.f), FLinearColor(0.06f, 0.07f, 0.09f, 0.95f), 8);
            SummaryStartX = InfoX + InfoW; // construction bar occupies this row
        }
        else if (Primary->IsBuilding() && Primary->Queue.Num() > 0)
        {
            // Clickable cancelable production queue strip (up to 6 slots)
            const int32 ShowQ = FMath::Min(Primary->Queue.Num(), 6);
            const float QGap = FMath::Max(3.f, 4.f * S);
            const float QDim = FMath::Clamp(BadgesH - 4.f * S, 24.f, 56.f);
            float QXEnd = InfoX;
            for (int32 qi = 0; qi < ShowQ; ++qi)
            {
                const FWW3ProductionItem& QI = Primary->Queue[qi];
                const FWW3EntityDef* QDef = F->Units.Find(QI.UnitKey);
                const float QX = InfoX + qi * (QDim + QGap);
                if (QX + QDim > InfoX + InfoW) break;
                UTexture2D* QIc = GetRootedCommandIcon(GM, QI.UnitKey, QDef ? QDef->Category : EWW3Category::Infantry);
                const float Prog = (qi == 0) ? (1.f - FMath::Clamp(QI.Remaining / FMath::Max(0.1f, QI.Total), 0.f, 1.f)) : 0.f;
                if (FWW3CohHudDraw::DrawCohButton(Canvas, QX, BadgesY, QDim, QDim, MousePos, Tex, IsTextureReadyForCanvas(QIc) ? QIc : nullptr,
                                                  QI.UnitKey.ToString().Left(3), TEXT("X"), qi == 0 ? FString::Printf(TEXT("%.0f%%"), Prog * 100.f) : FString(),
                                                  true, qi == 0, false, 0.f, BrassAccent, S * 0.85f, FString(), RealSec, CombatUnitTint))
                {
                    const int32 RefundEst = QDef ? FMath::RoundToInt(QDef->CostFunds * F->CostMod) : 0;
                    HoverTooltipTitle = FString::Printf(TEXT("CANCEL %s"), QDef ? *QDef->Name.ToUpper() : *QI.UnitKey.ToString().ToUpper());
                    HoverTooltipLine1 = FString::Printf(TEXT("Click (LMB/RMB) to cancel & refund $%d."), RefundEst);
                    HoverTooltipAccent = FLinearColor(0.96f, 0.34f, 0.24f, 1.f);
                    LastHoveredButtonRect = FVector4(QX, BadgesY, QDim, QDim);
                }
                RegisterClickRect(QX, BadgesY, QDim, QDim, TEXT("ProdQueueCancel"), qi);
                QXEnd = QX + QDim;
            }
            SummaryStartX = QXEnd + 8.f * S;
        }
        else
        {
            // CoH multi-selection squad badges (small icons with count!)
            int32 RoleCounts[6] = { 0, 0, 0, 0, 0, 0 }; // INF, ARM, ARTY, AIR, NAV, SUP
            int32 TotalSel = 0;
            for (const TWeakObjectPtr<AWW3Entity>& WeakE : PC->Selected)
            {
                if (const AWW3Entity* SE = WeakE.Get())
                {
                    if (SE->IsAlive() && SE->Team == PC->PlayerTeam && !SE->IsBuilding())
                    {
                        ++RoleCounts[ClassifyUnitTacticalRole(SE->Def)];
                        ++TotalSel;
                    }
                }
            }
            for (const UWW3MassBattleSubsystem::FUnitSummary& U : CachedMassSnap)
            {
                if (U.bSelected && U.TeamId == PC->PlayerTeam)
                {
                    int32 RoleIdx = 0;
                    switch (U.UnitClass)
                    {
                    case EWW3MassUnitClass::HeavyArmor:
                    case EWW3MassUnitClass::LightVehicle: RoleIdx = 1; break;
                    case EWW3MassUnitClass::Artillery:    RoleIdx = 2; break;
                    case EWW3MassUnitClass::Aircraft:     RoleIdx = 3; break;
                    default:                              RoleIdx = 0; break;
                    }
                    ++RoleCounts[RoleIdx];
                    ++TotalSel;
                }
            }
            static const TCHAR* RoleLabels[6] = { TEXT("INF"), TEXT("ARM"), TEXT("ART"), TEXT("AIR"), TEXT("NAV"), TEXT("SUP") };
            static const FName RoleIcons[6] = { TEXT("inf"), TEXT("tank"), TEXT("arty"), TEXT("jet"), TEXT("ship"), TEXT("dozer") };

            const float BGap = FMath::Max(4.f, 5.f * S);
            float BX = InfoX;
            int32 BadgesDrawn = 0;
            if (TotalSel > 0)
            {
                for (int32 ri = 0; ri < 6; ++ri)
                {
                    if (RoleCounts[ri] <= 0) continue;
                    if (BX + BadgeDim > InfoX + InfoW) break;
                    UTexture2D* RIc = GetRootedCommandIcon(GM, RoleIcons[ri], EWW3Category::Infantry);
                    if (FWW3CohHudDraw::DrawCohButton(Canvas, BX, BadgesY, BadgeDim, BadgeDim, MousePos, Tex, IsTextureReadyForCanvas(RIc) ? RIc : nullptr,
                                                      RoleLabels[ri], FString(), FString::Printf(TEXT("%d"), RoleCounts[ri]), true, ri == ClassifyUnitTacticalRole(Primary->Def), false, 0.f, BrassAccent, S * 0.85f, FString(), RealSec, CombatUnitTint))
                    {
                        HoverTooltipTitle = FString::Printf(TEXT("%s SQUADS: %d"), RoleLabels[ri], RoleCounts[ri]);
                        HoverTooltipLine1 = (Router && Router->GetDistinctSubgroupCount() > 1)
                            ? FString::Printf(TEXT("Active Subgroup [TAB]: %s"), *Router->GetActiveSubgroupKey().ToString().ToUpper())
                            : FString(TEXT("Ctrl+1..9 assign control group."));
                        HoverTooltipAccent = BrassAccent;
                        LastHoveredButtonRect = FVector4(BX, BadgesY, BadgeDim, BadgeDim);
                    }
                    BX += BadgeDim + BGap;
                    ++BadgesDrawn;
                }
            }
            if (BadgesDrawn == 0)
            {
                // Single selected unit / building badge showing model count
                UTexture2D* PIc = GetRootedCommandIcon(GM, Primary->Def.Key, Primary->Def.Category);
                const FLinearColor SingleTint = Primary->IsBuilding() ? FLinearColor(1.18f, 1.02f, 0.72f, 1.0f) : CombatUnitTint;
                FWW3CohHudDraw::DrawCohButton(Canvas, InfoX, BadgesY, BadgeDim, BadgeDim, MousePos, Tex, IsTextureReadyForCanvas(PIc) ? PIc : nullptr,
                    Primary->Def.Key.ToString().Left(3), FString(), FString::Printf(TEXT("%d"), AliveModels), true, true, false, 0.f, BrassAccent, S * 0.85f, FString(), RealSec, SingleTint);
                BX = InfoX + BadgeDim + BGap;
            }
            SummaryStartX = BX + 4.f * S;
        }

        // Fill remaining right-side Selection Card span with crisp, legible Weapon Loadout & Tactical Stance plate
        const float SummaryW = (InfoX + InfoW) - SummaryStartX;
        if (SummaryW >= 120.f * S && BadgeDim >= 24.f)
        {
            const FString KeyL = Primary->Def.Key.ToString().ToLower();
            const FString NameL = Primary->Def.Name.ToLower();
            const FString Comb = KeyL + TEXT(" ") + NameL;
            const FString FacCode = (Primary->FactionKey.IsNone() ? F->Key : Primary->FactionKey).ToString().ToUpper();
            const bool bWestUnit = (FacCode == TEXT("US") || FacCode == TEXT("USA") || FacCode == TEXT("GB") || FacCode == TEXT("DE") || FacCode == TEXT("FR") || FacCode == TEXT("IL") || FacCode == TEXT("COALITION"));
            const int32 ArmorPct = FMath::RoundToInt(HpR * 100.f);

            FString LoadoutLine;
            if (Primary->IsBuilding())
            {
                if (KeyL == TEXT("hq"))            LoadoutLine = TEXT("THEATER COMMAND | SUPPLY & TECH");
                else if (KeyL == TEXT("barracks")) LoadoutLine = TEXT("INFANTRY DEPOT | FIRETEAM RALLY");
                else if (KeyL == TEXT("factory"))  LoadoutLine = TEXT("MOTOR POOL | HEAVY PRODUCTION");
                else if (KeyL == TEXT("airfield")) LoadoutLine = TEXT("TACTICAL AIRBASE | AIR SUPPORT");
                else if (KeyL == TEXT("gen"))      LoadoutLine = TEXT("POWER PLANT | GRID STABILITY");
                else if (KeyL == TEXT("turret") || KeyL == TEXT("sam")) LoadoutLine = TEXT("FORTIFIED POST | SECTOR DEFENSE");
                else                               LoadoutLine = TEXT("FOB STRUCTURE | GARRISON");
            }
            else if (Primary->Def.Category == EWW3Category::Vehicle)
            {
                if (Comb.Contains(TEXT("abrams")) || Comb.Contains(TEXT("m1a2")) || Comb.Contains(TEXT("m1a1")))
                    LoadoutLine = FString::Printf(TEXT("120MM M256 | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("karrar")) || Comb.Contains(TEXT("t-72")) || Comb.Contains(TEXT("t72")) || Comb.Contains(TEXT("t-80")) || Comb.Contains(TEXT("t-90")))
                    LoadoutLine = FString::Printf(TEXT("125MM 2A46 | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("t-55")) || Comb.Contains(TEXT("t55")) || Comb.Contains(TEXT("zulfiqar")))
                    LoadoutLine = FString::Printf(TEXT("100MM D-10T | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("bradley")) || Comb.Contains(TEXT("m2a3")))
                    LoadoutLine = FString::Printf(TEXT("25MM M242 & TOW | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("bmp")) || Comb.Contains(TEXT("btr")) || Comb.Contains(TEXT("lav")) || Comb.Contains(TEXT("stryker")))
                    LoadoutLine = FString::Printf(TEXT("30MM AUTOCANNON | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("humvee")) || Comb.Contains(TEXT("m1151")) || (KeyL == TEXT("jeep") && bWestUnit))
                    LoadoutLine = FString::Printf(TEXT(".50 CAL M2HB | ARMOR %d%%"), ArmorPct);
                else if (Comb.Contains(TEXT("hilux")) || Comb.Contains(TEXT("dshk")) || Comb.Contains(TEXT("zu-23")) || KeyL == TEXT("jeep"))
                    LoadoutLine = FString::Printf(TEXT("12.7MM DSHK / ZU-23 | ARMOR %d%%"), ArmorPct);
                else if (KeyL == TEXT("arty") || KeyL == TEXT("mlrs") || Comb.Contains(TEXT("artillery")))
                    LoadoutLine = FString::Printf(TEXT("155MM BATTERY | ARMOR %d%%"), ArmorPct);
                else if (KeyL == TEXT("tank") || KeyL == TEXT("super_tank"))
                    LoadoutLine = FString::Printf(TEXT("MAIN CANNON | ARMOR %d%%"), ArmorPct);
                else
                    LoadoutLine = FString::Printf(TEXT("MOTORIZED UNIT | ARMOR %d%%"), ArmorPct);
            }
            else if (Primary->Def.Category == EWW3Category::Infantry)
            {
                if (bIsHero)                             LoadoutLine = TEXT("FORCE COMMANDER | MORALE AURA");
                else if (KeyL == TEXT("at") || KeyL == TEXT("atgm")) LoadoutLine = TEXT("ATGM LAUNCHER | TANK HUNTER");
                else if (KeyL == TEXT("sniper"))         LoadoutLine = TEXT("MARKSMAN | OVERWATCH RECON");
                else if (bWestUnit)                      LoadoutLine = TEXT("M4A1 / M249 SAW | RIFLE SQUAD");
                else                                     LoadoutLine = TEXT("AK-74 / PKM / RPG | ASSAULT");
            }
            else if (Primary->Def.Category == EWW3Category::Aircraft)
            {
                LoadoutLine = TEXT("CLOSE AIR SUPPORT | ORDNANCE");
            }
            else
            {
                LoadoutLine = TEXT("COMBINED ARMS | COMBAT READY");
            }

            const TCHAR* StanceStr = TEXT("STANDARD");
            switch (Primary->Stance)
            {
            case EWW3TacticalStance::Ambush:        StanceStr = TEXT("AMBUSH"); break;
            case EWW3TacticalStance::ShootAndScoot: StanceStr = TEXT("SHOOT & SCOOT"); break;
            case EWW3TacticalStance::Armored:       StanceStr = TEXT("ARMORED"); break;
            case EWW3TacticalStance::PullBack:      StanceStr = TEXT("FALL BACK"); break;
            default:                                StanceStr = TEXT("STANDARD"); break;
            }

            FString StatusLine;
            if (Primary->IsBuilding())
            {
                StatusLine = (Primary->Queue.Num() > 0)
                    ? FString::Printf(TEXT("INTEGRITY %d%% | QUEUE %d ACTIVE"), ArmorPct, Primary->Queue.Num())
                    : FString::Printf(TEXT("INTEGRITY %d%% | RALLY READY"), ArmorPct);
            }
            else if (Primary->Def.Category == EWW3Category::Vehicle)
            {
                const TCHAR* CrewState = (Primary->VehicleCritsMask != 0) ? TEXT("SYSTEM DAMAGE") : TEXT("CREW READY");
                StatusLine = FString::Printf(TEXT("STANCE: %s | %s"), StanceStr, CrewState);
            }
            else
            {
                const TCHAR* Readiness = Primary->IsPinned() ? TEXT("PINNED!") : (Primary->IsSuppressed() ? TEXT("SUPPRESSED") : TEXT("SQUAD READY"));
                const TCHAR* CovTxt = TEXT("OPEN");
                if (Primary->CoverState == EWW3CombatCoverState::Heavy || Primary->CurrentCover == EWW3CoverLevel::Heavy) CovTxt = TEXT("HEAVY");
                else if (Primary->CoverState == EWW3CombatCoverState::Dugout)   CovTxt = TEXT("DUG IN");
                else if (Primary->CoverState == EWW3CombatCoverState::Garrison) CovTxt = TEXT("GARRISON");
                else if (Primary->CoverState == EWW3CombatCoverState::Light || Primary->CurrentCover == EWW3CoverLevel::Light) CovTxt = TEXT("LIGHT");
                StatusLine = FString::Printf(TEXT("COVER: %s | %s | %s"), CovTxt, StanceStr, Readiness);
            }

            FWW3CohHudDraw::DrawInsetBox(Canvas, SummaryStartX, BadgesY, SummaryW, BadgeDim,
                FLinearColor::FromSRGBColor(FColor(0x12, 0x15, 0x18, 245)));
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, SummaryStartX + 1.5f, BadgesY + 2.f, 2.8f * S, FMath::Max(4.f, BadgeDim - 4.f), BrassAccent);

            const float SumPadX = SummaryStartX + 10.f * S;
            const float SumTextW = FMath::Max(40.f, SummaryW - 15.f * S);
            const float L1Scale = FMath::Clamp(0.94f * S, 0.84f, 1.38f);
            const float L2Scale = FMath::Clamp(0.88f * S, 0.82f, 1.30f);
            const FLinearColor WarmIvory  = FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255));
            const FLinearColor CrispLabel = FLinearColor::FromSRGBColor(FColor(0xD8, 0xD6, 0xCE, 255));
            const FString SafeL1 = FWW3CohHudDraw::TruncateCrispSmallText(Canvas, LoadoutLine, SumTextW, L1Scale);
            const FString SafeL2 = FWW3CohHudDraw::TruncateCrispSmallText(Canvas, StatusLine, SumTextW, L2Scale);
            const FVector2D Sz1 = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, SafeL1, L1Scale);
            const FVector2D Sz2 = FWW3CohHudDraw::MeasureCrispSmallText(Canvas, SafeL2, L2Scale);
            const float LineGap = 3.f;
            const float BlockH = Sz1.Y + LineGap + Sz2.Y;
            const float Y1 = BadgesY + FMath::Max(2.f, (BadgeDim - BlockH) * 0.5f);
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, SafeL1, SumPadX, Y1, WarmIvory, L1Scale, false, false);
            FWW3CohHudDraw::DrawCrispSmallText(Canvas, SafeL2, SumPadX, Y1 + Sz1.Y + LineGap, CrispLabel, L2Scale, false, false);
        }
    }
    else if (SelTown)
    {
        const FLinearColor TownCol = SelTown->bRazed ? FLinearColor(0.55f, 0.56f, 0.60f, 1.f)
            : (SelTown->OwnerTeam == PC->PlayerTeam ? FLinearColor(0.24f, 0.64f, 0.96f, 1.f)
                : (SelTown->OwnerTeam >= 0 ? FLinearColor(0.94f, 0.28f, 0.22f, 1.f) : FLinearColor(0.94f, 0.84f, 0.42f, 1.f)));
        UTexture2D* TownIc = GetRootedCommandIcon(GM, TEXT("depot"), EWW3Category::Building);
        FWW3TacticalHUDHelper::DrawIconCard(Canvas, IsTextureReadyForCanvas(TownIc) ? TownIc : nullptr, PortX, PortY, PortDim, InnerH, TownCol,
            SelTown->OwnerTeam == PC->PlayerTeam ? ReadyFlag : nullptr, TEXT("TWN"));

        DrawStatTable4(
            TEXT("INC"), FString::Printf(TEXT("+$%.0f"), SelTown->IncomePerSec), TownCol,
            TEXT("GAR"), FString::Printf(TEXT("%d"), SelTown->GarrisonSlots), FLinearColor(0.86f, 0.78f, 0.42f, 1.f),
            TEXT("SUP"), FString::Printf(TEXT("%.0fm"), SelTown->SupplyRadiusUU * 0.01f), FLinearColor(0.46f, 0.78f, 0.94f, 1.f),
            TEXT("HP"),  FString::Printf(TEXT("%.0f"), SelTown->Health), FLinearColor(0.32f, 0.88f, 0.50f, 1.f));

        const float TownTitleScale = FMath::Clamp(0.76f * S, 0.56f, 1.50f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas,
            FWW3TacticalHUDHelper::TruncateToWidth(Canvas, SelTown->DisplayName.ToUpper(), FMath::Max(40.f, InfoW - 4.f), TownTitleScale),
            InfoX, PortY, TownCol, TownTitleScale);
        if (SelTown->bUpgrading)
        {
            const float UpgProg = FMath::Clamp(1.f - (SelTown->UpgradeRemainingSec / FMath::Max(0.1f, SelTown->UpgradeTotalSec)), 0.f, 1.f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DEVELOPING... %.0fs"), SelTown->UpgradeRemainingSec), InfoX, PortY + 22.f * S, FLinearColor(0.96f, 0.82f, 0.34f, 1.f), 0.62f * S);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, InfoX, PortY + 42.f * S, FMath::Min(InfoW, 240.f * S), 10.f * S, UpgProg, FLinearColor(0.32f, 0.74f, 0.96f, 1.f), FLinearColor(0.06f, 0.07f, 0.09f, 0.95f), 8);
        }
        else if (SelTown->OwnerTeam == PC->PlayerTeam && !SelTown->bRazed &&
                 (SelTown->Tier == EWW3TownTier::Outpost || SelTown->Tier == EWW3TownTier::LogisticsTown))
        {
            const int32 NextCost = UWW3TownEconomySubsystem::GetNextUpgradeCost(SelTown->Tier);
            const bool bToT2 = (SelTown->Tier == EWW3TownTier::Outpost);
            const bool bAfford = (T->Funds >= NextCost);
            const float BW = FMath::Min(InfoW, 220.f * S);
            const float BH = FMath::Clamp(38.f * S, 28.f, 64.f);
            const FString Lbl = bToT2 ? FString::Printf(TEXT("DEVELOP T2 ($%d)"), NextCost) : FString::Printf(TEXT("DEVELOP T3 ($%d)"), NextCost);
            if (FWW3CohHudDraw::DrawCohButton(Canvas, InfoX, PortY + 28.f * S, BW, BH, MousePos, Tex, nullptr, Lbl, TEXT(""), FString(), bAfford, false, bAfford, 0.f, FLinearColor(0.32f, 0.88f, 0.50f, 1.f), S, FString(), RealSec))
            {
                HoverTooltipTitle = Lbl;
                HoverTooltipLine1 = bToT2 ? TEXT("Upgrades Outpost -> Logistics Town (unlocks T2).") : TEXT("Upgrades Logistics Town -> Regional Hub (unlocks T3).");
                HoverTooltipAccent = FLinearColor(0.32f, 0.88f, 0.50f, 1.f);
                LastHoveredButtonRect = FVector4(InfoX, PortY + 28.f * S, BW, BH);
            }
            RegisterClickRect(InfoX, PortY + 28.f * S, BW, BH, TEXT("UpgradeTown"), SelTown->TownId, FVector::ZeroVector, FName(*FString::FromInt(SelTown->TownId)));
        }
    }
    else
    {
        // Idle Commander Overview Dossier
        FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(Canvas, IsTextureReadyForCanvas(CommanderPort) ? CommanderPort : nullptr,
            PortX, PortY, PortDim, InnerH, BrassAccent, bLeaderReady, 0.5f + 0.5f * FMath::Sin(RealSec * 3.4f), false);

        DrawStatTable4(
            TEXT("KILLS"), FString::Printf(TEXT("%d"), T->Kills), FLinearColor(0.95f, 0.78f, 0.26f, 1.f),
            TEXT("LOSS"),  FString::Printf(TEXT("%d"), T->Losses), FLinearColor(0.92f, 0.34f, 0.26f, 1.f),
            TEXT("TECH"),  FString::Printf(TEXT("T%d"), T->TechTier), FLinearColor(0.56f, 0.78f, 0.94f, 1.f),
            TEXT("UPG"),   FString::Printf(TEXT("%d"), T->ResearchedUpgrades.Num()), FLinearColor(0.32f, 0.88f, 0.50f, 1.f));

        const float HeroScale = FMath::Clamp(0.94f * S, 0.84f, 1.54f);
        const float BodyScale = FMath::Clamp(0.90f * S, 0.82f, 1.36f);
        const float HintScale = FMath::Clamp(0.86f * S, 0.80f, 1.28f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, F->HeroName.ToUpper(), InfoW, HeroScale),
            InfoX, PortY - 1.f, FLinearColor::FromSRGBColor(FColor(0xFA, 0xF8, 0xF0, 255)), HeroScale);
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, FWW3CohHudDraw::TruncateCrispSmallText(Canvas, F->PassiveName, InfoW, BodyScale),
            InfoX, PortY + 23.f * S, FLinearColor::FromSRGBColor(FColor(0xFF, 0xE2, 0x7A, 255)), BodyScale, false, false);
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, FWW3CohHudDraw::TruncateCrispSmallText(Canvas, FString::Printf(TEXT("MORALE: %s"), *F->Morale.Name.ToUpper()), InfoW, BodyScale),
            InfoX, PortY + 42.f * S, FLinearColor::FromSRGBColor(FColor(0xF6, 0xF4, 0xEC, 255)), BodyScale, false, false);
        FWW3CohHudDraw::DrawCrispSmallText(Canvas, FWW3CohHudDraw::TruncateCrispSmallText(Canvas, TEXT("LMB Select | RMB Orders | [M] Tech Tree | [TAB] Score"), InfoW, HintScale),
            InfoX, PortY + InnerH - 17.f * S, FLinearColor::FromSRGBColor(FColor(0xD8, 0xD6, 0xCE, 255)), HintScale, false, false);
    }
}

void AWW3HUD::DrawCohCommandGrid(const FWW3CohHudTexSet& Tex)
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();
    const UWW3CommandRouterSubsystem* Router = W->GetSubsystem<UWW3CommandRouterSubsystem>();
    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const FVector4& R = ActiveCohLayout.CommandGridRect;
    const float S = ActiveCohLayout.Scale;
    const float Pad = ActiveCohLayout.CommandGridPad;
    const float Gap = ActiveCohLayout.CommandCellGap;
    const float TabH = ActiveCohLayout.CommandTabH;
    const float CW = ActiveCohLayout.CommandCellW;
    const float CH = ActiveCohLayout.CommandCellH;

    FWW3CohHudDraw::DrawGunmetalPanel(Canvas, R.X, R.Y, R.Z, R.W, Tex, true, 0.98f);

    // CoH tactical category icon tints for instant visual grouping across the 4x3 command grid
    const FLinearColor TintStructures(1.18f, 1.02f, 0.72f, 1.0f);  // Base Structures / Production (warm amber-ochre)
    const FLinearColor TintCombatUnits(0.86f, 1.04f, 1.18f, 1.0f); // Combat Units / Vehicles / Infantry (steel-ice blue-ivory)
    const FLinearColor TintAbilities(1.22f, 0.88f, 0.56f, 1.0f);   // Weapons / Strikes / Combat Abilities (vivid warm brass-orange)
    const FLinearColor TintStances(0.76f, 1.14f, 0.82f, 1.0f);     // Defensive Stances / Fortifications (tactical olive-emerald)

    // Tab row: BUILD | ABIL | STNC
    const float TabW = (R.Z - Pad * 2.f - Gap * 2.f) / 3.f;
    const float TabY = R.Y + Pad;
    const TCHAR* TabNames[3] = { TEXT("BUILD"), TEXT("ABIL"), TEXT("STNC") };
    UTexture2D* TabIcons[3] = { Tex.IconTabBuild, Tex.IconTabAbilities, Tex.IconTabStances };
    const FLinearColor TabTints[3] = { TintStructures, TintAbilities, TintStances };
    const TCHAR* TabTips[3] = { TEXT("Build Structures / Train Units"), TEXT("Special Abilities & Kits"), TEXT("Tactical Stances & Orders") };
    for (int32 ti = 0; ti < 3; ++ti)
    {
        const float TX = R.X + Pad + ti * (TabW + Gap);
        const bool bOn = (CommandGridTab == ti);
        if (FWW3CohHudDraw::DrawCohButton(Canvas, TX, TabY, TabW, TabH, MousePos, Tex, IsTextureReadyForCanvas(TabIcons[ti]) ? TabIcons[ti] : nullptr,
                                          TabNames[ti], FString(), FString(), true, bOn, false, 0.f, FLinearColor(0.86f, 0.70f, 0.28f, 1.f), S * 0.85f, FString(), RealSec, TabTints[ti]))
        {
            HoverTooltipTitle = TabNames[ti];
            HoverTooltipLine1 = TabTips[ti];
            HoverTooltipAccent = FLinearColor(0.86f, 0.70f, 0.28f, 1.f);
            LastHoveredButtonRect = FVector4(TX, TabY, TabW, TabH);
        }
        RegisterClickRect(TX, TabY, TabW, TabH, TEXT("BuildTab"), ti);
    }

    // 4x3 grid of square command buttons
    const float GridX0 = R.X + Pad;
    const float GridY0 = TabY + TabH + FMath::RoundToFloat(4.f * S);

    auto CellPos = [&](int32 SlotIdx, float& OutX, float& OutY)
    {
        const int32 Col = SlotIdx % 4;
        const int32 Row = SlotIdx / 4;
        OutX = GridX0 + Col * (CW + Gap);
        OutY = GridY0 + Row * (CH + Gap);
    };

    // Paint empty recessed slot backdrops for all 12 cells first (authentic CoH grid feel)
    for (int32 s = 0; s < 12; ++s)
    {
        float CX, CY; CellPos(s, CX, CY);
        FWW3CohHudDraw::DrawInsetBox(Canvas, CX, CY, CW, CH, FLinearColor(0.022f, 0.025f, 0.030f, 0.85f));
    }

    auto DrawGridSlot = [&](int32 SlotIdx, UTexture2D* Icon, const FString& Fallback, const FString& Hk, const FString& BottomTag,
                            bool bEnabled, bool bActive, bool bPulse, float CdFrac, const FLinearColor& Acc,
                            FName Action, int32 Param, const FString& TipTitle, const FString& TipDesc, int32 CostFunds,
                            const FString& LockTag = FString(), const FString& ReqWarn = FString(), bool bWarnCrit = true,
                            const FLinearColor& IconCatTint = FLinearColor(1.f, 1.f, 1.f, 1.f))
    {
        if (SlotIdx < 0 || SlotIdx >= 12) return;
        float CX, CY; CellPos(SlotIdx, CX, CY);
        if (FWW3CohHudDraw::DrawCohButton(Canvas, CX, CY, CW, CH, MousePos, Tex, IsTextureReadyForCanvas(Icon) ? Icon : nullptr,
                                          Fallback, Hk, BottomTag, bEnabled, bActive, bPulse, CdFrac, Acc, S * 0.90f, LockTag, RealSec, IconCatTint))
        {
            HoveredCmdTitle = TipTitle;
            HoveredCmdHotkey = Hk;
            HoveredCmdCost = CostFunds;
            HoveredCmdPower = 0;
            HoveredCmdRole = (CommandGridTab == 0) ? TEXT("Production / Construction") : ((CommandGridTab == 1) ? TEXT("Tactical Ability") : TEXT("Stance / Order"));
            HoveredCmdDesc = TipDesc;
            HoveredCmdReqWarning = ReqWarn;
            bHoveredCmdWarningCritical = bWarnCrit;
            HoveredCmdAccent = Acc;
            HoveredCmdIcon = Icon;
            LastHoveredButtonRect = FVector4(CX, CY, CW, CH);
        }
        RegisterClickRect(CX, CY, CW, CH, Action, Param);
    };

    AWW3Entity* Primary = ResolvePrimaryDisplayEntity(PC);
    const bool bHasSel = (Primary != nullptr) || (Router && Router->GetSelectedCount() > 0);
    const FLinearColor GridBrassAccent = FLinearColor::FromSRGBColor(FColor(0xA6, 0x8B, 0x52, 255));
    const bool bClassicProfile = Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic;
    const TCHAR* AtkMoveKey = bClassicProfile ? TEXT("A") : TEXT("F");
    const TCHAR* StopKey    = bClassicProfile ? TEXT("S") : TEXT("X");
    const TCHAR* ScatterKey = bClassicProfile ? TEXT("X") : TEXT("Z");
    const TCHAR* GuardKey   = TEXT("G");

    if (CommandGridTab == 0)
    {
        // TAB 0: TRAIN UNITS (if building selected) or BUILD STRUCTURES
        if (AWW3Entity* Bld = PC->GetPrimarySelectedBuilding())
        {
            int32 SlotIdx = 0;
            for (int32 i = 0; i < Bld->Def.Produces.Num() && SlotIdx < 12; ++i)
            {
                const FName UK = Bld->Def.Produces[i];
                const FWW3EntityDef* U = F->Units.Find(UK);
                if (!U) continue;
                const bool bTechOk = !TechSys || TechSys->IsEntityTechUnlocked(PC->PlayerTeam, U->TechTier);
                const int32 Cost = FMath::RoundToInt(U->CostFunds * F->CostMod);
                const int32 PopCost = GM->GetUnitPopCost(UK, U);
                const bool bPopOk = (GM->GetTeamPopUsed(PC->PlayerTeam, true) + PopCost <= GM->GetTeamPopCap(PC->PlayerTeam));
                const bool bReqOk = U->Requires.IsNone() || GM->HasBuilding(PC->PlayerTeam, U->Requires);
                const bool bCan = bTechOk && bPopOk && bReqOk && (T->Funds >= Cost);
                const FString LockTag = bTechOk ? FString() : FString::Printf(TEXT("T%d"), FMath::Clamp(U->TechTier, 2, 3));
                const FString Hk = (SlotIdx < 9) ? FString::Printf(TEXT("%d"), SlotIdx + 1) : (SlotIdx == 9 ? FString(TEXT("0")) : FString());

                int32 QueuedCount = 0;
                bool bTrainingNow = false;
                float TrainProg = 0.f;
                for (int32 qi = 0; qi < Bld->Queue.Num(); ++qi)
                {
                    if (Bld->Queue[qi].UnitKey == UK)
                    {
                        ++QueuedCount;
                        if (qi == 0)
                        {
                            bTrainingNow = true;
                            TrainProg = 1.f - FMath::Clamp(Bld->Queue[0].Remaining / FMath::Max(0.1f, Bld->Queue[0].Total), 0.f, 1.f);
                        }
                    }
                }
                FString Warn;
                if (!bTechOk) Warn = FString::Printf(TEXT("Requires Tech Tier %d"), U->TechTier);
                else if (!bPopOk) Warn = TEXT("Pop cap reached");
                else if (!bReqOk) Warn = FString::Printf(TEXT("Requires %s"), *U->Requires.ToString().ToUpper());
                else if (T->Funds < Cost) Warn = FString::Printf(TEXT("Need $%d more"), Cost - FMath::FloorToInt(T->Funds));

                const FLinearColor UnitSlotTint = (U->bNoAttack || UK == TEXT("dozer") || UK == TEXT("harv") || UK == TEXT("ammot"))
                    ? TintStructures : TintCombatUnits;
                DrawGridSlot(SlotIdx, GetRootedCommandIcon(GM, UK, U->Category), UK.ToString().Left(4), Hk, FString::Printf(TEXT("$%d"), Cost),
                    bCan, false, false, 0.f, bTechOk ? GridBrassAccent : FLinearColor(0.92f, 0.34f, 0.24f, 1.f),
                    TEXT("Slot"), i, FString::Printf(TEXT("TRAIN %s"), *U->Name.ToUpper()),
                    FString::Printf(TEXT("HP %.0f  |  POP %d  |  Shift+Click queues x5"), U->HP, PopCost), Cost, LockTag, Warn, true, UnitSlotTint);

                if (QueuedCount > 0)
                {
                    float CX, CY; CellPos(SlotIdx, CX, CY);
                    FWW3TacticalHUDHelper::DrawProductionQueueOverlay(Canvas, CX, CY, CW, CH, QueuedCount, TrainProg, bTrainingNow, S * 0.85f);
                }
                ++SlotIdx;
            }
        }
        else
        {
            const TArray<FName> Palette = PC->GetDozerBuildPalette();
            for (int32 i = 0; i < FMath::Min(Palette.Num(), 12); ++i)
            {
                const FWW3EntityDef* D = F->Buildings.Find(Palette[i]);
                if (!D) continue;
                FString WhyNot;
                const bool bTechOk = !TechSys || TechSys->IsEntityTechUnlocked(PC->PlayerTeam, D->TechTier);
                const bool bCan = bTechOk && GM->CanBuild(PC->PlayerTeam, Palette[i], &WhyNot);
                const int32 Cost = FMath::RoundToInt(D->CostFunds * F->CostMod);
                const FString LockTag = bTechOk ? FString() : FString::Printf(TEXT("T%d"), FMath::Clamp(D->TechTier, 2, 3));
                const FString Hk = (i < 9) ? FString::Printf(TEXT("%d"), i + 1) : (i == 9 ? FString(TEXT("0")) : FString());
                const FString Warn = !bTechOk ? FString::Printf(TEXT("Requires Tech Tier %d"), D->TechTier) : (!bCan ? WhyNot : FString());
                const FString BldKeyL = Palette[i].ToString().ToLower();
                const bool bFortBld = (BldKeyL == TEXT("turret") || BldKeyL == TEXT("sam") || BldKeyL == TEXT("fort") || BldKeyL == TEXT("bunker"));
                const FLinearColor BldSlotTint = bFortBld ? TintStances : TintStructures;
                DrawGridSlot(i, GetRootedCommandIcon(GM, Palette[i], EWW3Category::Building), Palette[i].ToString().Left(4), Hk, FString::Printf(TEXT("$%d"), Cost),
                    bCan, PC->PendingBuildingKey == Palette[i], false, 0.f, bTechOk ? FLinearColor(0.86f, 0.70f, 0.28f, 1.f) : FLinearColor(0.92f, 0.34f, 0.24f, 1.f),
                    TEXT("Slot"), i, FString::Printf(TEXT("BUILD %s"), *D->Name.ToUpper()),
                    FString::Printf(TEXT("HP %.0f  |  PWR %+d  |  LMB ground to place (R rotates)"), D->HP, D->PowerDelta), Cost, LockTag, Warn, true, BldSlotTint);
            }
        }
    }
    else if (CommandGridTab == 1)
    {
        // TAB 1: UNIT / BUILDING SPECIAL ABILITIES (all existing actions preserved!)
        int32 s = 0;
        if (Primary && Primary->IsBuilding())
        {
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("repair")), TEXT("REP"), TEXT("O"), TEXT(""), true, Primary->bIsRepairing, false, 0.f, FLinearColor(0.32f, 0.88f, 0.50f, 1.f), TEXT("RepairBld"), 0, TEXT("REPAIR BUILDING"), TEXT("Gradually restores structure integrity (25% cost)."), 0, FString(), FString(), true, TintStances);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("sell")), TEXT("SELL"), TEXT("V"), TEXT(""), true, Primary->bIsSelling, false, 0.f, FLinearColor(0.95f, 0.72f, 0.24f, 1.f), TEXT("SellBld"), 0, TEXT("SELL BUILDING"), TEXT("Deconstructs over 3s for 50% cash refund."), 0, FString(), FString(), true, TintStructures);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("strike")), TEXT("DENY"), TEXT(""), TEXT(""), true, false, false, 0.f, FLinearColor(0.96f, 0.26f, 0.18f, 1.f), TEXT("HighStakes"), 2, TEXT("DENY POSITION"), TEXT("Scuttles non-HQ structure in a massive blast."), 0, FString(), FString(), true, TintAbilities);
            if (Primary->Def.bTunnelNetwork || Primary->Def.bMountainFortress)
            {
                const int32 Stored = T->TunnelStoredUnitKeys.Num();
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("tunnel")), TEXT("EXIT"), TEXT(""), FString::Printf(TEXT("%d"), Stored), Stored > 0, false, false, 0.f, FLinearColor(0.54f, 0.78f, 0.94f, 1.f), TEXT("Unload"), 0, TEXT("UNLOAD TUNNEL"), TEXT("Deploy all stored tunnel units here."), 0, FString(), FString(), true, TintCombatUnits);
            }
        }
        else if (Primary && Primary->Def.bSpy)
        {
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("econ")), TEXT("$STE"), TEXT(""), TEXT(""), true, Primary->ActiveSpyJob == EWW3SpyJob::StealFunds, false, 0.f, FLinearColor(0.32f, 0.92f, 0.50f, 1.f), TEXT("SpyJob"), (int32)EWW3SpyJob::StealFunds, TEXT("STEAL FUNDS"), TEXT("Right-click enemy HQ to steal 15% funds."), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("upgrade")), TEXT("TECH"), TEXT(""), TEXT(""), true, Primary->ActiveSpyJob == EWW3SpyJob::StealResearch, false, 0.f, FLinearColor(0.46f, 0.78f, 0.96f, 1.f), TEXT("SpyJob"), (int32)EWW3SpyJob::StealResearch, TEXT("STEAL TECH"), TEXT("Copy enemy production/weapon upgrades."), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("sapper")), TEXT("SAB"), TEXT(""), TEXT(""), true, Primary->ActiveSpyJob == EWW3SpyJob::Sabotage, false, 0.f, FLinearColor(0.96f, 0.62f, 0.22f, 1.f), TEXT("SpyJob"), (int32)EWW3SpyJob::Sabotage, TEXT("SABOTAGE"), TEXT("Disable enemy Power or Silo for 75s."), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("spy")), TEXT("CAP"), TEXT(""), TEXT(""), true, Primary->ActiveSpyJob == EWW3SpyJob::CaptureBuilding, false, 0.f, FLinearColor(0.96f, 0.80f, 0.24f, 1.f), TEXT("SpyJob"), (int32)EWW3SpyJob::CaptureBuilding, TEXT("CAPTURE BUILDING"), TEXT("Seize enemy structure and retain its tech."), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("spy")), TEXT("HIJK"), TEXT(""), TEXT(""), true, Primary->ActiveSpyJob == EWW3SpyJob::HijackUnit, false, 0.f, FLinearColor(0.96f, 0.30f, 0.22f, 1.f), TEXT("SpyJob"), (int32)EWW3SpyJob::HijackUnit, TEXT("HIJACK UNIT"), TEXT("Seize enemy vehicle, ship, or carrier."), 0, FString(), FString(), true, TintAbilities);
        }
        else
        {
            if (Primary && Primary->Def.Cls == TEXT("dozer"))
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("tunnel")), TEXT("TUN"), TEXT(""), TEXT("$600"), T->Funds >= 600, PC->PendingBuildingKey == TEXT("tunnel"), false, 0.f, FLinearColor(0.94f, 0.78f, 0.28f, 1.f), TEXT("BuildTunnel"), 0, TEXT("TUNNEL NETWORK"), TEXT("Underground shared transport between tunnels."), 600, FString(), FString(), true, TintStructures);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("fort")), TEXT("FORT"), TEXT(""), TEXT("$2600"), T->Funds >= 2600, PC->PendingBuildingKey == TEXT("fort"), false, 0.f, FLinearColor(0.96f, 0.56f, 0.22f, 1.f), TEXT("BuildFort"), 0, TEXT("MOUNTAIN FORTRESS"), TEXT("5000 HP bunker & tunnel hub."), 2600, FString(), FString(), true, TintStances);
            }
            if (Primary && (Primary->Def.bDroneCarrier || Primary->Def.bAircraftCarrier || Primary->Def.bSubmarine || Primary->Def.bEWJammer || (Primary->Def.Category == EWW3Category::Naval && Primary->Def.Key == TEXT("ship"))))
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, Primary->Def.Key), TEXT("SPEC"), TEXT("E"), TEXT(""), true, PC->CommandMode == EWW3CommandMode::TargetUnitSpecial, false, 0.f, FLinearColor(0.96f, 0.62f, 0.22f, 1.f), TEXT("UnitSpecial"), 0, TEXT("UNIT SPECIAL"), TEXT("Activate unit signature tactical ability."), 0, FString(), FString(), true, TintAbilities);
            }
            if (Primary && Primary->Def.TransportCapacity > 0)
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("airlift")), TEXT("UNLD"), TEXT(""), FString::Printf(TEXT("%d/%d"), Primary->CarriedUnitKeys.Num(), Primary->Def.TransportCapacity), Primary->CarriedUnitKeys.Num() > 0, false, false, 0.f, FLinearColor(0.32f, 0.90f, 0.54f, 1.f), TEXT("Unload"), 0, TEXT("UNLOAD TRANSPORT"), TEXT("Deploy carried troops/vehicles here."), 0, FString(), FString(), true, TintCombatUnits);
            }
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("smoke")), TEXT("SMOK"), TEXT("K"), Primary ? FString::Printf(TEXT("%d"), Primary->SmokeCharges) : FString(), bHasSel && (!Primary || Primary->SmokeCharges > 0), false, false, 0.f, FLinearColor(0.76f, 0.80f, 0.84f, 1.f), TEXT("PopSmoke"), 0, TEXT("DEFENSIVE SMOKE"), TEXT("Deploys smoke cloud (-45% incoming dmg, 14s)."), 0, FString(), FString(), true, TintStances);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("attack_move")), TEXT("ATKM"), AtkMoveKey, TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetAttackMove, false, 0.f, FLinearColor(0.96f, 0.30f, 0.22f, 1.f), TEXT("AttackMove"), 0, TEXT("ATTACK-MOVE"), TEXT("Advance and engage all enemies along route. (Default Right-Click on ground; Right-Click confirms)"), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("force_fire")), TEXT("FIRE"), TEXT("^RMB"), TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetForceFire, false, 0.f, FLinearColor(0.98f, 0.56f, 0.16f, 1.f), TEXT("ForceFire"), 0, TEXT("FORCE-FIRE"), TEXT("Force-Fire ground or any unit/structure. (Ctrl + Right-Click, or Right-Click target)"), 0, FString(), FString(), true, TintAbilities);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("guard")), TEXT("GURD"), GuardKey, TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetGuardArea || (Primary && Primary->bGuardOrder), false, 0.f, FLinearColor(0.36f, 0.88f, 0.52f, 1.f), TEXT("GuardArea"), 0, TEXT("GUARD SECTOR"), TEXT("Generals Guard: Right-Click area to patrol/defend, Right-Click friendly unit to escort, or double-tap G to guard here."), 0, FString(), FString(), true, TintStances);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("retreat")), TEXT("SCAT"), ScatterKey, TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.96f, 0.72f, 0.24f, 1.f), TEXT("Scatter"), 0, TEXT("SCATTER UNITS"), TEXT("Immediately disperse outward to dodge incoming barrages & missiles. (Z / 2x X)"), 0, FString(), FString(), true, TintStances);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("repair")), TEXT("RVRP"), TEXT(""), TEXT("$320"), bHasSel && T->Funds >= 320, false, false, 0.f, FLinearColor(0.32f, 0.88f, 0.50f, 1.f), TEXT("Revetment"), (int32)EWW3RevetmentKind::Repair, TEXT("REPAIR REVETMENT"), TEXT("+12 HP/s repair & ammo refill nearby."), 320, FString(), FString(), true, TintStances);
            DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("ew")), TEXT("RVEW"), TEXT(""), TEXT("$320"), bHasSel && T->Funds >= 320, false, false, 0.f, FLinearColor(0.68f, 0.54f, 0.94f, 1.f), TEXT("Revetment"), (int32)EWW3RevetmentKind::ElectronicWarfare, TEXT("EW REVETMENT"), TEXT("Jams drones & weakens missiles -30%."), 320, FString(), FString(), true, TintStances);
            if (Primary && Primary->Def.Cls == TEXT("dozer"))
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("aa")), TEXT("RVAA"), TEXT(""), TEXT("$320"), T->Funds >= 320, false, false, 0.f, FLinearColor(0.36f, 0.86f, 0.98f, 1.f), TEXT("Revetment"), (int32)EWW3RevetmentKind::AntiAir, TEXT("REV:AA $320"), TEXT("Anti-air fortified sandbag position."), 320, FString(), FString(), true, TintStances);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("at")), TEXT("RVAT"), TEXT(""), TEXT("$320"), T->Funds >= 320, false, false, 0.f, FLinearColor(0.98f, 0.62f, 0.22f, 1.f), TEXT("Revetment"), (int32)EWW3RevetmentKind::AntiTank, TEXT("REV:AT $320"), TEXT("Anti-tank fortified sandbag firing pit."), 320, FString(), FString(), true, TintStances);
            }
            if (Primary && Primary->Def.Category == EWW3Category::Infantry && s < 12)
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("barrage")), TEXT("THRM"), TEXT(""), TEXT("$120"), T->Funds >= 120, Primary->InfantryKit == EWW3InfantryKit::Thermobaric, false, 0.f, FLinearColor(0.98f, 0.52f, 0.20f, 1.f), TEXT("InfKit"), (int32)EWW3InfantryKit::Thermobaric, TEXT("THERMO $120"), TEXT("Thermobaric breacher rounds vs cover & garrisons."), 120, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("drone")), TEXT("ADRN"), TEXT(""), TEXT("$120"), T->Funds >= 120, Primary->InfantryKit == EWW3InfantryKit::AntiDrone, false, 0.f, FLinearColor(0.42f, 0.86f, 0.98f, 1.f), TEXT("InfKit"), (int32)EWW3InfantryKit::AntiDrone, TEXT("A-DRONE $120"), TEXT("Counter-UAS anti-drone jammer & rifle optics."), 120, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("at")), TEXT("ATRK"), TEXT(""), TEXT("$120"), T->Funds >= 120, Primary->InfantryKit == EWW3InfantryKit::AntiTank, false, 0.f, FLinearColor(0.96f, 0.78f, 0.26f, 1.f), TEXT("InfKit"), (int32)EWW3InfantryKit::AntiTank, TEXT("AT-ROCK $120"), TEXT("Shoulder-fired anti-tank rocket launcher."), 120, FString(), FString(), true, TintAbilities);
            }
            else if (Primary && Primary->Def.Category == EWW3Category::Vehicle && Primary->Def.Cls != TEXT("dozer") && s < 12)
            {
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("dozer")), TEXT("BLDE"), TEXT(""), TEXT("$250"), T->Funds >= 250, Primary->VehicleKit == EWW3VehicleKit::DozerBlade, false, 0.f, FLinearColor(0.92f, 0.74f, 0.28f, 1.f), TEXT("VehKit"), (int32)EWW3VehicleKit::DozerBlade, TEXT("DOZER BLADE"), TEXT("-15% frontal damage on vehicle."), 250, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("tank")), TEXT("HARM"), TEXT(""), TEXT("$250"), T->Funds >= 250, Primary->VehicleKit == EWW3VehicleKit::HeavyArmor, false, 0.f, FLinearColor(0.92f, 0.74f, 0.28f, 1.f), TEXT("VehKit"), (int32)EWW3VehicleKit::HeavyArmor, TEXT("HEAVY ARMOR"), TEXT("+12% max HP & reinforced hull plating."), 250, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("upgrade")), TEXT("SLAT"), TEXT(""), TEXT("$250"), T->Funds >= 250, Primary->VehicleKit == EWW3VehicleKit::SlatCage, false, 0.f, FLinearColor(0.92f, 0.74f, 0.28f, 1.f), TEXT("VehKit"), (int32)EWW3VehicleKit::SlatCage, TEXT("SLAT CAGE"), TEXT("-25% incoming AT/drone damage."), 250, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("fort")), TEXT("ROLL"), TEXT(""), TEXT("$250"), T->Funds >= 250, Primary->VehicleKit == EWW3VehicleKit::HeavyMineRoller, false, 0.f, FLinearColor(0.92f, 0.74f, 0.28f, 1.f), TEXT("VehKit"), (int32)EWW3VehicleKit::HeavyMineRoller, TEXT("ROLLER $250"), TEXT("+8% max HP & twin steel mine-roller drums."), 250, FString(), FString(), true, TintAbilities);
                DrawGridSlot(s++, GetRootedCommandIcon(GM, TEXT("sam")), TEXT("RSAM"), TEXT(""), TEXT("$650"), T->Funds >= 650, Primary->RoofTurret == EWW3RoofTurret::SAM, false, 0.f, FLinearColor(0.46f, 0.78f, 0.94f, 1.f), TEXT("RoofTurret"), (int32)EWW3RoofTurret::SAM, TEXT("ROOF SAM POD"), TEXT("Automated anti-air pod on heavy armor."), 650, FString(), FString(), true, TintAbilities);
            }
        }
    }
    else
    {
        // TAB 2: TACTICAL STANCES & ORDERS
        DrawGridSlot(0, GetRootedCommandIcon(GM, TEXT("digin")),       TEXT("DIG"),  TEXT("I"),   TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.54f, 0.78f, 0.94f, 1.f), TEXT("DigIn"), 0, TEXT("DIG IN"), TEXT("-60% damage & -85% suppression in dugout."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(1, GetRootedCommandIcon(GM, TEXT("retreat")),     TEXT("RETR"), TEXT("R"),   TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.95f, 0.62f, 0.22f, 1.f), TEXT("Retreat"), 0, TEXT("RETREAT TO HQ"), TEXT("+32% sprint back to HQ; breaks pin."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(2, GetRootedCommandIcon(GM, TEXT("hold")),        TEXT("HOLD"), StopKey,    TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.72f, 0.78f, 0.82f, 1.f), TEXT("Stop"), 0, TEXT("HOLD / STOP"), TEXT("Halts movement and fires at targets in range."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(3, GetRootedCommandIcon(GM, TEXT("recon")),       TEXT("AMBH"), TEXT(""),    TEXT(""), bHasSel, Primary && Primary->Stance == EWW3TacticalStance::Ambush, false, 0.f, FLinearColor(0.95f, 0.80f, 0.24f, 1.f), TEXT("Stance"), (int32)EWW3TacticalStance::Ambush, TEXT("AMBUSH STANCE"), TEXT("+22% opening shot damage from concealment."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(4, GetRootedCommandIcon(GM, TEXT("jeep")),        TEXT("SCOT"), TEXT(""),    TEXT(""), bHasSel, Primary && Primary->Stance == EWW3TacticalStance::ShootAndScoot, false, 0.f, FLinearColor(0.46f, 0.78f, 0.94f, 1.f), TEXT("Stance"), (int32)EWW3TacticalStance::ShootAndScoot, TEXT("SHOOT & SCOOT"), TEXT("Fires salvo, pops smoke & reverses."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(5, GetRootedCommandIcon(GM, TEXT("tank")),        TEXT("ARMR"), TEXT(""),    TEXT(""), bHasSel, Primary && Primary->Stance == EWW3TacticalStance::Armored, false, 0.f, FLinearColor(0.72f, 0.78f, 0.84f, 1.f), TEXT("Stance"), (int32)EWW3TacticalStance::Armored, TEXT("ARMORED STANCE"), TEXT("Faces frontal armor toward threat (-14% dmg)."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(6, GetRootedCommandIcon(GM, TEXT("attack_move")), TEXT("ATKM"), AtkMoveKey, TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetAttackMove, false, 0.f, FLinearColor(0.96f, 0.30f, 0.22f, 1.f), TEXT("AttackMove"), 0, TEXT("ATTACK-MOVE"), TEXT("Advance and engage all enemies along route. (Default Right-Click on ground; Right-Click confirms)"), 0, FString(), FString(), true, TintAbilities);
        DrawGridSlot(7, GetRootedCommandIcon(GM, TEXT("guard")),       TEXT("GURD"), GuardKey,   TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetGuardArea || (Primary && Primary->bGuardOrder), false, 0.f, FLinearColor(0.36f, 0.88f, 0.52f, 1.f), TEXT("GuardArea"), 0, TEXT("GUARD AREA"), TEXT("Generals Guard: Right-Click area to patrol/defend, Right-Click friendly unit to escort, or double-tap G to guard here."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(8, GetRootedCommandIcon(GM, TEXT("force_fire")),  TEXT("FIRE"), TEXT("^RMB"), TEXT(""), bHasSel, PC->CommandMode == EWW3CommandMode::TargetForceFire, false, 0.f, FLinearColor(0.98f, 0.56f, 0.16f, 1.f), TEXT("ForceFire"), 0, TEXT("FORCE-FIRE"), TEXT("Force-Fire ground or any unit/structure. (Ctrl + Right-Click, or Right-Click target)"), 0, FString(), FString(), true, TintAbilities);
        DrawGridSlot(9, GetRootedCommandIcon(GM, TEXT("smoke")),       TEXT("SMOK"), TEXT("K"),   TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.76f, 0.80f, 0.84f, 1.f), TEXT("PopSmoke"), 0, TEXT("DEFENSIVE SMOKE"), TEXT("Deploy smoke screen (-45% dmg, 14s)."), 0, FString(), FString(), true, TintStances);
        DrawGridSlot(10, GetRootedCommandIcon(GM, TEXT("retreat")),    TEXT("SCAT"), ScatterKey, TEXT(""), bHasSel, false, false, 0.f, FLinearColor(0.96f, 0.72f, 0.24f, 1.f), TEXT("Scatter"), 0, TEXT("SCATTER UNITS"), TEXT("Immediately disperse outward to dodge incoming barrages & missiles. (Z / 2x X)"), 0, FString(), FString(), true, TintStances);
    }
}

void AWW3HUD::DrawHoverTooltip()
{
    const FWW3CohHudTexSet Tex = FWW3CohHudDraw::ResolveTextures(CachedCohTextures, MissingCohTextureKeys);
    const float S = ActiveCohLayout.Scale;

    if (!HoveredCmdTitle.IsEmpty())
    {
        FString MetaLine;
        if (HoveredCmdCost > 0 && !HoveredCmdHotkey.IsEmpty())
            MetaLine = FString::Printf(TEXT("COST: $%d   |   HOTKEY: [%s]"), HoveredCmdCost, *HoveredCmdHotkey);
        else if (HoveredCmdCost > 0)
            MetaLine = FString::Printf(TEXT("COST: $%d"), HoveredCmdCost);
        else if (!HoveredCmdHotkey.IsEmpty())
            MetaLine = FString::Printf(TEXT("HOTKEY: [%s]"), *HoveredCmdHotkey);

        const FString Line2 = !HoveredCmdReqWarning.IsEmpty() ? HoveredCmdReqWarning : HoveredCmdRole;
        const float TW = FMath::Min(Canvas->ClipX - 24.f, FMath::RoundToFloat(380.f * S));
        const float TH = FMath::RoundToFloat((!MetaLine.IsEmpty() ? 94.f : 76.f) * S);

        const float AnchorX = (LastHoveredButtonRect.Z > 0.f) ? LastHoveredButtonRect.X : ActiveCohLayout.CommandGridRect.X;
        const float AnchorY = (LastHoveredButtonRect.W > 0.f) ? FMath::Min(LastHoveredButtonRect.Y, ActiveCohLayout.BottomBarRect.Y) : ActiveCohLayout.BottomBarRect.Y;
        const float TX = FMath::Clamp(AnchorX, 10.f, FMath::Max(10.f, Canvas->ClipX - TW - 10.f));
        const float TY = FMath::Clamp(AnchorY - TH - 8.f * S, 8.f, FMath::Max(8.f, Canvas->ClipY - TH - 8.f));

        FWW3CohHudDraw::DrawCohTooltip(Canvas, Tex, TX, TY, TW, TH,
            HoveredCmdTitle, MetaLine, HoveredCmdDesc, Line2,
            (!HoveredCmdReqWarning.IsEmpty() && bHoveredCmdWarningCritical) ? FLinearColor(1.0f, 0.44f, 0.34f, 1.f) : HoveredCmdAccent, S);
        return;
    }

    if (HoverTooltipTitle.IsEmpty()) return;
    const float TW = FMath::Min(Canvas->ClipX - 24.f, FMath::RoundToFloat(360.f * S));
    const float TH = FMath::RoundToFloat((!HoverTooltipLine2.IsEmpty() ? 80.f : 62.f) * S);
    const float AnchorX = (LastHoveredButtonRect.Z > 0.f) ? LastHoveredButtonRect.X : (Canvas->ClipX - TW - 12.f);
    const float AnchorY = (LastHoveredButtonRect.W > 0.f) ? FMath::Min(LastHoveredButtonRect.Y, ActiveCohLayout.BottomBarRect.Y) : ActiveCohLayout.BottomBarRect.Y;
    const float TX = FMath::Clamp(AnchorX, 10.f, FMath::Max(10.f, Canvas->ClipX - TW - 10.f));
    const float TY = FMath::Clamp(AnchorY - TH - 8.f * S, 8.f, FMath::Max(8.f, Canvas->ClipY - TH - 8.f));

    FWW3CohHudDraw::DrawCohTooltip(Canvas, Tex, TX, TY, TW, TH,
        HoverTooltipTitle, FString(), HoverTooltipLine1, HoverTooltipLine2, HoverTooltipAccent, S);
}

void AWW3HUD::DrawSelectedOrderReticles()
{
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!PC || !Canvas || PC->Selected.Num() == 0) return;

    // CoH Parity: ZERO persistent 2D yellow/amber dashed trajectory lines cutting across the screen!
    // Render ONLY subtle, grounded 3D perspective target rings on engaged enemies / force-fire ground points
    // (deduplicated per target) plus brief 0.8s click-confirm ground ring on move destinations.
    FVector CamLoc = FVector::ZeroVector;
    FRotator CamRot = FRotator::ZeroRotator;
    PC->GetPlayerViewPoint(CamLoc, CamRot);
    const FVector CamFwd = CamRot.Vector();
    const float MaxDrawY = ActiveCohLayout.BottomBarRect.Y - 4.f;

    auto DrawGroundRing = [&](const FVector& CenterWorld, float RadiusUU, const FLinearColor& RingCol, const FLinearColor& TickCol)
    {
        if (FVector::DotProduct(CenterWorld - CamLoc, CamFwd) < 160.f) return;

        constexpr int32 Segs = 18;
        FVector2D Pts[Segs];
        for (int32 s = 0; s < Segs; ++s)
        {
            const float Ang = (2.f * PI * static_cast<float>(s)) / static_cast<float>(Segs);
            const FVector WP = CenterWorld + FVector(FMath::Cos(Ang) * RadiusUU, FMath::Sin(Ang) * RadiusUU, 10.f);
            if (FVector::DotProduct(WP - CamLoc, CamFwd) < 120.f || !PC->ProjectWorldLocationToScreen(WP, Pts[s], true))
            {
                return;
            }
            if (Pts[s].X < -40.f || Pts[s].X > Canvas->ClipX + 40.f || Pts[s].Y < -40.f || Pts[s].Y > MaxDrawY)
            {
                return;
            }
        }
        for (int32 s = 0; s < Segs; ++s)
        {
            const FVector2D& A = Pts[s];
            const FVector2D& B = Pts[(s + 1) % Segs];
            DrawLine(A.X, A.Y, B.X, B.Y, RingCol, 1.45f);
        }
        // Four subtle grounded cardinal inward ticks
        for (int32 k = 0; k < 4; ++k)
        {
            const float Ang = (PI * 0.5f) * static_cast<float>(k);
            const FVector OuterW = CenterWorld + FVector(FMath::Cos(Ang) * (RadiusUU * 1.18f), FMath::Sin(Ang) * (RadiusUU * 1.18f), 10.f);
            const FVector InnerW = CenterWorld + FVector(FMath::Cos(Ang) * (RadiusUU * 0.72f), FMath::Sin(Ang) * (RadiusUU * 0.72f), 10.f);
            FVector2D OS, IS;
            if (PC->ProjectWorldLocationToScreen(OuterW, OS, true) && PC->ProjectWorldLocationToScreen(InnerW, IS, true) &&
                OS.Y <= MaxDrawY && IS.Y <= MaxDrawY)
            {
                DrawLine(OS.X, OS.Y, IS.X, IS.Y, TickCol, 1.2f);
            }
        }
    };

    TSet<const AWW3Entity*> DrawnHostiles;
    constexpr int32 MaxTargets = 6;
    int32 DrawnCount = 0;
    const int32 TotalSel = PC->Selected.Num();
    const int32 Stride = (TotalSel > 24) ? FMath::Max(1, TotalSel / 12) : 1;

    for (int32 i = 0; i < TotalSel && DrawnCount < MaxTargets; i += Stride)
    {
        AWW3Entity* E = PC->Selected[i].Get();
        if (!E || !E->IsAlive() || E->IsBuilding() || E->Team != PC->PlayerTeam) continue;

        AWW3Entity* AttackTarget = E->GetAttackTarget();
        const bool bHostileTarget = (AttackTarget != nullptr && AttackTarget->IsAlive() && AttackTarget->Team != PC->PlayerTeam);
        if (bHostileTarget)
        {
            if (DrawnHostiles.Contains(AttackTarget)) continue;
            DrawnHostiles.Add(AttackTarget);
            const float RingR = (AttackTarget->IsBuilding() || AttackTarget->Def.Category == EWW3Category::Vehicle) ? 55.f : 36.f;
            DrawGroundRing(AttackTarget->GetActorLocation(), RingR,
                FLinearColor(0.90f, 0.22f, 0.16f, 0.62f), FLinearColor(0.96f, 0.36f, 0.24f, 0.72f));
            ++DrawnCount;
        }
        else if (E->bForceFireGround)
        {
            DrawGroundRing(E->ForceFireLocation, 44.f,
                FLinearColor(0.92f, 0.32f, 0.18f, 0.56f), FLinearColor(0.96f, 0.62f, 0.24f, 0.68f));
            ++DrawnCount;
        }
    }
}

void AWW3HUD::UpdateAuthoredMenuVistaCamera(AWW3GameMode* GM, AWW3PlayerController* PC, float Dt)
{
    UWorld* W = GetWorld();
    if (!W || !GM || !PC) return;
    AWW3CameraPawn* Cam = Cast<AWW3CameraPawn>(PC->GetPawn());
    if (!Cam) return;

    MenuVistaTimeSec += FMath::Clamp(Dt, 0.f, 0.1f);

    // Frame a wide cinematic low-angle desert vista (24..28 deg pitch, arm ~4200 cm):
    // looking from SW of West Compound across the fortified walls & watchtower toward North Oasis palms & hazy desert ridge horizon.
    FVector FocusBase(-14600.f, 400.f, 460.f);
    float BaseYawDeg = -38.f;

    bool bFoundCompound = false;
    bool bFoundOasis = false;
    FVector CompoundLoc = FVector::ZeroVector;
    FVector OasisLoc = FVector::ZeroVector;
    for (TActorIterator<AWW3SectorVolume> It(W); It; ++It)
    {
        const AWW3SectorVolume* Vol = *It;
        if (!IsValid(Vol)) continue;
        const FString IdL = Vol->SectorId.ToString().ToLower();
        const FString NameL = Vol->DisplayName.ToLower();
        if (!bFoundCompound && (IdL.Contains(TEXT("compound")) || NameL.Contains(TEXT("compound")) || Vol->InitialOwnerTeam == 0))
        {
            CompoundLoc = Vol->GetActorLocation();
            bFoundCompound = true;
        }
        if (!bFoundOasis && (IdL.Contains(TEXT("oasis")) || NameL.Contains(TEXT("oasis"))))
        {
            OasisLoc = Vol->GetActorLocation();
            bFoundOasis = true;
        }
    }
    if (bFoundCompound)
    {
        FocusBase = CompoundLoc + FVector(900.f, -550.f, 110.f);
        if (bFoundOasis)
        {
            const FVector ToOasis = OasisLoc - CompoundLoc;
            BaseYawDeg = FMath::RadiansToDegrees(FMath::Atan2(ToOasis.Y, ToOasis.X)) + 8.f;
        }
    }

    const float YawDeg = BaseYawDeg + FMath::Sin(MenuVistaTimeSec * 0.065f) * 7.5f;
    const float PitchDeg = -(26.0f + FMath::Sin(MenuVistaTimeSec * 0.095f + 0.4f) * 1.8f); // 24.2..27.8 deg
    const float ArmLen = 4200.f + FMath::Cos(MenuVistaTimeSec * 0.075f) * 120.f;
    const float DriftRad = FMath::DegreesToRadians(YawDeg);
    const FVector FocusLoc = FocusBase + FVector(FMath::Cos(DriftRad) * 160.f, FMath::Sin(DriftRad) * 160.f, 0.f);

    Cam->SetActorLocation(FocusLoc);
    Cam->SetActorRotation(FRotator(0.f, YawDeg, 0.f));
    if (Cam->Arm)
    {
        Cam->Arm->TargetArmLength = ArmLen;
        Cam->Arm->SetRelativeRotation(FRotator(PitchDeg, 0.f, 0.f));
    }
}

void AWW3HUD::HideFrontlineDecals()
{
    for (TObjectPtr<UDecalComponent>& Slot : FrontlineDecalPool)
    {
        if (UDecalComponent* DC = Slot.Get(); IsValid(DC))
        {
            DC->SetVisibility(false);
        }
    }
}

void AWW3HUD::DrawWorldTerritoryBorders()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !GM->bIsAuthoredMap || !PC || CachedSectorPolys.Num() == 0)
    {
        HideFrontlineDecals();
        CachedFrontlineSig = 0;
        return;
    }

    // Lazy-load terrain-only CoH deferred decal frontline materials (buildings/walls/vehicles/soldiers have bReceivesDecals = false!)
    if (!bFrontlineMatsChecked)
    {
        bFrontlineMatsChecked = true;
        auto LoadFrontlineMat = [](const TCHAR* PkgPath) -> UMaterialInterface*
        {
            if (FPackageName::IsValidLongPackageName(PkgPath) && FPackageName::DoesPackageExist(PkgPath))
            {
                const FString ObjPath = FString::Printf(TEXT("%s.%s"), PkgPath, *FPackageName::GetShortName(PkgPath));
                FSoftObjectPath SoftPath(ObjPath);
                if (UMaterialInterface* Mat = Cast<UMaterialInterface>(SoftPath.TryLoad()))
                {
                    const UMaterial* BaseM = Mat->GetMaterial();
                    if (!BaseM || BaseM->MaterialDomain == MD_DeferredDecal)
                    {
                        return Mat;
                    }
                }
            }
            return nullptr;
        };
        FrontlineBlueMat = LoadFrontlineMat(TEXT("/Game/Environment/Desert/Materials/M_Decal_FrontlineBlue"));
        FrontlineRedMat  = LoadFrontlineMat(TEXT("/Game/Environment/Desert/Materials/M_Decal_FrontlineRed"));
    }

    // Gracefully skip if deferred decal materials are absent (ZERO floating 2D screen-space DrawLine sticks!)
    if (!IsValid(FrontlineBlueMat) && !IsValid(FrontlineRedMat))
    {
        HideFrontlineDecals();
        return;
    }

    // Collect ONLY alive HQ / Barracks building footprints for tight 1450 cm exclusion (keeps 04/05 HQ clean while rendering contested midfield borders!)
    TArray<FVector, TInlineAllocator<12>> ExclusionLocs;
    for (const AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && E->IsBuilding() &&
            (E->Def.Key == TEXT("hq") || E->Def.Key == TEXT("barracks")))
        {
            ExclusionLocs.Add(E->GetActorLocation());
        }
    }

    // Rebuild pooled UDecalComponents ONLY when sector ownership, sector count, or HQ/Barracks footprint changes (zero per-frame spawn overhead!)
    uint32 Sig = 2166136261u;
    auto MixU32 = [&Sig](uint32 V)
    {
        Sig ^= V;
        Sig *= 16777619u;
    };
    MixU32(static_cast<uint32>(PC->PlayerTeam + 17));
    MixU32(static_cast<uint32>(CachedSectorPolys.Num()));
    for (const FWW3CohSectorPoly& Sec : CachedSectorPolys)
    {
        MixU32(static_cast<uint32>(Sec.OwnerTeam + 8));
        MixU32(Sec.bRazed ? 1u : 0u);
        MixU32(Sec.bVictoryPoint ? 1u : 0u);
        MixU32(static_cast<uint32>(Sec.WorldVerts.Num()));
        MixU32(static_cast<uint32>(FMath::RoundToInt(Sec.CenterWorld.X * 0.01f)));
        MixU32(static_cast<uint32>(FMath::RoundToInt(Sec.CenterWorld.Y * 0.01f)));
    }
    MixU32(static_cast<uint32>(ExclusionLocs.Num()));
    for (const FVector& ExLoc : ExclusionLocs)
    {
        MixU32(static_cast<uint32>(FMath::RoundToInt(ExLoc.X * 0.01f)));
        MixU32(static_cast<uint32>(FMath::RoundToInt(ExLoc.Y * 0.01f)));
    }
    if (Sig == 0u) Sig = 1u;

    if (Sig == CachedFrontlineSig)
    {
        return;
    }
    CachedFrontlineSig = Sig;

    // Ensure AWW3HUD is unhidden (AHUD defaults to SetHidden(true)!) and owns a registered RootComponent so UE5 renders pooled deferred decals!
    if (IsHidden())
    {
        SetActorHiddenInGame(false);
    }
    USceneComponent* FrontlineRoot = GetRootComponent();
    if (!IsValid(FrontlineRoot))
    {
        FrontlineRoot = NewObject<USceneComponent>(this, TEXT("FrontlineRoot"));
        if (FrontlineRoot)
        {
            FrontlineRoot->SetMobility(EComponentMobility::Movable);
            SetRootComponent(FrontlineRoot);
            FrontlineRoot->RegisterComponent();
        }
    }
    else if (!FrontlineRoot->IsRegistered())
    {
        FrontlineRoot->RegisterComponent();
    }

    const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
    constexpr float HQExclusionRadiusUU = 1450.f;
    constexpr float InsetUU = 65.f;
    constexpr float StepUU = 460.f;
    constexpr float DashUU = 340.f;
    constexpr float HalfWidthUU = 42.f;
    constexpr float ParallelOffsetUU = 58.f;
    constexpr int32 MaxFrontlineDecals = 480;

    auto PointToSegDist2D = [](const FVector& P, const FVector& A, const FVector& B) -> float
    {
        const FVector2D AB(B.X - A.X, B.Y - A.Y);
        const float LenSq = AB.SizeSquared();
        if (LenSq < 1e-3f) return FVector::Dist2D(P, A);
        const float T = FMath::Clamp(FVector2D::DotProduct(FVector2D(P.X - A.X, P.Y - A.Y), AB) / LenSq, 0.f, 1.f);
        const FVector2D Closest(A.X + AB.X * T, A.Y + AB.Y * T);
        return FVector2D::Distance(FVector2D(P.X, P.Y), Closest);
    };

    int32 UsedDecals = 0;
    FCollisionQueryParams GroundQueryParams(SCENE_QUERY_STAT(WW3FrontlineGround), false);

    auto PlaceDecalDash = [&](const FVector& P0, const FVector& P1, UMaterialInterface* Mat)
    {
        if (!IsValid(Mat) || !IsValid(FrontlineRoot) || UsedDecals >= MaxFrontlineDecals) return;
        const float SegLen = FVector::Dist2D(P0, P1);
        if (SegLen < 40.f) return;

        // Strictly exclude any dash passing within 1450 cm of an alive HQ / Barracks building
        for (const FVector& ExLoc : ExclusionLocs)
        {
            if (PointToSegDist2D(ExLoc, P0, P1) < HQExclusionRadiusUU)
            {
                return;
            }
        }

        const FVector MidXY((P0.X + P1.X) * 0.5f, (P0.Y + P1.Y) * 0.5f, 0.f);
        const float FallbackZ = PathSys ? PathSys->SampleTerrainHeightZ(MidXY, true) : 0.f;
        float GroundZ = FallbackZ + 10.f;

        FHitResult GroundHit;
        const FVector TraceStart(MidXY.X, MidXY.Y, FallbackZ + 4000.f);
        const FVector TraceEnd(MidXY.X, MidXY.Y, FallbackZ - 4000.f);
        if (W->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_WorldStatic, GroundQueryParams))
        {
            // Keep decal anchored on desert terrain surface even if a wall/rock sits above the sample point
            if (!PathSys || FMath::Abs(GroundHit.ImpactPoint.Z - FallbackZ) <= 180.f)
            {
                GroundZ = GroundHit.ImpactPoint.Z + 10.f;
            }
        }

        const FVector SegDir = (P1 - P0) / SegLen;
        const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(SegDir.Y, SegDir.X));
        const float HalfSegLen = FMath::Clamp(SegLen * 0.5f, 30.f, 240.f);

        UDecalComponent* DC = nullptr;
        if (UsedDecals < FrontlineDecalPool.Num())
        {
            DC = FrontlineDecalPool[UsedDecals].Get();
        }
        if (!IsValid(DC))
        {
            DC = NewObject<UDecalComponent>(this);
            if (!DC) return;
            DC->SetMobility(EComponentMobility::Movable);
            DC->SetUsingAbsoluteLocation(true);
            DC->SetUsingAbsoluteRotation(true);
            DC->SetUsingAbsoluteScale(true);
            DC->SetupAttachment(FrontlineRoot);
            DC->SetHiddenInGame(false);
            DC->SetFadeScreenSize(0.0001f);
            DC->SortOrder = 3;
            DC->RegisterComponent();
            if (UsedDecals < FrontlineDecalPool.Num())
            {
                FrontlineDecalPool[UsedDecals] = DC;
            }
            else
            {
                FrontlineDecalPool.Add(DC);
            }
        }
        else if (!DC->IsRegistered())
        {
            DC->SetupAttachment(FrontlineRoot);
            DC->RegisterComponent();
        }

        DC->SetDecalMaterial(Mat);
        DC->DecalSize = FVector(320.f, HalfWidthUU, HalfSegLen);
        DC->SortOrder = 3;
        DC->SetFadeScreenSize(0.0001f);
        DC->SetHiddenInGame(false);
        DC->SetWorldLocationAndRotation(FVector(MidXY.X, MidXY.Y, GroundZ), FRotator(-90.f, YawDeg, 0.f));
        DC->SetVisibility(true);
        DC->MarkRenderStateDirty();
        ++UsedDecals;
    };

    for (int32 SecIdx = 0; SecIdx < CachedSectorPolys.Num(); ++SecIdx)
    {
        const FWW3CohSectorPoly& Sec = CachedSectorPolys[SecIdx];
        const int32 N = Sec.WorldVerts.Num();
        if (N < 3 || Sec.bRazed) continue;

        TArray<FVector, TInlineAllocator<12>> InsetVerts;
        InsetVerts.Reserve(N);
        for (int32 i = 0; i < N; ++i)
        {
            const FVector& V = Sec.WorldVerts[i];
            const FVector ToCenter(Sec.CenterWorld.X - V.X, Sec.CenterWorld.Y - V.Y, 0.f);
            const float Len = ToCenter.Size2D();
            const FVector IV = (Len > InsetUU * 2.f) ? (V + (ToCenter / Len) * InsetUU) : V;
            InsetVerts.Add(IV);
        }

        for (int32 i = 0; i < N; ++i)
        {
            const FVector& V0 = InsetVerts[i];
            const FVector& V1 = InsetVerts[(i + 1) % N];
            const float EdgeLen = FVector::Dist2D(V0, V1);
            if (EdgeLen < 120.f) continue;

            const FVector EdgeDir = (V1 - V0) / EdgeLen;
            const FVector EdgeMid = (V0 + V1) * 0.5f;
            FVector OutPerp(-EdgeDir.Y, EdgeDir.X, 0.f);
            if (FVector::DotProduct(OutPerp, (EdgeMid - Sec.CenterWorld).GetSafeNormal2D()) < 0.f)
            {
                OutPerp = -OutPerp;
            }

            // Skip outer map-perimeter edges: require a valid neighboring interior sector in the outward normal direction
            int32 NeighborIdx = INDEX_NONE;
            int32 NeighborOwner = -2;
            float BestNeighborDist = 28000.f;
            for (int32 OtherIdx = 0; OtherIdx < CachedSectorPolys.Num(); ++OtherIdx)
            {
                if (OtherIdx == SecIdx) continue;
                const FWW3CohSectorPoly& Other = CachedSectorPolys[OtherIdx];
                const FVector ToOther = Other.CenterWorld - Sec.CenterWorld;
                const float DistToOther = ToOther.Size2D();
                if (DistToOther < 100.f || DistToOther >= BestNeighborDist) continue;
                if (FVector::DotProduct(ToOther / DistToOther, OutPerp) > 0.35f)
                {
                    BestNeighborDist = DistToOther;
                    NeighborIdx = OtherIdx;
                    NeighborOwner = Other.OwnerTeam;
                }
            }
            if (NeighborIdx == INDEX_NONE) continue;

            // Emit parallel blue + red contested CoH frontline bands on every contested interior boundary
            const bool bContestedFrontline =
                ((Sec.OwnerTeam >= 0 && NeighborOwner != Sec.OwnerTeam) ||
                 (Sec.OwnerTeam == -1 && NeighborOwner >= 0));
            if (!bContestedFrontline) continue;

            UMaterialInterface* InnerMat = nullptr;
            UMaterialInterface* OuterMat = nullptr;
            if (Sec.OwnerTeam == PC->PlayerTeam)
            {
                InnerMat = FrontlineBlueMat;
                OuterMat = FrontlineRedMat;
            }
            else if (Sec.OwnerTeam >= 0)
            {
                InnerMat = FrontlineRedMat;
                OuterMat = FrontlineBlueMat;
            }
            else if (NeighborOwner >= 0)
            {
                InnerMat = (NeighborOwner == PC->PlayerTeam) ? FrontlineRedMat : FrontlineBlueMat;
                OuterMat = (NeighborOwner == PC->PlayerTeam) ? FrontlineBlueMat : FrontlineRedMat;
            }
            if (!InnerMat && !OuterMat) continue;

            // Gentle organic desert contour wobble vanishing smoothly at corners
            const float Phase = FMath::Fmod((V0.X + V1.X) * 0.00073f + (V0.Y + V1.Y) * 0.00117f, 2.f * PI);
            const float WobbleScale = FMath::Min(1.f, EdgeLen / 2200.f);
            auto EvalFrontlinePt = [&](float U, float BandOffsetUU) -> FVector
            {
                const float ClampedU = FMath::Clamp(U, 0.f, 1.f);
                const float Env = FMath::Sin(PI * ClampedU);
                const float Perturb = Env * WobbleScale *
                    (105.f * FMath::Sin(2.f * PI * ClampedU * 1.5f + Phase) +
                      36.f * FMath::Sin(2.f * PI * ClampedU * 3.5f - Phase * 0.7f));
                return FMath::Lerp(V0, V1, ClampedU) + OutPerp * (Perturb + BandOffsetUU);
            };

            auto EmitDashedBand = [&](UMaterialInterface* BandMat, float BandOffsetUU, float PhaseShiftUU)
            {
                if (!IsValid(BandMat)) return;
                for (float Pos = PhaseShiftUU; Pos < EdgeLen; Pos += StepUU)
                {
                    const float StartPos = FMath::Max(0.f, Pos);
                    const float EndPos = FMath::Min(EdgeLen, Pos + DashUU);
                    if (EndPos <= StartPos + 45.f) continue;
                    const FVector P0 = EvalFrontlinePt(StartPos / EdgeLen, BandOffsetUU);
                    const FVector P1 = EvalFrontlinePt(EndPos / EdgeLen, BandOffsetUU);
                    PlaceDecalDash(P0, P1, BandMat);
                }
            };

            // Parallel blue + red bands offset cleanly by +/- 58 cm perpendicular to the border edge
            EmitDashedBand(InnerMat, -ParallelOffsetUU, 0.f);
            EmitDashedBand(OuterMat, +ParallelOffsetUU, 40.f);
        }
    }

    // Hide any surplus pooled decals
    for (int32 idx = UsedDecals; idx < FrontlineDecalPool.Num(); ++idx)
    {
        if (UDecalComponent* DC = FrontlineDecalPool[idx].Get(); IsValid(DC))
        {
            DC->SetVisibility(false);
        }
    }

    UE_LOG(LogTemp, Display, TEXT("[WW3Frontline] Built %d terrain frontline decals (BlueMat=%d RedMat=%d)"),
        UsedDecals, (FrontlineBlueMat != nullptr) ? 1 : 0, (FrontlineRedMat != nullptr) ? 1 : 0);
}

void AWW3HUD::DrawWorldCoverHints()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !PC || !Canvas) return;

    // Collect authored cover hints once for this frame
    TArray<const AWW3CoverHint*, TInlineAllocator<48>> CoverHints;
    for (TActorIterator<AWW3CoverHint> It(W); It; ++It)
    {
        const AWW3CoverHint* Hint = *It;
        if (IsValid(Hint) && Hint->CoverLevel != EWW3CoverLevel::None)
        {
            CoverHints.Add(Hint);
        }
    }
    if (CoverHints.Num() == 0) return;

    FVector CamLoc = FVector::ZeroVector;
    FRotator CamRot = FRotator::ZeroRotator;
    PC->GetPlayerViewPoint(CamLoc, CamRot);
    const FVector CamFwd = CamRot.Vector();
    const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
    const float MaxDrawY = ActiveCohLayout.BottomBarRect.Y - 8.f;
    const float S = ActiveCohLayout.Scale;

    // 1. Crisp 4-5 dot CoH Directional Ground Cover Pip Strips along walls/sandbags for selected friendly infantry or infantry in cover
    if (GM->bIsAuthoredMap)
    {
        constexpr float SquadCoverRadiusSq = 620.f * 620.f;
        constexpr float MaxCamDistSq = 16000.f * 16000.f;
        constexpr float DotSpacingUU = 62.f;
        constexpr float SideOffsetUU = 42.f;
        constexpr float GroundLiftUU = 10.f;
        constexpr int32 MaxSquadClusters = 14;

        TSet<uint64> DrawnCoverBuckets;
        int32 ClustersDrawn = 0;

        for (const AWW3Entity* E : GM->Entities)
        {
            if (ClustersDrawn >= MaxSquadClusters) break;
            if (!E || !E->IsAlive() || E->Team != PC->PlayerTeam || E->IsBuilding() || E->Def.Category != EWW3Category::Infantry)
            {
                continue;
            }
            const bool bInCover = (E->CoverState != EWW3CombatCoverState::Exposed || E->CurrentCover != EWW3CoverLevel::None);
            if (!E->bSelected && !bInCover)
            {
                continue;
            }

            const FVector ELoc = E->GetActorLocation();
            if (FVector::DotProduct(ELoc - CamLoc, CamFwd) < 160.f) continue;
            if (FVector::DistSquared(ELoc, CamLoc) > MaxCamDistSq) continue;

            const AWW3CoverHint* BestHint = nullptr;
            float BestDistSq = SquadCoverRadiusSq;
            float BestAlong = 0.f;
            FVector BestClosestPt = FVector::ZeroVector;

            for (const AWW3CoverHint* Hint : CoverHints)
            {
                const FVector HLoc = Hint->GetActorLocation();
                FVector HTangent = Hint->GetActorRightVector().GetSafeNormal2D();
                if (HTangent.IsNearlyZero()) HTangent = FVector::RightVector;
                const float HHalfLen = FMath::Max(60.f, Hint->LengthUU * 0.5f);
                const float ProjAlong = FMath::Clamp(FVector::DotProduct(ELoc - HLoc, HTangent), -HHalfLen, HHalfLen);
                const FVector ClosestPt = HLoc + HTangent * ProjAlong;
                const float DSq = FVector::DistSquared2D(ELoc, ClosestPt);
                if (DSq <= BestDistSq)
                {
                    BestDistSq = DSq;
                    BestHint = Hint;
                    BestAlong = ProjAlong;
                    BestClosestPt = ClosestPt;
                }
            }
            if (!BestHint) continue;

            const FVector HintLoc = BestHint->GetActorLocation();
            FVector Tangent = BestHint->GetActorRightVector().GetSafeNormal2D();
            if (Tangent.IsNearlyZero()) Tangent = FVector::RightVector;
            FVector CoverN = BestHint->GetCoverNormal().GetSafeNormal2D();
            if (CoverN.IsNearlyZero()) CoverN = FVector(-Tangent.Y, Tangent.X, 0.f);
            const FVector ToSquad2D(ELoc.X - BestClosestPt.X, ELoc.Y - BestClosestPt.Y, 0.f);
            if (ToSquad2D.SizeSquared2D() > 1.f && FVector::DotProduct(ToSquad2D, CoverN) < 0.f)
            {
                CoverN = -CoverN;
            }

            const float HalfLen = FMath::Max(60.f, BestHint->LengthUU * 0.5f);
            const int32 NumDots = (BestHint->LengthUU >= 360.f) ? 5 : 4;
            const float IdealSpanHalf = 0.5f * static_cast<float>(NumDots - 1) * DotSpacingUU;
            const float SpanHalf = FMath::Min(HalfLen, IdealSpanHalf);
            const float CenterAlong = (HalfLen > SpanHalf)
                ? FMath::Clamp(BestAlong, -HalfLen + SpanHalf, HalfLen - SpanHalf)
                : 0.f;

            const int32 BucketIdx = FMath::RoundToInt(CenterAlong / 260.f);
            const uint64 BucketKey = (static_cast<uint64>(BestHint->GetUniqueID()) << 16) ^ static_cast<uint64>(BucketIdx + 1024);
            if (DrawnCoverBuckets.Contains(BucketKey)) continue;
            DrawnCoverBuckets.Add(BucketKey);

            const bool bHeavy = (BestHint->CoverLevel == EWW3CoverLevel::Heavy);

            bool bAnyDotVisible = false;
            for (int32 d = 0; d < NumDots; ++d)
            {
                const float Frac = static_cast<float>(d) / static_cast<float>(NumDots - 1);
                const float Along = CenterAlong + (Frac - 0.5f) * 2.f * SpanHalf;
                FVector Pt = HintLoc + Tangent * Along + CoverN * SideOffsetUU;
                Pt.Z = (PathSys ? PathSys->SampleTerrainHeightZ(Pt, true) : ELoc.Z) + GroundLiftUU;
                if (FVector::DotProduct(Pt - CamLoc, CamFwd) < 160.f) continue;

                FVector2D SP;
                if (!PC->ProjectWorldLocationToScreen(Pt, SP, true)) continue;
                if (SP.X < 10.f || SP.X > Canvas->ClipX - 10.f || SP.Y < 10.f || SP.Y > MaxDrawY) continue;

                FWW3CohHudDraw::DrawGroundCoverDot(Canvas, SP.X, SP.Y, bHeavy, S);
                bAnyDotVisible = true;
            }

            if (bAnyDotVisible)
            {
                ++ClustersDrawn;
            }
        }
    }

    // 2. Contextual hover-cursor cover-snap preview when player selects friendly infantry & moves mouse over cover
    if (PC->Selected.Num() == 0) return;

    bool bHasSelectedInfantry = false;
    for (const TWeakObjectPtr<AWW3Entity>& WeakE : PC->Selected)
    {
        if (const AWW3Entity* E = WeakE.Get())
        {
            if (E->IsAlive() && E->Team == PC->PlayerTeam && !E->IsBuilding() && E->Def.Category == EWW3Category::Infantry)
            {
                bHasSelectedInfantry = true;
                break;
            }
        }
    }
    if (!bHasSelectedInfantry) return;

    float MX = 0.f, MY = 0.f;
    if (!PC->GetMousePosition(MX, MY)) return;
    if (MX <= 2.f || MY <= 2.f || MX >= Canvas->ClipX - 2.f || MY >= ActiveCohLayout.BottomBarRect.Y - 2.f) return;
    const FVector2D MousePos(MX, MY);
    if (IsPointOverHUD(MousePos)) return;

    if (LastCoverCursorPos.X < 0.f)
    {
        LastCoverCursorPos = MousePos;
    }
    else if (FVector2D::DistSquared(MousePos, LastCoverCursorPos) > 16.f)
    {
        bUserMovedCursor = true;
        LastCoverCursorPos = MousePos;
    }

    static const bool bPlaytestMode = WW3DebugCli::Param(TEXT("WW3Playtest"));
    const bool bRmbHeld = PC->IsInputKeyDown(EKeys::RightMouseButton);
    if (bPlaytestMode && !bRmbHeld && !bUserMovedCursor)
    {
        return;
    }

    FVector RayOrig, RayDir;
    if (!PC->DeprojectMousePositionToWorld(RayOrig, RayDir)) return;
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WW3CoverCursor), false);
    if (!W->LineTraceSingleByChannel(Hit, RayOrig, RayOrig + RayDir * 60000.f, ECC_Visibility, Params))
    {
        return;
    }
    const FVector CursorWorld = Hit.ImpactPoint;
    constexpr float HoverRadiusSq = 700.f * 700.f;

    const AWW3CoverHint* HoverHint = nullptr;
    float HoverBestDistSq = HoverRadiusSq;
    for (const AWW3CoverHint* Hint : CoverHints)
    {
        const FVector HLoc = Hint->GetActorLocation();
        const FVector HTangent = Hint->GetActorRightVector().GetSafeNormal2D();
        const float HHalfLen = FMath::Max(60.f, Hint->LengthUU * 0.5f);
        const float ProjAlong = FMath::Clamp(FVector::DotProduct(CursorWorld - HLoc, HTangent), -HHalfLen, HHalfLen);
        const FVector ClosestPt = HLoc + HTangent * ProjAlong;
        const float DSq = FVector::DistSquared2D(CursorWorld, ClosestPt);
        if (DSq <= HoverBestDistSq)
        {
            HoverBestDistSq = DSq;
            HoverHint = Hint;
        }
    }
    if (!HoverHint) return;

    const FVector HintLoc = HoverHint->GetActorLocation();
    FVector CoverN = HoverHint->GetCoverNormal();
    if (HoverHint->bBothSides)
    {
        const FVector ToCursor = (CursorWorld - HintLoc).GetSafeNormal2D();
        if (FVector::DotProduct(ToCursor, CoverN) < 0.f)
        {
            CoverN = -CoverN;
        }
    }
    const FVector Tangent = HoverHint->GetActorRightVector().GetSafeNormal2D();
    const float HalfLen = FMath::Max(60.f, HoverHint->LengthUU * 0.5f);
    const int32 NumDots = FMath::Clamp(FMath::RoundToInt(HoverHint->LengthUU / 160.f), 3, 9);
    const bool bHeavy = (HoverHint->CoverLevel == EWW3CoverLevel::Heavy);

    const int32 MidIdx = NumDots / 2;
    bool bHasMidScreen = false;
    FVector2D MidScreen = FVector2D::ZeroVector;

    for (int32 d = 0; d < NumDots; ++d)
    {
        const float Frac = (NumDots > 1) ? (static_cast<float>(d) / static_cast<float>(NumDots - 1)) : 0.5f;
        const float Along = (Frac - 0.5f) * 2.f * HalfLen;
        FVector Pt = HintLoc + Tangent * Along + CoverN * 48.f;
        Pt.Z = (PathSys ? PathSys->SampleTerrainHeightZ(Pt, true) : HintLoc.Z) + 8.f;
        if (FVector::DotProduct(Pt - CamLoc, CamFwd) < 160.f) continue;

        FVector2D SP;
        if (!PC->ProjectWorldLocationToScreen(Pt, SP, true)) continue;
        if (SP.X < 10.f || SP.X > Canvas->ClipX - 10.f || SP.Y < 10.f || SP.Y > MaxDrawY) continue;

        FWW3CohHudDraw::DrawGroundCoverDot(Canvas, SP.X, SP.Y, bHeavy, S);

        if (d == MidIdx)
        {
            bHasMidScreen = true;
            MidScreen = SP;
        }
    }

    if (bHasMidScreen)
    {
        FWW3CohHudDraw::DrawCoverShieldIcon(Canvas, MidScreen.X, MidScreen.Y - 19.f, 13.f,
            bHeavy ? EWW3CombatCoverState::Heavy : EWW3CombatCoverState::Light, false);
    }
}

void AWW3HUD::DrawMarqueeAndMarkers()
{
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!PC) return;

    DrawSelectedOrderReticles();

    if (PC->bIsBoxSelecting)
    {
        const float X = FMath::Min(PC->BoxStart.X, PC->BoxCurrent.X);
        const float Y = FMath::Min(PC->BoxStart.Y, PC->BoxCurrent.Y);
        const float W = FMath::Abs(PC->BoxCurrent.X - PC->BoxStart.X);
        const float H = FMath::Abs(PC->BoxCurrent.Y - PC->BoxStart.Y);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, W, H, FLinearColor(0.18f, 0.88f, 0.36f, 0.14f));
        const FLinearColor Border(0.24f, 1.0f, 0.42f, 0.92f);
        DrawLine(X, Y, X + W, Y, Border, 2.f);
        DrawLine(X + W, Y, X + W, Y + H, Border, 2.f);
        DrawLine(X + W, Y + H, X, Y + H, Border, 2.f);
        DrawLine(X, Y + H, X, Y, Border, 2.f);
    }

    // Formation drag preview: subtle translucent placement pips (no glaring thick lines or unit move arrows)
    if (PC->bRightDraggingLine && FVector::Dist2D(PC->RightDragStartWorld, PC->RightDragEndWorld) >= 320.f)
    {
        FVector2D S0, S1;
        if (PC->ProjectWorldLocationToScreen(PC->RightDragStartWorld, S0, true) &&
            PC->ProjectWorldLocationToScreen(PC->RightDragEndWorld, S1, true))
        {
            const int32 NumPips = FMath::Clamp(PC->Selected.Num(), 2, 12);
            for (int32 p = 0; p < NumPips; ++p)
            {
                const float A = static_cast<float>(p) / static_cast<float>(NumPips - 1);
                const FVector2D P = FMath::Lerp(S0, S1, A);
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 4.5f, P.Y - 4.5f, 9.f, 9.f, FLinearColor(0.06f, 0.10f, 0.08f, 0.34f));
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - 2.5f, P.Y - 2.5f, 5.f, 5.f, FLinearColor(0.32f, 0.90f, 0.54f, 0.56f));
                if (p + 1 < NumPips)
                {
                    const float NextA = static_cast<float>(p + 1) / static_cast<float>(NumPips - 1);
                    const FVector2D MidP = FMath::Lerp(S0, S1, (A + NextA) * 0.5f);
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, MidP.X - 1.f, MidP.Y - 1.f, 2.f, 2.f, FLinearColor(0.32f, 0.88f, 0.54f, 0.24f));
                }
            }
        }
    }

    if (PC->OrderMarkerTimer > 0.f)
    {
        // OrderMarkerTimer starts at 0.85s in PC; fade crisply over 0.55s with subtle low-alpha concentric click feedback
        constexpr float InitialOrderDuration = 0.85f;
        constexpr float CrispFadeDuration = 0.55f;
        const float Elapsed = FMath::Max(0.f, InitialOrderDuration - PC->OrderMarkerTimer);
        if (Elapsed < CrispFadeDuration)
        {
            FVector2D S;
            if (PC->ProjectWorldLocationToScreen(PC->LastOrderWorld, S, true))
            {
                const float T = FMath::Clamp(Elapsed / CrispFadeDuration, 0.f, 1.f);
                const float Fade = FMath::Pow(1.f - T, 1.35f);
                const float OuterAlpha = FMath::Min(0.34f, 0.34f * Fade);
                const float InnerAlpha = FMath::Min(0.28f, 0.28f * Fade);
                const FLinearColor OuterCol = PC->bLastOrderMoveOnly
                    ? FLinearColor(0.24f, 0.94f, 0.44f, OuterAlpha)
                    : (PC->bLastOrderAttack
                        ? FLinearColor(0.96f, 0.28f, 0.20f, OuterAlpha)
                        : FLinearColor(0.86f, 0.74f, 0.32f, OuterAlpha));
                const FLinearColor InnerCol = PC->bLastOrderMoveOnly
                    ? FLinearColor(0.40f, 0.98f, 0.58f, InnerAlpha)
                    : (PC->bLastOrderAttack
                        ? FLinearColor(0.98f, 0.58f, 0.22f, InnerAlpha)
                        : FLinearColor(0.68f, 0.82f, 0.46f, InnerAlpha));

                const float ROuter = FMath::Lerp(5.f, 15.f, FMath::Pow(T, 0.62f));
                const float RInner = FMath::Lerp(2.5f, 7.f, T);
                constexpr int32 Segs = 16;
                for (int32 i = 0; i < Segs; ++i)
                {
                    const float A0 = (2.f * PI * i) / Segs;
                    const float A1 = (2.f * PI * (i + 1)) / Segs;
                    const float C0 = FMath::Cos(A0), S0 = FMath::Sin(A0);
                    const float C1 = FMath::Cos(A1), S1 = FMath::Sin(A1);
                    DrawLine(S.X + C0 * ROuter, S.Y + S0 * ROuter, S.X + C1 * ROuter, S.Y + S1 * ROuter, OuterCol, 1.05f);
                    DrawLine(S.X + C0 * RInner, S.Y + S0 * RInner, S.X + C1 * RInner, S.Y + S1 * RInner, InnerCol, 0.9f);
                }
            }
        }
    }

    // 3D-projected guard zone/escort tethers & dotted waypoint paths / diamond pips for selected AWW3Entities
    for (const TWeakObjectPtr<AWW3Entity>& WPtr : PC->Selected)
    {
        AWW3Entity* E = WPtr.Get();
        if (!E || !E->IsAlive() || E->IsBuilding()) continue;
        const TArray<FWW3UnifiedWaypoint>& Wps = E->GetWaypointQueue();
        if (!E->bGuardOrder && Wps.Num() == 0) continue;

        auto DrawDottedSeg = [&](const FVector2D& S0, const FVector2D& S1, const FLinearColor& Col, float Thick)
        {
            const float SegLen = FVector2D::Distance(S0, S1);
            const int32 Steps = FMath::Clamp(FMath::FloorToInt(SegLen / 14.f), 1, 64);
            for (int32 s = 0; s < Steps; ++s)
            {
                const float T0 = static_cast<float>(s) / Steps;
                const float T1 = FMath::Min(1.f, (static_cast<float>(s) + 0.5f) / Steps);
                const FVector2D D0 = FMath::Lerp(S0, S1, T0);
                const FVector2D D1 = FMath::Lerp(S0, S1, T1);
                DrawLine(D0.X, D0.Y, D1.X, D1.Y, Col, Thick);
            }
        };
        auto DrawDiamondPip = [&](const FVector2D& C, float R, const FLinearColor& Col)
        {
            DrawLine(C.X, C.Y - R, C.X + R, C.Y, Col, 1.6f);
            DrawLine(C.X + R, C.Y, C.X, C.Y + R, Col, 1.6f);
            DrawLine(C.X, C.Y + R, C.X - R, C.Y, Col, 1.6f);
            DrawLine(C.X - R, C.Y, C.X, C.Y - R, Col, 1.6f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, C.X - 1.5f, C.Y - 1.5f, 3.f, 3.f, Col);
        };

        if (E->bGuardOrder)
        {
            if (AWW3Entity* Escort = E->GuardFollowTarget.Get(); Escort && Escort->IsAlive())
            {
                const FLinearColor EscortTetherCol(0.26f, 0.94f, 0.78f, 0.56f);
                const FLinearColor EscortPipCol(0.32f, 0.96f, 0.82f, 0.90f);
                FVector2D S0, S1;
                const bool bHasS1 = PC->ProjectWorldLocationToScreen(Escort->GetActorLocation(), S1, true);
                if (bHasS1 && PC->ProjectWorldLocationToScreen(E->GetActorLocation(), S0, true))
                {
                    DrawDottedSeg(S0, S1, EscortTetherCol, 1.2f);
                }
                if (bHasS1)
                {
                    DrawDiamondPip(S1, 5.5f, EscortPipCol);
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("[ESCORT]"), S1.X + 8.f, S1.Y - 7.f, EscortPipCol, 0.60f);
                }
            }
            else if (!E->GuardAnchor.IsNearlyZero(1.f))
            {
                const FLinearColor GuardTetherCol(0.28f, 0.90f, 0.66f, 0.52f);
                const FLinearColor GuardZoneCol(0.28f, 0.92f, 0.68f, 0.44f);
                const FLinearColor GuardPipCol(0.34f, 0.96f, 0.72f, 0.86f);
                FVector2D S0, S1;
                const bool bHasS1 = PC->ProjectWorldLocationToScreen(E->GuardAnchor, S1, true);
                if (bHasS1 && PC->ProjectWorldLocationToScreen(E->GetActorLocation(), S0, true))
                {
                    DrawDottedSeg(S0, S1, GuardTetherCol, 1.15f);
                }
                if (bHasS1)
                {
                    DrawDiamondPip(S1, 5.0f, GuardPipCol);
                }

                // Projected ground diamond/ring indicator showing the guarded zone radius
                const float GuardZoneRadius = 600.f;
                constexpr int32 ZoneSegs = 8;
                FVector2D PrevRingPt = FVector2D::ZeroVector;
                bool bHasPrevRingPt = false;
                for (int32 zi = 0; zi <= ZoneSegs; ++zi)
                {
                    const float Ang = (2.f * PI * static_cast<float>(zi % ZoneSegs)) / static_cast<float>(ZoneSegs);
                    const FVector WorldPt = E->GuardAnchor + FVector(FMath::Cos(Ang) * GuardZoneRadius, FMath::Sin(Ang) * GuardZoneRadius, 12.f);
                    FVector2D ScreenPt;
                    if (PC->ProjectWorldLocationToScreen(WorldPt, ScreenPt, true))
                    {
                        if (bHasPrevRingPt)
                        {
                            DrawLine(PrevRingPt.X, PrevRingPt.Y, ScreenPt.X, ScreenPt.Y, GuardZoneCol, 1.35f);
                        }
                        PrevRingPt = ScreenPt;
                        bHasPrevRingPt = true;
                    }
                    else
                    {
                        bHasPrevRingPt = false;
                    }
                }
            }
        }

        if (Wps.Num() == 0) continue;

        FVector PrevWorld = E->GetActorLocation();
        if (E->HasMoveOrder())
        {
            const FVector ActiveGoal = E->GetMoveTarget();
            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(PrevWorld, S0, true) && PC->ProjectWorldLocationToScreen(ActiveGoal, S1, true))
            {
                const FLinearColor ActiveCol = E->IsAttackMoveOrder()
                    ? FLinearColor(0.86f, 0.56f, 0.24f, 0.38f)
                    : FLinearColor(0.64f, 0.80f, 0.46f, 0.38f);
                DrawDottedSeg(S0, S1, ActiveCol, 1.05f);
                DrawDiamondPip(S1, 3.6f, ActiveCol);
            }
            PrevWorld = ActiveGoal;
        }

        for (int32 wi = 0; wi < Wps.Num(); ++wi)
        {
            const FWW3UnifiedWaypoint& Wp = Wps[wi];
            FLinearColor WpCol(0.64f, 0.80f, 0.46f, 0.44f);
            if (Wp.OrderType == EWW3MassOrderType::AttackMove || Wp.OrderType == EWW3MassOrderType::AttackTarget)
            {
                WpCol = FLinearColor(0.88f, 0.32f, 0.22f, 0.48f);
            }
            else if (Wp.OrderType == EWW3MassOrderType::ForceFireGround)
            {
                WpCol = FLinearColor(0.92f, 0.62f, 0.22f, 0.50f);
            }
            else if (Wp.OrderType == EWW3MassOrderType::Guard)
            {
                WpCol = FLinearColor(0.54f, 0.78f, 0.86f, 0.46f);
            }

            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(PrevWorld, S0, true) && PC->ProjectWorldLocationToScreen(Wp.WorldPos, S1, true))
            {
                DrawDottedSeg(S0, S1, WpCol, 1.1f);
                DrawDiamondPip(S1, 4.0f, WpCol);
                if (Wps.Num() > 1)
                {
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::FromInt(wi + 1), S1.X + 7.f, S1.Y - 7.f, WpCol, 0.60f);
                }
            }
            PrevWorld = Wp.WorldPos;
        }
    }

    // CoH-style off-map strike targeting corridor (thin golden-yellow corridor rails + small crisp crimson flare reticle like ref5)
    if (PC->CommandMode == EWW3CommandMode::TargetSuperweapon ||
        PC->CommandMode == EWW3CommandMode::TargetGeneralPower ||
        PC->CommandMode == EWW3CommandMode::TargetBunkerBuster ||
        PC->CommandMode == EWW3CommandMode::TargetNationPower ||
        PC->CommandMode == EWW3CommandMode::TargetBlocSignature)
    {
        float MX = 0.f, MY = 0.f;
        if (PC->GetMousePosition(MX, MY))
        {
            const bool bSW = (PC->CommandMode == EWW3CommandMode::TargetSuperweapon);
            const FLinearColor GoldRail(0.94f, 0.80f, 0.28f, 0.84f);
            const FLinearColor GoldDim(0.94f, 0.80f, 0.28f, 0.44f);
            const FLinearColor FlareRed(0.92f, 0.22f, 0.16f, 0.94f);
            const float HalfSpan = bSW ? 46.f : 34.f;
            const float HalfCorridor = bSW ? 16.f : 12.f;

            // Parallel thin golden-yellow targeting corridor rails + end brackets
            DrawLine(MX - HalfSpan, MY - HalfCorridor, MX + HalfSpan, MY - HalfCorridor, GoldRail, 1.25f);
            DrawLine(MX - HalfSpan, MY + HalfCorridor, MX + HalfSpan, MY + HalfCorridor, GoldRail, 1.25f);
            DrawLine(MX - HalfSpan, MY - HalfCorridor, MX - HalfSpan, MY - HalfCorridor + 6.f, GoldDim, 1.1f);
            DrawLine(MX + HalfSpan, MY - HalfCorridor, MX + HalfSpan, MY - HalfCorridor + 6.f, GoldDim, 1.1f);
            DrawLine(MX - HalfSpan, MY + HalfCorridor, MX - HalfSpan, MY + HalfCorridor - 6.f, GoldDim, 1.1f);
            DrawLine(MX + HalfSpan, MY + HalfCorridor, MX + HalfSpan, MY + HalfCorridor - 6.f, GoldDim, 1.1f);

            // Small crisp crimson flare reticle at exact aim center
            const float R = 5.5f;
            DrawLine(MX - R - 3.f, MY, MX - 2.f, MY, FlareRed, 1.3f);
            DrawLine(MX + 2.f, MY, MX + R + 3.f, MY, FlareRed, 1.3f);
            DrawLine(MX, MY - R - 3.f, MX, MY - 2.f, FlareRed, 1.3f);
            DrawLine(MX, MY + 2.f, MX, MY + R + 3.f, FlareRed, 1.3f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, MX - 1.5f, MY - 1.5f, 3.f, 3.f, FlareRed);

            const TCHAR* StrikePrompt = bSW
                ? TEXT("RMB: LAUNCH STRATEGIC STRIKE")
                : (PC->CommandMode == EWW3CommandMode::TargetBunkerBuster ? TEXT("RMB: CALL BUNKER BUSTER") : TEXT("RMB: CALL OFF-MAP BARRAGE"));
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, StrikePrompt, MX + HalfSpan + 8.f, MY - 7.f, GoldRail, 0.72f);
        }
    }

    // Zero Hour cursor mode indicator near mouse cursor
    if (const UWW3CommandRouterSubsystem* Router = GetWorld() ? GetWorld()->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr)
    {
        const EWW3CommandCursorMode CMode = Router->GetCursorMode();
        if (CMode != EWW3CommandCursorMode::Default)
        {
            float MX = 0.f, MY = 0.f;
            if (PC->GetMousePosition(MX, MY))
            {
                FString Tag;
                FString SubTag;
                FLinearColor Col = FLinearColor::White;
                bool bDrawCrosshair = false;

                const bool bLeftConfirm = (PC->GetActiveMouseScheme() == 1);

                switch (CMode)
                {
                case EWW3CommandCursorMode::AttackMove:
                    Tag = bLeftConfirm ? TEXT("[ATTACK-MOVE: LMB]") : TEXT("[ATTACK-MOVE: RMB | LMB CANCEL]");
                    Col = FLinearColor(0.98f, 0.24f, 0.20f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::ForceFire:
                    Tag = bLeftConfirm ? TEXT("[FORCE-FIRE: LMB]") : TEXT("[FORCE-FIRE: RMB | LMB CANCEL]");
                    Col = FLinearColor(1.0f, 0.56f, 0.14f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::Guard:
                    Tag = bLeftConfirm ? TEXT("[GUARD AREA/UNIT: LMB]") : TEXT("[GUARD AREA/UNIT: RMB | 2xG HERE | LMB CANCEL]");
                    Col = FLinearColor(0.24f, 0.90f, 1.0f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::PlaceBuilding:
                    Tag = FString::Printf(TEXT("[BUILD LMB | R ROT %.0f° | RMB CANCEL]"), PC->BuildGhostYawDeg);
                    Col = PC->bPlacementValid ? FLinearColor(0.24f, 0.96f, 0.44f, 0.96f) : FLinearColor(0.98f, 0.24f, 0.20f, 0.96f);
                    if (!PC->bPlacementValid && !PC->PlacementFailReason.IsEmpty())
                    {
                        SubTag = PC->PlacementFailReason;
                    }
                    break;
                case EWW3CommandCursorMode::WaypointAppend:
                    Tag = TEXT("[QUEUE WAYPOINT +RMB]");
                    Col = FLinearColor(0.74f, 0.96f, 0.34f, 0.94f);
                    break;
                default:
                    break;
                }

                if (bDrawCrosshair)
                {
                    const float R = 14.f;
                    DrawLine(MX - R, MY, MX - 4.f, MY, Col, 1.8f);
                    DrawLine(MX + 4.f, MY, MX + R, MY, Col, 1.8f);
                    DrawLine(MX, MY - R, MX, MY - 4.f, Col, 1.8f);
                    DrawLine(MX, MY + 4.f, MX, MY + R, Col, 1.8f);
                }

                if (!Tag.IsEmpty())
                {
                    const float TagW = FMath::Max(118.f, static_cast<float>(FMath::Max(Tag.Len(), SubTag.Len())) * 7.8f + 14.f);
                    const float TagH = SubTag.IsEmpty() ? 20.f : 34.f;
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, MX + 18.f, MY - 10.f, TagW, TagH, FLinearColor(0.03f, 0.04f, 0.06f, 0.86f));
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Tag, MX + 23.f, MY - 7.f, Col, 0.72f);
                    if (!SubTag.IsEmpty())
                    {
                        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SubTag, MX + 23.f, MY + 8.f, FLinearColor(0.98f, 0.56f, 0.48f, 0.95f), 0.62f);
                    }
                }
            }
        }
    }

    // Test Range: Persistent 3D Blue/Red Spawn Beacon rings + Live Cursor Ground Placement Ring & 1x/5x/10x Formation Footprint Preview!
    if (AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
        GM && GM->MatchMode == EWW3MatchMode::TestRange && !GM->bInMainMenu)
    {
        auto DrawGroundRing3D = [&](const FVector& CenterWorld, float RadiusUU, const FLinearColor& RingCol, float Thick, int32 Segs = 20)
        {
            FVector2D PrevPt = FVector2D::ZeroVector;
            bool bHasPrev = false;
            for (int32 si = 0; si <= Segs; ++si)
            {
                const float Ang = (2.f * PI * static_cast<float>(si % Segs)) / static_cast<float>(Segs);
                const FVector WP = CenterWorld + FVector(FMath::Cos(Ang) * RadiusUU, FMath::Sin(Ang) * RadiusUU, 16.f);
                FVector2D SP;
                if (PC->ProjectWorldLocationToScreen(WP, SP, true))
                {
                    if (bHasPrev)
                    {
                        DrawLine(PrevPt.X, PrevPt.Y, SP.X, SP.Y, RingCol, Thick);
                    }
                    PrevPt = SP;
                    bHasPrev = true;
                }
                else
                {
                    bHasPrev = false;
                }
            }
        };

        const float BeaconPulse = 0.78f + 0.22f * FMath::Sin(GM->MatchTime * 3.5f);
        auto DrawSpawnBeacon = [&](const FVector& PinWorld, const FLinearColor& BaseCol, const TCHAR* Label)
        {
            if (PinWorld.IsNearlyZero()) return;
            DrawGroundRing3D(PinWorld, 310.f, FLinearColor(BaseCol.R, BaseCol.G, BaseCol.B, 0.58f * BeaconPulse), 1.7f, 20);
            DrawGroundRing3D(PinWorld, 145.f, FLinearColor(BaseCol.R, BaseCol.G, BaseCol.B, 0.36f * BeaconPulse), 1.15f, 16);
            FVector2D CenterS;
            if (PC->ProjectWorldLocationToScreen(PinWorld + FVector(0.f, 0.f, 22.f), CenterS, true))
            {
                const float Cr = 6.f;
                DrawLine(CenterS.X - Cr, CenterS.Y, CenterS.X + Cr, CenterS.Y, BaseCol, 1.5f);
                DrawLine(CenterS.X, CenterS.Y - Cr, CenterS.X, CenterS.Y + Cr, BaseCol, 1.5f);
                const float PillW = 92.f;
                const float PillH = 16.f;
                FWW3TacticalHUDHelper::DrawRectFill(Canvas, CenterS.X - PillW * 0.5f, CenterS.Y - 24.f, PillW, PillH, FLinearColor(0.03f, 0.04f, 0.06f, 0.78f));
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Label, CenterS.X, CenterS.Y - 22.f, BaseCol, 0.64f, false, true);
            }
        };

        DrawSpawnBeacon(GM->TestRangeBlueSpawnPin, FLinearColor(0.28f, 0.84f, 1.0f, 0.92f), TEXT("[BLUE SPAWN]"));
        DrawSpawnBeacon(GM->TestRangeRedSpawnPin, FLinearColor(1.0f, 0.34f, 0.26f, 0.92f), TEXT("[RED SPAWN]"));

        const bool bSettingPin = GM->bTestRangeSettingBluePin || GM->bTestRangeSettingRedPin;
        if ((GM->bTestRangeClickToSpawn || bSettingPin) && PC->CommandMode == EWW3CommandMode::Normal)
        {
            float MX = 0.f, MY = 0.f;
            if (PC->GetMousePosition(MX, MY) && !IsPointOverHUD(FVector2D(MX, MY)))
            {
                const bool bUseBlue = GM->bTestRangeSettingBluePin || (!GM->bTestRangeSettingRedPin && GM->TestRangeSpawnTeam == 0);
                const FLinearColor ActiveCol = bUseBlue
                    ? FLinearColor(0.28f, 0.84f, 1.0f, 0.94f)
                    : FLinearColor(1.0f, 0.34f, 0.26f, 0.94f);
                const FLinearColor RingDimCol(ActiveCol.R, ActiveCol.G, ActiveCol.B, 0.42f);

                if (bSettingPin)
                {
                    DrawGroundRing3D(PC->CursorWorld, 360.f, ActiveCol, 2.2f, 24);
                    DrawGroundRing3D(PC->CursorWorld, 180.f, RingDimCol, 1.3f, 16);
                    const FString PinTag = GM->bTestRangeSettingBluePin
                        ? TEXT("[LMB PLACE BLUE SPAWN PIN | ESC/RMB CANCEL]")
                        : TEXT("[LMB PLACE RED SPAWN PIN | ESC/RMB CANCEL]");
                    const float TagW = static_cast<float>(PinTag.Len()) * 6.9f + 16.f;
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, MX + 18.f, MY - 12.f, TagW, 20.f, FLinearColor(0.03f, 0.04f, 0.06f, 0.88f));
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PinTag, MX + 24.f, MY - 9.f, ActiveCol, 0.70f);
                }
                else
                {
                    const int32 Side = FMath::Clamp(GM->TestRangeSpawnTeam, 0, 1);
                    const int32 Qty = FMath::Clamp(GM->TestRangeSpawnCount, 1, 10);
                    const FWW3FactionDef* Fac = GM->GetTeamFaction(Side);
                    FName RealKey = GM->TestRangePendingSpawnKey;
                    if (Fac && RealKey == TEXT("leader"))
                    {
                        RealKey = Fac->HeroUnitKey.IsNone() ? FName(TEXT("hero")) : Fac->HeroUnitKey;
                    }
                    const FWW3EntityDef* UDef = Fac
                        ? (GM->bTestRangePendingIsBuilding ? Fac->Buildings.Find(RealKey) : Fac->Units.Find(RealKey))
                        : nullptr;
                    const FString DispName = (UDef && !UDef->Name.IsEmpty()) ? UDef->Name : GM->TestRangePendingSpawnKey.ToString();
                    const bool bIsInfantry = (!GM->bTestRangePendingIsBuilding && UDef && UDef->Category == EWW3Category::Infantry);
                    const float Spacing = GM->bTestRangePendingIsBuilding ? 920.f : (bIsInfantry ? 240.f : 540.f);
                    const int32 Cols = FMath::CeilToInt(FMath::Sqrt(static_cast<float>(Qty)));
                    const float OuterR = FMath::Max(280.f, static_cast<float>(Cols) * Spacing * 0.58f + 160.f);

                    DrawGroundRing3D(PC->CursorWorld, OuterR, ActiveCol, 2.0f, 24);
                    DrawGroundRing3D(PC->CursorWorld, OuterR * 0.5f, RingDimCol, 1.15f, 16);

                    // Exact 1x / 5x / 10x formation grid footprint preview dots
                    for (int32 pi = 0; pi < Qty; ++pi)
                    {
                        const int32 Row = pi / Cols;
                        const int32 Col = pi % Cols;
                        const FVector Off(
                            (static_cast<float>(Col) - static_cast<float>(Cols - 1) * 0.5f) * Spacing,
                            (static_cast<float>(Row) - static_cast<float>(Cols - 1) * 0.5f) * Spacing,
                            18.f);
                        FVector2D DotS;
                        if (PC->ProjectWorldLocationToScreen(PC->CursorWorld + Off, DotS, true))
                        {
                            const float DR = (Qty == 1) ? 6.5f : 5.0f;
                            DrawLine(DotS.X, DotS.Y - DR, DotS.X + DR, DotS.Y, ActiveCol, 1.6f);
                            DrawLine(DotS.X + DR, DotS.Y, DotS.X, DotS.Y + DR, ActiveCol, 1.6f);
                            DrawLine(DotS.X, DotS.Y + DR, DotS.X - DR, DotS.Y, ActiveCol, 1.6f);
                            DrawLine(DotS.X - DR, DotS.Y, DotS.X, DotS.Y - DR, ActiveCol, 1.6f);
                            FWW3TacticalHUDHelper::DrawRectFill(Canvas, DotS.X - 2.f, DotS.Y - 2.f, 4.f, 4.f, ActiveCol);
                        }
                    }

                    const FString SpawnTag = FString::Printf(TEXT("[LMB SPAWN %dx %s (%s) | RMB ORDER | ESC SELECT]"),
                        Qty, *DispName, Side == 0 ? TEXT("BLUE") : TEXT("RED"));
                    const float TagW = static_cast<float>(SpawnTag.Len()) * 6.8f + 16.f;
                    const float TagX = FMath::Min(MX + 18.f, Canvas->ClipX - TagW - 12.f);
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, TagX, MY - 12.f, TagW, 20.f, FLinearColor(0.03f, 0.04f, 0.06f, 0.88f));
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SpawnTag, TagX + 6.f, MY - 9.f, ActiveCol, 0.70f);
                }
            }
        }
    }
}

void AWW3HUD::DrawTacticalScoreboard()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!W || !GM || !PC || !Canvas) return;

    const int32 PlyTeam = PC->PlayerTeam;
    const int32 EneTeam = 1 - PlyTeam;
    const FWW3TeamState* PT = GM->GetTeamConst(PlyTeam);
    const FWW3TeamState* ET = GM->GetTeamConst(EneTeam);
    const FWW3FactionDef* PF = GM->GetTeamFaction(PlyTeam);
    const FWW3FactionDef* EF = GM->GetTeamFaction(EneTeam);
    const UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    const UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    const UWW3TechAndPerkSubsystem* TechSys = W->GetSubsystem<UWW3TechAndPerkSubsystem>();

    int32 PlyMassCount = 0;
    int32 EneMassCount = 0;
    for (const UWW3MassBattleSubsystem::FUnitSummary& U : CachedMassSnap)
    {
        if (U.TeamId == PlyTeam) ++PlyMassCount;
        else if (U.TeamId == EneTeam) ++EneMassCount;
    }

    const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
    const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
    const int32 TotCaps = FMath::Max(1, Terr ? Terr->GetCapturables().Num() : 7);
    const int32 TotTowns = TownSys ? TownSys->GetTowns().Num() : 0;

    FWW3TacticalScoreboardData Data;
    Data.TheaterName = GM->GetCurrentMap() ? GM->GetCurrentMap()->Name : TEXT("Skirmish Theater");
    Data.MatchClock = FString::Printf(TEXT("%02d:%02d"), Mins, Secs);
    Data.WeatherTimeText = FString::Printf(TEXT("%s  |  %s HRS"),
        *GM->CurrentWeather.Name.ToUpper(), *GM->GetTimeOfDayString());
    switch (GM->MatchMode)
    {
    case EWW3MatchMode::TestRange: Data.ModeText = TEXT("TEST RANGE"); break;
    case EWW3MatchMode::Mission:   Data.ModeText = TEXT("OPERATION"); break;
    case EWW3MatchMode::Tutorial:  Data.ModeText = TEXT("TRAINING"); break;
    default:                       Data.ModeText = TEXT("SKIRMISH"); break;
    }

    auto PopulateCommander = [&](FWW3ScoreboardCommanderData& Out, int32 TeamId, const FWW3TeamState* TS, const FWW3FactionDef* FD, int32 MassUnits, bool bIsPlayer)
    {
        Out.SideTag = bIsPlayer ? TEXT("ALLIED COMMAND (YOU)") : TEXT("HOSTILE COMMAND (AI)");
        Out.FactionCode = FD ? FD->Key.ToString().ToUpper() : (bIsPlayer ? TEXT("PLY") : TEXT("AI"));
        Out.FactionName = FD ? FD->Name : (bIsPlayer ? TEXT("Allied Forces") : TEXT("Hostile Forces"));
        Out.CommanderName = FD ? (!FD->Commander.Name.IsEmpty() ? FD->Commander.Name : FD->HeroName) : TEXT("Field Commander");
        Out.CommanderTitle = FD ? (!FD->Commander.Title.IsEmpty() ? FD->Commander.Title : FD->HeroTitle) : FString();
        Out.AccentColor = FD ? FD->Color : (bIsPlayer ? FLinearColor(0.24f, 0.92f, 0.48f, 1.f) : FLinearColor(0.96f, 0.30f, 0.24f, 1.f));
        Out.PortraitTex = FD ? GetRootedPortraitTexture(GM, FD->Key, FD->PortraitTextureKey) : nullptr;
        Out.FlagTex = FD ? GetRootedFlagTexture(GM, FD->Key) : nullptr;
        Out.VictoryPoints = Terr ? Terr->CountCapturablesOwned(TeamId) : 0;
        Out.TotalVictoryPoints = TotCaps;
        Out.TownsControlled = TownSys ? TownSys->GetTeamTownCount(TeamId) : (TS ? TS->TownsOwned : 0);
        Out.TotalTowns = TotTowns;
        Out.TechTier = TechSys
            ? TechSys->GetTeamTechTier(TeamId)
            : (TS ? (TS->bTechTotalWar ? 3 : ((TS->bTechHeavyGround || TS->bTechAirFire) ? 2 : FMath::Clamp(TS->TechTier, 1, 3))) : 1);
        Out.ActiveForces = GM->CountUnits(TeamId) + MassUnits;
        Out.UnitsEliminated = TS ? TS->Kills : 0;
        Out.UnitsLost = TS ? TS->Losses : 0;
        Out.IncomePerSec = TS ? TS->LastIncomePerSec : 0.f;
    };

    PopulateCommander(Data.Player, PlyTeam, PT, PF, PlyMassCount, true);
    PopulateCommander(Data.Enemy, EneTeam, ET, EF, EneMassCount, false);

    FWW3TacticalHUDHelper::DrawTacticalScoreboard(Canvas, Data, ActiveLayout.HudScale);
}

void AWW3HUD::DrawVictoryOverlay()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || GM->WinnerTeam < 0) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const bool bWin = (GM->WinnerTeam == PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    const FWW3TeamState* ET = GM->GetTeamConst(1 - PC->PlayerTeam);
    const FWW3FactionDef* PF = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3FactionDef* EF = GM->GetTeamFaction(1 - PC->PlayerTeam);
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    const FLinearColor Acc = bWin ? FLinearColor(0.24f, 0.94f, 0.44f, 1.f) : FLinearColor(0.96f, 0.24f, 0.20f, 1.f);
    const FLinearColor Brass(0.88f, 0.72f, 0.28f, 1.f);

    const float S = FMath::Clamp(ActiveLayout.HudScale, 0.75f, 1.45f);
    const float BW = FMath::Clamp(660.f * S, 520.f, Canvas->ClipX - 36.f);
    const float BH = FMath::Clamp(440.f * S, 350.f, Canvas->ClipY - 36.f);
    const float BX = (Canvas->ClipX - BW) * 0.5f;
    const float BY = (Canvas->ClipY - BH) * 0.48f;

    // Dark backdrop vignette + modal panel
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, 0.f, 0.f, Canvas->ClipX, Canvas->ClipY, FLinearColor(0.01f, 0.015f, 0.022f, 0.56f));
    RegisterPanelBlocker(BX, BY, BW, BH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, BX, BY, BW, BH, FLinearColor(0.03f, 0.045f, 0.062f, 0.97f), FLinearColor(0.42f, 0.46f, 0.50f, 0.92f), Acc, true);

    const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
    const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
    const FString MapTitle = GM->GetCurrentMap() ? GM->GetCurrentMap()->Name : TEXT("Skirmish");

    const FString VictoryTitle = bWin ? TEXT("TACTICAL VICTORY") : TEXT("COMMAND DEFEATED");
    const FString VictorySub = FString::Printf(TEXT("%s  VS  %s   |   %s   |   %02d:%02d"),
        PF ? *PF->Name.ToUpper() : TEXT("ALLIED"), EF ? *EF->Name.ToUpper() : TEXT("HOSTILE"), *MapTitle.ToUpper(), Mins, Secs);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, VictoryTitle, BW - 32.f * S, 1.32f * S, true),
        BX + BW * 0.5f, BY + 16.f * S, Acc, 1.32f * S, true, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, VictorySub, BW - 32.f * S, 0.74f * S),
        BX + BW * 0.5f, BY + 48.f * S, FLinearColor(0.86f, 0.88f, 0.86f, 0.95f), 0.74f * S, false, true);

    // 4 Interactive EndScreen Tabs: SCORE | TIMELINE | AWARDS | MAP
    static const TCHAR* TabNames[4] = { TEXT("SCORE"), TEXT("TIMELINE"), TEXT("AWARDS"), TEXT("MAP") };
    const float TabPadX = 20.f * S;
    const float TabGap = 6.f * S;
    const float TabY = BY + 74.f * S;
    const float TabH = 28.f * S;
    const float TabW = (BW - TabPadX * 2.f - TabGap * 3.f) / 4.f;
    for (int32 ti = 0; ti < 4; ++ti)
    {
        const float TX = BX + TabPadX + ti * (TabW + TabGap);
        const bool bSelTab = (VictoryTabIdx == ti);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TabNames[ti], TEXT(""), TX, TabY, TabW, TabH, MousePos, bSelTab, true, bSelTab ? Brass : FLinearColor(0.45f, 0.56f, 0.64f));
        RegisterClickRect(TX, TabY, TabW, TabH, TEXT("VictoryTab"), ti);
    }

    // Content Card Area
    const float ContX = BX + TabPadX;
    const float ContY = TabY + TabH + 10.f * S;
    const float ContW = BW - TabPadX * 2.f;
    const float FootH = FMath::Max(40.f, 44.f * S);
    const float FootY = BY + BH - FootH - 14.f * S;
    const float ContH = FMath::Max(120.f, FootY - ContY - 10.f * S);

    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, ContX, ContY, ContW, ContH,
        FLinearColor(0.022f, 0.032f, 0.045f, 0.94f), FLinearColor(0.28f, 0.34f, 0.38f, 0.82f), Brass, false);

    const int32 PlyKills = T ? T->Kills : 0;
    const int32 PlyLosses = T ? T->Losses : 0;
    const int32 EneKills = ET ? ET->Kills : 0;
    const int32 EneLosses = ET ? ET->Losses : 0;
    const int32 PlyTowns = TownSys ? TownSys->GetTeamTownCount(PC->PlayerTeam) : 0;
    const int32 EneTowns = TownSys ? TownSys->GetTeamTownCount(1 - PC->PlayerTeam) : 0;
    const int32 TotTowns = TownSys ? TownSys->GetTowns().Num() : 0;
    const int32 PlyTech = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : (T ? T->TechTier : 1);
    const int32 EneTech = TechSys ? TechSys->GetTeamTechTier(1 - PC->PlayerTeam) : (ET ? ET->TechTier : 1);
    const int32 PlyPerks = (T ? T->ResearchedUpgrades.Num() : 0) + (T ? T->BlocDoctrineLevel : 0);
    const int32 EnePerks = (ET ? ET->ResearchedUpgrades.Num() : 0) + (ET ? ET->BlocDoctrineLevel : 0);
    const int32 PlyFundsEarned = T ? FMath::RoundToInt(T->Funds + PlyKills * 350.f + T->ResearchedUpgrades.Num() * 450.f + PlyTowns * 800.f) : 0;
    const int32 EneFundsEarned = ET ? FMath::RoundToInt(ET->Funds + EneKills * 350.f + ET->ResearchedUpgrades.Num() * 450.f + EneTowns * 800.f) : 0;
    const int32 PlyScore = PlyKills * 120 + PlyTowns * 450 + PlyTech * 300 + PlyPerks * 180 + (bWin ? 1000 : 0) - PlyLosses * 35;
    const int32 EneScore = EneKills * 120 + EneTowns * 450 + EneTech * 300 + EnePerks * 180 + (!bWin ? 1000 : 0) - EneLosses * 35;

    const float RowFont = FMath::Clamp(0.74f * S, 0.58f, 1.04f);
    const float SubFont = FMath::Clamp(0.68f * S, 0.54f, 0.96f);

    if (VictoryTabIdx == 0)
    {
        // TAB 0: SCORE BREAKDOWN (Kills, Losses, Funds Earned, Towns Held, Tech Tier, Perks)
        const float ColMetric = ContX + 16.f * S;
        const float ColPly = ContX + ContW * 0.58f;
        const float ColEne = ContX + ContW * 0.82f;
        const float MetricMaxW = FMath::Max(40.f, ColPly - ColMetric - 20.f * S);
        const float PlyMaxW = FMath::Max(30.f, ColEne - ColPly - 12.f * S);
        const float EneMaxW = FMath::Max(30.f, FMath::Min(ColEne - ColPly - 12.f * S, (ContX + ContW - 10.f * S - ColEne) * 2.f));
        float RY = ContY + 12.f * S;
        const float StepY = FMath::Clamp((ContH - 28.f * S) / 8.f, 20.f, 34.f);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("METRIC"), MetricMaxW, RowFont), ColMetric, RY, Brass, RowFont);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, PF ? *PF->Key.ToString() : TEXT("YOU"), PlyMaxW, RowFont), ColPly, RY, FLinearColor(0.32f, 0.94f, 0.52f, 1.f), RowFont, false, true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, EF ? *EF->Key.ToString() : TEXT("AI"), EneMaxW, RowFont), ColEne, RY, FLinearColor(0.98f, 0.36f, 0.30f, 1.f), RowFont, false, true);
        RY += StepY * 0.9f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, ColMetric, RY - 3.f, ContX + ContW - 14.f * S, RY - 3.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);

        auto DrawScoreRow = [&](const TCHAR* Name, const FString& V0, const FString& V1, const FLinearColor& C0 = FLinearColor(0.92f, 0.94f, 0.90f, 1.f))
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Name, MetricMaxW, SubFont), ColMetric, RY, FLinearColor(0.78f, 0.84f, 0.86f, 0.95f), SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, V0, PlyMaxW, RowFont), ColPly, RY, C0, RowFont, false, true);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, V1, EneMaxW, RowFont), ColEne, RY, FLinearColor(0.92f, 0.78f, 0.76f, 0.92f), RowFont, false, true);
            RY += StepY;
        };

        DrawScoreRow(TEXT("ENEMY UNITS DESTROYED"), FString::Printf(TEXT("%d"), PlyKills), FString::Printf(TEXT("%d"), EneKills));
        DrawScoreRow(TEXT("FRIENDLY LOSSES"), FString::Printf(TEXT("%d"), PlyLosses), FString::Printf(TEXT("%d"), EneLosses));
        DrawScoreRow(TEXT("EST. FUNDS EARNED"), FString::Printf(TEXT("$%d"), PlyFundsEarned), FString::Printf(TEXT("$%d"), EneFundsEarned), FLinearColor(0.98f, 0.86f, 0.36f, 1.f));
        DrawScoreRow(TEXT("TOWNS HELD"), FString::Printf(TEXT("%d / %d"), PlyTowns, TotTowns), FString::Printf(TEXT("%d / %d"), EneTowns, TotTowns));
        DrawScoreRow(TEXT("TECH TIER REACHED"), FString::Printf(TEXT("TIER %d"), PlyTech), FString::Printf(TEXT("TIER %d"), EneTech), FLinearColor(0.42f, 0.88f, 0.98f, 1.f));
        DrawScoreRow(TEXT("PERKS & DOCTRINES"), FString::Printf(TEXT("%d"), PlyPerks), FString::Printf(TEXT("%d"), EnePerks));
        DrawScoreRow(TEXT("TOTAL COMMAND SCORE"), FString::Printf(TEXT("%d"), FMath::Max(0, PlyScore)), FString::Printf(TEXT("%d"), FMath::Max(0, EneScore)), Acc);
    }
    else if (VictoryTabIdx == 1)
    {
        // TAB 1: MATCH TIMELINE SUMMARY MILESTONES
        float RY = ContY + 12.f * S;
        const float StepY = FMath::Clamp((ContH - 24.f * S) / 7.f, 22.f, 36.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("OPERATIONAL TIMELINE & KEY MILESTONES"), ContW - 32.f * S, RowFont), ContX + 16.f * S, RY, Brass, RowFont);
        RY += StepY;

        struct FMilestone { FString TimeTag; FString Desc; FLinearColor Col; };
        TArray<FMilestone> Items;
        Items.Add({ TEXT("00:00"), FString::Printf(TEXT("Deployment on %s (%s vs %s)"), *MapTitle, PF ? *PF->Key.ToString() : TEXT("P1"), EF ? *EF->Key.ToString() : TEXT("AI")), FLinearColor(0.68f, 0.84f, 0.96f, 1.f) });
        Items.Add({ TEXT("PHASE I"), FString::Printf(TEXT("Opening Economy: $%d earned  |  %d/%d territorial towns contested"), PlyFundsEarned, PlyTowns, TotTowns), FLinearColor(0.96f, 0.84f, 0.36f, 1.f) });
        Items.Add({ TEXT("PHASE II"), FString::Printf(TEXT("Combat Intensity: %d enemy kills  |  %d friendly losses (K/L %.2f)"), PlyKills, PlyLosses, PlyLosses > 0 ? (float)PlyKills / (float)PlyLosses : (float)PlyKills), FLinearColor(0.98f, 0.56f, 0.28f, 1.f) });
        Items.Add({ TEXT("DOCTRINE"), FString::Printf(TEXT("Reached Tech Tier %d  |  %d doctrine upgrades & perks unlocked"), PlyTech, PlyPerks), FLinearColor(0.42f, 0.90f, 0.98f, 1.f) });
        if (GM->TacticalAlerts.Num() > 0)
        {
            const FWW3TacticalAlert& Latest = GM->TacticalAlerts[0];
            Items.Add({ TEXT("ALERT"), FString::Printf(TEXT("%s — %s"), *Latest.Title, *Latest.Detail.Left(46)), Latest.Accent });
        }
        Items.Add({ FString::Printf(TEXT("%02d:%02d"), Mins, Secs), bWin ? TEXT("Decisive Victory — Hostile Command HQ neutralized") : TEXT("Command Defeat — All friendly command structures lost"), Acc });

        const float TimeTagMaxW = 74.f * S;
        const float DescMaxW = FMath::Max(60.f, (ContX + ContW - 14.f * S) - (ContX + 104.f * S));
        for (const FMilestone& M : Items)
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, ContX + 16.f * S, RY + 3.f, 4.f, StepY * 0.62f, M.Col);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, M.TimeTag, TimeTagMaxW, SubFont), ContX + 26.f * S, RY, M.Col, SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, M.Desc, DescMaxW, SubFont), ContX + 104.f * S, RY, FLinearColor(0.90f, 0.92f, 0.90f, 0.96f), SubFont);
            RY += StepY;
        }
    }
    else if (VictoryTabIdx == 2)
    {
        // TAB 2: TACTICAL AWARDS & MEDALS EARNED
        float RY = ContY + 12.f * S;
        const float StepY = FMath::Clamp((ContH - 24.f * S) / 7.f, 22.f, 36.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("TACTICAL COMMENDATIONS & CAMPAIGN MEDALS"), ContW - 32.f * S, RowFont), ContX + 16.f * S, RY, Brass, RowFont);
        RY += StepY;

        TArray<TPair<FString, FString>> Earned;
        if (bWin) Earned.Emplace(TEXT("THEATER VICTOR"), TEXT("Secured total operational victory over hostile forces."));
        if (PlyKills >= 5) Earned.Emplace(TEXT("ARMORED VANGUARD"), FString::Printf(TEXT("Eliminated %d hostile combat units & vehicles."), PlyKills));
        if (PlyTowns >= 2) Earned.Emplace(TEXT("LOGISTICS MASTER"), FString::Printf(TEXT("Controlled %d territorial supply towns at match end."), PlyTowns));
        if (PlyTech >= 2) Earned.Emplace(TEXT("ADVANCED DOCTRINE"), FString::Printf(TEXT("Unlocked Tech Tier %d battlefield modernization."), PlyTech));
        if (bWin && PlyLosses == 0) Earned.Emplace(TEXT("FLAWLESS COMMAND"), TEXT("Completed operation with zero friendly casualties."));

        for (const FName& MedalId : GM->PlayerProfile.UnlockedMedals)
        {
            if (Earned.Num() >= 6) break;
            for (const FWW3MedalDef& MD : GM->AllMedals)
            {
                if (MD.Id == MedalId)
                {
                    Earned.Emplace(MD.Name.ToUpper(), MD.Description.Left(54));
                    break;
                }
            }
        }
        if (Earned.Num() == 0)
        {
            Earned.Emplace(TEXT("FIELD PARTICIPANT"), TEXT("Completed combat engagement — keep fighting to unlock medals!"));
        }

        const int32 ShowAwards = FMath::Min(Earned.Num(), 6);
        const float AwardTitleMaxW = 170.f * S;
        const float AwardDescMaxW = FMath::Max(60.f, (ContX + ContW - 14.f * S) - (ContX + 196.f * S));
        for (int32 ai = 0; ai < ShowAwards; ++ai)
        {
            const FString AwardTitle = FString::Printf(TEXT("* %s"), *Earned[ai].Key);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, AwardTitle, AwardTitleMaxW, SubFont), ContX + 18.f * S, RY, FLinearColor(0.98f, 0.86f, 0.34f, 1.f), SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Earned[ai].Value, AwardDescMaxW, SubFont), ContX + 196.f * S, RY, FLinearColor(0.84f, 0.88f, 0.86f, 0.95f), SubFont);
            RY += StepY;
        }
    }
    else
    {
        // TAB 3: FINAL TERRITORIAL MAP OVERVIEW
        const float MapPad = 12.f * S;
        const float MapDim = FMath::Min(ContH - MapPad * 2.f, ContW * 0.48f);
        const float MapX = ContX + MapPad;
        const float MapY = ContY + (ContH - MapDim) * 0.5f;

        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, MapX - 2.f, MapY - 2.f, MapDim + 4.f, MapDim + 4.f,
            FLinearColor(0.06f, 0.08f, 0.09f, 0.98f), Brass, Brass, false);

        const FWW3MapDef* CurMap = GM->GetCurrentMap();
        const FWW3TheaterTerrainProfile TheaterProf = CurMap
            ? FWW3TheaterTerrainProfile::ResolveForMap(CurMap->Id, CurMap->Theme, CurMap->bHasWater)
            : FWW3TheaterTerrainProfile::ResolveForMap(NAME_None, NAME_None, true);
        FString VictoryMinimapPath = TheaterProf.MinimapTexturePath;
        if (GM->bIsAuthoredMap && !GM->ActiveAuthoredMapId.IsNone())
        {
            const FString AuthPath = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *GM->ActiveAuthoredMapId.ToString().ToLower());
            if (FPackageName::DoesPackageExist(AuthPath))
            {
                VictoryMinimapPath = AuthPath;
            }
        }
        else if (CurMap && !CurMap->Id.IsNone())
        {
            const FString PerMapPath = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *CurMap->Id.ToString().ToLower());
            if (FPackageName::DoesPackageExist(PerMapPath))
            {
                VictoryMinimapPath = PerMapPath;
            }
        }
        if (UTexture2D* MapTex = GetRootedMinimapTexture(GM, VictoryMinimapPath); IsTextureReadyForCanvas(MapTex))
        {
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, MapTex, MapX, MapY, MapDim, MapDim, Brass, 0.92f);
        }

        const float WorldExt = FMath::Max(1000.f, Minimap.WorldExtentUU);
        auto ProjectOverview = [&](const FVector& WorldLoc) -> FVector2D
        {
            const float U = FMath::Clamp((WorldLoc.Y / WorldExt) + 0.5f, 0.02f, 0.98f);
            const float V = FMath::Clamp(0.5f - (WorldLoc.X / WorldExt), 0.02f, 0.98f);
            return FVector2D(MapX + U * MapDim, MapY + V * MapDim);
        };

        // Plot final living forces
        for (AWW3Entity* E : GM->Entities)
        {
            if (!IsValid(E) || !E->IsAlive()) continue;
            const FVector2D P = ProjectOverview(E->GetActorLocation());
            const FLinearColor C = (E->Team == PC->PlayerTeam) ? FLinearColor(0.24f, 0.94f, 0.46f, 1.f) : FLinearColor(0.96f, 0.28f, 0.22f, 1.f);
            const float Sz = E->IsBuilding() ? 5.f : 3.f;
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, P.X - Sz * 0.5f, P.Y - Sz * 0.5f, Sz, Sz, C);
        }
        // Plot territorial towns as diamonds
        if (TownSys)
        {
            for (const FWW3TownRecord& Town : TownSys->GetTowns())
            {
                const FVector2D P = ProjectOverview(Town.Location);
                const FLinearColor TC = Town.bRazed ? FLinearColor(0.55f, 0.55f, 0.58f, 1.f)
                    : (Town.OwnerTeam == PC->PlayerTeam ? FLinearColor(0.28f, 0.98f, 0.50f, 1.f)
                        : (Town.OwnerTeam >= 0 ? FLinearColor(0.98f, 0.30f, 0.24f, 1.f) : FLinearColor(0.98f, 0.86f, 0.32f, 1.f)));
                const float R = 5.5f;
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y - R, P.X + R, P.Y, TC, 1.8f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + R, P.Y, P.X, P.Y + R, TC, 1.8f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y + R, P.X - R, P.Y, TC, 1.8f);
                FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - R, P.Y, P.X, P.Y - R, TC, 1.8f);
            }
        }

        // Right-side territorial legend & sector summary
        const float InfoX = MapX + MapDim + 18.f * S;
        float IY = MapY + 6.f * S;
        const int32 PlyCaps = Terr ? Terr->CountCapturablesOwned(PC->PlayerTeam) : 0;
        const int32 EneCaps = Terr ? Terr->CountCapturablesOwned(1 - PC->PlayerTeam) : 0;
        const int32 TotCaps = FMath::Max(1, Terr ? Terr->GetCapturables().Num() : 7);

        const float InfoMaxW = FMath::Max(60.f, (ContX + ContW - 14.f * S) - InfoX);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("FINAL THEATER CONTROL"), InfoMaxW, RowFont), InfoX, IY, Brass, RowFont); IY += 26.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, FString::Printf(TEXT("THEATER: %s"), *MapTitle.ToUpper()), InfoMaxW, SubFont), InfoX, IY, FLinearColor(0.92f, 0.94f, 0.90f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, FString::Printf(TEXT("SECTORS: %d ALLIED | %d HOSTILE (%d TOT)"), PlyCaps, EneCaps, TotCaps), InfoMaxW, SubFont), InfoX, IY, FLinearColor(0.42f, 0.92f, 0.62f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, FString::Printf(TEXT("TOWNS: %d ALLIED | %d HOSTILE (%d TOT)"), PlyTowns, EneTowns, TotTowns), InfoMaxW, SubFont), InfoX, IY, FLinearColor(0.98f, 0.86f, 0.36f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, FString::Printf(TEXT("SURVIVING FORCES: %d ALLIED | %d HOSTILE"), GM->CountUnits(PC->PlayerTeam), GM->CountUnits(1 - PC->PlayerTeam)), InfoMaxW, SubFont), InfoX, IY, FLinearColor(0.76f, 0.86f, 0.92f, 1.f), SubFont);
    }

    // Footer action buttons
    const float BtnW = FMath::Clamp(214.f * S, 160.f, (ContW - 20.f) * 0.48f);
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("REMATCH"), TEXT("Redeploy instantly"), ContX, FootY, BtnW, FootH, MousePos, true, true, FLinearColor(0.24f, 0.92f, 0.44f));
    RegisterClickRect(ContX, FootY, BtnW, FootH, TEXT("StartBattle"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MAIN MENU"), TEXT("Return to L_MainMenu"), ContX + ContW - BtnW, FootY, BtnW, FootH, MousePos, false, true, Brass);
    RegisterClickRect(ContX + ContW - BtnW, FootY, BtnW, FootH, TEXT("ReturnToMainMenu"));
}

void AWW3HUD::DrawMainMenuOverlay()
{
    // Retired in Wave 6: UWW3CommonMenuWidget is the sole menu UI.
}
