#include "WW3PlayerController.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "Engine/World.h"
#include "GameFramework/SpringArmComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "InputCoreTypes.h"
#include "CollisionQueryParams.h"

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

void AWW3PlayerController::BeginPlay()
{
    Super::BeginPlay();
    FInputModeGameAndUI Mode;
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    Mode.SetHideCursorDuringCapture(false);
    SetInputMode(Mode);

    if (AWW3CameraPawn* Cam = GetCamPawn())
    {
        DesiredArmLength = Cam->Arm ? Cam->Arm->TargetArmLength : 5200.f;
        SetViewTarget(Cam);
    }
    JumpCameraToHQ();

    // Build placement ghost actor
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
                if (GM->BaseMaterial)
                {
                    GhostMID = UMaterialInstanceDynamic::Create(GM->BaseMaterial, this);
                    GhostMesh->SetMaterial(0, GhostMID);
                }
            }
            GhostActor->SetActorHiddenInGame(true);
        }
    }
}

void AWW3PlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (!InputComponent) return;

    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AWW3PlayerController::OnZoomIn);
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AWW3PlayerController::OnZoomOut);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWW3PlayerController::OnLeftPressed);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AWW3PlayerController::OnLeftReleased);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AWW3PlayerController::OnRightPressed);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AWW3PlayerController::OnMiddlePressed);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &AWW3PlayerController::OnMiddleReleased);
    InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AWW3PlayerController::OnResetCameraYaw);
    InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AWW3PlayerController::JumpCameraToHQ);
    InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AWW3PlayerController::StopSelectedUnits);
    InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWW3PlayerController::CancelCommandMode);
    InputComponent->BindKey(EKeys::U, IE_Pressed, this, &AWW3PlayerController::BeginSuperweaponTargeting);
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AWW3PlayerController::OnSlot1);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AWW3PlayerController::OnSlot2);
    InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AWW3PlayerController::OnSlot3);
    InputComponent->BindKey(EKeys::Four, IE_Pressed, this, &AWW3PlayerController::OnSlot4);
    InputComponent->BindKey(EKeys::Five, IE_Pressed, this, &AWW3PlayerController::OnSlot5);
    InputComponent->BindKey(EKeys::Six, IE_Pressed, this, &AWW3PlayerController::OnSlot6);
    InputComponent->BindKey(EKeys::Seven, IE_Pressed, this, &AWW3PlayerController::OnSlot7);
    InputComponent->BindKey(EKeys::Eight, IE_Pressed, this, &AWW3PlayerController::OnSlot8);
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

    if (OrderMarkerTimer > 0.f) OrderMarkerTimer = FMath::Max(0.f, OrderMarkerTimer - Dt);
    if (StatusMessageTimer > 0.f) StatusMessageTimer = FMath::Max(0.f, StatusMessageTimer - Dt);

    TraceCursorGround(CursorWorld);
    UpdateGhost();
}

void AWW3PlayerController::UpdateCamera(float Dt)
{
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!Cam) return;

    // 360-degree yaw rotation: Q / E keys or middle-mouse drag
    if (IsInputKeyDown(EKeys::Q)) CameraYaw -= YawRotateSpeed * Dt;
    if (IsInputKeyDown(EKeys::E)) CameraYaw += YawRotateSpeed * Dt;
    if (bRotatingCamera)
    {
        float MX = 0.f, MY = 0.f;
        if (GetMousePosition(MX, MY))
        {
            const float DX = MX - RotateAnchor.X;
            CameraYaw += DX * MouseYawSensitivity;
            RotateAnchor = FVector2D(MX, MY);
        }
    }
    CameraYaw = FRotator::NormalizeAxis(CameraYaw);
    Cam->SetActorRotation(FRotator(0.f, CameraYaw, 0.f));

    // Smooth zoom
    if (Cam->Arm)
    {
        Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, DesiredArmLength, Dt, 10.f);
    }

    // Pan along camera's current yaw basis (WASD / Arrow keys + edge scroll)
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
        const float ZoomScale = FMath::Clamp(DesiredArmLength / 5200.f, 0.45f, 2.2f);
        FVector Loc = Cam->GetActorLocation() + Dir * PanSpeed * ZoomScale * Dt;
        Loc.X = FMath::Clamp(Loc.X, -24000.f, 24000.f);
        Loc.Y = FMath::Clamp(Loc.Y, -18000.f, 18000.f);
        Loc.Z = 0.f;
        Cam->SetActorLocation(Loc);
    }
}

