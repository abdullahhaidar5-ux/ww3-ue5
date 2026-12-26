#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3CoreTypes.h"
#include "WW3MassFragments.h"
#include "WW3CommandRouterSubsystem.generated.h"

/** Active Zero Hour tactical cursor mode. */
UENUM(BlueprintType)
enum class EWW3CommandCursorMode : uint8
{
    Default        = 0,
    AttackMove     = 1, // A-click / F-click red crosshair
    ForceFire      = 2, // Ctrl+Click ground bombard crosshair
    Guard          = 3, // G-click defend zone
    PlaceBuilding  = 4,
    PowerTarget    = 5,
    WaypointAppend = 6
};

/** Selectable RTS control profile (reconciles Zero Hour classic and WW3 Modern WASD). */
UENUM(BlueprintType)
enum class EWW3ControlProfile : uint8
{
    ZeroHourClassic = 0, // A=Attack-Move, S=Stop, G=Guard, Arrow/Edge/RMB-drag camera, LMB confirm / RMB cancel
    ModernWASD      = 1  // WASD camera, F=Attack-Move, X=Stop, G=Guard, Shift/Alt=Waypoints
};

/** Unified waypoint entry shared across AWW3Entity and Mass units. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3UnifiedWaypoint
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly) EWW3MassOrderType OrderType = EWW3MassOrderType::Move;
    UPROPERTY(BlueprintReadOnly) FVector WorldPos = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly) uint32 TargetDeterministicId = 0;
};

/** Unified 0..9 control group storing BOTH Mass unit handles and Actor entity IDs. */
USTRUCT()
struct FWW3ControlGroupData
{
    GENERATED_BODY()

    TArray<FWW3UnitHandle> Members;
};

/**
 * Unified Command & Selection Router Subsystem (Wave 3 — North Star #1).
 * Bridges Mass ECS mobile units and AWW3Entity structures under FWW3UnitHandle:
 * - Unified 0..9 Control Groups (Ctrl+0..9 assign, Shift+0..9 append, 0..9 recall)
 * - Tab Sub-Group cycling across mixed selections
 * - Selectable Zero Hour Classic / Modern WASD control profiles & MouseScheme
 * - Multi-waypoint Shift/Alt order queueing, Attack-Move, Force-Fire, Stop, Guard
 */
UCLASS()
class WW3RTSCORE_API UWW3CommandRouterSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 NumControlGroups = 10; // 0..9

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    void ResetSession();

    // Control profile & cursor mode
    void SetControlProfile(EWW3ControlProfile InProfile) { ActiveProfile = InProfile; }
    EWW3ControlProfile GetControlProfile() const { return ActiveProfile; }

    void SetCursorMode(EWW3CommandCursorMode InMode) { CursorMode = InMode; }
    EWW3CommandCursorMode GetCursorMode() const { return CursorMode; }
    void ClearCursorMode() { CursorMode = EWW3CommandCursorMode::Default; }

    // Unified selection registry (tracks both Mass & Structure FWW3UnitHandles + type keys for Tab cycling)
    void ClearSelection();
    void SetSelection(const TArray<FWW3UnitHandle>& NewHandles, const TArray<FName>& TypeKeys);
    void AddToSelection(const FWW3UnitHandle& Handle, FName TypeKey);
    const TArray<FWW3UnitHandle>& GetSelectedHandles() const { return SelectedHandles; }
    int32 GetSelectedCount() const { return SelectedHandles.Num(); }

    /** Cycles active subgroup type (Tab key) across distinct TypeKeys in current selection. */
    FName CycleActiveSubgroup();
    FName GetActiveSubgroupKey() const { return ActiveSubgroupKey; }
    int32 GetDistinctSubgroupCount() const { return DistinctSubgroups.Num(); }
    void GetHandlesInActiveSubgroup(TArray<FWW3UnitHandle>& OutHandles) const;

    // Control Groups 0..9 (independent of building production hotkeys)
    void AssignControlGroup(int32 GroupIdx, bool bAppend);
    bool RecallControlGroup(int32 GroupIdx, TArray<FWW3UnitHandle>& OutMembers) const;
    int32 GetControlGroupCount(int32 GroupIdx) const;
    void PruneDeadHandle(uint32 DeterministicId);

    /** Dispatches a unified tactical order to Mass entities via UWW3LockstepSubsystem (returns count issued). */
    int32 DispatchMassOrder(int32 PlayerId, EWW3MassOrderType OrderType, const FVector& WorldPos,
                            uint32 TargetDetId = 0, bool bQueueWaypoint = false);

private:
    EWW3ControlProfile ActiveProfile = EWW3ControlProfile::ModernWASD;
    EWW3CommandCursorMode CursorMode = EWW3CommandCursorMode::Default;

    TArray<FWW3UnitHandle> SelectedHandles;
    TArray<FName> SelectedTypeKeys;
    TArray<FName> DistinctSubgroups;
    int32 ActiveSubgroupIdx = INDEX_NONE;
    FName ActiveSubgroupKey = NAME_None;

    FWW3ControlGroupData ControlGroups[NumControlGroups];

    void RebuildSubgroups();
};
