#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 7 Cinema-Grade Combat SFX & Tactical Music Synthesizer
===========================================================================
Generates 78 48kHz 16-bit PCM WAV files into:
  C:\\WW3_Build\\_Staging\\Wave7\\Audio\\
plus manifest JSON:
  C:\\WW3_Build\\_Staging\\Wave7\\Audio\\wave7_audio_manifest.json

Banks:
  1. Massive & Layered Explosions (24 mono WAVs):
     - SFX_ExpMassive_Near_01..06.wav   (2.8-3.6s)
     - SFX_ExpMassive_Sub_01..06.wav    (2.5-3.2s)
     - SFX_ExpMassive_Far_01..06.wav    (3.2-4.4s)
     - SFX_ExpDebris_Rain_01..06.wav    (1.8-2.6s)
  2. Heavy .50-Cal / 12.7mm / DShK Machine Gun (18 mono WAVs):
     - SFX_HMG_Body_01..06.wav
     - SFX_HMG_Crack_01..06.wav
     - SFX_HMG_Tail_01..06.wav
  3. Dedicated Missile, MLRS, SAM, Cruise, Bomb & Torpedo SFX (32 mono WAVs):
     - SFX_MLRS_Salvo_Launch_01..06.wav       (1.6-2.2s)
     - SFX_SAM_Interceptor_Launch_01..06.wav  (1.4-2.0s)
     - SFX_Cruise_Turbojet_Loop_01..02.wav    (4.0s seamless loop)
     - SFX_Artillery_Incoming_Whistle_01..06.wav (1.3-1.9s)
     - SFX_Torpedo_Launch_01..04.wav          (1.8s)
     - SFX_Sonar_Ping_01..02.wav              (2.0s)
     - SFX_Shell_Casing_Clink_01..06.wav      (0.45s)
  4. Modern Military Ambient/Calm Music Beds (4 stereo 45-60s seamless loops):
     - MUS_WW3_Calm_Briefing_01.wav   (48.0s, D minor)
     - MUS_WW3_Calm_Recon_02.wav      (51.2s, C minor)
     - MUS_WW3_Calm_Deployment_03.wav (52.5s, E minor)
     - MUS_WW3_Calm_Standby_04.wav    (48.0s, A minor)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      C:\\WW3_Build\\Tools\\coh_audio\\gen_wave7_cinema_sfx.py
