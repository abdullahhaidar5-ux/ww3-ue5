#include "WW3SoundtrackBridge.h"
#include "WW3AudioSubsystem.h"
#include "WW3RTSAudioModule.h"
#include "Async/Async.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Misc/App.h"
#include "SWebBrowser.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpPath.h"
#include "HttpServerResponse.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"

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
// FWW3YouTubeHost
// ============================================================================

FWW3YouTubeHost::FWW3YouTubeHost() = default;

FWW3YouTubeHost::~FWW3YouTubeHost()
{
    Shutdown();
}

bool FWW3YouTubeHost::StartLoopbackServer()
{
    if (HttpRouter.IsValid()) return true;

    FHttpServerModule& ServerMod = FHttpServerModule::Get();
    for (uint32 CandidatePort = 18931; CandidatePort <= 18945; ++CandidatePort)
    {
        TSharedPtr<IHttpRouter> Router = ServerMod.GetHttpRouter(CandidatePort, true);
        if (Router.IsValid())
        {
            BoundPort = CandidatePort;
            HttpRouter = Router;
            const FString HtmlPayload = BuildPlayerHtml();
            RouteHandle = HttpRouter->BindRoute(
                FHttpPath(TEXT("/yt.html")),
                EHttpServerRequestVerbs::VERB_GET,
                FHttpRequestHandler::CreateLambda([HtmlPayload](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
                {
                    TUniquePtr<FHttpServerResponse> Resp = FHttpServerResponse::Create(HtmlPayload, TEXT("text/html; charset=utf-8"));
                    if (Resp)
                    {
                        Resp->Headers.Add(TEXT("Referrer-Policy"), { TEXT("strict-origin-when-cross-origin") });
                        Resp->Headers.Add(TEXT("Cache-Control"), { TEXT("no-store") });
                    }
                    OnComplete(MoveTemp(Resp));
                    return true;
                }));
            ServerMod.StartAllListeners();
            UE_LOG(LogTemp, Display, TEXT("WW3_YT_HOST: Loopback HTTP server bound on http://127.0.0.1:%u/yt.html"), BoundPort);
            return true;
        }
    }
    UE_LOG(LogTemp, Warning, TEXT("WW3_YT_HOST: Failed to bind loopback HTTP port (18931-18945)"));
    return false;
}

void FWW3YouTubeHost::StopLoopbackServer()
{
    if (HttpRouter.IsValid() && RouteHandle.IsValid())
    {
        HttpRouter->UnbindRoute(RouteHandle);
    }
    RouteHandle.Reset();
    HttpRouter.Reset();
    BoundPort = 0;
}

FString FWW3YouTubeHost::BuildPlayerHtml() const
{
    // Exact ww3rts.pages.dev YouTube IFrame Player API harness with sad-title filtering,
    // unavailable track auto-skipping, seed fallback, and C++ UObject callbacks.
    FString Out = TEXT(R"HTML(<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="referrer" content="strict-origin-when-cross-origin">
<style>
  html, body { margin: 0; padding: 0; width: 100%; height: 100%; overflow: hidden; background: transparent; }
  #player { width: 100%; height: 100%; border: 0; display: block; background: #070a0d; }
</style>
</head>
<body>
<div id="player"></div>
<script>
(function () {
  'use strict';
  const SAD_RX = /حزين|حزينة|حزنه|مبكي|مبكية|بكاء|بكية|نعي|دموع|فقدك|مصيبة|لطمية حزين|مؤثر|مؤثرة|\bsad\b|\bcry(?:ing)?\b|\bweep(?:ing)?\b|\bmourn(?:ing)?\b|\blament\b|\belegy\b|\bsorrow\b|\bheartbreak\b/i;
  let apiReady = false;
  let player = null;
  let ready = false;
  let curCfg = null;
  let skips = 0;
  let errIdx = 0;
  let sadSkips = 0;
  let seedFallback = false;
  let lastVol = 50;
  let muted = false;
  let pendingCfg = null;
  let endTimer = null;

  function bridge() {
    return (window.ue && window.ue.ww3ytbridge) ? window.ue.ww3ytbridge : null;
  }
  function notifyApiReady() {
    const b = bridge();
    if (b && b.onapiready) { try { b.onapiready(); } catch (e) {} }
  }
  function notifyPlayerReady() {
    const b = bridge();
    if (b && b.onplayerready) { try { b.onplayerready(); } catch (e) {} }
  }
  function notifyState(st, vid, title) {
    const b = bridge();
    if (b && b.onstatechange) { try { b.onstatechange(st | 0, String(vid || ''), String(title || '')); } catch (e) {} }
  }
  function notifyError(code, vid) {
    const b = bridge();
    if (b && b.onplayererror) { try { b.onplayererror(code | 0, String(vid || '')); } catch (e) {} }
  }
  function notifyApiError(reason) {
    const b = bridge();
    if (b && b.onapierror) { try { b.onapierror(String(reason || 'unknown')); } catch (e) {} }
  }

  function destroyPlayer() {
    if (endTimer) { clearTimeout(endTimer); endTimer = null; }
    ready = false;
    skips = 0;
    errIdx = 0;
    sadSkips = 0;
    seedFallback = false;
    if (player) {
      try { player.mute(); player.pauseVideo(); } catch (e) {}
      try { if (typeof player.destroy === 'function') player.destroy(); } catch (e) {}
      player = null;
    }
    const host = document.getElementById('player');
    if (host) host.innerHTML = '';
  }

  function createPlayer(cfg) {
    curCfg = cfg;
    destroyPlayer();
    if (!window.YT || !window.YT.Player) {
      pendingCfg = cfg;
      return;
    }
    const holder = document.createElement('div');
    holder.id = 'ytFrame';
    holder.style.width = '100%';
    holder.style.height = '100%';
    document.getElementById('player').appendChild(holder);

    lastVol = Math.max(0, Math.min(100, (cfg.vol != null ? cfg.vol : 50) | 0));
    const vids = Array.isArray(cfg.vids) ? cfg.vids.filter(Boolean) : [];
    const pv = {
      autoplay: cfg.autoPlay ? 1 : 0,
      controls: 1,
      loop: 1,
      rel: 0,
      modestbranding: 1,
      playsinline: 1,
      enablejsapi: 1,
      origin: location.origin
    };
    if (cfg.list) {
      pv.listType = 'playlist';
      pv.list = cfg.list;
    } else if (vids.length > 1) {
      pv.playlist = vids.join(',');
    } else if (cfg.vid) {
      pv.playlist = cfg.vid;
    }

    const opts = {
      width: '100%',
      height: '100%',
      playerVars: pv,
      events: {
        onReady: function (ev) {
          if (player && ev.target !== player) {
            try { ev.target.mute(); ev.target.pauseVideo(); } catch (e) {}
            return;
          }
          ready = true;
          player = ev.target;
          try {
            const ifr = ev.target.getIframe && ev.target.getIframe();
            if (ifr) {
              ifr.setAttribute('allow', 'autoplay; encrypted-media; picture-in-picture');
              ifr.setAttribute('referrerpolicy', 'strict-origin-when-cross-origin');
            }
          } catch (e) {}
          try { ev.target.setLoop(true); } catch (e) {}
          if (muted || lastVol <= 0) {
            try { ev.target.mute(); } catch (e) {}
          } else {
            try { ev.target.unMute(); ev.target.setVolume(lastVol); } catch (e) {}
          }
          if (cfg.autoPlay) {
            try { ev.target.playVideo(); } catch (e) {}
          }
          notifyPlayerReady();
        },)HTML");
    Out += TEXT(R"HTML(
        onStateChange: function (ev) {
          if (player && ev.target !== player) return;
          const st = ev.data | 0;
          let vid = '', title = '';
          try {
            const vd = ev.target.getVideoData && ev.target.getVideoData();
            if (vd) { vid = vd.video_id || ''; title = vd.title || ''; }
          } catch (e) {}

          if (st === 1) {
            if (cfg.filterSad && title && SAD_RX.test(title) && sadSkips < 8) {
              sadSkips++;
              try { if (ev.target.nextVideo) ev.target.nextVideo(); } catch (e) {}
              return;
            }
            sadSkips = 0;
            skips = 0;
            if (!muted && lastVol > 0) {
              try { ev.target.unMute(); ev.target.setVolume(lastVol); } catch (e) {}
            }
          } else if (st === 0) {
            if (endTimer) clearTimeout(endTimer);
            endTimer = setTimeout(function () {
              if (!ready || player !== ev.target) return;
              try {
                if ((seedFallback || (!cfg.list && vids.length <= 1)) && (cfg.vid || vids[0])) {
                  ev.target.seekTo(0, true);
                  ev.target.playVideo();
                } else if (vids.length > 1 && ev.target.nextVideo) {
                  ev.target.nextVideo();
                } else if (ev.target.playVideoAt) {
                  ev.target.playVideoAt(0);
                }
              } catch (e) {}
            }, 900);
          }
          notifyState(st, vid, title);
        },
        onError: function (ev) {
          if (player && ev.target !== player) return;
          const code = ev.data | 0;
          let vid = '';
          try {
            const vd = ev.target.getVideoData && ev.target.getVideoData();
            if (vd) vid = vd.video_id || '';
          } catch (e) {}
          if (code === 153) {
            notifyError(code, vid);
            return;
          }
          skips++;
          let len = 0, cur = -1;
          try { const pl = ev.target.getPlaylist && ev.target.getPlaylist(); if (Array.isArray(pl)) len = pl.length; } catch (e) {}
          try { if (ev.target.getPlaylistIndex) { const ix = ev.target.getPlaylistIndex(); if (typeof ix === 'number') cur = ix; } } catch (e) {}
          const skipErr = (code === 5 || code === 100 || code === 101 || code === 150);
          const hasVids = !cfg.list && vids.length > 1;
          const maxSkips = (!cfg.list && !hasVids) ? 0 : (len > 1 ? Math.min(len, 12) : (hasVids ? Math.min(vids.length, 6) : (!cfg.vid ? 5 : 0)));
          if (skipErr && maxSkips > 0 && skips <= maxSkips) {
            const step = skips <= 4 ? 1 : (len > 30 ? Math.max(7, Math.floor(len / 12)) : 2);
            const nextIdx = len > 1 ? (((cur >= 0 ? cur : errIdx) + step) % len) : skips;
            errIdx = nextIdx;
            setTimeout(function () {
              if (!player || player !== ev.target) return;
              try {
                if (!muted && lastVol > 0) { ev.target.unMute(); ev.target.setVolume(lastVol); }
                if ((len > 1 || (!cfg.vid && !hasVids)) && ev.target.playVideoAt) ev.target.playVideoAt(nextIdx);
                else if (hasVids && ev.target.loadVideoById) ev.target.loadVideoById({ videoId: vids[skips % vids.length] });
                else if (ev.target.nextVideo) ev.target.nextVideo();
                if (ev.target.playVideo) ev.target.playVideo();
              } catch (e) {}
            }, 350);
            return;
          }
          if (cfg.vid && !seedFallback && cfg.list && ev.target && ev.target.loadVideoById) {
            seedFallback = true;
            skips = 0;
            try { ev.target.loadVideoById({ videoId: cfg.vid }); return; } catch (e) {}
          }
          notifyError(code, vid);
        }
      }
    };

    if (vids.length > 0) opts.videoId = vids[0];
    else if (cfg.vid) opts.videoId = cfg.vid;

    try {
      player = new window.YT.Player(holder, opts);
      try {
        const ifr = (player.getIframe && player.getIframe()) || document.querySelector('#player iframe');
        if (ifr) {
          ifr.setAttribute('allow', 'autoplay; encrypted-media; picture-in-picture');
          ifr.setAttribute('referrerpolicy', 'strict-origin-when-cross-origin');
        }
      } catch (e) {}
    } catch (e) {
      notifyApiError('Player init failed: ' + (e && e.message ? e.message : String(e)));
    }
  }

  window.onYouTubeIframeAPIReady = function () {
    apiReady = true;
    notifyApiReady();
    if (pendingCfg) {
      const c = pendingCfg;
      pendingCfg = null;
      createPlayer(c);
    }
  };

  window.ww3YtLoad = function (cfg) {
    if (!apiReady || !window.YT || !window.YT.Player) {
      pendingCfg = cfg;
      return;
    }
    createPlayer(cfg);
  };
  window.ww3YtSetVolume = function (v) {
    lastVol = Math.max(0, Math.min(100, v | 0));
    if (!ready || !player) return;
    try {
      if (lastVol <= 0 || muted) { player.mute(); }
      else { player.unMute(); player.setVolume(lastVol); }
    } catch (e) {}
  };
  window.ww3YtMute = function (m) {
    muted = !!m;
    if (!ready || !player) return;
    try {
      if (muted || lastVol <= 0) player.mute();
      else { player.unMute(); player.setVolume(lastVol); }
    } catch (e) {}
  };
  window.ww3YtPlay = function () {
    if (!ready || !player) return;
    try {
      if (!muted && lastVol > 0) { player.unMute(); player.setVolume(lastVol); }
      player.playVideo();
    } catch (e) {}
  };
  window.ww3YtPause = function () {
    if (!ready || !player) return;
    try { player.pauseVideo(); } catch (e) {}
  };
  window.ww3YtStop = function () {
    pendingCfg = null;
    destroyPlayer();
  };
  window.ww3YtNext = function () {
    if (!ready || !player) return;
    try {
      if (!muted && lastVol > 0) { player.unMute(); player.setVolume(lastVol); }
      player.nextVideo();
    } catch (e) {}
  };
  window.ww3YtPrev = function () {
    if (!ready || !player) return;
    try {
      if (!muted && lastVol > 0) { player.unMute(); player.setVolume(lastVol); }
      player.previousVideo();
    } catch (e) {}
  };

  const s = document.createElement('script');
  s.async = true;
  s.src = 'https://www.youtube.com/iframe_api';
  s.onerror = function () { notifyApiError('YouTube iframe_api unreachable'); };
  document.head.appendChild(s);
})();
</script>
</body>
</html>)HTML");
    return Out;
}

bool FWW3YouTubeHost::Initialize(UWW3AudioSubsystem* Owner, UWW3SoundtrackJSBridge* BridgeObj)
{
    if (bInitialized) return true;

    // Never spin up CEF in commandlets, headless runs, -NullRHI, or without a game viewport
    if (IsRunningCommandlet() || FApp::IsUnattended() || !FApp::CanEverRender() || !GEngine || !GEngine->GameViewport)
    {
        return false;
    }

    if (!StartLoopbackServer())
    {
        return false;
    }

    OwnerSubsystem = Owner;
    BoundBridge = BridgeObj;
    bPageLoaded = false;
    bNavigatedToLoopback = false;

    const FString TargetUrl = FString::Printf(TEXT("http://127.0.0.1:%u/yt.html"), BoundPort);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    // Construct with about:blank + SupportsTransparency(true) so we can BindUObject BEFORE loading yt.html
    // (eliminates BindUObject race condition and prevents opaque black CEF boxes over HUD/Menu).
    SAssignNew(BrowserWidget, SWebBrowser)
        .InitialURL(TEXT("about:blank"))
        .ShowControls(false)
        .ShowAddressBar(false)
        .ShowErrorMessage(false)
        .ShowInitialThrobber(false)
        .SupportsTransparency(true)
        .BrowserFrameRate(15)
        .BackgroundColor(FColor(7, 10, 13, 0))
        .OnLoadCompleted_Lambda([this]()
        {
            if (!bNavigatedToLoopback) return;
            const FString CurUrl = BrowserWidget.IsValid() ? BrowserWidget->GetUrl() : FString();
            if (!CurUrl.IsEmpty() && CurUrl.Equals(TEXT("about:blank"), ESearchCase::IgnoreCase))
            {
                return;
            }
            bPageLoaded = true;
            if (!PendingLoadScript.IsEmpty())
            {
                const FString ToRun = PendingLoadScript;
                PendingLoadScript.Reset();
                ExecJS(ToRun);
            }
        })
        .OnLoadError_Lambda([this]()
        {
            if (!bNavigatedToLoopback) return;
            if (UWW3AudioSubsystem* Aud = OwnerSubsystem.Get())
            {
                Aud->HandleYouTubeApiError(TEXT("Loopback page load error"));
            }
        });

    if (!BrowserWidget.IsValid())
    {
        StopLoopbackServer();
        return false;
    }

    // Bind JS bridge FIRST before navigating to the loopback YouTube harness URL
    if (BridgeObj)
    {
        BrowserWidget->BindUObject(TEXT("ww3ytbridge"), BridgeObj, true);
    }

    ViewportOverlay =
        SNew(SOverlay)
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Top)
        .Padding(FMargin(0.f, 74.f, 14.f, 0.f))
        [
            SAssignNew(FrameBox, SBox)
            .WidthOverride(1.f)
            .HeightOverride(1.f)
            [
                SAssignNew(FrameBorder, SBorder)
                .BorderImage(WhiteBrush)
                .BorderBackgroundColor(FLinearColor(0.92f, 0.76f, 0.30f, 0.85f))
                .Padding(FMargin(1.5f))
                [
                    BrowserWidget.ToSharedRef()
                ]
            ]
        ];

    GEngine->GameViewport->AddViewportWidgetContent(ViewportOverlay.ToSharedRef(), 85);
    bInitialized = true;
    bVideoExpanded = false;
    bViewportVisible = true;
    UpdateContainerLayout();

    // Now navigate to loopback yt.html with window.ue.ww3ytbridge already bound
    bNavigatedToLoopback = true;
    BrowserWidget->LoadURL(TargetUrl);
    return true;
}

