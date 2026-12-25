#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3Types.h"
#include "WW3Entity.generated.h"

class AWW3GameMode;
class AWW3CoverPropActor;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/** One unit or building on the battlefield.
 *  Uses imported 3D GLB StaticMeshes (preserving PBR materials + real scale) with basic-shape fallback,
 *  Tactix directional cover, suppression tiers, Dig-In dugouts, ammo/supply-line refill, and 4-doctrine morale. */
UCLASS()
class WW3_API AWW3Entity : public AActor
{
    GENERATED_BODY()

public:
    AWW3Entity();
    virtual void Tick(float DeltaSeconds) override;

    void InitEntity(AWW3GameMode* InGM, int32 InTeam, const FWW3FactionDef& Faction, const FWW3EntityDef& InDef, bool bStartConstructed);

    // --- state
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
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bInDugout = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bInGarrison = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bConstructed = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") float BuildProgress = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bSelected = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3") bool bDead = false;
    UPROPERTY() TArray<FWW3ProductionItem> Queue;
    UPROPERTY() FVector RallyPoint = FVector::ZeroVector;
    UPROPERTY() bool bHasRally = false;
    UPROPERTY() int32 JobPhase = 0;

    // --- orders
    void OrderMove(const FVector& Dest, bool bAttackMove = false);
    void OrderAttack(AWW3Entity* Target);
    void OrderStop();
    void OrderBuild(AWW3Entity* Site);
    bool OrderDigIn();

    // --- combat / morale
    void ApplyHit(float Damage, AWW3Entity* Attacker, FName WeaponType = TEXT("rifle"));
    void AddMoraleShock(float Amount);
    void SetSelected(bool bNew);

    bool IsBuilding() const { return Def.IsBuilding(); }
    bool IsAlive() const { return !bDead && Health > 0.f; }
    bool IsCombatUnit() const { return !IsBuilding() && !Def.bNoAttack && Def.Weapon.Damage > 0.f; }
    bool IsSuppressed() const;
    bool IsPinned() const;
    EWW3SuppressionState GetSuppressionState() const;
    bool IsRouting() const { return RoutTimer > 0.f; }
    bool IsIdle() const { return !bHasMove && !AttackTarget.IsValid(); }
    bool IsOutOfAmmo() const { return !IsBuilding() && MaxAmmo > 0.f && Ammo <= 0.05f; }
    float GetHealthRatio() const { return MaxHealth > 0.f ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f; }
    float GetMoraleRatio() const { return FMath::Clamp(Morale / 100.f, 0.f, 1.f); }
    float GetAmmoRatio() const { return MaxAmmo > 0.f ? FMath::Clamp(Ammo / MaxAmmo, 0.f, 1.f) : 1.f; }
    float GetTopZ() const { return GetActorLocation().Z + VisualHeight; }
    float GetSelectRadius() const { return VisualRadius; }
    float RangeUU() const;
    float SightRadiusUU() const;

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Detail;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Barrel;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> FlagPole;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Banner;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> BannerStripe;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> SelectRing;

private:
    UPROPERTY() TObjectPtr<AWW3GameMode> GM;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> TeamMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DarkMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> NeutralMID;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> RingMID;

    TWeakObjectPtr<AWW3Entity> AttackTarget;
    TWeakObjectPtr<AWW3Entity> BuildSite;
    TWeakObjectPtr<AWW3CoverPropActor> DugoutProp;
    FVector MoveTarget = FVector::ZeroVector;
    bool bHasMove = false;
    bool bAttackMove = false;
    bool bUsingImportedMesh = false;
    float Cooldown = 0.f;
    float ScanTimer = 0.f;
    float CoverTimer = 0.f;
    float RoutTimer = 0.f;
    float VisualHeight = 200.f;
    float VisualRadius = 80.f;
    float BaseZ = 0.f;
    float ShotCounter = 0.f;

    void BuildVisuals(const FWW3FactionDef& Faction);
    UStaticMeshComponent* SetupPart(UStaticMeshComponent* C, UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& Loc, const FVector& Scale, const FRotator& Rot = FRotator::ZeroRotator);
    void TickConstruction(float Dt);
    void TickProduction(float Dt);
    void TickMovement(float Dt);
    void TickCombat(float Dt);
    void TickMoraleAndSupply(float Dt);
    AWW3Entity* FindTarget() const;
    void FireAt(AWW3Entity* Target);
    void Die(AWW3Entity* Killer);
};
