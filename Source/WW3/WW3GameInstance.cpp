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

    FString GetWW3BattleSnapshotDir()
    {
        return FPaths::ProjectSavedDir() / TEXT("Saves");
    }

    FString GetWW3BattleSnapshotPath(const FString& SlotName)
    {
        return GetWW3BattleSnapshotDir() / (SanitizeWW3SlotName(SlotName) + TEXT(".json"));
    }

    bool TryParseBattleSnapshotSummary(const FString& FilePath, const FString& FallbackSlotName, FWW3SaveSlotSummary& OutSummary)
    {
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

        OutSummary = FWW3SaveSlotSummary();
        OutSummary.SlotName = FallbackSlotName;

        FString StrVal;
        double NumVal = 0.0;
        int32 IntVal = 0;
        bool bHasTownsOwnedField = false;

        // v2 full snapshot header
        const TSharedPtr<FJsonObject>* HeaderPtr = nullptr;
        if (Root->TryGetObjectField(TEXT("header"), HeaderPtr) && HeaderPtr && HeaderPtr->IsValid())
        {
            const TSharedPtr<FJsonObject>& H = *HeaderPtr;
            if (H->TryGetStringField(TEXT("slotName"), StrVal) && !StrVal.IsEmpty())      OutSummary.SlotName = StrVal;
            if (H->TryGetStringField(TEXT("playerFaction"), StrVal) && !StrVal.IsEmpty()) OutSummary.PlayerFaction = FName(*StrVal);
            if (H->TryGetStringField(TEXT("enemyFaction"), StrVal) && !StrVal.IsEmpty())  OutSummary.EnemyFaction = FName(*StrVal);
            if (H->TryGetNumberField(TEXT("mapIndex"), IntVal))                           OutSummary.MapIndex = FMath::Max(0, IntVal);
            if (H->TryGetNumberField(TEXT("matchMode"), IntVal))                          OutSummary.ModeIndex = FMath::Clamp(IntVal, 0, 3);
            if (H->TryGetNumberField(TEXT("aiDifficulty"), IntVal))                       OutSummary.Difficulty = FMath::Clamp(IntVal, 0, 3);
            if (H->TryGetNumberField(TEXT("missionIndex"), IntVal))                       OutSummary.MissionIndex = FMath::Max(0, IntVal);
            if (H->TryGetNumberField(TEXT("playerFunds"), NumVal))                        OutSummary.PlayerFunds = FMath::RoundToInt(static_cast<float>(NumVal));
            if (H->TryGetNumberField(TEXT("playerTechTier"), IntVal))                     OutSummary.PlayerTechTier = FMath::Clamp(IntVal, 1, 5);
            if (H->TryGetNumberField(TEXT("townsOwned"), IntVal))                         { OutSummary.TownsOwned = FMath::Max(0, IntVal); bHasTownsOwnedField = true; }
            if (H->TryGetNumberField(TEXT("matchTime"), NumVal))                          OutSummary.MatchSeconds = FMath::Max(0, FMath::FloorToInt(static_cast<float>(NumVal)));
            if (H->TryGetStringField(TEXT("savedAtIso"), StrVal) && !StrVal.IsEmpty())    OutSummary.TimestampIso = StrVal;
        }
        else
        {
            // Legacy v1 battle snapshot (Saved/Saves/<Slot>.json without header object)
            if (Root->TryGetStringField(TEXT("pfac"), StrVal) && !StrVal.IsEmpty()) OutSummary.PlayerFaction = FName(*StrVal);
            if (Root->TryGetStringField(TEXT("efac"), StrVal) && !StrVal.IsEmpty()) OutSummary.EnemyFaction = FName(*StrVal);
            if (Root->TryGetNumberField(TEXT("map"), IntVal))                       OutSummary.MapIndex = FMath::Max(0, IntVal);
            if (Root->TryGetNumberField(TEXT("mode"), IntVal))                      OutSummary.ModeIndex = FMath::Clamp(IntVal, 0, 3);
            if (Root->TryGetNumberField(TEXT("time"), NumVal))                      OutSummary.MatchSeconds = FMath::Max(0, FMath::FloorToInt(static_cast<float>(NumVal)));

            const TArray<TSharedPtr<FJsonValue>>* TeamsArr = nullptr;
            if (Root->TryGetArrayField(TEXT("teams"), TeamsArr) && TeamsArr && TeamsArr->Num() > 0 && (*TeamsArr)[0].IsValid())
            {
                if (const TSharedPtr<FJsonObject> T0 = (*TeamsArr)[0]->AsObject(); T0.IsValid())
                {
                    if (T0->TryGetNumberField(TEXT("funds"), NumVal)) OutSummary.PlayerFunds = FMath::RoundToInt(static_cast<float>(NumVal));
                    bool bT1 = false, bT2 = false, bT3 = false;
                    T0->TryGetBoolField(TEXT("t1"), bT1);
                    T0->TryGetBoolField(TEXT("t2"), bT2);
                    T0->TryGetBoolField(TEXT("t3"), bT3);
                    OutSummary.PlayerTechTier = bT3 ? 3 : ((bT1 || bT2) ? 2 : 1);
                }
            }
        }

        // Fill fallback towns count from body array if header omitted it
        if (!bHasTownsOwnedField)
        {
            const TArray<TSharedPtr<FJsonValue>>* TownsArr = nullptr;
            if (Root->TryGetArrayField(TEXT("towns"), TownsArr) && TownsArr)
            {
                int32 Owned = 0;
                for (const TSharedPtr<FJsonValue>& V : *TownsArr)
                {
                    if (!V.IsValid()) continue;
                    const TSharedPtr<FJsonObject> TO = V->AsObject();
                    if (!TO.IsValid()) continue;
                    int32 OwnerTeam = -1;
                    bool bRazed = false;
                    TO->TryGetNumberField(TEXT("ownerTeam"), OwnerTeam);
                    TO->TryGetBoolField(TEXT("bRazed"), bRazed);
                    if (OwnerTeam == 0 && !bRazed) ++Owned;
                }
                OutSummary.TownsOwned = Owned;
            }
        }

        if (OutSummary.TimestampIso.IsEmpty())
        {
            const FDateTime FileStamp = IFileManager::Get().GetTimeStamp(*FilePath);
            if (FileStamp != FDateTime::MinValue())
            {
                OutSummary.TimestampIso = FileStamp.ToIso8601();
            }
        }

        OutSummary.bValid = true;
        return true;
    }

    bool TryParseLegacySummaryFile(const FString& FilePath, const FString& FallbackSlotName, FWW3SaveSlotSummary& OutSummary)
    {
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

        OutSummary = FWW3SaveSlotSummary();
        OutSummary.bValid = false;

        auto ReadStr = [&Root](const TCHAR* Primary, const TCHAR* Alt, FString& Out) -> bool
        {
            return (Root->TryGetStringField(Primary, Out) && !Out.IsEmpty())
                || (Alt && Root->TryGetStringField(Alt, Out) && !Out.IsEmpty());
        };
        auto ReadInt = [&Root](const TCHAR* Primary, const TCHAR* Alt, int32& Out) -> bool
        {
            return Root->TryGetNumberField(Primary, Out)
                || (Alt && Root->TryGetNumberField(Alt, Out));
        };

        FString StrVal;
        int32 IntVal = 0;

        OutSummary.SlotName = ReadStr(TEXT("SlotName"), TEXT("slot_name"), StrVal) ? StrVal : FallbackSlotName;
        if (ReadStr(TEXT("PlayerFaction"), TEXT("player_faction"), StrVal)) OutSummary.PlayerFaction = FName(*StrVal);
        if (ReadStr(TEXT("EnemyFaction"), TEXT("enemy_faction"), StrVal))   OutSummary.EnemyFaction = FName(*StrVal);
        if (ReadInt(TEXT("MapIndex"), TEXT("map_index"), IntVal))           OutSummary.MapIndex = FMath::Max(0, IntVal);
        if (ReadInt(TEXT("ModeIndex"), TEXT("mode_index"), IntVal))         OutSummary.ModeIndex = FMath::Clamp(IntVal, 0, 3);
        if (ReadInt(TEXT("Difficulty"), TEXT("difficulty"), IntVal))        OutSummary.Difficulty = FMath::Clamp(IntVal, 0, 3);
        if (ReadInt(TEXT("MissionIndex"), TEXT("mission_index"), IntVal))   OutSummary.MissionIndex = FMath::Max(0, IntVal);
        if (ReadInt(TEXT("PlayerFunds"), TEXT("player_funds"), IntVal))     OutSummary.PlayerFunds = IntVal;
        if (ReadInt(TEXT("PlayerTechTier"), TEXT("player_tech_tier"), IntVal)) OutSummary.PlayerTechTier = FMath::Clamp(IntVal, 1, 5);
        if (ReadInt(TEXT("TownsOwned"), TEXT("towns_owned"), IntVal))       OutSummary.TownsOwned = FMath::Max(0, IntVal);
        if (ReadInt(TEXT("MatchSeconds"), TEXT("match_seconds"), IntVal))   OutSummary.MatchSeconds = FMath::Max(0, IntVal);
        if (ReadStr(TEXT("TimestampIso"), TEXT("timestamp_iso"), StrVal))   OutSummary.TimestampIso = StrVal;

        if (OutSummary.TimestampIso.IsEmpty())
        {
            const FDateTime FileStamp = IFileManager::Get().GetTimeStamp(*FilePath);
            if (FileStamp != FDateTime::MinValue())
            {
                OutSummary.TimestampIso = FileStamp.ToIso8601();
            }
        }

        OutSummary.bValid = true;
        return true;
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

    // 1) Prefer real full-state battle snapshot in Saved/Saves/<Slot>.json (v2 or v1)
    const FString SnapshotPath = GetWW3BattleSnapshotPath(CleanSlot);
    if (IFileManager::Get().FileExists(*SnapshotPath)
        && TryParseBattleSnapshotSummary(SnapshotPath, CleanSlot, OutSummary))
    {
        return true;
    }

    // 2) Fallback to legacy summary-only JSON in Saved/SaveGames/<Slot>.json
    const FString SummaryPath = GetWW3SaveSlotPath(CleanSlot);
    if (IFileManager::Get().FileExists(*SummaryPath)
        && TryParseLegacySummaryFile(SummaryPath, CleanSlot, OutSummary))
    {
        return true;
    }

    return false;
}

