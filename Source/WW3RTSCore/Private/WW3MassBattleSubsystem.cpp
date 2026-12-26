#include "WW3MassBattleSubsystem.h"
#include "WW3CommandRouterSubsystem.h"
#include "WW3LockstepSubsystem.h"
#include "WW3MoraleSubsystem.h"
#include "WW3TerritorySubsystem.h"
#include "WW3FogOfWarSubsystem.h"
#include "WW3PathfindingSubsystem.h"
#include "WW3PhysicsSubsystem.h"
#include "WW3SimMath.h"
#include "WW3ScaleTable.h"
#include "WW3CombatRules.h"
#include "WW3FactionVisualRegistry.h"
#include "WW3RTSCoreModule.h"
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
    template <typename TAsset>
    static TAsset* ProbePackageAsset(const FString& PkgPath)
    {
        if (!FPackageName::IsValidLongPackageName(PkgPath))
        {
            return nullptr;
        }
        const FString ShortName = FPackageName::GetShortName(PkgPath);
        if (UPackage* LoadedPkg = FindPackage(nullptr, *PkgPath))
        {
            if (TAsset* Existing = FindObject<TAsset>(LoadedPkg, *ShortName))
            {
                return Existing;
            }
        }
        if (FPackageName::DoesPackageExist(PkgPath))
        {
            const FString ObjPath = PkgPath + TEXT(".") + ShortName;
            return LoadObject<TAsset>(nullptr, *ObjPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
        }
        return nullptr;
    }

    static UStaticMesh* LoadSoldierVATMeshAsset()
    {
        const FString PrimaryPath = FWW3FactionVisualRegistry::GetMassSoldierVATMeshPath();
        const FString ShortName = FPackageName::GetShortName(PrimaryPath);
        const FString DirPath = FPackageName::GetLongPackagePath(PrimaryPath);
        const FString Candidates[] = {
            PrimaryPath,
            DirPath + TEXT("/StaticMeshes/") + ShortName,
            PrimaryPath + TEXT("/StaticMeshes/") + ShortName,
            TEXT("/Game/StaticMeshes/SM_WW3_MassSoldier_VAT")
        };
        for (const FString& PkgPath : Candidates)
        {
            if (UStaticMesh* M = ProbePackageAsset<UStaticMesh>(PkgPath))
            {
                return M;
            }
        }
        return nullptr;
    }

    static UMaterialInterface* LoadSoldierVATMaterialAsset()
    {
        return ProbePackageAsset<UMaterialInterface>(FWW3FactionVisualRegistry::GetMassSoldierVATMaterialPath());
    }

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
            FString::Printf(TEXT("/Game/Assets/Soldiers/StaticMeshes/%s"), *BaseAsset)
        };
        for (const FString& PkgPath : Candidates)
        {
            if (UStaticMesh* M = ProbePackageAsset<UStaticMesh>(PkgPath))
            {
                return M;
            }
        }
        return nullptr;
    }

    static UStaticMesh* ProbeTurretStaticMesh(const UStaticMesh* HullMesh)
    {
        if (!HullMesh) return nullptr;
        const FString MeshName = HullMesh->GetName();
        if (MeshName.IsEmpty()) return nullptr;
        const FString TurretBase = MeshName + TEXT("_turret");
        const FString Candidates[] = {
            FString::Printf(TEXT("/Game/Assets/Turrets/%s"), *TurretBase),
            FString::Printf(TEXT("/Game/Assets/Turrets/%s/StaticMeshes/%s"), *TurretBase, *TurretBase),
            FString::Printf(TEXT("/Game/Assets/Turrets/StaticMeshes/%s"), *TurretBase)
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

    static EWW3MoraleDoctrine ResolveFactionDoctrine(FName FactionKey)
    {
        const FString FK = FactionKey.ToString().ToUpper();
        if (FK == TEXT("IR") || FK == TEXT("RS") || FK == TEXT("DW") || FK == TEXT("RV") || FK == TEXT("KP") || FK == TEXT("OB"))
            return EWW3MoraleDoctrine::Zealous;
        if (FK == TEXT("SA") || FK == TEXT("AE") || FK == TEXT("IL"))
            return EWW3MoraleDoctrine::FirepowerReliant;
        if (FK == TEXT("IN") || FK == TEXT("UA") || FK == TEXT("TR"))
            return EWW3MoraleDoctrine::HomeDefenders;
        return EWW3MoraleDoctrine::Professional;
    }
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
    LocalPlayerTeam = 0;

    // Default map bounds (-21000..+21000 UU -> -210000..+210000 mm; SpatialHash covers -24000..+24000)
    MapBounds.MinXmm = -static_cast<int64>(MapHalfExtentUU) * FWW3FixedVec2::MmPerUU;
    MapBounds.MaxXmm =  static_cast<int64>(MapHalfExtentUU) * FWW3FixedVec2::MmPerUU;
    MapBounds.MinYmm = -static_cast<int64>(MapHalfExtentUU) * FWW3FixedVec2::MmPerUU;
    MapBounds.MaxYmm =  static_cast<int64>(MapHalfExtentUU) * FWW3FixedVec2::MmPerUU;
    SpatialGrid.ConfigureBounds(-24000.f, 24000.f, -24000.f, 24000.f);

    // Preallocate zero-churn member scratch buffers
    SpatialProxies.Reserve(1200);
    ScratchPendingDamage.Reserve(512);
    ScratchDeadHandles.Reserve(128);
    ScratchDeadDetIds.Reserve(128);
    ScratchKillNotifications.Reserve(128);
    ScratchVisualCandidates.Reserve(1200);
    ScratchSelectedRings.Reserve(512);
    ScratchSelectedRingCustomData.Reserve(512 * 4);
    ScratchDugoutTransforms.Reserve(256);
    ScratchExtraTransforms.Reserve(256);
    ScratchChecksumEntries.Reserve(1200);
    ScratchTurretYawByDetId.Reserve(512);
    ScratchVATPackedByDetId.Reserve(1200);
    SimTimeSeconds = 0.0;
    VisualSubstepSeconds = 0.0;

    // Preload GPU VAT soldier mesh & material assets (GC-rooted UPROPERTY(Transient))
    SoldierVATMesh = LoadSoldierVATMeshAsset();
    SoldierVATMaterial = LoadSoldierVATMaterialAsset();
}

void UWW3MassBattleSubsystem::Deinitialize()
{
    SimPipeline.ResetQueries();
    ExternalDamageQuery.Clear();
    VATStateQuery.Clear();
    UnitHandles.Reset();
    SpatialProxies.Reset();
    DeterministicIdToIndex.Reset();
    ExternalStructureTargets.Reset();
    PendingExternalDamage.Reset();
    ScratchTurretYawByDetId.Reset();
    ScratchVATPackedByDetId.Reset();
    ScratchCommands.Reset();
    ScratchCommandLookup.Reset();
    ScratchPendingDamage.Reset();
    ScratchVictimDamageRanges.Reset();
    ScratchAttackerKills.Reset();
    ScratchDeadHandles.Reset();
    ScratchDeadDetIds.Reset();
    ScratchKillNotifications.Reset();
    ScratchVisualCandidates.Reset();
    ScratchSelectedRings.Reset();
    ScratchSelectedRingCustomData.Reset();
    ScratchDugoutTransforms.Reset();
    ScratchExtraTransforms.Reset();
    ScratchChecksumEntries.Reset();
    CombatEvents.Reset();
    OnEntityKilled.Clear();
    OnTownStateChanged.Clear();
    OnSelectionChanged.Clear();
    OnCombatAlert.Clear();
    bArchetypeReady = false;
    RenderHostActor = nullptr;
    SoldierVATMaterial = nullptr;
    SoldierVATMesh = nullptr;
    SimTimeSeconds = 0.0;
    VisualSubstepSeconds = 0.0;
    VisualArchetypes.Reset();
    Super::Deinitialize();
}

void UWW3MassBattleSubsystem::ConfigureMapBounds(const FWW3MapBounds& InBounds)
{
    MapBounds = InBounds;
    const FVector2D MinU = MapBounds.MinUU();
    const FVector2D MaxU = MapBounds.MaxUU();
    SpatialGrid.ConfigureBounds(MinU.X, MaxU.X, MinU.Y, MaxU.Y);
}

void UWW3MassBattleSubsystem::EnsureArchetypeAndRenderHost()
{
    UWorld* World = GetWorld();
    if (!World) return;

    if (!bArchetypeReady || !SimPipeline.IsInitialized())
    {
        if (UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>())
        {
            FMassEntityManager& EM = MassSys->GetMutableEntityManager();
            if (!bArchetypeReady)
            {
                const TArray<const UScriptStruct*> Composition = {
                    FWW3UnitIdentityFragment::StaticStruct(),
                    FWW3TransformFragment::StaticStruct(),
                    FWW3HealthFragment::StaticStruct(),
                    FWW3CombatFragment::StaticStruct(),
                    FWW3FactionFragment::StaticStruct(),
                    FWW3MoraleFragment::StaticStruct(),
                    FWW3OrderFragment::StaticStruct(),
                    FWW3OrderQueueFragment::StaticStruct(),
                    FWW3RenderLODFragment::StaticStruct(),
                    FWW3UnitTag::StaticStruct()
                };
                UnitArchetype = EM.CreateArchetype(Composition);
                bArchetypeReady = UnitArchetype.IsValid();
            }
            if (!SimPipeline.IsInitialized())
            {
                SimPipeline.InitializeQueries(EM);
                const TSharedRef<FMassEntityManager> SharedEM = EM.AsShared();
                ExternalDamageQuery.Clear();
                ExternalDamageQuery.Initialize(SharedEM);
                ExternalDamageQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
                ExternalDamageQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
                ExternalDamageQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadWrite);
                ExternalDamageQuery.AddRequirement<FWW3MoraleFragment>(EMassFragmentAccess::ReadWrite);
                ExternalDamageQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadWrite);
                ExternalDamageQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
                ExternalDamageQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);

                VATStateQuery.Clear();
                VATStateQuery.Initialize(SharedEM);
                VATStateQuery.AddRequirement<FWW3UnitIdentityFragment>(EMassFragmentAccess::ReadOnly);
                VATStateQuery.AddRequirement<FWW3TransformFragment>(EMassFragmentAccess::ReadOnly);
                VATStateQuery.AddRequirement<FWW3HealthFragment>(EMassFragmentAccess::ReadOnly);
                VATStateQuery.AddRequirement<FWW3CombatFragment>(EMassFragmentAccess::ReadOnly);
                VATStateQuery.AddRequirement<FWW3FactionFragment>(EMassFragmentAccess::ReadOnly);
                VATStateQuery.AddRequirement<FWW3RenderLODFragment>(EMassFragmentAccess::ReadWrite);
                VATStateQuery.AddTagRequirement<FWW3UnitTag>(EMassFragmentPresence::All);
                VATStateQuery.AddTagRequirement<FWW3DeadTag>(EMassFragmentPresence::None);
            }
        }
    }

    if (bHeadlessBenchmarkMode) return;

    if (!SoldierVATMesh)
    {
        SoldierVATMesh = LoadSoldierVATMeshAsset();
    }
    if (!SoldierVATMaterial)
    {
        SoldierVATMaterial = LoadSoldierVATMaterialAsset();
    }
    if (!FallbackInfantryMesh)
    {
        FallbackInfantryMesh = SoldierVATMesh;
        if (!FallbackInfantryMesh)
        {
            FallbackInfantryMesh = ProbePackageAsset<UStaticMesh>(
                FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(EWW3InfantryRole::Rifleman));
        }
        if (!FallbackInfantryMesh) FallbackInfantryMesh = ProbeMassSoldierIdleMesh(TEXT("sol_m"));
        if (!FallbackInfantryMesh) FallbackInfantryMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    }
    if (!FallbackVehicleMesh)
    {
        FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_humvee/m_humvee/StaticMeshes/m_humvee.m_humvee"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/technical/technical/StaticMeshes/technical.technical"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = ProbePackageAsset<UStaticMesh>(TEXT("/Game/Assets/Units/SM_WW3_Unit_Technical"));
        if (!FallbackVehicleMesh) FallbackVehicleMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    }
    if (!FallbackTankMesh)
    {
        FallbackTankMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/m_t72/m_t72/StaticMeshes/m_t72.m_t72"));
        if (!FallbackTankMesh) FallbackTankMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Assets/BakedModels/tank/tank/StaticMeshes/tank.tank"));
        if (!FallbackTankMesh) FallbackTankMesh = ProbePackageAsset<UStaticMesh>(TEXT("/Game/Assets/Units/SM_WW3_Unit_HeavyMBT"));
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
                ScratchDeadHandles.Reset();
                for (const FMassEntityHandle& Handle : UnitHandles)
                {
                    if (EM.IsEntityValid(Handle))
                    {
                        ScratchDeadHandles.Add(Handle);
                    }
                }
                if (!ScratchDeadHandles.IsEmpty())
                {
                    EM.BatchDestroyEntities(TConstArrayView<FMassEntityHandle>(ScratchDeadHandles));
                    ScratchDeadHandles.Reset();
                }
            }
        }
    }

    UnitHandles.Reset();
    SpatialProxies.Reset();
    DeterministicIdToIndex.Reset();
    PendingExternalDamage.Reset();
    ScratchTurretYawByDetId.Reset();
    ScratchVATPackedByDetId.Reset();
    CombatEvents.Reset();
    NextDeterministicId = 1;
    AliveTeam0 = 0;
    AliveTeam1 = 0;
    SelectedCount = 0;
    LastLOD0Count = 0;
    LastLOD1Count = 0;
    LastLOD2Count = 0;
    SimTickMsAccum = 0.0;
    SimTimeSeconds = 0.0;
    VisualSubstepSeconds = 0.0;
    SimTickSamples = 0;

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        if (Vis.ISM_LOD0) Vis.ISM_LOD0->ClearInstances();
        if (Vis.ISM_LOD1) Vis.ISM_LOD1->ClearInstances();
        if (Vis.ISM_LOD2) Vis.ISM_LOD2->ClearInstances();
        if (Vis.TurretISM) Vis.TurretISM->ClearInstances();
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
        if (SoldierVATMesh)
        {
            return SoldierVATMesh;
        }
        if (UStaticMesh* RoleMesh = ProbePackageAsset<UStaticMesh>(
                FWW3FactionVisualRegistry::ResolveInfantryRoleMeshPath(EWW3InfantryRole::Rifleman)))
        {
            return RoleMesh;
        }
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

    float TargetDimCm = FWW3ScaleTable::InfantryHeightCm;
    bool bScaleByHeight = false;
    Vis.ZOffset = 0.f;
    Vis.MeshYawOffsetDeg = (UnitClass == EWW3MassUnitClass::Infantry) ? -90.f : 0.f;
    switch (UnitClass)
    {
    case EWW3MassUnitClass::Infantry:     TargetDimCm = FWW3ScaleTable::InfantryHeightCm; bScaleByHeight = true; break;
    case EWW3MassUnitClass::LightVehicle: TargetDimCm = FWW3ScaleTable::LightVehicleLengthCm; break;
    case EWW3MassUnitClass::HeavyArmor:   TargetDimCm = FWW3ScaleTable::MBTLengthCm; break;
    case EWW3MassUnitClass::Artillery:    TargetDimCm = FWW3ScaleTable::IFVAndArtyLengthCm; break;
    case EWW3MassUnitClass::Aircraft:
    {
        const FString UK = UnitKey.ToString().ToLower();
        const bool bIsJet = UK.Contains(TEXT("jet")) || UK.Contains(TEXT("fighter")) || UK.Contains(TEXT("bomber")) || UK.Contains(TEXT("f16")) || UK.Contains(TEXT("f35")) || UK.Contains(TEXT("su"));
        TargetDimCm = bIsJet ? FWW3ScaleTable::FighterJetLengthCm : FWW3ScaleTable::HelicopterLengthCm;
        break;
    }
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
            const float Ref = bScaleByHeight ? FMath::Max<float>(static_cast<float>(Sz.Z), 1.f) : FMath::Max3<float>(static_cast<float>(Sz.X), static_cast<float>(Sz.Y), 1.f);
            Vis.VisualScale = FMath::Clamp(TargetDimCm / Ref, 0.0005f, 500.f);
            if (UnitClass != EWW3MassUnitClass::Infantry && Sz.Y > Sz.X * 1.18f)
            {
                Vis.MeshYawOffsetDeg = -90.f;
            }
            if (UnitClass != EWW3MassUnitClass::Aircraft)
            {
                Vis.ZOffset = -static_cast<float>(B.Min.Z) * Vis.VisualScale;
            }
        }

        const FLinearColor FactionStripeCol = (TeamId == 0)
            ? FLinearColor(0.14f, 0.42f, 0.22f, 1.f)
            : FLinearColor(0.46f, 0.14f, 0.12f, 1.f);
        const FLinearColor BlocAccentCol = FWW3FactionVisualRegistry::GetBlocAccentColor(
            FWW3FactionVisualRegistry::ResolveBloc(FactionKey));
        const FLinearColor InfantryVATCol = FMath::Lerp(BlocAccentCol, FactionStripeCol, 0.35f);

        // UE 5.8 ForcedLodModel is 1-indexed (0 = auto, 1 = force LOD0, 2 = force LOD1, 3 = force LOD2)
        auto MakeISM = [&](UStaticMesh* MeshAsset, const FString& CompName, bool bCastShadows, int32 ForcedLodOneBased) -> UInstancedStaticMeshComponent*
        {
            UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(RenderHostActor, *CompName);
            ISM->SetupAttachment(RenderHostActor->GetRootComponent());
            ISM->SetStaticMesh(MeshAsset);
            ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            ISM->SetCastShadow(bCastShadows);
            ISM->SetCanEverAffectNavigation(false);
            ISM->bDisableCollision = true;
            ISM->NumCustomDataFloats = 4; // [0]=TeamId, [1]=AnimPhase/VAT, [2]=MuzzleFlash, [3]=HP01
            const int32 SafeForcedLod = MeshAsset
                ? FMath::Clamp(ForcedLodOneBased, 0, FMath::Max(0, MeshAsset->GetNumLODs()))
                : 0;
            ISM->SetForcedLodModel(SafeForcedLod);
            if (MeshAsset)
            {
                bool bAppliedVATSlot0 = false;
                if (UnitClass == EWW3MassUnitClass::Infantry && SoldierVATMaterial != nullptr)
                {
                    if (UMaterialInstanceDynamic* VATMID = UMaterialInstanceDynamic::Create(SoldierVATMaterial, RenderHostActor))
                    {
                        VATMID->SetVectorParameterValue(TEXT("FactionColor"), InfantryVATCol);
                        VATMID->SetScalarParameterValue(TEXT("FactionTintStrength"), 0.25f);
                        ISM->SetMaterial(0, VATMID);
                        bAppliedVATSlot0 = true;
                    }
                }

                const int32 NumM = ISM->GetNumMaterials();
                for (int32 mi = bAppliedVATSlot0 ? 1 : 0; mi < NumM; ++mi)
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

        Vis.PendingLOD0.Reserve(MaxLOD0Instances);
        Vis.PendingLOD1.Reserve(512);
        Vis.PendingLOD2.Reserve(512);
        Vis.PendingCustomDataLOD0.Reserve(MaxLOD0Instances * 4);
        Vis.PendingCustomDataLOD1.Reserve(512 * 4);
        Vis.PendingCustomDataLOD2.Reserve(512 * 4);

        const int32 Idx = VisualArchetypes.Num();
        Vis.ISM_LOD0 = MakeISM(RealMesh, FString::Printf(TEXT("MassISM_LOD0_%d"), Idx), true, 1);
        Vis.ISM_LOD1 = MakeISM(RealMesh, FString::Printf(TEXT("MassISM_LOD1_%d"), Idx), true, 2);
        Vis.ISM_LOD2 = MakeISM(RealMesh, FString::Printf(TEXT("MassISM_LOD2_%d"), Idx), false, 3);

        // Paired Turret ISM (P1-GPY-02) for armored & artillery archetypes (graceful null fallback)
        if ((UnitClass == EWW3MassUnitClass::HeavyArmor || UnitClass == EWW3MassUnitClass::Artillery) && RealMesh)
        {
            Vis.TurretMesh = ProbeTurretStaticMesh(RealMesh);
            if (Vis.TurretMesh)
            {
                const FBox TB = Vis.TurretMesh->GetBounds().GetBox();
                const FVector TSz = TB.GetSize();
                Vis.TurretYawOffsetDeg = (TSz.Y > TSz.X * 1.18f) ? -90.f : Vis.MeshYawOffsetDeg;
                Vis.TurretZOffset = Vis.ZOffset;
                Vis.PendingTurretTransforms.Reserve(256);
                Vis.PendingTurretCustomData.Reserve(256 * 4);
                Vis.TurretISM = MakeISM(Vis.TurretMesh, FString::Printf(TEXT("MassTurretISM_%d"), Idx), true, 0);
            }
        }
    }

    const int32 NewIdx = VisualArchetypes.Add(MoveTemp(Vis));
    return static_cast<uint8>(FMath::Clamp(NewIdx, 0, 255));
}

