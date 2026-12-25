#include "WW3PlayerController.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3HUD.h"
#include "WW3CommonMenuWidget.h"
#include "WW3AISubsystem.h"
#include "WW3AudioSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "InputCoreTypes.h"
#include "CollisionQueryParams.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Kismet/KismetSystemLibrary.h"
#include "WW3TerritorySubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"

AWW3PlayerController::AWW3PlayerController()
{
    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Crosshairs;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;
    PrimaryActorTick.bCanEverTick = true;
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
    FInputModeGameAndUI Mode;
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    Mode.SetHideCursorDuringCapture(false);
    SetInputMode(Mode);

    if (AWW3CameraPawn* Cam = GetCamPawn())
    {
        DesiredArmLength = 5200.f;
        if (Cam->Arm) Cam->Arm->TargetArmLength = DesiredArmLength;
        SetViewTarget(Cam);
    }
    JumpCameraToHQ();
    ConsoleCommand(TEXT("DisableAllScreenMessages"), false);
    bAutoPlaytest = FParse::Param(FCommandLine::Get(), TEXT("WW3Playtest"));
    if (bAutoPlaytest)
    {
        PlaytestStage = 0;
        PlaytestTimer = 0.f;
        PlaytestLog = TEXT("=== WW3 LIVE PLAYTEST DIAGNOSTIC LOG ===\n");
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
        MakeKeyAction(IA_GeneralPower,  TEXT("IA_WW3_GeneralPower"),  EKeys::G);
        MakeKeyAction(IA_SupplyOverlay, TEXT("IA_WW3_SupplyOverlay"), EKeys::L);
        MakeKeyAction(IA_Superweapon,   TEXT("IA_WW3_Superweapon"),   EKeys::U);
        MakeKeyAction(IA_PauseMenu,     TEXT("IA_WW3_PauseMenu"),     EKeys::Escape);
    }

    InputSys->AddMappingContext(RTSInputContext, 0);

    if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent))
    {
        if (IA_ZoomIn)        EIC->BindAction(IA_ZoomIn,        ETriggerEvent::Started, this, &AWW3PlayerController::OnZoomIn);
        if (IA_ZoomOut)       EIC->BindAction(IA_ZoomOut,       ETriggerEvent::Started, this, &AWW3PlayerController::OnZoomOut);
        if (IA_ResetNorth)    EIC->BindAction(IA_ResetNorth,    ETriggerEvent::Started, this, &AWW3PlayerController::OnResetCameraYaw);
        if (IA_JumpHQ)        EIC->BindAction(IA_JumpHQ,        ETriggerEvent::Started, this, &AWW3PlayerController::JumpCameraToHQ);
        if (IA_Stop)          EIC->BindAction(IA_Stop,          ETriggerEvent::Started, this, &AWW3PlayerController::StopSelectedUnits);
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

    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWW3PlayerController::OnLeftPressed);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AWW3PlayerController::OnLeftReleased);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AWW3PlayerController::OnRightPressed);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AWW3PlayerController::OnRightReleased);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AWW3PlayerController::OnMiddlePressed);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &AWW3PlayerController::OnMiddleReleased);
    InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &AWW3PlayerController::JumpToLastAlert);
    InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AWW3PlayerController::RetreatSelectedUnits);
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AWW3PlayerController::OnSlot1);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AWW3PlayerController::OnSlot2);
    InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AWW3PlayerController::OnSlot3);
    InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AWW3PlayerController::OnSlot4);
    InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AWW3PlayerController::OnSlot5);
    InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AWW3PlayerController::OnSlot6);
    InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AWW3PlayerController::OnSlot7);
    InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AWW3PlayerController::OnSlot8);

    // Fallback bindings if EnhancedInputComponent is unavailable
    if (!Cast<UEnhancedInputComponent>(InputComponent))
    {
        InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AWW3PlayerController::OnZoomIn);
        InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AWW3PlayerController::OnZoomOut);
        InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AWW3PlayerController::OnResetCameraYaw);
        InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AWW3PlayerController::JumpCameraToHQ);
        InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AWW3PlayerController::StopSelectedUnits);
        InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AWW3PlayerController::OrderSelectedDigIn);
        InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AWW3PlayerController::ActivateLeaderAbility);
        InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AWW3PlayerController::BeginGeneralPowerTargeting);
        InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AWW3PlayerController::ToggleSupplyOverlay);
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWW3PlayerController::ToggleMainMenu);
        InputComponent->BindKey(EKeys::U, IE_Pressed, this, &AWW3PlayerController::BeginSuperweaponTargeting);
    }
}