"""

from __future__ import annotations

import json
import math
import time
import wave
from pathlib import Path
from typing import Callable, Dict, List, Optional, Tuple

import numpy as np


SR = 48000
TWO_PI = 2.0 * math.pi
DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Wave7\Audio")
DEFAULT_MANIFEST = DEFAULT_OUT_DIR / "wave7_audio_manifest.json"


# ---------------------------------------------------------------------------
# Core DSP, Physical Filtering & Loudness Primitives
# ---------------------------------------------------------------------------
def _next_pow2(n: int) -> int:
    return 1 << (max(1, n) - 1).bit_length()


def remove_dc(x: np.ndarray) -> np.ndarray:
    if x.size == 0:
        return x.astype(np.float32)
    if x.ndim == 2:
        mean = np.mean(x, axis=0, dtype=np.float64, keepdims=True)
        return (x.astype(np.float64) - mean).astype(np.float32)
    return (x.astype(np.float64) - float(np.mean(x, dtype=np.float64))).astype(np.float32)


def _minimum_phase_filter(
    x: np.ndarray,
    mag_fn: Callable[[np.ndarray], np.ndarray],
    sr: int = SR,
) -> np.ndarray:
    """Causal minimum-phase FFT filter (zero pre-ringing on sharp transients)."""
    n_orig = len(x)
    if n_orig == 0:
        return x.astype(np.float32)
    n_fft = _next_pow2(max(2048, n_orig * 2))
    freqs = np.fft.rfftfreq(n_fft, d=1.0 / sr)
    mag = np.maximum(np.asarray(mag_fn(freqs), dtype=np.float64), 1e-6)

    log_mag_full = np.empty(n_fft, dtype=np.float64)
    log_mag_full[: len(mag)] = np.log(mag)
    log_mag_full[len(mag) :] = np.log(mag[-2:0:-1])
    cep = np.fft.ifft(log_mag_full).real
    cep_min = np.zeros(n_fft, dtype=np.float64)
    cep_min[0] = cep[0]
    half = n_fft // 2
    cep_min[1:half] = 2.0 * cep[1:half]
    cep_min[half] = cep[half]
    h_min = np.fft.rfft(np.fft.ifft(np.exp(np.fft.fft(cep_min))).real)

    y = np.fft.irfft(np.fft.rfft(x.astype(np.float64), n=n_fft) * h_min, n=n_fft)
    return y[:n_orig].astype(np.float32)


def minphase_bandpass(
    x: np.ndarray,
    f_low: float,
    f_high: float,
    order: int = 3,
    sr: int = SR,
) -> np.ndarray:
    def _mag(f: np.ndarray) -> np.ndarray:
        f_safe = np.maximum(f, 1.0)
        hp = 1.0 / np.sqrt(1.0 + (max(f_low, 4.0) / f_safe) ** (2 * order)) if f_low > 1.0 else np.ones_like(f_safe)
        lp = 1.0 / np.sqrt(1.0 + (f_safe / max(f_high, f_low + 20.0)) ** (2 * order)) if f_high < 0.49 * sr else np.ones_like(f_safe)
        return hp * lp
    return _minimum_phase_filter(x, _mag, sr)


def minphase_lowpass(x: np.ndarray, cutoff_hz: float, order: int = 3, sr: int = SR) -> np.ndarray:
    return _minimum_phase_filter(
        x,
        lambda f: 1.0 / np.sqrt(1.0 + (f / max(cutoff_hz, 15.0)) ** (2 * order)),
        sr,
    )


def minphase_highpass(x: np.ndarray, cutoff_hz: float, order: int = 3, sr: int = SR) -> np.ndarray:
    return _minimum_phase_filter(
        x,
        lambda f: 1.0 / np.sqrt(1.0 + (max(cutoff_hz, 6.0) / np.maximum(f, 1.0)) ** (2 * order)),
        sr,
    )


def fft_bandpass(
    x: np.ndarray,
    f_low: float,
    f_high: float,
    sr: int = SR,
    periodic: bool = False,
    order: int = 3,
) -> np.ndarray:
    """Zero-phase FFT bandpass (use periodic=True on exact-length loops)."""
    n = len(x)
    if n == 0:
        return x.astype(np.float32)
    nfft = n if periodic else _next_pow2(n)
    spec = np.fft.rfft(x.astype(np.float64), n=nfft)
    freqs = np.fft.rfftfreq(nfft, d=1.0 / sr)
    mag = np.ones_like(freqs, dtype=np.float64)
    if f_low > 0.5:
        r_lo = freqs / f_low
        mag *= (r_lo ** (2 * order)) / np.sqrt(1.0 + r_lo ** (4 * order))
    if f_high < 0.49 * sr:
        r_hi = freqs / f_high
        mag *= 1.0 / np.sqrt(1.0 + r_hi ** (2 * order))
    out = np.fft.irfft(spec * mag, n=nfft)[:n]
    return out.astype(np.float32)


def fft_convolve(x: np.ndarray, ir: np.ndarray) -> np.ndarray:
    n_out = len(x) + len(ir) - 1
    n_fft = _next_pow2(n_out)
    y = np.fft.irfft(
        np.fft.rfft(x.astype(np.float64), n=n_fft) * np.fft.rfft(ir.astype(np.float64), n=n_fft),
        n=n_fft,
    )
    return y[:n_out].astype(np.float32)


def tv_bandpass_noise(
    rng: np.random.Generator,
    n: int,
    f_center: np.ndarray,
    bandwidth_ratio: float = 0.35,
    sr: int = SR,
    win_len: int = 1024,
    hop: int = 256,
) -> np.ndarray:
    """Vectorized overlap-add STFT bandpass noise with time-varying center frequency."""
    noise = rng.standard_normal(n).astype(np.float32)
    pad_len = win_len + hop
    padded = np.pad(noise, (0, pad_len))
    starts = np.arange(0, n, hop)
    # Build frame matrix via strided indexing
    idx = starts[:, None] + np.arange(win_len)[None, :]
    win = np.hanning(win_len).astype(np.float32)
    frames = padded[idx] * win[None, :]

    mid_idx = np.minimum(n - 1, starts + win_len // 2)
    fc = np.maximum(35.0, f_center[mid_idx]).astype(np.float32)[:, None]
    bw = np.maximum(30.0, fc * bandwidth_ratio)
    freqs = np.fft.rfftfreq(win_len, d=1.0 / sr).astype(np.float32)[None, :]

    resp = np.exp(-0.5 * ((freqs - fc) / bw) ** 2).astype(np.float32)
    spec = np.fft.rfft(frames, axis=-1)
    filt = np.fft.irfft(spec * resp, n=win_len, axis=-1).astype(np.float32) * win[None, :]

    out = np.zeros(n + pad_len, dtype=np.float32)
    norm = np.zeros(n + pad_len, dtype=np.float32)
    win_sq = win * win
    for k, st in enumerate(starts):
        out[st : st + win_len] += filt[k]
        norm[st : st + win_len] += win_sq
    norm = np.maximum(norm[:n], 1e-6)
    return (out[:n] / norm).astype(np.float32)


def friedlander_n_wave(
    t: np.ndarray,
    t0: float,
    pos_dur: float,
    amp: float = 1.0,
) -> np.ndarray:
    """Physical Friedlander / shockwave N-wave pressure pulse starting at t0."""
    dt = t - t0
    tau = dt / max(pos_dur, 1e-4)
    active = (dt >= 0.0) & (tau <= 4.5)
    tau_safe = np.where(active, tau, 0.0)
    # Rapid 0.25ms shock rise + Friedlander pressure-rarefaction decay
    rise = np.minimum(1.0, np.maximum(0.0, dt) / 0.00028)
    p = (1.0 - tau_safe) * np.exp(-1.35 * tau_safe) * rise
    return np.where(active, p * amp, 0.0).astype(np.float32)


def asym_saturate(x: np.ndarray, drive: float = 1.35, asym: float = 0.22) -> np.ndarray:
    """Asymmetric soft-clipping saturation adding warm even + odd harmonics."""
    y = np.tanh(x * drive + asym * (x * x))
    return remove_dc(y / max(math.tanh(drive), 1e-4))


def damped_modes(
    t: np.ndarray,
    t0: float,
    modes: List[Tuple[float, float, float]],
    attack_s: float = 0.001,
) -> np.ndarray:
    """Sum of exponentially decaying metallic/structural modal resonances."""
    dt = np.maximum(0.0, t - t0)
    mask = (t >= t0).astype(np.float32)
    atk = np.minimum(1.0, dt / max(attack_s, 1e-5)) * mask
    out = np.zeros_like(t, dtype=np.float32)
    for freq, amp, decay_rate in modes:
        out += amp * np.sin(TWO_PI * freq * dt) * np.exp(-dt * decay_rate)
    return (out * atk).astype(np.float32)


def fade_edges(
    x: np.ndarray,
    fade_in_ms: float = 2.0,
    fade_out_ms: float = 35.0,
    sr: int = SR,
) -> np.ndarray:
    y = x.copy()
    n_in = min(len(y) // 4, int(sr * fade_in_ms * 0.001))
    n_out = min(len(y) // 2, int(sr * fade_out_ms * 0.001))
    if n_in > 1:
        ramp = 0.5 * (1.0 - np.cos(np.linspace(0.0, math.pi, n_in, dtype=np.float32)))
        if y.ndim == 2:
            y[:n_in] *= ramp[:, None]
        else:
            y[:n_in] *= ramp
    if n_out > 1:
        ramp = (0.5 * (1.0 + np.cos(np.linspace(0.0, math.pi, n_out, dtype=np.float32)))) ** 1.15
        if y.ndim == 2:
            y[-n_out:] *= ramp[:, None]
        else:
            y[-n_out:] *= ramp
    return y


def crossfade_loop(x_ext: np.ndarray, target_len: int, xfade_len: int) -> np.ndarray:
    """Equal-power overlap-add loop crossfade from an extended continuous buffer."""
    out = x_ext[:target_len].copy()
    alpha = np.linspace(0.0, 1.0, xfade_len, endpoint=False, dtype=np.float32)
    w_tail = np.cos(0.5 * np.pi * alpha).astype(np.float32)
    w_head = np.sin(0.5 * np.pi * alpha).astype(np.float32)
    if out.ndim == 2:
        w_tail = w_tail[:, None]
        w_head = w_head[:, None]
    out[:xfade_len] = x_ext[target_len : target_len + xfade_len] * w_tail + out[:xfade_len] * w_head
    return out


def roll_to_min_seam(x: np.ndarray) -> np.ndarray:
    """Circularly shift a continuous loop to its smallest adjacent-sample seam near zero."""
    if x.ndim == 2:
        diffs = np.sum(np.abs(x - np.roll(x, 1, axis=0)) + 0.12 * np.abs(x), axis=1)
        idx = int(np.argmin(diffs))
        return np.roll(x, -idx, axis=0).astype(np.float32)
    diffs = np.abs(x - np.roll(x, 1)) + 0.12 * np.abs(x)
    idx = int(np.argmin(diffs))
    return np.roll(x, -idx).astype(np.float32)


def make_outdoor_ir(
    rng: np.random.Generator,
    tail_sec: float = 1.6,
    style: str = "valley",
    sr: int = SR,
) -> np.ndarray:
    """
    Physical multi-tap canyon/urban early reflections + diffused late outdoor tail.
    """
    n = int(tail_sec * sr)
    ir = np.zeros(n, dtype=np.float32)
    t = np.arange(n, dtype=np.float32) / sr

    if style == "urban":
        # Concrete building walls + street canyon slapbacks
        taps = [
            (rng.uniform(0.018, 0.032), 0.55, 4200.0, 6.0),
            (rng.uniform(0.052, 0.078), 0.44, 3100.0, 11.0),
            (rng.uniform(0.105, 0.145), 0.34, 2300.0, 18.0),
            (rng.uniform(0.190, 0.255), 0.24, 1650.0, 26.0),
            (rng.uniform(0.320, 0.430), 0.16, 1150.0, 38.0),
            (rng.uniform(0.510, 0.680), 0.09, 780.0, 52.0),
        ]
        decay = 0.34
        diff_lpf = 2100.0
    elif style == "canyon":
        # Wide valley / mountain ridge echoes
        taps = [
            (rng.uniform(0.090, 0.135), 0.52, 2600.0, 18.0),
            (rng.uniform(0.210, 0.290), 0.40, 1850.0, 28.0),
            (rng.uniform(0.380, 0.500), 0.30, 1250.0, 42.0),
            (rng.uniform(0.620, 0.800), 0.21, 840.0, 60.0),
            (rng.uniform(0.920, 1.180), 0.14, 520.0, 82.0),
        ]
        decay = 0.52
        diff_lpf = 1450.0
    else:  # valley / open battlefield
        taps = [
            (rng.uniform(0.045, 0.075), 0.48, 3200.0, 12.0),
            (rng.uniform(0.135, 0.195), 0.36, 2200.0, 22.0),
            (rng.uniform(0.270, 0.360), 0.25, 1450.0, 34.0),
            (rng.uniform(0.460, 0.600), 0.16, 950.0, 48.0),
            (rng.uniform(0.720, 0.940), 0.09, 600.0, 68.0),
        ]
        decay = 0.42
        diff_lpf = 1750.0

    for t_s, amp, hi_hz, spread_ms in taps:
        c = int(t_s * sr)
        w = max(16, int(spread_ms * 0.001 * sr))
        if c + w < n:
            burst = rng.standard_normal(w).astype(np.float32) * np.hanning(w).astype(np.float32)
            burst = minphase_lowpass(burst, hi_hz, order=2, sr=sr)
            ir[c : c + w] += burst * amp

    # Diffused outdoor scatter tail
    diffuse = rng.standard_normal(n).astype(np.float32) * np.exp(-t / decay)
    diffuse *= np.clip((t - 0.03) / 0.09, 0.0, 1.0)
    ir += minphase_lowpass(diffuse, diff_lpf, order=2, sr=sr) * 0.14
    ir = minphase_highpass(ir, 42.0, order=2, sr=sr)
    norm = float(np.sqrt(np.sum(ir * ir, dtype=np.float64) + 1e-9))
    return (ir / norm).astype(np.float32)


# ---------------------------------------------------------------------------
# BS.1770 K-Weighted Loudness & Peak-Safe Limiter
# ---------------------------------------------------------------------------
def _k_weight_mag(freqs: np.ndarray) -> np.ndarray:
    f = np.maximum(freqs, 1.0)
    fc_s = 1681.974450955533
    r2 = (f / fc_s) ** 2
    g_shelf = 1.5848931924611136
    mag_shelf = np.sqrt((g_shelf * g_shelf * r2 * r2 + 1.0) / (r2 * r2 + 1.0))
    fc_hp = 38.13547087602444
    r_hp = fc_hp / f
    mag_hp = 1.0 / np.sqrt(1.0 + r_hp ** 4)
    return (mag_shelf * mag_hp).astype(np.float32)


def measure_lufs_and_stats(audio: np.ndarray, sr: int = SR) -> Dict[str, float]:
    x = np.asarray(audio, dtype=np.float32)
    peak = float(np.max(np.abs(x))) if x.size else 0.0
    peak_db = 20.0 * math.log10(max(peak, 1e-7))
    rms = float(np.sqrt(np.mean(x.astype(np.float64) ** 2) + 1e-12))
    rms_db = 20.0 * math.log10(max(rms, 1e-7))
    dc = float(np.max(np.abs(np.mean(x, axis=0, dtype=np.float64)))) if x.ndim == 2 else float(abs(np.mean(x, dtype=np.float64)))

    n_fft = _next_pow2(x.shape[0])
    freqs = np.fft.rfftfreq(n_fft, d=1.0 / sr)
    kw = _k_weight_mag(freqs)

    if x.ndim == 2:
        k_power = np.zeros(x.shape[0], dtype=np.float32)
        for c in range(x.shape[1]):
            yc = np.fft.irfft(np.fft.rfft(x[:, c], n=n_fft) * kw, n=n_fft)[: x.shape[0]]
            k_power += yc * yc
    else:
        y = np.fft.irfft(np.fft.rfft(x, n=n_fft) * kw, n=n_fft)[: x.shape[0]]
        k_power = (y * y).astype(np.float32)

    blk = max(1, int(sr * 0.02))
    n_blk = len(k_power) // blk
    if n_blk >= 1:
        bpow = k_power[: n_blk * blk].reshape(n_blk, blk).mean(axis=1)
        bmax = float(np.max(bpow))
        active = bpow[bpow >= max(bmax * (10.0 ** (-1.8)), 1e-10)]
        mean_pow = float(np.mean(active)) if active.size > 0 else float(np.mean(bpow))
    else:
        mean_pow = float(np.mean(k_power))
    lufs = -0.691 + 10.0 * math.log10(max(mean_pow, 1e-12))

    return {
        "duration_sec": round(x.shape[0] / sr, 4),
        "samples": int(x.shape[0]),
        "channels": int(x.shape[1]) if x.ndim == 2 else 1,
        "lufs": round(lufs, 2),
        "rms_dbfs": round(rms_db, 2),
        "peak_dbfs": round(peak_db, 2),
        "dc_offset": dc,
    }


def soft_limit(x: np.ndarray, ceiling_db: float = -1.0, knee_ratio: float = 0.72) -> np.ndarray:
    ceil = 10.0 ** (ceiling_db / 20.0)
    knee = ceil * knee_ratio
    ax = np.abs(x)
    out = x.copy()
    mask = ax > knee
    if np.any(mask):
        over = (ax[mask] - knee) / max(ceil - knee, 1e-6)
        shaped = knee + (ceil - knee) * np.tanh(over)
        out[mask] = np.sign(x[mask]) * shaped
    return np.clip(out, -ceil, ceil).astype(np.float32)


def master_lufs(
    x: np.ndarray,
    target_lufs: float,
    ceiling_db: float = -1.0,
) -> np.ndarray:
    """Zero DC, gain to target active LUFS, and soft-limit peaks strictly <= ceiling_db."""
    y = remove_dc(x)
    for _ in range(2):
        st = measure_lufs_and_stats(y)
        if st["lufs"] <= -65.0:
            break
        gain_db = max(-24.0, min(30.0, target_lufs - st["lufs"]))
        y = y * (10.0 ** (gain_db / 20.0))
        ceil = 10.0 ** (ceiling_db / 20.0)
        if float(np.max(np.abs(y))) > ceil:
            y = soft_limit(y, ceiling_db=ceiling_db)
        y = remove_dc(y)
    ceil = 10.0 ** (ceiling_db / 20.0)
    pk = float(np.max(np.abs(y))) if y.size else 0.0
    if pk > ceil:
        y = y * (ceil / pk)
    return y.astype(np.float32)


def master_rms_sub(
    x: np.ndarray,
    target_rms_db: float,
    ceiling_db: float = -1.0,
) -> np.ndarray:
    """Unweighted RMS + ceiling mastering for ultra-deep sub-bass (<95 Hz) where K-weighting rolls off."""
    y = remove_dc(x)
    target_rms = 10.0 ** (target_rms_db / 20.0)
    ceil = 10.0 ** (ceiling_db / 20.0)
    for _ in range(3):
        rms = float(np.sqrt(np.mean(y.astype(np.float64) ** 2) + 1e-12))
        y = y * (target_rms / max(rms, 1e-8))
        if float(np.max(np.abs(y))) > ceil:
            y = soft_limit(y, ceiling_db=ceiling_db, knee_ratio=0.76)
        y = remove_dc(y)
    pk = float(np.max(np.abs(y))) if y.size else 0.0
    if pk > ceil:
        y = y * (ceil / pk)
    return y.astype(np.float32)


def write_wav_pcm16(path: Path, audio: np.ndarray, sr: int = SR) -> np.ndarray:
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.asarray(audio, dtype=np.float32)
    if x.ndim == 1:
        ch = 1
        flat = x
    elif x.ndim == 2 and x.shape[1] == 2:
        ch = 2
        flat = x.reshape(-1)
    else:
        raise ValueError(f"Unsupported shape {x.shape}")
    flat = np.nan_to_num(flat, nan=0.0, posinf=1.0, neginf=-1.0)
    flat = np.clip(flat, -1.0, 1.0)
    pcm = np.round(flat * 32767.0).astype(np.int16)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(ch)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())
    out_f32 = pcm.astype(np.float32) / 32767.0
    return out_f32.reshape(-1, 2) if ch == 2 else out_f32


# ---------------------------------------------------------------------------
# Bank 1: Massive & Layered Explosions (24 WAVs)
# ---------------------------------------------------------------------------
def synth_exp_massive_near(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7100 + var_idx * 37)
    dur = [2.85, 3.05, 3.20, 3.35, 3.48, 3.58][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Blinding initial pressure-crack transient (0-18 ms)
    nwave = friedlander_n_wave(t, t0=0.0008, pos_dur=float(rng.uniform(0.0045, 0.0075)), amp=1.65)
    nwave += friedlander_n_wave(t, t0=float(rng.uniform(0.006, 0.011)), pos_dur=0.0055, amp=0.75)
    crack_env = (t >= 0.0005).astype(np.float32) * np.exp(-np.maximum(0.0, t - 0.0005) * rng.uniform(85.0, 125.0))
    crack_hi = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 950.0, 11500.0, order=2) * crack_env * 1.95
    crack_punch = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 180.0, 950.0, order=2) * np.exp(-t * 42.0) * 1.55
    stage1_crack = asym_saturate(nwave + crack_hi + crack_punch, drive=1.45, asym=0.25)

    # 2. Heavy 32-65 Hz chest-thumping shockwave boom
    f_end = float(rng.uniform(31.0, 41.0))
    f_start = float(rng.uniform(68.0, 88.0))
    f_sub = f_end + (f_start - f_end) * np.exp(-t * rng.uniform(6.0, 8.5))
    ph_sub = np.cumsum(TWO_PI * f_sub.astype(np.float64) / SR)
    sub_env = np.minimum(1.0, t / 0.007) * np.exp(-t * rng.uniform(1.65, 2.25))
    sub_wave = (np.sin(ph_sub).astype(np.float32) + 0.35 * np.sin(2.0 * ph_sub).astype(np.float32)) * sub_env
    sub_noise = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 28.0, 86.0, order=3) * np.exp(-t * 1.35) * 1.45
    stage2_sub = asym_saturate(1.40 * sub_wave + sub_noise, drive=1.30, asym=0.18)

    # 3. Violent mid-low fireball roar (turbulent flame billowing)
    fire_env = np.minimum(1.0, t / 0.018) * np.exp(-t * rng.uniform(1.35, 1.75))
    billow = 0.65 + 0.35 * fft_bandpass(rng.standard_normal(n).astype(np.float32), 2.8, 16.0)
    roar_lo = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 85.0, 360.0, order=2) * fire_env * billow * 1.50
    roar_mid = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 340.0, 1550.0, order=2) * fire_env * billow * 1.15
    roar_hi = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 1400.0, 4800.0, order=2) * np.exp(-t * 2.6) * 0.72
    stage3_fire = asym_saturate(roar_lo + roar_mid + roar_hi, drive=1.35, asym=0.22)

    # 4. Outdoor canyon/urban early reflections + rolling thunder tail
    ir = make_outdoor_ir(rng, tail_sec=1.55, style="urban" if var_idx % 2 == 0 else "valley")
    dry_for_verb = 0.65 * stage1_crack + 0.80 * stage3_fire
    verb = fft_convolve(dry_for_verb, ir)[:n] * 0.52

    # 5. Crackling shrapnel whizzes & falling dirt/rubble cascade (0.28s -> end)
    shrapnel = np.zeros(n, dtype=np.float32)
    for _ in range(int(rng.integers(3, 6))):
        t0 = float(rng.uniform(0.18, 0.75))
        zdur = float(rng.uniform(0.12, 0.24))
        i0 = int(t0 * SR)
        zn = min(n - i0, int(zdur * SR))
        if zn > 128:
            tz = np.arange(zn, dtype=np.float32) / SR
            u = tz / zdur
            fz = rng.uniform(3400.0, 5600.0) * np.exp(-u * rng.uniform(1.5, 2.3))
            phz = np.cumsum(TWO_PI * fz.astype(np.float64) / SR)
            env_z = (np.maximum(0.0, np.sin(math.pi * u)) ** 0.7) * 0.36
            shrapnel[i0 : i0 + zn] += np.sin(phz).astype(np.float32) * env_z

    rubble_imp = np.zeros(n, dtype=np.float32)
    n_rubble = int(rng.integers(85, 130))
    r_idx = rng.integers(int(0.28 * SR), int((dur - 0.30) * SR), size=n_rubble)
    r_decay = np.exp(-((r_idx / SR) - 0.28) * 1.15).astype(np.float32)
    rubble_imp[r_idx] = rng.uniform(0.25, 1.0, size=n_rubble).astype(np.float32) * r_decay * rng.choice([-1.0, 1.0], size=n_rubble).astype(np.float32)
    rubble_hi = minphase_bandpass(rubble_imp, 1200.0, 6800.0, order=2) * 1.35
    dirt_thuds = minphase_bandpass(rubble_imp, 110.0, 420.0, order=2) * 0.85

    mix = 1.05 * stage1_crack + 1.10 * stage2_sub + 0.95 * stage3_fire + verb + shrapnel + rubble_hi + dirt_thuds
    mix = fade_edges(mix, fade_in_ms=0.5, fade_out_ms=260.0)
    return master_lufs(mix, target_lufs=-11.8, ceiling_db=-0.8)


def synth_exp_massive_sub(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7200 + var_idx * 41)
    dur = [2.55, 2.68, 2.80, 2.92, 3.05, 3.18][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Pure ultra-deep seismic shockwave (24-95 Hz)
    f_end = float(rng.uniform(25.0, 33.0))
    f_start = float(rng.uniform(64.0, 82.0))
    f_sub = f_end + (f_start - f_end) * np.exp(-t * rng.uniform(4.2, 6.2))
    ph1 = np.cumsum(TWO_PI * f_sub.astype(np.float64) / SR)
    ph2 = np.cumsum(TWO_PI * np.maximum(24.0, f_sub * 0.62).astype(np.float64) / SR)

    env1 = np.minimum(1.0, t / 0.012) * np.exp(-t * rng.uniform(1.35, 1.85))
    env2 = np.minimum(1.0, t / 0.025) * np.exp(-t * rng.uniform(0.95, 1.30))

    wave_body = np.sin(ph1).astype(np.float32) * env1 + 0.55 * np.sin(ph2).astype(np.float32) * env2
    # Add tectonic sub-noise rumble strictly band-limited to 24-92 Hz
    sub_rumble = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 24.0, 92.0, order=4) * env2 * 1.65
    # Gentle harmonic saturation BEFORE final 95 Hz brick-steep lowpass
    raw = asym_saturate(1.25 * wave_body + sub_rumble, drive=1.35, asym=0.15)
    pure_sub = minphase_bandpass(raw, 24.0, 95.0, order=6)
    pure_sub = fade_edges(pure_sub, fade_in_ms=4.0, fade_out_ms=280.0)
    return master_rms_sub(pure_sub, target_rms_db=-12.8, ceiling_db=-1.0)


def synth_exp_massive_far(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7300 + var_idx * 43)
    dur = [3.25, 3.48, 3.72, 3.95, 4.15, 4.35][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Rounded distant initial air-absorbed shock thump (no sharp close crack)
    f_thump = float(rng.uniform(28.0, 36.0)) + 34.0 * np.exp(-t * 3.8)
    ph = np.cumsum(TWO_PI * f_thump.astype(np.float64) / SR)
    init_env = np.minimum(1.0, t / rng.uniform(0.022, 0.042)) * np.exp(-t * 1.35)
    thump = (np.sin(ph).astype(np.float32) + 0.35 * np.sin(2.0 * ph).astype(np.float32)) * init_env

    # Distant low-mid blast body (<480 Hz)
    blast_noise = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 32.0, 460.0, order=3) * init_env * 1.55
    dry_distant = asym_saturate(0.85 * thump + blast_noise, drive=1.25, asym=0.12)

    # Multi-ridge valley echo cascade with progressive air absorption (<500 Hz -> <150 Hz)
    echoes = np.zeros(n, dtype=np.float32)
    ridge_taps = [
        (rng.uniform(0.24, 0.34), 0.56, 460.0),
        (rng.uniform(0.52, 0.68), 0.45, 360.0),
        (rng.uniform(0.88, 1.12), 0.35, 270.0),
        (rng.uniform(1.32, 1.62), 0.26, 200.0),
        (rng.uniform(1.82, 2.20), 0.17, 150.0),
        (rng.uniform(2.38, 2.75), 0.10, 115.0),
    ]
    for delay_s, gain, lpf_hz in ridge_taps:
        d = int(delay_s * SR)
        if d < n:
            echo = minphase_bandpass(dry_distant[: n - d], 28.0, lpf_hz, order=4)
            echoes[d:] += echo * gain

    # Continuous rolling atmospheric thunder floor
    thunder_roll = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 30.0, 320.0, order=3)
    mod = 0.62 + 0.38 * fft_bandpass(rng.standard_normal(n).astype(np.float32), 0.8, 4.5)
    roll_env = np.minimum(1.0, t / 0.18) * np.exp(-t * rng.uniform(0.58, 0.78))
    rolling = thunder_roll * mod * roll_env * 0.95

    mix = minphase_lowpass(dry_distant + echoes + rolling, 490.0, order=4)
    mix = fade_edges(mix, fade_in_ms=12.0, fade_out_ms=360.0)
    return master_lufs(mix, target_lufs=-15.5, ceiling_db=-1.2)


def synth_exp_debris_rain(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7400 + var_idx * 47)
    dur = [1.85, 2.00, 2.15, 2.30, 2.45, 2.58][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    out = np.zeros(n, dtype=np.float32)

    # 1. Brief initial dirt/dust upward spray whoosh
    spray_env = np.minimum(1.0, t / 0.020) * np.exp(-t * 5.2)
    out += minphase_bandpass(rng.standard_normal(n).astype(np.float32), 260.0, 2800.0, order=2) * spray_env * 0.35

    # 2. Heavy dirt clod thuds (falling in ballistic waves 0.15s - 2.1s)
    n_clods = int(rng.integers(24, 38))
    for _ in range(n_clods):
        t0 = float(rng.uniform(0.12, dur - 0.25))
        i0 = int(t0 * SR)
        cl = min(n - i0, int(0.08 * SR))
        if cl > 32:
            tc = np.arange(cl, dtype=np.float32) / SR
            f_clod = float(rng.uniform(95.0, 240.0))
            amp = float(rng.uniform(0.25, 0.85)) * math.exp(-t0 * 0.75)
            thud = np.sin(TWO_PI * f_clod * np.exp(-tc * 18.0) * tc) * np.exp(-tc * 45.0)
            dirt = minphase_bandpass(rng.standard_normal(cl).astype(np.float32), 180.0, 1400.0, order=2) * np.exp(-tc * 34.0)
            out[i0 : i0 + cl] += (0.65 * thud + 0.55 * dirt) * amp

    # 3. Dense cascading concrete gravel & pebble scatter
    n_gravel = int(rng.integers(140, 210))
    g_times = rng.beta(1.5, 2.4, size=n_gravel) * (dur - 0.18) + 0.06
    gravel_imp = np.zeros(n, dtype=np.float32)
    for gt in g_times:
        gi = int(gt * SR)
        if 0 <= gi < n - 8:
            gravel_imp[gi] += float(rng.uniform(0.25, 1.0)) * float(rng.choice([-1.0, 1.0])) * math.exp(-gt * 0.6)
    out += minphase_bandpass(gravel_imp, 1250.0, 7400.0, order=2) * 1.45

    # 4. Metallic shrapnel clanks & whiz streaks
    n_shrap = int(rng.integers(6, 12))
    for _ in range(n_shrap):
        t0 = float(rng.uniform(0.18, dur - 0.35))
        f1 = float(rng.uniform(950.0, 2400.0))
        f2 = f1 * float(rng.uniform(1.65, 2.35))
        f3 = f1 * float(rng.uniform(2.8, 3.9))
        amp = float(rng.uniform(0.18, 0.45)) * math.exp(-t0 * 0.7)
        out += damped_modes(t, t0, [(f1, amp, 32.0), (f2, amp * 0.7, 48.0), (f3, amp * 0.45, 70.0)], attack_s=0.0008)

    for _ in range(int(rng.integers(2, 5))):
        t0 = float(rng.uniform(0.05, 0.65))
        zdur = float(rng.uniform(0.10, 0.20))
        i0 = int(t0 * SR)
        zn = min(n - i0, int(zdur * SR))
        if zn > 64:
            u = np.linspace(0.0, 1.0, zn, dtype=np.float32)
            fz = rng.uniform(3200.0, 5200.0) * np.exp(-u * 1.9)
            phz = np.cumsum(TWO_PI * fz.astype(np.float64) / SR)
            out[i0 : i0 + zn] += np.sin(phz).astype(np.float32) * (np.maximum(0.0, np.sin(math.pi * u)) ** 0.8) * 0.22

    # Light outdoor scatter reflection
    ir = make_outdoor_ir(rng, tail_sec=0.85, style="valley")
    wet = fft_convolve(out, ir)[:n] * 0.28
    mix = fade_edges(out + wet, fade_in_ms=3.0, fade_out_ms=140.0)
    return master_lufs(mix, target_lufs=-16.0, ceiling_db=-1.2)


# ---------------------------------------------------------------------------
# Bank 2: Heavy .50-Cal / 12.7mm / DShK Machine Gun (18 WAVs)
# ---------------------------------------------------------------------------
def synth_hmg_body(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7500 + var_idx * 53)
    dur = float(rng.uniform(0.40, 0.48))
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Razor-sharp muzzle blast N-wave + high-pressure crack (0-8ms)
    nwave = friedlander_n_wave(t, t0=0.0005, pos_dur=float(rng.uniform(0.0022, 0.0032)), amp=1.65)
    blast_hi = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 1400.0, 9200.0, order=2) * np.exp(-t * 110.0) * 1.45

    # 2. Deep chesty .50-cal / 12.7mm thump-bark (distinctly heavier/lower than 5.56/7.62)
    f_punch = float(rng.uniform(52.0, 66.0)) + float(rng.uniform(115.0, 145.0)) * np.exp(-t * 38.0)
    ph_p = np.cumsum(TWO_PI * f_punch.astype(np.float64) / SR)
    punch_env = np.minimum(1.0, t / 0.0012) * np.exp(-t * rng.uniform(22.0, 28.0))
    chest_thump = (np.sin(ph_p).astype(np.float32) + 0.48 * np.sin(2.0 * ph_p).astype(np.float32)) * punch_env * 1.35

    bark_lo = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 78.0, 320.0, order=3) * np.exp(-t * 19.0) * 1.55
    bark_mid = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 320.0, 1450.0, order=2) * np.exp(-t * 28.0) * 1.15
    bark = asym_saturate(nwave + blast_hi + chest_thump + bark_lo + bark_mid, drive=1.55, asym=0.26)

    # 3. Heavy Browning M2 / DShK steel receiver & bolt clack (2-stage mechanical weight)
    t_bolt = float(rng.uniform(0.032, 0.048))
    mech_open = damped_modes(
        t,
        0.001,
        [(360.0, 0.35, 38.0), (820.0, 0.32, 55.0), (1950.0, 0.24, 85.0)],
        attack_s=0.0005,
    )
    mech_return = damped_modes(
        t,
        t_bolt,
        [(310.0, 0.22, 42.0), (740.0, 0.20, 65.0), (1680.0, 0.14, 95.0)],
        attack_s=0.0008,
    )

    # 4. Immediate ground/mount slap (12-24ms)
    slap_d = int(rng.uniform(0.014, 0.024) * SR)
    slap = np.zeros(n, dtype=np.float32)
    slap[slap_d:] = minphase_bandpass(bark[: n - slap_d], 110.0, 1800.0, order=2) * 0.28

    mix = fade_edges(bark + mech_open + mech_return + slap, fade_in_ms=0.4, fade_out_ms=32.0)
    return master_lufs(mix, target_lufs=-13.0, ceiling_db=-0.8)


def synth_hmg_crack(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7600 + var_idx * 59)
    dur = float(rng.uniform(0.19, 0.26))
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Heavy .50-cal supersonic ballistic whip-crack (heavier N-wave than 5.56/7.62)
    t_snap = float(rng.uniform(0.0015, 0.0035))
    nw1 = friedlander_n_wave(t, t0=t_snap, pos_dur=float(rng.uniform(0.0028, 0.0040)), amp=1.80)
    # Ground bounce secondary crack 9-15ms later
    t_bounce = t_snap + float(rng.uniform(0.009, 0.015))
    nw2 = friedlander_n_wave(t, t0=t_bounce, pos_dur=0.0035, amp=0.65)

    snap_noise = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 750.0, 9200.0, order=2)
    snap_env = (t >= t_snap).astype(np.float32) * np.exp(-np.maximum(0.0, t - t_snap) * 140.0)
    crack_impulse = asym_saturate(nw1 + nw2 + snap_noise * snap_env * 1.35, drive=1.45, asym=0.20)

    # Supersonic Doppler whip sweep (5.4-7.0 kHz -> 460-780 Hz)
    f0 = float(rng.uniform(5200.0, 6800.0))
    f1 = float(rng.uniform(460.0, 760.0))
    u = np.clip((t - t_snap) / max(dur - t_snap, 0.05), 0.0, 1.0)
    f_whip = f0 * ((f1 / f0) ** (u ** 0.72))
    ph_w = np.cumsum(TWO_PI * f_whip.astype(np.float64) / SR)
    whip_env = (t >= t_snap).astype(np.float32) * np.exp(-np.maximum(0.0, t - t_snap) * 18.5)
    air_mod = 0.55 + 0.45 * minphase_lowpass(rng.standard_normal(n).astype(np.float32), 1400.0, order=2)
    whip = np.sin(ph_w).astype(np.float32) * air_mod * whip_env * 0.78

    air_tear = tv_bandpass_noise(rng, n, (f_whip * 1.25).astype(np.float32), bandwidth_ratio=0.40) * whip_env * 1.15
    mix = fade_edges(crack_impulse + whip + air_tear, fade_in_ms=0.4, fade_out_ms=28.0)
    return master_lufs(mix, target_lufs=-13.5, ceiling_db=-0.9)


def synth_hmg_tail(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7700 + var_idx * 61)
    dur = float(rng.uniform(1.48, 1.85))
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Exciter: weightier .50-cal shot core (55-1800 Hz)
    exc_env = np.minimum(1.0, t / 0.008) * np.exp(-t * 16.0)
    exc = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 62.0, 1750.0, order=2) * exc_env
    exc += np.sin(TWO_PI * 78.0 * t) * np.exp(-t * 20.0) * 0.45

    style = "urban" if var_idx % 2 == 1 else "canyon"
    ir = make_outdoor_ir(rng, tail_sec=dur - 0.15, style=style)
    wet = fft_convolve(exc, ir)[:n]

    # Rolling valley reflection body
    amb_tail = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 68.0, 920.0, order=3)
    amb_env = np.minimum(1.0, t / 0.045) * np.exp(-t * rng.uniform(2.1, 2.7))
    mix = 0.88 * wet + 0.35 * amb_tail * amb_env
    mix = minphase_lowpass(mix, 2150.0, order=2)
    mix = fade_edges(mix, fade_in_ms=6.0, fade_out_ms=220.0)
    return master_lufs(mix, target_lufs=-18.5, ceiling_db=-2.0)


# ---------------------------------------------------------------------------
# Bank 3: Missile, MLRS, SAM, Cruise, Bomb & Torpedo SFX (32 WAVs)
# ---------------------------------------------------------------------------
def synth_mlrs_salvo_launch(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7800 + var_idx * 67)
    dur = [1.62, 1.75, 1.88, 1.98, 2.10, 2.20][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Tube igniter pop + steel launch rail ring
    pop = friedlander_n_wave(t, 0.002, 0.006, amp=1.15)
    pop_thump = np.sin(TWO_PI * (46.0 + 95.0 * np.exp(-t * 14.0)) * t) * np.exp(-t * 12.0) * 0.90
    rail_ring = damped_modes(t, 0.004, [(420.0, 0.25, 22.0), (1180.0, 0.18, 35.0)], attack_s=0.001)

    # 2. Fierce high-pressure whoosh-screech rocket ignition
    whoosh_env = np.minimum(1.0, t / 0.035) * np.exp(-t * rng.uniform(1.15, 1.45))
    f_screech = (620.0 + rng.uniform(1750.0, 2350.0) * np.exp(-t * 2.4) * (1.0 - np.exp(-t * 26.0))).astype(np.float32)
    screech = tv_bandpass_noise(rng, n, f_screech, bandwidth_ratio=0.32) * whoosh_env * 1.45
    nozzle_howl = np.sin(np.cumsum(TWO_PI * (f_screech * 0.52).astype(np.float64) / SR)).astype(np.float32) * whoosh_env * 0.22

    # 3. Heavy rocket thrust roar + crackling exhaust burst
    sub_roar = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 38.0, 220.0, order=3) * whoosh_env * 1.50
    tear_roar = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 240.0, 4600.0, order=2) * whoosh_env * 1.15

    imp = np.zeros(n, dtype=np.float32)
    n_pops = int(dur * rng.integers(240, 320))
    p_idx = rng.integers(int(0.03 * SR), n - 120, size=n_pops)
    imp[p_idx] = rng.uniform(0.3, 1.0, size=n_pops).astype(np.float32) * rng.choice([-1.0, 1.0], size=n_pops).astype(np.float32)
    crackle = asym_saturate(minphase_bandpass(imp, 1200.0, 6800.0, order=2) * whoosh_env * 2.1, drive=1.4, asym=0.2)

    ir = make_outdoor_ir(rng, tail_sec=1.1, style="valley")
    verb = fft_convolve(0.5 * screech + 0.5 * tear_roar, ir)[:n] * 0.30

    mix = asym_saturate(pop + pop_thump + rail_ring + screech + nozzle_howl + sub_roar + tear_roar + crackle, drive=1.25, asym=0.18) + verb
    mix = fade_edges(mix, fade_in_ms=1.5, fade_out_ms=160.0)
    return master_lufs(mix, target_lufs=-12.2, ceiling_db=-0.8)


def synth_sam_interceptor_launch(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(7900 + var_idx * 71)
    dur = [1.42, 1.52, 1.64, 1.76, 1.88, 2.00][var_idx - 1]
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Explosive booster pop (0-90ms)
    nw = friedlander_n_wave(t, 0.001, 0.0045, amp=1.70)
    booster_thump = np.sin(TWO_PI * (42.0 + 120.0 * np.exp(-t * 22.0)) * t) * np.exp(-t * 16.0) * 1.25
    canister_snap = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 450.0, 8200.0, order=2) * np.exp(-t * 48.0) * 1.45

    # 2. Blistering supersonic upward tear (sweeping rapidly upward then receding)
    t_ig = 0.035
    tr = np.maximum(0.0, t - t_ig)
    mask = (t >= t_ig).astype(np.float32)
    tear_env = mask * np.minimum(1.0, tr / 0.025) * np.exp(-tr * rng.uniform(1.35, 1.75))

    # Rapid upward pitch rip: 900 -> 3400 Hz in 0.25s, then Dopplers slightly down as it climbs high
    f_rip = (920.0 + 2500.0 * (1.0 - np.exp(-tr * 9.5)) * np.exp(-tr * 0.45)).astype(np.float32)
    rip_noise = tv_bandpass_noise(rng, n, f_rip, bandwidth_ratio=0.38) * tear_env * 1.55
    shock_roar = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 55.0, 380.0, order=3) * tear_env * 1.40
    supersonic_hiss = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 1800.0, 9500.0, order=2) * tear_env * 0.95

    imp = np.zeros(n, dtype=np.float32)
    n_pops = int(dur * rng.integers(260, 360))
    p_idx = rng.integers(int(0.04 * SR), n - 120, size=n_pops)
    imp[p_idx] = rng.uniform(0.3, 1.0, size=n_pops).astype(np.float32) * rng.choice([-1.0, 1.0], size=n_pops).astype(np.float32)
    crackle = asym_saturate(minphase_bandpass(imp, 1600.0, 8800.0, order=2) * tear_env * 2.2, drive=1.45, asym=0.22)

    ir = make_outdoor_ir(rng, tail_sec=1.0, style="valley")
    verb = fft_convolve(0.6 * (nw + canister_snap) + 0.4 * rip_noise, ir)[:n] * 0.28

    mix = asym_saturate(nw + booster_thump + canister_snap + rip_noise + shock_roar + supersonic_hiss + crackle, drive=1.30, asym=0.20) + verb
    mix = fade_edges(mix, fade_in_ms=0.8, fade_out_ms=140.0)
    return master_lufs(mix, target_lufs=-12.0, ceiling_db=-0.8)


def synth_cruise_turbojet_loop(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(8000 + var_idx * 73)
    dur = 4.00
    n = int(SR * dur)  # 192000 samples
    xfade = int(0.50 * SR)
    n_ext = n + xfade
    t = np.arange(n, dtype=np.float64) / SR

    # Unmistakable micro-turbojet compressor whine (strictly integer cycles over 4.0s)
    f_base = 1780.0 if var_idx == 1 else 1960.0  # 7120 or 7840 cycles in 4.0s
    drift = 1.0 + 0.004 * np.sin(TWO_PI * 0.25 * t) + 0.0025 * np.sin(TWO_PI * 0.75 * t + 0.8)
    ph = np.cumsum(TWO_PI * (f_base * drift) / SR)
    whine = (
        0.58 * np.sin(ph)
        + 0.34 * np.sin(1.48 * ph + 0.4)
        + 0.22 * np.sin(2.00 * ph + 1.1)
        + 0.14 * np.sin(0.50 * ph + 0.2)  # Sub-shaft tone ~890-980 Hz
    ).astype(np.float32)
    whine = fft_bandpass(whine, 750.0, 4400.0, periodic=True) * 0.28

    # Rushing low-altitude aerodynamic jet-wash & intake roar on extended buffer
    mod_ext = 0.82 + 0.18 * fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 2.0, 9.0)
    sub_duct = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 75.0, 290.0) * 1.15
    mid_roar = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 290.0, 1450.0) * mod_ext * 1.20
    air_rush = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 1450.0, 5400.0) * mod_ext * 0.72

    wash_loop = crossfade_loop(sub_duct + mid_roar + air_rush, n, xfade)
    mix = asym_saturate(wash_loop + whine, drive=1.18, asym=0.10)
    mix = master_lufs(mix, target_lufs=-14.0, ceiling_db=-1.2)
    return roll_to_min_seam(mix)


def synth_artillery_incoming_whistle(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(8100 + var_idx * 79)
    dur = [1.32, 1.44, 1.56, 1.68, 1.80, 1.90][var_idx - 1]
    n = int(SR * dur)
    u = np.linspace(0.0, 1.0, n, dtype=np.float64)

    f_start = float(rng.uniform(1850.0, 2550.0))
    f_end = float(rng.uniform(320.0, 460.0))
    # Accelerating high-to-low Doppler descent curve
    f_whistle = f_start * ((f_end / f_start) ** (u ** rng.uniform(1.15, 1.35)))
    ph1 = np.cumsum(TWO_PI * f_whistle / SR)
    ph2 = np.cumsum(TWO_PI * (f_whistle * rng.uniform(1.78, 1.94)) / SR)

    # Rifling/fin spin flutter modulation
    spin_hz = float(rng.uniform(32.0, 54.0))
    spin_mod = (0.78 + 0.22 * np.sin(TWO_PI * spin_hz * u * dur)).astype(np.float32)
    tone = (0.80 * np.sin(ph1) + 0.36 * np.sin(ph2)).astype(np.float32) * spin_mod

    # Sweeping aerodynamic boundary-layer scream
    air_scream = tv_bandpass_noise(rng, n, (f_whistle * 1.28).astype(np.float32), bandwidth_ratio=0.32)
    broad_air = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 450.0, 6200.0, order=2)

    # Proximity crescendo toward terminal impact
    env = (0.06 + 0.94 * (u.astype(np.float32) ** 2.45))
    mix = (0.48 * tone + 0.95 * air_scream + 0.32 * broad_air) * env
    mix = asym_saturate(mix, drive=1.22, asym=0.14)
    mix = fade_edges(mix, fade_in_ms=28.0, fade_out_ms=18.0)
    return master_lufs(mix, target_lufs=-13.2, ceiling_db=-1.0)


def synth_torpedo_launch(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(8200 + var_idx * 83)
    dur = 1.80
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # 1. Compressed-air underwater tube thump + hatch latch
    f_tube = float(rng.uniform(30.0, 38.0)) + float(rng.uniform(62.0, 82.0)) * np.exp(-t * 11.0)
    ph_t = np.cumsum(TWO_PI * f_tube.astype(np.float64) / SR)
    tube_env = np.minimum(1.0, t / 0.008) * np.exp(-t * 7.2)
    tube_thump = (np.sin(ph_t).astype(np.float32) + 0.42 * np.sin(2.0 * ph_t).astype(np.float32)) * tube_env * 1.35
    hatch = damped_modes(t, 0.012, [(195.0, 0.35, 18.0), (480.0, 0.20, 26.0)], attack_s=0.002)

    # 2. Compressed-air expulsion slug (0.04-0.55s)
    t_air = np.maximum(0.0, t - 0.03)
    air_env = (t >= 0.03).astype(np.float32) * np.minimum(1.0, t_air / 0.035) * np.exp(-t_air * 3.8)
    air_slug = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 75.0, 820.0, order=2) * air_env * 1.30

    # 3. Churning cavitation & rising bubble cloud rush (0.12-1.80s)
    t_cav = np.maximum(0.0, t - 0.12)
    cav_env = (t >= 0.12).astype(np.float32) * np.minimum(1.0, t_cav / 0.09) * np.exp(-t_cav * 1.25)
    cav_wash = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 140.0, 2400.0, order=2) * cav_env * 0.95

    # Individual Minnaert rising bubble chirps
    bubbles = np.zeros(n, dtype=np.float32)
    n_bub = int(rng.integers(140, 200))
    for _ in range(n_bub):
        tb = float(rng.uniform(0.08, 1.55))
        ib = int(tb * SR)
        bl = min(n - ib, int(0.035 * SR))
        if bl > 16:
            tt = np.arange(bl, dtype=np.float32) / SR
            fb = float(rng.uniform(380.0, 2100.0))
            # Bubble collapses slightly upward in pitch
            freq = fb * (1.0 + 0.35 * (tt / 0.035))
            amp = float(rng.uniform(0.15, 0.55)) * math.exp(-max(0.0, tb - 0.25) * 1.1)
            bubbles[ib : ib + bl] += np.sin(TWO_PI * freq * tt) * np.exp(-tt * 110.0) * amp

    # Underwater lowpass water absorption + subtle hull echo
    mix = tube_thump + hatch + air_slug + cav_wash + bubbles
    mix = minphase_lowpass(mix, 3600.0, order=2)
    mix = fade_edges(mix, fade_in_ms=2.0, fade_out_ms=180.0)
    return master_lufs(mix, target_lufs=-14.0, ceiling_db=-1.0)


def synth_sonar_ping(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(8300 + var_idx * 89)
    dur = 2.00
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    f_ping = 1318.0 if var_idx == 1 else 1661.0
    ping_len = 0.21 if var_idx == 1 else 0.16

    # Crisp active transducer ping (pure carrier + very subtle transducer 2nd harmonic)
    p_atk = np.minimum(1.0, t / 0.003)
    p_rel = np.where(t <= ping_len, 1.0, np.exp(-(t - ping_len) * 32.0))
    # Tiny micro-dispersion over underwater path
    ph = TWO_PI * f_ping * t + 0.08 * np.sin(TWO_PI * 4.5 * t)
    dry_ping = (np.sin(ph) + 0.08 * np.sin(2.0 * ph)) * p_atk * p_rel

    # Underwater multi-thermocline / seabed reverberant echoes
    wet = np.zeros(n, dtype=np.float32)
    echo_taps = [
        (0.28, 0.36, 2600.0, 0.998),
        (0.54, 0.24, 2100.0, 0.995),
        (0.86, 0.16, 1750.0, 0.992),
        (1.22, 0.10, 1450.0, 0.989),
        (1.58, 0.05, 1200.0, 0.985),
    ]
    for delay_s, gain, lpf_hz, pitch_drift in echo_taps:
        d = int(delay_s * SR)
        if d < n:
            dt = t[: n - d]
            e_atk = np.minimum(1.0, dt / 0.012)
            e_rel = np.where(dt <= ping_len * 1.15, 1.0, np.exp(-(dt - ping_len * 1.15) * 14.0))
            # Subtle underwater scattering shimmer on each echo
            shimmer = 0.85 + 0.15 * minphase_bandpass(rng.standard_normal(len(dt)).astype(np.float32), 2.0, 16.0)
            echo = np.sin(TWO_PI * (f_ping * pitch_drift) * dt) * e_atk * e_rel * shimmer
            wet[d:] += minphase_lowpass(echo.astype(np.float32), lpf_hz, order=2) * gain

    # Faint underwater ocean floor ambient wash around ping frequency
    ocean_tail = minphase_bandpass(rng.standard_normal(n).astype(np.float32), f_ping * 0.72, f_ping * 1.35, order=2)
    ocean_env = np.minimum(1.0, np.maximum(0.0, t - 0.12) / 0.12) * np.exp(-np.maximum(0.0, t - 0.12) * 1.65)
    mix = dry_ping * 0.95 + wet + ocean_tail * ocean_env * 0.06
    mix = fade_edges(mix, fade_in_ms=1.5, fade_out_ms=160.0)
    return master_lufs(mix, target_lufs=-14.5, ceiling_db=-1.2)


def synth_shell_casing_clink(var_idx: int) -> np.ndarray:
    rng = np.random.default_rng(8400 + var_idx * 97)
    dur = 0.45
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Thin-walled hollow brass/steel casing modal frequencies (varying caliber/surface)
    scale = float(rng.uniform(0.84, 1.18))
    base_modes = [
        (3150.0 * scale, 0.85, 38.0),
        (4820.0 * scale, 0.75, 48.0),
        (6740.0 * scale, 0.62, 62.0),
        (9120.0 * scale, 0.42, 82.0),
        (11450.0 * scale, 0.25, 110.0),
    ]

    # Kinematic bounce schedule: initial impact + decaying bounce intervals
    bounces: List[Tuple[float, float]] = []
    t_cur = float(rng.uniform(0.012, 0.025))
    dt_b = float(rng.uniform(0.095, 0.135))
    amp_b = 1.0
    restitution = float(rng.uniform(0.52, 0.64))
    for _ in range(5):
        if t_cur < dur - 0.04:
            bounces.append((t_cur, amp_b))
        t_cur += dt_b
        dt_b *= restitution
        amp_b *= float(rng.uniform(0.54, 0.68))

    out = np.zeros(n, dtype=np.float32)
    for tb, amp in bounces:
        # Micro-detune modes slightly per bounce angle
        detune = float(rng.uniform(0.985, 1.015))
        m_list = [(f * detune, a * amp, d) for f, a, d in base_modes]
        out += damped_modes(t, tb, m_list, attack_s=0.0004)
        # Sharp contact click transient on concrete/steel deck
        ib = int(tb * SR)
        cl = min(n - ib, int(0.008 * SR))
        if cl > 8:
            tc = np.arange(cl, dtype=np.float32) / SR
            click = minphase_bandpass(rng.standard_normal(cl).astype(np.float32), 2500.0, 12000.0, order=2) * np.exp(-tc * 450.0)
            out[ib : ib + cl] += click * amp * 0.65

    mix = fade_edges(out, fade_in_ms=0.5, fade_out_ms=35.0)
    return master_lufs(mix, target_lufs=-16.5, ceiling_db=-1.5)


# ---------------------------------------------------------------------------
# Bank 4: Modern Military Ambient/Calm Music Beds (4 seamless 45-60s stereo)
# ---------------------------------------------------------------------------
def _make_stereo_hall_ir(rng: np.random.Generator, tail_sec: float = 2.4) -> Tuple[np.ndarray, np.ndarray]:
    """Lush dark cinematic hall/landscape stereo IR for orchestral & synth cohesion."""
    n = int(tail_sec * SR)
    t = np.arange(n, dtype=np.float32) / SR
    irs = []
    for _ in range(2):
        early = np.zeros(n, dtype=np.float32)
        for ms, gain in [(19, 0.45), (37, 0.36), (61, 0.28), (94, 0.20), (138, 0.14)]:
            idx = int(ms * 0.001 * SR) + int(rng.integers(-40, 40))
            if 0 < idx < n:
                early[idx] += gain * float(rng.choice([-1.0, 1.0]))
        late = rng.standard_normal(n).astype(np.float32) * np.exp(-t / 0.72) * np.clip((t - 0.02) / 0.08, 0.0, 1.0) * 0.12
        ir = minphase_bandpass(early + late, 65.0, 3200.0, order=2)
        norm = float(np.sqrt(np.sum(ir * ir, dtype=np.float64) + 1e-9))
        irs.append((ir / norm).astype(np.float32))
    return irs[0], irs[1]


def _convolve_stereo_wrap(
    buf_l: np.ndarray,
    buf_r: np.ndarray,
    n_loop: int,
    ir_l: np.ndarray,
    ir_r: np.ndarray,
) -> Tuple[np.ndarray, np.ndarray]:
    """Convolve stereo music buffer and wrap overhang tail seamlessly into [0..overhang]."""
    wet_l = fft_convolve(buf_l, ir_l)
    wet_r = fft_convolve(buf_r, ir_r)
    out_l = wet_l[:n_loop].copy()
    out_r = wet_r[:n_loop].copy()
    over_l = wet_l[n_loop:]
    over_r = wet_r[n_loop:]
    m = min(n_loop, len(over_l))
    out_l[:m] += over_l[:m]
    out_r[:m] += over_r[:m]
    return out_l.astype(np.float32), out_r.astype(np.float32)


def _wrap_overhang_mono(buf: np.ndarray, n_loop: int) -> np.ndarray:
    """Wrap an extended buffer [n_loop : end] additively back onto [0 : overhang]."""
    out = buf[:n_loop].copy()
    over = buf[n_loop:]
    if len(over) > 0:
        m = min(n_loop, len(over))
        out[:m] += over[:m]
    return out.astype(np.float32)


def _synth_cello_ensemble_note(
    n: int,
    freq: float,
    rng: np.random.Generator,
    vibrato_hz: float = 4.6,
    brightness: float = 1650.0,
) -> Tuple[np.ndarray, np.ndarray]:
    """Rich multi-voice detuned dark cello/contrabass section with stereo spread."""
    t = np.arange(n, dtype=np.float64) / SR
    l_acc = np.zeros(n, dtype=np.float64)
    r_acc = np.zeros(n, dtype=np.float64)
    detunes = [-0.0085, -0.0042, -0.0016, 0.0018, 0.0045, 0.0088]
    pans = [0.22, 0.78, 0.35, 0.65, 0.18, 0.82]

    for det, pan in zip(detunes, pans):
        f_v = freq * (1.0 + det)
        vib = 1.0 + 0.0032 * np.sin(TWO_PI * vibrato_hz * t + rng.uniform(0, TWO_PI))
        ph = np.cumsum(TWO_PI * (f_v * vib) / SR) + rng.uniform(0, TWO_PI)
        # Bowed string harmonic spectrum (rich saw-like rolloff)
        v = (
            1.00 * np.sin(ph)
            + 0.56 * np.sin(2.0 * ph)
            + 0.34 * np.sin(3.0 * ph)
            + 0.22 * np.sin(4.0 * ph)
            + 0.14 * np.sin(5.0 * ph)
            + 0.08 * np.sin(6.0 * ph)
        )
        g_l = math.cos(pan * 0.5 * math.pi)
        g_r = math.sin(pan * 0.5 * math.pi)
        l_acc += v * g_l
        r_acc += v * g_r

    # Subtle bow rosin noise
    rosin = fft_bandpass(rng.standard_normal(n).astype(np.float32), freq * 1.8, brightness * 1.3) * 0.06
    sig_l = fft_bandpass((l_acc / len(detunes)).astype(np.float32) + rosin, 45.0, brightness, order=2)
    sig_r = fft_bandpass((r_acc / len(detunes)).astype(np.float32) - rosin * 0.7, 45.0, brightness, order=2)
    return sig_l, sig_r


def _synth_french_horn_swell(
    n: int,
    freq: float,
    rng: np.random.Generator,
) -> np.ndarray:
    """Warm, restrained distant military French horn swell."""
    t = np.arange(n, dtype=np.float64) / SR
    u = t / max(n / SR, 1e-3)
    # Slow expressive swell envelope
    swell = (np.maximum(0.0, np.sin(math.pi * np.clip(u, 0.0, 1.0))) ** 1.45).astype(np.float32)
    vib = 1.0 + 0.0028 * np.sin(TWO_PI * 4.4 * t + rng.uniform(0, TWO_PI))
    ph = np.cumsum(TWO_PI * (freq * vib) / SR)
    # Dynamic brassiness: harmonics bloom subtly at swell peak
    raw = (
        1.00 * np.sin(ph)
        + 0.68 * swell * np.sin(2.0 * ph + 0.2)
        + 0.42 * (swell ** 1.3) * np.sin(3.0 * ph + 0.5)
        + 0.24 * (swell ** 1.6) * np.sin(4.0 * ph + 0.9)
        + 0.12 * (swell ** 2.0) * np.sin(5.0 * ph + 1.2)
    ).astype(np.float32)
    horn = asym_saturate(raw * 0.75, drive=1.15, asym=0.12)
    horn = minphase_bandpass(horn, 95.0, 1450.0, order=2)
    return (horn * swell).astype(np.float32)


def _synth_taiko_hit(rng: np.random.Generator, dur_s: float = 1.6, f_root: float = 46.0, heavy: bool = True) -> np.ndarray:
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR
    f = f_root + (f_root * 1.45) * np.exp(-t * 24.0)
    ph = np.cumsum(TWO_PI * f.astype(np.float64) / SR)
    body = np.sin(ph).astype(np.float32) * np.minimum(1.0, t / 0.004) * np.exp(-t * (2.8 if heavy else 4.2))
    modes = (
        0.38 * np.sin(TWO_PI * (f_root * 1.59) * t) * np.exp(-t * 6.5)
        + 0.22 * np.sin(TWO_PI * (f_root * 2.14) * t) * np.exp(-t * 9.5)
    ).astype(np.float32)
    skin = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 90.0, 680.0, order=2) * np.exp(-t * 18.0) * 0.55
    hit = asym_saturate(body + modes + skin, drive=1.25, asym=0.15)
    return fade_edges(hit, fade_in_ms=1.0, fade_out_ms=120.0)


def _synth_felt_piano_note(rng: np.random.Generator, freq: float, dur_s: float = 3.2) -> np.ndarray:
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR
    # Warm felt hammer: soft attack, decaying harmonics with slight inharmonicity
    atk = np.minimum(1.0, t / 0.014)
    sig = (
        1.00 * np.sin(TWO_PI * freq * t) * np.exp(-t * 0.72)
        + 0.36 * np.sin(TWO_PI * (freq * 2.001) * t + 0.3) * np.exp(-t * 1.35)
        + 0.14 * np.sin(TWO_PI * (freq * 3.004) * t + 0.8) * np.exp(-t * 2.40)
        + 0.05 * np.sin(TWO_PI * (freq * 4.009) * t + 1.2) * np.exp(-t * 3.80)
    ).astype(np.float32) * atk
    # Soft felt hammer thud
    felt = minphase_bandpass(rng.standard_normal(n).astype(np.float32), 140.0, 720.0, order=2) * np.exp(-t * 55.0) * 0.12
    return fade_edges(minphase_lowpass(sig + felt, 2400.0, order=2), fade_in_ms=2.0, fade_out_ms=180.0)


def _synth_muted_pizz(rng: np.random.Generator, freq: float, dur_s: float = 0.75) -> np.ndarray:
    n = int(dur_s * SR)
    t = np.arange(n, dtype=np.float32) / SR
    atk = np.minimum(1.0, t / 0.003)
    body = (
        1.00 * np.sin(TWO_PI * freq * t) * np.exp(-t * 6.5)
        + 0.42 * np.sin(TWO_PI * (freq * 2.002) * t + 0.2) * np.exp(-t * 12.0)
        + 0.18 * np.sin(TWO_PI * (freq * 3.008) * t + 0.5) * np.exp(-t * 20.0)
    ).astype(np.float32) * atk
    pluck = minphase_bandpass(rng.standard_normal(n).astype(np.float32), freq * 1.2, freq * 4.2, order=2) * np.exp(-t * 48.0) * 0.28
    return fade_edges(minphase_lowpass(body + pluck, 1950.0, order=2), fade_in_ms=0.8, fade_out_ms=65.0)


def _place_stereo(
    buf_l: np.ndarray,
    buf_r: np.ndarray,
    sig: np.ndarray,
    start_s: float,
    gain_l: float,
    gain_r: float,
) -> None:
    i0 = int(round(start_s * SR))
    if i0 < 0 or i0 >= len(buf_l):
        return
    m = min(len(sig), len(buf_l) - i0)
    buf_l[i0 : i0 + m] += sig[:m] * gain_l
    buf_r[i0 : i0 + m] += sig[:m] * gain_r


def synth_mus_briefing_01() -> np.ndarray:
    """MUS_WW3_Calm_Briefing_01: 48.0s (12 bars @ 60 BPM, D minor) tactical tension bed."""
    rng = np.random.default_rng(9101)
    dur = 48.0
    n = int(SR * dur)
    over_s = 3.0
    n_buf = n + int(over_s * SR)

    dry_l = np.zeros(n_buf, dtype=np.float32)
    dry_r = np.zeros(n_buf, dtype=np.float32)

    # 1. Warm dark cello/contrabass D-minor drone bed (continuous n + xfade -> seamless loop)
    xfade = int(2.5 * SR)
    n_ext = n + xfade
    drone_freqs = [(36.71, 0.55), (73.42, 0.90), (110.00, 0.55), (146.83, 0.35)]
    dl_ext = np.zeros(n_ext, dtype=np.float32)
    dr_ext = np.zeros(n_ext, dtype=np.float32)
    for f, g in drone_freqs:
        sl, sr_c = _synth_cello_ensemble_note(n_ext, f, rng, vibrato_hz=4.0, brightness=950.0)
        dl_ext += sl * g * 0.25
        dr_ext += sr_c * g * 0.25
    t_ext = np.arange(n_ext, dtype=np.float32) / SR
    breath = (0.78 + 0.22 * np.sin(TWO_PI * (4.0 / dur) * t_ext)).astype(np.float32)
    drone_l = crossfade_loop(dl_ext * breath, n, xfade)
    drone_r = crossfade_loop(dr_ext * breath, n, xfade)

    # Chord progression cello swells every 4 bars (16s): Dm -> Bb/D -> Asus4
    chords = [
        (0.0, 16.0, [146.83, 174.61, 220.00]),
        (16.0, 16.0, [116.54, 174.61, 220.00]),
        (32.0, 16.0, [110.00, 164.81, 220.00]),
    ]
    for st, cdur, freqs in chords:
        cn = int(cdur * SR)
        u = np.linspace(0.0, 1.0, cn, dtype=np.float32)
        env = np.maximum(0.0, np.sin(math.pi * u)) ** 1.35
        for f in freqs:
            sl, sr_c = _synth_cello_ensemble_note(cn, f, rng, brightness=1350.0)
            _place_stereo(dry_l, dry_r, sl * env, st, 0.20, 0.08)
            _place_stereo(dry_l, dry_r, sr_c * env, st, 0.08, 0.20)

    # 2. Subtle rhythmic tactical sonar/radar pulse (every 0.5s, gentle D3/A3 muted analog ping)
    for step in range(96):
        ts = step * 0.5
        f_p = 293.66 if (step % 8 != 6) else 329.63
        p_len = int(0.32 * SR)
        tp = np.arange(p_len, dtype=np.float32) / SR
        ping = np.sin(TWO_PI * f_p * tp) * np.minimum(1.0, tp / 0.004) * np.exp(-tp * 14.0)
        amp = 0.14 if (step % 4 == 0) else 0.07
        pan = 0.35 if (step % 2 == 0) else 0.65
        _place_stereo(dry_l, dry_r, ping, ts, amp * (1.0 - pan), amp * pan)

    # 3. Restrained distant French horn swells (bars 3-5 and 9-11)
    for ts, f_h, hd in [(8.0, 174.61, 7.5), (15.5, 164.81, 7.5), (32.0, 146.83, 8.0), (40.0, 130.81, 7.0)]:
        horn = _synth_french_horn_swell(int(hd * SR), f_h, rng)
        _place_stereo(dry_l, dry_r, horn, ts, 0.28, 0.24)

    # 4. Deep sub-heartbeat every 4s
    hit = _synth_taiko_hit(rng, dur_s=1.8, f_root=38.0, heavy=True)
    for bar in range(12):
        _place_stereo(dry_l, dry_r, hit, bar * 4.0, 0.22, 0.22)

    ir_l, ir_r = _make_stereo_hall_ir(rng, tail_sec=2.6)
    wet_l, wet_r = _convolve_stereo_wrap(dry_l, dry_r, n, ir_l, ir_r)
    mix_l = drone_l + 0.52 * _wrap_overhang_mono(dry_l, n) + 0.62 * wet_l
    mix_r = drone_r + 0.52 * _wrap_overhang_mono(dry_r, n) + 0.62 * wet_r
    stereo = np.stack([mix_l, mix_r], axis=1).astype(np.float32)
    stereo = master_lufs(asym_saturate(stereo, drive=1.08, asym=0.04), target_lufs=-16.0, ceiling_db=-1.2)
    return roll_to_min_seam(stereo)


def synth_mus_recon_02() -> np.ndarray:
    """MUS_WW3_Calm_Recon_02: 51.2s (16 bars @ 75 BPM, C minor) taut nocturnal recon."""
    rng = np.random.default_rng(9202)
    beat = 0.8  # 75 BPM
    dur = 51.2  # 64 beats = 16 bars
    n = int(SR * dur)
    n_buf = n + int(3.0 * SR)

    dry_l = np.zeros(n_buf, dtype=np.float32)
    dry_r = np.zeros(n_buf, dtype=np.float32)

    # 1. Atmospheric desert/mountain night wind pad (continuous n + xfade -> seamless loop)
    xfade = int(2.5 * SR)
    n_ext = n + xfade
    gust = 0.65 + 0.35 * fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 0.12, 0.55)
    t_ext = np.arange(n_ext, dtype=np.float32) / SR
    pad_tone = (
        0.55 * np.sin(TWO_PI * 130.81 * t_ext)
        + 0.40 * np.sin(TWO_PI * 196.00 * t_ext)
        + 0.20 * np.sin(TWO_PI * 233.08 * t_ext)
    ).astype(np.float32) * (0.75 + 0.25 * np.sin(TWO_PI * (4.0 / dur) * t_ext)) * 0.09
    pad_l_raw = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 140.0, 720.0) * gust * 0.28 + pad_tone
    pad_r_raw = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 150.0, 750.0) * gust * 0.28 + pad_tone * 0.95
    wind_l = crossfade_loop(pad_l_raw, n, xfade)
    wind_r = crossfade_loop(pad_r_raw, n, xfade)

    # 2. Low analog sub-pulse (every eighth note = 0.4s, C2=65.41 Hz -> Ab1=51.91 -> G1=49.00)
    n_steps = 128  # 51.2 / 0.4
    p_len = int(0.34 * SR)
    tp = np.arange(p_len, dtype=np.float32) / SR
    for s in range(n_steps):
        ts = s * 0.4
        bar = s // 8
        f_sub = 65.41 if bar < 8 else (51.91 if bar < 12 else 49.00)
        pulse = (np.sin(TWO_PI * f_sub * tp) + 0.38 * np.sin(TWO_PI * 2.0 * f_sub * tp)) * np.minimum(1.0, tp / 0.008) * np.exp(-tp * 9.0)
        accent = 0.34 if (s % 4 == 0) else (0.18 if (s % 2 == 0) else 0.11)
        _place_stereo(dry_l, dry_r, pulse, ts, accent, accent)

    # 3. Muted pizzicato tension ostinato (C3, Eb3, G3, D3 motif)
    motif = [130.81, 155.56, 196.00, 146.83, 130.81, 155.56, 196.00, 207.65]
    for s in range(n_steps):
        if s % 2 == 0 or (s % 8 == 5):
            ts = s * 0.4
            f_m = motif[(s // 2) % len(motif)]
            if (s // 16) % 2 == 1 and (s % 8 == 6):
                f_m *= 0.94387  # semitone tension drop
            piz = _synth_muted_pizz(rng, f_m, dur_s=0.65)
            pan = 0.32 if (s % 4 == 0) else 0.68
            _place_stereo(dry_l, dry_r, piz, ts, 0.34 * (1.0 - pan), 0.34 * pan)
            # Subtle stereo delay echo at +0.6s
            _place_stereo(dry_l, dry_r, piz, ts + 0.6, 0.12 * pan, 0.12 * (1.0 - pan))

    # 4. Taut nocturnal tactical click / muffled rim percussion in bars 8-16
    for s in range(64, n_steps):
        if s % 4 == 2:
            ts = s * 0.4
            tk = damped_modes(np.arange(int(0.08 * SR), dtype=np.float32) / SR, 0.0, [(620.0, 0.35, 85.0), (1450.0, 0.25, 110.0)], attack_s=0.0005)
            _place_stereo(dry_l, dry_r, tk, ts, 0.24, 0.18)

    ir_l, ir_r = _make_stereo_hall_ir(rng, tail_sec=2.4)
    wet_l, wet_r = _convolve_stereo_wrap(dry_l, dry_r, n, ir_l, ir_r)
    mix_l = wind_l + 0.60 * _wrap_overhang_mono(dry_l, n) + 0.55 * wet_l
    mix_r = wind_r + 0.60 * _wrap_overhang_mono(dry_r, n) + 0.55 * wet_r
    stereo = np.stack([mix_l, mix_r], axis=1).astype(np.float32)
    stereo = master_lufs(asym_saturate(stereo, drive=1.10, asym=0.05), target_lufs=-16.0, ceiling_db=-1.2)
    return roll_to_min_seam(stereo)


def synth_mus_deployment_03() -> np.ndarray:
    """MUS_WW3_Calm_Deployment_03: 52.5s (14 bars @ 64 BPM, E minor) armored column buildup."""
    rng = np.random.default_rng(9303)
    beat = 0.9375  # 64 BPM -> 4 beats/bar = 3.75s/bar -> 14 bars = 52.5s
    dur = 52.5
    n = int(SR * dur)
    n_buf = n + int(3.0 * SR)

    dry_l = np.zeros(n_buf, dtype=np.float32)
    dry_r = np.zeros(n_buf, dtype=np.float32)

    # 1. Deep taiko / frame-drum slow heartbeat
    taiko_heavy = _synth_taiko_hit(rng, dur_s=1.6, f_root=44.0, heavy=True)
    taiko_soft = _synth_taiko_hit(rng, dur_s=1.0, f_root=54.0, heavy=False)
    for bar in range(14):
        tb = bar * 4.0 * beat
        _place_stereo(dry_l, dry_r, taiko_heavy, tb, 0.34, 0.34)
        _place_stereo(dry_l, dry_r, taiko_soft, tb + 1.5 * beat, 0.20, 0.16)
        _place_stereo(dry_l, dry_r, taiko_heavy, tb + 2.0 * beat, 0.26, 0.28)
        if bar % 2 == 1:
            _place_stereo(dry_l, dry_r, taiko_soft, tb + 3.5 * beat, 0.14, 0.18)

    # 2. Brooding low strings progression (Em -> C -> Am -> Bsus4 -> Em)
    prog = [
        (0.0, 4, [82.41, 123.47, 164.81]),
        (4, 3, [65.41, 98.00, 130.81]),
        (7, 3, [55.00, 110.00, 164.81]),
        (10, 4, [61.74, 123.47, 146.83]),
    ]
    for st_bar, n_bars, freqs in prog:
        st = st_bar * 4.0 * beat
        cdur = n_bars * 4.0 * beat
        cn = int(cdur * SR)
        u = np.linspace(0.0, 1.0, cn, dtype=np.float32)
        env = np.minimum(1.0, u / 0.12) * np.minimum(1.0, (1.0 - u) / 0.15)
        for f in freqs:
            sl, sr_c = _synth_cello_ensemble_note(cn, f, rng, brightness=1450.0)
            _place_stereo(dry_l, dry_r, sl * env, st, 0.24, 0.10)
            _place_stereo(dry_l, dry_r, sr_c * env, st, 0.10, 0.24)

    # 3. Noble restrained French horn motif (E3 -> G3 -> F#3 -> B2)
    horn_notes = [
        (1.0 * 4 * beat, 164.81, 6.5),
        (3.0 * 4 * beat, 196.00, 6.5),
        (6.0 * 4 * beat, 185.00, 6.5),
        (10.0 * 4 * beat, 123.47, 8.0),
    ]
    for ts, f_h, hd in horn_notes:
        horn = _synth_french_horn_swell(int(hd * SR), f_h, rng)
        _place_stereo(dry_l, dry_r, horn, ts, 0.30, 0.26)

    # Subtle continuous E1 sub anchor (crossfaded cleanly)
    xfade = int(2.0 * SR)
    t_ext = np.arange(n + xfade, dtype=np.float32) / SR
    sub_ext = (np.sin(TWO_PI * 41.20 * t_ext) * (0.72 + 0.28 * np.sin(TWO_PI * (7.0 / dur) * t_ext)) * 0.11).astype(np.float32)
    sub_anchor = crossfade_loop(sub_ext, n, xfade)

    ir_l, ir_r = _make_stereo_hall_ir(rng, tail_sec=2.5)
    wet_l, wet_r = _convolve_stereo_wrap(dry_l, dry_r, n, ir_l, ir_r)
    mix_l = sub_anchor + 0.56 * _wrap_overhang_mono(dry_l, n) + 0.62 * wet_l
    mix_r = sub_anchor + 0.56 * _wrap_overhang_mono(dry_r, n) + 0.62 * wet_r
    stereo = np.stack([mix_l, mix_r], axis=1).astype(np.float32)
    stereo = master_lufs(asym_saturate(stereo, drive=1.10, asym=0.05), target_lufs=-15.5, ceiling_db=-1.2)
    return roll_to_min_seam(stereo)


def synth_mus_standby_04() -> np.ndarray:
    """MUS_WW3_Calm_Standby_04: 48.0s (12 bars @ 60 BPM, A minor) tense ceasefire atmosphere."""
    rng = np.random.default_rng(9404)
    dur = 48.0
    n = int(SR * dur)
    n_buf = n + int(3.0 * SR)

    dry_l = np.zeros(n_buf, dtype=np.float32)
    dry_r = np.zeros(n_buf, dtype=np.float32)

    # 1. Dark harmonic ambient pad (continuous n + xfade -> seamless loop)
    xfade = int(2.5 * SR)
    n_ext = n + xfade
    pad_l_raw = np.zeros(n_ext, dtype=np.float32)
    pad_r_raw = np.zeros(n_ext, dtype=np.float32)
    for f, g in [(55.00, 0.70), (110.00, 0.85), (164.81, 0.55), (246.94, 0.30)]:
        sl, sr_c = _synth_cello_ensemble_note(n_ext, f, rng, vibrato_hz=3.6, brightness=1100.0)
        pad_l_raw += sl * g * 0.22
        pad_r_raw += sr_c * g * 0.22
    t_ext = np.arange(n_ext, dtype=np.float32) / SR
    lfo = (0.72 + 0.28 * np.sin(TWO_PI * (3.0 / dur) * t_ext)).astype(np.float32)
    pad_l = crossfade_loop(pad_l_raw * lfo, n, xfade)
    pad_r = crossfade_loop(pad_r_raw * lfo, n, xfade)

    # 2. Slow minor-key felt piano / synth arpeggio (1 note per 1.0s)
    arp_chords = [
        [220.00, 261.63, 329.63, 246.94],  # Am(add9)
        [174.61, 220.00, 261.63, 329.63],  # Fmaj7
        [146.83, 174.61, 220.00, 329.63],  # Dm9
        [164.81, 207.65, 246.94, 329.63],  # E
    ]
    for bar in range(12):
        ch = arp_chords[(bar // 1) % len(arp_chords)]
        for beat_i in range(4):
            ts = bar * 4.0 + beat_i * 1.0
            f_note = ch[beat_i]
            note = _synth_felt_piano_note(rng, f_note, dur_s=3.4)
            pan = 0.35 + 0.30 * (beat_i / 3.0)
            _place_stereo(dry_l, dry_r, note, ts, 0.32 * (1.0 - pan), 0.32 * pan)

    # 3. Subtle distant percussion swell every 8s
    for ts in [4.0, 12.0, 20.0, 28.0, 36.0, 44.0]:
        sw_len = int(3.2 * SR)
        u = np.linspace(0.0, 1.0, sw_len, dtype=np.float32)
        sw_env = (u ** 2.2) * np.exp(-np.maximum(0.0, u - 0.72) * 12.0)
        sw_noise = minphase_bandpass(rng.standard_normal(sw_len).astype(np.float32), 180.0, 2200.0, order=2) * sw_env * 0.22
        sw_sub = _synth_taiko_hit(rng, dur_s=1.8, f_root=42.0, heavy=True)
        _place_stereo(dry_l, dry_r, sw_noise, ts - 2.3, 0.26, 0.24)
        _place_stereo(dry_l, dry_r, sw_sub, ts, 0.24, 0.24)

    ir_l, ir_r = _make_stereo_hall_ir(rng, tail_sec=2.6)
    wet_l, wet_r = _convolve_stereo_wrap(dry_l, dry_r, n, ir_l, ir_r)
    mix_l = pad_l + 0.55 * _wrap_overhang_mono(dry_l, n) + 0.65 * wet_l
    mix_r = pad_r + 0.55 * _wrap_overhang_mono(dry_r, n) + 0.65 * wet_r
    stereo = np.stack([mix_l, mix_r], axis=1).astype(np.float32)
    stereo = master_lufs(asym_saturate(stereo, drive=1.08, asym=0.04), target_lufs=-16.0, ceiling_db=-1.2)
    return roll_to_min_seam(stereo)


# ---------------------------------------------------------------------------
# Disk-Readback Validation & Manifest Generation
# ---------------------------------------------------------------------------
def validate_wav_on_disk(path: Path, expected_channels: int, is_loop: bool) -> Dict[str, object]:
    with wave.open(str(path), "rb") as wf:
        ch = wf.getnchannels()
        sw = wf.getsampwidth()
        sr = wf.getframerate()
        nframes = wf.getnframes()
        raw = wf.readframes(nframes)

    if sr != SR:
        raise AssertionError(f"{path.name}: sample rate {sr} != {SR}")
    if sw != 2:
        raise AssertionError(f"{path.name}: sample width {sw} != 2 (16-bit)")
    if ch != expected_channels:
        raise AssertionError(f"{path.name}: channels {ch} != {expected_channels}")

    pcm = np.frombuffer(raw, dtype=np.int16)
    f32 = pcm.astype(np.float32) / 32767.0
    if ch == 2:
        f32 = f32.reshape(-1, 2)

    if not np.all(np.isfinite(f32)):
        raise AssertionError(f"{path.name}: NaN/Inf detected")

    st = measure_lufs_and_stats(f32, sr=SR)
    if st["peak_dbfs"] > -0.5:
        raise AssertionError(f"{path.name}: peak {st['peak_dbfs']} dBFS exceeds -0.5 dBFS ceiling")
    if st["rms_dbfs"] < -28.0:
        raise AssertionError(f"{path.name}: RMS {st['rms_dbfs']} dBFS too weak (<-28 dBFS)")

    seam_delta: Optional[float] = None
    if is_loop:
        if ch == 2:
            seam_delta = round(float(np.max(np.abs(f32[0] - f32[-1]))), 6)
        else:
            seam_delta = round(float(abs(f32[0] - f32[-1])), 6)
        if seam_delta >= 0.005:
            raise AssertionError(f"{path.name}: loop seam delta {seam_delta} >= 0.005")

    return {
        **st,
        "bit_depth": 16,
        "sample_rate": SR,
        "bytes": path.stat().st_size,
        "loop_seam_delta": seam_delta,
    }


def main() -> int:
    t0 = time.perf_counter()
    DEFAULT_OUT_DIR.mkdir(parents=True, exist_ok=True)

    # (filename, bank, layer, variation, channels, is_loop, ue_dest_dir, description, synth_fn)
    specs: List[Tuple[str, str, str, int, int, bool, str, str, Callable[[], np.ndarray]]] = []

    for i in range(1, 7):
        specs.append((f"SFX_ExpMassive_Near_{i:02d}.wav", "ExpMassive", "Near", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Layered close massive explosion (pressure crack + fireball + 32-65Hz shockwave + shrapnel/debris)",
                      lambda idx=i: synth_exp_massive_near(idx)))
        specs.append((f"SFX_ExpMassive_Sub_{i:02d}.wav", "ExpMassive", "Sub", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Ultra-deep low-passed seismic sub-bass pressure wave (24-95 Hz)",
                      lambda idx=i: synth_exp_massive_sub(idx)))
        specs.append((f"SFX_ExpMassive_Far_{i:02d}.wav", "ExpMassive", "Far", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Air-absorbed distant rolling valley thunder boom (<500 Hz + multi-ridge echoes)",
                      lambda idx=i: synth_exp_massive_far(idx)))
        specs.append((f"SFX_ExpDebris_Rain_{i:02d}.wav", "ExpDebris", "Rain", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Cascading dirt clods, concrete gravel, and metallic shrapnel whiz/clatter",
                      lambda idx=i: synth_exp_debris_rain(idx)))

    for i in range(1, 7):
        specs.append((f"SFX_HMG_Body_{i:02d}.wav", "HMG", "Body", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Heavy .50-cal / 12.7mm / DShK chesty thump-bark + heavy receiver clack",
                      lambda idx=i: synth_hmg_body(idx)))
        specs.append((f"SFX_HMG_Crack_{i:02d}.wav", "HMG", "Crack", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Heavy .50-cal supersonic ballistic whip-crack + ground bounce",
                      lambda idx=i: synth_hmg_crack(idx)))
        specs.append((f"SFX_HMG_Tail_{i:02d}.wav", "HMG", "Tail", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Wide open-battlefield urban/valley reflection tail for 12.7mm HMG",
                      lambda idx=i: synth_hmg_tail(idx)))

    for i in range(1, 7):
        specs.append((f"SFX_MLRS_Salvo_Launch_{i:02d}.wav", "MLRS", "Launch", i, 1, False, "/Game/Audio/Combat/Realism",
                      "High-pressure MLRS rocket ignition whoosh-screech + crackling exhaust burst",
                      lambda idx=i: synth_mlrs_salvo_launch(idx)))
        specs.append((f"SFX_SAM_Interceptor_Launch_{i:02d}.wav", "SAM", "Launch", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Explosive SAM booster pop + blistering supersonic upward tear",
                      lambda idx=i: synth_sam_interceptor_launch(idx)))

    for i in range(1, 3):
        specs.append((f"SFX_Cruise_Turbojet_Loop_{i:02d}.wav", "CruiseMissile", "Loop", i, 1, True, "/Game/Audio/Combat/Realism",
                      "4.0s seamless low-altitude cruise missile micro-turbojet whine + air roar",
                      lambda idx=i: synth_cruise_turbojet_loop(idx)))

    for i in range(1, 7):
        specs.append((f"SFX_Artillery_Incoming_Whistle_{i:02d}.wav", "Artillery", "Incoming", i, 1, False, "/Game/Audio/Combat/Realism",
                      "High-to-low Doppler descending artillery/bomb aerodynamic scream",
                      lambda idx=i: synth_artillery_incoming_whistle(idx)))

    for i in range(1, 5):
        specs.append((f"SFX_Torpedo_Launch_{i:02d}.wav", "Naval", "Torpedo", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Compressed-air underwater torpedo tube thump + churning cavitation bubble rush",
                      lambda idx=i: synth_torpedo_launch(idx)))

    for i in range(1, 3):
        specs.append((f"SFX_Sonar_Ping_{i:02d}.wav", "Naval", "Sonar", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Authentic active submarine sonar ping + underwater reverberant echo",
                      lambda idx=i: synth_sonar_ping(idx)))

    for i in range(1, 7):
        specs.append((f"SFX_Shell_Casing_Clink_{i:02d}.wav", "Casing", "Clink", i, 1, False, "/Game/Audio/Combat/Realism",
                      "Bright metallic brass/steel shell casing modal bounce clinks",
                      lambda idx=i: synth_shell_casing_clink(idx)))

    music_defs = [
        ("MUS_WW3_Calm_Briefing_01.wav", 1, "Modern tactical tension bed (D minor cello/bass drone, radar pulse, distant brass)", synth_mus_briefing_01),
        ("MUS_WW3_Calm_Recon_02.wav", 2, "Taut nocturnal recon underscore (C minor sub-pulse, muted pizzicato, desert wind pad)", synth_mus_recon_02),
        ("MUS_WW3_Calm_Deployment_03.wav", 3, "Steady armored column buildup (E minor taiko heartbeat, low strings, French horn motif)", synth_mus_deployment_03),
        ("MUS_WW3_Calm_Standby_04.wav", 4, "Tense ceasefire atmosphere (A minor dark pad, slow felt piano arpeggio, distant swells)", synth_mus_standby_04),
    ]
    for fname, idx, desc, fn in music_defs:
        specs.append((fname, "Music", "Calm", idx, 2, True, "/Game/Audio/Music", desc, fn))

    print(f"[Wave7Audio] Synthesizing {len(specs)} 48kHz 16-bit PCM WAVs -> {DEFAULT_OUT_DIR}")
    manifest_assets: List[Dict[str, object]] = []
    bank_counts: Dict[str, int] = {}

    for fname, bank, layer, var_idx, ch, is_loop, ue_dir, desc, synth_fn in specs:
        audio = synth_fn()
        if not np.all(np.isfinite(audio)):
            raise RuntimeError(f"Non-finite samples in {fname}")
        out_path = DEFAULT_OUT_DIR / fname
        write_wav_pcm16(out_path, audio, SR)
        val = validate_wav_on_disk(out_path, expected_channels=ch, is_loop=is_loop)

        stem = out_path.stem
        ue_path = f"{ue_dir}/{stem}"
        entry: Dict[str, object] = {
            "file": fname,
            "path": str(out_path),
            "asset_name": stem,
            "ue_dest_dir": ue_dir,
            "ue_asset_path": ue_path,
            "bank": bank,
            "layer": layer,
            "variation": var_idx,
            "is_loop": is_loop,
            "description": desc,
            **val,
        }
        manifest_assets.append(entry)
        bank_counts[bank] = bank_counts.get(bank, 0) + 1

        seam_str = f" | seam={val['loop_seam_delta']:.6f}" if is_loop else ""
        print(
            f"  [OK] {fname:38s} | {ch}ch | {val['duration_sec']:5.2f}s | "
            f"peak={val['peak_dbfs']:6.2f} | rms={val['rms_dbfs']:6.2f} | lufs={val['lufs']:6.2f}{seam_str}"
        )

    elapsed = round(time.perf_counter() - t0, 2)
    manifest = {
        "schema_version": 1,
        "wave": 7,
        "status": "PASS",
        "sample_rate": SR,
        "bit_depth": 16,
        "total_files": len(manifest_assets),
        "elapsed_sec": elapsed,
        "out_dir": str(DEFAULT_OUT_DIR),
        "bank_counts": bank_counts,
        "assets": manifest_assets,
    }
    DEFAULT_MANIFEST.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"\n[Wave7Audio] PASS: {len(manifest_assets)} WAVs + manifest written in {elapsed}s -> {DEFAULT_MANIFEST}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
