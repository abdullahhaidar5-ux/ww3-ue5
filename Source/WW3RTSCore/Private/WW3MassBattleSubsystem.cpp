#include "WW3MassBattleSubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "MassEntitySubsystem.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/PlatformTime.h"
#include "Misc/PackageName.h"

namespace
{
    static UStaticMesh* ProbeMassSoldierIdleMesh(const TCHAR* ArchName)
    {
        const FString Name(ArchName);
        const FString BaseAsset = Name + TEXT("_idle");
        const FString Candidates[] = {
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s/StaticMeshes/%s"), *Name, *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s/StaticMeshes/%s"), *BaseAsset, *BaseAsset, *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s/StaticMeshes/%s"), *BaseAsset, *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s/StaticMeshes/%s"), *Name, *BaseAsset, *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s"), *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/%s/%s"), *Name, *BaseAsset),
            FString::Printf(TEXT("/Game/Assets/Soldiers/StaticMeshes/%s"), *BaseAsset),
            FString::Printf(TEXT("/Game/ImportedFromBrowser/Models/%s_pose/%s_pose/StaticMeshes/%s_pose"), *Name, *Name, *Name)
        };
        for (const FString& PkgPath : Candidates)
        {
            if (FPackageName::IsValidLongPackageName(PkgPath) && FPackageName::DoesPackageExist(PkgPath))
            {
                const FString ObjPath = PkgPath + TEXT(".") + FPackageName::GetShortName(PkgPath);
                if (UStaticMesh* M = LoadObject<UStaticMesh>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
                {
                    return M;
                }
            }
        }
        return nullptr;
    }
}

// ============================================================================
// UWW3MassSimProcessor (UE 5.8 MassProcessor)
// ============================================================================
UWW3MassSimProcessor::UWW3MassSimProcessor()
    : UnitQuery(*this)
{
    bAutoRegisterWithProcessingPhases = false; // Driven deterministically by UWW3LockstepSubsystem
}

void UWW3MassSimProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
    UnitQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
    UnitQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddRequirement<FWW3OrderFragment>(EMassFragmentAccess::ReadWrite);
    UnitQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
}

void UWW3MassSimProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
    const float Dt = Context.GetDeltaTimeSeconds();
    UnitQuery.ForEachEntityChunk(Context, [Dt](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TArrayView<FWW3TransformFragment> Transforms = ChunkCtx.GetMutableFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3HealthFragment> Healths = ChunkCtx.GetMutableFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3CombatFragment> Combats = ChunkCtx.GetMutableFragmentView<FWW3CombatFragment>();
        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;
            if (Combats[i].CooldownRemaining > 0.f)
            {
                Combats[i].CooldownRemaining = FMath::Max(0.f, Combats[i].CooldownRemaining - Dt);
            }
            if (Combats[i].MuzzleFlashTimer > 0.f)
            {
                Combats[i].MuzzleFlashTimer = FMath::Max(0.f, Combats[i].MuzzleFlashTimer - Dt);
            }
            Transforms[i].AnimPhase += Dt * (Transforms[i].Velocity.Size() > 15.f ? 4.5f : 0.6f);
        }
    });
}

// ============================================================================
// UWW3MassBattleSubsystem
// ============================================================================
void UWW3MassBattleSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Collection.InitializeDependency<UMassEntitySubsystem>();
    Collection.InitializeDependency<UWW3LockstepSubsystem>();
    bArchetypeReady = false;
    NextDeterministicId = 1;
}

void UWW3MassBattleSubsystem::Deinitialize()
{
    // Do NOT query UMassEntitySubsystem during teardown — its EntityManager may already be released.
    UnitHandles.Reset();
    SpatialProxies.Reset();
    DeterministicIdToIndex.Reset();
    CombatEvents.Reset();
    bArchetypeReady = false;
    RenderHostActor = nullptr;
    VisualArchetypes.Reset();
    Super::Deinitialize();
}

void UWW3MassBattleSubsystem::EnsureArchetypeAndRenderHost()
{
    UWorld* World = GetWorld();
    if (!World) return;

    if (!bArchetypeReady)
    {
        if (UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>())
        {
            FMassEntityManager& EM = MassSys->GetMutableEntityManager();
            const TArray<const UScriptStruct*> Composition = {
                FWW3UnitIdentityFragment::StaticStruct(),
                FWW3TransformFragment::StaticStruct(),
                FWW3HealthFragment::StaticStruct(),
                FWW3CombatFragment::StaticStruct(),
                FWW3FactionFragment::StaticStruct(),
                FWW3MoraleFragment::StaticStruct(),
                FWW3OrderFragment::StaticStruct(),
                FWW3UnitTag::StaticStruct()
            };
            UnitArchetype = EM.CreateArchetype(Composition);
            bArchetypeReady = UnitArchetype.IsValid();
        }
    }

    if (bHeadlessBenchmarkMode) return;

    if (!FallbackInfantryMesh)
    {
        FallbackInfantryMesh = ProbeMassSoldierIdleMesh(TEXT("sol_m"));
        if (!FallbackInfantryMesh) FallbackInfantryMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    }
    if (!FallbackVehicleMesh)
    {
        FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_humvee/m_humvee/StaticMeshes/m_humvee.m_humvee"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/technical/technical/StaticMeshes/technical.technical"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/ImportedFromBrowser/Models/m_humvee/m_humvee/StaticMeshes/m_humvee.m_humvee"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    }
    if (!FallbackTankMesh)
    {
        FallbackTankMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72.m_t72"));
        if (!FallbackTankMesh) FallbackTankMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank.tank"));
        if (!FallbackTankMesh) FallbackTankMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/ImportedFromBrowser/Models/m_t72/m_t72/StaticMeshes/m_t72.m_t72"));
        if (!FallbackTankMesh) FallbackTankMesh = FallbackVehicleMesh;
    }
    if (!FallbackArtyMesh)
    {
        FallbackArtyMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_msta/m_msta/StaticMeshes/m_msta.m_msta"));
        if (!FallbackArtyMesh) FallbackArtyMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_g6/m_g6/StaticMeshes/m_g6.m_g6"));
        if (!FallbackArtyMesh) FallbackArtyMesh = FallbackTankMesh;
    }
    if (!FallbackAirMesh)
    {
        FallbackAirMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_apache/m_apache/StaticMeshes/m_apache.m_apache"));
        if (!FallbackAirMesh) FallbackAirMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_uh60/m_uh60/StaticMeshes/m_uh60.m_uh60"));
        if (!FallbackAirMesh) FallbackAirMesh = FallbackVehicleMesh;
    }
    if (!SelectionRingMesh)
    {
        SelectionRingMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
    }
    if (!SelectionRingMat)
    {
        SelectionRingMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_WW3_CoH3_TacticalRing.M_WW3_CoH3_TacticalRing"));
    }

    if (!RenderHostActor || !IsValid(RenderHostActor))
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        RenderHostActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Params);
        if (RenderHostActor)
        {
            USceneComponent* Root = NewObject<USceneComponent>(RenderHostActor, TEXT("MassRenderRoot"));
            RenderHostActor->SetRootComponent(Root);
            Root->RegisterComponent();

            SelectionRingISM = NewObject<UInstancedStaticMeshComponent>(RenderHostActor, TEXT("SelectionRingISM"));
            SelectionRingISM->SetupAttachment(Root);
            SelectionRingISM->SetStaticMesh(SelectionRingMesh);
            if (SelectionRingMat) SelectionRingISM->SetMaterial(0, SelectionRingMat);
            SelectionRingISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            SelectionRingISM->SetCastShadow(false);
            SelectionRingISM->NumCustomDataFloats = 4;
            SelectionRingISM->RegisterComponent();

            DugoutISM = NewObject<UInstancedStaticMeshComponent>(RenderHostActor, TEXT("DugoutISM"));
            DugoutISM->SetupAttachment(Root);
            UStaticMesh* BarrierMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/Photogrammetry/ph_concrete_road_barrier/concrete_road_barrier_1k/StaticMeshes/ph_concrete_road_barrier.ph_concrete_road_barrier"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            if (!BarrierMesh) BarrierMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/sandbag/sandbag/StaticMeshes/sandbag.sandbag"), nullptr, LOAD_NoWarn | LOAD_Quiet);
            if (!BarrierMesh) BarrierMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
            DugoutISM->SetStaticMesh(BarrierMesh);
            if (BarrierMesh)
            {
                const FBox B = BarrierMesh->GetBounds().GetBox();
                const float MaxHoriz = FMath::Max3<float>(static_cast<float>(B.GetSize().X), static_cast<float>(B.GetSize().Y), 1.f);
                DugoutVisualScale = FMath::Clamp(250.f / MaxHoriz, 0.001f, 50.f);
                DugoutZOffset = -static_cast<float>(B.Min.Z) * DugoutVisualScale;
            }
            DugoutISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            DugoutISM->SetCastShadow(true);
            DugoutISM->RegisterComponent();
        }
    }
}

