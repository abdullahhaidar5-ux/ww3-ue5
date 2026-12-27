# WW3 Spec Extraction Pipeline (`Tools/spec`)

This directory contains the P0 single-source-of-truth extraction and verification pipeline that converts the live JavaScript reference game (`abdullahhaidar5-ux/ww3`, branch `main`, sparse-cloned at `C:\WW3_Build\_Spec\ww3`) into fully resolved JSON tables under `C:\WW3_Build\Content\Data\Spec\`.

## How It Works

The live web game patches its data tables at runtime across multiple modules (`src/01-data.js` → `src/01c`–`01i-*.js` → `src/03k-factionmech.js`, etc.). Rather than hand-parsing JS syntax, `extract_spec.mjs`:

1. Loads all `src/01*.js`, `src/02*.js`, core `src/03*.js` simulation/mechanic modules, and `src/06z-keys.js` in exact build order inside an isolated Node `vm` context with minimal browser stubs (`window`, `document`, `localStorage`, `navigator`, `performance`).
2. Clears the module stat caches (`SC2`, `sc`, `_ROSTER_C`, `_ALLU_C`) after `03k-factionmech.js` (`FMECH`) is loaded so every runtime patch is applied.
3. Calls the game's own live functions (`stats()`, `bstats()`, `allUnits()`, `roster()`, `powInfo()`, `upgList()`, `bldAllowed()`, `matchUp()`, `ammoCap()`, `hasAmmo()`, `pwNeed()`) to emit resolved tables with zero hand-transcription.
4. Pins `{ sourceRepo, commit, extractedAt, sourceFiles }` in the `header` object of every generated JSON file.

## Re-Running After Upstream Updates

Run from `C:\WW3_Build` in **Windows PowerShell 5.1** (use `;` instead of `&&`):

```powershell
git -C C:\WW3_Build\_Spec\ww3 pull
node C:\WW3_Build\Tools\spec\extract_spec.mjs
if ($LASTEXITCODE -eq 0) { node C:\WW3_Build\Tools\spec\check_spec.mjs }
```

Prerequisites:
- **Node.js** (tested on Node v26; uses only built-in `node:fs`, `node:path`, `node:vm`, `node:child_process`). Python is **not** required.
- `_Spec/ww3` sparse-cloned with `/src` (and optionally `/orch/build.py` to inspect module concatenation order).

## Generated Files (`Content/Data/Spec/`)

| File | Contents |
|---|---|
| `nations.json` | All 22 `PLAYABLE` nations: blocs, morale styles, doctrines, commanders (`LDR_NAME`/`LDS`/`LD_TIPS`), signatures (`ASYM_FACTIONS`), special/hero units, superweapon/uplink names, econ/generator/SAM/coast names, faction-only buildings, HQ stances, artillery special rounds, vehicle retrofits. |
| `units.json` | All 22 nation rosters (`681` nation-unit entries + `55` raw `BASE` templates + `VS` weapon-vs-armor matrix + `MOVE` table). Each unit records **both** `raw` (merged pre-multiplier), `resolved` (exact float `stats()` + Battle `prodTime`), and `display` (rounded values matching the in-game Encyclopedia `src/08f-encyclopedia.js:106-112`), plus weapons, ammo caps, prerequisites/rank gates, traits, and computed counters. |
| `buildings.json` | `STRUCT` base definitions (`17` structures, pre- and post-`BSC=1.15` footprints, `BH` heights, `POWER` make/use) plus per-nation `encyclopedia` (`G=null`) and `battle` (`G={battle:true}`) resolved building stats (capturing Battle `$5,000` `uplink`, `0.6x` `SHIA5` fortification discount, and `RV` Hidden Firing Post). |
| `economy.json` | Battle starting funds (`$1,200`), HQ stipend (`+$120/10s`), starting FOB (`0/40` power), classic Supply Truck haul values (`160` / bloc carriers), `ECON_TERR` territorial nodes & town tiers & upkeep, Oil Derrick & `TB` tactical map buildings, `econ` building + `ECON_RATE`, `POWER` table, superweapon charge/cost, and dozer logistics costs. |
| `powers.json` | General Rank XP thresholds (`RANKS`), 9 active General's Powers (`POW_KEEP` + per-nation `powInfo` & `POWLV`), Momentum Surge (`MOM_MAX=100`, `20s`, `+12%`), Asymmetric Tech Ladder (`T1 -> T2 fork -> T3 Total War`), 3-rank BP Doctrine tracks, Bloc & Nation upgrades, Field Refits (`$120`/`$250`), Stances, Orders, and 22-nation Leader/Hero abilities. |
| `rules.json` | Combat modifiers (directional armor `0.8/1.2/1.6`, cover `-35%`, suppression, morale/rout per style, veterancy `[1, 1.2, 1.35, 1.5]`, vehicle criticals & bailout, splash friendly fire `0.5`), unit caps (`POP_CAP=Infinity` in JS + UE5 `500/300` target), ammo & supply line rules, weather/TOD, 4 AI difficulties × 6 personalities, 40 Battle / 23 Test Range maps, `KEYTAB` controls, and Test Range sandbox rules/panel spec. |

## Verification (`check_spec.mjs`)

`node Tools/spec/check_spec.mjs` verifies:
- JSON validity and `header` completeness across all 6 files
- Exact `22` playable nation count and finite non-zero stats across every nation roster
- All live-observed US unit stats (Marine Squad, Javelin Team, Stryker ICV, M1 Abrams, M109 Paladin, AH-64 Apache, F-35A Lightning, Arleigh Burke Destroyer, M1A3 Dreadnought)
- Economy, power (`0/40` start, `+30` plant, `+$120/10s`, `$1,200` start), US building costs/HP/power (both Encyclopedia `$2,500` and Battle `$5,000` Tomahawk Launch Center)
- Directional armor (`1.2x` side / `1.6x` rear), cover (`0.65x`), Momentum, Asym Tech, Zealous never-rout, and Test Range sandbox rules.

Exits with code `0` on full pass or `1` if any check fails.

## Troubleshooting

- **New upstream `src/01*.js` or `src/02*.js` file added:** automatically discovered by filename prefix in `collectModulesToLoad()`.
- **New upstream `src/03*.js` file that patches tables:** add its filename to `simMods` in `Tools/spec/extract_spec.mjs` and re-run.
- **If a module ever fails to load in VM:** `extract_spec.mjs` prints the exact failing filename and error message and exits non-zero so no partial/stale JSON is written silently.
