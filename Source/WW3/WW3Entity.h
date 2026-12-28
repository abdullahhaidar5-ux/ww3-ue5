#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3Types.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3CombatMechanics.h"
#include "WW3Entity.generated.h"

class AWW3GameMode;
class AWW3CoverPropActor;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UPointLightComponent;
class UAudioComponent;
class UMaterialInstanceDynamic;

/** CoH3 Hyper-Realistic Battlefield Unit or Building:
 *  - 100% imported 3D military & architectural StaticMeshes with calibrated CoH3 proportions
 *  - Infantry render as 4-man tactical fireteams with sprint stride, combat lean, recoil, crouch/prone suppression & individual casualties
 *  - Armor & vehicles feature cannon recoil kickback, track dust clouds, engine pulse audio & battle damage smoke
 *  - Veterancy stars (0..3), unit-to-unit separation steering, directional Tactix cover, and sleek CoH3 selection rings. */
UCLASS()
class WW3_API AWW3Entity : public AActor
{
    GENERATED_BODY()

public:
    AWW3Entity();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    void InitEntity(AWW3GameMode* InGM, int32 InTeam, const FWW3FactionDef& Faction, const FWW3EntityDef& InDef, bool bStartConstructed);

    // --- state
    static constexpr int32 MaxQueuedWaypoints = 8;
    UPROPERTY(VisibleAnywhere, Category = "WW3") uint32 UniqueEntityId = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") int32 Team = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") FName FactionKey;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") FWW3EntityDef Def;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float Health = 100.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float MaxHealth = 100.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float Morale = 100.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float Suppression = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float Ammo = 16.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float MaxAmmo = 16.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bInSupplyArea = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3CoverLevel CurrentCover = EWW3CoverLevel::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") EWW3CombatCoverState CoverState = EWW3CombatCoverState::Exposed;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bInDugout = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bInGarrison = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") TWeakObjectPtr<AActor> GarrisonedBuilding;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") uint8 VehicleCritsMask = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") float DriverStunTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") float CritRepairAccumSec = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bConstructed = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float BuildProgress = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bSelected = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bDead = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") int32 KillCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") int32 VetRank = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float UnitXP = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3TacticalStance Stance = EWW3TacticalStance::Normal;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3VehicleKit VehicleKit = EWW3VehicleKit::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3InfantryKit InfantryKit = EWW3InfantryKit::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3RoofTurret RoofTurret = EWW3RoofTurret::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") int32 SmokeCharges = 2;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float SmokeCooldown = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") bool bPlayerRetreating = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") bool bAbandoned = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") float ReCrewProgress = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") int32 ReCrewTeam = -1;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Combat") float AbandonGraceTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bIsRepairing = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bIsSelling = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float SellTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bGuardOrder = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") FVector GuardAnchor = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") TWeakObjectPtr<AWW3Entity> GuardFollowTarget;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") EWW3SpyJob ActiveSpyJob = EWW3SpyJob::StealFunds;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float DisabledTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float EWDisabledTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bPoweredOffline = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float StealthRevealTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float SpecialCooldown = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") int32 AirWingPips = 4;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float AirWingRegenTimer = 0.f;
    float LastFireTime = -99.f;
    float LastHitTime = -99.f;
    float LastMoveTimeSec = -99.f;
    float ApsCooldownTimer = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") TArray<FName> CarriedUnitKeys;
    UPROPERTY() TArray<FWW3ProductionItem> Queue;
    UPROPERTY() FVector RallyPoint = FVector::ZeroVector;
    UPROPERTY() bool bHasRally = false;
    UPROPERTY() int32 JobPhase = 0;

    // --- Wave 3: Multi-waypoint queue, Force-Fire Ground & Independent Vehicle Turret
    UPROPERTY(Transient) uint32 MoveOrderGroupId = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Orders") TArray<FWW3UnifiedWaypoint> WaypointQueue;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Orders") bool bForceFireGround = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Orders") FVector ForceFireLocation = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Orders") bool bForceFireEntity = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Orders") TWeakObjectPtr<AWW3Entity> ForceFireTarget;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Turret") bool bHasIndependentTurret = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Turret") float TurretYawDeg = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3|Turret") float TurretTurnRateDegSec = 115.f;

    // --- Wave 3 Track 2: Kamikaze Drone & Realistic Aircraft Flight State
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3|Aircraft") bool bKamikazeDiving = false;
    bool bKamikazeDiveSoundPlayed = false;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> DroneBuzzAudioComp = nullptr;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> JetEngineAudioComp = nullptr;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> TurretTraverseAudioComp = nullptr;

    // --- Wave 5 Track 3: Animated Strategic Missile Silo Launch Sequence
    void TriggerSiloLaunchSequence(float PreLaunchSec = 1.25f, int32 SalvoCount = 4);
    bool IsSiloLaunching() const { return SiloLaunchTimer > 0.f; }

    // --- orders
    void OrderMove(const FVector& Dest, bool bAttackMove = false);
    void QueueWaypointOrder(EWW3MassOrderType OrderType, const FVector& TargetLoc, AWW3Entity* TargetEntity = nullptr);
    void ClearWaypointQueue();
    const TArray<FWW3UnifiedWaypoint>& GetWaypointQueue() const { return WaypointQueue; }
    void OrderForceFireGround(const FVector& TargetLoc);
    void OrderForceFireEntity(AWW3Entity* Target);
    void OrderAttack(AWW3Entity* Target);
    void OrderGuard(const FVector& Anchor);
    void OrderGuardEntity(AWW3Entity* FriendlyTarget);
    void OrderScatter(const FVector& AwayFromOrigin, int32 ScatterIdx = 0, int32 ScatterTotal = 1);
    void NotifyIncomingStrikeDanger(const FVector& StrikeWorldPos, float DangerRadiusUU);
    void OrderStop();
    void OrderBuild(AWW3Entity* Site);
    void OrderRepairBuilding(AWW3Entity* FriendlyBld);
    bool OrderDigIn();
    void OrderRetreat();
    void TriggerMoraleRout();
    void TriggerCrewBailOut();
    bool OrderGarrison(AActor* BuildingActor, FString* OutMsg = nullptr);
    bool EnterGarrison(AActor* BuildingActor, FString* OutMsg = nullptr);
    bool ExitGarrison(const FVector& ExitLoc = FVector::ZeroVector);
    bool IsGarrisoned() const { return bInGarrison && GarrisonedBuilding.IsValid(); }
    void SetStance(EWW3TacticalStance NewStance);
    bool TryPopSmoke();
    bool ToggleRepair();
    void ApplyFieldRepair(float RepairHP, float CritRepairSeconds);
    bool HasVehicleCrit(EWW3VehicleCritType Crit) const { return (VehicleCritsMask & WW3CombatConst::CritBit(Crit)) != 0; }
    bool HasAnyVehicleCrit() const { return VehicleCritsMask != 0; }
    void ClearVehicleCrit(EWW3VehicleCritType Crit);
    EWW3CombatCoverState GetCoverState() const { return CoverState; }
    bool BeginSell();
    bool ApplyVehicleKit(EWW3VehicleKit NewKit);
    bool ApplyInfantryKit(EWW3InfantryKit NewKit);
    bool ApplyRoofTurret(EWW3RoofTurret NewTurret);
    bool CancelLastQueueItem(float& OutRefund);
    bool TryBoardInto(AWW3Entity* Container, FString* OutMsg = nullptr);
    int32 UnloadCarriedUnits(const FVector& DropLoc);
    bool TryExecuteSpyJob(AWW3Entity* Target, FString* OutMsg = nullptr);
    bool TryActivateUnitSpecial(const FVector& TargetLoc, FString* OutMsg = nullptr);
    void SetDisabled(float Seconds);
    void RevealStealth(float Seconds);
    bool IsCloaked() const { return Def.bStealth && StealthRevealTimer <= 0.f; }
    bool IsDisabled() const { return DisabledTimer > 0.f || EWDisabledTimer > 0.f || bPoweredOffline; }
    void ConvertToTeam(int32 NewTeam);

    // --- combat / morale / veterancy / physics
    void ApplyHit(float Damage, AWW3Entity* Attacker, FName WeaponType = TEXT("rifle"), const FVector& ImpactDir = FVector::ZeroVector);
    void ApplyBlastImpulse(const FVector& BlastCenter, float BlastRadiusUU, float ExplosiveYieldKg);
    void AddMoraleShock(float Amount);
    void AwardKill(float VictimCost = 0.f);
    void SetSelected(bool bNew);
    EWW3NavDomain GetNavDomain() const;
    float GetMassTons() const { return VehiclePhys.MassTons; }
    FVector2D GetVelocity2D() const { return CurrentVel2D; }

    bool IsBuilding() const { return Def.IsBuilding(); }
    bool IsSuicideDrone() const;
    bool IsFPVDrone() const;
    void BeginCarrierLaunchLiftOff(float StartWorldZ);
    bool IsHeroUnit() const
    {
        if (Def.Key == TEXT("champ") && !Def.bForceCommander) return false;
        return Def.Category == EWW3Category::Infantry
            && (Def.Key == TEXT("hero") || Def.Key == TEXT("cleric") || Def.Cls == TEXT("hero") || Def.bLeader || Def.bForceCommander);
    }
    bool IsAlive() const { return !bDead && Health > 0.f; }
    bool IsCombatUnit() const { return !IsBuilding() && !Def.bNoAttack && Def.Weapon.Damage > 0.f; }
    bool IsSuppressed() const;
    bool IsPinned() const;
    EWW3SuppressionState GetSuppressionState() const;
    bool IsRouting() const { return RoutTimer > 0.f; }
    bool IsMoving() const { return bIsCurrentlyMoving; }
    bool IsIdle() const { return !bHasMove && !AttackTarget.IsValid() && !BuildSite.IsValid() && !RepairBuildingTarget.IsValid() && !bForceFireGround && !bForceFireEntity; }
    bool HasMoveOrder() const { return bHasMove; }
    bool IsAttackMoveOrder() const { return bAttackMove; }
    FVector GetMoveTarget() const { return MoveTarget; }
    AWW3Entity* GetAttackTarget() const { return AttackTarget.Get(); }
    bool IsOutOfAmmo() const { return !IsBuilding() && MaxAmmo > 0.f && Ammo <= 0.05f; }
    int32 GetAliveSquadMembers() const;
    float GetHealthRatio() const { return MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f; }
    float GetMoraleRatio() const { return FMath::Clamp(Morale / 100.f, 0.f, 1.f); }
    float GetAmmoRatio() const { return MaxAmmo > 0.f ? FMath::Clamp(Ammo / MaxAmmo, 0.f, 1.f) : 1.f; }
    float GetTopZ() const { return GetActorLocation().Z + VisualHeight; }
    float GetSelectRadius() const { return VisualRadius; }
    void SetBaseZ(float NewZ) { BaseZ = NewZ; }
    float RangeUU() const;
    float SightRadiusUU() const;

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> ModelPivot;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> TurretPivot;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> TurretMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> GunPivot;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> GunMesh;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> TrackMeshL;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> TrackMeshR;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> WheelComps;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SelectRing;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> CoverRing;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> LeaderAuraRing;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> DroneSensorComp;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> JetAfterburnerComp;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> JetAfterburnerCompR;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SiloDoorLComp = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> SiloDoorRComp = nullptr;
    UPROPERTY(Transient) TObjectPtr<UPointLightComponent> SiloWarningLight = nullptr;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> MuzzleLight;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> ExtraParts;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> AttachmentParts;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CompoundProps;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> FlagBannerMesh;
    UPROPERTY() TObjectPtr<USceneComponent> RotorPivot;
    UPROPERTY() TObjectPtr<USceneComponent> TailRotorPivot;
    UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> SkelParts;
    UPROPERTY() TArray<TObjectPtr<USceneComponent>> SquadPivots;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> SquadMeshComps;
    TArray<int32> InfantryVisualHandles;