void UWW3MassBattleSubsystem::ClearAllUnits()
{
    if (!UnitHandles.IsEmpty())
    {
        if (UWorld* World = GetWorld(); World && !World->bIsTearingDown)
        {
            if (UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>())
            {
                FMassEntityManager& EM = MassSys->GetMutableEntityManager();
                for (const FMassEntityHandle& Handle : UnitHandles)
                {
                    if (EM.IsEntityValid(Handle))
                    {
                        EM.DestroyEntity(Handle);
                    }
                }
            }
        }
    }

    UnitHandles.Reset();
    SpatialProxies.Reset();
    DeterministicIdToIndex.Reset();
    CombatEvents.Reset();
    NextDeterministicId = 1;
    AliveTeam0 = 0;
    AliveTeam1 = 0;
    SelectedCount = 0;
    LastLOD0Count = 0;
    LastLOD1Count = 0;
    LastLOD2Count = 0;
    SimTickMsAccum = 0.0;
    SimTickSamples = 0;

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        if (Vis.ISM_LOD0) Vis.ISM_LOD0->ClearInstances();
        if (Vis.ISM_LOD1) Vis.ISM_LOD1->ClearInstances();
        if (Vis.ISM_LOD2) Vis.ISM_LOD2->ClearInstances();
    }
    if (SelectionRingISM) SelectionRingISM->ClearInstances();
    if (DugoutISM) DugoutISM->ClearInstances();
}

