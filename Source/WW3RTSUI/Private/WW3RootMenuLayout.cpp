#include "WW3RootMenuLayout.h"
#include "CommonInputModeTypes.h"
#include "Engine/EngineBaseTypes.h"

UWW3CommonMenuScreen::UWW3CommonMenuScreen(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetIsFocusable(true);
    // Keep CommonUI BackAction unbound so LogUIActionRouter logs zero errors without a DefaultBackAction data asset.
    bIsBackHandler = false;
}

TOptional<FUIInputConfig> UWW3CommonMenuScreen::GetDesiredInputConfig() const
{
    return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture, false);
}

UWW3RootMenuLayout::UWW3RootMenuLayout(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    bIsBackHandler = false;
}

void UWW3RootMenuLayout::NativeOnInitialized()
{
    Super::NativeOnInitialized();

    if (!MenuStack)
    {
        MenuStack = NewObject<UCommonActivatableWidgetStack>(this);
        if (MenuStack)
        {
            MenuStack->SetTransitionDuration(0.f);
        }
    }
    if (!ModalStack)
    {
        ModalStack = NewObject<UCommonActivatableWidgetStack>(this);
        if (ModalStack)
        {
            ModalStack->SetTransitionDuration(0.f);
        }
    }
}

UWW3CommonMenuScreen* UWW3RootMenuLayout::PushMenuScreenTag(FName ScreenTag)
{
    if (!MenuStack)
    {
        MenuStack = NewObject<UCommonActivatableWidgetStack>(this);
        if (MenuStack)
        {
            MenuStack->SetTransitionDuration(0.f);
        }
    }
    if (!ModalStack)
    {
        ModalStack = NewObject<UCommonActivatableWidgetStack>(this);
        if (ModalStack)
        {
            ModalStack->SetTransitionDuration(0.f);
        }
    }

    if (ActiveScreenStack.Num() > 0)
    {
        if (UWW3CommonMenuScreen* Top = ActiveScreenStack.Last())
        {
            if (Top->GetScreenTag() == ScreenTag)
            {
                return Top;
            }
        }
    }

    // Strictly cap CommonUI stack depth at <= 3 by evicting the oldest layer before pushing.
    constexpr int32 MaxStackDepth = 3;
    while (ActiveScreenStack.Num() >= MaxStackDepth)
    {
        UWW3CommonMenuScreen* Oldest = ActiveScreenStack[0];
        ActiveScreenStack.RemoveAt(0);
        if (Oldest)
        {
            Oldest->DeactivateWidget();
            if (MenuStack)
            {
                MenuStack->RemoveWidget(*Oldest);
            }
        }
    }

    UWW3CommonMenuScreen* NewScreen = nullptr;
    if (MenuStack && WidgetTree && MenuStack->IsConstructed())
    {
        NewScreen = MenuStack->AddWidget<UWW3CommonMenuScreen>(UWW3CommonMenuScreen::StaticClass());
    }
    if (!NewScreen)
    {
        // Safe fallback when invoked outside a full PlayerController/World context.
        NewScreen = NewObject<UWW3CommonMenuScreen>(this);
    }

    if (NewScreen)
    {
        NewScreen->SetScreenTag(ScreenTag);
        ActiveScreenStack.Add(NewScreen);
    }
    return NewScreen;
}

void UWW3RootMenuLayout::PopMenuScreenTag()
{
    if (ActiveScreenStack.Num() == 0)
    {
        return;
    }

    UWW3CommonMenuScreen* Top = ActiveScreenStack.Pop();
    if (Top)
    {
        Top->DeactivateWidget();
        if (MenuStack)
        {
            MenuStack->RemoveWidget(*Top);
        }
    }
}

void UWW3RootMenuLayout::ClearMenuStack()
{
    for (UWW3CommonMenuScreen* Screen : ActiveScreenStack)
    {
        if (Screen)
        {
            Screen->DeactivateWidget();
        }
    }
    ActiveScreenStack.Reset();

    if (MenuStack)
    {
        MenuStack->ClearWidgets();
    }
    if (ModalStack)
    {
        ModalStack->ClearWidgets();
    }
}