void FWW3YouTubeHost::Shutdown()
{
    if (BrowserWidget.IsValid() && BoundBridge.IsValid())
    {
        BrowserWidget->UnbindUObject(TEXT("ww3ytbridge"), BoundBridge.Get(), true);
    }
    if (ViewportOverlay.IsValid() && GEngine && GEngine->GameViewport)
    {
        GEngine->GameViewport->RemoveViewportWidgetContent(ViewportOverlay.ToSharedRef());
    }
    ViewportOverlay.Reset();
    FrameBorder.Reset();
    FrameBox.Reset();
    BrowserWidget.Reset();
    PendingLoadScript.Reset();
    StopLoopbackServer();
    bInitialized = false;
    bPageLoaded = false;
    bNavigatedToLoopback = false;
    bVideoExpanded = false;
    LastSentVol = -1;
}

void FWW3YouTubeHost::UpdateContainerLayout()
{
    if (!FrameBox.IsValid() || !ViewportOverlay.IsValid()) return;

    if (bVideoExpanded && bViewportVisible)
    {
        FrameBox->SetWidthOverride(256.f);
        FrameBox->SetHeightOverride(144.f);
        FrameBox->SetRenderTransform(TOptional<FSlateRenderTransform>());
        FrameBox->SetRenderOpacity(1.0f);
        FrameBox->SetVisibility(EVisibility::Visible);
        ViewportOverlay->SetVisibility(EVisibility::SelfHitTestInvisible);
    }
    else
    {
        // Collapse & move off-screen (1x1) so CEF NEVER renders a solid black box or YouTube thumbnail over HUD/Menu
        FrameBox->SetWidthOverride(1.f);
        FrameBox->SetHeightOverride(1.f);
        FrameBox->SetRenderTransform(FSlateRenderTransform(FVector2f(10000.f, -10000.f)));
        FrameBox->SetRenderOpacity(0.0f);
        FrameBox->SetVisibility(EVisibility::Collapsed);
        ViewportOverlay->SetVisibility(EVisibility::Collapsed);
    }
}

