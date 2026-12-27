#!/usr/bin/env python3
"""
Gemini TTS bark generator + ffmpeg tactical radio filter for WW3.

Reads Tools/coh_audio/barks.json, calls the Gemini TTS REST endpoint
(model gemini-3.8-flash-tts) using GEMINI_API_KEY from environment
(NEVER printed or logged), writes 48 kHz mono dry WAVs into
out/Voice/<Faction>/<Category>/<id>_dry.wav, and derives radio-filtered
variants into out/Voice/<Faction>/<Category>/<id>_radio.wav via ffmpeg.

Usage:
  set GEMINI_API_KEY=...   (do NOT paste secrets into scripts or chat)
  python Tools/coh_audio/gen_barks.py --dry-run
  python Tools/coh_audio/gen_barks.py --faction US --limit 5
"""

from __future__ import annotations

import argparse
import base64
import json
import os
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
from pathlib import Path
from typing import Dict, Tuple

API_BASE = "https://generativelanguage.googleapis.com/v1beta/models"
DEFAULT_MODEL = "gemini-3.8-flash-tts"


def call_gemini_tts(api_key: str, model: str, text: str, voice_name: str, prompt_prefix: str, timeout: int = 45) -> Tuple[bytes, str]:
    """Call Gemini generateContent REST endpoint with AUDIO response modality."""
    url = f"{API_BASE}/{model}:generateContent"
    full_prompt = f"{prompt_prefix} {text}".strip()
    payload = {
        "contents": [
            {
                "parts": [
                    {"text": full_prompt}
                ]
            }
        ],
        "generationConfig": {
            "responseModalities": ["AUDIO"],
            "speechConfig": {
                "voiceConfig": {
                    "prebuiltVoiceConfig": {
                        "voiceName": voice_name
                    }
                }
            },
        },
    }
    body = json.dumps(payload).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=body,
        method="POST",
        headers={
            "Content-Type": "application/json",
            "x-goog-api-key": api_key,
        },
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            data = json.loads(resp.read().decode("utf-8"))
    except urllib.error.HTTPError as exc:
        err_body = exc.read().decode("utf-8", errors="replace")
        # Never echo request headers or API key
        raise RuntimeError(f"Gemini TTS HTTP {exc.code}: {err_body[:400]}") from None

    candidates = data.get("candidates") or []
    if not candidates:
        raise RuntimeError(f"Gemini TTS returned no candidates: {str(data)[:300]}")
    parts = (candidates[0].get("content") or {}).get("parts") or []
    for part in parts:
        inline = part.get("inlineData") or part.get("inline_data")
        if inline and inline.get("data"):
            mime = inline.get("mimeType") or inline.get("mime_type") or "audio/L16;rate=24000"
            return base64.b64decode(inline["data"]), mime

    raise RuntimeError("Gemini TTS response contained no inline audio data.")


def _parse_pcm_rate(mime: str) -> int:
    for token in mime.split(";"):
        token = token.strip().lower()
        if token.startswith("rate="):
            try:
                return int(token.split("=", 1)[1])
            except ValueError:
                pass
    return 24000


def convert_to_dry_wav(raw_bytes: bytes, mime: str, out_dry: Path) -> None:
    """Convert raw PCM/WAV/MP3 TTS bytes to 48 kHz 16-bit mono WAV normalized to -16 LUFS."""
    out_dry.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(delete=False, suffix=".bin") as tf:
        tf.write(raw_bytes)
        tmp_path = Path(tf.name)
    try:
        if "l16" in mime.lower() or "pcm" in mime.lower():
            rate = _parse_pcm_rate(mime)
            in_args = ["-f", "s16le", "-ar", str(rate), "-ac", "1", "-i", str(tmp_path)]
        else:
            in_args = ["-i", str(tmp_path)]

        cmd = [
            "ffmpeg", "-y", "-v", "error",
            *in_args,
            "-af", "highpass=f=90,loudnorm=I=-16:TP=-1.5:LRA=7",
            "-ar", "48000", "-ac", "1", "-c:a", "pcm_s16le",
            str(out_dry),
        ]
        subprocess.check_call(cmd)
    finally:
        tmp_path.unlink(missing_ok=True)


