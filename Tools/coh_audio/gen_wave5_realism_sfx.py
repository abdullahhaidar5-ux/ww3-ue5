#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 5 Hyper-Realistic Combat & Ambience SFX Synthesizer (48 kHz 16-bit Mono PCM WAV)
===================================================================================================
Generates 11 studio-quality combat & ambience audio assets into:
  C:\\WW3_Build\\_Staging\\Wave5Assets\\wav\\

  1.  SFX_Silo_Klaxon_Warning.wav    (2.60s one-shot — subterranean klaxon + blast-door rumble)
  2.  SFX_Silo_Ignition_Roar.wav     (3.40s one-shot — cold-launch thump -> steam -> rocket roar)
  3.  SFX_Jet_Afterburner_Loop.wav   (3.50s seamless loop — turbofan whine + afterburner wash)
  4.  SFX_Jet_Flyby_Sonic.wav        (2.20s one-shot — Doppler approach -> N-wave crack -> wash)
  5.  SFX_Turret_Traverse_Loop.wav   (2.00s seamless loop — geared turret servo + steel mesh)
  6.  SFX_Infantry_Footstep_01.wav   (0.28s one-shot — gravel/dirt boot crunch + webbing var 1)
  7.  SFX_Infantry_Footstep_02.wav   (0.28s one-shot — gravel/dirt boot crunch + webbing var 2)
  8.  SFX_Infantry_Reload_01.wav     (0.95s one-shot — mag release -> insert -> bolt rack)
  9.  SFX_Gun_Suppressed_01.wav      (0.38s one-shot — suppressed bolt snap + thwip/whip var 1)
  10. SFX_Gun_Suppressed_02.wav      (0.38s one-shot — suppressed bolt snap + thwip/whip var 2)
  11. SFX_Warzone_Distant_Bed_Loop.wav (8.00s seamless loop — distant artillery + wind @ -14 dB RMS)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      C:\\WW3_Build\\Tools\\coh_audio\\gen_wave5_realism_sfx.py