UStaticMesh* UWW3MassBattleSubsystem::LoadRealUnitMesh(FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass) const
{
    const FString FK = FactionKey.ToString().ToUpper();
    const bool bWest = (FK == TEXT("US") || FK == TEXT("GB") || FK == TEXT("FR") || FK == TEXT("DE") || FK == TEXT("IL") || FK == TEXT("UA") || FK == TEXT("JP") || FK == TEXT("KR") || FK == TEXT("SA") || FK == TEXT("AE") || FK == TEXT("EU"));
    const bool bEast = (FK == TEXT("RU") || FK == TEXT("CN") || FK == TEXT("KP") || FK == TEXT("IN") || FK == TEXT("PK"));

    auto TryPath = [](const TCHAR* AssetPath) -> UStaticMesh*
    {
        return LoadObject<UStaticMesh>(nullptr, AssetPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
    };

    switch (UnitClass)
    {
    case EWW3MassUnitClass::Infantry:
        if (bWest) { if (UStaticMesh* M = ProbeMassSoldierIdleMesh(TEXT("sol_w"))) return M; }
        else if (bEast) { if (UStaticMesh* M = ProbeMassSoldierIdleMesh(TEXT("sol_e"))) return M; }
        else { if (UStaticMesh* M = ProbeMassSoldierIdleMesh(TEXT("sol_m"))) return M; }
        return FallbackInfantryMesh;

    case EWW3MassUnitClass::LightVehicle:
        if (bWest) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_humvee/m_humvee/StaticMeshes/m_humvee.m_humvee"))) return M; }
        else if (bEast) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_ozelot/m_ozelot/StaticMeshes/m_ozelot.m_ozelot"))) return M; }
        else { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_hilux/m_hilux/StaticMeshes/m_hilux.m_hilux"))) return M; }
        return FallbackVehicleMesh;

    case EWW3MassUnitClass::HeavyArmor:
        if (bWest)
        {
            if (FK == TEXT("DE") || FK == TEXT("EU")) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_leo2/m_leo2/StaticMeshes/m_leo2.m_leo2"))) return M; }
            if (FK == TEXT("IL")) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_merkava/m_merkava/StaticMeshes/m_merkava.m_merkava"))) return M; }
            if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_abrams/m_abrams/StaticMeshes/m_abrams.m_abrams"))) return M;
        }
        else if (bEast)
        {
            if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_t90/m_t90/StaticMeshes/m_t90.m_t90"))) return M;
            if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72.m_t72"))) return M;
        }
        else
        {
            if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72.m_t72"))) return M;
            if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_t62/m_t62/StaticMeshes/m_t62.m_t62"))) return M;
        }
        return FallbackTankMesh;

    case EWW3MassUnitClass::Artillery:
        if (bWest) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_g6/m_g6/StaticMeshes/m_g6.m_g6"))) return M; }
        else { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_msta/m_msta/StaticMeshes/m_msta.m_msta"))) return M; }
        return FallbackArtyMesh;

    case EWW3MassUnitClass::Aircraft:
        if (bWest) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_apache/m_apache/StaticMeshes/m_apache.m_apache"))) return M; }
        else if (bEast) { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_ka52/m_ka52/StaticMeshes/m_ka52.m_ka52"))) return M; }
        else { if (UStaticMesh* M = TryPath(TEXT("/Game/Assets/BakedModels/m_mi24/m_mi24/StaticMeshes/m_mi24.m_mi24"))) return M; }
        return FallbackAirMesh;
    }
    return FallbackInfantryMesh;
}

uint8 UWW3MassBattleSubsystem::ResolveOrCreateVisualArchetype(int32 TeamId, FName FactionKey, FName UnitKey, EWW3MassUnitClass UnitClass)
{
    const FName ArchKey(*FString::Printf(TEXT("T%d_%s_%d"), TeamId, *FactionKey.ToString(), static_cast<int32>(UnitClass)));
    for (int32 i = 0; i < VisualArchetypes.Num(); ++i)
    {
        if (VisualArchetypes[i].Key == ArchKey)
        {
            return static_cast<uint8>(i);
        }
    }

    FWW3MassArchetypeVisual Vis;
    Vis.Key = ArchKey;
    Vis.TeamId = TeamId;
    Vis.UnitClass = UnitClass;

    // Target CoH3 real-world dimensions in cm (normalized against mesh bounds!)
    float TargetDimCm = 165.f;
    bool bScaleByHeight = false;
    Vis.ZOffset = 0.f;
    Vis.MeshYawOffsetDeg = (UnitClass == EWW3MassUnitClass::Infantry) ? -90.f : 0.f;
    switch (UnitClass)
    {
    case EWW3MassUnitClass::Infantry:     TargetDimCm = 152.f; bScaleByHeight = true; break;
    case EWW3MassUnitClass::LightVehicle: TargetDimCm = 520.f; break;
    case EWW3MassUnitClass::HeavyArmor:   TargetDimCm = 760.f; break;
    case EWW3MassUnitClass::Artillery:    TargetDimCm = 720.f; break;
    case EWW3MassUnitClass::Aircraft:     TargetDimCm = 860.f; break; // WorldPos.Z already carries 1040 UU altitude!
    }
    Vis.VisualScale = 1.0f;

    if (!bHeadlessBenchmarkMode && RenderHostActor)
    {
        UStaticMesh* RealMesh = LoadRealUnitMesh(FactionKey, UnitKey, UnitClass);
        Vis.MeshLOD0 = RealMesh;
        Vis.MeshLOD1 = RealMesh;
        Vis.MeshLOD2 = RealMesh;

        if (RealMesh)
        {
            const FBox B = RealMesh->GetBounds().GetBox();
            const FVector Sz = B.GetSize();
            const float Ref = bScaleByHeight ? FMath::Max<float>((float)Sz.Z, 1.f) : FMath::Max3<float>((float)Sz.X, (float)Sz.Y, 1.f);
            Vis.VisualScale = FMath::Clamp(TargetDimCm / Ref, 0.0005f, 500.f);
            if (UnitClass != EWW3MassUnitClass::Infantry && Sz.Y > Sz.X * 1.18f)
            {
                Vis.MeshYawOffsetDeg = -90.f;
            }
            if (UnitClass != EWW3MassUnitClass::Aircraft)
            {
                Vis.ZOffset = -(float)B.Min.Z * Vis.VisualScale;
            }
        }

        const FLinearColor FactionStripeCol = (TeamId == 0)
            ? FLinearColor(0.14f, 0.42f, 0.22f, 1.f)
            : FLinearColor(0.46f, 0.14f, 0.12f, 1.f);

        auto MakeISM = [&](const FString& CompName, bool bCastShadows, int32 MinLOD) -> UInstancedStaticMeshComponent*
        {
            UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(RenderHostActor, *CompName);
            ISM->SetupAttachment(RenderHostActor->GetRootComponent());
            ISM->SetStaticMesh(RealMesh);
            ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            ISM->SetCastShadow(bCastShadows);
            ISM->SetCanEverAffectNavigation(false);
            ISM->bDisableCollision = true;
            ISM->NumCustomDataFloats = 4; // [0]=TeamId, [1]=AnimPhase/VAT, [2]=MuzzleFlash, [3]=HP01
            ISM->SetForcedLodModel(MinLOD);
            if (RealMesh)
            {
                const int32 NumM = ISM->GetNumMaterials();
                for (int32 mi = 0; mi < NumM; ++mi)
                {
                    if (UMaterialInterface* BaseM = ISM->GetMaterial(mi))
                    {
                        if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseM, RenderHostActor))
                        {
                            MID->SetVectorParameterValue(TEXT("FactionColor"), FactionStripeCol);
                            MID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.10f);
                            ISM->SetMaterial(mi, MID);
                        }
                    }
                }
            }
            ISM->RegisterComponent();
            return ISM;
        };

        const int32 Idx = VisualArchetypes.Num();
        Vis.ISM_LOD0 = MakeISM(FString::Printf(TEXT("MassISM_LOD0_%d"), Idx), true, 0);
        Vis.ISM_LOD1 = MakeISM(FString::Printf(TEXT("MassISM_LOD1_%d"), Idx), true, 1);
        Vis.ISM_LOD2 = MakeISM(FString::Printf(TEXT("MassISM_LOD2_%d"), Idx), false, 2);
    }

    const int32 NewIdx = VisualArchetypes.Add(MoveTemp(Vis));
    return static_cast<uint8>(FMath::Clamp(NewIdx, 0, 255));
}

uint32 UWW3MassBattleSubsystem::SpawnMassUnit(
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
    float SplashRadiusUU)
{
    EnsureArchetypeAndRenderHost();
    UWorld* World = GetWorld();
    if (!World || !bArchetypeReady) return 0;

    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    TArray<FMassEntityHandle> Created;
    EM.BatchCreateEntities(UnitArchetype, 1, Created);
    if (Created.IsEmpty()) return 0;

    const FMassEntityHandle Handle = Created[0];
    const uint32 DetId = NextDeterministicId++;
    const uint8 VisIdx = ResolveOrCreateVisualArchetype(TeamId, FactionKey, UnitKey, UnitClass);

    FWW3UnitIdentityFragment& IdFrag = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
    IdFrag.DeterministicId = DetId;
    IdFrag.FactionKey = FactionKey;
    IdFrag.UnitKey = UnitKey;
    IdFrag.UnitClass = UnitClass;
    IdFrag.MeshArchetypeIdx = VisIdx;
    IdFrag.CurrentLOD = 2;

    FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
    Xf.FixedPos = FWW3FixedVec2::FromWorld(WorldPos);
    FVector SpawnWorldPos = WorldPos;
    if (UnitClass == EWW3MassUnitClass::Aircraft)
    {
        SpawnWorldPos.Z = 1040.f;
    }
    else if (!bHeadlessBenchmarkMode)
    {
        if (UWW3PathfindingSubsystem* PathSys = World->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            SpawnWorldPos.Z = PathSys->SampleTerrainHeightZ(WorldPos, true);
        }
    }
    Xf.WorldPos = SpawnWorldPos;
    Xf.YawDeg = YawDeg;
    Xf.TurretYawDeg = YawDeg;
    Xf.MoveSpeedUU = MoveSpeedUU;
    Xf.RadiusUU = (UnitClass == EWW3MassUnitClass::Infantry) ? 48.f : (UnitClass == EWW3MassUnitClass::HeavyArmor ? 145.f : 110.f);
    Xf.VisualScale = VisualArchetypes.IsValidIndex(VisIdx) ? VisualArchetypes[VisIdx].VisualScale : 1.f;
    Xf.AnimPhase = static_cast<float>(DetId % 31) * 0.21f;

    FWW3HealthFragment& Health = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
    Health.HP = MaxHP;
    Health.MaxHP = MaxHP;
    Health.ArmorClass = ArmorClass;
    Health.bAlive = 1;
    // Directional armor: tanks heavily armored in front, vulnerable on flanks & rear
    if (UnitClass == EWW3MassUnitClass::HeavyArmor)
    {
        Health.FrontArmorMult = 0.72f;
        Health.SideArmorMult  = 1.45f;
        Health.RearArmorMult  = 2.35f;
    }
    else if (UnitClass == EWW3MassUnitClass::LightVehicle || UnitClass == EWW3MassUnitClass::Artillery)
    {
        Health.FrontArmorMult = 0.90f;
        Health.SideArmorMult  = 1.35f;
        Health.RearArmorMult  = 1.85f;
    }
    else
    {
        Health.FrontArmorMult = 1.0f;
        Health.SideArmorMult  = 1.15f;
        Health.RearArmorMult  = 1.35f;
    }

    FWW3CombatFragment& Combat = EM.GetFragmentDataChecked<FWW3CombatFragment>(Handle);
    Combat.Damage = Damage;
    Combat.RangeUU = RangeUU;
    Combat.FireCooldownSec = FireCooldownSec;
    Combat.CooldownRemaining = static_cast<float>(DetId % 7) * 0.08f;
    Combat.SplashRadiusUU = SplashRadiusUU;
    Combat.Ammo = MaxAmmo;
    Combat.MaxAmmo = MaxAmmo;
    Combat.WeaponClass = WeaponClass;
    Combat.TargetDeterministicId = 0;
    Combat.NextTargetScanTick = DetId & 3u;

    FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
    Fac.TeamId = TeamId;
    const FString FK = FactionKey.ToString().ToUpper();
    if (FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("KP") || FK == TEXT("OB"))
        Fac.MoraleDoctrine = EWW3MoraleDoctrine::Zealous;
    else if (FK == TEXT("SA") || FK == TEXT("AE") || FK == TEXT("IL"))
        Fac.MoraleDoctrine = EWW3MoraleDoctrine::FirepowerReliant;
    else if (FK == TEXT("IN") || FK == TEXT("UA") || FK == TEXT("TR"))
        Fac.MoraleDoctrine = EWW3MoraleDoctrine::HomeDefenders;
    else
        Fac.MoraleDoctrine = EWW3MoraleDoctrine::Professional;
    Fac.bInSupplyArea = 1;
    Fac.bSelected = 0;
    Fac.bInDugout = 0;

    FWW3MoraleFragment& Morale = EM.GetFragmentDataChecked<FWW3MoraleFragment>(Handle);
    Morale.Morale01 = 1.0f;
    Morale.Suppression01 = 0.0f;
    Morale.bRouting = 0;

    FWW3OrderFragment& Order = EM.GetFragmentDataChecked<FWW3OrderFragment>(Handle);
    Order.OrderType = EWW3MassOrderType::AttackMove;
    // Funnel ground forces across the 3 fortified Straits of Thunder bridge corridors (North +4800, Center 0, South -4800)!
    float TargetLaneY = WorldPos.Y * 0.65f;
    if (UnitClass != EWW3MassUnitClass::Aircraft)
    {
        if (WorldPos.Y > 2400.f)       TargetLaneY =  4800.f + FMath::Clamp((WorldPos.Y - 4800.f) * 0.12f, -260.f, 260.f);
        else if (WorldPos.Y < -2400.f) TargetLaneY = -4800.f + FMath::Clamp((WorldPos.Y + 4800.f) * 0.12f, -260.f, 260.f);
        else                           TargetLaneY = FMath::Clamp(WorldPos.Y * 0.12f, -260.f, 260.f);
    }
    Order.GoalWorldPos = FVector(TeamId == 0 ? 11000.f : -11000.f, TargetLaneY, 0.f);
    Order.GoalFixedPos = FWW3FixedVec2::FromWorld(Order.GoalWorldPos);
    Order.bGoalReached = 0;

    const int32 Idx = UnitHandles.Add(Handle);
    FSpatialProxy Proxy;
    Proxy.Handle = Handle;
    Proxy.DeterministicId = DetId;
    Proxy.TeamId = TeamId;
    Proxy.X = WorldPos.X;
    Proxy.Y = WorldPos.Y;
    Proxy.YawDeg = YawDeg;
    Proxy.RadiusUU = Xf.RadiusUU;
    Proxy.bAlive = 1;
    Proxy.ArmorClass = ArmorClass;
    SpatialProxies.Add(Proxy);
    DeterministicIdToIndex.Add(DetId, Idx);

    if (TeamId == 0) ++AliveTeam0; else ++AliveTeam1;
    return DetId;
}

void UWW3MassBattleSubsystem::SpawnCombinedArmsBattle(FName Team0Faction, FName Team1Faction, int32 UnitsPerSide, int64 DeterministicSeed)
{
    ClearAllUnits();
    EnsureArchetypeAndRenderHost();

    UWW3LockstepSubsystem* Lockstep = GetWorld() ? GetWorld()->GetSubsystem<UWW3LockstepSubsystem>() : nullptr;
    if (Lockstep)
    {
        Lockstep->ResetSession(DeterministicSeed);
    }

    const int32 ClampedPerSide = FMath::Clamp(UnitsPerSide, 1, 600);
    auto SpawnSide = [&](int32 TeamId, FName FactionKey)
    {
        const float BaseX = (TeamId == 0) ? -7400.f : 7400.f;
        const float FaceYaw = (TeamId == 0) ? 0.f : 180.f;
        const float DirSign = (TeamId == 0) ? 1.f : -1.f;

        // Combined-arms ratio: 60% Infantry, 18% IFV/APC, 12% Heavy MBT, 6% Artillery/MLRS, 4% Air/Drones
        const int32 NumInf  = FMath::RoundToInt(ClampedPerSide * 0.60f);
        const int32 NumIFV  = FMath::RoundToInt(ClampedPerSide * 0.18f);
        const int32 NumTank = FMath::RoundToInt(ClampedPerSide * 0.12f);
        const int32 NumArty = FMath::RoundToInt(ClampedPerSide * 0.06f);
        const int32 NumAir  = FMath::Max(0, ClampedPerSide - NumInf - NumIFV - NumTank - NumArty);

        auto PlaceLine = [&](int32 Count, EWW3MassUnitClass Cls, FName Key, float LineOffsetX, float RowSpacing, float ColSpacing,
                             float HP, float Dmg, float Range, float Speed, float CD, int32 Ammo, uint8 WepCls, uint8 ArmCls, float Splash)
        {
            const int32 PerColumn = FMath::Max(1, FMath::Min(Count, 30));
            for (int32 i = 0; i < Count; ++i)
            {
                const int32 Col = i / PerColumn;
                const int32 Row = i % PerColumn;
                const float JitterX = Lockstep ? (Lockstep->NextRandFloat01() - 0.5f) * 80.f : 0.f;
                const float JitterY = Lockstep ? (Lockstep->NextRandFloat01() - 0.5f) * 80.f : 0.f;
                const float X = BaseX + DirSign * (LineOffsetX - Col * ColSpacing) + JitterX;
                // Group ground squads into the 3 bridge-lane assault columns (South -4800, Center 0, North +4800) so they cross bridges, never water!
                float Y = (Row - (PerColumn - 1) * 0.5f) * RowSpacing + JitterY;
                if (Cls != EWW3MassUnitClass::Aircraft)
                {
                    const int32 LaneIdx = i % 3;
                    const float LaneCenterY = (LaneIdx == 0) ? 0.f : ((LaneIdx == 1) ? 4800.f : -4800.f);
                    const int32 InLane = i / 3;
                    const float LaneStep = (Cls == EWW3MassUnitClass::Infantry) ? 145.f : 340.f;
                    Y = LaneCenterY + ((InLane % 5) - 2) * LaneStep + JitterY * 0.35f;
                }
                const float Z = (Cls == EWW3MassUnitClass::Aircraft) ? 1040.f : 0.f;
                SpawnMassUnit(TeamId, FactionKey, Key, Cls, FVector(X, Y, Z), FaceYaw, HP, Dmg, Range, Speed, CD, Ammo, WepCls, ArmCls, Splash);
            }
        };

        PlaceLine(NumInf,  EWW3MassUnitClass::Infantry,     TEXT("rifle"), 2200.f, 260.f, 240.f, 150.f,  18.f, 2200.f, 440.f, 0.85f, 18, 0, 0,   0.f);
        PlaceLine(NumIFV,  EWW3MassUnitClass::LightVehicle, TEXT("ifv"),   1100.f, 420.f, 380.f, 380.f,  34.f, 2900.f, 650.f, 1.05f, 20, 1, 1,  90.f);
        PlaceLine(NumTank, EWW3MassUnitClass::HeavyArmor,   TEXT("mbt"),    400.f, 520.f, 460.f, 820.f,  92.f, 3600.f, 520.f, 2.20f, 16, 2, 2, 160.f);
        PlaceLine(NumArty, EWW3MassUnitClass::Artillery,    TEXT("mlrs"), -1200.f, 620.f, 520.f, 340.f, 115.f, 6800.f, 390.f, 4.20f, 10, 3, 1, 420.f);
        PlaceLine(NumAir,  EWW3MassUnitClass::Aircraft,     TEXT("heli"), -2000.f, 760.f, 520.f, 440.f,  58.f, 4200.f, 920.f, 1.30f, 16, 2, 3, 180.f);
    };

    SpawnSide(0, Team0Faction);
    SpawnSide(1, Team1Faction);
}

void UWW3MassBattleSubsystem::RebuildSpatialIndex(FMassEntityManager& EM)
{
    const int32 Count = UnitHandles.Num();
    SpatialGrid.Reset(Count);
    AliveTeam0 = 0;
    AliveTeam1 = 0;

    for (int32 i = 0; i < Count; ++i)
    {
        const FMassEntityHandle Handle = UnitHandles[i];
        const FWW3HealthFragment& Health = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        FSpatialProxy& Proxy = SpatialProxies[i];
        Proxy.bAlive = Health.bAlive;
        if (!Health.bAlive) continue;

        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        Proxy.X = Xf.WorldPos.X;
        Proxy.Y = Xf.WorldPos.Y;
        Proxy.YawDeg = Xf.YawDeg;

        SpatialGrid.Insert(i, Proxy.X, Proxy.Y);
        if (Proxy.TeamId == 0) ++AliveTeam0; else ++AliveTeam1;
    }
}

void UWW3MassBattleSubsystem::ApplyLockstepCommands(FMassEntityManager& EM, uint32 TickNum)
{
    UWW3LockstepSubsystem* Lockstep = GetWorld() ? GetWorld()->GetSubsystem<UWW3LockstepSubsystem>() : nullptr;
    if (!Lockstep) return;

    TArray<FWW3LockstepCommand> Cmds;
    Lockstep->PopCommandsForTick(TickNum, Cmds);
    for (const FWW3LockstepCommand& Cmd : Cmds)
    {
        const int32 N = Cmd.UnitIds.Num();
        const int32 Cols = FMath::Max(1, FMath::CeilToInt(FMath::Sqrt(static_cast<float>(N))));
        for (int32 k = 0; k < N; ++k)
        {
            const int32* IdxPtr = DeterministicIdToIndex.Find(Cmd.UnitIds[k]);
            if (!IdxPtr || !UnitHandles.IsValidIndex(*IdxPtr)) continue;

            const FMassEntityHandle Handle = UnitHandles[*IdxPtr];
            FWW3OrderFragment& Order = EM.GetFragmentDataChecked<FWW3OrderFragment>(Handle);
            FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);

            if (Cmd.OrderType == EWW3MassOrderType::Dugout)
            {
                Fac.bInDugout = 1;
                Order.OrderType = EWW3MassOrderType::Dugout;
                Order.bGoalReached = 1;
                continue;
            }

            if (Fac.bInDugout && Cmd.OrderType != EWW3MassOrderType::Idle)
            {
                // WW3 standing spec: move orders leave dugouts intact unless explicitly vacated
                continue;
            }

            const int32 Row = k / Cols;
            const int32 Col = k % Cols;
            const int64 OffsetXmm = static_cast<int64>((Row - Cols / 2) * 210) * FWW3FixedVec2::MmPerUU;
            const int64 OffsetYmm = static_cast<int64>((Col - Cols / 2) * 210) * FWW3FixedVec2::MmPerUU;

            Order.OrderType = Cmd.OrderType;
            Order.TargetDeterministicId = Cmd.TargetUnitId;
            Order.GoalFixedPos = FWW3FixedVec2(Cmd.TargetFixedPos.Xmm + OffsetXmm, Cmd.TargetFixedPos.Ymm + OffsetYmm);
            Order.GoalWorldPos = Order.GoalFixedPos.ToWorld(0.f);
            Order.bGoalReached = (Cmd.OrderType == EWW3MassOrderType::Idle) ? 1 : 0;
        }
    }
}

