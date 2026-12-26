# WW3 (UE 5.8) — Strangler-Fig Wave-Based Revamp Plan

**Architecture Principle:** *Audit First, Rewrite Never From Scratch.* Every wave replaces one vertical slice behind frozen C++ contracts (`CONTRACTS.md`), validates via automated UBT + headless UE 5.8 + live DX12 gates, and merges back cleanly so `master` remains **bootable, compilable, and playable after every single wave**.

---

## 1. Execution Topology & Safety Invariants

| Lane | Location / Mode | Allowed File Types | Concurrency |
|---|---|---|---|
| `lane-sim` | `C:\WW3_Worktrees\lane-sim` (Git worktree) | `.h`, `.cpp`, `.cs`, `.ini`, `.json` | Up to 4 code lanes in parallel |
| `lane-gameplay` | `C:\WW3_Worktrees\lane-gameplay` (Git worktree) | `.h`, `.cpp`, `.cs`, `.ini`, `.json` | Up to 4 code lanes in parallel |
| `lane-ui` | `C:\WW3_Worktrees\lane-ui` (Git worktree) | `.h`, `.cpp`, `.cs`, `.ini`, `.json` | Up to 4 code lanes in parallel |
| `lane-tools` | `C:\WW3_Worktrees\lane-tools` (Git worktree) | `.ps1`, `.py`, `.cs`, `.ini`, `.json`, `.md`, `.gitignore`, `.gitattributes` | Up to 4 code lanes in parallel |
| `lane-content` | `C:\WW3_Build` (Main checkout ONLY) | `.uasset`, `.umap`, Materials, Niagara, Meshes, Maps, UBT + `UnrealEditor-Cmd.exe` | **STRICT 1x FIFO SERIALIZED** |

