#include "WW3PlayerController.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3GameInstance.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3HUD.h"
#include "WW3FeatureGate.h"
#include "WW3CommonMenuWidget.h"
#include "WW3ProjectileActor.h"
#include "Camera/CameraComponent.h"
#include "Kismet/GameplayStatics.h"
#include "WW3AISubsystem.h"
#include "WW3AudioSubsystem.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "WW3PathfindingSubsystem.h"
#include "InputCoreTypes.h"
#include "CollisionQueryParams.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"
#include "Kismet/KismetSystemLibrary.h"
#include "WW3TerritorySubsystem.h"
#include "WW3TownEconomySubsystem.h"
#include "WW3VfxDirector.h"
#include "WW3MassBattleSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3ScaleTable.h"
#include "WW3CombatMechanics.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"

namespace
{
    template <typename TGM>
    auto CallValidateBuildingPlacement(TGM* GM, int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg, FString& OutFailReason, int)
        -> decltype(GM->ValidateBuildingPlacement(TeamId, BuildingKey, WorldLoc, YawDeg, OutFailReason))
    {
        return GM->ValidateBuildingPlacement(TeamId, BuildingKey, WorldLoc, YawDeg, OutFailReason);
    }

    template <typename TGM>
    auto CallValidateBuildingPlacement(TGM* GM, int32 TeamId, FName BuildingKey, const FVector& WorldLoc, float YawDeg, FString& OutFailReason, long)
        -> decltype(GM->ValidateBuildingPlacement(TeamId, BuildingKey, WorldLoc, YawDeg, &OutFailReason))
    {
        return GM->ValidateBuildingPlacement(TeamId, BuildingKey, WorldLoc, YawDeg, &OutFailReason);
    }
}

AWW3PlayerController::AWW3PlayerController()
{
    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Default;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bTickEvenWhenPaused = true;
    bShouldPerformFullTickWhenPaused = true;
}

AWW3GameMode* AWW3PlayerController::GetWW3GM() const
{
    UWorld* W = GetWorld();
    return W ? W->GetAuthGameMode<AWW3GameMode>() : nullptr;
}

AWW3CameraPawn* AWW3PlayerController::GetCamPawn() const
{
    return Cast<AWW3CameraPawn>(GetPawn());
}

FVector AWW3PlayerController::GetCameraFocusWorld() const
{
    const AWW3CameraPawn* Cam = GetCamPawn();
    return Cam ? Cam->GetActorLocation() : FVector::ZeroVector;
}

void AWW3PlayerController::BeginPlay()
{
    Super::BeginPlay();
    InitEnhancedInputMappings();
    const UWW3GameInstance* InitGI = Cast<UWW3GameInstance>(GetGameInstance());
    FInputModeGameAndUI Mode;
    Mode.SetLockMouseToViewportBehavior((InitGI && InitGI->bConfineMouseToWindow) ? EMouseLockMode::LockAlways : EMouseLockMode::DoNotLock);
    Mode.SetHideCursorDuringCapture(false);
    SetInputMode(Mode);

    if (AWW3CameraPawn* Cam = GetCamPawn())
    {
        DesiredArmLength = DefaultArmLength;
        SavedArmLengthBeforeGenView = DefaultArmLength;
        if (Cam->Arm)
        {
            Cam->Arm->bDoCollisionTest = false; // RTS camera must never yank into terrain/bridges/landmarks on hilly maps!
            Cam->Arm->TargetArmLength = DesiredArmLength;
            Cam->Arm->SetRelativeRotation(FRotator(DefaultPitchDeg, 0.f, 0.f));
        }
        SetViewTarget(Cam);
    }
    JumpCameraToHQ();
    ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
    bAutoPlaytest = WW3DebugCli::Param(TEXT("WW3Playtest"));
    if (bAutoPlaytest)
    {
        PlaytestStage = 0;
        PlaytestTimer = 0.f;
        PlaytestLog = TEXT("=== WW3 LIVE PLAYTEST DIAGNOSTIC LOG ===\n");
    }

    bAuditAllFactions = WW3DebugCli::Param(TEXT("WW3AuditAllFactions"));
    bAuditWorldMaps   = WW3DebugCli::Param(TEXT("WW3AuditWorldMaps"));
    bAuditExitOnDone  = WW3DebugCli::Param(TEXT("WW3AuditExit"));
    bShowcaseRealism  = WW3DebugCli::Param(TEXT("WW3ShowcaseRealism"));
    WW3DebugCli::Value(TEXT("WW3ShowcaseMap="), ShowcaseMapPrefix);
    if (!ShowcaseMapPrefix.IsEmpty())
    {
        bShowcaseRealism = true;
    }
    if (bShowcaseRealism)
    {
        ShowcaseRealismStage = 0;
        ShowcaseRealismTimer = 0.f;
        ShowcaseDrones.Reset();
        ShowcaseEnemyTarget.Reset();
    }
    if (bAuditAllFactions || bAuditWorldMaps)
    {
        AuditIndex = 0;
        AuditSubStage = 0;
        AuditTimer = 0.f;
        AuditFrameSum = 0.f;
        AuditFrames = 0;
        bAuditResApplied = false;
        AuditFactionJsonEntries.Reset();
        AuditMapJsonEntries.Reset();
    }

    if (UWorld* W = GetWorld())
    {
        FActorSpawnParameters P;
        P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GhostActor = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P);
        if (GhostActor)
        {
            GhostMesh = NewObject<UStaticMeshComponent>(GhostActor, TEXT("GhostMesh"));
            GhostActor->SetRootComponent(GhostMesh);
            GhostMesh->RegisterComponent();
            GhostMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            GhostMesh->CastShadow = false;
            if (AWW3GameMode* GM = GetWW3GM())
            {
                GhostMesh->SetStaticMesh(GM->CubeMesh);
                if (UMaterialInterface* BPMat = GM->GetBlueprintMaterial())
                {
                    GhostMID = UMaterialInstanceDynamic::Create(BPMat, this);
                    GhostMesh->SetMaterial(0, GhostMID);
                }
            }
            GhostActor->SetActorHiddenInGame(true);
        }
    }
}

void AWW3PlayerController::InitEnhancedInputMappings()
{
    ULocalPlayer* LP = GetLocalPlayer();
    if (!LP) return;
    UEnhancedInputLocalPlayerSubsystem* InputSys = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    if (!InputSys) return;

    if (!RTSInputContext)
    {
        RTSInputContext = NewObject<UInputMappingContext>(this, TEXT("IMC_WW3_RTS"));
        auto MakeKeyAction = [&](TObjectPtr<UInputAction>& OutAction, const TCHAR* Name, const FKey& Key)
        {
            OutAction = NewObject<UInputAction>(this, Name);
            OutAction->ValueType = EInputActionValueType::Boolean;
            RTSInputContext->MapKey(OutAction, Key);
        };
        MakeKeyAction(IA_ZoomIn,        TEXT("IA_WW3_ZoomIn"),        EKeys::MouseScrollUp);
        MakeKeyAction(IA_ZoomOut,       TEXT("IA_WW3_ZoomOut"),       EKeys::MouseScrollDown);
        MakeKeyAction(IA_ResetNorth,    TEXT("IA_WW3_ResetNorth"),    EKeys::Home);
        MakeKeyAction(IA_JumpHQ,        TEXT("IA_WW3_JumpHQ"),        EKeys::H);
        MakeKeyAction(IA_Stop,          TEXT("IA_WW3_Stop"),          EKeys::X);
        MakeKeyAction(IA_DigIn,         TEXT("IA_WW3_DigIn"),         EKeys::I);
        MakeKeyAction(IA_LeaderAbility, TEXT("IA_WW3_LeaderAbility"), EKeys::E);
        MakeKeyAction(IA_GeneralPower,  TEXT("IA_WW3_GeneralPower"),  EKeys::B);
        MakeKeyAction(IA_SupplyOverlay, TEXT("IA_WW3_SupplyOverlay"), EKeys::L);
        MakeKeyAction(IA_Superweapon,   TEXT("IA_WW3_Superweapon"),   EKeys::F6);
        MakeKeyAction(IA_PauseMenu,     TEXT("IA_WW3_PauseMenu"),     EKeys::Escape);
        if (IA_PauseMenu) IA_PauseMenu->bTriggerWhenPaused = true;
    }

    InputSys->AddMappingContext(RTSInputContext, 0);

    if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
    {
        if (IA_ZoomIn)        EIC->BindAction(IA_ZoomIn,        ETriggerEvent::Started, this, &AWW3PlayerController::OnZoomIn);
        if (IA_ZoomOut)       EIC->BindAction(IA_ZoomOut,       ETriggerEvent::Started, this, &AWW3PlayerController::OnZoomOut);
        if (IA_ResetNorth)    EIC->BindAction(IA_ResetNorth,    ETriggerEvent::Started, this, &AWW3PlayerController::OnResetCameraYaw);
        if (IA_JumpHQ)        EIC->BindAction(IA_JumpHQ,        ETriggerEvent::Started, this, &AWW3PlayerController::JumpCameraToHQ);
        if (IA_Stop)          EIC->BindAction(IA_Stop,          ETriggerEvent::Started, this, &AWW3PlayerController::OnKeyXPressed);
        if (IA_DigIn)         EIC->BindAction(IA_DigIn,         ETriggerEvent::Started, this, &AWW3PlayerController::OrderSelectedDigIn);
        if (IA_LeaderAbility) EIC->BindAction(IA_LeaderAbility, ETriggerEvent::Started, this, &AWW3PlayerController::ActivateLeaderAbility);
        if (IA_GeneralPower)  EIC->BindAction(IA_GeneralPower,  ETriggerEvent::Started, this, &AWW3PlayerController::BeginGeneralPowerTargeting);
        if (IA_SupplyOverlay) EIC->BindAction(IA_SupplyOverlay, ETriggerEvent::Started, this, &AWW3PlayerController::ToggleSupplyOverlay);
        if (IA_Superweapon)   EIC->BindAction(IA_Superweapon,   ETriggerEvent::Started, this, &AWW3PlayerController::BeginSuperweaponTargeting);
        if (IA_PauseMenu)     EIC->BindAction(IA_PauseMenu,     ETriggerEvent::Started, this, &AWW3PlayerController::ToggleMainMenu);
    }
}

void AWW3PlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (!InputComponent) return;

    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWW3PlayerController::OnLeftPressed).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AWW3PlayerController::OnLeftReleased).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AWW3PlayerController::OnRightPressed);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AWW3PlayerController::OnRightReleased);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AWW3PlayerController::OnMiddlePressed);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &AWW3PlayerController::OnMiddleReleased);
    InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AWW3PlayerController::JumpToLastAlert);
    InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AWW3PlayerController::OnKeyRPressed);
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AWW3PlayerController::BeginAttackMoveTargeting);
    InputComponent->BindKey(EKeys::Z, IE_Pressed, this, &AWW3PlayerController::ScatterSelectedUnits);
    InputComponent->BindKey(EKeys::A, IE_Pressed, this, &AWW3PlayerController::OnKeyAPressed);
    InputComponent->BindKey(EKeys::S, IE_Pressed, this, &AWW3PlayerController::OnKeySPressed);
    InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AWW3PlayerController::OrderSelectedPopSmoke);
    InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AWW3PlayerController::SelectAllSameTypeOnScreen);
    InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AWW3PlayerController::SellSelectedBuilding);
    InputComponent->BindKey(EKeys::O, IE_Pressed, this, &AWW3PlayerController::ToggleRepairSelectedBuilding);
    InputComponent->BindKey(EKeys::BackSpace, IE_Pressed, this, &AWW3PlayerController::CancelLastQueueOnSelected);
    InputComponent->BindKey(EKeys::Delete, IE_Pressed, this, &AWW3PlayerController::CancelLastQueueOnSelected);
    InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AWW3PlayerController::BeginGuardAreaTargeting);
    InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AWW3PlayerController::BeginAirborneTargeting);
    InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &AWW3PlayerController::BeginAreaRepairTargeting);
    InputComponent->BindKey(EKeys::N, IE_Pressed, this, &AWW3PlayerController::BeginBunkerBusterTargeting);
    InputComponent->BindKey(EKeys::J, IE_Pressed, this, &AWW3PlayerController::BeginNationPowerTargeting);
    InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AWW3PlayerController::OnTabPressed);
    InputComponent->BindKey(EKeys::Tilde, IE_Pressed, this, &AWW3PlayerController::CycleVisionMode);
    InputComponent->BindKey(EKeys::F8, IE_Pressed, this, &AWW3PlayerController::TogglePhotoMode);
    InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AWW3PlayerController::ToggleDoctrinePanel);
    InputComponent->BindKey(EKeys::U, IE_Pressed, this, &AWW3PlayerController::ToggleAutoBuildPanel);
    InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AWW3PlayerController::SwitchCommandSide);
    InputComponent->BindKey(EKeys::F2, IE_Pressed, this, &AWW3PlayerController::ToggleEncyclopediaPanel);
    InputComponent->BindKey(EKeys::F3, IE_Pressed, this, &AWW3PlayerController::ToggleMedalsProfilePanel);
    InputComponent->BindKey(EKeys::F4, IE_Pressed, this, &AWW3PlayerController::ToggleMapEditor);
    InputComponent->BindKey(EKeys::F5, IE_Pressed, this, &AWW3PlayerController::QuickSaveBattle);
    InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AWW3PlayerController::ToggleStageFreeze);
    InputComponent->BindKey(EKeys::F9, IE_Pressed, this, &AWW3PlayerController::QuickLoadBattle);
    InputComponent->BindKey(EKeys::Comma, IE_Pressed, this, &AWW3PlayerController::PingAttackAtCursor);
    InputComponent->BindKey(EKeys::Period, IE_Pressed, this, &AWW3PlayerController::PingDefendAtCursor);
    InputComponent->BindKey(EKeys::Slash, IE_Pressed, this, &AWW3PlayerController::PingMoveAtCursor);
    InputComponent->BindKey(EKeys::Apostrophe, IE_Pressed, this, &AWW3PlayerController::ToggleDrawLineMode);
    InputComponent->BindKey(EKeys::Semicolon, IE_Pressed, this, &AWW3PlayerController::ClearMapDrawings);
    InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AWW3PlayerController::ToggleMatchPause).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Equals, IE_Pressed, this, &AWW3PlayerController::OnZoomIn);
    InputComponent->BindKey(EKeys::Add, IE_Pressed, this, &AWW3PlayerController::OnZoomIn);
    InputComponent->BindKey(EKeys::Hyphen, IE_Pressed, this, &AWW3PlayerController::OnZoomOut);
    InputComponent->BindKey(EKeys::Subtract, IE_Pressed, this, &AWW3PlayerController::OnZoomOut);
    InputComponent->BindKey(EKeys::Zero, IE_Pressed, this, &AWW3PlayerController::OnNum0);
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AWW3PlayerController::OnNum1);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AWW3PlayerController::OnNum2);
    InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AWW3PlayerController::OnNum3);
    InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AWW3PlayerController::OnNum4);
    InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AWW3PlayerController::OnNum5);
    InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AWW3PlayerController::OnNum6);
    InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AWW3PlayerController::OnNum7);
    InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AWW3PlayerController::OnNum8);
    InputComponent->BindKey(EKeys::Nine, IE_Pressed, this, &AWW3PlayerController::OnNum9);

    // Fallback bindings if EnhancedInputComponent is unavailable
    if (!Cast<UEnhancedInputComponent>(InputComponent))
    {
        InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AWW3PlayerController::OnZoomIn);
        InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AWW3PlayerController::OnZoomOut);
        InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AWW3PlayerController::OnResetCameraYaw);
        InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AWW3PlayerController::JumpCameraToHQ);
        InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AWW3PlayerController::OnKeyXPressed);
        InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AWW3PlayerController::OrderSelectedDigIn);
        InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AWW3PlayerController::ActivateLeaderAbility);
        InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AWW3PlayerController::BeginGeneralPowerTargeting);
        InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AWW3PlayerController::ToggleSupplyOverlay);
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWW3PlayerController::ToggleMainMenu).bExecuteWhenPaused = true;
        InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AWW3PlayerController::BeginSuperweaponTargeting);
    }
}

void AWW3PlayerController::Tick(float Dt)
{
    Super::Tick(Dt);
    PruneSelection();
    UpdateCamera(Dt);

    if (IsCtrlDown() && WasInputKeyJustPressed(EKeys::A))
    {
        SelectAllCombatUnits();
    }

    if (bIsBoxSelecting)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY)) BoxCurrent = FVector2D(MX, MY);
    }

    TraceCursorGround(CursorWorld);
    if (bRightDraggingLine)
    {
        RightDragEndWorld = CursorWorld;
    }

    if (OrderMarkerTimer > 0.f) OrderMarkerTimer = FMath::Max(0.f, OrderMarkerTimer - Dt);
    if (StatusMessageTimer > 0.f) StatusMessageTimer = FMath::Max(0.f, StatusMessageTimer - Dt);

    UpdateCursorModeSync();
    UpdateGhost();
    if (bAutoPlaytest) TickAutoPlaytest(Dt);
    else if (bAuditAllFactions) TickAuditAllFactions(Dt);
    else if (bAuditWorldMaps) TickAuditWorldMaps(Dt);
    else if (bShowcaseRealism) TickShowcaseRealism(Dt);
}

void AWW3PlayerController::UpdateCamera(float Dt)
{
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!Cam) return;

    const AWW3GameMode* GM = GetWW3GM();

    // Freeze camera cleanly in place when in-game Pause Menu is open (no jarring auto-orbit while paused!)
    if (GM && GM->bInMainMenu)
    {
        if (Cam->Camera)
        {
            Cam->Camera->SetRelativeLocation(FVector::ZeroVector);
        }
        return;
    }

    // Missile Ride-Cam: gimbal-safe tracking of live launched Superweapon / Silo Missile!
    // Preserves LastRideCamYaw (with gentle orbital sweep) during straight-+Z vertical cold-launch,
    // then smoothly tracks horizontal velocity yaw once Speed2D > 120 cm/s (ZERO gimbal spin!).
    if (GM && GM->bRideMissileArmed && GM->ActiveRideMissile.IsValid())
    {
        AWW3ProjectileActor* Msl = GM->ActiveRideMissile.Get();
        if (!bRidingMissile)
        {
            bRidingMissile = true;
            LastRideCamYaw = CameraYaw;
        }
        const FVector MPos = Msl->GetActorLocation();
        const FVector MVel = Msl->GetVelocityUU();
        const float Speed2D = static_cast<float>(FVector2D(MVel.X, MVel.Y).Size());
        if (Speed2D > 120.f)
        {
            const float TargetYaw = static_cast<float>(FMath::RadiansToDegrees(FMath::Atan2(MVel.Y, MVel.X)));
            const float DeltaYaw = FRotator::NormalizeAxis(TargetYaw - LastRideCamYaw);
            LastRideCamYaw = FRotator::NormalizeAxis(LastRideCamYaw + DeltaYaw * FMath::Clamp(Dt * 6.5f, 0.f, 1.f));
        }
        else
        {
            // Straight-vertical silo climb: smoothly orbit around the ascending missile without gimbal flip
            LastRideCamYaw = FRotator::NormalizeAxis(LastRideCamYaw + 22.f * Dt);
        }
        Cam->SetActorLocation(FMath::VInterpTo(Cam->GetActorLocation(), MPos, Dt, 14.f));
        Cam->SetActorRotation(FRotator(0.f, LastRideCamYaw, 0.f));
        if (Cam->Arm)
        {
            const float TargetArm = (Speed2D <= 120.f) ? 1150.f : 920.f;
            const float TargetPitch = (Speed2D <= 120.f) ? -14.f : -22.f;
            Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, TargetArm, Dt, 8.f);
            Cam->Arm->SetRelativeRotation(FMath::RInterpTo(Cam->Arm->GetRelativeRotation(), FRotator(TargetPitch, 0.f, 0.f), Dt, 6.f));
        }
        return;
    }
    bRidingMissile = false;

    // Full 360-degree Yaw Orbit + Full Up/Down Pitch Tilt (ground-level horizon to straight top-down!)
    // Supports: Middle-Mouse Drag, Q + Mouse Move (or Q / Shift+Q key spin), PageUp/PageDown, [ / ], Shift+Wheel!
    // (Bare Alt no longer hijacks camera orbit so Alt+Right-Click cleanly queues Zero Hour waypoints.)
    const bool bQHeld = IsInputKeyDown(EKeys::Q);
    static bool bWasKeyOrbit = false;

    if (bQHeld)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            if (!bWasKeyOrbit)
            {
                RotateAnchor = FVector2D(MX, MY);
                bWasKeyOrbit = true;
            }
            else
            {
                const float DX = MX - RotateAnchor.X;
                const float DY = MY - RotateAnchor.Y;
                if (FMath::Abs(DX) > 0.25f || FMath::Abs(DY) > 0.25f)
                {
                    CameraYaw += DX * MouseYawSensitivity * 1.15f;
                    ManualPitchOffset = FMath::Clamp(ManualPitchOffset - DY * 0.28f, -65.f, 75.f);
                    RotateAnchor = FVector2D(MX, MY);
                }
                else if (bQHeld)
                {
                    const float Dir = IsInputKeyDown(EKeys::LeftShift) ? -1.f : 1.f;
                    CameraYaw += Dir * YawRotateSpeed * Dt;
                }
            }
        }
    }
    else
    {
        bWasKeyOrbit = false;
    }

    if (bPhotoMode && IsInputKeyDown(EKeys::E))
    {
        CameraYaw -= YawRotateSpeed * Dt;
    }

    // PageUp / PageDown and [ / ] full vertical pitch tilt (from -89 deg top-down to +12 deg ground-level look-up!)
    if (IsInputKeyDown(EKeys::PageUp) || IsInputKeyDown(EKeys::LeftBracket))
        ManualPitchOffset = FMath::Clamp(ManualPitchOffset + 52.f * Dt, -65.f, 75.f);
    if (IsInputKeyDown(EKeys::PageDown) || IsInputKeyDown(EKeys::RightBracket))
        ManualPitchOffset = FMath::Clamp(ManualPitchOffset - 52.f * Dt, -65.f, 75.f);

    if (bRotatingCamera)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            CameraYaw += (MX - RotateAnchor.X) * MouseYawSensitivity * 1.15f;
            ManualPitchOffset = FMath::Clamp(ManualPitchOffset - (MY - RotateAnchor.Y) * 0.28f, -65.f, 75.f);
            RotateAnchor = FVector2D(MX, MY);
        }
    }
    // Ctrl+MMB pan & empty Right-drag rapid scroll
    if (bPanningWithMouse || bRightPanning)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            const FVector2D Delta = FVector2D(MX, MY) - PanAnchor;
            PanAnchor = FVector2D(MX, MY);
            if (!Delta.IsNearlyZero())
            {
                const FRotator YawRot(0.f, CameraYaw, 0.f);
                const FVector Fwd = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
                const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
                const float Sens = FMath::Clamp(DesiredArmLength / 3200.f, 0.6f, 3.0f) * (bRightPanning ? 7.5f : 5.5f);
                FVector Loc = Cam->GetActorLocation() + (Fwd * Delta.Y - Right * Delta.X) * Sens;
                Loc.X = FMath::Clamp(Loc.X, -22000.f, 22000.f);
                Loc.Y = FMath::Clamp(Loc.Y, -16000.f, 16000.f);
                Cam->SetActorLocation(FVector(Loc.X, Loc.Y, Cam->GetActorLocation().Z));
            }
        }
    }
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && GM->bTestRangeAutoOrbit && !bRotatingCamera)
    {
        CameraYaw += 14.f * Dt;
    }

    CameraYaw = FRotator::NormalizeAxis(CameraYaw);

    // Subtle combat explosion camera micro-shake + Cycle 6 proximity-attenuated damped spring offset (<= 18 cm, 0.35s decay)
    UWorld* W = GetWorld();
    const float NowSec = W ? W->TimeSeconds : 0.f;
    ShakeTrauma = FMath::Max(0.f, ShakeTrauma - Dt * 2.4f);
    const float ShakeAmt = ShakeTrauma * ShakeTrauma;
    const float ShakePitch = (ShakeAmt > 0.005f) ? FMath::Sin(NowSec * 55.f) * ShakeAmt * 1.4f : 0.f;
    const float ShakeRoll  = (ShakeAmt > 0.005f) ? FMath::Cos(NowSec * 63.f) * ShakeAmt * 1.2f : 0.f;

    FVector TacticalShakeOffset = FVector::ZeroVector;
    if (TacticalShakeTimer > 0.f && TacticalShakeAmplitude > 0.05f && !bPhotoMode && !bAuditAllFactions && !bAuditWorldMaps)
    {
        TacticalShakeTimer = FMath::Max(0.f, TacticalShakeTimer - Dt);
        const float Elapsed = FMath::Max(0.f, TacticalShakeDuration - TacticalShakeTimer);
        const float Decay = (TacticalShakeDuration > KINDA_SMALL_NUMBER)
            ? (TacticalShakeTimer / TacticalShakeDuration) * FMath::Exp(-4.5f * Elapsed)
            : 0.f;
        TacticalShakePhase += Dt * 62.f;
        const float Amp = FMath::Clamp(TacticalShakeAmplitude * Decay, 0.f, 18.f);
        TacticalShakeOffset = FVector(
            0.f,
            FMath::Sin(TacticalShakePhase * 1.13f) * Amp,
            FMath::Cos(TacticalShakePhase * 0.89f) * Amp * 0.78f);
        if (TacticalShakeTimer <= 0.f)
        {
            TacticalShakeAmplitude = 0.f;
        }
    }
    if (Cam->Camera)
    {
        Cam->Camera->SetRelativeLocation(TacticalShakeOffset);
    }

    Cam->SetActorRotation(FRotator(0.f, CameraYaw, 0.f));

    // Full 360 Yaw + CoH-style zoom-coupled pitch curve (-20 deg low cinematic to -47 deg default to -58 deg high tactical)
    if (Cam->Arm)
    {
        const float TargetLen = bGeneralsView ? 17200.f : DesiredArmLength;
        Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, TargetLen, Dt, 10.f);
        const float ZoomAlpha = FMath::Clamp((Cam->Arm->TargetArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
        const float DefaultAlpha = FMath::Clamp((DefaultArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.05f, 0.95f);
        const float PitchFrac = FMath::Clamp((DefaultPitchDeg - LowPitchDeg) / FMath::Min(-1.f, HighPitchDeg - LowPitchDeg), 0.05f, 0.95f);
        const float PitchExp = FMath::Clamp(FMath::Loge(PitchFrac) / FMath::Loge(DefaultAlpha), 0.20f, 3.0f);
        const float BasePitch = bGeneralsView ? -78.f : FMath::Lerp(LowPitchDeg, HighPitchDeg, FMath::Pow(ZoomAlpha, PitchExp));
        const float FinalPitch = FMath::Clamp(BasePitch + ManualPitchOffset, -89.f, 12.f);
        Cam->Arm->SetRelativeRotation(FRotator(FinalPitch + ShakePitch, 0.f, ShakeRoll));

        // Follow sculpted DEM terrain elevation + gently lift pivot above ground when tilted low so the RTS camera rides smoothly over hills (Arab Salim, Khyber, Gibraltar)!
        Cam->Arm->bDoCollisionTest = false;
        const float LowAngleLift = FMath::GetMappedRangeValueClamped(FVector2D(-20.f, 8.f), FVector2D(0.f, 260.f), FinalPitch);
        FVector CurLoc = Cam->GetActorLocation();
        float GroundZ = 0.f;
        if (UWorld* CW = GetWorld())
        {
            if (UWW3PathfindingSubsystem* PS = CW->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
            {
                GroundZ = FMath::Clamp(PS->SampleTerrainHeightZ(CurLoc, true), -40.f, 800.f);
            }
        }
        CurLoc.Z = FMath::FInterpTo(CurLoc.Z, GroundZ + LowAngleLift, Dt, 8.f);
        Cam->SetActorLocation(CurLoc);
    }

    // WASD (ModernWASD) + Arrow keys + screen-edge pan
    const UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    const bool bClassicProfile = (Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic);
    float FwdInput = 0.f, RightInput = 0.f;
    if ((!bClassicProfile && IsInputKeyDown(EKeys::W)) || IsInputKeyDown(EKeys::Up))    FwdInput += 1.f;
    if ((!bClassicProfile && IsInputKeyDown(EKeys::S)) || IsInputKeyDown(EKeys::Down))  FwdInput -= 1.f;
    if ((!bClassicProfile && IsInputKeyDown(EKeys::D)) || IsInputKeyDown(EKeys::Right)) RightInput += 1.f;
    if ((!bClassicProfile && IsInputKeyDown(EKeys::A)) || IsInputKeyDown(EKeys::Left))  RightInput -= 1.f;

    const UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance());
    const bool bEdgeOn = GI ? GI->bEdgeScrollEnabled : true;
    const float ScrollK = GI ? FMath::Clamp(GI->CameraScrollSpeedScale, 0.4f, 2.5f) : 1.0f;

    int32 SX = 0, SY = 0;
    float MX = 0.f, MY = 0.f;
    GetViewportSize(SX, SY);
    if (bEdgeOn && !bIsBoxSelecting && !bRotatingCamera && SX > 0 && SY > 0 && GetMousePosition(MX, MY))
    {
        if (MX <= EdgePanMargin)              RightInput -= 1.f;
        else if (MX >= SX - EdgePanMargin)    RightInput += 1.f;
        if (MY <= EdgePanMargin)              FwdInput += 1.f;
        else if (MY >= SY - EdgePanMargin)    FwdInput -= 1.f;
    }

    if (!FMath::IsNearlyZero(FwdInput) || !FMath::IsNearlyZero(RightInput))
    {
        const FRotator YawRot(0.f, CameraYaw, 0.f);
        const FVector Fwd = FRotationMatrix(YawRot).GetUnitAxis(EAxis::X);
        const FVector Right = FRotationMatrix(YawRot).GetUnitAxis(EAxis::Y);
        FVector Dir = Fwd * FwdInput + Right * RightInput;
        Dir.Z = 0.f;
        Dir.Normalize();
        const float ZoomScale = FMath::Clamp(DesiredArmLength / 4800.f, 0.45f, 2.2f);
        FVector Loc = Cam->GetActorLocation() + Dir * PanSpeed * ScrollK * ZoomScale * Dt;
        Loc.X = FMath::Clamp(Loc.X, -22000.f, 22000.f);
        Loc.Y = FMath::Clamp(Loc.Y, -16000.f, 16000.f);
        Loc.Z = Cam->GetActorLocation().Z;
        Cam->SetActorLocation(Loc);
    }
}

void AWW3PlayerController::UpdateGhost()
{
    if (!GhostActor || !GhostMesh) return;
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->bInMainMenu)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }

    // Test Range click-to-spawn building preview ghost directly at CursorWorld!
    const bool bIsPlaceBuilding = (CommandMode == EWW3CommandMode::PlaceBuilding);
    const bool bIsTestRangeBldGhost = !bIsPlaceBuilding
        && CommandMode == EWW3CommandMode::Normal
        && GM->MatchMode == EWW3MatchMode::TestRange
        && GM->bTestRangeClickToSpawn
        && !GM->bTestRangeSettingBluePin
        && !GM->bTestRangeSettingRedPin
        && GM->bTestRangePendingIsBuilding
        && !GM->TestRangePendingSpawnKey.IsNone();

    if (!bIsPlaceBuilding && !bIsTestRangeBldGhost)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }

    if (bIsTestRangeBldGhost)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()); Hud && Hud->IsPointOverHUD(FVector2D(MX, MY)))
            {
                GhostActor->SetActorHiddenInGame(true);
                return;
            }
        }
    }

    const int32 ActiveGhostTeam = bIsPlaceBuilding ? PlayerTeam : FMath::Clamp(GM->TestRangeSpawnTeam, 0, 1);
    const FName ActiveBldKey = bIsPlaceBuilding ? PendingBuildingKey : GM->TestRangePendingSpawnKey;
    const FWW3FactionDef* F = GM->GetTeamFaction(ActiveGhostTeam);
    const FWW3EntityDef* D = F ? F->Buildings.Find(ActiveBldKey) : nullptr;
    if (!D) { GhostActor->SetActorHiddenInGame(true); return; }

    // Swap ghost mesh to actual building 3D mesh with translucent CoH3 Fresnel blueprint shader!
    const FName CacheKey = FName(*FString::Printf(TEXT("%d_%s"), ActiveGhostTeam, *ActiveBldKey.ToString()));
    if (LastGhostBuildingKey != CacheKey)
    {
        LastGhostBuildingKey = CacheKey;
        UStaticMesh* BldMesh = !D->MeshKey.IsEmpty() ? GM->ResolveMesh(D->MeshKey, NAME_None) : nullptr;
        GhostMesh->SetStaticMesh(BldMesh ? BldMesh : GM->CubeMesh.Get());
        if (GhostMID)
        {
            const int32 N = GhostMesh->GetNumMaterials();
            for (int32 i = 0; i < N; ++i) GhostMesh->SetMaterial(i, GhostMID);
        }
    }

    const FVector TargetPos = bIsPlaceBuilding
        ? FVector(
            FMath::RoundToFloat(static_cast<float>(CursorWorld.X) / 100.f) * 100.f,
            FMath::RoundToFloat(static_cast<float>(CursorWorld.Y) / 100.f) * 100.f,
            CursorWorld.Z)
        : CursorWorld;
    const float ActiveYaw = bIsPlaceBuilding ? BuildGhostYawDeg : (ActiveGhostTeam == 0 ? 0.f : 180.f);
    const float TargetDim = FWW3ScaleTable::ResolveBuildingSizeCm(ActiveBldKey, D->Footprint);
    if (bIsPlaceBuilding)
    {
        PlacementFailReason.Reset();
        bPlacementValid = CallValidateBuildingPlacement(GM, PlayerTeam, ActiveBldKey, TargetPos, ActiveYaw, PlacementFailReason, 0);
    }
    else
    {
        bPlacementValid = true;
    }
    GhostActor->SetActorHiddenInGame(false);
    GhostActor->SetActorRotation(FRotator(0.f, ActiveYaw, 0.f));

    if (UStaticMesh* M = GhostMesh->GetStaticMesh())
    {
        const FBox B = M->GetBounds().GetBox();
        const FVector Sz = B.GetSize();
        const float MaxH = FMath::Max3<float>(static_cast<float>(Sz.X), static_cast<float>(Sz.Y), 1.f);
        const float Sc = TargetDim / MaxH;
        const float BotZ = static_cast<float>(B.Min.Z) * Sc;
        GhostMesh->SetRelativeScale3D(FVector(Sc));
        GhostActor->SetActorLocation(FVector(TargetPos.X, TargetPos.Y, TargetPos.Z - BotZ + 8.f));
    }
    if (GhostMID)
    {
        const FLinearColor GhostCol = bIsTestRangeBldGhost
            ? (ActiveGhostTeam == 0 ? FLinearColor(0.24f, 0.78f, 1.0f, 0.55f) : FLinearColor(1.0f, 0.30f, 0.22f, 0.55f))
            : (bPlacementValid ? FLinearColor(0.18f, 0.96f, 0.42f, 0.55f) : FLinearColor(0.98f, 0.20f, 0.16f, 0.55f));
        GhostMID->SetVectorParameterValue(TEXT("Color"), GhostCol);
    }
}

