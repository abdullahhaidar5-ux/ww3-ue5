#include "WW3RTSUnit.h"
#include "WW3RTSCore.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

AWW3RTSUnit::AWW3RTSUnit()
{
    PrimaryActorTick.bCanEverTick = true;

    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    SetRootComponent(SceneRoot);

    UnitMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("UnitMesh"));
    UnitMesh->SetupAttachment(SceneRoot);
    UnitMesh->SetCollisionProfileName(TEXT("BlockAllDynamic"));

    Tags.AddUnique(FName("WW3_RTS_Unit"));

    Health = MaxHealth;
}

void AWW3RTSUnit::BeginPlay()
{
    Super::BeginPlay();

    Tags.AddUnique(FName("WW3_RTS_Unit"));
    MaxHealth = FMath::Max(1.f, MaxHealth);
    Health = FMath::Clamp(Health, 0.f, MaxHealth);
    CooldownRemaining = 0.f;
    ScanTimer = 0.f;
}

void AWW3RTSUnit::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (!IsAlive())
    {
        return;
    }

    UpdateCombat(DeltaSeconds);
}

bool AWW3RTSUnit::IsEnemyUnit(const AWW3RTSUnit* OtherUnit) const
{
    if (!IsValid(OtherUnit) || OtherUnit == this || !OtherUnit->IsAlive())
    {
        return false;
    }

    if (FactionTag.IsNone() || OtherUnit->FactionTag.IsNone())
    {
        return true;
    }

    return FactionTag != OtherUnit->FactionTag;
}

AWW3RTSUnit* AWW3RTSUnit::FindNearestEnemyInRange() const
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return nullptr;
    }

    const FVector MyLoc = GetActorLocation();
    const float RangeSq = FMath::Square(AttackRange);
    float BestDistSq = RangeSq;
    AWW3RTSUnit* BestEnemy = nullptr;

    for (TActorIterator<AWW3RTSUnit> It(World); It; ++It)
    {
        AWW3RTSUnit* Candidate = *It;
        if (!IsEnemyUnit(Candidate))
        {
            continue;
        }

        const float DistSq = FVector::DistSquared(MyLoc, Candidate->GetActorLocation());
        if (DistSq <= BestDistSq)
        {
            BestDistSq = DistSq;
            BestEnemy = Candidate;
        }
    }

    return BestEnemy;
}

void AWW3RTSUnit::UpdateCombat(float DeltaSeconds)
{
    if (CooldownRemaining > 0.f)
    {
        CooldownRemaining = FMath::Max(0.f, CooldownRemaining - DeltaSeconds);
    }

    bool bNeedsTarget = !IsValid(CurrentTarget) || !CurrentTarget->IsAlive() || !IsEnemyUnit(CurrentTarget);
    if (!bNeedsTarget)
    {
        const float DistSq = FVector::DistSquared(GetActorLocation(), CurrentTarget->GetActorLocation());
        if (DistSq > FMath::Square(AttackRange))
        {
            CurrentTarget = nullptr;
            bNeedsTarget = true;
        }
    }

    ScanTimer -= DeltaSeconds;
    if (bNeedsTarget || ScanTimer <= 0.f)
    {
        ScanTimer = TargetScanInterval;
        AWW3RTSUnit* Nearest = FindNearestEnemyInRange();
        if (Nearest)
        {
            CurrentTarget = Nearest;
        }
        else if (bNeedsTarget)
        {
            CurrentTarget = nullptr;
        }
    }

    if (IsValid(CurrentTarget) && CurrentTarget->IsAlive())
    {
        const FVector ToTarget = CurrentTarget->GetActorLocation() - GetActorLocation();
        const FVector FlatDir = FVector(ToTarget.X, ToTarget.Y, 0.f);
        if (!FlatDir.IsNearlyZero() && TurnSpeedDegPerSec > 0.f)
        {
            const FRotator CurrentRot = GetActorRotation();
            const float DesiredYaw = FlatDir.Rotation().Yaw;
            const FRotator DesiredRot(CurrentRot.Pitch, DesiredYaw, CurrentRot.Roll);
            const FRotator NextRot = FMath::RInterpConstantTo(CurrentRot, DesiredRot, DeltaSeconds, TurnSpeedDegPerSec);
            SetActorRotation(NextRot);
        }

        if (CooldownRemaining <= 0.f && ToTarget.SizeSquared() <= FMath::Square(AttackRange))
        {
            FireAtTarget(CurrentTarget);
        }
    }
}

void AWW3RTSUnit::FireAtTarget(AWW3RTSUnit* TargetUnit)
{
    if (!IsValid(TargetUnit) || !TargetUnit->IsAlive())
    {
        return;
    }

    CooldownRemaining = FMath::Max(0.05f, AttackCooldown);

    AController* InstigatorController = GetInstigatorController();
    UGameplayStatics::ApplyDamage(
        TargetUnit,
        AttackDamage,
        InstigatorController,
        this,
        UDamageType::StaticClass()
    );

    OnUnitFired.Broadcast(this, TargetUnit);
    BP_OnUnitFired(TargetUnit);
}

float AWW3RTSUnit::TakeDamage(
    float DamageAmount,
    FDamageEvent const& DamageEvent,
    AController* EventInstigator,
    AActor* DamageCauser
)
{
    if (!IsAlive() || DamageAmount <= 0.f)
    {
        return 0.f;
    }

    const float ActualDamage = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
    const float Applied = (ActualDamage > 0.f) ? ActualDamage : DamageAmount;

    Health = FMath::Max(0.f, Health - Applied);

    if (Health <= 0.f)
    {
        HandleUnitDeath();
    }

    return Applied;
}

void AWW3RTSUnit::ApplyHealing(float HealAmount)
{
    if (!IsAlive() || HealAmount <= 0.f)
    {
        return;
    }

    Health = FMath::Clamp(Health + HealAmount, 0.f, MaxHealth);
}

void AWW3RTSUnit::SetSelected(bool bNewSelected)
{
    if (bIsSelected == bNewSelected)
    {
        return;
    }

    bIsSelected = bNewSelected;
    OnSelectionChanged.Broadcast(this, bIsSelected);
    BP_OnSelectionChanged(bIsSelected);
}

void AWW3RTSUnit::HandleUnitDeath()
{
    CurrentTarget = nullptr;
    SetSelected(false);

    if (UWorld* World = GetWorld())
    {
        if (AWW3RTSGameMode* GM = World->GetAuthGameMode<AWW3RTSGameMode>())
        {
            if (PowerRefundOnDeath > 0 && FactionTag == FName("Player"))
            {
                GM->Power += PowerRefundOnDeath;
            }
        }
    }

    OnUnitDied.Broadcast(this);
    BP_OnUnitDied();

    SetActorEnableCollision(false);
    SetLifeSpan(0.05f);
}
