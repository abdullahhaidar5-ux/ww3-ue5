#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MassEntityTypes.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "WW3MassFragments.h"
#include "WW3SpatialHashGrid.h"
#include "WW3MassBattleSubsystem.generated.h"

class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UWW3LockstepSubsystem;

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
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD0 = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD1 = nullptr;
    UPROPERTY() TObjectPtr<UStaticMesh> MeshLOD2 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD0 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD1 = nullptr;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ISM_LOD2 = nullptr;
    TArray<FTransform> PendingLOD0;
    TArray<FTransform> PendingLOD1;
    TArray<FTransform> PendingLOD2;
};

/** UE 5.8 Mass Processor registered with UMassEntitySubsystem for chunked Mass queries. */
UCLASS()
class WW3RTSCORE_API UWW3MassSimProcessor : public UMassProcessor
{
    GENERATED_BODY()

public:
    UWW3MassSimProcessor();

protected:
    virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
    virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
    FMassEntityQuery UnitQuery;
};

/** High-performance 500v500 (1,000+ active units) Mass Entity RTS Simulation & Tiered 3D Renderer:
 *  - Zero per-unit AActor/ACharacter overhead: all units live as UE 5.8 Mass Entities
 *  - Deterministic fixed-point movement, O(N) spatial hash avoidance & staggered targeting
 *  - Directional Front/Side/Rear armor, Zealous morale (never routs), supply-line ammo refill
 *  - Tiered 3D Representation: LOD 0 (close <=140), LOD 1 (mid VAT/animated), LOD 2 (far batched ISM)
 *  - Target: < 4.0ms/tick at 1,000 active units (500 per side). */
UCLASS()
class WW3RTSCORE_API UWW3MassBattleSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxLOD0Instances = 140;
    static constexpr float LOD0DistSqUU = 3800.f * 3800.f;
    static constexpr float LOD1DistSqUU = 9500.f * 9500.f;
    static constexpr float MapHalfExtentUU = 21000.f;

    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;

    /** Destroys all active Mass combat entities and resets pools. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Mass")
    void ClearAllUnits();

    /** Spawns a full combined-arms 500v500 (or custom per-side count) deterministic battle in Mass ECS. */
    UFUNCTION(BlueprintCallable, Category = "WW3|Mass")
    void SpawnCombinedArmsBattle(FName Team0Faction, FName Team1Faction, int32 UnitsPerSide = 500, int64 DeterministicSeed = 20261225);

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

    /** Runs a headless 500v500 deterministic parity & performance benchmark (2 identical seeded runs). */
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
    };
    FStressTestReport Run500v500StressAndParityTest(int32 UnitsPerSide = 500, int32 TicksToSimulate = 120, int64 Seed = 20261225LL);

    // ---- Player selection & tactical command API (100% compatible with Enhanced Input & HUD)
    void ClearSelection();
    int32 SelectUnitsInScreenBox(APlayerController* PC, const FVector2D& BoxMin, const FVector2D& BoxMax, int32 PlayerTeam, bool bAdditive);
    int32 SelectAllCombatUnits(int32 PlayerTeam, bool bExcludeDugouts = true);
    int32 SelectSameTypeNearWorld(const FVector& WorldPos, int32 PlayerTeam, float RadiusUU = 5000.f);
    void IssueOrderToSelected(EWW3MassOrderType OrderType, const FVector& TargetWorld, uint32 TargetUnitId = 0, bool bLineFormation = false, const FVector& LineStart = FVector::ZeroVector, const FVector& LineEnd = FVector::ZeroVector);
    void OrderSelectedDigIn();
    void StopSelectedUnits();

    // ---- HUD, Minimap, FoW & Niagara VFX consumers
    void ConsumeCombatEvents(TArray<FWW3MassCombatEvent>& OutEvents);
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
    uint64 ComputeDeterministicChecksum() const;

private:
    // Fast contiguous proxy cache synchronized with UE 5.8 Mass Entity fragments for O(N) spatial lookup
    struct FSpatialProxy
    {
        FMassEntityHandle Handle;
        uint32 DeterministicId = 0;
        int32 TeamId = 0;
        float X = 0.f;
        float Y = 0.f;
        float YawDeg = 0.f;
        float RadiusUU = 55.f;
        uint8 bAlive = 1;
        uint8 ArmorClass = 0;
    };

    FMassArchetypeHandle UnitArchetype;
    bool bArchetypeReady = false;

    TArray<FMassEntityHandle> UnitHandles;
    TArray<FSpatialProxy> SpatialProxies;
    TMap<uint32, int32> DeterministicIdToIndex; // Used ONLY for O(1) lookup by ID, NEVER iterated!
    FWW3SpatialHashGrid SpatialGrid;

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

    TArray<FWW3MassCombatEvent> CombatEvents;

    uint32 NextDeterministicId = 1;
    int32 AliveTeam0 = 0;
    int32 AliveTeam1 = 0;
    int32 SelectedCount = 0;
    int32 LastLOD0Count = 0;
    int32 LastLOD1Count = 0;
    int32 LastLOD2Count = 0;
    double LastSimTickMs = 0.0;
    double AvgSimTickMs = 0.0;
    double SimTickMsAccum = 0.0;
    int32 SimTickSamples = 0;
    bool bHeadlessBenchmarkMode = false;
    float DugoutVisualScale = 1.0f;
    float DugoutZOffset = 0.f;

    void EnsureArchetypeAndRenderHost();
    uint8 ResolveOrCreateVisualArchetype(int32 TeamId, FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass);
    UStaticMesh* LoadRealUnitMesh(FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass) const;
    void RebuildSpatialIndex(FMassEntityManager& EM);
    void ApplyLockstepCommands(FMassEntityManager& EM, uint32 TickNum);
    void UpdateTiered3DVisuals(const FVector& CameraWorldPos);

    static float ComputeDirectionalArmorMultiplier(const FVector2D& ShotDirNorm, float TargetYawDeg, const FWW3HealthFragment& Health);
    static float ComputeWeaponVsArmorMultiplier(uint8 WeaponClass, uint8 ArmorClass);
};
