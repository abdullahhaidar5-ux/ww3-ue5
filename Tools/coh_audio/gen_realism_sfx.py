#!/usr/bin/env python3
"""
WW3 (UE 5.8) — Wave 3 Realism Combat SFX Synthesizer (48 kHz 16-bit Mono PCM WAV)
================================================================================
Generates 8 authentic combat audio assets into:
  C:\\WW3_Build\\_Staging\\RealismAssets\\wav\\

  1. SFX_Shahed_Buzz_Loop.wav      (3.00s seamless loop — MD-550/2-stroke flying-moped buzz)
  2. SFX_Shahed_Dive.wav           (1.60s — Doppler pitch-rising terminal dive whine)
  3. SFX_Incoming_Whistle_01.wav   (1.10s — 155mm/missile Doppler aerodynamic screech)
  4. SFX_Incoming_Whistle_02.wav   (0.95s — 155mm/missile Doppler aerodynamic screech var 2)
  5. SFX_Missile_VLS_Launch_01.wav (2.20s — VLS cold-launch thump -> ignition crack -> roar)
  6. SFX_Missile_VLS_Launch_02.wav (2.50s — VLS cold-launch thump -> ignition crack -> roar var 2)
  7. SFX_Explosion_Massive_01.wav  (3.80s — Supersonic crack + seismic sub + fireball + thunder)
  8. SFX_Explosion_Massive_02.wav  (4.20s — Supersonic crack + seismic sub + fireball + thunder var 2)

Usage:
  "C:\\Program Files\\Blender Foundation\\Blender 5.3\\5.3\\python\\bin\\python.exe" ^
      C:\\WW3_Build\\Tools\\coh_audio\\gen_realism_sfx.py
"""

from __future__ import annotations

import json
import math
import time
import wave
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np


SR = 48000
TWO_PI = 2.0 * math.pi
DEFAULT_OUT_DIR = Path(r"C:\WW3_Build\_Staging\RealismAssets\wav")
DEFAULT_MANIFEST = Path(r"C:\WW3_Build\_Staging\RealismAssets\realism_sfx_manifest.json")


# ---------------------------------------------------------------------------
# DSP & I/O Primitives
# ---------------------------------------------------------------------------
def write_wav_pcm16_mono(path: Path, audio: np.ndarray, sr: int = SR) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    x = np.nan_to_num(np.asarray(audio, dtype=np.float32), nan=0.0, posinf=1.0, neginf=-1.0)
    x = np.clip(x, -1.0, 1.0)
    pcm = np.round(x * 32767.0).astype(np.int16)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sr)
        wf.writeframes(pcm.tobytes())


def fft_bandpass(x: np.ndarray, f_low: float, f_high: float, sr: int = SR, periodic: bool = False) -> np.ndarray:
    """Zero-phase brickwall-smooth FFT bandpass filter. If periodic=True, filters on exact length N for seamless loops."""
    n = len(x)
    nfft = n if periodic else 1 << (n - 1).bit_length()
    spec = np.fft.rfft(x, n=nfft)
    freqs = np.fft.rfftfreq(nfft, d=1.0 / sr)
    mag = np.ones_like(freqs, dtype=np.float32)
    if f_low > 1.0:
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
    """Short-window overlap-add STFT bandpass noise whose center frequency sweeps smoothly over time."""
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
        fc = float(max(40.0, f_center[mid]))
        bw = max(35.0, fc * bandwidth_ratio)
        seg = padded[start : start + win_len] * win
        spec = np.fft.rfft(seg)
        # Smooth Gaussian-like spectral passband
        resp = np.exp(-0.5 * ((freqs - fc) / bw) ** 2).astype(np.float32)
        filtered = np.fft.irfft(spec * resp, n=win_len).astype(np.float32) * win
        out[start : start + win_len] += filtered
        norm[start : start + win_len] += win * win

    norm = np.maximum(norm, 1e-6)
    return (out[:n] / norm[:n]).astype(np.float32)


