#include "WW3CommandRouterSubsystem.h"
#include "WW3MassBattleSubsystem.h"
#include "Engine/World.h"

void UWW3CommandRouterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    ResetSession();
}

void UWW3CommandRouterSubsystem::Deinitialize()
{
    ResetSession();
    Super::Deinitialize();
}

void UWW3CommandRouterSubsystem::ResetSession()
{
    CursorMode = EWW3CommandCursorMode::Default;
    ClearSelection();
    for (int32 g = 0; g < NumControlGroups; ++g)
    {
        ControlGroups[g].Members.Reset();
    }
}

void UWW3CommandRouterSubsystem::ClearSelection()
{
    SelectedHandles.Reset();
    SelectedTypeKeys.Reset();
    DistinctSubgroups.Reset();
    ActiveSubgroupIdx = INDEX_NONE;
    ActiveSubgroupKey = NAME_None;
}

void UWW3CommandRouterSubsystem::SetSelection(const TArray<FWW3UnitHandle>& NewHandles, const TArray<FName>& TypeKeys)
{
    SelectedHandles.Reset();
    SelectedTypeKeys.Reset();

    const int32 Num = NewHandles.Num();
    SelectedHandles.Reserve(Num);
    SelectedTypeKeys.Reserve(Num);

    for (int32 i = 0; i < Num; ++i)
    {
        const FWW3UnitHandle& Handle = NewHandles[i];
        if (!Handle.IsValid())
        {
            continue;
        }
        if (SelectedHandles.Contains(Handle))
        {
            continue;
        }
        SelectedHandles.Add(Handle);
        SelectedTypeKeys.Add(TypeKeys.IsValidIndex(i) ? TypeKeys[i] : NAME_None);
    }

    RebuildSubgroups();
}

void UWW3CommandRouterSubsystem::AddToSelection(const FWW3UnitHandle& Handle, FName TypeKey)
{
    if (!Handle.IsValid())
    {
        return;
    }

    const int32 ExistingIdx = SelectedHandles.IndexOfByKey(Handle);
    if (ExistingIdx != INDEX_NONE)
    {
        if (!TypeKey.IsNone() && SelectedTypeKeys.IsValidIndex(ExistingIdx) && SelectedTypeKeys[ExistingIdx].IsNone())
        {
            SelectedTypeKeys[ExistingIdx] = TypeKey;
            RebuildSubgroups();
        }
        return;
    }

    SelectedHandles.Add(Handle);
    SelectedTypeKeys.Add(TypeKey);
    RebuildSubgroups();
}

void UWW3CommandRouterSubsystem::RebuildSubgroups()
{
    const FName PrevKey = ActiveSubgroupKey;
    DistinctSubgroups.Reset();

    for (int32 i = 0; i < SelectedTypeKeys.Num(); ++i)
    {
        const FName Key = SelectedTypeKeys[i];
        if (!Key.IsNone())
        {
            DistinctSubgroups.AddUnique(Key);
        }
    }

    if (DistinctSubgroups.IsEmpty())
    {
        ActiveSubgroupIdx = INDEX_NONE;
        ActiveSubgroupKey = NAME_None;
        return;
    }

    const int32 PreservedIdx = (!PrevKey.IsNone()) ? DistinctSubgroups.IndexOfByKey(PrevKey) : INDEX_NONE;
    if (PreservedIdx != INDEX_NONE)
    {
        ActiveSubgroupIdx = PreservedIdx;
        ActiveSubgroupKey = PrevKey;
    }
    else
    {
        ActiveSubgroupIdx = 0;
        ActiveSubgroupKey = DistinctSubgroups[0];
    }
}

FName UWW3CommandRouterSubsystem::CycleActiveSubgroup()
{
    if (DistinctSubgroups.IsEmpty())
    {
        RebuildSubgroups();
    }

    if (DistinctSubgroups.IsEmpty())
    {
        ActiveSubgroupIdx = INDEX_NONE;
        ActiveSubgroupKey = NAME_None;
        return NAME_None;
    }

    ActiveSubgroupIdx = (ActiveSubgroupIdx == INDEX_NONE)
        ? 0
        : ((ActiveSubgroupIdx + 1) % DistinctSubgroups.Num());
    ActiveSubgroupKey = DistinctSubgroups[ActiveSubgroupIdx];
    return ActiveSubgroupKey;
}

