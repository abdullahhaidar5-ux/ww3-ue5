#include "WW3MainMenuPlayerController.h"
#include "WW3MainMenuGameMode.h"
#include "WW3GameInstance.h"
#include "WW3.h"
#include "WW3FX.h"
#include "WW3FeatureGate.h"
#include "WW3MapAuthoring.h"
#include "WW3CommonMenuWidget.h"
#include "WW3AudioSubsystem.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

AWW3MainMenuPlayerController::AWW3MainMenuPlayerController()
{
    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Default;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;
    PrimaryActorTick.bCanEverTick = true;
}

void AWW3MainMenuPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (InputComponent)
    {
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWW3MainMenuPlayerController::HandleEscapePressed);
    }
}

void AWW3MainMenuPlayerController::BeginPlay()
{
    Super::BeginPlay();

    ConsoleCommand(TEXT("DisableAllScreenMessages"), false);

    // Allow automated 500v500 stress test / playtest / Wave & P9 verification CLI flags to transition cleanly into WW3_Main (non-Release only)
    if (WW3DebugCli::Param(TEXT("WW3StressTest500")) ||
        WW3DebugCli::Param(TEXT("WW3Playtest")) ||
        WW3DebugCli::Contains(TEXT("WW3VerifyWave")) ||
        WW3DebugCli::Param(TEXT("WW3VerifyP9")))
    {
        UGameplayStatics::OpenLevel(this, TEXT("/Game/Maps/WW3_Main"));
        return;
    }

    UWorld* W = GetWorld();

    // Detect authored theater sectors (e.g. L_DesertStorm) to frame a wide cinematic low-angle desert vista (24..28 deg, arm 4200 cm)
    bHasAuthoredVista = false;
    if (W)
    {
        bool bFoundCompound = false;
        bool bFoundOasis = false;
        FVector CompoundLoc = FVector::ZeroVector;
        FVector OasisLoc = FVector::ZeroVector;
        for (TActorIterator<AWW3SectorVolume> It(W); It; ++It)
        {
            const AWW3SectorVolume* Vol = *It;
            if (!IsValid(Vol)) continue;
            bHasAuthoredVista = true;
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
            VistaFocusBase = CompoundLoc + FVector(900.f, -550.f, 110.f);
            if (bFoundOasis)
            {
                const FVector ToOasis = OasisLoc - CompoundLoc;
                VistaBaseYawDeg = FMath::RadiansToDegrees(FMath::Atan2(ToOasis.Y, ToOasis.X)) + 8.f;
            }
        }
        else if (W->GetMapName().Contains(TEXT("DesertStorm"), ESearchCase::IgnoreCase))
        {
            bHasAuthoredVista = true;
            VistaFocusBase = FVector(-14600.f, 400.f, 460.f);
            VistaBaseYawDeg = -38.f;
        }
    }

    if (AWW3CameraPawn* Cam = Cast<AWW3CameraPawn>(GetPawn()))
    {
        if (bHasAuthoredVista)
        {
            Cam->SetActorLocation(VistaFocusBase);
            Cam->SetActorRotation(FRotator(0.f, VistaBaseYawDeg, 0.f));
            if (Cam->Arm)
            {
                Cam->Arm->TargetArmLength = 4200.f;
                Cam->Arm->SetRelativeRotation(FRotator(-26.f, 0.f, 0.f));
            }
        }
        else
        {
            Cam->SetActorLocation(FVector(360.f, -120.f, 95.f));
            if (Cam->Arm)
            {
                Cam->Arm->TargetArmLength = 2100.f;
                Cam->Arm->SetRelativeRotation(FRotator(-25.5f, 0.f, 0.f));
            }
            Cam->SetActorRotation(FRotator(0.f, 20.f, 0.f));
        }
        SetViewTarget(Cam);
    }

    AWW3MainMenuGameMode* GM = W ? W->GetAuthGameMode<AWW3MainMenuGameMode>() : nullptr;
    UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance());

    MainMenuWidget = CreateWidget<UWW3CommonMenuWidget>(this, UWW3CommonMenuWidget::StaticClass());
    if (MainMenuWidget)
    {
        TArray<FName> Keys = GM ? GM->FactionKeys : TArray<FName>{ TEXT("IR"), TEXT("US") };
        TArray<FString> Names = GM ? GM->FactionDisplayNames : TArray<FString>{ TEXT("[IR] Iran"), TEXT("[US] United States") };
        TArray<FString> Maps = GM ? GM->MapNames : TArray<FString>{ TEXT("Straits of Thunder") };

        const FName DefaultP = GI ? GI->PendingMatch.PlayerFaction : FName(TEXT("IR"));
        const FName DefaultE = GI ? GI->PendingMatch.EnemyFaction : FName(TEXT("US"));
        const int32 DefaultMap = GI ? GI->PendingMatch.MapIndex : 0;

        if (W)
        {
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                if (GI)
                {
                    Aud->MasterVolume = GI->MasterVolume;
                    Aud->MusicVolume = GI->MusicVolume;
                    Aud->SFXVolume = GI->SFXVolume;
                    Aud->VOVolume = GI->VoiceVolume;
                    Aud->ApplyMixVolumes();
                }
                Aud->SetActiveFaction(DefaultP);
            }
        }

        MainMenuWidget->SetPauseMenuMode(false);
        MainMenuWidget->ConfigureMenuData(Keys, Names, Maps, false, DefaultP, DefaultE, DefaultMap);

        if (GI)
        {
            MainMenuWidget->SyncSettingsState(
                GI->MasterVolume, GI->MusicVolume, GI->SFXVolume, GI->VoiceVolume,
                GI->QualityPreset, GI->bShadowsEnabled, GI->bWeatherFxEnabled, GI->bVSyncEnabled,
                GI->bEdgeScrollEnabled, GI->bConfineMouseToWindow, GI->bDeselectAfterOrder);
            MainMenuWidget->SetControlProfileIdx(GI->ControlProfileIdx);
            MainMenuWidget->SetSavedMatches(GI->ListSavedMatches());
        }

        TWeakObjectPtr<AWW3MainMenuPlayerController> WeakPC(this);
        TWeakObjectPtr<UWW3GameInstance> WeakGI(GI);
        TWeakObjectPtr<UWorld> WeakW(W);

        MainMenuWidget->OnLaunchMatch.BindLambda([WeakPC, WeakGI, WeakW](const FWW3MenuLaunchRequest& Req)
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
            if (!UWW3FeatureGate::IsVisible(RequiredModeFeature))
            {
                UE_LOG(LogTemp, Warning, TEXT("WW3_MENU_LAUNCH_BLOCKED: Mode=%d (%s) is gated out on channel=%s"),
                    Req.ModeIndex, *RequiredModeFeature.ToString(),
                    *UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetEffectiveChannel()));
                return;
            }

            int32 ResolvedMapIndex = Req.MapIndex;
            FString TargetLevel = TEXT("/Game/Maps/WW3_Main");
            FString OpenOptions;
            if (!UWW3CuratedMapConfig::ShouldUseLegacyMaps())
            {
                TArray<FWW3CuratedMapEntry> VisibleMaps;
                UWW3CuratedMapConfig::GetVisibleCuratedMaps(VisibleMaps);
                if (VisibleMaps.Num() > 0)
                {
                    ResolvedMapIndex = VisibleMaps.IsValidIndex(Req.MapIndex) ? Req.MapIndex : 0;
                    if (!Req.LevelPath.IsEmpty())
                    {
                        const FString& ChosenPath = VisibleMaps[ResolvedMapIndex].LevelPath;
                        if (!ChosenPath.IsEmpty() && FPackageName::DoesPackageExist(ChosenPath))
                        {
                            TargetLevel = ChosenPath;
                            OpenOptions = TEXT("game=/Script/WW3.WW3GameMode");
                        }
                    }
                }
            }

            const int32 ResolvedPlayerCountMode = UWW3FeatureGate::IsVisible(TEXT("TeamSizes")) ? Req.PlayerCountMode : 0;

            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->PendingMatch.bConfigured = true;
                Inst->PendingMatch.ModeIndex = Req.ModeIndex;
                Inst->PendingMatch.PlayerFaction = Req.PlayerFaction;
                Inst->PendingMatch.EnemyFaction = Req.EnemyFaction;
                Inst->PendingMatch.MapIndex = ResolvedMapIndex;
                Inst->PendingMatch.Difficulty = Req.Difficulty;
                Inst->PendingMatch.AIStyle = static_cast<EWW3AIStyle>(FMath::Clamp(Req.AIStyleIndex, 0, 6));
                Inst->PendingMatch.ConditionIndex = Req.ConditionIndex;
                Inst->PendingMatch.SeasonIndex = Req.SeasonIndex;
                Inst->PendingMatch.PlayerCountMode = ResolvedPlayerCountMode;
                Inst->PendingMatch.MassUnitsPerSide = Req.MassUnitsPerSide;
                Inst->PendingMatch.MissionIndex = Req.MissionIndex;
                Inst->PendingMatch.bFogOfWar = Req.bFogOfWar;
                Inst->PendingMatch.LevelPath = TargetLevel;
                Inst->PendingMatch.LoadSlotName.Reset();
            }
            if (UWorld* World = WeakW.Get())
            {
                if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                {
                    Aud->PlayUISFX(TEXT("confirm"), 0.75f);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("WW3_MENU_LAUNCH_MATCH: Mode=%d Player=%s Enemy=%s Map=%d Level=%s Mass=%d"),
                Req.ModeIndex, *Req.PlayerFaction.ToString(), *Req.EnemyFaction.ToString(), ResolvedMapIndex, *TargetLevel, Req.MassUnitsPerSide);
            if (AWW3MainMenuPlayerController* Self = WeakPC.Get())
            {
                UGameplayStatics::OpenLevel(Self, FName(*TargetLevel), true, OpenOptions);
            }
        });

        MainMenuWidget->OnLoadMatchRequested.BindLambda([WeakPC, WeakGI, WeakW](const FWW3SaveSlotSummary& Slot)
        {
            if (!UWW3FeatureGate::IsVisible(TEXT("Continue")) && !UWW3FeatureGate::IsVisible(TEXT("LoadGame")))
            {
                UE_LOG(LogTemp, Warning, TEXT("WW3_MENU_LOAD_BLOCKED: Continue/LoadGame gated out on channel=%s"),
                    *UWW3FeatureGate::ChannelToString(UWW3FeatureGate::GetEffectiveChannel()));
                return;
            }

            UWW3GameInstance* Inst = WeakGI.Get();
            FWW3SaveSlotSummary LoadedSummary = Slot;
            FString SavedLevelPath;
            FName SavedMapId = NAME_None;
            int32 SavedConditionIndex = 1;
            int32 SavedSeasonIndex = 0;
            bool bSavedFogOfWar = true;
            bool bHasSnapshotMeta = false;

            if (Inst && !Slot.SlotName.IsEmpty())
            {
                FWW3SaveSlotSummary DiskSummary;
                if (Inst->LoadMatchSummary(Slot.SlotName, DiskSummary) && DiskSummary.bValid)
                {
                    LoadedSummary = DiskSummary;
                }
                bHasSnapshotMeta = Inst->ReadSnapshotHeaderMeta(
                    LoadedSummary.SlotName,
                    SavedLevelPath,
                    SavedMapId,
                    SavedConditionIndex,
                    SavedSeasonIndex,
                    bSavedFogOfWar);
            }

            int32 ResolvedMapIndex = LoadedSummary.MapIndex;
            FString TargetLevel = TEXT("/Game/Maps/WW3_Main");
            FString OpenOptions;

            // 1) Prefer exact LevelPath persisted in the v2 snapshot header when package exists
            bool bResolvedLevel = false;
            if (!SavedLevelPath.IsEmpty() && FPackageName::DoesPackageExist(SavedLevelPath))
            {
                TargetLevel = SavedLevelPath;
                if (!TargetLevel.Equals(TEXT("/Game/Maps/WW3_Main"), ESearchCase::IgnoreCase))
                {
                    OpenOptions = TEXT("game=/Script/WW3.WW3GameMode");
                }
                bResolvedLevel = true;
            }

            // 2) Otherwise resolve via curated map registry (by MapId first, then MapIndex)
            if (!UWW3CuratedMapConfig::ShouldUseLegacyMaps())
            {
                if (!bResolvedLevel && !SavedMapId.IsNone())
                {
                    FWW3CuratedMapEntry EntryById;
                    if (UWW3CuratedMapConfig::FindCuratedMapById(SavedMapId, EntryById)
                        && !EntryById.LevelPath.IsEmpty()
                        && FPackageName::DoesPackageExist(EntryById.LevelPath))
                    {
                        TargetLevel = EntryById.LevelPath;
                        if (!TargetLevel.Equals(TEXT("/Game/Maps/WW3_Main"), ESearchCase::IgnoreCase))
                        {
                            OpenOptions = TEXT("game=/Script/WW3.WW3GameMode");
                        }
                        bResolvedLevel = true;
                    }
                }

                TArray<FWW3CuratedMapEntry> VisibleMaps;
                UWW3CuratedMapConfig::GetVisibleCuratedMaps(VisibleMaps);
                if (VisibleMaps.Num() > 0)
                {
                    bool bMatchedIdx = false;
                    if (!SavedMapId.IsNone())
                    {
                        for (int32 i = 0; i < VisibleMaps.Num(); ++i)
                        {
                            if (VisibleMaps[i].Id == SavedMapId)
                            {
                                ResolvedMapIndex = i;
                                bMatchedIdx = true;
                                break;
                            }
                        }
                    }
                    if (!bMatchedIdx)
                    {
                        ResolvedMapIndex = VisibleMaps.IsValidIndex(LoadedSummary.MapIndex) ? LoadedSummary.MapIndex : 0;
                    }
                    if (!bResolvedLevel)
                    {
                        const FString& ChosenPath = VisibleMaps[ResolvedMapIndex].LevelPath;
                        if (!ChosenPath.IsEmpty() && FPackageName::DoesPackageExist(ChosenPath))
                        {
                            TargetLevel = ChosenPath;
                            if (!TargetLevel.Equals(TEXT("/Game/Maps/WW3_Main"), ESearchCase::IgnoreCase))
                            {
                                OpenOptions = TEXT("game=/Script/WW3.WW3GameMode");
                            }
                        }
                    }
                }
            }

            if (Inst)
            {
                Inst->PendingMatch.bConfigured = true;
                Inst->PendingMatch.PlayerFaction = LoadedSummary.PlayerFaction;
                Inst->PendingMatch.EnemyFaction = LoadedSummary.EnemyFaction;
                Inst->PendingMatch.MapIndex = ResolvedMapIndex;
                Inst->PendingMatch.Difficulty = LoadedSummary.Difficulty;
                Inst->PendingMatch.ModeIndex = LoadedSummary.ModeIndex;
                Inst->PendingMatch.MissionIndex = LoadedSummary.MissionIndex;
                if (bHasSnapshotMeta)
                {
                    Inst->PendingMatch.ConditionIndex = SavedConditionIndex;
                    Inst->PendingMatch.SeasonIndex = SavedSeasonIndex;
                    Inst->PendingMatch.bFogOfWar = bSavedFogOfWar;
                }
                Inst->PendingMatch.LevelPath = TargetLevel;
                Inst->PendingMatch.LoadSlotName = LoadedSummary.SlotName;
            }
            if (UWorld* World = WeakW.Get())
            {
                if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                {
                    Aud->PlayUISFX(TEXT("confirm"), 0.75f);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("WW3_MENU_LOAD_MATCH: Slot=%s Player=%s Enemy=%s Map=%d Level=%s Mode=%d Diff=%d FullSnapshot=%d"),
                *LoadedSummary.SlotName, *LoadedSummary.PlayerFaction.ToString(), *LoadedSummary.EnemyFaction.ToString(),
                ResolvedMapIndex, *TargetLevel, LoadedSummary.ModeIndex, LoadedSummary.Difficulty,
                (Inst && Inst->HasFullBattleSnapshot(LoadedSummary.SlotName)) ? 1 : 0);
            if (AWW3MainMenuPlayerController* Self = WeakPC.Get())
            {
                UGameplayStatics::OpenLevel(Self, FName(*TargetLevel), true, OpenOptions);
            }
        });

        MainMenuWidget->OnAudioChanged.BindLambda([WeakGI, WeakW](float Master, float Music, float Sfx, float Voice)
        {
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->MasterVolume = Master;
                Inst->MusicVolume = Music;
                Inst->SFXVolume = Sfx;
                Inst->VoiceVolume = Voice;
                Inst->SaveUserSettingsToDisk();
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

        MainMenuWidget->OnGraphicsChanged.BindLambda([WeakGI](int32 Quality, bool bShadows, bool bWeather, bool bVSync)
        {
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->ApplyGraphicsSettings(Quality, bShadows, bWeather, bVSync);
                Inst->SaveUserSettingsToDisk();
            }
        });

        MainMenuWidget->OnControlsChanged.BindLambda([WeakGI, WeakPC](bool bEdgeScroll, bool bConfineMouse, bool bDeselectAfterOrder)
        {
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->bEdgeScrollEnabled = bEdgeScroll;
                Inst->bConfineMouseToWindow = bConfineMouse;
                Inst->bDeselectAfterOrder = bDeselectAfterOrder;
                Inst->SaveUserSettingsToDisk();
            }
            if (AWW3MainMenuPlayerController* Self = WeakPC.Get())
            {
                FInputModeGameAndUI Mode;
                Mode.SetLockMouseToViewportBehavior(bConfineMouse ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
                Mode.SetHideCursorDuringCapture(false);
                Self->SetInputMode(Mode);
            }
        });

        MainMenuWidget->OnControlProfileChanged.BindLambda([WeakGI](int32 ProfileIdx)
        {
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->ControlProfileIdx = FMath::Clamp(ProfileIdx, 0, 1);
                Inst->SaveUserSettingsToDisk();
            }
        });

        MainMenuWidget->AddToViewport(50);
        MainMenuWidget->SetVisibility(ESlateVisibility::Visible);
        MainMenuWidget->ActivateWidget();

        // UI-focused input mode with visible mouse cursor (Esc & clicks work reliably without trapping input)
        FInputModeGameAndUI InputMode;
        InputMode.SetWidgetToFocus(MainMenuWidget->TakeWidget());
        InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        InputMode.SetHideCursorDuringCapture(false);
        SetInputMode(InputMode);
        SetShowMouseCursor(true);

        FString ParityReport;
        const bool bParity = MainMenuWidget->VerifyBrowserMenuParity(ParityReport);
        const int32 StackDepth = MainMenuWidget->GetCommonUIStackDepth();
        const int32 SaveCount = GI ? GI->ListSavedMatches().Num() : 0;
        const FString BootReport = FString::Printf(
            TEXT("WW3_BOOT_TO_MAIN_MENU=PASS\nMap=%s\nGameMode=AWW3MainMenuGameMode\nPlayerController=AWW3MainMenuPlayerController\nCommonUI=UWW3CommonMenuWidget\nCommonUIStackDepth=%d\nScreen=TopLevel\nCursorVisible=%d\nFactions=%d\nMaps=%d\nSavedMatches=%d\nMenuParity=%s (%s)\n"),
            *W->GetMapName(),
            StackDepth,
            bShowMouseCursor ? 1 : 0,
            Keys.Num(),
            Maps.Num(),
            SaveCount,
            bParity ? TEXT("PASS") : TEXT("WARN"),
            *ParityReport);
        FFileHelper::SaveStringToFile(BootReport, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs/WW3_BootVerify.txt")));
        UE_LOG(LogTemp, Display, TEXT("WW3_MAIN_MENU_ACTIVE: CommonUI=UWW3CommonMenuWidget StackDepth=%d Screen=TopLevel Cursor=Visible Saves=%d Parity=%s (%s)"),
            StackDepth, SaveCount, bParity ? TEXT("PASS") : TEXT("WARN"), *ParityReport);

#if WW3_CHANNEL < 2
        FString DumpPath;
        if (WW3DebugCli::Value(TEXT("WW3DumpVisibleMenu="), DumpPath))
        {
            DumpPath.TrimQuotesInline();
            MainMenuWidget->DumpVisibleMenuJson(DumpPath);
            FPlatformMisc::RequestExit(false);
            return;
        }

        FString SnapPath;
        if (WW3DebugCli::Value(TEXT("WW3SnapMenu="), SnapPath))
        {
            SnapPath.TrimQuotesInline();
            if (!SnapPath.IsEmpty())
            {
                const FString SnapDir = FPaths::GetPath(SnapPath);
                if (!SnapDir.IsEmpty())
                {
                    IFileManager::Get().MakeDirectory(*SnapDir, true);
                }
                PendingSnapMenuPath = SnapPath;
                SnapMenuCountdownFrames = 15;
                bSnapMenuRequested = false;
            }
        }
#endif
    }
}