bool UWW3GameInstance::LoadMatchSummary(const FString& SlotName, FWW3SaveSlotSummary& OutSummary) const
{
    return LoadMatchFromSlot(SlotName, OutSummary);
}

bool UWW3GameInstance::HasFullBattleSnapshot(const FString& SlotName) const
{
    if (SlotName.TrimStartAndEnd().IsEmpty())
    {
        return false;
    }
    return IFileManager::Get().FileExists(*GetWW3BattleSnapshotPath(SlotName));
}

bool UWW3GameInstance::ReadSnapshotHeaderMeta(
    const FString& SlotName,
    FString& OutLevelPath,
    FName& OutMapId,
    int32& OutConditionIndex,
    int32& OutSeasonIndex,
    bool& OutFogOfWar) const
{
    OutLevelPath.Reset();
    OutMapId = NAME_None;
    OutConditionIndex = 1;
    OutSeasonIndex = 0;
    OutFogOfWar = true;

    const FString SnapshotPath = GetWW3BattleSnapshotPath(SlotName);
    FString JsonText;
    if (!FFileHelper::LoadFileToString(JsonText, *SnapshotPath))
    {
        return false;
    }

    TSharedPtr<FJsonObject> Root;
    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
    if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
    {
        return false;
    }

    const TSharedPtr<FJsonObject>* HeaderPtr = nullptr;
    if (!Root->TryGetObjectField(TEXT("header"), HeaderPtr) || !HeaderPtr || !HeaderPtr->IsValid())
    {
        return false;
    }

    const TSharedPtr<FJsonObject>& H = *HeaderPtr;
    FString StrVal;
    int32 IntVal = 0;
    bool BoolVal = true;

    if (H->TryGetStringField(TEXT("levelPath"), StrVal) && !StrVal.IsEmpty()) OutLevelPath = StrVal;
    if (H->TryGetStringField(TEXT("mapId"), StrVal) && !StrVal.IsEmpty())     OutMapId = FName(*StrVal);
    if (H->TryGetNumberField(TEXT("conditionIndex"), IntVal))                  OutConditionIndex = FMath::Clamp(IntVal, 0, 7);
    if (H->TryGetNumberField(TEXT("seasonIndex"), IntVal))                     OutSeasonIndex = FMath::Clamp(IntVal, 0, 3);
    if (H->TryGetBoolField(TEXT("bFogOfWar"), BoolVal))                        OutFogOfWar = BoolVal;

    return true;
}

