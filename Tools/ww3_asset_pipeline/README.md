# WW3 (UE 5.8) — Path 2 Hybrid Asset Pipeline (`Tools/ww3_asset_pipeline/`)

This directory consolidates the **Path 2 Hybrid Production Pipeline** for World War 3 (Unreal Engine 5.8). Every asset entering `Content/` must pass deterministic geometry, metric scale, PBR material, and automated QA gates.

---

## 1. Path 2 Hybrid Workflow Architecture

| Asset Pillar | Source / Generation | Offline Processing | UE 5.8 Runtime Target |
|---|---|---|---|
| **Vehicles, Buildings, Naval & Tactical Props** | Orthographic concept / CAD / Tripo3D or Meshy AI silhouettes (4 distinct geopolitical blocs — zero cross-bloc reskins) | Headless Blender `bpy` (`blender_refine_asset.py`): metric cm scale, `+X` forward / `+Z` up, grounded pivot, outward normals, optional `--split-turret`, real geometric `--generate-lods` (`LOD0/1/2`), `--gen-ucx` convex collision | UE 5.8 Interchange (`.glb` / `.fbx`) -> `UStaticMesh` + `UMaterialInstanceConstant` on `M_WW3_MasterPBR` |
| **Infantry Squads & Crowds (500v500 Mass ECS)** | 4-bloc infantry role kits (Rifle, AT/RPG, Mortar/Heavy, Medic, Sniper, Commander) rigged via Mixamo | Mixamo skeletal clips (`Idle`, `Run`, `CrouchFire`, `Prone`, `DeathFall`) baked to **Vertex Animation Textures (VAT)** (`SoftVATTexture`) | Mass ECS `UInstancedStaticMeshComponent` with `NumCustomDataFloats = 4` (`[0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash, [3]=HP01`) — zero CPU skinning & zero `SetStaticMesh` frame-swapping |
| **Multi-Biome Theater Terrain** | Real-world DEM elevation (`elevation` / `rasterio` SRTM & Copernicus 16-bit heightmaps) + OpenStreetMap (`osmnx` roads, rivers, bridges, town polygons) | Offline GIS-to-heightmap/splatmap/spline export per theater biome (Coastal Strait, European Gap, Mountain Pass, Arid Desert, Urban River, Arctic Snow) | UE 5.8 `ALandscape` + Landscape Splines + PCG biome scatter + per-map orthographic `T_Minimap_<MapId>` + `FWW3MapBounds` |
| **Serialized UE 5.8 Content Repair & QA** | `ue5_w1_content_fix.py` + `ue5_unit_audit.py` | Serialized headless `UnrealEditor-Cmd.exe -ExecutePythonScript` on `C:\WW3_Build` (NEVER in code worktrees) | Validated SM5/SM6 shaders, calibrated PBR materials, verified MBT/building bounding boxes, JSON QA reports in `_Staging/Logs/` |

---

## 2. Canonical CoH3 Metric Scale Table (`--target-length-cm`)

All static meshes imported through `blender_refine_asset.py` MUST target real-world Company of Heroes–proportional dimensions (`+X` forward, `+Z` up, grounded at `Z = 0`):

| Category | Canonical Length / Height (`cm`) | Notes |
|---|---|---|
| Infantry Soldier | `178` (height) | Grounded feet at `Z = 0`, Mixamo-rigged for VAT bake |
| Combat Drone / Loitering Munition | `180` | Never clamped to 600 cm |
| Engineer Dozer (`m_dozer_*`) | `420` | ~0.15x Command HQ width |
| Tactical Utility (`Humvee` / `Hilux` / `Ural`) | `460–540` | Wheeled forward `+X` |
| IFV / APC / SAM / Self-Propelled Arty | `620–720` | Use `--split-turret` for rotating turret/launcher |
| Main Battle Tank (`MBT`) | `720–800` | Hull + independent `--split-turret`, total height `<= 320 cm` (hard alert if `> 450 cm`) |
| Defensive Turret / Emplacement | `450–550` | Independent turret head |
| Fighter / Attack Jet | `1450–1700` | Proportional air-scale |
| Barracks (`4 bloc sets`) | `1800–2200` | `>= 2.3x` MBT length |
| War Factory / Tank Plant | `2400–2800` | `>= 3.0x` MBT length |
| Command HQ (`4 bloc sets`) | `2800–3400` | `>= 3.5x` MBT length |
| Airfield / Shipyard | `3600–4200` | Distinct per bloc |

