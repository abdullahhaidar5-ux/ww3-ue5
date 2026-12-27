#pragma once

#include "CoreMinimal.h"
#include "CommonUserWidget.h"
#include "Styling/SlateTypes.h"
#include "WW3TestRangePanelWidget.generated.h"

class SScrollBox;
class SVerticalBox;
class SEditableTextBox;

/** Category grouping for the Test Range spawn roster (matches live ww3rts.pages.dev panel). */
UENUM(BlueprintType)
enum class EWW3TestRangeCategory : uint8
{
    SuperHeavy = 0,
    Infantry   = 1,
    Armor      = 2,
    Air        = 3,
    Naval      = 4,
    Buildings  = 5
};

/** Single spawnable unit or building entry in the Test Range roster. */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3TestRangeSpawnItem
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    FName Key = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    FString DisplayName;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 Cost = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    EWW3TestRangeCategory Category = EWW3TestRangeCategory::Infantry;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bIsBuilding = false;

    bool operator==(const FWW3TestRangeSpawnItem& Other) const
    {
        return Key == Other.Key
            && DisplayName == Other.DisplayName
            && Cost == Other.Cost
            && Category == Other.Category
            && bIsBuilding == Other.bIsBuilding;
    }

    bool operator!=(const FWW3TestRangeSpawnItem& Other) const
    {
        return !(*this == Other);
    }
};

/** Live state snapshot synchronized into UWW3TestRangePanelWidget via SyncState(). */
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3TestRangePanelState
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 BlueCount = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 RedCount = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    FString BlueNationName = TEXT("Blue");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    FString RedNationName = TEXT("Red");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 SpawnSide = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 BatchQty = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bClickMap = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    FName PendingSpawnKey = TEXT("tank");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bPendingIsBuilding = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bSettingBluePin = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bSettingRedPin = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 AIMode = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bInvincible = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bInfAmmo = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bInstBuild = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bRideMissile = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bPaused = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    float SpeedScale = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    int32 ActiveWeatherIdx = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    bool bHasWater = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|TestRange")
    TArray<FWW3TestRangeSpawnItem> Roster;
};

DECLARE_DELEGATE_FourParams(FOnWW3TestRangeSpawnRequested, FName /*Key*/, int32 /*Side*/, int32 /*Qty*/, bool /*bIsBuilding*/);
DECLARE_DELEGATE_ThreeParams(FOnWW3TestRangeSelectSpawnItem, FName /*Key*/, int32 /*Side*/, bool /*bIsBuilding*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeSpawnSideChanged, int32 /*NewSide*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeToggleClickMap, bool /*bEnabled*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeSetSpawnPinMode, int32 /*Side*/);
DECLARE_DELEGATE(FOnWW3TestRangeSendWave);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeClearSide, int32 /*Side*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeSetAIMode, int32 /*AIMode*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeToggleGodFlag, FName /*FlagName*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeGodAction, FName /*ActionName*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeSetTimeScale, float /*Scale*/);
DECLARE_DELEGATE_OneParam(FOnWW3TestRangeSetWeatherPreset, int32 /*PresetIdx*/);

/**
 * CommonUI Test Range top-right collapsible command panel (1:1 ww3rts.pages.dev parity).
 * Inherits UCommonUserWidget with non-consuming hit-testing outside interactive controls
 * so it never steals RTS mouse/keyboard input from the battlefield unless hovering a button
 * or typing in the search box.
 */
UCLASS()
class WW3RTSUI_API UWW3TestRangePanelWidget : public UCommonUserWidget
{
    GENERATED_BODY()

public:
    UWW3TestRangePanelWidget(const FObjectInitializer& ObjectInitializer);

    FOnWW3TestRangeSpawnRequested OnSpawnRequested;
    FOnWW3TestRangeSelectSpawnItem OnSelectSpawnItem;
    FOnWW3TestRangeSpawnSideChanged OnSpawnSideChanged;
    FOnWW3TestRangeToggleClickMap OnToggleClickMap;
    FOnWW3TestRangeSetSpawnPinMode OnSetSpawnPinMode;
    FOnWW3TestRangeSendWave OnSendWave;
    FOnWW3TestRangeClearSide OnClearSide;
    FOnWW3TestRangeSetAIMode OnSetAIMode;
    FOnWW3TestRangeToggleGodFlag OnToggleGodFlag;
    FOnWW3TestRangeGodAction OnGodAction;
    FOnWW3TestRangeSetTimeScale OnSetTimeScale;
    FOnWW3TestRangeSetWeatherPreset OnSetWeatherPreset;

    /** Smoothly updates counters and active highlights without resetting search focus or scroll offset. */
    void SyncState(const FWW3TestRangePanelState& InState);
    const FWW3TestRangePanelState& GetState() const { return State; }

    void SetCollapsed(bool bInCollapsed);
    bool IsCollapsed() const { return bCollapsed; }

    void SetActiveTab(int32 InTabIndex);
    int32 GetActiveTab() const { return ActiveTabIdx; }

    FName GetSelectedSpawnKey() const { return SelectedSpawnKey; }
    bool IsSelectedSpawnBuilding() const { return bSelectedSpawnIsBuilding; }

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;

private:
    FWW3TestRangePanelState State;
    int32 ActiveTabIdx = 0; // 0=SPAWN, 1=ENEMY AI, 2=GOD MODE
    bool bCollapsed = false;
    bool bWeatherExpanded = false;
    FString SearchQuery;
    FName SelectedSpawnKey = NAME_None;
    bool bSelectedSpawnIsBuilding = false;

    TSharedPtr<SEditableTextBox> SearchTextBox;
    TSharedPtr<SScrollBox> RosterScrollBox;
    TSharedPtr<SVerticalBox> RosterListBox;

    FButtonStyle BaseBtnStyle;
    FButtonStyle PrimaryBtnStyle;
    FButtonStyle DangerBtnStyle;
    FEditableTextBoxStyle SearchBoxStyle;
    bool bStylesInitialized = false;

    void InitStyles();
    void RebuildRosterList();
    const FWW3TestRangeSpawnItem* FindSelectedItem() const;

    TSharedRef<SWidget> BuildHeaderSection();
    TSharedRef<SWidget> BuildSpawnTab();
    TSharedRef<SWidget> BuildEnemyAITab();
    TSharedRef<SWidget> BuildGodModeTab();

    TSharedRef<SWidget> MakeReactiveButton(
        TAttribute<FText> LabelAttr,
        TAttribute<bool> ActiveAttr,
        FLinearColor ActiveBorderCol,
        FLinearColor ActiveFillCol,
        FOnClicked OnClicked,
        int32 FontPt = 11,
        FMargin ContentPad = FMargin(6.f, 4.f),
        bool bDangerBase = false);

    static FString GetCategoryLabel(EWW3TestRangeCategory Category);
    static FString GetAIModeShortLabel(int32 AIMode);
    static FString GetAIModeDisplayLabel(int32 AIMode);
    static FLinearColor GetAIModeColor(int32 AIMode);
};
