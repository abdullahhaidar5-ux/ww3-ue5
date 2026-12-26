#include "WW3DebrisActor.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
    TWeakObjectPtr<UStaticMesh> GCachedRubbleMesh;
    bool GAttemptedRubbleLoad = false;
    float GCachedRubbleRefSizeUU = 100.f;

    UStaticMesh* GetCachedRubbleMesh(float& OutRefSizeUU)
    {
        if (!GCachedRubbleMesh.IsValid() && !GAttemptedRubbleLoad)
        {
            GAttemptedRubbleLoad = true;
            UStaticMesh* Loaded = LoadObject<UStaticMesh>(
                nullptr,
                TEXT("/Game/Assets/Photogrammetry/ph_boulder_01/boulder_01_1k/StaticMeshes/ph_boulder_01.ph_boulder_01"),
                nullptr,
                LOAD_NoWarn | LOAD_Quiet);
            if (Loaded)
            {
                GCachedRubbleMesh = Loaded;
                const FVector Sz = Loaded->GetBounds().GetBox().GetSize();
                GCachedRubbleRefSizeUU = FMath::Max3<float>(
                    static_cast<float>(Sz.X),
                    static_cast<float>(Sz.Y),
                    FMath::Max<float>(static_cast<float>(Sz.Z), 1.f));
            }
        }
        OutRefSizeUU = GCachedRubbleRefSizeUU;
        return GCachedRubbleMesh.Get();
    }
}

AWW3DebrisActor::AWW3DebrisActor()
{
    PrimaryActorTick.bCanEverTick = true;

    DebrisMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("DebrisMesh"));
    SetRootComponent(DebrisMesh);
    DebrisMesh->SetMobility(EComponentMobility::Movable);
    DebrisMesh->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly);
    DebrisMesh->SetCollisionObjectType(ECC_PhysicsBody);
    DebrisMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
    DebrisMesh->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Block);
    DebrisMesh->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
    DebrisMesh->SetCastShadow(true);
    DebrisMesh->SetCanEverAffectNavigation(false);
}

void AWW3DebrisActor::InitDebris(
    UStaticMesh* Mesh, UMaterialInterface* WreckMat,
    const FVector& Scale, const FVector& LaunchVelocityUU, const FVector& AngularVelDeg,
    float MassKg, float LifetimeSec, bool bIsHeavyHulk)
{
    MaxLife = FMath::Max(3.f, LifetimeSec);
    bHeavyHulk = bIsHeavyHulk;

    UStaticMesh* FinalMesh = Mesh;
    FVector FinalScale = Scale;
    if (!bIsHeavyHulk && (!FinalMesh || FinalMesh->GetName().Contains(TEXT("Cube"))))
    {
        float RubbleRefSize = 100.f;
        if (UStaticMesh* RubbleMesh = GetCachedRubbleMesh(RubbleRefSize))
        {
            FinalMesh = RubbleMesh;
            // Scale photogrammetry boulder down to jagged rubble chunks proportional to caller Scale (~45..115 UU)
            const float Norm = 92.f / FMath::Max(1.f, RubbleRefSize);
            FinalScale = FVector(
                FMath::Clamp(Scale.X * Norm, 0.08f, 4.0f),
                FMath::Clamp(Scale.Y * Norm, 0.08f, 4.0f),
                FMath::Clamp(Scale.Z * Norm * 0.85f, 0.06f, 3.0f));
        }
    }

    if (FinalMesh)
    {
        DebrisMesh->SetStaticMesh(FinalMesh);
    }
    DebrisMesh->SetWorldScale3D(FinalScale);
    if (WreckMat)
    {
        const int32 NumM = DebrisMesh->GetNumMaterials();
        for (int32 i = 0; i < NumM; ++i)
        {
            DebrisMesh->SetMaterial(i, WreckMat);
        }
    }

    // Activate true UE5 Chaos rigid-body physics with gravity, mass, bounce & damping!
    DebrisMesh->SetSimulatePhysics(true);
    DebrisMesh->SetEnableGravity(true);
    DebrisMesh->SetMassOverrideInKg(NAME_None, FMath::Max(15.f, MassKg), true);
    DebrisMesh->SetLinearDamping(bIsHeavyHulk ? 0.55f : 0.25f);
    DebrisMesh->SetAngularDamping(bIsHeavyHulk ? 0.85f : 0.35f);
    DebrisMesh->SetPhysicsLinearVelocity(LaunchVelocityUU, false);
    DebrisMesh->SetPhysicsAngularVelocityInDegrees(AngularVelDeg, false);
}

void AWW3DebrisActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    Age += DeltaSeconds;

    // Sleep Chaos body once settled to keep 60+ FPS even during intense armor battles
    if (!bSettled && Age > 4.5f && DebrisMesh)
    {
        if (DebrisMesh->GetPhysicsLinearVelocity().SizeSquared() < 64.f)
        {
            DebrisMesh->PutRigidBodyToSleep();
            bSettled = true;
        }
    }

    // Sink gently into ground during last 2 seconds before cleanup
    if (Age >= MaxLife - 2.f && DebrisMesh)
    {
        if (DebrisMesh->IsSimulatingPhysics())
        {
            DebrisMesh->SetSimulatePhysics(false);
            DebrisMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
        AddActorWorldOffset(FVector(0.f, 0.f, -95.f * DeltaSeconds));
    }

    if (Age >= MaxLife)
    {
        Destroy();
    }
}
