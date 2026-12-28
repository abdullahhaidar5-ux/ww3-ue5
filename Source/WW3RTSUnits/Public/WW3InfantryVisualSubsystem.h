#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "WW3InfantryAnimInstance.h"
#include "WW3InfantryVisualSubsystem.generated.h"

class AActor;
class USceneComponent;
class USkeletalMesh;
class USkeletalMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

UENUM()
enum class EWW3SoldierVisualVariant : uint8
{
    US_Coalition = 0,
    OPFOR_Irregular = 1
};

UENUM()
enum class EWW3InfantryRoleWeapon : uint8
{
    Auto           = 0,
    RifleM4        = 1,
    RifleAK        = 2,
    RPG            = 3,
    Sniper         = 4,
    Mortar         = 5,
    OfficerSidearm = 6
};

USTRUCT()
struct FWW3InfantryPoolEntry
{
    GENERATED_BODY()

    UPROPERTY() TObjectPtr<USkeletalMeshComponent> SkelComp = nullptr;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> WeaponComp = nullptr;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> OfficerCapComp = nullptr;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> OfficerStarComp = nullptr;
    UPROPERTY() TObjectPtr<UWW3InfantryAnimInstance> AnimInst = nullptr;
    UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> SavedOrigMaterials;
    UPROPERTY() TObjectPtr<USkeletalMesh> SavedOrigMesh = nullptr;
    bool bHasCustomOfficerMats = false;
    bool bIsCommanderOfficer = false;
    int32 Generation = 1;
    bool bInUse = false;
    bool bIsDead = false;
    float FireCooldownAnim = 0.f;
    float ShotsSinceReload = 0.f;
    float IdleYawBiasDeg = 0.f;
    float CurrentYawBiasDeg = 0.f;
    EWW3InfantryStanceArchetype StanceArchetype = EWW3InfantryStanceArchetype::StandingReady;
    FVector CurrentLocalOffset = FVector::ZeroVector;
    FVector TargetLocalOffset = FVector::ZeroVector;
    bool bInCover = false;
    bool bHasInitialOffset = false;
};

/**
 * Pooled animated skeletal soldier visual manager with built-in URO & distance-based
 * Animation Budget management for 150-200+ modern soldiers.
 * Supports 1 US OCP soldier + 4 mixed OPFOR variants (red/black shemagh, cap+scarf, balaclava),
 * C++-registered weapon_r and muzzle sockets, per-soldier stance/phase/yaw variation,
 * asymmetric one-knee cover kneel, flat-on-belly pinned prone, and clean static-mesh fallback
 * when cvar ww3.Infantry.Skeletal = 0 or headless (-NullRHI).
 */
UCLASS()
class WW3RTSUNITS_API UWW3InfantryVisualSubsystem : public UTickableWorldSubsystem
{
    GENERATED_BODY()

public:
    static bool IsSkeletalInfantryEnabled();

    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
    virtual void Tick(float DeltaTime) override;
    virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UWW3InfantryVisualSubsystem, STATGROUP_Tickables); }

    /** Acquires a pooled animated USkeletalMeshComponent + role-specific socket-attached weapon mesh attached to ParentPivot. */
    int32 AcquireSoldier(
        USceneComponent* ParentPivot,
        FName FactionKey,
        int32 MemberIndex,
        float Scale = 1.f,
        EWW3InfantryRoleWeapon RoleWeapon = EWW3InfantryRoleWeapon::Auto,
        bool bIsCommanderOfficer = false);

    /** Returns a soldier handle back to the pool cleanly (hides & stops ticking). */
    void ReleaseSoldier(int32 Handle);

    /** Updates locomotion, crouch-idle / crouch-move cover stance, prone state, and casualty death playback. */
    void UpdateSoldierState(int32 Handle, float SpeedCmPerSec, float MoveAngleDeg, bool bInCoverOrCrouch, bool bPinned, bool bDead, int32 MemberIndex, bool bInCover = false, const FVector& HitDir = FVector::ZeroVector);

    /** Triggers directional death playback on a specific squad member using incoming world/local hit direction. */
    void TriggerDeath(int32 Handle, int32 MemberIndex, const FVector& HitDir = FVector::ZeroVector);

    /** Sets real-time aim pitch elevation (-45..+60 deg) for aiming up at aircraft or down from hills. */
    void SetSoldierAimPitch(int32 Handle, float AimPitchDeg);

    /** Plays upper-body rifle fire (or reload every 12 shots). */
    void NotifySoldierFired(int32 Handle);

    /** Plays upper-body CC0 OverhandThrow grenade throw layer. */
    void NotifySoldierThrow(int32 Handle);

    /** Plays brief upper-body hit-react animation layer. */
    void NotifySoldierHit(int32 Handle, int32 Seed);

    /** Plays directional upper-body hit-react animation layer from incoming hit direction. */
    void NotifySoldierHit(int32 Handle, const FVector& HitDir);

    /** Resolves exact world-space barrel muzzle position & direction using the weapon's 'muzzle' socket. */
    bool GetSoldierMuzzleWorldLocation(int32 Handle, FVector& OutLoc, FVector& OutDir) const;

    int32 GetActiveCount() const { return ActiveCount; }
    int32 GetPoolSize() const { return Pool.Num(); }

private:
    bool EnsureAssetsLoaded();
    void EnsureSocketsRegistered();
    void EnsurePoolHost();
    void RefreshBudgetLODs();

    UPROPERTY(Transient) TObjectPtr<AActor> PoolHost = nullptr;
    UPROPERTY(Transient) TArray<FWW3InfantryPoolEntry> Pool;
    TArray<int32> FreeList;

    UPROPERTY(Transient) TObjectPtr<USkeletalMesh> MeshUS = nullptr;
    UPROPERTY(Transient) TObjectPtr<USkeletalMesh> MeshOPFOR[4] = {};
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponM4 = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponAK = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponRPG = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponSniper = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponMortar = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> WeaponSidearm = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> OfficerCapMesh = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> OfficerCapFallbackMesh = nullptr;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> OfficerStarMesh = nullptr;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> OfficerTintBaseMat = nullptr;
    UPROPERTY(Transient) FWW3InfantryAnimSet AnimSet;

    bool bAssetsAttempted = false;
    bool bAssetsReady = false;
    int32 ActiveCount = 0;
    int32 VariantCycleCounter = 0;
    float BudgetTimer = 0.f;
};