bool AWW3PlayerController::TraceCursorGround(FVector& OutPoint, AWW3Entity** OutEntity, AActor** OutActor) const
{
    if (OutEntity) *OutEntity = nullptr;
    if (OutActor) *OutActor = nullptr;
    UWorld* W = GetWorld();
    if (!W) return false;
    FVector Orig, Dir;
    if (!DeprojectMousePositionToWorld(Orig, Dir)) return false;
    FHitResult Hit;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(WW3Cursor), false);
    if (W->LineTraceSingleByChannel(Hit, Orig, Orig + Dir * 150000.f, ECC_Visibility, Q))
    {
        OutPoint = Hit.ImpactPoint;
        if (OutEntity) *OutEntity = Cast<AWW3Entity>(Hit.GetActor());
        if (OutActor) *OutActor = Hit.GetActor();
        return true;
    }
    if (!FMath::IsNearlyZero(Dir.Z))
    {
        const float T = -Orig.Z / Dir.Z;
        if (T > 0.f && T < 150000.f) { OutPoint = Orig + Dir * T; return true; }
    }
    return false;
}

void AWW3PlayerController::OnZoomIn()
{
    if (IsShiftDown())
    {
        if (CommandMode == EWW3CommandMode::PlaceBuilding)
        {
            RotateBuildGhost(15.f);
            return;
        }
        ManualPitchOffset = FMath::Clamp(ManualPitchOffset + 6.f, -65.f, 75.f);
        return;
    }
    const UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance());
    const float ZMul = GI ? FMath::Clamp(GI->ZoomSpeedScale, 0.3f, 2.5f) : 1.0f;
    const float Sign = (GI && GI->bInvertZoomWheel) ? 1.f : -1.f;
    bGeneralsView = false;
    DesiredArmLength = FMath::Clamp(DesiredArmLength + Sign * ZoomStep * ZMul, MinArmLength, MaxArmLength);
}

void AWW3PlayerController::OnZoomOut()
{
    if (IsShiftDown())
    {
        if (CommandMode == EWW3CommandMode::PlaceBuilding)
        {
            RotateBuildGhost(-15.f);
            return;
        }
        ManualPitchOffset = FMath::Clamp(ManualPitchOffset - 6.f, -65.f, 75.f);
        return;
    }
    const UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance());
    const float ZMul = GI ? FMath::Clamp(GI->ZoomSpeedScale, 0.3f, 2.5f) : 1.0f;
    const float Sign = (GI && GI->bInvertZoomWheel) ? -1.f : 1.f;
    bGeneralsView = false;
    DesiredArmLength = FMath::Clamp(DesiredArmLength + Sign * ZoomStep * ZMul, MinArmLength, MaxArmLength);
}

void AWW3PlayerController::OnMiddlePressed()
{
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        // Middle-Mouse Drag = Full 360-degree Yaw Orbit + Up/Down Pitch Tilt (Ctrl+MMB pans!)
        if (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl))
        {
            PanAnchor = FVector2D(MX, MY);
            bPanningWithMouse = true;
        }
        else
        {
            RotateAnchor = FVector2D(MX, MY);
            bRotatingCamera = true;
        }
    }
}

void AWW3PlayerController::OnMiddleReleased()
{
    bRotatingCamera = false;
    bPanningWithMouse = false;
}

void AWW3PlayerController::OnResetCameraYaw()
{
    CameraYaw = 0.f;
    ManualPitchOffset = 0.f;
    bGeneralsView = false;
    ShowNotice(TEXT("Camera reset North-Up"), 1.5f);
}

void AWW3PlayerController::OnLeftPressed()
{
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        const FVector2D MousePos(MX, MY);
        // Let HUD buttons / Minimap / Main Menu consume click first, then block any HUD panel background/gap
        if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
        {
            if (Hud->HandleLeftClick(MousePos)) return;
            if (Hud->IsPointOverHUD(MousePos)) return;
        }
    }

    AWW3GameMode* GM = GetWW3GM();
    if (GM && GM->bInMainMenu) return;

    if (CommandMode == EWW3CommandMode::PlaceBuilding && GM)
    {
        FVector Pt;
        if (TraceCursorGround(Pt))
        {
            const FVector SnappedPt(
                FMath::RoundToFloat(Pt.X / 100.f) * 100.f,
                FMath::RoundToFloat(Pt.Y / 100.f) * 100.f,
                Pt.Z);
            FString FailReason;
            if (!CallValidateBuildingPlacement(GM, PlayerTeam, PendingBuildingKey, SnappedPt, BuildGhostYawDeg, FailReason, 0))
            {
                PlacementFailReason = FailReason;
                ShowNotice(FailReason.IsEmpty() ? TEXT("Invalid placement site") : FString::Printf(TEXT("Cannot build: %s"), *FailReason), 2.5f);
                return;
            }
            if (AWW3Entity* B = GM->TryPlaceBuildingRotated(PlayerTeam, PendingBuildingKey, SnappedPt, BuildGhostYawDeg))
            {
                if (!B->bConstructed)
                {
                    if (AWW3Entity* Dz = FindBestDozer()) { Dz->OrderBuild(B); }
                }
                ShowNotice(FString::Printf(TEXT("Constructing %s"), *B->Def.Name));
                if (!IsShiftDown()) CancelCommandMode();
            }
            else
            {
                ShowNotice(FailReason.IsEmpty() ? TEXT("Invalid placement site") : FString::Printf(TEXT("Cannot build: %s"), *FailReason), 2.5f);
            }
        }
        return;
    }

    // Unified Mouse Confirmation:
    // - PlaceBuilding is ALWAYS LMB confirm / RMB or Esc cancel.
    // - ALL other targeting modes: in MouseScheme 0 (Right-Click Orders), RMB confirms and LMB/Esc cancels cleanly;
    //   in MouseScheme 1 (Classic Left-Click), LMB confirms and RMB/Esc cancels.
    if (CommandMode != EWW3CommandMode::Normal && CommandMode != EWW3CommandMode::PlaceBuilding)
    {
        if (GetActiveMouseScheme() == 1)
        {
            FVector Pt;
            AWW3Entity* HitEnt = nullptr;
            if (TraceCursorGround(Pt, &HitEnt))
            {
                TryConfirmActiveCommandModeAt(Pt, HitEnt, IsShiftDown() || IsAltDown(), false);
            }
            else
            {
                CancelCommandMode();
            }
            return;
        }
        CancelCommandMode();
        ShowNotice(TEXT("Targeting cancelled"), 1.5f);
        return;
    }

    if (bPhotoMode)
    {
        RotateAnchor = FVector2D(MX, MY);
        bRotatingCamera = true;
        return;
    }

    if (GM && GM->MatchMode == EWW3MatchMode::TestRange)
    {
        if (GM->bTestRangeSettingBluePin || GM->bTestRangeSettingRedPin)
        {
            if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()); Hud && Hud->IsPointOverTestRangePanel())
            {
                return;
            }
            FVector Pt;
            if (TraceCursorGround(Pt))
            {
                if (GM->bTestRangeSettingBluePin)
                {
                    GM->TestRangeBlueSpawnPin = Pt;
                    GM->bTestRangeSettingBluePin = false;
                    ShowNotice(TEXT("BLUE Spawn Beacon moved!"), 2.f);
                }
                else
                {
                    GM->TestRangeRedSpawnPin = Pt;
                    GM->bTestRangeSettingRedPin = false;
                    ShowNotice(TEXT("RED Spawn Beacon moved!"), 2.f);
                }
            }
            return;
        }
        if (GM->bTestRangeClickToSpawn)
        {
            if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()); Hud && Hud->IsPointOverTestRangePanel())
            {
                return;
            }
            FVector Pt;
            if (TraceCursorGround(Pt))
            {
                const int32 N = GM->TestRangeSpawnKey(GM->TestRangeSpawnTeam, GM->TestRangePendingSpawnKey, GM->bTestRangePendingIsBuilding, GM->TestRangeSpawnCount, Pt);
                ShowNotice(FString::Printf(TEXT("Spawned %dx %s (%s) at cursor"), N, *GM->TestRangePendingSpawnKey.ToString(), GM->TestRangeSpawnTeam == 0 ? TEXT("BLUE") : TEXT("RED")), 1.8f);
            }
            return;
        }
    }

    if (GM && GM->bMapEditorActive)
    {
        FVector Pt;
        if (TraceCursorGround(Pt))
        {
            GM->ApplyEditorBrushAt(Pt);
            ShowNotice(FString::Printf(TEXT("Map Editor painted (%d props)"), GM->CustomMapProps.Num()), 1.4f);
        }
        return;
    }

    if (bDrawingMapLine)
    {
        FVector Pt;
        if (TraceCursorGround(Pt)) DrawLineStartWorld = Pt;
        return;
    }

    BoxStart = FVector2D(MX, MY);
    BoxCurrent = BoxStart;
    bIsBoxSelecting = true;
}

void AWW3PlayerController::OnLeftReleased()
{
    if (bPhotoMode) { bRotatingCamera = false; return; }
    if (bDrawingMapLine)
    {
        FVector EndPt;
        if (AWW3GameMode* GM = GetWW3GM(); GM && TraceCursorGround(EndPt) && FVector::Dist2D(DrawLineStartWorld, EndPt) > 120.f)
        {
            GM->AddMapStroke(DrawLineStartWorld, EndPt);
        }
        return;
    }
    if (!bIsBoxSelecting) return;
    bIsBoxSelecting = false;

    const float Drag = FVector2D::Distance(BoxStart, BoxCurrent);
    if (Drag < MinDragDist)
    {
        AWW3GameMode* GM = GetWW3GM();
        if (GetActiveMouseScheme() == 1 && !IsShiftDown() && GM && !GM->bInMainMenu)
        {
            FVector Pt;
            AWW3Entity* Direct = nullptr;
            AActor* DirectActor = nullptr;
            if (TraceCursorGround(Pt, &Direct, &DirectActor))
            {
                if (IsCtrlDown() && HasAnySelectedMobileUnits())
                {
                    IssueForceFireAt(Pt, Direct, IsAltDown());
                    return;
                }
                const bool bIsEnemy = Direct && Direct->IsAlive() && GM->AreEnemies(PlayerTeam, Direct->Team);
                const bool bIsBoardable = Direct && Direct->IsAlive() && Direct->Team == PlayerTeam &&
                    (Direct->Def.TransportCapacity > 0 || Direct->Def.bTunnelNetwork || Direct->Def.bMountainFortress);
                const bool bIsDozerBld = Direct && Direct->IsAlive() && Direct->Team == PlayerTeam && Direct->IsBuilding()
                    && (!Direct->bConstructed || Direct->Health < Direct->MaxHealth - 1.f);
                if (HasAnySelectedMobileUnits() && (!Direct || bIsEnemy || bIsBoardable || bIsDozerBld))
                {
                    IssueMoveOrAttackAt(Pt, Direct, false, Pt, Pt, true, IsAltDown(), DirectActor, false);
                    return;
                }
            }
        }
    }

    ApplySelection();
}

void AWW3PlayerController::OnRightPressed()
{
    AWW3GameMode* GM = GetWW3GM();
    if (GM && GM->bInMainMenu) return;

    // Check minimap right-click order, then block any other HUD panel right-click from leaking into the 3D world
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        const FVector2D MousePos(MX, MY);
        if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
        {
            if (Hud->HandleRightClick(MousePos))
            {
                return;
            }
            FVector MiniWorld;
            if (Hud->HandleMinimapRightClick(MousePos, MiniWorld))
            {
                if (CommandMode == EWW3CommandMode::PlaceBuilding)
                {
                    CancelCommandMode();
                    return;
                }
                if (CommandMode != EWW3CommandMode::Normal)
                {
                    if (GetActiveMouseScheme() == 1)
                    {
                        CancelCommandMode();
                    }
                    else
                    {
                        TryConfirmActiveCommandModeAt(MiniWorld, nullptr, IsShiftDown() || IsAltDown(), true);
                    }
                    return;
                }
                const bool bQueue = IsShiftDown() || IsAltDown();
                if (IsCtrlDown())
                {
                    IssueForceFireAt(MiniWorld, nullptr, bQueue);
                    return;
                }
                bool bIsDoubleGround = false;
                if (!bQueue)
                {
                    const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
                    bIsDoubleGround = (LastGroundRightClickTime > 0.0)
                        && ((NowSec - LastGroundRightClickTime) <= 0.42)
                        && (static_cast<float>(FVector::Dist2D(MiniWorld, LastGroundRightClickWorld)) <= 550.f);
                    LastGroundRightClickTime = NowSec;
                    LastGroundRightClickWorld = MiniWorld;
                }
                else
                {
                    LastGroundRightClickTime = 0.0;
                }
                IssueMoveOrAttackAt(MiniWorld, nullptr, false, MiniWorld, MiniWorld, !bIsDoubleGround, bQueue, nullptr, bIsDoubleGround);
                return;
            }
            if (Hud->IsPointOverHUD(MousePos))
            {
                return;
            }
        }
    }

    // Never silently disable Test Range Click-to-Spawn on Right-Click: RMB ALWAYS issues normal C&C Generals Attack/Move orders!
    // (Only cancel active Blue/Red Spawn Pin placement mode on RMB; use ESC or the Click Map button to toggle Click-to-Spawn.)
    if (GM && GM->MatchMode == EWW3MatchMode::TestRange && (GM->bTestRangeSettingBluePin || GM->bTestRangeSettingRedPin))
    {
        GM->bTestRangeSettingBluePin = false;
        GM->bTestRangeSettingRedPin = false;
        ShowNotice(TEXT("Spawn Beacon placement cancelled"), 1.6f);
        return;
    }
    if (CommandMode == EWW3CommandMode::PlaceBuilding)
    {
        CancelCommandMode();
        return;
    }
    if (CommandMode != EWW3CommandMode::Normal)
    {
        if (GetActiveMouseScheme() == 1)
        {
            CancelCommandMode();
            return;
        }
        FVector Pt;
        AWW3Entity* HitEnt = nullptr;
        if (TraceCursorGround(Pt, &HitEnt))
        {
            TryConfirmActiveCommandModeAt(Pt, HitEnt, IsShiftDown() || IsAltDown(), false);
        }
        else
        {
            CancelCommandMode();
        }
        return;
    }

    // Classic Left-Click scheme: RMB-drag pans camera, single RMB sets building rally or deselects!
    if (GetActiveMouseScheme() == 1)
    {
        if (GetMousePosition(MX, MY))
        {
            PanAnchor = FVector2D(MX, MY);
            RightPanStartPos = PanAnchor;
            bRightPanning = true;
            return;
        }
    }

    // Empty Right-Drag = Rapid Scroll Pan (ww3rts.pages.dev!)
    PruneSelection();
    UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    if (Selected.Num() == 0 && (!MassSys || MassSys->GetSelectedCount() == 0))
    {
        if (GetMousePosition(MX, MY))
        {
            PanAnchor = FVector2D(MX, MY);
            RightPanStartPos = PanAnchor;
            bRightPanning = true;
            return;
        }
    }

    FVector Pt;
    if (TraceCursorGround(Pt))
    {
        bRightDraggingLine = true;
        RightDragStartWorld = Pt;
        RightDragEndWorld = Pt;
    }
}

void AWW3PlayerController::OnRightReleased()
{
    if (bRightPanning)
    {
        bRightPanning = false;
        if (GetActiveMouseScheme() == 1)
        {
            float MX = 0.f, MY = 0.f;
            if (GetMousePosition(MX, MY) && FVector2D::Distance(RightPanStartPos, FVector2D(MX, MY)) < MinDragDist)
            {
                if (AWW3Entity* Bld = GetPrimarySelectedBuilding(); Bld && Selected.Num() == 1 && Bld->Def.Produces.Num() > 0)
                {
                    FVector Pt;
                    if (TraceCursorGround(Pt))
                    {
                        Bld->OrderMove(Pt);
                        ShowNotice(FString::Printf(TEXT("%s rally point set"), *Bld->Def.Name), 1.8f);
                        return;
                    }
                }
                ClearSelection();
            }
        }
        return;
    }
    if (!bRightDraggingLine) return;
    bRightDraggingLine = false;

    FVector Pt;
    AWW3Entity* HitEnt = nullptr;
    AActor* HitActor = nullptr;
    if (!TraceCursorGround(Pt, &HitEnt, &HitActor)) Pt = RightDragEndWorld;

    const bool bQueue = IsShiftDown() || IsAltDown();
    if (IsCtrlDown())
    {
        IssueForceFireAt(Pt, HitEnt, bQueue);
        return;
    }

    const float DragDistUU = static_cast<float>(FVector::Dist2D(RightDragStartWorld, Pt));
    const bool bLineDrag = !bQueue && (DragDistUU >= 320.f);
    AWW3GameMode* GM = GetWW3GM();
    const bool bIsEnemyHit = !bLineDrag && HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team);
    const bool bIsFriendlySpecialHit = !bLineDrag && HitEnt && HitEnt->IsAlive() && HitEnt->Team == PlayerTeam
        && (HitEnt->IsBuilding() || HitEnt->Def.TransportCapacity > 0 || HitEnt->Def.bTunnelNetwork || HitEnt->Def.bMountainFortress);
    bool bIsDoubleGround = false;
    if (!bLineDrag && !bQueue && !bIsEnemyHit && !bIsFriendlySpecialHit)
    {
        const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
        bIsDoubleGround = (LastGroundRightClickTime > 0.0)
            && ((NowSec - LastGroundRightClickTime) <= 0.42)
            && (static_cast<float>(FVector::Dist2D(Pt, LastGroundRightClickWorld)) <= 550.f);
        LastGroundRightClickTime = NowSec;
        LastGroundRightClickWorld = Pt;
    }
    else
    {
        LastGroundRightClickTime = 0.0;
    }

    IssueMoveOrAttackAt(
        bLineDrag ? (RightDragStartWorld + Pt) * 0.5f : Pt,
        bLineDrag ? nullptr : HitEnt,
        bLineDrag,
        RightDragStartWorld,
        Pt,
        !bIsDoubleGround,
        bQueue,
        bLineDrag ? nullptr : HitActor,
        bIsDoubleGround);
}

