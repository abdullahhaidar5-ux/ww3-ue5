#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "WW3RTSCore.generated.h"

class AWW3RTSUnit;

USTRUCT(BlueprintType)
struct FWW3UnitOrder
{
    GENERATED_BODY()

    UPROPERTY()
    TWeakObjectPtr<AActor> Unit;

    UPROPERTY()
    FVector TargetLocation = FVector::ZeroVector;

    UPROPERTY()
    bool bActive = false;
};

UCLASS()
class WW3_API AWW3RTSGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AWW3RTSGameMode();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS|Economy")
    int32 Funds = 2500;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS|Economy")
    int32 Power = 120;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS|Economy")
    float Morale = 85.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS|Economy", meta=(ClampMin="0"))
    int32 DefaultUnitPowerCost = 10;

    UFUNCTION(BlueprintPure, Category="WW3 RTS|Economy")
    bool CanAffordUnit(TSubclassOf<AWW3RTSUnit> UnitClass, int32 PowerCost = -1) const;

    UFUNCTION(BlueprintCallable, Category="WW3 RTS|Economy")
    AWW3RTSUnit* SpawnRTSUnit(
        TSubclassOf<AWW3RTSUnit> UnitClass,
        const FTransform& SpawnTransform,
        FName OverrideFactionTag = NAME_None,
        int32 PowerCost = -1
    );
};

UCLASS()
class WW3_API AWW3RTSPlayerController : public APlayerController
{
    GENERATED_BODY()
public:
    AWW3RTSPlayerController();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupInputComponent() override;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float PanSpeed = 2600.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float EdgePanMargin = 24.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float ZoomStep = 400.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float MinZoomHeight = 650.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float MaxZoomHeight = 5500.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float UnitMoveSpeed = 650.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="WW3 RTS")
    float MinClickDragDistance = 8.f;

    UPROPERTY(BlueprintReadOnly, Category="WW3 RTS")
    bool bIsBoxSelecting = false;

    UPROPERTY(BlueprintReadOnly, Category="WW3 RTS")
    FVector2D BoxStartScreen = FVector2D::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category="WW3 RTS")
    FVector2D BoxCurrentScreen = FVector2D::ZeroVector;

    UPROPERTY()
    TArray<TWeakObjectPtr<AActor>> SelectedUnits;

    UPROPERTY(BlueprintReadOnly, Category="WW3 RTS")
    FVector LastOrderLocation = FVector::ZeroVector;

    UPROPERTY(BlueprintReadOnly, Category="WW3 RTS")
    bool bHasOrderMarker = false;

    void ZoomIn();
    void ZoomOut();
    void OnSelectPressed();
    void OnSelectReleased();
    void OnCommandPressed();

private:
    TArray<FWW3UnitOrder> ActiveOrders;
    void UpdateCameraMovement(float DeltaSeconds);
    void UpdateUnitOrders(float DeltaSeconds);
    void ApplySelectionBox();
    void IssueOrderAtCursor();
    AActor* GetCameraTargetActor() const;
    bool IsSelectableUnit(const AActor* Actor) const;
};

UCLASS()
class WW3_API AWW3RTSHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};