void AWW3PlayerController::Tick(float Dt)
{
    Super::Tick(Dt);
    PruneSelection();
    UpdateCamera(Dt);

    if (IsInputKeyDown(EKeys::LeftControl) && WasInputKeyJustPressed(EKeys::A))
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

    UpdateGhost();
    if (bAutoPlaytest) TickAutoPlaytest(Dt);
}

void AWW3PlayerController::UpdateCamera(float Dt)
{
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!Cam) return;

    const AWW3GameMode* GM = GetWW3GM();

    // CoH3 Live War Room Cinematic Slow Orbit when Main Menu is open!
    if (GM && GM->bInMainMenu)
    {
        MenuOrbitAngle += Dt * 4.5f;
        const float Rad = FMath::DegreesToRadians(MenuOrbitAngle);
        Cam->SetActorLocation(FVector(FMath::Cos(Rad) * 2600.f, FMath::Sin(Rad) * 1800.f, 0.f));
        Cam->SetActorRotation(FRotator(0.f, MenuOrbitAngle + 35.f, 0.f));
        if (Cam->Arm)
        {
            Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, 3800.f, Dt, 2.5f);
            Cam->Arm->SetRelativeRotation(FRotator(-34.f, 0.f, 0.f));
        }
        return;
    }

    // Q rotates clockwise (Shift+Q counter-clockwise) per WW3 spec, plus MMB drag
    if (IsInputKeyDown(EKeys::Q))
    {
        const float Dir = IsInputKeyDown(EKeys::LeftShift) ? -1.f : 1.f;
        CameraYaw += Dir * YawRotateSpeed * Dt;
    }
    if (bRotatingCamera)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            CameraYaw += (MX - RotateAnchor.X) * MouseYawSensitivity;
            RotateAnchor = FVector2D(MX, MY);
        }
    }
    CameraYaw = FRotator::NormalizeAxis(CameraYaw);

    // Subtle combat explosion camera micro-shake
    ShakeTrauma = FMath::Max(0.f, ShakeTrauma - Dt * 2.4f);
    const float ShakeAmt = ShakeTrauma * ShakeTrauma;
    const float ShakePitch = (ShakeAmt > 0.005f) ? FMath::Sin(GetWorld()->TimeSeconds * 55.f) * ShakeAmt * 1.4f : 0.f;
    const float ShakeRoll  = (ShakeAmt > 0.005f) ? FMath::Cos(GetWorld()->TimeSeconds * 63.f) * ShakeAmt * 1.2f : 0.f;

    Cam->SetActorRotation(FRotator(0.f, CameraYaw, 0.f));

    // CoH3 smooth zoom + dynamic pitch curve (-34 deg heroic tactical -> -60 deg high strategic)
    if (Cam->Arm)
    {
        Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, DesiredArmLength, Dt, 10.f);
        const float ZoomAlpha = FMath::Clamp((Cam->Arm->TargetArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
        const float Pitch = FMath::Lerp(-34.f, -60.f, ZoomAlpha) + ShakePitch;
        Cam->Arm->SetRelativeRotation(FRotator(Pitch, 0.f, ShakeRoll));
    }

    // WASD + Arrow keys + screen-edge pan
    float FwdInput = 0.f, RightInput = 0.f;
    if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up))    FwdInput += 1.f;
    if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down))  FwdInput -= 1.f;
    if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) RightInput += 1.f;
    if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left))  RightInput -= 1.f;

    int32 SX = 0, SY = 0;
    float MX = 0.f, MY = 0.f;
    GetViewportSize(SX, SY);
    if (!bIsBoxSelecting && !bRotatingCamera && SX > 0 && SY > 0 && GetMousePosition(MX, MY))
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
        FVector Loc = Cam->GetActorLocation() + Dir * PanSpeed * ZoomScale * Dt;
        Loc.X = FMath::Clamp(Loc.X, -22000.f, 22000.f);
        Loc.Y = FMath::Clamp(Loc.Y, -16000.f, 16000.f);
        Loc.Z = 0.f;
        Cam->SetActorLocation(Loc);
    }
}

