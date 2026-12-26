# WW3 (UE 5.8) — Frozen Architecture Contracts (`W0-Baseline` & `W1-CoreSim`)

**Contract Baseline Commit:** `10f79ca8eb44c069f0e82f2c2595631a6e6c5df2` *(pending Wave 0 baseline snapshot `W0-001` of 180 dirty working-tree files)*
**Status:** **FROZEN** for `W0-Baseline` execution and `W1-CoreSim` parallel worktree authoring. Any worker discovering a missing field or signature mismatch MUST escalate rather than silently altering frozen headers outside its `owned_paths`.

---

## 1. Module Dependency Boundaries (Frozen)

```text
  WW3RTSCore    (PURE DETERMINISTIC SIM: Core, CoreUObject, Engine, MassCore, MassEntity, TactixCore, TactixSystems)
       │        ❌ FORBIDDEN in WW3RTSCore: Slate, SlateCore, UMG, CommonUI, WebBrowser, HTTPServer, RenderCore, RHI, TactixUE
       ├── WW3RTSAudio   (NEW W1 module: UWW3AudioSubsystem + WW3SoundtrackBridge; owns AudioMixer, optional HTTP/Web or native OGG/WAV)
       ├── WW3RTSUnits   (Static non-ticking Building/Town/Cover proxy actors + UWW3FactionRegistryDataAsset; depends on WW3RTSCore)
       ├── WW3RTSUI      (CommonUI Menu Stack, DPI-Scaled HUD, FWW3HUDViewModel, Minimap Renderer; depends on WW3RTSCore, CommonUI, CommonInput, UMG, Slate)
       └── WW3           (GameMode, PlayerController, GameInstance, EnhancedInput, Presentation Glue; depends on all 4 above)
```

**Retired Modules / Plugins:**
- Delete `Source/WW3/WW3RTSUnit.h/.cpp` and `Source/WW3/WW3RTSCore.h/.cpp` (dead prototypes).
- Remove `"StructUtils"` (merged into `CoreUObject` in UE 5.5+), `"EditorStyle"`, `"WebBrowserWidget"`, `"Metasound"`, `"MassAI"`, `"MassCrowd"`, `"ZoneGraph"`, `"ZoneGraphAnnotations"`, and `"TactixUE"` runtime auto-spawn overhead.

---

## 2. Canonical Map Bounds & Deterministic Fixed-Point Math (`WW3RTSCore`)

### 2.1 `Source/WW3RTSCore/Public/WW3MapBounds.h` *(NEW — Replaces 5 Conflicting Bounds + Hardcoded Straits Bridges)*
```cpp
#pragma once
#include "CoreMinimal.h"
#include "WW3MassFragments.h"
#include "WW3MapBounds.generated.h"

USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3BridgeCorridor
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName CorridorId = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FWW3FixedVec2 StartMm;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) FWW3FixedVec2 EndMm;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 HalfWidthMm = 7000; // 700 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 DeckHeightMm = 2600; // 260 UU
};

/** Single source of truth for map coordinates across SpatialHash, Pathfinding, FoW, Territory, AI, and Minimap. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3MapBounds
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly) FName MapId = NAME_None;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 MinXmm = -240000; // -24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 MaxXmm =  240000; // +24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 MinYmm = -240000; // -24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int64 MaxYmm =  240000; // +24000 UU
    UPROPERTY(EditAnywhere, BlueprintReadOnly) bool bHasWater = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) int32 WaterSurfaceZmm = -1200;
    UPROPERTY(EditAnywhere, BlueprintReadOnly) TArray<FWW3BridgeCorridor> Bridges;

    int64 WidthMm() const  { return FMath::Max<int64>(1, MaxXmm - MinXmm); }
    int64 HeightMm() const { return FMath::Max<int64>(1, MaxYmm - MinYmm); }
    FVector2D MinUU() const { return FVector2D(static_cast<float>(MinXmm) * 0.1f, static_cast<float>(MinYmm) * 0.1f); }
    FVector2D MaxUU() const { return FVector2D(static_cast<float>(MaxXmm) * 0.1f, static_cast<float>(MaxYmm) * 0.1f); }
};
```

