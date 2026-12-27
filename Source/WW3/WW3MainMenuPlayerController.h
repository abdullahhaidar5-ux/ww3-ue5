#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "WW3BuildChannel.h"
#include "WW3MainMenuPlayerController.generated.h"

class UWW3CommonMenuWidget;

/** Dedicated Main Menu PlayerController (PC_MainMenu) for L_MainMenu:
 *  - Visible mouse cursor, UI-focused input mode (never traps input)
 *  - Mounts single-root CommonUI UWW3CommonMenuWidget stack
 *  - Handles Escape back-navigation and clean travel to WW3_Main via UWW3GameInstance. */
UCLASS()
class WW3_API AWW3MainMenuPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    AWW3MainMenuPlayerController();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupInputComponent() override;

    UWW3CommonMenuWidget* GetMainMenuWidget() const { return MainMenuWidget; }

private:
    UPROPERTY(Transient)
    TObjectPtr<UWW3CommonMenuWidget> MainMenuWidget = nullptr;

    float DioramaOrbitDeg = 18.f;
    float DioramaTimeSec = 0.f;
    bool bHasAuthoredVista = false;
    FVector VistaFocusBase = FVector(-14600.f, 400.f, 460.f);
    float VistaBaseYawDeg = -38.f;

#if WW3_CHANNEL < 2
    FString PendingSnapMenuPath;
    int32 SnapMenuCountdownFrames = 0;
    bool bSnapMenuRequested = false;
#endif

    void HandleEscapePressed();
};