void AWW3PlayerController::UpdateGhost()
{
    if (!GhostActor || !GhostMesh) return;
    AWW3GameMode* GM = GetWW3GM();
    if (CommandMode != EWW3CommandMode::PlaceBuilding || !GM || GM->bInMainMenu)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }
    const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
    const FWW3EntityDef* D = F ? F->Buildings.Find(PendingBuildingKey) : nullptr;
    if (!D) { GhostActor->SetActorHiddenInGame(true); return; }

    // Swap ghost mesh to actual building 3D mesh with translucent CoH3 Fresnel blueprint shader!
    if (LastGhostBuildingKey != PendingBuildingKey)
    {
        LastGhostBuildingKey = PendingBuildingKey;
        UStaticMesh* BldMesh = !D->MeshKey.IsEmpty() ? GM->ResolveMesh(D->MeshKey, NAME_None) : nullptr;
        GhostMesh->SetStaticMesh(BldMesh ? BldMesh : GM->CubeMesh.Get());
        if (GhostMID)
        {
            const int32 N = GhostMesh->GetNumMaterials();
            for (int32 i = 0; i < N; ++i) GhostMesh->SetMaterial(i, GhostMID);
        }
    }

    const float TargetDim = FMath::Clamp(D->Footprint * GM->UUPerSimPx, 640.f, 1520.f);
    bPlacementValid = GM->CanBuild(PlayerTeam, PendingBuildingKey) && GM->IsPlacementClear(CursorWorld, TargetDim * 0.56f);
    GhostActor->SetActorHiddenInGame(false);

    if (UStaticMesh* M = GhostMesh->GetStaticMesh())
    {
        const FBox B = M->GetBounds().GetBox();
        const FVector Sz = B.GetSize();
        const float MaxH = FMath::Max3<float>((float)Sz.X, (float)Sz.Y, 1.f);
        const float Sc = TargetDim / MaxH;
        const float BotZ = (float)B.Min.Z * Sc;
        GhostMesh->SetRelativeScale3D(FVector(Sc));
        GhostActor->SetActorLocation(FVector(CursorWorld.X, CursorWorld.Y, CursorWorld.Z - BotZ + 8.f));
    }
    if (GhostMID)
    {
        GhostMID->SetVectorParameterValue(TEXT("Color"), bPlacementValid ? FLinearColor(0.18f, 0.96f, 0.42f, 0.55f) : FLinearColor(0.98f, 0.20f, 0.16f, 0.55f));
    }
}

bool AWW3PlayerController::TraceCursorGround(FVector& OutPoint, AWW3Entity** OutEntity) const
{
    if (OutEntity) *OutEntity = nullptr;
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
        return true;
    }
    if (!FMath::IsNearlyZero(Dir.Z))
    {
        const float T = -Orig.Z / Dir.Z;
        if (T > 0.f && T < 150000.f) { OutPoint = Orig + Dir * T; return true; }
    }
    return false;
}

void AWW3PlayerController::OnZoomIn()  { DesiredArmLength = FMath::Clamp(DesiredArmLength - ZoomStep, MinArmLength, MaxArmLength); }
void AWW3PlayerController::OnZoomOut() { DesiredArmLength = FMath::Clamp(DesiredArmLength + ZoomStep, MinArmLength, MaxArmLength); }
void AWW3PlayerController::OnMiddlePressed() { float MX=0.f, MY=0.f; if (GetMousePosition(MX, MY)) { RotateAnchor = FVector2D(MX, MY); bRotatingCamera = true; } }
void AWW3PlayerController::OnMiddleReleased() { bRotatingCamera = false; }
void AWW3PlayerController::OnResetCameraYaw() { CameraYaw = 0.f; ShowNotice(TEXT("Camera reset north-up"), 1.5f); }