void UWW3MassBattleSubsystem::InitializeUnitFragments(FMassEntityManager& EM, const FMassEntityHandle Handle, const FUnitSpawnSpec& Spec, uint32 DetId, uint8 VisIdx)
{
    UWorld* World = GetWorld();

    FWW3UnitIdentityFragment& IdFrag = EM.GetFragmentDataChecked<FWW3UnitIdentityFragment>(Handle);
    IdFrag.DeterministicId = DetId;
    IdFrag.FactionKey = Spec.FactionKey;
    IdFrag.UnitKey = Spec.UnitKey;
    IdFrag.UnitClass = Spec.UnitClass;
    IdFrag.MeshArchetypeIdx = VisIdx;
    IdFrag.CurrentLOD = 2;

    FWW3TransformFragment& Xf = EM.GetFragmentDataChecked<FWW3TransformFragment>(Handle);
    Xf.FixedPos = FWW3FixedVec2::FromWorld(Spec.WorldPos);
    Xf.VelocityMmPerSec = FWW3FixedVec2(0, 0);
    FVector SpawnWorldPos = Spec.WorldPos;
    if (Spec.UnitClass == EWW3MassUnitClass::Aircraft)
    {
        SpawnWorldPos.Z = 1040.f;
    }
    else if (World)
    {
        if (UWW3PathfindingSubsystem* PathSys = World->GetSubsystem<UWW3PathfindingSubsystem>(); PathSys && PathSys->IsGridBuilt())
        {
            SpawnWorldPos.Z = PathSys->SampleTerrainHeightZ(Spec.WorldPos, true);
        }
    }
    Xf.WorldPos = Xf.FixedPos.ToWorld(SpawnWorldPos.Z);
    Xf.Velocity = FVector2D::ZeroVector;
    Xf.Yaw4096 = WW3SimMath::DegreesToAngle4096(Spec.YawDeg);
    Xf.TurretYaw4096 = Xf.Yaw4096;
    Xf.YawDeg = WW3SimMath::Angle4096ToDegrees(Xf.Yaw4096);
    Xf.TurretYawDeg = Xf.YawDeg;
    Xf.MoveSpeedUU = Spec.MoveSpeedUU;
    Xf.MaxSpeedMmPerSec = FMath::RoundToInt(Spec.MoveSpeedUU * static_cast<float>(FWW3FixedVec2::MmPerUU));
    Xf.RadiusUU = (Spec.UnitClass == EWW3MassUnitClass::Infantry) ? 48.f : (Spec.UnitClass == EWW3MassUnitClass::HeavyArmor ? 145.f : 110.f);
    Xf.VisualScale = VisualArchetypes.IsValidIndex(VisIdx) ? VisualArchetypes[VisIdx].VisualScale : 1.f;
    Xf.AnimPhase = static_cast<float>(DetId % 31) * 0.21f;

    FWW3HealthFragment& Health = EM.GetFragmentDataChecked<FWW3HealthFragment>(Handle);
    Health.HP = Spec.MaxHP;
    Health.MaxHP = Spec.MaxHP;
    Health.ArmorClass = Spec.ArmorClass;
    Health.bAlive = 1;
    // Canonical directional armor values matching WW3CombatRules
    const bool bHeavy = (Spec.ArmorClass == 2 || Spec.UnitClass == EWW3MassUnitClass::HeavyArmor);
    Health.FrontArmorMult = WW3CombatRules::GetArmorArcMultiplier(EWW3ArmorArc::Front, bHeavy);
    Health.SideArmorMult  = WW3CombatRules::GetArmorArcMultiplier(EWW3ArmorArc::Side,  bHeavy);
    Health.RearArmorMult  = WW3CombatRules::GetArmorArcMultiplier(EWW3ArmorArc::Rear,  bHeavy);

    FWW3CombatFragment& Combat = EM.GetFragmentDataChecked<FWW3CombatFragment>(Handle);
    Combat.Damage = Spec.Damage;
    Combat.RangeUU = Spec.RangeUU;
    Combat.FireCooldownSec = Spec.FireCooldownSec;
    Combat.CooldownRemaining = static_cast<float>(DetId % 7) * 0.08f;
    Combat.SplashRadiusUU = Spec.SplashRadiusUU;
    Combat.Ammo = Spec.MaxAmmo;
    Combat.MaxAmmo = Spec.MaxAmmo;
    Combat.WeaponClass = Spec.WeaponClass;
    Combat.TargetDeterministicId = 0;
    Combat.NextTargetScanTick = DetId & 3u;
    Combat.MuzzleFlashTimer = 0.f;

    FWW3FactionFragment& Fac = EM.GetFragmentDataChecked<FWW3FactionFragment>(Handle);
    Fac.TeamId = Spec.TeamId;
    Fac.MoraleDoctrine = ResolveFactionDoctrine(Spec.FactionKey);
    Fac.bInSupplyArea = 1;
    Fac.bSelected = 0;
    Fac.bInDugout = 0;
    Fac.CoverLevel = 0;

    FWW3MoraleFragment& Morale = EM.GetFragmentDataChecked<FWW3MoraleFragment>(Handle);
    Morale.Morale01 = 1.0f;
    Morale.Suppression01 = 0.0f;
    Morale.FervorDamageBonus = 0.0f;
    Morale.bRouting = 0;
    Morale.VeterancyRank = 0;
    Morale.Kills = 0;

    FWW3OrderFragment& Order = EM.GetFragmentDataChecked<FWW3OrderFragment>(Handle);
    Order.OrderType = EWW3MassOrderType::AttackMove;
    float TargetLaneY = Spec.WorldPos.Y * 0.65f;
    if (Spec.UnitClass != EWW3MassUnitClass::Aircraft)
    {
        if (Spec.WorldPos.Y > 2400.f)       TargetLaneY =  4800.f + FMath::Clamp((Spec.WorldPos.Y - 4800.f) * 0.12f, -260.f, 260.f);
        else if (Spec.WorldPos.Y < -2400.f) TargetLaneY = -4800.f + FMath::Clamp((Spec.WorldPos.Y + 4800.f) * 0.12f, -260.f, 260.f);
        else                                TargetLaneY = FMath::Clamp(Spec.WorldPos.Y * 0.12f, -260.f, 260.f);
    }
    Order.GoalWorldPos = FVector(Spec.TeamId == 0 ? 11000.f : -11000.f, TargetLaneY, 0.f);
    Order.GoalFixedPos = FWW3FixedVec2::FromWorld(Order.GoalWorldPos);
    Order.TargetDeterministicId = 0;
    Order.bGoalReached = 0;

    FWW3OrderQueueFragment& OrderQueue = EM.GetFragmentDataChecked<FWW3OrderQueueFragment>(Handle);
    OrderQueue.Clear();

    FWW3RenderLODFragment& RenderLOD = EM.GetFragmentDataChecked<FWW3RenderLODFragment>(Handle);
    RenderLOD.CustomData[0] = static_cast<float>(Spec.TeamId);
    RenderLOD.CustomData[1] = FWW3FactionVisualRegistry::PackVATStatePhase(0, static_cast<float>(DetId % 31u) * 0.032f);
    RenderLOD.CustomData[2] = 0.f;
    RenderLOD.CustomData[3] = 1.f;
    RenderLOD.bVisibleToLocalTeam = 1;
    RenderLOD.ResolvedLOD = 2;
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

    FUnitSpawnSpec Spec;
    Spec.TeamId = TeamId;
    Spec.FactionKey = FactionKey;
    Spec.UnitKey = UnitKey;
    Spec.UnitClass = UnitClass;
    Spec.WorldPos = WorldPos;
    Spec.YawDeg = YawDeg;
    Spec.MaxHP = MaxHP;
    Spec.Damage = Damage;
    Spec.RangeUU = RangeUU;
    Spec.MoveSpeedUU = MoveSpeedUU;
    Spec.FireCooldownSec = FireCooldownSec;
    Spec.MaxAmmo = MaxAmmo;
    Spec.WeaponClass = WeaponClass;
    Spec.ArmorClass = ArmorClass;
    Spec.SplashRadiusUU = SplashRadiusUU;

    const FMassEntityHandle Handle = Created[0];
    const uint32 DetId = NextDeterministicId++;
    const uint8 VisIdx = ResolveOrCreateVisualArchetype(TeamId, FactionKey, UnitKey, UnitClass);
    InitializeUnitFragments(EM, Handle, Spec, DetId, VisIdx);

    UnitHandles.Add(Handle);
    if (TeamId == 0) ++AliveTeam0; else ++AliveTeam1;
    return DetId;
}

