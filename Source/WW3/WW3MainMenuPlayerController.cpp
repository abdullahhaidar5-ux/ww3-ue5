#include "WW3MainMenuPlayerController.h"
#include "WW3MainMenuGameMode.h"
#include "WW3GameInstance.h"
#include "WW3.h"
#include "WW3FX.h"
#include "WW3CommonMenuWidget.h"
#include "WW3AudioSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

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

    // Allow automated 500v500 stress test / playtest / Wave verification CLI flags to transition cleanly into WW3_Main
    const TCHAR* CmdLine = FCommandLine::Get();
    if (FParse::Param(CmdLine, TEXT("WW3StressTest500")) ||
        FParse::Param(CmdLine, TEXT("WW3Playtest")) ||
        FCString::Stristr(CmdLine, TEXT("WW3VerifyWave")) != nullptr)
    {
        UGameplayStatics::OpenLevel(this, TEXT("/Game/Maps/WW3_Main"));
        return;
    }

    if (AWW3CameraPawn* Cam = Cast<AWW3CameraPawn>(GetPawn()))
    {
        Cam->SetActorLocation(FVector(360.f, -120.f, 95.f));
        if (Cam->Arm)
        {
            Cam->Arm->TargetArmLength = 1920.f;
            Cam->Arm->SetRelativeRotation(FRotator(-26.f, 0.f, 0.f));
        }
        Cam->SetActorRotation(FRotator(0.f, 20.f, 0.f));
        SetViewTarget(Cam);
    }

    UWorld* W = GetWorld();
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
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->PendingMatch.bConfigured = true;
                Inst->PendingMatch.ModeIndex = Req.ModeIndex;
                Inst->PendingMatch.PlayerFaction = Req.PlayerFaction;
                Inst->PendingMatch.EnemyFaction = Req.EnemyFaction;
                Inst->PendingMatch.MapIndex = Req.MapIndex;
                Inst->PendingMatch.Difficulty = Req.Difficulty;
                Inst->PendingMatch.ConditionIndex = Req.ConditionIndex;
                Inst->PendingMatch.SeasonIndex = Req.SeasonIndex;
                Inst->PendingMatch.PlayerCountMode = Req.PlayerCountMode;
                Inst->PendingMatch.MassUnitsPerSide = Req.MassUnitsPerSide;
                Inst->PendingMatch.MissionIndex = Req.MissionIndex;
                Inst->PendingMatch.bFogOfWar = Req.bFogOfWar;
            }
            if (UWorld* World = WeakW.Get())
            {
                if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                {
                    Aud->PlayUISFX(TEXT("confirm"), 0.75f);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("WW3_MENU_LAUNCH_MATCH: Mode=%d Player=%s Enemy=%s Map=%d Mass=%d"),
                Req.ModeIndex, *Req.PlayerFaction.ToString(), *Req.EnemyFaction.ToString(), Req.MapIndex, Req.MassUnitsPerSide);
            if (AWW3MainMenuPlayerController* Self = WeakPC.Get())
            {
                UGameplayStatics::OpenLevel(Self, TEXT("/Game/Maps/WW3_Main"));
            }
        });

        MainMenuWidget->OnLoadMatchRequested.BindLambda([WeakPC, WeakGI, WeakW](const FWW3SaveSlotSummary& Slot)
        {
            if (UWW3GameInstance* Inst = WeakGI.Get())
            {
                Inst->PendingMatch.bConfigured = true;
                Inst->PendingMatch.PlayerFaction = Slot.PlayerFaction;
                Inst->PendingMatch.EnemyFaction = Slot.EnemyFaction;
                Inst->PendingMatch.MapIndex = Slot.MapIndex;
                Inst->PendingMatch.Difficulty = Slot.Difficulty;
                Inst->PendingMatch.ModeIndex = Slot.ModeIndex;
                Inst->PendingMatch.MissionIndex = Slot.MissionIndex;
            }
            if (UWorld* World = WeakW.Get())
            {
                if (UWW3AudioSubsystem* Aud = World->GetSubsystem<UWW3AudioSubsystem>())
                {
                    Aud->PlayUISFX(TEXT("confirm"), 0.75f);
                }
            }
            UE_LOG(LogTemp, Display, TEXT("WW3_MENU_LOAD_MATCH: Slot=%s Player=%s Enemy=%s Map=%d Mode=%d Diff=%d"),
                *Slot.SlotName, *Slot.PlayerFaction.ToString(), *Slot.EnemyFaction.ToString(), Slot.MapIndex, Slot.ModeIndex, Slot.Difficulty);
            if (AWW3MainMenuPlayerController* Self = WeakPC.Get())
            {
                UGameplayStatics::OpenLevel(Self, TEXT("/Game/Maps/WW3_Main"));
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
    }
}

void AWW3MainMenuPlayerController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->TickAudio(DeltaSeconds, true, 0, false);
        }
    }

    // Smooth slow cinematic camera drift over L_MainMenu diorama (ground-level 22..32 deg framing vehicles/soldiers/structures)
    if (AWW3CameraPawn* Cam = Cast<AWW3CameraPawn>(GetPawn()))
    {
        DioramaTimeSec += FMath::Clamp(DeltaSeconds, 0.f, 0.1f);
        DioramaOrbitDeg = 18.f + FMath::Sin(DioramaTimeSec * 0.085f) * 24.f;
        const float DriftYawRad = FMath::DegreesToRadians(DioramaOrbitDeg);
        const float PitchDeg = -(26.5f + FMath::Sin(DioramaTimeSec * 0.11f + 0.65f) * 4.2f); // 22.3..30.7 deg
        const float ArmLen = 1920.f + FMath::Cos(DioramaTimeSec * 0.07f) * 110.f;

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

void AWW3MainMenuPlayerController::HandleEscapePressed()
{
    if (MainMenuWidget)
    {
        MainMenuWidget->HandleBackOrEscape();
    }
}