void AWW3PlayerController::IssueMoveOrAttackAt(const FVector& Pt, AWW3Entity* HitEnt, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd, bool bForceAttackMove, bool bQueueWaypoint, AActor* HitActor, bool bForceMoveOnly)
{
    PruneSelection();
    UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    TArray<uint32> MassIds;
    CollectSelectedMassIds(MassIds);
    const bool bHasMassSelection = MassIds.Num() > 0 || (MassSys && MassSys->GetSelectedCount() > 0);
    if (Selected.Num() == 0 && !bHasMassSelection) return;

    AWW3GameMode* GM = GetWW3GM();
    UWorld* W = GetWorld();
    const bool bAttackTarget = HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team);
    const bool bAttackMove = !bForceMoveOnly && (bForceAttackMove || (CommandMode == EWW3CommandMode::TargetAttackMove) || !bAttackTarget);

    if (bHasMassSelection && MassSys)
    {
        const EWW3MassOrderType MassOrd = bAttackMove ? EWW3MassOrderType::AttackMove : EWW3MassOrderType::Move;
        if (bLineFormation && !bQueueWaypoint)
        {
            MassSys->IssueOrderToSelected(MassOrd, Pt, 0, true, LineStart, LineEnd);
        }
        else if (MassIds.Num() > 0)
        {
            MassSys->IssueOrderToHandles(MassIds, MassOrd, Pt, 0, bQueueWaypoint, PlayerTeam);
        }
        else
        {
            MassSys->IssueOrderToSelected(MassOrd, Pt, 0, false, LineStart, LineEnd);
        }
    }

    LastOrderWorld = bAttackTarget ? HitEnt->GetActorLocation() : Pt;
    bLastOrderAttack = bAttackTarget || bAttackMove;
    bLastOrderMoveOnly = !bAttackTarget && bForceMoveOnly;
    OrderMarkerTimer = 0.85f;

    TArray<AWW3Entity*> MobileUnits;
    for (const TWeakObjectPtr<AWW3Entity>& WPtr : Selected)
    {
        AWW3Entity* E = WPtr.Get();
        if (!E || !E->IsAlive() || E->Team != PlayerTeam) continue;
        if (E->IsBuilding())
        {
            E->OrderMove(Pt);
            ShowNotice(FString::Printf(TEXT("%s rally point set"), *E->Def.Name), 2.f);
        }
        else
        {
            MobileUnits.Add(E);
        }
    }

    if (MobileUnits.Num() == 0)
    {
        if (bHasMassSelection)
        {
            if (bForceMoveOnly && !bAttackTarget)
            {
                bLastOrderMoveOnly = true;
                bLastOrderAttack = false;
                ShowNotice(TEXT("MOVE ONLY (bypassing enemies)"), 1.5f);
            }
            if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayUISFX(TEXT("confirm"), 0.45f);
            }
        }
        else
        {
            bLastOrderAttack = false;
            bLastOrderMoveOnly = false;
        }
        return;
    }

    // Tactile UI confirm audio (faction VO bark is now played directly by AWW3Entity::OrderMove!)
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayUISFX(TEXT("confirm"), 0.45f);
    }

    // Context-aware Garrison order into garrisonable buildings (IWW3Garrisonable or FWW3CombatMechanics::IsGarrisonableActor)
    if (HitActor && !bAttackTarget)
    {
        int32 GarCap = 0;
        const bool bImplementsGarrison = HitActor->GetClass()->ImplementsInterface(UWW3Garrisonable::StaticClass())
            && IWW3Garrisonable::Execute_CanBeGarrisoned(HitActor, PlayerTeam);
        const bool bCanGar = bImplementsGarrison || (FWW3CombatMechanics::IsGarrisonableActor(HitActor, &GarCap) && GarCap > 0);
        if (bCanGar)
        {
            int32 GarrisonedCount = 0;
            FString LastGarMsg;
            for (AWW3Entity* E : MobileUnits)
            {
                if (E && E->Def.Category == EWW3Category::Infantry && E->OrderGarrison(HitActor, &LastGarMsg))
                {
                    ++GarrisonedCount;
                }
            }
            if (GarrisonedCount > 0)
            {
                bLastOrderAttack = false;
                bLastOrderMoveOnly = false;
                ShowNotice(FString::Printf(TEXT("%d squad(s) moving to garrison"), GarrisonedCount), 2.2f);
                return;
            }
        }
    }

    // Context-aware Dozer Build / Repair on friendly unbuilt or damaged buildings!
    if (HitEnt && HitEnt->IsAlive() && HitEnt->Team == PlayerTeam && HitEnt->IsBuilding())
    {
        const bool bNeedsBuild = !HitEnt->bConstructed;
        const bool bNeedsRepair = HitEnt->bConstructed && (HitEnt->Health < HitEnt->MaxHealth - 1.f);
        if (bNeedsBuild || bNeedsRepair)
        {
            int32 AssignedDozers = 0;
            for (AWW3Entity* E : MobileUnits)
            {
                if (E && E->Def.Cls == TEXT("dozer"))
                {
                    if (bNeedsBuild) E->OrderBuild(HitEnt);
                    else             E->OrderRepairBuilding(HitEnt);
                    ++AssignedDozers;
                }
            }
            if (AssignedDozers > 0)
            {
                LastOrderWorld = HitEnt->GetActorLocation();
                bLastOrderAttack = false;
                bLastOrderMoveOnly = false;
                OrderMarkerTimer = 0.85f;
                ShowNotice(bNeedsBuild
                    ? FString::Printf(TEXT("Dozer(s) resuming construction of %s"), *HitEnt->Def.Name)
                    : FString::Printf(TEXT("Dozer(s) repairing %s"), *HitEnt->Def.Name), 2.2f);
                const bool bIsBoardableBld = (HitEnt->Def.TransportCapacity > 0 || HitEnt->Def.bTunnelNetwork || HitEnt->Def.bMountainFortress);
                if (AssignedDozers == MobileUnits.Num() || !bIsBoardableBld)
                {
                    return;
                }
            }
        }
    }

    // Context-aware Boarding into friendly Transports / Tunnel Networks / Mountain Fortresses!
    if (HitEnt && HitEnt->IsAlive() && HitEnt->Team == PlayerTeam &&
        (HitEnt->Def.TransportCapacity > 0 || HitEnt->Def.bTunnelNetwork || HitEnt->Def.bMountainFortress))
    {
        int32 Boarded = 0;
        FString LastMsg;
        for (AWW3Entity* E : MobileUnits)
        {
            if (E != HitEnt && E->TryBoardInto(HitEnt, &LastMsg)) ++Boarded;
        }
        if (Boarded > 0)
        {
            bLastOrderAttack = false;
            bLastOrderMoveOnly = false;
            ShowNotice(FString::Printf(TEXT("%d unit(s) entered %s"), Boarded, *HitEnt->Def.Name), 2.2f);
            return;
        }
    }

    // Context-aware Infiltrator (Spy) 5 Jobs when right-clicking an enemy target!
    if (bAttackTarget)
    {
        bool bHandledSpy = false;
        for (AWW3Entity* E : MobileUnits)
        {
            if (E->Def.bSpy)
            {
                FString Msg;
                E->TryExecuteSpyJob(HitEnt, &Msg);
                if (!Msg.IsEmpty()) ShowNotice(Msg, 3.2f);
                bHandledSpy = true;
            }
        }
        if (bHandledSpy) return;
        for (AWW3Entity* E : MobileUnits)
        {
            if (bQueueWaypoint) E->QueueWaypointOrder(EWW3MassOrderType::AttackTarget, HitEnt->GetActorLocation(), HitEnt);
            else E->OrderAttack(HitEnt);
        }
        return;
    }

    bool bHasCombatUnit = bHasMassSelection;
    for (const AWW3Entity* E : MobileUnits)
    {
        if (E && E->IsCombatUnit())
        {
            bHasCombatUnit = true;
            break;
        }
    }

    if (bForceMoveOnly)
    {
        bLastOrderMoveOnly = true;
        bLastOrderAttack = false;
        if (bHasCombatUnit)
        {
            ShowNotice(TEXT("MOVE ONLY (bypassing enemies)"), 1.5f);
        }
    }
    else
    {
        bLastOrderMoveOnly = false;
        bLastOrderAttack = bAttackMove && bHasCombatUnit;
    }

    // Compute terrain-validated, radius-spaced formation slots (or right-drag CoH3 infantry line!)
    UWW3PathfindingSubsystem* PathSys = W ? W->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bGridReady = (PathSys && PathSys->IsGridBuilt());

    FVector Centroid = FVector::ZeroVector;
    float MaxSelRadius = 80.f;
    for (AWW3Entity* E : MobileUnits)
    {
        Centroid += E->GetActorLocation();
        MaxSelRadius = FMath::Max(MaxSelRadius, E->GetSelectRadius());
    }
    Centroid /= static_cast<float>(FMath::Max(1, MobileUnits.Num()));
    const FVector Facing = (Pt - Centroid).GetSafeNormal2D();
    const float DynamicSpacingUU = FMath::Clamp(MaxSelRadius * 2.45f, 240.f, 720.f);

    TArray<FVector> Positions;
    if (bLineFormation && MobileUnits.Num() > 1)
    {
        const EWW3NavDomain RefDom = MobileUnits[0]->GetNavDomain();
        for (int32 i = 0; i < MobileUnits.Num(); ++i)
        {
            const float Alpha = static_cast<float>(i) / static_cast<float>(MobileUnits.Num() - 1);
            FVector SlotPos = FMath::Lerp(LineStart, LineEnd, Alpha);
            if (bGridReady && RefDom != EWW3NavDomain::Aircraft)
            {
                SlotPos = PathSys->ClampToNearestTraversableForStart(Centroid, SlotPos, RefDom, MaxSelRadius);
            }
            Positions.Add(SlotPos);
        }
    }
    else if (UWW3AISubsystem* AI = W ? W->GetSubsystem<UWW3AISubsystem>() : nullptr)
    {
        AI->ComputeFormationPositions(Pt, Facing, MobileUnits.Num(), DynamicSpacingUU, false, Positions);
    }

    // Crossing-free slot assignment: sort units along lateral axis, greedy nearest slot, then 2-opt uncrossing
    TArray<int32> AssignedSlot;
    const int32 NumUnits = MobileUnits.Num();
    AssignedSlot.Init(INDEX_NONE, NumUnits);
    if (Positions.Num() == NumUnits && NumUnits > 1)
    {
        FVector LateralAxis = bLineFormation
            ? (LineEnd - LineStart).GetSafeNormal2D()
            : FVector(-Facing.Y, Facing.X, 0.f);
        if (LateralAxis.IsNearlyZero())
        {
            LateralAxis = FVector::RightVector;
        }

        TArray<int32> UnitOrder;
        UnitOrder.Reserve(NumUnits);
        for (int32 i = 0; i < NumUnits; ++i) UnitOrder.Add(i);
        UnitOrder.Sort([&](int32 A, int32 B)
        {
            const float ProjA = static_cast<float>(FVector::DotProduct(MobileUnits[A]->GetActorLocation() - Centroid, LateralAxis));
            const float ProjB = static_cast<float>(FVector::DotProduct(MobileUnits[B]->GetActorLocation() - Centroid, LateralAxis));
            return ProjA < ProjB;
        });

        TArray<uint8> SlotUsed;
        SlotUsed.SetNumZeroed(NumUnits);
        for (int32 u : UnitOrder)
        {
            const FVector UnitLoc = MobileUnits[u]->GetActorLocation();
            int32 BestSlot = INDEX_NONE;
            float BestD2 = TNumericLimits<float>::Max();
            for (int32 s = 0; s < NumUnits; ++s)
            {
                if (SlotUsed[s]) continue;
                const float D2 = static_cast<float>(FVector::DistSquared2D(UnitLoc, Positions[s]));
                if (D2 < BestD2)
                {
                    BestD2 = D2;
                    BestSlot = s;
                }
            }
            if (BestSlot != INDEX_NONE)
            {
                AssignedSlot[u] = BestSlot;
                SlotUsed[BestSlot] = 1;
            }
        }

        // 2-opt Euclidean distance minimization mathematically eliminates remaining 2D path crossings
        if (NumUnits <= 64)
        {
            for (int32 Pass = 0; Pass < 4; ++Pass)
            {
                bool bSwapped = false;
                for (int32 a = 0; a < NumUnits; ++a)
                {
                    const int32 SA = AssignedSlot[a];
                    if (SA == INDEX_NONE) continue;
                    const FVector LocA = MobileUnits[a]->GetActorLocation();
                    for (int32 b = a + 1; b < NumUnits; ++b)
                    {
                        const int32 SB = AssignedSlot[b];
                        if (SB == INDEX_NONE) continue;
                        const FVector LocB = MobileUnits[b]->GetActorLocation();
                        const float CurDist = static_cast<float>(FVector::Dist2D(LocA, Positions[SA]))
                                            + static_cast<float>(FVector::Dist2D(LocB, Positions[SB]));
                        const float SwapDist = static_cast<float>(FVector::Dist2D(LocA, Positions[SB]))
                                             + static_cast<float>(FVector::Dist2D(LocB, Positions[SA]));
                        if (SwapDist + 2.f < CurDist)
                        {
                            AssignedSlot[a] = SB;
                            AssignedSlot[b] = SA;
                            bSwapped = true;
                        }
                    }
                }
                if (!bSwapped) break;
            }
        }
    }
    else
    {
        for (int32 i = 0; i < NumUnits; ++i)
        {
            AssignedSlot[i] = Positions.IsValidIndex(i) ? i : INDEX_NONE;
        }
    }

    static uint32 NextMoveGroupId = 1;
    const uint32 GroupId = NextMoveGroupId++;
    if (NextMoveGroupId == 0) NextMoveGroupId = 1;

    for (int32 i = 0; i < NumUnits; ++i)
    {
        const int32 SlotIdx = AssignedSlot[i];
        FVector Dest = Positions.IsValidIndex(SlotIdx) ? Positions[SlotIdx] : Pt;
        if (bGridReady)
        {
            const EWW3NavDomain UnitDom = MobileUnits[i]->GetNavDomain();
            if (UnitDom != EWW3NavDomain::Aircraft)
            {
                Dest = PathSys->ClampToNearestTraversableForStart(
                    MobileUnits[i]->GetActorLocation(), Dest, UnitDom, MobileUnits[i]->GetSelectRadius());
            }
        }
        MobileUnits[i]->MoveOrderGroupId = GroupId;
        const bool bUnitAtkMove = bAttackMove && MobileUnits[i]->IsCombatUnit();
        const EWW3MassOrderType GroundOrd = bUnitAtkMove ? EWW3MassOrderType::AttackMove : EWW3MassOrderType::Move;
        if (bQueueWaypoint) MobileUnits[i]->QueueWaypointOrder(GroundOrd, Dest, nullptr);
        else MobileUnits[i]->OrderMove(Dest, bUnitAtkMove);
    }

    if (const UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance()); GI && GI->bDeselectAfterOrder)
    {
        ClearSelection();
    }
}

void AWW3PlayerController::ClearSelection()
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get()) E->SetSelected(false);
    }
    Selected.Reset();
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        MassSys->ClearSelection();
    }
    if (UWW3CommandRouterSubsystem* Router = GetCommandRouter())
    {
        Router->ClearSelection();
    }
    if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
    {
        Hud->SelectedTownId = INDEX_NONE;
    }
}

void AWW3PlayerController::PruneSelection()
{
    const int32 PrevNum = Selected.Num();
    Selected.RemoveAll([&](const TWeakObjectPtr<AWW3Entity>& W)
    {
        AWW3Entity* E = W.Get();
        if (!IsValid(E) || !E->IsAlive())
        {
            if (E)
            {
                if (UWW3CommandRouterSubsystem* Router = GetCommandRouter())
                {
                    Router->PruneDeadHandle(E->GetUniqueID());
                }
            }
            return true;
        }
        return false;
    });
    if (Selected.Num() != PrevNum)
    {
        SyncSelectionToRouter();
    }
}

void AWW3PlayerController::ApplySelection()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;

    const bool bAdditive = IsShiftDown();
    const float Drag = FVector2D::Distance(BoxStart, BoxCurrent);
    const bool bSingleClick = Drag < MinDragDist;

    if (bSingleClick)
    {
        FVector Pt;
        AWW3Entity* Direct = nullptr;
        TraceCursorGround(Pt, &Direct);

        if (!bAdditive) ClearSelection();

        const bool bDualControl = (GM->MatchMode == EWW3MatchMode::TestRange && GM->bTestRangeControlBoth);
        auto CanPickEnt = [&](AWW3Entity* E) -> bool
        {
            return E && E->IsAlive() && (bDualControl || E->Team == PlayerTeam);
        };

        if (!CanPickEnt(Direct))
        {
            Direct = nullptr;
            float BestDistSq = FMath::Square(48.f);
            for (AWW3Entity* E : GM->Entities)
            {
                if (!CanPickEnt(E)) continue;
                FVector2D SP;
                if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true))
                {
                    const float D2 = FVector2D::DistSquared(BoxCurrent, SP);
                    if (D2 < BestDistSq) { BestDistSq = D2; Direct = E; }
                }
            }
        }

        if (CanPickEnt(Direct))
        {
            if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
            {
                Hud->SelectedTownId = INDEX_NONE;
            }
            if (bDualControl && Direct->Team != PlayerTeam)
            {
                ClearSelection();
                SetCommandSide(Direct->Team);
            }
            const double Now = FPlatformTime::Seconds();
            const bool bDoubleClick = (LastClickedEntity.Get() == Direct) && (Now - LastLeftClickTime < 0.38);
            LastClickedEntity = Direct;
            LastLeftClickTime = Now;

            if (bDoubleClick && !Direct->IsBuilding())
            {
                int32 SX = 0, SY = 0; GetViewportSize(SX, SY);
                for (AWW3Entity* E : GM->Entities)
                {
                    if (!E || !E->IsAlive() || E->Team != PlayerTeam || E->Def.Key != Direct->Def.Key) continue;
                    FVector2D SP;
                    if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true) && SP.X >= 0 && SP.X <= SX && SP.Y >= 0 && SP.Y <= SY)
                    {
                        E->SetSelected(true);
                        Selected.AddUnique(E);
                    }
                }
            }
            else
            {
                Direct->SetSelected(true);
                Selected.AddUnique(Direct);
            }

            SyncSelectionToRouter();

            if (UWorld* W = GetWorld())
            {
                if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                {
                    // Faction VO select bark is now played directly by AWW3Entity::SetSelected!
                    Aud->PlayUISFX(TEXT("click"), 0.40f);
                }
            }
            return;
        }

        // Fallback: single-click & double-click Mass ECS units when no AWW3Entity was hit!
        if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
        {
            if (MassSys->SelectSingleUnitNearWorld(Pt, PlayerTeam, 480.f, bAdditive))
            {
                if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
                {
                    Hud->SelectedTownId = INDEX_NONE;
                }
                LastClickedEntity = nullptr;
                const double Now = FPlatformTime::Seconds();
                const bool bMassDoubleClick = (Now - LastMassClickTime < 0.38) && (FVector::DistSquared2D(Pt, LastMassClickWorld) < FMath::Square(600.f));
                LastMassClickTime = Now;
                LastMassClickWorld = Pt;

                if (bMassDoubleClick)
                {
                    MassSys->SelectSameTypeNearWorld(Pt, PlayerTeam, 5500.f);
                }

                SyncSelectionToRouter();

                if (UWorld* W = GetWorld())
                {
                    if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->PlayUISFX(TEXT("click"), 0.40f);
                    }
                }
                return;
            }
        }

        if (!bAdditive)
        {
            const int32 HitTownId = GM->FindTownAtWorldLocation(Pt);
            if (HitTownId != INDEX_NONE)
            {
                if (AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD()))
                {
                    Hud->SelectedTownId = HitTownId;
                }
                if (UWorld* W = GetWorld())
                {
                    if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                    {
                        Aud->PlayUISFX(TEXT("click"), 0.45f);
                    }
                }
            }
        }
        SyncSelectionToRouter();
        return;
    }

    if (!bAdditive) ClearSelection();

    const float MinX = FMath::Min(BoxStart.X, BoxCurrent.X);
    const float MaxX = FMath::Max(BoxStart.X, BoxCurrent.X);
    const float MinY = FMath::Min(BoxStart.Y, BoxCurrent.Y);
    const float MaxY = FMath::Max(BoxStart.Y, BoxCurrent.Y);

    TArray<AWW3Entity*> UnitsHit, BldsHit, OtherUnitsHit, OtherBldsHit;
    const bool bDualControl = (GM->MatchMode == EWW3MatchMode::TestRange && GM->bTestRangeControlBoth);
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive()) continue;
        if (!bDualControl && E->Team != PlayerTeam) continue;
        FVector2D SP;
        if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true) && SP.X >= MinX && SP.X <= MaxX && SP.Y >= MinY && SP.Y <= MaxY)
        {
            if (E->Team == PlayerTeam)
            {
                if (E->IsBuilding()) BldsHit.Add(E); else UnitsHit.Add(E);
            }
            else if (bDualControl)
            {
                if (E->IsBuilding()) OtherBldsHit.Add(E); else OtherUnitsHit.Add(E);
            }
        }
    }
    if (bDualControl && UnitsHit.Num() == 0 && BldsHit.Num() == 0 && (OtherUnitsHit.Num() > 0 || OtherBldsHit.Num() > 0))
    {
        const int32 OtherTeam = (OtherUnitsHit.Num() > 0) ? OtherUnitsHit[0]->Team : OtherBldsHit[0]->Team;
        SetCommandSide(OtherTeam);
        UnitsHit = MoveTemp(OtherUnitsHit);
        BldsHit = MoveTemp(OtherBldsHit);
    }
    const TArray<AWW3Entity*>& Picked = UnitsHit.Num() > 0 ? UnitsHit : BldsHit;
    for (AWW3Entity* E : Picked) { E->SetSelected(true); Selected.AddUnique(E); }
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        MassSys->SelectUnitsInScreenBox(this, FVector2D(MinX, MinY), FVector2D(MaxX, MaxY), PlayerTeam, bAdditive);
    }
    SyncSelectionToRouter();
}

void AWW3PlayerController::BeginBuildPlacement(FName BuildingKey)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    FString Why;
    if (!GM->CanBuild(PlayerTeam, BuildingKey, &Why))
    {
        ShowNotice(FString::Printf(TEXT("Cannot build %s: %s"), *BuildingKey.ToString(), *Why));
        return;
    }
    CommandMode = EWW3CommandMode::PlaceBuilding;
    PendingBuildingKey = BuildingKey;
    BuildGhostYawDeg = 0.f;
    PlacementFailReason.Reset();
    ShowNotice(FString::Printf(TEXT("Left-click ground to deploy %s (R rotates +45 deg, RMB/Esc cancels)"), *BuildingKey.ToString()), 4.f);
}

void AWW3PlayerController::BeginSuperweaponTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    if (!GM->CanFireSuperweapon(PlayerTeam))
    {
        const float Pct = GM->SuperweaponChargeRatio(PlayerTeam) * 100.f;
        ShowNotice(GM->HasBuilding(PlayerTeam, TEXT("uplink"))
            ? FString::Printf(TEXT("Superweapon charging: %.0f%%"), Pct)
            : TEXT("Build Strike Center [6] to unlock Superweapon"));
        return;
    }
    CommandMode = EWW3CommandMode::TargetSuperweapon;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("LEFT-CLICK target zone to LAUNCH Superweapon (RMB/Esc cancels)")
        : TEXT("RIGHT-CLICK target zone to LAUNCH Superweapon (LMB/Esc cancels)"), 5.f);
}

void AWW3PlayerController::BeginGeneralPowerTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    const bool bIsTestRange = (GM->MatchMode == EWW3MatchMode::TestRange);
    const FWW3TeamState* T = GM->GetTeamConst(PlayerTeam);
    if (!bIsTestRange && T && T->GeneralPowerCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("General Power recharging: %.0fs"), T->GeneralPowerCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetGeneralPower;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("LEFT-CLICK target zone to call General Power Barrage (RMB/Esc cancels)")
        : TEXT("RIGHT-CLICK target zone to call General Power Barrage (LMB/Esc cancels)"), 5.f);
}

void AWW3PlayerController::ActivateLeaderAbility()
{
    // Per ww3rts.pages.dev: [E] triggers selected Submarine Sonar / EW Jam / Drone Carrier / Carrier ability first!
    if (AWW3Entity* Primary = GetPrimarySelectedEntity(); Primary && Primary->IsAlive() && Primary->Team == PlayerTeam)
    {
        if (Primary->Def.bSubmarine || Primary->Def.bEWJammer)
        {
            FString Msg;
            Primary->TryActivateUnitSpecial(Primary->GetActorLocation(), &Msg);
            if (!Msg.IsEmpty()) ShowNotice(Msg, 3.f);
            return;
        }
        if (Primary->Def.bDroneCarrier || Primary->Def.bAircraftCarrier || (Primary->Def.Category == EWW3Category::Naval && Primary->Def.Key == TEXT("ship")))
        {
            BeginUnitSpecialTargeting();
            return;
        }
    }

    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    FString Msg;
    GM->TryActivateLeaderAbility(PlayerTeam, &Msg);
    if (!Msg.IsEmpty()) ShowNotice(Msg, 3.5f);
}

void AWW3PlayerController::BeginUnitSpecialTargeting()
{
    AWW3Entity* Primary = GetPrimarySelectedEntity();
    if (!Primary) return;
    if (Primary->Def.bSubmarine || Primary->Def.bEWJammer)
    {
        FString Msg;
        Primary->TryActivateUnitSpecial(Primary->GetActorLocation(), &Msg);
        if (!Msg.IsEmpty()) ShowNotice(Msg, 3.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetUnitSpecial;
    const bool bLeftScheme = (GetActiveMouseScheme() == 1);
    if (Primary->Def.bDroneCarrier) ShowNotice(bLeftScheme ? TEXT("DRONE WAVE (5x): Left-click target area (RMB/Esc cancels)") : TEXT("DRONE WAVE (5x): Right-click target area (LMB/Esc cancels)"), 4.f);
    else if (Primary->Def.bAircraftCarrier) ShowNotice(bLeftScheme ? TEXT("CARRIER AIR WING: Left-click strike target (RMB/Esc cancels)") : TEXT("CARRIER AIR WING: Right-click strike target (LMB/Esc cancels)"), 4.f);
    else ShowNotice(bLeftScheme ? TEXT("NAVAL BARRAGE: Left-click shore target (RMB/Esc cancels)") : TEXT("NAVAL BARRAGE: Right-click shore target (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::SetSelectedSpyJob(EWW3SpyJob NewJob)
{
    int32 N = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Def.bSpy) { E->ActiveSpyJob = NewJob; ++N; }
    }
    static const TCHAR* Names[5] = { TEXT("Steal Funds"), TEXT("Steal Research"), TEXT("Sabotage (75s)"), TEXT("Capture Building"), TEXT("Hijack Vehicle/Ship") };
    if (N > 0) ShowNotice(FString::Printf(TEXT("Infiltrator Job -> %s (Right-click enemy target)"), Names[(int32)NewJob % 5]), 2.8f);
}

void AWW3PlayerController::UnloadSelectedContainer()
{
    AWW3Entity* Primary = GetPrimarySelectedEntity();
    if (!Primary) return;
    const int32 Out = Primary->UnloadCarriedUnits(Primary->GetActorLocation());
    if (Out > 0) ShowNotice(FString::Printf(TEXT("Unloaded %d unit(s) from %s"), Out, *Primary->Def.Name), 2.2f);
    else ShowNotice(TEXT("No units currently garrisoned/loaded"), 1.8f);
}

void AWW3PlayerController::OrderSelectedDigIn()
{
    int32 Dug = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->OrderDigIn()) ++Dug;
    }
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        if (MassSys->GetSelectedCount() > 0)
        {
            MassSys->OrderSelectedDigIn();
            Dug += MassSys->GetSelectedCount();
        }
    }
    if (Dug > 0) ShowNotice(FString::Printf(TEXT("%d squad(s) dug into fortified dugout"), Dug), 2.5f);
    else         ShowNotice(TEXT("Select infantry to Dig In [I]"), 2.f);
}

void AWW3PlayerController::ToggleSupplyOverlay()
{
    bShowSupplyOverlay = !bShowSupplyOverlay;
    ShowNotice(bShowSupplyOverlay ? TEXT("Supply line overlay: ON") : TEXT("Supply line overlay: OFF"), 1.6f);
}

void AWW3PlayerController::ToggleMainMenu()
{
    if (bRidingMissile) { ExitRideMissile(); return; }
    if (bPhotoMode) { TogglePhotoMode(); return; }
    if (bDrawingMapLine) { bDrawingMapLine = false; return; }
    if (AWW3GameMode* GM0 = GetWW3GM(); GM0 && GM0->bMapEditorActive) { GM0->bMapEditorActive = false; return; }
    if (bShowEncyclopediaPanel) { bShowEncyclopediaPanel = false; return; }
    if (bShowMedalsProfilePanel) { bShowMedalsProfilePanel = false; return; }
    if (bShowDoctrinePanel) { bShowDoctrinePanel = false; return; }
    if (bShowAutoBuildPanel) { bShowAutoBuildPanel = false; return; }
    if (CommandMode != EWW3CommandMode::Normal)
    {
        CancelCommandMode();
        return;
    }
    if (AWW3GameMode* GMTR = GetWW3GM(); GMTR && !GMTR->bInMainMenu && GMTR->MatchMode == EWW3MatchMode::TestRange)
    {
        if (GMTR->bTestRangeSettingBluePin || GMTR->bTestRangeSettingRedPin)
        {
            GMTR->bTestRangeSettingBluePin = false;
            GMTR->bTestRangeSettingRedPin = false;
            ShowNotice(TEXT("Spawn Beacon placement cancelled"), 1.6f);
            return;
        }
        if (GMTR->bTestRangeClickToSpawn)
        {
            GMTR->bTestRangeClickToSpawn = false;
            ShowNotice(TEXT("Click-to-Spawn OFF (Box-select units — click 'Click Map' to re-enable)"), 2.0f);
            return;
        }
    }
    if (AWW3GameMode* GM = GetWW3GM())
    {
        if (GM->bInMainMenu)
        {
            if (AWW3HUD* H = Cast<AWW3HUD>(GetHUD()))
            {
                if (UWW3CommonMenuWidget* MenuW = H->GetCommonMenuWidget())
                {
                    if (MenuW->HandleBackOrEscape())
                    {
                        SetPause(GM->bInMainMenu || bMatchPaused);
                        if (UWorld* W = GetWorld())
                        {
                            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
                            {
                                Aud->NotifyBattlePaused(GM->bInMainMenu || bMatchPaused);
                            }
                        }
                        return;
                    }
                }
            }
            GM->bInMainMenu = false;
        }
        else
        {
            GM->bInMainMenu = true;
        }
        SetPause(GM->bInMainMenu || bMatchPaused);
        if (UWorld* W = GetWorld())
        {
            if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->NotifyBattlePaused(GM->bInMainMenu || bMatchPaused);
            }
        }
    }
}

void AWW3PlayerController::CancelCommandMode()
{
    CommandMode = EWW3CommandMode::Normal;
    PendingBuildingKey = NAME_None;
    BuildGhostYawDeg = 0.f;
    PlacementFailReason.Reset();
    if (GhostActor) GhostActor->SetActorHiddenInGame(true);
    if (UWW3CommandRouterSubsystem* Router = GetCommandRouter())
    {
        Router->ClearCursorMode();
    }
}

TArray<FName> AWW3PlayerController::GetDozerBuildPalette() const
{
    static const FName OrderedKeys[] = {
        TEXT("gen"), TEXT("barracks"), TEXT("factory"), TEXT("airfield"),
        TEXT("turret"), TEXT("uplink"), TEXT("econ"), TEXT("sam"),
        TEXT("depot"), TEXT("shipyard")
    };
    if (AWW3GameMode* GM = GetWW3GM())
    {
        if (const FWW3FactionDef* Fac = GM->GetTeamFaction(PlayerTeam))
        {
            TArray<FName> Out;
            Out.Reserve(UE_ARRAY_COUNT(OrderedKeys));
            for (const FName& Key : OrderedKeys)
            {
                if (Fac->Buildings.Contains(Key))
                {
                    Out.Add(Key);
                }
            }
            if (Out.Num() > 0)
            {
                return Out;
            }
        }
    }
    return { TEXT("gen"), TEXT("barracks"), TEXT("factory"), TEXT("airfield"), TEXT("turret"), TEXT("uplink"), TEXT("econ"), TEXT("sam"), TEXT("depot"), TEXT("shipyard") };
}

AWW3Entity* AWW3PlayerController::GetPrimarySelectedBuilding() const
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->IsBuilding()) return E;
    }
    return nullptr;
}

AWW3Entity* AWW3PlayerController::FindBestDozer() const
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Cls == TEXT("dozer")) return E;
    }
    if (AWW3GameMode* GM = GetWW3GM())
    {
        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Cls == TEXT("dozer")) return E;
        }
    }
    return nullptr;
}

void AWW3PlayerController::TriggerSlot(int32 SlotIndex)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->bInMainMenu || SlotIndex < 0) return;

    if (AWW3Entity* Bld = GetPrimarySelectedBuilding())
    {
        if (Bld->Def.Produces.IsValidIndex(SlotIndex))
        {
            const FName UK = Bld->Def.Produces[SlotIndex];
            const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
            if (!F || !F->Units.Contains(UK)) return;
            const int32 Count = IsShiftDown() ? 5 : 1;
            int32 Added = 0; FString Why;
            for (int32 n = 0; n < Count; ++n)
            {
                if (GM->TryQueueUnit(Bld, UK, &Why)) ++Added;
                else break;
            }
            if (Added > 0)
            {
                const FWW3EntityDef* U = F ? F->Units.Find(UK) : nullptr;
                ShowNotice(FString::Printf(TEXT("Queued %dx %s (queue %d)"), Added, U ? *U->Name : *UK.ToString(), Bld->Queue.Num()), 2.f);
            }
            else if (!Why.IsEmpty())
            {
                ShowNotice(FString::Printf(TEXT("Cannot train: %s"), *Why), 2.f);
            }
            return;
        }
    }

    const TArray<FName> Palette = GetDozerBuildPalette();
    if (Palette.IsValidIndex(SlotIndex)) BeginBuildPlacement(Palette[SlotIndex]);
}

void AWW3PlayerController::JumpCameraToHQ()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    if (AWW3Entity* HQ = GM->FindHQ(PlayerTeam))
    {
        // Frame HQ + starting armor + infantry fireteams along the HQ facing direction.
        if (GM->IsAuthoredMap())
        {
            const FVector Fwd = HQ->GetActorForwardVector().GetSafeNormal2D();
            JumpCameraToWorld(HQ->GetActorLocation() + (Fwd.IsNearlyZero() ? FVector(1600.f, 0.f, 0.f) : Fwd * 1600.f));
        }
        else
        {
            const float Side = (PlayerTeam == 0) ? 1.f : -1.f;
            JumpCameraToWorld(HQ->GetActorLocation() + FVector(2100.f * Side, 0.f, 0.f));
        }
    }
}

void AWW3PlayerController::JumpCameraToWorld(const FVector& WorldPos)
{
    if (AWW3CameraPawn* Cam = GetCamPawn())
    {
        Cam->SetActorLocation(FVector(FMath::Clamp(WorldPos.X, -22000.f, 22000.f), FMath::Clamp(WorldPos.Y, -16000.f, 16000.f), 0.f));
    }
}

void AWW3PlayerController::SelectAllCombatUnits()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    ClearSelection();
    for (AWW3Entity* E : GM->Entities)
    {
        // Per WW3 spec: Ctrl+A NEVER pulls dug-in squads out of their dugouts!
        if (E && E->IsAlive() && E->Team == PlayerTeam && E->IsCombatUnit() && !E->bInDugout)
        {
            E->SetSelected(true);
            Selected.Add(E);
        }
    }
    int32 MassSel = 0;
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        MassSel = MassSys->SelectAllCombatUnits(PlayerTeam, true);
    }
    SyncSelectionToRouter();
    ShowNotice(FString::Printf(TEXT("Selected %d combat units"), Selected.Num() + MassSel), 2.f);
}

void AWW3PlayerController::StopSelectedUnits()
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && !E->IsBuilding()) E->OrderStop();
    }
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        MassSys->StopSelectedUnits();
    }
}

