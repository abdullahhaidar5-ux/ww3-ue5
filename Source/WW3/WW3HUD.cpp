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
#include "WW3TacticalHUDHelper.h"
#include "WW3TheaterConfig.h"
#include "WW3CommonMenuWidget.h"
#include "Blueprint/UserWidget.h"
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

namespace
{
    TAutoConsoleVariable<int32> CVarWW3DevUI(
        TEXT("ww3.DevUI"),
        0,
        TEXT("Show developer UI panels (Test Lab, director strip, stance/revetment button rows, top-right dev buttons). 0=Hidden (default), 1=Shown."),
        ECVF_Default);
}

bool AWW3HUD::IsDevUIEnabled()
{
    static bool bCmdLineChecked = false;
    if (!bCmdLineChecked)
    {
        bCmdLineChecked = true;
        if (FParse::Param(FCommandLine::Get(), TEXT("WW3Dev")))
        {
            CVarWW3DevUI->Set(1, ECVF_SetByConsole);
        }
    }
    return CVarWW3DevUI.GetValueOnGameThread() != 0;
}

AWW3HUD::AWW3HUD()
{
    ClickRects.Reserve(128);
    PanelBlockerRects.Reserve(32);
    CachedMinimapBlips.Reserve(1024);
    CachedMassSnap.Reserve(1024);
    CachedMinimapPings.Reserve(16);
    CachedEncyItems.Reserve(64);
    CachedGroupMembers.Reserve(64);
    CachedAirborneMissiles.Reserve(32);
    KillfeedEntries.Reserve(8);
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
    const FString UpperKey = FactionKey.ToString().ToUpper();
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
    const FString PkgPath = FString::Printf(TEXT("/Game/UI/Flags/T_Flag_%s"), *UpperKey);
    if (FPackageName::DoesPackageExist(PkgPath))
    {
        if (UTexture2D* Resolved = GM->ResolveTexture(PkgPath); IsValid(Resolved))
        {
            CachedFlags.Add(NormKey, Resolved);
            return IsTextureReadyForCanvas(Resolved) ? Resolved : nullptr;
        }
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
    ActiveLayout = FWW3HUDLayoutMetrics::Compute(Canvas->ClipX, Canvas->ClipY);
    FloatingBarTopY = ActiveLayout.FloatingTacticalRect.Y;
    ControlGroupBarTopY = ActiveLayout.UnitInspectorRect.Y;
    TopCenterBannerY = ActiveLayout.TopWarbarRect.Y + ActiveLayout.TopWarbarRect.W + FMath::RoundToFloat(6.f * ActiveLayout.HudScale);
    {
        // Fit FWW3MinimapRenderer bezel (-5px X, -22px top, +5px bottom) strictly inside ActiveLayout.MinimapRect
        const float BezelPadX = 5.f;
        const float BezelTopH = 22.f;
        const float BezelBotH = 5.f;
        const float InnerW = FMath::Max(110.f, ActiveLayout.MinimapRect.Z - BezelPadX * 2.f);
        const float InnerH = FMath::Max(110.f, ActiveLayout.MinimapRect.W - BezelTopH - BezelBotH);
        const float InnerDim = FMath::Min(InnerW, InnerH);
        Minimap.RectSize = FVector2D(InnerDim, InnerDim);
        Minimap.RectPos = FVector2D(
            ActiveLayout.MinimapRect.X + (ActiveLayout.MinimapRect.Z - InnerDim) * 0.5f,
            ActiveLayout.MinimapRect.Y + ActiveLayout.MinimapRect.W - InnerDim - BezelBotH);
    }

    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());

    const bool bWantMenu = (GM && GM->bInMainMenu);
    SyncCommonMenuVisibility(bWantMenu);
    if (bWantMenu)
    {
        // UWW3CommonMenuWidget is the sole menu UI over the live 3D battlefield diorama
        return;
    }

    if (PC && PC->bPhotoMode)
    {
        DrawVisionAndCameraOverlays();
        return;
    }

    ScanAirborneMissilesAndUpdateKillfeed();
    if (PC && PC->bShowSupplyOverlay) DrawSupplyLineOverlay();
    DrawCapturableBadges();
    DrawTownBadges();
    DrawUnitBars();
    DrawFloatingCombatTexts();
    DrawTeamPingsAndStrokes();
    DrawMarqueeAndMarkers();
    const bool bDevUI = IsDevUIEnabled();
    DrawTopBar();
    DrawIncomingMissileBanner();
    if (bDevUI && GM && GM->MatchMode == EWW3MatchMode::TestRange) DrawTestRangeConsole();
    DrawVisionAndCameraOverlays();
    DrawTacticalKillfeed();
    DrawTacticalMinimap();
    DrawControlGroupBar();
    DrawTacticalAlertFeed();
    if (bDevUI) DrawFloatingTacticalBar();
    DrawBottomConsole();
    DrawPerimeterThreatChevrons();
    if (GM && GM->MatchMode == EWW3MatchMode::Tutorial) DrawTutorialOverlay();
    DrawStatusToast();
    if (PC && PC->bShowDoctrinePanel) DrawDoctrinePanel();
    if (PC && PC->bShowAutoBuildPanel) DrawAutoBuildPanel();
    if (PC && PC->bShowEncyclopediaPanel) DrawEncyclopediaPanel();
    if (PC && PC->bShowMedalsProfilePanel) DrawMedalsProfilePanel();
    if (GM && GM->bMapEditorActive) DrawMapEditorOverlay();
    DrawHoverTooltip();

    const bool bShowTabScoreboard = PC && GM && !GM->bInMainMenu && !bCommonMenuVisible && GM->WinnerTeam < 0 &&
        (bForceShowScoreboard || (PC->IsInputKeyDown(EKeys::Tab) && !PC->IsInputKeyDown(EKeys::LeftShift) && !PC->IsInputKeyDown(EKeys::RightShift)));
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
                AWW3GameMode* G = WeakGM.Get();
                UWW3GameInstance* Inst = WeakGI.Get();
                if (!G || !Inst) return;
                FWW3SaveSlotSummary S;
                S.SlotName = SlotName.IsEmpty() ? TEXT("QuickSave") : SlotName;
                S.PlayerFaction = G->PlayerFaction;
                S.EnemyFaction = G->EnemyFaction;
                S.MapIndex = G->SelectedMapIndex;
                S.ModeIndex = static_cast<int32>(G->MatchMode);
                S.Difficulty = G->AIDifficulty;
                S.MissionIndex = G->ActiveMissionIndex;
                if (const FWW3TeamState* T0 = G->GetTeamConst(0))
                {
                    S.PlayerFunds = FMath::RoundToInt(T0->Funds);
                    S.PlayerTechTier = T0->TechTier;
                }
                S.MatchSeconds = FMath::RoundToInt(G->MatchTime);
                S.TimestampIso = FDateTime::UtcNow().ToIso8601();
                S.bValid = true;
                Inst->SaveMatchToSlot(S);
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
            CommonMenuWidget->OnLaunchMatch.BindLambda([WeakGM, WeakPC, WeakW](const FWW3MenuLaunchRequest& Req)
            {
                AWW3GameMode* G = WeakGM.Get();
                AWW3PlayerController* P = WeakPC.Get();
                UWorld* World = WeakW.Get();
                if (!G || !P) return;
                G->bInMainMenu = false;
                P->bMatchPaused = false;
                P->SetPause(false);
                G->AIDifficulty = FMath::Clamp(Req.Difficulty, 0, 3);
                G->SelectedConditionIndex = Req.ConditionIndex;
                G->SelectedSeasonIndex = Req.SeasonIndex;
                G->SelectedPlayerCountMode = Req.PlayerCountMode;
                G->bFogOfWarEnabled = Req.bFogOfWar;
                G->MassUnitsPerSide = Req.MassUnitsPerSide;
                G->ActiveMissionIndex = FMath::Clamp(Req.MissionIndex, 0, AWW3GameMode::NumScriptedMissions - 1);
                EWW3MatchMode Mode = EWW3MatchMode::Battle;
                if (Req.ModeIndex == 1) Mode = EWW3MatchMode::TestRange;
                else if (Req.ModeIndex == 2) Mode = EWW3MatchMode::Mission;
                else if (Req.ModeIndex == 3) Mode = EWW3MatchMode::Tutorial;
                G->RestartMatch(Mode, Req.PlayerFaction, Req.EnemyFaction, Req.MapIndex);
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
            else if (R.Action == TEXT("Leader"))      PC->ActivateLeaderAbility();
            else if (R.Action == TEXT("GenPower"))    PC->BeginGeneralPowerTargeting();
            else if (R.Action == TEXT("Superweapon")) PC->BeginSuperweaponTargeting();
            else if (R.Action == TEXT("Supply"))      PC->ToggleSupplyOverlay();
            else if (R.Action == TEXT("JumpHQ"))      PC->JumpCameraToHQ();
            else if (R.Action == TEXT("IdleDozer"))   PC->JumpCameraToIdleDozer();
            else if (R.Action == TEXT("NorthCam"))    PC->ResetCameraNorth();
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
                    PC->ShowNotice(GI->MouseScheme == 1 ? TEXT("Mouse Scheme: CLASSIC LEFT-CLICK ORDERS") : TEXT("Mouse Scheme: STANDARD RIGHT-CLICK ORDERS"), 2.4f);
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
            else if (R.Action == TEXT("RoofTurret"))  PC->BuyRoofTurretForSelected(static_cast<EWW3RoofTurret>(R.Param));
            else if (R.Action == TEXT("TechTier"))    { FString M; GM->TryUnlockTechTier(PC->PlayerTeam, R.Param, &M); if (!M.IsEmpty()) PC->ShowNotice(M, 3.f); }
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
            else if (R.Action == TEXT("TRHeal"))      { GM->TestRangeHealAndElite(PC->PlayerTeam); PC->ShowNotice(TEXT("GOD MODE: Healed & Promoted all units to Heroic ★3!"), 2.5f); }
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
            else if (R.Action == TEXT("TRTab"))       { GM->TestRangeTab = FMath::Clamp(R.Param, 0, 3); }
            else if (R.Action == TEXT("TRCmdSide"))   { PC->SetCommandSide(R.Param); }
            else if (R.Action == TEXT("TRDualToggle")){ GM->bTestRangeControlBoth = !GM->bTestRangeControlBoth; PC->ShowNotice(GM->bTestRangeControlBoth ? TEXT("AUTO-SWITCH SIDE: ON (Click any Blue or Red unit to command it!)") : TEXT("AUTO-SWITCH SIDE: OFF (Use F1 to switch sides)"), 2.5f); }
            else if (R.Action == TEXT("TRStage"))     { PC->ToggleStageFreeze(); }
            else if (R.Action == TEXT("TRAutoOrbit")) { GM->bTestRangeAutoOrbit = !GM->bTestRangeAutoOrbit; PC->ShowNotice(GM->bTestRangeAutoOrbit ? TEXT("CINEMATIC AUTO-ORBIT: ON") : TEXT("CINEMATIC AUTO-ORBIT: OFF"), 2.f); }
            else if (R.Action == TEXT("TRPreset"))    { GM->TestRangeSpawnPreset(R.Param, PC->GetCameraFocusWorld()); }
            else if (R.Action == TEXT("TRForceClash")){ GM->TestRangeForceClash(PC->GetCameraFocusWorld()); }
            else if (R.Action == TEXT("TRBarrageShow")){ GM->TestRangeTriggerBarrageShow(PC->GetCameraFocusWorld()); PC->ShowNotice(TEXT("CINEMATIC BARRAGE SHOW LAUNCHED!"), 2.5f); }
            else if (R.Action == TEXT("TRClearAll"))  { const int32 N = GM->TestRangeClearTeamUnits(0) + GM->TestRangeClearTeamUnits(1); PC->ClearSelection(); PC->ShowNotice(FString::Printf(TEXT("Cleared all %d mobile units from battlefield"), N), 2.f); }
            else if (R.Action == TEXT("TRSide"))      { GM->TestRangeSpawnTeam = FMath::Clamp(R.Param, 0, 1); }
            else if (R.Action == TEXT("TRCount"))     { GM->TestRangeSpawnCount = FMath::Clamp(R.Param, 1, 10); }
            else if (R.Action == TEXT("TRClickMode")) { GM->bTestRangeClickToSpawn = !GM->bTestRangeClickToSpawn; PC->ShowNotice(GM->bTestRangeClickToSpawn ? TEXT("CLICK MAP TO SPAWN: Left-click battlefield (RMB cancels)") : TEXT("Spawn Mode: At Camera Center"), 2.2f); }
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
                        const int32 N = GM->TestRangeSpawnKey(GM->TestRangeSpawnTeam, Keys[R.Param], bIsBld, GM->TestRangeSpawnCount, PC->GetCameraFocusWorld());
                        PC->ShowNotice(FString::Printf(TEXT("Spawned %dx %s (%s)"), N, *Keys[R.Param].ToString(), GM->TestRangeSpawnTeam == 0 ? TEXT("BLUE") : TEXT("RED")), 1.8f);
                    }
                }
            }
            else if (R.Action == TEXT("TRSendWave"))  { GM->TestRangeSendAttackWave(PC->GetCameraFocusWorld()); }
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
            else if (R.Action == TEXT("EdBrush"))     { GM->EditorBrush = static_cast<EWW3EditorBrush>(R.Param); }
            else if (R.Action == TEXT("EdSym"))       { GM->EditorSymmetry = (GM->EditorSymmetry + 1) % 3; }
            else if (R.Action == TEXT("EdBiome"))     { GM->EditorBiome = (GM->EditorBiome + 1) % 3; GM->SelectedSeasonIndex = (GM->EditorBiome == 2 ? 3 : 0); }
            else if (R.Action == TEXT("EdFairPlay"))  { FString Rep; GM->RunEditorFairPlayCheck(Rep); PC->ShowNotice(Rep, 4.f); }
            else if (R.Action == TEXT("EdSave"))      { FString M; GM->SaveCustomMap(TEXT("MyCustomBattlefield"), &M); PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("EdLoad"))      { FString M; GM->LoadCustomMap(TEXT("MyCustomBattlefield"), &M); PC->ShowNotice(M, 3.f); }
            else if (R.Action == TEXT("EdPlay"))      { GM->PlayCustomMapNow(); }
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
                GM->AIDifficulty = FMath::Clamp(R.Param, 0, 2);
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
    if (!GM->bInMainMenu && Minimap.ScreenToWorld(ScreenPos, MiniWorld))
    {
        PC->JumpCameraToWorld(MiniWorld);
        return true;
    }

    return GM->bInMainMenu;
}

bool AWW3HUD::HandleMinimapRightClick(const FVector2D& ScreenPos, FVector& OutWorld) const
{
    return Minimap.ScreenToWorld(ScreenPos, OutWorld);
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
        if (Proj.Z <= 0.f || Proj.X < 20.f || Proj.X > Canvas->ClipX - 20.f || Proj.Y < 66.f || Proj.Y > Canvas->ClipY - 140.f) continue;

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
        if (Proj.Z <= 0.f || Proj.X < 20.f || Proj.X > Canvas->ClipX - 20.f || Proj.Y < 72.f || Proj.Y > Canvas->ClipY - 155.f) continue;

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

    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (E->Team != PC->PlayerTeam && FoW && !FoW->IsLocationVisible(E->GetActorLocation())) continue;

        const FVector Anchor(E->GetActorLocation().X, E->GetActorLocation().Y, E->GetTopZ() + 26.f);
        const FVector Proj = Project(Anchor);
        if (Proj.Z <= 0.f || Proj.X < -60.f || Proj.X > Canvas->ClipX + 60.f || Proj.Y < 64.f || Proj.Y > Canvas->ClipY - 145.f) continue;

        const bool bFriendly = (E->Team == PC->PlayerTeam);
        const bool bIsHero = E->Def.bLeader || E->Def.IsForceCommanderUnit();
        const float BW = E->IsBuilding() ? 56.f : (E->Def.Category == EWW3Category::Vehicle || E->Def.Category == EWW3Category::Naval ? 46.f : 38.f);
        const float HpH = 5.5f, MorH = 2.f;
        const float X0 = Proj.X - BW * 0.5f;
        const float Y0 = Proj.Y - 11.f;

        // CoH3-style subtle tactical class shield badge on left of overhead bar
        const FLinearColor TeamCol = bFriendly
            ? (bIsHero ? FLinearColor(1.f, 0.84f, 0.22f, 0.98f) : FLinearColor(0.24f, 0.86f, 0.44f, 0.96f))
            : FLinearColor(0.95f, 0.26f, 0.20f, 0.96f);
        FString Badge = TEXT("I");
        if (bIsHero) Badge = TEXT("H");
        else if (E->IsBuilding()) Badge = TEXT("B");
        else if (E->Def.Key == TEXT("arty") || E->Def.Key == TEXT("mortar")) Badge = TEXT("R");
        else if (E->Def.Category == EWW3Category::Vehicle) Badge = TEXT("A");
        else if (E->Def.Category == EWW3Category::Aircraft) Badge = TEXT("F");
        else if (E->Def.Category == EWW3Category::Naval) Badge = TEXT("N");

        const int32 EffectiveVetRank = ResolveEffectiveVetRank(E->VetRank, E->KillCount);
        const float TotalH = HpH + MorH + (E->MaxAmmo > 0.f && !E->IsBuilding() && GM->MatchMode != EWW3MatchMode::TestRange ? 4.5f : 1.5f);

        // Razor-sharp stacked vector gold veteran chevron pips (^, ^^, ^^^) tucked immediately left of combat unit HP bar
        float LeftCursorX = X0 - 2.5f;
        if (!E->IsBuilding() && EffectiveVetRank >= 1)
        {
            const float VetPipW = FWW3TacticalHUDHelper::DrawWorldVetChevrons(
                Canvas, LeftCursorX, Y0 + TotalH * 0.5f, EffectiveVetRank, 1.0f);
            LeftCursorX -= (VetPipW + 2.0f);
        }

        // CoH3-style subtle tactical class shield badge tucked cleanly to the left of bar/veterancy pips
        const float ShieldSz = 11.f;
        const float ShieldX = LeftCursorX - ShieldSz;
        FWW3TacticalHUDHelper::DrawUnitClassShield(Canvas, ShieldX, Y0 - 1.f, ShieldSz, TeamCol, Badge, bIsHero);

        // Crisp dark 1px backing frame around segmented HP / morale / ammo bars (with subtle gold-brass accent for veterans!)
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 1.f, Y0 - 1.f, BW + 2.f, TotalH + 2.f, FLinearColor(0.02f, 0.026f, 0.036f, 0.92f));
        const FLinearColor BorderCol = E->bSelected
            ? FLinearColor(1.0f, 0.90f, 0.36f, 0.98f)
            : ((EffectiveVetRank >= 3)
                ? FLinearColor(0.98f, 0.84f, 0.30f, 0.96f)
                : ((EffectiveVetRank >= 1)
                    ? FLinearColor(0.86f, 0.70f, 0.24f, 0.88f)
                    : FLinearColor(0.22f, 0.27f, 0.32f, 0.78f)));
        const float FrameThick = (EffectiveVetRank >= 1 || E->bSelected) ? 1.25f : 1.f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 - 1.f, Y0 - 1.f, X0 + BW + 1.f, Y0 - 1.f, BorderCol, FrameThick);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 + BW + 1.f, Y0 - 1.f, X0 + BW + 1.f, Y0 + TotalH + 1.f, BorderCol, 1.f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 - 1.f, Y0 + TotalH + 1.f, X0 + BW + 1.f, Y0 + TotalH + 1.f, BorderCol, FrameThick);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 - 1.f, Y0 - 1.f, X0 - 1.f, Y0 + TotalH + 1.f, BorderCol, 1.f);
        if (EffectiveVetRank >= 1)
        {
            const FLinearColor BrassAccent = (EffectiveVetRank >= 3)
                ? FLinearColor(1.0f, 0.90f, 0.36f, 0.98f)
                : FLinearColor(0.92f, 0.76f, 0.26f, 0.90f);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 1.5f, Y0 - 1.5f, 4.f, 1.5f, BrassAccent);
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 + BW - 2.5f, Y0 - 1.5f, 4.f, 1.5f, BrassAccent);
        }

        // Clean segmented Health bar (4 for infantry squads & buildings, 3 for armor/naval)
        const float HpR = E->GetHealthRatio();
        const FLinearColor HpCol = bFriendly
            ? (HpR > 0.55f ? FLinearColor(0.22f, 0.90f, 0.38f, 0.98f)
                : (HpR > 0.28f ? FLinearColor(0.96f, 0.78f, 0.16f, 0.98f) : FLinearColor(0.96f, 0.20f, 0.14f, 0.98f)))
            : FLinearColor(0.95f, 0.26f, 0.20f, 0.98f);
        const int32 HpSegs = (E->Def.Category == EWW3Category::Infantry && !bIsHero) ? 4
            : (E->IsBuilding() ? 4 : (E->Def.Category == EWW3Category::Vehicle || E->Def.Category == EWW3Category::Naval ? 3 : 0));
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, X0, Y0, BW, HpH, HpR, HpCol, FLinearColor(0.08f, 0.10f, 0.12f, 0.92f), HpSegs);

        // Morale / Construction bar
        const float SubR = E->IsBuilding() ? (E->bConstructed ? 1.f : E->BuildProgress) : E->GetMoraleRatio();
        const FLinearColor SubCol = E->IsBuilding()
            ? (E->bConstructed ? FLinearColor(0.32f, 0.72f, 0.92f, 0.85f) : FLinearColor(0.98f, 0.70f, 0.14f, 0.98f))
            : (E->IsPinned() ? FLinearColor(0.96f, 0.18f, 0.16f, 0.98f)
                : (E->IsSuppressed() ? FLinearColor(0.98f, 0.68f, 0.14f, 0.98f) : FLinearColor(0.34f, 0.78f, 0.98f, 0.90f)));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0, Y0 + HpH + 1.f, BW * SubR, MorH, SubCol);

        // Ammo micro-bar
        if (!E->IsBuilding() && E->MaxAmmo > 0.f && GM->MatchMode != EWW3MatchMode::TestRange)
        {
            FWW3TacticalHUDHelper::DrawAmmoDots(Canvas, X0, Y0 + HpH + MorH + 2.f, BW, E->GetAmmoRatio(), E->bInSupplyArea);
        }

        // Cover Shield & Veteran Turret Rank Badge (combat units display stacked gold chevrons left of HP bar above)
        if (E->CurrentCover != EWW3CoverLevel::None)
        {
            FWW3TacticalHUDHelper::DrawCoverBadge(Canvas, ShieldX - 9.5f, Y0 - 1.f, E->CurrentCover);
        }
        if (E->IsBuilding() && EffectiveVetRank >= 1)
        {
            FWW3TacticalHUDHelper::DrawVetStars(Canvas, X0 + BW + 3.5f, Y0 - 1.f, EffectiveVetRank, 0.85f);
        }

        const EWW3SuppressionState SupSt = E->GetSuppressionState();
        if (SupSt != EWW3SuppressionState::None)
        {
            FWW3TacticalHUDHelper::DrawSuppressionBadge(Canvas, Proj.X, Y0 - 16.f, SupSt);
        }

        if (E->bSelected)
        {
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, ShieldX, Y0 + TotalH + 2.5f, X0 + BW + 1.f, Y0 + TotalH + 2.5f, FLinearColor(0.98f, 0.86f, 0.34f, 0.96f), 1.5f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, E->Def.Name, Proj.X, Y0 - (SupSt != EWW3SuppressionState::None ? 29.f : 15.f), FLinearColor(0.98f, 0.96f, 0.88f, 1.f), 0.66f, false, true);
        }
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