void AWW3PlayerController::OnLeftPressed()
{
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        // Let HUD buttons / Minimap / Main Menu consume click first
        if (AWW3HUD* H = Cast<AWW3HUD>(GetHUD()))
        {
            if (H->HandleLeftClick(FVector2D(MX, MY))) return;
        }
    }

    AWW3GameMode* GM = GetWW3GM();
    if (GM && GM->bInMainMenu) return;

    if (CommandMode == EWW3CommandMode::PlaceBuilding && GM)
    {
        FVector Pt;
        if (TraceCursorGround(Pt))
        {
            if (AWW3Entity* B = GM->TryPlaceBuilding(PlayerTeam, PendingBuildingKey, Pt, FindBestDozer()))
            {
                ShowNotice(FString::Printf(TEXT("Constructing %s"), *B->Def.Name));
                if (!IsInputKeyDown(EKeys::LeftShift)) CancelCommandMode();
            }
            else
            {
                FString Why;
                GM->CanBuild(PlayerTeam, PendingBuildingKey, &Why);
                ShowNotice(Why.IsEmpty() ? TEXT("Invalid placement site") : FString::Printf(TEXT("Cannot build: %s"), *Why));
            }
        }
        return;
    }

    // Per WW3 spec: left-click cancels Superweapon/General Power targeting (right-click launches!)
    if (CommandMode == EWW3CommandMode::TargetSuperweapon || CommandMode == EWW3CommandMode::TargetGeneralPower)
    {
        CancelCommandMode();
        ShowNotice(TEXT("Strike cancelled"), 1.5f);
        return;
    }

    BoxStart = FVector2D(MX, MY);
    BoxCurrent = BoxStart;
    bIsBoxSelecting = true;
}

void AWW3PlayerController::OnLeftReleased()
{
    if (!bIsBoxSelecting) return;
    bIsBoxSelecting = false;
    ApplySelection();
}

void AWW3PlayerController::OnRightPressed()
{
    AWW3GameMode* GM = GetWW3GM();
    if (GM && GM->bInMainMenu) return;

    // Check minimap right-click order
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        if (AWW3HUD* H = Cast<AWW3HUD>(GetHUD()))
        {
            FVector MiniWorld;
            if (H->HandleMinimapRightClick(FVector2D(MX, MY), MiniWorld))
            {
                IssueMoveOrAttackAt(MiniWorld, nullptr, false, MiniWorld, MiniWorld);
                return;
            }
        }
    }

    if (CommandMode == EWW3CommandMode::PlaceBuilding)
    {
        CancelCommandMode();
        return;
    }
    if (CommandMode == EWW3CommandMode::TargetSuperweapon && GM)
    {
        FVector Pt;
        if (TraceCursorGround(Pt) && GM->FireSuperweapon(PlayerTeam, Pt))
        {
            ShowNotice(TEXT("SUPERWEAPON LAUNCHED!"), 4.f);
        }
        CancelCommandMode();
        return;
    }
    if (CommandMode == EWW3CommandMode::TargetGeneralPower && GM)
    {
        FVector Pt;
        FString Msg;
        if (TraceCursorGround(Pt) && GM->TryUseGeneralPower(PlayerTeam, Pt, &Msg))
        {
            ShowNotice(Msg, 3.5f);
        }
        CancelCommandMode();
        return;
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
    if (!bRightDraggingLine) return;
    bRightDraggingLine = false;

    FVector Pt;
    AWW3Entity* HitEnt = nullptr;
    if (!TraceCursorGround(Pt, &HitEnt)) Pt = RightDragEndWorld;

    const float DragDistUU = FVector::Dist2D(RightDragStartWorld, Pt);
    const bool bLineDrag = (DragDistUU >= 320.f);
    IssueMoveOrAttackAt(bLineDrag ? (RightDragStartWorld + Pt) * 0.5f : Pt, bLineDrag ? nullptr : HitEnt, bLineDrag, RightDragStartWorld, Pt);
}