"""

from __future__ import annotations

import math
import time
import wave
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np


SR = 48000
TWO_PI = 2.0 * math.pi
DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\Wave5Assets\wav")


# ---------------------------------------------------------------------------
# DSP & I/O Primitives
# ---------------------------------------------------------------------------
def write_wav_pcm16_mono(path: Path, audio: np.ndarray, sr: int = SR) -> np.ndarray:
    """Write 16-bit mono PCM WAV and return the quantized float32 waveform."""
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.nan_to_num(np.asarray(audio, dtype=np.float32), nan=0.0, posinf=1.0, neginf=-1.0)
    x = np.clip(x, -1.0, 1.0)
    pcm = np.round(x * 32767.0).astype(np.int16)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())
    return (pcm.astype(np.float32) / 32767.0)


def remove_dc(x: np.ndarray) -> np.ndarray:
    """Remove DC offset in float64 precision."""
    if x.size == 0:
        return x.astype(np.float32)
    return (x.astype(np.float64) - float(np.mean(x, dtype=np.float64))).astype(np.float32)


def fft_bandpass(
    x: np.ndarray,
    f_low: float,
    f_high: float,
    sr: int = SR,
    periodic: bool = False,
) -> np.ndarray:
    """Zero-phase smooth FFT bandpass filter."""
    n = len(x)
    nfft = n if periodic else 1 << (n - 1).bit_length()
    spec = np.fft.rfft(x, n=nfft)
    freqs = np.fft.rfftfreq(nfft, d=1.0 / sr)
    mag = np.ones_like(freqs, dtype=np.float32)
    if f_low > 0.5:
        r_lo = freqs / f_low
        mag *= (r_lo ** 4) / (1.0 + r_lo ** 4)
    if f_high < 0.49 * sr:
        r_hi = freqs / f_high
        mag *= 1.0 / np.sqrt(1.0 + r_hi ** 6)
    out = np.fft.irfft(spec * mag, n=nfft)[:n]
    return out.astype(np.float32)


def time_varying_bandpass_noise(
    rng: np.random.Generator,
    n: int,
    f_center: np.ndarray,
    bandwidth_ratio: float = 0.35,
    sr: int = SR,
) -> np.ndarray:
    """Overlap-add STFT bandpass noise with smooth time-varying center frequency."""
    noise = rng.standard_normal(n).astype(np.float32)
    win_len = 1024
    hop = 256
    win = np.hanning(win_len).astype(np.float32)
    out = np.zeros(n + win_len, dtype=np.float32)
    norm = np.zeros(n + win_len, dtype=np.float32)
    freqs = np.fft.rfftfreq(win_len, d=1.0 / sr)

    padded = np.pad(noise, (0, win_len))
    for start in range(0, n, hop):
        mid = min(n - 1, start + win_len // 2)
        fc = float(max(35.0, f_center[mid]))
        bw = max(30.0, fc * bandwidth_ratio)
        seg = padded[start : start + win_len] * win
        spec = np.fft.rfft(seg)
        resp = np.exp(-0.5 * ((freqs - fc) / bw) ** 2).astype(np.float32)
        filtered = np.fft.irfft(spec * resp, n=win_len).astype(np.float32) * win
        out[start : start + win_len] += filtered
        norm[start : start + win_len] += win * win

    norm = np.maximum(norm, 1e-6)
    return (out[:n] / norm[:n]).astype(np.float32)


def fade_edges(
    x: np.ndarray,
    fade_in_ms: float = 3.0,
    fade_out_ms: float = 25.0,
    sr: int = SR,
) -> np.ndarray:
    """Smooth attack/release edge fades for one-shot assets."""
    y = x.copy()
    n_in = min(len(y) // 4, int(sr * fade_in_ms * 0.001))
    n_out = min(len(y) // 2, int(sr * fade_out_ms * 0.001))
    if n_in > 0:
        y[:n_in] *= np.linspace(0.0, 1.0, n_in, dtype=np.float32)
    if n_out > 0:
        y[-n_out:] *= np.linspace(1.0, 0.0, n_out, dtype=np.float32) ** 1.4
    return y


def crossfade_loop(x_ext: np.ndarray, target_len: int, xfade_len: int) -> np.ndarray:
    """Equal-power overlap-add loop crossfade from an extended continuous buffer."""
    out = x_ext[:target_len].copy()
    alpha = np.linspace(0.0, 1.0, xfade_len, endpoint=False, dtype=np.float32)
    w_tail = np.cos(0.5 * np.pi * alpha).astype(np.float32)
    w_head = np.sin(0.5 * np.pi * alpha).astype(np.float32)
    out[:xfade_len] = x_ext[target_len : target_len + xfade_len] * w_tail + out[:xfade_len] * w_head
    return out


def roll_to_min_seam(x: np.ndarray) -> np.ndarray:
    """Circularly shift a continuous loop to its smallest adjacent-sample seam near zero."""
    diffs = np.abs(x - np.roll(x, 1)) + 0.10 * np.abs(x)
    idx = int(np.argmin(diffs))
    return np.roll(x, -idx).astype(np.float32)


def soft_compress(x: np.ndarray, drive: float = 1.15) -> np.ndarray:
    """Gentle analog-style tanh saturation."""
    return (np.tanh(x * drive) / math.tanh(drive)).astype(np.float32)


def normalize_peak_zero_dc(x: np.ndarray, peak_db: float = -1.5) -> np.ndarray:
    """Zero DC offset and peak-normalize cleanly to peak_db dBFS."""
    ceiling = 10.0 ** (peak_db / 20.0)
    y = remove_dc(x)
    peak = float(np.max(np.abs(y))) if y.size else 1.0
    if peak > 1e-8:
        y = y * (ceiling / peak)
    # Second pass guarantees near-zero DC without exceeding ceiling
    y = remove_dc(y)
    peak2 = float(np.max(np.abs(y))) if y.size else 1.0
    if peak2 > ceiling:
        y = y * (ceiling / peak2)
    return y.astype(np.float32)


def normalize_rms_ceiling_zero_dc(
    x: np.ndarray,
    target_rms_db: float,
    ceiling_db: float = -1.5,
) -> np.ndarray:
    """Zero DC offset, scale to target RMS, and softly tame any peaks above ceiling_db."""
    ceiling = 10.0 ** (ceiling_db / 20.0)
    target_rms = 10.0 ** (target_rms_db / 20.0)
    y = remove_dc(x)
    for _ in range(3):
        rms = float(np.sqrt(np.mean(y * y, dtype=np.float64) + 1e-12))
        y = y * (target_rms / max(rms, 1e-8))
        peak = float(np.max(np.abs(y)))
        if peak > ceiling:
            # Soft knee above 0.72 * ceiling preserves quiet dynamics
            knee = 0.72 * ceiling
            mag = np.abs(y)
            over = np.maximum(0.0, mag - knee)
            compressed = knee + (ceiling - knee) * np.tanh(over / max(ceiling - knee, 1e-6))
            y = np.where(mag > knee, np.sign(y) * compressed, y).astype(np.float32)
        y = remove_dc(y)
    peak_final = float(np.max(np.abs(y)))
    if peak_final > ceiling:
        y = y * (ceiling / peak_final)
    return y.astype(np.float32)


def damped_modes(
    t: np.ndarray,
    t0: float,
    modes: List[Tuple[float, float, float]],
    attack_s: float = 0.0015,
) -> np.ndarray:
    """Sum of exponentially decaying metallic/mechanical modal resonances starting at t0."""
    dt = np.maximum(0.0, t - t0)
    mask = (t >= t0).astype(np.float32)
    atk = np.minimum(1.0, dt / max(attack_s, 1e-5)) * mask
    out = np.zeros_like(t, dtype=np.float32)
    for freq, amp, decay_rate in modes:
        out += amp * np.sin(TWO_PI * freq * dt) * np.exp(-dt * decay_rate)
    return (out * atk).astype(np.float32)


def stats_of(x: np.ndarray, sr: int = SR) -> Dict[str, float]:
    rms = float(np.sqrt(np.mean(x * x, dtype=np.float64) + 1e-12))
    peak = float(np.max(np.abs(x)) + 1e-12)
    dc = float(abs(np.mean(x, dtype=np.float64)))
    return {
        "duration_sec": round(len(x) / sr, 3),
        "samples": int(len(x)),
        "rms_dbfs": round(20.0 * math.log10(rms), 2),
        "peak_dbfs": round(20.0 * math.log10(peak), 2),
        "dc_offset": dc,
    }


# ---------------------------------------------------------------------------
# 1. SFX_Silo_Klaxon_Warning (2.60s one-shot)
# ---------------------------------------------------------------------------
def synth_silo_klaxon_warning(seed: int = 501) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 2.60
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Heavy hydraulic concrete blast-door grinding rumble (35-110 Hz + subtle mechanical drag)
    rumble_low = fft_bandpass(rng.standard_normal(n).astype(np.float32), 35.0, 110.0)
    shudder = 0.68 + 0.32 * fft_bandpass(rng.standard_normal(n).astype(np.float32), 4.0, 15.0)
    hyd_groan = (
        0.55 * np.sin(TWO_PI * 52.0 * t + 0.4 * np.sin(TWO_PI * 3.2 * t))
        + 0.35 * np.sin(TWO_PI * 84.0 * t + 0.2 * np.sin(TWO_PI * 5.0 * t))
    ).astype(np.float32)
    concrete_grit = fft_bandpass(rng.standard_normal(n).astype(np.float32), 115.0, 290.0) * 0.28
    door_env = np.minimum(1.0, t / 0.14) * np.minimum(1.0, np.maximum(0.0, dur - t) / 0.22)
    blast_door = (1.15 * rumble_low * shudder + 0.32 * hyd_groan * shudder + concrete_grit) * door_env

    # Three urgent brassy dual-tone industrial klaxon pulses (440 Hz / 554 Hz)
    pulses = [(0.06, 0.50), (0.70, 1.14), (1.34, 1.78)]
    horn_env = np.zeros(n, dtype=np.float32)
    pitch_sag = np.ones(n, dtype=np.float32)
    for t_on, t_off in pulses:
        on_mask = (t >= t_on) & (t <= t_off + 0.04)
        dt_on = np.maximum(0.0, t - t_on)
        dt_off = np.maximum(0.0, t - t_off)
        atk = np.minimum(1.0, dt_on / 0.012)
        rel = np.where(t > t_off, np.exp(-dt_off * 42.0), 1.0)
        p_env = np.where(on_mask, atk * rel, 0.0).astype(np.float32)
        horn_env = np.maximum(horn_env, p_env)
        # Tiny initial horn diaphragm chirp + slight pressure droop
        sag = 1.0 + 0.018 * np.exp(-dt_on * 45.0) - 0.008 * np.minimum(1.0, dt_on / 0.35)
        pitch_sag = np.where(on_mask, sag, pitch_sag).astype(np.float32)

    ph1 = np.cumsum(TWO_PI * (440.0 * pitch_sag.astype(np.float64)) / SR)
    ph2 = np.cumsum(TWO_PI * (554.0 * pitch_sag.astype(np.float64)) / SR)
    raw_horn = (
        0.58 * np.sin(ph1)
        + 0.54 * np.sin(ph2)
        + 0.22 * np.sin(2.0 * ph1 + 0.3)
        + 0.18 * np.sin(2.0 * ph2 + 0.5)
    ).astype(np.float32)
    # Brassy asymmetric horn saturation + resonant horn-bell bandpass
    brassy_horn = np.tanh(raw_horn * 1.85 + 0.32 * raw_horn * raw_horn).astype(np.float32)
    brassy_horn = fft_bandpass(brassy_horn, 340.0, 3400.0) * horn_env

    # Subterranean steel & concrete silo reverberation tail
    reverb = np.zeros(n, dtype=np.float32)
    taps = [
        (0.043, 0.42, 2800.0),
        (0.089, 0.34, 2200.0),
        (0.147, 0.28, 1750.0),
        (0.225, 0.22, 1350.0),
        (0.330, 0.17, 1050.0),
        (0.470, 0.12, 820.0),
        (0.640, 0.08, 620.0),
    ]
    for delay_s, gain, hi_cut in taps:
        d = int(delay_s * SR)
        if d < n:
            reverb[d:] += fft_bandpass(brassy_horn[: n - d], 260.0, hi_cut) * gain
    # Diffused metallic shaft decay smear
    diff_noise = fft_bandpass(rng.standard_normal(n).astype(np.float32), 410.0, 1450.0)
    tail_env = np.zeros(n, dtype=np.float32)
    for _, t_off in pulses:
        dt = np.maximum(0.0, t - t_off)
        tail_env += np.where(t >= t_off - 0.02, np.exp(-dt * 4.2), 0.0).astype(np.float32)
    reverb += diff_noise * np.minimum(1.2, tail_env) * 0.16

    mix = 0.72 * blast_door + 0.95 * brassy_horn + 0.85 * reverb
    mix = fade_edges(mix, fade_in_ms=3.0, fade_out_ms=65.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.15), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 2. SFX_Silo_Ignition_Roar (3.40s one-shot)
# ---------------------------------------------------------------------------
def synth_silo_ignition_roar(seed: int = 502) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 3.40
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Stage 1 (0.00-0.35s): Pneumatic cold-launch gas-generator THUMP
    f_thump = 30.0 + 68.0 * np.exp(-t * 9.0)
    ph_thump = np.cumsum(TWO_PI * f_thump.astype(np.float64) / SR)
    thump_env = np.exp(-t * 8.2) * np.minimum(1.0, t / 0.004)
    pneumatic_thump = (
        np.sin(ph_thump).astype(np.float32)
        + 0.42 * np.sin(2.0 * ph_thump).astype(np.float32)
    ) * thump_env
    shaft_thud = fft_bandpass(rng.standard_normal(n).astype(np.float32), 28.0, 125.0) * thump_env * 1.15
    hatch_clank = damped_modes(t, 0.015, [(185.0, 0.35, 18.0), (410.0, 0.22, 26.0)], attack_s=0.002)

    # Stage 2 (0.14-0.78s): Pressurized steam / gas-generator hiss
    t_steam = np.maximum(0.0, t - 0.14)
    steam_env = (t >= 0.14).astype(np.float32) * np.minimum(1.0, t_steam / 0.03) * np.exp(-t_steam * 4.5)
    f_steam = (2400.0 + 1800.0 * np.exp(-t_steam * 3.0)).astype(np.float32)
    steam_hiss = time_varying_bandpass_noise(rng, n, f_steam, bandwidth_ratio=0.55) * steam_env * 0.85

    # Stage 3 (0.36-3.40s): Rocket motor ignition crackle & tearing roar (25-4200 Hz)
    t_ign = 0.36
    t_rel = np.maximum(0.0, t - t_ign)
    ign_mask = (t >= t_ign).astype(np.float32)

    # Ignition shockwave burst
    ign_blast_env = ign_mask * np.minimum(1.0, t_rel / 0.002) * np.exp(-t_rel * 19.0)
    ign_blast = fft_bandpass(rng.standard_normal(n).astype(np.float32), 180.0, 4200.0) * ign_blast_env * 1.25

    # Sustained rocket roar body (rises fast at 0.36s, sustains through 1.8s, decays across battlefield)
    roar_env = ign_mask * np.minimum(1.0, t_rel / 0.07) * np.exp(-t_rel * 0.62)
    billow = 0.78 + 0.22 * fft_bandpass(rng.standard_normal(n).astype(np.float32), 2.5, 11.0)
    sub_roar = fft_bandpass(rng.standard_normal(n).astype(np.float32), 25.0, 130.0) * roar_env * 1.55
    mid_roar = fft_bandpass(rng.standard_normal(n).astype(np.float32), 130.0, 950.0) * roar_env * billow * 1.25
    tear_roar = fft_bandpass(rng.standard_normal(n).astype(np.float32), 950.0, 4200.0) * roar_env * billow * 0.85

    # Harmonic flame crackle (Mach shock-cell asymmetric bursts + warm saturation)
    impulses = np.zeros(n, dtype=np.float32)
    n_pops = 780
    pop_idx = rng.integers(int((t_ign + 0.02) * SR), n - 150, size=n_pops)
    pop_amp = rng.uniform(0.30, 1.0, size=n_pops).astype(np.float32) * rng.choice([-1.0, 1.0], size=n_pops).astype(np.float32)
    impulses[pop_idx] = pop_amp
    flame_crackle = fft_bandpass(impulses, 1200.0, 4200.0) * roar_env * 2.15
    flame_crackle = np.tanh(flame_crackle * 1.4).astype(np.float32)

    dry_roar = ign_blast + sub_roar + mid_roar + tear_roar + flame_crackle

    # Battlefield echoes (lowpassed terrain reflections)
    echoes = np.zeros(n, dtype=np.float32)
    for delay_s, gain, hi_cut in [(0.38, 0.34, 1500.0), (0.76, 0.25, 880.0), (1.28, 0.17, 460.0), (1.85, 0.10, 260.0)]:
        d = int(delay_s * SR)
        if d < n:
            echoes[d:] += fft_bandpass(dry_roar[: n - d], 30.0, hi_cut) * gain

    mix = 1.05 * pneumatic_thump + shaft_thud + hatch_clank + steam_hiss + dry_roar + echoes
    mix = fade_edges(mix, fade_in_ms=2.0, fade_out_ms=160.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.25), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 3. SFX_Jet_Afterburner_Loop (3.50s SEAMLESS LOOP)
# ---------------------------------------------------------------------------
def synth_jet_afterburner_loop(seed: int = 503) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 3.50
    n = int(SR * dur)  # 168000 samples
    xfade = int(0.45 * SR)
    n_ext = n + xfade

    # Strictly periodic turbofan turbine whine on N=168000 (1.4-2.8 kHz soft harmonic)
    t = np.arange(n, dtype=np.float64) / SR
    f1 = 1560.0  # 5460 cycles in 3.50s
    f_drift = 1.0 + 0.006 * np.sin(TWO_PI * (1.0 / dur) * t) + 0.004 * np.sin(TWO_PI * (2.0 / dur) * t + 0.9)
    # Periodic phase integration with zero-mean drift
    ph1 = np.cumsum(TWO_PI * (f1 * f_drift) / SR)
    whine = (
        0.55 * np.sin(ph1)
        + 0.35 * np.sin(1.42 * ph1 + 0.4)   # ~2215 Hz blade/compressor harmonic
        + 0.20 * np.sin(1.75 * ph1 + 1.1)   # ~2730 Hz upper harmonic
    ).astype(np.float32)
    whine = fft_bandpass(whine, 1350.0, 2900.0, periodic=True) * 0.22

    # Broadband tearing afterburner jet-wash roar (80-3200 Hz) on extended buffer
    raw_ext = rng.standard_normal(n_ext).astype(np.float32)
    mod_ext = 0.78 + 0.22 * fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 2.5, 10.0)
    sub_wash = fft_bandpass(raw_ext, 80.0, 260.0) * 1.20
    mid_wash = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 260.0, 1250.0) * mod_ext * 1.15
    tear_wash = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 1250.0, 3200.0) * mod_ext * 0.78

    # Subtle afterburner shock-diamond crackle texture
    imp_ext = np.zeros(n_ext, dtype=np.float32)
    n_pops = int((n_ext / SR) * 260)
    p_idx = rng.integers(64, n_ext - 64, size=n_pops)
    imp_ext[p_idx] = rng.uniform(0.25, 1.0, size=n_pops).astype(np.float32) * rng.choice([-1.0, 1.0], size=n_pops).astype(np.float32)
    crackle_ext = np.tanh(fft_bandpass(imp_ext, 1100.0, 3200.0) * 1.5).astype(np.float32) * 0.42

    wash_loop = crossfade_loop(sub_wash + mid_wash + tear_wash + crackle_ext, n, xfade)
    mix = wash_loop + whine
    mix = normalize_peak_zero_dc(soft_compress(mix, 1.12), peak_db=-1.5)
    return roll_to_min_seam(mix)


# ---------------------------------------------------------------------------
# 4. SFX_Jet_Flyby_Sonic (2.20s one-shot)
# ---------------------------------------------------------------------------
def synth_jet_flyby_sonic(seed: int = 504) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 2.20
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR
    t_cpa = 0.95

    # Smooth Doppler frequency curve: high incoming pitch -> rapid drop across 0.95s -> low retreating wash
    doppler_x = (t - t_cpa) / 0.16
    sigmoid = 0.5 * (1.0 + np.tanh(doppler_x))
    f_jet = 1650.0 * (1.0 - sigmoid) + 215.0 * sigmoid + 95.0 * np.exp(-((t - t_cpa) / 0.22) ** 2)
    ph_jet = np.cumsum(TWO_PI * f_jet.astype(np.float64) / SR)

    # Approach scream (0.05-0.95s)
    app_mask = (t <= t_cpa + 0.04).astype(np.float32)
    app_env = app_mask * np.exp(-np.maximum(0.0, t_cpa - t) * 4.2) * np.minimum(1.0, t / 0.12)
    app_whine = (0.55 * np.sin(ph_jet) + 0.30 * np.sin(1.52 * ph_jet)).astype(np.float32) * app_env * 0.45
    app_air = time_varying_bandpass_noise(rng, n, f_jet * 1.4, bandwidth_ratio=0.35) * app_env * 0.95

    # Sharp N-wave shock crack at t = 0.95s (double-edge supersonic pressure N-wave + ground reflection)
    def n_wave(t_arr: np.ndarray, t0: float, width: float) -> np.ndarray:
        dt = t_arr - t0
        half = 0.5 * width
        inside = np.abs(dt) <= half
        # Linear ramp from +1 to -1 inside N-wave, smooth edge rise
        ramp = -dt / half
        edge = np.exp(-((np.abs(dt) - half) / 0.0012) ** 2)
        sig = np.where(inside, ramp, np.where(dt < 0.0, edge * 0.25, -edge * 0.25))
        return fft_bandpass(sig.astype(np.float32), 24.0, 9500.0)

    nwave_primary = n_wave(t, t_cpa, 0.028) * 1.55
    nwave_bounce = n_wave(t, t_cpa + 0.036, 0.032) * 0.72
    shock_snap = fft_bandpass(rng.standard_normal(n).astype(np.float32), 550.0, 8200.0)
    shock_env = (t >= t_cpa - 0.002).astype(np.float32) * np.exp(-np.maximum(0.0, t - t_cpa) * 38.0)
    shock = nwave_primary + nwave_bounce + shock_snap * shock_env * 0.95

    # Low-pitch thunderous retreating jet wash (0.95-2.20s)
    ret_mask = (t >= t_cpa - 0.015).astype(np.float32)
    t_ret = np.maximum(0.0, t - (t_cpa - 0.015))
    ret_env = ret_mask * np.minimum(1.0, t_ret / 0.035) * np.exp(-t_ret * 1.55)
    f_wash = (950.0 * np.exp(-t_ret * 1.65) + 165.0).astype(np.float32)
    ret_wash = time_varying_bandpass_noise(rng, n, f_wash, bandwidth_ratio=0.58) * ret_env * 1.35
    ret_sub = fft_bandpass(rng.standard_normal(n).astype(np.float32), 32.0, 175.0) * ret_env * 1.30
    ret_growl = np.tanh((0.65 * np.sin(ph_jet) + 0.45 * np.sin(0.5 * ph_jet)) * 1.3).astype(np.float32) * ret_env * 0.28

    mix = app_whine + app_air + shock + ret_wash + ret_sub + ret_growl
    mix = fade_edges(mix, fade_in_ms=25.0, fade_out_ms=110.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.18), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 5. SFX_Turret_Traverse_Loop (2.00s SEAMLESS LOOP)
# ---------------------------------------------------------------------------
def synth_turret_traverse_loop(seed: int = 505) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 2.00
    n = int(SR * dur)  # 96000 samples
    xfade = int(0.30 * SR)
    n_ext = n + xfade

    t = np.arange(n, dtype=np.float64) / SR
    # Integer-cycle servo carrier + hydraulic hum (180-520 Hz)
    # Slow hydraulic load ripple (2.0 Hz -> 4 cycles in 2.0s)
    load_lfo = 1.0 + 0.012 * np.sin(TWO_PI * 2.0 * t) + 0.006 * np.sin(TWO_PI * 3.5 * t + 0.5)
    ph_servo = np.cumsum(TWO_PI * (218.0 * load_lfo) / SR)  # 436 cycles in 2.0s
    ph_hyd = np.cumsum(TWO_PI * (312.0 * load_lfo) / SR)    # 624 cycles in 2.0s

    servo_hum = (
        0.70 * np.sin(ph_servo)
        + 0.42 * np.sin(1.50 * ph_servo + 0.3)   # ~327 Hz
        + 0.36 * np.sin(2.00 * ph_servo + 0.8)   # ~436 Hz
        + 0.24 * np.sin(2.35 * ph_servo + 1.2)   # ~512 Hz
        + 0.45 * np.sin(ph_hyd)
    ).astype(np.float32)
    servo_hum = fft_bandpass(servo_hum, 175.0, 535.0, periodic=True) * 0.55

    # Subtle steel gear mesh & bearing teeth chatter (modulated at integer 36 Hz = 72 cycles)
    t_ext = np.arange(n_ext, dtype=np.float32) / SR
    gear_mod = (0.58 + 0.42 * np.sin(TWO_PI * 36.0 * t_ext)).astype(np.float32)
    gear_mesh = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 680.0, 2650.0) * gear_mod * 0.32
    hull_rumble = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 58.0, 170.0) * 0.58
    mech_loop = crossfade_loop(gear_mesh + hull_rumble, n, xfade)

    mix = servo_hum + mech_loop
    mix = normalize_peak_zero_dc(soft_compress(mix, 1.10), peak_db=-1.5)
    return roll_to_min_seam(mix)


# ---------------------------------------------------------------------------
# 6 & 7. SFX_Infantry_Footstep_01 / 02 (0.28s each, 2 distinct variations)
# ---------------------------------------------------------------------------
def synth_infantry_footstep(seed: int, boot_hz: float, gravel_density: int, heel_toe_gap: float) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 0.28
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Heel impact thud + toe push
    f_heel = 42.0 + boot_hz * np.exp(-t * 36.0)
    ph_heel = np.cumsum(TWO_PI * f_heel.astype(np.float64) / SR)
    heel_env = np.exp(-t * 30.0) * np.minimum(1.0, t / 0.0025)
    heel = np.sin(ph_heel).astype(np.float32) * heel_env * 0.90

    t_toe = np.maximum(0.0, t - heel_toe_gap)
    toe_env = (t >= heel_toe_gap).astype(np.float32) * np.exp(-t_toe * 36.0) * np.minimum(1.0, t_toe / 0.004)
    toe = np.sin(TWO_PI * (boot_hz * 0.85) * t_toe).astype(np.float32) * toe_env * 0.45

    # Granular gravel & dry dirt crunch micro-impulses
    grains = np.zeros(n, dtype=np.float32)
    g_times = np.concatenate([
        rng.uniform(0.004, 0.075, size=gravel_density // 2),
        rng.uniform(heel_toe_gap - 0.01, 0.215, size=gravel_density - gravel_density // 2),
    ])
    for gt in g_times:
        idx = int(gt * SR)
        if 0 <= idx < n - 12:
            amp = float(rng.uniform(0.25, 1.0)) * (1.0 if gt < 0.14 else 0.72)
            grains[idx] += amp * float(rng.choice([-1.0, 1.0]))

    gravel_hi = fft_bandpass(grains, 1400.0, 7400.0) * 1.45
    dirt_bed = fft_bandpass(rng.standard_normal(n).astype(np.float32), 280.0, 2200.0) * (
        0.95 * np.exp(-t * 24.0) + 0.65 * toe_env
    )

    # Subtle tactical webbing / pouch nylon rustle + tiny sling tick
    web_env = np.exp(-np.maximum(0.0, t - 0.05) * 18.0) * np.minimum(1.0, np.maximum(0.0, t - 0.03) / 0.025)
    webbing = fft_bandpass(rng.standard_normal(n).astype(np.float32), 2100.0, 5600.0) * web_env * 0.24
    sling_tick = damped_modes(t, 0.085 + 0.15 * heel_toe_gap, [(3750.0, 0.10, 95.0), (5200.0, 0.06, 120.0)], attack_s=0.001)

    mix = heel + toe + gravel_hi + dirt_bed + webbing + sling_tick
    mix = fade_edges(mix, fade_in_ms=1.0, fade_out_ms=22.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.10), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 8. SFX_Infantry_Reload_01 (0.95s one-shot)
# ---------------------------------------------------------------------------
def synth_infantry_reload(seed: int = 508) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 0.95
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Stage 1 (0.02-0.14s): Tactile magazine release click + mag slide out
    rel_click = damped_modes(t, 0.022, [(880.0, 0.45, 75.0), (2180.0, 0.55, 110.0), (4150.0, 0.35, 140.0)], attack_s=0.0008)
    rel_noise = fft_bandpass(rng.standard_normal(n).astype(np.float32), 1400.0, 6200.0) * (
        (t >= 0.020) * np.exp(-np.maximum(0.0, t - 0.020) * 85.0)
    ) * 0.65
    mag_slide = fft_bandpass(rng.standard_normal(n).astype(np.float32), 620.0, 2600.0) * (
        ((t >= 0.045) & (t <= 0.16)).astype(np.float32) * np.exp(-np.maximum(0.0, t - 0.045) * 26.0)
    ) * 0.38

    # Stage 2 (0.27-0.44s): Crisp metallic magazine insert + positive catch lock
    ins_scrape = fft_bandpass(rng.standard_normal(n).astype(np.float32), 950.0, 3800.0) * (
        ((t >= 0.25) & (t <= 0.36)).astype(np.float32) * np.minimum(1.0, np.maximum(0.0, t - 0.25) / 0.015)
    ) * 0.32
    ins_thud = damped_modes(t, 0.335, [(165.0, 0.70, 34.0), (380.0, 0.45, 48.0), (1180.0, 0.52, 72.0)], attack_s=0.0012)
    ins_latch = damped_modes(t, 0.368, [(1520.0, 0.68, 82.0), (2880.0, 0.62, 105.0), (4700.0, 0.34, 145.0)], attack_s=0.0006)
    ins_snap = fft_bandpass(rng.standard_normal(n).astype(np.float32), 1800.0, 7200.0) * (
        (t >= 0.366) * np.exp(-np.maximum(0.0, t - 0.366) * 95.0)
    ) * 0.75

    # Stage 3 (0.56-0.88s): Solid bolt-carrier rack-and-release
    # Pull back (0.56-0.68s)
    t_rack = np.maximum(0.0, t - 0.56)
    rack_mask = ((t >= 0.56) & (t <= 0.70)).astype(np.float32)
    rack_slide = fft_bandpass(rng.standard_normal(n).astype(np.float32), 750.0, 4400.0) * (
        rack_mask * np.minimum(1.0, t_rack / 0.012) * np.exp(-t_rack * 11.0)
    ) * 0.52
    rack_stop = damped_modes(t, 0.655, [(720.0, 0.38, 65.0), (1950.0, 0.44, 90.0)], attack_s=0.001)

    # Release slam forward (0.74-0.87s)
    bolt_slam = damped_modes(
        t,
        0.742,
        [(150.0, 0.85, 30.0), (410.0, 0.65, 42.0), (980.0, 0.72, 62.0), (1860.0, 0.62, 85.0), (3420.0, 0.40, 120.0)],
        attack_s=0.0008,
    )
    bolt_burst = fft_bandpass(rng.standard_normal(n).astype(np.float32), 1100.0, 7800.0) * (
        (t >= 0.740) * np.exp(-np.maximum(0.0, t - 0.740) * 68.0)
    ) * 0.95
    spring_settle = damped_modes(t, 0.768, [(640.0, 0.22, 36.0), (1320.0, 0.16, 48.0)], attack_s=0.003)

    mix = (
        rel_click + rel_noise + mag_slide
        + ins_scrape + ins_thud + ins_latch + ins_snap
        + rack_slide + rack_stop + bolt_slam + bolt_burst + spring_settle
    )
    mix = fade_edges(mix, fade_in_ms=1.0, fade_out_ms=30.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.12), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 9 & 10. SFX_Gun_Suppressed_01 / 02 (0.38s each, 2 variations)
# ---------------------------------------------------------------------------
def synth_gun_suppressed(seed: int, bolt_delay: float, gas_sweep_start: float, whip_hz: float) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 0.38
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Sharp mechanical bolt-carrier snap (two ultra-tight receiver clacks)
    bolt_open = damped_modes(t, 0.001, [(920.0, 0.65, 95.0), (2250.0, 0.72, 130.0), (4100.0, 0.42, 165.0)], attack_s=0.0004)
    bolt_close = damped_modes(t, bolt_delay, [(780.0, 0.48, 88.0), (1920.0, 0.56, 120.0)], attack_s=0.0005)
    mech_transient = fft_bandpass(rng.standard_normal(n).astype(np.float32), 1300.0, 7200.0) * (
        np.exp(-t * 145.0) + 0.55 * (t >= bolt_delay) * np.exp(-np.maximum(0.0, t - bolt_delay) * 160.0)
    ) * 0.90

    # Muted high-pressure baffled gas thwip / pfst
    thump_f = 95.0 + 185.0 * np.exp(-t * 75.0)
    ph_thump = np.cumsum(TWO_PI * thump_f.astype(np.float64) / SR)
    baffle_thump = np.sin(ph_thump).astype(np.float32) * np.exp(-t * 48.0) * np.minimum(1.0, t / 0.001) * 1.10

    f_gas = (620.0 + (gas_sweep_start - 620.0) * np.exp(-t * 28.0)).astype(np.float32)
    gas_pfst = time_varying_bandpass_noise(rng, n, f_gas, bandwidth_ratio=0.45) * np.exp(-t * 26.0) * 1.25
    gas_air = fft_bandpass(rng.standard_normal(n).astype(np.float32), 450.0, 4600.0) * np.exp(-t * 22.0) * 0.55

    # Faint supersonic ballistic whip + short outdoor tail reflection
    t_whip = np.maximum(0.0, t - 0.012)
    whip = np.sin(TWO_PI * whip_hz * np.exp(-t_whip * 22.0) * t_whip).astype(np.float32)
    whip *= (t >= 0.012).astype(np.float32) * np.exp(-t_whip * 45.0) * 0.28
    whip_air = fft_bandpass(rng.standard_normal(n).astype(np.float32), 2600.0, 7800.0) * (
        (t >= 0.010) * np.exp(-np.maximum(0.0, t - 0.010) * 52.0)
    ) * 0.35

    tail = fft_bandpass(rng.standard_normal(n).astype(np.float32), 180.0, 1250.0) * (
        (t >= 0.045) * np.exp(-np.maximum(0.0, t - 0.045) * 12.0)
    ) * 0.22

    mix = bolt_open + bolt_close + mech_transient + baffle_thump + gas_pfst + gas_air + whip + whip_air + tail
    mix = fade_edges(mix, fade_in_ms=0.5, fade_out_ms=35.0)
    return normalize_peak_zero_dc(soft_compress(mix, 1.15), peak_db=-1.5)


# ---------------------------------------------------------------------------
# 11. SFX_Warzone_Distant_Bed_Loop (8.00s SEAMLESS LOOP @ -14 dB RMS)
# ---------------------------------------------------------------------------
def synth_warzone_distant_bed_loop(seed: int = 511) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 8.00
    n = int(SR * dur)  # 384000 samples
    xfade = int(0.80 * SR)
    n_ext = n + xfade
    t_ext = np.arange(n_ext, dtype=np.float32) / SR

    # Dry desert/highland wind undertone with slow organic gusts
    gust_lfo = 0.68 + 0.32 * fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 0.15, 0.75)
    wind_low = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 75.0, 320.0) * gust_lfo * 0.72
    wind_mid = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 320.0, 1150.0) * gust_lfo * 0.38

    # Low rolling muffled far-off artillery thunder bed (35-160 Hz)
    thunder_bed = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 35.0, 160.0) * (
        0.72 + 0.28 * fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 0.4, 2.2)
    ) * 0.95

    # Occasional distant muffled artillery swells & far-away burst echoes (kept well inside loop body)
    artillery_swells = np.zeros(n_ext, dtype=np.float32)
    raw_art = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 35.0, 155.0)
    raw_echo = fft_bandpass(rng.standard_normal(n_ext).astype(np.float32), 140.0, 620.0)

    for t_hit, gain in [(1.10, 1.35), (2.75, 0.85), (4.55, 1.50), (6.35, 1.05)]:
        dt = np.maximum(0.0, t_ext - t_hit)
        mask = (t_ext >= t_hit).astype(np.float32)
        env = mask * np.minimum(1.0, dt / 0.12) * np.exp(-dt * 1.45)
        artillery_swells += raw_art * env * gain

    for t_pop, gain in [(1.85, 0.38), (3.60, 0.30), (5.50, 0.42), (7.10, 0.28)]:
        dt = np.maximum(0.0, t_ext - t_pop)
        mask = (t_ext >= t_pop).astype(np.float32)
        env = mask * np.minimum(1.0, dt / 0.03) * np.exp(-dt * 3.8)
        artillery_swells += raw_echo * env * gain

    mix = crossfade_loop(wind_low + wind_mid + thunder_bed + artillery_swells, n, xfade)
    mix = normalize_rms_ceiling_zero_dc(mix, target_rms_db=-14.0, ceiling_db=-1.5)
    return roll_to_min_seam(mix)


# ---------------------------------------------------------------------------
# Main Generation & Verification
# ---------------------------------------------------------------------------
def main() -> int:
    t0 = time.perf_counter()
    DEFAULT_OUT_DIR.mkdir(parents=True, exist_ok=True)

    specs: List[Tuple[str, bool, np.ndarray]] = [
        ("SFX_Silo_Klaxon_Warning.wav",    False, synth_silo_klaxon_warning(seed=501)),
        ("SFX_Silo_Ignition_Roar.wav",     False, synth_silo_ignition_roar(seed=502)),
        ("SFX_Jet_Afterburner_Loop.wav",   True,  synth_jet_afterburner_loop(seed=503)),
        ("SFX_Jet_Flyby_Sonic.wav",        False, synth_jet_flyby_sonic(seed=504)),
        ("SFX_Turret_Traverse_Loop.wav",   True,  synth_turret_traverse_loop(seed=505)),
        ("SFX_Infantry_Footstep_01.wav",   False, synth_infantry_footstep(seed=506, boot_hz=122.0, gravel_density=34, heel_toe_gap=0.072)),
        ("SFX_Infantry_Footstep_02.wav",   False, synth_infantry_footstep(seed=507, boot_hz=108.0, gravel_density=42, heel_toe_gap=0.086)),
        ("SFX_Infantry_Reload_01.wav",     False, synth_infantry_reload(seed=508)),
        ("SFX_Gun_Suppressed_01.wav",      False, synth_gun_suppressed(seed=509, bolt_delay=0.017, gas_sweep_start=3450.0, whip_hz=4200.0)),
        ("SFX_Gun_Suppressed_02.wav",      False, synth_gun_suppressed(seed=510, bolt_delay=0.021, gas_sweep_start=3150.0, whip_hz=3850.0)),
        ("SFX_Warzone_Distant_Bed_Loop.wav", True, synth_warzone_distant_bed_loop(seed=511)),
    ]

    all_ok = True
    print(f"Synthesizing {len(specs)} Wave 5 SFX WAVs (48 kHz, 16-bit Mono) -> {DEFAULT_OUT_DIR}")
    for fname, is_loop, audio in specs:
        if not np.all(np.isfinite(audio)):
            raise RuntimeError(f"Non-finite samples detected in {fname}")

        out_path = DEFAULT_OUT_DIR / fname
        pcm_f32 = write_wav_pcm16_mono(out_path, audio, SR)
        st = stats_of(pcm_f32, SR)
        seam_delta: Optional[float] = round(float(abs(pcm_f32[0] - pcm_f32[-1])), 6) if is_loop else None

        clipped = float(np.max(np.abs(audio))) > 0.9999
        loop_bad = bool(is_loop and (seam_delta is None or seam_delta >= 0.002))
        if clipped or loop_bad:
            all_ok = False

        print(
            f"  [OK] {fname:32s} | sr={SR} Hz | dur={st['duration_sec']:5.2f}s | "
            f"peak={st['peak_dbfs']:6.2f} dBFS | rms={st['rms_dbfs']:6.2f} dBFS | "
            f"dc={st['dc_offset']:.2e}"
            + (f" | seam={seam_delta:.6f}" if is_loop else "")
        )

    elapsed = round(time.perf_counter() - t0, 2)
    print(f"[Wave5SFX] Completed {len(specs)}/11 WAVs in {elapsed}s | status={'PASS' if all_ok else 'FAIL'}")
    return 0 if all_ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
