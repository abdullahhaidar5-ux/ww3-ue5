#include "WW3GameInstance.h"
#include "GameFramework/GameUserSettings.h"
#include "Engine/Engine.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonWriter.h"
#include "Serialization/JsonSerializer.h"

namespace
{
    FString GetWW3UserSettingsPath()
    {
        return FPaths::ProjectSavedDir() / TEXT("Config/WW3UserSettings.json");
    }

    FString SanitizeWW3SlotName(const FString& SlotName)
    {
        FString Clean = SlotName.TrimStartAndEnd();
        Clean.ReplaceInline(TEXT("/"), TEXT("_"));
        Clean.ReplaceInline(TEXT("\\"), TEXT("_"));
        Clean.ReplaceInline(TEXT(".."), TEXT("_"));
        return Clean.IsEmpty() ? TEXT("QuickSave") : Clean;
    }

    FString GetWW3SaveSlotPath(const FString& SlotName)
    {
        return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (SanitizeWW3SlotName(SlotName) + TEXT(".json"));
    }
}

void UWW3GameInstance::Init()
{
    Super::Init();
    LoadUserSettingsFromDisk();
}

void UWW3GameInstance::ResetMatchConfig()
{
    PendingMatch = FWW3PendingMatchConfig();
}

void UWW3GameInstance::ApplyGraphicsSettings(int32 Quality, bool bShadows, bool bWeather, bool bVSync)
{
    QualityPreset = FMath::Clamp(Quality, 0, 3);
    bShadowsEnabled = bShadows;
    bWeatherFxEnabled = bWeather;
    bVSyncEnabled = bVSync;

    if (UGameUserSettings* Settings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
    {
        Settings->SetOverallScalabilityLevel(QualityPreset);
        Settings->SetShadowQuality(bShadowsEnabled ? QualityPreset : 0);
        Settings->SetVisualEffectQuality(bWeatherFxEnabled ? QualityPreset : 0);
        Settings->SetVSyncEnabled(bVSyncEnabled);
        Settings->ApplySettings(false);
    }
}

bool UWW3GameInstance::SaveUserSettingsToDisk() const
{
    const FString FilePath = GetWW3UserSettingsPath();
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);

    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("MasterVolume"), FMath::Clamp(MasterVolume, 0.f, 1.f));
    Root->SetNumberField(TEXT("MusicVolume"), FMath::Clamp(MusicVolume, 0.f, 1.f));
    Root->SetNumberField(TEXT("SFXVolume"), FMath::Clamp(SFXVolume, 0.f, 1.f));
    Root->SetNumberField(TEXT("VoiceVolume"), FMath::Clamp(VoiceVolume, 0.f, 1.f));

    Root->SetNumberField(TEXT("QualityPreset"), FMath::Clamp(QualityPreset, 0, 3));
    Root->SetBoolField(TEXT("bShadowsEnabled"), bShadowsEnabled);
    Root->SetBoolField(TEXT("bWeatherFxEnabled"), bWeatherFxEnabled);
    Root->SetBoolField(TEXT("bVSyncEnabled"), bVSyncEnabled);

    Root->SetBoolField(TEXT("bEdgeScrollEnabled"), bEdgeScrollEnabled);
    Root->SetBoolField(TEXT("bConfineMouseToWindow"), bConfineMouseToWindow);
    Root->SetBoolField(TEXT("bDeselectAfterOrder"), bDeselectAfterOrder);
    Root->SetNumberField(TEXT("ControlProfileIdx"), FMath::Clamp(ControlProfileIdx, 0, 1));

    FString OutJson;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return false;
    }
    return FFileHelper::SaveStringToFile(OutJson, *FilePath);
}

bool UWW3GameInstance::LoadUserSettingsFromDisk()
{
    const FString FilePath = GetWW3UserSettingsPath();
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    double NumVal = 0.0;
    bool BoolVal = false;
    int32 IntVal = 0;

    if (Root->TryGetNumberField(TEXT("MasterVolume"), NumVal)) MasterVolume = FMath::Clamp(static_cast<float>(NumVal), 0.f, 1.f);
    if (Root->TryGetNumberField(TEXT("MusicVolume"), NumVal))  MusicVolume  = FMath::Clamp(static_cast<float>(NumVal), 0.f, 1.f);
    if (Root->TryGetNumberField(TEXT("SFXVolume"), NumVal))    SFXVolume    = FMath::Clamp(static_cast<float>(NumVal), 0.f, 1.f);
    if (Root->TryGetNumberField(TEXT("VoiceVolume"), NumVal))  VoiceVolume  = FMath::Clamp(static_cast<float>(NumVal), 0.f, 1.f);

    if (Root->TryGetNumberField(TEXT("QualityPreset"), IntVal)) QualityPreset = FMath::Clamp(IntVal, 0, 3);
    if (Root->TryGetBoolField(TEXT("bShadowsEnabled"), BoolVal)) bShadowsEnabled = BoolVal;
    if (Root->TryGetBoolField(TEXT("bWeatherFxEnabled"), BoolVal)) bWeatherFxEnabled = BoolVal;
    if (Root->TryGetBoolField(TEXT("bVSyncEnabled"), BoolVal)) bVSyncEnabled = BoolVal;

    if (Root->TryGetBoolField(TEXT("bEdgeScrollEnabled"), BoolVal)) bEdgeScrollEnabled = BoolVal;
    if (Root->TryGetBoolField(TEXT("bConfineMouseToWindow"), BoolVal)) bConfineMouseToWindow = BoolVal;
    if (Root->TryGetBoolField(TEXT("bDeselectAfterOrder"), BoolVal)) bDeselectAfterOrder = BoolVal;
    if (Root->TryGetNumberField(TEXT("ControlProfileIdx"), IntVal)) ControlProfileIdx = FMath::Clamp(IntVal, 0, 1);

    return true;
}