void AWW3HUD::DrawTopBar()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    UWW3TerritorySubsystem* Terr = W ? W->GetSubsystem<UWW3TerritorySubsystem>() : nullptr;
    if (!GM || !PC) return;

    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3FactionDef* EF = GM->GetTeamFaction(1 - PC->PlayerTeam);
    if (!T || !F) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // DPI-scaled Strategic Warbar strictly anchored to ActiveLayout.TopWarbarRect (ZERO overlap across 720p..4K)
    const float X0 = ActiveLayout.TopWarbarRect.X;
    const float Y0 = ActiveLayout.TopWarbarRect.Y;
    const float BarW = ActiveLayout.TopWarbarRect.Z;
    const float BarH = ActiveLayout.TopWarbarRect.W;
    const float S = FMath::Clamp(BarH / 56.f, 0.66f, 1.85f);
    TopCenterBannerY = FMath::Max(TopCenterBannerY, Y0 + BarH + FMath::RoundToFloat(6.f * ActiveLayout.HudScale));

    RegisterPanelBlocker(X0, Y0, BarW, BarH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, X0, Y0, BarW, BarH,
        FLinearColor(0.04f, 0.055f, 0.07f, 0.93f), FLinearColor(0.32f, 0.38f, 0.42f, 0.85f),
        FLinearColor(0.84f, 0.68f, 0.26f, 0.95f), true);

    // Compute Right Wing anchors first so dynamic Left Wing + Center Plaque NEVER collide
    const float MenuW = FMath::Clamp(70.f * S, 48.f, 120.f);
    const float MenuH = FMath::Max(22.f, BarH - 12.f * S);
    const float MenuX = X0 + BarW - MenuW - 6.f * S;
    const float MenuY = Y0 + (BarH - MenuH) * 0.5f;

    const float SWW = FMath::Clamp(152.f * S, 104.f, 248.f);
    const float SWX = MenuX - SWW - 8.f * S;
    const float RightWingLeftEdge = SWX - 10.f * S;

    const float RealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    const bool bLeaderReady = !T->bCommanderLost && (T->LeaderAbilityCooldown <= 0.f);
    const float LeaderPulse01 = bLeaderReady ? (0.5f + 0.5f * FMath::Sin(RealSec * 3.4f)) : 0.f;

    // Left Wing: Beveled Brushed-Brass Commander Portrait + Nation + Dynamic Text-Measured Economy Flow (ZERO 6-digit Funds collisions!)
    const float PortDim = FMath::Clamp(BarH - 12.f * S, 24.f, 72.f);
    const float PortY = Y0 + (BarH - PortDim) * 0.5f;
    UTexture2D* PlyPort = GetRootedPortraitTexture(GM, F->Key, F->PortraitTextureKey);
    FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(
        Canvas, IsTextureReadyForCanvas(PlyPort) ? PlyPort : nullptr,
        X0 + 6.f * S, PortY, PortDim, PortDim, F->Color, bLeaderReady, LeaderPulse01, true);

    const float LX = X0 + 10.f * S + PortDim;
    const float FontLg = FMath::Clamp(0.70f * S, 0.52f, 1.08f);
    const float FontMd = FMath::Clamp(0.65f * S, 0.48f, 1.02f);
    const float FontSm = FMath::Clamp(0.61f * S, 0.46f, 0.96f);
    const float FlowGap = FMath::Max(6.f, 9.f * S);
    const float MaxLeftWingX = FMath::Max(LX + 120.f * S, RightWingLeftEdge - 146.f * S);

    // Pre-fetch Tech/Town state so Row 2 economy telemetry & Row 3 town diamonds stay in sync
    const UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const int32 CurTechTier = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : (T->bTechTotalWar ? 3 : ((T->bTechHeavyGround || T->bTechAirFire) ? 2 : 1));
    const int32 CurGP = TechSys ? TechSys->GetGeneralPoints(PC->PlayerTeam) : T->GeneralPoints;
    const int32 TownsOwned = TownSys ? TownSys->GetTeamTownCount(PC->PlayerTeam) : 0;
    const int32 EnemyTowns = TownSys ? TownSys->GetTeamTownCount(1 - PC->PlayerTeam) : 0;
    const int32 TownsTotal = TownSys ? TownSys->GetTowns().Num() : 0;
    const int32 NeutralTowns = FMath::Max(0, TownsTotal - TownsOwned - EnemyTowns);

    // Row 1: Nation Title (truncated gracefully if narrow)
    const FString NationTitle = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, F->Name.ToUpper(), MaxLeftWingX - LX, FontLg);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, NationTitle, LX, Y0 + 3.f * S, FLinearColor(0.96f, 0.94f, 0.86f, 1.f), FontLg);

    // Row 2: Dynamic text-measured flow: $Funds (+$inc/s) | PWR Made/Used [Segmented Pips] | MOR %
    float FlowX = LX;
    const float Row2Y = Y0 + 19.f * S;
    const FLinearColor DivCol(0.32f, 0.40f, 0.46f, 0.65f);

    const bool bLowPower = T->HasLowPower() || (T->PowerUsed > T->PowerMade);
    const float PowerLoadRatio = (T->PowerMade > 0)
        ? (static_cast<float>(T->PowerUsed) / static_cast<float>(T->PowerMade))
        : ((T->PowerUsed > 0) ? 2.0f : 0.0f);
    const bool bHighPowerLoad = !bLowPower && (PowerLoadRatio >= 0.85f);
    const float BrownoutPulse01 = bLowPower ? (0.5f + 0.5f * FMath::Sin(RealSec * 6.8f)) : 0.f;

    // Funds amount in clean warm gold + color-coded income rate (+$X/s):
    // Muted amber under low-power penalty, crisp tactical emerald when owning >=2 towns, clean warm gold normally
    const FString FundsAmtStr = FString::Printf(TEXT("$%d"), FMath::FloorToInt(T->Funds));
    const FString IncomeRateStr = FString::Printf(TEXT("(+$%.0f/s)"), T->LastIncomePerSec);
    const FLinearColor FundsGoldCol(0.98f, 0.86f, 0.34f, 1.f);
    const FLinearColor IncomeCol = bLowPower
        ? FLinearColor(0.84f, 0.60f, 0.22f, 0.94f)
        : ((TownsOwned >= 2) ? FLinearColor(0.26f, 0.96f, 0.52f, 1.00f) : FundsGoldCol);

    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FundsAmtStr, FlowX, Row2Y, FundsGoldCol, FontLg);
    FlowX += FWW3TacticalHUDHelper::MeasureText(Canvas, FundsAmtStr, FontLg).X + FMath::Max(2.5f, 3.5f * S);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, IncomeRateStr, FlowX, Row2Y, IncomeCol, FontLg);
    FlowX += FWW3TacticalHUDHelper::MeasureText(Canvas, IncomeRateStr, FontLg).X + FlowGap;

    // Power Telemetry: steel-cyan (surplus) -> warm amber (>=85% load) -> pulsing crimson (low power brownout!)
    const FLinearColor PowCol = bLowPower
        ? FLinearColor(1.00f, 0.18f + 0.22f * BrownoutPulse01, 0.16f + 0.10f * BrownoutPulse01, 1.00f)
        : (bHighPowerLoad ? FLinearColor(0.98f, 0.72f, 0.18f, 1.00f) : FLinearColor(0.32f, 0.86f, 0.98f, 1.00f));
    const FString PowStr = FString::Printf(TEXT("PWR %d/%d%s"), T->PowerMade, T->PowerUsed, bLowPower ? TEXT("!") : TEXT(""));
    const float PowTxtW = FWW3TacticalHUDHelper::MeasureText(Canvas, PowStr, FontMd).X;
    if (FlowX + PowTxtW <= MaxLeftWingX + 20.f * S)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, FlowX - FlowGap * 0.5f, Row2Y + 2.f * S, FlowX - FlowGap * 0.5f, Row2Y + 12.f * S, DivCol, 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PowStr, FlowX, Row2Y, PowCol, FontMd);
        FlowX += PowTxtW + FMath::Max(4.f, 5.f * S);

        // Crisp 5-segment tactical power pips strictly inside TopWarbarRect (surplus cyan -> >=85% amber -> pulsing crimson brownout!)
        const float PwrBarW = FMath::Clamp(32.f * S, 22.f, 54.f);
        const float PwrBarH = FMath::Clamp(6.5f * S, 4.5f, 10.5f);
        if (FlowX + PwrBarW <= MaxLeftWingX + 12.f * S)
        {
            const float PipY = Row2Y + 3.5f * S;
            const FLinearColor PipHousingBg = bLowPower
                ? FLinearColor(0.14f + 0.08f * BrownoutPulse01, 0.025f, 0.025f, 0.96f)
                : FLinearColor(0.04f, 0.055f, 0.072f, 0.94f);
            const FLinearColor PipHousingRim = bLowPower
                ? FLinearColor(0.98f, 0.22f + 0.18f * BrownoutPulse01, 0.18f, 0.92f)
                : (bHighPowerLoad ? FLinearColor(0.84f, 0.62f, 0.18f, 0.80f) : FLinearColor(0.24f, 0.42f, 0.50f, 0.78f));

            FWW3TacticalHUDHelper::DrawRectFill(Canvas, FlowX, PipY, PwrBarW, PwrBarH, PipHousingBg);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, FlowX, PipY, FlowX + PwrBarW, PipY, PipHousingRim, 0.9f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, FlowX, PipY + PwrBarH, FlowX + PwrBarW, PipY + PwrBarH, PipHousingRim, 0.9f);

            constexpr int32 NumPowerPips = 5;
            const float PipPadX = 1.5f;
            const float PipPadY = 1.2f;
            const float PipGap = FMath::Clamp(1.5f * S, 1.2f, 2.8f);
            const float PipW = FMath::Max(2.f, ((PwrBarW - PipPadX * 2.f) - PipGap * (NumPowerPips - 1)) / static_cast<float>(NumPowerPips));
            const float PipInnerH = FMath::Max(2.f, PwrBarH - PipPadY * 2.f);

            const float SupplyRatio = (T->PowerUsed > 0)
                ? FMath::Clamp(static_cast<float>(T->PowerMade) / static_cast<float>(T->PowerUsed), 0.f, 1.f)
                : 1.f;
            const int32 BrownoutSupplyPips = bLowPower
                ? FMath::Clamp(FMath::FloorToInt(SupplyRatio * static_cast<float>(NumPowerPips)), 1, NumPowerPips - 1)
                : NumPowerPips;
            const int32 LoadPips = FMath::Clamp(FMath::CeilToInt(FMath::Clamp(PowerLoadRatio, 0.f, 1.f) * static_cast<float>(NumPowerPips)), 0, NumPowerPips);

            for (int32 p = 0; p < NumPowerPips; ++p)
            {
                const float PX = FlowX + PipPadX + p * (PipW + PipGap);
                const float PY = PipY + PipPadY;
                FLinearColor PipFill;
                bool bShowSpecular = true;

                if (bLowPower)
                {
                    if (p < BrownoutSupplyPips)
                    {
                        PipFill = FLinearColor(1.00f, 0.16f + 0.26f * BrownoutPulse01, 0.14f + 0.10f * BrownoutPulse01, 1.00f);
                    }
                    else
                    {
                        PipFill = FLinearColor(0.32f + 0.34f * BrownoutPulse01, 0.04f, 0.04f, 0.92f);
                        bShowSpecular = false;
                    }
                }
                else if (bHighPowerLoad)
                {
                    // >=85% load: crisp warm amber caution pips
                    PipFill = (p == NumPowerPips - 1)
                        ? FLinearColor(1.00f, 0.80f, 0.24f, 1.00f)
                        : FLinearColor(0.96f, 0.68f, 0.16f, 0.98f);
                }
                else
                {
                    // Healthy surplus: crisp steel-cyan pips (subtle brightness lift on reserve headroom pips)
                    PipFill = (p < LoadPips)
                        ? FLinearColor(0.24f, 0.74f, 0.90f, 0.96f)
                        : FLinearColor(0.40f, 0.92f, 1.00f, 1.00f);
                }

                FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX, PY, PipW, PipInnerH, PipFill);
                if (bShowSpecular)
                {
                    FWW3TacticalHUDHelper::DrawRectFill(Canvas, PX, PY, PipW, FMath::Max(1.f, PipInnerH * 0.32f), FLinearColor(1.f, 1.f, 1.f, 0.22f));
                }
            }
            FlowX += PwrBarW + FlowGap;
        }
        else
        {
            FlowX += FlowGap * 0.5f;
        }
    }

    const FString MorStr = FString::Printf(TEXT("MOR %.0f%%"), T->Morale);
    const float MorTxtW = FWW3TacticalHUDHelper::MeasureText(Canvas, MorStr, FontMd).X;
    if (FlowX + MorTxtW <= RightWingLeftEdge - 142.f * S)
    {
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, FlowX - FlowGap * 0.5f, Row2Y + 2.f * S, FlowX - FlowGap * 0.5f, Row2Y + 12.f * S, DivCol, 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, MorStr, FlowX, Row2Y, FLinearColor(0.42f, 0.92f, 0.56f, 1.f), FontMd);
        FlowX += MorTxtW + FlowGap;
    }

    // Row 3: Tech Tier | Pop x/200 | General Points | Towns + Color-Coded Strategic Town Ownership Diamonds
    const float Row3Y = Y0 + 36.f * S;
    const int32 PopUsed = GM->GetTeamPopUsed(PC->PlayerTeam, true);
    const int32 PopCap = FMath::Max(1, GM->GetTeamPopCap(PC->PlayerTeam));
    const float PopRatio = static_cast<float>(PopUsed) / static_cast<float>(PopCap);
    const FLinearColor PopCol = (PopUsed >= PopCap)
        ? FLinearColor(1.00f, 0.22f + 0.20f * (0.5f + 0.5f * FMath::Sin(RealSec * 6.8f)), 0.18f, 1.00f)
        : ((PopRatio >= 0.85f) ? FLinearColor(0.98f, 0.72f, 0.18f, 1.00f) : FLinearColor(0.54f, 0.88f, 0.98f, 1.f));
    const FString SegTier = FString::Printf(TEXT("T%d  |  "), CurTechTier);
    const FString SegPop = FString::Printf(TEXT("pop %d/%d"), PopUsed, PopCap);
    const FString SegMid = FString::Printf(TEXT("  |  GP:%d  |  "), CurGP);
    const FString SegTowns = FString::Printf(TEXT("TOWNS:%d/%d"), TownsOwned, TownsTotal);
    const FString MetaPrefix = SegTier + SegPop + SegMid;
    const FString MetaLine = MetaPrefix + SegTowns;
    float R3X = LX;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SegTier, R3X, Row3Y, FLinearColor(0.54f, 0.88f, 0.98f, 1.f), FontSm);
    R3X += FWW3TacticalHUDHelper::MeasureText(Canvas, SegTier, FontSm).X;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SegPop, R3X, Row3Y, PopCol, FontSm);
    R3X += FWW3TacticalHUDHelper::MeasureText(Canvas, SegPop, FontSm).X;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SegMid + SegTowns, R3X, Row3Y, FLinearColor(0.54f, 0.88f, 0.98f, 1.f), FontSm);
    const FVector2D MetaSz = FWW3TacticalHUDHelper::MeasureText(Canvas, MetaLine, FontSm);
    const float MetaEndX = LX + MetaSz.X;

    const float DiamondsStartX = MetaEndX + FMath::Max(4.f, 5.5f * S);
    const float DiamondsMaxRightX = FMath::Max(DiamondsStartX, RightWingLeftEdge - 146.f * S - FlowGap);
    const float DiamondCenterY = FMath::Clamp(Row3Y + MetaSz.Y * 0.48f, Y0 + 35.f * S, Y0 + BarH - 5.5f * S);
    const float DiamondsW = FWW3TacticalHUDHelper::DrawTownControlDiamonds(
        Canvas, DiamondsStartX, DiamondCenterY, DiamondsMaxRightX,
        TownsOwned, EnemyTowns, NeutralTowns, S);
    const float TownStripX0 = LX + FWW3TacticalHUDHelper::MeasureText(Canvas, MetaPrefix, FontSm).X - 2.f;
    const float TownStripX1 = ((DiamondsW > 0.f) ? (DiamondsStartX + DiamondsW) : MetaEndX) + 2.f;
    const float TownStripY0 = Row3Y - 1.5f;
    const float TownStripY1 = FMath::Min(Y0 + BarH - 1.f, Row3Y + FMath::Max(MetaSz.Y, 11.f * S) + 1.5f);

    const float Row3RightEdge = ((DiamondsW > 0.f) ? (DiamondsStartX + DiamondsW) : MetaEndX) + FlowGap;
    const float LeftWingRightEdge = FMath::Max(FlowX, Row3RightEdge);

    // Center Plaque: Dynamically fitted into [LeftWingRightEdge .. RightWingLeftEdge] so ZERO overlap ever occurs!
    const float CenterSpan = FMath::Max(88.f, RightWingLeftEdge - LeftWingRightEdge);
    const float CX = LeftWingRightEdge + CenterSpan * 0.5f;
    const int32 PlyCaps = Terr ? Terr->CountCapturablesOwned(PC->PlayerTeam) : 0;
    const int32 EneCaps = Terr ? Terr->CountCapturablesOwned(1 - PC->PlayerTeam) : 0;
    const int32 TotCaps = FMath::Max(1, Terr ? Terr->GetCapturables().Num() : 7);

    const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
    const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
    const FString MapName = GM->GetActiveMapDisplayName();
    const FString ModeStr = (GM->MatchMode == EWW3MatchMode::TestRange) ? TEXT("SANDBOX") : FString::Printf(TEXT("%02d:%02d"), Mins, Secs);

    // Color-coded tactical weather / visibility status micro-tag (ice-cyan snow, warm ochre sandstorm, cool slate-blue rain/night, crisp neutral silver clear)
    const FString WxKeyL = GM->CurrentWeather.Key.ToString().ToLower();
    const FString WxNameL = GM->CurrentWeather.Name.ToLower();
    const bool bWxSnow = WxKeyL.Contains(TEXT("snow")) || WxKeyL.Contains(TEXT("blizzard")) || WxNameL.Contains(TEXT("snow")) || WxNameL.Contains(TEXT("blizzard"));
    const bool bWxSand = WxKeyL.Contains(TEXT("sand")) || WxKeyL.Contains(TEXT("dust")) || WxKeyL.Contains(TEXT("haboob")) || WxNameL.Contains(TEXT("sand")) || WxNameL.Contains(TEXT("dust"));
    const bool bWxRain = WxKeyL.Contains(TEXT("rain")) || WxKeyL.Contains(TEXT("storm")) || WxKeyL.Contains(TEXT("monsoon")) || WxNameL.Contains(TEXT("rain")) || WxNameL.Contains(TEXT("storm"));
    const bool bWxNight = (GM->TimeOfDayHours < 5.75f || GM->TimeOfDayHours >= 20.5f);
    const FString WeatherTagText = (!bWxSnow && !bWxSand && !bWxRain && bWxNight)
        ? FString(TEXT("NIGHT"))
        : GM->CurrentWeather.Name.ToUpper();
    const FString WeatherBadge = FString::Printf(TEXT("%s  %s"), *ModeStr, *WeatherTagText);

    FLinearColor WxPillFill(0.058f, 0.068f, 0.080f, 0.94f);
    FLinearColor WxPillTopRim(0.74f, 0.78f, 0.82f, 0.88f);
    FLinearColor WxPillBotRim(0.36f, 0.40f, 0.44f, 0.80f);
    FLinearColor WxPillTextCol(0.90f, 0.93f, 0.96f, 0.98f);
    if (bWxSnow)
    {
        WxPillFill    = FLinearColor(0.036f, 0.088f, 0.125f, 0.95f);
        WxPillTopRim  = FLinearColor(0.46f, 0.88f, 1.00f, 0.94f);
        WxPillBotRim  = FLinearColor(0.24f, 0.56f, 0.68f, 0.84f);
        WxPillTextCol = FLinearColor(0.76f, 0.96f, 1.00f, 1.00f);
    }
    else if (bWxSand)
    {
        WxPillFill    = FLinearColor(0.115f, 0.082f, 0.032f, 0.95f);
        WxPillTopRim  = FLinearColor(0.92f, 0.68f, 0.28f, 0.94f);
        WxPillBotRim  = FLinearColor(0.56f, 0.40f, 0.16f, 0.84f);
        WxPillTextCol = FLinearColor(0.98f, 0.86f, 0.56f, 1.00f);
    }
    else if (bWxRain || bWxNight)
    {
        WxPillFill    = FLinearColor(0.042f, 0.064f, 0.112f, 0.95f);
        WxPillTopRim  = FLinearColor(0.42f, 0.64f, 0.94f, 0.92f);
        WxPillBotRim  = FLinearColor(0.24f, 0.36f, 0.56f, 0.82f);
        WxPillTextCol = FLinearColor(0.74f, 0.86f, 0.98f, 1.00f);
    }

    // Top Center Row: Theater Name + Live Time/Weather Badge (strictly clamped inside CenterSpan)
    const float BadgeFont = FMath::Clamp(0.54f * S, 0.44f, 0.88f);
    const FVector2D WeatherSz = FWW3TacticalHUDHelper::MeasureText(Canvas, WeatherBadge, BadgeFont);
    const float WeatherPillW = WeatherSz.X + 8.f * S;
    const float WeatherPillH = FMath::Clamp(13.f * S, 10.f, 22.f);
    const float TitleMaxW = FMath::Max(44.f, CenterSpan - WeatherPillW - 14.f * S);

    bool bWeatherPillDrawn = false;
    float WeatherPillDrawX = 0.f;
    float WeatherPillDrawY = Y0 + 4.f * S;
    if (CenterSpan >= WeatherPillW + 58.f * S)
    {
        const FString MapTitle = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, MapName.ToUpper(), TitleMaxW, FontSm);
        const float MapTitleW = FWW3TacticalHUDHelper::MeasureText(Canvas, MapTitle, FontSm).X;
        const float RowTotalW = MapTitleW + 6.f * S + WeatherPillW;
        const float RowLeftX = CX - RowTotalW * 0.5f;
        const float RowTopY = Y0 + 4.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, MapTitle, RowLeftX, RowTopY + 1.f * S, FLinearColor(0.90f, 0.92f, 0.88f, 0.96f), FontSm, false, false);

        const float PillX = RowLeftX + MapTitleW + 6.f * S;
        bWeatherPillDrawn = true;
        WeatherPillDrawX = PillX;
        WeatherPillDrawY = RowTopY;
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PillX, RowTopY, WeatherPillW, WeatherPillH, WxPillFill);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PillX, RowTopY, 1.5f, WeatherPillH, WxPillTopRim);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, PillX + 1.5f, RowTopY + 1.f, FMath::Max(1.f, WeatherPillW - 2.5f), FMath::Max(1.f, WeatherPillH * 0.30f),
            FLinearColor(WxPillTopRim.R, WxPillTopRim.G, WxPillTopRim.B, 0.08f));
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX, RowTopY, PillX + WeatherPillW, RowTopY, WxPillTopRim, 1.f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PillX, RowTopY + WeatherPillH, PillX + WeatherPillW, RowTopY + WeatherPillH, WxPillBotRim, 0.8f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, WeatherBadge, PillX + WeatherPillW * 0.5f, RowTopY + FMath::Max(0.f, (WeatherPillH - WeatherSz.Y) * 0.38f),
            WxPillTextCol, BadgeFont, false, true);
    }
    else
    {
        const FString CenterTitleRaw = FString::Printf(TEXT("%s | %s"), *MapName.ToUpper(), *WeatherBadge);
        const FString CenterTitle = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, CenterTitleRaw, FMath::Max(48.f, CenterSpan - 8.f), FontSm);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, CenterTitle, CX, Y0 + 5.f * S, WxPillTextCol, FontSm, false, true);
    }

    // Dual Faction Flag Crests + Numeric VP Scores + Segmented VP / Town Control Tug-of-War Bar
    UTexture2D* PlyFlagTex = GetRootedFlagTexture(GM, F->Key);
    UTexture2D* EneFlagTex = EF ? GetRootedFlagTexture(GM, EF->Key) : nullptr;
    const FLinearColor PlyFlagRim = FLinearColor(0.24f, 0.92f, 0.46f, 0.96f);
    const FLinearColor EneFlagRim = FLinearColor(0.96f, 0.30f, 0.24f, 0.96f);

    const FString PlyScoreStr = FString::Printf(TEXT("%d"), PlyCaps);
    const FString EneScoreStr = FString::Printf(TEXT("%d"), EneCaps);
    const float ScoreFont = FMath::Clamp(0.68f * S, 0.50f, 1.05f);
    const float ScoreW = FMath::Max(12.f * S, FMath::Max(
        FWW3TacticalHUDHelper::MeasureText(Canvas, PlyScoreStr, ScoreFont).X,
        FWW3TacticalHUDHelper::MeasureText(Canvas, EneScoreStr, ScoreFont).X));

    float FlagH = FMath::Clamp(15.f * S, 10.f, 26.f);
    float FlagW = FMath::RoundToFloat(FlagH * 1.55f);
    const float CrestGap = FMath::Max(3.f, 5.f * S);
    float FlankEach = FlagW + CrestGap + ScoreW + CrestGap;
    if (CenterSpan - FlankEach * 2.f < 42.f)
    {
        // Gracefully tighten flag crest size on ultra-narrow windows so zero overlap occurs
        FlagH = FMath::Max(9.f, FlagH * 0.78f);
        FlagW = FMath::RoundToFloat(FlagH * 1.50f);
        FlankEach = FlagW + CrestGap + ScoreW + CrestGap;
    }

    const float SecBarW = FMath::Clamp(CenterSpan - FlankEach * 2.f - 6.f * S, 34.f, 220.f * S);
    const float SecBarH = FMath::Clamp(10.f * S, 7.f, 16.f);
    const float SecX = CX - SecBarW * 0.5f;
    const float SecY = Y0 + 27.f * S;
    const float FlagY = SecY + (SecBarH - FlagH) * 0.5f;

    // Recessed backing rail for VP tug-of-war bar
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, SecX - 1.f, SecY - 1.f, SecBarW + 2.f, SecBarH + 2.f, FLinearColor(0.02f, 0.028f, 0.038f, 0.96f));
    const float SegW = SecBarW / static_cast<float>(TotCaps);
    for (int32 s = 0; s < TotCaps; ++s)
    {
        FLinearColor C(0.24f, 0.27f, 0.30f, 0.92f);
        if (s < PlyCaps) C = FLinearColor(0.22f, 0.90f, 0.42f, 0.98f);
        else if (s >= TotCaps - EneCaps) C = FLinearColor(0.94f, 0.26f, 0.22f, 0.98f);
        const float SegX = SecX + s * SegW + 1.f;
        const float SegDrawW = FMath::Max(2.f, SegW - 2.f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, SegX, SecY, SegDrawW, SecBarH, C);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, SegX, SecY, SegDrawW, FMath::Max(1.f, SecBarH * 0.30f), FLinearColor(1.f, 1.f, 1.f, 0.14f));
    }
    // Crisp brass center tug-of-war tick
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, CX, SecY - 2.f, CX, SecY + SecBarH + 2.f, FLinearColor(0.95f, 0.82f, 0.36f, 0.86f), 1.2f);

    // Numeric VP Scores flanking bar
    const float ScoreTxtY = SecY + (SecBarH - FWW3TacticalHUDHelper::MeasureText(Canvas, PlyScoreStr, ScoreFont).Y) * 0.42f;
    const float PlyScoreCX = SecX - CrestGap - ScoreW * 0.5f;
    const float EneScoreCX = SecX + SecBarW + CrestGap + ScoreW * 0.5f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PlyScoreStr, PlyScoreCX, ScoreTxtY, FLinearColor(0.32f, 0.96f, 0.50f, 1.f), ScoreFont, false, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EneScoreStr, EneScoreCX, ScoreTxtY, FLinearColor(0.98f, 0.34f, 0.28f, 1.f), ScoreFont, false, true);

    // Left Player Faction Flag Crest (T_Flag_<PlyKey>)
    const float PlyFlagX = SecX - FlankEach;
    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, PlyFlagTex, PlyFlagX, FlagY, FlagW, FlagH, PlyFlagRim);
    if (!PlyFlagTex)
    {
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, F->Key.ToString().Left(2).ToUpper(), PlyFlagX + FlagW * 0.5f, FlagY + 0.5f, FLinearColor(0.98f, 0.98f, 0.95f, 1.f), FMath::Clamp(0.46f * S, 0.38f, 0.70f), false, true);
    }

    // Right Enemy Faction Flag Crest (T_Flag_<EneKey>)
    const float EneFlagX = SecX + SecBarW + CrestGap + ScoreW + CrestGap;
    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, EneFlagTex, EneFlagX, FlagY, FlagW, FlagH, EneFlagRim);
    if (!EneFlagTex)
    {
        const FString EneCode = EF ? EF->Key.ToString().Left(2).ToUpper() : TEXT("AI");
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EneCode, EneFlagX + FlagW * 0.5f, FlagY + 0.5f, FLinearColor(0.98f, 0.98f, 0.95f, 1.f), FMath::Clamp(0.46f * S, 0.38f, 0.70f), false, true);
    }

    // Right Wing: Superweapon Status + Enemy Badge + Kills/Losses + MENU button
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MENU"), TEXT("[ESC]"), MenuX, MenuY, MenuW, MenuH, MousePos, false, true, FLinearColor(0.86f, 0.68f, 0.24f), TEXT(""));
    RegisterClickRect(MenuX, MenuY, MenuW, MenuH, TEXT("MenuToggle"));

    const float SWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const FString KLStr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
        FString::Printf(TEXT("K %d | L %d | VS %s"), T->Kills, T->Losses, EF ? *EF->Key.ToString() : TEXT("AI")),
        SWW, FontSm);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, KLStr, SWX, Y0 + 6.f * S, FLinearColor(0.76f, 0.84f, 0.88f, 0.95f), FontSm);

    // Live DEFCON 5..1 Escalation Readiness Pill tucked strictly inside right-side telemetry column beside STRIKE
    int32 HostileMissiles = 0;
    int32 CombinedCasualties = 0;
    const int32 DefconLevel = ComputeLiveDefconLevel(GM, PC, CurTechTier, HostileMissiles, CombinedCasualties);
    const float DefconPulse01 = 0.5f + 0.5f * FMath::Sin(RealSec * ((DefconLevel == 1) ? 7.5f : 3.2f));
    float DefconPillH = 0.f;
    const float DefconPillY = Y0 + 20.5f * S;
    const float DefconPillW = FWW3TacticalHUDHelper::DrawDefconPill(
        Canvas, SWX + SWW, DefconPillY, DefconLevel, DefconPulse01, S, &DefconPillH);
    const float DefconPillX = (SWX + SWW) - DefconPillW;

    const float StrikePulse01 = bSWReady ? (0.5f + 0.5f * FMath::Sin(RealSec * 5.8f)) : 0.f;
    const float StrikeMaxW = FMath::Max(32.f, (DefconPillX - SWX) - 4.f * S);
    const FString StrikeRaw = bSWReady
        ? ((StrikeMaxW >= FWW3TacticalHUDHelper::MeasureText(Canvas, TEXT("STRIKE READY [F6]"), FontSm).X)
            ? FString(TEXT("STRIKE READY [F6]"))
            : ((StrikeMaxW >= FWW3TacticalHUDHelper::MeasureText(Canvas, TEXT("READY [F6]"), FontSm).X)
                ? FString(TEXT("READY [F6]"))
                : FString(TEXT("STRIKE [F6]"))))
        : FString::Printf(TEXT("STRIKE: %.0f%%"), SWPct * 100.f);
    const FString StrikeStr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, StrikeRaw, StrikeMaxW, FontSm);
    const FLinearColor StrikeLabelCol = bSWReady
        ? FLinearColor(1.00f, FMath::Lerp(0.46f, 0.90f, StrikePulse01), FMath::Lerp(0.18f, 0.34f, StrikePulse01), 1.00f)
        : ((SWPct >= 0.50f) ? FLinearColor(0.98f, 0.78f, 0.26f, 0.98f) : FLinearColor(0.56f, 0.88f, 0.98f, 0.96f));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, StrikeStr, SWX, Y0 + 22.f * S, StrikeLabelCol, FontSm);

    const float StrikeGaugeH = FMath::Clamp(7.5f * S, 5.f, 13.f);
    const float StrikeGaugeY = FMath::Min(Y0 + 38.5f * S, Y0 + BarH - StrikeGaugeH - 3.f * S);
    FWW3TacticalHUDHelper::DrawStrikeChargeGauge(Canvas, SWX, StrikeGaugeY, SWW, StrikeGaugeH, SWPct, bSWReady, StrikePulse01);
    if (bSWReady)
    {
        RegisterClickRect(SWX, StrikeGaugeY - 2.f, SWW, StrikeGaugeH + 4.f, TEXT("Superweapon"));
    }

    if (MousePos.X >= DefconPillX && MousePos.X <= SWX + SWW &&
        MousePos.Y >= DefconPillY && MousePos.Y <= DefconPillY + DefconPillH)
    {
        static const TCHAR* DefconTitles[5] = {
            TEXT("DEFCON 1 — CRITICAL STRIKE THRESHOLD"),
            TEXT("DEFCON 2 — STRATEGIC ESCALATION"),
            TEXT("DEFCON 3 — HEAVY THEATER COMBAT"),
            TEXT("DEFCON 4 — TACTICAL SKIRMISH"),
            TEXT("DEFCON 5 — NORMAL READINESS")
        };
        static const FLinearColor DefconAccents[5] = {
            FLinearColor(1.00f, 0.22f, 0.20f, 1.f),
            FLinearColor(0.98f, 0.46f, 0.16f, 1.f),
            FLinearColor(0.98f, 0.76f, 0.18f, 1.f),
            FLinearColor(0.28f, 0.88f, 0.54f, 1.f),
            FLinearColor(0.36f, 0.84f, 0.98f, 1.f)
        };
        const int32 Idx = FMath::Clamp(DefconLevel, 1, 5) - 1;
        HoverTooltipTitle = DefconTitles[Idx];
        HoverTooltipLine1 = FString::Printf(TEXT("Airborne Missiles: %d (%d hostile)  |  Theater Casualties: %d"),
            CachedAirborneMissiles.Num(), HostileMissiles, CombinedCasualties);
        HoverTooltipLine2 = FString::Printf(TEXT("Strike Charge: %.0f%%  |  Active Alerts: %d  |  Tech Tier: T%d"),
            SWPct * 100.f, GM->TacticalAlerts.Num(), CurTechTier);
        HoverTooltipAccent = DefconAccents[Idx];
    }
    else if (MousePos.X >= SWX && MousePos.X <= SWX + SWW &&
             MousePos.Y >= StrikeGaugeY - 2.f && MousePos.Y <= StrikeGaugeY + StrikeGaugeH + 2.f)
    {
        HoverTooltipTitle = bSWReady
            ? FString::Printf(TEXT("%s — READY [F6]"), *F->Superweapon.Name.ToUpper())
            : FString::Printf(TEXT("%s — %.0f%% CHARGED"), *F->Superweapon.Name.ToUpper(), SWPct * 100.f);
        HoverTooltipLine1 = bSWReady
            ? TEXT("Click gauge or press [F6] to designate strategic strike impact zone.")
            : TEXT("Builds automatically via combat telemetry & strategic command centers.");
        HoverTooltipLine2 = FString::Printf(TEXT("Readiness Stage: %s  |  Quarter Ticks: %d/4"),
            bSWReady ? TEXT("ARMED") : ((SWPct >= 0.50f) ? TEXT("FINAL CHARGE") : TEXT("INITIALIZING")),
            FMath::Clamp(FMath::FloorToInt(SWPct * 4.f), 0, 4));
        HoverTooltipAccent = bSWReady
            ? FLinearColor(1.00f, 0.36f, 0.16f, 1.f)
            : ((SWPct >= 0.50f) ? FLinearColor(0.98f, 0.76f, 0.20f, 1.f) : FLinearColor(0.34f, 0.88f, 0.98f, 1.f));
    }
    else if (TownsTotal > 0 &&
             MousePos.X >= TownStripX0 && MousePos.X <= TownStripX1 &&
             MousePos.Y >= TownStripY0 && MousePos.Y <= TownStripY1)
    {
        const float TownIncomeRaw = TownSys ? TownSys->GetTeamTownIncomePerSec(PC->PlayerTeam) : 0.f;
        const float TownIncomeBonus = TownIncomeRaw * FMath::Max(0.25f, T->ActiveMods.TownIncomeMult);
        const EWW3TownTier HighTier = TownSys ? TownSys->GetTeamHighestTownTier(PC->PlayerTeam) : EWW3TownTier::None;
        const TCHAR* HighTierStr = (HighTier == EWW3TownTier::RegionalHub) ? TEXT("Regional Hub (T3)")
            : ((HighTier == EWW3TownTier::LogisticsTown) ? TEXT("Logistics Town (T2)")
                : ((HighTier == EWW3TownTier::Outpost) ? TEXT("Outpost (T1)") : TEXT("None")));

        HoverTooltipTitle = FString::Printf(TEXT("STRATEGIC TOWN CONTROL — %d/%d OWNED"), TownsOwned, TownsTotal);
        HoverTooltipLine1 = FString::Printf(TEXT("Allied: %d  |  Neutral: %d  |  Hostile: %d  |  Town Income: +$%.0f/s"),
            TownsOwned, NeutralTowns, EnemyTowns, TownIncomeBonus);
        HoverTooltipLine2 = (TownsOwned >= 2)
            ? FString::Printf(TEXT("Economy Boom Active (+$%.0f/s)  |  Highest Hub: %s  |  Click towns to upgrade"), TownIncomeBonus, HighTierStr)
            : FString::Printf(TEXT("Capture >=2 towns for emerald income surge  |  Highest Hub: %s"), HighTierStr);
        HoverTooltipAccent = (TownsOwned > EnemyTowns)
            ? FLinearColor(0.24f, 0.94f, 0.50f, 1.f)
            : ((EnemyTowns > TownsOwned) ? FLinearColor(0.96f, 0.30f, 0.24f, 1.f) : FLinearColor(0.54f, 0.88f, 0.98f, 1.f));
    }
    else if (bWeatherPillDrawn &&
             MousePos.X >= WeatherPillDrawX && MousePos.X <= WeatherPillDrawX + WeatherPillW &&
             MousePos.Y >= WeatherPillDrawY && MousePos.Y <= WeatherPillDrawY + WeatherPillH)
    {
        HoverTooltipTitle = FString::Printf(TEXT("THEATER WEATHER — %s (%s HRS)"), *WeatherTagText, *GM->GetTimeOfDayString());
        HoverTooltipLine1 = FString::Printf(TEXT("Visibility: %.0f%%  |  Accuracy: %.0f%%  |  Ground Speed: %.0f%%  |  Air Ops: %.0f%%"),
            GM->CurrentWeather.Vis * 100.f, GM->CurrentWeather.Acc * 100.f,
            GM->CurrentWeather.Spd * 100.f, GM->CurrentWeather.Air * 100.f);
        HoverTooltipLine2 = FString::Printf(TEXT("Theater: %s  |  Match Clock: %s"), *MapName, *ModeStr);
        HoverTooltipAccent = WxPillTopRim;
    }
}