void AWW3PlayerController::ScatterSelectedUnits()
{
    PruneSelection();
    TArray<AWW3Entity*> MobileUnits;
    FVector Centroid = FVector::ZeroVector;
    int32 TotalCount = 0;

    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
        {
            MobileUnits.Add(E);
            Centroid += E->GetActorLocation();
            ++TotalCount;
        }
    }

    UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    TArray<UWW3MassBattleSubsystem::FUnitSummary> SelectedMassUnits;
    if (MassSys && MassSys->GetSelectedCount() > 0)
    {
        TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
        MassSys->GatherRenderSnapshots(Snap);
        for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
        {
            if (U.bSelected && U.TeamId == PlayerTeam && U.DeterministicId != 0)
            {
                SelectedMassUnits.Add(U);
                Centroid += U.WorldPos;
                ++TotalCount;
            }
        }
    }

    if (TotalCount == 0)
    {
        ShowNotice(TEXT("Select units to Scatter [Z / 2x X]"), 1.6f);
        return;
    }

    Centroid /= static_cast<float>(TotalCount);

    for (int32 i = 0; i < MobileUnits.Num(); ++i)
    {
        MobileUnits[i]->OrderScatter(Centroid, i, TotalCount);
    }

    if (MassSys && SelectedMassUnits.Num() > 0)
    {
        TArray<uint32> SingleId;
        SingleId.SetNum(1);
        for (int32 i = 0; i < SelectedMassUnits.Num(); ++i)
        {
            const UWW3MassBattleSubsystem::FUnitSummary& U = SelectedMassUnits[i];
            FVector Dir = (U.WorldPos - Centroid).GetSafeNormal2D();
            if (Dir.IsNearlyZero() || FVector::DistSquared2D(U.WorldPos, Centroid) < FMath::Square(35.f))
            {
                const float Angle = static_cast<float>(MobileUnits.Num() + i) * 2.399963f + static_cast<float>(U.DeterministicId % 17u) * 0.3696f;
                Dir = FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
            }
            const float Frac = static_cast<float>((U.DeterministicId + static_cast<uint32>(i * 7)) % 11u) / 10.f;
            FVector Dest = U.WorldPos + Dir * FMath::Lerp(520.f, 740.f, Frac);
            Dest.X = FMath::Clamp(static_cast<float>(Dest.X), -21200.f, 21200.f);
            Dest.Y = FMath::Clamp(static_cast<float>(Dest.Y), -14800.f, 14800.f);
            SingleId[0] = U.DeterministicId;
            MassSys->IssueOrderToHandles(SingleId, EWW3MassOrderType::Move, Dest, 0, false, PlayerTeam);
        }
    }

    LastOrderWorld = Centroid;
    bLastOrderAttack = false;
    bLastOrderMoveOnly = true;
    OrderMarkerTimer = 0.85f;
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayUISFX(TEXT("confirm"), 0.50f);
    }
    ShowNotice(FString::Printf(TEXT("%d unit(s) scattering!"), TotalCount), 1.8f);
}

void AWW3PlayerController::RetreatSelectedUnits()
{
    int32 N = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
        {
            E->OrderRetreat();
            ++N;
        }
    }
    if (N > 0)
    {
        ShowNotice(FString::Printf(TEXT("%d unit(s) retreating to Command HQ!"), N), 2.5f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayUISFX(TEXT("confirm"), 0.55f);
        }
    }
}

void AWW3PlayerController::JumpToLastAlert()
{
    if (AWW3GameMode* GM = GetWW3GM(); GM && GM->TacticalAlerts.Num() > 0)
    {
        JumpCameraToWorld(GM->TacticalAlerts[0].WorldLoc);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayUISFX(TEXT("click"), 0.45f);
        }
    }
}

void AWW3PlayerController::AddCameraShake(float Intensity)
{
    ShakeTrauma = FMath::Clamp(ShakeTrauma + Intensity * 0.65f, 0.f, 1.25f);
}

void AWW3PlayerController::TriggerTacticalCameraShake(const FVector& WorldImpactPos, float Intensity)
{
    if (bPhotoMode || bAuditAllFactions || bAuditWorldMaps || Intensity <= 0.01f)
    {
        return;
    }
    const float Dist = static_cast<float>(FVector::Dist2D(WorldImpactPos, GetCameraFocusWorld()));
    if (Dist >= 4500.f)
    {
        return;
    }
    const float Atten = FMath::Square(1.f - (Dist / 4500.f));
    const float TargetAmp = FMath::Clamp(Intensity * Atten * 16.f, 0.f, 18.f);
    if (TargetAmp > 0.25f)
    {
        TacticalShakeAmplitude = FMath::Clamp(FMath::Max(TacticalShakeAmplitude, TargetAmp), 0.f, 18.f);
        TacticalShakeDuration = 0.35f;
        TacticalShakeTimer = TacticalShakeDuration;
    }
}

void AWW3PlayerController::ResetCameraNorth()
{
    OnResetCameraYaw();
}

AWW3Entity* AWW3PlayerController::GetPrimarySelectedEntity() const
{
    if (const UWW3CommandRouterSubsystem* Router = GetCommandRouter())
    {
        if (Router->GetDistinctSubgroupCount() > 1)
        {
            const FName SubKey = Router->GetActiveSubgroupKey();
            if (!SubKey.IsNone())
            {
                for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
                {
                    if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Def.Key == SubKey) return E;
                }
            }
        }
    }
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive()) return E;
    }
    return nullptr;
}

void AWW3PlayerController::ShowNotice(const FString& Msg, float Duration)
{
    StatusMessage = Msg;
    StatusMessageTimer = Duration;
}

// ============================================================================
// ww3rts.pages.dev Controls, Vision Modes, Powers, Stances, Revetments & Kits
// ============================================================================

void AWW3PlayerController::BeginAirborneTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    const bool bIsTestRange = (GM && GM->MatchMode == EWW3MatchMode::TestRange);
    const FWW3TeamState* T = GM ? GM->GetTeamConst(PlayerTeam) : nullptr;
    if (!bIsTestRange && T && T->AirborneCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("Airborne Drop recharging: %.0fs"), T->AirborneCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetAirborneDrop;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("AIRBORNE DROP [C]: Left-click drop zone (RMB/Esc cancels)")
        : TEXT("AIRBORNE DROP [C]: Right-click drop zone (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::BeginAreaRepairTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    const bool bIsTestRange = (GM && GM->MatchMode == EWW3MatchMode::TestRange);
    const FWW3TeamState* T = GM ? GM->GetTeamConst(PlayerTeam) : nullptr;
    if (!bIsTestRange && T && T->RepairPowerCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("Field Repair recharging: %.0fs"), T->RepairPowerCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetAreaRepair;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("FIELD REPAIR [Y]: Left-click friendly forces (RMB/Esc cancels)")
        : TEXT("FIELD REPAIR [Y]: Right-click friendly forces (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::BeginBunkerBusterTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    const bool bIsTestRange = (GM && GM->MatchMode == EWW3MatchMode::TestRange);
    const FWW3TeamState* T = GM ? GM->GetTeamConst(PlayerTeam) : nullptr;
    if (!bIsTestRange && T && T->BunkerBusterCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("Bunker Buster recharging: %.0fs"), T->BunkerBusterCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetBunkerBuster;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("BUNKER BUSTER [N]: Left-click fortified target (RMB/Esc cancels)")
        : TEXT("BUNKER BUSTER [N]: Right-click fortified target (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::BeginNationPowerTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    const bool bIsTestRange = (GM && GM->MatchMode == EWW3MatchMode::TestRange);
    const FWW3TeamState* T = GM ? GM->GetTeamConst(PlayerTeam) : nullptr;
    if (!bIsTestRange && T && T->NationPowerCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("National Power recharging: %.0fs"), T->NationPowerCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetNationPower;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("NATIONAL POWER [J]: Left-click target area (RMB/Esc cancels)")
        : TEXT("NATIONAL POWER [J]: Right-click target area (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::BeginBlocSignatureTargeting()
{
    CommandMode = EWW3CommandMode::TargetBlocSignature;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("BLOC SIGNATURE: Left-click target sector (RMB/Esc cancels)")
        : TEXT("BLOC SIGNATURE: Right-click target sector (LMB/Esc cancels)"), 4.f);
}

void AWW3PlayerController::BeginGuardAreaTargeting()
{
    if (!HasAnySelectedMobileUnits()) { ShowNotice(TEXT("Select units to Guard [G]"), 2.f); return; }
    const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    const bool bDoubleGuard = (CommandMode == EWW3CommandMode::TargetGuardArea)
        || (LastGuardKeyTime > 0.0 && (NowSec - LastGuardKeyTime) <= 0.45);
    if (bDoubleGuard)
    {
        LastGuardKeyTime = 0.0;
        PruneSelection();
        int32 N = 0;
        FVector FirstLoc = FVector::ZeroVector;
        for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
        {
            if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
            {
                const FVector Here = E->GetActorLocation();
                E->OrderGuard(Here);
                if (N == 0) FirstLoc = Here;
                ++N;
            }
        }
        TArray<uint32> MassIds;
        CollectSelectedMassIds(MassIds);
        if (MassIds.Num() > 0)
        {
            if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
            {
                TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
                MassSys->GatherRenderSnapshots(Snap);
                FVector MassCenter = FVector::ZeroVector;
                int32 MassFound = 0;
                for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
                {
                    if (U.bSelected && U.TeamId == PlayerTeam)
                    {
                        MassCenter += U.WorldPos;
                        ++MassFound;
                    }
                }
                const FVector GuardPos = (MassFound > 0) ? (MassCenter / static_cast<float>(MassFound)) : FirstLoc;
                MassSys->IssueOrderToHandles(MassIds, EWW3MassOrderType::Guard, GuardPos, 0, false, PlayerTeam);
                if (N == 0) FirstLoc = GuardPos;
                N += MassIds.Num();
            }
        }
        CancelCommandMode();
        if (N > 0)
        {
            LastOrderWorld = FirstLoc;
            bLastOrderAttack = false;
            bLastOrderMoveOnly = false;
            OrderMarkerTimer = 0.85f;
            if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayUISFX(TEXT("confirm"), 0.45f);
            }
            ShowNotice(FString::Printf(TEXT("%d unit(s) guarding current position"), N), 2.f);
        }
        return;
    }

    LastGuardKeyTime = NowSec;
    CommandMode = EWW3CommandMode::TargetGuardArea;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("GUARD [G]: Left-click ground/friendly unit (2x G guards here, RMB/Esc cancels)")
        : TEXT("GUARD [G]: Right-click ground/friendly unit (2x G guards here, LMB/Esc cancels)"), 3.f);
}

void AWW3PlayerController::OrderSelectedPopSmoke()
{
    int32 Popped = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->TryPopSmoke()) ++Popped;
    }
    if (Popped > 0) ShowNotice(FString::Printf(TEXT("Popped defensive smoke on %d unit(s) (-45%% incoming dmg)"), Popped), 2.5f);
    else ShowNotice(TEXT("No smoke charges ready on selected units [K]"), 2.f);
}

void AWW3PlayerController::SetSelectedStance(EWW3TacticalStance NewStance)
{
    int32 Changed = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
        {
            E->SetStance(NewStance);
            ++Changed;
        }
    }
    const TCHAR* Name = (NewStance == EWW3TacticalStance::Ambush) ? TEXT("AMBUSH (+22% opening shot)")
        : (NewStance == EWW3TacticalStance::ShootAndScoot ? TEXT("SHOOT & SCOOT (auto-smoke + reverse)")
        : (NewStance == EWW3TacticalStance::Armored ? TEXT("ARMORED (-14% front dmg)")
        : (NewStance == EWW3TacticalStance::PullBack ? TEXT("PULL BACK! (+25% retreat)") : TEXT("NORMAL"))));
    if (Changed > 0) ShowNotice(FString::Printf(TEXT("%d unit(s) -> %s"), Changed, Name), 2.2f);
}

void AWW3PlayerController::DeployRevetmentAtSelection(EWW3RevetmentKind Kind)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    AWW3Entity* Anchor = GetPrimarySelectedEntity();
    const FVector Loc = Anchor ? Anchor->GetActorLocation() : GetCameraFocusWorld();
    FString Msg;
    GM->TryBuildRevetment(PlayerTeam, Kind, Loc, &Msg);
    if (!Msg.IsEmpty()) ShowNotice(Msg, 2.8f);
}

void AWW3PlayerController::BuyKitForSelected(EWW3VehicleKit Kit)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    FString Msg;
    int32 Bought = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Category == EWW3Category::Vehicle)
        {
            if (GM->TryBuyVehicleKit(E, Kit, &Msg)) ++Bought;
        }
    }
    ShowNotice(Bought > 0 ? FString::Printf(TEXT("Installed vehicle kit on %d vehicle(s)"), Bought) : (Msg.IsEmpty() ? TEXT("Select tank/vehicle for $250 field kit") : Msg), 2.5f);
}

void AWW3PlayerController::BuyRoofTurretForSelected(EWW3RoofTurret Turret)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    FString Msg;
    int32 Bought = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Category == EWW3Category::Vehicle)
        {
            if (GM->TryBuyRoofTurret(E, Turret, &Msg)) ++Bought;
        }
    }
    ShowNotice(Bought > 0 ? FString::Printf(TEXT("Mounted modular roof turret on %d vehicle(s)"), Bought) : (Msg.IsEmpty() ? TEXT("Select heavy armor for $650 roof turret") : Msg), 2.5f);
}

void AWW3PlayerController::SellSelectedBuilding()
{
    AWW3Entity* Bld = GetPrimarySelectedBuilding();
    if (!Bld) { ShowNotice(TEXT("Select a friendly building to Sell [V twice]"), 2.f); return; }
    if (Bld->Def.Key == TEXT("hq")) { ShowNotice(TEXT("Cannot sell Command HQ"), 2.f); return; }
    const double Now = FPlatformTime::Seconds();
    if (LastSellTarget.Get() == Bld && (Now - LastSellPressTime) < 2.2)
    {
        if (Bld->BeginSell()) ShowNotice(FString::Printf(TEXT("Selling %s (50%% refund in 3s)..."), *Bld->Def.Name), 2.8f);
        LastSellTarget = nullptr;
    }
    else
    {
        LastSellTarget = Bld;
        LastSellPressTime = Now;
        ShowNotice(FString::Printf(TEXT("Press V again to confirm selling %s (50%% refund)"), *Bld->Def.Name), 2.2f);
    }
}

void AWW3PlayerController::ToggleRepairSelectedBuilding()
{
    AWW3Entity* Bld = GetPrimarySelectedBuilding();
    if (!Bld) { ShowNotice(TEXT("Select a friendly building to Repair [O]"), 2.f); return; }
    const bool bOn = Bld->ToggleRepair();
    ShowNotice(FString::Printf(TEXT("%s repair: %s"), *Bld->Def.Name, bOn ? TEXT("ON") : TEXT("OFF")), 2.f);
}

void AWW3PlayerController::CancelLastQueueOnSelected()
{
    AWW3Entity* Bld = GetPrimarySelectedBuilding();
    float Refund = 0.f;
    if (Bld && Bld->CancelLastQueueItem(Refund))
    {
        ShowNotice(FString::Printf(TEXT("Cancelled queued unit (+$%.0f refunded)"), Refund), 2.f);
    }
}

void AWW3PlayerController::SelectAllSameTypeOnScreen()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    if (AWW3Entity* Primary = GetPrimarySelectedEntity(); Primary && !Primary->IsBuilding())
    {
        const FName MatchKey = Primary->Def.Key;
        int32 SX = 0, SY = 0; GetViewportSize(SX, SY);
        int32 Added = 0;
        for (AWW3Entity* E : GM->Entities)
        {
            if (!E || !E->IsAlive() || E->Team != PlayerTeam || E->Def.Key != MatchKey) continue;
            FVector2D SP;
            if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true) && SP.X >= 0 && SP.X <= SX && SP.Y >= 0 && SP.Y <= SY)
            {
                E->SetSelected(true);
                Selected.AddUnique(E);
                ++Added;
            }
        }
        SyncSelectionToRouter();
        ShowNotice(FString::Printf(TEXT("Selected %d %s on screen [T]"), Added, *Primary->Def.Name), 1.8f);
        return;
    }

    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        if (MassSys->GetSelectedCount() > 0)
        {
            TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
            MassSys->GatherRenderSnapshots(Snap);
            for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
            {
                if (U.bSelected && U.TeamId == PlayerTeam)
                {
                    const int32 Added = MassSys->SelectSameTypeNearWorld(U.WorldPos, PlayerTeam, 6500.f);
                    SyncSelectionToRouter();
                    ShowNotice(FString::Printf(TEXT("Selected %d matching units [T]"), Added), 1.8f);
                    break;
                }
            }
        }
    }
}

void AWW3PlayerController::JumpCameraToIdleDozer()
{
    if (AWW3Entity* Dz = FindBestDozer())
    {
        ClearSelection();
        Dz->SetSelected(true);
        Selected.Add(Dz);
        SyncSelectionToRouter();
        JumpCameraToWorld(Dz->GetActorLocation());
        ShowNotice(TEXT("Centered on Construction Vehicle (Dozer)"), 1.8f);
    }
    else
    {
        ShowNotice(TEXT("No Construction Vehicle available"), 2.f);
    }
}

void AWW3PlayerController::ToggleGeneralsView()
{
    bGeneralsView = !bGeneralsView;
    if (bGeneralsView) SavedArmLengthBeforeGenView = DesiredArmLength;
    else DesiredArmLength = SavedArmLengthBeforeGenView;
    ShowNotice(bGeneralsView ? TEXT("GENERAL'S VIEW [SHIFT+TAB]: High-altitude strategic overview") : TEXT("Tactical battlefield camera restored"), 2.2f);
}

void AWW3PlayerController::CycleVisionMode()
{
    if (VisionMode == EWW3VisionMode::Normal) VisionMode = EWW3VisionMode::NightVision;
    else if (VisionMode == EWW3VisionMode::NightVision) VisionMode = EWW3VisionMode::ThermalFLIR;
    else VisionMode = EWW3VisionMode::Normal;
    ApplyVisionAndPhotoPostProcess();
    const TCHAR* Name = (VisionMode == EWW3VisionMode::NightVision) ? TEXT("NIGHT VISION (GREEN PHOSPHOR NVG)")
        : (VisionMode == EWW3VisionMode::ThermalFLIR ? TEXT("THERMAL FLIR (WHITE-HOT)") : TEXT("STANDARD DAYLIGHT OPTICS"));
    ShowNotice(Name, 2.2f);
}

void AWW3PlayerController::TogglePhotoMode()
{
    if (!bPhotoMode && !AWW3HUD::IsDevUIEnabled()) return;
    bPhotoMode = !bPhotoMode;
    bRotatingCamera = false;
    ApplyVisionAndPhotoPostProcess();
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->SetYouTubeVideoOverlayVisible(!bPhotoMode);
    }
    ShowNotice(bPhotoMode ? TEXT("PHOTO MODE [F8]: Drag/WASD/Q/E/Wheel to frame shot · Esc exits") : TEXT("Exited Photo Mode"), 2.5f);
}

void AWW3PlayerController::CyclePhotoFilter()
{
    PhotoFilterIndex = (PhotoFilterIndex + 1) % 4;
    ApplyVisionAndPhotoPostProcess();
}

void AWW3PlayerController::TakePhotoCapture()
{
    ConsoleCommand(FString::Printf(TEXT("Shot filename=WW3_Photo_%lld"), FDateTime::Now().ToUnixTimestamp()), false);
    ShowNotice(TEXT("Photo captured to Saved/Screenshots!"), 2.5f);
}

void AWW3PlayerController::ApplyVisionAndPhotoPostProcess()
{
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!Cam || !Cam->Camera) return;
    FPostProcessSettings& PP = Cam->Camera->PostProcessSettings;

    // Reset overrides cleanly first
    PP.bOverride_ColorSaturation = false;
    PP.bOverride_ColorContrast = false;
    PP.bOverride_ColorGain = false;
    PP.bOverride_ColorGamma = false;
    PP.bOverride_VignetteIntensity = false;
    PP.bOverride_FilmGrainIntensity = false;
    PP.bOverride_AutoExposureBias = false;

    if (VisionMode == EWW3VisionMode::NightVision)
    {
        PP.bOverride_ColorSaturation = true;  PP.ColorSaturation = FVector4(0.10f, 1.35f, 0.15f, 1.f);
        PP.bOverride_ColorGain = true;        PP.ColorGain = FVector4(0.32f, 1.65f, 0.42f, 1.f);
        PP.bOverride_ColorContrast = true;    PP.ColorContrast = FVector4(1.18f, 1.24f, 1.15f, 1.f);
        PP.bOverride_VignetteIntensity = true; PP.VignetteIntensity = 0.72f;
        PP.bOverride_FilmGrainIntensity = true; PP.FilmGrainIntensity = 0.25f;
        PP.bOverride_AutoExposureBias = true; PP.AutoExposureBias = 1.25f;
    }
    else if (VisionMode == EWW3VisionMode::ThermalFLIR)
    {
        PP.bOverride_ColorSaturation = true;  PP.ColorSaturation = FVector4(0.f, 0.f, 0.f, 1.f);
        PP.bOverride_ColorContrast = true;    PP.ColorContrast = FVector4(1.65f, 1.65f, 1.65f, 1.f);
        PP.bOverride_ColorGain = true;        PP.ColorGain = FVector4(1.25f, 1.28f, 1.35f, 1.f);
        PP.bOverride_VignetteIntensity = true; PP.VignetteIntensity = 0.52f;
        PP.bOverride_AutoExposureBias = true; PP.AutoExposureBias = 0.85f;
    }
    else if (bPhotoMode && PhotoFilterIndex > 0)
    {
        if (PhotoFilterIndex == 1) // Warm Desert Cinema
        {
            PP.bOverride_ColorGain = true; PP.ColorGain = FVector4(1.14f, 1.03f, 0.88f, 1.f);
            PP.bOverride_VignetteIntensity = true; PP.VignetteIntensity = 0.45f;
        }
        else if (PhotoFilterIndex == 2) // Cold Steel
        {
            PP.bOverride_ColorSaturation = true; PP.ColorSaturation = FVector4(0.68f, 0.74f, 0.85f, 1.f);
            PP.bOverride_ColorGain = true; PP.ColorGain = FVector4(0.92f, 0.98f, 1.12f, 1.f);
        }
        else if (PhotoFilterIndex == 3) // High-Contrast War Correspondent
        {
            PP.bOverride_ColorContrast = true; PP.ColorContrast = FVector4(1.28f, 1.28f, 1.28f, 1.f);
            PP.bOverride_VignetteIntensity = true; PP.VignetteIntensity = 0.58f;
        }
    }
}

void AWW3PlayerController::ToggleDoctrinePanel()
{
    bShowDoctrinePanel = !bShowDoctrinePanel;
    if (bShowDoctrinePanel)
    {
        bShowAutoBuildPanel = false;
        bShowEncyclopediaPanel = false;
        bShowMedalsProfilePanel = false;
        if (AWW3GameMode* GM = GetWW3GM()) GM->bMapEditorActive = false;
    }
}

void AWW3PlayerController::ToggleAutoBuildPanel()
{
    bShowAutoBuildPanel = !bShowAutoBuildPanel;
    if (bShowAutoBuildPanel)
    {
        bShowDoctrinePanel = false;
        bShowEncyclopediaPanel = false;
        bShowMedalsProfilePanel = false;
        if (AWW3GameMode* GM = GetWW3GM()) GM->bMapEditorActive = false;
    }
}

void AWW3PlayerController::ToggleEncyclopediaPanel()
{
    bShowEncyclopediaPanel = !bShowEncyclopediaPanel;
    if (bShowEncyclopediaPanel)
    {
        bShowDoctrinePanel = false;
        bShowAutoBuildPanel = false;
        bShowMedalsProfilePanel = false;
        if (AWW3GameMode* GM = GetWW3GM()) GM->bMapEditorActive = false;
    }
}

void AWW3PlayerController::ToggleMedalsProfilePanel()
{
    bShowMedalsProfilePanel = !bShowMedalsProfilePanel;
    if (bShowMedalsProfilePanel)
    {
        bShowDoctrinePanel = false;
        bShowAutoBuildPanel = false;
        bShowEncyclopediaPanel = false;
        if (AWW3GameMode* GM = GetWW3GM()) GM->bMapEditorActive = false;
    }
}

void AWW3PlayerController::ToggleMapEditor()
{
    if (!UWW3FeatureGate::IsVisible(TEXT("MapEditor"))) return;
    if (AWW3GameMode* GM = GetWW3GM())
    {
        GM->bMapEditorActive = !GM->bMapEditorActive;
        if (GM->bMapEditorActive)
        {
            bShowAutoBuildPanel = false;
            bShowDoctrinePanel = false;
            bShowEncyclopediaPanel = false;
            bShowMedalsProfilePanel = false;
        }
        ShowNotice(GM->bMapEditorActive ? TEXT("MAP EDITOR [F4]: Left-click terrain to paint brush · Esc exits") : TEXT("Exited Map Editor"), 2.6f);
    }
}

void AWW3PlayerController::QuickSaveBattle()
{
    if (!UWW3FeatureGate::IsVisible(TEXT("SaveMatch"))) return;
    if (AWW3GameMode* GM = GetWW3GM())
    {
        FString Msg;
        GM->SaveBattleToSlot(TEXT("WW3_QuickSave"), &Msg);
        if (!Msg.IsEmpty()) ShowNotice(Msg, 3.f);
    }
}

void AWW3PlayerController::QuickLoadBattle()
{
    if (!UWW3FeatureGate::IsVisible(TEXT("SaveMatch")) || !UWW3FeatureGate::IsVisible(TEXT("LoadGame"))) return;
    if (AWW3GameMode* GM = GetWW3GM())
    {
        FString Msg;
        if (GM->LoadBattleFromSlot(TEXT("WW3_QuickSave"), &Msg))
        {
            ClearSelection();
            JumpCameraToHQ();
        }
        if (!Msg.IsEmpty()) ShowNotice(Msg, 3.f);
    }
}

void AWW3PlayerController::DeleteSelectedInTestRange()
{
    int32 Del = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive())
        {
            E->bDead = true;
            E->SetSelected(false);
            E->SetActorEnableCollision(false);
            E->SetActorHiddenInGame(true);
            E->SetLifeSpan(0.05f);
            ++Del;
        }
    }
    ClearSelection();
    ShowNotice(Del > 0 ? FString::Printf(TEXT("Deleted %d selected unit(s)"), Del) : TEXT("Select units/buildings to delete"), 2.f);
}

void AWW3PlayerController::SetCommandSide(int32 NewTeam)
{
    if (!UWW3FeatureGate::IsVisible(TEXT("TestRangePanel")) && !AWW3HUD::IsDevUIEnabled()) return;
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->MatchMode != EWW3MatchMode::TestRange) return;
    const int32 Clamped = FMath::Clamp(NewTeam, 0, 1);
    if (PlayerTeam == Clamped) return;
    ClearSelection();
    CancelCommandMode();
    PlayerTeam = Clamped;
    GM->TestRangeSpawnTeam = Clamped;
    const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
    ShowNotice(FString::Printf(TEXT("NOW COMMANDING: %s (%s) — Full HUD, Powers & Orders Active!"),
        PlayerTeam == 0 ? TEXT("BLUE") : TEXT("RED"), F ? *F->Name.ToUpper() : TEXT("FACTION")), 2.6f);
}

void AWW3PlayerController::SwitchCommandSide()
{
    if (!UWW3FeatureGate::IsVisible(TEXT("TestRangePanel")) && !AWW3HUD::IsDevUIEnabled()) return;
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->MatchMode != EWW3MatchMode::TestRange) return;
    SetCommandSide(PlayerTeam == 0 ? 1 : 0);
}

void AWW3PlayerController::ToggleStageFreeze()
{
    if (!AWW3HUD::IsDevUIEnabled()) return;
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->MatchMode != EWW3MatchMode::TestRange) return;
    GM->bTestRangeStageFreeze = !GM->bTestRangeStageFreeze;
    ShowNotice(GM->bTestRangeStageFreeze
        ? TEXT("STAGE MODE [F7]: Battle frozen — Spawn, equip & order BOTH armies freely, then hit F7 / ACTION!")
        : TEXT("▶ ACTION! All staged Blue & Red orders executing live!"), 3.2f);
}

void AWW3PlayerController::PingAttackAtCursor()
{
    FVector Pt;
    if (AWW3GameMode* GM = GetWW3GM(); GM && TraceCursorGround(Pt)) GM->PushTeamPing(0, Pt);
}

void AWW3PlayerController::PingDefendAtCursor()
{
    FVector Pt;
    if (AWW3GameMode* GM = GetWW3GM(); GM && TraceCursorGround(Pt)) GM->PushTeamPing(1, Pt);
}

void AWW3PlayerController::PingMoveAtCursor()
{
    FVector Pt;
    if (AWW3GameMode* GM = GetWW3GM(); GM && TraceCursorGround(Pt)) GM->PushTeamPing(2, Pt);
}

void AWW3PlayerController::ToggleDrawLineMode()
{
    bDrawingMapLine = !bDrawingMapLine;
    ShowNotice(bDrawingMapLine ? TEXT("TACTICAL DRAW ['']: Left-drag on battlefield to draw plan (; clears)") : TEXT("Exited Tactical Draw mode"), 2.5f);
}

void AWW3PlayerController::ClearMapDrawings()
{
    if (AWW3GameMode* GM = GetWW3GM())
    {
        GM->ClearMapStrokes();
        ShowNotice(TEXT("Cleared tactical map drawings [;]"), 1.6f);
    }
}

void AWW3PlayerController::ToggleMatchPause()
{
    bMatchPaused = !bMatchPaused;
    SetPause(bMatchPaused);
    if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->NotifyBattlePaused(bMatchPaused);
    }
    ShowNotice(bMatchPaused ? TEXT("BATTLE PAUSED [P]") : TEXT("BATTLE RESUMED"), 2.f);
}

void AWW3PlayerController::ExitRideMissile()
{
    bRidingMissile = false;
    if (AWW3GameMode* GM = GetWW3GM())
    {
        GM->ActiveRideMissile = nullptr;
        GM->bRideMissileArmed = false;
    }
    ShowNotice(TEXT("Exited Missile Ride-Cam"), 1.8f);
}

