#include "WW3RTSCore.h"
#include "WW3RTSUnit.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Camera/CameraActor.h"
#include "EngineUtils.h"
#include "Engine/Canvas.h"
#include "InputCoreTypes.h"
#include "CollisionQueryParams.h"

AWW3RTSGameMode::AWW3RTSGameMode()
{
    PlayerControllerClass = AWW3RTSPlayerController::StaticClass();
    HUDClass = AWW3RTSHUD::StaticClass();
}

bool AWW3RTSGameMode::CanAffordUnit(TSubclassOf<AWW3RTSUnit> UnitClass, int32 PowerCost) const
{
    if (!UnitClass)
    {
        return false;
    }

    const AWW3RTSUnit* DefaultUnit = UnitClass->GetDefaultObject<AWW3RTSUnit>();
    if (!DefaultUnit)
    {
        return false;
    }

    const int32 RequiredFunds = FMath::Max(0, DefaultUnit->Cost);
    const int32 RequiredPower = (PowerCost >= 0) ? PowerCost : FMath::Max(0, DefaultUnitPowerCost);

    return (Funds >= RequiredFunds) && (Power >= RequiredPower);
}

AWW3RTSUnit* AWW3RTSGameMode::SpawnRTSUnit(
    TSubclassOf<AWW3RTSUnit> UnitClass,
    const FTransform& SpawnTransform,
    FName OverrideFactionTag,
    int32 PowerCost
)
{
    UWorld* World = GetWorld();
    if (!World || !UnitClass)
    {
        return nullptr;
    }

    const AWW3RTSUnit* DefaultUnit = UnitClass->GetDefaultObject<AWW3RTSUnit>();
    if (!DefaultUnit)
    {
        return nullptr;
    }

    const int32 RequiredFunds = FMath::Max(0, DefaultUnit->Cost);
    const int32 RequiredPower = (PowerCost >= 0) ? PowerCost : FMath::Max(0, DefaultUnitPowerCost);

    if (Funds < RequiredFunds || Power < RequiredPower)
    {
        return nullptr;
    }

    FActorSpawnParameters SpawnParams;
    SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    AWW3RTSUnit* SpawnedUnit = World->SpawnActor<AWW3RTSUnit>(UnitClass, SpawnTransform, SpawnParams);
    if (!IsValid(SpawnedUnit))
    {
        return nullptr;
    }

    Funds -= RequiredFunds;
    Power -= RequiredPower;

    if (!OverrideFactionTag.IsNone())
    {
        SpawnedUnit->FactionTag = OverrideFactionTag;
    }

    return SpawnedUnit;
}

AWW3RTSPlayerController::AWW3RTSPlayerController()
{
    bShowMouseCursor = true;
    DefaultMouseCursor = EMouseCursor::Crosshairs;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;
    PrimaryActorTick.bCanEverTick = true;
}

void AWW3RTSPlayerController::BeginPlay()
{
    Super::BeginPlay();

    UWorld* World = GetWorld();
    if (!World) return;

    for (TActorIterator<ACameraActor> It(World); It; ++It)
    {
        ACameraActor* Cam = *It;
        if (!IsValid(Cam)) continue;

        bool bMatches = Cam->ActorHasTag(FName("WW3_RTS_Camera"));
#if WITH_EDITOR
        if (!bMatches && Cam->GetActorLabel() == TEXT("WW3_RTS_Camera"))
        {
            bMatches = true;
        }
#endif
        if (bMatches)
        {
            SetViewTarget(Cam);
            break;
        }
    }
}

void AWW3RTSPlayerController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    UpdateCameraMovement(DeltaSeconds);
    UpdateUnitOrders(DeltaSeconds);

    if (bIsBoxSelecting)
    {
        float MouseX = 0.f, MouseY = 0.f;
        if (GetMousePosition(MouseX, MouseY))
        {
            BoxCurrentScreen = FVector2D(MouseX, MouseY);
        }
    }
}