void UWW3MassBattleSubsystem::SpawnArmyFormation(int32 TeamId, FName FactionKey, int32 UnitCount)
{
    EnsureArchetypeAndRenderHost();
    UWorld* World = GetWorld();
    if (!World || !bArchetypeReady) return;

    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!MassSys) return;

    const int32 ClampedCount = FMath::Clamp(UnitCount, 1, 600);
    const float BaseX = (TeamId == 0) ? -7400.f : 7400.f;
    const float FaceYaw = (TeamId == 0) ? 0.f : 180.f;
    const float DirSign = (TeamId == 0) ? 1.f : -1.f;

    const int32 NumInf  = FMath::RoundToInt(ClampedCount * 0.60f);
    const int32 NumIFV  = FMath::RoundToInt(ClampedCount * 0.18f);
    const int32 NumTank = FMath::RoundToInt(ClampedCount * 0.12f);
    const int32 NumArty = FMath::RoundToInt(ClampedCount * 0.06f);
    const int32 NumAir  = FMath::Max(0, ClampedCount - NumInf - NumIFV - NumTank - NumArty);

    TArray<FUnitSpawnSpec> Specs;
    Specs.Reserve(ClampedCount);

    auto AppendLine = [&](int32 Count, EWW3MassUnitClass Cls, FName Key, float LineOffsetX, float RowSpacing, float ColSpacing,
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

            FUnitSpawnSpec S;
            S.TeamId = TeamId;
            S.FactionKey = FactionKey;
            S.UnitKey = Key;
            S.UnitClass = Cls;
            S.WorldPos = FVector(X, Y, Z);
            S.YawDeg = FaceYaw;
            S.MaxHP = HP;
            S.Damage = Dmg;
            S.RangeUU = Range;
            S.MoveSpeedUU = Speed;
            S.FireCooldownSec = CD;
            S.MaxAmmo = Ammo;
            S.WeaponClass = WepCls;
            S.ArmorClass = ArmCls;
            S.SplashRadiusUU = Splash;
            Specs.Add(S);
        }
    };

    AppendLine(NumInf,  EWW3MassUnitClass::Infantry,     TEXT("rifle"), 2200.f, 260.f, 240.f, 150.f,  18.f, 2200.f, 440.f, 0.85f, 18, 0, 0,   0.f);
    AppendLine(NumIFV,  EWW3MassUnitClass::LightVehicle, TEXT("ifv"),   1100.f, 420.f, 380.f, 380.f,  34.f, 2900.f, 650.f, 1.05f, 20, 1, 1,  90.f);
    AppendLine(NumTank, EWW3MassUnitClass::HeavyArmor,   TEXT("mbt"),    400.f, 520.f, 460.f, 820.f,  92.f, 3600.f, 520.f, 2.20f, 16, 2, 2, 160.f);
    AppendLine(NumArty, EWW3MassUnitClass::Artillery,    TEXT("mlrs"), -1200.f, 620.f, 520.f, 340.f, 115.f, 6800.f, 390.f, 4.20f, 10, 3, 1, 420.f);
    AppendLine(NumAir,  EWW3MassUnitClass::Aircraft,     TEXT("heli"), -2000.f, 760.f, 520.f, 440.f,  58.f, 4200.f, 920.f, 1.30f, 16, 2, 3, 180.f);

    if (Specs.IsEmpty()) return;

    // Resolve all 5 class visual archetypes once before entity creation
    const uint8 VisByClass[5] = {
        ResolveOrCreateVisualArchetype(TeamId, FactionKey, TEXT("rifle"), EWW3MassUnitClass::Infantry),
        ResolveOrCreateVisualArchetype(TeamId, FactionKey, TEXT("ifv"),   EWW3MassUnitClass::LightVehicle),
        ResolveOrCreateVisualArchetype(TeamId, FactionKey, TEXT("mbt"),   EWW3MassUnitClass::HeavyArmor),
        ResolveOrCreateVisualArchetype(TeamId, FactionKey, TEXT("mlrs"),  EWW3MassUnitClass::Artillery),
        ResolveOrCreateVisualArchetype(TeamId, FactionKey, TEXT("heli"),  EWW3MassUnitClass::Aircraft)
    };

    // Single-call BatchCreateEntities for the entire army formation!
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    TArray<FMassEntityHandle> Created;
    Created.Reserve(Specs.Num());
    EM.BatchCreateEntities(UnitArchetype, Specs.Num(), Created);

    const int32 CreatedNum = FMath::Min(Created.Num(), Specs.Num());
    UnitHandles.Reserve(UnitHandles.Num() + CreatedNum);
    for (int32 i = 0; i < CreatedNum; ++i)
    {
        const FUnitSpawnSpec& Spec = Specs[i];
        const uint32 DetId = NextDeterministicId++;
        const uint8 VisIdx = VisByClass[FMath::Clamp(static_cast<int32>(Spec.UnitClass), 0, 4)];
        InitializeUnitFragments(EM, Created[i], Spec, DetId, VisIdx);
        UnitHandles.Add(Created[i]);
        if (TeamId == 0) ++AliveTeam0; else ++AliveTeam1;
    }
}