void AWW3PlayerController::HandleNumberKey(int32 Num0To9)
{
    if (Num0To9 < 0 || Num0To9 >= UWW3CommandRouterSubsystem::NumControlGroups) return;
    AWW3GameMode* GM = GetWW3GM();
    if (!GM || GM->bInMainMenu) return;

    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (!Router) return;

    // Ctrl+0..9 assigns; Shift+0..9 appends; 0..9 recalls (NEVER falls through to Dozer build or building production!)
    if (IsCtrlDown())
    {
        SyncSelectionToRouter();
        Router->AssignControlGroup(Num0To9, false);
        ShowNotice(FString::Printf(TEXT("Assigned Control Group %d (%d unit(s))"), Num0To9, Router->GetControlGroupCount(Num0To9)), 1.8f);
        return;
    }

    if (IsShiftDown())
    {
        SyncSelectionToRouter();
        if (Router->GetSelectedCount() > 0)
        {
            Router->AssignControlGroup(Num0To9, true);
            ShowNotice(FString::Printf(TEXT("Appended to Control Group %d (%d unit(s))"), Num0To9, Router->GetControlGroupCount(Num0To9)), 1.8f);
            return;
        }
    }

    TArray<FWW3UnitHandle> Members;
    if (!Router->RecallControlGroup(Num0To9, Members) || Members.Num() == 0)
    {
        ShowNotice(FString::Printf(TEXT("Control Group %d is empty"), Num0To9), 1.4f);
        return;
    }

    ClearSelection();

    TArray<uint32> MassIds;
    FVector Centroid = FVector::ZeroVector;
    int32 CentroidCount = 0;

    for (const FWW3UnitHandle& H : Members)
    {
        if (H.Kind == EWW3SimEntityKind::MassUnit)
        {
            MassIds.Add(H.DeterministicId);
        }
        else
        {
            AWW3Entity* Matched = nullptr;
            for (AWW3Entity* E : GM->Entities)
            {
                if (E && E->IsAlive() && E->GetUniqueID() == H.DeterministicId)
                {
                    Matched = E;
                    break;
                }
            }
            if (Matched)
            {
                Matched->SetSelected(true);
                Selected.AddUnique(Matched);
                Centroid += Matched->GetActorLocation();
                ++CentroidCount;
            }
            else
            {
                Router->PruneDeadHandle(H.DeterministicId);
            }
        }
    }

    if (MassIds.Num() > 0)
    {
        if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
        {
            MassSys->SelectHandlesByIds(MassIds, false);
            TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
            MassSys->GatherRenderSnapshots(Snap);
            for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
            {
                if (U.bSelected && U.TeamId == PlayerTeam)
                {
                    Centroid += U.WorldPos;
                    ++CentroidCount;
                }
            }
        }
    }

    SyncSelectionToRouter();

    const double Now = FPlatformTime::Seconds();
    if (Now - LastGroupPressTime[Num0To9] < 0.42 && CentroidCount > 0)
    {
        JumpCameraToWorld(Centroid / static_cast<float>(CentroidCount));
    }
    LastGroupPressTime[Num0To9] = Now;
}

UWW3CommandRouterSubsystem* AWW3PlayerController::GetCommandRouter() const
{
    return GetWorld() ? GetWorld()->GetSubsystem<UWW3CommandRouterSubsystem>() : nullptr;
}

int32 AWW3PlayerController::GetActiveMouseScheme() const
{
    const UWW3GameInstance* GI = Cast<UWW3GameInstance>(GetGameInstance());
    return GI ? FMath::Clamp(GI->MouseScheme, 0, 1) : 0;
}

bool AWW3PlayerController::IsShiftDown() const
{
    return IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
}

bool AWW3PlayerController::IsCtrlDown() const
{
    return IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
}

bool AWW3PlayerController::IsAltDown() const
{
    return IsInputKeyDown(EKeys::LeftAlt) || IsInputKeyDown(EKeys::RightAlt);
}

bool AWW3PlayerController::HasAnySelectedMobileUnits() const
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (const AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
        {
            return true;
        }
    }
    if (const UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        return MassSys->GetSelectedCount() > 0;
    }
    return false;
}

void AWW3PlayerController::CollectSelectedMassIds(TArray<uint32>& OutMassIds) const
{
    OutMassIds.Reset();
    if (const UWW3CommandRouterSubsystem* Router = GetCommandRouter())
    {
        for (const FWW3UnitHandle& H : Router->GetSelectedHandles())
        {
            if (H.Kind == EWW3SimEntityKind::MassUnit && H.IsValid())
            {
                OutMassIds.Add(H.DeterministicId);
            }
        }
        if (OutMassIds.Num() > 0) return;
    }
    if (const UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        if (MassSys->GetSelectedCount() > 0)
        {
            TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
            MassSys->GatherRenderSnapshots(Snap);
            for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
            {
                if (U.bSelected && U.TeamId == PlayerTeam && U.DeterministicId != 0)
                {
                    OutMassIds.Add(U.DeterministicId);
                }
            }
        }
    }
}

void AWW3PlayerController::SyncSelectionToRouter()
{
    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (!Router) return;

    TArray<FWW3UnitHandle> Handles;
    TArray<FName> TypeKeys;
    Handles.Reserve(Selected.Num() + 32);
    TypeKeys.Reserve(Selected.Num() + 32);

    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        AWW3Entity* E = W.Get();
        if (!E || !E->IsAlive()) continue;
        FWW3UnitHandle H;
        H.DeterministicId = E->GetUniqueID();
        H.Generation = 0;
        H.Kind = EWW3SimEntityKind::Building;
        H.TeamId = E->Team;
        switch (E->Def.Category)
        {
        case EWW3Category::Infantry: H.Domain = EWW3UnitDomain::Infantry; break;
        case EWW3Category::Aircraft: H.Domain = EWW3UnitDomain::Air; break;
        case EWW3Category::Naval:    H.Domain = EWW3UnitDomain::Naval; break;
        case EWW3Category::Building: H.Domain = EWW3UnitDomain::Structure; break;
        default:                     H.Domain = EWW3UnitDomain::Ground; break;
        }
        Handles.Add(H);
        TypeKeys.Add(E->Def.Key);
    }

    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        TArray<UWW3MassBattleSubsystem::FUnitSummary> Snap;
        MassSys->GatherRenderSnapshots(Snap);
        for (const UWW3MassBattleSubsystem::FUnitSummary& U : Snap)
        {
            if (!U.bSelected || U.TeamId != PlayerTeam) continue;
            FWW3UnitHandle H;
            H.DeterministicId = U.DeterministicId;
            H.Generation = 0;
            H.Kind = EWW3SimEntityKind::MassUnit;
            H.TeamId = U.TeamId;
            switch (U.UnitClass)
            {
            case EWW3MassUnitClass::Infantry: H.Domain = EWW3UnitDomain::Infantry; break;
            case EWW3MassUnitClass::Aircraft: H.Domain = EWW3UnitDomain::Air; break;
            default:                          H.Domain = EWW3UnitDomain::Ground; break;
            }
            Handles.Add(H);

            static const FName NAME_MassInf(TEXT("Infantry"));
            static const FName NAME_MassLV(TEXT("LightVehicle"));
            static const FName NAME_MassHA(TEXT("HeavyArmor"));
            static const FName NAME_MassArty(TEXT("Artillery"));
            static const FName NAME_MassAir(TEXT("Aircraft"));
            FName TypeKey = NAME_MassInf;
            switch (U.UnitClass)
            {
            case EWW3MassUnitClass::LightVehicle: TypeKey = NAME_MassLV; break;
            case EWW3MassUnitClass::HeavyArmor:   TypeKey = NAME_MassHA; break;
            case EWW3MassUnitClass::Artillery:    TypeKey = NAME_MassArty; break;
            case EWW3MassUnitClass::Aircraft:     TypeKey = NAME_MassAir; break;
            default: break;
            }
            TypeKeys.Add(TypeKey);
        }
    }

    Router->SetSelection(Handles, TypeKeys);
}

void AWW3PlayerController::SetControlProfile(EWW3ControlProfile NewProfile)
{
    if (UWW3CommandRouterSubsystem* Router = GetCommandRouter())
    {
        Router->SetControlProfile(NewProfile);
    }
    ShowNotice(NewProfile == EWW3ControlProfile::ZeroHourClassic
        ? TEXT("Control Profile: ZERO HOUR CLASSIC (A=AtkMove, S=Stop, G=Guard, X/Z=Scatter)")
        : TEXT("Control Profile: MODERN WASD (F=AtkMove, X=Stop/2x=Scatter, Z=Scatter, G=Guard)"), 2.4f);
}

void AWW3PlayerController::ToggleControlProfile()
{
    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (!Router) return;
    const EWW3ControlProfile Next = (Router->GetControlProfile() == EWW3ControlProfile::ModernWASD)
        ? EWW3ControlProfile::ZeroHourClassic
        : EWW3ControlProfile::ModernWASD;
    SetControlProfile(Next);
}

void AWW3PlayerController::CycleActiveSubgroup()
{
    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (!Router) return;
    const FName SubKey = Router->CycleActiveSubgroup();
    if (!SubKey.IsNone())
    {
        ShowNotice(FString::Printf(TEXT("Subgroup: %s"), *SubKey.ToString()), 1.8f);
    }
}

void AWW3PlayerController::BeginAttackMoveTargeting()
{
    if (!HasAnySelectedMobileUnits()) { ShowNotice(TEXT("Select units for Attack-Move"), 1.6f); return; }
    CommandMode = EWW3CommandMode::TargetAttackMove;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("ATTACK-MOVE: Left-click destination (Shift/Alt queues, RMB/Esc cancels)")
        : TEXT("ATTACK-MOVE: Right-click destination (Shift/Alt queues, LMB/Esc cancels)"), 3.f);
}

void AWW3PlayerController::BeginForceFireTargeting()
{
    if (!HasAnySelectedMobileUnits()) { ShowNotice(TEXT("Select units for Force-Fire"), 1.6f); return; }
    CommandMode = EWW3CommandMode::TargetForceFire;
    ShowNotice(GetActiveMouseScheme() == 1
        ? TEXT("FORCE-FIRE: Left-click ground or entity (RMB/Esc cancels)")
        : TEXT("FORCE-FIRE: Right-click ground or entity (LMB/Esc cancels)"), 3.f);
}

void AWW3PlayerController::RotateBuildGhost(float DeltaYawDeg)
{
    BuildGhostYawDeg = FRotator::ClampAxis(BuildGhostYawDeg + DeltaYawDeg);
    ShowNotice(FString::Printf(TEXT("Building Rotation: %.0f deg"), BuildGhostYawDeg), 1.4f);
}

void AWW3PlayerController::UpdateCursorModeSync()
{
    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (!Router) return;

    switch (CommandMode)
    {
    case EWW3CommandMode::PlaceBuilding:
        Router->SetCursorMode(EWW3CommandCursorMode::PlaceBuilding);
        break;
    case EWW3CommandMode::TargetAttackMove:
        Router->SetCursorMode(EWW3CommandCursorMode::AttackMove);
        break;
    case EWW3CommandMode::TargetForceFire:
        Router->SetCursorMode(EWW3CommandCursorMode::ForceFire);
        break;
    case EWW3CommandMode::TargetGuardArea:
        Router->SetCursorMode(EWW3CommandCursorMode::Guard);
        break;
    case EWW3CommandMode::Normal:
        if (HasAnySelectedMobileUnits())
        {
            if (IsCtrlDown())
            {
                Router->SetCursorMode(EWW3CommandCursorMode::ForceFire);
            }
            else if (IsShiftDown() || IsAltDown())
            {
                Router->SetCursorMode(EWW3CommandCursorMode::WaypointAppend);
            }
            else
            {
                Router->SetCursorMode(EWW3CommandCursorMode::Default);
            }
        }
        else
        {
            Router->SetCursorMode(EWW3CommandCursorMode::Default);
        }
        break;
    default:
        Router->SetCursorMode(EWW3CommandCursorMode::PowerTarget);
        break;
    }
}