void AWW3RTSPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (!InputComponent) return;

    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AWW3RTSPlayerController::ZoomIn);
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AWW3RTSPlayerController::ZoomOut);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AWW3RTSPlayerController::OnSelectPressed);
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Released, this, &AWW3RTSPlayerController::OnSelectReleased);
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AWW3RTSPlayerController::OnCommandPressed);
}

AActor* AWW3RTSPlayerController::GetCameraTargetActor() const
{
    if (APawn* P = GetPawn())
    {
        return P;
    }
    return GetViewTarget();
}

bool AWW3RTSPlayerController::IsSelectableUnit(const AActor* Actor) const
{
    if (!IsValid(Actor)) return false;
    if (Actor == GetPawn() || Actor == GetViewTarget()) return false;
    return Actor->ActorHasTag(FName("WW3_RTS_Unit"));
}

void AWW3RTSPlayerController::ZoomIn()
{
    AActor* Target = GetCameraTargetActor();
    if (!Target) return;

    FVector Loc = Target->GetActorLocation();
    Loc.Z = FMath::Clamp(Loc.Z - ZoomStep, MinZoomHeight, MaxZoomHeight);
    Target->SetActorLocation(Loc);
}

void AWW3RTSPlayerController::ZoomOut()
{
    AActor* Target = GetCameraTargetActor();
    if (!Target) return;

    FVector Loc = Target->GetActorLocation();
    Loc.Z = FMath::Clamp(Loc.Z + ZoomStep, MinZoomHeight, MaxZoomHeight);
    Target->SetActorLocation(Loc);
}

void AWW3RTSPlayerController::OnSelectPressed()
{
    float MouseX = 0.f, MouseY = 0.f;
    if (GetMousePosition(MouseX, MouseY))
    {
        BoxStartScreen = FVector2D(MouseX, MouseY);
        BoxCurrentScreen = BoxStartScreen;
        bIsBoxSelecting = true;
    }
}

void AWW3RTSPlayerController::OnSelectReleased()
{
    if (!bIsBoxSelecting) return;
    bIsBoxSelecting = false;
    ApplySelectionBox();
}

void AWW3RTSPlayerController::OnCommandPressed()
{
    IssueOrderAtCursor();
}

void AWW3RTSPlayerController::UpdateCameraMovement(float DeltaSeconds)
{
    AActor* Target = GetCameraTargetActor();
    if (!Target) return;

    FVector MoveDir = FVector::ZeroVector;
    if (IsInputKeyDown(EKeys::W) || IsInputKeyDown(EKeys::Up))    MoveDir.X += 1.f;
    if (IsInputKeyDown(EKeys::S) || IsInputKeyDown(EKeys::Down))  MoveDir.X -= 1.f;
    if (IsInputKeyDown(EKeys::D) || IsInputKeyDown(EKeys::Right)) MoveDir.Y += 1.f;
    if (IsInputKeyDown(EKeys::A) || IsInputKeyDown(EKeys::Left))  MoveDir.Y -= 1.f;

    int32 SizeX = 0, SizeY = 0;
    float MouseX = 0.f, MouseY = 0.f;
    GetViewportSize(SizeX, SizeY);
    if (SizeX > 0 && SizeY > 0 && GetMousePosition(MouseX, MouseY))
    {
        if (MouseX <= EdgePanMargin)              MoveDir.Y -= 1.f;
        else if (MouseX >= SizeX - EdgePanMargin) MoveDir.Y += 1.f;
        if (MouseY <= EdgePanMargin)              MoveDir.X += 1.f;
        else if (MouseY >= SizeY - EdgePanMargin) MoveDir.X -= 1.f;
    }

    if (!MoveDir.IsNearlyZero())
    {
        MoveDir.Normalize();
        Target->AddActorWorldOffset(MoveDir * PanSpeed * DeltaSeconds, false);
    }
}