**Non-Negotiable Operational Rules:**
1. **Zero-Overlap Ownership:** Every task in `TASK_DAG.json` declares mutually disjoint `owned_paths` globs.
2. **No Live Coding / No Concurrent UE Processes:** Close all `UnrealEditor*` / `WW3*` binaries before running UBT; invoke `UnrealEditor-Cmd.exe -ExecutePythonScript` only after UBT exits `0`.
3. **Git LFS Worktree Protocol (`P0-TOOL-02`):** Because sandboxed shells crash MSYS2 `sh.exe` (`0xC0000022`) on Git LFS filters/hooks, code worktrees under `C:\WW3_Worktrees\` operate strictly as **C++/Config/Script worktrees** (zero `.uasset`/`.umap` edits), while LFS commits, worktree creation, and `lane-content` Editor passes execute cleanly against `C:\WW3_Build`.
4. **3-Strike Escalation:** Any task reaching `strike_count == 3` halts its dependent DAG nodes and escalates for contract revision rather than churning blind retries.

---

## 2. Ordered Wave Roadmap (Waves 0–6)

### Wave 0 — Baseline Snapshot, Emergency Stability Triage & Repo Hygiene (`W0-Baseline`)
**Goal:** Establish a clean, fast, worktree-ready `master` baseline; cure the active `0.94 FPS` combat regression and RenderThread crash; purge `1.70 GB` of raw browser bloat from `Content/`; establish clean build/cook tooling.

- **Audit Defects Closed:**
  - **P0:** `P0-TOOL-01`, `P0-TOOL-02`, `P0-TOOL-03`, `P0-TOOL-04`, `P0-TOOL-05`
  - **P1:** `P1-TOOL-01`, `P1-TOOL-02`, `P1-TOOL-03`, `P1-TOOL-04`, `P1-TOOL-05`, `P1-TOOL-06`, `P1-TOOL-07`, `P1-SIM-02` (GC fix part), `P1-VIS-01` (black plank / overlap triage)
  - **P2:** `P2-TOOL-01`, `P2-TOOL-02`, `P2-TOOL-03`, `P2-TOOL-05`, `P2-GAME-03`, `P2-VIS-03`
- **Key Deliverables:**
  1. Snapshot all 180 validated Pass 1–3 dirty files onto a clean checkpoint commit (`W0-001`) + fix `.gitignore` (`/Windows/`, `/Logs/`, `/Packaged/`) and `.gitattributes` EOL rules so `Build/Windows/Application.ico` is tracked and `C:\WW3_Worktrees\` can be provisioned cleanly.
  2. Profile & cure the **0.94 FPS combat regression** (`WW3_Pass3_Playtest.log`): eliminate mid-battle synchronous `FlushAsyncLoading` (`missile.missile` & asset preloading), eliminate per-frame raycast/MID/SpawnActor spikes introduced in Pass 1–3, and fix the `CanvasRenderThreadScope` `0x000000010000002f` GC/lifetime crash in `WW3HUD` / `WW3MinimapRenderer` + `FBuiltinDeck::Comp` GC rooting in `WW3AudioSubsystem`.
  3. Fix `LogUIActionRouter` error on boot (`WW3CommonMenuWidget.cpp:65`), remove hardcoded `C:\WW3_Build` paths from `build_ww3.ps1`, `quick_play.ps1`, `WW3GameMode.cpp:172`, `WW3MainMenuGameMode.cpp:59`, and clean `DefaultEngine.ini` deprecated CVars + dead Android block.
  4. Migrate the 4 remaining referenced fallback assets out of `Content/ImportedFromBrowser/` (`sol_*_pose` textures, 22 portraits, `m_humvee`/`m_t72`, `menu_world`) into `/Game/Assets/` & `/Game/UI/`, remove `DefaultGame.ini:5-6`, and purge `Content/ImportedFromBrowser/` (reclaiming **1.70 GB** & **2,880 cooked pak entries**) + duplicate `Content/ww3_spec_manifest.json` + dead `Content/Assets/Upgraded/` + stale `Windows/` + dead C++ prototype files (`WW3RTSUnit.*`, `WW3RTSCore.*`, unused `Build.cs`/`.uproject` modules).
  5. Fix `build_ww3.ps1` (`-nodebuginfo`, clean archive, explicit `MapsToCook`, move `L_AuditStage.umap` to `/Game/Developers/`, stop smoke-test process cleanly) and verify `M_WW3_GPU_FogOfWar_PP` compiles cleanly on PCD3D_SM5/SM6.
- **Wave 0 Exit Gate:**
  - `git status` clean on `master`; `C:\WW3_Worktrees\{lane-sim,lane-gameplay,lane-ui,lane-tools}` provisioned.
  - UBT Development + Shipping build exits `0` with `0` errors.
  - Live DX12 playtest recovers **`>= 45 FPS`** in combat (up from `0.94 FPS`), **`0` crashes**, **`0` `LogUIActionRouter` errors**, **`0` `M_WW3_GPU_FogOfWar_PP` cook failures**, **`0` `ImportedFromBrowser` entries** in cook manifest.

---

### Wave 1 — Unified Mass Entity ECS, Fixed-Point Determinism & Core Sim (`W1-CoreSim`)
**Goal:** Eliminate the Actor-vs-Mass split-brain and fake ECS; deliver a true, deterministic, zero-GC, 20Hz fixed-step 1,000-unit (500v500) Mass Entity simulation with dynamic map bounds, budgeted macro flow fields, and real combat soaking.

- **Audit Defects Closed:**
  - **P0:** `P0-SIM-01`, `P0-SIM-02`, `P0-SIM-03`, `P0-SIM-04`, `P0-SIM-05`, `P0-GAME-01`, `P0-GAME-02`
  - **P1:** `P1-SIM-01`, `P1-SIM-02` (module split), `P1-SIM-03`, `P1-SIM-04`, `P1-SIM-05`, `P1-SIM-06`, `P1-GAME-03`, `P1-GAME-04`, `P1-VIS-06`
  - **P2:** `P2-SIM-01`, `P2-SIM-02`, `P2-SIM-03`, `P2-SIM-04`, `P2-GAME-01`, `P2-GAME-02`
- **Key Deliverables:**
  1. **Module Boundary Split (`lane-sim` + `lane-tools`):** Extract `UWW3AudioSubsystem` & `WW3SoundtrackBridge` into new `WW3RTSAudio` runtime module so `WW3RTSCore` has **zero** `Slate`, `WebBrowser`, `HTTPServer`, `RenderCore`, or `RHI` dependencies. Disable/prune auto-spawning `UTactixWorldSubsystem` (`TactixUE`/`TactixDebug`).
  2. **Canonical `FWW3MapBounds` & Fixed-Point `FWW3SimMath` (`lane-sim`):** Replace all 5 conflicting hardcoded world bounds and all hardcoded Straits of Thunder bridge/river formulas with data-driven `FWW3MapBounds` + `FWW3BridgeCorridor[]`. Activate millimeter/milliradian `FWW3FixedVec2` + LUT trig + deterministic `FWW3DeterministicRng` across ALL sim logic (zero `FMath::FRand()` in sim).
  3. **True Chunk-Based Mass Processor Pipeline (`lane-sim`):** Delete dead `UWW3MassSimProcessor`; implement deterministic two-phase `FMassEntityQuery::ForEachEntityChunk` processors (`Command -> SpatialIndex -> TargetAndFire -> DoubleBufferedDamageAndMorale -> MovementAndSteering -> DeferredDestroy`) driven by `UWW3LockstepSubsystem` (`IWW3SimTickable`, 20Hz fixed-step, multi-peer `(Tick, PlayerId, Seq)` buffer, complete FNV-1a checksum). Fix dugout soft-lock, MLRS `4500 UU` scan cap, inverted cover normal sign (`-Normal`), unified armor/suppression tables, and multi-team FoW (no file-scope statics).
  4. **Strangler-Fig Actor Retirement & Unified Spatial Grid (`lane-gameplay`):** Migrate ALL mobile units into Mass ECS; convert buildings/towns to **non-ticking (`bCanEverTick = false`)** proxy actors registered in the unified `FWW3SpatialHashGrid` via `FWW3BuildingProxyFragment`. Replace ticking `AWW3ProjectileActor`/`AWW3FXActor`/`AWW3DebrisActor` with `UWW3BallisticsSubsystem` (fixed-step ballistic array emitting batched VFX events, zero per-shot `SpawnActor`/`UPointLightComponent`).
  5. **Budgeted Macro Flow Fields & Zero-Spike Pathing (`lane-sim`):** Replace 14-slot wall-clock LRU with 64-slot tick-counter LRU, 4×4 macro goal bucketing, **max 2 flow-field rebuilds/tick budget**, dirty-region invalidation (no `FlowCache.Reset()`), crater stamp/clear wiring, cached subsystem pointer in A* (killing 96,000 `GetSubsystem` calls), and offline/baked NavGrid serialization (eliminating 51,200 startup raycasts).
  6. **Real Tiered 3D LODs & GPU Custom Data (`lane-sim` + `lane-content`):** Distance-sorted `LOD0Budget`, fixed 1-based `SetForcedLodModel(1/2/3)`, true geometric LOD0/LOD1/LOD2 meshes, and populated `NumCustomDataFloats = 4` (`TeamId, AnimPhase, MuzzleFlash, HP01`) + FoW visibility culling of enemy Mass instances.
- **Wave 1 Exit Gate:**
  - **Upgraded 500v500 Live-Combat Soak Test (`WW3_StressTest500_Live.json`):** 1,000 units with **real pathing + bridge funneling + real combat + real deaths (>200 kills) + real territory + ISM updates** completes 600 ticks at **`avg_tick_ms <= 3.5 ms`**, **`max_tick_ms <= 8.0 ms`**, **zero-GC allocations in sim loop**, and **bit-identical checksum across two back-to-back replay runs**.
  - **0 mobile `AActor` ticks** active in `WW3_Main`; enemy Mass units cleanly hidden in Fog of War; Mass units engage buildings, capture territory, and trigger victory.

---

### Wave 2 — Generals Zero Hour Micro Feel, 3-Tier Territorial Town Economy & Enforced Progression (`W2-GameplayEcon`)
**Goal:** Nail *C&C Generals Zero Hour* unit control & micro crispness, replace the legacy cash/oil/supply-truck economy with the **3-tier territorial town-development economy**, enforce **3-step tech trees**, and replace Potemkin commander perks/powers with real asymmetric mechanics + competent Skirmish AI.

- **Audit Defects Closed:**
  - **P0:** `P0-GAME-03`, `P0-ECON-01`, `P0-ECON-02`
  - **P1:** `P1-GAME-01`, `P1-GAME-02`, `P1-ECON-01`, `P1-ECON-02`
  - **P2:** `P2-ECON-01`
- **Key Deliverables:**
  1. **Zero-Latency C&C Generals Micro & Pure EnhancedInput (`lane-gameplay`):**
     - Replace 45+ legacy `BindKey` calls & `Tick()` polling with `UWW3RTSInputConfig` (`UInputMappingContext`), wiring `MouseScheme` (Right-Click vs Classic Left-Click).
     - Issue orders immediately on `OnRightPressed` (zero 80–150ms mouse-up lag); support **Waypoint Queuing (`Shift+RMB` ring buffer in `FWW3OrderQueueFragment`)**, **`A`+LMB Attack-Move**, **Force-Fire (`Ctrl+Click`)**, **Reverse-Move**, **Patrol**, **Scatter**, **Stop**, **Guard**, **Dig-In/Vacate**.
     - Unified `FWW3SelectionSet` (`TArray<FWW3EntityId>` for Mass + Buildings): single-click spatial pick, marquee, double-click select-type, `Shift+Click` toggle add/remove, **Control Groups `0..9`** (`Ctrl` set, `Shift` append, double-tap center — NEVER hijacked by production/build slots), **`Tab` subgroup cycling**.
     - Crisp Generals-bar vehicle locomotion: remove 0.42s quadratic diesel throttle lag & 55° neutral-steer deadzone; achieve `<150ms` dodge/kite reaction and shared flow-field group moves.
  2. **3-Tier Territorial Town-Development Economy (`lane-gameplay` + `lane-content`):**
     - Delete legacy Oil Derricks, Quarries, Mines, fake passive Supply Trucks (`harv` oscillating to empty coords), and invisible non-physical `BlocEconBuilt` counter.
     - Implement `UWW3TownEconomySubsystem` + non-ticking `AWW3TownActor` sectors across every map:
       - **Tier 1 (Outpost / Hamlet):** Capturable by infantry/armor; base territorial requisition + forward supply radius.
       - **Tier 2 (Logistics Town):** Upgradable with Funds + timed construction; swaps/expands town compound meshes, increases requisition/manpower, enables field repair/resupply & 2 garrison/defense hardpoints.
       - **Tier 3 (Fortified Strategic City):** High-yield strategic hub unlocking regional radar/fortification hardpoints & supply-line multiplier; can be raided, degraded by bombardment, or recaptured.
     - Wire full supply-line connectivity (`UWW3TerritorySubsystem` extended to 8 teams) so cutting road corridors behind a Tier 2/3 town disrupts its bonus income.
  3. **Enforced 3-Step Tech Trees & Asymmetric Commanders (`lane-gameplay`):**
     - Enforce `UnitDef.TechTier <= TeamTechTier` inside `CanProduceUnit()`; require strict `T1 -> T2 -> T3` prerequisite ladder with real timed research (`ResearchTimeSec`).
     - Wire `GeneralRank` + `GeneralPoints` unlocks and concrete `FWW3PerkEffect` descriptors (`WeaponRangeMult`, `CostDiscount`, `ProdSpeedMult`, `StealthDetect`, `ArmorPenBonus`, `UnlockActivePower`, `VeterancyXP`) evaluated directly in Mass combat/production/range fragments.
     - Give every faction bloc & commander **genuinely distinct active powers & passives** (fixing `Commander.RangeBonus` dead read and single-source cooldown tick eliminating the 2× double-decay bug).
  4. **Real Skirmish AI & Complete Save/Load Serialization (`lane-gameplay`):**
     - Fix Brutal AI (`AIDifficulty == 3` -> `0.52f`, faster than Hard `0.72f`); teach `UWW3AISubsystem` to capture & upgrade Tier 1→3 towns, climb Tech T1→T3, spend General Points, cast powers, and coordinate Mass combined-arms waves.
     - Upgrade `SaveBattleToSlot`/`LoadBattleFromSlot` to serialize Mass entities, Town tiers, Tech/Perks/Upgrades, Fog, and rebuild NavGrid cleanly.
- **Wave 2 Exit Gate:**
  - Automated input/micro regression suite passes: `<150ms` order response, waypoint queue, force-fire, reverse-move, Shift-toggle, Control Groups `0..9`, Tab cycling.
  - Automated economy/tech test passes: T2/T3 units blocked at T1, Town T1→T2→T3 upgrade scales income & visuals, General Points gate powers, zero double-decay, Brutal AI beats Hard AI and upgrades towns/tech.

---

### Wave 3 — CoH3 Visual Realism, True Scale, Niagara GPU VFX & DEM/OSM Multi-Map Terrain (`W3-VisualsTerrainVFX`)
**Goal:** Reach the *Company of Heroes* visual bar — zero cartoony VFX, zero blur/overexposure, realistic unit-to-building proportions, real Niagara GPU explosions/missiles/smoke, real multi-biome `ALandscape` DEM/OSM terrain, and true skeletal/VAT infantry motion.

- **Audit Defects Closed:**
  - **P0:** `P0-VIS-01`, `P0-VIS-02`, `P0-VIS-03`, `P0-VIS-04`, `P0-VIS-05`
  - **P1:** `P1-VIS-01`, `P1-VIS-02`, `P1-VIS-03`, `P1-VIS-04`, `P1-VIS-05`
  - **P2:** `P2-VIS-01`, `P2-VIS-02`
- **Key Deliverables:**
  1. **True Niagara GPU VFX Suite (`lane-content` + `lane-gameplay`):**
     - Author grounded, realistic Niagara systems (`Content/VFX/`): `NS_WW3_MuzzleFlash_{Small,AutoCannon,Tank120}`, `NS_WW3_Tracer_Ballistic` (crisp physical tracers, zero glowing white stretched spheres), `NS_WW3_MissileTrail_Rocket`, `NS_WW3_Explosion_{HE_Small,TankKill,Artillery,Thermobaric}` (realistic dark dirt plumes, shockwave dust, hot sparks, lingering black diesel smoke — zero translucent orange Perlin spheres), `NS_WW3_VehicleExhaust_Diesel`, `NS_WW3_TrackDust`, `NS_WW3_Impact_{Dirt,Concrete,ArmorRicochet,Water}`.
     - Feed Mass `FWW3VfxEvent` ring buffer directly into pooled Niagara components (zero `AWW3FXActor` `BasicShapes/Sphere` spawns).
     - Fix **impact-synchronized ballistics (`P0-VIS-04`)**: detonations, craters, and AoE damage execute strictly on ballistic impact (`LaunchDroneWave5x` and `LaunchCarrierAirWing` spawn real Mass drones/strike aircraft, not instant rockets).
  2. **CoH3 True-Scale Calibration (`lane-gameplay` + `lane-content`):**
     - Recalibrate `WW3Entity` / Mass visual scaling (`DataAsset`-driven cm dimensions): Soldiers `180 cm`, Barrels `58×88 cm`, Humvee/Hilux `460 cm`, Dozer `420 cm`, MBT `800 cm`, Barracks `1800–2200 cm` (2.3–2.8× tank), War Factory `2400–2800 cm` (3.2× tank), HQ `2800–3400 cm` (4× tank), Airfield `4200 cm`, Shipyard `3600 cm`, Jets `1500–1700 cm` (proportional air-scale), Turrets `450–550 cm`.
     - Replace tank boulder debris with metallic armor hull/turret/wheel fragments; remove duplicate procedural Cube/Cylinder helicopter rotors and shrunk roof-building meshes; remove all hardcoded C++ loads of banned meshes (`b_barr`, `b_fact`, `b_turret`, `m_frw`, `m_g6`).
  3. **Shader Parameter & Material Contract Repair (`lane-content`):**
     - Restore `FactionColor` & `FactionTintStrength` parameters on `M_WW3_CoH3_Concrete`, `M_WW3_CoH3_MilContainer`, and `M_WW3_MasterPBR` with **safe non-black defaults (`FactionTintStrength = 0.0` on neutral props/photogrammetry)** — eliminates pitch-black flags (`01.png`) and ugly diagonal black stripes across rocks/barriers/tanks (`batch_01..06.png`).
     - Replace synthetic PIL noise textures (`rubble`, `tire_tracks`, `water_normal`) with real seamless PBR textures; fix `(4.0, 1.0)` bridge deck UV stretch and ground corduroy seams; wire `SunTempK` properly without overwrite; add Low-GI skylight fallback in `DefaultScalability.ini` and pin `r.ScreenPercentage` clarity (zero blur).
  4. **DEM/OSM-Grounded Multi-Biome `ALandscape` Terrain Pipeline (`lane-tools` + `lane-content`):**
     - Build a reproducible DEM/OSM-to-UE5.8 `ALandscape` heightmap + splatmap + road/water/bridge pipeline (`Tools/terrain_pipeline/`) generating distinct `ALandscape` theater maps across all core biomes (Coastal Strait, Temperate European Gap, Mountain Pass, Arid Desert, Urban River, Arctic Snow) — eliminating the single 80k-tri static mesh and the dry `-245 cm` trench on landlocked maps!
     - Deduplicate the 91 runtime maps back to the canonical manifest map roster (eliminating the 38 duplicate entries in `PopulateAll40MapsAndMedals()`).
  5. **True Articulated Infantry Animation (`lane-content` + `lane-sim`):**
     - Replace 8-mesh `SetStaticMesh()` frame swapping and `±84°` statue-tipping corpses with GPU **Vertex Animation Textures (VAT)** baked from real skeletal clips (`Idle`, `Run`, `CrouchFire`, `Prone`, `DeathFall`) for Mass LOD0/LOD1 infantry (500v500 zero-CPU-skinning realism).
- **Wave 3 Exit Gate:**
  - Automated Visual QA Suite passes on 6 distinct biome maps: **0 `BasicShapes/Sphere` VFX**, **0 black flags/black slabs**, verified building-to-MBT scale ratio `>= 2.2x` (`HQ >= 3.2x`), **0 dry trenches on landlocked maps**, **0 same-frame barrage detonations**, crisp non-blurry DX12 captures at `>= 55 FPS`.

---

### Wave 4 — Distinct Faction Identity & Zero-Reskin Roster Overhaul (`W4-FactionIdentity`)
**Goal:** Achieve **Benchmark #3 (Zero Reskins Across Blocs/Factions)** — unmistakable architectural and unit silhouettes across all 4 geopolitical blocs and canonical 22 playable nations.

- **Audit Defects Closed:**
  - **P0:** `P0-FAC-01`, `P0-FAC-02`, `P0-FAC-03`
  - **P1:** `P1-FAC-01`, `P1-UI-05`
  - **P2:** `P2-FAC-01`
- **Key Deliverables:**
  1. **Canonical 22-Nation / 4-Bloc Data Cleanup (`lane-tools` + `lane-gameplay`):**
     - Remove forbidden 23rd nation `EU` (matching `_BrowserSource/CLAUDE.md:45`), consolidate into ONE validated `Content/Data/ww3_spec_manifest.json` + compiled `UWW3FactionRegistryDataAsset`, delete `WW3_GameData_Manifest.json` and stale `_Staging/ww3_spec_manifest.json`, fix `MIGRATION_MANIFEST.json` biome metadata (`49/53` mislabeled `"desert"`).
     - Completely de-clone `KR` (distinct ROK K2 Black Panther, K9 Thunder, KF-21, K21 IFV, ROK Army Infantry) from `JP`, and `OB` (distinct regional roster & names) from `RS`.
     - Populate all **33 blank `""` unit names**; purge all cross-faction lore pollution (`Ayatollah`, `Sa'ka`, `Zolfaghar`, `KN-25`, `Bayraktar TB2`, `Iron Dome` restricted strictly to their owning nations/blocs); fix all existing mesh misassignments (`AE`→`m_rafale`, `UA`→`m_f16`, `IR`→`m_ah1`, `EG`→`m_ka52`).
     - Delete all runtime C++ mesh overrides in `WW3PagesDevSystems.cpp:136-226` so the DataAsset/Manifest is the single source of truth.
  2. **4-Bloc Distinct Architectural Building Sets (`lane-content`, Serialized 1x):**
     - Replace the single shared building set (`b_hq_me`/`b_barr_me`/`b_fact_me`/`b_pad`/`b_dock`/`container`) with **4 unmistakable architectural sets** (zero cross-bloc reuse):
       - **Western / NATO Bloc:** Modular steel/blast-concrete NATO Command FOB, Hesco-bastion Barracks, Heavy Armored Maintenance Bay, Reinforced Runway Airfield, Patriot/NASAMS Defense Battery, Western Logistics Hub + Town Tiers 1–3.
       - **Eastern / RU-CN Bloc:** Brutalist reinforced concrete Command Bunker, Soviet/PLA Prefab Barracks Block, Heavy Industrial Tank Plant w/ Gantry, Hardened Concrete Shelter Airfield, S-400/Pantsir Defense Complex + Town Tiers 1–3.
       - **Shia & Allies / Middle East Bloc:** Fortified Sandstone/Concrete Compound HQ, Subterranean Tunnel-Entrance Barracks, Camouflaged Desert Vehicle Depot, Dispersed Revetment Airfield/Launch Complex, Bavar/Khorramshahr Defense Site + Town Tiers 1–3.
       - **Regional Powers Bloc:** Modern Composite Command Complex, Garrison Courtyard Barracks, Regional Armaments Plant, Coastal Helipad/Airstrip, Mobile Radar/SAM Emplacement + Town Tiers 1–3.
  3. **Core Unit Class Silhouette Expansion (`lane-content`, Serialized 1x):**
     - Retire every toy/broken asset (`toontank`, `hero`, `tree_tex`, `b_pad`, `b_dock`, `m_frw`, `m_spb`, `drone` toy plane, `soldier` T-pose).
     - Add distinct bloc-specific meshes for the worst 100%-reskin classes:
       - **IFV/APC (4 bloc silhouettes):** Bradley/Boxer (West), BMP-3/ZBD-04 (East), BTR/Safir APC (ME), K21/Ejder (Regional).
       - **Artillery/MLRS (4 bloc silhouettes):** M109/HIMARS (West), 2S19/Smerch (East), Raad-2/Fateh TEL (ME), K9/T-155 (Regional).
       - **Combat Drones (4 bloc silhouettes):** MQ-9 Reaper (West), Orion/Wing Loong (East), Shahed-136/Mohajer-6 (ME), Bayraktar TB2 (Regional).
       - **Military Engineer Dozers (4 bloc kits)** replacing civilian yellow `m_jd550`.
       - **Infantry Class Visual Kits (weapon/pack/gear distinction)** for Rifle, AT/RPG, Mortar/Heavy, Medic, Sniper, and Faction Commander/Hero across all 4 blocs.
       - **True Naval Silhouettes:** Distinct Destroyer/Frigate, Submarine, Amphibious Lander, and Aircraft Carrier meshes per naval bloc.
  4. **Strict Automated Visual Uniqueness & Contact-Sheet Audit (`lane-tools`):**
     - Upgrade `Tools/ue5_unit_audit.py` to **HARD FAIL** if any two blocs share a building mesh, if any asset fails proportion checks, if any mesh renders black faction stripes, or if any unit has a blank name.