void UWW3CommandRouterSubsystem::GetHandlesInActiveSubgroup(TArray<FWW3UnitHandle>& OutHandles) const
{
    OutHandles.Reset();
    if (SelectedHandles.IsEmpty())
    {
        return;
    }

    if (ActiveSubgroupKey.IsNone())
    {
        OutHandles = SelectedHandles;
        return;
    }

    OutHandles.Reserve(SelectedHandles.Num());
    for (int32 i = 0; i < SelectedHandles.Num(); ++i)
    {
        if (SelectedTypeKeys.IsValidIndex(i) && SelectedTypeKeys[i] == ActiveSubgroupKey)
        {
            OutHandles.Add(SelectedHandles[i]);
        }
    }
}

void UWW3CommandRouterSubsystem::AssignControlGroup(int32 GroupIdx, bool bAppend)
{
    if (GroupIdx < 0 || GroupIdx >= NumControlGroups)
    {
        return;
    }

    FWW3ControlGroupData& Group = ControlGroups[GroupIdx];
    if (!bAppend)
    {
        Group.Members.Reset();
    }

    for (const FWW3UnitHandle& Handle : SelectedHandles)
    {
        if (Handle.IsValid())
        {
            Group.Members.AddUnique(Handle);
        }
    }
}

bool UWW3CommandRouterSubsystem::RecallControlGroup(int32 GroupIdx, TArray<FWW3UnitHandle>& OutMembers) const
{
    OutMembers.Reset();
    if (GroupIdx < 0 || GroupIdx >= NumControlGroups)
    {
        return false;
    }

    const TArray<FWW3UnitHandle>& Members = ControlGroups[GroupIdx].Members;
    OutMembers.Reserve(Members.Num());
    for (const FWW3UnitHandle& Handle : Members)
    {
        if (Handle.IsValid())
        {
            OutMembers.Add(Handle);
        }
    }
    return !OutMembers.IsEmpty();
}

int32 UWW3CommandRouterSubsystem::GetControlGroupCount(int32 GroupIdx) const
{
    if (GroupIdx < 0 || GroupIdx >= NumControlGroups)
    {
        return 0;
    }
    return ControlGroups[GroupIdx].Members.Num();
}

void UWW3CommandRouterSubsystem::PruneDeadHandle(uint32 DeterministicId)
{
    if (DeterministicId == 0)
    {
        return;
    }

    for (int32 g = 0; g < NumControlGroups; ++g)
    {
        ControlGroups[g].Members.RemoveAll([DeterministicId](const FWW3UnitHandle& H)
        {
            return H.DeterministicId == DeterministicId;
        });
    }

    bool bSelectionChanged = false;
    for (int32 i = SelectedHandles.Num() - 1; i >= 0; --i)
    {
        if (SelectedHandles[i].DeterministicId == DeterministicId)
        {
            SelectedHandles.RemoveAt(i, EAllowShrinking::No);
            if (SelectedTypeKeys.IsValidIndex(i))
            {
                SelectedTypeKeys.RemoveAt(i, EAllowShrinking::No);
            }
            bSelectionChanged = true;
        }
    }

    if (bSelectionChanged)
    {
        RebuildSubgroups();
    }
}

int32 UWW3CommandRouterSubsystem::DispatchMassOrder(
    int32 PlayerId,
    EWW3MassOrderType OrderType,
    const FVector& WorldPos,
    uint32 TargetDetId,
    bool bQueueWaypoint)
{
    UWorld* World = GetWorld();
    if (!World || SelectedHandles.IsEmpty())
    {
        return 0;
    }

    UWW3MassBattleSubsystem* MassSys = World->GetSubsystem<UWW3MassBattleSubsystem>();
    if (!MassSys)
    {
        return 0;
    }

    TArray<uint32> MassUnitIds;
    MassUnitIds.Reserve(SelectedHandles.Num());
    for (const FWW3UnitHandle& Handle : SelectedHandles)
    {
        if (Handle.IsValid() && Handle.Kind == EWW3SimEntityKind::MassUnit)
        {
            MassUnitIds.AddUnique(Handle.DeterministicId);
        }
    }

    if (MassUnitIds.IsEmpty())
    {
        return 0;
    }

    MassSys->IssueOrderToHandles(MassUnitIds, OrderType, WorldPos, TargetDetId, bQueueWaypoint, PlayerId);
    return MassUnitIds.Num();
}
