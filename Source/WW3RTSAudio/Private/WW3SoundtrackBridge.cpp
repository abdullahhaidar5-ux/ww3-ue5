#include "WW3SoundtrackBridge.h"
#include "WW3AudioSubsystem.h"
#include "WW3RTSAudioModule.h"
#include "Async/Async.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Misc/App.h"
#include "SWebBrowser.h"
#include "WebBrowserModule.h"
#include "IWebBrowserSingleton.h"
#include "IWebBrowserWindow.h"
#include "Modules/ModuleManager.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "HttpServerModule.h"
#include "IHttpRouter.h"
#include "HttpPath.h"
#include "HttpServerResponse.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Dom/JsonObject.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SOverlay.h"
#include "Layout/Clipping.h"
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

void UWW3SoundtrackJSBridge::OnBadVideoSkipped(const FString& VideoId)
{
    if (VideoId.IsEmpty()) return;
    if (UWW3AudioSubsystem* Aud = Owner.Get())
    {
        if (IsInGameThread())
        {
            Aud->MarkYouTubeVideoBad(VideoId);
        }
        else
        {
            TWeakObjectPtr<UWW3AudioSubsystem> WeakAud(Aud);
            AsyncTask(ENamedThreads::GameThread, [WeakAud, VideoId]()
            {
                if (UWW3AudioSubsystem* A = WeakAud.Get()) A->MarkYouTubeVideoBad(VideoId);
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
                    UE_LOG(LogTemp, Display, TEXT("WW3_YT_HOST: Serving /yt.html (%d bytes)"), HtmlPayload.Len());
                    TUniquePtr<FHttpServerResponse> Resp = FHttpServerResponse::Create(HtmlPayload, TEXT("text/html; charset=utf-8"));
                    if (Resp)
                    {
                        Resp->Headers.Add(TEXT("Referrer-Policy"), { TEXT("strict-origin-when-cross-origin") });
                        Resp->Headers.Add(TEXT("Cache-Control"), { TEXT("no-store") });
                    }
                    OnComplete(MoveTemp(Resp));
                    return true;
                }));
            TWeakObjectPtr<UWW3SoundtrackJSBridge> WeakBridge(BoundBridge);
            EventRouteHandle = HttpRouter->BindRoute(
                FHttpPath(TEXT("/yt-evt")),
                EHttpServerRequestVerbs::VERB_POST,
                FHttpRequestHandler::CreateLambda([WeakBridge](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
                {
                    FUTF8ToTCHAR BodyConv(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
                    const FString BodyStr(BodyConv.Length(), BodyConv.Get());
                    TSharedPtr<FJsonObject> Obj;
                    const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyStr);
                    if (FJsonSerializer::Deserialize(Reader, Obj) && Obj.IsValid())
                    {
                        FString Ev;
                        Obj->TryGetStringField(TEXT("ev"), Ev);
                        if (UWW3SoundtrackJSBridge* Br = WeakBridge.Get())
                        {
                            if (Ev == TEXT("api"))
                            {
                                Br->OnApiReady();
                            }
                            else if (Ev == TEXT("ready"))
                            {
                                Br->OnPlayerReady();
                            }
                            else if (Ev == TEXT("state"))
                            {
                                int32 St = -1;
                                FString Vid, Title;
                                Obj->TryGetNumberField(TEXT("st"), St);
                                Obj->TryGetStringField(TEXT("vid"), Vid);
                                Obj->TryGetStringField(TEXT("title"), Title);
                                Br->OnStateChange(St, Vid, Title);
                            }
                            else if (Ev == TEXT("err"))
                            {
                                int32 Code = 0;
                                FString Vid;
                                Obj->TryGetNumberField(TEXT("code"), Code);
                                Obj->TryGetStringField(TEXT("vid"), Vid);
                                Br->OnPlayerError(Code, Vid);
                            }
                            else if (Ev == TEXT("apierr"))
                            {
                                FString Reason;
                                Obj->TryGetStringField(TEXT("reason"), Reason);
                                Br->OnApiError(Reason);
                            }
                            else if (Ev == TEXT("badvid"))
                            {
                                FString Vid;
                                Obj->TryGetStringField(TEXT("vid"), Vid);
                                Br->OnBadVideoSkipped(Vid);
                            }
                        }
                    }
                    TUniquePtr<FHttpServerResponse> Resp = FHttpServerResponse::Create(TEXT("ok"), TEXT("text/plain"));
                    if (Resp) Resp->Headers.Add(TEXT("Cache-Control"), { TEXT("no-store") });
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
    if (HttpRouter.IsValid())
    {
        if (RouteHandle.IsValid()) HttpRouter->UnbindRoute(RouteHandle);
        if (EventRouteHandle.IsValid()) HttpRouter->UnbindRoute(EventRouteHandle);
    }
    RouteHandle.Reset();
    EventRouteHandle.Reset();
    HttpRouter.Reset();
    BoundPort = 0;
}

FString FWW3YouTubeHost::BuildPlayerHtml() const
{
    // Persistent Dual-Deck YouTube IFrame Player API harness (playerA & playerB) with
    // zero-dead-air 2.2s equal-power (sin/cos) crossfades, sad-title filtering,
    // unavailable track auto-skipping, seed fallback, and C++ HTTP/UObject callbacks.
    FString Out = TEXT(R"HTML(<!doctype html>
<html>
<head>
<meta charset="utf-8">
<meta name="referrer" content="strict-origin-when-cross-origin">
<style>
  html, body { margin: 0; padding: 0; width: 100%; height: 100%; overflow: hidden; background: transparent; position: relative; }
  #playerWrap { position: relative; width: 100%; height: 100%; background: #070a0d; overflow: hidden; }
  .yt-deck { position: absolute; left: 0; top: 0; width: 100%; height: 100%; border: 0; opacity: 0; pointer-events: none; z-index: 1; }
  .yt-deck.active { opacity: 1; pointer-events: auto; z-index: 2; }
  .yt-deck iframe { width: 100%; height: 100%; border: 0; display: block; }
</style>
</head>
<body>
<div id="playerWrap">
  <div id="playerA" class="yt-deck active"></div>
  <div id="playerB" class="yt-deck"></div>
</div>
<script>
(function () {
  'use strict';
  const SAD_RX = /حزين|حزينة|حزنه|مبكي|مبكية|بكاء|بكية|نعي|دموع|فقدك|مصيبة|لطمية حزين|مؤثر|مؤثرة|\bsad\b|\bcry(?:ing)?\b|\bweep(?:ing)?\b|\bmourn(?:ing)?\b|\blament\b|\belegy\b|\bsorrow\b|\bheartbreak\b/i;

  function makeDeck(idx, elId) {
    return {
      idx: idx,
      elId: elId,
      player: null,
      ready: false,
      playing: false,
      cfg: null,
      startMuted: false,
      pendingLoad: null,
      prevVid: '',
      awaitingNewPlay: false,
      sawTransition: false,
      loadConfirmed: false,
      loadRequestedAtMs: 0,
      skips: 0,
      errIdx: 0,
      sadSkips: 0,
      seedFallback: false,
      endTimer: null,
      lastAppliedVol: -1,
      isMuted: false
    };
  }

  let apiReady = false;
  const decks = [makeDeck(0, 'playerA'), makeDeck(1, 'playerB')];
  let activeIdx = 0;
  let masterVol = 50;
  let muted = false;
  let pendingCfg = null;
  let xfade = null;
  let pendingXfade = null;
  const badVids = new Set();

  function filterPlayableVids(arr) {
    const clean = Array.isArray(arr) ? arr.filter(Boolean) : [];
    if (clean.length <= 1) return clean;
    const filtered = clean.filter(function (v) { return !badVids.has(v); });
    return filtered.length > 0 ? filtered : clean;
  }

  function sendEvt(payload) {
    try {
      fetch('/yt-evt', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload)
      }).catch(function () {});
    } catch (e) {}
  }
  function notifyApiReady() { sendEvt({ ev: 'api' }); }
  function notifyPlayerReady() { sendEvt({ ev: 'ready' }); }
  function notifyState(st, vid, title) {
    sendEvt({ ev: 'state', st: st | 0, vid: String(vid || ''), title: String(title || '') });
  }
  function notifyError(code, vid) {
    sendEvt({ ev: 'err', code: code | 0, vid: String(vid || '') });
  }
  function notifyApiError(reason) {
    sendEvt({ ev: 'apierr', reason: String(reason || 'unknown') });
  }
  function notifyBadVideo(vid) {
    if (!vid) return;
    badVids.add(String(vid));
    sendEvt({ ev: 'badvid', vid: String(vid) });
  }

  function setActiveDeckDom(idx) {
    for (let i = 0; i < decks.length; i++) {
      const el = document.getElementById(decks[i].elId);
      if (!el) continue;
      if (i === idx) el.classList.add('active');
      else el.classList.remove('active');
    }
  }

  function applyDeckAudio(deck, volInt) {
    if (!deck || !deck.ready || !deck.player) return;
    const v = Math.max(0, Math.min(100, volInt | 0));
    try {
      if (muted || v <= 0) {
        if (!deck.isMuted || deck.lastAppliedVol !== 0) {
          deck.player.mute();
          deck.player.setVolume(0);
          deck.isMuted = true;
          deck.lastAppliedVol = 0;
        }
      } else {
        if (deck.isMuted) {
          deck.player.unMute();
          deck.isMuted = false;
        }
        if (deck.lastAppliedVol !== v) {
          deck.player.setVolume(v);
          deck.lastAppliedVol = v;
        }
      }
    } catch (e) {}
  }

  function pauseAndMuteDeck(deck) {
    if (!deck) return;
    if (deck.endTimer) { clearTimeout(deck.endTimer); deck.endTimer = null; }
    deck.playing = false;
    deck.awaitingNewPlay = false;
    deck.loadConfirmed = false;
    deck.pendingLoad = null;
    if (!deck.ready || !deck.player) return;
    try {
      deck.player.mute();
      deck.player.setVolume(0);
      deck.player.pauseVideo();
      deck.isMuted = true;
      deck.lastAppliedVol = 0;
    } catch (e) {}
  }

  function cancelPendingXfade() {
    if (pendingXfade) {
      const targetDeck = decks[pendingXfade.toIdx];
      pendingXfade = null;
      if (targetDeck && targetDeck !== decks[activeIdx]) {
        pauseAndMuteDeck(targetDeck);
      }
    }
    if (!xfade) {
      const standbyDeck = decks[1 - activeIdx];
      if (standbyDeck && standbyDeck !== decks[activeIdx]) {
        pauseAndMuteDeck(standbyDeck);
      }
    }
  }

  function finishCrossfade(pauseOld) {
    if (!xfade) return;
    if (xfade.timerId) { clearInterval(xfade.timerId); xfade.timerId = null; }
    const fromDeck = decks[xfade.fromIdx];
    const toDeck = decks[xfade.toIdx];
    activeIdx = xfade.toIdx;
    xfade = null;
    setActiveDeckDom(activeIdx);
    if (pauseOld && fromDeck && fromDeck !== toDeck) {
      pauseAndMuteDeck(fromDeck);
    }
    applyDeckAudio(toDeck, masterVol);
  }

  function stepCrossfade() {
    if (!xfade) return;
    const elapsed = performance.now() - xfade.startMs;
    const t = Math.max(0, Math.min(1, elapsed / xfade.durationMs));
    const gainIn = Math.sin(t * Math.PI * 0.5);
    const gainOut = Math.cos(t * Math.PI * 0.5);
    applyDeckAudio(decks[xfade.toIdx], Math.round(masterVol * gainIn));
    applyDeckAudio(decks[xfade.fromIdx], Math.round(masterVol * gainOut));
    if (t >= 0.5) setActiveDeckDom(xfade.toIdx);
    if (t >= 1) {
      finishCrossfade(true);
    }
  }

  function beginCrossfade(fromIdx, toIdx, durationMs) {
    if (xfade && xfade.timerId) clearInterval(xfade.timerId);
    const dur = Math.max(250, durationMs || 2200);
    xfade = { fromIdx: fromIdx, toIdx: toIdx, startMs: performance.now(), durationMs: dur, timerId: null };
    applyDeckAudio(decks[toIdx], 0);
    applyDeckAudio(decks[fromIdx], masterVol);
    xfade.timerId = setInterval(stepCrossfade, 50);
  }
)HTML");
    Out += TEXT(R"HTML(
  function loadMediaOnExistingDeck(deck, cfg, startMuted) {
    if (!deck || !deck.player || !deck.ready) return;
    if (deck.endTimer) { clearTimeout(deck.endTimer); deck.endTimer = null; }
    deck.cfg = cfg;
    deck.startMuted = !!startMuted;
    deck.skips = 0;
    deck.errIdx = 0;
    deck.sadSkips = 0;
    deck.seedFallback = false;
    deck.prevVid = '';
    try {
      const vd = deck.player.getVideoData && deck.player.getVideoData();
      if (vd && vd.video_id) deck.prevVid = vd.video_id;
    } catch (e) {}
    deck.awaitingNewPlay = true;
    deck.sawTransition = false;
    deck.loadConfirmed = false;
    deck.loadRequestedAtMs = performance.now();

    if (deck.startMuted) {
      try {
        deck.player.mute();
        deck.player.setVolume(0);
        deck.isMuted = true;
        deck.lastAppliedVol = 0;
      } catch (e) {}
    } else {
      deck.lastAppliedVol = -1;
      applyDeckAudio(deck, masterVol);
    }

    const vids = filterPlayableVids(cfg.vids);
    try { deck.player.setLoop(true); } catch (e) {}
    try {
      if (cfg.list) {
        deck.player.loadPlaylist({ list: cfg.list, listType: 'playlist', index: 0 });
      } else if (vids.length > 1) {
        deck.player.loadPlaylist(vids, 0);
      } else if (vids.length === 1) {
        deck.player.loadVideoById({ videoId: vids[0] });
      } else if (cfg.vid) {
        deck.player.loadVideoById({ videoId: cfg.vid });
      }
      if (cfg.autoPlay !== false) {
        deck.player.playVideo();
      }
    } catch (e) {}
  }

  function initOrLoadDeck(deck, cfg, startMuted) {
    if (!window.YT || !window.YT.Player) {
      pendingCfg = cfg;
      return;
    }
    if (deck.player) {
      if (deck.ready) {
        loadMediaOnExistingDeck(deck, cfg, startMuted);
      } else {
        deck.pendingLoad = { cfg: cfg, startMuted: !!startMuted };
      }
      return;
    }

    deck.cfg = cfg;
    deck.startMuted = !!startMuted;
    deck.skips = 0;
    deck.errIdx = 0;
    deck.sadSkips = 0;
    deck.seedFallback = false;
    deck.prevVid = '';
    deck.awaitingNewPlay = true;
    deck.sawTransition = true;
    deck.loadConfirmed = true;
    deck.loadRequestedAtMs = performance.now();

    const host = document.getElementById(deck.elId);
    if (!host) return;
    host.innerHTML = '';
    const holder = document.createElement('div');
    holder.id = deck.elId + '_frame';
    holder.style.width = '100%';
    holder.style.height = '100%';
    host.appendChild(holder);

    const vids = filterPlayableVids(cfg.vids);
    const pv = {
      autoplay: cfg.autoPlay !== false ? 1 : 0,
      controls: 1,
      loop: 1,
      rel: 0,
      modestbranding: 1,
      playsinline: 1,
      enablejsapi: 1,
      origin: location.origin
    };
    let singleVideoId = '';
    if (cfg.list) {
      pv.listType = 'playlist';
      pv.list = cfg.list;
    } else if (vids.length > 1) {
      pv.playlist = vids.join(',');
    } else if (vids.length === 1) {
      singleVideoId = vids[0];
    } else if (cfg.vid) {
      singleVideoId = cfg.vid;
    }

    const opts = {
      width: '100%',
      height: '100%',
      playerVars: pv,
      events: {
        onReady: function (ev) {
          deck.ready = true;
          deck.player = ev.target;
          try {
            const ifr = ev.target.getIframe && ev.target.getIframe();
            if (ifr) {
              ifr.setAttribute('allow', 'autoplay; encrypted-media; picture-in-picture');
              ifr.setAttribute('referrerpolicy', 'strict-origin-when-cross-origin');
            }
          } catch (e) {}
          try { ev.target.setLoop(true); } catch (e) {}

          if (deck.pendingLoad) {
            const pl = deck.pendingLoad;
            deck.pendingLoad = null;
            const stillNeeded = (deck.idx === activeIdx) || (pendingXfade && pendingXfade.toIdx === deck.idx);
            if (stillNeeded) {
              loadMediaOnExistingDeck(deck, pl.cfg, pl.startMuted);
            } else {
              pauseAndMuteDeck(deck);
            }
          } else if (deck.idx !== activeIdx && !(pendingXfade && pendingXfade.toIdx === deck.idx)) {
            pauseAndMuteDeck(deck);
          } else {
            if (deck.startMuted || muted || masterVol <= 0) {
              try { ev.target.mute(); ev.target.setVolume(0); deck.isMuted = true; deck.lastAppliedVol = 0; } catch (e) {}
            } else {
              try { ev.target.unMute(); ev.target.setVolume(masterVol); deck.isMuted = false; deck.lastAppliedVol = masterVol; } catch (e) {}
            }
            if (deck.cfg && deck.cfg.autoPlay !== false) {
              try { ev.target.playVideo(); } catch (e) {}
            }
          }
          if (deck.idx === activeIdx || (pendingXfade && pendingXfade.toIdx === deck.idx)) {
            notifyPlayerReady();
          }
        },
)HTML");
    Out += TEXT(R"HTML(
        onStateChange: function (ev) {
          if (deck.player && ev.target !== deck.player) return;
          const st = ev.data | 0;
          const c = deck.cfg || {};
          const cVids = filterPlayableVids(c.vids);
          let vid = '', title = '';
          try {
            const vd = ev.target.getVideoData && ev.target.getVideoData();
            if (vd) { vid = vd.video_id || ''; title = vd.title || ''; }
          } catch (e) {}

          if (deck.endTimer && (st === 1 || st === 3)) {
            clearTimeout(deck.endTimer);
            deck.endTimer = null;
          }
          if (vid && (!deck.prevVid || vid !== deck.prevVid)) {
            deck.loadConfirmed = true;
          }
          if (st === -1 || st === 3 || st === 5 || (vid && vid !== deck.prevVid)) {
            deck.sawTransition = true;
          }
          deck.playing = (st === 1);

          const isPendingTarget = !!(pendingXfade && pendingXfade.toIdx === deck.idx);
          const isActiveLogical = xfade ? (xfade.toIdx === deck.idx) : (activeIdx === deck.idx);

          // Pre-playback sad/funeral title filter: skip BEFORE audio becomes audible (during CUED/BUFFERING or muted standby)
          if (c.filterSad && title && SAD_RX.test(title) && deck.sadSkips < 8 && (st === 5 || st === 3 || st === 1)) {
            deck.sadSkips++;
            if (vid) notifyBadVideo(vid);
            try {
              ev.target.mute();
              deck.isMuted = true;
              deck.lastAppliedVol = 0;
              if (ev.target.nextVideo) ev.target.nextVideo();
            } catch (e) {}
            return;
          }

          if (st === 1) {
            deck.sadSkips = 0;
            deck.skips = 0;

            if (isPendingTarget) {
              const expectedFirst = cVids.length > 0 ? cVids[0] : (c.vid || '');
              const sameVidIntentional = !!(deck.prevVid && expectedFirst && expectedFirst === deck.prevVid && (performance.now() - deck.loadRequestedAtMs > 900));
              const readyForSwap = deck.loadConfirmed || !deck.prevVid || (vid && vid !== deck.prevVid) || sameVidIntentional;
              if (!readyForSwap) return;
              const px = pendingXfade;
              pendingXfade = null;
              deck.awaitingNewPlay = false;
              deck.startMuted = false;
              beginCrossfade(px.fromIdx, deck.idx, px.durationMs);
              notifyState(st, vid, title);
              return;
            }

            if (isActiveLogical) {
              deck.awaitingNewPlay = false;
              if (!xfade) {
                deck.lastAppliedVol = -1;
                applyDeckAudio(deck, masterVol);
              }
              notifyState(st, vid, title);
            }
            return;
          }

          if (isPendingTarget) {
            if (st === -1 || st === 5) {
              try { ev.target.mute(); ev.target.playVideo(); } catch (e) {}
            }
            return;
          }

          if (!isActiveLogical) return;

          if (st === 0) {
            if (deck.endTimer) clearTimeout(deck.endTimer);
            deck.endTimer = setTimeout(function () {
              deck.endTimer = null;
              if (!deck.ready || deck.player !== ev.target) return;
              if (xfade ? (xfade.toIdx !== deck.idx) : (activeIdx !== deck.idx)) return;
              if (deck.playing) return;
              try {
                if ((deck.seedFallback || (!c.list && cVids.length <= 1)) && (c.vid || cVids[0])) {
                  ev.target.seekTo(0, true);
                  ev.target.playVideo();
                } else if (cVids.length > 1 && ev.target.nextVideo) {
                  ev.target.nextVideo();
                } else if (ev.target.playVideoAt) {
                  ev.target.playVideoAt(0);
                }
              } catch (e) {}
            }, 250);
          }
          notifyState(st, vid, title);
        },
        onError: function (ev) {
          if (deck.player && ev.target !== deck.player) return;
          const code = ev.data | 0;
          const c = deck.cfg || {};
          const cVids = filterPlayableVids(c.vids);
          let vid = '';
          try {
            const vd = ev.target.getVideoData && ev.target.getVideoData();
            if (vd) vid = vd.video_id || '';
          } catch (e) {}

          if (vid) notifyBadVideo(vid);

          const isPendingTarget = !!(pendingXfade && pendingXfade.toIdx === deck.idx);
          const isActiveLogical = xfade ? (xfade.toIdx === deck.idx) : (activeIdx === deck.idx);
          if (!isPendingTarget && !isActiveLogical) return;

          if (code === 153) {
            if (isPendingTarget) { pendingXfade = null; pauseAndMuteDeck(deck); }
            notifyError(code, vid);
            return;
          }
          deck.skips++;
          let len = 0, cur = -1;
          try { const pl = ev.target.getPlaylist && ev.target.getPlaylist(); if (Array.isArray(pl)) len = pl.length; } catch (e) {}
          try { if (ev.target.getPlaylistIndex) { const ix = ev.target.getPlaylistIndex(); if (typeof ix === 'number') cur = ix; } } catch (e) {}
          const skipErr = (code === 5 || code === 100 || code === 101 || code === 150);
          const hasVids = !c.list && cVids.length > 1;
          const maxSkips = (!c.list && !hasVids) ? 0 : (len > 1 ? Math.min(len, 12) : (hasVids ? Math.min(cVids.length, 6) : (!c.vid ? 5 : 0)));
          if (skipErr && maxSkips > 0 && deck.skips <= maxSkips) {
            const step = deck.skips <= 4 ? 1 : (len > 30 ? Math.max(7, Math.floor(len / 12)) : 2);
            const nextIdx = len > 1 ? (((cur >= 0 ? cur : deck.errIdx) + step) % len) : deck.skips;
            deck.errIdx = nextIdx;
            setTimeout(function () {
              if (!deck.player || deck.player !== ev.target) return;
              try {
                if (!deck.startMuted && !muted && masterVol > 0) {
                  ev.target.unMute();
                  ev.target.setVolume(masterVol);
                }
                if ((len > 1 || (!c.vid && !hasVids)) && ev.target.playVideoAt) ev.target.playVideoAt(nextIdx);
                else if (hasVids && ev.target.loadVideoById) ev.target.loadVideoById({ videoId: cVids[deck.skips % cVids.length] });
                else if (ev.target.nextVideo) ev.target.nextVideo();
                if (ev.target.playVideo) ev.target.playVideo();
              } catch (e) {}
            }, 350);
            return;
          }
          if (c.vid && !deck.seedFallback && c.list && ev.target && ev.target.loadVideoById) {
            deck.seedFallback = true;
            deck.skips = 0;
            try { ev.target.loadVideoById({ videoId: c.vid }); return; } catch (e) {}
          }
          if (isPendingTarget) {
            pendingXfade = null;
            pauseAndMuteDeck(deck);
            return;
          }
          notifyError(code, vid);
        }
      }
    };

    if (singleVideoId) opts.videoId = singleVideoId;

    try {
      deck.player = new window.YT.Player(holder, opts);
      try {
        const ifr = (deck.player.getIframe && deck.player.getIframe()) || host.querySelector('iframe');
        if (ifr) {
          ifr.setAttribute('allow', 'autoplay; encrypted-media; picture-in-picture');
          ifr.setAttribute('referrerpolicy', 'strict-origin-when-cross-origin');
        }
      } catch (e) {}
    } catch (e) {
      notifyApiError('Player init failed: ' + (e && e.message ? e.message : String(e)));
    }
  }
)HTML");
    Out += TEXT(R"HTML(
  window.onYouTubeIframeAPIReady = function () {
    apiReady = true;
    notifyApiReady();
    if (pendingCfg) {
      const c = pendingCfg;
      pendingCfg = null;
      if (c.crossfade) window.ww3YtCrossfade(c);
      else window.ww3YtLoad(c);
    }
  };

  window.ww3YtCancelPendingXfade = cancelPendingXfade;
  window.cancelPendingXfade = cancelPendingXfade;

  window.ww3YtCrossfade = function (cfg) {
    if (cfg && cfg.vol != null) {
      masterVol = Math.max(0, Math.min(100, cfg.vol | 0));
    }
    if (!apiReady || !window.YT || !window.YT.Player) {
      pendingCfg = cfg;
      return;
    }
    if (xfade) {
      finishCrossfade(true);
    }
    const activeDeck = decks[activeIdx];
    if (!activeDeck || !activeDeck.ready || !activeDeck.playing) {
      pendingXfade = null;
      pauseAndMuteDeck(decks[1 - activeIdx]);
      setActiveDeckDom(activeIdx);
      initOrLoadDeck(activeDeck, cfg, false);
      return;
    }
    const standbyIdx = 1 - activeIdx;
    pendingXfade = {
      fromIdx: activeIdx,
      toIdx: standbyIdx,
      durationMs: (cfg && cfg.xfadeMs > 0) ? cfg.xfadeMs : 2200
    };
    initOrLoadDeck(decks[standbyIdx], cfg, true);
  };

  window.ww3YtLoad = function (cfg) {
    if (cfg && cfg.vol != null) {
      masterVol = Math.max(0, Math.min(100, cfg.vol | 0));
    }
    if (!apiReady || !window.YT || !window.YT.Player) {
      pendingCfg = cfg;
      return;
    }
    const activeDeck = decks[activeIdx];
    if (cfg && cfg.crossfade !== false && activeDeck && activeDeck.ready && activeDeck.playing) {
      window.ww3YtCrossfade(cfg);
      return;
    }
    if (xfade) finishCrossfade(true);
    pendingXfade = null;
    pauseAndMuteDeck(decks[1 - activeIdx]);
    setActiveDeckDom(activeIdx);
    initOrLoadDeck(decks[activeIdx], cfg, false);
  };

  window.ww3YtSetVolume = function (v) {
    masterVol = Math.max(0, Math.min(100, v | 0));
    if (xfade) {
      stepCrossfade();
      return;
    }
    applyDeckAudio(decks[activeIdx], masterVol);
  };

  window.ww3YtMute = function (m) {
    muted = !!m;
    if (xfade) {
      stepCrossfade();
      return;
    }
    applyDeckAudio(decks[activeIdx], masterVol);
  };

  window.ww3YtPlay = function () {
    const d = decks[xfade ? xfade.toIdx : activeIdx];
    if (!d || !d.ready || !d.player) return;
    try {
      applyDeckAudio(d, masterVol);
      d.player.playVideo();
    } catch (e) {}
  };

  window.ww3YtPause = function () {
    if (xfade) finishCrossfade(true);
    pendingXfade = null;
    pauseAndMuteDeck(decks[0]);
    pauseAndMuteDeck(decks[1]);
  };

  window.ww3YtStop = function () {
    pendingCfg = null;
    if (xfade) finishCrossfade(true);
    pendingXfade = null;
    pauseAndMuteDeck(decks[0]);
    pauseAndMuteDeck(decks[1]);
  };

  window.ww3YtNext = function () {
    if (xfade) finishCrossfade(true);
    const d = decks[activeIdx];
    if (!d || !d.ready || !d.player) return;
    try {
      applyDeckAudio(d, masterVol);
      d.player.nextVideo();
    } catch (e) {}
  };

  window.ww3YtPrev = function () {
    if (xfade) finishCrossfade(true);
    const d = decks[activeIdx];
    if (!d || !d.ready || !d.player) return;
    try {
      applyDeckAudio(d, masterVol);
      d.player.previousVideo();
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

    OwnerSubsystem = Owner;
    BoundBridge = BridgeObj;
    bPageLoaded = false;
    bNavigatedToLoopback = false;

    if (!StartLoopbackServer())
    {
        return false;
    }

    IWebBrowserModule& WebBrowserMod = FModuleManager::LoadModuleChecked<IWebBrowserModule>(TEXT("WebBrowser"));
    IWebBrowserSingleton* WebSingleton = WebBrowserMod.GetSingleton();
    UE_LOG(LogTemp, Display, TEXT("WW3_YT_HOST: WebBrowser module loaded (Singleton=%d)"), WebSingleton != nullptr ? 1 : 0);
    if (!WebSingleton)
    {
        StopLoopbackServer();
        return false;
    }

    const FString TargetUrl = FString::Printf(TEXT("http://127.0.0.1:%u/yt.html"), BoundPort);
    const FSlateBrush* WhiteBrush = FCoreStyle::Get().GetBrush("WhiteBrush");

    FCreateBrowserWindowSettings CreateSettings;
    CreateSettings.InitialURL = TEXT("about:blank");
    CreateSettings.bUseTransparency = true;
    CreateSettings.bShowErrorMessage = false;
    CreateSettings.BrowserFrameRate = 15;
    CreateSettings.ContentsToLoad = FString();
    CreateSettings.BackgroundColor = FColor(7, 10, 13, 0);
    BrowserWindow = WebSingleton->CreateBrowserWindow(CreateSettings);
    if (!BrowserWindow.IsValid())
    {
        UE_LOG(LogTemp, Warning, TEXT("WW3_YT_HOST: CreateBrowserWindow returned null"));
        StopLoopbackServer();
        return false;
    }

    // Construct with pre-created BrowserWindow + about:blank so we can BindUObject and send trusted mouse gestures
    SAssignNew(BrowserWidget, SWebBrowser, BrowserWindow)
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
            UE_LOG(LogTemp, Display, TEXT("WW3_YT_HOST: Loopback page loaded (%s)"), *CurUrl);
            if (!PendingLoadScript.IsEmpty())
            {
                const FString ToRun = PendingLoadScript;
                PendingLoadScript.Reset();
                ExecJS(ToRun);
            }
        })
        .OnConsoleMessage_Lambda([](const FString& Message, const FString& Source, int32 Line, EWebBrowserConsoleLogSeverity Severity)
        {
            UE_LOG(LogTemp, Display, TEXT("WW3_YT_JS[%d]: %s (%s:%d)"), static_cast<int32>(Severity), *Message, *Source, Line);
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
            SAssignNew(ClipBox, SBox)
            .Clipping(EWidgetClipping::ClipToBoundsAlways)
            .WidthOverride(1.f)
            .HeightOverride(1.f)
            [
                SAssignNew(FrameBox, SBox)
                .WidthOverride(200.f)
                .HeightOverride(112.f)
                [
                    SAssignNew(FrameBorder, SBorder)
                    .BorderImage(WhiteBrush)
                    .BorderBackgroundColor(FLinearColor(0.92f, 0.76f, 0.30f, 0.85f))
                    .Padding(FMargin(1.5f))
                    [
                        BrowserWidget.ToSharedRef()
                    ]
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
    ClipBox.Reset();
    BrowserWidget.Reset();
    BrowserWindow.Reset();
    PendingLoadScript.Reset();
    StopLoopbackServer();
    bInitialized = false;
    bPageLoaded = false;
    bNavigatedToLoopback = false;
    bVideoExpanded = false;
    LastSentVol = -1;
    LastSentMuted = -1;
}

void FWW3YouTubeHost::UpdateContainerLayout()
{
    if (!ClipBox.IsValid() || !FrameBox.IsValid() || !ViewportOverlay.IsValid()) return;

    if (bVideoExpanded && bViewportVisible)
    {
        ClipBox->SetClipping(EWidgetClipping::ClipToBoundsAlways);
        ClipBox->SetWidthOverride(256.f);
        ClipBox->SetHeightOverride(144.f);
        ClipBox->SetVisibility(EVisibility::SelfHitTestInvisible);

        FrameBox->SetWidthOverride(256.f);
        FrameBox->SetHeightOverride(144.f);
        FrameBox->SetRenderTransform(TOptional<FSlateRenderTransform>());
        FrameBox->SetRenderOpacity(1.0f);
        if (FrameBorder.IsValid())
        {
            FrameBorder->SetBorderBackgroundColor(FLinearColor(0.92f, 0.76f, 0.30f, 0.85f));
        }
        FrameBox->SetVisibility(EVisibility::Visible);
        ViewportOverlay->SetVisibility(EVisibility::SelfHitTestInvisible);
    }
    else
    {
        // Keep inner FrameBox at 200x112 with HitTestInvisible + tiny opacity so CEF3 gets full layout, OnPaint ticks,
        // and YouTube autoplay works, while ClipBox clips via GPU scissor rect to 1x1px so zero ghost thumbnail is visible.
        ClipBox->SetClipping(EWidgetClipping::ClipToBoundsAlways);
        ClipBox->SetWidthOverride(1.f);
        ClipBox->SetHeightOverride(1.f);
        ClipBox->SetVisibility(EVisibility::HitTestInvisible);

        FrameBox->SetWidthOverride(200.f);
        FrameBox->SetHeightOverride(112.f);
        FrameBox->SetRenderTransform(TOptional<FSlateRenderTransform>());
        FrameBox->SetRenderOpacity(0.01f);
        if (FrameBorder.IsValid())
        {
            FrameBorder->SetBorderBackgroundColor(FLinearColor::Transparent);
        }
        FrameBox->SetVisibility(EVisibility::HitTestInvisible);
        ViewportOverlay->SetVisibility(EVisibility::SelfHitTestInvisible);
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
    LastSentMuted = -1;
    const FString Script = FString::Printf(
        TEXT("window.ww3YtLoad && window.ww3YtLoad({list:'%s',vid:'%s',vids:%s,vol:%d,autoPlay:%s,filterSad:%s,crossfade:true,xfadeMs:2200});"),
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

void FWW3YouTubeHost::CrossfadeToPlaylist(const FString& SlotKey, const TArray<FString>& VideoIds, int32 TargetVolume, float CrossfadeSec, const FString& PlaylistId, const FString& SeedVideoId, bool bFilterSadTitles)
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

    const FString EffectiveSeed = !SeedVideoId.IsEmpty() ? SeedVideoId : (VideoIds.Num() > 0 ? VideoIds[0] : FString());
    const int32 ClampedVol = FMath::Clamp(TargetVolume, 0, 100);
    const int32 XfadeMs = FMath::Clamp(FMath::RoundToInt(CrossfadeSec * 1000.f), 250, 6000);
    LastSentVol = ClampedVol;
    LastSentMuted = -1;

    const FString Script = FString::Printf(
        TEXT("window.ww3YtCrossfade && window.ww3YtCrossfade({slot:'%s',list:'%s',vid:'%s',vids:%s,vol:%d,autoPlay:true,filterSad:%s,crossfade:true,xfadeMs:%d});"),
        *EscapeJs(SlotKey),
        *EscapeJs(PlaylistId),
        *EscapeJs(EffectiveSeed),
        *VidsArray,
        ClampedVol,
        bFilterSadTitles ? TEXT("true") : TEXT("false"),
        XfadeMs);

    if (!bPageLoaded)
    {
        PendingLoadScript = Script;
        return;
    }
    ExecJS(Script);
}

void FWW3YouTubeHost::CancelPendingCrossfade()
{
    if (!bInitialized) return;
    if (!PendingLoadScript.IsEmpty() && PendingLoadScript.Contains(TEXT("ww3YtCrossfade")))
    {
        PendingLoadScript.Reset();
    }
    if (!bPageLoaded) return;
    ExecJS(TEXT("window.ww3YtCancelPendingXfade && window.ww3YtCancelPendingXfade();"));
}

void FWW3YouTubeHost::SetVolume(int32 Volume0To100, bool bForce)
{
    if (!bInitialized || !bPageLoaded) return;
    const int32 V = FMath::Clamp(Volume0To100, 0, 100);
    if (!bForce && V == LastSentVol) return;
    LastSentVol = V;
    ExecJS(FString::Printf(TEXT("window.ww3YtSetVolume && window.ww3YtSetVolume(%d);"), V));
}

void FWW3YouTubeHost::SetMuted(bool bMute)
{
    if (!bInitialized || !bPageLoaded) return;
    const int8 MuteVal = bMute ? 1 : 0;
    if (MuteVal == LastSentMuted) return;
    LastSentMuted = MuteVal;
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
    LastSentVol = -1;
    LastSentMuted = -1;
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

void FWW3YouTubeHost::TriggerAutoplayGesture()
{
    if (!bInitialized || !BrowserWindow.IsValid() || !BrowserWidget.IsValid()) return;

    // Deliver a trusted Chromium mouse click at the center of the 200x112 FrameBox (100, 56)
    // so CEF3 grants media autoplay user-activation even while ClipBox clips visual output to 1x1.
    const FGeometry FrameGeo = FrameBox.IsValid() ? FrameBox->GetCachedGeometry() : BrowserWidget->GetCachedGeometry();
    const FVector2D LocalSize = FrameGeo.GetLocalSize().IsNearlyZero() ? FVector2D(200.0, 112.0) : FVector2D(FrameGeo.GetLocalSize());
    const FVector2D AbsPos = FrameGeo.LocalToAbsolute(LocalSize * 0.5);
    TSet<FKey> Pressed;
    Pressed.Add(EKeys::LeftMouseButton);
    const FPointerEvent DownEvt(0, AbsPos, AbsPos, Pressed, EKeys::LeftMouseButton, 0.f, FModifierKeysState());
    const FPointerEvent UpEvt(0, AbsPos, AbsPos, TSet<FKey>(), EKeys::LeftMouseButton, 0.f, FModifierKeysState());
    BrowserWindow->OnMouseButtonDown(FrameGeo, DownEvt, false);
    BrowserWindow->OnMouseButtonUp(FrameGeo, UpEvt, false);
    UE_LOG(LogTemp, Display, TEXT("WW3_YT_HOST: Sent Chromium autoplay activation gesture (%.0fx%.0f)"), LocalSize.X, LocalSize.Y);
}