- **Wave 4 Exit Gate:**
  - `ue5_unit_audit.py` exits `0`: **0% cross-bloc building reuse** (4 distinct architectural sets verified visually), **0 cloned nations**, **0 blank names**, **0 toy/broken legacy meshes**, **0 C++ runtime mesh overrides**.

---

### Wave 5 — Shallow CommonUI Stack, DPI-Scaled HUD & 1:1 Browser Parity (`W5-CommonUIParity`)
**Goal:** Replace the fake CommonUI monolith and immediate-mode Canvas HUD with a true shallow CommonUI stack + DPI-scaled tactical HUD with **zero overlaps across 720p/1080p/1440p/4K/ultrawide** and **verified 1:1 browser parity**.

- **Audit Defects Closed:**
  - **P0:** `P0-UI-01`, `P0-UI-02`, `P0-UI-03`, `P0-UI-04`, `P0-UI-05`, `P0-UI-06`
  - **P1:** `P1-UI-01`, `P1-UI-02`, `P1-UI-03`, `P1-UI-04`, `P1-UI-06`, `P1-UI-07`, `P1-UI-08`, `P1-UI-09`, `P1-UI-10`
  - **P2:** `P2-UI-01`, `P2-UI-02`, `P2-UI-03`, `P2-UI-04`, `P2-UI-05`, `P2-UI-06`, `P2-UI-07`, `P2-TOOL-04`