void UWW3MassBattleSubsystem::SpawnCombinedArmsBattle(FName Team0Faction, FName Team1Faction, int32 UnitsPerSide, int64 DeterministicSeed)
{
    ClearAllUnits();
    EnsureArchetypeAndRenderHost();

    if (UWW3LockstepSubsystem* Lockstep = GetWorld() ? GetWorld()->GetSubsystem<UWW3LockstepSubsystem>() : nullptr)
    {
        Lockstep->ResetSession(DeterministicSeed);
    }

    SpawnArmyFormation(0, Team0Faction, UnitsPerSide);
    SpawnArmyFormation(1, Team1Faction, UnitsPerSide);
}

void UWW3MassBattleSubsystem::ExecuteDeterministicTick(float FixedDt)
{
    UWorld* World = GetWorld();
    if (!World || UnitHandles.IsEmpty()) return;

    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!MassSys || !Lockstep) return;

    EnsureArchetypeAndRenderHost();
    if (!SimPipeline.IsInitialized()) return;

    const double StartSec = FPlatformTime::Seconds();

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    UWW3PathfindingSubsystem* PathSys = World->GetSubsystem<UWW3PathfindingSubsystem>();
    UWW3MoraleSubsystem* MoraleSys = World->GetSubsystem<UWW3MoraleSubsystem>();
    UWW3TerritorySubsystem* TerritorySys = World->GetSubsystem<UWW3TerritorySubsystem>();
    UWW3FogOfWarSubsystem* FoW = World->GetSubsystem<UWW3FogOfWarSubsystem>();

    const uint32 TickNum = Lockstep->GetCurrentTick();

    FWW3MassSimContext SimCtx;
    SimCtx.World                    = World;
    SimCtx.EntityManager            = &EM;
    SimCtx.Lockstep                 = Lockstep;
    SimCtx.PathSys                  = PathSys;
    SimCtx.MoraleSys                = MoraleSys;
    SimCtx.TerritorySys             = TerritorySys;
    SimCtx.FoW                      = FoW;
    SimCtx.SpatialGrid              = &SpatialGrid;
    SimCtx.MapBounds                = &MapBounds;
    SimCtx.VisualArchetypes         = &VisualArchetypes;
    SimCtx.SpatialProxies           = &SpatialProxies;
    SimCtx.DeterministicIdToIndex   = &DeterministicIdToIndex;
    SimCtx.ScratchCommands          = &ScratchCommands;
    SimCtx.ScratchCommandLookup     = &ScratchCommandLookup;
    SimCtx.ScratchPendingDamage     = &ScratchPendingDamage;
    SimCtx.ScratchVictimDamageRanges= &ScratchVictimDamageRanges;
    SimCtx.ScratchAttackerKills     = &ScratchAttackerKills;
    SimCtx.ScratchDeadHandles       = &ScratchDeadHandles;
    SimCtx.ScratchDeadDetIds        = &ScratchDeadDetIds;
    SimCtx.ScratchKillNotifications = &ScratchKillNotifications;
    SimCtx.CombatEvents             = &CombatEvents;
    SimCtx.ScratchVisualCandidates  = &ScratchVisualCandidates;
    SimCtx.ScratchChecksumEntries   = &ScratchChecksumEntries;
    SimCtx.TickNum                  = TickNum;
    SimCtx.FixedDtMs                = FMath::Max(1, FMath::RoundToInt(FixedDt * 1000.f));
    SimCtx.FixedDt                  = FixedDt;
    SimCtx.LocalPlayerTeam          = LocalPlayerTeam;
    SimCtx.bHeadlessBenchmarkMode   = bHeadlessBenchmarkMode;
    SimCtx.AliveTeam0               = AliveTeam0;
    SimCtx.AliveTeam1               = AliveTeam1;

    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(FixedDt);

    // Phase 1: Command ingestion (chunked)
    SimPipeline.ExecuteChunkedCommandPhase(ExecCtx, SimCtx);

    // Phase 2: Spatial index rebuild in canonical DeterministicId order (chunked)
    SimPipeline.ExecuteChunkedSpatialIndexPhase(ExecCtx, SimCtx);

    // Phase 3: Staggered targeting & weapon firing — ReadOnly HP, full range, staged damage (chunked)
    SimPipeline.ExecuteChunkedTargetAndFirePhase(ExecCtx, SimCtx);

    // Phase 4: Canonical WW3CombatRules damage, morale, kill credit & deferred destruction (chunked)
    SimPipeline.ExecuteChunkedDamageMoraleAndDestroyPhase(ExecCtx, SimCtx);

    AliveTeam0 = SimCtx.AliveTeam0;
    AliveTeam1 = SimCtx.AliveTeam1;

    // Compact UnitHandles if dead entities were defer-destroyed this tick (zero stale handles)
    if (!ScratchDeadHandles.IsEmpty())
    {
        int32 WriteIdx = 0;
        for (int32 i = 0; i < UnitHandles.Num(); ++i)
        {
            if (EM.IsEntityValid(UnitHandles[i]))
            {
                UnitHandles[WriteIdx++] = UnitHandles[i];
            }
        }
        UnitHandles.SetNum(WriteIdx, EAllowShrinking::No);

        if (!bHeadlessBenchmarkMode)
        {
            if (UWW3CommandRouterSubsystem* CmdRouter = World->GetSubsystem<UWW3CommandRouterSubsystem>())
            {
                for (uint32 DeadId : ScratchDeadDetIds)
                {
                    CmdRouter->PruneDeadHandle(DeadId);
                }
            }
            if (OnEntityKilled.IsBound())
            {
                for (const FWW3KillNotification& KN : ScratchKillNotifications)
                {
                    OnEntityKilled.Broadcast(KN.VictimId, KN.KillerId, KN.VictimTeam);
                }
            }
        }
    }

    // Phase 5: Integer millimeter movement, <2500 UU LOS vs >=2500 UU macro flow field, separation & bridges (chunked)
    SimPipeline.ExecuteChunkedMovementPhase(ExecCtx, SimCtx);

    // Advance lockstep tick and publish authoritative checksum
    SimTimeSeconds += static_cast<double>(FixedDt);
    Lockstep->AdvanceTickCounter();
    const uint64 TickHash = SimPipeline.ExecuteChunkedChecksum(ExecCtx, SimCtx);
    Lockstep->SetLastChecksum(TickHash);
    Lockstep->OnLockstepChecksum.Broadcast(TickNum, TickHash);

    const double ElapsedMs = (FPlatformTime::Seconds() - StartSec) * 1000.0;
    LastSimTickMs = ElapsedMs;
    SimTickMsAccum += ElapsedMs;
    ++SimTickSamples;
    AvgSimTickMs = SimTickMsAccum / static_cast<double>(SimTickSamples);
}