float UWW3MassBattleSubsystem::ComputeDirectionalArmorMultiplier(const FVector2D& ShotDirNorm, float TargetYawDeg, const FWW3HealthFragment& Health)
{
    const float Rad = FMath::DegreesToRadians(TargetYawDeg);
    const FVector2D TargetFwd(FMath::Cos(Rad), FMath::Sin(Rad));
    // ShotDirNorm points from attacker -> target; impact on front means ShotDirNorm opposes TargetFwd (dot < -0.707)
    const float Dot = FVector2D::DotProduct(ShotDirNorm, TargetFwd);
    if (Dot < -0.707f) return Health.FrontArmorMult; // Frontal armor hit
    if (Dot >  0.707f) return Health.RearArmorMult;  // Rear armor hit
    return Health.SideArmorMult;                     // Flank / side armor hit
}

float UWW3MassBattleSubsystem::ComputeWeaponVsArmorMultiplier(uint8 WeaponClass, uint8 ArmorClass)
{
    // Rows: 0=Rifle, 1=Autocannon, 2=AT/Tank, 3=Artillery, 4=AA
    // Cols: 0=Inf,   1=LightVeh,   2=Heavy,   3=Air
    static constexpr float Matrix[5][4] = {
        { 1.00f, 0.35f, 0.08f, 0.25f }, // Rifle/MG
        { 1.25f, 1.15f, 0.50f, 0.85f }, // Autocannon
        { 0.65f, 1.35f, 1.25f, 0.40f }, // AT/Tank
        { 1.40f, 1.10f, 0.85f, 0.15f }, // Artillery/MLRS
        { 0.45f, 0.60f, 0.20f, 1.65f }  // AA
    };
    const int32 W = FMath::Clamp(static_cast<int32>(WeaponClass), 0, 4);
    const int32 A = FMath::Clamp(static_cast<int32>(ArmorClass), 0, 3);
    return Matrix[W][A];
}