- **Key Deliverables:**
  1. **True Shallow CommonUI Menu Stack (`lane-ui` + `lane-content`):**
     - Refactor `UWW3CommonMenuWidget` into a shallow root `UWW3MenuRootLayout` owning a real **`UCommonActivatableWidgetStack`** (max depth 3), `UCommonButtonBase` styles, `CommonInput` `DefaultBackAction` (`NativeOnHandleBackAction`), and `SScrollBox` containers (zero `ClearChildren()` rebuilds, zero focus loss, zero vertical clipping).
     - Exact Top-Level Menu Parity (`Continue` [enabled when saves exist] · `Play` -> `[Battle, Missions, Tutorial, Load Game]` · `Multiplayer` · `Test Range` + utility bar `Settings · Extras · Credits · Quit`), backed by a live AI-vs-AI Mass shell battle on `L_MainMenu`.
     - Replace raw `< / >` nation cycling with 4-bloc grouped 22-nation cards using the existing 22 `T_Flag_*` textures, portraits, morale styles, and dossiers; wire map preview, per-seat teams/colors (`SelectedPlayerCountMode` actually drives 1v1/2v2/4v4 spawns!).
  2. **Complete Un-Stubbed Menu & Meta Screens (`lane-ui` + `lane-gameplay`):**
     - Wire **Save/Load/Continue** (Pause Menu Save + named `.ww3save` slots + thumbnails + `Continue` activation).
     - Wire **6 Scripted Story Missions** (`PendingMatch.MissionIndex` loads mission nation, map, briefing, objectives, wave triggers).
     - Wire **Main Menu Extras** directly to Encyclopedia (sorted, w/ icons & "WEAK TO" counters), 32+ Medals (no 32-cap truncation), Map Editor, and **Lockstep Replay Recorder/Player** (`.ww3replay` playback bar: 1x/2x/4x/8x, scrub, fog toggle).
     - Wire **Multiplayer Lobby UI** (8-seat `Player | Color | Nation | Team | Ready`, map/start-spot preview, LAN/session transport or cleanly gated online relay — zero fake status-banner stubs).
     - Fix **Settings** (`OnControlsChanged` bound in `WW3MainMenuPlayerController`; full disk persistence via `UWW3UserSettings`; add Camera Scroll Speed, Zoom Speed, Invert Wheel, Mouse Scheme, Color-Blind Mode, Key Rebinding).
     - Evaluate & replace the `333 MB` CEF YouTube WebBrowser overlay (`P2-TOOL-04`) with native CC0/CC-BY `WW3RTSAudio` playback (eliminating both the `Z=85` HUD overlap and 333 MB CEF3 packaging weight).
  3. **DPI-Scaled CommonUI/Slate Tactical HUD (`lane-ui`):**
     - Migrate `AHUD::DrawHUD()` panels (Top Warbar, Minimap, Selected Inspector, Per-Building Production Queue Strip w/ clockwise progress + right-click cancel, Dozer-Only Build Palette **including `depot` & `shipyard` + `⚡` power badges**, Town Upgrade Inspector, Tech/Doctrine/Commander Panel w/ unified `$` pricing, Powers Rail w/ targeting reticles for all 8 modes, End-of-Match 4-Tab Screen `Score · Timeline · Awards · Map AAR`) into a **DPI-scaled ViewModel-bound CommonUI HUD layer** (`UWW3TacticalHUDWidget` + `FWW3HUDViewModel`), retaining `AHUD` strictly for 3D-projected world-space overlays (marquee box, rally flags, order chevrons, selection rings).
     - Replace 1,024-rect Canvas minimap FoW with a **single dynamic `UTexture2D` FoW + blip texture** composited over **per-map orthographic minimap textures** (eliminating `T_Minimap_StraitsOfThunder` hardcode and `P1-UI-04` overhead).
     - Guarantee **0 panel overlaps** via mutual-exclusion drawer slots (Auto-Build vs Map Editor vs Doctrine vs Test Lab; NVG/FLIR inset clear of Top Bar).
     - Delete ~350 lines of dead `DrawMainMenuOverlay()` + `MenuSubPage` and fix `TickAutoPlaytest()` to drive real CommonUI navigation.
  4. **Real Live-Widget Parity Verification Gate (`lane-ui` + `lane-tools`):**
     - Replace the fake JSON grep in `VerifyBrowserMenuParity()` with live introspection of active `UCommonActivatableWidgetStack` screens, button clickability, bounding-box overlap detection (`0` intersecting rects across 720p, 1080p, 1440p, 4K, 3440×1440), and live screenshot capture.