void AWW3RTSPlayerController::ApplySelectionBox()
{
    for (const TWeakObjectPtr<AActor>& WeakUnit : SelectedUnits)
    {
        if (AWW3RTSUnit* UnitActor = Cast<AWW3RTSUnit>(WeakUnit.Get()))
        {
            UnitActor->SetSelected(false);
        }
    }

    SelectedUnits.Reset();
    UWorld* World = GetWorld();
    if (!World) return;

    const float DragDist = FVector2D::Distance(BoxStartScreen, BoxCurrentScreen);
    const bool bIsSingleClick = DragDist < MinClickDragDistance;

    const float MinX = FMath::Min(BoxStartScreen.X, BoxCurrentScreen.X);
    const float MaxX = FMath::Max(BoxStartScreen.X, BoxCurrentScreen.X);
    const float MinY = FMath::Min(BoxStartScreen.Y, BoxCurrentScreen.Y);
    const float MaxY = FMath::Max(BoxStartScreen.Y, BoxCurrentScreen.Y);

    AActor* BestClickActor = nullptr;
    float BestClickDistSq = TNumericLimits<float>::Max();

    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (!IsSelectableUnit(Actor)) continue;

        FVector2D ScreenPos;
        if (!ProjectWorldLocationToScreen(Actor->GetActorLocation(), ScreenPos, true))
        {
            continue;
        }

        if (bIsSingleClick)
        {
            const float DistSq = FVector2D::DistSquared(BoxCurrentScreen, ScreenPos);
            if (DistSq <= FMath::Square(32.f) && DistSq < BestClickDistSq)
            {
                BestClickDistSq = DistSq;
                BestClickActor = Actor;
            }
        }
        else if (ScreenPos.X >= MinX && ScreenPos.X <= MaxX && ScreenPos.Y >= MinY && ScreenPos.Y <= MaxY)
        {
            SelectedUnits.Add(Actor);
        }
    }

    if (bIsSingleClick && BestClickActor)
    {
        SelectedUnits.Add(BestClickActor);
    }

    for (const TWeakObjectPtr<AActor>& WeakUnit : SelectedUnits)
    {
        if (AWW3RTSUnit* UnitActor = Cast<AWW3RTSUnit>(WeakUnit.Get()))
        {
            UnitActor->SetSelected(true);
        }
    }
}

void AWW3RTSPlayerController::IssueOrderAtCursor()
{
    UWorld* World = GetWorld();
    if (!World) return;

    FVector WorldOrigin;
    FVector WorldDirection;
    if (!DeprojectMousePositionToWorld(WorldOrigin, WorldDirection))
    {
        return;
    }

    FHitResult HitResult;
    const FVector TraceEnd = WorldOrigin + (WorldDirection * 100000.f);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(WW3RTSOrderTrace), false);

    if (!World->LineTraceSingleByChannel(HitResult, WorldOrigin, TraceEnd, ECC_Visibility, Params))
    {
        return;
    }

    LastOrderLocation = HitResult.ImpactPoint;
    bHasOrderMarker = true;

    ActiveOrders.RemoveAll([](const FWW3UnitOrder& Order) {
        return !Order.Unit.IsValid();
    });

    int32 Index = 0;
    const int32 Total = SelectedUnits.Num();
    for (const TWeakObjectPtr<AActor>& WeakUnit : SelectedUnits)
    {
        AActor* Unit = WeakUnit.Get();
        if (!IsValid(Unit)) continue;

        const float Angle = (Total > 1) ? (2.f * PI * Index / Total) : 0.f;
        const float Radius = (Total > 1) ? 140.f : 0.f;
        FVector Dest = LastOrderLocation + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0.f);
        Dest.Z = Unit->GetActorLocation().Z;

        bool bUpdatedExisting = false;
        for (FWW3UnitOrder& Existing : ActiveOrders)
        {
            if (Existing.Unit == Unit)
            {
                Existing.TargetLocation = Dest;
                Existing.bActive = true;
                bUpdatedExisting = true;
                break;
            }
        }

        if (!bUpdatedExisting)
        {
            FWW3UnitOrder NewOrder;
            NewOrder.Unit = Unit;
            NewOrder.TargetLocation = Dest;
            NewOrder.bActive = true;
            ActiveOrders.Add(NewOrder);
        }

        ++Index;
    }
}

