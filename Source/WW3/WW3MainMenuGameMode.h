#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WW3MainMenuGameMode.generated.h"

/** Dedicated Main Menu GameMode (GM_MainMenu) for L_MainMenu:
 *  - Guarantees the game always boots cleanly into L_MainMenu, never straight into a live match
 *  - Loads 22 playable factions & 53 maps metadata for Battle Setup without spawning combat actors
 *  - Uses dedicated PC_MainMenu (AWW3MainMenuPlayerController) with pure CommonUI menu stack. */
UCLASS()
class WW3_API AWW3MainMenuGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AWW3MainMenuGameMode();
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void BeginPlay() override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Menu")
    TArray<FName> FactionKeys;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Menu")
    TArray<FString> FactionDisplayNames;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Menu")
    TArray<FString> MapNames;

private:
    void LoadMenuCatalogFromManifest();
};