void AWW3HUD::DrawStatusToast()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    if (PC->StatusMessageTimer <= 0.f || PC->StatusMessage.IsEmpty()) return;

    const float BarW = ActiveLayout.TopWarbarRect.Z;
    const float X0 = ActiveLayout.TopWarbarRect.X;
    const float ToastH = FMath::Clamp(FMath::RoundToFloat(24.f * ActiveLayout.HudScale), 20.f, 36.f);
    float MaxToastW = FMath::Clamp(BarW - 20.f, 220.f, 540.f * FMath::Max(1.f, ActiveLayout.HudScale));
    float WBox = 0.f;
    float XBox = 0.f;

    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        const float SafeLeft = 310.f;
        const float SafeRight = FMath::Max(SafeLeft + 220.f, ActiveLayout.TopUtilityRect.X - 10.f);
        MaxToastW = FMath::Min(MaxToastW, SafeRight - SafeLeft);
        WBox = FMath::Clamp(PC->StatusMessage.Len() * 7.6f + 36.f, 200.f, MaxToastW);
        XBox = SafeLeft + (SafeRight - SafeLeft - WBox) * 0.5f;
    }
    else
    {
        WBox = FMath::Clamp(PC->StatusMessage.Len() * 7.6f + 36.f, 200.f, MaxToastW);
        XBox = X0 + (BarW - WBox) * 0.5f;
    }

    const float TY = TopCenterBannerY;
    RegisterPanelBlocker(XBox, TY, WBox, ToastH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, XBox, TY, WBox, ToastH,
        FLinearColor(0.04f, 0.06f, 0.08f, 0.92f), FLinearColor(0.36f, 0.42f, 0.46f, 0.8f),
        FLinearColor(0.96f, 0.78f, 0.24f, 0.95f), false);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PC->StatusMessage, XBox + WBox * 0.5f, TY + 4.f, FLinearColor(1.f, 0.90f, 0.46f, 1.f), 0.74f, false, true);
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
            const FLinearColor OrderCol = PC->bLastOrderAttack
                ? FLinearColor(1.0f, 0.72f, 0.22f, 1.f)
                : FLinearColor(0.24f, 0.92f, 1.0f, 1.f);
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

    RegisterPanelBlocker(Minimap.RectPos.X - 5.f, Minimap.RectPos.Y - 22.f, Minimap.RectSize.X + 10.f, Minimap.RectSize.Y + 27.f);

    UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3FogOfWarSubsystem* FoW = W->GetSubsystem<UWW3FogOfWarSubsystem>();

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
            B.Color = (E->Team == PC->PlayerTeam) ? FLinearColor(0.22f, 0.94f, 1.0f, 1.f) : FLinearColor(1.0f, 0.24f, 0.16f, 1.f);
            B.SizePx = 5.0f;
        }
        else
        {
            B.Color = (E->Team == PC->PlayerTeam)
                ? (E->Def.bLeader ? FLinearColor(1.f, 0.88f, 0.22f) : FLinearColor(0.24f, 0.96f, 0.44f))
                : FLinearColor(0.96f, 0.26f, 0.20f);
            B.bBuilding = E->IsBuilding();
            B.bHero = E->Def.bLeader;
            B.BlipKind = B.bHero ? EWW3MinimapBlipKind::Hero : (B.bBuilding ? EWW3MinimapBlipKind::Building : EWW3MinimapBlipKind::Ground);
            B.SizePx = (E->Def.Category == EWW3Category::Vehicle) ? 4.2f : 3.0f;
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
                B.Color = (U.TeamId == PC->PlayerTeam) ? FLinearColor(0.22f, 0.94f, 1.0f) : FLinearColor(1.0f, 0.24f, 0.16f);
                B.SizePx = 4.6f;
            }
            else
            {
                B.Color = (U.TeamId == PC->PlayerTeam) ? FLinearColor(0.26f, 0.96f, 0.48f) : FLinearColor(0.96f, 0.28f, 0.22f);
                B.BlipKind = EWW3MinimapBlipKind::Ground;
                B.SizePx = (U.UnitClass == EWW3MassUnitClass::HeavyArmor) ? 3.5f : 2.2f;
            }
            B.bBuilding = false;
            B.bHero = false;
            CachedMinimapBlips.Add(B);
        }
    }

    UWW3TownEconomySubsystem* TownSys = W->GetSubsystem<UWW3TownEconomySubsystem>();
    if (TownSys)
    {
        for (const FWW3TownRecord& Town : TownSys->GetTowns())
        {
            FWW3MinimapBlip B;
            B.WorldLoc = Town.Location;
            B.Color = Town.bRazed ? FLinearColor(0.55f, 0.55f, 0.58f)
                : (Town.OwnerTeam == PC->PlayerTeam ? FLinearColor(0.24f, 0.96f, 0.44f)
                    : (Town.OwnerTeam >= 0 ? FLinearColor(0.96f, 0.28f, 0.22f) : FLinearColor(0.96f, 0.84f, 0.30f)));
            B.bBuilding = true;
            B.bHero = false;
            B.SizePx = 4.5f;
            CachedMinimapBlips.Add(B);
        }
    }

    // Append airborne Cruise & Ballistic missiles as radar threat markers (always visible on early-warning radar!)
    for (const FWW3AirborneMissileInfo& M : CachedAirborneMissiles)
    {
        FWW3MinimapBlip B;
        B.WorldLoc = M.WorldLoc;
        B.BlipKind = M.bHostile ? EWW3MinimapBlipKind::MissileHostile : EWW3MinimapBlipKind::MissileFriendly;
        B.HeadingYawDeg = M.HeadingYawDeg;
        B.Color = M.bHostile ? FLinearColor(1.0f, 0.24f, 0.16f, 1.f) : FLinearColor(0.26f, 0.94f, 1.0f, 1.f);
        B.SizePx = 5.0f;
        CachedMinimapBlips.Add(B);
    }

    // Update zero-GC fixed 8-slot tactical minimap ping ring buffer (alerts, missiles, orders, General's Powers)
    UpdateTacticalRadarPings(GM, PC, GM->MatchTime);
    CachedMinimapPings.Reset(); // Smooth multi-segment clipped rings render directly below after Minimap.Draw

    const FWW3MapDef* CurMap = GM->GetCurrentMap();
    const FWW3TheaterTerrainProfile TheaterProfile = CurMap
        ? FWW3TheaterTerrainProfile::ResolveForMap(CurMap->Id, CurMap->Theme, CurMap->bHasWater)
        : FWW3TheaterTerrainProfile::ResolveForMap(NAME_None, NAME_None, true);
    FString MinimapPath = TheaterProfile.MinimapTexturePath;
    if (CurMap && !CurMap->Id.IsNone())
    {
        const FString PerMapPath = FString::Printf(TEXT("/Game/UI/Minimap/T_Minimap_%s"), *CurMap->Id.ToString().ToLower());
        if (FPackageName::DoesPackageExist(PerMapPath))
        {
            MinimapPath = PerMapPath;
        }
    }
    UTexture2D* ReadyMinimapTex = GetRootedMinimapTexture(GM, MinimapPath);
    const bool bHasTopoMinimap = IsTextureReadyForCanvas(ReadyMinimapTex);
    // When a real topographic minimap texture is loaded, suppress legacy hardcoded road & colored sector polygons
    // so ONLY live unit blips, town capture rings/flags, ping rings, and the white camera frustum draw over it!
    Minimap.Draw(Canvas, PC->PlayerTeam, PC->GetCameraFocusWorld(), PC->GetCurrentArmLength(),
        bHasTopoMinimap ? nullptr : Terr, FoW,
        CachedMinimapBlips, CachedMinimapPings,
        bHasTopoMinimap ? ReadyMinimapTex : nullptr,
        PC->GetCameraYaw(),
        GM->MatchTime);

    // Draw territorial town diamond markers over the minimap
    if (TownSys)
    {
        for (const FWW3TownRecord& Town : TownSys->GetTowns())
        {
            const FVector2D P = Minimap.WorldToMinimap(Town.Location);
            const FLinearColor TC = Town.bRazed ? FLinearColor(0.60f, 0.60f, 0.62f, 1.f)
                : (Town.OwnerTeam == PC->PlayerTeam ? FLinearColor(0.26f, 0.98f, 0.48f, 1.f)
                    : (Town.OwnerTeam >= 0 ? FLinearColor(0.98f, 0.30f, 0.24f, 1.f) : FLinearColor(0.98f, 0.86f, 0.32f, 1.f)));
            const float R = (SelectedTownId == Town.TownId) ? 7.5f : 5.5f;
            const FLinearColor OuterCol = (SelectedTownId == Town.TownId) ? FLinearColor(1.f, 0.96f, 0.50f, 1.f) : TC;
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y - R, P.X + R, P.Y, OuterCol, 1.8f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X + R, P.Y, P.X, P.Y + R, OuterCol, 1.8f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X, P.Y + R, P.X - R, P.Y, OuterCol, 1.8f);
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, P.X - R, P.Y, P.X, P.Y - R, OuterCol, 1.8f);
        }
    }

    // Live expanding multi-segment anti-aliased tactical ping rings + crisp center crosshairs strictly clipped inside radar bounds
    {
        const FVector4 RadarClipRect(Minimap.RectPos.X, Minimap.RectPos.Y, Minimap.RectSize.X, Minimap.RectSize.Y);
        const float RadarScale = FMath::Clamp(Minimap.RectSize.X / 210.f, 0.72f, 1.45f);
        for (int32 i = 0; i < MaxTacticalMinimapPings; ++i)
        {
            const FWW3TacticalRadarPing& Pg = TacticalRadarPings[i];
            if (!Pg.bActive) continue;
            const float Phase01 = FMath::Clamp((GM->MatchTime - Pg.SpawnTimeSec) / FMath::Max(0.1f, Pg.LifetimeSec), 0.f, 1.f);
            if (Phase01 >= 1.f) continue;
            const FVector2D PingPt = Minimap.WorldToMinimap(Pg.WorldLoc);
            FWW3TacticalHUDHelper::DrawMinimapPingRing(
                Canvas, PingPt, RadarClipRect, Pg.Color, Phase01, Pg.MaxRadiusPx * RadarScale, Pg.bUrgent);
        }
    }

    // Micro tactical radar controls right on the minimap header bar with crisp mini-icons ([DZR] [HQ] [SUP] [N])
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float BtnY = Minimap.RectPos.Y - 20.f;
    const float BtnH = 16.f;
    const float AvailHdrW = FMath::Max(104.f, Minimap.RectSize.X - 42.f);
    const float HdrScale = FMath::Clamp(AvailHdrW / 154.f, 0.68f, 1.08f);
    const float GapM = 2.5f * HdrScale;
    const float WDzr = 42.f * HdrScale;
    const float WHq  = 36.f * HdrScale;
    const float WSup = 42.f * HdrScale;
    const float WN   = 26.f * HdrScale;
    const float TotHdrBtnW = WDzr + WHq + WSup + WN + GapM * 3.f;
    float BX = Minimap.RectPos.X + Minimap.RectSize.X - TotHdrBtnW;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DZR"), TEXT(""), BX, BtnY, WDzr, BtnH, MousePos, false, true, FLinearColor(0.32f, 0.86f, 0.98f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("dozer"), EWW3Category::Vehicle)))
    {
        HoverTooltipTitle = TEXT("IDLE DOZER"); HoverTooltipLine1 = TEXT("Select & jump camera to your Construction Vehicle.");
    }
    RegisterClickRect(BX, BtnY, WDzr, BtnH, TEXT("IdleDozer")); BX += WDzr + GapM;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("HQ"), TEXT(""), BX, BtnY, WHq, BtnH, MousePos, false, true, FLinearColor(0.32f, 0.86f, 0.48f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("hq"), EWW3Category::Building)))
    {
        HoverTooltipTitle = TEXT("JUMP TO HQ [H]"); HoverTooltipLine1 = TEXT("Center tactical camera on your Command Headquarters.");
    }
    RegisterClickRect(BX, BtnY, WHq, BtnH, TEXT("JumpHQ")); BX += WHq + GapM;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SUP"), TEXT(""), BX, BtnY, WSup, BtnH, MousePos, PC->bShowSupplyOverlay, true, FLinearColor(0.28f, 0.88f, 0.52f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("depot"), EWW3Category::Building)))
    {
        HoverTooltipTitle = TEXT("SUPPLY LINES [L]"); HoverTooltipLine1 = TEXT("Toggle 3D battlefield supply corridor & crater overlay.");
    }
    RegisterClickRect(BX, BtnY, WSup, BtnH, TEXT("Supply")); BX += WSup + GapM;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("N"), TEXT(""), BX, BtnY, WN, BtnH, MousePos, false, true, FLinearColor(0.78f, 0.72f, 0.48f), TEXT(""), 0.f, GetRootedCommandIcon(GM, TEXT("rally"), EWW3Category::Building)))
    {
        HoverTooltipTitle = TEXT("RESET CAMERA [HOME]"); HoverTooltipLine1 = TEXT("Align battlefield camera back to North-Up.");
    }
    RegisterClickRect(BX, BtnY, WN, BtnH, TEXT("NorthCam"));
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

    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const float S = ActiveLayout.HudScale;
    const float BannerH = FMath::Clamp(FMath::RoundToFloat(28.f * S), 22.f, 44.f);
    float MaxBannerW = FMath::Clamp(ActiveLayout.TopWarbarRect.Z - 16.f, 240.f, FMath::RoundToFloat(450.f * S));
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
        BX = ActiveLayout.TopWarbarRect.X + (ActiveLayout.TopWarbarRect.Z - MaxBannerW) * 0.5f;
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

    const float S = ActiveLayout.HudScale;
    const float TopWarbarBottom = ActiveLayout.TopWarbarRect.Y + ActiveLayout.TopWarbarRect.W;
    const float BottomConsoleTop = FMath::Min(
        ActiveLayout.UnitInspectorRect.Y,
        FMath::Min(ActiveLayout.CommandCardRect.Y, FMath::Min(FloatingBarTopY, ControlGroupBarTopY)));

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

    const float S = ActiveLayout.HudScale;
    const float RightMargin = FMath::RoundToFloat(8.f * S);
    const float FeedW = FMath::Clamp(ActiveLayout.TopUtilityRect.Z * 0.84f, 200.f, FMath::RoundToFloat(340.f * S));
    const float FeedX = FMath::Max(8.f, Canvas->ClipX - FeedW - RightMargin);
    const float ExtraToolsH = bShowExtraToolsRow ? (FMath::Clamp(FMath::RoundToFloat(22.f * S), 18.f, 34.f) + 6.f) : 0.f;
    float CurY = ActiveLayout.TopUtilityRect.Y + ActiveLayout.TopUtilityRect.W + ExtraToolsH + FMath::RoundToFloat(6.f * S);
    const float RowH = FMath::Clamp(FMath::RoundToFloat(22.f * S), 18.f, 36.f);
    const float RowGap = FMath::Clamp(FMath::RoundToFloat(3.f * S), 2.f, 6.f);
    const float MaxBottomY = FMath::Min(FloatingBarTopY, ActiveLayout.CommandCardRect.Y) - 8.f;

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
        ControlGroupBarTopY = ActiveLayout.UnitInspectorRect.Y;
        return;
    }

    float MX = 0.f, MY = 0.f;
    PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // Anchored neatly directly above UnitInspectorRect, strictly to the LEFT of FloatingTacticalRect (zero overlap across 720p..4K!)
    const float S = ActiveLayout.HudScale;
    const float BarX = ActiveLayout.UnitInspectorRect.X;
    const float MaxBarW = ActiveLayout.UnitInspectorRect.Z;
    const float MaxBarX = BarX + MaxBarW;
    const float PillH = FMath::Clamp(ActiveLayout.FloatingTacticalRect.W, 20.f, 40.f);
    const float BaseY = ActiveLayout.FloatingTacticalRect.Y;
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

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    float FeedW = ActiveLayout.AlertFeedRect.Z;
    const float ItemH = FMath::Clamp(FMath::RoundToFloat(34.f * ActiveLayout.HudScale), 26.f, 52.f);
    const float ItemGap = FMath::Max(3.f, FMath::RoundToFloat(4.f * ActiveLayout.HudScale));
    float X = ActiveLayout.AlertFeedRect.X;
    float MinY = ActiveLayout.AlertFeedRect.Y;
    float Y = ActiveLayout.AlertFeedRect.Y + ActiveLayout.AlertFeedRect.W - ItemH;

    // When Test Range Lab is open on the left (X=14..300), shift Alert Feed cleanly to the right of Test Range Lab
    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        X = FMath::Max(308.f, ActiveLayout.UnitInspectorRect.X);
        FeedW = FMath::Min(FeedW, FMath::Max(180.f, ActiveLayout.UnitInspectorRect.Z));
        Y = FMath::Min(ActiveLayout.UnitInspectorRect.Y, ControlGroupBarTopY) - ItemH - 6.f;
        MinY = ActiveLayout.TopWarbarRect.Y + ActiveLayout.TopWarbarRect.W + 8.f;
    }

    const float TitleS = FMath::Clamp(0.70f * ActiveLayout.HudScale, 0.56f, 1.05f);
    const float DetailS = FMath::Clamp(0.64f * ActiveLayout.HudScale, 0.52f, 0.96f);
    const int32 ShowN = FMath::Min(GM->TacticalAlerts.Num(), 4);
    for (int32 i = 0; i < ShowN && Y >= MinY - 0.5f; ++i)
    {
        const FWW3TacticalAlert& A = GM->TacticalAlerts[i];
        const float Alpha = FMath::Clamp(A.TimeRemaining / 1.5f, 0.f, 1.f);
        const bool bHover = (MousePos.X >= X && MousePos.X <= X + FeedW && MousePos.Y >= Y && MousePos.Y <= Y + ItemH);

        RegisterPanelBlocker(X, Y, FeedW, ItemH);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, FeedW, ItemH, FLinearColor(0.04f, 0.055f, 0.07f, (bHover ? 0.95f : 0.84f) * Alpha));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, 3.5f, ItemH, FLinearColor(A.Accent.R, A.Accent.G, A.Accent.B, Alpha));
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, A.Title, X + 9.f, Y + 3.f, FLinearColor(A.Accent.R, A.Accent.G, A.Accent.B, Alpha), TitleS);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, A.Detail + TEXT("  [CLICK]"), X + 9.f, Y + ItemH * 0.48f, FLinearColor(0.84f, 0.88f, 0.86f, 0.90f * Alpha), DetailS);

        RegisterClickRect(X, Y, FeedW, ItemH, TEXT("JumpAlert"), i, A.WorldLoc);
        Y -= (ItemH + ItemGap);
    }
}

