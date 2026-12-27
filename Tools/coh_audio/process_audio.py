#!/usr/bin/env python3
"""
Company of Heroes / Modern Warfare combat audio DSP pipeline for WW3 (UE 5.8).

Reads CC0 source recordings from C:\\WW3_Build\\_Staging\\CC0\\audio\\, slices
multi-shot recordings via onset detection, trims/fades, loudness-normalises
(BS.1770 K-weighted active loudness, ~-18 LUFS for one-shots), derives missing
acoustic layers with DSP (distant desert-slapback tail, mech click, supersonic
crack/whiz, pitched heavy tank engine + rhythmic track clank, bullet impacts),
and exports 48 kHz 16-bit PCM WAVs (mono one-shots, stereo seamless loops) plus
out/INDEX.json.

Usage (Blender 5.3 Python has numpy; ffmpeg must be on PATH):
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" Tools/coh_audio/process_audio.py
"""

from __future__ import annotations

import argparse
import json
import math
import os
import subprocess
import sys
import wave
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np

SR = 48000
TWO_PI = 2.0 * math.pi


# ---------------------------------------------------------------------------
# I/O helpers (ffmpeg decode, PCM16 WAV write)
# ---------------------------------------------------------------------------

def decode_audio(path: Path, channels: int = 1, sr: int = SR) -> np.ndarray:
    """Decode any WAV/OGG/MP3 into float32 numpy array via ffmpeg."""
    if not path.exists():
        raise FileNotFoundError(f"Source audio not found: {path}")
    cmd = [
        "ffmpeg", "-v", "error", "-i", str(path),
        "-f", "f32le", "-acodec", "pcm_f32le",
        "-ac", str(channels), "-ar", str(sr), "pipe:1",
    ]
    raw = subprocess.check_output(cmd)
    data = np.frombuffer(raw, dtype=np.float32).copy()
    if channels > 1:
        frames = (len(data) // channels) * channels
        return data[:frames].reshape(-1, channels)
    return data


def decode_mono_safe(path: Path, sr: int = SR) -> np.ndarray:
    """Decode stereo and average (L+R)*0.5 so correlated peaks do not boost +3 dB."""
    st = decode_audio(path, channels=2, sr=sr)
    if st.size == 0:
        return np.zeros(0, dtype=np.float32)
    return (0.5 * (st[:, 0] + st[:, 1])).astype(np.float32)


def write_wav_pcm16(path: Path, audio: np.ndarray, sr: int = SR) -> None:
    """Write mono (N,) or stereo (N,2) float32 [-1, 1] array to 16-bit PCM WAV."""
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.asarray(audio, dtype=np.float32)
    if x.ndim == 1:
        ch = 1
        interleaved = x
    elif x.ndim == 2 and x.shape[1] == 2:
        ch = 2
        interleaved = x.reshape(-1)
    else:
        raise ValueError(f"Unsupported audio shape {x.shape} for {path}")

    interleaved = np.nan_to_num(interleaved, nan=0.0, posinf=1.0, neginf=-1.0)
    interleaved = np.clip(interleaved, -1.0, 1.0)
    pcm = np.round(interleaved * 32767.0).astype(np.int16)

    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(ch)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


# ---------------------------------------------------------------------------
# Spectral / DSP primitives (minimum-phase FFT filters, BS.1770 loudness)
# ---------------------------------------------------------------------------

def _next_pow2(n: int) -> int:
    return 1 << (max(1, n) - 1).bit_length()


def _k_weight_mag(freqs: np.ndarray) -> np.ndarray:
    """Approximate ITU-R BS.1770-4 K-weighting magnitude response (high-shelf + RLB HPF)."""
    f = np.maximum(freqs, 1.0)
    # Stage 1: +4 dB high-shelf around 1681.97 Hz
    fc_s = 1681.974450955533
    ratio_s = f / fc_s
    r2 = ratio_s * ratio_s
    g_shelf = 1.5848931924611136  # 10^(4/20)
    mag_shelf = np.sqrt((g_shelf * g_shelf * r2 * r2 + 1.0) / (r2 * r2 + 1.0))
    # Stage 2: 2nd-order RLB high-pass at 38.135 Hz
    fc_hp = 38.13547087602444
    r_hp = fc_hp / f
    mag_hp = 1.0 / np.sqrt(1.0 + r_hp ** 4)
    return (mag_shelf * mag_hp).astype(np.float32)


def measure_lufs_and_peak(audio: np.ndarray, sr: int = SR) -> Tuple[float, float]:
    """
    Compute BS.1770 K-weighted active loudness (handles short <400ms transients
    cleanly by energy-gating relative to peak block rather than failing like
    EBU R128 loudnorm) and sample peak in dBFS.
    """
    x = np.asarray(audio, dtype=np.float32)
    if x.size == 0:
        return -70.0, -70.0
    mono_sq = np.mean(x * x, axis=1) if x.ndim == 2 else x * x
    peak = float(np.max(np.abs(x)))
    peak_db = 20.0 * math.log10(max(peak, 1e-7))
    if peak < 1e-6:
        return -70.0, -70.0

    # Apply K-weighting per channel in FFT domain
    n_fft = _next_pow2(x.shape[0])
    freqs = np.fft.rfftfreq(n_fft, d=1.0 / sr)
    kw = _k_weight_mag(freqs)

    if x.ndim == 2:
        k_power = np.zeros(x.shape[0], dtype=np.float32)
        for c in range(x.shape[1]):
            yc = np.fft.irfft(np.fft.rfft(x[:, c], n=n_fft) * kw, n=n_fft)[:x.shape[0]]
            k_power += yc * yc
        # Stereo channels sum at unity weight per BS.1770
        k_power = k_power.astype(np.float32)
    else:
        y = np.fft.irfft(np.fft.rfft(x, n=n_fft) * kw, n=n_fft)[:x.shape[0]]
        k_power = (y * y).astype(np.float32)

    # Gate using 20 ms blocks so silence padding doesn't drag loudness down
    blk = max(1, int(sr * 0.02))
    n_blk = len(k_power) // blk
    if n_blk >= 1:
        bpow = k_power[:n_blk * blk].reshape(n_blk, blk).mean(axis=1)
        bmax = float(np.max(bpow))
        # Relative gate at -18 dB below loudest block (keeps transients + body, ignores tail floor)
        active = bpow[bpow >= max(bmax * (10.0 ** (-1.8)), 1e-10)]
        mean_pow = float(np.mean(active)) if active.size > 0 else float(np.mean(bpow))
    else:
        mean_pow = float(np.mean(k_power))

    lufs = -0.691 + 10.0 * math.log10(max(mean_pow, 1e-12))
    return lufs, peak_db


def soft_limit(x: np.ndarray, ceiling_db: float = -1.0) -> np.ndarray:
    """Soft-knee peak limiter that preserves transient punch without hard clipping."""
    ceil = 10.0 ** (ceiling_db / 20.0)
    knee = ceil * 0.72
    ax = np.abs(x)
    out = x.copy()
    mask = ax > knee
    if np.any(mask):
        over = (ax[mask] - knee) / max(ceil - knee, 1e-6)
        shaped = knee + (ceil - knee) * np.tanh(over)
        out[mask] = np.sign(x[mask]) * shaped
    return np.clip(out, -ceil, ceil).astype(np.float32)


def normalize_loudness(audio: np.ndarray, target_lufs: float, peak_ceil_db: float = -1.0) -> Tuple[np.ndarray, float, float]:
    """Gain-match to target K-weighted active LUFS, then soft-limit peaks to peak_ceil_db."""
    x = np.asarray(audio, dtype=np.float32)
    cur_lufs, _ = measure_lufs_and_peak(x)
    if cur_lufs <= -65.0:
        return x, cur_lufs, -70.0
    gain_db = max(-24.0, min(28.0, target_lufs - cur_lufs))
    y = x * (10.0 ** (gain_db / 20.0))
    # Limit if peaks exceed ceiling
    peak_lin = float(np.max(np.abs(y)))
    ceil_lin = 10.0 ** (peak_ceil_db / 20.0)
    if peak_lin > ceil_lin:
        # If massive crest factor (>16 dB over), use soft limiter; blend gently
        y = soft_limit(y, ceiling_db=peak_ceil_db)
        new_lufs, new_peak = measure_lufs_and_peak(y)
        return y.astype(np.float32), new_lufs, new_peak
    new_lufs, new_peak = measure_lufs_and_peak(y)
    return y.astype(np.float32), new_lufs, new_peak


def _minimum_phase_filter(x: np.ndarray, mag_fn, sr: int = SR) -> np.ndarray:
    """Apply a causal minimum-phase FFT filter (zero pre-ringing on gunshots)."""
    n_orig = len(x)
    if n_orig == 0:
        return x
    n_fft = _next_pow2(max(2048, n_orig * 2))
    freqs = np.fft.rfftfreq(n_fft, d=1.0 / sr)
    mag = np.maximum(np.asarray(mag_fn(freqs), dtype=np.float64), 1e-6)

    # Full symmetric log-magnitude spectrum for cepstrum min-phase construction
    log_mag_full = np.empty(n_fft, dtype=np.float64)
    log_mag_full[:len(mag)] = np.log(mag)
    log_mag_full[len(mag):] = np.log(mag[-2:0:-1])
    cep = np.fft.ifft(log_mag_full).real
    # Fold anti-causal part onto causal part
    cep_min = np.zeros(n_fft, dtype=np.float64)
    cep_min[0] = cep[0]
    half = n_fft // 2
    cep_min[1:half] = 2.0 * cep[1:half]
    cep_min[half] = cep[half]
    h_min = np.fft.rfft(np.fft.ifft(np.exp(np.fft.fft(cep_min))).real)

    y = np.fft.irfft(np.fft.rfft(x.astype(np.float64), n=n_fft) * h_min, n=n_fft)
    return y[:n_orig].astype(np.float32)


def lowpass(x: np.ndarray, cutoff_hz: float, order: int = 3, sr: int = SR) -> np.ndarray:
    return _minimum_phase_filter(x, lambda f: 1.0 / np.sqrt(1.0 + (f / max(cutoff_hz, 20.0)) ** (2 * order)), sr)


def highpass(x: np.ndarray, cutoff_hz: float, order: int = 3, sr: int = SR) -> np.ndarray:
    return _minimum_phase_filter(x, lambda f: 1.0 / np.sqrt(1.0 + (max(cutoff_hz, 10.0) / np.maximum(f, 1.0)) ** (2 * order)), sr)


def bandpass(x: np.ndarray, lo_hz: float, hi_hz: float, order: int = 2, sr: int = SR) -> np.ndarray:
    def _mag(f):
        f_safe = np.maximum(f, 1.0)
        hp = 1.0 / np.sqrt(1.0 + (max(lo_hz, 10.0) / f_safe) ** (2 * order))
        lp = 1.0 / np.sqrt(1.0 + (f_safe / max(hi_hz, lo_hz + 40.0)) ** (2 * order))
        return hp * lp
    return _minimum_phase_filter(x, _mag, sr)


def fft_convolve(x: np.ndarray, ir: np.ndarray) -> np.ndarray:
    n_out = len(x) + len(ir) - 1
    n_fft = _next_pow2(n_out)
    y = np.fft.irfft(np.fft.rfft(x, n=n_fft) * np.fft.rfft(ir, n=n_fft), n=n_fft)
    return y[:n_out].astype(np.float32)


def resample_linear(x: np.ndarray, speed: float) -> np.ndarray:
    """Pitch/time shift via cubic-like windowed resample (fast numpy linear+anti-alias)."""
    if abs(speed - 1.0) < 1e-4 or len(x) < 4:
        return x.astype(np.float32)
    src = x
    if speed > 1.05:
        src = lowpass(x, min(20000.0, 0.45 * SR / speed), order=4)
    new_len = max(16, int(round(len(src) / speed)))
    pos = np.linspace(0.0, len(src) - 1.0, new_len, dtype=np.float64)
    idx = np.floor(pos).astype(np.int64)
    frac = (pos - idx).astype(np.float32)
    idx1 = np.minimum(idx + 1, len(src) - 1)
    return (src[idx] * (1.0 - frac) + src[idx1] * frac).astype(np.float32)


def fade_in_out(x: np.ndarray, fade_in_ms: float = 2.0, fade_out_ms: float = 40.0, sr: int = SR) -> np.ndarray:
    y = x.copy()
    fi = min(len(y) // 4, int(sr * fade_in_ms * 0.001))
    fo = min(len(y) // 2, int(sr * fade_out_ms * 0.001))
    if fi > 1:
        ramp = 0.5 * (1.0 - np.cos(np.linspace(0.0, math.pi, fi, dtype=np.float32)))
        y[:fi] *= ramp
    if fo > 1:
        ramp = 0.5 * (1.0 + np.cos(np.linspace(0.0, math.pi, fo, dtype=np.float32)))
        y[-fo:] *= ramp
    return y


def remove_dc(x: np.ndarray) -> np.ndarray:
    return (x - np.mean(x)).astype(np.float32) if len(x) > 0 else x


def make_seamless_loop(stereo: np.ndarray, xfade_sec: float = 0.45, sr: int = SR) -> np.ndarray:
    """Equal-power crossfade tail into head to produce a click-free seamless stereo loop."""
    n = stereo.shape[0]
    xf = min(n // 4, int(sr * xfade_sec))
    if xf < 64:
        return stereo.astype(np.float32)
    body = stereo[:-xf].copy()
    tail = stereo[-xf:]
    t = np.linspace(0.0, 0.5 * math.pi, xf, dtype=np.float32)[:, None]
    w_out = np.cos(t)
    w_in = np.sin(t)
    body[:xf] = body[:xf] * w_in + tail * w_out
    return body.astype(np.float32)


def mono_to_stereo_widen(mono: np.ndarray, rng: np.random.Generator, delay_ms: float = 6.5, width: float = 0.25) -> np.ndarray:
    """Subtle Haas/decorrelated stereo widening for steady vehicle/rotor loops."""
    n = len(mono)
    d = max(1, int(SR * delay_ms * 0.001))
    shifted = np.roll(mono, d)
    # Very gentle randomized air shimmer difference between L and R
    diff = bandpass(rng.standard_normal(n).astype(np.float32), 200.0, 2800.0, order=1) * 0.015 * width
    left = mono + width * (shifted - mono) * 0.35 + diff
    right = mono - width * (shifted - mono) * 0.35 - diff
    return np.stack([left, right], axis=1).astype(np.float32)


# ---------------------------------------------------------------------------
# Onset detection & slicing
# ---------------------------------------------------------------------------

def detect_onsets(x: np.ndarray, min_gap_sec: float = 0.14, rel_thresh: float = 0.20,
                  rise_ratio: float = 1.65, sr: int = SR) -> List[int]:
    """Detect sharp transient onsets using short-frame RMS rise + adaptive threshold."""
    hop = int(sr * 0.004)  # 4 ms frames
    if len(x) < hop * 4:
        return [0] if np.max(np.abs(x)) > 1e-3 else []
    n_frames = len(x) // hop
    frames = x[:n_frames * hop].reshape(n_frames, hop)
    rms = np.sqrt(np.mean(frames * frames, axis=1) + 1e-12)
    max_rms = float(np.max(rms))
    if max_rms < 1e-4:
        return []

    thr = max(max_rms * rel_thresh, 0.008)
    min_gap_frames = max(1, int(min_gap_sec / 0.004))
    onsets: List[int] = []
    last_f = -min_gap_frames * 2

    # Handle very first sample starting loudly
    if rms[0] > thr:
        onsets.append(0)
        last_f = 0

    for i in range(1, n_frames):
        if i - last_f < min_gap_frames:
            continue
        prev = max(rms[i - 1], 1e-5)
        if rms[i] >= thr and (rms[i] / prev >= rise_ratio or (i >= 2 and rms[i] / max(rms[i - 2], 1e-5) >= rise_ratio * 1.2)):
            # Walk back a tiny bit inside the window to capture true attack peak start
            start_samp = max(0, (i - 1) * hop)
            win = np.abs(x[start_samp:min(len(x), start_samp + hop * 3)])
            local_pk = int(np.argmax(win))
            trig = max(0, start_samp + local_pk - int(sr * 0.006))
            # Snap slightly to nearest low-amplitude sample within 2 ms
            snap_lo = max(0, trig - int(sr * 0.002))
            if trig > snap_lo:
                trig = snap_lo + int(np.argmin(np.abs(x[snap_lo:trig + 1])))
            onsets.append(trig)
            last_f = i

    return onsets


def slice_shots(x: np.ndarray, min_gap_sec: float, max_dur_sec: float,
                rel_thresh: float = 0.20, rise_ratio: float = 1.65,
                trim_db: float = -44.0, sr: int = SR,
                allow_overlap_cut: bool = False) -> List[np.ndarray]:
    """Slice multi-shot audio into clean individual shots with trim + micro-fades."""
    x = remove_dc(x)
    onsets = detect_onsets(x, min_gap_sec=min_gap_sec, rel_thresh=rel_thresh, rise_ratio=rise_ratio, sr=sr)
    if not onsets:
        return [x] if len(x) > int(0.05 * sr) else []

    clips: List[np.ndarray] = []
    max_len = int(max_dur_sec * sr)
    for idx, st in enumerate(onsets):
        if allow_overlap_cut and idx + 1 < len(onsets):
            end = min(len(x), st + max_len, onsets[idx + 1] - int(0.005 * sr))
        else:
            next_st = onsets[idx + 1] - int(0.015 * sr) if (idx + 1 < len(onsets) and onsets[idx + 1] - st < max_len) else st + max_len
            end = min(len(x), next_st)
        seg = x[st:end].copy()
        if len(seg) < int(0.05 * sr):
            continue
        # Trim trailing silence below trim_db relative to segment peak
        pk = float(np.max(np.abs(seg)))
        if pk < 0.015:
            continue
        floor = pk * (10.0 ** (trim_db / 20.0))
        above = np.where(np.abs(seg) >= floor)[0]
        if above.size > 0:
            last_idx = min(len(seg), int(above[-1]) + int(0.04 * sr))
            seg = seg[:last_idx]
        if len(seg) < int(0.06 * sr):
            continue
        seg = fade_in_out(seg, fade_in_ms=1.5, fade_out_ms=min(55.0, len(seg) / sr * 250.0), sr=sr)
        clips.append(seg)
    return clips


def trim_whole_clip(x: np.ndarray, max_dur_sec: float, trim_db: float = -48.0, fade_out_ms: float = 120.0) -> np.ndarray:
    """Trim leading/trailing silence from a single-event recording."""
    x = remove_dc(x)
    pk = float(np.max(np.abs(x))) if len(x) else 0.0
    if pk < 1e-4:
        return x
    thr = pk * (10.0 ** (trim_db / 20.0))
    idx = np.where(np.abs(x) >= thr)[0]
    if idx.size == 0:
        return x
    st = max(0, int(idx[0]) - int(0.005 * SR))
    en = min(len(x), int(idx[-1]) + int(0.06 * SR), st + int(max_dur_sec * SR))
    return fade_in_out(x[st:en], fade_in_ms=2.0, fade_out_ms=fade_out_ms)


# ---------------------------------------------------------------------------
# Desert slapback IR & DSP layer generators
# ---------------------------------------------------------------------------

def make_desert_slapback_ir(rng: np.random.Generator, tail_sec: float = 1.25,
                            heavy: bool = False) -> np.ndarray:
    """
    Synthetic arid desert canyon/compound slapback IR:
    3 distinct early reflections at 120-400 ms + sparse low-passed scatter tail.
    """
    n = int(tail_sec * SR)
    ir = np.zeros(n, dtype=np.float32)

    # 3 slapback reflections (120-400 ms), spaced organically per seed
    t1 = float(rng.uniform(0.125, 0.165)) * (1.2 if heavy else 1.0)
    t2 = float(rng.uniform(0.220, 0.285)) * (1.25 if heavy else 1.0)
    t3 = float(rng.uniform(0.335, 0.400)) * (1.3 if heavy else 1.0)
    for t_s, amp, spread_ms in [(t1, 0.56, 18.0), (t2, 0.34, 28.0), (t3, 0.20, 42.0)]:
        c = int(t_s * SR)
        w = int(spread_ms * 0.001 * SR)
        if c + w < n:
            burst = rng.standard_normal(w).astype(np.float32)
            env = np.hanning(w).astype(np.float32)
            ir[c:c + w] += burst * env * amp

    # Diffuse desert scatter tail
    t = np.arange(n, dtype=np.float32) / SR
    decay = 0.45 if heavy else 0.28
    diffuse = rng.standard_normal(n).astype(np.float32) * np.exp(-t / decay)
    # Delay diffuse onset slightly so it reads as outdoor reflection, not box reverb
    onset_ramp = np.clip((t - 0.04) / 0.10, 0.0, 1.0)
    ir += diffuse * onset_ramp * (0.11 if heavy else 0.085)

    ir = lowpass(ir, 1900.0 if heavy else 2550.0, order=2)
    ir = highpass(ir, 70.0 if heavy else 110.0, order=2)
    norm = float(np.sqrt(np.sum(ir * ir) + 1e-9))
    return (ir / norm).astype(np.float32)


def derive_tail(body: np.ndarray, rng: np.random.Generator, heavy: bool = False,
                lpf_hz: float = 2500.0, tail_sec: float = 1.45) -> np.ndarray:
    """Create distant outdoor tail: LPF ~2.5 kHz, desert slapback IR convolution, smooth decay."""
    x = lowpass(body, lpf_hz * float(rng.uniform(0.88, 1.12)), order=3)
    x = highpass(x, 55.0 if heavy else 95.0, order=2)
    ir = make_desert_slapback_ir(rng, tail_sec=tail_sec, heavy=heavy)
    wet = fft_convolve(x, ir)
    # Trim excess silence and blend modest early reflection body
    max_len = min(len(wet), int((tail_sec + min(len(x) / SR, 1.4)) * SR))
    wet = wet[:max_len]
    dry_pad = np.zeros_like(wet)
    dry_pad[:len(x)] = x[:len(wet)]
    # Slight rolloff of direct transient so tail sounds genuinely distant
    mixed = 0.72 * wet + 0.28 * lowpass(dry_pad, lpf_hz * 0.72, order=2)
    return fade_in_out(mixed, fade_in_ms=8.0, fade_out_ms=260.0 if heavy else 180.0)


def derive_mech(body: np.ndarray, rng: np.random.Generator, real_click: Optional[np.ndarray] = None,
                heavy: bool = False) -> np.ndarray:
    """Short high-passed mechanical action/bolt click layer."""
    dur_s = 0.11 if heavy else 0.055
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR

    # High-passed transient from the shot itself
    src_len = min(len(body), n)
    tr = np.zeros(n, dtype=np.float32)
    tr[:src_len] = body[:src_len]
    hp_tr = highpass(tr, 1400.0 if heavy else 2200.0, order=3)
    env_tr = np.exp(-t / (0.032 if heavy else 0.016))
    sig = hp_tr * env_tr

    # Synthesized metallic bolt-carrier ping / breech clack
    f1 = float(rng.uniform(720.0, 1150.0) if heavy else rng.uniform(2100.0, 3200.0))
    f2 = float(rng.uniform(1600.0, 2500.0) if heavy else rng.uniform(3800.0, 5600.0))
    ping = (
        np.sin(TWO_PI * f1 * t) * np.exp(-t / (0.028 if heavy else 0.010))
        + 0.55 * np.sin(TWO_PI * f2 * t) * np.exp(-t / (0.018 if heavy else 0.007))
    ).astype(np.float32)
    # Second tiny bolt-close click ~18-28 ms later (small arms) or breech latch (cannon)
    d2 = int(float(rng.uniform(0.018, 0.030) if not heavy else rng.uniform(0.035, 0.055)) * SR)
    click2 = np.zeros(n, dtype=np.float32)
    if d2 < n - 64:
        w = n - d2
        tw = np.arange(w, dtype=np.float32) / SR
        click2[d2:] = bandpass(rng.standard_normal(w).astype(np.float32), 1800.0 if heavy else 2800.0, 6200.0 if heavy else 9500.0) * np.exp(-tw / 0.008) * 0.65

    out = 0.65 * (sig / max(float(np.max(np.abs(sig))), 1e-5)) + 0.30 * ping + 0.35 * click2

    if real_click is not None and len(real_click) > 32:
        rc = np.zeros(n, dtype=np.float32)
        m = min(len(real_click), n)
        rc[:m] = highpass(real_click[:m], 1200.0 if heavy else 1800.0, order=2)
        rc /= max(float(np.max(np.abs(rc))), 1e-5)
        out = 0.65 * out + 0.45 * rc

    return fade_in_out(out.astype(np.float32), fade_in_ms=0.5, fade_out_ms=14.0)


def synth_supersonic_crack(rng: np.random.Generator, heavier: bool = False) -> np.ndarray:
    """
    Synthesized supersonic bullet crack (N-wave snap) + Doppler whiz noise burst
    with steep downward pitch drop.
    """
    dur_s = float(rng.uniform(0.14, 0.22) if heavier else rng.uniform(0.095, 0.165))
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Sharp N-wave ballistic crack impulse at 2 ms
    crack_len = int(0.008 * SR)
    crack = np.zeros(n, dtype=np.float32)
    tc = np.arange(crack_len, dtype=np.float32) / SR
    snap_freq = float(rng.uniform(950.0, 1550.0) if heavier else rng.uniform(1600.0, 2900.0))
    nwave = (1.0 - 2.0 * (tc / 0.0022)).clip(-1.0, 1.0) * np.exp(-tc / 0.0018)
    nwave += 0.65 * np.sin(TWO_PI * snap_freq * tc) * np.exp(-tc / 0.0015)
    nwave += 0.55 * highpass(rng.standard_normal(crack_len).astype(np.float32), 2400.0) * np.exp(-tc / 0.0022)
    start_i = int(0.002 * SR)
    crack[start_i:start_i + crack_len] = nwave

    # 2. Pitch-dropping noise burst ("whiz/zip") via time-varying phase-modulated sine + swept noise
    f_start = float(rng.uniform(3600.0, 5800.0) if heavier else rng.uniform(5200.0, 8200.0))
    f_end = float(rng.uniform(420.0, 820.0) if heavier else rng.uniform(750.0, 1450.0))
    # Exponential frequency sweep
    k = math.log(f_end / f_start) / dur_s
    freq_inst = f_start * np.exp(k * t)
    phase = np.cumsum(TWO_PI * freq_inst / SR)

    # Narrow-band modulated noise burst (classic Doppler zip)
    noise_raw = lowpass(rng.standard_normal(n).astype(np.float32), 1800.0, order=2)
    whiz_env = np.sin(math.pi * np.clip(t / dur_s, 0.0, 1.0)) ** 0.75 * np.exp(-t / (dur_s * 0.55))
    whiz = (np.sin(phase) * (0.45 + 0.55 * np.clip(np.abs(noise_raw) * 2.5, 0.0, 1.5))) * whiz_env

    # 3. Crisp air-tear hiss tail
    hiss = bandpass(rng.standard_normal(n).astype(np.float32), 1800.0, 9000.0, order=2) * np.exp(-t / 0.032) * 0.45

    sig = 0.85 * (crack / max(float(np.max(np.abs(crack))), 1e-5)) + 0.55 * whiz + hiss
    return fade_in_out(sig.astype(np.float32), fade_in_ms=0.5, fade_out_ms=25.0)


def synth_track_loop(rng: np.random.Generator, dur_sec: float = 4.5, cadence_hz: float = 7.8) -> np.ndarray:
    """Synthesized armored tank track clank + metallic shoe rattle + desert gravel crunch."""
    n = int(dur_sec * SR)
    t = np.arange(n, dtype=np.float32) / SR
    out = np.zeros(n, dtype=np.float32)

    # Rhythmic steel track-shoe clanks with organic micro-jitter
    step_samples = SR / cadence_hz
    pos = 0.0
    while pos < n:
        idx = int(pos)
        cl_len = min(n - idx, int(0.085 * SR))
        if cl_len > 64:
            tc = np.arange(cl_len, dtype=np.float32) / SR
            f_a = float(rng.uniform(460.0, 740.0))
            f_b = float(rng.uniform(1180.0, 2150.0))
            f_c = float(rng.uniform(2600.0, 3900.0))
            amp = float(rng.uniform(0.65, 1.10))
            clank = (
                0.55 * np.sin(TWO_PI * f_a * tc) * np.exp(-tc / 0.020)
                + 0.45 * np.sin(TWO_PI * f_b * tc) * np.exp(-tc / 0.014)
                + 0.25 * np.sin(TWO_PI * f_c * tc) * np.exp(-tc / 0.008)
            )
            grit = bandpass(rng.standard_normal(cl_len).astype(np.float32), 600.0, 3400.0) * np.exp(-tc / 0.024) * 0.55
            out[idx:idx + cl_len] += (clank + grit) * amp
        pos += step_samples * float(rng.uniform(0.92, 1.08))

    # Continuous dry gravel/sand rolling under tracks + low bogie rumble
    gravel = bandpass(rng.standard_normal(n).astype(np.float32), 450.0, 4200.0, order=2)
    mod = 0.65 + 0.35 * np.sin(TWO_PI * (cadence_hz * 0.5) * t)
    rumble = lowpass(rng.standard_normal(n).astype(np.float32), 115.0, order=3)
    # Occasional faint torsion-bar metallic squeak
    squeak_f = float(rng.uniform(1950.0, 2750.0))
    squeak_env = np.maximum(0.0, np.sin(TWO_PI * (cadence_hz * 0.25) * t + float(rng.uniform(0, TWO_PI)))) ** 8
    squeak = np.sin(TWO_PI * squeak_f * t) * squeak_env * 0.06

    out = 0.72 * out + 0.16 * gravel * mod + 0.38 * rumble + squeak
    st = mono_to_stereo_widen(out, rng, delay_ms=9.0, width=0.35)
    return make_seamless_loop(st, xfade_sec=0.55)


def make_impact_dirt(rng: np.random.Generator, thud_src: np.ndarray) -> np.ndarray:
    dur = float(rng.uniform(0.28, 0.42))
    n = int(dur * SR)
    t = np.arange(n, dtype=np.float32) / SR
    # Soft low thud from real explosion transient
    th = np.zeros(n, dtype=np.float32)
    off = int(rng.uniform(0.0, min(0.04, max(0.0, len(thud_src) / SR - 0.1))) * SR)
    m = min(n, max(0, len(thud_src) - off))
    if m > 0:
        th[:m] = lowpass(thud_src[off:off + m], 310.0, order=3)
        th /= max(float(np.max(np.abs(th))), 1e-5)
    th *= np.exp(-t / 0.075)
    # Dry desert dirt/sand spray burst
    spray = bandpass(rng.standard_normal(n).astype(np.float32), 550.0, 3800.0, order=2)
    spray_env = np.clip(t / 0.008, 0.0, 1.0) * np.exp(-t / float(rng.uniform(0.085, 0.145)))
    # Random pebble/grain micro-ticks
    grains = np.zeros(n, dtype=np.float32)
    for _ in range(int(rng.integers(8, 18))):
        gi = int(rng.uniform(0.015, dur * 0.8) * SR)
        gl = min(n - gi, int(0.012 * SR))
        if gl > 8:
            tg = np.arange(gl, dtype=np.float32) / SR
            grains[gi:gi + gl] += bandpass(rng.standard_normal(gl).astype(np.float32), 1400.0, 6200.0) * np.exp(-tg / 0.003) * float(rng.uniform(0.2, 0.6))
    sig = 0.72 * th + 0.65 * spray * spray_env + 0.35 * grains
    return fade_in_out(sig.astype(np.float32), fade_in_ms=1.0, fade_out_ms=55.0)


def make_impact_metal(rng: np.random.Generator, pop_src: np.ndarray) -> np.ndarray:
    dur = float(rng.uniform(0.32, 0.50))
    n = int(dur * SR)
    t = np.arange(n, dtype=np.float32) / SR
    # Sharp metallic smack
    smack = np.zeros(n, dtype=np.float32)
    m = min(n, len(pop_src))
    if m > 0:
        smack[:m] = highpass(pop_src[:m], 950.0, order=2)
        smack /= max(float(np.max(np.abs(smack))), 1e-5)
    smack *= np.exp(-t / 0.018)

    # Inharmonic plate modes
    modes = [rng.uniform(780.0, 1180.0), rng.uniform(1450.0, 2250.0), rng.uniform(2600.0, 3900.0), rng.uniform(4100.0, 6200.0)]
    clang = np.zeros(n, dtype=np.float32)
    for k_i, fm in enumerate(modes):
        clang += np.sin(TWO_PI * fm * t) * np.exp(-t / (0.14 / (1.0 + 0.55 * k_i))) * (0.45 / (1.0 + 0.35 * k_i))

    # High-pitched ricochet zing sweep (classic armor glance)
    f0 = float(rng.uniform(3600.0, 5600.0))
    f1 = float(rng.uniform(1100.0, 2200.0))
    freq = f0 * np.exp((math.log(f1 / f0) / dur) * t)
    zing = np.sin(np.cumsum(TWO_PI * freq / SR)) * np.exp(-t / float(rng.uniform(0.11, 0.22))) * 0.48

    sig = 0.78 * smack + 0.52 * clang + zing
    return fade_in_out(sig.astype(np.float32), fade_in_ms=0.5, fade_out_ms=65.0)


def make_impact_concrete(rng: np.random.Generator, pop_src: np.ndarray) -> np.ndarray:
    dur = float(rng.uniform(0.30, 0.46))
    n = int(dur * SR)
    t = np.arange(n, dtype=np.float32) / SR
    # Hard crisp chip crack
    crack = np.zeros(n, dtype=np.float32)
    m = min(n, len(pop_src))
    if m > 0:
        crack[:m] = bandpass(pop_src[:m], 650.0, 6800.0, order=2)
        crack /= max(float(np.max(np.abs(crack))), 1e-5)
    crack *= np.exp(-t / 0.025)
    # Dense stone body thud
    thud = bandpass(rng.standard_normal(n).astype(np.float32), 110.0, 520.0, order=2) * np.exp(-t / 0.048) * 0.65
    # Masonry/gravel crumble scatter
    debris = bandpass(rng.standard_normal(n).astype(np.float32), 950.0, 6200.0, order=2) * np.exp(-t / 0.095) * 0.42
    chips = np.zeros(n, dtype=np.float32)
    for _ in range(int(rng.integers(12, 26))):
        ci = int(rng.uniform(0.012, dur * 0.85) * SR)
        cl = min(n - ci, int(0.016 * SR))
        if cl > 8:
            tc = np.arange(cl, dtype=np.float32) / SR
            chips[ci:ci + cl] += bandpass(rng.standard_normal(cl).astype(np.float32), 1600.0, 7500.0) * np.exp(-tc / 0.004) * float(rng.uniform(0.25, 0.75))
    sig = 0.80 * crack + 0.55 * thud + 0.35 * debris + 0.45 * chips
    return fade_in_out(sig.astype(np.float32), fade_in_ms=0.5, fade_out_ms=60.0)


def vary_clip(base: np.ndarray, rng: np.random.Generator, pitch_range=(0.94, 1.06),
              tilt_low_hz: Optional[float] = None, tilt_gain: float = 0.0) -> np.ndarray:
    """Create a subtle natural acoustic variation (pitch + gentle tonal shaping)."""
    y = resample_linear(base, float(rng.uniform(*pitch_range)))
    if tilt_low_hz is not None and abs(tilt_gain) > 1e-3:
        lo = lowpass(y, tilt_low_hz, order=2)
        y = y + tilt_gain * lo
    return y.astype(np.float32)


def ensure_min_variations(clips: List[np.ndarray], target: int, rng: np.random.Generator,
                          pitch_range=(0.94, 1.06), label: str = "") -> List[Tuple[np.ndarray, bool]]:
    """Return list of (audio, derived_flag) with at least `target` items."""
    out: List[Tuple[np.ndarray, bool]] = [(c, False) for c in clips]
    if not out:
        raise RuntimeError(f"No source clips available for {label}")
    idx = 0
    while len(out) < target:
        base = clips[idx % len(clips)]
        idx += 1
        varied = vary_clip(
            base, rng,
            pitch_range=pitch_range,
            tilt_low_hz=float(rng.uniform(220.0, 650.0)),
            tilt_gain=float(rng.uniform(-0.18, 0.25)),
        )
        out.append((varied, True))
    return out


# ---------------------------------------------------------------------------
# Main pipeline
# ---------------------------------------------------------------------------

def build_library(src_root: Path, out_root: Path, seed: int = 1337) -> Dict:
    rng = np.random.default_rng(seed)
    index_entries: List[Dict] = []
    class_counts: Dict[str, int] = {}

    def emit(cls_name: str, layer: str, var_idx: int, audio: np.ndarray,
             is_loop: bool, target_lufs: float, peak_ceil_db: float,
             source_desc: str, derived: bool, processing: str) -> None:
        normed, lufs, peak_db = normalize_loudness(audio, target_lufs=target_lufs, peak_ceil_db=peak_ceil_db)
        if is_loop:
            if normed.ndim == 1:
                normed = mono_to_stereo_widen(normed, rng)
            ch = 2
        else:
            if normed.ndim == 2:
                normed = (0.5 * (normed[:, 0] + normed[:, 1])).astype(np.float32)
            ch = 1

        fname = f"{cls_name}_{layer}_{var_idx:02d}.wav"
        rel_path = f"{cls_name}/{layer}/{fname}"
        abs_path = out_root / cls_name / layer / fname
        write_wav_pcm16(abs_path, normed, sr=SR)

        ue_path = f"/Game/Audio/Combat/{cls_name}/{layer}/{cls_name}_{layer}_{var_idx:02d}"
        dur = round(float(normed.shape[0]) / SR, 4)
        index_entries.append({
            "rel_path": rel_path,
            "ue_asset_path": ue_path,
            "class": cls_name,
            "layer": layer,
            "variation": var_idx,
            "is_loop": is_loop,
            "channels": ch,
            "sample_rate": SR,
            "duration_sec": dur,
            "lufs": round(float(lufs), 2),
            "peak_dbfs": round(float(peak_db), 2),
            "source": source_desc,
            "derived": derived,
            "processing": processing,
        })
        class_counts[cls_name] = class_counts.get(cls_name, 0) + 1

    # Helper paths
    lib_dir = src_root / "rifle_firearm_library" / "Prepared SFX Library_extracted" / "Prepared SFX Library"
    exp_dir = src_root / "explosions"
    cm_dir = src_root / "cannon_missile"
    he_dir = src_root / "helicopter_engine"
    bp_guns = src_root / "battle_packs" / "sndfx_extracted" / "Guns"

    # Load real mechanical click helpers from battle_packs
    real_click_light = decode_mono_safe(bp_guns / "gun1LightLoad.ogg") if (bp_guns / "gun1LightLoad.ogg").exists() else None
    real_click_mg = decode_mono_safe(bp_guns / "gun3MachinegunLoad.ogg") if (bp_guns / "gun3MachinegunLoad.ogg").exists() else None
    real_click_heavy = decode_mono_safe(bp_guns / "gun2HeavyLoad.ogg") if (bp_guns / "gun2HeavyLoad.ogg").exists() else None
    real_pop_dir = src_root / "battle_packs" / "sndfx_extracted" / "Pirates"
    real_pops = [decode_mono_safe(real_pop_dir / f"pop{i}.ogg") for i in (1, 2, 3) if (real_pop_dir / f"pop{i}.ogg").exists()]

    def emit_weapon_layers(cls_name: str, bodies: List[Tuple[np.ndarray, bool, str]],
                           heavy: bool = False, with_crack: bool = True,
                           tail_lpf: float = 2500.0, tail_sec: float = 1.45,
                           real_click: Optional[np.ndarray] = None,
                           crack_heavier: bool = False,
                           body_lufs: float = -18.0) -> None:
        for i, (b, drv, src_d) in enumerate(bodies, start=1):
            emit(cls_name, "Body", i, b, False, body_lufs, -1.0, src_d, drv, "slice+trim+fade+LUFS")
            t_sig = derive_tail(b, rng, heavy=heavy, lpf_hz=tail_lpf, tail_sec=tail_sec)
            emit(cls_name, "Tail", i, t_sig, False, -23.0, -3.0, src_d, True, f"LPF{int(tail_lpf)}+desert_slapback_IR")
            m_sig = derive_mech(b, rng, real_click=real_click, heavy=heavy)
            emit(cls_name, "Mech", i, m_sig, False, -21.0, -3.0, src_d, True, "HPF_transient+metallic_bolt_synth")
            if with_crack:
                c_sig = synth_supersonic_crack(rng, heavier=crack_heavier)
                emit(cls_name, "Crack", i, c_sig, False, -17.0, -1.5, "synthesized", True, "N_wave+doppler_pitch_drop_noise")

    # 1. Rifle_US (AR-15 / M4 5.56)
    print("[1/16] Rifle_US (AR-15/M4)...")
    ar_near = slice_shots(decode_mono_safe(lib_dir / "AR-15" / "D_32P.wav"), min_gap_sec=0.8, max_dur_sec=0.95)
    ar_mid = slice_shots(decode_mono_safe(lib_dir / "AR-15" / "D_24P.wav"), min_gap_sec=0.14, max_dur_sec=0.80, allow_overlap_cut=True)
    # Brighten mid slightly to match close body if used as extra variations
    ar_pool = [(c, False, "AR-15/D_32P.wav") for c in ar_near]
    for c in ar_mid[:2]:
        ar_pool.append((c + 0.25 * highpass(c, 1800.0, order=2), True, "AR-15/D_24P.wav"))
    if len(ar_pool) < 6:
        extras = ensure_min_variations([p[0] for p in ar_pool], 6, rng, pitch_range=(0.95, 1.05), label="Rifle_US")
        ar_bodies = [(extras[i][0], ar_pool[i][1] if i < len(ar_pool) else True,
                      ar_pool[i][2] if i < len(ar_pool) else "AR-15/D_32P.wav (varied)") for i in range(6)]
    else:
        ar_bodies = ar_pool[:6]
    emit_weapon_layers("Rifle_US", ar_bodies, heavy=False, with_crack=True, tail_lpf=2600.0, tail_sec=1.35, real_click=real_click_light)

    # 2. Rifle_OPFOR (AK-47 7.62x39)
    print("[2/16] Rifle_OPFOR (AK-47)...")
    ak_single = slice_shots(decode_mono_safe(lib_dir / "AK-47" / "C_28P.wav"), min_gap_sec=0.8, max_dur_sec=0.95)
    ak_mid = slice_shots(decode_mono_safe(lib_dir / "AK-47" / "C_31P.wav"), min_gap_sec=0.8, max_dur_sec=0.95)
    ak_pool = [(c, False, "AK-47/C_28P.wav") for c in ak_single]
    ak_pool.extend([(c, False, "AK-47/C_31P.wav") for c in ak_mid])
    ak_bodies = ak_pool[:6]
    if len(ak_bodies) < 6:
        ex = ensure_min_variations([p[0] for p in ak_bodies], 6, rng, pitch_range=(0.95, 1.05), label="Rifle_OPFOR")
        ak_bodies = [(ex[i][0], ak_bodies[i][1] if i < len(ak_bodies) else True,
                      ak_bodies[i][2] if i < len(ak_bodies) else "AK-47/C_28P.wav (varied)") for i in range(6)]
    emit_weapon_layers("Rifle_OPFOR", ak_bodies, heavy=False, with_crack=True, tail_lpf=2400.0, tail_sec=1.45, real_click=real_click_light)

    # 3. MG (AK-47 auto bursts + Carl Gustav M45 + PPSh + gun3Machinegun.ogg — individual punchy shots + weighty body)
    print("[3/16] MG (heavy auto bursts)...")
    ak_burst = slice_shots(decode_mono_safe(lib_dir / "AK-47" / "C_27P.wav"), min_gap_sec=0.11, max_dur_sec=0.28, allow_overlap_cut=True)
    cg_m45 = slice_shots(decode_mono_safe(lib_dir / "Carl Gustav M45" / "G_33P.wav"), min_gap_sec=0.12, max_dur_sec=0.28, allow_overlap_cut=True)
    sks = slice_shots(decode_mono_safe(lib_dir / "SKS" / "U_14P.wav"), min_gap_sec=0.8, max_dur_sec=0.65)
    mg_raw: List[Tuple[np.ndarray, bool, str]] = []
    # Emphasize low-mid punch for 7.62 belt-fed MG feel
    for c in ak_burst[:3]:
        rc = resample_linear(c, 0.90)
        p = fade_in_out(rc + 0.35 * lowpass(rc, 320.0, order=2), 1.0, 45.0)
        mg_raw.append((p, True, "AK-47/C_27P.wav (MG punch)"))
    for c in sks[:2]:
        p = fade_in_out(c + 0.30 * lowpass(c, 280.0, order=2), 1.0, 55.0)
        mg_raw.append((p, True, "SKS/U_14P.wav (MG punch)"))
    for c in cg_m45[:1]:
        p = fade_in_out(resample_linear(c, 0.82), 1.0, 45.0)
        mg_raw.append((p, True, "Carl Gustav M45/G_33P.wav (MG punch)"))
    emit_weapon_layers("MG", mg_raw[:6], heavy=False, with_crack=True, tail_lpf=2350.0, tail_sec=1.55,
                       real_click=real_click_mg, crack_heavier=True)

    # 4. Sniper (Mosin Nagant 7.62x54, Tikka .30-06, Arisaka .30-06)
    print("[4/16] Sniper (bolt-action high-power)...")
    mosin = slice_shots(decode_mono_safe(lib_dir / "Mosin Nagant" / "M_21P.wav"), min_gap_sec=0.8, max_dur_sec=1.45)
    tikka = slice_shots(decode_mono_safe(lib_dir / "Tikka" / "W_29P.wav"), min_gap_sec=0.8, max_dur_sec=1.45)
    arisaka = slice_shots(decode_mono_safe(lib_dir / "Arisaka" / "E_25P.wav"), min_gap_sec=0.8, max_dur_sec=1.45)
    sn_pool = [(c, False, "Mosin Nagant/M_21P.wav") for c in mosin[:2]]
    sn_pool += [(c, False, "Tikka/W_29P.wav") for c in tikka[:2]]
    sn_pool += [(c, False, "Arisaka/E_25P.wav") for c in arisaka[:2]]
    emit_weapon_layers("Sniper", sn_pool[:6], heavy=True, with_crack=True, tail_lpf=2200.0, tail_sec=1.95,
                       real_click=real_click_heavy, crack_heavier=True, body_lufs=-17.0)

    # 5. RPG_ATGM_Launch (launch.wav + missile launch.ogg + layered backblast whoosh)
    # Note: Carl Gustav M45 in the CC0 pack is the 9mm Swedish K SMG, NOT the 84mm recoilless rifle.
    print("[5/16] RPG_ATGM_Launch...")
    launch_full = trim_whole_clip(decode_mono_safe(cm_dir / "launch_extracted" / "launch" / "launch.wav"), max_dur_sec=2.6, fade_out_ms=220.0)
    missile_full = trim_whole_clip(decode_mono_safe(cm_dir / "missile launch.ogg"), max_dur_sec=2.4, fade_out_ms=200.0)
    gun2_h = decode_mono_safe(bp_guns / "gun2Heavy.ogg")
    rpg_bodies: List[Tuple[np.ndarray, bool, str]] = []
    for k in range(5):
        base = launch_full if (k % 2 == 0) else missile_full
        src_name = "cannon_missile/launch.wav" if (k % 2 == 0) else "cannon_missile/missile launch.ogg"
        b = resample_linear(base, float(rng.uniform(0.88, 1.12)))
        # Add punchy rocket tube ignition thump + backblast noise sweep
        n_b = max(len(b), int(1.1 * SR))
        padded = np.zeros(n_b, dtype=np.float32)
        padded[:len(b)] = b
        t_b = np.arange(n_b, dtype=np.float32) / SR
        thump = np.sin(TWO_PI * (120.0 * np.exp(-t_b / 0.08) + 38.0) * t_b) * np.exp(-t_b / 0.14) * 0.55
        whoosh = bandpass(rng.standard_normal(n_b).astype(np.float32), 280.0, 2600.0) * np.clip(t_b / 0.05, 0.0, 1.0) * np.exp(-t_b / 0.65) * 0.48
        if len(gun2_h) > 32:
            m = min(len(gun2_h), n_b)
            padded[:m] += lowpass(gun2_h[:m], 450.0, order=2) * 0.4
        rpg_bodies.append((fade_in_out(padded + thump + whoosh, 3.0, 180.0), True, f"{src_name} + backblast"))
    emit_weapon_layers("RPG_ATGM_Launch", rpg_bodies, heavy=True, with_crack=False, tail_lpf=1900.0, tail_sec=2.1, real_click=real_click_heavy)

    # 6. ATGM_Flight (stereo seamless loop)
    print("[6/16] ATGM_Flight loop...")
    msl_mid = missile_full[int(0.25 * SR):min(len(missile_full), int(2.2 * SR))]
    for k in range(1, 5):
        dur_l = 3.6
        n_l = int(dur_l * SR)
        t_l = np.arange(n_l, dtype=np.float32) / SR
        base = np.resize(msl_mid, n_l).astype(np.float32)
        base = resample_linear(base, float(rng.uniform(0.90, 1.12)))
        if len(base) < n_l:
            base = np.resize(base, n_l)
        else:
            base = base[:n_l]
        roar = bandpass(rng.standard_normal(n_l).astype(np.float32), 320.0, 3400.0, order=2)
        whistle = np.sin(TWO_PI * (float(rng.uniform(620.0, 880.0)) + 18.0 * np.sin(TWO_PI * 2.1 * t_l)) * t_l) * 0.08
        sig = 0.55 * (base / max(float(np.max(np.abs(base))), 1e-5)) + 0.35 * roar + whistle
        st = make_seamless_loop(mono_to_stereo_widen(sig, rng, delay_ms=5.0, width=0.45), xfade_sec=0.45)
        emit("ATGM_Flight", "Loop", k, st, True, -20.0, -2.0, "missile launch.ogg + rocket motor synth", True, "bandpass+whistle+seamless_loop")

    # 7. TankCannon (cannon_fire.ogg + sub-bass boom + metallic breech)
    print("[7/16] TankCannon...")
    cannon_raw = trim_whole_clip(decode_mono_safe(cm_dir / "cannon_fire.ogg"), max_dur_sec=3.0, fade_out_ms=280.0)
    exp2_raw = trim_whole_clip(decode_mono_safe(exp_dir / "explosion2.ogg"), max_dur_sec=0.9)
    tc_bodies: List[Tuple[np.ndarray, bool, str]] = []
    for k in range(5):
        c = resample_linear(cannon_raw, float(rng.uniform(0.84, 1.06)))
        n_c = len(c)
        t_c = np.arange(n_c, dtype=np.float32) / SR
        # Layer deep chest-thump cannon punch + crisp muzzle crack
        sub = np.sin(TWO_PI * (88.0 * np.exp(-t_c / 0.11) + 32.0) * t_c) * np.exp(-t_c / 0.24) * 0.45
        e_pad = np.zeros(n_c, dtype=np.float32)
        me = min(n_c, len(exp2_raw))
        e_pad[:me] = lowpass(exp2_raw[:me], 480.0, order=2) * 0.35
        mix = fade_in_out(c + sub + e_pad, 2.0, 220.0)
        tc_bodies.append((mix, k > 0, "cannon_missile/cannon_fire.ogg + sub"))
    emit_weapon_layers("TankCannon", tc_bodies, heavy=True, with_crack=False, tail_lpf=1800.0, tail_sec=2.6,
                       real_click=real_click_heavy, body_lufs=-16.5)

    # 8. Autocannon (Savage 10 .300 / SKS / shotgun pitched down for 25-30mm Bushmaster/BMP thump)
    print("[8/16] Autocannon...")
    sav = slice_shots(decode_mono_safe(lib_dir / "Savage 10 .300 Blackout" / "T_27P.wav"), min_gap_sec=0.8, max_dur_sec=1.0)
    shotgun = slice_shots(decode_mono_safe(lib_dir / "Mossberg" / "N_30P.wav"), min_gap_sec=0.8, max_dur_sec=1.0)
    ac_src = sav + shotgun + sks[:2]
    ac_bodies: List[Tuple[np.ndarray, bool, str]] = []
    for k in range(5):
        base = ac_src[k % len(ac_src)]
        # Pitch down to ~0.58-0.70 for heavy 25mm/30mm cannon punch
        p = resample_linear(base, float(rng.uniform(0.56, 0.72)))
        p = p[:min(len(p), int(0.85 * SR))]
        t_p = np.arange(len(p), dtype=np.float32) / SR
        thump = np.sin(TWO_PI * (145.0 * np.exp(-t_p / 0.05) + 46.0) * t_p) * np.exp(-t_p / 0.11) * 0.42
        ac_bodies.append((fade_in_out(p + thump, 1.5, 95.0), True, "Savage10/Mossberg/SKS pitched down + thump"))
    emit_weapon_layers("Autocannon", ac_bodies, heavy=True, with_crack=True, tail_lpf=2100.0, tail_sec=1.7,
                       real_click=real_click_heavy, crack_heavier=True, body_lufs=-17.5)

    # 9. Mortar_Launch (hollow tube thoomp)
    print("[9/16] Mortar_Launch...")
    mt_bodies: List[Tuple[np.ndarray, bool, str]] = []
    for k in range(4):
        dur_m = 0.85
        n_m = int(dur_m * SR)
        t_m = np.arange(n_m, dtype=np.float32) / SR
        f_tube = float(rng.uniform(118.0, 152.0))
        # Characteristic hollow mortar "thoomp" pitch drop
        thoomp = (
            np.sin(TWO_PI * (f_tube * (1.0 + 0.35 * np.exp(-t_m / 0.035))) * t_m) * np.exp(-t_m / 0.13)
            + 0.42 * np.sin(TWO_PI * (f_tube * 2.15) * t_m) * np.exp(-t_m / 0.075)
        )
        puff = bandpass(rng.standard_normal(n_m).astype(np.float32), 180.0, 950.0, order=2) * np.exp(-t_m / 0.16) * 0.55
        cb = np.zeros(n_m, dtype=np.float32)
        mc = min(n_m, len(cannon_raw))
        cb[:mc] = lowpass(cannon_raw[:mc], 340.0, order=3) * 0.42
        mt_bodies.append((fade_in_out(0.75 * thoomp + puff + cb, 2.0, 160.0), True, "cannon_fire.ogg LPF + mortar tube synth"))
    emit_weapon_layers("Mortar_Launch", mt_bodies, heavy=True, with_crack=False, tail_lpf=1600.0, tail_sec=1.9, real_click=real_click_heavy)

    # 10. Artillery_Launch (155mm massive howitzer blast)
    print("[10/16] Artillery_Launch...")
    art_bodies: List[Tuple[np.ndarray, bool, str]] = []
    for k in range(4):
        c = resample_linear(cannon_raw, float(rng.uniform(0.62, 0.76)))
        n_a = min(len(c), int(3.2 * SR))
        c = c[:n_a]
        t_a = np.arange(n_a, dtype=np.float32) / SR
        sub = np.sin(TWO_PI * (72.0 * np.exp(-t_a / 0.18) + 25.0) * t_a) * np.exp(-t_a / 0.45) * 0.65
        crack_top = highpass(rng.standard_normal(n_a).astype(np.float32), 900.0) * np.exp(-t_a / 0.065) * 0.35
        mix = fade_in_out(c + sub + crack_top, 2.5, 320.0)
        art_bodies.append((mix, True, "cannon_fire.ogg pitched down + 155mm sub"))
    emit_weapon_layers("Artillery_Launch", art_bodies, heavy=True, with_crack=False, tail_lpf=1450.0, tail_sec=3.0,
                       real_click=real_click_heavy, body_lufs=-16.0)

    # 11-13. Explosions (Small, Medium, Large — Near & Far each, >=4 variations)
    print("[11/16] Explosions (Small/Medium/Large Near & Far)...")
    exp_multi = slice_shots(decode_mono_safe(exp_dir / "explosions.ogg"), min_gap_sec=0.85, max_dur_sec=3.2, rel_thresh=0.14, rise_ratio=1.5)
    exp_chunky = trim_whole_clip(decode_mono_safe(exp_dir / "Chunky Explosion.mp3"), max_dur_sec=4.2, fade_out_ms=260.0)
    exp_single = trim_whole_clip(decode_mono_safe(exp_dir / "explosion.wav"), max_dur_sec=1.5, fade_out_ms=140.0)
    exp_1 = trim_whole_clip(decode_mono_safe(exp_dir / "explosion1_0.ogg"), max_dur_sec=3.6, fade_out_ms=260.0)
    exp_3 = trim_whole_clip(decode_mono_safe(exp_dir / "explosion3.ogg"), max_dur_sec=2.0, fade_out_ms=180.0)
    exp_4 = trim_whole_clip(decode_mono_safe(exp_dir / "explosions4.ogg"), max_dur_sec=1.0, fade_out_ms=120.0)
    exp_far_a = trim_whole_clip(decode_mono_safe(exp_dir / "explosion_somewhere_far.mp3"), max_dur_sec=3.2, fade_out_ms=280.0)
    exp_far_b = trim_whole_clip(decode_mono_safe(exp_dir / "NenadSimic - Muffled Distant Explosion.wav"), max_dur_sec=4.5, fade_out_ms=340.0)

    small_near = [exp_single, exp_2 := exp2_raw, exp_4, exp_3]
    small_far_src = [exp_far_a] + [derive_tail(s, rng, heavy=False, lpf_hz=1900.0, tail_sec=1.9) for s in small_near[:3]]
    for i, s in enumerate(small_near, 1):
        emit("Explosion_Small", "Near", i, s, False, -17.5, -1.0, "explosions pack", False, "trim+fade+LUFS")
    for i, s in enumerate(small_far_src[:4], 1):
        emit("Explosion_Small", "Far", i, s, False, -22.5, -2.5, "explosion_somewhere_far/derived", i > 1, "LPF1900+desert_slapback_IR")

    med_near_base = [exp_1, exp_3] + exp_multi[:3]
    med_near = ensure_min_variations(med_near_base, 5, rng, pitch_range=(0.90, 1.06), label="Explosion_Medium")
    for i, (s, drv) in enumerate(med_near[:5], 1):
        emit("Explosion_Medium", "Near", i, s, False, -16.5, -1.0, "explosions pack", drv, "slice+trim+fade+LUFS")
        f_sig = exp_far_b if i == 1 else derive_tail(s, rng, heavy=True, lpf_hz=1550.0, tail_sec=2.6)
        emit("Explosion_Medium", "Far", i, f_sig, False, -22.0, -2.5, "NenadSimic/derived", i > 1, "LPF1550+desert_slapback_IR")

    # Large: chunky + pitched-down heavy layers + deep sub shock
    large_base = [exp_chunky, exp_1] + exp_multi[2:5]
    large_near: List[Tuple[np.ndarray, bool]] = []
    for k in range(5):
        src = large_base[k % len(large_base)]
        s = resample_linear(src, float(rng.uniform(0.68, 0.84)))
        s = s[:min(len(s), int(4.6 * SR))]
        t_s = np.arange(len(s), dtype=np.float32) / SR
        sub = np.sin(TWO_PI * (64.0 * np.exp(-t_s / 0.25) + 22.0) * t_s) * np.exp(-t_s / 0.65) * 0.55
        large_near.append((fade_in_out(s + sub, 3.0, 360.0), True))
    for i, (s, drv) in enumerate(large_near, 1):
        emit("Explosion_Large", "Near", i, s, False, -15.5, -1.0, "Chunky/explosions.ogg pitched down + sub", drv, "pitch_down+sub+fade+LUFS")
        f_sig = derive_tail(exp_far_b if (i % 2 == 0) else s, rng, heavy=True, lpf_hz=1150.0, tail_sec=3.6)
        emit("Explosion_Large", "Far", i, f_sig, False, -21.0, -2.0, "NenadSimic/derived large far", True, "LPF1150+desert_slapback_IR")

    # 14. BulletImpact_Dirt / Metal / Concrete (4+ variations each)
    print("[12/16] BulletImpact (Dirt/Metal/Concrete)...")
    pop_ref = real_pops if real_pops else [exp_4]
    for i in range(1, 6):
        emit("BulletImpact_Dirt", "Impact", i, make_impact_dirt(rng, exp_single), False, -19.0, -1.5, "derived (explosion LPF + desert grit)", True, "thud+sand_spray+grains")
        emit("BulletImpact_Metal", "Impact", i, make_impact_metal(rng, pop_ref[i % len(pop_ref)]), False, -19.0, -1.5, "derived (pop + modal clang + zing)", True, "modal_clang+ricochet_zing")
        emit("BulletImpact_Concrete", "Impact", i, make_impact_concrete(rng, pop_ref[i % len(pop_ref)]), False, -19.0, -1.5, "derived (pop + masonry debris)", True, "chip_crack+stone_debris")

    # 15. Engine_Light / Engine_Heavy / Track loops (stereo seamless)
    print("[13/16] Engine_Light loops...")
    eng_src = decode_mono_safe(he_dir / "engine_sound.mp3")
    gen_src = decode_mono_safe(he_dir / "loop_generator_1.mp3")
    # Slice 4 steady segments from engine_sound.mp3
    seg_len = int(4.4 * SR)
    starts = [int(s * SR) for s in (2.0, 6.2, 10.4, 14.5)]
    for k, st in enumerate(starts, 1):
        seg = eng_src[st:min(len(eng_src), st + seg_len)]
        if len(seg) < int(2.5 * SR):
            seg = np.resize(eng_src, seg_len)
        seg = resample_linear(seg, float(rng.uniform(0.95, 1.06)))
        seg = highpass(seg, 45.0, order=2)
        loop = make_seamless_loop(mono_to_stereo_widen(seg, rng, delay_ms=6.0, width=0.22), xfade_sec=0.55)
        emit("Engine_Light", "Loop", k, loop, True, -20.0, -2.0, "helicopter_engine/engine_sound.mp3", False, "slice+HPF45+seamless_loop")

    print("[14/16] Engine_Heavy loops (pitched down + diesel rumble + track clank)...")
    for k in range(1, 5):
        base_s = eng_src[int((1.5 + (k - 1) * 3.0) * SR):]
        base_s = base_s[:min(len(base_s), int(3.8 * SR))]
        pitched = resample_linear(base_s, float(rng.uniform(0.50, 0.62)))
        n_h = min(len(pitched), int(5.0 * SR))
        pitched = pitched[:n_h]
        t_h = np.arange(n_h, dtype=np.float32) / SR
        # Layer generator chug pitched down + deep diesel sub rumble + soft-clip harmonics
        gen_p = np.resize(resample_linear(gen_src, float(rng.uniform(0.55, 0.68))), n_h)
        chug = 0.72 + 0.28 * np.sin(TWO_PI * float(rng.uniform(16.0, 22.0)) * t_h)
        rumble = lowpass(rng.standard_normal(n_h).astype(np.float32), 135.0, order=3) * 0.55
        diesel = np.tanh((pitched * 0.75 + gen_p * 0.40) * chug * 1.4) + rumble
        # Subtle rhythmic tank track clank layered underneath
        tr_st = synth_track_loop(rng, dur_sec=float(n_h) / SR + 0.6, cadence_hz=float(rng.uniform(6.8, 8.6)))
        tr_m = np.resize(0.5 * (tr_st[:, 0] + tr_st[:, 1]), n_h)
        combined = 0.78 * (diesel / max(float(np.max(np.abs(diesel))), 1e-5)) + 0.24 * (tr_m / max(float(np.max(np.abs(tr_m))), 1e-5))
        loop = make_seamless_loop(mono_to_stereo_widen(combined, rng, delay_ms=8.5, width=0.28), xfade_sec=0.65)
        emit("Engine_Heavy", "Loop", k, loop, True, -19.5, -2.0, "engine_sound.mp3+loop_generator_1.mp3+track_synth", True, "pitch_down+rumble+track_clank+seamless_loop")

    print("[15/16] Track loops...")
    for k, cad in enumerate((6.4, 7.6, 8.8, 10.0), 1):
        loop = synth_track_loop(rng, dur_sec=4.6, cadence_hz=cad)
        emit("Track", "Loop", k, loop, True, -20.5, -2.0, "synthesized tank track clank + gravel", True, f"clank_cadence_{cad:.1f}Hz+seamless_loop")

    # 16. Heli_Rotor loops
    print("[16/16] Heli_Rotor loops...")
    heli_a = decode_mono_safe(he_dir / "heli.ogg")
    heli_b = decode_mono_safe(he_dir / "helicopter.mp3")
    heli_cuts = [
        (heli_a, 4.0, 9.2, "helicopter_engine/heli.ogg"),
        (heli_a, 11.0, 16.2, "helicopter_engine/heli.ogg"),
        (heli_b, 6.0, 11.2, "helicopter_engine/helicopter.mp3"),
        (heli_b, 16.0, 21.2, "helicopter_engine/helicopter.mp3"),
    ]
    for k, (src_h, t0, t1, sname) in enumerate(heli_cuts, 1):
        seg = src_h[int(t0 * SR):min(len(src_h), int(t1 * SR))]
        if len(seg) < int(3.0 * SR):
            seg = np.resize(src_h, int(5.0 * SR))
        # Emphasize authentic rotor blade-slap warmth and tame shrill whine for RTS camera
        warm = seg + 0.32 * lowpass(seg, 180.0, order=2)
        warm = lowpass(warm, 6800.0, order=2)
        loop = make_seamless_loop(mono_to_stereo_widen(warm, rng, delay_ms=10.0, width=0.40), xfade_sec=0.65)
        emit("Heli_Rotor", "Loop", k, loop, True, -20.0, -2.0, sname, False, "slice+blade_warmth+seamless_loop")

    index = {
        "schema_version": 1,
        "sample_rate": SR,
        "bit_depth": 16,
        "total_files": len(index_entries),
        "class_counts": dict(sorted(class_counts.items())),
        "assets": index_entries,
    }
    out_root.mkdir(parents=True, exist_ok=True)
    index_path = out_root / "INDEX.json"
    with index_path.open("w", encoding="utf-8") as f:
        json.dump(index, f, indent=2)

    print(f"\nDONE: {len(index_entries)} WAV files written to {out_root}")
    for k, v in sorted(class_counts.items()):
        print(f"  {k:24s}: {v}")
    return index


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description="Process CC0 combat audio into layered UE 5.8 WAV bank.")
    parser.add_argument("--src", type=Path, default=Path(r"C:\WW3_Build\_Staging\CC0\audio"),
                        help="Path to CC0 staging audio directory.")
    parser.add_argument("--out", type=Path, default=script_dir / "out",
                        help="Output directory for processed WAVs and INDEX.json.")
    parser.add_argument("--seed", type=int, default=1337, help="Deterministic RNG seed.")
    args = parser.parse_args()

    build_library(args.src, args.out, seed=args.seed)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