---

## 3. CLI Usage

### 3.1 Headless Blender Refinement (`blender_refine_asset.py`)

Requires Blender 3.6+ or 4.x (`blender` on `PATH` or full executable path):

```powershell
# Example: Normalize an AI-generated MBT silhouette with turret split, 3 geometric LODs, and UCX collision
blender --background --python Tools/ww3_asset_pipeline/blender_refine_asset.py -- `
    --input  _Staging/Downloads/karrar_raw.glb `
    --output _Staging/Converted/m_karrar.glb `
    --target-length-cm 780 `
    --split-turret `
    --generate-lods `
    --gen-ucx `
    --report-json _Staging/Logs/m_karrar_refine.json

# Example: Normalize a NATO Barracks building to 2100 cm with LODs and UCX hull
blender --background --python Tools/ww3_asset_pipeline/blender_refine_asset.py -- `
    --input  _Staging/Downloads/b_barr_nato_raw.fbx `
    --output _Staging/Converted/b_barr_nato.fbx `
    --target-length-cm 2100 `
    --generate-lods `
    --gen-ucx
```

Key behaviors:
- Clears default Blender scene and applies metric scale (`+X` forward, `+Z` up, XY-centered, grounded `min_z = 0`).
- Welds coincident vertices, removes degenerate faces/loose geometry, recalculates outward face normals, and ensures a valid UV layer exists.
- `--split-turret` isolates named turret parts (`*turret*`, `*barrel*`, `*cannon*`, `*gun*`) or upper connected components above `--turret-split-z-ratio` (default `0.58`) into `<Name>_Hull` and `<Name>_Turret` with turret pivot placed at the turret ring center `(cx, cy, ring_z)`.
- `--generate-lods` creates decimated `LOD0` (`100%`), `LOD1` (`45%`), and `LOD2` (`18%`) companion meshes (`<stem>_LOD1`, `<stem>_LOD2`).
- `--gen-ucx` creates a tight convex hull collision mesh named `UCX_<AssetName>_00` recognized automatically by UE 5.8 Interchange/FBX import.

### 3.2 Serialized Wave 1 UE 5.8 Content Fix (`ue5_w1_content_fix.py`)

> **Safety Gate:** Execute ONLY on the main `C:\WW3_Build` checkout after UBT compiles cleanly (exit `0`) and all `UnrealEditor*` / `WW3*` processes are closed. Never run UnrealEditor inside `C:\WW3_Worktrees\*`.

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" `
    "C:\WW3_Build\WW3.uproject" `
    -ExecutePythonScript="C:\WW3_Build\Tools\ww3_asset_pipeline\ue5_w1_content_fix.py" `
    -unattended -nop4 -nosplash -NullRHI
```

What `ue5_w1_content_fix.py` executes in one serialized pass:
1. Rebuilds `/Game/Materials/M_WW3_GPU_FogOfWar_PP` with exact runtime parameters `FoWTexture` (`TextureSampleParameter2D`), `FogDisabled` (`ScalarParameter`, default `0.0`), `MapBoundsMinXY` (`VectorParameter`, default `(-28000, -22000, 0, 0)`), and `MapExtentXY` (`VectorParameter`, default `(56000, 44000, 0, 0)`), strictly typed for SM5/SM6 compilation.
2. Exposes `FactionColor` (`VectorParameter`, safe non-black default) and `FactionTintStrength` (`ScalarParameter`, default `0.0`) on `/Game/Materials/M_WW3_CoH3_MilContainer` and `/Game/Materials/M_WW3_CoH3_Concrete` so faction flags and compound curbs tint cleanly instead of rendering solid black.
3. Inspects `/Game/Assets/BakedModels/` for `m_karrar`, `m_t72`, and `m_t90` mesh bounds & aspect ratios, flagging any anomalous vertical spike (`Extent.Z > 450 cm` or `Size.Z > 450 cm`) into `_Staging/Logs/w1_content_fix_report.json`.
4. Saves every modified asset cleanly via `unreal.EditorAssetLibrary.save_asset()`.
