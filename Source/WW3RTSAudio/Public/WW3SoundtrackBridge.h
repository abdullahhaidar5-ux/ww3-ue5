#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "WW3SoundtrackBridge.generated.h"

class UWW3AudioSubsystem;

/** Legacy UObject bridge retained as a zero-dependency stub after retiring SWebBrowser/CEF (W6-003). */
UCLASS()
class WW3RTSAUDIO_API UWW3SoundtrackJSBridge : public UObject
{
    GENERATED_BODY()

public:
    void SetOwner(UWW3AudioSubsystem* InOwner);

    UFUNCTION()
    void OnApiReady();

    UFUNCTION()
    void OnPlayerReady();

    UFUNCTION()
    void OnStateChange(int32 State, const FString& VideoId, const FString& Title);

    UFUNCTION()
    void OnPlayerError(int32 ErrorCode, const FString& VideoId);

    UFUNCTION()
    void OnApiError(const FString& Reason);

private:
    TWeakObjectPtr<UWW3AudioSubsystem> Owner;
};

/** Native-audio-only stub replacing the retired CEF SWebBrowser + loopback HTTP YouTube host (W6-003).
 *  Preserves public method signatures so callers compile unchanged while emitting zero browser/HTTP overhead. */
class FWW3YouTubeHost
{
public:
    FWW3YouTubeHost();
    ~FWW3YouTubeHost();

    static constexpr bool IsNativeAudioOnly() { return true; }

    bool Initialize(UWW3AudioSubsystem* Owner, UWW3SoundtrackJSBridge* BridgeObj);
    void Shutdown();

    bool IsInitialized() const { return bInitialized; }
    bool IsPageLoaded() const { return bPageLoaded; }
    bool IsVideoExpanded() const { return bVideoExpanded; }

    void LoadPlaylist(const FString& PlaylistId, const FString& SeedVideoId, const TArray<FString>& VideoIds, int32 InitialVolume, bool bAutoPlay, bool bFilterSadTitles);
    void SetVolume(int32 Volume0To100);
    void SetMuted(bool bMute);
    void Play();
    void Pause();
    void Stop();
    void NextVideo();
    void PrevVideo();
    void SetVideoExpanded(bool bExpanded);
    void SetVisibleInViewport(bool bVisible);

private:
    bool bInitialized = false;
    bool bPageLoaded = false;
    bool bVideoExpanded = false;
};