void AWW3PlayerController::IssueMoveOrAttackAt(const FVector& Pt, AWW3Entity* HitEnt, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd)
{
    PruneSelection();
    UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr;
    const bool bHasMassSelection = MassSys && MassSys->GetSelectedCount() > 0;
    if (Selected.Num() == 0 && !bHasMassSelection) return;

    AWW3GameMode* GM = GetWW3GM();
    UWorld* W = GetWorld();
    const bool bAttackTarget = HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team);
    const bool bAttackMove = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::F);

    if (bHasMassSelection)
    {
        const EWW3MassOrderType MassOrd = bAttackMove ? EWW3MassOrderType::AttackMove : EWW3MassOrderType::Move;
        MassSys->IssueOrderToSelected(MassOrd, Pt, 0, bLineFormation, LineStart, LineEnd);
    }

    LastOrderWorld = bAttackTarget ? HitEnt->GetActorLocation() : Pt;
    bLastOrderAttack = bAttackTarget || bAttackMove;
    OrderMarkerTimer = 1.25f;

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

    if (MobileUnits.Num() == 0) return;

    // Play native faction VO confirmation + tactile UI confirm audio
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        const FName VKind = MobileUnits[0]->Def.bLeader
            ? (bAttackTarget ? FName(TEXT("hatk")) : FName(TEXT("hmove")))
            : (bAttackTarget ? FName(TEXT("attack")) : FName(TEXT("move")));
        Aud->PlayFactionVO(MobileUnits[0]->FactionKey, VKind, 0.84f);
        Aud->PlayUISFX(TEXT("confirm"), 0.45f);
    }

    if (bAttackTarget)
    {
        for (AWW3Entity* E : MobileUnits) E->OrderAttack(HitEnt);
        return;
    }

    // Compute Tactix formation slots (or right-drag CoH3 infantry line!)
    TArray<FVector> Positions;
    if (bLineFormation && MobileUnits.Num() > 1)
    {
        for (int32 i = 0; i < MobileUnits.Num(); ++i)
        {
            const float Alpha = static_cast<float>(i) / static_cast<float>(MobileUnits.Num() - 1);
            Positions.Add(FMath::Lerp(LineStart, LineEnd, Alpha));
        }
    }
    else if (UWW3AISubsystem* AI = W ? W->GetSubsystem<UWW3AISubsystem>() : nullptr)
    {
        FVector Centroid = FVector::ZeroVector;
        for (AWW3Entity* E : MobileUnits) Centroid += E->GetActorLocation();
        Centroid /= MobileUnits.Num();
        const FVector Facing = (Pt - Centroid).GetSafeNormal2D();
        AI->ComputeFormationPositions(Pt, Facing, MobileUnits.Num(), 260.f, false, Positions);
    }

    for (int32 i = 0; i < MobileUnits.Num(); ++i)
    {
        const FVector Dest = Positions.IsValidIndex(i) ? Positions[i] : Pt;
        MobileUnits[i]->OrderMove(Dest, bAttackMove);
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
}

void AWW3PlayerController::PruneSelection()
{
    Selected.RemoveAll([](const TWeakObjectPtr<AWW3Entity>& W)
    {
        AWW3Entity* E = W.Get();
        return !IsValid(E) || !E->IsAlive();
    });
}

