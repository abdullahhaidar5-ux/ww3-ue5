#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MassEntityTypes.h"
#include "WW3MassFragments.h"
#include "WW3MapBounds.h"
#include "WW3SpatialHashGrid.h"
#include "WW3MassProcessors.h"
#include "WW3MassBattleSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UWW3LockstepSubsystem;

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3EntityKilled, uint32 /*VictimId*/, uint32 /*KillerId*/, int32 /*VictimTeam*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3TownStateChanged, int32 /*TownId*/, int32 /*NewOwnerTeam*/, uint8 /*NewTier*/);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnWW3SelectionChanged, int32 /*LocalPlayerId*/, int32 /*SelectedCount*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnWW3CombatAlert, FVector /*WorldPos*/, FName /*AlertType*/, FText /*Message*/);

/** VFX/Audio event emitted by the deterministic Mass simulation for Niagara GPU VFX consumption. */
USTRUCT(BlueprintType)
struct WW3RTSCORE_API FWW3MassCombatEvent
{
    GENERATED_BODY()

    enum class EKind : uint8
    {
        Tracer,
        MuzzleFlash,
        Explosion,
        ArtilleryCrater,
        UnitDestroyed
    };

    EKind Kind = EKind::Tracer;
    FVector StartWorld = FVector::ZeroVector;
    FVector EndWorld = FVector::ZeroVector;
    float Scale = 1.f;
    uint8 WeaponClass = 0;
    int32 TeamId = 0;
};

/** External non-Mass structure/building combat target synced from AWW3GameMode for cross-universe fire. */
struct WW3RTSCORE_API FWW3ExternalCombatTarget
{
    uint32 ProxyId = 0;
    int32 TeamId = 0;
    FVector WorldPos = FVector::ZeroVector;
    float RadiusUU = 200.f;
    float HP = 500.f;
};

/** Archetype visual descriptor mapping a unit class + faction group to a real 3D mesh & scale. */
USTRUCT()
struct FWW3MassArchetypeVisual
{
    GENERATED_BODY()

    FName Key = NAME_None;
    EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
    int32 TeamId = 0;
    float VisualScale = 1.f;
    float ZOffset = 0.f;
    float MeshYawOffsetDeg = 0.f;
    float TurretYawOffsetDeg = 0.f;
    float TurretZOffset = 0.f;
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD0 = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD1 = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD2 = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> TurretMesh = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD0 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD1 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD2 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> TurretISM = nullptr;
    TArray<FTransform> PendingLOD0;
    TArray<FTransform> PendingLOD1;
    TArray<FTransform> PendingLOD2;
    TArray<FTransform> PendingTurretTransforms;
    TArray<float> PendingCustomDataLOD0; // 4 floats per instance: [0]=TeamId, [1]=AnimPhase, [2]=MuzzleFlash, [3]=HP01
    TArray<float> PendingCustomDataLOD1;
    TArray<float> PendingCustomDataLOD2;
    TArray<float> PendingTurretCustomData;
};

/** High-performance 500v500 (1,000+ active units) Mass Entity RTS Simulation & Tiered 3D Renderer:
 *  - Zero per-unit AActor/ACharacter overhead: all units live as UE 5.8 Mass Entities
 *  - Chunked FMassEntityQuery::ForEachEntityChunk deterministic pipeline (WW3MassProcessors)
 *  - Integer millimeter movement, O(N) spatial hash avoidance, budgeted 64-slot macro flow fields
 *  - Canonical WW3CombatRules directional armor, Zealous morale (never routs), supply-line ammo refill
 *  - Tiered 3D Representation: 1-indexed ForcedLodModel (1/2/3), distance-sorted LOD0Budget, FoW enemy culling, 4-float PerInstanceCustomData. */