void UWW3MassBattleSubsystem::ExecuteDeterministicTick(float FixedDt)
{
    UWorld* World = GetWorld();
    if (!World || UnitHandles.IsEmpty()) return;

    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!MassSys || !Lockstep) return;

    const double StartSec = FPlatformTime::Seconds();

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    UWW3MoraleSubsystem* MoraleSys = World->GetSubsystem<UWW3MoraleSubsystem>();
    UWW3TerritorySubsystem* TerritorySys = World->GetSubsystem<UWW3TerritorySubsystem>();

    const uint32 TickNum = Lockstep->GetCurrentTick();

    // 1. Apply deterministic lockstep commands for this exact tick
    ApplyLockstepCommands(EM, TickNum);

    // 2. Rebuild O(N) spatial hash grid
    RebuildSpatialIndex(EM);

    const int32 Count = UnitHandles.Num();
    const int64 MaxStepScaleMm = FWW3FixedVec2::MmPerUU;

    // 3. Single linear O(N) pass over all 1,000 units: staggered targeting, directional armor combat, morale, avoidance & movement
    for (int32 i = 0; i < Count; ++i)
    {
        const FMassEntityHandle Handle = UnitHandles[i];
        FWW3HealthFragment& Health = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        if (!Health.bAlive) continue;

        const FWW3UnitIdentityFragment& IdFrag = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
        FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        FWW3CombatFragment& Combat = EM.GetFragmentDataChecked<FWW3CombatFragment>(Handle);
        FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        FWW3MoraleFragment& Morale = EM.GetFragmentDataChecked<FWW3MoraleFragment>(Handle);
        FWW3OrderFragment& Order = EM.GetFragmentDataChecked<FWW3OrderFragment>(Handle);

        // Cooldowns & suppression recovery
        if (Combat.CooldownRemaining > 0.f) Combat.CooldownRemaining = FMath::Max(0.f, Combat.CooldownRemaining - FixedDt);
        if (Combat.MuzzleFlashTimer > 0.f) Combat.MuzzleFlashTimer = FMath::Max(0.f, Combat.MuzzleFlashTimer - FixedDt);
        if (Morale.Suppression01 > 0.f) Morale.Suppression01 = FMath::Max(0.f, Morale.Suppression01 - 0.14f * FixedDt);

        // Periodic supply area check (every 16 ticks staggered per unit)
        if (((TickNum + IdFrag.DeterministicId) & 15u) == 0u)
        {
            if (TerritorySys && !bHeadlessBenchmarkMode)
            {
                Fac.bInSupplyArea = TerritorySys->IsInSupplyArea(Fac.TeamId, Xf.WorldPos) ? 1 : 0;
                if (Fac.bInSupplyArea && Combat.Ammo < Combat.MaxAmmo)
                {
                    Combat.Ammo = FMath::Min(Combat.MaxAmmo, Combat.Ammo + 2);
                }
                if (IdFrag.UnitClass == EWW3MassUnitClass::Infantry && Health.HP < Health.MaxHP && TerritorySys->IsNearFriendlyHospital(Fac.TeamId, Xf.WorldPos))
                {
                    Health.HP = FMath::Min(Health.MaxHP, Health.HP + Health.MaxHP * 0.015f);
                }
            }
            else if (Combat.Ammo < Combat.MaxAmmo)
            {
                // Benchmark / Test Range auto-resupply
                Combat.Ammo = Combat.MaxAmmo;
            }
        }

        // Validate existing target
        int32 TargetIdx = INDEX_NONE;
        if (Combat.TargetDeterministicId != 0)
        {
            if (const int32* Found = DeterministicIdToIndex.Find(Combat.TargetDeterministicId))
            {
                if (SpatialProxies.IsValidIndex(*Found) && SpatialProxies[*Found].bAlive)
                {
                    const float Dx = SpatialProxies[*Found].X - Xf.WorldPos.X;
                    const float Dy = SpatialProxies[*Found].Y - Xf.WorldPos.Y;
                    const float MaxTrackSq = (Combat.RangeUU * 1.35f) * (Combat.RangeUU * 1.35f);
                    if (Dx * Dx + Dy * Dy <= MaxTrackSq)
                    {
                        TargetIdx = *Found;
                    }
                }
            }
            if (TargetIdx == INDEX_NONE)
            {
                Combat.TargetDeterministicId = 0;
            }
        }

        // Staggered O(N) target scan (every 4 ticks per unit -> only 25% of army scans per tick!)
        if (TargetIdx == INDEX_NONE && TickNum >= Combat.NextTargetScanTick)
        {
            Combat.NextTargetScanTick = TickNum + 4u;
            const float ScanRadius = FMath::Min(Combat.RangeUU * 1.25f, 4500.f);
            const float ScanRadiusSq = ScanRadius * ScanRadius;
            float BestDistSq = ScanRadiusSq;
            uint32 BestDetId = 0;
            int32 BestIdx = INDEX_NONE;

            SpatialGrid.QueryRadius(Xf.WorldPos.X, Xf.WorldPos.Y, ScanRadius, [&](int32 CandIdx) -> bool
            {
                const FSpatialProxy& Cand = SpatialProxies[CandIdx];
                if (!Cand.bAlive || Cand.TeamId == Fac.TeamId) return true;
                const float Dx = Cand.X - Xf.WorldPos.X;
                const float Dy = Cand.Y - Xf.WorldPos.Y;
                const float D2 = Dx * Dx + Dy * Dy;
                if (D2 < BestDistSq || (FMath::IsNearlyEqual(D2, BestDistSq, 1.f) && Cand.DeterministicId < BestDetId))
                {
                    BestDistSq = D2;
                    BestDetId = Cand.DeterministicId;
                    BestIdx = CandIdx;
                }
                return true;
            });

            if (BestIdx != INDEX_NONE)
            {
                TargetIdx = BestIdx;
                Combat.TargetDeterministicId = BestDetId;
            }
        }

        // Combat engagement & directional armor resolution
        bool bInRangeToFire = false;
        if (TargetIdx != INDEX_NONE)
        {
            const FSpatialProxy& TargetProxy = SpatialProxies[TargetIdx];
            const float Dx = TargetProxy.X - Xf.WorldPos.X;
            const float Dy = TargetProxy.Y - Xf.WorldPos.Y;
            const float DistSq = Dx * Dx + Dy * Dy;
            const float RangeSq = Combat.RangeUU * Combat.RangeUU;

            Xf.TurretYawDeg = FMath::RadiansToDegrees(FMath::Atan2(Dy, Dx));

            if (DistSq <= RangeSq && Combat.Ammo > 0 && !Morale.bRouting)
            {
                bInRangeToFire = true;
                if (Combat.CooldownRemaining <= 0.f)
                {
                    const float Dist = FMath::Max(1.f, FMath::Sqrt(DistSq));
                    const FVector2D ShotDir(Dx / Dist, Dy / Dist);

                    const FMassEntityHandle TargetHandle = TargetProxy.Handle;
                    FWW3HealthFragment& TargetHealth = EM.GetFragmentDataChecked<FWW3HealthFragment>(TargetHandle);
                    FWW3MoraleFragment& TargetMorale = EM.GetFragmentDataChecked<FWW3MoraleFragment>(TargetHandle);
                    const FWW3FactionFragment& TargetFac = EM.GetFragmentDataChecked<FWW3FactionFragment>(TargetHandle);

                    if (TargetHealth.bAlive)
                    {
                        const float DirArmorMult = ComputeDirectionalArmorMultiplier(ShotDir, TargetProxy.YawDeg, TargetHealth);
                        const float WepArmorMult = ComputeWeaponVsArmorMultiplier(Combat.WeaponClass, TargetHealth.ArmorClass);
                        const float CoverMult = TargetFac.bInDugout ? 0.45f : 1.0f;
                        const float VetMult = 1.0f + 0.12f * static_cast<float>(Morale.VeterancyRank);
                        // Deterministic accuracy jitter via Lockstep PRNG (0.90..1.10)
                        const float DetRoll = 0.90f + Lockstep->NextRandFloat01() * 0.20f;
                        const float FinalDamage = Combat.Damage * DirArmorMult * WepArmorMult * CoverMult * VetMult * DetRoll;

                        TargetHealth.HP -= FinalDamage;
                        TargetMorale.Suppression01 = FMath::Clamp(TargetMorale.Suppression01 + (Combat.WeaponClass == 0 ? 0.10f : 0.22f), 0.f, 1.f);
                        TargetMorale.Morale01 = FMath::Clamp(TargetMorale.Morale01 - FinalDamage / FMath::Max(1.f, TargetHealth.MaxHP) * 0.35f, 0.f, 1.f);

                        // WW3 Standing Rule: Zealous NEVER routs!
                        if (TargetFac.MoraleDoctrine != EWW3MoraleDoctrine::Zealous)
                        {
                            const bool bShouldRout = MoraleSys
                                ? MoraleSys->ShouldUnitRout(TargetFac.MoraleDoctrine, TargetMorale.Morale01, TargetFac.bInSupplyArea != 0, false, false)
                                : (TargetMorale.Morale01 < 0.15f);
                            if (bShouldRout)
                            {
                                TargetMorale.bRouting = 1;
                            }
                        }

                        // Emit Niagara GPU VFX event (capped to keep render thread lightweight during 500v500)
                        if (!bHeadlessBenchmarkMode && CombatEvents.Num() < 96)
                        {
                            FWW3MassCombatEvent Ev;
                            Ev.Kind = (Combat.WeaponClass >= 2) ? FWW3MassCombatEvent::EKind::Explosion : FWW3MassCombatEvent::EKind::Tracer;
                            Ev.StartWorld = Xf.WorldPos + FVector(0.f, 0.f, 75.f);
                            Ev.EndWorld = FVector(TargetProxy.X, TargetProxy.Y, 55.f);
                            Ev.WeaponClass = Combat.WeaponClass;
                            Ev.TeamId = Fac.TeamId;
                            Ev.Scale = (Combat.WeaponClass == 3) ? 2.2f : (Combat.WeaponClass == 2 ? 1.4f : 0.8f);
                            CombatEvents.Add(Ev);
                        }

                        // Splash damage for artillery / tank HE
                        if (Combat.SplashRadiusUU > 10.f)
                        {
                            const float SplashSq = Combat.SplashRadiusUU * Combat.SplashRadiusUU;
                            SpatialGrid.QueryRadius(TargetProxy.X, TargetProxy.Y, Combat.SplashRadiusUU, [&](int32 SplashIdx) -> bool
                            {
                                if (SplashIdx == TargetIdx) return true;
                                const FSpatialProxy& SP = SpatialProxies[SplashIdx];
                                if (!SP.bAlive || SP.TeamId == Fac.TeamId) return true;
                                const float SDx = SP.X - TargetProxy.X;
                                const float SDy = SP.Y - TargetProxy.Y;
                                if (SDx * SDx + SDy * SDy <= SplashSq)
                                {
                                    FWW3HealthFragment& SH = EM.GetFragmentDataChecked<FWW3HealthFragment>(SP.Handle);
                                    if (SH.bAlive)
                                    {
                                        SH.HP -= FinalDamage * 0.45f;
                                        if (SH.HP <= 0.f)
                                        {
                                            SH.HP = 0.f;
                                            SH.bAlive = 0;
                                            SpatialProxies[SplashIdx].bAlive = 0;
                                        }
                                    }
                                }
                                return true;
                            });
                        }

                        if (TargetHealth.HP <= 0.f)
                        {
                            TargetHealth.HP = 0.f;
                            TargetHealth.bAlive = 0;
                            SpatialProxies[TargetIdx].bAlive = 0;
                            Combat.TargetDeterministicId = 0;
                            ++Morale.Kills;
                            Morale.VeterancyRank = static_cast<uint8>(FMath::Min<uint16>(3, Morale.Kills / 3));

                            if (!bHeadlessBenchmarkMode && CombatEvents.Num() < 96)
                            {
                                FWW3MassCombatEvent DieEv;
                                DieEv.Kind = (Combat.WeaponClass == 3) ? FWW3MassCombatEvent::EKind::ArtilleryCrater : FWW3MassCombatEvent::EKind::UnitDestroyed;
                                DieEv.StartWorld = FVector(TargetProxy.X, TargetProxy.Y, 40.f);
                                DieEv.EndWorld = DieEv.StartWorld;
                                DieEv.Scale = (TargetHealth.ArmorClass >= 2) ? 2.0f : 1.0f;
                                DieEv.TeamId = TargetFac.TeamId;
                                CombatEvents.Add(DieEv);
                            }
                        }

                        Combat.Ammo = FMath::Max(0, Combat.Ammo - 1);
                        const float SupFirePenalty = (Morale.Suppression01 >= 0.75f) ? 2.2f : (Morale.Suppression01 >= 0.40f ? 1.45f : 1.0f);
                        Combat.CooldownRemaining = Combat.FireCooldownSec * SupFirePenalty;
                        Combat.MuzzleFlashTimer = 0.12f;
                    }
                }
            }
        }

        // 4. Intelligent Flow-Field Pathfinding + Predictive Local Avoidance + Hard Non-Penetration + Bridge Guardrail Discipline!
        if (Fac.bInDugout)
        {
            Xf.Velocity = FVector2D::ZeroVector;
            continue;
        }

        UWW3PathfindingSubsystem* PathSys = bHeadlessBenchmarkMode ? nullptr : World->GetSubsystem<UWW3PathfindingSubsystem>();
        const EWW3NavDomain NavDom = (IdFrag.UnitClass == EWW3MassUnitClass::Aircraft)
            ? EWW3NavDomain::Aircraft
            : (IdFrag.UnitClass == EWW3MassUnitClass::Infantry ? EWW3NavDomain::Infantry : EWW3NavDomain::GroundVehicle);

        FVector2D DesiredDir = FVector2D::ZeroVector;
        bool bWantsMove = false;
        FVector ActiveGoal = Order.GoalWorldPos;

        if (Morale.bRouting)
        {
            const float RetreatX = (Fac.TeamId == 0) ? -14000.f : 14000.f;
            ActiveGoal = FVector(RetreatX, Xf.WorldPos.Y * 0.4f, 0.f);
            bWantsMove = true;
            if (Morale.Morale01 > 0.45f) Morale.bRouting = 0;
        }
        else if (Order.OrderType == EWW3MassOrderType::Move || (!bInRangeToFire && (Order.OrderType == EWW3MassOrderType::AttackMove || Order.OrderType == EWW3MassOrderType::AttackTarget)))
        {
            if (TargetIdx != INDEX_NONE && Order.OrderType != EWW3MassOrderType::Move)
            {
                ActiveGoal.X = SpatialProxies[TargetIdx].X;
                ActiveGoal.Y = SpatialProxies[TargetIdx].Y;
            }
            const FVector2D ToGoal(ActiveGoal.X - Xf.WorldPos.X, ActiveGoal.Y - Xf.WorldPos.Y);
            if (ToGoal.SizeSquared() > 180.f * 180.f)
            {
                bWantsMove = true;
            }
            else if (Order.OrderType == EWW3MassOrderType::Move)
            {
                Order.bGoalReached = 1;
                Order.OrderType = EWW3MassOrderType::Idle;
            }
        }

        if (bWantsMove)
        {
            if (PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
            {
                DesiredDir = PathSys->SampleFlowFieldDirection(Xf.WorldPos, ActiveGoal, NavDom);
            }
            else
            {
                DesiredDir = FVector2D(ActiveGoal.X - Xf.WorldPos.X, ActiveGoal.Y - Xf.WorldPos.Y).GetSafeNormal();
            }
        }

        // Predictive RVO + Hard Non-Penetration separation against immediate spatial neighbors (ZERO overlapping tanks!)
        FVector2D Separation = FVector2D::ZeroVector;
        FVector2D HardPush   = FVector2D::ZeroVector;
        if (IdFrag.UnitClass != EWW3MassUnitClass::Aircraft)
        {
            const float MyRad = FMath::Max(Xf.RadiusUU, (IdFrag.UnitClass == EWW3MassUnitClass::HeavyArmor || IdFrag.UnitClass == EWW3MassUnitClass::Artillery) ? 310.f : (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle ? 240.f : 115.f));
            const float QueryR = MyRad * 3.1f;
            int32 NeighborBudget = 32;
            SpatialGrid.QueryRadius(Xf.WorldPos.X, Xf.WorldPos.Y, QueryR, [&](int32 OtherIdx) -> bool
            {
                if (OtherIdx == i) return true;
                const FSpatialProxy& Other = SpatialProxies[OtherIdx];
                if (!Other.bAlive || Other.ArmorClass == 3) return true; // Ignore aircraft from ground separation!
                const float Dx = Xf.WorldPos.X - Other.X;
                const float Dy = Xf.WorldPos.Y - Other.Y;
                const float D2 = Dx * Dx + Dy * Dy;
                const float OtherRad = FMath::Max(Other.RadiusUU, (Other.ArmorClass == 2) ? 310.f : (Other.ArmorClass == 1 ? 240.f : 115.f));
                const float HardR = (MyRad + OtherRad) * 1.05f;
                if (D2 > 0.25f && D2 < HardR * HardR)
                {
                    const float D = FMath::Sqrt(D2);
                    const float Pen = HardR - D;
                    const FVector2D PushDir(Dx / D, Dy / D);
                    HardPush += PushDir * (Pen * 0.52f);
                    // Consistent right-hand tangential passing impulse prevents bridge head-on deadlocks!
                    const FVector2D RightTang(-PushDir.Y, PushDir.X);
                    Separation += PushDir * 1.45f + RightTang * 0.65f;
                    if (--NeighborBudget <= 0) return false;
                }
                else if (D2 < QueryR * QueryR)
                {
                    const float D = FMath::Sqrt(D2);
                    const float Push = (QueryR - D) / QueryR;
                    Separation.X += (Dx / D) * Push * 0.85f;
                    Separation.Y += (Dy / D) * Push * 0.85f;
                    if (--NeighborBudget <= 0) return false;
                }
                return true;
            });
        }

        const float SupSpeedMult = (Morale.Suppression01 >= 0.75f) ? 0.25f : (Morale.Suppression01 >= 0.40f ? 0.65f : 1.0f);
        const float TerrMult = (PathSys && PathSys->IsGridBuilt()) ? PathSys->GetTerrainSpeedMultiplier(Xf.WorldPos, NavDom) : 1.0f;
        const float MaxSpd = Xf.MoveSpeedUU * SupSpeedMult * TerrMult;
        FVector2D TargetVel = (bWantsMove ? DesiredDir * MaxSpd : FVector2D::ZeroVector) + Separation * (MaxSpd * 0.72f);
        TargetVel = TargetVel.GetClampedToMaxSize(MaxSpd);

        // Smooth acceleration inertia (vehicles accelerate/decelerate physically instead of instant teleport velocity!)
        const float AccelRate = (IdFrag.UnitClass == EWW3MassUnitClass::Infantry) ? 12.f : 4.2f;
        Xf.Velocity = FMath::Vector2DInterpTo(Xf.Velocity, TargetVel, FixedDt, AccelRate);

        FVector NextPos = Xf.WorldPos + FVector(Xf.Velocity.X * FixedDt + HardPush.X, Xf.Velocity.Y * FixedDt + HardPush.Y, 0.f);
        NextPos.X = FMath::Clamp(NextPos.X, -MapHalfExtentUU, MapHalfExtentUU);
        NextPos.Y = FMath::Clamp(NextPos.Y, -MapHalfExtentUU, MapHalfExtentUU);

        // Strict bridge guardrail & shoreline containment so NO unit ever drives into water or hangs off a bridge!
        bool bOnBridge = false;
        if (PathSys && PathSys->IsGridBuilt() && NavDom != EWW3NavDomain::Aircraft)
        {
            const float ClampR = (IdFrag.UnitClass == EWW3MassUnitClass::HeavyArmor) ? 260.f : (IdFrag.UnitClass == EWW3MassUnitClass::LightVehicle ? 200.f : 90.f);
            PathSys->ClampPositionToBridgeOrLand(NextPos, ClampR, NavDom, bOnBridge);
        }

        Xf.FixedPos.Xmm = FMath::RoundToInt64(static_cast<double>(NextPos.X) * static_cast<double>(MaxStepScaleMm));
        Xf.FixedPos.Ymm = FMath::RoundToInt64(static_cast<double>(NextPos.Y) * static_cast<double>(MaxStepScaleMm));
        float FinalZ = 1040.f;
        if (IdFrag.UnitClass != EWW3MassUnitClass::Aircraft)
        {
            const float TerrainZ = (PathSys && PathSys->IsGridBuilt()) ? PathSys->SampleTerrainHeightZ(NextPos, true) : (bOnBridge ? 16.f : 0.f);
            FinalZ = bOnBridge ? FMath::Max(TerrainZ, NextPos.Z) : TerrainZ;
        }
        Xf.WorldPos = Xf.FixedPos.ToWorld(FinalZ);

        if (Xf.Velocity.SizeSquared() > 25.f)
        {
            const float WantYaw = FMath::RadiansToDegrees(FMath::Atan2(Xf.Velocity.Y, Xf.Velocity.X));
            const float MaxTurn = (IdFrag.UnitClass == EWW3MassUnitClass::Infantry ? 420.f : 145.f) * FixedDt;
            const float Diff = FRotator::NormalizeAxis(WantYaw - Xf.YawDeg);
            Xf.YawDeg += FMath::Clamp(Diff, -MaxTurn, MaxTurn);
            Xf.AnimPhase += FixedDt * 5.0f;
        }
    }

    Lockstep->AdvanceTickCounter();

    const double ElapsedMs = (FPlatformTime::Seconds() - StartSec) * 1000.0;
    LastSimTickMs = ElapsedMs;
    SimTickMsAccum += ElapsedMs;
    ++SimTickSamples;
    AvgSimTickMs = SimTickMsAccum / static_cast<double>(SimTickSamples);
}