### 2.2 `Source/WW3RTSCore/Public/WW3SimMath.h` *(NEW — Eliminates Non-Deterministic `float` Trig & `FMath::FRand` in Sim)*
```cpp
#pragma once
#include "CoreMinimal.h"
#include "WW3MassFragments.h"

/** Deterministic fixed-point math (millimeters + milliradians, 1024-entry Sin/Cos LUT).
 *  Zero platform-dependent floating-point transcendentals in simulation logic. */
namespace WW3SimMath
{
    static constexpr int32 Scale1000 = 1000;          // 1.0 = 1000
    static constexpr int32 AngleUnitsPerCircle = 4096; // 0..4095 wraps cleanly with & 4095

    WW3RTSCORE_API int32 Sin1000(int32 Angle4096);
    WW3RTSCORE_API int32 Cos1000(int32 Angle4096);
    WW3RTSCORE_API int32 Atan2_4096(int64 DyMm, int64 DxMm);
    WW3RTSCORE_API int32 DeltaAngle4096(int32 FromAngle, int32 ToAngle);
    WW3RTSCORE_API FWW3FixedVec2 StepTowardMm(const FWW3FixedVec2& Current, const FWW3FixedVec2& Goal, int64 MaxStepMm);
    WW3RTSCORE_API int32 DotNorm1000(int64 Ax, int64 Ay, int64 Bx, int64 By); // directional armor impact arc
}
```

---

## 3. Unified Mass Entity Fragments & Two-Phase Processor Pipeline (`WW3RTSCore`)

### 3.1 Frozen Fragment Extensions (`Source/WW3RTSCore/Public/WW3MassFragments.h`)
All mobile units live in Mass ECS; static buildings and towns register lightweight non-ticking proxies in the same spatial index (`FWW3SimEntityId`).

```cpp
/** Unified 32-bit simulation handle across Mass units, static buildings, and territorial towns. */
UENUM(BlueprintType)
enum class EWW3SimEntityKind : uint8
{
    MassUnit = 0,
    Building = 1,
    Town     = 2
};

/** Expanded Generals-bar tactical order enum (extends existing EWW3MassOrderType). */
UENUM(BlueprintType)
enum class EWW3MassOrderType : uint8
{
    Idle            = 0,
    Move            = 1,
    AttackMove      = 2,
    AttackTarget    = 3,
    Guard           = 4,
    Dugout          = 5,
    Retreat         = 6,
    VacateDugout    = 7, // Fixes P1-SIM-05 / P1-GAME-04 dugout soft-lock
    ForceFireGround = 8, // Ctrl+Click
    ReverseMove     = 9, // Armor reverse kite
    Patrol          = 10,
    Scatter         = 11
};

/** Zero-allocation 8-slot inline waypoint ring buffer for Shift+RMB order queueing. */
USTRUCT()
struct WW3RTSCORE_API FWW3QueuedOrder
{
    GENERATED_BODY()
    EWW3MassOrderType OrderType = EWW3MassOrderType::Idle;
    FWW3FixedVec2 GoalFixedPos;
    uint32 TargetDeterministicId = 0;
};

USTRUCT()
struct WW3RTSCORE_API FWW3OrderQueueFragment : public FMassFragment
{
    GENERATED_BODY()
    static constexpr int32 MaxQueuedOrders = 8;
    FWW3QueuedOrder Queue[MaxQueuedOrders];
    uint8 Head = 0;
    uint8 Count = 0;
};

/** Pure deterministic fixed-point kinematics (replaces float YawDeg/Velocity in sim; presentation reads interpolated copy). */
USTRUCT()
struct WW3RTSCORE_API FWW3DeterministicKinematicsFragment : public FMassFragment
{
    GENERATED_BODY()
    FWW3FixedVec2 FixedPos;
    FWW3FixedVec2 VelocityMmPerSec;
    int32 Yaw4096 = 0;
    int32 TurretYaw4096 = 0;
    int32 RadiusMm = 550;
    int32 MaxSpeedMmPerSec = 4500;
    int32 AccelMmPerSecSq = 18000;   // Crisp Generals-bar acceleration (<150ms response)
    int32 TurnRate4096PerSec = 2400; // Crisp neutral steer without 55-deg deadzone
};

/** Client-only visual/LOD presentation fragment (explicitly EXCLUDED from lockstep FNV-1a checksum). */
USTRUCT()
struct WW3RTSCORE_API FWW3PresentationFragment : public FMassFragment
{
    GENERATED_BODY()
    FVector RenderWorldPos = FVector::ZeroVector;
    float RenderYawDeg = 0.f;
    float RenderTurretYawDeg = 0.f;
    float VisualScale = 1.f;
    float AnimPhase = 0.f;
    float MuzzleFlashTimer = 0.f;
    uint8 CurrentLOD = 2;       // 0=Close, 1=Mid, 2=Far (mapped to 1-based ForcedLodModel = CurrentLOD+1)
    uint8 bVisibleToLocalTeam = 1; // Driven by multi-team UWW3FogOfWarSubsystem
};

/** Tag for static non-ticking building/town proxies sharing the unified SpatialHash & combat pipeline. */
USTRUCT()
struct WW3RTSCORE_API FWW3StaticStructureTag : public FMassTag
{
    GENERATED_BODY()
};

USTRUCT()
struct WW3RTSCORE_API FWW3ActorProxyFragment : public FMassFragment
{
    GENERATED_BODY()
    TWeakObjectPtr<AActor> ProxyActor; // Non-ticking visual actor (bCanEverTick = false)
    EWW3SimEntityKind Kind = EWW3SimEntityKind::Building;
    int32 TownOrSiteId = INDEX_NONE;
};
```