TArray<FWW3SaveSlotSummary> UWW3GameInstance::ListSavedMatches() const
{
    TMap<FString, FWW3SaveSlotSummary> BySlotLower;

    // 1) Scan Saved/Saves/*.json (v2 & v1 full battle snapshots) first so they take priority
    const FString SnapshotDir = GetWW3BattleSnapshotDir();
    TArray<FString> SnapshotFiles;
    IFileManager::Get().FindFiles(SnapshotFiles, *(SnapshotDir / TEXT("*.json")), true, false);
    for (const FString& FileName : SnapshotFiles)
    {
        const FString Stem = FPaths::GetBaseFilename(FileName);
        if (Stem.IsEmpty() || Stem.StartsWith(TEXT("__")))
        {
            continue;
        }
        FWW3SaveSlotSummary Summary;
        if (TryParseBattleSnapshotSummary(SnapshotDir / FileName, Stem, Summary) && Summary.bValid)
        {
            BySlotLower.Add(Stem.ToLower(), MoveTemp(Summary));
        }
    }

    // 2) Also scan Saved/SaveGames/*.json and known slots for backwards compatibility
    const FString SaveGamesDir = FPaths::ProjectSavedDir() / TEXT("SaveGames");
    TArray<FString> LegacyFiles;
    IFileManager::Get().FindFiles(LegacyFiles, *(SaveGamesDir / TEXT("*.json")), true, false);
    for (const FString& FileName : LegacyFiles)
    {
        const FString Stem = FPaths::GetBaseFilename(FileName);
        if (Stem.IsEmpty() || Stem.StartsWith(TEXT("__")) || Stem.StartsWith(TEXT("WW3_Verify"), ESearchCase::IgnoreCase))
        {
            continue;
        }
        const FString KeyLower = Stem.ToLower();
        if (BySlotLower.Contains(KeyLower))
        {
            continue;
        }
        FWW3SaveSlotSummary Summary;
        if (TryParseLegacySummaryFile(SaveGamesDir / FileName, Stem, Summary) && Summary.bValid)
        {
            const FString SummaryKeyLower = Summary.SlotName.ToLower();
            if (!BySlotLower.Contains(SummaryKeyLower))
            {
                BySlotLower.Add(SummaryKeyLower, MoveTemp(Summary));
            }
        }
    }

    TArray<FWW3SaveSlotSummary> Results;
    Results.Reserve(BySlotLower.Num());
    for (TPair<FString, FWW3SaveSlotSummary>& Pair : BySlotLower)
    {
        Results.Add(MoveTemp(Pair.Value));
    }

    // Sort newest-first by ISO-8601 UTC timestamp, deterministic slot name tie-break
    Results.Sort([](const FWW3SaveSlotSummary& A, const FWW3SaveSlotSummary& B)
    {
        if (A.TimestampIso != B.TimestampIso)
        {
            return A.TimestampIso > B.TimestampIso;
        }
        return A.SlotName < B.SlotName;
    });

    return Results;
}

bool UWW3GameInstance::HasAnySavedMatch() const
{
    return ListSavedMatches().Num() > 0;
}