bool AWW3PlayerController::TryConfirmActiveCommandModeAt(const FVector& Pt, AWW3Entity* HitEnt, bool bQueueWaypoint, bool bFromMinimap)
{
    AWW3GameMode* GM = GetWW3GM();
    switch (CommandMode)
    {
    case EWW3CommandMode::TargetAttackMove:
    {
        AWW3Entity* EnemyHit = (!bFromMinimap && HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team)) ? HitEnt : nullptr;
        IssueMoveOrAttackAt(Pt, EnemyHit, false, Pt, Pt, true, bQueueWaypoint, nullptr, false);
        if (!bQueueWaypoint) CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetForceFire:
    {
        IssueForceFireAt(Pt, bFromMinimap ? nullptr : HitEnt, bQueueWaypoint);
        if (!bQueueWaypoint) CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetGuardArea:
    {
        PruneSelection();
        const bool bGuardFriendlyEnt = (!bFromMinimap && !bQueueWaypoint && HitEnt && HitEnt->IsAlive() && HitEnt->Team == PlayerTeam);
        int32 N = 0;
        for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
        {
            if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && !E->IsBuilding())
            {
                if (bGuardFriendlyEnt)
                {
                    if (E != HitEnt) E->OrderGuardEntity(HitEnt);
                    else             E->OrderGuard(HitEnt->GetActorLocation());
                }
                else if (bQueueWaypoint)
                {
                    E->QueueWaypointOrder(EWW3MassOrderType::Guard, Pt, nullptr);
                }
                else
                {
                    E->OrderGuard(Pt);
                }
                ++N;
            }
        }
        TArray<uint32> MassIds;
        CollectSelectedMassIds(MassIds);
        if (MassIds.Num() > 0)
        {
            if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
            {
                const FVector GuardPos = bGuardFriendlyEnt ? HitEnt->GetActorLocation() : Pt;
                const uint32 TargetId = bGuardFriendlyEnt ? HitEnt->UniqueEntityId : 0u;
                MassSys->IssueOrderToHandles(MassIds, EWW3MassOrderType::Guard, GuardPos, TargetId, bQueueWaypoint, PlayerTeam);
                N += MassIds.Num();
            }
        }
        if (N > 0)
        {
            LastOrderWorld = bGuardFriendlyEnt ? HitEnt->GetActorLocation() : Pt;
            bLastOrderAttack = false;
            bLastOrderMoveOnly = false;
            OrderMarkerTimer = 0.85f;
            if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
            {
                Aud->PlayUISFX(TEXT("confirm"), 0.45f);
            }
            ShowNotice(bGuardFriendlyEnt
                ? FString::Printf(TEXT("%d unit(s) guarding %s"), N, *HitEnt->Def.Name)
                : FString::Printf(TEXT("%d unit(s) guarding sector"), N), 2.2f);
        }
        if (!bQueueWaypoint) CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetSuperweapon:
        if (GM && GM->FireSuperweapon(PlayerTeam, Pt)) ShowNotice(TEXT("SUPERWEAPON LAUNCHED!"), 4.f);
        CancelCommandMode();
        return true;
    case EWW3CommandMode::TargetGeneralPower:
    {
        FString Msg;
        if (GM && GM->TryUseGeneralPower(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetAirborneDrop:
    {
        FString Msg;
        if (GM && GM->TryUseAirborneDrop(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetAreaRepair:
    {
        FString Msg;
        if (GM && GM->TryUseAreaRepair(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetBunkerBuster:
    {
        FString Msg;
        if (GM && GM->TryUseBunkerBuster(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetNationPower:
    {
        FString Msg;
        if (GM && GM->TryUseNationPower(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetBlocSignature:
    {
        FString Msg;
        if (GM && GM->TryUseBlocSignature(PlayerTeam, Pt, &Msg)) ShowNotice(Msg, 3.5f);
        CancelCommandMode();
        return true;
    }
    case EWW3CommandMode::TargetUnitSpecial:
    {
        if (AWW3Entity* Primary = GetPrimarySelectedEntity())
        {
            FString Msg;
            Primary->TryActivateUnitSpecial(Pt, &Msg);
            if (!Msg.IsEmpty()) ShowNotice(Msg, 3.2f);
        }
        CancelCommandMode();
        return true;
    }
    default:
        return false;
    }
}

void AWW3PlayerController::IssueForceFireAt(const FVector& Pt, AWW3Entity* HitEnt, bool bQueueWaypoint)
{
    PruneSelection();
    int32 Issued = 0;
    const bool bTargetEntity = (HitEnt && HitEnt->IsAlive());
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && E->Team == PlayerTeam && E != HitEnt)
        {
            if (E->Def.bNoAttack || E->Def.Weapon.Damage <= 0.f) continue;
            if (bTargetEntity && !bQueueWaypoint)
            {
                E->OrderForceFireEntity(HitEnt);
            }
            else if (bQueueWaypoint)
            {
                E->QueueWaypointOrder(EWW3MassOrderType::ForceFireGround, bTargetEntity ? HitEnt->GetActorLocation() : Pt, nullptr);
            }
            else
            {
                E->OrderForceFireGround(Pt);
            }
            ++Issued;
        }
    }

    TArray<uint32> MassIds;
    CollectSelectedMassIds(MassIds);
    if (MassIds.Num() > 0)
    {
        if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
        {
            const FVector MassTarget = bTargetEntity ? HitEnt->GetActorLocation() : Pt;
            MassSys->IssueOrderToHandles(MassIds, EWW3MassOrderType::ForceFireGround, MassTarget, 0, bQueueWaypoint, PlayerTeam);
            Issued += MassIds.Num();
        }
    }

    if (Issued > 0)
    {
        LastOrderWorld = bTargetEntity ? HitEnt->GetActorLocation() : Pt;
        bLastOrderAttack = true;
        bLastOrderMoveOnly = false;
        OrderMarkerTimer = 0.85f;
        ShowNotice(bTargetEntity
            ? FString::Printf(TEXT("FORCE-FIRE on %s (%d unit(s))"), *HitEnt->Def.Name, Issued)
            : FString::Printf(TEXT("FORCE-FIRE on ground (%d unit(s))"), Issued), 1.8f);
        if (UWW3AudioSubsystem* Aud = GetWorld() ? GetWorld()->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
        {
            Aud->PlayUISFX(TEXT("confirm"), 0.45f);
        }
    }
}

void AWW3PlayerController::OnTabPressed()
{
    if (IsShiftDown())
    {
        ToggleGeneralsView();
        return;
    }
    UWW3CommandRouterSubsystem* Router = GetCommandRouter();
    if (Router && (Selected.Num() > 1 || Router->GetSelectedCount() > 1 || Router->GetDistinctSubgroupCount() > 1))
    {
        CycleActiveSubgroup();
        return;
    }
    ToggleGeneralsView();
}

void AWW3PlayerController::OnKeyAPressed()
{
    if (IsCtrlDown())
    {
        SelectAllCombatUnits();
        return;
    }
    if (const UWW3CommandRouterSubsystem* Router = GetCommandRouter(); Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic)
    {
        BeginAttackMoveTargeting();
    }
}

void AWW3PlayerController::OnKeySPressed()
{
    if (const UWW3CommandRouterSubsystem* Router = GetCommandRouter(); Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic)
    {
        StopSelectedUnits();
    }
}

void AWW3PlayerController::OnKeyXPressed()
{
    if (const UWW3CommandRouterSubsystem* Router = GetCommandRouter(); Router && Router->GetControlProfile() == EWW3ControlProfile::ZeroHourClassic)
    {
        ScatterSelectedUnits();
        return;
    }
    const double NowSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    if (LastStopKeyTime > 0.0 && (NowSec - LastStopKeyTime) <= 0.42)
    {
        LastStopKeyTime = 0.0;
        ScatterSelectedUnits();
        return;
    }
    LastStopKeyTime = NowSec;
    StopSelectedUnits();
}

void AWW3PlayerController::OnKeyRPressed()
{
    if (CommandMode == EWW3CommandMode::PlaceBuilding)
    {
        RotateBuildGhost(45.f);
        return;
    }
    RetreatSelectedUnits();
}

void AWW3PlayerController::TickAutoPlaytest(float Dt)
{
    AWW3GameMode* GM = GetWW3GM();
    AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD());
    UWorld* W = GetWorld();
    if (!GM || !Hud || !W) return;

    PlaytestTimer += Dt;
    PlaytestFrameSum += Dt;
    PlaytestFrames++;

    auto Snap = [&](const TCHAR* Name)
    {
        ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=%s"), Name), false);
        PlaytestLog += FString::Printf(TEXT("[t=%.1fs] SHOT %s\n"), PlaytestTimer, Name);
    };

    auto GroundLoc = [&](float X, float Y) -> FVector
    {
        FVector P(X, Y, 0.f);
        if (UWW3PathfindingSubsystem* PS = W->GetSubsystem<UWW3PathfindingSubsystem>(); PS && PS->IsGridBuilt())
        {
            P.Z = PS->SampleTerrainHeightZ(P, true);
        }
        else
        {
            FHitResult H;
            if (W->LineTraceSingleByObjectType(H, FVector(X, Y, 4000.f), FVector(X, Y, -2000.f), FCollisionObjectQueryParams(ECC_WorldStatic)))
            {
                P.Z = H.ImpactPoint.Z;
            }
        }
        return P;
    };

    auto SetPlaytestCamera = [&](const FVector& FocusWorld, float ArmLenCm, float YawDeg, float TargetPitchDeg)
    {
        DesiredArmLength = ArmLenCm;
        CameraYaw = YawDeg;
        const float ZoomAlpha = FMath::Clamp((ArmLenCm - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
        const float DefaultAlpha = FMath::Clamp((DefaultArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.05f, 0.95f);
        const float PitchFrac = FMath::Clamp((DefaultPitchDeg - LowPitchDeg) / FMath::Min(-1.f, HighPitchDeg - LowPitchDeg), 0.05f, 0.95f);
        const float PitchExp = FMath::Clamp(FMath::Loge(PitchFrac) / FMath::Loge(DefaultAlpha), 0.20f, 3.0f);
        const float BasePitch = FMath::Lerp(LowPitchDeg, HighPitchDeg, FMath::Pow(ZoomAlpha, PitchExp));
        ManualPitchOffset = FMath::Clamp(TargetPitchDeg - BasePitch, -65.f, 75.f);
        if (AWW3CameraPawn* Cam = GetCamPawn())
        {
            Cam->SetActorLocation(FVector(
                FMath::Clamp<double>(FocusWorld.X, -22000.0, 22000.0),
                FMath::Clamp<double>(FocusWorld.Y, -16000.0, 16000.0),
                FocusWorld.Z));
            Cam->SetActorRotation(FRotator(0.f, YawDeg, 0.f));
            if (Cam->Arm)
            {
                Cam->Arm->TargetArmLength = ArmLenCm;
                Cam->Arm->SetRelativeRotation(FRotator(TargetPitchDeg, 0.f, 0.f));
            }
        }
    };

    // Track transient Main Menu courtyard backdrop actors so they are cleaned up cleanly before gameplay begins
    static TArray<TWeakObjectPtr<AWW3Entity>> GMenuBackdropUnits;
    static int32 GMenuBackdropSmokeHandle = 0;

    // Keep designated open-sand forward squad pinned flat prone every tick during Stages 7, 17, 20, 21, 18, 19, 8 (ref3_suppression.png)
    if (GM->bIsAuthoredMap && (PlaytestStage == 7 || PlaytestStage == 17 || PlaytestStage == 20 || PlaytestStage == 21 || PlaytestStage == 18 || PlaytestStage == 19 || PlaytestStage == 8))
    {
        const FVector PinnedAnchor(-12350.f, 1360.f, 0.f);
        AWW3Entity* BestPinned = nullptr;
        float BestD2 = FMath::Square(950.f);
        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Category == EWW3Category::Infantry && !E->Def.IsSingleModelInfantry() && !E->IsHeroUnit())
            {
                const float D2 = static_cast<float>(FVector::DistSquared2D(E->GetActorLocation(), PinnedAnchor));
                if (D2 < BestD2)
                {
                    BestD2 = D2;
                    BestPinned = E;
                }
            }
        }
        if (BestPinned)
        {
            BestPinned->Suppression = 0.99f;
            BestPinned->OrderStop();
        }
    }

    // Stage 0: Open CommonUI Main Menu (TopLevel with PauseMode=false) and capture real War Room, BattleSetup & Settings
    if (PlaytestStage == 0 && PlaytestTimer >= 1.5f)
    {
        GM->bInMainMenu = true;
        Hud->MenuSubPage = 0;
        if (GM->bIsAuthoredMap)
        {
            // Wide low-angle cinematic desert vista framing the fortified West Compound walls, watchtower, dunes & distant oasis palms
            SetPlaytestCamera(GroundLoc(-14800.f, 1400.f) + FVector(0.f, 0.f, 160.f), 4100.f, -42.f, -26.f);

            // Living Main Menu atmosphere: 2 patrolling infantry squads + parked Humvee/Technical & Abrams/T-72 inside courtyard (>5m clear of adobe walls!) + faint distant smoke beyond the wall
            GMenuBackdropUnits.Reset();
            if (AWW3Entity* Patrol0 = GM->SpawnEntity(PlayerTeam, TEXT("inf"), false, GroundLoc(-15100.f, 960.f), true, 5.f))
            {
                Patrol0->OrderMove(GroundLoc(-14400.f, 1020.f), false);
                GMenuBackdropUnits.Add(Patrol0);
            }
            if (AWW3Entity* Patrol1 = GM->SpawnEntity(PlayerTeam, TEXT("inf"), false, GroundLoc(-14820.f, 1820.f), true, -20.f))
            {
                Patrol1->OrderMove(GroundLoc(-14420.f, 1680.f), false);
                GMenuBackdropUnits.Add(Patrol1);
            }
            const FWW3FactionDef* MenuFac = GM->GetTeamFaction(PlayerTeam);
            const FName MenuJeepKey = (MenuFac && MenuFac->Units.Contains(TEXT("jeep"))) ? TEXT("jeep") : TEXT("tank");
            if (AWW3Entity* ParkedJeep = GM->SpawnEntity(PlayerTeam, MenuJeepKey, false, GroundLoc(-14680.f, 1520.f), true, -22.f))
            {
                ParkedJeep->OrderStop();
                GMenuBackdropUnits.Add(ParkedJeep);
            }
            if (AWW3Entity* ParkedTank = GM->SpawnEntity(PlayerTeam, TEXT("tank"), false, GroundLoc(-15420.f, 1180.f), true, -24.f))
            {
                ParkedTank->OrderStop();
                GMenuBackdropUnits.Add(ParkedTank);
            }
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                GMenuBackdropSmokeHandle = VfxDir->SpawnSmokeColumn(GroundLoc(-11800.f, 2200.f), 22.f, 0.65f);
            }
        }
        PlaytestStage = 10;
    }
    else if (PlaytestStage == 10 && PlaytestTimer >= 2.0f)
    {
        if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
        {
            MenuW->SetPauseMenuMode(false);
            MenuW->NavigateToScreen(EWW3MenuScreen::TopLevel);
        }
        PlaytestStage = 1;
    }
    else if (PlaytestStage == 1 && PlaytestTimer >= 3.0f)
    {
        Snap(TEXT("01_main_menu_warroom"));
        PlaytestStage = 11;
    }
    else if (PlaytestStage == 11 && PlaytestTimer >= 3.4f)
    {
        Hud->MenuSubPage = 1;
        if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
        {
            MenuW->SetPauseMenuMode(false);
            MenuW->NavigateToScreen(EWW3MenuScreen::BattleSetup);
        }
        PlaytestStage = 2;
    }
    // Stage 2: Capture Skirmish Battle Setup (with 22 Flags & Minimap preview), then switch to Settings
    else if (PlaytestStage == 2 && PlaytestTimer >= 4.4f)
    {
        Snap(TEXT("02_skirmish_setup"));
        PlaytestStage = 12;
    }
    else if (PlaytestStage == 12 && PlaytestTimer >= 4.8f)
    {
        Hud->MenuSubPage = 2;
        if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
        {
            MenuW->SetPauseMenuMode(false);
            MenuW->NavigateToScreen(EWW3MenuScreen::Settings);
        }
        PlaytestStage = 3;
    }
    else if (PlaytestStage == 3 && PlaytestTimer >= 5.6f)
    {
        Snap(TEXT("03_settings_menu"));
        PlaytestStage = 13;
    }
    else if (PlaytestStage == 13 && PlaytestTimer >= 6.0f)
    {
        if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
        {
            MenuW->SetPauseMenuMode(true);
            MenuW->ResetToRootScreen();
        }
        GM->bInMainMenu = false;
        Hud->MenuSubPage = 0;
        CameraYaw = 0.f;
        ManualPitchOffset = 0.f;
        if (GM->bIsAuthoredMap)
        {
            // Clean up transient Main Menu courtyard backdrop actors/smoke before opening battle
            for (const TWeakObjectPtr<AWW3Entity>& WBackdrop : GMenuBackdropUnits)
            {
                if (AWW3Entity* BackdropEnt = WBackdrop.Get())
                {
                    GM->Entities.RemoveAll([BackdropEnt](const TObjectPtr<AWW3Entity>& Item) { return Item.Get() == BackdropEnt; });
                    BackdropEnt->Destroy();
                }
            }
            GMenuBackdropUnits.Reset();
            if (GMenuBackdropSmokeHandle > 0)
            {
                if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
                {
                    VfxDir->StopEmitter(GMenuBackdropSmokeHandle);
                }
                GMenuBackdropSmokeHandle = 0;
            }

            // Establish a real contested Blue-vs-Red frontline on both battlefield territory borders and circular minimap (ref5/ref6)
            const int32 EnemyTeam = (PlayerTeam == 0) ? 1 : 0;
            GM->SetAuthoredSectorOwner(TEXT("Sector_Compound"), PlayerTeam);
            GM->SetAuthoredSectorOwner(TEXT("Sector_WadiCrossing"), EnemyTeam);
        }
        if (AWW3Entity* HQ = GM->FindHQ(PlayerTeam))
        {
            JumpCameraToWorld(HQ->GetActorLocation() + FVector(1250.f, -120.f, 0.f));
        }
        else
        {
            JumpCameraToHQ();
        }
        DesiredArmLength = 4600.f;
        PlaytestStage = 4;
    }
    // Stage 4: Capture Opening Battle HQ + Sunlit Foliage + Trees + Crates
    else if (PlaytestStage == 4 && PlaytestTimer >= 7.2f)
    {
        Snap(TEXT("04_battle_opening_hq"));
        PlaytestStage = 14;
    }
    else if (PlaytestStage == 14 && PlaytestTimer >= 7.6f)
    {
        // Place War Factory with Dozer + select Barracks & queue infantry
        AWW3Entity* HQ = GM->FindHQ(PlayerTeam);
        AWW3Entity* Dozer = FindBestDozer();
        const FVector FacSpot = HQ ? HQ->GetActorLocation() + FVector(1200.f, -2100.f, 0.f) : FVector(-9800.f, -2100.f, 0.f);
        AWW3Entity* Fac = GM->TryPlaceBuilding(PlayerTeam, TEXT("factory"), FacSpot, Dozer);
        PlaytestLog += FString::Printf(TEXT("[t=%.1fs] PlaceFactory=%d Dozer=%d\n"), PlaytestTimer, Fac ? 1 : 0, Dozer ? 1 : 0);

        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E->IsAlive() && E->Team == PlayerTeam && E->Def.Key == TEXT("barracks"))
            {
                FString Why;
                bool bQ = GM->TryQueueUnit(E, TEXT("inf"), &Why);
                ClearSelection();
                E->SetSelected(true);
                Selected.Add(E);
                PlaytestLog += FString::Printf(TEXT("[t=%.1fs] QueueInf=%d (%s)\n"), PlaytestTimer, bQ ? 1 : 0, *Why);
                break;
            }
        }
        PlaytestStage = 5;
    }
    // Stage 5: Capture Selected Barracks Production Queue + Dozer constructing War Factory
    else if (PlaytestStage == 5 && PlaytestTimer >= 9.2f)
    {
        Snap(TEXT("05_selected_and_build"));
        PlaytestStage = 15;
    }
    else if (PlaytestStage == 15 && PlaytestTimer >= 9.6f)
    {
        // Close-up realism shot on skeletal infantry + skeletal Commander + 0.78x CoH armor + fresh curving twin track ruts!
        SelectAllCombatUnits();
        if (GM->bIsAuthoredMap)
        {
            // Clean open-sand road east of East Gate (-13600, 1140): >= 750 cm vehicle spacing & >= 450 cm clearance from every pillar/T-wall/hedgehog/barrel!
            int32 VehMoved = 0;
            int32 InfMoved = 0;
            bool bHeroPlaced = false;
            for (AWW3Entity* E : GM->Entities)
            {
                if (!E || !E->IsAlive() || E->Team != PlayerTeam || !E->IsCombatUnit()) continue;
                if (E->Def.Category == EWW3Category::Vehicle && VehMoved < 2)
                {
                    const FVector StartPt = (VehMoved == 0) ? GroundLoc(-12850.f, 1140.f) : GroundLoc(-11900.f, 1580.f);
                    const FVector GoalPt  = (VehMoved == 0) ? GroundLoc(-11850.f, 1140.f) : GroundLoc(-10900.f, 1580.f);
                    E->SetActorLocation(StartPt);
                    E->SetActorRotation(FRotator(0.f, 0.f, 0.f));
                    E->OrderMove(GoalPt, false);
                    ++VehMoved;
                }
                else if (E->IsHeroUnit() && !bHeroPlaced)
                {
                    const FVector HeroPt = GroundLoc(-12580.f, 1420.f);
                    E->SetActorLocation(HeroPt);
                    E->SetActorRotation(FRotator(0.f, 0.f, 0.f));
                    E->OrderStop();
                    bHeroPlaced = true;
                }
                else if (E->Def.Category == EWW3Category::Infantry && !E->IsHeroUnit() && InfMoved < 2)
                {
                    // Generous >= 420 cm tactical clearance from both vehicle rear bumpers & flanks so zero soldiers crowd or clip!
                    const FVector StartPt = (InfMoved == 0) ? GroundLoc(-12780.f, 1780.f) : GroundLoc(-12950.f, 640.f);
                    const FVector GoalPt  = (InfMoved == 0) ? GroundLoc(-12360.f, 1780.f) : GroundLoc(-12450.f, 640.f);
                    E->SetActorLocation(StartPt);
                    E->SetActorRotation(FRotator(0.f, 0.f, 0.f));
                    E->OrderMove(GoalPt, false);
                    ++InfMoved;
                }
            }
            SetPlaytestCamera(GroundLoc(-12250.f, 1180.f), 2200.f, -22.f, -30.f);
        }
        else
        {
            if (AWW3Entity* HQ = GM->FindHQ(PlayerTeam))
            {
                JumpCameraToWorld(HQ->GetActorLocation() + FVector(2200.f, 60.f, 0.f));
            }
            DesiredArmLength = 2250.f;
        }
        PlaytestStage = 6;
    }
    // Stage 6: Close-up unit hyper-realism audit
    else if (PlaytestStage == 6 && PlaytestTimer >= 11.2f)
    {
        Snap(TEXT("06_closeup_units_realism"));
        PlaytestStage = 16;
    }
    else if (PlaytestStage == 16 && PlaytestTimer >= 11.6f)
    {
        if (GM->bIsAuthoredMap)
        {
            // Clean zero-clipping compound defense & open killzone clash around East Gate (-13600, 1140):
            // Every vehicle maintains >= 750 cm spacing and >= 450 cm clearance from East Gate pillars (-13600, 620..840 & 1440..1650),
            // T-walls (-12400, 150 / 2150), hedgehogs (-11800, 200 / 2100), crates, and barrels!
            const FVector USCoverSpots[5] = {
                GroundLoc(-14680.f,  580.f), // Safe SW side of Interior Sandbag MG Nest (-14550, 420), clear of C_Drums3 (-13880, 520)
                GroundLoc(-14260.f, 1460.f), // Open courtyard behind C_Hesco1 (-13920, 1650), >= 260 cm clear of East Gate pillars & Hesco
                GroundLoc(-12350.f, 1360.f), // Crystal-clear sunlit open sand in killzone: GUARANTEED FLAT PRONE-PINNED 4-man squad (Suppression = 0.99f!)
                GroundLoc(-14950.f, -100.f), // Safe interior >= 300 cm clear south of Breached North Wall (-15000, -400)
                GroundLoc(-14060.f, 2260.f)  // Safe interior SE courtyard >= 260 cm clear of East Gate SE corner wall
            };
            // Player vehicles cleanly staged with generous sunlit sand clearance around the prone-pinned squad at (-12350, 1360):
            //   [0] Lead MBT on open southern lane (-12950, 880) -> advances slowly east to (-12500, 880)
            //   [1] Support MBT cleanly inside wide open courtyard (-14900, 1140) -> (-14550, 1140), 950+ cm clear of East Gate
            //   [2] Recon Humvee/Hilux on open southern approach (-13050, 2800) -> (-12550, 2800), >= 550 cm clear of SE corner & T-wall
            const FVector USVehStarts[3] = {
                GroundLoc(-12950.f,  880.f),
                GroundLoc(-14900.f, 1140.f),
                GroundLoc(-13050.f, 2800.f)
            };
            const FVector USVehGoals[3] = {
                GroundLoc(-12500.f,  880.f),
                GroundLoc(-14550.f, 1140.f),
                GroundLoc(-12550.f, 2800.f)
            };
            int32 USInfIdx = 0;
            int32 USVehIdx = 0;
            for (AWW3Entity* E : GM->Entities)
            {
                if (!E || !E->IsAlive() || E->Team != PlayerTeam || !E->IsCombatUnit()) continue;
                if (E->IsHeroUnit() || E->Def.IsForceCommanderUnit())
                {
                    // Move Force Commander safely behind West Compound wall so he NEVER stands next to the prone-pinned squad!
                    E->SetActorLocation(GroundLoc(-14250.f, 1450.f));
                    E->SetActorRotation(FRotator(0.f, 0.f, 0.f));
                    E->OrderStop();
                }
                else if (E->Def.Category == EWW3Category::Infantry && !E->Def.IsSingleModelInfantry() && USInfIdx < 5)
                {
                    E->SetActorLocation(USCoverSpots[USInfIdx]);
                    E->SetActorRotation(FRotator(0.f, 5.f, 0.f));
                    if (USInfIdx == 2)
                    {
                        // Exposed forward squad pinned flat prone on open sand right in camera view
                        E->Suppression = 0.99f;
                        E->OrderStop();
                    }
                    else
                    {
                        E->OrderMove(USCoverSpots[USInfIdx] + FVector(30.f, 0.f, 0.f), true);
                    }
                    ++USInfIdx;
                }
                else if (E->Def.Category == EWW3Category::Vehicle && USVehIdx < 3)
                {
                    E->SetActorLocation(USVehStarts[USVehIdx]);
                    E->SetActorRotation(FRotator(0.f, 0.f, 0.f));
                    E->OrderMove(USVehGoals[USVehIdx], true);
                    ++USVehIdx;
                }
            }

            // OPFOR assault force approaching cleanly from the East (>= 850 cm spacing between vehicles, >= 500 cm from hedgehogs/T-walls!)
            const int32 EnemyTeam = (PlayerTeam == 0) ? 1 : 0;
            const FVector OpforInfSpecs[4] = {
                GroundLoc(-12040.f,  360.f), // Clear east/south of FL_CompTWallN (-12400, 150) with generous wall-corner standoff
                GroundLoc(-12040.f, 1940.f), // Clear east/north of FL_CompTWallS (-12400, 2150) with generous wall-corner standoff
                GroundLoc(-11550.f, 1280.f), // Open approach road
                GroundLoc(-14800.f, -950.f)  // Assaulting breached North Wall
            };
            for (int32 k = 0; k < 4; ++k)
            {
                if (AWW3Entity* OpInf = GM->SpawnEntity(EnemyTeam, TEXT("inf"), false, OpforInfSpecs[k], true, 180.f))
                {
                    OpInf->OrderMove(OpforInfSpecs[k] + FVector(-120.f, 0.f, 0.f), true);
                    if (k == 2) OpInf->Suppression = 0.90f;
                }
            }
            if (AWW3Entity* OpTank1 = GM->SpawnEntity(EnemyTeam, TEXT("tank"), false, GroundLoc(-10600.f, 860.f), true, 180.f))
            {
                // Advance cleanly onto firing lane (non-attack-move during 07 approach so stray tank shells never drop smoke/blast onto the pinned squad at (-12350, 1360)!)
                OpTank1->OrderMove(GroundLoc(-11250.f, 920.f), false);
            }
            if (AWW3Entity* OpTank2 = GM->SpawnEntity(EnemyTeam, TEXT("tank"), false, GroundLoc(-10550.f, 1740.f), true, 180.f))
            {
                OpTank2->OrderMove(GroundLoc(-11150.f, 1680.f), false);
            }
            const FWW3FactionDef* OpFac = GM->GetTeamFaction(EnemyTeam);
            if (OpFac && OpFac->Units.Contains(TEXT("jeep")))
            {
                if (AWW3Entity* OpTech = GM->SpawnEntity(EnemyTeam, TEXT("jeep"), false, GroundLoc(-10900.f, -120.f), true, 180.f))
                {
                    OpTech->OrderMove(GroundLoc(-11350.f, -60.f), true);
                }
            }

            bShowSupplyOverlay = false;
            SetPlaytestCamera(GroundLoc(-12800.f, 1180.f), 3600.f, -20.f, -38.f);
        }
        else
        {
            // Frame West Midfield Town + Power Plant + Mediterranean Compounds + Trees + Wild Grass (1:1 comparison with Screenshot 3!)
            JumpCameraToWorld(FVector(-3800.f, 2550.f, 0.f));
            DesiredArmLength = 3900.f;
            bShowSupplyOverlay = false;
        }
        PlaytestStage = 7;
    }
    // Stage 7: Capture West Midfield Town + Power Plant + Sunlit Mediterranean Environment!
    else if (PlaytestStage == 7 && PlaytestTimer >= 13.2f)
    {
        Snap(TEXT("07_midfield_supply_and_combat"));
        PlaytestStage = 17;
    }
    else if (PlaytestStage == 17 && PlaytestTimer >= 13.6f)
    {
        if (GM->bIsAuthoredMap)
        {
            // Heavy combined-arms battle, burning wreck fire, vehicle crit & off-map artillery barrage in the open killzone!
            const int32 EnemyTeam = (PlayerTeam == 0) ? 1 : 0;
            if (AWW3Entity* ReinfTank = GM->SpawnEntity(EnemyTeam, TEXT("tank"), false, GroundLoc(-9750.f, 1300.f), true, 180.f))
            {
                ReinfTank->OrderMove(GroundLoc(-10350.f, 1300.f), true);
            }
            if (AWW3Entity* ReinfInf = GM->SpawnEntity(EnemyTeam, TEXT("inf"), false, GroundLoc(-11250.f, 1460.f), true, 180.f))
            {
                ReinfInf->OrderMove(GroundLoc(-11650.f, 1420.f), true);
            }

            // Inflict penetrating hit + Engine Damaged critical on one frontline enemy tank so vehicle crit telemetry & smoke show cleanly
            for (AWW3Entity* E : GM->Entities)
            {
                if (E && E->IsAlive() && E->Team == EnemyTeam && E->Def.Category == EWW3Category::Vehicle
                    && FVector::Dist2D(E->GetActorLocation(), FVector(-11200.f, 1100.f, 0.f)) < 2600.f)
                {
                    E->VehicleCritsMask |= WW3CombatConst::CritBit(EWW3VehicleCritType::EngineDamaged);
                    E->Health = FMath::Min(E->Health, E->MaxHealth * 0.58f);
                    break;
                }
            }

            // Stamp 4 prominent dark charred blast craters (Radius 310..380 cm) directly in sunlit 08 killzone sand
            // (including 2 completely unobstructed foreground/midground craters never hidden under smoke!) + 1 burning wreck fire (ref5/ref7)
            if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
            {
                const FVector WreckLoc = GroundLoc(-11650.f, 920.f);
                VfxDir->SpawnWreckFire(WreckLoc, 45.f, 1.25f);
                // 2 unobstructed foreground/midground sunlit sand craters (no smoke covering them!)
                const FVector FgCrater1 = GroundLoc(-12480.f, 1340.f);
                const FVector FgCrater2 = GroundLoc(-12120.f, 1620.f);
                VfxDir->StampCraterDecal(FgCrater1, 340.f, false);
                VfxDir->StampCraterDecal(FgCrater1, 240.f, true);
                VfxDir->StampCraterDecal(FgCrater2, 365.f, false);
                VfxDir->StampCraterDecal(FgCrater2, 255.f, true);
                // 2 active combat-zone craters (midground + burning wreck)
                VfxDir->StampCraterDecal(GroundLoc(-11920.f, 1020.f), 320.f, false);
                VfxDir->StampCraterDecal(WreckLoc, 380.f, false);
            }

            // Call off-map artillery barrage directly onto the OPFOR assault column outside the compound gate
            FString Msg;
            GM->TryUseGeneralPower(PlayerTeam, GroundLoc(-11400.f, 1250.f), &Msg);
            PlaytestLog += FString::Printf(TEXT("[t=%.1fs] GeneralPower(DesertCompound): %s\n"), PlaytestTimer, *Msg);
            SetPlaytestCamera(GroundLoc(-12150.f, 1180.f), 3600.f, -18.f, -36.f);
            PlaytestStage = 20;
        }
        else
        {
            // Stage live combined-arms bridge battle + billowing CoH3 volumetric explosions & smoke!
            GM->SpawnEntity(1, TEXT("tank"), false, FVector(1520.f, -260.f, 16.f), true, 180.f);
            GM->SpawnEntity(1, TEXT("tank"), false, FVector(1680.f,  260.f, 16.f), true, 180.f);
            GM->SpawnEntity(1, TEXT("inf"),  false, FVector(1020.f, -180.f, 16.f), true, 180.f);
            GM->SpawnEntity(1, TEXT("inf"),  false, FVector(1060.f,  220.f, 16.f), true, 180.f);
            int32 Moved = 0;
            for (AWW3Entity* E : GM->Entities)
            {
                if (E && E->IsAlive() && E->Team == PlayerTeam && E->IsCombatUnit())
                {
                    if (E->Def.Category == EWW3Category::Aircraft)
                    {
                        E->SetActorLocation(FVector(-1200.f, 1750.f, 520.f));
                        E->OrderMove(FVector(900.f, 1550.f, 520.f), true);
                        continue;
                    }
                    const float LaneY = (Moved % 2 == 0) ? -250.f : 250.f;
                    const float ColX  = -780.f - (Moved / 2) * 560.f;
                    E->SetActorLocation(FVector(ColX, LaneY, 18.f));
                    E->OrderMove(FVector(420.f - (Moved / 2) * 260.f, LaneY, 18.f), true);
                    ++Moved;
                }
            }
            ActivateLeaderAbility();
            FString Msg;
            GM->TryUseGeneralPower(PlayerTeam, FVector(1100.f, 50.f, 0.f), &Msg);
            PlaytestLog += FString::Printf(TEXT("[t=%.1fs] GeneralPower: %s\n"), PlaytestTimer, *Msg);
            DesiredArmLength = 3700.f;
            JumpCameraToWorld(FVector(420.f, 20.f, 0.f));
            PlaytestStage = 8;
        }
    }
    // Stage 20 (Authored Map): 0.65s BEFORE 08 snaps -> launch descending barrage rocket across unobstructed sunlit left-to-center sky (ref5!)
    else if (PlaytestStage == 20 && PlaytestTimer >= 15.35f)
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            const FVector RocketStart  = GroundLoc(-13250.f, 2050.f) + FVector(0.f, 0.f, 760.f);
            const FVector RocketTarget = GroundLoc(-11820.f, 1240.f);
            VfxDir->SpawnIncomingRocketDemo(RocketStart, RocketTarget, 0.95f, 1.20f);
        }
        PlaytestStage = 21;
    }
    // Stage 21 (Authored Map): 0.28s BEFORE 08 snaps -> detonate Blast2 (Medium) so snap catches roaring flame + dark soot plume!
    else if (PlaytestStage == 21 && PlaytestTimer >= 15.72f)
    {
        const FVector Blast2 = GroundLoc(-11200.f, 1020.f);
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->PlayExplosion(EWW3VfxExplosionSize::Medium, Blast2, EWW3VfxSurface::Sand);
        }
        PlaytestStage = 18;
    }
    // Stage 18 (Authored Map): 0.14s BEFORE 08 snaps -> detonate Blast1 (Large) right at peak incandescent fireball + radial sparks + combat callouts!
    else if (PlaytestStage == 18 && PlaytestTimer >= 15.86f)
    {
        const FVector Blast1 = GroundLoc(-11750.f, 1340.f);
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            VfxDir->PlayExplosion(EWW3VfxExplosionSize::Large, Blast1, EWW3VfxSurface::Sand);
        }
        FWW3CombatMechanics::PushCombatWorldText(
            W,
            Blast1 + FVector(0.f, 0.f, 210.f),
            TEXT("+25 XP"),
            FLinearColor(0.36f, 0.96f, 0.28f, 1.f),
            2.2f);
        const int32 EnemyTeam = (PlayerTeam == 0) ? 1 : 0;
        AWW3Entity* CalloutOpVeh = nullptr;
        AWW3Entity* CalloutUSVeh = nullptr;
        for (AWW3Entity* E : GM->Entities)
        {
            if (!E || !E->IsAlive() || E->Def.Category != EWW3Category::Vehicle) continue;
            const FVector Loc = E->GetActorLocation();
            if (E->Team == EnemyTeam && FVector::Dist2D(Loc, FVector(-11200.f, 1100.f, 0.f)) < 2600.f)
            {
                if (!CalloutOpVeh || E->HasVehicleCrit(EWW3VehicleCritType::EngineDamaged))
                {
                    CalloutOpVeh = E;
                }
            }
            else if (E->Team == PlayerTeam && FVector::Dist2D(Loc, FVector(-12500.f, 1200.f, 0.f)) < 2200.f)
            {
                if (!CalloutUSVeh || FVector::Dist2D(Loc, FVector(-12500.f, 880.f, 0.f)) < 1400.f)
                {
                    CalloutUSVeh = E;
                }
            }
        }
        const FVector EngDmgPos = CalloutOpVeh
            ? (CalloutOpVeh->GetActorLocation() + FVector(0.f, 0.f, CalloutOpVeh->GetTopZ() - CalloutOpVeh->GetActorLocation().Z + 82.f))
            : (GroundLoc(-11250.f, 920.f) + FVector(0.f, 0.f, 225.f));
        FWW3CombatMechanics::PushCombatWorldText(
            W,
            EngDmgPos,
            FWW3CombatMechanics::GetVehicleCritLabel(EWW3VehicleCritType::EngineDamaged),
            FLinearColor(1.0f, 0.27f, 0.23f, 1.f), // Crimson #FF453A
            2.1f);
        const FVector DeflectPos = CalloutUSVeh
            ? (CalloutUSVeh->GetActorLocation() + FVector(0.f, 0.f, CalloutUSVeh->GetTopZ() - CalloutUSVeh->GetActorLocation().Z + 76.f))
            : (GroundLoc(-12500.f, 880.f) + FVector(0.f, 0.f, 220.f));
        FWW3CombatMechanics::PushCombatWorldText(
            W,
            DeflectPos,
            TEXT("Deflected"),
            FLinearColor(1.0f, 0.88f, 0.40f, 1.f), // Warm gold #FFE066
            2.0f);
        PlaytestStage = 19;
    }
    // Stage 19 (Authored Map): 0.08s BEFORE 08 snaps -> fire crisp star-burst muzzle flashes & rich golden-amber tracers right from actual vehicle barrels!
    else if (PlaytestStage == 19 && PlaytestTimer >= 15.92f)
    {
        if (UWW3VfxDirector* VfxDir = W->GetSubsystem<UWW3VfxDirector>())
        {
            const int32 EnemyTeam = (PlayerTeam == 0) ? 1 : 0;
            AWW3Entity* USTank = nullptr;
            AWW3Entity* USLight = nullptr;
            AWW3Entity* OpTank1 = nullptr;
            AWW3Entity* OpTank2 = nullptr;
            for (AWW3Entity* E : GM->Entities)
            {
                if (!E || !E->IsAlive() || E->Def.Category != EWW3Category::Vehicle) continue;
                const FVector Loc = E->GetActorLocation();
                if (E->Team == PlayerTeam)
                {
                    if (!USTank && FVector::Dist2D(Loc, FVector(-12500.f, 880.f, 0.f)) < 1400.f) USTank = E;
                    else if (!USLight && FVector::Dist2D(Loc, FVector(-12550.f, 2200.f, 0.f)) < 1800.f) USLight = E;
                }
                else if (E->Team == EnemyTeam)
                {
                    if (!OpTank1 && FVector::Dist2D(Loc, FVector(-11200.f, 940.f, 0.f)) < 1500.f) OpTank1 = E;
                    else if (!OpTank2 && FVector::Dist2D(Loc, FVector(-11150.f, 1660.f, 0.f)) < 1600.f) OpTank2 = E;
                }
            }

            const FVector OpTankAim = (OpTank1 ? OpTank1->GetActorLocation() : GroundLoc(-11200.f, 940.f)) + FVector(0.f, 0.f, 145.f);
            const FVector USGateAim = (USTank  ? USTank->GetActorLocation()  : GroundLoc(-12550.f, 920.f)) + FVector(0.f, 0.f, 135.f);

            FVector TankMuzzle = GroundLoc(-12500.f, 880.f) + FVector(210.f, 0.f, 155.f);
            if (USTank)
            {
                const FVector Dir = (OpTankAim - USTank->GetActorLocation()).GetSafeNormal2D();
                TankMuzzle = USTank->GetActorLocation() + Dir * 235.f + FVector(0.f, 0.f, 158.f);
            }
            FVector OpMuzzle2 = GroundLoc(-11150.f, 1660.f) + FVector(-210.f, 0.f, 155.f);
            if (OpTank2)
            {
                const FVector Dir = (USGateAim - OpTank2->GetActorLocation()).GetSafeNormal2D();
                OpMuzzle2 = OpTank2->GetActorLocation() + Dir * 235.f + FVector(0.f, 0.f, 155.f);
            }
            const FVector MGNestLoc = USLight
                ? (USLight->GetActorLocation() + (OpTankAim - USLight->GetActorLocation()).GetSafeNormal2D() * 115.f + FVector(0.f, 0.f, 165.f))
                : (GroundLoc(-14500.f, 520.f) + FVector(0.f, 0.f, 125.f));
            const FVector OpInfAim = GroundLoc(-11600.f, 1280.f) + FVector(0.f, 0.f, 105.f);

            VfxDir->PlayMuzzle(TankMuzzle, (OpTankAim - TankMuzzle).GetSafeNormal(), EWW3VfxWeaponClass::TankCannon);
            VfxDir->PlayMuzzle(OpMuzzle2,  (USGateAim - OpMuzzle2).GetSafeNormal(),  EWW3VfxWeaponClass::TankCannon);
            VfxDir->PlayMuzzle(MGNestLoc,  (OpInfAim - MGNestLoc).GetSafeNormal(),   EWW3VfxWeaponClass::MG);

            // Crisp narrow golden-amber tank & MG tracers (WidthCm 5.5..7.5, saturated amber-gold!)
            VfxDir->SpawnTracer(TankMuzzle, OpTankAim, 24000.f, 7.5f, FLinearColor(1.0f, 0.36f, 0.03f, 1.f));
            VfxDir->SpawnTracer(OpMuzzle2,  USGateAim, 24000.f, 7.0f, FLinearColor(1.0f, 0.36f, 0.03f, 1.f));
            VfxDir->SpawnTracer(MGNestLoc,  OpInfAim,  28000.f, 5.5f, FLinearColor(1.0f, 0.36f, 0.03f, 1.f));
            VfxDir->SpawnTracer(GroundLoc(-12040.f, 360.f) + FVector(0.f, 0.f, 115.f),
                                GroundLoc(-13550.f, 700.f) + FVector(0.f, 0.f, 115.f),
                                26000.f, 5.5f, FLinearColor(1.0f, 0.36f, 0.03f, 1.f));
        }
        PlaytestStage = 8;
    }
    // Stage 8: Capture Heavy Combined-Arms Battle + Billowing Volumetric Smoke & Fireballs!
    else if (PlaytestStage == 8 && PlaytestTimer >= 16.0f)
    {
        Snap(TEXT("08_heavy_combat_and_barrage"));
        PlaytestStage = 9;
    }
    // Stage 9: Let combat run another 5s, check stacking/kills/audio/FPS, write report & quit cleanly!
    else if (PlaytestStage == 9 && PlaytestTimer >= 19.5f)
    {
        const float AvgFPS = PlaytestFrameSum > 0.f ? (PlaytestFrames / PlaytestFrameSum) : 0.f;
        const FWW3TeamState* T0 = GM->GetTeamConst(0);
        const FWW3TeamState* T1 = GM->GetTeamConst(1);
        UWW3TerritorySubsystem* Terr = W->GetSubsystem<UWW3TerritorySubsystem>();
        UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>();

        // Audit for stacked/overlapping ground units using real visual radii & ground-domain filter
        int32 OverlapPairs = 0;
        for (int32 i = 0; i < GM->Entities.Num(); ++i)
        {
            AWW3Entity* A = GM->Entities[i];
            if (!A || !A->IsAlive() || A->IsBuilding()) continue;
            const EWW3NavDomain DomA = A->GetNavDomain();
            if (DomA != EWW3NavDomain::GroundVehicle && DomA != EWW3NavDomain::Infantry) continue;
            for (int32 j = i + 1; j < GM->Entities.Num(); ++j)
            {
                AWW3Entity* B = GM->Entities[j];
                if (!B || !B->IsAlive() || B->IsBuilding()) continue;
                const EWW3NavDomain DomB = B->GetNavDomain();
                if (DomB != EWW3NavDomain::GroundVehicle && DomB != EWW3NavDomain::Infantry) continue;
                const float MinSep = (A->GetSelectRadius() + B->GetSelectRadius()) * 0.55f;
                if (FVector::Dist2D(A->GetActorLocation(), B->GetActorLocation()) < MinSep) ++OverlapPairs;
            }
        }

        PlaytestLog += FString::Printf(TEXT("AvgFPS=%.1f TotalEntities=%d OverlapPairs=%d\n"), AvgFPS, GM->Entities.Num(), OverlapPairs);
        if (T0) PlaytestLog += FString::Printf(TEXT("Team0: Funds=%.0f Income=%.1f/s Pwr=%d/%d Kills=%d Losses=%d\n"), T0->Funds, T0->LastIncomePerSec, T0->PowerMade, T0->PowerUsed, T0->Kills, T0->Losses);
        if (T1) PlaytestLog += FString::Printf(TEXT("Team1: Funds=%.0f Income=%.1f/s Pwr=%d/%d Kills=%d Losses=%d\n"), T1->Funds, T1->LastIncomePerSec, T1->PowerMade, T1->PowerUsed, T1->Kills, T1->Losses);
        if (Terr) PlaytestLog += FString::Printf(TEXT("CapturablesOwned: Team0=%d Team1=%d Craters=%d\n"), Terr->CountCapturablesOwned(0), Terr->CountCapturablesOwned(1), Terr->GetCraters().Num());
        if (Aud) PlaytestLog += TEXT("Audio: ") + Aud->GetDiagnosticSummary() + TEXT("\n");
        PlaytestLog += FString::Printf(TEXT("TacticalAlertsActive=%d ScorchMarks=%d ImpactCraters=%d\n"), GM->TacticalAlerts.Num(), GM->ScorchActors.Num(), GM->GetImpactCraterCount());

        FFileHelper::SaveStringToFile(PlaytestLog, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Playtest_Report.txt")));
        PlaytestStage = 99;
        UKismetSystemLibrary::QuitGame(W, this, EQuitPreference::Quit, false);
    }
}

void AWW3PlayerController::FinalizeAuditAndMaybeExit(bool bFinishedFactions)
{
    UWorld* W = GetWorld();
    const FString LogsDir = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Logs"));
    IFileManager::Get().MakeDirectory(*LogsDir, true);

    if (bFinishedFactions)
    {
        FString JsonOut = TEXT("{\n  \"audit_type\": \"WW3_AllFactionsAudit\",\n  \"faction_count\": ")
            + FString::FromInt(AuditFactionJsonEntries.Num())
            + TEXT(",\n  \"factions\": [\n");
        for (int32 i = 0; i < AuditFactionJsonEntries.Num(); ++i)
        {
            JsonOut += AuditFactionJsonEntries[i];
            if (i + 1 < AuditFactionJsonEntries.Num()) JsonOut += TEXT(",");
            JsonOut += TEXT("\n");
        }
        JsonOut += TEXT("  ]\n}\n");
        const FString OutPath = FPaths::Combine(LogsDir, TEXT("WW3_AllFactionsAudit.json"));
        FFileHelper::SaveStringToFile(JsonOut, *OutPath);
        UE_LOG(LogTemp, Display, TEXT("[WW3Audit] Wrote All-Factions Audit (%d factions) to %s"), AuditFactionJsonEntries.Num(), *OutPath);

        bAuditAllFactions = false;
        if (bAuditWorldMaps)
        {
            AuditIndex = 0;
            AuditSubStage = 0;
            AuditTimer = 0.f;
            AuditFrameSum = 0.f;
            AuditFrames = 0;
            return;
        }
    }
    else
    {
        FString JsonOut = TEXT("{\n  \"audit_type\": \"WW3_WorldMapsAudit\",\n  \"map_count\": ")
            + FString::FromInt(AuditMapJsonEntries.Num())
            + TEXT(",\n  \"maps\": [\n");
        for (int32 i = 0; i < AuditMapJsonEntries.Num(); ++i)
        {
            JsonOut += AuditMapJsonEntries[i];
            if (i + 1 < AuditMapJsonEntries.Num()) JsonOut += TEXT(",");
            JsonOut += TEXT("\n");
        }
        JsonOut += TEXT("  ]\n}\n");
        const FString OutPath = FPaths::Combine(LogsDir, TEXT("WW3_WorldMapsAudit.json"));
        FFileHelper::SaveStringToFile(JsonOut, *OutPath);
        UE_LOG(LogTemp, Display, TEXT("[WW3Audit] Wrote World-Maps Audit (%d maps) to %s"), AuditMapJsonEntries.Num(), *OutPath);
        bAuditWorldMaps = false;
    }

    if (bAuditExitOnDone && W)
    {
        UKismetSystemLibrary::QuitGame(W, this, EQuitPreference::Quit, false);
    }
}

void AWW3PlayerController::TickAuditAllFactions(float Dt)
{
    AWW3GameMode* GM = GetWW3GM();
    AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD());
    UWorld* W = GetWorld();
    if (!GM || !W) return;

    if (!bAuditResApplied)
    {
        bAuditResApplied = true;
        int32 VX = 0, VY = 0;
        GetViewportSize(VX, VY);
        if (VX != 1600 || VY != 900)
        {
            ConsoleCommand(TEXT("r.SetRes 1600x900w"), false);
        }
        ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
    }

    if (GM->FactionOrder.Num() == 0)
    {
        FinalizeAuditAndMaybeExit(true);
        return;
    }

    if (AuditIndex >= GM->FactionOrder.Num())
    {
        // Cycle 2: Dedicated Sky & Ordnance Showcase shot (audit_sky_drones_missiles) right after all 22 factions!
        if (!bAuditSkyShowcaseDone)
        {
            AuditTimer += Dt;
            // Open unobstructed shimmering strait water channel (ZERO buildings, walls, or trees!)
            const FVector SkyOrigin(0.f, 2600.f, 0.f);
            const float GroundZ = 0.f;

            if (AuditSkySubStage == 0)
            {
                GM->RestartMatch(EWW3MatchMode::Battle, TEXT("US"), TEXT("IR"), 0);
                GM->bInMainMenu = false;
                if (Hud)
                {
                    Hud->MenuSubPage = 0;
                    if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
                    {
                        MenuW->SetPauseMenuMode(true);
                        MenuW->ResetToRootScreen();
                    }
                }

                // Resolve drone keys for US (Reaper) & IR (Shahed) and spawn all 3 Cycle-1 Drones in clean clear-sky formation!
                const FWW3FactionDef* UsFac = GM->GetFaction(TEXT("US"));
                const FWW3FactionDef* IrFac = GM->GetFaction(TEXT("IR"));
                auto PickDroneKey = [](const FWW3FactionDef* F) -> FName
                {
                    if (!F) return TEXT("drone");
                    for (const TCHAR* K : { TEXT("drone"), TEXT("tb2"), TEXT("fpvt"), TEXT("uav"), TEXT("shahed") })
                    {
                        if (F->Units.Contains(FName(K))) return FName(K);
                    }
                    for (const auto& KV : F->Units)
                    {
                        if (KV.Value.Cls == TEXT("drone") || KV.Value.Category == EWW3Category::Aircraft) return KV.Key;
                    }
                    return NAME_None;
                };

                const FName UsDroneK = PickDroneKey(UsFac);
                const FName IrDroneK = PickDroneKey(IrFac);
                struct FSkyDroneSpec { int32 TeamId; FName Key; const TCHAR* MeshPath; FVector Offset; float AirZ; float Yaw; };
                const FSkyDroneSpec DroneSpecs[3] = {
                    { 0, UsDroneK, TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Reaper"), FVector(420.f, -460.f, 0.f), 430.f, 55.f },
                    { 1, IrDroneK, TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_Shahed"), FVector(620.f,    0.f, 0.f), 510.f, 68.f },
                    { 0, UsDroneK, TEXT("/Game/Assets/Cycle1/SM_WW3_Drone_FPV"),    FVector(360.f,  440.f, 0.f), 375.f, 76.f }
                };

                AWW3Entity* SpawnedDrones[3] = { nullptr, nullptr, nullptr };
                for (int32 di = 0; di < 3; ++di)
                {
                    const FSkyDroneSpec& Sp = DroneSpecs[di];
                    if (Sp.Key.IsNone()) continue;
                    const FVector Pos = SkyOrigin + Sp.Offset;
                    if (AWW3Entity* D = GM->SpawnEntity(Sp.TeamId, Sp.Key, false, Pos, true, Sp.Yaw))
                    {
                        if (UStaticMesh* ExactMesh = GM->ResolveMesh(Sp.MeshPath, NAME_None); ExactMesh && D->Body)
                        {
                            D->Body->SetStaticMesh(ExactMesh);
                        }
                        const float TargetZ = GroundZ + Sp.AirZ;
                        D->SetBaseZ(TargetZ);
                        D->SetActorLocation(FVector(Pos.X, Pos.Y, TargetZ));
                        SpawnedDrones[di] = D;
                    }
                }
                // Let Reaper & FPV lock onto the hostile Shahed so EO/IR red/amber targeting pod glint glows crisply!
                if (SpawnedDrones[0] && SpawnedDrones[1]) SpawnedDrones[0]->OrderAttack(SpawnedDrones[1]);
                if (SpawnedDrones[2] && SpawnedDrones[1]) SpawnedDrones[2]->OrderAttack(SpawnedDrones[1]);

                // Cycle 5 HD Air & Naval Combined-Arms Showcase directly in the open strait frame:
                // StealthJet_HD (twin afterburners), Gunship_HD (spinning rotors), Destroyer_HD (seafoam wakes)!
                auto PickByKeys = [](const FWW3FactionDef* F, const TArray<const TCHAR*>& Cands, EWW3Category Cat) -> FName
                {
                    if (!F) return NAME_None;
                    for (const TCHAR* C : Cands) { if (F->Units.Contains(FName(C))) return FName(C); }
                    for (const auto& KV : F->Units) { if (KV.Value.Category == Cat) return KV.Key; }
                    return NAME_None;
                };
                const FName UsJetK  = PickByKeys(UsFac, { TEXT("jet"), TEXT("fighter"), TEXT("f35") }, EWW3Category::Aircraft);
                const FName UsHeliK = PickByKeys(UsFac, { TEXT("heli"), TEXT("gunship"), TEXT("apache") }, EWW3Category::Aircraft);
                const FName UsShipK = PickByKeys(UsFac, { TEXT("ship"), TEXT("destroyer"), TEXT("frigate") }, EWW3Category::Naval);
                if (!UsJetK.IsNone())
                {
                    if (AWW3Entity* Jet = GM->SpawnEntity(0, UsJetK, false, SkyOrigin + FVector(20.f, -540.f, 0.f), true, 48.f))
                    {
                        Jet->SetBaseZ(GroundZ + 560.f);
                        Jet->SetActorLocation(SkyOrigin + FVector(20.f, -540.f, GroundZ + 560.f));
                        Jet->OrderMove(SkyOrigin + FVector(1200.f, 540.f, GroundZ + 560.f), false);
                    }
                }
                if (!UsHeliK.IsNone())
                {
                    if (AWW3Entity* Heli = GM->SpawnEntity(0, UsHeliK, false, SkyOrigin + FVector(60.f, 520.f, 0.f), true, 122.f))
                    {
                        Heli->SetBaseZ(GroundZ + 430.f);
                        Heli->SetActorLocation(SkyOrigin + FVector(60.f, 520.f, GroundZ + 430.f));
                    }
                }
                if (!UsShipK.IsNone())
                {
                    if (AWW3Entity* Ship = GM->SpawnEntity(0, UsShipK, false, SkyOrigin + FVector(520.f, -120.f, 0.f), true, 78.f))
                    {
                        Ship->OrderMove(SkyOrigin + FVector(620.f, 1400.f, 0.f), false);
                    }
                }

                // Cycle 7 Strategic Combined-Arms Showcase: Nuclear Supercarrier, Attack Submarine & Heavy Flying-Wing Bomber!
                const FName UsCarrierK = PickByKeys(UsFac, { TEXT("carrier"), TEXT("cvn"), TEXT("supercarrier") }, EWW3Category::Naval);
                const FName UsSubK     = PickByKeys(UsFac, { TEXT("sub"), TEXT("ssn"), TEXT("ssbn"), TEXT("submarine") }, EWW3Category::Naval);
                FName UsBomberK = NAME_None;
                bool bBomberUsedJetFallback = false;
                if (UsFac)
                {
                    for (const TCHAR* C : { TEXT("bomber"), TEXT("b2"), TEXT("b21"), TEXT("spirit"), TEXT("raider") })
                    {
                        if (UsFac->Units.Contains(FName(C))) { UsBomberK = FName(C); break; }
                    }
                    if (UsBomberK.IsNone())
                    {
                        for (const auto& KV : UsFac->Units)
                        {
                            const FString KL = KV.Key.ToString().ToLower();
                            const FString NL = KV.Value.Name.ToLower();
                            if (KV.Value.Category == EWW3Category::Aircraft
                                && (KL.Contains(TEXT("bomber")) || KL == TEXT("b2") || KL == TEXT("b21") || NL.Contains(TEXT("bomber")) || NL.Contains(TEXT("b-2"))))
                            {
                                UsBomberK = KV.Key;
                                break;
                            }
                        }
                    }
                }
                if (UsBomberK.IsNone() && !UsJetK.IsNone())
                {
                    UsBomberK = UsJetK;
                    bBomberUsedJetFallback = true;
                }

                auto ApplyCycle7OverrideMesh = [&](AWW3Entity* Ent, const TCHAR* MeshPath, float TargetDimCm, float ExtraBiasZ, bool bKeepZeroYaw)
                {
                    if (!Ent || !Ent->Body) return;
                    if (UStaticMesh* ExactMesh = GM->ResolveMesh(MeshPath, NAME_None))
                    {
                        if (Ent->Body->GetStaticMesh() != ExactMesh)
                        {
                            Ent->Body->SetStaticMesh(ExactMesh);
                            const FBoxSphereBounds B = ExactMesh->GetBounds();
                            const FBox Box = B.GetBox();
                            const FVector Sz = Box.GetSize();
                            const FVector Ctr = Box.GetCenter();
                            const float MaxXY = FMath::Max3<float>(static_cast<float>(Sz.X), static_cast<float>(Sz.Y), 1.f);
                            const float Scale = FMath::Clamp(TargetDimCm / MaxXY, 0.0001f, 250.f);
                            const bool bRot90 = !bKeepZeroYaw && (Sz.Y > Sz.X * 1.18f);
                            const FRotator Rot = bRot90 ? FRotator(0.f, -90.f, 0.f) : FRotator::ZeroRotator;
                            const FVector Off = Rot.RotateVector(FVector(-static_cast<float>(Ctr.X) * Scale, -static_cast<float>(Ctr.Y) * Scale, 0.f));
                            const float MinZ = static_cast<float>(B.Origin.Z - B.BoxExtent.Z) * Scale;
                            Ent->Body->SetRelativeLocation(FVector(Off.X, Off.Y, -MinZ + ExtraBiasZ));
                            Ent->Body->SetRelativeRotation(Rot);
                            Ent->Body->SetRelativeScale3D(FVector(Scale));
                        }
                    }
                };

                if (!UsCarrierK.IsNone())
                {
                    if (AWW3Entity* Carrier = GM->SpawnEntity(0, UsCarrierK, false, SkyOrigin + FVector(780.f, -880.f, 0.f), true, 82.f))
                    {
                        ApplyCycle7OverrideMesh(Carrier, TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_Carrier_HD"), 2450.f, -18.f, false);
                        Carrier->OrderMove(SkyOrigin + FVector(940.f, 920.f, 0.f), false);
                    }
                }
                if (!UsSubK.IsNone())
                {
                    if (AWW3Entity* Sub = GM->SpawnEntity(0, UsSubK, false, SkyOrigin + FVector(340.f, 760.f, 0.f), true, 65.f))
                    {
                        ApplyCycle7OverrideMesh(Sub, TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_Submarine_HD"), 1550.f, -72.f, false);
                        Sub->OrderMove(SkyOrigin + FVector(860.f, 1680.f, 0.f), false);
                    }
                }
                if (!UsBomberK.IsNone())
                {
                    if (AWW3Entity* Bomber = GM->SpawnEntity(0, UsBomberK, false, SkyOrigin + FVector(-140.f, -680.f, 0.f), true, 42.f))
                    {
                        if (bBomberUsedJetFallback)
                        {
                            ApplyCycle7OverrideMesh(Bomber, TEXT("/Game/Assets/Cycle7/SM_WW3_Unit_HeavyBomber_HD"), 1480.f, 0.f, true);
                            if (Bomber->JetAfterburnerComp)  Bomber->JetAfterburnerComp->SetVisibility(false);
                            if (Bomber->JetAfterburnerCompR) Bomber->JetAfterburnerCompR->SetVisibility(false);
                        }
                        Bomber->SetBaseZ(GroundZ + 640.f);
                        Bomber->SetActorLocation(SkyOrigin + FVector(-140.f, -680.f, GroundZ + 640.f));
                        Bomber->OrderMove(SkyOrigin + FVector(1280.f, 820.f, GroundZ + 640.f), false);
                    }
                }

                // Cycle 8 Support Craft Showcase: Heavy Military Airlift Transport in upper-right sky & Amphibious Landing Craft skimming open strait water!
                const FName UsAirliftK = PickByKeys(UsFac, { TEXT("airlift"), TEXT("transport"), TEXT("c130"), TEXT("hercules") }, EWW3Category::Aircraft);
                if (!UsAirliftK.IsNone())
                {
                    if (AWW3Entity* Airlift = GM->SpawnEntity(0, UsAirliftK, false, SkyOrigin + FVector(-220.f, 760.f, 0.f), true, 128.f))
                    {
                        ApplyCycle7OverrideMesh(Airlift, TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_Airlift_HD"), 1460.f, 0.f, true);
                        if (Airlift->JetAfterburnerComp)  Airlift->JetAfterburnerComp->SetVisibility(false);
                        if (Airlift->JetAfterburnerCompR) Airlift->JetAfterburnerCompR->SetVisibility(false);
                        if (Airlift->RotorPivot)          Airlift->RotorPivot->SetVisibility(false, true);
                        if (Airlift->DroneSensorComp)     Airlift->DroneSensorComp->SetVisibility(false);
                        Airlift->SetBaseZ(GroundZ + 700.f);
                        Airlift->SetActorLocation(SkyOrigin + FVector(-220.f, 760.f, GroundZ + 700.f));
                        Airlift->OrderMove(SkyOrigin + FVector(-1080.f, 1860.f, GroundZ + 700.f), false);
                    }
                }
                const FName UsLanderK = PickByKeys(UsFac, { TEXT("lander"), TEXT("lcac"), TEXT("hovercraft"), TEXT("landing") }, EWW3Category::Naval);
                if (!UsLanderK.IsNone())
                {
                    if (AWW3Entity* Lander = GM->SpawnEntity(0, UsLanderK, false, SkyOrigin + FVector(200.f, 620.f, 0.f), true, 58.f))
                    {
                        ApplyCycle7OverrideMesh(Lander, TEXT("/Game/Assets/Cycle8/SM_WW3_Unit_LandingCraft_HD"), 1380.f, 0.f, false);
                        Lander->OrderMove(SkyOrigin + FVector(840.f, 1640.f, 0.f), false);
                    }
                }

                // Frame unobstructed clear-sky & strait formation view overlooking all Cycle 5 & 7 Air/Naval + 3 drones + missile lanes!
                CameraYaw = 0.f;
                DesiredArmLength = 3850.f;
                const float ZoomAlpha = FMath::Clamp((DesiredArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
                const float BasePitch = FMath::Lerp(-35.f, -54.f, ZoomAlpha);
                ManualPitchOffset = -28.f - BasePitch;
                if (AWW3CameraPawn* Cam = GetCamPawn(); Cam && Cam->Arm)
                {
                    Cam->Arm->TargetArmLength = DesiredArmLength;
                    Cam->SetActorLocation(SkyOrigin + FVector(480.f, 0.f, 360.f));
                }
                else
                {
                    JumpCameraToWorld(SkyOrigin + FVector(480.f, 0.f, 360.f));
                }

                AuditTimer = 0.f;
                AuditSkySubStage = 1;
                return;
            }

            if (AuditSkySubStage == 1)
            {
                if (AuditTimer < 0.70f) return;

                // Launch 5 visible missiles (3 wide arcs + 2 close-up Cruise & ATGM streaking right between the 3 Drones over the strait!)
                GM->SpawnBallisticProjectile(
                    SkyOrigin + FVector(-260.f, -1120.f, GroundZ + 260.f),
                    SkyOrigin + FVector(1220.f,  1120.f, GroundZ + 440.f),
                    TEXT("atgm"), true, nullptr, nullptr, false);
                GM->SpawnOffMapBallisticStrike(
                    SkyOrigin + FVector(-980.f, -1320.f, GroundZ + 620.f),
                    SkyOrigin + FVector(1680.f,  1320.f, GroundZ + 220.f),
                    TEXT("cruise"), 1.75f, 760.f, true, false, nullptr, nullptr);
                GM->SpawnOffMapBallisticStrike(
                    SkyOrigin + FVector(-1220.f,  1220.f, GroundZ + 1080.f),
                    SkyOrigin + FVector( 1560.f, -1220.f, GroundZ + 160.f),
                    TEXT("ballistic"), 1.85f, 1240.f, true, false, nullptr, nullptr);

                // Cycle 3 close-up streaking Cruise Missile + ATGM right between Reaper, Shahed & FPV over shimmering strait water!
                GM->SpawnOffMapBallisticStrike(
                    SkyOrigin + FVector(210.f, -1040.f, GroundZ + 240.f),
                    SkyOrigin + FVector(780.f,  1360.f, GroundZ + 380.f),
                    TEXT("cruise"), 1.55f, 640.f, true, false, nullptr, nullptr);
                GM->SpawnBallisticProjectile(
                    SkyOrigin + FVector(160.f,  980.f, GroundZ + 185.f),
                    SkyOrigin + FVector(920.f, -980.f, GroundZ + 220.f),
                    TEXT("atgm"), true, nullptr, nullptr, false);

                AuditTimer = 0.f;
                AuditSkySubStage = 2;
                return;
            }

            if (AuditSkySubStage == 2)
            {
                if (AuditTimer < 0.45f) return;
                ConsoleCommand(TEXT("Shot ShowUI filename=audit_sky_drones_missiles"), false);
                UE_LOG(LogTemp, Display, TEXT("[WW3AuditAllFactions] Captured Sky & Ordnance Showcase: audit_sky_drones_missiles.png"));
                AuditTimer = 0.f;
                AuditSkySubStage = 3;
                return;
            }

            if (AuditSkySubStage == 3 && AuditTimer >= 0.55f)
            {
                bAuditSkyShowcaseDone = true;
                AuditSkySubStage = 0;
                AuditTimer = 0.f;
                FinalizeAuditAndMaybeExit(true);
            }
            return;
        }

        FinalizeAuditAndMaybeExit(true);
        return;
    }

    const FName FacKey = GM->FactionOrder[AuditIndex];
    const FName EnemyKey = GM->FactionOrder[(AuditIndex + 1) % GM->FactionOrder.Num()];
    const FWW3FactionDef* FacDef = GM->GetFaction(FacKey);

    AuditTimer += Dt;

    // SubStage 0: Restart match as FacKey, dismiss menu, spawn full inspection parade + live skirmish & missiles!
    if (AuditSubStage == 0)
    {
        // Wait 0.4s on very first entry so BeginPlay finishes initializing
        if (AuditIndex == 0 && AuditTimer < 0.4f) return;

        GM->RestartMatch(EWW3MatchMode::Battle, FacKey, EnemyKey, 0);
        GM->bInMainMenu = false;
        if (Hud)
        {
            Hud->MenuSubPage = 0;
            if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
            {
                MenuW->SetPauseMenuMode(true);
                MenuW->ResetToRootScreen();
            }
        }

        // Open, unobstructed sunlit parade apron away from starting bases
        const FVector ParadeOrigin(-5600.f, -2600.f, 0.f);

        // Temporarily clear foliage/prop HISM instances within 2200 cm of the parade grid so NO tree/bush occludes units!
        if (AActor* DressHost = GM->GetCoH3DressingHost())
        {
            TArray<UHierarchicalInstancedStaticMeshComponent*> HISMs;
            DressHost->GetComponents<UHierarchicalInstancedStaticMeshComponent>(HISMs);
            for (UHierarchicalInstancedStaticMeshComponent* HISM : HISMs)
            {
                if (!HISM) continue;
                bool bTouched = false;
                const int32 NumInst = HISM->GetInstanceCount();
                for (int32 ii = 0; ii < NumInst; ++ii)
                {
                    FTransform InstXf;
                    if (HISM->GetInstanceTransform(ii, InstXf, true)
                        && FVector::Dist2D(InstXf.GetLocation(), ParadeOrigin) < 2200.f)
                    {
                        HISM->UpdateInstanceTransform(ii, FTransform(FQuat::Identity, FVector(0.f, 0.f, -50000.f), FVector::ZeroVector), true, false, true);
                        bTouched = true;
                    }
                }
                if (bTouched)
                {
                    HISM->MarkRenderStateDirty();
                }
            }
        }

        const UWW3PathfindingSubsystem* PathSys = W->GetSubsystem<UWW3PathfindingSubsystem>();
        auto SampleGroundAt = [&](const FVector& Pos) -> float
        {
            return (PathSys && PathSys->IsGridBuilt()) ? PathSys->SampleTerrainHeightZ(Pos, false) : 0.f;
        };

        auto FindUnitKeyByCandidates = [&](const TArray<const TCHAR*>& Keys, FName FallbackCls = NAME_None, EWW3Category FallbackCat = EWW3Category::Infantry, bool bUseCatFallback = false) -> FName
        {
            if (!FacDef) return NAME_None;
            for (const TCHAR* Cand : Keys)
            {
                const FName K(Cand);
                if (FacDef->Units.Contains(K)) return K;
            }
            if (!FallbackCls.IsNone())
            {
                for (const auto& KV : FacDef->Units)
                {
                    if (KV.Value.Cls == FallbackCls) return KV.Key;
                }
            }
            if (bUseCatFallback)
            {
                for (const auto& KV : FacDef->Units)
                {
                    if (KV.Value.Category == FallbackCat) return KV.Key;
                }
            }
            return NAME_None;
        };

        // 3 Neat Non-Overlapping Rows facing the camera (Yaw = 165 deg heroic 3/4 angle):
        // Front row (-X, closest to camera): 3D Bloc Leader, Rifle Squad, ATGM, Sniper, Medic/Eng
        // Mid row (0): Military Dozer, Supply Truck, MBT Tank, Recon/IFV, Artillery, SAM
        // Air/Rear row (+X): Cycle-1 Drone (Z+320), Attack Heli (Z+450), Fighter Jet (Z+550), Frigate on rear flank
        struct FParadeSlot { FName Key; FVector Offset; float AirLiftZ; };
        TArray<FParadeSlot> Slots;
        const FName HeroK   = (FacDef && !FacDef->HeroUnitKey.IsNone() && FacDef->Units.Contains(FacDef->HeroUnitKey))
            ? FacDef->HeroUnitKey : FindUnitKeyByCandidates({ TEXT("hero"), TEXT("cleric") }, TEXT("hero"));
        const FName InfK    = FindUnitKeyByCandidates({ TEXT("inf"), TEXT("rifle") }, TEXT("inf"), EWW3Category::Infantry, true);
        const FName AtgmK   = FindUnitKeyByCandidates({ TEXT("at"), TEXT("atgm"), TEXT("rpg"), TEXT("javelin") }, TEXT("at"));
        const FName SniperK = FindUnitKeyByCandidates({ TEXT("sniper"), TEXT("recon"), TEXT("spy"), TEXT("scout") }, TEXT("sniper"));
        const FName MedicK  = FindUnitKeyByCandidates({ TEXT("medic"), TEXT("eng"), TEXT("sapper") }, TEXT("eng"));
        const FName DozerK  = FindUnitKeyByCandidates({ TEXT("dozer") }, TEXT("dozer"));
        const FName TruckK  = FindUnitKeyByCandidates({ TEXT("harv"), TEXT("ammot"), TEXT("supply"), TEXT("truck") }, TEXT("harv"));
        const FName TankK   = FindUnitKeyByCandidates({ TEXT("tank"), TEXT("mbt"), TEXT("super_tank") }, TEXT("tank"), EWW3Category::Vehicle, true);
        const FName ReconK  = FindUnitKeyByCandidates({ TEXT("ifv"), TEXT("apc"), TEXT("jeep"), TEXT("technical") }, TEXT("ifv"));
        const FName ArtyK   = FindUnitKeyByCandidates({ TEXT("arty"), TEXT("mlrs"), TEXT("mortar") }, TEXT("arty"));
        const FName SamK    = FindUnitKeyByCandidates({ TEXT("aa"), TEXT("sam"), TEXT("idome"), TEXT("dsam") }, TEXT("aa"));
        const FName DroneK  = FindUnitKeyByCandidates({ TEXT("drone"), TEXT("tb2"), TEXT("fpvt"), TEXT("uav"), TEXT("shahed") }, TEXT("drone"));
        const FName HeliK   = FindUnitKeyByCandidates({ TEXT("heli"), TEXT("gunship"), TEXT("airlift") }, TEXT("heli"));
        const FName JetK    = FindUnitKeyByCandidates({ TEXT("jet"), TEXT("fighter"), TEXT("bomber") }, TEXT("jet"), EWW3Category::Aircraft, true);
        const FName NavalK  = FindUnitKeyByCandidates({ TEXT("ship"), TEXT("frigate"), TEXT("boat"), TEXT("sub"), TEXT("carrier") }, NAME_None, EWW3Category::Naval, true);

        // Front row (closest to camera)
        Slots.Add({ HeroK,   FVector(-460.f,  -720.f, 0.f), 0.f });
        Slots.Add({ InfK,    FVector(-460.f,  -360.f, 0.f), 0.f });
        Slots.Add({ AtgmK,   FVector(-460.f,     0.f, 0.f), 0.f });
        Slots.Add({ SniperK, FVector(-460.f,   360.f, 0.f), 0.f });
        Slots.Add({ MedicK,  FVector(-460.f,   720.f, 0.f), 0.f });
        // Mid row (armored & logistics)
        Slots.Add({ DozerK,  FVector( 160.f, -1050.f, 0.f), 0.f });
        Slots.Add({ TruckK,  FVector( 160.f,  -630.f, 0.f), 0.f });
        Slots.Add({ TankK,   FVector( 160.f,  -210.f, 0.f), 0.f });
        Slots.Add({ ReconK,  FVector( 160.f,   210.f, 0.f), 0.f });
        Slots.Add({ ArtyK,   FVector( 160.f,   630.f, 0.f), 0.f });
        Slots.Add({ SamK,    FVector( 160.f,  1050.f, 0.f), 0.f });
        // Air / Rear row (Cycle-1 Drone, Attack Heli, Fighter Jet positioned behind ground row flying sideways across upper sky — zero camera lens clipping!)
        Slots.Add({ DroneK,  FVector( 980.f,  -620.f, 0.f), 310.f });
        Slots.Add({ HeliK,   FVector(1080.f,   -40.f, 0.f), 390.f });
        Slots.Add({ JetK,    FVector(1260.f,  -420.f, 0.f), 490.f });

        for (const FParadeSlot& Sl : Slots)
        {
            if (Sl.Key.IsNone()) continue;
            const FVector SpawnPos = ParadeOrigin + Sl.Offset;
            // Air units fly sideways across the background sky (Yaw=78 deg) so jets NEVER fly into the camera lens!
            const float UnitYaw = (Sl.AirLiftZ > 0.f) ? 78.f : 165.f;
            if (AWW3Entity* Spawned = GM->SpawnEntity(0, Sl.Key, false, SpawnPos, true, UnitYaw))
            {
                if (Sl.AirLiftZ > 0.f)
                {
                    const float TargetAirZ = SampleGroundAt(SpawnPos) + Sl.AirLiftZ;
                    Spawned->SetBaseZ(TargetAirZ);
                    Spawned->SetActorLocation(FVector(SpawnPos.X, SpawnPos.Y, TargetAirZ));
                }
            }
        }
        // Frigate / Naval vessel on rear flank
        if (!NavalK.IsNone())
        {
            const FVector NavalPos = ParadeOrigin + FVector(1220.f, 1180.f, 0.f);
            if (AWW3Entity* Ship = GM->SpawnEntity(0, NavalK, false, NavalPos, true, 155.f))
            {
                const float ShipZ = GM->GetActiveTheaterProfile().bHasSeaChannel ? -65.f : SampleGroundAt(NavalPos);
                Ship->SetBaseZ(ShipZ);
                Ship->SetActorLocation(FVector(NavalPos.X, NavalPos.Y, ShipZ));
            }
        }

        // Frame camera cleanly over the 3-row sunlit showcase parade
        CameraYaw = 0.f;
        DesiredArmLength = 2550.f;
        ManualPitchOffset = 8.f;
        if (AWW3CameraPawn* Cam = GetCamPawn(); Cam && Cam->Arm)
        {
            Cam->Arm->TargetArmLength = DesiredArmLength;
        }
        JumpCameraToWorld(ParadeOrigin + FVector(180.f, 0.f, 0.f));

        AuditTimer = 0.f;
        AuditFrameSum = 0.f;
        AuditFrames = 0;
        AuditSubStage = 1;
        return;
    }

    // SubStage 1: Let parade settle for 1.2s, then launch 1 live Cruise Missile + 1 live ATGM across the sky!
    if (AuditSubStage == 1)
    {
        AuditFrameSum += Dt;
        AuditFrames++;
        if (AuditTimer < 1.20f) return;

        const FVector ParadeOrigin(-5600.f, -2600.f, 0.f);
        GM->SpawnBallisticProjectile(
            ParadeOrigin + FVector(-220.f, -920.f, 190.f),
            ParadeOrigin + FVector( 980.f,  980.f, 240.f),
            TEXT("atgm"), true, nullptr, nullptr, false);
        GM->SpawnOffMapBallisticStrike(
            ParadeOrigin + FVector(-1400.f, -1100.f, 820.f),
            ParadeOrigin + FVector( 1650.f,  1100.f, 180.f),
            TEXT("cruise"), 1.65f, 950.f, true, false, nullptr, nullptr);

        AuditTimer = 0.f;
        AuditSubStage = 2;
        return;
    }

    // SubStage 2: Let both missiles streak visibly across frame with exhaust plumes & contrails for 0.65s, then capture!
    if (AuditSubStage == 2)
    {
        AuditFrameSum += Dt;
        AuditFrames++;
        if (AuditTimer < 0.65f) return;

        int32 TotalUnits = 0;
        int32 ValidMeshCount = 0;
        int32 NullMeshCount = 0;
        int32 FallbackMeshCount = 0;

        TArray<TSharedPtr<FJsonValue>> UnitArr;
        for (AWW3Entity* E : GM->Entities)
        {
            if (!IsValid(E) || E->Team != 0) continue;
            ++TotalUnits;
            UStaticMesh* M = E->Body ? E->Body->GetStaticMesh() : nullptr;
            const bool bNull = (M == nullptr);
            const bool bFallback = !bNull && (M == GM->CubeMesh || M == GM->CylinderMesh || M == GM->SphereMesh || M == GM->PlaneMesh);
            if (bNull) ++NullMeshCount;
            else if (bFallback) ++FallbackMeshCount;
            else ++ValidMeshCount;

            TSharedRef<FJsonObject> UO = MakeShared<FJsonObject>();
            UO->SetStringField(TEXT("key"), E->Def.Key.ToString());
            UO->SetStringField(TEXT("name"), E->Def.Name);
            UO->SetBoolField(TEXT("is_building"), E->IsBuilding());
            UO->SetStringField(TEXT("mesh_path"), M ? M->GetPathName() : TEXT("NULL"));
            UO->SetBoolField(TEXT("is_fallback"), bFallback || bNull);
            UnitArr.Add(MakeShared<FJsonValueObject>(UO));
        }

        const float AvgFPS = AuditFrameSum > 0.f ? (static_cast<float>(AuditFrames) / AuditFrameSum) : 0.f;
        TSharedRef<FJsonObject> FacObj = MakeShared<FJsonObject>();
        FacObj->SetStringField(TEXT("faction_key"), FacKey.ToString());
        FacObj->SetStringField(TEXT("faction_name"), FacDef ? FacDef->Name : FacKey.ToString());
        FacObj->SetNumberField(TEXT("total_entities"), TotalUnits);
        FacObj->SetNumberField(TEXT("valid_mesh_count"), ValidMeshCount);
        FacObj->SetNumberField(TEXT("null_mesh_count"), NullMeshCount);
        FacObj->SetNumberField(TEXT("fallback_mesh_count"), FallbackMeshCount);
        FacObj->SetNumberField(TEXT("avg_fps"), AvgFPS);
        FacObj->SetStringField(TEXT("screenshot"), FString::Printf(TEXT("audit_fac_%s.png"), *FacKey.ToString()));
        FacObj->SetArrayField(TEXT("entities"), UnitArr);

        FString EntryJson;
        FJsonSerializer::Serialize(FacObj, TJsonWriterFactory<>::Create(&EntryJson));
        AuditFactionJsonEntries.Add(EntryJson);

        ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=audit_fac_%s"), *FacKey.ToString()), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3AuditAllFactions] [%d/%d] %s: Valid=%d Fallback=%d Null=%d FPS=%.1f"),
            AuditIndex + 1, GM->FactionOrder.Num(), *FacKey.ToString(), ValidMeshCount, FallbackMeshCount, NullMeshCount, AvgFPS);

        AuditTimer = 0.f;
        AuditSubStage = 3;
        return;
    }

    // SubStage 3: Wait 0.55s for async DX12 screenshot flush before moving to next faction
    if (AuditSubStage == 3 && AuditTimer >= 0.55f)
    {
        AuditIndex++;
        AuditSubStage = 0;
        AuditTimer = 0.f;
    }
}

void AWW3PlayerController::TickAuditWorldMaps(float Dt)
{
    AWW3GameMode* GM = GetWW3GM();
    AWW3HUD* Hud = Cast<AWW3HUD>(GetHUD());
    UWorld* W = GetWorld();
    if (!GM || !W) return;

    if (!bAuditResApplied)
    {
        bAuditResApplied = true;
        int32 VX = 0, VY = 0;
        GetViewportSize(VX, VY);
        if (VX != 1600 || VY != 900)
        {
            ConsoleCommand(TEXT("r.SetRes 1600x900w"), false);
        }
        ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
    }

    static const TCHAR* AuditMapIds[10] = {
        TEXT("moscow_river"),
        TEXT("delhi_yamuna"),
        TEXT("kyoto_osaka_bay"),
        TEXT("marseille_med"),
        TEXT("finland_karelia"),
        TEXT("yemen_aden_port"),
        TEXT("beijing_ring"),
        TEXT("kuala_lumpur_twin"),
        TEXT("toronto_lakefront"),
        TEXT("rotterdam_europoort")
    };
    constexpr int32 NumAuditMaps = 10;

    if (AuditIndex >= NumAuditMaps)
    {
        FinalizeAuditAndMaybeExit(false);
        return;
    }

    const FString TargetId(AuditMapIds[AuditIndex]);
    AuditTimer += Dt;

    if (AuditSubStage == 0)
    {
        if (AuditIndex == 0 && AuditTimer < 0.4f) return;

        // Resolve map index cleanly (exact match first, then alias fallback)
        int32 MapIdx = INDEX_NONE;
        const FString TargetL = TargetId.ToLower();
        for (int32 i = 0; i < GM->Maps.Num(); ++i)
        {
            if (GM->Maps[i].Id.ToString().ToLower() == TargetL)
            {
                MapIdx = i;
                break;
            }
        }
        if (MapIdx == INDEX_NONE)
        {
            for (int32 i = 0; i < GM->Maps.Num(); ++i)
            {
                const FString CandL = GM->Maps[i].Id.ToString().ToLower();
                if (CandL.Contains(TargetL) || TargetL.Contains(CandL))
                {
                    MapIdx = i;
                    break;
                }
            }
        }
        if (MapIdx == INDEX_NONE) MapIdx = 0;

        GM->RestartMatch(EWW3MatchMode::Battle, TEXT("US"), TEXT("RU"), MapIdx);
        GM->bInMainMenu = false;
        if (Hud)
        {
            Hud->MenuSubPage = 0;
            if (UWW3CommonMenuWidget* MenuW = Hud->GetCommonMenuWidget())
            {
                MenuW->SetPauseMenuMode(true);
                MenuW->ResetToRootScreen();
            }
        }

        // Cycle 2: If map has a bespoke Hero Landmark, center sweeping elevated panorama (Dist=3200, Pitch=-35 deg, Yaw=-30 deg) directly on it!
        const FWW3TheaterTerrainProfile& Prof = GM->GetActiveTheaterProfile();
        const FWW3OsmMapData& Osm = GM->GetActiveOsmMapData();
        FVector FocusPt = Prof.bHasSeaChannel ? FVector(-1400.f, 1600.f, 0.f) : FVector(-2200.f, 2200.f, 0.f);
        if (Osm.bHasHeroLandmark)
        {
            FocusPt = Osm.HeroLandmarkWorldPos + FVector(0.f, 0.f, 680.f);
            CameraYaw = -32.f;
            // Cycle 8 wider monument panorama (7400 UU, pitch -29 deg) frames full monument silhouette from plaza to spire + surrounding OSM streets!
            DesiredArmLength = 7400.f;
            const float ZoomAlpha = FMath::Clamp((DesiredArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
            const float BasePitch = FMath::Lerp(-35.f, -54.f, ZoomAlpha);
            ManualPitchOffset = -29.f - BasePitch;
        }
        else
        {
            const FWW3OsmDistrict* LandmarkDist = nullptr;
            const FWW3OsmDistrict* ClusterDist  = nullptr;
            for (const FWW3OsmDistrict& D : Osm.Districts)
            {
                if (D.bIsLandmark && !LandmarkDist)
                {
                    LandmarkDist = &D;
                }
                else if (!D.bIsLandmark && !ClusterDist)
                {
                    ClusterDist = &D;
                }
            }
            if (LandmarkDist)
            {
                // Center directly on the iconic OSM landmark + surrounding neighborhood buildings!
                FocusPt = FVector(LandmarkDist->Center.X, LandmarkDist->Center.Y, 0.f);
            }
            else if (ClusterDist)
            {
                FocusPt = FVector(ClusterDist->Center.X, ClusterDist->Center.Y, 0.f);
            }
            CameraYaw = -26.f;
            DesiredArmLength = 3400.f;
            ManualPitchOffset = -1.5f;
        }
        if (AWW3CameraPawn* Cam = GetCamPawn(); Cam && Cam->Arm)
        {
            Cam->Arm->TargetArmLength = DesiredArmLength;
        }
        JumpCameraToWorld(FocusPt);

        AuditTimer = 0.f;
        AuditFrameSum = 0.f;
        AuditFrames = 0;
        AuditSubStage = 1;
        return;
    }

    if (AuditSubStage == 1)
    {
        AuditFrameSum += Dt;
        AuditFrames++;
        if (AuditTimer < 2.0f) return;

        const FWW3MapDef* CurMap = GM->GetCurrentMap();
        const FWW3TheaterTerrainProfile& Prof = GM->GetActiveTheaterProfile();
        const FWW3OsmMapData& Osm = GM->GetActiveOsmMapData();
        const float AvgFPS = AuditFrameSum > 0.f ? (static_cast<float>(AuditFrames) / AuditFrameSum) : 0.f;

        TArray<TSharedPtr<FJsonValue>> TownNameArr;
        for (const FString& TN : Osm.TownNames)
        {
            TownNameArr.Add(MakeShared<FJsonValueString>(TN));
        }

        TSharedRef<FJsonObject> MapObj = MakeShared<FJsonObject>();
        MapObj->SetStringField(TEXT("requested_map_id"), TargetId);
        MapObj->SetStringField(TEXT("resolved_map_id"), CurMap ? CurMap->Id.ToString() : TEXT("NONE"));
        MapObj->SetStringField(TEXT("map_name"), CurMap ? CurMap->Name : TEXT("Unknown"));
        MapObj->SetStringField(TEXT("theme"), CurMap ? CurMap->Theme.ToString() : TEXT("unknown"));
        MapObj->SetStringField(TEXT("dem_archetype"), Prof.DemArchetype.ToString());
        MapObj->SetStringField(TEXT("theater_archetype"), Prof.TheaterArchetype.ToString());
        MapObj->SetStringField(TEXT("biome"), !Osm.Biome.IsEmpty() ? Osm.Biome : Prof.BiomeKey.ToString());
        MapObj->SetBoolField(TEXT("has_water"), Prof.bHasSeaChannel);
        MapObj->SetStringField(TEXT("terrain_mesh"), Prof.TerrainMeshAssetPath);
        MapObj->SetStringField(TEXT("minimap_texture"), Prof.MinimapTexturePath);
        MapObj->SetBoolField(TEXT("osm_json_loaded"), Osm.bLoadedFromJson);
        MapObj->SetArrayField(TEXT("osm_town_names"), TownNameArr);
        MapObj->SetNumberField(TEXT("osm_district_entries"), Osm.Districts.Num());
        MapObj->SetNumberField(TEXT("spawned_district_buildings"), Osm.SpawnedDistrictBuildings);
        MapObj->SetNumberField(TEXT("spawned_landmarks"), Osm.SpawnedLandmarks);
        MapObj->SetBoolField(TEXT("has_hero_landmark"), Osm.bHasHeroLandmark);
        MapObj->SetStringField(TEXT("hero_landmark"), Osm.HeroLandmark);
        MapObj->SetNumberField(TEXT("spawned_road_segments"), Osm.SpawnedRoadSegments);
        MapObj->SetNumberField(TEXT("spawned_street_props"), Osm.SpawnedStreetProps);
        MapObj->SetNumberField(TEXT("avg_fps"), AvgFPS);
        MapObj->SetStringField(TEXT("screenshot"), FString::Printf(TEXT("audit_map_%s.png"), *TargetId));

        FString EntryJson;
        FJsonSerializer::Serialize(MapObj, TJsonWriterFactory<>::Create(&EntryJson));
        AuditMapJsonEntries.Add(EntryJson);

        ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=audit_map_%s"), *TargetId), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3AuditWorldMaps] [%d/%d] %s -> Arch=%s Biome=%s OSM=%d Hero=%s Roads=%d Props=%d Blds=%d Landmarks=%d FPS=%.1f"),
            AuditIndex + 1, NumAuditMaps, *TargetId, *Prof.DemArchetype.ToString(), *Prof.BiomeKey.ToString(),
            Osm.bLoadedFromJson ? 1 : 0, Osm.bHasHeroLandmark ? *Osm.HeroLandmark : TEXT("none"),
            Osm.SpawnedRoadSegments, Osm.SpawnedStreetProps, Osm.SpawnedDistrictBuildings, Osm.SpawnedLandmarks, AvgFPS);

        AuditTimer = 0.f;
        AuditSubStage = 2;
        return;
    }

    if (AuditSubStage == 2 && AuditTimer >= 0.55f)
    {
        AuditIndex++;
        AuditSubStage = 0;
        AuditTimer = 0.f;
    }
}

void AWW3PlayerController::TickShowcaseRealism(float Dt)
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    ShowcaseRealismTimer += Dt;

    const FVector Center(0.f, 0.f, 0.f);
    auto SetCam = [&](const FVector& Focus, float ArmLen, float PitchOff, float YawDeg)
    {
        CameraYaw = YawDeg;
        DesiredArmLength = ArmLen;
        ManualPitchOffset = PitchOff;
        if (AWW3CameraPawn* Cam = GetCamPawn())
        {
            if (Cam->Arm)
            {
                Cam->Arm->bEnableCameraLag = false;
                Cam->Arm->TargetArmLength = ArmLen;
            }
            Cam->SetActorLocation(FVector(Focus.X, Focus.Y, Focus.Z));
        }
        JumpCameraToWorld(Focus);
    };

    if (!ShowcaseMapPrefix.IsEmpty())
    {
        // Real-world theater scenic + tactical 3-shot visual audit (-WW3ShowcaseMap=<prefix>)
        if (ShowcaseRealismStage == 0 && ShowcaseRealismTimer >= 2.2f)
        {
            // Shot 1: Wide panoramic CoH3 overview of Center / Hero Landmark / Road Network / Waterway & Bridges
            SetCam(Center + FVector(0.f, 0.f, 180.f), 5400.f, -6.f, -28.f);
            ShowcaseRealismStage = 1;
            ShowcaseRealismTimer = 0.f;
            return;
        }
        if (ShowcaseRealismStage == 1 && ShowcaseRealismTimer >= 0.9f)
        {
            ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=%s_01_overview"), *ShowcaseMapPrefix), false);
            // Spawn Blue & Red combined arms skirmish in the valley/ridge for Shot 2
            GM->SpawnEntity(0, TEXT("hero"), false, Center + FVector(-1400.f, -150.f, 0.f));
            GM->SpawnEntity(0, TEXT("tank"), false, Center + FVector(-1200.f, 220.f, 0.f));
            GM->SpawnEntity(0, TEXT("arty"), false, Center + FVector(-1800.f, -380.f, 0.f));
            GM->SpawnEntity(0, TEXT("inf"),  false, Center + FVector(-950.f, -60.f, 0.f));
            GM->SpawnEntity(1, TEXT("hero"), false, Center + FVector(1400.f, 120.f, 0.f));
            GM->SpawnEntity(1, TEXT("tank"), false, Center + FVector(1150.f, -180.f, 0.f));
            GM->SpawnEntity(1, TEXT("inf"),  false, Center + FVector(900.f, 90.f, 0.f));
            SetCam(Center + FVector(-650.f, 0.f, 160.f), 3200.f, -4.f, -20.f);
            ShowcaseRealismStage = 2;
            ShowcaseRealismTimer = 0.f;
            return;
        }
        if (ShowcaseRealismStage == 2 && ShowcaseRealismTimer >= 1.2f)
        {
            ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=%s_02_landmarks_combat"), *ShowcaseMapPrefix), false);
            // Shot 3: Western HQ Base, Foothills & Road Network panoramic view
            SetCam(Center + FVector(-9200.f, 300.f, 140.f), 4600.f, -6.f, -35.f);
            ShowcaseRealismStage = 3;
            ShowcaseRealismTimer = 0.f;
            return;
        }
        if (ShowcaseRealismStage == 3 && ShowcaseRealismTimer >= 1.0f)
        {
            ConsoleCommand(FString::Printf(TEXT("Shot ShowUI filename=%s_03_base_and_terrain"), *ShowcaseMapPrefix), false);
            ShowcaseRealismStage = 4;
            ShowcaseRealismTimer = 0.f;
            return;
        }
        if (ShowcaseRealismStage == 4 && ShowcaseRealismTimer >= 0.7f)
        {
            UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseMap] COMPLETE (%s) - exiting cleanly."), *ShowcaseMapPrefix);
            FGenericPlatformMisc::RequestExit(false);
        }
        return;
    }

    if (ShowcaseRealismStage == 0 && ShowcaseRealismTimer >= 1.8f)
    {
        // Stage 0: Capture 1280x720 Test Range layout + Generals Command Card + Guard Zone tether!
        AWW3Entity* PlayerTank = GM->SpawnEntity(0, TEXT("tank"), false, Center + FVector(-1400.f, -200.f, 0.f));
        if (PlayerTank)
        {
            ClearSelection();
            Selected.Add(PlayerTank);
            PlayerTank->SetSelected(true);
            PlayerTank->OrderGuard(Center + FVector(-400.f, -200.f, 0.f));
            SyncSelectionToRouter();
        }
        SetCam(Center + FVector(-900.f, -200.f, 0.f), 3600.f, 0.f, -20.f);
        ShowcaseRealismStage = 1;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 1 && ShowcaseRealismTimer >= 0.8f)
    {
        ConsoleCommand(TEXT("Shot ShowUI filename=wave3_01_testrange_hud_generals"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 1: wave3_01_testrange_hud_generals"));
        ShowcaseRealismStage = 2;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 2 && ShowcaseRealismTimer >= 0.8f)
    {
        // Stage 2: Direct visual inspection of Shahed-136s in flight, FPV quadrotors, and Oil Derrick!
        ClearSelection();
        const FVector ShowcaseSpot = Center + FVector(0.f, -1200.f, 0.f);
        for (int32 i = 0; i < 3; ++i)
        {
            const FVector Pos = ShowcaseSpot + FVector(-140.f + i * 160.f, -160.f + i * 160.f, 0.f);
            if (AWW3Entity* S = GM->SpawnEntity(0, TEXT("drone"), false, Pos))
            {
                S->OrderMove(ShowcaseSpot + FVector(1800.f, -160.f + i * 160.f, 0.f), false);
                ShowcaseDrones.Add(S);
            }
        }
        GM->SpawnEntity(0, TEXT("oil"), true, ShowcaseSpot + FVector(-420.f, 240.f, 0.f), true);
        ShowcaseEnemyTarget = GM->SpawnEntity(1, TEXT("tank"), false, ShowcaseSpot + FVector(1650.f, 0.f, 0.f));
        GM->SpawnEntity(1, TEXT("tank"), false, ShowcaseSpot + FVector(1850.f, 340.f, 0.f));
        const FName SavedFac0 = GM->Teams.IsValidIndex(0) ? GM->Teams[0].Faction : FName(TEXT("IR"));
        if (GM->Teams.IsValidIndex(0) && GM->Factions.Contains(TEXT("UA")))
        {
            GM->Teams[0].Faction = TEXT("UA");
            GM->SpawnEntity(0, TEXT("drone"), false, ShowcaseSpot + FVector(80.f, -320.f, 0.f));
            GM->SpawnEntity(0, TEXT("drone"), false, ShowcaseSpot + FVector(220.f, -200.f, 0.f));
            GM->Teams[0].Faction = SavedFac0;
        }
        ShowcaseRealismStage = 3;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 3)
    {
        // Track the lead Shahed-136's actual world Z height so both the delta-wing drones AND Oil Derrick below are framed cleanly!
        FVector Focus = Center + FVector(0.f, -1200.f, 520.f);
        if (ShowcaseDrones.Num() > 0 && ShowcaseDrones[0].IsValid())
        {
            const FVector LeadPos = ShowcaseDrones[0]->GetActorLocation();
            Focus = FVector(LeadPos.X - 60.f, LeadPos.Y + 40.f, FMath::Max(320.f, static_cast<float>(LeadPos.Z) - 100.f));
        }
        SetCam(Focus, 1650.f, -6.f, -32.f);
        if (ShowcaseRealismTimer >= 0.75f)
        {
            ConsoleCommand(TEXT("Shot ShowUI filename=wave3_02_shahed_fpv_oilderrick_closeup"), false);
            UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 2: wave3_02_shahed_fpv_oilderrick_closeup (FocusZ=%.1f)"), Focus.Z);

            const FVector TargetPos = ShowcaseEnemyTarget.IsValid() ? ShowcaseEnemyTarget->GetActorLocation() : (Center + FVector(1650.f, -1200.f, 0.f));
            for (const TWeakObjectPtr<AWW3Entity>& W : ShowcaseDrones)
            {
                if (AWW3Entity* S = W.Get(); S && S->IsAlive())
                {
                    if (ShowcaseEnemyTarget.IsValid()) S->OrderAttack(ShowcaseEnemyTarget.Get());
                    else S->OrderMove(TargetPos, true);
                }
            }
            SetCam(TargetPos + FVector(-350.f, 0.f, 80.f), 2200.f, 4.f, -25.f);
            ShowcaseRealismStage = 4;
            ShowcaseRealismTimer = 0.f;
        }
        return;
    }

    if (ShowcaseRealismStage == 4 && ShowcaseRealismTimer >= 2.2f)
    {
        int32 AliveShaheds = 0;
        for (const TWeakObjectPtr<AWW3Entity>& W : ShowcaseDrones)
        {
            if (W.IsValid() && W->IsAlive()) ++AliveShaheds;
        }
        ConsoleCommand(TEXT("Shot ShowUI filename=wave3_03_shahed_kamikaze_dive"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 3: wave3_03_shahed_kamikaze_dive (AliveShaheds=%d/3)"), AliveShaheds);
        ShowcaseRealismStage = 5;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 5 && ShowcaseRealismTimer >= 0.9f)
    {
        // Stage 5: Visible Strategic Missile Silo Launch (open blast doors, strobe, steam, vertical cold-launch missile climbing out!)
        const FVector LaunchZone = Center + FVector(-3400.f, 1400.f, 0.f);
        const FVector StrikeZone = Center + FVector(2100.f, 900.f, 0.f);
        for (int32 i = 0; i < 4; ++i)
        {
            GM->SpawnEntity(1, TEXT("tank"), false, StrikeZone + FVector((i % 2) * 320.f - 160.f, (i / 2) * 320.f - 160.f, 0.f));
        }
        AWW3Entity* SiloBlue = GM->SpawnEntity(0, TEXT("uplink"), true, LaunchZone + FVector(0.f, -320.f, 0.f), true);
        if (GM->Teams.IsValidIndex(0))
        {
            GM->Teams[0].GeneralPowerCooldown = 0.f;
            GM->Teams[0].SuperCharge = 999.f; // >= ChargeSec (360s) so CanFireSuperweapon returns true immediately!
            GM->Teams[0].BunkerBusterCooldown = 0.f;
        }
        FString Msg;
        GM->TryUseGeneralPower(0, StrikeZone, &Msg);
        const bool bBlueSWFired = GM->FireSuperweapon(0, StrikeZone + FVector(220.f, -150.f, 0.f));
        if (GM->Teams.IsValidIndex(1))
        {
            GM->SpawnEntity(1, TEXT("uplink"), true, LaunchZone + FVector(0.f, 340.f, 0.f), true);
            GM->Teams[1].SuperCharge = 999.f;
            GM->FireSuperweapon(1, StrikeZone + FVector(-200.f, 200.f, 0.f));
        }
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Stage 5 SiloLaunch: bBlueSWFired=%d LastSilo=(%.0f,%.0f,%.0f)"),
            bBlueSWFired ? 1 : 0, GM->LastLaunchSiloLoc.X, GM->LastLaunchSiloLoc.Y, GM->LastLaunchSiloLoc.Z);
        // Frame DIRECTLY on the launching silo (SiloBlue) to capture open blast doors + steam + vertical missile climb + [VIEW SILO]/[RIDE MISSILE] banner!
        const FVector SiloFocus = SiloBlue ? SiloBlue->GetActorLocation()
            : (!GM->LastLaunchSiloLoc.IsNearlyZero() ? GM->LastLaunchSiloLoc : LaunchZone);
        SetCam(SiloFocus + FVector(0.f, 0.f, 280.f), 2200.f, 18.f, -24.f);
        ShowcaseRealismStage = 6;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 6 && ShowcaseRealismTimer >= 1.65f)
    {
        ConsoleCommand(TEXT("Shot ShowUI filename=wave3_04_vls_cruise_ballistic_barrage"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 4: wave3_04_vls_cruise_ballistic_barrage (Silo Doors Open + Vertical Launch)"));
        SetCam(Center + FVector(1950.f, 900.f, 120.f), 3100.f, 6.f, -18.f);
        ShowcaseRealismStage = 7;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 7 && ShowcaseRealismTimer >= 3.2f)
    {
        ConsoleCommand(TEXT("Shot ShowUI filename=wave3_05_massive_impacts_smoke"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 5: wave3_05_massive_impacts_smoke"));

        // Stage 8: Real-Figure Faction Leaders (6 nations side-by-side) + Faction Armor/Turret/DroneCarrier/RadarSite Lineup!
        const FVector ParadePos = Center + FVector(0.f, -2800.f, 0.f);
        const FName SavedFac = GM->Teams.IsValidIndex(0) ? GM->Teams[0].Faction : FName(TEXT("IR"));
        const TCHAR* LeaderNats[6] = { TEXT("IR"), TEXT("RS"), TEXT("US"), TEXT("KP"), TEXT("SA"), TEXT("UA") };
        for (int32 li = 0; li < 6; ++li)
        {
            if (GM->Teams.IsValidIndex(0) && GM->Factions.Contains(FName(LeaderNats[li])))
            {
                GM->Teams[0].Faction = FName(LeaderNats[li]);
                GM->SpawnEntity(0, TEXT("hero"), false, ParadePos + FVector(-220.f, -500.f + li * 200.f, 0.f), true, -90.f);
            }
        }
        // Distinct faction split-turret armor & Drone Carrier lineup behind leaders
        const TCHAR* ArmorNats[4] = { TEXT("US"), TEXT("DE"), TEXT("RU"), TEXT("IR") };
        for (int32 ai = 0; ai < 4; ++ai)
        {
            if (GM->Teams.IsValidIndex(0) && GM->Factions.Contains(FName(ArmorNats[ai])))
            {
                GM->Teams[0].Faction = FName(ArmorNats[ai]);
                const FName VehKey = (ai == 3) ? FName(TEXT("dcarrier")) : FName(TEXT("tank"));
                if (!GM->SpawnEntity(0, VehKey, false, ParadePos + FVector(420.f, -720.f + ai * 480.f, 0.f), true, -110.f) && ai == 3)
                {
                    GM->SpawnEntity(0, TEXT("tank"), false, ParadePos + FVector(420.f, -720.f + ai * 480.f, 0.f), true, -110.f);
                }
            }
        }
        if (GM->Teams.IsValidIndex(0))
        {
            GM->Teams[0].Faction = SavedFac;
        }
        // Frame head-to-toe across all 6 real-figure leaders (IR, RS, US, KP, SA, UA) facing camera cleanly!
        SetCam(ParadePos + FVector(-220.f, 0.f, 105.f), 1420.f, 8.f, 0.f);
        ShowcaseRealismStage = 8;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 8 && ShowcaseRealismTimer >= 1.2f)
    {
        ConsoleCommand(TEXT("Shot ShowUI filename=wave5_06_leaders_closeup"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 6: wave5_06_leaders_closeup"));
        // Pull back to frame BOTH all 6 leaders AND all 4 distinct faction armor silhouettes (US Abrams, DE Leopard, RU East MBT, IR 8x8 Shahed Drone Carrier)
        SetCam(Center + FVector(220.f, -2800.f, 140.f), 2550.f, 2.f, -14.f);
        ShowcaseRealismStage = 9;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 9 && ShowcaseRealismTimer >= 0.9f)
    {
        ConsoleCommand(TEXT("Shot ShowUI filename=wave5_07_factions_armor_dcarrier"), false);
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] Shot 7: wave5_07_factions_armor_dcarrier"));
        ShowcaseRealismStage = 10;
        ShowcaseRealismTimer = 0.f;
        return;
    }

    if (ShowcaseRealismStage == 10 && ShowcaseRealismTimer >= 0.7f)
    {
        UE_LOG(LogTemp, Display, TEXT("[WW3ShowcaseRealism] COMPLETE - exiting cleanly."));
        FGenericPlatformMisc::RequestExit(false);
    }
}