### 3.2 Double-Buffered Deterministic Tick Pipeline (`UWW3MassBattleSubsystem` + `UWW3LockstepSubsystem`)
Replaces the dead `UWW3MassSimProcessor` and single-pass in-place HP mutation (`P0-SIM-02`, `P0-SIM-03`):

```cpp
/** Implemented by every deterministic world subsystem ticked by UWW3LockstepSubsystem at fixed 20Hz (50ms). */
class WW3RTSCORE_API IWW3SimTickable
{
public:
    virtual ~IWW3SimTickable() = default;
    virtual void OnSimTick(uint32 TickNumber, int32 FixedDtMs, class UWW3LockstepSubsystem& Lockstep) = 0;
    virtual uint64 ComputeSimChecksum(uint64 RunningHash) const = 0;
};
```

**Canonical Fixed-Step Execution Order (Every 50ms Tick):**
1. **`Phase 1 — Command Ingestion`:** `PopCommandsForTick(Tick)` sorted by `(PlayerId, SequenceId)` -> updates `FWW3OrderFragment` / `FWW3OrderQueueFragment` (handling `VacateDugout`, `TargetDeterministicId`, `Shift` append).
2. **`Phase 2 — Navigation & Spatial Index`:** Advance budgeted flow-field queue (`MaxFlowFieldRebuildsPerTick = 2`, tick-counter LRU `64` slots, dirty-region invalidation) -> chunk-iterate all alive Mass units + static structure proxies into `FWW3SpatialHashGrid` configured with `FWW3MapBounds`, sorting each non-empty cell by `DeterministicId`.
3. **`Phase 3 — Target & Fire (Read-Only HP)`:** Chunk-iterate combat fragments -> scan up to full `Combat.RangeUU` (removing the `4500 UU` MLRS cap!) -> emit staged `FWW3PendingDamageEvent` (for hitscan/instant impacts) or spawn entry in `UWW3BallisticsSubsystem` (for arcing shells/missiles/barrages, fixing `P0-VIS-04`), plus append client `FWW3VfxEvent` to preallocated ring buffer. **Zero in-place HP mutation** (eliminates Team 0 first-mover bias).
4. **`Phase 4 — Damage, Morale & Deferred Destruction`:** Apply all `FWW3PendingDamageEvent`s using single canonical armor/cover/suppression ruleset (`WW3CombatRules::EvaluateDamage` — fixing `P1-SIM-04`), record morale casualties & Zealous fervor, emit `OnEntityKilled` delegate, and queue dead `FMassEntityHandle`s for `Defer().DestroyEntities(...)` (zero entity leak).
5. **`Phase 5 — Movement & RVO2 Steering`:** Chunk-iterate kinematics -> sample macro flow field + unified zero-alloc `ComputeSteering(TArrayView<const FWW3NavAgentState>)` (with bridge convoy discipline) -> commit `FixedPos`.
6. **`Phase 6 — Territory, Town Economy, FoW & AI`:** Tick 8-team `UWW3TerritorySubsystem` / `UWW3TownEconomySubsystem`, update multi-team `UWW3FogOfWarSubsystem` (hiding enemy Mass units), tick deterministic `UWW3AISubsystem`.
7. **`Phase 7 — Complete Checksum`:** Hash `FixedPos`, `VelocityMmPerSec`, `Yaw4096`, `HP`, `bAlive`, `CooldownRemaining`, `Morale01`, `Suppression01`, `OrderType`, `TownState`, and `Lockstep.GetRngState()`.
8. **`Client Render Pass (Variable Frame Rate, Outside Sim)`:** Distance-sort `LOD0Budget`, cull enemy instances via local team FoW, upload `NumCustomDataFloats = 4` (`[0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash, [3]=HP01`) with batched ISM updates, drain `FWW3VfxEvent` ring buffer into pooled Niagara GPU components (zero `SpawnActor`).