void AWW3PlayerController::UpdateGhost()
{
    if (!GhostActor || !GhostMesh) return;
    AWW3GameMode* GM = GetWW3GM();
    if (CommandMode != EWW3CommandMode::PlaceBuilding || !GM)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }
    const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
    const FWW3EntityDef* D = F ? F->Buildings.Find(PendingBuildingKey) : nullptr;
    if (!D)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }
    const float Size = FMath::Clamp(D->Footprint * GM->UUPerSimPx, 400.f, 1500.f);
    const float H = Size * 0.4f;
    bPlacementValid = GM->CanBuild(PlayerTeam, PendingBuildingKey) && GM->IsPlacementClear(CursorWorld, Size * 0.6f);
    GhostActor->SetActorHiddenInGame(false);
    GhostActor->SetActorLocation(FVector(CursorWorld.X, CursorWorld.Y, CursorWorld.Z + H * 0.5f));
    GhostMesh->SetRelativeScale3D(FVector(Size / 100.f, Size / 100.f, H / 100.f));
    if (GhostMID)
    {
        GhostMID->SetVectorParameterValue(TEXT("Color"), bPlacementValid ? FLinearColor(0.15f, 0.95f, 0.35f) : FLinearColor(0.95f, 0.15f, 0.15f));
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
    // Fallback intersection with Z = 0 plane so clicks always resolve even near map edge
    if (!FMath::IsNearlyZero(Dir.Z))
    {
        const float T = -Orig.Z / Dir.Z;
        if (T > 0.f && T < 150000.f)
        {
            OutPoint = Orig + Dir * T;
            return true;
        }
    }
    return false;
}

void AWW3PlayerController::OnZoomIn()
{
    DesiredArmLength = FMath::Clamp(DesiredArmLength - ZoomStep, MinArmLength, MaxArmLength);
}

void AWW3PlayerController::OnZoomOut()
{
    DesiredArmLength = FMath::Clamp(DesiredArmLength + ZoomStep, MinArmLength, MaxArmLength);
}

void AWW3PlayerController::OnMiddlePressed()
{
    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY)) { RotateAnchor = FVector2D(MX, MY); bRotatingCamera = true; }
}

void AWW3PlayerController::OnMiddleReleased()
{
    bRotatingCamera = false;
}

void AWW3PlayerController::OnResetCameraYaw()
{
    CameraYaw = 0.f;
    ShowNotice(TEXT("Camera reset north-up"), 1.5f);
}

void AWW3PlayerController::OnLeftPressed()
{
    AWW3GameMode* GM = GetWW3GM();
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
    if (CommandMode == EWW3CommandMode::TargetSuperweapon && GM)
    {
        FVector Pt;
        if (TraceCursorGround(Pt))
        {
            if (GM->FireSuperweapon(PlayerTeam, Pt))
            {
                ShowNotice(TEXT("SUPERWEAPON LAUNCHED!"), 4.f);
            }
            else
            {
                ShowNotice(TEXT("Superweapon not ready"), 2.f);
            }
            CancelCommandMode();
        }
        return;
    }

    float MX = 0.f, MY = 0.f;
    if (GetMousePosition(MX, MY))
    {
        BoxStart = FVector2D(MX, MY);
        BoxCurrent = BoxStart;
        bIsBoxSelecting = true;
    }
}

void AWW3PlayerController::OnLeftReleased()
{
    if (!bIsBoxSelecting) return;
    bIsBoxSelecting = false;
    ApplySelection();
}

void AWW3PlayerController::OnRightPressed()
{
    if (CommandMode != EWW3CommandMode::Normal)
    {
        if (CommandMode == EWW3CommandMode::TargetSuperweapon)
        {
            // Right-click also fires superweapon per WW3 controls; Esc cancels
            FVector Pt;
            if (AWW3GameMode* GM = GetWW3GM(); GM && TraceCursorGround(Pt) && GM->FireSuperweapon(PlayerTeam, Pt))
            {
                ShowNotice(TEXT("SUPERWEAPON LAUNCHED!"), 4.f);
                CancelCommandMode();
                return;
            }
        }
        CancelCommandMode();
        return;
    }

    PruneSelection();
    if (Selected.Num() == 0) return;

    AWW3GameMode* GM = GetWW3GM();
    FVector Pt;
    AWW3Entity* HitEnt = nullptr;
    if (!TraceCursorGround(Pt, &HitEnt)) return;

    const bool bAttackTarget = HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team);
    const bool bAttackMove = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::F);

    LastOrderWorld = bAttackTarget ? HitEnt->GetActorLocation() : Pt;
    bLastOrderAttack = bAttackTarget || bAttackMove;
    OrderMarkerTimer = 1.25f;

    int32 MobileCount = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && !E->IsBuilding()) ++MobileCount;
    }

    int32 Idx = 0;
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        AWW3Entity* E = W.Get();
        if (!E || !E->IsAlive() || E->Team != PlayerTeam) continue;
        if (E->IsBuilding())
        {
            E->OrderMove(Pt);
            ShowNotice(FString::Printf(TEXT("%s rally point set"), *E->Def.Name), 2.f);
            continue;
        }
        if (bAttackTarget)
        {
            E->OrderAttack(HitEnt);
        }
        else
        {
            // Spread formation so units don't stack on a single point
            const int32 Cols = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt((float)MobileCount)));
            const int32 Row = Idx / Cols;
            const int32 Col = Idx % Cols;
            const FVector Offset((Col - (Cols - 1) * 0.5f) * 240.f, (Row - (MobileCount / Cols) * 0.5f) * 240.f, 0.f);
            E->OrderMove(Pt + Offset, bAttackMove);
            ++Idx;
        }
    }
}