void AWW3MainMenuPlayerController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

#if WW3_CHANNEL < 2
    if (!PendingSnapMenuPath.IsEmpty())
    {
        if (!bSnapMenuRequested)
        {
            if (--SnapMenuCountdownFrames <= 0)
            {
                bSnapMenuRequested = true;
                SnapMenuCountdownFrames = 120;
                FScreenshotRequest::RequestScreenshot(PendingSnapMenuPath, /*bInShowUI=*/true, /*bAddUniqueSuffix=*/false);
                UE_LOG(LogTemp, Display, TEXT("WW3_SNAP_MENU_REQUESTED: %s"), *PendingSnapMenuPath);
            }
        }
        else
        {
            --SnapMenuCountdownFrames;
            if ((!FScreenshotRequest::IsScreenshotRequested() && IFileManager::Get().FileExists(*PendingSnapMenuPath)) || SnapMenuCountdownFrames <= 0)
            {
                UE_LOG(LogTemp, Display, TEXT("WW3_SNAP_MENU_DONE: exists=%d path=%s"),
                    IFileManager::Get().FileExists(*PendingSnapMenuPath) ? 1 : 0, *PendingSnapMenuPath);
                PendingSnapMenuPath.Reset();
                FPlatformMisc::RequestExit(false);
                return;
            }
        }
    }