---

## 4. Core Delegates, Unified Combat Rules & Navigation Interface

### 4.1 Single Canonical Combat & Cover Math (`Source/WW3RTSCore/Public/WW3CombatRules.h` — NEW)
Eliminates conflicting multipliers across `WW3MassBattleSubsystem`, `WW3PhysicsSubsystem`, and `WW3CombatSubsystem` (`P1-SIM-04`):
- **Directional Armor (`EWW3ArmorArc`):** Front (`< 45°`): `0.78×` (Heavy) / `1.0×` (Light); Side (`45°–135°`): `1.35×` / `1.15×`; Rear (`> 135°`): `2.10×` / `1.45×`.
- **Cover Reduction:** Light `0.75×`, Heavy `0.50×`, Dugout `0.42×` (`0.65×` vs HE/Artillery), Garrison `0.35×`.
- **Cover Normal Convention:** All cover points store `OutwardCoverNormal` (pointing **away from wall toward protected unit**); `UWW3CombatSubsystem::RegisterCoverPoint` negates wall-facing `+Fwd` once on ingest so `EvaluateCoverAt` and `FTactixCoverSystem::ScoreOne` share the exact same sign!
- **Suppression Penalties:** Suppressed (`0.55×` speed, `1.45×` cooldown); Pinned (`0.15×` speed, `2.25×` cooldown).

### 4.2 Authoritative Simulation Delegates (`UWW3MassBattleSubsystem`)
```cpp
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3EntityKilled, uint32 /*VictimId*/, uint32 /*KillerId*/, int32 /*VictimTeam*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownStateChanged, int32 /*TownId*/, int32 /*NewOwnerTeam*/, uint8 /*NewTier*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3SelectionChanged, int32 /*LocalPlayerId*/, int32 /*SelectedCount*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3CombatAlert, FVector /*WorldPos*/, FName /*AlertType*/, FText /*Message*/);
```

### 4.3 Budgeted Navigation Interface (`Source/WW3RTSCore/Public/WW3PathfindingSubsystem.h`)
```cpp
struct WW3RTSCORE_API FWW3FlowFieldQueryResult
{
    FVector2D Direction = FVector2D::ZeroVector;
    bool bFromCachedField = false; // false = direct/A* fallback while macro field is queued in budget
};

// Added methods on UWW3PathfindingSubsystem:
void ConfigureBounds(const FWW3MapBounds& InBounds);
bool LoadBakedNavGrid(const FString& MapId); // Eliminates 51,200 startup raycasts when baked asset exists
void AdvanceFlowFieldBudget(uint32 CurrentSimTick, int32 MaxRebuildsThisTick = 2);
FWW3FlowFieldQueryResult SampleMacroFlowField(const FWW3FixedVec2& UnitPos, const FWW3FixedVec2& GoalPos, uint8 Domain, uint32 CurrentSimTick);
void ClearCraterPenalty(const FVector& WorldPos, float RadiusUU);
FVector2D ComputeSteeringZeroAlloc(const FWW3NavAgentState& Self, TArrayView<const FWW3NavAgentState> Neighbors, const FVector2D& DesiredDir) const;
```