UCLASS()
class WW3RTSCORE_API UWW3MassBattleSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxLOD0Instances = 140;
    static constexpr float LOD0DistSqUU = 3800.f * 3800.f;
    static constexpr float LOD1DistSqUU = 9500.f * 9500.f;
    static constexpr float MapHalfExtentUU = 21000.f;

    FOnWW3EntityKilled OnEntityKilled;
    FOnWW3TownStateChanged OnTownStateChanged;
    FOnWW3SelectionChanged OnSelectionChanged;
    FOnWW3CombatAlert OnCombatAlert;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Configures canonical battlefield bounds shared with SpatialHashGrid and movement clamping. */
    void ConfigureMapBounds(const FWW3MapBounds& InBounds);

    /** Sets the local player team index used for Fog of War enemy culling (default 0). */
    void SetLocalPlayerTeam(int32 InLocalPlayerTeam) { LocalPlayerTeam = InLocalPlayerTeam; }

    /** Destroys all active Mass combat entities and resets pools. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Mass")
    void ClearAllUnits();

    /** Spawns a full combined-arms 500v500 (or custom per-side count) deterministic battle in Mass ECS via BatchCreateEntities. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Mass")
    void SpawnCombinedArmsBattle(FName Team0Faction, FName Team1Faction, int32 UnitsPerSide = 500, int64 DeterministicSeed = 20261225);

    /** Batch-spawns one side's combined-arms army formation using a single BatchCreateEntities call. */
    void SpawnArmyFormation(int32 TeamId, FName FactionKey, int32 UnitCount);

    /** Spawns a single combat unit inside UE 5.8 Mass Entity and returns its DeterministicId. */
    uint32 SpawnMassUnit(
        int32 TeamId,
        FName FactionKey,
        FName UnitKey,
        EWW3MassUnitClass UnitClass,
        const FVector& WorldPos,
        float YawDeg,
        float MaxHP,
        float Damage,
        float RangeUU,
        float MoveSpeedUU,
        float FireCooldownSec,
        int32 MaxAmmo,
        uint8 WeaponClass,
        uint8 ArmorClass,
        float SplashRadiusUU = 0.f
    );

    /** Advances deterministic fixed-step simulation + tiered 3D ISM visual upload for the current frame. */
    void TickMassBattle(float FrameDeltaSeconds, const FVector& CameraWorldPos);

    /** Executes exactly ONE deterministic fixed simulation step (used by lockstep and headless stress tests). */
    void ExecuteDeterministicTick(float FixedDt);

    /** Runs a headless 500v500 deterministic parity & performance benchmark (2 identical seeded runs, PathSys enabled when built). */
    struct FStressTestReport
    {
        int32 TotalUnitsSpawned = 0;
        int32 Team0Alive = 0;
        int32 Team1Alive = 0;
        int32 TicksSimulated = 0;
        double AvgTickMs = 0.0;
        double MaxTickMs = 0.0;
        uint64 ChecksumRunA = 0;
        uint64 ChecksumRunB = 0;
        bool bDeterministicMatch = false;
        bool bUnder4msBudget = false;
        float FlowCacheHitRate = 0.f;
        bool bPathfindingUsed = false;
    };
    FStressTestReport Run500v500StressAndParityTest(int32 UnitsPerSide = 500, int32 TicksToSimulate = 120, int64 Seed = 20261225LL);
    FStressTestReport LaunchStressTest(int32 UnitsPerSide = 500, int32 TicksToSimulate = 120, int64 Seed = 20261225LL)
    {
        return Run500v500StressAndParityTest(UnitsPerSide, TicksToSimulate, Seed);
    }

    // ---- Player selection & tactical command API (100% compatible with Enhanced Input & HUD)
    void ClearSelection();
    int32 SelectUnitsInScreenBox(APlayerController* PC, const FVector2D& BoxMin, const FVector2D& BoxMax, int32 PlayerTeam, bool bAdditive);
    int32 SelectAllCombatUnits(int32 PlayerTeam, bool bExcludeDugouts = true);
    int32 SelectAllFriendly(int32 PlayerTeam, bool bExcludeDugouts = true) { return SelectAllCombatUnits(PlayerTeam, bExcludeDugouts); }
    int32 SelectSameTypeNearWorld(const FVector& WorldPos, int32 PlayerTeam, float RadiusUU = 5000.f);
    void IssueOrderToSelected(EWW3MassOrderType OrderType, const FVector& TargetWorld, uint32 TargetUnitId = 0, bool bLineFormation = false, const FVector& LineStart = FVector::ZeroVector, const FVector& LineEnd = FVector::ZeroVector);
    void OrderSelectedDigIn();
    void OrderSelectedVacateDugout();
    void StopSelectedUnits();

    // ---- Wave 3 Frozen Cross-Lane Command & Cross-Universe Combat API
    uint32 SelectSingleUnitNearWorld(const FVector& WorldPos, int32 TeamId, float MaxDistUU = 350.f, bool bAdditive = false);
    void SelectHandlesByIds(const TArray<uint32>& DeterministicIds, bool bAdditive = false);
    void IssueOrderToHandles(const TArray<uint32>& DeterministicIds, EWW3MassOrderType OrderType, const FVector& GoalWorld, uint32 TargetDetId = 0, bool bQueueWaypoint = false, int32 PlayerId = 0);
    void ApplyExternalDamageInRadius(const FVector& CenterWorld, float RadiusUU, float Damage, int32 AttackerTeam, uint8 WeaponClass = 3);
    bool FindNearestEnemyMassUnit(const FVector& WorldPos, int32 MyTeam, float MaxRangeUU, uint32& OutDetId, FVector& OutWorldPos) const;
    void SetExternalStructureTargets(const TArray<FWW3ExternalCombatTarget>& Targets);
    void DrainExternalStructureDamage(TArray<TPair<uint32, float>>& OutDamage);

    // Internal helpers accessed by FWW3MassProcessorPipeline
    const TArray<FWW3ExternalCombatTarget>& GetExternalStructureTargets() const { return ExternalStructureTargets; }
    void AccumulateExternalStructureDamage(uint32 ProxyId, float DamageAmount);
    void RecordVisualTurretYaw(uint32 DeterministicId, float TurretYawDeg);

    // ---- HUD, Minimap, FoW & Niagara VFX consumers
    void ConsumeCombatEvents(TArray<FWW3MassCombatEvent>& OutEvents);
    void DrainCombatEvents(TArray<FWW3MassCombatEvent>& OutEvents) { ConsumeCombatEvents(OutEvents); }
    void StampFriendlyVisionToFoW(int32 PlayerTeam) const;

    struct FUnitSummary
    {
        uint32 DeterministicId = 0;
        int32 TeamId = 0;
        FVector WorldPos = FVector::ZeroVector;
        float HP = 0.f;
        float MaxHP = 1.f;
        float Morale01 = 1.f;
        float Suppression01 = 0.f;
        int32 Ammo = 0;
        int32 MaxAmmo = 1;
        EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
        bool bSelected = false;
        bool bInDugout = false;
        bool bInSupply = true;
    };
    void GatherRenderSnapshots(TArray<FUnitSummary>& OutUnits) const;

    int32 GetTotalUnitCount() const { return UnitHandles.Num(); }
    int32 GetAliveCount(int32 TeamId) const { return (TeamId == 0) ? AliveTeam0 : AliveTeam1; }
    int32 GetSelectedCount() const { return SelectedCount; }
    double GetLastTickMs() const { return LastSimTickMs; }
    double GetAvgTickMs() const { return AvgSimTickMs; }
    int32 GetLOD0Count() const { return LastLOD0Count; }
    int32 GetLOD1Count() const { return LastLOD1Count; }
    int32 GetLOD2Count() const { return LastLOD2Count; }
    bool HasVATMaterialActive() const { return SoldierVATMaterial != nullptr; }
    bool HasVATMeshActive() const { return SoldierVATMesh != nullptr; }
    uint64 ComputeDeterministicChecksum() const;