void UWW3MassBattleSubsystem::UpdateTiered3DVisuals(const FVector& CameraWorldPos)
{
    if (bHeadlessBenchmarkMode || !RenderHostActor) return;
    UWorld* World = GetWorld();
    if (!World) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        Vis.PendingLOD0.Reset();
        Vis.PendingLOD1.Reset();
        Vis.PendingLOD2.Reset();
    }

    TArray<FTransform> SelectedRings;
    TArray<FTransform> DugoutTransforms;
    int32 LOD0Budget = MaxLOD0Instances;
    LastLOD0Count = 0;
    LastLOD1Count = 0;
    LastLOD2Count = 0;
    SelectedCount = 0;

    const int32 Count = UnitHandles.Num();
    for (int32 i = 0; i < Count; ++i)
    {
        const FMassEntityHandle Handle = UnitHandles[i];
        const FWW3HealthFragment& Health = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        if (!Health.bAlive) continue;

        FWW3UnitIdentityFragment& IdFrag = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        const FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);

        if (!VisualArchetypes.IsValidIndex(IdFrag.MeshArchetypeIdx)) continue;
        FWW3MassArchetypeVisual& Vis = VisualArchetypes[IdFrag.MeshArchetypeIdx];

        const float DistSq = FVector::DistSquared2D(Xf.WorldPos, CameraWorldPos);
        float SubtleBob = 0.f;
        float ForwardLeanPitch = 0.f;
        if (IdFrag.UnitClass == EWW3MassUnitClass::Infantry && Xf.Velocity.SizeSquared() > 100.f)
        {
            SubtleBob = FMath::Abs(FMath::Sin(Xf.AnimPhase)) * 5.8f;
            ForwardLeanPitch = -9.f;
        }
        else if (IdFrag.UnitClass == EWW3MassUnitClass::Aircraft)
        {
            SubtleBob = FMath::Sin(Xf.AnimPhase * 0.45f + static_cast<float>(IdFrag.DeterministicId) * 1.37f) * 16.f;
            ForwardLeanPitch = -6.f;
        }
        const FQuat WorldOrient =
            FRotator(ForwardLeanPitch, Xf.YawDeg, 0.f).Quaternion() *
            FRotator(0.f, Vis.MeshYawOffsetDeg, 0.f).Quaternion();
        const FTransform T(
            WorldOrient,
            Xf.WorldPos + FVector(0.f, 0.f, Vis.ZOffset + SubtleBob),
            FVector(Xf.VisualScale)
        );

        if (DistSq <= LOD0DistSqUU && LOD0Budget > 0)
        {
            IdFrag.CurrentLOD = 0;
            Vis.PendingLOD0.Add(T);
            --LOD0Budget;
            ++LastLOD0Count;
        }
        else if (DistSq <= LOD1DistSqUU)
        {
            IdFrag.CurrentLOD = 1;
            Vis.PendingLOD1.Add(T);
            ++LastLOD1Count;
        }
        else
        {
            IdFrag.CurrentLOD = 2;
            Vis.PendingLOD2.Add(T);
            ++LastLOD2Count;
        }

        if (Fac.bSelected)
        {
            ++SelectedCount;
            const float RingScale = Xf.RadiusUU / 42.f;
            SelectedRings.Add(FTransform(FRotator::ZeroRotator, FVector(Xf.WorldPos.X, Xf.WorldPos.Y, Xf.WorldPos.Z + 6.f), FVector(RingScale, RingScale, 1.f)));
        }
        if (Fac.bInDugout)
        {
            DugoutTransforms.Add(FTransform(FRotator(0.f, Xf.YawDeg, 0.f), FVector(Xf.WorldPos.X, Xf.WorldPos.Y, Xf.WorldPos.Z + DugoutZOffset), FVector(DugoutVisualScale)));
        }
    }

    // Persistent ISM instance update (avoids per-frame ClearInstances + AddInstances GPU buffer churn!)
    auto UploadISMPersistent = [](UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Transforms)
    {
        if (!ISM) return;
        const int32 CurCount = ISM->GetInstanceCount();
        const int32 NewCount = Transforms.Num();
        if (NewCount == 0)
        {
            if (CurCount > 0) ISM->ClearInstances();
            return;
        }
        if (NewCount == CurCount)
        {
            ISM->BatchUpdateInstancesTransforms(0, Transforms, true, true, true);
            return;
        }
        if (NewCount > CurCount)
        {
            if (CurCount > 0)
            {
                for (int32 k = 0; k < CurCount; ++k)
                {
                    ISM->UpdateInstanceTransform(k, Transforms[k], true, false, true);
                }
            }
            TArray<FTransform> Extra;
            Extra.Append(Transforms.GetData() + CurCount, NewCount - CurCount);
            ISM->AddInstances(Extra, false, true);
            ISM->MarkRenderStateDirty();
            return;
        }
        // NewCount < CurCount
        ISM->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
        for (int32 r = CurCount - 1; r >= NewCount; --r)
        {
            ISM->RemoveInstance(r);
        }
        ISM->MarkRenderStateDirty();
    };

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        UploadISMPersistent(Vis.ISM_LOD0, Vis.PendingLOD0);
        UploadISMPersistent(Vis.ISM_LOD1, Vis.PendingLOD1);
        UploadISMPersistent(Vis.ISM_LOD2, Vis.PendingLOD2);
    }

    UploadISMPersistent(SelectionRingISM, SelectedRings);
    UploadISMPersistent(DugoutISM, DugoutTransforms);
}