---

## 5. Data Tables, DataAssets & Economy Contracts (Wave 1–2 Forward-Compatible)

### 5.1 Canonical Registry (`Source/WW3RTSUnits/Public/WW3UnitDataAssets.h` — Evolved, Not Duplicated)
Replaces scattered JSON parsing + hardcoded `WW3PagesDevSystems.cpp` C++ overrides:
- **`EWW3FactionBloc`**: `WesternNATO`, `EasternBloc`, `ShiaAndAllies`, `RegionalPowers` (4 architectural & unit sets; canonical **22 nations**, zero `EU`).
- **`FWW3UnitSpecRow : FTableRowBase`**: `FactionKey`, `UnitKey`, `DisplayName` (non-empty enforced), `Bloc`, `UnitClass`, `TechTier (1..3)`, `CostFunds`, `BuildTimeSec`, `RequiredBuildingKey`, `MaxHP`, `Damage`, `RangeUU`, `FireCooldownSec`, `SplashRadiusUU`, `MoveSpeedUU`, `TurnRateDeg`, `TargetDimensionsCm (FVector)`, `SoftMeshLOD0/1/2`, `SoftVATTexture`, `SoftIcon`, `WeakToHint`.
- **`FWW3TownTierDef`**: `Tier (1=Outpost, 2=LogisticsTown, 3=FortifiedCity)`, `UpgradeCostFunds`, `UpgradeTimeSec`, `IncomePerSec`, `SupplyRadiusUU`, `MaxGarrisonSlots`, `DefenseHardpoints`, `TierMeshByBloc[4]`.
- **`FWW3PerkEffect`**: `EWW3PerkEffectKind { WeaponRangeMult, DamageMult, HPMult, SpeedMult, CostDiscount, ProdSpeedMult, ArmorPenBonus, StealthDetectRadius, UnlockUnitKey, UnlockActivePowerKey }`, `TargetClassMask`, `Value`.

---

## 6. UI ViewModel & CommonUI Navigation Contracts (`WW3RTSUI`)

### 6.1 Immediate Wave 0 Crash & Error Fixes (Frozen Guardrails)
1. **GC-Rooted Minimap & HUD Textures (`P0-TOOL-04`):** Every `UTexture2D*` / `UCanvasRenderTarget2D*` submitted to `FCanvas` in `AWW3HUD` and `FWW3MinimapRenderer` MUST be backed by a `UPROPERTY()` `TObjectPtr<>` (never raw unrooted pointers) and checked with `IsValid(Tex) && Tex->GetResource() != nullptr` before enqueuing `FCanvasTileItem`.
2. **GC-Rooted Audio Decks (`P1-SIM-02`):** `FBuiltinDeck` MUST be a `USTRUCT()` with `UPROPERTY() TObjectPtr<UAudioComponent> Comp = nullptr;`, stored in `UPROPERTY() TArray<FBuiltinDeck> BuiltinDecks;` inside `UWW3AudioSubsystem`.
3. **CommonUI Back Action (`P1-TOOL-02`):** Until Wave 5 registers a `UCommonUIInputData` asset with `DefaultBackAction`, `UWW3CommonMenuWidget` sets `bIsBackHandler = false` so `LogUIActionRouter` emits zero errors on boot while `Escape` continues routing through `HandleEscapePressed()`.