void UWW3MassBattleSubsystem::UploadISMPersistent(UInstancedStaticMeshComponent* ISM, const TArray<FTransform>& Transforms, const TArray<float>* CustomDataFlat)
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
        ISM->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
    }
    else if (NewCount > CurCount)
    {
        if (CurCount > 0)
        {
            ISM->BatchUpdateInstancesTransforms(0, TArrayView<const FTransform>(Transforms.GetData(), CurCount), true, false, true);
        }
        ScratchExtraTransforms.Reset();
        ScratchExtraTransforms.Append(Transforms.GetData() + CurCount, NewCount - CurCount);
        ISM->AddInstances(ScratchExtraTransforms, false, true);
    }
    else
    {
        ISM->BatchUpdateInstancesTransforms(0, Transforms, true, false, true);
        for (int32 r = CurCount - 1; r >= NewCount; --r)
        {
            ISM->RemoveInstance(r);
        }
    }

    if (CustomDataFlat && ISM->NumCustomDataFloats >= 4 && CustomDataFlat->Num() >= NewCount * 4)
    {
        const float* DataPtr = CustomDataFlat->GetData();
        for (int32 k = 0; k < NewCount; ++k)
        {
            ISM->SetCustomData(k, TArrayView<const float>(DataPtr + k * 4, 4), false);
        }
    }

    ISM->MarkRenderStateDirty();
}

void UWW3MassBattleSubsystem::UpdateTiered3DVisuals(const FVector& CameraWorldPos)
{
    if (bHeadlessBenchmarkMode || !RenderHostActor) return;
    UWorld* World = GetWorld();
    if (!World) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys || !SimPipeline.IsInitialized()) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        Vis.PendingLOD0.Reset();
        Vis.PendingLOD1.Reset();
        Vis.PendingLOD2.Reset();
        Vis.PendingTurretTransforms.Reset();
        Vis.PendingCustomDataLOD0.Reset();
        Vis.PendingCustomDataLOD1.Reset();
        Vis.PendingCustomDataLOD2.Reset();
        Vis.PendingTurretCustomData.Reset();
    }

    ScratchTurretYawByDetId.Reset();
    ScratchSelectedRings.Reset();
    ScratchSelectedRingCustomData.Reset();
    ScratchDugoutTransforms.Reset();

    FWW3MassSimContext SimCtx;
    SimCtx.World                   = World;
    SimCtx.EntityManager           = &EM;
    SimCtx.FoW                     = World->GetSubsystem<UWW3FogOfWarSubsystem>();
    SimCtx.VisualArchetypes        = &VisualArchetypes;
    SimCtx.ScratchVisualCandidates = &ScratchVisualCandidates;
    SimCtx.LocalPlayerTeam         = LocalPlayerTeam;

    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);
    SimPipeline.ExecuteChunkedVisualSyncPhase(ExecCtx, SimCtx, CameraWorldPos);

    // Pack deterministic GPU VAT state+phase into PerInstanceCustomData[1] (zero per-frame heap/GC allocs)
    ScratchVATPackedByDetId.Reset();
    const float EffectiveSimTime = static_cast<float>(SimTimeSeconds + VisualSubstepSeconds);
    VATStateQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3CombatFragment>       Combats = ChunkCtx.GetFragmentView<FWW3CombatFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();
        TArrayView<FWW3RenderLODFragment>         RenderLODs = ChunkCtx.GetMutableFragmentView<FWW3RenderLODFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || !RenderLODs[i].bVisibleToLocalTeam) continue;

            const FWW3UnitIdentityFragment& IdFrag = Ids[i];
            const FWW3TransformFragment& Xf = Xfs[i];
            const FWW3CombatFragment& Combat = Combats[i];
            const FWW3FactionFragment& Fac = Facs[i];
            FWW3RenderLODFragment& RenderLOD = RenderLODs[i];

            const float MuzzleFlash01 = FMath::Clamp(Combat.MuzzleFlashTimer / 0.12f, 0.f, 1.f);
            const bool bInCover = (Fac.bInDugout != 0) || (Fac.CoverLevel > static_cast<uint8>(EWW3CoverLevel::None));
            const float SpeedSqUU = static_cast<float>(Xf.Velocity.SizeSquared());
            const bool bSprinting = (SpeedSqUU > (15.f * 15.f));
            const bool bRecentlyFired = (MuzzleFlash01 > 0.05f)
                || (Combat.TargetDeterministicId != 0 && Combat.CooldownRemaining > Combat.FireCooldownSec * 0.55f && !bSprinting);

            int32 AnimStateIdx = 0; // 0=Idle
            float SpeedFactor = 0.55f;
            if (bRecentlyFired || bInCover)
            {
                AnimStateIdx = 2; // 2=CrouchFire
                SpeedFactor = 1.6f;
            }
            else if (bSprinting)
            {
                AnimStateIdx = 1; // 1=Sprint
                SpeedFactor = FMath::Clamp(FMath::Sqrt(SpeedSqUU) / 260.f, 0.85f, 2.2f);
            }

            const float Phase01 = EffectiveSimTime * SpeedFactor + static_cast<float>(IdFrag.DeterministicId % 31u) * 0.032f;
            const float PackedVAT = FWW3FactionVisualRegistry::PackVATStatePhase(AnimStateIdx, Phase01);
            RenderLOD.CustomData[1] = PackedVAT;
            ScratchVATPackedByDetId.Add(IdFrag.DeterministicId, PackedVAT);
        }
    });

    // Closest-first sort so LOD0Budget ALWAYS prioritizes units closest to the camera!
    ScratchVisualCandidates.Sort([](const FWW3MassVisualCandidate& A, const FWW3MassVisualCandidate& B)
    {
        if (A.DistSqToCamera != B.DistSqToCamera) return A.DistSqToCamera < B.DistSqToCamera;
        return A.DeterministicId < B.DeterministicId;
    });

    int32 LOD0Budget = MaxLOD0Instances;
    LastLOD0Count = 0;
    LastLOD1Count = 0;
    LastLOD2Count = 0;
    SelectedCount = 0;

    for (FWW3MassVisualCandidate& Cand : ScratchVisualCandidates)
    {
        if (!VisualArchetypes.IsValidIndex(Cand.MeshArchetypeIdx)) continue;
        FWW3MassArchetypeVisual& Vis = VisualArchetypes[Cand.MeshArchetypeIdx];

        if (const float* PackedVAT = ScratchVATPackedByDetId.Find(Cand.DeterministicId))
        {
            Cand.CustomData[1] = *PackedVAT;
        }

        if (Cand.DistSqToCamera <= LOD0DistSqUU && LOD0Budget > 0)
        {
            Vis.PendingLOD0.Add(Cand.Transform);
            Vis.PendingCustomDataLOD0.Append(Cand.CustomData, 4);
            --LOD0Budget;
            ++LastLOD0Count;
        }
        else if (Cand.DistSqToCamera <= LOD1DistSqUU)
        {
            Vis.PendingLOD1.Add(Cand.Transform);
            Vis.PendingCustomDataLOD1.Append(Cand.CustomData, 4);
            ++LastLOD1Count;
        }
        else
        {
            Vis.PendingLOD2.Add(Cand.Transform);
            Vis.PendingCustomDataLOD2.Append(Cand.CustomData, 4);
            ++LastLOD2Count;
        }

        if (Vis.TurretISM)
        {
            const float* FoundTurretYaw = ScratchTurretYawByDetId.Find(Cand.DeterministicId);
            const float TurretYawDeg = FoundTurretYaw ? *FoundTurretYaw : Cand.YawDeg;
            const FQuat TurretOrient =
                FRotator(0.f, TurretYawDeg, 0.f).Quaternion() *
                FRotator(0.f, Vis.TurretYawOffsetDeg, 0.f).Quaternion();
            Vis.PendingTurretTransforms.Add(FTransform(
                TurretOrient,
                Cand.WorldPos + FVector(0.f, 0.f, Vis.TurretZOffset),
                Cand.Transform.GetScale3D()));
            Vis.PendingTurretCustomData.Append(Cand.CustomData, 4);
        }

        if (Cand.bSelected)
        {
            ++SelectedCount;
            const float RingScale = Cand.RadiusUU / 42.f;
            ScratchSelectedRings.Add(FTransform(FRotator::ZeroRotator, FVector(Cand.WorldPos.X, Cand.WorldPos.Y, Cand.WorldPos.Z + 6.f), FVector(RingScale, RingScale, 1.f)));
            ScratchSelectedRingCustomData.Append(Cand.CustomData, 4);
        }
        if (Cand.bInDugout)
        {
            ScratchDugoutTransforms.Add(FTransform(FRotator(0.f, Cand.YawDeg, 0.f), FVector(Cand.WorldPos.X, Cand.WorldPos.Y, Cand.WorldPos.Z + DugoutZOffset), FVector(DugoutVisualScale)));
        }
    }

    for (FWW3MassArchetypeVisual& Vis : VisualArchetypes)
    {
        UploadISMPersistent(Vis.ISM_LOD0, Vis.PendingLOD0, &Vis.PendingCustomDataLOD0);
        UploadISMPersistent(Vis.ISM_LOD1, Vis.PendingLOD1, &Vis.PendingCustomDataLOD1);
        UploadISMPersistent(Vis.ISM_LOD2, Vis.PendingLOD2, &Vis.PendingCustomDataLOD2);
        if (Vis.TurretISM)
        {
            UploadISMPersistent(Vis.TurretISM, Vis.PendingTurretTransforms, &Vis.PendingTurretCustomData);
        }
    }

    UploadISMPersistent(SelectionRingISM, ScratchSelectedRings, &ScratchSelectedRingCustomData);
    UploadISMPersistent(DugoutISM, ScratchDugoutTransforms, nullptr);
}

