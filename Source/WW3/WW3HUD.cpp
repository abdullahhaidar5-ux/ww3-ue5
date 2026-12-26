#include "WW3HUD.h"
#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3PlayerController.h"
#include "WW3Entity.h"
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
#include "GameFramework/GameUserSettings.h"

AWW3HUD::AWW3HUD()
{
    ClickRects.Reserve(128);
    PanelBlockerRects.Reserve(32);
    CachedMinimapBlips.Reserve(1024);
    CachedMassSnap.Reserve(1024);
    CachedMinimapPings.Reserve(16);
    CachedEncyItems.Reserve(64);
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
        WorldMapTex = GM->ResolveTexture(TEXT("/Game/ImportedFromBrowser/Textures/menu_world"));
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

UTexture2D* AWW3HUD::GetRootedCommandIcon(AWW3GameMode* GM, FName Key, EWW3Category Cat)
{
    if (!GM) return nullptr;

    static const FName NAME_hq(TEXT("hq"));
    static const FName NAME_barracks(TEXT("barracks"));
    static const FName NAME_tunnel(TEXT("tunnel"));
    static const FName NAME_fort(TEXT("fort"));
    static const FName NAME_gen(TEXT("gen"));
    static const FName NAME_factory(TEXT("factory"));
    static const FName NAME_airfield(TEXT("airfield"));
    static const FName NAME_turret(TEXT("turret"));
    static const FName NAME_sam(TEXT("sam"));
    static const FName NAME_coast(TEXT("coast"));
    static const FName NAME_aa(TEXT("aa"));
    static const FName NAME_econ(TEXT("econ"));
    static const FName NAME_uplink(TEXT("uplink"));
    static const FName NAME_radio(TEXT("radio"));
    static const FName NAME_shipyard(TEXT("shipyard"));
    static const FName NAME_depot(TEXT("depot"));
    static const FName NAME_digin(TEXT("digin"));
    static const FName NAME_retreat(TEXT("retreat"));
    static const FName NAME_hold(TEXT("hold"));
    static const FName NAME_stop(TEXT("stop"));
    static const FName NAME_leader(TEXT("leader"));
    static const FName NAME_hero(TEXT("hero"));
    static const FName NAME_cleric(TEXT("cleric"));
    static const FName NAME_barrage(TEXT("barrage"));
    static const FName NAME_genpower(TEXT("genpower"));
    static const FName NAME_strike(TEXT("strike"));
    static const FName NAME_superweapon(TEXT("superweapon"));
    static const FName NAME_upgrade(TEXT("upgrade"));
    static const FName NAME_dozer(TEXT("dozer"));
    static const FName NAME_harv(TEXT("harv"));
    static const FName NAME_at(TEXT("at"));
    static const FName NAME_arty(TEXT("arty"));
    static const FName NAME_heli(TEXT("heli"));
    static const FName NAME_jet(TEXT("jet"));
    static const FName NAME_tank(TEXT("tank"));
    static const FName NAME_inf(TEXT("inf"));

    FName Suffix = NAME_barracks;
    if (Key == NAME_hq) Suffix = NAME_hq;
    else if (Key == NAME_barracks || Key == NAME_tunnel || Key == NAME_fort) Suffix = NAME_barracks;
    else if (Key == NAME_gen) Suffix = NAME_gen;
    else if (Key == NAME_factory) Suffix = NAME_factory;
    else if (Key == NAME_airfield) Suffix = NAME_airfield;
    else if (Key == NAME_turret) Suffix = NAME_turret;
    else if (Key == NAME_sam || Key == NAME_coast || Key == NAME_aa) Suffix = NAME_sam;
    else if (Key == NAME_econ) Suffix = NAME_econ;
    else if (Key == NAME_uplink || Key == NAME_radio) Suffix = NAME_uplink;
    else if (Key == NAME_shipyard) Suffix = NAME_shipyard;
    else if (Key == NAME_depot) Suffix = NAME_depot;
    else if (Key == NAME_digin) Suffix = NAME_digin;
    else if (Key == NAME_retreat) Suffix = NAME_retreat;
    else if (Key == NAME_hold || Key == NAME_stop) Suffix = NAME_hold;
    else if (Key == NAME_leader || Key == NAME_hero || Key == NAME_cleric) Suffix = NAME_leader;
    else if (Key == NAME_barrage || Key == NAME_genpower) Suffix = NAME_barrage;
    else if (Key == NAME_strike || Key == NAME_superweapon) Suffix = NAME_strike;
    else if (Key == NAME_upgrade) Suffix = NAME_upgrade;
    else if (Key == NAME_dozer) Suffix = NAME_dozer;
    else if (Key == NAME_harv) Suffix = NAME_harv;
    else if (Key == NAME_at) Suffix = NAME_at;
    else if (Key == NAME_arty) Suffix = NAME_arty;
    else if (Key == NAME_heli) Suffix = NAME_heli;
    else if (Key == NAME_jet) Suffix = NAME_jet;
    else if (Key == NAME_tank || Cat == EWW3Category::Vehicle) Suffix = NAME_tank;
    else if (Cat == EWW3Category::Infantry) Suffix = NAME_inf;
    else if (Cat == EWW3Category::Aircraft) Suffix = NAME_jet;
    else if (Cat == EWW3Category::Naval) Suffix = NAME_shipyard;

    if (const TObjectPtr<UTexture2D>* Found = CachedCommandIcons.Find(Suffix))
    {
        UTexture2D* Tex = Found->Get();
        if (IsValid(Tex))
        {
            return IsTextureReadyForCanvas(Tex) ? Tex : nullptr;
        }
        CachedCommandIcons.Remove(Suffix);
    }
    if (MissingCommandIconKeys.Contains(Suffix))
    {
        return nullptr;
    }

    UTexture2D* Resolved = GM->ResolveTexture(FString::Printf(TEXT("/Game/UI/Icons/T_Cmd_%s"), *Suffix.ToString()));
    if (IsValid(Resolved))
    {
        CachedCommandIcons.Add(Suffix, Resolved);
        return IsTextureReadyForCanvas(Resolved) ? Resolved : nullptr;
    }
    MissingCommandIconKeys.Add(Suffix);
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
    FloatingBarTopY = Canvas->ClipY - 190.f;
    TopCenterBannerY = 58.f;
    Minimap.ComputeRect(Canvas->ClipX, Canvas->ClipY);

    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());

    const bool bWantMenu = (GM && GM->bInMainMenu);
    SyncCommonMenuVisibility(bWantMenu);
    if (bWantMenu)
    {
        // CommonUI overlay handles 1:1 browser menu tree over the live 3D battlefield diorama
        if (!CommonMenuWidget)
        {
            DrawMainMenuOverlay();
        }
        return;
    }

    if (PC && PC->bPhotoMode)
    {
        DrawVisionAndCameraOverlays();
        return;
    }

    if (PC && PC->bShowSupplyOverlay) DrawSupplyLineOverlay();
    DrawCapturableBadges();
    DrawTownBadges();
    DrawUnitBars();
    DrawFloatingCombatTexts();
    DrawTeamPingsAndStrokes();
    DrawMarqueeAndMarkers();
    DrawTopBar();
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange) DrawTestRangeConsole();
    DrawVisionAndCameraOverlays();
    DrawTacticalMinimap();
    DrawTacticalAlertFeed();
    DrawFloatingTacticalBar();
    DrawBottomConsole();
    if (GM && GM->MatchMode == EWW3MatchMode::Tutorial) DrawTutorialOverlay();
    DrawStatusToast();
    if (PC && PC->bShowDoctrinePanel) DrawDoctrinePanel();
    if (PC && PC->bShowAutoBuildPanel) DrawAutoBuildPanel();
    if (PC && PC->bShowEncyclopediaPanel) DrawEncyclopediaPanel();
    if (PC && PC->bShowMedalsProfilePanel) DrawMedalsProfilePanel();
    if (GM && GM->bMapEditorActive) DrawMapEditorOverlay();
    DrawHoverTooltip();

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
            else if (R.Action == TEXT("SoundtrackVideo")) { if (Aud) Aud->ToggleYouTubeVideoOverlay(); }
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

        const FVector Anchor(E->GetActorLocation().X, E->GetActorLocation().Y, E->GetTopZ() + 34.f);
        const FVector Proj = Project(Anchor);
        if (Proj.Z <= 0.f || Proj.X < -60.f || Proj.X > Canvas->ClipX + 60.f || Proj.Y < 64.f || Proj.Y > Canvas->ClipY - 145.f) continue;

        const bool bFriendly = (E->Team == PC->PlayerTeam);
        const float BW = E->IsBuilding() ? 60.f : (E->Def.Category == EWW3Category::Vehicle ? 48.f : 40.f);
        const float HpH = 4.5f, MorH = 2.5f;
        const float X0 = Proj.X - BW * 0.5f;
        const float Y0 = Proj.Y - 12.f;

        // Compact CoH3 unit class emblem pip on left of bar
        const FLinearColor TeamCol = bFriendly
            ? (E->Def.bLeader ? FLinearColor(1.f, 0.84f, 0.22f, 0.98f) : FLinearColor(0.24f, 0.86f, 0.44f, 0.98f))
            : FLinearColor(0.95f, 0.26f, 0.20f, 0.98f);
        FString Badge = TEXT("I");
        if (E->Def.bLeader) Badge = TEXT("H");
        else if (E->IsBuilding()) Badge = TEXT("B");
        else if (E->Def.Category == EWW3Category::Vehicle) Badge = TEXT("A");
        else if (E->Def.Category == EWW3Category::Aircraft) Badge = TEXT("F");

        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 13.f, Y0 - 1.f, 12.f, 12.f, FLinearColor(0.03f, 0.04f, 0.05f, 0.92f));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 12.f, Y0, 10.f, 10.f, TeamCol);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Badge, X0 - 7.f, Y0 - 2.f, FLinearColor(0.03f, 0.03f, 0.04f, 1.f), 0.62f, false, true);

        // Dark tactical backing frame
        const float TotalH = HpH + MorH + (E->MaxAmmo > 0.f && !E->IsBuilding() ? 5.f : 2.f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X0 - 1.f, Y0 - 1.f, BW + 2.f, TotalH + 2.f, FLinearColor(0.03f, 0.04f, 0.05f, 0.88f));

        // Segmented Health bar (4 segments for infantry squads!)
        const float HpR = E->GetHealthRatio();
        const FLinearColor HpCol = bFriendly
            ? (HpR > 0.55f ? FLinearColor(0.22f, 0.90f, 0.36f, 0.98f)
                : (HpR > 0.28f ? FLinearColor(0.96f, 0.78f, 0.16f, 0.98f) : FLinearColor(0.96f, 0.20f, 0.14f, 0.98f)))
            : FLinearColor(0.95f, 0.26f, 0.20f, 0.98f);
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, X0, Y0, BW, HpH, HpR, HpCol, FLinearColor(0.10f, 0.11f, 0.12f, 0.9f),
            (E->Def.Category == EWW3Category::Infantry && !E->Def.bLeader) ? 4 : 0);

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

        // Cover Shield & Veterancy Stars
        if (E->CurrentCover != EWW3CoverLevel::None)
        {
            FWW3TacticalHUDHelper::DrawCoverBadge(Canvas, X0 - 21.f, Y0 - 1.f, E->CurrentCover);
        }
        if (E->VetRank > 0)
        {
            FWW3TacticalHUDHelper::DrawVetStars(Canvas, X0 + BW + 3.f, Y0, E->VetRank);
        }

        const EWW3SuppressionState SupSt = E->GetSuppressionState();
        if (SupSt != EWW3SuppressionState::None)
        {
            FWW3TacticalHUDHelper::DrawSuppressionBadge(Canvas, Proj.X, Y0 - 16.f, SupSt);
        }

        if (E->bSelected)
        {
            FWW3TacticalHUDHelper::DrawLine2D(Canvas, X0 - 13.f, Y0 + TotalH + 2.f, X0 + BW + 1.f, Y0 + TotalH + 2.f, FLinearColor(0.96f, 0.86f, 0.36f, 0.96f), 1.6f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, E->Def.Name, Proj.X, Y0 - (SupSt != EWW3SuppressionState::None ? 29.f : 15.f), FLinearColor(0.98f, 0.96f, 0.88f, 1.f), 0.68f, false, true);
        }
    }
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

    const float VW = Canvas->ClipX;
    // Top-Left/Center Strategic Warbar: leaves a clean, unobstructed 410px top-right zone at all resolutions >= 1280px!
    const float BarW = FMath::Clamp(VW - 430.f, 640.f, 940.f);
    const float BarH = 60.f;
    const float X0 = 10.f;
    const float Y0 = 6.f;
    TopCenterBannerY = FMath::Max(TopCenterBannerY, Y0 + BarH + 6.f);

    RegisterPanelBlocker(X0, Y0, BarW, BarH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, X0, Y0, BarW, BarH,
        FLinearColor(0.04f, 0.055f, 0.07f, 0.93f), FLinearColor(0.32f, 0.38f, 0.42f, 0.85f),
        FLinearColor(0.84f, 0.68f, 0.26f, 0.95f), true);

    // Left Wing: Commander Portrait + Nation + Economy (Funds / Power / Morale) + Tech/GP/Towns
    UTexture2D* PlyPort = GetRootedPortraitTexture(GM, F->Key, F->PortraitTextureKey);
    FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, IsTextureReadyForCanvas(PlyPort) ? PlyPort : nullptr, X0 + 6.f, Y0 + 9.f, 42.f, 42.f, F->Color);

    const float LX = X0 + 54.f;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, F->Name.Left(26).ToUpper(), LX, Y0 + 4.f, FLinearColor(0.96f, 0.94f, 0.86f, 1.f), 0.72f);

    const FString FundsStr = FString::Printf(TEXT("$%d (+%.0f/s)"), FMath::FloorToInt(T->Funds), T->LastIncomePerSec);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FundsStr, LX, Y0 + 21.f, FLinearColor(0.98f, 0.86f, 0.34f, 1.f), 0.74f);

    const FLinearColor PowCol = T->HasLowPower() ? FLinearColor(0.98f, 0.26f, 0.20f, 1.f) : FLinearColor(0.36f, 0.84f, 0.98f, 1.f);
    const FString PowStr = FString::Printf(TEXT("PWR %d/%d%s"), T->PowerMade, T->PowerUsed, T->HasLowPower() ? TEXT("!") : TEXT(""));
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PowStr, LX + 114.f, Y0 + 21.f, PowCol, 0.70f);

    const FString MorStr = FString::Printf(TEXT("MOR %.0f%%"), T->Morale);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, MorStr, LX + 196.f, Y0 + 21.f, FLinearColor(0.42f, 0.92f, 0.56f, 1.f), 0.70f);

    const UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    const int32 CurTechTier = TechSys ? TechSys->GetTeamTechTier(PC->PlayerTeam) : (T->bTechTotalWar ? 3 : ((T->bTechHeavyGround || T->bTechAirFire) ? 2 : 1));
    const int32 CurGP = TechSys ? TechSys->GetGeneralPoints(PC->PlayerTeam) : T->GeneralPoints;
    const int32 TownsOwned = TownSys ? TownSys->GetTeamTownCount(PC->PlayerTeam) : 0;
    const int32 TownsTotal = TownSys ? TownSys->GetTowns().Num() : 0;
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("T%d | GP:%d | TOWNS:%d/%d"), CurTechTier, CurGP, TownsOwned, TownsTotal),
        LX, Y0 + 39.f, FLinearColor(0.54f, 0.88f, 0.98f, 1.f), 0.68f);

    // Center Plaque: CoH3 Strategic Sector Ticket Bar + Match Timer + Weather/Map
    const float CX = X0 + BarW * 0.54f;
    const int32 PlyCaps = Terr ? Terr->CountCapturablesOwned(PC->PlayerTeam) : 0;
    const int32 EneCaps = Terr ? Terr->CountCapturablesOwned(1 - PC->PlayerTeam) : 0;
    const int32 TotCaps = FMath::Max(1, Terr ? Terr->GetCapturables().Num() : 7);

    const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
    const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
    const FString MapName = GM->GetCurrentMap() ? GM->GetCurrentMap()->Name : TEXT("Skirmish");
    const FString ModeStr = (GM->MatchMode == EWW3MatchMode::TestRange) ? TEXT("SANDBOX") : FString::Printf(TEXT("%02d:%02d"), Mins, Secs);

    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%s | %s | %s (%s)"), *MapName.Left(22).ToUpper(), *ModeStr, *GM->GetTimeOfDayString(), *GM->CurrentWeather.Name),
        CX, Y0 + 7.f, FLinearColor(0.86f, 0.88f, 0.84f, 0.95f), 0.64f, false, true);

    // CoH3 Segmented Sector Control Bar (Player Green | Neutral Brass | Enemy Crimson)
    const float SecBarW = FMath::Clamp(BarW * 0.19f, 118.f, 176.f), SecBarH = 10.f;
    const float SecX = CX - SecBarW * 0.5f, SecY = Y0 + 31.f;
    const float SegW = SecBarW / static_cast<float>(TotCaps);
    for (int32 s = 0; s < TotCaps; ++s)
    {
        FLinearColor C(0.28f, 0.30f, 0.30f, 0.90f);
        if (s < PlyCaps) C = FLinearColor(0.22f, 0.90f, 0.42f, 0.98f);
        else if (s >= TotCaps - EneCaps) C = FLinearColor(0.94f, 0.26f, 0.22f, 0.98f);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, SecX + s * SegW + 1.f, SecY, SegW - 2.f, SecBarH, C);
    }
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%d"), PlyCaps), SecX - 13.f, SecY - 3.f, FLinearColor(0.32f, 0.96f, 0.50f, 1.f), 0.74f, false, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%d"), EneCaps), SecX + SecBarW + 13.f, SecY - 3.f, FLinearColor(0.98f, 0.34f, 0.28f, 1.f), 0.74f, false, true);

    // Right Wing: Superweapon Status + Enemy Badge + Kills/Losses + MENU button
    const float MenuW = 74.f;
    const float MenuX = X0 + BarW - MenuW - 6.f;
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MENU"), TEXT("Pause"), MenuX, Y0 + 8.f, MenuW, 44.f, MousePos, false, true, FLinearColor(0.86f, 0.68f, 0.24f), TEXT("ESC"));
    RegisterClickRect(MenuX, Y0 + 8.f, MenuW, 44.f, TEXT("MenuToggle"));

    const float SWW = 148.f;
    const float SWX = MenuX - SWW - 10.f;
    const float SWPct = GM->SuperweaponChargeRatio(PC->PlayerTeam);
    const bool bSWReady = GM->CanFireSuperweapon(PC->PlayerTeam);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("K %d | L %d | VS %s"), T->Kills, T->Losses, EF ? *EF->Key.ToString() : TEXT("AI")),
        SWX, Y0 + 7.f, FLinearColor(0.76f, 0.84f, 0.88f, 0.95f), 0.66f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bSWReady ? TEXT("STRIKE READY [F6]") : FString::Printf(TEXT("STRIKE: %.0f%%"), SWPct * 100.f),
        SWX, Y0 + 24.f, bSWReady ? FLinearColor(1.f, 0.84f, 0.22f, 1.f) : FLinearColor(0.68f, 0.76f, 0.80f, 0.92f), 0.66f);
    FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, SWX, Y0 + 42.f, SWW, 5.f, SWPct,
        bSWReady ? FLinearColor(1.f, 0.34f, 0.16f, 1.f) : FLinearColor(0.86f, 0.68f, 0.24f, 0.95f),
        FLinearColor(0.08f, 0.09f, 0.11f, 0.9f), 6);
}