### 6.2 Frozen Wave 1 -> Wave 5 HUD ViewModel (`Source/WW3RTSUI/Public/WW3HUDViewModel.h` — NEW)
Decouples `WW3RTSUI` from direct `AWW3GameMode`/`AWW3Entity` internals so `lane-ui` and `lane-gameplay` never block each other:
```cpp
USTRUCT(BlueprintType)
struct WW3RTSUI_API FWW3HUDViewModel
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly) FName FactionKey;
    UPROPERTY(BlueprintReadOnly) FText CommanderDisplayName;
    UPROPERTY(BlueprintReadOnly) int32 Funds = 0;
    UPROPERTY(BlueprintReadOnly) int32 IncomePerSec = 0;
    UPROPERTY(BlueprintReadOnly) int32 PowerProduced = 0;
    UPROPERTY(BlueprintReadOnly) int32 PowerConsumed = 0;
    UPROPERTY(BlueprintReadOnly) int32 TechTier = 1;           // 1..3
    UPROPERTY(BlueprintReadOnly) int32 GeneralPoints = 0;
    UPROPERTY(BlueprintReadOnly) int32 TownsOwned = 0;
    UPROPERTY(BlueprintReadOnly) int32 TownsTotal = 0;
    UPROPERTY(BlueprintReadOnly) float MoralePercent = 100.f;
    UPROPERTY(BlueprintReadOnly) int32 SelectedCount = 0;
    UPROPERTY(BlueprintReadOnly) bool bHasDozerSelected = false; // Drives Dozer-only Build Palette (P0-UI-03)
    UPROPERTY(BlueprintReadOnly) bool bHasTownSelected = false;
    UPROPERTY(BlueprintReadOnly) int32 SelectedTownTier = 0;
    UPROPERTY(BlueprintReadOnly) int32 ActiveUnitCount = 0;
    UPROPERTY(BlueprintReadOnly) float MatchTimeSeconds = 0.f;
};
```


---

## Wave 5 Frozen Contracts (`W5-FactionIdentityVAT`)

### 1. `FWW3FactionVisualRegistry` (`Source/WW3RTSCore/Public/WW3FactionVisualRegistry.h`)
- **4 Distinct Architectural Blocs (`EWW3FactionBloc`):**
  - `WesternNATO` (`West` / `W`): `US, GB, FR, DE, IL, UA, TR, SA, AE, EG`
  - `EasternEurasian` (`East` / `E`): `RU, CN, KP, PK`
  - `AxisResistance` (`Axis` / `M`): `IR, RS, DW, RV, OB`
  - `IndoPacific` (`Pac` / `P`): `IN, JP, KR`
- **60 Zero-Overlap Building StaticMeshes:** `/Game/Assets/Blocs/{West,East,Axis,Pac}/SM_WW3_{W,E,M,P}_{hq,barracks,factory,gen,airfield,turret,sam,uplink,radio,depot,econ,shipyard,coast,tunnel,fort}`
- **3 Distinct Territorial Town Hub StaticMeshes:** `/Game/Assets/Towns/SM_WW3_Town_{T1_Outpost,T2_Logistics,T3_RegionalHub}`
- **5 Distinct Infantry Role StaticMeshes:** `/Game/Assets/Infantry/SM_WW3_Inf_{Rifleman,ATGM,Sniper,Engineer,Commander}`
- **6 Realistic Unit Replacement StaticMeshes:** `/Game/Assets/Units/SM_WW3_Unit_{HeavyMBT,Gunboat,Frigate,Submarine_W,Submarine_E,Technical}` + 4 3D theater trees `/Game/Assets/Environment/SM_WW3_Env_Tree_{Pine,Oak,Cypress,Olive}`
- **GPU Vertex Animation Texture (VAT):**
  - Mesh: `/Game/Assets/Infantry/SM_WW3_MassSoldier_VAT` (UV1 encodes normalized vertex index `U = (vIdx + 0.5) / NumVerts`)
  - Position Texture: `/Game/Assets/Infantry/T_WW3_Soldier_VAT_Pos` (`NumVerts × 32` linear `TC_HDR` / `TMGS_NO_MIPMAPS` / `TF_Nearest`, encoding XYZ displacement in cm packed as `(delta / 80.0) * 0.5 + 0.5` in RGB across 4 states × 8 frames = 32 rows: `[0..7]=Idle, [8..15]=Sprint, [16..23]=CrouchFire, [24..31]=Death`)
  - Material: `/Game/Materials/M_WW3_Soldier_VAT` (`used_with_instanced_static_meshes = True`, WPO reading `PerInstanceCustomData[1]` packed via `FWW3FactionVisualRegistry::PackVATStatePhase(StateIdx, Phase01)` and `PerInstanceCustomData[0]` for subtle team accent tint).