void AWW3HUD::DrawBottomConsole()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    const FWW3FactionDef* F = GM->GetTeamFaction(PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    if (!F || !T) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    // DPI-scaled Bottom Console strictly anchored to ActiveLayout.UnitInspectorRect + ActiveLayout.CommandCardRect
    const float LeftEdge = ActiveLayout.UnitInspectorRect.X;
    const float Y0       = ActiveLayout.UnitInspectorRect.Y;
    const float InspW    = ActiveLayout.UnitInspectorRect.Z;
    const float ConsoleH = ActiveLayout.UnitInspectorRect.W;
    const float CmdX     = ActiveLayout.CommandCardRect.X;
    const float CmdW     = ActiveLayout.CommandCardRect.Z;
    const float CS       = FMath::Clamp(ConsoleH / 162.f, 0.72f, 1.48f);

    // Helper: crisp non-clipping military short labels (zero "Diesel Gener", "Saffron Baza", "Bavar-373 Ba", "Mass Mobi"!)
    auto FormatCommandLabel = [](FName Key, const FString& RawName) -> FString
    {
        const FString K = Key.ToString().ToLower();
        const FString L = RawName.ToLower();
        if (K == TEXT("hq"))                                          return TEXT("Command HQ");
        if (K == TEXT("gen") || L.Contains(TEXT("diesel generator"))) return TEXT("Diesel Gen");
        if (K == TEXT("factory") || L.Contains(TEXT("war factory")))  return TEXT("War Factory");
        if (K == TEXT("airfield"))                                    return TEXT("Airfield");
        if (K == TEXT("turret") || L.Contains(TEXT("defense gun")))   return TEXT("Defense Gun");
        if (K == TEXT("depot") || L.Contains(TEXT("supply depot")))   return TEXT("Supply Depot");
        if (K == TEXT("shipyard"))                                    return TEXT("Shipyard");
        if (K == TEXT("uplink") || L.Contains(TEXT("missile silo")))  return TEXT("Missile Silo");
        if (K == TEXT("econ") || L.Contains(TEXT("saffron")))         return TEXT("Saffron Bazaar");
        if (K == TEXT("sam") && L.Contains(TEXT("bavar")))            return TEXT("Bavar-373");
        if (K == TEXT("sam") && RawName.Len() > 13)                   return TEXT("SAM Site");
        if (L.Contains(TEXT("mass mobilization")))                    return TEXT("Mass Mobilize");
        if (L.Contains(TEXT("underground missile")))                  return TEXT("Missile Silo");
        if (L.Contains(TEXT("coastal missile")))                      return TEXT("Coastal SAM");
        if (L.Contains(TEXT("radio & tv")))                           return TEXT("Radio Comms");
        if (L.Contains(TEXT("mountain fortress")))                    return TEXT("Fortress");
        if (L.Contains(TEXT("tunnel network")))                       return TEXT("Tunnels");
        if (L.Contains(TEXT("martyrdom spirit")))                     return TEXT("Martyrdom");
        if (L.Contains(TEXT("thermobaric")))                          return TEXT("Thermobaric");
        if (L.Contains(TEXT("battery")))                              return RawName.Replace(TEXT(" Battery"), TEXT("")).TrimStartAndEnd();
        if (L.Contains(TEXT("station")))                              return RawName.Replace(TEXT(" Station"), TEXT("")).TrimStartAndEnd();
        if (RawName.Len() <= 14) return RawName;
        // Word-boundary trim so words never clip mid-syllable!
        int32 CutIdx = INDEX_NONE;
        for (int32 ci = 14; ci >= 6; --ci)
        {
            if (RawName[ci] == ' ' || RawName[ci] == '/' || RawName[ci] == '-') { CutIdx = ci; break; }
        }
        return (CutIdx != INDEX_NONE) ? RawName.Left(CutIdx) : RawName.Left(14);
    };

    // Helper: resolve GC-rooted 256x256 Command Card icon texture by unit/building/power key
    auto GetCmdIcon = [&](FName Key, EWW3Category Cat = EWW3Category::Building) -> UTexture2D*
    {
        UTexture2D* Ic = GetRootedCommandIcon(GM, Key, Cat);
        return IsTextureReadyForCanvas(Ic) ? Ic : nullptr;
    };

    // Helper: resolve crisp Zero Hour / MW tactical role & counter hint for any unit or structure
    auto ResolveTacticalRoleHint = [](const FWW3EntityDef& Def) -> FString
    {
        const FString K = Def.Key.ToString().ToLower();
        const FString C = Def.Cls.ToString().ToLower();
        const FString N = Def.Name.ToLower();
        if (Def.IsBuilding())
        {
            if (K == TEXT("hq"))                                          return TEXT("Command HQ — Trains Dozers, unlocks base construction & anchors supply");
            if (K == TEXT("gen") || Def.PowerDelta > 0)                   return TEXT("Power Plant — Generates grid energy; prevents radar & defense brownouts");
            if (K == TEXT("barracks") || K == TEXT("rax"))                return TEXT("Infantry Barracks — Trains Riflemen, ATGM, Sniper & SpecOps squads");
            if (K == TEXT("factory") || K == TEXT("warfactory"))          return TEXT("War Factory — Produces Tanks, IFVs, Artillery & Mobile Air Defense");
            if (K == TEXT("airfield"))                                    return TEXT("Airfield — Deploys Fighters, Gunships & Strike Drones");
            if (K == TEXT("shipyard"))                                    return TEXT("Naval Dockyard — Builds Destroyers, Submarines & Missile Craft");
            if (K == TEXT("depot") || K == TEXT("econ"))                  return TEXT("Economic Hub — Generates wartime funds & sustains frontline logistics");
            if (K == TEXT("sam") || Def.Weapon.AntiAir > 0 || Def.bIronDome) return TEXT("Air Defense Site — Intercepts aircraft, drones & incoming ordnance");
            if (K == TEXT("turret") || Def.bMountainFortress)             return TEXT("Fortified Defense — Shreds enemy infantry & light armor on approach");
            if (K == TEXT("uplink") || N.Contains(TEXT("silo")))          return TEXT("Strategic Silo — Charges theater-wide Superweapon strike capability");
            if (Def.bTunnelNetwork)                                       return TEXT("Tunnel Network — Rapidly repositions forces & ambushes flanks");
            return TEXT("Tactical Structure — Expands base infrastructure & regional control");
        }
        if (Def.bLeader || Def.IsForceCommanderUnit())
            return TEXT("Force Commander — Boosts nearby squad morale & leads decisive breakthroughs");
        if (K == TEXT("dozer") || K == TEXT("eng") || N.Contains(TEXT("dozer")) || N.Contains(TEXT("engineer")))
            return TEXT("Combat Engineer — Constructs base structures & repairs armored vehicles");
        if (K == TEXT("harv") || K == TEXT("ammot") || N.Contains(TEXT("supply")) || N.Contains(TEXT("ammo")))
            return TEXT("Logistics Vehicle — Resupplies frontline ammo & bolsters war economy");
        if (Def.Category == EWW3Category::Aircraft)
        {
            if (N.Contains(TEXT("drone")) || N.Contains(TEXT("uav")) || K.Contains(TEXT("uav")) || K.Contains(TEXT("drone")))
                return TEXT("Strike UAV — Fast precision recon & harassment | Vulnerable to AA");
            if (N.Contains(TEXT("heli")) || N.Contains(TEXT("gunship")) || N.Contains(TEXT("apache")) || N.Contains(TEXT("havoc")) || K.Contains(TEXT("heli")))
                return TEXT("Attack Gunship — Strong vs Armor & Infantry | Vulnerable to SAM & AA");
            return TEXT("Combat Aircraft — High-speed air superiority & strikes | Vulnerable to SAMs");
        }
        if (Def.Category == EWW3Category::Naval)
        {
            if (Def.bSubmarine) return TEXT("Attack Submarine — Stealth naval ambush | Vulnerable to ASW & Destroyers");
            if (Def.bAircraftCarrier) return TEXT("Fleet Carrier — Projects maritime airpower | Escort against Submarines");
            return TEXT("Naval Warship — Controls sea lanes & bombards coasts | Vulnerable to Subs & Air");
        }
        if (Def.bEWJammer)
            return TEXT("Electronic Warfare — Disrupts enemy targeting & sensors | Protect with Escorts");
        if (Def.bStealth || Def.bSpy || N.Contains(TEXT("sniper")) || N.Contains(TEXT("recon")))
            return TEXT("Elite Recon / Stealth — Eliminates Infantry & scouts fog | Vulnerable to Armor");
        if (Def.Weapon.AntiAir > 0 && Def.Category == EWW3Category::Vehicle)
            return TEXT("Mobile Air Defense — Strong vs Aircraft & Drones | Vulnerable to Tanks & Artillery");
        if (N.Contains(TEXT("artillery")) || N.Contains(TEXT("mlrs")) || N.Contains(TEXT("mortar")) || N.Contains(TEXT("howitzer")) || Def.Weapon.Range >= 340.f)
            return TEXT("Long-Range Fire Support — Smashes Defenses & Troops | Vulnerable to Flanking & Air");
        if (Def.Category == EWW3Category::Vehicle)
        {
            if (Def.Armor.ToString().Equals(TEXT("heavy"), ESearchCase::IgnoreCase) || N.Contains(TEXT("tank")) || C.Contains(TEXT("tank")))
                return TEXT("Main Battle Tank — Strong vs Armor & Fortifications | Vulnerable to ATGM & Gunships");
            if (Def.TransportCapacity > 0 || N.Contains(TEXT("ifv")) || N.Contains(TEXT("apc")))
                return TEXT("Armored IFV — Strong vs Infantry & Light Armor | Vulnerable to MBTs & ATGM");
            return TEXT("Fast Strike Vehicle — Raids flanks & scouts sectors | Vulnerable to Heavy Armor");
        }
        if (K == TEXT("at") || K == TEXT("atgm") || N.Contains(TEXT("atgm")) || N.Contains(TEXT("rpg")) || N.Contains(TEXT("anti-tank")))
            return TEXT("Anti-Armor Squad — Strong vs Tanks & IFVs | Vulnerable to MG & Artillery");
        return TEXT("Line Infantry — Captures Towns & holds cover | Vulnerable to Armor & Splash");
    };

    // Helper: draw the 4 crisp CoH3 / MW telemetry micro-gauges inside UnitInspectorRect (zero overflow even at 720p!)
    auto DrawInspectorTelemetryGrid = [&](AWW3Entity* Ent, float GridX, float GridY, float GridW, float GridH)
    {
        if (!Ent || GridW <= 40.f || GridH <= 26.f) return;

        const float ColGap = FMath::Max(4.f, FMath::RoundToFloat(6.f * CS));
        const float RowGap = FMath::Max(2.5f, FMath::RoundToFloat(3.5f * CS));
        const float CellW = (GridW - ColGap) * 0.5f;
        const float CellH = FMath::Max(16.f, (GridH - RowGap) * 0.5f);

        // 1. FIREPOWER (normalized DPS + numeric readout)
        const float Cool = FMath::Max(0.15f, Ent->Def.Weapon.CooldownSec);
        const float Dps = (Ent->Def.bNoAttack || Ent->Def.Weapon.Damage <= 0.f) ? 0.f : (Ent->Def.Weapon.Damage / Cool);
        const float FpRatio = FMath::Clamp(Dps / 100.f, 0.f, 1.f);
        const FString FpVal = (Dps > 0.1f) ? FString::Printf(TEXT("%.0f DPS"), Dps) : TEXT("NONE");
        const FLinearColor FpCol = (Dps > 0.1f)
            ? FLinearColor(0.96f, 0.74f, 0.24f, 0.98f)
            : FLinearColor(0.42f, 0.48f, 0.54f, 0.85f);

        // 2. ARMOR (Light / Med / Heavy / Bldg class + bar)
        const FString ArmLow = Ent->Def.Armor.ToString().ToLower();
        FString ArmLbl = TEXT("LIGHT");
        float ArmRatio = 0.30f;
        FLinearColor ArmCol(0.32f, 0.82f, 0.96f, 0.98f);
        if (Ent->IsBuilding() || ArmLow.Contains(TEXT("bldg")) || ArmLow.Contains(TEXT("build")) || ArmLow.Contains(TEXT("struct")) || ArmLow.Contains(TEXT("fort")))
        {
            ArmLbl = TEXT("BLDG");
            ArmRatio = 0.86f;
            ArmCol = FLinearColor(0.76f, 0.84f, 0.42f, 0.98f);
        }
        else if (ArmLow.Contains(TEXT("heavy")) || ArmLow.Contains(TEXT("super")) || ArmLow.Contains(TEXT("tank")))
        {
            ArmLbl = TEXT("HEAVY");
            ArmRatio = 0.94f;
            ArmCol = FLinearColor(0.28f, 0.84f, 0.98f, 0.98f);
        }
        else if (ArmLow.Contains(TEXT("med")) || ArmLow.Contains(TEXT("armor")) || ArmLow.Contains(TEXT("veh")))
        {
            ArmLbl = TEXT("MED");
            ArmRatio = 0.62f;
            ArmCol = FLinearColor(0.34f, 0.80f, 0.92f, 0.96f);
        }
        else if (Ent->Def.Category == EWW3Category::Aircraft || ArmLow.Contains(TEXT("air")))
        {
            ArmLbl = TEXT("LIGHT");
            ArmRatio = 0.42f;
            ArmCol = FLinearColor(0.48f, 0.86f, 0.98f, 0.96f);
        }

        // 3. RANGE (weapon range bar + numeric m)
        const float Rng = (Ent->Def.bNoAttack || Ent->Def.Weapon.Damage <= 0.f) ? 0.f : Ent->Def.Weapon.Range;
        const float RngRatio = FMath::Clamp(Rng / 500.f, 0.f, 1.f);
        const FString RngVal = (Rng > 1.f) ? FString::Printf(TEXT("%.0fm"), Rng) : TEXT("--");
        const FLinearColor RngCol = (Rng > 1.f)
            ? FLinearColor(0.28f, 0.90f, 0.52f, 0.98f)
            : FLinearColor(0.42f, 0.48f, 0.54f, 0.85f);

        // 4. MORALE / SUPP (live morale & suppression bar turning amber when suppressed/pinned!)
        FString MorLabel = TEXT("MORALE");
        FString MorVal = FString::Printf(TEXT("%.0f%%"), Ent->Morale);
        float MorRatio = Ent->GetMoraleRatio();
        FLinearColor MorCol(0.30f, 0.86f, 0.98f, 0.98f);

        if (Ent->IsBuilding())
        {
            MorRatio = FMath::Clamp(T->Morale / 100.f, 0.f, 1.f);
            if (T->HasLowPower())
            {
                MorLabel = TEXT("POWER");
                MorVal = TEXT("LOW PWR");
                MorCol = FLinearColor(0.98f, 0.62f, 0.16f, 0.98f);
            }
            else
            {
                MorVal = FString::Printf(TEXT("%.0f%%"), T->Morale);
                MorCol = FLinearColor(0.30f, 0.88f, 0.62f, 0.98f);
            }
        }
        else
        {
            const EWW3SuppressionState SuppState = Ent->GetSuppressionState();
            if (SuppState == EWW3SuppressionState::Pinned)
            {
                MorLabel = TEXT("PINNED");
                MorVal = FString::Printf(TEXT("SUP %.0f%%"), FMath::Clamp(Ent->Suppression, 0.f, 100.f));
                MorRatio = FMath::Clamp(1.f - Ent->Suppression / 100.f, 0.14f, 1.f);
                MorCol = FLinearColor(0.98f, 0.54f, 0.12f, 0.98f);
            }
            else if (SuppState == EWW3SuppressionState::Suppressed || Ent->Suppression >= 25.f)
            {
                MorLabel = TEXT("SUPP");
                MorVal = FString::Printf(TEXT("%.0f%%"), Ent->Morale);
                MorCol = FLinearColor(0.98f, 0.76f, 0.18f, 0.98f);
            }
            else if (Ent->Morale < 45.f)
            {
                MorCol = FLinearColor(0.98f, 0.68f, 0.18f, 0.98f);
            }
        }

        FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, GridX, GridY, CellW, CellH, TEXT("FIREPOWER"), FpRatio, FpVal, FpCol);
        FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, GridX + CellW + ColGap, GridY, CellW, CellH, TEXT("ARMOR"), ArmRatio, ArmLbl, ArmCol);
        FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, GridX, GridY + CellH + RowGap, CellW, CellH, TEXT("RANGE"), RngRatio, RngVal, RngCol);
        FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, GridX + CellW + ColGap, GridY + CellH + RowGap, CellW, CellH, MorLabel, MorRatio, MorVal, MorCol);
    };

    // --- A. Bottom-Center Unit / Commander Inspector Card (Fully DPI-scaled across 720p..4K!) ---
    RegisterPanelBlocker(LeftEdge, Y0, InspW + 8.f, ConsoleH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, LeftEdge, Y0, InspW, ConsoleH,
        FLinearColor(0.035f, 0.05f, 0.068f, 0.95f), FLinearColor(0.34f, 0.40f, 0.44f, 0.88f), F->Color, true);

    AWW3Entity* Primary = PC->GetPrimarySelectedEntity();
    UWW3CommandRouterSubsystem* Router = W ? W->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const FWW3TownRecord* SelTown = (TownSys && SelectedTownId != INDEX_NONE) ? TownSys->GetTown(SelectedTownId) : nullptr;
    if (SelectedTownId != INDEX_NONE && !SelTown) SelectedTownId = INDEX_NONE;

    // Slim 2px CoH3/MW top-edge faction + tactical steel-gold trim bar when 1+ units/structures are selected
    if (Primary != nullptr || (Router && Router->GetSelectedCount() > 0))
    {
        FWW3TacticalHUDHelper::DrawFactionTopTrim(Canvas, LeftEdge, Y0, InspW, F->Color);
    }

    UTexture2D* PortTex = GetRootedPortraitTexture(GM, F->Key, F->PortraitTextureKey);
    UTexture2D* ReadyPortTex = IsTextureReadyForCanvas(PortTex) ? PortTex : nullptr;
    UTexture2D* ReadyFlagTex = GetRootedFlagTexture(GM, F->Key);
    const bool bLeaderReady = !T->bCommanderLost && (T->LeaderAbilityCooldown <= 0.f);
    const float ConsoleRealSec = W ? static_cast<float>(W->GetRealTimeSeconds()) : GM->MatchTime;
    const float LeaderPulse01 = bLeaderReady ? (0.5f + 0.5f * FMath::Sin(ConsoleRealSec * 3.4f)) : 0.f;

    const float IPad = FMath::RoundToFloat(8.f * CS);
    const float CardDim = FMath::Clamp(FMath::RoundToFloat(52.f * CS), 38.f, 78.f);
    const float CardX = LeftEdge + IPad;
    const float CardY = Y0 + IPad;
    const float TX = CardX + CardDim + FMath::RoundToFloat(8.f * CS);
    const float RightW = FMath::Max(80.f, (LeftEdge + InspW - IPad) - TX);
    const float FontTitle = FMath::Clamp(0.76f * CS, 0.56f, 1.12f);
    const float FontBody  = FMath::Clamp(0.66f * CS, 0.50f, 0.98f);
    const float FontSub   = FMath::Clamp(0.60f * CS, 0.46f, 0.90f);
    const float LowerY0   = CardY + CardDim + FMath::RoundToFloat(5.f * CS);
    const float InnerW    = FMath::Max(100.f, InspW - IPad * 2.f);
    const float PanelBotY = Y0 + ConsoleH - IPad;

    if (Primary)
    {
        const bool bIsHeroOrCommander = Primary->Def.bLeader || Primary->Def.IsForceCommanderUnit() || Primary->Def.Key == F->HeroUnitKey;
        if (bIsHeroOrCommander)
        {
            FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(
                Canvas, ReadyPortTex, CardX, CardY, CardDim, CardDim,
                FLinearColor(0.98f, 0.84f, 0.30f, 1.f), bLeaderReady, LeaderPulse01, true);
        }
        else
        {
            UTexture2D* UnitIcon = GetCmdIcon(Primary->Def.Key, Primary->Def.Category);
            FWW3TacticalHUDHelper::DrawIconCard(Canvas, UnitIcon, CardX, CardY, CardDim, CardDim, F->Color, ReadyFlagTex, F->Key.ToString());
        }

        const int32 EffectiveVetRank = ResolveEffectiveVetRank(Primary->VetRank, Primary->KillCount);
        const float VetPillW = (EffectiveVetRank >= 1)
            ? FWW3TacticalHUDHelper::MeasureVetRankBadgePillWidth(Canvas, EffectiveVetRank, CS)
            : 0.f;
        const float VetReserveW = (VetPillW > 0.f) ? (VetPillW + FMath::RoundToFloat(6.f * CS)) : 0.f;
        const FString FullEntName = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Primary->Def.Name.ToUpper(), FMath::Max(36.f, RightW - VetReserveW), FontTitle);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FullEntName, TX, CardY - 1.f, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), FontTitle);
        if (EffectiveVetRank >= 1)
        {
            FWW3TacticalHUDHelper::DrawVetRankBadgePill(Canvas, LeftEdge + InspW - IPad, CardY - 1.f, EffectiveVetRank, CS);
        }

        // Segmented Health Bar
        const float HpBarY = CardY + FMath::RoundToFloat(16.f * CS);
        const float HpBarH = FMath::Clamp(FMath::RoundToFloat(7.5f * CS), 5.5f, 12.f);
        const float HpRatio = Primary->GetHealthRatio();
        const FLinearColor HpCol = (HpRatio > 0.55f)
            ? FLinearColor(0.22f, 0.90f, 0.38f, 0.98f)
            : ((HpRatio > 0.28f) ? FLinearColor(0.98f, 0.74f, 0.18f, 0.98f) : FLinearColor(0.96f, 0.24f, 0.18f, 0.98f));
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, TX, HpBarY, RightW, HpBarH, HpRatio,
            HpCol, FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), 4);

        // Compact Armor Class Pill + Kill Counter / Combat Record Pill right beside HP telemetry (zero overlap 720p..4K)
        const float MetaRowY = HpBarY + HpBarH + FMath::RoundToFloat(2.5f * CS);
        const float BadgePillH = FMath::Clamp(FMath::RoundToFloat(13.5f * CS), 11.f, 20.f);
        const float PillGap = FMath::Max(3.f, FMath::RoundToFloat(4.f * CS));

        // 1. Resolve Armor Class Pill (dark slate badge + muted color-coded border)
        FString ArmorPillText = TEXT("INFANTRY");
        FLinearColor ArmorPillFill(0.036f, 0.056f, 0.068f, 0.96f);
        FLinearColor ArmorPillBorder(0.42f, 0.64f, 0.48f, 0.86f);
        FLinearColor ArmorPillTxtCol(0.76f, 0.90f, 0.80f, 0.98f);
        const FString ArmorLow = Primary->Def.Armor.ToString().ToLower();
        if (Primary->IsBuilding())
        {
            ArmorPillText = TEXT("STRUCTURE");
            ArmorPillFill = FLinearColor(0.058f, 0.062f, 0.044f, 0.96f);
            ArmorPillBorder = FLinearColor(0.66f, 0.68f, 0.38f, 0.86f);
            ArmorPillTxtCol = FLinearColor(0.88f, 0.90f, 0.68f, 0.98f);
        }
        else if (Primary->Def.Category == EWW3Category::Aircraft)
        {
            ArmorPillText = TEXT("AIR");
            ArmorPillFill = FLinearColor(0.032f, 0.062f, 0.088f, 0.96f);
            ArmorPillBorder = FLinearColor(0.36f, 0.72f, 0.88f, 0.88f);
            ArmorPillTxtCol = FLinearColor(0.72f, 0.93f, 1.0f, 0.98f);
        }
        else if (Primary->Def.Category == EWW3Category::Naval)
        {
            ArmorPillText = TEXT("NAVAL");
            ArmorPillFill = FLinearColor(0.028f, 0.054f, 0.082f, 0.96f);
            ArmorPillBorder = FLinearColor(0.32f, 0.64f, 0.86f, 0.88f);
            ArmorPillTxtCol = FLinearColor(0.66f, 0.88f, 0.98f, 0.98f);
        }
        else if (Primary->Def.Category == EWW3Category::Vehicle)
        {
            if (ArmorLow.Contains(TEXT("heavy")) || ArmorLow.Contains(TEXT("super")) || ArmorLow.Contains(TEXT("tank")))
            {
                ArmorPillText = TEXT("HVY ARMOR");
                ArmorPillFill = FLinearColor(0.062f, 0.056f, 0.042f, 0.96f);
                ArmorPillBorder = FLinearColor(0.72f, 0.62f, 0.36f, 0.88f);
                ArmorPillTxtCol = FLinearColor(0.92f, 0.86f, 0.66f, 0.98f);
            }
            else if (ArmorLow.Contains(TEXT("med")) || ArmorLow.Contains(TEXT("armor")) || ArmorLow.Contains(TEXT("veh")))
            {
                ArmorPillText = TEXT("MED ARMOR");
                ArmorPillFill = FLinearColor(0.036f, 0.056f, 0.072f, 0.96f);
                ArmorPillBorder = FLinearColor(0.42f, 0.66f, 0.76f, 0.86f);
                ArmorPillTxtCol = FLinearColor(0.76f, 0.90f, 0.95f, 0.98f);
            }
            else
            {
                ArmorPillText = TEXT("LT ARMOR");
                ArmorPillFill = FLinearColor(0.038f, 0.052f, 0.068f, 0.96f);
                ArmorPillBorder = FLinearColor(0.46f, 0.58f, 0.68f, 0.84f);
                ArmorPillTxtCol = FLinearColor(0.78f, 0.86f, 0.92f, 0.98f);
            }
        }

        // 2. Resolve Kill Counter / Live Combat Record Pill (brass-gold KILLS: N, or READY / ENGAGED / BUILD)
        FString RecordPillText;
        FLinearColor RecordPillFill(0.042f, 0.082f, 0.064f, 0.96f);
        FLinearColor RecordPillBorder(0.32f, 0.70f, 0.48f, 0.86f);
        FLinearColor RecordPillTxtCol(0.58f, 0.94f, 0.70f, 0.98f);
        if (Primary->KillCount > 0)
        {
            RecordPillText = FString::Printf(TEXT("KILLS: %d"), Primary->KillCount);
            RecordPillFill = FLinearColor(0.165f, 0.118f, 0.028f, 0.96f);
            RecordPillBorder = FLinearColor(0.92f, 0.76f, 0.28f, 0.95f);
            RecordPillTxtCol = FLinearColor(1.0f, 0.90f, 0.44f, 1.0f);
        }
        else if (Primary->IsBuilding() && !Primary->bConstructed)
        {
            RecordPillText = TEXT("BUILD");
            RecordPillFill = FLinearColor(0.15f, 0.105f, 0.032f, 0.96f);
            RecordPillBorder = FLinearColor(0.88f, 0.68f, 0.24f, 0.88f);
            RecordPillTxtCol = FLinearColor(0.98f, 0.86f, 0.46f, 0.98f);
        }
        else
        {
            const bool bUnitEngaged =
                (Primary->GetAttackTarget() != nullptr) ||
                Primary->bForceFireGround ||
                ((GM->MatchTime - Primary->LastFireTime) <= 4.0f) ||
                ((GM->MatchTime - Primary->LastHitTime) <= 4.0f);
            if (bUnitEngaged)
            {
                RecordPillText = TEXT("ENGAGED");
                RecordPillFill = FLinearColor(0.175f, 0.058f, 0.042f, 0.96f);
                RecordPillBorder = FLinearColor(0.92f, 0.44f, 0.24f, 0.92f);
                RecordPillTxtCol = FLinearColor(1.0f, 0.72f, 0.44f, 1.0f);
            }
            else
            {
                RecordPillText = TEXT("READY");
            }
        }

        const float PillRightX = LeftEdge + InspW - IPad;
        const float RecordPillW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(
            Canvas, PillRightX, MetaRowY, RecordPillText, RecordPillFill, RecordPillBorder, RecordPillTxtCol, CS, true);
        const float ArmorPillW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(
            Canvas, PillRightX - RecordPillW - PillGap, MetaRowY, ArmorPillText, ArmorPillFill, ArmorPillBorder, ArmorPillTxtCol, CS, true);
        const float PillsReserveW = RecordPillW + ArmorPillW + PillGap + FMath::Max(4.f, FMath::RoundToFloat(6.f * CS));

        FString HpMetaStr = FString::Printf(TEXT("HP %.0f/%.0f"), Primary->Health, Primary->MaxHealth);
        if (!Primary->IsBuilding())
        {
            if (!Primary->bInSupplyArea)
            {
                HpMetaStr += TEXT(" | NO SUP");
            }
            else if (Primary->CurrentCover != EWW3CoverLevel::None)
            {
                HpMetaStr += TEXT(" | COVER");
            }
        }
        else if (Primary->Def.PowerDelta != 0)
        {
            HpMetaStr += FString::Printf(TEXT(" | PWR %+d"), Primary->Def.PowerDelta);
        }
        const float HpMetaMaxW = FMath::Max(32.f, RightW - PillsReserveW);
        const FString CleanHpMeta = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, HpMetaStr, HpMetaMaxW, FontSub);
        const float HpMetaH = FWW3TacticalHUDHelper::MeasureText(Canvas, CleanHpMeta, FontSub).Y;
        const float HpMetaTextY = MetaRowY + FMath::Max(0.f, (BadgePillH - HpMetaH) * 0.42f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, CleanHpMeta, TX, HpMetaTextY,
            (!Primary->IsBuilding() && !Primary->bInSupplyArea) ? FLinearColor(0.98f, 0.56f, 0.24f, 0.98f) : FLinearColor(0.76f, 0.84f, 0.82f, 0.95f), FontSub);

        if (Primary->IsBuilding())
        {
            if (!Primary->bConstructed)
            {
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("CONSTRUCTING: %.0f%%"), Primary->BuildProgress * 100.f), CardX, LowerY0 + 2.f * CS, FLinearColor(0.98f, 0.76f, 0.22f, 1.f), FontBody);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, CardX, LowerY0 + 18.f * CS, InnerW, FMath::Clamp(9.f * CS, 6.f, 13.f), Primary->BuildProgress, FLinearColor(0.98f, 0.72f, 0.16f, 1.f), FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), 8);
                const float RemH = PanelBotY - (LowerY0 + 31.f * CS);
                if (RemH >= 18.f)
                {
                    const float HalfW = (InnerW - 5.f) * 0.5f;
                    FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, CardX, LowerY0 + 31.f * CS, HalfW, FMath::Min(RemH, 26.f * CS), TEXT("ARMOR"), 0.86f, TEXT("BLDG"), FLinearColor(0.76f, 0.84f, 0.42f, 0.98f));
                    FWW3TacticalHUDHelper::DrawStatMicroBar(Canvas, CardX + HalfW + 5.f, LowerY0 + 31.f * CS, HalfW, FMath::Min(RemH, 26.f * CS), TEXT("MORALE"), FMath::Clamp(T->Morale / 100.f, 0.f, 1.f), FString::Printf(TEXT("%.0f%%"), T->Morale), FLinearColor(0.30f, 0.88f, 0.62f, 0.98f));
                }
            }
            else if (Primary->Queue.Num() > 0)
            {
                const FWW3ProductionItem& Cur = Primary->Queue[0];
                const FWW3EntityDef* UDef = F->Units.Find(Cur.UnitKey);
                const float Prog = 1.f - FMath::Clamp(Cur.Remaining / FMath::Max(0.1f, Cur.Total), 0.f, 1.f);
                const float BarTopY = LowerY0;
                const FString TrainHdr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
                    FString::Printf(TEXT("TRAINING: %s (%d queued)"), UDef ? *UDef->Name : *Cur.UnitKey.ToString(), Primary->Queue.Num()),
                    InnerW, FontBody);
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TrainHdr, CardX, BarTopY, FLinearColor(0.42f, 0.88f, 0.98f, 1.f), FontBody);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, CardX, BarTopY + 14.f * CS, InnerW, FMath::Clamp(6.5f * CS, 5.f, 10.f), Prog, FLinearColor(0.28f, 0.82f, 0.98f, 1.f), FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), 8);

                // Clickable ProdQueueStrip (up to 6 queued unit badges; LMB or RMB cancels & refunds 100%)
                const int32 ShowQ = FMath::Min(Primary->Queue.Num(), 6);
                const float QGap = FMath::Max(3.f, 4.f * CS);
                const float QY = BarTopY + 24.f * CS;
                const float QH = FMath::Clamp(PanelBotY - QY, 20.f, 44.f);
                const float QW = FMath::Max(24.f, (InnerW - QGap * 5.f) / 6.f);
                for (int32 qi = 0; qi < ShowQ; ++qi)
                {
                    const FWW3ProductionItem& QI = Primary->Queue[qi];
                    const FWW3EntityDef* QDef = F->Units.Find(QI.UnitKey);
                    const float QX = CardX + qi * (QW + QGap);
                    const bool bHoverQ = (MousePos.X >= QX && MousePos.X <= QX + QW && MousePos.Y >= QY && MousePos.Y <= QY + QH);
                    const FLinearColor QBorder = (qi == 0)
                        ? FLinearColor(0.32f, 0.88f, 0.98f, 1.f)
                        : (bHoverQ ? FLinearColor(0.98f, 0.34f, 0.24f, 1.f) : FLinearColor(0.40f, 0.48f, 0.54f, 0.92f));
                    const FLinearColor QFill = bHoverQ
                        ? FLinearColor(0.24f, 0.08f, 0.08f, 0.95f)
                        : FLinearColor(0.05f, 0.075f, 0.10f, 0.92f);

                    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, QX, QY, QW, QH, QFill, QBorder, QBorder, false);
                    if (UTexture2D* QIcon = GetCmdIcon(QI.UnitKey, QDef ? QDef->Category : EWW3Category::Infantry))
                    {
                        const float IcDim = FMath::Min(QW - 6.f, QH - 6.f);
                        FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, QIcon, QX + (QW - IcDim) * 0.5f, QY + (QH - IcDim) * 0.5f, IcDim, IcDim, QBorder, 0.90f);
                    }
                    else
                    {
                        const FString Code = QI.UnitKey.ToString().Left(3).ToUpper();
                        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Code, QX + QW * 0.5f, QY + QH * 0.30f, FLinearColor(0.92f, 0.94f, 0.90f, 1.f), 0.54f * CS, false, true);
                    }
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("X"), QX + QW - 7.f * CS, QY + 1.f,
                        bHoverQ ? FLinearColor(1.f, 0.32f, 0.24f, 1.f) : FLinearColor(0.72f, 0.76f, 0.78f, 0.85f), 0.50f * CS);
                    if (qi == 0)
                    {
                        const float MiniBarH = FMath::Clamp(3.f * CS, 2.5f, 4.5f);
                        const float MiniBarW = FMath::Max(4.f, QW - 4.f);
                        const float MiniBarY = QY + QH - MiniBarH - 1.f;
                        FWW3TacticalHUDHelper::DrawRectFill(Canvas, QX + 2.f, MiniBarY, MiniBarW, MiniBarH, FLinearColor(0.016f, 0.026f, 0.038f, 0.94f));
                        if (Prog > 0.002f)
                        {
                            FWW3TacticalHUDHelper::DrawRectFill(Canvas, QX + 2.f, MiniBarY, MiniBarW * Prog, MiniBarH, FLinearColor(0.14f, 0.94f, 0.78f, 0.98f));
                        }
                    }

                    if (bHoverQ)
                    {
                        const int32 RefundEst = QDef ? FMath::RoundToInt(QDef->CostFunds * F->CostMod) : 0;
                        HoverTooltipTitle = FString::Printf(TEXT("CANCEL QUEUED %s (#%d)"), QDef ? *QDef->Name.ToUpper() : *QI.UnitKey.ToString().ToUpper(), qi + 1);
                        HoverTooltipLine1 = FString::Printf(TEXT("Left-click or Right-click to cancel and refund $%d (100%%)."), RefundEst);
                        HoverTooltipAccent = FLinearColor(0.98f, 0.38f, 0.24f, 1.f);
                    }
                    RegisterClickRect(QX, QY, QW, QH, TEXT("ProdQueueCancel"), qi);
                }
            }
            else
            {
                // Operational Structure: 4 crisp MW/CoH3 telemetry micro-bars + compact operational footer
                const float FooterH = FMath::Clamp(12.f * CS, 9.5f, 18.f);
                const float GridH = FMath::Max(28.f, (PanelBotY - FooterH - 2.f) - LowerY0);
                DrawInspectorTelemetryGrid(Primary, CardX, LowerY0, InnerW, GridH);

                const FString OpsFooter = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
                    TEXT("OPERATIONAL  |  RMB Rally Point  |  Click Card to Train"), InnerW, FMath::Clamp(0.54f * CS, 0.44f, 0.82f));
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, OpsFooter, CardX, PanelBotY - FooterH + 1.f, FLinearColor(0.62f, 0.76f, 0.76f, 0.90f), FMath::Clamp(0.54f * CS, 0.44f, 0.82f));
            }
        }
        else
        {
            // Selected Combat/Support Unit: 4 crisp MW/CoH3 telemetry micro-bars (FIREPOWER, ARMOR, RANGE, MORALE/SUPP)
            const int32 TotalSel = (Router && Router->GetSelectedCount() > 0) ? Router->GetSelectedCount() : PC->Selected.Num();
            const float FooterH = FMath::Clamp((TotalSel > 1 ? 13.5f : 12.f) * CS, (TotalSel > 1 ? 11.f : 9.5f), 20.f);
            const float GridH = FMath::Max(28.f, (PanelBotY - FooterH - 2.f) - LowerY0);
            DrawInspectorTelemetryGrid(Primary, CardX, LowerY0, InnerW, GridH);

            // Stack-only zero-allocation role tally across all selected friendly units (Actors + Mass ECS)
            int32 RoleCounts[6] = { 0, 0, 0, 0, 0, 0 }; // 0=INF, 1=ARM, 2=ARTY, 3=AIR, 4=NAV, 5=SUP
            int32 TalliedFriendly = 0;
            if (TotalSel > 1)
            {
                for (const TWeakObjectPtr<AWW3Entity>& WeakE : PC->Selected)
                {
                    if (const AWW3Entity* SelE = WeakE.Get())
                    {
                        if (SelE->IsAlive() && SelE->Team == PC->PlayerTeam && !SelE->IsBuilding())
                        {
                            const int32 RoleIdx = ClassifyUnitTacticalRole(SelE->Def);
                            ++RoleCounts[RoleIdx];
                            ++TalliedFriendly;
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
                        ++TalliedFriendly;
                    }
                }
            }

            if (TotalSel > 1 && TalliedFriendly > 1)
            {
                const float ChipY = PanelBotY - FooterH;
                const float UsedW = FWW3TacticalHUDHelper::DrawBattlegroupRoleChips(
                    Canvas, CardX, ChipY, InnerW, FooterH, RoleCounts, FMath::Max(TotalSel, TalliedFriendly), CS);

                if (MousePos.X >= CardX && MousePos.X <= CardX + FMath::Max(UsedW, 40.f) &&
                    MousePos.Y >= ChipY && MousePos.Y <= PanelBotY)
                {
                    HoverTooltipTitle = FString::Printf(TEXT("BATTLEGROUP COMPOSITION (%d UNITS)"), FMath::Max(TotalSel, TalliedFriendly));
                    HoverTooltipLine1 = FString::Printf(TEXT("INF:%d  ARM:%d  ARTY:%d  AIR:%d  NAV:%d  SUP:%d"),
                        RoleCounts[0], RoleCounts[1], RoleCounts[2], RoleCounts[3], RoleCounts[4], RoleCounts[5]);
                    HoverTooltipLine2 = (Router && Router->GetDistinctSubgroupCount() > 1)
                        ? FString::Printf(TEXT("Active Subgroup [TAB]: %s"), *Router->GetActiveSubgroupKey().ToString().ToUpper())
                        : TEXT("Press [TAB] to cycle unit subgroups  |  Ctrl+1..9 assign group");
                    HoverTooltipAccent = F->Color;
                }
            }
            else
            {
                FString Footer = FString::Printf(TEXT("SEL:%d"), TotalSel);
                if (Primary->Def.Category == EWW3Category::Infantry && !Primary->Def.bLeader)
                {
                    Footer += FString::Printf(TEXT(" | SQ %d/4"), Primary->GetAliveSquadMembers());
                }
                Footer += FString::Printf(TEXT(" | AMMO %.0f%%"), Primary->GetAmmoRatio() * 100.f);
                if (Router && Router->GetDistinctSubgroupCount() > 1)
                {
                    Footer += FString::Printf(TEXT(" | [TAB] %s"), *Router->GetActiveSubgroupKey().ToString().ToUpper());
                }
                const float FootFont = FMath::Clamp(0.54f * CS, 0.44f, 0.82f);
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, Footer, InnerW, FootFont),
                    CardX, PanelBotY - FooterH + 1.f, FLinearColor(0.74f, 0.84f, 0.86f, 0.92f), FootFont);
            }
        }
    }
    else if (SelTown)
    {
        FLinearColor TownCol(0.94f, 0.84f, 0.42f, 1.f);
        const TCHAR* OwnerLbl = TEXT("NEUTRAL");
        if (SelTown->bRazed)
        {
            TownCol = FLinearColor(0.55f, 0.56f, 0.60f, 1.f);
            OwnerLbl = TEXT("RAZED");
        }
        else if (SelTown->OwnerTeam == PC->PlayerTeam)
        {
            TownCol = FLinearColor(0.26f, 0.95f, 0.46f, 1.f);
            OwnerLbl = TEXT("FRIENDLY");
        }
        else if (SelTown->OwnerTeam >= 0)
        {
            TownCol = FLinearColor(0.96f, 0.28f, 0.22f, 1.f);
            OwnerLbl = TEXT("HOSTILE");
        }

        FString TierLbl = TEXT("T1 OUTPOST");
        if (SelTown->bRazed || SelTown->Tier == EWW3TownTier::None)      TierLbl = TEXT("RAZED");
        else if (SelTown->Tier == EWW3TownTier::LogisticsTown)       TierLbl = TEXT("T2 TOWN");
        else if (SelTown->Tier == EWW3TownTier::RegionalHub)         TierLbl = TEXT("T3 HUB");

        FWW3TacticalHUDHelper::DrawIconCard(Canvas, GetCmdIcon(TEXT("depot"), EWW3Category::Building), CardX, CardY, CardDim, CardDim, TownCol,
            SelTown->OwnerTeam == PC->PlayerTeam ? ReadyFlagTex : nullptr, TEXT("TWN"));

        const FString TownTitle = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            FString::Printf(TEXT("%s [%s]"), *SelTown->DisplayName.ToUpper(), *TierLbl), RightW, FontTitle);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TownTitle, TX, CardY - 1.f, TownCol, FontTitle);

        const FString TownMeta = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            FString::Printf(TEXT("%s  |  +$%.0f/s  |  GAR %d"), OwnerLbl, SelTown->IncomePerSec, SelTown->GarrisonSlots), RightW, FontBody);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TownMeta, TX, CardY + 17.f * CS, FLinearColor(0.88f, 0.92f, 0.90f, 0.96f), FontBody);

        const float HpRatio = SelTown->Health / FMath::Max(1.f, SelTown->MaxHealth);
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, TX, CardY + 33.f * CS, RightW, FMath::Clamp(7.f * CS, 5.f, 10.f), HpRatio,
            TownCol, FLinearColor(0.08f, 0.09f, 0.11f, 0.92f), 5);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            FString::Printf(TEXT("HP %.0f/%.0f  |  SUP %.0fm"), SelTown->Health, SelTown->MaxHealth, SelTown->SupplyRadiusUU * 0.01f), RightW, FontSub),
            TX, CardY + 43.f * CS, FLinearColor(0.74f, 0.82f, 0.80f, 0.92f), FontSub);

        if (SelTown->bUpgrading)
        {
            const float UpgProg = FMath::Clamp(1.f - (SelTown->UpgradeRemainingSec / FMath::Max(0.1f, SelTown->UpgradeTotalSec)), 0.f, 1.f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DEVELOPING TOWN... %.0fs LEFT"), SelTown->UpgradeRemainingSec),
                CardX, LowerY0 + 4.f * CS, FLinearColor(0.36f, 0.88f, 0.98f, 1.f), FontBody);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, CardX, LowerY0 + 22.f * CS, InnerW, FMath::Clamp(9.f * CS, 6.f, 13.f), UpgProg,
                FLinearColor(0.30f, 0.86f, 0.98f, 1.f), FLinearColor(0.08f, 0.09f, 0.11f, 0.95f), 8);
        }
        else if (SelTown->OwnerTeam == PC->PlayerTeam && !SelTown->bRazed &&
                 (SelTown->Tier == EWW3TownTier::Outpost || SelTown->Tier == EWW3TownTier::LogisticsTown))
        {
            const int32 NextCost = UWW3TownEconomySubsystem::GetNextUpgradeCost(SelTown->Tier);
            const bool bToT2 = (SelTown->Tier == EWW3TownTier::Outpost);
            const FString BtnLabel = bToT2 ? FString::Printf(TEXT("DEVELOP TO T2 ($%d)"), NextCost) : FString::Printf(TEXT("DEVELOP TO T3 ($%d)"), NextCost);
            const bool bCanAfford = (T->Funds >= NextCost);
            const float DevBtnH = FMath::Clamp(34.f * CS, 26.f, 44.f);
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, BtnLabel, TEXT(""), CardX, LowerY0 + 2.f * CS, InnerW, DevBtnH, MousePos, false, bCanAfford, FLinearColor(0.32f, 0.90f, 0.54f), TEXT(""), 0.f, GetCmdIcon(TEXT("upgrade"), EWW3Category::Building)))
            {
                HoverTooltipTitle = BtnLabel;
                HoverTooltipLine1 = bToT2 ? TEXT("Upgrades Outpost -> Logistics Town (+$30/s, 34m supply, unlocks Tech T2).") : TEXT("Upgrades Logistics Town -> Regional Hub (+$48/s, 48m supply, unlocks Tech T3).");
                HoverTooltipLine2 = bCanAfford ? TEXT("Click to begin territorial development.") : FString::Printf(TEXT("Need $%d Funds."), NextCost);
                HoverTooltipAccent = FLinearColor(0.32f, 0.90f, 0.54f, 1.f);
            }
            RegisterClickRect(CardX, LowerY0 + 2.f * CS, InnerW, DevBtnH, TEXT("UpgradeTown"), SelTown->TownId, FVector::ZeroVector, FName(*FString::FromInt(SelTown->TownId)));
            if (LowerY0 + DevBtnH + 16.f * CS < Y0 + ConsoleH)
            {
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bToT2 ? TEXT("Next: +$30/s supply & Tech Tier 2") : TEXT("Next: +$48/s supply & Tech Tier 3"),
                    CardX, LowerY0 + DevBtnH + 5.f * CS, FLinearColor(0.64f, 0.74f, 0.76f, 0.90f), FontSub);
            }
        }
        else if (SelTown->Tier == EWW3TownTier::RegionalHub && !SelTown->bRazed)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("MAX DEVELOPMENT — REGIONAL HUB (T3)"), CardX, LowerY0 + 8.f * CS, FLinearColor(0.98f, 0.86f, 0.36f, 1.f), FontBody);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("Full regional supply & Tech Tier 3 enabled"), CardX, LowerY0 + 28.f * CS, FLinearColor(0.64f, 0.74f, 0.76f, 0.88f), FontSub);
        }
        else
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("Move friendly units into town radius to capture"), InnerW, FontBody),
                CardX, LowerY0 + 6.f * CS, FLinearColor(0.76f, 0.82f, 0.80f, 0.92f), FontBody);
            if (SelTown->CapturingTeam >= 0 && SelTown->CaptureProgress > 0.01f)
            {
                const FLinearColor CapCol = (SelTown->CapturingTeam == PC->PlayerTeam) ? FLinearColor(0.28f, 0.94f, 0.48f, 1.f) : FLinearColor(0.98f, 0.32f, 0.22f, 1.f);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, CardX, LowerY0 + 26.f * CS, InnerW, FMath::Clamp(8.f * CS, 6.f, 12.f), SelTown->CaptureProgress, CapCol, FLinearColor(0.08f, 0.09f, 0.11f, 0.92f), 5);
            }
        }
    }
    else if (Router && Router->GetSelectedCount() > 0)
    {
        const FName SubKey = Router->GetActiveSubgroupKey();
        if (!SubKey.IsNone())
        {
            FWW3TacticalHUDHelper::DrawIconCard(Canvas, GetCmdIcon(SubKey, EWW3Category::Infantry), CardX, CardY, CardDim, CardDim, F->Color, ReadyFlagTex, F->Key.ToString());
        }
        else
        {
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyPortTex, CardX, CardY, CardDim, CardDim, F->Color);
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TACTICAL BATTLEGROUP"), TX, CardY, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), FontTitle);
        const float BgPillGap = FMath::Max(3.f, FMath::RoundToFloat(4.f * CS));
        const float BgPillRightX = LeftEdge + InspW - IPad;
        const float BgPillY = CardY + FMath::RoundToFloat(19.f * CS);
        const float BgStatusW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(
            Canvas, BgPillRightX, BgPillY, TEXT("READY"),
            FLinearColor(0.042f, 0.082f, 0.064f, 0.96f),
            FLinearColor(0.32f, 0.70f, 0.48f, 0.86f),
            FLinearColor(0.58f, 0.94f, 0.70f, 0.98f), CS, true);
        const float BgClassW = FWW3TacticalHUDHelper::DrawTacticalBadgePill(
            Canvas, BgPillRightX - BgStatusW - BgPillGap, BgPillY, TEXT("COMBINED"),
            FLinearColor(0.036f, 0.056f, 0.072f, 0.96f),
            FLinearColor(0.46f, 0.66f, 0.78f, 0.86f),
            FLinearColor(0.76f, 0.90f, 0.96f, 0.98f), CS, true);
        const FString SelCountStr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            FString::Printf(TEXT("SELECTED: %d"), Router->GetSelectedCount()),
            FMath::Max(32.f, RightW - (BgStatusW + BgClassW + BgPillGap + FMath::RoundToFloat(6.f * CS))), FontBody);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, SelCountStr, TX, BgPillY, FLinearColor(0.34f, 0.92f, 0.54f, 0.98f), FontBody);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, CardX, LowerY0, CardX + InnerW, LowerY0, FLinearColor(0.28f, 0.34f, 0.40f, 0.65f), 1.f);
        if (Router->GetDistinctSubgroupCount() > 1)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
                FString::Printf(TEXT("SUBGROUP [TAB]: %s (%d types)"), *SubKey.ToString().ToUpper(), Router->GetDistinctSubgroupCount()), InnerW, FontBody),
                CardX, LowerY0 + 5.f * CS, FLinearColor(0.36f, 0.90f, 0.98f, 1.f), FontBody);
        }
        else if (!SubKey.IsNone())
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("CLASS: %s"), *SubKey.ToString().ToUpper()),
                CardX, LowerY0 + 5.f * CS, FLinearColor(0.76f, 0.86f, 0.88f, 0.95f), FontBody);
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, TEXT("F/A Atk-Move  |  Ctrl+Click Force-Fire  |  Shift Waypoint"), InnerW, FontSub),
            CardX, LowerY0 + 21.f * CS, FLinearColor(0.60f, 0.70f, 0.74f, 0.90f), FontSub);

        // Mixed-Squad Battlegroup Role Composition Chips on the lower status line for Mass ECS selections
        const int32 RouterSelCount = Router->GetSelectedCount();
        if (RouterSelCount > 1)
        {
            int32 RoleCounts[6] = { 0, 0, 0, 0, 0, 0 };
            int32 TalliedMass = 0;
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
                    ++TalliedMass;
                }
            }
            if (TalliedMass > 1)
            {
                const float ChipH = FMath::Clamp(13.5f * CS, 11.f, 20.f);
                const float ChipY = PanelBotY - ChipH;
                FWW3TacticalHUDHelper::DrawBattlegroupRoleChips(
                    Canvas, CardX, ChipY, InnerW, ChipH, RoleCounts, FMath::Max(RouterSelCount, TalliedMass), CS);
            }
        }
    }
    else
    {
        // Commander Overview Dossier when no unit is selected — Beveled Brushed-Brass Commander Portrait + fully CS-scaled typography!
        FWW3TacticalHUDHelper::DrawCommanderPortraitFrame(
            Canvas, ReadyPortTex, CardX, CardY, CardDim, CardDim,
            F->Color, bLeaderReady, LeaderPulse01, true);
        const FString HeroUpper = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, F->HeroName.ToUpper(), RightW, FontTitle);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HeroUpper, TX, CardY - 1.f, FLinearColor(0.98f, 0.88f, 0.52f, 1.f), FontTitle);

        const FString PassStr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, F->PassiveName, RightW, FontBody);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PassStr, TX, CardY + 18.f * CS, FLinearColor(0.74f, 0.86f, 0.88f, 0.95f), FontBody);
        const FString MorNameStr = FWW3TacticalHUDHelper::TruncateToWidth(Canvas, FString::Printf(TEXT("MORALE: %s"), *F->Morale.Name.ToUpper()), RightW, FontSub);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, MorNameStr, TX, CardY + 35.f * CS, FLinearColor(0.68f, 0.82f, 0.70f, 0.90f), FontSub);

        FWW3TacticalHUDHelper::DrawLine2D(Canvas, CardX, LowerY0, CardX + InnerW, LowerY0, FLinearColor(0.28f, 0.34f, 0.38f, 0.65f), 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            FString::Printf(TEXT("pop %d/%d  |  UPGRADES: %d"), GM->GetTeamPopUsed(PC->PlayerTeam, true), GM->GetTeamPopCap(PC->PlayerTeam), T->ResearchedUpgrades.Num()), InnerW, FontBody),
            CardX, LowerY0 + 7.f * CS, FLinearColor(0.84f, 0.88f, 0.86f, 0.95f), FontBody);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas,
            TEXT("LMB Select  |  RMB Orders  |  Ctrl+0..9 Groups"), InnerW, FontSub),
            CardX, LowerY0 + 27.f * CS, FLinearColor(0.58f, 0.68f, 0.72f, 0.88f), FontSub);
    }

    // --- B. Bottom-Right AAA Visual Hierarchy Command Console ---
    RegisterPanelBlocker(CmdX, Y0, CmdW, ConsoleH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, CmdX, Y0, CmdW, ConsoleH,
        FLinearColor(0.035f, 0.05f, 0.068f, 0.95f), FLinearColor(0.34f, 0.40f, 0.44f, 0.88f),
        FLinearColor(0.86f, 0.70f, 0.28f, 0.95f), true);

    const float Pad = FMath::Max(5.f, 7.f * CS);
    const float Gap = FMath::Max(3.f, 4.5f * CS);

    // SECTION 1 (TOP ROW): BUILD / TRAIN — Gold/Olive Tactical Header + Icon-First Slots
    const bool bInTrainMode = (PC->GetPrimarySelectedBuilding() != nullptr);
    const FLinearColor BuildAccent(0.86f, 0.72f, 0.28f, 0.95f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bInTrainMode ? TEXT("PRODUCTION  //  TRAIN UNITS") : TEXT("CONSTRUCTION  //  BUILD STRUCTURES"),
        CmdX + Pad + 2.f, Y0 + 3.f * CS, BuildAccent, FMath::Clamp(0.60f * CS, 0.50f, 0.88f));

    const float Row1Y = Y0 + 15.f * CS;
    const float BtnH = FMath::Clamp(ConsoleH * 0.38f, 38.f, 86.f);

    if (AWW3Entity* Bld = PC->GetPrimarySelectedBuilding())
    {
        const int32 NumSlots = 8;
        const float BtnW = FMath::Max(44.f, (CmdW - Pad * 2.f - Gap * (NumSlots - 1)) / NumSlots);
        int32 BtnSlot = 0;
        for (int32 i = 0; i < Bld->Def.Produces.Num() && BtnSlot < NumSlots; ++i)
        {
            const FName UK = Bld->Def.Produces[i];
            if (!F->Units.Contains(UK)) continue;
            const FWW3EntityDef* U = F->Units.Find(UK);
            if (!U) continue;
            const bool bTechUnlocked = !TechSys || TechSys->IsEntityTechUnlocked(PC->PlayerTeam, U->TechTier);
            const FString Lbl = FormatCommandLabel(UK, U->Name);
            const int32 Cost = FMath::RoundToInt(U->CostFunds * F->CostMod);
            const FString Sub = FString::Printf(TEXT("$%d"), Cost);
            const FString LockTag = bTechUnlocked ? FString() : FString::Printf(TEXT("[T%d]"), FMath::Clamp(U->TechTier, 2, 3));
            const int32 UnitPopCost = GM->GetUnitPopCost(UK, U);
            const int32 TeamPopUsed = GM->GetTeamPopUsed(PC->PlayerTeam, true);
            const int32 TeamPopCap = GM->GetTeamPopCap(PC->PlayerTeam);
            const bool bPopOk = (TeamPopUsed + UnitPopCost <= TeamPopCap);
            const bool bCan = bTechUnlocked && bPopOk && (T->Funds >= Cost) && (U->Requires.IsNone() || GM->HasBuilding(PC->PlayerTeam, U->Requires));
            const float BX = CmdX + Pad + BtnSlot * (BtnW + Gap);
            UTexture2D* Ic = GetCmdIcon(UK, U->Category);
            const FString SlotHK = FString::Printf(TEXT("%d"), BtnSlot + 1);

            // Inspect selected structure's active training queue for this unit type (zero heap allocations)
            int32 QueuedCount = 0;
            bool bTrainingNow = false;
            float TrainProgress01 = 0.f;
            for (int32 qi = 0; qi < Bld->Queue.Num(); ++qi)
            {
                if (Bld->Queue[qi].UnitKey == UK)
                {
                    ++QueuedCount;
                    if (qi == 0)
                    {
                        bTrainingNow = true;
                        TrainProgress01 = 1.f - FMath::Clamp(Bld->Queue[0].Remaining / FMath::Max(0.1f, Bld->Queue[0].Total), 0.f, 1.f);
                    }
                }
            }

            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, false, bCan,
                bTechUnlocked ? F->Color : FLinearColor(0.92f, 0.36f, 0.24f), FString(), 0.f, Ic,
                FString(), FLinearColor::White, LockTag))
            {
                const float UnitCool = FMath::Max(0.15f, U->Weapon.CooldownSec);
                const float UnitDps = (U->bNoAttack || U->Weapon.Damage <= 0.f) ? 0.f : (U->Weapon.Damage / UnitCool);
                HoveredCmdTitle = FString::Printf(TEXT("TRAIN %s"), *U->Name.ToUpper());
                HoveredCmdCost = Cost;
                HoveredCmdPower = U->PowerDelta;
                HoveredCmdHotkey = SlotHK;
                HoveredCmdRole = ResolveTacticalRoleHint(*U);
                if (bTrainingNow)
                {
                    HoveredCmdDesc = FString::Printf(TEXT("TRAINING %.0f%% (x%d QUEUED)  |  POP %d  |  HP %.0f  |  DPS %.0f  |  Shift+Click queues x5"),
                        TrainProgress01 * 100.f, QueuedCount, UnitPopCost, U->HP, UnitDps);
                }
                else if (QueuedCount > 0)
                {
                    HoveredCmdDesc = FString::Printf(TEXT("QUEUED x%d  |  POP %d  |  HP %.0f  |  DPS %.0f  |  RNG %.0fm  |  Shift+Click queues x5"),
                        QueuedCount, UnitPopCost, U->HP, UnitDps, U->Weapon.Range);
                }
                else
                {
                    HoveredCmdDesc = FString::Printf(TEXT("POP %d  |  HP %.0f  |  DPS %.0f  |  RNG %.0fm  |  ARMOR %s  |  Shift+Click queues x5"),
                        UnitPopCost, U->HP, UnitDps, U->Weapon.Range, *U->Armor.ToString().ToUpper());
                }
                HoveredCmdIcon = Ic;
                HoveredCmdAccent = bTechUnlocked ? F->Color : FLinearColor(0.96f, 0.30f, 0.22f, 1.f);

                if (!bTechUnlocked)
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("REQUIRES TECH TIER %d  —  UNLOCK IN DOCTRINE [M]"), U->TechTier);
                    bHoveredCmdWarningCritical = true;
                }
                else if (!bPopOk)
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("POP CAP REACHED  —  %d/%d (NEED %d)"), TeamPopUsed, TeamPopCap, UnitPopCost);
                    bHoveredCmdWarningCritical = true;
                }
                else if (!U->Requires.IsNone() && !GM->HasBuilding(PC->PlayerTeam, U->Requires))
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("REQUIRES STRUCTURE: %s"), *U->Requires.ToString().ToUpper());
                    bHoveredCmdWarningCritical = true;
                }
                else if (T->Funds < Cost)
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("INSUFFICIENT FUNDS  —  NEED $%d MORE"), Cost - FMath::FloorToInt(T->Funds));
                    bHoveredCmdWarningCritical = true;
                }
                else if (T->HasLowPower())
                {
                    HoveredCmdReqWarning = TEXT("LOW POWER  —  TRAINING SPEED REDUCED (BUILD POWER GENERATOR)");
                    bHoveredCmdWarningCritical = false;
                }
            }
            if (QueuedCount > 0)
            {
                FWW3TacticalHUDHelper::DrawProductionQueueOverlay(
                    Canvas, BX, Row1Y, BtnW, BtnH,
                    QueuedCount, TrainProgress01, bTrainingNow, CS);
            }
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
            ++BtnSlot;
        }
    }
    else
    {
        const TArray<FName> Palette = PC->GetDozerBuildPalette();
        const int32 NumBuildSlots = FMath::Clamp(Palette.Num(), 8, 10);
        const float BtnW = FMath::Max(42.f, (CmdW - Pad * 2.f - Gap * (NumBuildSlots - 1)) / NumBuildSlots);
        for (int32 i = 0; i < FMath::Min(Palette.Num(), NumBuildSlots); ++i)
        {
            const FWW3EntityDef* D = F->Buildings.Find(Palette[i]);
            if (!D) continue;
            FString WhyNot;
            const bool bTechUnlocked = !TechSys || TechSys->IsEntityTechUnlocked(PC->PlayerTeam, D->TechTier);
            const bool bCan = bTechUnlocked && GM->CanBuild(PC->PlayerTeam, Palette[i], &WhyNot);
            if (!bTechUnlocked)
            {
                WhyNot = FString::Printf(TEXT("Requires Tech Tier %d"), D->TechTier);
            }
            const int32 Cost = FMath::RoundToInt(D->CostFunds * F->CostMod);
            const FString Lbl = FormatCommandLabel(Palette[i], D->Name);
            const FString Sub = FString::Printf(TEXT("$%d"), Cost);
            const FString LockTag = bTechUnlocked ? FString() : FString::Printf(TEXT("[T%d]"), FMath::Clamp(D->TechTier, 2, 3));
            const FString PwrBadge = (D->PowerDelta != 0) ? FString::Printf(TEXT("%+dP"), D->PowerDelta) : FString();
            const FLinearColor PwrCol = (D->PowerDelta > 0)
                ? FLinearColor(0.24f, 0.94f, 0.50f, 1.f)   // emerald for +Power
                : FLinearColor(0.98f, 0.42f, 0.36f, 1.f);  // coral for -Power
            const float BX = CmdX + Pad + i * (BtnW + Gap);
            UTexture2D* Ic = GetCmdIcon(Palette[i], EWW3Category::Building);
            const FString SlotHK = (i < 9) ? FString::Printf(TEXT("%d"), i + 1) : TEXT("0");

            // PowerDelta is now drawn cleanly on the reserved bottom metadata row alongside $Cost — NEVER overlapping the title!
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, PC->PendingBuildingKey == Palette[i], bCan,
                bTechUnlocked ? BuildAccent : FLinearColor(0.92f, 0.36f, 0.24f), FString(), 0.f, Ic,
                PwrBadge, PwrCol, LockTag))
            {
                HoveredCmdTitle = FString::Printf(TEXT("CONSTRUCT %s"), *D->Name.ToUpper());
                HoveredCmdCost = Cost;
                HoveredCmdPower = D->PowerDelta;
                HoveredCmdHotkey = SlotHK;
                HoveredCmdRole = ResolveTacticalRoleHint(*D);
                HoveredCmdDesc = FString::Printf(TEXT("HP %.0f  |  Build %.0fs  |  LMB ground to place (R rotates +45 deg)"), D->HP, D->BuildTimeSec);
                HoveredCmdIcon = Ic;
                HoveredCmdAccent = bCan ? BuildAccent : FLinearColor(0.96f, 0.30f, 0.22f, 1.f);

                const bool bWillBrownout = (D->PowerDelta < 0) && (T->PowerMade < (T->PowerUsed - D->PowerDelta));
                if (!bTechUnlocked)
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("REQUIRES TECH TIER %d  —  UNLOCK IN DOCTRINE [M]"), D->TechTier);
                    bHoveredCmdWarningCritical = true;
                }
                else if (T->Funds < Cost)
                {
                    HoveredCmdReqWarning = FString::Printf(TEXT("INSUFFICIENT FUNDS  —  NEED $%d MORE"), Cost - FMath::FloorToInt(T->Funds));
                    bHoveredCmdWarningCritical = true;
                }
                else if (!bCan && !WhyNot.IsEmpty())
                {
                    HoveredCmdReqWarning = WhyNot.ToUpper();
                    bHoveredCmdWarningCritical = true;
                }
                else if (T->HasLowPower() || bWillBrownout)
                {
                    HoveredCmdReqWarning = TEXT("LOW POWER  —  BUILD POWER PLANT TO PREVENT GRID BROWNOUT");
                    bHoveredCmdWarningCritical = false;
                }
            }
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
        }
    }

    // SECTION 2 (BOTTOM ROW): Distinctly Framed [UNIT STANCES] vs [GENERAL'S POWERS & TECH]
    const float Row2HdrY = Row1Y + BtnH + 4.f * CS;
    const float Row2Y = Row2HdrY + 11.f * CS;
    const float AbH = FMath::Max(32.f, (Y0 + ConsoleH) - Row2Y - Pad);
    const float GroupGap = FMath::RoundToFloat(12.f * CS);
    const float UsableW = CmdW - Pad * 2.f - GroupGap;
    const float StanceGroupW = UsableW * 0.42f;
    const float PowerGroupW  = UsableW - StanceGroupW;
    const float StanceX0 = CmdX + Pad;
    const float PowerX0  = StanceX0 + StanceGroupW + GroupGap;

    // Subtle colored tactical sub-group accent rails & labels
    const FLinearColor StanceRail(0.32f, 0.74f, 0.96f, 0.90f);
    const FLinearColor PowerRail(0.96f, 0.44f, 0.20f, 0.92f);
    const float HdrFont = FMath::Clamp(0.58f * CS, 0.46f, 0.84f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, StanceX0, Row2HdrY + 9.5f * CS, StanceX0 + StanceGroupW, Row2HdrY + 9.5f * CS, StanceRail, 1.5f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("UNIT STANCES"), StanceX0 + 2.f, Row2HdrY - 1.f, StanceRail, HdrFont);

    FWW3TacticalHUDHelper::DrawLine2D(Canvas, PowerX0, Row2HdrY + 9.5f * CS, PowerX0 + PowerGroupW, Row2HdrY + 9.5f * CS, PowerRail, 1.5f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("GENERAL'S POWERS & DOCTRINE"), PowerX0 + 2.f, Row2HdrY - 1.f, PowerRail, HdrFont);

    // Vertical divider bar between Stances and General's Powers
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, StanceX0 + StanceGroupW + GroupGap * 0.5f, Row2HdrY + 2.f, StanceX0 + StanceGroupW + GroupGap * 0.5f, Row2Y + AbH, FLinearColor(0.34f, 0.40f, 0.44f, 0.72f), 1.5f);

    auto DrawCmdSlot = [&](float X, float W, const FString& Hotkey, const FString& Label, const FString& Sub, bool bHi, bool bEn,
                           const FLinearColor& Acc, FName Act, FName IconKey, const FString& RoleHint, const FString& DescLine,
                           int32 Param = 0, float CdRatio = 0.f, int32 CostFunds = 0, const FString& ReqWarn = FString(), bool bWarnCrit = true,
                           float PowerCdFrac = 0.f, bool bPowerPulseReady = false)
    {
        UTexture2D* Ic = GetCmdIcon(IconKey);
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Label, Sub, X, Row2Y, W, AbH, MousePos, bHi, bEn, Acc, Hotkey, CdRatio, Ic,
                                                      FString(), FLinearColor(0.24f, 0.94f, 0.44f, 1.f), FString(), PowerCdFrac, bPowerPulseReady))
        {
            HoveredCmdTitle = Label;
            HoveredCmdHotkey = Hotkey;
            HoveredCmdCost = CostFunds;
            HoveredCmdPower = 0;
            HoveredCmdRole = RoleHint;
            HoveredCmdDesc = DescLine;
            HoveredCmdReqWarning = ReqWarn;
            bHoveredCmdWarningCritical = bWarnCrit;
            HoveredCmdAccent = Acc;
            HoveredCmdIcon = Ic;
        }
        RegisterClickRect(X, Row2Y, W, AbH, Act, Param);
    };

    const bool bHasSel = PC->Selected.Num() > 0 || (Router && Router->GetSelectedCount() > 0);
    const float StW = (StanceGroupW - Gap * 2.f) / 3.f;
    DrawCmdSlot(StanceX0 + 0.f * (StW + Gap), StW, TEXT("I"), TEXT("DIG IN"), TEXT("Cover"), false, bHasSel, FLinearColor(0.28f, 0.78f, 0.98f), TEXT("DigIn"), TEXT("digin"),
                TEXT("Defensive Fortification — -60% incoming damage & -85% suppression in dugout"),
                TEXT("Dug-in infantry hold position even during Ctrl+A army-wide moves."),
                0, 0.f, 0, bHasSel ? FString() : TEXT("SELECT INFANTRY SQUAD TO FORTIFY"), false);
    DrawCmdSlot(StanceX0 + 1.f * (StW + Gap), StW, TEXT("R"), TEXT("RETREAT"), TEXT("To HQ"), false, bHasSel, FLinearColor(0.95f, 0.62f, 0.22f), TEXT("Retreat"), TEXT("retreat"),
                TEXT("Emergency Extraction — +32% sprint speed back to Command HQ to save veterans"),
                TEXT("Breaks pin & withdraws damaged squads for reinforcement and resupply."),
                0, 0.f, 0, bHasSel ? FString() : TEXT("SELECT UNIT(S) TO WITHDRAW"), false);
    DrawCmdSlot(StanceX0 + 2.f * (StW + Gap), StW, TEXT("S/X"), TEXT("HOLD"), TEXT("Stop"), false, bHasSel, FLinearColor(0.64f, 0.74f, 0.80f), TEXT("Stop"), TEXT("hold"),
                TEXT("Fire Discipline — Halts movement immediately while engaging targets in range"),
                TEXT("Prevents units from chasing into ambushes or enemy defensive killzones."),
                0, 0.f, 0, bHasSel ? FString() : TEXT("SELECT UNIT(S) TO HOLD GROUND"), false);

    const float PwW = (PowerGroupW - Gap * 3.f) / 4.f;
    const float LeaderCdFrac = (T->LeaderAbilityCooldown > 0.f) ? FMath::Clamp(T->LeaderAbilityCooldown / 75.f, 0.f, 1.f) : 0.f;
    const FString LeaderWarn = T->bCommanderLost
        ? TEXT("FORCE COMMANDER KIA  —  LAST STAND PERMANENTLY LOST")
        : ((T->LeaderAbilityCooldown > 0.f)
            ? FString::Printf(TEXT("RECHARGING  —  READY IN %.0f SECONDS"), T->LeaderAbilityCooldown)
            : FString());
    DrawCmdSlot(PowerX0 + 0.f * (PwW + Gap), PwW, TEXT("E"), TEXT("LEADER"),
                T->bCommanderLost ? TEXT("KIA") : (T->LeaderAbilityCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->LeaderAbilityCooldown) : TEXT("READY")),
                false, bLeaderReady, FLinearColor(0.96f, 0.80f, 0.22f), TEXT("Leader"), TEXT("leader"),
                TEXT("Commander Rally Aura — Fearless morale surge + firepower boost across sector"),
                TEXT("Anchored on your Force Commander Hero unit or Command HQ."),
                0, 0.f, 0, LeaderWarn, T->bCommanderLost, LeaderCdFrac, bLeaderReady);

    const bool bBarrageReady = (T->GeneralPowerCooldown <= 0.f);
    const float BarrageCdFrac = (T->GeneralPowerCooldown > 0.f) ? FMath::Clamp(T->GeneralPowerCooldown / 70.f, 0.f, 1.f) : 0.f;
    const FString BarrageWarn = (T->GeneralPowerCooldown > 0.f)
        ? FString::Printf(TEXT("ARTILLERY RELOADING  —  READY IN %.0f SECONDS"), T->GeneralPowerCooldown)
        : FString();
    DrawCmdSlot(PowerX0 + 1.f * (PwW + Gap), PwW, TEXT("B"), TEXT("BARRAGE"), T->GeneralPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->GeneralPowerCooldown) : TEXT("READY"),
                PC->CommandMode == EWW3CommandMode::TargetGeneralPower, bBarrageReady, FLinearColor(0.98f, 0.44f, 0.16f), TEXT("GenPower"), TEXT("barrage"),
                TEXT("Off-Map Saturation Artillery — 8 heavy shells crush armor, defenses & bunkers"),
                TEXT("Activate then right-click target coordinates to call fire mission."),
                0, 0.f, 0, BarrageWarn, false, BarrageCdFrac, bBarrageReady);

    const bool bHasSilo = GM->HasBuilding(PC->PlayerTeam, TEXT("uplink"));
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    const float SWCharge01 = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const float SWRemSec = FMath::Max(0.f, (1.f - SWCharge01) * FMath::Max(1.f, F->Superweapon.ChargeSec));
    const float StrikeCdFrac = (bHasSilo && !bSWReady) ? FMath::Clamp(1.f - SWCharge01, 0.f, 1.f) : 0.f;
    const FString StrikeSub = bSWReady ? TEXT("LAUNCH") : (bHasSilo ? FString::Printf(TEXT("%.0fs"), SWRemSec) : TEXT("SILO"));
    const FString StrikeWarn = !bHasSilo
        ? TEXT("REQUIRES STRATEGIC MISSILE SILO [6]")
        : (!bSWReady ? FString::Printf(TEXT("CHARGING SUPERWEAPON  —  %.0f%% COMPLETE (%.0fs)"), SWCharge01 * 100.f, SWRemSec) : FString());
    DrawCmdSlot(PowerX0 + 2.f * (PwW + Gap), PwW, TEXT("F6"), TEXT("STRIKE"), StrikeSub,
                PC->CommandMode == EWW3CommandMode::TargetSuperweapon, bSWReady, FLinearColor(0.98f, 0.20f, 0.16f), TEXT("Superweapon"), TEXT("strike"),
                FString::Printf(TEXT("%s — Strategic Theater Superweapon Strike"), *F->Superweapon.Name),
                bHasSilo ? TEXT("Right-click anywhere on the battlefield to unleash devastating salvo.") : TEXT("Construct your faction Missile Silo to begin strategic strike charging."),
                0, 0.f, 0, StrikeWarn, !bHasSilo, StrikeCdFrac, bSWReady);

    // Next available faction doctrine upgrade (with full clean non-clipped name, e.g. "Mass Mobilize"!)
    bool bAddedUpg = false;
    for (int32 ui = 0; ui < F->Upgrades.Num(); ++ui)
    {
        if (!T->HasUpgrade(F->Upgrades[ui].Key))
        {
            const FWW3UpgradeDef& Upg = F->Upgrades[ui];
            const FString CleanUpgLbl = FormatCommandLabel(Upg.Key, Upg.Name);
            const bool bCanUpg = (T->Funds >= Upg.CostFunds);
            const FString UpgWarn = bCanUpg
                ? FString()
                : FString::Printf(TEXT("INSUFFICIENT FUNDS  —  NEED $%d MORE"), Upg.CostFunds - FMath::FloorToInt(T->Funds));
            DrawCmdSlot(PowerX0 + 3.f * (PwW + Gap), PwW, TEXT("UP"), CleanUpgLbl, FString::Printf(TEXT("$%d"), Upg.CostFunds), false, bCanUpg,
                        FLinearColor(0.48f, 0.78f, 1.f), TEXT("Upgrade"), TEXT("upgrade"),
                        FString::Printf(TEXT("Faction Doctrine — %s (+10%% Army Firepower & +8%% Max HP)"), *Upg.Name),
                        Upg.Description.Left(92), ui, 0.f, Upg.CostFunds, UpgWarn, true);
            bAddedUpg = true;
            break;
        }
    }
    if (!bAddedUpg)
    {
        DrawCmdSlot(PowerX0 + 3.f * (PwW + Gap), PwW, TEXT("OK"), TEXT("MAX TECH"), TEXT("Done"), true, false, FLinearColor(0.45f, 0.85f, 0.55f), TEXT("None"), TEXT("upgrade"),
                    TEXT("Full Doctrine Mastery — All faction military upgrades researched"),
                    TEXT("Your forces fight at peak upgraded combat efficiency across the theater."));
    }
}

