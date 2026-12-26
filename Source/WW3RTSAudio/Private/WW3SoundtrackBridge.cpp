#include "WW3SoundtrackBridge.h"
#include "WW3AudioSubsystem.h"
#include "Async/Async.h"

void UWW3SoundtrackJSBridge::SetOwner(UWW3AudioSubsystem* InOwner)
{
    Owner = InOwner;
}

void UWW3SoundtrackJSBridge::OnApiReady()
{
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->HandleYouTubeApiReady();
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->HandleYouTubeApiReady();
            });
        }
    }
}

void UWW3SoundtrackJSBridge::OnPlayerReady()
{
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->HandleYouTubePlayerReady();
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->HandleYouTubePlayerReady();
            });
        }
    }
}

void UWW3SoundtrackJSBridge::OnStateChange(int32 State, const FString& VideoId, const FString& Title)
{
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->HandleYouTubeStateChange(State, VideoId, Title);
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud, State, VideoId, Title]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->HandleYouTubeStateChange(State, VideoId, Title);
            });
        }
    }
}

void UWW3SoundtrackJSBridge::OnPlayerError(int32 ErrorCode, const FString& VideoId)
{
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->HandleYouTubeError(ErrorCode, VideoId);
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud, ErrorCode, VideoId]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->HandleYouTubeError(ErrorCode, VideoId);
            });
        }
    }
}

void UWW3SoundtrackJSBridge::OnApiError(const FString& Reason)
{
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->HandleYouTubeApiError(Reason);
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud, Reason]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->HandleYouTubeApiError(Reason);
            });
        }
    }
}

// ============================================================================
// FWW3YouTubeHost (Native-audio-only no-op stub — W6-003)
// ============================================================================

FWW3YouTubeHost::FWW3YouTubeHost() = default;

FWW3YouTubeHost::~FWW3YouTubeHost()
{
    Shutdown();
}

bool FWW3YouTubeHost::Initialize(UWW3AudioSubsystem* Owner, UWW3SoundtrackJSBridge* BridgeObj)
{
    (void)Owner;
    (void)BridgeObj;
    bInitialized = false;
    bPageLoaded = false;
    bVideoExpanded = false;
    return false;
}

void FWW3YouTubeHost::Shutdown()
{
    bInitialized = false;
    bPageLoaded = false;
    bVideoExpanded = false;
}

void FWW3YouTubeHost::LoadPlaylist(const FString& PlaylistId, const FString& SeedVideoId, const TArray<FString>& VideoIds, int32 InitialVolume, bool bAutoPlay, bool bFilterSadTitles)
{
    (void)PlaylistId;
    (void)SeedVideoId;
    (void)VideoIds;
    (void)InitialVolume;
    (void)bAutoPlay;
    (void)bFilterSadTitles;
}

void FWW3YouTubeHost::SetVolume(int32 Volume0To100)
{
    (void)Volume0To100;
}

void FWW3YouTubeHost::SetMuted(bool bMute)
{
    (void)bMute;
}

void FWW3YouTubeHost::Play()
{
}

void FWW3YouTubeHost::Pause()
{
}

void FWW3YouTubeHost::Stop()
{
}

void FWW3YouTubeHost::NextVideo()
{
}

void FWW3YouTubeHost::PrevVideo()
{
}

void FWW3YouTubeHost::SetVideoExpanded(bool bExpanded)
{
    (void)bExpanded;
    bVideoExpanded = false;
}

void FWW3YouTubeHost::SetVisibleInViewport(bool bVisible)
{
    (void)bVisible;
}
