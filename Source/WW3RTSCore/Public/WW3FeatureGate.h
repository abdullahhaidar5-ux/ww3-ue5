#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WW3BuildChannel.h"
#include "WW3FeatureGate.generated.h"

/** How finished a feature / map is. Ordered: Hidden < Dev < Playtest < Released. */
UENUM(BlueprintType)
enum class EWW3FeatureMaturity : uint8
{
    Hidden = 0,
    Dev = 1,
    Playtest = 2,
    Released = 3
};

/** Build channel. Compiled in via WW3_CHANNEL; non-Release builds may simulate a stricter channel with -WW3Channel=. */
UENUM(BlueprintType)
enum class EWW3BuildChannel : uint8
{
    Dev = 0,
    Playtest = 1,
    Release = 2
};

USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3FeatureEntry
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Features")
    FName Id = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WW3|Features")
    EWW3FeatureMaturity Maturity = EWW3FeatureMaturity::Hidden;
};

/**
 * Feature registry: one maturity per player-facing feature and per curated map.
 * Configured in Config/DefaultGame.ini under [/Script/WW3RTSCore.WW3FeatureSettings].
 */
UCLASS(Config = Game, DefaultConfig)
class WW3RTSCORE_API UWW3FeatureSettings : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY(Config, EditAnywhere, Category = "WW3|Features")
    TArray<FWW3FeatureEntry> Features;

    UPROPERTY(Config, EditAnywhere, Category = "WW3|Features")
    TArray<FWW3FeatureEntry> Maps;
};

/**
 * Release gate. Single question for every entry point: "may the player see this?"
 * Visible iff Maturity != Hidden and Maturity >= threshold(effective channel), where
 * Dev -> Dev, Playtest -> Playtest, Release -> Released. Unknown ids fail closed (hidden) with a one-time warning.
 */
UCLASS()
class WW3RTSCORE_API UWW3FeatureGate : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintPure, Category = "WW3|Features")
    static bool IsVisible(FName FeatureId);

    UFUNCTION(BlueprintPure, Category = "WW3|Features")
    static bool IsMapVisible(FName MapId);

    /** Channel baked in at compile time (WW3_CHANNEL). */
    UFUNCTION(BlueprintPure, Category = "WW3|Features")
    static EWW3BuildChannel GetCompiledChannel();

    /** Compiled channel, optionally made stricter by -WW3Channel=Playtest|Release in non-Release builds. */
    UFUNCTION(BlueprintPure, Category = "WW3|Features")
    static EWW3BuildChannel GetEffectiveChannel();

    static EWW3FeatureMaturity GetThreshold(EWW3BuildChannel Channel);
    static bool FindFeatureMaturity(FName FeatureId, EWW3FeatureMaturity& OutMaturity);
    static bool FindMapMaturity(FName MapId, EWW3FeatureMaturity& OutMaturity);
    static FString ChannelToString(EWW3BuildChannel Channel);
    static FString MaturityToString(EWW3FeatureMaturity Maturity);

    /** True when the effective channel is Dev and ww3.ShowHidden 1 is set (non-Release builds only). */
    static bool IsShowHiddenActive();

private:
    static bool EvaluateEntry(const TArray<FWW3FeatureEntry>& Entries, FName Id, const TCHAR* Kind);
};