- **CI Gates:**
  - `Tools/ww3_asset_pipeline/validate_w5_uniqueness.py`: Asserts 0% cross-bloc building overlap across all 22 nations AND 0 `/Game/ImportedFromBrowser/Models/` references in `Content/Data/ww3_spec_manifest.json`.
  - `-WW3VerifyWave5 -WW3VerifyExit`: Writes `Saved/Logs/WW3_Wave5Verify.json` asserting `result == "PASS"`, `cross_bloc_building_overlap == 0`, `bloc_buildings_loaded == 60`, `infantry_roles_loaded == 5`, `town_tiers_loaded == 3`, `vat_material_ok == true`, `imported_browser_model_refs == 0`.


---

## Wave 6 Frozen Contracts (`W6-CommonUIParityShip`)

### 1. Shallow CommonUI Stack & Multi-Res HUD Layout (`WW3RTSUI`)
- **`UWW3RootMenuLayout` & `UWW3CommonMenuScreen`** (`Source/WW3RTSUI/Public/WW3RootMenuLayout.h`): Hosts `UCommonActivatableWidgetStack` `MenuStack` + `ModalStack` with `GetDesiredInputConfig()` returning `FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture)` and `bIsBackHandler = false` (zero `LogUIActionRouter` errors).
- **`FWW3HUDLayoutMetrics`** (`Source/WW3RTSUI/Public/WW3HUDViewModel.h`): Resolution-independent DPI-scaled anchor rects (`TopWarbar`, `TopUtility`, `Minimap`, `AlertFeed`, `UnitInspector`, `CommandCard`, `FloatingTactical`) mathematically verified non-overlapping across `1280x720`, `1920x1080`, `2560x1440`, `3840x2160`, and `3440x1440`.
- **`FWW3SaveSlotSummary`** (`Source/WW3RTSUI/Public/WW3HUDViewModel.h`): Persisted JSON disk save slots (`Saved/SaveGames/WW3_QuickSave.json` & `Slot1..3`) driving `Continue`, `Load Game`, and Pause Menu `Save Match`.

### 2. Native Audio (Zero WebBrowser / CEF) & Content Hygiene
- Remove `WebBrowser` & `HTTPServer` from `WW3RTSAudio.Build.cs`, disable `WebBrowserWidget` in `WW3.uproject`, retire `SWebBrowser` YouTube overlay in `WW3SoundtrackBridge`, and play 100% native built-in soundtrack (`Content/Audio/Music/*`).
- Relocate all 41 textures from `Content/ImportedFromBrowser/Textures/` to `/Game/UI/Portraits/` & `/Game/UI/Backgrounds/T_MenuWorld`; purge ALL `/Game/ImportedFromBrowser/` entries from `Config/DefaultGame.ini`, `Content/Data/ww3_spec_manifest.json`, and C++; move `Content/ImportedFromBrowser/` to `_Archive/ImportedFromBrowser/`, `Content/Maps/L_AuditStage.umap` to `_Archive/Maps/`, and dead root `.py` scripts to `_Archive/legacy_scripts/`.
- **Verification Gate (`-WW3VerifyWave6 -WW3VerifyExit` -> `Saved/Logs/WW3_Wave6Verify.json`):** Asserts `common_ui_parity_ok`, `hud_layout_no_overlap_multi_res`, `zero_imported_browser_refs`, `portraits_loaded >= 22`, `flags_loaded >= 22`, `tutorial_steps == 7`, `missions_wired == 6`, `save_load_roundtrip_ok`, `native_audio_no_webbrowser`, plus Win64 Shipping `RunUAT BuildCookRun` exit `0` with 0 `ImportedFromBrowser` cooked packages.
