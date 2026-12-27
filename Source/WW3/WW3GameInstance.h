#pragma once

#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "WW3Types.h"
#include "WW3HUDViewModel.h"
#include "WW3GameInstance.generated.h"

/** Persistent match configuration passed cleanly across L_MainMenu -> WW3_Main level travel. */
USTRUCT(BlueprintType)
struct WW3_API FWW3PendingMatchConfig
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadWrite) bool bConfigured = false;
    UPROPERTY(BlueprintReadWrite) int32 ModeIndex = 0;         // 0=Battle, 1=TestRange, 2=Mission, 3=Tutorial
    UPROPERTY(BlueprintReadWrite) FName PlayerFaction = TEXT("IR");
    UPROPERTY(BlueprintReadWrite) FName EnemyFaction = TEXT("US");
    UPROPERTY(BlueprintReadWrite) int32 MapIndex = 0;
    UPROPERTY(BlueprintReadWrite) int32 Difficulty = 1;        // 0=Easy, 1=Medium, 2=Hard, 3=Brutal
    UPROPERTY(BlueprintReadWrite) int32 ConditionIndex = 1;    // 0=Random..7=Snow
    UPROPERTY(BlueprintReadWrite) int32 SeasonIndex = 0;       // 0=Default..3=Winter
    UPROPERTY(BlueprintReadWrite) int32 PlayerCountMode = 0;   // 0=1v1(500), 1=2v2(500), 2=4v4(300)
    UPROPERTY(BlueprintReadWrite) int32 MassUnitsPerSide = 500;
    UPROPERTY(BlueprintReadWrite) int32 MissionIndex = 0;
    UPROPERTY(BlueprintReadWrite) bool bFogOfWar = true;
    UPROPERTY(BlueprintReadWrite) EWW3AIStyle AIStyle = EWW3AIStyle::Balanced;
    /** Empty = fresh match; non-empty = restore Saved/Saves/<LoadSlotName>.json after map boot. */
    UPROPERTY(BlueprintReadWrite) FString LoadSlotName;
    /** Optional explicit level package path carried across Main Menu -> Match travel. */
    UPROPERTY(BlueprintReadWrite) FString LevelPath;
};

/** Persistent WW3 GameInstance:
 *  - Carries match setup from L_MainMenu to WW3_Main
 *  - Persists Audio, Graphics, and Mouse preferences across level transitions
 *  - Resets transient match state cleanly when returning to L_MainMenu. */
UCLASS()
class WW3_API UWW3GameInstance : public UGameInstance
{
    GENERATED_BODY()

public:
    virtual void Init() override;

    UPROPERTY(BlueprintReadWrite, Category = "WW3|Match")
    FWW3PendingMatchConfig PendingMatch;

    // Persistent audio mix settings
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float MasterVolume = 0.90f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float MusicVolume = 0.55f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float SFXVolume = 0.85f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float VoiceVolume = 0.90f;

    // Persistent graphics & mouse preferences
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") int32 QualityPreset = 2; // 0=Low..3=Ultra
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bShadowsEnabled = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bWeatherFxEnabled = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bVSyncEnabled = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bEdgeScrollEnabled = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bConfineMouseToWindow = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bDeselectAfterOrder = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float CameraScrollSpeedScale = 1.0f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") float ZoomSpeedScale = 1.0f;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bInvertZoomWheel = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bCombatTextEnabled = true;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") bool bColorBlindMode = false;
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") int32 MouseScheme = 0; // 0=Standard Right-Click, 1=Classic Left-Click
    UPROPERTY(BlueprintReadWrite, Category = "WW3|Settings") int32 ControlProfileIdx = 0; // 0=ZeroHourClassic, 1=ModernWASD

    UFUNCTION(BlueprintCallable, Category = "WW3|Match")
    void ResetMatchConfig();

    UFUNCTION(BlueprintCallable, Category = "WW3|Settings")
    void ApplyGraphicsSettings(int32 Quality, bool bShadows, bool bWeather, bool bVSync);

    UFUNCTION(BlueprintCallable, Category = "WW3|Settings")
    bool SaveUserSettingsToDisk() const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Settings")
    bool LoadUserSettingsFromDisk();

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool SaveMatchToSlot(const FWW3SaveSlotSummary& Summary) const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool LoadMatchFromSlot(const FString& SlotName, FWW3SaveSlotSummary& OutSummary) const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool LoadMatchSummary(const FString& SlotName, FWW3SaveSlotSummary& OutSummary) const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool HasFullBattleSnapshot(const FString& SlotName) const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool ReadSnapshotHeaderMeta(
        const FString& SlotName,
        FString& OutLevelPath,
        FName& OutMapId,
        int32& OutConditionIndex,
        int32& OutSeasonIndex,
        bool& OutFogOfWar) const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    TArray<FWW3SaveSlotSummary> ListSavedMatches() const;

    UFUNCTION(BlueprintCallable, Category = "WW3|Save")
    bool HasAnySavedMatch() const;
};
