# WW3 (UE 5.8) — Grand Audit & Revamp Orchestrator Handoff

**Last Updated:** `2026-12-25`
**Orchestrator Phase:** **Grand Audit COMPLETE → Ready to Execute `W0-Baseline`**
**Branch / HEAD:** `master` @ `10f79ca8eb44c069f0e82f2c2595631a6e6c5df2` (+ **180 untouched uncommitted Pass 1–3 dirty files** awaiting `W0-001` snapshot commit)
**Engine:** Unreal Engine `5.8.4-58902052` (`C:\Program Files\Epic Games\UE_5.8`) · Target GPU baseline: RTX 2070 Max-Q (8 GB VRAM, DX12 SM6)

---

## 1. Persistent State Files (Source of Truth)
1. **`C:\WW3_Build\AUDIT_REPORT.md`** — Full 7-pillar diagnostic scorecard (**Overall: 2.8 / 10**), exact asset uniqueness/scale/browser-parity matrices, **29 P0 + 34 P1 + 20 P2 defects** with `file:line` citations, dead-code & >7.8 GB bloat inventory.
2. **`C:\WW3_Build\REVAMP_PLAN.md`** — Ordered 7-wave Strangler-Fig roadmap (`W0-Baseline` through `W6-ReleaseGate`) mapping **63 / 63 P0 & P1 defects** with explicit exit gates keeping `master` bootable after every wave.
3. **`C:\WW3_Build\CONTRACTS.md`** — Frozen C++ module boundaries, `FWW3MapBounds`, `WW3SimMath`, Mass ECS fragments & double-buffered 20Hz processor pipeline, `WW3CombatRules`, budgeted flow-field interface, `WW3UnitDataAssets` schema, and `FWW3HUDViewModel`.
4. **`C:\WW3_Build\TASK_DAG.json`** — Machine-readable Wave 0 task queue (`W0-001`..`W0-008`) with zero-overlap `owned_paths` across parallel code lanes and strictly serialized 1x FIFO `lane-content`.

---

## 2. Critical Pre-Execution Hazards (Must Respect Before Editing Code)
1. **`P0-TOOL-01` (180 Dirty Files):** `C:\WW3_Build` has 37 modified text/C++ files, **86 verified modified LFS `.uasset`/`.umap` binaries**, and 57 untracked Pass 1–3 files. **Do NOT create worktrees or reset before running `W0-001` snapshot commit**, or Pass 1–3 content work will be lost or conflict.
2. **`P0-TOOL-02` (Git LFS MSYS2 Sandbox Crash `0xC0000022`):** Sandboxed shells crash `git-lfs filter-process` and hooks via MSYS2 `sh.exe`. Run `W0-001` git commit & worktree creation outside the sandbox (or native terminal) so LFS files remain real binaries (never 130-byte ASCII pointers). Keep `C:\WW3_Worktrees\{lane-sim,lane-gameplay,lane-ui,lane-tools}` strictly C++/Config/Script-only; never edit `Content/`, `.uasset`, or `.umap` from a code worktree.
3. **`P1-TOOL-06` (No Unreal MCP Server Installed):** Neither Unreal MCP nor `RemoteControl` is installed/enabled in `WW3.uproject` or `Plugins/`. Route ALL `lane-content` work sequentially (1x FIFO) via `UnrealEditor-Cmd.exe -ExecutePythonScript=...` after UBT exits `0` and all Editor/game processes are closed.
4. **`P0-TOOL-03` & `P0-TOOL-04` (Active Regressions in Working Tree):** Latest Pass 3 playtest (`Saved/Logs/WW3_Pass3_Playtest.log`) drops to **`0.94 FPS`** during combat (`AvgFPS=9.9` at 36 entities) with mid-battle `FlushAsyncLoading` stalls (`missile.missile`), plus 2 unresolved RenderThread `CanvasRenderThreadScope` crashes (`0x000000010000002f`). Wave 0 (`W0-003`..`W0-005`) fixes these immediately before Wave 1 begins.

---

## 3. Exact Next Resume Action
1. **Confirm `W0-001` Execution** (needs unsandboxed Git/LFS execution to snapshot the 180 Pass 1–3 files onto `master` and create `C:\WW3_Worktrees\{lane-sim,lane-gameplay,lane-ui,lane-tools}`).
2. **Fan Out Parallel Wave 0 Code Lanes:** Execute `W0-002` (`lane-tools`), `W0-003` (`lane-sim`), `W0-004` (`lane-gameplay`), and `W0-005` (`lane-ui`) concurrently against zero-overlap `owned_paths`.
3. **Merge & Run Serialized Wave 0 Content Gate (`lane-content` 1x FIFO):** Merge `W0-002..W0-05` -> UBT build -> `W0-006` (asset migration out of `ImportedFromBrowser`) -> `W0-007` (purge 1.70 GB `ImportedFromBrowser/` + strip cook dirs/dead plugins) -> `W0-008` (clean `-FullCook` Shipping verify + live DX12 `>= 45 FPS` combat check).
4. **Roll `TASK_DAG.json` to `W1-CoreSim`:** Implement frozen `CONTRACTS.md` (Unified Mass ECS, `FWW3MapBounds`, `WW3SimMath`, `WW3RTSAudio` split, budgeted macro flow fields, and real 500v500 live-combat soak test `<= 3.5 ms/tick`).