void AWW3HUD::DrawStatusToast()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || !Canvas) return;
    if (PC->StatusMessageTimer <= 0.f || PC->StatusMessage.IsEmpty()) return;

    const float VW = Canvas->ClipX;
    const float BarW = FMath::Clamp(VW - 430.f, 640.f, 940.f);
    const float X0 = 10.f;
    const float ToastH = 24.f;
    float MaxToastW = FMath::Clamp(BarW - 20.f, 240.f, 540.f);
    float WBox = 0.f;
    float XBox = 0.f;

    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        // Keep Status Toast strictly right of left Test Range Lab (X=14..300) and left of Top-Right Strip (VW-410)
        const float SafeLeft = 310.f;
        const float SafeRight = FMath::Max(SafeLeft + 240.f, VW - 420.f);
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
        B.Color = (E->Team == PC->PlayerTeam)
            ? (E->Def.bLeader ? FLinearColor(1.f, 0.88f, 0.22f) : FLinearColor(0.24f, 0.96f, 0.44f))
            : FLinearColor(0.96f, 0.26f, 0.20f);
        B.bBuilding = E->IsBuilding();
        B.bHero = E->Def.bLeader;
        B.SizePx = (E->Def.Category == EWW3Category::Vehicle) ? 4.2f : 3.0f;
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
            B.Color = (U.TeamId == PC->PlayerTeam) ? FLinearColor(0.26f, 0.96f, 0.48f) : FLinearColor(0.96f, 0.28f, 0.22f);
            B.bBuilding = false;
            B.bHero = false;
            B.SizePx = (U.UnitClass == EWW3MassUnitClass::HeavyArmor) ? 3.5f : 2.2f;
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

    CachedMinimapPings.Reset();
    for (const FWW3TacticalAlert& A : GM->TacticalAlerts)
    {
        if (A.TimeRemaining > A.TotalTime - 4.5f)
        {
            FWW3MinimapPing Pg;
            Pg.WorldLoc = A.WorldLoc;
            Pg.Color = A.Accent;
            Pg.Phase01 = FMath::Fmod(GM->MatchTime * 1.35f, 1.f);
            CachedMinimapPings.Add(Pg);
        }
    }

    const FWW3MapDef* CurMap = GM->GetCurrentMap();
    const FWW3TheaterTerrainProfile TheaterProfile = CurMap
        ? FWW3TheaterTerrainProfile::ResolveForMap(CurMap->Id, CurMap->Theme, CurMap->bHasWater)
        : FWW3TheaterTerrainProfile::ResolveForMap(NAME_None, NAME_None, true);
    UTexture2D* ReadyMinimapTex = GetRootedMinimapTexture(GM, TheaterProfile.MinimapTexturePath);
    Minimap.Draw(Canvas, PC->PlayerTeam, PC->GetCameraFocusWorld(), PC->GetCurrentArmLength(), Terr, FoW,
        CachedMinimapBlips, CachedMinimapPings,
        IsTextureReadyForCanvas(ReadyMinimapTex) ? ReadyMinimapTex : nullptr,
        PC->GetCameraYaw());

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

    // Micro tactical radar controls right on the minimap header bar ([DZR] [HQ] [SUP] [N])
    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float BtnY = Minimap.RectPos.Y - 20.f;
    const float BtnH = 16.f;
    float BX = Minimap.RectPos.X + Minimap.RectSize.X - 125.f;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DZR"), TEXT(""), BX, BtnY, 32.f, BtnH, MousePos, false, true, FLinearColor(0.32f, 0.86f, 0.98f)))
    {
        HoverTooltipTitle = TEXT("IDLE DOZER"); HoverTooltipLine1 = TEXT("Select & jump camera to your Construction Vehicle.");
    }
    RegisterClickRect(BX, BtnY, 32.f, BtnH, TEXT("IdleDozer")); BX += 35.f;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("HQ"), TEXT(""), BX, BtnY, 28.f, BtnH, MousePos, false, true, FLinearColor(0.32f, 0.86f, 0.48f)))
    {
        HoverTooltipTitle = TEXT("JUMP TO HQ [H]"); HoverTooltipLine1 = TEXT("Center tactical camera on your Command Headquarters.");
    }
    RegisterClickRect(BX, BtnY, 28.f, BtnH, TEXT("JumpHQ")); BX += 31.f;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SUP"), TEXT(""), BX, BtnY, 32.f, BtnH, MousePos, PC->bShowSupplyOverlay, true, FLinearColor(0.28f, 0.88f, 0.52f)))
    {
        HoverTooltipTitle = TEXT("SUPPLY LINES [L]"); HoverTooltipLine1 = TEXT("Toggle 3D battlefield supply corridor & crater overlay.");
    }
    RegisterClickRect(BX, BtnY, 32.f, BtnH, TEXT("Supply")); BX += 35.f;

    if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("N"), TEXT(""), BX, BtnY, 22.f, BtnH, MousePos, false, true, FLinearColor(0.78f, 0.72f, 0.48f)))
    {
        HoverTooltipTitle = TEXT("RESET CAMERA [HOME]"); HoverTooltipLine1 = TEXT("Align battlefield camera back to North-Up.");
    }
    RegisterClickRect(BX, BtnY, 22.f, BtnH, TEXT("NorthCam"));
}