void UWW3MassBattleSubsystem::TickMassBattle(float FrameDeltaSeconds, const FVector& CameraWorldPos)
{
    UWorld* World = GetWorld();
    if (!World || UnitHandles.IsEmpty()) return;

    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!Lockstep) return;

    const int32 Steps = Lockstep->ConsumeFixedSteps(FrameDeltaSeconds);
    for (int32 s = 0; s < Steps; ++s)
    {
        ExecuteDeterministicTick(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
    }

    UpdateTiered3DVisuals(CameraWorldPos);
}

uint64 UWW3MassBattleSubsystem::ComputeDeterministicChecksum() const
{
    UWorld* World = GetWorld();
    if (!World) return 0;
    const UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;
    const FMassEntityManager& EM = MassSys->GetEntityManager();

    uint64 Hash = UWW3LockstepSubsystem::FnvOffsetBasis;
    const int32 Count = UnitHandles.Num();
    for (int32 i = 0; i < Count; ++i)
    {
        const FMassEntityHandle Handle = UnitHandles[i];
        const FWW3UnitIdentityFragment& Id = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        const FWW3CombatFragment& C = EM.GetFragmentDataChecked<FWW3CombatFragment>(Handle);

        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(Id.DeterministicId));
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(Xf.FixedPos.Xmm));
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(Xf.FixedPos.Ymm));
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(FMath::RoundToInt(H.HP * 100.f)));
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(H.bAlive));
        Hash = UWW3LockstepSubsystem::HashMix64(Hash, static_cast<uint64>(C.Ammo));
    }
    return Hash;
}