void AWW3RTSPlayerController::UpdateUnitOrders(float DeltaSeconds)
{
    const float ArrivalThresholdSq = FMath::Square(25.f);

    for (int32 i = ActiveOrders.Num() - 1; i >= 0; --i)
    {
        FWW3UnitOrder& Order = ActiveOrders[i];
        AActor* Unit = Order.Unit.Get();
        if (!IsValid(Unit) || !Order.bActive)
        {
            ActiveOrders.RemoveAt(i);
            continue;
        }

        FVector CurrentLoc = Unit->GetActorLocation();
        FVector TargetFlat = FVector(Order.TargetLocation.X, Order.TargetLocation.Y, CurrentLoc.Z);
        FVector ToTarget = TargetFlat - CurrentLoc;
        ToTarget.Z = 0.f;

        if (ToTarget.SizeSquared() <= ArrivalThresholdSq)
        {
            Order.bActive = false;
            ActiveOrders.RemoveAt(i);
            continue;
        }

        const FVector Step = ToTarget.GetSafeNormal() * UnitMoveSpeed * DeltaSeconds;
        if (Step.SizeSquared() >= ToTarget.SizeSquared())
        {
            Unit->SetActorLocation(TargetFlat, true);
            Order.bActive = false;
            ActiveOrders.RemoveAt(i);
        }
        else
        {
            Unit->AddActorWorldOffset(Step, true);
        }
    }
}