void AWW3PlayerController::ApplySelection()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;

    const bool bAdditive = IsInputKeyDown(EKeys::LeftShift);
    const float Drag = FVector2D::Distance(BoxStart, BoxCurrent);
    const bool bSingleClick = Drag < MinDragDist;

    if (bSingleClick)
    {
        FVector Pt;
        AWW3Entity* Direct = nullptr;
        TraceCursorGround(Pt, &Direct);

        // If a production building is selected and user left-clicks open ground, set its rally point per WW3 spec
        if (!Direct && !bAdditive)
        {
            if (AWW3Entity* Bld = GetPrimarySelectedBuilding(); Bld && Selected.Num() == 1 && Bld->Def.Produces.Num() > 0)
            {
                Bld->OrderMove(Pt);
                ShowNotice(FString::Printf(TEXT("%s rally point set"), *Bld->Def.Name), 1.8f);
                return;
            }
        }

        if (!bAdditive) ClearSelection();

        if (!Direct || !Direct->IsAlive() || Direct->Team != PlayerTeam)
        {
            float BestDistSq = FMath::Square(48.f);
            for (AWW3Entity* E : GM->Entities)
            {
                if (!E || !E->IsAlive() || E->Team != PlayerTeam) continue;
                FVector2D SP;
                if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true))
                {
                    const float D2 = FVector2D::DistSquared(BoxCurrent, SP);
                    if (D2 < BestDistSq) { BestDistSq = D2; Direct = E; }
                }
            }
        }

        if (Direct && Direct->IsAlive() && Direct->Team == PlayerTeam)
        {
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

            if (UWW3AudioSubsystem* Aud = GetWorld()->GetSubsystem<UWW3AudioSubsystem>())
            {
                Aud->PlayFactionVO(Direct->FactionKey, Direct->Def.bLeader ? TEXT("hsel") : TEXT("select"), 0.84f);
                Aud->PlayUISFX(TEXT("click"), 0.40f);
            }
        }
        return;
    }

    if (!bAdditive) ClearSelection();

    const float MinX = FMath::Min(BoxStart.X, BoxCurrent.X);
    const float MaxX = FMath::Max(BoxStart.X, BoxCurrent.X);
    const float MinY = FMath::Min(BoxStart.Y, BoxCurrent.Y);
    const float MaxY = FMath::Max(BoxStart.Y, BoxCurrent.Y);

    TArray<AWW3Entity*> UnitsHit, BldsHit;
    for (AWW3Entity* E : GM->Entities)
    {
        if (!E || !E->IsAlive() || E->Team != PlayerTeam) continue;
        FVector2D SP;
        if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true) && SP.X >= MinX && SP.X <= MaxX && SP.Y >= MinY && SP.Y <= MaxY)
        {
            if (E->IsBuilding()) BldsHit.Add(E); else UnitsHit.Add(E);
        }
    }
    const TArray<AWW3Entity*>& Picked = UnitsHit.Num() > 0 ? UnitsHit : BldsHit;
    for (AWW3Entity* E : Picked) { E->SetSelected(true); Selected.AddUnique(E); }
    if (UWW3MassBattleSubsystem* MassSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3MassBattleSubsystem>() : nullptr)
    {
        MassSys->SelectUnitsInScreenBox(this, FVector2D(MinX, MinY), FVector2D(MaxX, MaxY), PlayerTeam, bAdditive);
    }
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
    ShowNotice(FString::Printf(TEXT("Left-click ground to deploy %s (RMB/Esc cancels)"), *BuildingKey.ToString()), 4.f);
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
    ShowNotice(TEXT("RIGHT-CLICK target zone to LAUNCH Superweapon (LMB/Esc cancels)"), 5.f);
}

void AWW3PlayerController::BeginGeneralPowerTargeting()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    const FWW3TeamState* T = GM->GetTeamConst(PlayerTeam);
    if (T && T->GeneralPowerCooldown > 0.f)
    {
        ShowNotice(FString::Printf(TEXT("General Power recharging: %.0fs"), T->GeneralPowerCooldown), 2.f);
        return;
    }
    CommandMode = EWW3CommandMode::TargetGeneralPower;
    ShowNotice(TEXT("RIGHT-CLICK target zone to call General Power Barrage (LMB/Esc cancels)"), 5.f);
}

void AWW3PlayerController::ActivateLeaderAbility()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    FString Msg;
    GM->TryActivateLeaderAbility(PlayerTeam, &Msg);
    if (!Msg.IsEmpty()) ShowNotice(Msg, 3.5f);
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
    if (CommandMode != EWW3CommandMode::Normal)
    {
        CancelCommandMode();
        return;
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
    }
}

void AWW3PlayerController::CancelCommandMode()
{
    CommandMode = EWW3CommandMode::Normal;
    PendingBuildingKey = NAME_None;
    if (GhostActor) GhostActor->SetActorHiddenInGame(true);
}