UWW3MassBattleSubsystem::FStressTestReport UWW3MassBattleSubsystem::Run500v500StressAndParityTest(int32 UnitsPerSide, int32 TicksToSimulate, int64 Seed)
{
    FStressTestReport Report;
    Report.TicksSimulated = TicksToSimulate;
    const bool bPrevHeadless = bHeadlessBenchmarkMode;
    bHeadlessBenchmarkMode = true;

    double MaxMs = 0.0;
    double SumMs = 0.0;

    // Run A
    SpawnCombinedArmsBattle(TEXT("IR"), TEXT("US"), UnitsPerSide, Seed);
    Report.TotalUnitsSpawned = GetTotalUnitCount();
    for (int32 t = 0; t < TicksToSimulate; ++t)
    {
        ExecuteDeterministicTick(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
        SumMs += LastSimTickMs;
        MaxMs = FMath::Max(MaxMs, LastSimTickMs);
    }
    Report.ChecksumRunA = ComputeDeterministicChecksum();
    Report.Team0Alive = AliveTeam0;
    Report.Team1Alive = AliveTeam1;
    Report.AvgTickMs = (TicksToSimulate > 0) ? (SumMs / static_cast<double>(TicksToSimulate)) : 0.0;
    Report.MaxTickMs = MaxMs;

    // Run B (identical seed -> must produce bit-identical 64-bit world-state checksum)
    SpawnCombinedArmsBattle(TEXT("IR"), TEXT("US"), UnitsPerSide, Seed);
    for (int32 t = 0; t < TicksToSimulate; ++t)
    {
        ExecuteDeterministicTick(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
    }
    Report.ChecksumRunB = ComputeDeterministicChecksum();
    Report.bDeterministicMatch = (Report.ChecksumRunA == Report.ChecksumRunB && Report.ChecksumRunA != 0ULL);
    Report.bUnder4msBudget = (Report.AvgTickMs < 4.0);

    ClearAllUnits();
    bHeadlessBenchmarkMode = bPrevHeadless;
    return Report;
}

// ============================================================================
// Selection & Orders API
// ============================================================================
void UWW3MassBattleSubsystem::ClearSelection()
{
    UWorld* World = GetWorld();
    if (!World) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle).bSelected = 0;
    }
    SelectedCount = 0;
}

int32 UWW3MassBattleSubsystem::SelectUnitsInScreenBox(APlayerController* PC, const FVector2D& BoxMin, const FVector2D& BoxMax, int32 PlayerTeam, bool bAdditive)
{
    if (!PC || !GetWorld()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    if (!bAdditive) ClearSelection();

    int32 CountSel = 0;
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (!H.bAlive || Fac.TeamId != PlayerTeam) continue;

        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        FVector2D ScreenPos;
        if (PC->ProjectWorldLocationToScreen(Xf.WorldPos + FVector(0.f, 0.f, 50.f), ScreenPos))
        {
            if (ScreenPos.X >= BoxMin.X && ScreenPos.X <= BoxMax.X && ScreenPos.Y >= BoxMin.Y && ScreenPos.Y <= BoxMax.Y)
            {
                Fac.bSelected = 1;
            }
        }
        if (Fac.bSelected) ++CountSel;
    }
    SelectedCount = CountSel;
    return CountSel;
}

int32 UWW3MassBattleSubsystem::SelectAllCombatUnits(int32 PlayerTeam, bool bExcludeDugouts)
{
    if (!GetWorld()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    int32 CountSel = 0;
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (!H.bAlive || Fac.TeamId != PlayerTeam) continue;
        if (bExcludeDugouts && Fac.bInDugout)
        {
            Fac.bSelected = 0;
            continue;
        }
        Fac.bSelected = 1;
        ++CountSel;
    }
    SelectedCount = CountSel;
    return CountSel;
}

int32 UWW3MassBattleSubsystem::SelectSameTypeNearWorld(const FVector& WorldPos, int32 PlayerTeam, float RadiusUU)
{
    if (!GetWorld()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    // Find closest friendly unit first
    float BestD2 = 600.f * 600.f;
    EWW3MassUnitClass TargetClass = EWW3MassUnitClass::Infantry;
    bool bFound = false;
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        const FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (!H.bAlive || Fac.TeamId != PlayerTeam) continue;
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        const float D2 = FVector::DistSquared2D(Xf.WorldPos, WorldPos);
        if (D2 < BestD2)
        {
            BestD2 = D2;
            TargetClass = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle).UnitClass;
            bFound = true;
        }
    }
    if (!bFound) return 0;

    ClearSelection();
    int32 CountSel = 0;
    const float R2 = RadiusUU * RadiusUU;
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (!H.bAlive || Fac.TeamId != PlayerTeam) continue;
        if (EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle).UnitClass != TargetClass) continue;
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        if (FVector::DistSquared2D(Xf.WorldPos, WorldPos) <= R2)
        {
            Fac.bSelected = 1;
            ++CountSel;
        }
    }
    SelectedCount = CountSel;
    return CountSel;
}

void UWW3MassBattleSubsystem::IssueOrderToSelected(EWW3MassOrderType OrderType, const FVector& TargetWorld, uint32 TargetUnitId, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd)
{
    UWorld* World = GetWorld();
    if (!World) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!MassSys || !Lockstep) return;
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    FWW3LockstepCommand Cmd;
    Cmd.PlayerId = 0;
    Cmd.OrderType = OrderType;
    Cmd.TargetFixedPos = FWW3FixedVec2::FromWorld(TargetWorld);
    Cmd.TargetUnitId = TargetUnitId;

    TArray<FMassEntityHandle> SelHandles;
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        const FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (H.bAlive && Fac.bSelected)
        {
            Cmd.UnitIds.Add(EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle).DeterministicId);
            SelHandles.Add(Handle);
        }
    }

    if (Cmd.UnitIds.IsEmpty()) return;

    if (bLineFormation && SelHandles.Num() > 1)
    {
        for (int32 i = 0; i < SelHandles.Num(); ++i)
        {
            const float Alpha = static_cast<float>(i) / static_cast<float>(SelHandles.Num() - 1);
            const FVector Pt = FMath::Lerp(LineStart, LineEnd, Alpha);
            FWW3LockstepCommand LineCmd;
            LineCmd.PlayerId = 0;
            LineCmd.OrderType = OrderType;
            LineCmd.TargetFixedPos = FWW3FixedVec2::FromWorld(Pt);
            LineCmd.UnitIds.Add(EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(SelHandles[i]).DeterministicId);
            Lockstep->EnqueueCommand(LineCmd);
        }
        return;
    }

    Lockstep->EnqueueCommand(Cmd);
}

void UWW3MassBattleSubsystem::OrderSelectedDigIn()
{
    IssueOrderToSelected(EWW3MassOrderType::Dugout, FVector::ZeroVector);
}

void UWW3MassBattleSubsystem::StopSelectedUnits()
{
    IssueOrderToSelected(EWW3MassOrderType::Idle, FVector::ZeroVector);
}

void UWW3MassBattleSubsystem::ConsumeCombatEvents(TArray<FWW3MassCombatEvent>& OutEvents)
{
    OutEvents = MoveTemp(CombatEvents);
    CombatEvents.Reset();
}

void UWW3MassBattleSubsystem::StampFriendlyVisionToFoW(int32 PlayerTeam) const
{
    UWorld* World = GetWorld();
    if (!World) return;
    UWW3FogOfWarSubsystem* FoW = World->GetSubsystem<UWW3FogOfWarSubsystem>();
    const UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!FoW || !MassSys) return;
    const FMassEntityManager& EM = MassSys->GetEntityManager();

    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        const FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        if (!H.bAlive || Fac.TeamId != PlayerTeam) continue;
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        const FWW3UnitIdentityFragment& Id = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
        const float SightUU = (Id.UnitClass == EWW3MassUnitClass::Aircraft) ? 5500.f : (Id.UnitClass == EWW3MassUnitClass::Infantry ? 2800.f : 3600.f);
        FoW->StampVision(Xf.WorldPos, SightUU);
    }
}

void UWW3MassBattleSubsystem::GatherRenderSnapshots(TArray<FUnitSummary>& OutUnits) const
{
    OutUnits.Reset();
    UWorld* World = GetWorld();
    if (!World) return;
    const UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;
    const FMassEntityManager& EM = MassSys->GetEntityManager();

    OutUnits.Reserve(UnitHandles.Num());
    for (const FMassEntityHandle& Handle : UnitHandles)
    {
        const FWW3HealthFragment& H = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
        if (!H.bAlive) continue;
        const FWW3UnitIdentityFragment& Id = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
        const FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
        const FWW3CombatFragment& C = EM.GetFragmentDataChecked<FWW3CombatFragment>(Handle);
        const FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
        const FWW3MoraleFragment& M = EM.GetFragmentDataChecked<FWW3MoraleFragment>(Handle);

        FUnitSummary S;
        S.DeterministicId = Id.DeterministicId;
        S.TeamId = Fac.TeamId;
        S.WorldPos = Xf.WorldPos;
        S.HP = H.HP;
        S.MaxHP = H.MaxHP;
        S.Morale01 = M.Morale01;
        S.Suppression01 = M.Suppression01;
        S.Ammo = C.Ammo;
        S.MaxAmmo = C.MaxAmmo;
        S.UnitClass = Id.UnitClass;
        S.bSelected = Fac.bSelected != 0;
        S.bInDugout = Fac.bInDugout != 0;
        S.bInSupply = Fac.bInSupplyArea != 0;
        OutUnits.Add(S);
    }
}