void UWW3MassBattleSubsystem::TickMassBattle(float FrameDeltaSeconds, const FVector& CameraWorldPos)
{
    UWorld* World = GetWorld();
    if (!World || UnitHandles.IsEmpty()) return;

    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!Lockstep) return;

    const int32 Steps = Lockstep->ConsumeFixedSteps(FrameDeltaSeconds);
    if (Steps > 0)
    {
        for (int32 s = 0; s < Steps; ++s)
        {
            ExecuteDeterministicTick(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
        }
        VisualSubstepSeconds = 0.0;
    }
    else
    {
        VisualSubstepSeconds = FMath::Min(
            VisualSubstepSeconds + static_cast<double>(FMath::Max(0.f, FrameDeltaSeconds)),
            UWW3LockstepSubsystem::FixedStepSec * 0.99);
    }

    UpdateTiered3DVisuals(CameraWorldPos);
}

uint64 UWW3MassBattleSubsystem::ComputeDeterministicChecksum() const
{
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized()) return 0;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    FWW3MassSimContext SimCtx;
    SimCtx.Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    SimCtx.ScratchChecksumEntries = &ScratchChecksumEntries;
    return SimPipeline.ExecuteChunkedChecksum(ExecCtx, SimCtx);
}

UWW3MassBattleSubsystem::FStressTestReport UWW3MassBattleSubsystem::Run500v500StressAndParityTest(int32 UnitsPerSide, int32 TicksToSimulate, int64 Seed)
{
    FStressTestReport Report;
    Report.TicksSimulated = TicksToSimulate;
    const bool bPrevHeadless = bHeadlessBenchmarkMode;
    bHeadlessBenchmarkMode = true;

    UWW3PathfindingSubsystem* PathSys = GetWorld() ? GetWorld()->GetSubsystem<UWW3PathfindingSubsystem>() : nullptr;
    const bool bPathActive = (PathSys != nullptr && PathSys->IsGridBuilt());
    Report.bPathfindingUsed = bPathActive;

    double MaxMs = 0.0;
    double SumMs = 0.0;

    // Run A (with PathSys ENABLED whenever a NavGrid exists; reset flow cache for deterministic parity)
    if (bPathActive)
    {
        PathSys->ResetFlowFieldCache();
    }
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
    Report.FlowCacheHitRate = bPathActive ? PathSys->GetFlowCacheHitRate() : 0.f;
    const uint64 FlowHitsA = bPathActive ? PathSys->GetFlowCacheHits() : 0ULL;
    const uint64 FlowMissesA = bPathActive ? PathSys->GetFlowCacheMisses() : 0ULL;
    const uint64 FlowDefA = bPathActive ? PathSys->GetFlowCacheBudgetDeferrals() : 0ULL;

    // Run B (identical seed + identical fresh flow cache -> must produce bit-identical 64-bit FNV-1a checksum)
    if (bPathActive)
    {
        PathSys->ResetFlowFieldCache();
    }
    SpawnCombinedArmsBattle(TEXT("IR"), TEXT("US"), UnitsPerSide, Seed);
    for (int32 t = 0; t < TicksToSimulate; ++t)
    {
        ExecuteDeterministicTick(static_cast<float>(UWW3LockstepSubsystem::FixedStepSec));
    }
    Report.ChecksumRunB = ComputeDeterministicChecksum();
    Report.bDeterministicMatch = (Report.ChecksumRunA == Report.ChecksumRunB && Report.ChecksumRunA != 0ULL);
    Report.bUnder4msBudget = (Report.AvgTickMs < 4.0);

    UE_LOG(LogWW3Core, Display,
        TEXT("WW3MassStress500: Units=%d Ticks=%d PathSys=%s FlowCacheHitRate=%.1f%% (Hits=%llu Misses=%llu Deferred=%llu) AvgTickMs=%.3f MaxTickMs=%.3f ChecksumA=%llu ChecksumB=%llu Match=%d Under4ms=%d"),
        Report.TotalUnitsSpawned, Report.TicksSimulated,
        bPathActive ? TEXT("ENABLED") : TEXT("NO_NAVGRID_FALLBACK"),
        Report.FlowCacheHitRate * 100.f,
        static_cast<unsigned long long>(FlowHitsA),
        static_cast<unsigned long long>(FlowMissesA),
        static_cast<unsigned long long>(FlowDefA),
        Report.AvgTickMs, Report.MaxTickMs,
        static_cast<unsigned long long>(Report.ChecksumRunA),
        static_cast<unsigned long long>(Report.ChecksumRunB),
        Report.bDeterministicMatch ? 1 : 0,
        Report.bUnder4msBudget ? 1 : 0);

    ClearAllUnits();
    bHeadlessBenchmarkMode = bPrevHeadless;
    return Report;
}

// ============================================================================
// Selection & Orders API (Chunked FMassEntityQuery)
// ============================================================================
void UWW3MassBattleSubsystem::ClearSelection()
{
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized()) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TArrayView<FWW3FactionFragment> Facs = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();
        for (int32 i = 0; i < Num; ++i)
        {
            Facs[i].bSelected = 0;
        }
    });

    SelectedCount = 0;
    OnSelectionChanged.Broadcast(LocalPlayerTeam, 0);
}

int32 UWW3MassBattleSubsystem::SelectUnitsInScreenBox(APlayerController* PC, const FVector2D& BoxMin, const FVector2D& BoxMax, int32 PlayerTeam, bool bAdditive)
{
    if (!PC || !GetWorld() || !SimPipeline.IsInitialized()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    if (!bAdditive) ClearSelection();

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    int32 CountSel = 0;
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3HealthFragment>    Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3TransformFragment> Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3FactionFragment>        Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Facs[i].TeamId != PlayerTeam) continue;
            FVector2D ScreenPos;
            if (PC->ProjectWorldLocationToScreen(Xfs[i].WorldPos + FVector(0.f, 0.f, 50.f), ScreenPos))
            {
                if (ScreenPos.X >= BoxMin.X && ScreenPos.X <= BoxMax.X && ScreenPos.Y >= BoxMin.Y && ScreenPos.Y <= BoxMax.Y)
                {
                    Facs[i].bSelected = 1;
                }
            }
            if (Facs[i].bSelected) ++CountSel;
        }
    });

    SelectedCount = CountSel;
    OnSelectionChanged.Broadcast(PlayerTeam, SelectedCount);
    return CountSel;
}

int32 UWW3MassBattleSubsystem::SelectAllCombatUnits(int32 PlayerTeam, bool bExcludeDugouts)
{
    if (!GetWorld() || !SimPipeline.IsInitialized()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    int32 CountSel = 0;
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3HealthFragment> Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3FactionFragment>     Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Facs[i].TeamId != PlayerTeam) continue;
            if (bExcludeDugouts && Facs[i].bInDugout)
            {
                Facs[i].bSelected = 0;
                continue;
            }
            Facs[i].bSelected = 1;
            ++CountSel;
        }
    });

    SelectedCount = CountSel;
    OnSelectionChanged.Broadcast(PlayerTeam, SelectedCount);
    return CountSel;
}

int32 UWW3MassBattleSubsystem::SelectSameTypeNearWorld(const FVector& WorldPos, int32 PlayerTeam, float RadiusUU)
{
    if (!GetWorld() || !SimPipeline.IsInitialized()) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    float BestD2 = 600.f * 600.f;
    EWW3MassUnitClass TargetClass = EWW3MassUnitClass::Infantry;
    bool bFound = false;

    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Facs[i].TeamId != PlayerTeam) continue;
            const float D2 = FVector::DistSquared2D(Xfs[i].WorldPos, WorldPos);
            if (D2 < BestD2)
            {
                BestD2 = D2;
                TargetClass = Ids[i].UnitClass;
                bFound = true;
            }
        }
    });

    if (!bFound) return 0;

    int32 CountSel = 0;
    const float R2 = RadiusUU * RadiusUU;
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3FactionFragment>           Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            Facs[i].bSelected = 0;
            if (!Healths[i].bAlive || Facs[i].TeamId != PlayerTeam) continue;
            if (Ids[i].UnitClass != TargetClass) continue;
            if (FVector::DistSquared2D(Xfs[i].WorldPos, WorldPos) <= R2)
            {
                Facs[i].bSelected = 1;
                ++CountSel;
            }
        }
    });

    SelectedCount = CountSel;
    OnSelectionChanged.Broadcast(PlayerTeam, SelectedCount);
    return CountSel;
}