TArray<FName> AWW3PlayerController::GetDozerBuildPalette() const
{
    return { TEXT("gen"), TEXT("barracks"), TEXT("factory"), TEXT("airfield"), TEXT("turret"), TEXT("uplink"), TEXT("econ"), TEXT("sam") };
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
            const int32 Count = IsInputKeyDown(EKeys::LeftShift) ? 5 : 1;
            int32 Added = 0; FString Why;
            for (int32 n = 0; n < Count; ++n)
            {
                if (GM->TryQueueUnit(Bld, UK, &Why)) ++Added;
                else break;
            }
            if (Added > 0)
            {
                const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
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
        // Frame HQ + starting armor + infantry fireteams in one CoH3 panoramic vista!
        const float Side = (PlayerTeam == 0) ? 1.f : -1.f;
        JumpCameraToWorld(HQ->GetActorLocation() + FVector(1250.f * Side, 0.f, 0.f));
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
    ShowNotice(FString::Printf(TEXT("Selected %d combat units (dugouts held)"), Selected.Num() + MassSel), 2.f);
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

void AWW3PlayerController::ResetCameraNorth()
{
    OnResetCameraYaw();
}

AWW3Entity* AWW3PlayerController::GetPrimarySelectedEntity() const
{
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

    // Stage 0: Open Main Menu War Room (Page 0) and capture cleanly on separate ticks
    if (PlaytestStage == 0 && PlaytestTimer >= 1.5f)
    {
        GM->bInMainMenu = true;
        Hud->MenuSubPage = 0;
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
        PlaytestStage = 2;
    }
    // Stage 2: Capture Skirmish War Room (Page 1), then switch to Settings (Page 2)
    else if (PlaytestStage == 2 && PlaytestTimer >= 4.4f)
    {
        Snap(TEXT("02_skirmish_setup"));
        PlaytestStage = 12;
    }
    else if (PlaytestStage == 12 && PlaytestTimer >= 4.8f)
    {
        Hud->MenuSubPage = 2;
        PlaytestStage = 3;
    }
    else if (PlaytestStage == 3 && PlaytestTimer >= 5.6f)
    {
        Snap(TEXT("03_settings_menu"));
        PlaytestStage = 13;
    }
    else if (PlaytestStage == 13 && PlaytestTimer >= 6.0f)
    {
        GM->bInMainMenu = false;
        Hud->MenuSubPage = 0;
        JumpCameraToHQ();
        DesiredArmLength = 4200.f;
        PlaytestStage = 4;
    }
    // Stage 4: Capture Opening Battle HQ + HUD + Minimap
    else if (PlaytestStage == 4 && PlaytestTimer >= 7.2f)
    {
        Snap(TEXT("04_battle_opening_hq"));
        // Place War Factory with Dozer + select Barracks & queue infantry + select combat units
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
        // Close-up realism shot on starting armor + 4-man infantry squads!
        SelectAllCombatUnits();
        if (AWW3Entity* HQ = GM->FindHQ(PlayerTeam))
        {
            JumpCameraToWorld(HQ->GetActorLocation() + FVector(2150.f, -120.f, 0.f));
        }
        DesiredArmLength = 1950.f;
        PlaytestStage = 6;
    }
    // Stage 6: Close-up unit hyper-realism audit
    else if (PlaytestStage == 6 && PlaytestTimer >= 11.2f)
    {
        Snap(TEXT("06_closeup_units_realism"));
        // Order entire battlegroup to advance & capture center Oil Derrick + engage enemy!
        DesiredArmLength = 4200.f;
        bShowSupplyOverlay = true;
        const FVector Mid(0.f, 0.f, 0.f);
        IssueMoveOrAttackAt(Mid, nullptr, false, Mid, Mid);
        // Also teleport a forward enemy probe squad + tank near midfield so we get real live combined-arms battle!
        GM->SpawnEntity(1, TEXT("tank"), false, FVector(1200.f, -240.f, 0.f), true, 180.f);
        GM->SpawnEntity(1, TEXT("tank"), false, FVector(1350.f,  320.f, 0.f), true, 180.f);
        GM->SpawnEntity(1, TEXT("inf"),  false, FVector(900.f,   -60.f, 0.f), true, 180.f);
        GM->SpawnEntity(1, TEXT("inf"),  false, FVector(950.f,   280.f, 0.f), true, 180.f);
        // Advance our spearhead close to midfield to test live engagement & capture within playtest window
        int32 Moved = 0;
        for (AWW3Entity* E : GM->Entities)
        {
            if (E && E->IsAlive() && E->Team == PlayerTeam && E->IsCombatUnit())
            {
                E->SetActorLocation(FVector(-950.f - (Moved / 3) * 380.f, -450.f + (Moved % 3) * 420.f, E->GetActorLocation().Z));
                E->OrderMove(FVector(250.f, 0.f, 0.f), true);
                ++Moved;
            }
        }
        JumpCameraToWorld(FVector(0.f, 0.f, 0.f));
        PlaytestStage = 7;
    }
    // Stage 7: Capture Supply Overlay + Midfield Advance & Capture
    else if (PlaytestStage == 7 && PlaytestTimer >= 13.5f)
    {
        Snap(TEXT("07_midfield_supply_and_combat"));
        bShowSupplyOverlay = false;
        ActivateLeaderAbility();
        FString Msg;
        GM->TryUseGeneralPower(PlayerTeam, FVector(1100.f, 50.f, 0.f), &Msg);
        PlaytestLog += FString::Printf(TEXT("[t=%.1fs] GeneralPower: %s\n"), PlaytestTimer, *Msg);
        DesiredArmLength = 3400.f;
        JumpCameraToWorld(FVector(420.f, 20.f, 0.f));
        PlaytestStage = 8;
    }
    // Stage 8: Capture Heavy Combined-Arms Battle + Artillery Barrage + Explosions + Tracers!
    else if (PlaytestStage == 8 && PlaytestTimer >= 14.3f)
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

        // Audit for stacked/overlapping ground units
        int32 OverlapPairs = 0;
        for (int32 i = 0; i < GM->Entities.Num(); ++i)
        {
            AWW3Entity* A = GM->Entities[i];
            if (!A || !A->IsAlive() || A->IsBuilding() || A->Def.Category == EWW3Category::Aircraft) continue;
            for (int32 j = i + 1; j < GM->Entities.Num(); ++j)
            {
                AWW3Entity* B = GM->Entities[j];
                if (!B || !B->IsAlive() || B->IsBuilding() || B->Def.Category == EWW3Category::Aircraft) continue;
                if (FVector::Dist2D(A->GetActorLocation(), B->GetActorLocation()) < 65.f) ++OverlapPairs;
            }
        }

        PlaytestLog += FString::Printf(TEXT("AvgFPS=%.1f TotalEntities=%d OverlapPairs=%d\n"), AvgFPS, GM->Entities.Num(), OverlapPairs);
        if (T0) PlaytestLog += FString::Printf(TEXT("Team0: Funds=%.0f Income=%.1f/s Pwr=%d/%d Kills=%d Losses=%d\n"), T0->Funds, T0->LastIncomePerSec, T0->PowerMade, T0->PowerUsed, T0->Kills, T0->Losses);
        if (T1) PlaytestLog += FString::Printf(TEXT("Team1: Funds=%.0f Income=%.1f/s Pwr=%d/%d Kills=%d Losses=%d\n"), T1->Funds, T1->LastIncomePerSec, T1->PowerMade, T1->PowerUsed, T1->Kills, T1->Losses);
        if (Terr) PlaytestLog += FString::Printf(TEXT("CapturablesOwned: Team0=%d Team1=%d Craters=%d\n"), Terr->CountCapturablesOwned(0), Terr->CountCapturablesOwned(1), Terr->GetCraters().Num());
        if (Aud) PlaytestLog += TEXT("Audio: ") + Aud->GetDiagnosticSummary() + TEXT("\n");
        PlaytestLog += FString::Printf(TEXT("TacticalAlertsActive=%d ScorchMarks=%d\n"), GM->TacticalAlerts.Num(), GM->ScorchActors.Num());

        FFileHelper::SaveStringToFile(PlaytestLog, *FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WW3_Playtest_Report.txt")));
        PlaytestStage = 10;
        UKismetSystemLibrary::QuitGame(W, this, EQuitPreference::Quit, false);
    }
}
