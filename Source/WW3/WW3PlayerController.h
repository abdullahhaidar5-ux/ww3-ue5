#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "WW3PlayerController.generated.h"

class AWW3Entity;
class AWW3GameMode;
class AWW3CameraPawn;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UInputMappingContext;
class UInputAction;

UENUM(BlueprintType)
enum class EWW3CommandMode : uint8
{
    Normal,
    PlaceBuilding,
    TargetSuperweapon,
    TargetGeneralPower
};

/** CoH3 / WW3 RTS PlayerController:
 *  - WASD pan, Q/Shift+Q/MMB 360 rotate, Home north-up, smooth zoom with CoH3 pitch curve
 *  - Click, double-click (select type on screen), Shift-add, box-select, Ctrl+A (excludes dugouts)
 *  - Right-click Tactix formation orders (Wedge/Box/Right-Drag Line), Attack-Move (F), Dig-In (I),
 *    Leader Ability (E), General Power (G), Superweapon (U), Supply Overlay (L), Minimap click/order. */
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
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float PanSpeed = 4400.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float EdgePanMargin = 18.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float ZoomStep = 650.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MinArmLength = 1200.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MaxArmLength = 12500.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float YawRotateSpeed = 95.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MouseYawSensitivity = 0.35f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MinDragDist = 8.f;

    // ---- live state read by HUD
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 PlayerTeam = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bIsBoxSelecting = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector2D BoxStart = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector2D BoxCurrent = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bRightDraggingLine = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector RightDragStartWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector RightDragEndWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bShowSupplyOverlay = false;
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

    // ---- public command API
    void BeginBuildPlacement(FName BuildingKey);
    void BeginSuperweaponTargeting();
    void BeginGeneralPowerTargeting();
    void ActivateLeaderAbility();
    void OrderSelectedDigIn();
    void ToggleSupplyOverlay();
    void ToggleMainMenu();
    void CancelCommandMode();
    void TriggerSlot(int32 SlotIndex);
    void JumpCameraToHQ();
    void JumpCameraToWorld(const FVector& WorldPos);
    void StopSelectedUnits();
    void RetreatSelectedUnits();
    void JumpToLastAlert();
    void AddCameraShake(float Intensity);
    void ShowNotice(const FString& Msg, float Duration = 3.f);
    void ResetCameraNorth();
    void SelectAllCombatUnits();

    float GetCurrentArmLength() const { return DesiredArmLength; }
    float GetCameraYaw() const { return CameraYaw; }
    AWW3Entity* GetPrimarySelectedEntity() const;
    FVector GetCameraFocusWorld() const;
    TArray<FName> GetDozerBuildPalette() const;
    AWW3Entity* GetPrimarySelectedBuilding() const;
    AWW3Entity* FindBestDozer() const;

private:
    float DesiredArmLength = 4600.f;
    float CameraYaw = 0.f;
    float ShakeTrauma = 0.f;
    float MenuOrbitAngle = 0.f;
    bool bRotatingCamera = false;
    FName LastGhostBuildingKey;

    // Automated live playtest commander (only active with -WW3Playtest CLI flag)
    bool bAutoPlaytest = false;
    int32 PlaytestStage = 0;
    float PlaytestTimer = 0.f;
    float PlaytestFrameSum = 0.f;
    int32 PlaytestFrames = 0;
    FString PlaytestLog;
    void TickAutoPlaytest(float Dt);
    FVector2D RotateAnchor = FVector2D::ZeroVector;
    double LastLeftClickTime = 0.0;
    TWeakObjectPtr<AWW3Entity> LastClickedEntity;

    UPROPERTY() TObjectPtr<AActor> GhostActor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GhostMesh;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> GhostMID;

    // UE 5.8 Enhanced Input programmatic mapping context & actions (1:1 browser controls)
    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> RTSInputContext;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ZoomIn;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ZoomOut;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_ResetNorth;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_JumpHQ;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Stop;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_DigIn;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_LeaderAbility;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_GeneralPower;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_SupplyOverlay;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_Superweapon;
    UPROPERTY(Transient) TObjectPtr<UInputAction> IA_PauseMenu;
    void InitEnhancedInputMappings();

    AWW3GameMode* GetWW3GM() const;
    AWW3CameraPawn* GetCamPawn() const;
    bool TraceCursorGround(FVector& OutPoint, AWW3Entity** OutEntity = nullptr) const;
    void UpdateCamera(float Dt);
    void UpdateGhost();
    void ClearSelection();
    void PruneSelection();
    void ApplySelection();
    void IssueMoveOrAttackAt(const FVector& Pt, AWW3Entity* HitEnt, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd);

    // input handlers
    void OnZoomIn();
    void OnZoomOut();
    void OnLeftPressed();
    void OnLeftReleased();
    void OnRightPressed();
    void OnRightReleased();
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