def soft_limit(x: np.ndarray, ceiling_db: float = -1.0) -> np.ndarray:
    """Smooth tanh saturation + peak ceiling normalization."""
    ceiling = 10.0 ** (ceiling_db / 20.0)
    y = np.tanh(x * 1.15) / math.tanh(1.15)
    peak = float(np.max(np.abs(y))) if y.size else 1.0
    if peak > 1e-6:
        y = y * (ceiling / max(peak, ceiling))
    return y.astype(np.float32)


def normalize_rms_with_ceiling(x: np.ndarray, target_rms_db: float, ceiling_db: float = -1.0) -> np.ndarray:
    rms = float(np.sqrt(np.mean(x * x) + 1e-12))
    target_rms = 10.0 ** (target_rms_db / 20.0)
    y = x * (target_rms / max(rms, 1e-6))
    peak = float(np.max(np.abs(y)))
    ceiling = 10.0 ** (ceiling_db / 20.0)
    if peak > ceiling:
        y = np.tanh(y * (1.25 / peak)) * ceiling
        p2 = float(np.max(np.abs(y)))
        if p2 > ceiling:
            y *= ceiling / p2
    return y.astype(np.float32)


def fade_edges(x: np.ndarray, fade_in_ms: float = 5.0, fade_out_ms: float = 25.0, sr: int = SR) -> np.ndarray:
    y = x.copy()
    n_in = min(len(y) // 4, int(sr * fade_in_ms * 0.001))
    n_out = min(len(y) // 2, int(sr * fade_out_ms * 0.001))
    if n_in > 0:
        y[:n_in] *= np.linspace(0.0, 1.0, n_in, dtype=np.float32)
    if n_out > 0:
        y[-n_out:] *= np.linspace(1.0, 0.0, n_out, dtype=np.float32) ** 1.4
    return y


def stats_of(x: np.ndarray, sr: int = SR) -> Dict[str, float]:
    rms = float(np.sqrt(np.mean(x * x) + 1e-12))
    peak = float(np.max(np.abs(x)) + 1e-12)
    return {
        "duration_sec": round(len(x) / sr, 3),
        "samples": int(len(x)),
        "rms_dbfs": round(20.0 * math.log10(rms), 2),
        "peak_dbfs": round(20.0 * math.log10(peak), 2),
    }


# ---------------------------------------------------------------------------
# 1. SFX_Shahed_Buzz_Loop (3.0s seamless loop)
# ---------------------------------------------------------------------------
def synth_shahed_buzz_loop(seed: int = 101) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 3.0
    n = int(SR * dur)  # 144000 samples
    t = np.arange(n, dtype=np.float64) / SR

    # Exact integer cycles over 3.0s -> phase at t=0.0s is 0.0 and phase wraps cleanly at N!
    f0 = 124.0  # 372 cycles in 3.0s -> authentic MD-550 / 2-stroke moped firing fundamental
    # Organic RPM wander (integer cycle frequencies 1/3, 2/3 Hz -> mean 0 over 3.0s!)
    f_inst = f0 + 1.8 * np.sin(TWO_PI * (1.0 / dur) * t) + 1.1 * np.sin(TWO_PI * (2.0 / dur) * t + 0.7)
    dphi = TWO_PI * f_inst / SR
    phase = np.concatenate(([0.0], np.cumsum(dphi)[:-1]))

    # Asymmetric 2-stroke exhaust pulse via weighted harmonic comb (odd + even, strong 1x..6x bark)
    harmonics = [
        (0.5, 0.20, 0.3),   # Sub-propeller shaft rumble (62 Hz)
        (1.0, 1.00, 0.0),   # 124 Hz firing fundamental
        (2.0, 0.92, 0.4),   # 248 Hz
        (3.0, 0.78, 0.9),   # 372 Hz gritty exhaust bark
        (4.0, 0.56, 1.3),   # 496 Hz
        (5.0, 0.44, 1.7),   # 620 Hz
        (6.0, 0.32, 2.1),   # 744 Hz
        (7.0, 0.22, 0.5),   # 868 Hz
        (8.0, 0.16, 1.0),   # 992 Hz
        (9.0, 0.12, 1.6),
        (11.0, 0.08, 0.2),
        (13.0, 0.05, 0.8),
    ]
    engine = np.zeros(n, dtype=np.float64)
    for mult, amp, phi in harmonics:
        engine += amp * np.sin(mult * phase + phi)

    # Asymmetric soft clipping gives classic 2-stroke lawnmower/moped exhaust rasp
    engine = np.tanh(engine * 0.75 + 0.18 * engine * engine)
    engine = fft_bandpass(engine.astype(np.float32), 75.0, 2600.0, periodic=True)

    # Periodic propeller blade-pass air chop (modulated at 0.5x fundamental = 62 Hz)
    raw_noise = rng.standard_normal(n).astype(np.float32)
    prop_air = fft_bandpass(raw_noise, 280.0, 2400.0, periodic=True)
    blade_mod = 0.65 + 0.35 * np.sin(0.5 * phase + 0.4).astype(np.float32)
    prop_layer = prop_air * blade_mod * 0.45

    # High-frequency mechanical valve/tappet buzz
    tappet = fft_bandpass(rng.standard_normal(n).astype(np.float32), 1800.0, 4800.0, periodic=True)
    tappet *= (0.55 + 0.45 * np.sin(2.0 * phase)).astype(np.float32) * 0.14

    mix = 0.78 * engine + prop_layer + tappet
    # All layers are strictly periodic on N=144000, so sample N-1 -> sample 0 wraps seamlessly!

    return normalize_rms_with_ceiling(mix, target_rms_db=-13.5, ceiling_db=-1.5)


# ---------------------------------------------------------------------------
# 2. SFX_Shahed_Dive (1.60s Doppler pitch-rising terminal dive whine)
# ---------------------------------------------------------------------------
def synth_shahed_dive(seed: int = 202) -> np.ndarray:
    rng = np.random.default_rng(seed)
    dur = 1.60
    n = int(SR * dur)
    u = np.linspace(0.0, 1.0, n, dtype=np.float64)

    # Accelerating dive + Doppler pitch rise: 130 Hz -> 325 Hz
    f_inst = 130.0 + 195.0 * (u ** 1.55)
    phase = np.cumsum(TWO_PI * f_inst / SR)

    engine = np.zeros(n, dtype=np.float64)
    for mult, amp in [(1.0, 1.0), (2.0, 0.90), (3.0, 0.75), (4.0, 0.55), (5.0, 0.40), (6.0, 0.28), (8.0, 0.18)]:
        engine += amp * np.sin(mult * phase)
    engine = np.tanh(engine * 0.85).astype(np.float32)
    engine = fft_bandpass(engine, 90.0, 3800.0)

    # Aerodynamic prop-tip scream + dive wind rush sweeping upward 480 Hz -> 1550 Hz
    f_wind = (480.0 + 1070.0 * (u ** 1.35)).astype(np.float32)
    wind_whine = time_varying_bandpass_noise(rng, n, f_wind, bandwidth_ratio=0.22) * 1.15
    broad_wind = fft_bandpass(rng.standard_normal(n).astype(np.float32), 350.0, 5200.0) * (0.25 + 0.65 * u.astype(np.float32))

    # Proximity ramp up toward impact (1.55s)
    env = (0.38 + 0.62 * (u.astype(np.float32) ** 1.4))
    mix = (0.65 * engine + 0.45 * wind_whine + 0.30 * broad_wind) * env
    mix = fade_edges(mix, fade_in_ms=15.0, fade_out_ms=35.0)
    return normalize_rms_with_ceiling(mix, target_rms_db=-12.5, ceiling_db=-1.0)


# ---------------------------------------------------------------------------
# 3 & 4. SFX_Incoming_Whistle_01 / 02 (155mm / missile Doppler screech)
# ---------------------------------------------------------------------------
def synth_incoming_whistle(dur: float, f_start: float, f_end: float, spin_hz: float, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    n = int(SR * dur)
    u = np.linspace(0.0, 1.0, n, dtype=np.float64)

    # Classic downward Doppler shift (approaching supersonic/transonic shell passing through air column)
    f_whistle = f_start * ((f_end / f_start) ** (u ** 1.15))
    phase1 = np.cumsum(TWO_PI * f_whistle / SR)
    phase2 = np.cumsum(TWO_PI * (f_whistle * 1.88) / SR)  # Overtones from rifling/fins

    # Airy whistle tone (slight turbulence FM + spin AM)
    spin_mod = (0.82 + 0.18 * np.sin(TWO_PI * spin_hz * u * dur)).astype(np.float32)
    tone = (0.85 * np.sin(phase1) + 0.35 * np.sin(phase2)).astype(np.float32) * spin_mod

    # Turbulent boundary-layer tear sweeping down alongside the whistle
    air_tear = time_varying_bandpass_noise(rng, n, (f_whistle * 1.35).astype(np.float32), bandwidth_ratio=0.38)
    hiss = fft_bandpass(rng.standard_normal(n).astype(np.float32), 700.0, 6200.0)

    # Sharp proximity crescendo right before impact
    env = (0.08 + 0.92 * (u.astype(np.float32) ** 2.35))
    mix = (0.52 * tone + 0.88 * air_tear + 0.25 * hiss) * env
    mix = fade_edges(mix, fade_in_ms=25.0, fade_out_ms=24.0)
    return normalize_rms_with_ceiling(mix, target_rms_db=-13.0, ceiling_db=-1.0)


# ---------------------------------------------------------------------------
# 5 & 6. SFX_Missile_VLS_Launch_01 / 02 (Cold-launch thump -> ignition crack -> roar)
# ---------------------------------------------------------------------------
def synth_vls_launch(dur: float, thump_f0: float, crack_seed: int) -> np.ndarray:
    rng = np.random.default_rng(crack_seed)
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Stage 1: VLS pneumatic cold-launch canister thump (0.00 - 0.28s)
    f_thump = thump_f0 * np.exp(-t * 5.5) + 32.0
    ph_thump = np.cumsum(TWO_PI * f_thump.astype(np.float64) / SR)
    thump_env = np.exp(-t * 9.5) * np.minimum(1.0, t / 0.004)
    thump = (np.sin(ph_thump).astype(np.float32) + 0.45 * np.sin(2.0 * ph_thump).astype(np.float32)) * thump_env

    # Canister gas hiss burst
    gas_burst = fft_bandpass(rng.standard_normal(n).astype(np.float32), 450.0, 3800.0)
    gas_env = np.exp(-t * 6.0) * np.minimum(1.0, t / 0.008)
    cold_launch = 0.95 * thump + 0.42 * gas_burst * gas_env

    # Stage 2: Booster ignition crack at t_ign = 0.22s
    t_ign = 0.22
    t_rel = np.maximum(0.0, t - t_ign)
    ign_mask = (t >= t_ign).astype(np.float32)
    ign_crack_env = ign_mask * np.exp(-t_rel * 28.0) * np.minimum(1.0, t_rel / 0.0015)
    ign_crack = fft_bandpass(rng.standard_normal(n).astype(np.float32), 250.0, 7200.0) * ign_crack_env * 1.35

    # Stage 3: Fierce rocket-motor roar + Mach shock-diamond crackle (0.22s -> end)
    roar_env = ign_mask * np.minimum(1.0, t_rel / 0.06) * np.exp(-t_rel * 1.05)
    sub_roar = fft_bandpass(rng.standard_normal(n).astype(np.float32), 38.0, 145.0) * roar_env * 1.45
    mid_roar = fft_bandpass(rng.standard_normal(n).astype(np.float32), 160.0, 1900.0) * roar_env * 1.15
    # Dopplered exhaust throat sweep as missile accelerates skyward
    f_sweep = (620.0 * np.exp(-t_rel * 0.55) + 180.0).astype(np.float32)
    jet_sweep = time_varying_bandpass_noise(rng, n, f_sweep, bandwidth_ratio=0.45) * roar_env * 0.85

    # Shock-diamond supersonic crackle impulses (sparse asymmetric pops)
    impulses = np.zeros(n, dtype=np.float32)
    n_pops = int(dur * 220)
    pop_idx = rng.integers(int(t_ign * SR), n - 200, size=n_pops)
    pop_amp = rng.uniform(0.25, 1.0, size=n_pops).astype(np.float32) * rng.choice([-1.0, 1.0], size=n_pops).astype(np.float32)
    impulses[pop_idx] = pop_amp
    crackle = fft_bandpass(impulses, 1600.0, 7500.0) * roar_env * 2.2

    mix = cold_launch + ign_crack + sub_roar + mid_roar + jet_sweep + crackle
    mix = fade_edges(mix, fade_in_ms=2.0, fade_out_ms=120.0)
    return normalize_rms_with_ceiling(soft_limit(mix), target_rms_db=-12.0, ceiling_db=-0.8)


# ---------------------------------------------------------------------------
# 7 & 8. SFX_Explosion_Massive_01 / 02 (Crack -> Sub Seismic -> Fireball -> Thunder)
# ---------------------------------------------------------------------------
def synth_massive_explosion(dur: float, sub_start_hz: float, sub_end_hz: float, seed: int) -> np.ndarray:
    rng = np.random.default_rng(seed)
    n = int(SR * dur)
    t = np.arange(n, dtype=np.float32) / SR

    # Stage 1: Razor-sharp supersonic shockwave crack (0 - 45ms)
    crack_env = np.exp(-t * 52.0) * np.minimum(1.0, t / 0.0008)
    crack_noise = fft_bandpass(rng.standard_normal(n).astype(np.float32), 650.0, 9500.0)
    shock_impulse = np.exp(-t * 140.0) * np.sin(TWO_PI * 190.0 * t)
    stage1_crack = (1.65 * crack_noise * crack_env + 0.85 * shock_impulse)

    # Stage 2: Chest-thumping sub-bass seismic wave (30 - 95 Hz)
    f_sub = sub_end_hz + (sub_start_hz - sub_end_hz) * np.exp(-t * 5.2)
    ph_sub = np.cumsum(TWO_PI * f_sub.astype(np.float64) / SR)
    sub_env = np.exp(-t * 2.15) * np.minimum(1.0, t / 0.010)
    sub_sine = np.sin(ph_sub).astype(np.float32) * sub_env
    sub_rumble = fft_bandpass(rng.standard_normal(n).astype(np.float32), 28.0, 92.0) * np.exp(-t * 1.45) * np.minimum(1.0, t / 0.015)
    stage2_sub = 1.45 * sub_sine + 1.15 * sub_rumble

    # Stage 3: Roaring fireball mid-body (95 - 950 Hz with turbulent billowing)
    fire_env = np.exp(-t * 1.75) * np.minimum(1.0, t / 0.025)
    billow = 0.72 + 0.28 * fft_bandpass(rng.standard_normal(n).astype(np.float32), 2.0, 14.0)
    fireball = fft_bandpass(rng.standard_normal(n).astype(np.float32), 95.0, 950.0) * fire_env * billow * 1.25

    # Stage 4: Distant rolling thunder slapback echoes + falling debris crackle tail
    thunder_src = (0.65 * stage1_crack + 0.75 * fireball + 0.50 * sub_rumble)
    thunder = np.zeros(n, dtype=np.float32)
    taps = [(0.19, 0.42, 1800.0), (0.37, 0.34, 1100.0), (0.64, 0.26, 720.0), (1.02, 0.19, 480.0), (1.48, 0.12, 320.0)]
    for delay_s, gain, cutoff in taps:
        d_samp = int(delay_s * SR)
        if d_samp < n:
            echo = fft_bandpass(thunder_src[: n - d_samp], 35.0, cutoff)
            thunder[d_samp:] += echo * gain
    # Add continuous rolling thunder ambience tail
    thunder += fft_bandpass(rng.standard_normal(n).astype(np.float32), 45.0, 380.0) * np.exp(-t * 0.75) * np.minimum(1.0, t / 0.25) * 0.55

    # Falling debris / gravel ticks (0.4s -> 3.4s)
    debris_imp = np.zeros(n, dtype=np.float32)
    d_start = int(0.38 * SR)
    d_end = int((dur - 0.35) * SR)
    n_ticks = 95
    tick_idx = rng.integers(d_start, d_end, size=n_ticks)
    tick_decay = np.exp(-(tick_idx / SR - 0.38) * 1.1).astype(np.float32)
    debris_imp[tick_idx] = rng.uniform(0.2, 1.0, size=n_ticks).astype(np.float32) * tick_decay * rng.choice([-1.0, 1.0], size=n_ticks).astype(np.float32)
    debris = fft_bandpass(debris_imp, 1400.0, 6500.0) * 1.8

    mix = stage1_crack + stage2_sub + fireball + thunder + debris
    mix = fade_edges(mix, fade_in_ms=1.0, fade_out_ms=280.0)
    return normalize_rms_with_ceiling(soft_limit(mix, ceiling_db=-0.5), target_rms_db=-12.5, ceiling_db=-0.6)


def main() -> int:
    t0 = time.perf_counter()
    DEFAULT_OUT_DIR.mkdir(parents=True, exist_ok=True)

    specs: List[Tuple[str, bool, np.ndarray]] = [
        ("SFX_Shahed_Buzz_Loop.wav",      True,  synth_shahed_buzz_loop(seed=101)),
        ("SFX_Shahed_Dive.wav",           False, synth_shahed_dive(seed=202)),
        ("SFX_Incoming_Whistle_01.wav",   False, synth_incoming_whistle(1.10, 1440.0, 420.0, 38.0, seed=301)),
        ("SFX_Incoming_Whistle_02.wav",   False, synth_incoming_whistle(0.95, 1620.0, 465.0, 45.0, seed=302)),
        ("SFX_Missile_VLS_Launch_01.wav", False, synth_vls_launch(2.20, 76.0, crack_seed=401)),
        ("SFX_Missile_VLS_Launch_02.wav", False, synth_vls_launch(2.50, 68.0, crack_seed=402)),
        ("SFX_Explosion_Massive_01.wav",  False, synth_massive_explosion(3.80, 86.0, 32.0, seed=501)),
        ("SFX_Explosion_Massive_02.wav",  False, synth_massive_explosion(4.20, 78.0, 28.0, seed=502)),
    ]

    report_items = []
    for fname, is_loop, audio in specs:
        out_path = DEFAULT_OUT_DIR / fname
        write_wav_pcm16_mono(out_path, audio, SR)
        st = stats_of(audio, SR)
        # Check loop boundary discontinuity for looping assets
        seam_delta = round(float(abs(audio[0] - audio[-1])), 5) if is_loop else None
        item = {
            "file": fname,
            "path": str(out_path),
            "bytes": out_path.stat().st_size,
            "sample_rate": SR,
            "channels": 1,
            "bit_depth": 16,
            "is_loop": is_loop,
            "loop_seam_delta": seam_delta,
            **st,
        }
        report_items.append(item)
        print(
            f"  [OK] {fname:30s} {st['duration_sec']:5.2f}s | RMS={st['rms_dbfs']:6.2f} dBFS | "
            f"Peak={st['peak_dbfs']:5.2f} dBFS | {out_path.stat().st_size} B"
            + (f" | seam={seam_delta}" if is_loop else "")
        )

    manifest = {
        "status": "OK",
        "out_dir": str(DEFAULT_OUT_DIR),
        "elapsed_sec": round(time.perf_counter() - t0, 2),
        "assets": report_items,
    }
    DEFAULT_MANIFEST.parent.mkdir(parents=True, exist_ok=True)
    DEFAULT_MANIFEST.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"[RealismSFX] Synthesized {len(report_items)}/8 WAVs in {manifest['elapsed_sec']}s -> {DEFAULT_MANIFEST}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