void AWW3HUD::DrawTacticalAlertFeed()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || GM->TacticalAlerts.Num() == 0) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    float FeedW = FMath::Max(Minimap.RectSize.X + 24.f, 236.f);
    const float ItemH = 34.f;
    float X = Minimap.RectPos.X - 4.f;
    float Y = Minimap.RectPos.Y - 30.f - ItemH;

    // When Test Range Lab is open on the left (X=14..300), shift Alert Feed cleanly to the right of Test Range Lab
    // above the Unit Inspector so 720p/1080p never collide with the Lab or Minimap!
    if (GM->MatchMode == EWW3MatchMode::TestRange)
    {
        const float LeftEdge = Minimap.RectPos.X + Minimap.RectSize.X + 14.f;
        const float AvailW = FMath::Max(540.f, Canvas->ClipX - LeftEdge - 14.f);
        const float InspW = FMath::Clamp(AvailW * 0.31f, 256.f, 355.f);
        X = 308.f;
        FeedW = FMath::Min(FeedW, FMath::Max(180.f, (LeftEdge + InspW) - X));
        Y = (Canvas->ClipY - 168.f) - ItemH;
    }

    const int32 ShowN = FMath::Min(GM->TacticalAlerts.Num(), 4);
    for (int32 i = 0; i < ShowN; ++i)
    {
        const FWW3TacticalAlert& A = GM->TacticalAlerts[i];
        const float Alpha = FMath::Clamp(A.TimeRemaining / 1.5f, 0.f, 1.f);
        const bool bHover = (MousePos.X >= X && MousePos.X <= X + FeedW && MousePos.Y >= Y && MousePos.Y <= Y + ItemH);

        RegisterPanelBlocker(X, Y, FeedW, ItemH);
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, FeedW, ItemH, FLinearColor(0.04f, 0.055f, 0.07f, (bHover ? 0.95f : 0.84f) * Alpha));
        FWW3TacticalHUDHelper::DrawRectFill(Canvas, X, Y, 3.5f, ItemH, FLinearColor(A.Accent.R, A.Accent.G, A.Accent.B, Alpha));
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, A.Title, X + 9.f, Y + 3.f, FLinearColor(A.Accent.R, A.Accent.G, A.Accent.B, Alpha), 0.72f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, A.Detail + TEXT("  [CLICK]"), X + 9.f, Y + 17.f, FLinearColor(0.84f, 0.88f, 0.86f, 0.90f * Alpha), 0.66f);

        RegisterClickRect(X, Y, FeedW, ItemH, TEXT("JumpAlert"), i, A.WorldLoc);
        Y -= (ItemH + 4.f);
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

    const float LeftEdge = Minimap.RectPos.X + Minimap.RectSize.X + 14.f;
    const float AvailW = FMath::Max(540.f, Canvas->ClipX - LeftEdge - 14.f);
    const float ConsoleH = 148.f;
    const float Y0 = Canvas->ClipY - ConsoleH - 10.f;

    // Split Bottom Console into: [Unit/Commander Inspector Card (31%)] + [AAA Icon Command Card (69%)]
    const float InspW = FMath::Clamp(AvailW * 0.31f, 256.f, 355.f);
    const float CmdX  = LeftEdge + InspW + 8.f;
    const float CmdW  = AvailW - InspW - 8.f;

    // Helper: crisp non-clipping military short labels (zero "Diesel Gener", "Saffron Baza", "Bavar-373 Ba", "Mass Mobi"!)
    auto FormatCommandLabel = [](FName Key, const FString& RawName) -> FString
    {
        const FString K = Key.ToString().ToLower();
        const FString L = RawName.ToLower();
        if (K == TEXT("gen") || L.Contains(TEXT("diesel generator"))) return TEXT("Diesel Gen");
        if (K == TEXT("econ") || L.Contains(TEXT("saffron")))         return TEXT("Saffron Bazaar");
        if (K == TEXT("sam") && L.Contains(TEXT("bavar")))            return TEXT("Bavar-373");
        if (L.Contains(TEXT("mass mobilization")))                    return TEXT("Mass Mobilize");
        if (L.Contains(TEXT("underground missile")))                  return TEXT("Missile City");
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

    // --- A. Bottom-Center Unit / Commander Inspector Card ---
    RegisterPanelBlocker(LeftEdge, Y0, InspW + 8.f, ConsoleH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, LeftEdge, Y0, InspW, ConsoleH,
        FLinearColor(0.035f, 0.05f, 0.068f, 0.95f), FLinearColor(0.34f, 0.40f, 0.44f, 0.88f), F->Color, true);

    AWW3Entity* Primary = PC->GetPrimarySelectedEntity();
    UWW3CommandRouterSubsystem* Router = W ? W->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr;
    UWW3TownEconomySubsystem* TownSys = W ? W->GetSubsystem<UWW3TownEconomySubsystem>() : nullptr;
    UWW3TechAndPerkSubsystem* TechSys = W ? W->GetSubsystem<UWW3TechAndPerkSubsystem>() : nullptr;
    const FWW3TownRecord* SelTown = (TownSys && SelectedTownId != INDEX_NONE) ? TownSys->GetTown(SelectedTownId) : nullptr;
    if (SelectedTownId != INDEX_NONE && !SelTown) SelectedTownId = INDEX_NONE;

    UTexture2D* PortTex = GetRootedPortraitTexture(GM, F->Key, F->PortraitTextureKey);
    UTexture2D* ReadyPortTex = IsTextureReadyForCanvas(PortTex) ? PortTex : nullptr;

    if (Primary)
    {
        FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyPortTex, LeftEdge + 8.f, Y0 + 10.f, 54.f, 54.f, F->Color);
        const float TX = LeftEdge + 70.f;
        const FString FullEntName = Primary->Def.Name.ToUpper();
        const float NameScale = FMath::Clamp((InspW - 108.f) / FMath::Max(1.f, FullEntName.Len() * 9.2f), 0.62f, 0.80f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FullEntName, TX, Y0 + 9.f, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), NameScale);
        if (Primary->VetRank > 0) FWW3TacticalHUDHelper::DrawVetStars(Canvas, LeftEdge + InspW - 32.f, Y0 + 11.f, Primary->VetRank);

        // Segmented Health Bar
        const float BarW = InspW - 80.f;
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, TX, Y0 + 27.f, BarW, 8.f, Primary->GetHealthRatio(),
            FLinearColor(0.22f, 0.90f, 0.38f, 0.98f), FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), Primary->IsBuilding() ? 0 : 4);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("HP %.0f/%.0f  |  ARM: %s"), Primary->Health, Primary->MaxHealth, *Primary->Def.Armor.ToString().ToUpper()),
            TX, Y0 + 38.f, FLinearColor(0.76f, 0.84f, 0.80f, 0.95f), 0.68f);

        if (Primary->IsBuilding())
        {
            if (!Primary->bConstructed)
            {
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("CONSTRUCTING: %.0f%%"), Primary->BuildProgress * 100.f), LeftEdge + 10.f, Y0 + 76.f, FLinearColor(0.98f, 0.76f, 0.22f, 1.f), 0.76f);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 98.f, InspW - 20.f, 10.f, Primary->BuildProgress, FLinearColor(0.98f, 0.72f, 0.16f, 1.f), FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), 8);
            }
            else if (Primary->Queue.Num() > 0)
            {
                const FWW3ProductionItem& Cur = Primary->Queue[0];
                const FWW3EntityDef* UDef = F->Units.Find(Cur.UnitKey);
                const float Prog = 1.f - FMath::Clamp(Cur.Remaining / FMath::Max(0.1f, Cur.Total), 0.f, 1.f);
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("TRAINING: %s (%d queued)"), UDef ? *UDef->Name : *Cur.UnitKey.ToString(), Primary->Queue.Num()),
                    LeftEdge + 10.f, Y0 + 76.f, FLinearColor(0.42f, 0.88f, 0.98f, 1.f), 0.72f);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 98.f, InspW - 20.f, 10.f, Prog, FLinearColor(0.28f, 0.82f, 0.98f, 1.f), FLinearColor(0.09f, 0.10f, 0.12f, 0.95f), 8);
            }
            else
            {
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("OPERATIONAL  —  CLICK UNIT BELOW TO TRAIN"), LeftEdge + 10.f, Y0 + 82.f, FLinearColor(0.66f, 0.78f, 0.74f, 0.92f), 0.68f);
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("RMB ground sets Rally Point  |  LMB ground deselects"), LeftEdge + 10.f, Y0 + 104.f, FLinearColor(0.56f, 0.66f, 0.70f, 0.85f), 0.66f);
            }
        }
        else
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DMG %.0f | RNG %.0f | KILLS %d"), Primary->Def.Weapon.Damage, Primary->Def.Weapon.Range, Primary->KillCount),
                TX, Y0 + 52.f, FLinearColor(0.92f, 0.84f, 0.64f, 0.95f), 0.68f);

            const float GaugeW = (InspW - 26.f) * 0.5f;
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("MORALE %.0f%%"), Primary->Morale), LeftEdge + 10.f, Y0 + 78.f, FLinearColor(0.45f, 0.82f, 0.98f, 0.95f), 0.68f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 94.f, GaugeW, 6.f, Primary->GetMoraleRatio(), FLinearColor(0.28f, 0.76f, 0.98f, 0.95f), FLinearColor(0.08f, 0.09f, 0.11f, 0.9f), 5);

            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Primary->bInSupplyArea ? TEXT("AMMO (SUPPLIED)") : TEXT("AMMO (CUT OFF!)"), LeftEdge + 16.f + GaugeW, Y0 + 78.f,
                Primary->bInSupplyArea ? FLinearColor(0.34f, 0.92f, 0.54f, 0.95f) : FLinearColor(0.98f, 0.42f, 0.18f, 1.f), 0.68f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 16.f + GaugeW, Y0 + 94.f, GaugeW, 6.f, Primary->GetAmmoRatio(),
                Primary->bInSupplyArea ? FLinearColor(0.32f, 0.92f, 0.52f, 0.95f) : FLinearColor(0.96f, 0.72f, 0.22f, 0.95f), FLinearColor(0.08f, 0.09f, 0.11f, 0.9f), 5);

            const int32 TotalSel = (Router && Router->GetSelectedCount() > 0) ? Router->GetSelectedCount() : PC->Selected.Num();
            FString Footer = FString::Printf(TEXT("SELECTED: %d UNIT(S)"), TotalSel);
            if (Primary->Def.Category == EWW3Category::Infantry && !Primary->Def.bLeader)
            {
                Footer += FString::Printf(TEXT("  |  SQUAD %d/4"), Primary->GetAliveSquadMembers());
            }
            if (Primary->CurrentCover != EWW3CoverLevel::None)
            {
                Footer += TEXT("  |  IN COVER");
            }
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, Footer, LeftEdge + 10.f, Y0 + 114.f, FLinearColor(0.76f, 0.82f, 0.80f, 0.92f), 0.68f);
            if (Router && Router->GetDistinctSubgroupCount() > 1)
            {
                FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SUBGROUP [TAB]: %s (%d types)"), *Router->GetActiveSubgroupKey().ToString().ToUpper(), Router->GetDistinctSubgroupCount()),
                    LeftEdge + 10.f, Y0 + 129.f, FLinearColor(0.36f, 0.90f, 0.98f, 1.f), 0.66f);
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

        const FString TownTitle = FString::Printf(TEXT("%s  [%s]"), *SelTown->DisplayName.ToUpper(), *TierLbl);
        const float TitleScale = FMath::Clamp((InspW - 24.f) / FMath::Max(1.f, TownTitle.Len() * 8.6f), 0.62f, 0.80f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TownTitle, LeftEdge + 10.f, Y0 + 8.f, TownCol, TitleScale);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%s  |  +$%.0f/s  |  GAR %d"), OwnerLbl, SelTown->IncomePerSec, SelTown->GarrisonSlots),
            LeftEdge + 10.f, Y0 + 27.f, FLinearColor(0.88f, 0.92f, 0.90f, 0.96f), 0.66f);

        const float HpRatio = SelTown->Health / FMath::Max(1.f, SelTown->MaxHealth);
        FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 46.f, InspW - 20.f, 7.f, HpRatio,
            TownCol, FLinearColor(0.08f, 0.09f, 0.11f, 0.92f), 5);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("HP %.0f/%.0f  |  SUPPLY %.0fm"), SelTown->Health, SelTown->MaxHealth, SelTown->SupplyRadiusUU * 0.01f),
            LeftEdge + 10.f, Y0 + 57.f, FLinearColor(0.74f, 0.82f, 0.80f, 0.92f), 0.64f);

        if (SelTown->bUpgrading)
        {
            const float UpgProg = FMath::Clamp(1.f - (SelTown->UpgradeRemainingSec / FMath::Max(0.1f, SelTown->UpgradeTotalSec)), 0.f, 1.f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DEVELOPING TOWN... %.0fs LEFT"), SelTown->UpgradeRemainingSec),
                LeftEdge + 10.f, Y0 + 82.f, FLinearColor(0.36f, 0.88f, 0.98f, 1.f), 0.72f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 102.f, InspW - 20.f, 10.f, UpgProg,
                FLinearColor(0.30f, 0.86f, 0.98f, 1.f), FLinearColor(0.08f, 0.09f, 0.11f, 0.95f), 8);
        }
        else if (SelTown->OwnerTeam == PC->PlayerTeam && !SelTown->bRazed &&
                 (SelTown->Tier == EWW3TownTier::Outpost || SelTown->Tier == EWW3TownTier::LogisticsTown))
        {
            const int32 NextCost = UWW3TownEconomySubsystem::GetNextUpgradeCost(SelTown->Tier);
            const bool bToT2 = (SelTown->Tier == EWW3TownTier::Outpost);
            const FString BtnLabel = bToT2 ? FString::Printf(TEXT("DEVELOP TO T2 ($%d)"), NextCost) : FString::Printf(TEXT("DEVELOP TO T3 ($%d)"), NextCost);
            const bool bCanAfford = (T->Funds >= NextCost);
            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, BtnLabel, TEXT(""), LeftEdge + 10.f, Y0 + 80.f, InspW - 20.f, 38.f, MousePos, false, bCanAfford, FLinearColor(0.32f, 0.90f, 0.54f)))
            {
                HoverTooltipTitle = BtnLabel;
                HoverTooltipLine1 = bToT2 ? TEXT("Upgrades Outpost -> Logistics Town (+$30/s, 34m supply, unlocks Tech T2).") : TEXT("Upgrades Logistics Town -> Regional Hub (+$48/s, 48m supply, unlocks Tech T3).");
                HoverTooltipLine2 = bCanAfford ? TEXT("Click to begin territorial development.") : FString::Printf(TEXT("Need $%d Funds."), NextCost);
                HoverTooltipAccent = FLinearColor(0.32f, 0.90f, 0.54f, 1.f);
            }
            RegisterClickRect(LeftEdge + 10.f, Y0 + 80.f, InspW - 20.f, 38.f, TEXT("UpgradeTown"), SelTown->TownId, FVector::ZeroVector, FName(*FString::FromInt(SelTown->TownId)));
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bToT2 ? TEXT("Next: +$30/s supply & Tech Tier 2") : TEXT("Next: +$48/s supply & Tech Tier 3"),
                LeftEdge + 10.f, Y0 + 123.f, FLinearColor(0.64f, 0.74f, 0.76f, 0.90f), 0.62f);
        }
        else if (SelTown->Tier == EWW3TownTier::RegionalHub && !SelTown->bRazed)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("MAX DEVELOPMENT — REGIONAL HUB (T3)"), LeftEdge + 10.f, Y0 + 90.f, FLinearColor(0.98f, 0.86f, 0.36f, 1.f), 0.70f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("Full regional supply & Tech Tier 3 enabled"), LeftEdge + 10.f, Y0 + 112.f, FLinearColor(0.64f, 0.74f, 0.76f, 0.88f), 0.64f);
        }
        else
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("Move friendly units into town radius to capture"), LeftEdge + 10.f, Y0 + 86.f, FLinearColor(0.76f, 0.82f, 0.80f, 0.92f), 0.66f);
            if (SelTown->CapturingTeam >= 0 && SelTown->CaptureProgress > 0.01f)
            {
                const FLinearColor CapCol = (SelTown->CapturingTeam == PC->PlayerTeam) ? FLinearColor(0.28f, 0.94f, 0.48f, 1.f) : FLinearColor(0.98f, 0.32f, 0.22f, 1.f);
                FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, LeftEdge + 10.f, Y0 + 108.f, InspW - 20.f, 8.f, SelTown->CaptureProgress, CapCol, FLinearColor(0.08f, 0.09f, 0.11f, 0.92f), 5);
            }
        }
    }
    else if (Router && Router->GetSelectedCount() > 0)
    {
        FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyPortTex, LeftEdge + 8.f, Y0 + 10.f, 54.f, 54.f, F->Color);
        const float TX = LeftEdge + 70.f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TACTICAL BATTLEGROUP"), TX, Y0 + 9.f, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), 0.78f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SELECTED UNITS: %d"), Router->GetSelectedCount()), TX, Y0 + 30.f, FLinearColor(0.34f, 0.92f, 0.54f, 0.98f), 0.72f);
        if (Router->GetDistinctSubgroupCount() > 1)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SUBGROUP [TAB]: %s (%d types)"), *Router->GetActiveSubgroupKey().ToString().ToUpper(), Router->GetDistinctSubgroupCount()),
                LeftEdge + 10.f, Y0 + 82.f, FLinearColor(0.36f, 0.90f, 0.98f, 1.f), 0.70f);
        }
        else if (!Router->GetActiveSubgroupKey().IsNone())
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("CLASS: %s"), *Router->GetActiveSubgroupKey().ToString().ToUpper()),
                LeftEdge + 10.f, Y0 + 82.f, FLinearColor(0.76f, 0.86f, 0.88f, 0.95f), 0.70f);
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("F/A Atk-Move  |  Ctrl+Click Force-Fire  |  Shift/Alt Waypoint"),
            LeftEdge + 10.f, Y0 + 114.f, FLinearColor(0.60f, 0.70f, 0.74f, 0.90f), 0.62f);
    }
    else
    {
        // Commander Overview Dossier when no unit is selected — FULL unclipped HeroName (e.g. AYATOLLAH MOJTABA KHAMENEI)!
        FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyPortTex, LeftEdge + 8.f, Y0 + 10.f, 56.f, 56.f, F->Color);
        const float TX = LeftEdge + 72.f;
        const FString HeroUpper = F->HeroName.ToUpper();
        const float HeroScale = FMath::Clamp((InspW - 82.f) / FMath::Max(1.f, HeroUpper.Len() * 9.0f), 0.62f, 0.78f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HeroUpper, TX, Y0 + 9.f, FLinearColor(0.98f, 0.88f, 0.52f, 1.f), HeroScale);

        const float PassScale = FMath::Clamp((InspW - 82.f) / FMath::Max(1.f, F->PassiveName.Len() * 8.4f), 0.62f, 0.72f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, F->PassiveName, TX, Y0 + 28.f, FLinearColor(0.74f, 0.86f, 0.88f, 0.95f), PassScale);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("MORALE: %s"), *F->Morale.Name.ToUpper()), TX, Y0 + 47.f, FLinearColor(0.68f, 0.82f, 0.70f, 0.90f), 0.68f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, LeftEdge + 10.f, Y0 + 74.f, LeftEdge + InspW - 10.f, Y0 + 74.f, FLinearColor(0.28f, 0.34f, 0.38f, 0.65f), 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("ACTIVE FORCES: %d  |  UPGRADES: %d"), GM->CountUnits(PC->PlayerTeam), T->ResearchedUpgrades.Num()),
            LeftEdge + 10.f, Y0 + 84.f, FLinearColor(0.84f, 0.88f, 0.86f, 0.95f), 0.72f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("LMB Select  |  RMB Orders  |  Ctrl+0..9 Groups"),
            LeftEdge + 10.f, Y0 + 112.f, FLinearColor(0.58f, 0.68f, 0.72f, 0.88f), 0.64f);
    }

    // --- B. Bottom-Right AAA Visual Hierarchy Command Console ---
    RegisterPanelBlocker(CmdX, Y0, CmdW, ConsoleH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, CmdX, Y0, CmdW, ConsoleH,
        FLinearColor(0.035f, 0.05f, 0.068f, 0.95f), FLinearColor(0.34f, 0.40f, 0.44f, 0.88f),
        FLinearColor(0.86f, 0.70f, 0.28f, 0.95f), true);

    const float Pad = 8.f, Gap = 5.f;

    // SECTION 1 (TOP ROW): BUILD / TRAIN — Gold/Olive Tactical Header + 8 Icon-First Slots
    const bool bInTrainMode = (PC->GetPrimarySelectedBuilding() != nullptr);
    const FLinearColor BuildAccent(0.86f, 0.72f, 0.28f, 0.95f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bInTrainMode ? TEXT("PRODUCTION  //  TRAIN UNITS") : TEXT("CONSTRUCTION  //  BUILD STRUCTURES"),
        CmdX + Pad + 2.f, Y0 + 4.f, BuildAccent, 0.60f);

    const int32 NumSlots = 8;
    const float BtnW = FMath::Max(68.f, (CmdW - Pad * 2.f - Gap * (NumSlots - 1)) / NumSlots);
    const float BtnH = 56.f;
    const float Row1Y = Y0 + 16.f;

    if (AWW3Entity* Bld = PC->GetPrimarySelectedBuilding())
    {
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
            const FString Sub = !bTechUnlocked
                ? FString::Printf(TEXT("[T%d]"), FMath::Clamp(U->TechTier, 2, 3))
                : FString::Printf(TEXT("$%d"), Cost);
            const bool bCan = bTechUnlocked && (T->Funds >= Cost) && (U->Requires.IsNone() || GM->HasBuilding(PC->PlayerTeam, U->Requires));
            const float BX = CmdX + Pad + BtnSlot * (BtnW + Gap);
            UTexture2D* Ic = GetCmdIcon(UK, U->Category);

            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, false, bCan, bTechUnlocked ? F->Color : FLinearColor(0.92f, 0.36f, 0.24f), FString(), 0.f, Ic))
            {
                HoverTooltipTitle = FString::Printf(TEXT("TRAIN %s  ($%d)"), *U->Name.ToUpper(), Cost);
                HoverTooltipLine1 = FString::Printf(TEXT("HP %.0f  |  DMG %.0f  |  RNG %.0f  |  ARMOR: %s"), U->HP, U->Weapon.Damage, U->Weapon.Range, *U->Armor.ToString().ToUpper());
                HoverTooltipLine2 = !bTechUnlocked
                    ? FString::Printf(TEXT("TECH LOCKED [T%d]: Unlock Tech Tier %d in Doctrine Panel [M]."), U->TechTier, U->TechTier)
                    : TEXT("Click to train (Shift+Click queues x5)");
                HoverTooltipAccent = bTechUnlocked ? F->Color : FLinearColor(0.96f, 0.30f, 0.22f, 1.f);
            }
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
            ++BtnSlot;
        }
    }
    else
    {
        const TArray<FName> Palette = PC->GetDozerBuildPalette();
        for (int32 i = 0; i < FMath::Min(Palette.Num(), NumSlots); ++i)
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
            const FString Sub = bTechUnlocked ? FString::Printf(TEXT("$%d"), Cost) : FString::Printf(TEXT("[T%d]"), FMath::Clamp(D->TechTier, 2, 3));
            const float BX = CmdX + Pad + i * (BtnW + Gap);
            UTexture2D* Ic = GetCmdIcon(Palette[i], EWW3Category::Building);

            if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Lbl, Sub, BX, Row1Y, BtnW, BtnH, MousePos, PC->PendingBuildingKey == Palette[i], bCan, bTechUnlocked ? BuildAccent : FLinearColor(0.92f, 0.36f, 0.24f), FString(), 0.f, Ic))
            {
                HoverTooltipTitle = FString::Printf(TEXT("CONSTRUCT %s  ($%d)"), *D->Name.ToUpper(), Cost);
                HoverTooltipLine1 = FString::Printf(TEXT("HP %.0f  |  Build %.0fs  |  Power %+d"), D->HP, D->BuildTimeSec, D->PowerDelta);
                HoverTooltipLine2 = bCan ? TEXT("Left-click ground to deploy blueprint (R rotates +45 deg)") : FString::Printf(TEXT("LOCKED: %s"), *WhyNot);
                HoverTooltipAccent = bCan ? BuildAccent : FLinearColor(0.96f, 0.30f, 0.22f, 1.f);
            }
            RegisterClickRect(BX, Row1Y, BtnW, BtnH, TEXT("Slot"), i);
        }
    }

    // SECTION 2 (BOTTOM ROW): Distinctly Framed [UNIT STANCES] vs [GENERAL'S POWERS & TECH]
    const float Row2HdrY = Row1Y + BtnH + 4.f;
    const float Row2Y = Row2HdrY + 12.f;
    const float AbH = 52.f;
    const float GroupGap = 14.f;
    const float UsableW = CmdW - Pad * 2.f - GroupGap;
    const float StanceGroupW = UsableW * 0.42f;
    const float PowerGroupW  = UsableW - StanceGroupW;
    const float StanceX0 = CmdX + Pad;
    const float PowerX0  = StanceX0 + StanceGroupW + GroupGap;

    // Subtle colored tactical sub-group accent rails & labels
    const FLinearColor StanceRail(0.32f, 0.74f, 0.96f, 0.90f);
    const FLinearColor PowerRail(0.96f, 0.44f, 0.20f, 0.92f);
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, StanceX0, Row2HdrY + 10.f, StanceX0 + StanceGroupW, Row2HdrY + 10.f, StanceRail, 1.5f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("UNIT STANCES"), StanceX0 + 2.f, Row2HdrY - 1.f, StanceRail, 0.58f);

    FWW3TacticalHUDHelper::DrawLine2D(Canvas, PowerX0, Row2HdrY + 10.f, PowerX0 + PowerGroupW, Row2HdrY + 10.f, PowerRail, 1.5f);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("GENERAL'S POWERS & DOCTRINE"), PowerX0 + 2.f, Row2HdrY - 1.f, PowerRail, 0.58f);

    // Vertical divider bar between Stances and General's Powers
    FWW3TacticalHUDHelper::DrawLine2D(Canvas, StanceX0 + StanceGroupW + GroupGap * 0.5f, Row2HdrY + 2.f, StanceX0 + StanceGroupW + GroupGap * 0.5f, Row2Y + AbH, FLinearColor(0.34f, 0.40f, 0.44f, 0.72f), 1.5f);

    auto DrawCmdSlot = [&](float X, float W, const FString& Hotkey, const FString& Label, const FString& Sub, bool bHi, bool bEn,
                           const FLinearColor& Acc, FName Act, FName IconKey, const FString& Tip1, const FString& Tip2, int32 Param = 0, float CdRatio = 0.f)
    {
        UTexture2D* Ic = GetCmdIcon(IconKey);
        if (FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, Label, Sub, X, Row2Y, W, AbH, MousePos, bHi, bEn, Acc, Hotkey, CdRatio, Ic))
        {
            HoverTooltipTitle = Label + (Hotkey.IsEmpty() ? TEXT("") : FString::Printf(TEXT("  [%s]"), *Hotkey));
            HoverTooltipLine1 = Tip1;
            HoverTooltipLine2 = Tip2;
            HoverTooltipAccent = Acc;
        }
        RegisterClickRect(X, Row2Y, W, AbH, Act, Param);
    };

    const bool bHasSel = PC->Selected.Num() > 0 || (Router && Router->GetSelectedCount() > 0);
    const float StW = (StanceGroupW - Gap * 2.f) / 3.f;
    DrawCmdSlot(StanceX0 + 0.f * (StW + Gap), StW, TEXT("I"), TEXT("DIG IN"), TEXT("Cover"), false, bHasSel, FLinearColor(0.28f, 0.78f, 0.98f), TEXT("DigIn"), TEXT("digin"),
                TEXT("Infantry build fortified sandbag dugout (-60% incoming damage, -85% suppression)."), TEXT("Dug-in squads stay put even on Ctrl+A."));
    DrawCmdSlot(StanceX0 + 1.f * (StW + Gap), StW, TEXT("R"), TEXT("RETREAT"), TEXT("To HQ"), false, bHasSel, FLinearColor(0.95f, 0.62f, 0.22f), TEXT("Retreat"), TEXT("retreat"),
                TEXT("Emergency tactical withdrawal back to Command HQ at +32% sprint speed."), TEXT("Saves veteran squads from destruction."));
    DrawCmdSlot(StanceX0 + 2.f * (StW + Gap), StW, TEXT("S/X"), TEXT("HOLD"), TEXT("Stop"), false, bHasSel, FLinearColor(0.64f, 0.74f, 0.80f), TEXT("Stop"), TEXT("hold"),
                TEXT("Halt selected units immediately and hold fire discipline."), TEXT("Units engage targets entering weapon range."));

    const float PwW = (PowerGroupW - Gap * 3.f) / 4.f;
    DrawCmdSlot(PowerX0 + 0.f * (PwW + Gap), PwW, TEXT("E"), TEXT("LEADER"), T->LeaderAbilityCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->LeaderAbilityCooldown) : TEXT("READY"),
                false, T->LeaderAbilityCooldown <= 0.f, FLinearColor(0.96f, 0.80f, 0.22f), TEXT("Leader"), TEXT("leader"),
                TEXT("Activate Commander Rally Aura: Fearless morale + firepower surge in sector."), TEXT("Anchored on your Hero unit or Command HQ."),
                0, FMath::Clamp(T->LeaderAbilityCooldown / 60.f, 0.f, 1.f));
    DrawCmdSlot(PowerX0 + 1.f * (PwW + Gap), PwW, TEXT("B"), TEXT("BARRAGE"), T->GeneralPowerCooldown > 0.f ? FString::Printf(TEXT("%.0fs"), T->GeneralPowerCooldown) : TEXT("READY"),
                PC->CommandMode == EWW3CommandMode::TargetGeneralPower, T->GeneralPowerCooldown <= 0.f, FLinearColor(0.98f, 0.44f, 0.16f), TEXT("GenPower"), TEXT("barrage"),
                TEXT("Off-Map Saturation Artillery Barrage: 8 heavy shells that smash armor & crater roads."), TEXT("Right-click target zone to fire."),
                0, FMath::Clamp(T->GeneralPowerCooldown / 70.f, 0.f, 1.f));
    DrawCmdSlot(PowerX0 + 2.f * (PwW + Gap), PwW, TEXT("F6"), TEXT("STRIKE"), GM->CanFireSuperweapon(PC->PlayerTeam) ? TEXT("LAUNCH") : FString::Printf(TEXT("%.0f%%"), GM->SuperweaponChargeRatio(PC->PlayerTeam) * 100.f),
                PC->CommandMode == EWW3CommandMode::TargetSuperweapon, GM->CanFireSuperweapon(PC->PlayerTeam), FLinearColor(0.98f, 0.20f, 0.16f), TEXT("Superweapon"), TEXT("strike"),
                FString::Printf(TEXT("%s — Strategic Theater Superweapon."), *F->Superweapon.Name),
                GM->HasBuilding(PC->PlayerTeam, TEXT("uplink")) ? TEXT("Right-click anywhere on battlefield to unleash salvo.") : TEXT("Requires Strike Center [6]."),
                0, 1.f - GM->SuperweaponChargeRatio(PC->PlayerTeam));

    // Next available faction doctrine upgrade (with full clean non-clipped name, e.g. "Mass Mobilize"!)
    bool bAddedUpg = false;
    for (int32 ui = 0; ui < F->Upgrades.Num(); ++ui)
    {
        if (!T->HasUpgrade(F->Upgrades[ui].Key))
        {
            const FWW3UpgradeDef& Upg = F->Upgrades[ui];
            const FString CleanUpgLbl = FormatCommandLabel(Upg.Key, Upg.Name);
            DrawCmdSlot(PowerX0 + 3.f * (PwW + Gap), PwW, TEXT("UP"), CleanUpgLbl, FString::Printf(TEXT("$%d"), Upg.CostFunds), false, T->Funds >= Upg.CostFunds,
                        FLinearColor(0.48f, 0.78f, 1.f), TEXT("Upgrade"), TEXT("upgrade"),
                        FString::Printf(TEXT("%s ($%d): +10%% Army Firepower & +8%% Max HP."), *Upg.Name, Upg.CostFunds),
                        Upg.Description.Left(78), ui);
            bAddedUpg = true;
            break;
        }
    }
    if (!bAddedUpg)
    {
        DrawCmdSlot(PowerX0 + 3.f * (PwW + Gap), PwW, TEXT("OK"), TEXT("MAX TECH"), TEXT("Done"), true, false, FLinearColor(0.45f, 0.85f, 0.55f), TEXT("None"), TEXT("upgrade"),
                    TEXT("All faction military doctrines researched!"), TEXT("Your forces fight at peak upgraded strength."));
    }
}