void FWW3YouTubeHost::SetVideoExpanded(bool bExpanded)
{
    bVideoExpanded = bExpanded;
    UpdateContainerLayout();
}

void FWW3YouTubeHost::SetVisibleInViewport(bool bVisible)
{
    bViewportVisible = bVisible;
    UpdateContainerLayout();
}

void FWW3YouTubeHost::ExecJS(const FString& Script)
{
    if (!bInitialized || !BrowserWidget.IsValid()) return;
    BrowserWidget->ExecuteJavascript(Script);
}

void FWW3YouTubeHost::LoadPlaylist(const FString& PlaylistId, const FString& SeedVideoId, const TArray<FString>& VideoIds, int32 InitialVolume, bool bAutoPlay, bool bFilterSadTitles)
{
    if (!bInitialized) return;

    auto EscapeJs = [](const FString& In) -> FString
    {
        FString Out = In;
        Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
        Out.ReplaceInline(TEXT("'"), TEXT("\\'"));
        return Out;
    };

    FString VidsArray = TEXT("[");
    for (int32 i = 0; i < VideoIds.Num(); ++i)
    {
        if (i > 0) VidsArray += TEXT(",");
        VidsArray += FString::Printf(TEXT("'%s'"), *EscapeJs(VideoIds[i]));
    }
    VidsArray += TEXT("]");

    const int32 ClampedVol = FMath::Clamp(InitialVolume, 0, 100);
    LastSentVol = ClampedVol;
    const FString Script = FString::Printf(
        TEXT("window.ww3YtLoad && window.ww3YtLoad({list:'%s',vid:'%s',vids:%s,vol:%d,autoPlay:%s,filterSad:%s});"),
        *EscapeJs(PlaylistId),
        *EscapeJs(SeedVideoId),
        *VidsArray,
        ClampedVol,
        bAutoPlay ? TEXT("true") : TEXT("false"),
        bFilterSadTitles ? TEXT("true") : TEXT("false"));

    if (!bPageLoaded)
    {
        PendingLoadScript = Script;
        return;
    }
    ExecJS(Script);
}

void FWW3YouTubeHost::SetVolume(int32 Volume0To100)
{
    if (!bInitialized || !bPageLoaded) return;
    const int32 V = FMath::Clamp(Volume0To100, 0, 100);
    if (V == LastSentVol) return;
    LastSentVol = V;
    ExecJS(FString::Printf(TEXT("window.ww3YtSetVolume && window.ww3YtSetVolume(%d);"), V));
}

void FWW3YouTubeHost::SetMuted(bool bMute)
{
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(FString::Printf(TEXT("window.ww3YtMute && window.ww3YtMute(%s);"), bMute ? TEXT("true") : TEXT("false")));
}

void FWW3YouTubeHost::Play()
{
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtPlay && window.ww3YtPlay();"));
}

void FWW3YouTubeHost::Pause()
{
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtPause && window.ww3YtPause();"));
}

void FWW3YouTubeHost::Stop()
{
    PendingLoadScript.Reset();
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtStop && window.ww3YtStop();"));
}

void FWW3YouTubeHost::NextVideo()
{
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtNext && window.ww3YtNext();"));
}

void FWW3YouTubeHost::PrevVideo()
{
    if (!bInitialized || !bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtPrev && window.ww3YtPrev();"));
}