bool UWW3GameInstance::SaveMatchToSlot(const FWW3SaveSlotSummary& Summary) const
{
    const FString CleanSlot = SanitizeWW3SlotName(Summary.SlotName);
    const FString FilePath = GetWW3SaveSlotPath(CleanSlot);
    IFileManager::Get().MakeDirectory(*FPaths::GetPath(FilePath), true);

    const FString Timestamp = Summary.TimestampIso.IsEmpty()
        ? FDateTime::UtcNow().ToIso8601()
        : Summary.TimestampIso;

    TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("SlotName"), CleanSlot);
    Root->SetStringField(TEXT("PlayerFaction"), Summary.PlayerFaction.IsNone() ? TEXT("IR") : Summary.PlayerFaction.ToString());
    Root->SetStringField(TEXT("EnemyFaction"), Summary.EnemyFaction.IsNone() ? TEXT("US") : Summary.EnemyFaction.ToString());
    Root->SetNumberField(TEXT("MapIndex"), FMath::Max(0, Summary.MapIndex));
    Root->SetNumberField(TEXT("ModeIndex"), FMath::Clamp(Summary.ModeIndex, 0, 3));
    Root->SetNumberField(TEXT("Difficulty"), FMath::Clamp(Summary.Difficulty, 0, 3));
    Root->SetNumberField(TEXT("MissionIndex"), FMath::Max(0, Summary.MissionIndex));
    Root->SetNumberField(TEXT("PlayerFunds"), Summary.PlayerFunds);
    Root->SetNumberField(TEXT("PlayerTechTier"), FMath::Clamp(Summary.PlayerTechTier, 1, 5));
    Root->SetNumberField(TEXT("TownsOwned"), FMath::Max(0, Summary.TownsOwned));
    Root->SetNumberField(TEXT("MatchSeconds"), FMath::Max(0, Summary.MatchSeconds));
    Root->SetStringField(TEXT("TimestampIso"), Timestamp);
    Root->SetBoolField(TEXT("bValid"), true);

    FString OutJson;
    TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutJson);
    if (!FJsonSerializer::Serialize(Root, Writer))
    {
        return false;
    }
    return FFileHelper::SaveStringToFile(OutJson, *FilePath);
}

bool UWW3GameInstance::LoadMatchFromSlot(const FString& SlotName, FWW3SaveSlotSummary& OutSummary) const
{
    OutSummary = FWW3SaveSlotSummary();
    OutSummary.bValid = false;

    const FString CleanSlot = SanitizeWW3SlotName(SlotName);
    const FString FilePath = GetWW3SaveSlotPath(CleanSlot);
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *FilePath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    FString StrVal;
    int32 IntVal = 0;

    OutSummary.SlotName = Root->TryGetStringField(TEXT("SlotName"), StrVal) && !StrVal.IsEmpty() ? StrVal : CleanSlot;
    if (Root->TryGetStringField(TEXT("PlayerFaction"), StrVal) && !StrVal.IsEmpty()) OutSummary.PlayerFaction = FName(*StrVal);
    if (Root->TryGetStringField(TEXT("EnemyFaction"), StrVal) && !StrVal.IsEmpty())  OutSummary.EnemyFaction = FName(*StrVal);
    if (Root->TryGetNumberField(TEXT("MapIndex"), IntVal))       OutSummary.MapIndex = FMath::Max(0, IntVal);
    if (Root->TryGetNumberField(TEXT("ModeIndex"), IntVal))      OutSummary.ModeIndex = FMath::Clamp(IntVal, 0, 3);
    if (Root->TryGetNumberField(TEXT("Difficulty"), IntVal))     OutSummary.Difficulty = FMath::Clamp(IntVal, 0, 3);
    if (Root->TryGetNumberField(TEXT("MissionIndex"), IntVal))   OutSummary.MissionIndex = FMath::Max(0, IntVal);
    if (Root->TryGetNumberField(TEXT("PlayerFunds"), IntVal))    OutSummary.PlayerFunds = IntVal;
    if (Root->TryGetNumberField(TEXT("PlayerTechTier"), IntVal)) OutSummary.PlayerTechTier = FMath::Clamp(IntVal, 1, 5);
    if (Root->TryGetNumberField(TEXT("TownsOwned"), IntVal))     OutSummary.TownsOwned = FMath::Max(0, IntVal);
    if (Root->TryGetNumberField(TEXT("MatchSeconds"), IntVal))   OutSummary.MatchSeconds = FMath::Max(0, IntVal);
    if (Root->TryGetStringField(TEXT("TimestampIso"), StrVal))   OutSummary.TimestampIso = StrVal;

    OutSummary.bValid = true;
    return true;
}

TArray<FWW3SaveSlotSummary> UWW3GameInstance::ListSavedMatches() const
{
    static const TCHAR* KnownSlots[4] = { TEXT("QuickSave"), TEXT("Slot1"), TEXT("Slot2"), TEXT("Slot3") };
    TArray<FWW3SaveSlotSummary> Results;
    for (const TCHAR* Slot : KnownSlots)
    {
        FWW3SaveSlotSummary Summary;
        if (LoadMatchFromSlot(Slot, Summary) && Summary.bValid)
        {
            Results.Add(MoveTemp(Summary));
        }
    }
    return Results;
}

bool UWW3GameInstance::HasAnySavedMatch() const
{
    return ListSavedMatches().Num() > 0;
}