void AWW3HUD::DrawHoverTooltip()
{
    if (HoverTooltipTitle.IsEmpty()) return;
    const float TW = 440.f, TH = 62.f;
    const float TX = Canvas->ClipX - TW - 14.f;
    // Always positioned cleanly above the Floating Tactical Bar (never overlapping pills!)
    const float TY = FMath::Min(Canvas->ClipY - 258.f, FloatingBarTopY - TH - 8.f);

    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, TX, TY, TW, TH,
        FLinearColor(0.03f, 0.045f, 0.06f, 0.96f), FLinearColor(0.36f, 0.42f, 0.46f, 0.9f), HoverTooltipAccent, false);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HoverTooltipTitle, TX + 10.f, TY + 6.f, HoverTooltipAccent, 0.82f);
    if (!HoverTooltipLine1.IsEmpty())
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HoverTooltipLine1, TX + 10.f, TY + 25.f, FLinearColor(0.92f, 0.94f, 0.92f, 0.96f), 0.72f);
    if (!HoverTooltipLine2.IsEmpty())
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HoverTooltipLine2, TX + 10.f, TY + 42.f, FLinearColor(0.68f, 0.78f, 0.82f, 0.90f), 0.68f);
}

void AWW3HUD::DrawMarqueeAndMarkers()
{
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!PC) return;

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

