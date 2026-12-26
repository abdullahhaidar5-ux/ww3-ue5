#pragma once

#include "CoreMinimal.h"
#include "CommonActivatableWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "WW3RootMenuLayout.generated.h"

/**
 * Shallow CommonUI Activatable Screen Widget pushed onto UWW3RootMenuLayout's MenuStack / ModalStack (Wave 6).
 * Configures CommonUI InputMode cleanly without triggering LogUIActionRouter errors.
 */
UCLASS()
class WW3RTSUI_API UWW3CommonMenuScreen : public UCommonActivatableWidget
{
    GENERATED_BODY()

public:
    UWW3CommonMenuScreen(const FObjectInitializer& ObjectInitializer);

    void SetScreenTag(FName InTag) { ScreenTag = InTag; }
    FName GetScreenTag() const { return ScreenTag; }

    virtual TOptional<FUIInputConfig> GetDesiredInputConfig() const override;

protected:
    UPROPERTY(Transient) FName ScreenTag = NAME_None;
};

/**
 * Shallow CommonUI Root Layout hosting MenuStack + ModalStack (`UCommonActivatableWidgetStack`) (Wave 6 — North Star #6, P0-UI-01).
 * Tracks real CommonUI activatable stack depth (strictly <= 3) alongside UWW3CommonMenuWidget.
 */
UCLASS()
class WW3RTSUI_API UWW3RootMenuLayout : public UCommonActivatableWidget
{
    GENERATED_BODY()

public:
    UWW3RootMenuLayout(const FObjectInitializer& ObjectInitializer);

    /** Ensures MenuStack & ModalStack are constructed and pushes an activatable screen tag onto MenuStack. */
    UWW3CommonMenuScreen* PushMenuScreenTag(FName ScreenTag);
    void PopMenuScreenTag();
    void ClearMenuStack();
    int32 GetMenuStackDepth() const { return ActiveScreenStack.Num(); }

    UCommonActivatableWidgetStack* GetMenuStack() const { return MenuStack; }
    UCommonActivatableWidgetStack* GetModalStack() const { return ModalStack; }

protected:
    virtual void NativeOnInitialized() override;

    UPROPERTY(Transient) TObjectPtr<UCommonActivatableWidgetStack> MenuStack;
    UPROPERTY(Transient) TObjectPtr<UCommonActivatableWidgetStack> ModalStack;
    UPROPERTY(Transient) TArray<TObjectPtr<UWW3CommonMenuScreen>> ActiveScreenStack;
};
