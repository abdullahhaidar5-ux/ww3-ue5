# WW3 UE 5.8 Grand Revamp — Orchestrator Session Handoff

**Last Updated:** 2026-12-25 21:33  
**Active Phase:** **`WAVE 4 (W4-RealismVFXTerrain) CERTIFIED GREEN -> READY FOR WAVE 5 (W5-FactionIdentityVAT)`**  
**Git Branch:** `master` (bootable, compiled, visually & deterministically verified)  

---

## 1. Certified Waves Summary
- **Wave 1 (`W1-CoreSim`, `e10ec3b`):** `WW3RTSAudio` extraction, 6-phase chunked Mass ECS, 64-slot FlowCache (`98.0%` hit rate), GPU FoW shader rebuild, GC-rooted HUD/textures, 0 `LogUIActionRouter` errors, 51–65 FPS live combat.
- **Wave 2 (`W2-TownEconTechPerks`, `f542e54`):** 6 symmetric 3-tier Territorial Towns (`T1 $16/s → T2 $30/s → T3 $48/s`), strict sequential Tech Tier `1→2→3` gating, 12 asymmetric Commander Perks spending `GeneralPoints`, canonical 22-nation `ww3_spec_manifest.json` (`EU` removed, `OB`/`KR` de-cloned, cross-faction leaks purged).
- **Wave 3 (`W3-ZeroHourMicro`, `5564a5c`):** Unified `UWW3CommandRouterSubsystem` (0..9 Control Groups, `Tab` subgroup cycling, `ZeroHourClassic`/`ModernWASD`, 8-slot waypoints, `A`/`F`-Move, `ForceFireGround`, Mass↔Entity cross-combat), physical ballistic off-map strikes (0 Frame-0 damage), 18/18 Blender-split hull/turret Nanite assets.
- **Wave 4 (`W4-RealismVFXTerrain`, CERTIFIED GREEN):**
  - CoH metric proportions enforced (`FWW3ScaleTable`: Barracks `2.14×` MBT, War Factory `2.81×` MBT, HQ `3.19×` MBT, Drone `220 cm`, Oil Derrick `1050 cm`; `m_t72` normalized from `5817 cm` to `760×324 cm`).
  - **7/7** real `UNiagaraSystem` assets under `/Game/VFX/NS_WW3_*` + **4 custom grounded military sprite materials** (`M_WW3_NiagaraFireball` fiery amber-charcoal, `M_WW3_NiagaraSmoke`, `M_WW3_NiagaraDust`, `M_WW3_NiagaraTracer`) routed via `UWW3VFXSubsystem` (zero sphere-balloon Actor churn, NullRHI gated).
  - Multi-theater DEM/OSM terrain meshes (`SM_WW3_Theater_FuldaGap`, `SM_WW3_Theater_SalangPass`, 77,440 tris, Nanite + ComplexAsSimple, zero sea trench) + `1024×1024` orthographic minimaps (`T_Minimap_FuldaGap`, `T_Minimap_SalangPass`) + 2K HQ asphalt road & water wave normal maps.
  - Unified `FWW3LightingPreset` (`SkyLight real_time_capture=true`, `WW3_Master_PostProcessVolume` bounded Histogram `[-0.6..1.4]` day / `[-1.8..0.4]` night).
  - **Verification:** `WW3_Wave4Verify.json` **`PASS`** (all 5 checks green); 500v500 soak **`3.3036 ms`** avg (`under_4ms_budget: true`, bit-identical `155625934528254662`); live DX12 visual audit verified crisp fiery orange-charcoal explosions, realistic asphalt/ocean waves, and CoH base/unit framing.

---

## 2. Locked Policies & Toolchain
- **Subagent Model Tiering (User-Locked):**
  - Complex architectural lanes (`lane-sim`, `lane-gameplay`, complex UI/rendering): **`Gemini Neon (High)`**
  - Mechanical / routine lanes (`lane-tools`, scripts, JSON, boilerplate UI): **`flash`**
- **Asset Pipeline (Path 2 Hybrid):** Blender 5.3.1 headless `bpy` (pure-PNG glTF export helper for UE 5.8 Interchange) + GPU VAT + native Niagara.

---

## 3. Next Wave Ready: `W5-FactionIdentityVAT`
1. Freeze `W5-000` contracts: `Source/WW3RTSCore/Public/WW3FactionVisualRegistry.h` (4 distinct bloc architectural building kits with **0% cross-bloc building reuse**, 3-tier Town Hub distinct silhouettes, 5 distinct infantry role silhouettes, realistic replacements for `hero`/`toontank`/`m_cbat`/`m_spb`/`m_subm`/`m_sube`/`technical`/`tree1..4`, GPU VAT shader & `PerInstanceCustomData` animation contract).
2. Provision 4 sparse-checkout worktrees (`wave5/lane-{sim,gameplay,ui,tools}`) and execute parallel build + serialized `W5-005` Blender asset/VAT generation, UE 5.8 import, uniqueness CI gate (`0%` cross-bloc overlap), UBT build, `-WW3VerifyWave5`, 500v500 soak, and live DX12 visual verification.
