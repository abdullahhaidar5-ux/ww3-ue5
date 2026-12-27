#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "WW3Types.h"
#include "WW3CommandRouterSubsystem.h"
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
    TargetGeneralPower,
    TargetAirborneDrop,
    TargetAreaRepair,
    TargetBunkerBuster,
    TargetNationPower,
    TargetBlocSignature,
    TargetGuardArea,
    TargetUnitSpecial,
    TargetAttackMove,
    TargetForceFire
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
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MinArmLength = 650.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float DefaultArmLength = 5400.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float MaxArmLength = 12000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float LowPitchDeg = -20.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float DefaultPitchDeg = -47.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Camera") float HighPitchDeg = -58.f;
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
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bGeneralsView = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bPhotoMode = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 PhotoFilterIndex = 0; // 0=Natural, 1=Warm Desert, 2=Cold Steel, 3=High Contrast
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") EWW3VisionMode VisionMode = EWW3VisionMode::Normal;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bShowDoctrinePanel = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bShowAutoBuildPanel = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bShowEncyclopediaPanel = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bShowMedalsProfilePanel = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 EncyCategory = 0; // 0=All,1=Inf,2=Veh,3=Air,4=Nav,5=Bld
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 EncyFactionIdx = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") int32 EncyItemIdx = 0;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bDrawingMapLine = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector DrawLineStartWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bMatchPaused = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bRidingMissile = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float ManualPitchOffset = 0.f;
    UPROPERTY() TArray<TWeakObjectPtr<AWW3Entity>> Selected;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") EWW3CommandMode CommandMode = EWW3CommandMode::Normal;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FName PendingBuildingKey;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector CursorWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bPlacementValid = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float BuildGhostYawDeg = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FString PlacementFailReason;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FVector LastOrderWorld = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float OrderMarkerTimer = 0.f;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bLastOrderAttack = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") bool bLastOrderMoveOnly = false;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") FString StatusMessage;
    UPROPERTY(BlueprintReadOnly, Category = "WW3|State") float StatusMessageTimer = 0.f;

    // ---- public command API
    void BeginBuildPlacement(FName BuildingKey);
    void BeginSuperweaponTargeting();
    void BeginGeneralPowerTargeting();
    void BeginAirborneTargeting();
    void BeginAreaRepairTargeting();
    void BeginBunkerBusterTargeting();
    void BeginNationPowerTargeting();
    void BeginBlocSignatureTargeting();
    void BeginGuardAreaTargeting();
    void BeginUnitSpecialTargeting();
    void BeginAttackMoveTargeting();
    void BeginForceFireTargeting();
    void RotateBuildGhost(float DeltaYawDeg = 45.f);
    void CycleActiveSubgroup();
    void SetControlProfile(EWW3ControlProfile NewProfile);
    void ToggleControlProfile();
    int32 GetActiveMouseScheme() const;
    UWW3CommandRouterSubsystem* GetCommandRouter() const;
    void SyncSelectionToRouter();
    void SetSelectedSpyJob(EWW3SpyJob NewJob);
    void UnloadSelectedContainer();
    void ActivateLeaderAbility();
    void OrderSelectedDigIn();
    void OrderSelectedPopSmoke();
    void SetSelectedStance(EWW3TacticalStance NewStance);
    void DeployRevetmentAtSelection(EWW3RevetmentKind Kind);
    void BuyKitForSelected(EWW3VehicleKit Kit);
    void BuyRoofTurretForSelected(EWW3RoofTurret Turret);
    void SellSelectedBuilding();
    void ToggleRepairSelectedBuilding();
    void CancelLastQueueOnSelected();
    void SelectAllSameTypeOnScreen();
    void JumpCameraToIdleDozer();
    void ToggleSupplyOverlay();
    void ToggleGeneralsView();
    void CycleVisionMode();
    void TogglePhotoMode();
    void CyclePhotoFilter();
    void TakePhotoCapture();
    void ToggleDoctrinePanel();
    void ToggleAutoBuildPanel();
    void ToggleEncyclopediaPanel();
    void ToggleMedalsProfilePanel();
    void ToggleMapEditor();
    void QuickSaveBattle();
    void QuickLoadBattle();
    void DeleteSelectedInTestRange();
    void SwitchCommandSide();
    void SetCommandSide(int32 NewTeam);
    void ToggleStageFreeze();
    void ClearSelection();
    void PingAttackAtCursor();
    void PingDefendAtCursor();
    void PingMoveAtCursor();
    void ToggleDrawLineMode();
    void ClearMapDrawings();
    void ToggleMatchPause();
    void ExitRideMissile();
    void ToggleMainMenu();
    void CancelCommandMode();
    void TriggerSlot(int32 SlotIndex);
    void HandleNumberKey(int32 Num0To9);
    void JumpCameraToHQ();
    void JumpCameraToWorld(const FVector& WorldPos);
    void StopSelectedUnits();
    void ScatterSelectedUnits();
    void RetreatSelectedUnits();
    void JumpToLastAlert();
    void AddCameraShake(float Intensity);
    void TriggerTacticalCameraShake(const FVector& WorldImpactPos, float Intensity);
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
    float DesiredArmLength = 5400.f;
    float SavedArmLengthBeforeGenView = 5400.f;
    float CameraYaw = 0.f;
    float LastRideCamYaw = 0.f;
    float ShakeTrauma = 0.f;
    float TacticalShakeTimer = 0.f;
    float TacticalShakeDuration = 0.35f;
    float TacticalShakeAmplitude = 0.f;
    float TacticalShakePhase = 0.f;
    float MenuOrbitAngle = 0.f;
    bool bRotatingCamera = false;
    bool bPanningWithMouse = false;
    bool bRightPanning = false;
    FVector2D PanAnchor = FVector2D::ZeroVector;
    FName LastGhostBuildingKey;
    double LastGroupPressTime[10] = { 0 };
    double LastSellPressTime = 0.0;
    TWeakObjectPtr<AWW3Entity> LastSellTarget;
    double LastMassClickTime = 0.0;
    FVector LastMassClickWorld = FVector::ZeroVector;
    double LastGroundRightClickTime = 0.0;
    FVector LastGroundRightClickWorld = FVector::ZeroVector;
    double LastGuardKeyTime = 0.0;
    double LastStopKeyTime = 0.0;
    FVector2D RightPanStartPos = FVector2D::ZeroVector;
    void ApplyVisionAndPhotoPostProcess();

    // Automated live playtest commander (only active with -WW3Playtest CLI flag)
    bool bAutoPlaytest = false;
    int32 PlaytestStage = 0;
    float PlaytestTimer = 0.f;
    float PlaytestFrameSum = 0.f;
    int32 PlaytestFrames = 0;
    FString PlaytestLog;
    void TickAutoPlaytest(float Dt);

    // Automated live DX12 All-22-Faction & World-Maps Audit Modes (-WW3AuditAllFactions, -WW3AuditWorldMaps, -WW3AuditExit)
    bool bAuditAllFactions = false;
    bool bAuditWorldMaps = false;
    bool bAuditExitOnDone = false;
    bool bAuditResApplied = false;
    bool bAuditSkyShowcaseDone = false;
    int32 AuditSkySubStage = 0;
    int32 AuditIndex = 0;
    int32 AuditSubStage = 0; // 0=Setup, 1=RunCombat/Wait, 2=WaitShotFlush
    float AuditTimer = 0.f;
    float AuditFrameSum = 0.f;
    int32 AuditFrames = 0;
    TArray<FString> AuditFactionJsonEntries;
    TArray<FString> AuditMapJsonEntries;
    void TickAuditAllFactions(float Dt);
    void TickAuditWorldMaps(float Dt);
    void FinalizeAuditAndMaybeExit(bool bFinishedFactions);

    // Automated live DX12 Wave 3/5/6 Realism, Silo Launch, Leaders & Real-World Map visual showcase
    bool bShowcaseRealism = false;
    FString ShowcaseMapPrefix;
    int32 ShowcaseRealismStage = 0;
    float ShowcaseRealismTimer = 0.f;
    TArray<TWeakObjectPtr<AWW3Entity>> ShowcaseDrones;
    TWeakObjectPtr<AWW3Entity> ShowcaseEnemyTarget;
    void TickShowcaseRealism(float Dt);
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
    bool TraceCursorGround(FVector& OutPoint, AWW3Entity** OutEntity = nullptr, AActor** OutActor = nullptr) const;
    void UpdateCamera(float Dt);
    void UpdateGhost();
    void PruneSelection();
    void ApplySelection();
    bool IsShiftDown() const;
    bool IsCtrlDown() const;
    bool IsAltDown() const;
    bool HasAnySelectedMobileUnits() const;
    void CollectSelectedMassIds(TArray<uint32>& OutMassIds) const;
    void UpdateCursorModeSync();
    bool TryConfirmActiveCommandModeAt(const FVector& Pt, AWW3Entity* HitEnt, bool bQueueWaypoint, bool bFromMinimap = false);
    void IssueForceFireAt(const FVector& Pt, AWW3Entity* HitEnt = nullptr, bool bQueueWaypoint = false);
    void IssueMoveOrAttackAt(const FVector& Pt, AWW3Entity* HitEnt, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd, bool bForceAttackMove = false, bool bQueueWaypoint = false, AActor* HitActor = nullptr, bool bForceMoveOnly = false);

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
    void OnTabPressed();
    void OnKeyAPressed();
    void OnKeySPressed();
    void OnKeyXPressed();
    void OnKeyRPressed();
    void OnNum0() { HandleNumberKey(0); }
    void OnNum1() { HandleNumberKey(1); }
    void OnNum2() { HandleNumberKey(2); }
    void OnNum3() { HandleNumberKey(3); }
    void OnNum4() { HandleNumberKey(4); }
    void OnNum5() { HandleNumberKey(5); }
    void OnNum6() { HandleNumberKey(6); }
    void OnNum7() { HandleNumberKey(7); }
    void OnNum8() { HandleNumberKey(8); }
    void OnNum9() { HandleNumberKey(9); }
};