- **Wave 5 Exit Gate:**
  - Live UI Verification passes across **5 resolutions (1280×720, 1920×1080, 2560×1440, 3840×2160, 3440×1440)**: **0 overlapping HUD rects**, **0 clipped/truncated labels**, **0 stubbed buttons**, `depot` & `shipyard` buildable by Dozer, per-map minimap verified, all Settings persist across restart.

---

### Wave 6 — End-to-End Verification, Clean Shipping Cook & Release Gate (`W6-ReleaseGate`)
**Goal:** Final full-game soak, visual & gameplay verification across all 6 North Star Benchmarks, clean Shipping cook, and release certification.

- **Key Deliverables:**
  1. Full clean `-FullCook -Config=Shipping` via fixed `build_ww3.ps1` (`0` material compile warnings, `0` `ImportedFromBrowser` cooked entries, `0` PDBs in `Packaged/`, `0` `L_AuditStage` map).
  2. Live Packaged Win64 Shipping DX12 Playtest across: Boot to `L_MainMenu` → 4-Bloc Battle Setup → 500v500 Bridge Combat Soak → Town T1→T3 Upgrade → Tech T1→T3 Unlock → Commander Power Impact → Save/Load → Victory 4-Tab AAR → Return to Main Menu.
  3. Final Scorecard Re-Audit updating `AUDIT_REPORT.md` targeting **`>= 8.5 / 10`** across every North Star Benchmark.

