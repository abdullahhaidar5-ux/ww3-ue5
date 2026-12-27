# Wave A Brief: CoH-MW3 Parity "Foundations" (read fully before working)

**Goal.** Make WW3 (UE 5.8, `C:\WW3_Build\WW3.uproject`, modules `WW3RTSCore`, `WW3RTSUI`, `WW3RTSUnits`, `WW3`) look and feel like the *Company of Heroes MW3 mod*.
- Plan: `C:\WW3_Build\Docs\MASTER_PLAN_CoH_Parity.md` (read §1 "10 rules" and §4).
- Reference frames: `C:\WW3_Build\Docs\reference_frames\ref1..ref8_*.png`. Open them with read_file before making visual decisions.

**Locked decisions.**
- **\$0 budget.** Use CC0 sources only (Poly Haven, ambientCG), engine-bundled content (UE 5.8 Mannequin + anims under `C:\Program Files\Epic Games\UE_5.8\Templates\TemplateResources\High\Characters\Content\Mannequins`, plus the MetaHuman, MetaHumanCrowd, Mutable, PCG, PCGBiome, ProceduralVegetationEditor and Water plugins), and Blender 5.3 (`C:\Program Files\Blender Foundation\Blender 5.3\blender.exe`).
- **Pop cap is 150–200 per player.** Use full skeletal animation, not VAT.
- **Vertical slice:** map `L_DesertStorm` (desert compound + oasis + refinery edge + wadi), US/Coalition vs. Irregular/OPFOR.
- Breadth is frozen: no new maps, landmarks or HUD widgets outside your task.

## Hard rules
1. **Editor/UBT mutex.** Before running `UnrealEditor*.exe` or `Build.bat` against `C:\WW3_Build`, create `C:\WW3_Build\.agents\EDITOR.lock` atomically:
   ```powershell
   New-Item -ItemType File C:\WW3_Build\.agents\EDITOR.lock -ErrorAction Stop
   ```
   then write your role and the time into it.
   - If the file already exists, wait 60 s and retry. If it's more than 90 minutes old, treat it as stale and take it.
   - Always delete it when you finish (use try/finally).
   - Never run two Editor or UBT processes. No Live Coding.
2. **Worktrees under `C:\WW3_Worktrees\` are code-only.** Never touch `Content/` there, and never run the Editor or UBT from a worktree.
3. **Stay inside your owned paths** (listed in your task). Do not `git commit` in `C:\WW3_Build`; the orchestrator commits. Worktree lanes do commit on their own branch.
4. **Commands that keep working (Windows PowerShell 5.1, so no `&&`):**
   - **UBT:**
     ```powershell
     & "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" WW3Editor Win64 Development -Project="c:\WW3_Build\WW3.uproject" -WaitMutex -FromMsBuild
     ```
   - **Headless Python:**
     ```powershell
     & "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "c:\WW3_Build\WW3.uproject" -NullRHI -NoSound -Unattended -NoPause -NoSplash -abslog="c:\WW3_Build\Saved\Logs\<name>.log" -ExecutePythonScript="c:/WW3_Build/Tools/<script>.py"
     ```
     Use forward slashes in the script path.
   - **Live DX12 screenshot run:**
     ```powershell
     UnrealEditor.exe "c:\WW3_Build\WW3.uproject" <MapPath> -game -ResX=1600 -ResY=900 -Windowed -NoSound -Unattended -NoSplash -abslog=...
     ```
5. **Honesty.** Judge visuals by viewing your screenshots next to the reference frames, then describe gaps plainly. Never call something "stunning" or "AAA". In your final report, list what is still worse than the reference.
6. **Token discipline.** Don't paste large files into chat. Grep for what you need, and read targeted line ranges.
7. When done, reply with:
   - the files you changed
   - the commands you ran and their exit codes
   - screenshot paths
   - remaining gaps
