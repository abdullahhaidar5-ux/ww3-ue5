#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "HttpRouteHandle.h"
#include "WW3SoundtrackBridge.generated.h"

class UWW3AudioSubsystem;
class SWebBrowser;
class IWebBrowserWindow;
class SWidget;
class SBox;
class SBorder;
class IHttpRouter;

/** UObject bound into the embedded Chromium SWebBrowser as window.ue.ww3ytbridge.
 *  All UFUNCTION names are lowercased on the JS side by UE's WebBrowser JS bridge. */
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

    UFUNCTION()
    void OnBadVideoSkipped(const FString& VideoId);

private:
    TWeakObjectPtr<UWW3AudioSubsystem> Owner;
};

/** Manages the loopback HTTP page + embedded CEF SWebBrowser running the YouTube IFrame Player API.
 *  Uses a real http://127.0.0.1:<port>/yt.html origin so YouTube never triggers Error 153.
 *  Safely no-ops in headless/commandlet/NullRHI runs. */
class WW3RTSAUDIO_API FWW3YouTubeHost
{
public:
    FWW3YouTubeHost();
    ~FWW3YouTubeHost();

    static constexpr bool IsNativeAudioOnly() { return false; }

    bool Initialize(UWW3AudioSubsystem* Owner, UWW3SoundtrackJSBridge* BridgeObj);
    void Shutdown();

    bool IsInitialized() const { return bInitialized; }
    bool IsPageLoaded() const { return bPageLoaded; }
    bool IsVideoExpanded() const { return bVideoExpanded; }

    void LoadPlaylist(const FString& PlaylistId, const FString& SeedVideoId, const TArray<FString>& VideoIds, int32 InitialVolume, bool bAutoPlay, bool bFilterSadTitles);
    void CrossfadeToPlaylist(const FString& SlotKey, const TArray<FString>& VideoIds, int32 TargetVolume, float CrossfadeSec = 2.2f, const FString& PlaylistId = FString(), const FString& SeedVideoId = FString(), bool bFilterSadTitles = false);
    void CancelPendingCrossfade();
    void SetVolume(int32 Volume0To100, bool bForce = false);
    void SetMuted(bool bMute);
    void Play();
    void Pause();
    void Stop();
    void NextVideo();
    void PrevVideo();
    void TriggerAutoplayGesture();
    void SetVideoExpanded(bool bExpanded);
    void SetVisibleInViewport(bool bVisible);

private:
    bool StartLoopbackServer();
    void StopLoopbackServer();
    FString BuildPlayerHtml() const;
    void ExecJS(const FString& Script);
    void UpdateContainerLayout();

    bool bInitialized = false;
    bool bPageLoaded = false;
    bool bNavigatedToLoopback = false;
    bool bVideoExpanded = false;
    bool bViewportVisible = true;
    uint32 BoundPort = 0;

    TSharedPtr<IHttpRouter> HttpRouter;
    FHttpRouteHandle RouteHandle;
    FHttpRouteHandle EventRouteHandle;

    TWeakObjectPtr<UWW3AudioSubsystem> OwnerSubsystem;
    TWeakObjectPtr<UWW3SoundtrackJSBridge> BoundBridge;

    TSharedPtr<IWebBrowserWindow> BrowserWindow;
    TSharedPtr<SWebBrowser> BrowserWidget;
    TSharedPtr<SBox> ClipBox;
    TSharedPtr<SBox> FrameBox;
    TSharedPtr<SBorder> FrameBorder;
    TSharedPtr<SWidget> ViewportOverlay;

    FString PendingLoadScript;
    int32 LastSentVol = -1;
    int8 LastSentMuted = -1;
};