---

## 3. Complete P0 & P1 Defect → Wave Traceability Matrix (63 / 63 Mapped — Zero Omissions)

| Wave | Mapped P0 Defects | Mapped P1 Defects |
|---|---|---|
| **Wave 0 (`W0-Baseline`)** | `P0-TOOL-01`, `P0-TOOL-02`, `P0-TOOL-03`, `P0-TOOL-04`, `P0-TOOL-05` | `P1-TOOL-01`, `P1-TOOL-02`, `P1-TOOL-03`, `P1-TOOL-04`, `P1-TOOL-05`, `P1-TOOL-06`, `P1-TOOL-07`, `P1-SIM-02` *(GC)*, `P1-VIS-01` *(triage)* |
| **Wave 1 (`W1-CoreSim`)** | `P0-SIM-01`, `P0-SIM-02`, `P0-SIM-03`, `P0-SIM-04`, `P0-SIM-05`, `P0-GAME-01`, `P0-GAME-02` | `P1-SIM-01`, `P1-SIM-02` *(split)*, `P1-SIM-03`, `P1-SIM-04`, `P1-SIM-05`, `P1-SIM-06`, `P1-GAME-03`, `P1-GAME-04`, `P1-VIS-06` |
| **Wave 2 (`W2-GameplayEcon`)** | `P0-GAME-03`, `P0-ECON-01`, `P0-ECON-02` | `P1-GAME-01`, `P1-GAME-02`, `P1-ECON-01`, `P1-ECON-02` |
| **Wave 3 (`W3-VisualsTerrainVFX`)** | `P0-VIS-01`, `P0-VIS-02`, `P0-VIS-03`, `P0-VIS-04`, `P0-VIS-05` | `P1-VIS-01` *(root)*, `P1-VIS-02`, `P1-VIS-03`, `P1-VIS-04`, `P1-VIS-05` |
| **Wave 4 (`W4-FactionIdentity`)** | `P0-FAC-01`, `P0-FAC-02`, `P0-FAC-03` | `P1-FAC-01`, `P1-UI-05` |
| **Wave 5 (`W5-CommonUIParity`)** | `P0-UI-01`, `P0-UI-02`, `P0-UI-03`, `P0-UI-04`, `P0-UI-05`, `P0-UI-06` | `P1-UI-01`, `P1-UI-02`, `P1-UI-03`, `P1-UI-04`, `P1-UI-06`, `P1-UI-07`, `P1-UI-08`, `P1-UI-09`, `P1-UI-10` |
| **Wave 6 (`W6-ReleaseGate`)** | Full regression gate verifying all 29 P0s stay closed | Full regression gate verifying all 34 P1s stay closed |