void AWW3HUD::DrawHoverTooltip()
{
    if (!HoveredCmdTitle.IsEmpty())
    {
        FWW3CommandTooltipData Tip;
        Tip.Title = HoveredCmdTitle;
        Tip.Desc = HoveredCmdDesc;
        Tip.RoleHint = HoveredCmdRole;
        Tip.Hotkey = HoveredCmdHotkey;
        Tip.RequirementWarning = HoveredCmdReqWarning;
        Tip.CostFunds = HoveredCmdCost;
        Tip.PowerDelta = HoveredCmdPower;
        Tip.bWarningCritical = bHoveredCmdWarningCritical;
        Tip.AccentColor = HoveredCmdAccent;
        Tip.IconTex = IsTextureReadyForCanvas(HoveredCmdIcon.Get()) ? HoveredCmdIcon.Get() : nullptr;

        const float MinSafeX = ActiveLayout.MinimapRect.X + ActiveLayout.MinimapRect.Z + 8.f;
        const float CeilingY = FMath::Min(ActiveLayout.CommandCardRect.Y, FMath::Min(FloatingBarTopY, ControlGroupBarTopY));
        FWW3TacticalHUDHelper::DrawCommandBriefingTooltip(Canvas, Tip, ActiveLayout.CommandCardRect, CeilingY, MinSafeX, ActiveLayout.HudScale);
        return;
    }

    if (HoverTooltipTitle.IsEmpty()) return;
    const float S = FMath::Clamp(ActiveLayout.HudScale, 0.70f, 1.50f);
    const float TW = FMath::Min(440.f * S, Canvas->ClipX - 24.f);
    const float TH = 62.f * S;
    const float MinSafeX = ActiveLayout.MinimapRect.X + ActiveLayout.MinimapRect.Z + 8.f;
    const float TX = FMath::Clamp(Canvas->ClipX - TW - 14.f, MinSafeX, FMath::Max(MinSafeX, Canvas->ClipX - TW - 8.f));
    // Always positioned cleanly above both the Floating Tactical Bar and Control Group Pills (never overlapping pills!)
    const float SafeBarTop = FMath::Min(FloatingBarTopY, ControlGroupBarTopY);
    const float TY = FMath::Clamp(FMath::Min(Canvas->ClipY - 258.f, SafeBarTop - TH - 8.f), 8.f, Canvas->ClipY - TH - 8.f);

    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, TX, TY, TW, TH,
        FLinearColor(0.03f, 0.045f, 0.06f, 0.96f), FLinearColor(0.36f, 0.42f, 0.46f, 0.9f), HoverTooltipAccent, false);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, HoverTooltipTitle, TW - 20.f, 0.80f * S), TX + 10.f, TY + 6.f * S, HoverTooltipAccent, 0.80f * S);
    if (!HoverTooltipLine1.IsEmpty())
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, HoverTooltipLine1, TW - 20.f, 0.70f * S), TX + 10.f, TY + 25.f * S, FLinearColor(0.92f, 0.94f, 0.92f, 0.96f), 0.70f * S);
    if (!HoverTooltipLine2.IsEmpty())
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FWW3TacticalHUDHelper::TruncateToWidth(Canvas, HoverTooltipLine2, TW - 20.f, 0.66f * S), TX + 10.f, TY + 42.f * S, FLinearColor(0.68f, 0.78f, 0.82f, 0.90f), 0.66f * S);
}