void AWW3HUD::DrawVictoryOverlay()
{
    AWW3GameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC || GM->WinnerTeam < 0) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);

    const bool bWin = (GM->WinnerTeam == PC->PlayerTeam);
    const FWW3TeamState* T = GM->GetTeamConst(PC->PlayerTeam);
    const FLinearColor Acc = bWin ? FLinearColor(0.24f, 0.94f, 0.44f, 1.f) : FLinearColor(0.96f, 0.24f, 0.20f, 1.f);

    const float BW = 520.f, BH = 210.f;
    const float BX = (Canvas->ClipX - BW) * 0.5f, BY = (Canvas->ClipY - BH) * 0.42f;
    RegisterPanelBlocker(BX, BY, BW, BH);
    FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, BX, BY, BW, BH, FLinearColor(0.03f, 0.045f, 0.06f, 0.96f), FLinearColor(0.42f, 0.46f, 0.50f, 0.9f), Acc, true);

    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bWin ? TEXT("TACTICAL VICTORY") : TEXT("COMMAND DEFEATED"),
        BX + BW * 0.5f, BY + 22.f, Acc, 1.35f, true, true);
    FWW3TacticalHUDHelper::DrawTextStyled(Canvas, bWin ? TEXT("Enemy headquarters neutralized — theater secured.") : TEXT("All friendly command structures destroyed."),
        BX + BW * 0.5f, BY + 58.f, FLinearColor(0.86f, 0.88f, 0.86f, 0.95f), 0.84f, false, true);

    if (T)
    {
        const int32 Mins = FMath::FloorToInt(GM->MatchTime / 60.f);
        const int32 Secs = FMath::FloorToInt(GM->MatchTime) % 60;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DURATION: %02d:%02d   |   ENEMY KILLS: %d   |   LOSSES: %d"), Mins, Secs, T->Kills, T->Losses),
            BX + BW * 0.5f, BY + 96.f, FLinearColor(0.96f, 0.86f, 0.50f, 1.f), 0.84f, false, true);
    }

    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("REMATCH"), TEXT("Redeploy instantly"), BX + 32.f, BY + 142.f, 214.f, 44.f, MousePos, true, true, FLinearColor(0.24f, 0.92f, 0.44f));
    RegisterClickRect(BX + 32.f, BY + 142.f, 214.f, 44.f, TEXT("StartBattle"));
    FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MAIN MENU"), TEXT("Return to L_MainMenu"), BX + BW - 246.f, BY + 142.f, 214.f, 44.f, MousePos, false, true, FLinearColor(0.86f, 0.68f, 0.26f));
    RegisterClickRect(BX + BW - 246.f, BY + 142.f, 214.f, 44.f, TEXT("ReturnToMainMenu"));
}