#endif

    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->TickAudio(DeltaSeconds, true, 0, false);
        }
    }

    // Smooth slow cinematic low-angle camera drift (24..28 deg pitch)
    if (AWW3CameraPawn* Cam = Cast<AWW3CameraPawn>(GetPawn()))
    {
        DioramaTimeSec += FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
        if (bHasAuthoredVista)
        {
            const float YawDeg = VistaBaseYawDeg + FMath::Sin(DioramaTimeSec * 0.065f) * 7.5f;
            const float PitchDeg = -(26.0f + FMath::Sin(DioramaTimeSec * 0.095f + 0.4f) * 1.8f); // 24.2..27.8 deg
            const float ArmLen = 4200.f + FMath::Cos(DioramaTimeSec * 0.075f) * 120.f;
            const float DriftRad = FMath::DegreesToRadians(YawDeg);
            const FVector TargetLoc = VistaFocusBase + FVector(FMath::Cos(DriftRad) * 160.f, FMath::Sin(DriftRad) * 160.f, 0.f);

            Cam->SetActorLocation(TargetLoc);
            Cam->SetActorRotation(FRotator(0.f, YawDeg, 0.f));
            if (Cam->Arm)
            {
                Cam->Arm->TargetArmLength = ArmLen;
                Cam->Arm->SetRelativeRotation(FRotator(PitchDeg, 0.f, 0.f));
            }
        }
        else
        {
            DioramaOrbitDeg = 18.f + FMath::Sin(DioramaTimeSec * 0.085f) * 20.f;
            const float DriftYawRad = FMath::DegreesToRadians(DioramaOrbitDeg);
            const float PitchDeg = -(25.8f + FMath::Sin(DioramaTimeSec * 0.11f + 0.65f) * 1.9f); // 23.9..27.7 deg
            const float ArmLen = 2100.f + FMath::Cos(DioramaTimeSec * 0.07f) * 110.f;

            const FVector TargetLoc(
                340.f + FMath::Cos(DriftYawRad) * 260.f,
                -80.f + FMath::Sin(DriftYawRad) * 210.f,
                95.f + FMath::Sin(DioramaTimeSec * 0.14f) * 14.f);

            Cam->SetActorLocation(TargetLoc);
            Cam->SetActorRotation(FRotator(0.f, DioramaOrbitDeg + 8.f, 0.f));
            if (Cam->Arm)
            {
                Cam->Arm->TargetArmLength = ArmLen;
                Cam->Arm->SetRelativeRotation(FRotator(PitchDeg, 0.f, 0.f));
            }
        }
    }
}

void AWW3MainMenuPlayerController::HandleEscapePressed()
{
    if (MainMenuWidget)
    {
        MainMenuWidget->HandleBackOrEscape();
    }
}
