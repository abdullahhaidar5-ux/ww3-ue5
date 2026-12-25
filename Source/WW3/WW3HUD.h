#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "WW3HUD.generated.h"

/** Renders selection marquee box, faction/Funds/Power/weather/superweapon HUD readouts,
 *  bottom command bar, and floating HP + morale bars above active units and buildings. */
UCLASS()
class WW3_API AWW3HUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;

private:
    void DrawTopBar();
    void DrawBottomCommandBar();
    void DrawUnitBars();
    void DrawMarqueeAndMarkers();
    void DrawShadowText(const FString& Text, float X, float Y, const FLinearColor& Color, float Scale = 1.f);
};