void AWW3HUD::DrawMainMenuOverlay()
{
    UWorld* W = GetWorld();
    AWW3GameMode* GM = W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
    AWW3PlayerController* PC = Cast<AWW3PlayerController>(GetOwningPlayerController());
    if (!GM || !PC) return;

    float MX = 0.f, MY = 0.f; PC->GetMousePosition(MX, MY);
    const FVector2D MousePos(MX, MY);
    const float VW = Canvas->ClipX, VH = Canvas->ClipY;

    // Cinematic dark vignette over live slow-orbiting 3D battlefield + subtle world-theater map graphic
    RegisterPanelBlocker(0.f, 0.f, VW, VH);
    FWW3TacticalHUDHelper::DrawRectFill(Canvas, 0.f, 0.f, VW, VH, FLinearColor(0.015f, 0.025f, 0.035f, 0.64f));
    if (UTexture2D* ReadyWorldMapTex = GetRootedWorldMapTexture(GM); IsTextureReadyForCanvas(ReadyWorldMapTex))
    {
        FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, ReadyWorldMapTex, VW * 0.05f, VH * 0.08f, VW * 0.90f, VH * 0.84f, FLinearColor(0.32f, 0.36f, 0.38f, 0.18f), 0.14f);
    }

    const FWW3FactionDef* PF = GM->GetFaction(GM->PlayerFaction);
    const FWW3FactionDef* EF = GM->GetFaction(GM->EnemyFaction);
    const FWW3MapDef* CurMap = GM->GetCurrentMap();

    // Top-left Military Command Banner
    const FLinearColor Brass(0.88f, 0.72f, 0.28f, 1.f);

    if (MenuSubPage == 0)
    {
        // --- PAGE 0: CoH3 COMMAND WAR ROOM HOME ---
        const float LeftW = FMath::Clamp(VW * 0.34f, 340.f, 430.f);
        const float RightW = FMath::Clamp(VW * 0.42f, 380.f, 520.f);
        const float TotalW = LeftW + RightW + 24.f;
        const float StartX = (VW - TotalW) * 0.5f;
        const float PanelH = FMath::Min(VH - 70.f, 520.f);
        const float StartY = (VH - PanelH) * 0.5f;

        // Left Command Column
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, StartX, StartY, LeftW, PanelH,
            FLinearColor(0.035f, 0.05f, 0.068f, 0.95f), FLinearColor(0.34f, 0.40f, 0.44f, 0.88f), Brass, true);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("WORLD WAR 3"), StartX + 24.f, StartY + 20.f, FLinearColor(0.98f, 0.93f, 0.74f, 1.f), 1.45f, true);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TACTICAL REAL-TIME STRATEGY  //  UE 5.8"), StartX + 24.f, StartY + 56.f, FLinearColor(0.62f, 0.78f, 0.84f, 0.95f), 0.78f);
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, StartX + 20.f, StartY + 80.f, StartX + LeftW - 20.f, StartY + 80.f, FLinearColor(0.84f, 0.68f, 0.26f, 0.55f), 1.2f);

        float Y = StartY + 98.f;
        const float BW = LeftW - 44.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("RESUME COMMAND"), TEXT("Return to live battlefield [Esc]"), StartX + 22.f, Y, BW, 54.f, MousePos, true, true, FLinearColor(0.24f, 0.92f, 0.44f), TEXT("PLAY"));
        RegisterClickRect(StartX + 22.f, Y, BW, 54.f, TEXT("MenuResume")); Y += 66.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("SKIRMISH WAR ROOM"), FString::Printf(TEXT("%d Nations  |  %d Maps  |  AI Difficulty"), GM->FactionOrder.Num(), GM->Maps.Num()), StartX + 22.f, Y, BW, 54.f, MousePos, false, true, Brass, TEXT("WAR"));
        RegisterClickRect(StartX + 22.f, Y, BW, 54.f, TEXT("MenuSetup")); Y += 66.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("TEST RANGE SANDBOX"), TEXT("Unlimited Ammo, Full Vision, Live Armor/Weapons"), StartX + 22.f, Y, BW, 54.f, MousePos, false, true, FLinearColor(0.28f, 0.80f, 0.98f), TEXT("SIM"));
        RegisterClickRect(StartX + 22.f, Y, BW, 54.f, TEXT("StartTestRange")); Y += 66.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("AUDIO & GRAPHICS SETTINGS"), TEXT("Dynamic Soundtrack, VO/SFX Mix, Quality & Controls"), StartX + 22.f, Y, BW, 54.f, MousePos, false, true, FLinearColor(0.56f, 0.72f, 0.96f), TEXT("OPT"));
        RegisterClickRect(StartX + 22.f, Y, BW, 54.f, TEXT("MenuSettings")); Y += 66.f;

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("REDEPLOY CURRENT MATCH"), TEXT("Restart skirmish from opening forces"), StartX + 22.f, Y, BW, 48.f, MousePos, false, true, FLinearColor(0.92f, 0.48f, 0.22f));
        RegisterClickRect(StartX + 22.f, Y, BW, 48.f, TEXT("StartBattle"));

        // Right Theater & Faction Dossier Panel
        const float RX = StartX + LeftW + 24.f;
        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, RX, StartY, RightW, PanelH,
            FLinearColor(0.035f, 0.05f, 0.068f, 0.93f), FLinearColor(0.34f, 0.40f, 0.44f, 0.85f), PF ? PF->Color : Brass, true);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("ACTIVE THEATER BRIEFING"), RX + 20.f, StartY + 18.f, Brass, 0.90f);
        if (PF)
        {
            UTexture2D* PFPort = GetRootedPortraitTexture(GM, PF->Key, PF->PortraitTextureKey);
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, IsTextureReadyForCanvas(PFPort) ? PFPort : nullptr, RX + 20.f, StartY + 48.f, 88.f, 88.f, PF->Color);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PF->Name.ToUpper(), RX + 122.f, StartY + 50.f, FLinearColor(0.96f, 0.95f, 0.88f, 1.f), 0.95f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("COMMANDER: %s"), *PF->HeroName), RX + 122.f, StartY + 72.f, Brass, 0.78f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("DOCTRINE: %s  (%s)"), *PF->PassiveName, *PF->Morale.Name), RX + 122.f, StartY + 92.f, FLinearColor(0.68f, 0.86f, 0.88f, 0.95f), 0.74f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("SUPERWEAPON: %s"), *PF->Superweapon.Name), RX + 122.f, StartY + 112.f, FLinearColor(0.98f, 0.56f, 0.34f, 0.95f), 0.74f);
        }

        FWW3TacticalHUDHelper::DrawLine2D(Canvas, RX + 20.f, StartY + 154.f, RX + RightW - 20.f, StartY + 154.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);
        if (EF)
        {
            UTexture2D* EFPort = GetRootedPortraitTexture(GM, EF->Key, EF->PortraitTextureKey);
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, IsTextureReadyForCanvas(EFPort) ? EFPort : nullptr, RX + 20.f, StartY + 168.f, 64.f, 64.f, EF->Color);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("OPPONENT: %s"), *EF->Name.ToUpper()), RX + 98.f, StartY + 172.f, FLinearColor(0.98f, 0.68f, 0.64f, 1.f), 0.86f);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("THEATER: %s  [%s]"), CurMap ? *CurMap->Name : TEXT("Skirmish"), CurMap ? *CurMap->Theme.ToString().ToUpper() : TEXT("DESERT")),
                RX + 98.f, StartY + 196.f, FLinearColor(0.92f, 0.88f, 0.72f, 0.95f), 0.78f);
            const TCHAR* DiffNames[3] = { TEXT("STANDARD"), TEXT("HARD"), TEXT("EXPERT") };
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("AI COMMANDER: %s"), DiffNames[FMath::Clamp(GM->AIDifficulty, 0, 2)]),
                RX + 98.f, StartY + 216.f, FLinearColor(0.76f, 0.82f, 0.84f, 0.92f), 0.74f);
        }

        // Field Controls Quick Reference Card
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, RX + 20.f, StartY + 250.f, RX + RightW - 20.f, StartY + 250.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("TACTICAL FIELD CONTROLS"), RX + 20.f, StartY + 264.f, Brass, 0.84f);
        static const TCHAR* const Hints[] = {
            TEXT("WASD / Arrows / Edge Pan     —  Move Tactical Camera"),
            TEXT("Mouse Wheel / Q / MMB Drag   —  Zoom & 360 Orbit"),
            TEXT("LMB Click / Drag / Ctrl+A    —  Select Units & Squads"),
            TEXT("F / A Atk-Move | Ctrl Force-Fire | Shift/Alt Waypoint"),
            TEXT("Ctrl+0..9 / 0..9 / Tab       —  Control Groups & Subgroups"),
            TEXT("[R] Rotate Ghost (+45°)      —  Build Placement / Retreat"),
            TEXT("[E] Leader   [B] Barrage     —  Hero Aura / Off-Map Artillery"),
            TEXT("[F6] Strike  [L] Supply      —  Superweapon / Road Logistics"),
            TEXT("[Space] Alert  [H] HQ        —  Jump to Latest Combat / Base")
        };
        float HY = StartY + 292.f;
        for (const TCHAR* HLine : Hints)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, HLine, RX + 22.f, HY, FLinearColor(0.80f, 0.86f, 0.88f, 0.92f), 0.72f);
            HY += 22.f;
        }
    }
    else if (MenuSubPage == 1)
    {
        // --- PAGE 1: SKIRMISH WAR ROOM (22+ Nations, 53 Maps, AI Difficulty) ---
        const float PanelW = FMath::Min(VW - 40.f, 880.f);
        const float PanelH = FMath::Min(VH - 36.f, 610.f);
        const float PX = (VW - PanelW) * 0.5f;
        const float PY = (VH - PanelH) * 0.5f;

        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PanelW, PanelH,
            FLinearColor(0.035f, 0.05f, 0.068f, 0.96f), FLinearColor(0.36f, 0.42f, 0.46f, 0.9f), Brass, true);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("SKIRMISH WAR ROOM  —  CHOOSE NATIONS & THEATER"), PX + 22.f, PY + 14.f, FLinearColor(0.98f, 0.92f, 0.72f, 1.f), 1.10f, true);

        // Live Matchup Header with Both Commander Portraits
        const float VS_Y = PY + 48.f;
        if (PF)
        {
            UTexture2D* PFPort = GetRootedPortraitTexture(GM, PF->Key, PF->PortraitTextureKey);
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, IsTextureReadyForCanvas(PFPort) ? PFPort : nullptr, PX + 22.f, VS_Y, 44.f, 44.f, PF->Color);
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PF ? PF->Name.ToUpper() : TEXT("PLAYER"), PX + 74.f, VS_Y + 4.f, FLinearColor(0.32f, 0.96f, 0.50f, 1.f), 0.84f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, PF ? FString::Printf(TEXT("%s | SW: %s"), *PF->PassiveName, *PF->Superweapon.Name) : TEXT(""), PX + 74.f, VS_Y + 23.f, FLinearColor(0.74f, 0.82f, 0.84f, 0.92f), 0.68f);

        if (EF)
        {
            UTexture2D* EFPort = GetRootedPortraitTexture(GM, EF->Key, EF->PortraitTextureKey);
            FWW3TacticalHUDHelper::DrawTexturePortrait(Canvas, IsTextureReadyForCanvas(EFPort) ? EFPort : nullptr, PX + PanelW - 66.f, VS_Y, 44.f, 44.f, EF->Color);
        }
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EF ? FString::Printf(TEXT("VS  %s"), *EF->Name.Left(22).ToUpper()) : TEXT("VS AI"), PX + PanelW * 0.52f, VS_Y + 4.f, FLinearColor(0.98f, 0.42f, 0.36f, 1.f), 0.84f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, EF ? FString::Printf(TEXT("%s | %s"), *EF->PassiveName, *EF->Morale.Name) : TEXT(""), PX + PanelW * 0.52f, VS_Y + 23.f, FLinearColor(0.84f, 0.74f, 0.74f, 0.92f), 0.68f);

        // Player Nation Grid
        const int32 Cols = 8;
        const float CellGap = 5.f;
        const float CellW = (PanelW - 44.f - CellGap * (Cols - 1)) / Cols;
        const float CellH = 34.f;

        auto ShortNation = [](const FWW3FactionDef* FD) -> FString
        {
            if (!FD) return FString();
            FString S = FD->Name;
            int32 Sep = INDEX_NONE;
            if (S.FindChar('/', Sep)) S = S.Left(Sep);
            if (S.FindChar('(', Sep)) S = S.Left(Sep);
            S.TrimEndInline();
            return S.Left(12);
        };

        const float PlyY = PY + 104.f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("YOUR NATION:"), PX + 22.f, PlyY, FLinearColor(0.36f, 0.94f, 0.54f, 1.f), 0.80f);
        for (int32 i = 0; i < GM->FactionOrder.Num(); ++i)
        {
            const FName FK = GM->FactionOrder[i];
            const FWW3FactionDef* FD = GM->GetFaction(FK);
            const float CX = PX + 22.f + (i % Cols) * (CellW + CellGap);
            const float CY = PlyY + 20.f + (i / Cols) * (CellH + 4.f);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, FK.ToString(), ShortNation(FD), CX, CY, CellW, CellH, MousePos, GM->PlayerFaction == FK, true, FD ? FD->Color : FLinearColor::Gray);
            RegisterClickRect(CX, CY, CellW, CellH, TEXT("PickPlayerFac"), i);
        }

        const int32 Rows = FMath::Max(1, (GM->FactionOrder.Num() + Cols - 1) / Cols);
        const float EneY = PlyY + 24.f + Rows * (CellH + 4.f) + 10.f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("OPPONENT NATION:"), PX + 22.f, EneY, FLinearColor(0.98f, 0.52f, 0.48f, 1.f), 0.80f);
        for (int32 i = 0; i < GM->FactionOrder.Num(); ++i)
        {
            const FName FK = GM->FactionOrder[i];
            const FWW3FactionDef* FD = GM->GetFaction(FK);
            const float CX = PX + 22.f + (i % Cols) * (CellW + CellGap);
            const float CY = EneY + 20.f + (i / Cols) * (CellH + 4.f);
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, FK.ToString(), ShortNation(FD), CX, CY, CellW, CellH, MousePos, GM->EnemyFaction == FK, true, FD ? FD->Color : FLinearColor::Gray);
            RegisterClickRect(CX, CY, CellW, CellH, TEXT("PickEnemyFac"), i);
        }

        // Map & AI Difficulty Selector Row
        const float MapY = PY + PanelH - 132.f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PX + 22.f, MapY - 10.f, PX + PanelW - 22.f, MapY - 10.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);
        const FString MapLabel = CurMap
            ? FString::Printf(TEXT("THEATER (%d/%d): %s   [%s]"), GM->SelectedMapIndex + 1, GM->Maps.Num(), *CurMap->Name.ToUpper(), *CurMap->Theme.ToString().ToUpper())
            : TEXT("THEATER: DEFAULT");
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, MapLabel, PX + 22.f, MapY + 2.f, FLinearColor(0.98f, 0.92f, 0.72f, 1.f), 0.86f);
        if (CurMap && !CurMap->Description.IsEmpty())
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, CurMap->Description.Left(74), PX + 22.f, MapY + 22.f, FLinearColor(0.72f, 0.80f, 0.84f, 0.90f), 0.70f);
        }
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("<< -5"), TEXT(""), PX + PanelW - 284.f, MapY, 62.f, 36.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 284.f, MapY, 62.f, 36.f, TEXT("PrevMap"), 5);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< PREV"), TEXT(""), PX + PanelW - 218.f, MapY, 66.f, 36.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 218.f, MapY, 66.f, 36.f, TEXT("PrevMap"), 1);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("NEXT >"), TEXT(""), PX + PanelW - 148.f, MapY, 66.f, 36.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 148.f, MapY, 66.f, 36.f, TEXT("NextMap"), 1);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("+5 >>"), TEXT(""), PX + PanelW - 78.f, MapY, 56.f, 36.f, MousePos, false, true, FLinearColor(0.5f, 0.6f, 0.7f));
        RegisterClickRect(PX + PanelW - 78.f, MapY, 56.f, 36.f, TEXT("NextMap"), 5);

        // Footer: Back | Difficulty | Launch
        const float FootY = PY + PanelH - 64.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< BACK"), TEXT(""), PX + 22.f, FootY, 120.f, 44.f, MousePos, false, true, FLinearColor(0.5f, 0.55f, 0.6f));
        RegisterClickRect(PX + 22.f, FootY, 120.f, 44.f, TEXT("MenuBack"));

        const TCHAR* DiffLabels[3] = { TEXT("STANDARD"), TEXT("HARD"), TEXT("EXPERT") };
        for (int32 d = 0; d < 3; ++d)
        {
            const float DX = PX + 170.f + d * 102.f;
            FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, DiffLabels[d], TEXT("AI"), DX, FootY, 96.f, 44.f, MousePos, GM->AIDifficulty == d, true, Brass);
            RegisterClickRect(DX, FootY, 96.f, 44.f, TEXT("SetDiff"), d);
        }

        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("DEPLOY TO BATTLE"), TEXT("Launch Skirmish"), PX + PanelW - 262.f, FootY, 240.f, 44.f, MousePos, true, true, FLinearColor(0.24f, 0.92f, 0.44f));
        RegisterClickRect(PX + PanelW - 262.f, FootY, 240.f, 44.f, TEXT("StartBattle"));
    }
    else
    {
        // --- PAGE 2: AUDIO, GRAPHICS & TACTICAL SETTINGS ---
        const float PanelW = FMath::Min(VW - 60.f, 700.f);
        const float PanelH = FMath::Min(VH - 40.f, 580.f);
        const float PX = (VW - PanelW) * 0.5f;
        const float PY = (VH - PanelH) * 0.5f;

        FWW3TacticalHUDHelper::DrawBevelPanel(Canvas, PX, PY, PanelW, PanelH,
            FLinearColor(0.035f, 0.05f, 0.068f, 0.96f), FLinearColor(0.36f, 0.42f, 0.46f, 0.9f), Brass, true);

        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("COMMAND SETTINGS  —  AUDIO & GRAPHICS"), PX + 24.f, PY + 18.f, FLinearColor(0.98f, 0.92f, 0.72f, 1.f), 1.12f, true);

        UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr;
        const TCHAR* VolNames[5] = { TEXT("MASTER VOLUME"), TEXT("DYNAMIC SOUNDTRACK"), TEXT("COMBAT SFX & EXPLOSIONS"), TEXT("FACTION VOICES & RADIO"), TEXT("BATTLEFIELD AMBIENCE") };
        float VolVals[5] = {
            Aud ? Aud->MasterVolume : 0.88f,
            Aud ? Aud->MusicVolume : 0.42f,
            Aud ? Aud->SFXVolume : 0.85f,
            Aud ? Aud->VOVolume : 0.90f,
            Aud ? Aud->AmbienceVolume : 0.36f
        };

        float SY = PY + 68.f;
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("AUDIO MIXER (CLICK BAR TO ADJUST)"), PX + 24.f, SY, Brass, 0.82f);
        SY += 28.f;

        const float BarX = PX + 250.f;
        const float BarW = PanelW - 340.f;
        for (int32 v = 0; v < 5; ++v)
        {
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, VolNames[v], PX + 26.f, SY + 4.f, FLinearColor(0.88f, 0.90f, 0.88f, 0.96f), 0.78f);
            FWW3TacticalHUDHelper::DrawSegmentedBar(Canvas, BarX, SY + 3.f, BarW, 18.f, VolVals[v], Brass, FLinearColor(0.09f, 0.11f, 0.13f, 0.95f), 10);
            FWW3TacticalHUDHelper::DrawTextStyled(Canvas, FString::Printf(TEXT("%.0f%%"), VolVals[v] * 100.f), BarX + BarW + 14.f, SY + 4.f, FLinearColor(0.96f, 0.92f, 0.74f, 1.f), 0.80f);
            RegisterClickRect(BarX, SY, BarW, 24.f, TEXT("VolBar"), v);
            SY += 34.f;
        }

        // Graphics Quality Presets & Fog of War
        SY += 18.f;
        FWW3TacticalHUDHelper::DrawLine2D(Canvas, PX + 24.f, SY - 8.f, PX + PanelW - 24.f, SY - 8.f, FLinearColor(0.32f, 0.38f, 0.42f, 0.65f), 1.f);
        FWW3TacticalHUDHelper::DrawTextStyled(Canvas, TEXT("GRAPHICS & BATTLEFIELD OPTIONS"), PX + 24.f, SY + 4.f, Brass, 0.82f);
        SY += 32.f;

        int32 CurGfx = 3;
        if (UGameUserSettings* GUS = GEngine ? GEngine->GetGameUserSettings() : nullptr)
        {
            CurGfx = GUS->GetShadowQuality();
        }
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MEDIUM"), TEXT("High FPS"), PX + 24.f, SY, 145.f, 44.f, MousePos, CurGfx <= 1, true, FLinearColor(0.45f, 0.72f, 0.96f));
        RegisterClickRect(PX + 24.f, SY, 145.f, 44.f, TEXT("SetGfx"), 1);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("HIGH"), TEXT("Balanced"), PX + 179.f, SY, 145.f, 44.f, MousePos, CurGfx == 2, true, FLinearColor(0.32f, 0.88f, 0.56f));
        RegisterClickRect(PX + 179.f, SY, 145.f, 44.f, TEXT("SetGfx"), 2);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("EPIC (COH3)"), TEXT("Ultra Realism"), PX + 334.f, SY, 155.f, 44.f, MousePos, CurGfx >= 3, true, Brass);
        RegisterClickRect(PX + 334.f, SY, 155.f, 44.f, TEXT("SetGfx"), 3);

        UWW3FogOfWarSubsystem* FoW = W ? W->GetSubsystem<UWW3FogOfWarSubsystem>() : nullptr;
        const bool bFoWOn = FoW ? !FoW->bFogDisabled : true;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("FOG OF WAR"), bFoWOn ? TEXT("ENABLED") : TEXT("REVEALED"), PX + 504.f, SY, 170.f, 44.f, MousePos, bFoWOn, true, FLinearColor(0.28f, 0.84f, 0.96f));
        RegisterClickRect(PX + 504.f, SY, 170.f, 44.f, TEXT("ToggleFoW"));

        SY += 54.f;
        const UWW3CommandRouterSubsystem* Router = W ? W->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr;
        const bool bClassicProf = (Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic);
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("CONTROL PROFILE"), bClassicProf ? TEXT("ZERO HOUR CLASSIC") : TEXT("MODERN WASD"), PX + 24.f, SY, 315.f, 42.f, MousePos, bClassicProf, true, FLinearColor(0.94f, 0.76f, 0.28f));
        RegisterClickRect(PX + 24.f, SY, 315.f, 42.f, TEXT("ToggleProfile"));

        const int32 MouseSch = PC->GetActiveMouseScheme();
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("MOUSE SCHEME"), MouseSch == 1 ? TEXT("CLASSIC LMB ORDERS") : TEXT("STANDARD RMB ORDERS"), PX + 354.f, SY, 320.f, 42.f, MousePos, MouseSch == 1, true, FLinearColor(0.36f, 0.88f, 0.98f));
        RegisterClickRect(PX + 354.f, SY, 320.f, 42.f, TEXT("ToggleMouseScheme"));

        const float FootY = PY + PanelH - 64.f;
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("< BACK TO WAR ROOM"), TEXT(""), PX + 24.f, FootY, 210.f, 44.f, MousePos, false, true, FLinearColor(0.55f, 0.60f, 0.65f));
        RegisterClickRect(PX + 24.f, FootY, 210.f, 44.f, TEXT("MenuBack"));
        FWW3TacticalHUDHelper::DrawTacticalButton(Canvas, TEXT("RESUME BATTLE"), TEXT("Apply & Return"), PX + PanelW - 234.f, FootY, 210.f, 44.f, MousePos, true, true, FLinearColor(0.24f, 0.92f, 0.44f));
        RegisterClickRect(PX + PanelW - 234.f, FootY, 210.f, 44.f, TEXT("MenuResume"));
    }
}