void AWW3RTSHUD::DrawHUD()
{
    Super::DrawHUD();
    if (!Canvas) return;

    APlayerController* OwnerPC = GetOwningPlayerController();
    AWW3RTSPlayerController* PC = Cast<AWW3RTSPlayerController>(OwnerPC);
    UWorld* World = GetWorld();

    // 1. Top resource & selection bar
    if (World)
    {
        const float BarHeight = 32.f;
        const float BarWidth = Canvas->ClipX;

        DrawRect(FLinearColor(0.04f, 0.05f, 0.07f, 0.88f), 0.f, 0.f, BarWidth, BarHeight);
        DrawLine(0.f, BarHeight, BarWidth, BarHeight, FLinearColor(0.25f, 0.35f, 0.45f, 0.8f), 1.5f);

        int32 Funds = 0;
        int32 Power = 0;
        float Morale = 0.f;

        if (const AWW3RTSGameMode* GM = World->GetAuthGameMode<AWW3RTSGameMode>())
        {
            Funds = GM->Funds;
            Power = GM->Power;
            Morale = GM->Morale;
        }

        int32 SelectedCount = 0;
        if (PC)
        {
            for (const TWeakObjectPtr<AActor>& WeakActor : PC->SelectedUnits)
            {
                if (IsValid(WeakActor.Get()))
                {
                    ++SelectedCount;
                }
            }
        }

        UFont* HudFont = GEngine ? GEngine->GetSmallFont() : nullptr;
        if (HudFont)
        {
            const float TextY = 9.f;
            const FString HudText = FString::Printf(
                TEXT("FUNDS: $%d    |    POWER: %d    |    MORALE: %.0f%%    |    SELECTED: %d"),
                Funds,
                Power,
                Morale,
                SelectedCount
            );

            FCanvasTextItem TextItem(FVector2D(18.f, TextY), FText::FromString(HudText), HudFont, FLinearColor(0.92f, 0.95f, 0.98f, 1.f));
            TextItem.EnableShadow(FLinearColor::Black);
            Canvas->DrawItem(TextItem);
        }
    }

    // 2. Unit health bars above selected or damaged units
    if (World && OwnerPC)
    {
        const float BarWidth = 54.f;
        const float BarHeight = 6.f;
        const float VerticalOffsetAboveActor = 120.f;

        for (TActorIterator<AWW3RTSUnit> It(World); It; ++It)
        {
            AWW3RTSUnit* Unit = *It;
            if (!IsValid(Unit) || !Unit->IsAlive()) continue;

            const float HealthRatio = Unit->GetHealthRatio();
            const bool bIsDamaged = HealthRatio < (1.f - KINDA_SMALL_NUMBER);
            const bool bIsSelected = Unit->IsSelected();

            if (!bIsSelected && !bIsDamaged)
            {
                continue;
            }

            FBox BoundsBox = Unit->GetComponentsBoundingBox(true);
            const float TopZ = BoundsBox.IsValid ? BoundsBox.Max.Z : (Unit->GetActorLocation().Z + VerticalOffsetAboveActor);
            const FVector AnchorWorld(Unit->GetActorLocation().X, Unit->GetActorLocation().Y, TopZ + 18.f);

            const FVector Projected = Project(AnchorWorld);
            if (Projected.Z <= 0.f)
            {
                continue;
            }

            const float LeftX = Projected.X - (BarWidth * 0.5f);
            const float TopY = Projected.Y - BarHeight;

            DrawRect(FLinearColor(0.05f, 0.05f, 0.05f, 0.85f), LeftX - 1.f, TopY - 1.f, BarWidth + 2.f, BarHeight + 2.f);

            FLinearColor FillColor = FLinearColor(0.15f, 0.85f, 0.25f, 0.95f);
            if (HealthRatio <= 0.3f)
            {
                FillColor = FLinearColor(0.95f, 0.18f, 0.15f, 0.95f);
            }
            else if (HealthRatio <= 0.65f)
            {
                FillColor = FLinearColor(0.95f, 0.78f, 0.12f, 0.95f);
            }

            DrawRect(FillColor, LeftX, TopY, BarWidth * HealthRatio, BarHeight);

            if (bIsSelected)
            {
                const FLinearColor SelectionAccent(0.2f, 1.0f, 0.4f, 0.95f);
                DrawLine(LeftX - 1.f, TopY + BarHeight + 2.f, LeftX + BarWidth + 1.f, TopY + BarHeight + 2.f, SelectionAccent, 1.5f);
            }
        }
    }

    // 3. Box selection marquee and right-click order marker
    if (PC)
    {
        if (PC->bIsBoxSelecting)
        {
            const float X = FMath::Min(PC->BoxStartScreen.X, PC->BoxCurrentScreen.X);
            const float Y = FMath::Min(PC->BoxStartScreen.Y, PC->BoxCurrentScreen.Y);
            const float W = FMath::Abs(PC->BoxCurrentScreen.X - PC->BoxStartScreen.X);
            const float H = FMath::Abs(PC->BoxCurrentScreen.Y - PC->BoxStartScreen.Y);

            DrawRect(FLinearColor(0.1f, 0.8f, 0.2f, 0.15f), X, Y, W, H);

            const FLinearColor BorderColor(0.1f, 1.0f, 0.3f, 0.9f);
            DrawLine(X, Y, X + W, Y, BorderColor, 2.f);
            DrawLine(X + W, Y, X + W, Y + H, BorderColor, 2.f);
            DrawLine(X + W, Y + H, X, Y + H, BorderColor, 2.f);
            DrawLine(X, Y + H, X, Y, BorderColor, 2.f);
        }

        if (PC->bHasOrderMarker)
        {
            FVector2D MarkerScreen;
            if (PC->ProjectWorldLocationToScreen(PC->LastOrderLocation, MarkerScreen, true))
            {
                const FLinearColor MarkerColor(1.0f, 0.75f, 0.1f, 0.9f);
                const float R = 10.f;
                DrawLine(MarkerScreen.X - R, MarkerScreen.Y, MarkerScreen.X + R, MarkerScreen.Y, MarkerColor, 2.f);
                DrawLine(MarkerScreen.X, MarkerScreen.Y - R, MarkerScreen.X, MarkerScreen.Y + R, MarkerColor, 2.f);
            }
        }
    }
}
