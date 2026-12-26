# WW3 UE 5.8 Grand Revamp — Orchestrator Session Handoff

**Last Updated:** 2026-12-25 19:52  
**Active Phase:** **`WAVE 1 (W1-CoreSim) CERTIFIED GREEN -> READY FOR WAVE 2 (W2-TownEconTechPerks)`**  
**Git Branch:** `master` (bootable, compiled, visually & deterministically verified)  

---

## 1. Wave 1 (`W1-CoreSim`) Certified Results
- **Parallel Execution Integrity:** 4 isolated sparse-checkout Git worktrees (`wave1/lane-{sim,gameplay,ui,tools}`, `Content/` excluded), **62 files changed**, **0 overlap conflicts**, **0 content violations**, **0 merge conflicts**.
- **UBT Build (`WW3Editor Win64 Development`):** **58/58 actions PASS, 0 errors** on first compile across all 5 modules (`WW3RTSCore`, `WW3RTSAudio`, `WW3RTSUnits`, `WW3RTSUI`, `WW3`).
- **1,000-Unit Live `PathSys=ENABLED` Soak (`Saved/Logs/WW3_StressTest500.json`):**
  - `total_units=1000`, `ticks=120`, `PathSys=ENABLED`, **`FlowCacheHitRate=98.0%`** (`112,899` hits, `2,240` budgeted deferrals)
  - **`avg_tick_ms=3.0113 ms`** (`under_4ms_budget=true`), **bit-identical 2-run FNV-1a checksum** (`3537892860717240368 == 3537892860717240368`).
- **Live DX12 Playtest (`Saved/Logs/W1_LivePlaytest.log` + Screenshots `01..08`):**
  - **Combat FPS recovered from `0.94 FPS` -> `51–65 FPS`** (mid-battle `FlushAsyncLoading` missile stall eliminated via `PrewarmCoreAssets()`).
  - **`0` `LogUIActionRouter` errors**, **`0` crashes**, **`0` errors logged**.
  - **Visual Verification PASS:** GPU Fog of War shroud active, building flags tinted Iran faction green (no longer solid black), opening Karrar MBT + `m_msta` spawn interpenetration eliminated, crisp sharpening (`r.Tonemapper.Sharpen=0.35`). *(Note: 1 static vertical dark prop remains in background of `WW3_Main` north-west of base; flagged for Wave 4 world-dressing).*

---

## 2. Locked Policies & Toolchain
- **Subagent Model Tiering (User-Locked for Wave 2+):**
  - Complex architectural lanes (`lane-sim`, `lane-gameplay`, ECS/AI/rendering): **`Gemini Neon (High)`**
  - Mechanical / routine lanes (`lane-tools`, config, JSON, scripts, boilerplate UI): **`flash`**
- **Approved Asset Pipeline (Path 2 — Hybrid):**
  - **Blender 5.3.1** verified at `C:\Program Files\Blender Foundation\Blender 5.3\blender.exe` + scaffolded `Tools/ww3_asset_pipeline/blender_refine_asset.py`.
  - Free local backbone (Blender `bpy` + Mixamo→VAT + DEM/OSM→`ALandscape`/PCG + Poly Haven/Fab Megascans + GPU Niagara) + Targeted Tripo/Meshy API silhouettes in Wave 5.

---

## 3. Next Wave Ready: `W2-TownEconTechPerks`
1. Freeze Wave 2 contracts in `CONTRACTS.md`: `UWW3TownEconomySubsystem`, `AWW3TownSectorActor` (Tier 1 Outpost → Tier 2 Garrison Town → Tier 3 Regional Hub), `UWW3TechAndPerkSubsystem` (strict sequential 3-step tech tree + `UWW3CommanderPerkEffect` asymmetric perks spending `GeneralPoints`), and canonical 22-nation schema (`PLAYABLE` allow-list dropping leaked `EU`, fixing cloned `OB`/`KR`, stripping cross-faction `Ayatollah`/`Sa'ka`/`commissar` leaks, deleting duplicate `Content/ww3_spec_manifest.json`).
2. Re-base `C:\WW3_Worktrees\lane-{sim,gameplay,ui,tools}` on the Wave 1 green commit SHA and fan out Wave 2 using `Gemini Neon (High)` for complex lanes and `flash` for mechanical lanes.