void AWW3PlayerController::ClearSelection()
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get()) E->SetSelected(false);
    }
    Selected.Reset();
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
    if (!bAdditive) ClearSelection();

    const float Drag = FVector2D::Distance(BoxStart, BoxCurrent);
    const bool bSingleClick = Drag < MinDragDist;

    if (bSingleClick)
    {
        FVector Pt;
        AWW3Entity* Direct = nullptr;
        TraceCursorGround(Pt, &Direct);
        if (Direct && Direct->IsAlive() && Direct->Team == PlayerTeam)
        {
            Direct->SetSelected(true);
            Selected.AddUnique(Direct);
            return;
        }
        // Fallback screen-space nearest pick
        AWW3Entity* Best = nullptr;
        float BestDistSq = FMath::Square(48.f);
        for (AWW3Entity* E : GM->Entities)
        {
            if (!E || !E->IsAlive() || E->Team != PlayerTeam) continue;
            FVector2D SP;
            if (ProjectWorldLocationToScreen(E->GetActorLocation(), SP, true))
            {
                const float D2 = FVector2D::DistSquared(BoxCurrent, SP);
                if (D2 < BestDistSq) { BestDistSq = D2; Best = E; }
            }
        }
        if (Best) { Best->SetSelected(true); Selected.AddUnique(Best); }
        return;
    }

    // Drag-box: prefer mobile units; fall back to buildings only if no mobile units in box.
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
    ShowNotice(FString::Printf(TEXT("Left-click to place %s (Right-click/Esc to cancel)"), *BuildingKey.ToString()), 4.f);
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
            : TEXT("Build a Strike Center (key 6) to unlock Superweapon"));
        return;
    }
    CommandMode = EWW3CommandMode::TargetSuperweapon;
    ShowNotice(TEXT("Click target zone to launch Superweapon (Esc to cancel)"), 5.f);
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
    if (!GM || SlotIndex < 0) return;

    // If a production building is selected, queue its Nth unit.
    if (AWW3Entity* Bld = GetPrimarySelectedBuilding())
    {
        if (Bld->Def.Produces.IsValidIndex(SlotIndex))
        {
            const FName UK = Bld->Def.Produces[SlotIndex];
            FString Why;
            if (GM->TryQueueUnit(Bld, UK, &Why))
            {
                const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
                const FWW3EntityDef* U = F ? F->Units.Find(UK) : nullptr;
                ShowNotice(FString::Printf(TEXT("Training %s (queue %d)"), U ? *U->Name : *UK.ToString(), Bld->Queue.Num()), 2.f);
            }
            else
            {
                ShowNotice(FString::Printf(TEXT("Cannot train: %s"), *Why), 2.f);
            }
            return;
        }
    }

    // Otherwise enter Dozer construction placement mode for that palette slot.
    const TArray<FName> Palette = GetDozerBuildPalette();
    if (Palette.IsValidIndex(SlotIndex))
    {
        BeginBuildPlacement(Palette[SlotIndex]);
    }
}

void AWW3PlayerController::JumpCameraToHQ()
{
    AWW3GameMode* GM = GetWW3GM();
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!GM || !Cam) return;
    if (AWW3Entity* HQ = GM->FindHQ(PlayerTeam))
    {
        const FVector L = HQ->GetActorLocation();
        Cam->SetActorLocation(FVector(L.X, L.Y, 0.f));
    }
}

void AWW3PlayerController::SelectAllCombatUnits()
{
    AWW3GameMode* GM = GetWW3GM();
    if (!GM) return;
    ClearSelection();
    for (AWW3Entity* E : GM->Entities)
    {
        if (E && E->IsAlive() && E->Team == PlayerTeam && E->IsCombatUnit())
        {
            E->SetSelected(true);
            Selected.Add(E);
        }
    }
    ShowNotice(FString::Printf(TEXT("Selected %d combat units"), Selected.Num()), 2.f);
}

void AWW3PlayerController::StopSelectedUnits()
{
    for (const TWeakObjectPtr<AWW3Entity>& W : Selected)
    {
        if (AWW3Entity* E = W.Get(); E && E->IsAlive() && !E->IsBuilding()) E->OrderStop();
    }
}

void AWW3PlayerController::ShowNotice(const FString& Msg, float Duration)
{
    StatusMessage = Msg;
    StatusMessageTimer = Duration;
}
