#include "WW3PlayerController.h"
#include "WW3.h"
#include "WW3GameMode.h"
#include "WW3Entity.h"
#include "WW3FX.h"
#include "WW3HUD.h"
#include "WW3AISubsystem.h"
#include "WW3AudioSubsystem.h"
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

FVector AWW3PlayerController::GetCameraFocusWorld() const
{
    const AWW3CameraPawn* Cam = GetCamPawn();
    return Cam ? Cam->GetActorLocation() : FVector::ZeroVector;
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
        DesiredArmLength = 5200.f;
        if (Cam->Arm) Cam->Arm->TargetArmLength = DesiredArmLength;
        SetViewTarget(Cam);
    }
    JumpCameraToHQ();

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
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AWW3PlayerController::OnRightReleased);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AWW3PlayerController::OnMiddlePressed);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Released, this, &AWW3PlayerController::OnMiddleReleased);
    InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AWW3PlayerController::OnResetCameraYaw);
    InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AWW3PlayerController::JumpCameraToHQ);
    InputComponent->BindKey(EKeys::X, IE_Pressed, this, &AWW3PlayerController::StopSelectedUnits);
    InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AWW3PlayerController::OrderSelectedDigIn);
    InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AWW3PlayerController::ActivateLeaderAbility);
    InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AWW3PlayerController::BeginGeneralPowerTargeting);
    InputComponent->BindKey(EKeys::L, IE_Pressed, this, &AWW3PlayerController::ToggleSupplyOverlay);
    InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AWW3PlayerController::ToggleMainMenu);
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

    TraceCursorGround(CursorWorld);
    if (bRightDraggingLine)
    {
        RightDragEndWorld = CursorWorld;
    }

    if (OrderMarkerTimer > 0.f) OrderMarkerTimer = FMath::Max(0.f, OrderMarkerTimer - Dt);
    if (StatusMessageTimer > 0.f) StatusMessageTimer = FMath::Max(0.f, StatusMessageTimer - Dt);

    UpdateGhost();
}

void AWW3PlayerController::UpdateCamera(float Dt)
{
    AWW3CameraPawn* Cam = GetCamPawn();
    if (!Cam) return;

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
    Cam->SetActorRotation(FRotator(0.f, CameraYaw, 0.f));

    // CoH3 smooth zoom + dynamic pitch curve (-36 deg close tactical -> -60 deg high strategic)
    if (Cam->Arm)
    {
        Cam->Arm->TargetArmLength = FMath::FInterpTo(Cam->Arm->TargetArmLength, DesiredArmLength, Dt, 10.f);
        const float ZoomAlpha = FMath::Clamp((Cam->Arm->TargetArmLength - MinArmLength) / FMath::Max(1.f, MaxArmLength - MinArmLength), 0.f, 1.f);
        const float Pitch = FMath::Lerp(-36.f, -60.f, ZoomAlpha);
        Cam->Arm->SetRelativeRotation(FRotator(Pitch, 0.f, 0.f));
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
    const AWW3GameMode* GM = GetWW3GM();
    if ((!GM || !GM->bInMainMenu) && !bIsBoxSelecting && !bRotatingCamera && SX > 0 && SY > 0 && GetMousePosition(MX, MY))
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
    if (CommandMode != EWW3CommandMode::PlaceBuilding || !GM)
    {
        GhostActor->SetActorHiddenInGame(true);
        return;
    }
    const FWW3FactionDef* F = GM->GetTeamFaction(PlayerTeam);
    const FWW3EntityDef* D = F ? F->Buildings.Find(PendingBuildingKey) : nullptr;
    if (!D) { GhostActor->SetActorHiddenInGame(true); return; }

    const float Size = FMath::Clamp(D->Footprint * GM->UUPerSimPx, 400.f, 1400.f);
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
    if (Selected.Num() == 0) return;

    AWW3GameMode* GM = GetWW3GM();
    UWorld* W = GetWorld();
    const bool bAttackTarget = HitEnt && HitEnt->IsAlive() && GM && GM->AreEnemies(PlayerTeam, HitEnt->Team);
    const bool bAttackMove = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::F);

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

    // Play native faction VO confirmation
    if (UWW3AudioSubsystem* Aud = W ? W->GetSubsystem<UWW3AudioSubsystem>() : nullptr)
    {
        Aud->PlayFactionVO(MobileUnits[0]->FactionKey, TEXT("reply"), 0.7f);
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
                Aud->PlayFactionVO(Direct->FactionKey, Direct->Def.bLeader ? TEXT("hero") : TEXT("select"), 0.7f);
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
        GM->bInMainMenu = !GM->bInMainMenu;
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
    if (!GM || SlotIndex < 0) return;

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
    ShowNotice(FString::Printf(TEXT("Selected %d combat units (dugouts held)"), Selected.Num()), 2.f);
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