private:
    struct FUnitSpawnSpec
    {
        int32 TeamId = 0;
        FName FactionKey = NAME_None;
        FName UnitKey = NAME_None;
        EWW3MassUnitClass UnitClass = EWW3MassUnitClass::Infantry;
        FVector WorldPos = FVector::ZeroVector;
        float YawDeg = 0.f;
        float MaxHP = 150.f;
        float Damage = 18.f;
        float RangeUU = 2200.f;
        float MoveSpeedUU = 440.f;
        float FireCooldownSec = 0.85f;
        int32 MaxAmmo = 18;
        uint8 WeaponClass = 0;
        uint8 ArmorClass = 0;
        float SplashRadiusUU = 0.f;
    };

    FMassArchetypeHandle UnitArchetype;
    bool bArchetypeReady = false;
    FWW3MassProcessorPipeline SimPipeline;
    FMassEntityQuery ExternalDamageQuery;
    FMassEntityQuery VATStateQuery;

    FWW3MapBounds MapBounds;
    TArray<FMassEntityHandle> UnitHandles;
    TArray<FWW3MassSpatialProxy> SpatialProxies;
    TMap<uint32, int32> DeterministicIdToIndex; // Used ONLY for O(1) lookup by ID, NEVER iterated!
    FWW3SpatialHashGrid SpatialGrid;
    TArray<FWW3ExternalCombatTarget> ExternalStructureTargets;
    TMap<uint32, float> PendingExternalDamage;
    TMap<uint32, float> ScratchTurretYawByDetId;
    TMap<uint32, float> ScratchVATPackedByDetId;

    // Preallocated zero-churn member scratch buffers (zero per-frame local TArray heap allocs)
    TArray<FWW3LockstepCommand> ScratchCommands;
    TMap<uint32, FWW3UnitCommandAssignment> ScratchCommandLookup;
    TArray<FWW3PendingDamageEvent> ScratchPendingDamage;
    TMap<uint32, FIntPoint> ScratchVictimDamageRanges;
    TMap<uint32, uint16> ScratchAttackerKills;
    TArray<FMassEntityHandle> ScratchDeadHandles;
    TArray<uint32> ScratchDeadDetIds;
    TArray<FWW3KillNotification> ScratchKillNotifications;
    TArray<FWW3MassVisualCandidate> ScratchVisualCandidates;
    TArray<FTransform> ScratchSelectedRings;
    TArray<float> ScratchSelectedRingCustomData;
    TArray<FTransform> ScratchDugoutTransforms;
    TArray<FTransform> ScratchExtraTransforms;
    mutable TArray<TPair<uint32, uint64>> ScratchChecksumEntries;

    // Tiered 3D visual host actor + per-archetype ISM pools (zero AActor per unit)
    UPROPERTY() TObjectPtr<AActor> RenderHostActor = nullptr;
    UPROPERTY() TArray<FWW3MassArchetypeVisual> VisualArchetypes;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SelectionRingISM = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> DugoutISM = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> FallbackInfantryMesh = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> FallbackVehicleMesh = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> FallbackTankMesh = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> FallbackArtyMesh = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> FallbackAirMesh = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> SelectionRingMesh = nullptr;
    UPROPERTY() TObjectPtr<UMaterialInterface> SelectionRingMat = nullptr;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> SoldierVATMaterial = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> SoldierVATMesh = nullptr;

    TArray<FWW3MassCombatEvent> CombatEvents;

    uint32 NextDeterministicId = 1;
    int32 LocalPlayerTeam = 0;
    int32 AliveTeam0 = 0;
    int32 AliveTeam1 = 0;
    int32 SelectedCount = 0;
    int32 LastLOD0Count = 0;
    int32 LastLOD1Count = 0;
    int32 LastLOD2Count = 0;
    double LastSimTickMs = 0.0;
    double AvgSimTickMs = 0.0;
    double SimTickMsAccum = 0.0;
    double SimTimeSeconds = 0.0;
    double VisualSubstepSeconds = 0.0;
    int32 SimTickSamples = 0;
    bool bHeadlessBenchmarkMode = false;
    float DugoutVisualScale = 1.0f;
    float DugoutZOffset = 0.f;

    void EnsureArchetypeAndRenderHost();
    void InitializeUnitFragments(FMassEntityManager& EM, const FMassEntityHandle Handle, const FUnitSpawnSpec& Spec, uint32 DetId, uint8 VisIdx);
    uint8 ResolveOrCreateVisualArchetype(int32 TeamId, FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass);
    UStaticMesh* LoadRealUnitMesh(FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass) const;
    void UpdateTiered3DVisuals(const FVector& CameraWorldPos);
    void UploadISMPersistent(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Transforms, const TArray<float>* CustomDataFlat);
};