private:
    UPROPERTY() TObjectPtr<AWW3GameMode> GM;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CoverRingMID;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LeaderAuraMID;
    float LeaderAuraYawDeg = 0.f;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DroneSensorMID;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> JetAfterburnerMID;
    uint8 JetAfterburnerLongAxis = 0; // 0=X, 1=Y, 2=Z
    float JetAfterburnerMeshMaxAxis = 100.f;
    float JetAfterburnerBaseLenUU = 260.f;
    float JetAfterburnerBaseRadUU = 42.f;

    TWeakObjectPtr<AWW3Entity> AttackTarget;
    TWeakObjectPtr<AWW3Entity> BuildSite;
    TWeakObjectPtr<AWW3Entity> RepairBuildingTarget;
    TWeakObjectPtr<AWW3CoverPropActor> DugoutProp;
    TWeakObjectPtr<AActor> PendingGarrisonTarget;
    FVector MoveTarget = FVector::ZeroVector;
    FVector BaseSquadOffsets[4];
    FVector DefaultSquadOffsets[4];
    FVector CoverSnapLocalOffsets[4];
    bool bHasCoverSnapSlots = false;
    bool bEngineLoopAttached = false;
    float DeflectedTextCooldown = 0.f;
    float TankSpottedBarkCooldown = 0.f;
    float BaseSquadYaws[4] = { 0.f, -12.f, 14.f, 5.f };
    float BaseSquadScales[4] = { 1.f, 1.f, 1.f, 1.f };
    float BaseSquadPhaseOffsets[4] = { 0.f, 1.57f, 3.14f, 4.71f };
    float BaseSquadFreqJitter[4]   = { 1.0f, 1.06f, 0.94f, 1.03f };
    float SoldierGroundOffsetZ[4]  = { 0.f, 0.f, 0.f, 0.f };
    float SoldierTargetGroundZ[4]  = { 0.f, 0.f, 0.f, 0.f };
    float SoldierPostureZ[4]       = { 0.f, 0.f, 0.f, 0.f };
    float SoldierPitchDeg[4]       = { 0.f, 0.f, 0.f, 0.f };
    float SoldierRollDeg[4]        = { 0.f, 0.f, 0.f, 0.f };
    float SoldierYawDeg[4]         = { 0.f, 0.f, 0.f, 0.f };
    float SoldierRecoilAlpha[4]    = { 0.f, 0.f, 0.f, 0.f };
    float SoldierCollapseAlpha[4]  = { 0.f, 0.f, 0.f, 0.f };
    float SoldierFallPitchSign[4]  = { -1.f, 1.f, -1.f, 1.f };
    float SoldierFallRollSign[4]   = { 1.f, -1.f, 1.f, -1.f };
    int32 SquadLastPoseIdx[4]      = { -1, -1, -1, -1 };
    FVector2D SoldierLagOffset[4]  = { FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector };
    float SoldierSpringStiffness[4]= { 8.0f, 7.1f, 6.4f, 5.7f };
    FName SoldierArchetypeKey      = NAME_None;
    float SoldierMeshScaleZ        = 1.f;
    FVector2D SoldierMeshBaseXY    = FVector2D::ZeroVector;
    FVector PrevActorLoc           = FVector::ZeroVector;
    bool  bHasPrevActorLoc         = false;
    float SoldierGroundTraceTimer  = 0.f;
    bool  bSquadDeathCollapsing    = false;
    float DeathCollapseTimer       = 0.f;
    float AircraftPitchDeg         = 0.f;
    float HeliLastFwdSpeed         = 0.f;
    float RotorWashTimer           = 0.f;
    float RotorWashAngle           = 0.f;
    FLinearColor FactionRingColor  = FLinearColor(0.18f, 0.78f, 0.42f, 0.62f);
    bool bHasMove = false;
    bool bExplicitAttackOrder = false;
    bool bAttackMove = false;
    bool bIsCurrentlyMoving = false;
    bool bEngagingMassTarget = false;
    float Cooldown = 0.f;
    float ScanTimer = 0.f;
    float CoverTimer = 0.f;
    float SmokeTimer = 0.f;
    float DustTimer = 0.f;
    float DustEmitAccum = 0.f;
    int32 DustTrackSide = 1;
    int32 DustTrailVfxHandle = 0;
    float ExhaustTimer = 0.f;
    float GroundTraceTimer = 0.f;
    float TerrainPitch = 0.f;
    float TerrainRoll = 0.f;
    float RoutTimer = 0.f;
    float AnimPhase = 0.f;
    float RecoilAlpha = 0.f;
    float BankAngle = 0.f;
    float VisualHeight = 200.f;
    float VisualRadius = 80.f;
    float BaseZ = 0.f;
    float ShotCounter = 0.f;
    int32 LastAliveMembers = 4;
    bool bAmbushFirstShotReady = true;
    float ShootScootReverseTimer = 0.f;
    // --- Intelligent Pathfinding state
    TArray<FVector> PathWaypoints;
    int32 PathWaypointIdx = 0;
    float PathReplanTimer = 0.f;
    uint32 PathNavGen = 0;
    bool bLastAvoidThreat = false;
    FVector StuckCheckPos = FVector::ZeroVector;
    float StuckAccum = 0.f;
    float BestGoalDist = TNumericLimits<float>::Max();
    float NoProgressTimer = 0.f;
    int32 StuckEscalation = 0;
    float GroupBlockTimer = 0.f;
    float PrevTickGoalDist = 0.f;
    bool bHasPrevTickGoalDist = false;
    bool bReverseGearActive = false;
    FVector LastPursuitTargetPos = FVector::ZeroVector;
    bool bHasLastPursuitTargetPos = false;
    bool bRegisteredNavObstacle = false;
    FVector RegisteredObstacleCenter = FVector::ZeroVector;
    FVector RegisteredObstacleExtents = FVector::ZeroVector;
    float RegisteredObstacleYaw = 0.f;
    FVector BuildingObstacleHalfExtents = FVector::ZeroVector;

    // --- Hyper-Realistic Physics & Suspension state
    FWW3VehiclePhysicsParams VehiclePhys;
    FWW3SuspensionState Suspension;
    FVector2D CurrentVel2D = FVector2D::ZeroVector;
    float LastForwardSpeed = 0.f;
    float LastYawDeg = 0.f;
    float EngineThrottle = 0.f;
    FVector LastTrackMarkPos = FVector::ZeroVector;
    bool bHasLastTrackMarkPos = false;
    FVector TurretMeshBaseRelLoc = FVector::ZeroVector;
    FVector GunMeshBaseRelLoc = FVector::ZeroVector;
    float TurretRecoilAlpha = 0.f;
    float FireRecoilTimer = 0.f;
    float FireRecoilDuration = 0.42f;
    float FireRecoilKickDeg = 4.8f;
    // --- Wave A Coh modular desert vehicle animation state
    bool bResolvedCohVehicle = false;
    bool bCohTrackedVehicle = false;
    bool bCohIsAntiAir = false;
    float CohGunPitchDeg = 0.f;
    float CohWheelSpinDeg = 0.f;
    float CohTrackScrollL = 0.f;
    float CohTrackScrollR = 0.f;
    float CohWheelRadiusCm = 45.f;
    float CohTrackHalfGaugeCm = 140.f;
    float CohLastYawDeg = 0.f;
    float CohLastDamageScorch = -1.f;
    TArray<int32> CohSteerWheelIndices;
    TArray<float> CohWheelBaseYawDeg;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CohTrackMIDL;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CohTrackMIDR;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> CohDamageMIDs;
    void UpdateCohVehicleScorch(float ScorchAlpha);
    void UpdateCohGunElevation(float Dt, const FVector& AimWorldPos, bool bHasTarget);
    bool bIsHeavySPGHowitzer = false;
    bool bHasApsSystem = false;
    bool bIsEWVehicleUnit = false;
    bool bIsAirliftTransport = false;
    bool bHasTandemRotors = false;
    bool bIsUsingWave7FlagMesh = false;
    UPROPERTY() TObjectPtr<USceneComponent> TandemRearRotorPivot = nullptr;
    float EwPulseTimer = 0.f;
    float TargetReevalTimer = 0.f;
    float AutoCoverSeekCooldown = 0.f;
    float StandoffKiteCooldown = 0.f;
    float SupportAuraTimer = 0.f;
    float DroneCarrierWaveCooldown = 0.f;
    float FPVLaunchCooldown = 0.f;
    float GrenadeThrowCooldown = 0.f;
    float DecoyFireTimer = 0.f;
    float HackerStunCooldown = 0.f;
    float MineDropTimer = 0.f;
    float SonarPulseTimer = 0.f;
    float SubCurrentDepthZ = -135.f;
    float EWJammedTimer = 0.f;
    float SpottedAccuracyBuffTimer = 0.f;
    float CommissarAuraTimer = 0.f;
    float OfficerAuraTimer = 0.f;
    float RaidLeadAuraTimer = 0.f;
    float EWEmpAutoCooldown = 0.f;
    float LastDamageSourceTimer = 0.f;
    FVector LastDamageSourceDir = FVector::ZeroVector;
    TWeakObjectPtr<AWW3Entity> LastAttackerEntity;
    bool bWoundedAutoWithdrew = false;
    bool bMemberDead[4] = { false, false, false, false };
    FVector LastMemberHitDir[4] = { FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector, FVector::ZeroVector };
    FVector2D DroneOrbitCenter = FVector2D::ZeroVector;
    bool bHasDroneOrbitCenter = false;
    bool bIsLoiteringMunition = false;
    float DroneDiveAltitudeOffset = 0.f;
    float JetBreakawayTimer = 0.f;
    float JetOrbitTurnSign = 1.f;
    float JetFlybyCooldown = 0.f;
    float JetVaporPuffAccum = 0.f;

    // --- Wave 5 Track 3: Animated Missile Silo, Leader Motion, Infantry Realism, Gyro Turret & Helicopter State
    float SiloLaunchTimer = 0.f;
    float SiloDoorOpenAlpha = 0.f;
    float SiloDoorOpenTarget = 0.f;
    float SiloSteamAccum = 0.f;
    float SiloWarningPhase = 0.f;
    bool bSpinningRadarTurret = false;
    float LeaderCommandGestureTimer = 0.f;
    float LastObservedLeaderCooldown = 0.f;
    int32 InfantryMemberShotCount[4] = { 0, 0, 0, 0 };
    FVector2D SmoothedInfantryVel2D = FVector2D::ZeroVector;
    float InfantryFootstepTimer = 0.f;
    bool bHasPendingCoverSprint = false;
    FVector PendingCoverAnchor = FVector::ZeroVector;
    float PendingCoverFaceYaw = 0.f;
    float LastNeutralTurnNorm = 0.f;
    float WheeledKTurnTimer = 0.f;
    float WheeledKTurnSign = 1.f;
    TWeakObjectPtr<AWW3Entity> TransientTurretTarget;
    float TransientTurretHoldTimer = 0.f;
    float LastTurretHullYawDeg = 0.f;
    bool bHasLastTurretHullYaw = false;
    float CurrentTurretVelDegSec = 0.f;
    float TurretAudioVol = 0.001f;
    float HeliCruiseAGL = 650.f;
    float HeliRotorRPM = 0.15f;
    float HeliLastRightSpeed = 0.f;
    bool bHeliCrashing = false;
    float HeliCrashTimer = 0.f;
    float HeliCrashSmokeAccum = 0.f;
    FVector HeliCrashVel = FVector::ZeroVector;

    // --- Zero-alloc per-tick scratch & cached unit subtype
    struct FWW3NeighborMeta
    {
        uint32 MoveGroupId = 0;
        bool bHasMoveOrder = false;
    };
    TArray<FWW3NavAgentState> NeighborsScratch;
    TArray<FWW3NeighborMeta> NeighborMetaScratch;
    uint8 CachedAirKind = 0; // 0=NotAircraft, 1=Jet, 2=Heli, 3=Drone

    // --- Cycle 4: Zero Hour 3-Rocket MLRS Ripple-Fire Salvo state
    int32 PendingSalvoCount = 0;
    float SalvoDelayTimer = 0.f;
    TWeakObjectPtr<AWW3Entity> SalvoTargetEntity;
    FVector SalvoTargetLocation = FVector::ZeroVector;
    float SalvoRocketDamage = 0.f;
    float SalvoRocketSplash = 0.f;
    bool bSalvoDamageCoverProps = false;
    bool IsRocketMLRSUnit() const;
    void TickPendingSalvo(float Dt);
    void LaunchSingleMLRSRocket(const FVector& AimTargetPos, AWW3Entity* OptionalTarget, float RocketDmg, float SplashSim, bool bDamageCoverProps, int32 RocketIndex);

    float GetPathAgentRadiusUU() const { return FMath::Clamp(VisualRadius * 0.85f, 45.f, 520.f); }
    void ResetPathProgressTracking();
    FVector ResolvePerimeterApproachPoint(const FVector& TargetCenter, float TargetRadiusUU) const;
    void RequestPathTo(const FVector& DestWorld, bool bAvoidThreat = false);
    void BuildCompoundDressing(const FWW3FactionDef& Faction);
    void RebuildAttachmentVisuals();
    bool IsJetAircraft() const;
    bool IsHeliAircraft() const;
    bool IsDroneAircraft() const;
    void ApplyHitInternal(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir, bool bPreEvaluatedArmor, FName PreEvaluatedZone);
    bool ApplyHitWithResult(float Damage, AWW3Entity* Attacker, FName WeaponType, const FVector& ImpactDir, bool bPreEvaluatedArmor, FName PreEvaluatedZone, bool* OutDeflected, FVector* OutReflectDir);
    void SyncCoverStateEnum();
    void RefreshCoverStateAndSlots(bool bSnapToCover, const FVector& ArrivalDir2D, float CustomSnapRadiusUU = 0.f);
    void TickSupportAurasAndSpecialRoles(float Dt);
    float ScoreTargetPriority(const AWW3Entity* Candidate, float DistUU, bool bIsBuilding, EWW3Category CandCat) const;
    bool IsDroneCarrierUnit() const;
    bool IsSubmarineUnit() const;
    bool IsStandoffFragileUnit() const;
    void SyncGarrisonVisibility(bool bHiddenInGarrison);
    void UpdateEngineAudioLoop();
    void DetachEngineAudioLoop();
    void StopDroneBuzzAudio();
    void StopTurretTraverseAudio();
    void StopJetEngineAudio();
    void DetonateKamikaze(const FVector& ImpactLoc, AWW3Entity* DirectTarget);
    void UpdateDeathCollapse(float Dt);
    void UpdateHeliCrashDescent(float Dt);

    void BuildVisuals(const FWW3FactionDef& Faction);
    void UpdateJetAfterburnerPlumes(float TimeSec, float AirSpeedNorm, bool bFullAfterburner = false);
    void UpdateSquadAndPostureVisuals(float Dt);
    float HarvTimer = 0.f;
    FVector HarvFieldLoc = FVector::ZeroVector;
    TWeakObjectPtr<AWW3Entity> HarvDepot;

    void TickConstruction(float Dt);
    void TickProduction(float Dt);
    void TickHarvester(float Dt);
    void TickAbandonedReCrew(float Dt);
    void TickMovement(float Dt);
    void TickCombat(float Dt);
    void TickMoraleAndSupply(float Dt);
    AWW3Entity* FindTarget() const;
    void FireAt(AWW3Entity* Target);
    void FireAtPoint(const FVector& TargetWorldPos, bool bDamageCoverProps);
    void ExecuteMoveInternal(const FVector& Dest, bool bInAttackMove, bool bClearQueue);
    bool AdvanceWaypointQueue();
    void UpdateTurretAim(float Dt, const FVector& AimWorldPos, bool bHasTarget);
    static uint8 MapWeaponToMassClass(FName WepType);
    void Die(AWW3Entity* Killer);
};
