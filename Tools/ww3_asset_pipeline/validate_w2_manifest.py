#!/usr/bin/env python3
"""Validate Content/Data/ww3_spec_manifest.json against Wave 2 22-nation rules."""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path
from typing import Any

PLAYABLE_22: list[str] = [
    "IR", "RS", "DW", "RV", "OB", "US", "GB", "FR", "DE", "IL", "UA",
    "RU", "CN", "KP", "IN", "JP", "KR", "PK", "SA", "AE", "TR", "EG",
]

CLERIC_FACTIONS: set[str] = {"IR", "RS", "DW", "RV"}
SAKA_FACTIONS: set[str] = {"EG"}
COMMISSAR_FACTIONS: set[str] = {"RU", "CN", "KP"}

KR_FORBIDDEN_PATTERNS: tuple[re.Pattern[str], ...] = (
    re.compile(r"\bJP\b"),
    re.compile(r"JP_"),
    re.compile(r"Keiretsu", re.IGNORECASE),
    re.compile(r"JGSDF", re.IGNORECASE),
    re.compile(r"Type\s*10\b", re.IGNORECASE),
)

OB_FORBIDDEN_PATTERNS: tuple[re.Pattern[str], ...] = (
    re.compile(r"\bRS\b"),
    re.compile(r"\brs[1-9]\b", re.IGNORECASE),
    re.compile(r"Bint\s+Jbeil", re.IGNORECASE),
    re.compile(r"Bekaa", re.IGNORECASE),
    re.compile(r"Radwan", re.IGNORECASE),
    re.compile(r"RS_leader", re.IGNORECASE),
    re.compile(r"Labbayk\s+Ya\s+Hussein", re.IGNORECASE),
)

MOJIBAKE_PATTERNS: tuple[str, ...] = ("Ã", "â€")


def scan_mojibake(obj: Any, path: str = "$") -> list[str]:
    """Return paths of any string containing UTF-8 mojibake sequences."""
    hits: list[str] = []
    if isinstance(obj, str):
        for marker in MOJIBAKE_PATTERNS:
            if marker in obj:
                hits.append(f"{path}: {obj!r}")
                break
    elif isinstance(obj, list):
        for idx, item in enumerate(obj):
            hits.extend(scan_mojibake(item, f"{path}[{idx}]"))
    elif isinstance(obj, dict):
        for key, val in obj.items():
            hits.extend(scan_mojibake(val, f"{path}.{key}"))
    return hits


def validate_manifest(data: dict[str, Any]) -> list[str]:
    """Validate manifest structure and return a list of error strings."""
    errors: list[str] = []

    factions = data.get("factions")
    if not isinstance(factions, list):
        return ["Top-level 'factions' must be a list."]

    keys = [fac.get("key") for fac in factions if isinstance(fac, dict)]
    if "EU" in keys:
        errors.append("Forbidden faction 'EU' is still present in 'factions'.")
    if len(keys) != 22 or set(keys) != set(PLAYABLE_22):
        missing = sorted(set(PLAYABLE_22) - set(keys))
        extra = sorted(set(keys) - set(PLAYABLE_22))
        errors.append(f"Faction set mismatch (count={len(keys)}): missing={missing}, extra={extra}.")

    for fac in factions:
        if not isinstance(fac, dict):
            errors.append("Non-dict entry found in 'factions'.")
            continue
        code = str(fac.get("key", "<unknown>"))

        if code == "KR":
            kr_blob = json.dumps(fac, ensure_ascii=False)
            for pattern in KR_FORBIDDEN_PATTERNS:
                if pattern.search(kr_blob):
                    errors.append(f"KR contains forbidden JP clone pattern: {pattern.pattern}")

        if code == "OB":
            ob_blob = json.dumps(fac, ensure_ascii=False)
            for pattern in OB_FORBIDDEN_PATTERNS:
                if pattern.search(ob_blob):
                    errors.append(f"OB contains forbidden RS clone pattern: {pattern.pattern}")

        for u in fac.get("units", []):
            ukey = u.get("key")
            uname = str(u.get("name") or "")
            tier = u.get("tech_tier")
            if ukey == "cleric" and code not in CLERIC_FACTIONS:
                errors.append(f"Faction {code} illegally contains 'cleric'.")
            if ukey == "saka" and code not in SAKA_FACTIONS:
                errors.append(f"Faction {code} illegally contains 'saka'.")
            if ukey == "commissar" and code not in COMMISSAR_FACTIONS:
                errors.append(f"Faction {code} illegally contains 'commissar'.")
            if ukey == "atgm" and "MILAN Anti-Tank Carrier" in uname:
                errors.append(f"Faction {code} has uncleaned MILAN ATGM leak: {uname!r}")
            if isinstance(tier, bool) or tier not in (1, 2, 3):
                errors.append(f"Faction {code} unit {ukey!r} has invalid tech_tier={tier!r}.")

        for b in fac.get("buildings", []):
            bkey = b.get("key")
            tier = b.get("tech_tier")
            if isinstance(tier, bool) or tier not in (1, 2, 3):
                errors.append(f"Faction {code} building {bkey!r} has invalid tech_tier={tier!r}.")

    mojibake_hits = scan_mojibake(data)
    for hit in mojibake_hits[:20]:
        errors.append(f"UTF-8 mojibake detected at {hit}")
    if len(mojibake_hits) > 20:
        errors.append(f"...and {len(mojibake_hits) - 20} more mojibake hits.")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate ww3_spec_manifest.json for Wave 2.")
    parser.add_argument("--manifest", required=True, help="Path to Content/Data/ww3_spec_manifest.json")
    args = parser.parse_args()

    manifest_path = Path(args.manifest).resolve()
    with manifest_path.open("r", encoding="utf-8") as handle:
        data = json.load(handle)

    errors = validate_manifest(data)
    if errors:
        for err in errors:
            print(f"[FAIL] {err}")
        return 1

    print(f"[PASS] Validated 22 canonical nations, tech tiers, unit isolation, and clean UTF-8: {manifest_path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
