#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "WW3PlayerController.generated.h"

class AWW3Entity;
class AWW3GameMode;
class AWW3CameraPawn;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class EWW3CommandMode : uint8
{
    Normal,
    PlaceBuilding,
    TargetSuperweapon
};

/** 360-degree RTS camera (pan/zoom/yaw), click & drag-box selection, right-click move/attack orders,
 *  Dozer construction placement, production queueing, and superweapon targeting. */
UCLASS()
class WW3_API AWW3PlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    AWW3PlayerController();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupInputComponent() override;

    // ---- camera tunables
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float PanSpeed = 4200.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float EdgePanMargin = 18.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float ZoomStep = 650.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MinArmLength = 1400.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MaxArmLength = 12000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float YawRotateSpeed = 95.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MouseYawSensitivity = 0.35f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MinDragDist = 8.f;

    // ---- live state read by HUD
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 PlayerTeam = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bIsBoxSelecting = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector2D BoxStart = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector2D BoxCurrent = FVector2D::ZeroVector;
    UPROPERTY() TArray<TWeakObjectPtr<AWW3Entity>> Selected;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") EWW3CommandMode CommandMode = EWW3CommandMode::Normal;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FName PendingBuildingKey;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector CursorWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bPlacementValid = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector LastOrderWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float OrderMarkerTimer = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bLastOrderAttack = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FString StatusMessage;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float StatusMessageTimer = 0.f;

    // ---- public command API (also callable from HUD buttons)
    void BeginBuildPlacement(FName BuildingKey);
    void BeginSuperweaponTargeting();
    void CancelCommandMode();
    void TriggerSlot(int32 SlotIndex);
    void JumpCameraToHQ();
    void SelectAllCombatUnits();
    void StopSelectedUnits();
    void ShowNotice(const FString& Msg, float Duration = 3.f);

    TArray<FName> GetDozerBuildPalette() const;
    AWW3Entity* GetPrimarySelectedBuilding() const;
    AWW3Entity* FindBestDozer() const;

private:
    float DesiredArmLength = 5200.f;
    float CameraYaw = 0.f;
    bool bRotatingCamera = false;
    FVector2D RotateAnchor = FVector2D::ZeroVector;
    UPROPERTY() TObjectPtr<AActor> GhostActor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GhostMesh;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GhostMID;

    AWW3GameMode* GetWW3GM() const;
    AWW3CameraPawn* GetCamPawn() const;
    bool TraceCursorGround(FVector& OutPoint, AWW3Entity** OutEntity = nullptr) const;
    void UpdateCamera(float Dt);
    void UpdateGhost();
    void ClearSelection();
    void PruneSelection();
    void ApplySelection();

    // input handlers
    void OnZoomIn();
    void OnZoomOut();
    void OnLeftPressed();
    void OnLeftReleased();
    void OnRightPressed();
    void OnMiddlePressed();
    void OnMiddleReleased();
    void OnResetCameraYaw();
    void OnSlot1() { TriggerSlot(0); }
    void OnSlot2() { TriggerSlot(1); }
    void OnSlot3() { TriggerSlot(2); }
    void OnSlot4() { TriggerSlot(3); }
    void OnSlot5() { TriggerSlot(4); }
    void OnSlot6() { TriggerSlot(5); }
    void OnSlot7() { TriggerSlot(6); }
    void OnSlot8() { TriggerSlot(7); }
};