void UWW3MassBattleSubsystem::IssueOrderToSelected(EWW3MassOrderType OrderType, const FVector& TargetWorld, uint32 TargetUnitId, bool bLineFormation, const FVector& LineStart, const FVector& LineEnd)
{
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized()) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!MassSys || !Lockstep) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    FWW3LockstepCommand Cmd;
    Cmd.PlayerId = static_cast<uint8>(FMath::Clamp(LocalPlayerTeam, 0, 255));
    Cmd.OrderType = OrderType;
    Cmd.TargetFixedPos = FWW3FixedVec2::FromWorld(TargetWorld);
    Cmd.TargetUnitId = TargetUnitId;

    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (Healths[i].bAlive && Facs[i].bSelected)
            {
                Cmd.UnitIds.Add(Ids[i].DeterministicId);
            }
        }
    });

    if (Cmd.UnitIds.IsEmpty()) return;

    Cmd.UnitIds.Sort();

    if (bLineFormation && Cmd.UnitIds.Num() > 1)
    {
        const int32 N = Cmd.UnitIds.Num();
        for (int32 i = 0; i < N; ++i)
        {
            const float Alpha = static_cast<float>(i) / static_cast<float>(N - 1);
            const FVector Pt = FMath::Lerp(LineStart, LineEnd, Alpha);
            FWW3LockstepCommand LineCmd;
            LineCmd.PlayerId = Cmd.PlayerId;
            LineCmd.OrderType = OrderType;
            LineCmd.TargetFixedPos = FWW3FixedVec2::FromWorld(Pt);
            LineCmd.TargetUnitId = TargetUnitId;
            LineCmd.UnitIds.Add(Cmd.UnitIds[i]);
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

void UWW3MassBattleSubsystem::OrderSelectedVacateDugout()
{
    IssueOrderToSelected(EWW3MassOrderType::VacateDugout, FVector::ZeroVector);
}

void UWW3MassBattleSubsystem::StopSelectedUnits()
{
    IssueOrderToSelected(EWW3MassOrderType::Idle, FVector::ZeroVector);
}

// ============================================================================
// Wave 3 Frozen Cross-Lane Selection, Command & Cross-Universe Combat API
// ============================================================================
uint32 UWW3MassBattleSubsystem::SelectSingleUnitNearWorld(const FVector& WorldPos, int32 TeamId, float MaxDistUU, bool bAdditive)
{
    if (!GetWorld() || !SimPipeline.IsInitialized() || MaxDistUU <= 0.f) return 0;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return 0;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    float BestDistSq = MaxDistUU * MaxDistUU;
    uint32 BestDetId = 0;

    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Facs[i].TeamId != TeamId) continue;
            const float D2 = FVector::DistSquared2D(Xfs[i].WorldPos, WorldPos);
            if (D2 < BestDistSq || (D2 == BestDistSq && (BestDetId == 0 || Ids[i].DeterministicId < BestDetId)))
            {
                BestDistSq = D2;
                BestDetId = Ids[i].DeterministicId;
            }
        }
    });

    if (BestDetId == 0)
    {
        return 0;
    }

    int32 CountSel = 0;
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3FactionFragment>           Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive)
            {
                Facs[i].bSelected = 0;
                continue;
            }
            if (Ids[i].DeterministicId == BestDetId)
            {
                Facs[i].bSelected = 1;
            }
            else if (!bAdditive)
            {
                Facs[i].bSelected = 0;
            }
            if (Facs[i].bSelected) ++CountSel;
        }
    });

    SelectedCount = CountSel;
    OnSelectionChanged.Broadcast(TeamId, SelectedCount);
    return BestDetId;
}

void UWW3MassBattleSubsystem::SelectHandlesByIds(const TArray<uint32>& DeterministicIds, bool bAdditive)
{
    if (!GetWorld() || !SimPipeline.IsInitialized()) return;
    UMassEntitySubsystem* MassSys = GetWorld()->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;

    TSet<uint32> WantedIds;
    WantedIds.Reserve(DeterministicIds.Num());
    for (uint32 DetId : DeterministicIds)
    {
        if (DetId != 0)
        {
            WantedIds.Add(DetId);
        }
    }

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    int32 CountSel = 0;
    SimPipeline.GetSelectionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3FactionFragment>           Facs    = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive)
            {
                Facs[i].bSelected = 0;
                continue;
            }
            if (!bAdditive)
            {
                Facs[i].bSelected = 0;
            }
            if (WantedIds.Contains(Ids[i].DeterministicId))
            {
                Facs[i].bSelected = 1;
            }
            if (Facs[i].bSelected) ++CountSel;
        }
    });

    SelectedCount = CountSel;
    OnSelectionChanged.Broadcast(LocalPlayerTeam, SelectedCount);
}

void UWW3MassBattleSubsystem::IssueOrderToHandles(
    const TArray<uint32>& DeterministicIds,
    EWW3MassOrderType OrderType,
    const FVector& GoalWorld,
    uint32 TargetDetId,
    bool bQueueWaypoint,
    int32 PlayerId)
{
    UWorld* World = GetWorld();
    if (!World || DeterministicIds.IsEmpty()) return;
    UWW3LockstepSubsystem* Lockstep = World->GetSubsystem<UWW3LockstepSubsystem>();
    if (!Lockstep) return;

    FWW3LockstepCommand Cmd;
    Cmd.PlayerId = static_cast<uint8>(FMath::Clamp(PlayerId, 0, 255));
    Cmd.OrderType = OrderType;
    Cmd.TargetFixedPos = FWW3FixedVec2::FromWorld(GoalWorld);
    Cmd.TargetUnitId = TargetDetId;
    Cmd.bAppendToQueue = bQueueWaypoint;
    Cmd.UnitIds.Reserve(DeterministicIds.Num());

    for (uint32 DetId : DeterministicIds)
    {
        if (DetId != 0)
        {
            Cmd.UnitIds.AddUnique(DetId);
        }
    }

    if (Cmd.UnitIds.IsEmpty()) return;
    Cmd.UnitIds.Sort();
    Lockstep->EnqueueCommand(Cmd);
}

void UWW3MassBattleSubsystem::ApplyExternalDamageInRadius(
    const FVector& CenterWorld,
    float RadiusUU,
    float Damage,
    int32 AttackerTeam,
    uint8 WeaponClass)
{
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized() || RadiusUU <= 0.f || Damage <= 0.f) return;

    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;

    UWW3MoraleSubsystem* MoraleSys = World->GetSubsystem<UWW3MoraleSubsystem>();
    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    TArray<FMassEntityHandle> LocalDeadHandles;
    TArray<uint32> LocalDeadDetIds;
    TArray<FWW3KillNotification> LocalKillNotifs;

    ExternalDamageQuery.ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FMassEntityHandle>        Entities = ChunkCtx.GetEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids      = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs      = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TArrayView<FWW3HealthFragment>            Healths  = ChunkCtx.GetMutableFragmentView<FWW3HealthFragment>();
        TArrayView<FWW3MoraleFragment>            Morales  = ChunkCtx.GetMutableFragmentView<FWW3MoraleFragment>();
        TArrayView<FWW3FactionFragment>           Facs     = ChunkCtx.GetMutableFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            FWW3HealthFragment& Health = Healths[i];
            if (!Health.bAlive || Facs[i].TeamId == AttackerTeam) continue;

            const float Dist = FVector::Dist2D(Xfs[i].WorldPos, CenterWorld);
            const float EffDist = FMath::Max(0.f, Dist - Xfs[i].RadiusUU);
            if (EffDist > RadiusUU) continue;

            const float Falloff = FMath::Clamp(1.0f - (EffDist / FMath::Max(1.f, RadiusUU)) * 0.55f, 0.35f, 1.0f);
            const EWW3CoverLevel Cover = Facs[i].bInDugout
                ? EWW3CoverLevel::Dugout
                : static_cast<EWW3CoverLevel>(FMath::Clamp<uint8>(Facs[i].CoverLevel, 0, static_cast<uint8>(EWW3CoverLevel::Garrison)));

            const float FinalDamage = WW3CombatRules::EvaluateDamage(
                Damage * Falloff,
                WeaponClass,
                Health.ArmorClass,
                EWW3ArmorArc::Front,
                Cover,
                0,
                0.f,
                1.0f);

            Health.HP -= FinalDamage;
            const float SupImp = (WeaponClass == 3) ? 0.25f : 0.14f;
            Morales[i].Suppression01 = FMath::Clamp(Morales[i].Suppression01 + SupImp, 0.f, 1.f);
            Morales[i].Morale01 = FMath::Clamp(Morales[i].Morale01 - (FinalDamage / FMath::Max(1.f, Health.MaxHP)) * 0.35f, 0.f, 1.f);

            if (Facs[i].MoraleDoctrine != EWW3MoraleDoctrine::Zealous)
            {
                const bool bShouldRout = MoraleSys
                    ? MoraleSys->ShouldUnitRout(Facs[i].MoraleDoctrine, Morales[i].Morale01, Facs[i].bInSupplyArea != 0, false, false)
                    : (Morales[i].Morale01 < 0.15f);
                if (bShouldRout)
                {
                    Morales[i].bRouting = 1;
                }
            }

            if (Health.HP <= 0.f)
            {
                Health.HP = 0.f;
                Health.bAlive = 0;
                LocalDeadHandles.Add(Entities[i]);
                LocalDeadDetIds.Add(Ids[i].DeterministicId);

                FWW3KillNotification KN;
                KN.VictimId = Ids[i].DeterministicId;
                KN.KillerId = 0u;
                KN.VictimTeam = Facs[i].TeamId;
                LocalKillNotifs.Add(KN);

                if (const int32* ProxyIdx = DeterministicIdToIndex.Find(Ids[i].DeterministicId))
                {
                    if (SpatialProxies.IsValidIndex(*ProxyIdx))
                    {
                        SpatialProxies[*ProxyIdx].bAlive = 0;
                    }
                }

                if (Facs[i].TeamId == 0) AliveTeam0 = FMath::Max(0, AliveTeam0 - 1);
                else                     AliveTeam1 = FMath::Max(0, AliveTeam1 - 1);

                if (MoraleSys && !bHeadlessBenchmarkMode)
                {
                    MoraleSys->RecordFriendlyCasualty(Facs[i].TeamId, Xfs[i].WorldPos);
                }

                if (!bHeadlessBenchmarkMode && CombatEvents.Num() < 96)
                {
                    FWW3MassCombatEvent DieEv;
                    DieEv.Kind = (WeaponClass == 3) ? FWW3MassCombatEvent::EKind::ArtilleryCrater : FWW3MassCombatEvent::EKind::UnitDestroyed;
                    DieEv.StartWorld = FVector(Xfs[i].WorldPos.X, Xfs[i].WorldPos.Y, Xfs[i].WorldPos.Z + 40.f);
                    DieEv.EndWorld = DieEv.StartWorld;
                    DieEv.Scale = (Health.ArmorClass >= 2) ? 2.0f : 1.0f;
                    DieEv.TeamId = Facs[i].TeamId;
                    CombatEvents.Add(DieEv);
                }
            }
        }
    });

    if (!bHeadlessBenchmarkMode && CombatEvents.Num() < 96)
    {
        FWW3MassCombatEvent ImpactEv;
        ImpactEv.Kind = (WeaponClass == 3) ? FWW3MassCombatEvent::EKind::ArtilleryCrater : FWW3MassCombatEvent::EKind::Explosion;
        ImpactEv.StartWorld = CenterWorld + FVector(0.f, 0.f, 45.f);
        ImpactEv.EndWorld = ImpactEv.StartWorld;
        ImpactEv.WeaponClass = WeaponClass;
        ImpactEv.TeamId = AttackerTeam;
        ImpactEv.Scale = FMath::Clamp(RadiusUU / 220.f, 0.9f, 3.0f);
        CombatEvents.Add(ImpactEv);
    }

    if (!LocalDeadHandles.IsEmpty())
    {
        EM.BatchDestroyEntities(TConstArrayView<FMassEntityHandle>(LocalDeadHandles));

        int32 WriteIdx = 0;
        for (int32 i = 0; i < UnitHandles.Num(); ++i)
        {
            if (EM.IsEntityValid(UnitHandles[i]))
            {
                UnitHandles[WriteIdx++] = UnitHandles[i];
            }
        }
        UnitHandles.SetNum(WriteIdx, EAllowShrinking::No);

        if (!bHeadlessBenchmarkMode)
        {
            if (UWW3CommandRouterSubsystem* CmdRouter = World->GetSubsystem<UWW3CommandRouterSubsystem>())
            {
                for (uint32 DeadId : LocalDeadDetIds)
                {
                    CmdRouter->PruneDeadHandle(DeadId);
                }
            }
            if (OnEntityKilled.IsBound())
            {
                for (const FWW3KillNotification& KN : LocalKillNotifs)
                {
                    OnEntityKilled.Broadcast(KN.VictimId, KN.KillerId, KN.VictimTeam);
                }
            }
        }
    }
}

