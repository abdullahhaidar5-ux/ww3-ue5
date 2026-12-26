# WW3 UE 5.8 Grand Revamp — Orchestrator Session Handoff

**Last Updated:** 2026-12-25 21:55  
**Active Phase:** **`WAVE 5 (W5-FactionIdentityVAT) CERTIFIED GREEN -> EXECUTING FINAL WAVE 6 (W6-CommonUIParityShip)`**  
**Git Branch:** `master` (bootable, compiled, visually & deterministically verified)  

---

## 1. Certified Waves Summary
- **Wave 1 (`W1-CoreSim`, `e10ec3b`):** `WW3RTSAudio` extraction, 6-phase chunked Mass ECS, 64-slot FlowCache (`98.0%`), GPU FoW shader rebuild, GC-rooted HUD/textures, 0 `LogUIActionRouter` errors, 51–65 FPS live combat.
- **Wave 2 (`W2-TownEconTechPerks`, `f542e54`):** 6 symmetric 3-tier Territorial Towns (`T1 $16/s → T2 $30/s → T3 $48/s`), strict sequential Tech Tier `1→2→3` gating, 12 asymmetric Commander Perks spending `GeneralPoints`, canonical 22-nation `ww3_spec_manifest.json`.
- **Wave 3 (`W3-ZeroHourMicro`, `5564a5c`):** Unified `UWW3CommandRouterSubsystem` (0..9 Control Groups, `Tab` subgroup cycling, `ZeroHourClassic`/`ModernWASD`, 8-slot waypoints, `A`/`F`-Move, `ForceFireGround`, Mass↔Entity cross-combat), physical ballistic off-map strikes (0 Frame-0 damage), 18/18 Blender-split hull/turret Nanite assets.
- **Wave 4 (`W4-RealismVFXTerrain`, `699577f`):** CoH metric proportions (`FWW3ScaleTable`), 7/7 real `UNiagaraSystem` assets + 4 military sprite materials (`M_WW3_NiagaraFireball`, `Smoke`, `Dust`, `Tracer`), Fulda Gap & Salang Pass DEM/OSM terrain meshes + 1024×1024 minimaps + 2K asphalt/ocean wave normals, bounded Histogram lighting (`SkyLight real_time_capture=true`).
- **Wave 5 (`W5-FactionIdentityVAT`, CERTIFIED GREEN):**
  - **60/60 zero-overlap bloc buildings** across 4 architectural blocs (`West`, `East`, `Axis`, `Pac` × 15 building keys) with weathered 2K PBR MaterialInstances (`Content/Materials/Blocs/MI_WW3_*`).
  - **3/3 distinct Territorial Town Hub meshes** (`SM_WW3_Town_T1_Outpost`, `T2_Logistics`, `T3_RegionalHub`), **5/5 distinct Infantry Role Silhouettes** (`Rifleman`, `ATGM`, `Sniper`, `Engineer`, `Commander`), **6/6 realistic unit replacements**, **4/4 3D multi-branch theater trees**.
  - **Real GPU Vertex Animation Texture (VAT):** 442-vert `SM_WW3_MassSoldier_VAT` (3-tier LODs) + linear `T_WW3_Soldier_VAT_Pos` (442×32, 4 states × 8 frames) + `M_WW3_Soldier_VAT` WPO shader driven by `PerInstanceCustomData[1]` in `UWW3MassBattleSubsystem` (zero CPU `SetStaticMesh()` pose thrashing).
  - **0 `/Game/ImportedFromBrowser/Models/` references** remaining in `Content/Data/ww3_spec_manifest.json` or runtime C++.
  - **Verification:** `validate_w5_uniqueness.py --check-uassets` **`PASS`** (`81/81` `.uasset`s); `WW3_Wave5Verify.json` **`PASS`**; 500v500 soak **`3.2613 ms`** avg (bit-identical `5313631954594856998`); live DX12 visual audit verified weathered military PBR buildings, Town Hub, and distinct infantry silhouettes.

---

## 2. Executing Final Wave 6: `W6-CommonUIParityShip`
1. Freeze `W6-000` contracts: `UWW3RootMenuLayout` (true shallow CommonUI `UCommonActivatableWidgetStack` `MenuStack` + `ModalStack`, `UWW3CommonButton`, `CommonUIInputData` `DefaultBackAction`), `UWW3HUDLayoutWidget` (DPI-scaled UMG tactical HUD anchored at `1920×1080` reference with zero overlapping panels, `depot` + `shipyard` + power `⚡N` badges + clickable `ProdQueueStrip` w/ RMB cancel/refund + 4-tab `EndScreen` + 7-step Tutorial including Step 5 `sup`/L), native audio (retiring overlapping `SWebBrowser` YouTube overlay), and `-WW3VerifyWave6`.
2. Relocate 22 portraits to `/Game/UI/Portraits/`, relocate VO sheets to `/Game/Audio/VO/`, remove ALL `/Game/ImportedFromBrowser/` entries from `Config/DefaultGame.ini`, move 1.70 GB `Content/ImportedFromBrowser/` out of `Content/` into `_Archive/ImportedFromBrowser/`, relocate `L_AuditStage.umap` out of cooked maps, archive dead root `.py` scripts to `_Archive/legacy_scripts/`.
3. Execute `build_ww3.ps1 -Config Shipping -FullCook` (`RunUAT BuildCookRun` exit `0`, 0 `ImportedFromBrowser` in cook manifest, Desktop `WW3.lnk` updated), run live Win64 Shipping boot-to-`L_MainMenu` + multi-res gameplay visual QA, update `AUDIT_REPORT.md` final post-revamp scorecard, commit cleanly on `master`, and complete `/goal`.
