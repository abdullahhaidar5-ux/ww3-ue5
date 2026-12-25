#include "WW3MainMenuGameMode.h"
#include "WW3MainMenuPlayerController.h"
#include "WW3.h"
#include "WW3FX.h"
#include "WW3AudioSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

AWW3MainMenuGameMode::AWW3MainMenuGameMode()
{
    PrimaryActorTick.bCanEverTick = false;
    PlayerControllerClass = AWW3MainMenuPlayerController::StaticClass();
    HUDClass = nullptr; // Pure CommonUI single-root menu stack; zero legacy HUD overlap
    DefaultPawnClass = AWW3CameraPawn::StaticClass();
}

void AWW3MainMenuGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    LoadMenuCatalogFromManifest();
}

void AWW3MainMenuGameMode::BeginPlay()
{
    Super::BeginPlay();

    if (GEngine)
    {
        GEngine->bEnableOnScreenDebugMessages = false;
    }

    if (UWorld* W = GetWorld())
    {
        if (UWW3AudioSubsystem* Aud = W->GetSubsystem<UWW3AudioSubsystem>())
        {
            Aud->TickAudio(0.016f, true, 0, false);
        }
    }

    UE_LOG(LogTemp, Display, TEXT("WW3_BOOT_TO_MAIN_MENU: Map=L_MainMenu GameMode=AWW3MainMenuGameMode Factions=%d Maps=%d"),
        FactionKeys.Num(), MapNames.Num());
}

void AWW3MainMenuGameMode::LoadMenuCatalogFromManifest()
{
    FactionKeys.Reset();
    FactionDisplayNames.Reset();
    MapNames.Reset();

    TArray<FString> Candidates = {
        FPaths::Combine(FPaths::ProjectContentDir(), TEXT("Data/ww3_spec_manifest.json")),
        FPaths::Combine(FPaths::ProjectContentDir(), TEXT("ww3_spec_manifest.json")),
        TEXT("C:/WW3_Build/_Staging/ww3_spec_manifest.json")
    };

    FString JsonText;
    for (const FString& Path : Candidates)
    {
        if (FFileHelper::LoadFileToString(JsonText, *Path))
        {
            break;
        }
    }

    if (!JsonText.IsEmpty())
    {
        TSharedPtr<FJsonObject> Root;
        const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
        if (FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
        {
            const TArray<TSharedPtr<FJsonValue>>* FacArr = nullptr;
            if (Root->TryGetArrayField(TEXT("factions"), FacArr) && FacArr)
            {
                for (const TSharedPtr<FJsonValue>& V : *FacArr)
                {
                    if (const TSharedPtr<FJsonObject> FO = V->AsObject())
                    {
                        FString Key, Name;
                        FO->TryGetStringField(TEXT("key"), Key);
                        FO->TryGetStringField(TEXT("name"), Name);
                        if (!Key.IsEmpty())
                        {
                            FactionKeys.Add(FName(*Key));
                            FactionDisplayNames.Add(FString::Printf(TEXT("[%s] %s"), *Key, Name.IsEmpty() ? *Key : *Name));
                        }
                    }
                }
            }

            const TArray<TSharedPtr<FJsonValue>>* MapArr = nullptr;
            if (Root->TryGetArrayField(TEXT("maps"), MapArr) && MapArr)
            {
                for (const TSharedPtr<FJsonValue>& V : *MapArr)
                {
                    if (const TSharedPtr<FJsonObject> MO = V->AsObject())
                    {
                        FString Name, Id;
                        MO->TryGetStringField(TEXT("name"), Name);
                        MO->TryGetStringField(TEXT("id"), Id);
                        MapNames.Add(Name.IsEmpty() ? Id : Name);
                    }
                }
            }
        }
    }

    if (FactionKeys.IsEmpty())
    {
        FactionKeys = { TEXT("IR"), TEXT("US") };
        FactionDisplayNames = { TEXT("[IR] Iran"), TEXT("[US] United States") };
    }
    if (MapNames.IsEmpty())
    {
        MapNames = { TEXT("Straits of Thunder") };
    }
}
