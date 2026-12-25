#include "WW3CoverPropActor.h"
#include "WW3CombatSubsystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

AWW3CoverPropActor::AWW3CoverPropActor()
{
    PrimaryActorTick.bCanEverTick = false;

    PropMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PropMesh"));
    SetRootComponent(PropMesh);
    PropMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    PropMesh->SetCastShadow(true);
}

void AWW3CoverPropActor::InitCoverProp(EWW3CoverLevel InCoverLevel, UStaticMesh* Mesh, UMaterialInterface* Mat, const FVector& Scale, float MaxHP)
{
    CoverLevel = InCoverLevel;
    Health = MaxHP;
    if (Mesh) PropMesh->SetStaticMesh(Mesh);
    if (Mat)  PropMesh->SetMaterial(0, Mat);
    PropMesh->SetWorldScale3D(Scale);

    // Register 2 opposing directional cover points (front & back of wall/sandbags) in Tactix CoverSystem
    if (UWorld* W = GetWorld())
    {
        if (UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>())
        {
            const FVector Loc = GetActorLocation();
            const FVector Fwd = GetActorForwardVector().GetSafeNormal2D();
            const float Offset = 160.f;
            RegisteredCoverHandles.Add(Combat->RegisterCoverPoint(Loc - Fwd * Offset, Fwd, CoverLevel));
            RegisteredCoverHandles.Add(Combat->RegisterCoverPoint(Loc + Fwd * Offset, -Fwd, CoverLevel));
        }
    }
}

void AWW3CoverPropActor::ApplyExplosiveDamage(float Damage)
{
    Health -= Damage;
    if (Health <= 0.f)
    {
        Destroy();
    }
}

void AWW3CoverPropActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UWorld* W = GetWorld())
    {
        if (UWW3CombatSubsystem* Combat = W->GetSubsystem<UWW3CombatSubsystem>())
        {
            for (int32 H : RegisteredCoverHandles)
            {
                Combat->UnregisterCoverPoint(H);
            }
        }
    }
    RegisteredCoverHandles.Reset();
    Super::EndPlay(EndPlayReason);
}
