# WW3 UE 5.8 Autonomous Handoff
- **Project:** `C:\WW3_Build\WW3.uproject` (Unreal Engine 5.8)
- **Current Phase:** Phase 0 (Compile verification in progress)
- **Migration %:** 12%
- **Architecture:**
  - `Plugins/Tactix` (mounted from `_Staging/Vendor/Tactix`)
  - `Source/WW3RTSCore` (`UWW3TerritorySubsystem`, `UWW3CombatSubsystem`, `UWW3MoraleSubsystem`, `UWW3AISubsystem`, `UWW3FogOfWarSubsystem`, `UWW3AudioSubsystem`)
  - `Source/WW3RTSUnits` (`UWW3FactionDataAsset`, `UWW3UnitDataAsset`, `UWW3MapDataAsset`, `AWW3CapturableActor`, `AWW3CoverPropActor`, `AWW3ProjectileActor`)
  - `Source/WW3RTSUI` (`FWW3MinimapRenderer`, `FWW3TacticalHUDHelper`)
  - `Source/WW3` (`AWW3GameMode`, `AWW3Entity`, `AWW3PlayerController`, `AWW3HUD`, `AWW3FXActor`)
- **Next Actions:**
  1. Confirm clean `WW3Editor` Development compile + Git checkpoint commit.
  2. Batch-decompress & UE5-import all 82 `.glb.gz` 3D military/building models into `/Game/ImportedFromBrowser/Models/`.
  3. Wire `AWW3GameMode`, `AWW3Entity`, `AWW3PlayerController`, `AWW3HUD` to all `WW3RTSCore`/`WW3RTSUnits`/`WW3RTSUI` subsystems (Phase 1 vertical slice + PIE smoke test).
  4. Enrich `ww3_spec_manifest.json` to full 22 playable factions + 53 maps + upgrades + general powers + leader abilities (Phase 2).
  5. CoH3 hyper-realism terrain/lighting/VFX pass + 3x3 contact-sheet audit (Phase 3).
  6. Generate multi-res `Application.ico` + `ww3.ico`, cook/package Win64, create Desktop `WW3.lnk`, run 10s launch smoke test (Phase 4).