void AWW3HUD::DrawSelectedOrderReticles()
{
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!PC || !Canvas || PC->Selected.Num() == 0) return;

    constexpr int32 MaxOrderLines = 12;
    const int32 TotalSel = PC->Selected.Num();
    const int32 Stride = (TotalSel > 64) ? FMath::Max(1, TotalSel / 32) : 1;
    const float PadMargin = 180.f;
    const float MaxX = Canvas->ClipX + PadMargin;
    const float MaxY = Canvas->ClipY + PadMargin;

    auto IsOnScreenish = [&](const FVector2D& P) -> bool
    {
        return P.X >= -PadMargin && P.X <= MaxX && P.Y >= -PadMargin && P.Y <= MaxY;
    };

    auto DrawDashedVector = [&](const FVector2D& S0, const FVector2D& S1, const FLinearColor& Col, float Thick)
    {
        const float SegLen = FVector2D::Distance(S0, S1);
        const int32 Steps = FMath::Clamp(FMath::FloorToInt(SegLen / 15.f), 1, 28);
        for (int32 s = 0; s < Steps; ++s)
        {
            const float T0 = static_cast<float>(s) / static_cast<float>(Steps);
            const float T1 = FMath::Min(1.f, (static_cast<float>(s) + 0.54f) / static_cast<float>(Steps));
            const FVector2D D0 = FMath::Lerp(S0, S1, T0);
            const FVector2D D1 = FMath::Lerp(S0, S1, T1);
            DrawLine(D0.X, D0.Y, D1.X, D1.Y, Col, Thick);
        }
    };

    auto DrawMoveChevron = [&](const FVector2D& S0, const FVector2D& S1, const FLinearColor& MainCol)
    {
        FVector2D Dir = (S1 - S0).GetSafeNormal();
        if (Dir.IsNearlyZero()) Dir = FVector2D(0.f, -1.f);
        const FVector2D Perp(-Dir.Y, Dir.X);
        const float WingBack = 7.f;
        const float WingHalf = 4.6f;
        const FVector2D LeftW  = S1 - Dir * WingBack + Perp * WingHalf;
        const FVector2D RightW = S1 - Dir * WingBack - Perp * WingHalf;
        DrawLine(LeftW.X, LeftW.Y, S1.X, S1.Y, MainCol, 1.55f);
        DrawLine(RightW.X, RightW.Y, S1.X, S1.Y, MainCol, 1.55f);

        // Secondary subtle trailing chevron + crisp waypoint center pip
        const FVector2D TrailTip = S1 - Dir * 4.5f;
        const FVector2D TrailL = TrailTip - Dir * 5.f + Perp * 3.2f;
        const FVector2D TrailR = TrailTip - Dir * 5.f - Perp * 3.2f;
        const FLinearColor TrailCol(MainCol.R, MainCol.G, MainCol.B, MainCol.A * 0.52f);
        DrawLine(TrailL.X, TrailL.Y, TrailTip.X, TrailTip.Y, TrailCol, 1.15f);
        DrawLine(TrailR.X, TrailR.Y, TrailTip.X, TrailTip.Y, TrailCol, 1.15f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, S1.X - 1.5f, S1.Y - 1.5f, 3.f, 3.f, MainCol);
    };

    auto DrawTargetCrosshairDiamond = [&](const FVector2D& C, float R, const FLinearColor& DiamondCol, const FLinearColor& TickCol)
    {
        DrawLine(C.X, C.Y - R, C.X + R, C.Y, DiamondCol, 1.55f);
        DrawLine(C.X + R, C.Y, C.X, C.Y + R, DiamondCol, 1.55f);
        DrawLine(C.X, C.Y + R, C.X - R, C.Y, DiamondCol, 1.55f);
        DrawLine(C.X - R, C.Y, C.X, C.Y - R, DiamondCol, 1.55f);

        const float InnerT = R * 0.72f;
        const float OuterT = R + 4.f;
        DrawLine(C.X, C.Y - InnerT, C.X, C.Y - OuterT, TickCol, 1.2f);
        DrawLine(C.X, C.Y + InnerT, C.X, C.Y + OuterT, TickCol, 1.2f);
        DrawLine(C.X - InnerT, C.Y, C.X - OuterT, C.Y, TickCol, 1.2f);
        DrawLine(C.X + InnerT, C.Y, C.X + OuterT, C.Y, TickCol, 1.2f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, C.X - 1.5f, C.Y - 1.5f, 3.f, 3.f, TickCol);
    };

    int32 DrawnLines = 0;
    for (int32 i = 0; i < TotalSel && DrawnLines < MaxOrderLines; i += Stride)
    {
        AWW3Entity* E = PC->Selected[i].Get();
        if (!E || !E->IsAlive() || E->IsBuilding() || E->Team != PC->PlayerTeam) continue;

        const FVector UnitGround = E->GetActorLocation();
        AWW3Entity* AttackTarget = E->GetAttackTarget();
        const bool bHostileTarget = (AttackTarget != nullptr && AttackTarget->IsAlive() && AttackTarget->Team != PC->PlayerTeam);

        if (bHostileTarget || E->bForceFireGround)
        {
            const FVector TargetGround = bHostileTarget ? AttackTarget->GetActorLocation() : E->ForceFireLocation;
            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(UnitGround, S0, true) &&
                PC->ProjectWorldLocationToScreen(TargetGround, S1, true) &&
                IsOnScreenish(S0) && IsOnScreenish(S1) &&
                FVector2D::DistSquared(S0, S1) >= 100.f)
            {
                const FLinearColor AtkVecCol(0.98f, 0.34f, 0.16f, 0.56f);
                const FLinearColor DiamondCol(1.0f, 0.38f, 0.18f, 0.88f);
                const FLinearColor TickCol(1.0f, 0.78f, 0.28f, 0.86f);
                DrawDashedVector(S0, S1, AtkVecCol, 1.35f);
                DrawTargetCrosshairDiamond(S1, 6.5f, DiamondCol, TickCol);
                ++DrawnLines;
            }
            continue;
        }

        // Waypoint chains with queued legs are rendered in DrawMarqueeAndMarkers() below (avoid double-drawing first leg)
        if (E->HasMoveOrder() && E->GetWaypointQueue().Num() == 0)
        {
            const FVector MoveGoal = E->GetMoveTarget();
            if (FVector::DistSquared2D(UnitGround, MoveGoal) < 8100.f) continue;

            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(UnitGround, S0, true) &&
                PC->ProjectWorldLocationToScreen(MoveGoal, S1, true) &&
                IsOnScreenish(S0) && IsOnScreenish(S1) &&
                FVector2D::DistSquared(S0, S1) >= 100.f)
            {
                if (E->IsAttackMoveOrder())
                {
                    const FLinearColor AtkMoveCol(0.98f, 0.42f, 0.18f, 0.52f);
                    DrawDashedVector(S0, S1, AtkMoveCol, 1.25f);
                    DrawTargetCrosshairDiamond(S1, 5.5f, FLinearColor(1.0f, 0.44f, 0.20f, 0.84f), FLinearColor(1.0f, 0.80f, 0.32f, 0.80f));
                }
                else
                {
                    const FLinearColor MoveVecCol(0.24f, 0.94f, 0.56f, 0.48f);
                    const FLinearColor ChevCol(0.36f, 1.0f, 0.64f, 0.84f);
                    DrawDashedVector(S0, S1, MoveVecCol, 1.25f);
                    DrawMoveChevron(S0, S1, ChevCol);
                }
                ++DrawnLines;
            }
        }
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
                const float OuterAlpha = FMath::Min(0.46f, 0.46f * Fade);
                const float InnerAlpha = FMath::Min(0.36f, 0.36f * Fade);
                const FLinearColor OuterCol = PC->bLastOrderAttack
                    ? FLinearColor(0.96f, 0.38f, 0.24f, OuterAlpha)
                    : FLinearColor(0.36f, 0.84f, 0.92f, OuterAlpha);
                const FLinearColor InnerCol = PC->bLastOrderAttack
                    ? FLinearColor(0.98f, 0.66f, 0.28f, InnerAlpha)
                    : FLinearColor(0.90f, 0.80f, 0.42f, InnerAlpha);

                const float ROuter = FMath::Lerp(7.f, 20.f, FMath::Pow(T, 0.62f));
                const float RInner = FMath::Lerp(3.5f, 9.5f, T);
                constexpr int32 Segs = 16;
                for (int32 i = 0; i < Segs; ++i)
                {
                    const float A0 = (2.f * PI * i) / Segs;
                    const float A1 = (2.f * PI * (i + 1)) / Segs;
                    const float C0 = FMath::Cos(A0), S0 = FMath::Sin(A0);
                    const float C1 = FMath::Cos(A1), S1 = FMath::Sin(A1);
                    DrawLine(S.X + C0 * ROuter, S.Y + S0 * ROuter, S.X + C1 * ROuter, S.Y + S1 * ROuter, OuterCol, 1.25f);
                    DrawLine(S.X + C0 * RInner, S.Y + S0 * RInner, S.X + C1 * RInner, S.Y + S1 * RInner, InnerCol, 1.0f);
                }
            }
        }
    }

    // 3D-projected dotted waypoint paths & diamond pips for every selected AWW3Entity's waypoint queue
    for (const TWeakObjectPtr<AWW3Entity>& WPtr : PC->Selected)
    {
        AWW3Entity* E = WPtr.Get();
        if (!E || !E->IsAlive() || E->IsBuilding()) continue;
        const TArray<FWW3UnifiedWaypoint>& Wps = E->GetWaypointQueue();
        if (Wps.Num() == 0) continue;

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

        FVector PrevWorld = E->GetActorLocation();
        if (E->HasMoveOrder())
        {
            const FVector ActiveGoal = E->GetMoveTarget();
            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(PrevWorld, S0, true) && PC->ProjectWorldLocationToScreen(ActiveGoal, S1, true))
            {
                const FLinearColor ActiveCol = E->IsAttackMoveOrder()
                    ? FLinearColor(0.96f, 0.34f, 0.24f, 0.72f)
                    : FLinearColor(0.30f, 0.92f, 0.54f, 0.68f);
                DrawDottedSeg(S0, S1, ActiveCol, 1.4f);
                DrawDiamondPip(S1, 4.5f, ActiveCol);
            }
            PrevWorld = ActiveGoal;
        }

        for (int32 wi = 0; wi < Wps.Num(); ++wi)
        {
            const FWW3UnifiedWaypoint& Wp = Wps[wi];
            FLinearColor WpCol(0.30f, 0.94f, 0.52f, 0.78f);
            if (Wp.OrderType == EWW3MassOrderType::AttackMove || Wp.OrderType == EWW3MassOrderType::AttackTarget)
            {
                WpCol = FLinearColor(0.98f, 0.28f, 0.22f, 0.82f);
            }
            else if (Wp.OrderType == EWW3MassOrderType::ForceFireGround)
            {
                WpCol = FLinearColor(1.0f, 0.56f, 0.14f, 0.85f);
            }
            else if (Wp.OrderType == EWW3MassOrderType::Guard)
            {
                WpCol = FLinearColor(0.28f, 0.88f, 0.98f, 0.80f);
            }

            FVector2D S0, S1;
            if (PC->ProjectWorldLocationToScreen(PrevWorld, S0, true) && PC->ProjectWorldLocationToScreen(Wp.WorldPos, S1, true))
            {
                DrawDottedSeg(S0, S1, WpCol, 1.5f);
                DrawDiamondPip(S1, 5.5f, WpCol);
                if (Wps.Num() > 1)
                {
                    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::FromInt(wi + 1), S1.X + 7.f, S1.Y - 7.f, WpCol, 0.62f);
                }
            }
            PrevWorld = Wp.WorldPos;
        }
    }

    if (PC->CommandMode == EWW3CommandMode::TargetSuperweapon || PC->CommandMode == EWW3CommandMode::TargetGeneralPower)
    {
        float MX = 0.f, MY = 0.f;
        if (PC->GetMousePosition(MX, MY))
        {
            const bool bSW = (PC->CommandMode == EWW3CommandMode::TargetSuperweapon);
            const FLinearColor Col = bSW ? FLinearColor(1.f, 0.22f, 0.12f, 0.98f) : FLinearColor(1.f, 0.65f, 0.14f, 0.98f);
            const float R = bSW ? 34.f : 24.f;
            DrawLine(MX - R, MY, MX + R, MY, Col, 2.f);
            DrawLine(MX, MY - R, MX, MY + R, Col, 2.f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bSW ? TEXT("RMB: LAUNCH SUPERWEAPON") : TEXT("RMB: CALL ARTILLERY BARRAGE"), MX + 36.f, MY - 8.f, Col, 0.88f);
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

                switch (CMode)
                {
                case EWW3CommandCursorMode::AttackMove:
                    Tag = TEXT("[ATTACK-MOVE]");
                    Col = FLinearColor(0.98f, 0.24f, 0.20f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::ForceFire:
                    Tag = TEXT("[FORCE-FIRE]");
                    Col = FLinearColor(1.0f, 0.56f, 0.14f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::Guard:
                    Tag = TEXT("[GUARD]");
                    Col = FLinearColor(0.24f, 0.90f, 1.0f, 0.96f);
                    bDrawCrosshair = true;
                    break;
                case EWW3CommandCursorMode::PlaceBuilding:
                    Tag = FString::Printf(TEXT("[BUILD ROT: %.0f°]"), PC->BuildGhostYawDeg);
                    Col = PC->bPlacementValid ? FLinearColor(0.24f, 0.96f, 0.44f, 0.96f) : FLinearColor(0.98f, 0.24f, 0.20f, 0.96f);
                    if (!PC->bPlacementValid && !PC->PlacementFailReason.IsEmpty())
                    {
                        SubTag = PC->PlacementFailReason;
                    }
                    break;
                case EWW3CommandCursorMode::WaypointAppend:
                    Tag = TEXT("[WAYPOINT +]");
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
                    const float TagW = FMath::Max(118.f, Tag.Len() * 7.8f + 14.f);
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

    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bWin ? TEXT("TACTICAL VICTORY") : TEXT("COMMAND DEFEATED"),
        BX + BW * 0.5f, BY + 16.f * S, Acc, 1.32f * S, true, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%s  VS  %s   |   %s   |   %02d:%02d"),
        PF ? *PF->Name.ToUpper() : TEXT("ALLIED"), EF ? *EF->Name.ToUpper() : TEXT("HOSTILE"), *MapTitle.ToUpper(), Mins, Secs),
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
    const float FootH = 44.f * S;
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
        float RY = ContY + 12.f * S;
        const float StepY = FMath::Clamp((ContH - 28.f * S) / 8.f, 20.f, 34.f);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("METRIC"), ColMetric, RY, Brass, RowFont);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PF ? *PF->Key.ToString() : TEXT("YOU"), ColPly, RY, FLinearColor(0.32f, 0.94f, 0.52f, 1.f), RowFont, false, true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EF ? *EF->Key.ToString() : TEXT("AI"), ColEne, RY, FLinearColor(0.98f, 0.36f, 0.30f, 1.f), RowFont, false, true);
        RY += StepY * 0.9f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, ColMetric, RY - 3.f, ContX + ContW - 14.f * S, RY - 3.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);

        auto DrawScoreRow = [&](const TCHAR* Name, const FString& V0, const FString& V1, const FLinearColor& C0 = FLinearColor(0.92f, 0.94f, 0.90f, 1.f))
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Name, ColMetric, RY, FLinearColor(0.78f, 0.84f, 0.86f, 0.95f), SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, V0, ColPly, RY, C0, RowFont, false, true);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, V1, ColEne, RY, FLinearColor(0.92f, 0.78f, 0.76f, 0.92f), RowFont, false, true);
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
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("OPERATIONAL TIMELINE & KEY MILESTONES"), ContX + 16.f * S, RY, Brass, RowFont);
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

        for (const FMilestone& M : Items)
        {
            FWW3TacticalHUDHelper::DrawRectFill(Canvas, ContX + 16.f * S, RY + 3.f, 4.f, StepY * 0.62f, M.Col);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, M.TimeTag, ContX + 26.f * S, RY, M.Col, SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, M.Desc, ContX + 104.f * S, RY, FLinearColor(0.90f, 0.92f, 0.90f, 0.96f), SubFont);
            RY += StepY;
        }
    }
    else if (VictoryTabIdx == 2)
    {
        // TAB 2: TACTICAL AWARDS & MEDALS EARNED
        float RY = ContY + 12.f * S;
        const float StepY = FMath::Clamp((ContH - 24.f * S) / 7.f, 22.f, 36.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TACTICAL COMMENDATIONS & CAMPAIGN MEDALS"), ContX + 16.f * S, RY, Brass, RowFont);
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
        for (int32 ai = 0; ai < ShowAwards; ++ai)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("* %s"), *Earned[ai].Key), ContX + 18.f * S, RY, FLinearColor(0.98f, 0.86f, 0.34f, 1.f), SubFont);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Earned[ai].Value, ContX + 196.f * S, RY, FLinearColor(0.84f, 0.88f, 0.86f, 0.95f), SubFont);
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
        if (CurMap && !CurMap->Id.IsNone())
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

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("FINAL THEATER CONTROL"), InfoX, IY, Brass, RowFont); IY += 26.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("THEATER: %s"), *MapTitle.Left(22).ToUpper()), InfoX, IY, FLinearColor(0.92f, 0.94f, 0.90f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SECTORS: %d ALLIED | %d HOSTILE (%d TOT)"), PlyCaps, EneCaps, TotCaps), InfoX, IY, FLinearColor(0.42f, 0.92f, 0.62f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("TOWNS: %d ALLIED | %d HOSTILE (%d TOT)"), PlyTowns, EneTowns, TotTowns), InfoX, IY, FLinearColor(0.98f, 0.86f, 0.36f, 1.f), SubFont); IY += 22.f * S;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SURVIVING FORCES: %d ALLIED | %d HOSTILE"), GM->CountUnits(PC->PlayerTeam), GM->CountUnits(1 - PC->PlayerTeam)), InfoX, IY, FLinearColor(0.76f, 0.86f, 0.92f, 1.f), SubFont);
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