bool UWW3MassBattleSubsystem::FindNearestEnemyMassUnit(
    const FVector& WorldPos,
    int32 MyTeam,
    float MaxRangeUU,
    uint32& OutDetId,
    FVector& OutWorldPos) const
{
    OutDetId = 0;
    OutWorldPos = FVector::ZeroVector;
    if (MaxRangeUU <= 0.f) return false;

    float BestDistSq = MaxRangeUU * MaxRangeUU;
    uint32 BestId = 0;
    FVector BestPos = FVector::ZeroVector;

    if (!SpatialProxies.IsEmpty())
    {
        SpatialGrid.QueryRadius(WorldPos.X, WorldPos.Y, MaxRangeUU, [&](int32 CandIdx) -> bool
        {
            if (!SpatialProxies.IsValidIndex(CandIdx)) return true;
            const FWW3MassSpatialProxy& P = SpatialProxies[CandIdx];
            if (!P.bAlive || P.TeamId == MyTeam) return true;
            const float DX = P.X - WorldPos.X;
            const float DY = P.Y - WorldPos.Y;
            const float D2 = DX * DX + DY * DY;
            if (D2 < BestDistSq || (D2 == BestDistSq && (BestId == 0 || P.DeterministicId < BestId)))
            {
                BestDistSq = D2;
                BestId = P.DeterministicId;
                BestPos = FVector(P.X, P.Y, P.Z);
            }
            return true;
        });
    }
    else if (UWorld* World = GetWorld(); World && SimPipeline.IsInitialized())
    {
        if (UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>())
        {
            FMassEntityManager& EM = MassSys->GetMutableEntityManager();
            FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);
            SimPipeline.GetVisionQuery().ForEachEntityChunk(ExecCtx, [&](FMassExecutionContext& ChunkCtx)
            {
                const int32 Num = ChunkCtx.GetNumEntities();
                TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
                TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
                TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
                TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

                for (int32 i = 0; i < Num; ++i)
                {
                    if (!Healths[i].bAlive || Facs[i].TeamId == MyTeam) continue;
                    const float D2 = FVector::DistSquared2D(Xfs[i].WorldPos, WorldPos);
                    if (D2 < BestDistSq || (D2 == BestDistSq && (BestId == 0 || Ids[i].DeterministicId < BestId)))
                    {
                        BestDistSq = D2;
                        BestId = Ids[i].DeterministicId;
                        BestPos = Xfs[i].WorldPos;
                    }
                }
            });
        }
    }

    if (BestId != 0)
    {
        OutDetId = BestId;
        OutWorldPos = BestPos;
        return true;
    }
    return false;
}

void UWW3MassBattleSubsystem::SetExternalStructureTargets(const TArray<FWW3ExternalCombatTarget>& Targets)
{
    ExternalStructureTargets = Targets;
    ExternalStructureTargets.Sort([](const FWW3ExternalCombatTarget& A, const FWW3ExternalCombatTarget& B)
    {
        return A.ProxyId < B.ProxyId;
    });
}

void UWW3MassBattleSubsystem::DrainExternalStructureDamage(TArray<TPair<uint32, float>>& OutDamage)
{
    OutDamage.Reset();
    if (PendingExternalDamage.IsEmpty()) return;

    OutDamage.Reserve(PendingExternalDamage.Num());
    for (const TPair<uint32, float>& Entry : PendingExternalDamage)
    {
        if (Entry.Key != 0 && Entry.Value > 0.f)
        {
            OutDamage.Add(Entry);
        }
    }
    OutDamage.Sort([](const TPair<uint32, float>& A, const TPair<uint32, float>& B)
    {
        return A.Key < B.Key;
    });
    PendingExternalDamage.Reset();
}

void UWW3MassBattleSubsystem::AccumulateExternalStructureDamage(uint32 ProxyId, float DamageAmount)
{
    if (ProxyId == 0 || DamageAmount <= 0.f) return;
    PendingExternalDamage.FindOrAdd(ProxyId) += DamageAmount;
}

void UWW3MassBattleSubsystem::RecordVisualTurretYaw(uint32 DeterministicId, float TurretYawDeg)
{
    if (DeterministicId != 0)
    {
        ScratchTurretYawByDetId.Add(DeterministicId, TurretYawDeg);
    }
}

void UWW3MassBattleSubsystem::ConsumeCombatEvents(TArray<FWW3MassCombatEvent>& OutEvents)
{
    OutEvents = MoveTemp(CombatEvents);
    CombatEvents.Reset();
}

void UWW3MassBattleSubsystem::StampFriendlyVisionToFoW(int32 PlayerTeam) const
{
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized()) return;
    UWW3FogOfWarSubsystem* FoW = World->GetSubsystem<UWW3FogOfWarSubsystem>();
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!FoW || !MassSys) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    SimPipeline.GetVisionQuery().ForEachEntityChunk(ExecCtx, [FoW, PlayerTeam](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive || Facs[i].TeamId != PlayerTeam) continue;
            const float SightUU = (Ids[i].UnitClass == EWW3MassUnitClass::Aircraft)
                ? 5500.f : (Ids[i].UnitClass == EWW3MassUnitClass::Infantry ? 2800.f : 3600.f);
            FoW->StampVision(Xfs[i].WorldPos, SightUU);
        }
    });
}

void UWW3MassBattleSubsystem::GatherRenderSnapshots(TArray<FUnitSummary>& OutUnits) const
{
    OutUnits.Reset();
    UWorld* World = GetWorld();
    if (!World || !SimPipeline.IsInitialized()) return;
    UMassEntitySubsystem* MassSys = World->GetSubsystem<UMassEntitySubsystem>();
    if (!MassSys) return;

    FMassEntityManager& EM = MassSys->GetMutableEntityManager();
    FMassExecutionContext ExecCtx = EM.CreateExecutionContext(0.f);

    OutUnits.Reserve(UnitHandles.Num());
    SimPipeline.GetSnapshotQuery().ForEachEntityChunk(ExecCtx, [&OutUnits](FMassExecutionContext& ChunkCtx)
    {
        const int32 Num = ChunkCtx.GetNumEntities();
        TConstArrayView<FWW3UnitIdentityFragment> Ids     = ChunkCtx.GetFragmentView<FWW3UnitIdentityFragment>();
        TConstArrayView<FWW3TransformFragment>    Xfs     = ChunkCtx.GetFragmentView<FWW3TransformFragment>();
        TConstArrayView<FWW3HealthFragment>       Healths = ChunkCtx.GetFragmentView<FWW3HealthFragment>();
        TConstArrayView<FWW3CombatFragment>       Combats = ChunkCtx.GetFragmentView<FWW3CombatFragment>();
        TConstArrayView<FWW3FactionFragment>      Facs    = ChunkCtx.GetFragmentView<FWW3FactionFragment>();
        TConstArrayView<FWW3MoraleFragment>       Morales = ChunkCtx.GetFragmentView<FWW3MoraleFragment>();

        for (int32 i = 0; i < Num; ++i)
        {
            if (!Healths[i].bAlive) continue;

            FUnitSummary S;
            S.DeterministicId = Ids[i].DeterministicId;
            S.TeamId          = Facs[i].TeamId;
            S.WorldPos        = Xfs[i].WorldPos;
            S.HP              = Healths[i].HP;
            S.MaxHP           = Healths[i].MaxHP;
            S.Morale01        = Morales[i].Morale01;
            S.Suppression01   = Morales[i].Suppression01;
            S.Ammo            = Combats[i].Ammo;
            S.MaxAmmo         = Combats[i].MaxAmmo;
            S.UnitClass       = Ids[i].UnitClass;
            S.bSelected       = Facs[i].bSelected != 0;
            S.bInDugout       = Facs[i].bInDugout != 0;
            S.bInSupply       = Facs[i].bInSupplyArea != 0;
            OutUnits.Add(S);
        }
    });
}