def apply_radio_filter(in_dry: Path, out_radio: Path) -> None:
    """Apply tactical combat radio filter: bandpass 320-3400 Hz, compression, soft grit, subtle static."""
    out_radio.parent.mkdir(parents=True, exist_ok=True)
    # Mix subtle pink/white bandlimited radio floor (-34 dB) with bandpass + gentle overdrive + PTT limit
    filt = (
        "[0:a]highpass=f=320,lowpass=f=3400,equalizer=f=1850:t=q:w=1.4:g=5,"
        "acompressor=threshold=-20dB:ratio=6:attack=3:release=60:makeup=5,"
        "asoftclip=type=tanh:param=1.8,volume=0.85[v];"
        "anoisesrc=color=pink:amplitude=0.018:r=48000,"
        "highpass=f=500,lowpass=f=3000[n];"
        "[v][n]amix=inputs=2:duration=first:dropout_transition=0:normalize=0,"
        "alimiter=limit=0.85[out]"
    )
    cmd = [
        "ffmpeg", "-y", "-v", "error",
        "-i", str(in_dry),
        "-filter_complex", filt,
        "-map", "[out]",
        "-ar", "48000", "-ac", "1", "-c:a", "pcm_s16le",
        str(out_radio),
    ]
    subprocess.check_call(cmd)


def main() -> int:
    script_dir = Path(__file__).resolve().parent
    parser = argparse.ArgumentParser(description="Generate WW3 faction voice barks via Gemini TTS + radio filter.")
    parser.add_argument("--barks", type=Path, default=script_dir / "barks.json")
    parser.add_argument("--out", type=Path, default=script_dir / "out" / "Voice")
    parser.add_argument("--model", type=str, default=None, help="Override TTS model (default from barks.json).")
    parser.add_argument("--faction", type=str, default=None, help="Optional faction filter (US or OPFOR).")
    parser.add_argument("--category", type=str, default=None, help="Optional category filter (e.g. Contact).")
    parser.add_argument("--limit", type=int, default=0, help="Max lines to generate (0 = all).")
    parser.add_argument("--resume", action="store_true", help="Skip lines whose dry+radio WAVs already exist.")
    parser.add_argument("--dry-run", action="store_true", help="Print planned outputs without calling API.")
    args = parser.parse_args()

    with args.barks.open("r", encoding="utf-8") as f:
        cfg: Dict = json.load(f)

    model = args.model or cfg.get("tts_model") or DEFAULT_MODEL
    factions: Dict = cfg.get("factions", {})

    plan = []
    for fac_key, fac_cfg in factions.items():
        if args.faction and fac_key.upper() != args.faction.upper():
            continue
        for line in fac_cfg.get("lines", []):
            if args.category and line.get("category", "").lower() != args.category.lower():
                continue
            plan.append((fac_key, fac_cfg, line))
            if args.limit > 0 and len(plan) >= args.limit:
                break
        if args.limit > 0 and len(plan) >= args.limit:
            break

    if args.dry_run:
        print(f"[gen_barks] DRY RUN model={model} planned={len(plan)} out={args.out}")
        for fac_key, fac_cfg, line in plan:
            cat = line["category"]
            lid = line["id"]
            print(f"  {fac_key}/{cat}/{lid}_{{dry,radio}}.wav  voice={fac_cfg.get('default_voice')}  text={line['text']!r}")
        return 0

    api_key = os.environ.get("GEMINI_API_KEY", "").strip()
    if not api_key:
        print("ERROR: GEMINI_API_KEY environment variable is not set. Aborting without making API calls.", file=sys.stderr)
        return 1

    generated = 0
    skipped = 0
    for fac_key, fac_cfg, line in plan:
        cat = line["category"]
        lid = line["id"]
        dry_wav = args.out / fac_key / cat / f"{lid}_dry.wav"
        radio_wav = args.out / fac_key / cat / f"{lid}_radio.wav"
        if args.resume and dry_wav.exists() and radio_wav.exists():
            skipped += 1
            continue

        voice = fac_cfg.get("default_voice", "Orus")
        direction = line.get("voice_direction", "")
        style = f"{fac_cfg.get('style_prefix', '')} ({direction})".strip()
        print(f"[gen_barks] Generating {fac_key}/{cat}/{lid} ...")
        raw, mime = call_gemini_tts(api_key, model, line["text"], voice, style)
        convert_to_dry_wav(raw, mime, dry_wav)
        apply_radio_filter(dry_wav, radio_wav)
        generated += 1

    print(f"[gen_barks] DONE: generated={generated} skipped={skipped} out={args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
