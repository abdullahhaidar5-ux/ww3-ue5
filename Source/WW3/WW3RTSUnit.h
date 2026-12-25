#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WW3RTSUnit.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnWW3UnitDied, AWW3RTSUnit*, DeadUnit);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWW3UnitSelectionChanged, AWW3RTSUnit*, Unit, bool, bSelected);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnWW3UnitFired, AWW3RTSUnit*, FiringUnit, AWW3RTSUnit*, TargetUnit);

UCLASS(Blueprintable)
class WW3_API AWW3RTSUnit : public AActor
{
    GENERATED_BODY()

public:
    AWW3RTSUnit();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual float TakeDamage(
        float DamageAmount,
        struct FDamageEvent const& DamageEvent,
        class AController* EventInstigator,
        AActor* DamageCauser
    ) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3 RTS|Components")
    TObjectPtr<USceneComponent> SceneRoot;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3 RTS|Components")
    TObjectPtr<UStaticMeshComponent> UnitMesh;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Stats", meta = (ClampMin = "1.0"))
    float MaxHealth = 100.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3 RTS|Stats")
    float Health = 100.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Stats", meta = (ClampMin = "0"))
    int32 Cost = 150;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Stats", meta = (ClampMin = "0"))
    int32 PowerRefundOnDeath = 10;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Stats")
    FName FactionTag = FName("Player");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Combat", meta = (ClampMin = "0.0"))
    float AttackDamage = 20.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Combat", meta = (ClampMin = "50.0"))
    float AttackRange = 1200.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Combat", meta = (ClampMin = "0.05"))
    float AttackCooldown = 1.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Combat", meta = (ClampMin = "0.05"))
    float TargetScanInterval = 0.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "WW3 RTS|Combat", meta = (ClampMin = "0.0"))
    float TurnSpeedDegPerSec = 540.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3 RTS|Combat")
    TObjectPtr<AWW3RTSUnit> CurrentTarget = nullptr;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "WW3 RTS|Selection")
    bool bIsSelected = false;

    UPROPERTY(BlueprintAssignable, Category = "WW3 RTS|Events")
    FOnWW3UnitDied OnUnitDied;

    UPROPERTY(BlueprintAssignable, Category = "WW3 RTS|Events")
    FOnWW3UnitSelectionChanged OnSelectionChanged;

    UPROPERTY(BlueprintAssignable, Category = "WW3 RTS|Events")
    FOnWW3UnitFired OnUnitFired;

    UFUNCTION(BlueprintCallable, Category = "WW3 RTS|Selection")
    void SetSelected(bool bNewSelected);

    UFUNCTION(BlueprintPure, Category = "WW3 RTS|Selection")
    bool IsSelected() const { return bIsSelected; }

    UFUNCTION(BlueprintCallable, Category = "WW3 RTS|Stats")
    void ApplyHealing(float HealAmount);

    UFUNCTION(BlueprintPure, Category = "WW3 RTS|Stats")
    bool IsAlive() const { return Health > 0.f; }

    UFUNCTION(BlueprintPure, Category = "WW3 RTS|Stats")
    float GetHealthRatio() const { return (MaxHealth > 0.f) ? FMath::Clamp(Health / MaxHealth, 0.f, 1.f) : 0.f; }

    UFUNCTION(BlueprintPure, Category = "WW3 RTS|Combat")
    bool IsEnemyUnit(const AWW3RTSUnit* OtherUnit) const;

    UFUNCTION(BlueprintPure, Category = "WW3 RTS|Combat")
    float GetCooldownRemaining() const { return FMath::Max(0.f, CooldownRemaining); }

protected:
    UFUNCTION(BlueprintImplementableEvent, Category = "WW3 RTS|Visuals")
    void BP_OnSelectionChanged(bool bNewSelected);

    UFUNCTION(BlueprintImplementableEvent, Category = "WW3 RTS|Visuals")
    void BP_OnUnitDied();

    UFUNCTION(BlueprintImplementableEvent, Category = "WW3 RTS|Combat")
    void BP_OnUnitFired(AWW3RTSUnit* TargetUnit);

    virtual void HandleUnitDeath();
    virtual AWW3RTSUnit* FindNearestEnemyInRange() const;
    virtual void UpdateCombat(float DeltaSeconds);
    virtual void FireAtTarget(AWW3RTSUnit* TargetUnit);

private:
    float CooldownRemaining = 0.f;
    float ScanTimer = 0.f;
};
